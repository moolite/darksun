#!/bin/sh
# sl-dbg.sh - run the ORIGINAL Dark Sun: Shattered Lands in the debuggable
# DOSBox-X behind the mcpc control channel (headless).
#
#   tools/debug/sl-dbg.sh start          # boot the game, leave the daemon up
#   tools/debug/sl-dbg.sh status
#   tools/debug/sl-dbg.sh exec BREAK     # pause into the debugger
#   tools/debug/sl-dbg.sh regs
#   tools/debug/sl-dbg.sh run            # resume
#   tools/debug/sl-dbg.sh stop
#
# Requires the debug DOSBox-X: it is the `dosbox-x` of the project devShell
# (nix/packages/dosbox-x-debug.nix: --enable-debug=heavy + SDL2_net + the
# local MCP patches). The script enters `nix develop` itself so `which
# dosbox-x` is the debug build. Without X it starts Xvfb on :99. The game
# runs in Mode X: for screenshots use an X capture (xwd/import), not
# `mcpc.py shot`, which only decodes chain-4 modes.
#
# Data dir defaults to the GOG install (DARKSUN_SL overrides); conf defaults
# to sl-debug-gog.conf (SL_CONF overrides); state dir is MCPC_DIR (/tmp/ds1).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
data=${DARKSUN_SL:-$HOME/decomp/GoG/SL/data}
state=${MCPC_DIR:-/tmp/ds1}
conf=${SL_CONF:-$here/sl-debug-gog.conf}
cmd=${1:-status}
[ $# -gt 0 ] && shift

if [ "$cmd" = start ]; then
    [ -f "$data/GPLDATA.GFF" ] || { echo "sl-dbg: no game data at $data" >&2; exit 2; }
    if [ -z "${DISPLAY:-}" ] && [ ! -S /tmp/.X11-unix/X99 ]; then
        Xvfb :99 -screen 0 1024x768x24 >/tmp/sl-dbg-xvfb.log 2>&1 &
        sleep 1
    fi
    export DISPLAY=${DISPLAY:-:99}
    exec nix develop -c python3 "$root/tools/debug/mcpc.py" start --detach \
        --state-dir "$state" --cwd "$data" --conf "$conf" "$@"
fi

export DISPLAY=${DISPLAY:-:99}
exec nix develop -c python3 "$root/tools/debug/mcpc.py" "$cmd" \
    --state-dir "$state" "$@"
