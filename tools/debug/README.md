# tools/debug — driving the original in DOSBox-X

Two layers:

- **mcpc.py** — CLI (and a small relay daemon) for the debugger MCP control
  channel. **DOSBox-X is the TCP server** (`mcp_server=<port>`): it listens
  on 127.0.0.1 and mcpc connects as a client. `mcpc.py start --detach`
  launches it in the background and returns once it is listening; every
  other command auto-starts the daemon if it is not running, so you normally
  never think about it. Needs the debug build from the devShell
  (`nix/packages/dosbox-x-debug.nix`).
- **ds1sym.py / ds1dbg.py** — the DS1 runtime symbol map and typed readers
  built on top of it.

## Quick start

```sh
# start DOSBox-X in the background (returns as soon as it is listening)
tools/debug/sl-dbg.sh start          # or: python3 tools/debug/mcpc.py start --detach ...

# then just use commands; the daemon auto-starts if needed
tools/debug/sl-dbg.sh screenshot /tmp/menu.png
tools/debug/sl-dbg.sh watch 4b7a:9e18 2 --duration 5   # who reads a var


# 3. inspect
python3 tools/debug/ds1dbg.py --state-dir /tmp/ds1 ds
python3 tools/debug/ds1dbg.py --state-dir /tmp/ds1 party --chains
python3 tools/debug/ds1dbg.py --state-dir /tmp/ds1 item 193
python3 tools/debug/ds1dbg.py --state-dir /tmp/ds1 chain 514
```

Resume with `mcpc.py run --state-dir ...`.

## mcpc commands

| command | what it does |
|---|---|
| `exec CMD` | one debugger command, reply printed |
| `read ADDR [LEN] [--out F]` | dump bytes (hex + ASCII, or raw to a file) |
| `write ADDR HEX` | set bytes (`SMV`, linear address) |
| `find HEX [--start A --len N]` | search guest memory |
| `shot OUT.png` | VGA A000:0 + `VGA DACPAL` → PNG (**chain-4 modes only**; use `screenshot` for planar Mode X) |
| `screenshot OUT.png` | **real framebuffer → PNG**, all VGA planes, correct for Mode X. Arms a raw capture (MCP `SCREENSHOT`); written at the next vsync while the guest is running. Path must be an absolute host path. |
| `watch ADDR [LEN] [--duration S]` | read-watchpoint: resume, wait S seconds while you interact, then report every distinct code site (`cs:eip`) that **reads** the address. Answers "who acts on the click/state". Arms `BPMR`; hits stream as `readwatch` events. |
| `regs` | `CPU` dump |
| `key NAME [down\|up]` | inject one key into the emulated 8042 (works with the game's own INT 09 path) |
| `type TEXT` | type a string (queued, throttled to the keyboard buffer) |
| `loadstate N` / `savestate N` | save-state slot N (1..100), no GUI |
| `writebin FILE SEG:OFF` | copy a host file into guest memory |
| `run` | resume via the debugger pty |
| `console TEXT` | type a command into the debugger UI |
| `status` / `stop` | daemon state |

Addresses accept `seg:off`, `0xHEX` or `HEX` (hex).

`MEMDUMPBIN` writes into the DOSBox process CWD; `start` records it in
`<state-dir>/cwd`, and `read` matches the file case-insensitively (the
debugger may upper-case names).

Limits worth knowing:

- `MEMDUMPBIN` addresses are `seg:off`, so `read`/`shot` top out below 1 MB.
- `BPM` fires on **writes**; `BPMR seg:off [len]` (patched build) adds read
  watchpoints, which need `-set "cpu core=normal"` because the dynamic cores
  inline their loads.
- `EXEC` is only serviced while the debugger is paused (`BREAK`, or
  `-break-start`).
- Save states written by the *release* DOSBox-X crash the patched debug
  build on resume (the two builds register different state components; the
  memory still reads correctly, execution does not). Make states with
  `mcpc.py savestate N` from the debug build and reuse those.

## ds1dbg

`ds1dbg.py [--state-dir D] [--ds HEX] [--handles LINEAR] CMD`

| command | output |
|---|---|
| `ds` | DS / DGROUP |
| `pool` | item pool, combat, charrec, IT1R, NAME and handle-table bases |
| `item N [--chain]` | one 21-byte instance (name, slot, IT1R dice/AC, special) |
| `chain H` | walk `handle -> item -> next` |
| `party [--chains]` | the four combat records and their three chains |
| `it1r N` / `name N` | base-stat row / name pool entry |
| `handles [--lin A]` | locate and list the live handle table |

The DGROUP pointers come from the original's own code (`les bx,[0x165d]`
etc., see `wiki/formats/objects.md`). The handle table is found
structurally (free rows carry their own ordinal).

**Note:** these structures only exist once a save is loaded; at the main
menu the DGROUP pointers are zero.

## Gotcha: the game writes its data dir

DS1 rewrites `DARKRUN.GFF` while it runs (starting a new game replaced our
110 KB save with the 991-byte placeholder). Copy the data to a scratch dir
and mount that; keep `tmp/ds1-mcp-data` for the engine tests.

## Verified with the patched build (2026-11-24)

| feature | evidence |
|---|---|
| `KEY`/`TYPE` | `type "ver"` at the Z: prompt printed the DOSBox-X banner; in-game `key Escape` opens the EXIT/SAVE menu and Escape closes it (the main menu itself is mouse-driven) |
| `LOADSTATE`/`SAVESTATE` | `savestate 9` wrote `save/9.sav`; `loadstate 9` restored it and `EV DS` kept working (the daemon reconnects after the load drops the socket). **But the reconnect is not reliable** (2026-12-06): after loading a state saved at the main menu the emulator closed the control connection and the daemon wedged in "waiting for reconnect" — even `stop` could not reach it. Recovery: `pkill -9 -f mcpc.py` (or kill the pid), `rm -rf /tmp/ds1`, then `sl-dbg.sh start`. Prefer re-booting over loadstate when iterating on menus. |
| `BPMR` | `BPMR 40:1A` + a key press stopped at `F000:CFC5` and emitted `readwatch watch=0 ...` (`BPMRLIST` shows the hit) |

## Mouse injection (`MOUSEMOVE` / `MOUSEBUTTON`)

Patch `0005-mcp-mouse` adds two MCP verbs that drive the *emulated* mouse
through DOSBox-X's own mouse state (`Mouse_DebugSetPosition` in
`src/ints/mouse.cpp` plus the existing `Mouse_ButtonPressed/Released`), so
clicks reach the guest no matter what SDL or the X server are doing:

```
MOUSEMOVE x y [user]     # absolute *guest* coordinates (INT 33h pixels);
                         # queues a motion event so INT 33h fn 3 sees it
MOUSEBUTTON left|middle|right down|up
```

A read watch (`BPMR`) also STOPS the CPU when it fires, so arming one on a
frequently-read address (e.g. `40:1A`) freezes the game; clear it with
`BPMRCLEAR` before interactive work.

`MOUSESTATE` reports `x=… y=… buttons=… ps2=…`, which is how the helper is
verified: a press must leave `buttons=1` set. `ps2` is the guest's PS/2
mouse-callback flag; `Mouse_AddEvent()` drops button events while it is set,
so the debug press/release lifts it for the duration of the call. (DS1 runs
with `ps2=0`, so this only matters for games that hook the callback.)

`mcpc.py` wraps them as `mouse X Y`, `button WHICH down|up`,
`click X Y [WHICH] [--hold 0.12]`, `drag X1 Y1 X2 Y2 [WHICH]` and
`mousestate`.

DS1 items move by PICK-AND-PLACE, not by press-drag (user-confirmed
2026-11-25): click the item and it attaches to the cursor while the valid
targets highlight; move; click the target to place it. Clicking a portrait
as the second target moves the item into that character's inventory.

`pickplace X1 Y1 X2 Y2` performs exactly that pair (click, move, click);
`drag` (press, move held, release) is kept for real drag UIs but is NOT how
DS1 moves items. A single click on an icon only picks it up, so a
click-only test reports "nothing happens" `click` holds the button for 120 ms
because the game samples the INT 33h button state once per frame — a
press/release inside one frame is invisible.

Buttons follow INT 33h numbering: `MOUSEBUTTON 0` = left, `1` = **right**,
`2` = middle (the `left|right|middle` names map accordingly). Getting that
backwards silently swaps right and middle.

Coordinates are guest pixels (320x200 for DS1). Map them to the 960x720
window with image_x = 3.0 * guest_x and image_y = 3.6 * guest_y.

TWO CAPTURE TRAPS, both hit during the inventory work:
- DOSBox places its window at (192,184) on the 1024x768 Xvfb screen, so the
  bottom ~140 px (the party screen's coloured view buttons and the
  CLERIC/LEVEL row) are OFF SCREEN. `import -window <id>` then returns a
  cropped 832x584 image and menus look complete when they are not. Fix:
  `xdotool windowmove <id> 0 0` once, and capture the root window cropped to
  960x720+0+0.
- Screenshots fed back for inspection may be downscaled, so measuring them
  gives the wrong scale. Crop the region of interest instead of measuring a
  scaled full shot.

Why it exists: X injection into a windowed DOSBox on a bare Xvfb display was
unreliable — without a window manager focus keeps changing, and only the
first click after releasing the capture registered (`autolock` / Ctrl+F10).
Driving `mouse.x/mouse.y` directly sidesteps all of it and works with
`--dummy` video too.

## Save-state dialogs are suppressed

A state saved by one program and loaded by another makes DOSBox-X raise a
**modal** ("Program name mismatch. Load the state anyway?"), and a modal
blocks the emulator *and* every MCP command until someone clicks it —
terminal for a headless run. `mcpc.py start` therefore always passes:

```
-set "dosbox forceloadstate=true"   -set "dosbox saveremark=false"
```

`forceloadstate` also covers the version, memory-size and machine-type
warnings (all four go through `loadstateconfirm()` in
`src/misc/savestates.cpp`), and `saveremark` skips the save-remark prompt.
Both are stock DOSBox-X options, so no patch is needed; `-set` overrides the
config files regardless of argument order. Verified by loading slot 95 (saved
program `DSUN`) straight into the slavepens scene with no prompt.

Not verified live: the Ctrl+Alt chords (XTest modifier combos are unreliable
in this Xvfb session; stock DOSBox chords fail the same way). The binds are
created through the same `CreateStringBind` path as the stock ones, and
`tools/debug/ds1.map` is the fallback if a real keyboard shows otherwise.

## Key bindings without function keys

The defaults are F-key chords (`F12`+`L` load state, `Alt+Pause` debugger,
`Ctrl+F1` mapper, …). Two workarounds:

1. **Mouse only** — the DOSBox-X menu bar is always visible; `Main` has the
   mapper editor and the state save/load entries.
2. **Custom mapper file** — `tools/debug/ds1.map` (generated by
   `gen-mapper.py` from DOSBox-X's `DefaultKeys` table) keeps every key
   passthrough and adds:

   | chord | action |
   |---|---|
   | Ctrl+Alt+S / L | save / load state |
   | Ctrl+Alt+N / P | next / previous slot |
   | Ctrl+Alt+M | mapper editor |
   | Ctrl+Alt+T | toggle menu bar |
   | Ctrl+Alt+F | fullscreen |
   | Ctrl+Alt+Space | pause |
   | Ctrl+Alt+X | screenshot |
   | Ctrl+Alt+D | debugger |
   | Ctrl+Alt+Q / R | quit / reset |

   Use it with `-set "sdl mapperfile=$PWD/tools/debug/ds1.map"` (or
   `mapperfile =` in the conf). The file is `[sdl]` lines of
   `<event> "<mods> key <scancode>"`; `mod1`=Ctrl, `mod2`=Alt, `mod3`=Shift
   and the key is an SDL2 scancode.
   `-set "sdl mapperfile=PATH"` points DOSBox-X at it.

Once the DOSBox patch lands (`tools/debug/dosbox-patches/`), these chords
can be default binds instead of a separate file.

## Building the debug DOSBox-X (gotcha)

The debug build is the patch-carrying `dosbox-x` of the devShell:

```sh
nix develop -c which dosbox-x     # -> .../4g32qxi...-dosbox-x-2026.10.01/bin/dosbox-x
```

`nix build .#dosbox-x-debug` can return a path **without rebuilding** (the
flake eval resolves to a cached derivation); if the binary ever lacks MCP,
force it from the explicit derivation:

```sh
nix-store --realise "$(nix eval --raw .#dosbox-x-debug.drvPath)"
```

Verify the feature is really in the binary (note: `bin/dosbox-x` is a 400-B
`wrapProgram` shell wrapper — grep the **real** binary):

```sh
strings -a "$(dirname "$(readlink -f "$(nix develop -c which dosbox-x)")")/.dosbox-x-wrapped" \
  | grep -E 'mcp_server|LOADSTATE|BPMR'
```

`mcp_server`, `LOADSTATE`/`SAVESTATE`, `BPMR`/`BPMRLIST`/`BPMRCLEAR` present
means the patches + `--enable-debug=heavy` + `C_SDL2_NET` all took. A build
that only shows the plain DOSBox-X strings means SDL2_net was not found at
configure (the `C_SDL2_NET` guard in `src/debug/debug_mcp.cpp`); check the
build log for `checking for SDLNet_Init in -lSDL2_net ... yes` and
`Using SDL2_net (SDL2): internal modem and IPX enabled`.

## Quick start (headless): sl-dbg.sh

    tools/debug/sl-dbg.sh start      # boots the game in the debug build, daemon stays up
    tools/debug/sl-dbg.sh exec BREAK # pause into the debugger prompt
    tools/debug/sl-dbg.sh regs
    tools/debug/sl-dbg.sh run        # resume
    tools/debug/sl-dbg.sh stop

It enters `nix develop` (so `which dosbox-x` is the debug build), starts
Xvfb on :99 if there is no display, mounts the GOG data and runs
`DARKSUN.BAT`. The game is Mode X, so `mcpc.py shot` cannot decode it
(chain-4 only) — take screenshots with an X capture instead.

## trace.py — breakpoint / single-step harness

`tools/debug/trace.py` is the one-command instrumentation harness: set a
breakpoint at a `SEG:OFF`, and on each hit capture the registers
(`EV CS IP DS ES SS`) + any requested memory windows (`MEMDUMPBIN`), then
resume; or single-step N instructions dumping registers each step. Every
record is appended to a log file.

```sh
# break on a busy routine; 3 hits; dump 16 bytes at ES:0 each time
tools/debug/trace.py bp 5C8E:0AAE --max-hits 3 \
    --dump 4906:0:16 --out /tmp/tr.log

# single-step 8 instructions from the current (paused) position
tools/debug/trace.py steps 8 --dump 4906:0:16 --out /tmp/tr.log

# one-off reads
tools/debug/trace.py regs
tools/debug/trace.py dump 4906:0:32
tools/debug/trace.py resume            # EXEC RUN
```

Options: `--state-dir D` (mcpc daemon, default `/tmp/dosbox-mcp`; the oracle
uses `/tmp/gplo`), `--out FILE`, `--resume-timeout S`, `--poll S`, `--delay S`.
Global options may go before or after the subcommand.

### Debugger verbs it relies on (verified 2026-12-07, patched build)

| need | command | how |
|---|---|---|
| breakpoint | `EXEC BP SEG:OFF` | reply `DEBUG: Set breakpoint at SEG:OFF` |
| clear | `EXEC BPDEL *` | drops the harness bp and stale bps |
| registers | `EXEC EV CS IP DS ES SS` | values on the line **after** `EV of '...' is:` |
| memory | `EXEC MEMDUMPBIN seg off len FILE` | via `mcpc.mem_dump` (reads DOSBox CWD) |
| resume | `EXEC RUN` | `RUN` is a `ParseCommand` verb; every EXEC runs through it. **`mcpc.py run` does NOT work** — it types `RUN` into the pty console with a `\r` terminator, which `cbreak()` reads as backspace |
| single step | pty console `ESC [ 23 ~` + `\n` | F11 trace-into; advances exactly one insn (retried if CS:IP did not move) |

`T`, `P`, `TRACE` are **not** debugger commands (`*** Debugger command not
recognized`); stepping is only reachable as the F11/F10 key events, sent as
VT sequences into the pty. The harness always prefixes console input with
~64 backspace bytes (`\x7f`) because the ncurses input line accumulates stale
text that would otherwise merge with the command. Plain BP hits are **not**
pushed as MCP events (only `readwatch` is), so a hit is detected by polling
`EV CS IP` until it equals the bp; to re-fire a bp on a tight loop the harness
drops it, single-steps past the stop, re-arms it, and RUNs again.

Limits (same as above): the console pty must exist (`mcpc.py start --pty`, the
default); `EV` while the guest runs is a racy instantaneous sample, so only
trust it once a bp has frozen the CPU. `steps` requires the guest to already be
paused (`mcpc.py exec BREAK`).
