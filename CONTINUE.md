# CONTINUE — decode the `RDFF` field table

This is a handoff note for the next session. Read it, then the two wiki pages it
points at. Everything described as "done" is committed and green; do not redo it.

## The task

**Decode the `RDFF` field numbering** so that GPL *object-field string* operands
resolve, and fix the blank names in dialogue.

Today the arena intro prints:

```
TEXT	Do not worry, . Your turn will come soon.
```

It should print the speaker's name. The script asks for it correctly — this is
our gap, not the data's:

```
0x2586  print string 115, "Do not worry, "
0x2599  print string 115, obj[32805].13      <- the name
0x25a1  print string 115, ". Your turn will come soon. Stand back and watch the battle."
```

`gpldis` renders that operand as `obj[32805].13`: GPL complex access, dispatch
byte `0xB1`, then `u16` object `0x8025`, `u8` depth `1`, then `depth` field ids
(`0x13`). The arena script is `GPLDATA.GFF` chunk `GPL 2`.

## What is already established

- **VM decode** — `engine/src/gpl/gplvm.c`, in the expression evaluator: the
  `dispatch >= 0xB1 && dispatch <= 0xBF` branch decodes object/depth/fields and
  calls `v->field_fn`. `eval_string_operand()` (same file, ~"LSTR / GSTR") has
  **no** case for complex access, so a *string* operand falls through to the
  numeric `eval_expr` and yields nothing.
- **Resolver** — `engine/include/engine/field.h` +
  `engine/src/gpl/fieldres.c`: `dsun_field_resolve` does
  `gff_find(ctx->obj, "RDFF", object & 0x7fff)` and reads a `u16` at the last
  field id **as if it were a byte offset**. That is a guess, and it is why
  `0x13` reads zeros. App wiring: `apps/dsun/main.c` (`app_field`,
  `field_ctx.obj = view->obj`, `gpl_vm_set_fields(vm, &field_ctx, app_field)`).
- **The data does hold the names as ASCII.** `SEGOBJEX.GFF` carries one `RDFF`
  chunk per object id (SL: 1643 chunks, 41–1383 bytes). Examples:

  | object | RDFF | content |
  |---|---:|---|
  | `0x8025` (the operand above) | 37 | `"Templa…"` at **+50** |
  | | 38 | `"Click-…"` |
  | | 39 | `"Outcas…"` |
  | | 40 | `"Cheee-…"` |

- **The leading words of RDFF 37 are not a field-offset table.** Dump:
  `1, 2, 186, 71, 58, 32, 0, 105, −37, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3082, 513,
  4610, 8198, 3084, 3084`, length 720. Only word 4 → offset 58 points at
  printable bytes (`".oda.AT\…"`), and that is not the name.
- Field `0x13` (19) lands on `00 00`.

All of this is written up in **`wiki/formats/objects.md`** (`RDFF` section) and
**`wiki/formats/graphics.md`** (how the name was traced); `open-items.md` links
them.

## Hypotheses worth testing first

1. **The dispatch value selects the operand type.** `0xB1..0xBF` is a *range*;
   each value may mean number / string / flag / object-vs-local, and the field
   id may be interpreted differently per type. Find which value the name operand
   uses (the dump above says `0xB1`) and compare with operands around it.
2. **Two parallel arrays.** The record may be `<ids><values>` — ids sorted like a
   field directory, values indexed by position — rather than `{id, offset}` pairs.
   Check whether 0x13 appears as a *byte* in the leading region, and where.
3. **A fixed offset per record family.** The names sit at roughly the same
   place in 37/38/39/40 (37 is exactly +50; the others are not measured yet).
   If the name offset is fixed rather than field-addressed, then this operand
   is resolved by a rule, and the field id selects *which* fixed slot.
4. **An external table.** `RDAT` (45 chunks in SL `RESOURCE.GFF`, fixed 49-byte
   records) and the `DATA` chunks (323, 73–576 bytes) are still unexplained and
   are plausible field-metadata stores.

## How to work here

Build and test (expect **30/30**, data at `~/Games/DOS/DarkSun/SL/data`):

```sh
cmake -S . -B build && cmake --build build -j4
cd build && DARKSUN_SL="$HOME/Games/DOS/DarkSun/SL/data" ctest
```

Data probes: write a small C file and link the static library — the pattern used
throughout this repo:

```sh
gcc -O2 -I engine/include probe.c build/libdarksun.a -o /tmp/probe
# gff_open / gff_index_chunks / gff_find / gff_file_bytes, then poke bytes
```

Existing tools: `build/dsui` (RESOURCE UI chunks, `--decode bmp:4002`),
`build/dsfont`, `build/gpldis` (`gpldis GPLDATA.GFF 2` for the arena scripts),
`build/gplrun`.

**Decompiler**: Ghidra is in the devShell (`nix develop`), and
`tools/ghidra/README.md` documents the headless invocation plus the scripts
(`DumpAt`, `FindScalar`, `FindBytes`, `Xrefs`, `FindDispatch`,
`FindStyle`, `Int10`). A project already exists at `tmp/ghidra-project`
(scratch, git-ignored); re-import if it is gone:

```sh
ghidra-analyzeHeadless tmp/ghidra-project dsun \
    -import ~/Games/DOS/DarkSun/SL/data/DSUN.EXE
```

To find the field reader, search the EXE for the `0xB1..0xBF` dispatch
(`FindScalar.java 0xb1 0xbf`), then `DumpAt.java` the function and follow the
callers with `Xrefs.java`. Note that Ghidra needs a writable home
(`HOME`/`XDG_CONFIG_HOME`) when run inside a sandbox.

## Implementation sketch (once the layout is known)

1. `engine/src/gpl/fieldres.c` — add a string counterpart to
   `dsun_field_resolve` (object + fields + depth → text).
2. `engine/include/engine/gplvm.h` — a `gpl_vm_strfield_fn` plus a setter,
   mirroring `gpl_vm_set_fields`.
3. `engine/src/gpl/gplvm.c` — handle `dispatch >= 0xB1 && dispatch <= 0xBF` in
   `eval_string_operand` before the numeric fallback.
4. `apps/dsun/main.c` — implement and register it next to `app_field`.
5. Tests — a unit test that resolves a known name from the shipped `RDFF`, and a
   scene assertion that the transcript contains a name. Then regenerate
   `tests/scenes/arena.golden` **deliberately** (it currently reads
   `"Do not worry, . Your turn will come soon."`); note it in the commit body, as
   previous goldens were.

Constraints that still apply afterwards: numeric field reads must keep working
(`dsun_field_resolve` is used by the VM everywhere), and unresolved string
fields must print empty rather than garbage — a wrong name in dialogue is worse
than a blank one, so gate any heuristic behind evidence.

## Repo conventions

- Commit style: `area: subject`, then a body explaining the evidence and a
  `ctest N/N` trailer. Area prefixes in use: `map`, `rgn`, `gpl`, `ui`,
  `combat`, `platform`, `app`, `build`, `res`, `tests`, `tools`, `nix`,
  `third_party`, `formats`, `exe`, `overview`.
- `wiki/` is a **separate git worktree on an orphan branch** — commit docs
  there with `git -C wiki ...`, never in the main repo.
- The wiki is the project's memory. Record findings (and ruled-out routes) there
  as you go; the existing pages are dense with evidence and cross-links.
- `.gitignore` is root-anchored: `capture/`, `save/`, `Testing/`, `*.ppm`,
  `*.BIN` are runtime artifacts. Scratch goes in `/tmp`, never committed.
- Tests that need game data skip when `DARKSUN_SL` is unset.

## State you inherit (all committed, 30/30 green)

- **Scene**: `dsun --scene arena` loads RGN2A, seeds the ETAB entities, enters at
  (31,20), plays the intro through the idle trigger.
- **Dialogue**: real chrome (`WIND 3007` → `EBOX 4500` → `BMP 4002` text box,
  `BMP 12000` portrait frame), portraits from `GPLDATA.GFF PORT <id>` (32×32,
  top-down), palette entries measured off captures (ink 45, shade 17, panel
  26/25), the game's fonts (Bitty/Anvil) with an outline, fragments joined and
  word-wrapped, `printnl` paragraphs, one page per key, a new speaker turns the
  page, vertical "MORE" + down arrow, and the band hidden when nobody speaks.
- **Input**: SDL3 arrows / Enter / Space / Esc; scripted `BUTTON:frames` files
  with `ENTER`/`SPACE`/`ESC` aliases; replays for the arena, a menu branch and
  the fight.
- **Debug console**: Nuklear overlay on SDL3, same snapshot written as `DEBUG`
  lines by the null backend.
- **Palette selection**: verified ids for `0x2A` (41), `0x1A` (42), `0x1C` (41),
  default 39 — see `wiki/formats/palettes.md`. The `DSUN.EXE 0x4ca20` table is a
  hint only (wrong for `0x1A`).
- **Not done, and not this task**: a real palette selector for unverified
  regions, `noorders` semantics, arming runtime trigger registrations, combat
  formulas.
