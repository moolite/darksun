/* engine/uicmd.c — software replay of the widget display list. */
#include "engine/uicmd.h"
#include "engine/uiart.h"

#include <string.h>

void ui_cmd_reset(ui_cmd_list *l)
{
    if (!l)
        return;
    l->n = 0;
    l->overflow = 0;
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
    int i;
    if (!l || !u)
        return;
    for (i = 0; i < l->n; i++) {
        const ui_cmd *c = &l->cmd[i];
        if (c->w <= 0 || c->h <= 0 || c->clip_w <= 0 || c->clip_h <= 0)
            continue;
        ui_set_clip(u, c->clip_x, c->clip_y, c->clip_w, c->clip_h);
        switch (c->kind) {
        case UI_CMD_RECT:
            ui_rect(u, c->x, c->y, c->w, c->h, c->color);
            break;
        case UI_CMD_BORDER:
            render_border(c, u);
            break;
        case UI_CMD_TEXT: {
            const char *s = ui_cmd_text_of(l, c);
            if (c->font == UI_CMD_FONT_TITLE)
                ui_text_title(u, c->x, c->y, s, c->color);
            else
                ui_text(u, c->x, c->y, s, c->color);
            break;
        }
        case UI_CMD_IMAGE:
            if (c->image && c->image->px)
                uiart_blit(u, c->image, c->x, c->y, 0);
            break;
        default:
            break;
        }
    }
    ui_reset_clip(u);
}
