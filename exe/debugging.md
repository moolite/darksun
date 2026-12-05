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
- `EXEC RUN` is acknowledged but does **not** reliably resume this build, and
  key `F5` sent to the SDL window does not reach the debugger UI on the pty.
  Resume with `mcpc.py console RUN` (types into the pty); `EXEC BREAK` likewise
  does not replace `alt+Pause`.
- The debugger needs a terminal; `mcpc.py` gives DOSBox-X a pty and tees it to
  `<state-dir>/console.log` (the full debugger UI, including disassembly, is
  there).
- `MEMDUMPBIN`/`MEMDUMP` resolve filenames in DOSBox-X's host cwd and
  **uppercase them** (`probe.bin` → `PROBE.BIN`), so a "missing" dump is
  usually just a name-case surprise.
- `IV seg:off name` + `EV name` prints the variable's *address*, not the memory
  contents; use `MEMDUMPBIN` for reads.

## Runtime facts established (2026-11-14, save slot 8)

Additional 2026-11-16, second session (resolver hunt — input injected on the
headless screen only; `/tmp`-style XTEST injector hard-codes it):

- **The GPL interpreter's PC global is a far-pointer pair at `4145:0x000A`**
  (offset word first, segment second; observed `7530:0030` = chunk 98 entry).
  `BPM 4145:000A` fires on every script *launch* (Enter on a menu/page that
  starts a script). Several suspended-context slots hold
  `754b:0000` — the chunk-2 name operand — i.e. save 1 parks the dialog
  exactly before `obj[0x8025].13` resolves.
- **Script driver**: `6140:0x11BC..0x11E9` loops `call 2D55:0965`
  (= file `0x2B075`) — the scheduler/state machine (states 2=wait/3/6,
  per-context flags at `ctx+0x9e`, context blocks around `ES=0x4196`).
  Executor callees seen in its tree: `2FC2:038C`, `2705:139F`, `2BC4:000E`,
  `2A1D:0BF8`, `2BF9:0D53` (none observed firing yet — the contexts sit in
  wait-state on every captured frame).
- **The interpreter never fetched bytecode in any captured window**: across
  several 100–800 MB CPU logs there are zero reads of the chunk segments
  (`7530..754F`) and zero of the runtime party records (`0x77b9c..`) — page
  turns of an already-composed dialog are display flips; the un-suspend that
  actually runs opcodes is still unpinned. `LOGL` quirks: a state reload
  in-place kills logging (restart the process instead), and a BPM auto-pause
  does not flush the log (a manual debugger entry does). There is **no
  console single-step command** — F10/F11 are UI keys; drive them as pty
  escape sequences through `mcpc.py console` next time.
- Relocation verified byte-for-byte: file `0xa9a5..` lives at `0D7E:0005`,
  the request bridge `lcall` at `0D7E:000A`, stub segment `0x42E0 → 0x4B04`
  (`+0x824`). The bridge breakpoint never fired during dialog play —
  showpic/sound are not "requests"; requests are rarer than assumed.
- The composed-page ASCII buffer, the packed log buffers and the chunk cache
  move between processes; re-find them by signature each boot
  (`4f 00 73 b1 <obj> <d> <f>` finds the chunk; `Gerakis` finds the records).

Earlier 2026-11-16 (arena intro, save slot 1, same recipe):

- **The composed dialog page is in RAM as plain ASCII** at three buffers
  (~`0x94700`, `0x97200`, `0x98300`): grepping a dump for a known fragment is
  the fastest way to verify what the original *printed* (this closed the
  `obj[0x8025].13` → "Gerakis" question). GPL chunk opcode bytes are also in
  RAM verbatim — search for the operand bytes (`4f 00 73 b1 <obj> <d> <f>`).
- **Running `DSUN.EXE` directly exits to DOS**; the autoexec must run
  `darksun` (the BAT) — the working mount is a prepared copy
  (`tmp/ds1-mcp-data`), not the pristine data dir.
- `xdotool` is no longer in the store; a ~40-line ctypes XTEST injector over
  `libXtst`/`libX11` replaces it, plus an explicit `XSetInputFocus` (no WM on
  Xvfb). `BPM` is a *write* (memory-change) watch only — there are no read
  watchpoints, so catch writers, not readers.

- MCB chain: `DSUN` PSP `0x0814`; the program owns one 595968-byte block at
  `0x0813`–`0x9994`; `COMMAND` at `0x0701`. Idle registers at a dialog:
  `CS=3419 IP=0034 DS=ES=SS=4B7A`; after F5 the code segment moves (`37E6`).
- The resident image maps **linearly**, relocated by the load segment: with
  `PSP=0x0814` the image loads at `0x0824`, so `linear = file + 0x2E40` and
  `segment:offset = (file+0x2E40)>>4 : (file+0x2E40)&0xF`. Verified against the
  runtime dump: the entry stub at `file 0x5400` is at `0824:0000` and segment
  immediates differ by exactly `+0x824` (e.g. `0x4356` → `0x4B7A`). The load
  module ends at `file 0x582A0` (`e_cp/e_cblp` image `0x52EA0`, header
  `0x5400`); everything after that is the overlay area, which is *not* mapped
  contiguously.
- `MEMDUMPBIN` reads only a **64 KB window**: offsets beyond `0xFFFF` alias the
  same window. Dump long ranges by advancing the segment (`0813`, `1813`,
  `2813`, … one 64 KB each).
- Overlay and data reads pass through the Borland C runtime at `file 0x3BBC4`
  (`B4 3F CD 21`) → runtime `3EA0:0004` and `file 0x3BD3D` → `3EB7:000D`; the
  open is at `file 0x35897` (`3D`) → `386D:0007`. **Runtime check
  (boot trace):** both fire (the debugger prints them as `3E77:0294` /
  `3E77:040D`, the same linear addresses). Observed sequence: reads of
  `CX=0x14`/`0x10` to `DS:DX=4B7A:FFD0` (file header probe), then large reads
  (`CX=0x7470`, `0xA65`, `0x11FA`, `0xE47`, `0xF3`…) to `DS:0000`. Dumping
  `4B7A:0000` after one of those shows the **Borland C++ copyright banner**:
  these are generic C-runtime `read()` wrappers, not the overlay loader
  specifically, so they must be filtered by file offset or by scanning the
  destination for the overlay bytes. A full boot scan of 25 reads (destinations
  `5B7C`/`5C8E`/`5D65`/… and `4B7A:0000`) found **no** dispatcher signature, so
  the overlay payload is read through the Borland runtime's own path (the
  `DSUN.EXE` opens at `3E77:018E`/`3E77:028B`), not these C-runtime sites.
- The request dispatcher overlay is **evicted** when idle. Confirmed over the
  *complete* 595,984-byte `DSUN` block, dumped in ten real 64 KB windows
  (`0813`, `1813`, … `9813`): the dispatcher prologue, `4B 83 FB 13` and
  `2E FF A7 77 01` are nowhere present. (A single `MEMDUMPBIN 0813:0 91800`
  aliases one 64 KB window and must not be used for range scans.) Any capture
  of request handling must arm the breakpoint while that overlay is resident
  and then trigger a script action.

## Gotchas

- The shipped `DSUN.EXE` is a Borland overlay executable. Resident code maps
  linearly (`linear = file + 0x2E40`), so file offsets in the load module
  (below `0x582A0`) are valid breakpoint addresses. Overlay code (above
  `0x582A0`) is swapped in on demand and must be located through the loader.
- INT21 logging is noisy; filter visually for AH=3D/3F on "CHARSAVE".
- Save states live in `save/` **relative to DOSBox-X's working directory**
  (`--cwd` in mcpc). A state restores the whole machine, including the DOS
  shell — keep the autoexec to `mount`/`c:` only, otherwise the shell starts a
  second game on top of the restored image.
- `-nogui` disables the GUI menu but not the host-key handlers (F12+L, F5,
  Alt+Pause); the pty is what makes the debugger usable.

## Driving the game (input)

- **Off-screen harness (preferred):** run
  `Xvfb :99 -screen 0 1280x1024x24`, start the daemon with `DISPLAY=:99`, and
  drive it with `DISPLAY=:99 xdotool …`; capture with
  `import -display :99 -window "$WID" out.png`. There is no window manager, so
  set focus explicitly with `xdotool windowfocus --sync "$WID"`. The game loads
  checkpoints and screenshots identically on the headless server.
- **Mouse clicks work** when aimed at the client coordinates: the window is
  640x400 at the Announcer, and clicking the "No" line at `(40,310)` advanced
  the dialog (`xdotool mousemove --window "$WID" 40 310 click 1`). Clicks must
  stay inside the client area — 470 was already outside the 400-pixel height.
  On the Xvfb session the same click (and Escape/Y keys, with focus set) did
  not advance the *first* dialogue attempt, but after loading checkpoint 8 and
  resuming, clicking the "No" line at `(40,310)` did advance it to the
  "WHAT DO YOU SAY?" menu. Clicking or double-clicking the menu options
  (`(60,292)` etc.) then had no effect — that menu does not accept the
  synthetic clicks even though the Yes/No prompt does.
- Keys sent to the SDL window (`xdotool key y` / `Return`) do **not** reach the
  game's dialogue handler, and injecting scancodes into the BIOS buffer
  (`SM 40:001A 00 02`, `SM 40:001E 79 15 0D 1C`) has no effect either — the
  game uses its own input path.
- Choosing a dialogue response moved the game to a 720x400 mode that captures
  black and produced **no overlay read** (`3EA0:0004` / `3EB7:000D` never
  fired). Text dialogues run from resident scripts; overlays load on
  map/combat transitions.
- Checkpoints 1 (navigation) and 2 (combat) load and render correctly, but a
  map click did not move the party and idle combat produced no overlay read
  within the observed window. Both states wait for player input, so overlays
  load on script execution they do not reach without a deterministic trigger.

### Recheck 2026-11-24 (item work)

Rebuilt the off-screen rig without `xdotool` (a ~40-line XTest sender,
`XTestFakeKeyEvent`/`XTestFakeMotionEvent`; declare the prototypes by hand
and link the 64-bit `libX11`/`libXtst` from the store — the first
`libX11.so` found in `/nix/store` is 32-bit and the linker skips it).
`XGetInputFocus` **returns a Status, not the window** — read the out
parameter, or every check looks like PointerRoot.

Result: typing into a bare DOSBox-X prompt under Xvfb works (verified with
`ver`), so the pipeline is sound. The game is still deaf: after the video
mode switch neither keys (`Down`/`Return`/`Escape`, Alt+Enter fullscreen)
nor clicks on the main menu do anything, while the title screen advances on
a ~12 s timeout with no input at all — which is what made an earlier
"Return worked" look true. This matches the note above that the game uses
its own input path. Reaching a live screen therefore needs a checkpoint
load and mouse-only interactions, not keystrokes.

Static fallbacks used instead: `objdump -D -b binary -m i386 -M
intel,addr16,data16` decodes the 16-bit real-mode image correctly (this is
how the item field map and the DGROUP table pointers in
[objects](../formats/objects.md) were proven).

### Patched DOSBox-X: input, save states, read watchpoints (2026-11-24)

`tools/debug/dosbox-patches/` now carries three patches applied by
`nix/packages/dosbox-x-debug.nix`:

| patch | what it adds |
|---|---|
| `0001-key-chords` | Ctrl+Alt chords as *default* binds (S/L state, N/P slot, M mapper, T menu, F fullscreen, Space pause, X screenshot, D debugger, Q quit, R reset) — additive, the F-key binds stay |
| `0002-mcp-verbs` | new MCP verbs: `KEY <name> [down\|up]`, `TYPE <text>`, `LOADSTATE <n>`, `SAVESTATE <n>`, `WRITEBIN <file> <seg>:<off>` |
| `0003-read-watch` | `BPMR seg:off [len]`, `BPMRLIST`, `BPMRCLEAR` — read watchpoints |

Why these matter:

- **`KEY`/`TYPE` inject at the emulated 8042** (`KEYBOARD_AddKey()`), below SDL
  and X, so the game's own INT 09 handler sees real scancodes. This is the fix
  for "synthetic keys never reach DS1". Keys are queued and pumped from
  `ControlServer_Poll()` so the 96-word keyboard buffer is never overrun.
- **`LOADSTATE`/`SAVESTATE`** call `SaveState::instance().load/save(slot-1)`
  (UI slot numbers, 1..100) with `noremark_save_state` forced on, so a run is
  `start → loadstate 8 → break → inspect` with no GUI.
- **`BPMR`** hooks the inline memory readers in `paging.h`
  (`mem_readb_inline`/`w`/`d`) behind `C_HEAVY_DEBUG`; a hit is reported at the
  next instruction boundary by `DEBUG_HeavyIsBreakpoint()` and also emitted as
  an MCP `readwatch` event. The hook costs one predictable branch while armed.
  **Requires `-set "cpu core=normal"`** — the dynamic cores inline their loads
  and bypass the hook.

Host side (`mcpc.py`): `key`, `type`, `loadstate`, `savestate`, `writebin` wrap
the new verbs.

**Verified with the patched build (2026-11-24):**

- `TYPE "ver"` at the Z: prompt ran `ver`; in game, `KEY Escape` opens the
  EXIT/SAVE menu and Escape closes it. The scancodes reach DS1's own INT 09
  handler (vector 3839:00AF), so the earlier "synthetic input never works"
  was an SDL/X delivery problem, not the game.
- `SAVESTATE 9` wrote `save/9.sav`; `LOADSTATE 9` restored it and the daemon
  survived (the emulator drops the control socket on load and reconnects;
  `mcpc.py start` now re-accepts).
- `BPMR 40:1A` + a key press stopped at `F000:CFC5` and emitted
  `readwatch watch=0 cs=F000 eip=0000CFC5 addr=0000041A`.

State compatibility: a state saved by the **release** build loads (memory is
correct and readable) but crashes on resume in the debug build — the two
builds register different state components. Use states written by this build
(`mcpc.py savestate N`) for anything that has to run.

### MCP host layer (2026-11-24)

`tools/debug/mcpc.py` gained `read`/`write`/`find`/`shot`/`regs`/`run` on top
of the raw `exec`, and `tools/debug/ds1sym.py` + `ds1dbg.py` map the runtime
structures (item pool, combat array, IT1R, NAME, handle table) through the
DGROUP pointers the original's own code uses. `nix/packages/dosbox-x-debug.nix`
now owns the debug build so local patches can be applied from
`tools/debug/dosbox-patches/`.

Notes from wiring it up:

- `EV DS` works; the `CPU` dump is paged and the MCP capture sees only the
  first page (it stops before the segment registers).
- `MEMDUMPBIN` is `seg:off`, so host reads are limited to the first 1 MB.
- `mcpc.py shot` reads `A000:0` + `VGA DACPAL`; it is correct for chain-4
  modes (e.g. 13h) but the game's Mode X planar buffer comes out as
  interleaved stripes, so use an X capture under Xvfb for screenshots.
- `EXEC` only runs while the guest is paused (`BREAK` / `-break-start`), and
  at the main menu the DS1 DGROUP pointers are still zero — the structures
  appear only after a save is loaded.

## Runtime seek trace (boot)

`BPINT 21 42` at boot, reading `AX/BX/CX:DX` (handle 5 = `DSUN.EXE`):

```text
4200 bx=5 cx=5 dx=2ea0   -> file 0x52EA0  (load-module end)
4200 bx=5 cx=5 dx=2eb0   -> file 0x52EB0  (overlay base, matches the static map)
4200 bx=5 cx=6 dx=0bc0   -> file 0x60BC0  (overlay payload)
4200 bx=5 cx=6 dx=2030   -> file 0x62030  (overlay payload)
```

This **confirms the static overlay base `0x52EB0` at runtime**. The payload
reads that follow land in segments `0x5B7C` (`CX=0x7470`, `0x11FA`), `0x62C3`
(`0xA65`), `0x5C8E` (`0xE47`), `0x5D65` (`0xF3`), `0x5D73` (`0x2CA`),
`0x5D9D` (`0x50A`) — these are the overlay buffers. Scanning them for the
request-dispatcher signature found none, so the stub overlay at `0x7FF30` is
loaded later than this boot window.

Clicking through the title screen starts the same overlay path in-game:

```text
3E77:03F3 AX=4200 BX=5 CX=6 DX=A3B0   seek DSUN.EXE to 0x6A3B0
3E77:040D CX=19A2 DS=5F29 DX=0        read 0x19A2 bytes into 5F29:0000
3E77:03F3 AX=4200 BX=5 CX=7 DX=50E0   seek 0x750E0
3E77:040D CX=2B23 DS=5B7C DX=0        read 0x2B23 bytes into 5B7C:0000
3E77:03F3 AX=4200 BX=5 CX=5 DX=D990   seek 0x5D990
```

Overlay buffers are **reused**, so a destination must be dumped at the *next*
breakpoint (after the read has executed), not at the read breakpoint itself.
The stub overlay at `0x7FF30` had not been requested in the observed window;
watch for a seek with `CX:DX = 0007:FF30` to capture it.

**Request 16 is resolved:** `gplreq … --overlay 15 --entry 0xfa9` gives the
handler at file `0x62fd9` (payload base `0x62030`). The boot seek trace loads
that payload at segment `0x62c3` (read `0xA65` bytes), so the live handler is
`62c3:0fa9` — arm it and read the first argument at `[bp+6]`. The segment is
allocated per boot, so re-derive it from the `0x62030` seek/read pair each
session.

**Live invocation (verified):** the handler is a normal far-callable
`push bp; mov bp,sp; … retf`, so it can be exercised without gameplay. With
overlay 15 live at segment `0x6276`, pushing a return address and P2=`0x11`
onto the stack and jumping to `6276:0FA9` made the handler read P2 at
`[bp+6]`, pass the `0x1162` guard, write `0xD9A`=`0x11`, and return cleanly to
the chosen address. Watch it with BPs at the argument read (`+3`) and at the
return address; restore `SP` after `retf` (the argument word is not popped).

## Runtime file-open trace (boot)

`BPINT 21 3D` + resume, reading `CS:IP` and dumping the `DS:DX` name buffer
(names are built in DGROUP around `4B7A:FC00–FD80`):

| site | file |
|---|---|
| `3E77:028B`, `3E77:018E` | `C:\DSUN.EXE` (Borland overlay runtime, opened twice) |
| `3E77:0DBD` | `EMMXXXX0` (EMS check) |
| `3860:0009` | `C:\GPLDATA.GFF`, `c:\darksave.gff`, `c:\darkrun.gff`, `C:\RGNFF.GFF`, `C:\SEGOBJEX.GFF`, `C:\RESOURCE.GFF`, `sound.cfg`, `C:\CINE.GFF` |

Findings:

- `CHARSAVE.GFF` is **not opened during boot** — it is loaded later (party or
  save screen), which resolves the "startup / party screen" ambiguity in the
  session plan below.

### CHARSAVE.GFF capture (party screen)

Saving from the party screen opens the save set through the `3860:00D9`
wrapper (`AX=3D02` read/write, `3D00` read, `3D01` write):

```text
C:\darkrun.GFF      AX=3D02
c:\darkrun.gff      AX=3D00
c:\save02.sav       AX=3D01
C:\CHARSAVE.GFF     AX=3D02   <- character pool
```

The stack at the CHARSAVE open carries the far returns `222E:32B2`
(party-screen code), `3E77:0553` / `3E77:09E2` (overlay runtime) and
`2D55:07EF`. The mounted data dir must contain `CHARSAVE.GFF`; if only
`CHARSAVE.GFF.bak` is present, restore it first or the save path never opens
the pool.
- The data-file opens all funnel through `3860:0009`, the resume point after
  the INT 21h call in the C runtime; `DSUN.EXE` is opened by the overlay
  runtime at `3E77:018E`/`3E77:028B`.
- Later opens use other wrappers (`5C8E:0AAE…`) and the Borland banner read was
  also observed, so filter by the name dump rather than by site alone.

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
   a parser access. Record CS:IP and dump that region of memory with
   `MEMDUMPBIN` (mind the 64 KB window and uppercase filenames).
4. **Map fields empirically.** Save, edit one byte of a `CHAR` record, reload,
   and observe the stat that changes.

## TODO

- [ ] Catch an overlay load (break at `3EA0:0004` / `3EB7:000D`; read `CX` and
      `DS:DX`) and record the live overlay base while `request 16`/`19` code is
      mapped.
- [ ] Record CS:IP of the CHARSAVE parser + memory layout of the runtime CHAR
      struct.
- [ ] Same session for `RGN*.GFF` load (ETAB/heap parse) later.

## Attack-line renderer and the weapon-stats computer

Traced from the sheet's damage format string `"%d%s*%dD%d%+d"` (DGROUP
`0x1d46`, file `0x4a6a6`; DGROUP base file `0x48960`, so
`DGROUP = file - 0x48960`).

**Renderer** - file `0x72ab1`, one caller-visible signature:

| arg | meaning |
| --- | --- |
| `[bp+0xa]` | attacks in **halves** (`>>1` printed, odd gets a literal `.5`) |
| `[bp+0xc]` | dice |
| `[bp+0xe]` | sides |
| `[bp+0x10]` | damage bonus |

Two callers, both in the same overlay module:

- `0x72a05` - the equipped-weapon path. Bonus =
  `arr20[si]+0xe` + `IT1R[di]+0x14` (enchant) + `0x508:0x5c(...)` +
  `0x508:0x52(si, di)`; dice/sides come from `arr20[si]+0xd/+0xc`; the
  rate comes from `charrec[combat[+4]] + 0x2a`.
- `0x727c6` - the unarmed path. Calls `0x5b8:0x7a(di, si, &sides,
  &dice, &attacks, &bonus)` first - **that is the weapon-stats computer**
  - then adds `0x508:0x5c(di)` to the bonus.

`arr20` is the array at DGROUP `0x1669` (stride `0x14`), indexed by the
same `si` that the save parser would call a record index; it is **not**
the 58-byte save combat record and its identity is still open.

`0x508:0x5c` and `0x508:0x52` are cross-overlay far calls. Resolving them
needs the VROOMM module map (overlay calls target fixed segments that the
manager swaps). Until then the two helpers are known only as "character
damage bonus" (`0x5c`) and a second `(si, di)` term (`0x52`).

Confirmed by the trace: the attack rate is stored in the character record
as half-attacks at `+0x2a` (live cast 3/3/2/2 = 1.5/1.5/1/1), which is
what the party loader now reads.

## Save states as live memory (tools/dsstate.py)

`tmp/dsbox/saves/*.sav` are **DOSBox-X machine snapshots**, not game saves:
a zip whose `Memory` entry is the full (~33 MB) RAM image, plus `CPU`,
`Vga`, `Dos`, `EMS` and friends. All twelve (`1-8`, `94-97`) are in-game
states with the party loaded (the names Cermak, K'ratchek and Cilla are in
every one).

The `Memory` section is not a raw flat image: it carries an 8-byte lead-in,
so `section_offset = physical + 8`. `tools/dsstate.py` recovers that shift
from the DGROUP marker and checks it the only way that matters - the
resulting DGROUP must be paragraph-aligned. Then:

    tools/dsstate.py STATE.sav --info      # sections, shift, DGROUP
    tools/dsstate.py STATE.sav --probe     # read the two known DGROUP markers
    tools/dsstate.py STATE.sav --dump 4b82:1d3e 48

The anchor is proven, not assumed: RAM at the recovered DGROUP is
**977 of 1024 bytes identical** to the EXE's DGROUP at file `0x48960`.
So `--dump seg:off` takes the exact address from an objdump listing.

### What it settled

The DGROUP far-pointer variables the sheet renderer loads (`0x165d` IT1R,
`0x1661` charrec, `0x1669` the 20-byte array) resolve to segments
`0x7742` / `0x7950` / `0x7a35`, but those regions contain allocator filler
(`0xcd` / `0xdd` / `0xde`) in every state, not the arrays. Either the
overlay sets those variables per call, or its `DS` is not DGROUP when it
reads them. That is now a runtime question with a working tool rather than
a static-analysis dead end - break on the read and look at `DS`.

### Re-trace 2026-12-06 (mcpc `--break-start` + `BPINT 21 AH=3D`)

The debug DOSBox-X now drives cleanly headless via `tools/debug/sl-dbg.sh`
(see [README](../../tools/debug/README.md)). With `--break-start -c "BPINT
21 3D" -c RUN`, each `INT 21 AH=3D` stops with the filename at `DS:DX`;
resuming steps to the next. The first opens, in order:

```text
 0  3e77:028b  C:\DSUN.EXE        overlay runtime, first open
 1  3e77:018e  C:\DSUN.EXE        second open
 2  3e77:0dbd  EMMXXXX0           EMS presence check
 3  3860:00d9  C:\GPLDATA.GFF     <- all game data via the C wrapper 3860:00d9
 4  3860:00d9  c:\darksave.gff
 5  3860:00d9  c:\darkrun.gff
 6  3860:00d9  C:\RGNFF.GFF
 7  3860:00d9  C:\SEGOBJEX.GFF
 8  3860:00d9  C:\RESOURCE.GFF
 9  3860:00d9  sound.cfg
10+ overlay loads (5c8e/5de8/7059/37e6/11a4) and DOS handle reads
```

Notes from this run:

- The wrapper site is **`3860:00D9`** here (the earlier table said `3860:0009`
  — that is the resume point after the INT 21h call; `00D9` is where the far
  return lands in this build).
- **`CINE.GFF` is not opened in the first ~60 stops.** Boot opens the nine
  files above, then spends many stops in overlay code (`5c8e`, `5de8`) doing
  header reads and Borland-banner reads (`5c8e:0ab9`) — CINE is loaded later,
  when the intro actually starts playing, not at the data-load phase.
- After the overlay loads the guest parks in a tight loop at
  **`5C8E:0AB9`**: `sub ax,es:[0008] / mov si,ax / or ax,ax / je 0AAB /
  add es:[0008],si / dec bx / ja 0AAB` — a counter/paging busy-wait, not an
  input wait. Under the headless build (MIDI `Opened device:none` — no
  soundfont/MT32 ROM) it does not advance past this to the title within the
  captured window, so the trace stops at the overlay-load phase. Reaching
  the main menu needs the audio/timing side working (or a longer real-time
  run); the `WIND_MAINMENU` load and `CHARSAVE.GFF` open are past this point.

### Startup reached the title (2026-12-06): CPU-calibrated timing

The lock-up at `5C8E:0AB9` is **not** a hang — it is the game's own
**CPU-speed calibration / busy-wait** (no timer IRQ; it burns cycles to
pace animation and audio). Under the default `cycles=fixed 7000` it takes
minutes of wall-clock to get through; at **`cycles=fixed 20000`** it
proceeds promptly. Confirmed path with the debug harness:

- boot → data loads (above) → overlay sound/init code in `5C8E`
  (`5C8E:0AB9` counter loop, then `5C8E:D01`, `9D2`, ...) →
- leaves the overlay (`1D36`, `0824`, `222E:32B2..` party-screen code) →
- the title text **"SHATTERED LANDS"** is loaded into DGROUP (found at
  `0x04DBC2`) and the WIND/UI banners are drawn (a `shot` of the planarent
  Mode-X buffer shows the window frames; the de-interleave is still wrong
  in `mcpc.py shot`, so the picture is striped) →
- `KEY Enter` advances the screen (`CS:IP` moves from the `2D55:0837`
  runtime-return loop to `222E:32CC`), so input is live at the title.

The speed matters because the game paces itself off CPU throughput, not
the PIT. So the harness config (`tools/debug/sl-debug-gog.conf`) should use
a higher fixed cycle count for capture; `7000` is the GOG play setting but
makes the trace crawl headless.

### DARKSUN.BAT: the real launch shell

The game is launched by `DARKSUN.BAT`, which picks the sound path by
hardware detection before running `DSUN.EXE`:

1. `GRAVIS` (Gravis detect) → if found and `%ULTRADIR%` set → require
   `SSI1.INI` (the GUS MIDI patch-library table, *not* a prefs file) →
   `lh ultramid -nssi1.ini -q` TSR → `dsun`.
2. else if `%ARIA%` set → `lh miditsr gm2.bnk` (falls back to `gm1.bnk` on
   low memory) → `dsun` (uninstalled with `miditsr /U /I` after).
3. else (`RUN_GAME`) → run `dsun` directly, relying on the card DOSBox
   emulates (no TSR).

Under DOSBox-X neither GRAVIS nor ARIA is set, so it runs `DSUN.EXE`
directly and the game drives the emulated MPU-401 (330h) + SB (220h).
The `.ADV` driver names in `sound.cfg` are the driver modules the game
*would* load on such cards; they are absent here and unused.

### SOUND.CFG (the game's sound preferences, 59 bytes, little-endian u16)

```
off  bytes        value   meaning
0x00 30 03       0x0330  MPU-401 base port
0x02 ff ff ff ff ff ff      MIDI IRQ/DMA/DMA16 = -1 (polled, unused)
0x08 69 00       105     (MIDI device id / IRQ slot; unused here)
0x0A 20 02       0x0220  Sound Blaster base port
0x0C 05 00       5       SB IRQ
0x0E 01 00       1       SB low DMA
0x10 01 00       1       SB high DMA
0x12 7b 00       123     (SB DSP/mixer selector)
0x14 01 00       1
0x16 "mt32mpu.adv\0"    MIDI driver module name
0x23 "sbpdig.adv\0"     digital-audio driver module name
0x32 03 00 03 00 08 00 02 00 00   driver option blob
```

The values match the stock SB16 setup exactly (MPU 330h; SB 220h / IRQ 5 /
DMA 1), so DOSBox's `[sblaster]` + `[midi] mpu401=intelligent` satisfy it.
The GOG `sound` settings program writes this file; it is read at boot (the
9th open in the file trace).
