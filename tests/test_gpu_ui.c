/* test_gpu_ui.c — display-list renderer: GPU vs software replay at 1:1.
 *
 * Builds a list with a full background rect, an asymmetric border, body and
 * title text, a synthetic image and clipped commands, then draws it through
 * ui_cmd_render into a 320x200 indexed frame and through sdl3_ui into an
 * offscreen RGBA8 target. Every RGB pixel must match.
 *
 * Returns 77 (skipped) when no SDL_GPU device/shader format is available.
 */
#include <SDL3/SDL.h>

#include "engine/arena.h"
#include "engine/font.h"
#include "engine/fonts.h"
#include "engine/gff.h"
#include "engine/ui.h"
#include "engine/uiart.h"
#include "engine/uicmd.h"
#include "sdl3_ui.h"
#include "shader_blobs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 320
#define H 200
#define SKIP 77

#define C_BG 20
#define C_BORDER 40
#define C_TEXT 90
#define C_TITLE 120
#define C_SHADE 41
#define C_OUTLINE 42
#define C_CLIP 60
#define C_ART_A 70
#define C_ART_B 80

static uint8_t art_px[16 * 16];
static res_bitmap art;
static uint8_t frame9_px[16 * 16];
static res_bitmap frame9;
static engine_arena *recorded_arena;

static void make_palette(engine_palette *pal)
{
    int i;
    for (i = 0; i < 256; i++) {
        pal->r[i] = (uint8_t)i;
        pal->g[i] = (uint8_t)((i * 3 + 1) & 0xFF);
        pal->b[i] = (uint8_t)((i * 7 + 3) & 0xFF);
    }
}

static void make_art(void)
{
    int x, y;
    memset(&art, 0, sizeof(art));
    art.w = 16;
    art.h = 16;
    art.px = art_px;
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++) {
            uint8_t v;
            if ((x + y) % 5 == 0)
                v = 0; /* transparent */
            else if ((x / 4 + y / 4) & 1)
                v = C_ART_A;
            else
                v = C_ART_B;
            art_px[y * 16 + x] = v;
        }

    memset(&frame9, 0, sizeof(frame9));
    frame9.w = 16;
    frame9.h = 16;
    frame9.px = frame9_px;
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++) {
            int corner = (x < 4 || x >= 12) && (y < 4 || y >= 12);
            int top_bottom = (y < 4 || y >= 12);
            int left_right = (x < 4 || x >= 12);
            uint8_t v;
            if (corner)
                v = C_ART_A;
            else if (top_bottom)
                v = ((x / 2) & 1) ? C_ART_B : C_ART_A;
            else if (left_right)
                v = ((y / 2) & 1) ? C_ART_B : C_ART_A;
            else
                v = ((x + y) & 1) ? C_ART_A : C_ART_B;
            if (x == 7 && y == 8)
                v = 0; /* transparent centre pixel */
            frame9_px[y * 16 + x] = v;
        }
}

static void set_box(ui_cmd *c, int x, int y, int w, int h, int cx, int cy,
                    int cw, int ch, uint8_t color)
{
    c->x = x;
    c->y = y;
    c->w = w;
    c->h = h;
    c->clip_x = cx;
    c->clip_y = cy;
    c->clip_w = cw;
    c->clip_h = ch;
    c->color = color;
}

static void add_text(ui_cmd_list *l, const char *s, int x, int y, int w, int h,
                     int cx, int cy, int cw, int ch, uint8_t color, int title)
{
    ui_cmd *c = ui_cmd_push(l, UI_CMD_TEXT);
    if (!c)
        return;
    set_box(c, x, y, w, h, cx, cy, cw, ch, color);
    c->text = ui_cmd_set_text(l, s, (int)strlen(s));
    c->font = title ? UI_CMD_FONT_TITLE : UI_CMD_FONT_BODY;
}

static void add_image9_src(ui_cmd_list *l, const res_bitmap *bm, int x, int y,
                           int w, int h, int cx, int cy, int cw, int ch, int l_,
                           int t_, int r_, int b_, int tile, int sx, int sy,
                           int sw, int sh)
{
    ui_cmd *c = ui_cmd_push(l, UI_CMD_IMAGE9);
    if (!c)
        return;
    set_box(c, x, y, w, h, cx, cy, cw, ch, 0);
    c->image = bm;
    c->edge_l = (uint8_t)l_;
    c->edge_t = (uint8_t)t_;
    c->edge_r = (uint8_t)r_;
    c->edge_b = (uint8_t)b_;
    c->tile = (uint8_t)tile;
    c->src_x = sx;
    c->src_y = sy;
    c->src_w = sw;
    c->src_h = sh;
}

static void add_image9(ui_cmd_list *l, const res_bitmap *bm, int x, int y,
                       int w, int h, int cx, int cy, int cw, int ch, int l_,
                       int t_, int r_, int b_, int tile)
{
    add_image9_src(l, bm, x, y, w, h, cx, cy, cw, ch, l_, t_, r_, b_, tile, 0,
                   0, 0, 0);
}

/* When the SL data is installed, also slice the recorded dialogue window
 * (RESOURCE.GFF BMP 3007) and compare it through both renderers. The arena
 * owns the decoded art and is released after the comparison. */
static int add_recorded_art(ui_cmd_list *l)
{
    const char *dir = getenv("DARKSUN_SL");
    char path[512];
    gff_file *res;
    uiart art;
    const uiart_sprite *w;
    FILE *probe;

    if (!dir || !dir[0])
        dir = "$HOME/Games/DOS/DarkSun/SL/data";
    if (strncmp(dir, "$HOME/", 6) == 0) {
        const char *home = getenv("HOME");
        snprintf(path, sizeof(path), "%s/%s/RESOURCE.GFF", home ? home : "",
                 dir + 6);
    } else {
        snprintf(path, sizeof(path), "%s/RESOURCE.GFF", dir);
    }
    probe = fopen(path, "rb");
    if (!probe)
        return 0;
    fclose(probe);
    recorded_arena = engine_arena_create(64 * 1024 * 1024);
    if (!recorded_arena)
        return 0;
    res = gff_open(recorded_arena, path);
    if (!res || uiart_load(&art, recorded_arena, res) <= 0)
        return 0;
    w = uiart_get(&art, UIART_BMP, 3007);
    if (!w || !w->ok)
        return 0;
    /* the recorded band is only the top 58 rows of the 320x200 chunk */
    add_image9_src(l, &w->bm, 8, 8, 140, 60, 0, 0, W, H, 12, 8, 12, 8, 0, 0, 0,
                   320, 58);
    add_image9_src(l, &w->bm, 170, 8, 140, 70, 0, 0, W, H, 12, 8, 12, 8, 1, 0,
                   0, 320, 58);
    return 2;
}

static void build_list(ui_cmd_list *l)
{
    ui_cmd *c;
    ui_cmd_reset(l);

    c = ui_cmd_push(l, UI_CMD_RECT);
    if (c)
        set_box(c, 0, 0, W, H, 0, 0, W, H, C_BG);

    c = ui_cmd_push(l, UI_CMD_BORDER);
    if (c) {
        set_box(c, 10, 10, 140, 50, 0, 0, W, H, C_BORDER);
        c->edge_l = 3;
        c->edge_t = 4;
        c->edge_r = 5;
        c->edge_b = 6;
    }

    add_text(l, "Clay GPU 123", 14, 22, 120, 10, 0, 0, W, H, C_TEXT, 0);
    add_text(l, "TITLE", 14, 36, 120, 10, 0, 0, W, H, C_TITLE, 1);

    c = ui_cmd_push(l, UI_CMD_IMAGE);
    if (c) {
        set_box(c, 170, 14, 16, 16, 0, 0, W, H, 0);
        c->image = &art;
    }

    c = ui_cmd_push(l, UI_CMD_RECT);
    if (c)
        set_box(c, 20, 80, 120, 40, 30, 90, 50, 20, C_CLIP);

    add_text(l, "CLIPPED TEXT", 150, 80, 200, 10, 160, 85, 30, 10, C_TEXT, 0);

    c = ui_cmd_push(l, UI_CMD_IMAGE);
    if (c) {
        set_box(c, 240, 120, 16, 16, 245, 125, 8, 8, 0);
        c->image = &art;
    }

    c = ui_cmd_push(l, UI_CMD_BORDER);
    if (c) {
        set_box(c, 220, 40, 80, 40, 0, 0, W, H, C_BORDER);
        c->edge_l = 1;
        c->edge_t = 1;
        c->edge_r = 1;
        c->edge_b = 1;
    }

    /* 9-slice: stretch, tile (with partial last tiles), and clipped tile */
    add_image9(l, &frame9, 10, 150, 90, 40, 0, 0, W, H, 4, 4, 4, 4, 0);
    add_image9(l, &frame9, 110, 150, 115, 37, 0, 0, W, H, 4, 4, 4, 4, 1);
    add_image9(l, &frame9, 240, 150, 70, 40, 248, 157, 40, 25, 4, 4, 4, 4, 1);
    {
        int n = add_recorded_art(l);
        if (n)
            printf("gpu_ui: recorded art added (%d 9-slice panels)\n", n);
    }
}

static SDL_GPUTexture *make_texture(SDL_GPUDevice *dev,
                                    SDL_GPUTextureFormat format,
                                    SDL_GPUTextureUsageFlags usage, Uint32 w,
                                    Uint32 h)
{
    SDL_GPUTextureCreateInfo info;
    memset(&info, 0, sizeof(info));
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = format;
    info.usage = usage;
    info.width = w;
    info.height = h;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    info.sample_count = SDL_GPU_SAMPLECOUNT_1;
    return SDL_CreateGPUTexture(dev, &info);
}

int main(void)
{
    engine_palette pal;
    gpl_font body, title;
    ui u;
    ui_cmd_list list;
    uint8_t frame[W * H];
    uint8_t expected[W * H * 3];
    uint8_t *got = NULL;
    SDL_GPUDevice *dev = NULL;
    SDL_GPUShaderFormat formats = 0;
    sdl3_shader_format blob_format = SDL3_SHADER_FORMAT_SPIRV;
    const char *fmt_name = "SPIR-V";
    SDL_GPUTexture *target = NULL, *pal_tex = NULL;
    SDL_GPUTransferBuffer *pal_xfer = NULL, *dl = NULL;
    SDL_GPUSampler *sampler = NULL;
    sdl3_ui *ui_gpu = NULL;
    SDL_GPUCommandBuffer *cmd = NULL;
    SDL_GPUFence *fence = NULL;
    engine_ui_layer layer;
    int result = 1;
    int i;

    make_palette(&pal);
    make_art();
    memset(&u, 0, sizeof(u));
    ui_init(&u, frame, W, H, W);
    if (gpl_font_bind(&body, dsun_font_bitty, dsun_font_bitty_len) != 0 ||
        gpl_font_bind(&title, dsun_font_anvil, dsun_font_anvil_len) != 0) {
        fprintf(stderr, "gpu_ui: cannot bind the baked fonts\n");
        return 1;
    }
    ui_set_font(&u, &body);
    ui_set_title_font(&u, &title);
    ui_set_text_outline(&u, C_OUTLINE, C_SHADE);
    build_list(&list);
    ui_clear(&u, 0);
    ui_cmd_render(&list, &u);
    for (i = 0; i < W * H; i++) {
        expected[i * 3 + 0] = pal.r[frame[i]];
        expected[i * 3 + 1] = pal.g[frame[i]];
        expected[i * 3 + 2] = pal.b[frame[i]];
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        printf("gpu_ui: SDL_Init failed (%s), skipping\n", SDL_GetError());
        return SKIP;
    }
    if (SDL_GPUSupportsShaderFormats(SDL_GPU_SHADERFORMAT_SPIRV, NULL)) {
        formats = SDL_GPU_SHADERFORMAT_SPIRV;
        blob_format = SDL3_SHADER_FORMAT_SPIRV;
        fmt_name = "SPIR-V";
    } else if (SDL_GPUSupportsShaderFormats(SDL_GPU_SHADERFORMAT_DXIL, NULL)) {
        formats = SDL_GPU_SHADERFORMAT_DXIL;
        blob_format = SDL3_SHADER_FORMAT_DXIL;
        fmt_name = "DXIL";
    } else if (SDL_GPUSupportsShaderFormats(SDL_GPU_SHADERFORMAT_MSL, NULL)) {
        formats = SDL_GPU_SHADERFORMAT_MSL;
        blob_format = SDL3_SHADER_FORMAT_MSL;
        fmt_name = "MSL";
    }
    if (!formats) {
        printf("gpu_ui: no supported shader format, skipping\n");
        SDL_Quit();
        return SKIP;
    }
    dev = SDL_CreateGPUDevice(formats, false, NULL);
    if (!dev) {
        printf("gpu_ui: no GPU device (%s), skipping\n", SDL_GetError());
        SDL_Quit();
        return SKIP;
    }
    printf("gpu_ui: driver %s, format %s\n", SDL_GetGPUDeviceDriver(dev),
           fmt_name);

    ui_gpu = sdl3_ui_create(dev, formats, blob_format,
                            SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    if (!ui_gpu) {
        fprintf(stderr, "gpu_ui: ui create: %s\n", SDL_GetError());
        goto done;
    }
    target = make_texture(dev, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                          SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, W, H);
    pal_tex = make_texture(dev, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                           SDL_GPU_TEXTUREUSAGE_SAMPLER, 256, 1);
    if (!target || !pal_tex) {
        fprintf(stderr, "gpu_ui: texture: %s\n", SDL_GetError());
        goto done;
    }
    {
        SDL_GPUSamplerCreateInfo si;
        memset(&si, 0, sizeof(si));
        si.min_filter = SDL_GPU_FILTER_NEAREST;
        si.mag_filter = SDL_GPU_FILTER_NEAREST;
        si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        si.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        si.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        si.max_anisotropy = 1.0f;
        si.max_lod = 0.0f;
        sampler = SDL_CreateGPUSampler(dev, &si);
        if (!sampler) {
            fprintf(stderr, "gpu_ui: sampler: %s\n", SDL_GetError());
            goto done;
        }
    }
    pal_xfer = SDL_CreateGPUTransferBuffer(
        dev, &(SDL_GPUTransferBufferCreateInfo){
                 .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = 256 * 4});
    dl = SDL_CreateGPUTransferBuffer(
        dev,
        &(SDL_GPUTransferBufferCreateInfo){
            .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = W * H * 4});
    if (!pal_xfer || !dl) {
        fprintf(stderr, "gpu_ui: transfer buffer: %s\n", SDL_GetError());
        goto done;
    }

    memset(&layer, 0, sizeof(layer));
    layer.cmds = &list;
    layer.body_font = &body;
    layer.title_font = &title;
    layer.text_scale_n = 1;
    layer.text_scale_d = 1;
    layer.line_height = ui_line_height(&u);
    layer.text_shade = C_SHADE;
    layer.text_outline = C_OUTLINE;

    cmd = SDL_AcquireGPUCommandBuffer(dev);
    if (!cmd) {
        fprintf(stderr, "gpu_ui: command buffer: %s\n", SDL_GetError());
        goto done;
    }
    {
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
        void *map = SDL_MapGPUTransferBuffer(dev, pal_xfer, false);
        if (!map)
            goto done;
        for (i = 0; i < 256; i++) {
            uint8_t *p = (uint8_t *)map + i * 4;
            p[0] = pal.r[i];
            p[1] = pal.g[i];
            p[2] = pal.b[i];
            p[3] = 255;
        }
        SDL_UnmapGPUTransferBuffer(dev, pal_xfer);
        {
            SDL_GPUTextureTransferInfo src;
            SDL_GPUTextureRegion dst;
            memset(&src, 0, sizeof(src));
            src.transfer_buffer = pal_xfer;
            src.pixels_per_row = 256;
            src.rows_per_layer = 1;
            memset(&dst, 0, sizeof(dst));
            dst.texture = pal_tex;
            dst.w = 256;
            dst.h = 1;
            dst.d = 1;
            SDL_UploadToGPUTexture(copy, &src, &dst, false);
        }
        if (sdl3_ui_prepare(ui_gpu, dev, copy, &layer, 0, 0, W, H, W, H) != 0) {
            fprintf(stderr, "gpu_ui: ui prepare failed\n");
            SDL_EndGPUCopyPass(copy);
            goto done;
        }
        SDL_EndGPUCopyPass(copy);
    }
    {
        SDL_GPURenderPass *pass;
        SDL_GPUColorTargetInfo ct;
        memset(&ct, 0, sizeof(ct));
        ct.texture = target;
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        ct.clear_color.r = (float)pal.r[0] / 255.0f;
        ct.clear_color.g = (float)pal.g[0] / 255.0f;
        ct.clear_color.b = (float)pal.b[0] / 255.0f;
        ct.clear_color.a = 1.0f;
        pass = SDL_BeginGPURenderPass(cmd, &ct, 1, NULL);
        sdl3_ui_render(ui_gpu, pass, pal_tex, sampler);
        SDL_EndGPURenderPass(pass);
    }
    {
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTextureRegion src;
        SDL_GPUTextureTransferInfo dst;
        memset(&src, 0, sizeof(src));
        src.texture = target;
        src.w = W;
        src.h = H;
        src.d = 1;
        memset(&dst, 0, sizeof(dst));
        dst.transfer_buffer = dl;
        dst.pixels_per_row = W;
        dst.rows_per_layer = H;
        SDL_DownloadFromGPUTexture(copy, &src, &dst);
        SDL_EndGPUCopyPass(copy);
    }
    fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    cmd = NULL;
    if (!fence) {
        fprintf(stderr, "gpu_ui: submit: %s\n", SDL_GetError());
        goto done;
    }
    if (!SDL_WaitForGPUFences(dev, true, &fence, 1)) {
        fprintf(stderr, "gpu_ui: fence: %s\n", SDL_GetError());
        goto done;
    }
    got = (uint8_t *)SDL_MapGPUTransferBuffer(dev, dl, false);
    if (!got) {
        fprintf(stderr, "gpu_ui: map download: %s\n", SDL_GetError());
        goto done;
    }
    {
        int bad = 0;
        for (i = 0; i < W * H; i++) {
            if (got[i * 4 + 0] != expected[i * 3 + 0] ||
                got[i * 4 + 1] != expected[i * 3 + 1] ||
                got[i * 4 + 2] != expected[i * 3 + 2]) {
                if (bad < 10)
                    fprintf(stderr,
                            "gpu_ui: pixel %d (%d,%d) is %u,%u,%u, want "
                            "%u,%u,%u\n",
                            i, i % W, i / W, got[i * 4], got[i * 4 + 1],
                            got[i * 4 + 2], expected[i * 3],
                            expected[i * 3 + 1], expected[i * 3 + 2]);
                bad++;
            }
        }
        if (bad) {
            fprintf(stderr, "gpu_ui: %d/%d pixels differ\n", bad, W * H);
            goto done;
        }
    }
    printf("gpu_ui: OK (%d pixels, %dx%d)\n", W * H, W, H);
    result = 0;

done:
    if (got) {
        SDL_UnmapGPUTransferBuffer(dev, dl);
        got = NULL;
    }
    if (cmd)
        SDL_CancelGPUCommandBuffer(cmd);
    if (fence)
        SDL_ReleaseGPUFence(dev, fence);
    if (dl)
        SDL_ReleaseGPUTransferBuffer(dev, dl);
    if (pal_xfer)
        SDL_ReleaseGPUTransferBuffer(dev, pal_xfer);
    if (sampler)
        SDL_ReleaseGPUSampler(dev, sampler);
    if (pal_tex)
        SDL_ReleaseGPUTexture(dev, pal_tex);
    if (target)
        SDL_ReleaseGPUTexture(dev, target);
    if (ui_gpu)
        sdl3_ui_destroy(dev, ui_gpu);
    if (dev)
        SDL_DestroyGPUDevice(dev);
    SDL_Quit();
    if (recorded_arena)
        engine_arena_destroy(recorded_arena);
    return result;
}
