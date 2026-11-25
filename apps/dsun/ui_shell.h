/* ui_shell.h — the app's Clay shell pass.
 *
 * One Clay context and one display list per frame. Callers wrap their layout
 * in dsun_shell_begin() / dsun_shell_end(); end converts the Clay commands to
 * the palette display list and replays it into the 320x200 frame. The same
 * list will be handed to the SDL_GPU layer once the present path lands.
 *
 * The debug console is the first consumer. Future shell screens (inventory,
 * character sheet) join the same pass so Clay sees a single tree.
 */
#ifndef DSUN_UI_SHELL_H
#define DSUN_UI_SHELL_H

#include "engine/ui.h"

/* Create the Clay context and measure callback. `u` must outlive the shell.
 * Returns 0 on success, -1 when the arena/context cannot be created. */
int dsun_shell_init(ui *u);

/* Begin a full-frame layout pass. No-op when the shell is unavailable. */
void dsun_shell_begin(void);

/* End the pass, convert to the display list, and draw it into u->frame.
 * `pal` is the currently displayed palette (the same one the platform
 * presents). Reports a display-list overflow once. */
void dsun_shell_end(ui *u, const engine_palette *pal);

#endif
