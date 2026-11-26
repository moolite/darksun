/* party.h — the Clay party/character roster screen.
 *
 * A read-only detail page fed by the live world party: portraits, names,
 * HP/max, AC, level and the six stats. Arrow keys or clicks move the
 * selection; C/Esc closes. The panel uses the recorded dialogue band as its
 * 9-slice skin, like the inventory.
 */
#ifndef DSUN_PARTY_H
#define DSUN_PARTY_H

#include "engine/gplworld.h"
#include "engine/platform.h"
#include "engine/res.h"
#include "engine/uiart.h"
#include "engine/uicmd.h"

#define PARTY_UI_MAX 8

typedef struct party_member_view {
    const char *name; /* into the world party (stable during the pass) */
    int hp, max_hp, ac, level;
    uint8_t stats[6];
    int main;
    int dead;
    int figure;
    const res_bitmap *figure_bm;
    ui_nine_slice face; /* figure cropped into the row */
    char hp_line[48];
    char stats_line[72];
} party_member_view;

typedef struct party_ui {
    int open, selected, count;
    party_member_view member[PARTY_UI_MAX];
    const uiart *art; /* figure lookup; may be NULL */
    ui_nine_slice chrome;
} party_ui;

/* `chrome` is the dialogue band art (BMP 3007), or NULL for a plain panel. */
void party_ui_init(party_ui *p, const res_bitmap *chrome, const uiart *art);

void party_ui_open(party_ui *p, const gpl_world *w);
/* Refresh the live values (HP changes while the screen is open). */
void party_ui_refresh(party_ui *p, const gpl_world *w);
void party_ui_close(party_ui *p);

/* Build the Clay tree between dsun_shell_begin/end. */
void party_ui_build(party_ui *p, const engine_palette *pal, int mouse_x,
                    int mouse_y, int zoom);

/* Edge-triggered buttons: Up/Down move the selection, Cancel closes.
 * Returns 1 when the screen should close. */
int party_ui_input(party_ui *p, uint32_t pressed);

/* Select the row under the point; returns 1 when the click is inside the
 * panel (consumed). */
int party_ui_click(party_ui *p, int mx, int my);

#endif
