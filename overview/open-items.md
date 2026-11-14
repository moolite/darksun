---
title: Open items and runtime status
---

# Open items and runtime status

A living register of what is **verified at runtime**, what is still static
inference, and what is unresolved. Evidence lives in the linked pages; this
page only tracks status and the next probe.

## Runtime-verified (DOSBox-X MCP trace)

| item | evidence | page |
|---|---|---|
| Debugger MCP control works (`mcp_server`, `tools/debug/mcpc.py`) | PING/CPU/EV/BP/DOS MCBS over the line protocol; resume via pty `RUN` | [debugging](../exe/debugging.md) |
| Save-state load (slot 8, F12+L) | console: `Loading state from slot: 8` / `Loaded. (Slot 8)` | [debugging](../exe/debugging.md) |
| Resident image mapping | `linear = file + 0x2E40` (PSP `0x0814`), relocations `+0x824`; load module ends `file 0x582A0` | [debugging](../exe/debugging.md) |
| Overlay base `0x52EB0` | `INT 21 AH=42` on handle 5 seeks `0x52EA0` / `0x52EB0`; payload seeks `0x60BC0`, `0x62030` | [debugging](../exe/debugging.md) |
| Overlay loader sites | reads at `3EA0:0004` / `3EB7:000D`; boot + in-game payload loads (`0x6A3B0`, `0x750E0`, `0x5D990`, `0x5C8B0`, `0x5FEC0`, `0x6FDD0`) | [debugging](../exe/debugging.md) |
| Boot file opens | `DSUN.EXE` via `3E77:018E/028B`; data files via `3860:0009` (GPLDATA, DARKSAVE, DARKRUN, RGNFF, SEGOBJEX, RESOURCE, sound.cfg, CINE) | [debugging](../exe/debugging.md) |
| `CHARSAVE.GFF` not opened at boot | boot open trace; loaded later (party/save screen) | [debugging](../exe/debugging.md) |
| Request 16 real handler | file `0x62FD9` = overlay 15 entry `0xFA9` (payload `0x62030`); boot read at segment `0x62C3` | [gpl-host-api](../exe/gpl-host-api.md) |
| Request 19 handler | stub overlay module `0x15E` (file `0x8008E`): `mov word [0x116A],1` | [gpl-host-api](../exe/gpl-host-api.md) |
| Input path | synthetic clicks advance the Yes/No prompt; the response menu ignores them; BIOS-buffer/key injection does not work | [debugging](../exe/debugging.md) |

## Still static inference (probable/provisional)

From [gpl-host-api](../exe/gpl-host-api.md) §6–7:

- DS1: 2, 3, 5, 6, 7, 14 (provisional), 16, 18, 19, 20.
- DS2: 1, 2, 3, 6, 7, 15, 19, 20, 26, 27, 29/30, 33, 36, 38, 44, 46, 47, 48, 51.
- Query arms 2/3/5 (typed hooks exist, original routines unconfirmed).

## Unresolved

- **Live request arguments (`P0..P3`)**: request 16 is **live-confirmed** —
  handler at `0x6276:0FA9`, P2 read at `[bp+6]`, cache `0xD9A`=`0x11`, clean
  return. Request 19's handler (stub overlay module `0x15E`) still needs the
  stub overlay resident (seek `CX:DX = 0007:FF30`).
- **CHARSAVE parser `CS:IP`** and the runtime `CHAR` layout (314-byte record):
  open the party/save screen under `BPINT 21 3D`.
- **RDFF field-id resolution during live execution**: `gplrun` resolves field
  accesses against `SEGOBJEX.GFF`/`OBJEX.GFF`. The `B1–BF` bytes are *expression
  operands*, not standalone instructions — running them as entry points fails
  with "unsupported param kind" — so they are reached through enclosing
  instructions. SL chunks 1–218 ran without hitting one within 20k steps;
  needs a deeper entry or DS2 data. (`setrecord` does execute live:
  `obj=0x118 depth=1 value=8` from chunk 2 at `0x109`.)
- **Overlay directory/runtime map**: which overlay loads at which segment;
  payloads are per-boot segments, buffers reused.
- **Formats**: RGN `param`/ETAB high byte, event payload table, `RDFF`/`SCMD`/
  `OJFF`/`BMP` schemas, CINE chunk payloads, save ancillary kinds.
- **Engine slice**: 8-directional/wall-follow movement, combat rounds, trigger
  dispatch.

## Next probes

1. Deterministic trigger: patch an active GPL chunk (or the VM state) to issue
   request 16/19, then catch the stub-overlay seek `0007:FF30` and derive its
   base; arm `base+0x11C` and `base+0x15E`.
2. Party/save screen: `BPINT 21 3D` + name dump to capture the CHARSAVE open
   and the parser.
3. DS2 corpus: run `gplrun` with `OBJEX.GFF` to find a live `B1–BF` access for
   the RDFF proof.
