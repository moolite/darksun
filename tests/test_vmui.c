/* test_vmui.c — the GPL VM overlays converted to a Clay display list.
 *
 * Builds the real ui state (console with the recorded chrome geometry,
 * picture plaque, response menu, text prompt) and asserts the Clay commands:
 * window/EBOX art placement and opacity, console line positions, pager,
 * plaque/face, menu items, input prompt/caret and the cursor on top. No game
 * data or GPU is needed.
 */
#include "clay.h"

#include "engine/fonts.h"
#include "engine/uicmd.h"
#include "engine/uicmd_clay.h"
#include "vmui.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define W 320
#define H 200
#define C_ACCENT 45

static void make_palette(engine_palette *pal)
{
    int i;
    for (i = 0; i < 256; i++) {
        pal->r[i] = (uint8_t)i;
        pal->g[i] = (uint8_t)((i * 3 + 1) & 0xFF);
        pal->b[i] = (uint8_t)((i * 7 + 3) & 0xFF);
    }
}

static int has_text(const ui_cmd_list *l, const char *s)
{
    int i;
    for (i = 0; i < l->n; i++)
        if (l->cmd[i].kind == UI_CMD_TEXT &&
            strstr(ui_cmd_text_of(l, &l->cmd[i]), s))
            return 1;
    return 0;
}

static const ui_cmd *find_text(const ui_cmd_list *l, const char *s)
{
    int i;
    for (i = 0; i < l->n; i++)
        if (l->cmd[i].kind == UI_CMD_TEXT &&
            strcmp(ui_cmd_text_of(l, &l->cmd[i]), s) == 0)
            return &l->cmd[i];
    return NULL;
}

static int find_rect(const ui_cmd_list *l, int x, int y, int w, int h,
                     uint8_t color)
{
    int i;
    for (i = 0; i < l->n; i++)
        if (l->cmd[i].kind == UI_CMD_RECT && l->cmd[i].x == x &&
            l->cmd[i].y == y && l->cmd[i].w == w && l->cmd[i].h == h &&
            l->cmd[i].color == color)
            return 1;
    return 0;
}

static const ui_cmd *find_image(const ui_cmd_list *l, const res_bitmap *bm)
{
    int i;
    for (i = 0; i < l->n; i++)
        if ((l->cmd[i].kind == UI_CMD_IMAGE ||
             l->cmd[i].kind == UI_CMD_IMAGE9) &&
            l->cmd[i].image == bm)
            return &l->cmd[i];
    return NULL;
}

static uint8_t window_px[320 * 200];
static uint8_t box_px[243 * 47];
static uint8_t plaque_px[48 * 47];
static uint8_t face_px[32 * 32];
static uint8_t pager_px[14 * 10];
static uint8_t cursor_px[16 * 16];

int main(void)
{
    static uint8_t clay_mem[8 * 1024 * 1024];
    engine_palette pal;
    gpl_font body, title;
    ui u;
    ui_cmd_list list;
    ui_cmd_list *lp = &list;
    uint8_t frame[W * H];
    res_bitmap window, box, plaque, face, pager, cursor;
    ui_chrome chrome;
    ui_picture pic;
    ui_menu menu;
    ui_input in;
    Clay_Arena arena;
    Clay_RenderCommandArray cmds;
    const ui_cmd *c;
    const char *labels[3] = {"Attack", "Talk", "Flee"};

    make_palette(&pal);
    memset(&u, 0, sizeof(u));
    ui_init(&u, frame, W, H, W);
    assert(gpl_font_bind(&body, dsun_font_bitty, dsun_font_bitty_len) == 0);
    assert(gpl_font_bind(&title, dsun_font_anvil, dsun_font_anvil_len) == 0);
    ui_set_font(&u, &body);
    ui_set_title_font(&u, &title);
    u.fg = 45;
    u.bg = 26;
    u.border = 25;
    u.title_fg = 45;

    memset(window_px, 1, sizeof(window_px));
    memset(&window, 0, sizeof(window));
    window.w = 320;
    window.h = 200;
    window.px = window_px;
    memset(box_px, 0, sizeof(box_px));
    memset(&box, 0, sizeof(box));
    box.w = 243;
    box.h = 47;
    box.px = box_px;
    memset(plaque_px, 2, sizeof(plaque_px));
    memset(&plaque, 0, sizeof(plaque));
    plaque.w = 48;
    plaque.h = 47;
    plaque.px = plaque_px;
    memset(face_px, 3, sizeof(face_px));
    memset(&face, 0, sizeof(face));
    face.w = 32;
    face.h = 32;
    face.px = face_px;
    memset(pager_px, 4, sizeof(pager_px));
    memset(&pager, 0, sizeof(pager));
    pager.w = 14;
    pager.h = 10;
    pager.px = pager_px;
    memset(cursor_px, 5, sizeof(cursor_px));
    memset(&cursor, 0, sizeof(cursor));
    cursor.w = 16;
    cursor.h = 16;
    cursor.px = cursor_px;

    memset(&chrome, 0, sizeof(chrome));
    chrome.window = &window;
    chrome.box = &box;
    chrome.portrait = &plaque;
    chrome.page_up = &pager;
    chrome.page_down = &pager;
    chrome.response_up = &pager;
    chrome.response_down = &pager;
    chrome.window_x = -1;
    chrome.box_x = 57;
    chrome.box_y = 6;
    chrome.text_x = 57;
    chrome.text_y = 6;
    chrome.portrait_x = 8;
    chrome.portrait_y = 6;
    chrome.face_x = 8;
    chrome.face_y = 7;
    chrome.page_up_x = 304;
    chrome.page_up_y = 4;
    chrome.page_down_x = 304;
    chrome.page_down_y = 18;
    ui_set_chrome(&u, &chrome);

    arena = Clay_CreateArenaWithCapacityAndMemory(sizeof(clay_mem), clay_mem);
    assert(Clay_Initialize(arena, (Clay_Dimensions){W, H},
                           (Clay_ErrorHandler){ui_clay_error, NULL}) != NULL);
    Clay_SetMeasureTextFunction(ui_clay_measure, &u);

    /* --- console + picture -------------------------------------------- */
    ui_push(&u, UI_PANEL_CONSOLE, 1, 0, 318, 58, NULL);
    {
        ui_panel *cp = ui_top(&u);
        int i;
        cp->hidden = 0;
        for (i = 0; i < 8; i++) {
            char line[64];
            snprintf(line, sizeof(line), "Line %d of the speech", i);
            ui_console_add(cp, line);
        }
        cp->page = 0;
    }
    assert(ui_picture_open(&u, &pic, 119, NULL) == 1);
    pic.art = &face;

    Clay_BeginLayout();
    vmui_build(&u, &pal, NULL, &cursor, NULL, 100, 50);
    cmds = Clay_EndLayout(0.0f);
    assert(cmds.length > 0);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(lp->n > 0 && !lp->overflow);

    /* flat dark card with the accent top edge */
    assert(find_rect(lp, 1, 0, 318, 58, 17));
    assert(find_rect(lp, 2, 1, 316, 2, 45));
    assert(!find_image(lp, &box));
    assert(!find_image(lp, &window));
    c = find_image(lp, &plaque);
    assert(c && c->x == 8 && c->y == 6);
    c = find_image(lp, &face);
    assert(c && c->x == 16 && c->y == 13);
    c = find_text(lp, "Line 0 of the speech");
    assert(c && c->x == 58 && c->y == 6);
    c = find_text(lp, "Line 1 of the speech");
    assert(c && c->x == 58 && c->y == 6 + ui_line_height(&u));
    /* the pager down arrow marks the hidden lines */
    {
        int found = 0, i;
        for (i = 0; i < lp->n; i++)
            if (lp->cmd[i].image == &pager && lp->cmd[i].x == 305 &&
                lp->cmd[i].y == 18)
                found++;
        assert(found == 1);
    }
    /* the cursor art is in the list (drawn above the panels by zIndex) */
    c = find_image(lp, &cursor);
    assert(c && c->x == 100 && c->y == 50 && c->w == 16 && c->h == 16);

    /* --- response menu ------------------------------------------------- */
    ui_picture_close(&u, &pic);
    assert(ui_menu_open(&u, &menu, "WHAT DO YOU SAY?", labels, 3) == 3);
    Clay_BeginLayout();
    vmui_build(&u, &pal, NULL, NULL, NULL, 0, 0);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    c = find_text(lp, "WHAT DO YOU SAY?");
    assert(c && c->x == 11 && c->y == 143);
    c = find_text(lp, "Attack");
    assert(c && c->x == 13 && c->y == 153);
    c = find_text(lp, "Talk");
    assert(c && c->y == 161);
    ui_menu_close(&u, &menu);

    /* --- text prompt --------------------------------------------------- */
    assert(ui_input_open(&u, &in, UI_INPUT_STRING, "NAME?") == 1);
    ui_input_char(&in, 'U');
    ui_input_char(&in, 'l');
    ui_input_char(&in, 'f');
    Clay_BeginLayout();
    vmui_build(&u, &pal, NULL, NULL, NULL, 0, 0);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    {
        ui_panel *ip = ui_top(&u);
        assert(ip && ip->kind == UI_PANEL_INPUT);
        c = find_text(lp, "NAME?");
        assert(c && c->x == ip->x + 10 && c->y == ip->y + 8);
        c = find_text(lp, "Ulf");
        assert(c && c->x == ip->x + 10 && c->y == ip->y + 8 + ip->lh);
        c = find_text(lp, "_");
        assert(c && c->y == ip->y + 8 + ip->lh);
    }
    ui_input_close(&u, &in);

    /* --- combat card --------------------------------------------------- */
    {
        ui_combat combat;
        assert(ui_combat_open(&u, &combat, "COMBAT") == 1);
        combat.figure = &face;
        snprintf(combat.line1, sizeof(combat.line1), "Round 1 - Gerakis");
        snprintf(combat.line2, sizeof(combat.line2), "HP 20/20  AC 5");
        combat.move_max = 3;
        combat.move_left = 2;
        Clay_BeginLayout();
        vmui_build(&u, &pal, NULL, NULL, NULL, 0, 0);
        cmds = Clay_EndLayout(0.0f);
        ui_cmd_reset(lp);
        ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
        c = find_text(lp, "Round 1 - Gerakis");
        assert(c && c->x == 48 && c->y == 16);
        c = find_image(lp, &face);
        assert(c && c->x == 11 && c->y == 15 && c->w == 32 && c->h == 32);
        ui_combat_close(&u, &combat);
    }

    /* --- wait bar ------------------------------------------------------ */
    {
        ui_wait wait;
        assert(ui_wait_open(&u, &wait, "RESTING", 10) == 1);
        ui_wait_tick(&wait);
        Clay_BeginLayout();
        vmui_build(&u, &pal, NULL, NULL, NULL, 0, 0);
        cmds = Clay_EndLayout(0.0f);
        ui_cmd_reset(lp);
        ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
        c = find_text(lp, "RESTING");
        assert(c && c->x == 18 && c->y == 172);
        {
            int track = 0, fill = 0, i;
            for (i = 0; i < lp->n; i++)
                if (lp->cmd[i].kind == UI_CMD_RECT && lp->cmd[i].y == 184 &&
                    lp->cmd[i].h == 3) {
                    if (lp->cmd[i].color == C_ACCENT)
                        fill++;
                    else
                        track++;
                }
            assert(track == 1 && fill == 1);
        }
        ui_wait_close(&u, &wait);
    }

    /* --- widescreen chrome -------------------------------------------- */
    {
        /* A 320x200 "stone" bitmap stretched around the centered viewport.
         * The four slices must reconstruct the whole source: 26+267+27 px
         * across and 7+185+8 down (dest margins 32/320/32 and 8/200/8). */
        ui_nine_slice bg = {&window, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
        int left = 0, right = 0, top = 0, bottom = 0, i;
        u.w = 384;
        u.h = 216;
        u.view_x = 32;
        u.view_y = 8;
        Clay_SetLayoutDimensions((Clay_Dimensions){384.0f, 216.0f});
        Clay_BeginLayout();
        vmui_build(&u, &pal, &bg, NULL, NULL, 0, 0);
        cmds = Clay_EndLayout(0.0f);
        ui_cmd_reset(lp);
        ui_clay_commands(lp, &cmds, &pal, 384, 216, u.ui_zoom);
        assert(lp->n > 0 && !lp->overflow);
        for (i = 0; i < lp->n; i++) {
            const ui_cmd *cc = &lp->cmd[i];
            if (cc->kind != UI_CMD_IMAGE9 || cc->image != &window)
                continue;
            assert(cc->opaque && cc->tile == 0);
            if (cc->x == 0 && cc->y == 0 && cc->w == 32 && cc->h == 216) {
                left++;
                assert(cc->src_x == 0 && cc->src_w == 26 && cc->src_y == 0 &&
                       cc->src_h == 200);
            } else if (cc->x == 352 && cc->y == 0 && cc->w == 32 &&
                       cc->h == 216) {
                right++;
                assert(cc->src_x == 293 && cc->src_w == 27);
            } else if (cc->x == 32 && cc->y == 0 && cc->w == 320 &&
                       cc->h == 8) {
                top++;
                assert(cc->src_x == 26 && cc->src_w == 267 && cc->src_y == 0 &&
                       cc->src_h == 7);
            } else if (cc->x == 32 && cc->y == 208 && cc->w == 320 &&
                       cc->h == 8) {
                bottom++;
                assert(cc->src_x == 26 && cc->src_w == 267 &&
                       cc->src_y == 192 && cc->src_h == 8);
            }
        }
        assert(left == 1 && right == 1 && top == 1 && bottom == 1);
        /* the flat plates back the art in both render paths */
        assert(find_rect(lp, 0, 0, 384, 8, 17));
        assert(find_rect(lp, 0, 208, 384, 8, 17));
        assert(find_rect(lp, 0, 8, 32, 200, 17));
        assert(find_rect(lp, 352, 8, 32, 200, 17));
        /* grey hairline + amber frame just outside the viewport */
        c = NULL;
        for (i = 0; i < lp->n; i++)
            if (lp->cmd[i].kind == UI_CMD_BORDER && lp->cmd[i].color == 45 &&
                lp->cmd[i].x == 31 && lp->cmd[i].y == 7 &&
                lp->cmd[i].w == 322 && lp->cmd[i].h == 202)
                c = &lp->cmd[i];
        assert(c);
        u.w = W;
        u.h = H;
        u.view_x = 0;
        u.view_y = 0;
    }

    printf("test_vmui: ok (band, plaque, menu, prompt, combat, wait, "
           "cursor, chrome)\n");
    return 0;
}
