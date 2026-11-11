/* test_arena.c — minimal assert-style checks for the arena allocator. */
#include "engine/arena.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    engine_arena *a = engine_arena_create(1024);
    char *p1, *p2;
    assert(a);
    assert(engine_arena_used(a) == 0);

    p1 = (char *)engine_arena_alloc(a, 8, 1);
    assert(p1);
    memset(p1, 0xAB, 8);

    p2 = (char *)engine_arena_alloc(a, 16, 16);
    assert(p2);
    assert(((uintptr_t)p2 % 16) == 0); /* 16-byte alignment honored */
    assert((size_t)(p2 - p1) >= 8);
    assert(engine_arena_highwater(a) > 0);

    /* exhaustion returns NULL, arena stays consistent */
    assert(engine_arena_alloc(a, 4096, 1) == NULL);
    assert(engine_arena_alloc(a, 4, 16) != NULL);

    /* reset rewinds and debug builds poison */
    engine_arena_reset(a);
    assert(engine_arena_used(a) == 0);
    p1 = (char *)engine_arena_alloc(a, 8, 1);
    assert(p1);
    memset(p1, 0x11, 8);

    engine_arena_destroy(a);
    printf("test_arena: OK\n");
    return 0;
}
