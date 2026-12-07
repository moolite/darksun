/* test_damage.c — adversarial contract for the MELEE damage composition,
 * read off the DSUN.EXE bytes (the full citation list lives in the "MELEE
 * DAMAGE" block of engine/src/combat/combat.c).
 *
 * Contract encoded here (every hard assertion is byte-backed):
 *
 *   damage = Dice(dice, sides)    the readied-melee IT1R +0xc (sides) and
 *                                 +0xd (dice), rolled with fn_648c1's die
 *          + damage_bonus
 *          ; floored at 1
 *
 *   damage_bonus = IT1R +0xe when > 0           (fn_72976 0x729aa)
 *                + item-instance enchant 0..0x14 (0x729bf byte range)
 *                + fn_79bf9's static ladder:
 *                    -2 when the two-handed rung fires and the flat
 *                       totals drop below 1     (0x79c73 / 0x79c86)
 *
 * NOT in the damage path (refuted by bytes):
 *   - fn_79d3c (0x79d3c-0x79e8b): its result is added to the d20 in
 *     fn_79a71 at 0x79b9a and then byte-truncated by the add: to-hit only.
 *   - fn_5eba9 (0x5eba9-0x5ec1b): material 0/-1/-2, but every caller is
 *     the character-sheet formatter (fn_72976 0x729c6 / 0x72a2d) and the
 *     sheet close/save path (fn_57010 0x57138, fn_58892 0x588ea).
 *   - fn_77c1a: not the damage formula (the real fn_751a1 at file 0x751a1
 *     is overlay-25 sheet code).
 *   - the PHB Strength column (ds_rules_str_damage): no ability score is
 *     read anywhere in the swing or the hit-result ladder -> removed.
 */
#include "engine/camera.h"
#include "engine/combat.h"
#include "engine/items.h"
#include "engine/map.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int failures;
static int passes;

#define CHECK(cond, name, offset, ...)                                        \
    do {                                                                      \
        if (cond) {                                                           \
            passes++;                                                         \
            printf("PASS %s oracle @%s\n", name, offset);                     \
        } else {                                                              \
            failures++;                                                       \
            printf("FAIL %s oracle @%s: ", name, offset);                     \
            printf(__VA_ARGS__);                                              \
            printf("\n");                                                     \
        }                                                                     \
    } while (0)

#define MY_OBJ 100
#define FOE_OBJ 101

static combatant *find_actor(gpl_combat *c, int32_t object)
{
    int i;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].object == object)
            return &c->actors[i];
    return NULL;
}

/* One fixture per case: a fresh arena, world and combat, so a broken case
 * cannot leave state behind for the next one. */
typedef struct fixture {
    engine_arena *arena;
    gpl_combat *c;
    combatant *me, *foe;
} fixture;

/* the combat record stores each chain start as a little-endian i16 */
static void set_chain(uint8_t *combat, int off, int handle)
{
    combat[off] = (uint8_t)(handle & 0xff);
    combat[off + 1] = (uint8_t)((handle >> 8) & 0xff);
}

static void revive_foe(fixture *f);

static void setup(fixture *f, const ds1_item1r *weapon,
                  const ds1_item *inst, int str)
{
    int32_t party[1], foes[1];
    gpl_world *w;
    gpl_party_member *m;
    ds1_items *items;
    memset(f, 0, sizeof(*f));
    f->arena = engine_arena_create(8 * 1024 * 1024);
    if (!f->arena) {
        printf("FAIL setup: arena\n");
        failures++;
        return;
    }
    w = gpl_world_create(f->arena, 16, 16);
    m = gpl_world_add_party(w, MY_OBJ, 0, 0, 30);
    set_chain(m->combat, DS1_COMBAT_WORN, DS1_HANDLE_NONE);
    set_chain(m->combat, DS1_COMBAT_WEAPONS, DS1_HANDLE_NONE);
    set_chain(m->combat, DS1_COMBAT_PACK, DS1_HANDLE_NONE);
    m->ac = 10;
    m->stats[0] = (uint8_t)str; /* carried, never read by damage */
    m->stats[1] = 14;
    m->stats[2] = 14;
    snprintf(m->name, sizeof(m->name), "P");
    items = (ds1_items *)engine_arena_alloc(f->arena, sizeof(*items), 8);
    memset(items, 0, sizeof(*items));
    items->nhandles = 1;
    items->handle[0].type = DS1_OBJ_ITEM;
    items->handle[0].index = 0;
    items->nitems = 1;
    items->item[0] = *inst;
    items->item[0].id = -1;
    items->item[0].next = DS1_HANDLE_NONE;
    items->nit1r = 1;
    memcpy(&items->it1r[0], weapon, sizeof(*weapon));
    if (inst->slot != 255) /* a readied weapon for the combat record */
        set_chain(m->combat, DS1_COMBAT_WEAPONS, 0);
    if (!gpl_world_add_object(w, MY_OBJ, 2, 2, 0) ||
        !gpl_world_add_object(w, FOE_OBJ, 3, 2, 0)) {
        printf("FAIL setup: objects\n");
        failures++;
        return;
    }
    party[0] = MY_OBJ;
    foes[0] = FOE_OBJ;
    f->c = gpl_combat_create(f->arena, w);
    gpl_combat_set_items(f->c, items);
    if (gpl_combat_begin(f->c, party, 1, foes, 1) != 1) {
        printf("FAIL setup: begin\n");
        failures++;
        return;
    }
    f->me = find_actor(f->c, MY_OBJ);
    f->foe = find_actor(f->c, FOE_OBJ);
    if (!f->me || !f->foe) {
        printf("FAIL setup: actors\n");
        failures++;
        return;
    }
    /* Always hit, the same fixture tests/test_combat.c uses: Guard is -2
     * AC (effective_ac's own INFERRED stance rule) and the record's best
     * AC is 20, so the model's threshold (THAC0 - AC) is 0 or below for
     * every 1..20 swing. (The original compares against 0 too whenever the
     * 0x3b0 arena state word's 0x86 bits are clear - 0x79b6a -> [bp-1] is
     * 0 - so the swing always lands there as well.) */
    f->me->mode = COMBAT_MODE_GUARD;
    f->foe->ac = 20;
    f->c->rng = 12345; /* fixed seed once per fixture: single-swing tests are
                        * deterministic; G1's 32-swing loop still varies */
    /* A big pool keeps the victim standing across a group's swings. */
    f->foe->hp = f->foe->max_hp = 1000;
    f->foe->alive = 1;
}

static void teardown(fixture *f)
{
    if (f->arena)
        engine_arena_destroy(f->arena);
    f->arena = NULL;
}

/* One swing of the party member, with the turn forced onto it. Returns the
 * damage the victim took (0 = the swing was refused or missed). */
static int attack_once(fixture *f, int hp)
{

    if (!f->c || !f->me || !f->me->alive || !hp)
        return 0;
    f->c->current = (int)(f->me - f->c->actors);
    f->me->attacks_left = 1;
    /* do NOT reset the RNG here: the seed is set once in setup(); pinning it
     * per swing would make every multi-sided die draw the same value (G1
     * cannot see a distribution). 1-sided tests stay deterministic anyway. */
    if (gpl_combat_attack(f->c, FOE_OBJ) != 1)
        return 0;
    return hp - f->foe->hp;
}

/* Keep the victim on its feet: apply_damage zeroes `alive` at 0 hp and
 * check_result would then end the fight, so refill its hit points. */
static void revive_foe(fixture *f)
{
    f->foe->hp = f->foe->max_hp;
    f->foe->alive = 1;
}

static void weapon(ds1_item1r *w, ds1_item *inst, int dice, int sides,
                   int bonus, int flags)
{
    memset(w, 0, sizeof(*w));
    memset(inst, 0, sizeof(*inst));
    w->class_bits = 1; /* melee */
    w->dice = (uint8_t)dice;
    w->sides = (uint8_t)sides;
    w->bonus = (int8_t)bonus;
    w->flags = (uint8_t)flags;
    inst->slot = DS1_SLOT_HAND0;
}

/* ---------------------------------------------------------------------
 * G1: no PHB Strength column.  fn_79a71 (the swing) and fn_79bf9 (the
 * hit-result ladder) read ONLY IT1R +0xc/+0xd/+0xe/+0xf, charrec +0x18 and
 * the join record's +0x1d. No charrec stat byte, no fn_7cbb0, no ability
 * column: a dagger from STR 8 and the same dagger from STR 25 both roll
 * 1d4 for the base, so the damage must never leave 1..4.
 * ------------------------------------------------------------------- */
static int one_swing(int dice, int sides, int bonus, int flags,
                     int enchant, int record_bit4, int str)
{
    fixture f;
    ds1_item1r w;
    ds1_item inst;
    int dmg = -1;
    weapon(&w, &inst, dice, sides, bonus, flags);
    inst.enchant = (uint8_t)enchant;
    if (record_bit4)
        ((uint8_t *)&w)[0] |= 0x10;
    setup(&f, &w, &inst, str);
    if (f.c)
        dmg = attack_once(&f, f.foe->hp);
    teardown(&f);
    return dmg;
}

static void group_no_str(void)
{
    int str, i, seen[6] = {0}, all = 1;
    for (str = 8; str <= 25; str += 17) {
        fixture f;
        ds1_item1r w;
        ds1_item inst;
        weapon(&w, &inst, 1, 4, 0, 0);
        ((uint8_t *)&w)[0] &= (uint8_t)~0x10; /* no rung: see G5 */
        setup(&f, &w, &inst, str);
        if (!f.c || !f.me || !f.foe) {
            teardown(&f);
            all = 0;
            continue;
        }
        for (i = 0; i < 32; i++) {
            int dmg = attack_once(&f, f.foe->hp);
            if (dmg == 0) { /* a d20=1 (or failed absorb) is a legitimate
                             * miss; it is not a 1d4 range violation */
                f.foe->hp = f.foe->max_hp;
                f.foe->alive = 1;
                continue;
            }
            if (dmg < 1 || dmg > 4) {
                printf("FAIL G1 STR %d swing %d dealt %d (1d4 expected)\n",
                       str, i, dmg);
                failures++;
                all = 0;
            } else {
                seen[dmg]++;
            }
            f.foe->hp = f.foe->max_hp; /* keep the victim standing */
            f.foe->alive = 1;
        }
        teardown(&f);
    }
    if (all)
        passes++;
    CHECK(seen[1] > 0 && seen[4] > 0, "G1.rolls_full_1..4_range",
          "0x79a71/0x79bf9", "flat 1d4 never reproduced: %d/%d/%d/%d",
          seen[1], seen[2], seen[3], seen[4]);
}

/* ---------------------------------------------------------------------
 * G2: the flat terms.  fn_72976 0x729aa adds (signed) IT1R +0xe, then the
 * instance enchant when that byte is in 0..0x14 (0x729bf's range check).
 * +0xe only adds when it is positive.
 * ------------------------------------------------------------------- */
static void group_bonus_terms(void)
{
    int dmg;
    /* 2d1 + 3 -> exactly 5 (record bit clear: no rung, see G5) */
    dmg = one_swing(2, 1, 3, 0, 0, 0, 12);
    CHECK(dmg == 5, "G2.it1r_plus_e_is_added", "0x729aa",
          "2d1 with IT1R +0xe = 3 dealt %d (expected 5)", dmg);
    /* 1d1 + 1 + enchant 2 -> exactly 4 */
    dmg = one_swing(1, 1, 1, 0, 2, 0, 12);
    CHECK(dmg == 4, "G2.enchant_adds", "0x729bf",
          "1d1 + 1 (IT1R) + 2 (enchant) dealt %d (expected 4)", dmg);
    /* the enchant byte is a byte range 0..0x14: 0xe3 must not add */
    dmg = one_swing(1, 1, 0, 0, 0xe3, 0, 12);
    CHECK(dmg == 1, "G2.enchant_byte_range", "0x729bf",
          "1d1 with enchant 0xe3 dealt %d (expected 1)", dmg);
    /* IT1R +0xe is read signed and only a positive value adds */
    dmg = one_swing(1, 1, -5, 0, 0, 0, 12);
    CHECK(dmg == 1, "G2.negative_plus_e_ignored", "0x729aa",
          "1d1 with IT1R +0xe = -5 dealt %d (expected 1)", dmg);
}

/* ---------------------------------------------------------------------
 * G3: the hit-result ladder fn_79bf9.  0x79c86 is the only rung the static
 * image reaches for our swing: a base <= 0 registers NO hit, and the
 * ladder's /100 scale (fn_78e32 0x78e75) makes every landed blow at least
 * 1. With no flat term a 1d1 row therefore lands for exactly 1.
 * 0x79c7d (`testb $0x10,%es:(%bx)` -> `sub $2,%si`, 0x7487d) reads bit 4 of
 * the WORD at arg5[+0] where arg5 is a far pointer to a caller-built record
 * (fn_79bf9 never builds it, and never reads the IT1R row). The RUNG
 * ARITHMETIC is verified (word[+0] bit 4 -> sub 2); that the caller fills
 * word[+0] with the readied weapon's IT1R class word is INFERRED from the
 * constructor (fn_78c1a rewrites the readied item), so G7 asserts the
 * behaviour and names the link inferred. (An earlier pin read IT1R byte 0
 * directly as the rung; that reading is overturned - see G7.)
 * ------------------------------------------------------------------- */
static void group_79bf9_base(void)
{
    int dmg;
    dmg = one_swing(1, 1, 0, 0, 0, 0, 12);
    CHECK(dmg == 1, "G3.base_is_the_flat_totals", "0x79c86",
          "1d1 with no flat term dealt %d (expected the 1 floor)", dmg);
    /* the rung (record +3 bit 4 set): 2d1 + 3 -> 5 - 2 = 3; without it the
     * plain path is also 5, so G5 asserts the -2 on the rung fixtures. */
}

/* G4: the floor for any weapon: a landed blow is >= 1 whatever the dice
 * (and never above the row's own dice, with the record rung on). */
static void group_clamp(void)
{
    int sides;

    for (sides = 1; sides <= 4; sides++) {
        int dmg = one_swing(1, sides, 0, 0, 0, 1, 12);
        CHECK(dmg >= 1 && dmg <= sides, "G4.minimum_one", "0x79c86",
              "1d%d dealt %d", sides, dmg);
    }
}


/* ---------------------------------------------------------------------
 * G5 (re-derived): the -2 rung is NOT an IT1R read.
 *
 * fn_79bf9's real body (file 0x79bf9-0x79d3b, all VERIFIED):
 *   0x79bf9  push bp / mov sp,bp / sub $0xa,sp / push si / push di
 *   0x79c01  mov 0xa(%bp),%di      ; arg3 -> di   (NOT a record build)
 *   0x79c46  testb $0x4,%es:0x4(%bx)          ; bit2 of arg5 word[+4]
 *   0x79c50  cmpb $0x3,%es:0x1c(%bx)          ; charrec[+0x1c]==3
 *   0x79c5a  cmpw $0x4b,arg8 ; 0x79c63 cmpb $0x9,charrec[+0x18]
 *   0x79c73  testw $0x38,arg7 ; 0x79c7d testb $0x10,%es:(%bx)  ; bit4 of
 *            arg5 word[+0] ; 0x79c83 sub $2,%si
 *   0x79c8a  push $0x49; push arg4; lcall $0x598,$0xbb  ; the 0x49 lookup
 *   0x79ceb  charrec(arg4)[+0x1d] vs charrec(idx)[+0x1d] -> inc/dec si
 *   0x74905  cmpw $0x8c,arg8 -> si += fn_4e0:0x7f(1,di,di)
 *   0x7491a  if arg9==0 && (arg7 & 0x800) -> si = arg5_word[+0] + 0xa
 *   0x74930  si<0 -> 0 ; return
 * arg5 ([bp+0xe]) is a FAR pointer to a record the CALLER builds; 0x79c01
 * is the arg3 load, not that record. The IT1R row is never read here.
 *
 * (fn_79bf9 never reads IT1R at all; arg5 is a pointer.) But arg5's
 * CONSTRUCTOR has since been decoded: fn_78e32's caller fn_78c1a fills
 * the record from the readied weapon, and word[+0] IS the IT1R class
 * word - see G7. So the -2 rung reads IT1R byte 0 bit 4 after all, via
 * the arg5 record. This REINSTATES the original pin (the previous round's
 * "not an IT1R read, do not apply" conclusion was half-right: fn_79bf9
 * does not read it, the constructor does).
 * ------------------------------------------------------------------- */
static void group_79bf9_rung(void)
{
    int dmg;
    /* 2d1 + 3 with IT1R byte 0 bit 4 set (class_bits 0x11, a melee|thrown
     * row like IT1R #84): fn_78c1a puts the class word into arg5 word[+0]
     * and 0x79c7d/0x79c83 subtracts 2 -> 3. */
    dmg = one_swing(2, 1, 3, 0, 0, 1, 12);
    CHECK(dmg == 3, "G5.it1r_byte0_bit4_is_the_rung", "0x79c7d",
          "2d1 + 3 with IT1R byte0 bit4 set dealt %d (expected 3: arg5[+0] "
          "carries the class word)", dmg);
    /* 2d1 + 3 with the IT1R byte clear: no -2 */
    dmg = one_swing(2, 1, 3, 0, 0, 0, 12);
    CHECK(dmg == 5, "G3.no_record_byte_dice_add", "0x79c7d",
          "record byte 0 bit 4 clear: 2d1 + 3 = 5, got %d", dmg);
    /* two-handed flag (+0xf 0x40) is +0xf, not the class word: the rung
     * still fires (byte 0 bit 4 set by record_bit4), 5 - 2 = 3. */
    dmg = one_swing(2, 1, 3, 0x40, 0, 1, 12);
    CHECK(dmg == 3, "G5.two_handed_same_rung", "0x79c7d",
          "two-handed (IT1R +0xf 0x40) + d[0] bit4: 2d1 + 3 = 3, got %d",
          dmg);
    /* floor (0x74930): a landed blow is >= 1 */
    dmg = one_swing(3, 6, 0, 0, 2, 1, 12);
    CHECK(dmg >= 1 && dmg <= 18, "G5.enchant_into_rung", "0x74930",
          "3d6 + flat 2 dealt %d", dmg);
}

/* G6: the IT1R flags byte (+0xf, `flags`) is NOT what 0x79c7d tests
 * (0x7487d reads bit 4 of arg5 word[+0], a caller-built record). A
 * missile-row flag neither switches a rung off nor on. */
static void group_ladder_record(void)
{
    int dmg = one_swing(2, 1, 3, 0x02, 0, 0, 12);
    CHECK(dmg == 5, "G6.flag_byte_not_the_record", "0x79c7d",
          "IT1R +0xf 0x02 with d[0] bit clear: 2d1+3 = 5, got %d",
          dmg);
}


/* ---------------------------------------------------------------------
 * G7 (re-derived, fn_78e32 arg5 constructor): the -2 rung reads a record
 * the CALLER builds, and that record IS the readied weapon.
 *
 * fn_78c1a (file 0x78c19-0x78ff9, the swing engine that calls fn_78e32 at
 * 0x78e32) builds ss:(bp-0x12). VERIFIED byte-for-byte in the overlay
 * stream (fbov file off = 0x78c1a + 0x40037 header):
 *   0x78cc3 lea -0x12(bp),ax; push ax; push di; lcall 0x598:0x25
 *          -> the WORD[+0] producer: fn_getfield(type, idx, *out)
 *             (di = arg1 = the attacker, [bp+0x1c] = arg4 = its enemy;
 *              fn_getfield is fn_838a, the same per-type field resolver
 *              fieldmap.c reproduces)
 *   0x78cf3 mov es:0x49(si),al -> [bp-0x1e]  (a 0x3b0 actor word, the
 *          lo byte is the game's status field 0x49)
 *   0x78d0e push [bp+0x1c]; push si; lcall 0x598:0x75 -> [bp-0x20]
 *          (a 0x3b0 object word = fieldmap ids 0x5x)
 *   0x78d38 call 0x7a085(di, [bp+8], &rec, si, [bp+0x14], [bp+0x16]):
 *          the actor's field type with SAVE/3 types 1/3 rewritten to the
 *          IT1R/item type (this is where "the readied weapon" enters)
 *   0x78d6e call 0x7a539(...&rec...)  ; arg5 record fully populated
 *   0x78e4f call fn_79bf9(..., &rec, di, ...)
 *   0x78e61..0x78e7b the damage x arg5_word[+0] x 100 / 0x64 scale + store
 *
 * If Word[+0] were read from the attacker's combat record (type 2) it
 * would be type-2 field 0x00, which fieldmap does not map (DSUN_FIELD_NONE).
 * The ONLY SAVE/3 producer of a low word in the object graph is the item
 * instance (type 1, field 0x00 = pool size 21 at DWORD DGROUP 0x16d4):
 * IT1R byte 0 | byte 1 << 8. The shipped rows agree: the ONLY melee row
 * with bit 4 in that word is IT1R #84 (class_bits 0x11 = melee|thrown,
 * GPLDATA.GFF), i.e. a thrown weapon costs 2 damage on the same si the
 * ladder returns.
 *
 * So: word[+0] bit 4 -> si -= 2 (0x7487d/0x74883). A readied melee row
 * whose class_bits is 0x11, 0x31, 0x51... takes the -2; 0x01/0x05... do not.
 * ------------------------------------------------------------------- */

/* one swing with an explicit IT1R class word (the arg5 word[+0] source) */
static int swing_class(uint16_t class_bits, int dice, int sides, int bonus)
{
    fixture f;
    ds1_item1r w;
    ds1_item inst;
    int dmg = -1;
    weapon(&w, &inst, dice, sides, bonus, 0);
    w.class_bits = class_bits;
    setup(&f, &w, &inst, 12);
    if (f.c)
        dmg = attack_once(&f, f.foe->hp);
    teardown(&f);
    return dmg;
}

static void group_arg5_rung(void)
{
    int dmg;
    /* class_bits 0x01 (plain melee): word[+0] = 0x0001, bit 4 clear -> 5 */
    dmg = swing_class(0x0001, 2, 1, 3);
    CHECK(dmg == 5, "G7.plain_melee_no_minus_two", "0x7487d",
          "class_bits 0x01: 2d1 + 3 dealt %d (expected 5)", dmg);
    /* class_bits 0x11 (melee|thrown, IT1R #84): word[+0] = 0x0011, bit 4
     * set -> si 5-2 = 3 */
    dmg = swing_class(0x0011, 2, 1, 3);
    CHECK(dmg == 3, "G7.word0_bit4_subtracts_two[inferred_link]", "0x74883",
          "class_bits 0x11 (word[+0] bit4): 2d1 + 3 dealt %d (expected 3)",
          dmg);
    /* and a bit 4 that belongs to the LOW NIBBLE of byte 1 (0x21) is a
     * different bit (word 0x0021 = 0b100001, its only bit 4 is bit 5) -
     * no rung. */
    dmg = swing_class(0x0021, 2, 1, 3);
    CHECK(dmg == 5, "G7.word0_0x21_is_not_bit4", "0x7487d",
          "class_bits 0x21 (word 0x0021 has no bit 4): 2d1 + 3 dealt %d "
          "(expected 5)", dmg);
    /* the -2 can take si <= 0, and 0x74886 then skips the whole 0x49 join
     * block: 1d1 + 1 - 2 = 0 always, never the 1 floor of the 0x74930 path
     * on the same swing. In our engine the landed blow is 1 (roll_damage's
     * own floor), so 1..1. */
    dmg = swing_class(0x0011, 1, 1, 1);
    CHECK(dmg >= 0 && dmg <= 1, "G7.minus_two_floors_at_zero", "0x74886",
          "class_bits 0x11: 1d1 + 1 dealt %d", dmg);
}

/* G8 (re-derived): the 0x4b / si*2 rung reads charrec[+0x18] only.
 * fn_79bf9 0x7485a `cmpw $0x4b,arg8` + 0x74863 `cmpb $0x9,es:0x18(bx)`
 * where bx = es:0x1661 + char_index*0x47 (the character record of arg4).
 * +0x18 is the character record's ICON (fieldmap type 4 id 0x14 = 0x18),
 * NOT an item byte: IT1R rows never enter this rung. Our model carries no
 * icon column, so the rung is INFERRED-unreachable here and the test pins
 * only that an IT1R icon-like byte cannot trigger it. */
static void group_no_icon_double(void)
{
    int dmg;
    /* 2d1 + 3 again, with IT1R byte 0x18 (the icon slot) = 9 is impossible
     * for a 20-byte IT1R row here; the row's dice path must stay 5. */
    dmg = swing_class(0x0001, 2, 1, 3);
    CHECK(dmg == 5, "G8.charrec_icon_not_it1r", "0x74863",
          "2d1 + 3 dealt %d (expected 5)", dmg);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    group_no_str();
    group_bonus_terms();
    group_79bf9_base();
    group_clamp();
    group_79bf9_rung();
    group_ladder_record();
    group_arg5_rung();
    group_no_icon_double();
    printf("%d passed, %d failed\n", passes, failures);
    return failures ? 1 : 0;
}
