/* tests/test_spell.c — the spell catalogue and the packed-word decoding.
 *
 * The expected numbers come from the printed spell text (SPIN descriptions
 * in RESOURCE.GFF and the Manual) cross-checked against the engine's own
 * 196-record table in DSUN.EXE at 0x41F70; see wiki/rules/spells.md.
 */
#include "engine/spell.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int dice_eq(const ds_dice *d, int count, int sides, int bonus)
{
    return d->count == count && d->sides == sides && d->bonus == bonus;
}

int main(void)
{
    ds_spell_info s;
    ds_dice d;
    int unit;

    assert(ds_spell_count() == 196);

    /* FIREBALL: 3rd level, 1d6 per caster level, save vs spells for half,
     * area effect (80 ft), no special effect byte. */
    assert(ds_spell_find(28, &s) == 1);
    assert(strcmp(s.name, "FIREBALL") == 0);
    assert(s.level == 3);
    assert(s.class_group == 0); /* preserver */
    assert(s.target == DS_SPELL_TARGET_POINT);
    assert(s.area == 80);
    assert(s.effect == 0);
    assert(s.effect_type == 0x0202); /* magic + fire */
    assert(ds_spell_is_area(&s));
    assert(s.aoe_id == 11); /* its own area id, record +23 */
    assert(ds_spell_save_category(&s) == DS_SAVE_SPELL);
    assert(s.save_modifier == 0);
    assert(ds_spell_damage_dice(&s, 9, &d) == 1);
    assert(dice_eq(&d, 9, 6, 0)); /* 9d6 */
    assert(ds_spell_damage_dice(&s, 1, &d) == 1);
    assert(dice_eq(&d, 1, 6, 0));

    /* Every area spell carries its own id in record +23: 47 of the 196
     * records hold 0..44 (0xffff-free range, id 19 unused, 9/10/22 shared
     * by two records each) and the other 149 hold 0xff. The id selects
     * per-spell area data, so two spells with the same target/area can
     * still differ - Lightning Bolt (id 13) is target 1 with area 40, so
     * its line comes from that data, not from the target field. */
    {
        int seen[256] = {0};
        int ids = 0, empty = 0, distinct = 0;
        for (int i = 0; i < ds_spell_count(); i++) {
            ds_spell_info all;
            assert(ds_spell_at(i, &all) == 1);
            if (all.aoe_id < 0) {
                empty++;
                continue;
            }
            assert(all.aoe_id <= 44);
            if (!seen[all.aoe_id]) {
                seen[all.aoe_id] = 1;
                distinct++;
            }
            ids++;
        }
        assert(ids == 47);
        assert(empty == 149);
        assert(distinct == 44);
        assert(!seen[19]);
    }

    /* MAGIC MISSILE: one missile per two levels, ((lvl+1)/2)d4+1. */
    assert(ds_spell_find(9, &s) == 1);
    assert(strcmp(s.name, "MAGIC MISSILE") == 0);
    assert(s.level == 1);
    assert(!ds_spell_is_area(&s));
    assert(ds_spell_save_category(&s) == -1); /* no save */
    assert(ds_spell_damage_dice(&s, 9, &d) == 1);
    assert(dice_eq(&d, 5, 4, 1)); /* 5d4+1 */
    assert(ds_spell_damage_dice(&s, 1, &d) == 1);
    assert(dice_eq(&d, 1, 4, 1));

    /* LIGHTNING BOLT: 1d6 per level, save vs spells, in its path. */
    assert(ds_spell_find(33, &s) == 1);
    assert(strcmp(s.name, "LIGHTNING BOLT") == 0);
    assert(ds_spell_damage_dice(&s, 9, &d) == 1);
    assert(dice_eq(&d, 9, 6, 0));
    assert(ds_spell_save_category(&s) == DS_SAVE_SPELL);

    /* BURNING HANDS: 1d3 plus 2 per level. */
    assert(ds_spell_find(2, &s) == 1);
    assert(ds_spell_damage_dice(&s, 3, &d) == 1);
    assert(dice_eq(&d, 1, 3, 6));

    /* FLAME ARROW: 5d6 (a divisor with no per-level scaling). */
    assert(ds_spell_find(29, &s) == 1);
    assert(ds_spell_damage_dice(&s, 9, &d) == 1);
    assert(dice_eq(&d, 5, 6, 0));

    /* WEB: save vs spells at -2, indefinite duration. */
    assert(ds_spell_find(25, &s) == 1);
    assert(ds_spell_save_category(&s) == DS_SAVE_SPELL);
    assert(s.save_modifier == -2);
    assert(s.duration_unit == -9999);
    assert(ds_spell_duration_dice(&s, 5, &d, &unit) == 0);

    /* HOLD PERSON: a HELD effect for 2 rounds per caster level. */
    assert(ds_spell_find(31, &s) == 1);
    assert(s.effect == 34);
    assert(ds_spell_effect_flags(34) & DS_EFFECT_HELD);
    assert(ds_spell_duration_dice(&s, 3, &d, &unit) == 1);
    assert(unit == 60); /* rounds */
    assert(dice_eq(&d, 0, 1, 6)); /* 0d1 + 2 per level */
    assert(ds_spell_effect_flags(0) == 0);
    assert(ds_spell_effect_flags(99) == 0);

    /* AC and resistance effect rules. */
    {
        const ds_effect_rule *r;
        r = ds_spell_effect_rule(2); /* ARMOR */
        assert(r && r->ac_set == 6);
        r = ds_spell_effect_rule(56); /* SPIRIT ARMOR */
        assert(r && r->ac_set == 4 && r->save_bonus == 3);
        r = ds_spell_effect_rule(57); /* BARKSKIN */
        assert(r && r->ac_per_levels == 4 && r->save_bonus == 1);
        r = ds_spell_effect_rule(60); /* MAGICAL VESTMENT */
        assert(r && r->ac_set == 5 && r->ac_per_levels == 3 &&
               r->ac_level_base == 5);
        r = ds_spell_effect_rule(53); /* IRONSKIN */
        assert(r && r->immune_physical);
        r = ds_spell_effect_rule(40); /* RESIST FIRE */
        assert(r && (r->halve & 2));
        assert(ds_spell_effect_implemented(2));
        assert(ds_spell_effect_implemented(40));
        assert(ds_spell_effect_implemented(53));
        assert(!ds_spell_effect_implemented(99));
        assert(ds_spell_effect_rule(99) == NULL);
    }

    /* FEAR: 1d1 + 1 per level rounds. */
    assert(ds_spell_find(44, &s) == 1);
    assert(s.effect == 17);
    assert(ds_spell_effect_flags(17) & DS_EFFECT_FEAR);
    assert(ds_spell_duration_dice(&s, 4, &d, &unit) == 1);
    assert(dice_eq(&d, 1, 1, 4));

    /* Handler-side dice transcribed from the SPIN text. */
    assert(ds_spell_find(72, &s) == 1);
    assert(s.handler == DS_SPELL_HANDLER_HEAL);
    assert(dice_eq(&s.handler_dice, 1, 8, 0));    /* Cure Light 1-8 */
    assert(ds_spell_damage_dice(&s, 9, &d) == 0);
    assert(ds_spell_find(113, &s) == 1);
    assert(s.handler == DS_SPELL_HANDLER_HEAL);
    assert(dice_eq(&s.handler_dice, 2, 8, 1));    /* Cure Serious 3-17 */
    assert(ds_spell_find(128, &s) == 1);
    assert(s.handler == DS_SPELL_HANDLER_HEAL);
    assert(dice_eq(&s.handler_dice, 3, 8, 3));    /* Cure Critical 6-27 */
    assert(ds_spell_find(152, &s) == 1);
    assert(s.handler == DS_SPELL_HANDLER_HEAL);
    assert(dice_eq(&s.handler_dice, 0, 0, 2)); /* Cell Adjustment: 2 HP */
    /* Psionic Blast: no printed die; the compiled handler takes a fifth of
     * the target's maximum hit points and never lands a killing hit. */
    assert(ds_spell_find(170, &s) == 1);
    assert(strcmp(s.name, "PSIONIC BLAST") == 0);
    assert(s.handler == DS_SPELL_HANDLER_PSIONIC_BLAST);
    assert(s.effect_type == 0x400); /* mental */
    assert(!ds_spell_damage_dice(&s, 9, &d)); /* no dice in the record */
    assert(ds_spell_find(9, &s) == 1);
    assert(s.handler == DS_SPELL_HANDLER_NONE);

    /* Vampiric Touch: 1d6 per two caster levels, drained to the caster. */
    assert(ds_spell_find(40, &s) == 1);
    assert(s.handler == DS_SPELL_HANDLER_DRAIN);
    assert(dice_eq(&s.handler_dice, 1, 6, 0));
    assert(s.handler_level_div == 2);
    assert(ds_spell_damage_dice(&s, 9, &d) == 0);

    /* Life Draining: a flat 1d6 drain. */
    assert(ds_spell_find(147, &s) == 1);
    assert(s.handler == DS_SPELL_HANDLER_DRAIN);
    assert(dice_eq(&s.handler_dice, 1, 6, 0));
    assert(s.handler_level_div == 0);

    /* Enhanced Strength: variable cost from the added points. */
    assert(ds_spell_find(154, &s) == 1);
    assert(s.handler == DS_SPELL_HANDLER_ENHANCE_STR);
    assert(s.handler_str_to == 24);
    assert(s.handler_cost_per_point == 2);
    assert(s.handler_upkeep_per_point == 1);
    assert(s.psp_cost == -1); /* "Varies" is computed by the handler */
    assert(s.psp_variable == DS_PSP_FIXED);

    /* Disintegrate: a failed save kills; Project Force adds the target AC. */
    assert(ds_spell_find(140, &s) == 1);
    assert(s.handler == DS_SPELL_HANDLER_SAVE_OR_DIE);
    assert(ds_spell_find(141, &s) == 1);
    assert(s.handler_add_ac == 1);
    assert(ds_spell_damage_dice(&s, 9, &d) == 1);
    assert(dice_eq(&d, 1, 6, 0));

    /* Psionics share the table but have no spell level; DETONATE's die is
     * handler-side (1-10). */
    assert(ds_spell_find(31, &s) == 1);
    assert(s.class_group == 0); /* preserver HOLD PERSON */
    assert(ds_spell_find(87, &s) == 1);
    assert(s.class_group == 1); /* cleric HOLD PERSON */
    assert(ds_spell_find(139, &s) == 1);
    assert(strcmp(s.name, "DETONATE") == 0);
    assert(s.level == 0);
    assert(s.class_group == -1); /* psionic */
    assert(s.handler == DS_SPELL_HANDLER_DAMAGE);
    assert(dice_eq(&s.handler_dice, 1, 10, 0));
    assert(ds_spell_damage_dice(&s, 9, &d) == 0);

    /* PSP costs from the Manual's power blocks. */
    assert(ds_spell_find(139, &s) == 1);
    assert(s.psp_cost == 18 && s.psp_maintenance == 0);
    assert(s.psp_score_ability == 2 && s.psp_score_mod == -3); /* Con -3 */
    assert(ds_spell_find(140, &s) == 1);
    assert(s.psp_score_ability == 4 && s.psp_score_mod == -4); /* Wis -4 */
    assert(ds_spell_find(162, &s) == 1);
    assert(s.psp_score_ability == 3 && s.psp_score_mod == -5); /* Int -5 */
    assert(ds_spell_find(169, &s) == 1);
    assert(s.psp_score_ability == 4 && s.psp_score_mod == -7); /* Wis -7 */
    assert(ds_spell_find(144, &s) == 1);
    assert(s.psp_cost == 7 && s.psp_maintenance == 5);
    assert(ds_spell_find(159, &s) == 1);
    assert(s.psp_cost == -1 && s.psp_maintenance == -1); /* Varies */
    assert(s.psp_variable == DS_PSP_DOMINATION);
    assert(ds_spell_find(160, &s) == 1);
    assert(s.psp_variable == DS_PSP_MASS_DOMINATION);
    assert(ds_spell_find(162, &s) == 1);
    assert(s.psp_cost == -1 && s.psp_maintenance == 5);
    assert(s.psp_variable == DS_PSP_INVISIBILITY);
    assert(ds_spell_find(169, &s) == 1);
    assert(s.psp_cost == 0 && s.psp_maintenance == 0);
    assert(ds_spell_find(28, &s) == 1);
    assert(s.psp_cost == 0 && s.psp_maintenance == 0);
    assert(s.psp_score_ability == -1);

    /* Stat powers keep their SPIN ids 249..255; innate records have no
     * SPIN id but are still reachable by index. */
    assert(ds_spell_find(249, &s) == 1);
    assert(strcmp(s.name, "RESTORE PSIONIC STRENGTH POINTS") == 0);
    assert(ds_spell_at(195, &s) == 1);
    assert(s.id == 0);
    assert(s.index == 195);

    assert(ds_spell_find(0, &s) == 0);
    assert(ds_spell_find(999, &s) == 0);
    assert(ds_spell_at(-1, &s) == 0);
    assert(ds_spell_at(196, &s) == 0);
    assert(strcmp(ds_spell_name(28), "FIREBALL") == 0);
    assert(strcmp(ds_spell_name(999), "?") == 0);

    printf("test_spell: OK\n");
    return 0;
}
