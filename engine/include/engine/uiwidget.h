/* engine/uiwidget.h — interface widget records from RESOURCE.GFF.
 *
 * The game's windows are not hardcoded art: a `WIND` record describes a window
 * (its extents and the `EBOX` text box inside it), an `EBOX` record describes
 * a text box (extents plus the `BMP` art that draws it), and the art itself is
 * an ordinary bitmap chunk. Two field positions are confirmed against the
 * shipped data and the captured screens:
 *
 *   WIND  +190 u16 width, +192 u16 height, +24 u16 text box (EBOX id, 0 none)
 *   EBOX  +34 u16 width, +36 u16 height, +58 u16 art (BMP id, 0 none)
 *
 * Verified chain for the dialogue band: WIND 3007 (318x58) -> EBOX 4500
 * (239x46) -> BMP 4002 (243x47, the stone text box). The remaining fields of
 * these records (including the table at +264) are not decoded yet, so this
 * yields geometry and art ids only — not element positions inside a window.
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#ifndef ENGINE_UIWIDGET_H
#define ENGINE_UIWIDGET_H

#include <stdint.h>

#include "engine/gff.h"

typedef struct uiwidget {
    int32_t id;
    int w, h;   /* extents from the record */
    int32_t box;  /* WIND: the EBOX id it contains (0 = none) */
    int32_t art;  /* EBOX: the BMP id that draws it (0 = none) */
} uiwidget;

/* Decode one `WIND` record. Returns 0 on success, -1 when absent/short. */
int uiwidget_wind(gff_file *res, int32_t id, uiwidget *out);

/* Decode one `EBOX` record. Returns 0 on success, -1 when absent/short. */
int uiwidget_ebox(gff_file *res, int32_t id, uiwidget *out);

#endif
