---
title: GPL Field Resolver
---

# GPL field resolver (complex operands, ids 0x00–0x5F)

**Decoded 2026-11-16** — statically, from `DSUN.EXE`, after the runtime hunt
pinned the anchors. The `obj[name].field` numbering is **not** in the game
data: it is an engine-side, per-entity-type table built at runtime.

## Address verification (2026-12-04)

Every function address on this page was re-checked against the byte-exact
unit map of `SL/data/DSUN.EXE` (`drive/project/map.tsv`, 4,500 units,
whole-image proof green). **The decoded algorithm below is unaffected** — its
semantics came from live dumps of the running VM, which remain valid. What
needed correcting are the *file offsets*, and the original values are kept
so the history stays legible.

| role | this page | verified unit | file offset | evidence |
|---|---|---|---|---|
| field offset lookup | file `0x1f6d4` | **`fn_1a2d4`** | `0x1a2d4` | code is `imul 0xc6; shl 1; mov ax,[bx+0x4cb4]; retf` — the documented lookup. `0x1f6d4 − 0x5400 = 0x1a2d4`: the MZ header size (`0x5400`) was added to an address that was already a file offset. |
| `get_field` | file `0xd669` | **`fn_838a`** | `0x838a` | touches all four globals the pseudo-code names — `[es:bx+0xc36]` (type, ×3), `[es:bx+0x53f5]` (record size), `0x53dd` (pool), `0x42d0` (return) — in that order. No constant maps `0x838a` to `0xd669`; the older value is a different, earlier guess. |
| bytecode fetch (`fetch_byte`/`pop_byte`/`pop_u16`) | `0xc619`/`0xc5f8`/`0xc5d7` | **`fn_c544`** | `0xc544..0xc63a` | all three sites fall inside `fn_c544` and carry the BCC stack-check prologue; the page's offsets are real, only the enclosing function was unnamed. |
| complex-operand evaluator | `0xc7a0` | `fn_c63a` (**not** an evaluator) | `0xc63a` | `fn_c63a` is coordinate/camera arithmetic (`[0x1072]`, `[0x1076]`, `cs:0xe1a`); the `0x8000` selector gate is in **`fn_5b10`/`fn_5b4c`** (`VM:0x321`, file `0xb341`) — see below. |
| entity slot scan | `0x1fdc2` | **`fn_1a793`** | `0x1a793` | the scan loop: `push 0x48; push di; call 0x826:9; cmp ax,[bp+8]`, `inc di` up to `0x140`. It is a `0x1a0a:`-relative sibling of the offset lookup (`0x1a0a:0x6f3`). |
| value extractor | (called "type convert", `0xda28`) | **`fn_36d1`** via far `0:0x36d1` | `0x36d1` | not a type converter: `fn_838a` computes `class = byte[0x1c2+tcode]` and calls `0:0x36d1` — the far `les/lds` + `rep movsw` copier, sized by class. `0xda28` is unrelated camera code. |
| field getter entry | `0x826:0009` | **overlay 36 `fn_8269e`** | `0x8269e` | `0x826:9` is **not** `get_field`: it lands in overlay 36's code, which far-calls `fn_182ca` and `fn_24aa4`. The real body has a second entry, `0x826:0x12a` = `fn_838a`. |
Correction of the correction: an earlier pass in `drive` proposed `file + 0x5400`
as a general rule. It holds for the offset lookup only; `get_field` refutes it,
so no single relocation model explains the page's values.

### What this does **not** invalidate

The field type codes (`0x537A`), the size classes (`0x1C2`), the per-type
offset rows and the entity-type table (`ctx:0xC36`) were read from a live
DOSBox save state — a snapshot of VM memory, i.e. runtime addresses, not file
offsets. The mistakes above are transcription errors in the *file* column,
not evidence that the dumps were misread. `fieldmap.c` therefore stands.

### Cross-links

The generated [Map cross-links](crosslink.md) and
[Address index](../appendix/address-index.md) resolve both the original and
the corrected values to their units.

## Complex accesses in the shipped corpus (0xB1..0xBF)

Static census over every `GPL ` chunk of the SL `GPLDATA.GFF` (217 chunks,
`gplast dump`), with the encoding read from `engine/src/gpl/gplvm.c:460`:

    dispatch (0xB1..0xBF) | u16 object | u8 depth | depth x u8 field id

**1,006 access sites in 170 of the 217 chunks** — the field resolver is not
an edge case, it is the main way scripts touch entities.

### Depth (number of chained field ids)

| depth | sites | | depth | sites |
|---:|---:|---|---:|---:|
| 37 | 318 | | 40 | 86 |
| 39 | 193 | | 44 | 49 |
| 1 | 192 | | 38 | 142 |

Depth 37–44 are **not** field chains: they are the complex *write* form's
datatype byte plus block. Depth 1 (192 sites) is the simple
`obj[name].field` read the resolver page describes.

### Field ids (most frequent)

`1` (719), `72` (354), `19` (149), `75` (127), `73` (85), `71` (80),
`2` (78), `74` (54), `95` (48), `86` (37), `21` (35), `0` (17).

`0x48` (72) — the object-id field the entity scan matches on — is the
second most common, behind `1`. `0x4b` (75), `0x49` (73) and `0x47` (71)
form a cluster with it, consistent with the party combat record fields the
page already maps.

### Object words confirm the 0x8000 split

| word | count | meaning |
|---|---:|---|
| `0xb180` | 794 | `>= 0x8000` → the **special-id** path (table of 6), not an entity slot |
| `0x8026`/`0x8027`/`0x802c` | 77 | `>= 0x8000`, low byte 0x26–0x2c — the same special-id family |
| `0x00d6`, `0x0093`, `0x003f`, `0x0028`, `0x0033` | <20 | `< 0x8000` → entity **slot** index, resolved by the slot scan |

So 871 of 1,006 sites (87%) take the special-id branch and only the small
`< 0x8000` minority reach `get_field` through the scan. That is why the slot
scan breakpoint never fired from menus: the common case is the six special
ids, handled before any per-type lookup.

**Consequence for the open question:** the `0x8000` evaluator is the hot
path, and it is what a breakpoint on the *slot scan* would never catch.
Break on the **special-id table read** (the far entry into `fn_1a793`'s
neighbour region) instead, or on `fn_838a`'s second entry `0x826:12a` only
for the slot-indexed minority.

### A second, distinct `0x8000` gate — the game-object layer (found)

The `>= 0x8000` split above is the **GPL VM's** special-id handling; its
gate is now located too (`fn_5b10`/`fn_5b4c`, selector `VM:0x321`) — see
below. First, a *different* `0x8000` compare lives in the game-logic
overlays, and is decoded in full (oracle `fn_62b86`, file `0x62b86`,
Ghidra `a000:f416`; overlay 15):

    fn_62b86(obj, code, flag):
      si = ds:0x6694 + obj*0x20          ; 0x20-stride object table
      id = [si+0x1a]
      if word [si+0x15] == 0x8000:  jmp 0x2c8c   ; special object
      else:                         ...          ; normal path -> fn_1f8c9

The field `[obj+0x15]` is also used as an **index** into a `0x48`-stride
table at `ds:0x57cc` (`fn_62c60`: `les bx,[0x57cc]; imul ax,0x48`), so
`0x8000` is a sentinel meaning "not a normal table index". The special
path (`fn_62c8c`) calls the classifier `fn_62b63(id)`, which returns 1 for
`id ∈ [0x46a,0x49c] ∪ [0x803,0x898]`, and then far-calls `0x8:0x319`.
Callers are the input dispatchers `fn_5eefb`/`fn_5f74e` (overlay 11); the
former is keyboard handling (`cmp ax,0x4/0x10/0x40`) that calls
`fn_62b86(obj=[si], code=[0x4979], 0)` on key `0x10`.

So the *game object's* `0x8000` is ordinary per-object field dispatch — it
is neither behind an indirect call nor a hidden evaluator function, which
is why neither pattern hunting nor the breakpoints found it.

### The VM-side gate (`0x321`) — also found

The **GPL VM's** own `0x8000` compare is `fn_5b10`/`fn_5b4c` on the
**selector word `VM:0x321`** (not the `+0x35F` globals — those are inputs
to the individual special-id cases). See the "Open" list: `<= 0x8000`
iterates entities via `1a0a:0x2e5`, `> 0x8000` negates to a count and
iterates via `1a0a:0x34d`. Only the 6-id BSS jump table (`0x30A6`) that
feeds `0x321` remains open.

## The call chain

| step | address (linked / file) | role |
|---|---|---|
| complex-operand evaluator | `0xC7A0`-ish fn, file `0xc7a0..0xc876` | id < `0x8000` → record path; id ≥ `0x8000` → 6-entry special-id table (reads VM globals at `0x3781:0x35F..0x369`) |
| id → entity slot scan | `0x1A0A:0234`+ callers, file `0x1fdc2` | scans up to `0x140` slots, matching each entity's **field `0x48`** against the object id |
| **field getter** | `0x826:0009`, file `0xd669` (**verified `fn_838a`, file `0x838a`**) | `get_field(slot, field_id)` — everything below |
| offset lookup | `0x1A0A:0234`, file `0x1f6d4` (**verified `fn_1a2d4`, file `0x1a2d4`**) | `offset = word[0x4CB4 + type*0xC6 + field_id*2]` (`0xFFFF` = invalid) |

## `get_field(slot, field_id)` (file `0xd669` — verified `fn_838a` at `0x838a`, see above)

```
type    = byte [ctx:0xC36 + slot*3]        ; ctx = linked 0x3972 (runtime 0x4196)
record  = far[0x53DD + type*4]             ; per-type record pool base
        + word[0x53F5 + type*2]            ; per-type record size (scale)
        * word[ctx:0xC37 + slot*3]         ; the slot's sub-index
offset  = word[0x4CB4 + type*0xC6 + field_id*2]
tcode   = byte[0x537A + field_id]          ; per-field type code
value   = load(record + offset) sized by class = byte[0x1C2 + tcode]
          class 2 = signed word, class 4 = dword, else = signed byte;
          tcode >= 0x80 → dword (a far POINTER, e.g. the name)
if tcode < 0x10: value = convert(value, tcode)   ; call at file 0xda28
```

All `0x…` offsets are **DGROUP** (linked `0x4356`, runtime `0x4B7A`).
`0x1C2` (size classes) is initialised in the EXE; `0x4CB4` (offsets,
`type*0xC6` stride ≈ 99 field ids per type) and `0x537A` (type codes) are
**BSS — runtime-built**, presumably from the GFF struct table (the schema's
page clusters `1010..1652`, `2000..2646` reappear as offsets in type rows
9–11). Extract them live: `MEMDUMPBIN 4b7a:4c00 0C00` / `4b7a:5300 0100`.

## Field type codes (`0x537A`, live)

| id | code | meaning |
|---:|---:|---|
| `0x01` | 0x16 | ? |
| `0x13` | **0x90** | **name — dword pointer** (≥0x80 class) |
| `0x29`/`0x2a` | 0x14 | dword |
| `0x47`/`0x4c`… | 0x13 | signed word |
| `0x48` | 0x04 | word — **the object-id field** (entity scan matches on it) |
| `0x10`,`0x49`… | 0x10 | byte |
| `0x5e` | 0x99 | special (≥0x80) |

## Entity types (live, `ctx:0xC36`)

| type | record base (live) | scale | identity |
|---:|---|---:|---|
| 1 | `7563:0004` | 0x15 (21) | 14 slots (sub 13, 22–25 …) — arena/scenery entities? |
| 2 | `77BD:0004` | **0x3A (58)** | **party combat records** (slots 0–3 = the party) |
| 3 | `78E7:0004` | 0x19 (25) | — |
| 4 | `7771:0004` | 0x47 (71) | — |
| 5 | `7856:0004` | 0x14 (20) | — |

Type-2 offsets vs the verified 58-byte combat record ([saves](../formats/saves.md)):
field `0x49`→+2 = **psp**, `0x46`→+8 = **ready_item**, `0x4a`→+0xC =
**pack_index**, `0x4d`→+0xE, `0x4c`→+0x11, `0x5f`→+0x20, `0x06`→+0x14 —
the engine numbering and the save schema are the same record.

## Cross-checks

- The entity scan (`0x1fdc2`) reads **field `0x48`** of every slot to find an
  object by id — so `0x48` is whatever per-type offset the id lives at
  (type 3: +0x10).
- Corpus hypotheses fit: `0x48` is combatant-compared (with a −119 sentinel
  == `0x270f`? no — −119 is `0xff89`… recheck), `0x49` rolled against dice
  (psp-adjacent +2 offset family).
- Type rows 9–11 carry offsets `0x100..0x3E9` — the GFF struct table's
  `1010..1652`/`2000..2646` pages, confirming the schema *is* the source the
  runtime table is built from.

## The bytecode fetch (file `0xc5d7..0xc656`, inside `fn_c544`)

The interpreter's operand readers, in the evaluator's own module:

| addr (file) | role |
|---|---|
| `0xc619` | `fetch_byte()`: `byte[far[VM:0x255] + word[VM:0x295 + word[VM:0x192]*2] + word[VM:0x193]]` |
| `0xc5f8` | `pop_byte()` = fetch + advance (`0xbe38` bumps the pc) |
| `0xc5d7` | `pop_u16()` = two pops, **big-endian** (`shl 8; add`) — matches our engine |

VM = linked `0x3781` / runtime `0x3FA5`. Live values (intro save): chunk
pool `0x72F1:0004`, globals at `+0x35F..0x369` = `(521, 0, 3, 3, 47, 0)` —
the special-id cases return these (e.g. `47` = entity slot 47, a type-1
slot). This is why CPU logs never caught chunk-segment reads with the
operands `0x753x`: the pool pointer lives in the VM block and the fetch is
`es:(bx)` off that.

## Live verification (party record, save slot 1)

`get_field` on the party (type 2, slots 0–3, records at `0x77BD4+0x3A*sub`):

| field | offset | live value | saves.md |
|---:|---:|---|---|
| `0x49` | +2 | **27** | psp (Gerakis PSP 27) ✓ |
| `0x46` | +8 | 518 | ready/weapon index ✓ |
| `0x4a` | +0xC | **9999** | pack = none ✓ |
| `0x5f` | +0x20 | 7 | — |
| `0x06` | +0x14 | 0 | — |

Type-3 records (pool `0x78E74`, 25 B) are **items with inline names**:
`"Sling\0te\NAMEIX\*.oda"`, `"Staff Sling"`, `"Bow"`, `"Great Axe"` —
name first, sprite path after.

The party *name* sits inline at type-2 record **+0x28** (Gerakis at
`0x77BD4+0x28 = 0x77BFC`), but the offset table has **no `0x13` row for
type 2** — so the `.13` name read for special ids does *not* go through
`get_field`; it has its own handler (open below).

## Engine adoption (2026-11-16)

The engine now implements the decoded map for the party family:

- `engine/include/engine/fieldmap.h`, `engine/src/gpl/fieldmap.c` carry the
  field type codes (original `0x537A`), the size-class dispatch (`0x1C2`:
  2 = signed word, 4 = dword, 0x80+ codes = dword far pointers, everything
  else = **signed byte**) and the verified type-2 offset row, reproduced
  from the live extraction. `dsun_field_offset/width/read` mirror
  `get_field`'s value part exactly.
- `gpl_party_member` keeps the member's raw 58-byte combat record; the save
  loader copies it and the no-save fixture synthesizes it at the save-schema
  offsets (Gerakis PSP 27 — the live-verified value; others unrecorded = 0).
- `gpl_world_party_for_object()` maps complex-operand objects to members:
  arena slots `0x8025 + i` and save handles `0x8300, 0x82FF, 0x82FE, 0x82FD`
  (the u16 of `-32000 - i`; note they descend).
- `apps/dsun` reads party fields through `dsun_field_read` (numeric) and the
  member name (string); everything else keeps the RDFF candidate resolver.
- **Field `0x48` is engine-side** (like the `.13` name): the fight scripts
  use it purely in object contexts (hunt/wait/clear-los operands, `== -87`
  handle comparisons, "both fighters on one target"), and the decoded
  type-2 row has no such entry — it is the combatant's **engagement
  target**. The engine keeps it in the world's movement-order target
  column (`gpl_object.target`, the one `hunt`/`follow` write) and
  `app_field` reads it ahead of the record map. Pinned by the scripted
  fight (`--scriptfight`, see
  [objects](../formats/objects.md)); a live check against the original's
  slot scan is still open.
- The scripted gladiator fight now exercises the reads in a scene: chunk 3
  @374 (mobilization: psp gate `0x49 > 2`, target equality, hostility,
  hunts, inlos arming), chunk 74 @89 (`fight` opcode → the native sim),
  chunk 74 @135/171 (award, printing names through field `0x13`).

Caveat mirrored from the original: byte-class fields (`0x10`/`0x11` codes,
e.g. `0x46`, `0x49`, `0x4a`) load a **signed byte** — item indices above 255
truncate (`9999` reads as `0x0F`). That is the original's behaviour, pinned
by the table dump, not an engine bug.

## Open

- [x] Fight scripts run in a scene — `--scriptfight` wires the script
      fight (2026-11-17): runtime trigger-registration statements,
      `fight` opcode callback, inlos dispatch, award entries; field reads
      (`0x49` psp, `0x48` targets, `0x13` names) execute live.
- [x] **The VM-side `0x8000` gate is located** (2026-12-05, static decompile).
      The word compared against `0x8000` is `VM:0x321` (VM seg linked
      `0x3781`), not the globals at `+0x35F`. The routine is
      `fn_5b10`/`fn_5b4c` (resident key `0x5b10`, file `0xaf10`; the tiler
      splits it at the jump target `0x5b4c`):

          mov dx,0x3781; mov es,dx
          mov [es:0x321],ax            ; selector = actor[0x4979]
          cmp word [es:0x321],0x8000   ; 0x5b41 / file 0xb341
          jna 0x5b8b                   ; <= 0x8000: index mode
          ...                          ; >  0x8000: imul ax,-1, group mode
        `<= 0x8000` iterates via `1a0a:0x2e5` (next entity, `270f`
        terminator); `> 0x8000` negates the id to a count and iterates via
        `1a0a:0x34d`. So `0x321` is the VM's `who`/target **selector** and
        `0x8000` is the "entity-index vs group/special selector" boundary.
        Callers: `fn_160c2` (`0x1677c`, pushes actor `[0x4979]`),
        `fn_2595c` (`0x259cc`). Verified against bytes
        `26813e21030080`. What remains open is only the *6-id BSS jump
        table* (`0x30A6`) and how it maps each id to `0x321`; the game-object
        `0x8000` (see the section above) is a separate, fully decoded layer.
- [ ] The `.13` (name) path for special ids / party records (inline name at
      type-2 +0x28; separate handler suspected).
- [ ] The builder that fills `0x4CB4`/`0x537A` from the GFF struct table.
- [ ] `0xda28` = entity-slot **allocator** (sets `ctx:0xC36/0xC37` from the
      global next-slot counter at `0x5378`) — not a value converter; the
      tcode<0x10 post-processing in the getter's tail still unidentified.
- [x] Engine adoption: type-2 (party) numeric fields — `fieldmap` module,
      party combat records, world binding, tests.
- [x] ~~Fight scripts still run in the native combat sim~~ — done
      2026-11-17, see the fight item above.

## Address maps

- runtime linear = file + `0x2E40`; linked linear = file − `0x5400`;
  runtime seg = linked seg + `0x824`; Ghidra linear = file + `0xAC00`.
