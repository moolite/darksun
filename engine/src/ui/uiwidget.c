/* engine/src/ui/uiwidget.c — decode RESOURCE.GFF WIND/EBOX records. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/uiwidget.h"

#include <string.h>

static uint16_t rd16(const uint8_t *b)
{
    return (uint16_t)((uint16_t)b[0] | ((uint16_t)b[1] << 8));
}

/* Common shape: a chunk whose payload starts with the 12-byte GFF prefix
 * (kind, length, id) followed by the record fields at fixed offsets. */
static int decode(gff_file *res, const char *kind, int32_t id, uiwidget *out)
{
    const gff_chunk *c;
    const uint8_t *b;
    if (!res || !out)
        return -1;
    if (gff_index_chunks(res) < 0)
        return -1;
    c = gff_find(res, kind, id);
    /* WIND records carry their extents at +190, EBOX records at +34 — the
     * two kinds are different lengths (411 bytes vs 168 in the shipped data),
     * so the minimum is per kind. */
    if (!c || c->length < (memcmp(kind, "WIND", 4) == 0 ? 194u : 60u))
        return -1;
    b = gff_file_bytes(res) + c->location;
    memset(out, 0, sizeof(*out));
    out->id = c->id;
    if (memcmp(kind, "WIND", 4) == 0) {
        out->w = rd16(b + 190);
        out->h = rd16(b + 192);
        out->box = rd16(b + 24);
    } else {
        out->w = rd16(b + 34);
        out->h = rd16(b + 36);
        out->art = rd16(b + 58);
    }
    return 0;
}

int uiwidget_wind(gff_file *res, int32_t id, uiwidget *out)
{
    return decode(res, "WIND", id, out);
}

int uiwidget_ebox(gff_file *res, int32_t id, uiwidget *out)
{
    return decode(res, "EBOX", id, out);
}
