# Ghidra scripts for `DSUN.EXE`

Small read-only probes used to analyse the original engine. Ghidra itself comes
from the project devShell (`nix develop`, which puts `ghidra-analyzeHeadless`
on `PATH`), so the tool version is pinned with everything else.

## Workflow

Import the executable once into a project, let Ghidra analyse it, then drive
the scripts headlessly against that project — no GUI needed:

```sh
ghidra-analyzeHeadless PROJECT_DIR dsun -process -noanalysis \
    -scriptPath tools/ghidra -postScript DumpAt.java 32f8:047c
```

`-noanalysis` reuses the stored analysis, which makes a probe take seconds.
Addresses are `segment:offset`, as Ghidra prints them.

If the run fails with `Failed to create directory: ~/.config/ghidra/...`, the
process cannot write a home directory (sandboxes, CI). Point the config at a
writable scratch dir instead:

```sh
HOME=$PWD/scratch XDG_CONFIG_HOME=$PWD/scratch/.config ghidra-analyzeHeadless ...
```

## Scripts

| script | purpose |
|---|---|
| `DumpAt.java ARGS...` | decompile the function at each address, creating one if Ghidra did not find it |
| `DisasmAt.java SEG:OFF[+N]` | raw disassembly of N instructions from an address (overlay bytes disassemble fine from the file with `objdump -b binary -m i8086` too) |
| `BytesAt.java SEG:OFF[+N]` | hex+ascii dump of N raw bytes at an address (how the `INT 3Fh` overlay-thunk tables were identified) |
| `FindScalar.java HEX...` | every instruction using one of the given immediates, with its function |
| `FindBytes.java HEX` | byte-pattern search over initialised memory, reporting the containing function |
| `FindStyle.java` | uses of the GPL print-style operands (`0x62`, `0x73`) |
| `FindDispatch.java` | functions dense in small immediate compares — how the opcode interpreter was hunted |
| `Xrefs.java ADDR` | call sites of a function with a few instructions of context each |
| `Int10.java` | `INT 10h` sites that set up `AH=0x10` (individual DAC registers) |

## Notes

- These are probes: they print and never write to the program.
- A decompiled address is usually not where the answer is — the useful output
  has often been "this is sprite animation code, not the interpreter" (see
  `wiki/exe/subsystems.md`).
- Several data questions were answered from the shipped files instead, faster
  than from code (e.g. the `showpic` → `PORT` mapping in
  `wiki/formats/graphics.md`). Reach for the data first, the decompiler second.
