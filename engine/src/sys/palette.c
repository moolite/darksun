/* palette.c */
#include "engine/platform.h"

void engine_palette_from_dac6(engine_palette *out, const uint8_t *dac6)
{
    int i;
    for (i = 0; i < 256; i++) {
        out->r[i] = (uint8_t)(dac6[i * 3 + 0] << 2);
        out->g[i] = (uint8_t)(dac6[i * 3 + 1] << 2);
        out->b[i] = (uint8_t)(dac6[i * 3 + 2] << 2);
    }
}
