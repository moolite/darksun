# AGENTS.md — working conventions for this repository

`opends` is a faithful C reimplementation of the Dark Sun: Shattered Lands
(DS1) engine, reverse-engineered against a byte-exact disassembly oracle that
lives **outside** this repo (`~/decomp/drive`). These conventions exist
because we keep hitting the same failure modes; follow them.

## Ground rules

- **SL only.** DSUN2 / Wake of the Ravager come later. Do not implement DS2
  behaviour against DS1 data.
- **The oracle is truth, not Ghidra.** Never invent semantics or numbers.
  Reconstruct from the DSUN.EXE bytes / the disassembly. Ghidra / pseudo-C
  is documentation only. Cite `unit + file offset` and mark each finding
  **verified** (byte-read) or **inferred**.
- **The oracle drive is read-only.** Never modify `~/decomp/drive` (it has
  the user's own uncommitted files). Never modify anything outside the
  worktree you were given.
- **Never write the game's data dir.** The real game rewrites `DARKRUN.GFF`
  and `SAVExx.SAV` at runtime. For live runs use `tools/debug/gpl-oracle.sh`
  (scratch copy) or copy the data dir first. A polluted `DARKRUN.GFF` fails
  `tests/test_party.c`.
- **Build/test** (data tests need the env var or they silently skip):
  ```
  nix develop -c sh -c 'cmake -S . -B build && cmake --build build'
  DARKSUN_SL=$HOME/decomp/GoG/SL/data nix develop -c ctest --test-dir build --output-on-failure
  ```
  The suite is currently 69/69. Always rebuild after header edits (a stale
  `libdarksun.a` silently mixes objects); use `cmake --build build`, not
  `--target X`.

## Adversarial test workflow (DEFAULT for any new semantics)

When implementing or correcting behaviour that should match the original:

1. **Byte-verify the facts first.** Disassemble the relevant handler before
   writing anything. Resolve the dispatch chain (see "Address model" below).
   Note which facts are verified and which are inferred.
2. **Tests first, adversarial.** A subagent writes tests that encode the
   oracle-verified contract. They are EXPECTED TO FAIL on the current code —
   that is the spec. Prefer a forked-per-group harness that prints
   `PASS/FAIL <name> oracle @<file offset>` and the failing assertion, so the
   implementation TODO list is readable straight off the output.
3. **A reviewer (human or lead agent) JUDGES the tests against the bytes.**
   Reject or relax any assertion that is not byte-supported. Encode only
   verified behaviour as hard assertions; mark inferred behaviour as such and
   do not assert it. Fix test bugs (wrong handles, wrong arity, wrong
   register mapping) here, not by weakening real signal.
4. **Then implement.** A subagent makes the tests pass by correcting the
   engine — never by editing the tests. Keep changes in contained,
   individually-buildable commits.
5. **Verify independently:** each commit builds and passes the full suite on
   its own; rebuild + full `ctest` before merging.

Parallelise with **one git worktree per agent** (see below); reconcile into
one changeset yourself.

## Worktrees (for parallel agents)

Each agent gets its own `git worktree add ../<name> -b <name> <base>`, its
own branch, and commits there. Reconcile by reviewing each SHA, building and
testing each commit standalone, then merging. Never let two agents commit
onto one shared dirty tree (that produced non-buildable commits before).

## Commit workflow

- Contained, per-subsystem commits; each must build on its own.
- For follow-ups to an existing commit use `git commit --fixup` (`fixup!`
  subject) / `--fixup=<sha>` for later `git rebase --autosquash`. Do NOT
  amend or rewrite commits you didn't create.
- merge using rebase, do not leave merge commits
- **Do not push** (and never force-push) unless explicitly asked. The `wiki`
  worktree is intentionally unpushed.

## Address model (read before decoding)

- Resident code: `file = key + 0x5400` (for code units). **Data tables do
  NOT follow this** — xxd both candidates before trusting an offset.
- Overlays: keyed by FBOV file offset (>= 0x52ea0). Overlay unit header
  "file 0xNNNN" is the position in the OVERLAY STREAM, not a DSUN.EXE file
  offset.
- **GPL opcode handlers**: `handler_file = 0x5400 + 0x43d*16 + u16[0x48a20 +
op*2]`.
- **DGROUP is the LIVE DS register**, not a constant (it varies run to run;
  0x3fdb / 0x4b7a have both been seen — 0x4b7a is often SS). Read registers
  with `exec "EV CS IP DS ES SS"` (values are on the line AFTER the label).
- Relocation is PER-SEGMENT: place far-call targets by byte-searching a
  relocation-free instruction run at the live site, not `lin - 0x2e40`.
- fnmap "units" are split at call targets, so `fn_<key>` heads are often
  mid-instruction slivers; for overlay dispatchers compute entry points from
  the dispatch table base + offset, not unit heads.

## Offset discipline

**Say which space an offset is in, and disassemble it before trusting it.**
Two spaces are in use, and confusing them caused a whole round of false
"the addresses are broken" claims:

- **code.bin offset** — `code.bin = DSUN.EXE[0x5400:]`, so `file =
codeoff + 0x5400`. This is what `units/*.asm`, the address index and most
  notes use (`fn_20aff` = code.bin 0x20aff = file 0x25eff).
- **file offset** — a raw position in DSUN.EXE.

They differ by 0x5400; the same number is different bytes in each. Overlay
payload, runtime-relocated code and DGROUP/key offsets (e.g. "0x5d0",
"0x138c") are in neither space — resolve those from a live `EV`/byte read.
Full details: wiki `overview/open-items.md` ("Offset discipline").

## Claims to distrust (each has been FALSE at least once — verify, don't repeat)

- **"The toolchain / compiler miscompiles X."** Always reproduce with a
  minimal, CORRECT program in `nix develop -c cc` printing operands AND
  result, and check whether the existing suite (which exercises that code)
  passes. Past "bugs" were: comparing unequal constants and expecting
  equality; running `nm`/`strings` outside the devshell.
- **"The unit files are N bytes off."** Usually a fnmap split artefact.
- **"Master passes only by [walking through a wall / a coincidence / the
  quest advancing further]."** Dump the actual state (gmap, party positions,
  trace messages) before believing any causal story.
- A previous agent's summary of "what blocks N" — re-derive it.

## Tools

- `tools/gplh` (+`.py`) — file-safe GPL bytecode harness: craft bytes, inject
  into a scratch copy of GPLDATA.GFF, decode + trace (`tools/gplh value
'6-2-1'`). Encodings are INFIX, left-to-right, no precedence.
- `tools/gplinject.c` — copy a GFF with one chunk replaced (scratch only).
- `tools/debug/sl-dbg.sh`, `tools/debug/gpl-oracle.sh`, `tools/debug/mcpc.py`
  — drive the original under DOSBox-X (loopback MCP). Screenshot works in
  Mode X; mouse clicks use guest coords = half the 640x400 screenshot.
- `tools/debug/README.md`, `tools/gplh.md`, `tools/debug/gpl-oracle.md` —
  detailed usage.
