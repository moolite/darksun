/* test_context.c — app context stack: enter/tick/input and script handles. */
#include "context.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    dsun_context_stack s;
    engine_arena *arena;
    gpl_world *w;
    gpl_object *o;

    dsun_context_init(&s);
    assert(dsun_context_depth(&s) == 0);
    assert(dsun_context_top(&s) == NULL);
    assert(dsun_context_script(&s) == -1);
    assert(dsun_context_kind_of(&s) == DSUN_CTX_EXPLORATION);

    /* the app starts in exploration with no script */
    assert(dsun_context_enter(&s, DSUN_CTX_EXPLORATION, -1, 0) == 1);
    assert(dsun_context_depth(&s) == 1);
    assert(dsun_context_kind_of(&s) == DSUN_CTX_EXPLORATION);
    assert(dsun_context_script(&s) == -1);
    assert(strcmp(dsun_context_name(DSUN_CTX_EXPLORATION), "exploration") ==
           0);

    /* a dialogue script pushes a frame with its handle */
    assert(dsun_context_enter(&s, DSUN_CTX_DIALOGUE, 1234, 0x21) == 2);
    assert(dsun_context_kind_of(&s) == DSUN_CTX_DIALOGUE);
    assert(dsun_context_script(&s) == 1234);
    assert(dsun_context_top(&s)->entry == 0x21);
    assert(dsun_context_top(&s)->entered == 1);

    /* nested menu over dialogue */
    assert(dsun_context_enter(&s, DSUN_CTX_MENU, 1234, 0x40) == 3);
    assert(dsun_context_kind_of(&s) == DSUN_CTX_MENU);
    assert(dsun_context_script(&s) == 1234);
    assert(dsun_context_leave(&s) == 2);
    assert(dsun_context_kind_of(&s) == DSUN_CTX_DIALOGUE);
    assert(dsun_context_leave(&s) == 1);
    assert(dsun_context_kind_of(&s) == DSUN_CTX_EXPLORATION);

    /* the stack is bounded */
    {
        int i;
        for (i = 0; i < DSUN_CONTEXT_MAX + 4; i++)
            dsun_context_enter(&s, DSUN_CTX_COMBAT, i, 0);
        assert(dsun_context_depth(&s) == DSUN_CONTEXT_MAX);
        /* frame 0 is exploration; the combat frames fill the rest */
        assert(dsun_context_top(&s)->script == DSUN_CONTEXT_MAX - 2);
        while (dsun_context_depth(&s) > 1)
            dsun_context_leave(&s);
        assert(dsun_context_depth(&s) == 1);
    }

    /* ticking: only exploration advances the world, every kind counts ticks */
    arena = engine_arena_create(4 * 1024 * 1024);
    assert(arena);
    w = gpl_world_create(arena, 32, 32);
    assert(w);
    o = gpl_world_add_object(w, -2059, 1, 1, 1);
    assert(o);
    o->order = GPL_ORDER_GO;
    o->dest_x = 5;
    o->dest_y = 1;

    assert(dsun_context_tick(&s, w) == 1); /* exploration: the object moves */
    assert(o->x == 2);
    assert(dsun_context_top(&s)->ticks == 1);

    assert(dsun_context_enter(&s, DSUN_CTX_DIALOGUE, 99, 0) == 2);
    assert(dsun_context_tick(&s, w) == 0); /* dialogue holds the world */
    assert(o->x == 2);
    assert(dsun_context_top(&s)->ticks == 1);
    assert(s.frames[0].ticks == 1); /* the lower frame is not ticked */

    dsun_context_leave(&s);
    assert(dsun_context_tick(&s, w) == 1);
    assert(o->x == 3);
    assert(dsun_context_top(&s)->ticks == 2);
    /* a NULL world is tolerated */
    assert(dsun_context_tick(&s, NULL) == 0);

    /* input: modal UI owns the keys, exploration passes them through */
    {
        static uint8_t frame[320 * 200];
        ui u;
        gpl_ui b;
        const char *labels[2] = {"A", "B"};

        ui_init(&u, frame, 320, 200, 320);
        memset(&b, 0, sizeof(b));
        b.u = &u;

        assert(dsun_context_input(&s, &b, UI_KEY_UP) == 0); /* no panels */

        ui_menu_open(&u, &b.menu, "PICK", labels, 2);
        b.menu_pending = 1;
        assert(dsun_context_input(&s, &b, UI_KEY_DOWN) == 1);
        assert(b.menu.sel == 1);
        assert(dsun_context_input(&s, &b, UI_KEY_ENTER) == 1);
        assert(b.menu_pending == 0);
        assert(gpl_ui_menu_result(&b) == 1);

        ui_input_open(&u, &b.input, UI_INPUT_STRING, "NAME");
        b.input_pending = 1;
        assert(dsun_context_input(&s, &b, 'B') == 1);
        assert(dsun_context_input(&s, &b, 'o') == 1);
        assert(strcmp(gpl_ui_input_text(&b), "Bo") == 0);
        assert(dsun_context_input(&s, &b, UI_KEY_ENTER) == 1);
        assert(b.input_pending == 0);

        ui_input_open(&u, &b.yn, UI_INPUT_YESNO, "SURE?");
        b.yn_pending = 1;
        assert(dsun_context_input(&s, &b, 'y') == 1);
        assert(b.yn_pending == 0 && gpl_ui_yn_answer(&b) == 1);

        /* a placeholder screen swallows keys until dismissed */
        ui_request_show(&u, &b.request, "REST", NULL, 0);
        b.request.open = 1;
        assert(dsun_context_input(&s, &b, UI_KEY_ENTER) == 1);
        ui_request_hide(&u, &b.request);
        b.request.open = 0;
        assert(dsun_context_input(&s, &b, UI_KEY_ENTER) == 0);

        assert(dsun_context_input(&s, NULL, UI_KEY_ENTER) == 0);
    }

    printf("test_context: OK\n");
    return 0;
}
