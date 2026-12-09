/* engine/src/gpl/gplhost_ds1.c — the DS1 REQUEST (0x22) dispatch data.
 *
 * Dark Sun: Shattered Lands routes GPL `request N, object, P2, P3` into
 * overlay 34 (file 0x7ff30, stub segment 0x42e0) where a 20-word jump table
 * picks an arm. Everything here is a table or a constant the arms test;
 * the arms themselves are in gplhost.c. Resident keys < 0x52ea0 map to
 * file = 0x5400 + key; overlay units are cited by their FBOV file offset.
 *
 * Sources: oracle units fn_7ff30 (file 0x7ff30), fn_7ff5f (0x7ff5f),
 * fn_80016 (0x80016), fn_8002f (0x8002f), fn_80055 (0x80055), fn_8007c
 * (0x8007c), fn_80089 (0x80089) and the overlay-34 locals they call
 * (0x8009f7 effect, 0x80a13 spawn, 0x800cf record bits, 0x801bd group OR,
 * 0x80e4c property write, 0x80be4 MONR encounter, 0x80f19 gate) plus
 * fn_14342 / fn_14373 (GMAP bits) and fn_62fd9 (music).
 *
 * NOTE on the oracle units: every fn_*.asm under drive/project/units is
 * shifted relative to the image - the listed call targets and the `file
 * 0xNNNN` in the unit header are systematically 8 bytes low (the head of
 * fn_7ff5f even drops the first `push word [bp+0xa]` of arm 2). Every
 * offset cited below is the offset of the byte actually read from
 * DSUN.EXE, cross-checked against the verified dispatcher table at
 * 0x800a7 (tools/gplreq.py).
 */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "engine/gplhost.h"

/* --- dispatcher (file 0x7ff30, overlay 34 module 0x0000) --------------
 *
 * fn_7ff30 file 0x7ff30: push bp/mov bp,sp/sub sp,8/push si/push di; si =
 * [bp+8] (object), di = 0 (return value), word [bp-4] = 0; bx = [bp+6] (the
 * code), dec bx, cmp bx,0x13, jna -> table (verified 0x7ff42: `8b 5e 06 4b
 * 83 fb 13 76 03`), else jmp 0x800a1; shl bx,1; jmp word cs:[bx+0x177]
 * (verified 0x7ff4e: `d1 e3 2e ff a7 77 01`). Every arm returns through
 * 0x800ae = `mov ax,di; pop di; pop si; leave; retf` (verified `8b c7 5f 5e
 * c9 cb`), so AX carries DI (initialised to 0 at 0x7ff3b and set to AX only
 * by code 7 at 0x7ffb1 and code 20 at 0x800b1), so codes 7 and 20 return a
 * value and every other code returns 0.
 *
 * The table holds overlay-module offsets, not file addresses: byte-verified
 * at file 0x800a7..0x800ce (`25 00 35 00 40 00 52 00 ...`), 20 words, code
 * 1 first, relative to the overlay code start (file 0x7ff30). */
const uint16_t gpl_ds1_request_table[GPL_DS1_REQUEST_CODES] = {
    0x0025, /* 1  rest(1)                       0x7ff55 */
    0x0035, /* 2  property 0 write, P2          0x7ff65 */
    0x0040, /* 3  group OR helper, P2           0x7ff70 */
    0x0052, /* 4  rest(0)                       0x7ff82 */
    0x0059, /* 5  0x800cf, then rest(0)         0x7ff89 */
    0x0060, /* 6  effect                        0x7ff90 */
    0x006b, /* 7  spawn, returns AX             0x7ff9b */
    0x008b, /* 8  random encounter              0x7ffbb */
    0x009c, /* 9  record reset when object > 0  0x7ffcc */
    0x00e4, /* 10 GMAP OR 0x40                  0x80014 */
    0x00f3, /* 11 GMAP AND-NOT 0x40             0x80023 */
    0x00f7, /* 12 GMAP OR 0x80                  0x80027 */
    0x00fc, /* 13 GMAP AND-NOT 0x80             0x8002c */
    0x010c, /* 14 scene gate (0x80f19)          0x8003c */
    0x0113, /* 15 select context 1, rest(0)     0x80043 */
    0x011c, /* 16 music branch (AL = P2)        0x8004c */
    0x0128, /* 17 place (object < 0, coords<<4) 0x80058 */
    0x0151, /* 18 group OR helper, no return    0x80081 */
    0x015e, /* 19 private word [0x116a] = 1     0x8008e */
    0x0166, /* 20 member count, returns AX      0x80096 */
};

/* The arms themselves, file offsets read from DSUN.EXE (near call targets
 * are overlay-relative, i.e. file = 0x7ff30 + target; `-> rest`/`->
 * epilogue` mark jumps into a shared tail):
 *
 *   0x7ff5e  code 1   push [bp+0xa]; push 1; push cs; call 0x893d;
 *                     add sp,4 -> rest
 *   0x7ff6a  code 2   push dword [bp+0xa]; push si; call 0x80167
 *   0x7ff79  code 3   push dword [bp+0xe]; push dword [bp+0xa]; push si;
 *                     call 0x801bd; add sp,0xa
 *   0x7ff92  code 4   push [bp+0xa]; push 0 -> 0x7ff5c (the rest call)
 *   0x7ff96  code 5   push si; call 0x800cf -> 0x7ff92 (rest mode 0)
 *   0x7ffa0  code 6   push dword [bp+0xa]; push cs; call 0x809f7; -> rest
 *   0x7ffa9  code 7   far 0x90:0x13f; push dword [bp+0xe]; push dword
 *                     [bp+0xa]; push si; push cs; call 0x80a13; add sp,0xa;
 *                     mov di,ax; far 0x90:0x13f
 *   0x7ffcc  code 8   push [bp+0xe]; push [bp+0xa]; push cs; call 0x80be4;
 *                     add sp,4 -> rest
 *   0x7ffe1  code 9   or si,si; jng 0x7ffa9; push dword [bp+0xe];
 *                     push [bp+0xa]; push si; push cs; call 0x80e4c;
 *                     add sp,8 -> rest
 *   0x8001d  code 10  push 0x40 -> 0x8002f
 *   0x8002f  code 11  push [bp+0xe]; push [bp+0xa]; far 0x58:0x52; -> rest
 *   0x80034  code 12  push 0x80 -> 0x8002f
 *   0x80038  code 13  push 0x80 -> 0x8002b -> far 0x58:0x83 (AND-NOT)
 *   0x8004b  code 14  push cs; call 0x80f19; -> epilogue
 *   0x80058  code 15  push 1; far 0x88:0x2927; -> 0x7ff92 (rest mode 0)
 *   0x80068  code 16  al = [bp+0xa]; push ax; far 0x530:0xa2
 *   0x8007e  code 17  or si,si; jnl epilogue; tile<<4; neg si;
 *                     push 1; push y; push x; push -object; far 0x600:0x43
 *   0x80089  code 18  (code-3 helper tail `add sp,6; jmp epilogue`)
 *   0x8008b  code 18  push dword [bp+0xa]; push si; call 0x81076
 *   0x80096  code 19  mov word [0x116a],1
 *   0x800a6  code 20  push [bp+0xa]; push cs; call 0x812e9; pop cx;
 *                     mov di,ax
 *   0x800ae  epilogue mov ax,di; pop di; pop si; leave; retf
 *
 * The jump targets above (`-> rest`, `-> epilogue`) are the shared tails;
 * every arm but 7 and 20 leaves DI at 0, so AX = 0. */

/* Shared epilogue, file 0x800ae, byte-verified `8b c7 5f 5e c9 cb`. */
const uint8_t gpl_ds1_request_epilogue[6] = {
    0x8b, 0xc7, 0x5f, 0x5e, 0xc9, 0xcb
};

/* --- GMAP cell bits (fn_14342 / fn_14373, resident) -------------------
 *
 * Codes 10..13 call one of two far helpers. Both skip the write when the
 * far pointer at DGROUP 0x556 is null or the cell is outside the window
 * (file 0x1976c `66 83 3e 56 05 00`, 0x19773 `81 fa 80 00` jnc,
 * 0x19778 `83 fb 62` jnc).
 *
 *   fn_14342 (file 0x1976a): byte es:[y*128+x] |= mask
 *       (0x1977e `8b c3 c1 e0 07`, 0x1978b `26 08 07`)
 *   fn_14373 (file 0x19790): byte es:[y*128+x] &= ~mask
 *       (0x197a8 `8a 46 0a f6 d0`, 0x197ad `26 20 07`)
 *
 * The window is 0x80 x 0x62 cells; the arms pick the mask. */
#define GPL_DS1_GMAP_ROW_BYTES 0x80
#define GPL_DS1_GMAP_HEIGHT 0x62

/* Masks pushed by the arms: code 10 `6a 40` (file 0x8001d), 12 `68 80 00`
 * (0x80034) and 13 (0x80038), both reaching 11's OR body for 12 and the
 * AND-NOT body at 0x8002b for 13. */
const uint8_t gpl_ds1_gmap_mask[4] = { 0x40, 0x40, 0x80, 0x80 }; /* codes 10..13 */

/* --- object record and the party/group table -------------------------
 *
 * Helpers 0x800cf / 0x800e4c index an object record at DGROUP 0x6694,
 * stride 0x20 (0x800e5 `shl ax,5; add ax,0x6694`), and test the sprite slot
 * at +0x15 against 0x8000, the "unused" marker (0x800f6 / 0x80ef6 `cmp word
 * es:[bx+0x15],0x8000`). Handles < 0 are records; positive handles below 1
 * are party/group entries at segment 0x360 offset 0xc36, stride 3
 * (0x80a7a `mov ax,0x360; mov es,ax`, 0x80a72 `imul bx,bx,3`):
 *   +0 type     (1 creature, 2 party: fn_62f2a file 0x62f47 `cmp ..,2`)
 *   +1 group id -> creature row at DGROUP 0x1665, stride 0x3a
 *      (0x80a8f `es:[bx+0xc37]`, 0x80a96 `imul ax,ax,0x3a`)
 *
 * Record bytes the helpers touch: +0 flags (0x800cf XORs 0x40, 0x80434
 * tests 0x08), +1 sprite handle, +0xd the property-0 byte (0x80eaf `cbw`),
 * +0x10 a dword counter the party apply adds P2 to (0x801f9 `add ax,
 * [bp-0x6]`), +0x15 the sprite slot. The record also feeds the scene
 * layer identity (0x800cf file 0x80012: flags&0x40 ? 0 : 0x22) stored to
 * segment 0xc00 offset 0x363 (0x80e4c+0xbb `26 89 1e 63 03`). */
#define GPL_DS1_RECORD_STRIDE 0x20
#define GPL_DS1_RECORD_SPRITE 0x15
#define GPL_DS1_SPRITE_UNUSED 0x8000
#define GPL_DS1_RECORD_BIT_0X40 0x40
#define GPL_DS1_RECORD_LAYER_PLAIN 0x22 /* flags & 0x40 ? 0 : this */
#define GPL_DS1_GROUP_STRIDE 3
#define GPL_DS1_CREATURE_STRIDE 0x3a

/* Spawn copies 8 bytes from DGROUP 0x251c (file 0x80a1f: `push 0x251c; cx=8;
 * far 0:0x452`); that cell is filled at boot, so only the size is fixed. */
#define GPL_DS1_SPAWN_TEMPLATE_BYTES 8

/* --- property write (helpers 0x80167 head + 0x80e4c body) ------------
 *
 * The helper builds/updates a record for `object` (or its sprite) and calls
 *   far 0xb8:0x55a(base, -1, x, y, z, frame, how, mode)
 *   (0x80e4c+0xaf `9a 5a 05 b8 00`; the 7 word args) after flushing the old
 * slot through `far 0xb8:0x909(1, 0x10001, slot[rec+1])`
 * (0x80e4c+0x74) and reports the result at 0xc00:0x363. `mode` carries the
 * caller's flags plus 8 when P3 was pushed as a dword (0x80e4c+0x36
 * `80 4e f7 08`). */
#define GPL_DS1_WRITE_MODE_DWORD 0x08

/* Tile coordinates become pixels as `coord << 4 + 8` (0x80e97/0x80ea9
 * `add si,8`, spawn 0x80a42 `add ax,8`). */
#define GPL_DS1_TILE_SHIFT 4
#define GPL_DS1_TILE_CENTRE 8

/* --- request 7 spawn (helper 0x80a13, file 0x80a13) ------------------
 *
 * The arm pushes dword P2/P3 and calls the helper; the return is
 * `mov di,ax` (file 0x7ffbb), so request 7 hands back the helper's AX.
 * The helper places object + 0x140 in the layer list (0x80a26 `cx=8`,
 * 0x80a78 `add cx,0x140`) and ends in the scene draw helper 0x800cf
 * (0x80a98 `push 0x80cf`, 0x80a9e `call di`). */
#define GPL_DS1_SPAWN_LAYER 0x140

/* --- group OR helper 0x801bd (codes 3 and 18) ------------------------
 *
 * `0x801bd(obj, P2: dword, P3: byte) -> best` walks the group from `obj`
 * with the resident enumerator 0xa0:0x2e5 (body at file 0x1f785), ORs
 * `P3` into each member through far 0x598:0x25 (ovl 25) and keeps the largest
 * (member[rec+0x10] + P2) in its `best` local (0x801f9/0x801fd). Code 3
 * pushes `dword [bp+0xe]` (garbage: the 16-bit caller never sets the high
 * word), `dword [bp+0xa]` (P2), `si` (the object) -> best = max over the
 * group of record+0x10 + P2, i.e. P2 + the largest follower counter. Code
 * 18 pushes `dword [bp+0xa]` (P2 in the low word, garbage high),
 * `si` (object) and then reads only [bp+6]/[bp+8] = P2/object. */
#define GPL_DS1_GROUP_COUNTER 0x10
/* --- group end marker ------------------------------------------------
 *
 * The group tables store 0x270f as "no member" (resident enumerators
 * 0xa0:0x2e5 / 0xa0:0x922 test `cmp ax,0x270f`); both helpers above stop
 * on it. */
#define GPL_DS1_GROUP_END 0x270f

/* --- request 6 effect (helper 0x809f7, file 0x809f7) ----------------
 *
 * The arm pushes dword P2, then `push cs; call 0x9f7` (overlay 34 local
 * 0x809f7). The helper checks DGROUP 0x1162 (audio enabled) and forwards
 * the low word unchanged, else the literal 0x3e8 (file 0x80a04
 * `68 e8 03`) to far 0x4d8:0x20: a muted game plays effect 1000. */
#define GPL_DS1_EFFECT_MUTED 0x3e8

/* --- request 8 random encounter (helper 0x800be4, file 0x80be4) ------
 *
 * Locals: dword [bp-4] = 0, [bp-6] = 0, [bp-8] = 0x3e7, [bp-0xc] = -1
 * (file 0x80bec). Loads the file named by the dword immediate MONR
 * (0x80c0b `push dword 0x524e4f4d`) and divides its size by 0x2a (0x80c19
 * `mov ebx,0x2a; idiv ebx`). Records are 14 dwords: +2 is the region id
 * (tested against 0x3f0:0xb0, 0x80ca5) and +4 a weight; the roll is
 * `rand()*2 / weight` clamped to 1..6 (0x80cd5 `shl ax,1`, 0x80ce4 clamp 1,
 * 0x80cf5 clamp 6); a record whose weight test fails yields 0 (0x80cfd). */
#define GPL_DS1_MONR_RECORD_BYTES 0x2a
#define GPL_DS1_MONR_REGION_FIELD 2
#define GPL_DS1_MONR_WEIGHT_FIELD 4
#define GPL_DS1_ENCOUNTER_MAX 6

/* Group records: the enumerator 0xa0:0x2e5 walks DGROUP 0xed6, stride 3
 * (type, creature id, follower link); a party member's record is the
 * creature record at DGROUP 0xe16 + 0x3a*id, and its follower counter is a
 * word at +0x10 (the group helper 0x801bd keeps max(member[+0x10]) + P2).
 * The 0x270f value in a link field is "no member". These three constants are
 * what the group helpers depend on; nothing past them is re-implemented in
 * the engine (the helper code stays where it is). */
#define GPL_DS1_GROUP_REC_SIZE 0x3a
#define GPL_DS1_GROUP_LINK 0x270f

/* --- request 16 / music branch ---------------------------------------
 *
 * The arm reads only AL = P2 (file 0x80068 `8a 46 0a; push ax`) before
 * far 0x530:0xa2 -> fn_62fd9 (overlay 15 module 0xfa9):
 *   if (word [0x1162] == 0) return;          (0x62fdf)
 *   if (byte P2 == byte [0xd9a]) return;     (0x62fe6/0x62fea)  cache
 *   byte [0xd9a] = byte P2;                  (0x62fec)
 *   far 0x270:0 (byte P2)                    (0x62ffc) -> fn_3618d
 * and fn_3618d (resident 0x3618d) forwards the byte to far 0x2fab:0x8c.
 * Reading [0xd9a] as the current song side and the cache hit as "already
 * playing" is inferred; the guard, cache and call are byte-verified.
 *
 * fn_361aa (resident 0x361aa, the branch validator; it runs on the caller's
 * frame - no prologue) gates on the overlay-arg word 0x71, the scene mode
 * word 0x3931:0x2b4 in {3,5}, a 0xff "none" selector at DGROUP 0x3d75, then
 * `al = [0x3d75]; imul ax,ax,3; al = [bx+0x1675]` (0x361da/0x361df), i.e.
 * a 3-byte record field compared as a zero-extended word with the request
 * (0x361e5 `cmp ax,cx`): the branch must not exceed it. The request must
 * then be 1..0x22 (0x361eb..0x361f3); on success 0x3931:0x2c7 = 0, DGROUP
 * 0xa3fd = 0, DGROUP 0xa37e = request, 0x3931:0x2c8 = request.
 *
 * The earlier prose read DGROUP 0x1675 as a flat per-song count table; the
 * oracle instead indexes the record at DGROUP 0x165d + 3*[0x3d75] (fn_36217
 * file 0x3625c), the action-record table the resident group helpers walk at
 * 0x165d+0x15*n. */

/* --- place (code 17, file 0x8007e) -----------------------------------
 *
 * `or si,si; jnl -> epilogue` - object < 0 only (0x8007e); locals = P2<<4,
 * P3<<4; `neg si`; then far 0x600:0x43(1, P3<<4, P2<<4, -object)
 * (0x80089 is the `add sp,8; jmp epilogue` after it), the stub for
 * the overlay helper fn_82abe (overlay 36 module 0xe2e) that answers "inside
 * the 320x200 scroll window" from the origin at DGROUP 0x1178/0x117a. The
 * arm returns with DI unchanged (0). */
#define GPL_DS1_PLACE_WINDOW_W 0x140
#define GPL_DS1_PLACE_WINDOW_H 0xc8

/* --- code 14 gate, 15 select, 19 private word ------------------------
 *
 * Code 14: file 0x8004b `push cs; call 0x80f19` (rel 0xed8 from 0x8003e),
 * the scene gate at overlay-34 0x80f19.
 * Code 15: file 0x80058 `push 1; call far 0x88:0x2927`; the target is
 * resident code that stores AX to DGROUP 0x4c25 and DX-adjacent 0x11b8
 * (the "selected context" word), then control falls into the code-4 body
 * 0x7ff92, which pushes 0 as the rest mode.
 * Code 19: file 0x80096 `mov word [0x116a],1` (`c7 06 6a 11 01 00`,
 * verified), then the epilogue. No arm reads 0x116a back; hosts model it
 * as their own cell (the world's in_combat flag). */

/* --- rest (code 1, the dispatcher's own first body) -------------------
 *
 * file 0x7ff5e: `push [bp+0xa]; push 1; push cs; call 0x893d; add sp,4;
 * jmp epilogue`; code 4 (file 0x7ff92) pushes [bp+0xa] and 0. The rest
 * helper
 * prints the two messages below through 0x4d0:0x2a; both are NUL-terminated
 * at their DGROUP offsets in the resident image:
 *   DGROUP 0x2524 -> file 0x4ae84 (0x5400 + 0x2524)
 *   DGROUP 0x253d -> file 0x4ae9d */
const char gpl_ds1_rest_combat_msg[] = "NO RESTING DURING COMBAT"; /* file 0x4ae84 */
const char gpl_ds1_rest_done_msg[] = "THE PARTY RESTS";            /* file 0x4ae9d */
