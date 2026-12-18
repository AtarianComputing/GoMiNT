# SPDX-License-Identifier: GPL-3.0-or-later
"""Icon helpers: decode RSC colour icons to VDI pens, render proof sheets.

Colour icon data holds hardware colour register numbers, not VDI pens.
The standard tables (TOS/NVDI) say which register each pen uses:
  16 colours: pen 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15
              reg 0 15 1 2 4 6 3 5 7 8 9 10 12 14 11 13
  256 colours: the same for pens 0..15 except pen 1 -> reg 255,
               pens 16..254 -> the same register, pen 255 -> reg 15
"""
import os
from PIL import Image, ImageDraw
import rsc

HERE = os.path.dirname(os.path.abspath(__file__))

PEN2REG16 = [0, 15, 1, 2, 4, 6, 3, 5, 7, 8, 9, 10, 12, 14, 11, 13]
REG2PEN16 = [PEN2REG16.index(r) for r in range(16)]
PEN2REG256 = PEN2REG16[:] + list(range(16, 256))
PEN2REG256[1] = 255
PEN2REG256[255] = 15
REG2PEN256 = [0] * 256
for p, r in enumerate(PEN2REG256):
    REG2PEN256[r] = p
REG2PEN4 = [0, 2, 3, 1]          # 4 colours: white red green black


def load_palette():
    pal = {}
    for line in open(os.path.join(HERE, 'nvdi-pal.txt')):
        f = line.split()
        if f[0] == 'planes':
            continue
        p, r, g, b = map(int, f)
        pal[p] = tuple(round(v * 255 / 1000) for v in (r, g, b))
    return [pal[i] for i in range(256)]


PAL = load_palette()


def nearest(rgb, pens):
    r, g, b = rgb
    return min(pens, key=lambda p: (PAL[p][0] - r) ** 2 * 3 + (PAL[p][1] - g) ** 2 * 4 + (PAL[p][2] - b) ** 2 * 2)


def decode(ic, planes=None):
    """-> (pens[h][w] as 256-colour VDI pens, mask[h][w]) using the best
    colour version (or the one asked for)"""
    w, h = ic['w'], ic['h']
    have = sorted(ic['colour'])
    if planes is None:
        planes = have[-1] if have else 1
    if planes == 1:
        d, m = ic['mono']
        db, mb = rsc.bits(d, w, h), rsc.bits(m, w, h)
        return [[1 if db[y][x] else 0 for x in range(w)] for y in range(h)], mb
    d, m, _, _ = ic['colour'][planes]
    regs = rsc.plane_pixels(d, w, h, planes)
    mb = rsc.bits(m, w, h)
    table = REG2PEN256 if planes == 8 else REG2PEN16 if planes == 4 else REG2PEN4
    return [[table[regs[y][x]] for x in range(w)] for y in range(h)], mb


def to_image(pens, mask, scale=1, bg=(0xcc, 0xcc, 0xcc)):
    h, w = len(pens), len(pens[0])
    im = Image.new('RGB', (w, h), bg)
    px = im.load()
    for y in range(h):
        for x in range(w):
            if mask[y][x]:
                px[x, y] = PAL[pens[y][x]]
    if scale > 1:
        im = im.resize((w * scale, h * scale), Image.NEAREST)
    return im


def sheet(items, out, scale=3, cols=10, cell=None, bg=(0xcc, 0xcc, 0xcc)):
    """items: [(label, [(pens, mask), ...])] - several versions side by side"""
    if not items:
        return
    nv = max(len(v) for _, v in items)
    iw = max(len(p[0]) for _, v in items for p, _ in v) * scale
    ih = max(len(p) for _, v in items for p, _ in v) * scale
    cw = cell or max(nv * (iw + 4) + 4, 84)
    chh = ih + 18
    rows = (len(items) + cols - 1) // cols
    im = Image.new('RGB', (cols * cw, rows * chh), (0xee, 0xee, 0xee))
    dr = ImageDraw.Draw(im)
    for i, (label, vers) in enumerate(items):
        x0, y0 = (i % cols) * cw, (i // cols) * chh
        for k, (p, m) in enumerate(vers):
            im.paste(to_image(p, m, scale, bg), (x0 + 4 + k * (iw + 4), y0 + 2))
        dr.text((x0 + 4, y0 + ih + 4), label[:14], fill=(0, 0, 0))
    im.save(out)
