# Generate a 16x16 tilted mint leaf as a char grid (see preview.py palette).
import math, sys
def leaf(W=4.6, teeth=4, tooth=0.55, ax=(2.2,13.8), bx=(14.3,1.4), size=16):
    (x0,y0),(x1,y1)=ax,bx
    L=math.hypot(x1-x0,y1-y0); ux,uy=(x1-x0)/L,(y1-y0)/L; nx,ny=-uy,ux
    g=[['.']*size for _ in range(size)]
    inside=lambda x,y: _in(x,y)
    def _in(px,py):
        dx,dy=px-x0,py-y0; t=(dx*ux+dy*uy)/L; d=dx*nx+dy*ny
        if t<0.04 or t>1: return 0
        hw=W*math.sin(math.pi*min(1,t*1.08))**0.75*(1-0.25*t)
        hw+=tooth*max(0,math.sin(t*teeth*2*math.pi))*(0.3<t<0.92)
        return abs(d)<=hw and (1 if d>0 else -1) or 0
    for y in range(size):
        for x in range(size):
            s=_in(x+0.5,y+0.5)
            if s: g[y][x]=('l' if s>0 else 'D')
    # shading: inner light band / darker band
    for y in range(size):
        for x in range(size):
            if g[y][x]=='.': continue
            dx,dy=x+0.5-x0,y+0.5-y0; d=dx*nx+dy*ny
            if abs(d)<0.75: g[y][x]='v'
            elif d>0: g[y][x]='l' if d>2.6 else 'L'
            else: g[y][x]='d' if d<-2.6 else 'D'
    # outline
    out=[r[:] for r in g]
    for y in range(size):
        for x in range(size):
            if g[y][x]!='.': continue
            for ddx,ddy in ((1,0),(-1,0),(0,1),(0,-1)):
                xx,yy=x+ddx,y+ddy
                if 0<=xx<size and 0<=yy<size and g[yy][xx]!='.': out[y][x]='O'; break
    # stem
    for (x,y) in ((1,14),(0,15),(2,13)):
        if out[y][x] in '.O': out[y][x]='O'
    return [''.join(r) for r in out]
if __name__=='__main__':
    for args in ((4.6,4,0.55),(4.2,3,0.7),(5.0,4,0.45)):
        print('\n'.join(leaf(*args))); print()
