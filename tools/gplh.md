# GPL behaviour harness (`gplh`) — findings

`tools/gplh` feeds hand-crafted GPL bytecode to opends' VM and prints the
decoded form (`gpldis`) plus the execution trace (`gplrun`). It never writes
the game data: it copies a template `GPLDATA.GFF` once and injects the probe
into a scratch copy (`tools/gplinject`, built on the engine's own
`gff_replace_chunk`).

## Usage
```
tools/gplh value '6-2-1'                 # prints the accumulator value
tools/gplh expr  '10/3'                  # decoded form + value
tools/gplh run   '22 8f 06 00'           # disassemble + execute raw bytes
tools/gplh decode '22 8f 06 8f 00 00'    # disassemble only
tools/gplh script probes.txt             # one probe per line (hex or @expr)
```
Env: `GPLH_DATA` (template GPLDATA.GFF), `GPLH_CHUNK` (default 9),
`GPLH_ENTRY` (default 0), `GPLH_WORK` (default /tmp/gplh).

## Encoding facts (verified by the harness, 2026-12-06)
- **Expressions are INFIX:** `<operand> <operator> <operand> <operator> …`,
  where an operator (0xD1..0xDF) applies to the NEXT operand. NOT postfix.
  (An earlier note implied postfix; the disassembler shows `6opd22opd21` for
  `8f06 d2 8f02 d2 8f01`.)
- Immediate operand = `0x8F <signed byte>` (e.g. `8f 06` = 6).
- **Evaluation is strictly LEFT-TO-RIGHT, NO precedence, NO right-
  association.** Verified values:
    `6-2-1`   = 3     (NOT 5)
    `10-3-2-1`= 4
    `100/10/2`= 5
    `2+3*4`   = 20    ((2+3)*4, not 14)
    `1||0&&0` = 0     ((1|0)&0)
  → The earlier claim "opends is right-associative (6-2-1 = 5)" is WRONG.
- And/Or are **BITWISE**: `7&3`=3, `8|1`=9, `5&~1`=4, `&&`/`||` same opcodes.
- Division is guarded: `5/0 = 0`.
- Statement = an opcode byte then its operands; a bare operand at the top
  level is NOT a statement (`step_insn` would read it as an opcode).

## Execution gotchas
- **Run whole chunks with entry 0.** `gplrun CHUNK 1` starts at byte 1,
  skipping the first opcode → "unknown opcode" desync. (The shipped chunk-9
  example works at entry 1 only because byte 0 is a `global ret`.)
- `0x18` (load accum) takes **2** fixed params; `0x22` (request) takes **4**
  (`code, object, arg2, arg3`); the first param is the visible argument in
  `gplrun`'s `on_request` output — that is how `value` reads the result.

## What this already settled
- The opends VM evaluator is left-to-right and bitwise — matching a sane
  reading of the corpus. (Still INFERRED vs DSUN: the real EXE must confirm;
  see Task B / tools/debug.)
- The decoder (gpldis) and VM (gplrun) agree on all probes above once the
  `entry` mistake is avoided — no VM/decoder disagreement remains open.

## Not (yet) covered here
- Operand grammar for variables, strings, complex (setrecord) blocks, menu/
  search bodies — these need the respective opcodes; extend the encoder as
  probes are added.
- Ground truth from DSUN.EXE — that is Task B (the oracle wrapper).
