/* engine/map.h — region viewport renderer (floors, walls, entities). */
#ifndef ENGINE_MAP_H
#define ENGINE_MAP_H

#include "engine/engine.h"
#include "engine/gplvm.h"
#include "engine/gplworld.h"
#include "engine/res.h"

#define REGION_VIEW_W 320
#define REGION_VIEW_H 200

/* Assets are decoded once when the region loads and are then only read: the
 * heap tiles, this region's GMAP walls and the object file's BMP sprites all
 * stay in memory, so drawing never allocates or decodes. */
#define DSUN_WALL_ASSETS 32 /* the GMAP wall index is 5 bits */

typedef struct dsun_bmp_asset {
    res_bitmap bm;
    int ok;
} dsun_bmp_asset;

typedef struct dsun_sprite_asset {
    int32_t bmp; /* index into the BMP asset table */
    int xoff, yoff;
    int ok;
} dsun_sprite_asset;

typedef struct dsun_region_view {
    gff_file *rgn, *res, *gpl, *obj;
    res_heap heap;
    int region_number;
    const gff_chunk *rmap, *gmap;
    const gff_chunk *etab;
    uint32_t etab_off, etab_len;
    const gff_chunk *mas; /* GPLDATA master script for this region */
    /* preloaded at init, read-only while drawing */
    res_bitmap *tiles; /* [heap.count] */
    uint8_t *tile_ok;
    int ntile;
    res_bitmap walls[DSUN_WALL_ASSETS];
    uint8_t wall_ok[DSUN_WALL_ASSETS];
    int nwall;
    dsun_bmp_asset *bmps; /* [highest BMP id + 1] */
    int nbmp;
    dsun_sprite_asset *sprites; /* [highest OJFF id + 1] */
    int32_t max_sprite;
    int nsprites;
} dsun_region_view;

/* Decode the region's tiles, walls and object sprites once (called by
 * region_view_init). Returns the number of assets decoded, -1 on bad input. */
int region_view_preload(dsun_region_view *v);

/* Load the four files and resolve region chunks. region_path is used to
 * derive the region number (RGN02.GFF -> 2). Returns 0 on success. */
int region_view_init(dsun_region_view *v, engine_arena *arena,
                     const char *region_path, const char *resource_path,
                     const char *gpldata_path, const char *segobjex_path);
int region_view_init_shared(dsun_region_view *v, engine_arena *arena,
                            const char *region_path, gff_file *res,
                            gff_file *gpl, gff_file *obj);

/* Render the 3 layers into an 8-bit paletted frame (fw x fh) with the
 * viewport origin at tile (vx, vy). Caller allocates frame. */
void region_view_render(const dsun_region_view *v, uint8_t *frame,
                        int fw, int fh, int vx, int vy);

/* An object sprite resolved from SEGOBJEX: the decoded frame plus the hotspot
 * offsets the OJFF record anchors it with. */
typedef struct dsun_sprite {
    res_bitmap bm;
    int xoff, yoff;
} dsun_sprite;

/* Resolve an object's sprite. `oid` is an OJFF id: region entities pass their
 * ETAB handle (the sign is dropped) and party members their combat-record
 * icon. Returns 0 on success, -1 when the object or its bitmap is missing. */
int region_view_sprite(const dsun_region_view *v, int32_t oid, dsun_sprite *out);

/* The region's palette: the region's own PAL block when present (DS2/WoTR),
 * otherwise GPLDATA's per-region PAL/<region number>, otherwise the shared
 * CPAL table (`cp_id`, e.g. 200/300), otherwise whatever palette loader
 * applies. Returns 0 on success. */
int region_view_palette(const dsun_region_view *v, int cp_id,
                        engine_palette *out);

/* Find a walkable tile with map geometry near the centre of the map, for
 * placing the party when its saved position is unknown. Returns 1 and fills
 * (x, y), or 0 when no such tile exists. */
int region_view_find_spawn(const dsun_region_view *v, const gpl_world *w,
                           int *x, int *y);

/* Register the region's MAS master script triggers on `vm` (the trigger
 * table lives in GPLDATA as MAS/<region number>). Returns the number of
 * triggers, 0 when the region has no MAS block, -1 on bad arguments. */
int region_view_triggers(const dsun_region_view *v, gpl_vm *vm);

/* Scene layers for region_view_render_layers. */
enum {
    REGION_RENDER_FLOORS = 1,
    REGION_RENDER_WALLS = 2,
    REGION_RENDER_ALL = REGION_RENDER_FLOORS | REGION_RENDER_WALLS
};

/* Render the selected scene layers into an fw x fh frame with the viewport
 * origin at tile (vx, vy). No objects, no party, no camera logic: this is the
 * static scene, for validating tile and wall placement. */
void region_view_render_layers(const dsun_region_view *v, uint8_t *frame,
                               int fw, int fh, int vx, int vy, int layers);

/* Draw the world's objects (actors, NPCs) over the region frame, with the
 * viewport origin at tile (vx, vy). Objects are drawn by their sprite id in
 * painter's order; sprite-less and off-screen objects are skipped. */
void region_view_render_objects(const dsun_region_view *v, const gpl_world *w,
                                uint8_t *frame, int fw, int fh, int vx,
                                int vy);

/* Populate a gpl_world from the loaded region: the GMAP grid becomes the
 * world obstacle map (blocked bit 0x40 where the tile carries a wall, 0x80
 * forwarded) and every ETAB entity becomes an object at its tile. The active
 * party is not seeded from here; load it from the save (engine/save.h,
 * ds1_party_load). Returns the number of objects added, -1 on bad input. */
int region_view_world_fill(const dsun_region_view *v, gpl_world *w);

#endif
