/* engine/combat.h — minimal turn-based combat for the arena encounter.
 *
 * The model is deliberately small and native: combatants sit on the world
 * tile grid, act in initiative order, may move up to three tiles and make
 * one melee attack per turn. It is deterministic (world LCG) so replays
 * reproduce every roll. Spells, ranged attacks, morale and XP are out of
 * scope; the formulas are isolated in roll_attack()/roll_damage().
 */
#ifndef ENGINE_COMBAT_H
#define ENGINE_COMBAT_H

#include "engine/arena.h"
#include "engine/gplworld.h"

#define COMBAT_MAX_ACTORS 16
#define COMBAT_MAX_LOG 32
#define COMBAT_LOG_LEN 96
#define COMBAT_MOVE_ALLOWANCE 3

typedef enum {
    COMBAT_ONGOING = 0,
    COMBAT_VICTORY,
    COMBAT_DEFEAT
} combat_result;

typedef struct combatant {
    int32_t object; /* world object handle */
    int side;       /* 0 = party, 1 = opponents */
    int hp, max_hp;
    int ac;
    int str, dex;
    int level;
    int alive;
    int moved;    /* tiles moved this turn */
    int attacked; /* attack used this turn */
    int initiative;
    int spells[4]; /* supported offensive spell ids (fireball etc.) */
    int nspells;
    char name[GPL_WORLD_NAME_LEN];
} combatant;

typedef struct gpl_combat {
    engine_arena *arena;
    gpl_world *world;
    combatant actors[COMBAT_MAX_ACTORS];
    int nactors;
    int order[COMBAT_MAX_ACTORS]; /* actor indices in initiative order */
    int turn_pos;                 /* index into order[] */
    int current;                  /* actor index, -1 when finished */
    int round;
    combat_result result;
    uint32_t rng;
    char log[COMBAT_MAX_LOG][COMBAT_LOG_LEN];
    int nlog;
} gpl_combat;

gpl_combat *gpl_combat_create(engine_arena *arena, gpl_world *world);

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
/* Attack the first adjacent opponent, if any; returns 1 when attacked. */
int gpl_combat_attack_nearest(gpl_combat *c);

/* Cast a supported offensive spell (fireball/lightning/magic missile) from
 * the current actor. target is the preferred opponent for single-target
 * spells; area spells hit every living opponent. Returns 1 when cast. */
int gpl_combat_cast(gpl_combat *c, int spell_id, int32_t target);

/* Finish the current turn; opponents then act automatically until it is a
 * living party member's turn again (or the fight ends). */
void gpl_combat_end_turn(gpl_combat *c);
void gpl_combat_run_enemies(gpl_combat *c);

/* Headless/auto play: the current party combatant acts with the same AI as
 * the opponents, then the enemies act. */
void gpl_combat_auto_turn(gpl_combat *c);

int gpl_combat_log_count(const gpl_combat *c);
const char *gpl_combat_log_line(const gpl_combat *c, int i);
int gpl_combat_actor_hp(const gpl_combat *c, int32_t object);

#endif
