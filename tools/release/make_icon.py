# The program's icon (runtime/win/mvp27.ico) out of the owner's square picture of the logo (black on white): whole at 64 pixels and more; the words MVP and 27, cut out of the same picture, one above the other at the
# small sizes, where the whole logo can't be read.
#   python3 tools/release/make_icon.py picture.jpg runtime/win/mvp27.ico [preview.png]
import sys, numpy as np
from PIL import Image
src=Image.open(sys.argv[1]).convert('L'); W,H=src.size; a=255-np.array(src).astype(float); ink=a>128
ys=np.where(ink.any(1))[0]; xs=np.where(ink.any(0))[0]; print('logo', xs[0], xs[-1], ys[0], ys[-1])
gap=[y for y in range(ys[0],ys[-1]) if not ink[y].any()]; bottom=gap[0] if gap else ys[0]+int((ys[-1]-ys[0])*.74); top=a[ys[0]:bottom]; print('upper line', ys[0], bottom)
b=[]; s=None
for x,c in enumerate(list((top>128).any(0))+[False]):
    if c and s is None: s=x
    if not c and s is not None: b.append((s,x)); s=None
print(b)
assert len(b)==5
def cut(i,j): return Image.fromarray(np.clip(top[:,b[i][0]:b[j][1]],0,255).astype(np.uint8))
mvp, n27 = cut(0,2), cut(3,4); S=1024
def tile():
    im=Image.new('RGB',(S,S),(255,255,255)); w=int(S*.88); h=round(w*mvp.height/mvp.width); g=int(S*.05); h2=int(S*.90)-h-g; w2=round(h2*n27.width/n27.height); y=(S-(h+g+h2))//2
    im.paste((0,0,0),((S-w)//2,y),mvp.resize((w,h),Image.LANCZOS)); im.paste((0,0,0),((S-w2)//2,y+h+g),n27.resize((w2,h2),Image.LANCZOS)); return im
whole=Image.open(sys.argv[1]).convert('RGB'); small=tile(); sizes=[256,128,96,64,48,40,32,24,20,16]; ims=[(whole if n>=64 else small).resize((n,n),Image.LANCZOS).convert('RGBA') for n in sizes]
ims[0].save(sys.argv[2],format='ICO',sizes=[(n,n) for n in sizes],append_images=ims[1:])
if len(sys.argv)>3:
    p=Image.new('RGB',(900,276),(60,60,66)); x=10
    for i in ims: p.paste(i,(x,10)); x+=i.width+14
    p.save(sys.argv[3])
