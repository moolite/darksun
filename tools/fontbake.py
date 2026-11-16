#!/usr/bin/env python3
"""fontbake.py — bake a fixed-cell BDF bitmap font into a C table.

Usage: fontbake.py FONT.bdf NAME OUT.c [SPACING]

The engine's UI font format (engine/font.h) is the RESOURCE.GFF `FONT`
layout: u16 glyph count, u16 cell height, 2 reserved u16, a 256-byte character
map, 256 u16 glyph offsets, then glyphs of `width, leading, width*height
pixel indices` where 0xFE is ink and 0x00 is transparent. Baking a BDF into
that layout means the baked fonts go through exactly the same measure, draw,
scale and outline path as the game's own font.

Anvil and Bitty come from DamienG's ZX Origins collection
(https://damieng.com/zx-origins) and are used here under its game-use terms.
"""
import sys

CELL = 8  # both typefaces are 8x8 cell fonts


def parse_bdf(path):
    glyphs, ascent, in_bitmap, cur = {}, None, False, None
    for raw in open(path, 'r', errors='replace'):
        line = raw.strip()
        if line.startswith('FONT_ASCENT'):
            ascent = int(line.split()[1])
        elif line.startswith('STARTCHAR'):
            cur, in_bitmap = {'rows': [], 'enc': None, 'bbx': None}, False
        elif line.startswith('ENCODING') and cur is not None:
            cur['enc'] = int(line.split()[1])
        elif line.startswith('BBX') and cur is not None:
            _, w, h, xo, yo = line.split()
            cur['bbx'] = (int(w), int(h), int(xo), int(yo))
        elif line == 'BITMAP':
            in_bitmap = True
        elif line == 'ENDCHAR':
            if cur and cur['enc'] is not None:
                glyphs[cur['enc']] = cur
            cur, in_bitmap = None, False
        elif in_bitmap and cur is not None:
            cur['rows'].append(int(line, 16))
    if ascent is None:
        raise SystemExit('fontbake: BDF has no FONT_ASCENT')
    return glyphs, ascent


def cell_of(g, ascent):
    """Compose a glyph into an 8x8 cell, row 0 = top."""
    cell = [[0] * CELL for _ in range(CELL)]
    if not g or not g['bbx']:
        return cell
    bw, bh, xo, yo = g['bbx']
    for r, bits in enumerate(g['rows']):
        row = ascent - 1 - (yo + bh - 1 - r)
        if not 0 <= row < CELL:
            continue
        for c in range(bw):
            if bits & (0x80 >> c):
                col = xo + c
                if 0 <= col < CELL:
                    cell[row][col] = 1
    return cell


def main(bdf, name, out, spacing):
    glyphs, ascent = parse_bdf(bdf)
    blob = bytearray()
    blob += (256).to_bytes(2, 'little')      # glyph count
    blob += CELL.to_bytes(2, 'little')       # cell height
    blob += b'\0\0\0\0'                       # reserved
    blob += bytes(range(256))                 # identity character map
    offsets = []
    body = bytearray()
    for enc in range(256):
        cell = cell_of(glyphs.get(enc), ascent)
        cols = [c for c in range(CELL) if any(cell[r][c] for r in range(CELL))]
        if cols:
            lo, hi = cols[0], cols[-1]
            w = min(CELL, hi - lo + 1 + spacing)
        else:
            lo, w = 0, 3                      # blank glyph (space)
        offsets.append(8 + 256 + 512 + len(body))
        body += bytes([w, 0])
        for r in range(CELL):
            for c in range(w):
                bit = c + lo
                body.append(0xFE if 0 <= bit < CELL and cell[r][bit] else 0x00)
    for off in offsets:
        blob += off.to_bytes(2, 'little')
    blob += body

    with open(out, 'w') as f:
        f.write('/* %s — 8x8 bitmap font baked from its BDF by tools/fontbake.py.\n'
                ' *\n'
                " * Typeface: %s, from DamienG's ZX Origins collection\n"
                ' * (https://damieng.com/zx-origins), used under its game-use terms:\n'
                ' * credit the author if the game has a credits section.\n'
                ' *\n'
                ' * Generated file — edit the BDF or the baker, not this.\n'
                ' */\n' % (name, name))
        f.write('#include "engine/fonts.h"\n\n')
        f.write('const uint8_t dsun_font_%s[] = {\n' % name)
        for i in range(0, len(blob), 16):
            f.write('    ' + ', '.join('0x%02x' % b for b in blob[i:i + 16]) + ',\n')
        f.write('};\n\n')
        f.write('const size_t dsun_font_%s_len = sizeof(dsun_font_%s);\n'
                % (name, name))
    print('%s: %d glyphs, 8x8 cell, %d bytes' % (name, 256, len(blob)))


if __name__ == '__main__':
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)
    main(sys.argv[1], sys.argv[2], sys.argv[3],
         int(sys.argv[4]) if len(sys.argv) > 4 else 1)
