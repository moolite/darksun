#!/usr/bin/env python3
"""render_region.py — python reference for dsrender (golden test).
Usage: render_region.py REGION.GFF RESOURCE.GFF GPLDATA.GFF [vtx vty] [pal_id] OUT.ppm
Layers: RMAP floors (TILE heap) + GMAP walls (WALL[region*100+w-1] in
GPLDATA), DS1 RLE codec, CPAL palette (default 300). Byte-parity target
with tools/dsrender.c."""
import struct, sys, re, os

def toc_chunks(b):
    toff, tlen = struct.unpack_from('<II', b, 12)
    types_off = struct.unpack_from('<I', b, toff)[0]
    nt = struct.unpack_from('<H', b, toff + types_off)[0]
    c = toff + types_off + 2
    out, gffi, segtypes = {}, {}, []
    for _ in range(nt):
        kind = b[c:c+4].decode('latin1')
        raw = struct.unpack_from('<I', b, c+4)[0]
        c += 8
        cnt = raw & 0x7fffffff
        if raw & 0x80000000:
            _sc, sid, ne = struct.unpack_from('<iiI', b, c)
            c += 12
            runs = [struct.unpack_from('<ii', b, c+e*8) for e in range(ne)]
            c += ne*8
            segtypes.append((kind, sid, runs))
            continue
        ids = [struct.unpack_from('<i', b, c+e*12)[0] for e in range(cnt)]
        locs = [struct.unpack_from('<I', b, c+e*12+4)[0] for e in range(cnt)]
        lens = [struct.unpack_from('<I', b, c+e*12+8)[0] for e in range(cnt)]
        d = out.setdefault(kind, {})
        for k in range(cnt):
            d[ids[k]] = (locs[k], lens[k])
        if kind == 'GFFI':
            for k in range(cnt):
                gffi[ids[k]] = (locs[k], lens[k])
        c += cnt*12
    chunks_sorted = sorted(gffi.items())
    if not chunks_sorted:
        chunks_sorted = sorted(out.get('GFFI', {}).items())
    for kind, sid, runs in segtypes:
        if sid >= len(chunks_sorted):
            continue
        tstart = chunks_sorted[sid][1][0]
        ecnt = struct.unpack_from('<I', b, tstart)[0]
        idx = 0
        d = out.setdefault(kind, {})
        for fid, nch in runs:
            if nch <= 0:
                continue
            for k in range(nch):
                loc, ln = struct.unpack_from('<II', b, tstart+4+(idx+k)*8)
                d[fid+k] = (loc, ln)
            idx += nch
    return out

def decode_tile(seg):
    fc = struct.unpack_from('<H', seg, 4)[0]
    if fc == 0:
        return None, 0, 0
    foff = struct.unpack_from('<I', seg, 6)[0]
    W, H = struct.unpack_from('<HH', seg, foff)
    px = bytearray(W*H)
    p, rows = foff + 4, 0
    while p + 6 <= len(seg) and rows < H:
        rn = seg[p]; p += 1
        if rn == 0xFF:
            break
        if rn >= H:
            return None, W, H
        ir = H - rn - 1
        while True:
            if p + 4 + seg[p+3] > len(seg):
                return None, W, H
            sx, flags, _unk, clen = seg[p], seg[p+1], seg[p+2], seg[p+3]
            p += 4
            if flags & 1:
                sx += 256
            i = 0
            while i < clen:
                code = seg[p+i]; i += 1
                run = code // 2 + 1
                if code % 2 == 0:
                    for _ in range(run):
                        if i >= clen:
                            return None, W, H
                        if sx < W:
                            px[ir*W+sx] = seg[p+i]
                        i += 1; sx += 1
                else:
                    if i >= clen:
                        return None, W, H
                    rep = seg[p+i]; i += 1
                    for _ in range(run):
                        if sx < W:
                            px[ir*W+sx] = rep
                        sx += 1
            p += clen
            if flags & 0x80:
                break
        rows += 1
    return px, W, H

def main():
    rgn_p, res_p, gpl_p = sys.argv[1], sys.argv[2], sys.argv[3]
    vx = int(sys.argv[4]) if len(sys.argv) > 5 else 0
    vy = int(sys.argv[5]) if len(sys.argv) > 5 else 0
    pal_id = int(sys.argv[6]) if len(sys.argv) > 7 else 300
    out = sys.argv[7] if len(sys.argv) > 7 else sys.argv[6]
    rgn = open(rgn_p, 'rb').read()
    res = open(res_p, 'rb').read()
    gpl = open(gpl_p, 'rb').read()
    chunks = toc_chunks(rgn)
    stoff, stsize = struct.unpack_from('<II', rgn, 12)
    _t, _size, nf = struct.unpack_from('<IIH', rgn, stoff)
    o = stoff + 10
    for _ in range(nf):
        lbl = rgn[o:o+4].decode('latin1'); o += 20
    gffi_loc = toc_chunks(rgn)['GFFI'][0][0]
    count, base = struct.unpack_from('<II', rgn, gffi_loc)
    entries = []
    for i in range(count - 1):
        s_, oo = struct.unpack_from('<II', rgn, gffi_loc + 8 + i*8)
        entries.append((oo, s_))
    tchunks = toc_chunks(rgn)
    roff = list(tchunks['RMAP'].values())[0][0]
    gmap_values = list(tchunks.get('GMAP', {}).values())
    po, pl = toc_chunks(res)['CPAL'][pal_id]
    pal = res[po:po+768]
    W, H, T = 320, 200, 16
    frame = bytearray(W*H)
    rn = int(re.search(r'RGN([0-9A-Fa-f]+)', os.path.basename(rgn_p)).group(1), 16)
    # floors
    for ty in range((H + T - 1)//T):
        for tx in range((W + T - 1)//T):
            mx, my = vx+tx, vy+ty
            if mx >= 112 or my >= 112:
                continue
            rec = rgn[roff + my*112 + mx]
            if rec >= len(entries):
                continue
            oo, ss = entries[rec]
            px, fw, fh = decode_tile(rgn[oo:oo+ss])
            if px is None:
                continue
            for j in range(min(fh, H - ty*T)):
                for i in range(min(fw, W - tx*T)):
                    frame[(ty*T+j)*W + tx*T+i] = px[j*fw+i]
    # walls
    if gmap_values:
        goff = gmap_values[0][0]
        for ty in range((H + T - 1)//T):
            for tx in range((W + T - 1)//T):
                mx, my = vx+tx, vy+ty
                if mx >= 112 or my >= 112:
                    continue
                gv = rgn[goff + my*112 + mx]
                w_ = gv & 0x1F
                if w_ == 0:
                    continue
                wid = rn*100 + w_ - 1
                wc = toc_chunks(gpl).get('WALL', {}).get(wid)
                if wc is None:
                    continue
                lo, ll = wc
                px, fw, fh = decode_tile(gpl[lo:lo+ll])
                if px is None:
                    continue
                sx, sy = tx*T + 8 - fw//2, ty*T + T - fh
                for j in range(fh):
                    dy = sy+j
                    if dy < 0 or dy >= H:
                        continue
                    for i in range(fw):
                        dx = sx+i
                        if dx < 0 or dx >= W:
                            continue
                        v = px[j*fw+i]
                        if v:
                            frame[dy*W+dx] = v
    with open(out, 'wb') as f:
        f.write(f'P6\n{W} {H}\n255\n'.encode())
        for i in frame:
            f.write(bytes((pal[i*3]<<2, pal[i*3+1]<<2, pal[i*3+2]<<2)))

main()
