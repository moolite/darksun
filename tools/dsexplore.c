/* dsexplore.c — standalone resource explorer for Dark Sun game data.
 *
 * Textures and palettes first: browse every texture the scene can reach
 * (region tiles, walls, object sprites and their BMP assets, RESOURCE.GFF
 * interface art, GPLDATA portraits) and view each one under any palette in
 * the data, so the right-texture / right-palette questions are answerable
 * by eye. Live engine state is deliberately out of scope.
 *
 * Headless (always built):
 *   dsexplore DATADIR --list
 *   dsexplore DATADIR --info KIND:ID
 *   dsexplore DATADIR --export KIND:ID [--palette N] --out FILE.ppm
 * Kinds: tile, wall, objbmp, sprite, bmp, icon, port.
 *
 * Interactive (WITH_SDL3): Up/Down select, PgUp/PgDn page, Left/Right
 * change the group filter, +/- zoom, , / . switch the palette, S saves
 * the preview as a PPM, wheel scrolls, click selects, Esc/Q quits.
 *
 * All decode paths are the engine's (region_view, res_bitmap_decode,
 * res_portrait_load, res_palette_load_id) — the tool adds no decoding of
 * its own. */
#include "engine/arena.h"
#include "engine/gff.h"
#include "engine/gplast.h"
#include "engine/gpl.h"
#include "engine/map.h"
#include "engine/res.h"
#include "engine/uiart.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    GRP_TILE,
    GRP_WALL,
    GRP_OBJBMP,
    GRP_SPRITE,
    GRP_BMP,
    GRP_ICON,
    GRP_PORT,
    GRP_GPL,
    GRP_COUNT
};

static const char *const GROUP_NAMES[GRP_COUNT] = {
    "tiles", "walls", "object bmps", "sprites", "RESOURCE bmps",
    "RESOURCE icons", "portraits", "gpl scripts",
};

static const char *const KIND_NAMES[GRP_COUNT] = {
    "tile", "wall", "objbmp", "sprite", "bmp", "icon", "port", "gpl",
};

typedef struct {
    unsigned char group;
    int32_t id;      /* heap index / asset id / chunk id */
    int w, h;        /* 0 until decoded */
    char name[56];
} entry;

typedef struct {
    int32_t id;               /* chunk id; the region arm uses -1 */
    char name[56];
    enum { PAL_REGION, PAL_GPL, PAL_CPAL } source;
} pal_entry;

typedef struct {
    engine_arena *arena;
    engine_arena *scratch;   /* per-selection decode work (reset each use) */
    char datadir[512];
    char rgn_path[600], res_path[600], gpl_path[600], obj_path[600];
    int region;
    dsun_region_view view;
    gff_file *res, *gpl;
    uiart art;
    int have_art;
    entry *entries;
    int nentries;
    pal_entry *pals;
    int npals;
} catalog;

/* --- palettes ----------------------------------------------------------- */

static int pal_load(const catalog *c, const pal_entry *pe, engine_palette *out)
{
    switch (pe->source) {
    case PAL_REGION:
        return region_view_palette(&c->view, -1, out) == 0 ? 0 : -1;
    case PAL_GPL:
        return res_palette_load_id(c->gpl, c->gpl, "PAL", pe->id, out);
    case PAL_CPAL:
        return res_palette_load_id(c->res, c->res, "CPAL", pe->id, out);
    }
    return -1;
}

/* --- catalog ------------------------------------------------------------ */

static void push_entry(catalog *c, unsigned char group, int32_t id, int w,
                       int h, const char *name)
{
    entry *e;
    c->entries = (entry *)realloc(
        c->entries, sizeof(*c->entries) * (size_t)(c->nentries + 1));
    if (!c->entries) {
        fprintf(stderr, "dsexplore: out of memory\n");
        exit(2);
    }
    e = &c->entries[c->nentries++];
    e->group = group;
    e->id = id;
    e->w = w;
    e->h = h;
    snprintf(e->name, sizeof(e->name), "%s", name);
}

static void build_catalog(catalog *c)
{
    static const struct {
        const char *kind;
        unsigned char group;
        const char *label;
    } RES_KINDS[] = {
        {"BMP ", GRP_BMP, "bmp"},
        {"ICON", GRP_ICON, "icon"},
    };
    int i;
    char name[56];

    for (i = 0; i < c->view.ntile; i++) {
        if (!c->view.tile_ok[i])
            continue;
        snprintf(name, sizeof(name), "tile %d %dx%d", i, c->view.tiles[i].w,
                 c->view.tiles[i].h);
        push_entry(c, GRP_TILE, i, c->view.tiles[i].w, c->view.tiles[i].h,
                   name);
    }
    for (i = 0; i < c->view.nwall; i++) {
        if (!c->view.wall_ok[i])
            continue;
        snprintf(name, sizeof(name), "wall %d %dx%d", i, c->view.walls[i].w,
                 c->view.walls[i].h);
        push_entry(c, GRP_WALL, i, c->view.walls[i].w, c->view.walls[i].h,
                   name);
    }
    for (i = 0; i < c->view.nbmp; i++) {
        if (!c->view.bmps[i].ok)
            continue;
        snprintf(name, sizeof(name), "objbmp %d %dx%d", i,
                 c->view.bmps[i].bm.w, c->view.bmps[i].bm.h);
        push_entry(c, GRP_OBJBMP, i, c->view.bmps[i].bm.w,
                   c->view.bmps[i].bm.h, name);
    }
    for (i = 0; (int32_t)i <= c->view.max_sprite; i++) {
        const dsun_sprite_asset *s = &c->view.sprites[i];
        if (!s->ok || s->bmp < 0 || s->bmp >= c->view.nbmp ||
            !c->view.bmps[s->bmp].ok)
            continue;
        snprintf(name, sizeof(name), "sprite %d -> objbmp %d %dx%d", i,
                 s->bmp, c->view.bmps[s->bmp].bm.w,
                 c->view.bmps[s->bmp].bm.h);
        push_entry(c, GRP_SPRITE, i, c->view.bmps[s->bmp].bm.w,
                   c->view.bmps[s->bmp].bm.h, name);
    }
    for (i = 0; i < (int)(sizeof(RES_KINDS) / sizeof(RES_KINDS[0])); i++) {
        int k, n = gff_chunk_count(c->res);
        for (k = 0; k < n; k++) {
            const gff_chunk *ch = gff_chunk_at(c->res, k);
            if (ch && memcmp(ch->kind, RES_KINDS[i].kind, 4) == 0) {
                snprintf(name, sizeof(name), "%s %d", RES_KINDS[i].label,
                         ch->id);
                push_entry(c, RES_KINDS[i].group, ch->id, 0, 0, name);
            }
        }
    }
    {
        int k, n = gff_chunk_count(c->gpl);
        for (k = 0; k < n; k++) {
            const gff_chunk *ch = gff_chunk_at(c->gpl, k);
            if (ch && memcmp(ch->kind, "PORT", 4) == 0) {
                snprintf(name, sizeof(name), "port %d", ch->id);
                push_entry(c, GRP_PORT, ch->id, 0, 0, name);
            } else if (ch && memcmp(ch->kind, "GPL ", 4) == 0) {
                snprintf(name, sizeof(name), "gpl %d", ch->id);
                push_entry(c, GRP_GPL, ch->id, 0, 0, name);
            }
        }
    }
    /* palettes: the region arm, GPLDATA PAL ids, RESOURCE CPAL ids */
    c->npals = 0;
    c->pals = (pal_entry *)realloc(c->pals, sizeof(*c->pals) * 8);
    c->pals[c->npals].id = -1;
    c->pals[c->npals].source = PAL_REGION;
    snprintf(c->pals[c->npals].name, sizeof(c->pals[0].name),
             "region PAL (auto)");
    c->npals++;
    {
        int k, n = gff_chunk_count(c->gpl);
        for (k = 0; k < n; k++) {
            const gff_chunk *ch = gff_chunk_at(c->gpl, k);
            if (ch && memcmp(ch->kind, "PAL ", 4) == 0) {
                c->pals = (pal_entry *)realloc(
                    c->pals, sizeof(*c->pals) * (size_t)(c->npals + 1));
                c->pals[c->npals].id = ch->id;
                c->pals[c->npals].source = PAL_GPL;
                snprintf(c->pals[c->npals].name, sizeof(c->pals[0].name),
                         "GPLDATA PAL %d", ch->id);
                c->npals++;
            }
        }
        n = gff_chunk_count(c->res);
        for (k = 0; k < n; k++) {
            const gff_chunk *ch = gff_chunk_at(c->res, k);
            if (ch && memcmp(ch->kind, "CPAL", 4) == 0) {
                c->pals = (pal_entry *)realloc(
                    c->pals, sizeof(*c->pals) * (size_t)(c->npals + 1));
                c->pals[c->npals].id = ch->id;
                c->pals[c->npals].source = PAL_CPAL;
                snprintf(c->pals[c->npals].name, sizeof(c->pals[0].name),
                         "RESOURCE CPAL %d", ch->id);
                c->npals++;
            }
        }
    }
    /* RESOURCE art sizes, through the decoded table */
    if (c->have_art) {
        for (i = 0; i < c->nentries; i++) {
            entry *e = &c->entries[i];
            const uiart_sprite *s;
            if (e->group != GRP_BMP && e->group != GRP_ICON)
                continue;
            s = uiart_get(&c->art,
                          e->group == GRP_BMP ? UIART_BMP : UIART_ICON,
                          e->id);
            if (s) {
                e->w = s->bm.w;
                e->h = s->bm.h;
            }
        }
    }
}

static const entry *find_entry(const catalog *c, const char *kind,
                               int32_t id)
{
    int i, g = -1;
    for (i = 0; i < GRP_COUNT; i++)
        if (strcmp(KIND_NAMES[i], kind) == 0)
            g = i;
    if (g < 0)
        return NULL;
    for (i = 0; i < c->nentries; i++)
        if (c->entries[i].group == g && c->entries[i].id == id)
            return &c->entries[i];
    return NULL;
}

/* Decode an entry's bitmap into `out`. `slot` backs lazily decoded art
 * (portraits) whose px the caller keeps alive. 0 on success. */
static int entry_bitmap(const catalog *c, const entry *e, res_bitmap *out)
{
    switch (e->group) {
    case GRP_TILE:
        if (e->id >= c->view.ntile || !c->view.tile_ok[e->id])
            return -1;
        *out = c->view.tiles[e->id];
        return 0;
    case GRP_WALL:
        if (e->id >= c->view.nwall || !c->view.wall_ok[e->id])
            return -1;
        *out = c->view.walls[e->id];
        return 0;
    case GRP_OBJBMP:
        if (e->id >= c->view.nbmp || !c->view.bmps[e->id].ok)
            return -1;
        *out = c->view.bmps[e->id].bm;
        return 0;
    case GRP_SPRITE: {
        const dsun_sprite_asset *s =
            e->id <= c->view.max_sprite ? &c->view.sprites[e->id] : NULL;
        if (!s || !s->ok || s->bmp < 0 || s->bmp >= c->view.nbmp ||
            !c->view.bmps[s->bmp].ok)
            return -1;
        *out = c->view.bmps[s->bmp].bm;
        return 0;
    }
    case GRP_BMP:
    case GRP_ICON: {
        const uiart_sprite *s;
        if (!c->have_art)
            return -1;
        s = uiart_get(&c->art,
                      e->group == GRP_BMP ? UIART_BMP : UIART_ICON, e->id);
        if (!s)
            return -1;
        *out = s->bm;
        return 0;
    }
    case GRP_PORT:
        return res_portrait_load(c->gpl, e->id, out);
    }
    return -1;
}

/* --- script text --------------------------------------------------------- */

/* Text forms of a GPL chunk's listing. */
enum { GPL_FMT_BASIC, GPL_FMT_SEXP, GPL_FMT_DISASM };

static const char *const GPL_FMT_NAMES[3] = {"basic", "sexp", "disasm"};

/* Render GPL chunk `id` in `fmt`. Returns a malloc'd NUL-terminated
 * buffer (free when done) or NULL. Decodes into the catalog scratch
 * arena, reset per call. The raw form walks gpl_disasm_insn like
 * gpldis and stops at the first CUSTOM/unknown opcode. */
static char *gpl_text(catalog *c, int32_t id, int fmt, size_t *out_len)
{
    const gff_chunk *ch = gff_find(c->gpl, "GPL ", id);
    const uint8_t *bytes;
    char *buf = NULL;
    size_t len = 0;

    if (!ch)
        return NULL;
    bytes = gff_file_bytes(c->gpl) + ch->location;
    engine_arena_reset(c->scratch);
    if (fmt == GPL_FMT_DISASM) {
        size_t cap = 256, pos = 0;
        buf = (char *)malloc(cap);
        if (!buf)
            return NULL;
        while (pos < ch->length) {
            long branch = -1;
            char txt[160];
            size_t o, used =
                gpl_disasm_insn(bytes, ch->length, pos, &branch, txt,
                                sizeof(txt));
            if (used == 0 || used == (size_t)-1)
                break; /* CUSTOM/unknown or malformed: stop like gpldis */
            if (len + 64 > cap) {
                char *nb;
                cap = (len + 64) * 2;
                nb = (char *)realloc(buf, cap);
                if (!nb)
                    break;
                buf = nb;
            }
            if (branch >= 0)
                o = (size_t)snprintf(buf + len, cap - len,
                                     "%04zx  %s  -> %04lx\n", pos, txt,
                                     (unsigned long)branch);
            else
                o = (size_t)snprintf(buf + len, cap - len, "%04zx  %s\n",
                                     pos, txt);
            len += o;
            pos += used;
        }
    } else {
        gpl_program *p;
        FILE *fp = tmpfile();
        long n;
        if (!fp)
            return NULL;
        p = gpl_ast_decompile(c->scratch, bytes, ch->length);
        if (!p) {
            fclose(fp);
            return NULL;
        }
        if (fmt == GPL_FMT_BASIC)
            gpl_ast_write_basic(fp, p);
        else
            gpl_ast_write_sexp(fp, p);
        fflush(fp);
        n = ftell(fp);
        rewind(fp);
        if (n > 0) {
            buf = (char *)malloc((size_t)n + 1);
            if (buf && fread(buf, 1, (size_t)n, fp) == (size_t)n) {
                buf[n] = '\0';
                len = (size_t)n;
            } else {
                free(buf);
                buf = NULL;
            }
        }
        fclose(fp);
    }
    *out_len = len;
    return buf;
}

/* --- headless commands --------------------------------------------------- */

static int write_ppm(const char *path, const res_bitmap *bm,
                     const engine_palette *pal)
{
    FILE *f = fopen(path, "w");
    int x, y;
    if (!f)
        return -1;
    fprintf(f, "P6\n%d %d\n255\n", bm->w, bm->h);
    for (y = 0; y < bm->h; y++)
        for (x = 0; x < bm->w; x++) {
            uint8_t idx = bm->px[(size_t)y * bm->w + x];
            uint8_t px3[3] = {pal->r[idx], pal->g[idx], pal->b[idx]};
            fwrite(px3, 1, 3, f);
        }
    fclose(f);
    return 0;
}

static int default_palette_for(const catalog *c, unsigned char group,
                               int32_t *out)
{
    int i;
    (void)c;
    switch (group) {
    case GRP_TILE:
    case GRP_WALL:
    case GRP_OBJBMP:
    case GRP_SPRITE:
        *out = -1; /* the region arm */
        return 0;
    default:
        /* the arena's verified dialogue palette, when present */
        for (i = 0; i < c->npals; i++)
            if (c->pals[i].source == PAL_GPL && c->pals[i].id == 41) {
                *out = 41;
                return 0;
            }
        *out = -1;
        return 0;
    }
}

static const pal_entry *pal_by_id(const catalog *c, int32_t id)
{
    int i;
    for (i = 0; i < c->npals; i++) {
        if (id == -1 && c->pals[i].source == PAL_REGION)
            return &c->pals[i];
        if (id >= 0 && c->pals[i].id == id)
            return &c->pals[i];
    }
    return NULL;
}

static int parse_kind_id(const char *spec, char *kind, size_t kcap,
                         int32_t *id)
{
    const char *colon = strchr(spec, ':');
    if (!colon || (size_t)(colon - spec) >= kcap)
        return -1;
    memcpy(kind, spec, (size_t)(colon - spec));
    kind[colon - spec] = '\0';
    *id = (int32_t)strtol(colon + 1, NULL, 0);
    return 0;
}

static int cmd_export(catalog *c, const char *spec, int32_t pal_id,
                      const char *out_path, int fmt)
{
    char kind[16];
    int32_t id;
    const entry *e;
    res_bitmap bm;
    engine_palette pal;
    const pal_entry *pe;

    if (parse_kind_id(spec, kind, sizeof(kind), &id) != 0) {
        fprintf(stderr, "dsexplore: bad --export spec '%s' (kind:id)\n",
                spec);
        return 2;
    }
    e = find_entry(c, kind, id);
    if (!e) {
        fprintf(stderr, "dsexplore: no %s %d in the catalog\n", kind, id);
        return 2;
    }
    if (e->group == GRP_GPL) {
        size_t len = 0;
        char *text = gpl_text(c, id, fmt, &len);
        FILE *fp;
        if (!text) {
            fprintf(stderr, "dsexplore: gpl %d did not render\n", id);
            return 2;
        }
        fp = fopen(out_path, "wb");
        if (!fp || fwrite(text, 1, len, fp) != len) {
            fprintf(stderr, "dsexplore: cannot write %s\n", out_path);
            free(text);
            return 2;
        }
        fclose(fp);
        printf("exported gpl %d (%s) -> %s\n", id, GPL_FMT_NAMES[fmt],
               out_path);
        free(text);
        return 0;
    }
    if (entry_bitmap(c, e, &bm) != 0) {
        fprintf(stderr, "dsexplore: %s %d did not decode\n", kind, id);
        return 2;
    }
    if (pal_id < 0)
        default_palette_for(c, e->group, &pal_id);
    pe = pal_by_id(c, pal_id);
    if (!pe) {
        fprintf(stderr, "dsexplore: no palette %d\n", pal_id);
        return 2;
    }
    if (pal_load(c, pe, &pal) != 0) {
        fprintf(stderr, "dsexplore: palette '%s' failed to load\n",
                pe->name);
        return 2;
    }
    if (write_ppm(out_path, &bm, &pal) != 0) {
        fprintf(stderr, "dsexplore: cannot write %s\n", out_path);
        return 2;
    }
    printf("exported %s %d (%dx%d) with %s -> %s\n", kind, id, bm.w, bm.h,
           pe->name, out_path);
    return 0;
}

static void cmd_info(catalog *c, const char *spec, int fmt)
{
    char kind[16];
    int32_t id;
    const entry *e;
    if (parse_kind_id(spec, kind, sizeof(kind), &id) != 0 ||
        !(e = find_entry(c, kind, id))) {
        fprintf(stderr, "dsexplore: no entry '%s'\n", spec);
        exit(2);
    }
    if (e->group == GRP_GPL) {
        size_t len = 0;
        const gff_chunk *ch = gff_find(c->gpl, "GPL ", id);
        char *text = gpl_text(c, id, fmt, &len);
        printf("gpl %d (%u bytes, %s)\n", id,
               ch ? (unsigned)ch->length : 0, GPL_FMT_NAMES[fmt]);
        if (text) {
            fwrite(text, 1, len, stdout);
            free(text);
        } else {
            fprintf(stderr, "dsexplore: gpl %d did not render\n", id);
            exit(2);
        }
        return;
    }
    printf("%s %d %dx%d\n", kind, id, e->w, e->h);
}

static int catalog_load(catalog *c, const char *datadir, int region)
{
    memset(c, 0, sizeof(*c));
    snprintf(c->datadir, sizeof(c->datadir), "%s", datadir);
    snprintf(c->rgn_path, sizeof(c->rgn_path), "%s/RGN%02X.GFF", datadir,
             (unsigned)region);
    snprintf(c->res_path, sizeof(c->res_path), "%s/RESOURCE.GFF", datadir);
    snprintf(c->gpl_path, sizeof(c->gpl_path), "%s/GPLDATA.GFF", datadir);
    snprintf(c->obj_path, sizeof(c->obj_path), "%s/SEGOBJEX.GFF", datadir);
    c->region = region;
    c->arena = engine_arena_create(256u * 1024u * 1024u);
    if (!c->arena)
        return -1;
    c->scratch = engine_arena_create(8u * 1024u * 1024u);
    if (!c->scratch) {
        engine_arena_destroy(c->arena);
        c->arena = NULL;
        return -1;
    }
    c->res = gff_open(c->arena, c->res_path);
    c->gpl = gff_open(c->arena, c->gpl_path);
    if (!c->res || !c->gpl || gff_index_chunks(c->res) < 0 ||
        gff_index_chunks(c->gpl) < 0) {
        fprintf(stderr, "dsexplore: RESOURCE/GPLDATA failed to open\n");
        return -1;
    }
    if (region_view_init(&c->view, c->arena, c->rgn_path, c->res_path,
                         c->gpl_path, c->obj_path) != 0) {
        fprintf(stderr, "dsexplore: region %02X failed to load\n",
                (unsigned)region);
        return -1;
    }
    c->have_art = uiart_load(&c->art, c->arena, c->res) > 0;
    build_catalog(c);
    return 0;
}

static void catalog_free(catalog *c)
{
    engine_arena_destroy(c->scratch);
    engine_arena_destroy(c->arena);
    free(c->entries);
    free(c->pals);
}

static void usage(void)
{
    printf("usage: dsexplore DATADIR [--region HEX] [--list]\n"
           "              [--info KIND:ID] [--export KIND:ID]\n"
           "              [--palette N] [--out FILE]\n"
           "              [--script-format basic|sexp|disasm]\n");
}

static int run_headless(catalog *c, int list, const char *info_spec,
                        const char *export_spec, int32_t pal_id,
                        const char *out_path, int fmt)
{
    int rc = 0;
    if (list) {
        int counts[GRP_COUNT] = {0}, i;
        for (i = 0; i < c->nentries; i++)
            counts[c->entries[i].group]++;
        for (i = 0; i < GRP_COUNT; i++)
            printf("%-16s %d\n", GROUP_NAMES[i], counts[i]);
        printf("%-16s %d\n", "palettes", c->npals);
        printf("%-16s %d\n", "entries", c->nentries);
    } else if (info_spec) {
        cmd_info(c, info_spec, fmt);
    } else if (export_spec) {
        if (!out_path) {
            fprintf(stderr, "dsexplore: --export needs --out\n");
            return 2;
        }
        rc = cmd_export(c, export_spec, pal_id, out_path, fmt);
    } else {
        usage();
        rc = 2;
    }
    return rc;
}

static const entry *list_entry(const catalog *c, int group, int n)
{
    int i, k = 0;
    for (i = 0; i < c->nentries; i++) {
        if (group >= 0 && c->entries[i].group != group)
            continue;
        if (k == n)
            return &c->entries[i];
        k++;
    }
    return NULL;
}

static int list_count(const catalog *c, int group)
{
    int i, k = 0;
    for (i = 0; i < c->nentries; i++)
        if (group < 0 || c->entries[i].group == group)
            k++;
    return k;
}

#ifdef WITH_SDL3
/* --- the interactive browser (SDL3, all chrome in RGB space) ------------- */

#include <SDL3/SDL.h>
#include "engine/font.h"
#include "engine/fonts.h"

/* The browser is laid out in the art's own pixel space; the renderer's
 * integer logical presentation scales it to the window (2x at the default
 * 1280x800). Keep sizes and hit-testing in this space. */
#define UI_W 640
#define UI_H 400
#define WIN_W (UI_W * 2)
#define WIN_H (UI_H * 2)
#define LIST_W 300
#define BAR_H 44
#define ROW_H 26
#define TEXT_SCALE 2 /* the 6px face at 2x: readable chrome */

typedef struct {
    SDL_Window *win;
    SDL_Renderer *ren;
    gpl_font body;
    int font_ok;
    /* baked glyph atlas: codes 32..95, white on transparent */
    SDL_Texture *atlas;
    int aw, ah, acols, arows;
} ui_sdl;

static int atlas_build(ui_sdl *b)
{
    int i, r, c, maxw = 1;
    uint32_t *argb;
    const uint8_t *probe;
    if (!b->font_ok)
        return -1;
    b->arows = 4;
    b->acols = 64;
    for (i = 32; i < 96; i++) {
        int w;
        if (gpl_font_glyph(&b->body, (unsigned char)i, &w, &probe) == 0 &&
            w > maxw)
            maxw = w;
    }
    b->aw = maxw + 1;
    b->ah = b->body.height + 1;
    /* the atlas is acols x arows glyph cells; the surface must cover all of
     * them, not just one cell row (reading past the buffer garbles every
     * glyph below the first few scanlines) */
    argb = (uint32_t *)calloc(
        (size_t)b->aw * b->acols * (size_t)b->ah * b->arows, 4);
    if (!argb)
        return -1;
    for (i = 32; i < 96; i++) {
        int w, h, y, x;
        const uint8_t *gpx;
        if (gpl_font_glyph(&b->body, (unsigned char)i, &w, &gpx) != 0)
            continue;
        h = b->body.height;
        c = (i - 32) % b->acols;
        r = (i - 32) / b->acols;
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                uint8_t v = gpx[y * w + x];
                if (!v)
                    continue;
                argb[(size_t)(r * b->ah + y) * ((size_t)b->aw * b->acols) +
                     (size_t)(c * b->aw + x)] = 0xFFFFFFFFu;
            }
    }
    {
        SDL_Surface *surf = SDL_CreateSurfaceFrom(
            b->aw * b->acols, b->ah * b->arows,
            SDL_PIXELFORMAT_ARGB8888, argb,
            (int)(sizeof(uint32_t) * (size_t)b->aw * b->acols));
        SDL_Texture *tex;
        if (!surf) {
            free(argb);
            return -1;
        }
        tex = SDL_CreateTextureFromSurface(b->ren, surf);
        SDL_DestroySurface(surf);
        free(argb);
        if (!tex)
            return -1;
        /* nearest, or linear filtering bleeds neighbouring cells into the
         * glyph edges once the atlas is scaled up */
        SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
        b->atlas = tex;
    }
    return 0;
}

static void atlas_text(ui_sdl *b, int x, int y, const char *s, int bright)
{
    if (!b->atlas)
        return;
    SDL_SetTextureColorMod(b->atlas, bright ? 255 : 170, bright ? 255 : 170,
                           bright ? 255 : 190);
    for (; *s; s++) {
        unsigned ch = (unsigned char)*s;
        int c, r, w;
        const uint8_t *gpx;
        SDL_FRect src, dst;
        if (ch >= 'a' && ch <= 'z')
            ch -= 32; /* the face carries capitals only */
        if (ch < 32 || ch >= 96 ||
            gpl_font_glyph(&b->body, (unsigned char)ch, &w, &gpx) != 0) {
            x += 4 * TEXT_SCALE;
            continue;
        }
        c = (ch - 32) % b->acols;
        r = (ch - 32) / b->acols;
        src.x = (float)(c * b->aw);
        src.y = (float)(r * b->ah);
        src.w = (float)w; /* the glyph's own width: cells hold neighbours */
        src.h = (float)b->ah;
        dst.x = (float)x;
        dst.y = (float)y;
        dst.w = (float)(w * TEXT_SCALE);
        dst.h = (float)(b->ah * TEXT_SCALE);
        SDL_RenderTexture(b->ren, b->atlas, &src, &dst);
        x += (w + 1) * TEXT_SCALE;
    }
}

/* Width of a string as atlas_text lays it out (for right alignment). */
static int atlas_width(ui_sdl *b, const char *s)
{
    int total = 0, w;
    const uint8_t *gpx;
    for (; *s; s++) {
        unsigned ch = (unsigned char)*s;
        if (ch >= 'a' && ch <= 'z')
            ch -= 32;
        if (ch < 32 || ch >= 96 ||
            gpl_font_glyph(&b->body, (unsigned char)ch, &w, &gpx) != 0)
            total += 4 * TEXT_SCALE;
        else
            total += (w + 1) * TEXT_SCALE;
    }
    return total;
}

/* atlas_text, cut off at max_x: the header/footer bands share their row with
 * other fields, and the window edge is the last clip. */
static void atlas_text_clip(ui_sdl *b, int x, int y, const char *s, int bright,
                            int max_x)
{
    SDL_Rect clip;
    if (max_x <= x)
        return;
    clip.x = x;
    clip.y = 0;
    clip.w = max_x - x;
    clip.h = UI_H;
    SDL_SetRenderClipRect(b->ren, &clip);
    atlas_text(b, x, y, s, bright);
    SDL_SetRenderClipRect(b->ren, NULL);
}

static void fill(ui_sdl *b, int x, int y, int w, int h, Uint8 r, Uint8 g,
                 Uint8 bl)
{
    SDL_FRect rct = {(float)x, (float)y, (float)w, (float)h};
    SDL_SetRenderDrawColor(b->ren, r, g, bl, 255);
    SDL_RenderFillRect(b->ren, &rct);
}

typedef struct {
    int sel;
    int scroll;
    int group; /* GRP_* or -1 */
    int pal;
    int zoom;
    int32_t shown_id;
    unsigned char shown_group;
    int shown_pal;
    SDL_Texture *preview; /* the expanded selection, rebuilt on change */
    int pw, ph;
} bstate;

static void preview_release(bstate *st)
{
    if (st->preview)
        SDL_DestroyTexture(st->preview);
    st->preview = NULL;
}

/* Rebuild the preview texture: the selection expanded with the palette. */
static void preview_update(ui_sdl *b, catalog *c, bstate *st,
                           const engine_palette *pal)
{
    const entry *e = list_entry(c, st->group, st->sel);
    res_bitmap bm;
    uint32_t *argb;
    int i;
    preview_release(st);
    if (!e || entry_bitmap(c, e, &bm) != 0)
        return;
    argb = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)bm.w * bm.h);
    if (!argb)
        return;
    for (i = 0; i < bm.w * bm.h; i++) {
        uint8_t idx = bm.px[i];
        argb[i] = 0xFF000000u | ((uint32_t)pal->r[idx] << 16) |
                  ((uint32_t)pal->g[idx] << 8) | (uint32_t)pal->b[idx];
    }
    {
        SDL_Surface *surf = SDL_CreateSurfaceFrom(
            bm.w, bm.h, SDL_PIXELFORMAT_ARGB8888, argb,
            (int)(sizeof(uint32_t) * (size_t)bm.w));
        if (surf) {
            st->preview = SDL_CreateTextureFromSurface(b->ren, surf);
            SDL_DestroySurface(surf);
            if (st->preview)
                SDL_SetTextureScaleMode(st->preview,
                                        SDL_SCALEMODE_NEAREST);
            /* a new selection auto-fits: small tiles preview large, big
             * art drops to 1x (the +/- keys override afterwards) */
            if (e->id != st->shown_id || e->group != st->shown_group) {
                int fit_w = (UI_W - LIST_W - 24) / (bm.w ? bm.w : 1);
                int fit_h = (UI_H - 2 * BAR_H - 16) / (bm.h ? bm.h : 1);
                st->zoom = fit_w < fit_h ? fit_w : fit_h;
                if (st->zoom < 1)
                    st->zoom = 1;
                if (st->zoom > 8)
                    st->zoom = 8;
            }
            st->pw = bm.w;
            st->ph = bm.h;
            st->shown_id = e->id;
            st->shown_group = e->group;
            st->shown_pal = st->pal;
        }
        free(argb);
    }
}

/* Keep the selection inside the visible rows. */
static void selection_scroll_into_view(catalog *c, bstate *st, int rows)
{
    int cnt = list_count(c, st->group);
    if (st->sel >= cnt)
        st->sel = cnt - 1;
    if (st->sel < 0)
        st->sel = 0;
    if (st->sel < st->scroll)
        st->scroll = st->sel;
    if (st->sel >= st->scroll + rows)
        st->scroll = st->sel - rows + 1;
    if (st->scroll < 0)
        st->scroll = 0;
}

/* One frame of the browser. All of it lives in the 640x400 logical space
 * that the renderer scales to the window, so the hit-testing below and the
 * shapes drawn here share one coordinate system. */
static void browser_draw(ui_sdl *b, catalog *c, bstate *st)
{
    const int pane_y = BAR_H, pane_h = UI_H - 2 * BAR_H;
    const int rows = pane_h / ROW_H;
    char line[96];
    int row;

    SDL_SetRenderDrawColor(b->ren, 20, 20, 26, 255);
    SDL_RenderClear(b->ren);
    fill(b, 0, 0, UI_W, UI_H, 26, 26, 34);
    fill(b, 0, 0, LIST_W, UI_H, 32, 32, 42);
    fill(b, 0, 0, UI_W, BAR_H, 40, 40, 52);
    fill(b, 0, UI_H - BAR_H, UI_W, BAR_H, 40, 40, 52);
    atlas_text(b, 6, 6, "dsexplore", 1);
    snprintf(line, sizeof(line), "pal: %s   zoom %dx", c->pals[st->pal].name,
             st->zoom);
    {
        int pal_x = UI_W - 6 - atlas_width(b, line);
        /* the data path is long: cut it short of the palette line */
        if (pal_x < 130)
            pal_x = 130; /* an absurd palette name must not erase the path */
        atlas_text_clip(b, 120, 6, c->datadir, 0, pal_x - 8);
        atlas_text(b, pal_x, 6, line, 1);
    }
    for (row = 0; row < rows; row++) {
        const entry *le = list_entry(c, st->group, st->scroll + row);
        if (!le)
            break;
        if (st->scroll + row == st->sel)
            fill(b, 2, pane_y + row * ROW_H, LIST_W - 4, ROW_H, 60, 60, 84);
        atlas_text(b, 6, pane_y + row * ROW_H + 3, le->name,
                   st->scroll + row == st->sel);
    }
    {
        int cnt = list_count(c, st->group);
        if (st->group >= 0)
            snprintf(line, sizeof(line), "%s: %d  (left/right)",
                     GROUP_NAMES[st->group], cnt);
        else
            snprintf(line, sizeof(line), "all: %d  (left/right)", cnt);
        atlas_text_clip(b, 6, UI_H - BAR_H + 8, line, 0, LIST_W - 8);
    }
    if (st->preview) {
        SDL_FRect dst;
        int avail_w = UI_W - LIST_W - 24, avail_h = pane_h - 16;
        int zw = st->pw * st->zoom, zh = st->ph * st->zoom;
        dst.w = (float)zw;
        dst.h = (float)zh;
        dst.x = (float)(LIST_W + 12 +
                        (zw < avail_w ? (avail_w - zw) / 2 : 0));
        dst.y = (float)(pane_y + 8 +
                        (zh < avail_h ? (avail_h - zh) / 2 : 0));
        SDL_RenderTexture(b->ren, st->preview, NULL, &dst);
        snprintf(line, sizeof(line), "%s %d  %dx%d  pal %d",
                 KIND_NAMES[st->shown_group], st->shown_id, st->pw, st->ph,
                 st->shown_pal);
        atlas_text_clip(b, LIST_W + 12, UI_H - BAR_H + 8, line, 1, UI_W - 6);
    } else {
        atlas_text(b, LIST_W + 12, pane_y + 8, "(no selection)", 0);
    }
}

static int browser_run(catalog *c, const char *shot_path,
                       const char *select_spec, int32_t pal_id)
{
    ui_sdl b;
    bstate st = {0, 0, GRP_TILE, 0, 2, -1, 0, -1, NULL, 0, 0};
    engine_palette pal;
    int quit = 0, rc = 0, i;
    int rows;
    const int pane_y = BAR_H, pane_h = UI_H - 2 * BAR_H;

    memset(&b, 0, sizeof(b));
    /* Let SDL pick the session's driver (Wayland in a Wayland session). If
     * the renderer still cannot attach, the explicit driver walk below
     * catches it; SDL_VIDEODRIVER=x11 is the manual escape hatch. */
    if (SDL_Init(SDL_INIT_VIDEO) == 0) {
        fprintf(stderr, "dsexplore: SDL_Init: %s\n", SDL_GetError());
        return 2;
    }
    {
        Uint32 flags = SDL_WINDOW_RESIZABLE;
        /* ENGINE_SDL_HIDDEN: CI/video checks without a visible window */
        if (getenv("ENGINE_SDL_HIDDEN"))
            flags |= SDL_WINDOW_HIDDEN;
        b.win = SDL_CreateWindow("dsexplore", WIN_W, WIN_H, flags);
    }
    if (b.win)
        SDL_SetWindowMinimumSize(b.win, UI_W, UI_H);
    b.ren = SDL_CreateRenderer(b.win, NULL);
    if (!b.ren) {
        /* auto-pick failed: walk the drivers explicitly; on x11 the
         * accelerated ones attach, under the dummy video driver (headless
         * --shot) "software" is the one that works */
        static const char *const DRIVERS[] = {"opengl", "opengles2", "gpu",
                                              "software"};
        int k;
        for (k = 0; k < (int)(sizeof(DRIVERS) / sizeof(DRIVERS[0])) &&
                    !b.ren;
             k++)
            b.ren = SDL_CreateRenderer(b.win, DRIVERS[k]);
    }
    if (!b.win || !b.ren) {
        fprintf(stderr, "dsexplore: window/renderer failed (%s video): "
                        "%s\n",
                SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver()
                                            : "none",
                SDL_GetError());
        if (b.win)
            SDL_DestroyWindow(b.win);
        SDL_Quit();
        return 2;
    }
    fprintf(stderr, "dsexplore: video %s, renderer %s\n",
            SDL_GetCurrentVideoDriver(), SDL_GetRendererName(b.ren));
    /* The browser is laid out in a 640x400 space (the art's own pixel
     * sizes); let SDL scale that to the window so the drawing and the
     * mouse hit-testing share one coordinate system. Integer scaling keeps
     * the bitmap face crisp. */
    if (!SDL_SetRenderLogicalPresentation(b.ren, UI_W, UI_H,
                                          SDL_LOGICAL_PRESENTATION_INTEGER_SCALE))
        fprintf(stderr, "dsexplore: logical presentation: %s\n",
                SDL_GetError());
    b.font_ok = gpl_font_bind(&b.body, dsun_font_bitty,
                              dsun_font_bitty_len) == 0;
    if (atlas_build(&b) != 0)
        fprintf(stderr, "dsexplore: font atlas failed; no text\n");
    if (pal_load(c, &c->pals[st.pal], &pal) != 0)
        return 2;
    rows = pane_h / ROW_H;
    /* optional start selection/palette from the command line */
    if (select_spec) {
        char kind[16];
        int32_t id;
        int k;
        if (parse_kind_id(select_spec, kind, sizeof(kind), &id) == 0) {
            for (k = 0; k < GRP_COUNT; k++)
                if (strcmp(KIND_NAMES[k], kind) == 0)
                    st.group = k;
            for (k = 0; k < c->nentries; k++) {
                if (c->entries[k].group == st.group &&
                    c->entries[k].id == id) {
                    int n = 0;
                    for (int j = 0; j < k; j++)
                        if (st.group < 0 ||
                            c->entries[j].group == st.group)
                            n++;
                    st.sel = n;
                    break;
                }
            }
        }
    }
    if (pal_id >= 0)
        for (i = 0; i < c->npals; i++)
            if (c->pals[i].source == PAL_GPL && c->pals[i].id == pal_id) {
                st.pal = i;
                if (pal_load(c, &c->pals[st.pal], &pal) != 0)
                    return 2;
            }
    /* start settled: the selection in view and its art expanded, so the
     * browser does not open on an empty preview pane */
    selection_scroll_into_view(c, &st, rows);
    preview_update(&b, c, &st, &pal);
    /* --shot: render one settled frame, save it, exit (layout checks under
     * a headless X server) */
    if (shot_path) {
        SDL_Surface *shot;
        browser_draw(&b, c, &st);
        SDL_RenderPresent(b.ren);
        {
            SDL_Surface *shot = SDL_RenderReadPixels(b.ren, NULL);
            if (shot) {
                SDL_SaveBMP(shot, shot_path);
                SDL_DestroySurface(shot);
                printf("shot saved: %s\n", shot_path);
            }
        }
        preview_release(&st);
        if (b.atlas)
            SDL_DestroyTexture(b.atlas);
        SDL_Quit();
        return 0;
    }

    while (!quit) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT)
                quit = 1;
            else if (ev.type == SDL_EVENT_KEY_DOWN) {
                int cnt = 0, k;
                for (k = 0; k < c->nentries; k++)
                    if (st.group < 0 || c->entries[k].group == st.group)
                        cnt++;
                switch (ev.key.scancode) {
                case SDL_SCANCODE_ESCAPE:
                case SDL_SCANCODE_Q:
                    quit = 1;
                    break;
                case SDL_SCANCODE_UP:
                    if (st.sel > 0) {
                        st.sel--;
                        preview_update(&b, c, &st, &pal);
                    }
                    break;
                case SDL_SCANCODE_DOWN:
                    if (st.sel < cnt - 1) {
                        st.sel++;
                        preview_update(&b, c, &st, &pal);
                    }
                    break;
                case SDL_SCANCODE_PAGEUP:
                    st.sel = st.sel > 20 ? st.sel - 20 : 0;
                    preview_update(&b, c, &st, &pal);
                    break;
                case SDL_SCANCODE_PAGEDOWN:
                    st.sel = st.sel + 20 < cnt ? st.sel + 20 : cnt - 1;
                    preview_update(&b, c, &st, &pal);
                    break;
                case SDL_SCANCODE_LEFT:
                case SDL_SCANCODE_RIGHT: {
                    int step =
                        ev.key.scancode == SDL_SCANCODE_RIGHT ? 1 : -1;
                    int g = st.group;
                    for (k = 0; k < GRP_COUNT + 1; k++) {
                        g += step;
                        if (g >= GRP_COUNT)
                            g = -1;
                        if (g < -1)
                            g = GRP_COUNT - 1;
                        st.group = g;
                        st.sel = 0;
                        if (list_count(c, st.group) > 0)
                            break;
                    }
                    preview_update(&b, c, &st, &pal);
                    break;
                }
                case SDL_SCANCODE_MINUS:
                    if (st.zoom > 1)
                        st.zoom--;
                    break;
                case SDL_SCANCODE_EQUALS:
                    if (st.zoom < 8)
                        st.zoom++;
                    break;
                case SDL_SCANCODE_COMMA:
                case SDL_SCANCODE_PERIOD: {
                    int step =
                        ev.key.scancode == SDL_SCANCODE_PERIOD ? 1 : -1;
                    st.pal = (st.pal + step + c->npals) % c->npals;
                    if (pal_load(c, &c->pals[st.pal], &pal) == 0)
                        preview_update(&b, c, &st, &pal);
                    break;
                }
                case SDL_SCANCODE_S: {
                    const entry *cur = list_entry(c, st.group, st.sel);
                    char path[64];
                    res_bitmap save;
                    memset(&save, 0, sizeof(save));
                    if (cur && entry_bitmap(c, cur, &save) == 0) {
                        snprintf(path, sizeof(path), "explore-%s-%d.ppm",
                                 KIND_NAMES[cur->group], cur->id);
                        if (write_ppm(path, &save, &pal) == 0)
                            fprintf(stderr, "dsexplore: saved %s\n",
                                    path);
                    }
                    break;
                }
                default:
                    break;
                }
            } else if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
                st.scroll -= (int)ev.wheel.y * 3;
                if (st.scroll < 0)
                    st.scroll = 0;
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                int mx, my;
                /* logical presentation: the event's window coordinates map
                 * into the 640x400 space the browser is drawn in */
                SDL_ConvertEventToRenderCoordinates(b.ren, &ev);
                mx = (int)ev.button.x;
                my = (int)ev.button.y;
                if (mx >= 0 && mx < LIST_W && my >= pane_y &&
                    my < pane_y + pane_h) {
                    int cnt = list_count(c, st.group);
                    int row = (my - pane_y) / ROW_H + st.scroll;
                    if (row >= 0 && row < cnt) {
                        st.sel = row;
                        preview_update(&b, c, &st, &pal);
                    }
                }
            }
        }
        /* keep the selection in view */
        selection_scroll_into_view(c, &st, rows);

        /* draw */
        browser_draw(&b, c, &st);
        SDL_RenderPresent(b.ren);
        SDL_Delay(16);
    }
    preview_release(&st);
    if (b.atlas)
        SDL_DestroyTexture(b.atlas);
    SDL_Quit();
    return rc;
}

int main(int argc, char **argv)
{
    catalog c;
    const char *datadir = NULL;
    const char *export_spec = NULL, *out_path = NULL, *info_spec = NULL;
    const char *fmt_name = NULL;
    int32_t pal_id = -1;
    int region = 0x2A, list = 0, i, headless = 0, rc, fmt = GPL_FMT_BASIC;
    const char *shot_path = NULL, *select_spec = NULL;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--region") == 0 && i + 1 < argc)
            region = (int)strtol(argv[++i], NULL, 16);
        else if (strcmp(argv[i], "--list") == 0)
            list = 1;
        else if (strcmp(argv[i], "--shot") == 0 && i + 1 < argc)
            shot_path = argv[++i];
        else if (strcmp(argv[i], "--select") == 0 && i + 1 < argc)
            select_spec = argv[++i];
        else if (strcmp(argv[i], "--info") == 0 && i + 1 < argc)
            info_spec = argv[++i];
        else if (strcmp(argv[i], "--export") == 0 && i + 1 < argc)
            export_spec = argv[++i];
        else if (strcmp(argv[i], "--palette") == 0 && i + 1 < argc)
            pal_id = (int32_t)strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--script-format") == 0 && i + 1 < argc)
            fmt_name = argv[++i];
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)
            out_path = argv[++i];
        else if (argv[i][0] != '-')
            datadir = argv[i];
    }
    if (fmt_name) {
        for (fmt = 0; fmt < 3; fmt++)
            if (strcmp(GPL_FMT_NAMES[fmt], fmt_name) == 0)
                break;
        if (fmt == 3) {
            fprintf(stderr, "dsexplore: bad --script-format '%s'"
                    " (basic|sexp|disasm)\n", fmt_name);
            return 2;
        }
    }
    if (!datadir) {
        usage();
        return 2;
    }
    if (catalog_load(&c, datadir, region) != 0)
        return 2;
    if (list || info_spec || export_spec || shot_path)
        headless = 1;
    if (!headless) {
        int rc2 = browser_run(&c, NULL, NULL, -1);
        catalog_free(&c);
        return rc2;
    }
    if (shot_path) {
        rc = browser_run(&c, shot_path, select_spec, pal_id);
        catalog_free(&c);
        return rc;
    }
    rc = run_headless(&c, list, info_spec, export_spec, pal_id, out_path,
                      fmt);
    catalog_free(&c);
    return rc;
}
#else /* !WITH_SDL3 */
int main(int argc, char **argv)
{
    catalog c;
    const char *datadir = NULL;
    const char *export_spec = NULL, *out_path = NULL, *info_spec = NULL;
    const char *fmt_name = NULL;
    int32_t pal_id = -1;
    int region = 0x2A, list = 0, i, rc, fmt = GPL_FMT_BASIC;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--region") == 0 && i + 1 < argc)
            region = (int)strtol(argv[++i], NULL, 16);
        else if (strcmp(argv[i], "--list") == 0)
            list = 1;
        else if (strcmp(argv[i], "--info") == 0 && i + 1 < argc)
            info_spec = argv[++i];
        else if (strcmp(argv[i], "--export") == 0 && i + 1 < argc)
            export_spec = argv[++i];
        else if (strcmp(argv[i], "--palette") == 0 && i + 1 < argc)
            pal_id = (int32_t)strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--script-format") == 0 && i + 1 < argc)
            fmt_name = argv[++i];
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)
            out_path = argv[++i];
        else if (argv[i][0] != '-')
            datadir = argv[i];
    }
    if (fmt_name) {
        for (fmt = 0; fmt < 3; fmt++)
            if (strcmp(GPL_FMT_NAMES[fmt], fmt_name) == 0)
                break;
        if (fmt == 3) {
            fprintf(stderr, "dsexplore: bad --script-format '%s'"
                    " (basic|sexp|disasm)\n", fmt_name);
            return 2;
        }
    }
    if (!datadir || !(list || info_spec || export_spec)) {
        fprintf(stderr,
                "dsexplore: built without WITH_SDL3; use --list/--info/"
                "--export\n");
        return 2;
    }
    if (catalog_load(&c, datadir, region) != 0)
        return 2;
    rc = run_headless(&c, list, info_spec, export_spec, pal_id, out_path,
                      fmt);
    catalog_free(&c);
    return rc;
}
#endif /* WITH_SDL3 */
