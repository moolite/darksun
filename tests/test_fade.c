/* test_fade.c — palette fade state machine (engine/src/sys/fade.c).
 * No SDL, no display: plain asserts over the pure struct, matching the
 * original's one-DAC-level-per-8-frame-tick behaviour. */
#include "engine/fade.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void set_all(engine_palette *p, int v)
{
    memset(p, v, sizeof(*p));
}

static int same(const engine_palette *a, const engine_palette *b)
{
    return memcmp(a, b, sizeof(*a)) == 0;
}

/* every channel of *cur lies between *from and *to (inclusive) */
static int between(const engine_palette *from, const engine_palette *to,
                   const engine_palette *cur)
{
    int i;
    const uint8_t *f = (const uint8_t *)from;
    const uint8_t *t = (const uint8_t *)to;
    const uint8_t *c = (const uint8_t *)cur;
    for (i = 0; i < 768; i++) {
        uint8_t lo = f[i] < t[i] ? f[i] : t[i];
        uint8_t hi = f[i] < t[i] ? t[i] : f[i];
        if (c[i] < lo || c[i] > hi)
            return 0;
    }
    return 1;
}

static void test_ramp_to_target(void)
{
    engine_fade f;
    engine_palette a, b;
    int i, t;

    memset(&f, 0, sizeof(f));
    set_all(&a, 0);
    set_all(&b, 0x3f); /* DAC 63 shows as 0x3f here, i.e. ENGINE_FADE_DAC_STEP per
                        * DAC level, so 8 ticks is the oracle's 8-level ramp */
    engine_fade_start(&f, &a, &b, 8);
    assert(f.active);
    /* the first tick already moved one DAC level */
    assert(engine_fade_current(&f)->r[0] == ENGINE_FADE_DAC_STEP); /* tick 1 */
    for (t = 1; t <= 8; t++) { /* 8 ticks, snap on the last one */
        int more = engine_fade_step(&f);
        const engine_palette *c = engine_fade_current(&f);
        /* the start() call already ran tick 1; the last tick snaps */
        int expect = (t >= 7) ? 0x3f : ENGINE_FADE_DAC_STEP * (t + 1);
        assert(between(&a, &b, c));
        for (i = 0; i < 256; i++) {
            assert(c->r[i] == expect);
            assert(c->g[i] == expect);
            assert(c->b[i] == expect);
        }
        assert(f.ticks == (t < 7 ? t + 1 : 8)); /* saturates at the total */
        if (t < 7) {
            assert(more == 1);
            assert(f.active);
        } else {
            assert(more == 0);
            assert(!f.active);
        }
    }
    /* after `total` ticks the palette IS the target, exactly */
    assert(same(&f.cur, &b));
    assert(same(engine_fade_current(&f), &b));
    assert(memcmp(&b, &a, sizeof(b)) != 0);
    /* a settled (or never started) fade is inert */
    assert(engine_fade_step(&f) == 0);
    assert(same(&f.cur, &b));
}

static void test_downward_and_clamp(void)
{
    engine_fade f;
    engine_palette a, b;
    int t;

    /* fades down too: 255 -> 0, one DAC level per tick (start() = tick 1) */
    set_all(&a, 255);
    set_all(&b, 0);
    engine_fade_start(&f, &a, &b, ENGINE_FADE_DEFAULT_TICKS);
    assert(f.total == ENGINE_FADE_DEFAULT_TICKS);
    assert(f.step == ENGINE_FADE_DAC_STEP);
    assert(f.active && f.cur.r[0] == 255 - ENGINE_FADE_DAC_STEP);
    assert(engine_fade_step(&f) == 1);
    assert(f.cur.r[0] == 255 - 2 * ENGINE_FADE_DAC_STEP);
    assert(f.cur.g[255] == 255 - 2 * ENGINE_FADE_DAC_STEP);
    assert(f.cur.b[7] == 255 - 2 * ENGINE_FADE_DAC_STEP);

    /* a short target distance clamps instead of overshooting, and the fade
     * finishes early once nothing is left to move */
    set_all(&a, 100);
    set_all(&b, 101);
    engine_fade_start(&f, &a, &b, 4); /* start() tick 1 already clamps 100 -> 101 */
    assert(f.active); /* one-DAC-level distance: the next tick finds nothing to move */
    assert(f.ticks == 1 && f.cur.r[3] == 101 && f.cur.b[200] == 101);
    assert(engine_fade_step(&f) == 0 && !f.active); /* ends early, well before its 4 ticks */
    assert(same(engine_fade_current(&f), &b));
    /* never overshoots: 252 -> 255 moves 4 then clamps at 255 */
    set_all(&a, 252);
    set_all(&b, 255);
    engine_fade_start(&f, &a, &b, 8);
    assert(f.active && f.cur.r[0] == 255 && f.cur.b[255] == 255); /* tick 1 clamps */

    /* mixed channels converge independently and monotonically */
    for (t = 0; t < 256; t++) {
        a.r[t] = 0;
        a.g[t] = 255;
        a.b[t] = 128;
        b.r[t] = 255;
        b.g[t] = 0;
        b.b[t] = 130;
    }
    engine_fade_start(&f, &a, &b, 16);
    assert(between(&a, &b, &f.cur));
    while (engine_fade_step(&f))
        ;
    assert(same(&f.cur, &b));
}

static void test_fade_to_black_and_restart(void)
{
    engine_fade f;
    engine_palette a;
    int i;

    memset(&f, 0, sizeof(f));
    for (i = 0; i < 256; i++) {
        a.r[i] = (uint8_t)(i ^ 0x55);
        a.g[i] = (uint8_t)(255 - i);
        a.b[i] = (uint8_t)(i / 2);
    }

    /* A NULL target fades out to black; the first tick (run by start())
     * already moved one DAC level. */
    engine_fade_start(&f, &a, NULL, ENGINE_FADE_DEFAULT_TICKS);
    assert(f.active);
    for (i = 0; i < 256; i++) {
        assert(f.cur.r[i] == (a.r[i] > ENGINE_FADE_DAC_STEP
                                  ? a.r[i] - ENGINE_FADE_DAC_STEP
                                  : 0));
        assert(f.cur.g[i] == (a.g[i] > ENGINE_FADE_DAC_STEP
                                  ? a.g[i] - ENGINE_FADE_DAC_STEP
                                  : 0));
        assert(f.cur.b[i] == (a.b[i] > ENGINE_FADE_DAC_STEP
                                  ? a.b[i] - ENGINE_FADE_DAC_STEP
                                  : 0));
    }
    for (i = 0; i < ENGINE_FADE_DEFAULT_TICKS; i++)
        engine_fade_step(&f);
    assert(!f.active);
    for (i = 0; i < 768; i++)
        assert(((const uint8_t *)&f.cur)[i] == 0);

    /* A NULL source restarts from what is shown now (black here). */
    engine_fade_start(&f, NULL, &a, 4);
    assert(f.active);
    for (i = 0; i < 256; i++)
        assert(f.cur.r[i] == (a.r[i] > ENGINE_FADE_DAC_STEP
                                  ? ENGINE_FADE_DAC_STEP
                                  : a.r[i]));
    engine_fade_step(&f);
    for (i = 0; i < 256; i++) {
        int want = 2 * ENGINE_FADE_DAC_STEP;
        assert(f.cur.r[i] == (want > a.r[i] ? a.r[i] : want));
    }

    /* zero/negative ticks fall back to the default, and a zero-tick fade
     * still settles */
    engine_fade_start(&f, &a, &a, 0);
    assert(f.total == ENGINE_FADE_DEFAULT_TICKS);
    engine_fade_start(&f, &a, &a, -3);
    assert(f.total == ENGINE_FADE_DEFAULT_TICKS);

    /* NULL state is tolerated (no-ops) */
    assert(engine_fade_step(NULL) == 0);
    assert(engine_fade_current(NULL) == engine_fade_black());
}
int main(void)
{
    test_ramp_to_target();
    test_downward_and_clamp();
    test_fade_to_black_and_restart();
    printf("test_fade: ok\n");
    return 0;
}
