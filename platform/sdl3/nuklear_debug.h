/* platform/sdl3/nuklear_debug.h — Nuklear overlay for the debug console. */
#ifndef SDL3_NUKLEAR_DEBUG_H
#define SDL3_NUKLEAR_DEBUG_H

#include <SDL3/SDL.h>

#include "engine/debug.h"

typedef struct sdl3_debug sdl3_debug;

/* Create the overlay for an initialized SDL renderer. Returns NULL when the
 * Nuklear font atlas or buffers cannot be created (the game still runs). */
sdl3_debug *sdl3_debug_create(SDL_Renderer *ren, int w, int h);

/* Draw the snapshot at the renderer's logical size. Call after the game
 * texture is drawn and before SDL_RenderPresent. */
void sdl3_debug_draw(sdl3_debug *d, const engine_debug *dbg, int w, int h);

void sdl3_debug_destroy(sdl3_debug *d);

#endif
