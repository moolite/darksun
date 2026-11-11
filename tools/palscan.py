#!/usr/bin/env python3
"""palscan.py — find VGA palettes in DarkSun data files.

Palettes are RAW 6-bit DAC values (bytes 0..63), 768 bytes (256 x RGB).
Scaled-8-bit encoding was ruled out by scan (0 hits).

Usage: palscan.py FILE|DIR...
"""
import sys, os

def scan(path):
    b = open(path, 'rb').read()
    n = len(b)
    hits, i = 0, 0
    def win_ok(i):
        w = b[i:i+768]
        if max(w) > 63: return False
        if any(w[k:k+8] == bytes(8) for k in range(0, 768, 8)): return False
        return len(set(w[::3])) >= 32
    while i <= n - 768:
        if win_ok(i):
            print(f'{path}: raw-DAC palette at {i:#x}')
            hits += 1
            i += 256
        else:
            i += 1
    return hits

if __name__ == '__main__':
    total = 0
    for p in sys.argv[1:]:
        if os.path.isdir(p):
            for f in sorted(os.listdir(p)):
                fp = os.path.join(p, f)
                if os.path.isfile(fp): total += scan(fp)
        else:
            total += scan(p)
    print('total:', total)
