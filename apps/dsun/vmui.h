/* vmui.h — the GPL VM's overlays as a Clay screen.
 *
 * The engine keeps the panels (dialogue console, menu, prompt, picture,
 * request, transition/wait, combat card) as state containers, but the app no
 * longer rasterizes them: this builder turns the same ui state into the Clay
 * pass, at the recorded geometry. That keeps the game cursor on top and lets
 * the GPU draw the VM's text with the native vector face; renderer/null
 * replay the same list with ui_cmd_render.
 */
#ifndef DSUN_VMUI_H
#define DSUN_VMUI_H

#include "engine/res.h"
#include "engine/ui.h"
#include "engine/uicmd.h"

/* Build every visible VM overlay into the current Clay frame. `pal` is the
 * displayed palette, `canvas_bg` the backdrop art that plates the canvas
 * margins around the game viewport (NULL keeps the flat card face), and
 * `cursor`/`cursor_bad` the pointer art (either may be NULL). */
void vmui_build(ui *u, const engine_palette *pal,
                const ui_nine_slice *canvas_bg, const res_bitmap *cursor,
                const res_bitmap *cursor_bad, int mouse_x, int mouse_y);

#endif
