#!/usr/bin/env python3
"""gplreq.py — resolve the GPL Request (0x22) dispatch table in a DSUN.EXE.

Usage:
  gplreq.py DSUN.EXE [--json]

Both Dark Sun engines implement Request as:
  VM handler -> far call into a Borland overlay stub -> overlay module
  dispatcher -> jump table indexed by (code - 1).

This tool follows that chain statically:
  MZ header -> overlay area base -> stub descriptor -> module payload ->
  dispatcher bounds/jump-table -> per-code module offsets.

It is the reproducible source for wiki/exe/gpl-host-api.md. The two known
images are detected by MZ header size:
  DS1 (SL)     header 0x5400, request handler file 0xa978
  DS2 (WoTR)   header 0x5200, request handler file 0xd444
"""
import json
import re
import struct
import sys

# Dispatch-table slot 0x22 lives in DGROUP; the near pointer is relative to
# the code base, which the docs verified as file 0x97d0 (DS1) / 0xc4c0 (DS2).
GAMES = {
    0x5400: {"name": "DS1", "dispatch": 0x48A20, "code_base": 0x97D0},
    0x5200: {"name": "DS2", "dispatch": 0x4D30A, "code_base": 0xC4C0},
}


def u16(b, o):
    return struct.unpack_from("<H", b, o)[0]


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def align16(n):
    return (n + 15) & ~15


def mz_image_end(b):
    """e_cp*512 - (512 - e_cblp) when e_cblp != 0 (Borland images)."""
    cblp, cp = u16(b, 2), u16(b, 4)
    end = cp * 512 - (512 - cblp) if cblp else cp * 512
    return end


def find_lcall(b, start, end):
    """Last 9A (far call) in [start,end): returns (offset, seg) or None.
    The Request handler's stack-check also uses a far call, so the service
    call is the last one in the prologue window."""
    found = None
    for i in range(start, end - 5):
        if b[i] == 0x9A:
            found = (u16(b, i + 1), u16(b, i + 3))
    return found


def resolve(exe_path):
    b = open(exe_path, "rb").read()
    if b[:2] != b"MZ":
        raise SystemExit("not an MZ executable")
    header = u16(b, 8) * 16
    game = GAMES.get(header)
    if not game:
        raise SystemExit("unknown MZ header size 0x%x" % header)

    dispatch_off = game["dispatch"] + 0x22 * 2
    near = u16(b, dispatch_off)
    handler = game["code_base"] + near
    lc = find_lcall(b, handler, handler + 0x40)
    if not lc:
        raise SystemExit("no far call in Request handler")
    stub_off, stub_seg = lc

    desc = header + stub_seg * 16
    if b[desc:desc + 4] != b"\xcd\x3f\x00\x00":
        raise SystemExit("stub segment does not point at a descriptor")
    payload_rel = u32(b, desc + 4)
    code_size = u16(b, desc + 8)
    nstubs = u32(b, desc + 12)
    overlay_base = align16(mz_image_end(b)) + 16
    payload = overlay_base + payload_rel

    stub_index = (desc + stub_off - (desc + 0x20)) // 5
    entry_off = u16(b, desc + 0x20 + stub_index * 5 + 2)
    entry = payload + entry_off

    # Dispatcher: dec bx; cmp <n>; jbe; shl bx,1; jmp *cs:<table>
    bounds = None
    table_rel = None
    for i in range(entry, min(entry + 0x60, len(b) - 4)):
        if b[i] == 0x83 and b[i + 1] == 0xFB and b[i + 2] == 0x13:
            bounds = 0x13
        if b[i] == 0x83 and b[i + 1] == 0xFB and b[i + 2] == 0x34:
            bounds = 0x34
        if b[i:i + 3] == b"\x2e\xff\xa7":  # jmp *%cs:disp16(%bx)
            table_rel = u16(b, i + 3)
            break
    if table_rel is None:
        raise SystemExit("could not locate the request jump table")
    if bounds is None:
        raise SystemExit("could not locate the code bounds check")
    count = bounds + 1
    table_file = payload + table_rel
    codes = []
    for i in range(count):
        off = u16(b, table_file + i * 2)
        codes.append(
            {
                "code": i + 1,
                "module_off": off,
                "file_off": payload + off,
                "handler": b[payload + off:payload + off + 8].hex(),
            }
        )

    return {
        "game": game["name"],
        "header": header,
        "overlay_base": overlay_base,
        "request_handler": handler,
        "far_call": {"stub_seg": stub_seg, "stub_off": stub_off},
        "descriptor": desc,
        "payload": payload,
        "code_size": code_size,
        "stubs": nstubs,
        "stub_index": stub_index,
        "entry_module_off": entry_off,
        "dispatcher": entry,
        "table_module_off": table_rel,
        "table_file": table_file,
        "codes": codes,
    }


def disasm(b, exe_path, start, end):
    """Best-effort 16-bit disassembly via objdump (diagnostic aid)."""
    import subprocess
    try:
        out = subprocess.run(
            ["objdump", "-D", "-b", "binary", "-m", "i8086",
             "--start-address=0x%x" % start, "--stop-address=0x%x" % end,
             exe_path],
            capture_output=True, text=True, check=False)
        return "\n".join(l for l in out.stdout.splitlines()
                         if l.startswith(" "))
    except OSError:
        return "(objdump not available)"


def parse_layout(b, header):
    """FBOV/overlay layout: segment table, descriptor chain, overlay base."""
    fbov = align16(mz_image_end(b))
    ovrsize = u32(b, fbov + 4)
    exeinfo = u32(b, fbov + 8)
    nsegs = u32(b, fbov + 12)
    overlay = fbov + 16
    segs = [struct.unpack_from("<HHHH", b, exeinfo + i * 8)
            for i in range(nsegs)]
    class3 = [i for i, (_s, _z, cls, _x) in enumerate(segs) if cls == 3]
    first3 = class3[0] if class3 else 0
    descs = {}
    for k, i in enumerate(class3):
        start, size, _cls, _x = segs[i]
        d = header + start * 16
        descs[k] = {
            "file": d,
            "payload": u32(b, d + 4),
            "size": u16(b, d + 8),
            "reloc": u16(b, d + 10),
            "nstubs": u32(b, d + 12),
        }
    return {
        "overlay": overlay,
        "segs": segs,
        "first3": first3,
        "descs": descs,
    }


def resolve_far(b, header, layout, segword, off):
    """Resolve a far pointer found inside overlay code (overlay-formats §6)."""
    r = segword >> 3
    segs = layout["segs"]
    if r >= len(segs):
        return None
    start, _size, cls, _x = segs[r]
    if cls == 3:
        k = r - layout["first3"]
        stub = header + start * 16 + off
        if word_is_stub(b, stub):
            entry = u16(b, stub + 2)
            return {"type": "overlay", "id": k, "entry": entry,
                    "file": layout["overlay"]
                    + layout["descs"][k]["payload"] + entry}
        return {"type": "stub?"}
    return {"type": "resident", "file": header + start * 16 + off}


def word_is_stub(b, off):
    return b[off:off + 2] == b"\xcd\x3f"


def load_syms(path):
    """Parse ovr-map symbol TOML (name/segment/offset)."""
    resident, overlays = {}, {}
    name = seg = None
    for line in open(path):
        s = line.strip()
        m = re.match(r'name = "(.*)"', s)
        if m:
            name = m.group(1)
            continue
        m = re.match(r'segment = "(.*)"', s)
        if m:
            seg = m.group(1)
            continue
        m = re.match(r"offset = (0x[0-9a-fA-F]+)", s)
        if m and name is not None and seg is not None:
            off = int(m.group(1), 16)
            if seg == "resident":
                resident[off] = name
            else:
                overlays[(int(seg), off)] = name
            name = seg = None
    return resident, overlays


def scan_end(b, start, maxlen):
    """End of a function-ish window: first ret/lret, capped by maxlen."""
    end = min(start + maxlen, len(b))
    for i in range(start, end):
        if b[i] in (0xC3, 0xCB):
            return i + 1
    return end


def arm_calls(b, header, layout, payload, module_off, end_off):
    """Calls and near jumps in one arm, correctly bounded."""
    base = payload  # absolute file offset of the module code
    start = base + module_off
    end = min(base + end_off, scan_end(b, start, 0x100))
    calls = []
    for i in range(start, max(start, end - 4)):
        if b[i] == 0xE8:
            rel = struct.unpack_from("<h", b, i + 1)[0]
            tgt = (i - base) + 3 + rel
            calls.append({"kind": "near", "at": i - start,
                          "module": tgt, "file": base + tgt})
        elif b[i] == 0xE9:
            rel = struct.unpack_from("<h", b, i + 1)[0]
            tgt = (i - base) + 3 + rel
            calls.append({"kind": "jump", "at": i - start,
                          "module": tgt, "file": base + tgt})
        elif b[i] == 0x9A:
            off, seg = struct.unpack_from("<HH", b, i + 1)
            r = resolve_far(b, header, layout, seg, off)
            calls.append({"kind": "far", "at": i - start, "seg": seg,
                          "off": off, "target": r})
    return calls


def format_calls(calls, resident_syms, overlay_syms):
    out = []
    for c in calls:
        if c["kind"] in ("near", "jump"):
            out.append("  %s +0x%02x -> module 0x%04x (file 0x%05x)"
                       % ("call" if c["kind"] == "near" else "jmp ",
                          c["at"], c["module"], c["file"]))
            continue
        t = c["target"]
        if not t:
            out.append("  far  %04x:%04x -> ?" % (c["seg"], c["off"]))
        elif t["type"] == "resident":
            nm = resident_syms.get(t["file"])
            out.append("  far  %04x:%04x -> resident file 0x%05x%s"
                       % (c["seg"], c["off"], t["file"],
                          "  ; " + nm if nm else ""))
        elif t["type"] == "overlay":
            nm = overlay_syms.get((t["id"], t["entry"]))
            out.append("  far  %04x:%04x -> overlay %d +0x%x (file 0x%05x)%s"
                       % (c["seg"], c["off"], t["id"], t["entry"], t["file"],
                          "  ; " + nm if nm else ""))
        else:
            out.append("  far  %04x:%04x -> %s"
                       % (c["seg"], c["off"], t["type"]))
    return "\n".join(out)


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    info = resolve(sys.argv[1])
    if "--json" in sys.argv[2:]:
        print(json.dumps(info, indent=2))
        return
    print("%s request dispatch" % info["game"])
    print("  handler file 0x%x -> stub %04x:%04x -> descriptor 0x%x"
          % (info["request_handler"], info["far_call"]["stub_seg"],
             info["far_call"]["stub_off"], info["descriptor"]))
    print("  payload file 0x%x (size 0x%x, %d stubs); stub #%d entry 0x%x"
          % (info["payload"], info["code_size"], info["stubs"],
             info["stub_index"], info["entry_module_off"]))
    print("  dispatcher 0x%x, table module 0x%x (file 0x%x), codes 1..%d"
          % (info["dispatcher"], info["table_module_off"],
             info["table_file"], len(info["codes"])))
    if "--far" in sys.argv[2:]:
        try:
            spec = sys.argv[sys.argv.index("--far") + 1]
            seg_s, off_s = spec.split(":")
            seg = int(seg_s, 0)
            off = int(off_s, 0)
        except (ValueError, IndexError):
            raise SystemExit("--far needs SEG:OFF")
        b = open(sys.argv[1], "rb").read()
        header = info["header"]
        layout = parse_layout(b, header)
        r = resolve_far(b, header, layout, seg, off)
        print("\n--- far %04x:%04x -> %s" % (seg, off, r))
        if r and "file" in r:
            start = r["file"]
            end = scan_end(b, start, 0x100)
            print(disasm(None, sys.argv[1], start, end))
        return
    if "--overlay" in sys.argv[2:]:
        try:
            oid = int(sys.argv[sys.argv.index("--overlay") + 1], 0)
            ent = int(sys.argv[sys.argv.index("--entry") + 1], 0)
        except (ValueError, IndexError):
            raise SystemExit("--overlay needs ID and --entry OFF")
        b = open(sys.argv[1], "rb").read()
        header = info["header"]
        layout = parse_layout(b, header)
        d = layout["descs"].get(oid)
        if not d:
            raise SystemExit("overlay %d out of range" % oid)
        payload = layout["overlay"] + d["payload"]
        start = payload + ent
        end = scan_end(b, start, 0x100)
        print("\n--- overlay %d entry 0x%x (file 0x%x..0x%x)"
              % (oid, ent, start, end))
        print(disasm(None, sys.argv[1], start, end))
        rsym, osym = ({}, {})
        if "--syms" in sys.argv[2:]:
            try:
                rsym, osym = load_syms(
                    sys.argv[sys.argv.index("--syms") + 1])
            except (OSError, IndexError):
                raise SystemExit("--syms needs a readable ovr-map TOML")
        calls = arm_calls(b, header, layout, payload, ent, ent + 0x100)
        print(format_calls(calls, rsym, osym))
        return
    if "--helper" in sys.argv[2:]:
        try:
            off = int(sys.argv[sys.argv.index("--helper") + 1], 0)
        except (ValueError, IndexError):
            raise SystemExit("--helper needs a module offset")
        b = open(sys.argv[1], "rb").read()
        header = info["header"]
        layout = parse_layout(b, header)
        rsym, osym = ({}, {})
        if "--syms" in sys.argv[2:]:
            try:
                rsym, osym = load_syms(
                    sys.argv[sys.argv.index("--syms") + 1])
            except (OSError, IndexError):
                raise SystemExit("--syms needs a readable ovr-map TOML")
        start = info["payload"] + off
        end = scan_end(b, start, 0x100)
        print("\n--- helper module 0x%04x (file 0x%x..0x%x)"
              % (off, start, end))
        print(disasm(None, sys.argv[1], start, end))
        calls = arm_calls(b, header, layout, info["payload"], off, off + 0x100)
        print(format_calls(calls, rsym, osym))
        return
    if "--calls" in sys.argv[2:]:
        b = open(sys.argv[1], "rb").read()
        header = info["header"]
        layout = parse_layout(b, header)
        rsym, osym = ({}, {})
        if "--syms" in sys.argv[2:]:
            try:
                rsym, osym = load_syms(
                    sys.argv[sys.argv.index("--syms") + 1])
            except (OSError, IndexError):
                raise SystemExit("--syms needs a readable ovr-map TOML")
        wanted = None
        if "--code" in sys.argv[2:]:
            try:
                wanted = int(sys.argv[sys.argv.index("--code") + 1], 0)
            except (ValueError, IndexError):
                raise SystemExit("--code needs a number")
        for c in info["codes"]:
            if wanted is not None and c["code"] != wanted:
                continue
            nxt = [x["module_off"] for x in info["codes"]
                   if x["module_off"] > c["module_off"]]
            end_off = min(nxt) if nxt else info["code_size"]
            calls = arm_calls(b, header, layout, info["payload"],
                              c["module_off"], end_off)
            print("--- request %d (module 0x%04x)" %
                  (c["code"], c["module_off"]))
            print(format_calls(calls, rsym, osym))
        return
    if "--code" in sys.argv[2:]:
        try:
            code = int(sys.argv[sys.argv.index("--code") + 1], 0)
        except (ValueError, IndexError):
            raise SystemExit("--code needs a number")
        entry = next((c for c in info["codes"] if c["code"] == code), None)
        if not entry:
            raise SystemExit("code %d is outside this game's table" % code)
        nxt = [c["module_off"] for c in info["codes"]
               if c["module_off"] > entry["module_off"]]
        end_off = min(nxt) if nxt else info["code_size"]
        start = info["payload"] + entry["module_off"]
        end = info["payload"] + end_off
        print("\n--- request %d (module 0x%04x, file 0x%x..0x%x)"
              % (code, entry["module_off"], start, end))
        print(disasm(None, sys.argv[1], start, end))
        return
    print()
    print("code  module  file    bytes")
    for c in info["codes"]:
        print("%4d  0x%04x  0x%05x  %s"
              % (c["code"], c["module_off"], c["file_off"], c["handler"]))


if __name__ == "__main__":
    main()
