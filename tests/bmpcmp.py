#!/usr/bin/env python3
"""bmpcmp.py — compare two BMPs by RGB pixel (24/32-bit, BI_RGB/BI_BITFIELDS).

Used by run_gpu_parity.sh. Exits 0 when every pixel matches, 1 otherwise.
"""
import struct
import sys


def mask_shift(mask):
    if mask == 0:
        return 0
    shift = 0
    while not (mask & 1):
        mask >>= 1
        shift += 1
    return shift


def load(path):
    with open(path, "rb") as f:
        d = f.read()
    if len(d) < 54 or d[:2] != b"BM":
        raise ValueError("%s: not a BMP" % path)
    pixel_offset = struct.unpack_from("<I", d, 10)[0]
    header_size = struct.unpack_from("<I", d, 14)[0]
    width, height, planes, bpp, compression = struct.unpack_from(
        "<iiHHI", d, 18)
    if planes != 1 or bpp not in (24, 32):
        raise ValueError("%s: unsupported BMP (%d bpp, %d planes)"
                         % (path, bpp, planes))
    if compression not in (0, 3):
        raise ValueError("%s: unsupported compression %d"
                         % (path, compression))
    if compression == 3:
        masks = struct.unpack_from("<III", d, 54)
    elif bpp == 24:
        masks = (0x00FF0000, 0x0000FF00, 0x000000FF)
    else:
        masks = (0x00FF0000, 0x0000FF00, 0x000000FF)
    shifts = [mask_shift(m) for m in masks]
    row_size = ((width * bpp // 8) + 3) // 4 * 4
    stride = bpp // 8
    top_down = height < 0
    height = abs(height)
    out = bytearray(width * height * 3)
    for y in range(height):
        src_y = y if top_down else height - 1 - y
        row = pixel_offset + src_y * row_size
        for x in range(width):
            base = row + x * stride
            if stride == 4:
                value = struct.unpack_from("<I", d, base)[0]
            else:
                value = (d[base] | (d[base + 1] << 8) | (d[base + 2] << 16))
            r = (value & masks[0]) >> shifts[0]
            g = (value & masks[1]) >> shifts[1]
            b = (value & masks[2]) >> shifts[2]
            at = (y * width + x) * 3
            out[at] = r
            out[at + 1] = g
            out[at + 2] = b
    return width, height, out


def main(argv):
    if len(argv) != 3:
        sys.exit("usage: bmpcmp.py A.bmp B.bmp")
    wa, ha, a = load(argv[1])
    wb, hb, b = load(argv[2])
    if (wa, ha) != (wb, hb):
        sys.exit("bmpcmp: size mismatch: %dx%d vs %dx%d"
                 % (wa, ha, wb, hb))
    bad = 0
    first = None
    for i in range(0, len(a), 3):
        if a[i:i + 3] != b[i:i + 3]:
            bad += 1
            if first is None:
                first = (i // 3) % wa, (i // 3) // wa
    if bad:
        x, y = first
        i = (y * wa + x) * 3
        sys.exit("bmpcmp: %d/%d pixels differ, first at (%d,%d): "
                 "%d,%d,%d vs %d,%d,%d"
                 % (bad, wa * ha, x, y, a[i], a[i + 1], a[i + 2],
                    b[i], b[i + 1], b[i + 2]))
    print("bmpcmp: OK (%dx%d, %d pixels)" % (wa, ha, wa * ha))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
