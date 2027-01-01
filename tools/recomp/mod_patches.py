#!/usr/bin/env python3
"""
Compiles the busiest functions a mod's game program changes into the port, for a new version of the mod.

The port runs every function a mod changed in the interpreter, from the player's own disc image, so any version works without
this. This is only for speed: the functions in mod_hot.txt get their changed instructions written into patches.txt
(option mod27); at the start the runtime compares them with the player's mod and uses them only where they are exactly
the same (runtime/src/ee_interp.cpp, compiled_in).

For a new version of the mod's disc image:

  1.  python3 tools/recomp/mod_patches.py game/new.iso                 writes patches.txt
  2.  python3 tools/recomp/ee_recomp.py && ninja -C out                rebuilds the few files that changed
  3.  MVP_INTERP_STATS=1 out/mvp07 --play --mod-iso game/new.iso 2> run.log
          play: menus, a game, a few simulated weeks; then end it (kill -TERM)
  4.  python3 tools/recomp/mod_patches.py game/new.iso --log run.log   lists what still takes long in the interpreter
          worth it from about a million instructions: add it to mod_hot.txt and start again at 1.

The log line "mod program: N changed instructions in F functions, C of them compiled in" shows how many matched.
"""
import argparse, bisect, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ee_recomp as R
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.join(HERE, '..', '..')
BEGIN = '# ---- made by mod_patches.py from mod_hot.txt (do not edit) ----\n'

def program(path):
    """the game program: from a disc image, or the file itself"""
    f = open(path, 'rb')
    if f.read(4) == b'\x7fELF': f.seek(0); return f.read()
    f.seek(16 * 2048); v = f.read(2048); assert v[1:6] == b'CD001', path + ' is not a disc image'
    lba, size = struct.unpack_from('<I', v, 158)[0], struct.unpack_from('<I', v, 166)[0]; f.seek(lba * 2048); d = f.read(size); i = 0
    while i < len(d) and d[i]:
        if d[i + 33:i + 33 + d[i + 32]].startswith(b'SLUS_215.82'): f.seek(struct.unpack_from('<I', d, i + 2)[0] * 2048); return f.read(struct.unpack_from('<I', d, i + 10)[0])
        i += d[i]
    sys.exit('no SLUS_215.82 on ' + path)

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('mod', help="the mod's disc image, or its SLUS_215.82"); ap.add_argument('--log', help='output of a run with MVP_INTERP_STATS=1')
    ap.add_argument('--elf', default=os.path.join(ROOT, 'game', 'SLUS_215.82')); a = ap.parse_args()
    elf = R.Elf(a.elf); new = program(a.mod); assert len(new) == len(elf.data), "not a version of the original program"
    funcs, _ = R.discover(elf); starts = [s for s, e in funcs]; end = dict(funcs)
    word = lambda pc: struct.unpack_from('<I', new, elf.off(pc))[0]
    changes = lambda s: [(pc, elf.word(pc), word(pc)) for pc in range(s, end[s], 4) if elf.word(pc) != word(pc)]
    jumps = lambda ch: any(R.branch_info(o, pc) or R.branch_info(n, pc) for pc, o, n in ch)      # (a changed jump can't be a patch)
    hot = {}
    for l in open(os.path.join(HERE, 'mod_hot.txt')):
        m = re.match(r'(0x[0-9a-f]+)\s+#\s*(.*)', l)
        if m: hot[int(m[1], 16)] = m[2]
    if a.log:
        rows = [(int(m[2]), int(m[1], 16), int(m[3])) for m in re.finditer(r'\[interp\] ([0-9a-f]{8}): (\d+) instructions in (\d+) calls', open(a.log, errors='replace').read())]
        for n, f, c in sorted(rows, reverse=True)[:25]:
            ch = changes(f) if f in end else []
            print('%08x %12d instructions %9d calls  %s' % (f, n, c, 'code the game loads itself (not the mod)' if f not in end else '%d changed%s' % (len(ch), ', with jumps: stays interpreted' if jumps(ch) else ' - in mod_hot.txt, but different here' if f in hot else ' - can be added')))
        return
    out = []
    for s, note in hot.items():
        ch = changes(s) if s in end else []
        if not ch: print('%08x is not changed in this version' % s); continue
        if jumps(ch): print('%08x has changed jumps in this version: stays interpreted' % s); continue
        out += ['0x%08x    0x%08x  mod27      # %s\n' % (pc, n, note if pc == ch[0][0] else '...') for pc, o, n in ch]
    p = os.path.join(HERE, 'patches.txt'); t = open(p).read(); t = t[:t.index(BEGIN)] if BEGIN in t else t.rstrip('\n') + '\n'
    open(p, 'w').write(t + BEGIN + ''.join(out)); total = sum(1 for s in starts if s < 0x8542a4 and changes(s))
    print('%d instructions of %d functions written to patches.txt; the mod changes %d functions in all' % (len(out), len({starts[bisect.bisect_right(starts, int(l[:10], 16)) - 1] for l in out}), total))

if __name__ == '__main__': main()
