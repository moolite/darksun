/* engine/uicmd.c — software replay of the widget display list. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/uicmd.h"
#include "engine/uiart.h"

#include <string.h>

void ui_cmd_reset(ui_cmd_list *l)
{
    if (!l)
        return;
    l->n = 0;
    l->overflow = 0;
    l->zoom = 1;
    l->text_len = 0;
    l->text[0] = '\0';
}

ui_cmd *ui_cmd_push(ui_cmd_list *l, int kind)
{
    ui_cmd *c;
    if (!l || l->n >= UI_CMD_MAX) {
        if (l)
            l->overflow = 1;
        return NULL;
    }
    c = &l->cmd[l->n++];
    memset(c, 0, sizeof(*c));
    c->kind = kind;
    c->text = -1;
    c->font = UI_CMD_FONT_BODY;
    return c;
}

int ui_cmd_set_text(ui_cmd_list *l, const char *s, int len)
{
    int at;
    if (!l || !s || len < 0)
        return -1;
    if (l->text_len + (size_t)len + 1 > sizeof(l->text)) {
        l->overflow = 1;
        return -1;
    }
    at = (int)l->text_len;
    memcpy(l->text + l->text_len, s, (size_t)len);
    l->text_len += (size_t)len;
    l->text[l->text_len++] = '\0';
    return at;
}

const char *ui_cmd_text_of(const ui_cmd_list *l, const ui_cmd *c)
{
    if (!l || !c || c->text < 0 || (size_t)c->text >= l->text_len)
        return "";
    return l->text + c->text;
}

void ui_nine_slice_regions(const ui_cmd *c, ui_slice_region out[9], int zoom)
{
    int z = zoom > 0 ? zoom : 1;
    const res_bitmap *bm;
    int bx, by, bw, bh, sl, sr, st, sb, dl, dr, dt, db, smw, smh, dmw, dmh;
    int sx[3], sw[3], dx[3], dw[3];
    int sy[3], sh[3], dy[3], dh[3];
    int i, j;

    if (!out)
        return;
    memset(out, 0, sizeof(ui_slice_region) * 9);
    if (!c || !c->image || !c->image->px || c->w <= 0 || c->h <= 0)
        return;
    bm = c->image;
    bx = c->src_x;
    by = c->src_y;
    bw = c->src_w > 0 ? c->src_w : bm->w;
    bh = c->src_h > 0 ? c->src_h : bm->h;
    if (bx < 0) {
        bw += bx;
        bx = 0;
    }
    if (by < 0) {
        bh += by;
        by = 0;
    }
    if (bx + bw > bm->w)
        bw = bm->w - bx;
    if (by + bh > bm->h)
        bh = bm->h - by;
    if (bw <= 0 || bh <= 0)
        return;
    sl = c->edge_l;
    if (sl > bw)
        sl = bw;
    sr = c->edge_r;
    if (sr > bw - sl)
        sr = bw - sl;
    st = c->edge_t;
    if (st > bh)
        st = bh;
    sb = c->edge_b;
    if (sb > bh - st)
        sb = bh - st;
    smw = bw - sl - sr;
    smh = bh - st - sb;

    dl = sl * z;
    dr = sr * z;
    dt = st * z;
    db = sb * z;
    if (dl + dr > c->w) {
        dl = c->w / 2;
        dr = c->w - dl;
    }
    if (dt + db > c->h) {
        dt = c->h / 2;
        db = c->h - dt;
    }
    dmw = c->w - dl - dr;
    dmh = c->h - dt - db;
    if (dmw < 0)
        dmw = 0;
    if (dmh < 0)
        dmh = 0;

    sx[0] = bx;
    sw[0] = sl;
    dx[0] = c->x;
    dw[0] = dl;
    sx[1] = bx + sl;
    sw[1] = smw;
    dx[1] = c->x + dl;
    dw[1] = dmw;
    sx[2] = bx + bw - sr;
    sw[2] = sr;
    dx[2] = c->x + c->w - dr;
    dw[2] = dr;
    sy[0] = by;
    sh[0] = st;
    dy[0] = c->y;
    dh[0] = dt;
    sy[1] = by + st;
    sh[1] = smh;
    dy[1] = c->y + dt;
    dh[1] = dmh;
    sy[2] = by + bh - sb;
    sh[2] = sb;
    dy[2] = c->y + c->h - db;
    dh[2] = db;

    for (j = 0; j < 3; j++)
        for (i = 0; i < 3; i++) {
            ui_slice_region *r = &out[j * 3 + i];
            r->sx = sx[i];
            r->sy = sy[j];
            r->sw = sw[i];
            r->sh = sh[j];
            r->dx = dx[i];
            r->dy = dy[j];
            r->dw = dw[i];
            r->dh = dh[j];
            if (r->sw <= 0 || r->sh <= 0 || r->dw <= 0 || r->dh <= 0)
                r->sw = r->sh = r->dw = r->dh = 0;
        }
}

static void blit_region(ui *u, const res_bitmap *bm, const ui_slice_region *r,
                        int opaque)
{
    uiart_blit_part_scaled(u, bm, r->sx, r->sy, r->sw, r->sh, r->dx, r->dy,
                           r->dw, r->dh, opaque ? -1 : 0);
}

/* Tile the middle slices at their source size; non-tiled axes stretch.
 * A partial last tile crops the source (1:1). */
static void blit_region_tiled(ui *u, const res_bitmap *bm,
                              const ui_slice_region *r, int tile_x, int tile_y,
                              int opaque)
{
    int step_x, step_y, x, y;
    if (!tile_x && !tile_y) {
        blit_region(u, bm, r, opaque);
        return;
    }
    step_x = tile_x ? r->sw : r->dw;
    step_y = tile_y ? r->sh : r->dh;
    if (step_x <= 0 || step_y <= 0)
        return;
    for (y = 0; y < r->dh; y += step_y) {
        int dh = r->dh - y;
        if (dh > step_y)
            dh = step_y;
        for (x = 0; x < r->dw; x += step_x) {
            int dw = r->dw - x;
            int sw, sh;
            if (dw > step_x)
                dw = step_x;
            sw = tile_x && dw < r->sw ? dw : r->sw;
            sh = tile_y && dh < r->sh ? dh : r->sh;
            uiart_blit_part_scaled(u, bm, r->sx, r->sy, sw, sh, r->dx + x,
                                   r->dy + y, dw, dh, opaque ? -1 : 0);
        }
    }
}

static void render_image9(const ui_cmd *c, ui *u)
{
    ui_slice_region r[9];
    int i;
    ui_nine_slice_regions(c, r, 1);
    for (i = 0; i < 9; i++) {
        int col = i % 3, row = i / 3;
        int tile_x = c->tile && col == 1;
        int tile_y = c->tile && row == 1;
        if (r[i].sw <= 0 || r[i].sh <= 0 || r[i].dw <= 0 || r[i].dh <= 0)
            continue;
        if (c->tile)
            blit_region_tiled(u, c->image, &r[i], tile_x, tile_y, c->opaque);
        else
            blit_region(u, c->image, &r[i], c->opaque);
    }
}

static void render_border(const ui_cmd *c, ui *u)
{
    int l = c->edge_l, r = c->edge_r, t = c->edge_t, b = c->edge_b;
    if (l + r > c->w) {
        l = c->w / 2;
        r = c->w - l;
    }
    if (t + b > c->h) {
        t = c->h / 2;
        b = c->h - t;
    }
    if (l > 0)
        ui_rect(u, c->x, c->y, l, c->h, c->color);
    if (r > 0)
        ui_rect(u, c->x + c->w - r, c->y, r, c->h, c->color);
    if (t > 0)
        ui_rect(u, c->x + l, c->y, c->w - l - r, t, c->color);
    if (b > 0)
        ui_rect(u, c->x + l, c->y + c->h - b, c->w - l - r, b, c->color);
}

void ui_cmd_render(const ui_cmd_list *l, ui *u)
{
    int i, z;
    if (!l || !u)
        return;
    z = l->zoom > 0 ? l->zoom : 1;
    for (i = 0; i < l->n; i++) {
        const ui_cmd *c = &l->cmd[i];
        ui_cmd sc;
        int x0, y0, x1, y1, cx0, cy0, cx1, cy1;
        if (c->w <= 0 || c->h <= 0 || c->clip_w <= 0 || c->clip_h <= 0)
            continue;
        sc = *c;
        x0 = (c->x + z / 2) / z;
        y0 = (c->y + z / 2) / z;
        x1 = (c->x + c->w + z / 2) / z;
        y1 = (c->y + c->h + z / 2) / z;
        cx0 = (c->clip_x + z / 2) / z;
        cy0 = (c->clip_y + z / 2) / z;
        cx1 = (c->clip_x + c->clip_w + z / 2) / z;
        cy1 = (c->clip_y + c->clip_h + z / 2) / z;
        sc.x = x0;
        sc.y = y0;
        sc.w = x1 - x0;
        sc.h = y1 - y0;
        sc.clip_x = cx0;
        sc.clip_y = cy0;
        sc.clip_w = cx1 - cx0;
        sc.clip_h = cy1 - cy0;
        /* Border widths are UI units; IMAGE9 edge_* are source art pixels
         * (the nine regions use them directly). */
        if (sc.kind == UI_CMD_BORDER) {
            sc.edge_l = c->edge_l ? (c->edge_l + z / 2) / z : 0;
            sc.edge_t = c->edge_t ? (c->edge_t + z / 2) / z : 0;
            sc.edge_r = c->edge_r ? (c->edge_r + z / 2) / z : 0;
            sc.edge_b = c->edge_b ? (c->edge_b + z / 2) / z : 0;
        }
        if (sc.w <= 0 || sc.h <= 0 || sc.clip_w <= 0 || sc.clip_h <= 0)
            continue;
        ui_set_clip(u, sc.clip_x, sc.clip_y, sc.clip_w, sc.clip_h);
        switch (sc.kind) {
        case UI_CMD_RECT:
            ui_rect(u, sc.x, sc.y, sc.w, sc.h, sc.color);
            break;
        case UI_CMD_BORDER:
            render_border(&sc, u);
            break;
        case UI_CMD_TEXT: {
            const char *s = ui_cmd_text_of(l, c);
            if (sc.font == UI_CMD_FONT_TITLE)
                ui_text_title(u, sc.x, sc.y, s, sc.color);
            else
                ui_text(u, sc.x, sc.y, s, sc.color);
            break;
        }
        case UI_CMD_IMAGE:
            if (sc.image && sc.image->px)
                uiart_blit(u, sc.image, sc.x, sc.y, sc.opaque ? -1 : 0);
            break;
        case UI_CMD_IMAGE9:
            if (sc.image && sc.image->px)
                render_image9(&sc, u);
            break;
        default:
            break;
        }
    }
    ui_reset_clip(u);
}
