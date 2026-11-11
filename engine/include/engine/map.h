/* engine/map.h — region viewport renderer (floors, walls, entities). */
#ifndef ENGINE_MAP_H
#define ENGINE_MAP_H

#include "engine/engine.h"
#include "engine/res.h"

#define REGION_VIEW_W 320
#define REGION_VIEW_H 200

typedef struct dsun_region_view {
    gff_file *rgn, *res, *gpl, *obj;
    res_heap heap;
    int region_number;
    const gff_chunk *rmap, *gmap;
    const gff_chunk *etab;
    uint32_t etab_off, etab_len;
} dsun_region_view;

/* Load the four files and resolve region chunks. region_path is used to
 * derive the region number (RGN02.GFF -> 2). Returns 0 on success. */
int region_view_init(dsun_region_view *v, engine_arena *arena,
                     const char *region_path, const char *resource_path,
                     const char *gpldata_path, const char *segobjex_path);

/* Render the 3 layers into an 8-bit paletted frame (fw x fh) with the
 * viewport origin at tile (vx, vy). Caller allocates frame. */
void region_view_render(const dsun_region_view *v, uint8_t *frame,
                        int fw, int fh, int vx, int vy);

#endif
