/* dstrig.c — trigger lister/dispatcher for a region's MAS master script.
 *
 * Usage: dstrig DATADIR [-r REGION_HEX] [--list] [--count]
 *                       [--enter X,Y] [--object N --event NAME]
 *
 * Registers GPLDATA's MAS/<region> on a VM and reports what the engine would
 * do: list every trigger, count them, find the area trigger for a tile, or
 * the entity trigger for an object and event (attack, look, pickup, use,
 * talk, noorders, usewith).
 */
#include "engine/engine.h"
#include "engine/gff.h"
#include "engine/gpl.h"
#include "engine/gplvm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct {
    const char *name;
    unsigned kind;
} EVENTS[] = {
    {"attack", 0x65},   {"look", 0x66},      {"pickup", 0x6C},
    {"use", 0x6D},      {"talk", 0x6E},      {"noorders", 0x6F},
    {"usewith", 0x70},
};

static unsigned event_kind(const char *name)
{
    size_t i;
    for (i = 0; i < sizeof(EVENTS) / sizeof(EVENTS[0]); i++)
        if (strcmp(EVENTS[i].name, name) == 0)
            return EVENTS[i].kind;
    return 0;
}

static void print_trigger(const gpl_trigger *t)
{
    printf("kind=%02x object=%-7d area=(%d,%d %dx%d) chunk=%d entry=%zu "
           "aux=%d\n",
           t->kind, (int)t->object, t->x, t->y, t->w, t->h, (int)t->chunk,
           t->entry, (int)t->aux);
}

int main(int argc, char **argv)
{
    const char *datadir = NULL;
    int region = 2, list = 0, count = 0, have_enter = 0, ex = 0, ey = 0;
    int have_object = 0, i, n;
    int32_t object = 0;
    unsigned kind = 0;
    const char *event = NULL;
    char path[512];
    engine_arena *arena;
    gff_file *f;
    const gff_chunk *mas;
    gpl_vm *vm;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-r") == 0 && i + 1 < argc)
            region = (int)strtol(argv[++i], NULL, 16);
        else if (strcmp(argv[i], "--list") == 0)
            list = 1;
        else if (strcmp(argv[i], "--count") == 0)
            count = 1;
        else if (strcmp(argv[i], "--enter") == 0 && i + 1 < argc)
            have_enter = sscanf(argv[++i], "%d,%d", &ex, &ey) == 2;
        else if (strcmp(argv[i], "--object") == 0 && i + 1 < argc) {
            object = (int32_t)strtol(argv[++i], NULL, 0);
            have_object = 1;
        } else if (strcmp(argv[i], "--event") == 0 && i + 1 < argc)
            event = argv[++i];
        else if (argv[i][0] != '-')
            datadir = argv[i];
        else {
            fprintf(stderr, "dstrig: unknown option %s\n", argv[i]);
            return 2;
        }
    }
    if (!datadir) {
        fprintf(stderr, "usage: dstrig DATADIR [-r HEX] [--list] [--count] "
                        "[--enter X,Y] [--object N --event NAME]\n");
        return 2;
    }

    snprintf(path, sizeof(path), "%s/GPLDATA.GFF", datadir);
    arena = engine_arena_create(64 * 1024 * 1024);
    if (!arena)
        return 2;
    f = gff_open(arena, path);
    if (!f || gff_index_chunks(f) < 0) {
        fprintf(stderr, "dstrig: cannot read %s\n", path);
        return 2;
    }
    vm = gpl_vm_create(arena, f);
    if (!vm)
        return 2;
    mas = gff_find(f, "MAS ", region);
    if (!mas) {
        fprintf(stderr, "dstrig: region %d has no MAS block\n", region);
        return 3;
    }
    n = gpl_vm_register_triggers(vm, gff_file_bytes(f) + mas->location,
                                 mas->length, region);
    if (n < 0) {
        fprintf(stderr, "dstrig: MAS/%d malformed\n", region);
        return 2;
    }

    if (event) {
        kind = event_kind(event);
        if (!kind) {
            fprintf(stderr, "dstrig: unknown event '%s'\n", event);
            return 2;
        }
    }

    if (count) {
        printf("region %d: %d triggers\n", region, n);
        return 0;
    }
    if (list) {
        printf("region %d: %d triggers\n", region, n);
        for (i = 0; i < n; i++)
            print_trigger(gpl_vm_trigger_at(vm, i));
        return 0;
    }
    if (have_enter) {
        static const unsigned kinds[] = {0x68, 0x69, 0x6A, 0x6B};
        size_t k;
        for (k = 0; k < sizeof(kinds) / sizeof(kinds[0]); k++) {
            const gpl_trigger *t =
                gpl_vm_find_area_trigger(vm, kinds[k], ex, ey);
            if (t) {
                printf("enter (%d,%d): ", ex, ey);
                print_trigger(t);
                return 0;
            }
        }
        printf("enter (%d,%d): none\n", ex, ey);
        return 0;
    }
    if (have_object) {
        const gpl_trigger *t;
        if (!event) {
            fprintf(stderr, "dstrig: --object needs --event\n");
            return 2;
        }
        t = gpl_vm_find_object_trigger(vm, kind, object);
        if (t) {
            printf("%s %d: ", event, (int)object);
            print_trigger(t);
        } else {
            printf("%s %d: none\n", event, (int)object);
        }
        return 0;
    }

    fprintf(stderr, "dstrig: nothing to do (use --list/--count/--enter/"
                    "--object)\n");
    return 2;
}
