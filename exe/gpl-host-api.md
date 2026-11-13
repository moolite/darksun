---
title: GPL host API (engine services)
---

# GPL host API

The VM decodes bytecode and expressions; everything that touches game state is
a **host** call. This page records the static evidence for that boundary and
the request-code dispatch tables, and documents the C interface in
`engine/include/engine/gplhost.h`.

`tools/gplreq.py DSUN.EXE [--json]` reproduces both tables below by walking
the MZ header, stub descriptor, overlay payload and dispatcher. Add
`--code N` to disassemble one arm with correct bounds.

## 1. Where Request (0x22) goes

The VM's Request handler pushes the four decoded parameters and calls an
overlay stub. Both games use the same shape; only addresses differ.

### DS1

| step | address |
|---|---|
| dispatch-table slot 0x22 | file `0xa978` |
| push P3..P0 from VM `es:0xbc..0xc0`, then `lcall 0x42e0:0x61` | `0xa98e..0xa9aa` |
| stub segment `0x42e0`, descriptor | file `0x48200` |
| descriptor payload `+0x2d080` from overlay base `0x52eb0` | code file `0x7ff30` (size `0x140b`, 22 stubs) |
| request dispatcher entry (stub index 13) | module `0x0000` |
| bounds check `dec bx; cmp 0x13` (codes 1..20) | `0x7ff45` |
| jump table (20 words) | module `0x0177`, file `0x800a7` |

### DS2

| step | address |
|---|---|
| dispatch-table slot 0x22 | file `0xd444` |
| `lcall 0x4787:0x66` | `0xd46b` |
| stub segment `0x4787`, descriptor | file `0x4ca70` |
| descriptor payload `+0x34840` from overlay base `0x57580` | code file `0x8bdc0` (size `0x28a0`, 40 stubs) |
| request dispatcher entry (stub index 14, entry `0x169`) | module `0x0169` |
| bounds check `dec bx; cmp 0x34` (codes 1..53) | `0x8bf3f` |
| jump table (53 words) | module `0x06c7`, file `0x8c487` |

Overlay mapping follows `overlay-formats.md`: file = MZ header size +
segment×16 for descriptors, and payload = overlay-area base + descriptor
dword. Overlay code is segment-relative; a handler's module offset is the
file address minus the payload file address.

## 2. DS1 request codes (1..20)

Module offsets from the jump table; file = `0x7ff30 + offset`.

| code | module | file | evidence / meaning |
|---:|---:|---:|---|
| 1 | `0x0025` | `0x7ff55` | rest (pushes 1, calls `0x73d`); docs: 1/4 rest |
| 2 | `0x0035` | `0x7ff65` | pushes object + P2, calls `0x167` |
| 3 | `0x0040` | `0x7ff70` | pushes P2/P3 + object, calls `0x1bd` |
| 4 | `0x0052` | `0x7ff82` | rest variant (pushes 0 to `0x73d`) |
| 5 | `0x0059` | `0x7ff89` | activate object (push object → `0xcf`) |
| 6 | `0x0060` | `0x7ff90` | pushes P2, calls `0x9f7` |
| 7 | `0x006b` | `0x7ff9b` | far `0x13f:0x90`, P2/P3 + object → `0xa11` |
| 8 | `0x008b` | `0x7ffbb` | random encounter: local `0xcb4` = file `0x80be4` (combat-flow) |
| 9 | `0x009c` | `0x7ffcc` | set state; object>0, calls `0xe4c` |
| 10 | `0x00e4` | `0x80014` | mask `0x40` + P2/P3 → far `0x58:0x52` (flag write) |
| 11 | `0x00f3` | `0x80023` | mask `0x40` → far `0x58:0x83` (flag write) |
| 12 | `0x00f7` | `0x80027` | mask `0x80` → far `0x58:0x83` (flag write) |
| 13 | `0x00fc` | `0x8002c` | mask `0x80` → far `0x58:0x83` (flag write) |
| 14 | `0x010c` | `0x8003c` | local `0xf19` |
| 15 | `0x0113` | `0x80043` | pushes 1, far `0x88:0x2927` |
| 16 | `0x011c` | `0x8004c` | far `0x530:0xa2` with P2 byte |
| 17 | `0x0128` | `0x80058` | coordinate-place: object<0, coords <<4, far `0x600:0x43` |
| 18 | `0x0151` | `0x80081` | P2 + object → `0x120c` |
| 19 | `0x015e` | `0x8008e` | sets word `0x116a = 1` |
| 20 | `0x0166` | `0x80096` | P2 → `0x12e9` |

Codes appear in scripts as `request N, object, arg2, arg3`; the overlay
handler reads the code at `[bp+6]`, the object at `[bp+8]`, and the two dword
arguments at `[bp+0xa]`/`[bp+0xe]`.

## 3. DS2 request codes (1..53)

Module offsets from the DS2 jump table (`0x8bdc0 + offset`). Handler identity
is not yet decoded for every arm; documented ones are marked.

| code | module | notes |
|---:|---:|---|
| 1 | `0x02b1` | |
| 2 | `0x02bf` | |
| 3 | `0x02cc` | |
| 4 | `0x02e0` | rest variant (same family as DS1 1/4) |
| 5 | `0x02e8` | activate; pair-carrying applier arm |
| 6 | `0x02f9` | |
| 7 | `0x0312` | |
| 8 | `0x0326` | |
| 9 | `0x0339` | set state |
| 10 | `0x03bc` | |
| 11 | `0x03c1` | |
| 12 | `0x03c6` | |
| 13 | `0x03cc` | |
| 14 | `0x03d2` | |
| 15 | `0x03f3` | |
| 16 | `0x06c1` | default/no-op arm |
| 17 | `0x03fd` | coordinate-place |
| 18 | `0x0427` | pair-carrying applier |
| 19 | `0x0438` | |
| 20 | `0x045a` | routes elsewhere (not an applier) |
| 21 | `0x0466` | routes elsewhere (not an applier) |
| 22 | `0x046d` | pair-carrying applier |
| 23 | `0x047e` | pair-carrying applier |
| 24 | `0x048f` | pair-carrying applier |
| 25 | `0x04c4` | |
| 26 | `0x04e0` | |
| 27 | `0x04ef` | |
| 28 | `0x0502` | |
| 29 | `0x051f` | |
| 30 | `0x0527` | |
| 31 | `0x052f` | resident flag-matrix bit OR |
| 32 | `0x053f` | resident flag-matrix AND-out |
| 33 | `0x0562` | |
| 34 | `0x0623` | |
| 35 | `0x062c` | |
| 36 | `0x0635` | |
| 37 | `0x0657` | elevator operate (3-case) |
| 38 | `0x063d` | |
| 39 | `0x03e3` | send/move to destination |
| 40 | `0x04a0` | pair-carrying applier |
| 41 | `0x054f` | pair-carrying applier |
| 42 | `0x06c1` | default/no-op arm |
| 43 | `0x06c1` | default/no-op arm |
| 44 | `0x04d4` | |
| 45 | `0x04b1` | |
| 46 | `0x025e` | |
| 47 | `0x020b` | |
| 48 | `0x01da` | |
| 49 | `0x01fb` | quantity set; pair-carrying applier |
| 50 | `0x06a0` | |
| 51 | `0x01ac` | |
| 52 | `0x03da` | |
| 53 | `0x018e` | tile-center placement via module-32 stub |

## 4. Host interface

`engine/include/engine/gplhost.h` defines `gpl_host`; install it with
`gpl_vm_set_host`. The VM keeps presentation callbacks separate
(`gpl_vm_set_text/menu/input/fields`).

| VM opcode | host entry | result |
|---|---|---|
| `0x22` request | `request(code, object, arg2, arg3)` | acc = return |
| `0x0F` getstatus | `service(0x0F, p, n)` | acc = return |
| `0x10` getlos | `service(0x10, …)` | acc = return |
| `0x1A` nextto | `service(0x1A, …)` | acc = return |
| `0x25` clone | `service(0x25, …)` | acc = return |
| `0x34` getparty | `service(0x34, …)` | acc = return |
| `0x3D` readorders | `service(0x3D, …)` | acc = return |
| `0x41` setother | `service(0x41, …)` | acc = return |
| `0x49` setthing | `service(0x49, …)` | acc = return |
| `0x80` get range | `service(0x80, …)` | acc = return |
| all other engine ops | `service(opcode, params, n)` | return ignored |
| `0x33` search | `search(target, tail, len)` | acc = return |
| `0x40` setrecord | `setrecord(object, fields, depth, value)` | acc = return |

If no host is installed, engine opcodes fall back to the generic effects
callback, so existing tracing tools keep working. `gpl_request_name()` maps
known codes to names; `gplrun` installs a logging host, so running a chunk
shows semantic calls, e.g. `request 17 (place) obj=-8304 a2=14 a3=65`.

## 5. Open work

- Name every DS1/DS2 request arm (handler bodies and the resident services
  they call); the tables above are the skeleton.
- Implement the resident services behind `service`: object activate/state,
  movement orders (hunt/fetch/follow/go/goxy/flee), party enumeration,
  inventory transfer, combat entry, elevation, sound/picture routing.
- Field numbering for complex accesses is still runtime-built; keep using
  `gpl_vm_set_fields`.
