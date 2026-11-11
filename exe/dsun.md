---
title: DSUN.EXE
---

# DSUN.EXE

DOS MZ executable, 611,408 B (SL). WoTR ships an unpatched exe plus `PATCH.EXE`.

## TODO

- [ ] MZ header, overlay table, segment layout.
- [ ] Compiler identification (Borland Turbo C / Watcom?).
- [ ] Entry point and main loop.

## Observations (SL)

- Only ~1.2k printable strings — the exe is **packed/compressed** and uses an
  **overlay manager** ("Runtime overlay error", "Stack overflow!" visible).
- IFF chunk names visible in the binary: `BMHD`, `CMAP`, `BODY` → graphics are
  **IFF ILBM**, not the later .PCX/BMP style.
- 611,408 B, MZ header suggests Borland-style overlay exe. Unpack (or debug in
  DOSBox) before any static analysis of engine internals.
