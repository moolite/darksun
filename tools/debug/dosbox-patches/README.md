# DOSBox-X patches

Unified diffs against the nixpkgs `dosbox-x` source, applied by
`nix/packages/dosbox-x-debug.nix` (list the file in `localPatches` there).

Planned:

1. **0001-key-chords** — add non-F-key default chords in
   `src/gui/sdl_mapper.cpp` (`CreateDefaultBinds`):
   `savestate "mod1 mod2 key 22"`, `loadstate "mod1 mod2 key 15"`,
   `nextslot`/`prevslot`, `debugger "mod1 mod2 key 7"` (D), `scrshot`,
   `fullscr`, `togmenu`. `mod1`=Ctrl, `mod2`=Alt, `mod3`=Shift; the key
   spec is `key <SDL scancode>`. Binds are additive, so the F-key defaults
   keep working.
2. **0002-mcp-verbs** — extend `src/debug/debug_mcp.cpp`'s
   `ParseControlRequest`/`ProcessControlCommand` with:
   - `KEY <name> [down|up]` / `TYPE <text>` via `KEYBOARD_AddKey()`
     (bypasses SDL/X; feeds the emulated 8042 so the game's own INT 09
     handler sees the keys);
   - `LOADSTATE <slot>` / `SAVESTATE <slot>` via the SaveState API;
   - `READBIN`/`WRITEBIN` for binary payloads over the socket;
   - an async `EVENT bp` emission from the breakpoint handler (the unused
     `ControlServer_SendEvent` hook).
3. **0003-read-watch** — optional `BPMR`/`BPMRW`: read watchpoints through
   the heavy-debug memory read path.
4. **0004-mcp-main-loop** / **0005-mcp-mouse** — MCP main-loop hooks and
   mouse verbs (`MOUSEMOVE`/`MOUSESTATE`/`MOUSEBUTTON`).
5. **0006-mcp-screenshot** — add the `SCREENSHOT <path>` verb: arms a raw
   (all-planes) VGA capture (`CAPTURE_RAWIMAGE`) that writes a PNG to the
   given path at the next vsync, headless (no capture-dir naming, no modal
   dialog). This is how Mode-X screens come out correctly; `mcpc.py
   screenshot` drives it. Touches `src/hardware/vga_draw.cpp`,
   `include/video.h`, `src/debug/debug_mcp.cpp`.
6. **0007-mcp-server** — flip the MCP transport: DOSBox-X now **listens**
   on `127.0.0.1:mcp_server` and accepts the client, instead of dialling
   out to a Python server (the emulator being the client was backwards).
   `Connect()` becomes bind + non-blocking accept (listener socket kept
   across client disconnects; closed in `ControlServer_Stop`). Touches
   `src/debug/debug_mcp.cpp`.

Regenerate a patch:

```sh
nix build .#devShells... # or: nix develop -c true  (source is fetched)
# edit the tree, then: diff -u old new > 000N-name.patch
```
