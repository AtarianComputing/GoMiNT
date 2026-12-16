#!/usr/bin/env python3
"""Read GEM/GDOS bitmap fonts (.FNT) and render a proof sheet.

  python3 art/gemfnt.py out.png FILE.FNT [FILE.FNT ...]

Header (88 bytes): id, point, name[32], first_ade, last_ade, top, ascent,
half, descent, bottom, max_char_width, max_cell_width, left_offset,
right_offset, thicken, ul_size, lighten, skew, flags, hor_table (long),
off_table (long), dat_table (long), form_width, form_height, next (long).
PC (Intel) fonts are little-endian; flags bit 2 marks Motorola order."""
import struct, sys
from PIL import Image, ImageDraw

class GemFont:
    def __init__(self, path):
        d = open(path, 'rb').read()
        for e in ('<', '>'):
            h = struct.unpack(e + 'hh32s16h3l2hl', d[:88])
            first, last, fw, fh = h[3], h[4], h[-3], h[-2]
            if 0 <= first <= last <= 255 and 0 < fw < 4096 and 0 < fh < 256:
                break
        else:
            raise ValueError('not a GEM font: ' + path)
        self.e = e
        (self.id, self.point, name, self.first, self.last, self.top, self.ascent,
         self.half, self.descent, self.bottom, self.maxw, self.maxcell, lo, ro,
         thick, ul, lighten, skew, self.flags, hor, off, dat, self.fw, self.fh,
         nxt) = h
        self.name = name.split(b'\0')[0].decode('latin-1').strip()
        n = self.last - self.first + 2
        self.offs = struct.unpack(e + '%dH' % n, d[off:off + 2 * n])
        self.data = d[dat:dat + self.fw * self.fh]
        self.mono = len(set(self.offs[i + 1] - self.offs[i] for i in range(n - 1))) == 1
        self.path = path

    def width(self, c):
        if not self.first <= c <= self.last: c = ord('?')
        i = c - self.first
        return self.offs[i + 1] - self.offs[i]

    def rows(self, c):
        if not self.first <= c <= self.last: c = ord('?')
        i = c - self.first
        x0, w = self.offs[i], self.offs[i + 1] - self.offs[i]
        out = []
        for y in range(self.fh):
            line = self.data[y * self.fw:(y + 1) * self.fw]
            out.append(''.join('#' if line[(x0 + k) >> 3] & (0x80 >> ((x0 + k) & 7)) else '.'
                               for k in range(w)))
        return out

    def render(self, s, ink=(0, 0, 0), bg=(0xcc, 0xcc, 0xcc)):
        b = s.encode('latin-1', 'replace')
        W = sum(self.width(c) for c in b) + 2
        im = Image.new('RGB', (W, self.fh), bg); px = im.load(); x = 0
        for c in b:
            for y, r in enumerate(self.rows(c)):
                for k, ch in enumerate(r):
                    if ch == '#': px[x + k, y] = ink
            x += self.width(c)
        return im

SAMPLES = ['GoMiNT  Start  DEMO  TeraDesk  Control Panels  Shut Down...',
           'The quick brown fox jumps over the lazy dog. 0123456789',
           'Load: 37%  Used: 2624 KB of 77 MB  3:24 PM']

if __name__ == '__main__':
    fonts = [GemFont(p) for p in sys.argv[2:]]
    blocks = []
    for f in fonts:
        label = '%s  %d pt  id %d  %s  height %d, ascent %d (top %d), chars %d-%d  [%s]' % (
            f.name, f.point, f.id, 'mono' if f.mono else 'proportional', f.fh, f.ascent,
            f.top, f.first, f.last, f.path.split('\\')[-1].split('/')[-1])
        blocks.append((label, [f.render(s) for s in SAMPLES]))
        print(label)
    W = max(max(i.width for i in ims) for _, ims in blocks) + 20
    W = max(W, 620)
    H = sum(14 + sum(i.height + 3 for i in ims) + 8 for _, ims in blocks)
    sheet = Image.new('RGB', (W, H), (0xcc, 0xcc, 0xcc)); d = ImageDraw.Draw(sheet); y = 4
    for label, ims in blocks:
        d.text((10, y), label, fill=(0x33, 0x66, 0xcc)); y += 14
        for i in ims: sheet.paste(i, (10, y)); y += i.height + 3
        y += 8
    sheet.resize((W * 2, H * 2), Image.NEAREST).save(sys.argv[1])
