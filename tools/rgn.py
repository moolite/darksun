#!/usr/bin/env python3
"""rgn.py — DarkSun region (RGN*.GFF) layout dumper.

Usage:
  rgn.py FILE              # block layout + ETAB stats
  rgn.py FILE N            # render heap record N as ASCII
  rgn.py FILE map          # render RMAP (112x112, char = heap index)
"""
import struct, sys, collections

def u32(b, o): return struct.unpack_from('<I', b, o)[0]

def layout(path):
    b = open(path, 'rb').read()
    stoff, stsize = u32(b, 0x0C), u32(b, 0x10)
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

def heap(b, F):
    _, _, _, goff, gsz = F['GFFI']
    d = b[goff:goff+gsz]
    return [struct.unpack_from('<II', d, 8 + i*8) for i in range((len(d)-8)//8)]

def dump(path):
    b, F = layout(path)
    recs = heap(b, F)
    print(f'  heap: entries={len(recs)} end={recs[-1][1]+recs[-1][0]:#x}')
    _, _, _, roff, rsz = F['RMAP']
    print(f'  RMAP: {rsz} bytes (112x112) head {b[roff:roff+16].hex()}')
    _, _, _, gof2, gsz2 = F['GMAP']
    print(f'  GMAP: {gsz2} bytes head {b[gof2:gof2+16].hex()}')
    _, _, _, eoff, esz = F['ETAB']
    etab = b[eoff:eoff+esz]
    n = esz // 8
    ops = collections.Counter(etab[i*8+5] for i in range(n))
    print(f'  ETAB: {n} records, opcodes: {dict(sorted(ops.items()))}')

CHARS = ' .:-=+*#%@'

def render_record(b, recs, idx):
    s, o = recs[idx]
    seg = b[o:o+s]
    p = 14
    print(f'record {idx}: off={o:#x} size={s}')
    while p + 5 <= s and seg[p+2] == 0x80 and seg[p+3] == 0x10:
        A = seg[p+4]; param = seg[p+5]
        px = seg[p+6:p+5+A]
        print(f'  {seg[p] | seg[p+1]<<8:2d} param={param:02x} w={A-1:2d} |' +
              ''.join(CHARS[min(9, (v - 0x40) * 10 // 0xb0)] for v in px))
        p += 5 + A

def render_map(b, F):
    _, _, _, off, _ = F['RMAP']
    chars = '0123456789abcdefghijklmnopqrstuvwxyz'
    for y in range(112):
        print(''.join(chars[b[off + y*112 + x] % 36] if b[off + y*112 + x] else ' '
                      for x in range(112)))

if __name__ == '__main__':
    a = sys.argv[1]
    if len(sys.argv) > 2 and sys.argv[2] == 'map':
        b, F = layout(a); render_map(b, F)
    elif len(sys.argv) > 2:
        b, F = layout(a); render_record(b, heap(b, F), int(sys.argv[2]))
    else:
        dump(a)
