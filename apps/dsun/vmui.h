/* vmui.h — the GPL VM's overlays as a Clay screen.
 *
 * The engine keeps the panels (dialogue console, menu, prompt, picture,
 * request, transition/wait, combat card) as state containers, but the app no
 * longer rasterizes them: this builder turns the same ui state into the Clay
 * pass, at the recorded geometry. That keeps the game cursor on top and lets
 * the GPU draw the VM's text with the native vector face; renderer/null
 * replay the same list with ui_cmd_render.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef DSUN_VMUI_H
#define DSUN_VMUI_H

#include "engine/res.h"
#include "engine/ui.h"
#include "engine/uicmd.h"

/* Build every visible VM overlay into the current Clay frame. `pal` is the
 * displayed palette and `canvas_bg` the backdrop art that plates the canvas
 * margins around the game viewport (NULL keeps the flat card face). */
void vmui_build(ui *u, const engine_palette *pal,
                const ui_nine_slice *canvas_bg);

/* Only the side chrome, for overlay pages (the world and the page own the
 * rest of the canvas). */
void vmui_chrome_build(const ui *u, const engine_palette *pal,
                       const ui_nine_slice *canvas_bg);

/* Draw the pointer as the topmost canvas-space layer (window cells, not
 * viewport cells), so it also shows over the window-based HUD and the side
 * chrome. Call after the screen builders; either art may be NULL. */
void vmui_cursor_build(const ui *u, const res_bitmap *cursor,
                       const res_bitmap *cursor_bad, int x, int y);

#endif
