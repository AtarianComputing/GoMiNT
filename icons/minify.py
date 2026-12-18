# SPDX-License-Identifier: GPL-3.0-or-later
"""Clean 16x16 versions of 48x48 colour icons.

A straight 3:1 shrink turns the frame of an icon into a grey smear and its
picture into mush.  Instead:
  app      a program window: a hand-drawn 16x16 window, and the picture
           from inside the big window scaled into it
  file     a document: a hand-drawn page with a folded corner, the same way
  object   anything else: the whole icon scaled down
Scaling is by area: each small pixel covers a part of the big icon; when
enough of that is picture, it takes the picture colour nearest the mean
colour of what it covers, chosen from the colours actually there, so the
result keeps the original's crisp colours.
"""
import icontools as T

# pens: D dark grey 102, K grey 128, B blue, H light blue, L 230, l 242,
# W white, k black
PEN = {'D': 101, 'K': 9, 'B': 32, 'H': 37, 'L': 251, 'l': 250, 'W': 0, 'k': 1}

TEMPLATES = {
    'app': ([
        "................",
        "DDDDDDDDDDDDDDDD",
        "DHHHHHHHHHHHHHHD",
        "DBBBBBBBBBBBBBBD",
        "DDDDDDDDDDDDDDDD",
        "KllllllllllllllK",
        "KllllllllllllllK",
        "KllllllllllllllK",
        "KllllllllllllllK",
        "KllllllllllllllK",
        "KllllllllllllllK",
        "KllllllllllllllK",
        "KllllllllllllllK",
        "KllllllllllllllK",
        "KllllllllllllllK",
        "KKKKKKKKKKKKKKKK",
    ], (2, 6, 12, 9),          # where the picture goes: x, y, w, h
       (5, 17, 38, 27)),       # where it is in the big icon
    'file': ([
        "..KKKKKKKKK.....",
        "..KlllllllKK....",
        "..KlllllllKWK...",
        "..KlllllllKWWK..",
        "..KlllllllKKKKK.",
        "..KllllllllllLK.",
        "..KllllllllllLK.",
        "..KllllllllllLK.",
        "..KllllllllllLK.",
        "..KllllllllllLK.",
        "..KllllllllllLK.",
        "..KllllllllllLK.",
        "..KllllllllllLK.",
        "..KlllllllllLLK.",
        "..KLLLLLLLLLLLK.",
        "..KKKKKKKKKKKKK.",
    ], (4, 5, 9, 9),
       (7, 4, 34, 40)),
}


def lum(p):
    r, g, b = T.PAL[p]
    return r * 3 + g * 6 + b


def is_paper(p):
    """the light greys of window and page backgrounds and their shadows"""
    r, g, b = T.PAL[p]
    return r == g == b and r >= 150


def bbox(pens, mask, rx, ry, rw, rh, pick):
    xs, ys = [], []
    for y in range(ry, ry + rh):
        for x in range(rx, rx + rw):
            if mask[y][x] and pick(pens[y][x]):
                xs.append(x)
                ys.append(y)
    if not xs:
        return None
    return min(xs), min(ys), max(xs) + 1, max(ys) + 1


def scale_into(pens, mask, box, tw, th, pick, need=0.42, upscale=1.0):
    """scale the picked pixels of box (x0, y0, x1, y1) to fit tw x th,
    keeping the aspect; returns (w, h, cells) with None for empty cells"""
    x0, y0, x1, y1 = box
    sw, sh = x1 - x0, y1 - y0
    s = min(tw / sw, th / sh, upscale)
    w, h = max(1, round(sw * s)), max(1, round(sh * s))
    fx, fy = sw / w, sh / h
    out = []
    for j in range(h):
        row = []
        for i in range(w):
            ax, bx = x0 + i * fx, x0 + (i + 1) * fx
            ay, by = y0 + j * fy, y0 + (j + 1) * fy
            tot = cov = 0.0
            acc = [0.0, 0.0, 0.0]
            seen = {}
            for y in range(int(ay), min(int(by + 0.999), y1)):
                wy = min(by, y + 1) - max(ay, y)
                if wy <= 0:
                    continue
                for x in range(int(ax), min(int(bx + 0.999), x1)):
                    wx = min(bx, x + 1) - max(ax, x)
                    if wx <= 0:
                        continue
                    a = wx * wy
                    tot += a
                    p = pens[y][x]
                    if mask[y][x] and pick(p):
                        cov += a
                        r, g, b = T.PAL[p]
                        acc[0] += r * a; acc[1] += g * a; acc[2] += b * a
                        seen[p] = seen.get(p, 0) + a
            if tot and cov / tot >= need:
                mean = [c / cov for c in acc]
                # the colour present nearest the mean; ties to the commoner
                best = min(seen, key=lambda p: (sum((T.PAL[p][k] - mean[k]) ** 2 for k in range(3))
                                                - seen[p] * 40))
                dark = min(seen, key=lum)
                row.append((best, dark))
            else:
                row.append(None)
        out.append(row)
    return w, h, out


# ---- clean-up passes ------------------------------------------------------
def dist(a, b):
    return sum((T.PAL[a][k] - T.PAL[b][k]) ** 2 for k in range(3))


def edges(cells):
    """a cell on the picture's edge takes the darkest colour it covers when
    that is much darker: outlines survive the shrink"""
    h, w = len(cells), len(cells[0])
    out = []
    for y in range(h):
        row = []
        for x in range(w):
            c = cells[y][x]
            if c is None:
                row.append(None)
                continue
            best, dark = c
            rim = any(not (0 <= y + dy < h and 0 <= x + dx < w) or cells[y + dy][x + dx] is None
                      for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)))
            row.append(dark if rim and lum(dark) * 10 < lum(best) * 6 else best)
        out.append(row)
    return out


def posterise(cells, n=5, near=2400):
    """keep the n colours covering the most cells (similar ones merged) and
    move every cell to the nearest of them"""
    cnt = {}
    for row in cells:
        for p in row:
            if p is not None:
                cnt[p] = cnt.get(p, 0) + 1
    keep = []
    for p in sorted(cnt, key=lambda p: -cnt[p]):
        if all(dist(p, q) > near for q in keep):
            keep.append(p)
        if len(keep) == n:
            break
    return [[None if p is None else min(keep, key=lambda q: dist(p, q)) for p in row]
            for row in cells]


def despeckle(cells):
    """a cell unlike all four neighbours, three of which agree, takes their
    colour; a cell with no picture next to it goes"""
    h, w = len(cells), len(cells[0])
    out = [row[:] for row in cells]
    for y in range(h):
        for x in range(w):
            p = cells[y][x]
            if p is None:
                continue
            nb = [cells[y + dy][x + dx] for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1))
                  if 0 <= y + dy < h and 0 <= x + dx < w]
            vals = [q for q in nb if q is not None]
            if not vals:
                out[y][x] = None
            elif p not in vals:
                best = max(set(vals), key=vals.count)
                if vals.count(best) >= 3:
                    out[y][x] = best
    return out


def clean(cells, colours, outline):
    cells = edges(cells) if outline else [[None if c is None else c[0] for c in row] for row in cells]
    if colours:
        cells = posterise(cells, colours)
    return despeckle(cells)


def minify(ic, kind, colours=5, outline=True):
    """a 48x48 G_CICON (from rsc.read) -> 16x16 (pens, mask); colours: how
    many the picture keeps (0: all)"""
    pens, mask = T.decode(ic, 8)
    if kind in TEMPLATES:
        art, (tx, ty, tw, th), (rx, ry, rw, rh) = TEMPLATES[kind]
        P = [[PEN.get(c, 0) for c in row] for row in art]
        M = [[1 if c != '.' else 0 for c in row] for row in art]
        pick = lambda p: not is_paper(p)
        bb = bbox(pens, mask, rx, ry, rw, rh, pick)
        if bb:
            w, h, cells = scale_into(pens, mask, bb, tw, th, pick, upscale=0.5)
            cells = clean(cells, colours, outline)
            ox, oy = tx + (tw - w) // 2, ty + (th - h + 1) // 2
            for j in range(h):
                for i in range(w):
                    if cells[j][i] is not None:
                        P[oy + j][ox + i] = cells[j][i]
        return P, M
    # object: the whole icon
    pick = lambda p: True
    bb = bbox(pens, mask, 0, 0, len(pens[0]), len(pens), pick)
    w, h, cells = scale_into(pens, mask, bb, 16, 16, pick, need=0.5)
    cells = clean(cells, colours + 1 if colours else 0, True)
    P = [[0] * 16 for _ in range(16)]
    M = [[0] * 16 for _ in range(16)]
    ox, oy = (16 - w) // 2, (16 - h + 1) // 2
    for j in range(h):
        for i in range(w):
            if cells[j][i] is not None:
                P[oy + j][ox + i] = cells[j][i]
                M[oy + j][ox + i] = 1
    return P, M
