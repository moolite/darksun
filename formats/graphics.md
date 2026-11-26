---
title: Graphics
---

# Graphics

The game's art is chunk data, not an engine-side table: tiles, walls, object
sprites and the whole interface live in `RESOURCE.GFF`, `GPLDATA.GFF` and
`SEGOBJEX.GFF` as GFF chunks. `*.FLI` (WoTR only) holds cutscene animations.

## What the data carries

`RESOURCE.GFF` (SL) holds every interface resource:

| kind | SL count | what it holds |
|---|---:|---|
| `FONT` | 1 (id 100) | the bitmap font, 8299 B |
| `BMP ` | 105 (ids 3007–20165) | interface frames/pictures, multi-frame capable |
| `ICON` | 292 (ids 100–21137) | small widget icons, mostly ~350 B |
| `WIND` | 27 | window/frame geometry records, 291–2931 B |
| `BUTN` | 139 | button geometry records, 110–163 B |
| `EBOX` | 6 | fixed 168-byte records |
| `APFM` | 97 | fixed 116-byte records |

WoTR's `RESOURCE.GFF` carries the same families with larger counts
(`ICON` 400, `BMP ` 247, `WIND` 28, `EBOX` 7).

## Bitmap container (`BMP `, `ICON`)

Both kinds — and every `TILE`/`WALL` in the region files — use one container:

```
+0  u32 size
+4  u16 frame_count
+6  u32 frame_offsets[frame_count]   (relative to the chunk start)
    frame: u16 w, u16 h, then DS1-RLE rows
```

The row codec is the same one `engine/src/res/res.c` decodes: a row number
byte (`0xFF` ends the image), then spans `{ u8 x, u8 flags, u8 unused,
u8 length }` and a span body of literal/repeat pairs; `flags & 0x80` ends the
row, `flags & 0x01` adds 256 to the start column. Rows are stored
**top-down**: `row_num` is the on-screen y. This was proven pixel-exact
against a live screen for `BMP ` 4002, the dialogue face: the band art at
`(58,6)` in `capture/dsun_007.png` matches the decoded chunk with
`bottom_up = 0` and a mean difference of **0.0** (flipping it misses); the
`ICON` bevels agree (`ICON` 2090's plaque is light at the bottom, `ICON`
2093/2094 point up/down). The shared decoder therefore defaults to
`bottom_up = 0`; the flip flag remains only for the alternative order.

Decoded examples (verified with `tools/dsui --decode`, `tests/test_uiart.c`):

```
build/dsui ~/Games/DOS/DarkSun/SL/data --decode bmp:14000   # 146x67, 1 frame
build/dsui ~/Games/DOS/DarkSun/SL/data --decode icon:100    #   6x8, 2 frames
build/dsui ~/Games/DOS/DarkSun/SL/data --decode bmp:3007    # 320x200, 1 frame
```

The containers really are animations, and every frame is reachable with
`res_bitmap_frame_count` / `res_bitmap_decode_frame` (the UI art table still
preloads frame 0 only). The **combat hit art** is `BMP 5014`, but its five
frames are **separate damage-type icons**, not an animation: 0/1 light/heavy
physical blood (29x22 / 38x30), 2 acid/poison (34x27), 3 a cold/lightning
cloud (32x33), 4 the gold star burst for spells (38x31). The original picks
one by the damage element and holds it 40 ticks (~417 ms); our app holds the
selected icon for the 600 ms hit beat. `BMP 13007` has 23 frames and the rest
of the animated family is small state art (5012/5013 two frames each, 12000
two, 13000 four, 20088 nine). See the combat presentation timeline in
[mvp](../overview/mvp.md).

## Sprite animation: SCMD

Creature/humanoid sprites do not animate by cycling their bitmap frames in
order. The object file carries 256 `SCMD` animation scripts and `OJFF +0x0E`
is a `u16` script id (0 = none). A script is a `0x48`-byte header of 32 `u16`
slot offsets followed by 8-byte records:

```
record: u8 frame, u8 delay, u8 flags, s8 dx, s8 dy, u8 hotx, u8 hoty, u8 sound
flags:  0x01 jump (frame byte is the next record), 0x02 stop, 0x04 mirror,
        0x40 take the hot spot from this record
delay:  96 Hz ticks; values > 99 are multiplied by 10
```

The modern engine runs these records at **2× the original tick time**
(`SCMD_TIME_SCALE 2` in `region.c`): the 96 Hz delay is converted to
milliseconds and doubled, with a 32 ms floor. A 7-tick walk frame therefore
lasts 145 ms instead of 73 ms, and the sequences visibly breathe rather than
flicker.


Slot = facing × 8 + action. Facings run clockwise from north (N, NE, E, SE,
S, SW, W, NW); actions are 0 stand, 1 walk, 4 attack, 5 missile/shoot (the
intermediate action slots are unused). The engine's stand/walk slot tables
(DS:118C / DS:1184) collapse diagonals onto three drawn views:

```
stand slots [0, 8, 8, 8, 16, 24, 24, 24]   # N, E/NE/SE, S, W/SW/NW
walk  slots [1, 7, 9, 15, 17, 23, 25, 31]
```

`SCMD 2` is the humanoid script used by Celgor (OJFF 296) and the sligs
(269); its sequences are frame numbers in the 15-frame bitmap:

| facing | stand | walk | attack | missile |
|---|---:|---|---|---|
| N | 1 | 7, 8, 9, 10 | 3, 4, 5, 1 | 10, 1 |
| S | 0 | 3, 4, 5, 6 | 0, 1, 2, 0 | 9, 0 |
| E | 2 | 11, 12, 13, 14 | 6, 7, 8, 2 | 11, 2 |
| W | E mirrored (flag 0x04) | | | |

`SCMD 174` is the party sprite script (OJFF 32000+slot) and is nearly
identical; `SCMD 175` is the 24-frame rampager (171): N stand 4 / walk
16-19 / attack 5-7, S stand 12 / walk 12-15 / attack 1-3, E stand 20 / walk
20-23 / attack 9-11. The party/monster sprites are all bottom-centre
anchored frames (the original creature animator's hot spot), unlike static
scenery which keeps its OJFF anchor.

Engine side: `engine/map.h` exposes the parsed `dsun_scmd`,
`region_view_animate` (wall-clock walk/stand/attack sequencing; a tile change
starts a walk, an idle turn re-applies the stand frame) and
`region_view_play_action` (combat attack/missile beats facing the target).
Every bitmap frame is decoded once at region load. Tests: `test_sprite` pins
the OJFF script ids and the N/S/E/W walk/attack/mirror frames; the arena/new
game captures show the party's north back view and side profiles.

### Cursor / action icons

The original's mouse cursor art and its UI command buttons live in the same
ICON space (verified by decoding the chunks):

| icon | art |
|---:|---|
| `ICON 6001` | walk/interact arrow (10x13), `6002` its red no-entry overlay |
| `ICON 6003` | melee sword (16x17), `6004` the overlay |
| `ICON 6005` | ranged-attack arrow (14x15), `6006` the overlay |
| `ICON 6007` | look eye (14x15), `6008` the overlay |
| `ICON 6009` | a red-slash overlay over a stone (base art not in the table) |
| `ICON 6010` | hourglass (13x15): the pointer while the game processes a command |
| `ICON 10110` | 16x16 arrow plate: the game menu's Walk button (3 states) |
| `ICON 10111` | 16x16 eye plate: Look |
| `ICON 10112` | 16x16 crossed-swords plate: Attack |
| `ICON 21000 + spell_id - 1` | spell icon, ids 1–138 (catalogue order) |
| `ICON 3000 + psionic_id - 139` | psionic power icon, ids 139–172 (34 rune plates, all distinct) |

The 10110/10111/10112 plates are what the app's icon-only action bar uses
for its one-shot ATTACK/MOVE/LOOK commands; their three frames are the
normal/selected/pressed drawings. `ICON 10103` is **not** an eye — it is
three red darts (the ranged-attack art), which had been mistaken for the
look cursor.

The power→icon mapping is not a data table: DSUN.EXE's resident loader
(routine at 0x5585b, the icon add at 0x558e6/0x55904) reads the character's
known-power list (0x1e-byte records at 0x4afd, u16 power ids), decrements
the id and branches on `0x8a` (138): below it the icon is `21000 + index`,
otherwise it runs a discipline check and uses `3000 + index - 0x8a`. The
resource TOC then supplies the chunks, so the two families are exactly 138
(21000–21137) and 34 (3000–3033) entries; ids past 172 fall back to
`0x2b5f`. This is also where the 34-byte `PSST` mask's size comes from.

The 138 spell icons are opaque 16x16 pictures (spell 83, CHARM PERSON OR
MAMMAL, is 15x15). The art is per illustration, not per id: 131 are
distinct and the duplicates are same-name priest/wizard pairs (HOLD PERSON,
DISPEL MAGIC, FEAR/CAUSE FEAR, PROTECTION FROM EVIL, WALL OF FIRE,
DISMISSAL/ABJURE, GAZE REFLECTION/MINOR SPELL TURNING). The 34 psionic rune
plates are all distinct. `test_uiart` pins both ranges, the extents and the
missing ids.

The engine draws the cursor as a software sprite over the final frame and
hides the OS pointer. The icon is contextual rather than mode-based: the
arrow on open ground, the sword over an enemy (adding the `6004` overlay
when the enemy is out of reach or already attacked), and the eye over an
object carrying an interaction trigger.

Engine side: `engine/uiart.h` decodes all `BMP `/`ICON` chunks once into a
sparse by-id table (`uiart_load`), looked up with `uiart_get` and drawn with
`uiart_blit`.

## UI typefaces (baked, not data)

The modern engine's interface is drawn with two 8x8 bitmap typefaces from
[DamienG's ZX Origins collection](https://damieng.com/zx-origins), compiled
into the engine rather than loaded from the game data:

| font | role | metrics |
|---|---|---|
| Anvil | headings, panel titles, large labels | 8x8 cell, heavy letterforms |
| Bitty | body text (dialogue, menus, prompts) | 8x8 cell, ~4x6 letterforms, ~6 px advance |

`tools/fontbake.py FONT.bdf NAME OUT.c` converts a BDF into the engine's
`gpl_font` byte layout — the same layout as the `FONT` chunk below — so the
baked fonts go through the same measure, draw, scale and outline path as the
game's own font. The generated tables live in `engine/src/ui/fonts/`
(`anvil.c`, `bitty.c`) and are attached with `gpl_font_bind`
(`engine/fonts.h` declares them).

Glyphs are trimmed to their ink extent plus one pixel of spacing, which is
what gives Bitty its ~6 px advance and the dialogue its game-like density.

**Licence.** ZX Origins fonts may be used in a game, commercial or not; the
author asks for a credit ("Anvil/Bitty font by DamienG
https://damieng.com/zx-origins") if the project has a credits section, and
prohibits re-hosting them as font files. The header of each generated table
carries the same note.

## Game font (`FONT` id 100)

Header, 256-byte char map (identity in the shipped data), 256 `u16` glyph
offsets, then glyphs of `{ u8 width, u8 leading, width*9 palette indices }`.
Glyphs are 6x9 on average; `0xFE` is the ink, `0x14` the shading tone, `0x00`
transparent. The advance is **width + leading** (the shipped font's leading
is 0 for every glyph, so cells abut). Header example:
`00 01 09 00 00 00 00 00` = 256 glyphs, height 9. Layout is documented in
`engine/font.h`; `tools/dsfont` prints a glyph.

The app loads this chunk as the body face (`gpl_font_load`, 9 px) and falls
back to the baked Bitty face when the install has no `FONT` (or `DSUN_FONT=
bitty` forces the fallback). Rendering the announcer line with it at the
EBOX's top-left reproduces `capture/dsun_007.png` glyph-for-glyph — 100% of
the text pixels outside the mouse cursor (the cursor covers the punctuation
after "Gladiators"; the string in the data is "Gladiators: ...").

## Dialogue text: fragments, paragraphs, pages

The scripts do **not** send finished lines. `gpldis GPLDATA.GFF 2` (the arena
intro) shows one speech arriving as several calls:

```
041c  print string  115, "Citizens of Draj!"
0431  printnl
0432  print string  115, "Before you is a handful of gladiators. Watch and be entertained "
0470  print string  115, "as they fight to the death with the denizens of our land. "
04a9  print string  115, GSTR[2]
```

So the split happens script-side: the compiler chopped each line into ~60-byte
fragments, which can end mid-phrase; `printnl` (0x51) is the script's own
line/paragraph break, and `GSTR[n]` substitutes a runtime string. The engine
joins the fragments, wraps at the box width on word boundaries, paginates, and
carries the style operand.

The style operand (first operand of `print string` / `print number`) is a
small integer: the arena chunks use only **98** (0x62, the narrator) and
**115** (0x73, the announcer). **It does not appear to change the rendering.**
Two captured conversations with different speakers — `capture/dsun_011.png` and
`capture/dsun_012.png`, which use styles 115 and 98 respectively — draw their
text in exactly the same ink `(255,166,0)` and shade `(32,32,56)`, i.e.
palette entries 45 and 17 of the `GPLDATA` palettes. Every static route to a
style→colour mapping is dead (below), so the likely reading is that SL carries
the operand for the script tooling and ignores it when drawing.

The modern engine therefore *records* the style with each console line (it is
visible in the signal log) but does not colour by it; `ui_set_style_color`
stays available for callers that want to.

The dialogue is **immediate-mode**: the VM runs one beat at a time and the
reader's key advances it. The bridge installs a dialogue gate
(`gpl_vm_set_gate`): a print whose line lands below the fold stops the run
(the "more" state — `GPL_GATE_TEXT`), and `showpic` stops it while the
previous speech is on screen (`GPL_GATE_SPEECH` — the reader dismisses it;
the next print opens the fresh box). Enter through
`gpl_ui_console_advance` turns the page and resumes
(`gpl_vm_supply_page`). A speech replaces the box (captures dsun_007/011/
012: exactly one speech, from its first line, empty below), and a yielding
script flushes its wrapped remainder so the box never shows a half-written
line. Headless drivers set `gpl_ui_set_gate_auto` to stream through without
beats. The band itself is part of the dialogue: an empty box with no
portrait is not drawn, so exploration shows the map alone, as the captures
do.

The band, decoded from `WIND 3007`'s record (411 B) and verified against
`capture/dsun_007.png` (2026-11-18): the client rect is **318x58 at (1,0)**;
the window's own background art is `BMP 3007`, a **320x200** overlay whose
top 320x58 are the stone window with a beveled rounded outline (index 0 is
transparent, so the scene shows through below it and at the rounded
corners). It is drawn at (0,0), one frame column wider than the client rect
on each side. Inside it:

| record | art | screen position |
|---|---|---|
| `EBOX 4500` | `BMP 4002`, the 243x47 stone face | **(58,6)** |
| `BUTN 2090` | `BMP 12000` / `ICON 2090` (byte-identical), the 48x47 plaque | **(8,6)** |
| showpic face | `PORT <id>`, 32x32 | plaque + **(8,7)** = (16,13) |
| `BUTN 2093` | `ICON 2093`, the 14x10 up arrow | **(305,4)** |
| `BUTN 2094` | the **14x35 MORE indicator**: the button's art field (+100) points at `ICON 12100`, not at `ICON 2094` | **(305,18)** |

The text's ink line is at **(58,8)**: the EBOX face is at (58,6) and the
game's FONT carries a 2 px top bearing, so the font cell origin is the
EBOX's top-left **(58,6)**. The engine draws `BMP 3007` with index 0
transparent, then `BMP 4002`, the plaque and the PORT face. Its Bitty
fallback inks from the cell top, so it is anchored at **(58,8)** to land on
the same ink line. The pager column follows the buttons: the up arrow when a
page is above (`p->page > 0`), and the vertical MORE (`ICON 12100`) when text
continues below. `ICON 2094`, the 14x14 down arrow, is the art of `BUTN
10315` in other windows and is only the band's fallback when `12100` is
missing; the old drawn "MORE" scratch stays the no-art fallback.

Pixel check against the capture: the EBOX area (rows 24–51, x 60–299) is
**100%** identical; the frame margins are 97–99%. The residual is game
state, not layout: the capture has the page-up arrow drawn (its speech is a
later page), the mouse cursor sits at x≈106, and palette index **51** is
used on the top highlight row where the art stores **29** (same R,G, blue
+3 — an animated/state highlight; the static art is 29).

### What the EXE does with the style (investigation state)

The glyphs themselves carry palette indices: `0xFE` is the ink, `0x14` the
shade, so the engine either remaps those two entries at draw time or maps
pixels through a table. Measured off a live screen (`capture/dsun_007.png`,
announcer speech), the rendered dialogue is ink `(255,166,0)`, shade
`(32,32,56)`, panel `(125,125,150)`.

**The colours are palette entries, but not at the style's value.** Measured
against all 57 `PAL`/`CPAL` chunks in the install, the captured ink
`(255,166,0)` and shade `(32,32,56)` are *exact* matches for entries **45**
and **17** of the `GPLDATA.GFF` palettes (distance 0 for both). Nothing
shipped has entry 98 or 115 equal to them, so the style is not used directly
as a palette index — something maps 98/115 onto 45/17.

That mapping is not a style-indexed table in the EXE either: a scan of every
offset/stride (1–16 bytes per style) for an entry pair `(45,17)` at index 115
with a plausible pair at 98 yields only coincidences — the best candidate, file
`0x477C5` with stride 2, has neighbouring entries `(63,204), (9,0), (205,63),
(36,10), (0,205)…`, i.e. unrelated data. So the arithmetic or lookup happens
in code, most likely inside the glyph blitter.

The dialogue renders through the **region palette**, not an engine default:
`RESOURCE.GFF`'s `CPAL` 200/300 have nothing text-like at 45/17
(`(97,40,40)`/`(40,40,48)` and `(16,24,24)`/`(16,8,16)`), while the
`GPLDATA.GFF` palettes hold the game's orange there. The arena (region `0x2A`)
resolves to `GPLDATA PAL 41`, whose entries the captured screens map to
exactly:

| role | entry | colour |
|---|---:|---|
| dialogue ink | 45 | (255,166,0) |
| ink shade / outline | 17 | (32,32,56) |
| text panel face | 26 | (125,125,150) |
| text panel shadow | 25 | (113,113,138) |

`apps/dsun` uses those four entries for the UI colours (and the outline)
whenever a region palette is loaded, which is what makes the dialogue match
the captured screens; the entries mean nothing under a different palette, so
the assignment is guarded.

Other routes checked and closed:

- no `CMP AL,0xFE` instruction exists anywhere in the code, so the glyph byte
  is never compared at draw time; the pixel values must be translated another
  way (pre-translated buffer, `XLAT`, or used as palette indices directly).
- no `INT 10h AX=1010h`/`1012h` (set DAC register) calls: the palette is only
  ever written through port `0x3C8`.
- if the style mapped onto the colours arithmetically (`ink = style-70`,
  `shade = style-98`, which fits the single measured pair), the routine would
  contain `0x46` and `0x62`/`0x1C` close together — no such cluster exists.

Still open: the blitter itself. Glyph height is a *variable* (the chunk's
`u16` at +2, 9 for the shipped font), so multiply-by-9 is not a usable
signature — searching `imul ax,ax,9` / `mov cx,9` landed on sprite animation
records (`FUN_2df3_07a4` scales a 9-byte per-frame struct), not text. The next
pass should find the routine that indexes the chunk's 256-entry `u16` glyph
offset table by character code and walks `width × height` bytes. A second
measured style (a capture of a style-98 line, e.g. "The crowd throws money
down to you.") would pin the mapping with two data points and is cheaper than
more static hunting.

Landmarks confirmed in `DSUN.EXE` for the next pass:

- the DAC plumbing: `FUN_32f8_0514` writes a palette range from memory
  (`out 0x3C8` + RGB triples), `FUN_32f8_0544` reads one back, and
  `FUN_32f8_047c` is the per-frame palette-effect scheduler that fades a range
  and calls the writer. Other palette-port sites: `FUN_1980_2a8c`,
  `FUN_1980_58ad`. Only two callers of the writer exist, and neither sets the
  glyph entries — so the text colours are most likely applied per pixel at
  draw time, not by remapping palette entries `0xFE`/`0x14`.
- `FUN_242f_0426` uses `0xFE` as a *colour* for map cells, not text — a
  reminder that `0xFE`/`0x14` hits in code are not automatically the font.
- the 256-entry table at file `0x94F60` is not an opcode dispatch table (its
  entries are sorted, `0x9a5, 0x996, 0x983, …`).

The Ghidra project for `DSUN.EXE` at `tmp/ghidra-project` works headless:
`HOME=<scratch> XDG_CONFIG_HOME=<scratch>  /nix/store/471gifbdvs4yhqlwkz8ygcn607b3a9a0-ghidra-12.2/bin/ghidra-analyzeHeadless  <project> dsun -process -noanalysis -scriptPath <scripts> -postScript DumpAt.java <seg:off>`
decompiles a function; `FindScalar.java` / `FindStyle.java` search immediates.
Next: find the interpreter's `0x4F` handler and follow the style argument, or
break on the palette writes with a dialogue on screen and read the live palette
(entries `0xFE`/`0x14`) — that gives the real colours without the style table.

## Widget records (`WIND`, `BUTN`, `EBOX`, `APFM`)

These are geometry, not art: each carries extents and, for some kinds, the ids
of the art it draws. They share the 12-byte chunk prefix
`kind[4] + u32 length + u32 id`, then a field block whose interpretation is
still provisional.

| kind | observed fields | references |
|---|---|---|
| `WIND` | `u16` extents per window (e.g. 319x199, 320x200 for id 3000) | `EBOX` 15400/4500, `APFM` 11264, `BMP ` 3007/3009/3020/14000 |
| `BUTN` | `u16` extents per button (59x18, 100x116, 64x6, …) | `ICON` 18100, 11100, 11106, 11111, 2093, 13006, 16104/16105 |
| `EBOX` | own id repeated in-record, two `u16` extents | — |
| `APFM` | `u16` extents (320x200 or small), one further id | **none** — no `WIND`/`BUTN`/`EBOX` id appears in any record, as u32 or u16 |

Id ranges look screen-grouped — `WIND` 3000–3024, 3500, 10500/10501, 11500,
13500/13501, 14000–14002, 15500/15502/15503, 16500, 17500–17502; `BUTN` 2000+;
`EBOX` 4001–4004, 4500, 15400; `APFM` 1000–1072, 10201+ — which is why a
thousands digit is read as the owning screen (`EBOX` 15400 → screen 15,
`WIND` 10500 → screen 10). Unproven.

**What the engine draws.** `engine/uiwidget.h` decodes the two record kinds
that are confirmed, and `apps/dsun` walks the chain for the dialogue band:

```
WIND 3007 (318x58)  +24 -> EBOX 4500 (239x46)  +58 -> BMP 4002 (243x47)
                    portrait frame                     BMP 12000 (48x47)
```

The band is laid out from those records: the window art at (0,0), the text
box at (58,6), the plaque at (8,6) with the PORT face inset (8,7), the pager
arrows at (305,4)/(305,18). `ui_chrome` carries the art and those offsets
into the renderer, so the console and picture panels blit recorded art
instead of drawing a bordered rectangle; without art they fall back to the
primitives. The picture panel does not paint a background behind the plaque:
its index 0 must stay transparent over the band.

### Party / inventory screen art

The full-screen interface bitmaps are `BMP` chunks in `RESOURCE.GFF`. The
shell slices them by hand into native corner pieces plus clean edge strips
(`apps/dsun/ui_skin.c`); index 0 is transparent unless noted:

| BMP | size | role | slices |
|---|---|---|---|
| `13001` | 320x200 | stone backdrop (opaque) | drawn whole |
| `10003` | 265x178 | spiked screen frame | corners 40x20 at (0,0)/(225,0)/(0,158)/(225,158); top/bottom strips (60,0,40,20)/(60,158,40,20) tiled; sides (0,40,40,40)/(225,40,40,40) tiled |
| `10000` | 210x116 | relief panel with bottom plaque | top corners 26x22, bottom corners 26x30 (plaque ends); top strip (55,0,30,22), bottom (55,86,30,30) tiled; sides (0,40,26,30)/(184,40,26,30) tiled; the flood-filled opening is 26,22,26,30 |
| `12000` | 48x47 | portrait/item plaque, 32x32 open centre | 8,7,8,8 when used whole |
| `10001` | 192x28 | beveled horizontal bar | 7,5,11,13 |
| `20000`–`20013` | 48x95 | standing party portraits | — |

The frame's centre peaks are deliberately left out of the strips, so the
straight runs can repeat without smearing them; the four corners keep their
native pixels. The panel's flat interior is a Clay card, not a stretched
copy of the stone face.

Still placeholder: the speaker's *bitmap*. `showpic` passes 118/119, which are
neither `BMP` nor `ICON` ids, so the portrait frame is drawn empty with the id
inside it.

### How the `showpic` picture was found

The ids never resolved against `RESOURCE.GFF`, because the art is not there:
`GPLDATA.GFF` carries a `PORT` family (112 chunks, 32x32, top-down) that the
earlier passes never looked at — the searches had all been scoped to
`RESOURCE`. `showpic 118/119` are `PORT 118/119`.

What was tried first, and why each failed (worth not repeating):

| candidate | what it actually is |
|---|---|
| `SPIN` (180 chunks) | spell/psionic **descriptions**; its "art ids" are ASCII `ON`/`OR` read as u16. |
| `MONR` (1218 B) | **29 records of 42 bytes**, constant `119` at +6 — not a roster, not pictures. |
| `VECT` (256 u16) | signed delta pairs, not a picture map. |
| `GSEQ` (23 chunks) | RIFF/XMIDI **music sequences** (`FORM` / `XDIRINFO` / `CAT ` / `XMID`), not combat animation frames. |
| `ICON` 2090 | another empty frame like `BMP` 12000, not a portrait. |
| EXE runs dense in `BMP` ids | code: immediates stepping by −6. |
| pixel/luminance match over `RESOURCE` | the portraits weren't in that file; the CINE hit at r=0.58 was a green cutscene panel. |

`CHARSAVE`/`DARKRUN` carry no art at all (PSIN/PSST/SPST/CHAR/CACT/PREF/TEXT,
and ETME), so the character records were a dead end too.

**What is not in the data:** the screen layout. No chunk says "screen N opens
window X at (x,y) with buttons A, B in that order" — `APFM` was the candidate
and references no widget ids. Which widget appears where, in what order, and
with what text is in `DSUN.EXE`. Panels are therefore positioned by the
modern engine and dressed with the data's art.

## TODO

- [ ] `WIND`/`BUTN`/`EBOX`/`APFM` field semantics beyond extents and ids.
- [ ] Row order of the `RESOURCE.GFF` bitmaps: confirm against a live screen.
- [x] Multi-frame `ICON`/`BMP `: all frames decode (`res_bitmap_decode_frame`);
  the combat hit art uses every frame. Which frames are pressed/alternate UI
  states is still open.
- [ ] Palette for interface art: the `CPAL` chunks (768 B) are the candidate.
- [ ] Which engine screen uses which `WIND`/`BUTN` ids (EXE-side table).
