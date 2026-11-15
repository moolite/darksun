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

int ui_input_open(ui *u, ui_input *in, ui_input_kind kind, const char *prompt)
{
    ui_panel *p;
    memset(in, 0, sizeof(*in));
    in->kind = kind;
    in->result = 0;
    if (prompt) {
        strncpy(in->prompt, prompt, sizeof(in->prompt) - 1);
        in->prompt[sizeof(in->prompt) - 1] = '\0';
    }
    p = ui_push(u, UI_PANEL_INPUT, 8, u->h - 48, u->w - 16, 40,
                kind == UI_INPUT_YESNO ? "CONFIRM" : "INPUT");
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
    for (i = 0; i < r->nlines && y + 5 < panel->y + panel->h; i++) {
        ui_text(u, panel->x + 3, y, r->lines[i], u->fg);
        y += UI_TEXT_HEIGHT;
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
    ui_text(u, panel->x + 3, panel->y + 12, bar, u->border);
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
    ui_text(u, p->x + 3, p->y + 10, bar, u->border);
}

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
    panel = ui_push(u, UI_PANEL_PICTURE, 8, 8, u->w - 16, u->h - 16,
                    "PICTURE");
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
    /* placeholder art: a filled block with a diagonal hatch */
    w = panel->w - 12;
    h = panel->h - 34;
    if (h > 96)
        h = 96;
    x = panel->x + 6;
    y = panel->y + 10;
    if (w > 0 && h > 0) {
        ui_rect_frame(u, x, y, w, h, u->border);
        for (j = 0; j < h; j += 4)
            for (i = 0; i < w; i += 4)
                ui_rect(u, x + i + (j / 4) % 4, y + j, 2, 2, u->border);
    }
    snprintf(label, sizeof(label), "#%d%s%s", p->id,
             p->caption[0] ? " " : "", p->caption);
    ui_text(u, x, y + h + 4, label, u->fg);
}

static int menu_rows(const ui_panel *p)
{
    int rows = (p->h - 12) / 8; /* 5 px glyph + 3 px gap */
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
    p = ui_push(u, UI_PANEL_MENU, 8, 8, u->w - 16, u->h - 16,
                m->title[0] ? m->title : "MENU");
    if (!p)
        return 0;
    m->open = 1;
    m->rows = menu_rows(p);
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

void ui_menu_render(ui *u, const ui_menu *m)
{
    ui_panel *p = ui_top(u);
    int rows, i, y;
    if (!p || p->kind != UI_PANEL_MENU || !m)
        return;
    rows = menu_rows(p);
    ((ui_menu *)m)->rows = rows; /* keep the key handler in step */
    if (m->count <= 0)
        return;
    y = p->y + 10;
    for (i = m->top; i < m->count && i < m->top + rows; i++) {
        if (i == m->sel) {
            ui_rect(u, p->x + 2, y - 1, p->w - 4, 7, u->border);
            ui_text(u, p->x + 4, y, m->items[i], u->bg);
        } else {
            ui_text(u, p->x + 4, y, m->items[i], u->fg);
        }
        y += 8;
    }
}

void ui_render(ui *u)
{
    ui_panel *p = ui_top(u);
    int i, y;
    if (!p)
        return;
    /* an empty console is not drawn, so the world stays visible until a
     * script prints something */
    if (p->kind == UI_PANEL_CONSOLE && p->nlines == 0) {
        render_signal(u);
        return;
    }
    ui_rect(u, p->x, p->y, p->w, p->h, u->bg);
    ui_rect_frame(u, p->x, p->y, p->w, p->h, u->border);
    if (p->title[0])
        ui_text(u, p->x + 3, p->y + 2, p->title, u->title_fg);
    if (p->kind == UI_PANEL_MENU && u->menu) {
        ui_menu_render(u, u->menu);
    } else if (p->kind == UI_PANEL_INPUT && u->input) {
        ui_text(u, p->x + 3, p->y + 8, u->input->prompt, u->fg);
        if (u->input->kind == UI_INPUT_YESNO) {
            ui_text(u, p->x + 3, p->y + 16,
                    u->input->answer ? "  NO  [YES]" : "[NO]  YES  ", u->fg);
        } else {
            ui_text(u, p->x + 3, p->y + 16, u->input->text, u->fg);
            ui_text(u, p->x + 4 + ui_text_width(u->input->text), p->y + 16,
                    "_", u->border);
        }
    } else if (p->kind == UI_PANEL_PICTURE && u->picture) {
        ui_picture_render(u, u->picture);
    } else if (p->kind == UI_PANEL_REQUEST && u->request) {
        ui_request_render(u, u->request);
    } else if (p->kind == UI_PANEL_STATUS && u->wait) {
        ui_wait_render(u, u->wait);
    } else if (p->kind == UI_PANEL_STATUS && u->transition) {
        ui_transition_render(u, u->transition);
    } else if (p->kind == UI_PANEL_CONSOLE || p->kind == UI_PANEL_SIGNAL) {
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
