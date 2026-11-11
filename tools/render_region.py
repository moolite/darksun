#!/usr/bin/env python3
"""render_region.py — python reference for dsrender (golden test).
Usage:
  render_region.py REGION.GFF RESOURCE.GFF GPLDATA.GFF SEGOBJEX.GFF \
      [vtx vty] [pal_id] [out.ppm]
Layers: RMAP floors (TILE heap), GMAP walls (WALL[region*100+w-1] in
GPLDATA), ETAB entities (OJFF anchor -> BMP sprite from SEGOBJEX).
Byte-parity target with tools/dsrender.c."""
import struct, sys, re, os

def toc_chunks(b):
    """Parse the GFF TOC into {kind: {id: (offset, length)}}."""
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
    """Decode frame 0 of a bitmap container (DS1 RLE, bottom-up rows)."""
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
    rgn_p, res_p, gpl_p, obj_p = sys.argv[1:5]
    vx = int(sys.argv[5]) if len(sys.argv) > 6 else 0
    vy = int(sys.argv[6]) if len(sys.argv) > 7 else 0
    pal_id = int(sys.argv[7]) if len(sys.argv) > 8 else 300
    out = sys.argv[8] if len(sys.argv) > 8 else sys.argv[7]
    rgn = open(rgn_p, 'rb').read()
    res = open(res_p, 'rb').read()
    gpl = open(gpl_p, 'rb').read()
    obj = open(obj_p, 'rb').read()
    rchunks = toc_chunks(rgn)
    ochunks = toc_chunks(obj)
    rn = int(re.search(r'RGN([0-9A-Fa-f]+)', os.path.basename(rgn_p)).group(1), 16)

    roff = list(rchunks['RMAP'].values())[0][0]
    gmaps = list(rchunks.get('GMAP', {}).values())
    goff = gmaps[0][0] if gmaps else None
    etabs = list(rchunks.get('ETAB', {}).values())
    etab_loc, etab_len = etabs[0] if etabs else (None, 0)
    heap_loc = list(rchunks['GFFI'].values())[0][0]
    count, _base = struct.unpack_from('<II', rgn, heap_loc)
    entries = []
    for i in range(count - 1):
        s_, oo = struct.unpack_from('<II', rgn, heap_loc + 8 + i*8)
        entries.append((oo, s_))
    po, _pl = toc_chunks(res)['CPAL'][pal_id]
    pal = res[po:po+768]

    W, H, T = 320, 200, 16
    frame = bytearray(W*H)

    # 1. floors
    for ty in range((H + T - 1)//T):
        for tx in range((W + T - 1)//T):
            mx, my = vx+tx, vy+ty
            if mx >= 128 or my >= 98:
                continue
            rec = rgn[roff + my*128 + mx]
            if rec >= len(entries):
                continue
            oo, ss = entries[rec]
            px, fw, fh = decode_tile(rgn[oo:oo+ss])
            if px is None:
                continue
            for j in range(min(fh, H - ty*T)):
                for i in range(min(fw, W - tx*T)):
                    frame[(ty*T+j)*W + tx*T+i] = px[j*fw+i]

    # 2. walls
    if goff is not None:
        for ty in range((H + T - 1)//T):
            for tx in range((W + T - 1)//T):
                mx, my = vx+tx, vy+ty
                if mx >= 128 or my >= 98:
                    continue
                gv = rgn[goff + my*128 + mx]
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

    # 3. ETAB entities: record -> |ojff_id| -> OJFF anchor -> BMP sprite
    if etab_loc is not None:
        n = etab_len // 8
        for k in range(n):
            ex, ey = struct.unpack_from('<hh', rgn, etab_loc + k*8)
            zoff = struct.unpack_from('<b', rgn, etab_loc + k*8 + 4)[0]
            mirrored = (rgn[etab_loc + k*8 + 5] & 0x80) != 0
            oid = struct.unpack_from('<h', rgn, etab_loc + k*8 + 6)[0]
            if oid < 0:
                oid = -oid
            oc = ochunks.get('OJFF', {}).get(oid)
            if oc is None or oc[1] < 0x0E:
                continue
            ol = oc[0]
            xoff, yoff = struct.unpack_from('<hh', obj, ol+2)
            bmp_id = struct.unpack_from('<H', obj, ol+12)[0]
            bc = ochunks.get('BMP ', {}).get(bmp_id)
            if bc is None:
                continue
            bl, bln = bc
            px, fw, fh = decode_tile(obj[bl:bl+bln])
            if px is None:
                continue
            sx, sy = ex - xoff - vx*T, ey - yoff - zoff - vy*T
            for j in range(fh):
                dy = sy+j
                if dy < 0 or dy >= H:
                    continue
                for i in range(fw):
                    dx = sx+i
                    if dx < 0 or dx >= W:
                        continue
                    v = px[j*fw + (fw-1-i if mirrored else i)]
                    if v:
                        frame[dy*W+dx] = v

    with open(out, 'wb') as f:
        f.write(f'P6\n{W} {H}\n255\n'.encode())
        for i in frame:
            f.write(bytes((pal[i*3]<<2, pal[i*3+1]<<2, pal[i*3+2]<<2)))

main()
