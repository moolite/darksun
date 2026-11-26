/* party.c — Clay party roster over the live gpl_world party. */
#include "party.h"

#include "clay.h"

#include "engine/uicmd_clay.h"

#include <stdio.h>
#include <string.h>

#define PANEL_X 2
#define PANEL_Y 2
#define PANEL_W 316
#define PANEL_H 196

#define TITLE_X 14
#define TITLE_Y 11
#define ROW_X 14
#define ROW_Y0 28
#define ROW_W 292
#define ROW_H 36
#define ROW_STEP 39
#define ART_W 32
#define ART_H 34
#define TEXT_X 40
#define FOOTER_Y 185

#define C_BG 17
#define C_BORDER 25
#define C_TEXT 26
#define C_ACCENT 45

static int row_at(int mx, int my)
{
    int i;
    for (i = 0; i < PARTY_UI_MAX; i++) {
        int y = ROW_Y0 + i * ROW_STEP;
        if (mx >= ROW_X && mx < ROW_X + ROW_W && my >= y && my < y + ROW_H)
            return i;
    }
    return -1;
}

static Clay_String clay_str(const char *s)
{
    Clay_String out;
    out.isStaticallyAllocated = false;
    out.length = s ? (int32_t)strlen(s) : 0;
    out.chars = s ? s : "";
    return out;
}

void party_ui_init(party_ui *p, const res_bitmap *chrome, const uiart *art)
{
    if (!p)
        return;
    memset(p, 0, sizeof(*p));
    p->art = art;
    p->chrome = (ui_nine_slice){chrome, 12, 8, 12, 8, 1, 0, 0, 320, 58};
}

void party_ui_close(party_ui *p)
{
    if (p)
        p->open = 0;
}

void party_ui_refresh(party_ui *p, const gpl_world *w)
{
    int i;
    if (!p)
        return;
    p->count = 0;
    if (!w)
        return;
    for (i = 0; i < w->nparty && i < PARTY_UI_MAX; i++) {
        const gpl_party_member *m = &w->party[i];
        party_member_view *v = &p->member[p->count];
        memset(v, 0, sizeof(*v));
        v->name = m->name;
        v->hp = m->hp;
        v->max_hp = m->max_hp > 0 ? m->max_hp : m->hp;
        v->ac = m->ac;
        v->level = m->level;
        v->main = m->main;
        v->dead = m->hp <= 0;
        v->figure = m->figure;
        memcpy(v->stats, m->stats, sizeof(v->stats));
        if (v->level > 0)
            snprintf(v->hp_line, sizeof(v->hp_line), "HP %d/%d   AC %d   LV %d",
                     v->hp, v->max_hp, v->ac, v->level);
        else
            snprintf(v->hp_line, sizeof(v->hp_line), "HP %d/%d   AC %d", v->hp,
                     v->max_hp, v->ac);
        snprintf(v->stats_line, sizeof(v->stats_line),
                 "STR %d  DEX %d  CON %d  INT %d  WIS %d  CHA %d", m->stats[0],
                 m->stats[1], m->stats[2], m->stats[3], m->stats[4],
                 m->stats[5]);
        if (p->art && m->figure >= 0 && m->figure <= 13) {
            const uiart_sprite *sp =
                uiart_get(p->art, UIART_BMP, 20000 + m->figure);
            if (sp && sp->ok)
                v->figure_bm = &sp->bm;
        }
        p->count++;
    }
    if (p->selected >= p->count)
        p->selected = p->count > 0 ? p->count - 1 : 0;
}

void party_ui_open(party_ui *p, const gpl_world *w)
{
    if (!p)
        return;
    p->open = 1;
    p->selected = 0;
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
    row = row_at(mx, my);
    if (row >= 0 && row < p->count) {
        p->selected = row;
        return 1;
    }
    if (mx >= PANEL_X && mx < PANEL_X + PANEL_W && my >= PANEL_Y &&
        my < PANEL_Y + PANEL_H)
        return 1;
    return 0;
}

static int party_z = 1;

static void put_text(const char *s, int x, int y, Clay_Color color, int title,
                     int z, int *id)
{
    if (!s || !*s)
        return;
    CLAY(CLAY_IDI("party_t", (*id)++),
         {.layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
          .floating = {.offset = {(float)(x * party_z), (float)(y * party_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
        CLAY_TEXT(clay_str(s),
                  CLAY_TEXT_CONFIG(
                      {.textColor = color,
                       .fontId = title ? UI_CMD_FONT_TITLE : UI_CMD_FONT_BODY,
                       .fontSize = title ? 8 : 9,
                       .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

static void put_rect(int x, int y, int w, int h, Clay_Color fill,
                     Clay_Color border, int z, int *id)
{
    CLAY(CLAY_IDI("party_r", (*id)++),
         {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(w * party_z)),
                                CLAY_SIZING_FIXED((float)(h * party_z))}},
          .backgroundColor = fill,
          .border = {.color = border,
                     .width = (Clay_BorderWidth){party_z, party_z, party_z,
                                                 party_z, 0}},
          .floating = {.offset = {(float)(x * party_z), (float)(y * party_z)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

void party_ui_build(party_ui *p, const engine_palette *pal, int mouse_x,
                    int mouse_y, int zoom)
{
    Clay_Color bg, border, text, accent;
    int i, id = 0, hover, z;

    if (!p || !p->open || !pal)
        return;
    z = zoom > 0 ? zoom : 1;
    party_z = z;
    bg = ui_clay_color(pal, C_BG);
    border = ui_clay_color(pal, C_BORDER);
    text = ui_clay_color(pal, C_TEXT);
    accent = ui_clay_color(pal, C_ACCENT);
    hover = row_at(mouse_x, mouse_y);

    CLAY(CLAY_ID("party_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
          .backgroundColor = {0, 0, 0, 0}})
    {
        if (p->chrome.image) {
            CLAY(CLAY_ID("party_chrome"),
                 {.layout = {.sizing = {CLAY_SIZING_FIXED(PANEL_W * z),
                                        CLAY_SIZING_FIXED(PANEL_H * z)}},
                  .custom = {.customData = (void *)&p->chrome},
                  .floating = {
                      .offset = {(float)(PANEL_X * z), (float)(PANEL_Y * z)},
                      .zIndex = 0,
                      .attachTo = CLAY_ATTACH_TO_ROOT}})
            {
            }
        } else {
            put_rect(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, bg, border, 0, &id);
        }
        put_text("PARTY", TITLE_X, TITLE_Y, accent, 1, 2, &id);
        for (i = 0; i < p->count; i++) {
            party_member_view *m = &p->member[i];
            int y = ROW_Y0 + i * ROW_STEP;
            int sel = i == p->selected;
            Clay_Color edge = (sel || hover == i) ? accent : border;
            Clay_Color name = m->dead ? border : (m->main ? accent : text);

            put_rect(ROW_X, y, ROW_W, ROW_H, bg, edge, 2, &id);
            if (m->figure_bm && m->figure_bm->px) {
                int sw = ART_W, sh = ART_H, sx = 0;
                if (m->figure_bm->w > sw)
                    sx = (m->figure_bm->w - sw) / 2;
                if (m->figure_bm->h < sh)
                    sh = m->figure_bm->h;
                m->face.image = m->figure_bm;
                m->face.l = m->face.t = m->face.r = m->face.b = 0;
                m->face.tile = 0;
                m->face.opaque = 0;
                m->face.sx = sx;
                m->face.sy = 0;
                m->face.sw = sw;
                m->face.sh = sh;
                CLAY(CLAY_IDI("party_face", i),
                     {.layout = {.sizing = {CLAY_SIZING_FIXED(ART_W * z),
                                            CLAY_SIZING_FIXED(ART_H * z)}},
                      .custom = {.customData = (void *)&m->face},
                      .floating = {.offset = {(float)((ROW_X + 3) * z),
                                              (float)((y + 1) * z)},
                                   .zIndex = 3,
                                   .attachTo = CLAY_ATTACH_TO_ROOT}})
                {
                }
            }
            put_text(m->name, ROW_X + TEXT_X, y + 2, name, 1, 3, &id);
            put_text(m->hp_line, ROW_X + TEXT_X, y + 12, text, 0, 3, &id);
            put_text(m->stats_line, ROW_X + TEXT_X, y + 22, text, 0, 3, &id);
        }
        if (p->count <= 0)
            put_text("NO PARTY", ROW_X, ROW_Y0, text, 0, 2, &id);
        put_text(p->count > 0 ? "UP/DOWN SELECT   C CLOSE" : "C CLOSE", TITLE_X,
                 FOOTER_Y, text, 0, 2, &id);
        put_rect(mouse_x - 1, mouse_y - 1, 3, 3, accent, accent, 100, &id);
    }
}
