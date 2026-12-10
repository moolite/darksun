/* engine/combat.h — minimal turn-based combat for the arena encounter.
 *
 * The model is deliberately small and native: combatants sit on the world
 * tile grid, act in initiative order, may move up to three tiles and make
 * their melee attacks for the round. The attack rate is a fraction of two
 * attacks per round (AD&D style): 1/1 is one attack every round, 3/2 gives
 * one attack then two on alternate rounds (the demo leader's sheet prints
 * "1.5x1D8+11"). The rate is per combatant. It is deterministic (world LCG) so replays
 * reproduce every roll. Spells use the game's power table (engine/spell.h);
 * ranged attacks and XP are out of scope. Melee dice come from the
 * readied weapon's IT1R row when the item tables are supplied.
 *
 * MORALE: there is none to model. DS1's arena combat has no AD&D morale
 * roll and no HP-fraction->flee rule (verified negative: the combat AI
 * reads status/allegiance/stat fields only, never combat-record HP, and
 * the actor flag word 0x3b0:+0x41 is set by spells/scripts, never by HP;
 * every "flee/rout/panic" string in RESOURCE.GFF is a spell description).
 * The only way a combatant stops fighting is the FEAR effect (spell effect
 * 17, engine/spell.h DS_EFFECT_FEAR): a failed save leaves it spending its
 * turns moving away (combat.c feared() / flee_step), on either side.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_COMBAT_H
#define ENGINE_COMBAT_H

#include "engine/arena.h"
#include "engine/gplworld.h"
#include "engine/items.h"
#include "engine/rules.h"

#define COMBAT_MAX_ACTORS 16
#define COMBAT_MAX_LOG 32
#define COMBAT_LOG_LEN 96
#define COMBAT_MOVE_ALLOWANCE 3
#define COMBAT_MAX_EFFECTS 8
#define COMBAT_MAX_EVENTS 64

typedef enum {
    COMBAT_ONGOING = 0,
    COMBAT_VICTORY,
    COMBAT_DEFEAT
} combat_result;

/* Presentation events of the last actions the engine performed. The engine
 * applies rules instantly (deterministic), but records what visibly happened
 * so a caller can pace the action out: cast/attack wind-up, per-target hits,
 * deaths. A caller clears the queue before asking for a new action, then
 * plays the events back over time. */
typedef enum {
    COMBAT_EV_NONE = 0,
    COMBAT_EV_TURN,   /* actor's turn begins */
    COMBAT_EV_ROUND,  /* a new round was rolled */
    COMBAT_EV_MOVE,   /* actor stepped to (x,y) */
    COMBAT_EV_ATTACK, /* actor swings at target */
    COMBAT_EV_RANGED, /* actor shoots at target */
    COMBAT_EV_CAST,   /* actor casts `spell`; target may be 0 for area */
    COMBAT_EV_HIT,    /* target took `amount` damage */
    COMBAT_EV_HEAL,   /* target recovered `amount` hit points */
    COMBAT_EV_MISS,   /* actor's attack missed target */
    COMBAT_EV_FALL,   /* target died (its sprite stays until reaped) */
    COMBAT_EV_END     /* fight ended; amount is the combat_result */
} combat_event_type;

typedef struct combat_event {
    int type;
    int32_t actor;  /* acting object */
    int32_t target; /* affected object */
    int amount;     /* damage, or the combat_result for COMBAT_EV_END */
    int spell;      /* spell id for COMBAT_EV_CAST */
    int x, y;       /* destination tile for COMBAT_EV_MOVE */
} combat_event;

/* An active spell effect on one combatant. The original keeps a 10-byte
 * record (target, caster, spell, effect byte, status, timer, repeat count)
 * in a 192-entry list; we keep the same fields in the combat model and tick
 * them per round. `remaining` is in rounds, -1 indefinite. */
typedef struct combat_effect {
    int spell;     /* spell id that applied it */
    int effect;    /* effect byte */
    unsigned flags;/* DS_EFFECT_* from engine/spell.h */
    int remaining; /* rounds left, -1 indefinite */
    int old_side;  /* CHARM: the side to restore on expiry */
    /* Resolved AC/save/damage modifiers from the effect rule. */
    int ac_set, ac_bonus, save_bonus;
    unsigned halve;   /* damage-type bits halved */
    int immune_physical;
    int charges;          /* Stoneskin: hits still absorbed */
    int block_spell_level;/* Minor Globe: spells up to this level fail */
    int psp_upkeep;       /* PSP per round while the effect lasts */
    int32_t caster_object;/* who pays the upkeep */
    int str_set;          /* Enhanced Strength: effective Strength score */
    int deflect_missiles; /* Deflection: small projectiles miss */
} combat_effect;

/* combatant.mode: the stance picked at the end of a move. */
enum {
    COMBAT_MODE_NONE = 0,
    COMBAT_MODE_GUARD = 1,
    COMBAT_MODE_WAIT = 2
};

typedef struct combatant {
    int32_t object; /* world object handle */
    int side;       /* 0 = party, 1 = opponents */
    int hp, max_hp;
    int ac;
    int str, dex;
    int stats[6]; /* str, dex, con, int, wis, cha (power checks) */
    int level;
    int group; /* ds_rules_group (attack rate, THAC0) */
    int alive;
    int moved;       /* tiles moved this turn */
    int attacked;    /* no attacks left this turn */
    /* End-of-move stance chosen from the GUARD/WAIT/END TURN menu. Guard
     * holds position and improves AC until this actor's next turn; wait
     * moves the actor to the end of the round's order. */
    int mode;
    int attacks_num; /* attack rate: attacks_num/attacks_den per round */
    int attacks_den;
    int attacks_left; /* attacks still available this turn */
    int attack_credit; /* rate remainder carried between rounds */
    int initiative;
    /* Readied melee weapon from the item tables (0/0 = unarmed 1d6). */
    int weapon_dice, weapon_sides, weapon_bonus, weapon_hit;
    /* Readied missile weapon; range is in 10-ft map tiles. `missile_attacks`
     * is the weapon's own attacks-per-round column (IT1R `attacks`, 2e
     * missile rate); 0 = use the class rate. `missile_ammo_left` is the
     * remaining shots: -1 = unlimited (no ammo item present, e.g. a
     * scripted bow); otherwise a matching ammo stack's quantity (class bit
     * 8) or a thrown weapon's own quantity (class bit 0x10), counted down
     * per shot and blocking fire at 0. */
    int missile_dice, missile_sides, missile_bonus, missile_hit;
    int missile_range;
    int missile_attacks;
    int missile_ammo_left;
    int missile_thrown;      /* the weapon itself is thrown and is consumed */
    int missile_item;        /* pool index of the readied missile weapon */
    int saves[DS_SAVE_CATEGORIES]; /* saving throws by category */
    int spells[GPL_COMBAT_SPELLS]; /* spell/psionic ids the actor can cast */
    int nspells;
    /* Caster level of the class that can cast (a fighter/preserver uses the
     * preserver level, not the fighter one). 0 falls back to level. */
    int caster_level;
    /* Per casting class: id, level, spells per day (index 1..5) and how
     * many are spent this fight. slots_enforced is 0 for scripted/innate
     * casters. A fighter/preserver uses the preserver entry, never the
     * fighter level. */
    int caster_class[3];
    int caster_levels[3];
    int class_slots[3][6];
    int class_slots_used[3][6];
    int ncasters;
    int slots_enforced;
    /* Psionics spend PSP; max_psp 0 means unknown/scripted (unlimited). */
    int psp, max_psp;
    combat_effect effects[COMBAT_MAX_EFFECTS];
    int neffects;
    char name[GPL_WORLD_NAME_LEN];
} combatant;

typedef struct gpl_combat {
    engine_arena *arena;
    gpl_world *world;
    const ds1_items *items; /* optional: readied-weapon stats */
    combatant actors[COMBAT_MAX_ACTORS];
    int nactors;
    int order[COMBAT_MAX_ACTORS]; /* actor indices in initiative order */
    int turn_pos;                 /* index into order[] */
    int current;                  /* actor index, -1 when finished */
    int round;
    combat_result result;
    uint32_t rng;
    /* Combat-state word the original stashes before each to-hit
     * evaluation (fn_79d3c's [bp+0x14] -> es:[s*0x20+0x4a], override flags
     * 0x80/4/2). 0 here: every override is off. */
    unsigned state_flags;
    char log[COMBAT_MAX_LOG][COMBAT_LOG_LEN];
    int nlog;
    combat_event events[COMBAT_MAX_EVENTS];
    int nevents;
} gpl_combat;

gpl_combat *gpl_combat_create(engine_arena *arena, gpl_world *world);

/* Optional item tables for melee weapon dice. NULL (the default) keeps the
 * unarmed 1d6 + Strength placeholder. Call before gpl_combat_begin. */
void gpl_combat_set_items(gpl_combat *c, const ds1_items *items);

/* Start a fight between the given world objects. Party objects must already
 * be placed on the map (gpl_world_combat_place + positions). Returns 1 on
 * success, 0 when an object/party member is missing, -1 on bad arguments. */
int gpl_combat_begin(gpl_combat *c, const int32_t *party, int nparty,
                     const int32_t *foes, int nfoes);

int gpl_combat_active(const gpl_combat *c);
combat_result gpl_combat_result_of(const gpl_combat *c);
combatant *gpl_combat_current(gpl_combat *c);
int gpl_combat_is_party_turn(const gpl_combat *c);
int gpl_combat_round(const gpl_combat *c);

/* Player actions for the current combatant. move_step returns 1 when the
 * actor moved; attack returns 1 when the attack was made. */
int gpl_combat_move_step(gpl_combat *c, int dx, int dy);
int gpl_combat_attack(gpl_combat *c, int32_t target);
/* Attacks still available to the current actor this turn. */
int gpl_combat_attacks_left(const gpl_combat *c);

/* AC after active armour/shield/barkskin effects (descending). */
int gpl_combat_effective_ac(const gpl_combat *c, int32_t object);
/* Strength after Enhanced Strength effects. */
int gpl_combat_effective_str(const gpl_combat *c, int32_t object);
/* Caster level for a spell (the class that supplies that spell group). */
int gpl_combat_spell_caster_level(const gpl_combat *c, int32_t object,
                                  int spell_id);
/* Set an actor's attack rate (num/den per round; den > 0). Used at setup. */
void gpl_combat_set_attacks(combatant *a, int num, int den);
/* Attack the first adjacent opponent, if any; returns 1 when attacked. */
int gpl_combat_attack_nearest(gpl_combat *c);

/* Cast a spell from the current actor using the game's power table (the
 * damage/save/duration words). target is the preferred opponent for
 * single-target spells; area spells hit every living opponent. Special
 * effect bytes are applied when their meaning is known (hold at present).
 * Returns 1 when cast. */
int gpl_combat_cast(gpl_combat *c, int spell_id, int32_t target);

/* One combat ACTION, as the game's icon menus present it. This is the
 * engine's abstraction: the original has no numbered "options" to call -
 * the player clicks an icon (handler sub_7ff30, file 0x8027b, which turns
 * the mouse pixel DS:0369 >> 5 into an icon index; the groups themselves
 * are walked by sub_801d0) and the icon's id selects the action.
 *
 * The numbers below are OUR stable action ids, not the original's icon
 * ids. They exist so input (keys today, the icon grid later) has one entry
 * point. 1..8 = the eight directions (the app's arrow keys); 15 = end
 * turn. Everything else answers 0 until the icon grid and the spell,
 * attack and item actions are modelled.
 *
 * Returns 1 when the action took effect. */
enum {
    COMBAT_ACTION_N = 1,  /* the compass actions are 1..8, N..NW   */
    COMBAT_ACTION_END_TURN = 15
};
int gpl_combat_option(gpl_combat *c, int option);

/* Finish the current turn; opponents then act automatically until it is a
 * living party member's turn again (or the fight ends). */
void gpl_combat_end_turn(gpl_combat *c);
/* The original's end-of-move menu (GUARD, WAIT, END TURN). Both return 1
 * when the stance was taken and the turn advanced. */
int gpl_combat_guard(gpl_combat *c);
int gpl_combat_wait(gpl_combat *c);
void gpl_combat_run_enemies(gpl_combat *c);

/* Headless/auto play: the current party combatant acts with the same AI as
 * the opponents, then the enemies act. */
void gpl_combat_auto_turn(gpl_combat *c);

int gpl_combat_log_count(const gpl_combat *c);
const char *gpl_combat_log_line(const gpl_combat *c, int i);
int gpl_combat_actor_hp(const gpl_combat *c, int32_t object);

/* Presentation event queue (see combat_event). The queue holds every event
 * since the last gpl_combat_events_clear; the caller clears it once it has
 * played everything back, before asking for the next action. */
int gpl_combat_event_count(const gpl_combat *c);
const combat_event *gpl_combat_event_at(const gpl_combat *c, int i);
void gpl_combat_events_clear(gpl_combat *c);

/* Hide the sprites of fallen combatants. Deaths no longer clear the sprite in
 * apply_damage: the event playback can show the hit and the fall while the
 * body is still on the map, then reap it. Call after the last event played
 * (and after a headless auto fight) so corpses do not linger. */
void gpl_combat_reap(gpl_combat *c);

#endif
