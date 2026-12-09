/* engine/uicmd_clay.c — the Clay bridge and its single implementation TU. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#define CLAY_IMPLEMENTATION
#include "engine/uicmd_clay.h"

#include <stdio.h>
#include <string.h>

#define UICLAY_CLIP_MAX 8

static int snap(float v)
{
    return (int)(v < 0 ? v - 0.5f : v + 0.5f);
}

Clay_Color ui_clay_color(const engine_palette *pal, uint8_t idx)
{
    if (!pal)
        return (Clay_Color){0, 0, 0, 255};
    return (Clay_Color){pal->r[idx], pal->g[idx], pal->b[idx], 255};
}

int ui_clay_palette_index(const engine_palette *pal, Clay_Color c)
{
    int i, best = -1;
    long best_d = 0x7fffffffL;
    if (!pal || c.a <= 0)
        return -1;
    for (i = 0; i < 256; i++) {
        long dr = (long)pal->r[i] - (long)c.r;
        long dg = (long)pal->g[i] - (long)c.g;
        long db = (long)pal->b[i] - (long)c.b;
        long d = dr * dr + dg * dg + db * db;
        if (d < best_d) {
            best_d = d;
            best = i;
            if (d == 0)
                break;
        }
    }
    return best;
}

Clay_Dimensions ui_clay_measure(Clay_StringSlice text,
                                Clay_TextElementConfig *config, void *userData)
{
    const ui *u = (const ui *)userData;
    const gpl_font *f = NULL;
    Clay_Dimensions d = {0, 0};
    int i, zoom;
    if (!u)
        return d;
    zoom = u->ui_zoom > 0 ? u->ui_zoom : 1;
    if (config && config->fontId == UI_CMD_FONT_TITLE)
        f = u->title_font ? u->title_font : u->font;
    else
        f = u->font;
    if (!text.chars || text.length <= 0)
        return d;
    if (!f) {
        d.width = (float)(text.length * UI_TEXT_ADVANCE * zoom);
        d.height = (float)(UI_TEXT_HEIGHT * zoom);
        return d;
    }
    for (i = 0; i < text.length; i++) {
        unsigned char ch = (unsigned char)text.chars[i];
        if (f == u->title_font) {
            int w;
            const uint8_t *px;
            d.width += (float)(gpl_font_glyph(f, ch, &w, &px) == 0 ? w + 1 : 4);
        } else {
            d.width += (float)gpl_font_advance(f, ch);
        }
    }
    /* the font metrics are game pixels; the layout is in UI units */
    d.width = d.width * (float)zoom;
    if (config)
        d.width += (float)config->letterSpacing;
    d.height = (float)(f->height * zoom);
    return d;
}

void ui_clay_error(Clay_ErrorData err)
{
    fprintf(stderr, "uiclay: error %d: %.*s\n", (int)err.errorType,
            (int)err.errorText.length,
            err.errorText.chars ? err.errorText.chars : "");
}

void ui_clay_commands(ui_cmd_list *l, const Clay_RenderCommandArray *cmds,
                      const engine_palette *pal, int canvas_w, int canvas_h,
                      int zoom)
{
    Clay_BoundingBox clip[UICLAY_CLIP_MAX];
    int clip_n = 0;
    int i;
    if (!l || !cmds)
        return;
    if (canvas_w <= 0 || canvas_h <= 0)
        return;
    l->zoom = zoom > 0 ? zoom : 1;
    clip[0] = (Clay_BoundingBox){0, 0, (float)canvas_w, (float)canvas_h};
    clip_n = 1;
    for (i = 0; i < cmds->length; i++) {
        const Clay_RenderCommand *rc = &cmds->internalArray[i];
        const Clay_BoundingBox *cb = &rc->boundingBox;
        ui_cmd *c;
        int x0, y0, x1, y1, color;
        if (rc->commandType == CLAY_RENDER_COMMAND_TYPE_SCISSOR_START) {
            if (clip_n < UICLAY_CLIP_MAX) {
                const Clay_BoundingBox *top = &clip[clip_n - 1];
                int ax0 = snap(cb->x), ay0 = snap(cb->y);
                int ax1 = snap(cb->x + cb->width);
                int ay1 = snap(cb->y + cb->height);
                int bx0 = snap(top->x), by0 = snap(top->y);
                int bx1 = snap(top->x + top->width);
                int by1 = snap(top->y + top->height);
                clip[clip_n].x = (float)(ax0 > bx0 ? ax0 : bx0);
                clip[clip_n].y = (float)(ay0 > by0 ? ay0 : by0);
                clip[clip_n].width =
                    (float)((ax1 < bx1 ? ax1 : bx1) - (ax0 > bx0 ? ax0 : bx0));
                clip[clip_n].height =
                    (float)((ay1 < by1 ? ay1 : by1) - (ay0 > by0 ? ay0 : by0));
                if (clip[clip_n].width < 0)
                    clip[clip_n].width = 0;
                if (clip[clip_n].height < 0)
                    clip[clip_n].height = 0;
                clip_n++;
            }
            continue;
        }
        if (rc->commandType == CLAY_RENDER_COMMAND_TYPE_SCISSOR_END) {
            if (clip_n > 1)
                clip_n--;
            continue;
        }
        if (rc->commandType != CLAY_RENDER_COMMAND_TYPE_RECTANGLE &&
            rc->commandType != CLAY_RENDER_COMMAND_TYPE_BORDER &&
            rc->commandType != CLAY_RENDER_COMMAND_TYPE_TEXT &&
            rc->commandType != CLAY_RENDER_COMMAND_TYPE_IMAGE &&
            rc->commandType != CLAY_RENDER_COMMAND_TYPE_CUSTOM)
            continue;
        x0 = snap(cb->x);
        y0 = snap(cb->y);
        x1 = snap(cb->x + cb->width);
        y1 = snap(cb->y + cb->height);
        if (x1 <= x0 || y1 <= y0)
            continue;
        switch (rc->commandType) {
        case CLAY_RENDER_COMMAND_TYPE_RECTANGLE:
            color = ui_clay_palette_index(
                pal, rc->renderData.rectangle.backgroundColor);
            if (color < 0)
                continue;
            c = ui_cmd_push(l, UI_CMD_RECT);
            if (!c)
                return;
            c->color = (uint8_t)color;
            break;
        case CLAY_RENDER_COMMAND_TYPE_BORDER:
            color = ui_clay_palette_index(pal, rc->renderData.border.color);
            if (color < 0)
                continue;
            c = ui_cmd_push(l, UI_CMD_BORDER);
            if (!c)
                return;
            c->color = (uint8_t)color;
            c->edge_l = (uint8_t)rc->renderData.border.width.left;
            c->edge_t = (uint8_t)rc->renderData.border.width.top;
            c->edge_r = (uint8_t)rc->renderData.border.width.right;
            c->edge_b = (uint8_t)rc->renderData.border.width.bottom;
            break;
        case CLAY_RENDER_COMMAND_TYPE_TEXT: {
            const Clay_TextRenderData *t = &rc->renderData.text;
            int at = ui_cmd_set_text(l, t->stringContents.chars,
                                     t->stringContents.length);
            if (at < 0)
                continue;
            color = ui_clay_palette_index(pal, t->textColor);
            if (color < 0)
                continue;
            c = ui_cmd_push(l, UI_CMD_TEXT);
            if (!c)
                return;
            c->color = (uint8_t)color;
            c->text = at;
            c->font = t->fontId == UI_CMD_FONT_TITLE ? UI_CMD_FONT_TITLE
                                                     : UI_CMD_FONT_BODY;
            break;
        }
        case CLAY_RENDER_COMMAND_TYPE_IMAGE:
            c = ui_cmd_push(l, UI_CMD_IMAGE);
            if (!c)
                return;
            c->image = (const res_bitmap *)rc->renderData.image.imageData;
            break;
        case CLAY_RENDER_COMMAND_TYPE_CUSTOM: {
            const ui_nine_slice *ns =
                (const ui_nine_slice *)rc->renderData.custom.customData;
            if (!ns || !ns->image)
                continue;
            c = ui_cmd_push(l, UI_CMD_IMAGE9);
            if (!c)
                return;
            c->image = ns->image;
            c->opaque = ns->opaque;
            c->edge_l = ns->l;
            c->edge_t = ns->t;
            c->edge_r = ns->r;
            c->edge_b = ns->b;
            c->tile = ns->tile;
            c->src_x = ns->sx;
            c->src_y = ns->sy;
            c->src_w = ns->sw;
            c->src_h = ns->sh;
            break;
        }
        default:
            continue;
        }
        c->x = x0;
        c->y = y0;
        c->w = x1 - x0;
        c->h = y1 - y0;
        c->clip_x = (int)clip[clip_n - 1].x;
        c->clip_y = (int)clip[clip_n - 1].y;
        c->clip_w = (int)clip[clip_n - 1].width;
        c->clip_h = (int)clip[clip_n - 1].height;
    }
}
