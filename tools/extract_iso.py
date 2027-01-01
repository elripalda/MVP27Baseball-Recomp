"""Takes the game's program out of your own MVP 07 NCAA Baseball disc image (USA, SLUS-21582), for tools/recomp/ee_recomp.py.
Usage: python3 tools/extract_iso.py "MVP 07 NCAA Baseball (USA).iso" [folder]
Writes SLUS_215.82 and SYSTEM.CNF into the folder (game, which git ignores). A .chd first needs chdman extractdvd."""
import struct, sys, os, hashlib
F = open(sys.argv[1], 'rb')
def rd(lba, n): F.seek(lba*2048); return F.read(n)
pvd = rd(16, 2048); assert pvd[1:6] == b'CD001', 'not an ISO9660 image'
entries = []
def walk(lba, size, path):
    data = rd(lba, size); i = 0
    while i < len(data):
        l = data[i]
        if l == 0: i = ((i//2048)+1)*2048; continue
        r = data[i:i+l]
        elba = struct.unpack('<I', r[2:6])[0]; esz = struct.unpack('<I', r[10:14])[0]
        name = r[33:33+r[32]]
        if name not in (b'\x00', b'\x01'):
            p = path + '/' + name.decode(errors='replace').split(';')[0]
            if r[25] & 2: walk(elba, esz, p)
            else: entries.append((p, elba, esz))
        i += l
root = pvd[156:190]
walk(struct.unpack('<I', root[2:6])[0], struct.unpack('<I', root[10:14])[0], '')
OUT = sys.argv[2] if len(sys.argv) > 2 else 'game'; os.makedirs(OUT, exist_ok=True); done = 0
for p, l, s in entries:
    if p in ('/SYSTEM.CNF', '/SLUS_215.82'):
        b = rd(l, s); open(OUT + p, 'wb').write(b); done += p == '/SLUS_215.82'
        print(p, s, 'bytes  sha1', hashlib.sha1(b).hexdigest())
if not done: sys.exit('This is not the USA disc of MVP 07 NCAA Baseball: it has no SLUS_215.82.')
