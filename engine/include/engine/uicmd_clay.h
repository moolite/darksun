/* engine/uicmd_clay.h — Clay layout -> palette display list.
 *
 * Clay is the layout engine for the widget layer (items/inventory first).
 * This bridge is the only place the engine includes Clay's types; the app
 * builds the layout with Clay's macros and hands the resulting render
 * command array to ui_clay_commands(). The output is engine/ui_cmd.h, which
 * the software replay (ui_cmd_render) draws into the indexed frame and the
 * SDL_GPU path will upload later.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_UICMD_CLAY_H
#define ENGINE_UICMD_CLAY_H

#include "clay.h"
#include "engine/uicmd.h"

/* Clay color from a palette index. The nearest-index conversion in
 * ui_clay_palette_index maps it back to the same RGB, so themes can be
 * expressed as palette indices. */
Clay_Color ui_clay_color(const engine_palette *pal, uint8_t idx);

/* Nearest palette index for a Clay color; -1 for alpha <= 0 (no draw). */
int ui_clay_palette_index(const engine_palette *pal, Clay_Color c);

/* Clay measure callback. `userData` is a `ui *`; its body/title fonts give
 * the metrics in game pixels, multiplied by ui->ui_zoom for the layout. Attach
 * with Clay_SetMeasureTextFunction(ui_clay_measure, &ui_ctx). */
Clay_Dimensions ui_clay_measure(Clay_StringSlice text,
                                Clay_TextElementConfig *config, void *userData);

/* Convert one frame's render commands. Bounding boxes are snapped to whole
 * pixels by rounding both edges, so adjacent boxes tile without gaps.
 * SCISSOR_START/END become per-command clip rects; corner radii and image
 * tints are ignored for now. An image command's imageData is treated as a
 * `const res_bitmap *` (palette index 0 transparent). */
void ui_clay_commands(ui_cmd_list *l, const Clay_RenderCommandArray *cmds,
                      const engine_palette *pal, int canvas_w, int canvas_h,
                      int zoom);

/* Default Clay error handler: prints "uiclay: ..." to stderr. */
void ui_clay_error(Clay_ErrorData err);

#endif
