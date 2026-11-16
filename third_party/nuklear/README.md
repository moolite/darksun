# Nuklear

Single-header immediate-mode GUI library, **v4.13.4**, vendored from
<https://github.com/Immediate-Mode-UI/Nuklear> on 2026-11-15. Public domain /
MIT (see the license block inside `nuklear.h`).

Used only by `platform/sdl3/nuklear_debug.c` for the debug console. The game
UI remains the engine's own paletted framebuffer UI; Nuklear is not on the
game's rendering path.
