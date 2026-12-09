/* fade.h — palette fade state machine, modelled on the original's DAC
 * palette records (fn_233fc / fn_23494).
 *
 * The original keeps 16 records (stride 8 at cs:6) that describe a DAC
 * range each.  A per-frame ticker (the menu/screen event loop fn_15121
 * calls the DAC routine 0x22f8:0x047c only when its redraw flag [0x1194]
 * is set, i.e. every 8th frame) walks the records: if the record's busy
 * flags are set and its countdown [si+4] expired, it reloads the interval
 * [si+2] and runs the per-range step fn_980:0x2a61, then re-reads the DAC
 * range through the converter fn_23494.  Every step moves one DAC level
 * (6-bit, i.e. 4 in the 8-bit image the platform uploads); the record's
 * own [seen] bits are what makes it clamp at the target (fn_29f2 sets
 * bit 0x10 once the range reads back at the target and 0x100 on abort).
 *
 * Here the same thing is expressed once for the whole palette: a tick
 * moves every channel one DAC level toward the target and the fade is
 * done when nothing changes any more.  Time is not kept in here — the
 * caller drives engine_fade_step() on the 8-frame cadence.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_FADE_H
#define ENGINE_FADE_H

#include "engine/platform.h"

/* one 8-bit step == one 6-bit DAC level (the original steps in DAC units) */
#define ENGINE_FADE_DAC_STEP 4
/* the oracle keeps a fixed countdown per record ([si+2] up to 16); the
 * app fades in FADE_TICKS ticks, i.e. every 8th frame */
#define ENGINE_FADE_DEFAULT_TICKS 8

typedef struct engine_fade {
    engine_palette from;
    engine_palette cur;
    engine_palette to;
    int active;  /* 1 while stepping, 0 when settled or unused */
    int ticks;   /* ticks spent so far */
    int total;   /* ticks requested when the fade started */
    int step;    /* 8-bit step per channel per tick */
} engine_fade;

/* Begin a fade from *from (a NULL from fades from the currently shown
 * palette, which is the target when no fade ran yet) to *to.  A NULL to
 * fades to black, the original's "fade the screen out" case. */
void engine_fade_start(engine_fade *f, const engine_palette *from,
                       const engine_palette *to, int ticks);
/* Advance one 8-frame tick.  Returns 1 while still fading, 0 otherwise
 * (the last tick snaps every channel onto the target). */
int engine_fade_step(engine_fade *f);
/* The palette to show now (cur while active, to when settled). */
const engine_palette *engine_fade_current(const engine_fade *f);
/* Memoised all-zero palette (fade to/from black). */
const engine_palette *engine_fade_black(void);

#endif
