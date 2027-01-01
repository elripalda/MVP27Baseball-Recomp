#!/usr/bin/env python3
"""The next Mac test zip out of the one before, where only the program is new.

    python pack_mac.py OLD.zip MAC_PROGRAM RCODESIGN.EXE WORK_DIR OUT.zip BUILD

Everything else is taken over as it is, with its links and rights, so its seal (_CodeSignature/CodeResources) still holds; the new program is signed ad hoc
against that seal and the new Info.plist. Where other files change too: make_mac.py and sign the whole .app.
"""
import hashlib, os, plistlib, shutil, subprocess, sys, zipfile
old, prog, rc, work, out = [os.path.abspath(a) for a in sys.argv[1:6]]; build = sys.argv[6]; os.makedirs(work, exist_ok=True)
if os.path.exists(out): sys.exit("there is one already: " + out)
C = "MVP 27 College Baseball.app/Contents/"; P = C + "MacOS/MVP27"; I = C + "Info.plist"; R = C + "_CodeSignature/CodeResources"
a = zipfile.ZipFile(old); info = plistlib.loads(a.read(I)); info["CFBundleVersion"] = build
p = lambda n: os.path.join(work, n)
open(p("Info.plist"), "wb").write(plistlib.dumps(info, sort_keys=False)); open(p("CodeResources"), "wb").write(a.read(R)); shutil.copy(prog, p("MVP27"))
# (names without a folder: rcodesign takes the "C:" of a Windows path for something else, and the seal would be missing)
subprocess.run([rc, "sign", "--binary-identifier", info["CFBundleIdentifier"], "--info-plist-file", "Info.plist", "--code-resources-file", "CodeResources", "MVP27"], check=True, cwd=work)
said = subprocess.run([rc, "print-signature-info", "MVP27"], capture_output=True, text=True, cwd=work).stdout
for n in ("Info.plist", "CodeResources"):
    if hashlib.sha256(open(p(n), "rb").read()).hexdigest() not in said: sys.exit("the signature doesn't hold " + n)
new = {P: open(p("MVP27"), "rb").read(), I: open(p("Info.plist"), "rb").read()}
with zipfile.ZipFile(out + ".part", "w", allowZip64=False) as z:
    for i in a.infolist():
        o = zipfile.ZipInfo(i.filename, (2026, 12, 31, 22, 30, 0) if i.filename in new else i.date_time); o.create_system = 3; o.external_attr = i.external_attr; o.compress_type = i.compress_type
        if i.filename in new: z.writestr(o, new[i.filename], i.compress_type); continue
        o.file_size = i.file_size
        with a.open(i) as s, z.open(o, "w") as d: shutil.copyfileobj(s, d, 1 << 20)
bad = zipfile.ZipFile(out + ".part").testzip()
if bad: sys.exit("damaged: " + bad)
os.rename(out + ".part", out); h = hashlib.sha256()
with open(out, "rb") as f:
    for c in iter(lambda: f.read(1 << 20), b""): h.update(c)
print(out, os.path.getsize(out), h.hexdigest())
