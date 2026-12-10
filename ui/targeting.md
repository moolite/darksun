---
title: Spell targeting (area/point) — original vs engine
---

# Spell targeting (point/area) — original vs engine

## The data (`BLESS`, id 70) — verified from the record

```
id 70 BLESS  level 1  target 1 (POINT)  area 200 ft  effect 7
duration 6/1 per level, unit 60 (rounds)  damage word 0xa0000100
```

So Bless is a **placement** spell: the player aims a 200-ft (20-tile) sphere
at a map point, and the effect (byte `0x07`, currently unmodelled) lands on
whoever is inside it. A targeting reticle is therefore part of the cast flow
for every `target == 1` spell — Fireball, Web, Grease, Colour Spray,
Stinking Cloud, Chaos, Cloudkill, Cone of Cold, the Conjure Elemental
family, and Bless.

## What the original does (matches the user's observation)

The observed behaviour — a reticle that redraws every frame and the game
appearing to "stall" while it draws — is consistent with the original's
cast path being a **loop**: the area spell asks for a map point, redraws
the scene plus a cursor/reticle each frame, and only returns when the mouse
button is released. GIL windows (`WIND`) are not involved: the base-band
`WIND` records are the title (`3000/3001/3004`), the dialogue band
(`3007` speech + `3008` response: five `BUTN 2076..2080` rows), and the
generic list panels `3009`/`3024` with ten `BUTN 2059..2068` rows and a
`BUTN 2056` title slot. None of them is a targeting widget, and none
carries the reticle art — the reticle is drawn into the play field by the
cast loop itself, which is why it can flicker with the frame.

## Engine side: what exists and what does not

- `area_tiles()` and `area_hit()` in `engine/src/combat/combat.c` implement
  the geometry (sphere / one-tile line / 90-degree cone) from the record's
  `target` + `area` fields; they are private.
- `gpl_combat_cast()` takes an explicit target object and picks its own
  centre (the target's tile) — there is **no targeting step in the app**.
  `apps/dsun/main.c` casts the instant a bar/spell button is picked, aiming
  at the hovered enemy or the first opponent.
- Consequence: on our side an area spell hits the enemies standing near
  the chosen target, with no player placement and no reticle.

## Work item to reach the original's behaviour

1. Expose the geometry: `gpl_combat_area_radius(c, spell_id, caster, …)`
   and `gpl_combat_tile_in_area(spell_id, cx, cy, tx, ty)` built on the
   existing `area_tiles`/`area_hit`.
2. App: on a `target == 1` spell, enter an **aim mode** — move the reticle
   with the mouse, draw the affected tiles (or the radius ring) each frame,
   confirm on click, cancel on Esc. Cast with the clicked tile as centre.
3. Combat: accept an explicit centre tile in `gpl_combat_cast` instead of
   deriving it from the target object.
4. Model effect `0x07` (Bless) — still an unmodelled handler byte; the
   targeting work unblocks casting it in the intended way, but its effect
   (attack/save bonus for the caster's side) needs the handler decode.

## Screen map: which window belongs to which screen (2026-12-10, static)

The window loader is `GffGetChunk(kind, 0, id)` (`push kind; pushd 0; push id;
call far 0x2531:0x49e` — the generic loaders at file `0x2cfc4`/`0x2d07e`/
`0x2d1b2` are the MENU/BUTN/EBOX ones). Searching the image for the
hard-coded `WIND` ids gives the owning module:

| window | id site (file) | owner | screen |
|---|---|---|---|
| `3000` | `0x77f7f` | ovl26 | title/menu art |
| `3001` | `0x1cc7c` | resident | main menu |
| `3004` | `0x7e226`, `0x7e477` | ovl31 | title dialogs |
| `3007` | `0x7d0a2`, `0x7d3ce` | ovl30 | dialogue band (speech) |
| `3008` | `0x7d530` | ovl30 | dialogue response box |
| `3500` | `0x7d279` | ovl30 | dialogue variant |
| `3009` | `0x7454f` | ovl24 | 13-row list panel |
| `3011` | `0x65d33` | ovl17 | game menu (20 buttons) |
| `3012` | `0x67bfb` | ovl18 | 4-row panel |
| `3013` | `0x6336d`, `0x6413b` | ovl16 | 4-row panel |
| `3020` | `0x5f08c` | ovl11 | level-up / chooser (EBOX 15400) |
| `3024` | `0x53d23` | ovl2 | 15-button list panel |

**None of these overlays is the combat module** (combat is ovl28/39), so the
combat action bar and the spell/psionic books are not GIL windows at all -
they are drawn by the combat code. That also means the targeting reticle is
not a widget: it belongs to the cast loop, as the flicker shows.

## Live navigation that works (2026-12-10)

Keyboard is far more reliable than the mouse in the oracle:

| step | input |
|---|---|
| open the in-world icon grid | `KEY tab` |
| open the character (USE) screen | inside the grid, click the 3rd top icon (guest **175,70**) |
| select a member | click a portrait's **upper area** (guest 118,60 = slot 2) |
| bottom tab row | psionic **122,168**, magic **173,168**, effects **100,168** for slot 1 |
| close the screen | `KEY escape` |

The shipped save loads a party of four: slot 1 GARN (psionicist, discipline
Telepath), slot 2 **SHANDRA** - the ant-like cleric with four spell icons -
slots 3/4 GARN-like figures. Shandra is the caster to use for Bless.

## The spell book (verified from the user's Mistra screenshot)

The character screen's bottom row has **class toggles** - `CLERIC` and
`PSIONIC` (the second in their own terms: one per casting class the
character has). Clicking one switches the book page; the right pane then
shows the **level-1 tiles** of that class, and the caption bar at the
bottom names the tile under the cursor (`BLESS` in the shot). The title
reads `MISTRA` because the question mark in it is the glyph the game uses
for the "slot selected" marker.

The tiles are *not* per-class icons: every tile is cut from one shared
sprite sheet, and the same spot shows the same sign for every class (the
cleric page's first tile is a **bow/arrow** sign, which has nothing to do
with Bless - the tile is just the level-1 slot). The caption, not the art,
identifies the spell.

So a faithful port needs only two things from the book: a class toggle pair
(`CLERIC`/`PSIONIC`, from the existing strings `TOGGLE SPELLS & PSIONICS`)
and a grid of level-N slots whose caption comes from `ds_spell_name`.
Mistra is the cleric (slot 4 in the shipped party); Bless is her first
level-1 tile.

### Where the caption text comes from (verified)

The spell names are not taken from the `SPIN` chunk for the caption: the
resident image carries the power-name table in id order, and the cleric
block starts at file **`0x4b403` = `BLESS` (id 70)**, followed by CURSE
(71), CURE LIGHT WOUNDS (72), CAUSE LIGHT WOUNDS (73), ENTANGLE (74),
INVISIBILITY TO UNDEAD (75), MAGICAL STONE (76), PROTECTION FROM EVIL (77),
REMOVE FEAR (78), CAUSE FEAR (79), SHILLELAGH (80), AID (81) ...

So `name = the N-th NUL-terminated string from 0x4b403` where `N = id-70`
for the cleric band, and the engine's own `ds_spell_name(id)` already gives
the same strings (the SPIN names match word for word). A port needs no new
data: the caption is `ds_spell_name(tile_spell_id)`.

## Why headless clicks land in the wrong place (diagnosed 2026-12-10)

`MOUSEMOVE` sets DosBox's internal `mouse.x/y` (`Mouse_DebugSetPosition`)
and **queues no `MOUSE_MOVED` event**; with a PS/2 callback installed,
`Mouse_AddEvent` is skipped entirely. So the position only reaches the
guest through whatever the guest polls:

- DS1 polls **INT 33h function 3** (`file 0x365bb`, inside a `cli` wrapper)
  and positions through **function 4** (`file 0x36676`). Both read
  `POS_X = mouse.x & mouse.gran_x`; nothing in the image calls the
  granularity setters (`function 0xF`) - only the range setters
  (functions 7/8, wrappers at `file 0x36645`/`0x3665d`).
- Buttons are queued (`MOUSEBUTTON ...` lifts the PS/2 guard), and the
  press record carries `mouse.last_pressed_x/y` at press time - which is
  why "move then click" sometimes works and plain hovering never updates
  a caption.

**FIXED (2026-12-10):** `Mouse_DebugSetPosition` now clamps, optionally sets
the OS cursor (`MOUSEMOVE x y [user]`), and calls `Mouse_DebugMotion()`,
which queues `MOUSE_HAS_MOVED` with the PS/2 guard lifted exactly like the
proven `Mouse_DebugButton`. `mcpc.py` gained `mouse_move(d, x, y)` for
move-without-click. Hunk headers were recomputed; all seven patches still
apply cleanly to the pristine dosbox-x source and no `.rej` remains.

To pick up the change, the `dosbox-x-debug` derivation has to be *rebuilt*,
not substituted: `nix build` returned the pre-edit output path from the
binary cache even though the store copy of `0005-mcp-mouse.patch` already
contained the new code, so force it with
`nix-store --realise <drv> --check` (or `--rebuild`).

Verification once rebuilt: `MOUSEMOVE` to a tile and read `MOUSESTATE`;
then hover a spell tile - the caption bar should change (BLESS), which
proves the guest's INT 33h function-3 poll saw the move.

## The pointer and the icon grid (verified 2026-12-10)

The combat action surface is **icon-driven**, and the pointer it reads is
`DS:0369` — the current mouse pixel. Confirmed by its ~40 users, which all
shift it right by 5 (`>>5`, 32-px cells) to get a map coordinate.

The handler `sub_7ff30` (file `0x8027b`) turns the pointer into an icon
cell and indexes the icon table `[bx+0x15] * 0x48`; when the pointer is
over no icon the index falls back to the immediate `0x22` (34). The icon
groups are walked by `sub_801d0` (file `0x801c6`): clamp to `0..0x23`,
wrap at `0x7ffe`, skip empty entries, one `0x598:0x2e5` call per entry.

So the 20 entries of the switch at `0x800a3` select **icon-grid entries**
(attack, defend, cast, use, turn...), not movement steps. The compass
steps live in a different routine: the walker copy of the same switch at
file `0x812d6`, which keeps stepping while the walk stays legal (bounded
at `0x140` cells).

Engine: `gpl_combat_option()` is our single action entry; the arrow keys
map onto it as a UX shortcut while the icon grid is not modelled. The
action numbers are ours (`COMBAT_ACTION_*`), not the game's icon ids.

### `0x2BCD + n` is a GUI control id, not an art id (verified 2026-12-10)

The combatant loop at file `0x7eef0..0x7f120` and the spell path at
`0x7f050..` both do:

```
mov ax, [bx+23]          ; the record's aoe_id
add ax, 0x2BCD           ; -> a GUI control id
(GffGetChunk "ICON" ...) ; the art behind that control
```

`0x2BCD` is the **first list control** of the party/inventory windows
(`ScreenIds.FirstListControl` in the cross-check project; the container
window uses `0x2BCD..0x2BD2`, the spell picker `0x2BCD..0x2BE1`, the
effect screen `0x2BCD..0x2BEF`). So `0x2BCD + aoe_id` is an icon's
**button slot**, and the ICON chunk id the loop passes (`+0x0b` at
`0x7f0xx`, i.e. `aoe_id + 0x2bd8`) is a *different* art-space id.

The 196-record `aoe_id` column is a dense enum: 46 records carry 0..44
(unique per spell: COLOR SPRAY 0, GREASE 1, ... FLAME STRIKE 37, and the
unused innate powers 38..44), 149 carry 0xFF (none). So the icon control
of a spell is `0x2BCD + its aoe_id`; the effect-icon table at `0x7f2c2`
(42 entries, descending `0x3eb..0x48`) is the art offset table for those
controls, and the walker limit `0x7ffe` is a generic "skip" sentinel,
not 0x7ffe = 32766.

Open: which ICON chunk id each control resolves to (the `+0x0b` addend at
`0x7f0a9`), and the 0x48-byte record the combat loop reads.
