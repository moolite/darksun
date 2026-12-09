/* engine/src/ui/ui.c — placeholder UI: panels, text, console buffer.
 *
 * Text is drawn with the game's bitmap font once ui_set_font has been handed
 * a gpl_font decoded from RESOURCE.GFF; until then a built-in 3x5 placeholder
 * (4 px advance, 6 px line) keeps the panels readable. Panel chrome is still
 * drawn with primitives — the WIND/BUTN frame art is not wired yet.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/ui.h"
#include "engine/uiart.h"

#include <stdio.h>
#include <string.h>

static const uint8_t ui_font3x5[64][3] = {
    0x00,0x00,0x00, 0x00,0x17,0x00, 0x01,0x15,0x07, 0x01,0x15,0x07,
    0x01,0x15,0x07, 0x01,0x15,0x07, 0x01,0x15,0x07, 0x00,0x03,0x00,
    0x00,0x0E,0x11, 0x11,0x0E,0x00, 0x0A,0x04,0x0A, 0x04,0x0E,0x04,
    0x10,0x08,0x00, 0x04,0x04,0x04, 0x00,0x10,0x00, 0x18,0x04,0x03,
    0x1F,0x11,0x1F, 0x12,0x1F,0x10, 0x1D,0x15,0x17, 0x15,0x15,0x1F,
    0x07,0x04,0x1F, 0x17,0x15,0x1D, 0x1F,0x15,0x1D, 0x01,0x01,0x1F,
    0x1F,0x15,0x1F, 0x17,0x15,0x1F, 0x00,0x0A,0x00, 0x01,0x15,0x07,
    0x01,0x15,0x07, 0x0A,0x0A,0x0A, 0x01,0x15,0x07, 0x01,0x15,0x07,
    0x01,0x15,0x07, 0x1E,0x05,0x1E, 0x1F,0x15,0x0A, 0x0E,0x11,0x11,
    0x1F,0x11,0x0E, 0x1F,0x15,0x11, 0x1F,0x05,0x01, 0x0E,0x11,0x1D,
    0x1F,0x04,0x1F, 0x11,0x1F,0x11, 0x18,0x10,0x1F, 0x1F,0x04,0x1B,
    0x1F,0x10,0x10, 0x1F,0x06,0x1F, 0x1F,0x0E,0x1F, 0x0E,0x11,0x0E,
    0x1F,0x05,0x02, 0x0E,0x19,0x1E, 0x1F,0x05,0x1A, 0x12,0x15,0x09,
    0x01,0x1F,0x01, 0x1F,0x10,0x1F, 0x0F,0x10,0x0F, 0x1F,0x0C,0x1F,
    0x1B,0x04,0x1B, 0x03,0x1C,0x03, 0x19,0x15,0x13, 0x01,0x15,0x07,
    0x01,0x15,0x07, 0x01,0x15,0x07, 0x01,0x15,0x07, 0x01,0x15,0x07
};

static void put_px(ui *u, int x, int y, uint8_t c)
{
    if (x < 0 || y < 0 || x >= u->w || y >= u->h)
        return;
    if (u->clip_on &&
        (x < u->clip_x || y < u->clip_y || x >= u->clip_x + u->clip_w ||
         y >= u->clip_y + u->clip_h))
        return;
    u->frame[(size_t)y * (size_t)u->pitch + (size_t)x] = c;
}

void ui_set_clip(ui *u, int x, int y, int w, int h)
{
    int x1, y1;
    if (!u)
        return;
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    x1 = x + w;
    y1 = y + h;
    if (x1 > u->w)
        x1 = u->w;
    if (y1 > u->h)
        y1 = u->h;
    if (x1 < x)
        x1 = x;
    if (y1 < y)
        y1 = y;
    u->clip_on = 1;
    u->clip_x = x;
    u->clip_y = y;
    u->clip_w = x1 - x;
    u->clip_h = y1 - y;
}

void ui_reset_clip(ui *u)
{
    if (u)
        u->clip_on = 0;
}

void ui_init(ui *u, uint8_t *frame, int w, int h, int pitch)
{
    memset(u, 0, sizeof(*u));
    u->frame = frame;
    u->w = w;
    u->h = h;
    u->pitch = pitch;
    u->fg = 15;
    u->bg = 0;
    u->border = 7;
    u->title_fg = 14;
    u->font = NULL;
    u->lh = UI_TEXT_HEIGHT;
    u->scale_n = 1;
    u->scale_d = 1;
    u->ui_zoom = 1;
    u->text_shade = 8;
    u->text_outline = UI_TEXT_NO_OUTLINE;
    u->chrome = NULL;
    /* No style -> colour mapping by default. The scripts' print style operand
     * is recorded with each line, but the original engine does not visibly
     * apply it: two different speakers (styles 98 and 115) render in the same
     * colour on captured screens. ui_set_style_color is there for callers that
     * do want to colour a style. */
}

/* Line height follows the font and its scale: the scaled glyph height plus one
 * row of leading, or the placeholder height without a font. */
static void update_metrics(ui *u)
{
    if (u->font && u->font->height > 0) {
        int h = (u->font->height * u->scale_n + u->scale_d - 1) / u->scale_d;
        u->lh = h + 1;
    } else {
        u->lh = UI_TEXT_HEIGHT;
    }
    /* headings are drawn at 1:1: the retro typefaces are designed for it */
    if (u->title_font && u->title_font->height > 0)
        u->title_lh = u->title_font->height + 1;
    else
        u->title_lh = u->lh;
}

void ui_set_title_font(ui *u, const gpl_font *f)
{
    if (!u)
        return;
    u->title_font = f;
    update_metrics(u);
}

int ui_title_height(const ui *u)
{
    if (!u)
        return UI_TEXT_HEIGHT;
    return u->title_lh > 0 ? u->title_lh : ui_line_height(u);
}

void ui_set_font(ui *u, const gpl_font *f)
{
    if (!u)
        return;
    u->font = f;
    update_metrics(u);
}

void ui_set_chrome(ui *u, const ui_chrome *c)
{
    if (u)
        u->chrome = c;
}

void ui_set_text_scale(ui *u, int num, int den)
{
    if (!u || num <= 0 || den <= 0)
        return;
    u->scale_n = num;
    u->scale_d = den;
    update_metrics(u);
}

void ui_set_text_outline(ui *u, uint8_t outline, uint8_t shade)
{
    if (!u)
        return;
    u->text_outline = outline;
    u->text_shade = shade;
}

int ui_line_height(const ui *u)
{
    return u && u->lh > 0 ? u->lh : UI_TEXT_HEIGHT;
}

void ui_clear(ui *u, uint8_t color)
{
    int y;
    for (y = 0; y < u->h; y++)
        memset(u->frame + (size_t)y * (size_t)u->pitch, color, (size_t)u->w);
}

void ui_rect(ui *u, int x, int y, int w, int h, uint8_t color)
{
    int j;
    if (w <= 0 || h <= 0)
        return;
    if (u->clip_on) {
        if (x < u->clip_x) {
            w -= u->clip_x - x;
            x = u->clip_x;
        }
        if (y < u->clip_y) {
            h -= u->clip_y - y;
            y = u->clip_y;
        }
        if (x + w > u->clip_x + u->clip_w)
            w = u->clip_x + u->clip_w - x;
        if (y + h > u->clip_y + u->clip_h)
            h = u->clip_y + u->clip_h - y;
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > u->w)
        w = u->w - x;
    if (y + h > u->h)
        h = u->h - y;
    if (w <= 0 || h <= 0)
        return;
    for (j = 0; j < h; j++)
        memset(u->frame + (size_t)(y + j) * (size_t)u->pitch + (size_t)x,
               color, (size_t)w);
}

void ui_rect_frame(ui *u, int x, int y, int w, int h, uint8_t color)
{
    ui_rect(u, x, y, w, 1, color);
    ui_rect(u, x, y + h - 1, w, 1, color);
    ui_rect(u, x, y, 1, h, color);
    ui_rect(u, x + w - 1, y, 1, h, color);
}

int ui_text_width(const char *s)
{
    return (int)strlen(s) * UI_TEXT_ADVANCE;
}

/* Advance of one character once the text scale is applied. The font format
 * carries its own spacing: the game FONT's glyphs abut (leading 0), the baked
 * faces include the gap in their widths. */
static int glyph_advance(const ui *u, const gpl_font *f, unsigned char ch)
{
    int a = gpl_font_advance(f, ch);
    return (a * u->scale_n + u->scale_d - 1) / u->scale_d;
}

int ui_text_measure(const ui *u, const char *s)
{
    int total = 0;
    if (!s)
        return 0;
    if (u && u->font) {
        for (; *s; s++)
            total += glyph_advance(u, u->font, (unsigned char)*s);
        return total;
    }
    return (int)strlen(s) * UI_TEXT_ADVANCE;
}

#define GLYPH_CELL 32 /* font glyphs are at most 6 wide x 9 high */

/* One glyph of the game font at the current text scale, clipped to the frame.
 * 0xFE is the ink, 0x14 the glyph's shade tone, 0x00 transparent; any other
 * index is kept as a palette index. With an outline set, every ink pixel gets
 * its ring painted in the outline colour first, which is what makes the game's
 * text readable over the artwork. */
static void put_glyph(ui *u, int x, int y, int w, const uint8_t *px, int h,
                      uint8_t fg)
{
    uint8_t src[GLYPH_CELL][GLYPH_CELL];
    int sw, sh, gx, gy;
    if (w <= 0 || h <= 0 || w > GLYPH_CELL || h > GLYPH_CELL)
        return;
    sw = (w * u->scale_n + u->scale_d - 1) / u->scale_d;
    sh = (h * u->scale_n + u->scale_d - 1) / u->scale_d;
    if (sw > GLYPH_CELL || sh > GLYPH_CELL)
        return;
    for (gy = 0; gy < sh; gy++) {
        int sy = gy * u->scale_d / u->scale_n;
        if (sy >= h)
            sy = h - 1;
        for (gx = 0; gx < sw; gx++) {
            int sx = gx * u->scale_d / u->scale_n;
            if (sx >= w)
                sx = w - 1;
            src[gy][gx] = px[sy * w + sx];
        }
    }
    if (u->text_outline != UI_TEXT_NO_OUTLINE) {
        static const int ox[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
        static const int oy[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
        for (gy = 0; gy < sh; gy++)
            for (gx = 0; gx < sw; gx++) {
                int k;
                if (src[gy][gx] == 0x00)
                    continue;
                for (k = 0; k < 8; k++)
                    put_px(u, x + gx + ox[k], y + gy + oy[k], u->text_outline);
            }
    }
    for (gy = 0; gy < sh; gy++)
        for (gx = 0; gx < sw; gx++) {
            uint8_t v = src[gy][gx];
            if (v == 0x00)
                continue;
            put_px(u, x + gx, y + gy,
                   v == 0xFE ? fg : v == 0x14 ? u->text_shade : v);
        }
}

/* Draw one line with an explicit font at 1:1 — used for headings. */
static void text_with(ui *u, const gpl_font *f, int x, int y, const char *s,
                      uint8_t fg)
{
    int saved_n = u->scale_n, saved_d = u->scale_d;
    if (!f)
        return;
    u->scale_n = u->scale_d = 1;
    for (; s && *s; s++) {
        const uint8_t *px;
        int w;
        if (gpl_font_glyph(f, (unsigned char)*s, &w, &px) != 0) {
            x += 4;
            continue;
        }
        put_glyph(u, x, y, w, px, f->height, fg);
        x += w + 1;
    }
    u->scale_n = saved_n;
    u->scale_d = saved_d;
}

void ui_text_title(ui *u, int x, int y, const char *s, uint8_t fg)
{
    if (!u)
        return;
    text_with(u, u->title_font ? u->title_font : u->font, x, y, s, fg);
}

void ui_text(ui *u, int x, int y, const char *s, uint8_t fg)
{
    if (u && u->font) {
        const int x0 = x;
        for (; s && *s; s++) {
            const uint8_t *px;
            int w;
            if (*s == '\n') {
                x = x0;
                y += u->lh;
                continue;
            }
            if (gpl_font_glyph(u->font, (unsigned char)*s, &w, &px) != 0) {
                x += glyph_advance(u, u->font, (unsigned char)*s);
                continue;
            }
            put_glyph(u, x, y, w, px, u->font->height, fg);
            x += glyph_advance(u, u->font, (unsigned char)*s);
        }
        return;
    }
    for (; s && *s; s++) {
        unsigned ch = (unsigned char)*s;
        const uint8_t *g;
        int c, r;
        if (ch >= 'a' && ch <= 'z')
            ch -= 32;
        if (ch < 32 || ch > 95)
            ch = '?';
        g = ui_font3x5[ch - 32];
        for (c = 0; c < 3; c++)
            for (r = 0; r < 5; r++)
                if (g[c] & (1u << r))
                    put_px(u, x + c, y + r, fg);
        x += UI_TEXT_ADVANCE;
    }
}

void ui_text_vertical(ui *u, int x, int y, const char *s, uint8_t fg)
{
    int cy = y;
    if (!u || !u->font || !s)
        return;
    for (; *s; s++) {
        const uint8_t *px;
        int w = 0, h, sw, sh, dx, dy;
        if (gpl_font_glyph(u->font, (unsigned char)*s, &w, &px) != 0 || w <= 0)
            continue;
        h = u->font->height;
        sw = (w * u->scale_n + u->scale_d - 1) / u->scale_d; /* glyph width */
        sh = (h * u->scale_n + u->scale_d - 1) / u->scale_d; /* glyph height */
        /* rotated 90 degrees clockwise: the destination is sh wide, sw tall */
        for (dy = 0; dy < sw; dy++) {
            int sy = dy * h / sw;
            for (dx = 0; dx < sh; dx++) {
                int sx = (sh - 1 - dx) * w / sh;
                uint8_t v;
                if (sx >= w || sy >= h)
                    continue;
                v = px[sy * w + sx];
                if (v == 0x00)
                    continue;
                put_px(u, x + dx, cy + dy,
                       v == 0xFE ? fg : v == 0x14 ? u->text_shade : v);
            }
        }
        cy += sw + 1;
    }
}

void ui_arrow_down(ui *u, int x, int y, int w, uint8_t color)
{
    int r, h;
    if (w < 3)
        w = 3;
    if ((w & 1) == 0)
        w--;
    h = w / 2 + 1;
    for (r = 0; r < h; r++)
        ui_rect(u, x + r, y + r, w - 2 * r, 1, color);
}

ui_panel *ui_top(ui *u)
{
    return u->depth > 0 ? &u->panels[u->depth - 1] : NULL;
}

int ui_depth(const ui *u)
{
    return u->depth;
}

ui_panel *ui_push(ui *u, ui_panel_kind kind, int x, int y, int w, int h,
                  const char *title)
{
    ui_panel *p;
    if (u->depth >= UI_MAX_PANELS)
        return NULL;
    p = &u->panels[u->depth++];
    memset(p, 0, sizeof(*p));
    p->kind = kind;
    p->x = x;
    p->y = y;
    p->w = w;
    p->h = h;
    p->lh = ui_line_height(u);
    p->tlh = ui_title_height(u);
    if (title) {
        strncpy(p->title, title, sizeof(p->title) - 1);
        p->title[sizeof(p->title) - 1] = '\0';
    }
    return p;
}

void ui_pop(ui *u)
{
    if (u->depth > 0)
        u->depth--;
}

void ui_console_clear(ui_panel *p)
{
    p->nlines = 0;
    p->head = 0;
    p->page = 0;
    memset(p->styles, 0, sizeof(p->styles));
}

void ui_console_add_styled(ui_panel *p, const char *line, unsigned style)
{
    int idx;
    if (!line)
        return;
    if (p->nlines < UI_CONSOLE_MAX_LINES) {
        idx = (p->head + p->nlines) % UI_CONSOLE_MAX_LINES;
        p->nlines++;
    } else {
        idx = p->head;
        p->head = (p->head + 1) % UI_CONSOLE_MAX_LINES;
    }
    strncpy(p->lines[idx], line, UI_CONSOLE_MAX_COLS);
    p->lines[idx][UI_CONSOLE_MAX_COLS] = '\0';
    p->styles[idx] = (uint16_t)(style & 0xFFFF);
    if (p->nlines == 1)
        p->page = 0; /* a fresh console starts on its first page */
}

void ui_console_add(ui_panel *p, const char *line)
{
    ui_console_add_styled(p, line, 0);
}

unsigned ui_console_style(const ui_panel *p, int i)
{
    if (!p || i < 0 || i >= p->nlines)
        return 0;
    return p->styles[(p->head + i) % UI_CONSOLE_MAX_LINES];
}

void ui_set_style_color(ui *u, unsigned style, uint8_t color)
{
    int i;
    if (!u)
        return;
    for (i = 0; i < u->nstyle_color; i++) {
        if (u->style_color[i].style == style) {
            u->style_color[i].color = color;
            return;
        }
    }
    if (u->nstyle_color >= (int)(sizeof(u->style_color) /
                                sizeof(u->style_color[0])))
        return;
    u->style_color[u->nstyle_color].style = style;
    u->style_color[u->nstyle_color].color = color;
    u->nstyle_color++;
}

/* Colour for a console line's print style (the normal text colour for styles
 * the caller has not mapped). */
static uint8_t style_color(const ui *u, unsigned style)
{
    int i;
    if (!u)
        return 15;
    for (i = 0; i < u->nstyle_color; i++)
        if (u->style_color[i].style == style)
            return u->style_color[i].color;
    return u->fg;
}

int ui_console_visible_rows(const ui_panel *p)
{
    int lh, rows;
    if (!p)
        return 0;
    lh = p->lh > 0 ? p->lh : UI_TEXT_HEIGHT;
    rows = (p->h - 4) / lh;
    if (p->title[0]) /* the heading sits above the text */
        rows -= (p->tlh > 0 ? (p->tlh + lh - 1) / lh : 1);
    return rows > 0 ? rows : 1;
}

int ui_console_more(const ui_panel *p)
{
    int rows = ui_console_visible_rows(p);
    if (!p)
        return 0;
    return p->page + rows < p->nlines;
}

int ui_console_advance(ui_panel *p)
{
    int rows = ui_console_visible_rows(p);
    if (!p || !ui_console_more(p))
        return 0;
    p->page += rows;
    if (p->page > p->nlines - rows)
        p->page = p->nlines - rows;
    if (p->page < 0)
        p->page = 0;
    return 1;
}

int ui_console_lines(const ui_panel *p)
{
    return p->nlines;
}

const char *ui_console_line(const ui_panel *p, int i)
{
    if (i < 0 || i >= p->nlines)
        return "";
    return p->lines[(p->head + i) % UI_CONSOLE_MAX_LINES];
}

void ui_signal_add(ui *u, int kind, int code, long a0, long a1, long a2,
                   long a3, const char *text)
{
    ui_signal *s;
    if (u->log.count < UI_SIGNAL_MAX) {
        s = &u->log.entries[(u->log.head + u->log.count) % UI_SIGNAL_MAX];
        u->log.count++;
    } else {
        s = &u->log.entries[u->log.head];
        u->log.head = (u->log.head + 1) % UI_SIGNAL_MAX;
    }
    memset(s, 0, sizeof(*s));
    s->kind = kind;
    s->code = code;
    s->a0 = a0;
    s->a1 = a1;
    s->a2 = a2;
    s->a3 = a3;
    snprintf(s->text, sizeof(s->text), "k%d c%d %ld %ld %ld %ld%s%s", kind,
             code, a0, a1, a2, a3, (text && text[0]) ? " " : "",
             text ? text : "");
}

void ui_signal_clear(ui *u)
{
    u->log.count = 0;
    u->log.head = 0;
}

int ui_signal_count(const ui *u)
{
    return u->log.count;
}

const ui_signal *ui_signal_at(const ui *u, int i)
{
    if (i < 0 || i >= u->log.count)
        return NULL;
    return &u->log.entries[(u->log.head + i) % UI_SIGNAL_MAX];
}

void ui_signal_toggle(ui *u)
{
    u->show_log = !u->show_log;
}

int ui_signal_visible(const ui *u)
{
    return u->show_log;
}

static void render_signal(ui *u)
{
    int x = 4, y = u->h / 2, w = u->w - 8, h = u->h - y - 4;
    int rows, start, i, yy;
    if (!u->show_log || u->log.count == 0)
        return;
    ui_rect(u, x, y, w, h, u->bg);
    ui_rect_frame(u, x, y, w, h, 10);
    ui_text(u, x + 3, y + 2, "SIGNALS", u->title_fg);
    rows = (h - 12) / u->lh;
    start = u->log.count > rows ? u->log.count - rows : 0;
    yy = y + 10;
    for (i = start; i < u->log.count && yy + u->lh <= y + h; i++) {
        ui_text(u, x + 3, yy, ui_signal_at(u, i)->text, u->fg);
        yy += u->lh;
    }
}

static int input_accepts(const ui_input *in, int ch)
{
    if (ch < 32 || ch > 126)
        return 0;
    if (in->kind == UI_INPUT_NUMBER || in->kind == UI_INPUT_MONEY) {
        if (ch >= '0' && ch <= '9')
            return 1;
        if (ch == '-' && in->len == 0)
            return 1;
        if (ch == '.' && in->kind == UI_INPUT_MONEY && in->len > 0)
            return 1;
        return 0;
    }
    return 1;
}

static int response_geometry(const ui *u)
{
    return u->chrome && u->chrome->window;
}

int ui_input_open(ui *u, ui_input *in, ui_input_kind kind, const char *prompt)
{
    ui_panel *p;
    int bottom = u->h / 3; /* the app's console occupies the bottom third */
    memset(in, 0, sizeof(*in));
    in->kind = kind;
    in->result = 0;
    if (prompt) {
        strncpy(in->prompt, prompt, sizeof(in->prompt) - 1);
        in->prompt[sizeof(in->prompt) - 1] = '\0';
    }
    if (kind == UI_INPUT_YESNO && response_geometry(u))
        p = ui_push(u, UI_PANEL_INPUT, 1, u->h - 60, 318, 58,
                    "ANSWER YES OR NO");
    else
        p = ui_push(u, UI_PANEL_INPUT, 8,
                    u->h - bottom - (14 + 2 * ui_line_height(u)), u->w - 16,
                    14 + 2 * ui_line_height(u),
                    kind == UI_INPUT_YESNO ? "ANSWER YES OR NO" : "INPUT");
    if (!p)
        return 0;
    in->open = 1;
    u->input = in;
    return 1;
}

void ui_input_close(ui *u, ui_input *in)
{
    ui_panel *p = ui_top(u);
    if (u->input == in)
        u->input = NULL;
    if (p && p->kind == UI_PANEL_INPUT)
        ui_pop(u);
    in->open = 0;
}

static int input_finish(ui_input *in, int result)
{
    in->result = result;
    in->open = 0;
    return 1;
}

int ui_input_char(ui_input *in, int ch)
{
    if (!in->open || in->kind == UI_INPUT_YESNO)
        return 0;
    if (ch == '\b' || ch == 127) {
        if (in->len > 0)
            in->text[--in->len] = '\0';
        return 0;
    }
    if (ch == '\n' || ch == '\r')
        return input_finish(in, 1);
    if (!input_accepts(in, ch))
        return 0;
    if (in->len < UI_INPUT_MAX) {
        in->text[in->len++] = (char)ch;
        in->text[in->len] = '\0';
    }
    return 0;
}

int ui_input_click(ui *u, ui_input *in, int x, int y)
{
    const ui_panel *p = ui_top(u);
    int row;
    if (!in->open || in->kind != UI_INPUT_YESNO || !p ||
        p->kind != UI_PANEL_INPUT || x < p->x || x >= p->x + p->w)
        return 0;
    if (response_geometry(u)) {
        row = (y - (p->y + 13)) / 8;
        if (y < p->y + 13 || row < 0 || row > 1)
            return 0;
        in->answer = row == 0;
    } else {
        if (y < p->y + 8 + u->lh || y >= p->y + 8 + 2 * u->lh)
            return 0;
        in->answer = x >= p->x + p->w / 2;
    }
    return input_finish(in, 1);
}

int ui_input_key(ui_input *in, int key)
{
    if (!in->open)
        return 1;
    if (in->kind == UI_INPUT_YESNO) {
        switch (key) {
        case UI_KEY_YES:
            in->answer = 1;
            return input_finish(in, 1);
        case UI_KEY_NO:
            in->answer = 0;
            return input_finish(in, 1);
        case UI_KEY_UP:
        case UI_KEY_DOWN:
            in->answer = !in->answer;
            return 0;
        case UI_KEY_ENTER:
            return input_finish(in, 1);
        case UI_KEY_ESC:
            return input_finish(in, -1);
        default:
            return 0;
        }
    }
    if (key == UI_KEY_ENTER)
        return input_finish(in, 1);
    if (key == UI_KEY_ESC)
        return input_finish(in, -1);
    return 0;
}

int ui_input_submit(ui_input *in, const char *text)
{
    if (!in->open)
        return 1;
    in->len = 0;
    in->text[0] = '\0';
    if (text) {
        size_t i;
        for (i = 0; text[i] && in->len < UI_INPUT_MAX; i++)
            in->text[in->len++] = text[i];
        in->text[in->len] = '\0';
    }
    return input_finish(in, 1);
}

const char *ui_input_text(const ui_input *in)
{
    return in->text;
}

int ui_request_show(ui *u, ui_request *r, const char *title,
                    const char *const *lines, int n)
{
    ui_panel *panel;
    int i;
    memset(r, 0, sizeof(*r));
    if (title) {
        strncpy(r->title, title, sizeof(r->title) - 1);
        r->title[sizeof(r->title) - 1] = '\0';
    }
    for (i = 0; i < n && i < UI_CONSOLE_MAX_LINES; i++) {
        const char *line = lines && lines[i] ? lines[i] : "";
        strncpy(r->lines[i], line, UI_CONSOLE_MAX_COLS);
        r->lines[i][UI_CONSOLE_MAX_COLS] = '\0';
        r->nlines++;
    }
    panel = ui_push(u, UI_PANEL_REQUEST, 8, u->h / 2 - 24, u->w - 16, 48,
                    r->title[0] ? r->title : "SCREEN");
    if (!panel)
        return 0;
    r->open = 1;
    u->request = r;
    return 1;
}

void ui_request_hide(ui *u, ui_request *r)
{
    ui_panel *panel = ui_top(u);
    if (u->request == r)
        u->request = NULL;
    if (panel && panel->kind == UI_PANEL_REQUEST)
        ui_pop(u);
    r->open = 0;
}

void ui_request_render(ui *u, const ui_request *r)
{
    ui_panel *panel = ui_top(u);
    int i, y;
    if (!panel || panel->kind != UI_PANEL_REQUEST || !r)
        return;
    y = panel->y + 10;
    for (i = 0; i < r->nlines && y + u->lh <= panel->y + panel->h; i++) {
        ui_text(u, panel->x + 3, y, r->lines[i], u->fg);
        y += u->lh;
    }
}

int ui_transition_open(ui *u, ui_transition *t, const char *label, int frames)
{
    ui_panel *panel;
    memset(t, 0, sizeof(*t));
    if (label) {
        strncpy(t->label, label, sizeof(t->label) - 1);
        t->label[sizeof(t->label) - 1] = '\0';
    }
    if (frames < 0)
        frames = 0;
    t->frames = frames;
    t->total = frames;
    panel = ui_push(u, UI_PANEL_STATUS, 8, u->h / 2 - 16, u->w - 16, 32,
                    "TRANSITION");
    if (!panel)
        return 0;
    t->open = 1;
    u->transition = t;
    return 1;
}

void ui_transition_close(ui *u, ui_transition *t)
{
    ui_panel *panel = ui_top(u);
    if (u->transition == t)
        u->transition = NULL;
    if (panel && panel->kind == UI_PANEL_STATUS)
        ui_pop(u);
    t->open = 0;
}

int ui_transition_tick(ui_transition *t)
{
    if (!t->open)
        return 1;
    if (t->frames > 0)
        t->frames--;
    if (t->frames == 0)
        t->open = 0;
    return t->frames == 0;
}

int ui_transition_done(const ui_transition *t)
{
    return !t->open || t->frames == 0;
}

void ui_transition_render(ui *u, const ui_transition *t)
{
    ui_panel *panel = ui_top(u);
    char bar[UI_CONSOLE_MAX_COLS + 1];
    int n, filled, i;
    if (!panel || panel->kind != UI_PANEL_STATUS || !t)
        return;
    ui_text(u, panel->x + 3, panel->y + 2,
            t->label[0] ? t->label : "TRANSITION", u->fg);
    n = panel->w - 8;
    if (n > UI_CONSOLE_MAX_COLS)
        n = UI_CONSOLE_MAX_COLS;
    filled = t->total > 0 ? (t->total - t->frames) * n / t->total : n;
    for (i = 0; i < n; i++)
        bar[i] = i < filled ? '=' : '-';
    bar[n > 0 ? n : 0] = '\0';
    ui_text(u, panel->x + 3, panel->y + 2 + u->lh, bar, u->border);
}

int ui_wait_open(ui *u, ui_wait *w, const char *prompt, int frames)
{
    ui_panel *p;
    memset(w, 0, sizeof(*w));
    if (prompt) {
        strncpy(w->prompt, prompt, sizeof(w->prompt) - 1);
        w->prompt[sizeof(w->prompt) - 1] = '\0';
    }
    if (frames < 0)
        frames = 0;
    w->frames = frames;
    w->total = frames;
    p = ui_push(u, UI_PANEL_STATUS, 8, u->h - 32, u->w - 16, 24, "WAIT");
    if (!p)
        return 0;
    w->open = 1;
    u->wait = w;
    return 1;
}

void ui_wait_close(ui *u, ui_wait *w)
{
    ui_panel *p = ui_top(u);
    if (u->wait == w)
        u->wait = NULL;
    if (p && p->kind == UI_PANEL_STATUS)
        ui_pop(u);
    w->open = 0;
}

int ui_wait_tick(ui_wait *w)
{
    if (!w->open)
        return 1;
    if (w->frames > 0)
        w->frames--;
    if (w->frames == 0)
        w->open = 0;
    return w->frames == 0;
}

int ui_combat_open(ui *u, ui_combat *c, const char *title)
{
    ui_panel *p;
    int i;
    if (!u || !c)
        return 0;
    memset(c, 0, sizeof(*c));
    /* the combat card is the combat window: close the dialogue band so the
     * two never stack (the next speech reopens it) */
    for (i = 0; i < u->depth; i++)
        if (u->panels[i].kind == UI_PANEL_CONSOLE)
            u->panels[i].hidden = 1;
    p = ui_push(u, UI_PANEL_STATUS, 8, 8, u->w - 16, 56,
                title ? title : "COMBAT");
    if (!p)
        return 0;
    c->open = 1;
    u->combat = c;
    return 1;
}

void ui_combat_set(ui_combat *c, const char *line1, const char *line2,
                   const char *line3)
{
    if (!c)
        return;
    if (line1)
        snprintf(c->line1, sizeof(c->line1), "%s", line1);
    else
        c->line1[0] = '\0';
    if (line2)
        snprintf(c->line2, sizeof(c->line2), "%s", line2);
    else
        c->line2[0] = '\0';
    if (line3)
        snprintf(c->line3, sizeof(c->line3), "%s", line3);
    else
        c->line3[0] = '\0';
}

void ui_combat_set_message(ui_combat *c, const char *msg)
{
    if (!c)
        return;
    if (msg)
        snprintf(c->message, sizeof(c->message), "%s", msg);
    else
        c->message[0] = '\0';
}

void ui_combat_close(ui *u, ui_combat *c)
{
    ui_panel *p;
    if (!c)
        return;
    p = u ? ui_top(u) : NULL;
    if (u && u->combat == c)
        u->combat = NULL;
    if (p && p->kind == UI_PANEL_STATUS && c->open)
        ui_pop(u);
    c->open = 0;
}

/* Top-centre crop of the base figure into a 32x32 portrait slot: the same
 * view the party strip uses, so the active fighter is recognisable. */
static void combat_portrait(ui *u, const res_bitmap *bm, int x, int y)
{
    int w = 32, h = 32;
    int sx = bm->w > w ? (bm->w - w) / 2 : 0;
    int ox = bm->w < w ? (w - bm->w) / 2 : 0;
    int r, c;
    for (r = 0; r < bm->h && r < h; r++) {
        for (c = 0; c < bm->w - sx && c < w; c++) {
            uint8_t p = bm->px[(size_t)r * bm->w + sx + c];
            int dx = x + ox + c, dy = y + r;
            if (p == 0 || dx < 0 || dx >= u->w || dy < 0 || dy >= u->h)
                continue;
            u->frame[(size_t)dy * u->pitch + dx] = p;
        }
    }
}

void ui_combat_render(ui *u, const ui_combat *c)
{
    ui_panel *p = ui_top(u);
    int tx;
    if (!p || p->kind != UI_PANEL_STATUS || !c)
        return;
    tx = p->x + 3;
    if (c->figure && c->figure->px) {
        ui_rect(u, p->x + 2, p->y + 6, 34, 34, 0);
        ui_rect_frame(u, p->x + 2, p->y + 6, 34, 34, u->border);
        combat_portrait(u, c->figure, p->x + 3, p->y + 7);
        tx = p->x + 40;
    }
    ui_text(u, tx, p->y + 8, c->line1, u->fg);
    ui_text(u, tx, p->y + 8 + u->lh, c->line2, u->fg);
    /* no panel fill behind the card any more: keep every line in the text
     * ink so it stays legible over sand and stone */
    ui_text(u, tx, p->y + 8 + 2 * u->lh, c->line3, u->fg);
    if (c->message[0])
        ui_text(u, tx, p->y + 8 + 3 * u->lh, c->message, u->fg);
    if (c->move_max > 0) {
        int i;
        for (i = 0; i < c->move_max; i++)
            ui_rect(u, p->x + p->w - 8 - (i + 1) * 5, p->y + p->h - 8, 4,
                    4, i < c->move_left ? u->title_fg : u->border);
    }
}

int ui_wait_done(const ui_wait *w)
{
    return !w->open || w->frames == 0;
}

void ui_wait_render(ui *u, const ui_wait *w)
{
    ui_panel *p = ui_top(u);
    char bar[UI_CONSOLE_MAX_COLS + 1];
    int filled, i, n;
    if (!p || p->kind != UI_PANEL_STATUS || !w)
        return;
    ui_text(u, p->x + 3, p->y + 2, w->prompt[0] ? w->prompt : "WAIT", u->fg);
    n = p->w - 8;
    if (n > UI_CONSOLE_MAX_COLS)
        n = UI_CONSOLE_MAX_COLS;
    filled = w->total > 0 ? (w->total - w->frames) * n / w->total : n;
    for (i = 0; i < n; i++)
        bar[i] = i < filled ? '#' : '-';
    bar[n > 0 ? n : 0] = '\0';
    ui_text(u, p->x + 3, p->y + 2 + u->lh, bar, u->border);
}

/* The dialogue band: the game shows a portrait in a box at the top left and
 * the speaker's text immediately to its right, both inside one frame. The
 * engine keeps the console as its own panel, so opening a picture moves the
 * console beside it and closing restores the console's own rect. */
#define UI_PICTURE_W 48
#define UI_PICTURE_H 48
/* BUTN 2090's plaque sits at (8,6) on screen (WIND 3007 child list) */
#define UI_PICTURE_X 8
#define UI_PICTURE_Y 6
#define UI_PICTURE_GAP 2

int ui_picture_open(ui *u, ui_picture *p, int id, const char *caption)
{
    ui_panel *panel;
    memset(p, 0, sizeof(*p));
    p->id = id;
    if (caption) {
        strncpy(p->caption, caption, sizeof(p->caption) - 1);
        p->caption[sizeof(p->caption) - 1] = '\0';
    }
    if (id < 0)
        return 0; /* clear: nothing to show */
    {
        int px = UI_PICTURE_X, py = UI_PICTURE_Y;
        if (u->chrome && u->chrome->portrait) {
            px = u->chrome->portrait_x;
            py = u->chrome->portrait_y;
        }
        panel = ui_push(u, UI_PANEL_PICTURE, px, py, UI_PICTURE_W, UI_PICTURE_H,
                        NULL);
    }
    if (!panel)
        return 0;
    p->open = 1;
    u->picture = p;
    return 1;
}

void ui_picture_close(ui *u, ui_picture *p)
{
    ui_panel *panel = ui_top(u);
    if (u->picture == p)
        u->picture = NULL;
    if (panel && panel->kind == UI_PANEL_PICTURE)
        ui_pop(u);
    p->open = 0;
    p->id = -1;
}

void ui_picture_render(ui *u, const ui_picture *p)
{
    ui_panel *panel = ui_top(u);
    int x, y, w, h, i, j;
    char label[UI_MENU_ITEM_LEN + 16];
    if (!panel || panel->kind != UI_PANEL_PICTURE || !p || p->id < 0)
        return;
    if (u->chrome && u->chrome->portrait) {
        /* the recorded plaque with the picture inside it: PORT faces are
         * 32x32 and sit at the plaque's (8,7) hole (verified: PORT 119 at
         * screen (16,13) with the plaque at (8,6)) */
        int fx = u->chrome->face_x, fy = u->chrome->face_y;
        uiart_blit(u, u->chrome->portrait, panel->x, panel->y, 0);
        if (p->art) {
            uiart_blit(u, p->art, panel->x + fx, panel->y + fy, -1);
            return;
        }
        snprintf(label, sizeof(label), "%d", p->id);
        ui_text(u, panel->x + fx, panel->y + panel->h / 2 - 3, label, u->fg);
        return;
    }
    /* placeholder art: the portrait box with a diagonal hatch, and the
     * picture id beneath it (the real bitmap id is not resolved yet) */
    w = panel->w - 4;
    h = panel->h - 4 - ui_line_height(u);
    x = panel->x + 2;
    y = panel->y + 2;
    if (w > 0 && h > 0) {
        ui_rect_frame(u, x, y, w, h, u->border);
        for (j = 0; j < h; j += 4)
            for (i = 0; i < w; i += 4)
                ui_rect(u, x + i + (j / 4) % 4, y + j, 2, 2, u->border);
    }
    snprintf(label, sizeof(label), "%d", p->id);
    ui_text(u, x + 2, y + h + 1, label, u->fg);
}

static int menu_rows(const ui *u, const ui_panel *p)
{
    int lh = p->lh > 0 ? p->lh : UI_TEXT_HEIGHT;
    int rows;
    if (response_geometry(u))
        return 5;
    rows = (p->h - 12) / lh;
    return rows > 0 ? rows : 1;
}

static void menu_scroll(ui_menu *m, int rows)
{
    if (m->sel < 0)
        m->sel = 0;
    if (m->sel >= m->count)
        m->sel = m->count > 0 ? m->count - 1 : 0;
    if (m->sel < m->top)
        m->top = m->sel;
    if (m->sel >= m->top + rows)
        m->top = m->sel - rows + 1;
    if (m->top < 0)
        m->top = 0;
}

int ui_menu_open(ui *u, ui_menu *m, const char *title, const char *const *labels,
                 int n)
{
    ui_panel *p;
    int i;
    memset(m, 0, sizeof(*m));
    m->result = -1;
    if (title) {
        strncpy(m->title, title, sizeof(m->title) - 1);
        m->title[sizeof(m->title) - 1] = '\0';
    }
    if (n > UI_MENU_MAX_ITEMS)
        n = UI_MENU_MAX_ITEMS;
    for (i = 0; i < n; i++) {
        const char *lab = labels[i] ? labels[i] : "";
        strncpy(m->items[i], lab, UI_MENU_ITEM_LEN - 1);
        m->items[i][UI_MENU_ITEM_LEN - 1] = '\0';
    }
    m->count = n;
    m->sel = 0;
    if (response_geometry(u)) {
        p = ui_push(u, UI_PANEL_MENU, 1, u->h - 60, 318, 58,
                    m->title[0] ? m->title : "WHAT DO YOU SAY?");
    } else {
        /* a compact list above the dialogue console, so the question stays
         * readable while the player picks */
        int bottom = u->h / 3;
        int rows = n > 6 ? 6 : n;
        int h = 14 + rows * u->lh + 4;
        int y = u->h - bottom - h;
        if (y < 8)
            y = 8;
        p = ui_push(u, UI_PANEL_MENU, 8, y, u->w - 16, h,
                    m->title[0] ? m->title : "MENU");
    }
    if (!p)
        return 0;
    m->open = 1;
    m->rows = menu_rows(u, p);
    u->menu = m;
    return n;
}

void ui_menu_close(ui *u, ui_menu *m)
{
    ui_panel *p = ui_top(u);
    if (u->menu == m)
        u->menu = NULL;
    if (p && p->kind == UI_PANEL_MENU)
        ui_pop(u);
    m->open = 0;
}

int ui_menu_key(ui_menu *m, int key)
{
    int rows = m->rows > 0 ? m->rows : 1;
    if (!m->open)
        return 1;
    switch (key) {
    case UI_KEY_UP:
        m->sel--;
        break;
    case UI_KEY_DOWN:
        m->sel++;
        break;
    case UI_KEY_HOME:
        m->sel = 0;
        break;
    case UI_KEY_END:
        m->sel = m->count - 1;
        break;
    case UI_KEY_ENTER:
        if (m->count > 0) {
            m->result = m->sel;
            m->open = 0;
            return 1;
        }
        return 0;
    case UI_KEY_ESC:
        m->result = -1;
        m->open = 0;
        return 1;
    default:
        return 0;
    }
    /* wrap around the list, then keep the selection visible */
    if (m->count > 0) {
        if (m->sel < 0)
            m->sel = m->count - 1;
        if (m->sel >= m->count)
            m->sel = 0;
    } else {
        m->sel = 0;
    }
    if (m->sel < m->top)
        m->top = m->sel;
    if (m->sel >= m->top + rows)
        m->top = m->sel - rows + 1;
    if (m->top < 0)
        m->top = 0;
    return 0;
}

int ui_menu_click(ui *u, ui_menu *m, int x, int y)
{
    const ui_panel *p = ui_top(u);
    int row, idx, row_h;
    if (!m->open || !p || p->kind != UI_PANEL_MENU || x < p->x ||
        x >= p->x + p->w)
        return 0;
    if (response_geometry(u) && x >= p->x + 304) {
        if (y >= p->y + 4 && y < p->y + 14 && m->top > 0) {
            m->top--;
            m->sel = m->top;
            menu_scroll(m, m->rows);
        } else if (y >= p->y + 18 && y < p->y + 32 &&
                   m->top + m->rows < m->count) {
            m->top++;
            m->sel = m->top;
            menu_scroll(m, m->rows);
        }
        return 0;
    }
    if (y < p->y + (response_geometry(u) ? 13 : 10))
        return 0;
    row_h = response_geometry(u) ? 8 : u->lh;
    row = (y - (p->y + (response_geometry(u) ? 13 : 10))) / row_h;
    idx = m->top + row;
    if (row < 0 || row >= m->rows || idx < 0 || idx >= m->count)
        return 0;
    m->sel = idx;
    m->result = idx;
    m->open = 0;
    return 1;
}

void ui_menu_render(ui *u, const ui_menu *m)
{
    ui_panel *p = ui_top(u);
    int rows, i, y, tx, row_h;
    if (!p || p->kind != UI_PANEL_MENU || !m)
        return;
    rows = menu_rows(u, p);
    ((ui_menu *)m)->rows = rows; /* keep the key handler in step */
    if (m->count <= 0)
        return;
    row_h = response_geometry(u) ? 8 : u->lh;
    y = p->y + (response_geometry(u) ? 13 : 10);
    tx = p->x + (response_geometry(u) ? 2 : 4);
    for (i = m->top; i < m->count && i < m->top + rows; i++) {
        if (i == m->sel && !response_geometry(u)) {
            ui_rect(u, p->x + 2, y - 1, p->w - 4, u->lh - 1, u->border);
            ui_text(u, tx, y, m->items[i], u->bg);
        } else {
            ui_text(u, tx, y, m->items[i], u->fg);
        }
        y += row_h;
    }
    if (response_geometry(u)) {
        if (m->top > 0 && u->chrome->response_up)
            uiart_blit(u, u->chrome->response_up, p->x + 304, p->y + 4, 0);
        if (m->top + rows < m->count && u->chrome->response_down)
            uiart_blit(u, u->chrome->response_down, p->x + 304, p->y + 18, 0);
    }
}

static void render_console(ui *u, ui_panel *p)
{
    int i, y, tx = 3, ty = 2;
    if (!p)
        return;
    /* an empty box with no picture is not part of the game's screen: the band
     * only appears while someone is speaking */
    if (p->nlines == 0 && !(u->picture && u->picture->open))
        return;
    if (u->chrome && (u->chrome->window || u->chrome->box)) {
        /* the band is the WIND's own art: BMP 3007 carries the stone face and
         * the beveled rounded outline (its index 0 is transparent, so the
         * scene shows below the band); the EBOX face (BMP 4002) covers the
         * text area and the text sits at the recorded inset */
        if (u->chrome->window) {
            uiart_blit(u, u->chrome->window,
                       p->x + u->chrome->window_x,
                       p->y + u->chrome->window_y, 0);
        } else {
            ui_rect_frame(u, p->x, p->y, p->w, p->h, u->border);
        }
        if (u->chrome->box)
            uiart_blit(u, u->chrome->box, p->x + u->chrome->box_x,
                       p->y + u->chrome->box_y, -1);
        tx = u->chrome->text_x;
        ty = u->chrome->text_y;
    } else {
        ui_rect(u, p->x, p->y, p->w, p->h, u->bg);
        ui_rect_frame(u, p->x, p->y, p->w, p->h, u->border);
    }
    if (p->nlines == 0)
        return; /* an empty box still shows its chrome */
    if (p->title[0])
        ui_text_title(u, p->x + tx, p->y + ty, p->title, u->title_fg);
    {
        int rows = ui_console_visible_rows(p);
        int start = p->page;
        if (start > p->nlines - rows)
            start = p->nlines - rows;
        if (start < 0)
            start = 0;
        y = p->y + ty + (p->title[0] ? u->title_lh : 0);
        for (i = start; i < p->nlines && y + u->lh <= p->y + p->h - 1; i++) {
            ui_text(u, p->x + tx, y, ui_console_line(p, i),
                    style_color(u, ui_console_style(p, i)));
            y += u->lh;
        }
        if (start + rows < p->nlines || p->page > 0) {
            /* the pager: BUTN 2093 (up arrow) at (305,4) and the 14x35
             * MORE indicator at (305,18), which marks text below */
            if (u->chrome && u->chrome->page_down) {
                if (p->page > 0 && u->chrome->page_up)
                    uiart_blit(u, u->chrome->page_up,
                               p->x + u->chrome->page_up_x,
                               p->y + u->chrome->page_up_y, 0);
                if (start + rows < p->nlines)
                    uiart_blit(u, u->chrome->page_down,
                               p->x + u->chrome->page_down_x,
                               p->y + u->chrome->page_down_y, 0);
            } else {
                /* no recorded buttons: the vertical marker */
                int gw = u->lh > 1 ? u->lh - 1 : 3;
                int mx = p->x + p->w - gw - tx;
                int my = p->y + ty + (p->title[0] ? u->title_lh : 0);
                if (start + rows < p->nlines) {
                    ui_text_vertical(u, mx, my, "MORE", u->fg);
                    ui_arrow_down(u, mx + (gw - 5) / 2, p->y + p->h - 5, 5,
                                  u->fg);
                }
            }
        }
    }
}

static void render_top(ui *u, ui_panel *p)
{
    if (!p)
        return;
    /* a recorded-art panel (the portrait plaque) is drawn with index 0
     * transparent over the band; filling its rect would paint a solid block
     * behind the plaque's rounded corners */
    if ((p->kind == UI_PANEL_MENU ||
         (p->kind == UI_PANEL_INPUT && u->input &&
          u->input->kind == UI_INPUT_YESNO)) &&
        response_geometry(u)) {
        uiart_blit(u, u->chrome->window, p->x + u->chrome->window_x,
                   p->y + u->chrome->window_y, 0);
    } else if (!(p->kind == UI_PANEL_PICTURE && u->chrome &&
                 u->chrome->portrait) &&
               !(p->kind == UI_PANEL_STATUS && u->combat)) {
        /* the combat card is text-only: a filled 304x56 status panel over
         * the arena hid too much of the fight (and the hit animation) */
        ui_rect(u, p->x, p->y, p->w, p->h, u->bg);
        ui_rect_frame(u, p->x, p->y, p->w, p->h, u->border);
    }
    if (p->title[0])
        ui_text(u, p->x + 3, p->y + 2, p->title, u->title_fg);
    if (p->kind == UI_PANEL_MENU && u->menu) {
        ui_menu_render(u, u->menu);
    } else if (p->kind == UI_PANEL_INPUT && u->input) {
        if (u->input->kind == UI_INPUT_YESNO && response_geometry(u)) {
            int row;
            for (row = 0; row < 2; row++) {
                int y = p->y + 13 + row * 8;
                ui_text(u, p->x + 2, y, row == 0 ? "Yes" : "No", u->fg);
            }
        } else {
            ui_text(u, p->x + 3, p->y + 8, u->input->prompt, u->fg);
            if (u->input->kind == UI_INPUT_YESNO) {
                ui_text(u, p->x + 3, p->y + 8 + u->lh,
                        u->input->answer ? "  NO  [YES]" : "[NO]  YES  ",
                        u->fg);
            } else {
                int caret = p->x + 4 + ui_text_measure(u, u->input->text);
                ui_text(u, p->x + 3, p->y + 8 + u->lh, u->input->text,
                        u->fg);
                ui_text(u, caret, p->y + 8 + u->lh, "_", u->border);
            }
        }
    } else if (p->kind == UI_PANEL_PICTURE && u->picture) {
        ui_picture_render(u, u->picture);
    } else if (p->kind == UI_PANEL_REQUEST && u->request) {
        ui_request_render(u, u->request);
    } else if (p->kind == UI_PANEL_STATUS && u->combat) {
        ui_combat_render(u, u->combat);
    } else if (p->kind == UI_PANEL_STATUS && u->wait) {
        ui_wait_render(u, u->wait);
    } else if (p->kind == UI_PANEL_STATUS && u->transition) {
        ui_transition_render(u, u->transition);
    }
}

void ui_render(ui *u)
{
    ui_panel *top = ui_top(u);
    int i;
    if (!top)
        return;
    /* the dialogue console is the persistent page: draw it under any modal
     * panel so text stays readable while a menu/prompt is open */
    for (i = 0; i < u->depth; i++)
        if (u->panels[i].kind == UI_PANEL_CONSOLE && !u->panels[i].hidden)
            render_console(u, &u->panels[i]);
    if (top->kind == UI_PANEL_SIGNAL)
        render_console(u, top);
    else if (top->kind != UI_PANEL_CONSOLE)
        render_top(u, top);
    render_signal(u);
}
