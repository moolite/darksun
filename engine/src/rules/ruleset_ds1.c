/* engine/src/rules/ruleset_ds1.c — the DS1 rule data.
 *
 * Dark Sun: Shattered Lands, AD&D 2e as printed plus the boxed-set class
 * notes. Nothing here is code: every entry is a table the engine walks, so
 * a different game is a different file like this one and nothing else.
 *
 * Sources: PHB tables 15/35/53/54/60 (attacks, saving throws, THAC0),
 * PHB ability tables (Strength, Dexterity, Constitution), the shipped
 * Manual.pp. 89-92 (racial adjustments, level advancement, hit dice, spell
 * progression, Cleric Wisdom bonus) and the Complete Psionics Handbook
 * (psionicist experience table). Provenance for each number is in
 * wiki/rules/manual.md.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/ruleset.h"
#include "engine/spell.h"

/* --- attacks per round, in half-attacks ------------------------------- */

static const ds_ruleset_bracket ds1_attacks_warrior[] = {
    {1, 2},  /* one attack, levels 1-6 */
    {7, 3},  /* 3/2, levels 7-12 */
    {13, 4}, /* two attacks, 13+ */
};

static const ds_ruleset_bracket ds1_attacks_specialist[] = {
    {1, 3},  /* 3/2 from 1st level */
    {7, 4},  /* 2 attacks at 7th */
    {13, 5}, /* 5/2 at 13th */
};

/* --- THAC0 ------------------------------------------------------------
 *
 * The game does NOT use the PHB Table 53 brackets. DSUN.EXE computes every
 * character's to-hit base from its HIT DICE through one formula, and
 * ds_rules_thac0() is the same formula (byte-verified 2026-12-06):
 *
 *   THAC0 = max(1, 20 - (HD - 1) / 12)
 *
 *   fn_87666 overlay-41 file 0x87666 (called from the level-up chain
 *     fn_879ca 0x7a82 at stub 0x628:0x4d, then stored in combat-record
 *     +0x1f by fn_66cb8 0x66ce0):
 *       8766c  lea ax,[bp-0xa] / push 0 / push ax / push [bp+6]
 *              call near 0x76c3            ; HD pool -> 4 words at [bp-0xa]
 *       87682  xor cx,cx                   ; i = 0
 *       87682  loop over i = 0..3:
 *       8768e    dec ax                    ; (signed)buf[2i] - 1
 *       8768f    mov bx,cx / shl bx,2
 *       87694    mov dx,0x420 / mov es,dx
 *       8769a    mov al,[es:bx+0x3]        ; 0x420:[4i+3]
 *       876a3    imul dx                   ; (byte-1) * [0x420:4i+3]
 *       876a5    mov bx,0xc / cwd / idiv bx; / 12, signed
 *       876ae    cmp ax,si / jng / mov si,ax; best = max(best, v)
 *       876bc    mov ax,0x14 / sub ax,si   ; return 20 - best
 *     fn_876c3 0x876c3 fills the pool: it zeroes [bp-6] and calls
 *     fn_3719(handle, arg, 0x80000) for four entries (byte, word, byte,
 *     byte - the save's hit-die columns at charrec +0x14..+0x17), and
 *     returns [bp-6] - the record's class index (its slots before the
 *     helper leave it clear). The class index a caller passes is the CLASS
 *     ID (fn_879ca reads charrec +0x21 + slot, fn_87944 compares the same
 *     byte against 0x11 = thief), so the "hit dice" are really the per-class
 *     THAC0 base of the 0x420 row keyed by class id.
 *
 *     The input row seg 0x420 is RUNTIME-BUILT (no static copy anywhere in
 *     the image - the only `mov ax,0x420` hits are segment-constant loads
 *     whose words read as text), so its per-class numbers need a live
 *     MEMDUMP (4b7a:4020 or the equivalent); only the division is fixed:
 *     every class lands at 19-20 for HD 1..6 and gains ONE POINT every
 *     twelve levels, so the PHB brackets (a 7th-level rogue at 17, a
 *     13th-level warrior at 8) are 4-8 points better than the game.
 *     The shipped saves already read that way: SAVE01.SAV party combat
 *     records byte +0x1f = 19 for Shandra (half-giant 3/3) and Mistra
 *     (human preserver 3), 18 for Deestan (thri-kreen gladiator 5) -
 *     the PHB would say 18/19/16.           [19/19/18: live save, verified]
 *
 *     ASSUMPTION (not byte-traced): HD for the formula is the character
 *     level. fn_876c3's helper (fn_3719) was not decoded; in the shipped
 *     saves every character's best buffered column equals its level, and
 *     the level-up walker fn_879ca passes the new level as the second
 *     helper argument.
 * The brackets below encode the formula for levels 1..20. */
#define DS1_THAC0_BASE 20
#define DS1_THAC0_DIVISOR 12
#define DS1_THAC0_HD(cls) \
    (DS1_THAC0_BASE - ((cls) > 0 ? ((cls) - 1) / DS1_THAC0_DIVISOR : 0))

/* One row for every group: the game keeps one to-hit number per character,
 * not one per class (combat record +0x1f), so all four groups walk the same
 * HD formula. */
#define DS1_THAC0_TABLE(name)                                                 \
    static const ds_ruleset_bracket name[] = {                                \
        {1, DS1_THAC0_HD(1)},   {2, DS1_THAC0_HD(2)},                         \
        {3, DS1_THAC0_HD(3)},   {4, DS1_THAC0_HD(4)},                         \
        {5, DS1_THAC0_HD(5)},   {6, DS1_THAC0_HD(6)},                         \
        {7, DS1_THAC0_HD(7)},   {8, DS1_THAC0_HD(8)},                         \
        {9, DS1_THAC0_HD(9)},   {10, DS1_THAC0_HD(10)},                       \
        {11, DS1_THAC0_HD(11)}, {12, DS1_THAC0_HD(12)},                       \
        {13, DS1_THAC0_HD(13)}, {14, DS1_THAC0_HD(14)},                       \
        {15, DS1_THAC0_HD(15)}, {16, DS1_THAC0_HD(16)},                       \
        {17, DS1_THAC0_HD(17)}, {18, DS1_THAC0_HD(18)},                       \
        {19, DS1_THAC0_HD(19)}, {20, DS1_THAC0_HD(20)},                       \
    }

DS1_THAC0_TABLE(ds1_thac0_warrior);
DS1_THAC0_TABLE(ds1_thac0_priest);
DS1_THAC0_TABLE(ds1_thac0_rogue);
DS1_THAC0_TABLE(ds1_thac0_wizard);

/* --- saving throws ----------------------------------------------------
 *
 * The game does NOT use the PHB brackets.  DSUN.EXE holds three bytes per
 * save (base, rate, cap) for the four groups, in file order priest,
 * warrior, wizard, rogue, and the level-up/creation code computes
 *
 *     save = base - min(rate * (level - 1) / 100, cap)
 *
 * Byte-verified 2026-12-06 against GoG/SL/data/DSUN.EXE: the rows live at
 * RAW FILE offset 0x45F7C (resident key 0x40b7c, i.e. file = 0x5400 + key),
 * 5 rows x 3 bytes, e.g. warrior = 0e 45 03 / 10 45 05 / 0f 45 04 /
 * 11 52 04 / 11 45 06.  The key-space copy 0x40B78 (file 0x40b78) is
 * zero-filled - it is NOT a table.  (The engine/src/engine/rules.c and
 * ruleset.h comments still cite 0x45F7C, which is the raw file offset and
 * so is right.)
 *
 * Verified live: ranger (warrior) 3rd = 13/15/14/16/16 and 4th =
 * 12/14/13/15/15; psionicist (rogue) 3rd = 13/13/12/16/14 (the PHB rogue
 * bracket would be 13/14/12/16/15).  The bracketed PHB rows below are
 * kept as a fallback for other rulesets; DS1 uses the growth table. */

static const ds_save_growth ds1_save_growth_warrior[] = {
    {14, 69, 3}, {16, 69, 5}, {15, 69, 4}, {17, 82, 4}, {17, 69, 6},
};

static const ds_save_growth ds1_save_growth_priest[] = {
    {10, 45, 2}, {14, 45, 6}, {13, 45, 5}, {16, 45, 8}, {15, 45, 7},
};

static const ds_save_growth ds1_save_growth_rogue[] = {
    {13, 25, 8}, {14, 50, 4}, {12, 25, 7}, {16, 25, 11}, {15, 50, 5},
};

static const ds_save_growth ds1_save_growth_wizard[] = {
    {14, 30, 8}, {11, 40, 3}, {13, 40, 5}, {15, 40, 7}, {12, 40, 4},
};

/* PHB Table 60 rows, used only when a ruleset has no growth table. */
static const ds_ruleset_save ds1_saves_warrior[] = {
    {1, {14, 16, 15, 17, 17}}, {3, {13, 15, 14, 16, 16}},
    {5, {11, 13, 12, 13, 14}}, {7, {10, 12, 11, 12, 13}},
    {9, {8, 10, 9, 9, 11}},    {11, {7, 9, 8, 8, 10}},
    {13, {5, 7, 6, 5, 8}},     {15, {4, 6, 5, 4, 7}},
    {17, {3, 5, 4, 4, 6}},
};

static const ds_ruleset_save ds1_saves_priest[] = {
    {1, {10, 14, 13, 16, 15}}, {4, {9, 13, 12, 15, 14}},
    {7, {7, 11, 10, 13, 12}},  {10, {6, 10, 9, 12, 11}},
    {13, {5, 9, 8, 11, 10}},   {16, {4, 8, 7, 10, 9}},
    {19, {2, 6, 5, 8, 7}},
};

static const ds_ruleset_save ds1_saves_rogue[] = {
    {1, {13, 14, 12, 16, 15}}, {5, {12, 12, 11, 15, 13}},
    {9, {11, 10, 10, 14, 11}}, {13, {10, 8, 9, 13, 9}},
    {17, {9, 6, 8, 12, 7}},    {21, {8, 4, 7, 11, 5}},
};

static const ds_ruleset_save ds1_saves_wizard[] = {
    {1, {14, 11, 13, 15, 12}}, {6, {13, 9, 11, 13, 10}},
    {11, {11, 7, 9, 11, 8}},   {16, {10, 5, 7, 9, 6}},
    {21, {8, 3, 5, 7, 4}},
};

/* --- ability tables (index 0 unused, scores 1..25) --------------------
 *
 * PHB tables 1/2/3 as printed. DSUN.EXE does NOT read these columns for
 * the to-hit or AC numbers: the swing site (fn_79a71/79d3c/79bf9) takes
 * its Str/Dex bonus from the bit-set test of fn_7cbb0 (seg 0x3c0) and its
 * AC straight from the victim's record. A live trace (2026-12-07) shows seg
 * 0x3c0 is NEVER populated - not in fights, not on save load, not on a real
 * level-up - so that bit-set test returns 0 in practice. These PHB arrays
 * survive as an INFERRED stand-in only because their byte source is
 * unreachable; every consumer is marked INFERRED.
 *
 * The DAMAGE column is NOT read by combat either. The melee damage path
 * (fn_72976 0x72976 adding IT1R +0xe and the instance enchant, then the
 * hit-result ladder fn_79bf9 0x79bf9-0x79d05 finished by fn_78e32) reads
 * no charrec stat byte and never calls fn_7cbb0, so STR DAMAGE leaves
 * combat/combat.c entirely (2026-12) - ds1_str_damage below is kept only
 * for the character-sheet line, and it is a PHB transcription, INFERRED. */

static const int8_t ds1_str_hit[] = {
    0, -5, -3, -3, -2, -2, -1, -1, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 1, 1, 3, 3, 4, 4, 5, 6, 7,
};

/* PHB damage column: display only (no combat consumer - see above). */
static const int8_t ds1_str_damage[] = {
    0, -4, -2, -1, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 1, 1, 2, 7, 8, 9, 10, 11, 12, 14,
};

/* Exceptional Strength: the percentage lower bounds and the two columns.
 * The bucket is how many thresholds the percentage reaches. */
static const int16_t ds1_str_exc_threshold[] = {51, 76, 91, 100};
static const int8_t ds1_str_exc_hit[] = {1, 2, 2, 2, 3};
static const int8_t ds1_str_exc_damage[] = {3, 3, 4, 5, 6};

static const int8_t ds1_dex_ac[] = {
    0, 5, 5, 4, 3, 2, 1, 0, 0, 0, 0, 0, 0, 0,
    0, -1, -2, -3, -4, -4, -4, -5, -5, -5, -6, -6,
};

static const int8_t ds1_dex_missile[] = {
    0, -6, -4, -3, -2, -1, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 1, 2, 2, 3, 3, 4, 4, 4, 5, 5,
};

static const int8_t ds1_con_hp[] = {
    0, -2, -2, -2, -1, -1, -1, 0, 0, 0, 0, 0, 0,
    0, 0, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
};

/* the parenthetical warrior column: 17 +3 ... 25 +7 */
static const int8_t ds1_con_hp_warrior[] = {
    0, -3, -2, -2, -1, -1, -1, 0, 0, 0, 0, 0, 0,
    0, 0, 1, 2, 3, 4, 5, 5, 6, 6, 6, 7, 7,
};

static const int8_t ds1_con_shock[] = {
    0, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80,
    85, 88, 90, 95, 97, 99, 99, 99, 99, 99, 99, 99, 100,
};

static const int8_t ds1_con_resurrect[] = {
    0, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85,
    90, 92, 94, 96, 98, 100, 100, 100, 100, 100, 100, 100, 100,
};

static const int8_t ds1_con_poison[] = {
    0, -2, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4,
};

/* --- the game's ACTUAL combat modifiers (not the PHB columns) --------
 *
 * DSUN.EXE never reads a PHB ability column for a combat number. It reads
 * the ability SCORE off the character record and indexes one flat table
 * per consumer, and the two tables it does use are:
 *
 * 1. TO-HIT bonus (melee AND missile) - fn_7cbb0 overlay-29 file 0x7cbb0
 *    (called twice by the swing helper fn_79bf9, file 0x79c0b and 0x79c44,
 *    with id 0x2a = Dex and id 0x35 = Str):
 *     7cbb6  al = arg2 (the SCORE, 0..32) / cmp ax,0x20 / jnc -> 0
 *     7cbc0  fn_1d38f(x, &idx, &row): the record probe
 *     7cbd9  mask = 1L << score (32-bit)
 *     7cbe9  ax = [0x1665 + row*0x3a].w[+0x16]    ; the record's row field
 *     7cbf9  bx = word << 2
 *     7cbfc  es = 0x3c0
 *     7cc01  eax = 0x3c0:[bx]                     ; a dword bit set
 *     7cc07  and eax, mask / cmp 0 / setne       ; -> 0 or 1
 *    i.e. the bonus is a MEMBERSHIP TEST: one bit per score, read from a
 *    4-byte dword selected by the character record's own +0x16 field. The
 *    table seg 0x3c0 is runtime-built (no static copy), so WHICH scores
 *    earn the bit - and how many points it is worth - is not in the image:
 *    it needs a live MEMDUMP of 4b7a:3c00. The SHAPE is verified. Until
 *    then the engine keeps the PHB column as an INFERRED stand-in.
 *
 * 2. DEXTERITY AC - fn_79d3c file 0x79d3c, the swing helper's ladder:
 *      7d85  fn_5e85f(obj) -> [bp-6]        ; (class/level/armor probe)
 *      7d9a  [bp-4] = 0x3b0:actor[who].f4a  ; the actor's state flags
 *      7e36  dx = fn_769fb(0x49, obj)       ; 0x49 = AC, first match wins
 *      7e4f  idx2 = 0x390:item[dx].f108
 *      7e6e  recB = charrec(0x1661)[0x47*recB4 + [bp-6]]
 *            recA = partyrow(0x1665)[0x3a*idx2]
 *            if (recB.b[0x1d] == recA.b[0x1d]) si++ else si--;
 *    +0x1d of BOTH 58-byte records is the same field (the allegiance byte,
 *    wiki/formats/saves.md), so the last rung is "+1 if the armor item's
 *    allegiance matches its wearer's, else -1". There is no PHB Dex/Str
 *    column in the swing chain - the only place a score is read is (1).  */

/* --- racial ability adjustments (Manual p. 89) ------------------------ */

static const int8_t ds1_race_adj[][DS_RULESET_STATS] = {
    /* 0 unused */    {0, 0, 0, 0, 0, 0},
    /* 1 human */     {0, 0, 0, 0, 0, 0},
    /* 2 dwarf */     {1, -1, 2, 0, 0, -2},
    /* 3 elf */       {0, 2, -2, 1, -1, 0},
    /* 4 half-elf */  {0, 1, -1, 0, 0, 0},
    /* 5 half-giant */ {4, 0, 2, -2, -2, -2},
    /* 6 halfling */  {-2, 2, -1, 0, 2, -1},
    /* 7 mul */       {2, 0, 1, -1, 0, -2},
    /* 8 thri-kreen */ {0, 2, 0, -1, 1, -2},
};

/* --- classes and experience ------------------------------------------- */

/* Doc-only: the game's "experience band" latch sits at DSUN.EXE file
 * 0x44660 as 9 x 9-byte rows (key 0x440d0).  It is NOT in the shipped EXE:
 * both file 0x44660 and the key-space copy 0x440d0 are zero-filled and a
 * whole-image scan finds no copy.  The rows are DWARF-build junk anyway (a
 * 2-byte start value, a constant 0x38 column) and do not reproduce the
 * level table at 0x3e5a4, so nothing here reads them; xp_rows is the
 * authority.  Column guess (unverified): {xp/100, level-1, thac0,
 * hp warrior, hp priest, hp rogue, half-attacks}. */

/* Doc-only: per-level THAC0/HP/attacks brackets at DSUN.EXE file 0x44750
 * (4 x 11-byte rows, key 0x441bc) - also absent from the shipped EXE (both
 * offsets zero-filled, no copy in the image).  NOT a ruleset table: THAC0
 * is the HD formula above (fn_87666) and HP per level uses hit_die below.
 * Row guess (unverified): {bucket, 0, thac0 w/p/r/z, 0, hp fighter+cleric,

/* Character class id (the record's real_class[]) to experience table.
 * Confirmed ids: 1 cleric, 8 druid, 9 fighter, 10 gladiator, 11 preserver,
 * 12 psionicist, 13-16 ranger, 17 thief; ids 0-7 all use the cleric table.
 *
 * The game's own byte table (DSUN.EXE 0x45f69) gives id 13 the psionic row,
 * but the original's level-up follows the chosen base class: a live probe
 * (2026-11-25) kept a 5th-level Air ranger (id 13) at 5th through 30968 and
 * 32043 XP after completed fights (the psionic 6th level is 30000) and only
 * made it 6th at 36542 XP, i.e. past the ranger 6th-level 36000.  So the
 * table stores the effective (base-class) mapping, not the raw file bytes. */
static const int8_t ds1_class_xp_row[] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 6, 6, 6, 7,
};

/* Printed experience needed to reach each level. The game's table is at
 * DSUN.EXE file 0x3e5a4 (resident key 0x391a4): 9 rows of 40 bytes, twenty
 * LITTLE-ENDIAN u16 per row holding the printed XP/100, row 8 all-0xffff.
 * Byte-verified 2026-12-06 (xxd -s 0x3e5a4 -l 40): row 0 = 0, 15, 30, 60,
 * 130, 275, 550, 1100, 2250, 4500, 6750, 9000, 11250, 13500, 15750, 18000,
 * 20250, 22500, 24750, 27000.  The engine keeps printed units.
 *
 * Rows the EXE stores oddly, kept on the printed (PHB) values here:
 *  - row 6 (ranger): the last words repeat 0x3840/0x3850/0x3860 (the
 *    fighter row shifted by 8) instead of continuing 20000/22500/25000, so
 *    a shipped ranger gains 8th/9th at 34000/37000 while the fighter does
 *    at 32500/35000; and the 0x3d86 ranger 6th (15000) is 0x384a (14410)
 *    in the same band.  The engine's ranger row is the printed table.
 *  - row 5 (psionic) rises 15000/18000/21000 then drops to 14000 - the low
 *    words of 0x41f4/0x4218/0x423a re-read; the engine keeps CPsiH.
 *  - row 1 (druid) follows the cleric row from 10th (6750); PHB keeps the
 *    druid ramp.  Rows 0-4 and 7 match the EXE byte for byte.
 *
 * The gladiator uses the Paladin/Ranger row (DS Campaign Setting p. 24)
 * even though the game points class 10 at the fighter row. The druid keeps
 * the Player's Handbook numbers; the shipped manual instead gives it the
 * cleric row, which is the one place the two sources disagree. */
static const int32_t ds1_xp_rows[][DS_RULESET_LEVELS] = {
    /* 0 priest (cleric) */ {0, 1500, 3000, 6000, 13000, 27500, 55000,
                             110000, 225000, 450000, 675000, 900000, 1125000,
                             1350000, 1575000, 1800000, 2025000, 2250000,
                             2475000, 2700000},
    /* 1 druid */           {0, 2000, 4000, 7500, 12500, 20000, 35000, 60000,
                             90000, 125000, 200000, 350000, 750000, 1500000,
                             3000000, 3000000, 3000000, 3000000, 3000000,
                             3000000},
    /* 2 warrior (fighter/gladiator/ranger).  Cells 0..15 are the printed
     * 2e warrior row, which is also what the shipped EXE's XP table at file
     * 0x3e5a4 shows for its first 16 entries (2000, 4000, ..., 2000000).
     * Cells 16..19 (17th..20th): INFERRED, the image holds no copy of the
     * tail; they continue the row's 500000 step whose last observed point
     * is 16th = 2000000.  (Before: 2750000/3000000 for 19th/20th, which
     * made 19th and 20th the same threshold.) */
                            {0, 2000, 4000, 8000, 16000, 32000, 64000, 125000,
                             250000, 500000, 750000, 1000000, 1250000,
                             1500000, 1750000, 2000000, 2500000, 3000000,
                             3500000, 4000000},
    /* 3 gladiator */       {0, 2250, 4500, 9000, 18000, 36000, 75000, 150000,
                             225000, 300000, 450000, 600000, 750000, 900000,
                             1050000, 1200000, 1350000, 1500000, 1650000,
                             1800000},
    /* 4 wizard */          {0, 2500, 5000, 10000, 20000, 40000, 60000, 90000,
                             135000, 250000, 375000, 750000, 1125000, 1500000,
                             1875000, 2250000, 2625000, 3000000, 3375000,
                             3750000},
    /* 5 psionic */         {0, 2200, 4400, 8800, 16500, 30000, 55000, 100000,
                             200000, 400000, 600000, 800000, 1000000, 1200000,
                             1500000, 1800000, 2100000, 2400000, 2700000,
                             3000000},
    /* 6 ranger (paladin) */ {0, 2250, 4500, 9000, 18000, 36000, 75000, 150000,
                             225000, 300000, 450000, 600000, 750000, 900000,
                             1050000, 1200000, 1350000, 1500000, 1650000,
                             1800000},
    /* 7 rogue (thief) */   {0, 1200, 2500, 5000, 10000, 20000, 40000, 70000,
                             110000, 160000, 220000, 440000, 660000, 880000,
                             1100000, 1320000, 1540000, 1760000, 1980000,
                             2200000},
};

static const char *const ds1_xp_row_names[] = {
    "Cleric", "Druid", "Fighter", "Gladiator",
    "Preserver", "Psionic", "Ranger", "Thief",
};

/* Class id -> spell group: priests (cleric/druid and the unconfirmed 2..7
 * cleric-row ids) cast priest spells; id 11 is the preserver. */
static const int8_t ds1_class_spell_group[] = {
    -1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, 0, -1, -1, -1, -1, -1, -1,
};

/* A class group advances on one row, and a row fights as one group. The
 * psionicist row fights as a rogue (Complete Psionics Handbook Table 7). */
static const int8_t ds1_group_xp_row[DS_RULESET_GROUPS] = {
    /* warrior */ 2, /* priest */ 0, /* rogue */ 7, /* wizard */ 4,
};
static const int8_t ds1_xp_row_group[] = {
    /* 0 cleric    */ 1, /* 1 druid     */ 1,
    /* 2 fighter   */ 0, /* 3 gladiator */ 0,
    /* 4 preserver */ 3, /* 5 psionic   */ 2,
    /* 6 ranger    */ 0, /* 7 thief     */ 2,
};

/* Hit die per experience row: F/G/R d10, Cl/D d8, T/Psi d6, Preserver d4 */
static const int8_t ds1_hit_die[] = {8, 8, 10, 10, 4, 6, 10, 6};

/* --- spell progression (Manual pp. 91-92) ----------------------------- */

static const uint8_t ds1_cleric_slots[][DS_RULESET_SPELL_LEVELS] = {
    {1, 0, 0, 0, 0}, {2, 0, 0, 0, 0}, {2, 1, 0, 0, 0}, {3, 2, 0, 0, 0},
    {3, 3, 1, 0, 0}, {3, 3, 2, 0, 0}, {3, 3, 2, 1, 0}, {3, 3, 3, 2, 0},
    {4, 4, 3, 2, 1},
};

static const uint8_t ds1_preserver_slots[][DS_RULESET_SPELL_LEVELS] = {
    {1, 0, 0, 0, 0}, {2, 0, 0, 0, 0}, {2, 1, 0, 0, 0}, {3, 2, 0, 0, 0},
    {4, 2, 1, 0, 0}, {4, 2, 2, 0, 0}, {4, 3, 2, 1, 0}, {4, 3, 3, 2, 0},
    {4, 3, 3, 2, 1},
};

/* Druids cast from the cleric progression (Manual p. 90); preservers have
 * their own. */
static const uint8_t (*const ds1_spell_tables[])[DS_RULESET_SPELL_LEVELS] = {
    ds1_cleric_slots,
    ds1_preserver_slots,
};
static const int16_t ds1_spell_table_levels[] = {9, 9};

/* class id -> spell progression, -1 for classes that cast nothing here */
static const int8_t ds1_class_spell_table[18] = {
    0, 0, 0, 0, 0, 0, 0, 0, /* 0-7 cleric */
    0,                      /* 8 druid (cleric progression) */
    -1,                     /* 9 fighter */
    -1,                     /* 10 gladiator */
    1,                      /* 11 preserver */
    -1,                     /* 12 psionicist */
    -1, -1, -1, -1, -1,     /* 13-17 */
};

static const uint8_t ds1_wisdom_bonus[][DS_RULESET_SPELL_LEVELS] = {
    {2, 1, 0, 0, 0}, {2, 2, 0, 0, 0}, {2, 2, 1, 0, 0}, {2, 2, 1, 1, 0},
    {3, 2, 1, 2, 0}, {3, 3, 1, 3, 0}, {3, 3, 2, 3, 1}, {3, 3, 2, 4, 2},
};

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

const ds_ruleset ds_ruleset_ds1 = {
    .name = "ds1",

    .attacks = {
        ds1_attacks_warrior, 0, 0, 0 /* priest, rogue, wizard: one attack */
    },
    .attacks_count = {
        COUNT(ds1_attacks_warrior), 0, 0, 0
    },
    .default_attacks = 2,
    .specialist_attacks = ds1_attacks_specialist,
    .specialist_attacks_count = COUNT(ds1_attacks_specialist),
    .specialist_groups = 1u << DS_RULES_WARRIOR,

    .thac0 = {
        ds1_thac0_warrior, ds1_thac0_priest, ds1_thac0_rogue, ds1_thac0_wizard
    },
    .thac0_count = {
        COUNT(ds1_thac0_warrior), COUNT(ds1_thac0_priest),
        COUNT(ds1_thac0_rogue), COUNT(ds1_thac0_wizard)
    },
    .thac0_min = 1,
    .thac0_max = 20,

    .saves = {
        ds1_saves_warrior, ds1_saves_priest, ds1_saves_rogue, ds1_saves_wizard
    },
    .saves_count = {
        COUNT(ds1_saves_warrior), COUNT(ds1_saves_priest),
        COUNT(ds1_saves_rogue), COUNT(ds1_saves_wizard)
    },
    .save_growth = {
        ds1_save_growth_warrior, ds1_save_growth_priest,
        ds1_save_growth_rogue, ds1_save_growth_wizard
    },

    .str_hit = ds1_str_hit,
    .str_damage = ds1_str_damage,
    .str_exc_threshold = ds1_str_exc_threshold,
    .str_exc_hit = ds1_str_exc_hit,
    .str_exc_damage = ds1_str_exc_damage,
    .dex_ac = ds1_dex_ac,
    .dex_missile = ds1_dex_missile,
    .con_hp = ds1_con_hp,
    .con_hp_warrior = ds1_con_hp_warrior,
    .con_shock = ds1_con_shock,
    .con_resurrect = ds1_con_resurrect,
    .con_poison = ds1_con_poison,

    .race_adj = ds1_race_adj,
    .race_count = COUNT(ds1_race_adj),

    .class_xp_row = ds1_class_xp_row,
    .class_spell_group = ds1_class_spell_group,
    .class_count = COUNT(ds1_class_xp_row),

    .group_xp_row = ds1_group_xp_row,
    .xp_row_group = ds1_xp_row_group,

    .xp_rows = ds1_xp_rows,
    .xp_row_names = ds1_xp_row_names,
    .xp_row_count = COUNT(ds1_xp_rows),

    .hit_die = ds1_hit_die,

    .spell_tables = ds1_spell_tables,
    .spell_table_levels = ds1_spell_table_levels,
    .spell_table_count = COUNT(ds1_spell_tables),
    .class_spell_table = ds1_class_spell_table,
    .class_spell_count = COUNT(ds1_class_spell_table),
    .wisdom_bonus = ds1_wisdom_bonus,
    .wisdom_bonus_count = COUNT(ds1_wisdom_bonus),
    .wisdom_bonus_first = 15,

    .spells = &ds_spells_ds1,
};

#undef COUNT
