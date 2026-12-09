/* engine/arena.h — bump arenas: game-state + frame scratch.
 * No per-object free; memory is owned by lifetime. C99. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_ARENA_H
#define ENGINE_ARENA_H

#include <stddef.h>

typedef struct engine_arena engine_arena;

/* Create an arena of `bytes` usable space (backed by one engine_malloc). */
engine_arena *engine_arena_create(size_t bytes);
/* Allocate `sz` bytes, aligned to `align` (must be a power of two, <= 16). */
void *engine_arena_alloc(engine_arena *a, size_t sz, size_t align);
/* Rewind the bump pointer; O(1). Debug builds poison the released span. */
void engine_arena_reset(engine_arena *a);
/* Free the whole arena. */
void engine_arena_destroy(engine_arena *a);
/* Peak bytes ever allocated from this arena. */
size_t engine_arena_highwater(const engine_arena *a);
/* Bytes currently in use. */
size_t engine_arena_used(const engine_arena *a);

#endif
