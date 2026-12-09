/* engine/fonts.h — baked UI typefaces, compiled into the engine.
 *
 * The interface is drawn with two 8x8 bitmap typefaces from DamienG's
 * ZX Origins collection (https://damieng.com/zx-origins), baked into the
 * engine's own font layout by tools/fontbake.py:
 *
 *   Anvil — blocky, heavy letterforms, for headings and large labels.
 *   Bitty — smaller letterforms in the same cell, for body text.
 *
 * Both are plain gpl_font blobs: bind them with gpl_font_bind() and they go
 * through the same measure/draw/scale/outline path as the game's own
 * RESOURCE.GFF FONT. The data is generated — edit the BDF or the baker.
 *
 * Licence: the ZX Origins fonts may be used in a game (commercial or not);
 * credit "Anvil/Bitty font by DamienG https://damieng.com/zx-origins" if the
 * project has a credits section. They must not be re-hosted as font files.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_FONTS_H
#define ENGINE_FONTS_H

#include <stddef.h>
#include <stdint.h>

extern const uint8_t dsun_font_anvil[];
extern const size_t dsun_font_anvil_len;

extern const uint8_t dsun_font_bitty[];
extern const size_t dsun_font_bitty_len;

#endif
