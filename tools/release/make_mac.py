#!/usr/bin/env python3
"""MVP 27 College Baseball.app out of the Windows release and the Mac program, and the zip that players download.

    python3 tools/release/make_mac.py WINDOWS_RELEASE.zip MAC_PROGRAM SDL2.framework MVP27.icns OUT_DIR [BUILD]      (or PICTURE.jpg, with Pillow installed)
    then, on a Mac, sign it (the two commands are printed)
    python3 tools/release/make_mac.py --zip OUT_DIR THE.zip
    python3 tools/release/make_release.py --check THE.zip --windows WINDOWS_RELEASE.zip [--words private.txt]

Everything that isn't a program is the same as in the Windows release and goes into Contents/Resources. README.txt (texts/README-Mac.txt) lies beside the .app.
Python 3.8 or newer, nothing else needed.
"""
import os, plistlib, re, shutil, stat, subprocess, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SKIP = {"MVP27.exe", "SDL2.dll", "README.txt"}
APP = "MVP 27 College Baseball.app"
ZIP_TIME = (2027, 1, 1, 12, 0, 0)


def icon(picture, out):
    """a finished .icns as it is, or the logo on a white tile with the corners of a Mac icon"""
    if picture.lower().endswith(".icns"):
        with open(picture, "rb") as f:
            if f.read(4) != b"icns":
                sys.exit("not a Mac icon: " + picture)
        shutil.copyfile(picture, out)
        return
    from PIL import Image, ImageDraw
    k, n, t = 4, 1024, 824
    mask = Image.new("L", (n * k, n * k), 0)
    a = (n - t) // 2 * k
    ImageDraw.Draw(mask).rounded_rectangle((a, a, n * k - a, n * k - a), 185 * k, fill=255)
    mask = mask.resize((n, n), Image.LANCZOS)
    im = Image.new("RGB", (n, n), (255, 255, 255))
    im.paste(Image.open(picture).convert("RGB").resize((t, t), Image.LANCZOS), ((n - t) // 2, (n - t) // 2))
    im = im.convert("RGBA")
    im.putalpha(mask)
    im.save(out, format="ICNS", sizes=[(s, s) for s in (16, 32, 64, 128, 256, 512, 1024)])


def plain(version):
    """0.25 Beta 2 and 0.25-beta.2 are the same"""
    return re.sub(r"[^a-z0-9]+", ".", version.lower()).strip(".")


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


def make_zip(out, name):
    """README.txt and the signed .app, with its links and rights. Not with the Finder or ditto: they may add files of their own"""
    app = os.path.join(out, APP)
    if os.path.exists(name):
        sys.exit("there is one already: " + name)
    if not os.path.isfile(os.path.join(app, "Contents", "_CodeSignature", "CodeResources")):
        sys.exit("the app is not signed yet: " + app)
    if sys.platform == "darwin" and subprocess.run(["codesign", "--verify", "--deep", "--strict", "--verbose=2", app]).returncode:
        sys.exit("the signature doesn't hold: " + app)
    files = [os.path.join(out, "README.txt")]
    for d, ds, fs in os.walk(app):
        files += [os.path.join(d, f) for f in fs] + [os.path.join(d, f) for f in ds if os.path.islink(os.path.join(d, f))]
    with zipfile.ZipFile(name + ".part", "w", allowZip64=False) as z:
        for p in sorted(files):
            i = zipfile.ZipInfo(os.path.relpath(p, out).replace(os.sep, "/"), ZIP_TIME)
            i.create_system = 3
            if os.path.islink(p):
                i.external_attr = (stat.S_IFLNK | 0o755) << 16
                z.writestr(i, os.readlink(p).replace(os.sep, "/"))
                continue
            program = i.filename.endswith(("/Contents/MacOS/MVP27", "/SDL2.framework/Versions/A/SDL2"))
            i.external_attr = (stat.S_IFREG | (0o755 if program else 0o644)) << 16
            i.compress_type = zipfile.ZIP_STORED if p.endswith((".png", ".jpg", ".mpg", "mvp27.pack")) else zipfile.ZIP_DEFLATED
            i.file_size = os.path.getsize(p)
            with open(p, "rb") as s, z.open(i, "w") as f:
                shutil.copyfileobj(s, f, 1 << 20)
    os.replace(name + ".part", name)
    print(name)


def main():
    if len(sys.argv) == 4 and sys.argv[1] == "--zip":
        return make_zip(sys.argv[2], sys.argv[3])
    if len(sys.argv) not in (6, 7):
        sys.exit(__doc__)
    win, prog, sdl, picture, out = sys.argv[1:6]
    build = sys.argv[6] if len(sys.argv) > 6 else "1"
    version = re.search(r'MVP_VERSION "([^"]+)"', open(os.path.join(HERE, "..", "..", "runtime", "include", "version.h"), encoding="utf-8").read()).group(1)
    with open_release(win) as z:
        m = re.search(r"^Version (.+?)\s*$", z.read("README.txt").decode("utf-8-sig"), re.M)
    if not m or plain(m.group(1)) != plain(version):
        sys.exit("the Windows release is version %s, this source is %s" % (m.group(1) if m else "?", version))
    app = os.path.join(out, APP)
    shutil.rmtree(app, ignore_errors=True)
    c = os.path.join(app, "Contents")
    for d in ("MacOS", "Frameworks", "Resources"):
        os.makedirs(os.path.join(c, d))
    shutil.copy(prog, os.path.join(c, "MacOS", "MVP27"))
    os.chmod(os.path.join(c, "MacOS", "MVP27"), 0o755)
    shutil.copytree(sdl, os.path.join(c, "Frameworks", "SDL2.framework"), symlinks=True)
    shutil.rmtree(os.path.join(c, "Frameworks", "SDL2.framework", "Versions", "A", "Headers"), ignore_errors=True)
    h = os.path.join(c, "Frameworks", "SDL2.framework", "Headers")
    if os.path.lexists(h):
        os.remove(h)
    with open_release(win) as z:
        for i in z.infolist():
            if i.is_dir() or i.filename in SKIP:
                continue
            p = os.path.join(c, "Resources", i.filename)
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with z.open(i) as s, open(p, "wb") as f:
                shutil.copyfileobj(s, f, 1 << 20)
    icon(picture, os.path.join(c, "Resources", "MVP27.icns"))
    number = re.match(r"[\d.]+", version).group(0)
    with open(os.path.join(c, "Info.plist"), "wb") as f:
        plistlib.dump({
            "CFBundleName": "MVP 27", "CFBundleDisplayName": "MVP 27 College Baseball", "CFBundleIdentifier": "dev.ripalda.mvp27", "CFBundleExecutable": "MVP27", "CFBundleIconFile": "MVP27",
            "CFBundlePackageType": "APPL", "CFBundleInfoDictionaryVersion": "6.0", "CFBundleShortVersionString": number, "CFBundleVersion": build, "LSMinimumSystemVersion": "11.0",
            "LSApplicationCategoryType": "public.app-category.sports-games", "NSHighResolutionCapable": True, "NSSupportsAutomaticGraphicsSwitching": False, "GCSupportsGameMode": True,
            "LSSupportsGameMode": True, "NSHumanReadableCopyright": "MVP 07 NCAA Baseball (c) 2007 Electronic Arts Inc. A fan project, not made or endorsed by EA.",
        }, f)
    with open(os.path.join(c, "PkgInfo"), "w") as f:
        f.write("APPL????")
    with open(os.path.join(HERE, "texts", "README-Mac.txt"), encoding="utf-8") as f:
        readme = f.read().replace("@VERSION@", m.group(1))
    with open(os.path.join(out, "README.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write(readme)
    print(app)
    print('Now, on a Mac:\n  xattr -cr "%s"\n  codesign --force --sign - "%s/Contents/Frameworks/SDL2.framework"\n  codesign --force --sign - "%s"\nthen make_mac.py --zip' % (app, app, app))


if __name__ == "__main__":
    main()
