/* engine/gplui.h — bridge from GPL text opcodes to the UI console panel.
 *
 * The GPL text surface is split between LOG (0x2C) and print string (0x4F),
 * which append without a newline, print number (0x50), and printnl (0x51),
 * which terminates the line. The scripts split a speech into ~60-byte
 * fragments, so the engine joins them and wraps to the panel width; printnl
 * is the script's own paragraph break (an empty one keeps a blank line), and
 * print string carries a style operand that colours the line. The bridge accumulates them into whole console
 * lines, wraps at the panel width, and mirrors every call into the signal
 * log so nothing is dropped silently.
 */
#ifndef ENGINE_GPLUI_H
#define ENGINE_GPLUI_H

#include "engine/gplvm.h"
#include "engine/ui.h"

typedef struct gpl_ui {
    ui *u;
    gpl_vm *vm;
    ui_panel *console; /* panel receiving the text, may be shared */
    char line[UI_CONSOLE_MAX_COLS + 1];
    size_t len;
    long style; /* print style of the current line (0 when the script gave none) */
    int page_break; /* the next flushed line starts a new console page */
    int text_entry_lines; /* console height when the current text call began */
    int gate_auto;  /* headless: the dialogue gate never stops the VM */
    int installed;
    /* menu (0x48): opened by the VM callback, driven by the app */
    ui_menu menu;
    int menu_pending;
    /* input (0x42..0x44): deferred, the value is supplied by the app */
    ui_input input;
    int input_pending;
    /* getyn (0x38) and wait (0x62) placeholders */
    ui_input yn;
    int yn_pending;
    ui_wait wait;
    /* picture (0x54/0x2A) */
    ui_picture picture;
    /* media: sound (0x5D), tport (0x5E), music (0x5F) */
    ui_transition transition;
    int travel_pending;
    int32_t travel_region, travel_x, travel_y;
    int sound, music; /* last ids, -1 when none */
    char media_status[UI_CONSOLE_MAX_COLS + 1];
    /* request screens (rest/encounter/combat/shop/effect/party/inventory) */
    ui_request request;
    int effects_installed;
} gpl_ui;

/* Bind a UI and a VM. Creates a full-frame console panel when the UI has
 * no panel yet, then installs the text callback. Returns the console panel
 * (NULL when the panel stack is full). */
ui_panel *gpl_ui_attach(gpl_ui *b, ui *u, gpl_vm *vm);

/* Uninstall the callback and flush any pending partial line. */
void gpl_ui_detach(gpl_ui *b);

/* Console operations honouring the pending line. */
void gpl_ui_write(gpl_ui *b, const char *text); /* append, splits on \n */
void gpl_ui_newline(gpl_ui *b);
/* Emit the pending wrapped remainder without adding a line break — call
 * when a script yields, so the box never shows a half-written line (the
 * original's box always holds complete lines). */
void gpl_ui_flush(gpl_ui *b);
void gpl_ui_clear(gpl_ui *b);

/* Partial line not yet terminated by printnl. */
const char *gpl_ui_pending(const gpl_ui *b);

/* Headless drivers: the dialogue gate never stops the VM (text streams
 * through, no page beats). Live sessions leave it off. */
void gpl_ui_set_gate_auto(gpl_ui *b, int auto_mode);

/* Text paging for the dialogue console: more reports lines below the
 * visible page; advance scrolls one page and returns 1 when it moved. */
int gpl_ui_console_more(const gpl_ui *b);
int gpl_ui_console_advance(gpl_ui *b);

/* Menu panel. The VM callback opens the panel and returns -1 (the VM keeps
 * running with its default choice); the app drives selection and reads the
 * result here. gpl_ui_menu_pending is 1 while a menu waits for input.
 * gpl_ui_menu_key returns 1 once the menu is finished, 0 while it stays
 * open; gpl_ui_menu_result is the chosen index or -1 when cancelled. */
int gpl_ui_menu_pending(const gpl_ui *b);
int gpl_ui_menu_key(gpl_ui *b, int key);
int gpl_ui_menu_click(gpl_ui *b, int x, int y);
int gpl_ui_menu_result(const gpl_ui *b);

/* Input prompt (0x42 string, 0x43 number, 0x44 money). The VM callback
 * opens the panel and returns 0, leaving the destination sink pending in the
 * VM; the app feeds keys with gpl_ui_input_key/char or a whole value with
 * gpl_ui_input_submit, which writes the sink through gpl_vm_supply_input.
 * Returns 1 once the prompt is finished, 0 while it is open. */
int gpl_ui_input_pending(const gpl_ui *b);
int gpl_ui_input_key(gpl_ui *b, int key);
int gpl_ui_input_char(gpl_ui *b, int ch);
int gpl_ui_input_submit(gpl_ui *b, const char *text);
const char *gpl_ui_input_text(const gpl_ui *b);

/* getyn (0x38) and wait (0x62). The effects callback opens a yes/no panel
 * and a countdown; both are placeholders that record the call and let the
 * app answer or tick. gpl_ui_yn_key returns 1 when answered (answer 1/0). */
int gpl_ui_yn_pending(const gpl_ui *b);
int gpl_ui_yn_key(gpl_ui *b, int key);
int gpl_ui_yn_click(gpl_ui *b, int x, int y);
int gpl_ui_yn_answer(const gpl_ui *b);
int gpl_ui_wait_pending(const gpl_ui *b);
int gpl_ui_wait_tick(gpl_ui *b);

/* Picture card (showpic 0x54 / clearpic 0x2A). The VM callback opens or
 * clears the card; gpl_ui_picture_id is -1 when nothing is shown. */
int gpl_ui_picture_id(const gpl_ui *b);
int gpl_ui_picture_pending(const gpl_ui *b);

/* Media stubs: sound/music only update a status line (and the log); tport
 * opens a transition card. gpl_ui_media_status is the last status text,
 * gpl_ui_media_sound/music the last ids (-1 when unset). */
const char *gpl_ui_media_status(const gpl_ui *b);
int gpl_ui_media_sound(const gpl_ui *b);
int gpl_ui_media_music(const gpl_ui *b);
int gpl_ui_transition_pending(const gpl_ui *b);
int gpl_ui_transition_tick(gpl_ui *b);
int gpl_ui_take_travel(gpl_ui *b, int32_t *region, int32_t *x, int32_t *y);

/* Request screen placeholders. gpl_ui_request_show opens a card titled with
 * the screen kind ("REST", "SHOP", ...), lists the code and arguments, and
 * records a REQUEST signal. Effect-produced screens (shop, fight, damage,
 * award, give/drop/take, rolls) open the same card from the effects callback.
 * gpl_ui_request_hide closes it; pending reports whether one is open. */
/* Game ids for the request routing table. */
enum { GPL_UI_GAME_DS1 = 1, GPL_UI_GAME_DS2 = 2 };

/* What a request code does in the UI: a screen name, or NULL when the arm is
 * native (no screen of its own). Codes outside the documented range (DS1
 * 1..20, DS2 1..53) are unknown. */
const char *gpl_ui_request_screen(int game, int code);
int gpl_ui_request_known(int game, int code);

/* Route a request code: opens its screen (return 1), records a native call
 * without a screen (0), or opens the UNKNOWN card and logs it (-1). */
int gpl_ui_request_show_code(gpl_ui *b, int game, int code, int32_t object,
                             long a2, long a3);

int gpl_ui_request_show(gpl_ui *b, const char *kind, int code, long a0,
                        long a1, long a2, long a3);
void gpl_ui_request_hide(gpl_ui *b);
/* Dismiss every stacked request screen (headless drivers). */
void gpl_ui_request_dismiss_all(gpl_ui *b);
int gpl_ui_request_pending(const gpl_ui *b);
const char *gpl_ui_request_title(const gpl_ui *b);

#endif
