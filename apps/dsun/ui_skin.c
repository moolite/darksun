/* ui_skin.c — hand-sliced original interface art, composed as Clay pieces. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "ui_skin.h"

#include "clay.h"

#include <string.h>

static const res_bitmap *art_bmp(const uiart *a, int id)
{
    const uiart_sprite *s = uiart_get(a, UIART_BMP, id);
    if (!s || !s->ok || !s->bm.px)
        return NULL;
    return &s->bm;
}

static void place(const ui_nine_slice *ns, int x, int y, int w, int h, int z,
                  int zoom, int *id)
{
    if (!ns || !ns->image || w <= 0 || h <= 0)
        return;
    CLAY(CLAY_IDI("skin_art", (*id)++),
         {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(w * zoom)),
                                CLAY_SIZING_FIXED((float)(h * zoom))}},
          .custom = {.customData = (void *)ns},
          .floating = {.offset = {(float)(x * zoom), (float)(y * zoom)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

static void fill_rect(int x, int y, int w, int h, Clay_Color color, int z,
                      int zoom, int *id)
{
    if (w <= 0 || h <= 0)
        return;
    CLAY(CLAY_IDI("skin_fill", (*id)++),
         {.layout = {.sizing = {CLAY_SIZING_FIXED((float)(w * zoom)),
                                CLAY_SIZING_FIXED((float)(h * zoom))}},
          .backgroundColor = color,
          .floating = {.offset = {(float)(x * zoom), (float)(y * zoom)},
                       .zIndex = (int16_t)z,
                       .attachTo = CLAY_ATTACH_TO_ROOT}})
    {
    }
}

void ui_skin_load(ui_skin *s, const uiart *art)
{
    const res_bitmap *f, *p;
    if (!s)
        return;
    memset(s, 0, sizeof(*s));
    if (!art)
        return;
    f = art_bmp(art, 10003);
    p = art_bmp(art, 10000);
    if (!f || !p)
        return;

    /* 10003: cut at the GIMP guides V x=60/111/150/195, H y=50/127.
     * The corner widths/heights are native (60/70 x 50/51); the top and
     * bottom borders are three pieces with a fixed centre ornament (39 px);
     * the left/right borders keep the side ornaments in one piece.
     * Border cells repeat from the top/left instead of stretching; the last
     * partial repeat crops at its source size. */
    s->f_lw = 60;
    s->f_rw = 70;
    s->f_th = 50;
    s->f_bh = 51;
    s->f_mw = 39;
    s->f_tl = (ui_nine_slice){f, 0, 0, 0, 0, 0, 0, 0, 60, 50, 0};
    s->f_tr = (ui_nine_slice){f, 0, 0, 0, 0, 0, 195, 0, 70, 50, 0};
    s->f_bl = (ui_nine_slice){f, 0, 0, 0, 0, 0, 0, 127, 60, 51, 0};
    s->f_br = (ui_nine_slice){f, 0, 0, 0, 0, 0, 195, 127, 70, 51, 0};
    s->f_top_l = (ui_nine_slice){f, 0, 0, 0, 0, 1, 60, 0, 51, 50, 0};
    s->f_top_m = (ui_nine_slice){f, 0, 0, 0, 0, 0, 111, 0, 39, 50, 0};
    s->f_top_r = (ui_nine_slice){f, 0, 0, 0, 0, 1, 150, 0, 45, 50, 0};
    s->f_bot_l = (ui_nine_slice){f, 0, 0, 0, 0, 1, 60, 127, 51, 51, 0};
    s->f_bot_m = (ui_nine_slice){f, 0, 0, 0, 0, 0, 111, 127, 39, 51, 0};
    s->f_bot_r = (ui_nine_slice){f, 0, 0, 0, 0, 1, 150, 127, 45, 51, 0};
    s->f_left = (ui_nine_slice){f, 0, 0, 0, 0, 1, 0, 50, 60, 77, 0};
    s->f_right = (ui_nine_slice){f, 0, 0, 0, 0, 1, 195, 50, 70, 77, 0};

    /* 10000: 26x22 top corners, 26x30 bottom corners (the plaque ends);
     * clean edge strips avoid the three top peaks and the side bulges. */
    s->p_l = 26;
    s->p_t = 22;
    s->p_r = 26;
    s->p_b = 30;
    s->p_tl = (ui_nine_slice){p, 0, 0, 0, 0, 0, 0, 0, 26, 22, 0};
    s->p_tr = (ui_nine_slice){p, 0, 0, 0, 0, 0, 184, 0, 26, 22, 0};
    s->p_bl = (ui_nine_slice){p, 0, 0, 0, 0, 0, 0, 86, 26, 30, 0};
    s->p_br = (ui_nine_slice){p, 0, 0, 0, 0, 0, 184, 86, 26, 30, 0};
    s->p_top = (ui_nine_slice){p, 0, 0, 0, 0, 1, 55, 0, 30, 22, 0};
    s->p_bot = (ui_nine_slice){p, 0, 0, 0, 0, 1, 55, 86, 30, 30, 0};
    s->p_left = (ui_nine_slice){p, 0, 0, 0, 0, 1, 0, 40, 26, 30, 0};
    s->p_right = (ui_nine_slice){p, 0, 0, 0, 0, 1, 184, 40, 26, 30, 0};
    s->ready = 1;
}

int ui_skin_frame(const ui_skin *s, int x, int y, int w, int h, int zoom, int z,
                  int *id)
{
    int lw, rw, th, bh, mx, yb;
    if (!s || !s->ready || w <= s->f_lw + s->f_mw + s->f_rw ||
        h <= s->f_th + s->f_bh)
        return 0;
    lw = s->f_lw;
    rw = s->f_rw;
    th = s->f_th;
    bh = s->f_bh;
    mx = x + (w - s->f_mw) / 2;
    yb = y + h - bh;
    /* corners and centre ornaments are native; border cells repeat from
     * the top/left corner (see the tile flags in ui_skin_load). */
    place(&s->f_tl, x, y, lw, th, z, zoom, id);
    place(&s->f_top_l, x + lw, y, mx - (x + lw), th, z, zoom, id);
    place(&s->f_top_m, mx, y, s->f_mw, th, z, zoom, id);
    place(&s->f_top_r, mx + s->f_mw, y, x + w - rw - (mx + s->f_mw), th, z,
          zoom, id);
    place(&s->f_tr, x + w - rw, y, rw, th, z, zoom, id);
    place(&s->f_bl, x, yb, lw, bh, z, zoom, id);
    place(&s->f_bot_l, x + lw, yb, mx - (x + lw), bh, z, zoom, id);
    place(&s->f_bot_m, mx, yb, s->f_mw, bh, z, zoom, id);
    place(&s->f_bot_r, mx + s->f_mw, yb, x + w - rw - (mx + s->f_mw), bh, z,
          zoom, id);
    place(&s->f_br, x + w - rw, yb, rw, bh, z, zoom, id);
    place(&s->f_left, x, y + th, lw, h - th - bh, z, zoom, id);
    place(&s->f_right, x + w - rw, y + th, rw, h - th - bh, z, zoom, id);
    return 1;
}

int ui_skin_panel(const ui_skin *s, int x, int y, int w, int h, Clay_Color fill,
                  int zoom, int z, int *id)
{
    int l, t, r, b;
    if (!s || !s->ready || w <= s->p_l + s->p_r || h <= s->p_t + s->p_b)
        return 0;
    l = s->p_l;
    t = s->p_t;
    r = s->p_r;
    b = s->p_b;
    fill_rect(x + l, y + t, w - l - r, h - t - b, fill, z, zoom, id);
    place(&s->p_tl, x, y, l, t, z + 1, zoom, id);
    place(&s->p_tr, x + w - r, y, r, t, z + 1, zoom, id);
    place(&s->p_bl, x, y + h - b, l, b, z + 1, zoom, id);
    place(&s->p_br, x + w - r, y + h - b, r, b, z + 1, zoom, id);
    place(&s->p_top, x + l, y, w - l - r, t, z + 1, zoom, id);
    place(&s->p_bot, x + l, y + h - b, w - l - r, b, z + 1, zoom, id);
    place(&s->p_left, x, y + t, l, h - t - b, z + 1, zoom, id);
    place(&s->p_right, x + w - r, y + t, r, h - t - b, z + 1, zoom, id);
    return 1;
}
