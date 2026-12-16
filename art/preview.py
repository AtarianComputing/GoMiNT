# Render GoMiNT pixel art (char grids) as enlarged PNGs for review.
import sys
from PIL import Image
PAL = {'.':None,'O':(0x00,0x33,0x00),'d':(0x00,0x66,0x33),'D':(0x33,0x99,0x33),
       'L':(0x66,0xcc,0x33),'l':(0x99,0xff,0x66),'v':(0xcc,0xff,0x99),'#':(0,0,0),
       'w':(255,255,255),'s':(0x99,0x66,0x33)}
def render(rows, scale=12, bg=(0xcc,0xcc,0xcc)):
    h=len(rows); w=len(rows[0])
    im=Image.new('RGB',(w*scale,h*scale),bg)
    for y,r in enumerate(rows):
        for x,c in enumerate(r):
            col=PAL.get(c)
            if col: im.paste(col,(x*scale,y*scale,(x+1)*scale,(y+1)*scale))
    return im
if __name__=='__main__':
    grids=[]; cur=[]
    for line in open(sys.argv[1]):
        line=line.rstrip('\n')
        if not line.strip():
            if cur: grids.append(cur); cur=[]
        else: cur.append(line.split()[0])
    if cur: grids.append(cur)
    ims=[render(g) for g in grids]
    W=sum(i.width for i in ims)+20*(len(ims)+1); H=max(i.height for i in ims)+40
    out=Image.new('RGB',(W,H),(0xcc,0xcc,0xcc)); x=20
    for i in ims: out.paste(i,(x,20)); x+=i.width+20
    # 1:1 strip under it
    out.save(sys.argv[2])
