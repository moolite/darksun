#!/usr/bin/env python3
"""rgn.py — DarkSun region (RGN*.GFF) layout dumper.

Usage: rgn.py FILE [record-index]
Decodes: GFFI directory -> record heap, RMAP/GMAP dims, ETAB event records.
Confirmed so far only for SL regions (WoTR layout differs slightly).
"""
import struct, sys, collections

def u32(b, o): return struct.unpack_from('<I', b, o)[0]

def layout(path):
    b = open(path, 'rb').read()
    stoff, stsize = u32(b, 0x0C), u32(b, 0x10)
    # root struct def: type, size, nfields u16
    t, size, nf = struct.unpack_from('<IIH', b, stoff)
    o = stoff + 10
    fields = []
    for _ in range(nf):
        lbl = b[o:o+4].decode('latin1'); o += 4
        ftype, cnt, off, fsz = struct.unpack_from('<IIII', b, o); o += 16
        fields.append((lbl, ftype, cnt, off, fsz))
    print(f'{path}: root type={t} size={size:#x}')
    for f in fields: print(f'  {f[0]:<5} type={f[1]} count={f[2]} off={f[3]:#x} size={f[4]:#x}')
    return b, {f[0]: f for f in fields}

def dump(path, rec_idx=None):
    b, F = layout(path)
    _, _, _, goff, gsz = F['GFFI']
    d = b[goff:goff+gsz]
    cnt, off0 = struct.unpack_from('<II', d, 0)
    recs = [struct.unpack_from('<II', d, 8 + i*8) for i in range((len(d)-8)//8)]
    print(f'  heap: count_field={cnt} entries={len(recs)} base={off0:#x} '
          f'end={recs[-1][1]+recs[-1][0]:#x} rec_size {min(r[0] for r in recs)}..{max(r[0] for r in recs)}')
    if rec_idx is not None:
        s, o = recs[rec_idx]
        seg = b[o:o+s]
        print(f'  record {rec_idx}: off={o:#x} size={s}')
        for i in range(0, min(0x60, s), 16):
            row = seg[i:i+16]
            print(f'    {o+i:06x}  ' + ' '.join(f'{c:02x}' for c in row) + '  ' +
                  ''.join(chr(c) if 32 <= c < 127 else '.' for c in row))
    _, _, _, roff, rsz = F['RMAP']
    print(f'  RMAP: {rsz} bytes ({rsz**0.5:.0f}x{rsz**0.5:.0f}?) head {b[roff:roff+16].hex()}')
    _, _, _, gof2, gsz2 = F['GMAP']
    print(f'  GMAP: {gsz2} bytes head {b[gof2:gof2+16].hex()}')
    _, _, _, eoff, esz = F['ETAB']
    etab = b[eoff:eoff+esz]
    n = esz // 8
    ops = collections.Counter(etab[i*8+5] for i in range(n))
    hi = collections.Counter(etab[i*8+7] for i in range(n))
    print(f'  ETAB: {n} records, opcodes: {dict(sorted(ops.items()))}')
    print(f'        ref hi-bytes: {hi.most_common(6)}')

if __name__ == '__main__':
    dump(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else None)
