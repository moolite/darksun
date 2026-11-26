/* debug_console.h — the F1 snapshot as a Clay panel.
 *
 * The console is passive: it draws engine_debug as text, it does not feed
 * input back into the engine. It must be called between dsun_shell_begin()
 * and dsun_shell_end().
 */
#ifndef DSUN_DEBUG_CONSOLE_H
#define DSUN_DEBUG_CONSOLE_H

#include "engine/debug.h"

void debug_console_build(const engine_debug *dbg, int zoom);

#endif
