/* null_platform.c — headless backend: frames go to a PPM file, input is
 * a scripted quit. Used for tests and golden-image generation. */
#include "engine/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct null_state {
    FILE *out;
    int frames;
    int dump_nth;   /* write every nth frame (default: only the last) */
    uint32_t ticks; /* deterministic 16 ms per query */
    uint8_t *last;
    int last_size;
    int out_w, out_h; /* PPM size (defaults to the game frame) */
    engine_palette pal;
    int have_pal;
    /* scripted input: each step holds a button mask for N polls */
    struct {
        unsigned buttons;
        int frames;
        int mouse_x, mouse_y;
        int mouse_ui_x, mouse_ui_y, mouse_ui_set; /* window-canvas coords */
        int mouse_clicked;
        int mouse_right_clicked;
    } *steps;
    int nsteps, step, left, grace;
} null_state;

static unsigned button_mask(const char *name)
{
    /* aliases so a script can say what a player would press */
    if (strcmp(name, "ENTER") == 0 || strcmp(name, "SPACE") == 0 ||
        strcmp(name, "RETURN") == 0)
        return ENGINE_BTN_CONFIRM;
    if (strcmp(name, "ESC") == 0)
        return ENGINE_BTN_CANCEL;
    if (strcmp(name, "UP") == 0)
        return ENGINE_BTN_UP;
    if (strcmp(name, "DOWN") == 0)
        return ENGINE_BTN_DOWN;
    if (strcmp(name, "LEFT") == 0)
        return ENGINE_BTN_LEFT;
    if (strcmp(name, "RIGHT") == 0)
        return ENGINE_BTN_RIGHT;
    if (strcmp(name, "CONFIRM") == 0)
        return ENGINE_BTN_CONFIRM;
    if (strcmp(name, "CANCEL") == 0)
        return ENGINE_BTN_CANCEL;
    if (strcmp(name, "QUIT") == 0)
        return ENGINE_BTN_QUIT;
    if (strcmp(name, "DEBUG") == 0)
        return ENGINE_BTN_DEBUG;
    if (strcmp(name, "INV") == 0 || strcmp(name, "INVENTORY") == 0)
        return ENGINE_BTN_INVENTORY;
    if (strcmp(name, "PARTY") == 0 || strcmp(name, "CHAR") == 0)
        return ENGINE_BTN_PARTY;
    if (strcmp(name, "DROP") == 0)
        return ENGINE_BTN_DROP;
    if (strcmp(name, "S") == 0 || strcmp(name, "SPELLS") == 0)
        return ENGINE_BTN_SPELLS;
    if (strcmp(name, "K") == 0 || strcmp(name, "SKILLS") == 0)
        return ENGINE_BTN_SKILLS;
    if (strcmp(name, "PAGEUP") == 0 || strcmp(name, "PGUP") == 0)
        return ENGINE_BTN_PAGE_UP;
    if (strcmp(name, "PAGEDOWN") == 0 || strcmp(name, "PGDN") == 0)
        return ENGINE_BTN_PAGE_DOWN;
    return 0; /* NONE / unknown */
}

static void null_load_script(null_state *s)
{
    const char *path = getenv("ENGINE_NULL_INPUT");
    FILE *f;
    char line[256];
    if (!path)
        return;
    f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "null: cannot open input script %s\n", path);
        return;
    }
    while (fgets(line, sizeof(line), f)) {
        char names[128], *hash, *tok;
        int frames, i, mouse_x = 0, mouse_y = 0, mouse_clicked = 0;
        int mouse_right_clicked = 0;
        int ui_x = 0, ui_y = 0, ui_set = 0;
        unsigned buttons = 0;
        hash = strchr(line, '#');
        if (hash)
            *hash = '\0';
        for (i = 0; line[i]; i++)
            if (line[i] == ':')
                line[i] = ' ';
        if (sscanf(line, "%127s %d", names, &frames) != 2 || frames <= 0)
            continue;
        if (sscanf(names, "CLICK@%d,%d", &mouse_x, &mouse_y) == 2)
            mouse_clicked = 1;
        else if (sscanf(names, "UCLICK@%d,%d", &ui_x, &ui_y) == 2) {
            mouse_clicked = 1;
            ui_set = 1;
        } else if (sscanf(names, "RCLICK@%d,%d", &mouse_x, &mouse_y) == 2)
            mouse_right_clicked = 1;
        else if (sscanf(names, "UMOVE@%d,%d", &ui_x, &ui_y) == 2)
            ui_set = 1;
        else if (sscanf(names, "MOVE@%d,%d", &mouse_x, &mouse_y) == 2)
            (void)0; /* motion only: hold the cursor here */
        else
            for (tok = strtok(names, "+,"); tok; tok = strtok(NULL, "+,"))
                buttons |= button_mask(tok);
        s->steps = (void *)realloc(s->steps,
                                   sizeof(*s->steps) * (size_t)(s->nsteps + 1));
        if (!s->steps)
            break;
        s->steps[s->nsteps].buttons = buttons;
        s->steps[s->nsteps].frames = frames;
        s->steps[s->nsteps].mouse_x = mouse_x;
        s->steps[s->nsteps].mouse_y = mouse_y;
        s->steps[s->nsteps].mouse_ui_x = ui_x;
        s->steps[s->nsteps].mouse_ui_y = ui_y;
        s->steps[s->nsteps].mouse_ui_set = ui_set;
        s->steps[s->nsteps].mouse_clicked = mouse_clicked;
        s->steps[s->nsteps].mouse_right_clicked = mouse_right_clicked;
        s->nsteps++;
    }
    fclose(f);
}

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
    null_load_script(s);
    p->priv = s;
    p->frame_w = w;
    p->frame_h = h;
    s->out_w = w;
    s->out_h = h;
    return 0;
}

static void null_present_size(engine_platform *p, const uint8_t *frame8,
                              int pitch, int w, int h)
{
    null_state *s = (null_state *)p->priv;
    int x, y;
    if (s->out && (s->frames % s->dump_nth) == 0) {
        /* keep an RGB copy of the frame for the final PPM */
        if (!s->last || s->out_w != w || s->out_h != h) {
            free(s->last);
            s->last_size = w * h * 3;
            s->last = (uint8_t *)malloc((size_t)s->last_size);
            s->out_w = w;
            s->out_h = h;
        }
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                uint8_t idx = frame8[y * pitch + x];
                uint8_t *rgb = s->last + (y * w + x) * 3;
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

static void null_present(engine_platform *p, const uint8_t *frame8, int pitch)
{
    null_present_size(p, frame8, pitch, p->frame_w, p->frame_h);
}

static void null_present_wide(engine_platform *p, const uint8_t *frame8,
                              int pitch, int w, int h)
{
    null_present_size(p, frame8, pitch, w, h);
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
    if (!s)
        return;
    if (s->nsteps > 0) {
        /* scripted input: hold each step's buttons for N polls */
        if (s->step < s->nsteps) {
            if (s->left <= 0)
                s->left = s->steps[s->step].frames;
            int cw = p->canvas_w > 0 ? p->canvas_w : p->frame_w;
            int ch = p->canvas_h > 0 ? p->canvas_h : p->frame_h;
            int vx = p->view_w > 0 ? p->view_x : (cw - p->frame_w) / 2;
            int vy = p->view_h > 0 ? p->view_y : (ch - p->frame_h) / 2;
            int vw = p->view_w > 0 ? p->view_w : p->frame_w;
            int vh = p->view_h > 0 ? p->view_h : p->frame_h;
            out->buttons = s->steps[s->step].buttons;
            if (s->steps[s->step].mouse_ui_set) {
                /* UCLICK/UMOVE speak window-canvas coordinates directly */
                out->mouse_ui_x = s->steps[s->step].mouse_ui_x;
                out->mouse_ui_y = s->steps[s->step].mouse_ui_y;
                out->mouse_x = (out->mouse_ui_x - vx) * p->frame_w / vw;
                out->mouse_y = (out->mouse_ui_y - vy) * p->frame_h / vh;
            } else {
                out->mouse_x = s->steps[s->step].mouse_x;
                out->mouse_y = s->steps[s->step].mouse_y;
                out->mouse_ui_x = vx + out->mouse_x * vw / p->frame_w;
                out->mouse_ui_y = vy + out->mouse_y * vh / p->frame_h;
            }
            if (out->mouse_x < 0)
                out->mouse_x = 0;
            if (out->mouse_y < 0)
                out->mouse_y = 0;
            if (out->mouse_x >= p->frame_w)
                out->mouse_x = p->frame_w - 1;
            if (out->mouse_y >= p->frame_h)
                out->mouse_y = p->frame_h - 1;
            out->mouse_clicked = s->steps[s->step].mouse_clicked;
            out->mouse_right_clicked = s->steps[s->step].mouse_right_clicked;
            if (--s->left <= 0)
                s->step++;
        } else {
            /* hold the last scripted pointer position while the grace
             * frames drain, so a capture keeps the cursor where the
             * script left it */
            if (s->nsteps > 0) {
                int cw = p->canvas_w > 0 ? p->canvas_w : p->frame_w;
                int ch = p->canvas_h > 0 ? p->canvas_h : p->frame_h;
                int vx = p->view_w > 0 ? p->view_x : (cw - p->frame_w) / 2;
                int vy = p->view_h > 0 ? p->view_y : (ch - p->frame_h) / 2;
                int vw = p->view_w > 0 ? p->view_w : p->frame_w;
                int vh = p->view_h > 0 ? p->view_h : p->frame_h;
                if (s->steps[s->nsteps - 1].mouse_ui_set) {
                    out->mouse_ui_x = s->steps[s->nsteps - 1].mouse_ui_x;
                    out->mouse_ui_y = s->steps[s->nsteps - 1].mouse_ui_y;
                    out->mouse_x = (out->mouse_ui_x - vx) * p->frame_w / vw;
                    out->mouse_y = (out->mouse_ui_y - vy) * p->frame_h / vh;
                    if (out->mouse_x < 0)
                        out->mouse_x = 0;
                    if (out->mouse_y < 0)
                        out->mouse_y = 0;
                    if (out->mouse_x >= p->frame_w)
                        out->mouse_x = p->frame_w - 1;
                    if (out->mouse_y >= p->frame_h)
                        out->mouse_y = p->frame_h - 1;
                } else {
                    out->mouse_x = s->steps[s->nsteps - 1].mouse_x;
                    out->mouse_y = s->steps[s->nsteps - 1].mouse_y;
                    out->mouse_ui_x = vx + out->mouse_x * vw / p->frame_w;
                    out->mouse_ui_y = vy + out->mouse_y * vh / p->frame_h;
                }
            }
            s->grace++;
            if (s->grace > 5)
                out->buttons |= ENGINE_BTN_QUIT;
        }
        return;
    }
    if (s->frames >= 5) /* no script: quit after a few frames */
        out->buttons |= ENGINE_BTN_QUIT;
}

static uint32_t null_ticks(engine_platform *p)
{
    null_state *s = (null_state *)p->priv;
    if (!s)
        return 0;
    s->ticks += 16; /* headless time: deterministic, never wall-clock */
    return s->ticks;
}

static void null_shutdown(engine_platform *p)
{
    null_state *s = (null_state *)p->priv;
    if (s && s->out && s->last) {
        fprintf(s->out, "P6\n%d %d\n255\n",
                s->out_w > 0 ? s->out_w : p->frame_w,
                s->out_h > 0 ? s->out_h : p->frame_h);
        fwrite(s->last, 1, (size_t)s->last_size, s->out);
        fclose(s->out);
    }
    free(s ? s->last : NULL);
    if (s)
        free(s->steps);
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
    p->video_present_wide = null_present_wide;
    p->palette_upload = null_palette;
    p->input_poll = null_poll;
    p->audio_init = NULL;
    p->ticks_ms = null_ticks;
    p->shutdown = null_shutdown;
    return p;
}
