/* engine/ui.h — minimal, palette-aware UI on the engine framebuffer.
 *
 * The UI is a stack of modal panels (console, menu, input, picture, status,
 * signal log). Panels are placeholders for real game screens: they render a
 * bordered box, a title and text, and leave interaction to the caller.
 *
 * Text uses the game's bitmap font (RESOURCE.GFF FONT, 6x9 glyphs) once
 * ui_set_font has been called; until then a built-in 3x5 placeholder font
 * (4 px advance, 6 px line) keeps the panels readable.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_UI_H
#define ENGINE_UI_H

#include <stddef.h>
#include <stdint.h>

#include "engine/font.h"
#include "engine/res.h"

#define UI_MAX_PANELS 8
#define UI_CONSOLE_MAX_LINES 64
#define UI_CONSOLE_MAX_COLS 96
#define UI_SIGNAL_MAX 256
#define UI_SIGNAL_TEXT_MAX 72
#define UI_MENU_MAX_ITEMS 24
#define UI_MENU_ITEM_LEN 48
#define UI_INPUT_MAX 32
#define UI_TEXT_ADVANCE 4
#define UI_TEXT_HEIGHT 6

/* Keys panels understand. */
enum {
    UI_KEY_NONE = 0,
    UI_KEY_UP,
    UI_KEY_DOWN,
    UI_KEY_HOME,
    UI_KEY_END,
    UI_KEY_ENTER,
    UI_KEY_ESC,
    UI_KEY_YES,
    UI_KEY_NO
};

/* Signal kinds for the call log (every VM/host call is recorded). */
enum {
    UI_SIGNAL_REQUEST = 1,
    UI_SIGNAL_QUERY,
    UI_SIGNAL_TEXT,
    UI_SIGNAL_MENU,
    UI_SIGNAL_INPUT,
    UI_SIGNAL_EFFECT,
    UI_SIGNAL_MEDIA,
    UI_SIGNAL_PICTURE,
    UI_SIGNAL_TRACE,
    UI_SIGNAL_UNKNOWN
};

typedef struct ui_signal {
    int kind;
    int code;
    long a0, a1, a2, a3;
    unsigned long pc;
    char text[UI_SIGNAL_TEXT_MAX];
} ui_signal;

typedef struct ui_signal_log {
    ui_signal entries[UI_SIGNAL_MAX];
    int count, head;
} ui_signal_log;

typedef enum {
    UI_PANEL_CONSOLE = 0,
    UI_PANEL_MENU,
    UI_PANEL_INPUT,
    UI_PANEL_PICTURE,
    UI_PANEL_STATUS,
    UI_PANEL_SIGNAL,
    UI_PANEL_REQUEST
} ui_panel_kind;

typedef struct ui_panel {
    ui_panel_kind kind;
    int x, y, w, h;
    char title[48];
    char lines[UI_CONSOLE_MAX_LINES][UI_CONSOLE_MAX_COLS + 1];
    uint16_t styles[UI_CONSOLE_MAX_LINES]; /* print style per line (0 = none) */
    int nlines; /* valid lines */
    int head;   /* oldest line index */
    int page;   /* console: first visible line (text paging) */
    int lh;     /* text line height this panel was laid out with */
    int tlh;    /* title line height (the heading font's) */
    int hidden; /* console: the text window is closed (CLOSE) */
} ui_panel;

/* Selectable list: title + up to UI_MENU_MAX_ITEMS entries. */
typedef struct ui_menu {
    char title[48];
    char items[UI_MENU_MAX_ITEMS][UI_MENU_ITEM_LEN];
    int count;
    int sel;    /* highlighted entry */
    int top;    /* first visible entry */
    int result; /* chosen index, -1 while open */
    int open;
    int rows;   /* entries visible at once (from the panel height) */
} ui_menu;

/* Input prompt: string, number, money, or a yes/no question. */
typedef enum {
    UI_INPUT_STRING = 0,
    UI_INPUT_NUMBER,
    UI_INPUT_MONEY,
    UI_INPUT_YESNO
} ui_input_kind;

typedef struct ui_input {
    char prompt[UI_CONSOLE_MAX_COLS + 1];
    char text[UI_INPUT_MAX + 1];
    int len;
    ui_input_kind kind;
    int answer; /* yes/no: 1 yes, 0 no */
    int result; /* 1 submitted, 0 pending, -1 cancelled */
    int open;
} ui_input;

/* Interface chrome: the recorded art a panel is drawn with, instead of the
 * bordered rectangle. The dialogue band is a stack of records, all verified
 * against capture/dsun_007.png:
 *   WIND 3007 (318x58 client) -> BMP 3007, the stone window with its beveled
 *   rounded outline, 320 wide (one frame column overlaps on each side);
 *   EBOX 4500 -> BMP 4002, the text-box face, at (58,6) on screen;
 *   BUTN 2090 -> BMP 12000/ICON 2090 (same art), the portrait plaque, at
 *   (8,6), with the 32x32 showpic face inset (8,7);
 *   BUTN 2093 -> ICON 2093, the up pager arrow, at (305,4); BUTN 2094 is
 *   the 14x35 MORE button at (305,18) and its art field points at ICON
 *   12100 (ICON 2094, the 14x14 down arrow, is another window's art).
 * The window/box/text offsets are panel-relative, the plaque is placed by the
 * picture panel in screen coordinates. All art may be NULL (primitives). */
typedef struct ui_chrome {
    const res_bitmap *window;
    const res_bitmap *box;
    const res_bitmap *portrait;
    const res_bitmap *page_up;
    const res_bitmap *page_down;
    const res_bitmap *response_up;
    const res_bitmap *response_down;
    int text_x, text_y;
    int box_x, box_y;
    int window_x, window_y;
    int portrait_x, portrait_y;
    int face_x, face_y;
    int page_up_x, page_up_y;
    int page_down_x, page_down_y;
} ui_chrome;

/* Picture card (showpic): the id plus a placeholder art block. */
typedef struct ui_picture {
    int id;   /* card id, -1 when nothing is shown */
    char caption[UI_MENU_ITEM_LEN];
    const res_bitmap *art; /* the picture itself, drawn inside the frame */
    int open;
} ui_picture;

/* Request screen placeholder: a titled card with detail lines, used for
 * rest/encounter/combat/shop/effect/transition/party/inventory until the
 * real screens exist. */
typedef struct ui_request {
    char title[48];
    char lines[UI_CONSOLE_MAX_LINES][UI_CONSOLE_MAX_COLS + 1];
    int nlines;
    int open;
} ui_request;

/* Transition card (tport): a labelled card shown while the screen changes. */
typedef struct ui_transition {
    char label[UI_CONSOLE_MAX_COLS + 1];
    int frames;
    int total;
    int open;
} ui_transition;

/* Countdown panel (wait). */
typedef struct ui_wait {
    char prompt[UI_MENU_ITEM_LEN];
    int frames; /* ticks remaining */
    int total;  /* ticks started with */
    int open;
} ui_wait;

/* Combat status panel: three lines (round/actor, HP, controls/result),
 * plus the active character's portrait and remaining action budget. */
typedef struct ui_combat {
    char line1[UI_CONSOLE_MAX_COLS + 1];
    char line2[UI_CONSOLE_MAX_COLS + 1];
    char line3[UI_CONSOLE_MAX_COLS + 1];
    char message[UI_CONSOLE_MAX_COLS + 1]; /* latest combat log line */
    const res_bitmap *figure; /* optional portrait: base figure art */
    int move_left, move_max;  /* walk actions remaining */
    int attack_left;          /* 1 while the attack action is unused */
    int open;
} ui_combat;

typedef struct ui {
    uint8_t *frame;
    int w, h, pitch;
    uint8_t fg, bg, border, title_fg;
    const gpl_font *font; /* body text font, NULL -> 3x5 placeholder */
    int lh;               /* body line height (font height + 1) */
    const gpl_font *title_font; /* headings/titles, NULL -> body font */
    int title_lh;
    ui_panel panels[UI_MAX_PANELS];
    int depth;
    ui_signal_log log;
    int show_log;
    ui_menu *menu;   /* menu panel content drawn by ui_render, may be NULL */
    ui_input *input; /* input prompt panel content, may be NULL */
    ui_wait *wait;   /* countdown panel content, may be NULL */
    ui_combat *combat; /* combat status panel content, may be NULL */
    ui_picture *picture; /* picture card content, may be NULL */
    ui_transition *transition; /* transition card content, may be NULL */
    ui_request *request;       /* request screen content, may be NULL */
    /* text rendering: the font at a rational scale, with the glyph's shade
     * tone and an optional 1 px outline (the game's boxed text look) */
    int scale_n, scale_d;
    /* Layout units per game pixel for the Clay/display-list UI. 1 keeps the
     * old game-pixel grid; 2 gives the shell half-pixel (then quarter-pixel)
     * positions and sizes. Art and bitmap-font metrics stay in game pixels
     * and are multiplied by this when drawn. */
    int ui_zoom;
    /* Widescreen shell: origin of the 1:1 VM overlay cells inside the UI
     * canvas, in canvas game pixels. The VM builders add it before emitting
     * commands; 0 keeps the legacy 320x200 frame. */
    int view_x, view_y;
    /* The visible world rect in the canvas (game cells). The chrome plates
     * the margins around it; its size can differ from the game frame when the
     * world is displayed at a non-square pixel aspect. 0 keeps the view
     * rect's size. */
    int world_x, world_y, world_w, world_h;
    uint8_t text_shade;
    uint8_t text_outline;
    /* optional clip window in framebuffer pixels: every primitive is
     * intersected with it while clip_on is set. Used by the widget display
     * list (Clay scissor commands) and by scrolling lists. */
    int clip_on, clip_x, clip_y, clip_w, clip_h;
    const ui_chrome *chrome; /* recorded interface art, may be NULL */
    /* print style -> text colour, as the scripts' style operands are mapped
     * onto this palette (see ui_set_style_color) */
    struct {
        unsigned style;
        uint8_t color;
    } style_color[8];
    int nstyle_color;
} ui;

#define UI_TEXT_NO_OUTLINE 0xFF

/* Bind the UI to an 8-bit indexed framebuffer. */
void ui_init(ui *u, uint8_t *frame, int w, int h, int pitch);

/* Attach the game's bitmap font (RESOURCE.GFF FONT). The font must outlive
 * the ui. Passing NULL returns to the 3x5 placeholder. */
void ui_set_font(ui *u, const gpl_font *f);

/* Draw the panels with the recorded interface art (RESOURCE.GFF BMP via
 * uiart). The chrome must outlive the ui; NULL returns to bordered boxes. */
void ui_set_chrome(ui *u, const ui_chrome *c);

/* Set the heading font used for panel titles and large labels. It is drawn at
 * 1:1 (the typefaces are designed for it); NULL falls back to the body font. */
void ui_set_title_font(ui *u, const gpl_font *f);

/* Height of a heading line, and a heading draw call. */
int ui_title_height(const ui *u);
void ui_text_title(ui *u, int x, int y, const char *s, uint8_t fg);

/* Draw the font at num/den of its natural size (e.g. 2/3 for the dialogue
 * text, which the original engine renders at about 4x6 px). Scale 1/1 is the
 * default; ui_line_height follows the scale. */
void ui_set_text_scale(ui *u, int num, int den);

/* Outline colour drawn around every glyph pixel, and the colour the font's
 * shade tone (source 0x14) maps to. Pass UI_TEXT_NO_OUTLINE to switch the
 * outline off. */
void ui_set_text_outline(ui *u, uint8_t outline, uint8_t shade);

/* Text metrics in use: line height (scaled font height + 1) and the pixel
 * width of a string, both in the font currently attached. */
int ui_line_height(const ui *u);
int ui_text_measure(const ui *u, const char *s);

/* Clip window for all following primitives. Coordinates are framebuffer
 * pixels; the rect is intersected with the frame. ui_reset_clip restores the
 * full frame. Nested clipping is not supported (callers keep a stack). */
void ui_set_clip(ui *u, int x, int y, int w, int h);
void ui_reset_clip(ui *u);

/* Drawing primitives (clipped to the frame). */
void ui_clear(ui *u, uint8_t color);
void ui_rect(ui *u, int x, int y, int w, int h, uint8_t color);
void ui_rect_frame(ui *u, int x, int y, int w, int h, uint8_t color);
void ui_text(ui *u, int x, int y, const char *s, uint8_t fg);
int ui_text_width(const char *s); /* placeholder-font width, no ui needed */

/* Text rotated 90 degrees clockwise, one glyph under the next, so the word
 * reads downward with each glyph's top facing right. This is how the game
 * marks more dialogue (a vertical "more" on the right edge of the text box). */
void ui_text_vertical(ui *u, int x, int y, const char *s, uint8_t fg);

/* A small filled downward arrow, `w` px wide (odd), for the same marker. */
void ui_arrow_down(ui *u, int x, int y, int w, uint8_t color);

/* Panel stack. Returns NULL when full. */
ui_panel *ui_push(ui *u, ui_panel_kind kind, int x, int y, int w, int h,
                  const char *title);
void ui_pop(ui *u);
ui_panel *ui_top(ui *u);
int ui_depth(const ui *u);

/* Console content; `ui_console_line` returns 0 = oldest.
 * `ui_console_add_styled` remembers the script's print style with the line;
 * `ui_console_style` reads it back (0 when the line carried none). */
void ui_console_add(ui_panel *p, const char *line);
void ui_console_add_styled(ui_panel *p, const char *line, unsigned style);
unsigned ui_console_style(const ui_panel *p, int i);

/* Map a print style onto a palette colour for console text. Styles without a
 * mapping draw in the normal text colour. */
void ui_set_style_color(ui *u, unsigned style, uint8_t color);
void ui_console_clear(ui_panel *p);
int ui_console_lines(const ui_panel *p);
const char *ui_console_line(const ui_panel *p, int i);

/* Text paging: rows visible at once, whether lines remain below the window,
 * and a one-page advance (returns 1 when it moved). */
int ui_console_visible_rows(const ui_panel *p);
int ui_console_more(const ui_panel *p);
int ui_console_advance(ui_panel *p);

/* Signal log: every VM/host call is recorded here (ring buffer).
 * `ui_signal_at` returns 0 = oldest. */
void ui_signal_add(ui *u, int kind, int code, long a0, long a1, long a2,
                   long a3, const char *text);
void ui_signal_clear(ui *u);
int ui_signal_count(const ui *u);
const ui_signal *ui_signal_at(const ui *u, int i);
void ui_signal_toggle(ui *u);
int ui_signal_visible(const ui *u);

/* Render the top panel (or the stack's topmost console) to the framebuffer. */
void ui_render(ui *u);

/* Menu panel: title + up to UI_MENU_MAX_ITEMS entries, keyboard selection.
 * ui_menu_open pushes a menu panel and fills the menu; returns the number of
 * entries taken (0 when the stack is full or there are no labels).
 * ui_menu_key returns 1 once an entry is chosen (result >= 0) or the menu is
 * cancelled (result -1), 0 while it stays open. */
int ui_menu_open(ui *u, ui_menu *m, const char *title, const char *const *labels,
                 int n);
void ui_menu_close(ui *u, ui_menu *m);
int ui_menu_key(ui_menu *m, int key);
int ui_menu_click(ui *u, ui_menu *m, int x, int y);
void ui_menu_render(ui *u, const ui_menu *m);

/* Input prompt panel. ui_input_open pushes the panel and clears the buffer;
 * number/money accept digits only, string accepts printable text, yes/no
 * selects between NO and YES. ui_input_key / ui_input_char return 1 once the
 * prompt is finished (result 1 submitted, -1 cancelled); ui_input_submit
 * supplies a value directly (scripted input). */
int ui_input_open(ui *u, ui_input *in, ui_input_kind kind, const char *prompt);
void ui_input_close(ui *u, ui_input *in);
int ui_input_key(ui_input *in, int key);
int ui_input_click(ui *u, ui_input *in, int x, int y);
int ui_input_char(ui_input *in, int ch);
int ui_input_submit(ui_input *in, const char *text);
const char *ui_input_text(const ui_input *in);

/* Picture card panel for showpic: id plus a placeholder art block.
 * ui_picture_open with id < 0 clears the card. */
int ui_picture_open(ui *u, ui_picture *p, int id, const char *caption);
void ui_picture_close(ui *u, ui_picture *p);
void ui_picture_render(ui *u, const ui_picture *p);

/* Request screen placeholder: title plus up to UI_CONSOLE_MAX_LINES lines.
 * ui_request_show opens the card, ui_request_hide closes it. */
int ui_request_show(ui *u, ui_request *r, const char *title,
                    const char *const *lines, int n);
void ui_request_hide(ui *u, ui_request *r);
void ui_request_render(ui *u, const ui_request *r);

/* Transition card for tport: label plus a fade/progress bar, ticked down.
 * ui_transition_tick returns 1 when it has run its course. */
int ui_transition_open(ui *u, ui_transition *t, const char *label, int frames);
void ui_transition_close(ui *u, ui_transition *t);
int ui_transition_tick(ui_transition *t);
int ui_transition_done(const ui_transition *t);
void ui_transition_render(ui *u, const ui_transition *t);

/* Countdown panel for wait. ui_wait_tick decrements and returns 1 at zero. */
int ui_wait_open(ui *u, ui_wait *w, const char *prompt, int frames);
void ui_wait_close(ui *u, ui_wait *w);
int ui_wait_tick(ui_wait *w);
int ui_wait_done(const ui_wait *w);
void ui_wait_render(ui *u, const ui_wait *w);

/* Combat status panel: three text lines plus the latest log line in a
 * STATUS card. It is the only combat window: the dialogue band closes on
 * CLOSE and reopens with the next speech. */
int ui_combat_open(ui *u, ui_combat *c, const char *title);
void ui_combat_set(ui_combat *c, const char *line1, const char *line2,
                   const char *line3);
void ui_combat_set_message(ui_combat *c, const char *msg);
void ui_combat_close(ui *u, ui_combat *c);
void ui_combat_render(ui *u, const ui_combat *c);

#endif
