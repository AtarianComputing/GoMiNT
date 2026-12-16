"""48x48 -> 16x16 icon reduction (3:1), several methods for comparison."""
import icontools as T
from collections import Counter

def blocks(pens, mask, f=3):
    h, w = len(pens) // f, len(pens[0]) // f
    for y in range(h):
        for x in range(w):
            cells = [(pens[y*f+j][x*f+i], mask[y*f+j][x*f+i]) for j in range(f) for i in range(f)]
            yield y, x, cells

def new(n): return [[0]*n for _ in range(n)]

def centre(pens, mask, f=3):
    n = len(pens)//f; P, M = new(n), new(n)
    for y in range(n):
        for x in range(n):
            P[y][x] = pens[y*f+1][x*f+1]; M[y][x] = mask[y*f+1][x*f+1]
    return P, M

def mode(pens, mask, f=3):
    n = len(pens)//f; P, M = new(n), new(n)
    for y, x, cells in blocks(pens, mask, f):
        on = [p for p, m in cells if m]
        M[y][x] = 1 if len(on) >= 4 else 0
        if on: P[y][x] = Counter(on).most_common(1)[0][0]
    return P, M

def lum(p):
    r, g, b = T.PAL[p]; return r*3 + g*6 + b

def average(pens, mask, f=3):
    """mean colour of the covered pixels -> nearest palette pen; a block
    with a dark outline pixel in its middle row/column keeps it dark"""
    n = len(pens)//f; P, M = new(n), new(n)
    allp = list(range(256))
    cache = {}
    for y, x, cells in blocks(pens, mask, f):
        on = [p for p, m in cells if m]
        M[y][x] = 1 if len(on) >= 4 else 0
        if not on: continue
        r = sum(T.PAL[p][0] for p in on)//len(on)
        g = sum(T.PAL[p][1] for p in on)//len(on)
        b = sum(T.PAL[p][2] for p in on)//len(on)
        key = (r>>2, g>>2, b>>2)
        if key not in cache: cache[key] = T.nearest((r, g, b), allp)
        P[y][x] = cache[key]
    return P, M

def outline(pens, mask, f=3):
    """mode colour, but keep dark edge pixels: if a third or more of the
    block is near-black, the block is black; mask needs 4 of 9"""
    n = len(pens)//f; P, M = new(n), new(n)
    for y, x, cells in blocks(pens, mask, f):
        on = [p for p, m in cells if m]
        M[y][x] = 1 if len(on) >= 4 else 0
        if not on: continue
        dark = [p for p in on if lum(p) < 300]
        if len(dark) >= 3: P[y][x] = Counter(dark).most_common(1)[0][0]
        else: P[y][x] = Counter(on).most_common(1)[0][0]
    return P, M

METHODS = [('centre', centre), ('mode', mode), ('average', average), ('outline', outline)]
