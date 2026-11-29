/* test_party_ui.c — the Clay party screen's display list and input.
 *
 * Fills a synthetic gpl_world party (four members, one dead, one non-main),
 * builds the screen at 320x200 and asserts the guide-cut 12-piece frame,
 * the 8-piece panel (4 tiled runs), title, roster rows, individual
 * HP/AC/LV/stat lines, selected palette state, the cursor and
 * keyboard/click selection. No game data or GPU is needed.
 */
#include "clay.h"

#include "engine/fonts.h"
#include "engine/uicmd.h"
#include "engine/uicmd_clay.h"
#include "party.h"
#include "ui_canvas.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define W DSUN_UI_W
#define H DSUN_UI_H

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

static int border_at(const ui_cmd_list *l, int x, int y, int w, int h,
                     uint8_t color)
{
    int i;
    for (i = 0; i < l->n; i++)
        if (l->cmd[i].kind == UI_CMD_BORDER && l->cmd[i].x == x &&
            l->cmd[i].y == y && l->cmd[i].w == w && l->cmd[i].h == h &&
            l->cmd[i].color == color)
            return 1;
    return 0;
}

int main(void)
{
    static uint8_t clay_mem[8 * 1024 * 1024];
    static uint8_t chrome_px[320 * 58];
    static uint8_t skin_px[8 * 8];
    static uiart_sprite sprites[20014];
    uiart art;
    engine_palette pal;
    gpl_font body, title;
    ui u;
    ui_cmd_list list;
    ui_cmd_list *lp = &list;
    uint8_t frame[W * H];
    res_bitmap chrome, frame_bm, panel_bm, figure_bm;
    gpl_world world;
    party_ui p;
    Clay_Arena arena;
    Clay_RenderCommandArray cmds;
    int i, frame9 = 0, panel9 = 0, chrome9 = 0;
    int frame_tiles = 0, panel_tiles = 0, portrait = 0;
    const ui_cmd *c;

    make_palette(&pal);
    memset(&u, 0, sizeof(u));
    ui_init(&u, frame, W, H, W);
    assert(gpl_font_bind(&body, dsun_font_bitty, dsun_font_bitty_len) == 0);
    assert(gpl_font_bind(&title, dsun_font_anvil, dsun_font_anvil_len) == 0);
    ui_set_font(&u, &body);
    ui_set_title_font(&u, &title);

    memset(chrome_px, 17, sizeof(chrome_px));
    memset(&chrome, 0, sizeof(chrome));
    chrome.w = 320;
    chrome.h = 58;
    chrome.px = chrome_px;
    memset(skin_px, 25, sizeof(skin_px));
    memset(&frame_bm, 0, sizeof(frame_bm));
    frame_bm.w = 265;
    frame_bm.h = 178;
    frame_bm.px = skin_px;
    memset(&panel_bm, 0, sizeof(panel_bm));
    panel_bm.w = 210;
    panel_bm.h = 116;
    panel_bm.px = skin_px;
    memset(&figure_bm, 0, sizeof(figure_bm));
    figure_bm.w = 48;
    figure_bm.h = 95;
    figure_bm.px = skin_px;
    memset(sprites, 0, sizeof(sprites));
    sprites[10003].ok = 1;
    sprites[10003].bm = frame_bm;
    sprites[10000].ok = 1;
    sprites[10000].bm = panel_bm;
    sprites[20000].ok = 1;
    sprites[20000].bm = figure_bm;
    memset(&art, 0, sizeof(art));
    art.bmp = sprites;
    art.nbmp = 20014;

    memset(&world, 0, sizeof(world));
    world.nparty = 4;
    for (i = 0; i < 4; i++) {
        gpl_party_member *m = &world.party[i];
        snprintf(m->name, sizeof(m->name), "Hero %d", i);
        m->hp = i == 2 ? 0 : 20 - i;
        m->max_hp = 20;
        m->ac = 5 + i;
        m->level = i == 3 ? 0 : 3;
        m->main = i == 0;
        m->figure = i;
        m->stats[0] = (uint8_t)(20 + i);
        m->stats[1] = 15;
        m->stats[2] = 18;
        m->stats[3] = 12;
        m->stats[4] = 10;
        m->stats[5] = 9;
    }
    /* member 0: an elemental cleric and a wild psionic. Eleven level-1
     * cleric spells plus two level-2 spells overflow the sheet, so the
     * scroll path is exercised. */
    world.party[0].classes[0] = 1;
    world.party[0].nclasses = 1;
    for (i = 0; i < 11; i++)
        world.party[0].spell_known[69 + i] = 0x08; /* BLESS .. SHILLELAGH */
    world.party[0].spell_known[80] = 0x08;         /* AID (level 2) */
    world.party[0].spell_known[86] = 0x08;         /* HOLD PERSON (level 2) */
    world.party[0].psi_known[0] = 0x08;            /* DETONATE (139) */
    world.party[0].psi_known[30] = 0x08;           /* MIND BLANK (169) */
    /* member 1: a preserver's single first-level spell */
    world.party[1].classes[0] = 11;
    world.party[1].nclasses = 1;
    world.party[1].spell_known[8] = 0x08; /* MAGIC MISSILE (9) */
    /* member 2: a druid (the priest school label follows the class) */
    world.party[2].classes[0] = 8;
    world.party[2].nclasses = 1;
    world.party[2].spell_known[69] = 0x08; /* BLESS */

    party_ui_init(&p, &chrome, &art);
    assert(p.skin.ready);
    party_ui_open(&p, &world);
    assert(p.open && p.count == 4);

    arena = Clay_CreateArenaWithCapacityAndMemory(sizeof(clay_mem), clay_mem);
    assert(Clay_Initialize(arena, (Clay_Dimensions){W, H},
                           (Clay_ErrorHandler){ui_clay_error, NULL}) != NULL);
    Clay_SetMeasureTextFunction(ui_clay_measure, &u);

    Clay_BeginLayout();
    party_ui_build(&p, &pal, 100, 100, 1);
    cmds = Clay_EndLayout(0.0f);
    assert(cmds.length > 0);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(lp->n > 0 && !lp->overflow);
    for (i = 0; i < lp->n; i++) {
        c = &lp->cmd[i];
        if (c->kind == UI_CMD_IMAGE9 && c->image == &sprites[10003].bm) {
            frame9++;
            frame_tiles += c->tile != 0;
        }
        if (c->kind == UI_CMD_IMAGE9 && c->image == &sprites[10000].bm) {
            panel9++;
            panel_tiles += c->tile != 0;
        }
        if (c->kind == UI_CMD_IMAGE9 && c->image == &chrome)
            chrome9++;
        if (c->kind == UI_CMD_IMAGE9 && c->image == &sprites[20000].bm &&
            c->w == 39 && c->h == 93) {
            /* portrait/stat pair centred in the widened sheet's interior */
            assert(c->x == 172 && c->y == 55);
            assert(c->src_w == 48 && c->src_h == 95);
            portrait++;
        }
    }
    /* 12 guide-cut frame pieces + 8 panel pieces (4 tiled panel runs) */
    assert(chrome9 == 1 && frame9 == 12 && panel9 == 8);
    assert(frame_tiles == 6 && panel_tiles == 4);
    /* 4:3 sprite aspect: 48x95 source -> 39x93 in the sheet */
    assert(portrait == 1);

    assert(has_text(lp, "PARTY"));
    assert(has_text(lp, "Hero 0"));
    assert(has_text(lp, "Hero 3"));
    assert(has_text(lp, "1/4  S SPELLS  C CLOSE"));
    assert(has_text(lp, "HP 20/20"));
    assert(has_text(lp, "AC 5"));
    assert(has_text(lp, "LV 3"));
    assert(!has_text(lp, "LV 0")); /* level 0 is omitted */
    assert(has_text(lp, "STR 20"));
    assert(has_text(lp, "CHA 9"));
    /* fixed 9 px stat lines: the last line stays inside the sheet */
    c = find_text(lp, "HP 20/20");
    assert(c && c->y == 55);
    c = find_text(lp, "CHA 9");
    assert(c && c->y == 129 && c->y + c->h <= 148);
    /* the dead member's sheet data is ready for selection */
    assert(p.member[2].dead && strcmp(p.member[2].head[0], "HP 0/20") == 0);
    /* selected member's name is accent; the row border is selected */
    c = find_text(lp, "Hero 0");
    assert(c && c->color == C_ACCENT);
    assert(border_at(lp, 44, 36, 72, 22, C_ACCENT));
    /* the cursor square is in the list */
    assert(border_at(lp, 99, 99, 3, 3, C_ACCENT));

    /* Down moves the selection; Down again; Up goes back */
    assert(party_ui_input(&p, ENGINE_BTN_DOWN, 0) == 0 && p.selected == 1);
    Clay_BeginLayout();
    party_ui_build(&p, &pal, 0, 0, 1);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(border_at(lp, 44, 59, 72, 22, C_ACCENT));
    assert(!border_at(lp, 44, 36, 72, 22, C_ACCENT));
    assert(party_ui_input(&p, ENGINE_BTN_UP, 0) == 0 && p.selected == 0);

    /* clicking a row selects it; clicks inside the panel are consumed */
    assert(party_ui_click(&p, 100, 70) == 1 && p.selected == 1);
    assert(party_ui_click(&p, 1, 1) == 0);
    assert(party_ui_click(&p, 10, 10) == 1);

    /* --- spell page ---------------------------------------------------- */
    assert(!p.spell_view);
    assert(party_ui_click(&p, 100, 40) == 1 && p.selected == 0);
    assert(party_ui_input(&p, ENGINE_BTN_SPELLS, 0) == 0 && p.spell_view);
    Clay_BeginLayout();
    party_ui_build(&p, &pal, 0, 0, 1);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(has_text(lp, "STATS") && has_text(lp, "SPELLS"));
    assert(has_text(lp, "1/4  S STATS  C CLOSE"));
    assert(has_text(lp, "CLERIC"));
    assert(has_text(lp, "LEVEL 1"));
    assert(has_text(lp, "BLESS") && has_text(lp, "MAGICAL STONE"));
    assert(!has_text(lp, "PROTECTION FROM EVIL")); /* line 9, below the fold */
    assert(!has_text(lp, "PSIONICS"));
    assert(!has_text(lp, "AID")); /* level 2 is below the fold too */
    assert(!has_text(lp, "STR 20"));  /* the sheet is replaced */
    assert(find_text(lp, "CLERIC")->y < find_text(lp, "LEVEL 1")->y);
    assert(find_text(lp, "LEVEL 1")->y < find_text(lp, "BLESS")->y);
    /* the rows live in the sheet interior */
    assert(find_text(lp, "BLESS")->x >= 146 && find_text(lp, "BLESS")->y >= 55);

    /* page down twice reaches the bottom */
    assert(party_ui_input(&p, ENGINE_BTN_PAGE_DOWN, 0) == 0);
    assert(party_ui_input(&p, ENGINE_BTN_PAGE_DOWN, 0) == 0);
    assert(p.spell_scroll == 10 && p.spell_view);
    Clay_BeginLayout();
    party_ui_build(&p, &pal, 0, 0, 1);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(!has_text(lp, "CLERIC"));
    assert(has_text(lp, "PSIONICS") && has_text(lp, "DETONATE"));
    assert(has_text(lp, "MIND BLANK") && has_text(lp, "HOLD PERSON"));
    assert(has_text(lp, "LEVEL 2"));
    assert(find_text(lp, "PSIONICS")->y > find_text(lp, "HOLD PERSON")->y);

    /* the wheel scrolls three rows; page-up moves back */
    assert(party_ui_input(&p, 0, 1) == 0 && p.spell_scroll == 7);
    Clay_BeginLayout();
    party_ui_build(&p, &pal, 0, 0, 1);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(has_text(lp, "PROTECTION FROM EVIL"));
    assert(!has_text(lp, "PSIONICS") && !has_text(lp, "CLERIC"));
    assert(party_ui_input(&p, ENGINE_BTN_PAGE_UP, 0) == 0);
    assert(p.spell_scroll == 2);
    assert(party_ui_input(&p, ENGINE_BTN_PAGE_UP, 0) == 0);
    assert(party_ui_input(&p, ENGINE_BTN_PAGE_UP, 0) == 0);
    assert(p.spell_scroll == 0);

    /* the scrollbar gutter pages towards the click */
    assert(party_ui_click(&p, 284, 147) == 1 && p.spell_scroll == 5);
    assert(party_ui_click(&p, 284, 58) == 1 && p.spell_scroll == 0);

    /* tabs switch the sheet back and forth */
    assert(party_ui_click(&p, 100 + 2, 21 + 2) == 1 && !p.spell_view);
    Clay_BeginLayout();
    party_ui_build(&p, &pal, 0, 0, 1);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(has_text(lp, "HP 20/20") && has_text(lp, "STR 20"));
    assert(!has_text(lp, "LEVEL 1"));
    assert(has_text(lp, "1/4  S SPELLS  C CLOSE"));
    {
        int portraits = 0;
        for (i = 0; i < lp->n; i++)
            if (lp->cmd[i].kind == UI_CMD_IMAGE9 &&
                lp->cmd[i].image == &sprites[20000].bm && lp->cmd[i].w == 39 &&
                lp->cmd[i].h == 93)
                portraits++;
        assert(portraits == 1);
    }
    assert(party_ui_click(&p, 138 + 2, 21 + 2) == 1 && p.spell_view);
    Clay_BeginLayout();
    party_ui_build(&p, &pal, 0, 0, 1);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(has_text(lp, "CLERIC"));

    /* a preserver shows his own school; selection resets the scroll */
    assert(party_ui_click(&p, 100, 70) == 1 && p.selected == 1);
    assert(p.spell_scroll == 0 && p.spell_view);
    Clay_BeginLayout();
    party_ui_build(&p, &pal, 0, 0, 1);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(has_text(lp, "PRESERVER") && has_text(lp, "MAGIC MISSILE"));
    assert(!has_text(lp, "CLERIC") && !has_text(lp, "PSIONICS"));
    assert(has_text(lp, "2/4  S STATS  C CLOSE"));

    /* a druid's priest page is labelled DRUID */
    assert(party_ui_click(&p, 100, 90) == 1 && p.selected == 2);
    Clay_BeginLayout();
    party_ui_build(&p, &pal, 0, 0, 1);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(has_text(lp, "DRUID") && has_text(lp, "BLESS"));
    assert(!has_text(lp, "CLERIC") && !has_text(lp, "LEVEL 2"));

    /* a member with no known powers gets the empty page */
    assert(party_ui_click(&p, 100, 113) == 1 && p.selected == 3);
    Clay_BeginLayout();
    party_ui_build(&p, &pal, 0, 0, 1);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(has_text(lp, "NO SPELLS"));
    assert(!has_text(lp, "CLERIC") && !has_text(lp, "PSIONICS"));

    /* live refresh: a dead member comes back with HP */
    world.party[2].hp = 7;
    party_ui_refresh(&p, &world);
    assert(p.member[2].hp == 7 && !p.member[2].dead);

    assert(party_ui_input(&p, ENGINE_BTN_CANCEL, 0) == 1);
    party_ui_close(&p);
    assert(!p.open);

    printf("test_party_ui: ok (sliced frame/panel kit, 4 rows, stats, "
           "selection, cursor)\n");
    return 0;
}
