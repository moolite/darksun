/* test_gpu_shader.c — offscreen check of the SDL_GPU palette shader.
 *
 * Creates a GPU device without a window, uploads an 8x1 strip of palette
 * indices and a 256x1 palette, renders through palette.vert/frag into an
 * RGBA8 texture, downloads it and compares every pixel. This validates the
 * shader blobs, the sampler/space binding layout, the R8 index sampling and
 * the readback path before any window/present code exists.
 *
 * Returns 77 (skipped) when no SDL_GPU device or shader format is available,
 * so ctest stays green on CI and machines without a usable GPU. A failure
 * after a device was created is a real error, not a skip.
 */
#include <SDL3/SDL.h>

#include "shader_blobs.h"

#include <stdio.h>
#include <string.h>

#define STRIP_W 8
#define STRIP_H 1
#define SKIP 77

struct vertex {
    float x, y, u, v;
};

/* One oversized triangle; the viewport clips it to the 8x1 target. The UVs
 * are authored for a top-down texture (screen bottom samples v=1). */
static const struct vertex VERTS[3] = {
    {-1.0f, -1.0f, 0.0f, 1.0f},
    {3.0f, -1.0f, 2.0f, 1.0f},
    {-1.0f, 3.0f, 0.0f, -1.0f},
};

static const Uint8 INDICES[STRIP_W] = {0, 1, 2, 3, 4, 5, 6, 7};

static void fill_palette(Uint8 *pal)
{
    int i;
    for (i = 0; i < 256; i++) {
        pal[i * 4 + 0] = (Uint8)i;
        pal[i * 4 + 1] = (Uint8)(255 - i);
        pal[i * 4 + 2] = (Uint8)((i * 7) & 0xff);
        pal[i * 4 + 3] = 255;
    }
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

static SDL_GPUTransferBuffer *
make_xfer(SDL_GPUDevice *dev, SDL_GPUTransferBufferUsage usage, Uint32 size)
{
    SDL_GPUTransferBufferCreateInfo info;
    memset(&info, 0, sizeof(info));
    info.usage = usage;
    info.size = size;
    return SDL_CreateGPUTransferBuffer(dev, &info);
}

/* Minimal stand-in until the present path owns upload lifetimes: the test
 * performs each upload in its own command buffer and waits for it. */
static int upload_texture_now(SDL_GPUDevice *dev, SDL_GPUTexture *tex,
                              const void *pixels, Uint32 w, Uint32 h,
                              Uint32 texel)
{
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *copy;
    SDL_GPUTransferBuffer *xfer;
    SDL_GPUTextureTransferInfo src;
    SDL_GPUTextureRegion dst;
    void *map;
    if (!cmd)
        return -1;
    xfer = make_xfer(dev, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, w * h * texel);
    if (!xfer) {
        SDL_CancelGPUCommandBuffer(cmd);
        return -1;
    }
    map = SDL_MapGPUTransferBuffer(dev, xfer, false);
    if (!map) {
        SDL_ReleaseGPUTransferBuffer(dev, xfer);
        SDL_CancelGPUCommandBuffer(cmd);
        return -1;
    }
    memcpy(map, pixels, (size_t)w * h * texel);
    SDL_UnmapGPUTransferBuffer(dev, xfer);

    memset(&src, 0, sizeof(src));
    src.transfer_buffer = xfer;
    src.pixels_per_row = w;
    src.rows_per_layer = h;
    memset(&dst, 0, sizeof(dst));
    dst.texture = tex;
    dst.w = w;
    dst.h = h;
    dst.d = 1;
    copy = SDL_BeginGPUCopyPass(cmd);
    SDL_UploadToGPUTexture(copy, &src, &dst, false);
    SDL_EndGPUCopyPass(copy);
    if (!SDL_SubmitGPUCommandBuffer(cmd)) {
        SDL_ReleaseGPUTransferBuffer(dev, xfer);
        return -1;
    }
    SDL_ReleaseGPUTransferBuffer(dev, xfer);
    return 0;
}

static int upload_buffer_now(SDL_GPUDevice *dev, SDL_GPUBuffer *buf,
                             const void *data, Uint32 size)
{
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *copy;
    SDL_GPUTransferBuffer *xfer;
    SDL_GPUTransferBufferLocation src;
    SDL_GPUBufferRegion dst;
    void *map;
    if (!cmd)
        return -1;
    xfer = make_xfer(dev, SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, size);
    if (!xfer) {
        SDL_CancelGPUCommandBuffer(cmd);
        return -1;
    }
    map = SDL_MapGPUTransferBuffer(dev, xfer, false);
    if (!map) {
        SDL_ReleaseGPUTransferBuffer(dev, xfer);
        SDL_CancelGPUCommandBuffer(cmd);
        return -1;
    }
    memcpy(map, data, size);
    SDL_UnmapGPUTransferBuffer(dev, xfer);

    memset(&src, 0, sizeof(src));
    src.transfer_buffer = xfer;
    memset(&dst, 0, sizeof(dst));
    dst.buffer = buf;
    dst.size = size;
    copy = SDL_BeginGPUCopyPass(cmd);
    SDL_UploadToGPUBuffer(copy, &src, &dst, false);
    SDL_EndGPUCopyPass(copy);
    if (!SDL_SubmitGPUCommandBuffer(cmd)) {
        SDL_ReleaseGPUTransferBuffer(dev, xfer);
        return -1;
    }
    SDL_ReleaseGPUTransferBuffer(dev, xfer);
    return 0;
}

int main(void)
{
    SDL_GPUDevice *dev = NULL;
    SDL_GPUShader *vs = NULL, *fs = NULL;
    SDL_GPUGraphicsPipeline *pipe = NULL;
    SDL_GPUSampler *smp = NULL;
    SDL_GPUTexture *frame_tex = NULL, *pal_tex = NULL, *target = NULL;
    SDL_GPUBuffer *vbuf = NULL;
    SDL_GPUTransferBuffer *dl = NULL;
    SDL_GPUTextureSamplerBinding binds[2];
    SDL_GPUShaderCreateInfo si;
    SDL_GPUGraphicsPipelineCreateInfo pi;
    SDL_GPUVertexBufferDescription vbd;
    SDL_GPUVertexAttribute attrs[2];
    SDL_GPUColorTargetDescription tdesc;
    SDL_GPUSamplerCreateInfo smpi;
    SDL_GPUBufferCreateInfo bci;
    SDL_GPUTextureRegion src_region;
    SDL_GPUTextureTransferInfo dst_xfer;
    SDL_GPUFence *fence = NULL;
    Uint8 palette[256 * 4];
    const sdl3_shader_blob *vb, *fb;
    SDL_GPUShaderFormat device_formats;
    sdl3_shader_format blob_format;
    const char *format_name;
    Uint8 *pixels = NULL;
    int result = 1;
    int i;

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        printf("gpu shader: SDL_Init failed (%s), skipping\n", SDL_GetError());
        return SKIP;
    }

    device_formats = 0;
    blob_format = SDL3_SHADER_FORMAT_SPIRV;
    format_name = "SPIR-V";
    if (SDL_GPUSupportsShaderFormats(SDL_GPU_SHADERFORMAT_SPIRV, NULL)) {
        device_formats = SDL_GPU_SHADERFORMAT_SPIRV;
        blob_format = SDL3_SHADER_FORMAT_SPIRV;
        format_name = "SPIR-V";
    } else if (SDL_GPUSupportsShaderFormats(SDL_GPU_SHADERFORMAT_DXIL, NULL)) {
        device_formats = SDL_GPU_SHADERFORMAT_DXIL;
        blob_format = SDL3_SHADER_FORMAT_DXIL;
        format_name = "DXIL";
    } else if (SDL_GPUSupportsShaderFormats(SDL_GPU_SHADERFORMAT_MSL, NULL)) {
        device_formats = SDL_GPU_SHADERFORMAT_MSL;
        blob_format = SDL3_SHADER_FORMAT_MSL;
        format_name = "MSL";
    }
    if (!device_formats) {
        printf("gpu shader: no supported shader format, skipping\n");
        SDL_Quit();
        return SKIP;
    }

    dev = SDL_CreateGPUDevice(device_formats, false, NULL);
    if (!dev) {
        printf("gpu shader: no GPU device (%s), skipping\n", SDL_GetError());
        SDL_Quit();
        return SKIP;
    }
    printf("gpu shader: driver %s, format %s\n", SDL_GetGPUDeviceDriver(dev),
           format_name);

    vb = find_blob("palette.vert", SDL3_SHADER_STAGE_VERTEX, blob_format);
    fb = find_blob("palette.frag", SDL3_SHADER_STAGE_FRAGMENT, blob_format);
    if (!vb || !fb) {
        fprintf(stderr, "gpu shader: shader blobs missing for %s\n",
                format_name);
        goto done;
    }

    memset(&si, 0, sizeof(si));
    si.code = vb->data;
    si.code_size = vb->size;
    si.entrypoint = vb->entrypoint;
    si.format = device_formats;
    si.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    vs = SDL_CreateGPUShader(dev, &si);
    if (!vs) {
        fprintf(stderr, "gpu shader: vertex shader: %s\n", SDL_GetError());
        goto done;
    }
    si.code = fb->data;
    si.code_size = fb->size;
    si.entrypoint = fb->entrypoint;
    si.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    si.num_samplers = 2;
    fs = SDL_CreateGPUShader(dev, &si);
    if (!fs) {
        fprintf(stderr, "gpu shader: fragment shader: %s\n", SDL_GetError());
        goto done;
    }

    memset(&vbd, 0, sizeof(vbd));
    vbd.slot = 0;
    vbd.pitch = sizeof(struct vertex);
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
    pi.vertex_shader = vs;
    pi.fragment_shader = fs;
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
    tdesc.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    pi.target_info.color_target_descriptions = &tdesc;
    pi.target_info.num_color_targets = 1;
    pipe = SDL_CreateGPUGraphicsPipeline(dev, &pi);
    if (!pipe) {
        fprintf(stderr, "gpu shader: pipeline: %s\n", SDL_GetError());
        goto done;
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
    smp = SDL_CreateGPUSampler(dev, &smpi);
    if (!smp) {
        fprintf(stderr, "gpu shader: sampler: %s\n", SDL_GetError());
        goto done;
    }

    frame_tex = make_texture(dev, SDL_GPU_TEXTUREFORMAT_R8_UNORM,
                             SDL_GPU_TEXTUREUSAGE_SAMPLER, STRIP_W, STRIP_H);
    pal_tex = make_texture(dev, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                           SDL_GPU_TEXTUREUSAGE_SAMPLER, 256, 1);
    target = make_texture(dev, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                          SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, STRIP_W, STRIP_H);
    if (!frame_tex || !pal_tex || !target) {
        fprintf(stderr, "gpu shader: texture: %s\n", SDL_GetError());
        goto done;
    }

    memset(&bci, 0, sizeof(bci));
    bci.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    bci.size = sizeof(VERTS);
    vbuf = SDL_CreateGPUBuffer(dev, &bci);
    if (!vbuf) {
        fprintf(stderr, "gpu shader: vertex buffer: %s\n", SDL_GetError());
        goto done;
    }

    fill_palette(palette);
    if (upload_texture_now(dev, frame_tex, INDICES, STRIP_W, STRIP_H, 1) != 0 ||
        upload_texture_now(dev, pal_tex, palette, 256, 1, 4) != 0 ||
        upload_buffer_now(dev, vbuf, VERTS, sizeof(VERTS)) != 0) {
        fprintf(stderr, "gpu shader: upload: %s\n", SDL_GetError());
        goto done;
    }

    {
        SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPURenderPass *pass;
        SDL_GPUColorTargetInfo ct;
        SDL_GPUBufferBinding vbind;
        if (!cmd) {
            fprintf(stderr, "gpu shader: command buffer: %s\n", SDL_GetError());
            goto done;
        }
        memset(&ct, 0, sizeof(ct));
        ct.texture = target;
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        ct.clear_color.r = 0.0f;
        ct.clear_color.g = 0.0f;
        ct.clear_color.b = 0.0f;
        ct.clear_color.a = 1.0f;
        pass = SDL_BeginGPURenderPass(cmd, &ct, 1, NULL);
        SDL_BindGPUGraphicsPipeline(pass, pipe);
        vbind.buffer = vbuf;
        vbind.offset = 0;
        SDL_BindGPUVertexBuffers(pass, 0, &vbind, 1);
        memset(binds, 0, sizeof(binds));
        binds[0].texture = frame_tex;
        binds[0].sampler = smp;
        binds[1].texture = pal_tex;
        binds[1].sampler = smp;
        SDL_BindGPUFragmentSamplers(pass, 0, binds, 2);
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pass);

        dl = make_xfer(dev, SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
                       STRIP_W * STRIP_H * 4);
        if (!dl) {
            SDL_CancelGPUCommandBuffer(cmd);
            fprintf(stderr, "gpu shader: download buffer: %s\n",
                    SDL_GetError());
            goto done;
        }
        {
            SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
            memset(&src_region, 0, sizeof(src_region));
            src_region.texture = target;
            src_region.w = STRIP_W;
            src_region.h = STRIP_H;
            src_region.d = 1;
            memset(&dst_xfer, 0, sizeof(dst_xfer));
            dst_xfer.transfer_buffer = dl;
            dst_xfer.pixels_per_row = STRIP_W;
            dst_xfer.rows_per_layer = STRIP_H;
            SDL_DownloadFromGPUTexture(copy, &src_region, &dst_xfer);
            SDL_EndGPUCopyPass(copy);
        }
        fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        if (!fence) {
            fprintf(stderr, "gpu shader: submit: %s\n", SDL_GetError());
            goto done;
        }
        if (!SDL_WaitForGPUFences(dev, true, &fence, 1)) {
            fprintf(stderr, "gpu shader: fence wait: %s\n", SDL_GetError());
            goto done;
        }
    }

    pixels = (Uint8 *)SDL_MapGPUTransferBuffer(dev, dl, false);
    if (!pixels) {
        fprintf(stderr, "gpu shader: map download: %s\n", SDL_GetError());
        goto done;
    }
    {
        int bad = 0;
        for (i = 0; i < STRIP_W; i++) {
            Uint8 want_r = (Uint8)i;
            Uint8 want_g = (Uint8)(255 - i);
            Uint8 want_b = (Uint8)((i * 7) & 0xff);
            Uint8 got_r = pixels[i * 4 + 0];
            Uint8 got_g = pixels[i * 4 + 1];
            Uint8 got_b = pixels[i * 4 + 2];
            if (got_r != want_r || got_g != want_g || got_b != want_b) {
                fprintf(stderr,
                        "gpu shader: pixel %d is %u,%u,%u, want %u,%u,%u\n", i,
                        got_r, got_g, got_b, want_r, want_g, want_b);
                bad = 1;
            }
        }
        if (bad)
            goto done;
    }
    printf("gpu shader: %d/%d pixels exact\n", STRIP_W, STRIP_W);
    result = 0;

done:
    if (pixels)
        SDL_UnmapGPUTransferBuffer(dev, dl);
    if (fence)
        SDL_ReleaseGPUFence(dev, fence);
    if (dl)
        SDL_ReleaseGPUTransferBuffer(dev, dl);
    if (vbuf)
        SDL_ReleaseGPUBuffer(dev, vbuf);
    if (target)
        SDL_ReleaseGPUTexture(dev, target);
    if (pal_tex)
        SDL_ReleaseGPUTexture(dev, pal_tex);
    if (frame_tex)
        SDL_ReleaseGPUTexture(dev, frame_tex);
    if (smp)
        SDL_ReleaseGPUSampler(dev, smp);
    if (pipe)
        SDL_ReleaseGPUGraphicsPipeline(dev, pipe);
    if (fs)
        SDL_ReleaseGPUShader(dev, fs);
    if (vs)
        SDL_ReleaseGPUShader(dev, vs);
    if (dev)
        SDL_DestroyGPUDevice(dev);
    SDL_Quit();
    return result;
}
