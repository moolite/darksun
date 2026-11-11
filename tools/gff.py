#!/usr/bin/env python3
"""gff.py — DarkSun GFFI v3.0 container inspector.

Usage:
  gff.py info FILE
  gff.py dump FILE          # parse struct table + data tree (best effort)
  gff.py hex FILE OFF [LEN] # raw hexdump
  gff.py scan DIR|FILE...   # header summary for many files
"""
import struct, sys, os, string

PRINTABLE = set(string.printable[:95])

def u32(b, o): return struct.unpack_from('<I', b, o)[0]
def u16(b, o): return struct.unpack_from('<H', b, o)[0]

def hexdump(b, off=0, length=None):
    length = len(b) - off if length is None else length
    for i in range(0, length, 16):
        row = b[off+i:off+i+16]
        hexs = ' '.join(f'{c:02x}' for c in row)
        asc = ''.join(chr(c) if c in PRINTABLE else '.' for c in row)
        print(f'{off+i:08x}  {hexs:<47}  {asc}')

def info(path):
    b = open(path, 'rb').read()
    magic, ver, hdrsz, stoff, stsize, x14, nstruct = struct.unpack_from('<4sIIIIII', b, 0)
    print(f'{path}')
    print(f'  size={len(b)} magic={magic} version={ver>>16}.{ver&0xffff} header={hdrsz}')
    print(f'  struct table: off={stoff:#x} size={stsize:#x} (ends {stoff+stsize:#x}, file {len(b):#x})')
    print(f'  0x14={x14} 0x18={nstruct}')
    return b, stoff, stsize

def parse_struct_table(b, stoff, stsize):
    """Best-effort: entries look like {type:u32, size:u32, nfields:u16,
    fields:[{label:char4, type:u32, offset:u32}...]}. Iterate until table end."""
    o, entries = stoff, []
    while o < stoff + stsize - 10:
        t, size = struct.unpack_from('<II', b, o)
        n = u16(b, o + 8)
        fields = []
        fo = o + 10
        ok = True
        for _ in range(n):
            if fo + 12 > stoff + stsize: ok = False; break
            lbl = b[fo:fo+4]
            ftype, foff = struct.unpack_from('<II', b, fo + 4)
            fields.append((lbl, ftype, foff)); fo += 12
        if not ok: break
        entries.append({'type': t, 'size': size, 'fields': fields, 'off': o})
        o = fo
    return entries, o

def dump(path):
    b, stoff, stsize = info(path)
    entries, end = parse_struct_table(b, stoff, stsize)
    print(f'  parsed {len(entries)} struct defs, consumed to {end:#x} (table ends {stoff+stsize:#x})')
    for e in entries:
        fl = ' '.join(f'{lbl.decode("latin1")!r}:t{t}@+{o}' for lbl, t, o in e['fields'])
        print(f'  struct type={e["type"]:#x} size={e["size"]:#x} off={e["off"]:#x} fields=[{fl}]')
    print('  payload (first 0x40):')
    hexdump(b, 0x1C, 0x40)

def scan(paths):
    print(f'{"file":<44} {"size":>10} {"stoff":>9} {"stsize":>8} {"x14":>5} {"nstr":>5}')
    for p in paths:
        if os.path.isdir(p):
            paths.extend(os.path.join(p, f) for f in sorted(os.listdir(p)))
            continue
        b = open(p, 'rb').read(0x20)
        if b[:4] != b'GFFI': continue
        _, ver, hs, so, ss, x14, ns = struct.unpack_from('<4sIIIIII', b, 0)
        print(f'{p:<44} {os.path.getsize(p):>10} {so:>8x} {ss:>7x} {x14:>5} {ns:>5}')

if __name__ == '__main__':
    cmd = sys.argv[1] if len(sys.argv) > 1 else 'scan'
    if cmd == 'info': info(sys.argv[2])
    elif cmd == 'dump': dump(sys.argv[2])
    elif cmd == 'hex': b = open(sys.argv[2], 'rb').read(); hexdump(b, int(sys.argv[3], 0), int(sys.argv[4], 0) if len(sys.argv) > 4 else None)
    elif cmd == 'scan': scan(sys.argv[2:])
    else: print(__doc__)
