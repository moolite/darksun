/* engine/spell.h — spell/psionic records and the generic resolution rules.
 *
 * The GAME keeps spell mechanics in a 196-record power table (DSUN.EXE
 * 0x41F70), not in GPL scripts: casting is engine-native end to end and the
 * GPL opcode table has no cast opcode. This header exposes that table to the
 * engine in decoded form; the records themselves live in
 * engine/src/rules/spells_ds1.c so a different game is a different data
 * file, exactly like engine/ruleset.h.
 *
 * Packed words are decoded here, not in the caller:
 *   damage  = byte0 plus(5)|dice_plus(3); byte1 div(3)|dice(5);
 *             byte2 sides(4)|scale(4); byte3 savable(1)|save_mod(4s)|save(3)
 *   duration= byte4 dice(4)|sides(4); +5 u16 per_level; +7 i16 unit
 * The derived damage formulas match the printed spell text (Manual and the
 * SPIN descriptions); see wiki/rules/spells.md.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_SPELL_H
#define ENGINE_SPELL_H

#include <stdint.h>

#include "engine/rules.h"

#define DS_SPELL_RECORD_SIZE 32

/* Target field, the record's 7 target classes. */
typedef enum {
    DS_SPELL_TARGET_POINT = 1, /* point/place */
    DS_SPELL_TARGET_WALL = 2,  /* wall or line */
    DS_SPELL_TARGET_ALLY = 3,
    DS_SPELL_TARGET_ENEMY = 4,
    DS_SPELL_TARGET_ANYONE = 5,
    DS_SPELL_TARGET_CONE = 6,
    DS_SPELL_TARGET_SELF = 7
} ds_spell_target;

/* Save type, the record's 3-bit code. */
typedef enum {
    DS_SPELL_SAVE_NONE = 0,
    DS_SPELL_SAVE_POISON = 1,
    DS_SPELL_SAVE_WAND = 2,
    DS_SPELL_SAVE_PETRIFY = 3,
    DS_SPELL_SAVE_BREATH = 4,
    DS_SPELL_SAVE_SPELL = 5,
    DS_SPELL_SAVE_PARALYZE = 6,
    DS_SPELL_SAVE_DEATH = 7,
    DS_SPELL_SAVE_MAGIC = 8
} ds_spell_save;

/* An effect byte's behaviour flags. The original turns the byte into a bit
 * in a per-target status block and dispatches special behaviour in compiled
 * case chains; the flags below are the part we can state from the spell
 * text. Unknown effect bytes are inert (flags 0). */
#define DS_EFFECT_HELD 0x0001      /* loses its turn (hold/paralysis) */
#define DS_EFFECT_CHARM 0x0002     /* fights for the caster */
#define DS_EFFECT_FEAR 0x0004      /* flees */
#define DS_EFFECT_INVISIBLE 0x0008 /* cannot be targeted */
#define DS_EFFECT_RESIST_FIRE 0x0010
#define DS_EFFECT_SLOW 0x0200        /* half attack rate (Slow) */
#define DS_EFFECT_SAVE_PENALTY 0x0400 /* targets save with the rule's save bonus */
#define DS_EFFECT_PRAYER 0x0800      /* caster's side: +1 attack and saves */
#define DS_EFFECT_RESIST_COLD 0x0020
#define DS_EFFECT_MIRROR 0x0040     /* charges are mirror images */
#define DS_EFFECT_STRENGTH 0x0080   /* handler sets the Strength score */
#define DS_EFFECT_FLESH_ARMOR 0x0100 /* handler sets the AC */

/* Behaviours the engine acts on. Effects outside this mask are still
 * usable when their rule carries AC/save/damage modifiers. */
#define DS_EFFECT_IMPLEMENTED_FLAGS \
    (DS_EFFECT_HELD | DS_EFFECT_FEAR | DS_EFFECT_INVISIBLE | DS_EFFECT_CHARM | \
     DS_EFFECT_MIRROR | DS_EFFECT_STRENGTH | DS_EFFECT_FLESH_ARMOR | \
     DS_EFFECT_SLOW | DS_EFFECT_SAVE_PENALTY | DS_EFFECT_PRAYER)

typedef struct ds_effect_rule {
    int effect;      /* record's effect byte */
    unsigned flags;  /* DS_EFFECT_* */
    /* AC and resistance modifiers. AC is descending, so a bonus subtracts
     * and ac_set takes the better (lower) value. */
    int ac_set;          /* set AC to this (0 = none) */
    int ac_bonus;        /* fixed improvement */
    int ac_per_levels;   /* +1 per N caster levels */
    int ac_level_base;   /* levels below this give nothing (Vestment) */
    int save_bonus;      /* all saving throws */
    unsigned halve;      /* damage-type bits halved (2 fire, 4 cold, ...) */
    int immune_physical; /* melee attacks miss */
    /* Stoneskin: absorb N physical hits (N = dice + level/per_levels). */
    int charge_dice, charge_sides, charge_per_levels;
    int block_spell_level; /* Minor Globe: spells up to this level fail */
} ds_effect_rule;

/* A dice expression: count d sides + bonus. count 0 means no dice. */
typedef struct ds_dice {
    int count, sides, bonus;
} ds_dice;

/* Spells whose damage/healing is not in the packed word. The original
 * resolves them in compiled handlers; the handful with a printed die are
 * transcribed here. */
typedef enum {
    DS_SPELL_HANDLER_NONE = 0,
    DS_SPELL_HANDLER_HEAL,       /* heal the target */
    DS_SPELL_HANDLER_DAMAGE,     /* damage the target */
    DS_SPELL_HANDLER_DRAIN,      /* damage the target, heal the caster */
    DS_SPELL_HANDLER_SAVE_OR_DIE,/* failed save kills the target */
    DS_SPELL_HANDLER_ENHANCE_STR,/* set Strength, variable PSP cost */
    DS_SPELL_HANDLER_LEND_HEALTH,/* transfer the caster's HP to an ally */
    DS_SPELL_HANDLER_DEFLECT,    /* small projectiles miss */
    DS_SPELL_HANDLER_FLESH_ARMOR,/* AC from the power-check roll */
    DS_SPELL_HANDLER_PSIONIC_BLAST /* a fifth of max HP, never lethal */
} ds_spell_handler_kind;

/* How a "Varies" cost is computed. The printed tables come from the
 * revised Dark Sun psionics rules. */
typedef enum {
    DS_PSP_FIXED = 0,
    DS_PSP_DOMINATION,       /* by target level/HD */
    DS_PSP_MASS_DOMINATION,  /* one domination cost per subject */
    DS_PSP_INVISIBILITY      /* 6 per creature hidden from */
} ds_psp_variable;

/* PSP cost of a psionic power. "Varies" entries set `variable`; fixed
 * entries leave it 0. */
typedef struct ds_psionic_cost {
    int id;          /* SPIN id 139..172 */
    int initial;
    int maintenance; /* per round; 0 = none */
    int ability;     /* power-score ability: 0 str, 1 dex, 2 con, ... */
    int ability_mod; /* signed modifier from the manual's POWER SCORE */
    int variable;    /* ds_psp_variable */
} ds_psionic_cost;

typedef struct ds_spell_handler {
    int id;                 /* SPIN id */
    int kind;               /* ds_spell_handler_kind */
    ds_dice dice;
    /* dice.count = ceil(caster_level / level_div) when level_div > 0;
     * 0 keeps the fixed count (Vampiric Touch is 1d6 per two levels). */
    int level_div;
    /* Project Force adds the target's AC to the damage. */
    int add_target_ac;
    /* Enhanced Strength: set the score, and charge per added point. */
    int str_to;
    int cost_per_point;
    int upkeep_per_point;
} ds_spell_handler;

typedef struct ds_spells {
    const uint8_t (*records)[DS_SPELL_RECORD_SIZE];
    const int16_t *ids;       /* SPIN id, 0 for unnamed innate records */
    const char *const *names; /* NULL for unnamed innate records */
    const uint8_t *levels;    /* spell level, 1..138; 0 = psionic/innate */
    const ds_effect_rule *effect_rules;
    int effect_rule_count;
    const ds_spell_handler *handlers;
    int handler_count;
    const ds_psionic_cost *psi_costs;
    int psi_cost_count;
    int count;
    int level_count;
    /* First cleric/priest spell id; earlier spell ids are preserver. */
    int first_cleric_spell;
} ds_spells;

/* One decoded record. */
typedef struct ds_spell_info {
    int index;              /* 0..count-1 */
    int id;                 /* SPIN id, 0 when unnamed */
    const char *name;
    int level;              /* 0 = psionic/innate */
    int class_group;        /* 0 preserver, 1 priest, -1 other */
    int range;
    int range_per_level;
    int duration_dice;
    int duration_sides;
    int duration_per_level;
    int duration_unit;      /* 0 instant, 60 rounds, 600 turns, 3600 hours,
                             * -9999 indefinite, -1 event, 1 tick */
    int area;
    int area_per_level;
    int target;             /* ds_spell_target */
    int save;               /* ds_spell_save */
    int save_modifier;      /* signed; negative = harder save */
    uint32_t damage;        /* raw packed damage word */
    int effect;             /* effect byte */
    int effect_type;        /* damage-type bitmask */
    int handler;            /* ds_spell_handler_kind */
    ds_dice handler_dice;   /* handler-side die (heal/damage) */
    int handler_level_div;  /* count = ceil(level / level_div) when > 0 */
    int handler_add_ac;     /* add the target's AC to the damage */
    int handler_str_to;     /* Enhanced Strength target score */
    int handler_cost_per_point;
    int handler_upkeep_per_point;
    int psp_cost;           /* initial PSP cost (0 for spells, -1 varies) */
    int psp_maintenance;    /* PSP per round while active */
    int psp_score_ability;  /* power-score ability, -1 when not psionic */
    int psp_score_mod;      /* signed power-score modifier */
    int psp_variable;       /* ds_psp_variable; 0 = use psp_cost */
    int special;            /* special bitmask */
    int hit;                /* hit/FX word */
    int aoe_id;             /* area-shape selector */
} ds_spell_info;

/* The active ruleset's spell table. */
const ds_spells *ds_spells_active(void);

int ds_spell_count(void);
/* Look up by SPIN id (1..172, 249..255). Returns 1 when found. */
int ds_spell_find(int id, ds_spell_info *out);
/* Look up by record index (also reaches the unnamed innate records). */
int ds_spell_at(int index, ds_spell_info *out);
const char *ds_spell_name(int id);

/* Targeting: area spells are point/wall/cone spells with a nonzero area. */
int ds_spell_is_area(const ds_spell_info *s);

/* Rolled-dice spec for the spell at a caster level; 1 when it deals dice. */
int ds_spell_damage_dice(const ds_spell_info *s, int caster_level,
                         ds_dice *out);
/* Duration dice and unit (the unit is the raw multiplier: 60 = rounds). */
int ds_spell_duration_dice(const ds_spell_info *s, int caster_level,
                           ds_dice *out, int *unit);
/* ds_save_category for the record's save type, -1 when none. */
int ds_spell_save_category(const ds_spell_info *s);
/* Effect behaviour flags for an effect byte (0 for unknown/inert). */
unsigned ds_spell_effect_flags(int effect);
/* The full rule for an effect byte, or NULL. */
const ds_effect_rule *ds_spell_effect_rule(int effect);
/* 1 when the engine can act on the effect (a behaviour or a modifier). */
int ds_spell_effect_implemented(int effect);

extern const ds_spells ds_spells_ds1;

#endif
