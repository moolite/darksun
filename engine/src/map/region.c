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
    if (!v->rmap)
        return -1;
    if (v->etab) {
        v->etab_off = v->etab->location;
        v->etab_len = v->etab->length;
    }
    return res_heap_parse(v->rgn, &v->heap);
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

/* GMAP is a 112x112 byte grid (0x3100 bytes, wiki/formats/gff.md), which is
 * smaller than the RMAP tile grid; the world grid follows GMAP. */
#define REGION_GMAP_W 112
#define REGION_GMAP_H 112

int region_view_world_fill(const dsun_region_view *v, gpl_world *w)
{
    const uint8_t *g;
    uint32_t k;
    int x, y, added = 0, gw, gh;

    if (!v || !w || !v->rgn || !v->gmap)
        return -1;
    gw = w->width < REGION_GMAP_W ? w->width : REGION_GMAP_W;
    gh = w->height < REGION_GMAP_H ? w->height : REGION_GMAP_H;

    /* The region GMAP byte and the world obstacle byte do not share a
     * meaning (wiki/formats/rgn.md still lists GMAP value semantics as
     * open): the region stores a 5-bit wall index in the low bits, where the
     * world reads bit 0x40 as blocked. Map wall presence to blocked and
     * forward the 0x80 flag; the remaining region bits are not interpreted. */
    g = gff_file_bytes(v->rgn) + v->gmap->location;
    for (y = 0; y < gh; y++) {
        for (x = 0; x < gw; x++) {
            uint8_t src, dst = 0;
            src = g[(size_t)y * REGION_GMAP_W + (size_t)x];
            if (GMAP_WALL_INDEX(src) != 0)
                dst |= 0x40;
            if (src & 0x80)
                dst |= 0x80;
            w->gmap[(size_t)y * (size_t)w->width + (size_t)x] = dst;
        }
    }

    /* ETAB entities: x/y are tile pixel coordinates, the handle is signed
     * (negative handles are the GPL party convention). */
    if (v->etab) {
        const uint8_t *e = gff_file_bytes(v->rgn) + v->etab_off;
        for (k = 0; k < v->etab_len / 8; k++) {
            int32_t ex = rd_s16(e + k * 8);
            int32_t ey = rd_s16(e + k * 8 + 2);
            int32_t oid = rd_s16(e + k * 8 + 6);
            gpl_object *o;
            int tx = ex / TILE, ty = ey / TILE;
            if (tx < 0 || ty < 0 || tx >= w->width || ty >= w->height)
                continue; /* entity outside the world grid */
            if (gpl_world_find_object(w, oid))
                continue; /* the same handle can appear twice */
            o = gpl_world_add_object(w, oid, tx, ty, 0);
            if (!o)
                break;
            added++;
            /* Placeholder party: ETAB stores negative handles, and the real
             * active party lives in DARKRUN.GFF, so the first distinct
             * negative handles stand in until the save parser exists. */
            if (oid < 0 && w->nparty < GPL_WORLD_MAX_PARTY)
                gpl_world_add_party(w, oid, 0, 0, 10);
        }
    }
    return added;
}

void region_view_render(const dsun_region_view *v, uint8_t *frame,
                        int fw, int fh, int vx, int vy)
{
    int tx, ty;
    uint32_t k;

    memset(frame, 0, (size_t)fw * (size_t)fh);

    /* 1. floors: RMAP -> TILE heap */
    for (ty = 0; ty * TILE < fh; ty++) {
        for (tx = 0; tx * TILE < fw; tx++) {
            uint32_t mx = (uint32_t)(vx + tx), my = (uint32_t)(vy + ty);
            uint8_t rec;
            gff_chunk tmp;
            res_bitmap bm;
            if (mx >= MAP_W || my >= MAP_H)
                continue;
            rec = gff_file_bytes(v->rgn)[v->rmap->location + my * MAP_W + mx];
            if (rec >= (uint32_t)v->heap.count)
                continue;
            tmp.location = v->heap.entries[rec].off;
            tmp.length = v->heap.entries[rec].size;
            memcpy(tmp.kind, "TILE", 5);
            if (res_bitmap_decode(v->rgn, &tmp, &bm) != 0)
                continue;
            blit(frame, fw, fh, &bm, tx * TILE, ty * TILE, 0);
        }
    }

    /* 2. walls: GMAP wall index -> WALL[region*100+w-1] (GPLDATA) */
    if (v->gmap && v->region_number > 0) {
        for (ty = 0; ty * TILE < fh; ty++) {
            for (tx = 0; tx * TILE < fw; tx++) {
                uint32_t mx = (uint32_t)(vx + tx), my = (uint32_t)(vy + ty);
                uint8_t g, widx;
                int32_t wall_id;
                const gff_chunk *wc;
                res_bitmap bm;
                int sx, sy;
                if (mx >= MAP_W || my >= MAP_H)
                    continue;
                g = gff_file_bytes(v->rgn)[v->gmap->location + my * MAP_W + mx];
                widx = GMAP_WALL_INDEX(g);
                if (widx == 0)
                    continue;
                wall_id = v->region_number * 100 + (int32_t)widx - 1;
                wc = gff_find(v->gpl, "WALL", wall_id);
                if (!wc)
                    continue;
                if (res_bitmap_decode(v->gpl, wc, &bm) != 0)
                    continue;
                sx = tx * TILE + 8 - bm.w / 2;
                sy = ty * TILE + TILE - bm.h;
                blit(frame, fw, fh, &bm, sx, sy, 0);
            }
        }
    }

    /* 3. ETAB entities: record -> |ojff_id| -> OJFF anchor -> BMP sprite */
    if (v->etab) {
        const uint8_t *e = gff_file_bytes(v->rgn) + v->etab_off;
        for (k = 0; k < v->etab_len / 8; k++) {
            int32_t ex = rd_s16(e + k * 8);
            int32_t ey = rd_s16(e + k * 8 + 2);
            int32_t zoff = (int8_t)e[k * 8 + 4];
            int mirror = (e[k * 8 + 5] & 0x80) != 0;
            int32_t oid = rd_s16(e + k * 8 + 6);
            const gff_chunk *oc, *bc;
            const uint8_t *ob;
            int32_t bmp_id, xoff, yoff;
            res_bitmap bm;
            if (oid < 0)
                oid = -oid;
            oc = gff_find(v->obj, "OJFF", oid);
            if (!oc || oc->length < 0x0E)
                continue;
            ob = gff_file_bytes(v->obj) + oc->location;
            xoff = rd_s16(ob + 0x02);
            yoff = rd_s16(ob + 0x04);
            bmp_id = (int32_t)rd_u32(ob + 0x0C) & 0xFFFF;
            bc = gff_find(v->obj, "BMP ", bmp_id);
            if (!bc)
                continue;
            if (res_bitmap_decode(v->obj, bc, &bm) != 0)
                continue;
            blit(frame, fw, fh, &bm,
                 ex - xoff - vx * TILE, ey - yoff - zoff - vy * TILE, mirror);
        }
    }
}
