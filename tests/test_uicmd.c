/* test_uicmd.c — Clay layout -> palette display list -> software replay.
 *
 * Builds a small inventory mock (title bar, 4x3 slot grid, two items and a
 * detail column) with Clay, converts the render commands, and checks both
 * the geometry and the pixels written by the replay. No game data is
 * needed: the palette and the item art are synthetic and deterministic. */
#include "clay.h"

#include "engine/fonts.h"
#include "engine/uicmd.h"
#include "engine/uicmd_clay.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 320
#define H 200

#define C_BG 17
#define C_PANEL 26
#define C_SLOT 8
#define C_BORDER 15
#define C_TEXT 240
#define C_ITEM 0x60

static void make_palette(engine_palette *pal)
{
    int i;
    for (i = 0; i < 256; i++) {
        /* r is the index, so every entry is a distinct color and the
         * RGBA -> nearest-index round trip is exact */
        pal->r[i] = (uint8_t)i;
        pal->g[i] = (uint8_t)((i * 3 + 1) & 0xFF);
        pal->b[i] = (uint8_t)((i * 7 + 3) & 0xFF);
    }
}

static void write_ppm(const char *path, const uint8_t *frame,
                      const engine_palette *pal)
{
    FILE *f = fopen(path, "wb");
    int x, y;
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            uint8_t v = frame[y * W + x];
            uint8_t rgb[3] = {pal->r[v], pal->g[v], pal->b[v]};
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

static void layout_inventory(const engine_palette *pal, const res_bitmap *art,
                             int nitems, const ui_nine_slice *chrome)
{
    int row, col;
    Clay_BeginLayout();
    CLAY(CLAY_ID("inv"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                     .padding = CLAY_PADDING_ALL(6),
                     .childGap = 4,
                     .layoutDirection = CLAY_TOP_TO_BOTTOM},
          .backgroundColor = ui_clay_color(pal, C_BG)})
    {
        CLAY(CLAY_ID("title"),
             {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(13)},
                         .padding = {4, 4, 0, 0},
                         .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
              .backgroundColor = ui_clay_color(pal, C_PANEL),
              .border = {.color = ui_clay_color(pal, C_BORDER),
                         .width = {0, 0, 0, 1, 0}}})
        {
            CLAY_TEXT(CLAY_STRING("INVENTORY"),
                      CLAY_TEXT_CONFIG({
                          .textColor = ui_clay_color(pal, C_TEXT),
                          .fontId = UI_CMD_FONT_TITLE,
                          .fontSize = 9,
                          .wrapMode = CLAY_TEXT_WRAP_NONE,
                      }));
        }
        CLAY(CLAY_ID("body"),
             {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                         .padding = CLAY_PADDING_ALL(4),
                         .childGap = 4,
                         .layoutDirection = CLAY_LEFT_TO_RIGHT},
              .backgroundColor = ui_clay_color(pal, C_PANEL),
              .border = {.color = ui_clay_color(pal, C_BORDER),
                         .width = CLAY_BORDER_OUTSIDE(1)}})
        {
            CLAY(CLAY_ID("grid"),
                 {.layout = {
                      .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                      .childGap = 4,
                      .layoutDirection = CLAY_TOP_TO_BOTTOM}})
            {
                for (row = 0; row < 3; row++) {
                    CLAY(CLAY_IDI("gridrow", row),
                         {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                                CLAY_SIZING_FIXED(20)},
                                     .childGap = 4,
                                     .layoutDirection = CLAY_LEFT_TO_RIGHT}})
                    {
                        for (col = 0; col < 4; col++) {
                            int idx = row * 4 + col;
                            CLAY(CLAY_IDI("slot", idx),
                                 {.layout =
                                      {.sizing = {CLAY_SIZING_FIXED(20),
                                                  CLAY_SIZING_FIXED(20)},
                                       .childAlignment = {CLAY_ALIGN_X_CENTER,
                                                          CLAY_ALIGN_Y_CENTER}},
                                  .backgroundColor = ui_clay_color(pal, C_SLOT),
                                  .border = {.color =
                                                 ui_clay_color(pal, C_BORDER),
                                             .width = CLAY_BORDER_OUTSIDE(1)}})
                            {
                                if (idx < nitems) {
                                    CLAY(CLAY_IDI("item", idx),
                                         {.layout =
                                              {.sizing = {CLAY_SIZING_FIXED(16),
                                                          CLAY_SIZING_FIXED(
                                                              16)}},
                                          .image = {.imageData = (void *)art}})
                                    {
                                    }
                                }
                            }
                        }
                    }
                }
            }
            CLAY(CLAY_ID("detail"),
                 {.layout = {.sizing = {CLAY_SIZING_FIXED(92),
                                        CLAY_SIZING_GROW(0)},
                             .padding = CLAY_PADDING_ALL(4),
                             .childGap = 3,
                             .layoutDirection = CLAY_TOP_TO_BOTTOM},
                  .backgroundColor = ui_clay_color(pal, C_BG),
                  .border = {.color = ui_clay_color(pal, C_BORDER),
                             .width = CLAY_BORDER_OUTSIDE(1)}})
            {
                CLAY_TEXT(CLAY_STRING("BRACERS"),
                          CLAY_TEXT_CONFIG({
                              .textColor = ui_clay_color(pal, C_TEXT),
                              .fontSize = 9,
                              .wrapMode = CLAY_TEXT_WRAP_NONE,
                          }));
                CLAY_TEXT(CLAY_STRING("AC 4  WEIGHT 3"),
                          CLAY_TEXT_CONFIG({
                              .textColor = ui_clay_color(pal, C_TEXT),
                              .fontSize = 9,
                              .wrapMode = CLAY_TEXT_WRAP_NONE,
                          }));
            }
        }
        CLAY(CLAY_ID("chrome"), {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                                       CLAY_SIZING_FIXED(20)}},
                                 .custom = {.customData = (void *)chrome}})
        {
        }
    }
}

int main(void)
{
    static uint8_t frame[W * H];
    static uint8_t clay_mem[8 * 1024 * 1024];
    engine_palette pal;
    ui_cmd_list list;
    res_bitmap art;
    static uint8_t art_px[16 * 16];
    gpl_font body, title;
    ui u;
    Clay_Arena arena;
    Clay_RenderCommandArray cmds;
    int i, rects = 0, borders = 0, texts = 0, images = 0;
    int title_x = -1, title_y = -1;
    int item_x = -1, item_y = -1;
    int image9 = 0;
    ui_nine_slice ns;

    make_palette(&pal);
    memset(art_px, C_ITEM, sizeof(art_px));
    memset(&art, 0, sizeof(art));
    art.w = 16;
    art.h = 16;
    art.px = art_px;

    memset(&u, 0, sizeof(u));
    ui_init(&u, frame, W, H, W);
    assert(gpl_font_bind(&body, dsun_font_bitty, dsun_font_bitty_len) == 0);
    assert(gpl_font_bind(&title, dsun_font_anvil, dsun_font_anvil_len) == 0);
    ui_set_font(&u, &body);
    ui_set_title_font(&u, &title);
    ui_set_text_outline(&u, C_BORDER, C_PANEL);

    arena = Clay_CreateArenaWithCapacityAndMemory(sizeof(clay_mem), clay_mem);
    Clay_Context *ctx = Clay_Initialize(arena, (Clay_Dimensions){W, H},
                           (Clay_ErrorHandler){ui_clay_error, NULL});
    assert(ctx != NULL);
    Clay_SetMeasureTextFunction(ui_clay_measure, &u);

    /* geometry: three rows of four 20x20 slots, two with items */
    ns = (ui_nine_slice){&art, 4, 4, 4, 4, 1};
    layout_inventory(&pal, &art, 2, &ns);
    cmds = Clay_EndLayout(1.0f / 60.0f);
    assert(cmds.length > 0);
    ui_cmd_reset(&list);
    ui_clay_commands(&list, &cmds, &pal, W, H, u.ui_zoom);
    assert(list.n > 0 && !list.overflow);

    for (i = 0; i < list.n; i++) {
        const ui_cmd *c = &list.cmd[i];
        assert(c->w > 0 && c->h > 0);
        assert(c->x >= 0 && c->y >= 0);
        assert(c->x + c->w <= W && c->y + c->h <= H);
        assert(c->clip_x >= 0 && c->clip_y >= 0);
        assert(c->clip_x + c->clip_w <= W);
        assert(c->clip_y + c->clip_h <= H);
        switch (c->kind) {
        case UI_CMD_RECT:
            rects++;
            break;
        case UI_CMD_BORDER:
            borders++;
            break;
        case UI_CMD_TEXT:
            texts++;
            if (strstr(ui_cmd_text_of(&list, c), "INVENTORY")) {
                title_x = c->x;
                title_y = c->y;
            }
            break;
        case UI_CMD_IMAGE:
            images++;
            if (item_x < 0) {
                item_x = c->x;
                item_y = c->y;
                assert(c->w == 16 && c->h == 16);
            }
            break;
        case UI_CMD_IMAGE9:
            image9++;
            assert(c->image == &art);
            assert(c->edge_l == 4 && c->edge_t == 4);
            assert(c->edge_r == 4 && c->edge_b == 4);
            assert(c->tile == 1);
            assert(c->w > 4 + 4 && c->h == 20);
            break;
        default:
            assert(0);
        }
    }
    assert(rects >= 2);
    assert(borders >= 12); /* the slots plus the panel frames */
    assert(texts >= 3);
    assert(images == 2);
    assert(image9 == 1);
    assert(title_x >= 0 && item_x >= 0);

    /* replay: panel and item pixels land where the commands say */
    ui_clear(&u, 0xEE);
    ui_cmd_render(&list, &u);
    assert(frame[2 * W + 2] == C_BG);
    assert(frame[(item_y + 8) * W + item_x + 8] == C_ITEM);
    {
        int found = 0;
        for (i = title_y; i < title_y + 12 && !found; i++)
            for (int j = title_x; j < title_x + 100; j++)
                if (frame[i * W + j] == C_TEXT) {
                    found = 1;
                    break;
                }
        assert(found); /* the heading really drew ink */
    }

    /* clipping is exact for rects and images */
    ui_clear(&u, 0xEE);
    ui_cmd_reset(&list);
    {
        ui_cmd *c = ui_cmd_push(&list, UI_CMD_RECT);
        assert(c);
        memset(c, 0, sizeof(*c));
        c->kind = UI_CMD_RECT;
        c->x = 10;
        c->y = 10;
        c->w = 20;
        c->h = 20;
        c->color = 1;
        c->clip_x = 0;
        c->clip_y = 0;
        c->clip_w = 15;
        c->clip_h = 15;
        c = ui_cmd_push(&list, UI_CMD_IMAGE);
        assert(c);
        memset(c, 0, sizeof(*c));
        c->kind = UI_CMD_IMAGE;
        c->x = 0;
        c->y = 0;
        c->w = 16;
        c->h = 16;
        c->image = &art;
        c->clip_x = 8;
        c->clip_y = 8;
        c->clip_w = 4;
        c->clip_h = 4;
    }
    ui_cmd_render(&list, &u);
    assert(frame[12 * W + 12] == 1);
    assert(frame[17 * W + 17] == 0xEE); /* clipped away */
    assert(frame[8 * W + 8] == C_ITEM);
    assert(frame[2 * W + 2] == 0xEE);

    /* list capacity is reported, not silently dropped */
    ui_cmd_reset(&list);
    for (i = 0; i < UI_CMD_MAX; i++)
        assert(ui_cmd_push(&list, UI_CMD_RECT) != NULL);
    assert(ui_cmd_push(&list, UI_CMD_RECT) == NULL);
    assert(list.overflow);

    /* every palette index round-trips through Clay's color type */
    for (i = 0; i < 256; i++)
        assert(ui_clay_palette_index(&pal, ui_clay_color(&pal, (uint8_t)i)) ==
               i);
    assert(ui_clay_palette_index(&pal, (Clay_Color){0, 0, 0, 0}) == -1);

    printf("test_uicmd: %d rects, %d borders, %d texts, %d images\n", rects,
           borders, texts, images);
    if (getenv("UICMD_PPM")) {
        /* re-render the inventory for the optional eyeball check */
        ui_clear(&u, 0xEE);
        ui_cmd_reset(&list);
        ns = (ui_nine_slice){&art, 4, 4, 4, 4, 1};
        layout_inventory(&pal, &art, 2, &ns);
        cmds = Clay_EndLayout(1.0f / 60.0f);
        ui_clay_commands(&list, &cmds, &pal, W, H, u.ui_zoom);
        ui_cmd_render(&list, &u);
        write_ppm(getenv("UICMD_PPM"), frame, &pal);
    }
    printf("test_uicmd: ok\n");
    return 0;
}
