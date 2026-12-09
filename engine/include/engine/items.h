/* engine/items.h — DS1 item instances, the save handle table and the
 * GPLDATA base-stat/name tables.
 *
 * Three layers (wiki/formats/objects.md, wiki/formats/saves.md):
 *
 *   SAVE/3  524 x 3 B { u8 type, u16 index }. The combat record's
 *           +8/+10/+12 are *handles* into this table (9999 = none), not
 *           indices into an item array. type 1 points at SAVE/7, type 2 at
 *           a 58-byte combat record, type 3 at an IT1R row, 0 = free.
 *   SAVE/7  400 x 21 B item instances. `next` is a raw index into this
 *           pool (sibling in the same chain), `contents` is a handle to the
 *           first item inside a container.
 *   IT1R    115 x 20 B base stats (dice/sides/weight/AC/legal class...).
 *   NAME    322 x 25 B display names; the instance's name_idx selects one.
 *
 * IT1R and NAME are independent tables: a name pairs with a handful of stat
 * rows ("Long Sword" -> IT1R 45/63/81). The instance's icon is a cache of
 * OJFF[id].bmp_id (SEGOBJEX.GFF), so a loader may derive it instead.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_ITEMS_H
#define ENGINE_ITEMS_H

#include <stddef.h>
#include <stdint.h>

#include "engine/gff.h"

#define DS1_ITEM_RECORD_SIZE 21
#define DS1_ITEM_POOL_MAX 400
#define DS1_ITEM1R_RECORD_SIZE 20
#define DS1_ITEM1R_MAX 115
#define DS1_HANDLE_MAX 524
#define DS1_HANDLE_NONE 9999
#define DS1_NAME_RECORD_SIZE 25
#define DS1_NAME_MAX 322
#define DS1_ITEM_NAME_LEN 25

/* Longest chain we will walk (the live pack fills 12 slots; 32 is slack
 * against a corrupt `next` that would otherwise loop). */
#define DS1_ITEM_CHAIN_MAX 32

/* DARKRUN.GFF SAVE chunk ids. */
#define DS1_CHUNK_HANDLES 3
#define DS1_CHUNK_COMBAT 5
#define DS1_CHUNK_ITEMS 7

/* Handle type byte (SAVE/3). */
enum {
    DS1_OBJ_FREE = 0,
    DS1_OBJ_ITEM = 1,
    DS1_OBJ_COMBAT = 2,
    DS1_OBJ_ITEM1R = 3
};

/* Combat record item-slot offsets: worn items, readied weapons (in the
 * order the character sheet lists them), backpack. */
#define DS1_COMBAT_WORN 8
#define DS1_COMBAT_WEAPONS 10
#define DS1_COMBAT_PACK 12

/* Instance `slot` byte. 0..13 are the worn slots, 14..25 the 12 backpack
 * slots, 255 = not carried (loose in the world / inside a container). */
enum {
    DS1_SLOT_ARM = 0,
    DS1_SLOT_AMMO = 1,
    DS1_SLOT_MISSILE = 2,
    DS1_SLOT_HAND0 = 3,
    DS1_SLOT_FINGER0 = 4,
    DS1_SLOT_WAIST = 5,
    DS1_SLOT_LEGS = 6,
    DS1_SLOT_HEAD = 7,
    DS1_SLOT_NECK = 8,
    DS1_SLOT_CHEST = 9,
    DS1_SLOT_HAND1 = 10,
    DS1_SLOT_FINGER1 = 11,
    DS1_SLOT_CLOAK = 12,
    DS1_SLOT_FOOT = 13,
    DS1_SLOT_PACK0 = 14,
    DS1_SLOT_PACK_LAST = 25,
    DS1_SLOT_NONE = 255
};

typedef struct ds1_item {
    int16_t id;         /* negated OJFF id; 0 = empty pool slot */
    uint16_t quantity;
    int16_t next;       /* pool index of the next sibling, 9999 = end */
    uint16_t value;
    int16_t contents;   /* handle of the first item inside, 9999 = none */
    int16_t item_index; /* IT1R row */
    int16_t icon;       /* cached OJFF bmp id (OBJBMP), 0 = not cached */
    uint8_t charges;
    uint8_t quantity_mirror;
    uint8_t special;    /* authored class byte 1..6, semantics partial */
    uint8_t slot;       /* DS1_SLOT_* */
    uint8_t name_idx;   /* NAME row */
    int8_t bonus;       /* 39 on bags, 1 on some magic items */
    uint8_t enchant;    /* +N appended to the display name */
} ds1_item;

typedef struct ds1_item1r {
    /* Struct offsets 0..19 ARE the IT1R record bytes (ds1_item1r_parse
     * reads rec[N] at +N; rec[7] is a gap the parser skips). The C field
     * names follow the parser's rec[] map where one exists; bytes the
     * parser does not name are kept only to preserve the offsets.
     *   +0  class_bits   (u16: 1 melee, 2 missile, 4 shield, 8 ammo,
     *                     0x10 thrown - byte 0 is the low byte)
     *   +2  damage_type  (u16: 8 blunt, 0x10 slash, 0x20 pierce)
     *   +4  weight       (u16, tenths of a pound)
     *   +6  breakage     (rec[6], never read by the DS1 engine)
     *   +7  reserved     (rec[7]: the parser reads no field here)
     *   +8  material     (rec[8])
     *   +9  placement    (rec[9])
     *   +10 range        (rec[10])
     *   +11 attacks      (rec[11])
     *   +12 sides        (rec[12])
     *   +13 dice         (rec[13])
     *   +14 bonus        (rec[14], signed)
     *   +15 flags        (rec[15]: 0x02 missile, 0x40 two-handed, 0x80 armor)
     *   +16 legal_class  (u16)
     *   +18 base_ac      (rec[18], signed)
     * fn_79bf9's 0x79c7d (file 0x7487d) tests bit 4 of a word inside a
     * record its CALLER builds; that word IS this class word (fn_78c1a
     * 0x78d38 resolves the readied weapon into the record), so a bit-4 in
     * byte +0 here subtracts 2 (see combat.c roll_damage). */
    uint16_t class_bits;
    uint16_t damage_type;
    uint16_t weight;
    uint8_t breakage;     /* +6 */
    uint8_t reserved;     /* +7 (gap in the parser's map) */
    uint8_t material;     /* +8 */
    uint8_t placement;    /* +9 */
    uint8_t range;        /* +10 */
    uint8_t attacks;      /* +11 */
    uint8_t sides;        /* +12 */
    uint8_t dice;         /* +13 */
    int8_t bonus;         /* +14 */
    uint8_t flags;        /* +15 */
    uint8_t swing_flags;  /* shadow of flags, kept for existing callers */
    uint16_t legal_class; /* +16 */
    int8_t base_ac;       /* +18 */
} ds1_item1r;

typedef struct ds1_handle {
    uint8_t type; /* DS1_OBJ_* */
    uint16_t index;
} ds1_handle;

/* A resolved chain: indices into ds1_items.items, in chain order. */
typedef struct ds1_item_chain {
    int count;
    int index[DS1_ITEM_CHAIN_MAX];
} ds1_item_chain;

enum {
    DS1_CHAIN_WORN = 0,
    DS1_CHAIN_WEAPONS = 1,
    DS1_CHAIN_PACK = 2,
    DS1_CHAIN_COUNT = 3
};

typedef struct ds1_items {
    ds1_item item[DS1_ITEM_POOL_MAX];
    int nitems;
    ds1_handle handle[DS1_HANDLE_MAX];
    int nhandles;
    ds1_item1r it1r[DS1_ITEM1R_MAX];
    int nit1r;
    char name[DS1_NAME_MAX][DS1_ITEM_NAME_LEN];
    int nnames;
    int loaded_save;
    int loaded_tables;
} ds1_items;

/* Decode one 21-byte instance. Returns 1 for a live record, 0 for an empty
 * slot (id 0), -1 on bad arguments. */
int ds1_item_parse(const uint8_t *rec, size_t len, ds1_item *out);

/* Decode one 20-byte IT1R record. Returns 1, or -1 on bad arguments. */
int ds1_item1r_parse(const uint8_t *rec, size_t len, ds1_item1r *out);

/* Load SAVE/3 + SAVE/7 from a DARKRUN.GFF or SAVE0N.SAV. Returns 1 when
 * both blocks were found, 0 when the file has no item blocks (the
 * placeholder written before the first save), -1 on bad arguments. */
int ds1_items_load_save(gff_file *darkrun, ds1_items *out);

/* Load IT1R id 1 + NAME id 1 from GPLDATA.GFF. Returns 1, 0 when the tables
 * are missing, -1 on bad arguments. */
int ds1_items_load_tables(gff_file *gpldata, ds1_items *out);

/* Convenience: both of the above. `gpldata` may be NULL (stats/names left
 * empty; chains still resolve). Returns the number of layers loaded (0..2),
 * -1 on bad arguments. */
int ds1_items_load(gff_file *darkrun, gff_file *gpldata, ds1_items *out);

/* Resolve a handle to its item. Returns NULL for 9999, free slots, handles
 * of other types and drained slots. */
const ds1_item *ds1_items_resolve(const ds1_items *it, int handle);

/* Handle type/index without resolving the record (for type 2/3 callers). */
int ds1_items_target(const ds1_items *it, int handle, uint8_t *type,
                     int *index);

/* Walk a chain starting at `handle` through each item's `next`. Returns the
 * number of items written (0 for 9999 / a non-item handle). */
int ds1_items_chain(const ds1_items *it, int handle, ds1_item_chain *out);

/* Walk a container's contents (the item's `contents` handle). */
int ds1_items_container(const ds1_items *it, const ds1_item *container,
                        ds1_item_chain *out);

/* The three inventory chains of a 58-byte combat record. Returns the number
 * of non-empty chains. */
int ds1_party_inventory(const ds1_items *it, const uint8_t *combat,
                        ds1_item_chain out[DS1_CHAIN_COUNT]);

/* Remove pool item `index` from one of a combat record's chains (0 worn,
 * 1 weapons, 2 pack): the predecessor's `next` (or the record's handle) is
 * relinked, and the item is marked loose. Returns 1 when it was removed. */
int ds1_items_unlink(ds1_items *it, uint8_t *combat, int chain, int index);

/* Display name of an item ("" when unavailable). */
const char *ds1_items_name(const ds1_items *it, const ds1_item *item);

/* Base stats of an item (NULL when unavailable). */
const ds1_item1r *ds1_items_stats(const ds1_items *it, const ds1_item *item);

/* Summed IT1R base AC of the worn chain (positive values subtract from AC). */
int ds1_items_worn_ac(const ds1_items *it, int worn_handle);

/* Character-sheet AC: the combat record's base AC (+26) minus the worn
 * chain's base AC. Verified against the live sheet (Gerakis 9 - 1 = 8). */
int ds1_party_ac(const ds1_items *it, const uint8_t *combat);

/* Material modifier fn_5eba9 (overlay 10, file 0x5eba9-0x5ec13):
 *   A = handle/index of the item instance (SAVE/7 slot, stride 21),
 *   B = IT1R row (stride 20).
 * Returns 0 for the sentinels (unsigned A or B >= 0x270f), for a material
 * with bit 0x80 set, for a non-zero instance enchant (+0x14), and for a
 * material low nibble above 3; otherwise the nibble selects -2 (0), -1 (1),
 * 0 (2, 3). The value is a signed adjustment; the callers in the original
 * add it to the damage base and to the environment AC (see
 * tests/test_itemmod.c for the byte offsets). */
int ds1_item_material_mod(const ds1_items *it, int a, int b);

#endif
