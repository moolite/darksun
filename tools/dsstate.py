#!/usr/bin/env python3
"""Read DOSBox-X save states as game memory.

A `.sav` written by DOSBox-X is a zip whose `Memory` entry is the machine's
RAM (about 33 MB here). It is not a raw flat image: it carries a small
lead-in, so every physical address is shifted by a constant. We recover the
shift from a marker that must sit at a known offset inside DGROUP: the pair
of format strings at DGROUP+0x1d3e. The only shift that makes the resulting
DGROUP paragraph-aligned wins, which also validates it.

    tools/dsstate.py STATE.sav --info
    tools/dsstate.py STATE.sav --dump 4b7a:1d3e 48
    tools/dsstate.py STATE.sav --probe

`--dump` takes a seg:off address, i.e. exactly what the disassembly shows,
so an address from objdump can be pasted in unchanged.
"""

import argparse
import struct
import sys
import zipfile

DGROUP_FMT_OFF = 0x1D3E
DGROUP_MARKER = b"%+d %Fs\x00%d%s"

# DGROUP variables the sheet renderer uses (see wiki/exe/debugging.md).
VAR_IT1R = 0x165D     # far ptr to the 21-byte item array
VAR_CHARREC = 0x1661  # far ptr to the 71-byte character records
VAR_ARR20 = 0x1669    # far ptr to the 20-byte per-record array


class State:
    def __init__(self, path):
        self.path = path
        with zipfile.ZipFile(path) as z:
            self.names = z.namelist()
            self.mem = z.read("Memory") if "Memory" in self.names else b""
        if not self.mem:
            raise ValueError(f"{path}: no Memory section")
        self.delta = self._find_delta()

    def _find_delta(self):
        """Locate the DGROUP marker and pick the shift that aligns DGROUP."""
        pos = self.mem.find(DGROUP_MARKER)
        if pos < 0:
            raise ValueError("DGROUP marker not found - is the game loaded?")
        for delta in range(0, 65):
            dgroup = pos - delta - DGROUP_FMT_OFF
            if dgroup > 0 and dgroup % 16 == 0:
                self.dgroup_phys = dgroup
                return delta
        raise ValueError("no paragraph-aligned shift for the DGROUP marker")

    def phys(self, seg, off):
        return (seg << 4) + off + self.delta

    def read(self, seg, off, n):
        p = self.phys(seg, off)
        return self.mem[p:p + n]

    def u8(self, seg, off):
        return self.read(seg, off, 1)[0]

    def u16(self, seg, off):
        return struct.unpack_from("<H", self.mem, self.phys(seg, off))[0]

    def far(self, dgroup_off):
        """Read a DGROUP far pointer; returns (segment, offset)."""
        v = struct.unpack_from("<I", self.mem, self.phys(self.dgroup_seg, dgroup_off))[0]
        return v >> 16, v & 0xFFFF

    @property
    def dgroup_seg(self):
        return self.dgroup_phys >> 4


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("state")
    ap.add_argument("--info", action="store_true", help="sections and derived addresses")
    ap.add_argument("--probe", action="store_true", help="read the known DGROUP markers")
    ap.add_argument("--dump", metavar="SEG:OFF", help="dump memory at a seg:off address")
    ap.add_argument("--len", type=int, default=64, help="bytes to dump (default 64)")
    ap.add_argument("--vars", action="store_true", help="dump the three DGROUP pointers")
    args = ap.parse_args()

    st = State(args.state)

    if args.info:
        print(f"{args.state}")
        for n in st.names:
            print(f"  section {n}")
        print(f"  memory {len(st.mem):#x}  shift {st.delta}  "
              f"DGROUP {st.dgroup_seg:#06x}(phys {st.dgroup_phys:#07x})")

    if args.probe:
        for off, name in ((0x1D3E, "%+d %Fs"), (0x1D46, "%d%s*%dD%d%+d")):
            got = st.read(st.dgroup_seg, off, 12)
            print(f"  DGROUP+{off:#06x} {name:14s} -> {got!r}")

    if args.vars:
        for off, name in ((VAR_IT1R, "IT1R"), (VAR_CHARREC, "charrec"),
                          (VAR_ARR20, "arr20")):
            seg, o = st.far(off)
            print(f"  {name:8s} {seg:#06x}:{o:#06x}")

    if args.dump:
        seg_s, off_s = args.dump.split(":")
        seg, off = int(seg_s, 16), int(off_s, 16)
        data = st.read(seg, off, args.len)
        print(f"{seg:#06x}:{off:#04x} ({args.len} bytes)")
        for i in range(0, len(data), 16):
            chunk = data[i:i + 16]
            hexs = " ".join(f"{b:02x}" for b in chunk)
            text = "".join(chr(b) if 32 <= b < 127 else "." for b in chunk)
            print(f"  {seg:#06x}:{off+i:04x}  {hexs:<48s} {text}")


if __name__ == "__main__":
    main()
