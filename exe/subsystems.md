---
title: Engine Subsystems
---

# Engine Subsystems

Placeholder — filled as subsystems emerge from disassembly: file manager,
GFF reader, renderer, input, UI, combat, scripting/region events, audio, save.

## GPL scripting (ongoing)

The modern engine reimplements the interpreter (`engine/src/gpl/gplvm.c`)
against OpenDS `docs/gpl-vm.md`. Current semantics:

- **Control flow**: `if`/`else`/`endif` keep a 32-deep truth-byte stack
  (`else` jumps only when the matching `if` was true); `while` jumps to its
  operand when the accum is false, `wend` is an unconditional jump.
- **Compare chains**: `compare` pushes a value and clears the case mark;
  `ifcompare v,len` jumps on mismatch and sets the mark on a match;
  `orelse` jumps when marked; `cmpend` pops (7-deep).
- **Value ops**: `bitsnoop`, `nametonum`/`numtoname` (both negate),
  `rand N` = Borland LCG `seed*0x15A4E35+1`, output `(seed>>16)&0x7FFF`,
  result `0..N` inclusive.
- **Termination**: `gpl zero` (0x00), `global ret` (0x19) and `exit gpl`
  (0x31) stop the run. `local ret`/`global ret` unwind the 256-deep call
  stack; `run_code` without GFF data stops instead of dereferencing.
- Game-side opcodes still dispatch to the effects callback.

**Param table correction (2026-11-12):** the 0x50–0x5F row was off
(`tport=1, sound=4`); adopting the corpus table (`tport=5, sound=1`) makes
DS1 GPL chunk 9 decode exactly as OpenDS §5a: eight branches including
`if@0x128 -> 0x12C`, and no phantom `while@0x11C`. All 217 (SL) / 330
(WoTR) `GPL ` chunks now decode to their last byte with no gaps; remaining
unknown opcode bytes are the reserved/custom bytes and embedded data.

Still open: `retval` (`0x8C`) returns 0 rather than executing the nested
opcode, `IMMED_STRING` (`0x92`) string sinks, complex variables (`0xB1`),
menu/search/setrecord shapes, and the compare/if machines need a real
script trace to confirm (synthetic tests cover the documented semantics).

## TODO

- [ ] Locate the GFF loader in the exe.

