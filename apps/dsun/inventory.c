/* inventory.c — Clay inventory page as an overlay window over the DS1 items.
 *
 * The grid cells are BMP 12000 stone plaques (transparent centre) with the
 * item icon over the middle. The detail panel comes from the hand-sliced skin
 * kit (BMP 10000 relief + a flat card); the item name sits on the panel's
 * original plaque. The window floats over the still-rendered world; the
 * HUD's left band selects the member.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "inventory.h"

#include "clay.h"

#include "engine/uicmd_clay.h"

#include "ui_canvas.h"

#include <stdio.h>
#include <string.h>

/* The page is an overlay window over the world; the HUD's left band is its
 * member selector. The window is a flat card; the item grid keeps the
 * original BMP 12000 plaques and the detail keeps the BMP 10000 relief. */
#define WINDOW_X 48
#define WINDOW_Y 20
#define WINDOW_W 288
#define WINDOW_H 176

/* Header: screen title, member name, item count. */
#define HEAD_X (WINDOW_X + 10)
#define HEAD_Y (WINDOW_Y + 6)
#define HEAD_W (WINDOW_W - 20)
#define HEAD_H 11

/* 4x4 plaques of 24px + 2px between them. */
#define GRID_X (WINDOW_X + 10)
#define GRID_Y (WINDOW_Y + 22)
#define CELL 24
#define GAP 2
#define COLS 4
#define ROWS 4
#define HINT_Y (GRID_Y + ROWS * CELL + (ROWS - 1) * GAP + 4)

/* Detail card (BMP 10000); its plaque holds the item name. */
#define DETAIL_X (WINDOW_X + 116)
#define DETAIL_Y (WINDOW_Y + 18)
#define DETAIL_W 164
#define DETAIL_H 145
#define DETAIL_L 26
#define DETAIL_T 22
#define DETAIL_R 26
#define DETAIL_B 30
#define DETAIL_IN_X (DETAIL_X + DETAIL_L)
#define DETAIL_IN_Y (DETAIL_Y + DETAIL_T)
#define DETAIL_IN_W (DETAIL_W - DETAIL_L - DETAIL_R)
#define PLATE_Y (DETAIL_Y + DETAIL_H - 20)

#define C_BG 17
#define C_BORDER 25
#define C_TEXT 26
#define C_ACCENT 45

static char g_name[64];
static char g_lines[4][64];
static char g_page[48];

static int inv_z = 1;

static const Clay_Color INV_CLEAR = {0, 0, 0, 0};

static const res_bitmap *art_bmp(const uiart *a, int id)
{
    const uiart_sprite *s = uiart_get(a, UIART_BMP, id);
    if (!s || !s->ok || !s->bm.px)
        return NULL;
    return &s->bm;
}

/* Resolve the original art once; the caller may have loaded it after init. */
static void skin_load(inventory_ui *inv)
{
    if (!inv || !inv->art)
        return;
    inv->bg = art_bmp(inv->art, 13001);
    inv->bg_art = (ui_nine_slice){inv->bg, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    inv->slot =
        (ui_nine_slice){art_bmp(inv->art, 12000), 8, 7, 8, 8, 0, 0, 0, 0, 0, 0};
    ui_skin_load(&inv->skin, inv->art);
}

static Clay_String clay_str(const char *s)
{
    Clay_String out;
    out.isStaticallyAllocated = false;
    out.length = s ? (int32_t)strlen(s) : 0;
    out.chars = s ? s : "";
    return out;
}

static const char *slot_name(int slot)
{
    static const char *worn[] = {
        "ARM",  "AMMO", "MISSILE", "HAND 0", "FINGER 0", "WAIST", "LEGS",
        "HEAD", "NECK", "CHEST",   "HAND 1", "FINGER 1", "CLOAK", "FOOT"};
    if (slot >= 0 && slot <= 13)
        return worn[slot];
    if (slot >= DS1_SLOT_PACK0 && slot <= DS1_SLOT_PACK_LAST)
        return "PACK";
    return "LOOSE";
}

static const res_bitmap *item_icon(const ds1_items *items, const ds1_item *item,
                                   const dsun_region_view *view)
{
    int bmp = item->icon;
    const res_bitmap *bm = view ? region_view_bmp(view, bmp) : NULL;
    if (!bm && item->id < 0 && view && view->sprites) {
        int oid = -item->id;
        if (oid <= view->max_sprite && view->sprites[oid].ok)
            bmp = view->sprites[oid].bmp;
        bm = region_view_bmp(view, bmp);
    }
    return bm;
}

static void add_entry(inventory_ui *inv, const ds1_items *items,
                      const dsun_region_view *view, int index, int chain)
{
    const ds1_item *it;
    inventory_entry *e;
    if (!inv || !items || inv->count >= INV_ENTRY_MAX)
        return;
    if (index < 0 || index >= items->nitems)
        return;
    it = &items->item[index];
    if (!it->id)
        return;
    e = &inv->entry[inv->count++];
    e->item = it;
    e->stats = ds1_items_stats(items, it);
    e->name = ds1_items_name(items, it);
    e->icon = item_icon(items, it, view);
    e->slot = it->slot;
    e->chain = chain;
    e->index = index;
}

void inventory_init(inventory_ui *inv, const res_bitmap *chrome,
                    const uiart *art)
{
    if (!inv)
        return;
    memset(inv, 0, sizeof(*inv));
    inv->art = art;
    inv->chrome = (ui_nine_slice){chrome, 12, 8, 12, 8, 1, 0, 0, 320, 58, 0};
    skin_load(inv);
}

void inventory_close(inventory_ui *inv)
{
    if (inv)
        inv->open = 0;
}

void inventory_open_member(inventory_ui *inv, const gpl_world *world,
                           const ds1_items *items, const dsun_region_view *view,
                           int member)
{
    const gpl_party_member *m;
    ds1_item_chain chains[DS1_CHAIN_COUNT];
    int idx = 0, i;

    if (!inv)
        return;
    inv->open = 1;
    inv->selected = 0;
    inv->count = 0;
    inv->member_index = 0;
    inv->member[0] = '\0';
    if (!world || !items || world->nparty <= 0)
        return;
    if (member >= 0 && member < world->nparty) {
        idx = member;
    } else {
        for (i = 0; i < world->nparty; i++)
            if (world->party[i].main) {
                idx = i;
                break;
            }
    }
    m = &world->party[idx];
    if (!m)
        return;
    inv->member_index = idx;
    snprintf(inv->member, sizeof(inv->member), "%s", m->name);
    if (ds1_party_inventory(items, m->combat, chains) > 0) {
        int c, k;
        for (c = 0; c < DS1_CHAIN_COUNT; c++)
            for (k = 0; k < chains[c].count; k++)
                add_entry(inv, items, view, chains[c].index[k], c);
    } else {
        int i;
        /* the fixture party has no chains: show the live equipment pool as
         * demo data (the real save uses the chains above) */
        for (i = 0; i < items->nitems && inv->count < INV_ENTRY_MAX; i++) {
            if (items->item[i].id == 0 ||
                items->item[i].slot > DS1_SLOT_PACK_LAST)
                continue;
            add_entry(inv, items, view, i, -1);
        }
    }
}

void inventory_open(inventory_ui *inv, const gpl_world *world,
                    const ds1_items *items, const dsun_region_view *view)
{
    inventory_open_member(inv, world, items, view, -1);
}

static void format_detail(inventory_ui *inv)
{
    const inventory_entry *e;
    const ds1_item1r *st;

    g_name[0] = '\0';
    memset(g_lines, 0, sizeof(g_lines));
    if (!inv || inv->count <= 0 || inv->selected < 0 ||
        inv->selected >= inv->count) {
        snprintf(g_name, sizeof(g_name), "NO ITEMS");
        snprintf(g_lines[0], sizeof(g_lines[0]), "PACK IS EMPTY");
        return;
    }
    e = &inv->entry[inv->selected];
    st = e->stats;
    snprintf(g_name, sizeof(g_name), "%s", e->name[0] ? e->name : "?");
    if (st) {
        snprintf(g_lines[0], sizeof(g_lines[0]), "WT %.1f  VAL %u",
                 st->weight / 10.0f, e->item->value);
        if (st->dice > 0 && st->sides > 0)
            snprintf(g_lines[1], sizeof(g_lines[1]), "DMG %dD%d%+d", st->dice,
                     st->sides, st->bonus);
        else if (st->base_ac != 0)
            snprintf(g_lines[1], sizeof(g_lines[1]), "AC %+d", st->base_ac);
        else
            snprintf(g_lines[1], sizeof(g_lines[1]), "CLASS %04X",
                     st->legal_class);
    } else {
        snprintf(g_lines[0], sizeof(g_lines[0]), "VAL %u", e->item->value);
    }
    snprintf(g_lines[2], sizeof(g_lines[2]), "SLOT %s", slot_name(e->slot));
    if (e->item->quantity > 1)
        snprintf(g_lines[3], sizeof(g_lines[3]), "QTY %u", e->item->quantity);
    else if (e->item->enchant)
        snprintf(g_lines[3], sizeof(g_lines[3]), "ENCHANT +%u",
                 e->item->enchant);
}

static void put_rect(int x, int y, int w, int h, Clay_Color fill,
                     Clay_Color border, int z, int *id)
{
    CLAY(CLAY_IDI("inv_r", (*id)++),
         {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(w * inv_z)),
                                CLAY_SIZING_FIXED((float)(h * inv_z))}},
          .backgroundColor = fill,
          .border = {.color = border,
                     .width = (Clay_BorderWidth){border.a ? inv_z : 0,
                                                 border.a ? inv_z : 0,
                                                 border.a ? inv_z : 0,
                                                 border.a ? inv_z : 0, 0}},
          .floating = {.offset = {(float)(x * inv_z), (float)(y * inv_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

static void custom_art(int x, int y, int w, int h, const ui_nine_slice *ns,
                       int z, int *id)
{
    if (!ns || !ns->image)
        return;
    CLAY(CLAY_IDI("inv_art", (*id)++),
         {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(w * inv_z)),
                                CLAY_SIZING_FIXED((float)(h * inv_z))}},
          .custom = {.customData = (void *)ns},
          .floating = {.offset = {(float)(x * inv_z), (float)(y * inv_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

void inventory_build(inventory_ui *inv, const engine_palette *pal, int mouse_x,
                     int mouse_y, int zoom)
{
    int visible, first, hover, id = 0;
    int z;
    Clay_Color bg, border, text, accent;

    if (!inv || !pal)
        return;
    z = zoom > 0 ? zoom : 1;
    inv_z = z;
    bg = ui_clay_color(pal, C_BG);
    border = ui_clay_color(pal, C_BORDER);
    text = ui_clay_color(pal, C_TEXT);
    accent = ui_clay_color(pal, C_ACCENT);
    skin_load(inv);
    first = (inv->selected / INV_SLOTS) * INV_SLOTS;
    visible = inv->count - first;
    if (visible > INV_SLOTS)
        visible = INV_SLOTS;
    if (visible < 0)
        visible = 0;
    if (inv->count <= 0)
        g_page[0] = '\0'; /* the detail card and plaque say the pack is empty */
    else
        snprintf(g_page, sizeof(g_page), "ITEMS %d-%d OF %d", first + 1,
                 first + visible, inv->count);
    format_detail(inv);
    hover = -1;
    if (mouse_x >= GRID_X && mouse_y >= GRID_Y) {
        int col = (mouse_x - GRID_X) / (CELL + GAP);
        int row = (mouse_y - GRID_Y) / (CELL + GAP);
        if (col >= 0 && col < COLS && row >= 0 && row < ROWS &&
            mouse_x - GRID_X - col * (CELL + GAP) < CELL &&
            mouse_y - GRID_Y - row * (CELL + GAP) < CELL)
            hover = first + row * COLS + col;
    }

    CLAY(CLAY_ID("inv_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
          .backgroundColor = {0, 0, 0, 0}})
    {
        /* the overlay window: a flat card over the still-rendered world */
        put_rect(WINDOW_X, WINDOW_Y, WINDOW_W, WINDOW_H, bg, border, 0, &id);
        put_rect(WINDOW_X + 1, WINDOW_Y + 1, WINDOW_W - 2, 2, accent, INV_CLEAR,
                 1, &id);

        CLAY(CLAY_ID("inv_head"),
             {.layout = {.sizing = {CLAY_SIZING_FIXED(HEAD_W * inv_z),
                                    CLAY_SIZING_FIXED(HEAD_H * inv_z)},
                         .childGap = 8 * inv_z,
                         .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                         .layoutDirection = CLAY_LEFT_TO_RIGHT},
              .floating = {
                  .offset = {(float)(HEAD_X * inv_z), (float)(HEAD_Y * inv_z)},
                  .zIndex = 3,
                  .attachTo = CLAY_ATTACH_TO_ROOT}})
        {
            CLAY_TEXT(clay_str("INVENTORY"),
                      CLAY_TEXT_CONFIG({.textColor = accent,
                                        .fontId = UI_CMD_FONT_TITLE,
                                        .fontSize = 8,
                                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
            CLAY_TEXT(clay_str(inv->member),
                      CLAY_TEXT_CONFIG({.textColor = text,
                                        .fontId = UI_CMD_FONT_BODY,
                                        .fontSize = 9,
                                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
            CLAY(CLAY_ID("inv_head_gap"),
                 {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                        CLAY_SIZING_FIXED(1 * inv_z)}}})
            {
            }
            CLAY_TEXT(clay_str(g_page),
                      CLAY_TEXT_CONFIG({.textColor = text,
                                        .fontId = UI_CMD_FONT_BODY,
                                        .fontSize = 9,
                                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }

        CLAY(CLAY_ID("inv_grid"),
             {.layout =
                  {.sizing = {CLAY_SIZING_FIXED(
                                  (COLS * CELL + (COLS - 1) * GAP) * inv_z),
                              CLAY_SIZING_FIXED(
                                  (ROWS * CELL + (ROWS - 1) * GAP) * inv_z)},
                   .childGap = GAP * inv_z,
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
              .floating = {
                  .offset = {(float)(GRID_X * inv_z), (float)(GRID_Y * inv_z)},
                  .zIndex = 2,
                  .attachTo = CLAY_ATTACH_TO_ROOT}})
        {
            int row, col;
            for (row = 0; row < ROWS; row++) {
                CLAY(CLAY_IDI("inv_row", row),
                     {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                            CLAY_SIZING_FIXED(CELL * inv_z)},
                                 .childGap = GAP * inv_z,
                                 .layoutDirection = CLAY_LEFT_TO_RIGHT}})
                {
                    for (col = 0; col < COLS; col++) {
                        int idx = row * COLS + col;
                        int sel = first + idx == inv->selected && idx < visible;
                        const inventory_entry *e =
                            idx < visible ? &inv->entry[first + idx] : NULL;
                        CLAY(CLAY_IDI("inv_slot", idx),
                             {.layout =
                                  {.sizing = {CLAY_SIZING_FIXED(CELL * inv_z),
                                              CLAY_SIZING_FIXED(CELL * inv_z)},
                                   .childAlignment = {CLAY_ALIGN_X_CENTER,
                                                      CLAY_ALIGN_Y_CENTER}},
                              .backgroundColor = bg,
                              .border = {.color =
                                             (sel || hover == first + idx) &&
                                                     idx < visible
                                                 ? accent
                                                 : border,
                                         .width = (Clay_BorderWidth){
                                             inv_z, inv_z, inv_z, inv_z, 0}}})
                        {
                            if (inv->slot.image)
                                CLAY(CLAY_IDI("inv_slot_art", idx),
                                     {.layout = {.sizing = {CLAY_SIZING_FIXED(
                                                                CELL * inv_z),
                                                            CLAY_SIZING_FIXED(
                                                                CELL * inv_z)}},
                                      .custom = {.customData = &inv->slot}})
                                {
                                }
                            if (e && e->icon) {
                                inv->icon[idx] = (ui_nine_slice){
                                    e->icon, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
                                CLAY(
                                    CLAY_IDI("inv_icon", idx),
                                    {.layout = {.sizing = {CLAY_SIZING_FIXED(
                                                               16 * inv_z),
                                                           CLAY_SIZING_FIXED(
                                                               16 * inv_z)}},
                                     .custom = {.customData = &inv->icon[idx]}})
                                {
                                }
                            }
                        }
                    }
                }
            }
        }

        if (!ui_skin_panel(&inv->skin, DETAIL_X, DETAIL_Y, DETAIL_W, DETAIL_H,
                           bg, z, 1, &id))
            put_rect(DETAIL_X, DETAIL_Y, DETAIL_W, DETAIL_H, bg, border, 1,
                     &id);
        CLAY(CLAY_ID("inv_detail"),
             {.layout = {.sizing = {CLAY_SIZING_FIXED(DETAIL_IN_W * inv_z),
                                    CLAY_SIZING_FIT(0)},
                         .layoutDirection = CLAY_TOP_TO_BOTTOM},
              .floating = {.offset = {(float)((DETAIL_IN_X + 2) * inv_z),
                                      (float)((DETAIL_IN_Y + 2) * inv_z)},
                           .zIndex = 3,
                           .attachTo = CLAY_ATTACH_TO_ROOT}})
        {
            int i;
            for (i = 0; i < 4; i++) {
                if (!g_lines[i][0])
                    continue;
                CLAY_TEXT(clay_str(g_lines[i]),
                          CLAY_TEXT_CONFIG({.textColor = text,
                                            .fontId = UI_CMD_FONT_BODY,
                                            .fontSize = 9,
                                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
        CLAY(CLAY_ID("inv_plate"),
             {.layout = {.sizing = {CLAY_SIZING_FIXED(DETAIL_IN_W * inv_z),
                                    CLAY_SIZING_FIXED(9 * inv_z)},
                         .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                            .y = CLAY_ALIGN_Y_CENTER}},
              .clip = {.horizontal = true, .vertical = true},
              .floating = {.offset = {(float)(DETAIL_IN_X * inv_z),
                                      (float)(PLATE_Y * inv_z)},
                           .zIndex = 3,
                           .attachTo = CLAY_ATTACH_TO_ROOT}})
        {
            CLAY_TEXT(clay_str(g_name),
                      CLAY_TEXT_CONFIG({.textColor = accent,
                                        .fontId = UI_CMD_FONT_BODY,
                                        .fontSize = 9,
                                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }

        CLAY(CLAY_ID("inv_hint"),
             {.layout = {.sizing = {CLAY_SIZING_FIXED(
                                        (COLS * CELL + (COLS - 1) * GAP) *
                                        inv_z),
                                    CLAY_SIZING_FIT(0)},
                         .layoutDirection = CLAY_TOP_TO_BOTTOM},
              .floating = {
                  .offset = {(float)(GRID_X * inv_z), (float)(HINT_Y * inv_z)},
                  .zIndex = 3,
                  .attachTo = CLAY_ATTACH_TO_ROOT}})
        {
            if (inv->count <= 0) {
                CLAY_TEXT(clay_str("ARROWS SELECT"),
                          CLAY_TEXT_CONFIG({.textColor = text,
                                            .fontId = UI_CMD_FONT_BODY,
                                            .fontSize = 9,
                                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
                CLAY_TEXT(clay_str("ESC CLOSE"),
                          CLAY_TEXT_CONFIG({.textColor = text,
                                            .fontId = UI_CMD_FONT_BODY,
                                            .fontSize = 9,
                                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
            } else {
                CLAY_TEXT(clay_str("ARROWS SELECT"),
                          CLAY_TEXT_CONFIG({.textColor = text,
                                            .fontId = UI_CMD_FONT_BODY,
                                            .fontSize = 9,
                                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
                CLAY_TEXT(clay_str("D DROP   ESC CLOSE"),
                          CLAY_TEXT_CONFIG({.textColor = text,
                                            .fontId = UI_CMD_FONT_BODY,
                                            .fontSize = 9,
                                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }

        put_rect(mouse_x - 1, mouse_y - 1, 3, 3, accent, accent, 100, &id);
    }
}

int inventory_input(inventory_ui *inv, uint32_t pressed)
{
    int visible;
    if (!inv || !inv->open)
        return 0;
    if (pressed & ENGINE_BTN_CANCEL)
        return 1;
    visible = inv->count;
    if (visible <= 0)
        return 0;
    if (pressed & ENGINE_BTN_LEFT)
        inv->selected--;
    else if (pressed & ENGINE_BTN_RIGHT)
        inv->selected++;
    else if (pressed & ENGINE_BTN_UP)
        inv->selected -= COLS;
    else if (pressed & ENGINE_BTN_DOWN)
        inv->selected += COLS;
    if (inv->selected < 0)
        inv->selected = 0;
    if (inv->selected >= visible)
        inv->selected = visible - 1;
    return 0;
}

int inventory_click(inventory_ui *inv, int x, int y)
{
    int first, visible, col, row, idx;
    if (!inv || !inv->open)
        return 0;
    first = (inv->selected / INV_SLOTS) * INV_SLOTS;
    visible = inv->count - first;
    if (visible > INV_SLOTS)
        visible = INV_SLOTS;
    col = (x - GRID_X) / (CELL + GAP);
    row = (y - GRID_Y) / (CELL + GAP);
    if (x < GRID_X || y < GRID_Y || col < 0 || col >= COLS || row < 0 ||
        row >= ROWS)
        return 1;
    if (x - GRID_X - col * (CELL + GAP) >= CELL ||
        y - GRID_Y - row * (CELL + GAP) >= CELL)
        return 1;
    idx = row * COLS + col;
    if (idx < visible)
        inv->selected = first + idx;
    return 1;
}

int inventory_drop(inventory_ui *inv, gpl_world *world, ds1_items *items,
                   const dsun_region_view *view)
{
    inventory_entry *e;
    gpl_party_member *m;
    if (!inv || !inv->open || inv->count <= 0 || inv->selected < 0 ||
        inv->selected >= inv->count)
        return 0;
    e = &inv->entry[inv->selected];
    if (e->chain < 0) {
        int i;
        for (i = inv->selected; i + 1 < inv->count; i++)
            inv->entry[i] = inv->entry[i + 1];
        inv->count--;
        if (inv->selected >= inv->count && inv->selected > 0)
            inv->selected--;
        return 1;
    }
    if (!world || !items || world->nparty <= 0)
        return 0;
    m = &world->party[inv->member_index];
    if (!m || inv->member_index >= world->nparty)
        m = gpl_world_main(world);
    if (!m || !ds1_items_unlink(items, m->combat, e->chain, e->index))
        return 0;
    inventory_open(inv, world, items, view);
    return 1;
}
