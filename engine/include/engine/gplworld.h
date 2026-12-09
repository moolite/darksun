/* engine/gplworld.h — minimal world state for the GPL host operations.
 *
 * This is the first concrete implementation of the typed arms: a map-flag
 * grid, an object table, party members, inventory slots and a few mode/global
 * cells. It is intentionally small and deterministic so the request arms can
 * be tested end-to-end; richer game state can replace it behind the same
 * gpl_host interface.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_GPLWORLD_H
#define ENGINE_GPLWORLD_H

#include "engine/arena.h"
#include "engine/gplhost.h"
#include "engine/items.h"
#include "engine/shop.h"

#define GPL_WORLD_MAX_OBJECTS 1024
#define GPL_WORLD_MAX_PARTY 16
#define GPL_WORLD_TRAIL_MAX 32
#define GPL_SPELL_SLOTS 138 /* SPST: one byte per spell id 1..138 */
#define GPL_PSI_SLOTS 34     /* PSST: one byte per power id 139..172 */
#define GPL_COMBAT_SPELLS 16 /* castable ids kept on a combatant */
#define GPL_PSI_SPHERES 7    /* PSIN: discipline selection bytes */
#define GPL_WORLD_MAX_INV 128
#define GPL_WORLD_MAX_CHUNK_FLAGS 256

/* SCMD facing/action codes (see engine/map.h's dsun_scmd). */
enum {
    GPL_FACING_N = 0,
    GPL_FACING_NE,
    GPL_FACING_E,
    GPL_FACING_SE,
    GPL_FACING_S,
    GPL_FACING_SW,
    GPL_FACING_W,
    GPL_FACING_NW
};
enum {
    GPL_ACTION_STAND = 0,
    GPL_ACTION_WALK = 1,
    GPL_ACTION_ATTACK = 4,
    GPL_ACTION_MISSILE = 5
};

typedef struct gpl_object {
    int32_t id;  /* object handle as passed by GPL (often negative) */
    int32_t x, y;
    int32_t dest_x, dest_y; /* go/goxy destination */
    int32_t target; /* movement-order target */
    int16_t zpos;   /* vertical nudge from the ETAB placement */
    /* Anchor pixel inside the object's tile: ETAB records place at arbitrary
     * pixel x/y, so the sub-tile remainder (x%16, y%16) is kept; dynamic
     * objects use the tile centre/bottom (TILE/2, TILE). */
    int16_t x_off, y_off;
    uint8_t type;
    uint8_t flags;
    uint8_t state;
    uint8_t byte;
    uint8_t order;
    int32_t sprite; /* OJFF id for rendering (abs(handle) by default) */
    /* SCMD animation state (region_view_animate owns these) */
    uint8_t facing;        /* GPL_FACING_* */
    uint8_t action;        /* GPL_ACTION_* */
    uint8_t frame;         /* current BMP frame */
    uint8_t mirrored;      /* draw the frame mirrored (west) */
    int anim_index;        /* current SCMD record, -1 = no walk script */
    int anim_facing;       /* facing the current stand frame was chosen for */
    /* Timing in the oracle's frame units (fn_20290: stamp rec+0x1c vs the
     * per-frame counter [0x11d6]), not milliseconds. anim_stamp is the frame
     * the current record was shown on (rec+0x1c). */
    uint32_t anim_stamp;
    /* rec+0x14, the record's own step in force (fn_20290 fn1 0x202bc: the
     * start record's +1; fn_1f8c9 fn C 0x1fde8: the record's +1 when it
     * changed the framing, else 0). The oracle's DUE test still uses the
     * record's +1 (0x20323), so this is the model's record of the state. */
    uint8_t anim_step;
    /* rec+7/+8 before the first record: the OJFF anchor (bottom centre for a
     * walkable creature), restored by every stand/sequence start so a
     * record chain cannot leave the framing on a stale hot point. */
    int16_t base_hot[2];
    int prev_x, prev_y; /* tile before the last move (walks are one step) */
    int16_t anim_x, anim_y; /* record screen nudge rec+9/+0xb: dx/dy added
                             * every frame it shows, reset by a record with a nudge */
    int32_t anim_last_x, anim_last_y; /* tile at the last animation tick */
    /* per-record framing from the current SCMD record */
    int16_t anim_dx, anim_dy; /* record +3/+4: signed pixel nudge */
    uint8_t anim_hot_override; /* record +2 & 0x40: hot spot from +5/+6 */
    int16_t anim_hotx, anim_hoty; /* record +5/+6: hot-spot override */
    /* rec+7/+8, the hot point actually used: fn_20290 fn1 0x204c0 keeps it
     * across a sequence (0x1fc8e/0x1fc92 compare a record's +5/+6 with it
     * before deciding the framing changed) and struct 20+0x12/0x13 (the
     * sprite rectangle size) is only recomputed when it differs, so the
     * per-record bytes ARE the framing and a creature without a hot-spot
     * list keeps its OJFF anchor here. */
    int16_t anim_hot[2];
} gpl_object;

/* Movement orders (GPL hunt/fetch/follow/go/goxy/flee). */
enum {
    GPL_ORDER_NONE = 0,
    GPL_ORDER_HUNT,
    GPL_ORDER_FETCH,
    GPL_ORDER_FOLLOW,
    GPL_ORDER_GO,
    GPL_ORDER_GOXY,
    GPL_ORDER_FLEE
};

#define GPL_WORLD_NAME_LEN 18

/* The party's 58-byte combat record (the engine's field type 2; the same
 * bytes as SAVE/5, wiki/formats/saves.md). Complex operands read party
 * fields through this record via the decoded field tables
 * (wiki/exe/gpl-field-resolver.md). */
#define GPL_COMBAT_RECORD_LEN 58

typedef struct gpl_party_member {
    int32_t object;
    uint8_t type;
    uint8_t flags;
    int hp;
    int max_hp;     /* base HP; 0 = unknown (fall back to hp) */
    int ac;
    uint8_t stats[6]; /* str, dex, con, int, wis, cha */
    uint8_t main;     /* the character shown and driven outside combat */
    int figure;       /* base-figure index 0..13 (RESOURCE BMP 20000+figure) */
    char name[GPL_WORLD_NAME_LEN];
    /* known powers from CHARSAVE: SPST/PSST are arrays of per-power bytes
     * (0x08 = known; the byte index is the power id offset), PSIN selects
     * the psionic disciplines. See docs/spell-catalogue for the id space. */
    uint8_t spell_known[GPL_SPELL_SLOTS];
    uint8_t psi_known[GPL_PSI_SLOTS];
    uint8_t psi_spheres[GPL_PSI_SPHERES];
    int level;      /* class level (combat casting; 1 when unset) */
    int psp;        /* current psionic strength points */
    int max_psp;    /* base PSP; 0 = unknown/scripted (no cost enforcement) */
    int spells[GPL_COMBAT_SPELLS]; /* combat spell ids the actor can cast */
    int nspells;
    uint8_t combat[GPL_COMBAT_RECORD_LEN]; /* type-2 record bytes */
    long xp;          /* accumulated experience (GPL award, chunk 74) */
    /* Character record (save/DS1_CHAR_RECORD_SIZE). XP is shared by every
     * class; classes[] are the game's class ids (0 = empty slot) and
     * levels[] the level reached in each. ds_rules_class_group maps an id to
     * a rules group and ds_rules_class_level derives the level from the XP. */
    uint32_t xp_high;
    uint8_t race;      /* 1 human, 2 dwarf, 3 elf, ... */
    uint8_t gender;    /* 1 male, 2 female */
    uint8_t alignment;
    uint8_t classes[3];
    uint8_t levels[3];
    uint8_t high_levels[3];
    uint8_t nclasses;
    /* Melee attacks per round as a fraction; 0/0 means "take it from the
     * rules" (ds_rules_attacks with group/level/specialized). */
    uint8_t attacks_num, attacks_den;
    uint8_t group;       /* ds_rules_group; 0 = warrior */
    uint8_t specialized; /* weapon specialization in the readied weapon */
    /* The creature record's follower counter (word at +0x10 in the
     * original's 0x3a-byte record). Request 3/18 read it back: the group
     * helper returns max(counter) + P2, and the scripts branch on that. */
    int follower_counter;
} gpl_party_member;

typedef struct gpl_inv_slot {
    int32_t object;
    int32_t item;
    long quantity;
} gpl_inv_slot;

typedef struct gpl_world {
    engine_arena *arena;
    gpl_host *host; /* set by gpl_world_host_init for the request entry */
    int width, height;
    uint8_t *gmap; /* width*height, bit 0x40 blocked, 0x80 special */
    uint32_t rng;
    int game; /* 1 = DS1, 2 = DS2 (selects the request dispatcher) */

    gpl_object objects[GPL_WORLD_MAX_OBJECTS];
    int nobjects;
    /* Actor frame tick (see gpl_world_tick_anim): the SCMD source the
     * objects' OJFF ids resolve in, whether GPL_DATA is loaded ([0x1f82])
     * and whether animation is enabled at all ([0x1f80], fn_1df32), plus
     * this world's own frame counter ([0x11d6]). */
    const struct dsun_region_view *anim_view;
    int anim_gpl_data;
    int anim_enabled;
    uint32_t anim_frame;
    int map_filled; /* region_view_world_fill already seeded this world */
    gpl_party_member party[GPL_WORLD_MAX_PARTY];
    int nparty;
    gpl_inv_slot inv[GPL_WORLD_MAX_INV];
    int ninv;

    uint8_t globals[64];
    uint32_t global_word;
    uint8_t state_flags[2];
    uint8_t chunk_flags[GPL_WORLD_MAX_CHUNK_FLAGS];
    int resting;
    int encounters;
    int in_combat;
    int interaction_mode; /* DGROUP 0x11b8 equivalent */
    long money;
    int32_t self; /* current object set by GPL setother (0x41) */

    /* Shop (GPL 0x24). The script names a shopkeeper OBJECT; 0x24 stores no
     * accumulator (file 0x5562), so this only records the keeper and opens
     * the engine model on it. Purchases show up through search (0x33), which
     * reports the keeper's stock count. */
    ds1_shop *shop;        /* the screen currently open on this world */
    int32_t last_shop;     /* the last 0x24 keeper operand */
    const ds1_items *items; /* item tables the shop decorates its lines with */
    long last_effect;
    long last_music_branch;
    long last_sound;
    long last_music;
    long last_picture;
    int picture_visible;
    int last_apply;

    /* Party following. The leader is whichever member carries the main
     * flag; the trail is the leader's recent path (index 0 = current tile)
     * and the follower list holds the living non-leaders ranked P1..P3.
     * Both are rebuilt when the main member changes, so the leader can be
     * switched at runtime. */
    int32_t follow_leader;
    int32_t trail_x[GPL_WORLD_TRAIL_MAX];
    int32_t trail_y[GPL_WORLD_TRAIL_MAX];
    int trail_head;
    int trail_n;
    int32_t followers[GPL_WORLD_MAX_PARTY];
    int nfollowers;
    int *follow_parent; /* width*height BFS scratch for wall-aware follow */
    int *follow_queue;
} gpl_world;

typedef struct gpl_campaign_state {
    gpl_party_member party[GPL_WORLD_MAX_PARTY];
    int nparty;
    gpl_inv_slot inv[GPL_WORLD_MAX_INV];
    int ninv;
    uint8_t globals[64];
    uint32_t global_word;
    uint8_t state_flags[2];
    uint8_t chunk_flags[GPL_WORLD_MAX_CHUNK_FLAGS];
    uint32_t rng;
    int resting;
    int encounters;
    int interaction_mode;
    long money;
} gpl_campaign_state;

gpl_world *gpl_world_create(engine_arena *arena, int width, int height);
void gpl_world_campaign_save(const gpl_world *w, gpl_campaign_state *out);
void gpl_world_campaign_restore(gpl_world *w, const gpl_campaign_state *state);
/* Fill `host` with the world operations; host->ud points at the world.
 * The request entry dispatches through gpl_request_ds1/ds2 by world->game. */
void gpl_world_host_init(gpl_host *host, gpl_world *world);

gpl_object *gpl_world_add_object(gpl_world *w, int32_t id, int x, int y,
                                 uint8_t type);
gpl_object *gpl_world_find_object(gpl_world *w, int32_t id);
gpl_party_member *gpl_world_add_party(gpl_world *w, int32_t object,
                                      uint8_t type, uint8_t flags, int hp);

/* The party's main character: the only member placed on the map outside
 * combat and the one that acts in exploration (the party-screen selection).
 * Returns NULL when unset. */
gpl_party_member *gpl_world_set_main(gpl_world *w, int32_t object);
gpl_party_member *gpl_world_main(gpl_world *w);

/* Resolve a GPL object operand to a party member. Two spellings reach the
 * same member: the arena combatant slots the intro scripts use
 * (0x8025 + i, RDFF templates 37 + i that the party binds to — verified
 * live) and the save-side handles -32000 - i (0x8300 + i as the scripts'
 * u16). Returns NULL for objects that are not party members. */
gpl_party_member *gpl_world_party_for_object(gpl_world *w, unsigned object);

/* Party placement: give every member a map object. The party walks the map
 * as separate icons (gpl_world_move_party trails them), so combat starts
 * from their real positions. Missing members are created on the leader's
 * tile. Returns the number of objects created, or -1 on bad arguments. */
int gpl_world_combat_place(gpl_world *w);

/* Gather the living members around the leader (region entry, after a
 * fight), restoring their icons; dead members stay hidden where they fell. */
void gpl_world_party_gather(gpl_world *w);

/* Move the leader one step and push the new tile onto the follow trail.
 * Followers do not move here: gpl_world_party_step drags them with inertia
 * on the world tick. Returns 1 when the leader moved. */
int gpl_world_move_party(gpl_world *w, int32_t leader, int dx, int dy);

/* Rebuild the follow state around the current main member: trail = its tile,
 * follower roles ranked by distance (P1 closest .. P3 farthest). Called by
 * gpl_world_party_gather and automatically when the main member changes. */
void gpl_world_party_trail_reset(gpl_world *w);

/* One follow tick: each living follower (P1..P3) may advance one tile
 * toward its distance band, path-following the leader's trail and never
 * sharing a tile with the leader or another living member. Returns the
 * number of followers that moved. */
int gpl_world_party_step(gpl_world *w);

/* Shortest walkable 4-directional path from (sx,sy) to (tx,ty): on success
 * stores the first step and the path length in tiles. Walls and the map
 * border only; callers enforce occupancy. Shared by party following and the
 * combat AI so neither grinds into a wall. */
int gpl_world_path_step(gpl_world *w, int sx, int sy, int tx, int ty,
                        int *nx, int *ny, int *dist);
long gpl_world_quantity(gpl_world *w, int32_t object, int32_t item);
/* Set (or, with count == 0 and no slot yet, create) a world inventory slot;
 * appends a slot when there is table room. The engine entry the GPL
 * give/take/drop opcodes use (w_set_quantity is the host wrapper).
 * Returns 1 on success, 0 when the table is full. */
long gpl_world_set_quantity(gpl_world *w, int32_t object, long item,
                            long count);
/* Shop (0x24). gpl_world_shop_open opens the world's shop on a keeper
 * object (engine/shop.h) and binds it as the world's open screen; the 0x24
 * service calls it with the world's item tables. A UI closes the screen with
 * gpl_world_shop_close (nonzero = the player bought or sold something, for
 * the app's own dialogue; the GPL script does not read it -- it compares
 * search results). gpl_world_shop_stock is the keeper's remaining stock, the
 * count search (0x33) reports for a shopkeeper object. */
int gpl_world_shop_open(gpl_world *w, const ds1_items *items,
                        int32_t keeper_object);
int gpl_world_shop_close(gpl_world *w);
long gpl_world_shop_stock(const gpl_world *w, int32_t keeper);
uint8_t gpl_world_gmap(const gpl_world *w, int x, int y);
/* Advance movement orders by one tile; returns the number of objects that
 * moved. Orders clear when the destination/target is reached. */
int gpl_world_tick(gpl_world *w);

/* The actor frame tick, the GPL side of fn_20290: with `view` set, every
 * object with a walkable SCMD script advances one call of the oracle's
 * per-object animator (fn2 @0x202d9) on the frame this world has reached --
 * the world counts frame ticks itself (gpl_world_frame_advance) the way
 * fn_20752 fn B bumps [0x11d6] once per rendered frame, at 60 Hz from
 * now_ms when it is the clock. Returns the objects that were ticked.
 * A world without a view, GPL_DATA or [0x1f82] (the animation-enabled flag
 * fn_1df32 sets) ticks nothing, exactly like fn_20290's first two tests. */
int gpl_world_tick_anim(gpl_world *w, const struct dsun_region_view *view,
                        uint32_t now_ms);
uint32_t region_view_anim_clock(uint32_t now_ms);
uint32_t gpl_world_frame(const gpl_world *w);
int gpl_world_anim_ready(const gpl_world *w);
uint32_t gpl_world_frame_advance(gpl_world *w);
void gpl_world_attach_anim(gpl_world *w, const struct dsun_region_view *view,
                           int gpl_data, int enabled);

/* Can an object stand on tile (x, y)? GMAP bit 0x40 means blocked. */
int gpl_world_walkable(const gpl_world *w, int x, int y);

/* One 8-way step for the player-controlled object: dx/dy are clamped to
 * -1..0..1, the destination must be walkable, and a diagonal step must not
 * cut a wall corner. Clears the object's order (input overrides orders).
 * Returns 1 when the object moved. */
int gpl_world_move_step(gpl_world *w, int32_t object, int dx, int dy);

/* Order an object to walk to tile (x, y); gpl_world_tick advances it one
 * step at a time. Returns 1 when the order was accepted. */
int gpl_world_order_go(gpl_world *w, int32_t object, int x, int y);

/* Order an object to hunt a target (the GPL hunt statement). */
int gpl_world_order_hunt(gpl_world *w, int32_t object, int32_t target);

/* Find a walkable, unoccupied tile near (cx, cy) — expanding square rings,
 * (0,0) when nothing is open. Scripts stage fighters this way (the arena's
 * beasts enter from off-grid staging through their tport/hunt orders). */
int gpl_world_find_open(const gpl_world *w, int cx, int cy, int *x, int *y);

/* Award experience: `object` 32766 (0x7FFE) = the full amount to EACH
 * member (returns the total awarded), anything else resolves through
 * gpl_world_party_for_object and receives its own share (returns the share).
 * The 0x7FFF no-op sentinel is handled by the service, not here. */
long gpl_world_party_award(gpl_world *w, int32_t object, long experience);

/* Recompute a member's class levels after an award (shared by the award
 * paths so a named single-member award levels too). */
void gpl_world_member_update_levels(gpl_party_member *m);

/* Handle of the first object on tile (x, y) other than `exclude`, or 0. */
int32_t gpl_world_object_at(const gpl_world *w, int x, int y, int32_t exclude);

#endif
