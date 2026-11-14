/* test_ui.c — UI core: frames, panels, console ring, signal log. */
#include "engine/ui.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    static uint8_t frame[320 * 200];
    ui u;
    ui_panel *p;
    int i;

    ui_init(&u, frame, 320, 200, 320);
    assert(u.w == 320 && u.h == 200);
    assert(ui_depth(&u) == 0);
    assert(ui_top(&u) == NULL);

    /* drawing is clipped to the frame */
    ui_clear(&u, 0);
    ui_rect(&u, -10, -10, 20, 20, 9);
    assert(frame[0] == 9);
    ui_rect(&u, 300, 190, 100, 100, 5);
    assert(frame[199 * 320 + 319] == 5);
    ui_rect_frame(&u, 10, 10, 20, 10, 3);
    assert(frame[10 * 320 + 10] == 3);
    assert(frame[19 * 320 + 29] == 3);
    assert(frame[15 * 320 + 15] == 0); /* hollow */

    /* text lands inside its box */
    ui_clear(&u, 0);
    ui_text(&u, 4, 4, "A", 15);
    {
        int lit = 0, x, y;
        for (y = 4; y < 9; y++)
            for (x = 4; x < 7; x++)
                lit += frame[y * 320 + x] == 15;
        assert(lit > 0);
    }
    assert(ui_text_width("AB") == 2 * UI_TEXT_ADVANCE);

    /* panel stack pushes and pops */
    p = ui_push(&u, UI_PANEL_CONSOLE, 0, 0, 320, 200, "CONSOLE");
    assert(p && p->kind == UI_PANEL_CONSOLE);
    assert(strcmp(p->title, "CONSOLE") == 0);
    assert(ui_depth(&u) == 1 && ui_top(&u) == p);
    ui_pop(&u);
    assert(ui_depth(&u) == 0);

    /* console keeps the newest lines once full */
    p = ui_push(&u, UI_PANEL_CONSOLE, 0, 0, 320, 200, "C");
    assert(p);
    ui_console_clear(p);
    for (i = 0; i < UI_CONSOLE_MAX_LINES + 5; i++) {
        char buf[32];
        snprintf(buf, sizeof(buf), "line %d", i);
        ui_console_add(p, buf);
    }
    assert(ui_console_lines(p) == UI_CONSOLE_MAX_LINES);
    assert(strcmp(ui_console_line(p, UI_CONSOLE_MAX_LINES - 1), "line 68") == 0);
    assert(strcmp(ui_console_line(p, 0), "line 5") == 0);

    /* signal log: recorded in order, wraps, keeps the newest */
    ui_signal_clear(&u);
    assert(ui_signal_count(&u) == 0);
    ui_signal_add(&u, UI_SIGNAL_TEXT, 7, 1, 2, 3, 4, "hello");
    assert(ui_signal_count(&u) == 1);
    assert(ui_signal_at(&u, 0)->kind == UI_SIGNAL_TEXT);
    assert(ui_signal_at(&u, 0)->code == 7);
    assert(strstr(ui_signal_at(&u, 0)->text, "hello") != NULL);
    assert(ui_signal_at(&u, 1) == NULL);
    assert(ui_signal_at(&u, -1) == NULL);

    ui_signal_clear(&u);
    for (i = 0; i < UI_SIGNAL_MAX + 5; i++)
        ui_signal_add(&u, UI_SIGNAL_REQUEST, i, 0, 0, 0, 0, NULL);
    assert(ui_signal_count(&u) == UI_SIGNAL_MAX);
    assert(ui_signal_at(&u, 0)->code == 5);
    assert(ui_signal_at(&u, UI_SIGNAL_MAX - 1)->code == UI_SIGNAL_MAX + 4);

    /* overlay toggles and renders without touching the log */
    assert(!ui_signal_visible(&u));
    ui_signal_toggle(&u);
    assert(ui_signal_visible(&u));
    ui_clear(&u, 0);
    ui_render(&u);
    {
        int lit = 0, k;
        for (k = 0; k < 320 * 200; k++)
            lit += frame[k] != 0;
        assert(lit > 0);
    }
    ui_signal_toggle(&u);
    assert(!ui_signal_visible(&u));
    assert(ui_signal_count(&u) == UI_SIGNAL_MAX);

    /* menu: open, navigate with wrap, choose, render highlighted row */
    ui_pop(&u); /* drop the console panel left from the console test */
    {
        const char *labels[4] = {"ONE", "TWO", "THREE", "FOUR"};
        ui_menu m;
        int rc = ui_menu_open(&u, &m, "PICK", labels, 4);
        assert(rc == 4);
        assert(m.count == 4 && m.sel == 0 && m.result == -1 && m.open);
        assert(strcmp(m.items[1], "TWO") == 0);
        assert(ui_depth(&u) == 1);
        assert(ui_top(&u)->kind == UI_PANEL_MENU);
        assert(strcmp(ui_top(&u)->title, "PICK") == 0);
        ui_clear(&u, 0);
        ui_render(&u); /* draws through u.menu */
        ui_menu_render(&u, &m);

        assert(ui_menu_key(&m, UI_KEY_DOWN) == 0);
        assert(m.sel == 1);
        assert(ui_menu_key(&m, UI_KEY_UP) == 0 && m.sel == 0);
        assert(ui_menu_key(&m, UI_KEY_UP) == 0 && m.sel == 3); /* wrap */
        assert(ui_menu_key(&m, UI_KEY_DOWN) == 0 && m.sel == 0); /* wrap */
        assert(ui_menu_key(&m, UI_KEY_END) == 0 && m.sel == 3);
        assert(ui_menu_key(&m, UI_KEY_HOME) == 0 && m.sel == 0);
        assert(ui_menu_key(&m, UI_KEY_ENTER) == 1);
        assert(m.result == 0 && !m.open);

        /* cancel reports -1 */
        ui_menu_close(&u, &m);
        assert(ui_depth(&u) == 0);
        assert(ui_menu_open(&u, &m, "PICK", labels, 4) == 4);
        assert(ui_menu_key(&m, UI_KEY_DOWN) == 0);
        assert(ui_menu_key(&m, UI_KEY_ESC) == 1);
        assert(m.result == -1 && !m.open);
        ui_menu_close(&u, &m);

        /* the entry cap is 24 and long labels are truncated, not overrun */
        {
            const char *many[UI_MENU_MAX_ITEMS + 6];
            char longlab[UI_MENU_ITEM_LEN + 16];
            int k;
            memset(longlab, 'Z', sizeof(longlab) - 1);
            longlab[sizeof(longlab) - 1] = '\0';
            for (k = 0; k < UI_MENU_MAX_ITEMS + 6; k++)
                many[k] = longlab;
            assert(ui_menu_open(&u, &m, NULL, many, UI_MENU_MAX_ITEMS + 6) ==
                   UI_MENU_MAX_ITEMS);
            assert(m.count == UI_MENU_MAX_ITEMS);
            assert(strlen(m.items[0]) == UI_MENU_ITEM_LEN - 1);
            assert(strcmp(ui_top(&u)->title, "MENU") == 0);
            /* selection stays visible when scrolling past the panel */
            assert(ui_menu_key(&m, UI_KEY_END) == 0);
            assert(m.sel == UI_MENU_MAX_ITEMS - 1);
            assert(m.top + m.rows > m.sel);
            ui_menu_close(&u, &m);
        }
    }

    /* input prompt: editing, filtering per kind, submit and cancel */
    {
        ui_input in;
        assert(ui_input_open(&u, &in, UI_INPUT_STRING, "NAME") == 1);
        assert(in.open && in.kind == UI_INPUT_STRING);
        assert(strcmp(in.prompt, "NAME") == 0);
        assert(ui_top(&u)->kind == UI_PANEL_INPUT);
        assert(ui_input_char(&in, 'B') == 0);
        assert(ui_input_char(&in, 'o') == 0);
        assert(ui_input_char(&in, 'b') == 0);
        assert(ui_input_char(&in, 0x7f) == 0); /* backspace */
        assert(strcmp(ui_input_text(&in), "Bo") == 0);
        assert(ui_input_char(&in, 'b') == 0);
        assert(ui_input_char(&in, '\n') == 1);
        assert(in.result == 1 && !in.open);
        assert(strcmp(ui_input_text(&in), "Bob") == 0);
        ui_input_close(&u, &in);

        /* numbers accept digits and a leading minus only */
        assert(ui_input_open(&u, &in, UI_INPUT_NUMBER, "N") == 1);
        assert(ui_input_char(&in, 'x') == 0);
        assert(strcmp(ui_input_text(&in), "") == 0);
        assert(ui_input_char(&in, '-') == 0);
        assert(ui_input_char(&in, '1') == 0);
        assert(ui_input_char(&in, '2') == 0);
        assert(strcmp(ui_input_text(&in), "-12") == 0);
        assert(ui_input_key(&in, UI_KEY_ESC) == 1);
        assert(in.result == -1);
        ui_input_close(&u, &in);

        /* money also allows one decimal separator after a digit */
        assert(ui_input_open(&u, &in, UI_INPUT_MONEY, "M") == 1);
        assert(ui_input_char(&in, '1') == 0);
        assert(ui_input_char(&in, '.') == 0);
        assert(ui_input_char(&in, '5') == 0);
        assert(strcmp(ui_input_text(&in), "1.5") == 0);
        assert(ui_input_key(&in, UI_KEY_ENTER) == 1);
        assert(in.result == 1);
        ui_input_close(&u, &in);

        /* scripted value (no keystrokes), then render the prompt */
        assert(ui_input_open(&u, &in, UI_INPUT_STRING, "Q") == 1);
        ui_clear(&u, 0);
        ui_render(&u);
        assert(ui_input_submit(&in, "typed") == 1);
        assert(strcmp(ui_input_text(&in), "typed") == 0);
        assert(in.result == 1);
        ui_input_close(&u, &in);
        assert(u.input == NULL && ui_depth(&u) == 0);

        /* yes/no panel */
        assert(ui_input_open(&u, &in, UI_INPUT_YESNO, "SURE?") == 1);
        assert(in.answer == 0);
        assert(ui_input_key(&in, UI_KEY_DOWN) == 0 && in.answer == 1);
        assert(strcmp(ui_top(&u)->title, "CONFIRM") == 0);
        ui_render(&u);
        assert(ui_input_key(&in, UI_KEY_ENTER) == 1);
        assert(in.result == 1 && in.answer == 1);
        ui_input_close(&u, &in);
        assert(ui_input_open(&u, &in, UI_INPUT_YESNO, "SURE?") == 1);
        assert(ui_input_key(&in, UI_KEY_ESC) == 1 && in.result == -1);
        ui_input_close(&u, &in);
    }

    /* wait countdown: ticks down to zero and closes */
    {
        ui_wait w;
        int k;
        assert(ui_wait_open(&u, &w, "RESTING", 3) == 1);
        assert(w.open && w.frames == 3 && w.total == 3);
        assert(ui_top(&u)->kind == UI_PANEL_STATUS);
        ui_clear(&u, 0);
        ui_render(&u);
        assert(ui_wait_done(&w) == 0);
        assert(ui_wait_tick(&w) == 0 && w.frames == 2);
        assert(ui_wait_tick(&w) == 0 && w.frames == 1);
        ui_render(&u);
        assert(ui_wait_tick(&w) == 1 && w.frames == 0);
        assert(ui_wait_done(&w) == 1 && !w.open);
        ui_wait_close(&u, &w);
        assert(u.wait == NULL && ui_depth(&u) == 0);
        /* a zero-length wait is done immediately */
        assert(ui_wait_open(&u, &w, "NOW", 0) == 1);
        assert(ui_wait_done(&w) == 1);
        ui_wait_close(&u, &w);
        (void)k;
    }

    /* picture card: id + placeholder art, cleared on request */
    {
        ui_picture pic;
        int lit;
        assert(ui_picture_open(&u, &pic, 42, "CARD") == 1);
        assert(pic.open && pic.id == 42);
        assert(strcmp(pic.caption, "CARD") == 0);
        assert(ui_top(&u)->kind == UI_PANEL_PICTURE);
        assert(strcmp(ui_top(&u)->title, "PICTURE") == 0);
        ui_clear(&u, 0);
        ui_render(&u);
        /* the placeholder art block is drawn, not just the frame */
        lit = 0;
        for (int k = 0; k < 320 * 200; k++)
            lit += frame[k] != 0;
        assert(lit > 100);
        ui_picture_close(&u, &pic);
        assert(!pic.open && pic.id == -1);
        assert(ui_depth(&u) == 0 && u.picture == NULL);
        /* a negative id clears instead of opening */
        assert(ui_picture_open(&u, &pic, -1, NULL) == 0);
        assert(!pic.open && ui_depth(&u) == 0);
    }

    /* transition card: label, progress bar, ticks down */
    {
        ui_transition t;
        int lit = 0;
        assert(ui_transition_open(&u, &t, "TRAVEL -2,-3", 2) == 1);
        assert(t.open && t.frames == 2 && t.total == 2);
        assert(strcmp(ui_top(&u)->title, "TRANSITION") == 0);
        ui_clear(&u, 0);
        ui_render(&u);
        for (int k = 0; k < 320 * 200; k++)
            lit += frame[k] != 0;
        assert(lit > 0);
        assert(ui_transition_done(&t) == 0);
        assert(ui_transition_tick(&t) == 0 && t.frames == 1);
        ui_render(&u);
        assert(ui_transition_tick(&t) == 1 && t.frames == 0);
        assert(ui_transition_done(&t) == 1 && !t.open);
        ui_transition_close(&u, &t);
        assert(u.transition == NULL && ui_depth(&u) == 0);
        /* a zero-length transition is done immediately */
        assert(ui_transition_open(&u, &t, "NOW", 0) == 1);
        assert(ui_transition_done(&t) == 1);
        ui_transition_close(&u, &t);
    }

    /* request screen placeholder: title + detail lines */
    {
        ui_request r;
        const char *lines[3] = {"CODE 1", "OBJ -2059", "PLACEHOLDER"};
        int lit = 0;
        assert(ui_request_show(&u, &r, "REST", lines, 3) == 1);
        assert(r.open && r.nlines == 3);
        assert(strcmp(r.title, "REST") == 0);
        assert(ui_top(&u)->kind == UI_PANEL_REQUEST);
        assert(strcmp(ui_top(&u)->title, "REST") == 0);
        ui_clear(&u, 0);
        ui_render(&u);
        for (int k = 0; k < 320 * 200; k++)
            lit += frame[k] != 0;
        assert(lit > 0);
        assert(strcmp(r.lines[1], "OBJ -2059") == 0);
        ui_request_hide(&u, &r);
        assert(!r.open && u.request == NULL && ui_depth(&u) == 0);
        /* over-long input is clipped, not overrun */
        {
            char longline[UI_CONSOLE_MAX_COLS + 32];
            const char *big[1];
            memset(longline, 'Q', sizeof(longline) - 1);
            longline[sizeof(longline) - 1] = '\0';
            big[0] = longline;
            assert(ui_request_show(&u, &r, NULL, big, 1) == 1);
            assert(strlen(r.lines[0]) == UI_CONSOLE_MAX_COLS);
            assert(strcmp(ui_top(&u)->title, "SCREEN") == 0);
            ui_request_hide(&u, &r);
        }
    }

    printf("test_ui: OK\n");
    return 0;
}
