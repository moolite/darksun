---
title: DOSBox Debugging
---

# DOSBox Debugging (DSUN.EXE)

The devShell ships a DOSBox 0.74-3 built with `--enable-debug` (classic ncurses
debugger). Launch from a terminal with a display:

```sh
nix develop
dosbox -debug -c "mount c ~/Games/DarkSun/SL/data" tools/debug/sl-debug.conf
```

The debugger window opens paused; the game window opens alongside.

## Debugger quick reference (0.74)

| key/cmd | meaning |
|---|---|
| `?` | command list |
| `BP seg:off` | execute breakpoint |
| `BPINT n [AH=xx]` | break on interrupt (e.g. `BPINT 21 AH=3D` = file open) |
| `BPM seg:off [RW]` | memory breakpoint (read/write watchpoint) |
| `SR / SM` | search registers / memory for bytes |
| `D seg:off` | dump memory; `DA` disassemble |
| `E seg:off` | edit memory |
| `G` / `S` | go / single-step |
| `LOG` | toggle log window — **INT21 calls are logged there** |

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
