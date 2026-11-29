/* sdl3_gpu.c — SDL_GPU palette-LUT present path.
 *
 * One R8_UNORM frame texture (320x200) and one RGBA8 256x1 palette texture
 * are sampled by palette.frag into an integer-scaled viewport on the
 * swapchain. SDL_Renderer is not involved, so the same window must not have
 * a renderer; the common layer picks this path before creating one.
 *
 * Screenshots render the same frame into an offscreen texture, download it
 * and write a 32-bit BMP (the swapchain is write-only and cannot be sampled
 * or downloaded).
 */
#include "sdl3_internal.h"

#include "sdl3_ui.h"
#include "shader_blobs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct gpu_vertex {
    float x, y, u, v;
};

/* One oversized triangle; the viewport clips it to the game rect. The UVs
 * are authored for a top-down texture (screen bottom samples v=1). */
static const struct gpu_vertex TRI[3] = {
    {-1.0f, -1.0f, 0.0f, 1.0f},
    {3.0f, -1.0f, 2.0f, 1.0f},
    {-1.0f, 3.0f, 0.0f, -1.0f},
};

typedef struct gpu_state {
    SDL_GPUShader *vs, *fs;
    SDL_GPUGraphicsPipeline *pipe;
    SDL_GPUSampler *sampler;
    SDL_GPUTexture *frame_tex;
    SDL_GPUTexture *pal_tex;
    SDL_GPUBuffer *tri;
    SDL_GPUTransferBuffer *frame_xfer;
    SDL_GPUTransferBuffer *pal_xfer;
    SDL_GPUTextureFormat swap_format;
    sdl3_ui *ui;
    int window_claimed;
    int pal_uploaded;
    int lost_logged;
} gpu_state;

typedef struct gpu_format {
    SDL_GPUShaderFormat format;
    sdl3_shader_format blob;
    const char *name;
} gpu_format;

static const gpu_format GPU_FORMATS[] = {
    {SDL_GPU_SHADERFORMAT_SPIRV, SDL3_SHADER_FORMAT_SPIRV, "SPIR-V"},
    {SDL_GPU_SHADERFORMAT_DXIL, SDL3_SHADER_FORMAT_DXIL, "DXIL"},
    {SDL_GPU_SHADERFORMAT_MSL, SDL3_SHADER_FORMAT_MSL, "MSL"},
};

static const gpu_format *pick_format(void)
{
    size_t i;
    for (i = 0; i < sizeof(GPU_FORMATS) / sizeof(GPU_FORMATS[0]); i++) {
        if (SDL_GPUSupportsShaderFormats(GPU_FORMATS[i].format, NULL))
            return &GPU_FORMATS[i];
    }
    return NULL;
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

static int upload_static_vertices(gpu_state *g, SDL_GPUDevice *dev)
{
    SDL_GPUTransferBuffer *xfer;
    SDL_GPUCommandBuffer *cmd;
    SDL_GPUCopyPass *copy;
    SDL_GPUTransferBufferLocation src;
    SDL_GPUBufferRegion dst;
    void *map;
    int ok = 0;

    xfer = SDL_CreateGPUTransferBuffer(
        dev, &(SDL_GPUTransferBufferCreateInfo){
                 .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                 .size = (Uint32)sizeof(TRI)});
    if (!xfer)
        return -1;
    map = SDL_MapGPUTransferBuffer(dev, xfer, false);
    if (!map) {
        SDL_ReleaseGPUTransferBuffer(dev, xfer);
        return -1;
    }
    memcpy(map, TRI, sizeof(TRI));
    SDL_UnmapGPUTransferBuffer(dev, xfer);

    cmd = SDL_AcquireGPUCommandBuffer(dev);
    if (!cmd) {
        SDL_ReleaseGPUTransferBuffer(dev, xfer);
        return -1;
    }
    memset(&src, 0, sizeof(src));
    src.transfer_buffer = xfer;
    memset(&dst, 0, sizeof(dst));
    dst.buffer = g->tri;
    dst.size = (Uint32)sizeof(TRI);
    copy = SDL_BeginGPUCopyPass(cmd);
    SDL_UploadToGPUBuffer(copy, &src, &dst, false);
    SDL_EndGPUCopyPass(copy);
    ok = SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(dev, xfer);
    return ok ? 0 : -1;
}

static void upload_palette(gpu_state *g, sdl3_state *s, SDL_GPUDevice *dev,
                           SDL_GPUCopyPass *copy)
{
    Uint8 rgba[256 * 4];
    SDL_GPUTextureTransferInfo src;
    SDL_GPUTextureRegion dst;
    void *map;
    int i;

    map = SDL_MapGPUTransferBuffer(dev, g->pal_xfer, true);
    if (!map)
        return;
    for (i = 0; i < 256; i++) {
        rgba[i * 4 + 0] = s->pal.r[i];
        rgba[i * 4 + 1] = s->pal.g[i];
        rgba[i * 4 + 2] = s->pal.b[i];
        rgba[i * 4 + 3] = 255;
    }
    memcpy(map, rgba, sizeof(rgba));
    SDL_UnmapGPUTransferBuffer(dev, g->pal_xfer);

    memset(&src, 0, sizeof(src));
    src.transfer_buffer = g->pal_xfer;
    src.pixels_per_row = 256;
    src.rows_per_layer = 1;
    memset(&dst, 0, sizeof(dst));
    dst.texture = g->pal_tex;
    dst.w = 256;
    dst.h = 1;
    dst.d = 1;
    SDL_UploadToGPUTexture(copy, &src, &dst, true);
    g->pal_uploaded = 1;
    s->pal_dirty = 0;
}

static void upload_frame(gpu_state *g, SDL_GPUDevice *dev,
                         SDL_GPUCopyPass *copy, const uint8_t *frame8,
                         int pitch, int w, int h)
{
    SDL_GPUTextureTransferInfo src;
    SDL_GPUTextureRegion dst;
    void *map;

    map = SDL_MapGPUTransferBuffer(dev, g->frame_xfer, true);
    if (!map)
        return;
    if (pitch == w) {
        memcpy(map, frame8, (size_t)w * (size_t)h);
    } else {
        int y;
        for (y = 0; y < h; y++)
            memcpy((uint8_t *)map + (size_t)y * (size_t)w,
                   frame8 + (size_t)y * (size_t)pitch, (size_t)w);
    }
    SDL_UnmapGPUTransferBuffer(dev, g->frame_xfer);

    memset(&src, 0, sizeof(src));
    src.transfer_buffer = g->frame_xfer;
    src.pixels_per_row = (Uint32)w;
    src.rows_per_layer = (Uint32)h;
    memset(&dst, 0, sizeof(dst));
    dst.texture = g->frame_tex;
    dst.w = (Uint32)w;
    dst.h = (Uint32)h;
    dst.d = 1;
    SDL_UploadToGPUTexture(copy, &src, &dst, true);
}

/* Upload the frame and (when dirty) the palette in one copy pass. */
static void upload_textures(gpu_state *g, sdl3_state *s, SDL_GPUDevice *dev,
                            SDL_GPUCopyPass *copy, const uint8_t *frame8,
                            int pitch, int w, int h)
{
    upload_frame(g, dev, copy, frame8, pitch, w, h);
    if (s->pal_dirty || !g->pal_uploaded)
        upload_palette(g, s, dev, copy);
}

static void draw_frame(gpu_state *g, SDL_GPUCommandBuffer *cmd,
                       SDL_GPUTexture *target, int gx, int gy, int gw, int gh,
                       const engine_ui_layer *layer)
{
    SDL_GPUColorTargetInfo ct;
    SDL_GPURenderPass *pass;
    SDL_GPUViewport vp;
    SDL_Rect sc;
    SDL_GPUBufferBinding vb;
    SDL_GPUTextureSamplerBinding ts[2];

    memset(&ct, 0, sizeof(ct));
    ct.texture = target;
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    ct.clear_color.r = 0.0f;
    ct.clear_color.g = 0.0f;
    ct.clear_color.b = 0.0f;
    ct.clear_color.a = 1.0f;
    pass = SDL_BeginGPURenderPass(cmd, &ct, 1, NULL);
    if (!pass)
        return;

    vp.x = (float)gx;
    vp.y = (float)gy;
    vp.w = (float)gw;
    vp.h = (float)gh;
    vp.min_depth = 0.0f;
    vp.max_depth = 1.0f;
    sc.x = gx;
    sc.y = gy;
    sc.w = gw;
    sc.h = gh;
    vb.buffer = g->tri;
    vb.offset = 0;
    ts[0].texture = g->frame_tex;
    ts[0].sampler = g->sampler;
    ts[1].texture = g->pal_tex;
    ts[1].sampler = g->sampler;

    SDL_BindGPUGraphicsPipeline(pass, g->pipe);
    SDL_SetGPUViewport(pass, &vp);
    SDL_SetGPUScissor(pass, &sc);
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    SDL_BindGPUFragmentSamplers(pass, 0, ts, 2);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    if (layer && g->ui)
        sdl3_ui_render(g->ui, pass, g->pal_tex, g->sampler);
    SDL_EndGPURenderPass(pass);
}

static void put16(FILE *f, unsigned v)
{
    fputc((int)(v & 0xFF), f);
    fputc((int)((v >> 8) & 0xFF), f);
}

static void put32(FILE *f, unsigned long v)
{
    put16(f, (unsigned)(v & 0xFFFF));
    put16(f, (unsigned)((v >> 16) & 0xFFFF));
}

/* 32-bit BI_RGB BMP, bottom-up. The GPU formats are byte-ordered BGRA or
 * RGBA; BI_RGB stores BGRA. */
static int write_bmp(const char *path, const uint8_t *px, int w, int h,
                     SDL_GPUTextureFormat format)
{
    FILE *f;
    unsigned long data_size = (unsigned long)w * (unsigned long)h * 4;
    int rgba_order;
    int x, y;

    f = fopen(path, "wb");
    if (!f)
        return -1;
    rgba_order = format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM ||
                 format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB;
    put16(f, 0x4D42); /* "BM" */
    put32(f, 54 + data_size);
    put16(f, 0);
    put16(f, 0);
    put32(f, 54);
    put32(f, 40);
    put32(f, (unsigned long)w);
    put32(f, (unsigned long)h);
    put16(f, 1);
    put16(f, 32);
    put32(f, 0); /* BI_RGB */
    put32(f, data_size);
    put32(f, 0);
    put32(f, 0);
    put32(f, 0);
    put32(f, 0);
    for (y = h - 1; y >= 0; y--) {
        const uint8_t *row = px + (size_t)y * (size_t)w * 4;
        for (x = 0; x < w; x++) {
            const uint8_t *p = row + (size_t)x * 4;
            if (rgba_order) {
                fputc(p[2], f); /* B */
                fputc(p[1], f); /* G */
                fputc(p[0], f); /* R */
            } else {
                fputc(p[0], f);
                fputc(p[1], f);
                fputc(p[2], f);
            }
            fputc(0, f);
        }
    }
    if (fclose(f) != 0)
        return -1;
    return 0;
}

static void screenshot(engine_platform *p, const uint8_t *frame8, int pitch,
                       int fw, int fh, int composed,
                       const engine_ui_layer *layer)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    gpu_state *g = (gpu_state *)s->gpu_priv;
    SDL_GPUDevice *dev = s->gpu;
    SDL_GPUCommandBuffer *cmd;
    SDL_GPUTexture *target;
    SDL_GPUTransferBuffer *dl;
    SDL_GPUFence *fence;
    SDL_GPUTextureRegion src;
    SDL_GPUTextureTransferInfo dst;
    SDL_GPUCopyPass *copy;
    void *px;
    const char *path = getenv("ENGINE_SDL_SCREENSHOT");
    int out_w = 0, out_h = 0;
    size_t bytes;

    if (!path || !g || !dev)
        return;
    sdl3_output_size(s, &out_w, &out_h);
    if (out_w <= 0 || out_h <= 0)
        return;
    bytes = (size_t)out_w * (size_t)out_h * 4;
    cmd = SDL_AcquireGPUCommandBuffer(dev);
    if (!cmd)
        return;
    target = make_texture(dev, g->swap_format,
                          SDL_GPU_TEXTUREUSAGE_COLOR_TARGET |
                              SDL_GPU_TEXTUREUSAGE_SAMPLER,
                          (Uint32)out_w, (Uint32)out_h);
    dl = SDL_CreateGPUTransferBuffer(
        dev, &(SDL_GPUTransferBufferCreateInfo){
                 .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
                 .size = (Uint32)bytes});
    if (!target || !dl) {
        if (target)
            SDL_ReleaseGPUTexture(dev, target);
        if (dl)
            SDL_ReleaseGPUTransferBuffer(dev, dl);
        SDL_CancelGPUCommandBuffer(cmd);
        fprintf(stderr, "sdl3: gpu screenshot alloc failed: %s\n",
                SDL_GetError());
        return;
    }
    {
        int ux, uy, uw, uh, usc, dx, dy, dw, dh;
        sdl3_ui_rect(p, out_w, out_h, &ux, &uy, &uw, &uh, &usc);
        if (composed && p->canvas_w > 0) {
            dx = ux;
            dy = uy;
            dw = uw;
            dh = uh;
        } else {
            sdl3_game_rect(p, out_w, out_h, &dx, &dy, &dw, &dh);
        }
        {
            SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
            upload_textures(g, s, dev, cp, frame8, pitch, fw, fh);
            if (layer && g->ui &&
                sdl3_ui_prepare(g->ui, dev, cp, layer, ux, uy, uw, uh, out_w,
                                out_h) != 0)
                layer = NULL;
            SDL_EndGPUCopyPass(cp);
        }
        draw_frame(g, cmd, target, dx, dy, dw, dh, layer);
    }

    memset(&src, 0, sizeof(src));
    src.texture = target;
    src.w = (Uint32)out_w;
    src.h = (Uint32)out_h;
    src.d = 1;
    memset(&dst, 0, sizeof(dst));
    dst.transfer_buffer = dl;
    dst.pixels_per_row = (Uint32)out_w;
    dst.rows_per_layer = (Uint32)out_h;
    copy = SDL_BeginGPUCopyPass(cmd);
    SDL_DownloadFromGPUTexture(copy, &src, &dst);
    SDL_EndGPUCopyPass(copy);

    fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (!fence) {
        fprintf(stderr, "sdl3: gpu screenshot submit: %s\n", SDL_GetError());
    } else {
        if (!SDL_WaitForGPUFences(dev, true, &fence, 1)) {
            fprintf(stderr, "sdl3: gpu screenshot wait: %s\n", SDL_GetError());
        } else {
            px = SDL_MapGPUTransferBuffer(dev, dl, false);
            if (px) {
                if (write_bmp(path, (const uint8_t *)px, out_w, out_h,
                              g->swap_format) == 0)
                    fprintf(stderr,
                            "sdl3: gpu screenshot %s (%dx%d, format %d)\n",
                            path, out_w, out_h, (int)g->swap_format);
                else
                    fprintf(stderr, "sdl3: cannot write %s\n", path);
                SDL_UnmapGPUTransferBuffer(dev, dl);
            }
        }
        SDL_ReleaseGPUFence(dev, fence);
    }
    SDL_ReleaseGPUTransferBuffer(dev, dl);
    SDL_ReleaseGPUTexture(dev, target);
}

int sdl3_gpu_init(engine_platform *p)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    gpu_state *g;
    const gpu_format *fmt;
    const sdl3_shader_blob *vb, *fb;
    SDL_GPUGraphicsPipelineCreateInfo pi;
    SDL_GPUVertexBufferDescription vbd;
    SDL_GPUVertexAttribute attrs[2];
    SDL_GPUColorTargetDescription tdesc;
    SDL_GPUSamplerCreateInfo smpi;
    SDL_GPUBufferCreateInfo bci;
    SDL_GPUTransferBufferCreateInfo tbi;
    SDL_PropertiesID props;
    const char *devname = "?";
    int v;

    if (!s || !s->win)
        return -1;
    fmt = pick_format();
    if (!fmt) {
        SDL_SetError("no supported SDL_GPU shader format");
        return -1;
    }
    g = (gpu_state *)calloc(1, sizeof(*g));
    if (!g) {
        SDL_SetError("out of memory");
        return -1;
    }
    s->gpu_priv = g;

    s->gpu = SDL_CreateGPUDevice(fmt->format, getenv("DSUN_GPU_DEBUG") != NULL,
                                 NULL);
    if (!s->gpu) {
        SDL_SetError("create device: %s", SDL_GetError());
        return -1;
    }
    v = SDL_GetVersion();
    props = SDL_GetGPUDeviceProperties(s->gpu);
    if (props)
        devname =
            SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_NAME_STRING, "?");
    fprintf(stderr, "sdl3: SDL %d.%d.%d, video %s, gpu %s (%s, %s)\n",
            SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v),
            SDL_VERSIONNUM_MICRO(v), SDL_GetCurrentVideoDriver(),
            SDL_GetGPUDeviceDriver(s->gpu), devname, fmt->name);

    if (!SDL_ClaimWindowForGPUDevice(s->gpu, s->win)) {
        SDL_SetError("claim window: %s", SDL_GetError());
        return -1;
    }
    g->window_claimed = 1;
    g->swap_format = SDL_GetGPUSwapchainTextureFormat(s->gpu, s->win);

    vb = find_blob("palette.vert", SDL3_SHADER_STAGE_VERTEX, fmt->blob);
    fb = find_blob("palette.frag", SDL3_SHADER_STAGE_FRAGMENT, fmt->blob);
    if (!vb || !fb) {
        SDL_SetError("shader blobs missing for %s", fmt->name);
        return -1;
    }
    g->vs = make_shader(s->gpu, vb, SDL_GPU_SHADERSTAGE_VERTEX, 0, fmt->format);
    if (!g->vs) {
        SDL_SetError("vertex shader: %s", SDL_GetError());
        return -1;
    }
    g->fs =
        make_shader(s->gpu, fb, SDL_GPU_SHADERSTAGE_FRAGMENT, 2, fmt->format);
    if (!g->fs) {
        SDL_SetError("fragment shader: %s", SDL_GetError());
        return -1;
    }

    memset(&vbd, 0, sizeof(vbd));
    vbd.slot = 0;
    vbd.pitch = (Uint32)sizeof(struct gpu_vertex);
    vbd.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    memset(attrs, 0, sizeof(attrs));
    attrs[0].location = 0;
    attrs[0].buffer_slot = 0;
    attrs[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    attrs[0].offset = 0;
    attrs[1].location = 1;
    attrs[1].buffer_slot = 0;
    attrs[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    attrs[1].offset = (Uint32)sizeof(float) * 2;

    memset(&pi, 0, sizeof(pi));
    pi.vertex_shader = g->vs;
    pi.fragment_shader = g->fs;
    pi.vertex_input_state.vertex_buffer_descriptions = &vbd;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = attrs;
    pi.vertex_input_state.num_vertex_attributes = 2;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
    memset(&tdesc, 0, sizeof(tdesc));
    tdesc.format = g->swap_format;
    pi.target_info.color_target_descriptions = &tdesc;
    pi.target_info.num_color_targets = 1;
    g->pipe = SDL_CreateGPUGraphicsPipeline(s->gpu, &pi);
    if (!g->pipe) {
        SDL_SetError("pipeline: %s", SDL_GetError());
        return -1;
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
    g->sampler = SDL_CreateGPUSampler(s->gpu, &smpi);
    if (!g->sampler) {
        SDL_SetError("sampler: %s", SDL_GetError());
        return -1;
    }

    {
        int fw = p->canvas_w > 0 ? p->canvas_w : p->frame_w;
        int fh = p->canvas_h > 0 ? p->canvas_h : p->frame_h;
        g->frame_tex =
            make_texture(s->gpu, SDL_GPU_TEXTUREFORMAT_R8_UNORM,
                         SDL_GPU_TEXTUREUSAGE_SAMPLER, (Uint32)fw, (Uint32)fh);
    }
    g->pal_tex = make_texture(s->gpu, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                              SDL_GPU_TEXTUREUSAGE_SAMPLER, 256, 1);
    if (!g->frame_tex || !g->pal_tex) {
        SDL_SetError("texture: %s", SDL_GetError());
        return -1;
    }

    memset(&bci, 0, sizeof(bci));
    bci.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    bci.size = (Uint32)sizeof(TRI);
    g->tri = SDL_CreateGPUBuffer(s->gpu, &bci);
    if (!g->tri) {
        SDL_SetError("vertex buffer: %s", SDL_GetError());
        return -1;
    }
    memset(&tbi, 0, sizeof(tbi));
    tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbi.size = (Uint32)(p->canvas_w > 0 ? p->canvas_w : p->frame_w) *
               (Uint32)(p->canvas_h > 0 ? p->canvas_h : p->frame_h);
    g->frame_xfer = SDL_CreateGPUTransferBuffer(s->gpu, &tbi);
    tbi.size = 256 * 4;
    g->pal_xfer = SDL_CreateGPUTransferBuffer(s->gpu, &tbi);
    if (!g->frame_xfer || !g->pal_xfer) {
        SDL_SetError("transfer buffer: %s", SDL_GetError());
        return -1;
    }
    if (upload_static_vertices(g, s->gpu) != 0) {
        SDL_SetError("vertex upload: %s", SDL_GetError());
        return -1;
    }
    g->ui = sdl3_ui_create(s->gpu, fmt->format, fmt->blob, g->swap_format);
    if (!g->ui) {
        fprintf(stderr, "sdl3: display-list UI unavailable: %s\n",
                SDL_GetError());
        p->supports_ui_layer = 0;
        p->video_present_ex = NULL;
    } else {
        p->supports_ui_layer = 1;
        p->video_present_ex = sdl3_gpu_present_ex;
    }
    s->pal_dirty = 1;
    return 0;
}

static void gpu_present(engine_platform *p, const uint8_t *frame8, int pitch,
                        const engine_ui_layer *layer, int composed)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    gpu_state *g = (gpu_state *)s->gpu_priv;
    SDL_GPUCommandBuffer *cmd;
    SDL_GPUTexture *swap = NULL;
    Uint32 sw = 0, sh = 0;
    int gx, gy, gw, gh;
    int fw = composed && p->canvas_w > 0 ? p->canvas_w : p->frame_w;
    int fh = composed && p->canvas_h > 0 ? p->canvas_h : p->frame_h;

    if (!g || !s->gpu)
        return;
    if (sdl3_screenshot_due(s)) {
        screenshot(p, frame8, pitch, fw, fh, composed, layer);
        s->shot_frame++;
        return;
    }
    cmd = SDL_AcquireGPUCommandBuffer(s->gpu);
    if (!cmd) {
        if (!g->lost_logged) {
            g->lost_logged = 1;
            fprintf(stderr, "sdl3: gpu command buffer: %s\n", SDL_GetError());
        }
        s->shot_frame++;
        return;
    }
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmd, s->win, &swap, &sw, &sh)) {
        SDL_CancelGPUCommandBuffer(cmd);
        s->shot_frame++;
        return;
    }
    if (!swap) {
        SDL_SubmitGPUCommandBuffer(cmd);
        s->shot_frame++;
        return;
    }
    {
        int ux, uy, uw, uh, usc;
        sdl3_ui_rect(p, (int)sw, (int)sh, &ux, &uy, &uw, &uh, &usc);
        if (composed && p->canvas_w > 0) {
            gx = ux;
            gy = uy;
            gw = uw;
            gh = uh;
        } else {
            sdl3_game_rect(p, (int)sw, (int)sh, &gx, &gy, &gw, &gh);
        }
        {
            SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
            upload_textures(g, s, s->gpu, cp, frame8, pitch, fw, fh);
            if (layer && g->ui &&
                sdl3_ui_prepare(g->ui, s->gpu, cp, layer, ux, uy, uw, uh,
                                (int)sw, (int)sh) != 0)
                layer = NULL;
            SDL_EndGPUCopyPass(cp);
        }
        draw_frame(g, cmd, swap, gx, gy, gw, gh, layer);
    }
    SDL_SubmitGPUCommandBuffer(cmd);
    s->shot_frame++;
}

void sdl3_gpu_present(engine_platform *p, const uint8_t *frame8, int pitch)
{
    gpu_present(p, frame8, pitch, NULL, 0);
}

void sdl3_gpu_present_ex(engine_platform *p, const uint8_t *frame8, int pitch,
                         const engine_ui_layer *layer)
{
    gpu_present(p, frame8, pitch, layer, 1);
}

void sdl3_gpu_shutdown(engine_platform *p)
{
    sdl3_state *s = (sdl3_state *)p->priv;
    gpu_state *g;
    SDL_GPUDevice *dev;

    if (!s)
        return;
    g = (gpu_state *)s->gpu_priv;
    dev = s->gpu;
    if (!g && !dev)
        return;
    if (dev) {
        if (g && g->window_claimed && s->win)
            SDL_ReleaseWindowFromGPUDevice(dev, s->win);
        if (g) {
            if (g->ui)
                sdl3_ui_destroy(dev, g->ui);
            if (g->pal_xfer)
                SDL_ReleaseGPUTransferBuffer(dev, g->pal_xfer);
            if (g->frame_xfer)
                SDL_ReleaseGPUTransferBuffer(dev, g->frame_xfer);
            if (g->tri)
                SDL_ReleaseGPUBuffer(dev, g->tri);
            if (g->pal_tex)
                SDL_ReleaseGPUTexture(dev, g->pal_tex);
            if (g->frame_tex)
                SDL_ReleaseGPUTexture(dev, g->frame_tex);
            if (g->sampler)
                SDL_ReleaseGPUSampler(dev, g->sampler);
            if (g->pipe)
                SDL_ReleaseGPUGraphicsPipeline(dev, g->pipe);
            if (g->fs)
                SDL_ReleaseGPUShader(dev, g->fs);
            if (g->vs)
                SDL_ReleaseGPUShader(dev, g->vs);
        }
        SDL_DestroyGPUDevice(dev);
    }
    free(g);
    s->gpu_priv = NULL;
    s->gpu = NULL;
}
