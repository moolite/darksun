---
title: Running the Games
---

# Running the Games (known-good setup)

Confirmed working 2026-11-11: intro → gameplay, MT32 music, on this machine.

## dosbox-staging + GOG confs + MT32 (the reference setup)

```sh
# one-time: MT32 ROMs (already symlinked from ~/.config/dosbox-x/mt32)
mkdir -p ~/Games/DOS/DarkSun/SL/mt32-roms
ln -sf ~/.config/dosbox-x/mt32/*.ROM ~/Games/DOS/DarkSun/SL/mt32-roms/

cd ~/Games/DOS/DarkSun/SL
dosbox-staging -conf dosbox_darksun.conf -conf staging-mt32.conf -conf dosbox_darksun_single.conf
```

`staging-mt32.conf` (checked into `tools/debug/` as `staging-mt32.conf`, copy
into the SL dir):

```ini
[sdl]
fullscreen = false
[midi]
mididevice = mt32
```

Why each piece matters:

- GOG's `dosbox_darksun.conf`: `svga_s3`, 32 MB, SB at `A220 I5 D1 H5 T6`.
- GOG's `dosbox_darksun_single.conf`: mounts `data` as C: and runs the
  `DARKSUN.BAT` shell.
- `mididevice = mt32`: the game's music is General MIDI via the Mel/MILES
  stack; with MIDI unavailable the game exits. MT32 ROMs live in
  `~/.config/dosbox-x/mt32` (staging looks in `./mt32-roms/`, CWD-relative).
- Note: GOG's conf sets `mididevice = default`, which staging rejects — the
  extra conf layer must come **after** it on the command line.

## What does NOT work (documented so we never re-try)

- dosbox-x 2026.05 (`--enable-debug=heavy`, debugger works fine) with any SB
  config tried: Mel driver fatal `DSP Detect Fail` even though MIDI (MT32) is
  up and a hand-rolled probe of DSP ports 0x226/0x22E/0x22A returns 0xAA.
  Emulated DSP passes the textbook probe; Mel wants something else. MILES-era
  digital sound detection is dosbox-x-hostile for this title.
- dosbox-staging with MIDI unavailable (`mididevice=default` rejected → auto →
  ALSA none): same silent exit. **MIDI must be up.**
- GOG's bundled dosbox 0.74 via `steam-run ./start.sh`: runs, but SDL1.2
  dual-monitor window placement is broken on this machine. (Needs the patched
  libs we made: `libFLAC.so.8` + `libcaca.so.0` copied into
  `dosbox/libs/x86_64/`.)

## Debugger builds

- dosbox-x debug build: `nix develop` ships it (`--enable-debug=heavy`).
  Debugger TUI works; keystroke injection into the TUI from herdr panes is
  unreliable — drive it by hand when needed.
- dosbox-staging also logs well without the TUI (`-debug`-style logging to
  file, and guest CON/file I/O observable via `--log` options).
