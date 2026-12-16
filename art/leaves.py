#!/usr/bin/env python3
"""Mint leaf variations for the Start button: shapes x styles x shades.
Writes art/leaves.txt (all grids, semantic chars) and art/leaves-sheet.png.

Semantic chars: O outline, d dark rim, D dark body, L light body, l light rim,
v vein, s stem.  Each shade maps them to NVDI 6x6x6 cube colours."""
import math, os
from PIL import Image, ImageDraw

def cube(r, g, b): return (r * 51, g * 51, b * 51)

SHADES = {   # name: O d D L l v s   (all from the NVDI cube)
    '1 fresh':  dict(O=cube(0,1,0), d=cube(0,2,1), D=cube(1,3,1), L=cube(2,4,1), l=cube(3,5,2), v=cube(4,5,3), s=cube(0,2,0)),
    '2 deep':   dict(O=cube(0,1,0), d=cube(0,1,0), D=cube(0,2,1), L=cube(1,3,1), l=cube(2,4,2), v=cube(3,4,3), s=cube(0,1,0)),
    '3 teal':   dict(O=cube(0,1,1), d=cube(0,2,1), D=cube(1,3,2), L=cube(2,4,3), l=cube(3,5,4), v=cube(4,5,4), s=cube(0,2,1)),
    '4 lime':   dict(O=cube(1,2,0), d=cube(1,3,0), D=cube(2,3,0), L=cube(3,4,0), l=cube(4,5,1), v=cube(5,5,3), s=cube(1,2,0)),
}

def width(shape, t, W):
    if t < 0 or t > 1: return -1
    if shape == 'almond': return W * math.sin(math.pi * t) ** 0.8
    if shape == 'drop':   return W * math.sin(math.pi * t ** 0.8) ** 0.6 * (1.1 - 0.35 * t)
    if shape == 'round':  return W * math.sin(math.pi * t) ** 0.45 * (1 - 0.2 * t)
    if shape == 'slim':   return W * 0.75 * math.sin(math.pi * t) ** 0.9
    raise ValueError(shape)

def leaf(shape='almond', style='split', upright=False, teeth=0, W=4.8, size=16):
    if upright: x0, y0, x1, y1 = 8.0, 14.6, 8.0, 0.6
    else:       x0, y0, x1, y1 = 2.2, 13.8, 14.4, 1.6
    L = math.hypot(x1 - x0, y1 - y0); ux, uy = (x1 - x0) / L, (y1 - y0) / L; nx, ny = -uy, ux
    def tw(px, py):
        dx, dy = px - x0, py - y0
        return (dx * ux + dy * uy) / L, dx * nx + dy * ny
    def half(t):
        h = width(shape, t, W)
        if h > 0 and teeth and 0.2 < t < 0.92:
            ph = ((t - 0.2) / 0.72 * teeth) % 1.0
            h += 0.9 * (1 - ph) - 0.4
        return h
    g = [['.'] * size for _ in range(size)]
    for y in range(size):
        for x in range(size):
            t, d = tw(x + 0.5, y + 0.5); h = half(t)
            if h <= 0 or abs(d) > h: continue
            rim = abs(d) > h - 1.0
            if style == 'split':
                if abs(d) < 0.5: c = 'v'
                elif d > 0: c = 'l' if rim else 'L'
                else: c = 'd' if rim else 'D'
            else:   # veined: one tone, dark rim on the shadow side, veins
                c = 'd' if (rim and d < 0) else ('l' if rim else 'L')
                if abs(d) < 0.5: c = 'v'
                # side veins: lines leaving the main vein towards the tip
                for tv in (0.3, 0.52, 0.74):
                    for sgn in (1, -1):
                        if 0.6 < abs(d) < h - 0.9:
                            tt = tv + abs(d) * 0.75 / L
                            if abs(t - tt) * L < 0.5 and (d > 0) == (sgn > 0):
                                c = 'v'
            g[y][x] = c
    out = [r[:] for r in g]
    for y in range(size):
        for x in range(size):
            if g[y][x] != '.': continue
            if any(0 <= x + a < size and 0 <= y + b < size and g[y + b][x + a] != '.'
                   for a, b in ((1, 0), (-1, 0), (0, 1), (0, -1))):
                out[y][x] = 'O'
    # stem
    if upright:
        for y in range(size - 1, -1, -1):
            if out[y][7] == '.' and out[y][8] == '.': out[y][8] = 's'
            else: break
    else:
        for (x, y) in ((1, 14), (0, 15)):
            if out[y][x] == '.': out[y][x] = 's'
    return [''.join(r) for r in out]

def sprig():
    """two leaves on one stem (a mint sprig), hand drawn"""
    return [
        "................",
        "..........OOO...",
        ".........OlLdO..",
        "........OlLLDdO.",
        "..OOO...OlLvDdO.",
        ".OlLdO..OLvDDdO.",
        "OlLLDdO.OvDDdO..",
        "OLLvDDdOOvDdO...",
        "OLvDDDdOvDdO....",
        ".OvDDdOvOOO.....",
        "..OddOv.........",
        "...OOsv.........",
        ".....s..........",
        ".....s..........",
        "....s...........",
        "................",
    ]

VARIANTS = [
    ('A almond split',       dict(shape='almond', style='split')),
    ('B almond veined',      dict(shape='almond', style='veined')),
    ('C serrated split',     dict(shape='almond', style='split', teeth=4, W=4.4)),
    ('D drop upright',       dict(shape='drop', style='split', upright=True, teeth=3, W=5.6)),
    ('E round veined',       dict(shape='round', style='veined', W=5.0)),
    ('F round upright',      dict(shape='round', style='veined', upright=True, W=5.8)),
    ('G slim split',         dict(shape='slim', style='split', W=5.0)),
    ('H sprig',              None),
]

def grids():
    return [(n, sprig() if kw is None else leaf(**kw)) for n, kw in VARIANTS]

START = [".####.......................", "##.....##...............##..",
         "###...####..####..##.#.####.", ".###...##......##.####..##..",
         "..###..##...#####.##....##..", "...##..##..##..##.##....##..",
         "...##..##..##.###.##....##..", "####....##..##.##.##.....##."]

def start_button(grid, shade):
    """1:1 raised GoMac Start button, 54x20, with the leaf at (3,2)."""
    W, H = 54, 20
    im = Image.new('RGB', (W + 4, H + 4), (0xcc,) * 3)
    px = im.load(); ox, oy = 2, 2
    for x in range(W):
        for y in range(H): px[ox + x, oy + y] = (0xcc,) * 3
    for x in range(W - 1): px[ox + x, oy] = (255,) * 3
    for y in range(H - 1): px[ox, oy + y] = (255,) * 3
    for x in range(1, W - 2): px[ox + x, oy + 1] = (0xee,) * 3
    for y in range(1, H - 2): px[ox + 1, oy + y] = (0xee,) * 3
    for x in range(1, W - 1): px[ox + x, oy + H - 2] = (0x77,) * 3
    for y in range(1, H - 1): px[ox + W - 2, oy + y] = (0x77,) * 3
    for x in range(W): px[ox + x, oy + H - 1] = (0, 0, 0)
    for y in range(H): px[ox + W - 1, oy + y] = (0, 0, 0)
    for y, r in enumerate(grid):
        for x, c in enumerate(r):
            if c != '.': px[ox + 3 + x, oy + 2 + y] = shade[c]
    for y, r in enumerate(START):
        for x, c in enumerate(r):
            if c == '#': px[ox + 21 + x, oy + 5 + y] = (0, 0, 0)
    return im

def sheet(out):
    gs = grids(); S = 6; cw = 16 * S + 130; ch = 16 * S + 40
    shades = list(SHADES.items())
    im = Image.new('RGB', (170 + len(shades) * cw, 30 + len(gs) * ch), (0xcc,) * 3)
    dr = ImageDraw.Draw(im)
    for j, (sn, _) in enumerate(shades):
        dr.text((170 + j * cw, 8), sn, fill=(0, 0, 0))
    for i, (name, g) in enumerate(gs):
        y0 = 30 + i * ch
        dr.text((8, y0 + 40), name, fill=(0, 0, 0))
        for j, (sn, pal) in enumerate(shades):
            x0 = 170 + j * cw
            for y, r in enumerate(g):
                for x, c in enumerate(r):
                    if c != '.':
                        im.paste(pal[c], (x0 + x * S, y0 + y * S, x0 + (x + 1) * S, y0 + (y + 1) * S))
            b = start_button(g, pal)
            im.paste(b.resize((b.width * 2, b.height * 2), Image.NEAREST), (x0 + 16 * S + 6, y0 + 8))
            im.paste(b, (x0 + 16 * S + 6, y0 + 8 + b.height * 2 + 4))
    im.save(out)

if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, 'leaves.txt'), 'w', newline='\n') as f:
        for n, g in grids():
            f.write(f'@ {n}\n' + '\n'.join(g) + '\n\n')
    sheet(os.path.join(here, 'leaves-sheet.png'))
    print('ok')
