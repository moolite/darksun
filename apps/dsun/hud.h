/* hud.h — the in-world HUD (party strip + action bar) as a Clay screen.
 *
 * The app fills the snapshot from the live world/party/combat models and the
 * retained action list, then hud_build() lays it out on the **window canvas**
 * (384x216), not the centered 320x200 game viewport: the party strip hugs the
 * window's left edge, the action bar its bottom edge and the screen buttons
 * its top-right corner, so the extra margins carry the UI instead of the
 * world. Colours are palette indices from the app's ui context, so widget
 * states (main, hover, armed, dead) are pure palette swaps. The resulting
 * display list is drawn natively by SDL_GPU or replayed into the canvas by
 * ui_cmd_render.
 */
#ifndef DSUN_HUD_H
#define DSUN_HUD_H

#include "engine/ui.h"
#include "engine/uicmd.h"
#include "ui_canvas.h"

#define DSUN_HUD_PARTY_MAX 4
#define DSUN_HUD_SLOTS 16 /* visible action-bar slots */

/* Persistent screen buttons (window top-right, visible with the party strip).
 * The app and the builder share the hit boxes; the coordinates are window
 * canvas cells, not game-frame cells. */
#define HUD_BTN_W 36
#define HUD_BTN_H 14
#define HUD_BTN_Y 2
#define HUD_BTN_GAP 2
#define HUD_BTN_INV_X (DSUN_UI_W - 2 - HUD_BTN_W)
#define HUD_BTN_PARTY_X (HUD_BTN_INV_X - HUD_BTN_GAP - HUD_BTN_W)

enum { HUD_BUTTON_NONE = 0, HUD_BUTTON_PARTY, HUD_BUTTON_INVENTORY };

/* Which screen button is under the window point, or HUD_BUTTON_NONE. */
int hud_button_at(int mx, int my);
#define DSUN_HUD_NAME 48
#define DSUN_HUD_LABEL 16

typedef struct dsun_hud_slot {
    const char *name;
    int hp, max_hp;
    int main;
    int dead;
    int clickable;
    int hover;
    const res_bitmap *figure;
    ui_nine_slice face; /* standing portrait cropped into the slot */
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
