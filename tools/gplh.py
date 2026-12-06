#!/usr/bin/env python3
"""gplh.py — GPL behaviour harness (file-safe, no DOS).

Feed hand-crafted GPL bytecode to opends' VM and read what it does. This is
the "Task A" corpus-inference harness: it proves how *opends* interprets a
byte sequence (operand grammar, operator association, fixed-param arity,
request-arm routing), which is enough to pin the decoder contract and find
VM/decoder disagreements. (Task B — the real DSUN.EXE as ground truth —
is a separate oracle wrapper; see tools/debug/.)

Design goals
  * NEVER write the original game data. Every run reads a template
    GPLDATA.GFF once and writes an injected copy under --work (default a
    temp dir). The original path is only ever opened read-only.
  * One probe = "these bytes, run here, show me the decoded form + trace".
  * The encoder is a tiny infix GPL corrector: operands are 0x8F <byte>
    (signed immediate) or the 14-bit form; operators 0xD1..0xDF; statements
    start with an opcode. Encodings are validated by gpldis before running.

Usage
  gplh.py decode '22 8f 06 d2 8f 02 00'        # gpldis only
  gplh.py run   '22 8f 06 d2 8f 02 00' [--entry 0] [--steps 1000]
  gplh.py expr  6-2-1                          # -> request <expr>,0,0,0 (reveals value)
  gplh.py script probe.txt                     # each line: bytes or @expr
  gplh.py value '6-2-1'                        # prints the accumulator

Environment / paths
  GPLH_DATA      template GPLDATA.GFF (default: game install)
  GPLH_CHUNK     template chunk id to overwrite (default 9)
  GPLH_ENTRY     entry offset (default 0 — MUST be 0 for a whole-chunk run;
                 entry 1 skips the first opcode and desyncs)
  GPLH_WORK      scratch dir for injected copies (default /tmp/gplh)
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.environ.get("GPLH_BUILD", os.path.join(ROOT, "build"))
DATA = os.environ.get(
    "GPLH_DATA", os.path.expanduser("~/decomp/GoG/SL/data/GPLDATA.GFF"))
CHUNK = int(os.environ.get("GPLH_CHUNK", "9"))
ENTRY = int(os.environ.get("GPLH_ENTRY", "0"))
WORK = os.environ.get("GPLH_WORK", "/tmp/gplh")

# --- GPL operand / operator encoding ------------------------------------
# From engine/src/gpl/gpl.c + gplvm.c: expressions are INFIX —
#   <operand> <operator> <operand> <operator> ...
# where an operator (0xD1..0xDF) says "apply me to the next operand".
# An immediate operand is 0x8F <signed byte>. A bare 14-bit immediate is
# a single byte <0x80.
OPERATORS = {
    "+": 0xD1, "-": 0xD2, "*": 0xD3, "/": 0xD4,
    "&&": 0xD5, "||": 0xD6,              # And / Or (bitwise per gplvm.c)
    "==": 0xD7, "!=": 0xD8, ">": 0xD9, "<": 0xDA,
    ">=": 0xDB, "<=": 0xDC, "&": 0xDD, "|": 0xDE, "&~": 0xDF,
}
NAME = {v: k for k, v in OPERATORS.items()}
END = 0x00  # gpl zero: stops the run


def imm(n):
    """Encode an integer operand. 0x8F <byte> for values a byte holds
    (sign-extended); otherwise the 14-bit form for 0..0x7FFE."""
    if -128 <= n <= 127:
        return bytes([0x8F, n & 0xFF])
    if 0 <= n <= 0x7FFE:
        return bytes([(n >> 8) & 0x7F, n & 0xFF])
    raise ValueError("operand out of immediate range: %d" % n)


def encode_expr(expr):
    """Turn an infix expression string like '6-2-1' or '5+3*2' into GPL
    bytes. Left-to-right, no precedence (matching the VM's evaluator). Only
    + - * / & | == != < > <= >= and integer literals."""
    toks = re.findall(r"\d+|&&|\|\||&~|==|!=|>=|<=|[-+*/&|<>]", expr)
    out = bytearray()
    want_operand = True
    for t in toks:
        if t.isdigit():
            if not want_operand:
                raise ValueError("two operands in a row: %r" % expr)
            out += imm(int(t))
            want_operand = False
        else:
            if want_operand:
                raise ValueError("operator with no left operand: %r" % expr)
            op = t if t in OPERATORS else {
                "&": "&", "|": "|", "&&": "&&", "||": "||"}.get(t, t)
            if op not in OPERATORS:
                raise ValueError("unknown operator %r" % t)
            out.append(OPERATORS[op])
            want_operand = True
    if want_operand:
        raise ValueError("dangling operator: %r" % expr)
    return bytes(out)


def parse_bytes(s):
    s = re.sub(r"0x", "", s.strip())
    return bytes(int(t, 16) for t in s.split())


# --- tool plumbing -------------------------------------------------------
def tool(name):
    p = os.path.join(BUILD, name)
    if not os.access(p, os.X_OK):
        sys.exit("gplh: missing %s (build with: cmake --build build)" % p)
    return p


def inject(payload, workdir):
    """Write `payload` as CHUNK into a fresh copy of the template.
    The template is opened read-only by gplinject; never modified."""
    os.makedirs(workdir, exist_ok=True)
    pfile = os.path.join(workdir, "payload.gpl")
    outfile = os.path.join(workdir, "injected.gff")
    with open(pfile, "wb") as fp:
        fp.write(payload)
    r = subprocess.run(
        [tool("gplinject"), DATA, outfile, "GPL ", str(CHUNK), pfile],
        capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("gplh: inject failed:\n" + r.stderr.strip())
    return outfile


def disasm(gff):
    r = subprocess.run([tool("gpldis"), gff, str(CHUNK)],
                       capture_output=True, text=True)
    return r.stdout + r.stderr


def run(gff, entry, steps):
    r = subprocess.run([tool("gplrun"), gff, str(CHUNK), str(entry),
                        str(steps)], capture_output=True, text=True)
    return (r.stdout + r.stderr).strip()


# --- commands ------------------------------------------------------------
def cmd_decode(a):
    gff = inject(parse_bytes(a.bytes), a.work)
    print(disasm(gff).strip())


def cmd_run(a):
    gff = inject(parse_bytes(a.bytes), a.work)
    entry = ENTRY if a.entry is None else a.entry
    print("--- decode ---")
    print(disasm(gff).strip())
    print("--- run (entry %d) ---" % entry)
    print(run(gff, entry, a.steps))


def cmd_expr(a):
    # Reveal an expression's value: request(expr, 0, 0, 0) prints code=value
    body = bytes([0x22]) + encode_expr(a.expr) + imm(0) + imm(0) + imm(0) + bytes([END])
    gff = inject(body, a.work)
    print("--- decode ---")
    print(disasm(gff).strip())
    print("--- run ---")
    print(run(gff, ENTRY, 100))


def cmd_value(a):
    body = bytes([0x22]) + encode_expr(a.expr) + imm(0) + imm(0) + imm(0) + bytes([END])
    gff = inject(body, a.work)
    out = run(gff, ENTRY, 100)
    m = re.search(r"request\s+(-?\d+)\s+\(", out)
    if m:
        print(m.group(1))
    else:
        sys.exit("gplh: could not read value from:\n" + out)


def cmd_script(a):
    work = a.work
    for i, line in enumerate(open(a.path)):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        print("== line %d: %s" % (i + 1, line))
        if line.startswith("@"):
            body = (bytes([0x22]) + encode_expr(line[1:]) + imm(0) + imm(0) +
                    imm(0) + bytes([END]))
        else:
            body = parse_bytes(line)
        d = os.path.join(work, "s%d" % i)
        gff = inject(body, d)
        print(disasm(gff).strip())
        print(run(gff, ENTRY, a.steps))
        print()


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--work", default=WORK)
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("decode", help="disassemble crafted bytes")
    p.add_argument("bytes")
    p.set_defaults(fn=cmd_decode)

    p = sub.add_parser("run", help="disassemble + execute")
    p.add_argument("bytes")
    p.add_argument("--entry", type=int)
    p.add_argument("--steps", type=int, default=1000)
    p.set_defaults(fn=cmd_run)

    p = sub.add_parser("expr", help="reveal an infix expression's value")
    p.add_argument("expr")
    p.set_defaults(fn=cmd_expr)

    p = sub.add_parser("value", help="print just an expression's value")
    p.add_argument("expr")
    p.set_defaults(fn=cmd_value)

    p = sub.add_parser("script", help="run a file of probes (hex or @expr)")
    p.add_argument("path")
    p.add_argument("--steps", type=int, default=1000)
    p.set_defaults(fn=cmd_script)

    a = ap.parse_args()
    if not os.path.exists(DATA):
        sys.exit("gplh: template not found: %s (set GPLH_DATA)" % DATA)
    a.fn(a)


if __name__ == "__main__":
    main()
