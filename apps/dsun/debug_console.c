/* debug_console.c — draw the engine_debug snapshot as a Clay panel.
 *
 * Colors are plain RGBA values; the Clay bridge maps them to the nearest
 * entries of the active game palette, so the console follows the region
 * palette like the rest of the UI. Lines are clipped, not wrapped: the
 * snapshot is a debug view and keeping one line per entry is more useful
 * than reflowing it.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "debug_console.h"

#include "clay.h"

#include "engine/uicmd.h"

#include <string.h>

static Clay_String clay_string(const char *s)
{
    Clay_String out;
    out.isStaticallyAllocated = false;
    out.length = s ? (int32_t)strlen(s) : 0;
    out.chars = s ? s : "";
    return out;
}

void debug_console_build(const engine_debug *dbg, int zoom)
{
    int z = zoom > 0 ? zoom : 1;
    static const Clay_Color panel_bg = {10, 12, 18, 255};
    static const Clay_Color panel_border = {80, 105, 125, 255};
    static const Clay_Color title_fg = {220, 230, 240, 255};
    static const Clay_Color line_fg = {200, 214, 228, 255};
    const char *title;
    int i;

    if (!dbg)
        return;
    title = dbg->title[0] ? dbg->title : "DEBUG";

    CLAY(CLAY_ID("debug_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                     .padding = CLAY_PADDING_ALL(2 * z),
                     .layoutDirection = CLAY_TOP_TO_BOTTOM},
          .backgroundColor = panel_bg})
    {
        CLAY(CLAY_ID("debug_panel"),
             {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                         .padding = CLAY_PADDING_ALL(3 * z),
                         .childGap = 0,
                         .layoutDirection = CLAY_TOP_TO_BOTTOM},
              .backgroundColor = panel_bg,
              .border = {.color = panel_border,
                         .width = (Clay_BorderWidth){z, z, z, z, 0}},
              .clip = {.horizontal = true, .vertical = true}})
        {
            CLAY_TEXT(clay_string(title),
                      CLAY_TEXT_CONFIG({.textColor = title_fg,
                                        .fontId = UI_CMD_FONT_TITLE,
                                        .fontSize = 8,
                                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
            for (i = 0; i < dbg->nlines; i++) {
                CLAY_TEXT(clay_string(dbg->lines[i]),
                          CLAY_TEXT_CONFIG({.textColor = line_fg,
                                            .fontId = UI_CMD_FONT_BODY,
                                            .fontSize = 9,
                                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
    }
}
