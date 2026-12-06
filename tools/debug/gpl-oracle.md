# gpl-oracle.sh — Task B scaffold: trace the REAL VM without harming the game files

`tools/debug/gpl-oracle.sh` runs the real DSUN.EXE under the debug DOSBox
against a **scratch copy** of the data dir, so the original game files are
never the mounted drive and are never mutated. It is the ground-truth
companion to the offline harness (`tools/gplh`).

## Why it exists
The game rewrites `DARKRUN.GFF` (and any `SAVExx.SAV` it saves). The debug
launcher's conf **hardcodes** `mount c $HOME/decomp/GoG/SL/data`, so a naive
oracle run corrupts the install and fails `tests/test_party.c`
(see oracle-data-pollution.md). This wrapper makes that impossible.

## How
1. `make_manifest` records md5 of every file in the ORIGINAL dir.
2. The dir is copied to a scratch dir (`$GPLO_SCRATCH`, default
   `/tmp/gpl-oracle-data`).
3. A temp conf is written with `mount c <scratch>` (sed over the base conf).
4. The oracle starts with `SL_CONF=<temp conf>`, `DARKSUN_SL=<scratch>`,
   `MCPC_DIR=$GPLO_STATE` (default /tmp/gplo) — so both the mounted drive
   and DOSBox's CWD are the scratch copy.
5. `stop` re-runs the manifest over the ORIGINAL dir and asserts it is
   byte-identical (it was never mounted), then stops the daemon.

## Commands
```
tools/debug/gpl-oracle.sh start [--fresh]      # --fresh re-copies scratch
tools/debug/gpl-oracle.sh inject "GPL " 9 f.bin # replace a chunk in SCRATCH
tools/debug/gpl-oracle.sh exec "EV CS IP DS"    # debugger passthrough
tools/debug/gpl-oracle.sh click 160 111         # guest coords = half of 640x400
tools/debug/gpl-oracle.sh screenshot /tmp/x.png
tools/debug/gpl-oracle.sh stop                  # stops + verifies original
tools/debug/gpl-oracle.sh status
```
Anything other than start/inject/stop/status is passed to mcpc (exec, click,
read, watch, ...).

## Verified (2026-12-06)
- start copies + mounts scratch; `start.json` cwd and conf both =
  `/tmp/gpl-oracle-data`.
- `inject` changed only the SCRATCH `GPLDATA.GFF`; original md5 unchanged.
- `stop` printed "ORIGINAL data dir unchanged"; original `DARKRUN.GFF` still
  991 bytes.

## Next (not yet built)
Drive the REAL VM with an injected crafted chunk and capture what it does:
load a save (guest-coord mouse recipe: LOAD 160,111; save list y~44; LOAD
btn ~248,44), BREAK at the GPL VM entry, read the operand/operator bytes the
real code consumes, compare against `tools/gplh`'s left-to-right/bitwise
findings. This is the step that turns the INFERRED VM semantics into VERIFIED.
