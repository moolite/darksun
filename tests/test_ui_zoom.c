/* test_ui_zoom.c — the UI layout zoom: 2x Clay canvas, scaled replay.
 *
 * Builds the HUD at ui_zoom 2 and asserts the doubled command boxes (party
 * slot, portrait crop, action buttons, screen buttons) and the list zoom,
 * then checks that ui_cmd_render divides layout units back into game pixels
 * for the renderer/null path. Also pins the resize fallback: the effective
 * zoom must divide the window's integer game scale.
 */
#include "clay.h"

#include "engine/fonts.h"
#include "engine/uicmd.h"
#include "engine/uicmd_clay.h"
#include "hud.h"
#include "ui_canvas.h"
#include "ui_shell.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define W DSUN_UI_W
#define H DSUN_UI_H
#define Z 2
#define CW (W * Z)
#define CH (H * Z)

static void make_palette(engine_palette *pal)
{
    int i;
    for (i = 0; i < 256; i++) {
        pal->r[i] = (uint8_t)i;
        pal->g[i] = (uint8_t)((i * 3 + 1) & 0xFF);
        pal->b[i] = (uint8_t)((i * 7 + 3) & 0xFF);
    }
}

static int border_at(const ui_cmd_list *l, int x, int y, int w, int h)
{
    int i;
    for (i = 0; i < l->n; i++)
        if (l->cmd[i].kind == UI_CMD_BORDER && l->cmd[i].x == x &&
            l->cmd[i].y == y && l->cmd[i].w == w && l->cmd[i].h == h)
            return 1;
    return 0;
}

static int image_at(const ui_cmd_list *l, const res_bitmap *bm, int x, int y,
                    int w, int h, int sw, int sh)
{
    int i;
    for (i = 0; i < l->n; i++)
        if (l->cmd[i].kind == UI_CMD_IMAGE9 && l->cmd[i].image == bm &&
            l->cmd[i].x == x && l->cmd[i].y == y && l->cmd[i].w == w &&
            l->cmd[i].h == h && l->cmd[i].src_w == sw && l->cmd[i].src_h == sh)
            return 1;
    return 0;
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
    Clay_Dimensions md;
    Clay_StringSlice slice;
    int i;

    make_palette(&pal);
    memset(&u, 0, sizeof(u));
    ui_init(&u, frame, W, H, W);
    u.ui_zoom = Z;
    assert(gpl_font_bind(&body, dsun_font_bitty, dsun_font_bitty_len) == 0);
    assert(gpl_font_bind(&title, dsun_font_anvil, dsun_font_anvil_len) == 0);
    ui_set_font(&u, &body);
    ui_set_title_font(&u, &title);
    u.fg = 45;
    u.border = 25;
    u.title_fg = 45;

    /* the measure callback works in layout units */
    slice.chars = "AB";
    slice.length = 2;
    md = ui_clay_measure(slice, NULL, &u);
    assert((int)md.height == body.height * Z);
    assert(md.width > 0);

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
    s = hud_add_party(&h);
    assert(s);
    s->name = "Gerakis";
    s->hp = 20;
    s->max_hp = 20;
    s->main = 1;
    s->figure = &face;
    a = hud_add_action(&h);
    assert(a);
    a->name = "ATTACK";
    a->label = "ATTACK";
    a->icon = &icon;

    arena = Clay_CreateArenaWithCapacityAndMemory(sizeof(clay_mem), clay_mem);
    Clay_Context *ctx = Clay_Initialize(arena, (Clay_Dimensions){CW, CH},
                           (Clay_ErrorHandler){ui_clay_error, NULL});
    assert(ctx != NULL);
    Clay_SetMeasureTextFunction(ui_clay_measure, &u);

    Clay_BeginLayout();
    hud_build(&h, &pal, &u, 0, 0);
    cmds = Clay_EndLayout(0.0f);
    assert(cmds.length > 0);
    ui_cmd_reset(lp);
    ui_clay_commands(lp, &cmds, &pal, CW, CH, Z);
    assert(lp->zoom == Z);
    assert(!lp->overflow);

    /* left-band slot (1,10,30,47) and its portrait crop, doubled */
    assert(border_at(lp, 2, 20, 60, 94));
    assert(image_at(lp, &face, 6, 24, 52, 60, 26, 30));
    /* right-band action button (359,40,18,18) and icon, doubled */
    assert(border_at(lp, 718, 80, 36, 36));
    assert(image_at(lp, &icon, 720, 82, 32, 32, 0, 0));
    /* screen buttons stacked at the window's top right, doubled */
    assert(border_at(lp, 704, 8, 64, 28));
    assert(border_at(lp, 704, 40, 64, 28));

    /* the 1x replay divides layout units back to game pixels */
    memset(frame, 0, sizeof(frame));
    ui_cmd_reset(lp);
    {
        ui_cmd *c = ui_cmd_push(lp, UI_CMD_RECT);
        assert(c);
        c->x = 40;
        c->y = 20;
        c->w = 20;
        c->h = 10;
        c->color = 5;
        c->clip_w = CW;
        c->clip_h = CH;
    }
    lp->zoom = Z;
    ui_cmd_render(lp, &u);
    assert(frame[10 * W + 20] == 5);
    assert(frame[10 * W + 29] == 5);
    assert(frame[14 * W + 29] == 5);
    assert(frame[10 * W + 19] == 0);
    assert(frame[9 * W + 20] == 0);
    assert(frame[10 * W + 30] == 0);
    assert(frame[15 * W + 20] == 0);

    /* resize fallback: the UI canvas scale must divide the game scale */
    assert(dsun_shell_fit_zoom(2, 4) == 2);
    assert(dsun_shell_fit_zoom(2, 5) == 1);
    assert(dsun_shell_fit_zoom(2, 3) == 1);
    assert(dsun_shell_fit_zoom(2, 2) == 2);
    assert(dsun_shell_fit_zoom(2, 1) == 1);
    assert(dsun_shell_fit_zoom(4, 8) == 4);
    assert(dsun_shell_fit_zoom(4, 6) == 3);
    assert(dsun_shell_fit_zoom(4, 5) == 1);
    assert(dsun_shell_fit_zoom(2, 0) == 2);
    assert(dsun_shell_set_zoom(&u, 1) == 1 && u.ui_zoom == 1);
    assert(dsun_shell_set_zoom(&u, 0) == 1 && u.ui_zoom == 1);
    assert(dsun_shell_set_zoom(&u, 9) == 4 && u.ui_zoom == 4);

    printf("test_ui_zoom: ok (2x Hud boxes, scaled replay, resize zoom)\n");
    (void)i;
    return 0;
}
