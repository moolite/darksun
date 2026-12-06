---
title: Static Engine Map and Chunk Gap Register
---

# Static Engine Map and Chunk Gap Register

This page records what can be established **statically** about the non-GPL
engine: the chunk vocabulary of the shipped data, the resource/file names the
executables refer to, and the semantics that are still missing.

It is a register, not a full format specification. Every count marked
*confirmed* was produced by indexing the shipped GFF files; every executable
reference was found as a literal string in `DSUN.EXE`. Semantic statements are
marked with their confidence.

## Method

- Chunk census: `gff_open` + `gff_index_chunks` over every `*.GFF` in the SL
  and WoTR data directories, counting each 4-byte kind.
- Executable anchors: literal ASCII strings and 4-byte tags in both
  `DSUN.EXE` files.
- Existing semantics: cross-checked against
  [GFF](../formats/gff.md), [regions](../formats/rgn.md),
  [saves](../formats/saves.md), [objects](../formats/objects.md),
  [events](../formats/events.md), [audio](../formats/audio.md),
  [graphics](../formats/graphics.md), [windows/widgets](../formats/wind.md)
  and [subsystems](subsystems.md).
- Overlay code is not part of the resident MZ image. Ghidra's MZ import sees
  only the resident portion; overlay payloads must be imported separately.

## Data census (confirmed)

### Shattered Lands

| file | chunks | kinds |
|---|---:|---|
| `GPLDATA.GFF` | 1084 | `GFFI`=9 `GPLI`=1 `GPLX`=1 `NAME`=1 `IT1R`=1 `PORT`=112 `PAL `=45 `WALL`=664 `MAS `=33 `GPL `=217 |
| `RESOURCE.GFF` | 1205 | `GFFI`=15 `CPAL`=2 `CMAT`=2 `MONR`=1 `VECT`=1 `FONT`=1 `PAL `=2 `MERR`=31 `CSEQ`=1 `TEXT`=60 `RDAT`=45 `SPIN`=180 `GSEQ`=23 `LSEQ`=23 `PSEQ`=23 `BVOC`=111 `ADV `=17 `ACCL`=1 `EBOX`=6 `WIND`=27 `BUTN`=139 `APFM`=97 `ICON`=292 `BMP `=105 |
| `CINE.GFF` | 108 | `MERR`=31 `ADV `=13 `CSEQ`=1 `GSEQ`=4 `LSEQ`=4 `PSEQ`=4 `BMP `=19 `PAL `=8 `BMA `=11 `ACF `=13 |
| `CHARSAVE.GFF` | 27 | `PSIN`=5 `PSST`=5 `SPST`=5 `CHAR`=5 `CACT`=5 `PREF`=1 `TEXT`=1 |
| `DARKRUN.GFF` | 26 | `SAVE`=16 `<0x03>`=4 `RG29`=4 `ETAB`=1 `ETME`=1 |
| `DARKSAVE.GFF` | 1 | `ETME`=1 |
| `BACKSAVE.GFF` | 1 | `TEXT`=1 |
| `SEGOBJEX.GFF` | 6500 | `GFFI`=4 `RDFF`=1046 `SCMD`=256 `OJFF`=2775 `BMP `=2419 |
| `RGN*.GFF` | varies | `GFFI`=1 `ETAB`=1 `GMAP`=1 `RMAP`=1 `TILE`=N (one set per region; `RGNFF.GFF` has 254 TILEs) |

`<0x03>` is a literal non-printable 4-byte kind in `DARKRUN.GFF`, not a
rendering artifact. There is no `OBJEX.GFF` in the SL install even though
`DSUN.EXE` contains an `OBJEX.GFF` string and an error path for it.

### Wake of the Ravager

| file | chunks | kinds |
|---|---:|---|
| `GPLDATA.GFF` | 535 | `GFFI`=5 `TEXT`=1 `GPLI`=1 `PORT`=178 `MAS `=20 `GPL `=330 |
| `RESOURCE.GFF` | 1858 | `GFFI`=20 `MONR`=1 `VECT`=1 `FONT`=1 `PAL `=20 `SCMD`=5 `MERR`=31 `CSEQ`=1 `BVOC`=177 `ADV `=17 `CBMP`=6 `WIND`=28 `EBOX`=7 `BUTN`=139 `APFM`=97 `BMP `=247 `PLYL`=6 `DATA`=323 `SPIN`=269 `ICON`=400 `TEXT`=62 |
| `CHARSAVE.GFF` | 98 | `GREQ`=10 `PREF`=1 `CACT`=11 `PSIN`=19 `PSST`=19 `SPST`=19 `CHAR`=19 |
| `DARKRUN.GFF` | 63 | `STXT`=1 `SAVE`=61 `ETME`=1 |
| `DARKSAVE.GFF` | 1 | `ETME`=1 |
| `OBJEX.GFF` | 10532 | `GFFI`=7 `CBMP`=130 `RDFF`=1643 `SCMD`=538 `BMP `=3727 `FNFO`=3 `ALL `=5 `OJFF`=4479 |
| `RGN*.GFF` | varies | `ETAB`=1 `GMAP`=1 `MAP `=1 `PAL `=1 `TILE`=N `RNME`=1 |

WoTR region files use `MAP ` (same size class as SL `RMAP`) and `RNME`; they do
**not** carry SL's `GFFI`/`RMAP` pair in the census. `RGN0FF.GFF` is a small
8-chunk region (3 TILEs); the other shipped regions are normal-sized.

## Executable anchors (confirmed literal strings)

`DSUN.EXE` file-name references and the offsets of their first occurrence:

| name | SL offset | WoTR offset |
|---|---:|---:|
| `GPLDATA.GFF` | `0x49264` | `0x4DAF1` |
| `RESOURCE.GFF` | `0x49350` | `0x4D5AD` |
| `CINE.GFF` | `0x48E9C` | — |
| `DARKRUN.GFF` | `0x49056` | `0x4D74B` |
| `DARKSAVE.GFF` | `0x49046` | `0x4D73B` |
| `CHARSAVE.GFF` | `0x49A56` | `0x4E388` |
| `RGNFF.GFF` | `0x492E7` | — |
| `RGNXX.GFF` | `0x496FB` | `0x4DFE7` |
| `SEGOBJEX.GFF` | `0x4931A` | — |
| `OBJEX.GFF` | `0x4931D` | `0x4DB66` |
| `RESFLOP.GFF` | — | `0x4DB7D` |
| `RGN0FF.GFF` | — | `0x4DB5B` |
| `RGN0XX.GFF` | — | `0x4DFF1` |
| `sound.cfg` | `0x491F7` | `0x4D9EA` |

WoTR adds path templates for the media that SL keeps mostly inside GFFs:

```text
%c:\CINE\%d.FLI
%c:\INTR\INTR%u.VOC
%c:\SPEECH\SPCH%u.VOC
%sSOUND%03u.VOC
%sSPCH%u.VOC
%s\SPC*.VOC
```

Literal GFF kind tags in the SL executable:

| tag | offsets |
|---|---|
| `GFFI` | `0x296E4` |
| `GPL ` | `0x9D4C`, `0x49FA2` |
| `MAS ` | `0x9D71` |
| `PAL ` | `0x26F71`, `0x62268`, `0x917F3` |
| `SAVE` | `0x4904A`, `0x492BA`, `0x494E9` |

The executable also exposes the resource-handle names `fhETAB`, `fhGFFI`,
`fhPAL`, `fhGMAP`, `fhRMAP`, `fhTILE`, and WoTR adds `fhDATA`. These are
static strings, not confirmed structure layouts.

## Existing coverage

| area | documented | confidence |
|---|---|---|
| GFF container/TOC | `formats/gff.md` | header/TOC verified; struct-def tail open |
| Region maps/tiles | `formats/rgn.md` | RMAP/GMAP/TILE rendering confirmed |
| Saves, party records | `formats/saves.md` | SAVE/CHAR records verified |
| GPL/MAS | `exe/subsystems.md`, `exe/gpl-host-api.md` | VM and handlers tested |
| Entity placements | `formats/events.md` | 8-byte x/y/z/flags/OJFF-id records; loader implemented |
| Palettes | `formats/palettes.md` | PAL/CPAL locations partial |
| Window/widget records | `formats/wind.md` | WIND header + 30-byte child stubs + BUTN/EBOX size verified; name→id + art-refs open |

## Static confirmation pass (payload sizes)

A second static pass measured every chunk in the missing register in both
corpora. These sizes confirm record shape/width; they do **not** prove field
semantics. Sizes are bytes.

### Fixed or tightly bounded shapes

| kind | file(s) | count | size | confirmed observation |
|---|---|---:|---:|---|
| `CPAL` | SL `RESOURCE` | 2 | 768 | fixed; 768 B is 256×3, consistent with a VGA palette (probable) |
| `VECT` | both `RESOURCE` | 1 | 1024 | fixed-size table; meaning unresolved |
| `FONT` | both `RESOURCE` | 1 | 8299 | identical size in both games; format unresolved |
| `RDAT` | SL `RESOURCE` | 45 | 49 | fixed-size record |
| `EBOX` | both `RESOURCE` | 6/7 | 168 | fixed-size record |
| `APFM` | both `RESOURCE` | 97 | 116 | fixed-size record |
| `OJFF` | SL `SEGOBJEX`, WoTR `OBJEX` | 2775/4479 | 16 | fixed 16-byte record |
| `GREQ` | WoTR `CHARSAVE` | 10 | 9 | fixed 9-byte record |
| `ETME` | both `DARKRUN`/`DARKSAVE` | 1 | 931 | identical fixed size; meaning unresolved |
| `STXT` | WoTR `DARKRUN` | 1 | 45 | single fixed record |
| `MAP ` | every WoTR `RGN*` | 1 | 12544 | same 112×112 u8 size as SL `RMAP` |
| `CSEQ` | SL `CINE`/`RESOURCE` | 1 | 74/78 | near-fixed header/sequence block |
| `MONR` | both `RESOURCE` | 1 | 1218/1134 | fixed per game but not identical across games |

### Variable-size families

| kind | count | observed size range |
|---|---:|---|
| `CMAT` | 2 | 21643–41368 |
| `MERR` | 31 | 10–150 |
| `SPIN` | 180/269 | 17–165 |
| `BVOC` | 111/177 | 396–26785 |
| `WIND` | 27/28 | 291–2931 |
| `BUTN` | 139 | 110–163 |
| `ICON` | 292/400 | 64–8184 |
| `BMP ` | 105/247 + CINE/OBJEX | 21–73581 |
| `GSEQ` | 4/23 | 1966–11878 |
| `LSEQ` | 4/23 | 1972–11870 |
| `PSEQ` | 4/23 | 60–738 |
| `ADV ` | 13/17 | 2720–16357 |
| `BMA ` | 11 | 53035–448390 |
| `ACF ` | 13 | 46–25682 |
| `RDFF` | 1046/1643 | 41–1383 (SL), 43–739 (WoTR) |
| `SCMD` | 256/538/5 | 80–968 |
| `CBMP` | 130 | 2307–31560 |
| `FNFO` | 3 | 10–980 |
| `ALL ` | 5 | 1530–30291 |
| `DATA` | 323 | 73–576 |
| `PLYL` | 6 | 3–7 |
| `RNME` | every WoTR `RGN*` | 4–16 |
| `RG29` | 4 (SL `DARKRUN`) | 190–252 |

`RNME`'s 4–16-byte sizes and its one-per-region placement make a
length-delimited region name a **probable** interpretation; the encoding is
not yet confirmed. `CPAL`'s 768 bytes make it a **probable** 256-colour
palette; `VECT` and `OJFF` are confirmed fixed-width tables, but their field
meanings remain unresolved.

These measurements close the "does this kind have a stable record shape?"
question for the listed kinds. They do not close field semantics, record
ordering, or consumer paths.

## Missing-information register

### 1. `RESOURCE.GFF` resource/UI blocks

The following kinds are present but have no documented payload schema or
consumer path beyond their names:

```text
CPAL CMAT MONR VECT FONT RDAT ACCL BVOC MERR CSEQ GSEQ LSEQ PSEQ
ADV  BMA  ACF  EBOX WIND BUTN APFM ICON BMP  SPIN TEXT SCMD
```

Specific gaps:

- `CPAL`/`CMAT`: only SL, two chunks each; meaning, record layout and whether
  they are palette/camera matrices is **unresolved**.
- `MONR`, `VECT`, `FONT`: one chunk each in both games; payload and use
  **unresolved**.
- `RDAT`: 45 chunks in SL only; relationship to region data **unresolved**.
- `SPIN`, `BVOC`, `ADV `, `MERR`: audio/voice/animation manifest candidates,
  but no field layout is confirmed.
- `CSEQ`, `GSEQ`, `LSEQ`, `PSEQ`, `ACF`, `BMA`: sequence/animation blocks;
  no confirmed semantics or order.
- `EBOX`, `WIND`, `BUTN`, `APFM`, `ICON`, `BMP `: UI/widget/graphics blocks.
  `BMP `/`ICON` are decoded bitmaps and `FONT` is a decoded bitmap font
  (see [Graphics](../formats/graphics.md)); `WIND`/`BUTN` carry frame
  geometry plus the `ICON`/`BMP `/`EBOX`/`APFM` ids they draw, and `APFM`
  references no widget ids at all. The screen layout — which widget appears
  where — is therefore **EXE-side, not in the data**; the immediate-mode
  render model stays unresolved.
- `TEXT`: used as a generic text block; the text encoding and record
  boundaries are not documented for all files.

### 2. Region and entity layer

- `ETAB` is the entity-placement table (x/y pixels, z, flags, signed OJFF id).
  The old high-byte/event-opcode reading was wrong: those bytes are the flags
  field and the low byte of a negative object id. Draw priority (flags bits
  0-2) still needs capture confirmation.
- MAS trigger opcodes seen: `0x65–0x70`, `0x1B/0x1C`; the set is stable in SL.
- `GMAP` value semantics (`0x00`, `0x40`, `0xc0`, small values) are still
  unresolved; only its second-layer role is known.
- WoTR's `MAP ` block replaces `RMAP` but has not been proven byte-identical in
  semantics.
- WoTR's per-region `PAL ` and `RNME` roles are unresolved.
- `RGN*` selection/naming (`RGNFF`, `RGNXX`, `RGN0FF`, `RGN0XX`) is only
  partially understood; the exact template expansion for all region ids is
  missing.

### 3. Object layer

- `RDFF`, `SCMD`, `OJFF`, `BMP ` in `SEGOBJEX.GFF` have no documented record
  schemas.
- WoTR `OBJEX.GFF` adds `CBMP`, `FNFO`, `ALL `; their payloads and ordering
  are unresolved.
- The relationship between static object templates (`OBJEX`/`SEGOBJEX`) and
  runtime GPL object ids (`GNAME`/`NAME`) is not mapped.
- SL's `DSUN.EXE` references `OBJEX.GFF`, but the SL install ships no such
  file; the intended fallback/error path is undocumented.

### 4. Save and party ancillary chunks

- SL `DARKRUN.GFF` contains `RG29` and a non-printable `<0x03>` kind; neither
  is documented.
- `ETME` in both `DARKSAVE.GFF` and `DARKRUN.GFF` is unclassified.
- WoTR `DARKRUN.GFF` is `SAVE`-heavy (61 chunks); the difference from SL's
  16 SAVE + RG29 layout is unresolved.
- `CHARSAVE` kinds `PSIN`, `PSST`, `SPST`, `CACT`, `PREF`, `GREQ` are only
  partially covered; their semantics and ordering are missing.
- `STXT` (WoTR `DARKRUN`) is unclassified.

### 5. Audio, animation and media

- `CINE.GFF` sequence/animation chunks (`MERR`, `ADV `, `CSEQ`, `GSEQ`,
  `LSEQ`, `PSEQ`, `BMA `, `ACF `, `BMP `, `PAL `) have no documented
  payload format.
- SL uses `CINE.GFF`; WoTR uses external `CINE\%d.FLI`, `INTR%u.VOC`,
  `SPCH%u.VOC`, `SOUND%03u.VOC` and `SPC*.VOC`. The mapping between script
  events and these media names is missing.
- The sound driver stack is only probable (Miles/AIL); version and `sound.cfg`
  layout are not confirmed.
- `BVOC`, `ADV `, `MERR`, `SPIN`, `ICON`/`BMP ` cross-link to audio/UI but
  their record boundaries are missing.

### 6. Executable and overlay layer

- The MZ image imports into Ghidra as resident code only; the overlay payload
  (`0x7ff30`, size `0x140b`, 22 stubs in SL) is outside the loader's image.
- The overlay manager's directory format, load policy, relocation and
  eviction rules are **unresolved**.
- Request handlers such as `request 16` (`file 0x8004c`) and `request 19`
  (`file 0x8008e`) live in the overlay; their runtime segment changes with the
  loaded module, so static file offsets are not breakpoint addresses.
- **Runtime check (MCP trace, save slot 8, 2026-11-14):** the resident image
  maps linearly (`linear = file + 0x2E40` for `PSP 0x0814`), with segment
  immediates relocated by `+0x824`. The load module ends at `file 0x582A0`;
  the overlay area beyond it is loaded on demand. The request dispatcher
  overlay is **evicted** while the game idles at a dialog: a complete
  595,984-byte dump (ten real 64 KB windows, `0813`…`9813`) contains neither
  the dispatcher prologue, `4B 83 FB 13`, nor `2E FF A7 77 01`. Request capture
  must arm the breakpoint while that overlay is mapped (Borland loader read at
  `3EA0:0004` / `3EB7:000D`) and then trigger a script action. See
  [debugging](debugging.md).
- The resident stub → descriptor → payload mapping is known from
  `gplreq.py`, but the full overlay table and all module entry points are not
  yet enumerated.
- Function-level xrefs for resource loads (which routine consumes `fhETAB`,
  `fhPAL`, `fhGMAP`, `fhTILE`, `fhDATA`) are not mapped; the executable has no
  complete static function map yet.

### 7. Engine/world behaviour

- The world-side object table, party formation, movement/pathfinding, combat
  rounds and trigger dispatch are implemented only as a minimal host slice in
  this project; their original engine semantics are not documented here.
- Field numbering for complex GPL accesses remains runtime-built.
- `Search`/`SetRecord` and the remaining field-numbered record semantics are
  not fully mapped.

## Confidence summary

- **Confirmed:** chunk counts and kinds, literal file/kind strings, offsets in
  this page, existing GFF TOC/RGN/saves results.
- **Probable:** `CPAL`/`CMAT` as palette-related; audio sequence blocks as
  animation/audio manifests; overlay manager behaviour.
- **Unresolved:** every payload schema in the register above, event opcode
  semantics, overlay directory details, and the resource→consumer xref map.

## Next static probes

1. Enumerate the overlay directory and import each overlay payload at its
   runtime base; decompile only the resource/UI/object services.
2. Build a Ghidra xref table from the resource-handle strings (`fhETAB`,
   `fhPAL`, `fhGMAP`, `fhTILE`, `fhDATA`) to loader functions.
3. For each zero-coverage kind, dump the first record(s) and derive length
   fields from the GFF struct definitions rather than guessing field meanings.
4. Compare SL and WoTR same-kind payloads to separate game-specific wrappers
   from the shared record formats.
