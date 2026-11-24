"""ds1sym — DS1 runtime symbol map and typed readers for the DOSBox-X MCP.

The offsets here are the ones the original's own code uses (proven by the
disassembly; see wiki/formats/objects.md):

    DGROUP 0x165d   far pointer -> item instance pool   (21 B stride)
    DGROUP 0x1661   far pointer -> charrec array        (71 B stride)
    DGROUP 0x1665   far pointer -> combat record array  (58 B stride)
    DGROUP 0x1669   far pointer -> IT1R base stats      (20 B stride)
    DGROUP 0x166d   NAME table offset                   (25 B stride)
    DGROUP 0x166f   NAME table segment
    DGROUP 0x4d76   item free-list head (pool index, 9999 = empty)

The live handle table is addressed by a *relocated* segment literal in the
code, so it is located structurally instead (3-byte {u8 type, u16 index}
entries whose free rows carry their own ordinal).

All readers take a `read_block` callable (mcpc.read_block) so this module
stays independent of the transport.
"""
import struct

DGROUP = {
    "items": 0x165d,
    "charrecs": 0x1661,
    "combat": 0x1665,
    "it1r": 0x1669,
    "names_off": 0x166d,
    "names_seg": 0x166f,
    "free_head": 0x4d76,
    "objtab": 0x6694,
}

# SAVE chunk ids in DARKRUN.GFF / SAVE0N.SAV.
SAVE_HANDLES = 3
SAVE_COMBAT = 5
SAVE_ITEMS = 7

HANDLE_NONE = 9999

ITEM_SIZE = 21
COMBAT_SIZE = 58
CHARREC_SIZE = 71
IT1R_SIZE = 20
NAME_SIZE = 25
HANDLE_SIZE = 3
HANDLE_MAX = 524
ITEM_POOL_MAX = 400

ITEM_FIELDS = [
    ("id", "h", 0), ("qty", "H", 2), ("next", "h", 4), ("value", "H", 6),
    ("contents", "h", 8), ("it1r", "h", 10), ("icon", "h", 12),
    ("charges", "B", 14), ("qty_mirror", "B", 15), ("special", "B", 16),
    ("slot", "B", 17), ("name", "B", 18), ("bonus", "b", 19),
    ("enchant", "B", 20),
]

COMBAT_FIELDS = [
    ("hp", "h", 0), ("psp", "h", 2), ("char_index", "h", 4), ("id", "h", 6),
    ("worn", "h", 8), ("weapons", "h", 10), ("pack", "h", 12),
    ("ac", "b", 26), ("move", "B", 27), ("status", "B", 28),
    ("thac0", "b", 31),
]

CHARREC_FIELDS = [
    ("xp", "I", 0), ("xp_high", "I", 4), ("base_hp", "h", 8),
    ("high_hp", "h", 10), ("base_psp", "h", 12), ("id", "h", 14),
]

IT1R_FIELDS = [
    ("class_bits", "H", 0), ("damage_type", "H", 2), ("weight", "H", 4),
    ("breakage", "B", 6), ("material", "B", 8), ("placement", "B", 9),
    ("range", "B", 10), ("attacks", "B", 11), ("sides", "B", 12),
    ("dice", "B", 13), ("bonus", "b", 14), ("flags", "B", 15),
    ("legal_class", "H", 16), ("base_ac", "b", 18),
]

SLOT_NAMES = {
    0: "arm", 1: "ammo", 2: "missile", 3: "hand0", 4: "finger0",
    5: "waist", 6: "legs", 7: "head", 8: "neck", 9: "chest", 10: "hand1",
    11: "finger1", 12: "cloak", 13: "foot",
}

HANDLE_TYPES = {0: "free", 1: "item", 2: "combat", 3: "it1r"}


def slot_name(slot):
    if slot in SLOT_NAMES:
        return SLOT_NAMES[slot]
    if 14 <= slot <= 25:
        return f"pack{slot - 13}"
    if slot == 255:
        return "loose"
    return f"slot{slot}"


def _read(read_block, state_dir, linear, length):
    import mcpc
    return mcpc.mem_dump(state_dir, linear, length)


def read_ds(read_block, state_dir):
    """Current DS via `EV DS` (the CPU dump is paged and gets truncated)."""
    for line in read_block(state_dir, "EV DS"):
        token = line.strip().split()
        if token and len(token[0]) in (4, 8):
            try:
                return int(token[0], 16) & 0xFFFF
            except ValueError:
                continue
    raise RuntimeError("could not read DS from `EV DS`")


def dgroup_base(read_block, state_dir, ds=None):
    if ds is None:
        ds = read_ds(read_block, state_dir)
    return ds * 16


def read_u16(read_block, state_dir, linear):
    return struct.unpack("<H", _read(read_block, state_dir, linear, 2))[0]


def read_i16(read_block, state_dir, linear):
    return struct.unpack("<h", _read(read_block, state_dir, linear, 2))[0]


def read_far(read_block, state_dir, linear):
    """Far pointer (offset, segment) -> linear address."""
    off, seg = struct.unpack("<HH", _read(read_block, state_dir, linear, 4))
    return seg * 16 + off


def table_base(read_block, state_dir, dgroup, sym):
    return read_far(read_block, state_dir, dgroup + DGROUP[sym])


def names_base(read_block, state_dir, dgroup):
    off = read_u16(read_block, state_dir, dgroup + DGROUP["names_off"])
    seg = read_u16(read_block, state_dir, dgroup + DGROUP["names_seg"])
    return seg * 16 + off


def unpack(fields, data):
    out = {}
    for name, fmt, off in fields:
        (value,) = struct.unpack_from("<" + fmt, data, off)
        out[name] = value
    return out


def item(read_block, state_dir, pool, index):
    if not 0 <= index < ITEM_POOL_MAX:
        return None
    data = _read(read_block, state_dir, pool + index * ITEM_SIZE, ITEM_SIZE)
    rec = unpack(ITEM_FIELDS, data)
    rec["index"] = index
    return rec


def combat(read_block, state_dir, base, index):
    data = _read(read_block, state_dir, base + index * COMBAT_SIZE, COMBAT_SIZE)
    rec = unpack(COMBAT_FIELDS, data)
    name = data[40:58].split(b"\0")[0].decode("latin-1")
    rec["name"] = name
    rec["index"] = index
    return rec


def charrec(read_block, state_dir, base, index):
    data = _read(read_block, state_dir, base + index * CHARREC_SIZE,
                 CHARREC_SIZE)
    rec = unpack(CHARREC_FIELDS, data)
    rec["index"] = index
    rec["raw"] = data
    return rec


def charrecs(read_block, state_dir, dgroup, count=16):
    """Character records (xp/HP/psp), the array the award opcode writes."""
    base = table_base(read_block, state_dir, dgroup, "charrecs")
    return base, [charrec(read_block, state_dir, base, i)
                  for i in range(count)]


def it1r(read_block, state_dir, base, index):
    data = _read(read_block, state_dir, base + index * IT1R_SIZE, IT1R_SIZE)
    rec = unpack(IT1R_FIELDS, data)
    rec["index"] = index
    return rec


def name_entry(read_block, state_dir, base, index):
    data = _read(read_block, state_dir, base + index * NAME_SIZE, NAME_SIZE)
    text = data.split(b"\0")[0].decode("latin-1")
    return {"index": index, "name": text, "raw": data.hex()}


def handle(read_block, state_dir, table, index):
    if not 0 <= index < HANDLE_MAX:
        return None
    data = _read(read_block, state_dir, table + index * HANDLE_SIZE, HANDLE_SIZE)
    kind = data[0]
    target = struct.unpack_from("<H", data, 1)[0]
    return {"handle": index, "type": kind, "type_name": HANDLE_TYPES.get(kind, "?"),
            "index": target}


def party_anchors(read_block, state_dir, combat_base):
    """(handle, kind) pairs from the live party records.

    kind is "worn" / "weapons" / "pack" and constrains the slot byte of the
    item the handle must resolve to."""
    anchors = []
    for rec in party(read_block, state_dir, combat_base):
        for key in ("worn", "weapons", "pack"):
            value = rec[key]
            if value != HANDLE_NONE:
                anchors.append((value, key))
    return anchors


def _slot_matches(kind, slot):
    if kind == "pack":
        return 14 <= slot <= 25
    return slot < 14  # worn/weapons: an equipment slot


def locate_handle_table(read_block, state_dir, pool, anchors,
                        start=0x40000, end=0xA0000):
    """Find the live handle table.

    The code addresses it through a relocated segment literal, so the
    address is not a constant. A candidate base is accepted when every
    party anchor resolves to a *distinct* live item whose slot matches the
    chain it came from; among the matches the one with the most self-
    consistent free rows (type 0, index == own ordinal) wins."""
    import mcpc
    if len(anchors) < 3:
        return None
    data = mcpc.mem_dump(state_dir, start, end - start)
    items = mcpc.mem_dump(state_dir, pool, ITEM_POOL_MAX * ITEM_SIZE)

    def item(index):
        if index < 0 or index >= ITEM_POOL_MAX:
            return None
        base = index * ITEM_SIZE
        (item_id,) = struct.unpack_from("<h", items, base)
        if item_id == 0:
            return None
        return items[base + 17]          # slot byte

    best = (-1, None)
    n = len(data)
    span = max(h for h, _ in anchors) * HANDLE_SIZE + HANDLE_SIZE
    for base in range(0, n - span):
        used = set()
        ok = True
        for handle, kind in anchors:
            at = base + handle * HANDLE_SIZE
            if data[at] != 1:
                ok = False
                break
            index = data[at + 1] | (data[at + 2] << 8)
            slot = item(index)
            if slot is None or index in used or not _slot_matches(kind, slot):
                ok = False
                break
            used.add(index)
        if not ok:
            continue
        free_rows = 0
        for k in range(HANDLE_MAX):
            at = base + k * HANDLE_SIZE
            if at + HANDLE_SIZE > n:
                break
            if data[at] == 0 and (data[at + 1] | (data[at + 2] << 8)) == k:
                free_rows += 1
        if free_rows > best[0]:
            best = (free_rows, start + base)
    return best[1]


def chain(read_block, state_dir, table, pool, handle_index, limit=64):
    """Walk a chain: the first link is a handle, the rest are `next` pool
    indices (the same rule as the engine's item loader)."""
    out = []
    seen = set()
    current = handle_index
    from_handle = True
    while current is not None and len(out) < limit:
        if from_handle:
            if current == HANDLE_NONE:
                break
            entry = handle(read_block, state_dir, table, current)
            if not entry or entry["type"] != 1:
                break
            index = entry["index"]
            from_handle = False
        else:
            if current == HANDLE_NONE:
                break
            index = current
        if index in seen:
            out.append({"error": "cycle", "index": index})
            break
        seen.add(index)
        rec = item(read_block, state_dir, pool, index)
        if not rec or rec["id"] == 0:
            break
        out.append(rec)
        current = rec["next"]
    return out


def party(read_block, state_dir, combat_base, max_records=48):
    members = []
    for i in range(max_records):
        rec = combat(read_block, state_dir, combat_base, i)
        if rec["id"] != -32000 - rec["char_index"]:
            continue
        if not rec["name"]:
            continue
        members.append(rec)
    return members
