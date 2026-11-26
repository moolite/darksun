/* sdl3_ui.h — palette display-list renderer for SDL_GPU.
 *
 * One R8 atlas holds images and glyph cells; one pipeline maps the atlas
 * through the game's palette texture (solid rects use a per-vertex palette
 * index, text uses fg/shade/outline). Vertices are built in game-rect pixels
 * and converted to NDC; batches are segmented by the display list's clip
 * rects, which become GPU scissors.
 *
 * The module is independent of sdl3_gpu.c except for the selected shader
 * format; a test can drive it directly.
 */
#ifndef SDL3_UI_H
#define SDL3_UI_H

#include "engine/platform.h"

#include "shader_blobs.h"

#include <SDL3/SDL.h>

typedef struct sdl3_ui sdl3_ui;

sdl3_ui *sdl3_ui_create(SDL_GPUDevice *dev, SDL_GPUShaderFormat shader_format,
                        sdl3_shader_format blob_format,
                        SDL_GPUTextureFormat target_format);
void sdl3_ui_destroy(SDL_GPUDevice *dev, sdl3_ui *ui);

/* Build the frame's vertices, upload them and any new atlas entries through
 * `copy`, and record the batches. gx,gy,gw,gh is the integer-scaled game
 * rect; target_w/h is the colour target. Returns 0 on success. */
int sdl3_ui_prepare(sdl3_ui *ui, SDL_GPUDevice *dev, SDL_GPUCopyPass *copy,
                    const engine_ui_layer *layer, int gx, int gy, int gw,
                    int gh, int target_w, int target_h);

/* Draw the prepared batches into an active render pass. */
void sdl3_ui_render(sdl3_ui *ui, SDL_GPURenderPass *pass,
                    SDL_GPUTexture *pal_tex, SDL_GPUSampler *pal_smp);

#endif
