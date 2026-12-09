/* palette.c — 6-bit VGA DAC values to 8-bit, the way the hardware/DOSBox
 * expands them: (v << 2) | (v >> 4). This matches res_dac8() and the
 * verified map-view behaviour (plain <<2 is two levels dark). */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/platform.h"

void engine_palette_from_dac6(engine_palette *out, const uint8_t *dac6)
{
    int i;
    for (i = 0; i < 256; i++) {
        uint8_t r = dac6[i * 3 + 0] & 0x3f;
        uint8_t g = dac6[i * 3 + 1] & 0x3f;
        uint8_t b = dac6[i * 3 + 2] & 0x3f;
        out->r[i] = (uint8_t)((r << 2) | (r >> 4));
        out->g[i] = (uint8_t)((g << 2) | (g >> 4));
        out->b[i] = (uint8_t)((b << 2) | (b >> 4));
    }
}
