#!/usr/bin/env python3
"""Makes the public copy of the source: only what is on the list below, and nothing private in it.

    python3 tools/release/make_source.py OUT_DIR [--readme OTHER.md] [--words private.txt] [--disc "MVP 07 NCAA Baseball (USA).iso"]

OUT_DIR must not exist yet or be a copy made by this script. --words: words that must not appear anywhere, one per line.
"""
import argparse
import fnmatch
import os
import re
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_release import PRIVATE, ROOT, find_original

TAKE = [                                                   # what goes in
    "CMakeLists.txt", "mingw.cmake", "recomplauncher.json", "docs/CREDITS.txt", "docs/CONTROLS.txt",
    "runtime/include/*.h", "runtime/src/*.cpp", "runtime/src/*.h", "runtime/src/*.inc", "runtime/src/*.mm", "runtime/src/vk/*", "runtime/win/*",
    "runtime/tests/events_test.cpp", "runtime/tests/games/*.txt", "runtime/tests/backup_test.cpp", "runtime/tests/test_ops.cpp",
    "runtime/third_party/*",
    "tools/extract_iso.py", "tools/isofile.py", "tools/bigfile.py", "tools/refpack.py", "tools/loc.py", "tools/datafile.py", "tools/ssh.py", "tools/eedis.py", "tools/vudis.py",
    "tools/make_font.py", "tools/make_ui_font.py", "tools/make_icons.py", "tools/pci_test.cpp",
    "tools/recomp/*.py", "tools/recomp/*.txt",
    "tools/release/*.py", "tools/release/*.cpp", "tools/release/system.json", "tools/release/texts/*",
]
LEAVE = ["*/__pycache__/*", "*.pyc", "*.n", "*.part", "*/.*", "tools/release/make_features.py", "tools/release/make_hd_2x.py", "tools/release/features.json"]
TEXT = (".cpp", ".h", ".inc", ".mm", ".c", ".py", ".txt", ".md", ".json", ".cmake", ".rc", ".manifest", ".frag", ".vert", ".glsl", "")
WORDS = [("the owner's", "Ripalda's"), ("the owner has", "Ripalda has"), ("the owner did", "Ripalda did"), ("(the owner)", "(Ripalda)"), ("by the owner)", "by Ripalda)"), ("the owner", "Ripalda")]      # comments speak of him by his name here
OWN = re.compile(r"third_party/|stb_|dr_flac|dr_mp3|pl_mpeg")
MARK = ".made-by-make_source"


def wanted(rel):
    return any(fnmatch.fnmatch(rel, p) for p in TAKE) and not any(fnmatch.fnmatch(rel, p) for p in LEAVE)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("out")
    p.add_argument("--readme", default=os.path.join(ROOT, "README.md"))
    p.add_argument("--words")
    p.add_argument("--disc")
    a = p.parse_args()
    out = os.path.abspath(a.out)
    if os.path.exists(out):
        if not os.path.exists(os.path.join(out, MARK)):
            sys.exit("%s is there already and was not made by this script" % out)
        shutil.rmtree(out)
    os.makedirs(out)
    open(os.path.join(out, MARK), "w").close()
    files = []
    for top in ("CMakeLists.txt", "mingw.cmake", "recomplauncher.json", "docs", "runtime", "tools"):
        full = os.path.join(ROOT, top)
        for d, dirs, fs in [(ROOT, [], [top])] if os.path.isfile(full) else os.walk(full):
            files += [os.path.relpath(os.path.join(d, f), ROOT).replace(os.sep, "/") for f in fs]
    files = sorted(f for f in files if wanted(f))
    for f in files:
        data = open(os.path.join(ROOT, f), "rb").read()
        if not OWN.search(f) and f.endswith((".cpp", ".h", ".inc", ".mm")):
            s = data.decode("utf-8")
            for x, y in WORDS:
                s = s.replace(x, y)
            data = s.encode("utf-8")
        os.makedirs(os.path.dirname(os.path.join(out, f)), exist_ok=True)
        open(os.path.join(out, f), "wb").write(data)
    for name, src in (("README.md", a.readme), ("LICENSE", os.path.join(ROOT, "LICENSE")), ("BUILDING.md", os.path.join(ROOT, "tools", "release", "texts", "BUILDING.md"))):
        if src:
            shutil.copyfile(src, os.path.join(out, name))
            files.append(name)
    rows = [l.split() for l in open(os.path.join(ROOT, "tools", "release", "texts", "from_mvp2005.txt"), encoding="utf-8") if l[0] != "#"]      # what comes from the MVP 2005 recomp
    listed = "\n".join("  %3d %%  %s" % (max(1, 100 * int(n) // int(of)), f) for n, of, f in sorted(rows, key=lambda x: x[2]) if f in files and int(n) > 2)
    notice = open(os.path.join(ROOT, "tools", "release", "texts", "NOTICE.txt"), encoding="utf-8").read().replace("@FILES@", listed)
    open(os.path.join(out, "NOTICE"), "w", encoding="utf-8").write(notice)
    files.append("NOTICE")
    with open(os.path.join(out, ".gitignore"), "w") as g:
        g.write("# your own disc and what is made from it never belong in here\ngame/\ngenerated/\nout*/\nmemcards/\nmemcards-backup/\nmods/\ntextures/\nmusic/\nSoundtrack/\nscreenshots/\nlogs/\ncache/\nmvp07.ini\n*.iso\n*.chd\n*.cso\n*.zso\n*.log\n__pycache__/\n")
    # the gate
    bad = []
    extra = [re.compile(re.escape(w.strip().encode()), re.I) for w in open(a.words, encoding="utf-8") if w.strip()] if a.words else []
    for f in files:
        path = os.path.join(out, f)
        data = open(path, "rb").read()
        if f != "runtime/win/mvp27.ico" and os.path.splitext(f)[1].lower() not in TEXT and not f.startswith("runtime/third_party/"):
            bad.append("not a text: " + f)
        if len(data) > 3 << 20:
            bad.append("too large for source: " + f)
        for r, what in PRIVATE + [(w, "a private word") for w in extra]:
            for m in r.finditer(data):
                line = data[data.rfind(b"\n", 0, m.start()) + 1:data.find(b"\n", m.end())]
                if f == "tools/release/make_release.py" and b'(rb"' in line:
                    continue                               # the list of what is looked for
                bad.append("%s in %s: %r" % (what, f, line[:160]))
    if a.disc:
        bad += [l for l in find_original(a.disc, [os.path.join(out, f) for f in files]) if re.match(r"\d+ \d+ ", l)]
    os.remove(os.path.join(out, MARK)) if bad else None
    for b in bad[:60]:
        print("NO:", b)
    print("%d files, %d KB in %s%s" % (len(files), sum(os.path.getsize(os.path.join(out, f)) for f in files) >> 10, out, ": REFUSED, %d reasons" % len(bad) if bad else ": OK"))
    if bad:
        open(os.path.join(out, MARK), "w").close()
        sys.exit(1)


main()
