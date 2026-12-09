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
 * The game cursor is a separate canvas-space layer added after the screen
 * builders, so it stays on top of the panels, the side chrome and the HUD.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "vmui.h"

#include "clay.h"

#include "engine/uicmd_clay.h"

#include <stdio.h>
#include <string.h>

#define VM_ART_MAX 24

static ui_nine_slice vm_art[VM_ART_MAX];
static int vm_art_n;
static int vm_id;
/* Layout is in UI units (ui->ui_zoom per game pixel); these helpers take
 * game-pixel geometry/art sizes and scale them into the canvas. */
static int vm_z = 1;
/* Canvas origin of the game viewport (widescreen shell), in game pixels. */
static int vm_ox, vm_oy;
/* Clay text is copied only in ui_clay_commands(), after this builder
 * returns: these strings must outlive the layout pass. */
static char vm_label[32];

static const Clay_Color VM_CLEAR = {0, 0, 0, 0};

/* Card skin colours (the inventory's palette indices): dark plate, grey-blue
 * frame, light ink and the amber accent. The recorded EBOX face is the
 * card texture; the stone band art is no longer blitted as the composition. */
#define VM_BG 17
#define VM_BORDER 25
#define VM_TEXT 26
#define VM_ACCENT 45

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
          .floating = {.offset = {(float)((vm_ox + x) * vm_z),
                                  (float)((vm_oy + y) * vm_z)},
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

static void rect_at(int x, int y, int w, int h, int fill, int border, int z)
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

/* A game-frame rect, anchored to the centered viewport. */
static void rect(int x, int y, int w, int h, int fill, int border, int z)
{
    rect_at(vm_ox + x, vm_oy + y, w, h, fill, border, z);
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
          .floating = {.offset = {(float)((vm_ox + x) * vm_z),
                                  (float)((vm_oy + y) * vm_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

/* Canvas-absolute art box (no viewport offset): the margin chrome. */
static void canvas_image(const ui_nine_slice *ns, int x, int y, int w, int h,
                         int z)
{
    if (!ns || !ns->image || !ns->image->px || w <= 0 || h <= 0)
        return;
    CLAY(CLAY_IDI("vm_cimg", vm_id++),
         {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(w * vm_z)),
                                CLAY_SIZING_FIXED((float)(h * vm_z))}},
          .custom = {.customData = (void *)ns},
          .floating = {.offset = {(float)(x * vm_z), (float)(y * vm_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

/* The margin chrome: rebuild the canvas-sized backdrop from four stretched
 * source slices, skipping the viewport, so the stone frame runs continuously
 * around the game window. Returns 0 when all four slices were emitted. */
static int canvas_backdrop(const ui_nine_slice *ns, int cw, int ch, int cx,
                           int cy, int vw, int vh, int z)
{
    int sx, sy, sw, sh, x0, x1, y0, y1;
    int have_l, have_r, have_t, have_b;
    ui_nine_slice *a;
    if (!ns || !ns->image || !ns->image->px || vm_art_n + 4 > VM_ART_MAX)
        return -1;
    sx = ns->sx;
    sy = ns->sy;
    sw = ns->sw > 0 ? ns->sw : ns->image->w;
    sh = ns->sh > 0 ? ns->sh : ns->image->h;
    if (sw <= 0 || sh <= 0 || cw <= 0 || ch <= 0 || vw <= 0 || vh <= 0)
        return -1;
    x0 = sx + cx * sw / cw;
    x1 = sx + (cx + vw) * sw / cw;
    y0 = sy + cy * sh / ch;
    y1 = sy + (cy + vh) * sh / ch;
    if (x1 < x0 || y1 < y0)
        return -1;
    /* Only the margins that exist are drawn: a full-height world has no
     * top/bottom chrome (the DOS 4:3 display is cropped by the canvas). */
    have_l = cx > 0 && x0 > sx;
    have_r = cx + vw < cw && x1 < sx + sw;
    have_t = cy > 0 && y0 > sy;
    have_b = cy + vh < ch && y1 < sy + sh;
    if (!have_l && !have_r && !have_t && !have_b)
        return -1;
    if (have_l) {
        a = add_art(ns->image, sx, sy, x0 - sx, sh, ns->opaque);
        if (a)
            canvas_image(a, 0, 0, cx, ch, z);
    }
    if (have_r) {
        a = add_art(ns->image, x1, sy, sx + sw - x1, sh, ns->opaque);
        if (a)
            canvas_image(a, cx + vw, 0, cw - cx - vw, ch, z);
    }
    if (have_t) {
        a = add_art(ns->image, x0, sy, x1 - x0, y0 - sy, ns->opaque);
        if (a)
            canvas_image(a, cx, 0, vw, cy, z);
    }
    if (have_b) {
        a = add_art(ns->image, x0, y1, x1 - x0, sy + sh - y1, ns->opaque);
        if (a)
            canvas_image(a, cx, cy + vh, vw, ch - cy - vh, z);
    }
    return 0;
}

static int has_response(const ui *u)
{
    return u->chrome && u->chrome->window;
}

/* Modern panel: a flat dark plate with a thin frame and an accent top edge.
 * The recorded plaque, portraits and pager chevrons remain the art. */
static void card(const ui *u, int x, int y, int w, int h, int z)
{
    (void)u;
    rect(x, y, w, h, VM_BG, VM_BORDER, z);
    rect(x + 1, y + 1, w - 2, 2, VM_ACCENT, -1, z + 1);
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
    card(u, p->x, p->y, p->w, p->h, 10);
    if (c && u->picture && u->picture->open) {
        /* the speaker's card: plaque + face inside the band (a menu on top
         * of the picture panel must not hide the portrait) */
        image(c->portrait, 0, 0, c->portrait->w, c->portrait->h, c->portrait_x,
              c->portrait_y, 0, 11);
        if (u->picture->art)
            image(u->picture->art, 0, 0, u->picture->art->w, u->picture->art->h,
                  c->portrait_x + c->face_x, c->portrait_y + c->face_y, 1, 12);
        tx = c->text_x;
        ty = c->text_y;
    } else if (c) {
        tx = 10;
        ty = 6;
    }
    if (p->nlines == 0)
        return;
    if (p->title[0])
        text(p->title, p->x + tx, p->y + ty, VM_ACCENT, 1, 12);
    rows = ui_console_visible_rows(p);
    start = p->page;
    if (start > p->nlines - rows)
        start = p->nlines - rows;
    if (start < 0)
        start = 0;
    y = p->y + ty + (p->title[0] ? p->tlh : 0);
    for (i = start; i < p->nlines && y + p->lh <= p->y + p->h - 1; i++) {
        text(ui_console_line(p, i), p->x + tx, y, VM_TEXT, 0, 12);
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
            text("MORE", p->x + p->w - 24, p->y + p->h - 13, VM_ACCENT, 0, 12);
        }
    }
}

static void menu_panel(const ui *u, ui_panel *p)
{
    ui_menu *m = u->menu;
    int response = has_response(u);
    int rows, i, y, tx, row_h, sel;

    if (!m)
        return;
    card(u, p->x, p->y, p->w, p->h, 20);
    if (p->title[0])
        text(p->title, p->x + 10, p->y + (response ? 3 : 1), VM_ACCENT, 1, 21);
    if (response) {
        rect(p->x + 10, p->y + 12, p->w - 20, 1, VM_BORDER, -1, 21);
        if (m->count <= 0)
            return;
        y = p->y + 13;
        tx = p->x + 12;
        for (i = m->top; i < m->count && i < m->top + 5; i++) {
            sel = i == m->sel;
            if (sel)
                rect(p->x + 8, y + 1, 2, 6, VM_ACCENT, -1, 21);
            text(m->items[i], tx, y, sel ? VM_ACCENT : VM_TEXT, 0, 22);
            y += 8;
        }
        if (m->top > 0 && u->chrome->response_up)
            pager(u->chrome->response_up, p->x + 304, p->y + 4, 21);
        if (m->top + 5 < m->count && u->chrome->response_down)
            pager(u->chrome->response_down, p->x + 304, p->y + 18, 21);
        return;
    }
    if (m->count <= 0)
        return;
    rows = m->rows > 0 ? m->rows : 1;
    row_h = p->lh > 0 ? p->lh : UI_TEXT_HEIGHT;
    y = p->y + 10;
    tx = p->x + 12;
    for (i = m->top; i < m->count && i < m->top + rows; i++) {
        sel = i == m->sel;
        if (sel)
            rect(p->x + 8, y + 1, 2, row_h - 2, VM_ACCENT, -1, 21);
        text(m->items[i], tx, y, sel ? VM_ACCENT : VM_TEXT, 0, 22);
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
    card(u, p->x, p->y, p->w, p->h, 20);
    if (p->title[0])
        text(p->title, p->x + 10, p->y + (response ? 3 : 2), VM_ACCENT, 1, 21);
    if (response) {
        int row;
        for (row = 0; row < 2; row++) {
            int y = p->y + 13 + row * 8;
            int sel = (row == 0) == (in->answer != 0);
            if (sel)
                rect(p->x + 8, y + 1, 2, 6, VM_ACCENT, -1, 21);
            text(row == 0 ? "Yes" : "No", p->x + 12, y,
                 sel ? VM_ACCENT : VM_TEXT, 0, 22);
        }
        return;
    }
    text(in->prompt, p->x + 10, p->y + 8, VM_TEXT, 0, 21);
    if (in->kind == UI_INPUT_YESNO) {
        int y = p->y + 8 + p->lh;
        text("NO", p->x + 12, y, in->answer ? VM_TEXT : VM_ACCENT, 0, 21);
        text("YES", p->x + p->w / 2 + 8, y, in->answer ? VM_ACCENT : VM_TEXT, 0,
             21);
    } else {
        int caret = p->x + 12 + ui_text_measure(u, in->text);
        text(in->text, p->x + 10, p->y + 8 + p->lh, VM_TEXT, 0, 21);
        text("_", caret, p->y + 8 + p->lh, VM_ACCENT, 0, 21);
    }
}

static void picture_panel(const ui *u, ui_panel *p)
{
    const ui_chrome *c = u->chrome;
    ui_picture *pic = u->picture;

    if (!pic || pic->id < 0)
        return;
    if (c && c->portrait) {
        /* the console band draws the plaque/face (so a menu on top cannot
         * hide the speaker); only the no-chrome placeholder remains here */
        return;
    }
    rect(p->x + 2, p->y + 2, p->w - 4, p->h - 4, -1, VM_BORDER, 21);
    snprintf(vm_label, sizeof(vm_label), "%d", pic->id);
    text(vm_label, p->x + 4, p->y + p->h / 2 - 3, u->fg, 0, 22);
}

static void request_panel(const ui *u, ui_panel *p)
{
    ui_request *r = u->request;
    int i, y;

    if (!r)
        return;
    card(u, p->x, p->y, p->w, p->h, 20);
    if (p->title[0])
        text(p->title, p->x + 10, p->y + 3, VM_ACCENT, 1, 21);
    rect(p->x + 10, p->y + 12, p->w - 20, 1, VM_BORDER, -1, 21);
    y = p->y + 16;
    for (i = 0; i < r->nlines && y + p->lh <= p->y + p->h; i++) {
        text(r->lines[i], p->x + 10, y, VM_TEXT, 0, 22);
        y += p->lh;
    }
}

static void progress_bar(const ui *u, ui_panel *p, int filled, int total)
{
    int bw = p->w - 20;
    int done = bw;
    (void)u;
    if (total > 0)
        done = (total - filled) * bw / total;
    if (done < 0)
        done = 0;
    if (done > bw)
        done = bw;
    rect(p->x + 10, p->y + 16, bw, 3, VM_BORDER, -1, 21);
    if (done > 0)
        rect(p->x + 10, p->y + 16, done, 3, VM_ACCENT, -1, 22);
}

static void wait_panel(const ui *u, ui_panel *p)
{
    ui_wait *w = u->wait;

    if (!w)
        return;
    card(u, p->x, p->y, p->w, p->h, 20);
    text(w->prompt[0] ? w->prompt : (p->title[0] ? p->title : "WAIT"),
         p->x + 10, p->y + 4, VM_ACCENT, 0, 22);
    progress_bar(u, p, w->frames, w->total);
}

static void transition_panel(const ui *u, ui_panel *p)
{
    ui_transition *t = u->transition;

    if (!t)
        return;
    card(u, p->x, p->y, p->w, p->h, 20);
    text(t->label[0] ? t->label : (p->title[0] ? p->title : "TRANSITION"),
         p->x + 10, p->y + 4, VM_ACCENT, 0, 22);
    progress_bar(u, p, t->frames, t->total);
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

/* The side chrome elements: plate the margins around the visible world rect
 * and draw a hairline just outside its edge. The world may be taller than
 * the canvas (4:3 crop), in which case only the side margins exist. Called
 * inside a full-canvas root by the world screen and by the overlay pages. */
static void chrome_elements(const ui *u, const ui_nine_slice *canvas_bg)
{
    int cx, cy, vw, vh;
    if (!(u->view_x > 0 || u->view_y > 0 || u->world_w > 0))
        return;
    cx = u->world_w > 0 ? u->world_x : u->view_x;
    cy = u->world_h > 0 ? u->world_y : u->view_y;
    vw = u->world_w > 0 ? u->world_w : u->w - 2 * cx;
    vh = u->world_h > 0 ? u->world_h : u->h - 2 * cy;
    if (vw <= 0 || vh <= 0)
        return;
    /* the flat card face is the fallback and the backing under the stone
     * art, so a missing/failed backdrop still covers the canvas in both
     * render paths */
    rect_at(0, 0, u->w, cy, VM_BG, -1, 0);
    rect_at(0, cy + vh, u->w, u->h - cy - vh, VM_BG, -1, 0);
    rect_at(0, cy, cx, vh, VM_BG, -1, 0);
    rect_at(cx + vw, cy, u->w - cx - vw, vh, VM_BG, -1, 0);
    if (canvas_bg)
        canvas_backdrop(canvas_bg, u->w, u->h, cx, cy, vw, vh, 1);
    rect_at(cx - 2, cy - 2, vw + 4, vh + 4, -1, VM_BORDER, 2);
    rect_at(cx - 1, cy - 1, vw + 2, vh + 2, -1, VM_ACCENT, 3);
}

void vmui_build(ui *u, const engine_palette *pal,
                const ui_nine_slice *canvas_bg)
{
    ui_panel *top;
    int i;

    if (!u || !pal)
        return;
    vm_pal = pal;
    vm_z = u->ui_zoom > 0 ? u->ui_zoom : 1;
    vm_ox = u->view_x;
    vm_oy = u->view_y;
    vm_art_n = 0;
    vm_id = 0;

    CLAY(CLAY_ID("vm_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
          .backgroundColor = VM_CLEAR})
    {
        chrome_elements(u, canvas_bg);
        for (i = 0; i < u->depth; i++)
            if (u->panels[i].kind == UI_PANEL_CONSOLE)
                console_panel(u, &u->panels[i]);
        top = ui_top(u);
        if (top && top->kind != UI_PANEL_CONSOLE &&
            top->kind != UI_PANEL_SIGNAL)
            top_panel(u, top);
    }
}

/* The chrome alone, for the overlay pages: the world stays visible behind. */
void vmui_chrome_build(const ui *u, const engine_palette *pal,
                       const ui_nine_slice *canvas_bg)
{
    if (!u || !pal)
        return;
    vm_pal = pal;
    vm_z = u->ui_zoom > 0 ? u->ui_zoom : 1;
    vm_ox = u->view_x;
    vm_oy = u->view_y;
    vm_art_n = 0;
    vm_id = 0;
    CLAY(CLAY_ID("vm_chrome_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
          .backgroundColor = VM_CLEAR})
    {
        chrome_elements(u, canvas_bg);
    }
}

/* The cursor descriptors are static: the VM builder owns the frame-local
 * art pool and its entries must survive until ui_clay_commands(). */
static ui_nine_slice vm_cursor_art[2];

static const ui_nine_slice *cursor_slice(const res_bitmap *bm,
                                         ui_nine_slice *ns)
{
    if (!bm || !bm->px)
        return NULL;
    memset(ns, 0, sizeof(*ns));
    ns->image = bm;
    ns->sw = bm->w;
    ns->sh = bm->h;
    return ns;
}

void vmui_cursor_build(const ui *u, const res_bitmap *cursor,
                       const res_bitmap *cursor_bad, int x, int y)
{
    const ui_nine_slice *a;
    if (!u)
        return;
    vm_z = u->ui_zoom > 0 ? u->ui_zoom : 1;
    CLAY(CLAY_ID("vm_cursor_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
          .backgroundColor = VM_CLEAR})
    {
        a = cursor_slice(cursor, &vm_cursor_art[0]);
        if (a)
            canvas_image(a, x, y, cursor->w, cursor->h, 100);
        a = cursor_slice(cursor_bad, &vm_cursor_art[1]);
        if (a)
            canvas_image(a, x, y, cursor_bad->w, cursor_bad->h, 101);
    }
}
