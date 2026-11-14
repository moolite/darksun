---
title: DOSBox Debugging
---

# DOSBox Debugging (DSUN.EXE)

The devShell ships **DOSBox-X 2026.10.01 (SDL2)** built with
`--enable-debug=heavy` (internal debugger + heavy debug). Since 2026.09 the
upstream tree also contains a **debugger MCP control server**
(`src/debug/debug_mcp.cpp`, guarded by `C_DEBUG && C_SDL2_NET`; nixpkgs already
links SDL2_net, so our debug build has it). Enable it per run with

```ini
[dosbox]
mcp_server=58991
```

DOSBox-X then connects as a TCP *client* to `127.0.0.1:58991` and serves a
line protocol:

```text
REQ <id> PING | BREAK | EXEC <debugger command>
BEGIN <id> OK|ERR
<output lines>
END <id>
```

`tools/debug/mcpc.py` implements the server side plus a CLI; the old pty
scrapers are no longer needed for state inspection.

## Verified workflow (checkpoint 8, SL)

```sh
# 1. start the control server, DOSBox-X and a pty for the debugger UI
python3 tools/debug/mcpc.py start --state-dir "$TMPDIR/ds1" --cwd "$PWD" \
    --conf tmp/dsbox/slot8.conf

# 2. load save slot 8 (host key + L) from the game window
xdotool keydown F12; xdotool key l; xdotool keyup F12
#    -> console.log: "Loading state from slot: 8 (.../save/8.sav)" / "Loaded. (Slot 8)"

# 3. pause / resume
xdotool key --clearmodifiers alt+Pause   # enter debugger
xdotool key F5                           # leave debugger, run

# 4. inspect while paused
python3 tools/debug/mcpc.py exec --state-dir "$TMPDIR/ds1" "CPU"
python3 tools/debug/mcpc.py exec --state-dir "$TMPDIR/ds1" \
    "EV cs ip ds es ss sp ax bx cx dx si di bp"
python3 tools/debug/mcpc.py exec --state-dir "$TMPDIR/ds1" "BP 0D7C:000E"
python3 tools/debug/mcpc.py exec --state-dir "$TMPDIR/ds1" "DOS MCBS"
python3 tools/debug/mcpc.py exec --state-dir "$TMPDIR/ds1" \
    "MEMDUMPBIN 0813:0000 91800 ds1-runtime.bin"
```

Control rules found at runtime:

- **Commands are serviced only from the debugger loop.** While the guest is
  running, EXEC/PING time out (mcpc reports this). Pause first (`alt+Pause`).
- `EXEC RUN` is acknowledged but does **not** reliably resume this build; use
  **F5** in the debugger window. `EXEC BREAK` likewise does not replace
  `alt+Pause`.
- The debugger needs a terminal; `mcpc.py` gives DOSBox-X a pty and tees it to
  `<state-dir>/console.log` (the full debugger UI, including disassembly, is
  there).
- `MEMDUMPBIN`/`MEMDUMP` resolve filenames in DOSBox-X's host cwd and
  **uppercase them** (`probe.bin` → `PROBE.BIN`), so a "missing" dump is
  usually just a name-case surprise.
- `IV seg:off name` + `EV name` prints the variable's *address*, not the memory
  contents; use `MEMDUMPBIN` for reads.

## Runtime facts established (2026-11-14, save slot 8)

- MCB chain: `DSUN` PSP `0x0814`; the program owns one 595968-byte block at
  `0x0813`–`0x9994`; `COMMAND` at `0x0701`. Idle registers at a dialog:
  `CS=3419 IP=0034 DS=ES=SS=4B7A`; after F5 the code segment moves (`37E6`).
- The shipped `DSUN.EXE` is **packed and unpacked at load**. Comparing the
  on-disk resident range (`file 0x5400–0x7ff30`) with the runtime dump at the
  nominal load base (`PSP+0x10 = 0x0824`) matches only ~16% of bytes
  (84,2091 of 502,576 differ). **File offsets are therefore not runtime
  breakpoint addresses, even for resident code** — the debugger must be used
  to locate the unpacked routines.
- The request dispatcher is **overlay code and is evicted** when idle: at a
  dialog pause the signatures `55 8B EC 83 EC 08…4B 83 FB 13` and
  `2E FF A7 77 01` (jump table) are absent from the whole 595 KB block. Any
  capture of request handling must arm the breakpoint while that overlay is
  resident (break on the overlay loader, or on the resident call site) and then
  trigger a scripted action.

## Gotchas

- The shipped `DSUN.EXE` is packed with an overlay manager; addresses seen at
  runtime are the *unpacked* image. Disassemble the runtime dump, not the file.
- Overlays are swapped; a breakpoint set at a file-derived address will either
  miss or crash. Watch the loader instead.
- INT21 logging is noisy; filter visually for AH=3D/3F on "CHARSAVE".
- Save states live in `save/` **relative to DOSBox-X's working directory**
  (`--cwd` in mcpc). A state restores the whole machine, including the DOS
  shell — keep the autoexec to `mount`/`c:` only, otherwise the shell starts a
  second game on top of the restored image.
- `-nogui` disables the GUI menu but not the host-key handlers (F12+L, F5,
  Alt+Pause); the pty is what makes the debugger usable.

## Session plan: map the 314-B `CHAR` record

Goal: find where DSUN.EXE parses `CHARSAVE.GFF` and how the 314-byte `CHAR`
sub-record (per party slot, see [saves](../formats/saves.md)) maps to in-game
stats.

1. **Catch the file open.** `BPINT 21 3D` (AH=3DH); on the hit, `EV ds dx` and
   dump the filename bytes with `MEMDUMPBIN ds:dx 16 name.bin` (remember the
   uppercase filename). Enter the party screen to trigger the load.
2. **Catch the read.** `BPINT 21 3F`; when the handle matches, dump the target
   buffer (`ES:DX`) with `MEMDUMPBIN`. Correlate the handle through the INT21
   log.
3. **Watch the parse.** `BPM seg:off RW` on the first record bytes; each hit is
   a parser access. Record CS:IP and dump that region of the unpacked image.
4. **Map fields empirically.** Save, edit one byte of a `CHAR` record, reload,
   and observe the stat that changes.

## TODO

- [ ] Locate the packer/unpacker entry to derive the runtime segment map, so
      static routine addresses can be translated to live breakpoints.
- [ ] Catch the overlay loader (INT21 read of the overlay area) and record the
      resident segment while `request 16`/`19` code is mapped.
- [ ] Record CS:IP of the CHARSAVE parser + memory layout of the runtime CHAR
      struct.
- [ ] Same session for `RGN*.GFF` load (ETAB/heap parse) later.
