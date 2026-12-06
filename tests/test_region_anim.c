/* test_region_anim.c — SCMD animation step logic without SDL or game data.
 *
 * The pure step decisions of engine/src/map/region.c (fn_20290 @0x202d9):
 *   scmd_step_frames  delay in frames, *10 above 0x63 (0x20323-0x20338)
 *   scmd_due          stamp + step vs the frame counter (0x2033a-0x2034c)
 *   scmd_next_index   advance / jump (0x204af-0x20503) / wrap (0x20436)
 *   scmd_record_hotspot  record +5/+6 when flag 0x40 is clear
 * The step decisions are static in region.c, so the unit's translation unit
 * is compiled in here. Nothing in region.c needs SDL or game data: the test
 * feeds it fabricated SCMD records, and the build links the same darksun
 * library as the other tests. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../engine/src/map/region.c"

/* A fabricated SCMD records table: `n` 8-byte records built from the
 * scmd_step fields, so the table has exactly the chunk layout the parser
 * produces (frame, delay, flags, dx, dy, hotx, hoty, sound). */
static void build(dsun_scmd *s, uint8_t *bytes, int n,
                  const scmd_step *steps)
{
    int i;
    memset(s, 0, sizeof(*s));
    memset(bytes, 0, (size_t)n * 8);
    for (i = 0; i < n; i++) {
        bytes[(size_t)i * 8 + 0] = (uint8_t)steps[i].frame;
        bytes[(size_t)i * 8 + 1] = (uint8_t)steps[i].delay;
        bytes[(size_t)i * 8 + 2] = (uint8_t)steps[i].flags;
        bytes[(size_t)i * 8 + 3] = (uint8_t)(int8_t)steps[i].dx;
        bytes[(size_t)i * 8 + 4] = (uint8_t)(int8_t)steps[i].dy;
        bytes[(size_t)i * 8 + 5] = (uint8_t)steps[i].hotx;
        bytes[(size_t)i * 8 + 6] = (uint8_t)steps[i].hoty;
        bytes[(size_t)i * 8 + 7] = (uint8_t)steps[i].sound;
    }
    s->records = bytes;
    s->nrecords = n;
    s->ok = 1;
}

static void test_delay_extension(void)
{
    /* the oracle keeps the byte as frames, up to 0x63 */
    assert(scmd_step_frames(0) == 0);
    assert(scmd_step_frames(1) == 1);
    assert(scmd_step_frames(7) == 7);
    assert(scmd_step_frames(0x63) == 0x63);
    /* above 0x63 the step is multiplied by ten (imul ax,ax,0xa) */
    assert(scmd_step_frames(0x64) == 0x64 * 10);
    assert(scmd_step_frames(0xff) == 0xff * 10);

    /* the speed knob (the user's 2x look) scales the engine's step, and a
     * 0-delay record still takes one frame so it cannot spin */
    region_view_scmd_speed(1, 1);
    assert(scmd_delay_frames(0) == 1);
    assert(scmd_delay_frames(7) == 7);
    assert(scmd_delay_frames(0x64) == 0x64 * 10);
    region_view_scmd_speed(2, 1);
    assert(scmd_delay_frames(0) == 1);
    assert(scmd_delay_frames(7) == 14);
    assert(scmd_delay_frames(0x64) == 0x64 * 10 * 2);
    /* an invalid knob falls back to the oracle's 1/1 */
    region_view_scmd_speed(0, 0);
    assert(scmd_delay_frames(7) == 7);
    region_view_scmd_speed(2, 1); /* default engine speed */
}

static void test_due(void)
{
    /* the record holds its step and shows on the update after it */
    assert(scmd_due(100, 7, 100) == 0);
    assert(scmd_due(100, 7, 106) == 0);
    assert(scmd_due(100, 7, 108) == 1); /* stamp+delay+1: the next frame */
    assert(scmd_due(100, 7, 200) == 1);
    /* a 0-delay record is due on the very next update */
    assert(scmd_due(100, 0, 100) == 0);
    assert(scmd_due(100, 0, 101) == 1);
    /* the 32-bit counter wraps like [0x11d6] */
    assert(scmd_due(0xFFFFFFF0u, 0x1Fu, 0x0000000Fu) == 0);
    assert(scmd_due(0xFFFFFFF0u, 0x1Fu, 0x00000010u) == 1);
    assert(scmd_due(0xFFFFFFF0u, 0x20, 0x0000000Fu) == 0);
}

static void test_next_index(void)
{
    uint8_t bytes[8 * 6];
    scmd_step st[6];
    dsun_scmd s;
    int i;

    memset(st, 0, sizeof(st));
    /* 0: walk record */
    st[0].frame = 4;
    st[0].delay = 7;
    /* 1: walk record */
    st[1].frame = 5;
    st[1].delay = 7;
    /* 2: stop flag on a walk record (0x02 alone) - the index advances */
    st[2].frame = 6;
    st[2].delay = 7;
    st[2].flags = 0x02;
    /* 3: jump back to record 0 (0x02|0x01, frame byte = the target) */
    st[3].frame = 0;
    st[3].delay = 7;
    st[3].flags = 0x06; /* stop + jump + mirror */
    /* 4: last record of the table, stop alone: the script ends */
    st[4].frame = 7;
    st[4].delay = 7;
    st[4].flags = 0x02;
    /* 5: jump out of the table: the next lookup wraps to frame 0 */
    st[5].frame = 0x40;
    st[5].delay = 1;
    st[5].flags = 0x01;
    build(&s, bytes, 6, st);

    assert(scmd_next_index(&s, 0) == 1); /* plain advance */
    assert(scmd_next_index(&s, 1) == 2);
    assert(scmd_next_index(&s, 2) == 3); /* stop alone still advances */
    assert(scmd_next_index(&s, 3) == -1); /* the mirror flag is an export
                                          * artifact, not an index */
    assert(scmd_next_index(&s, 4) == 5); /* stop alone advances */
    assert(scmd_next_index(&s, 5) == 0); /* out-of-range jump wraps */
    /* an index outside the table is not the caller's to pass in */
    assert(scmd_next_index(&s, -1) == 0); /* out of range clamps to 0 */
    (void)i;

    /* the jump flag wins even at the table end: SCMD 2's walks end on a
     * 0x02|0x01 record whose frame byte is 0 */
    st[4].flags = 0x03;
    st[4].frame = 2;
    build(&s, bytes, 6, st);
    assert(scmd_next_index(&s, 4) == 2);
}

/* Drive a small walk script the way region_view_animate does and record the
 * frame index shown on each update, asserting the whole sequence. */
static void test_advance_sequence(void)
{
    uint8_t bytes[8 * 5];
    scmd_step st[5];
    dsun_scmd s;
    int idx = 0, frame = 0, i;
    int seen[64];
    int nseen = 0;

    memset(st, 0, sizeof(st));
    /* records 0,1 walk at 3 frames; 2 stops and jumps to 0 */
    st[0].frame = 8;
    st[0].delay = 3;
    st[1].frame = 9;
    st[1].delay = 3;
    st[2].frame = 0;
    st[2].delay = 3;
    st[2].flags = 0x03;
    build(&s, bytes, 3, st);

    region_view_scmd_speed(1, 1);
    frame = 1;
    {
        int stamp = 1;
        int guard;
        for (i = 0; i < 40; i++) {
            frame++;
            guard = 0;
            while (guard++ < 64) {
                int step = scmd_step_frames(s.records[(size_t)idx * 8 + 1]);
                int next;
                if (!scmd_due((uint32_t)stamp, step, (uint32_t)frame))
                    break;
                if (nseen < 64)
                    seen[nseen++] = idx;
                next = scmd_next_index(&s, idx);
                assert(next >= 0);
                idx = next;
                stamp = frame;
            }
        }
    }
    /* each 3-frame record shows for four updates, then the next: 0 1 2 0 1 */
    assert(nseen == 10); /* 4 updates per 3-frame record over 40 frames */
    assert(seen[0] == 0 && seen[1] == 1 && seen[2] == 2);
    assert(seen[3] == 0 && seen[4] == 1 && seen[5] == 2);
    region_view_scmd_speed(2, 1);
}

static void test_long_delay(void)
{
    uint8_t bytes[8];
    scmd_step st[1];
    dsun_scmd s;
    int step;

    memset(st, 0, sizeof(st));
    st[0].frame = 3;
    st[0].delay = 0x64; /* 100 -> 1000 frames */
    build(&s, bytes, 1, st);
    region_view_scmd_speed(1, 1);
    step = scmd_step_frames(s.records[1]);
    assert(step == 1000);
    assert(scmd_due(0, step, 999) == 0);
    assert(scmd_due(0, step, 1001) == 1); /* stamp + 1000 + 1 */
    region_view_scmd_speed(2, 1);
}

static void test_hotspot_and_offsets(void)
{
    uint8_t bytes[8 * 3];
    scmd_step st[3];
    dsun_scmd s;
    int hotx = 0, hoty = 0;

    memset(st, 0, sizeof(st));
    /* 0: a walk record with a nudge and a hot spot */
    st[0].frame = 11;
    st[0].delay = 7;
    st[0].dx = 4;
    st[0].dy = -4;
    st[0].hotx = 5;
    st[0].hoty = 21;
    /* 1: flag 0x40 keeps the record's bytes out of the hot spot */
    st[1].frame = 12;
    st[1].delay = 7;
    st[1].flags = 0x40;
    st[1].hotx = 9;
    st[1].hoty = 3;
    /* 2: all-zero: the animator keeps the previous framing */
    st[2].frame = 13;
    st[2].delay = 0;
    build(&s, bytes, 3, st);

    assert(scmd_record_hotspot(&s, 0, &hotx, &hoty) == 1);
    assert(hotx == 5 && hoty == 21);
    assert(scmd_record_hotspot(&s, 1, &hotx, &hoty) == 0);
    assert(scmd_record_hotspot(&s, 2, &hotx, &hoty) == 0);
    assert(scmd_record_hotspot(&s, 3, &hotx, &hoty) == 0); /* past the end */

    /* the record bytes decode sign-correctly */
    {
        scmd_step got;
        scmd_read_step(&s, 0, &got);
        assert(got.frame == 11 && got.delay == 7);
        assert(got.dx == 4 && got.dy == -4);
        assert(got.hotx == 5 && got.hoty == 21);
        assert(got.flags == 0);
        scmd_read_step(&s, -1, &got);
        assert(got.frame == 0 && got.delay == 0);
    }
}

static void test_mirror(void)
{
    uint8_t bytes[8 * 2];
    scmd_step st[2];
    dsun_scmd s;
    gpl_object o;

    memset(st, 0, sizeof(st));
    st[0].frame = 11;
    st[0].delay = 7;
    st[1].frame = 12;
    st[1].delay = 7;
    st[1].flags = 0x04; /* mirror (west reuses the east frames) */
    build(&s, bytes, 2, st);

    memset(&o, 0, sizeof(o));
    object_apply_record(&o, &s, 0);
    assert(o.frame == 11 && o.mirrored == 0);
    object_apply_record(&o, &s, 1);
    assert(o.frame == 12 && o.mirrored == 1);
    object_apply_record(&o, &s, 0);
    assert(o.mirrored == 0); /* the flag is per record, not sticky */
}

int main(void)
{
    test_delay_extension();
    test_due();
    test_next_index();
    test_advance_sequence();
    test_long_delay();
    test_hotspot_and_offsets();
    test_mirror();
    printf("test_region_anim: OK\n");
    return 0;
}
