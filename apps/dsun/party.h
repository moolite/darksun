/* party.h — the Clay party/character page.
 *
 * A character sheet fed by the live world party, drawn as an overlay window
 * over the still-rendered world. The BMP 10000 sheet (hand-sliced relief over
 * a flat card) holds the standing portrait (BMP 20000+figure), HP/AC/LV/PSP
 * and the six stats; the STATS/SPELLS/SKILLS tabs switch the page. The HUD's
 * left band is the member selector; arrow keys move the page member; C/Esc
 * closes.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef DSUN_PARTY_H
#define DSUN_PARTY_H

#include "engine/gplworld.h"
#include "engine/platform.h"
#include "engine/res.h"
#include "engine/uiart.h"
#include "engine/uicmd.h"
#include "ui_skin.h"

#define PARTY_UI_MAX 8
#define PARTY_LIST_LINES 160

/* Detail page: the character sheet, grouped known powers, or derived skills. */
enum { PARTY_PAGE_STATS = 0, PARTY_PAGE_SPELLS, PARTY_PAGE_SKILLS };

/* One row of a list page: a group heading, a level label or an item row. */
enum { PARTY_LINE_HEADING = 1, PARTY_LINE_LABEL, PARTY_LINE_ITEM };

typedef struct party_list_line {
    uint8_t kind;  /* PARTY_LINE_* */
    char text[44]; /* heading, "LEVEL n", spell name or skill row */
} party_list_line;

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
    char stat[6][20];                        /* STR .. CHA */
    party_list_line spell[PARTY_LIST_LINES]; /* grouped known powers */
    int nspell;
    party_list_line skill[PARTY_LIST_LINES]; /* derived skills/abilities */
    int nskill;
} party_member_view;

typedef struct party_ui {
    int open, selected, count; /* selected = the band/page member */
    int page;                  /* PARTY_PAGE_* */
    int spell_scroll;          /* first visible spell line */
    int skill_scroll;          /* first visible skill line */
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
/* Refresh the live values (HP changes while the page is open). */
void party_ui_refresh(party_ui *p, const gpl_world *w);
void party_ui_close(party_ui *p);

/* Select the page member (the HUD left band calls this). */
void party_ui_select(party_ui *p, int idx);

/* Build the Clay tree between dsun_shell_begin/end. */
void party_ui_build(party_ui *p, const engine_palette *pal, int mouse_x,
                    int mouse_y, int zoom);

/* Edge-triggered buttons: Up/Down move the selection, S opens/closes the
 * spell page, K the skills page, PageUp/PageDown scroll the active list,
 * Cancel closes. `wheel` is the raw wheel notches for this poll (+1 = away
 * from the user) and scrolls the active list too. Returns 1 when the screen
 * should close. */
int party_ui_input(party_ui *p, uint32_t pressed, int wheel);

/* Handle the page's own clicks (tabs, scrollbar, window); returns 1 when
 * the click is inside the page (consumed). */
int party_ui_click(party_ui *p, int mx, int my);

#endif
