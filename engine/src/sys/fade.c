/* fade.c — see engine/include/engine/fade.h for the oracle mapping.
 *
 * The per-tick arithmetic generalises fn_29f2/fn_2a61: the original's
 * record walk moves a DAC range one level per 8-frame tick and stops once
 * the range reads back at the target (fn_29f2 sets the record's "arrived"
 * bit 0x10 and keeps looping until then).  For a whole palette that is
 * "move every channel ENGINE_FADE_DAC_STEP toward the target, clamped".
 * No per-tick time gate is kept here: [si+2] is reloaded to the interval
 * at every expiry and we did not recover a value other than the fade's
 * own length, so the tick count passed to engine_fade_start() is taken as
 * that interval (the app passes ENGINE_FADE_DEFAULT_TICKS = 8).
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/fade.h"

#include <string.h>

static void fade_channel(uint8_t *dst, uint8_t target, int step)
{
    int v = *dst;
    if (v < target)
        v = (v + step > target) ? target : v + step;
    else if (v > target)
        v = (v - step < target) ? target : v - step;
    *dst = (uint8_t)v;
}

/* copy cur toward to; returns 1 if any channel still differs */
static int fade_advance(engine_fade *f)
{
    int i;
    int moving = 0;
    for (i = 0; i < 256; i++) {
        if (f->cur.r[i] != f->to.r[i])
            moving = 1;
        if (f->cur.g[i] != f->to.g[i])
            moving = 1;
        if (f->cur.b[i] != f->to.b[i])
            moving = 1;
        fade_channel(&f->cur.r[i], f->to.r[i], f->step);
        fade_channel(&f->cur.g[i], f->to.g[i], f->step);
        fade_channel(&f->cur.b[i], f->to.b[i], f->step);
    }
    return moving;
}

void engine_fade_start(engine_fade *f, const engine_palette *from,
                       const engine_palette *to, int ticks)
{
    const engine_palette *start;
    if (!f)
        return;
    start = from ? from : (f->active ? &f->cur : &f->to);
    if (!start)
        start = &f->cur;
    f->from = *start;
    f->cur = *start;
    f->to = to ? *to : *engine_fade_black();
    f->ticks = 0;
    f->total = ticks > 0 ? ticks : ENGINE_FADE_DEFAULT_TICKS;
    f->step = ENGINE_FADE_DAC_STEP;
    f->active = 1;
    /* A start whose target is already shown still walks one tick so it
     * settles (and reports inactive) instead of flickering. */
    if (engine_fade_step(f) == 0)
        f->active = 0;
}

int engine_fade_step(engine_fade *f)
{
    if (!f || !f->active)
        return 0;
    f->ticks++;
    if (f->ticks >= f->total || !fade_advance(f)) {
        f->cur = f->to;
        f->active = 0;
        return 0;
    }
    return 1;
}

const engine_palette *engine_fade_current(const engine_fade *f)
{
    if (!f)
        return engine_fade_black();
    return f->active ? &f->cur : &f->to;
}

const engine_palette *engine_fade_black(void)
{
    static engine_palette black;
    static int ready;
    if (!ready) {
        memset(&black, 0, sizeof(black));
        ready = 1;
    }
    return &black;
}
