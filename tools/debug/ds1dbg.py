#!/usr/bin/env python3
"""ds1dbg — typed readers over the running DOSBox-X (via mcpc.py).

Talks to a running `mcpc.py start` daemon and resolves the DS1 runtime
structures through the symbol map in ds1sym.py.

    ds1dbg.py ds                       # current DS / DGROUP base
    ds1dbg.py pool                     # item pool base
    ds1dbg.py item 193 [--chain]       # one item instance (+ its next chain)
    ds1dbg.py chain 514                # walk a handle chain
    ds1dbg.py party [--chains]         # party combat records
    ds1dbg.py it1r 64
    ds1dbg.py name 28
    ds1dbg.py handles [--lin 0x...]    # locate/dump the handle table

Options before the command: --state-dir DIR (mcpc daemon), --ds HEX.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import mcpc
import ds1sym


class Db:
    def __init__(self, state_dir, ds=None):
        self.dir = mcpc.state_dir(state_dir)
        self.ds = ds if ds is not None else ds1sym.read_ds(mcpc.read_block, self.dir)
        self.dgroup = self.ds * 16
        rb, d = mcpc.read_block, self.dir
        self.pool = ds1sym.table_base(rb, d, self.dgroup, "items")
        self.combat_base = ds1sym.table_base(rb, d, self.dgroup, "combat")
        self.charrec_base = ds1sym.table_base(rb, d, self.dgroup, "charrecs")
        self.it1r_base = ds1sym.table_base(rb, d, self.dgroup, "it1r")
        self.names = ds1sym.names_base(rb, d, self.dgroup)
        self._handles = None

    def handles(self, force=None):
        if force is not None:
            self._handles = force
        if self._handles is None:
            anchors = ds1sym.party_anchors(mcpc.read_block, self.dir,
                                           self.combat_base)
            self._handles = ds1sym.locate_handle_table(
                mcpc.read_block, self.dir, self.pool, anchors)
        return self._handles

    def item(self, index):
        return ds1sym.item(mcpc.read_block, self.dir, self.pool, index)

    def combat(self, index):
        return ds1sym.combat(mcpc.read_block, self.dir, self.combat_base, index)

    def it1r(self, index):
        return ds1sym.it1r(mcpc.read_block, self.dir, self.it1r_base, index)

    def name(self, index):
        return ds1sym.name_entry(mcpc.read_block, self.dir, self.names, index)

    def handle(self, index):
        table = self.handles()
        if table is None:
            sys.exit("handle table not found; pass --handles <linear>")
        return ds1sym.handle(mcpc.read_block, self.dir, table, index)

    def chain(self, index):
        table = self.handles()
        if table is None:
            sys.exit("handle table not found; pass --handles <linear>")
        return ds1sym.chain(mcpc.read_block, self.dir, table, self.pool, index)


def fmt_item(db, rec):
    name = db.name(rec["name"])["name"] if 0 <= rec["name"] < 322 else "?"
    it = db.it1r(rec["it1r"]) if 0 <= rec["it1r"] < 115 else None
    bits = [f"#{rec['index']:3d}", f"{name:<20s}",
            f"slot={ds1sym.slot_name(rec['slot']):<8s}",
            f"id={rec['id']:6d}", f"it1r={rec['it1r']:3d}",
            f"qty={rec['qty']:<3d}", f"val={rec['value']:<5d}"]
    if it:
        if it["dice"]:
            bits.append(f"{it['attacks']}x{it['dice']}d{it['sides']}{it['bonus']:+d}")
        if it["base_ac"]:
            bits.append(f"ac{it['base_ac']:+d}")
        bits.append(f"wt={it['weight'] / 10:.1f}")
    bits.append(f"sp={rec['special']}")
    if rec["enchant"]:
        bits.append(f"+{rec['enchant']}")
    bits.append(f"next={rec['next']}")
    return "  ".join(bits)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--state-dir", default=None)
    ap.add_argument("--ds", default=None, help="override DS (hex)")
    ap.add_argument("--handles", default=None, help="handle table linear address")
    sub = ap.add_subparsers(dest="cmd", required=True)

    sub.add_parser("ds")
    sub.add_parser("pool")
    p_cr = sub.add_parser("charrecs", help="character records (xp/HP/psp)")
    p_cr.add_argument("--count", type=int, default=10)
    p_item = sub.add_parser("item")
    p_item.add_argument("index", type=int)
    p_item.add_argument("--chain", action="store_true")
    p_chain = sub.add_parser("chain")
    p_chain.add_argument("handle", type=int)
    p_party = sub.add_parser("party")
    p_party.add_argument("--chains", action="store_true")
    p_it = sub.add_parser("it1r")
    p_it.add_argument("index", type=int)
    p_nm = sub.add_parser("name")
    p_nm.add_argument("index", type=int)
    p_h = sub.add_parser("handles")
    p_h.add_argument("--lin", default=None)

    a = ap.parse_args()
    ds = int(a.ds, 16) if a.ds else None
    force = int(a.lin, 0) if getattr(a, "lin", None) else None
    if a.handles:
        force = int(a.handles, 0)
    db = Db(a.state_dir, ds)

    if a.cmd == "ds":
        print(f"DS={db.ds:04x}  DGROUP={db.dgroup:#07x}")
        return 0
    if a.cmd == "pool":
        print(f"items   {db.pool:#07x}")
        print(f"combat  {db.combat_base:#07x}")
        print(f"charrec {db.charrec_base:#07x}")
        print(f"it1r    {db.it1r_base:#07x}")
        print(f"names   {db.names:#07x}")
        table = db.handles(force)
        print(f"handles {table:#07x}" if table else "handles (not found)")
        return 0
    if a.cmd == "charrecs":
        base, recs = ds1sym.charrecs(mcpc.read_block, db.dir, db.dgroup,
                                     a.count)
        print(f"charrecs {base:#07x} (stride {ds1sym.CHARREC_SIZE})")
        for r in recs:
            if r["xp"] or r["base_hp"] or r["id"]:
                print(f"  [{r['index']:2d}] xp={r['xp']:>8d} "
                      f"high={r['xp_high']:>8d} hp={r['base_hp']:>4d} "
                      f"psp={r['base_psp']:>3d} id={r['id']:>6d}")
        return 0
    if a.cmd == "item":
        rec = db.item(a.index)
        if not rec or rec["id"] == 0:
            print(f"item {a.index}: empty")
            return 1
        print(fmt_item(db, rec))
        if a.chain:
            for nxt in ds1sym.chain(mcpc.read_block, db.dir, db.handles(),
                                    db.pool, a.index):
                print("  next:", fmt_item(db, nxt))
        return 0
    if a.cmd == "chain":
        items = db.chain(a.handle)
        for rec in items:
            print(fmt_item(db, rec))
        print(f"{len(items)} item(s)")
        return 0
    if a.cmd == "party":
        for rec in ds1sym.party(mcpc.read_block, db.dir, db.combat_base):
            print(f"{rec['name']:<12s} hp={rec['hp']:<3d} ac={rec['ac']:<3d} "
                  f"worn={rec['worn']:5d} weapons={rec['weapons']:5d} "
                  f"pack={rec['pack']:5d}")
            if a.chains:
                for label, hv in (("worn", rec["worn"]), ("weapons", rec["weapons"]),
                                  ("pack", rec["pack"])):
                    if hv == ds1sym.HANDLE_NONE:
                        continue
                    print(f"  {label}:")
                    for it in db.chain(hv):
                        print("   ", fmt_item(db, it))
        return 0
    if a.cmd == "it1r":
        rec = db.it1r(a.index)
        print(" ".join(f"{k}={v}" for k, v in rec.items()))
        return 0
    if a.cmd == "name":
        print(db.name(a.index))
        return 0
    if a.cmd == "handles":
        table = db.handles(force)
        if table is None:
            print("handle table not found in 0x40000..0xa0000")
            return 1
        print(f"handle table at {table:#07x}")
        for i in range(0, ds1sym.HANDLE_MAX):
            entry = ds1sym.handle(mcpc.read_block, db.dir, table, i)
            if entry["type"] != 0:
                print(f"  [{i:3d}] type={entry['type']} ({entry['type_name']}) "
                      f"index={entry['index']}")
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
