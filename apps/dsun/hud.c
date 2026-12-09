/* hud.c — Clay layout for the persistent HUD in the window side bands.
 *
 * The left 32 px band carries the party portraits and their quick HP info;
 * the right band carries the stacked PARTY/ITEMS buttons and the vertical
 * action button column. Every string, icon, portrait crop and state comes
 * from the app snapshot, filled from the live party/combat models each
 * frame. The world between the bands stays unobstructed.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "hud.h"

#include "clay.h"

#include "engine/uicmd_clay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Left-band slot parts (canvas cells). */
#define PARTY_ART_W 26
#define PARTY_ART_H 30
#define HP_BAR_H 2
#define HP_TEXT_H 9
#define ICON 16

static const Clay_Color HUD_TRANSPARENT = {0, 0, 0, 0};
/* UI units per game pixel: the HUD keeps its window-cell geometry but lays
 * it out on the finer shell grid. */
static int hud_z = 1;

void hud_clear(dsun_hud *h)
{
    if (!h)
        return;
    memset(h, 0, sizeof(*h));
    h->hover = -1;
}

dsun_hud_slot *hud_add_party(dsun_hud *h)
{
    dsun_hud_slot *s;
    if (!h || h->nparty >= DSUN_HUD_PARTY_MAX)
        return NULL;
    s = &h->party[h->nparty++];
    memset(s, 0, sizeof(*s));
    return s;
}

dsun_hud_action *hud_add_action(dsun_hud *h)
{
    dsun_hud_action *a;
    if (!h || h->nslots >= DSUN_HUD_SLOTS)
        return NULL;
    a = &h->slots[h->nslots++];
    memset(a, 0, sizeof(*a));
    return a;
}

static Clay_String clay_str(const char *s)
{
    Clay_String out;
    out.isStaticallyAllocated = false;
    out.length = s ? (int32_t)strlen(s) : 0;
    out.chars = s ? s : "";
    return out;
}

/* The standing portrait is 48x95-ish; the band crops its top-centre into the
 * slot. */
static void slot_face(dsun_hud_slot *s)
{
    int sw = PARTY_ART_W, sh = PARTY_ART_H;
    int sx = 0;
    if (!s || !s->figure || s->figure->w <= 0 || s->figure->h <= 0)
        return;
    if (s->figure->w > sw)
        sx = (s->figure->w - sw) / 2;
    if (s->figure->h < sh)
        sh = s->figure->h;
    s->face = (ui_nine_slice){s->figure, 0, 0, 0, 0, 0, sx, 0, sw, sh};
}

static void slot_icon(dsun_hud_action *a)
{
    if (!a || !a->icon)
        return;
    a->art = (ui_nine_slice){a->icon, 0, 0, 0, 0, 0, 0, 0, 0, 0};
}

int hud_button_at(int mx, int my)
{
    if (mx < HUD_BTN_X || mx >= HUD_BTN_X + HUD_BTN_W)
        return HUD_BUTTON_NONE;
    if (my >= HUD_BTN_Y && my < HUD_BTN_Y + HUD_BTN_H)
        return HUD_BUTTON_PARTY;
    if (my >= HUD_BTN_INV_Y && my < HUD_BTN_INV_Y + HUD_BTN_H)
        return HUD_BUTTON_INVENTORY;
    return HUD_BUTTON_NONE;
}

static int tip_width(const ui *u, const char *tip)
{
    return ui_text_measure(u, tip) + 8;
}

/* Hover tooltip box, shared by the party strip and the action column. */
static void put_tooltip(const ui *u, const char *tip, int x, int y,
                        Clay_Color bg, Clay_Color border, Clay_Color ink,
                        int id)
{
    int tw, th;
    if (!tip || !*tip)
        return;
    tw = tip_width(u, tip);
    th = ui_line_height(u) + 4;
    if (tw > DSUN_UI_W - 2)
        tw = DSUN_UI_W - 2;
    if (x < 1)
        x = 1;
    if (x + tw > DSUN_UI_W - 1)
        x = DSUN_UI_W - 1 - tw;
    if (y < 1)
        y = 1;
    if (y + th > DSUN_UI_H - 1)
        y = DSUN_UI_H - 1 - th;
    CLAY(
        CLAY_IDI("hud_tip", id),
        {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(tw * hud_z)),
                               CLAY_SIZING_FIXED((float)(th * hud_z))},
                    .padding = {4 * hud_z, 0, 2 * hud_z, 0}},
         .backgroundColor = bg,
         .border = {.color = border,
                    .width = (Clay_BorderWidth){hud_z, hud_z, hud_z, hud_z, 0}},
         .floating = {.offset = {(float)(x * hud_z), (float)(y * hud_z)},
                      .zIndex = 20,
                      .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
        CLAY_TEXT(clay_str(tip),
                  CLAY_TEXT_CONFIG({.textColor = ink,
                                    .fontId = UI_CMD_FONT_BODY,
                                    .fontSize = 9,
                                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

void hud_build(dsun_hud *h, const engine_palette *pal, const ui *u, int mouse_x,
               int mouse_y)
{
    Clay_Color bg, border, ink, accent;
    int i;

    if (!h || !pal || !u)
        return;
    hud_z = u->ui_zoom > 0 ? u->ui_zoom : 1;
    bg = ui_clay_color(pal, 0); /* the dark HUD plates */
    border = ui_clay_color(pal, u->border);
    ink = ui_clay_color(pal, u->fg);
    accent = ui_clay_color(pal, u->title_fg);

    CLAY(CLAY_ID("hud_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
          .backgroundColor = HUD_TRANSPARENT})
    {
        if (h->party_on) {
            int hot_party = -1;
            for (i = 0; i < h->nparty; i++) {
                dsun_hud_slot *s = &h->party[i];
                Clay_Color edge =
                    (s->main || s->hover || s->selected) ? accent : border;
                Clay_Color hp_color =
                    s->dead ? border : (s->main ? accent : ink);
                Clay_BorderWidth bw = {1, 1, 1, 1, 0};
                int hpw = 0;
                if (s->main)
                    bw.left = 2;
                if (s->max_hp > 0 && s->hp > 0) {
                    hpw = s->hp * PARTY_ART_W / s->max_hp;
                    if (hpw > PARTY_ART_W)
                        hpw = PARTY_ART_W;
                }
                if (hpw < 0)
                    hpw = 0;
                slot_face(s);
                if (s->hover)
                    hot_party = i;
                CLAY(CLAY_IDI("hud_party", i),
                     {.layout =
                          {.sizing = {CLAY_SIZING_FIXED(HUD_PARTY_W * hud_z),
                                      CLAY_SIZING_FIXED(HUD_PARTY_H * hud_z)},
                           .padding = CLAY_PADDING_ALL(2 * hud_z),
                           .childGap = hud_z,
                           .layoutDirection = CLAY_TOP_TO_BOTTOM},
                      .backgroundColor = bg,
                      .border = {.color = edge,
                                 .width = {bw.left * hud_z, bw.right * hud_z,
                                           bw.top * hud_z, bw.bottom * hud_z,
                                           0}},
                      .floating = {.offset = {(float)(HUD_PARTY_X * hud_z),
                                              (float)((HUD_PARTY_Y +
                                                       i * HUD_PARTY_STEP) *
                                                      hud_z)},
                                   .zIndex = 10,
                                   .attachTo = CLAY_ATTACH_TO_ROOT}})
                {
                    if (s->face.image && s->face.sw > 0 && s->face.sh > 0)
                        CLAY(CLAY_IDI("hud_face", i),
                             {.layout = {.sizing = {CLAY_SIZING_FIXED(
                                                        PARTY_ART_W * hud_z),
                                                    CLAY_SIZING_FIXED(
                                                        PARTY_ART_H * hud_z)}},
                              .custom = {.customData = (void *)&s->face}})
                        {
                        }
                    CLAY(CLAY_IDI("hud_hp_bg", i),
                         {.layout = {.sizing = {CLAY_SIZING_FIXED(PARTY_ART_W *
                                                                  hud_z),
                                                CLAY_SIZING_FIXED(HP_BAR_H *
                                                                  hud_z)}},
                          .backgroundColor = border})
                    {
                        if (hpw > 0)
                            CLAY(CLAY_IDI("hud_hp", i),
                                 {.layout = {.sizing = {CLAY_SIZING_FIXED(
                                                            hpw * hud_z),
                                                        CLAY_SIZING_FIXED(
                                                            HP_BAR_H * hud_z)}},
                                  .backgroundColor = hp_color})
                            {
                            }
                    }
                    CLAY(CLAY_IDI("hud_hp_txt", i),
                         {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                                CLAY_SIZING_FIXED(HP_TEXT_H *
                                                                  hud_z)},
                                     .childAlignment = {CLAY_ALIGN_X_CENTER,
                                                        CLAY_ALIGN_Y_CENTER}},
                          .clip = {.horizontal = true, .vertical = true}})
                    {
                        CLAY_TEXT(clay_str(s->hp_text),
                                  CLAY_TEXT_CONFIG(
                                      {.textColor = ink,
                                       .fontId = UI_CMD_FONT_BODY,
                                       .fontSize = 9,
                                       .wrapMode = CLAY_TEXT_WRAP_NONE}));
                    }
                }
            }
            if (hot_party >= 0) {
                dsun_hud_slot *s = &h->party[hot_party];
                put_tooltip(u, s->info[0] ? s->info : s->name,
                            HUD_PARTY_X + HUD_PARTY_W + 2,
                            HUD_PARTY_Y + hot_party * HUD_PARTY_STEP + 2, bg,
                            accent, ink, 0);
            }
            {
                int bh = hud_button_at(mouse_x, mouse_y);
                CLAY(
                    CLAY_ID("hud_btn_party"),
                    {.layout = {.sizing = {CLAY_SIZING_FIXED(HUD_BTN_W * hud_z),
                                           CLAY_SIZING_FIXED(HUD_BTN_H *
                                                             hud_z)},
                                .padding = {hud_z, hud_z, hud_z, 0},
                                .childAlignment = {CLAY_ALIGN_X_CENTER,
                                                   CLAY_ALIGN_Y_CENTER}},
                     .backgroundColor = bg,
                     .border = {.color =
                                    bh == HUD_BUTTON_PARTY ? accent : border,
                                .width = (Clay_BorderWidth){hud_z, hud_z, hud_z,
                                                            hud_z, 0}},
                     .clip = {.horizontal = true, .vertical = true},
                     .floating = {.offset = {(float)(HUD_BTN_X * hud_z),
                                             (float)(HUD_BTN_Y * hud_z)},
                                  .zIndex = 12,
                                  .attachTo = CLAY_ATTACH_TO_ROOT}})
                {
                    CLAY_TEXT(
                        clay_str("PARTY"),
                        CLAY_TEXT_CONFIG({.textColor = ink,
                                          .fontId = UI_CMD_FONT_BODY,
                                          .fontSize = 9,
                                          .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
                CLAY(
                    CLAY_ID("hud_btn_inv"),
                    {.layout = {.sizing = {CLAY_SIZING_FIXED(HUD_BTN_W * hud_z),
                                           CLAY_SIZING_FIXED(HUD_BTN_H *
                                                             hud_z)},
                                .padding = {hud_z, hud_z, hud_z, 0},
                                .childAlignment = {CLAY_ALIGN_X_CENTER,
                                                   CLAY_ALIGN_Y_CENTER}},
                     .backgroundColor = bg,
                     .border = {.color = bh == HUD_BUTTON_INVENTORY ? accent
                                                                    : border,
                                .width = (Clay_BorderWidth){hud_z, hud_z, hud_z,
                                                            hud_z, 0}},
                     .clip = {.horizontal = true, .vertical = true},
                     .floating = {.offset = {(float)(HUD_BTN_X * hud_z),
                                             (float)(HUD_BTN_INV_Y * hud_z)},
                                  .zIndex = 12,
                                  .attachTo = CLAY_ATTACH_TO_ROOT}})
                {
                    CLAY_TEXT(
                        clay_str("ITEMS"),
                        CLAY_TEXT_CONFIG({.textColor = ink,
                                          .fontId = UI_CMD_FONT_BODY,
                                          .fontSize = 9,
                                          .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
        }
        if (h->bar_on) {
            int n =
                h->nslots < HUD_ACTION_VISIBLE ? h->nslots : HUD_ACTION_VISIBLE;
            int hot = h->hover >= 0 && h->hover < n ? h->hover : -1;
            for (i = 0; i < n; i++) {
                dsun_hud_action *a = &h->slots[i];
                Clay_Color edge = (i == h->hover || a->armed) ? accent : border;
                slot_icon(a);
                CLAY(CLAY_IDI("hud_btn", i),
                     {.layout =
                          {.sizing = {CLAY_SIZING_FIXED(HUD_ACTION_H * hud_z),
                                      CLAY_SIZING_FIXED(HUD_ACTION_H * hud_z)},
                           .padding = a->art.image
                                          ? CLAY_PADDING_ALL(hud_z)
                                          : (Clay_Padding){3 * hud_z, 0,
                                                           5 * hud_z, 0}},
                      .backgroundColor = bg,
                      .border = {.color = edge,
                                 .width = (Clay_BorderWidth){hud_z, hud_z,
                                                             hud_z, hud_z, 0}},
                      .clip = {.horizontal = true, .vertical = true},
                      .floating = {.offset = {(float)(HUD_ACTION_X * hud_z),
                                              (float)((HUD_ACTION_Y +
                                                       i * HUD_ACTION_STEP) *
                                                      hud_z)},
                                   .zIndex = 11,
                                   .attachTo = CLAY_ATTACH_TO_ROOT}})
                {
                    if (a->art.image)
                        CLAY(CLAY_IDI("hud_ico", i),
                             {.layout =
                                  {.sizing = {CLAY_SIZING_FIXED(ICON * hud_z),
                                              CLAY_SIZING_FIXED(ICON * hud_z)}},
                              .custom = {.customData = (void *)&a->art}})
                        {
                        }
                    else if (a->label && a->label[0])
                        CLAY_TEXT(clay_str(a->label),
                                  CLAY_TEXT_CONFIG(
                                      {.textColor = ink,
                                       .fontId = UI_CMD_FONT_BODY,
                                       .fontSize = 9,
                                       .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
            if (hot >= 0 && h->slots[hot].name && h->slots[hot].name[0]) {
                const char *tip = h->slots[hot].name;
                int tw = tip_width(u, tip);
                int th = ui_line_height(u) + 4;
                put_tooltip(u, tip, HUD_ACTION_X - tw - 3,
                            HUD_ACTION_Y + hot * HUD_ACTION_STEP +
                                (HUD_ACTION_H - th) / 2,
                            bg, accent, ink, 1);
            }
        }
    }
}
