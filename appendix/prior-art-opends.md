---
title: Prior Art — OpenDS
---

# Prior Art: the OpenDS project

**Repository:** <https://github.com/VirInvictus/opends> (MIT, © 2026 Brandon
LaRocque). Cloned to `/tmp/opends` for mining; re-clone as needed.

A community toolkit for exactly these two games (SL + WoTR): bugfix patches,
save tools, and — crucially for us — **extensive reverse-engineering
documentation**. Much of it supersedes or corrects our own early findings.
Rule for this project: **use it as the reference, verify independently, credit
always.**

## What they have

| doc | content |
|---|---|
| `docs/file-formats.md` | GFF container (matches our header/table decoding; `libgff` naming; header 0x14 = **file_flags**: 8 on every DS2 region GFF, 0 elsewhere — matches our scan) |
| `docs/region-formats.md` | RMAP/MAP, GMAP, **ETAB**, triggers (MAS chunk), OJFF/RDFF/BMP/SCMD chains |
| `docs/gpl-bytecode.md` | **the script VM exists** (GPL) — our "no ECL" conclusion was wrong |
| `docs/dsun-exe-re.md`, `dsun-exe-survey.md` | DSUN.EXE internals, dispatch tables, symbol notes |
| `docs/audio-routing.md` | Mel/DIGPAK state machines, sound ids → BVOC chunks |
| `docs/rules-tables.md`, `spell-catalogue-*`, `bestiary-*` | game data decoded |
| `docs/engine-quirks.md`, `spec.md`, `roadmap.md` | engine behaviour + port notes |
| `tools/save-inspect/` | working CHARSAVE dumper/editor (Python, MIT) |
| `tools/save-inspect/scripts/ds1-party-edit.py` | DS1 active-party editor (DARKRUN.GFF) |

## Corrections to our findings (2026-11-11)

1. **ETAB is entity placements**, not tile/door events. Record:
   `{s16 xpos, s16 ypos, s8 zpos, u8 flags, s16 object_id}` — object id is
   **negative in DS1, positive in DS2**, abs() = OJFF/RDFF object id (100%
   resolve across 26,587 placements). Our "ascending tile index" was ypos,
   our "opcode" byte was the flags field, our "0xdcxx heap ref" was a
   negative object id.
2. **A script VM exists**: GPL bytecode, chunks wired by trigger registrations
   in the region's **MAS chunk** (trigger opcodes 0x65–0x70, 0x1B/0x1C, tile/
   box triggers on a 128×98 tile grid). Our "no ECL anywhere" claim was wrong —
   the analogue of Gold Box ECL is GPL, and their `gpl-bytecode.md` documents
   it.
3. **Heap records are BMP sprites / OJFF objects / SCMD animation scripts** —
   our "tilesets with RLE-ish frames" reading was the wrong lens; the 16×16
   records are BMP sprites, and ETAB refs point at objects, not tilesets.
4. **DS1 CHARSAVE ≠ active party.** It holds character *templates*; the DS1
   active party lives in `DARKRUN.GFF` (SAVE/5 combat + SAVE/6 character
   sub-blocks). DS2's CHARSAVE *is* the active party.
5. **CHAR record schema is locked** (RDFF-driven, empirically verified across
   all their samples): `i16 hp@0, i16 psp@2, char_index, id, ready_item_index,
   weapon_index, …, i8 thac0, u8 priority, flags, u8 stats[6] @25..30
   (str, dex, con, int, wis, cha)`.
6. Header 0x14 = file_flags (their `Pinned 2026-09-05`); 0x18's "type-id
   counter" interpretation aligns with their libgff cross-check.

## Segmented TOC resolution (our fix, 2026-11-11)

GPLDATA.GFF's TOC lists **GFFI as the LAST type** — a single-pass indexer
that resolves segmented types inline (the way gff-edit's description
reads) fails for every type before GFFI. Our `gff_index_chunks` now:
pass 1 collects all indexed chunks (incl. GFFI) and stashes segmented
positions; pass 2 resolves each via its seg_loc_id-th GFFI chunk's
secondary table. Seg header: `{u32 seg_count, i32 seg_loc_id, u32
num_entries}` then runs `{ i32 first_id, i32 num_chunks }` (the runs
begin at header+12 — counting them from header+4 reads seg_loc_id as a
count, which silently produced "0 runs" for PORT/MAS).

**Verified 2026-11-12:** the engine index matches an independent Python
parser chunk-for-chunk for SL `GPLDATA`/`RESOURCE`/`SEGOBJEX` and WoTR
`GPLDATA`/`OBJEX`/`RESOURCE` (1084/1205/6500 and 535/10532/1858 chunks), and
no two chunks overlap. `seg_loc_id` indexes the GFFI chunk **by id**;
`seg_count == sum(runs) == entry_count`. Regression: `tests/test_toc.c`.

## GPL param table correction (2026-11-12)

Our `PARAMS[]` row for 0x50–0x5F had drifted from the corpus table:
`0x51 printnl`, `0x52 rand`, `0x54 showpic`, `0x59 statroll`, `0x5A string
compare`, `0x5C take`, `0x5D sound`, `0x5E tport`, `0x5F music`. Adopting
the values in `tools/gpl-disasm/src/lib.rs` (`PARAM_COUNTS`) fixes DS1 GPL
chunk 9: it now matches §5a exactly (eight branches including
`if@0x128 -> 0x12C`), and the old `while@0x11C -> 0x063` disappears — it was
an artifact of `tport=1` shifting the stream. A corpus scan of the engine
decoder now reaches the last byte of **all** GPL chunks (217 SL, 330 WoTR)
without a decode gap.

## GPL decoding status (our engine, 2026-11-11)

`engine/src/gpl/gpl.c` ports their expression decoder + param table;
`tools/gpldis` disassembles chunks; `tests/test_gpl.c` validates against
their DS1 GPLDATA chunk-9 hand-trace — all 8 branches match under the
corpus-canonical param table. One open ambiguity documented: opends'
hand-trace lists an extra `if@0x128 -> 0x12C` in chunk 9 that only
decodes as an instruction if `gpl sound` (0x5D) takes **4** params,
while their corpus table (libgff-derived) says **1**. We follow the
corpus table; a DOSBox runtime trace of the while-loop body would
settle it.

## Sound in modern emulators

Their `audio-routing.md` treats Mel as documented code paths (state machine
0x1834:0x000c, `_gMelNumberOfTracks`), not a blocker — i.e. the community runs
these games fine; our "DSP Detect Fail" is a dosbox-x/staging configuration
issue, not an engine mystery. Their `docs/build-environment.md` likely records
a known-good emulator setup — check before our next debugger session.
