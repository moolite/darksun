#!/usr/bin/env python3
"""trace.py - breakpoint / single-step harness for the DOSBox-X debugger MCP.

Reusable instrumentation for probing the ORIGINAL DS1 at runtime. Talks to a
running `tools/debug/gpl-oracle.sh` / `mcpc.py start` daemon and writes every
capture to a log file.

CLI (all addresses are `SEG:OFF`, hex, no 0x):

    trace.py bp SEG:OFF [--max-hits N] [--dump SEG:OFF:LEN ...] [--regs]
                        [--resume-timeout S] [--out FILE] [--state-dir DIR]
    trace.py steps N   [--dump SEG:OFF:LEN ...] [--regs] [--out FILE]
                       [--state-dir DIR]
    trace.py dump SEG:OFF:LEN [--out FILE] [--state-dir DIR]
    trace.py regs                # one register capture
    trace.py resume [--state-dir DIR]

`--regs` (default ON for `bp`/`steps`) adds a full `EV CS IP DS ES SS` line per
record; without a bp there is nothing to stop on, so `steps` assumes the
debugger is already paused.

`--dump SEG:OFF:LEN` may be repeated; each capture reads LEN bytes at SEG:OFF
via MEMDUMPBIN (through mcpc.mem_dump) while the CPU is stopped, and prints a
hex+ASCII window.

## Verified debugger verbs this harness relies on (2026-12-07, patched build)

Everything is driven through `mcpc.py` (imported, not reimplemented):
    read_block(state_dir, cmd)  -> the response lines of one EXEC

* `BP SEG:OFF`     execution breakpoint (reply: "DEBUG: Set breakpoint at ..").
* `BPDEL *`        delete all breakpoints (used to drop the harness bp and
                   stale bps left by earlier probing).
* `BPLIST`         list; `00. BP 5C8E:0AAE`.
* `EV CS IP DS ES SS`  echo registers. Reply is TWO lines:
                       `EV of 'CS IP DS ES SS' is:`
                       `5c8e ab7 4b7a 4155 4b7a`      (space-separated hex)
  Values are read from the live CPU; while the guest RUNS they are a racy
  instantaneous sample, but once a BP fires they are the exact stop point.
* `MEMDUMPBIN SEG OFF LEN FILE`  memory dump to the DOSBox CWD (mem_dump
                   handles the file + chunking); used for `--dump`.

* **RUN (resume)**: `EXEC RUN`. Every EXEC goes through DEBUG_ExecuteCommand ->
  ParseCommand, and `RUN` is a ParseCommand verb, so it switches the emulator
  back to its normal loop (verified: the guest's CS:IP advances afterwards).
  NOTE: `mcpc.py run` is NOT usable -- it types RUN into the ncurses console
  with a CR terminator, which cbreak() reads as BACKSPACE, so it never resumes.

**Single-step is NOT an EXEC verb** -- it lives only in the interactive ncurses
debugger console, reached through the mcpc console pty (`console.fifo`):

* **Flush the input line first**: stale text accumulates there (redraws are
  partial, but every keystroke is queued). Sending ~64 backspace bytes
  (`\\x7f`) before the keys clears whatever was typed; a single `\\x7f`
  deletes one char, Ctrl-U only clears a line if ncurses is in raw mode, which
  is not guaranteed. So the harness always prefixes console input with FLUSH.
* **Single step (trace into)**: F11 = the VT sequence `ESC [ 23 ~`, then (`\\n`).
  Each request advances EXACTLY one instruction. `T`, `P`, `TRACE` are NOT
  debugger commands ("*** Debugger command not recognized"). F10 (`ESC [ 21 ~`)
  is step-over (same thing unless the current insn is a call/int/loop/rep, in
  which case it runs to the next insn).

So the wire format for a console action is: `<64 * 0x7f> + <keys>`. The
ncurses window is 120x40; the harness reads no screen text -- it uses
`EV CS IP` (via EXEC) to learn the current position, which is robust.

## BP hit model

`ControlServer_SendEvent` only fires for readwatch hits, so a plain BP is NOT
pushed as an event. Instead: resume with RUN, then poll `EV CS IP` until it
equals the bp `SEG:OFF`. Once equal, the guest is stopped at the BP.

To resume past the BP the harness deletes it (`BPDEL *`), single-steps past
the stop (one/`\\x1b[23~` advances one insn), re-sets `BP SEG:OFF`, then RUNs
again -- so a BP on a tight loop (e.g. the calibration loop) still fires on the
NEXT iteration rather than immediately re-hitting the same instruction.

## Demo (actually run end-to-end, 2026-12-07)

    tools/debug/gpl-oracle.sh start --fresh      # boot to the arena (~105 s)
    # guest-click START GAME (160,72), then CONTINUE seal (248,290) -> in game
    tools/debug/trace.py bp 0824:06B0 --max-hits 3 \
        --dump 4906:0:16 --state-dir /tmp/gplo --out /tmp/tr_demo.log

  -> /tmp/tr_demo.log:
    # bp set at 0824:06B0: DEBUG: Set breakpoint at 0824:06B0
    ## 22:20:31 hit 1/3 @ 0824:06B0
        regs CS=0824 IP=06b0 DS=4b7a ES=4b7a SS=4b7a
        dump 4906:0000 (lin 49060) 16 bytes:
          49060  01 00 00 00 00 00 00 00 22 01 00 00 00 00 00 00  ........".......
    ## 22:20:32 hit 2/3 ... (same regs + window)
    ## 22:20:34 hit 3/3 ...
    # done (3 hit(s))

  and `trace.py steps 5 --dump 4906:0:8` from the paused cpu walked
  2d55:09d2 -> 09d5 -> 09d8 -> 09db -> 09dc -> 09df, one instruction per step.

Address model note (IMPORTANT): the resident CS *segment* and the busy routine
you want to probe vary run-to-run and by scene. `0824:06B0` / `4906:0` above are
the arena's frame/input loop; the boot calibration loop was `5C30:0AAE` this
run (5C8E:0AAE in another). Discover the live address with `trace.py regs` /
sampling `EV CS IP` rather than hard-coding it. `--dump 4906:0:N` reads ES:0,
which happened to hold the loader's table; read the register you care about
from the captured `regs` line and dump relative to it.
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mcpc  # noqa: E402  (same directory)

FLUSH = b"\x7f" * 64        # clear the debugger input line
KEY_ENTER = b"\n"           # LF is ENTER in the debugger's cbreak() console
KEY_STEP_INTO = b"\x1b[23~"  # F11 -> one instruction
REGNAMES = ("CS", "IP", "DS", "ES", "SS")


class Trace:
    def __init__(self, state_dir, out, echo=True):
        self.d = mcpc.state_dir(state_dir)
        self.fifo, self.confifo, self.log, _pid = mcpc.paths(self.d)
        self.out = out
        self.fp = open(out, "a", buffering=1) if out else None
        self.echo = echo
        if self.fp:
            self.fp.write(f"# trace.py started={time.strftime('%Y-%m-%d %H:%M:%S')} "
                          f"state_dir={self.d}\n")

    # -- logging -----------------------------------------------------------
    def emit(self, text):
        if self.fp:
            self.fp.write(text + "\n")
        if self.echo:
            print(text)

    # -- debugger EXEC -----------------------------------------------------
    def exec(self, command):
        if not os.path.exists(self.fifo) and not os.path.exists(self.confifo):
            sys.exit(f"trace: no mcpc daemon in {self.d}; start the oracle "
                     f"(tools/debug/gpl-oracle.sh start) or pass --state-dir")
        return mcpc.read_block(self.d, command)

    def console(self, keys):
        """Type raw bytes (already containing FLUSH) into the debugger pty."""
        if not os.path.exists(self.confifo):
            sys.exit("trace: daemon has no console pty (mcpc.py start --no-pty?); "
                     "RUN/F11 need one")
        fd = os.open(self.confifo, os.O_WRONLY | os.O_NONBLOCK)
        try:
            os.write(fd, FLUSH + keys)
        finally:
            os.close(fd)

    # -- state -------------------------------------------------------------
    def regs(self):
        """Return {CS,IP,DS,ES,SS} from `EV ...` (values are on line 2)."""
        body = self.exec("EV " + " ".join(REGNAMES))
        values = None
        for line in body:
            line = line.strip()
            if line.startswith("EV of"):
                continue
            toks = line.split()
            if len(toks) == len(REGNAMES):
                try:
                    values = [int(t, 16) for t in toks]
                except ValueError:
                    values = None
                    continue
                break
        if not values:
            raise RuntimeError(f"could not parse `EV` reply: {body!r}")
        return dict(zip(REGNAMES, values))

    def is_paused(self):
        """Best-effort: a paused guest returns a stable CS:IP over two reads.
        A running guest changes position between samples (racy: a tight loop
        can look stable, so callers that need certainty use a BP)."""
        try:
            a = self.regs()
            time.sleep(0.15)
            b = self.regs()
        except Exception:
            return False
        return (a["CS"], a["IP"]) == (b["CS"], b["IP"])

    def parse_segoff(self, text):
        seg, _, off = text.partition(":")
        return int(seg, 16), int(off, 16)

    # -- memory dump -------------------------------------------------------
    def dump(self, spec):
        seg_s, off_s, len_s = spec.split(":")
        seg, off = int(seg_s, 16), int(off_s, 16)
        length = int(len_s, 0)
        linear = seg * 16 + off
        data = mcpc.mem_dump(self.d, linear, length)
        return {"addr": f"{seg:04X}:{off:04X}", "linear": linear,
                "data": data}

    def fmt_dump(self, d):
        out = [f"    dump {d['addr']} (lin {d['linear']:05X}) {len(d['data'])} bytes:"]
        data = d["data"]
        for row in range(0, len(data), 16):
            chunk = data[row:row + 16]
            hexs = " ".join(f"{b:02x}" for b in chunk)
            text = "".join(chr(b) if 32 <= b < 127 else "." for b in chunk)
            out.append(f"      {d['linear'] + row:05X}  {hexs:<47}  {text}")
        return "\n".join(out)

    def fmt_regs(self, r):
        return "    regs " + " ".join(f"{k}={r[k]:04x}" for k in REGNAMES)

    def record(self, tag, r, dumps):
        lines = [f"## {time.strftime('%H:%M:%S')} {tag}",
                 self.fmt_regs(r)]
        for d in dumps:
            lines.append(self.fmt_dump(d))
        return "\n".join(lines)


# -- actions ---------------------------------------------------------------

def resume(tr):
    """Resume the guest.

    `EXEC RUN` goes through DEBUG_ExecuteCommand -> ParseCommand("RUN"), which
    switches the emulator back to its normal loop (verified: the guest's CS:IP
    advances afterwards). NOTE: `mcpc.py run` is NOT usable -- it types RUN into
    the ncurses console with a CR terminator, which cbreak() reads as BACKSPACE,
    so it never resumes."""
    tr.exec("RUN")


def step_into(tr, before=None, delay=0.15, retries=3):
    """Single-step one instruction; verify CS:IP moved and retry otherwise.

    The ncurses console occasionally swallows the first F11 (it can arrive
    before the guest has finished dropping into the debugger), so a step that
    does not change CS:IP is re-sent. Returns the post-step registers."""
    for _ in range(retries + 1):
        tr.console(KEY_STEP_INTO + KEY_ENTER)
        time.sleep(delay)
        r = tr.regs()
        if before is None or (r["CS"], r["IP"]) != (before["CS"], before["IP"]):
            return r
    return r


def cmd_regs(a):
    tr = Trace(a.state_dir, a.out)
    r = tr.regs()
    tr.emit(tr.fmt_regs(r))
    return 0


def cmd_resume(a):
    tr = Trace(a.state_dir, a.out)
    resume(tr)
    tr.emit("# resumed")
    return 0


def cmd_dump(a):
    tr = Trace(a.state_dir, a.out)
    d = tr.dump(a.spec)
    tr.emit(tr.fmt_dump(d))
    return 0


def cmd_steps(a):
    tr = Trace(a.state_dir, a.out)
    if not tr.is_paused():
        sys.exit("trace: guest is not paused (no stable CS:IP). Break the "
                 "debugger first, e.g. `mcpc.py exec BREAK` or set a bp.")
    dumps = [tr.dump(s) for s in a.dump] if a.dump else []
    r = tr.regs()
    tr.emit(tr.record(f"step 0 (start)", r, dumps))
    for i in range(1, a.n + 1):
        r = step_into(tr, before=r, delay=a.delay)
        dumps = [tr.dump(s) for s in a.dump] if a.dump else []
        tr.emit(tr.record(f"step {i}", r, dumps))
    return 0


def cmd_bp(a):
    tr = Trace(a.state_dir, a.out)
    seg, off = tr.parse_segoff(a.addr)
    # BREAK first: EXEC commands are only serviced while paused, so breaking
    # now guarantees BPDEL/BP take effect at a deterministic instant (setting
    # them while the guest runs gets applied asynchronously and can miss the
    # instruction if the guest is mid-run).
    tr.exec("BREAK")
    tr.exec("BPDEL *")
    reply = tr.exec(f"BP {seg:04X}:{off:04X}")
    tr.emit(f"# bp set at {seg:04X}:{off:04X}: {' | '.join(reply)}")
    resume(tr)
    hits = 0
    last_seen = time.time()
    last = None
    while hits < a.max_hits:
        time.sleep(a.poll)
        r = tr.regs()
        last = (r["CS"], r["IP"])
        if last == (seg, off):
            hits += 1
            dumps = [tr.dump(s) for s in a.dump] if a.dump else []
            tr.emit(tr.record(f"hit {hits}/{a.max_hits} @ {seg:04X}:{off:04X}",
                              r, dumps))
            if hits >= a.max_hits:
                break
            # Resume PAST this instruction so the same BP can fire on the NEXT
            # iteration rather than immediately re-hitting the same insn:
            # drop the bp, single-step once, re-arm, RUN.
            tr.exec("BPDEL *")
            step_into(tr, before=r, delay=a.delay)
            tr.exec(f"BP {seg:04X}:{off:04X}")
            resume(tr)
            last_seen = time.time()
            continue
        if time.time() > last_seen + a.resume_timeout:
            tr.emit(f"# timeout: bp not hit within {a.resume_timeout:g}s "
                    f"(last at {last[0]:04X}:{last[1]:04X})")
            tr.emit(f"# done ({hits} hit(s))")
            return 0 if hits else 1
    tr.emit(f"# done ({hits} hit(s))")
    return 0


def main():
    ap = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--state-dir", default=None,
                        help="mcpc daemon state dir (default $TMPDIR/dosbox-mcp)")
    common.add_argument("--out", default=None,
                        help="append the record log to this file")
    ap.add_argument("--state-dir", default=argparse.SUPPRESS)
    ap.add_argument("--out", default=argparse.SUPPRESS)
    sub = ap.add_subparsers(dest="cmd", required=True)

    b = sub.add_parser("bp", parents=[common], help="breakpoint; log regs (+dumps) on every hit")
    b.add_argument("addr", help="SEG:OFF")
    b.add_argument("--max-hits", type=int, default=1)
    b.add_argument("--dump", action="append", default=[], metavar="SEG:OFF:LEN")
    b.add_argument("--regs", action="store_true", default=True,
                   help="capture EV registers (default on)")
    b.add_argument("--resume-timeout", type=float, default=30.0,
                   help="seconds to wait for a hit before giving up")
    b.add_argument("--poll", type=float, default=0.1)
    b.add_argument("--delay", type=float, default=0.15,
                   help="settle time after a single step")
    b.set_defaults(func=cmd_bp)

    s = sub.add_parser("steps", parents=[common], help="single-step N instructions")
    s.add_argument("n", type=int)
    s.add_argument("--dump", action="append", default=[], metavar="SEG:OFF:LEN")
    s.add_argument("--regs", action="store_true", default=True)
    s.add_argument("--delay", type=float, default=0.15)
    s.set_defaults(func=cmd_steps)

    d = sub.add_parser("dump", parents=[common], help="hex+ASCII memory window")
    d.add_argument("spec", metavar="SEG:OFF:LEN")
    d.set_defaults(func=cmd_dump)

    r = sub.add_parser("regs", parents=[common], help="one register capture")
    r.set_defaults(func=cmd_regs)

    rs = sub.add_parser("resume", parents=[common], help="RUN (pty console)")
    rs.set_defaults(func=cmd_resume)

    a = ap.parse_args()
    try:
        return a.func(a) or 0
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
