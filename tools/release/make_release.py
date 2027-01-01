#!/usr/bin/env python3
"""Makes the zip that players download, and refuses to if there is anything in it that doesn't belong there.

    python3 tools/release/make_release.py OUT_DIR --exe MVP27.exe --sdl SDL2.dll --espn mods/espn --layouts layouts.pack --pack mvp27.pack
                                          [--version 0.25-beta.3] [--disc "MVP 07 NCAA Baseball (USA).iso" --raw-pack raw.pack] [--words private.txt]
    python3 tools/release/make_release.py --check THE.zip [--disc ...] [--raw-pack ...] [--words ...]

Before it, in this order:
    MVP27 --make-mod-pack DISC                                 mods/mvp27.pack from complete mod folders
    pack_more DISC mods/mvp27.pack raw.pack                    takes out what is somewhere else on the disc
    shrink_pack.py raw.pack mvp27.pack                         packs it
    MVP27 --make-layouts DISC mods/espn layouts.pack           the menus' layouts as differences to the disc
    x86_64-w64-mingw32-strip -o MVP27.exe outw/mvp07.exe       without names and paths of the computer it was built on; then sign it

--disc runs find_original (built with g++ when needed) over everything that goes in: no piece of the disc may be in there.
--words: a text file with words that must not appear anywhere (names, folders), one per line. It is not part of the source.
"""
import argparse
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
from refpack import _unpack

ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
LIMIT = 2 ** 31                                            # GitHub takes files below 2 GiB
TOP = {"MVP27.exe", "SDL2.dll", "recomplauncher.json", "README.txt", "CONTROLS.txt", "CREDITS.txt", "LICENSES.txt"}
FOLDERS = {                                                # what may be where
    "mods/espn/": {".png", ".jpg", ".json", ".txt", ".bin", ".dat", ".tbl", ".mp2", ".mpg", ".pack"},
    "mods/mvp27.pack": {".pack"},
    "Soundtrack/": {".txt"},
}
LAYOUTS = ("DATA", "classic/DATA", "disc10/DATA", "modern/DATA")      # in layouts.pack instead
NEVER = re.compile(r"(^|/)(memcards|screenshots|logs|cache|dump|__pycache__|\.git|\.DS_Store|Thumbs\.db|desktop\.ini)(/|$)|\.(iso|chd|cso|zso|bin2|big|elf|loc|fel|ssh|sfn|vp6|asf|log|dmp|psu|ps2|ini|bak|tmp|part|pdb|psd|ai|mp3|m4a|flac|ogg|wav|py|zip|7z)$|SLUS|BASLUS|played\.txt|jukebox\.txt", re.I)
PRIVATE = [(re.compile(p, re.I), t) for p, t in (
    (rb"/home/[a-z]", "a folder of the build computer"), (rb"[a-z]:[\\/]+users[\\/]+[^\\/%<\"\s]", "a Windows user's folder"), (rb"/Users/[a-z]", "a Mac user's folder"), (rb"/root/", "a folder of the build computer"),
    (rb"gh[pousr]_[A-Za-z0-9]{30}|github_pat_[A-Za-z0-9_]{20}|sk-[a-z]{2,5}-[A-Za-z0-9_-]{20}|AKIA[0-9A-Z]{16}|-----BEGIN [A-Z ]*PRIVATE KEY", "a key"),
    (rb"generated with \[|co-authored-by:", "a line that doesn't belong into a release"))]
ZIP_TIME = (2027, 1, 1, 12, 0, 0)


def rel_files(root):
    return sorted(os.path.relpath(os.path.join(d, f), root).replace(os.sep, "/") for d, _, fs in os.walk(root, followlinks=True) for f in fs)


def clean_png(data):
    """without texts, dates and camera data; the picture stays as it is"""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        return data
    out, p = bytearray(data[:8]), 8
    while p + 8 <= len(data):
        n, kind = struct.unpack(">I4s", data[p:p + 8])
        if kind not in (b"tEXt", b"zTXt", b"iTXt", b"eXIf", b"tIME"):
            out += data[p:p + 12 + n]
        p += 12 + n
        if kind == b"IEND":
            break
    return bytes(out)


def clean_jpg(data):
    if data[:2] != b"\xff\xd8":
        return data
    out, p = bytearray(data[:2]), 2
    while p + 4 <= len(data) and data[p] == 0xFF and data[p + 1] != 0xDA:
        n = struct.unpack(">H", data[p + 2:p + 4])[0]
        if not (data[p + 1] in (0xE1, 0xED, 0xFE)):          # Exif/XMP, Photoshop, comments
            out += data[p:p + 2 + n]
        p += 2 + n
    return bytes(out + data[p:])


def licenses():
    lib = os.path.join(ROOT, "runtime", "third_party")
    def text(*p):
        return open(os.path.join(lib, *p), encoding="utf-8", errors="replace").read().strip()
    parts = [("SDL2 (window, sound, controllers), zlib license", open(os.path.join(HERE, "texts", "SDL2.txt"), encoding="utf-8").read().strip()),
             ("libchdr (CHD disc images), BSD 3-Clause", text("libchdr", "LICENSE.txt")),
             ("LZMA SDK (inside libchdr)", text("libchdr", "deps", "lzma-26.02", "LICENSE")),
             ("Zstandard decoder (inside libchdr), BSD 3-Clause", open(os.path.join(HERE, "texts", "zstd.txt"), encoding="utf-8").read().strip()),
             ("miniz (inside libchdr), MIT license", open(os.path.join(HERE, "texts", "miniz.txt"), encoding="utf-8").read().strip()),
             ("Recomp Achievements library", text("rl-achievements", "LICENSE")),
             ("rcheevos (inside Recomp Achievements), MIT license", text("rl-achievements", "third_party", "rcheevos", "LICENSE")),
             ("cJSON (inside Recomp Achievements), MIT license", text("rl-achievements", "third_party", "cjson", "LICENSE")),
             ("SMAA (edge smoothing), MIT license", text("smaa", "LICENSE.txt")),
             ("Fonts, SIL Open Font License 1.1", open(os.path.join(HERE, "texts", "fonts.txt"), encoding="utf-8").read().strip())]
    line = "=" * 100
    return "LICENSES OF THE WORK BY OTHERS IN MVP 27 COLLEGE BASEBALL\nWho made what is in CREDITS.txt.\n\n" + "".join("%s\n%s\n%s\n\n%s\n\n\n" % (line, t, line, b) for t, b in parts)


def specs():
    s = json.load(open(os.path.join(HERE, "system.json"), encoding="utf-8"))
    names = (("os", "System"), ("cpu", "Processor"), ("gpu", "Graphics"), ("ram", "Memory"), ("storage", "Storage"))
    return "\n".join("%s\n%s" % (t, "\n".join("  %-11s %s" % (n, s[k][key]) for key, n in names)) for k, t in (("minimum", "Minimum (Low, 720p to 1080p)"), ("recommended", "Recommended (High, 1080p to 1440p)")))


def layouts_in(pack):
    """name -> CRC32 of what is in the file, unpacked (the format is in runtime/src/mod_layouts.inc)"""
    out, p = {}, 20
    for _ in range(struct.unpack("<I", pack[8:12])[0]):
        n = struct.unpack("<H", pack[p:p + 2])[0]
        name = pack[p + 2:p + 2 + n].decode()
        p += 2 + n
        parts, p = pack[p + 1], p + 2
        for _ in range(parts):
            p += 2 + struct.unpack("<H", pack[p:p + 2])[0]
        _size, crc, length = struct.unpack("<III", pack[p:p + 12])
        out[name], p = crc, p + 12 + length
    return out


def content_crc(path):
    data = open(path, "rb").read()
    if len(data) > 6 and data[1] == 0xFB and data[0] & 0x3E == 0x10:
        data = _unpack(data)
    return zlib.crc32(bytes(data))


def gather(a, stage):
    def put(rel, data):
        p = os.path.join(stage, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)
    def note(name):                                        # texts for Notepad
        return open(name, encoding="utf-8").read().replace("\r\n", "\n")
    crlf = lambda s: s.replace("\n", "\r\n").encode("utf-8-sig")
    put("README.txt", crlf(note(os.path.join(HERE, "texts", "README.txt")).replace("@VERSION@", a.version).replace("@SPECS@", specs())))
    put("Soundtrack/MVP 27 Soundtrack.txt", crlf(note(os.path.join(HERE, "texts", "Soundtrack.txt"))))
    put("CREDITS.txt", crlf(note(os.path.join(ROOT, "docs", "CREDITS.txt"))))
    put("CONTROLS.txt", crlf(note(os.path.join(ROOT, "docs", "CONTROLS.txt"))))
    put("LICENSES.txt", crlf(licenses()))
    put("recomplauncher.json", open(os.path.join(ROOT, "recomplauncher.json"), "rb").read())
    put("MVP27.exe", open(a.exe, "rb").read())
    put("SDL2.dll", open(a.sdl, "rb").read())
    os.makedirs(os.path.join(stage, "mods"), exist_ok=True)
    os.symlink(os.path.abspath(a.pack), os.path.join(stage, "mods", "mvp27.pack"))
    left = []
    for f in rel_files(a.espn):
        if any(f.startswith(l + "/") for l in LAYOUTS):
            left.append(f)
            continue
        data = open(os.path.join(a.espn, f), "rb").read()
        put("mods/espn/" + f, clean_png(data) if f.endswith(".png") else clean_jpg(data) if f.endswith(".jpg") else data)
    pack = open(a.layouts, "rb").read()
    has = layouts_in(pack) if pack[:8] == b"MVP27LAY" else {}
    old = sorted(set(has) ^ set(left)) + [f for f in left if f in has and has[f] != content_crc(os.path.join(a.espn, f))]
    if old:
        sys.exit("layouts.pack is not the one of this mod (%d files, %s ...): make it again" % (len(old), old[0]))
    put("mods/espn/layouts.pack", pack)


def write_zip(stage, name):
    part = name + ".part"
    with zipfile.ZipFile(part, "w", allowZip64=False) as z:
        for f in rel_files(stage):
            i = zipfile.ZipInfo(f, ZIP_TIME)
            i.external_attr = 0o644 << 16
            i.compress_type = zipfile.ZIP_STORED if f.endswith((".png", ".jpg", ".mpg", "mvp27.pack")) else zipfile.ZIP_DEFLATED
            with open(os.path.join(stage, f), "rb") as src, z.open(i, "w") as dst:
                shutil.copyfileobj(src, dst, 1 << 20)
    os.replace(part, name)


def find_original(disc, files):
    tool = os.path.join(tempfile.gettempdir(), "find_original_%d" % os.getuid())
    src = os.path.join(HERE, "find_original.cpp")
    if not os.path.exists(tool) or os.path.getmtime(tool) < os.path.getmtime(src):
        subprocess.check_call(["g++", "-O2", "-std=c++17", "-w", src, "-o", tool])
    with tempfile.NamedTemporaryFile() as l:
        l.write(b"".join(f.encode() + b"\0" for f in files))
        l.flush()
        r = subprocess.run([tool, "-l", l.name, disc], capture_output=True, text=True)
    if r.returncode == 2:
        sys.exit("find_original: " + r.stderr)
    return r.stdout.splitlines()


def check(name, disc=None, raw=None, words=None):
    bad = []
    size = os.path.getsize(name)
    if size >= LIMIT:
        bad.append("the zip has %d bytes, GitHub takes less than %d" % (size, LIMIT))
    extra = [re.compile(re.escape(w.strip().encode()), re.I) for w in open(words, encoding="utf-8") if w.strip()] if words else []
    with zipfile.ZipFile(name) as z, tempfile.TemporaryDirectory() as t:
        names = z.namelist()
        low = [n.lower() for n in names]
        bad += ["twice: " + n for n in names if low.count(n.lower()) > 1] if len(set(low)) != len(low) else []
        for n in sorted(TOP | {"mods/mvp27.pack", "mods/espn/layouts.pack", "mods/espn/mod.json", "Soundtrack/MVP 27 Soundtrack.txt"}):
            if n not in names:
                bad.append("missing: " + n)
        look = []
        for i in z.infolist():
            n, ext = i.filename, os.path.splitext(i.filename)[1].lower()
            home = next((f for f in FOLDERS if n.startswith(f)), None)
            if "\\" in n or ".." in n or n.startswith("/") or i.external_attr >> 28 == 0xA or len(n) > 180 or re.search(r'[<>:"|?*]', n):
                bad.append("a name Windows can't use, or a link: " + n)
            if n not in TOP and (not home or ext not in FOLDERS[home]):
                bad.append("doesn't belong in there: " + n)
            if NEVER.search(n):
                bad.append("never: " + n)
            if any(n.startswith("mods/espn/" + l + "/") for l in LAYOUTS):
                bad.append("a layout that is made from the disc's: " + n)
            if n == "mods/mvp27.pack":
                with z.open(i) as f:
                    head = f.read(28)
                if head[:8] != b"MVP27PK2":
                    bad.append("mods/mvp27.pack was not packed (shrink_pack.py)")
                if raw and open(raw, "rb").read(20)[8:20] != head[8:20]:
                    bad.append("the raw pack is not the one that is in the zip")
                continue
            data = z.read(i)
            for r, what in PRIVATE + [(w, "a private word") for w in extra]:
                m = r.search(data)
                if m:
                    bad.append("%s in %s: %r" % (what, n, data[max(0, m.start() - 20):m.end() + 30]))
            if ext == ".png" and clean_png(data) != data or ext == ".jpg" and clean_jpg(data) != data:
                bad.append("a picture with texts or camera data: " + n)
            if disc:
                p = os.path.join(t, n)
                os.makedirs(os.path.dirname(p), exist_ok=True)
                open(p, "wb").write(data)
                look.append(p)
        exe = z.read("MVP27.exe") if "MVP27.exe" in names else b""
        if exe[:2] != b"MZ" or b".debug_info" in exe[:4096]:
            bad.append("MVP27.exe is not a Windows program, or still has its debug data")
        try:
            json.loads(z.read("recomplauncher.json"))
        except (KeyError, ValueError) as e:
            bad.append("recomplauncher.json: %s" % e)
        if disc:
            if not raw:
                bad.append("--disc needs --raw-pack too: the pack in the zip can't be looked into")
            for l in find_original(disc, look + ([raw] if raw else [])):
                m = re.match(r"(\d+) \d+ (.*) <- (.*)", l)
                if m and int(m[1]) > (2048 if m[2].endswith("MVP27.exe") else 0):      # (the recompiled program knows a few of the game's small graphics programs by their bytes)
                    bad.append("%s bytes of the disc's %s in %s" % (m[1], m[3], os.path.relpath(m[2], t) if m[2].startswith(t) else m[2]))
                if not m:
                    print(l)
    for b in bad[:60]:
        print("NO:", b)
    print("%s: %d files, %d bytes (%.2f GB, %d MB below the limit)%s%s" % (os.path.basename(name), len(names), size, size / 1e9, (LIMIT - size) >> 20, "" if disc else ", not compared with the disc", ": REFUSED, %d reasons" % len(bad) if bad else ": OK"))
    return not bad


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("out", nargs="?")
    p.add_argument("--check")
    p.add_argument("--version", default="0.25-beta.3")
    for o in ("exe", "sdl", "espn", "layouts", "pack", "disc", "raw-pack", "words"):
        p.add_argument("--" + o)
    a = p.parse_args()
    if a.check:
        sys.exit(0 if check(a.check, a.disc, a.raw_pack, a.words) else 1)
    if not all((a.out, a.exe, a.sdl, a.espn, a.layouts, a.pack)):
        p.error("OUT_DIR, --exe, --sdl, --espn, --layouts and --pack are needed")
    os.makedirs(a.out, exist_ok=True)
    name = os.path.join(a.out, "MVP27-College-Baseball-v%s-Windows-x64.zip" % a.version)
    with tempfile.TemporaryDirectory(dir=a.out) as stage:
        gather(a, stage)
        write_zip(stage, name)
    if not check(name, a.disc, a.raw_pack, a.words):
        os.replace(name, name + ".refused")
        sys.exit(1)


if __name__ == "__main__":
    main()
