#!/usr/bin/env python3
"""Makes the zip that players download, and refuses to if there is anything in it that doesn't belong there.

    python3 tools/release/make_release.py OUT_DIR --exe MVP27.exe --sdl SDL2.dll --espn mods/espn --layouts layouts.pack --pack mvp27.pack
                                          [--version 0.5] [--disc "MVP 07 NCAA Baseball (USA).iso" --raw-pack raw.pack] [--words private.txt]
    python3 tools/release/make_release.py --check THE.zip [--disc ...] [--raw-pack ...] [--words ...]
    python3 tools/release/make_release.py --check MAC.zip --windows THE_WINDOWS.zip [--user NAME] [the same]      (both are looked at; the Mac one is made by make_mac.py)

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
import hashlib
import json
import os
import plistlib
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
NEVER = re.compile(r"(^|/)(memcards|screenshots|logs|cache|dump|__pycache__|\.git|\.DS_Store|Thumbs\.db|desktop\.ini)(/|$)|\.(iso|chd|cso|zso|bin2|big|elf|loc|fel|ssh|sfn|vp6|asf|log|dmp|psu|ps2|ini|bak|tmp|part|pdb|psd|ai|mp3|m4a|flac|ogg|wav|py|zip|7z)$|SLUS|BASLUS|played\.txt|jukebox\.txt|windowtest\.txt", re.I)
PRIVATE = [(re.compile(p, re.I), t) for p, t in (
    (rb"/home/[a-z]", "a folder of the build computer"), (rb"[a-z]:[\\/]+users[\\/]+[^\\/%<\"\s]", "a Windows user's folder"), (rb"/Users/[a-z]", "a Mac user's folder"), (rb"/root/", "a folder of the build computer"),
    (rb"gh[pousr]_[A-Za-z0-9]{30}|github_pat_[A-Za-z0-9_]{20}|sk-[a-z]{2,5}-[A-Za-z0-9_-]{20}|AKIA[0-9A-Z]{16}|-----BEGIN [A-Z ]*PRIVATE KEY", "a key"),
    (rb"generated with \[|co-authored-by:", "a line that doesn't belong into a release"))]
ZIP_TIME = (2027, 1, 1, 12, 0, 0)
APP = "MVP 27 College Baseball.app/Contents/"
SDL = "Frameworks/SDL2.framework/"
MAC_LINKS = {SDL + "SDL2": b"Versions/Current/SDL2", SDL + "Resources": b"Versions/Current/Resources", SDL + "Versions/Current": b"A"}
MAC_OWN = {"MacOS/MVP27", "Info.plist", "PkgInfo", "_CodeSignature/CodeResources", "Resources/MVP27.icns"} | {SDL + "Versions/A/" + f for f in (      # everything else has to be in the Windows release, too
    "SDL2", "_CodeSignature/CodeResources", "Resources/Info.plist", "Resources/License.txt", "Resources/ReadMe.txt", "Resources/default.metallib",
    "Resources/CMake/sdl2-config.cmake", "Resources/CMake/sdl2-config-version.cmake")}
MAC_MAY = {SDL + "Versions/A/Resources/" + f for f in ("default.metallib", "CMake/sdl2-config.cmake", "CMake/sdl2-config-version.cmake")}      # may be missing
MAC_PRIVATE = [(re.compile(x, re.I), t) for x, t in ((rb"MVP07-recomp|scratchpad|Source Code[\\/]", "a folder of the build computer"), (rb"[a-z0-9][a-z0-9._%+-]+@(?:[a-z0-9-]{2,}\.)+[a-z]{2,}", "an e-mail address"))]
MAC_FINE = {                                               # looked at, and harmless: only this text, only in this file
    SDL + "Versions/A/SDL2": b"/" + b"Users/runner/work/SDL/",                                     # the computer that SDL's makers build it on
    SDL + "Versions/A/Resources/License.txt": b"Sam Lantinga <slouken@libsdl.org>",          # SDL's license names its author
    "MacOS/MVP27": b"\0Scratchpad RAM\0"}                                                    # a part of the PlayStation 2's memory, as rcheevos calls it
NOT_MAC = {"MVP27.exe", "SDL2.dll", "README.txt"}          # of the Windows release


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


def open_release(name):
    """a release's zip; if everything in it lies in one folder with the name of the zip, as if it didn't"""
    z = zipfile.ZipFile(name)
    top = {n.split("/")[0] for n in z.namelist() if n}
    if len(top) == 1 and re.fullmatch(r"MVP27-College-Baseball-v[0-9A-Za-z.\-]+-Windows-x64", min(top)):
        n = len(min(top)) + 1
        for i in z.filelist:
            i.filename = i.filename[n:]
        z.filelist = [i for i in z.filelist if i.filename]
        z.NameToInfo = {i.filename: i for i in z.filelist}
    return z


def check(name, disc=None, raw=None, words=None):
    bad = []
    size = os.path.getsize(name)
    if size >= LIMIT:
        bad.append("the zip has %d bytes, GitHub takes less than %d" % (size, LIMIT))
    extra = [re.compile(re.escape(w.strip().encode()), re.I) for w in open(words, encoding="utf-8") if w.strip()] if words else []
    with open_release(name) as z, tempfile.TemporaryDirectory() as t:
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


def arm64(data):
    """a Mac program for Apple chips, alone or in a file for both chips"""
    if data[:4] == b"\xca\xfe\xba\xbe":
        return any(struct.unpack(">I", data[8 + 20 * k:12 + 20 * k])[0] == 0x0100000C for k in range(min(8, struct.unpack(">I", data[4:8])[0])))
    return data[:8] == b"\xcf\xfa\xed\xfe\x0c\x00\x00\x01"


def signed(data):
    """has LC_CODE_SIGNATURE (a program for one chip)"""
    n, p = struct.unpack("<I", data[16:20])[0] if len(data) > 32 else 0, 32
    for _ in range(min(n, 1000)):
        if p + 8 > len(data):
            break
        kind, size = struct.unpack("<II", data[p:p + 8])
        if kind == 0x1D:
            return True
        p += max(size, 8)
    return False


def same(a, b):
    """two open files, to the last byte; and the SHA-256 of the first"""
    h, ok = hashlib.sha256(), True
    while True:
        x, y = a.read(1 << 20), b.read(1 << 20)
        h.update(x)
        ok = ok and x == y
        if not x and not y:
            return ok, h.digest()


def user_folders(users=()):
    """the folder names of whoever runs this, and of --user: only looked up now, never written down here"""
    names = {os.path.basename(os.path.expanduser("~").rstrip("/\\")), os.environ.get("USER", ""), os.environ.get("USERNAME", ""), *users} - {"", "~", "root"}
    return [(re.compile(rb"[\\/]" + re.escape(u.encode()) + rb"[\\/]", re.I), "a user's folder") for u in sorted(names)]


def check_mac(name, windows, disc=None, raw=None, words=None, users=()):
    """the Mac zip: the same contents as the Windows release, and nothing that isn't known"""
    if not check(windows, disc, raw, words):
        print("the Windows release itself was refused")
        return False
    bad, size = [], os.path.getsize(name)
    if size >= LIMIT:
        bad.append("the zip has %d bytes, GitHub takes less than %d" % (size, LIMIT))
    extra = [re.compile(re.escape(w.strip().encode()), re.I) for w in open(words, encoding="utf-8") if w.strip()] if words else []
    private = PRIVATE + MAC_PRIVATE + user_folders(users) + [(x, "a private word") for x in extra]
    with zipfile.ZipFile(name) as z, open_release(windows) as w, tempfile.TemporaryDirectory() as t:
        names = [i.filename for i in z.infolist() if not i.is_dir()]
        low = [n.lower() for n in names]
        bad += ["twice: " + n for n in names if low.count(n.lower()) > 1] if len(set(low)) != len(low) else []
        shared = {APP + "Resources/" + n: n for n in w.namelist() if n not in NOT_MAC and not n.endswith("/")}
        want = {"README.txt"} | {APP + n for n in MAC_OWN | set(MAC_LINKS)} | set(shared)
        bad += ["missing: " + n for n in sorted(want - {APP + n for n in MAC_MAY} - set(names))]
        folders = {n[:k + 1] for n in want for k, c in enumerate(n) if c == "/"}
        small, sums, look = {}, {}, []
        for i in z.infolist():
            n, mode = i.filename, i.external_attr >> 16
            inside = n[len(APP):] if n.startswith(APP) else ""
            if i.is_dir():
                if n not in folders:
                    bad.append("doesn't belong in there: " + n)
                continue
            if n not in want:
                bad.append(("never: " if NEVER.search(n) or "__MACOSX" in n else "doesn't belong in there: ") + n)
            if inside in MAC_LINKS:
                if mode >> 12 != 0xA or i.file_size > 200 or z.read(i) != MAC_LINKS[inside]:
                    bad.append("has to be a link to %s: %s" % (MAC_LINKS[inside].decode(), n))
                continue
            if mode >> 12 not in (0, 8):
                bad.append("a link, or no plain file: " + n)
                continue
            if inside in ("MacOS/MVP27", SDL + "Versions/A/SDL2") and mode & 0o111 != 0o111:
                bad.append("can't be started, its rights are %o: %s" % (mode & 0o777, n))
            if n in shared:
                with z.open(i) as a, w.open(shared[n]) as b:
                    ok, sums[inside] = same(a, b)
                if not ok:
                    bad.append("not the same as in the Windows release: " + n)
                    data = b"" if i.file_size > 1 << 28 else z.read(i)
                else:
                    continue
            else:
                data = small[n] = z.read(i)
                sums[inside] = hashlib.sha256(data).digest()
            if inside in MAC_FINE:
                data = data.replace(MAC_FINE[inside], b"\0")
            for r, what in private:
                seen = set()                               # each text once
                for d in (data, n.encode()):
                    for m in r.finditer(d):
                        if m.group(0) not in seen:
                            seen.add(m.group(0))
                            bad.append("%s in %s: %r" % (what, n, d[max(0, m.start() - 20):m.end() + 30]))
            if disc:
                p = os.path.join(t, "%d_%s" % (len(look), os.path.basename(n)))
                open(p, "wb").write(data)
                look.append(p)
        get = lambda n: small.get(APP + n, b"")
        prog = get("MacOS/MVP27")
        if not arm64(prog) or b"__debug_info" in prog[:16384]:
            bad.append("MacOS/MVP27 is not a program for Apple chips, or still has its debug data")
        elif not signed(prog):
            bad.append("MacOS/MVP27 is not signed")
        if not arm64(get(SDL + "Versions/A/SDL2")):
            bad.append("SDL2 is not for Apple chips")
        if get("Resources/MVP27.icns")[:4] != b"icns":
            bad.append("MVP27.icns is not a Mac icon")
        version = lambda b: (re.findall(r"^Version (.+?)\s*$", b.decode("utf-8-sig", "replace"), re.M) + ["?"])[0]
        mine, theirs = version(small.get("README.txt", b"")), version(w.read("README.txt"))
        if mine != theirs or theirs == "?":
            bad.append("README.txt is for version %s, the Windows release is %s" % (mine, theirs))
        if re.search(rb"@[A-Z]+@", small.get("README.txt", b"")):
            bad.append("README.txt still has a place to be filled in")
        try:
            info = plistlib.loads(get("Info.plist"))
            for k, v in (("CFBundleIdentifier", "dev.ripalda.mvp27"), ("CFBundleExecutable", "MVP27"), ("CFBundleIconFile", "MVP27"), ("LSMinimumSystemVersion", "11.0"), ("CFBundleShortVersionString", (re.findall(r"^[\d.]*\d", theirs) + ["?"])[0])):
                if info.get(k) != v:
                    bad.append("Info.plist: %s is %r, not %r" % (k, info.get(k), v))
        except Exception as e:
            bad.append("Info.plist can't be read: %s" % e)
        try:                                               # changed after it was signed: macOS would call the app damaged
            seal = plistlib.loads(get("_CodeSignature/CodeResources"))["files2"]
            for n in sorted(sums):
                if n.startswith("Resources/") and seal.get(n, {}).get("hash2") != sums[n]:
                    bad.append("not as it was when the app was signed: " + n)
            bad += ["signed, but not in there: " + n for n in sorted(seal) if n.startswith("Resources/") and n not in sums]
            if SDL[:-1] not in seal:
                bad.append("the signature doesn't know SDL2.framework")
        except Exception as e:
            bad.append("the signature can't be read: %s" % e)
        if disc:
            for l in find_original(disc, look):
                m = re.match(r"(\d+) \d+ (.*) <- (.*)", l)
                if m and int(m[1]) > (2048 if m[2].endswith("_MVP27") else 0):
                    bad.append("%s bytes of the disc's %s in %s" % (m[1], m[3], os.path.basename(m[2])))
                if not m:
                    print(l)
    for b in bad[:60]:
        print("NO:", b)
    print("%s: %d files, %d of them the same as in the Windows release, %d bytes (%d MB below the limit)%s%s%s" % (os.path.basename(name), len(names), len(shared), size, (LIMIT - size) >> 20,
        "" if words else ", no private words looked for", "" if disc else ", not compared with the disc", ": REFUSED, %d reasons" % len(bad) if bad else ": OK"))
    return not bad


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("out", nargs="?")
    p.add_argument("--check")
    p.add_argument("--version", default="0.5")
    for o in ("exe", "sdl", "espn", "layouts", "pack", "disc", "raw-pack", "words", "windows"):
        p.add_argument("--" + o)
    p.add_argument("--user", action="append", default=[], help="with a Mac zip: a user name of another computer it was built on (this one's is known)")
    a = p.parse_args()
    if a.check:
        with zipfile.ZipFile(a.check) as z:
            mac = any(".app/" in n for n in z.namelist())
        if mac and not a.windows:
            p.error("a Mac zip needs --windows: the Windows release that it was made from")
        if mac or a.windows:
            sys.exit(0 if check_mac(a.check, a.windows, a.disc, a.raw_pack, a.words, a.user) else 1)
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
