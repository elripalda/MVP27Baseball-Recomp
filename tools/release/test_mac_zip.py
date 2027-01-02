#!/usr/bin/env python3
"""make_mac.py and the Mac check of make_release.py with small made-up zips: the good one has to pass, each of the bad ones has to be refused for its own reason.

    python3 tools/release/test_mac_zip.py

No game, no disc and no real program needed. Where links can't be made (Windows without the right to) they are only acted; the signature is a made-up one everywhere.
"""
import contextlib, hashlib, io, os, plistlib, struct, sys, tempfile, zipfile
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_mac, make_release as mr

A = mr.APP
FW = A + mr.SDL
MACHO = b"\xcf\xfa\xed\xfe" + struct.pack("<IIIIIII", 0x0100000C, 0, 2, 1, 16, 0, 0) + struct.pack("<IIII", 0x1D, 16, 0, 0) + b"program"
VERSION = "0.5"
MAC_HOME, PC_HOME = b"/" + b"Users/someone/", b"C:" + b"\\Users\\someone\\"      # (in parts: make_source.py lets no such folder into the public source, and it is right)


def windows(name, top="", **more):
    files = {n: b"text of " + n.encode() for n in mr.TOP}
    files.update({"MVP27.exe": b"MZ program", "recomplauncher.json": b"{}", "README.txt": ("\ufeffMVP 27\r\nVersion %s\r\n" % VERSION).encode("utf-8"), "mods/mvp27.pack": b"MVP27PK2" + bytes(range(200)),
                  "mods/espn/layouts.pack": b"layouts", "mods/espn/mod.json": b"{}", "mods/espn/sub/a.txt": b"a", "Soundtrack/MVP 27 Soundtrack.txt": b"songs"})
    files.update(more)
    with zipfile.ZipFile(name, "w") as z:
        for n, d in files.items():
            z.writestr(top + n, d)


def run(f, *a):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        r = f(*a)
    return r, out.getvalue()


def change(src, dst, edit):
    """a copy of the zip; edit gets a list of [name, rights, data]"""
    with zipfile.ZipFile(src) as z:
        v = [[i.filename, i.external_attr >> 16, z.read(i)] for i in z.infolist()]
    v = edit(v) or v
    with zipfile.ZipFile(dst, "w") as z:
        for n, mode, d in v:
            i = zipfile.ZipInfo(n, mr.ZIP_TIME)
            i.create_system, i.external_attr = 3, mode << 16
            z.writestr(i, d)


def main(version_h):
    """VERSION as the Windows release has it, version_h as version.h has it"""
    t = tempfile.mkdtemp(prefix="mac_zip_")
    p = lambda *n: os.path.join(t, *n)
    def put(n, d):
        os.makedirs(os.path.dirname(p(n)), exist_ok=True)
        with open(p(n), "wb") as f:
            f.write(d)
    windows(p("win.zip"))
    put("MVP27", MACHO + b"\0Scratchpad RAM\0"); put("MVP27.icns", b"icns picture"); put("no.icns", b"\xff\xd8 a jpg"); put("words.txt", b"secretname\n")
    # the framework, as SDL's makers give it out
    f = "SDL2.framework/"
    for n, d in (("SDL2", b"\xca\xfe\xba\xbe" + struct.pack(">IIIIII", 1, 0x0100000C, 0, 48, 1, 0) + b"/" + b"Users/runner/work/SDL/SDL/src"), ("Resources/Info.plist", b"i"), ("Resources/License.txt", b"(C) Sam Lantinga <slouken@libsdl.org>"), ("Resources/ReadMe.txt", b"r"), ("_CodeSignature/CodeResources", b"s"), ("Headers/SDL.h", b"h")):
        put(f + "Versions/A/" + n, d)
    links = {n[len(mr.SDL):]: d.decode() for n, d in mr.MAC_LINKS.items()}
    links["Headers"] = "Versions/Current/Headers"
    real = True
    for n, d in links.items():
        try:
            os.symlink(d, p(f + n), target_is_directory=n != "SDL2")
        except OSError:
            real = False
            put(f + n, d.encode())
    if not real:                                           # acted: a small file with the target in it counts as a link
        acted = lambda x: any(os.path.normpath(str(x)).replace(os.sep, "/").endswith("SDL2.framework/" + n) for n in links)
        os.path.islink = acted
        os.readlink = lambda x: open(x).read()
    print("links:", "real" if real else "only acted")

    version = os.path.join(os.path.dirname(os.path.abspath(make_mac.__file__)), "..", "..", "runtime", "include", "version.h")
    failed = 0
    def say(ok, what, more=""):
        nonlocal failed
        failed += not ok
        print("ok    " if ok else "FAILED", what, "" if ok else more)
    def mac(*a):
        sys.argv = ["make_mac.py"] + list(a)
        try:
            return run(make_mac.main)[1]
        except SystemExit as e:
            return "STOP %s" % e
    true_open = open
    make_mac.open = lambda n, *a, **k: io.StringIO('#define MVP_VERSION "%s"' % version_h) if str(n).endswith("version.h") else true_open(n, *a, **k)      # (this source may have another one)
    class Fine:
        returncode = 0
    make_mac.subprocess.run = lambda *a, **k: Fine()       # (codesign, on a Mac)

    good = p("MVP27-College-Baseball-v%s-macOS-arm64.zip" % VERSION)
    args = [p("win.zip"), p("MVP27"), p("SDL2.framework"), p("MVP27.icns"), p("out"), "6"]
    say("not a Mac icon" in mac(*args[:3], p("no.icns"), *args[4:]), "make_mac: a picture that only calls itself .icns")
    windows(p("old.zip"), **{"README.txt": b"Version 0.25-beta.1\n"})
    say("is version" in mac(p("old.zip"), *args[1:]), "make_mac: a Windows release of another version")
    say("codesign" in mac(*args), "make_mac: the app")
    say("PIL" not in sys.modules, "make_mac: no Pillow needed")
    say("not signed" in mac("--zip", p("out"), good), "make_mac --zip: an app that isn't signed")
    c = p("out", make_mac.APP, "Contents")
    seal = {"Frameworks/SDL2.framework": {"cdhash": b"x"}}
    for d, _, fs in os.walk(os.path.join(c, "Resources")):
        for n in fs:
            x = os.path.join(d, n)
            seal[os.path.relpath(x, c).replace(os.sep, "/")] = {"hash2": hashlib.sha256(true_open(x, "rb").read()).digest()}
    os.makedirs(os.path.join(c, "_CodeSignature"))
    with true_open(os.path.join(c, "_CodeSignature", "CodeResources"), "wb") as o:
        plistlib.dump({"files2": seal}, o)
    say("macOS-arm64.zip" in mac("--zip", p("out"), good), "make_mac --zip: the signed app")
    say("already" in mac("--zip", p("out"), good), "make_mac --zip: never over an old zip")
    with zipfile.ZipFile(good) as z:
        r = z.read("README.txt")
        say(("Version %s\n" % VERSION).encode() in r and b"\r" not in r, "the README has the version")
        say(not any("Headers" in n for n in z.namelist()), "no headers of SDL")
        say(sum(i.external_attr >> 28 == 0xA for i in z.infolist()) == 3, "three links")

    ok, out = run(mr.check_mac, good, p("win.zip"), None, None, p("words.txt"))
    say(ok, "GOOD: as it was made", out)
    say(all(x in b"".join(zipfile.ZipFile(good).read(A + n) for n in mr.MAC_FINE) for x in mr.MAC_FINE.values()), "      (and the harmless texts of SDL2, its license and rcheevos are in it)")
    windows(p("in_folder.zip"), top="MVP27-College-Baseball-v%s-Windows-x64/" % VERSION)
    ok, out = run(mr.check_mac, good, p("in_folder.zip"))
    say(ok, "GOOD: the Windows release in a folder with its name", out)
    windows(p("odd.zip"), top="something/")
    say(not run(mr.check, p("odd.zip"))[0], "BAD: the Windows release in another folder")
    good_out = args[:4] + [p("out2"), "6"]
    say("codesign" in mac(p("in_folder.zip"), *good_out[1:]) and os.path.isfile(p("out2", make_mac.APP, "Contents", "Resources", "mods", "mvp27.pack")), "make_mac: from such a release, without the folder")
    def dirs(v):
        v[:0] = [[A, 0o40755, b""], [A + "Resources/mods/", 0o40755, b""]]
    change(good, p("dirs.zip"), dirs)
    ok, out = run(mr.check_mac, p("dirs.zip"), p("win.zip"))
    say(ok, "GOOD: with entries for its folders", out)

    def add(n, d=b"x", mode=0o100644):
        return lambda v: v.append([n, mode, d])
    def put_in(n, how, mode=None):
        def e(v):
            for x in v:
                if x[0] == n:
                    x[1], x[2] = mode or x[1], how(x[2])
        return e
    drop = lambda n: lambda v: [x for x in v if x[0] != n]
    same = lambda d: d
    R = A + "Resources/"
    more = lambda s: lambda d: d + s
    def plist(**k):
        return lambda d: plistlib.dumps(dict(plistlib.loads(d), **k))
    os.environ["USER"] = "madeupme"                        # (whoever runs this)
    def names(v):
        put_in("README.txt", more(b"madeupme and MadeUpOther, @ElChibo, 5 @ 6.00"))(v)
    change(good, p("names.zip"), names)
    ok, out = run(mr.check_mac, p("names.zip"), p("win.zip"), None, None, None, ["madeupother"])
    say(ok, "GOOD: the same names, but not as folders, and an @ that is no address", out)
    ok, out = run(mr.check_mac, good, p("win.zip"), None, None, None, ["madeupother"])
    say(ok, "GOOD: again with --user", out)
    bad = [
        ("a log", add(R + "logs/mvp27.log"), "never: "), ("saves", add(R + "memcards/BASLUS-21582/save"), "never: "), ("settings", add(R + "mvp07.ini"), "never: "), ("a disc image", add(R + "game/game.iso"), "never: "),
        ("a file of the disc", add(R + "mods/espn/DATA.BIG"), "never: "), (".DS_Store", add(A + ".DS_Store"), "never: "), (".DS_Store beside the app", add(".DS_Store"), "never: "), ("__MACOSX", add("__MACOSX/._README.txt"), "never: "),
        ("windowtest.txt", add(R + "windowtest.txt"), "never: "), ("windowtest.txt beside the program", add(A + "MacOS/windowtest.txt"), "never: "), ("an unknown text", add(R + "notes.txt"), "doesn't belong"), ("an unknown folder", add(R + "new/", b"", 0o40755), "doesn't belong"),
        ("the Windows program", add(R + "MVP27.exe", b"MZ"), "doesn't belong"), ("a second program", add(A + "MacOS/helper", MACHO, 0o100755), "doesn't belong"), ("the headers of SDL", add(FW + "Versions/A/Headers/SDL.h"), "doesn't belong"),
        ("a fourth link", add(FW + "Headers", b"Versions/Current/Headers", 0o120755), "doesn't belong"), ("a link that leads elsewhere", put_in(FW + "Versions/Current", lambda d: b"/tmp"), "has to be a link"),
        ("a link that is a file", put_in(FW + "SDL2", same, 0o100644), "has to be a link"), ("a link in place of a file", put_in(R + "CREDITS.txt", same, 0o120755), "a link, or no plain file"),
        ("a missing file of the release", drop(R + "mods/espn/sub/a.txt"), "missing: "), ("no README", drop("README.txt"), "missing: "), ("no signature", drop(A + "_CodeSignature/CodeResources"), "missing: "), ("a link is missing", drop(FW + "Resources"), "missing: "),
        ("one byte changed in the pack", put_in(R + "mods/mvp27.pack", lambda d: d[:-1] + b"!"), "not the same as"), ("a changed text", put_in(R + "CONTROLS.txt", more(b".")), "not the same as"), ("an icon changed after signing", put_in(R + "MVP27.icns", more(b".")), "when the app was signed"),
        ("a Mac user's folder in the program", put_in(A + "MacOS/MVP27", more(MAC_HOME + b"build")), "a Mac user's folder"), ("a Windows user's folder in the program", put_in(A + "MacOS/MVP27", more(PC_HOME + b"x")), "a Windows user's folder"),
        ("a folder in SDL that isn't its makers'", put_in(FW + "Versions/A/SDL2", more(MAC_HOME)), "a Mac user's folder"), ("a private word in the program", put_in(A + "MacOS/MVP27", more(b"SecretName")), "a private word"),
        ("a folder of the PC in the program", put_in(A + "MacOS/MVP27", more(b"D:/MVP07-recomp/x.cpp")), "a folder of the build computer"), ("a scratchpad folder in the program", put_in(A + "MacOS/MVP27", more(b"/tmp/scratchpad/x.cpp")), "a folder of the build computer"),
        ("this user's folder name in a path", put_in(A + "MacOS/MVP27", more(b"/Volumes/Disk/madeupme/src/x.cpp")), "a user's folder"), ("the other computer's user in a path", put_in("README.txt", more(b"D:\\MadeUpOther\\src")), "a user's folder"),
        ("an e-mail address in the program", put_in(A + "MacOS/MVP27", more(b"\0someone.else@example.com\0")), "an e-mail address"), ("an e-mail address in Info.plist", put_in(A + "Info.plist", plist(CFBundleName="a.b@example.org")), "an e-mail address"),
        ("SDL's harmless address in another file", put_in(A + "MacOS/MVP27", more(b"Sam Lantinga <slouken@libsdl.org>")), "an e-mail address"), ("another address in SDL's license", put_in(FW + "Versions/A/Resources/License.txt", more(b" me@example.com")), "an e-mail address"),
        ("a private word in the README", put_in("README.txt", more(b"secretname")), "a private word"), ("a private word in Info.plist", put_in(A + "Info.plist", plist(CFBundleName="secretname")), "a private word"),
        ("a program that can't be started", put_in(A + "MacOS/MVP27", same, 0o100644), "can't be started"), ("a program for Intel", put_in(A + "MacOS/MVP27", lambda d: d[:4] + struct.pack("<I", 0x01000007) + d[8:]), "not a program for Apple chips"),
        ("a program that isn't signed", put_in(A + "MacOS/MVP27", lambda d: d.replace(struct.pack("<II", 0x1D, 16), struct.pack("<II", 0x1B, 16))), "is not signed"), ("a README of another version", put_in("README.txt", lambda d: d.replace(VERSION.encode(), b"0.1")), "is for version"),
        ("a README that isn't filled in", put_in("README.txt", more(b"@SPECS@")), "to be filled in"), ("another identifier", put_in(A + "Info.plist", plist(CFBundleIdentifier="x.y")), "CFBundleIdentifier"), ("a damaged Info.plist", put_in(A + "Info.plist", lambda d: b"no"), "can't be read"),
        ("the same name twice", add(R + "credits.TXT"), "twice: "),
    ]
    for what, e, why in bad:
        change(good, p("bad.zip"), e)
        ok, out = run(mr.check_mac, p("bad.zip"), p("win.zip"), None, None, p("words.txt"), ["madeupother"])
        say(not ok and any(l.startswith("NO:") and why in l for l in out.splitlines()), "BAD: " + what, out)
    windows(p("win2.zip"), **{"mods/espn/x.log": b"x"})
    ok, out = run(mr.check_mac, good, p("win2.zip"))
    say(not ok and "itself was refused" in out, "BAD: a Windows release that is refused itself", out)
    for a, code in ((["--check", good, "--windows", p("win.zip")], 0), (["--check", good, "--windows", p("win.zip"), "--user", "someone"], 0), (["--check", good], 2), (["--check", p("win.zip")], 0)):
        sys.argv = ["make_release.py"] + a
        with contextlib.redirect_stderr(io.StringIO()):
            try:
                run(mr.main); got = None
            except SystemExit as e:
                got = e.code
        say(got == code, "as a command: %s -> %d" % (" ".join(os.path.basename(x) for x in a), code), str(got))
    print("version %s: %d bad zips tried. %s" % (VERSION, len(bad) + 1, "ALL OK" if not failed else "%d FAILED" % failed))
    make_mac.shutil.rmtree(t, ignore_errors=True)
    return 1 if failed else 0


if __name__ == "__main__":
    wrong = 0
    for VERSION, h in (("0.5", "0.5"), ("0.25-beta.9", "0.25 Beta 9")):      # without and with "beta"
        wrong += main(h)
    sys.exit(1 if wrong else 0)
