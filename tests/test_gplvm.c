/* test_gplvm.c — synthetic GPL program through the interpreter.
 * Exercises: load accum, load variable, if, var arithmetic, exit. */
#include "engine/gplvm.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    engine_arena *a = engine_arena_create(1024 * 1024);
    gpl_vm *v = gpl_vm_create(a, NULL);
    /* chunk: [0] global ret placeholder, then the program at entry 1 */
    uint8_t code[] = {
        0x19,                         /* [0] global ret (unused here) */
        0x18, 0x00, 0x05,             /* 1: load accum 5 */
        0x16, 0x00, 0x0d, 0x8d, 0x0d, /* 4: accum = GFLG[13] (pre-set 1) */
        0x3e, 0x00, 0x16,             /* 9: if accum false -> 0x16 */
        0x7a, 0x82, 0x03, 0x00, 0x07, /* 12: LNUM[3] += 7 */
        0x7a, 0x82, 0x04, 0x00, 0x03, /* 17: LNUM[4] += 3 */
        0x00,                         /* 22: exit gpl */
    };
    assert(v);
    /* pre-set the flag so the if passes */
    gpl_vm_set(v, "GFLG", 13, 1);
    assert(gpl_vm_get(v, "GFLG", 13) == 1);
    assert(gpl_vm_run_code(v, code, sizeof(code), 1) == 0);
    assert(gpl_vm_get(v, "LNUM", 3) == 7);
    assert(gpl_vm_get(v, "LNUM", 4) == 3);
    /* flag untouched by the program */
    assert(gpl_vm_get(v, "GFLG", 13) == 1);
    /* the if must NOT have been taken: LNUM[5] stays 0 */
    assert(gpl_vm_get(v, "LNUM", 5) == 0);
    engine_arena_destroy(a);
    printf("test_gplvm: OK\n");
    return 0;
}
