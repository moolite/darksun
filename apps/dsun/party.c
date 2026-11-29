/* party.c — Clay party page as an overlay window over the live party.
 *
 * The composition is ours, the skin is the original interface art: the ui_skin
 * kit rebuilds the BMP 10000 character sheet from native corners and tiled
 * edge strips over a flat card (its bottom plaque carries the name), and BMP
 * 20000+figure are the faces. The window floats over the still-rendered
 * world; the HUD's left band is its member selector.
 */
#include "party.h"

#include "clay.h"

#include "engine/spell.h"
#include "engine/uicmd_clay.h"

#include "ui_canvas.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The page is an overlay window over the world; the HUD's left band is its
 * roster/selector. The BMP 10000 sheet is centered in the visible world
 * (32..352) with the STATS/SPELLS tabs above and the hint below. */
#define WINDOW_X 96
#define WINDOW_Y 35
#define WINDOW_W 192
#define WINDOW_H 145
#define WINDOW_B (WINDOW_Y + WINDOW_H)

/* Character sheet (BMP 10000, 210x116). The bottom 30 source rows hold the
 * plaque, so the name sits in the same place at any panel height. */
#define PANEL_X WINDOW_X
#define PANEL_Y WINDOW_Y
#define PANEL_W WINDOW_W
#define PANEL_H WINDOW_H
#define PANEL_L 26
#define PANEL_T 22
#define PANEL_R 26
#define PANEL_B 30
#define IN_X (PANEL_X + PANEL_L)
#define IN_Y (PANEL_Y + PANEL_T)
#define IN_W (PANEL_W - PANEL_L - PANEL_R)
#define IN_H (PANEL_H - PANEL_T - PANEL_B)
/* DOS 320x200 on a 4:3 display stretches y by 1.2; the original figure
 * therefore reads taller than the raw sprite.  Keep that proportion in
 * the sheet: source 48x95 -> 39x93 (1/1.2 width), centred in a 48 px slot. */
#define PORTRAIT_W 39
#define PORTRAIT_H 93
/* The wider canvas widens the sheet; keep the portrait/stat pair centred
 * in its interior instead of hugging the left relief. */
#define PORTRAIT_X (IN_X + 26)
#define STATS_X (PORTRAIT_X + PORTRAIT_W + 4)
#define STAT_LINE 9 /* game px between stat lines */
#define STAT_GAP 2  /* extra gap after HP/AC/LV/PSP */
#define PLATE_Y (PANEL_Y + PANEL_H - 20)

/* Detail page switch (tabs above the window) and the spell list's geometry.
 * The spell page scrolls by whole rows inside the sheet interior; the
 * scrollbar sits in the right gutter and the rows are clipped horizontally
 * too (long names). */
#define TAB_Y 21
#define TAB_H 13
#define TAB_STATS_X (WINDOW_X + 8)
#define TAB_STATS_W 34
#define TAB_SPELLS_X (TAB_STATS_X + 38)
#define TAB_SPELLS_W 42
#define HINT_Y (WINDOW_B + 4)
#define SPELL_HEAD_H 11 /* school heading row */
#define SPELL_LINE_H 10 /* level label / spell row */
#define SPELL_TOP 2     /* top inset (vector heading ink clears the clip) */
#define SPELL_LEFT 2    /* left inset inside the sheet interior */
#define SPELL_GAP 5     /* right gutter (scrollbar) */
#define SPELL_PAGE 5    /* PageUp/PageDown rows */
#define SPELL_VIEW_H (IN_H - SPELL_TOP)
#define SPELL_LIST_W (IN_W - SPELL_LEFT - SPELL_GAP)

#define C_BG 17
#define C_BORDER 25
#define C_TEXT 26
#define C_ACCENT 45

static int party_z = 1;

static const Clay_Color PARTY_CLEAR = {0, 0, 0, 0};

static const res_bitmap *art_bmp(const uiart *a, int id)
{
    const uiart_sprite *s = uiart_get(a, UIART_BMP, id);
    if (!s || !s->ok || !s->bm.px)
        return NULL;
    return &s->bm;
}

/* Resolve the original art once; the caller may have loaded it after init. */
static void skin_load(party_ui *p)
{
    if (!p || !p->art)
        return;
    p->bg = art_bmp(p->art, 13001);
    p->bg_art = (ui_nine_slice){p->bg, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    ui_skin_load(&p->skin, p->art);
}

static Clay_String clay_str(const char *s);

static void put_line(const char *s, int x, int y, Clay_Color color, int z,
                     int *id)
{
    if (!s || !*s)
        return;
    CLAY(CLAY_IDI("party_line", (*id)++),
         {.layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
          .floating = {.offset = {(float)(x * party_z), (float)(y * party_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
        CLAY_TEXT(clay_str(s),
                  CLAY_TEXT_CONFIG({.textColor = color,
                                    .fontId = UI_CMD_FONT_BODY,
                                    .fontSize = 9,
                                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

static Clay_String clay_str(const char *s)
{
    Clay_String out;
    out.isStaticallyAllocated = false;
    out.length = s ? (int32_t)strlen(s) : 0;
    out.chars = s ? s : "";
    return out;
}

/* --- spell page model -------------------------------------------------
 * The known lists are CHARSAVE's SPST (spell ids 1..138, slot = id - 1) and
 * PSST (power ids 139..172, slot = id - 139). The page is grouped by school
 * and then by spell level: the school heading, a label per level that has
 * known spells, then the spells in catalogue/id order. Psionic powers have
 * no spell level, so they sit directly under the PSIONICS heading. */

static int spell_line_h(int kind)
{
    return kind == PARTY_SPELL_SCHOOL ? SPELL_HEAD_H : SPELL_LINE_H;
}

static void spell_push(party_member_view *v, int kind, int level,
                       const char *text)
{
    party_spell_line *l;
    if (!v || v->nspell >= PARTY_SPELL_LINES)
        return;
    l = &v->spell[v->nspell++];
    l->kind = (uint8_t)kind;
    l->level = (uint8_t)level;
    snprintf(l->text, sizeof(l->text), "%s", text ? text : "?");
}

/* The priest label follows the member's casting class; a druid's spells are
 * clerical in the rules but the sheet should say DRUID. */
static const char *priest_school(const gpl_party_member *m)
{
    int i;
    for (i = 0; i < 3; i++)
        if (m->classes[i] == 8)
            return "DRUID";
    return "CLERIC";
}

/* The catalogue's level per SPST slot is fixed for the process (the ruleset
 * does not change), so cache it once: the page is rebuilt every frame and
 * the known lists can carry a whole class list. */
static int spell_level_of(int slot)
{
    static uint8_t levels[GPL_SPELL_SLOTS];
    static int ready;
    if (!ready) {
        int i;
        for (i = 0; i < GPL_SPELL_SLOTS; i++) {
            ds_spell_info si;
            levels[i] = ds_spell_at(i, &si) ? (uint8_t)si.level : 0;
        }
        ready = 1;
    }
    return slot >= 0 && slot < GPL_SPELL_SLOTS ? levels[slot] : 0;
}

/* One spell school's slots: [first_slot, last_slot) index SPST and map to
 * ds_spell_at(slot). Only levels with at least one known spell get a label. */
static void build_spell_school(party_member_view *v, const gpl_party_member *m,
                               int first_slot, int last_slot,
                               const char *school)
{
    int level, i, any;
    for (i = first_slot; i < last_slot; i++)
        if (m->spell_known[i])
            break;
    if (i >= last_slot)
        return;
    spell_push(v, PARTY_SPELL_SCHOOL, 0, school);
    for (level = 1; level <= 9; level++) {
        any = 0;
        for (i = first_slot; i < last_slot; i++)
            if (m->spell_known[i] && spell_level_of(i) == level) {
                any = 1;
                break;
            }
        if (!any)
            continue;
        {
            char label[16];
            snprintf(label, sizeof(label), "LEVEL %d", level);
            spell_push(v, PARTY_SPELL_LEVEL, level, label);
        }
        for (i = first_slot; i < last_slot; i++) {
            ds_spell_info si;
            if (!m->spell_known[i] || spell_level_of(i) != level ||
                !ds_spell_at(i, &si))
                continue;
            spell_push(v, PARTY_SPELL_ITEM, level, si.name);
        }
    }
}

static void build_psi_school(party_member_view *v, const gpl_party_member *m)
{
    int i, any = 0;
    for (i = 0; i < GPL_PSI_SLOTS; i++)
        if (m->psi_known[i]) {
            any = 1;
            break;
        }
    if (!any)
        return;
    spell_push(v, PARTY_SPELL_SCHOOL, 0, "PSIONICS");
    for (i = 0; i < GPL_PSI_SLOTS; i++) {
        ds_spell_info si;
        if (!m->psi_known[i] || !ds_spell_at(138 + i, &si))
            continue;
        spell_push(v, PARTY_SPELL_ITEM, 0, si.name);
    }
}

static void build_spell_lines(party_member_view *v, const gpl_party_member *m)
{
    /* priest spells are ids 70..138 (BLESS is the catalogue's first); the
     * ids before that are the preserver list, psionics are PSST */
    build_spell_school(v, m, 69, GPL_SPELL_SLOTS, priest_school(m));
    build_spell_school(v, m, 0, 69, "PRESERVER");
    build_psi_school(v, m);
}

/* --- spell page scrolling -------------------------------------------- */

static const party_member_view *selected_view(const party_ui *p)
{
    if (!p || p->selected < 0 || p->selected >= p->count)
        return NULL;
    return &p->member[p->selected];
}

static int spell_total_h(const party_member_view *v)
{
    int i, h = 0;
    if (!v)
        return 0;
    for (i = 0; i < v->nspell; i++)
        h += spell_line_h(v->spell[i].kind);
    return h;
}

static int spell_before_h(const party_member_view *v, int line)
{
    int i, h = 0;
    if (!v)
        return 0;
    for (i = 0; i < line && i < v->nspell; i++)
        h += spell_line_h(v->spell[i].kind);
    return h;
}

/* The first row that still fits the last page: the largest useful scroll. */
static int spell_max_scroll(const party_member_view *v)
{
    int total = spell_total_h(v), used = 0, i;
    if (total <= SPELL_VIEW_H)
        return 0;
    for (i = v->nspell - 1; i >= 0; i--) {
        used += spell_line_h(v->spell[i].kind);
        if (used > SPELL_VIEW_H)
            return i + 1;
    }
    return 0;
}

static void spell_clamp(party_ui *p)
{
    const party_member_view *v = selected_view(p);
    int max = v ? spell_max_scroll(v) : 0;
    if (p->spell_scroll > max)
        p->spell_scroll = max;
    if (p->spell_scroll < 0)
        p->spell_scroll = 0;
}

static void spell_scroll_by(party_ui *p, int delta)
{
    p->spell_scroll += delta;
    spell_clamp(p);
}

static int spell_thumb_h(int total)
{
    int th = total > 0 ? SPELL_VIEW_H * SPELL_VIEW_H / total : SPELL_VIEW_H;
    if (th < 6)
        th = 6;
    if (th > SPELL_VIEW_H)
        th = SPELL_VIEW_H;
    return th;
}

static int spell_thumb_y(const party_member_view *v, int scroll)
{
    int total = spell_total_h(v), th, before, denom, off;
    if (total <= SPELL_VIEW_H)
        return IN_Y + SPELL_TOP;
    th = spell_thumb_h(total);
    before = spell_before_h(v, scroll);
    denom = total - SPELL_VIEW_H;
    off = denom > 0 ? before * (SPELL_VIEW_H - th) / denom : 0;
    if (off > SPELL_VIEW_H - th)
        off = SPELL_VIEW_H - th;
    return IN_Y + SPELL_TOP + off;
}

void party_ui_init(party_ui *p, const res_bitmap *chrome, const uiart *art)
{
    if (!p)
        return;
    memset(p, 0, sizeof(*p));
    p->art = art;
    p->chrome = (ui_nine_slice){chrome, 12, 8, 12, 8, 1, 0, 0, 320, 58, 0};
    skin_load(p);
}

void party_ui_close(party_ui *p)
{
    if (p)
        p->open = 0;
}

void party_ui_refresh(party_ui *p, const gpl_world *w)
{
    static const char *labels[6] = {"STR", "DEX", "CON", "INT", "WIS", "CHA"};
    int i;
    if (!p)
        return;
    p->count = 0;
    if (!w)
        return;
    for (i = 0; i < w->nparty && i < PARTY_UI_MAX; i++) {
        const gpl_party_member *m = &w->party[i];
        party_member_view *v = &p->member[p->count];
        int k;
        memset(v, 0, sizeof(*v));
        v->name = m->name;
        v->hp = m->hp;
        v->max_hp = m->max_hp > 0 ? m->max_hp : m->hp;
        v->ac = m->ac;
        v->level = m->level;
        v->psp = m->psp;
        v->max_psp = m->max_psp;
        v->main = m->main;
        v->dead = m->hp <= 0;
        v->figure = m->figure;
        memcpy(v->stats, m->stats, sizeof(v->stats));
        v->nhead = 0;
        snprintf(v->head[v->nhead++], sizeof(v->head[0]), "HP %d/%d", v->hp,
                 v->max_hp);
        snprintf(v->head[v->nhead++], sizeof(v->head[0]), "AC %d", v->ac);
        if (v->level > 0)
            snprintf(v->head[v->nhead++], sizeof(v->head[0]), "LV %d",
                     v->level);
        if (v->max_psp > 0)
            snprintf(v->head[v->nhead++], sizeof(v->head[0]), "PSP %d/%d",
                     v->psp, v->max_psp);
        build_spell_lines(v, m);
        for (k = 0; k < 6; k++)
            snprintf(v->stat[k], sizeof(v->stat[k]), "%s %d", labels[k],
                     v->stats[k]);
        if (p->art && m->figure >= 0 && m->figure <= 13) {
            const uiart_sprite *sp =
                uiart_get(p->art, UIART_BMP, 20000 + m->figure);
            if (sp && sp->ok && sp->bm.px) {
                const res_bitmap *bm = &sp->bm;
                int sw = bm->w < 32 ? bm->w : 32;
                int sh = bm->h < 32 ? bm->h : 32;
                v->figure_bm = bm;
                v->face = (ui_nine_slice){bm, 0,  0,  0, 0, 0, (bm->w - sw) / 2,
                                          0,  sw, sh, 0};
            }
        }
        p->count++;
    }
    if (p->selected >= p->count)
        p->selected = p->count > 0 ? p->count - 1 : 0;
    spell_clamp(p);
}

void party_ui_open(party_ui *p, const gpl_world *w)
{
    const char *scroll;
    if (!p)
        return;
    p->open = 1;
    p->selected = 0;
    if (w) {
        int i;
        for (i = 0; i < w->nparty && i < PARTY_UI_MAX; i++)
            if (w->party[i].main) {
                p->selected = i;
                break;
            }
    }
    /* the shots/parity harness can open straight on the spell page and at a
     * scrolled offset; interactive use starts on the sheet */
    p->spell_view = getenv("DSUN_PARTY_SPELLS") != NULL;
    p->spell_scroll = 0;
    party_ui_refresh(p, w);
    scroll = getenv("DSUN_PARTY_SPELL_SCROLL");
    if (scroll)
        p->spell_scroll = atoi(scroll);
    spell_clamp(p);
    fprintf(stderr, "dsun: party view open (%d members)\n", p->count);
}

static void party_select(party_ui *p, int idx)
{
    if (!p || idx < 0 || idx >= p->count || idx == p->selected)
        return;
    p->selected = idx;
    p->spell_scroll = 0;
}

void party_ui_select(party_ui *p, int idx)
{
    party_select(p, idx);
}

int party_ui_input(party_ui *p, uint32_t pressed, int wheel)
{
    if (!p || !p->open)
        return 0;
    if (pressed & ENGINE_BTN_CANCEL)
        return 1;
    if (pressed & ENGINE_BTN_SPELLS) {
        p->spell_view = !p->spell_view;
        spell_clamp(p);
    }
    if (pressed & ENGINE_BTN_UP)
        party_select(p, p->selected - 1);
    if (pressed & ENGINE_BTN_DOWN)
        party_select(p, p->selected + 1);
    if (p->spell_view) {
        if (pressed & ENGINE_BTN_PAGE_UP)
            spell_scroll_by(p, -SPELL_PAGE);
        if (pressed & ENGINE_BTN_PAGE_DOWN)
            spell_scroll_by(p, SPELL_PAGE);
        if (wheel)
            spell_scroll_by(p, -wheel * 3);
    }
    return 0;
}

int party_ui_click(party_ui *p, int mx, int my)
{
    if (!p || !p->open)
        return 0;
    /* page tabs above the window */
    if (my >= TAB_Y && my < TAB_Y + TAB_H) {
        if (mx >= TAB_STATS_X && mx < TAB_STATS_X + TAB_STATS_W) {
            p->spell_view = 0;
            return 1;
        }
        if (mx >= TAB_SPELLS_X && mx < TAB_SPELLS_X + TAB_SPELLS_W) {
            p->spell_view = 1;
            spell_clamp(p);
            return 1;
        }
    }
    /* the scrollbar gutter: page towards the click, away from the thumb */
    if (p->spell_view && mx >= IN_X + IN_W - 4 && mx < IN_X + IN_W &&
        my >= IN_Y + SPELL_TOP && my < IN_Y + SPELL_TOP + SPELL_VIEW_H) {
        const party_member_view *v = selected_view(p);
        int total = spell_total_h(v);
        if (v && total > SPELL_VIEW_H) {
            int th = spell_thumb_h(total);
            int ty = spell_thumb_y(v, p->spell_scroll);
            if (my < ty)
                spell_scroll_by(p, -SPELL_PAGE);
            else if (my >= ty + th)
                spell_scroll_by(p, SPELL_PAGE);
        }
        return 1;
    }
    if (mx >= WINDOW_X && mx < WINDOW_X + WINDOW_W && my >= WINDOW_Y &&
        my < WINDOW_Y + WINDOW_H)
        return 1;
    return 0;
}

static void put_rect(int x, int y, int w, int h, Clay_Color fill,
                     Clay_Color border, int z, int *id)
{
    CLAY(CLAY_IDI("party_r", (*id)++),
         {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(w * party_z)),
                                CLAY_SIZING_FIXED((float)(h * party_z))}},
          .backgroundColor = fill,
          .border = {.color = border,
                     .width = (Clay_BorderWidth){border.a ? party_z : 0,
                                                 border.a ? party_z : 0,
                                                 border.a ? party_z : 0,
                                                 border.a ? party_z : 0, 0}},
          .floating = {.offset = {(float)(x * party_z), (float)(y * party_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

static void custom_art(int x, int y, int w, int h, const ui_nine_slice *ns,
                       int z, int *id)
{
    if (!ns || !ns->image)
        return;
    CLAY(CLAY_IDI("party_art", (*id)++),
         {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(w * party_z)),
                                CLAY_SIZING_FIXED((float)(h * party_z))}},
          .custom = {.customData = (void *)ns},
          .floating = {.offset = {(float)(x * party_z), (float)(y * party_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

static void spell_row(const party_spell_line *l, Clay_Color border,
                      Clay_Color text, Clay_Color accent, int *id)
{
    int h = spell_line_h(l->kind);
    int title = l->kind == PARTY_SPELL_SCHOOL;
    int level = l->kind == PARTY_SPELL_LEVEL;
    CLAY(CLAY_IDI("party_spell_row", (*id)++),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                CLAY_SIZING_FIXED((float)(h * party_z))},
                     .padding = {.left = (l->kind == PARTY_SPELL_ITEM ? 8 : 0) *
                                         party_z},
                     .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
          .border = {.color = border,
                     .width =
                         (Clay_BorderWidth){0, 0, 0, level ? party_z : 0, 0}}})
    {
        CLAY_TEXT(clay_str(l->text),
                  CLAY_TEXT_CONFIG(
                      {.textColor = title ? accent : text,
                       .fontId = title ? UI_CMD_FONT_TITLE : UI_CMD_FONT_BODY,
                       .fontSize = title ? 8 : 9,
                       .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

/* The spell page: a whole-row scroll panel clipped to the sheet interior.
 * Only the rows that fit are emitted, so the page never overflows the panel;
 * the clip still cuts long spell names at the interior edge. */
static void build_spell_panel(party_ui *p, const party_member_view *v,
                              Clay_Color border, Clay_Color text,
                              Clay_Color accent, int *id)
{
    int i, used = 0, total;
    if (!v)
        return;
    if (v->nspell == 0) {
        put_line("NO SPELLS", IN_X + 10, IN_Y + 40, text, 4, id);
        return;
    }
    CLAY(CLAY_ID("party_spell_list"),
         {.layout = {.sizing = {CLAY_SIZING_FIXED(SPELL_LIST_W * party_z),
                                CLAY_SIZING_FIXED(SPELL_VIEW_H * party_z)},
                     .layoutDirection = CLAY_TOP_TO_BOTTOM},
          .clip = {.horizontal = true, .vertical = true},
          .floating = {.offset = {(float)((IN_X + SPELL_LEFT) * party_z),
                                  (float)((IN_Y + SPELL_TOP) * party_z)},
                       .zIndex = 4,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
        for (i = p->spell_scroll; i < v->nspell; i++) {
            const party_spell_line *l = &v->spell[i];
            int h = spell_line_h(l->kind);
            if (used + h > SPELL_VIEW_H)
                break;
            spell_row(l, border, text, accent, id);
            used += h;
        }
    }
    total = spell_total_h(v);
    if (total > SPELL_VIEW_H) {
        int th = spell_thumb_h(total);
        int ty = spell_thumb_y(v, p->spell_scroll);
        put_rect(IN_X + IN_W - 2, IN_Y + SPELL_TOP, 1, SPELL_VIEW_H, border,
                 PARTY_CLEAR, 5, id);
        put_rect(IN_X + IN_W - 3, ty, 3, th, accent, PARTY_CLEAR, 5, id);
    }
}

void party_ui_build(party_ui *p, const engine_palette *pal, int mouse_x,
                    int mouse_y, int zoom)
{
    Clay_Color bg, border, text, accent;
    party_member_view *sel;
    int i, id = 0;

    if (!p || !p->open || !pal)
        return;
    party_z = zoom > 0 ? zoom : 1;
    bg = ui_clay_color(pal, C_BG);
    border = ui_clay_color(pal, C_BORDER);
    text = ui_clay_color(pal, C_TEXT);
    accent = ui_clay_color(pal, C_ACCENT);
    skin_load(p);
    sel = p->selected >= 0 && p->selected < p->count ? &p->member[p->selected]
                                                     : NULL;
    p->has_portrait = 0;
    if (sel && sel->figure_bm && sel->figure_bm->px) {
        const res_bitmap *bm = sel->figure_bm;
        p->portrait = (ui_nine_slice){bm, 0, 0, 0, 0, 0, 0, 0, bm->w, bm->h, 0};
        p->has_portrait = 1;
    }
    if (p->count > 0)
        snprintf(p->hint, sizeof(p->hint), "%d/%d  S %s  C CLOSE",
                 p->selected + 1, p->count, p->spell_view ? "STATS" : "SPELLS");
    else
        snprintf(p->hint, sizeof(p->hint), "C CLOSE");

    CLAY(CLAY_ID("party_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
          .backgroundColor = {0, 0, 0, 0}})
    {
        /* the overlay window: the original BMP 10000 sheet centered in the
         * visible world, over the still-rendered world view */
        if (!ui_skin_panel(&p->skin, WINDOW_X, WINDOW_Y, WINDOW_W, WINDOW_H, bg,
                           party_z, 1, &id))
            put_rect(WINDOW_X, WINDOW_Y, WINDOW_W, WINDOW_H, bg, border, 1,
                     &id);

        /* page tabs above the window */
        put_line("STATS", TAB_STATS_X, TAB_Y + 1, p->spell_view ? text : accent,
                 4, &id);
        put_line("SPELLS", TAB_SPELLS_X, TAB_Y + 1,
                 p->spell_view ? accent : text, 4, &id);
        if (p->spell_view)
            put_rect(TAB_SPELLS_X, TAB_Y + 11, TAB_SPELLS_W, 1, accent,
                     PARTY_CLEAR, 4, &id);
        else
            put_rect(TAB_STATS_X, TAB_Y + 11, TAB_STATS_W, 1, accent,
                     PARTY_CLEAR, 4, &id);

        /* hint below the window */
        put_line(p->hint, WINDOW_X + 8, HINT_Y, text, 3, &id);

        if (p->spell_view) {
            build_spell_panel(p, sel, border, text, accent, &id);
        } else {
            if (p->has_portrait)
                custom_art(PORTRAIT_X, IN_Y, PORTRAIT_W, PORTRAIT_H,
                           &p->portrait, 3, &id);
            if (sel) {
                int sy = IN_Y;
                /* Fixed game-pixel line positions: the Clay text box height
                 * can differ from the vector face at some window scales, so
                 * the sheet must not depend on the layout stacking the
                 * lines. */
                for (i = 0; i < sel->nhead; i++) {
                    put_line(sel->head[i], STATS_X, sy, text, 3, &id);
                    sy += STAT_LINE;
                }
                sy += STAT_GAP;
                for (i = 0; i < 6; i++) {
                    put_line(sel->stat[i], STATS_X, sy, text, 3, &id);
                    sy += STAT_LINE;
                }
            }
        }

        if (sel) {
            CLAY(CLAY_ID("party_plate"),
                 {.layout = {.sizing = {CLAY_SIZING_FIXED(
                                            (PANEL_W - PANEL_L - PANEL_R) *
                                            party_z),
                                        CLAY_SIZING_FIXED(9 * party_z)},
                             .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                .y = CLAY_ALIGN_Y_CENTER}},
                  .floating = {.offset = {(float)(IN_X * party_z),
                                          (float)(PLATE_Y * party_z)},
                               .zIndex = 3,
                               .attachTo = CLAY_ATTACH_TO_ROOT}})
            {
                CLAY_TEXT(clay_str(sel->name ? sel->name : ""),
                          CLAY_TEXT_CONFIG({.textColor = accent,
                                            .fontId = UI_CMD_FONT_BODY,
                                            .fontSize = 9,
                                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }

        put_rect(mouse_x - 1, mouse_y - 1, 3, 3, accent, accent, 100, &id);
    }
}
