/* engine/src/ui/ui.c — placeholder UI: panels, text, console buffer.
 *
 * The font is a 3x5 placeholder (4 px advance, 6 px line). Replace it with
 * the game's bitmap font once the RESOURCE font chunk is wired.
 */
#include "engine/ui.h"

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
    u->frame[(size_t)y * (size_t)u->pitch + (size_t)x] = c;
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

void ui_text(ui *u, int x, int y, const char *s, uint8_t fg)
{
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
}

void ui_console_add(ui_panel *p, const char *line)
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
    rows = (h - 12) / UI_TEXT_HEIGHT;
    start = u->log.count > rows ? u->log.count - rows : 0;
    yy = y + 10;
    for (i = start; i < u->log.count && yy + 5 < y + h; i++) {
        ui_text(u, x + 3, yy, ui_signal_at(u, i)->text, u->fg);
        yy += UI_TEXT_HEIGHT;
    }
}

void ui_render(ui *u)
{
    ui_panel *p = ui_top(u);
    int i, y;
    if (!p)
        return;
    ui_rect(u, p->x, p->y, p->w, p->h, u->bg);
    ui_rect_frame(u, p->x, p->y, p->w, p->h, u->border);
    if (p->title[0])
        ui_text(u, p->x + 3, p->y + 2, p->title, u->title_fg);
    if (p->kind == UI_PANEL_CONSOLE || p->kind == UI_PANEL_SIGNAL) {
        int rows = (p->h - 12) / UI_TEXT_HEIGHT;
        int start = p->nlines > rows ? p->nlines - rows : 0;
        y = p->y + 10;
        for (i = start; i < p->nlines && y + 5 < p->y + p->h; i++) {
            ui_text(u, p->x + 3, y, ui_console_line(p, i), u->fg);
            y += UI_TEXT_HEIGHT;
        }
    }
    render_signal(u);
}
