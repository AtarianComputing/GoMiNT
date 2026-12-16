#!/usr/bin/env python3
"""Bitmap versions of Inter (SIL OFL 1.1, (c) The Inter Project Authors,
see art/inter-src/LICENSE.txt) for GoMiNT's bar, menus and panels.

FreeType renders each glyph hinted and 1-bit (no anti-aliasing: GoMiNT
draws text as pixel runs), then FIXES below may patch single glyphs.

  python3 art/inter.py proof                 weights x sizes sheet
  python3 art/inter.py header WEIGHT N S     ../gomint_font.h, normal N px, small S px
"""
import os, sys
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, 'inter-src')

# Atari ST character set codes -> Unicode
ATARI = {0x80: 'Ç', 0x81: 'ü', 0x82: 'é', 0x83: 'â', 0x84: 'ä', 0x85: 'à', 0x86: 'å',
         0x87: 'ç', 0x88: 'ê', 0x89: 'ë', 0x8A: 'è', 0x8B: 'ï', 0x8C: 'î', 0x8D: 'ì',
         0x8E: 'Ä', 0x8F: 'Å', 0x90: 'É', 0x91: 'æ', 0x92: 'Æ', 0x93: 'ô', 0x94: 'ö',
         0x95: 'ò', 0x96: 'û', 0x97: 'ù', 0x98: 'ÿ', 0x99: 'Ö', 0x9A: 'Ü', 0x9E: 'ß',
         0xA0: 'á', 0xA1: 'í', 0xA2: 'ó', 0xA3: 'ú', 0xA4: 'ñ', 0xA5: 'Ñ',
         0xB2: 'Ø', 0xB3: 'ø'}

def codes():
    return [(c, chr(c)) for c in range(32, 127)] + sorted(ATARI.items())

class BitFont:
    def __init__(self, weight, px):
        self.f = ImageFont.truetype(os.path.join(SRC, 'Inter-%s.ttf' % weight), px)
        asc, desc = self.f.getmetrics()
        self.asc, self.h = asc, asc + desc
        self.px, self.weight = px, weight
        # cap height and x-height from the inked rows of H and x
        self.cap = self.ink_rows('H'); self.xh = self.ink_rows('x')

    def raster(self, ch):
        adv = int(round(self.f.getlength(ch)))
        W = adv + self.px                       # room for overhang
        im = Image.new('1', (W + self.px, self.h), 0)
        d = ImageDraw.Draw(im); d.fontmode = '1'
        d.text((self.px // 2, 0), ch, font=self.f, fill=1)
        px = im.load()
        cols = [x for x in range(im.width) if any(px[x, y] for y in range(self.h))]
        left = self.px // 2
        if cols:
            left = min(left, cols[0]); right = max(left + adv, cols[-1] + 1)
        else:
            right = left + adv
        rows = [''.join('#' if px[x, y] else '.' for x in range(left, right)) for y in range(self.h)]
        return rows, adv, (self.px // 2) - left   # rows, advance, ink offset

    def ink_rows(self, ch):
        rows, _, _ = self.raster(ch)
        return sum(1 for r in rows if '#' in r)

    def cell(self, ch):
        rows, adv, off = self.raster(ch)
        w = max(len(rows[0]), adv)
        # simple model: draw the ink at x - off, advance by adv
        return [r.ljust(w, '.') for r in rows], adv, off

def text_img(font, s, color=(0, 0, 0), bg=(0xcc, 0xcc, 0xcc)):
    widths = sum(font.cell(c)[1] for c in s)
    im = Image.new('RGB', (widths + 4, font.h), bg); px = im.load()
    x = 0
    for c in s:
        rows, adv, off = font.cell(c)
        for y, r in enumerate(rows):
            for i, ch in enumerate(r):
                if ch == '#' and 0 <= x + i - off < im.width: px[x + i - off, y] = color
        x += adv
    return im

SAMPLES = ["GoMiNT  Start  DEMO  TeraDesk  Control Panels  Shut Down...",
           "The quick brown fox jumps over the lazy dog. 0123456789",
           "Load: 37%  Used: 2624 KB of 77 MB  3:24 PM  Größe Menü Français"]

def proof(path):
    rows = []
    for px in (11, 9):
        for weight in ('Regular', 'Medium', 'SemiBold'):
            f = BitFont(weight, px)
            label = 'Inter %s %d px  (caps %d, x-height %d, line %d)' % (weight, px, f.cap, f.xh, f.h)
            rows.append((label, [text_img(f, s) for s in SAMPLES]))
    ref = BitFont('Medium', 11)
    W = max(im.width for _, ims in rows for im in ims) + 20
    H = sum(14 + sum(im.height + 3 for im in ims) + 8 for _, ims in rows)
    sheet = Image.new('RGB', (W, H), (0xcc, 0xcc, 0xcc)); d = ImageDraw.Draw(sheet)
    y = 4
    for label, ims in rows:
        d.text((10, y), label, fill=(0x33, 0x66, 0xcc)); y += 14
        for im in ims: sheet.paste(im, (10, y)); y += im.height + 3
        y += 8
    sheet.resize((W * 2, H * 2), Image.NEAREST).save(path)
    sheet.save(path.replace('.png', '-1x.png'))

def font_block(L, name, f):
    """one font: rows packed MSB-left, 16 bits per row"""
    adv, off, idx, rows = [0] * 256, [0] * 256, [255] * 256, []
    for code, ch in codes():
        r, a, o = f.cell(ch)
        assert len(r[0]) <= 16, (ch, len(r[0]))
        idx[code] = len(rows) // f.h
        adv[code], off[code] = a, o
        for row in r:
            v = 0
            for i, c in enumerate(row):
                if c == '#': v |= 0x8000 >> i
            rows.append(v)
    assert len(rows) // f.h < 255
    def arr(ctype, nm, vals, fmt):
        L.append('static const %s %s_%s[256] = {' % (ctype, name, nm))  # noqa
        for i in range(0, 256, 16):
            L.append('    ' + ', '.join(fmt % v for v in vals[i:i + 16]) + ',')
        L.append('};')
    L.append('/* Inter %s %d px: line %d, ascent %d, caps %d, x-height %d */'
             % (f.weight, f.px, f.h, f.asc, f.cap, f.xh))
    arr('unsigned char', 'adv', adv, '%2d')
    arr('unsigned char', 'off', off, '%d')
    arr('unsigned char', 'idx', idx, '%3d')
    L.append('static const unsigned short %s_rows[][%d] = {' % (name, f.h))
    for g in range(len(rows) // f.h):
        L.append('    { ' + ', '.join('0x%04X' % v for v in rows[g * f.h:(g + 1) * f.h]) + ' },')
    L.append('};')
    L.append('static const BMFONT %s = { %d, %d, %d, %s_adv, %s_off, %s_idx, %s_rows[0] };'
             % (name, f.h, f.asc, f.cap, name, name, name, name))
    L.append('')
    return len(rows) * 2 + 3 * 256

def write_header(path, weight, n, sm):
    L = ['/* Generated by art/inter.py - do not edit.',
         ' *',
         ' * Bitmap renderings of Inter, Copyright (c) 2016 The Inter Project',
         ' * Authors (https://github.com/rsms/inter), licensed under the SIL Open',
         ' * Font License, Version 1.1 (art/inter-src/LICENSE.txt).  These bitmap',
         ' * fonts are a derivative of Inter and remain under the OFL. */',
         '',
         'typedef struct {',
         '    short h, asc, cap;                  /* line height, baseline row, cap height */',
         '    const unsigned char *adv, *off, *idx; /* advance, ink offset, glyph index */',
         '    const unsigned short *rows;         /* h words per glyph, bit 15 = left */',
         '} BMFONT;', '']
    size = font_block(L, 'font_normal', BitFont(weight, n))
    size += font_block(L, 'font_small', BitFont(weight, sm))
    open(path, 'w', encoding='latin-1', newline='\n').write('\n'.join(L))
    print('wrote', path, size, 'bytes of font data')

if __name__ == '__main__':
    if sys.argv[1:2] == ['header']:
        w = sys.argv[2] if len(sys.argv) > 2 else 'Regular'
        n = int(sys.argv[3]) if len(sys.argv) > 3 else 11
        sm = int(sys.argv[4]) if len(sys.argv) > 4 else 9
        write_header(os.path.join(HERE, '..', 'gomint_font.h'), w, n, sm)
    if sys.argv[1:2] == ['proof']:
        proof(os.path.join(HERE, 'inter-proof.png')); print('ok')
