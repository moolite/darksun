---
title: Methodology
---

# Methodology

How we document the original implementation.

## Rules

1. **Evidence first.** Every claim links to where it was observed: file offsets,
   hex dumps, disassembly addresses. No folklore.
2. **Tentative ≠ confirmed.** Unverified field guesses are marked *tentative*
   until cross-checked across files or confirmed in disassembly.
3. **Diff the two games.** SL and WoTR share lineage; byte-level differences
   between their `GFF` files and exes are the cheapest source of structure.
4. **Tooling lives in-repo.** Analysis scripts/tools (`tools/` in the main
   branch) are part of the documentation effort, not throwaway.

## Toolchain

- `file`, `xxd`, `xxd -e` — quick structure probes.
- Disassembler (to be chosen; candidates: Ghidra, IDA, objdump for 16-bit).
- DOSBox (installed with the GOG releases) for runtime observation.
