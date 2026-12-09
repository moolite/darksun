/* inventory.h — the Clay inventory page.
 *
 * The page is a model plus a layout pass: inventory_open() fills entries from
 * a party member's three item chains (or, when the fixture party has no
 * chains, from the live item pool as demo equipment); arrows/mouse move the
 * selection; D unlinks the selected real item from its chain. It is an
 * overlay window over the still-rendered world; the HUD's left band selects
 * the member. The skin is the original interface art drawn through 9-slice
 * descriptors: BMP 12000 item plaques and the BMP 10000 detail panel. Item
 * icons come from the OJFF/BMP object tables.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef DSUN_INVENTORY_H
#define DSUN_INVENTORY_H

#include "engine/gplworld.h"
#include "engine/items.h"
#include "engine/map.h"
#include "engine/platform.h"
#include "engine/res.h"
#include "engine/uiart.h"
#include "engine/uicmd.h"
#include "ui_skin.h"

#define INV_ENTRY_MAX 32
#define INV_SLOTS 16

typedef struct inventory_entry {
    const ds1_item *item;
    const ds1_item1r *stats;
    const char *name;
    const res_bitmap *icon;
    int slot;  /* DS1_SLOT_* for the detail line */
    int chain; /* 0 worn, 1 weapons, 2 pack, -1 demo */
    int index; /* item pool index */
} inventory_entry;

typedef struct inventory_ui {
    int open;
    int selected;
    int count;
    int member_index; /* world party index the page is showing */
    int mouse_x, mouse_y;
    inventory_entry entry[INV_ENTRY_MAX];
    char member[32];
    const uiart *art; /* original skin lookup; may be NULL */
    const res_bitmap *bg;
    ui_nine_slice bg_art;          /* BMP 13001 backdrop */
    ui_skin skin;                  /* sliced frame + detail panel */
    ui_nine_slice slot;            /* BMP 12000 item plaque */
    ui_nine_slice chrome;          /* fallback dialogue band */
    ui_nine_slice icon[INV_SLOTS]; /* per-frame icon descriptors */
} inventory_ui;

/* `chrome` is the dialogue band art (BMP 3007); pass NULL for a plain box.
 * `art` supplies the original UI skin; NULL keeps the flat fallback. */
void inventory_init(inventory_ui *inv, const res_bitmap *chrome,
                    const uiart *art);

/* Open and fill from the main party member. `world`/`items` may be NULL
 * (empty screen). `view` supplies item icons and may be NULL. */
void inventory_open(inventory_ui *inv, const gpl_world *world,
                    const ds1_items *items, const dsun_region_view *view);

/* Open for a specific world party member (the HUD left band's selector);
 * -1 keeps the main member. */
void inventory_open_member(inventory_ui *inv, const gpl_world *world,
                           const ds1_items *items, const dsun_region_view *view,
                           int member);

void inventory_close(inventory_ui *inv);

/* Build the Clay tree. Call between dsun_shell_begin/end. */
void inventory_build(inventory_ui *inv, const engine_palette *pal, int mouse_x,
                     int mouse_y, int zoom);

/* Route one edge-triggered button mask. Returns 1 when the screen should
 * close (Cancel). */
int inventory_input(inventory_ui *inv, uint32_t pressed);

/* Select the slot under (x,y). Returns 1 when the click was inside. */
int inventory_click(inventory_ui *inv, int x, int y);

/* Unlink the selected real item from its chain (demo entries are removed
 * from the display only). Returns 1 when something was dropped. */
int inventory_drop(inventory_ui *inv, gpl_world *world, ds1_items *items,
                   const dsun_region_view *view);

#endif
