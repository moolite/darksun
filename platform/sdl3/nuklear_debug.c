/* platform/sdl3/nuklear_debug.c — Nuklear drawn through SDL3's renderer.
 *
 * Nuklear is a single-header library (third_party/nuklear/nuklear.h, MIT).
 * This is a deliberately small backend: Nuklear outputs triangles, and we
 * feed them to SDL_RenderGeometry. The debug console is passive (no mouse
 * or text input); the app toggles it with F1 and fills a plain snapshot.
 */
#define NK_INCLUDE_FIXED_TYPES
#define NK_INCLUDE_STANDARD_IO
#define NK_INCLUDE_STANDARD_VARARGS
#define NK_INCLUDE_DEFAULT_ALLOCATOR
#define NK_INCLUDE_VERTEX_BUFFER_OUTPUT
#define NK_INCLUDE_FONT_BAKING
#define NK_INCLUDE_DEFAULT_FONT
#define NK_IMPLEMENTATION
#include "nuklear.h"

#include "nuklear_debug.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct debug_vertex {
    float position[2];
    float uv[2];
    nk_byte col[4];
};

struct sdl3_debug {
    SDL_Renderer *ren;
    SDL_Texture *font_tex;
    struct nk_context ctx;
    struct nk_font_atlas atlas;
    struct nk_draw_null_texture null;
    struct nk_convert_config config;
    struct nk_buffer cmds, vbuf, ebuf;
    int ctx_ready;
    int buffers_ready;
    int font_px; /* baked UI font height, from the window height */
};

static struct nk_draw_vertex_layout_element debug_vertex_layout[] = {
    {NK_VERTEX_POSITION, NK_FORMAT_FLOAT,
     NK_OFFSETOF(struct debug_vertex, position)},
    {NK_VERTEX_TEXCOORD, NK_FORMAT_FLOAT, NK_OFFSETOF(struct debug_vertex, uv)},
    {NK_VERTEX_COLOR, NK_FORMAT_R8G8B8A8, NK_OFFSETOF(struct debug_vertex, col)},
    {NK_VERTEX_LAYOUT_END}};

sdl3_debug *sdl3_debug_create(SDL_Renderer *ren, int w, int h)
{
    sdl3_debug *d;
    struct nk_font *font;
    const void *pixels;
    int tw = 0, th = 0;
    (void)w;
    (void)h;
    if (!ren)
        return NULL;
    d = (sdl3_debug *)calloc(1, sizeof(*d));
    if (!d)
        return NULL;
    d->ren = ren;
    d->config.vertex_layout = debug_vertex_layout;
    d->config.vertex_size = sizeof(struct debug_vertex);
    d->config.vertex_alignment = NK_ALIGNOF(struct debug_vertex);
    d->config.circle_segment_count = 22;
    d->config.arc_segment_count = 22;
    d->config.curve_segment_count = 22;
    d->config.global_alpha = 1.0f;
    /* Native-resolution UI: the debug font follows the window height, so a
     * 1280x800 window gets a crisp ~17 px font instead of an 8 px game font
     * stretched by the game's integer scale. */
    d->font_px = h / 45;
    if (d->font_px < 12)
        d->font_px = 12;
    if (d->font_px > 24)
        d->font_px = 24;

    nk_font_atlas_init_default(&d->atlas);
    nk_font_atlas_begin(&d->atlas);
    font = nk_font_atlas_add_default(&d->atlas, (float)d->font_px, NULL);
    if (!font)
        goto fail;
    pixels = nk_font_atlas_bake(&d->atlas, &tw, &th, NK_FONT_ATLAS_RGBA32);
    if (!pixels || tw <= 0 || th <= 0)
        goto fail;
    d->font_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                    SDL_TEXTUREACCESS_STATIC, tw, th);
    if (!d->font_tex)
        goto fail;
    if (!SDL_UpdateTexture(d->font_tex, NULL, pixels, tw * 4))
        goto fail;
    SDL_SetTextureBlendMode(d->font_tex, SDL_BLENDMODE_BLEND);
    nk_font_atlas_end(&d->atlas, nk_handle_ptr(d->font_tex), &d->null);
    d->config.tex_null = d->null;
    if (!nk_init_default(&d->ctx, &font->handle))
        goto fail;
    d->ctx_ready = 1;
    nk_buffer_init_default(&d->cmds);
    nk_buffer_init_default(&d->vbuf);
    nk_buffer_init_default(&d->ebuf);
    d->buffers_ready = 1;
    /* a dark, mostly opaque panel so the game stays visible at the edges */
    d->ctx.style.window.background = nk_rgba(10, 12, 18, 235);
    d->ctx.style.window.fixed_background =
        nk_style_item_color(nk_rgba(10, 12, 18, 235));
    d->ctx.style.window.border_color = nk_rgb(80, 105, 125);
    d->ctx.style.window.header.label_normal = nk_rgb(220, 230, 240);
    d->ctx.style.text.color = nk_rgb(200, 214, 228);
    return d;

fail:
    sdl3_debug_destroy(d);
    return NULL;
}

void sdl3_debug_draw(sdl3_debug *d, const engine_debug *dbg, int w, int h)
{
    const struct debug_vertex *verts;
    const nk_draw_index *indices;
    struct nk_draw_command *cmd;
    int max_lines, i, row;
    float panel_w;
    unsigned int vcount;

    if (!d || !d->ctx_ready || !dbg)
        return;

    nk_input_begin(&d->ctx);
    nk_input_end(&d->ctx);
    row = d->font_px + 4;
    panel_w = (float)w * 0.72f;
    if (panel_w < 520.0f)
        panel_w = (float)w - 16.0f;
    if (panel_w > (float)w - 16.0f)
        panel_w = (float)w - 16.0f;
    if (nk_begin(&d->ctx, dbg->title[0] ? dbg->title : "DEBUG",
                 nk_rect(8, 8, panel_w, (float)h - 16),
                 NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_NO_SCROLLBAR)) {
        max_lines = (h - 36) / row;
        if (max_lines < 1)
            max_lines = 1;
        for (i = 0; i < dbg->nlines && i < max_lines; i++) {
            nk_layout_row_dynamic(&d->ctx, (float)row, 1);
            nk_label(&d->ctx, dbg->lines[i], NK_TEXT_LEFT);
        }
    }
    nk_end(&d->ctx);

    nk_buffer_clear(&d->cmds);
    nk_buffer_clear(&d->vbuf);
    nk_buffer_clear(&d->ebuf);
    nk_convert(&d->ctx, &d->cmds, &d->vbuf, &d->ebuf, &d->config);

    verts = (const struct debug_vertex *)nk_buffer_memory_const(&d->vbuf);
    vcount = (unsigned int)(nk_buffer_total(&d->vbuf) /
                            sizeof(struct debug_vertex));
    indices = (const nk_draw_index *)nk_buffer_memory_const(&d->ebuf);

    if (vcount > 0) {
        SDL_Vertex *sv =
            (SDL_Vertex *)malloc((size_t)vcount * sizeof(*sv));
        int *si = NULL;
        unsigned int j;
        if (sv) {
            for (j = 0; j < vcount; j++) {
                sv[j].position.x = verts[j].position[0];
                sv[j].position.y = verts[j].position[1];
                sv[j].color.r = verts[j].col[0] / 255.0f;
                sv[j].color.g = verts[j].col[1] / 255.0f;
                sv[j].color.b = verts[j].col[2] / 255.0f;
                sv[j].color.a = verts[j].col[3] / 255.0f;
                sv[j].tex_coord.x = verts[j].uv[0];
                sv[j].tex_coord.y = verts[j].uv[1];
            }
            nk_draw_foreach(cmd, &d->ctx, &d->cmds) {
                SDL_Rect clip;
                unsigned int k;
                if (!cmd->elem_count)
                    continue;
                si = (int *)realloc(si,
                                    (size_t)cmd->elem_count * sizeof(int));
                if (!si)
                    break;
                for (k = 0; k < cmd->elem_count; k++)
                    si[k] = (int)indices[k];
                clip.x = (int)cmd->clip_rect.x;
                clip.y = (int)cmd->clip_rect.y;
                clip.w = (int)cmd->clip_rect.w;
                clip.h = (int)cmd->clip_rect.h;
                SDL_SetRenderClipRect(d->ren, &clip);
                SDL_RenderGeometry(d->ren, (SDL_Texture *)cmd->texture.ptr,
                                   sv, (int)vcount, si,
                                   (int)cmd->elem_count);
                indices += cmd->elem_count;
            }
            SDL_SetRenderClipRect(d->ren, NULL);
            free(si);
            free(sv);
        }
    }
    nk_clear(&d->ctx);
}

void sdl3_debug_destroy(sdl3_debug *d)
{
    if (!d)
        return;
    if (d->buffers_ready) {
        nk_buffer_free(&d->cmds);
        nk_buffer_free(&d->vbuf);
        nk_buffer_free(&d->ebuf);
        d->buffers_ready = 0;
    }
    if (d->ctx_ready) {
        nk_free(&d->ctx);
        d->ctx_ready = 0;
    }
    nk_font_atlas_clear(&d->atlas);
    if (d->font_tex)
        SDL_DestroyTexture(d->font_tex);
    free(d);
}
