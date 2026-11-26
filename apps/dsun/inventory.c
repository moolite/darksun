/* inventory.c — Clay inventory screen over the DS1 item model. */
#include "inventory.h"

#include "clay.h"

#include "engine/uicmd_clay.h"

#include <stdio.h>
#include <string.h>

#define PANEL_X 2
#define PANEL_Y 2
#define PANEL_W 316
#define PANEL_H 196
#define GRID_X 14
#define GRID_Y 24
#define CELL 32
#define GAP 2
#define COLS 4
#define ROWS 4
#define DETAIL_X 154
#define DETAIL_Y 24
#define DETAIL_W 152

#define C_BG 17
#define C_BORDER 25
#define C_TEXT 26
#define C_ACCENT 45

static char g_name[64];
static char g_lines[4][64];
static char g_hint[80];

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

void inventory_init(inventory_ui *inv, const res_bitmap *chrome)
{
    if (!inv)
        return;
    memset(inv, 0, sizeof(*inv));
    inv->chrome = (ui_nine_slice){chrome, 12, 8, 12, 8, 1, 0, 0, 320, 58};
}

void inventory_close(inventory_ui *inv)
{
    if (inv)
        inv->open = 0;
}

void inventory_open(inventory_ui *inv, const gpl_world *world,
                    const ds1_items *items, const dsun_region_view *view)
{
    const gpl_party_member *m;
    ds1_item_chain chains[DS1_CHAIN_COUNT];

    if (!inv)
        return;
    inv->open = 1;
    inv->selected = 0;
    inv->count = 0;
    inv->member[0] = '\0';
    if (!world || !items || world->nparty <= 0)
        return;
    m = gpl_world_main((gpl_world *)world);
    if (!m)
        m = &world->party[0];
    if (!m)
        return;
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

static void format_detail(inventory_ui *inv)
{
    const inventory_entry *e;
    const ds1_item1r *st;

    g_name[0] = '\0';
    memset(g_lines, 0, sizeof(g_lines));
    if (!inv || inv->count <= 0 || inv->selected < 0 ||
        inv->selected >= inv->count) {
        snprintf(g_name, sizeof(g_name), "NO ITEMS");
        snprintf(g_lines[0], sizeof(g_lines[0]), "THE PACK IS EMPTY");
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

void inventory_build(inventory_ui *inv, const engine_palette *pal, int mouse_x,
                     int mouse_y, int zoom)
{
    int visible, first, idx;
    int z;
    Clay_Color bg = ui_clay_color(pal, C_BG);
    Clay_Color border = ui_clay_color(pal, C_BORDER);
    Clay_Color text = ui_clay_color(pal, C_TEXT);
    Clay_Color accent = ui_clay_color(pal, C_ACCENT);
    int has_chrome;

    if (!inv)
        return;
    z = zoom > 0 ? zoom : 1;
    first = (inv->selected / INV_SLOTS) * INV_SLOTS;
    visible = inv->count - first;
    if (visible > INV_SLOTS)
        visible = INV_SLOTS;
    if (visible < 0)
        visible = 0;
    if (inv->count <= 0)
        snprintf(g_hint, sizeof(g_hint), "NO ITEMS CARRIED   ESC CLOSE");
    else
        snprintf(g_hint, sizeof(g_hint),
                 "ITEMS %d-%d OF %d   ARROWS SELECT   D DROP   ESC CLOSE",
                 first + 1, first + visible, inv->count);
    format_detail(inv);
    has_chrome = inv->chrome.image != NULL;

    CLAY(CLAY_ID("inv_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                     .padding = CLAY_PADDING_ALL(2 * z)},
          .backgroundColor = {0, 0, 0, 0}}){
        CLAY(
            CLAY_ID("inv_panel"),
            {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                        .layoutDirection = CLAY_TOP_TO_BOTTOM},
             .backgroundColor = has_chrome ? (Clay_Color){0, 0, 0, 0} : bg,
             .border = has_chrome
                           ? (Clay_BorderElementConfig){0}
                           : (Clay_BorderElementConfig){.color = border,
                                                        .width =
                                                            (Clay_BorderWidth){
                                                                z, z, z, z, 0}},
             .custom = {.customData = has_chrome ? (void *)&inv->chrome : NULL},
             .clip = {.horizontal = true, .vertical = true}}){
            CLAY(CLAY_ID("inv_title"),
                 {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                        CLAY_SIZING_FIXED(20 * z)},
                             .padding = {12 * z, 12 * z, 6 * z, 0},
                             .childGap = 6 * z,
                             .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                             .layoutDirection = CLAY_LEFT_TO_RIGHT}}){
                CLAY_TEXT(clay_str("INVENTORY"),
                          CLAY_TEXT_CONFIG({.textColor = accent,
                                            .fontId = UI_CMD_FONT_TITLE,
                                            .fontSize = 8,
                                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
    CLAY(
        CLAY_ID("inv_spacer"),
        {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1 * z)}}})
    {
    }
    CLAY_TEXT(clay_str(inv->member),
              CLAY_TEXT_CONFIG({.textColor = text,
                                .fontId = UI_CMD_FONT_BODY,
                                .fontSize = 9,
                                .wrapMode = CLAY_TEXT_WRAP_NONE}));
}
CLAY(CLAY_ID("inv_main"),
     {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                 .padding = {12 * z, 12 * z, 2 * z, 0},
                 .childGap = 6 * z,
                 .layoutDirection = CLAY_LEFT_TO_RIGHT}})
{
    CLAY(CLAY_ID("inv_grid"),
         {.layout = {.sizing = {CLAY_SIZING_FIXED(
                                    (COLS * CELL + (COLS - 1) * GAP) * z),
                                CLAY_SIZING_GROW(0)},
                     .childGap = GAP * z,
                     .layoutDirection = CLAY_TOP_TO_BOTTOM}})
    {
        int row, col;
        for (row = 0; row < ROWS; row++) {
            CLAY(CLAY_IDI("inv_row", row),
                 {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                        CLAY_SIZING_FIXED(CELL * z)},
                             .childGap = GAP * z,
                             .layoutDirection = CLAY_LEFT_TO_RIGHT}})
            {
                for (col = 0; col < COLS; col++) {
                    int sel;
                    idx = row * COLS + col;
                    sel = idx == inv->selected - first && idx < visible;
                    CLAY(CLAY_IDI("inv_slot", idx),
                         {.layout = {.sizing = {CLAY_SIZING_FIXED(CELL * z),
                                                CLAY_SIZING_FIXED(CELL * z)},
                                     .childAlignment = {CLAY_ALIGN_X_CENTER,
                                                        CLAY_ALIGN_Y_CENTER}},
                          .backgroundColor = bg,
                          .border = {.color = sel ? accent : border,
                                     .width = (Clay_BorderWidth){
                                         (sel ? 2 : 1) * z, (sel ? 2 : 1) * z,
                                         (sel ? 2 : 1) * z, (sel ? 2 : 1) * z,
                                         0}}})
                    {
                        if (idx < visible && first + idx < inv->count &&
                            inv->entry[first + idx].icon) {
                            inv->icon[idx] =
                                (ui_nine_slice){inv->entry[first + idx].icon,
                                                0,
                                                0,
                                                0,
                                                0,
                                                0,
                                                0,
                                                0,
                                                0,
                                                0};
                            CLAY(CLAY_IDI("inv_icon", idx),
                                 {.layout =
                                      {.sizing = {CLAY_SIZING_FIXED(24 * z),
                                                  CLAY_SIZING_FIXED(24 * z)}},
                                  .custom = {.customData =
                                                 (void *)&inv->icon[idx]}})
                            {
                            }
                        }
                    }
                }
            }
        }
    }
    CLAY(CLAY_ID("inv_detail"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                     .padding = CLAY_PADDING_ALL(4 * z),
                     .childGap = 1 * z,
                     .layoutDirection = CLAY_TOP_TO_BOTTOM},
          .backgroundColor = bg,
          .border = {.color = border,
                     .width = (Clay_BorderWidth){z, z, z, z, 0}}})
    {
        int i;
        CLAY_TEXT(clay_str(g_name),
                  CLAY_TEXT_CONFIG({.textColor = accent,
                                    .fontId = UI_CMD_FONT_TITLE,
                                    .fontSize = 8,
                                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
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
}
CLAY(CLAY_ID("inv_hint"),
     {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(20 * z)},
                 .padding = {12 * z, 0, 2 * z, 8 * z}}})
{
    CLAY_TEXT(clay_str(g_hint),
              CLAY_TEXT_CONFIG({.textColor = text,
                                .fontId = UI_CMD_FONT_BODY,
                                .fontSize = 9,
                                .wrapMode = CLAY_TEXT_WRAP_NONE}));
}
}
CLAY(CLAY_ID("inv_cursor"), {.layout = {.sizing = {CLAY_SIZING_FIXED(3 * z),
                                                   CLAY_SIZING_FIXED(3 * z)}},
                             .backgroundColor = accent,
                             .floating = {.offset = {(float)(mouse_x * z) - z,
                                                     (float)(mouse_y * z) - z},
                                          .zIndex = 100,
                                          .attachTo = CLAY_ATTACH_TO_ROOT}})
{
}
}
(void)PANEL_X;
(void)PANEL_Y;
(void)PANEL_W;
(void)PANEL_H;
(void)GRID_X;
(void)GRID_Y;
(void)DETAIL_X;
(void)DETAIL_Y;
(void)DETAIL_W;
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
    m = gpl_world_main(world);
    if (!m)
        m = &world->party[0];
    if (!m || !ds1_items_unlink(items, m->combat, e->chain, e->index))
        return 0;
    inventory_open(inv, world, items, view);
    return 1;
}
