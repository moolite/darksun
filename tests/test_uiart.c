/* test_uiart.c — UI art table: RESOURCE.GFF BMP/ICON chunks decode by id.
 * Skips when the game data is not available (DARKSUN_SL). */
#include "engine/uiart.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    const char *dir = getenv("DARKSUN_SL");
    char path[512];
    engine_arena *arena;
    gff_file *res;
    uiart art;
    const uiart_sprite *sp;
    int decoded;

    if (!dir) {
        printf("test_uiart: SKIP (DARKSUN_SL unset)\n");
        return 0;
    }
    snprintf(path, sizeof(path), "%s/RESOURCE.GFF", dir);
    arena = engine_arena_create(64 * 1024 * 1024);
    assert(arena);
    res = gff_open(arena, path);
    assert(res);

    decoded = uiart_load(&art, arena, res);
    assert(decoded > 0);
    /* the SL data ships 105 BMP and 292 ICON chunks */
    assert(uiart_count(&art, UIART_BMP) > 0);
    assert(uiart_count(&art, UIART_ICON) > 0);

    /* ids resolve to decoded bitmaps with non-zero extents */
    sp = uiart_get(&art, UIART_BMP, 14000);
    assert(sp && sp->ok);
    assert(sp->bm.w > 0 && sp->bm.h > 0 && sp->bm.px);
    printf("test_uiart: BMP 14000 = %dx%d, %d frame(s)\n", sp->bm.w, sp->bm.h,
           sp->frames);

    /* the dialogue band's pager column: the up arrow and the MORE art
     * (BUTN 2093 -> ICON 2093 14x10, BUTN 2094 -> ICON 12100 14x35; the
     * 14x14 down arrow ICON 2094 belongs to other windows) */
    sp = uiart_get(&art, UIART_ICON, 2093);
    assert(sp && sp->ok && sp->bm.w == 14 && sp->bm.h == 10);
    sp = uiart_get(&art, UIART_ICON, 12100);
    assert(sp && sp->ok && sp->bm.w == 14 && sp->bm.h == 35);
    sp = uiart_get(&art, UIART_ICON, 2094);
    assert(sp && sp->ok && sp->bm.w == 14 && sp->bm.h == 14);

    /* a multi-frame icon decodes its first frame */
    sp = uiart_get(&art, UIART_ICON, 100);
    assert(sp && sp->ok);
    assert(sp->frames >= 1);
    assert(sp->bm.w > 0 && sp->bm.h > 0);
    printf("test_uiart: ICON 100 = %dx%d, %d frame(s)\n", sp->bm.w, sp->bm.h,
           sp->frames);

    /* DS1 portraits are GPLDATA PORT chunks, and a script's showpic id names
     * one directly; same top-down DS1-RLE rows as every other bitmap */
    {
        char gplpath[512];
        gff_file *gpl;
        res_bitmap face;
        snprintf(gplpath, sizeof(gplpath), "%s/GPLDATA.GFF", dir);
        gpl = gff_open(arena, gplpath);
        assert(gpl);
        assert(res_portrait_load(gpl, 118, &face) == 0);
        assert(face.w == 32 && face.h == 32 && face.px);
        printf("test_uiart: PORT 118 = %dx%d\n", face.w, face.h);
        assert(res_portrait_load(gpl, 99999, &face) != 0);

        /* a palette fetched by id without a region file: the loader must
         * read RESOURCE/GPLDATA directly instead of dereferencing a NULL
         * region (the arena's PAL 41 is the capture-verified one) */
        {
            engine_palette pal;
            assert(res_palette_load_id(NULL, gpl, "PAL", 41, &pal) == 0);
        }
    }

    /* the 14 race/gender base figures used as party portraits */
    sp = uiart_get(&art, UIART_BMP, 20000);
    assert(sp && sp->ok && sp->bm.w > 0 && sp->bm.h > 32);
    sp = uiart_get(&art, UIART_BMP, 20013);
    assert(sp && sp->ok && sp->bm.w > 0);
    printf("test_uiart: figures BMP 20000..20013 present\n");

    /* spell/power icons. The original maps the stored power id (minus one)
     * at DSUN.EXE resident 0x5585b: below 138 it is a spell, ICON
     * 21000+id-1 (the 138-byte SPST mask); 138..171 is a psionic power,
     * ICON 3000+id-138, i.e. 3000..3033 (the 34-byte PSST mask). Each is an
     * opaque 16x16 picture (spell 83 ships 15x15), so the action bar draws
     * it with the opaque blit and the label to its right. The art is per
     * illustration, not per id: 131 spells are distinct and the duplicates
     * are the same-name priest/wizard pairs (HOLD PERSON 31/87, DISPEL MAGIC
     * 27/99, FEAR 44/79, PROTECTION FROM EVIL 77/122, WALL OF FIRE 55/138,
     * DISMISSAL 61/ABJURE 108, GAZE REFLECTION 7/MINOR SPELL TURNING 49). */
    {
        const uiart_sprite *icons[139];
        int id, n = 0, unique = 0, i;
        for (id = 1; id <= 138; id++) {
            sp = uiart_get(&art, UIART_ICON, 21000 + id - 1);
            assert(sp && sp->ok);
            assert(sp->bm.w >= 15 && sp->bm.w <= 16);
            assert(sp->bm.h >= 15 && sp->bm.h <= 16);
            icons[id] = sp;
            n++;
        }
        for (id = 1; id <= 138; id++) {
            int j, dup = 0;
            for (j = 1; j < id; j++)
                if (icons[j]->bm.w == icons[id]->bm.w &&
                    icons[j]->bm.h == icons[id]->bm.h &&
                    memcmp(icons[j]->bm.px, icons[id]->bm.px, 256) == 0)
                    dup = 1;
            if (!dup)
                unique++;
        }
        printf("test_uiart: %d spell icons ICON 21000..21137, %d distinct\n",
               n, unique);
        assert(icons[83]->bm.w == 15 && icons[83]->bm.h == 15);
        assert(unique == 131);
        for (i = 139; i <= 172; i++)
            assert(uiart_get(&art, UIART_ICON, 21000 + i - 1) == NULL);

        /* psionics 139..172 map to the rune plates ICON 3000..3033 */
        for (i = 0; i < 34; i++) {
            sp = uiart_get(&art, UIART_ICON, 3000 + i);
            assert(sp && sp->ok);
            assert(sp->bm.w == 16 && sp->bm.h == 16);
            icons[i] = sp;
        }
        unique = 0;
        for (i = 0; i < 34; i++) {
            int j, dup = 0;
            for (j = 0; j < i; j++)
                if (icons[j]->bm.px && icons[i]->bm.px &&
                    memcmp(icons[j]->bm.px, icons[i]->bm.px, 256) == 0)
                    dup = 1;
            if (!dup)
                unique++;
        }
        printf("test_uiart: 34 psionic icons ICON 3000..3033, %d distinct\n",
               unique);
        assert(uiart_get(&art, UIART_ICON, 3034) == NULL);
        /* the rune plates after the psionic range are a separate set */
        assert(uiart_get(&art, UIART_ICON, 3044) != NULL);
    }

    /* unknown and out-of-range ids are misses, not garbage */
    assert(uiart_get(&art, UIART_BMP, 1) == NULL);
    assert(uiart_get(&art, UIART_ICON, -1) == NULL);
    assert(uiart_get(&art, UIART_ICON, 100000) == NULL);

    /* blitting writes the opaque pixels and skips the transparent index */
    {
        static uint8_t frame[320 * 200];
        ui u;
        ui_init(&u, frame, 320, 200, 320);
        ui_clear(&u, 0);
        sp = uiart_get(&art, UIART_BMP, 14000);
        assert(sp && sp->ok);
        uiart_blit(&u, &sp->bm, 4, 4, -1);
        assert(frame[4 * 320 + 4] == sp->bm.px[0]);
        /* clipped: a huge offset must not write outside the frame */
        uiart_blit(&u, &sp->bm, 319, 199, -1);
        ui_clear(&u, 0);
        uiart_blit(&u, &sp->bm, -1000, -1000, -1);
        assert(frame[0] == 0);
    }

    /* the combat hit art is a real animation: BMP 5014 has five blood-splat
     * frames, growing from the point of impact; the frame decoder reaches
     * every one, not just frame 0 */
    {
        const gff_chunk *chunk = gff_find(res, "BMP ", 5014);
        res_bitmap fr;
        assert(chunk);
        assert(res_bitmap_frame_count(res, chunk) == 5);
        assert(res_bitmap_decode_frame(res, chunk, 4, &fr, 0) == 0);
        assert(fr.w == 38 && fr.h == 31 && fr.px);
        assert(res_bitmap_decode_frame(res, chunk, 5, &fr, 0) != 0);
        assert(res_bitmap_decode_frame(res, chunk, -1, &fr, 0) != 0);
        sp = uiart_get(&art, UIART_BMP, 5014);
        assert(sp && sp->ok && sp->frames == 5);
        printf("test_uiart: hit art BMP 5014 frame 4 = %dx%d\n", fr.w, fr.h);
    }

    engine_arena_destroy(arena);
    printf("test_uiart: ok\n");
    return 0;
}
