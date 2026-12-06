/* test_gpl.c — golden test against OpenDS's DS1 GPLDATA chunk-9 hand-trace:
 * branch instructions and their absolute targets, plus the DS1 REQUEST
 * dispatcher data and arm semantics. */
#include "engine/gpl.h"
#include "engine/gplhost.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The request-arm data and the mock-host routing live in fns below main. */
static int request_table_matches(void);

struct expectation {
    size_t offset;
    long target;
};

/* --- DS1 request dispatcher (overlay 34, file 0x7ff30) --------------- */

struct mock {
    int calls;
    int code;
    long object, a2, a3;
    long mode;
    long mask, set;
    int applied;
};

static long m_rest(void *ud, int mode)
{
    struct mock *m = ud;
    m->calls++;
    m->a2 = mode;
    return 1;
}

static long m_object_byte(void *ud, int32_t object, long prop, long value,
                          long mode)
{
    struct mock *m = ud;
    m->calls++;
    m->object = object;
    m->a2 = prop;
    m->a3 = value;
    m->mode = mode;
    return 1;
}

static long m_byte_rmw(void *ud, int32_t object, int applied)
{
    struct mock *m = ud;
    m->calls++;
    m->object = object;
    m->set = applied;
    return 1;
}

static long m_group_sum(void *ud, int32_t object, long a2, long a3)
{
    struct mock *m = ud;
    m->calls++;
    m->object = object;
    m->a2 = a2;
    m->a3 = a3;
    return a2 + 7; /* oracle: a2 + the largest member counter */
}

static long m_count_members(void *ud, int32_t object, long mask)
{
    struct mock *m = ud;
    m->calls++;
    m->object = object;
    m->mask = mask;
    return 4;
}

static long m_encounter(void *ud, int32_t object, long x, long y)
{
    struct mock *m = ud;
    m->calls++;
    m->object = object;
    m->a2 = x;
    m->a3 = y;
    return 1;
}

static long m_effect(void *ud, long id)
{
    struct mock *m = ud;
    m->calls++;
    m->a2 = id;
    return 1;
}

static long m_spawn(void *ud, int32_t object, long x, long y)
{
    struct mock *m = ud;
    m->calls++;
    m->object = object;
    m->a2 = x;
    m->a3 = y;
    return 1;
}

static long m_map_flag(void *ud, long x, long y, unsigned mask, int set)
{
    struct mock *m = ud;
    m->calls++;
    m->a2 = x;
    m->a3 = y;
    m->mask = (long)mask;
    m->set = set;
    return 1;
}

static long m_place(void *ud, int32_t object, long x, long y)
{
    struct mock *m = ud;
    m->calls++;
    m->object = object;
    m->a2 = x;
    m->a3 = y;
    return 1;
}

static long m_party_update(void *ud, int32_t object, long a2, long a3,
                           int applied)
{
    struct mock *m = ud;
    m->calls++;
    m->object = object;
    m->a2 = a2;
    m->a3 = a3;
    m->applied = applied;
    return 1;
}

static long m_mode(void *ud, long mode)
{
    struct mock *m = ud;
    m->calls++;
    m->mode = mode;
    return 1;
}

static long m_set_state(void *ud, int32_t object, long state, long byte)
{
    struct mock *m = ud;
    m->calls++;
    m->object = object;
    m->a2 = state;
    m->a3 = byte;
    return 1;
}

static long m_music(void *ud, long branch)
{
    struct mock *m = ud;
    m->calls++;
    m->a2 = branch;
    return 1;
}

static long m_gate(void *ud)
{
    struct mock *m = ud;
    m->calls++;
    return 1;
}

static long m_combat(void *ud, int32_t object, long a2, long a3)
{
    struct mock *m = ud;
    (void)a2;
    (void)a3;
    m->calls++;
    m->object = object;
    return 1;
}

static long m_fallback(void *ud, int code, int32_t object, long a2, long a3)
{
    struct mock *m = ud;
    m->calls++;
    m->code = code;
    m->object = object;
    return -1;
}

static int request_table_matches(void)
{
    /* 20 module offsets, bytes at DSUN.EXE file 0x800a7. */
    static const uint16_t want[GPL_DS1_REQUEST_CODES] = {
        0x0025, 0x0035, 0x0040, 0x0052, 0x0059, 0x0060, 0x006b, 0x008b,
        0x009c, 0x00e4, 0x00f3, 0x00f7, 0x00fc, 0x010c, 0x0113, 0x011c,
        0x0128, 0x0151, 0x015e, 0x0166,
    };
    size_t i;

    for (i = 0; i < GPL_DS1_REQUEST_CODES; i++)
        if (gpl_ds1_request_table[i] != want[i]) {
            fprintf(stderr, "FAIL: request code %zu -> %#06x, want %#06x\n",
                    i + 1, gpl_ds1_request_table[i], want[i]);
            return 1;
        }
    if (gpl_ds1_request_epilogue[0] != 0x8b || gpl_ds1_gmap_mask[0] != 0x40 ||
        gpl_ds1_gmap_mask[1] != 0x40 || gpl_ds1_gmap_mask[2] != 0x80 ||
        gpl_ds1_gmap_mask[3] != 0x80) {
        fprintf(stderr, "FAIL: DS1 dispatcher data\n");
        return 1;
    }
    if (strlen(gpl_ds1_rest_combat_msg) != 24 ||
        strlen(gpl_ds1_rest_done_msg) != 15 || GPL_DS1_EFFECT_MUTED != 0x3e8 ||
        GPL_DS1_GROUP_END != 0x270f) {
        fprintf(stderr, "FAIL: DS1 request constants\n");
        return 1;
    }
    return 0;
}

static int request_arms_mock(void)
{
    gpl_host h;
    struct mock m;

    memset(&h, 0, sizeof(gpl_host));
    memset(&m, 0, sizeof(struct mock));
    h.ud = &m;
    h.rest = m_rest;
    h.object_byte = m_object_byte;
    h.set_state = m_set_state;
    h.byte_rmw = m_byte_rmw;
    h.group_sum = m_group_sum;
    h.count_members = m_count_members;
    h.effect = m_effect;
    h.spawn = m_spawn;
    h.encounter = m_encounter;
    h.map_flag = m_map_flag;
    h.place = m_place;
    h.party_update = m_party_update;
    h.mode = m_mode;
    h.music_branch = m_music;
    h.gate = m_gate;
    h.combat = m_combat;
    h.request = m_fallback;

    /* 1/4: arm 1 pushes the constant 1, arm 4 pushes 0 (P2 is ignored) */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 1, 0, 2, 0) == 1 && m.a2 == 1 && m.calls == 1);
    m.calls = 0;
    assert(gpl_request_ds1(&h, 4, 0, 2, 0) == 1 && m.a2 == 0 && m.calls == 1);

    /* 2: property 0 <- P2, flags 0 (helper 0x80167 -> 0x80e4c, 0x7ff6a) */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 2, 5, 9, 1) == 1);
    assert(m.calls == 1 && m.object == 5 && m.a2 == 0 && m.a3 == 9 &&
           m.mode == 0);

    /* 3: helper 0x801bd (P3 byte too); AX/DI carries a2 + best (0x7ff79) */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 3, 5, 2, 3) == 9);
    assert(m.calls == 1 && m.object == 5 && m.a2 == 2 && m.a3 == 3);

    /* 5: helper 0x800cf toggles bit 0x40, then the code-4 body is rest(0)
     * (0x7ff96 -> 0x7ff92); only P2 reaches rest, never a property write */
    m.calls = 0;
    m.a2 = -1;
    assert(gpl_request_ds1(&h, 5, 5, 9, 0) == 1);
    assert(m.calls == 2 && m.object == 5 && m.set == 1 && m.a2 == 0);

    /* 6: effect id */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 6, 0, 300, 0) == 1 && m.a2 == 300);

    /* 8: encounter takes P2 (word) and P3 (word) (0x7ffcc) */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 8, 3, 5, 7) == 1);
    assert(m.calls == 1 && m.object == 3 && m.a2 == 5 && m.a3 == 7);

    /* 7: spawns and returns DI = the helper AX (0x7ffb1 `mov di,ax`) */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 7, 40, 5, 6) == 1);
    assert(m.calls == 1 && m.object == 40 && m.a2 == 5 && m.a3 == 6);


    /* 9: positive object -> property 0 <- P3 (the arm pushes dword P3, word
     * P2, object at 0x7ffe1); object <= 0 falls into the code-7 spawn */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 9, 3, 4, 5) == 1);
    assert(m.calls == 1 && m.object == 3 && m.a2 == 0 && m.a3 == 5);
    m.calls = 0;
    assert(gpl_request_ds1(&h, 9, 0, 4, 5) == 1);
    assert(m.calls == 1 && m.object == 0 && m.a2 == 4 && m.a3 == 5);
    m.calls = 0;
    assert(gpl_request_ds1(&h, 9, -2, 4, 5) == 1);
    assert(m.calls == 1 && m.object == -2 && m.a2 == 4 && m.a3 == 5);

    /* 10..13: GMAP mask and polarity */
    assert(gpl_request_ds1(&h, 10, 0, 3, 4) == 1 && m.mask == 0x40 &&
           m.set == 1 && m.a2 == 3 && m.a3 == 4);
    assert(gpl_request_ds1(&h, 11, 0, 3, 4) == 1 && m.mask == 0x40 &&
           m.set == 0);
    assert(gpl_request_ds1(&h, 12, 0, 3, 4) == 1 && m.mask == 0x80 &&
           m.set == 1);
    assert(gpl_request_ds1(&h, 13, 0, 3, 4) == 1 && m.mask == 0x80 &&
           m.set == 0);

    /* 14: the scene gate */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 14, 0, 1, 2) == 1 && m.calls == 1);

    /* 15: select context 1, then rest(0); 16: music branch from AL */
    m.calls = 0;
    m.mode = 0;
    assert(gpl_request_ds1(&h, 15, 0, 7, 0) == 1);
    assert(m.calls == 2 && m.mode == 1 && m.a2 == 0);
    assert(gpl_request_ds1(&h, 16, 0, 0x211, 0) == 1 && m.a2 == 0x11);

    /* 17: object < 0 only, coordinates pass as tiles, always returns 0 */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 17, 5, 16, 65) == 0 && m.calls == 0);
    assert(gpl_request_ds1(&h, 17, 0, 16, 65) == 0 && m.calls == 0);
    (void)gpl_request_ds1(&h, 17, -8304, 16, 65);
    assert(m.calls == 1 && m.object == 8304 && m.a2 == 16 && m.a3 == 65);

    /* 18: helper 0x801bd with a2 = P2 and no OR mask, DI = 0 (0x8008b) */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 18, 3, 2, 0x10001) == 0);
    assert(m.calls == 1 && m.object == 3 && m.a2 == 2 && m.a3 == 0);

    /* 19: private combat word, returns 0 */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 19, 7, 4, 5) == 0 && m.calls == 1 &&
           m.object == 7);

    /* 20: member count in AX/DI (0x800a6 `mov di,ax`) */
    m.calls = 0;
    m.mask = -1;
    assert(gpl_request_ds1(&h, 20, -2059, 0, 0) == 4);
    assert(m.calls == 1 && m.object == -2059 && m.mask == 0);

    /* codes outside 1..20 fall through to the raw request callback */
    m.calls = 0;
    assert(gpl_request_ds1(&h, 21, 1, 2, 3) == -1 && m.code == 21);
    assert(gpl_request_ds1(&h, 99, 1, 2, 3) == -1 && m.code == 99);
    return 0;
}

static int request_data_against_exe(const char *dir)
{
    static const struct {
        long off;
        const char *text;
    } msgs[] = {
        {0x4ae84L, "NO RESTING DURING COMBAT"},
        {0x4ae9dL, "THE PARTY RESTS"},
    };
    char path[512];
    FILE *fp;
    size_t i;

    snprintf(path, sizeof(path), "%s/DSUN.EXE", dir);
    fp = fopen(path, "rb");
    if (!fp) {
        printf("test_gpl: SKIP (DSUN.EXE not found)\n");
        return 0;
    }
    for (i = 0; i < sizeof(msgs) / sizeof(msgs[0]); i++) {
        char buf[32];
        size_t n = strlen(msgs[i].text);
        if (fseek(fp, msgs[i].off, SEEK_SET) != 0 ||
            fread(buf, 1, n + 1, fp) != n + 1 || buf[n] != 0 ||
            memcmp(buf, msgs[i].text, n) != 0) {
            fprintf(stderr, "FAIL: message at DSUN.EXE 0x%lx\n", msgs[i].off);
            fclose(fp);
            return 1;
        }
    }
    if (fseek(fp, 0x800a7L, SEEK_SET) != 0) {
        fprintf(stderr, "FAIL: seek to the jump table\n");
        fclose(fp);
        return 1;
    }
    for (i = 0; i < GPL_DS1_REQUEST_CODES; i++) {
        uint8_t w[2];
        if (fread(w, 1, 2, fp) != 2 ||
            (uint16_t)(w[0] | (w[1] << 8)) != gpl_ds1_request_table[i]) {
            fprintf(stderr, "FAIL: jump table word %zu at DSUN.EXE 0x800a7\n",
                    i);
            fclose(fp);
            return 1;
        }
    }
    fclose(fp);
    printf("test_gpl: request table and rest strings match DSUN.EXE\n");
    return 0;
}

int main(void)
{
    const char *dir = getenv("DARKSUN_SL");
    engine_arena *a;
    gff_file *f;
    const gff_chunk *c;
    const uint8_t *b;
    uint32_t len;
    size_t pos = 0;
    /* opends gpl-bytecode.md §5a hand-trace of DS1 GPLDATA GPL chunk 9 */
    struct expectation want[] = {
        /* With the corpus param table (tport=5, sound=1) the stream decodes
         * cleanly and matches their eight branches. The earlier table had
         * tport=1, which shifted the stream and invented a while@0x11C. */
        {0x000E, 0x020}, {0x0031, 0x062}, {0x003F, 0x050}, {0x0050, 0x061},
        {0x0069, 0x06D}, {0x0128, 0x12C}, {0x013B, 0x144}, {0x0156, 0x1DE},
    };
    size_t wi = 0, nbranches = 0;
    char txt[256];

    /* Synthetic complex access: B1 8025 01 48 must print the actual field id,
     * not the depth.  This is independent of the game-data checks below. */
    {
        uint8_t ccode[] = {0x18, 0xb1, 0x80, 0x25, 0x01, 0x48, 0x19};
        long branch = -1;
        size_t used = gpl_disasm_insn(ccode, sizeof(ccode), 0, &branch, txt,
                                      sizeof(txt));
        if (used == 0 || strstr(txt, "obj[32805].48") == NULL) {
            fprintf(stderr, "FAIL: complex field disasm: %s\n", txt);
            return 1;
        }
    }

    if (request_table_matches() != 0 || request_arms_mock() != 0)
        return 1;
    if (!dir || !*dir) {
        printf("test_gpl: SKIP (DARKSUN_SL not set)\n");
        return 0;
    }
    a = engine_arena_create(64 * 1024 * 1024);
    {
        char path[512];
        snprintf(path, sizeof(path), "%s/GPLDATA.GFF", dir);
        f = gff_open(a, path);
    }
    if (!f) {
        printf("test_gpl: SKIP (GPLDATA.GFF not found)\n");
        return 0;
    }
    if (gff_index_chunks(f) < 0) {
        fprintf(stderr, "FAIL: TOC parse\n");
        return 1;
    }
    c = gff_find(f, "GPL ", 9);
    if (!c) {
        printf("test_gpl: SKIP (GPL chunk 9 not present)\n");
        return 0;
    }
    b = gff_file_bytes(f) + c->location;
    len = c->length;

    while (pos < len) {
        long branch = -1;
        size_t used = gpl_disasm_insn(b, len, pos, &branch, txt, sizeof(txt));
        if (used == 0)
            break;
        if (branch >= 0) {
            nbranches++;
            if (wi < sizeof(want) / sizeof(want[0]) &&
                want[wi].offset == pos && want[wi].target == branch) {
                /* match */
            } else if (wi >= sizeof(want) / sizeof(want[0])) {
                fprintf(stderr, "FAIL: extra branch at %04zx -> %04lx\n",
                        pos, branch);
                return 1;
            } else {
                fprintf(stderr,
                        "FAIL: branch at %04zx -> %04lx, expected %04zx -> %04lx\n",
                        pos, branch, want[wi].offset, want[wi].target);
                return 1;
            }
            wi++;
        }
        pos += used;
    }
    if (wi != sizeof(want) / sizeof(want[0])) {
        fprintf(stderr, "FAIL: got %zu of %zu expected branches\n",
                wi, sizeof(want) / sizeof(want[0]));
        return 1;
    }
    if (request_data_against_exe(dir) != 0)
        return 1;
    printf("test_gpl: OK (%zu branches match the reference trace)\n",
           nbranches);
    return 0;
}
