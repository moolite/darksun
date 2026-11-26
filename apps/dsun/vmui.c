/* vmui.c — Clay rendering of the GPL VM's overlays.
 *
 * The ui panels stay the model (they are what the gpl_ui bridge fills); this
 * file only reads them and mirrors the engine's geometry:
 *   console   WIND 3007 band with the EBOX text face, portrait plaque and
 *             the recorded pager buttons;
 *   menu      response band at the bottom (recorded art) or the compact
 *             list above the console, selection as a palette swap;
 *   input     prompt / text + caret, or the two-row YES/NO band;
 *   picture   BUTN 2090 plaque with the 32x32 PORT face;
 *   request   plain panel with title and lines;
 *   combat    text-only card (portrait crop, lines, move pips);
 *   wait      progress bar; transition the same with = / -.
 * The game cursor is drawn last so it stays on top of every panel.
 */
#include "vmui.h"

#include "clay.h"

#include "engine/uicmd_clay.h"

#include <stdio.h>
#include <string.h>

#define VM_ART_MAX 16

static ui_nine_slice vm_art[VM_ART_MAX];
static int vm_art_n;
static int vm_id;
/* Layout is in UI units (ui->ui_zoom per game pixel); these helpers take
 * game-pixel geometry/art sizes and scale them into the canvas. */
static int vm_z = 1;
/* Clay text is copied only in ui_clay_commands(), after this builder
 * returns: these strings must outlive the layout pass. */
static char vm_label[32];
static char vm_bar[UI_CONSOLE_MAX_COLS + 1];

static const Clay_Color VM_CLEAR = {0, 0, 0, 0};

static Clay_String clay_str(const char *s)
{
    Clay_String out;
    out.isStaticallyAllocated = false;
    out.length = s ? (int32_t)strlen(s) : 0;
    out.chars = s ? s : "";
    return out;
}

/* The descriptors are consumed by ui_clay_commands after this builder
 * returns, so they live in a frame-local pool instead of the stack. */
static ui_nine_slice *add_art(const res_bitmap *bm, int sx, int sy, int sw,
                              int sh, int opaque)
{
    ui_nine_slice *a;
    if (!bm || !bm->px || vm_art_n >= VM_ART_MAX)
        return NULL;
    a = &vm_art[vm_art_n++];
    memset(a, 0, sizeof(*a));
    a->image = bm;
    a->sx = sx;
    a->sy = sy;
    a->sw = sw > 0 ? sw : bm->w;
    a->sh = sh > 0 ? sh : bm->h;
    a->opaque = (uint8_t)(opaque ? 1 : 0);
    return a;
}

/* The palette is passed around as file-scope state so the small helpers stay
 * short; the builder is single-threaded and frame-bound. */
static const engine_palette *vm_pal;

static Clay_Color col(uint8_t idx)
{
    return ui_clay_color(vm_pal, idx);
}

static void text(const char *s, int x, int y, uint8_t idx, int title, int z)
{
    if (!s || !*s)
        return;
    CLAY(CLAY_IDI("vm_t", vm_id++),
         {.layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
          .floating = {.offset = {(float)(x * vm_z), (float)(y * vm_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
        CLAY_TEXT(clay_str(s),
                  CLAY_TEXT_CONFIG(
                      {.textColor = col(idx),
                       .fontId = title ? UI_CMD_FONT_TITLE : UI_CMD_FONT_BODY,
                       .fontSize = title ? 8 : 9,
                       .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

static void rect(int x, int y, int w, int h, int fill, int border, int z)
{
    if (w <= 0 || h <= 0)
        return;
    CLAY(CLAY_IDI("vm_r", vm_id++),
         {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(w * vm_z)),
                                CLAY_SIZING_FIXED((float)(h * vm_z))}},
          .backgroundColor = fill >= 0 ? col((uint8_t)fill) : VM_CLEAR,
          .border = {.color = border >= 0 ? col((uint8_t)border) : VM_CLEAR,
                     .width = {.left = border >= 0 ? vm_z : 0,
                               .right = border >= 0 ? vm_z : 0,
                               .top = border >= 0 ? vm_z : 0,
                               .bottom = border >= 0 ? vm_z : 0}},
          .floating = {.offset = {(float)(x * vm_z), (float)(y * vm_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

/* Draw a bitmap at its source size (or a sub-rect) at the given origin. */
static void image(const res_bitmap *bm, int sx, int sy, int sw, int sh, int x,
                  int y, int opaque, int z)
{
    ui_nine_slice *a;
    if (!bm || !bm->px)
        return;
    a = add_art(bm, sx, sy, sw, sh, opaque);
    if (!a)
        return;
    CLAY(CLAY_IDI("vm_i", vm_id++),
         {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(a->sw * vm_z)),
                                CLAY_SIZING_FIXED((float)(a->sh * vm_z))}},
          .custom = {.customData = a},
          .floating = {.offset = {(float)(x * vm_z), (float)(y * vm_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

/* Scale the whole bitmap into a destination box (cursor art is 1:1). */
static void image_box(const res_bitmap *bm, int x, int y, int w, int h, int z)
{
    ui_nine_slice *a;
    if (!bm || !bm->px || w <= 0 || h <= 0)
        return;
    a = add_art(bm, 0, 0, bm->w, bm->h, 0);
    if (!a)
        return;
    CLAY(CLAY_IDI("vm_ib", vm_id++),
         {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(w * vm_z)),
                                CLAY_SIZING_FIXED((float)(h * vm_z))}},
          .custom = {.customData = a},
          .floating = {.offset = {(float)(x * vm_z), (float)(y * vm_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

static int has_response(const ui *u)
{
    return u->chrome && u->chrome->window;
}

/* The recorded WIND art is one 320x200 bitmap whose top 58 rows are the
 * window; blitting the whole bitmap (index 0 transparent) is exactly what
 * the engine did. */
static void window_art(const ui *u, const ui_panel *p, int z)
{
    const ui_chrome *c = u->chrome;
    if (!c || !c->window)
        return;
    image(c->window, 0, 0, c->window->w, c->window->h, p->x + c->window_x,
          p->y + c->window_y, 0, z);
}

static void pager(const res_bitmap *bm, int x, int y, int z)
{
    if (bm && bm->px)
        image(bm, 0, 0, bm->w, bm->h, x, y, 0, z);
}

static void console_panel(const ui *u, ui_panel *p)
{
    const ui_chrome *c = u->chrome;
    int tx = 3, ty = 2, i, y, start, rows;

    if (!p || p->hidden)
        return;
    if (p->nlines == 0 && !(u->picture && u->picture->open))
        return;
    if (c && (c->window || c->box)) {
        if (c->window)
            window_art(u, p, 10);
        else
            rect(p->x, p->y, p->w, p->h, -1, u->border, 10);
        if (c->box)
            image(c->box, 0, 0, c->box->w, c->box->h, p->x + c->box_x,
                  p->y + c->box_y, 1, 11);
        tx = c->text_x;
        ty = c->text_y;
    } else {
        rect(p->x, p->y, p->w, p->h, u->bg, u->border, 10);
    }
    if (p->nlines == 0)
        return;
    if (p->title[0])
        text(p->title, p->x + tx, p->y + ty, u->title_fg, 1, 12);
    rows = ui_console_visible_rows(p);
    start = p->page;
    if (start > p->nlines - rows)
        start = p->nlines - rows;
    if (start < 0)
        start = 0;
    y = p->y + ty + (p->title[0] ? p->tlh : 0);
    for (i = start; i < p->nlines && y + p->lh <= p->y + p->h - 1; i++) {
        text(ui_console_line(p, i), p->x + tx, y, u->fg, 0, 12);
        y += p->lh;
    }
    if (start + rows < p->nlines || p->page > 0) {
        if (c && c->page_down) {
            if (p->page > 0 && c->page_up)
                pager(c->page_up, p->x + c->page_up_x, p->y + c->page_up_y, 13);
            if (start + rows < p->nlines)
                pager(c->page_down, p->x + c->page_down_x,
                      p->y + c->page_down_y, 13);
        } else if (start + rows < p->nlines) {
            text("MORE", p->x + p->w - 20, p->y + ty, u->fg, 0, 12);
        }
    }
}

static void menu_panel(const ui *u, ui_panel *p)
{
    ui_menu *m = u->menu;
    int response = has_response(u);
    int rows, i, y, tx, row_h;

    if (!m)
        return;
    if (response) {
        window_art(u, p, 20);
        if (p->title[0])
            text(p->title, p->x + 3, p->y + 2, u->title_fg, 1, 21);
        if (m->count <= 0)
            return;
        y = p->y + 13;
        tx = p->x + 2;
        for (i = m->top; i < m->count && i < m->top + 5; i++) {
            text(m->items[i], tx, y, u->fg, 0, 21);
            y += 8;
        }
        if (m->top > 0 && u->chrome->response_up)
            pager(u->chrome->response_up, p->x + 304, p->y + 4, 21);
        if (m->top + 5 < m->count && u->chrome->response_down)
            pager(u->chrome->response_down, p->x + 304, p->y + 18, 21);
        return;
    }
    rect(p->x, p->y, p->w, p->h, u->bg, u->border, 20);
    if (p->title[0])
        text(p->title, p->x + 3, p->y + 2, u->title_fg, 1, 21);
    if (m->count <= 0)
        return;
    rows = m->rows > 0 ? m->rows : 1;
    row_h = p->lh > 0 ? p->lh : UI_TEXT_HEIGHT;
    y = p->y + 10;
    tx = p->x + 4;
    for (i = m->top; i < m->count && i < m->top + rows; i++) {
        if (i == m->sel) {
            rect(p->x + 2, y - 1, p->w - 4, row_h - 1, u->border, -1, 21);
            text(m->items[i], tx, y, u->bg, 0, 22);
        } else {
            text(m->items[i], tx, y, u->fg, 0, 22);
        }
        y += row_h;
    }
}

static void input_panel(const ui *u, ui_panel *p)
{
    ui_input *in = u->input;
    int response;

    if (!in)
        return;
    response = in->kind == UI_INPUT_YESNO && has_response(u);
    if (response)
        window_art(u, p, 20);
    else
        rect(p->x, p->y, p->w, p->h, u->bg, u->border, 20);
    if (p->title[0])
        text(p->title, p->x + 3, p->y + 2, u->title_fg, 1, 21);
    if (response) {
        int row;
        for (row = 0; row < 2; row++)
            text(row == 0 ? "Yes" : "No", p->x + 2, p->y + 13 + row * 8, u->fg,
                 0, 21);
        return;
    }
    text(in->prompt, p->x + 3, p->y + 8, u->fg, 0, 21);
    if (in->kind == UI_INPUT_YESNO) {
        text(in->answer ? "  NO  [YES]" : "[NO]  YES  ", p->x + 3,
             p->y + 8 + p->lh, u->fg, 0, 21);
    } else {
        int caret = p->x + 4 + ui_text_measure(u, in->text);
        text(in->text, p->x + 3, p->y + 8 + p->lh, u->fg, 0, 21);
        text("_", caret, p->y + 8 + p->lh, u->border, 0, 21);
    }
}

static void picture_panel(const ui *u, ui_panel *p)
{
    const ui_chrome *c = u->chrome;
    ui_picture *pic = u->picture;

    if (!pic || pic->id < 0)
        return;
    if (c && c->portrait) {
        image(c->portrait, 0, 0, c->portrait->w, c->portrait->h, p->x, p->y, 0,
              21);
        if (pic->art) {
            image(pic->art, 0, 0, pic->art->w, pic->art->h, p->x + c->face_x,
                  p->y + c->face_y, 1, 22);
            return;
        }
        snprintf(vm_label, sizeof(vm_label), "%d", pic->id);
        text(vm_label, p->x + c->face_x, p->y + p->h / 2 - 3, u->fg, 0, 22);
        return;
    }
    rect(p->x + 2, p->y + 2, p->w - 4, p->h - 4, -1, u->border, 21);
    snprintf(vm_label, sizeof(vm_label), "%d", pic->id);
    text(vm_label, p->x + 4, p->y + p->h / 2 - 3, u->fg, 0, 22);
}

static void request_panel(const ui *u, ui_panel *p)
{
    ui_request *r = u->request;
    int i, y;

    if (!r)
        return;
    rect(p->x, p->y, p->w, p->h, u->bg, u->border, 20);
    if (p->title[0])
        text(p->title, p->x + 3, p->y + 2, u->title_fg, 1, 21);
    y = p->y + 10;
    for (i = 0; i < r->nlines && y + p->lh <= p->y + p->h; i++) {
        text(r->lines[i], p->x + 3, y, u->fg, 0, 21);
        y += p->lh;
    }
}

static void bar_text(char *out, int n, int filled, char on, char off)
{
    int i;
    if (n < 0)
        n = 0;
    for (i = 0; i < n; i++)
        out[i] = i < filled ? on : off;
    out[n] = '\0';
}

static void wait_panel(const ui *u, ui_panel *p)
{
    ui_wait *w = u->wait;
    int n, filled;

    if (!w)
        return;
    rect(p->x, p->y, p->w, p->h, u->bg, u->border, 20);
    if (p->title[0])
        text(p->title, p->x + 3, p->y + 2, u->title_fg, 1, 21);
    text(w->prompt[0] ? w->prompt : "WAIT", p->x + 3, p->y + 2, u->fg, 0, 22);
    n = p->w - 8;
    if (n > UI_CONSOLE_MAX_COLS)
        n = UI_CONSOLE_MAX_COLS;
    filled = w->total > 0 ? (w->total - w->frames) * n / w->total : n;
    bar_text(vm_bar, n, filled, '#', '-');
    text(vm_bar, p->x + 3, p->y + 2 + p->lh, u->border, 0, 22);
}

static void transition_panel(const ui *u, ui_panel *p)
{
    ui_transition *t = u->transition;
    int n, filled;

    if (!t)
        return;
    rect(p->x, p->y, p->w, p->h, u->bg, u->border, 20);
    if (p->title[0])
        text(p->title, p->x + 3, p->y + 2, u->title_fg, 1, 21);
    text(t->label[0] ? t->label : "TRANSITION", p->x + 3, p->y + 2, u->fg, 0,
         22);
    n = p->w - 8;
    if (n > UI_CONSOLE_MAX_COLS)
        n = UI_CONSOLE_MAX_COLS;
    filled = t->total > 0 ? (t->total - t->frames) * n / t->total : n;
    bar_text(vm_bar, n, filled, '=', '-');
    text(vm_bar, p->x + 3, p->y + 2 + p->lh, u->border, 0, 22);
}

static void combat_panel(const ui *u, ui_panel *p)
{
    ui_combat *c = u->combat;
    int tx, i;

    if (!c)
        return;
    if (p->title[0])
        text(p->title, p->x + 3, p->y + 2, u->title_fg, 1, 20);
    tx = p->x + 3;
    if (c->figure && c->figure->px) {
        int cw = 32, ch = 32;
        int sx = c->figure->w > cw ? (c->figure->w - cw) / 2 : 0;
        int sh = c->figure->h < ch ? c->figure->h : ch;
        rect(p->x + 2, p->y + 6, 34, 34, 0, u->border, 20);
        image(c->figure, sx, 0, cw, sh, p->x + 3, p->y + 7, 0, 21);
        tx = p->x + 40;
    }
    text(c->line1, tx, p->y + 8, u->fg, 0, 21);
    text(c->line2, tx, p->y + 8 + p->lh, u->fg, 0, 21);
    text(c->line3, tx, p->y + 8 + 2 * p->lh, u->fg, 0, 21);
    text(c->message, tx, p->y + 8 + 3 * p->lh, u->fg, 0, 21);
    if (c->move_max > 0) {
        for (i = 0; i < c->move_max; i++)
            rect(p->x + p->w - 8 - (i + 1) * 5, p->y + p->h - 8, 4, 4,
                 i < c->move_left ? u->title_fg : u->border, -1, 21);
    }
}

static void top_panel(const ui *u, ui_panel *p)
{
    if (!p)
        return;
    switch (p->kind) {
    case UI_PANEL_MENU:
        menu_panel(u, p);
        break;
    case UI_PANEL_INPUT:
        input_panel(u, p);
        break;
    case UI_PANEL_PICTURE:
        picture_panel(u, p);
        break;
    case UI_PANEL_REQUEST:
        request_panel(u, p);
        break;
    case UI_PANEL_STATUS:
        if (u->combat)
            combat_panel(u, p);
        else if (u->wait)
            wait_panel(u, p);
        else if (u->transition)
            transition_panel(u, p);
        else {
            rect(p->x, p->y, p->w, p->h, u->bg, u->border, 20);
            if (p->title[0])
                text(p->title, p->x + 3, p->y + 2, u->title_fg, 1, 21);
        }
        break;
    case UI_PANEL_SIGNAL:
        /* the debug console owns diagnostics */
        break;
    default:
        break;
    }
}

void vmui_build(ui *u, const engine_palette *pal, const res_bitmap *cursor,
                const res_bitmap *cursor_bad, int mouse_x, int mouse_y)
{
    ui_panel *top;
    int i;

    if (!u || !pal)
        return;
    vm_pal = pal;
    vm_z = u->ui_zoom > 0 ? u->ui_zoom : 1;
    vm_art_n = 0;
    vm_id = 0;

    CLAY(CLAY_ID("vm_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
          .backgroundColor = VM_CLEAR})
    {
        for (i = 0; i < u->depth; i++)
            if (u->panels[i].kind == UI_PANEL_CONSOLE)
                console_panel(u, &u->panels[i]);
        top = ui_top(u);
        if (top && top->kind != UI_PANEL_CONSOLE &&
            top->kind != UI_PANEL_SIGNAL)
            top_panel(u, top);
        if (cursor)
            image_box(cursor, mouse_x, mouse_y, cursor->w, cursor->h, 100);
        if (cursor_bad)
            image_box(cursor_bad, mouse_x, mouse_y, cursor_bad->w,
                      cursor_bad->h, 101);
    }
}
