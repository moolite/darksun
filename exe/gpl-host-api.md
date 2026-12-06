---
title: GPL host API (engine services)
---

# GPL host API

The VM decodes bytecode and expressions; everything that touches game state is
a **host** call. This page records the static evidence for that boundary and
the request-code dispatch tables, and documents the C interface in
`engine/include/engine/gplhost.h`.

`tools/gplreq.py DSUN.EXE [--json]` reproduces both tables below by walking
the MZ header, stub descriptor, overlay payload and dispatcher. Add
`--code N` to disassemble one arm with correct bounds, `--calls` for its
correlated calls, `--helper OFF` for a module-local helper,
`--overlay ID --entry OFF` for an arbitrary overlay target, and
`--far SEG:OFF` to resolve/disassemble any far pointer.

## 1. Where Request (0x22) goes

The VM's Request handler pushes the four decoded parameters and calls an
overlay stub. Both games use the same shape; only addresses differ.

### DS1

| step | address |
|---|---|
| dispatch-table slot 0x22 | file `0xa978` |
| push P3..P0 from VM `es:0xbc..0xc0`, then `lcall 0x42e0:0x61` | `0xa98e..0xa9aa` |
| stub segment `0x42e0`, descriptor | file `0x48200` |
| descriptor payload `+0x2d080` from overlay base `0x52eb0` | code file `0x7ff30` (size `0x140b`, 22 stubs) |
| request dispatcher entry (stub index 13) | module `0x0000` |
| bounds check `dec bx; cmp 0x13` (codes 1..20) | `0x7ff45` |
| jump table (20 words) | module `0x0177`, file `0x800a7` |

### DS2

| step | address |
|---|---|
| dispatch-table slot 0x22 | file `0xd444` |
| `lcall 0x4787:0x66` | `0xd46b` |
| stub segment `0x4787`, descriptor | file `0x4ca70` |
| descriptor payload `+0x34840` from overlay base `0x57580` | code file `0x8bdc0` (size `0x28a0`, 40 stubs) |
| request dispatcher entry (stub index 14, entry `0x169`) | module `0x0169` |
| bounds check `dec bx; cmp 0x34` (codes 1..53) | `0x8bf3f` |
| jump table (53 words) | module `0x06c7`, file `0x8c487` |

Overlay mapping follows `overlay-formats.md`: file = MZ header size +
segment×16 for descriptors, and payload = overlay-area base + descriptor
dword. Overlay code is segment-relative; a handler's module offset is the
file address minus the payload file address.

## 2. DS1 request codes (1..20)

Module offsets from the jump table; file = `0x7ff30 + offset`.

| code | module | file | evidence / meaning |
|---:|---:|---:|---|
| 1 | `0x0025` | `0x7ff55` | rest (pushes 1, calls `0x73d`); docs: 1/4 rest |
| 2 | `0x0035` | `0x7ff65` | pushes object + P2, calls `0x167` |
| 3 | `0x0040` | `0x7ff70` | pushes P2/P3 + object, calls `0x1bd` |
| 4 | `0x0052` | `0x7ff82` | rest variant (pushes 0 to `0x73d`) |
| 5 | `0x0059` | `0x7ff89` | activate object (push object → `0xcf`) |
| 6 | `0x0060` | `0x7ff90` | pushes P2, calls `0x9f7` |
| 7 | `0x006b` | `0x7ff9b` | far `0x13f:0x90`, P2/P3 + object → `0xa11` |
| 8 | `0x008b` | `0x7ffbb` | random encounter: local `0xcb4` = file `0x80be4` (combat-flow) |
| 9 | `0x009c` | `0x7ffcc` | set state; object>0, calls `0xe4c` |
| 10 | `0x00e4` | `0x80014` | mask `0x40` + P2/P3 → far `0x58:0x52` (flag write) |
| 11 | `0x00f3` | `0x80023` | mask `0x40` → far `0x58:0x83` (flag write) |
| 12 | `0x00f7` | `0x80027` | mask `0x80` → far `0x58:0x83` (flag write) |
| 13 | `0x00fc` | `0x8002c` | mask `0x80` → far `0x58:0x83` (flag write) |
| 14 | `0x010c` | `0x8003c` | local `0xf19` |
| 15 | `0x0113` | `0x80043` | pushes 1, far `0x88:0x2927` |
| 16 | `0x011c` | `0x8004c` | far `0x530:0xa2` with P2 byte |
| 17 | `0x0128` | `0x80058` | coordinate-place: object<0, coords <<4, far `0x600:0x43` |
| 18 | `0x0151` | `0x80081` | P2 + object → `0x120c` |
| 19 | `0x015e` | `0x8008e` | sets word `0x116a = 1` |
| 20 | `0x0166` | `0x80096` | P2 → `0x12e9` |

Codes appear in scripts as `request N, object, arg2, arg3`; the overlay
handler reads the code at `[bp+6]`, the object at `[bp+8]`, and the two dword
arguments at `[bp+0xa]`/`[bp+0xe]`.

## 3. DS2 request codes (1..53)

Module offsets from the DS2 jump table (`0x8bdc0 + offset`). Handler identity
is not yet decoded for every arm; documented ones are marked.

| code | module | notes |
|---:|---:|---|
| 1 | `0x02b1` | |
| 2 | `0x02bf` | |
| 3 | `0x02cc` | |
| 4 | `0x02e0` | rest variant (same family as DS1 1/4) |
| 5 | `0x02e8` | activate; pair-carrying applier arm |
| 6 | `0x02f9` | |
| 7 | `0x0312` | |
| 8 | `0x0326` | |
| 9 | `0x0339` | set state |
| 10 | `0x03bc` | |
| 11 | `0x03c1` | |
| 12 | `0x03c6` | |
| 13 | `0x03cc` | |
| 14 | `0x03d2` | |
| 15 | `0x03f3` | |
| 16 | `0x06c1` | default/no-op arm |
| 17 | `0x03fd` | coordinate-place |
| 18 | `0x0427` | pair-carrying applier |
| 19 | `0x0438` | |
| 20 | `0x045a` | routes elsewhere (not an applier) |
| 21 | `0x0466` | routes elsewhere (not an applier) |
| 22 | `0x046d` | pair-carrying applier |
| 23 | `0x047e` | pair-carrying applier |
| 24 | `0x048f` | pair-carrying applier |
| 25 | `0x04c4` | |
| 26 | `0x04e0` | |
| 27 | `0x04ef` | |
| 28 | `0x0502` | |
| 29 | `0x051f` | |
| 30 | `0x0527` | |
| 31 | `0x052f` | resident flag-matrix bit OR |
| 32 | `0x053f` | resident flag-matrix AND-out |
| 33 | `0x0562` | |
| 34 | `0x0623` | |
| 35 | `0x062c` | |
| 36 | `0x0635` | set entity target (docs `gpl-bytecode.md`); resident `0xb8:0x139` pushes viewport globals into `0x262c`/`0x21ba` services | probable |
| 37 | `0x0657` | elevator operate (3-case) |
| 38 | `0x063d` | |
| 39 | `0x03e3` | send/move to destination |
| 40 | `0x04a0` | pair-carrying applier |
| 41 | `0x054f` | pair-carrying applier |
| 42 | `0x06c1` | default/no-op arm |
| 43 | `0x06c1` | default/no-op arm |
| 44 | `0x04d4` | |
| 45 | `0x04b1` | |
| 46 | `0x025e` | coordinate/placement chain: `0x18cd` (÷1000, <<4+8), overlay 30/13/4 bodies | probable: packed-coordinate placement |
| 47 | `0x020b` | |
| 48 | `0x01da` | |
| 49 | `0x01fb` | quantity set; pair-carrying applier |
| 50 | `0x06a0` | |
| 51 | `0x01ac` | |
| 52 | `0x03da` | |
| 53 | `0x018e` | tile-center placement via module-32 stub |

## 4. Host interface

`engine/include/engine/gplhost.h` defines `gpl_host`; install it with
`gpl_vm_set_host`. The VM keeps presentation callbacks separate
(`gpl_vm_set_text/menu/input/fields`).

| VM opcode | host entry | result |
|---|---|---|
| `0x22` request | `request(code, object, arg2, arg3)` | acc = return |
| `0x0F` getstatus | `get_status(object)` else `service(0x0F, p, n)` | acc = return |
| `0x10` getlos | `get_los(object, x, y)` else `service(0x10, …)` | acc = return |
| `0x1A` nextto | `next_to(a, b)` else `service(0x1A, …)` | acc = return |
| `0x25` clone | `service(0x25, …)` | acc = return |
| `0x34` getparty | `service(0x34, …)` | acc = return |
| `0x3D` readorders | `service(0x3D, …)` | acc = return |
| `0x41` setother | `service(0x41, …)` | acc = return |
| `0x49` setthing | `service(0x49, …)` | acc = return |
| `0x80` get range | `get_range(a, b)` else `service(0x80, …)` | acc = return |
| all other engine ops | `service(opcode, params, n)` | return ignored |
| `0x33` search | `search(target, tail, len)` | acc = return |
| `0x40` setrecord | `setrecord(object, fields, depth, value)` | acc = return |

The typed query callbacks take precedence over `service`. The current world
implementation uses the object state byte for `get_status`, Chebyshev
distance for `next_to`/`get range`, and a Bresenham line over the GMAP for
`get_los`; a cell with bit `0x40` blocks the line. These semantics are
**probable** until the original query routines are confirmed.

If no host is installed, engine opcodes fall back to the generic effects
callback, so existing tracing tools keep working. `gpl_request_name()` maps
known codes to names; `gplrun` installs a logging host, so running a chunk
shows semantic calls, e.g. `request 17 (place) obj=-8304 a2=14 a3=65`.

## 5. Correlated services

| target | evidence | meaning |
|---|---|---|
| `0x19742` (via `0x58:0x52`) | exploration-flow §2 | GMAP bit OR at (x,y) |
| `0x19773` (via `0x58:0x83`) | exploration-flow §2 | GMAP bit AND-NOT at (x,y) |
| `0x1fdc2` (via `0xa0:0x922`) | used by 2/5/9/20 | enumerate next object in a group; `0x270f` = end |
| `0x1f785` (via `0xa0:0x2e5`) | code 3 party loop | enumerate next party member |
| `0x1e72f` (via `0x90:0x13f`) | code 7 | lock/unlock pair around an object update |
| `0x1d597` (via `0x88:0x2927`) | code 15 | single-argument engine service |
| `0x1d584` (via `0x88:0x2914`) | rest helper | combat/no-rest check |
| `0x20ecd` (via `0xa0:0x1a2d`) | code 20 helper | item/record builder (see port-digs 2026-10-06) |
| `0x5c22` (via `0x0:0x822`) | roll helper | Borland `rand()` |
| `0x568be` (overlay 4 +0x42e) | code 6 | service taking P2 or 1000 |
| `0x62d43` (overlay 15 +0xd13) | code 2 | apply a byte to object/group |
| `0x82abe` (overlay 41 +0xe2e) | code 17 | placement primitive |
| `0x73725`-family (`0x530:0x70`) | code 2/5 | object byte write |
| `0xb8:0x1999` / `0xb8:0x2360` | code 5 | object record flag/bit update |

The rest helper also prints through `0x4d0:0x2a`: DGROUP `0x2524` and
`0x253d` are, at DS1 file `0x48960+off`, **"NO RESTING DURING COMBAT"** and
**"THE PARTY RESTS"**.

## 6. DS1 arm decompilation (first pass)

| code | action | helpers / calls | confidence |
|---:|---|---|---|
| 1 | rest(1) | `0x73d`: combat check (`0x88:0x2914`), strings, party loop | confirmed |
| 2 | apply byte P2 to object/group (frame/facing?) | `0x237`: `0x530:0x70`, enumerate `0xa0:0x922` | probable |
| 3 | skill/stat check (d100) | `0x28d` → `0x30b` (`0x598:0x25`, `0x4f8:0x84`), `0x488` roll via `rand()%100` | probable |
| 4 | rest(0) | same as 1 with 0 | confirmed |
| 5 | activate object/group | `0x19f`: toggle record bit 0x40 (stride 0x20 table at 0x6694), `0xb8:0x1999/0x2360` | probable |
| 6 | effect/fade id (0,1,100,200,300) | `0xac7` → ovr4+`0x42e`; constant table at ovr4 cs:`0x73c`; gated by 0x1162 | probable |
| 7 | spawn object at tile coords | `0xae1`: copies 8-byte template DGROUP 0x251c, coords<<4+8, `0xb8:0x55a`, guarded by `0x90:0x13f` | probable |
| 8 | random encounter | `0xcb4`: loads `MONR`, divides by 42, loop over 0x2a-byte records | confirmed |
| 9 | set state | `0xf1c` (object table 0x6694, stride 0x20), enumerate `0xa0:0x922` | confirmed |
| 10 | GMAP OR 0x40 at (P2,P3) | `0x58:0x52` | confirmed |
| 11 | GMAP AND-NOT 0x40 | `0x58:0x83` | confirmed |
| 12 | GMAP OR 0x80 | branch to `0x10` body with mask 0x80 | confirmed |
| 13 | GMAP AND-NOT 0x80 | branch to `0x11` body with mask 0x80 | confirmed |
| 14 | arena bout | handler `0xfe9` closes text windows, clones `OJFF` 296 (Celgor, field 1, allegiance 1, Dex/AC buffs), 171 (rampager) and two 269 sligs near the active member, sets party allegiance 4 (the whole party joins the fight), centers the view on Celgor and enters combat; returns when the bout ends | confirmed (OpenDS VM/RE capture, used by `GPL2@1`) |
| 15 | force walk mode | stores immediate 1 to DGROUP 0x4c25/0x11b8 (interaction mode; docs exploration-flow) and runs the mode router | confirmed |
| 16 | MEL music branch selector | `0x530:0xa2` = ovr15 entry 4009 caches P2 in `0xd9a`; resident `0x3b5a0` validates branch `1..0x22` against the per-song branch-count table DGROUP `0x1675` (stride 3, indexed by the current song byte `0x3d75`; `fn_361aa` does `imul ax,ax,3` then `[bx+0x1675]`) and updates the MEL branch state. Resolved handler file **`0x62fd9`** (ovr15 entry `0xfa9`, payload base `0x62030`); boot trace loads it at segment `0x62c3`. **Live-confirmed** (overlay 15 at `0x6276`): called `6276:0FA9` with P2=`0x11`, guard `0x1162`=`1`; the handler read P2 at `[bp+6]`, wrote `0xD9A`=`0x11` and returned to the caller | confirmed |
| 17 | place object | requires object<0; coords<<4; ovr41+`0xe2e` (camera window check) | confirmed |
| 18 | update party/NPC record | `0x120c`: table 0x360:0xc36, type==2, object>=4, `0x598:0x25` | probable |
| 19 | start combat / set combat-mode flag | handler sets module word `0x116a=1` and returns; the only corpus call site is the end of the dragon mindlink dialog (`GPL 20` @ `0x0661`), just before exit; `0x116a` is set/cleared in party/UI routines (`0x1a6ac`, `0x59d27`, `0x59e02`, `0x6185e`). Resolved: stub-overlay module **`0x15e`** (file **`0x8008e`**), bytes `c7 06 6a 11 01 00 eb 0b` = `mov word [0x116a],1; jmp +0x0b`; runtime = stub_base + `0x15e` | probable |
| 20 | count matching objects/party | `0x13b9`: loops 5..0x13f, type==2, tests party field with mask | probable |

**Interaction model (user-observed, runtime):** the cursor has three modes —
move (arrow), attack/aim, and inspect — cycled with a **right mouse click**.
Acting on the object under the cursor talks to NPCs, attacks, destroys (e.g.
doors) or picks up items. This is the runtime behaviour behind arm 15 ("force
walk mode" sets the interaction mode) and arm 14 ("interact with current
object"): the action performed depends on the current cursor mode.

"Confirmed" means the observable (strings, service address, or docs) pins the
semantics; "probable" means call structure and field constants agree but no
runtime trace yet; "provisional"/"unresolved" need a DOSBox capture or more
helper decompilation.

## 7. DS2 arm decompilation (first pass)

DS2 module offsets come from the jump table at module `0x6c7` (file
`0x8c487`); targets below are resolved with the same overlay procedure.

| code | module | resolved calls / notes | confidence |
|---:|---:|---|---|
| 1 | `0x02b1` | `0xcba` rest-style helper | probable |
| 2 | `0x02bf` | `0x7ac` | unresolved |
| 3 | `0x02cc` | `0x80b` | unresolved |
| 4 | `0x02e0` | rest variant (no calls) | probable |
| 5 | `0x02e8` | pushes `0x660`,`0x39` → shared applier `0x1a68` | confirmed (docs) |
| 6 | `0x02f9` | ovr13+`0x1856` (party/combat flags), ovr18+`0x2546` (encounter build), ovr13+`0x19f8` (party record init) | probable: start combat |
| 7 | `0x0312` | `0x1322` | unresolved |
| 8 | `0x0326` | `0x1547` | unresolved |
| 9 | `0x0339` | `0x17b1` (object table), enumerator `0xc8:0xd94` (res `0x23394`) | confirmed |
| 10 | `0x03bc` | mask `0x40` → resident `0x1ad47` (GMAP OR) | confirmed |
| 11 | `0x03c1` | mask `0x40` → resident `0x1ad78` (GMAP AND-NOT) | confirmed |
| 12 | `0x03c6` | mask `0x80` → resident `0x1ad47` (GMAP OR) | confirmed |
| 13 | `0x03cc` | mask `0x80` → resident `0x1ad78` (GMAP AND-NOT) | confirmed |
| 17 | `0x03fd` | jmp `0x6c1` guard; ovr37+`0x1073` placement | confirmed |
| 18 | `0x0427` | applier set (no direct calls) | confirmed (docs) |
| 22/23/24 | `0x046d`/`0x047e`/`0x048f` | appliers | confirmed (docs) |
| 31 | `0x052f` | resident `0x1ad47` | confirmed: flag-matrix OR |
| 32 | `0x053f` | resident `0x1ad78` | confirmed: flag-matrix AND-out |
| 37 | `0x0657` | `0x284d`, resident `0x1611b`, `0x1d2e` | confirmed: elevator |
| 39 | `0x03e3` | direct field writes | confirmed: send/move |
| 40/41 | `0x04a0`/`0x054f` | appliers | confirmed (docs) |
| 46 | `0x025e` | ovr30+`0xc21`, ovr13+`0x1bba`, `0x18cd`, `0x1a68`, ovr4+`0x24c7` | probable: packed-coordinate placement |
| 49 | `0x01fb` | direct quantity write | confirmed |
| 51 | `0x01ac` | resident `0xb0:0x2522` twice + ovr13+`0x1e81` | probable: skill/stat roll |
| 53 | `0x018e` | `0x1a68` tile-center placement | confirmed (docs) |

Additional arms (classified from `--code`/`--helper` disassembly):

| code | module | notes | confidence |
|---:|---:|---|---|
| 2 | `0x02bf` | `0x7ac`: object byte write via `0x5b0:0x75`, group enumerate | probable |
| 3 | `0x02cc` | `0x80b`: party/group skill-check loop (d100-style) | probable |
| 7 | `0x0312` | `0x1322`: 8-byte template + coords/1000 → spawn | probable |
| 8 | `0x0326` | `0x1547`: loads `MONR`, `/42` → random encounter | confirmed |
| 14 | `0x03d2` | `0x187c` is a bare `push bp/mov/pop/lret` stub | confirmed no-op |
| 15 | `0x03f3` | resident `0xb0:0x2535` with 1 (roll-style) | probable |
| 16 | `0x06c1` | default arm: returns DI | confirmed no-op |
| 19 | `0x0438` | sets globals `0x13fb=1`, `0x4458=P2`, `0x690=(P3==1)`: mode flags | probable |
| 20 | `0x045a` | `0x1a15`: loops party table `0x388:0xc33`, counts matches | probable |
| 21 | `0x0466` | returns word `0x143a` | confirmed |
| 22/23/24 | `0x046d`/`0x047e`/`0x048f` | applier codes `0xb6`/`0xa2`/`0x9d` | confirmed (docs) |
| 25 | `0x04c4` | writes byte P2 to `ES:0x308:0x6` | confirmed |
| 26 | `0x04e0` | `0x1b9f`: coordinate conversion (÷10, ×0x280) + dispatch | probable |
| 27 | `0x04ef` | `0x1f06`: coordinate digits → shared dispatcher | probable |
| 28 | `0x0502` | writes P2/P3 to `ES:0x370:0x36/0x34` | confirmed |
| 29/30 | `0x051f`/`0x0527` | `0x1f45`/`0x1fb7`: far `0:0x3f5a` panel calls with masks 9/0x40/0x28 | probable |
| 33 | `0x0562` | coordinate conversion (÷1000, <<4) into `0x14d7..` | probable |
| 34 | `0x0623` | writes P2 byte to `0x4459` | confirmed |
| 35 | `0x062c` | writes P2 byte to `0x4458` | confirmed |
| 36 | `0x0635` | resident `0xb8:0x139` (file `0x21929`) | probable: set entity target (docs) |
| 38 | `0x063d` | coords<<4 + resident `0xb8:0x1f3` (`0x219e3`) | probable (coordinate service) |
| 42/43 | `0x06c1` | default arm: returns DI | confirmed no-op |
| 44 | `0x04d4` | `0x22e0`: if global `0x13f7`, resident `0xb8:0xafa` (`0x222ea`) with P2 | probable: conditional service |
| 45 | `0x04b1` | `0x22fa`: record table `0x67bb`, stride `0x25`, active bit 0 → returns 0/1 | confirmed |
| 46 | `0x025e` | coordinate/placement chain: `0x18cd` (÷1000, <<4+8), overlay 30/13/4 bodies | probable |
| 47 | `0x020b` | coordinate conversion of P2 into `0x43d3/0x43d5` | probable |
| 48 | `0x01da` | object-range guard + `0x2327` with P2/P3 | probable |
| 50 | `0x06a0` | reads flags `0x14e4`/`0x14e3`, returns 0/1/2 | confirmed |
| 52 | `0x03da` | writes P2 byte to `0x14e7` | confirmed |

Arms with no direct calls are classified above; the remaining unclassified
ones (6, 44, 45, 46) involve overlay services that need their own helper
decompilation.

## 8. Reimplemented arms (C)

`gpl_request_ds1()` and `gpl_request_ds2()` in `engine/src/gpl/gplhost.c`
are the C reimplementation of the dispatch layer. They call the typed host
operations:

| arm(s) | host operation |
|---|---|
| DS1 1/4, DS2 1/4 | `rest(mode)` |
| DS1 2, DS2 2 | `object_byte(object, a2, a3)` |
| DS1 3, DS2 3/15 | `check(object, a2, a3)` |
| DS1 5 | `activate(object)` |
| DS2 6 | `combat(object, a2, a3)` |
| DS1 6 | `effect(a2)` |
| DS1 7, DS2 7 | `spawn(object, a2, a3)` |
| DS1 8, DS2 8 | `encounter(object, a2, a3)` |
| DS1 9 | `set_state(object, a2, a3)` |
| DS1 10/12, DS2 10/12 | `map_flag(a2, a3, 0x40/0x80, set=1)` |
| DS1 11/13, DS2 11/13 | `map_flag(a2, a3, 0x40/0x80, set=0)` |
| DS1 17, DS2 17/53 | `place(object, a2, a3)` |
| DS1 18 | `party_update(object, a2)` |
| DS1 20, DS2 20 | `count_matching(a2)` |
| DS2 21 | `get_global()` |
| DS2 45 | `query_record(object)` |
| DS2 50 | `get_state()` |
| DS2 14/16/42/43 | no-op (returns 0) |
| DS1 15 | `interaction_mode(1)` |
| DS1 16 | `music_branch(a2)` |
| DS1 19 | `combat(object, a2, a3)` |
| DS1 14 | `apply(code, object, a2, a3)` (provisional) |
| DS2 5/18/22/23/24/40/41 | `apply(code, object, a2, a3)` |
| DS2 19/25-30/33-36/38/44/46/47/48/52 | `apply(code, object, a2, a3)` |
| DS2 31/32 | `chunk_flag(set=1/0, a2, a3)` |
| DS2 37 | `elevator(object, a2, a3)` |
| DS2 39 | `send(object, a2, a3)` |
| DS2 49 | `set_quantity(object, a2, a3)` |
| anything else | raw `request`, then `arm_unknown`, then 0 |

Hosts implement only the operations they support; missing ones fall through.
The mapping is unit-tested with a mock host.


## 9. World-side implementation

`engine/gplworld.{c,h}` provides the first concrete implementation behind the
typed host operations. `gpl_world_create(arena, w, h)` builds:

- a `w*h` GMAP byte grid (bit `0x40` = blocked, `0x80` = special)
- an object table (`id`, `x`, `y`, `type`, `flags`, `state`, `byte`)
- party members (`object`, `type`, `flags`, `hp`)
- inventory slots (`object`, `item`, `quantity`)
- global bytes/word, two state flags, chunk-flag bytes, rest/encounter
  counters, a deterministic LCG for `check`.

`gpl_world_host_init(&host, world)` fills the typed callbacks and installs a
request entry that routes through `gpl_request_ds1`/`gpl_request_ds2`
according to `world->game` (1/2). It also installs a `service` callback that
implements the movement/inventory opcodes:

| opcode | behaviour |
|---|---|
| `0x41 setother` | set the acting object (`world->self`) |
| `0x08 hunt`, `0x32 fetch`, `0x37 follow` | order + target on the acting object |
| `0x36 flee` | flee order |
| `0x3A go` | order + x/y on the acting object |
| `0x3C goxy` | order + x/y on an explicit object |
| `0x3D readorders`, `0x09 getxy` | query order / packed x,y |
| `0x34 getparty` | count party members matching the mask |
| `0x35 fight`, request 6 | enter combat |
| `0x0C changemoney` | adjust and return money |
| `0x5D sound`, `0x5F music` | record the last sound/music id |
| `0x54 showpic`, `0x2A clearpic` | record picture id / visibility |
| `0x2F drop`, `0x39 give`, `0x5C take` | inventory quantity transfer |

`gpl_world_tick()` executes orders one tile per call: a 4-directional greedy
step toward the destination/target (x first), respecting GMAP bit `0x40`;
hunt/fetch/follow use the target object, flee moves away, and orders clear on
arrival. This mirrors the engine's greedy move_step (there is no A*).

This makes the arms executable end-to-end: `test_gplworld` drives DS1 flag/
place/activate/state/encounter/rest arms, DS2 quantity/chunk-flag/send/
elevator/state/combat arms, and the movement/inventory services, and checks
the resulting world state.

## 10. Runtime instrumentation (DOSBox-X save states)

DOSBox-X save states are ZIPs containing the full hardware snapshot (`CPU`,
`Memory`, `Vga`, etc.). They load with **F12 then L** (or Capture → Load
state) after selecting the slot; the machine/memory must match
(`MCH_VGA`, 8 MB in the DS1 checkpoints). Slot 1 was navigation, slot 2
combat.

Scanning the `Memory` entry for loaded GPL chunk prefixes gives the active
dialog scripts (verified memory scan):

| state | remark | active GPL chunks |
|---|---|---|
| slot 4 | dialog with choice | **2** |
| slot 5 | guard dialog | **136**, **141** |

The request-16 handler is **not resident** in the navigation/combat
snapshots; it appears only once dialog scripts load. Patching the handler
bytes in a copied state (`Memory` offsets `0x2a0243` for request 16 and
`0x2a0282` for request 19) loads correctly, but the snapshot is taken after
those calls, so advancing the dialog did not re-enter them. The reliable next step is to use `gplast inject` to prepend a targeted
request call to chunk 2/136/141 (or capture a pre-trigger state).

### Live debugger control (MCP)

DOSBox-X's upstream debugger MCP server (`mcp_server=<port>`) removes the pty
scraping step. `tools/debug/mcpc.py` binds the port, launches DOSBox-X with a
console pty, and exposes `CPU`, `EV`, `BP`, `DOS MCBS`, `MEMDUMPBIN`, … as
one-shot commands (see [debugging](debugging.md) for the verified recipe and
caveats). Runtime checks against checkpoint 8 so far:

- `DOS MCBS`: `DSUN` PSP `0x0814`, one 595,968-byte block at
  `0x0813`–`0x9994`; `COMMAND` at `0x0701`.
- The resident image maps linearly: `linear = file + 0x2E40` (`PSP 0x0814`),
  with segment immediates relocated by `+0x824`. The load module ends at
  `file 0x582A0`; overlay code beyond it is loaded on demand and is not
  contiguous. Overlay loads pass through the Borland runtime read at
  `3EA0:0004` / `3EB7:000D`.
- At an idle dialog the request-dispatcher bytes
  (`4B 83 FB 13`, `2E FF A7 77 01`) are absent from the DSUN block: the
  overlay is evicted. Arm the breakpoint while the overlay is loaded.
- MCP commands are only serviced while the debugger loop is paused
  (`alt+Pause`); resume with **F5**, not `EXEC RUN`.

### Field-number resolution against RDFF

`tools/gplrun GPLDATA.GFF CHUNK [ENTRY] [MAXSTEPS] [OBJECTS.GFF]` resolves
every complex field access: `obj & 0x7fff` selects the RDFF record in the
supplied GFF, and the tool prints the record length plus candidate byte/word
values at the field offset. Use it with `SEGOBJEX.GFF` (SL) or `OBJEX.GFF`
(WoTR) to turn field-id recovery into a data comparison instead of guessing.

**Decoded (2026-11-16):** field `0x13` (depth 1) is the object's *name* — the
16-byte string area at RDFF offset 50 (see
[objects](../formats/objects.md)). 133 print-string uses in the corpus; the
engine resolves it through `gpl_vm_set_strfields` +
`dsun_field_resolve_str`, with the app layer binding the arena slots
(`0x8025..0x8028` = templates 37–40) to the party members — the original
prints "Do not worry, Gerakis." for `obj[0x8025].13` (verified against a live
run: the composed dialog page in RAM reads exactly that). The numeric ids
(`0x47`–`0x4a`, `0x56`, `0x5f`, …) and the nested `0x02.*` string accesses
remain runtime-built; keep using `gpl_vm_set_fields` for those.

## 11. Open work

- Live-confirmation gaps: DS1 14 (interact), DS2 36 (set entity target) and
  DS2 46 (packed-coordinate placement) are classified but still marked
  probable/provisional.
- Runtime capture is blocked on catching an **overlay load**: break at
  `3EA0:0004` / `3EB7:000D`, record `CX`/`DS:DX`, and derive the live overlay
  base before arming request-handler breakpoints.
- Extend the world model beyond the first slice: 8-directional/wall-follow
  path repair, combat rounds, audio/UI routing, and the remaining
  field-numbered setrecord/search semantics.
- Field numbering for complex accesses is still runtime-built; keep using
  `gpl_vm_set_fields`.
