/* spritex.c — sprite explorer / format verification tool (M4 testing).
 *
 *   spritex [-d DATADIR] [--ppm OUT] [--scale N] [-p null|sdl3]
 *
 * Browses decoded bitmap resources: BMP (SEGOBJEX world sprites),
 * WALL (GPLDATA), ICON + PORT (RESOURCE). Arrow keys: prev/next sprite;
 * PgUp/PgDn: jump 100. Renders centered, integer-scaled to fit.
 * If the decode fails or looks wrong, the format is wrong — that is
 * the point of this tool. */
#include "engine/engine.h"
#include "engine/res.h"
#include "engine/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VIEW_W 320
#define VIEW_H 200

extern engine_platform *engine_platform_null(void);
#ifdef WITH_SDL3
extern engine_platform *engine_platform_sdl3(void);
#endif

typedef struct {
    const char *kind;
    gff_file *file;
    int32_t *ids;      /* sorted chunk ids of this kind */
    int nids;
    int cur;           /* index into ids */
    int fail;          /* last decode failure */
    int bottom_up;     /* DS1-RLE bitmaps are all top-down; kept for manual flips */
} sprite_family;

static gff_file *files[4];
static int nfiles;

static gff_file *find_file_for(const char *kind)
{
    int i;
    for (i = 0; i < nfiles; i++)
        if (gff_find(files[i], kind, 0) || 1) {
            /* probe: does this file carry the kind at all? */
            int j, n = gff_chunk_count(files[i]);
            for (j = 0; j < n; j++) {
                const gff_chunk *c = gff_chunk_at(files[i], j);
                if (memcmp(c->kind, kind, 4) == 0)
                    return files[i];
            }
        }
    return NULL;
}

static int collect_ids(gff_file *f, const char *kind, int32_t **out)
{
    int i, n = gff_chunk_count(f), cnt = 0;
    int32_t *ids = (int32_t *)engine_arena_alloc(
        gff_arena(f), sizeof(int32_t) * (size_t)(n ? n : 1), 8);
    if (!ids)
        return 0;
    for (i = 0; i < n; i++) {
        const gff_chunk *c = gff_chunk_at(f, i);
        if (memcmp(c->kind, kind, 4) == 0)
            ids[cnt++] = c->id;
    }
    /* sort ascending */
    for (i = 1; i < cnt; i++) {
        int32_t v = ids[i];
        int j = i - 1;
        while (j >= 0 && ids[j] > v) {
            ids[j + 1] = ids[j];
            j--;
        }
        ids[j + 1] = v;
    }
    *out = ids;
    return cnt;
}

static void blit_scaled(uint8_t *frame, int fw, int fh, const res_bitmap *bm,
                        int scale, int vflip)
{
    int x, y;
    int ox = (fw - bm->w * scale) / 2;
    int oy = (fh - bm->h * scale) / 2;
    for (y = 0; y < bm->h * scale; y++) {
        int dy = oy + y;
        int sy = vflip ? bm->h - 1 - y / scale : y / scale;
        if (dy < 0 || dy >= fh)
            continue;
        for (x = 0; x < bm->w * scale; x++) {
            int dx = ox + x;
            uint8_t v;
            if (dx < 0 || dx >= fw)
                continue;
            v = bm->px[sy * bm->w + x / scale];
            if (v != 0)
                frame[dy * fw + dx] = v;
        }
    }
}

int main(int argc, char **argv)
{
    engine_arena *game = engine_arena_create(256 * 1024 * 1024);
    engine_arena *scratch = engine_arena_create(4 * 1024 * 1024);
    engine_platform *plat = NULL;
    engine_palette pal;
    uint8_t *frame;
    char datadir[512];
    const char *datadir_in = "~/Games/DOS/DarkSun/SL/data";
    const char *backend = "sdl3";
    sprite_family fams[4];
    int nfam = 0, fam_i = 0;
    int scale = 4;
    int want_id = -1;
    int vflip = 0;
    int npal = 0;
    int32_t pal_ids[4];
    int pal_i = 0;
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
            backend = argv[++i];
        else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc)
            datadir_in = argv[++i];
        else if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc)
            scale = atoi(argv[++i]);
        else if (strcmp(argv[i], "--ppm") == 0 && i + 1 < argc)
            setenv("ENGINE_NULL_OUT", argv[++i], 1);
        else if (strcmp(argv[i], "--fam") == 0 && i + 1 < argc)
            fam_i = atoi(argv[++i]);
        else if (strcmp(argv[i], "--id") == 0 && i + 1 < argc)
            want_id = atoi(argv[++i]);
    }
    if (datadir_in[0] == '~') {
        const char *home = getenv("HOME");
        snprintf(datadir, sizeof(datadir), "%s%s", home ? home : "",
                 datadir_in + 1);
    } else {
        snprintf(datadir, sizeof(datadir), "%s", datadir_in);
    }

    if (strcmp(backend, "null") == 0)
        plat = engine_platform_null();
#ifdef WITH_SDL3
    else if (strcmp(backend, "sdl3") == 0)
        plat = engine_platform_sdl3();
#endif
    if (!plat) {
        fprintf(stderr, "unknown platform '%s'\n", backend);
        return 2;
    }

    /* load the three resource files */
    {
        char p[512];
        nfiles = 0;
        snprintf(p, sizeof(p), "%s/RESOURCE.GFF", datadir);
        files[nfiles] = gff_open(game, p);
        if (files[nfiles]) { gff_index_chunks(files[nfiles]); nfiles++; }
        snprintf(p, sizeof(p), "%s/GPLDATA.GFF", datadir);
        files[nfiles] = gff_open(game, p);
        if (files[nfiles]) { gff_index_chunks(files[nfiles]); nfiles++; }
        snprintf(p, sizeof(p), "%s/SEGOBJEX.GFF", datadir);
        files[nfiles] = gff_open(game, p);
        if (files[nfiles]) { gff_index_chunks(files[nfiles]); nfiles++; }
        if (nfiles == 0) {
            fprintf(stderr, "no data files found in %s\n", datadir);
            return 2;
        }
    }

    if (res_palette_load(NULL, files[0], &pal) != 0)
        memset(&pal, 0, sizeof(pal));

    /* families: BMP (world sprites), WALL, ICON, PORT */
    {
        static const char *const KINDS[] = { "BMP ", "WALL", "ICON", "PORT" };
        for (i = 0; i < 4; i++) {
            gff_file *f = NULL;
            int j, k, n = gff_chunk_count(files[0]);
            /* find which loaded file carries this kind */
            for (k = 0; k < nfiles && !f; k++) {
                int cnt = gff_chunk_count(files[k]);
                for (j = 0; j < cnt; j++) {
                    const gff_chunk *c = gff_chunk_at(files[k], j);
                    if (memcmp(c->kind, KINDS[i], 4) == 0) {
                        f = files[k];
                        break;
                    }
                }
            }
            if (!f)
                continue;
            fams[nfam].kind = KINDS[i];
            fams[nfam].file = f;
            fams[nfam].nids = collect_ids(f, KINDS[i], &fams[nfam].ids);
            fams[nfam].cur = 0;
            fams[nfam].fail = 0;
            fams[nfam].bottom_up = 0; /* every DS1-RLE family is top-down */
            nfam++;
        }
    }
    if (nfam == 0) {
        fprintf(stderr, "no sprite families found\n");
        return 2;
    }
    if (fam_i >= nfam)
        fam_i = 0;
    if (want_id >= 0) {
        int j;
        for (j = 0; j < fams[fam_i].nids; j++)
            if (fams[fam_i].ids[j] == want_id) {
                fams[fam_i].cur = j;
                break;
            }
    }

    /* palettes to cycle with P: CPAL 300 (regions), CPAL 200 (rust),
     * PAL 1000/1001 (UI/world) — all from RESOURCE */
    {
        int32_t pal_ids[] = { 300, 200, 1000, 1001 };
        int pi, found0 = 0;
        for (pi = 0; pi < 4; pi++) {
            const gff_chunk *c = gff_find(files[0], "CPAL", pal_ids[pi]);
            if (!c)
                c = gff_find(files[0], "PAL", pal_ids[pi]);
            if (c && c->length >= 768)
                pal_ids[found0++] = pal_ids[pi];
        }
        npal = found0;
    }
    if (plat->video_init(plat, VIEW_W, VIEW_H, &pal) != 0) {
        fprintf(stderr, "video init failed\n");
        return 2;
    }
    plat->palette_upload(plat, &pal);
    frame = (uint8_t *)engine_arena_alloc(scratch, VIEW_W * VIEW_H, 16);

    for (;;) {
        engine_input input;
        sprite_family *fam = &fams[fam_i];
        int moved = 0;
        plat->input_poll(plat, &input);
        if (input.buttons & ENGINE_BTN_QUIT)
            break;
        if ((input.buttons & ENGINE_BTN_RIGHT) &&
            !(input.buttons_prev & ENGINE_BTN_RIGHT)) {
            if (fam->cur < fam->nids - 1) { fam->cur++; moved = 1; }
        }
        if ((input.buttons & ENGINE_BTN_LEFT) &&
            !(input.buttons_prev & ENGINE_BTN_LEFT)) {
            if (fam->cur > 0) { fam->cur--; moved = 1; }
        }
        if ((input.buttons & ENGINE_BTN_DOWN) &&
            !(input.buttons_prev & ENGINE_BTN_DOWN)) {
            fam_i = (fam_i + 1) % nfam;
            moved = 1;
        }
        if ((input.buttons & ENGINE_BTN_UP) &&
            !(input.buttons_prev & ENGINE_BTN_UP)) {
            fam_i = (fam_i + nfam - 1) % nfam;
            moved = 1;
        }
        if ((input.buttons & ENGINE_BTN_FLIP) &&
            !(input.buttons_prev & ENGINE_BTN_FLIP)) {
            vflip = !vflip;
            moved = 1;
        }
        if ((input.buttons & ENGINE_BTN_PAL) &&
            !(input.buttons_prev & ENGINE_BTN_PAL)) {
            if (npal) {
                pal_i = (pal_i + 1) % npal;
                {
                    const gff_chunk *c = NULL;
                    c = gff_find(files[0], "CPAL", pal_ids[pal_i]);
                    if (!c)
                        c = gff_find(files[0], "PAL", pal_ids[pal_i]);
                    if (c && c->length >= 768) {
                        const uint8_t *d = gff_file_bytes(files[0]) + c->location;
                        int ci;
                        for (ci = 0; ci < 256; ci++) {
                            pal.r[ci] = (uint8_t)(d[ci*3] << 2);
                            pal.g[ci] = (uint8_t)(d[ci*3+1] << 2);
                            pal.b[ci] = (uint8_t)(d[ci*3+2] << 2);
                        }
                        plat->palette_upload(plat, &pal);
                    }
                }
            }
            moved = 1;
        }

        memset(frame, 0, VIEW_W * VIEW_H);
        {
            gff_chunk tmp;
            const gff_chunk *c;
            int32_t id = fam->ids[fam->cur];
            res_bitmap bm;
            /* locate the chunk (kind, id) */
            c = NULL;
            {
                int j, n = gff_chunk_count(fam->file);
                for (j = 0; j < n; j++) {
                    const gff_chunk *cc = gff_chunk_at(fam->file, j);
                    if (memcmp(cc->kind, fam->kind, 4) == 0 && cc->id == id) {
                        c = cc;
                        break;
                    }
                }
            }
            if (c && res_bitmap_decode_ex(fam->file, c, &bm,
                                          fam->bottom_up) == 0) {
                blit_scaled(frame, VIEW_W, VIEW_H, &bm, scale, vflip);
                fam->fail = 0;
            } else {
                fam->fail = 1;
                fprintf(stderr, "spritex: %s %d DECODE FAILED\n", fam->kind, id);
            }

            /* status line: kind/id/scale in the top-left corner */
            for (i = 0; i < VIEW_W && i < 60; i++)
                frame[i] = 0;
            (void)moved;
        }
        plat->video_present(plat, frame, VIEW_W);
    }

    plat->shutdown(plat);
    engine_arena_destroy(scratch);
    engine_arena_destroy(game);
    return 0;
}
