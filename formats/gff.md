---
title: GFF Container
---

# GFF Container

Every major data file in both games is a `GFF` file (`GFFI` magic): maps,
objects, saves, resources, cinematics.

## Header (confirmed by hex inspection)

| Offset | Size | SL `RESOURCE.GFF` value | Interpretation (tentative) |
|-------:|-----:|-------------------------|----------------------------|
| 0x00 | 4 | `GFFI` | magic |
| 0x04 | 4 | `0000 0300` | version 3.0 |
| 0x08 | 4 | `1c000000` | header size (28 bytes) |
| 0x0C | 4 | `1030 3400` | offset to ... (0x3410) |
| 0x10 | 4 | `1008 0000` | size (0x0810) |
| ... | | | more offsets: looks like the classic struct-array + field-array + label/offset layout |

File sizes: `RESOURCE.GFF` 3,422,240 B, `GPLDATA.GFF` 1,383,098 B, `CINE.GFF` 3,088,376 B, region files ~50–120 KB each.

## TODO

- [ ] Full header field map (dump across several files, diff).
- [ ] Struct/field/label table format.
- [ ] Compression? (`1f33 1e00` region right after header suggests an offset table.)
- [ ] Diff SL vs WoTR (`GFF` version — WoTR also `GFFI 3.0`? check).
