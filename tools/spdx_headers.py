#!/usr/bin/env python3
"""Add or replace SPDX license headers in C/H sources.

Usage:
  python3 spdx_header.py src/ --identifier GPL-3.0-or-later
  python3 spdx_header.py src/ --identifier GPL-3.0-or-later --dry-run

Replaces the first SPDX-License-Identifier line found within the first 40
lines of each file. If none exists, inserts one after a leading block
comment (if any) or at the top of the file. Optionally manages the
copyright line via --copyright.
"""
import argparse
import re
import sys
from pathlib import Path

DEFAULT_EXTS = {".c", ".h"}
SCAN_DEPTH = 40  # only look for existing SPDX tags near the top


def process_file(path: Path, identifier: str, copyright_line: str | None,
                 dry_run: bool) -> str:
    text = path.read_text(encoding="utf-8", errors="surrogateescape")
    lines = text.splitlines(keepends=True)

    # --- Case 1: SPDX tag already present -> replace it in place ---
    for i, line in enumerate(lines[:SCAN_DEPTH]):
        if "SPDX-License-Identifier:" in line:
            new = re.sub(r"SPDX-License-Identifier:\s*([^\s*]+(?:[^\n]*)"
                         r"(?=\s*\*/)|[^\s*]+)",
                         f"SPDX-License-Identifier: {identifier}",
                         line, count=1)
            # simpler + safer: cut at end of identifier token, keep comment style
            m = re.search(r"SPDX-License-Identifier:\s*(\S+)", line)
            if m and m.group(1) != identifier:
                new = line.replace(m.group(0),
                                   f"SPDX-License-Identifier: {identifier}")
                if not dry_run:
                    lines[i] = new
                    path.write_text("".join(lines), encoding="utf-8",
                                    errors="surrogateescape")
                return "updated"
            return "unchanged"

    # --- Case 2: no SPDX tag -> insert after leading block comment ---
    insert_at = 0
    if lines and re.match(r"\s*/\*", lines[0]):
        # find end of the first block comment
        for i, line in enumerate(lines):
            if "*/" in line:
                insert_at = i + 1
                break
    spdx = f"/* SPDX-License-Identifier: {identifier} */\n"
    block = [spdx]
    if copyright_line:
        block.append(f"/* {copyright_line} */\n")
    lines[insert_at:insert_at] = block
    if not dry_run:
        path.write_text("".join(lines), encoding="utf-8", errors="surrogateescape")
    return "added"


def iter_sources(root: Path, exts: set[str], skip_patterns: list[str]):
    for path in sorted(root.rglob("*")):
        if not path.is_file() or path.suffix not in exts:
            continue
        s = str(path)
        if any(re.search(p, s) for p in skip_patterns):
            continue
        yield path


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("root", type=Path, help="directory to scan")
    ap.add_argument("--identifier", required=True,
                    help="e.g. GPL-3.0-or-later, BSD-3-Clause")
    ap.add_argument("--copyright", metavar="TEXT", default=None,
                    help='copyright line to insert with new headers, '
                         'e.g. "Copyright (C) 2025 Jane Doe"')
    ap.add_argument("--ext", action="append", default=None,
                    help=f"extensions to process (default: {sorted(DEFAULT_EXTS)})")
    ap.add_argument("--skip", action="append", default=[],
                    help="regex; matching paths are skipped "
                         "(e.g. 'vendored|third_party|derived_from_mit')")
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    exts = set(args.ext) if args.ext else DEFAULT_EXTS
    stats = {"added": 0, "updated": 0, "unchanged": 0}
    for path in iter_sources(args.root, exts, args.skip):
        try:
            result = process_file(path, args.identifier, args.copyright,
                                  args.dry_run)
            stats[result] += 1
            if result != "unchanged" or args.dry_run:
                verb = "[dry-run] would " if args.dry_run else ""
                print(f"{verb}{result}: {path}")
        except Exception as e:
            print(f"ERROR {path}: {e}", file=sys.stderr)
    print(f"\n{stats['added']} added, {stats['updated']} updated, "
          f"{stats['unchanged']} unchanged")
    return 0


if __name__ == "__main__":
    sys.exit(main())

