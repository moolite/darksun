---
title: DOSBox Debugging
---

# DOSBox Debugging (DSUN.EXE)

The devShell ships **DOSBox-X 2026.05 (SDL2)** built with `--enable-debug=heavy`
(internal debugger + heavy debugging). Config helper `tools/debug/sl-debug.conf`
already enables `[log] fileio`/`int21` (every open/read of CHARSAVE.GFF appears
in the log) and `debuggerrun=debugger`.

Launch from a terminal with a display:

```sh
nix develop
dosbox-x -conf tools/debug/sl-debug.conf -break-start
```

The debugger window opens paused; the game window opens alongside.

## DOSBox-X debugger extras

| cmd/flag | meaning |
|---|---|
| `-break-start` | break into debugger before the program runs |
| `-log-fileio` / `-log-int21` | log file I/O / INT21 from the command line (also `[log]` conf keys) |
| `BP seg:off` / `BPINT n [AH=xx]` | breakpoints (same as classic DOSBox) |
| `BPM seg:off [RW]` | memory watchpoints |
| `SR` / `SM` | search registers / memory |
| `HEAVY_DEBUG` build adds: step-over, register/variable views | |


## Session plan: map the 314-B `CHAR` record

Goal: find where DSUN.EXE parses `CHARSAVE.GFF` and how the 314-byte `CHAR`
sub-record (per party slot, see [saves](../formats/saves.md)) maps to in-game
stats.

1. **Catch the file open.** Game reads `CHARSAVE.GFF` at startup / when entering
   the party screen. `BPINT 21 AH=3D`, continue (`G`); when it hits, check
   `DS:DX` → filename. Note the returned handle (AX).
2. **Catch the read.** `BPINT 21 AH=3F` filtered on BX=handle (0.74 has no
   handle filter — use the INT21 log to correlate). On hit, `DS:DX` = target
   buffer. Note the segment.
3. **Watch the parse.** `BPM seg:off RW` on the buffer's first bytes — the
   engine copies/parses the record in place or field-by-field; each hit is a
   parser instruction. Note CS:IP of the accessors; dump a few hundred bytes of
   that code with `DA` (record for later static disasm of the unpacked runtime
   image).
4. **Map fields empirically.** While paused in-game: save, diff
   `CHARSAVE.GFF`, edit one byte of `CHAR` (e.g. XP at slot base + n), reload,
   observe which stat changed. One byte at a time.

## Gotchas

- The shipped `DSUN.EXE` is packed with an overlay manager; addresses seen at
  runtime (via debugger) are the *unpacked* image — statically dumping them from
  the debugger memory (`D CS:0`) and saving via log is more useful than
  disassembling the packed file.
- INT21 logging is noisy; filter visually for AH=3D/3F on "CHARSAVE".
- 0.74 debugger has no conditional file-handle break — expect many AH=3F hits
  (each GFF read goes through it).

## TODO

- [ ] Record CS:IP of the CHARSAVE parser + memory layout of the runtime CHAR struct.
- [ ] Same session for `RGN*.GFF` load (ETAB/heap parse) later.
