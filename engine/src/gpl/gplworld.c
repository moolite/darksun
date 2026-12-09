/* gplworld.c — concrete world-side implementations of the typed GPL arms. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/gplworld.h"

#include "engine/map.h"
#include "engine/rules.h"
#include "engine/fieldmap.h"

#include <string.h>

static gpl_world *world_of(void *ud)
{
    return (gpl_world *)ud;
}

static gpl_object *find_obj(gpl_world *w, int32_t id)
{
    int i;
    for (i = 0; i < w->nobjects; i++)
        if (w->objects[i].id == id)
            return &w->objects[i];
    return NULL;
}

gpl_object *gpl_world_find_object(gpl_world *w, int32_t id)
{
    return find_obj(w, id);
}

gpl_object *gpl_world_add_object(gpl_world *w, int32_t id, int x, int y,
                                 uint8_t type)
{
    gpl_object *o;
    if (w->nobjects >= GPL_WORLD_MAX_OBJECTS)
        return NULL;
    o = &w->objects[w->nobjects++];
    memset(o, 0, sizeof(*o));
    o->id = id;
    o->x = x;
    o->y = y;
    o->type = type;
    /* tile anchor: centre in x, bottom of the tile in y. ETAB placements
     * overwrite these with their exact sub-tile pixel remainder. */
    o->x_off = 8;
    o->y_off = 16;
    /* region entities and party members both resolve as OJFF[abs(handle)] */
    o->sprite = id < 0 ? -id : id;
    o->facing = GPL_FACING_S;
    o->anim_last_x = -1;
    o->anim_last_y = -1;
    return o;
}

gpl_party_member *gpl_world_add_party(gpl_world *w, int32_t object,
                                      uint8_t type, uint8_t flags, int hp)
{
    gpl_party_member *m;
    if (w->nparty >= GPL_WORLD_MAX_PARTY)
        return NULL;
    m = &w->party[w->nparty++];
    memset(m, 0, sizeof(*m));
    m->object = object;
    m->type = type;
    m->flags = flags;
    m->hp = hp;
    return m;
}

int gpl_world_move_step(gpl_world *w, int32_t object, int dx, int dy)
{
    gpl_object *o;
    int nx, ny;

    if (!w)
        return 0;
    o = find_obj(w, object);
    if (!o)
        return 0;
    if (dx < -1)
        dx = -1;
    if (dx > 1)
        dx = 1;
    if (dy < -1)
        dy = -1;
    if (dy > 1)
        dy = 1;
    if (!dx && !dy)
        return 0;
    nx = o->x + dx;
    ny = o->y + dy;
    if (!gpl_world_walkable(w, nx, ny))
        return 0;
    /* no corner cutting: a diagonal needs both orthogonal neighbours open */
    if (dx && dy && (!gpl_world_walkable(w, o->x + dx, o->y) ||
                     !gpl_world_walkable(w, o->x, o->y + dy)))
        return 0;
    o->x = nx;
    o->y = ny;
    o->order = GPL_ORDER_NONE; /* player input overrides orders */
    return 1;
}

int32_t gpl_world_object_at(const gpl_world *w, int x, int y, int32_t exclude)
{
    int i;
    if (!w)
        return 0;
    for (i = 0; i < w->nobjects; i++)
        if (w->objects[i].x == x && w->objects[i].y == y &&
            w->objects[i].id != exclude)
            return w->objects[i].id;
    return 0;
}

int gpl_world_order_go(gpl_world *w, int32_t object, int x, int y)
{
    gpl_object *o;

    if (!w || x < 0 || y < 0 || x >= w->width || y >= w->height)
        return 0;
    o = find_obj(w, object);
    if (!o)
        return 0;
    o->order = GPL_ORDER_GO;
    o->dest_x = x;
    o->dest_y = y;
    return 1;
}

uint8_t gpl_world_gmap(const gpl_world *w, int x, int y)
{
    if (x < 0 || y < 0 || x >= w->width || y >= w->height)
        return 0;
    return w->gmap[y * w->width + x];
}

gpl_party_member *gpl_world_set_main(gpl_world *w, int32_t object)
{
    gpl_party_member *found = NULL;
    int i;
    if (!w)
        return NULL;
    for (i = 0; i < w->nparty; i++) {
        if (w->party[i].object == object) {
            found = &w->party[i];
            break;
        }
    }
    if (!found)
        return NULL;
    for (i = 0; i < w->nparty; i++)
        w->party[i].main = 0;
    found->main = 1;
    return found;
}

gpl_party_member *gpl_world_main(gpl_world *w)
{
    int i;
    if (!w)
        return NULL;
    for (i = 0; i < w->nparty; i++)
        if (w->party[i].main)
            return &w->party[i];
    return NULL;
}

gpl_party_member *gpl_world_party_for_object(gpl_world *w, unsigned object)
{
    unsigned slot = object & 0x7fffu;
    int i;
    if (!w)
        return NULL;
    for (i = 0; i < w->nparty; i++) {
        if (slot == 37u + (unsigned)i)
            return &w->party[i];
        if ((int16_t)object == -32000 - i)
            return &w->party[i];
    }
    return NULL;
}

/* Recompute a member's class levels after an award. The row comes from
 * ds_rules_class_level, which follows the chosen base class: Air/Earth/
 * Fire/Water rangers (ids 13-16) all level on the ranger row (4th at 9000,
 * 5th at 18000, 6th at 36000), matching the original's live behaviour.
 * `level` is the best class level, which the combat model uses for casting. */
void gpl_world_member_update_levels(gpl_party_member *m)
{
    int i, best = 0;
    for (i = 0; i < 3; i++) {
        if (m->classes[i] == 0) {
            m->levels[i] = 0;
            continue;
        }
        m->levels[i] = (uint8_t)ds_rules_class_level(m->classes[i],
                                                     (long)m->xp);
        if (m->levels[i] > best)
            best = m->levels[i];
    }
    if (best > 0)
        m->level = best;
}

/* Award experience: `object` 32766 (0x7FFE) means every member, anything
 * else resolves through gpl_world_party_for_object. Returns the total
 * awarded (0 for no member). The amount is a script argument (GNUM[16] as
 * loaded by the calling chunk); the shared entry in chunk 74 awards and
 * then clears the slot. Awarding XP also advances the class levels. */
long gpl_world_party_award(gpl_world *w, int32_t object, long experience)
{
    int i, awarded = 0;
    long each;
    if (!w || experience <= 0)
        return 0;
    if (object == 32766) {
        /* the party's share: the FULL amount to EACH member (DSUN.EXE 0x21
         * @file 0xa8bc: the 0x7FFE path awards every member, not a split) */
        for (i = 0; i < w->nparty; i++) {
            w->party[i].xp += experience;
            gpl_world_member_update_levels(&w->party[i]);
            awarded += (int)experience;
        }
        return awarded;
    }
    {
        gpl_party_member *m = gpl_world_party_for_object(w, (unsigned)object);
        if (!m)
            return 0;
        /* The named member is credited the amount it is passed (the 0x21
         * service passes the loser's share); the world entry itself awards
         * the full amount. */
        each = experience;
        m->xp += each;
        gpl_world_member_update_levels(m);
        return each;
    }
}

/* Order an object to hunt a target (the GPL hunt statement's world side;
 * gpl_world_tick advances it like the other movement orders). */
int gpl_world_order_hunt(gpl_world *w, int32_t object, int32_t target)
{
    gpl_object *o = gpl_world_find_object(w, object);
    if (!o)
        return 0;
    o->order = GPL_ORDER_HUNT;
    o->target = target;
    return 1;
}

int gpl_world_find_open(const gpl_world *w, int cx, int cy, int *x, int *y)
{
    int r, dx, dy;
    if (!w)
        return 0;
    for (r = 0; r < 16; r++) {
        for (dy = -r; dy <= r; dy++) {
            for (dx = -r; dx <= r; dx++) {
                int tx = cx + dx, ty = cy + dy;
                if (dx * dx + dy * dy > r * r + r)
                    continue;
                if (tx < 0 || ty < 0 || tx >= w->width || ty >= w->height)
                    continue;
                if (gpl_world_walkable(w, tx, ty) &&
                    gpl_world_object_at(w, tx, ty, 0) == 0) {
                    *x = tx;
                    *y = ty;
                    return 1;
                }
            }
        }
    }
    *x = 0;
    *y = 0;
    return 0;
}

/* The icon id of a party member: the save-side handle is negative
 * (-32000 - slot) and the region OJFF table carries the same positive id. */
static int32_t party_sprite(const gpl_party_member *m)
{
    return m->object < 0 ? -m->object : m->object;
}

/* --- party following --------------------------------------------------- */

/* Path-distance bands for the ranked followers (P1 closest, then P2, P3):
 * the follower may sit between min and max leader steps behind and drifts
 * toward the resting distance. The roles are assigned from the current main
 * member, never from a fixed handle/slot. */
static const int FOLLOW_MIN[3] = {1, 2, 3};
static const int FOLLOW_REST[3] = {2, 3, 4};
static const int FOLLOW_MAX[3] = {3, 4, 5};

static void trail_push(gpl_world *w, int x, int y)
{
    int head;
    if (!w)
        return;
    if (w->trail_n == 0) {
        w->trail_head = 0;
        w->trail_x[0] = x;
        w->trail_y[0] = y;
        w->trail_n = 1;
        return;
    }
    if (w->trail_x[w->trail_head] == x && w->trail_y[w->trail_head] == y)
        return;
    head = (w->trail_head + 1) % GPL_WORLD_TRAIL_MAX;
    w->trail_head = head;
    w->trail_x[head] = x;
    w->trail_y[head] = y;
    if (w->trail_n < GPL_WORLD_TRAIL_MAX)
        w->trail_n++;
}

static int trail_get(const gpl_world *w, int k, int *x, int *y)
{
    int idx;
    if (!w || k < 0 || k >= w->trail_n)
        return 0;
    idx = (w->trail_head - k + GPL_WORLD_TRAIL_MAX * 2) % GPL_WORLD_TRAIL_MAX;
    *x = w->trail_x[idx];
    *y = w->trail_y[idx];
    return 1;
}

static int trail_index_of(const gpl_world *w, int x, int y)
{
    int k, tx, ty;
    for (k = 0; k < w->trail_n; k++)
        if (trail_get(w, k, &tx, &ty) && tx == x && ty == y)
            return k;
    return -1;
}

static int tile_distance(int x0, int y0, int x1, int y1)
{
    int dx = x0 - x1, dy = y0 - y1;
    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    return dx + dy;
}

/* Rank the living non-leaders relative to the current main member. On the
 * trail, the path index is the key, so P1 is the closest to the leader and
 * P3 the farthest and the chain order always matches the labels; off-trail
 * members rank by their tile distance (deterministic tie-break by handle).
 * Re-ranked every follow tick so the labels cannot invert after a blocked
 * step or a loop. */
static void rank_followers(gpl_world *w)
{
    gpl_party_member *mainm = gpl_world_main(w);
    gpl_object *maino;
    int32_t order[GPL_WORLD_MAX_PARTY];
    int dist[GPL_WORLD_MAX_PARTY];
    int n = 0, i, j;
    w->nfollowers = 0;
    if (!mainm)
        return;
    maino = gpl_world_find_object(w, mainm->object);
    if (!maino)
        return;
    for (i = 0; i < w->nparty; i++) {
        gpl_party_member *m = &w->party[i];
        gpl_object *o;
        int k;
        if (m == mainm || m->hp <= 0)
            continue;
        o = gpl_world_find_object(w, m->object);
        if (!o)
            continue;
        k = trail_index_of(w, o->x, o->y);
        order[n] = m->object;
        dist[n] = k >= 0 ? k
                         : 100 + tile_distance(o->x, o->y, maino->x,
                                               maino->y);
        n++;
    }
    for (i = 1; i < n; i++) {
        int32_t key = order[i];
        int kd = dist[i];
        j = i - 1;
        while (j >= 0 && (dist[j] > kd ||
                          (dist[j] == kd && order[j] > key))) {
            order[j + 1] = order[j];
            dist[j + 1] = dist[j];
            j--;
        }
        order[j + 1] = key;
        dist[j + 1] = kd;
    }
    if (n > 3)
        n = 3;
    for (i = 0; i < n; i++)
        w->followers[i] = order[i];
    w->nfollowers = n;
}

void gpl_world_party_trail_reset(gpl_world *w)
{
    gpl_party_member *mainm;
    gpl_object *maino;
    if (!w)
        return;
    mainm = gpl_world_main(w);
    w->trail_n = 0;
    w->nfollowers = 0;
    w->follow_leader = mainm ? mainm->object : 0;
    if (!mainm)
        return;
    maino = gpl_world_find_object(w, mainm->object);
    if (!maino)
        return;
    trail_push(w, maino->x, maino->y);
    rank_followers(w);
}

/* Detect a leader switch or a leader moved outside move_party (a script
 * order, a teleport): start a fresh trail at its tile and re-rank. */
static gpl_party_member *ensure_follow_state(gpl_world *w)
{
    gpl_party_member *mainm;
    gpl_object *maino;
    if (!w)
        return NULL;
    mainm = gpl_world_main(w);
    if (!mainm)
        return NULL;
    maino = gpl_world_find_object(w, mainm->object);
    if (!maino)
        return mainm;
    if (w->follow_leader != mainm->object || w->trail_n <= 0 ||
        w->trail_x[w->trail_head] != maino->x ||
        w->trail_y[w->trail_head] != maino->y)
        gpl_world_party_trail_reset(w);
    return mainm;
}

/* Gather the living party around the leader: one member per free walkable
 * tile on rings 1..4, restoring each icon. Called at region entry and after
 * a fight; the follow trail is restarted from the leader's tile. Dead
 * members stay where they are, hidden. Deterministic. */
void gpl_world_party_gather(gpl_world *w)
{
    gpl_party_member *mainm;
    gpl_object *maino;
    int i, r, dx, dy;
    if (!w)
        return;
    mainm = gpl_world_main(w);
    maino = mainm ? gpl_world_find_object(w, mainm->object) : NULL;
    if (!maino)
        return;
    if (mainm->hp > 0)
        maino->sprite = party_sprite(mainm);
    for (i = 0; i < w->nparty; i++) {
        gpl_party_member *m = &w->party[i];
        gpl_object *o;
        int done = 0;
        if (m == mainm)
            continue;
        o = gpl_world_find_object(w, m->object);
        if (!o) {
            o = gpl_world_add_object(w, m->object, maino->x, maino->y,
                                     m->type);
            if (!o)
                continue;
        }
        if (m->hp <= 0) {
            o->sprite = 0; /* the fallen stay where they fell */
            continue;
        }
        o->sprite = party_sprite(m);
        for (r = 1; r <= 4 && !done; r++) {
            for (dy = -r; dy <= r && !done; dy++) {
                for (dx = -r; dx <= r && !done; dx++) {
                    int x, y;
                    if (dx > -r && dx < r && dy > -r && dy < r)
                        continue; /* ring only */
                    x = maino->x + dx;
                    y = maino->y + dy;
                    if (!gpl_world_walkable(w, x, y))
                        continue;
                    if (gpl_world_object_at(w, x, y, o->id) != 0)
                        continue;
                    o->x = x;
                    o->y = y;
                    done = 1;
                }
            }
        }
    }
    gpl_world_party_trail_reset(w);
}

/* Combat placement: give every party member a map object. Positions are not
 * changed — the party already walks the map as separate icons (the manual's
 * "all character icons shown") — so combat starts from the actors' real
 * tiles. Missing members are created on the leader's tile; a following
 * gather spreads them. Returns the number of objects created. */
int gpl_world_combat_place(gpl_world *w)
{
    int i, placed = 0;
    gpl_party_member *mainm;
    gpl_object *maino;
    int mx = 0, my = 0;
    if (!w)
        return -1;
    mainm = gpl_world_main(w);
    maino = mainm ? gpl_world_find_object(w, mainm->object) : NULL;
    if (maino) {
        mx = maino->x;
        my = maino->y;
    }
    for (i = 0; i < w->nparty; i++) {
        gpl_party_member *m = &w->party[i];
        if (gpl_world_find_object(w, m->object))
            continue;
        if (!gpl_world_add_object(w, m->object, mx, my, m->type))
            return placed;
        placed++;
    }
    return placed;
}

static int party_tile_taken(gpl_world *w, int x, int y, int32_t except)
{
    int i;
    for (i = 0; i < w->nparty; i++) {
        gpl_party_member *m = &w->party[i];
        gpl_object *o;
        if (m->object == except || m->hp <= 0)
            continue;
        o = gpl_world_find_object(w, m->object);
        if (o && o->x == x && o->y == y)
            return 1;
    }
    return 0;
}

static int follower_try_move(gpl_world *w, gpl_object *o, int x, int y)
{
    if (!o || !gpl_world_walkable(w, x, y))
        return 0;
    if (party_tile_taken(w, x, y, o->id))
        return 0;
    o->x = x;
    o->y = y;
    o->order = GPL_ORDER_NONE;
    return 1;
}

/* Shortest walkable path from (sx,sy) to (tx,ty), 4-directional. Party
 * members are ignored for the search (the mover's own step still checks
 * occupancy); walls and the map border are respected. On success returns the
 * first step and the path length. This is what lets a follower in the pen
 * route through the door instead of grinding against the wall. */
int gpl_world_path_step(gpl_world *w, int sx, int sy, int tx, int ty,
                        int *nx, int *ny, int *dist)
{
    int *parent, *queue, n, head = 0, tail = 0, target, start, i;
    static const int dx[4] = {0, 0, -1, 1};
    static const int dy[4] = {-1, 1, 0, 0};
    if (!w || !w->follow_parent || !w->follow_queue)
        return 0;
    if (sx < 0 || sy < 0 || sx >= w->width || sy >= w->height)
        return 0;
    if (tx < 0 || ty < 0 || tx >= w->width || ty >= w->height)
        return 0;
    if (!gpl_world_walkable(w, tx, ty))
        return 0;
    if (sx == tx && sy == ty) {
        *nx = sx;
        *ny = sy;
        if (dist)
            *dist = 0;
        return 1;
    }
    parent = w->follow_parent;
    queue = w->follow_queue;
    n = w->width * w->height;
    for (i = 0; i < n; i++)
        parent[i] = -2;
    start = sy * w->width + sx;
    target = ty * w->width + tx;
    parent[start] = -1;
    queue[tail++] = start;
    while (head < tail) {
        int cur = queue[head++];
        int cx = cur % w->width, cy = cur / w->width;
        if (cur == target)
            break;
        for (i = 0; i < 4; i++) {
            int ax = cx + dx[i], ay = cy + dy[i], idx;
            if (ax < 0 || ay < 0 || ax >= w->width || ay >= w->height)
                continue;
            if (!gpl_world_walkable(w, ax, ay))
                continue;
            idx = ay * w->width + ax;
            if (parent[idx] != -2)
                continue;
            parent[idx] = cur;
            queue[tail++] = idx;
        }
    }
    if (parent[target] == -2)
        return 0; /* no path */
    {
        int cur = target, first = target, steps = 0;
        while (cur != start) {
            first = cur;
            cur = parent[cur];
            steps++;
        }
        *nx = first % w->width;
        *ny = first / w->width;
        if (dist)
            *dist = steps;
    }
    return 1;
}

static gpl_party_member *party_by_object(gpl_world *w, int32_t object)
{
    int i;
    for (i = 0; i < w->nparty; i++)
        if (w->party[i].object == object)
            return &w->party[i];
    return NULL;
}

static int step_follower(gpl_world *w, int32_t handle, int rank)
{
    gpl_party_member *m = party_by_object(w, handle);
    gpl_party_member *mainm;
    gpl_object *o, *maino;
    int k, tx, ty, mn, rest, mx;

    if (!m || m->hp <= 0 || rank < 0 || rank > 2)
        return 0;
    o = gpl_world_find_object(w, handle);
    mainm = gpl_world_main(w);
    maino = mainm ? gpl_world_find_object(w, mainm->object) : NULL;
    if (!o || !maino)
        return 0;
    mn = FOLLOW_MIN[rank];
    rest = FOLLOW_REST[rank];
    mx = FOLLOW_MAX[rank];
    k = trail_index_of(w, o->x, o->y);

    if (k < 0) {
        int nx, ny, path = 0, tx2, ty2;
        /* off the trail (gather, leader switch, a wall split the party).
         * Once the trail reaches this member's resting index, walk to that
         * trail tile so the chain lines up; the search is wall-aware, so a
         * follower behind a wall heads for the door instead of the wall. */
        if (rest < w->trail_n && trail_get(w, rest, &tx2, &ty2) &&
            gpl_world_path_step(w, o->x, o->y, tx2, ty2, &nx, &ny, &path))
            return path > 0 && follower_try_move(w, o, nx, ny);
        /* the trail is still short: close in only when the walkable path to
         * the leader is longer than this member's band */
        if (!gpl_world_path_step(w, o->x, o->y, maino->x, maino->y, &nx,
                                 &ny, &path))
            return 0;
        if (path <= mx)
            return 0;
        return follower_try_move(w, o, nx, ny);
    }
    if (k < mn) {
        /* too close (includes a leader overrun, k=0): step back along the
         * trail, else to any free adjacent tile if we share the leader's */
        if (trail_get(w, k + 1, &tx, &ty) &&
            follower_try_move(w, o, tx, ty))
            return 1;
        if (k == 0) {
            static const int nx[8] = {0, 0, -1, 1, -1, 1, -1, 1};
            static const int ny[8] = {-1, 1, 0, 0, -1, -1, 1, 1};
            int i;
            for (i = 0; i < 8; i++)
                if (follower_try_move(w, o, o->x + nx[i], o->y + ny[i]))
                    return 1;
        }
        return 0;
    }
    if (k > mx) {
        /* too far behind: catch up one trail step */
        if (trail_get(w, k - 1, &tx, &ty) &&
            follower_try_move(w, o, tx, ty))
            return 1;
        return 0;
    }
    if (k == rest)
        return 0;
    if (k > rest) {
        /* drift toward the resting distance */
        if (trail_get(w, k - 1, &tx, &ty) &&
            follower_try_move(w, o, tx, ty))
            return 1;
        return 0;
    }
    /* k < rest: drift farther back along the path */
    if (trail_get(w, k + 1, &tx, &ty) &&
        follower_try_move(w, o, tx, ty))
        return 1;
    return 0;
}

int gpl_world_party_step(gpl_world *w)
{
    int i, moved = 0;
    if (!w || !ensure_follow_state(w))
        return 0;
    rank_followers(w);
    for (i = 0; i < w->nfollowers; i++)
        moved += step_follower(w, w->followers[i], i);
    return moved;
}

/* Exploration move for the leader: the step is immediate, the new tile is
 * pushed onto the trail, and the followers are dragged by
 * gpl_world_party_step on the world tick (inertia). A non-leader move (a
 * script order or a combat step) never touches the trail. */
int gpl_world_move_party(gpl_world *w, int32_t leader, int dx, int dy)
{
    gpl_party_member *mainm;
    gpl_object *o;
    if (!w)
        return 0;
    mainm = gpl_world_main(w);
    if (!mainm || mainm->object != leader)
        return gpl_world_move_step(w, leader, dx, dy);
    if (!ensure_follow_state(w))
        return 0;
    if (!gpl_world_move_step(w, leader, dx, dy))
        return 0;
    o = gpl_world_find_object(w, leader);
    if (o)
        trail_push(w, o->x, o->y);
    return 1;
}

long gpl_world_quantity(gpl_world *w, int32_t object, int32_t item)
{
    int i;
    for (i = 0; i < w->ninv; i++)
        if (w->inv[i].object == object && w->inv[i].item == item)
            return w->inv[i].quantity;
    return 0;
}

int gpl_world_walkable(const gpl_world *w, int x, int y)
{
    if (!w)
        return 0;
    return x >= 0 && y >= 0 && x < w->width && y < w->height &&
           !(w->gmap[y * w->width + x] & 0x40);
}

/* One step toward (tx,ty), 4-directional. Returns 1 if the object moved.
 * Prefer the BFS path: a greedy step can oscillate against a wall (at a
 * corner it steps toward the target in y and back again) and cannot route
 * around dividers or closed rooms. When no path exists (target blocked or
 * unreachable) fall back to the old greedy approach so a hunt still closes
 * in as far as the map allows. */
static int step_toward(gpl_world *w, gpl_object *o, int tx, int ty)
{
    int dx = (tx > o->x) - (tx < o->x);
    int dy = (ty > o->y) - (ty < o->y);
    int nx, ny;
    if (gpl_world_path_step(w, o->x, o->y, tx, ty, &nx, &ny, NULL) &&
        (nx != o->x || ny != o->y)) {
        o->x = nx;
        o->y = ny;
        return 1;
    }
    if (dx && gpl_world_walkable(w, o->x + dx, o->y)) {
        o->x += dx;
        return 1;
    }
    if (dy && gpl_world_walkable(w, o->x, o->y + dy)) {
        o->y += dy;
        return 1;
    }
    return 0;
}

int gpl_world_tick(gpl_world *w)
{
    int i, moved = 0;
    for (i = 0; i < w->nobjects; i++) {
        gpl_object *o = &w->objects[i];
        int tx, ty;
        if (o->order == GPL_ORDER_NONE)
            continue;
        if (o->order == GPL_ORDER_GO || o->order == GPL_ORDER_GOXY) {
            tx = o->dest_x;
            ty = o->dest_y;
        } else {
            gpl_object *t = find_obj(w, o->target);
            if (!t) {
                o->order = GPL_ORDER_NONE;
                continue;
            }
            tx = t->x;
            ty = t->y;
            if (o->order == GPL_ORDER_FLEE) {
                tx = 2 * o->x - tx;
                ty = 2 * o->y - ty;
            }
        }
        if (o->x == tx && o->y == ty) {
            o->order = GPL_ORDER_NONE;
            continue;
        }
        if (step_toward(w, o, tx, ty))
            moved++;
        if (o->x == tx && o->y == ty)
            o->order = GPL_ORDER_NONE;
    }
    return moved;
}

static long w_rest(void *ud, int mode)
{
    gpl_world *w = world_of(ud);
    w->resting = mode ? 1 : 0;
    return 1;
}

static long w_activate(void *ud, int32_t object)
{
    gpl_world *w = world_of(ud);
    gpl_object *o = find_obj(w, object);
    if (!o)
        return 0;
    o->flags |= 0x40;
    return 1;
}

static long w_set_state(void *ud, int32_t object, long a2, long a3)
{
    gpl_world *w = world_of(ud);
    gpl_object *o = find_obj(w, object);
    if (!o)
        return 0;
    o->state = (uint8_t)a2;
    o->byte = (uint8_t)a3;
    return 1;
}

static long w_map_flag(void *ud, long x, long y, unsigned mask, int set)
{
    gpl_world *w = world_of(ud);
    size_t idx;
    if (x < 0 || y < 0 || x >= w->width || y >= w->height)
        return 0;
    idx = (size_t)y * (size_t)w->width + (size_t)x;
    if (set)
        w->gmap[idx] |= (uint8_t)mask;
    else
        w->gmap[idx] &= (uint8_t)~mask;
    return 1;
}

static long w_place(void *ud, int32_t object, long x, long y)
{
    gpl_world *w = world_of(ud);
    /* The arm-17 path negates the handle (oracle `neg si`) while the world
     * stores the signed id numtoname produced, so accept either polarity. */
    gpl_object *o = find_obj(w, object);
    if (!o)
        o = find_obj(w, -object);
    if (!o) {
        /* MVP placement: scripts place save-side actors that the region ETAB
         * does not carry; create the missing object at the requested tile
         * under the signed id numtoname would have produced. */
        if (object == 0 || x < 0 || y < 0 || x >= w->width || y >= w->height)
            return 0;
        o = gpl_world_add_object(w, -object, (int)x, (int)y, 0);
        if (!o)
            return 0;
        return 1;
    }
    o->x = (int32_t)x;
    o->y = (int32_t)y;
    return 1;
}

static long w_encounter(void *ud, int32_t object, long a2, long a3)
{
    gpl_world *w = world_of(ud);
    (void)object;
    (void)a2;
    (void)a3;
    w->encounters++;
    return 1;
}

static long w_object_byte(void *ud, int32_t object, long prop, long value,
                          long mode)
{
    gpl_world *w = world_of(ud);
    gpl_object *o = find_obj(w, object);
    if (!o)
        return 0;
    /* property 0 is the record's reset byte (helper 0x80e4c +0x0d); any
     * other property is written through the sprite's own map, which the
     * world does not carry, so only the update flags are kept. */
    if (prop == 0)
        o->byte = (uint8_t)value;
    o->flags = (uint8_t)(o->flags | (uint8_t)mode);
    return 1;
}

/* DS1 20: helper 0x800cf XORs the record bits of the group entry unless
 * the object's sprite slot is the 0x8000 "unused" marker. */
static long w_byte_rmw(void *ud, int32_t object, int applied)
{
    gpl_world *w = world_of(ud);
    gpl_object *o = find_obj(w, object);
    (void)applied;
    if (!o)
        return 0;
    o->flags ^= 0x40;
    return 1;
}

/* DS1 3/18: helper 0x801bd - OR `a3` into every member's status byte and
 * return the largest (member follower counter + a2). The helper's `best`
 * starts at the 0x270f sentinel (0x801bd+0x04 `mov si,0x270f`), so an empty
 * group reports 0x270f. The scripts read this value back (request 18 is the
 * third most common request in the corpus), so the counter must really
 * take part instead of being assumed 0. */
static long w_group_sum(void *ud, int32_t object, long a2, long a3)
{
    gpl_world *w = world_of(ud);
    long best = 0;
    int i;
    (void)object;
    for (i = 0; i < w->nparty; i++) {
        long v = a2 + w->party[i].follower_counter;
        w->party[i].flags |= (uint8_t)a3;
        if (v > best)
            best = v;
    }
    /* No member: the helper's AX left zero (0x801bd sets si=0x270f only as
     * the enumerator's "no member" sentinel, not as the accumulator). */
    return best;
}

/* DS1 20: helper 0x812e9 - count the party members of the group [object]
 * whose condition dword at record +0x1c shares a bit with `mask`; mask 0
 * counts every member. The world keeps no condition dwords, so only the
 * mask-0 (whole party) form is answerable. */
static long w_count_members(void *ud, int32_t object, long mask)
{
    gpl_world *w = world_of(ud);
    (void)object;
    if (mask)
        return 0;
    return w->nparty;
}

/* DS1 14: the scene accepts requests outside scene modes 3 and 5 */
static long w_gate(void *ud)
{
    gpl_world *w = world_of(ud);
    return w->interaction_mode != 3 && w->interaction_mode != 5;
}

static long w_mode(void *ud, long mode)
{
    gpl_world *w = world_of(ud);
    w->interaction_mode = (int)mode;
    return 1;
}

static long w_effect(void *ud, long id)
{
    gpl_world *w = world_of(ud);
    w->last_effect = id;
    return 1;
}

static long w_music_branch(void *ud, long branch)
{
    gpl_world *w = world_of(ud);
    w->last_music_branch = branch;
    return 1;
}

static long w_spawn(void *ud, int32_t object, long x, long y)
{
    gpl_world *w = world_of(ud);
    gpl_object *tmpl = find_obj(w, object);
    int32_t id = 0x1000 + w->nobjects;
    gpl_object *o = gpl_world_add_object(w, id, (int)x, (int)y,
                                         tmpl ? tmpl->type : 0);
    if (!o)
        return 0;
    o->sprite = object < 0 ? -object : object; /* template OJFF sprite */
    if (tmpl)
        o->flags = tmpl->flags;
    return 1;
}

static long w_party_update(void *ud, int32_t object, long a2, long a3,
                           int applied)
{
    gpl_world *w = world_of(ud);
    int i;
    for (i = 0; i < w->nparty; i++)
        if (w->party[i].object == object) {
            w->party[i].flags |= (uint8_t)a3;
            w->party[i].hp += (int)a2;
            if (applied)
                w->party[i].hp -= 1000;
            return 1;
        }
    return 0;
}

static long w_count_matching(void *ud, long mask)
{
    gpl_world *w = world_of(ud);
    long n = 0;
    int i;
    for (i = 0; i < w->nparty; i++)
        if (w->party[i].type == 2 && ((long)w->party[i].flags & mask))
            n++;
    return n;
}

static long w_getparty(void *ud, long previous)
{
    gpl_world *w = world_of(ud);
    int i;
    if (previous == 9999)
        return w->nparty > 0 ? w->party[0].object : 9999;
    for (i = 0; i < w->nparty; i++)
        if (w->party[i].object == previous)
            return i + 1 < w->nparty ? w->party[i + 1].object : 9999;
    return 9999;
}

static long w_check(void *ud, int32_t object, long a2, long a3)
{
    gpl_world *w = world_of(ud);
    unsigned roll;
    (void)object;
    (void)a3;
    w->rng = w->rng * 0x015A4E35u + 1u;
    roll = (w->rng >> 16) & 0x7FFFu;
    roll = (roll * 100) / 32768;
    return (long)roll < a2 ? 1 : 0;
}

/* 0x58 skillroll / 0x59 statroll (@file 0x10767 / 0x10813).
 *
 * VERIFIED handler frame:
 *   - THREE params (`push 3; call 0xd57a`) land in es:0xb4/b8/bc = p0/p1/p2;
 *   - the accumulator is zeroed FIRST (`mov dword es:[0x31b],0`);
 *   - p0 == 0x7FFE takes the enumeration branch; otherwise the helper
 *     far 0x4251:0x8e (skill) / 0x4251:0x93 (stat) is called with
 *     (p0, p1, p2) and its result is `mov ah,0; movsx eax,ax` into the
 *     accumulator - a SIGNED BYTE;
 *   - the 0x7FFE loop exits "success" on a non-zero result or keeps
 *     enumerating through far 0x1a0a:0x2e5 (the next-object walker) and
 *     calling the helper with the enumerated object in p0; the 0x270f
 *     terminator leaves the accumulator at 0.
 *
 * INFERRED (the overlay-20 helper bodies are not decoded - all four entry
 * points take (object, stat, difficulty) words; which word is which, how
 * the object's stat value is looked up and whether the check is a d100
 * roll is NOT verified). Opends models the shape only: the roll succeeds
 * with (100 - difficulty) percent, every result is a byte, and a roll that
 * names no live object fails (0) - matching the "0 = fail" accumulator the
 * handler already holds.
 *
 * The helpers keep a single flat call frame on purpose: w_service must not
 * make a nested call whose stack frame shares w_service's frame layout. */
static long w_roll(void *ud, long object, long difficulty)
{
    gpl_world *w = world_of(ud);
    unsigned roll;
    int ok = 0, i;

    /* resolve the object (no helper call: a flat frame) */
    if (object != 0 && (uint32_t)object != 0x270fu) {
        if (object < 0) {
            for (i = 0; i < w->nobjects; i++)
                if (w->objects[i].id == (int32_t)object) {
                    ok = 1;
                    break;
                }
            if (!ok)
                ok = gpl_world_party_for_object(w, (unsigned)object) != NULL;
        } else if (object >= 0x8000 && object <= 0xffff) {
            int32_t k = (int32_t)object - 0x8000;
            ok = gpl_world_party_for_object(w, (unsigned)k) != NULL;
            for (i = 0; !ok && i < w->nobjects; i++)
                if (w->objects[i].id == -37 - 2 * k)
                    ok = 1;
        }
    }
    if (!ok)
        return 0;
    if (difficulty <= 0)
        return 1;
    if (difficulty >= 100)
        return 0;
    w->rng = w->rng * 0x015A4E35u + 1u;
    roll = (w->rng >> 16) & 0x7FFFu;
    roll = (roll * 100) / 32768;
    return (long)roll < 100 - difficulty ? 1 : 0;
}

/* 0x7FFE: walk the session's objects and succeed on the first check that
 * passes (the handler's loop: accum != 0 -> done). INFERRED walk order. */
static long w_roll_all(void *ud, long difficulty)
{
    gpl_world *w = world_of(ud);
    int i;
    for (i = 0; i < w->nparty; i++)
        if (w_roll(ud, w->party[i].object, difficulty))
            return 1;
    for (i = 0; i < w->nobjects; i++)
        if (w_roll(ud, w->objects[i].id, difficulty))
            return 1;
    return 0; /* the 0x270f terminator: accum stays 0 */
}

/* 0x0B damage (ppoint, flag 1) / 0x2D damage (saturate, flag 0).
 *
 * VERIFIED frame: the wrappers push 1 / 0 and call the shared routine
 * 0xa45a, which pops TWO params (es:0xb4 = p0, es:0xb8 = p1), compares p0
 * (dword) against cs:0xd5a = {0x00007ffe, 0x00007fff} (0x7ffe = return,
 * 0x7fff = enumerate), calls near 0xa536 for each (object, amount) - which
 * far-calls 0x4251:0x3e when the flag is 1 and 0x4251:0x39 when it is 0 -
 * and never stores the accumulator.
 *
 * INFERRED: the HP effect of the flagged calls. Opends applies it to the
 * named party member as plain damage; the flag's distinct rule (point vs
 * saturate) lives in the undecoded helpers. Flat frame (no nested call). */
static long w_damage(void *ud, int flag, long object, long amount)
{
    gpl_world *w = world_of(ud);
    gpl_party_member *m;
    int found = 0, i;

    if (amount <= 0)
        return 0;
    if ((uint32_t)object == 0x7ffeu || (uint32_t)object == 0x7fffu)
        return 0;
    m = gpl_world_party_for_object(w, (unsigned)object);
    if (m && m->hp > 0) {
        m->hp -= (int)amount;
        if (m->hp < 0)
            m->hp = 0;
        found = 1;
    }
    if (!found) {
        for (i = 0; i < w->nobjects; i++)
            if (w->objects[i].id == (int32_t)object) {
                found = 1; /* an entity object: the helper decides
                            * (INFERRED) */
                break;
            }
    }
    (void)flag;
    return found;
}

static long w_get_global(void *ud)
{
    return (long)world_of(ud)->global_word;
}

static long w_get_state(void *ud)
{
    gpl_world *w = world_of(ud);
    if (w->state_flags[0] && w->state_flags[1])
        return 1;
    if (w->state_flags[1])
        return 2;
    return 0;
}

static long w_elevator(void *ud, int32_t object, long a2, long a3)
{
    gpl_world *w = world_of(ud);
    gpl_object *o = find_obj(w, object);
    (void)a3;
    if (!o)
        return 0;
    o->byte = (uint8_t)a2;
    return 1;
}

static long w_send(void *ud, int32_t object, long x, long y)
{
    return w_place(ud, object, x, y);
}

void gpl_world_set_items(gpl_world *w, const ds1_items *items)
{
    if (w)
        w->items = items;
}

long gpl_world_set_quantity(gpl_world *w, int32_t object, long item,
                            long count)
{
    int i;
    for (i = 0; i < w->ninv; i++)
        if (w->inv[i].object == object && w->inv[i].item == (int32_t)item) {
            w->inv[i].quantity = count;
            return 1;
        }
    if (w->ninv >= GPL_WORLD_MAX_INV)
        return 0;
    w->inv[w->ninv].object = object;
    w->inv[w->ninv].item = (int32_t)item;
    w->inv[w->ninv].quantity = count;
    w->ninv++;
    return 1;
}

/* The host callback form of gpl_world_set_quantity (the public entry lives
 * near gpl_world_quantity; hosts get it through gpl_host.set_quantity). */
static long w_set_quantity(void *ud, int32_t object, long item, long count)
{
    return gpl_world_set_quantity(world_of(ud), object, item, count);
}

static long w_chunk_flag(void *ud, int set, long a, long b)
{
    gpl_world *w = world_of(ud);
    unsigned idx = (unsigned)a & (GPL_WORLD_MAX_CHUNK_FLAGS - 1);
    uint8_t bit = (uint8_t)(1u << ((unsigned)b & 7u));
    if (set)
        w->chunk_flags[idx] |= bit;
    else
        w->chunk_flags[idx] &= (uint8_t)~bit;
    return 1;
}

static long w_apply(void *ud, int code, int32_t object, long a2, long a3)
{
    gpl_world *w = world_of(ud);
    (void)object;
    (void)a2;
    (void)a3;
    w->last_apply = code;
    return 1;
}

static long w_query_record(void *ud, int32_t object)
{
    gpl_world *w = world_of(ud);
    gpl_object *o = find_obj(w, object);
    return o && (o->flags & 1) ? 1 : 0;
}

static long w_combat(void *ud, int32_t object, long a2, long a3)
{
    gpl_world *w = world_of(ud);
    (void)object;
    (void)a2;
    (void)a3;
    w->in_combat = 1;
    return 1;
}

static long w_interaction_mode(void *ud, int mode)
{
    return w_mode(ud, mode);
}

/* Resolve an order opcode's object parameter. Engine objects are keyed by
 * OJFF handle (gpl_world_add_object); the end-of-group sentinel 0x270f never
 * names one. */
static gpl_object *find_order_object(gpl_world *w, int32_t handle)
{
    if ((uint32_t)handle == 0x270fu)
        return NULL;
    return find_obj(w, handle);
}

/* The order record's byte +6 (DGROUP 0x031b) as read by the 0x3D readorders
 * handler (@file 0xaef8: `b4 00 66 0f bf c0`, a sign-extended byte). The exact
 * per-order values of the undecoded helper 0x1a0a:0x3aa are not recovered;
 * a stable non-zero ascending byte per live order is used so a caller can
 * tell "idle" (0) from "ordered" and orders apart. INFERRED values. */
static int order_code(uint8_t order)
{
    switch (order) {
    case GPL_ORDER_HUNT:
        return 1;
    case GPL_ORDER_FETCH:
        return 2;
    case GPL_ORDER_FOLLOW:
        return 3;
    case GPL_ORDER_GO:
        return 4;
    case GPL_ORDER_GOXY:
        return 5;
    case GPL_ORDER_FLEE:
        return 6;
    }
    return 0;
}

/* Engine entity handle for group/entity slot k (the 0x8000+k setother index
 * and the world's OJFF-keyed objects: regions start at -37, every other
 * handle is two apart). Party members are looked up by their own slot. */
static int32_t entity_handle(int32_t k)
{
    return -37 - 2 * k;
}

/* Sign-extended low byte of a service parameter (the byte-id services and
 * clone's count live in byte registers). */
static int32_t signed_byte(const long *p, int i)
{
    return (int32_t)(int8_t)(uint8_t)(p[i] & 0xff);
}

/* Issue a movement order on an object (the order opcodes' world side; the
 * QSP dispatcher 0x1a0a:0x3ca does this in the original). */
static int issue_order(gpl_world *w, int32_t object, uint8_t order,
                       int32_t target, int x, int y)
{
    gpl_object *o = find_order_object(w, object);
    if (!o)
        return 0;
    o->order = order;
    o->target = target;
    if (order == GPL_ORDER_GO || order == GPL_ORDER_GOXY) {
        o->dest_x = x;
        o->dest_y = y;
    }
    return 1;
}

/* setother (0x41) target resolution (@file 0xb065): v < 0 resolves through
 * the engine NAME table; v in 0x8000.. is read at es:0xb4 - 2*(v - 0x8000)
 * = VM 0x369 - 2k, i.e. the k-th group/entity slot (INFERRED index). The
 * success test is `resolve != 0x270f`: the end-of-group sentinel means "no
 * object". The world keys its objects by OJFF handle, so the value resolves
 * when that slot names a live object or party member. */
static int resolve_other(gpl_world *w, long v)
{
    if (v == 0x270f)
        return 0; /* end-of-group sentinel = no object */
    if (v < 0) /* NAME resolve: a live object (or party member) of that id */
        return find_obj(w, (int32_t)v) != NULL ||
               gpl_world_party_for_object(w, (unsigned)(int32_t)v) != NULL;
    if (v >= 0x8000 && v <= 0xffff) {
        int32_t k = (int32_t)(v - 0x8000);
        if (gpl_world_party_for_object(w, (unsigned)k) != NULL)
            return 1;
        return find_order_object(w, entity_handle(k)) != NULL;
    }
    return 0;
}

/* ---- 0x40 setrecord host side ----------------------------------------
 *
 * VERIFIED (DSUN.EXE file 0xaf1e, the 0x40 handler). The handler pops the
 * complex access (call 0xc568: object word, depth byte, field ids) into
 * ebp-0x46 / ebp-2 / ebp-4 and cases on the COMPLEX OBJECT WORD:
 *
 *   obj >= 0x8000 (signed compare at 0xaf2d, fail -> `76 41` @0xaf34):
 *       value = eval(); qword -> accum (@0xaf4a); one write
 *       fcall 0x1a0a:0x3cb(value64, obj, &depth, &fields) (@0xaf59).
 *   obj == 0 (@0xaf6f): the same 0x3cb write with the value, then the
 *       loop re-reads a value from eval() (`e8 b2 21`, discarded) and runs
 *       the obj<0x8000 walk below.
 *   obj < 0 (signed, `76 41` @0xaf5c): the walk loads its chain into the
 *       handler's own locals and returns -- NO write.
 *   0 < obj < 0x8000 (@0xafc8): EACH iteration writes
 *       fcall 0x1a0a:0x34d(-obj, depth, &fields) with value+1 (the local
 *       ebp-4 is incremented before the call) and loops until the call's
 *       qword result matches 0x270f in its low word (@0xb01b `89 46 fc`).
 *       The field id is therefore -obj (`6b c0 ff` @0xb018).
 *   none of the paths stores an accumulator value (@0xaf59 `83 c4 0a`
 *   with no store) -> a bare write leaves 0 (INFERRED).
 *
 * INFERRED: which record the complex object word names. The original goes
 * through the runtime handle table (0x1a0a:0x3cb / 0x1a0a:0x34d, both
 * undecoded); the world keys objects by OJFF handle, so 0x8000+k names
 * entity slot k (the setother mapping, entity_handle) and 0x270f is the
 * end-of-group sentinel. The field chain writes one BYTE at record offset
 * fields[depth-1] of the type-2 combat record (the same per-type offset
 * row dsun_field_read uses) - the width/offset row of the write is not
 * decodable from these bytes. Party members resolve by slot 37+i or by
 * the id dsun_field_resolve uses for them (-32000-i). */
/* Resolve the record a setrecord write targets, MIRRORING the read path
 * (dsun_field_resolve): a party-member object resolves to its combat record.
 * The write offset is dsun_field_offset(type, field) — the SAME table the
 * read uses — so a setrecord write is observable through dsun_field_read.
 * (The 1a0a:0x3cb / 0x34d write routines are undecoded, so the target
 * mapping is INFERRED to be the read path's.) */
static uint8_t *setrecord_record(gpl_world *w, int32_t obj, unsigned *len)
{
    gpl_party_member *m = gpl_world_party_for_object(w, (unsigned)obj);
    if (m) {
        *len = GPL_COMBAT_RECORD_LEN;
        return m->combat;
    }
    return NULL;
}

static long w_setrecord(void *ud, unsigned object, const uint8_t *fields,
                        int depth, long value)
{
    gpl_world *w = ud;
    int32_t obj = (int32_t)(object & 0xffff);

    if (obj < 0)
        return 0; /* @0xaf5c: the chain only loads, no write */
    if (obj == 0)
        obj = w->self; /* obj==0: the complex chain's current object */
    if (obj == 0x270f)
        return 0;
    if (obj == 0) {
        /* INFERRED: 0x3cb with no object resolves to the walk's chain, not
         * a record -> the walk writes nothing */
        return 0;
    }
    if (!fields || depth < 1)
        return 0;
    {
        /* The complex-access chain is {u16 object, u8 depth, depth bytes}.
         * RE-DERIVED 2026-12-09 (disassembler-verified counts, GPL chunks
         * 1..60): 36 setrecord blocks at depth 1, 7 at depth 2, none deeper.
         * Depth 1 is e.g. `40 | 80 2c | 01 | 4b` (field 0x4b = combat-record
         * +0x1e); 0x4b dominates. The old `depth < 2` guard made the 36
         * depth-1 writes no-ops and mis-read their byte as a record TYPE.
         * The chain is {u16 object, u8 depth, depth FIELD-ID bytes} - every
         * byte is a field id, in order; there is no type byte. VERIFIED at
         * file 0xc79c/0xc84d: after reading the object (0xc5d7) and the
         * depth (`mov ax,(%di)`), it loops si=1..depth calling 0xc5f8 for
         * each field word. So depth 2 (`48 4b`) is TWO fields (0x48 = obj id
         * +6, 0x4b = +0x1e), not {type,field}. The record type is the
         * target's own (2 = combat record, which setrecord_record returns).
         * The last field is the one written (the walk's final offset). */
        unsigned field = fields[depth - 1];
        unsigned type = 2;
        int width = dsun_field_width(field);
        long off;
        unsigned len = 0;
        uint8_t *rec;
        if (width <= 0)
            width = 1;
        off = dsun_field_offset(type, field);
        if (off == DSUN_FIELD_UNRESOLVED) {
            /* INFERRED fallback: the raw field byte is the offset */
            off = (long)field;
        }
        rec = setrecord_record(w, obj, &len);
        if (!rec || off < 0 || (unsigned)off + (unsigned)width > len)
            return 0;
        {
            int i;
            for (i = 0; i < width; i++)
                rec[off + i] = (uint8_t)(value >> (8 * i));
        }
    }
    return 0;
}

/* setthing (0x49 @file 0xabda) object lookup. VERIFIED: the reader resolves
 * through the undecoded 0x1a0a:0x261e; 0x270f means "no such object". The
 * world resolves an object handle, a party member slot, or an entity slot
 * handle (entity_handle, the setother 0x8000+k mapping). INFERRED mapping. */
static int resolve_thing(gpl_world *w, int32_t obj, long value)
{
    int k;
    (void)value; /* the value write is inside 0x1a0a:0x261e (INFERRED) */
    if (obj == 0x270f)
        return 0;
    if (find_obj(w, obj) || gpl_world_party_for_object(w, (unsigned)obj))
        return 1;
    for (k = 0; k < 64; k++)
        if (entity_handle(k) == obj)
            return find_order_object(w, obj) != NULL;
    return 0;
}

/* Engine services: movement orders, inventory transfer, money, queries.
 * The ORDER OBJECT of hunting/fetch/follow/flee/go/goxy is PARAM 0
 * (es:0xb4 = VM 0x369); setother writes a different register (VM 0x361) and
 * never feeds these opcodes. */
static long w_service(void *ud, unsigned op, const long *p, int n)
{
    gpl_world *w = world_of(ud);
    gpl_object *o;

    switch (op) {
    case 0x08: /* hunt: object = target = param0 */
        if (n < 1)
            break;
        return issue_order(w, (int32_t)p[0], GPL_ORDER_HUNT, (int32_t)p[0], 0,
                           0)
                   ? 1
                   : 0;
    case 0x32: /* fetch: object = param0, target = param1 */
        return issue_order(w, n >= 2 ? (int32_t)p[0] : 0,
                           GPL_ORDER_FETCH, n >= 2 ? (int32_t)p[1] : 0, 0, 0)
                   ? 1
                   : 0;
    case 0x37: /* follow: object = param0, target = param1 */
        return issue_order(w, n >= 2 ? (int32_t)p[0] : 0,
                           GPL_ORDER_FOLLOW, n >= 2 ? (int32_t)p[1] : 0, 0, 0)
                   ? 1
                   : 0;
    case 0x36: /* flee: object = param0; kind 1 carries no target */
        if (!issue_order(w, n >= 1 ? (int32_t)p[0] : 0, GPL_ORDER_FLEE, 0, 0,
                         0))
            break;
        return 1;
    case 0x3A: { /* go: mover = param0, DESTINATION OBJECT = param1.
                  *
                  * VERIFIED from shipped data (chunks 1..60, 21 sites): the
                  * second operand is always an object id, never a tile - e.g.
                  * chunk 14 `clone -55,3,85,65,6,0` then `go -41,-55` reuses
                  * the cloned -55; other sites use -103/-148/-318 and
                  * GNAM[37]/GNAM[38]. (goxy 0x3C is the 3-arg tile form:
                  * object, x, y.) So `go` walks the mover to where the target
                  * STANDS when the order is issued - snapshot the tile now,
                  * unlike follow (0x37) which keeps tracking. */
        gpl_object *t;
        if (n < 2)
            break;
        t = find_order_object(w, (int32_t)p[1]);
        if (!t)
            break;
        return issue_order(w, (int32_t)p[0], GPL_ORDER_GO, 0, t->x, t->y) ? 1
                                                                        : 0;
    }
    case 0x3C: /* goxy: object = param0, coords = params 1,2 */
        if (n < 3)
            break;
        return issue_order(w, (int32_t)p[0], GPL_ORDER_GOXY, 0,
                           (int32_t)p[1], (int32_t)p[2])
                   ? 1
                   : 0;
    case 0x25: { /* clone: SIX params (all 175 shipped sites).
                  *
                  * ORACLE (file 0xa9c1): `push 6; call 0xd57a` pops six VM
                  * cells, then pushes es:0xc8, es:0xc4 (BYTES), es:0xc0,
                  * es:0xbc, es:0xb8, es:0xb4 (WORDS) into the clone routine
                  * 0xcc27 and stores its sign-extended AX into es:0x31b
                  * (the accumulator). es:0xb4 is param0 (see the order
                  * comment above), and the cells are consecutive, so the
                  * params map in order:
                  *   p0 = 0xb4 template   (callee [bp+4], pushed each iter)
                  *   p1 = 0xb8 COUNT      (callee [bp+6], the loop bound)
                  *   p2 = 0xbc x          ([bp+8],  pushed to spawn 0x4251:0x43)
                  *   p3 = 0xc0 y          ([bp+0xa])
                  *   p4 = 0xc4 byte       ([bp+0xc])
                  *   p5 = 0xc8 byte       ([bp+0xe])
                  * 0xcc27 loops si < count, calling far 0x4251:0x43 with
                  * (p0, p2, p3, byte p4, byte p5) and ORs each AX into a
                  * result byte, which it returns.
                  *
                  * Shipped shapes: (template, 1, X, Y, 6, 0) x141,
                  * (.., 5, ..) x22, (.., 6, 1) x11, (.., 1, 0) x1 - X/Y are
                  * GNAM[33]/GNAM[34] (the acting party position).
                  * INFERRED: p4/p5 are the overlay's spawn-kind bytes; they
                  * are carried to the object (state/byte) until the overlay
                  * 0x4251:0x43 body is resolved. */
        int32_t template_id;
        int count, created = 0, i;
        int x = 0, y = 0;
        uint8_t kind4 = 0, kind5 = 0;
        if (n < 2)
            break;
        template_id = (int32_t)p[0];
        count = signed_byte(p, 1);
        if (n >= 3)
            x = (int)(int16_t)(uint16_t)(p[2] & 0xffff);
        if (n >= 4)
            y = (int)(int16_t)(uint16_t)(p[3] & 0xffff);
        if (n >= 5)
            kind4 = (uint8_t)(p[4] & 0xff);
        if (n >= 6)
            kind5 = (uint8_t)(p[5] & 0xff);
        if (template_id == 0 || count < 1)
            return 0;
        for (i = 0; i < count; i++) {
            gpl_object *c = gpl_world_add_object(
                w, 0x20000000 + w->nobjects, x, y, 0);
            if (!c)
                break;
            c->sprite = template_id < 0 ? -template_id : template_id;
            c->state = kind4;
            c->byte = kind5;
            created++;
        }
        return created;
    }
    case 0x1B: /* runtime inlos registration */
    case 0x1C: /* runtime notinlos registration */
    case 0x6F: /* runtime noorders registration */
        /* arming happens in the VM's statement handlers; the service arm
         * only acknowledges (retval forms) */
        return 1;
    case 0x3D: /* readorders: sign-extended order byte, 0 when cleared */
        o = n >= 1 ? find_order_object(w, (int32_t)p[0]) : NULL;
        return o ? (long)(int8_t)order_code(o->order) : 0;
    case 0x34: /* getparty previous -> next member, 9999 starts/ends */
        return w_getparty(ud, n >= 1 ? p[0] : 9999);
    case 0x09: /* getxy: fills the engine x/y cells (VM words 0x36d/0x36b),
         * no accumulator store -> retval 0 */
        o = n >= 1 ? find_order_object(w, (int32_t)p[0]) : NULL;
        if (!o)
            break;
        return (long)((o->x & 0xff) | ((o->y & 0xff) << 8));
    case 0x35: /* fight */
        w->in_combat = 1;
        return 1;
    case 0x41: /* setother: the VM's OTHER register (es:0x361), accum 1/0 */
        if (n < 1)
            break;
        if (!resolve_other(w, p[0])) {
            w->self = 0;
            return 0;
        }
        w->self = (int32_t)(p[0] < 0 ? p[0]
                                     : entity_handle((int32_t)p[0] - 0x8000));
        return 1;
    case 0x24: /* shop (chunk 23 `shop -106`, chunk 25 `shop -107`): the one
                * argument is the SHOPKEEPER OBJECT. ORACLE (handler file
                * 0x5562): eval operand, push ax, lcall 0x4251:0x98 (the shop
                * UI), pop cx, ret -- the handler DISCARDS the UI's return and
                * stores NO accumulator, so 0x24 has no value. The scripts
                * detect a purchase through search (0x33): chunk 25 reads
                * retval(33) into GNUM[33] BEFORE `shop -107`, the same after
                * it, and compares them (`GNUM[33] > LNUM[0]` = "Thank you for
                * your business"). The shop therefore only records the keeper
                * and opens the engine model; its stock count is what w_search
                * reports, so a purchase lowers the next search result.
                * INFERRED: the screen itself is an FBOV overlay (not
                * byte-readable); the app renders engine/shop.h instead. */
        if (n < 1)
            break;
        w->last_shop = (int32_t)p[0];
        gpl_world_shop_open(w, w->items, (int32_t)p[0]);
        return 0;
    case 0x0C: /* changemoney: the amount is a sign-extended byte */
        if (n < 1)
            break;
        w->money += signed_byte(p, 0);
        return w->money;
    case 0x1D: /* clear los: the object drops its order (retval form, 0) */
        o = n >= 1 ? find_order_object(w, (int32_t)p[0]) : NULL;
        if (o) {
            o->order = GPL_ORDER_NONE;
            o->target = 0;
            o->dest_x = o->x;
            o->dest_y = o->y;
        }
        return 0;
    case 0x21: /* award object, experience: 0x7fff = no-op, 0x7ffe = the
                * full amount to each member (the loser's share), else the one
                * named member */
        if (n < 2)
            break;
        if ((int32_t)p[0] == 0x7fff)
            return 0; /* no-op sentinel */
        if ((int32_t)p[0] == 0x7ffe)
            return gpl_world_party_award(w, 32766, p[1]);
        {
            gpl_party_member *m =
                gpl_world_party_for_object(w, (unsigned)(int32_t)p[0]);
            if (!m || p[1] <= 0)
                return 0;
            m->xp += p[1];
            gpl_world_member_update_levels(m);
            return p[1];
        }
    case 0x5D: /* sound effect: sign-extended byte id */
        if (n < 1)
            break;
        w->last_sound = signed_byte(p, 0);
        return 1;
    case 0x5F: /* music: sign-extended byte id */
        if (n < 1)
            break;
        w->last_music = signed_byte(p, 0);
        return 1;
    case 0x54: /* showpic: sign-extended byte id */
        if (n < 1)
            break;
        w->last_picture = signed_byte(p, 0);
        w->picture_visible = 1;
        return 1;
    case 0x2A: /* clearpic: no accumulator store, side effect only -> 0 */
        w->picture_visible = 0;
        return 0;
    case 0x49: /* setthing (DSUN.EXE file 0xabda). VERIFIED: `push 2;
                * call 0xd57a` pops obj -> es:0xb4 (param0) and the value ->
                * es:0xb8 (param1); fcall 0x1a0a:0x261e(obj) then stores 1
                * into the accum dword [cs:0x31b] when the result == 0x270f
                * (@0xabfe..0xac10) and 0 otherwise (@0xac14..0xac1c) - the
                * INVERSE of a truth test: 1 is the failed lookup. INFERRED:
                * what the thing's value write is (the handler body between
                * the two tests is call-free; the change happens inside the
                * undecoded 0x1a0a:0x261e), so no record byte is touched. */
        if (n < 2)
            break;
        return resolve_thing(w, (int32_t)p[0], p[1]) ? 0 : 1;
    case 0x2F: /* drop object,item,count */
        if (n >= 3) {
            long q = gpl_world_quantity(w, (int32_t)p[0], (int32_t)p[1]);
            return gpl_world_set_quantity(w, (int32_t)p[0], p[1], q - p[2]);
        }
        break;
    case 0x39: /* give from,to,item,count */
    case 0x5C: /* take */
        if (n >= 4) {
            long from = gpl_world_quantity(w, (int32_t)p[0], (int32_t)p[2]);
            long to = gpl_world_quantity(w, (int32_t)p[1], (int32_t)p[2]);
            gpl_world_set_quantity(w, (int32_t)p[0], p[2], from - p[3]);
            return gpl_world_set_quantity(w, (int32_t)p[1], p[2], to + p[3]);
        }
        break;
    }
    /* 0x58/0x59 skillroll/statroll and 0x0B/0x2D damage keep their own
     * dispatch: the switch above is the order/inventory/query table and its
     * jump table must stay exhaustively generated. */
    if (op == 0x58 || op == 0x59) { /* skillroll / statroll: 3 params */
        if (n < 3)
            return 0; /* the accumulator stays 0 until the helper call */
        if ((uint32_t)p[0] == 0x7ffeu)
            return w_roll_all(ud, p[2]);
        return w_roll(ud, p[0], p[2]);
    }
    if (op == 0x0B || op == 0x2D) /* damage ppoint (1) / saturate (0) */
        return n >= 1 ? w_damage(ud, op == 0x0B, p[0], n >= 2 ? p[1] : 0) : 0;
    return 0;
}

static long w_get_status(void *ud, long object)
{
    gpl_world *w = world_of(ud);
    gpl_object *o = find_obj(w, (int32_t)object);
    return o ? (long)o->state : 0;
}

static long w_get_los(void *ud, long object, long x, long y)
{
    gpl_world *w = world_of(ud);
    gpl_object *o = find_obj(w, (int32_t)object);
    int x0, y0, x1, y1;
    int dx, sx, dy, sy, err, e2;

    if (!o)
        return 0;
    x0 = o->x;
    y0 = o->y;
    x1 = (int)x;
    y1 = (int)y;
    dx = x1 - x0;
    sx = dx < 0 ? -1 : 1;
    dx = dx < 0 ? -dx : dx;
    dy = y1 - y0;
    sy = dy < 0 ? -1 : 1;
    dy = dy < 0 ? -dy : dy;
    err = dx - dy;

    /* Probable: blocked tiles interrupt line of sight; the endpoints and
     * every traversed cell must be walkable. */
    for (;;) {
        if (!gpl_world_walkable(w, x0, y0))
            return 0;
        if (x0 == x1 && y0 == y1)
            return 1;
        e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static long w_next_to(void *ud, long a, long b)
{
    gpl_world *w = world_of(ud);
    gpl_object *oa = find_obj(w, (int32_t)a);
    gpl_object *ob = find_obj(w, (int32_t)b);
    long dx, dy;
    if (!oa || !ob)
        return 0;
    dx = oa->x - ob->x;
    dy = oa->y - ob->y;
    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    /* Probable: adjacent or identical tiles on the object grid. */
    return dx <= 1 && dy <= 1;
}

static long w_get_range(void *ud, long a, long b)
{
    gpl_world *w = world_of(ud);
    gpl_object *oa = find_obj(w, (int32_t)a);
    gpl_object *ob = find_obj(w, (int32_t)b);
    long dx, dy;
    if (!oa || !ob)
        return 0;
    dx = oa->x - ob->x;
    dy = oa->y - ob->y;
    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    /* Probable: Chebyshev range used for map-grid queries. */
    return dx > dy ? dx : dy;
}

/* 0x33 search: target selector + qualifier tail -> object handle.
 *
 * The original (@file 0xa0c8) is a MOUSE/keyboard picker: it loops reading
 * the mouse position and a click/keyboard, and returns the object the
 * player selected (dx:ax), or 0xffff when the pick is cancelled. Headless
 * there is no pointer, so the pick resolves deterministically against the
 * world: the script's target selector names the object to look for and the
 * result is that object's handle when it is live, else 0xffff. The
 * qualifier tail (field filters) is accepted but not applied until a script
 * needs it.
 *
 * VERIFIED (oracle): the picker returns the selected handle / 0xffff and the
 * result lands in the accumulator. INFERRED (engine): the deterministic
 * live-object resolution. */
/* The remaining stock of a shopkeeper object: the sum of the quantities in
 * its inventory slots (the item chain the shop sells from). */
long gpl_world_shop_stock(const gpl_world *w, int32_t keeper)
{
    long total = 0;
    int i;
    if (!w)
        return 0;
    for (i = 0; i < w->ninv; i++)
        if (w->inv[i].object == keeper && w->inv[i].quantity > 0)
            total += w->inv[i].quantity;
    return total;
}

/* 0x33 search: object search. The scripts use the result as a STOCK COUNT
 * for a shopkeeper (chunk 25 @0x0443/0x0452: retval(33) before and after
 * `shop -107`; lower after = the player bought; chunk-5x "I have nothing
 * left to sell" tests it against 0). So an object with inventory slots
 * reports that count. INFERRED: the qualifier/range tail is not decoded;
 * every other target keeps the old mapping (a live object handle comes back
 * as itself, anything else 0xffff). */
static long w_search(void *ud, long target, const uint8_t *tail,
                     size_t tail_len)
{
    gpl_world *w = world_of(ud);
    (void)tail;
    (void)tail_len;
    if (target == -1 || target == 0xffff || target == 0x7fff)
        return 0xffff;
    if (find_obj(w, (int32_t)target)) {
        long stock = gpl_world_shop_stock(w, (int32_t)target);
        return stock > 0 ? stock : target;
    }
    return 0xffff;
}

static long w_unknown(void *ud, int code, int32_t object, long a2, long a3)
{
    (void)ud;
    (void)code;
    (void)object;
    (void)a2;
    (void)a3;
    return 0;
}

/* Request entry: route through the per-game dispatcher. The host's request
 * slot is temporarily cleared so an unknown arm cannot recurse back here;
 * it lands on arm_unknown instead. */
static long w_request_entry(void *ud, int code, int32_t object, long a2,
                            long a3)
{
    gpl_world *w = world_of(ud);
    gpl_host *h = w->host;
    long (*saved)(void *, int, int32_t, long, long) = h->request;
    long r;
    h->request = NULL;
    if (w->game == 2)
        r = gpl_request_ds2(h, code, object, a2, a3);
    else
        r = gpl_request_ds1(h, code, object, a2, a3);
    h->request = saved;
    return r;
}

gpl_world *gpl_world_create(engine_arena *arena, int width, int height)
{
    gpl_world *w = (gpl_world *)engine_arena_alloc(arena, sizeof(*w), 16);
    if (!w)
        return NULL;
    memset(w, 0, sizeof(*w));
    w->arena = arena;
    w->width = width;
    w->height = height;
    w->gmap = (uint8_t *)engine_arena_alloc(
        arena, (size_t)width * (size_t)height, 16);
    if (!w->gmap)
        return NULL;
    memset(w->gmap, 0, (size_t)width * (size_t)height);
    w->follow_parent = (int *)engine_arena_alloc(
        arena, (size_t)width * (size_t)height * sizeof(int), 4);
    w->follow_queue = (int *)engine_arena_alloc(
        arena, (size_t)width * (size_t)height * sizeof(int), 4);
    if (!w->follow_parent || !w->follow_queue)
        return NULL;
    w->rng = 1;
    w->game = 1;
    return w;
}

void gpl_world_campaign_save(const gpl_world *w, gpl_campaign_state *out)
{
    if (!w || !out)
        return;
    memset(out, 0, sizeof(*out));
    memcpy(out->party, w->party, sizeof(out->party));
    out->nparty = w->nparty;
    memcpy(out->inv, w->inv, sizeof(out->inv));
    out->ninv = w->ninv;
    memcpy(out->globals, w->globals, sizeof(out->globals));
    out->global_word = w->global_word;
    memcpy(out->state_flags, w->state_flags, sizeof(out->state_flags));
    memcpy(out->chunk_flags, w->chunk_flags, sizeof(out->chunk_flags));
    out->rng = w->rng;
    out->resting = w->resting;
    out->encounters = w->encounters;
    out->interaction_mode = w->interaction_mode;
    out->money = w->money;
}

void gpl_world_campaign_restore(gpl_world *w, const gpl_campaign_state *state)
{
    if (!w || !state)
        return;
    memcpy(w->party, state->party, sizeof(w->party));
    w->nparty = state->nparty;
    memcpy(w->inv, state->inv, sizeof(w->inv));
    w->ninv = state->ninv;
    memcpy(w->globals, state->globals, sizeof(w->globals));
    w->global_word = state->global_word;
    memcpy(w->state_flags, state->state_flags, sizeof(w->state_flags));
    memcpy(w->chunk_flags, state->chunk_flags, sizeof(w->chunk_flags));
    w->rng = state->rng;
    w->resting = state->resting;
    w->encounters = state->encounters;
    w->interaction_mode = state->interaction_mode;
    w->money = state->money;
}

void gpl_world_host_init(gpl_host *host, gpl_world *world)
{
    memset(host, 0, sizeof(*host));
    world->host = host;
    host->ud = world;
    host->rest = w_rest;
    host->activate = w_activate;
    host->set_state = w_set_state;
    host->map_flag = w_map_flag;
    host->place = w_place;
    host->encounter = w_encounter;
    host->object_byte = w_object_byte;
    host->effect = w_effect;
    host->music_branch = w_music_branch;
    host->spawn = w_spawn;
    host->party_update = w_party_update;
    host->count_matching = w_count_matching;
    host->group_sum = w_group_sum;
    host->count_members = w_count_members;
    host->byte_rmw = w_byte_rmw;
    host->gate = w_gate;
    host->mode = w_mode;
    host->check = w_check;
    host->get_global = w_get_global;
    host->get_state = w_get_state;
    host->query_record = w_query_record;
    host->combat = w_combat;
    host->service = w_service;
    host->get_status = w_get_status;
    host->get_los = w_get_los;
    host->next_to = w_next_to;
    host->get_range = w_get_range;
    host->search = w_search;
    host->elevator = w_elevator;
    host->send = w_send;
    host->set_quantity = w_set_quantity;
    host->setrecord = w_setrecord;
    host->chunk_flag = w_chunk_flag;
    host->apply = w_apply;
    host->arm_unknown = w_unknown;
    host->request = w_request_entry;
}

/* --- actor frame tick (fn_20290 fn2, fn_20752 fn B) ---------------------
 *
 * DSUN.EXE keeps one animation frame counter, DGROUP 0x11d6, bumped once per
 * rendered frame by fn_20752 fn B (0x20921: `inc dword [0x11d6]`, and every
 * 8th frame it also sets [0x1194]). Every object's SCMD record carries the
 * counter value it was armed on (rec+0x1c) and fn_20290 fn2 (0x20323-0x20359)
 * renders + advances the object when the counter passed it. opends had that
 * tick only on the region render path; the world owns it here so a caller
 * ticks the actors the same way whether or not a view is attached. The
 * counter is region_view_anim_clock(now_ms) (60 Hz), the same one the
 * region view uses, so both paths agree on one frame per 16 ms. */

uint32_t gpl_world_frame(const gpl_world *w)
{
    return w ? w->anim_frame : 0;
}

uint32_t gpl_world_frame_advance(gpl_world *w)
{
    if (!w)
        return 0;
    return ++w->anim_frame;
}

void gpl_world_attach_anim(gpl_world *w, const struct dsun_region_view *view,
                           int gpl_data, int enabled)
{
    if (!w)
        return;
    w->anim_view = view;
    w->anim_gpl_data = gpl_data;
    w->anim_enabled = enabled;
}

/* fn_1df32/0x1f82 gating: no GPL_DATA, no animator. */
int gpl_world_anim_ready(const gpl_world *w)
{
    return w && w->anim_view && w->anim_gpl_data && w->anim_enabled;
}

int gpl_world_tick_anim(gpl_world *w, const struct dsun_region_view *view,
                        uint32_t now_ms)
{
    uint32_t frame;
    int i, n = 0;
    if (!w)
        return 0;
    if (view)
        w->anim_view = view;
    frame = region_view_anim_clock(now_ms); /* one clock with the view */
    if (!gpl_world_anim_ready(w) || frame <= w->anim_frame)
        return 0;
    w->anim_frame = frame;
    for (i = 0; i < w->nobjects; i++) {
        gpl_object *o = &w->objects[i];
        const dsun_sprite_asset *a;
        if (o->sprite == 0)
            continue;
        a = region_view_sprite_asset(w->anim_view, o->sprite);
        if (!a || !a->walkable)
            continue;
        region_view_object_animate(w->anim_view, o, frame);
        n++;
    }
    return n;
}
