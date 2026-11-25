#!/bin/sh
# run_gpu_smoke.sh — the forced SDL_GPU backend starts, renders and writes a
# screenshot. Skips (77) when no usable GPU backend exists on this machine.
#
# Usage: run_gpu_smoke.sh path/to/dsun
set -u

app="${1:?usage: run_gpu_smoke.sh path/to/dsun}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
base="${TMPDIR:-/tmp}/dsun-gpu-smoke.$$"
shot="$base.bmp"
log="$base.log"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "gpu_smoke: SKIP (no game data in $dir)"
    exit 0
fi

rm -f "$shot" "$log"
ENGINE_SDL_HIDDEN=1 ENGINE_FRAMES=5 ENGINE_SDL_SCREENSHOT="$shot" \
    "$app" -p sdl3gpu -d "$dir" --scene arena >"$log" 2>&1
rc=$?

if [ "$rc" -ne 0 ]; then
    if grep -q "video init failed" "$log"; then
        echo "gpu_smoke: SKIP (no usable SDL_GPU backend)"
        cat "$log"
        rm -f "$shot" "$log"
        exit 77
    fi
    echo "gpu_smoke: FAIL (exit $rc)"
    cat "$log"
    rm -f "$shot" "$log"
    exit 1
fi

if ! grep -q "sdl3:.*gpu " "$log"; then
    echo "gpu_smoke: FAIL (no GPU startup line)"
    cat "$log"
    rm -f "$shot" "$log"
    exit 1
fi
if ! grep -q "gpu screenshot" "$log"; then
    echo "gpu_smoke: FAIL (screenshot was not written)"
    cat "$log"
    rm -f "$shot" "$log"
    exit 1
fi
if [ ! -s "$shot" ]; then
    echo "gpu_smoke: FAIL (missing $shot)"
    rm -f "$shot" "$log"
    exit 1
fi

python3 - "$shot" <<'PY'
import struct
import sys

d = open(sys.argv[1], "rb").read()
if d[:2] != b"BM" or len(d) < 54:
    sys.exit("gpu_smoke: screenshot is not a BMP")
w, h = struct.unpack_from("<ii", d, 18)
if w < 320 or h < 200:
    sys.exit("gpu_smoke: screenshot is %dx%d" % (w, h))
print("gpu_smoke: screenshot %dx%d" % (w, h))
PY
rc=$?
rm -f "$shot" "$log"
if [ "$rc" -ne 0 ]; then
    echo "gpu_smoke: FAIL (bad screenshot)"
    exit 1
fi

echo "gpu_smoke: OK"
exit 0
