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

    /* text paging: one page at a time, then the end */
    assert(ui_console_visible_rows(p) == 31);
    assert(ui_console_more(p) == 1);
    assert(ui_console_advance(p) == 1);
    assert(p->page == 31);
    assert(ui_console_advance(p) == 1);
    assert(p->page == 33);
    assert(ui_console_more(p) == 0);
    assert(ui_console_advance(p) == 0);
    ui_console_clear(p);
    assert(p->page == 0);

    /* styled lines: the script's print style rides with its console line */
    ui_console_add_styled(p, "narrator", 98);
    ui_console_add_styled(p, "announcer", 115);
    assert(ui_console_style(p, 0) == 98);
    assert(ui_console_style(p, 1) == 115);
    assert(ui_console_style(p, 2) == 0);  /* past the end */
    assert(ui_console_style(p, -1) == 0);
    assert(ui_console_style(NULL, 0) == 0);
    ui_set_style_color(&u, 115, 14);
    ui_clear(&u, 0);
    ui_render(&u); /* styled lines draw */
    ui_console_clear(p);
    assert(ui_console_style(p, 0) == 0); /* clearing resets the styles */

    /* page at a time: text arriving does not move the reader's page (the
     * player advances with a key, as in the game); advance reveals one page */
    {
        ui_panel *small = ui_push(&u, UI_PANEL_CONSOLE, 0, 0, 320, 20, NULL);
        int k;
        assert(small);
        assert(ui_console_visible_rows(small) == 2);
        ui_console_clear(small);
        ui_console_add(small, "a");
        ui_console_add(small, "b");
        assert(small->page == 0 && ui_console_more(small) == 0);
        ui_console_add(small, "c");
        assert(small->page == 0); /* the view stayed on page 1 */
        assert(ui_console_more(small) == 1);
        assert(ui_console_advance(small) == 1);
        assert(small->page == 1); /* 3 lines, 2 rows: the last page starts at 1 */
        assert(ui_console_advance(small) == 0); /* already at the end */
        for (k = 0; k < 6; k++)
            ui_console_add(small, "more");
        assert(small->page == 1); /* more arriving text still does not yank */
        assert(ui_console_more(small) == 1);
        ui_pop(&u);
    }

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

        assert(ui_menu_open(&u, &m, "PICK", labels, 4) == 4);
        assert(ui_menu_click(&u, &m, ui_top(&u)->x + 4,
                             ui_top(&u)->y + 10 + 2 * u.lh + 1) == 1);
        assert(m.result == 2 && !m.open);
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

            {
                ui_chrome c;
                res_bitmap bm;
                uint8_t pixels[320 * 58];
                memset(pixels, 0, sizeof(pixels));
                memset(&c, 0, sizeof(c));
                bm.w = 320;
                bm.h = 58;
                bm.px = pixels;
                c.window = &bm;
                ui_set_chrome(&u, &c);
                assert(ui_menu_open(&u, &m, "PICK", many,
                                    UI_MENU_MAX_ITEMS) == UI_MENU_MAX_ITEMS);
                assert(ui_top(&u)->x == 1 && ui_top(&u)->y == 140);
                assert(m.rows == 5);
                assert(ui_menu_click(&u, &m, 306, 161) == 0);
                assert(m.top == 1 && m.open);
                assert(ui_menu_click(&u, &m, 306, 145) == 0);
                assert(m.top == 0 && m.open);
                assert(ui_menu_click(&u, &m, 20, 140 + 13 + 4 * 8 + 1) == 1);
                assert(m.result == 4 && !m.open);
                ui_menu_close(&u, &m);
                ui_set_chrome(&u, NULL);
            }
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
        assert(strcmp(ui_top(&u)->title, "ANSWER YES OR NO") == 0);
        ui_render(&u);
        assert(ui_input_key(&in, UI_KEY_ENTER) == 1);
        assert(in.result == 1 && in.answer == 1);
        ui_input_close(&u, &in);
        assert(ui_input_open(&u, &in, UI_INPUT_YESNO, "SURE?") == 1);
        assert(ui_input_key(&in, UI_KEY_ESC) == 1 && in.result == -1);
        ui_input_close(&u, &in);
        assert(ui_input_open(&u, &in, UI_INPUT_YESNO, "SURE?") == 1);
        assert(ui_input_click(&u, &in, ui_top(&u)->x + 4,
                              ui_top(&u)->y + 8 + u.lh + 1) == 1);
        assert(in.result == 1 && in.answer == 0);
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

    /* picture card: the band is one full-width window (WIND 3007 318x58 at
     * (1,0)); the portrait plaque overlays it at its recorded place */
    {
        ui_picture pic;
        ui_panel *con, *box;
        int lit;
        con = ui_push(&u, UI_PANEL_CONSOLE, 1, 0, 318, 58, NULL);
        assert(con);
        assert(ui_picture_open(&u, &pic, 42, "CARD") == 1);
        assert(pic.open && pic.id == 42);
        assert(strcmp(pic.caption, "CARD") == 0);
        box = &u.panels[1];
        assert(box->kind == UI_PANEL_PICTURE);
        assert(box->title[0] == '\0'); /* the portrait box carries no title */
        /* the app owns the layout: the plaque sits inside the band's rect
         * (BUTN 2090 @(8,6)) and opening a picture does not move the band */
        assert(box->x > con->x && box->y >= con->y);
        assert(box->x + box->w < con->x + con->w);
        assert(con->x + con->w <= 320);
        ui_clear(&u, 0);
        ui_render(&u);
        /* the placeholder art block is drawn, not just the frame */
        lit = 0;
        for (int k = 0; k < 320 * 200; k++)
            lit += frame[k] != 0;
        assert(lit > 100);

        /* recorded chrome: WIND art behind, EBOX face at its record offset,
         * the plaque with index 0 transparent, the picture inset in it */
        {
            uint8_t winpx[8 * 8], boxpx[8 * 8], picpx[8 * 8];
            res_bitmap wm, bm, pm;
            ui_chrome c;
            memset(&c, 0, sizeof(c));
            memset(winpx, 5, sizeof(winpx));
            memset(boxpx, 7, sizeof(boxpx));
            memset(picpx, 9, sizeof(picpx));
            picpx[0] = 0; /* the plaque's index 0 is transparent */
            wm.w = wm.h = 8;
            wm.px = winpx;
            bm.w = bm.h = 8;
            bm.px = boxpx;
            pm.w = pm.h = 8;
            pm.px = picpx;
            c.window = &wm;
            c.window_x = -1;
            c.window_y = 0;
            c.box = &bm;
            c.box_x = 57; /* EBOX 4500 at (58,6) on screen */
            c.box_y = 6;
            c.portrait = &pm;
            c.portrait_x = 8;
            c.portrait_y = 6;
            c.face_x = 2;
            c.face_y = 2;
            c.text_x = 57;
            c.text_y = 8;
            /* the plaque position is taken when the card opens */
            ui_picture_close(&u, &pic);
            ui_set_chrome(&u, &c);
            assert(ui_picture_open(&u, &pic, 42, "CARD") == 1);
            ui_clear(&u, 0);
            ui_render(&u);
            assert(frame[0 * 320 + 0] == 5);  /* WIND background art */
            assert(frame[6 * 320 + 58] == 7); /* EBOX face */
            assert(frame[6 * 320 + 8] == 0);  /* plaque index 0 transparent */
            assert(frame[6 * 320 + 9] == 9);  /* plaque */

            /* the picture itself is blitted inside the plaque's hole */
            {
                uint8_t face[4 * 4];
                res_bitmap fm;
                memset(face, 11, sizeof(face));
                fm.w = fm.h = 4;
                fm.px = face;
                pic.art = &fm;
                ui_clear(&u, 0);
                ui_render(&u);
                assert(frame[(6 + c.face_y) * 320 + 8 + c.face_x] == 11);
                pic.art = NULL;
            }

            /* pager art: BUTN 2093's up arrow at the column top and the
             * 14x35 MORE art below it (BUTN 2094 -> ICON 12100 in the data) */
            {
                uint8_t up[3 * 2], more[2 * 3];
                res_bitmap um, dm;
                memset(up, 21, sizeof(up));
                memset(more, 22, sizeof(more));
                um.w = 3;
                um.h = 2;
                um.px = up;
                dm.w = 2;
                dm.h = 3;
                dm.px = more;
                c.page_up = &um;
                c.page_up_x = 304;
                c.page_up_y = 4;
                c.page_down = &dm;
                c.page_down_x = 304;
                c.page_down_y = 18;
                for (int k = 0; k < 25; k++)
                    ui_console_add(con, "line");
                ui_console_advance(con); /* page > 0, with more below */
                ui_clear(&u, 0);
                ui_render(&u);
                assert(frame[4 * 320 + 1 + 304] == 21);  /* up arrow */
                assert(frame[18 * 320 + 1 + 304] == 22); /* MORE */
                c.page_up = NULL;
                c.page_down = NULL;
                ui_console_clear(con);
            }

            /* an empty box with no picture is not drawn at all */
            {
                int lit2 = 0, k;
                ui_console_clear(con);
                ui_picture_close(&u, &pic);
                ui_clear(&u, 0);
                ui_render(&u);
                for (k = 0; k < 320 * 200; k++)
                    lit2 += frame[k] != 0;
                assert(lit2 == 0);
            }
            ui_set_chrome(&u, NULL);
        }

        ui_picture_close(&u, &pic);
        assert(!pic.open && pic.id == -1);
        assert(u.picture == NULL);
        assert(ui_depth(&u) == 1);
        ui_pop(&u);
        assert(ui_depth(&u) == 0);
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

    /* combat status panel: three lines plus the latest log line */
    {
        ui_combat cp;
        assert(ui_combat_open(&u, &cp, "COMBAT") == 1);
        assert(u.combat == &cp && cp.open);
        assert(ui_top(&u)->h >= 4 * u.lh + 8);
        ui_combat_set(&cp, "Round 1 - Gerakis", "HP 54/54  AC 10",
                      "Arrows move | Enter attack | Esc end turn");
        ui_combat_set_message(&cp, "Gerakis hits the rampager for 6.");
        assert(strcmp(cp.line1, "Round 1 - Gerakis") == 0);
        assert(strcmp(cp.message, "Gerakis hits the rampager for 6.") == 0);
        ui_clear(&u, 0x55);
        {
            /* the card is text-only: the scene must show through behind it */
            int px = ui_top(&u)->x + 250;
            int py = ui_top(&u)->y + 50;
            assert(frame[py * 320 + px] == 0x55);
            ui_render(&u);
            assert(frame[py * 320 + px] == 0x55);
        }
        ui_combat_close(&u, &cp);
        assert(u.combat == NULL && !cp.open && ui_depth(&u) == 0);
    }

    printf("test_ui: OK\n");
    return 0;
}