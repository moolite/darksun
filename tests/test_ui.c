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

    printf("test_ui: OK\n");
    return 0;
}
