/* ui_skin.c — hand-sliced original interface art, composed as Clay pieces. */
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

    /* 10003: 40x20 corner bosses; the straight runs use clean strips away
     * from the centre peaks (top x=60..99, bottom x=60..99, sides y=40..79). */
    s->f_cw = 40;
    s->f_ch = 20;
    s->f_tl = (ui_nine_slice){f, 0, 0, 0, 0, 0, 0, 0, 40, 20, 0};
    s->f_tr = (ui_nine_slice){f, 0, 0, 0, 0, 0, 225, 0, 40, 20, 0};
    s->f_bl = (ui_nine_slice){f, 0, 0, 0, 0, 0, 0, 158, 40, 20, 0};
    s->f_br = (ui_nine_slice){f, 0, 0, 0, 0, 0, 225, 158, 40, 20, 0};
    s->f_top = (ui_nine_slice){f, 0, 0, 0, 0, 1, 60, 0, 40, 20, 0};
    s->f_bot = (ui_nine_slice){f, 0, 0, 0, 0, 1, 60, 158, 40, 20, 0};
    s->f_left = (ui_nine_slice){f, 0, 0, 0, 0, 1, 0, 40, 40, 40, 0};
    s->f_right = (ui_nine_slice){f, 0, 0, 0, 0, 1, 225, 40, 40, 40, 0};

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
    int l, t;
    if (!s || !s->ready || w <= 2 * s->f_cw || h <= 2 * s->f_ch)
        return 0;
    l = s->f_cw;
    t = s->f_ch;
    place(&s->f_tl, x, y, l, t, z, zoom, id);
    place(&s->f_tr, x + w - l, y, l, t, z, zoom, id);
    place(&s->f_bl, x, y + h - t, l, t, z, zoom, id);
    place(&s->f_br, x + w - l, y + h - t, l, t, z, zoom, id);
    place(&s->f_top, x + l, y, w - 2 * l, t, z, zoom, id);
    place(&s->f_bot, x + l, y + h - t, w - 2 * l, t, z, zoom, id);
    place(&s->f_left, x, y + t, l, h - 2 * t, z, zoom, id);
    place(&s->f_right, x + w - l, y + t, l, h - 2 * t, z, zoom, id);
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
