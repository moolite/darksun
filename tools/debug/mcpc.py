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
    mcpc.py stop
    mcpc.py status

Paths default to $TMPDIR/dosbox-mcp (or /tmp/dosbox-mcp) and can be changed
with --state-dir / $MCPC_DIR.
"""
import argparse
import fcntl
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


def serve(conn, fifo, confifo, logf, stop, master):
    buf = [b""]
    pending = []
    conn.settimeout(10)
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
            rid, cmd = line.split(" ", 1)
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
        time.sleep(0.02)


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

    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", a.port))
    srv.listen(1)
    srv.settimeout(a.connect_timeout)
    for p in (fifo, confifo):
        if os.path.exists(p):
            os.unlink(p)
    os.mkfifo(fifo, 0o600)
    os.mkfifo(confifo, 0o600)

    dbx = a.dbx or os.environ.get("MCPC_DOSBOX_X") or shutil.which("dosbox-x")
    if not dbx:
        srv.close()
        sys.exit("dosbox-x not found in PATH; pass --dbx")
    args = [dbx, "-nopromptfolder", "-nogui"]
    if a.break_start:
        args.append("-break-start")
    args += ["-set", f"mcp_server={a.port}"]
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

    stop = [False]

    def on_signal(signum, frame):
        stop[0] = True
    signal.signal(signal.SIGTERM, on_signal)
    signal.signal(signal.SIGINT, on_signal)

    try:
        conn, addr = srv.accept()
        srv.close()
        log_write(logf, f"# connected from {addr}\n")
        if a.cmd:
            fd = os.open(fifo, os.O_RDWR | os.O_NONBLOCK)
            for c in a.cmd:
                os.write(fd, (c + "\n").encode())
            os.close(fd)
        fd = os.open(fifo, os.O_RDWR | os.O_NONBLOCK)
        cfd = os.open(confifo, os.O_RDWR | os.O_NONBLOCK)
        serve(conn, fd, cfd, logf, stop, master)
    except socket.timeout:
        log_write(logf, "# timeout waiting for DOSBox-X connection\n")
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
        srv.close()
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


def cmd_exec(a):
    d = state_dir(a.state_dir)
    fifo, _confifo, log, _ = paths(d)
    if not os.path.exists(fifo):
        sys.exit(f"no mcpc daemon at {fifo}; run 'mcpc.py start' first")
    rid = str(time.time_ns())
    start = os.path.getsize(log) if os.path.exists(log) else 0
    verb = a.command.split()[0].upper() if a.command.split() else ""
    req = a.command if verb in ("PING", "BREAK", "EXEC") else "EXEC " + a.command
    fd = os.open(fifo, os.O_WRONLY | os.O_NONBLOCK)
    os.write(fd, f"{rid} {req}\n".encode())
    os.close(fd)
    end = f"END {rid}"
    deadline = time.time() + a.timeout
    shown = 0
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
                        print("\n".join(block))
                        return 0
                    break
        time.sleep(0.05)
    sys.exit(f"timeout waiting for response to {a.command!r}")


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
