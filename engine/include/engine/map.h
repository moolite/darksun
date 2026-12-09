/* engine/map.h — region viewport renderer (floors, walls, entities). */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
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
    res_bitmap bm;       /* frame 0 (kept for existing callers) */
    res_bitmap *frames;  /* every frame, decoded once at load */
    int nframes;
    int ok;
} dsun_bmp_asset;

typedef struct dsun_sprite_asset {
    int32_t bmp; /* index into the BMP asset table */
    int xoff, yoff;
    int script;   /* OJFF +0x0E: SCMD animation id (0 = none) */
    int walkable; /* script has a moving walk in every facing */
    int ok;
} dsun_sprite_asset;

/* One SCMD animation script: a 0x48-byte header of 32 u16 slot offsets
 * (facing*8 + action) and 8-byte records {frame, delay, flags, dx, dy,
 * hotx, hoty, sound}. Directions: 0 N .. 7 NW; actions 0 stand, 1 walk,
 * 4 attack, 5 missile. */
typedef struct dsun_scmd {
    uint16_t slots[32];
    const uint8_t *records;
    int nrecords;
    int ok;
} dsun_scmd;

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
    int32_t max_bmp;
    dsun_sprite_asset *sprites; /* [highest OJFF id + 1] */
    int32_t max_sprite;
    int nsprites;
    dsun_scmd *scmds; /* [highest SCMD id + 1] */
    int nscmd;
    /* SCMD frame tick: one unit per region_view_animate call, the fn_20752
     * fn B ([0x11d6]) counter the oracle's animator compares against. */
    uint32_t anim_frame;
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

/* The SCMD animation table of an object's sprite (the per-action slot
 * tables the action animator walks), or NULL when the sprite has none. */
const dsun_scmd *region_view_object_scmd(const dsun_region_view *v,
                                         int32_t oid);

/* The raw lookups behind region_view_object_scmd: an OJFF record by object id
 * (NULL when the id has no decoded sprite) and its SCMD script (NULL when
 * the sprite has none). Let a caller tick an object without resolving the
 * script twice per frame. */
const dsun_sprite_asset *region_view_sprite_asset(const dsun_region_view *v,
                                                  int32_t oid);
const dsun_scmd *region_view_asset_scmd(const dsun_region_view *v,
                                        const dsun_sprite_asset *a);

/* One decoded object-file BMP by id (item icons use OJFF.bmp_id). NULL when
 * the id is out of range or the chunk did not decode. */
const res_bitmap *region_view_bmp(const dsun_region_view *v, int id);

/* Resolve one animation frame of an object's sprite. Walking creatures anchor
 * at the frame's hot spot (bottom centre unless the animator sets one); other
 * objects keep the OJFF anchor and frame 0. */
int region_view_sprite_frame(const dsun_region_view *v, int32_t oid, int frame,
                             dsun_sprite *out);

/* Apply the animator's per-record hot-spot / dx,dy nudges to a sprite anchor
 * (what draw_object does), so hit-testing matches what is drawn. Call after
 * region_view_sprite_frame() with the same object. */
struct gpl_object;
void region_view_object_anchor(const struct gpl_object *o, dsun_sprite *sp);

/* SCMD-backed creature animation. region_view_animate runs on the oracle's
 * FRAME counter (one tick per call, like [0x11d6]): it starts a walk cycle
 * when an object changed tile, advances the stand/walk/attack/missile
 * sequence by each record's delay in frames (a record over 0x63 frames counts
 * x10), applies the record's mirror flag, dx/dy nudges and hot spot, and
 * returns to the stand frame when the sequence stops. region_view_play_action
 * starts an explicit attack/missile beat for an object (the actor faces
 * `facing`, 0 N .. 7 NW; -1 keeps it); call it inside the same view update so
 * the beat starts on the current frame tick. now_ms only seeds the first-sight
 * facing and is kept for callers.
 * region_view_scmd_speed(num, den) sets the user speed knob (default 2/1,
 * i.e. the doubled look the oracle's raw frames lack; 1/1 = oracle timing). */
void region_view_animate(dsun_region_view *v, gpl_world *w, uint32_t now_ms);
/* The same tick for ONE object on the oracle's frame counter ([0x11d6]):
 * notice its tile step (start/turn the walk) and run fn_20290 fn2 once. The
 * region view owns the tick; gpl_world_tick_anim drives it from the world so
 * a caller without a view (or the GPL tick, in the original) advances the
 * same way. Calling both for one object in one frame is harmless: the frame
 * counter gates the region path and the world path starts at the next tick.
 * object_set_base_anchor publishes the OJFF hot point draw_object falls back
 * on when no record has supplied one. */
void region_view_object_animate(const dsun_region_view *v, gpl_object *o,
                                uint32_t frame);
void object_set_base_anchor(gpl_object *o, int hotx, int hoty);
void region_view_play_action(dsun_region_view *v, gpl_world *w, int32_t object,
                             int action, int facing, uint32_t now_ms);
void region_view_scmd_speed(int num, int den);
/* GPL_FACING_* from one object's tile to another's (S when they coincide). */
int region_view_facing_to(const gpl_world *w, int32_t from, int32_t to);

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

/* Draw floors, walls and the world's objects in one painter's-order pass:
 * screen rows top to bottom, each row's walls then its entities, so a wall
 * covers the entities standing behind it (the original's draw order). */
void region_view_render_scene(const dsun_region_view *v, const gpl_world *w,
                              uint8_t *frame, int fw, int fh, int vx, int vy);

/* Populate a gpl_world from the loaded region: the GMAP grid becomes the
 * world obstacle map (0x40 blocked / 0x80 special bits copied verbatim, the
 * low five bits are a render-only wall index) and every ETAB entity becomes
 * an object at its exact pixel placement. The active party is not seeded from
 * here; load it from the save (engine/save.h, ds1_party_load). Returns the
 * number of objects added, -1 on bad input. */
int region_view_world_fill(const dsun_region_view *v, gpl_world *w);


/* One per-frame sprite draw record, as the oracle builds them.
 *
 * VERIFIED (file 0x26baa region, code.bin 0x2176c): the per-object draw step
 * writes 10-byte records in the DGROUP array at `ds:0x57d0`:
 *     [si+0] x   = object record ds:0x6694[idx*0x20] +3
 *     [si+2] y   = +5
 *     [si+4] w   = +0x12 (signed byte)
 *     [si+6] h   = +0x13 (signed byte)
 *     [si+8] zkey = the OBJECT INDEX (a back-reference for hit-testing, not a
 *                   depth value; the slot == the draw order the caller picked)
 * The record array is what the blitter consumes, after a rectangle reject
 * against the camera rect (code.bin 0x2050d: hidden when
 * x > right || x+w < left || y > bottom || y+h < top).
 *
 * The engine keeps the same fields per drawn sprite so the model matches the
 * bytes; the sort into slots stays the painter's-order pass. `clip` rejects a
 * record that cannot touch the [left,top,right,bottom) rect (inclusive
 * bounds like the oracle). */
typedef struct sprite_draw_rec {
    int x, y;     /* top-left pixel, viewport relative */
    int w, h;     /* sprite extent */
    int32_t zkey; /* the object's index (back-reference) */
} sprite_draw_rec;

int sprite_draw_rec_clip(const sprite_draw_rec *r, int left, int top,
                         int right, int bottom);
#endif
