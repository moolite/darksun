/* test_hud.c — the Clay HUD's display list from a synthetic snapshot.
 *
 * Fills the snapshot the way the app does from the live world models (four
 * party portraits with a leader and a dead member, a full action bar with
 * icons, a label fallback, an overflow "More" slot and a hover tooltip) and
 * asserts the Clay conversion: slot geometry, portrait crops, palette-swapped
 * states, icons and tooltip. No game data or GPU is needed.
 */
#include "clay.h"

#include "engine/fonts.h"
#include "engine/uicmd.h"
#include "engine/uicmd_clay.h"
#include "hud.h"
#include "ui_canvas.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define W DSUN_UI_W
#define H DSUN_UI_H

#define C_BORDER 25
#define C_TEXT 26
#define C_ACCENT 45

static void make_palette(engine_palette *pal)
{
    int i;
    for (i = 0; i < 256; i++) {
        pal->r[i] = (uint8_t)i;
        pal->g[i] = (uint8_t)((i * 3 + 1) & 0xFF);
        pal->b[i] = (uint8_t)((i * 7 + 3) & 0xFF);
    }
}

static int has_text(const ui_cmd_list *l, const char *s)
{
    int i;
    for (i = 0; i < l->n; i++)
        if (l->cmd[i].kind == UI_CMD_TEXT &&
            strstr(ui_cmd_text_of(l, &l->cmd[i]), s))
            return 1;
    return 0;
}

static int count_kind(const ui_cmd_list *l, int kind)
{
    int i, n = 0;
    for (i = 0; i < l->n; i++)
        if (l->cmd[i].kind == kind)
            n++;
    return n;
}

int main(void)
{
    static uint8_t clay_mem[8 * 1024 * 1024];
    static uint8_t face_px[48 * 95];
    static uint8_t icon_px[16 * 16];
    engine_palette pal;
    gpl_font body, title;
    ui u;
    ui_cmd_list list;
    ui_cmd_list *lp = &list;
    uint8_t frame[W * H];
    res_bitmap face, icon;
    dsun_hud h;
    dsun_hud_slot *s;
    dsun_hud_action *a;
    Clay_Arena arena;
    Clay_RenderCommandArray cmds;
    int i, portraits = 0, icons = 0, leader = 0, hover = 0;
    int party_btn = 0, inv_btn = 0, tooltip = 0;
    int tip_y;

    make_palette(&pal);
    memset(&u, 0, sizeof(u));
    ui_init(&u, frame, W, H, W);
    assert(gpl_font_bind(&body, dsun_font_bitty, dsun_font_bitty_len) == 0);
    assert(gpl_font_bind(&title, dsun_font_anvil, dsun_font_anvil_len) == 0);
    ui_set_font(&u, &body);
    ui_set_title_font(&u, &title);
    u.fg = C_ACCENT; /* the app's region-palette ink */
    u.border = C_BORDER;
    u.title_fg = C_ACCENT;

    memset(face_px, 1, sizeof(face_px));
    memset(&face, 0, sizeof(face));
    face.w = 48;
    face.h = 95;
    face.px = face_px;
    memset(icon_px, 2, sizeof(icon_px));
    memset(&icon, 0, sizeof(icon));
    icon.w = 16;
    icon.h = 16;
    icon.px = icon_px;

    hud_clear(&h);
    h.party_on = 1;
    h.bar_on = 1;
    for (i = 0; i < 4; i++) {
        s = hud_add_party(&h);
        assert(s);
        s->name = "Gerakis";
        s->hp = i == 1 ? 0 : 20;
        s->max_hp = 20;
        s->dead = i == 1;
        s->main = i == 0;
        s->clickable = !s->main && !s->dead;
        s->hover = i == 3;
        s->figure = &face;
    }
    for (i = 0; i < 9; i++) {
        a = hud_add_action(&h);
        assert(a);
        if (i == 7) {
            a->name = "DETONATE";
            a->label = "DETONA";
            a->armed = 1;
            a->icon = &icon;
        } else if (i == 8) {
            a->name = "More";
            a->more = 1;
            a->icon = &icon;
        } else if (i == 6) {
            a->name = "NO ICON";
            a->label = "NO";
        } else {
            a->name = "ATTACK";
            a->label = "ATTACK";
            a->icon = &icon;
        }
    }
    h.hover = 7; /* the hovered armed slot gets the tooltip */
    tip_y = HUD_ACTION_Y + 7 * HUD_ACTION_STEP +
            (HUD_ACTION_H - (ui_line_height(&u) + 4)) / 2;

    arena = Clay_CreateArenaWithCapacityAndMemory(sizeof(clay_mem), clay_mem);
    Clay_Context *ctx = Clay_Initialize(arena, (Clay_Dimensions){W, H},
                           (Clay_ErrorHandler){ui_clay_error, NULL});
    assert(ctx != NULL);
    Clay_SetMeasureTextFunction(ui_clay_measure, &u);

    Clay_BeginLayout();
    hud_build(&h, &pal, &u, 360, 8);
    cmds = Clay_EndLayout(0.0f);
    assert(cmds.length > 0);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, W, H, u.ui_zoom);
    assert(lp->n > 0 && !lp->overflow);

    for (i = 0; i < lp->n; i++) {
        const ui_cmd *c = &lp->cmd[i];
        if (c->kind == UI_CMD_IMAGE9 && c->image == &face) {
            portraits++;
            assert(c->src_w == 26 && c->src_h == 30);
            assert(c->w == 26 && c->h == 30);
            /* the left band: x = 1 + 2, y = 10 + 49*i + 2 */
            assert(c->x == 3);
            assert(c->y == 12 + 49 * portraits - 49);
        }
        if (c->kind == UI_CMD_IMAGE9 && c->image == &icon)
            icons++;
        if (c->kind == UI_CMD_BORDER && c->color == C_ACCENT &&
            c->edge_l == 2 && c->w == 30 && c->h == 47)
            leader++;
        if (c->kind == UI_CMD_BORDER && c->color == C_ACCENT &&
            c->edge_l == 1 && c->x == 359 && c->y == 173 && c->w == 18 &&
            c->h == 18)
            hover++;
        if (c->kind == UI_CMD_BORDER && c->x == 352 && c->y == 4 &&
            c->w == 32 && c->h == 14 && c->color == C_ACCENT)
            party_btn++;
        if (c->kind == UI_CMD_BORDER && c->x == 352 && c->y == 20 &&
            c->w == 32 && c->h == 14 && c->color == C_BORDER)
            inv_btn++;
        if (c->kind == UI_CMD_BORDER && c->color == C_ACCENT && c->y == tip_y &&
            c->x >= 1 && c->x + c->w <= W)
            tooltip++;
        assert(c->x >= 0 && c->y >= 0);
        assert(c->x + c->w <= W && c->y + c->h <= H);
    }
    assert(portraits == 4);
    assert(icons == 8); /* 6 command icons + More + the armed DETONATE */
    assert(leader >= 1);
    assert(hover >= 1);
    assert(party_btn == 1); /* hovered (mouse at 250,5) */
    assert(inv_btn == 1);
    assert(tooltip == 1);
    assert(has_text(lp, "PARTY"));
    assert(has_text(lp, "ITEMS"));
    assert(has_text(lp, "NO"));
    assert(has_text(lp, "DETONATE"));
    assert(count_kind(lp, UI_CMD_TEXT) >= 2);

    /* A dead member is not clickable; the app omits the hover state. */
    assert(h.party[1].dead && !h.party[1].hover);

    printf("test_hud: ok (%d portraits, %d icons, leader %d, hover %d)\n",
           portraits, icons, leader, hover);
    return 0;
}
