#!/usr/bin/env python3
"""Broad 45-degree mint leaf in the style the user picked: tip top-right,
dark outline, diagonal midrib with side veins (right half: horizontal, left
half: upward), light upper-left half, darker lower-right half, short stem.
Own drawing.  Writes art/leaf2.txt + art/leaf2-sheet.png.

Laid out on the 45-degree grid: a = x - y runs along the midrib (base -9 at
(3,12), tip +13 at (14,1)), c = x + y - 15 runs across it (0 = midrib,
negative = upper-left).  A pixel is leaf when |c| <= W[a].

Chars: O outline  l highlight  L light half  D dark half  d shadow rim
       V midrib   v side vein (light half)  w side vein (dark half)  s stem"""
import os, sys
from PIL import Image, ImageDraw
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from leaves import start_button

def cube(r, g, b): return (r * 51, g * 51, b * 51)

SHADES = {
    'fresh, black line': dict(O=(0,0,0),  l=cube(3,5,2), L=cube(2,4,1), D=cube(1,3,1), d=cube(0,2,0), V=(0,0,0),    v=cube(1,3,1), w=cube(0,2,0), s=(0,0,0)),
    'fresh, green line': dict(O=cube(0,1,0), l=cube(3,5,2), L=cube(2,4,1), D=cube(1,3,1), d=cube(0,2,0), V=cube(0,1,0), v=cube(1,3,1), w=cube(0,2,0), s=cube(0,1,0)),
    'sage, green line':  dict(O=cube(1,2,0), l=cube(4,5,3), L=cube(3,4,2), D=cube(2,3,1), d=cube(1,3,1), V=cube(1,2,0), v=cube(2,3,1), w=cube(1,2,0), s=cube(1,2,0)),
    'mint, green line':  dict(O=cube(0,1,0), l=cube(3,5,3), L=cube(2,4,2), D=cube(1,3,2), d=cube(0,2,1), V=cube(0,1,0), v=cube(1,3,2), w=cube(0,2,1), s=cube(0,1,0)),
}

#            a = -9 .. 13
FAT    = [1, 2, 3, 5, 6, 6, 7, 7, 8, 8, 8, 8, 7, 7, 6, 6, 5, 5, 4, 3, 2, 1, 0]
MEDIUM = [1, 2, 3, 4, 5, 5, 6, 6, 6, 7, 7, 6, 6, 6, 5, 5, 4, 4, 3, 3, 2, 1, 0]
LEAFY  = [1, 2, 3, 4, 4, 5, 5, 5, 6, 6, 6, 6, 6, 5, 5, 5, 4, 4, 3, 3, 2, 1, 0]
SLIM   = [1, 2, 3, 3, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 4, 4, 4, 3, 3, 2, 2, 1, 0]

def leaf(W, thick=False, right_veins=(-3, 3), left_veins=(-1, 5), vlen=2):
    def inside(x, y):
        a, c = x - y, x + y - 15
        return -9 <= a <= 13 and abs(c) <= W[a + 9]
    g = [['.'] * 16 for _ in range(16)]
    for y in range(16):
        for x in range(16):
            if not inside(x, y): continue
            a, c = x - y, x + y - 15; w = W[a + 9]
            if c == 0 or (thick and c == 1): ch = 'V'
            elif c > 0: ch = 'd' if c >= w - 1 else 'D'
            else: ch = 'l' if (c <= -(w - 1) and a > -5) else 'L'
            g[y][x] = ch
    # side veins start on the midrib (x, 15 - x), where a = 2x - 15
    for a in right_veins:                     # dark half: run right
        x = (a + 15) // 2; y = 15 - x
        for k in range(1 + thick, 1 + thick + vlen):
            if x + k < 16 and g[y][x + k] == 'D': g[y][x + k] = 'w'
    for a in left_veins:                      # light half: run up
        x = (a + 15) // 2; y = 15 - x
        for k in range(1, 1 + vlen):
            if y - k >= 0 and g[y - k][x] in 'Ll': g[y - k][x] = 'v'
    out = [r[:] for r in g]
    for y in range(16):
        for x in range(16):
            if g[y][x] == '.' and any(0 <= x + p < 16 and 0 <= y + q < 16 and g[y + q][x + p] != '.'
                                      for p, q in ((1, 0), (-1, 0), (0, 1), (0, -1))):
                out[y][x] = 'O'
    for (x, y) in ((2, 13), (2, 14), (1, 15)):
        if out[y][x] == '.': out[y][x] = 's'
    return [''.join(r) for r in out]

VARIANTS = [
    ('A medium, bold rib',  dict(W=MEDIUM, thick=True)),
    ('B leafy, bold rib',   dict(W=LEAFY, thick=True)),
    ('C leafy, thin rib',   dict(W=LEAFY)),
    ('D slim, bold rib',    dict(W=SLIM, thick=True)),
]

if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    gs = [(n, leaf(**kw)) for n, kw in VARIANTS]
    with open(os.path.join(here, 'leaf2.txt'), 'w', newline='\n') as f:
        for n, g in gs: f.write(f'@ {n}\n' + '\n'.join(g) + '\n\n')
    S = 8; cw = 16 * S + 140; ch = 16 * S + 24; shades = list(SHADES.items())
    im = Image.new('RGB', (130 + len(shades) * cw, 30 + len(gs) * ch), (255, 255, 255))
    dr = ImageDraw.Draw(im)
    for j, (sn, _) in enumerate(shades): dr.text((130 + j * cw, 8), sn, fill=(0, 0, 0))
    for i, (n, g) in enumerate(gs):
        y0 = 30 + i * ch; dr.text((8, y0 + 50), n, fill=(0, 0, 0))
        for j, (sn, pal) in enumerate(shades):
            x0 = 130 + j * cw
            for y, r in enumerate(g):
                for x, c in enumerate(r):
                    if c != '.': im.paste(pal[c], (x0 + x * S, y0 + y * S, x0 + (x + 1) * S, y0 + (y + 1) * S))
            b = start_button(g, pal)
            im.paste(b.resize((b.width * 2, b.height * 2), Image.NEAREST), (x0 + 16 * S + 6, y0 + 10))
            im.paste(b, (x0 + 16 * S + 6, y0 + 14 + b.height * 2))
    im.save(os.path.join(here, 'leaf2-sheet.png')); print('ok')
