/* test_inventory.c — the Clay inventory screen's display list.
 *
 * Builds three synthetic items with icons/stats, lays the screen out on the
 * 384x216 widescreen shell canvas, and asserts the guide-cut 12-piece frame,
 * the 8-piece panel
 * (4 tiled runs), the 12000 slots, title/member/detail text, the selected
 * border and the icon commands. Also exercises keyboard and mouse selection.
 * No game data or GPU is needed.
 */
#include "clay.h"

#include "engine/fonts.h"
#include "engine/uicmd.h"
#include "engine/uicmd_clay.h"
#include "inventory.h"
#include "ui_canvas.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W DSUN_UI_W
#define H DSUN_UI_H

#define C_BG 17
#define C_BORDER 25
#define C_TEXT 26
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

int main(void)
{
    static uint8_t clay_mem[8 * 1024 * 1024];
    static uint8_t chrome_px[320 * 58];
    static uint8_t skin_px[8 * 8];
    static uint8_t icon_px[16 * 16];
    static uiart_sprite sprites[12001];
    uiart art;
    engine_palette pal;
    gpl_font body, title;
    ui u;
    ui_cmd_list list;
    ui_cmd_list *lp = &list;
    uint8_t frame[W * H];
    res_bitmap chrome, icon, frame_bm, panel_bm, slot_bm;
    ds1_item item[3];
    ds1_item1r stats[3];
    inventory_ui inv;
    Clay_Arena arena;
    Clay_RenderCommandArray cmds;
    int i, image9 = 0, panel = 0, icons = 0, rects = 0, border1 = 0;
    int frame9 = 0, panel9 = 0, slot9 = 0;
    int frame_tiles = 0, panel_tiles = 0;

    make_palette(&pal);
    memset(&u, 0, sizeof(u));
    ui_init(&u, frame, W, H, W);
    assert(gpl_font_bind(&body, dsun_font_bitty, dsun_font_bitty_len) == 0);
    assert(gpl_font_bind(&title, dsun_font_anvil, dsun_font_anvil_len) == 0);
    ui_set_font(&u, &body);
    ui_set_title_font(&u, &title);

    memset(chrome_px, C_BG, sizeof(chrome_px));
    memset(&chrome, 0, sizeof(chrome));
    chrome.w = 320;
    chrome.h = 58;
    chrome.px = chrome_px;
    memset(skin_px, C_BORDER, sizeof(skin_px));
    memset(&frame_bm, 0, sizeof(frame_bm));
    frame_bm.w = 265;
    frame_bm.h = 178;
    frame_bm.px = skin_px;
    memset(&panel_bm, 0, sizeof(panel_bm));
    panel_bm.w = 210;
    panel_bm.h = 116;
    panel_bm.px = skin_px;
    memset(&slot_bm, 0, sizeof(slot_bm));
    slot_bm.w = 48;
    slot_bm.h = 47;
    slot_bm.px = skin_px;
    memset(sprites, 0, sizeof(sprites));
    sprites[10003].ok = 1;
    sprites[10003].bm = frame_bm;
    sprites[10000].ok = 1;
    sprites[10000].bm = panel_bm;
    sprites[12000].ok = 1;
    sprites[12000].bm = slot_bm;
    memset(&art, 0, sizeof(art));
    art.bmp = sprites;
    art.nbmp = 12001;
    memset(icon_px, C_ACCENT, sizeof(icon_px));
    memset(&icon, 0, sizeof(icon));
    icon.w = 16;
    icon.h = 16;
    icon.px = icon_px;

    memset(item, 0, sizeof(item));
    memset(stats, 0, sizeof(stats));
    item[0].id = -1;
    item[0].value = 45;
    item[0].slot = DS1_SLOT_HAND0;
    stats[0].weight = 20;
    stats[0].dice = 1;
    stats[0].sides = 8;
    item[1].id = -2;
    item[1].value = 10;
    item[1].slot = DS1_SLOT_CHEST;
    item[1].quantity = 2;
    stats[1].weight = 750;
    stats[1].base_ac = 1;
    item[2].id = -3;
    item[2].value = 3;
    item[2].slot = DS1_SLOT_PACK0;
    stats[2].weight = 5;

    inventory_init(&inv, &chrome, &art);
    assert(inv.skin.ready);
    inv.open = 1;
    inv.selected = 0;
    inv.count = 3;
    snprintf(inv.member, sizeof(inv.member), "Gerakis");
    inv.entry[0] = (inventory_entry){
        &item[0], &stats[0], "Long Sword", &icon, DS1_SLOT_HAND0, -1, 0};
    inv.entry[1] = (inventory_entry){
        &item[1], &stats[1], "Chest Armor", &icon, DS1_SLOT_CHEST, -1, 1};
    inv.entry[2] = (inventory_entry){
        &item[2], &stats[2], "Rations", &icon, DS1_SLOT_PACK0, -1, 2};

    arena = Clay_CreateArenaWithCapacityAndMemory(sizeof(clay_mem), clay_mem);
    assert(Clay_Initialize(arena, (Clay_Dimensions){W, H},
                           (Clay_ErrorHandler){ui_clay_error, NULL}) != NULL);
    Clay_SetMeasureTextFunction(ui_clay_measure, &u);

    Clay_BeginLayout();
    inventory_build(&inv, &pal, 64, 40, 1);
    cmds = Clay_EndLayout(0.0f);
    assert(cmds.length > 0);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(lp->n > 0 && !lp->overflow);

    for (i = 0; i < lp->n; i++) {
        const ui_cmd *c = &lp->cmd[i];
        if (c->kind == UI_CMD_IMAGE9) {
            image9++;
            if (c->image == &chrome && c->tile == 1 && c->src_h == 58)
                panel++;
            if (c->image == &sprites[10003].bm) {
                frame9++;
                frame_tiles += c->tile != 0;
            }
            if (c->image == &sprites[10000].bm) {
                panel9++;
                panel_tiles += c->tile != 0;
            }
            if (c->image == &sprites[12000].bm)
                slot9++;
            if (c->image == &icon)
                icons++;
        }
        if (c->kind == UI_CMD_RECT)
            rects++;
        if (c->kind == UI_CMD_BORDER && c->color == C_ACCENT &&
            c->edge_l == 1 && c->edge_t == 1)
            border1++;
        assert(c->x >= 0 && c->y >= 0);
        assert(c->x + c->w <= W && c->y + c->h <= H);
    }
    assert(has_text(lp, "INVENTORY"));
    assert(has_text(lp, "Gerakis"));
    assert(has_text(lp, "Long Sword"));
    assert(has_text(lp, "WT 2.0  VAL 45"));
    assert(has_text(lp, "DMG 1D8+0"));
    assert(has_text(lp, "SLOT HAND 0"));
    assert(has_text(lp, "ITEMS 1-3 OF 3"));
    assert(has_text(lp, "D DROP   ESC CLOSE"));
    assert(panel == 1);
    assert(frame9 == 12 && frame_tiles == 6);
    assert(panel9 == 8 && panel_tiles == 4);
    assert(slot9 == 16);
    assert(icons == 3);
    assert(image9 == 40);
    assert(rects >= 16);
    assert(border1 >= 1);

    /* keyboard: right moves to the second item; the detail follows */
    inventory_input(&inv, ENGINE_BTN_RIGHT);
    assert(inv.selected == 1);
    Clay_BeginLayout();
    inventory_build(&inv, &pal, 64, 40, 1);
    cmds = Clay_EndLayout(0.0f);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(has_text(lp, "Chest Armor"));
    assert(has_text(lp, "AC +1"));
    assert(has_text(lp, "QTY 2"));

    /* mouse: the third slot is a 24x24 cell after two 2px gaps */
    assert(inventory_click(&inv, 42 + 2 * (24 + 2) + 12, 36 + 12) == 1);
    assert(inv.selected == 2);

    /* demo drop removes the entry from the display */
    inv.selected = 0;
    assert(inventory_drop(&inv, NULL, NULL, NULL) == 1);
    assert(inv.count == 2);

    /* cancel is the close signal */
    assert(inventory_input(&inv, ENGINE_BTN_CANCEL) == 1);

    /* real-chain unlink: head and middle removal */
    {
        ds1_items it;
        uint8_t combat[58];
        memset(&it, 0, sizeof(it));
        memset(combat, 0, sizeof(combat));
        it.nitems = 3;
        it.item[0].id = -1;
        it.item[0].next = 1;
        it.item[1].id = -2;
        it.item[1].next = 2;
        it.item[2].id = -3;
        it.item[2].next = DS1_HANDLE_NONE;
        it.nhandles = 3;
        it.handle[0] = (ds1_handle){DS1_OBJ_ITEM, 0};
        it.handle[1] = (ds1_handle){DS1_OBJ_ITEM, 1};
        it.handle[2] = (ds1_handle){DS1_OBJ_ITEM, 2};
        combat[DS1_COMBAT_PACK] = 0;
        combat[DS1_COMBAT_PACK + 1] = 0;
        assert(ds1_items_unlink(&it, combat, DS1_CHAIN_PACK, 0) == 1);
        assert(combat[DS1_COMBAT_PACK] == 1);
        assert(it.item[0].next == DS1_HANDLE_NONE);
        assert(it.item[0].slot == DS1_SLOT_NONE);
        assert(ds1_items_unlink(&it, combat, DS1_CHAIN_PACK, 1) == 1);
        assert(combat[DS1_COMBAT_PACK] == 2);
        assert(it.item[1].slot == DS1_SLOT_NONE);
        assert(ds1_items_unlink(&it, combat, DS1_CHAIN_PACK, 2) == 1);
        assert(combat[DS1_COMBAT_PACK] == 0x0F);
        assert(combat[DS1_COMBAT_PACK + 1] == 0x27);
        assert(it.item[2].slot == DS1_SLOT_NONE);
    }

    printf("test_inventory: ok (sliced frame/panel kit, slot 9-slices, "
           "%d icons, %d rects)\n",
           icons, rects);
    return 0;
}
