/* region.c — layered region renderer.
 * Layouts: wiki/formats/rgn.md + OpenDS region-formats (ETAB/OJFF anchors,
 * GMAP wall bits, 128x98 tile grid of 16px). */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/map.h"

#include <stdlib.h>
#include <string.h>

static uint32_t rd_u32(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) |
           ((uint32_t)b[3] << 24);
}

static int32_t rd_s16(const uint8_t *b)
{
    return (int16_t)((uint32_t)b[0] | ((uint32_t)b[1] << 8));
}

static int region_number_from_name(const char *path)
{
    const char *base = strrchr(path, '/');
    const char *r = base ? base + 1 : path;
    if (strncmp(r, "RGN", 3) != 0)
        return -1;
    return (int)strtol(r + 3, NULL, 16);
}

static int region_view_resolve(dsun_region_view *v, const char *region_path)
{
    v->region_number = region_number_from_name(region_path);
    v->rmap = gff_find(v->rgn, "RMAP", v->region_number);
    v->gmap = gff_find(v->rgn, "GMAP", v->region_number);
    v->etab = gff_find(v->rgn, "ETAB", v->region_number);
    v->mas = gff_find(v->gpl, "MAS ", v->region_number);
    if (!v->rmap)
        return -1;
    if (v->etab) {
        v->etab_off = v->etab->location;
        v->etab_len = v->etab->length;
    }
    if (res_heap_parse(v->rgn, &v->heap) != 0)
        return -1;
    region_view_preload(v);
    return 0;
}

int region_view_init_shared(dsun_region_view *v, engine_arena *arena,
                            const char *region_path, gff_file *res,
                            gff_file *gpl, gff_file *obj)
{
    if (!v || !res || !gpl || !obj)
        return -1;
    memset(v, 0, sizeof(*v));
    v->rgn = gff_open(arena, region_path);
    v->res = res;
    v->gpl = gpl;
    v->obj = obj;
    if (!v->rgn || gff_index_chunks(v->rgn) < 0 ||
        gff_index_chunks(v->res) < 0 || gff_index_chunks(v->gpl) < 0 ||
        gff_index_chunks(v->obj) < 0)
        return -1;
    return region_view_resolve(v, region_path);
}

int region_view_init(dsun_region_view *v, engine_arena *arena,
                     const char *region_path, const char *resource_path,
                     const char *gpldata_path, const char *segobjex_path)
{
    memset(v, 0, sizeof(*v));
    v->rgn = gff_open(arena, region_path);
    v->res = gff_open(arena, resource_path);
    v->gpl = gff_open(arena, gpldata_path);
    v->obj = gff_open(arena, segobjex_path);
    if (!v->rgn || !v->res || !v->gpl || !v->obj)
        return -1;
    if (gff_index_chunks(v->rgn) < 0 || gff_index_chunks(v->res) < 0 ||
        gff_index_chunks(v->gpl) < 0 || gff_index_chunks(v->obj) < 0)
        return -1;
    return region_view_resolve(v, region_path);
}

static void blit(uint8_t *frame, int fw, int fh, const res_bitmap *bm,
                 int dst_x, int dst_y, int mirror)
{
    int x, y;
    for (y = 0; y < bm->h; y++) {
        int dy = dst_y + y;
        if (dy < 0 || dy >= fh)
            continue;
        for (x = 0; x < bm->w; x++) {
            int dx = dst_x + x;
            uint8_t v;
            if (dx < 0 || dx >= fw)
                continue;
            v = mirror ? bm->px[y * bm->w + (bm->w - 1 - x)]
                       : bm->px[y * bm->w + x];
            if (v != 0)
                frame[dy * fw + dx] = v;
        }
    }
}

/* The heap directory's record size can be a few bytes short of the bitmap
 * record's own u32 size field (RGN02: 364 vs 367), which truncates the frame
 * and fails the decode. Trust the larger of the two, bounded by the file. */
static uint32_t heap_record_len(const dsun_region_view *v, int i)
{
    const gff_header *h = gff_get_header(v->rgn);
    const uint8_t *base = gff_file_bytes(v->rgn);
    uint32_t off = v->heap.entries[i].off;
    uint32_t len = v->heap.entries[i].size;
    uint32_t own;

    if (!h || off + 4 > h->file_size)
        return len;
    own = rd_u32(base + off);
    if (own > len && own <= h->file_size - off)
        len = own;
    return len;
}

/* SCMD slot tables from DSUN.EXE (DS:118C standing, DS:1184 walking): slot
 * = facing * 8 + action. The 8 facings collapse to the 3 drawn views (N,
 * E/W mirrored, S); diagonals reuse one of them. */
static const uint8_t SCMD_STAND_SLOT[8] = {0, 8, 8, 8, 16, 24, 24, 24};
static const uint8_t SCMD_WALK_SLOT[8] = {1, 7, 9, 15, 17, 23, 25, 31};

/* A creature animation has a walk sequence for every facing that starts
 * elsewhere than the stand frame and actually moves (the OpenDS rule). */
static int scmd_can_walk(const dsun_scmd *s)
{
    int d;
    if (!s || !s->ok || s->nrecords <= 0)
        return 0;
    for (d = 0; d < 8; d++) {
        int stand = s->slots[SCMD_STAND_SLOT[d]];
        int walk = s->slots[SCMD_WALK_SLOT[d]];
        const uint8_t *r;
        if (walk == stand || walk < 0 || walk >= s->nrecords)
            return 0;
        r = s->records + (size_t)walk * 8;
        if (r[3] == 0 && r[4] == 0)
            return 0;
    }
    return 1;
}

/* Decode every texture the region can draw: each heap tile record, this
 * region's GMAP walls and all OJFF/BMP sprites of the object file. Called once
 * at load time; the draw paths only look the results up. */
int region_view_preload(dsun_region_view *v)
{
    engine_arena *arena;
    int i, n, nchunks, total = 0;
    int32_t max_ojff = 0, max_bmp = 0, max_scmd = -1;

    if (!v || !v->rgn || !v->obj)
        return -1;
    arena = gff_arena(v->rgn);

    /* the object file's id ranges size the direct-index asset tables */
    nchunks = gff_chunk_count(v->obj);
    for (i = 0; i < nchunks; i++) {
        const gff_chunk *c = gff_chunk_at(v->obj, i);
        if (!c)
            continue;
        if (strncmp(c->kind, "OJFF", 4) == 0 && c->id > max_ojff)
            max_ojff = c->id;
        else if (strncmp(c->kind, "BMP ", 4) == 0 && c->id > max_bmp)
            max_bmp = c->id;
        else if (strncmp(c->kind, "SCMD", 4) == 0 && c->id > max_scmd)
            max_scmd = c->id;
    }

    /* heap tiles are stored top-down (row_num = y); decoding them with the
     * flip draws every floor tile upside down (verified against a game
     * screen: RGN1C matches at 2155 windows only top-down) */
    if (v->heap.count > 0) {
        v->tiles = (res_bitmap *)engine_arena_alloc(
            arena, sizeof(res_bitmap) * (size_t)v->heap.count, 8);
        v->tile_ok = (uint8_t *)engine_arena_alloc(
            arena, (size_t)v->heap.count, 1);
        if (!v->tiles || !v->tile_ok)
            return -1;
        memset(v->tile_ok, 0, (size_t)v->heap.count);
        for (i = 0; i < v->heap.count; i++) {
            gff_chunk tmp;
            memset(&tmp, 0, sizeof(tmp));
            tmp.location = v->heap.entries[i].off;
            tmp.length = heap_record_len(v, i);
            memcpy(tmp.kind, "TILE", 5);
            if (res_bitmap_decode_ex(v->rgn, &tmp, &v->tiles[i], 0) == 0) {
                v->tile_ok[i] = 1;
                v->ntile++;
            }
        }
        total += v->ntile;
    }

    /* this region's wall set: WALL[region*100 + widx - 1] */
    if (v->gpl && v->region_number > 0) {
        for (i = 1; i < DSUN_WALL_ASSETS; i++) {
            int32_t id = v->region_number * 100 + i - 1;
            const gff_chunk *wc = gff_find(v->gpl, "WALL", id);
            if (!wc)
                continue;
            if (res_bitmap_decode_ex(v->gpl, wc, &v->walls[i], 0) == 0) {
                v->wall_ok[i] = 1;
                v->nwall++;
            }
        }
        total += v->nwall;
    }

    /* sprites: decode each BMP once (same top-down DS1-RLE rows as the
     * tiles) and record the OJFF anchors */
    v->bmps = (dsun_bmp_asset *)engine_arena_alloc(
        arena, sizeof(dsun_bmp_asset) * (size_t)(max_bmp + 1), 8);
    v->sprites = (dsun_sprite_asset *)engine_arena_alloc(
        arena, sizeof(dsun_sprite_asset) * (size_t)(max_ojff + 1), 8);
    if (!v->bmps || !v->sprites)
        return -1;
    memset(v->bmps, 0, sizeof(dsun_bmp_asset) * (size_t)(max_bmp + 1));
    memset(v->sprites, 0, sizeof(dsun_sprite_asset) * (size_t)(max_ojff + 1));
    v->max_sprite = max_ojff;
    v->max_bmp = max_bmp;
    for (i = 0; i < nchunks; i++) {
        const gff_chunk *c = gff_chunk_at(v->obj, i);
        dsun_bmp_asset *b;
        int nf, f;
        if (!c || strncmp(c->kind, "BMP ", 4) != 0 || c->id < 0 ||
            c->id > max_bmp)
            continue;
        b = &v->bmps[c->id];
        nf = res_bitmap_frame_count(v->obj, c);
        if (nf < 1)
            nf = 1;
        b->frames = (res_bitmap *)engine_arena_alloc(
            arena, sizeof(res_bitmap) * (size_t)nf, 8);
        if (!b->frames)
            continue;
        memset(b->frames, 0, sizeof(res_bitmap) * (size_t)nf);
        for (f = 0; f < nf; f++)
            if (res_bitmap_decode_frame(v->obj, c, f, &b->frames[f], 0) != 0)
                break;
        if (f == 0)
            continue;
        b->nframes = f; /* only decoded frames; bad references fall to 0 */
        b->bm = b->frames[0];
        b->ok = 1;
        v->nbmp++;
    }
    /* SCMD animation scripts (the OJFF script id selects one) */
    if (max_scmd >= 0) {
        v->scmds = (dsun_scmd *)engine_arena_alloc(
            arena, sizeof(dsun_scmd) * (size_t)(max_scmd + 1), 8);
        if (!v->scmds)
            return -1;
        memset(v->scmds, 0, sizeof(dsun_scmd) * (size_t)(max_scmd + 1));
        v->nscmd = (int)max_scmd + 1;
        for (i = 0; i < nchunks; i++) {
            const gff_chunk *c = gff_chunk_at(v->obj, i);
            dsun_scmd *sc;
            int k;
            if (!c || strncmp(c->kind, "SCMD", 4) != 0 || c->id < 0 ||
                c->id > max_scmd || c->length < 0x48)
                continue;
            sc = &v->scmds[c->id];
            for (k = 0; k < 32; k++)
                sc->slots[k] = (uint16_t)(gff_file_bytes(v->obj)[c->location +
                                        k * 2] |
                                   (gff_file_bytes(v->obj)[c->location + k * 2 +
                                                           1]
                                    << 8));
            sc->records = gff_file_bytes(v->obj) + c->location + 0x48;
            sc->nrecords = (int)((c->length - 0x48) / 8);
            sc->ok = 1;
        }
    }
    for (i = 0; i < nchunks; i++) {
        const gff_chunk *c = gff_chunk_at(v->obj, i);
        const uint8_t *ob;
        int32_t bmp;
        int script;
        dsun_scmd *sc;
        if (!c || strncmp(c->kind, "OJFF", 4) != 0 || c->length < 0x0E)
            continue;
        if (c->id < 0 || c->id > max_ojff)
            continue;
        ob = gff_file_bytes(v->obj) + c->location;
        bmp = (int32_t)rd_u32(ob + 0x0C) & 0xFFFF;
        script = (int)(uint16_t)(ob[0x0E] | (ob[0x0F] << 8));
        v->sprites[c->id].bmp = bmp;
        v->sprites[c->id].xoff = rd_s16(ob + 0x02);
        v->sprites[c->id].yoff = rd_s16(ob + 0x04);
        v->sprites[c->id].script = script;
        sc = (v->scmds && script >= 0 && script < v->nscmd)
                 ? &v->scmds[script]
                 : NULL;
        v->sprites[c->id].walkable = scmd_can_walk(sc);
        if (bmp >= 0 && bmp <= max_bmp && v->bmps[bmp].ok) {
            v->sprites[c->id].ok = 1;
            v->nsprites++;
        }
    }
    total += v->nsprites;
    return total;
}

int region_view_world_fill(const dsun_region_view *v, gpl_world *w)
{
    const uint8_t *g;
    int x, y, added = 0, gw, gh;

    if (!v || !w || !v->rgn || !v->gmap)
        return -1;
    if (w->map_filled)
        return 0;
    /* RMAP and GMAP are 128x98 byte grids (12,544 bytes): vertical coherence
     * at that stride is far better than at 112x112, so the world follows it. */
    gw = w->width < MAP_W ? w->width : MAP_W;
    gh = w->height < MAP_H ? w->height : MAP_H;

    /* GMAP carries the original engine's collision bits: 0x40 is
     * MAP_BLOCK (impassable) and 0x80 is the script-settable "special"
     * flag. The DS1 GPL arm exposes both as OR/AND-NOT on the grid
     * (host codes 10-13, wiki/exe/gpl-host-api.md), and the engine's
     * own line test stops on 0x40. The low five bits are a render-only
     * wall sprite index: wall sprites are bottom-anchored on the tile
     * in front of the solid geometry, so wall presence must NOT set
     * the block bit. The world grid uses the same bit meanings, so
     * forward them as-is. */
    g = gff_file_bytes(v->rgn) + v->gmap->location;
    for (y = 0; y < gh; y++) {
        for (x = 0; x < gw; x++) {
            uint8_t src = g[(size_t)y * MAP_W + (size_t)x];
            w->gmap[(size_t)y * (size_t)w->width + (size_t)x] =
                (uint8_t)(src & 0xC0);
        }
    }

    /* ETAB is the region's entity-placement table (OpenDS region-formats):
     * 8-byte records {s16 x px, s16 y px, s8 z offset, u8 flags, s16 object
     * id}. DS1 object ids are negative; abs(id) is the OJFF sprite record.
     * Several placements may share one OJFF id (arena spectators), so the
     * first instance keeps the ETAB id as its GPL handle (triggers bind to
     * it) and duplicates get a synthetic handle. Placements outside the
     * 128x98 grid are off-grid staging entries and are skipped (DS1 RGN02
     * carries 93 of them). */
    if (v->etab && v->etab_len >= 8) {
        const uint8_t *e = gff_file_bytes(v->rgn) + v->etab_off;
        uint32_t n = v->etab_len / 8, k;
        for (k = 0; k < n; k++) {
            const uint8_t *r = e + (size_t)k * 8;
            int32_t px = rd_s16(r);
            int32_t py = rd_s16(r + 2);
            int32_t template_id = rd_s16(r + 6);
            int32_t handle = template_id;
            int tx, ty;
            gpl_object *o;
            if (template_id == 0 || px < 0 || py < 0)
                continue;
            tx = px / TILE;
            ty = py / TILE;
            if (tx >= gw || ty >= gh)
                continue;
            while (gpl_world_find_object(w, handle))
                handle = (int32_t)(0x40000000u + k);
            o = gpl_world_add_object(w, handle, tx, ty, 0);
            if (!o)
                break;
            o->sprite = template_id < 0 ? -template_id : template_id;
            o->flags = r[5];
            o->zpos = (int8_t)r[4];
            /* ETAB places at arbitrary region pixels; the tile part drives
             * collision, the remainder keeps the sprite pixel-exact. */
            o->x_off = (int16_t)(px % TILE);
            o->y_off = (int16_t)(py % TILE);
            /* the actor animation: the sprite's OJFF anchor is the object's
             * hot point (rec+7/+8) until a SCMD record supplies one */
            {
                const dsun_sprite_asset *sa =
                    region_view_sprite_asset(v, o->sprite);
                if (sa)
                    object_set_base_anchor(o, sa->xoff, sa->yoff);
            }
            added++;
        }
    }
    w->map_filled = 1;
    /* the loaded view is the world's animation source (gpl_world_tick_anim);
     * GPL_DATA presence is the [0x1f82] flag fn_20290 tests first, and
     * fn_1df32 turns the animator on with [0x1f80] = 1 */
    if (v->gpl)
        gpl_world_attach_anim(w, v, 1, 1);
    return added;
}

int region_view_find_spawn(const dsun_region_view *v, const gpl_world *w,
                           int *x, int *y)
{
    int tx, ty, cx, cy, bx = 0, by = 0;
    long best = -1;

    if (!v || !w || !x || !y || !v->rmap)
        return 0;
    cx = w->width / 2;
    cy = w->height / 2;
    for (ty = 0; ty < w->height; ty++)
        for (tx = 0; tx < w->width; tx++) {
            int rec;
            long d;
            if (tx >= MAP_W || ty >= MAP_H)
                continue;
            rec = RES_RMAP_RECORD(
                gff_file_bytes(v->rgn)[v->rmap->location + ty * MAP_W + tx]);
            if (rec < 0 || rec >= v->heap.count)
                continue; /* no floor record there */
            if (!gpl_world_walkable(w, tx, ty))
                continue;
            d = (long)(tx - cx) * (tx - cx) + (long)(ty - cy) * (ty - cy);
            if (best < 0 || d < best) {
                best = d;
                bx = tx;
                by = ty;
            }
        }
    if (best < 0)
        return 0;
    *x = bx;
    *y = by;
    return 1;
}

/* Fill `out` from a 768-byte VGA palette chunk (6-bit components). */
static int fill_palette(const gff_file *f, const gff_chunk *c, engine_palette *out)
{
    const uint8_t *d;
    int i;
    if (!f || !c || !out || c->length < 768)
        return -1;
    d = gff_file_bytes(f) + c->location;
    for (i = 0; i < 256; i++) {
        out->r[i] = res_dac8(d[i * 3 + 0]);
        out->g[i] = res_dac8(d[i * 3 + 1]);
        out->b[i] = res_dac8(d[i * 3 + 2]);
    }
    return 0;
}
/* Which `PAL ` chunk of GPLDATA a region is drawn with.
 *
 * WHAT THE ORACLE SHOWS (resident offsets; the linear image is
 * DSUN.EXE + 0x5400, the unrelocatable overlay block appended raw, and the
 * oracle's map.tsv units cover 0..0xDA1A of it):
 *  - The image's only palette-selection data is the 46-byte table at
 *    0x4ca20 (file 0x4ca20, linear 0x51e20).  It is a region -> `PAL `
 *    id list (index 0x19 = 19, 0x1A = 2, 0x1B = 2, ... 0x2A = 41, 0x2B =
 *    23) whose zero entries read "keep the screen palette".  It is not code
 *    data: it sits inside the 0x477DA..0x4DAA0 all-zero block that runs
 *    from the end of the DOS stub's start-up code (0x477DA is the `retf`
 *    of the int 21h console helper 0:0x230b the whole program calls) to the
 *    start of the overlay manager's tables (0x4DAA0 begins "FBOV", then the
 *    resident thunk 55 8b ec 56 8b 76 06 at 0x4DAB1).  No instruction in
 *    the image takes control at any address in that block, the 46-byte byte
 *    string occurs exactly once in the image, and no word (offset or
 *    segment half) points into 0x4ca20-0x4ca4d.  It is an empty-space
 *    leftover that no reachable code reads.
 *  - The real selector is in the overlay-mapped program, none of which is
 *    in the reachable image: the int 21h DOS calls start at offset 0x000A
 *    (the runtime entry) and a `call far 0:0x230b` idles - yet its caller
 *    is at 0x39dd, which is itself inside the to-be-overwritten area (the
 *    overlay region is 0x5400..0x9DDD).  The overlay manager loads the real
 *    code over 0x5400..0x9DDD on every stub call, so the bytes at 0x5400+
 *    are not code at run time, and every palette path the oracle has mapped
 *    (fn_928e0 / fn_9178d / fn_6224c: "PAL " + id -> 0x100:0x4a4 ->
 *    fn_23494 DAC write) receives its id through the [at_9d4c] record
 *    handoff, not from a constant.
 *  - The palette id is not in the data either: RGN*.GFF carry GFFI/ETAB/
 *    GMAP/RMAP/TILE and no palette; GPLDATA's tagged fields name only
 *    GFFI/GPLI/GPLX/NAME/IT1R/PORT/PAL/WALL/MAS/GPL; RESOURCE's palette
 *    chunks are the CPAL and PAL rows (200/300, 1000/1001), no relation to
 *    a region number.  DSUN.EXE holds exactly one per-region list, the dead
 *    0x4ca20 one.
 *
 * WHAT PROVIDES 0x1A -> PAL 42 (offset 0x12a4b7, the block a live screen
 * proved) therefore is that dead table's READER inside the unmapped
 * overlay: the answer is a documented inference, not a decoded function.  To
 * keep the proven areas right, the table is reproduced below as it sits in
 * the image, with the proven 0x1A entry patched to 42 (0x1C and 0x2A already
 * read 41 there).
 *
 * Proven against captures (positional correspondence, wiki/formats/
 * palettes.md): 0x1C prison -> 41, 0x1A outside -> 42 (both agree with the
 * table entry's sign: non-zero "use this palette"), 0x2A arena -> 41.  The
 * early outdoor regions (0x02..0x08) have 0 in the table, i.e. "keep the
 * palette" = the boot palette, PAL 39.
 *
 * One more data fact checked for the fallback: every region's area art is
 * palette-index only (a map TILE frame runs past its 256-byte pixel plane
 * and keeps no DAC table; the WALL bitmap of a region likewise stores none),
 * and wherever GPLDATA gives an index one colour in every palette, the art
 * agrees with all 45 palettes - so the art cannot pick between the
 * per-area variants on its own. */

/* DSUN.EXE:0x4ca20 verbatim (region id 1..45; 0 = keep the palette), with
 * 0x1A = 42 patched in from the proven capture (the image byte reads 2). */
static const uint8_t SLPAL[] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 19, 2, 2, 4, 5, 6, 8, 8, 8, 20, 21,
    5, 19, 14, 22, 5, 17, 2, 30, 41, 44, 40, 40, 40, 40, 40, 41, 44,
    40, 40, 40, 5, 5, 41, 23, 23, 14,
};

#define SL_DEFAULT_PALETTE_ID 39 /* the boot palette, region entries of 0 */

static int sl_region_palette_pick(int region)
{
    if (region <= 0 || region >= (int)sizeof(SLPAL))
        return SL_DEFAULT_PALETTE_ID;
    if (region == 0x1A)
        return 42; /* capture-proven; the DSUN table's 2 makes the desert
                    * bright yellow, GPLDATA PAL 42 is the sand */
    if (SLPAL[region] == 0)
        return SL_DEFAULT_PALETTE_ID;
    return SLPAL[region];
}

int region_view_palette(const dsun_region_view *v, int cp_id,
                        engine_palette *out)
{
    const gff_chunk *c;
    int pid;

    if (!v || !out)
        return -1;
    /* the region's own palette (DS2/WoTR carry one per region) */
    c = gff_find(v->rgn, "PAL", 0);
    if (c && fill_palette(v->rgn, c, out) == 0)
        return 0;
    /* SL: the area palette, GPLDATA `PAL `/<id of the region table> */
    if (v->gpl && v->region_number > 0) {
        pid = sl_region_palette_pick(v->region_number);
        if (pid > 0) {
            c = gff_find(v->gpl, "PAL", pid);
            if (c && c->length >= 768 && fill_palette(v->gpl, c, out) == 0)
                return 0;
        }
    }
    /* the shared CPAL table in RESOURCE */
    if (res_palette_load_id(v->rgn, v->res, "CPAL", cp_id, out) == 0)
        return 0;
    return res_palette_load(v->rgn, v->res, out);
}

/* The table id behind region_view_palette (0 = keep the screen palette).
 * Exposed for tests/test_region_palette.c. */
int region_view_palette_id(const dsun_region_view *v, int region);
int region_view_palette_id(const dsun_region_view *v, int region)
{
    (void)v;
    return sl_region_palette_pick(region);
}

int region_view_triggers(const dsun_region_view *v, gpl_vm *vm)
{
    if (!v || !vm)
        return -1;
    if (!v->mas || !v->gpl)
        return 0;
    return gpl_vm_register_triggers(
        vm, gff_file_bytes(v->gpl) + v->mas->location, v->mas->length,
        v->region_number);
}

const dsun_sprite_asset *region_view_sprite_asset(const dsun_region_view *v,
                                                  int32_t oid)
{
    if (!v || !v->sprites)
        return NULL;
    if (oid < 0)
        oid = -oid; /* objects may be referenced by their signed handle */
    if (oid > v->max_sprite || !v->sprites[oid].ok)
        return NULL;
    return &v->sprites[oid];
}

const dsun_scmd *region_view_asset_scmd(const dsun_region_view *v,
                                        const dsun_sprite_asset *a)
{
    if (!v || !a || !v->scmds || a->script < 0 || a->script >= v->nscmd)
        return NULL;
    return v->scmds[a->script].ok ? &v->scmds[a->script] : NULL;
}

const dsun_scmd *region_view_object_scmd(const dsun_region_view *v,
                                         int32_t oid)
{
    const dsun_sprite_asset *a;
    if (!v || oid == 0)
        return NULL;
    a = region_view_sprite_asset(v, oid);
    if (!a || !a->walkable)
        return NULL;
    return region_view_asset_scmd(v, a);
}

const res_bitmap *region_view_bmp(const dsun_region_view *v, int id)
{
    if (!v || !v->bmps || id < 0 || id > v->max_bmp)
        return NULL;
    return v->bmps[id].ok ? &v->bmps[id].bm : NULL;
}

int region_view_sprite(const dsun_region_view *v, int32_t oid, dsun_sprite *out)
{
    const dsun_sprite_asset *a = region_view_sprite_asset(v, oid);
    if (!a || !out)
        return -1;
    out->xoff = a->xoff;
    out->yoff = a->yoff;
    out->bm = v->bmps[a->bmp].bm;
    return 0;
}

int region_view_sprite_frame(const dsun_region_view *v, int32_t oid, int frame,
                             dsun_sprite *out)
{
    const dsun_sprite_asset *a = region_view_sprite_asset(v, oid);
    const dsun_bmp_asset *b;
    if (!a || !out || !v->bmps)
        return -1;
    b = &v->bmps[a->bmp];
    if (!b->ok || !b->frames || b->nframes <= 0)
        return -1;
    if (frame < 0 || frame >= b->nframes)
        frame = 0;
    out->bm = b->frames[frame];
    if (a->walkable) {
        /* Creatures anchor on the hot spot. The oracle builds it from the
         * sprite frame table (fn_81f1c @0x81f8a calls far 0x20:0x17e for the
         * hot-spot list) and fn_1f8b9 (@+0x256) stores it on the object
         * record as rec+7/+8; a record with flag 0x40 takes hotx/hoty from
         * its own +5/+6 bytes instead. opends has no frame-table hot spot, so
         * the panel hot spot is the frame's bottom centre; draw_object then
         * applies the animator's per-record override (object_apply_anchor). */
        out->xoff = out->bm.w / 2;
        out->yoff = out->bm.h;
    } else {
        out->xoff = a->xoff;
        out->yoff = a->yoff;
    }
    return 0;
}

/* Hot spot / per-record nudges of one animated object, applied to the frame
 * anchor region_view_sprite_frame returns. The oracle keeps the hot point in
 * the object record (fn_1f8b9 @+0x256, rec+7/+8 -> o->anim_hot); records
 * supply it from their own +5/+6 bytes when they carry nonzero values and
 * flag 0x40 is clear (0x1fcdf..0x1fced). The screen x/y nudge (rec+9/+0xb)
 * moves the art, not the object's ground position. */
static void object_apply_anchor(const gpl_object *o, dsun_sprite *sp)
{
    int hotx = o->anim_hot[0], hoty = o->anim_hot[1];
    if (o->anim_hot_override) {
        hotx = o->anim_hotx;
        hoty = o->anim_hoty;
    }
    /* a zero pair means "no hot spot": keep the frame's bottom centre. The
     * animator seeds rec+7/+8 from the object's OJFF anchor
     * (object_set_base_anchor) so a creature without a frame-table hot spot
     * keeps its OJFF framing instead of snapping to 0/0 (fn_1f8c9 fn C
     * 0x1fcdf-0x1fced copies +5/+6 into it; the oracle re-derives +7/+8 from
     * the shared frame-table hot spot only when it differs, 0x1fc74). */
    if (hotx != 0 || hoty != 0) {
        sp->xoff = hotx;
        sp->yoff = hoty;
    }
    sp->xoff -= o->anim_x;
    sp->yoff -= o->anim_y;
}

void region_view_object_anchor(const gpl_object *o, dsun_sprite *sp)
{
    if (o && sp)
        object_apply_anchor(o, sp);
}

/* --- SCMD creature animation ------------------------------------------- */

/* The oracle's animator (fn_20290 @0x202d9, file offset 0x20:0x2d9) runs on
 * FRAMES, not milliseconds: the object record's clock stamp is compared with
 * the global frame counter [0x11d6], which fn_20752 fn B (0x20918) bumps
 * once per frame (`inc dword [0x11d6]`). DSUN.EXE renders at a fixed 60 Hz;
 * opends derives the same counter from the wall clock now_ms (region_view_anim_clock),
 * see region_view_animate. */
typedef struct scmd_step {
    int frame; /* record +0: bitmap frame (or jump target with flag 0x01) */
    int delay; /* record +1: delay in frames (see scmd_step_frames) */
    /* record +2: 0x01 jump, 0x02 stop, 0x04 mirror, 0x20 sound-slot
     * trigger, 0x40 keep object hotspot (see scmd_record_hotspot). 0x20 is
     * TESTED by the oracle's record copy (code.bin 0x1fb42: `testb
     * $0x20,es:0x2(%bx)`) to run a per-record sound: it sets object flag
     * bit 2 and calls 0x10aff with the 0x6690-table slot. NOT modelled
     * here (sound playback is out of scope); flagged so it is not mistaken
     * for data noise. 0x41 appears on SCMD 3. */
    int flags;
    int dx;    /* record +3: signed x nudge in pixels */
    int dy;    /* record +4: signed y nudge in pixels */
    int hotx;  /* record +5: hot-spot x override ... */
    int hoty;  /* record +6: ... when flags & 0x40 (fn_1f8b9 @+0x256) */
    int sound; /* record +7: sound slot id */
} scmd_step;

/* Per-record delays > 0x63 are multiplied by 10 (fn_20290 0x20323-0x20338:
 * `cmp byte [S+0x14],0x63` / `jbe` short path / `imul ax,ax,0xa` long path).
 * 255 therefore means 2550 frames, not 2.5 s. */
#define SCMD_DELAY_EXTEND_OVER 0x63
#define SCMD_DELAY_EXTEND_MUL 10

/* --- fn_20290 fn1 / fn2: what one call does to one object -----------------
 *
 * The oracle's per-frame animator is three entry points in one unit:
 *   fn2 @0x202d9 (0x202d9-0x20567)  draw one object's current record, then
 *                                   advance when it is due (table walk)
 *   fn3 @0x20568 (0x20568-0x2060c)  the same record copy WITHOUT advancing
 *                                   (any layer, no-active-set test)
 *   fn1 @0x20290 (0x20290-0x202d9)  start/restart an object's sequence
 * and the record copy itself lives in fn_1f8c9 fn C @0x1fb1f (called from
 * 0x204ac with the record pointer and the 8-byte sprite slot).
 * The due test compares the object's stamp (rec+0x1c) with the global frame
 * counter [0x11d6] and, when the stamp is inside a slot's window, with that
 * slot's frame size (struct 20 kept in segment 0x3e60). opends has one
 * animator tick per rendered frame and no slot scheduler, so the SECOND
 * condition is not modelled: see SCMD_SLOT_FRAME_TEST. */

/* The frame advance is due when the counter has passed the stamp plus the
 * record's own step: `edx = [S+0x1c] + eax; cmp edx,[0x11d6]; jbe due`
 * (0x2033a-0x20341 / 0x2034c-0x20359). The step is added to the STAMP, never
 * to the counter, so a record's delay runs from the moment it was shown and
 * a skipped call does not stretch it. */
static int scmd_due(uint32_t stamp, int step, uint32_t frame_now)
{
    return (uint32_t)(stamp + (uint32_t)step) < frame_now;
}

/* USER SPEED KNOB, not an oracle rule. The oracle's raw frame delays (a
 * 7-frame walk step lasts 117 ms at 60 Hz) looked too brisk, so the rendered
 * animation was doubled once (commit 9ea93da). That preference is kept here
 * as one explicit ratio: the step in frames is multiplied by NUM/DEN. The
 * oracle value is 1/1. The engine ignores the knob; tests set it through
 * region_view_scmd_speed to exercise the raw oracle timing. */
static int g_scmd_speed_num = 2; /* keep the user's 2x visual speed */
static int g_scmd_speed_den = 1;

void region_view_scmd_speed(int num, int den)
{
    if (num <= 0 || den <= 0) {
        g_scmd_speed_num = 1;
        g_scmd_speed_den = 1;
        return;
    }
    g_scmd_speed_num = num;
    g_scmd_speed_den = den;
}

static int scmd_step_frames(int delay)
{
    int step = delay;
    if (step > SCMD_DELAY_EXTEND_OVER)
        step *= SCMD_DELAY_EXTEND_MUL;
    if (step < 0)
        step = 0;
    return step;
}

/* Delay of one record in the engine's frame ticks: the oracle's frame step
 * scaled by the user knob, floored at one tick so a 0-delay record still
 * takes a visible frame instead of spinning the walk loop. */
static int scmd_delay_frames(uint8_t delay)
{
    int step = scmd_step_frames(delay);
    step = step * g_scmd_speed_num / g_scmd_speed_den;
    return step < 1 ? 1 : step;
}

/* Decode one 8-byte SCMD record (the layout of wiki/formats/graphics.md). */
static void scmd_read_step(const dsun_scmd *s, int idx, scmd_step *out)
{
    const uint8_t *r;
    memset(out, 0, sizeof(*out));
    if (!s || idx < 0 || idx >= s->nrecords)
        return;
    r = s->records + (size_t)idx * 8;
    out->frame = r[0];
    out->delay = r[1];
    out->flags = r[2];
    out->dx = (int8_t)r[3];
    out->dy = (int8_t)r[4];
    out->hotx = r[5];
    out->hoty = r[6];
    out->sound = r[7];
}

/* Hot spot a record hands the object (+5/+6), or -1 when flag 0x40 keeps the
 * object's own hot point (fn_1f8c9 fn C 0x1fcba-0x1fcca: `test [rec+2],0x40`
 * falls through to the +5/+6 copy). */
static int scmd_record_hotspot(const dsun_scmd *s, int idx, int *hotx,
                               int *hoty)
{
    scmd_step st;
    if (!s || idx < 0 || idx >= s->nrecords)
        return 0;
    scmd_read_step(s, idx, &st);
    if (st.flags & 0x40)
        return 0;
    *hotx = st.hotx;
    *hoty = st.hoty;
    return 1;
}

/* What one tick DRAWS (fn_20290 fn2 @0x204b7..0x20546).
 *
 * The oracle asks one dispatcher for a 6-byte entry per record
 * (0x20470-0x2048a call 0x21cdc -> 0x21d68 stores {frame=rec+0,
 * hotx=rec+5, hoty=rec+6}) and then compares the object's QUERY -- which is
 * the copy made inside the record copy, i.e. rec+0/+5/+6 as well -- with it:
 *   0x204b7-0x204df  hotx/hoty match: the record is DRAWN and its nudge is
 *                    accumulated (0x204e1 `add %di,%es:0x1a` over 0x2042a's
 *                    three calls -- that is why +9/+0xb accumulate);
 *   0x204e8-0x2050e  BOTH pointer fields are still the same entry, so
 *                    frame == rec+0 AND hotx == rec+0: true only for a frame
 *                    byte of 0, which marks "nothing new", actor frame
 *                    0xff (0x20518) and moves the index on;
 *   0x20536-0x20546  otherwise rec+0 is the next index: the jump.
 * So a jump record is a PURE index write: it is never drawn, and its target
 * is drawn on the next tick. A frame 0xff record has no sprite at all
 * (fn_1f8c9 fn C 0x1fb36) and a frame byte >= 8 ends the actor (0x205d4). */
static int scmd_drawn_record(const dsun_scmd *s, int idx)
{
    scmd_step st;
    scmd_read_step(s, idx, &st);
    if (st.flags & 0x01)
        return 0;
    if (st.frame == 0xFF || st.frame >= 8)
        return 0;
    return 1;
}

/* fn_1f8c9 fn C 0x1fdcc-0x1fdfa, the record's settling flags:
 *   0x1fde0-0x1fdf1  rec+0x14 = the record's +1 when THIS record changed the
 *                    framing (`di`, i.e. +3|+4 != 0, 0x1fd03-0x1fd18), else 0
 *                    (the same object's OJFF slot kind 2 -- 0x3972:0xC236 --
 *                    forces 0 beforehand at 0x1fcc3-0x1fce8: a walk record
 *                    always arms its own delay);
 *   0x1fdf4-0x1fdf8  rec+0x1c = [0x11d6] (the stamp restarts here);
 *   0x1fe11-0x1fe1b  flag 0x02 clears the active bit: the sequence is done. */
static void scmd_after_record(gpl_object *o, const dsun_scmd *s, int idx,
                              int framing)
{
    o->anim_step = framing ? s->records[(size_t)idx * 8 + 1] : 0;
}

/* What happens to the frame index after a record has been shown
 * (fn_20290 0x204af..0x20503):
 *   - flag 0x01 (jump): the index becomes the record's frame byte
 *     (0x204e7..0x204ef), whatever it is. SCMD 2's walk ends on a
 *     `0x02|0x01` record whose frame byte is 0, so the animator lands on the
 *     sequence's first frame, not past the table.
 *   - flag 0x02 (stop) alone: the index advances (0x204de: `inc byte
 *     [S+0x17]`); the next record lookup (0x203ef) wraps an index past the
 *     table to frame 0 (0x20436: `cl = 0`) and clears the active bit. That
 *     wrap is the walk's natural end; leaving the table ends the sequence.
 *   - flag 0x04 (mirror): game data carries it on the exported walk records
 *     and the oracle walks no such record (every walk ends on 0x02|0x01),
 *     so it ends the sequence here: the flag holds no index, and stepping
 *     onto record 51 of SCMD 2 (0x02|0x04) would advance into the western
 *     sequence of a creature facing east.
 * A jump target outside the table wraps to frame 0 on the next lookup.
 * Returns the next index, or -1 when the sequence ends here. */
static int scmd_next_index(const dsun_scmd *s, int idx)
{
    scmd_step st;
    int next;
    scmd_read_step(s, idx, &st);
    if (st.flags & 0x04)
        return -1;
    if (st.flags & 0x01)
        next = st.frame;
    else if (st.flags & 0x02)
        next = (idx + 1 >= s->nrecords) ? -1 : idx + 1;
    else
        next = idx + 1;
    if (next >= s->nrecords)
        next = 0; /* 0x20436: wrap to the first frame */
    return next;
}

static int facing_of_delta(int dx, int dy)
{
    if (dy < 0)
        return dx > 0 ? GPL_FACING_NE
                      : dx < 0 ? GPL_FACING_NW : GPL_FACING_N;
    if (dy > 0)
        return dx > 0 ? GPL_FACING_SE
                      : dx < 0 ? GPL_FACING_SW : GPL_FACING_S;
    if (dx > 0)
        return GPL_FACING_E;
    if (dx < 0)
        return GPL_FACING_W;
    return GPL_FACING_S;
}

/* The record's frame byte is 0xFF (0x1fb36-0x1fb3d: no drawing, the framing
 * copy is skipped) when the oracle draws no bitmap frame for it; keep the
 * previously shown one then. */
static void object_apply_record(gpl_object *o, const dsun_scmd *s, int idx)
{
    scmd_step st;
    if (!o || !s || idx < 0 || idx >= s->nrecords)
        return;
    scmd_read_step(s, idx, &st);
    if (st.frame != 0xFF)
        o->frame = (uint8_t)st.frame;
    /* flag 0x04: draw the frame mirrored (west view reuses the east art) */
    o->mirrored = (st.flags & 0x04) != 0;
}

/* The standing pose of a facing is the script head its stand slot (DS:118C)
 * resolves to; fn_20290 fn1 0x20290-0x202d9 starts it: the record's frame
 * byte and step (+0x17/+0x14 = rec +0 and +1, 0x202b9-0x202c7), the stamp
 * (+0x1c = [0x11d6] as handed in) and the active bit. opends restarts the
 * framing chain (the accumulated screen nudge) and hands rec+7/+8 back the
 * OJFF anchor (base_hot) as the seed for the records that carry none. */
static void object_set_stand(gpl_object *o, const dsun_scmd *s)
{
    int idx = s->slots[SCMD_STAND_SLOT[o->facing & 7]];
    o->action = GPL_ACTION_STAND;
    o->anim_facing = o->facing & 7;
    o->anim_index = idx;
    o->anim_stamp = 0;
    o->anim_dx = 0;
    o->anim_dy = 0;
    o->anim_x = 0;
    o->anim_y = 0;
    o->anim_hot_override = 0;
    o->anim_hot[0] = o->base_hot[0];
    o->anim_hot[1] = o->base_hot[1];
    object_apply_record(o, s, idx);
    o->anim_step = s->records[(size_t)idx * 8 + 1];
}

/* Start an action on `idx` (fn_20290 fn1 called with the record head the
 * slot tables resolve to). The caller runs inside the same view update, so
 * the record's stamp is that frame tick. */
static int object_apply_anchors(gpl_object *o, const dsun_scmd *s, int idx);

static void object_start_action(gpl_object *o, const dsun_scmd *s, int action,
                                int idx, uint32_t now)
{
    int standing = s->slots[SCMD_STAND_SLOT[o->facing & 7]];
    if (idx < 0 || idx >= s->nrecords || idx == standing) {
        object_set_stand(o, s);
        return;
    }
    o->action = (uint8_t)action;
    o->anim_index = idx;
    o->anim_stamp = now;
    o->anim_facing = o->facing & 7;
    o->anim_dx = 0;
    o->anim_dy = 0;
    o->anim_x = 0;
    o->anim_y = 0;
    o->anim_hot_override = 0;
    o->anim_hot[0] = o->base_hot[0];
    o->anim_hot[1] = o->base_hot[1];
    object_apply_record(o, s, idx);
    object_apply_anchors(o, s, idx);
    o->anim_step = s->records[(size_t)idx * 8 + 1];
}

/* Advance one due record. Returns 1 when the object returned to stand.
 * The frame written is the one the record became DUE on (fn_20290 fn2
 * 0x20360/0x204f7 stamp the counter as it stands), so late ticks do not
 * stretch the sequence. */
static int object_step_record(gpl_object *o, const dsun_scmd *s, int step,
                              uint32_t frame)
{
    int next, framing;
    scmd_step st;
    if (o->anim_index < 0 || o->anim_index >= s->nrecords)
        return 0;
    scmd_read_step(s, o->anim_index, &st);
    /* the record copy runs only for a drawn record (0x1fb36-0x1fb3d: frame
     * 0xFF has no sprite, so no framing and no hot point either) */
    if (st.frame != 0xFF) {
        framing = object_apply_anchors(o, s, o->anim_index);
        scmd_after_record(o, s, o->anim_index, framing);
    }
    object_apply_record(o, s, o->anim_index);
    next = scmd_next_index(s, o->anim_index);
    if (next < 0) { /* flag 0x02 on the last record: the script is done */
        object_set_stand(o, s);
        return 1;
    }
    o->anim_index = next;
    o->anim_stamp = frame;
    (void)step;
    return 0;
}

/* The record copy of fn_1f8c9 fn C (0x1fc74-0x1fd18) and fn_20290 fn2
 * (0x203ef-0x2044f), which is where ALL per-record framing comes from:
 *   0x1fc74-0x1fc97  a record with +3 == +4 == 0 whose +5/+6 already equal
 *                    the object's hot point (rec+7/+8) leaves the framing
 *                    alone (jump to 0x1fdcc) and reports "not changed";
 *   0x1fcba-0x1fced  otherwise +7/+8 = +5/+6, unless flag 0x40 keeps the
 *                    object's own hot point;
 *   0x1fcf0-0x1fd00  the screen nudge +9/+0xb is ACCUMULATED: `add [si+9],
 *                    +3` / `add [si+0xb], +4` -- per call, so the 7-frame
 *                    east walk record adds its +4/-4 seven times;
 *   0x1fd03-0x1fd18  "framing changed" is +3|+4 != 0 only.
 * Returns whether the record changed the framing (fn C's `di`). */
static int object_apply_anchors(gpl_object *o, const dsun_scmd *s, int idx)
{
    scmd_step st;
    int hotx, hoty;
    if (!o || !s || idx < 0 || idx >= s->nrecords)
        return 0;
    scmd_read_step(s, idx, &st);
    if (st.dx == 0 && st.dy == 0 && st.hotx == o->anim_hot[0] &&
        st.hoty == o->anim_hot[1])
        return 0;
    if (scmd_record_hotspot(s, idx, &hotx, &hoty)) {
        o->anim_hot[0] = (int16_t)hotx;
        o->anim_hot[1] = (int16_t)hoty;
    }
    o->anim_x = (int16_t)(o->anim_x + st.dx);
    o->anim_y = (int16_t)(o->anim_y + st.dy);
    o->anim_dx = (int16_t)st.dx;
    o->anim_dy = (int16_t)st.dy;
    return !(st.dx == 0 && st.dy == 0);
}

/* The oracle's [0x11d6] is bumped once per rendered frame and DSUN.EXE runs
 * its frame loop at a fixed 60 Hz. now_ms is the only clock the app hands the
 * engine, and that loop renders at 16 ms cadence (apps/dsun/main.c frame
 * pacing), so the frame index is now_ms * 60 / 1000. Both the region view
 * and the GPL world tick on this one clock (region_view_anim_clock). */
#define SCMD_FRAMES_PER_MS 60u
#define SCMD_MS_PER_SEC 1000u

uint32_t region_view_anim_clock(uint32_t now_ms)
{
    return (uint32_t)(((uint64_t)now_ms * SCMD_FRAMES_PER_MS) / SCMD_MS_PER_SEC);
}

/* rec+7/+8 starts as the object's OJFF anchor (the panel hot spot
 * region_view_sprite_frame falls back on): a creature whose SCMD records
 * carry 0/0 keeps it instead of snapping to the frame's top-left corner. */
void object_set_base_anchor(gpl_object *o, int hotx, int hoty)
{
    if (!o)
        return;
    o->base_hot[0] = (int16_t)hotx;
    o->base_hot[1] = (int16_t)hoty;
    if (o->anim_hot[0] == 0 && o->anim_hot[1] == 0) {
        o->anim_hot[0] = (int16_t)hotx;
        o->anim_hot[1] = (int16_t)hoty;
    }
}

/* fn_20290 fn2 for one object. The oracle runs it once per object per FRAME
 * (fn_2060c 0x206bd walks the active object list) and it moves the sequence
 * on at most ONE record per call: every path through 0x2032e..0x205b6 ends
 * at 0x205f1. A tick whose record is not due draws nothing new, a due tick
 * copies the record (0x204b7) and then either jumps (index := rec+0,
 * 0x20536) or advances. Two consequences encoded here:
 *   - a jump record is a PURE index write (scmd_drawn_record): it is not
 *     drawn and its target is drawn on the next tick, so a j loop of N
 *     records shows N pictures per N ticks, not 2N;
 *   - there is no catch-up: one record per tick whatever the lateness. */
static void object_animate(gpl_object *o, const dsun_scmd *s, uint32_t now)
{
    int step;
    if (o->anim_index < 0 || o->anim_index >= s->nrecords) {
        object_set_stand(o, s);
        return;
    }
    step = scmd_step_frames(s->records[(size_t)o->anim_index * 8 + 1]);
    if (!scmd_due(o->anim_stamp, step, now))
        return;
    object_step_record(o, s, step, now);
}


/* The object's frame tick: notice a tile step (it starts or turns the walk),
 * then run fn_20290 fn2 once. Split out of region_view_animate so the GPL
 * world (gplworld.c) can tick its own objects without a region view. */
void region_view_object_animate(const dsun_region_view *v, gpl_object *o,
                                uint32_t frame)
{
    const dsun_sprite_asset *a;
    const dsun_scmd *s;
    if (!o)
        return;
    a = region_view_sprite_asset(v, o->sprite);
    if (!a || !a->walkable || o->sprite == 0)
        return;
    s = region_view_asset_scmd(v, a);
    if (!s)
        return;
    if (o->anim_last_x < 0) {
        /* first sight: south-facing stand, the game's default */
        o->anim_last_x = o->prev_x = o->x;
        o->anim_last_y = o->prev_y = o->y;
        o->facing = GPL_FACING_S;
        object_set_stand(o, s);
        return;
    }
    if (o->x != o->anim_last_x || o->y != o->anim_last_y) {
        int dx = o->x - o->anim_last_x;
        int dy = o->y - o->anim_last_y;
        int facing = facing_of_delta(dx, dy);
        int slot;

        /* the tile this step came from, then the tile it arrived on */
        o->prev_x = o->anim_last_x;
        o->prev_y = o->anim_last_y;
        o->anim_last_x = o->x;
        o->anim_last_y = o->y;
        o->facing = (uint8_t)facing;
        /* A step taken while standing starts the walk in its direction;
         * mid-walk the sequence is not restarted (walk_continue below). */
        if (o->action == GPL_ACTION_STAND) {
            slot = SCMD_STAND_SLOT[o->facing & 7] + GPL_ACTION_WALK;
            object_start_action(o, s, GPL_ACTION_WALK,
                                (slot >= 0 && slot < 32) ? s->slots[slot] : -1,
                                frame);
        }
    }
    /* A walk that is mid-sequence keeps running on its own records: its
     * head is not the walk slot value (SCMD 2 slot 17 shows frame 2 while
     * every east walk record is frame 11..14), so restarting on every step
     * would jump into the next direction's sequence. A direction change
     * restarts only when the walk is exactly on the facing's walk slot. */
    if (o->action == GPL_ACTION_WALK && o->anim_index >= 0 &&
        (o->prev_x != o->anim_last_x || o->prev_y != o->anim_last_y) &&
        abs(o->x - o->prev_x) + abs(o->y - o->prev_y) == 1) {
        int wslot = SCMD_STAND_SLOT[o->facing & 7] + GPL_ACTION_WALK;
        if (wslot >= 0 && wslot < 32 && s->slots[wslot] == o->anim_index)
            object_start_action(o, s, GPL_ACTION_WALK, s->slots[wslot], frame);
    }
    if (o->action == GPL_ACTION_STAND) {
        if (o->anim_facing != o->facing)
            object_set_stand(o, s);
        return;
    }
    object_animate(o, s, frame);
}

void region_view_animate(dsun_region_view *v, gpl_world *w, uint32_t now_ms)
{
    int i;
    uint32_t frame;
    if (!v || !w)
        return;
    /* fn_20752 fn B @0x20918 bumps the counter once per frame; the animator
     * (fn_20290 0x20323) compares each record's stamp against it. */
    frame = region_view_anim_clock(now_ms);
    if (frame <= v->anim_frame) /* same tick again: nothing is due yet */
        return;
    v->anim_frame = frame;
    for (i = 0; i < w->nobjects; i++)
        region_view_object_animate(v, &w->objects[i], frame);
}

int region_view_facing_to(const gpl_world *w, int32_t from, int32_t to)
{
    const gpl_object *a = gpl_world_find_object(w, from);
    const gpl_object *b = gpl_world_find_object(w, to);
    if (!a || !b)
        return GPL_FACING_S;
    return facing_of_delta(b->x - a->x, b->y - a->y);
}

void region_view_play_action(dsun_region_view *v, gpl_world *w, int32_t object,
                             int action, int facing, uint32_t now_ms)
{
    gpl_object *o;
    const dsun_sprite_asset *a;
    const dsun_scmd *s;
    if (!v || !w)
        return;
    o = gpl_world_find_object(w, object);
    if (!o)
        return;
    a = region_view_sprite_asset(v, o->sprite);
    if (!a || !a->walkable)
        return;
    s = region_view_asset_scmd(v, a);
    if (!s)
        return;
    if (facing >= 0 && facing < 8)
        o->facing = (uint8_t)facing;
    o->anim_last_x = o->x;
    o->anim_last_y = o->y;
    /* the caller runs inside the same view update as region_view_animate,
     * so the action starts on the current frame tick (fn_20290 fn1) */
    {
        int slot = (action >= 0 && action < 8)
                       ? SCMD_STAND_SLOT[o->facing & 7] + action
                       : -1;
        object_start_action(o, s, action,
                            (slot >= 0 && slot < 32) ? s->slots[slot] : -1,
                            v->anim_frame);
    }
}

/* Draw one object at its pixel-exact anchor. The ETAB placement gives the
 * anchor pixel (tile*16 + sub-tile remainder) and the sprite's hot point is
 * subtracted from it; the current SCMD record's dx/dy (record +3/+4) then
 * nudge that frame only, exactly like the oracle's per-record rect x/y. */
static void draw_object(const dsun_region_view *v, const gpl_object *o,
                        uint8_t *frame, int fw, int fh, int vx, int vy)
{
    dsun_sprite sp;
    int sx, sy;
    if (!o || o->sprite == 0)
        return;
    if (region_view_sprite_frame(v, o->sprite, o->frame, &sp) != 0)
        return;
    object_apply_anchor(o, &sp);
    sx = o->x * TILE + o->x_off - sp.xoff - vx * TILE;
    sy = o->y * TILE + o->y_off - o->zpos - sp.yoff - vy * TILE;
    /* build the oracle's per-frame draw record (ds:0x57d0) and reject it
     * against the camera rect before touching pixels (code.bin 0x2050d) */
    {
        sprite_draw_rec r;
        r.x = sx;
        r.y = sy;
        r.w = sp.bm.w;
        r.h = sp.bm.h;
        r.zkey = o->id;
        if (!sprite_draw_rec_clip(&r, 0, 0, fw - 1, fh - 1))
            return;
    }
    blit(frame, fw, fh, &sp.bm, sx, sy, (o->flags & 0x80) || o->mirrored);
}

/* Rectangle reject matching the oracle's clip test (code.bin 0x2050d):
 * a record is hidden when its x is past the right edge, x+w before the left,
 * y past the bottom, or y+h before the top. A rect that merely touches the
 * edge is visible (the oracle's `jg`/`jl` are strict). Returns 1 = visible. */
int sprite_draw_rec_clip(const sprite_draw_rec *r, int left, int top,
                         int right, int bottom)
{
    if (!r)
        return 0;
    if (r->x > right)
        return 0;
    if (r->x + r->w < left)
        return 0;
    if (r->y > bottom)
        return 0;
    if (r->y + r->h < top)
        return 0;
    return 1;
}

static int object_level(const gpl_object *o)
{
    return o->y * TILE + o->y_off - o->zpos;
}

void region_view_render_objects(const dsun_region_view *v, const gpl_world *w,
                                uint8_t *frame, int fw, int fh, int vx,
                                int vy)
{
    int order[GPL_WORLD_MAX_OBJECTS];
    int n = 0, i, k;

    if (!v || !w || !frame)
        return;
    for (i = 0; i < w->nobjects; i++)
        if (w->objects[i].sprite != 0)
            order[n++] = i;
    /* painter's order: objects lower on the map draw last; the sub-tile
     * anchor keeps ETAB props ordered by their exact ground line */
    for (i = 1; i < n; i++) {
        int key = order[i];
        k = i - 1;
        while (k >= 0 && object_level(&w->objects[order[k]]) >
                              object_level(&w->objects[key])) {
            order[k + 1] = order[k];
            k--;
        }
        order[k + 1] = key;
    }
    for (i = 0; i < n; i++)
        draw_object(v, &w->objects[order[i]], frame, fw, fh, vx, vy);
}

/* Sprites are wider and taller than their 16x16 anchor tile: WALL frames
 * reach 96x63 px and object frames 96x64 px, the hot point can sit anywhere
 * inside, and ETAB z offsets reach 85 px upward. Iterate the grid with this
 * margin so a sprite anchored just outside the viewport still contributes
 * its visible part instead of popping out whole. */
#define SCENE_COL_MARGIN 6  /* 96 px */
#define SCENE_ROW_MARGIN 10 /* 64 px frame + 85 px z */

/* Walls on one map row, drawn before that row's entities: a wall sprite is
 * anchored on the tile in front of the solid geometry, so an entity on the
 * same tile stands in front of it, while entities on the row behind are
 * covered (row-major painter's order). */
static void draw_wall_row(const dsun_region_view *v, uint8_t *frame, int fw,
                          int fh, int vx, int vy, int my)
{
    int tx;
    if (!v->gmap || v->region_number <= 0 || my < 0 || my >= MAP_H)
        return;
    for (tx = -SCENE_COL_MARGIN; tx <= (fw + TILE - 1) / TILE + SCENE_COL_MARGIN;
         tx++) {
        int mx = vx + tx;
        const uint8_t *bytes = gff_file_bytes(v->rgn);
        uint8_t g, widx;
        if (mx < 0 || mx >= MAP_W)
            continue;
        g = bytes[v->gmap->location + (size_t)my * MAP_W + (size_t)mx];
        widx = GMAP_WALL_INDEX(g);
        if (widx == 0 || !v->wall_ok[widx])
            continue;
        blit(frame, fw, fh, &v->walls[widx],
             tx * TILE + 8 - v->walls[widx].w / 2,
             (my - vy) * TILE + TILE - v->walls[widx].h, 0);
    }
}

static void draw_objects_row(const dsun_region_view *v, const gpl_world *w,
                             uint8_t *frame, int fw, int fh, int vx, int vy,
                             int my)
{
    int order[GPL_WORLD_MAX_OBJECTS];
    int n = 0, i, k;
    for (i = 0; i < w->nobjects && n < GPL_WORLD_MAX_OBJECTS; i++)
        if (w->objects[i].sprite != 0 && w->objects[i].y == my)
            order[n++] = i;
    for (i = 1; i < n; i++) {
        int key = order[i];
        k = i - 1;
        while (k >= 0 && object_level(&w->objects[order[k]]) >
                              object_level(&w->objects[key])) {
            order[k + 1] = order[k];
            k--;
        }
        order[k + 1] = key;
    }
    for (i = 0; i < n; i++)
        draw_object(v, &w->objects[order[i]], frame, fw, fh, vx, vy);
}

void region_view_render_scene(const dsun_region_view *v, const gpl_world *w,
                              uint8_t *frame, int fw, int fh, int vx, int vy)
{
    int sy;
    if (!v || !frame)
        return;
    region_view_render_layers(v, frame, fw, fh, vx, vy, REGION_RENDER_FLOORS);
    /* one screen tile row at a time: walls, then that row's entities. The
     * next row draws later, so a wall covers entities behind it. Rows beyond
     * the viewport are included by SCENE_ROW_MARGIN because a sprite anchored
     * there can still overlap the visible area. */
    for (sy = -SCENE_ROW_MARGIN; sy <= (fh + TILE - 1) / TILE + SCENE_ROW_MARGIN;
         sy++) {
        int my = vy + sy;
        draw_wall_row(v, frame, fw, fh, vx, vy, my);
        if (w)
            draw_objects_row(v, w, frame, fw, fh, vx, vy, my);
    }
}

void region_view_render_layers(const dsun_region_view *v, uint8_t *frame,
                               int fw, int fh, int vx, int vy, int layers)
{
    int tx, ty;

    memset(frame, 0, (size_t)fw * (size_t)fh);

    /* 1. floors: RMAP -> TILE heap */
    for (ty = 0; (layers & REGION_RENDER_FLOORS) && ty * TILE < fh; ty++) {
        for (tx = 0; tx * TILE < fw; tx++) {
            uint32_t mx = (uint32_t)(vx + tx), my = (uint32_t)(vy + ty);
            int rec;
            if (mx >= MAP_W || my >= MAP_H)
                continue;
            rec = RES_RMAP_RECORD(
                gff_file_bytes(v->rgn)[v->rmap->location + my * MAP_W + mx]);
            if (rec < 0 || rec >= v->heap.count || !v->tile_ok[rec])
                continue;
            blit(frame, fw, fh, &v->tiles[rec], tx * TILE, ty * TILE, 0);
        }
    }

    /* 2. walls: GMAP wall index -> WALL[region*100+w-1] (GPLDATA) */
    if ((layers & REGION_RENDER_WALLS) && v->gmap && v->region_number > 0) {
        for (ty = 0; ty * TILE < fh; ty++) {
            for (tx = 0; tx * TILE < fw; tx++) {
                uint32_t mx = (uint32_t)(vx + tx), my = (uint32_t)(vy + ty);
                uint8_t g, widx;
                int sx, sy;
                if (mx >= MAP_W || my >= MAP_H)
                    continue;
                g = gff_file_bytes(v->rgn)[v->gmap->location + my * MAP_W + mx];
                widx = GMAP_WALL_INDEX(g);
                if (widx == 0 || !v->wall_ok[widx])
                    continue;
                sx = tx * TILE + 8 - v->walls[widx].w / 2;
                sy = ty * TILE + TILE - v->walls[widx].h;
                blit(frame, fw, fh, &v->walls[widx], sx, sy, 0);
            }
        }
    }

    /* ETAB is the region's event table (wiki/formats/events.md), not a sprite
     * list: drawing its records as OJFF objects showed event ids as random
     * scenery. The real object source is still being recovered. */
}

void region_view_render(const dsun_region_view *v, uint8_t *frame,
                        int fw, int fh, int vx, int vy)
{
    region_view_render_layers(v, frame, fw, fh, vx, vy, REGION_RENDER_ALL);
}
