#!/usr/bin/env python3
"""Are the folders of the mod (mods/mvp27, -d2, -d3) complete, that is: every file of their lists there, with its size?

    python3 tools/release/check_mod.py <game folder>/mods
"""
import os
import sys


def check(mods):
    bad = 0
    for d in ("mvp27", "mvp27-d2", "mvp27-d3"):
        p = os.path.join(mods, d, "modiso.txt")
        if not os.path.exists(p):
            print(d, "is not there")
            bad += 1
            continue
        n, wrong, listed = 0, [], set()
        for line in open(p, encoding="utf-8"):
            if not line.startswith(("file = ", "shared = ")):
                continue
            kind, rest = line.rstrip("\n").split(" = ", 1)
            name, size = rest.rsplit(" ", 1)
            listed.add(name)
            q = os.path.join(mods, "mvp27" if kind == "shared" else d, name)
            n += 1
            if not os.path.exists(q) or os.path.getsize(q) != int(size):
                wrong.append((name, int(size), os.path.getsize(q) if os.path.exists(q) else "missing"))
        if not os.path.exists(os.path.join(mods, d, "program.elf")):
            wrong.append(("program.elf", 0, "missing"))
        more = [os.path.relpath(os.path.join(r, f), os.path.join(mods, d)) for r, _, fs in os.walk(os.path.join(mods, d, "DATA")) for f in fs]
        more = [f for f in more if f not in listed]
        print(f"{d}: {n} listed, {len(wrong)} wrong {wrong[:3]}, {len(more)} not in the list {more[:3]}")
        bad += len(wrong)
    return bad


if __name__ == "__main__":
    sys.exit(1 if check(sys.argv[1]) else 0)
