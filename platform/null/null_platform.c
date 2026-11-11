/* null_platform.c — headless backend: frames go to a PPM file, input is
 * a scripted quit. Used for tests and golden-image generation. */
#include "engine/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct null_state {
    FILE *out;
    int frames;
    int dump_nth; /* write every nth frame (default: only the last) */
    uint8_t *last;
    int last_size;
    engine_palette pal;
    int have_pal;
} null_state;

static int null_video_init(engine_platform *p, int w, int h,
                           const engine_palette *pal)
{
    null_state *s = (null_state *)calloc(1, sizeof(*s));
    const char *out;
    (void)pal;
    if (!s)
        return -1;
    s->dump_nth = 1;
    out = getenv("ENGINE_NULL_OUT");
    s->out = out ? fopen(out, "wb") : NULL;
    p->priv = s;
    p->frame_w = w;
    p->frame_h = h;
    return 0;
}

static void null_present(engine_platform *p, const uint8_t *frame8, int pitch)
{
    null_state *s = (null_state *)p->priv;
    int x, y;
    if (s->out && (s->frames % s->dump_nth) == 0) {
        /* keep an RGB copy of the frame for the final PPM */
        if (!s->last) {
            s->last_size = p->frame_w * p->frame_h * 3;
            s->last = (uint8_t *)malloc((size_t)s->last_size);
        }
        for (y = 0; y < p->frame_h; y++)
            for (x = 0; x < p->frame_w; x++) {
                uint8_t idx = frame8[y * pitch + x];
                uint8_t *rgb = s->last + (y * p->frame_w + x) * 3;
                if (s->have_pal) {
                    rgb[0] = s->pal.r[idx];
                    rgb[1] = s->pal.g[idx];
                    rgb[2] = s->pal.b[idx];
                } else {
                    rgb[0] = rgb[1] = rgb[2] = idx;
                }
            }
    }
    s->frames++;
}

static void null_palette(engine_platform *p, const engine_palette *pal)
{
    null_state *s = (null_state *)p->priv;
    if (s && pal) {
        s->pal = *pal;
        s->have_pal = 1;
    }
}

static void null_poll(engine_platform *p, engine_input *out)
{
    null_state *s = (null_state *)p->priv;
    memset(out, 0, sizeof(*out));
    if (s && s->frames >= 5) /* scripted run: quit after N frames */
        out->buttons |= ENGINE_BTN_QUIT;
}

static uint32_t null_ticks(engine_platform *p)
{
    (void)p;
    return 0;
}

static void null_shutdown(engine_platform *p)
{
    null_state *s = (null_state *)p->priv;
    if (s && s->out && s->last) {
        fprintf(s->out, "P6\n%d %d\n255\n", p->frame_w, p->frame_h);
        fwrite(s->last, 1, (size_t)s->last_size, s->out);
        fclose(s->out);
    }
    free(s ? s->last : NULL);
    free(s);
    p->priv = NULL;
}

engine_platform *engine_platform_null(void)
{
    engine_platform *p = (engine_platform *)calloc(1, sizeof(*p));
    if (!p)
        return NULL;
    p->name = "null";
    p->video_init = null_video_init;
    p->video_present = null_present;
    p->palette_upload = null_palette;
    p->input_poll = null_poll;
    p->audio_init = NULL;
    p->ticks_ms = null_ticks;
    p->shutdown = null_shutdown;
    return p;
}
