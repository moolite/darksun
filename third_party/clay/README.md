# Clay (vendored)

- Upstream: <https://github.com/nicbarker/clay>
- Version: 0.14 (`// VERSION: 0.14` in `clay.h`)
- File: `clay.h` (single header, 303701 bytes)
- License: zlib/libpng (see `LICENSE.md`) — not MIT, despite what older notes
  in this repository said.
- Fetched: 2026-11-23 from `main`
- sha256 (`clay.h`): 54aef6d5f96b14e296bebb6db4a755543e98fd7e6c188411afb2f22a4b4f7728

The implementation lives in exactly one translation unit:
`engine/src/ui/uicmd_clay.c` defines `CLAY_IMPLEMENTATION` before including
the header. Other translation units include it normally through
`engine/uicmd_clay.h`.

Clay needs no libm. Its default arena requirement is ~5.8 MB
(`Clay_MinMemorySize()`); callers allocate at least that.

The engine integrates it as the layout engine for the widget layer, not for
the game world: `engine/uicmd.h` is the palette-indexed display list, and
`ui_cmd_render` replays it through the existing indexed framebuffer UI. See
`wiki/overview/ui-widgets.md`.
