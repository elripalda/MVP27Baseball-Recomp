#!/usr/bin/env python3
"""The Mac program (Apple chips, macOS 11 or newer), built on a PC with Zig.

    python build_mac.py ZIG.EXE SOURCE_TREE SDL2_HEADERS SDL2_DYLIB OUT_DIR [JOBS]

SOURCE_TREE has runtime/ and generated/ (ee_recomp.py, mod_native.py with the programs of the mod, mvp07 --vu1-gen). The options are those of CMakeLists.txt.
An object that is newer than its source is kept; after a change in a header or an .inc delete OUT_DIR/o. Everything else: MAC_BUILD.txt.
"""
import glob, os, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor
zig, src, inc, dylib, out = [os.path.abspath(a) for a in sys.argv[1:6]]; jobs = int(sys.argv[6]) if len(sys.argv) > 6 else 16
TARGET = ["-target", "aarch64-macos.11.0", "-mcpu=apple_m1"]
ARM = ["-ffp-contract=off", "-fsigned-char", "-fno-sanitize=undefined", "-w", "-g0"]          # the numbers come out as on a PC
T = "runtime/third_party/"; A = T + "rl-achievements/"
os.chdir(src); g = lambda p: sorted(f.replace("\\", "/") for f in glob.glob(p))
CXX = ["-std=c++17", "-fno-strict-aliasing", "-fwrapv", "-DMVP_SDL", "-DMVP_VU1_BLOCKS", "-Iruntime/include", "-Igenerated", "-I" + inc, "-I" + T + "libchdr/include", "-I" + A + "include", "-I" + T + "libchdr/deps/miniz-3.1.2", "-I" + T + "libchdr/deps/zstd-1.6.0"]
CHD = ["-O2", "-I" + T + "libchdr/include", "-I" + T + "libchdr/deps/miniz-3.1.2", "-I" + T + "libchdr/deps/zstd-1.6.0"]
ACH = ["-O2", "-DRC_DISABLE_LUA", "-I" + A + "include", "-I" + A + "third_party/rcheevos/include", "-I" + A + "third_party/rcheevos/src", "-I" + A + "third_party/cjson"]
work = [("cc", T + "libchdr/chdr_all.c", CHD)]
work += [("cc", f, ACH) for f in [A + "src/rl_achievements.c", A + "src/rl_ra.c", A + "third_party/cjson/cJSON.c"] + g(A + "third_party/rcheevos/src/runtime/*.c") + g(A + "third_party/rcheevos/src/util/*.c")]
for f in g("generated/*.cpp"): work.append(("c++", f, CXX + (["-O2", "-fstrict-aliasing"] if "vu1_blocks_" in f else ["-O1"])))
work += [("c++", f, CXX + ["-O2"]) for f in g("runtime/src/*.cpp")]
os.makedirs(out + "/o", exist_ok=True); objs = []; t0 = time.time()
def one(w):
    how, f, flags = w; o = out + "/o/" + f.replace("/", "_") + ".o"
    if os.path.exists(o) and os.path.getmtime(o) > os.path.getmtime(f): return o, ""
    r = subprocess.run([zig, how] + TARGET + ARM + flags + ["-c", f, "-o", o], capture_output=True, text=True)
    return o, "" if r.returncode == 0 else "%s\n%s" % (f, r.stderr[-1800:])
with ThreadPoolExecutor(jobs) as ex: done = list(ex.map(one, work))
bad = [e for o, e in done if e]; print("%d files, %d failed, %.0f s" % (len(done), len(bad), time.time() - t0), flush=True)
if bad: print("\n".join(bad[:6])); sys.exit(1)
with open(out + "/link.txt", "w") as f: f.write("\n".join('"%s"' % o.replace("\\", "/") for o, e in done))
cmd = [zig, "c++"] + TARGET + ["@" + out + "/link.txt", dylib, "-Wl,-rpath,@executable_path/../Frameworks", "-Wl,-headerpad,0x4000", "-s", "-o", out + "/MVP27"]
r = subprocess.run(cmd, capture_output=True, text=True); print(r.stderr[-3000:]); print("linked" if r.returncode == 0 else "NOT LINKED", "%.0f s" % (time.time() - t0)); sys.exit(r.returncode)
