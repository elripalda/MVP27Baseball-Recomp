#!/usr/bin/env python3
"""Do the layouts made from mods/espn/layouts.pack hold the same as the mod's own folders?

    python3 tools/release/check_layouts.py <game folder>/cache/layouts-... <the mod's folder>

Packed files are compared unpacked: they may be packed a little differently. Exit code 0: all the same.
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from refpack import _unpack


def files(root, subs=("DATA", "classic/DATA", "disc10/DATA", "modern/DATA")):
    return {os.path.relpath(os.path.join(d, f), root) for s in subs for d, _, fs in os.walk(os.path.join(root, s)) for f in fs}


def content(path):
    data = open(path, "rb").read()
    packed = len(data) > 6 and data[1] == 0xFB and data[0] & 0x3E == 0x10
    return (packed, bytes(_unpack(data))) if packed else (False, data)


def main():
    made, own = sys.argv[1:3]
    a, b = files(made), files(own)
    for f in sorted(a ^ b)[:20]:
        print("only in", "the made folder:" if f in a else "the mod:", f)
    bad = [f for f in sorted(a & b) if content(os.path.join(made, f)) != content(os.path.join(own, f))]
    for f in bad[:20]:
        print("different:", f)
    size = [sum(os.path.getsize(os.path.join(r, f)) for f in a & b) for r in (made, own)]
    print(len(a & b), "files,", len(bad), "different,", len(a ^ b), "missing;", size[0], "bytes made,", size[1], "in the mod")
    return 1 if bad or a ^ b else 0


sys.exit(main())
