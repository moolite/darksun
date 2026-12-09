/* ui_canvas.h — the widescreen shell canvas the app composes on.
 *
 * The game still renders 320x200. It is displayed at the DOS 4:3 pixel
 * aspect (1.2x vertical, 1:1 horizontal), i.e. 320x240 canvas cells; the
 * 216-high canvas crops 12 cells (10 source rows) at the top and bottom.
 * The shell lays out on the 384x216 canvas around that: the HUD on the
 * window edges, the VM overlays as 1:1 game cells, the party/inventory
 * screens over the whole canvas. These are canvas game pixels: the integer
 * window scale multiplies them.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef DSUN_UI_CANVAS_H
#define DSUN_UI_CANVAS_H

#define DSUN_GAME_W 320
#define DSUN_GAME_H 200
#define DSUN_UI_W 384
#define DSUN_UI_H 216

/* The game display rect in canvas cells (320x240 at 1:1 horizontal and the
 * DOS 1.2 vertical stretch); it extends past the canvas vertically and is
 * cropped there. */
#define DSUN_WORLD_W DSUN_GAME_W
#define DSUN_WORLD_H (DSUN_GAME_H * 6 / 5)            /* 240 */
#define DSUN_WORLD_X ((DSUN_UI_W - DSUN_WORLD_W) / 2) /* 32 */
#define DSUN_WORLD_Y ((DSUN_UI_H - DSUN_WORLD_H) / 2) /* -12 */

/* The visible world rect inside the canvas: the chrome plates the margins
 * around it (the vertically cropped world touches the top and bottom). */
#define DSUN_VIEW_X DSUN_WORLD_X
#define DSUN_VIEW_Y 0
#define DSUN_VIEW_W DSUN_WORLD_W
#define DSUN_VIEW_H DSUN_UI_H

/* The VM overlays still use 1:1 game cells, inset 8 px vertically so the
 * whole 320x200 overlay box fits the visible world. */
#define DSUN_VM_X DSUN_VIEW_X
#define DSUN_VM_Y ((DSUN_UI_H - DSUN_GAME_H) / 2) /* 8 */

#endif
