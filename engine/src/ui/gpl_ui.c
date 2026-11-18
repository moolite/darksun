/* engine/src/ui/gpl_ui.c — GPL text opcodes into the console panel. */
#include "engine/gplui.h"

#include <stdio.h>
#include <string.h>

/* Emit the accumulated line to the console panel. */
static void flush_line(gpl_ui *b)
{
    b->line[b->len] = '\0';
    if (b->console) {
        if (b->page_break) {
            /* a new speech replaces the box: the game shows one speech at a
             * time, from its first line, with the "more" marker paging
             * through it (captures dsun_007/011/012: the band holds exactly
             * the current speech, empty below) — not a scrolling console.
             * The clear precedes the add so the speech's first line lands
             * in the fresh box. */
            ui_console_clear(b->console);
            b->page_break = 0;
        }
        ui_console_add_styled(b->console, b->line, (unsigned)b->style);
    }
    b->len = 0;
    b->line[0] = '\0';
    b->style = 0;
}

void gpl_ui_newline(gpl_ui *b)
{
    flush_line(b);
}

void gpl_ui_flush(gpl_ui *b)
{
    if (b->len)
        flush_line(b);
}

/* Wrap to the console's text width once the real font is attached: the
 * band's text runs from its recorded inset to just before the pager
 * column. Without a font the 96-column limit is the only wrap. */
static int width_full(const gpl_ui *b, unsigned char c)
{
    char probe[UI_CONSOLE_MAX_COLS + 2];
    int inset, limit;
    if (!b->console || !b->u || !b->u->font)
        return 0;
    inset = b->u->chrome ? b->u->chrome->text_x : 3;
    /* the pager column (BUTN 2093/2094 at the right edge) stays clear */
    limit = b->console->w - inset - 16;
    if (limit <= 0)
        return 0;
    memcpy(probe, b->line, b->len);
    probe[b->len] = (char)c;
    probe[b->len + 1] = '\0';
    return ui_text_measure(b->u, probe) > limit;
}

/* Break the pending line at its last space, so wrapped dialogue reads as
 * words rather than split letters. Without a space it is a hard break. */
static void wrap_at_space(gpl_ui *b)
{
    char rest[UI_CONSOLE_MAX_COLS + 1];
    size_t n = 0;
    int i = (int)b->len - 1;
    while (i > 0 && b->line[i] != ' ')
        i--;
    if (i > 0) {
        n = b->len - (size_t)i - 1;
        memcpy(rest, b->line + i + 1, n);
        rest[n] = '\0';
        b->len = (size_t)i;
    }
    flush_line(b);
    if (n) {
        memcpy(b->line, rest, n);
        b->len = n;
        b->line[n] = '\0';
    }
}

void gpl_ui_write(gpl_ui *b, const char *text)
{
    if (!text)
        return;
    for (; *text; text++) {
        unsigned char c = (unsigned char)*text;
        if (c == '\n' || c == '\r') {
            flush_line(b);
            continue;
        }
        if (width_full(b, c))
            wrap_at_space(b); /* wrap at a word break */
        else if (b->len >= UI_CONSOLE_MAX_COLS)
            flush_line(b); /* wrap long text instead of truncating */
        b->line[b->len++] = (char)c;
    }
}

/* Style bytes (print string / print number take a leading style operand)
 * are not text; control characters are dropped here. */
static void write_filtered(gpl_ui *b, const char *text)
{
    char clean[UI_CONSOLE_MAX_COLS + 1];
    size_t n = 0;
    for (; text && *text && n < sizeof(clean) - 1; text++) {
        unsigned char c = (unsigned char)*text;
        if (c == '\n' || c == '\r' || (c >= 32 && c < 127))
            clean[n++] = (char)c;
    }
    clean[n] = '\0';
    gpl_ui_write(b, clean);
}

void gpl_ui_clear(gpl_ui *b)
{
    b->len = 0;
    b->line[0] = '\0';
    b->style = 0;
    if (b->console)
        ui_console_clear(b->console);
}

const char *gpl_ui_pending(const gpl_ui *b)
{
    return b->line;
}

int gpl_ui_console_more(const gpl_ui *b)
{
    if (!b || !b->console)
        return 0;
    return ui_console_more(b->console);
}

int gpl_ui_console_advance(gpl_ui *b)
{
    if (!b || !b->console)
        return 0;
    if (b->vm && gpl_vm_page_pending(b->vm)) {
        /* the gate holds the script: this key is the reader's beat — turn
         * the page when the marker shows, then let the script continue */
        ui_console_advance(b->console);
        gpl_vm_supply_page(b->vm);
        return 1;
    }

    return ui_console_advance(b->console);
}

/* The dialogue gate: stop on a full page (the "more" state — only when
 * this very instruction landed a line, and it sits below the fold; a
 * mid-line fragment must not hold the script) and on showpic while a
 * speech is up (the reader dismisses it; the next print opens the fresh
 * box). gate_auto streams through for headless drivers. */
static int gate_cb(void *ud, unsigned reason, long pc)
{
    gpl_ui *b = ud;
    (void)pc;
    if (!b->console || b->gate_auto)
        return 0;
    if (reason == GPL_GATE_END) {
        gpl_ui_flush(b);
        return ui_console_lines(b->console) > 0;
    }
    if (reason == GPL_GATE_SPEECH)
        return ui_console_lines(b->console) > 0;
    if (ui_console_lines(b->console) <= b->text_entry_lines)
        return 0; /* nothing landed during this instruction */
    return b->console->page + ui_console_visible_rows(b->console) <=
           ui_console_lines(b->console);
}

void gpl_ui_set_gate_auto(gpl_ui *b, int auto_mode)
{
    b->gate_auto = auto_mode;
}

static int text_cb(void *ud, unsigned opcode, long style, const char *text,
                   long pc)
{
    gpl_ui *b = ud;
    b->text_entry_lines = b->console ? ui_console_lines(b->console) : 0;
    switch (opcode) {
    case 0x51: /* printnl: the script's own line/paragraph break */
        gpl_ui_newline(b);
        break;
    case 0x50: /* print number */
    case 0x2C: /* log */
        b->style = style; /* the line carries the style of its text */
        write_filtered(b, text);
        break;
    case 0x4F: /* print string */
        if (strcmp(text, "END") == 0 || strcmp(text, "CLOSE") == 0)
            break;
        b->style = style; /* the line carries the style of its text */
        write_filtered(b, text);
        break;
    default:
        /* 0x48 is the menu title, routed to the menu panel, not the
         * console. Other producers are logged but not printed. */
        break;
    }
    if (b->u)
        ui_signal_add(b->u, UI_SIGNAL_TEXT, (int)opcode, style, 0, 0, pc,
                      text);
    return 0;
}

static int menu_cb(void *ud, const char *title, const char *const *labels,
                    int n, long pc)
{
    gpl_ui *b = ud;
    if (!b->u)
        return -1;
    ui_menu_open(b->u, &b->menu, title, labels, n);
    b->menu_pending = 1;
    ui_signal_add(b->u, UI_SIGNAL_MENU, n, n, 0, 0, pc, title);
    /* stop the run: the app drives the panel and resumes the VM with the
     * chosen index through gpl_vm_supply_menu */
    return GPL_VM_MENU_SUSPEND;
}

static int input_cb(void *ud, unsigned opcode, char *out, size_t cap,
                    long pc)
{
    gpl_ui *b = ud;
    ui_input_kind kind = UI_INPUT_STRING;
    (void)out;
    (void)cap; /* the value is supplied later through gpl_vm_supply_input */
    if (!b->u)
        return 0;
    if (opcode == 0x43)
        kind = UI_INPUT_NUMBER;
    else if (opcode == 0x44)
        kind = UI_INPUT_MONEY;
    ui_input_open(b->u, &b->input, kind, opcode == 0x42   ? "ENTER TEXT"
                                             : opcode == 0x43 ? "ENTER NUMBER"
                                                              : "ENTER MONEY");
    b->input_pending = 1;
    ui_signal_add(b->u, UI_SIGNAL_INPUT, (int)opcode, (long)opcode, 0, 0, pc,
                  kind == UI_INPUT_STRING  ? "input string"
                  : kind == UI_INPUT_NUMBER ? "input number"
                                            : "input money");
    return 0; /* deferred: the app supplies the value */
}

/* Effects: everything not owned by a dedicated hook is recorded in the
 * signal log and left to the caller. getyn/wait have their own hooks. */
/* Effect opcodes that own a placeholder screen (the architecture table). */
static const char *effect_screen(unsigned opcode)
{
    switch (opcode) {
    case 0x24: /* shop */
        return "SHOP";
    case 0x35: /* fight */
        return "COMBAT";
    case 0x2D: /* damage */
    case 0x0B: /* p damage */
    case 0x21: /* award */
    case 0x58: /* skillroll */
    case 0x59: /* statroll */
        return "EFFECT";
    case 0x39: /* give */
    case 0x2F: /* drop */
    case 0x5C: /* take */
        return "INVENTORY";
    default:
        return NULL;
    }
}

/* Which request codes own a screen. Everything else inside the documented
 * range is a native arm (no screen of its own); codes outside the range are
 * unknown and get the UNKNOWN card, so nothing is silently dropped. */
static const struct {
    int game, code;
    const char *screen;
} REQUEST_SCREENS[] = {
    /* DS1 (codes 1..20): rest, encounter, party, combat, effect/fade. */
    {GPL_UI_GAME_DS1, 1, "REST"},
    {GPL_UI_GAME_DS1, 4, "REST"},
    {GPL_UI_GAME_DS1, 6, "EFFECT"},
    {GPL_UI_GAME_DS1, 8, "ENCOUNTER"},
    {GPL_UI_GAME_DS1, 19, "COMBAT"},
    /* DS2 (codes 1..53): rest, encounter, combat, party, inventory,
     * send/elevator move the party (transition). */
    {GPL_UI_GAME_DS2, 1, "REST"},
    {GPL_UI_GAME_DS2, 4, "REST"},
    {GPL_UI_GAME_DS2, 6, "COMBAT"},
    {GPL_UI_GAME_DS2, 8, "ENCOUNTER"},
    {GPL_UI_GAME_DS2, 20, "PARTY"},
    {GPL_UI_GAME_DS2, 37, "TRANSITION"},
    {GPL_UI_GAME_DS2, 39, "TRANSITION"},
    {GPL_UI_GAME_DS2, 49, "INVENTORY"}
};

static int request_limit(int game)
{
    if (game == GPL_UI_GAME_DS1)
        return 20;
    if (game == GPL_UI_GAME_DS2)
        return 53;
    return 0;
}

int gpl_ui_request_known(int game, int code)
{
    return code >= 1 && code <= request_limit(game);
}

const char *gpl_ui_request_screen(int game, int code)
{
    size_t i;
    for (i = 0; i < sizeof(REQUEST_SCREENS) / sizeof(REQUEST_SCREENS[0]); i++)
        if (REQUEST_SCREENS[i].game == game && REQUEST_SCREENS[i].code == code)
            return REQUEST_SCREENS[i].screen;
    return NULL;
}

int gpl_ui_request_show_code(gpl_ui *b, int game, int code, int32_t object,
                             long a2, long a3)
{
    const char *screen;
    if (!b->u)
        return 0;
    if (!gpl_ui_request_known(game, code)) {
        char title[32];
        snprintf(title, sizeof(title), "UNKNOWN DS%d", game);
        gpl_ui_request_show(b, title, code, object, a2, a3, 0);
        if (ui_signal_count(b->u) > 0) {
            /* re-label the just-recorded entry as unknown */
            ui_signal *last = (ui_signal *)ui_signal_at(
                b->u, ui_signal_count(b->u) - 1);
            last->kind = UI_SIGNAL_UNKNOWN;
            snprintf(last->text, sizeof(last->text), "unknown request %d",
                     code);
        }
        return -1;
    }
    screen = gpl_ui_request_screen(game, code);
    if (screen)
        return gpl_ui_request_show(b, screen, code, object, a2, a3, 0);
    /* native arm: no screen, but the call is still recorded */
    ui_signal_add(b->u, UI_SIGNAL_REQUEST, code, object, a2, a3, 0,
                  "native arm");
    return 0;
}

int gpl_ui_request_show(gpl_ui *b, const char *kind, int code, long a0,
                        long a1, long a2, long a3)
{
    const char *lines[UI_CONSOLE_MAX_LINES];
    char buf[4][UI_CONSOLE_MAX_COLS + 1];
    int n = 0;
    if (!b->u)
        return 0;
    snprintf(buf[0], sizeof(buf[0]), "CODE %d", code);
    snprintf(buf[1], sizeof(buf[1]), "OBJ %ld", a0);
    snprintf(buf[2], sizeof(buf[2]), "ARG %ld %ld %ld", a1, a2, a3);
    lines[n++] = buf[0];
    lines[n++] = buf[1];
    lines[n++] = buf[2];
    lines[n++] = "PLACEHOLDER";
    b->request.open = 0;
    if (!ui_request_show(b->u, &b->request, kind, lines, n))
        return 0;
    ui_signal_add(b->u, UI_SIGNAL_REQUEST, code, a0, a1, a2, a3, kind);
    return 1;
}

void gpl_ui_request_hide(gpl_ui *b)
{
    if (b->request.open && b->u)
        ui_request_hide(b->u, &b->request);
    b->request.open = 0;
}

/* Dismiss every stacked request screen (the headless drivers confirm them
 * the way a key press would; gpl_ui_request_hide only pops when the open
 * flag tracks the top panel, which back-to-back screens break). */
void gpl_ui_request_dismiss_all(gpl_ui *b)
{
    if (!b || !b->u)
        return;
    while (ui_depth(b->u) > 1 && ui_top(b->u)->kind == UI_PANEL_REQUEST)
        ui_pop(b->u);
    b->request.open = 0;
}

int gpl_ui_request_pending(const gpl_ui *b)
{
    return b->request.open;
}

const char *gpl_ui_request_title(const gpl_ui *b)
{
    return b->request.title;
}

/* getyn (0x38): open the yes/no panel and suspend the run. gpl_ui_yn_key
 * answers and resumes the VM through gpl_vm_supply_yn, so the answer lands in
 * the accumulator before the script continues. */
static int yn_cb(void *ud, long pc)
{
    gpl_ui *b = ud;
    if (!b->u)
        return -1; /* no UI: stay suspended until the app answers */
    ui_input_open(b->u, &b->yn, UI_INPUT_YESNO, "YES/NO");
    b->yn_pending = 1;
    ui_signal_add(b->u, UI_SIGNAL_INPUT, 0x38, 0, 0, 0, pc, "getyn");
    return -1; /* modal */
}

/* wait (0x62): show the countdown for the script's own operand. The VM does
 * not block, so the script keeps running while the panel ticks down. */
static void wait_cb(void *ud, long frames, long pc)
{
    gpl_ui *b = ud;
    if (!b->u)
        return;
    if (frames < 0)
        frames = 0;
    if (frames > 600) /* keep a runaway operand from stalling the panel */
        frames = 600;
    ui_wait_open(b->u, &b->wait, "WAIT", (int)frames);
    ui_signal_add(b->u, UI_SIGNAL_MEDIA, 0x62, frames, 0, 0, pc, "wait");
}

static int effect_cb(void *ud, unsigned opcode, const char *name, long pc)
{
    gpl_ui *b = ud;
    if (!b->u)
        return 0;
    {
        const char *screen = effect_screen(opcode);
        if (screen) {
            gpl_ui_request_show(b, screen, (int)opcode, 0, 0, 0, 0);
            return 0;
        }
    }
    ui_signal_add(b->u, UI_SIGNAL_EFFECT, (int)opcode, (long)opcode, 0, 0, pc,
                  name);
    return 0;
}

static void picture_cb(void *ud, int32_t picture, long pc)
{
    gpl_ui *b = ud;
    if (!b->u)
        return;
    if (picture < 0) {
        ui_picture_close(b->u, &b->picture);
        ui_signal_add(b->u, UI_SIGNAL_PICTURE, -1, -1, 0, 0, pc, "clearpic");
        return;
    }
    b->picture.id = -1;
    b->picture.open = 0;
    ui_picture_open(b->u, &b->picture, (int)picture, "");
    /* the speaker changed: finish the pending line and begin a new page */
    if (b->len)
        gpl_ui_newline(b);
    b->page_break = 1;
    ui_signal_add(b->u, UI_SIGNAL_PICTURE, (int)picture, (long)picture, 0, 0,
                  pc, "showpic");
}

static void media_cb(void *ud, unsigned opcode, const long *params,
                     int nparams, long pc)
{
    gpl_ui *b = ud;
    char label[UI_CONSOLE_MAX_COLS + 1];
    (void)nparams;
    if (!b->u)
        return;
    /* Media calls are engine events, not dialogue: they belong in the signal
     * log (the debug console), never in the game's text panel. */
    if (opcode == 0x5D) { /* sound */
        b->sound = (int)params[0];
        snprintf(b->media_status, sizeof(b->media_status), "SOUND %d", b->sound);
        ui_signal_add(b->u, UI_SIGNAL_MEDIA, (int)opcode, params[0], 0, 0, pc,
                      b->media_status);
        return;
    }
    if (opcode == 0x5F) { /* music */
        b->music = (int)params[0];
        snprintf(b->media_status, sizeof(b->media_status), "MUSIC %d", b->music);
        ui_signal_add(b->u, UI_SIGNAL_MEDIA, (int)opcode, params[0], 0, 0, pc,
                      b->media_status);
        return;
    }
    if (nparams >= 4 && params[0] == 32766 && params[1] > 0 &&
        params[1] < 255) {
        b->travel_pending = 1;
        b->travel_region = (int32_t)params[1];
        b->travel_x = (int32_t)params[2];
        b->travel_y = (int32_t)params[3];
    }
    snprintf(label, sizeof(label), "TRAVEL %ld,%ld", params[0],
             nparams > 1 ? params[1] : 0L);
    ui_transition_open(b->u, &b->transition, label, 12);
    ui_signal_add(b->u, UI_SIGNAL_MEDIA, (int)opcode,
                  nparams > 0 ? params[0] : 0, nparams > 1 ? params[1] : 0,
                  nparams > 2 ? params[2] : 0, pc, label);
}

ui_panel *gpl_ui_attach(gpl_ui *b, ui *u, gpl_vm *vm)
{
    memset(b, 0, sizeof(*b));
    b->u = u;
    b->vm = vm;
    if (u && ui_depth(u) == 0)
        b->console = ui_push(u, UI_PANEL_CONSOLE, 0, 0, u->w, u->h, "CONSOLE");
    else if (u) {
        ui_panel *top = ui_top(u);
        b->console = top && top->kind == UI_PANEL_CONSOLE ? top : NULL;
    }
    if (vm) {
        gpl_vm_set_text(vm, b, text_cb);
        gpl_vm_set_menu(vm, b, menu_cb);
        gpl_vm_set_input(vm, b, input_cb);
        gpl_vm_set_picture(vm, b, picture_cb);
        gpl_vm_set_media(vm, b, media_cb);
        gpl_vm_set_yn(vm, b, yn_cb);
        gpl_vm_set_wait(vm, b, wait_cb);
        gpl_vm_set_gate(vm, b, gate_cb);
        gpl_vm_set_effects(vm, b, effect_cb);
        b->effects_installed = 1;
        b->installed = 1;
    }
    return b->console;
}

void gpl_ui_detach(gpl_ui *b)
{
    if (b->len)
        flush_line(b);
    if (b->installed && b->vm) {
        gpl_vm_set_text(b->vm, NULL, NULL);
        gpl_vm_set_menu(b->vm, NULL, NULL);
        gpl_vm_set_input(b->vm, NULL, NULL);
        gpl_vm_set_picture(b->vm, NULL, NULL);
        gpl_vm_set_media(b->vm, NULL, NULL);
        gpl_vm_set_yn(b->vm, NULL, NULL);
        gpl_vm_set_wait(b->vm, NULL, NULL);
        gpl_vm_set_gate(b->vm, NULL, NULL);
        if (b->effects_installed)
            gpl_vm_set_effects(b->vm, NULL, NULL);
        b->effects_installed = 0;
        b->installed = 0;
    }
    if (b->menu_pending && b->u)
        ui_menu_close(b->u, &b->menu);
    b->menu_pending = 0;
    if (b->input_pending && b->u)
        ui_input_close(b->u, &b->input);
    b->input_pending = 0;
    if (b->yn_pending && b->u)
        ui_input_close(b->u, &b->yn);
    b->yn_pending = 0;
    if (b->wait.open && b->u)
        ui_wait_close(b->u, &b->wait);
    if (b->picture.open && b->u)
        ui_picture_close(b->u, &b->picture);
    b->picture.id = -1;
    if (b->transition.open && b->u)
        ui_transition_close(b->u, &b->transition);
    if (b->request.open && b->u)
        ui_request_hide(b->u, &b->request);
    b->request.open = 0;
    b->u = NULL;
    b->vm = NULL;
    b->console = NULL;
}

int gpl_ui_menu_pending(const gpl_ui *b)
{
    return b->menu_pending;
}

int gpl_ui_menu_result(const gpl_ui *b)
{
    return b->menu.result;
}

int gpl_ui_menu_click(gpl_ui *b, int x, int y)
{
    if (!b->menu_pending || !b->u || !ui_menu_click(b->u, &b->menu, x, y))
        return 0;
    return gpl_ui_menu_key(b, UI_KEY_NONE);
}

int gpl_ui_menu_key(gpl_ui *b, int key)
{
    int idx;
    if (!b->menu_pending)
        return 1;
    if (!ui_menu_key(&b->menu, key))
        return 0;
    idx = b->menu.result;
    b->menu_pending = 0;
    if (b->u) {
        ui_signal_add(b->u, UI_SIGNAL_MENU, idx, idx, key, 0, 0,
                      idx >= 0 && idx < b->menu.count ? b->menu.items[idx]
                                                      : "cancel");
        ui_menu_close(b->u, &b->menu);
        if (idx >= 0 && idx < b->menu.count)
            gpl_ui_write(b, b->menu.items[idx]);
        gpl_ui_newline(b);
    }
    /* resume the suspended script with the actual choice */
    if (b->vm && gpl_vm_suspended(b->vm))
        gpl_vm_supply_menu(b->vm, idx);
    return 1;
}

int gpl_ui_input_pending(const gpl_ui *b)
{
    return b->input_pending;
}

const char *gpl_ui_input_text(const gpl_ui *b)
{
    return b->input.text;
}

static int input_settle(gpl_ui *b)
{
    const char *text = b->input.text;
    int kind = b->input.kind;
    int cancelled = b->input.result < 0;
    b->input_pending = 0;
    if (b->u) {
        ui_signal_add(b->u, UI_SIGNAL_INPUT, cancelled ? -1 : b->input.len,
                      cancelled ? -1 : b->input.len, 0, 0, 0,
                      cancelled ? "cancelled" : text);
        ui_input_close(b->u, &b->input);
        if (!cancelled) {
            if (kind == UI_INPUT_MONEY)
                gpl_ui_write(b, "$");
            gpl_ui_write(b, text);
            gpl_ui_newline(b);
        }
    }
    /* echo first, then resume the suspended script with the value */
    if (b->vm && gpl_vm_input_pending(b->vm))
        gpl_vm_supply_input(b->vm, cancelled ? "" : text);
    return 1;
}

int gpl_ui_input_char(gpl_ui *b, int ch)
{
    if (!b->input_pending)
        return 1;
    if (!ui_input_char(&b->input, ch))
        return 0;
    return input_settle(b);
}

int gpl_ui_input_key(gpl_ui *b, int key)
{
    if (!b->input_pending)
        return 1;
    if (!ui_input_key(&b->input, key))
        return 0;
    return input_settle(b);
}

int gpl_ui_input_submit(gpl_ui *b, const char *text)
{
    if (!b->input_pending)
        return 1;
    ui_input_submit(&b->input, text);
    return input_settle(b);
}

int gpl_ui_yn_pending(const gpl_ui *b)
{
    return b->yn_pending;
}

int gpl_ui_yn_answer(const gpl_ui *b)
{
    return b->yn.answer;
}

int gpl_ui_yn_click(gpl_ui *b, int x, int y)
{
    if (!b->yn_pending || !b->u || !ui_input_click(b->u, &b->yn, x, y))
        return 0;
    return gpl_ui_yn_key(b, UI_KEY_NONE);
}

int gpl_ui_yn_key(gpl_ui *b, int key)
{
    int answer;
    if (!b->yn_pending)
        return 1;
    if (key == 'y' || key == 'Y')
        key = UI_KEY_YES;
    else if (key == 'n' || key == 'N')
        key = UI_KEY_NO;
    if (!ui_input_key(&b->yn, key))
        return 0;
    answer = b->yn.answer;
    b->yn_pending = 0;
    if (b->u) {
        ui_signal_add(b->u, UI_SIGNAL_INPUT, 0x38, answer, answer, 0, 0,
                      answer ? "yes" : "no");
        ui_input_close(b->u, &b->yn);
        gpl_ui_write(b, answer ? "YES" : "NO");
        gpl_ui_newline(b);
    }
    /* the suspended run continues with the answer in the accumulator */
    if (b->vm && gpl_vm_suspended(b->vm))
        gpl_vm_supply_yn(b->vm, answer);
    return 1;
}

int gpl_ui_wait_pending(const gpl_ui *b)
{
    return b->wait.open;
}

int gpl_ui_wait_tick(gpl_ui *b)
{
    if (!b->wait.open)
        return 1;
    if (!ui_wait_tick(&b->wait))
        return 0;
    if (b->u) {
        ui_signal_add(b->u, UI_SIGNAL_MEDIA, 0x62, 0, 0, 0, 0, "wait done");
        ui_wait_close(b->u, &b->wait);
    }
    /* the countdown is over: let the suspended script continue */
    if (b->vm && gpl_vm_suspended(b->vm))
        gpl_vm_supply_wait(b->vm);
    return 1;
}

int gpl_ui_picture_id(const gpl_ui *b)
{
    return b->picture.open ? b->picture.id : -1;
}

int gpl_ui_picture_pending(const gpl_ui *b)
{
    return b->picture.open;
}

const char *gpl_ui_media_status(const gpl_ui *b)
{
    return b->media_status;
}

int gpl_ui_media_sound(const gpl_ui *b)
{
    return b->sound;
}

int gpl_ui_media_music(const gpl_ui *b)
{
    return b->music;
}

int gpl_ui_transition_pending(const gpl_ui *b)
{
    return b->transition.open;
}

int gpl_ui_transition_tick(gpl_ui *b)
{
    if (!b->transition.open)
        return 1;
    if (!ui_transition_tick(&b->transition))
        return 0;
    if (b->u) {
        ui_signal_add(b->u, UI_SIGNAL_MEDIA, 0x5E, 0, 0, 0, 0,
                      "tport done");
        ui_transition_close(b->u, &b->transition);
    }
    return 1;
}

int gpl_ui_take_travel(gpl_ui *b, int32_t *region, int32_t *x, int32_t *y)
{
    if (!b || !b->travel_pending)
        return 0;
    if (region)
        *region = b->travel_region;
    if (x)
        *x = b->travel_x;
    if (y)
        *y = b->travel_y;
    b->travel_pending = 0;
    return 1;
}
