#!/usr/bin/env python3
"""MVP 27 College Baseball.app out of the Windows release and the Mac program.

    python3 tools/release/make_mac.py WINDOWS_RELEASE.zip MAC_PROGRAM SDL2.framework PICTURE.jpg OUT_DIR [BUILD]

Everything that isn't a program is the same as in the Windows release and goes into Contents/Resources. The .app is not signed here: see texts/MAC.txt.
"""
import io, os, plistlib, re, shutil, sys, zipfile
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
SKIP = {"MVP27.exe", "SDL2.dll", "README.txt"}


def icon(picture, out):
    """the logo on a white tile with the corners of a Mac icon"""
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


def main():
    win, prog, sdl, picture, out = sys.argv[1:6]
    build = sys.argv[6] if len(sys.argv) > 6 else "1"
    version = re.search(r'MVP_VERSION "([^"]+)"', open(os.path.join(HERE, "..", "..", "runtime", "include", "version.h")).read()).group(1)
    app = os.path.join(out, "MVP 27 College Baseball.app")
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
    with zipfile.ZipFile(win) as z:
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
    open(os.path.join(c, "PkgInfo"), "w").write("APPL????")
    print(app)


main()
