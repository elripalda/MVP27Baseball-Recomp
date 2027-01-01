#!/usr/bin/env python3
"""The lettering of the launcher and the overlay menu as outlines:  python3 tools/make_ui_font.py [fonts folder]  -> runtime/src/ui_font.h
Barlow Condensed (Jeremy Tribby) JetBrains Mono (JetBrains), Graduate (Eduardo Tunni) and Poppins (Indian Type Foundry), all SIL Open Font License: the fonts of the game's own menus. The runtime
draws every letter from its outline at exactly the size it is shown (ui.cpp), so it is sharp at any resolution. Needs fontTools + brotli and
the "fontsource" packages of the two fonts, unpacked."""
import sys, os, numpy as np
from fontTools.ttLib import TTFont
from fontTools.pens.recordingPen import DecomposingRecordingPen
R = sys.argv[1] if len(sys.argv) > 1 else '/tmp/fonts/x'; OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'runtime', 'src', 'ui_font.h')
FACES = [('Regular', 'barlow-condensed', '500-normal'), ('Bold', 'barlow-condensed', '700-normal'), ('Display', 'barlow-condensed', '800-italic'), ('Semi', 'barlow-condensed', '600-normal'),
         ('Heavy', 'barlow-condensed', '800-normal'), ('Mono', 'jetbrains-mono', '600-normal'), ('College', 'graduate', '400-normal'), ('Label', 'poppins', '800-normal')]
BOLD = {'College': (52, .8)}                                               # so many units thicker all round, and how much of that the letters move apart (as in tools/espn/broadcast.py)
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'espn'))
from broadcast import grow
CODES = list(range(0x20, 0x7f)) + list(range(0xa1, 0x100)) + [0x2013, 0x2014, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2026, 0x2122, 0x2039, 0x203a, 0x20ac]
TOL = .5                                                                   # flattening: half a thousandth of the letter's size
def flat(rec, k):
    """the outline as polygons"""
    out, cur = [], None
    def curve(p0, p1, p2, p3=None):
        import math
        d = max(math.hypot(p0[0] - 2 * p1[0] + p2[0], p0[1] - 2 * p1[1] + p2[1]), math.hypot(p1[0] - 2 * p2[0] + p3[0], p1[1] - 2 * p2[1] + p3[1]) if p3 else 0) * k
        n = max(1, math.ceil(math.sqrt(d * (.75 if p3 else .25) / TOL)))
        for i in range(1, n + 1):
            t = i / n; u = 1 - t
            cur.append(tuple((u * u * a + 2 * u * t * b + t * t * c) if p3 is None else (u ** 3 * a + 3 * u * u * t * b + 3 * u * t * t * c + t ** 3 * d_) for a, b, c, d_ in zip(p0, p1, p2, p3 or p2)))
    for op, a in rec:
        if op == 'moveTo': cur = [a[0]]
        elif op == 'lineTo': cur.append(a[0])
        elif op == 'qCurveTo':
            pts = list(a)
            if pts[-1] is None: pts = pts[:-1]; cur = [((pts[-1][0] + pts[0][0]) / 2, (pts[-1][1] + pts[0][1]) / 2)]; pts.append(cur[0])
            p0 = cur[-1]
            for i in range(len(pts) - 1):
                c = pts[i]; e = pts[i + 1] if i == len(pts) - 2 else ((c[0] + pts[i + 1][0]) / 2, (c[1] + pts[i + 1][1]) / 2); curve(p0, c, e); p0 = e
        elif op == 'curveTo': curve(cur[-1], *a)
        elif op in ('closePath', 'endPath'):
            q = []
            for x, y in cur:
                v = (round(x * k), round(-y * k))
                if not q or q[-1] != v: q.append(v)
            if len(q) > 1 and q[0] == q[-1]: q.pop()
            if len(q) > 2: out.append(q)
    return out
def kerning(f, cmap, k):
    """pairs of the plain letters that stand closer or wider than usual"""
    if 'GPOS' not in f: return []
    g = f['GPOS'].table; look = [i for r in g.FeatureList.FeatureRecord if r.FeatureTag == 'kern' for i in r.Feature.LookupListIndex]; name = {cmap[c]: c for c in range(0x21, 0x7f) if c in cmap}; got = {}
    for i in sorted(set(look)):
        for st in g.LookupList.Lookup[i].SubTable:
            if st.LookupType == 9: st = st.ExtSubTable
            if st.LookupType != 2: continue
            seen = {}
            for n1 in st.Coverage.glyphs:
                if n1 not in name: continue
                if st.Format == 1:
                    for r in st.PairSet[st.Coverage.glyphs.index(n1)].PairValueRecord:
                        if r.SecondGlyph in name: seen[name[n1], name[r.SecondGlyph]] = r.Value1.XAdvance if r.Value1 and hasattr(r.Value1, 'XAdvance') else 0
                else:
                    row = st.Class1Record[st.ClassDef1.classDefs.get(n1, 0)].Class2Record
                    for n2, c2 in name.items():
                        v = row[st.ClassDef2.classDefs.get(n2, 0)].Value1; v = getattr(v, 'XAdvance', 0) if v else 0
                        if v: seen[name[n1], c2] = v
            for p, v in seen.items(): got.setdefault(p, v)
    return sorted((a << 8 | b, round(v * k)) for (a, b), v in got.items() if round(v * k))
with open(OUT, 'w') as o:
    o.write('// Made by tools/make_ui_font.py: Barlow Condensed, JetBrains Mono, Graduate and Poppins (all SIL Open Font License) as outlines, 1000 units to the em, y down from\n// the baseline. Per letter: code, advance, number of outlines, then for each: points, x y ...   Do not edit.\n#pragma once\n')
    for name, d, w in FACES:
        f = TTFont('%s/%s/files/%s-latin-%s.woff2' % (R, d, d, w)); cm = f.getBestCmap(); gs = f.getGlyphSet(); k = 1000 / f['head'].unitsPerEm; v = []; n = 0; have = []
        for c in CODES:
            if c not in cm: continue
            pen = DecomposingRecordingPen(gs); gs[cm[c]].draw(pen); ps = flat(pen.value, k); n += 1; have.append(c); add = 0
            if name in BOLD: add = BOLD[name][0] * BOLD[name][1]; ps = [[(round(x + add / 2), round(y)) for x, y in q] for q in grow([np.array(q, float) for q in ps], BOLD[name][0])] if ps else ps
            v += [c, round(gs[cm[c]].width * k + add), len(ps)] + [x for p in ps for x in [len(p)] + [z for q in p for z in q]]
        kern = kerning(f, cm, k); cap = f['OS/2'].sCapHeight * k
        o.write('static const int kCap%s = %d, kGlyphs%s = %d, kKern%s_N = %d;\nstatic const short kFont%s[] = {\n' % (name, round(cap), name, n, name, len(kern), name))
        for i in range(0, len(v), 40): o.write(','.join(map(str, v[i:i + 40])) + ',\n')
        o.write('};\nstatic const short kKern%s[] = {\n' % name); kv = [x for p in kern for x in p] or [0, 0]
        for i in range(0, len(kv), 40): o.write(','.join(map(str, kv[i:i + 40])) + ',\n')
        o.write('};\n'); print(name, n, 'letters', len(v), 'numbers', len(kern), 'pairs', 'cap', cap, 'missing', [hex(c) for c in CODES if c not in have])
