#!/usr/bin/env python3
"""render_region.py — python reference for dsrender (M2 golden test).
Usage: render_region.py REGION.GFF RESOURCE.GFF [vtx vty] OUT.ppm
Implements the DS1 TILE RLE codec (per OpenDS image-extract, round-trip
proven): bottom-up rows, spans {startx, flags, unused, clen, codes},
even code = literals (code/2+1), odd = repeat (code/2+1)."""
import struct, sys

def decode_tile(seg):
    W = H = 16
    px = bytearray(W*H)
    p, rows = 14, 0
    while p < len(seg) and rows < H:
        rn = seg[p]; p += 1
        if rn == 0xFF: break
        if rn >= H: return None
        ir = H - rn - 1
        while True:
            if p + 4 > len(seg): return None
            if p + 4 + seg[p+3] > len(seg): return None
            sx, flags, _unk, clen = seg[p], seg[p+1], seg[p+2], seg[p+3]
            p += 4
            if flags & 1: sx += 256
            i = 0
            while i < clen:
                code = seg[p+i]; i += 1
                run = code // 2 + 1
                if code % 2 == 0:
                    for _ in range(run):
                        if i >= clen: return None
                        if sx < W: px[ir*W+sx] = seg[p+i]
                        i += 1; sx += 1
                else:
                    if i >= clen: return None
                    rep = seg[p+i]; i += 1
                    for _ in range(run):
                        if sx < W: px[ir*W+sx] = rep
                        sx += 1
            p += clen
            if flags & 0x80: break
        rows += 1
    return px

def main():
    rgn_p, res_p, out = sys.argv[1], sys.argv[2], sys.argv[5] if len(sys.argv) > 5 else sys.argv[4]
    vx = int(sys.argv[3]) if len(sys.argv) > 4 else 0
    vy = int(sys.argv[4]) if len(sys.argv) > 4 else 0
    rgn = open(rgn_p, 'rb').read()
    res = open(res_p, 'rb').read()
    stoff, stsize = struct.unpack_from('<II', rgn, 12)
    t, size, nf = struct.unpack_from('<IIH', rgn, stoff)
    o = stoff + 10
    fields = {}
    for _ in range(nf):
        lbl = rgn[o:o+4].decode('latin1'); o += 4
        typ, cnt, off, fsz = struct.unpack_from('<IIII', rgn, o); o += 16
        fields[lbl] = (off, fsz)
    doff, dsz = fields['GFFI']
    count, base = struct.unpack_from('<II', rgn, doff)
    entries = []
    for i in range(count - 1):
        s_, oo = struct.unpack_from('<II', rgn, doff + 8 + i*8)
        entries.append((oo, s_))
    roff = fields['RMAP'][0]
    pal = res[0x3408ec:0x3408ec+768]
    W, H, T = 320, 200, 16
    frame = bytearray(W*H)
    for ty in range((H + T - 1)//T):
        for tx in range((W + T - 1)//T):
            mx, my = vx+tx, vy+ty
            if mx >= 112 or my >= 112: continue
            rec = rgn[roff + my*112 + mx]
            if rec >= len(entries): continue
            oo, ss = entries[rec]
            px = decode_tile(rgn[oo:oo+ss])
            if px is None: continue
            for j in range(T):
                dy = ty*T+j
                if dy >= H: break
                for i in range(T):
                    dx = tx*T+i
                    if dx >= W: break
                    frame[dy*W+dx] = px[j*T+i]
    with open(out, 'wb') as f:
        f.write(f'P6\n{W} {H}\n255\n'.encode())
        for i in frame:
            f.write(bytes((pal[i*3]<<2, pal[i*3+1]<<2, pal[i*3+2]<<2)))

main()
