/* ui_canvas.h — the widescreen shell canvas the app composes on.
 *
 * The game still renders 320x200. The shell lays out on a 16:9 canvas with
 * that viewport centered; the margins are UI chrome (the HUD and the VM
 * overlays anchor to the viewport, the party/inventory screens cover the
 * whole canvas). These are canvas game pixels: the integer window scale
 * multiplies them.
 */
#ifndef DSUN_UI_CANVAS_H
#define DSUN_UI_CANVAS_H

#define DSUN_GAME_W 320
#define DSUN_GAME_H 200
#define DSUN_UI_W 384
#define DSUN_UI_H 216
#define DSUN_VIEW_X ((DSUN_UI_W - DSUN_GAME_W) / 2) /* 32 */
#define DSUN_VIEW_Y ((DSUN_UI_H - DSUN_GAME_H) / 2) /* 8 */

#endif
