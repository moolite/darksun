/* party.h — the Clay party/character roster screen.
 *
 * A master-detail page fed by the live world party. The left column lists
 * the members (face crop, name, HP bar) and scrolls with the selection; the
 * right panel is the character sheet: the standing portrait, HP/AC/LV/PSP
 * and the six stats. The panel and frame come from the hand-sliced original
 * art kit (BMP 10000 relief over a flat card, BMP 10003 corners plus tiled
 * edge strips); the backdrop is BMP 13001 and the faces are BMP
 * 20000+figure. Arrow keys or clicks move the selection; C/Esc closes.
 */
#ifndef DSUN_PARTY_H
#define DSUN_PARTY_H

#include "engine/gplworld.h"
#include "engine/platform.h"
#include "engine/res.h"
#include "engine/uiart.h"
#include "engine/uicmd.h"
#include "ui_skin.h"

#define PARTY_UI_MAX 8
#define PARTY_SPELL_LINES 160

/* One row of the spell page: a school heading, a level label or a spell. */
enum { PARTY_SPELL_SCHOOL = 1, PARTY_SPELL_LEVEL, PARTY_SPELL_ITEM };

typedef struct party_spell_line {
    uint8_t kind;  /* PARTY_SPELL_* */
    uint8_t level; /* spell level (0 for school/psionic rows) */
    char text[44]; /* heading, "LEVEL n", or the spell name */
} party_spell_line;

typedef struct party_member_view {
    const char *name; /* into the world party (stable during the pass) */
    int hp, max_hp, ac, level;
    int psp, max_psp;
    uint8_t stats[6];
    int main;
    int dead;
    int figure;
    const res_bitmap *figure_bm;
    ui_nine_slice face; /* face crop for the roster row */
    char head[4][28];   /* HP / AC / LV / PSP lines */
    int nhead;
    char stat[6][20];                          /* STR .. CHA */
    party_spell_line spell[PARTY_SPELL_LINES]; /* grouped known powers */
    int nspell;
} party_member_view;

typedef struct party_ui {
    int open, selected, count, first; /* first = first visible roster row */
    int spell_view;   /* 1 = the detail page shows the spell list */
    int spell_scroll; /* first visible spell line (whole-line scroll) */
    party_member_view member[PARTY_UI_MAX];
    const uiart *art; /* figure and skin lookup; may be NULL */
    const res_bitmap *bg;
    ui_nine_slice bg_art; /* the backdrop descriptor */
    ui_skin skin;         /* sliced frame + panel */
    ui_nine_slice chrome; /* fallback dialogue band */
    ui_nine_slice portrait;
    int has_portrait;
    char hint[48];
} party_ui;

/* `chrome` is the dialogue band art (BMP 3007), or NULL for a plain panel.
 * `art` supplies the original UI skin; NULL keeps the flat fallback. */
void party_ui_init(party_ui *p, const res_bitmap *chrome, const uiart *art);

void party_ui_open(party_ui *p, const gpl_world *w);
/* Refresh the live values (HP changes while the screen is open). */
void party_ui_refresh(party_ui *p, const gpl_world *w);
void party_ui_close(party_ui *p);

/* Build the Clay tree between dsun_shell_begin/end. */
void party_ui_build(party_ui *p, const engine_palette *pal, int mouse_x,
                    int mouse_y, int zoom);

/* Edge-triggered buttons: Up/Down move the selection, S switches the
 * stats/spell page, PageUp/PageDown scroll it, Cancel closes. `wheel` is the
 * raw wheel notches for this poll (+1 = away from the user) and only moves
 * the spell page. Returns 1 when the screen should close. */
int party_ui_input(party_ui *p, uint32_t pressed, int wheel);

/* Select the row under the point; returns 1 when the click is inside the
 * screen (consumed). */
int party_ui_click(party_ui *p, int mx, int my);

#endif
