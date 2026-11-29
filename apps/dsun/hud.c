/* hud.c — Clay layout for the in-world HUD.
 *
 * Same cell geometry as the old engine-UI HUD (36x38 portrait slots at
 * (2,16); 18x18 action buttons at y=182, step 19) so the existing click
 * routing and the engine cursor keep matching. What changes is the source:
 * every string, icon, portrait crop and state comes from the app snapshot,
 * which is filled from the live party/combat models each frame.
 */
#include "hud.h"

#include "clay.h"

#include "engine/uicmd_clay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PARTY_X 2
#define PARTY_Y 16
#define PARTY_W 36
#define PARTY_H 38
#define PARTY_STEP 40
#define PARTY_ART_W (PARTY_W - 4)
#define PARTY_ART_H (PARTY_H - 4)

#define BAR_Y 180
#define BAR_H 20
#define BTN_Y (BAR_Y + 2)
#define BTN 18
#define BTN_STEP 19
#define ICON 16

static const Clay_Color HUD_TRANSPARENT = {0, 0, 0, 0};
/* UI units per game pixel: the HUD keeps its game-pixel geometry but lays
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

/* The standing portrait is 48x95-ish; the strip crops its top-centre into
 * the slot, exactly like the engine blit did. */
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
    if (my < HUD_BTN_Y || my >= HUD_BTN_Y + HUD_BTN_H)
        return HUD_BUTTON_NONE;
    if (mx >= HUD_BTN_PARTY_X && mx < HUD_BTN_PARTY_X + HUD_BTN_W)
        return HUD_BUTTON_PARTY;
    if (mx >= HUD_BTN_INV_X && mx < HUD_BTN_INV_X + HUD_BTN_W)
        return HUD_BUTTON_INVENTORY;
    return HUD_BUTTON_NONE;
}

void hud_build(dsun_hud *h, const engine_palette *pal, const ui *u, int mouse_x,
               int mouse_y)
{
    Clay_Color bg, border, ink, accent;
    int i;
    int ox, oy; /* canvas origin of the game viewport (widescreen shell) */

    if (!h || !pal || !u)
        return;
    hud_z = u->ui_zoom > 0 ? u->ui_zoom : 1;
    ox = u->view_x * hud_z;
    oy = u->view_y * hud_z;
    bg = ui_clay_color(pal, 0); /* the black HUD plates */
    border = ui_clay_color(pal, u->border);
    ink = ui_clay_color(pal, u->fg);
    accent = ui_clay_color(pal, u->title_fg);

    CLAY(CLAY_ID("hud_root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
          .backgroundColor = HUD_TRANSPARENT})
    {
        if (h->party_on) {
            for (i = 0; i < h->nparty; i++) {
                dsun_hud_slot *s = &h->party[i];
                Clay_Color edge = (s->main || s->hover) ? accent : border;
                Clay_BorderWidth bw = {1, 1, 1, 1, 0};
                if (s->main)
                    bw.left = 2;
                slot_face(s);
                CLAY(CLAY_IDI("hud_party", i),
                     {.layout = {.sizing = {CLAY_SIZING_FIXED(PARTY_W * hud_z),
                                            CLAY_SIZING_FIXED(PARTY_H * hud_z)},
                                 .padding = CLAY_PADDING_ALL(2 * hud_z)},
                      .backgroundColor = bg,
                      .border = {.color = edge,
                                 .width = {bw.left * hud_z, bw.right * hud_z,
                                           bw.top * hud_z, bw.bottom * hud_z,
                                           0}},
                      .floating = {
                          .offset = {(float)(ox + PARTY_X * hud_z),
                                     (float)(oy + (PARTY_Y + i * PARTY_STEP) *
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
                }
            }
            {
                int bh = hud_button_at(mouse_x, mouse_y);
                CLAY(
                    CLAY_ID("hud_btn_party"),
                    {.layout = {.sizing = {CLAY_SIZING_FIXED(HUD_BTN_W * hud_z),
                                           CLAY_SIZING_FIXED(HUD_BTN_H *
                                                             hud_z)},
                                .padding = {2 * hud_z, 2 * hud_z, 3 * hud_z, 0},
                                .childAlignment = {CLAY_ALIGN_X_CENTER,
                                                   CLAY_ALIGN_Y_CENTER}},
                     .backgroundColor = bg,
                     .border = {.color =
                                    bh == HUD_BUTTON_PARTY ? accent : border,
                                .width = (Clay_BorderWidth){hud_z, hud_z, hud_z,
                                                            hud_z, 0}},
                     .floating = {
                         .offset = {(float)(ox + HUD_BTN_PARTY_X * hud_z),
                                    (float)(oy + HUD_BTN_Y * hud_z)},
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
                                .padding = {2 * hud_z, 2 * hud_z, 3 * hud_z, 0},
                                .childAlignment = {CLAY_ALIGN_X_CENTER,
                                                   CLAY_ALIGN_Y_CENTER}},
                     .backgroundColor = bg,
                     .border = {.color = bh == HUD_BUTTON_INVENTORY ? accent
                                                                    : border,
                                .width = (Clay_BorderWidth){hud_z, hud_z, hud_z,
                                                            hud_z, 0}},
                     .floating = {
                         .offset = {(float)(ox + HUD_BTN_INV_X * hud_z),
                                    (float)(oy + HUD_BTN_Y * hud_z)},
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
            for (i = 0; i < h->nslots; i++) {
                dsun_hud_action *a = &h->slots[i];
                Clay_Color edge = (i == h->hover || a->armed) ? accent : border;
                slot_icon(a);
                CLAY(CLAY_IDI("hud_btn", i),
                     {.layout = {.sizing = {CLAY_SIZING_FIXED(BTN * hud_z),
                                            CLAY_SIZING_FIXED(BTN * hud_z)},
                                 .padding = a->art.image
                                                ? CLAY_PADDING_ALL(hud_z)
                                                : (Clay_Padding){3 * hud_z, 0,
                                                                 5 * hud_z, 0}},
                      .backgroundColor = bg,
                      .border = {.color = edge,
                                 .width = (Clay_BorderWidth){hud_z, hud_z,
                                                             hud_z, hud_z, 0}},
                      .floating = {
                          .offset = {(float)(ox + (1 + i * BTN_STEP) * hud_z),
                                     (float)(oy + BTN_Y * hud_z)},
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
            if (h->hover >= 0 && h->hover < h->nslots &&
                h->slots[h->hover].name && h->slots[h->hover].name[0]) {
                const char *tip = h->slots[h->hover].name;
                int tw = ui_text_measure(u, tip) + 8;
                int th = ui_line_height(u) + 4;
                int tx = 1 + h->hover * BTN_STEP + BTN / 2 - tw / 2;
                int ty = BAR_Y - th - 2;
                if (tw > 320)
                    tw = 320;
                if (tx < 1)
                    tx = 1;
                if (tx + tw > 320 - 1)
                    tx = 320 - 1 - tw;
                CLAY(CLAY_ID("hud_tip"),
                     {.layout =
                          {.sizing = {CLAY_SIZING_FIXED((float)(tw * hud_z)),
                                      CLAY_SIZING_FIXED((float)(th * hud_z))},
                           .padding = {4 * hud_z, 0, 2 * hud_z, 0}},
                      .backgroundColor = bg,
                      .border = {.color = accent,
                                 .width = (Clay_BorderWidth){hud_z, hud_z,
                                                             hud_z, hud_z, 0}},
                      .floating = {.offset = {(float)(ox + tx * hud_z),
                                              (float)(oy + ty * hud_z)},
                                   .zIndex = 20,
                                   .attachTo = CLAY_ATTACH_TO_ROOT}})
                {
                    CLAY_TEXT(
                        clay_str(tip),
                        CLAY_TEXT_CONFIG({.textColor = ink,
                                          .fontId = UI_CMD_FONT_BODY,
                                          .fontSize = 9,
                                          .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
        }
    }
}
