/* hud.h — the in-world HUD (party strip + action bar) as a Clay screen.
 *
 * The app fills the snapshot from the live world/party/combat models and the
 * retained action list, then hud_build() lays it out in the same 320x200
 * cells the engine UI used. Colours are palette indices from the app's ui
 * context, so widget states (main, hover, armed, dead) are pure palette
 * swaps. The resulting display list is drawn natively by SDL_GPU or replayed
 * into the frame by ui_cmd_render.
 */
#ifndef DSUN_HUD_H
#define DSUN_HUD_H

#include "engine/ui.h"
#include "engine/uicmd.h"

#define DSUN_HUD_PARTY_MAX 4
#define DSUN_HUD_SLOTS 16 /* visible action-bar slots */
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
 * metrics used for the tooltip box. Does nothing when both parts are off. */
void hud_build(dsun_hud *h, const engine_palette *pal, const ui *u);

#endif
