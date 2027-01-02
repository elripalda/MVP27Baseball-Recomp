"""Builds the Android app. Read BUILDING.md first.

    python android/build_android.py native [JOBS]                      compiles SDL2, the runtime and generated/ to libmain.so
    python android/build_android.py pack MVP27-...-Windows-x64.zip     takes the mod, textures and sounds out of a Windows release
    python android/build_android.py apk                                an app signed with a test key that is made here
    python android/build_android.py apk release 0.5                    an unsigned app, for the key of whoever publishes it

In this folder: app/ (ours), and what you put here yourself: ndk/, sdk/, SDL2/. Everything that is built goes into android/out."""
import glob, os, shutil, subprocess, sys, time, zipfile
from concurrent.futures import ThreadPoolExecutor
H = os.path.dirname(os.path.abspath(__file__)).replace("\\", "/"); os.chdir(H)
ROOT = os.path.dirname(H); WIN = os.name == "nt"; EXE = ".exe" if WIN else ""; HOST = {"win32": "windows", "darwin": "darwin"}.get(sys.platform, "linux") + "-x86_64"
API = "29"; PLATFORM = "android-35"; out = H + "/out"; lib = out + "/lib/arm64-v8a"; NDK = H + "/ndk"; TC = NDK + "/toolchains/llvm/prebuilt/" + HOST
CC = TC + "/bin/clang" + EXE; CXX = TC + "/bin/clang++" + EXE; T = "runtime/third_party/"; A = T + "rl-achievements/"
def run(c, **k):
    r = subprocess.run(c, capture_output=True, text=True, errors="replace", **k)
    if r.returncode: print(" ".join(map(str, c))[:600]); print((r.stdout + r.stderr)[-5000:]); sys.exit(1)
    return r.stdout
def native(jobs):
    os.makedirs(lib, exist_ok=True); os.makedirs(out + "/o", exist_ok=True); t0 = time.time()
    if not os.path.exists(lib + "/libSDL2.so"):
        b = out + "/sdl"; run(["cmake", "-G", "Ninja", "-S", H + "/SDL2", "-B", b, "-DCMAKE_TOOLCHAIN_FILE=" + NDK + "/build/cmake/android.toolchain.cmake", "-DANDROID_ABI=arm64-v8a", "-DANDROID_PLATFORM=" + API, "-DCMAKE_BUILD_TYPE=Release", "-DSDL_SHARED=ON", "-DSDL_STATIC=OFF", "-DSDL_TEST=OFF"])
        run(["cmake", "--build", b, "-j", str(jobs)]); shutil.copy(b + "/libSDL2.so", lib); print("SDL2 %.0f s" % (time.time() - t0), flush=True)
    os.chdir(ROOT); g = lambda p: sorted(f.replace("\\", "/") for f in glob.glob(p))
    base = ["--target=aarch64-linux-android" + API, "-fPIC", "-march=armv8-a", "-ffp-contract=off", "-fsigned-char", "-w", "-g0", "-ffunction-sections", "-fdata-sections"]      # the numbers come out as on a PC
    import re; ver = re.search(r'versionName="([^"]+)"', open(H + "/app/AndroidManifest.xml", encoding="utf-8").read()).group(1)
    cx = ['-DMVP_ANDROID_VERSION="%s"' % ver, "-std=c++17", "-fno-strict-aliasing", "-fwrapv", "-DMVP_SDL", "-DMVP_VULKAN", "-DMVP_VU1_BLOCKS", "-Iruntime/include", "-Igenerated", "-I" + H + "/SDL2/include", "-I" + T + "libchdr/include", "-I" + A + "include"]
    chd = ["-O2", "-I" + T + "libchdr/include", "-I" + T + "libchdr/deps/miniz-3.1.2", "-I" + T + "libchdr/deps/zstd-1.6.0"]; cx += chd[1:]
    ach = ["-O2", "-DRC_DISABLE_LUA", "-I" + A + "include", "-I" + A + "third_party/rcheevos/include", "-I" + A + "third_party/rcheevos/src", "-I" + A + "third_party/cjson"]
    work = [(CC, T + "libchdr/chdr_all.c", chd)] + [(CC, f, ach) for f in [A + "src/rl_achievements.c", A + "src/rl_ra.c", A + "third_party/cjson/cJSON.c"] + g(A + "third_party/rcheevos/src/runtime/*.c") + g(A + "third_party/rcheevos/src/util/*.c")]
    work += [(CXX, f, cx + ["-O2"]) for f in g("runtime/src/*.cpp")]                                   # (first: mistakes of the port show at once)
    work += [(CXX, f, cx + (["-O2", "-fstrict-aliasing"] if "vu1_blocks_" in f else ["-O2"])) for f in g("generated/*.cpp")]
    def one(w):
        cc, f, fl = w; o = out + "/o/" + f.replace("/", "_") + ".o"
        if os.path.exists(o) and os.path.getmtime(o) > max(os.path.getmtime(f), os.path.getmtime(H + "/app/AndroidManifest.xml") if f.endswith("/paths.cpp") else 0): return o, ""      # (paths.cpp has the version in it)
        r = subprocess.run([cc] + base + fl + ["-c", f, "-o", o], capture_output=True, text=True, errors="replace"); return o, "" if r.returncode == 0 else f + "\n" + r.stderr[:2500]
    with ThreadPoolExecutor(jobs) as ex: done = list(ex.map(one, work))
    bad = [e for _, e in done if e]; print("%d files, %d failed, %.0f s" % (len(done), len(bad), time.time() - t0), flush=True)
    if bad: print("\n".join(bad)); sys.exit(1)
    with open(out + "/link.txt", "w") as f: f.write("\n".join('"%s"' % o for o, _ in done))
    run([CXX, "--target=aarch64-linux-android" + API, "-shared", "-static-libstdc++", "-Wl,-soname,libmain.so", "-Wl,-z,max-page-size=16384", "-Wl,--gc-sections", "-Wl,--no-undefined", "@" + out + "/link.txt", "-L" + lib, "-lSDL2", "-llog", "-landroid", "-ldl", "-lm", "-o", out + "/libmain.full.so"])
    run([TC + "/bin/llvm-strip" + EXE, "--strip-unneeded", out + "/libmain.full.so", "-o", lib + "/libmain.so"]); print("linked, %.0f s, %d MB" % (time.time() - t0, os.path.getsize(lib + "/libmain.so") >> 20))
def apk():
    BT = sorted(glob.glob(H + "/sdk/build-tools/*"))[-1].replace("\\", "/"); jar = H + "/sdk/platforms/" + PLATFORM + "/android.jar"; cls = out + "/classes"; shutil.rmtree(cls, ignore_errors=True); os.makedirs(cls)
    src = glob.glob(H + "/SDL2/android-project/app/src/main/java/org/libsdl/app/*.java") + glob.glob(H + "/app/java/**/*.java", recursive=True)
    gen = out + "/gen"; raw = out + "/raw.apk"; os.makedirs(gen, exist_ok=True); run([BT + "/aapt2" + EXE, "compile", "--dir", H + "/app/res", "-o", out + "/res.zip"]); run([BT + "/aapt2" + EXE, "link", "-o", raw, out + "/res.zip", "-I", jar, "--manifest", H + "/app/AndroidManifest.xml", "--java", gen]); src += glob.glob(gen + "/**/R.java", recursive=True)
    run(["javac", "-nowarn", "--release", "11", "-classpath", jar, "-d", cls] + src)
    run(["java", "-cp", BT + "/lib/d8.jar", "com.android.tools.r8.D8", "--release", "--min-api", API, "--lib", jar, "--output", out] + glob.glob(cls + "/**/*.class", recursive=True))
    with zipfile.ZipFile(raw, "a", zipfile.ZIP_DEFLATED) as z:
        z.write(out + "/classes.dex", "classes.dex")
        for n in ("libSDL2.so", "libmain.so"): z.write(lib + "/" + n, "lib/arm64-v8a/" + n)
        z.write(out + "/program.zip", "assets/program.zip", zipfile.ZIP_STORED)
    al = out + "/aligned.apk"; end = out + "/MVP27-Android.apk"; run([BT + "/zipalign" + EXE, "-f", "-P", "16", "4", raw, al])
    if "release" in sys.argv:                                                           # nobody's key on it yet
        os.makedirs(H + "/release", exist_ok=True); end = H + "/release/MVP27-College-Baseball-v%s-android-arm64-unsigned.apk" % sys.argv[sys.argv.index("release") + 1]; os.replace(al, end); print(end, os.path.getsize(end) >> 20, "MB"); return
    key = H + "/test.keystore"                                                          # only for tests, made here; the password is the usual one of test keys and protects nothing. Never publish an app with it
    if not os.path.exists(key): run(["keytool", "-genkeypair", "-keystore", key, "-storepass", "android", "-keypass", "android", "-alias", "test", "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000", "-dname", "CN=Android Debug,O=Android,C=US"])
    run(["java", "-jar", BT + "/lib/apksigner.jar", "sign", "--ks", key, "--ks-pass", "pass:android", "--key-pass", "pass:android", "--out", end, al]); print(run(["java", "-jar", BT + "/lib/apksigner.jar", "verify", "--verbose", end])[:400]); print(end, os.path.getsize(end) >> 20, "MB")
def pack(win):
    """what comes with the game, out of a Windows release: everything but the programs. Nothing of the disc is in there, and nothing of it may get in"""
    os.makedirs(out, exist_ok=True); names = []
    with zipfile.ZipFile(win) as z, zipfile.ZipFile(out + "/program.zip", "w", zipfile.ZIP_DEFLATED, compresslevel=6) as o:
        for i in z.infolist():
            p = i.filename.split("/", 1)[-1] if i.filename.startswith("MVP27-") else i.filename; low = p.lower()
            if i.is_dir() or not p or p in ("MVP27.exe", "SDL2.dll", "README.txt"): continue
            if low.startswith(("game/", "memcards/", "music/", "cache/")) or low.endswith((".iso", ".chd", "graphics_programs.bin", ".82", ".mp3", ".flac", ".wav", ".log", ".ini")): sys.exit("this must not be in the app: " + p)
            with z.open(i) as r, o.open(p, "w", force_zip64=True) as w: shutil.copyfileobj(r, w, 1 << 20)
            names.append(p)
    print(len(names), "files,", os.path.getsize(out + "/program.zip") >> 20, "MB")
if sys.argv[1] == "pack": pack(sys.argv[2])
elif sys.argv[1] == "native": native(int(sys.argv[2]) if len(sys.argv) > 2 else 12)
else: apk()
