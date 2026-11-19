/* test_gplui.c — mock UI: GPL text opcodes land in the console panel. */
#include "engine/gpl.h"
#include "engine/gplui.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Run one synthetic program: preamble opcode + text/number operand. */
static int run_print(gpl_vm *v, uint8_t *code, size_t *o, unsigned op,
                     const uint8_t *tok, size_t toklen, long number)
{
    *o = 0;
    code[(*o)++] = 0x19;
    code[(*o)++] = (uint8_t)op;
    if (op == 0x2c) {
        /* LOG carries its packed string directly after the opcode. */
        memcpy(code + *o, tok, toklen);
        *o += toklen;
    } else if (op == 0x4f) {
        code[(*o)++] = 0x8f; /* style: immediate */
        code[(*o)++] = 0x01;
        code[(*o)++] = 0x92; /* string operand */
        memcpy(code + *o, tok, toklen);
        *o += toklen;
    } else if (op == 0x50) {
        code[(*o)++] = 0x8f; /* style */
        code[(*o)++] = 0x01;
        code[(*o)++] = 0x8f;
        code[(*o)++] = (uint8_t)number;
    }
    code[(*o)++] = 0x00;
    return gpl_vm_run_code(v, code, *o, 1);
}

int main(void)
{
    static uint8_t frame[320 * 200];
    engine_arena *a = engine_arena_create(4 * 1024 * 1024);
    gpl_vm *v = gpl_vm_create(a, NULL);
    ui u;
    gpl_ui b;
    ui_panel *p;
    uint8_t code[256], tok[64];
    size_t o = 0, n;

    assert(a && v);
    ui_init(&u, frame, 320, 200, 320);

    /* attach creates the console panel and installs the callback */
    p = gpl_ui_attach(&b, &u, v);
    assert(p && p->kind == UI_PANEL_CONSOLE);
    assert(ui_depth(&u) == 1 && ui_top(&u) == p);
    assert(b.console == p);

    n = gpl_encode_text(0x05, "Hi", tok, sizeof(tok));
    assert(n > 1);
    assert(run_print(v, code, &o, 0x4f, tok, n, 0) == 0);
    assert(strcmp(gpl_ui_pending(&b), "Hi") == 0);
    assert(ui_console_lines(p) == 0); /* not yet terminated */

    assert(run_print(v, code, &o, 0x50, NULL, 0, 42) == 0);
    assert(strcmp(gpl_ui_pending(&b), "Hi42") == 0);

    o = 0;
    code[o++] = 0x19;
    code[o++] = 0x51;
    code[o++] = 0x00;
    assert(gpl_vm_run_code(v, code, o, 1) == 0);
    assert(ui_console_lines(p) == 1);
    assert(strcmp(ui_console_line(p, 0), "Hi42") == 0);
    assert(ui_console_style(p, 0) == 1); /* the print style rides with it */
    assert(gpl_ui_pending(&b)[0] == '\0');

    /* LOG writes to the console as well */
    n = gpl_encode_text(0x05, "Log line", tok, sizeof(tok));
    assert(run_print(v, code, &o, 0x2c, tok, n, 0) == 0);
    gpl_ui_newline(&b);
    assert(ui_console_lines(p) == 2);
    assert(strcmp(ui_console_line(p, 1), "Log line") == 0);

    /* every text call is mirrored into the signal log */
    assert(ui_signal_count(&u) == 4);
    assert(ui_signal_at(&u, 0)->kind == UI_SIGNAL_TEXT);
    assert(ui_signal_at(&u, 0)->code == 0x4f);
    assert(strstr(ui_signal_at(&u, 0)->text, "Hi") != NULL);
    assert(ui_signal_at(&u, 1)->code == 0x50);
    assert(ui_signal_at(&u, 2)->code == 0x51);
    assert(ui_signal_at(&u, 3)->code == 0x2c);

    n = gpl_encode_text(0x05, "END", tok, sizeof(tok));
    assert(run_print(v, code, &o, 0x4f, tok, n, 0) == 1);
    assert(gpl_vm_page_pending(v));
    assert(ui_console_lines(p) == 2);
    assert(gpl_ui_pending(&b)[0] == '\0');
    assert(gpl_ui_console_advance(&b));
    assert(!gpl_vm_suspended(v));
    n = gpl_encode_text(0x05, "CLOSE", tok, sizeof(tok));
    assert(run_print(v, code, &o, 0x4f, tok, n, 0) == 0);
    assert(ui_console_lines(p) == 0);
    assert(p->hidden); /* the text window is shut, not just emptied */
    assert(!gpl_ui_console_more(&b));
    assert(ui_signal_count(&u) == 6);

    o = 0;
    code[o++] = 0x19;
    code[o++] = 0x2b;
    code[o++] = 0x31;
    assert(gpl_vm_run_code(v, code, o, 1) == 1);
    assert(gpl_vm_page_pending(v));
    assert(strcmp(ui_console_line(p, ui_console_lines(p) - 1),
                  "Press continue") == 0);
    assert(!p->hidden); /* new text reopened the window */
    assert(gpl_ui_console_advance(&b));
    assert(!gpl_vm_suspended(v));

    /* multi-line text splits; long lines wrap instead of truncating */
    gpl_ui_write(&b, "a\nb");
    assert(ui_console_lines(p) == 2);
    assert(strcmp(ui_console_line(p, 1), "a") == 0);
    gpl_ui_newline(&b);
    assert(strcmp(ui_console_line(p, 2), "b") == 0);
    {
        char longline[UI_CONSOLE_MAX_COLS + 8];
        int i;
        for (i = 0; i < (int)sizeof(longline) - 1; i++)
            longline[i] = 'x';
        longline[sizeof(longline) - 1] = '\0';
        gpl_ui_write(&b, longline);
        gpl_ui_newline(&b);
        assert(ui_console_lines(p) == 3 + 2); /* wrapped into two lines */
        assert(strlen(ui_console_line(p, 3)) == UI_CONSOLE_MAX_COLS);
        assert(strlen(ui_console_line(p, 4)) == 7);
    }

    /* a new speaker replaces the box: showpic flushes the pending line and
     * holds the script (the reader dismisses the previous speech — the
     * immediate-mode beat); the next speech starts alone in the box, from
     * its top. Enter through gpl_ui_console_advance resumes it. */
    if (!b.installed)
        assert(gpl_ui_attach(&b, &u, v) == p);
    {
        uint8_t pic[] = {0x19, 0x54, 0x8f, 0x3c, 0x00}; /* showpic 60 */
        uint8_t tok[64], code[128];
        size_t n = gpl_encode_text(0x05, "second speaker", tok, sizeof(tok));
        size_t o = 0;
        gpl_ui_write(&b, "first speaker");
        gpl_ui_newline(&b);
        assert(gpl_vm_run_code(v, pic, sizeof(pic), 1) == 1);
        assert(gpl_vm_page_pending(v)); /* held on the speech beat */
        /* the previous speech is still on screen awaiting dismissal */
        assert(strcmp(ui_console_line(p, ui_console_lines(p) - 1),
                      "first speaker") == 0);
        gpl_ui_console_advance(&b); /* the reader's key: dismiss and resume */
        assert(!gpl_vm_suspended(v));
        code[o++] = 0x19;
        code[o++] = 0x4f; /* print string 98, "second speaker" */
        code[o++] = 0x8f;
        code[o++] = 98;
        code[o++] = 0x92;
        memcpy(code + o, tok, n);
        o += n;
        code[o++] = 0x51; /* printnl: the line lands */
        code[o++] = 0x31;
        assert(gpl_vm_run_code(v, code, o, 1) == 0);
        assert(ui_console_lines(p) == 1); /* the box holds this speech only */
        assert(p->page == 0);             /* shown from its first line */
        assert(strcmp(ui_console_line(p, 0), "second speaker") == 0);
    }

    /* the text gate holds while the newest line lands below the fold: the
     * reader's advance turns the page and the script continues */
    {
        uint8_t tok[64], code[128];
        size_t n = gpl_encode_text(0x05, "the hidden line", tok, sizeof(tok));
        size_t o = 0;
        int rows = ui_console_visible_rows(p), i, nlines;
        for (i = 0; i < rows; i++) {
            gpl_ui_write(&b, "page line");
            gpl_ui_newline(&b);
        }
        nlines = ui_console_lines(p);
        p->page = nlines - rows; /* sitting on the last full page */
        code[o++] = 0x19;
        code[o++] = 0x4f; /* print string 98, "the hidden line" */
        code[o++] = 0x8f;
        code[o++] = 98;
        code[o++] = 0x92;
        memcpy(code + o, tok, n);
        o += n;
        code[o++] = 0x51;
        code[o++] = 0x31;
        assert(gpl_vm_run_code(v, code, o, 1) == 1); /* held: below the fold */
        assert(gpl_vm_page_pending(v));
        assert(ui_console_lines(p) == nlines + 1);
        assert(gpl_ui_console_more(&b));
        gpl_ui_console_advance(&b); /* page turn + resume */
        assert(!gpl_vm_suspended(v));
        assert(p->page == nlines + 1 - rows); /* the new line is visible */
        gpl_ui_clear(&b);
        assert(ui_console_lines(p) == 0);
    }

    /* printnl is the script's paragraph break: an empty printnl keeps the
     * blank line that separates two speeches */
    {
        int before = ui_console_lines(p);
        gpl_ui_write(&b, "para");
        gpl_ui_newline(&b);
        gpl_ui_newline(&b); /* blank line between paragraphs */
        gpl_ui_write(&b, "next");
        gpl_ui_newline(&b);
        assert(ui_console_lines(p) == before + 3);
        assert(strcmp(ui_console_line(p, before), "para") == 0);
        assert(strcmp(ui_console_line(p, before + 1), "") == 0);
        assert(strcmp(ui_console_line(p, before + 2), "next") == 0);
    }

    /* the console renders */
    ui_clear(&u, 0);
    ui_render(&u);
    {
        int lit = 0, k;
        for (k = 0; k < 320 * 200; k++)
            lit += frame[k] != 0;
        assert(lit > 0);
    }

    /* clear and detach */
    gpl_ui_clear(&b);
    assert(ui_console_lines(p) == 0);
    gpl_ui_write(&b, "pending");
    gpl_ui_detach(&b);
    assert(ui_console_lines(p) == 1); /* flushed on detach */
    assert(strcmp(ui_console_line(p, 0), "pending") == 0);
    assert(b.console == NULL && b.vm == NULL);

    /* menu: the VM callback opens a panel and stays out of the way */
    {
        uint8_t tok_t[64], tok_a[64], tok_b[64];
        size_t nt = gpl_encode_text(0x05, "Pick", tok_t, sizeof(tok_t));
        size_t na = gpl_encode_text(0x05, "A", tok_a, sizeof(tok_a));
        size_t nb = gpl_encode_text(0x05, "B", tok_b, sizeof(tok_b));
        size_t mo = 0, a_enabled;
        int console_before, sig_before;

        /* the bridge was detached above; re-attach for the menu tests */
        assert(gpl_ui_attach(&b, &u, v) == p);

        memset(code, 0, sizeof(code));
        code[mo++] = 0x19;
        code[mo++] = 0x48;
        code[mo++] = 0x92;
        memcpy(code + mo, tok_t, nt);
        mo += nt;
        code[mo++] = 0x92;
        memcpy(code + mo, tok_a, na);
        mo += na;
        code[mo++] = 0x00; /* target */
        code[mo++] = 0x20;
        code[mo++] = 0x8f;
        a_enabled = mo;
        code[mo++] = 0x01; /* enabled */
        code[mo++] = 0x92;
        memcpy(code + mo, tok_b, nb);
        mo += nb;
        code[mo++] = 0x00;
        code[mo++] = 0x24;
        code[mo++] = 0x8f;
        code[mo++] = 0x01;
        code[mo++] = 0x4a; /* end of menu */
        while (mo < 0x20)
            code[mo++] = 0x00;
        code[0x20] = 0x18;
        code[0x21] = 0x8f;
        code[0x22] = 0x07;
        code[0x23] = 0x00;
        code[0x24] = 0x18;
        code[0x25] = 0x8f;
        code[0x26] = 0x09;
        code[0x27] = 0x00;
        mo = 0x28;

        console_before = ui_console_lines(p);
        sig_before = ui_signal_count(&u);
        assert(gpl_vm_run_code(v, code, mo, 1) == 1); /* suspended on menu */
        assert(gpl_vm_suspended(v) == 1);
        assert(gpl_ui_menu_pending(&b) == 1);
        assert(b.menu.count == 2);
        assert(strcmp(b.menu.items[0], "A") == 0);
        assert(strcmp(b.menu.items[1], "B") == 0);
        assert(strcmp(ui_top(&u)->title, "Pick") == 0);
        assert(ui_signal_count(&u) == sig_before + 2); /* title + menu */
        assert(ui_signal_at(&u, sig_before)->code == 0x48);
        assert(ui_signal_at(&u, sig_before + 1)->kind == UI_SIGNAL_MENU);

        /* the run is stopped: no choice has been taken yet */
        assert(gpl_vm_accum(v) == 0);

        /* app drives the panel: move down, choose; the VM resumes at B's
         * target (accum 9) and the console echoes the label */
        assert(gpl_ui_menu_key(&b, UI_KEY_DOWN) == 0);
        assert(gpl_ui_menu_key(&b, UI_KEY_ENTER) == 1);
        assert(gpl_ui_menu_pending(&b) == 0);
        assert(gpl_ui_menu_result(&b) == 1);
        assert(gpl_vm_suspended(v) == 0);
        assert(gpl_vm_accum(v) == 9);
        assert(ui_console_lines(p) == console_before + 1);
        assert(strcmp(ui_console_line(p, console_before), "B") == 0);

        /* a cancelled menu resumes after the menu block (no jump) */
        assert(gpl_vm_run_code(v, code, mo, 1) == 1);
        assert(gpl_ui_menu_pending(&b) == 1);
        assert(gpl_ui_menu_key(&b, UI_KEY_ESC) == 1);
        assert(gpl_ui_menu_result(&b) == -1);
        assert(gpl_vm_suspended(v) == 0);
        console_before = ui_console_lines(p);
        code[a_enabled] = 0;
        assert(gpl_vm_run_code(v, code, mo, 1) == 1);
        assert(b.menu.count == 1);
        assert(strcmp(b.menu.items[0], "B") == 0);
        assert(gpl_ui_menu_key(&b, UI_KEY_ENTER) == 1);
        assert(gpl_ui_menu_result(&b) == 0);
        assert(gpl_vm_accum(v) == 9);
        console_before = ui_console_lines(p);
        code[a_enabled] = 1;
        assert(gpl_vm_run_code(v, code, mo, 1) == 1);
        gpl_ui_detach(&b);
        assert(gpl_ui_menu_pending(&b) == 0);
        assert(ui_console_lines(p) == console_before); /* detach closes it */
    }

    /* input: deferred, the app's value fills the VM sink */
    {
        uint8_t str[] = {0x19, 0x42, 0x86, 0x03, 0x00};
        uint8_t num[] = {0x19, 0x43, 0x87, 0x04, 0x00};
        uint8_t mon[] = {0x19, 0x44, 0x87, 0x05, 0x00};
        int sig_before, console_before;

        /* the menu block detached the bridge; re-attach */
        assert(gpl_ui_attach(&b, &u, v) == p);

        assert(gpl_vm_run_code(v, str, sizeof(str), 1) == 1); /* suspended */
        assert(gpl_vm_suspended(v) == 1);
        assert(gpl_ui_input_pending(&b) == 1);
        assert(b.input.kind == UI_INPUT_STRING);
        assert(ui_top(&u)->kind == UI_PANEL_INPUT);
        assert(gpl_vm_input_pending(v) == 1);
        assert(strcmp(gpl_vm_get_str(v, "GSTR", 3), "") == 0); /* not yet */
        assert(ui_signal_at(&u, ui_signal_count(&u) - 1)->kind ==
               UI_SIGNAL_INPUT);

        assert(gpl_ui_input_char(&b, 'B') == 0);
        assert(gpl_ui_input_char(&b, 'o') == 0);
        assert(gpl_ui_input_char(&b, 'b') == 0);
        console_before = ui_console_lines(p);
        assert(gpl_ui_input_key(&b, UI_KEY_ENTER) == 1);
        assert(gpl_ui_input_pending(&b) == 0);
        assert(gpl_vm_suspended(v) == 0);
        assert(strcmp(gpl_vm_get_str(v, "GSTR", 3), "Bob") == 0);
        assert(gpl_vm_input_pending(v) == 0);
        assert(ui_console_lines(p) == console_before + 1);
        assert(strcmp(ui_console_line(p, console_before), "Bob") == 0);

        /* a number sink is filled through the same path */
        assert(gpl_vm_run_code(v, num, sizeof(num), 1) == 1);
        assert(b.input.kind == UI_INPUT_NUMBER);
        assert(gpl_ui_input_char(&b, 'x') == 0); /* filtered */
        assert(gpl_ui_input_char(&b, '4') == 0);
        assert(gpl_ui_input_char(&b, '2') == 0);
        assert(gpl_ui_input_submit(&b, "42") == 1);
        assert(gpl_vm_get(v, "GNUM", 4) == 42);

        /* money echoes with a currency marker */
        assert(gpl_vm_run_code(v, mon, sizeof(mon), 1) == 1);
        assert(b.input.kind == UI_INPUT_MONEY);
        console_before = ui_console_lines(p);
        assert(gpl_ui_input_submit(&b, "7") == 1);
        assert(gpl_vm_get(v, "GNUM", 5) == 7);
        assert(strcmp(ui_console_line(p, console_before), "$7") == 0);

        /* cancelling supplies an empty value and logs it */
        sig_before = ui_signal_count(&u);
        assert(gpl_vm_run_code(v, str, sizeof(str), 1) == 1);
        assert(gpl_ui_input_key(&b, UI_KEY_ESC) == 1);
        assert(gpl_vm_get_str(v, "GSTR", 3)[0] == '\0');
        assert(ui_signal_count(&u) == sig_before + 2);
    }

    /* getyn suspends the script and its answer reaches the accumulator;
     * wait is an engine-tick yield, not a UI panel */
    {
        /* 0x38 getyn; if accum==0 jump to the "no" path */
        uint8_t yn[] = {0x19, 0x38, 0x3e, 0x00, 0x0a, 0x18, 0x8f, 0x07,
                        0x31, 0x00, 0x18, 0x8f, 0x09, 0x31};
        uint8_t wt[] = {0x19, 0x62, 0x8f, 0x05, 0x31};
        uint8_t nested[] = {0x19, 0x18, 0x8c, 0x38, 0x3e, 0x00, 0x0c,
                            0x18, 0x8f, 0x07, 0x31, 0x00, 0x18, 0x8f,
                            0x09, 0x31};

        if (!b.installed)
            assert(gpl_ui_attach(&b, &u, v) == p);

        /* pin the accumulator: the preceding menus left it at 9 */
        {
            uint8_t zero[] = {0x19, 0x18, 0x8f, 0x00, 0x31};
            assert(gpl_vm_run_code(v, zero, sizeof(zero), 1) == 0);
            assert(gpl_vm_accum(v) == 0);
        }
        assert(gpl_vm_run_code(v, yn, sizeof(yn), 1) == 1); /* suspended */
        assert(gpl_vm_suspended(v) == 1);
        assert(gpl_ui_yn_pending(&b) == 1);
        assert(b.yn.kind == UI_INPUT_YESNO);
        assert(ui_top(&u)->kind == UI_PANEL_INPUT);
        assert(gpl_vm_accum(v) == 0); /* not written until answered */

        /* yes: the run resumes at the if and takes the "yes" path (accum 7) */
        assert(gpl_ui_yn_key(&b, 'y') == 1);
        assert(gpl_ui_yn_pending(&b) == 0);
        assert(gpl_ui_yn_answer(&b) == 1);
        assert(gpl_vm_suspended(v) == 0);
        assert(gpl_vm_accum(v) == 7);
        assert(gpl_ui_yn_key(&b, UI_KEY_ENTER) == 1); /* not pending */

        /* no: accum 0, the if jumps to the "no" path (accum 9) */
        assert(gpl_vm_run_code(v, yn, sizeof(yn), 1) == 1);
        assert(gpl_ui_yn_key(&b, 'n') == 1);
        assert(gpl_ui_yn_answer(&b) == 0);
        assert(gpl_vm_accum(v) == 9);

        assert(gpl_vm_run_code(v, nested, sizeof(nested), 1) == 1);
        assert(gpl_ui_yn_pending(&b) == 1);
        assert(gpl_ui_yn_key(&b, 'y') == 1);
        assert(gpl_vm_suspended(v) == 0);
        assert(gpl_vm_accum(v) == 7);

        /* wait hands the pass to the operand object's order; with no world
         * host it yields one engine tick and opens no UI panel */
        assert(gpl_vm_run_code(v, wt, sizeof(wt), 1) == 1);
        assert(gpl_vm_suspended(v) == 1);
        assert(gpl_vm_wait_pending(v) == 1);
        assert(gpl_vm_wait_ticks(v) == 0);
        assert(u.wait == NULL);
        assert(gpl_vm_tick_wait(v) == 0);
        assert(gpl_vm_suspended(v) == 0);
        assert(u.wait == NULL);
    }

    /* showpic opens a card with its id; clearpic closes it. With a speech
     * already on screen the showpic also holds the script on the speech
     * beat (the reader dismisses it). */
    {
        uint8_t show[] = {0x19, 0x54, 0x8f, 0x05, 0x00};
        uint8_t clear[] = {0x19, 0x2A, 0x00};
        int sig_before;

        sig_before = ui_signal_count(&u);
        assert(gpl_vm_run_code(v, show, sizeof(show), 1) == 1);
        assert(gpl_vm_page_pending(v));
        assert(gpl_ui_picture_pending(&b) == 1);
        assert(gpl_ui_picture_id(&b) == 5);
        assert(ui_top(&u)->kind == UI_PANEL_PICTURE);
        assert(ui_signal_at(&u, sig_before)->kind == UI_SIGNAL_PICTURE);
        assert(ui_signal_at(&u, sig_before)->code == 5);
        gpl_ui_console_advance(&b); /* the reader dismisses */
        assert(!gpl_vm_suspended(v));

        ui_clear(&u, 0);
        ui_render(&u);

        assert(gpl_vm_run_code(v, clear, sizeof(clear), 1) == 0);
        assert(gpl_ui_picture_pending(&b) == 0);
        assert(gpl_ui_picture_id(&b) == -1);
        assert(u.picture == NULL);
        assert(ui_signal_at(&u, ui_signal_count(&u) - 1)->kind ==
               UI_SIGNAL_PICTURE);
        assert(ui_signal_at(&u, ui_signal_count(&u) - 1)->code == -1);

        /* detach also drops a card left on screen */
        assert(gpl_vm_run_code(v, show, sizeof(show), 1) == 1);
        gpl_ui_console_advance(&b);
        assert(gpl_ui_picture_pending(&b) == 1);
        gpl_ui_detach(&b);
        assert(gpl_ui_picture_pending(&b) == 0);
    }

    /* sound/music update the media status; tport shows a transition card */
    {
        uint8_t snd[] = {0x19, 0x5D, 0x8f, 0x0a, 0x00};
        uint8_t mus[] = {0x19, 0x5F, 0x8f, 0x03, 0x00};
        uint8_t tp[] = {0x19, 0x5E, 0x8f, 0x01, 0x8f, 0x02, 0x8f, 0x03,
                        0x8f, 0x04, 0x8f, 0x05, 0x00};
        int console_before, sig_before;

        /* re-attach if an earlier block detached the bridge */
        if (!b.installed)
            assert(gpl_ui_attach(&b, &u, v) == p);

        console_before = ui_console_lines(p);
        sig_before = ui_signal_count(&u);
        assert(gpl_vm_run_code(v, snd, sizeof(snd), 1) == 0);
        assert(gpl_ui_media_sound(&b) == 10);
        assert(strcmp(gpl_ui_media_status(&b), "SOUND 10") == 0);
        /* media is an engine event: logged, but not written into the
         * game's text panel */
        assert(ui_console_lines(p) == console_before);
        assert(ui_signal_at(&u, sig_before)->kind == UI_SIGNAL_MEDIA);
        assert(ui_signal_at(&u, sig_before)->code == 0x5d);

        assert(gpl_vm_run_code(v, mus, sizeof(mus), 1) == 0);
        assert(gpl_ui_media_music(&b) == 3);
        assert(strcmp(gpl_ui_media_status(&b), "MUSIC 3") == 0);

        assert(gpl_vm_run_code(v, tp, sizeof(tp), 1) == 0);
        assert(gpl_ui_transition_pending(&b) == 1);
        assert(strcmp(b.transition.label, "TRAVEL 1,2") == 0);
        assert(ui_top(&u)->kind == UI_PANEL_STATUS);
        ui_clear(&u, 0);
        ui_render(&u);
        {
            int guard = 0;
            while (!gpl_ui_transition_tick(&b) && guard++ < 1000)
                ;
            assert(guard < 1000);
        }
        assert(gpl_ui_transition_pending(&b) == 0);
        assert(u.transition == NULL);
        assert(ui_signal_at(&u, ui_signal_count(&u) - 1)->kind ==
               UI_SIGNAL_MEDIA);
    }

    /* effect opcodes open their placeholder request screens */
    {
        uint8_t shop[] = {0x19, 0x24, 0x8f, 0x01, 0x00};
        uint8_t fight[] = {0x19, 0x35, 0x00};
        uint8_t dmg[] = {0x19, 0x2D, 0x8f, 0x01, 0x8f, 0x02, 0x00};
        uint8_t give[] = {0x19, 0x39, 0x8f, 0x01, 0x8f, 0x02, 0x8f, 0x03,
                          0x8f, 0x04, 0x00};

        if (!b.installed)
            assert(gpl_ui_attach(&b, &u, v) == p);

        assert(gpl_vm_run_code(v, shop, sizeof(shop), 1) == 0);
        assert(gpl_ui_request_pending(&b) == 1);
        assert(strcmp(gpl_ui_request_title(&b), "SHOP") == 0);
        assert(ui_top(&u)->kind == UI_PANEL_REQUEST);
        ui_render(&u);
        assert(ui_signal_at(&u, ui_signal_count(&u) - 1)->kind ==
               UI_SIGNAL_REQUEST);
        gpl_ui_request_hide(&b);
        assert(gpl_ui_request_pending(&b) == 0);
        assert(ui_depth(&u) == 1); /* console panel remains */

        assert(gpl_vm_run_code(v, fight, sizeof(fight), 1) == 0);
        assert(strcmp(gpl_ui_request_title(&b), "COMBAT") == 0);
        gpl_ui_request_hide(&b);

        assert(gpl_vm_run_code(v, dmg, sizeof(dmg), 1) == 0);
        assert(strcmp(gpl_ui_request_title(&b), "EFFECT") == 0);
        gpl_ui_request_hide(&b);

        assert(gpl_vm_run_code(v, give, sizeof(give), 1) == 0);
        assert(strcmp(gpl_ui_request_title(&b), "INVENTORY") == 0);
        gpl_ui_request_hide(&b);

        /* the app can raise a screen directly (its request arm does) */
        assert(gpl_ui_request_show(&b, "REST", 1, -2059, 0, 0, 0) == 1);
        assert(gpl_ui_request_pending(&b) == 1);
        assert(strcmp(b.request.lines[0], "CODE 1") == 0);
        assert(strcmp(b.request.lines[1], "OBJ -2059") == 0);
        assert(ui_signal_at(&u, ui_signal_count(&u) - 1)->code == 1);

        /* detach drops an open screen */
        gpl_ui_detach(&b);
        assert(gpl_ui_request_pending(&b) == 0);
        assert(u.request == NULL);
    }

    /* request coverage: every DS1/DS2 code is routed, none silently dropped */
    {
        int code, rc, sig;

        if (!b.installed)
            assert(gpl_ui_attach(&b, &u, v) == p);

        assert(strcmp(gpl_ui_request_screen(GPL_UI_GAME_DS1, 1), "REST") == 0);
        assert(strcmp(gpl_ui_request_screen(GPL_UI_GAME_DS1, 8),
                      "ENCOUNTER") == 0);
        assert(strcmp(gpl_ui_request_screen(GPL_UI_GAME_DS1, 19),
                      "COMBAT") == 0);
        assert(gpl_ui_request_screen(GPL_UI_GAME_DS1, 3) == NULL); /* native */
        assert(gpl_ui_request_screen(GPL_UI_GAME_DS1, 18) == NULL);
        assert(gpl_ui_request_screen(GPL_UI_GAME_DS1, 20) == NULL);
        assert(strcmp(gpl_ui_request_screen(GPL_UI_GAME_DS2, 6), "COMBAT") == 0);
        assert(strcmp(gpl_ui_request_screen(GPL_UI_GAME_DS2, 39),
                      "TRANSITION") == 0);
        assert(gpl_ui_request_screen(GPL_UI_GAME_DS2, 31) == NULL); /* native */

        for (code = 1; code <= 20; code++) {
            sig = ui_signal_count(&u);
            rc = gpl_ui_request_show_code(&b, GPL_UI_GAME_DS1, code, -2059, 1,
                                          2);
            assert(rc == 0 || rc == 1); /* never silent, never unknown */
            assert(ui_signal_count(&u) == sig + 1);
            if (rc == 1) {
                assert(gpl_ui_request_pending(&b) == 1);
                assert(strcmp(gpl_ui_request_title(&b),
                              gpl_ui_request_screen(GPL_UI_GAME_DS1, code)) ==
                       0);
            } else {
                assert(gpl_ui_request_pending(&b) == 0);
            }
            gpl_ui_request_hide(&b);
        }
        for (code = 1; code <= 53; code++) {
            sig = ui_signal_count(&u);
            rc = gpl_ui_request_show_code(&b, GPL_UI_GAME_DS2, code, -2060, 3,
                                          4);
            assert(rc == 0 || rc == 1);
            assert(ui_signal_count(&u) == sig + 1);
            gpl_ui_request_hide(&b);
        }

        /* out-of-range codes open the UNKNOWN card and log as unknown */
        {
            int bad[4] = {0, 21, 54, 999};
            int games[4] = {GPL_UI_GAME_DS1, GPL_UI_GAME_DS1, GPL_UI_GAME_DS2,
                            GPL_UI_GAME_DS2};
            int k;
            for (k = 0; k < 4; k++) {
                sig = ui_signal_count(&u);
                rc = gpl_ui_request_show_code(&b, games[k], bad[k], 0, 0, 0);
                assert(rc == -1);
                assert(gpl_ui_request_pending(&b) == 1);
                assert(strncmp(gpl_ui_request_title(&b), "UNKNOWN", 7) == 0);
                assert(ui_signal_count(&u) == sig + 1);
                assert(ui_signal_at(&u, sig)->kind == UI_SIGNAL_UNKNOWN);
                assert(strstr(ui_signal_at(&u, sig)->text, "unknown") != NULL);
                gpl_ui_request_hide(&b);
            }
        }
        assert(ui_signal_count(&u) > 0);
    }

    printf("test_gplui: OK\n");
    return 0;
}
