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
- **Variable writes**: `load-variable` (`0x16`) evaluates its value and writes
  the typed variable sink; datatype bytes `>= 0x10` introduce a complex record
  write through `host->setrecord`. Treating the simple form as a read used to
  discard every `LFLG[n] = 1` in the arena-master compare chains, leaving only
  the unconditional exit response in its 15-entry menu.
- **Value ops**: `bitsnoop`, `nametonum`/`numtoname` (both negate),
  `rand N` = Borland LCG `seed*0x15A4E35+1`, output `(seed>>16)&0x7FFF`,
  result `0..N` inclusive; `passtime N` advances a game clock by `N*60`,
  `setother v` stores the OTHER-object register (accum 1), `lockdoor` sets
  its VM flag.
- **Flow / input opcodes**: `wait` (`0x62`) is FIXED with one expression
  operand and no result channel; 7+ sites execute in the DS1 corpus (GPLDATA
  chunk sweep). The operands are object/AI references (`GNAM[38]`,
  `GNAM[40]`, `GSTR[3]`, `-12`, `-41`, `3738`, `3833`), and the common
  pattern is `goxy obj, x, y` followed by `wait obj` (the script waits for
  the walk), or `wait GNAM[40]` as the else-branch of an in-LOS check.
  Disassembly of the handler (`DSUN.EXE:0xb7d5`) shows it is not a UI pause:
  it decrements a byte at `377C:0003` and, when the value goes negative,
  far-calls `4251:00B1` (the object's AI pass). The engine therefore yields
  the script on the fixed 100 ms world tick and resumes once
  `readorders(object)` reports no order (one pass minimum, 600-tick safety
  cap); there is no countdown panel. The original AI dispatch itself is not
  modeled, so this is an inferred approximation. `getyn` (`0x38`) is FIXED
  with no operands and returns 1/0 in the accumulator. Both its statement
  form and nested `RET(GETYN)` suspend for UI input; the nested form resumes
  and completes its enclosing expression. The arena escape handler
  `GPL3@1716` exercises the nested form before party travel.
- **Expression operands**: accumulator (`0x80`), immediate word (`0x90`),
  packed strings (`0x92`) and complex accesses (`0xB1..0xBF`) are all
  consumed. Complex accesses call `gpl_vm_set_fields` (object, field ids)
  and default to 0 when no resolver is installed. `LOG` (`0x2C`) consumes
  its packed string and reports the decoded text through `gpl_vm_set_text`.
- **UI / print**: `print string` (`0x4F`), `print number` (`0x50`) and
  `printnl` (`0x51`) report text through the same callback; `MatchString`
  (`0x5B`) does glob matching (`*`, `?`); `Menu` (`0x48`) parses the title
  and up to 24 entries, evaluates each enabled expression and presents only
  the available responses (default: first available entry). Callback indices
  and saved jump targets use that filtered order; the selected branch resumes
  through a LocalSub-style return. `Search` (`0x33`) and
  `SetRecord` (`0x40`) consume their documented shapes and dispatch to the
  effects callback. InputString/InputNumber/InputMoney (`0x42..0x44`) write
  into their variable sinks through `gpl_vm_set_input`.
- **String variables**: LSTR/GSTR storage (`gpl_vm_get_str`/`gpl_vm_set_str`),
  `StringCopy` (`0x0A`) and `StringCompare` (`0x5A`; result 0 when either
  operand is the accumulator).
- **Safety**: `gpl_vm_set_step_limit` caps executed instructions and
  `gpl_vm_steps` reports the count, so runaway scripts cannot hang a tool.
- **Termination**: `gpl zero` (0x00) and `exit gpl` (0x31) stop the run.
  `local ret`/`global ret` unwind the 256-deep call stack, restoring the
  caller's actual MAS/GPL code pointer; at empty stack they stop the run.
  `run_code` without GFF data still supports local returns safely.
- **Masters and party iteration**: `gpl_vm_run_master` executes `MAS/<region>`
  rather than merely scanning its triggers. `getparty(previous)` returns the
  next party handle, with `9999` as both the start and end sentinel.
- **Engine cells**: `GNAM[32..36]` are mode/x/y/aux/region, `37..40` and
  `43..44` the six current/event/query/OTHER object registers, `41` the game
  clock and `42` party money. `GETXY`, `GETPARTY` and `SETOTHER` write the
  corresponding cells; trigger dispatch fills actor/event/position context.
- **Host suspension**: a request/service callback can call
  `gpl_vm_request_suspend`; the VM stops after the instruction and resumes via
  `gpl_vm_supply_host`. `REQUEST 14` uses this to run the arena bout without
  ending the script synchronously inside the callback.
- **Dialogue END gate**: printing the engine control string `END` raises
  `GPL_GATE_END`; the UI flushes the current page and the run stays suspended
  until the reader advances. This is what prevents a following `REQUEST 14`
  arena bout from starting under the still-open speech.
- **Dialogue CLOSE / CONTINUE**: `CLOSE` is not visible text — it closes the
  text and picture windows and clears the console buffer, so the next
  visible print reopens a fresh page. The console panel carries a `hidden`
  flag: hidden panels are not rendered, which is what leaves only the
  combat card on screen during a fight. Opcode `0x2B` (`continue`) raises
  `GPL_GATE_CONTINUE`: the UI appends “Press continue” and holds the run for
  the reader, like a page beat. The end/continue gate holds are logged to
  stderr (`gplui: end gate holds on …`), which gives tests a durable marker
  even after `CLOSE` has emptied the console.
- Game-side opcodes still dispatch to the effects callback.

Engine state is supplied through `gpl_host` (`engine/include/engine/gplhost.h`):
Request (0x22) goes to `host->request`, other engine opcodes to
`host->service` (with typed `get_status`/`get_los`/`next_to`/`get_range` overrides),
and Search/SetRecord to their typed callbacks. The static
request-dispatch tables and addresses are in
[GPL host API](gpl-host-api.md).

**Param table correction (2026-11-12):** the 0x50–0x5F row was off
(`tport=1, sound=4`); adopting the corpus table (`tport=5, sound=1`) makes
DS1 GPL chunk 9 decode exactly as OpenDS §5a: eight branches including
`if@0x128 -> 0x12C`, and no phantom `while@0x11C`. All 217 (SL) / 330
(WoTR) `GPL ` chunks now decode to their last byte with no gaps; remaining
unknown opcode bytes are the reserved/custom bytes and embedded data.

Still open: the concrete complex-field numbering (built at runtime by the
original engine; resolved through `gpl_vm_set_fields`), Search/SetRecord
*semantics* (shapes are consumed and the effects hook is called, but no
query/write engine exists), and the compare/if machines need a real script
trace to confirm (synthetic tests cover the documented semantics). Menu,
input, print, MatchString and RETVAL shapes are implemented.

## Running scripts (`gplrun`)

```
gplrun GPLDATA.GFF CHUNK [ENTRY] [MAXSTEPS]
```

Runs a `GPL ` chunk in the engine VM with a step limit (default 1,000,000);
effects and decoded LOG/string text go to stderr. This is the quickest way
to smoke-test VM coverage and to see dialogue text — for example
`gplrun GPLDATA.GFF 9` executes RGN02's script and prints its lines.

`retval` (`0x8C`) is implemented as a nested inline opcode: the evaluator
parses its operands, runs the value-producing handlers, propagates the
accumulator, and yields 0 for engine-side ops (which still reach the effects
callback). Nesting is limited to 2 levels as in the original VM.

The *disassembler* used to print `retval(52)` and stop after the inner
opcode byte, which desynchronised every following instruction (`gpldis`
reported `??` and bogus operands). It now walks the inner instruction's
operands through the same decoder (with a small recursion guard), so
operand-carrying retvals decode: chunk 3's `retval(52)` is `rand(2)` and
chunk 3 now disassembles end to end with no unknown bytes. `gplast` already
modelled nested retvals; only the display path was short.

## GPL AST tooling (`gplast`)

Compiled scripts can be lifted to an editable AST and lowered back without a
source language. `engine/gplast.{c,h}` + `gplast_sexp.c` provide a total
decompiler (every input byte belongs to exactly one instruction), an
encoder, and Scheme-style s-expression I/O; `gplast_basic.c` renders the
BASIC-like presentation below; `tools/gplast.c` is the CLI.

```
gplast dump GPLDATA.GFF 9 > chunk9.sexp         # decompile to s-expressions
gplast basic GPLDATA.GFF 9                      # BASIC-like listing
gplast build chunk9.sexp chunk9.bin             # AST -> raw chunk bytes
gplast extract GPLDATA.GFF 9 chunk9.bin         # raw chunk bytes
gplast apply GPLDATA.GFF 9 chunk9.sexp out.GFF  # patch a GFF copy
gplast inject GPLDATA.GFF 2 19 0 0 0 out.GFF    # prepend request CODE,OBJ,A2,A3
gplast roundtrip GPLDATA.GFF [KIND]             # verify byte-identical codec
```

The AST is a flat instruction list (bytecode order) whose operands are
expression trees: literals (with their exact encoding `u14/i8/i16/i32/name`),
variable reads, accumulator, left-associative operator nodes, explicit
parens, packed strings, complex accesses, and nested `retval` instructions.
Instructions with shapes we do not model (reserved bytes, menu/search/
setrecord, malformed operands) keep their raw bytes, which is what makes the
codec total.

Grammar (mnemonic symbols are informational and ignored on read; `;` starts
a comment):

```
program := (gplast (length N) (insns INSN*))
INSN    := (OFF OP [NAME] CLAUSE*)
CLAUSE  := (params EXPR*) | (write TAG ID EXT HI)
         | (raw "HEX") | (text "TEXT")
EXPR    := (lit V u14|i8|i16|i32|name) | (var TAG ID EXT)
         | (acc) | (bin OP L R) | (paren E)
         | (str "TEXT" "HEX") | (cx "HEX") | (raw "HEX")
         | (ret (OP [NAME] CLAUSE*))
```

Excerpt from SL `GPL 9`:

```scheme
(gplast
  (length 554)
  (insns
    (0 25 global-ret)
    (1 24 load-accum (params (bin 213 (paren (var 13 34 0)) (paren (bin 215 (var 13 36 0) (lit 0 i8))))))
    (14 62 if (params (lit 32 u14)))
    (17 34 request (params (lit 5 i8) (lit -2002 name) (lit 0 i8) (lit 0 i8)))
    (27 22 load-variable (params (lit 1 i8)) (write 13 36 0 1))
    ...))
```

Verified: all 217 SL `GPL ` + 33 SL `MAS ` and all 330 WoTR `GPL ` chunks
decompile and recompile byte-for-byte; dump→build is exact (including chunks
with datatype tag `0x0f`). Editing literals, variable ids, and branch targets
works, and instructions can be inserted or removed: each instruction's `off`
acts as a label, relocation assigns new offsets in list order, and branch
operands whose value matches a label are rewritten (operands that don't match
a label — e.g. data regions — are left untouched). `apply` also supports
length changes: every chunk location after the edit shifts, the header's
table offset moves, the chunk length is updated in the TOC (indexed) or GFFI
secondary table (segmented), and all GFFI location tables are fixed up.
Verified by inserting 3 bytes into SL `GPL 9`: the file reopens with the same
1084-chunk census, the `if` target moves 0x20→0x23, and every other non-GFFI
chunk is byte-identical.

Targeted scripts can be authored the same way: a minimal program such as

```scheme
(gplast
  (length 0)
  (insns
    (0 34 request (params (lit 16 i8) (lit -2059 i32) (lit 3 i8) (lit 0 i8)))
    (10 34 request (params (lit 19 i8) (lit 0 i8) (lit 0 i8) (lit 0 i8)))
    (20 49 exit-gpl)))
```

compiles through `gpl_ast_read_sexp` + `gpl_ast_compile` and runs in the VM.
`tests/test_gplvm.c` uses exactly this path to verify that request 16 and 19
reach the host with the expected object/arguments. This gives us a reusable
way to exercise specific host callbacks without patching game data.

`gplast inject GPLDATA.GFF CHUNK CODE OBJECT A2 A3 OUT.GFF` inserts one
`request` instruction at the chunk entry (after the leading placeholder
`global-ret` at offset 0), relocates every branch whose operand matches an
existing label, and writes a patched GFF. This is the scripted runtime-probe
path: run the result with `gplrun OUT.GFF CHUNK 1`, which executes the
injected request before the original path.

`gplast inject-award GFF KIND CHUNK OBJECT AMOUNT OUT.GFF` does the same for
the engine's **award** opcode (0x21, not a request): it prepends
`award OBJECT, AMOUNT` to any chunk kind (`GPL` or `MAS`) and relocates the
branches. Used to probe the native award/level-up handler in the original:
for example, injecting `award 32766, 4300` into the arena region master
(`MAS 0x2A`) makes a new game grant 4300 XP per member on region entry. The
injected operand uses the corpus' U14 immediate encoding (two bytes), not
the tagged IMM16 form.

### BASIC-like reading

The opcode shapes also read naturally as a structured BASIC-like script,
which is plausible for a 1993 SSI-era scripting system (probable lineage;
the bytecode alone cannot prove the original source syntax). This is a
presentation only: s-expressions remain the exact round-trip form.

```basic
SUB TalkToGuard
  IF PartyCount(2) > 0 THEN
    PRINT "Halt! State your business."
    REQUEST 16, guard, 3, 0
    choice = MENU("Yes", "No")
    IF choice = 1 THEN
      REQUEST 19
    ELSE
      REQUEST 35, guard, 0, 0
    END IF
  END IF
END SUB
```

| GPL opcode | BASIC-like construct |
|---|---|
| `0x3E if`, `0x3F else`, `0x67 endif` | `IF ... THEN` / `ELSE` / `END IF` |
| `0x63 while`, `0x64 wend` | `WHILE ... WEND` (both take branch targets:
  wend jumps back to its `while`; the mnemonic table's 0x61 is `cmpend`) |
| `0x12 jump` | `GOTO label` |
| `0x13 local-sub`, `0x15 local-ret` | local `GOSUB` / `RETURN` |
| `0x14 global-sub`, `0x19 global-ret` | global procedure call / `RETURN` |
| `0x22 request` | engine call, `REQUEST code, object, a2, a3` |
| `0x4F/0x50/0x51` | `PRINT` string / number / newline |
| `0x42..0x44` | `INPUT` string / number / money |
| `0x48 menu` | `MENU(...)` expression |
| `0x33 search`, `0x40 setrecord` | record/query helpers |

This presentation is implemented as `gpl_ast_write_basic`
(`engine/src/gpl/gplast_basic.c`): IF/WHILE take the condition from the
accumulator loaded immediately before ("?" otherwise), GOTO/GOSUB label
their targets `Lxxxx` (hex byte offsets, like the disassembler), 0x18
loads print `ACC = expr`, 0x16 writes print `GFLG[n] = expr`, and
unmapped shapes render one honest line per instruction (raw bytes kept
as `REM`), so a listing always covers the whole chunk — including data
tails the disassembler stops at. Binary operator tokens print infix as
`opdN` matching `gpldis`; their arithmetic meaning is not established.
Unit-tested in `tests/test_gplast.c` (`basic_listing`, exact-text
assertion on a synthetic structured chunk).

The fit is not perfect: the VM is typed (`flag`/`number`/`string` and
global/local views), has no `FOR`/`NEXT`, arrays or line numbers, and keeps
complex record access in custom operands. A C-like or Pascal-like source
compiler could also emit these shapes, so the BASIC reading should be treated
as a useful mental model, not established provenance.

This presentation is implemented as `gpl_ast_write_basic`
(`engine/src/gpl/gplast_basic.c`), and the whole corpus decodes through it:
after modelling the payload shapes below, all 217 `GPL ` chunks (~64k
instructions) decompile with **zero** raw fallback bytes (previously 21.6k
bytes of raw instructions — mostly mis-sync debris the walk produced after
a payload it could not read).

Payload shapes that had to be modelled (operand encodings per the VM,
`engine/gplvm.c`):

- **`0x48 menu`** (582 sites): title string operand, then `(label string,
  target expr, enabled expr)*` until the `0x4A` terminator. The AST keeps
  the tail as exact raw bytes (round-trip-safe) plus a decoded label
  summary for the listings.
- **`0x33 search`** (175): condition expr, 2-byte range, then field
  entries — the first entry has no `0x53` qualifier, later ones need one;
  types 4..6 carry a condition expr. Tail kept as exact bytes.
- **`0x40 setrecord`** (166): bare `[obj16][depth][field ids]` access block
  (no `cx` token!) then an optional value expr — fully structured.
- **`0x16 load-variable` complex write** (181): `[value][dt byte >= 0x10]
  [access block]` — the write side serializes through a `(wcx EXPR)`
  s-expression clause and renders as `<access> = value`.

Binary operators are established by the VM (`apply_op`): `0xD1 +`,
`0xD2 -`, `0xD3 *`, `0xD4 /`, `0xD5 &&`, `0xD6 ||`, `0xD7 =`, `0xD8 !=`,
`0xD9 >`, `0xDA <`, `0xDB >=`, `0xDC <=`, `0xDD &`, `0xDE |`, `0xDF &~` —
the BASIC listing prints them infix, so conditions read
`IF GNUM[42] = 1 THEN`. The old `opdN` tokens are gone. `gpldis` still
stops at menu/search/setrecord (its simple operand walker predates this);
use `gplast basic/dump` or the dsexplore preview for full listings.

Packed-string payloads are editable: markers 2 (uncompressed, rotated bytes,
0xC0 terminator) and 5 (7-bit window codec, 0x03 terminator) are decoded and
re-encoded when the text changes; marker 1 (INTRODUCE) has no payload and
keeps its raw token. Verified end-to-end by lengthening a `GPL 9` dialogue
line by two bytes: `apply` rewrites the GFF, and the patched file reindexes
and round-trips all 217 chunks.

**Limits:** GFFI chunks themselves cannot be replaced, and branch operands
that pointed at a deleted label and match no remaining label are emitted
unchanged.


## TODO

- [ ] Locate the GFF loader in the exe.

