/* ui_shell.c — Clay arena ownership, display-list conversion and replay.
 *
 * Clay has one process-wide current context, so the shell keeps exactly one
 * arena and one frame pass. The command list is static: the widget layout is
 * frame-local, the list is not, and the GPU renderer will consume the same
 * buffer later.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "ui_shell.h"

#include "clay.h"

#include "engine/uicmd.h"
#include "engine/uicmd_clay.h"

#include <stdio.h>
#include <stdlib.h>

static void *shell_memory;
static ui_cmd_list shell_list;
static int shell_ready;
static int shell_w, shell_h;
static int shell_zoom = 1;
static int overflow_reported;

int dsun_shell_init(ui *u)
{
    uint32_t need;
    Clay_Arena arena;

    if (shell_ready)
        return 0;
    if (!u)
        return -1;

    need = Clay_MinMemorySize();
    shell_memory = malloc(need);
    if (!shell_memory)
        return -1;
    shell_zoom = u->ui_zoom > 0 ? u->ui_zoom : 1;
    shell_w = u->w * shell_zoom;
    shell_h = u->h * shell_zoom;
    arena = Clay_CreateArenaWithCapacityAndMemory(need, shell_memory);
    if (!Clay_Initialize(arena,
                         (Clay_Dimensions){(float)shell_w, (float)shell_h},
                         (Clay_ErrorHandler){ui_clay_error, NULL})) {
        free(shell_memory);
        shell_memory = NULL;
        return -1;
    }
    Clay_SetMeasureTextFunction(ui_clay_measure, u);
    shell_ready = 1;
    return 0;
}

int dsun_shell_fit_zoom(int want, int game_scale)
{
    int zoom;
    if (want < 1)
        want = 1;
    if (want > 4)
        want = 4;
    if (game_scale <= 0)
        return want;
    for (zoom = want; zoom > 1; zoom--)
        if (game_scale % zoom == 0)
            return zoom;
    return 1;
}

int dsun_shell_set_zoom(ui *u, int zoom)
{
    if (!u)
        return 1;
    if (zoom < 1)
        zoom = 1;
    if (zoom > 4)
        zoom = 4;
    u->ui_zoom = zoom;
    if (!shell_ready || zoom == shell_zoom)
        return zoom;
    shell_zoom = zoom;
    shell_w = u->w * zoom;
    shell_h = u->h * zoom;
    return zoom;
}

void dsun_shell_begin(void)
{
    if (!shell_ready)
        return;
    Clay_SetLayoutDimensions((Clay_Dimensions){(float)shell_w, (float)shell_h});
    Clay_BeginLayout();
}

const ui_cmd_list *dsun_shell_end(const engine_palette *pal)
{
    Clay_RenderCommandArray cmds;

    if (!shell_ready)
        return NULL;
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(&shell_list);
    ui_clay_commands(&shell_list, &cmds, pal, shell_w, shell_h, shell_zoom);
    if (shell_list.overflow && !overflow_reported) {
        overflow_reported = 1;
        fprintf(stderr,
                "dsun: shell display list overflow (%d commands, %zu text "
                "bytes)\n",
                shell_list.n, shell_list.text_len);
    }
    return &shell_list;
}
