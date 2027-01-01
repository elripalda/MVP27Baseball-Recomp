#!/usr/bin/env python3
"""The controller buttons as outlines:  python3 tools/make_icons.py  -> runtime/src/icons.inc  (icons: Zacksly, CC BY 3.0; PlayStation and Xbox in the same order)"""
import io, os, re, sys, numpy as np, cv2, cairosvg
from PIL import Image
H = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, H + '/espn'); import pad
def xread(n): return re.sub(r' id="[^"]*"| data-name="[^"]*"', '', open(os.path.join(pad.X, n + '.svg')).read())
def xdpad(arms):
    """the cross with some of its arms solid, the line around it as in the set"""
    N = {'u': 'dpad_up', 'd': 'dpad_down', 'l': 'dpad_left', 'r': 'dpad_right'}; line = re.search(r'<path class="cls-2" d="([^"]+)"', xread('dpad_up')).group(1)
    return '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512">%s<path d="%s" fill="none" stroke="#fff" stroke-width="20" stroke-miterlimit="10"/></svg>' % (''.join('<path d="%s" fill="#fff"/>' % re.search(r'<path class="cls-1" d="([^"]+)"', xread(N[a])).group(1) for a in arms), line)
R, Q = pad.read, xread; ST = [('%sstick_%s' % (s, d), '%s_stick_%s' % (w, n)) for s, w in (('r', 'right'), ('l', 'left')) for d, n in (('u', 'up'), ('d', 'down'), ('l', 'left'), ('r', 'right'))]
SETS = [(n, R(p) if isinstance(p, str) else pad.dpad(p[0]), Q(p) if isinstance(p, str) else xdpad(p[0])) for n, p in
        [('cross', 'cross'), ('circle', 'circle'), ('square', 'square'), ('triangle', 'triangle'), ('l1', 'l1'), ('r1', 'r1'), ('dpad_lr', ('lr',)), ('dpad_ud', ('ud',)), ('options', 'options'), ('create', 'create'), ('l2', 'l2'), ('r2', 'r2'), ('l3', 'l3'), ('r3', 'r3'),
         ('up', ('u',)), ('down', ('d',)), ('left', ('l',)), ('right', ('r',)), ('lstick', 'left_stick'), ('rstick', 'right_stick')]]
SETS += [(n, R(p), R(p)) for n, p in ST] + [('dpad', R('dpad'), Q('dpad'))]              # (a stick pushed one way looks the same in both sets)
def outlines(s):
    a = np.asarray(Image.open(io.BytesIO(cairosvg.svg2png(bytestring=s.encode(), output_width=2048))).convert('RGBA'))[..., 3]
    ys, xs = np.where(a > 127); a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]; k = 1000 / a.shape[0]
    cs, _ = cv2.findContours(cv2.copyMakeBorder((a > 127).astype(np.uint8), 1, 1, 1, 1, cv2.BORDER_CONSTANT), cv2.RETR_CCOMP, cv2.CHAIN_APPROX_NONE)
    return a.shape[1] * k, [(cv2.approxPolyDP(c, .9, True)[:, 0] - .5) * k for c in cs if len(c) > 20]
with open(H + '/../runtime/src/icons.inc', 'w') as f:
    f.write('// Made by tools/make_icons.py. "PS5 Button Icons and Controls" and "Xbox Series Button Icons and Controls" by Zacksly (CC BY 3.0, zacksly.itch.io) as outlines, each 1000 high:\n// width, number of outlines, then for each: points, x y ...\n')
    f.write('#ifndef IC_NAMES\n#define IC_NAMES\nenum { %s, IC_COUNT };\n#endif\n#ifdef IC_DATA\n' % ', '.join('IC_' + n.upper() for n, _, _ in SETS)); t = 0
    for name, j in (('kIcons', 1), ('kIconsX', 2)):
        f.write('static const short %s[] = {\n' % name)
        for q in SETS: w, ps = outlines(q[j]); t += sum(len(p) for p in ps); f.write('  %d, %d, %s,\n' % (round(w), len(ps), ', '.join('%d, %s' % (len(p), ', '.join('%d' % round(v) for v in p.ravel())) for p in ps)))
        f.write('};\n')
    f.write('#endif\n')
print(len(SETS), 'icons,', t, 'points')
