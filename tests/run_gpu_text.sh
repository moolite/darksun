#!/bin/sh
# run_gpu_text.sh — the hybrid vector-text path renders the inventory screen
# at native resolution instead of the bitmap glyph atlas. Renders the screen
# twice (vector and DSUN_GPU_BITMAP_TEXT=1) and checks that the vector render
# is active, that the member name keeps its dark contrast on the light chrome
# (the ring outline standing in for the game font's 0x14 shade tone) and that
# the dark detail panel still shows the light body text. The canvas is the
# widescreen shell canvas (384 px), so the default window gives scale 4.
# Skips (77) when the GPU backend or the embedded font is unavailable and
# when the window scale is below 2 (vector text is off there).
#
# Usage: run_gpu_text.sh path/to/dsun
set -u

app="${1:?usage: run_gpu_text.sh path/to/dsun}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
here=$(dirname "$0")
base="${TMPDIR:-/tmp}/dsun-gpu-text.$$"
vec="$base-vec.bmp"
bmp="$base-bmp.bmp"
vlog="$base-vec.log"
blog="$base-bmp.log"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "gpu_text: SKIP (no game data in $dir)"
    exit 0
fi
if ! command -v python3 >/dev/null 2>&1; then
    echo "gpu_text: SKIP (python3 not available)"
    exit 0
fi

rm -f "$vec" "$bmp" "$vlog" "$blog"
ENGINE_SDL_HIDDEN=1 ENGINE_SDL_FIXED_TICKS=1 \
ENGINE_SDL_SCREENSHOT_FRAME=40 ENGINE_SDL_SCREENSHOT="$vec" \
    "$app" -p sdl3gpu -d "$dir" --scene arena --frames 50 --inventory \
        >"$vlog" 2>&1
vrc=$?
ENGINE_SDL_HIDDEN=1 ENGINE_SDL_FIXED_TICKS=1 DSUN_GPU_BITMAP_TEXT=1 \
ENGINE_SDL_SCREENSHOT_FRAME=40 ENGINE_SDL_SCREENSHOT="$bmp" \
    "$app" -p sdl3gpu -d "$dir" --scene arena --frames 50 --inventory \
        >"$blog" 2>&1
brc=$?

if [ "$vrc" -ne 0 ]; then
    if grep -q "video init failed" "$vlog"; then
        echo "gpu_text: SKIP (no usable SDL_GPU backend)"
        rm -f "$vec" "$bmp" "$vlog" "$blog"
        exit 77
    fi
    echo "gpu_text: FAIL (vector run exit $vrc)"
    cat "$vlog"
    rm -f "$vec" "$bmp" "$vlog" "$blog"
    exit 1
fi
if [ "$brc" -ne 0 ]; then
    echo "gpu_text: FAIL (bitmap run exit $brc)"
    cat "$blog"
    rm -f "$vec" "$bmp" "$vlog" "$blog"
    exit 1
fi
if ! grep -q "sdl3: hybrid text:" "$vlog"; then
    echo "gpu_text: SKIP (no vector font loaded)"
    rm -f "$vec" "$bmp" "$vlog" "$blog"
    exit 77
fi
if [ ! -s "$vec" ] || [ ! -s "$bmp" ]; then
    echo "gpu_text: FAIL (missing screenshots)"
    rm -f "$vec" "$bmp" "$vlog" "$blog"
    exit 1
fi

python3 "$here/bmpvector.py" "$vec" "$bmp"
rc=$?
rm -f "$vec" "$bmp" "$vlog" "$blog"
if [ "$rc" -eq 77 ]; then
    echo "gpu_text: SKIP (window scale below 2)"
    exit 77
fi
if [ "$rc" -ne 0 ]; then
    echo "gpu_text: FAIL"
    exit 1
fi
exit 0
