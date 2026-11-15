/* region.c — layered region renderer.
 * Layouts: wiki/formats/rgn.md + OpenDS region-formats (ETAB/OJFF anchors,
 * GMAP wall bits, 128x98 tile grid of 16px). */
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
    v->region_number = region_number_from_name(region_path);
    v->rmap = gff_find(v->rgn, "RMAP", v->region_number);
    v->gmap = gff_find(v->rgn, "GMAP", v->region_number);
    v->etab = gff_find(v->rgn, "ETAB", v->region_number);
    /* the master script lives in GPLDATA as MAS/<region number> */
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

/* Decode every texture the region can draw: each heap tile record, this
 * region's GMAP walls and all OJFF/BMP sprites of the object file. Called once
 * at load time; the draw paths only look the results up. */
int region_view_preload(dsun_region_view *v)
{
    engine_arena *arena;
    int i, n, nchunks, total = 0;
    int32_t max_ojff = 0, max_bmp = 0;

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
    }

    /* heap tiles: bottom-up like all TILE/WALL bitmaps */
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
            if (res_bitmap_decode_ex(v->rgn, &tmp, &v->tiles[i], 1) == 0) {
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
            if (res_bitmap_decode_ex(v->gpl, wc, &v->walls[i], 1) == 0) {
                v->wall_ok[i] = 1;
                v->nwall++;
            }
        }
        total += v->nwall;
    }

    /* sprites: decode each BMP once (sprites are top-down, unlike tiles) and
     * record the OJFF anchors */
    v->bmps = (dsun_bmp_asset *)engine_arena_alloc(
        arena, sizeof(dsun_bmp_asset) * (size_t)(max_bmp + 1), 8);
    v->sprites = (dsun_sprite_asset *)engine_arena_alloc(
        arena, sizeof(dsun_sprite_asset) * (size_t)(max_ojff + 1), 8);
    if (!v->bmps || !v->sprites)
        return -1;
    memset(v->bmps, 0, sizeof(dsun_bmp_asset) * (size_t)(max_bmp + 1));
    memset(v->sprites, 0, sizeof(dsun_sprite_asset) * (size_t)(max_ojff + 1));
    v->max_sprite = max_ojff;
    for (i = 0; i < nchunks; i++) {
        const gff_chunk *c = gff_chunk_at(v->obj, i);
        if (!c || strncmp(c->kind, "BMP ", 4) != 0 || c->id < 0 ||
            c->id > max_bmp)
            continue;
        if (res_bitmap_decode_ex(v->obj, c, &v->bmps[c->id].bm, 0) == 0) {
            v->bmps[c->id].ok = 1;
            v->nbmp++;
        }
    }
    for (i = 0; i < nchunks; i++) {
        const gff_chunk *c = gff_chunk_at(v->obj, i);
        const uint8_t *ob;
        int32_t bmp;
        if (!c || strncmp(c->kind, "OJFF", 4) != 0 || c->length < 0x0E)
            continue;
        if (c->id < 0 || c->id > max_ojff)
            continue;
        ob = gff_file_bytes(v->obj) + c->location;
        bmp = (int32_t)rd_u32(ob + 0x0C) & 0xFFFF;
        v->sprites[c->id].bmp = bmp;
        v->sprites[c->id].xoff = rd_s16(ob + 0x02);
        v->sprites[c->id].yoff = rd_s16(ob + 0x04);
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
    /* RMAP and GMAP are 128x98 byte grids (12,544 bytes): vertical coherence
     * at that stride is far better than at 112x112, so the world follows it. */
    gw = w->width < MAP_W ? w->width : MAP_W;
    gh = w->height < MAP_H ? w->height : MAP_H;

    /* The region GMAP byte and the world obstacle byte do not share a
     * meaning (wiki/formats/rgn.md still lists GMAP value semantics as
     * open): the region stores a 5-bit wall index in the low bits, where the
     * world reads bit 0x40 as blocked. Map wall presence to blocked and
     * forward the 0x80 flag; the remaining region bits are not interpreted. */
    g = gff_file_bytes(v->rgn) + v->gmap->location;
    for (y = 0; y < gh; y++) {
        for (x = 0; x < gw; x++) {
            uint8_t src, dst = 0;
            src = g[(size_t)y * MAP_W + (size_t)x];
            if (GMAP_WALL_INDEX(src) != 0)
                dst |= 0x40;
            if (src & 0x80)
                dst |= 0x80;
            w->gmap[(size_t)y * (size_t)w->width + (size_t)x] = dst;
        }
    }

    /* ETAB is the region's event table (id, map index, event type, heap byte,
     * region constant), not an object list, so it must not seed world objects.
     * The real object source is still being recovered. Party members come from
     * DARKRUN.GFF (engine/save.h, ds1_party_load). */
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
            uint8_t rec;
            long d;
            if (tx >= MAP_W || ty >= MAP_H)
                continue;
            rec = gff_file_bytes(v->rgn)[v->rmap->location + ty * MAP_W + tx];
            if (rec >= (uint32_t)v->heap.count)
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
        out->r[i] = (uint8_t)(d[i * 3 + 0] << 2);
        out->g[i] = (uint8_t)(d[i * 3 + 1] << 2);
        out->b[i] = (uint8_t)(d[i * 3 + 2] << 2);
    }
    return 0;
}

int region_view_palette(const dsun_region_view *v, int cp_id,
                        engine_palette *out)
{
    const gff_chunk *c;

    if (!v || !out)
        return -1;
    /* the region's own palette (DS2/WoTR carry one per region) */
    c = gff_find(v->rgn, "PAL", 0);
    if (c && fill_palette(v->rgn, c, out) == 0)
        return 0;
    /* SL keeps one palette per region in GPLDATA: PAL/<region number> */
    if (v->gpl && v->region_number > 0) {
        c = gff_find(v->gpl, "PAL", v->region_number);
        if (c && fill_palette(v->gpl, c, out) == 0)
            return 0;
    }
    /* the shared CPAL table in RESOURCE */
    if (res_palette_load_id(v->rgn, v->res, "CPAL", cp_id, out) == 0)
        return 0;
    return res_palette_load(v->rgn, v->res, out);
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

int region_view_sprite(const dsun_region_view *v, int32_t oid, dsun_sprite *out)
{
    const dsun_sprite_asset *a;

    if (!v || !out || !v->sprites)
        return -1;
    if (oid < 0)
        oid = -oid; /* objects may be referenced by their signed handle */
    if (oid > v->max_sprite || !v->sprites[oid].ok)
        return -1;
    a = &v->sprites[oid];
    out->xoff = a->xoff;
    out->yoff = a->yoff;
    out->bm = v->bmps[a->bmp].bm;
    return 0;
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
    /* painter's order: objects lower on the map draw last */
    for (i = 1; i < n; i++) {
        int key = order[i];
        k = i - 1;
        while (k >= 0 && w->objects[order[k]].y > w->objects[key].y) {
            order[k + 1] = order[k];
            k--;
        }
        order[k + 1] = key;
    }
    for (i = 0; i < n; i++) {
        const gpl_object *o = &w->objects[order[i]];
        dsun_sprite sp;
        int sx, sy;
        if (region_view_sprite(v, o->sprite, &sp) != 0)
            continue;
        /* anchor at the tile's bottom-centre, like the ETAB records */
        sx = o->x * TILE + TILE / 2 - sp.xoff - vx * TILE;
        sy = o->y * TILE + TILE - sp.yoff - vy * TILE;
        if (sx + sp.bm.w <= 0 || sy + sp.bm.h <= 0 || sx >= fw || sy >= fh)
            continue;
        blit(frame, fw, fh, &sp.bm, sx, sy, 0);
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
            uint8_t rec;
            if (mx >= MAP_W || my >= MAP_H)
                continue;
            rec = gff_file_bytes(v->rgn)[v->rmap->location + my * MAP_W + mx];
            if (rec >= (uint32_t)v->heap.count || !v->tile_ok[rec])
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
