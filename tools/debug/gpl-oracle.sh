#!/bin/sh
# gpl-oracle.sh — Task B scaffold: run the REAL game against a SCRATCH data
# copy so the original game files are never mutated, then let you trace GPL.
#
# The debug launcher (sl-dbg.sh) mounts the data dir from sl-debug-gog.conf,
# which HARDCODES $HOME/decomp/GoG/SL/data. The game rewrites DARKRUN.GFF and
# any SAVExx.SAV it touches. This wrapper:
#   1. records a manifest (md5) of the ORIGINAL data dir,
#   2. copies the data dir to a scratch dir (default /tmp/gpl-oracle-data),
#   3. writes a temp DOSBox conf whose `mount c` points at the SCRATCH dir,
#   4. starts the oracle against the scratch copy (SL_CONF + DARKSUN_SL),
#   5. on `stop`, re-checks the ORIGINAL manifest — it must be unchanged
#      because it was never the mounted drive.
#
# Optional: `inject KIND ID PAYLOAD` replaces one chunk in the scratch copy
# with crafted bytes (via the same gplinject as the offline harness), so you
# can drive the real VM with a hand-built GPL chunk without touching the
# original.
#
#   tools/debug/gpl-oracle.sh start [--fresh]
#   tools/debug/gpl-oracle.sh inject "GPL " 9 mychunk.bin
#   tools/debug/gpl-oracle.sh exec "EV CS IP DS ES SS"
#   tools/debug/gpl-oracle.sh click 160 111          # guest coords (half of 640x400)
#   tools/debug/gpl-oracle.sh stop                   # stops oracle + verifies
#   tools/debug/gpl-oracle.sh status
#
# Env: DARKSUN_SL (source data, default GOG), GPLO_SCRATCH (scratch dir),
#      GPLO_STATE (mcpc state dir), GPLO_CONF (base conf to adapt).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
src=${DARKSUN_SL:-$HOME/decomp/GoG/SL/data}
scratch=${GPLO_SCRATCH:-/tmp/gpl-oracle-data}
state=${GPLO_STATE:-/tmp/gplo}
baseconf=${GPLO_CONF:-$here/sl-debug-gog.conf}
conf=$scratch/sl-debug-gplo.conf
manifest=$scratch/.orig.manifest
cmd=${1:-status}
[ $# -gt 0 ] && shift

# The debugger helpers need the devshell (dosbox-x / python3).
# --state-dir is a per-subcommand option, so it goes AFTER the subcommand.
# No `exec`: stop re-checks the manifest afterwards.
dbg() {
    c=$1; shift
    nix develop -c python3 "$root/tools/debug/mcpc.py" "$c" --state-dir "$state" "$@"
}

make_manifest() {
    # md5sum of every file in the original dir (sorted, stable).
    (cd "$src" && find . -type f -print0 | sort -z | xargs -0 md5sum) > "$1"
}

case "$cmd" in
start)
    fresh=0
    rest=""
    for arg in "$@"; do
        case "$arg" in
            --fresh) fresh=1 ;;
            *) rest="$rest $arg" ;;
        esac
    done
    [ -f "$src/GPLDATA.GFF" ] || { echo "gpl-oracle: no data at $src" >&2; exit 2; }
    if [ ! -f "$scratch/GPLDATA.GFF" ] || [ "$fresh" = 1 ]; then
        echo "gpl-oracle: copying $src -> $scratch (original stays untouched)" >&2
        rm -rf "$scratch"
        mkdir -p "$scratch"
        cp -a "$src"/. "$scratch"/
    fi
    # Adapt the base conf: mount the SCRATCH dir instead of the original.
    sed "s#^mount c .*#mount c $scratch#" "$baseconf" > "$conf"
    make_manifest "$manifest"
    echo "gpl-oracle: manifest of ORIGINAL ($src) -> $manifest" >&2
    # sl-dbg.sh: mount comes from the conf; DARKSUN_SL is only a presence check.
    # shellcheck disable=SC2086
    DARKSUN_SL="$scratch" SL_CONF="$conf" MCPC_DIR="$state" \
        "$here/sl-dbg.sh" start $rest
    ;;
inject)
    [ $# -eq 3 ] || { echo "usage: gpl-oracle.sh inject KIND ID PAYLOAD" >&2; exit 2; }
    kind=$1; id=$2; payload=$3
    [ -f "$scratch/GPLDATA.GFF" ] || { echo "gpl-oracle: run start first" >&2; exit 2; }
    # Inject into the SCRATCH copy in place (via a temp then move).
    "$root/build/gplinject" "$scratch/GPLDATA.GFF" "$scratch/.inject.tmp" \
        "$kind" "$id" "$payload"
    mv "$scratch/.inject.tmp" "$scratch/GPLDATA.GFF"
    echo "gpl-oracle: injected $kind $id into SCRATCH $scratch/GPLDATA.GFF" >&2
    ;;
stop)
    status=0
    if [ -d "$state" ]; then dbg stop || true; fi
    if [ -f "$manifest" ]; then
        now=$scratch/.orig.now
        make_manifest "$now"
        if diff -q "$manifest" "$now" >/dev/null; then
            echo "gpl-oracle: ORIGINAL data dir unchanged (as expected)." >&2
        else
            echo "gpl-oracle: WARNING — original data dir CHANGED:" >&2
            diff "$manifest" "$now" >&2 || true
            status=1
        fi
        rm -f "$now"
    fi
    exit $status
    ;;
status)
    dbg status
    ;;
*)
    # pass through anything sl-dbg.sh understands (exec/click/screenshot/...).
    # The daemon is already running against SCRATCH; these commands only
    # address the state dir.
    DISPLAY=${DISPLAY:-:99} dbg "$cmd" "$@"
    ;;
esac
