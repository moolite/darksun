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

    printf("test_ui: OK\n");
    return 0;
}
