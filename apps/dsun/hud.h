/* hud.h — the persistent HUD in the two window side bands.
 *
 * The app fills the snapshot from the live world/party/combat models and the
 * retained action list, then hud_build() lays it out in the 32 px vertical
 * bands on the window canvas (384x216): the party portraits and their quick
 * HP info fill the left band, the screen buttons and the vertical action bar
 * the right one. The world is unobstructed between them. Colours are palette
 * indices from the app's ui context, so widget states (main, hover, armed,
 * dead) are pure palette swaps. The resulting display list is drawn natively
 * by SDL_GPU or replayed into the canvas by ui_cmd_render.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef DSUN_HUD_H
#define DSUN_HUD_H

#include "engine/ui.h"
#include "engine/uicmd.h"
#include "ui_canvas.h"

#define DSUN_HUD_PARTY_MAX 4
#define DSUN_HUD_SLOTS 16 /* action snapshot capacity */

/* Left band: portrait/quick-info slots (window canvas cells). */
#define HUD_PARTY_X 1
#define HUD_PARTY_Y 10
#define HUD_PARTY_W 30
#define HUD_PARTY_H 47
#define HUD_PARTY_STEP 49

/* Right band: the stacked screen buttons at the top and the vertical action
 * button column below them. The app and the builder share these hit boxes. */
#define HUD_BTN_X 352
#define HUD_BTN_W 32
#define HUD_BTN_H 14
#define HUD_BTN_Y 4
#define HUD_BTN_INV_Y 20

/* Vertical action buttons (right band). */
#define HUD_ACTION_X 359
#define HUD_ACTION_Y 40
#define HUD_ACTION_H 18
#define HUD_ACTION_STEP 19
#define HUD_ACTION_VISIBLE 9 /* 8 + More */

enum { HUD_BUTTON_NONE = 0, HUD_BUTTON_PARTY, HUD_BUTTON_INVENTORY };

/* Which screen button is under the window point, or HUD_BUTTON_NONE. */
int hud_button_at(int mx, int my);
#define DSUN_HUD_NAME 48
#define DSUN_HUD_LABEL 16

typedef struct dsun_hud_slot {
    const char *name;
    int hp, max_hp;
    int main;
    int selected; /* the overlay page's selected member */
    int dead;
    int clickable;
    int hover;
    const res_bitmap *figure;
    ui_nine_slice face; /* standing portrait cropped into the slot */
    char hp_text[8];    /* quick-info HP number under the bar */
    char info[48];      /* hover tooltip, e.g. "Gerakis HP 54/54" */
} dsun_hud_slot;

typedef struct dsun_hud_action {
    const char *name; /* full tooltip name */
    const char *label;
    const res_bitmap *icon;
    ui_nine_slice art; /* icon scaled into the 16x16 button interior */
    int armed;
    int more;
} dsun_hud_action;

typedef struct dsun_hud {
    int party_on, nparty;
    dsun_hud_slot party[DSUN_HUD_PARTY_MAX];
    int bar_on, nslots;
    dsun_hud_action slots[DSUN_HUD_SLOTS];
    int hover; /* action-bar slot under the pointer, -1 = none */
} dsun_hud;

void hud_clear(dsun_hud *h);
dsun_hud_slot *hud_add_party(dsun_hud *h);
dsun_hud_action *hud_add_action(dsun_hud *h);

/* Lay the HUD out into the current Clay frame. `pal` is the displayed game
 * palette and `u` supplies the UI ink/border colours and the bitmap text
 * metrics used for the tooltip box. `mouse_x/y` drive the screen-button
 * hover state. Does nothing when both parts are off. */
void hud_build(dsun_hud *h, const engine_palette *pal, const ui *u, int mouse_x,
               int mouse_y);

#endif
