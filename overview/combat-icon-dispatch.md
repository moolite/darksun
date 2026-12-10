---
title: Combat icon dispatcher
---

# The combat icon dispatcher (`sub_7e2b3`)

The "indirect dispatch" the spell-effect notes kept looking for lives in the
combat action surface, not in the power rules. Decoded from the bytes
2026-12-10; file 0x7e2b3 (overlay module 38's code region).

```
0x7e2b3  55 8b ec            push bp; mov bp,sp
0x7e2b6  83 ec 64            sub sp,0x64     ; [bp-0x1a] = far ptr buffer
0x7e2b9  56 57               push si,di
0x7e2e3  c7 46 fc 00 00      icon index = 0
0x7e2e8  c6 46 ff 18         kind = 0x18
loop:
  ; kinds 0x19 0x1a 0x1d 0x1f 0x20 are skipped outright
  ; else ICON chunk of id (kind + 0x1b0) decides whether the cell is drawn
  ; draw through 0x800:0xd9 (draw icon at cell)
  ; ++index; ++kind; while index <= 0x23 && kind <= 0x22
0x7f140  c9 cb               leave; retf
```

Two 42-entry u16 tables follow (0x7f2c2 and 0x7f37a), strictly
descending — per-kind art offsets, not a jump table.

The **click handler is `sub_7ff30`** (codeoff 0x7ff30): `option = arg - 1`,
bounded at 0x13 (options 1..0x14); it edits the action word
`37bd:0229` bit 0x20 (cast) and bit 4 (spell), then dispatches into the
GPL request services. That is the combat action menu mapping.

## Our engine

`engine/src/combat/combat.c` currently approximates the grid; the rewrite
should use the skip list `{0x19,0x1a,0x1d,0x1f,0x20}`, `index <= 0x23`,
`kind <= 0x22`, and the `ICON` chunk test.

## Switch-table idiom

All overlays use
`b9 <count> bb <table> 2e 8b 07 3b <key> 74 .. 83 c3 02 e2 f3 2e ff 67 <rel>`,
keys = codeoff-relative u16 in descending order, entries after the keys.
Search for the byte pattern `2e ff 67` and back up to the `b9 xx 00`.
