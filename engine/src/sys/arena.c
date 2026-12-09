/* arena.c — bump allocator. Two instances live in the app: game state and
 * frame scratch. Amiga-friendly: one contiguous block per arena. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/arena.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct engine_arena {
    char *base;
    char *cur;
    char *end;
    size_t high;
};

engine_arena *engine_arena_create(size_t bytes)
{
    engine_arena *a = (engine_arena *)malloc(sizeof(*a) + bytes);
    if (!a)
        return NULL;
    a->base = (char *)(a + 1);
    a->cur = a->base;
    a->end = a->base + bytes;
    a->high = 0;
    return a;
}

void *engine_arena_alloc(engine_arena *a, size_t sz, size_t align)
{
    uintptr_t p, aligned;
    if (align == 0 || (align & (align - 1)) != 0 || align > 16)
        return NULL; /* alignment must be a power of two <= 16 */
    p = (uintptr_t)a->cur;
    aligned = (p + (align - 1)) & ~(uintptr_t)(align - 1);
    if (aligned + sz > (uintptr_t)a->end)
        return NULL; /* arena exhausted: caller decides (fatal for game) */
    a->cur = (char *)(aligned + sz);
    if ((size_t)(a->cur - a->base) > a->high)
        a->high = (size_t)(a->cur - a->base);
    return (void *)aligned;
}

void engine_arena_reset(engine_arena *a)
{
#if !defined(NDEBUG)
    /* poison so stale pointers reveal themselves as 0xDE bytes */
    memset(a->base, 0xDE, (size_t)(a->cur - a->base));
#endif
    a->cur = a->base;
}

void engine_arena_destroy(engine_arena *a)
{
    free(a);
}

size_t engine_arena_highwater(const engine_arena *a)
{
    return a->high;
}

size_t engine_arena_used(const engine_arena *a)
{
    return (size_t)(a->cur - a->base);
}
