---
title: Window / Widget Records
---

# Window & widget records (RESOURCE.GFF: WIND, BUTN, EBOX)

The original game's screen UI is built from records in `RESOURCE.GFF`,
not from the Clay replacement layer. A window (`WIND`) is a serialised
tree: a fixed 265-byte header followed by 30-byte **child stubs**, each
naming a button (`BUTN`) or text box (`EBOX`) and its position. Sizes and
art live in the standalone child records.

Decoder used to confirm this: `gffdump.py` (TOC walk + per-chunk bytes);
every figure below was checked against real `RESOURCE.GFF` bytes.

## Kinds involved

| kind | records | note |
|---|---|---|
| `WIND` | 27 (15 run groups) | window containers |
| `BUTN` | 139 (18 run groups) | buttons; every record is 110 B |
| `EBOX` | 3 (4001, 4500, 15400) | text boxes; every record is 168 B |
| `ICON` | 28 run groups | icons — **different struct**, not described here |

Ids below 10000 are global; ids `>=10000` are screen-scoped — the leading
digits name the screen (`105xx` screen 10, `115xx` 11, `135xx` 13,
`155xx` 15, `165xx` 16, `175xx` 17). The base band (`3000`, `3004`,
`3007`, `3011`, `3020`, `3024`, `3500`) is the earliest screens and is
where the title / main menu live.

## Standalone record header (`WIND`, `BUTN`, `EBOX`)

| off | type | meaning |
|---|---|---|
| `0x00` | char[4] | magic (`WIND` / `BUTN` / `EBOX`) |
| `0x04` | u32 | total size (= chunk length) |
| `0x08` | u32 | own id |
| `0x14` | u16 | `WIND` only: `1` = the window references an external child resource; `0` = full-screen container |
| `0x16` | u16 | inset A (`64` or `200`) |
| `0x18` | u32 | external child resource id (`4500` = an `EBOX`, `15400`) when `+0x14 == 1` |
| `0x24` | u16 | inset B (`46` or `85`) |
| `0x28` | u16 | **width** |
| `0x2a` | u16 | **height** |
| `0x5a` | u32 | screen-class / parent id (`2099` generic, `2081`, `15309`) — a `2xxx` class id, not an owning `WIND` |

`+0x28/+0x2a` are width/height for every `BUTN` and `EBOX` (sane values
16×16 … 319×199, e.g. `BUTN 2000` = 59×18, `2093` = 14×14). A full-screen
`WIND` container reads 319×199. **Do not** apply `+0x28` to `ICON`.

## Embedded child stub (30 bytes)

`WIND` children begin at file offset **`0x109`** (the header is 265 bytes)
and are exactly **30 bytes** apart (`0x109`, `0x127`, `0x145`, …).

| off | type | meaning |
|---|---|---|
| `0x00` | char[4] | magic (`BUTN` / `EBOX`) |
| `0x04` | u32 | child id |
| `0x08` | u16 | x (origin within the window's content box) |
| `0x0a` | u16 | y |
| `0x0c`–`0x1d` | — | reserved (zero in every observed window) |

The stub carries **id + position only**; the child's width and height come
from the standalone record named by the id. Example (`WIND 3024`, box
319×199): a stub `BUTN 2056` at `(110,0)` → `BUTN 2056` is 67×23.

## Resolving a child id

`gff_find(file, kind, id)` already returns the right record: the engine
indexes segmented kinds as `first_id + run_index` (`gff.c:395`), which
equals each record's own `+0x08`. So `BUTN 2017` (run 17 of the `2000`
group) is a normal lookup and its `+0x08` reads 2017. No special run
handling is needed on the consumer side.

## Reconstructing a window

1. Read the `WIND` header: box `+0x28`×`+0x2a`, insets `+0x16`/`+0x24`;
   if `+0x14 == 1`, load the external child resource `+0x18`.
2. Walk 30-byte stubs from `+0x109` while the leading 4 bytes are a known
   magic; collect `(magic, id, x, y)`.
3. For each stub, `gff_find(magic, id)` for its size and deeper art/text
   references, and draw it at `(x, y)` inside the box.

That is enough to lay out any window faithfully; the remaining unknowns
are the per-child art/text reference fields (inside each `BUTN`/`EBOX`).

## Runtime struct (distinct from the file format)

The loader relocates a chunk into a different in-memory struct (observed
in the layout routine at file `0x2c6d0`). Container: `+0x0c` x, `+0x0e` y,
`+0x10` w, `+0x12` h, `+0x14` parent ptr, `+0x1c` flags word (bit 0 =
horizontal stacking), `+0x20` child count. Child: `+0x02` x, `+0x04` y,
`+0x06` w, `+0x08` h, `+0x12` MENU/text resource id, `+0x14` parent ptr,
`+0x16` loaded sub-asset pointer, `+0x18` link. Named resources are loaded
by `push dword 'SIG\0'; push id; push 0; call far 0x2460:0x0433` (seen for
`FONT`, `ICON`, `MENU`, `BMP `, `MERR`).

## Open

- The name→id mapping for `WIND_MAINMENU` / `WIND_GAMEMENU` /
  `WIND_VIEWITEM` (they are loaded by name; the string offsets are not a
  reliable xref because code segments reuse the same u16 values).
- `ICON` and `BMP ` struct layouts.
- The exact meaning of insets `+0x16`/`+0x24` and of `+0x5a`.
