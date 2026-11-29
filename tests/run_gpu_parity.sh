#!/bin/sh
# run_gpu_parity.sh — the SDL_GPU and SDL_Renderer present paths must produce
# identical pixels for the same frames. Runs both hidden with fixed ticks and
# a screenshot after palette cycling (frame 40), then compares every pixel.
# The optional second argument "ui" opens the debug console, "inventory" the
# 9-slice inventory screen, "party" the party page, "party_spells" its spell
# page (grouped school/level list), "party_skills" its derived skills list and
# "fight" the combat HUD (party strip + action bar), so the GPU display-list
# layer is compared against the software replay in each state.
# DSUN_GPU_BITMAP_TEXT
# forces the bitmap glyph path: vector text is native-resolution and would
# never match the software replay, so it has its own test (run_gpu_text.sh).
# "resize" runs the party screen in a 1152x648 window (an odd 3x canvas
# scale), where the shell must fall back to UI zoom 1 instead of hiding the
# layer; it checks the fallback log line as well as the pixels.
# Skips (77) when the GPU or the renderer is unavailable.
#
# Usage: run_gpu_parity.sh path/to/dsun [ui]
set -u

app="${1:?usage: run_gpu_parity.sh path/to/dsun [ui]}"
mode="${2:-frame}"
dir="${DARKSUN_SL:-$HOME/Games/DOS/DarkSun/SL/data}"
here=$(dirname "$0")
ui_env="DSUN_UI_ZOOM=1"
size_env=""
spell_env=""
want_zoom=""
if [ "$mode" = "ui" ]; then
    extra="--debug"
    label="gpu_ui_parity"
elif [ "$mode" = "inventory" ]; then
    extra="--inventory"
    label="gpu_inventory_parity"
elif [ "$mode" = "fight" ]; then
    extra="--fight"
    label="gpu_hud_parity"
elif [ "$mode" = "party" ]; then
    extra="--party"
    label="gpu_party_parity"
elif [ "$mode" = "party_spells" ]; then
    extra="--party"
    label="gpu_party_spells_parity"
    spell_env="DSUN_PARTY_SPELLS=1"
elif [ "$mode" = "party_skills" ]; then
    extra="--party"
    label="gpu_party_skills_parity"
    spell_env="DSUN_PARTY_SKILLS=1"
elif [ "$mode" = "resize" ]; then
    extra="--party"
    label="gpu_resize_parity"
    ui_env=""
    size_env="ENGINE_SDL_SIZE=1152x648"
    want_zoom="dsun: ui zoom 1 (game scale 3)"
else
    extra=""
    label="gpu_parity"
fi
base="${TMPDIR:-/tmp}/dsun-gpu-parity.$$"
gpu="$base-gpu.bmp"
ren="$base-ren.bmp"
glog="$base-gpu.log"
rlog="$base-ren.log"

if [ ! -f "$dir/RGN2A.GFF" ] || [ ! -f "$dir/GPLDATA.GFF" ]; then
    echo "$label: SKIP (no game data in $dir)"
    exit 0
fi
if ! command -v python3 >/dev/null 2>&1; then
    echo "$label: SKIP (python3 not available)"
    exit 0
fi

rm -f "$gpu" "$ren" "$glog" "$rlog"
# The renderer replays the UI list at game-pixel resolution; force the
# integer UI grid so sub-game-pixel shell layouts cannot differ.  The resize
# case leaves DSUN_UI_ZOOM unset: the odd canvas scale forces the shell's own
# fallback to 1.
env $ui_env $size_env $spell_env \
ENGINE_SDL_HIDDEN=1 ENGINE_SDL_FIXED_TICKS=1 DSUN_GPU_BITMAP_TEXT=1 \
ENGINE_SDL_SCREENSHOT_FRAME=40 ENGINE_SDL_SCREENSHOT="$gpu" \
    "$app" -p sdl3gpu -d "$dir" --scene arena --frames 50 $extra \
        >"$glog" 2>&1
grc=$?
env $ui_env $size_env $spell_env \
ENGINE_SDL_HIDDEN=1 ENGINE_SDL_FIXED_TICKS=1 \
ENGINE_SDL_SCREENSHOT_FRAME=40 ENGINE_SDL_SCREENSHOT="$ren" \
ENGINE_SDL_GPU=0 \
    "$app" -p sdl3 -d "$dir" --scene arena --frames 50 $extra \
        >"$rlog" 2>&1
rrc=$?

if [ "$grc" -ne 0 ]; then
    if grep -q "video init failed" "$glog"; then
        echo "$label: SKIP (no usable SDL_GPU backend)"
        rm -f "$gpu" "$ren" "$glog" "$rlog"
        exit 77
    fi
    echo "$label: FAIL (GPU run exit $grc)"
    cat "$glog"
    rm -f "$gpu" "$ren" "$glog" "$rlog"
    exit 1
fi
if [ "$rrc" -ne 0 ]; then
    echo "$label: SKIP (renderer run exit $rrc; no usable renderer)"
    cat "$rlog"
    rm -f "$gpu" "$ren" "$glog" "$rlog"
    exit 77
fi
if [ ! -s "$gpu" ] || [ ! -s "$ren" ]; then
    echo "$label: FAIL (missing screenshots)"
    rm -f "$gpu" "$ren" "$glog" "$rlog"
    exit 1
fi
if [ -n "$want_zoom" ] && ! grep -q "$want_zoom" "$glog"; then
    echo "$label: FAIL (shell did not fall back to UI zoom 1 at 1152x648)"
    cat "$glog"
    rm -f "$gpu" "$ren" "$glog" "$rlog"
    exit 1
fi

python3 "$here/bmpcmp.py" "$gpu" "$ren"
rc=$?
rm -f "$gpu" "$ren" "$glog" "$rlog"
if [ "$rc" -ne 0 ]; then
    echo "$label: FAIL"
    exit 1
fi
echo "$label: OK"
exit 0
