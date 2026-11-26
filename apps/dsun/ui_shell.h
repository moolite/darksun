/* ui_shell.h — the app's Clay shell pass.
 *
 * One Clay context and one display list per frame. Callers wrap their layout
 * in dsun_shell_begin() / dsun_shell_end(); end converts the Clay commands to
 * the palette display list and returns it. The app either hands it to a
 * backend that can draw it natively (engine_ui_layer) or replays it into the
 * 320x200 frame with ui_cmd_render().
 *
 * The debug console is the first consumer. Future shell screens (inventory,
 * character sheet) join the same pass so Clay sees a single tree.
 */
#ifndef DSUN_UI_SHELL_H
#define DSUN_UI_SHELL_H

#include "engine/ui.h"
#include "engine/uicmd.h"

/* Create the Clay context and measure callback. `u` must outlive the shell.
 * Returns 0 on success, -1 when the arena/context cannot be created. */
int dsun_shell_init(ui *u);

/* Begin a full-frame layout pass. No-op when the shell is unavailable. */
void dsun_shell_begin(void);

/* End the pass and convert to the display list. `pal` is the currently
 * displayed palette (the same one the platform presents). Returns NULL when
 * the shell is unavailable; the list is owned by the shell and valid until
 * the next begin/end pass. Reports a display-list overflow once. */
const ui_cmd_list *dsun_shell_end(const engine_palette *pal);

#endif
