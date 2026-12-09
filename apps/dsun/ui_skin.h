/* ui_skin.h — the original-art widget kit, composed in Clay.
 *
 * The screens no longer draw whole interface bitmaps stretched to fit.
 * The kit slices the recorded art by hand (source rects below) and rebuilds
 * the frame/panel from native-size corner pieces plus tiled straight edges:
 * the corners stay as drawn, the edges repeat a clean strip instead of
 * smearing the centre ornament, and the panel interior is a flat card that
 * the relief surrounds.
 *
 * Pieces are plain ui_nine_slice descriptors (zero insets): corners are
 * drawn 1:1 at the layout size, edges tile the source sub-rect along their
 * run. The descriptors live in ui_skin, so they outlive the layout pass.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef DSUN_UI_SKIN_H
#define DSUN_UI_SKIN_H

#include "clay.h"

#include "engine/res.h"
#include "engine/uiart.h"
#include "engine/uicmd.h"

typedef struct ui_skin {
    int ready;
    /* Screen frame: BMP 10003 (265x178), cut at the GIMP guides
     * x=60/111/150/195, y=50/127.  The corner widths differ (60/70), and
     * the top/bottom centre ornaments are separate fixed pieces. */
    ui_nine_slice f_tl, f_tr, f_bl, f_br;
    ui_nine_slice f_top_l, f_top_m, f_top_r;
    ui_nine_slice f_bot_l, f_bot_m, f_bot_r;
    ui_nine_slice f_left, f_right;
    int f_lw, f_rw; /* corner widths, 60/70 */
    int f_th, f_bh; /* top/bottom corner heights, 50/51 */
    int f_mw;       /* top/bottom middle width, 39 */
    /* Character/item panel: BMP 10000 (210x116). */
    ui_nine_slice p_tl, p_tr, p_bl, p_br;
    ui_nine_slice p_top, p_bot, p_left, p_right;
    int p_l, p_t, p_r, p_b; /* 26,22,26,30 */
} ui_skin;

/* Resolve the pieces from the art table. A missing frame or panel leaves
 * the kit not ready and the screens fall back to their flat cards. */
void ui_skin_load(ui_skin *s, const uiart *art);

/* Draw the outer frame at a game-pixel rect (all pieces at z). Returns 0
 * when the kit is not ready or the rect is too small. */
int ui_skin_frame(const ui_skin *s, int x, int y, int w, int h, int zoom, int z,
                  int *id);

/* Draw a panel: a flat `fill` card over the panel's interior, surrounded
 * by the relief corners/edges (fill at z, art at z+1). Returns 0 when the
 * kit is not ready or the rect is too small. */
int ui_skin_panel(const ui_skin *s, int x, int y, int w, int h, Clay_Color fill,
                  int zoom, int z, int *id);

#endif
