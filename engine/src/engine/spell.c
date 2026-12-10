/* engine/src/engine/spell.c — decoded access to the ruleset's spell table.
 *
 * No spell numbers live here: the records come from the active ruleset
 * (engine/src/rules/spells_ds1.c for Dark Sun) and this file only decodes
 * the packed words and answers rules questions about them. The packing is
 * the game's own (wiki/rules/spells.md).
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/spell.h"
#include "engine/ruleset.h"

#include <string.h>

const ds_spells *ds_spells_active(void)
{
    const ds_ruleset *rs = ds_rules_active();
    if (rs && rs->spells)
        return rs->spells;
    return &ds_spells_ds1;
}

static int in_range(const ds_spells *set, int index)
{
    return set && index >= 0 && index < set->count;
}

static int16_t rd16(const uint8_t *p)
{
    return (int16_t)(uint16_t)(p[0] | (p[1] << 8));
}

static int decode(const ds_spells *set, int index, ds_spell_info *out)
{
    const uint8_t *r;
    int i;
    if (!in_range(set, index) || !out)
        return 0;
    r = set->records[index];
    memset(out, 0, sizeof(*out));
    out->index = index;
    out->id = set->ids ? set->ids[index] : 0;
    out->name = set->names && set->names[index] ? set->names[index] : "?";
    out->level = set->levels && index < set->level_count
                     ? set->levels[index]
                     : 0;
    out->class_group = -1;
    if (out->id >= 1 && out->id <= 138)
        out->class_group = set->first_cleric_spell > 0 &&
                                   out->id >= set->first_cleric_spell
                               ? 1
                               : 0;
    out->range = rd16(r + 1);
    out->range_per_level = r[3];
    out->duration_dice = r[4] & 0x0F;
    out->duration_sides = (r[4] >> 4) & 0x0F;
    out->duration_per_level = r[5] | (r[6] << 8);
    out->duration_unit = rd16(r + 7);
    out->area = (uint16_t)(r[9] | (r[10] << 8));
    out->area_per_level = r[11];
    out->target = r[12];
    /* word +17: the record flags. 0x8000 = a successful save halves the
     * damage; a clear bit means the save cancels it (the original sets the
     * damage percentage to 0). */
    out->special = (uint16_t)(r[17] | (r[18] << 8));
    out->hit = rd16(r + 20);
    out->aoe_id = (int8_t)r[23];
    out->effect = (int8_t)r[25];
    out->effect_type = (uint16_t)(r[26] | (r[27] << 8));
    out->damage = (uint32_t)r[28] | ((uint32_t)r[29] << 8) |
                  ((uint32_t)r[30] << 16) | ((uint32_t)r[31] << 24);
    /* The save type lives in the damage word's high byte; the low bit is
     * the "savable" flag. */
    out->save_modifier = (int8_t)((r[31] >> 1) & 0x0F);
    if (out->save_modifier >= 8)
        out->save_modifier -= 16;
    out->save = (r[31] & 1) ? (r[31] >> 5) : DS_SPELL_SAVE_NONE;
    out->psp_score_ability = -1;
    for (i = 0; set->handlers && i < set->handler_count; i++) {
        if (set->handlers[i].id == out->id) {
            out->handler = set->handlers[i].kind;
            out->handler_dice = set->handlers[i].dice;
            out->handler_level_div = set->handlers[i].level_div;
            out->handler_add_ac = set->handlers[i].add_target_ac;
            out->handler_str_to = set->handlers[i].str_to;
            out->handler_cost_per_point = set->handlers[i].cost_per_point;
            out->handler_upkeep_per_point = set->handlers[i].upkeep_per_point;
            break;
        }
    }
    for (i = 0; set->psi_costs && i < set->psi_cost_count; i++) {
        if (set->psi_costs[i].id == out->id) {
            out->psp_cost = set->psi_costs[i].initial;
            out->psp_maintenance = set->psi_costs[i].maintenance;
            out->psp_score_ability = set->psi_costs[i].ability;
            out->psp_score_mod = set->psi_costs[i].ability_mod;
            out->psp_variable = set->psi_costs[i].variable;
            break;
        }
    }
    return 1;
}

int ds_spell_count(void)
{
    const ds_spells *set = ds_spells_active();
    return set ? set->count : 0;
}

int ds_spell_find(int id, ds_spell_info *out)
{
    const ds_spells *set = ds_spells_active();
    int i;
    if (!set || !set->ids)
        return 0;
    if (id <= 0)
        return 0;
    for (i = 0; i < set->count; i++)
        if (set->ids[i] == id)
            return decode(set, i, out);
    return 0;
}

int ds_spell_at(int index, ds_spell_info *out)
{
    return decode(ds_spells_active(), index, out);
}

const char *ds_spell_name(int id)
{
    ds_spell_info info;
    return ds_spell_find(id, &info) ? info.name : "?";
}

int ds_spell_is_area(const ds_spell_info *s)
{
    if (!s || s->area <= 0)
        return 0;
    return s->target == DS_SPELL_TARGET_POINT ||
           s->target == DS_SPELL_TARGET_WALL ||
           s->target == DS_SPELL_TARGET_CONE;
}

int ds_spell_damage_dice(const ds_spell_info *s, int caster_level,
                         ds_dice *out)
{
    uint32_t w;
    int plus, dice_plus, div, dice, sides, scale;
    if (!s || !out)
        return 0;
    memset(out, 0, sizeof(*out));
    if (caster_level < 1)
        caster_level = 1;
    w = s->damage;
    plus = (int)(w & 0x1F);
    dice_plus = (int)((w >> 5) & 0x07);
    div = (int)((w >> 8) & 0x07);
    dice = (int)((w >> 11) & 0x1F);
    sides = (int)((w >> 16) & 0x0F);
    scale = (int)((w >> 20) & 0x0F);
    if (sides <= 0)
        return 0;
    out->sides = sides;
    if (div == 0) {
        /* flat dice + flat bonus */
        out->count = dice;
        out->bonus = plus;
    } else if (div == 1) {
        /* one die per caster level, plus a per-level bonus */
        out->count = dice_plus * caster_level + dice;
        out->bonus = plus * caster_level;
    } else if (scale) {
        /* grouped per level: ((level + dice_plus) / div) dice */
        out->count = (caster_level + dice_plus) / div;
        out->bonus = plus;
    } else {
        /* flat dice despite the divisor (Flame Arrow 5d6) */
        out->count = dice_plus;
        out->bonus = plus;
    }
    if (out->count < 0)
        out->count = 0;
    return out->count > 0 || out->bonus != 0;
}

int ds_spell_duration_dice(const ds_spell_info *s, int caster_level,
                           ds_dice *out, int *unit)
{
    if (!s || !out)
        return 0;
    memset(out, 0, sizeof(*out));
    if (caster_level < 1)
        caster_level = 1;
    out->count = s->duration_dice;
    out->sides = s->duration_sides;
    out->bonus = s->duration_per_level * caster_level;
    if (unit)
        *unit = s->duration_unit;
    return out->count > 0 || out->bonus != 0;
}

int ds_spell_save_category(const ds_spell_info *s)
{
    if (!s)
        return -1;
    switch (s->save) {
    case DS_SPELL_SAVE_POISON:
    case DS_SPELL_SAVE_PARALYZE:
    case DS_SPELL_SAVE_DEATH:
        return DS_SAVE_PARALYZATION;
    case DS_SPELL_SAVE_WAND:
        return DS_SAVE_ROD;
    case DS_SPELL_SAVE_PETRIFY:
        return DS_SAVE_PETRIFICATION;
    case DS_SPELL_SAVE_BREATH:
        return DS_SAVE_BREATH;
    case DS_SPELL_SAVE_SPELL:
    case DS_SPELL_SAVE_MAGIC:
        return DS_SAVE_SPELL;
    default:
        return -1;
    }
}

const ds_effect_rule *ds_spell_effect_rule(int effect)
{
    const ds_spells *set = ds_spells_active();
    int i;
    if (!set || !set->effect_rules)
        return NULL;
    for (i = 0; i < set->effect_rule_count; i++)
        if (set->effect_rules[i].effect == effect)
            return &set->effect_rules[i];
    return NULL;
}

unsigned ds_spell_effect_flags(int effect)
{
    const ds_effect_rule *r = ds_spell_effect_rule(effect);
    return r ? r->flags : 0;
}

int ds_spell_effect_implemented(int effect)
{
    const ds_effect_rule *r = ds_spell_effect_rule(effect);
    if (!r)
        return 0;
    if (r->flags & DS_EFFECT_IMPLEMENTED_FLAGS)
        return 1;
    return r->ac_set != 0 || r->ac_bonus != 0 || r->ac_per_levels != 0 ||
           r->save_bonus != 0 || r->halve != 0 || r->immune_physical != 0 ||
           r->charge_dice != 0 || r->block_spell_level != 0;
}
