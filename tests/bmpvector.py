#!/usr/bin/env python3
"""bmpvector.py — check the hybrid vector-text inventory render.

Compares the inventory screenshot drawn with the vector font against the one
drawn with the bitmap font (DSUN_GPU_BITMAP_TEXT=1):

  * the two renders differ (the vector path really is active),
  * the member name (canvas 271,11 35x9) has dark ink in both runs. The game
    font draws the name in its 0x14 shade tone; the vector path reproduces
    the contrast as a ring outline in layer.text_shade, so its absence is a
    visible regression on the light chrome,
  * the detail line (canvas 158,37 94x9) has light ink in both runs.

The canvas rects come from apps/dsun/inventory.c. Used by run_gpu_text.sh.
"""
import struct
import sys

CANVAS_W = 384  # the widescreen shell canvas (apps/dsun/ui_canvas.h)
MEMBER = (271, 11, 35, 9)  # matching apps/dsun/inventory.c inv_title row
DETAIL = (158, 37, 94, 9)  # inv_detail name line


def load(path):
    with open(path, "rb") as f:
        d = f.read()
    if len(d) < 54 or d[:2] != b"BM":
        raise ValueError("%s: not a BMP" % path)
    off = struct.unpack_from("<I", d, 10)[0]
    width, height, planes, bpp, compression = struct.unpack_from(
        "<iiHHI", d, 18)
    if planes != 1 or bpp not in (24, 32) or compression not in (0, 3):
        raise ValueError("%s: unsupported BMP (%d bpp, %d)" % (path, bpp,
                                                              compression))
    top_down = height < 0
    height = abs(height)
    stride = ((width * bpp + 31) // 32) * 4
    bppb = bpp // 8
    if compression == 3:
        masks = struct.unpack_from("<III", d, 54)
    else:
        masks = (0x00FF0000, 0x0000FF00, 0x000000FF)

    def shift(mask):
        s = 0
        while mask and not (mask & 1):
            mask >>= 1
            s += 1
        return s

    shr = [shift(m) for m in masks]
    bit = [m.bit_length() for m in masks]

    def px(x, y):
        row = y if top_down else height - 1 - y
        i = off + row * stride + x * bppb
        v = int.from_bytes(d[i:i + bppb], "little")
        out = []
        for k in range(3):
            c = (v & masks[k]) >> shr[k]
            if bit[k] and bit[k] < 8:
                c = c * 255 // ((1 << bit[k]) - 1)
            out.append(c)
        return out[2], out[1], out[0]  # RGB, BMP is BGR

    return width, height, px


def luma(rgb):
    r, g, b = rgb
    return (299 * r + 587 * g + 114 * b) // 1000


def region(px, scale, rect, lo=None, hi=None):
    x0, y0, w, h = rect
    n = 0
    for y in range(y0 * scale, (y0 + h) * scale):
        for x in range(x0 * scale, (x0 + w) * scale):
            v = luma(px(x, y))
            if (lo is None or v >= lo) and (hi is None or v < hi):
                n += 1
    return n


def main(argv):
    if len(argv) != 3:
        print("usage: bmpvector.py VECTOR.bmp BITMAP.bmp")
        return 2
    vw, vh, vpx = load(argv[1])
    bw, bh, bpx = load(argv[2])
    if (vw, vh) != (bw, bh):
        print("bmpvector: FAIL (size %dx%d vs %dx%d)" % (vw, vh, bw, bh))
        return 1
    if vw % CANVAS_W != 0:
        print("bmpvector: FAIL (width %d is not %d x scale)" % (vw, CANVAS_W))
        return 1
    scale = vw // CANVAS_W
    if scale < 2:
        print("bmpvector: SKIP (scale %d, vector text needs >= 2)" % scale)
        return 77

    diff = 0
    for y in range(vh):
        for x in range(vw):
            if vpx(x, y) != bpx(x, y):
                diff += 1
    min_diff = 200 * scale * scale
    if diff < min_diff:
        print("bmpvector: FAIL (vector and bitmap renders differ in only %d "
              "pixels, expected >= %d)" % (diff, min_diff))
        return 1

    v_member = region(vpx, scale, MEMBER, hi=80)
    b_member = region(bpx, scale, MEMBER, hi=80)
    if b_member < 20 or v_member < 20:
        print("bmpvector: FAIL (member name ink: vector %d, bitmap %d, "
              "expected >= 20; missing outline or text)" %
              (v_member, b_member))
        return 1

    v_detail = region(vpx, scale, DETAIL, lo=80, hi=220)
    b_detail = region(bpx, scale, DETAIL, lo=80, hi=220)
    if b_detail < 150 or v_detail < 150:
        print("bmpvector: FAIL (detail line ink: vector %d, bitmap %d, "
              "expected >= 150)" % (v_detail, b_detail))
        return 1

    print("bmpvector: OK (scale %d, %d pixels differ, member ink %d/%d, "
          "detail ink %d/%d)" % (scale, diff, v_member, b_member, v_detail,
                                 b_detail))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
