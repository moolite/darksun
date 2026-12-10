#!/usr/bin/env python3
"""mcpc — client for the DOSBox-X debugger MCP control server.

DOSBox-X (built with debugger + SDL2_net) acts as a TCP *client* and connects
to 127.0.0.1:<mcp_server>.  This tool is the missing server side plus a small
CLI; it speaks the line protocol documented upstream:

    REQ <id> PING | BREAK | EXEC <debugger command>
    BEGIN <id> OK|ERR
    <output lines>
    END <id>

The daemon binds the port, launches DOSBox-X with -set mcp_server=<port>, and
then reads commands from a FIFO.  Each command is executed on the single
DOSBox-X connection, serialized, and its framed response is appended to a log.
`exec` clients write one command to the FIFO and print the matching block.

Usage:
    mcpc.py start --port 58991 [--conf FILE ...] [--dbx PATH] [-c CMD ...]
    mcpc.py exec "CPU"                 # one debugger command
    mcpc.py exec "BP 0530:004C"
    mcpc.py read 0x756BC 64 [--out F]  # memory bytes (hex + ASCII)
    mcpc.py write 0x756BC "04 FF"      # set bytes (SMV)
    mcpc.py find "DE AD BE EF" [--start ADDR --len N]
    mcpc.py shot screen.png            # VGA A000:0 + DACPAL -> PNG
    mcpc.py regs                       # CPU register dump
    mcpc.py key Enter [down|up]        # inject a key (emulated 8042)
    mcpc.py type "hello"               # type a string
    mcpc.py loadstate 6                # load save-state slot 6
    mcpc.py savestate 6                # save save-state slot 6
    mcpc.py writebin file.bin 0756:BC  # host file -> guest memory
    mcpc.py run                        # resume (debugger pty RUN)
    mcpc.py stop
    mcpc.py status

Paths default to $TMPDIR/dosbox-mcp (or /tmp/dosbox-mcp) and can be changed
with --state-dir / $MCPC_DIR.
"""
import argparse
import fcntl
import errno
import os
import pty
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

DEFAULT_PORT = 58991

# Verbs the DOSBox-X MCP server handles directly (everything else is a
# debugger command and is sent as EXEC).
CONTROL_VERBS = ("PING", "BREAK", "EXEC", "KEY", "TYPE", "LOADSTATE",
                 "SAVESTATE", "WRITEBIN", "MOUSEMOVE", "MOUSEBUTTON",
                 "MOUSESTATE", "SCREENSHOT")


def state_dir(arg):
    d = arg or os.environ.get("MCPC_DIR") or os.path.join(
        os.environ.get("TMPDIR") or tempfile.gettempdir(), "dosbox-mcp")
    os.makedirs(d, exist_ok=True)
    return d


def paths(d):
    return (os.path.join(d, "cmd.fifo"), os.path.join(d, "console.fifo"),
            os.path.join(d, "mcp.log"), os.path.join(d, "daemon.pid"))


def log_write(logf, text):
    logf.write(text)
    logf.flush()


def read_line(conn, buf):
    while b"\n" not in buf[0]:
        chunk = conn.recv(65536)
        if not chunk:
            raise ConnectionError("DOSBox-X closed the control connection")
        buf[0] += chunk
    line, _, rest = buf[0].partition(b"\n")
    buf[0] = rest
    return line.decode("latin1").rstrip("\r")


def drain_events(conn, buf, logf):
    """Consume any unsolicited `BEGIN event ... END event` blocks DOSBox-X has
    pushed (e.g. READWATCH hits). These arrive asynchronously while the guest
    runs, between our requests, so if we leave them in the buffer they would
    corrupt the next request's framing. Each event body is appended to the log
    as an `# EVENT ...` line so `watch` and humans can see it."""
    try:
        conn.setblocking(False)
        try:
            chunk = conn.recv(65536)
            if chunk:
                buf[0] += chunk
            elif chunk == b"":
                raise ConnectionError
        except (BlockingIOError, InterruptedError):
            pass
        except OSError:
            pass
    finally:
        conn.setblocking(True)
        conn.settimeout(2)
    drained = 0
    while True:
        text = buf[0].decode("latin1")
        start = text.find("BEGIN event")
        if start < 0:
            break
        end = text.find("END event", start)
        if end < 0:
            break  # incomplete block; leave it buffered
        end += len("END event")
        block = text[start:end]
        buf[0] = text[end:].encode("latin1")
        body = block.split("\n")[1:-1]
        for ln in body:
            log_write(logf, "# EVENT " + ln.strip() + "\n")
        drained += 1
    return drained


def serve(conn, fifo, confifo, logf, stop, master):
    buf = [b""]
    pending = []
    conn.settimeout(2)
    while not stop[0]:
        # debugger console input (type into the pty, e.g. RUN/F5)
        if master is not None and confifo is not None:
            try:
                os.set_blocking(confifo, False)
                text = os.read(confifo, 4096)
            except BlockingIOError:
                text = b""
            except OSError:
                text = b""
            if text:
                os.write(master, text)
        try:
            os.set_blocking(fifo, False)
            data = os.read(fifo, 65536)
        except BlockingIOError:
            data = b""
        except OSError:
            break
        if data:
            pending += [ln for ln in data.decode("latin1").splitlines() if ln]
        for line in pending:
            if line.strip().upper() == "SHUTDOWN":
                stop[0] = True
                break
            # Requests are "<id> <command>". A line without the id/cmd split
            # (a bare token, blank, or a truncated write) must not take the
            # whole daemon down; skip it.
            parts = line.split(" ", 1)
            if len(parts) != 2 or not parts[1].strip():
                continue
            rid, cmd = parts
            conn.sendall(f"REQ {rid} {cmd}\n".encode())
            out = [f"BEGIN {rid}"]
            try:
                first = read_line(conn, buf)
                if not first.startswith("BEGIN "):
                    out.append(f"ERR unexpected response: {first}")
                while True:
                    ln = read_line(conn, buf)
                    if ln.startswith("END "):
                        break
                    out.append(ln)
                out.append(f"END {rid}")
            except socket.timeout:
                # DOSBox-X only services the control channel from its debugger
                # loop; a request sent while the guest is running is not lost,
                # but we must not wedge the daemon waiting for it.
                out = [f"BEGIN {rid}", "ERR DOSBox-X did not respond "
                       "(enter the debugger with Alt+Pause first)", f"END {rid}"]
            except ConnectionError as e:
                out = [f"BEGIN {rid}", f"ERR {e}", f"END {rid}"]
                log_write(logf, "\n".join(out) + "\n")
                raise
            log_write(logf, "\n".join(out) + "\n")
        pending = []
        drain_events(conn, buf, logf)
        time.sleep(0.02)


def connect_to_dosbox(port, timeout, stop=None, proc=None):
    """DOSBox-X now listens; connect to it as a client (retrying while it
    boots). Returns a connected socket or exits."""
    deadline = time.time() + timeout
    while time.time() < deadline:
        if stop is not None and stop[0]:
            sys.exit("stopped before connecting")
        try:
            s = socket.create_connection(("127.0.0.1", port), timeout=1.0)
            s.settimeout(2)
            return s
        except OSError:
            if proc is not None and proc.poll() is not None:
                sys.exit("dosbox-x exited before the MCP port opened")
            time.sleep(0.05)
    sys.exit(f"could not connect to DOSBox-X MCP on port {port}")


def cmd_start(a):
    d = state_dir(a.state_dir)
    fifo, confifo, log, pidfile = paths(d)
    if os.path.exists(pidfile):
        try:
            with open(pidfile) as f:
                os.kill(int(f.read().strip()), 0)
            sys.exit(f"mcpc daemon already running (pid {open(pidfile).read().strip()})")
        except (ProcessLookupError, ValueError):
            os.unlink(pidfile)

    if getattr(a, "detach", False):
        os.makedirs(d, exist_ok=True)
        pid = os.fork()
        if pid > 0:
            # Parent: wait until the daemon is ready (pidfile + fifo), then
            # return. The child detaches (setsid) and keeps running.
            deadline = time.time() + a.connect_timeout + 5
            while time.time() < deadline:
                if os.path.exists(pidfile) and os.path.exists(fifo):
                    print(f"mcpc daemon started (pid {open(pidfile).read().strip()})")
                    return 0
                # If the child died, stop waiting.
                try:
                    done, _ = os.waitpid(pid, os.WNOHANG)
                    if done:
                        sys.exit("mcpc daemon failed to start; see the log")
                except ChildProcessError:
                    pass
                time.sleep(0.05)
            sys.exit("mcpc daemon did not become ready in time")
        # Child: detach from the terminal and carry on as the daemon.
        os.setsid()
        devnull = os.open(os.devnull, os.O_RDWR)
        os.dup2(devnull, 0)
        os.close(devnull)
        # Also detach stdout/stderr: the parent returns after ready, and the
        # inherited pipe would close, killing the daemon on its next write.
        errf = os.open(os.path.join(d, "daemon.err"),
                       os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        os.dup2(errf, 1)
        os.dup2(errf, 2)
        os.close(errf)

    for p in (fifo, confifo):
        if os.path.exists(p):
            os.unlink(p)
    os.mkfifo(fifo, 0o600)
    os.mkfifo(confifo, 0o600)

    dbx = a.dbx or os.environ.get("MCPC_DOSBOX_X") or shutil.which("dosbox-x")
    if not dbx:
        sys.exit("dosbox-x not found in PATH; pass --dbx")
    args = [dbx, "-nopromptfolder", "-nogui"]
    if a.break_start:
        args.append("-break-start")
    args += ["-set", f"mcp_server={a.port}"]
    # A headless run has nobody to answer DOSBox-X's save-state dialogs, and a
    # modal blocks the emulator (and every MCP command) until it is dismissed.
    # forceloadstate skips the version/program/memory/machine load warnings,
    # saveremark skips the save-remark prompt.
    args += ["-set", "dosbox forceloadstate=true",
             "-set", "dosbox saveremark=false"]
    for c in a.conf:
        args += ["-conf", c]
    for c in a.set_opt:
        args += ["-set", c]
    args += a.rest

    env = dict(os.environ)
    if a.dummy:
        env.setdefault("SDL_VIDEODRIVER", "dummy")
        env.setdefault("SDL_AUDIODRIVER", "dummy")
    logf = open(log, "w", buffering=1)
    log_write(logf, f"# mcpc start port={a.port} dbx={dbx}\n")
    log_write(logf, "# cmd: " + " ".join(args) + "\n")
    console_path = os.path.join(d, "console.log")
    console = open(console_path, "w", buffering=1)
    master = None
    if a.pty:
        # The interactive debugger only runs when DOSBox-X has a terminal;
        # give it a pty and tee the console to console.log for later reading.
        master, slave = pty.openpty()
        fcntl.ioctl(slave, __import__("termios").TIOCSWINSZ,
                    __import__("struct").pack("HHHH", 40, 120, 0, 0))
        proc = subprocess.Popen(args, stdin=slave, stdout=slave, stderr=slave,
                                env=env, preexec_fn=os.setsid,
                                cwd=a.cwd or os.getcwd())
        os.close(slave)

        def pump():
            while True:
                try:
                    data = os.read(master, 65536)
                except OSError:
                    break
                if not data:
                    break
                console.write(data.decode("latin1", "replace"))
                console.flush()
        threading.Thread(target=pump, daemon=True).start()
        log_write(logf, "# console: " + console_path + "\n")
    else:
        proc = subprocess.Popen(args, stdin=subprocess.DEVNULL,
                                stdout=subprocess.DEVNULL,
                                stderr=open(os.path.join(d, "dosbox.log"), "w"),
                                env=env, preexec_fn=os.setsid,
                                cwd=a.cwd or os.getcwd())
    with open(pidfile, "w") as f:
        f.write(str(os.getpid()))
    with open(os.path.join(d, "cwd"), "w") as f:
        f.write(os.path.abspath(a.cwd or os.getcwd()))
    # Remember how to relaunch, so `mcpc.py <cmd>` can auto-start the daemon.
    import json as _json
    with open(os.path.join(d, "start.json"), "w") as f:
        _json.dump({
            "port": a.port, "dbx": dbx, "cwd": a.cwd or os.getcwd(),
            "conf": a.conf, "set": a.set_opt, "pty": a.pty,
            "dummy": a.dummy, "rest": a.rest,
        }, f)

    stop = [False]

    def on_signal(signum, frame):
        stop[0] = True
    signal.signal(signal.SIGTERM, on_signal)
    signal.signal(signal.SIGINT, on_signal)

    try:
        fd = os.open(fifo, os.O_RDWR | os.O_NONBLOCK)
        cfd = os.open(confifo, os.O_RDWR | os.O_NONBLOCK)
        one_shot = list(a.cmd)
        while not stop[0]:
            conn = connect_to_dosbox(a.port, a.connect_timeout, stop, proc)
            log_write(logf, "# connected to DOSBox-X MCP\n")
            if one_shot:
                for n, c in enumerate(one_shot):
                    # Match the client request format the serve loop parses:
                    # "<id> <command>"; wrap non-control verbs in EXEC like
                    # read_block does so "RUN"/"BPINT ..." reach DOSBox-X.
                    verb = c.split()[0].upper() if c.split() else ""
                    req = c if verb in CONTROL_VERBS else "EXEC " + c
                    os.write(fd, f"oneshot{n} {req}\n".encode())
                one_shot = []
            try:
                serve(conn, fd, cfd, logf, stop, master)
            except (ConnectionError, OSError):
                pass  # DOSBox-X dropped us (state load) - reconnect
            try:
                conn.close()
            except OSError:
                pass
            if stop[0]:
                break
            log_write(logf, "# control connection closed; waiting for reconnect\n")
    except socket.timeout:
        log_write(logf, "# timeout connecting to DOSBox-X\n")
    finally:
        if not stop[0]:
            try:
                proc.terminate()
                proc.wait(timeout=5)
            except Exception:
                try:
                    os.killpg(proc.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
        else:
            proc.terminate()
        log_write(logf, "# stopped\n")
        for p in (fifo, confifo):
            try:
                os.unlink(p)
            except FileNotFoundError:
                pass
        try:
            os.unlink(pidfile)
        except FileNotFoundError:
            pass


def daemon_paths(a):
    return paths(state_dir(a.state_dir))


def ensure_daemon(d):
    """Start a detached daemon if none is running, using the args recorded by
    the last `start` (start.json), so plain commands need no manual start."""
    fifo, _cf, _log, pidfile = paths(d)

    def alive():
        try:
            with open(pidfile) as f:
                os.kill(int(f.read().strip()), 0)
            return True
        except (OSError, ValueError):
            return False

    if os.path.exists(fifo) and alive():
        return
    # Stale fifo/pidfile from a dead daemon: clear them so the fresh daemon
    # can recreate the fifo.
    for p in (fifo, pidfile):
        try:
            os.unlink(p)
        except FileNotFoundError:
            pass
    import json as _json
    try:
        with open(os.path.join(d, "start.json")) as f:
            rec = _json.load(f)
    except (OSError, ValueError):
        sys.exit(f"no mcpc daemon at {fifo} and no start.json to auto-start "
                 f"from; run 'mcpc.py start' once")
    args = [sys.executable, os.path.abspath(__file__), "start", "--detach",
            "--state-dir", d, "--port", str(rec.get("port", DEFAULT_PORT))]
    if rec.get("dbx"):
        args += ["--dbx", rec["dbx"]]
    if rec.get("cwd"):
        args += ["--cwd", rec["cwd"]]
    for c in rec.get("conf", []):
        args += ["--conf", c]
    for s in rec.get("set", []):
        args += ["--set", s]
    if rec.get("pty", True) is False:
        args += ["--no-pty"]
    if rec.get("dummy"):
        args += ["--dummy"]
    if rec.get("rest"):
        args += ["--"] + rec["rest"]
    subprocess.run(args, check=False)
    # `start --detach` returns once the daemon is listening, but DOSBox still
    # has to boot and connect. Wait until the daemon reports the connection so
    # the first command does not race the emulator start-up.
    log = paths(d)[2]
    deadline = time.time() + 90
    while time.time() < deadline:
        try:
            with open(log, errors="replace") as f:
                if "# connected to DOSBox-X MCP" in f.read():
                    return
        except OSError:
            pass
        time.sleep(0.1)


def read_block(d, command, timeout=15.0):
    """Run one debugger command and return its reply lines."""
    fifo, _confifo, log, _ = paths(d)
    if not os.path.exists(fifo):
        ensure_daemon(d)
    if not os.path.exists(fifo):
        sys.exit(f"no mcpc daemon at {fifo}; run 'mcpc.py start' first")
    rid = str(time.time_ns())
    start = os.path.getsize(log) if os.path.exists(log) else 0
    verb = command.split()[0].upper() if command.split() else ""
    req = command if verb in CONTROL_VERBS else "EXEC " + command
    # A freshly (auto-)started daemon creates the fifo a moment before its
    # serve loop opens it for reading; opening O_WRONLY with no reader fails
    # ENXIO, so retry briefly until the daemon is attached.
    open_deadline = time.time() + max(timeout, 60)
    while True:
        try:
            fd = os.open(fifo, os.O_WRONLY | os.O_NONBLOCK)
            break
        except OSError as e:
            if e.errno not in (errno.ENXIO, errno.ENOENT):
                raise
            if time.time() > open_deadline:
                sys.exit(f"mcpc daemon not accepting commands at {fifo}")
            time.sleep(0.05)
    os.write(fd, f"{rid} {req}\n".encode())
    os.close(fd)
    deadline = time.time() + timeout
    while time.time() < deadline:
        if os.path.exists(log):
            with open(log, errors="replace") as f:
                f.seek(start)
                text = f.read()
            lines = text.splitlines()
            for i, ln in enumerate(lines):
                if ln.startswith(f"BEGIN {rid}"):
                    block = lines[i:]
                    if any(x.startswith("END ") for x in block):
                        body = []
                        for x in block[1:]:
                            if x.startswith("END "):
                                break
                            body.append(x)
                        return body
                    break
        time.sleep(0.03)
    sys.exit(f"timeout waiting for response to {command!r}")


def cmd_exec(a):
    d = state_dir(a.state_dir)
    for ln in read_block(d, a.command, a.timeout):
        print(ln)
    return 0


def cmd_watch(a):
    """Arm a read-watchpoint on a guest address, resume, let the caller
    interact (click the menu), then report every distinct reader (cs:eip).
    This answers "who converts the click into a selection event": set the
    watch on the mouse/event state and click.

    Read-watch hits are pushed asynchronously by DOSBox-X as `readwatch`
    events; the daemon drains them into the log as `# EVENT ...` lines."""
    d = state_dir(a.state_dir)
    _fifo, _cf, log, _ = paths(d)
    read_block(d, "BPMRCLEAR")
    body = read_block(d, "BPMR " + a.addr + (f" {a.len}" if a.len else ""))
    for ln in body:
        print(ln)
    if any("full" in ln for ln in body):
        return 1
    read_block(d, "run")
    start = os.path.getsize(log) if os.path.exists(log) else 0
    print(f"watching {a.addr}"
          f"{' len '+str(a.len) if a.len else ''} for {a.duration:g}s "
          f"-- interact with the guest now (click the menu) ...")
    deadline = time.time() + a.duration
    while time.time() < deadline:
        time.sleep(0.1)
    read_block(d, "BREAK")
    read_block(d, "BPMRLIST")
    # Parse the drained readwatch events streamed since we started.
    readers = {}
    total = 0
    try:
        with open(log, errors="replace") as f:
            f.seek(start)
            text = f.read()
    except OSError:
        text = ""
    for ln in text.splitlines():
        if not ln.startswith("# EVENT") or "watch=" not in ln:
            continue
        total += 1
        fields = dict(tok.split("=", 1) for tok in ln.split()[2:] if "=" in tok)
        key = (fields.get("cs"), fields.get("eip"), fields.get("addr"))
        readers[key] = readers.get(key, 0) + 1
    if not readers:
        print("no reads hit (was the guest running? did you click?)")
        return 0
    print(f"{total} read(s); distinct reader sites (cs:eip -> count):")
    for (cs, eip, addr), n in sorted(readers.items(), key=lambda kv: -kv[1]):
        print(f"  {cs}:{eip}  addr={addr}  x{n}")
    return 0


def state_cwd(d):
    try:
        with open(os.path.join(d, "cwd")) as f:
            cwd = f.read().strip()
            if cwd:
                return cwd
    except OSError:
        pass
    return os.getcwd()


def parse_addr(text):
    """seg:off / 0xHEX / HEX / decimal -> (linear, seg, off)."""
    if ":" in text:
        seg_s, off_s = text.split(":", 1)
        seg = int(seg_s, 16)
        off = int(off_s, 16)
        return seg * 16 + off, seg, off
    try:
        value = int(text, 0)
    except ValueError:
        value = int(text, 16)
    return value, value >> 4, value & 0xF


def wait_dump(cwd, name, timeout=8.0):
    """MEMDUMPBIN writes `name` into the DOSBox CWD (the debugger may
    upper-case it, so match case-insensitively). Returns the bytes."""
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            entries = os.listdir(cwd)
        except OSError:
            entries = []
        for entry in entries:
            if entry.lower() == name.lower():
                path = os.path.join(cwd, entry)
                try:
                    data = open(path, "rb").read()
                except OSError:
                    data = b""
                try:
                    os.unlink(path)
                except OSError:
                    pass
                return data
        time.sleep(0.02)
    sys.exit(f"dump file {name} did not appear in {cwd}")


def mem_dump(d, linear, length, chunk=0x8000):
    """Dump guest bytes at a linear address (< 1 MB; MEMDUMPBIN is seg:off)."""
    cwd = state_cwd(d)
    out = bytearray()
    done = 0
    index = 0
    while done < length:
        take = min(chunk, length - done)
        addr = linear + done
        if addr > 0xFFFFF:
            sys.exit("mem_dump: address above 1 MB (use BPLM/SMV for high memory)")
        seg, off = (addr >> 4) & 0xFFFF, addr & 0xF
        name = f"MCP{index:03d}.BIN"
        read_block(d, f"MEMDUMPBIN {seg:04X}:{off:04X} {take:X} {name}")
        data = wait_dump(cwd, name)
        if len(data) < take:
            sys.exit(f"mem_dump: short dump at {addr:#x} ({len(data)}/{take})")
        out += data[:take]
        done += take
        index += 1
    return bytes(out)


def cmd_read(a):
    d = state_dir(a.state_dir)
    linear, _seg, _off = parse_addr(a.addr)
    data = mem_dump(d, linear, a.length)
    if a.out:
        with open(a.out, "wb") as f:
            f.write(data)
        print(f"{len(data)} bytes -> {a.out}")
        return 0
    for row in range(0, len(data), 16):
        chunk = data[row:row + 16]
        hexs = " ".join(f"{b:02x}" for b in chunk)
        text = "".join(chr(b) if 32 <= b < 127 else "." for b in chunk)
        print(f"{linear + row:07x}  {hexs:<47}  {text}")
    return 0


def cmd_write(a):
    d = state_dir(a.state_dir)
    linear, _seg, _off = parse_addr(a.addr)
    try:
        data = bytes.fromhex(a.hex.replace(" ", "").replace(",", ""))
    except ValueError:
        sys.exit("write: expected hex bytes, e.g. \"04 ff\"")
    if not data:
        sys.exit("write: empty payload")
    vals = " ".join(f"{b:02X}" for b in data)
    for ln in read_block(d, f"SMV {linear:X} {vals}"):
        print(ln)
    return 0


def cmd_find(a):
    d = state_dir(a.state_dir)
    try:
        needle = bytes.fromhex(a.pattern.replace(" ", "").replace(",", ""))
    except ValueError:
        sys.exit("find: expected hex bytes")
    start = parse_addr(a.start)[0] if a.start else 0
    length = a.length if a.length else 0x100000 - start
    data = mem_dump(d, start, length)
    hits = []
    pos = data.find(needle)
    while pos >= 0:
        hits.append(start + pos)
        pos = data.find(needle, pos + 1)
    for h in hits[:a.limit]:
        print(f"{h:#08x}  {h >> 4:04x}:{h & 0xF:04x}")
    if len(hits) > a.limit:
        print(f"... {len(hits) - a.limit} more")
    return 0 if hits else 1


def dac_palette(d):
    """Parse `VGA DACPAL` into 256 (r,g,b) triples, scaled to 0..255."""
    values = []
    for ln in read_block(d, "VGA DACPAL"):
        ln = ln.strip()
        if not ln or ":" not in ln:
            continue
        head, _, rest = ln.partition(":")
        try:
            index = int(head, 16)
        except ValueError:
            continue
        for item in rest.replace("-", " ").split():
            if len(item) == 6:
                try:
                    r, g, b = int(item[0:2], 16), int(item[2:4], 16), int(item[4:6], 16)
                except ValueError:
                    continue
                conv = lambda v: (v << 2) | (v >> 4)
                values.append((index, conv(r), conv(g), conv(b)))
                index += 1
    if len(values) < 256:
        sys.exit(f"dac_palette: got {len(values)} entries, need 256")
    pal = [(0, 0, 0)] * 256
    for i, r, g, b in values:
        if 0 <= i < 256:
            pal[i] = (r, g, b)
    return pal


def write_png(path, width, height, rgb):
    """Minimal RGB PNG writer (stdlib only)."""
    import struct
    import zlib

    raw = bytearray()
    for y in range(height):
        raw.append(0)
        raw += rgb[y * width * 3:(y + 1) * width * 3]

    def chunk(tag, payload):
        return (struct.pack(">I", len(payload)) + tag + payload +
                struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def cmd_shot(a):
    d = state_dir(a.state_dir)
    width, height = a.width, a.height
    data = mem_dump(d, 0xA0000, width * height)
    pal = dac_palette(d)
    rgb = bytearray()
    for index in data:
        r, g, b = pal[index]
        rgb += bytes((r, g, b))
    write_png(a.out, width, height, bytes(rgb))
    print(f"{width}x{height} -> {a.out}")
    return 0


def cmd_screenshot(a):
    """Capture the real framebuffer from DOSBox's own VGA renderer (all
    planes, so Mode-X comes out correct). The MCP SCREENSHOT verb arms a raw
    capture that is written at the next vsync; we poll for the file, like
    MEMDUMPBIN. The path must be an absolute host path DOSBox can fopen()."""
    d = state_dir(a.state_dir)
    out = os.path.abspath(a.out)
    try:
        os.unlink(out)
    except OSError:
        pass
    body = read_block(d, f"SCREENSHOT {out}")
    if any("not supported" in ln for ln in body):
        sys.exit("screenshot not supported in the current video mode")
    deadline = time.time() + a.timeout
    while time.time() < deadline:
        if os.path.exists(out) and os.path.getsize(out) > 0:
            size = os.path.getsize(out)
            time.sleep(0.05)  # let the writer finish flushing
            if os.path.getsize(out) == size:
                print(f"{out} ({size} bytes)")
                return 0
        time.sleep(0.05)
    sys.exit(f"screenshot did not appear at {out}")


def cmd_regs(a):
    d = state_dir(a.state_dir)
    for ln in read_block(d, "CPU"):
        print(ln)
    return 0


def cmd_key(a):
    d = state_dir(a.state_dir)
    payload = a.name if not a.mode else f"{a.name} {a.mode}"
    for ln in read_block(d, f"KEY {payload}"):
        print(ln)
    return 0


def cmd_mouse(a):
    """Place the guest pointer at absolute INT 33h pixels.

    The MCP verb now also queues a motion event (see the 0005 patch), so a
    guest that polls INT 33h function 3 -- Dark Sun does -- sees the move
    immediately, not only in the press record written by MOUSEBUTTON."""
    d = state_dir(a.state_dir)
    for ln in read_block(d, f"MOUSEMOVE {a.x} {a.y}"):
        print(ln)
    return 0


def mouse_move(d, x, y):
    """Move only (no click); usable as a helper from other scripts."""
    return read_block(d, f"MOUSEMOVE {x} {y}")


def cmd_mousestate(a):
    d = state_dir(a.state_dir)
    for ln in read_block(d, "MOUSESTATE"):
        print(ln)
    return 0


def cmd_button(a):
    d = state_dir(a.state_dir)
    for ln in read_block(d, f"MOUSEBUTTON {a.which} {a.state}"):
        print(ln)
    return 0


def cmd_click(a):
    """A press the guest can sample: the emulated mouse state is polled once
    per frame, so the button stays down for --hold seconds."""
    d = state_dir(a.state_dir)
    for ln in read_block(d, f"MOUSEMOVE {a.x} {a.y}"):
        print(ln)
    time.sleep(0.05)
    for ln in read_block(d, f"MOUSEBUTTON {a.which} down"):
        print(ln)
    time.sleep(a.hold)
    for ln in read_block(d, f"MOUSEBUTTON {a.which} up"):
        print(ln)
    return 0


def cmd_drag(a):
    """Press at (x1,y1), walk the pointer to (x2,y2) with the button held,
    then release. DS1 equip/loot is drag-and-drop only: a click on the item
    just selects it, and the drop target decides what happens (portrait =
    equip, world = drop on the ground, unit = give/loot)."""
    d = state_dir(a.state_dir)
    for ln in read_block(d, f"MOUSEMOVE {a.x1} {a.y1}"):
        print(ln)
    time.sleep(0.08)
    for ln in read_block(d, f"MOUSEBUTTON {a.which} down"):
        print(ln)
    time.sleep(a.hold)
    steps = max(2, a.steps)
    for i in range(1, steps + 1):
        x = a.x1 + (a.x2 - a.x1) * i // steps
        y = a.y1 + (a.y2 - a.y1) * i // steps
        for ln in read_block(d, f"MOUSEMOVE {x} {y}"):
            print(ln)
        time.sleep(a.step_delay)
    time.sleep(a.hold)
    for ln in read_block(d, f"MOUSEBUTTON {a.which} up"):
        print(ln)
    return 0


def cmd_pickplace(a):
    """DS1's item gesture is pick-and-place, not press-drag: click the item
    (it attaches to the cursor and valid targets highlight), move, then click
    the target. The same two clicks move an item between characters - the
    second click on a portrait drops it into that inventory."""
    d = state_dir(a.state_dir)
    for ln in read_block(d, f"MOUSEMOVE {a.x1} {a.y1}"):
        print(ln)
    time.sleep(0.08)
    for ln in read_block(d, f"MOUSEBUTTON {a.which} down"):
        print(ln)
    time.sleep(a.hold)
    for ln in read_block(d, f"MOUSEBUTTON {a.which} up"):
        print(ln)
    time.sleep(a.gap)
    steps = max(2, a.steps)
    for i in range(1, steps + 1):
        x = a.x1 + (a.x2 - a.x1) * i // steps
        y = a.y1 + (a.y2 - a.y1) * i // steps
        for ln in read_block(d, f"MOUSEMOVE {x} {y}"):
            print(ln)
        time.sleep(a.step_delay)
    time.sleep(a.gap)
    for ln in read_block(d, f"MOUSEBUTTON {a.which} down"):
        print(ln)
    time.sleep(a.hold)
    for ln in read_block(d, f"MOUSEBUTTON {a.which} up"):
        print(ln)
    return 0


def cmd_type(a):
    d = state_dir(a.state_dir)
    for ln in read_block(d, f"TYPE {a.text}"):
        print(ln)
    return 0


def cmd_state(a, save):
    d = state_dir(a.state_dir)
    verb = "SAVESTATE" if save else "LOADSTATE"
    for ln in read_block(d, f"{verb} {a.slot}", timeout=a.timeout):
        print(ln)
    return 0


def cmd_writebin(a):
    d = state_dir(a.state_dir)
    path = os.path.abspath(a.file)
    for ln in read_block(d, f"WRITEBIN {path} {a.addr}", timeout=a.timeout):
        print(ln)
    return 0


def cmd_run(a):
    return cmd_console(argparse.Namespace(state_dir=a.state_dir, text="RUN"))


def cmd_stop(a):
    d = state_dir(a.state_dir)
    fifo, _confifo, log, pidfile = paths(d)
    if os.path.exists(fifo):
        fd = os.open(fifo, os.O_WRONLY | os.O_NONBLOCK)
        os.write(fd, b"SHUTDOWN\n")
        os.close(fd)
    if os.path.exists(pidfile):
        try:
            os.kill(int(open(pidfile).read().strip()), signal.SIGTERM)
        except (ProcessLookupError, ValueError):
            pass


def cmd_status(a):
    d = state_dir(a.state_dir)
    fifo, confifo, log, pidfile = paths(d)
    pid = None
    if os.path.exists(pidfile):
        pid = open(pidfile).read().strip()
    alive = False
    if pid:
        try:
            os.kill(int(pid), 0)
            alive = True
        except (ProcessLookupError, ValueError):
            pass
    print(f"state-dir: {d}\nfifo: {os.path.exists(fifo)}\n"
          f"console: {os.path.exists(confifo)}\n"
          f"pid: {pid or '-'} ({'running' if alive else 'stopped'})")
    if os.path.exists(log):
        with open(log, errors="replace") as f:
            print("--- log tail ---")
            print("".join(f.readlines()[-15:]), end="")


def cmd_console(a):
    d = state_dir(a.state_dir)
    _fifo, confifo, _log, _pid = paths(d)
    if not os.path.exists(confifo):
        sys.exit("no mcpc daemon running")
    fd = os.open(confifo, os.O_WRONLY | os.O_NONBLOCK)
    os.write(fd, (a.text + "\r").encode())
    os.close(fd)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--state-dir", default=None,
                        help="daemon state dir (default $TMPDIR/dosbox-mcp)")

    st = sub.add_parser("start", parents=[common],
                        help="run the control server + DOSBox-X")
    st.add_argument("--port", type=int, default=DEFAULT_PORT)
    st.add_argument("--conf", action="append", default=[])
    st.add_argument("--set", dest="set_opt", action="append", default=[],
                    help="passed as -set KEY=VALUE to dosbox-x")
    st.add_argument("--dbx", default=None)
    st.add_argument("--cwd", default=None)
    st.add_argument("--dummy", action="store_true",
                    help="headless SDL dummy video/audio")
    st.add_argument("--break-start", action="store_true",
                    help="enter the debugger before the first instruction")
    st.add_argument("--no-pty", dest="pty", action="store_false",
                    help="run without a console pty (debugger RUN will not resume)")
    st.add_argument("--connect-timeout", type=float, default=60)
    st.add_argument("--detach", action="store_true",
                    help="fork into the background and return once ready "
                         "(so you never manage a foreground daemon)")
    st.add_argument("-c", dest="cmd", action="append", default=[],
                    help="EXEC command to run once connected")
    st.add_argument("rest", nargs=argparse.REMAINDER,
                    help="extra dosbox-x args (after --)")
    st.set_defaults(func=cmd_start)

    ex = sub.add_parser("exec", parents=[common], help="run one debugger command")
    ex.add_argument("command")
    ex.add_argument("--timeout", type=float, default=15)
    ex.set_defaults(func=cmd_exec)

    co = sub.add_parser("console", parents=[common],
                        help="type a debugger command into the DOSBox-X pty")
    co.add_argument("text")
    co.set_defaults(func=cmd_console)

    def auto_int(text):
        try:
            return int(text, 0)
        except ValueError:
            return int(text, 16)

    rd = sub.add_parser("read", parents=[common], help="dump guest memory")
    rd.add_argument("addr", help="seg:off, 0xHEX or HEX")
    rd.add_argument("length", nargs="?", type=auto_int, default=64)
    rd.add_argument("--out", default=None, help="write raw bytes to this file")
    rd.set_defaults(func=cmd_read)

    wr = sub.add_parser("write", parents=[common], help="set guest memory")
    wr.add_argument("addr", help="seg:off, 0xHEX or HEX")
    wr.add_argument("hex", help="hex bytes, e.g. \"04 ff\"")
    wr.set_defaults(func=cmd_write)

    fd = sub.add_parser("find", parents=[common], help="search guest memory")
    fd.add_argument("pattern", help="hex bytes")
    fd.add_argument("--start", default=None)
    fd.add_argument("--len", dest="length", type=auto_int, default=0)
    fd.add_argument("--limit", type=int, default=32)
    fd.set_defaults(func=cmd_find)

    sh = sub.add_parser("shot", parents=[common], help="VGA frame -> PNG")
    sh.add_argument("out")
    sh.add_argument("--width", type=int, default=320)
    sh.add_argument("--height", type=int, default=200)
    sh.set_defaults(func=cmd_shot)

    ss = sub.add_parser("screenshot", parents=[common],
                        help="real framebuffer -> PNG (correct for Mode-X)")
    ss.add_argument("out")
    ss.add_argument("--timeout", type=float, default=5.0)
    ss.set_defaults(func=cmd_screenshot)

    wa = sub.add_parser("watch", parents=[common],
                        help="report who reads a guest address (read-watch)")
    wa.add_argument("addr", help="seg:off or linear (0x...)")
    wa.add_argument("len", nargs="?", type=lambda s: int(s, 0), default=None,
                    help="watch length in bytes (default 1)")
    wa.add_argument("--duration", type=float, default=5.0,
                    help="seconds to watch while you interact")
    wa.set_defaults(func=cmd_watch)

    rg = sub.add_parser("regs", parents=[common], help="CPU register dump")
    rg.set_defaults(func=cmd_regs)

    rn = sub.add_parser("run", parents=[common], help="resume execution (RUN)")
    rn.set_defaults(func=cmd_run)

    ky = sub.add_parser("key", parents=[common], help="inject one key")
    ky.add_argument("name", help="enter, esc, space, up, a, 0, f1, ...")
    ky.add_argument("mode", nargs="?", choices=["down", "up"], default=None)
    ky.set_defaults(func=cmd_key)

    ty = sub.add_parser("type", parents=[common], help="type a string")
    ty.add_argument("text")
    ty.set_defaults(func=cmd_type)

    mo = sub.add_parser("mouse", parents=[common],
                        help="place the guest pointer (INT 33h pixels)")
    mo.add_argument("x", type=int)
    mo.add_argument("y", type=int)
    mo.set_defaults(func=cmd_mouse)

    ms = sub.add_parser("mousestate", parents=[common],
                        help="report guest pointer and button mask")
    ms.set_defaults(func=cmd_mousestate)

    bt = sub.add_parser("button", parents=[common],
                        help="press or release a guest mouse button")
    bt.add_argument("which", nargs="?", default="left",
                    choices=["left", "right", "middle"])
    bt.add_argument("state", choices=["down", "up"])
    bt.set_defaults(func=cmd_button)

    ck = sub.add_parser("click", parents=[common],
                        help="move, press and release (held for --hold ms)")
    ck.add_argument("x", type=int)
    ck.add_argument("y", type=int)
    ck.add_argument("which", nargs="?", default="left",
                    choices=["left", "right", "middle"])
    ck.add_argument("--hold", type=float, default=0.12)
    ck.set_defaults(func=cmd_click)

    dg = sub.add_parser("drag", parents=[common],
                        help="press at one point, move with the button held, release")
    dg.add_argument("x1", type=int)
    dg.add_argument("y1", type=int)
    dg.add_argument("x2", type=int)
    dg.add_argument("y2", type=int)
    dg.add_argument("which", nargs="?", default="left",
                    choices=["left", "right", "middle"])
    dg.add_argument("--hold", type=float, default=0.15)
    dg.add_argument("--steps", type=int, default=6)
    dg.add_argument("--step-delay", type=float, default=0.04)
    dg.set_defaults(func=cmd_drag)

    pp = sub.add_parser("pickplace", parents=[common],
                        help="click item, then click the target (DS1 item move)")
    pp.add_argument("x1", type=int)
    pp.add_argument("y1", type=int)
    pp.add_argument("x2", type=int)
    pp.add_argument("y2", type=int)
    pp.add_argument("which", nargs="?", default="left",
                    choices=["left", "right", "middle"])
    pp.add_argument("--hold", type=float, default=0.12)
    pp.add_argument("--gap", type=float, default=0.45)
    pp.add_argument("--steps", type=int, default=5)
    pp.add_argument("--step-delay", type=float, default=0.05)
    pp.set_defaults(func=cmd_pickplace)

    ls = sub.add_parser("loadstate", parents=[common], help="load a save state")
    ls.add_argument("slot", type=int)
    ls.add_argument("--timeout", type=float, default=60)
    ls.set_defaults(func=lambda a: cmd_state(a, False))

    ss = sub.add_parser("savestate", parents=[common], help="save a save state")
    ss.add_argument("slot", type=int)
    ss.add_argument("--timeout", type=float, default=60)
    ss.set_defaults(func=lambda a: cmd_state(a, True))

    wb = sub.add_parser("writebin", parents=[common],
                        help="copy a host file into guest memory")
    wb.add_argument("file")
    wb.add_argument("addr", help="segment:offset")
    wb.add_argument("--timeout", type=float, default=30)
    wb.set_defaults(func=cmd_writebin)

    sp = sub.add_parser("stop", parents=[common])
    sp.set_defaults(func=cmd_stop)
    sq = sub.add_parser("status", parents=[common])
    sq.set_defaults(func=cmd_status)

    a = ap.parse_args()
    if a.cmd == "start" and a.rest and a.rest[0] == "--":
        a.rest = a.rest[1:]
    a.func(a)


if __name__ == "__main__":
    main()
