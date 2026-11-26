/* party.c — Clay party roster and character sheet over the live party.
 *
 * The composition is ours (a master-detail page), the skin is the original
 * interface art: BMP 13001 is the stone backdrop, BMP 10003 the spiked
 * screen frame, BMP 10000 the character sheet (its bottom plaque carries
 * the name) and BMP 20000+figure the faces. Every art piece is drawn via a
 * ui_nine_slice descriptor, so the layout, not the bitmap size, decides the
 * box; the insets keep the corners intact while the middle stretches.
 */
#include "party.h"

#include "clay.h"

#include "engine/uicmd_clay.h"

#include <stdio.h>
#include <string.h>

/* The screen frame (BMP 10003, 265x178). Its insets are the flood-filled
 * inner opening, so no corner ornament is ever cut by a slice. */
#define FRAME_X 2
#define FRAME_Y 2
#define FRAME_W 316
#define FRAME_H 196

/* Roster column: six rows of 22px + 1px between them. */
#define LIST_X 40
#define LIST_Y 38
#define LIST_W 80
#define ROW_H 22
#define ROW_GAP 1
#define VIS_ROWS 6

/* Character sheet (BMP 10000, 210x116). The bottom 30 source rows hold the
 * plaque, so the name sits in the same place at any panel height. */
#define PANEL_X 124
#define PANEL_Y 34
#define PANEL_W 156
#define PANEL_H 145
#define PANEL_L 26
#define PANEL_T 22
#define PANEL_R 26
#define PANEL_B 30
#define IN_X (PANEL_X + PANEL_L)
#define IN_Y (PANEL_Y + PANEL_T)
#define PORTRAIT_W 48
#define PORTRAIT_H 93
#define STATS_X (IN_X + PORTRAIT_W + 4)
#define STATS_W (PANEL_W - PANEL_L - PANEL_R - PORTRAIT_W - 4)
#define PLATE_Y (PANEL_Y + PANEL_H - 20)

/* Header line: SPARTY .. right-aligned selection/hint. */
#define HEAD_X 40
#define HEAD_Y 23
#define HEAD_W 240
#define HEAD_H 11

#define C_BG 17
#define C_BORDER 25
#define C_TEXT 26
#define C_ACCENT 45

static int party_z = 1;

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
    p->frame = (ui_nine_slice){
        art_bmp(p->art, 10003), 36, 19, 35, 18, 0, 0, 0, 0, 0, 0};
    p->panel = (ui_nine_slice){art_bmp(p->art, 10000),
                               PANEL_L,
                               PANEL_T,
                               PANEL_R,
                               PANEL_B,
                               0,
                               0,
                               0,
                               0,
                               0,
                               0};
}

static Clay_String clay_str(const char *s)
{
    Clay_String out;
    out.isStaticallyAllocated = false;
    out.length = s ? (int32_t)strlen(s) : 0;
    out.chars = s ? s : "";
    return out;
}

static int first_visible(const party_ui *p)
{
    int vis = p->count < VIS_ROWS ? p->count : VIS_ROWS;
    int first = p->first;
    if (vis <= 0)
        return 0;
    if (p->selected < first)
        first = p->selected;
    if (p->selected >= first + vis)
        first = p->selected - vis + 1;
    if (first > p->count - vis)
        first = p->count - vis;
    if (first < 0)
        first = 0;
    return first;
}

/* The member index under a point, or -1. */
static int row_at(const party_ui *p, int mx, int my)
{
    int i;
    if (mx < LIST_X || mx >= LIST_X + LIST_W)
        return -1;
    for (i = 0; i < VIS_ROWS; i++) {
        int y = LIST_Y + i * (ROW_H + ROW_GAP);
        if (my >= y && my < y + ROW_H) {
            int idx = p->first + i;
            return idx < p->count ? idx : -1;
        }
    }
    return -1;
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
    p->first = first_visible(p);
}

void party_ui_open(party_ui *p, const gpl_world *w)
{
    if (!p)
        return;
    p->open = 1;
    p->selected = 0;
    p->first = 0;
    party_ui_refresh(p, w);
    fprintf(stderr, "dsun: party view open (%d members)\n", p->count);
}

int party_ui_input(party_ui *p, uint32_t pressed)
{
    if (!p || !p->open)
        return 0;
    if (pressed & ENGINE_BTN_CANCEL)
        return 1;
    if (pressed & ENGINE_BTN_UP)
        p->selected = p->selected > 0 ? p->selected - 1 : 0;
    if (pressed & ENGINE_BTN_DOWN) {
        if (p->selected + 1 < p->count)
            p->selected++;
    }
    return 0;
}

int party_ui_click(party_ui *p, int mx, int my)
{
    int row;
    if (!p || !p->open)
        return 0;
    p->first = first_visible(p);
    row = row_at(p, mx, my);
    if (row >= 0) {
        p->selected = row;
        return 1;
    }
    if (mx >= FRAME_X && mx < FRAME_X + FRAME_W && my >= FRAME_Y &&
        my < FRAME_Y + FRAME_H)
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

static void build_row(party_ui *p, party_member_view *m, int idx, Clay_Color bg,
                      Clay_Color border, Clay_Color text, Clay_Color accent)
{
    int sel = idx == p->selected;
    Clay_Color edge = sel ? accent : border;
    Clay_Color name = m->dead ? border : (sel ? accent : text);
    float pct = 0.0f;

    if (m->max_hp > 0) {
        pct = (float)m->hp / (float)m->max_hp;
        if (pct < 0.0f)
            pct = 0.0f;
        if (pct > 1.0f)
            pct = 1.0f;
    }
    CLAY(CLAY_IDI("party_row", idx),
         {.layout = {.sizing = {CLAY_SIZING_FIXED(LIST_W * party_z),
                                CLAY_SIZING_FIXED(ROW_H * party_z)},
                     .padding = {2 * party_z, 2 * party_z, 2 * party_z,
                                 2 * party_z},
                     .childGap = 2 * party_z,
                     .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                     .layoutDirection = CLAY_LEFT_TO_RIGHT},
          .backgroundColor = bg,
          .border = {.color = edge,
                     .width = (Clay_BorderWidth){party_z, party_z, party_z,
                                                 party_z, 0}},
          .clip = {.horizontal = true, .vertical = true}})
    {
        CLAY(CLAY_IDI("party_face", idx),
             {.layout = {.sizing = {CLAY_SIZING_FIXED(16 * party_z),
                                    CLAY_SIZING_FIXED(16 * party_z)}},
              .backgroundColor = bg})
        {
            if (m->face.image)
                CLAY(CLAY_IDI("party_face_art", idx),
                     {.layout = {.sizing = {CLAY_SIZING_FIXED(16 * party_z),
                                            CLAY_SIZING_FIXED(16 * party_z)}},
                      .custom = {.customData = &m->face}})
                {
                }
        }
        CLAY(CLAY_IDI("party_col", idx),
             {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                         .childGap = party_z,
                         .layoutDirection = CLAY_TOP_TO_BOTTOM},
              .clip = {.horizontal = true, .vertical = true}})
        {
            CLAY_TEXT(clay_str(m->name ? m->name : ""),
                      CLAY_TEXT_CONFIG({.textColor = name,
                                        .fontId = UI_CMD_FONT_BODY,
                                        .fontSize = 9,
                                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
            CLAY(CLAY_IDI("party_bar", idx),
                 {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                        CLAY_SIZING_FIXED(2 * party_z)}},
                  .backgroundColor = border})
            {
                CLAY(CLAY_IDI("party_fill", idx),
                     {.layout = {.sizing = {CLAY_SIZING_PERCENT(pct),
                                            CLAY_SIZING_FIXED(2 * party_z)}},
                      .backgroundColor = sel ? accent : text})
                {
                }
            }
        }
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
    p->first = first_visible(p);
    sel = p->selected >= 0 && p->selected < p->count ? &p->member[p->selected]
                                                     : NULL;
    p->has_portrait = 0;
    if (sel && sel->figure_bm && sel->figure_bm->px) {
        const res_bitmap *bm = sel->figure_bm;
        int sh = bm->h > PORTRAIT_H ? PORTRAIT_H : bm->h;
        p->portrait = (ui_nine_slice){bm, 0, 0, 0, 0, 0, 0, 0, bm->w, sh, 0};
        p->has_portrait = 1;
    }
    if (p->count > 0)
        snprintf(p->hint, sizeof(p->hint), "%d/%d   UP/DOWN   C CLOSE",
                 p->selected + 1, p->count);
    else
        snprintf(p->hint, sizeof(p->hint), "C CLOSE");

    CLAY(CLAY_ID("party_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
          .backgroundColor = {0, 0, 0, 0}})
    {
        if (p->bg) {
            custom_art(0, 0, 320, 200, &p->bg_art, 0, &id);
        } else if (p->chrome.image) {
            custom_art(FRAME_X, FRAME_Y, FRAME_W, FRAME_H, &p->chrome, 0, &id);
        } else {
            put_rect(0, 0, 320, 200, bg, border, 0, &id);
        }
        custom_art(FRAME_X, FRAME_Y, FRAME_W, FRAME_H, &p->frame, 1, &id);

        CLAY(CLAY_ID("party_head"),
             {.layout = {.sizing = {CLAY_SIZING_FIXED(HEAD_W * party_z),
                                    CLAY_SIZING_FIXED(HEAD_H * party_z)},
                         .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                         .layoutDirection = CLAY_LEFT_TO_RIGHT},
              .floating = {.offset = {(float)(HEAD_X * party_z),
                                      (float)(HEAD_Y * party_z)},
                           .zIndex = 3,
                           .attachTo = CLAY_ATTACH_TO_ROOT}})
        {
            CLAY_TEXT(clay_str("PARTY"),
                      CLAY_TEXT_CONFIG({.textColor = accent,
                                        .fontId = UI_CMD_FONT_TITLE,
                                        .fontSize = 8,
                                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
            CLAY(CLAY_ID("party_head_gap"),
                 {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                        CLAY_SIZING_FIXED(1 * party_z)}}})
            {
            }
            CLAY_TEXT(clay_str(p->hint),
                      CLAY_TEXT_CONFIG({.textColor = text,
                                        .fontId = UI_CMD_FONT_BODY,
                                        .fontSize = 9,
                                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }

        CLAY(CLAY_ID("party_list"),
             {.layout = {.sizing = {CLAY_SIZING_FIXED(LIST_W * party_z),
                                    CLAY_SIZING_FIXED(
                                        (VIS_ROWS * ROW_H +
                                         (VIS_ROWS - 1) * ROW_GAP) *
                                        party_z)},
                         .childGap = ROW_GAP * party_z,
                         .layoutDirection = CLAY_TOP_TO_BOTTOM},
              .floating = {.offset = {(float)(LIST_X * party_z),
                                      (float)(LIST_Y * party_z)},
                           .zIndex = 2,
                           .attachTo = CLAY_ATTACH_TO_ROOT}})
        {
            for (i = 0; i < VIS_ROWS; i++) {
                int idx = p->first + i;
                if (idx >= p->count)
                    break;
                build_row(p, &p->member[idx], idx, bg, border, text, accent);
            }
        }

        if (p->panel.image) {
            custom_art(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, &p->panel, 1, &id);
        } else {
            put_rect(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, bg, border, 1, &id);
        }
        if (p->has_portrait)
            custom_art(IN_X, IN_Y, PORTRAIT_W, PORTRAIT_H, &p->portrait, 3,
                       &id);

        if (sel) {
            CLAY(CLAY_ID("party_stats"),
                 {.layout = {.sizing = {CLAY_SIZING_FIXED(STATS_W * party_z),
                                        CLAY_SIZING_FIT(0)},
                             .layoutDirection = CLAY_TOP_TO_BOTTOM},
                  .floating = {.offset = {(float)(STATS_X * party_z),
                                          (float)(IN_Y * party_z)},
                               .zIndex = 3,
                               .attachTo = CLAY_ATTACH_TO_ROOT}})
            {
                for (i = 0; i < sel->nhead; i++)
                    CLAY_TEXT(
                        clay_str(sel->head[i]),
                        CLAY_TEXT_CONFIG({.textColor = text,
                                          .fontId = UI_CMD_FONT_BODY,
                                          .fontSize = 9,
                                          .wrapMode = CLAY_TEXT_WRAP_NONE}));
                CLAY(CLAY_ID("party_stat_gap"),
                     {.layout = {.sizing = {CLAY_SIZING_FIXED(1 * party_z),
                                            CLAY_SIZING_FIXED(2 * party_z)}}})
                {
                }
                for (i = 0; i < 6; i++)
                    CLAY_TEXT(
                        clay_str(sel->stat[i]),
                        CLAY_TEXT_CONFIG({.textColor = text,
                                          .fontId = UI_CMD_FONT_BODY,
                                          .fontSize = 9,
                                          .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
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
