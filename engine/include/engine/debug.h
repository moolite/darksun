/* engine/debug.h — portable snapshot for the in-game debug console.
 *
 * The app fills a fixed set of lines every frame; the platform draws them
 * (the SDL3 backend uses Nuklear, headless backends ignore them). Keeping
 * the snapshot portable means the debug content is testable and the engine
 * core does not depend on a GUI library.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_DEBUG_H
#define ENGINE_DEBUG_H

#define ENGINE_DEBUG_MAX_LINES 20
#define ENGINE_DEBUG_LINE_LEN 96

typedef struct engine_debug {
    int open;
    char title[48];
    char lines[ENGINE_DEBUG_MAX_LINES][ENGINE_DEBUG_LINE_LEN];
    int nlines;
} engine_debug;

#endif
