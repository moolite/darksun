/* engine/camera.h — the view origin the scene is drawn from.
 *
 * The camera is one pair of pixel coordinates: `view_x/view_y` is the world
 * pixel drawn at the frame's top-left corner. Per-tile scaling makes the
 * step one tile, and the region clamp keeps the view inside the 0x20 x
 * 0x20 tile map the original scrolls over. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_CAMERA_H
#define ENGINE_CAMERA_H

#include <stdint.h>

#define CAMERA_TILE 16
#define CAMERA_W 320
#define CAMERA_H 200
/* the original's scroll map is 0x20 x 0x20 tiles (file 0x160C2, fn_160c2) */
#define CAMERA_MAP 0x20
#define CAMERA_MAX_X (CAMERA_MAP * CAMERA_TILE - CAMERA_W)
#define CAMERA_MAX_Y (CAMERA_MAP * CAMERA_TILE - CAMERA_H)

/* Centre the view on a world pixel, clamped to the region. */
void ds1_camera_follow(int32_t world_x, int32_t world_y, int *view_x,
                       int *view_y);
/* Pan one tile for an arrow key; returns 1 when the key panned. */
int ds1_camera_key(int key, int *view_x, int *view_y);
void ds1_camera_clamp(int *view_x, int *view_y);

#endif
