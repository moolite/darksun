#!/usr/bin/env python3
"""crop.py IN OUT X Y W H [SCALE] - crop/zoom a PNG (needs PIL from the devShell)."""
import sys
from PIL import Image
if len(sys.argv) < 7:
    sys.exit("usage: crop.py IN OUT X Y W H [SCALE]")
_, src, dst, x, y, w, h = sys.argv[:7]
x, y, w, h = int(x), int(y), int(w), int(h)
s = float(sys.argv[7]) if len(sys.argv) > 7 else 1.0
im = Image.open(src)
c = im.crop((x, y, x + w, y + h))
if s != 1.0:
    c = c.resize((int(w * s), int(h * s)), Image.NEAREST)
c.save(dst)
print(dst, c.size)
