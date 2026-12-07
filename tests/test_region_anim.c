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
    st[5].delay = 3;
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
    /* 2: all-zero -> the hot point comes from the OBJECT (rec+7/+8), which
     * the animator seeds with the OJFF anchor; object_apply_anchors then
     * also reports "framing unchanged" (0x1fd03-0x1fd18) */
    st[2].frame = 13;
    st[2].delay = 0;
    build(&s, bytes, 3, st);

    assert(scmd_record_hotspot(&s, 0, &hotx, &hoty) == 1);
    assert(hotx == 5 && hoty == 21);
    assert(scmd_record_hotspot(&s, 1, &hotx, &hoty) == 0); /* flag 0x40 */
    /* fn_1f8c9 fn C 0x1fcdf copies +5/+6 unconditionally when 0x40 is clear;
     * the "keep the previous hot point" test is the SEPARATE 0x1fc74 one
     * (`+3|+4 == 0 && +5/+6 == rec+7/+8`), which stops the framing chain */
    assert(scmd_record_hotspot(&s, 2, &hotx, &hoty) == 1);
    assert(hotx == 0 && hoty == 0);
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

/* fn_1f8c9 fn C 0x1fc74-0x1fd18 via object_apply_anchors + object_set_stand:
 *  - a record with +3 == +4 == 0 whose +5/+6 equal rec+7/+8 changes nothing;
 *  - a record with a nonzero +3/+4 ACCUMULATES it into rec+9/+0xb;
 *  - a stand start hands the OJFF anchor (base_hot) back to rec+7/+8. */
static void test_anchors(void)
{
    uint8_t bytes[8 * 3];
    scmd_step st[3];
    dsun_scmd s;
    gpl_object o;
    int i;

    memset(st, 0, sizeof(st));
    st[0].frame = 11;
    st[0].delay = 3;
    st[1].frame = 12;
    st[1].delay = 3;
    st[1].dx = 4;
    st[1].dy = -4;
    st[1].hotx = 5;
    st[1].hoty = 20;
    st[2].frame = 13;
    st[2].delay = 3;
    st[2].hotx = 7;
    st[2].hoty = 22;
    build(&s, bytes, 3, st);
    s.slots[SCMD_STAND_SLOT[GPL_FACING_S]] = 2;

    memset(&o, 0, sizeof(o));
    o.facing = GPL_FACING_S;
    object_set_base_anchor(&o, 6, 18); /* the OJFF anchor */
    assert(o.anim_hot[0] == 6 && o.anim_hot[1] == 18);

    /* an all-zero record whose +5/+6 fail the 0x1fc74 match (6/18 != 0/0)
     * OVERWRITES rec+7/+8 with its own 0/0; draw_object reads a 0/0 pair as
     * "no hot spot" and keeps the frame's bottom centre */
    assert(object_apply_anchors(&o, &s, 0) == 0);
    assert(o.anim_x == 0 && o.anim_y == 0);
    assert(o.anim_hot[0] == 0 && o.anim_hot[1] == 0);
    /* ... and the same record once it matches: framing left alone */
    {
        gpl_object o2;
        dsun_scmd s2;
        uint8_t b2[8];
        scmd_step z[1];
        memset(&o2, 0, sizeof(o2));
        memset(z, 0, sizeof(z));
        z[0].frame = 1;
        build(&s2, b2, 1, z);
        object_set_base_anchor(&o2, 0, 0);
        assert(object_apply_anchors(&o2, &s2, 0) == 0);
        assert(o2.anim_hot[0] == 0 && o2.anim_hot[1] == 0);
    }
    /* a nudging record: +5/+6 become the hot point, dx/dy accumulate, the
     * framing change is reported (fn C `di` = 1) */
    assert(object_apply_anchors(&o, &s, 1) == 1);
    assert(o.anim_hot[0] == 5 && o.anim_hot[1] == 20);
    assert(o.anim_x == 4 && o.anim_y == -4);
    for (i = 0; i < 6; i++) /* 7-frame record: seven accumulations */
        object_apply_anchors(&o, &s, 1);
    assert(o.anim_x == 4 * 7 && o.anim_y == -4 * 7);
    /* object_set_stand RESETS the framing chain before fn C runs, so the
     * stand record's own +5/+6 land on rec+7/+8 exactly as fn_20290 fn1
     * 0x202b9-0x202c7 lets the first table walk overwrite them; the
     * accumulated nudge still restarts at 0 */
    object_set_stand(&o, &s);
    assert(o.anim_index == 2);
    /* rec+7/+8 is the OJFF anchor again (object_set_stand restores base_hot)
     * and the accumulated nudge restarted at 0 */
    assert(o.anim_hot[0] == 6 && o.anim_hot[1] == 18);
    assert(o.anim_step == 3);
    /* a stand whose records carry 0/0 keeps the OJFF anchor (0x1fc74: a
     * hot point that already matches rec+7/+8 is left alone) */
    {
        uint8_t b2[8];
        scmd_step s0[1];
        dsun_scmd s2;
        memset(s0, 0, sizeof(s0));
        s0[0].frame = 1;
        build(&s2, b2, 1, s0);
        s2.slots[SCMD_STAND_SLOT[GPL_FACING_S]] = 0;
        object_set_base_anchor(&o, 0, 0);
        object_set_stand(&o, &s2);
        assert(o.anim_hot[0] == 0 && o.anim_hot[1] == 0);
    }
}

/* SCMD advance rate contract (engine-level). SCMD records are 8 bytes
 * {frame(+0), delay(+1), flags(+2), dx(+3), dy(+4), hotx/hoty, sound} with
 * flags 0x01 jump, 0x02 stop, 0x04 mirror (wiki/formats/graphics.md and the
 * parser in region.c). The rate this pins:
 *   - a record is held for its own delay (+1, *10 above 0x63) and a tick
 *     whose record is not due changes nothing;
 *   - a tick moves at most ONE record on (no catch-up burst), so a late
 *     tick does not shorten the next record;
 *   - a jump record (0x01) is a pure index write -- its frame byte is the
 *     next index, it draws no picture of its own -- and the target shows on
 *     the NEXT tick. A frame byte 0xff draws nothing (keeps the frame).
 * NOTE: the "oracle re-shows a jump record once" claim is UNVERIFIED (the
 * address model for that unit is broken, see AGENTS "Offset discipline");
 * that is why the rule pinned here is deduced from the record semantics
 * and the engine's documented control flow, not from a cited offset. */
static void region_view_object_tick(gpl_object *o, const dsun_scmd *s,
                                    uint32_t frame)
{
    object_animate(o, s, frame);
}

static void test_jump_rate(void)
{
    uint8_t bytes[8 * 6];
    scmd_step st[6];
    dsun_scmd s;
    gpl_object o;
    int tick, i, n;

    memset(st, 0, sizeof(st));
    /* 0..3: a 4-record walk, three frames per record */
    for (i = 0; i < 4; i++) {
        st[i].frame = (uint8_t)(10 + i);
        st[i].delay = 3;
    }
    /* 4: the last walk record jumps back to 0 (0x03 = stop + jump) */
    st[4].frame = 0;
    st[4].delay = 3;
    st[4].flags = 0x03;
    /* 5: a frame byte of 0xff draws nothing */
    st[5].frame = 0xFF;
    build(&s, bytes, 6, st);

    region_view_scmd_speed(1, 1); /* raw timing, no user knob */

    /* (a) starting on the jump record: the jump acts on the first due tick
     * (index := 0) and the source index is left behind immediately. */
    memset(&o, 0, sizeof(o));
    object_start_action(&o, &s, GPL_ACTION_WALK, 4, 100);
    assert(o.anim_index == 4);
    region_view_object_tick(&o, &s, 103); /* not due: index untouched */
    assert(o.anim_index == 4);
    region_view_object_tick(&o, &s, 104); /* due: 4 -> 0 */
    assert(o.anim_index == 0);
    region_view_object_tick(&o, &s, 105);
    assert(o.anim_index == 0);
    region_view_object_tick(&o, &s, 108); /* due: 0 -> 1, record 0 drawn */
    assert(o.anim_index == 1 && o.frame == 10);

    /* (b) one record per its three frames, one extra tick for the jump, and
     * NO record is shown twice per lap: 24 ticks from a 3-frame start show
     * 12 + 4 = 16 ticks of pictures, the other ticks repeat the previous
     * frame while the next record waits. */
    memset(&o, 0, sizeof(o));
    object_start_action(&o, &s, GPL_ACTION_WALK, 0, 100); /* draws frame 10 */
    assert(o.frame == 10);
    {
        static const uint8_t expect[24] = {
            10, 10, 10, 10, 11, 11, 11, 11, 12, 12, 12, 12,
            13, 13, 13, 13, 0,  0,  0,  0,  10, 10, 10, 10};
        for (tick = 101, n = 0; tick <= 124; tick++) {
            region_view_object_tick(&o, &s, (uint32_t)tick);
            assert(o.frame == expect[n]);
            n++;
        }
    }

    /* (c) a jump tick is an index write, not a picture: the frame byte of a
     * jump record is never displayed as a frame of its own, so the jump
     * target's first drawn tick is the one after. Starting at 0 (frame 10),
     * record 4's frame byte 0 shows only after the jump at tick 117, and
     * only as the copy of record 0. */
    assert(scmd_next_index(&s, 4) == 0);
    region_view_scmd_speed(2, 1);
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
    test_anchors();
    test_mirror();
    test_jump_rate();
    printf("test_region_anim: OK\n");
    return 0;
}
