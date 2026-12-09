/* engine/src/map/camera.c — the combat camera.
 *
 * The original keeps one view. It centres on whoever is acting (the party
 * leader, or the member whose turn it is) and a key press pans it one tile
 * at a time; nothing about it is combat specific, so the plain walking view
 * uses the same functions.
 *
 * View size and tile size come from the original: the view is 0x140 x 0xC8
 * pixels (file 0x1D1B3, fn_1d163: `0 <= v < 0x140` and `>= 0xC8` reject a
 * point) and a tile is 0x10 pixels (file 0x160D9, fn_160c2 derives a tile
 * as `pixel >> 4`). The actor's view pixel is `tile * 16 + 8`, half a tile
 * (file 0x16B87, fn_160c2). */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/camera.h"

#include "engine/combat_anim.h"

/* cites file 0x16B87 (fn_160c2) and file 0x158A0 (fn_15874: the actor is
 * in view when `view < pixel < view + size` on both axes). */
void combat_camera_focus(int32_t x, int32_t y, int *px, int *py)
{
    int fx, fy;
#ifndef __clang__
    /* Work around gcc 16.2 -O1 dropping a store to a value it has proven
     * constant: every constant-argument call here lowers its conditio
     * selects to `cmovs` with a stale destination (for x = 0 the low pixel
     * comes back +8, for a clamped high pixel as well). The barrier keeps
     * the value live so the clamp is emitted. */
    __asm__ volatile("" : "+r"(x), "+r"(y) : : "memory");
#endif
    x = x < 0 ? 0 : x;
    y = y < 0 ? 0 : y;
    fx = (int)x * CAMERA_TILE + 8;
    fy = (int)y * CAMERA_TILE + 8;
    fx = fx > CAMERA_W - CAMERA_TILE ? CAMERA_W - CAMERA_TILE : fx;
    fy = fy > CAMERA_H - CAMERA_TILE ? CAMERA_H - CAMERA_TILE : fy;
    if (px)
        *px = fx;
    if (py)
        *py = fy;
}

int combat_camera_visible(int32_t x, int32_t y, int32_t view_x,
                          int32_t view_y)
{
    int32_t px = x * CAMERA_TILE + 8;
    int32_t py = y * CAMERA_TILE + 8;
    int seen = 0;
    if (px > view_x && px < view_x + CAMERA_W && py > view_y &&
        py < view_y + CAMERA_H)
        seen = 1;
    return seen;
}

/* The region is a 0x20 x 0x20 tile map, so the view pixel stays inside
 * [(0,0), (0x200-0x140, 0x200-0xC8)] (the same clamp fn_160c2 applies to
 * the view origin, file 0x1610B). */
void combat_camera_target(int32_t world_x, int32_t world_y, int *px, int *py)
{
    world_x = world_x < 0 ? 0 : world_x;
    world_y = world_y < 0 ? 0 : world_y;
    world_x = world_x > CAMERA_MAX_X ? CAMERA_MAX_X : world_x;
    world_y = world_y > CAMERA_MAX_Y ? CAMERA_MAX_Y : world_y;
    if (px)
        *px = (int)world_x;
    if (py)
        *py = (int)world_y;
}

/* cites file 0x1588C (fn_15874 fn A: the view origin snaps to the actor's
 * tile minus half a view). */
void combat_camera_init(int32_t actor_x, int32_t actor_y, int *px, int *py)
{
    int tx = (int)actor_x - (CAMERA_W / CAMERA_TILE) / 2;
    int ty = (int)actor_y - (CAMERA_H / CAMERA_TILE) / 2;
    tx = tx < 0 ? 0 : tx;
    ty = ty < 0 ? 0 : ty;
    tx = tx > CAMERA_MAP - CAMERA_W / CAMERA_TILE
             ? CAMERA_MAP - CAMERA_W / CAMERA_TILE
             : tx;
    ty = ty > CAMERA_MAP - CAMERA_H / CAMERA_TILE
             ? CAMERA_MAP - CAMERA_H / CAMERA_TILE
             : ty;
    if (px)
        *px = tx * CAMERA_TILE;
    if (py)
        *py = ty * CAMERA_TILE;
}

/* cites file 0x15874 (fn_15874: a walking actor steps one tile per key,
 * `tile + step`; the view re-clamps to the region edge afterwards). */
int combat_camera_pan_step(int *px, int *py, int dir, int32_t max_x,
                           int32_t max_y)
{
    if (!px || !py)
        return 0;
    if (dir >= 0 && dir < 8) {
        *px += combat_facing_step[dir][1] * CAMERA_TILE;
        *py += combat_facing_step[dir][0] * CAMERA_TILE;
    }
    if (*px < 0)
        *px = 0;
    if (*py < 0)
        *py = 0;
    if (*px > max_x)
        *px = (int)max_x;
    if (*py > max_y)
        *py = (int)max_y;
    return 1;
}

int combat_camera_pan_dir(int key)
{
    switch (key) {
    case 'W':
    case 'w':
    case 0x48: /* up arrow */
        return GPL_FACING_N;
    case 'D':
    case 'd':
    case 0x4D:
        return GPL_FACING_E;
    case 'S':
    case 's':
    case 0x50:
        return GPL_FACING_S;
    case 'A':
    case 'a':
    case 0x4B:
        return GPL_FACING_W;
    default:
        return -1;
    }
}

/* The view origin that puts (world_x, world_y) in the middle, clamped to
 * the region scroll range. */
void ds1_camera_follow(int32_t world_x, int32_t world_y, int *view_x,
                       int *view_y)
{
    if (!view_x || !view_y)
        return;
    *view_x = (int)world_x - CAMERA_W / 2;
    *view_y = (int)world_y - CAMERA_H / 2;
    ds1_camera_clamp(view_x, view_y);
}

int ds1_camera_key(int key, int *view_x, int *view_y)
{
    int dir = combat_camera_pan_dir(key);
    if (dir < 0 || !view_x || !view_y)
        return 0;
    *view_x += combat_facing_step[dir][1] * CAMERA_TILE;
    *view_y += combat_facing_step[dir][0] * CAMERA_TILE;
    ds1_camera_clamp(view_x, view_y);
    return 1;
}

void ds1_camera_clamp(int *view_x, int *view_y)
{
    if (!view_x || !view_y)
        return;
    if (*view_x < 0)
        *view_x = 0;
    if (*view_y < 0)
        *view_y = 0;
    if (*view_x > CAMERA_MAX_X)
        *view_x = CAMERA_MAX_X;
    if (*view_y > CAMERA_MAX_Y)
        *view_y = CAMERA_MAX_Y;
}
