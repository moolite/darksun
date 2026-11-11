---
title: Save Games
---

# Save Games

`CHARSAVE.GFF`, `BACKSAVE.GFF`, `DARKSAVE.GFF`, `DARKRUN.GFF`. All GFF v3.0.

## CHARSAVE.GFF (SL, 2,915 B) — decoded

Header: 0x14=8, 0x18=7 (field count). Struct table at `0x9db`, size `0x188`.

Field-def schema differs from RGN's simple `{label,type,count,off,size}`: each
labeled group is `{label:4s, type:u32, count:u32, refs…}` where `type=5` groups
carry 5 references `{u32 file_off, u32 struct_type, u32 slot_id}` — the first
four with slot ids 0x10–0x13, the fifth without an id (empirical format).

Payload layout (payload starts 0x1C, table at 0x9DB):

| range | content |
|---|---|
| 0x1C–0x25 | `TEXT` — party name, 9 B (`"Deestan\r\n"` = GOG default), no length prefix |
| 0x25–0x30 | `PREF` — 11 B preferences (`01 00 64 3f 64 00 00 00 00 00 01`) |
| 0x30–0x9DB | **5 party slots × 0x1EF (495) bytes**, slot k at 0x30 + k·0x1EF |

Each 495-byte slot (sub-offsets relative to slot base):

| sub-field | size | struct type | notes |
|---|---:|---|---|
| `CACT` | 2 | 0x02 | per-slot action/state byte pair |
| `CHAR` | 0x13A (314) | 0x13A | main character record (stats/inventory — TBD) |
| `SPST` | 0x8A (138) | 0x8A | spell/state? — TBD |
| `PSST` | 0x22 (34) | 0x22 | — TBD |
| `PSIN` | 7 | 0x07 | party-info (position/status?) — TBD |

5 slots: DarkSun party = up to 4 PCs + NPC slots. Slot ids in refs are
0x10–0x13 (+1 implicit).

## BACKSAVE.GFF (69 B) — decoded

Minimal file: payload = 9-byte party name, one struct def `{type 8, size 0x1e,
1 field}` with field `TEXT` + table tail `{data_off=0x1c, data_len=9, pad}`.

## DARKSAVE.GFF / DARKRUN.GFF (991 B each, identical here)

Payload begins with 0x3b bytes of `-` characters — placeholder map/name state.

## TODO

- [ ] CHAR sub-record: locate name/stats/xp/inventory inside 314 B.
- [ ] Confirm 5-slot semantics (4 PCs + 1?).
- [ ] WoTR CHARSAVE: 11,735 B, 117 field defs — much richer schema.
