/* sdl3_ui.c — palette display-list renderer for SDL_GPU.
 *
 * The CPU builds one vertex buffer per frame from the ui_cmd_list: solid
 * rects and borders carry a palette index, images and text sample one R8
 * atlas, and text additionally carries its shade/outline indices. Batches
 * are contiguous vertex ranges between clip changes; each batch becomes one
 * scissor + draw call. Glyph cells are baked with a 1 px outline ring (0xFD
 * in the atlas); the shader discards that ring when the layer has no
 * outline colour, so the cache is style-independent.
 *
 * The renderer deliberately uses the same 320x200 logical grid as the game
 * surface and the same integer window scale. A future hi-res shell (M3)
 * changes the rect/scale inputs, not the command list.
 */
#include "sdl3_ui.h"

#include "engine/font.h"
#include "engine/res.h"
#include "engine/uicmd.h"

#include <SDL3_ttf/SDL_ttf.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UI_CANVAS_W 320
#define UI_CANVAS_H 200

#define UI_ATLAS_W 2048
#define UI_ATLAS_H 2048

#define UI_VERTEX_MAX 65536
#define UI_BATCH_MAX 1024
#define UI_IMAGE_MAX 256
#define UI_PENDING_MAX 1024
#define UI_GLYPH_MAX 34 /* a 32 px glyph cell plus its 1 px outline */

struct ui_vertex {
    float x, y;
    int32_t src_x, src_y, src_w, src_h; /* atlas source rect */
    int32_t dst_x, dst_y, dst_w, dst_h; /* target pixel rect */
    uint8_t idx;     /* palette index (rect colour or text foreground) */
    uint8_t shade;   /* text: index for the font's 0x14 tone */
    uint8_t outline; /* text: index for the baked ring, 0xFF = none */
    uint8_t mode;    /* 0 solid, 1 image, 2 text */
    uint32_t scale;  /* canvas pixels per art texel (1 = device 1:1) */
};

struct ui_batch {
    int first, count;
    SDL_Rect clip;
};

struct glyph_entry {
    int ax, ay;  /* atlas origin */
    int cw, chh; /* cell size including the outline ring */
    int adv;     /* pen advance in UI pixels */
    int ok;      /* the cell was uploaded */
};

struct font_cache {
    const gpl_font *font;
    int is_title;
    int ready;
    struct glyph_entry g[256];
};

struct image_entry {
    const res_bitmap *bm;
    int ax, ay;
};

struct atlas_upload {
    uint32_t off;
    int x, y, w, h;
};

struct sdl3_ui {
    SDL_GPUDevice *dev;
    SDL_GPUShader *vs, *fs;
    SDL_GPUGraphicsPipeline *pipe;
    SDL_GPUSampler *sampler;
    SDL_GPUTexture *atlas;
    SDL_GPUBuffer *vbo;
    SDL_GPUTransferBuffer *vxfer;
    SDL_GPUTransferBuffer *atlas_xfer;

    struct ui_vertex *verts;
    int nverts;
    struct ui_batch batches[UI_BATCH_MAX];
    int nbatches;
    int have_batch;
    SDL_Rect cur_clip;

    int shelf_x, shelf_y, shelf_h;
    void *atlas_map;
    size_t atlas_off;
    struct atlas_upload pending[UI_PENDING_MAX];
    int npending;
    int atlas_error;
    int atlas_warned;
    int vert_error;

    struct font_cache body, title;
    struct image_entry images[UI_IMAGE_MAX];
    int nimages;

    int gx, gy, scale; /* native pixels per UI unit */
    int zoom;          /* UI units per game pixel */
    int game_scale;    /* native pixels per game pixel = scale * zoom */
    int target_w, target_h;

    /* Hybrid vector text (desktop). SDL_ttf rasterizes glyphs at the window
     * scale into a separate R8 atlas; the shader composites the coverage
     * over the palette panel. The bitmap glyph path remains the fallback and
     * the parity oracle. */
    int vector_text, vec_active;
    int ttf_inited;
    TTF_Font *ttf_body, *ttf_title;
    int ttf_body_px, ttf_title_px;
    int ttf_body_design, ttf_title_design; /* 0 = free scaling */
    SDL_GPUTexture *text_atlas;
    SDL_GPUTransferBuffer *text_xfer;
    int text_shelf_x, text_shelf_y, text_shelf_h;
    void *text_map;
    size_t text_off;
    struct atlas_upload text_pending[UI_PENDING_MAX];
    int text_npending;
    int text_warned;
    int text_pad; /* outline radius, native px */
    int vec_pad;  /* text_pad the cached glyph cells were baked with */
    uint8_t *vec_cell;
    size_t vec_cell_cap;
    struct vec_glyph {
        int ax, ay; /* quad source origin in the text atlas */
        int w, h;   /* glyph surface size */
        int pw, ph; /* surface plus the two sides of ring padding */
        int qx, qy; /* surface origin relative to the pen/baseline */
        int adv, ok;
    } vec[2][256];
};

/* Read an integer override from the environment; empty/unset -> def. */
static int env_int(const char *name, int def)
{
    const char *s = getenv(name);
    if (!s || !s[0])
        return def;
    return atoi(s);
}

/* Pixel fonts are only crisp at integer multiples of their design size.
 * Round to the nearest multiple (or up for headings), then step down until
 * the em box fits the layout line. design <= 1 keeps free scaling. */
static int snap_px_size(int nominal, int design, int max_h, int round_up)
{
    int n;
    if (design <= 1 || nominal <= 0)
        return nominal;
    n = (nominal + design / 2) / design;
    if (round_up && n * design < nominal)
        n++;
    if (n < 1)
        n = 1;
    while (n > 1 && n * design > max_h)
        n--;
    return n * design;
}

static const char *font_path(const char *face_env, const char *shared_env,
                             const char *def)
{
    const char *s = face_env ? getenv(face_env) : NULL;
    if (!s || !s[0])
        s = shared_env ? getenv(shared_env) : NULL;
    if (!s || !s[0])
        s = def;
    return s;
}

static const sdl3_shader_blob *
find_blob(const char *name, sdl3_shader_stage stage, sdl3_shader_format format)
{
    size_t i;
    for (i = 0; i < sdl3_shader_blob_count; i++) {
        const sdl3_shader_blob *b = &sdl3_shader_blobs[i];
        if (b->stage == stage && b->format == format &&
            strcmp(b->name, name) == 0)
            return b;
    }
    return NULL;
}

static SDL_GPUShader *make_shader(SDL_GPUDevice *dev,
                                  const sdl3_shader_blob *blob,
                                  SDL_GPUShaderStage stage, Uint32 num_samplers,
                                  SDL_GPUShaderFormat format)
{
    SDL_GPUShaderCreateInfo info;
    memset(&info, 0, sizeof(info));
    info.code = blob->data;
    info.code_size = blob->size;
    info.entrypoint = blob->entrypoint;
    info.format = format;
    info.stage = stage;
    info.num_samplers = num_samplers;
    return SDL_CreateGPUShader(dev, &info);
}

static int atlas_alloc(sdl3_ui *ui, int w, int h, int *x, int *y)
{
    if (w <= 0 || h <= 0 || w > UI_ATLAS_W || h > UI_ATLAS_H)
        return 0;
    if (ui->shelf_x + w > UI_ATLAS_W) {
        ui->shelf_y += ui->shelf_h + 1;
        ui->shelf_x = 0;
        ui->shelf_h = 0;
    }
    if (ui->shelf_y + h > UI_ATLAS_H)
        return 0;
    *x = ui->shelf_x;
    *y = ui->shelf_y;
    ui->shelf_x += w + 1;
    if (h > ui->shelf_h)
        ui->shelf_h = h;
    return 1;
}

static int atlas_begin(sdl3_ui *ui)
{
    if (ui->atlas_map)
        return 1;
    ui->atlas_map = SDL_MapGPUTransferBuffer(ui->dev, ui->atlas_xfer, true);
    ui->atlas_off = 0;
    if (!ui->atlas_map) {
        if (!ui->atlas_error)
            fprintf(stderr, "sdl3: ui atlas upload map: %s\n", SDL_GetError());
        ui->atlas_error = 1;
        return 0;
    }
    return 1;
}

static int atlas_add(sdl3_ui *ui, const uint8_t *px, int w, int h, int *ax,
                     int *ay)
{
    size_t bytes = (size_t)w * (size_t)h;
    int x, y;
    if (!px || !atlas_alloc(ui, w, h, &x, &y)) {
        if (!ui->atlas_warned)
            fprintf(stderr, "sdl3: ui atlas full\n");
        ui->atlas_warned = 1;
        return 0;
    }
    if (ui->npending >= UI_PENDING_MAX ||
        ui->atlas_off + bytes > (size_t)UI_ATLAS_W * UI_ATLAS_H) {
        if (!ui->atlas_warned)
            fprintf(stderr, "sdl3: ui atlas upload overflow\n");
        ui->atlas_warned = 1;
        return 0;
    }
    if (!atlas_begin(ui))
        return 0;
    memcpy((uint8_t *)ui->atlas_map + ui->atlas_off, px, bytes);
    ui->pending[ui->npending].off = (uint32_t)ui->atlas_off;
    ui->pending[ui->npending].x = x;
    ui->pending[ui->npending].y = y;
    ui->pending[ui->npending].w = w;
    ui->pending[ui->npending].h = h;
    ui->npending++;
    ui->atlas_off += bytes;
    *ax = x;
    *ay = y;
    return 1;
}

static void atlas_flush(sdl3_ui *ui, SDL_GPUCopyPass *copy)
{
    int i;
    if (!ui->atlas_map)
        return;
    SDL_UnmapGPUTransferBuffer(ui->dev, ui->atlas_xfer);
    for (i = 0; i < ui->npending; i++) {
        const struct atlas_upload *u = &ui->pending[i];
        SDL_GPUTextureTransferInfo src;
        SDL_GPUTextureRegion dst;
        memset(&src, 0, sizeof(src));
        src.transfer_buffer = ui->atlas_xfer;
        src.offset = u->off;
        src.pixels_per_row = (Uint32)u->w;
        src.rows_per_layer = (Uint32)u->h;
        memset(&dst, 0, sizeof(dst));
        dst.texture = ui->atlas;
        dst.x = (Uint32)u->x;
        dst.y = (Uint32)u->y;
        dst.w = (Uint32)u->w;
        dst.h = (Uint32)u->h;
        dst.d = 1;
        SDL_UploadToGPUTexture(copy, &src, &dst, false);
    }
    ui->npending = 0;
    ui->atlas_map = NULL;
}

static int text_alloc(sdl3_ui *ui, int w, int h, int *x, int *y)
{
    if (w <= 0 || h <= 0 || w > UI_ATLAS_W || h > UI_ATLAS_H)
        return 0;
    if (ui->text_shelf_x + w > UI_ATLAS_W) {
        ui->text_shelf_y += ui->text_shelf_h + 1;
        ui->text_shelf_x = 0;
        ui->text_shelf_h = 0;
    }
    if (ui->text_shelf_y + h > UI_ATLAS_H)
        return 0;
    *x = ui->text_shelf_x;
    *y = ui->text_shelf_y;
    ui->text_shelf_x += w + 1;
    if (h > ui->text_shelf_h)
        ui->text_shelf_h = h;
    return 1;
}

static int text_begin(sdl3_ui *ui)
{
    if (ui->text_map)
        return 1;
    ui->text_map = SDL_MapGPUTransferBuffer(ui->dev, ui->text_xfer, true);
    ui->text_off = 0;
    if (!ui->text_map) {
        if (!ui->text_warned)
            fprintf(stderr, "sdl3: text atlas upload map: %s\n",
                    SDL_GetError());
        ui->text_warned = 1;
        return 0;
    }
    return 1;
}

static int text_add(sdl3_ui *ui, const uint8_t *px, int w, int h, int *ax,
                    int *ay)
{
    size_t bytes = (size_t)w * (size_t)h;
    int x, y;
    if (!px || !text_alloc(ui, w, h, &x, &y)) {
        if (!ui->text_warned)
            fprintf(stderr, "sdl3: text atlas full\n");
        ui->text_warned = 1;
        return 0;
    }
    if (ui->text_npending >= UI_PENDING_MAX ||
        ui->text_off + bytes > (size_t)UI_ATLAS_W * UI_ATLAS_H)
        return 0;
    if (!text_begin(ui))
        return 0;
    memcpy((uint8_t *)ui->text_map + ui->text_off, px, bytes);
    ui->text_pending[ui->text_npending].off = (uint32_t)ui->text_off;
    ui->text_pending[ui->text_npending].x = x;
    ui->text_pending[ui->text_npending].y = y;
    ui->text_pending[ui->text_npending].w = w;
    ui->text_pending[ui->text_npending].h = h;
    ui->text_npending++;
    ui->text_off += bytes;
    *ax = x;
    *ay = y;
    return 1;
}

static void text_flush(sdl3_ui *ui, SDL_GPUCopyPass *copy)
{
    int i;
    if (!ui->text_map)
        return;
    SDL_UnmapGPUTransferBuffer(ui->dev, ui->text_xfer);
    for (i = 0; i < ui->text_npending; i++) {
        const struct atlas_upload *u = &ui->text_pending[i];
        SDL_GPUTextureTransferInfo src;
        SDL_GPUTextureRegion dst;
        memset(&src, 0, sizeof(src));
        src.transfer_buffer = ui->text_xfer;
        src.offset = u->off;
        src.pixels_per_row = (Uint32)u->w;
        src.rows_per_layer = (Uint32)u->h;
        memset(&dst, 0, sizeof(dst));
        dst.texture = ui->text_atlas;
        dst.x = (Uint32)u->x;
        dst.y = (Uint32)u->y;
        dst.w = (Uint32)u->w;
        dst.h = (Uint32)u->h;
        dst.d = 1;
        SDL_UploadToGPUTexture(copy, &src, &dst, false);
    }
    ui->text_npending = 0;
    ui->text_map = NULL;
}

/* Grow the glyph scratch cell to hold at least the given bytes. */
static uint8_t *vec_cell_reserve(sdl3_ui *ui, size_t need)
{
    uint8_t *p;
    if (need <= ui->vec_cell_cap)
        return ui->vec_cell;
    p = (uint8_t *)realloc(ui->vec_cell, need);
    if (!p)
        return NULL;
    ui->vec_cell = p;
    ui->vec_cell_cap = need;
    return p;
}

/* Rasterize one glyph at the current scale into the text atlas. The cell
 * holds the alpha coverage; alpha is what the shader composites. The cell is
 * padded by two outline radii on every side and the quad starts one radius
 * inside that padding, so the shader's ring samples never leave the cell.
 *
 * TTF_RenderGlyph_Blended returns a line-box sized surface, not a tight ink
 * box: the ink sits at a different offset inside it per glyph (and the
 * surface height itself varies with the ascent). Placing surfaces by the
 * glyph's maxy therefore makes characters drift vertically. Measure the
 * ink origin while copying and store the surface origin relative to the
 * pen/baseline, so every glyph's ink lands at (minx, -maxy) exactly. */
static struct vec_glyph *glyph_vec(sdl3_ui *ui, int title, unsigned char ch)
{
    TTF_Font *tf = title ? ui->ttf_title : ui->ttf_body;
    struct vec_glyph *g = &ui->vec[title ? 1 : 0][ch];
    SDL_Surface *surf;
    SDL_Color white = {255, 255, 255, 255};
    uint8_t *cell;
    int minx = 0, maxx = 0, miny = 0, maxy = 0, adv = 0;
    int pad = 2 * ui->text_pad, cw, chh, x, y;
    int ink_x = -1, ink_y = -1;

    if (!tf || g->ok)
        return g;
    if (ch < 32) {
        g->adv = 0;
        g->ok = 1;
        return g;
    }
    if (!TTF_GetGlyphMetrics(tf, ch, &minx, &maxx, &miny, &maxy, &adv)) {
        g->ok = 1;
        return g;
    }
    g->adv = adv;
    surf = TTF_RenderGlyph_Blended(tf, ch, white);
    if (!surf) {
        g->ok = 1;
        return g;
    }
    cw = surf->w + 2 * pad;
    chh = surf->h + 2 * pad;
    if (surf->w <= 0 || surf->h <= 0 || cw > UI_ATLAS_W || chh > UI_ATLAS_H) {
        SDL_DestroySurface(surf);
        g->ok = 1;
        return g;
    }
    cell = vec_cell_reserve(ui, (size_t)cw * (size_t)chh);
    if (!cell) {
        SDL_DestroySurface(surf);
        g->ok = 1;
        return g;
    }
    memset(cell, 0, (size_t)cw * (size_t)chh);
    for (y = 0; y < surf->h; y++)
        for (x = 0; x < surf->w; x++) {
            Uint8 r, gg, b, a = 0;
            if (!SDL_ReadSurfacePixel(surf, x, y, &r, &gg, &b, &a))
                a = 0;
            cell[(y + pad) * cw + x + pad] = a;
            if (a) {
                if (ink_x < 0 || x < ink_x)
                    ink_x = x;
                if (ink_y < 0 || y < ink_y)
                    ink_y = y;
            }
        }
    if (ink_x < 0 || ink_y < 0) {
        /* blank glyph (space): advance only, nothing to draw */
        SDL_DestroySurface(surf);
        g->ok = 1;
        return g;
    }
    if (text_add(ui, cell, cw, chh, &g->ax, &g->ay)) {
        g->ax += ui->text_pad;
        g->ay += ui->text_pad;
        g->w = surf->w;
        g->h = surf->h;
        g->pw = surf->w + 2 * ui->text_pad;
        g->ph = surf->h + 2 * ui->text_pad;
        g->qx = minx - ink_x;
        g->qy = -maxy - ink_y;
    }
    SDL_DestroySurface(surf);
    g->ok = 1;
    return g;
}

/* Bake one glyph cell: the glyph at (1,1) and a 1 px ring (0xFD) around
 * every non-transparent pixel. */
static int bake_glyph(sdl3_ui *ui, const gpl_font *f, unsigned char ch,
                      struct glyph_entry *g)
{
    static const int dx[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    static const int dy[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    uint8_t cell[UI_GLYPH_MAX * UI_GLYPH_MAX];
    const uint8_t *px = NULL;
    int w = 0, h = f->height;
    int cw, chh, sx, sy, k;

    if (gpl_font_glyph(f, ch, &w, &px) != 0)
        return 0;
    if (w <= 0 || h <= 0 || w > UI_GLYPH_MAX - 2 || h > UI_GLYPH_MAX - 2 || !px)
        return 0;
    cw = w + 2;
    chh = h + 2;
    memset(cell, 0, sizeof(cell));
    for (sy = 0; sy < h; sy++)
        for (sx = 0; sx < w; sx++) {
            uint8_t v = px[sy * w + sx];
            if (v)
                cell[(sy + 1) * cw + (sx + 1)] = v;
        }
    for (sy = 0; sy < h; sy++)
        for (sx = 0; sx < w; sx++) {
            if (!px[sy * w + sx])
                continue;
            for (k = 0; k < 8; k++) {
                int nx = sx + 1 + dx[k];
                int ny = sy + 1 + dy[k];
                if (cell[ny * cw + nx] == 0)
                    cell[ny * cw + nx] = 0xFD;
            }
        }
    if (!atlas_add(ui, cell, cw, chh, &g->ax, &g->ay))
        return 0;
    g->cw = cw;
    g->chh = chh;
    g->ok = 1;
    return 1;
}

static int glyph_ensure(sdl3_ui *ui, const gpl_font *f, int is_title,
                        struct font_cache *fc)
{
    int ch;
    if (!f)
        return 0;
    if (fc->ready && fc->font == f && fc->is_title == is_title)
        return 1;
    memset(fc, 0, sizeof(*fc));
    fc->font = f;
    fc->is_title = is_title;
    fc->ready = 1;
    for (ch = 0; ch < 256; ch++) {
        struct glyph_entry *g = &fc->g[ch];
        const uint8_t *px = NULL;
        int w = 0;
        if (gpl_font_glyph(f, (unsigned char)ch, &w, &px) != 0) {
            g->adv = is_title ? 4 : gpl_font_advance(f, (unsigned char)ch);
            continue;
        }
        g->adv = is_title ? w + 1 : gpl_font_advance(f, (unsigned char)ch);
        bake_glyph(ui, f, (unsigned char)ch, g);
    }
    return 1;
}

static int image_ensure(sdl3_ui *ui, const res_bitmap *bm, int *ax, int *ay)
{
    int i;
    if (!bm || !bm->px || bm->w == 0 || bm->h == 0)
        return 0;
    for (i = 0; i < ui->nimages; i++) {
        if (ui->images[i].bm == bm) {
            *ax = ui->images[i].ax;
            *ay = ui->images[i].ay;
            return 1;
        }
    }
    if (ui->nimages >= UI_IMAGE_MAX)
        return 0;
    if (!atlas_add(ui, bm->px, bm->w, bm->h, ax, ay))
        return 0;
    ui->images[ui->nimages].bm = bm;
    ui->images[ui->nimages].ax = *ax;
    ui->images[ui->nimages].ay = *ay;
    ui->nimages++;
    return 1;
}

static void batch_sync(sdl3_ui *ui, const SDL_Rect *clip)
{
    if (ui->have_batch && ui->cur_clip.x == clip->x &&
        ui->cur_clip.y == clip->y && ui->cur_clip.w == clip->w &&
        ui->cur_clip.h == clip->h)
        return;
    if (ui->have_batch) {
        ui->batches[ui->nbatches - 1].count =
            ui->nverts - ui->batches[ui->nbatches - 1].first;
    }
    if (ui->nbatches >= UI_BATCH_MAX) {
        if (!ui->vert_error)
            fprintf(stderr, "sdl3: ui batch overflow\n");
        ui->vert_error = 1;
        return;
    }
    ui->batches[ui->nbatches].first = ui->nverts;
    ui->batches[ui->nbatches].count = 0;
    ui->batches[ui->nbatches].clip = *clip;
    ui->nbatches++;
    ui->cur_clip = *clip;
    ui->have_batch = 1;
}

static void push_quad_at(sdl3_ui *ui, int x, int y, int w, int h, int ax,
                         int ay, int aw, int ah, uint8_t idx, uint8_t shade,
                         uint8_t outline, uint8_t mode)
{
    struct ui_vertex *v;
    float x0, y0, x1, y1;
    int i;

    if (ui->vert_error || w <= 0 || h <= 0)
        return;
    if (ui->nverts + 6 > UI_VERTEX_MAX) {
        fprintf(stderr, "sdl3: ui vertex overflow\n");
        ui->vert_error = 1;
        return;
    }
    x0 = 2.0f * (float)x / (float)ui->target_w - 1.0f;
    x1 = 2.0f * (float)(x + w) / (float)ui->target_w - 1.0f;
    y0 = 1.0f - 2.0f * (float)y / (float)ui->target_h;
    y1 = 1.0f - 2.0f * (float)(y + h) / (float)ui->target_h;
    v = &ui->verts[ui->nverts];
    for (i = 0; i < 6; i++) {
        struct ui_vertex *d = &v[i];
        d->src_x = ax;
        d->src_y = ay;
        d->src_w = aw;
        d->src_h = ah;
        d->dst_x = x;
        d->dst_y = y;
        d->dst_w = w;
        d->dst_h = h;
        d->idx = idx;
        d->shade = shade;
        d->outline = outline;
        d->mode = mode;
        d->scale = 1; /* device-space quad (vector text is 1:1) */
    }
    v[0].x = x0;
    v[0].y = y0;
    v[1].x = x1;
    v[1].y = y0;
    v[2].x = x1;
    v[2].y = y1;
    v[3] = v[0];
    v[4] = v[2];
    v[5].x = x0;
    v[5].y = y1;
    ui->nverts += 6;
}

static void push_quad(sdl3_ui *ui, int ux, int uy, int uw, int uh, int ax,
                      int ay, int aw, int ah, uint8_t idx, uint8_t shade,
                      uint8_t outline, uint8_t mode)
{
    int x, y, w, h;
    if (ui->vert_error || uw <= 0 || uh <= 0)
        return;
    x = ui->gx + ux * ui->scale;
    y = ui->gy + uy * ui->scale;
    w = uw * ui->scale;
    h = uh * ui->scale;
    {
        int first = ui->nverts;
        push_quad_at(ui, x, y, w, h, ax, ay, aw, ah, idx, shade, outline, mode);
        if (ui->nverts > first) {
            int i;
            uint32_t z = (uint32_t)(ui->scale > 0 ? ui->scale : 1);
            for (i = first; i < ui->nverts; i++)
                ui->verts[i].scale = z;
        }
    }
}

static void draw_rect(sdl3_ui *ui, int x, int y, int w, int h, uint8_t color)
{
    push_quad(ui, x, y, w, h, 0, 0, 0, 0, color, 0, 0, 0);
}

static void draw_border(sdl3_ui *ui, const ui_cmd *c)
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
        draw_rect(ui, c->x, c->y, l, c->h, c->color);
    if (r > 0)
        draw_rect(ui, c->x + c->w - r, c->y, r, c->h, c->color);
    if (t > 0)
        draw_rect(ui, c->x + l, c->y, c->w - l - r, t, c->color);
    if (b > 0)
        draw_rect(ui, c->x + l, c->y + c->h - b, c->w - l - r, b, c->color);
}

static void draw_text_vector(sdl3_ui *ui, const ui_cmd *c, const char *s,
                             const engine_ui_layer *layer, int is_title)
{
    TTF_Font *tf = is_title ? ui->ttf_title : ui->ttf_body;
    int tx, ty, lh, ascent, descent, baseline, pen, start, p = ui->text_pad;
    int outline = layer->text_outline;
    uint8_t meta_y, meta_z;
    int x0 = c->x;

    if (!tf)
        return;
    /* The game font has no ring outline (0xFF): its readability comes from
     * the baked 0x14 shade tone, which the bitmap path maps to text_shade.
     * The vector path has no second tone, so that colour rings the glyphs. */
    if (outline == 0xFF)
        outline = layer->text_shade;
    meta_y = (uint8_t)outline;
    meta_z = (uint8_t)p;
    tx = ui->gx + c->x * ui->scale;
    ty = ui->gy + c->y * ui->scale;
    lh = (layer->line_height > 0
              ? layer->line_height
              : (layer->body_font ? layer->body_font->height + 1 : 10)) *
         ui->game_scale;
    ascent = TTF_GetFontAscent(tf);
    descent = TTF_GetFontDescent(tf);
    if (lh < ascent + descent)
        lh = ascent + descent;
    baseline = ty + (lh - (ascent + descent)) / 2 + ascent;
    pen = tx;
    start = tx;
    for (; s && *s; s++) {
        unsigned char ch = (unsigned char)*s;
        struct vec_glyph *g;
        if (ch == '\n' && !is_title) {
            pen = start;
            baseline += lh;
            continue;
        }
        g = glyph_vec(ui, is_title, ch);
        if (!g)
            continue;
        if (g->ok && g->pw > 0 && g->ph > 0)
            push_quad_at(ui, pen + g->qx - p, baseline + g->qy - p, g->pw,
                         g->ph, g->ax, g->ay, g->pw, g->ph, c->color, meta_y,
                         meta_z, 3);
        pen += g->adv;
    }
    (void)x0;
}

static void draw_text(sdl3_ui *ui, const ui_cmd *c, const char *s,
                      const engine_ui_layer *layer, int is_title)
{
    if (ui->vec_active) {
        draw_text_vector(ui, c, s, layer, is_title);
        return;
    }
    const gpl_font *f =
        is_title ? (layer->title_font ? layer->title_font : layer->body_font)
                 : layer->body_font;
    struct font_cache *fc = is_title ? &ui->title : &ui->body;
    int x = c->x, y = c->y, x0 = c->x;
    int lh = layer->line_height > 0 ? layer->line_height
                                    : (f && f->height > 0 ? f->height + 1 : 1);

    if (!f || !glyph_ensure(ui, f, is_title, fc))
        return;
    for (; s && *s; s++) {
        unsigned char ch = (unsigned char)*s;
        const struct glyph_entry *g;
        int z = ui->zoom;
        if (ch == '\n' && !is_title) {
            x = x0;
            y += lh * z;
            continue;
        }
        g = &fc->g[ch];
        if (g->ok)
            push_quad(ui, x - z, y - z, g->cw * z, g->chh * z, g->ax, g->ay,
                      g->cw, g->chh, c->color, layer->text_shade,
                      layer->text_outline, 2);
        x += g->adv * z;
    }
}

static void draw_image(sdl3_ui *ui, const ui_cmd *c)
{
    int ax, ay;
    if (!image_ensure(ui, c->image, &ax, &ay))
        return;
    push_quad(ui, c->x, c->y, c->image->w * ui->zoom, c->image->h * ui->zoom,
              ax, ay, c->image->w, c->image->h, (uint8_t)(c->opaque ? 1 : 0), 0,
              0, 1);
}

static void draw_tiled_region(sdl3_ui *ui, const ui_slice_region *r, int ax,
                              int ay, int tile_x, int tile_y, int opaque)
{
    int step_x, step_y, x, y, z = ui->zoom;
    if (!tile_x && !tile_y) {
        push_quad(ui, r->dx, r->dy, r->dw, r->dh, ax + r->sx, ay + r->sy, r->sw,
                  r->sh, (uint8_t)opaque, 0, 0, 1);
        return;
    }
    step_x = tile_x ? r->sw * z : r->dw;
    step_y = tile_y ? r->sh * z : r->dh;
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
            sw = tile_x && dw < r->sw * z ? dw / z : r->sw;
            sh = tile_y && dh < r->sh * z ? dh / z : r->sh;
            if (sw <= 0)
                sw = 1;
            if (sh <= 0)
                sh = 1;
            push_quad(ui, r->dx + x, r->dy + y, dw, dh, ax + r->sx, ay + r->sy,
                      sw, sh, (uint8_t)opaque, 0, 0, 1);
        }
    }
}

static void draw_image9(sdl3_ui *ui, const ui_cmd *c)
{
    ui_slice_region r[9];
    int i, ax, ay;
    if (!image_ensure(ui, c->image, &ax, &ay))
        return;
    ui_nine_slice_regions(c, r, ui->zoom);
    for (i = 0; i < 9; i++) {
        int col = i % 3, row = i / 3;
        int tile_x = c->tile && col == 1;
        int tile_y = c->tile && row == 1;
        if (r[i].sw <= 0 || r[i].sh <= 0 || r[i].dw <= 0 || r[i].dh <= 0)
            continue;
        if (c->tile)
            draw_tiled_region(ui, &r[i], ax, ay, tile_x, tile_y, c->opaque);
        else
            push_quad(ui, r[i].dx, r[i].dy, r[i].dw, r[i].dh, ax + r[i].sx,
                      ay + r[i].sy, r[i].sw, r[i].sh,
                      (uint8_t)(c->opaque ? 1 : 0), 0, 0, 1);
    }
}

static void draw_command(sdl3_ui *ui, const ui_cmd_list *l, const ui_cmd *c,
                         const engine_ui_layer *layer)
{
    SDL_Rect clip;
    if (c->w <= 0 || c->h <= 0 || c->clip_w <= 0 || c->clip_h <= 0)
        return;
    clip.x = ui->gx + c->clip_x * ui->scale;
    clip.y = ui->gy + c->clip_y * ui->scale;
    clip.w = c->clip_w * ui->scale;
    clip.h = c->clip_h * ui->scale;
    if (clip.w <= 0 || clip.h <= 0)
        return;
    batch_sync(ui, &clip);
    if (ui->vert_error)
        return;
    switch (c->kind) {
    case UI_CMD_RECT:
        draw_rect(ui, c->x, c->y, c->w, c->h, c->color);
        break;
    case UI_CMD_BORDER:
        draw_border(ui, c);
        break;
    case UI_CMD_TEXT:
        draw_text(ui, c, ui_cmd_text_of(l, c), layer,
                  c->font == UI_CMD_FONT_TITLE);
        break;
    case UI_CMD_IMAGE:
        draw_image(ui, c);
        break;
    case UI_CMD_IMAGE9:
        draw_image9(ui, c);
        break;
    default:
        break;
    }
}

sdl3_ui *sdl3_ui_create(SDL_GPUDevice *dev, SDL_GPUShaderFormat shader_format,
                        sdl3_shader_format blob_format,
                        SDL_GPUTextureFormat target_format)
{
    sdl3_ui *ui;
    const sdl3_shader_blob *vb, *fb;
    SDL_GPUGraphicsPipelineCreateInfo pi;
    SDL_GPUVertexBufferDescription vbd;
    SDL_GPUVertexAttribute attrs[5];
    SDL_GPUColorTargetDescription tdesc;
    SDL_GPUSamplerCreateInfo smpi;
    SDL_GPUBufferCreateInfo bci;
    SDL_GPUTransferBufferCreateInfo tbi;
    SDL_GPUTextureCreateInfo tci;

    if (!dev)
        return NULL;
    ui = (sdl3_ui *)calloc(1, sizeof(*ui));
    if (!ui)
        return NULL;
    ui->dev = dev;
    ui->verts = (struct ui_vertex *)calloc(UI_VERTEX_MAX, sizeof(*ui->verts));
    if (!ui->verts) {
        free(ui);
        return NULL;
    }

    vb = find_blob("ui.vert", SDL3_SHADER_STAGE_VERTEX, blob_format);
    fb = find_blob("ui.frag", SDL3_SHADER_STAGE_FRAGMENT, blob_format);
    if (!vb || !fb) {
        SDL_SetError("ui shader blobs missing");
        goto fail;
    }
    ui->vs = make_shader(dev, vb, SDL_GPU_SHADERSTAGE_VERTEX, 0, shader_format);
    if (!ui->vs) {
        SDL_SetError("ui vertex shader: %s", SDL_GetError());
        goto fail;
    }
    ui->fs =
        make_shader(dev, fb, SDL_GPU_SHADERSTAGE_FRAGMENT, 3, shader_format);
    if (!ui->fs) {
        SDL_SetError("ui fragment shader: %s", SDL_GetError());
        goto fail;
    }

    memset(&vbd, 0, sizeof(vbd));
    vbd.slot = 0;
    vbd.pitch = (Uint32)sizeof(struct ui_vertex);
    vbd.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    memset(attrs, 0, sizeof(attrs));
    attrs[0].location = 0;
    attrs[0].buffer_slot = 0;
    attrs[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    attrs[0].offset = 0;
    attrs[1].location = 1;
    attrs[1].buffer_slot = 0;
    attrs[1].format = SDL_GPU_VERTEXELEMENTFORMAT_INT4;
    attrs[1].offset = (Uint32)sizeof(float) * 2;
    attrs[2].location = 2;
    attrs[2].buffer_slot = 0;
    attrs[2].format = SDL_GPU_VERTEXELEMENTFORMAT_INT4;
    attrs[2].offset = (Uint32)sizeof(float) * 2 + 4 * sizeof(int32_t);
    attrs[3].location = 3;
    attrs[3].buffer_slot = 0;
    attrs[3].format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4;
    attrs[3].offset = (Uint32)sizeof(float) * 2 + 8 * sizeof(int32_t);
    attrs[4].location = 4;
    attrs[4].buffer_slot = 0;
    attrs[4].format = SDL_GPU_VERTEXELEMENTFORMAT_UINT;
    attrs[4].offset =
        (Uint32)sizeof(float) * 2 + 8 * sizeof(int32_t) + 4 * sizeof(uint8_t);

    memset(&pi, 0, sizeof(pi));
    pi.vertex_shader = ui->vs;
    pi.fragment_shader = ui->fs;
    pi.vertex_input_state.vertex_buffer_descriptions = &vbd;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = attrs;
    pi.vertex_input_state.num_vertex_attributes = 5;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
    memset(&tdesc, 0, sizeof(tdesc));
    tdesc.format = target_format;
    tdesc.blend_state.enable_blend = true;
    tdesc.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    tdesc.blend_state.dst_color_blendfactor =
        SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    tdesc.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    tdesc.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    tdesc.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    tdesc.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    pi.target_info.color_target_descriptions = &tdesc;
    pi.target_info.num_color_targets = 1;
    ui->pipe = SDL_CreateGPUGraphicsPipeline(dev, &pi);
    if (!ui->pipe) {
        SDL_SetError("ui pipeline: %s", SDL_GetError());
        goto fail;
    }

    memset(&smpi, 0, sizeof(smpi));
    smpi.min_filter = SDL_GPU_FILTER_NEAREST;
    smpi.mag_filter = SDL_GPU_FILTER_NEAREST;
    smpi.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    smpi.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    smpi.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    smpi.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    smpi.max_anisotropy = 1.0f;
    smpi.max_lod = 0.0f;
    ui->sampler = SDL_CreateGPUSampler(dev, &smpi);
    if (!ui->sampler) {
        SDL_SetError("ui sampler: %s", SDL_GetError());
        goto fail;
    }

    memset(&tci, 0, sizeof(tci));
    tci.type = SDL_GPU_TEXTURETYPE_2D;
    tci.format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    tci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tci.width = UI_ATLAS_W;
    tci.height = UI_ATLAS_H;
    tci.layer_count_or_depth = 1;
    tci.num_levels = 1;
    tci.sample_count = SDL_GPU_SAMPLECOUNT_1;
    ui->atlas = SDL_CreateGPUTexture(dev, &tci);
    if (!ui->atlas) {
        SDL_SetError("ui atlas: %s", SDL_GetError());
        goto fail;
    }
    ui->text_atlas = SDL_CreateGPUTexture(dev, &tci);
    if (!ui->text_atlas) {
        SDL_SetError("ui text atlas: %s", SDL_GetError());
        goto fail;
    }

    memset(&bci, 0, sizeof(bci));
    bci.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    bci.size = (Uint32)(UI_VERTEX_MAX * sizeof(struct ui_vertex));
    ui->vbo = SDL_CreateGPUBuffer(dev, &bci);
    if (!ui->vbo) {
        SDL_SetError("ui vertex buffer: %s", SDL_GetError());
        goto fail;
    }

    memset(&tbi, 0, sizeof(tbi));
    tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbi.size = bci.size;
    ui->vxfer = SDL_CreateGPUTransferBuffer(dev, &tbi);
    tbi.size = UI_ATLAS_W * UI_ATLAS_H;
    ui->atlas_xfer = SDL_CreateGPUTransferBuffer(dev, &tbi);
    ui->text_xfer = SDL_CreateGPUTransferBuffer(dev, &tbi);
    if (!ui->vxfer || !ui->atlas_xfer || !ui->text_xfer) {
        SDL_SetError("ui transfer buffer: %s", SDL_GetError());
        goto fail;
    }

    /* Hybrid text: load the embedded pixel faces when available. Sekaiju
     * Beta (8 px design) is the body face, Sekaiju Alpha (12 px) the
     * heading face; both are meant to be used at integer multiples of their
     * design size. DSUN_UI_FONT_BODY/TITLE override the files, the _PX
     * variables override the design sizes (0 = free scaling), and the
     * shared DSUN_UI_FONT still sets both. DSUN_GPU_BITMAP_TEXT forces the
     * bitmap glyph path (parity tests). */
    if (getenv("DSUN_GPU_BITMAP_TEXT")) {
        fprintf(stderr, "sdl3: bitmap text (forced)\n");
    } else {
        const char *bpath = font_path("DSUN_UI_FONT_BODY", "DSUN_UI_FONT",
                                      DSUN_UI_FONT_BODY_PATH);
        const char *tpath = font_path("DSUN_UI_FONT_TITLE", "DSUN_UI_FONT",
                                      DSUN_UI_FONT_TITLE_PATH);
        ui->ttf_body_design =
            env_int("DSUN_UI_FONT_BODY_PX", DSUN_UI_FONT_BODY_PX);
        ui->ttf_title_design =
            env_int("DSUN_UI_FONT_TITLE_PX", DSUN_UI_FONT_TITLE_PX);
        if (!TTF_Init()) {
            fprintf(stderr, "sdl3: TTF_Init failed (%s); bitmap text\n",
                    SDL_GetError());
        } else {
            ui->ttf_inited = 1;
            ui->ttf_body = TTF_OpenFont(bpath, 16);
            ui->ttf_title = TTF_OpenFont(tpath, 16);
            if (ui->ttf_body && ui->ttf_title) {
                TTF_SetFontHinting(ui->ttf_body, TTF_HINTING_LIGHT);
                TTF_SetFontHinting(ui->ttf_title, TTF_HINTING_LIGHT);
                ui->vector_text = 1;
                fprintf(stderr,
                        "sdl3: hybrid text: body %s (%dpx), title %s "
                        "(%dpx)\n",
                        bpath, ui->ttf_body_design, tpath,
                        ui->ttf_title_design);
            } else {
                fprintf(stderr,
                        "sdl3: cannot open UI fonts %s / %s (%s); "
                        "bitmap text\n",
                        bpath, tpath, SDL_GetError());
            }
        }
    }
    return ui;

fail:
    sdl3_ui_destroy(dev, ui);
    return NULL;
}

void sdl3_ui_destroy(SDL_GPUDevice *dev, sdl3_ui *ui)
{
    if (!ui)
        return;
    if (dev) {
        if (ui->text_xfer)
            SDL_ReleaseGPUTransferBuffer(dev, ui->text_xfer);
        if (ui->atlas_xfer)
            SDL_ReleaseGPUTransferBuffer(dev, ui->atlas_xfer);
        if (ui->vxfer)
            SDL_ReleaseGPUTransferBuffer(dev, ui->vxfer);
        if (ui->vbo)
            SDL_ReleaseGPUBuffer(dev, ui->vbo);
        if (ui->text_atlas)
            SDL_ReleaseGPUTexture(dev, ui->text_atlas);
        if (ui->atlas)
            SDL_ReleaseGPUTexture(dev, ui->atlas);
        if (ui->sampler)
            SDL_ReleaseGPUSampler(dev, ui->sampler);
        if (ui->pipe)
            SDL_ReleaseGPUGraphicsPipeline(dev, ui->pipe);
        if (ui->fs)
            SDL_ReleaseGPUShader(dev, ui->fs);
        if (ui->vs)
            SDL_ReleaseGPUShader(dev, ui->vs);
    }
    if (ui->ttf_body)
        TTF_CloseFont(ui->ttf_body);
    if (ui->ttf_title)
        TTF_CloseFont(ui->ttf_title);
    if (ui->ttf_inited)
        TTF_Quit();
    free(ui->vec_cell);
    free(ui->verts);
    free(ui);
}

int sdl3_ui_prepare(sdl3_ui *ui, SDL_GPUDevice *dev, SDL_GPUCopyPass *copy,
                    const engine_ui_layer *layer, int gx, int gy, int gw,
                    int gh, int target_w, int target_h)
{
    const ui_cmd_list *l;
    int i, scale, zoom, canvas_w, canvas_h, game_scale;

    if (!ui || !dev || !copy || !layer || !layer->cmds)
        return -1;
    if (!layer->body_font || layer->text_scale_n != layer->text_scale_d)
        return -1;
    zoom = layer->zoom > 0 ? layer->zoom : 1;
    canvas_w = layer->canvas_w > 0 ? layer->canvas_w : UI_CANVAS_W;
    canvas_h = layer->canvas_h > 0 ? layer->canvas_h : UI_CANVAS_H;
    scale = gw / canvas_w;
    if (scale < 1 || gw % canvas_w != 0 || target_w <= 0 || target_h <= 0)
        return -1;
    if (gh != canvas_h * scale)
        return -1;
    game_scale = scale * zoom;

    ui->dev = dev;
    ui->gx = gx;
    ui->gy = gy;
    ui->scale = scale;
    ui->zoom = zoom;
    ui->game_scale = game_scale;
    ui->target_w = target_w;
    ui->target_h = target_h;
    ui->nverts = 0;
    ui->nbatches = 0;
    ui->have_batch = 0;
    ui->vert_error = 0;
    ui->atlas_error = 0;
    ui->npending = 0;
    ui->text_npending = 0;
    ui->vec_active = 0;
    ui->text_pad = ui->game_scale / 2;
    if (ui->text_pad < 1)
        ui->text_pad = 1;
    if (ui->text_pad > 6)
        ui->text_pad = 6;
    if (ui->vector_text && game_scale >= 2) {
        int th = layer->title_font ? layer->title_font->height
                                   : layer->body_font->height;
        int lh_canvas = layer->line_height > 0 ? layer->line_height
                                               : layer->body_font->height + 1;
        int max_h = lh_canvas * game_scale;
        /* The shell body copy is deliberately smaller than the game cell
         * (0.75) so it fits inside the panels; headings keep the 0.9 step. */
        int bp =
            (int)((float)layer->body_font->height * (float)game_scale * 0.75f +
                  0.5f);
        int tp = (int)((float)th * (float)game_scale * 0.9f + 0.5f);
        if (bp < 8)
            bp = 8;
        if (tp < 8)
            tp = 8;
        bp = snap_px_size(bp, ui->ttf_body_design, max_h, 0);
        tp = snap_px_size(tp, ui->ttf_title_design, max_h, 1);
        if (bp != ui->ttf_body_px || tp != ui->ttf_title_px ||
            ui->text_pad != ui->vec_pad) {
            if (!TTF_SetFontSize(ui->ttf_body, (float)bp) ||
                !TTF_SetFontSize(ui->ttf_title, (float)tp)) {
                fprintf(stderr, "sdl3: TTF size: %s; bitmap text\n",
                        SDL_GetError());
                ui->vector_text = 0;
            } else {
                ui->ttf_body_px = bp;
                ui->ttf_title_px = tp;
                ui->vec_pad = ui->text_pad;
                memset(ui->vec, 0, sizeof(ui->vec));
                ui->text_shelf_x = ui->text_shelf_y = ui->text_shelf_h = 0;
                ui->vec_active = 1;
            }
        } else {
            ui->vec_active = 1;
        }
    }

    l = layer->cmds;
    for (i = 0; i < l->n && !ui->vert_error; i++)
        draw_command(ui, l, &l->cmd[i], layer);
    if (ui->have_batch && ui->nbatches > 0)
        ui->batches[ui->nbatches - 1].count =
            ui->nverts - ui->batches[ui->nbatches - 1].first;

    text_flush(ui, copy);
    atlas_flush(ui, copy);
    if (ui->atlas_error)
        return -1;

    if (ui->nverts > 0) {
        void *map = SDL_MapGPUTransferBuffer(dev, ui->vxfer, true);
        if (!map) {
            fprintf(stderr, "sdl3: ui vertex upload map: %s\n", SDL_GetError());
            ui->nverts = 0;
            ui->nbatches = 0;
            return -1;
        }
        memcpy(map, ui->verts, (size_t)ui->nverts * sizeof(struct ui_vertex));
        SDL_UnmapGPUTransferBuffer(dev, ui->vxfer);
        {
            SDL_GPUTransferBufferLocation src;
            SDL_GPUBufferRegion dst;
            memset(&src, 0, sizeof(src));
            src.transfer_buffer = ui->vxfer;
            memset(&dst, 0, sizeof(dst));
            dst.buffer = ui->vbo;
            dst.size = (Uint32)(ui->nverts * sizeof(struct ui_vertex));
            SDL_UploadToGPUBuffer(copy, &src, &dst, true);
        }
    }
    return 0;
}

void sdl3_ui_render(sdl3_ui *ui, SDL_GPURenderPass *pass,
                    SDL_GPUTexture *pal_tex, SDL_GPUSampler *pal_smp)
{
    SDL_GPUViewport vp;
    SDL_GPUBufferBinding vb;
    SDL_GPUTextureSamplerBinding ts[3];
    int i;

    if (!ui || !pass || !pal_tex || !pal_smp || ui->nverts == 0 ||
        ui->nbatches == 0)
        return;
    vp.x = 0.0f;
    vp.y = 0.0f;
    vp.w = (float)ui->target_w;
    vp.h = (float)ui->target_h;
    vp.min_depth = 0.0f;
    vp.max_depth = 1.0f;
    vb.buffer = ui->vbo;
    vb.offset = 0;
    ts[0].texture = ui->atlas;
    ts[0].sampler = ui->sampler;
    ts[1].texture = pal_tex;
    ts[1].sampler = pal_smp;
    ts[2].texture = ui->text_atlas;
    ts[2].sampler = ui->sampler;

    SDL_BindGPUGraphicsPipeline(pass, ui->pipe);
    SDL_SetGPUViewport(pass, &vp);
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    SDL_BindGPUFragmentSamplers(pass, 0, ts, 3);
    for (i = 0; i < ui->nbatches; i++) {
        if (ui->batches[i].count <= 0)
            continue;
        SDL_SetGPUScissor(pass, &ui->batches[i].clip);
        SDL_DrawGPUPrimitives(pass, (Uint32)ui->batches[i].count, 1,
                              (Uint32)ui->batches[i].first, 0);
    }
}
