/* engine/uicmd.h — palette-indexed display list for the widget layer.
 *
 * Clay (or any other layout source) is converted into a flat list of draw
 * commands in framebuffer pixels. The list owns its text (Clay strings are
 * not NUL-terminated and are frame-local), so it can outlive the layout
 * pass and, later, be uploaded to SDL_GPU as-is. The software replay draws
 * through the existing ui primitives, which keeps the null backend and the
 * PPM/golden tests on the same pixels as the game.
 *
 * Coordinates are snapped to whole pixels by the producer: this engine has
 * no sub-pixel UI grid.
 */
#ifndef ENGINE_UICMD_H
#define ENGINE_UICMD_H

#include <stddef.h>
#include <stdint.h>

#include "engine/res.h"
#include "engine/ui.h"

enum {
    UI_CMD_RECT = 1,
    UI_CMD_BORDER,
    UI_CMD_TEXT,
    UI_CMD_IMAGE
};

enum {
    UI_CMD_FONT_BODY = 0, /* ui->font (the game's 6x9 Bitty) */
    UI_CMD_FONT_TITLE     /* ui->title_font (the baked heading face) */
};

typedef struct ui_cmd {
    int kind;
    int x, y, w, h;              /* target box, whole pixels */
    int clip_x, clip_y, clip_w, clip_h; /* scissor at emission time */
    uint8_t color;               /* palette index */
    uint8_t edge_l, edge_t, edge_r, edge_b; /* UI_CMD_BORDER widths */
    const res_bitmap *image;     /* UI_CMD_IMAGE: indexed art, 0 = none */
    int text;                    /* pool offset into ui_cmd_list.text, -1 */
    int font;                    /* UI_CMD_FONT_* */
} ui_cmd;

#define UI_CMD_MAX 512
#define UI_CMD_TEXT_MAX 16384

typedef struct ui_cmd_list {
    ui_cmd cmd[UI_CMD_MAX];
    int n;
    int overflow;             /* a command did not fit */
    char text[UI_CMD_TEXT_MAX];
    size_t text_len;
} ui_cmd_list;

void ui_cmd_reset(ui_cmd_list *l);

/* Append a command, or NULL when the list is full (overflow is set).
 * The command starts fully clipped off; callers set the box and clip. */
ui_cmd *ui_cmd_push(ui_cmd_list *l, int kind);

/* Copy `len` bytes of text into the pool and NUL-terminate it. Returns the
 * pool offset, or -1 when the pool is full. */
int ui_cmd_set_text(ui_cmd_list *l, const char *s, int len);

/* The command's string, or "" when it has none. */
const char *ui_cmd_text_of(const ui_cmd_list *l, const ui_cmd *c);

/* Replay the list into the indexed framebuffer through the ui primitives.
 * Text uses the attached body/title fonts and the ui text style (scale,
 * outline, shade). Clipping is exact for rects, borders, text and images. */
void ui_cmd_render(const ui_cmd_list *l, ui *u);

#endif
