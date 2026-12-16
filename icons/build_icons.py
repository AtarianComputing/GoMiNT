"""Build GMICONS.RSC: GoMiNT's 16x16 task icons, from the icon collection.

Sources (in src/), best first for a name that appears more than once:
  stic.rsc       16x16 colour minis (MagiC's StIc), used as they are
  winicons.rsc   16x16 minis made for XGEM: the white ring added around
                 each shape for dark backgrounds is removed
  mini.rsc, ashmini.rsc   Jinnee minis
  cicons.rsc     48x48 icons: programs without a mini get one shrunk 3:1
An icon with a 256-colour version beats one without.  Names starting with
a lowercase letter + capital (xCOPS, qCAB...) are spare copies: skipped.

Each icon is written with a 256-colour, a 16-colour and a mono version.
    python build_icons.py [--method mode|average|outline|centre]
writes GMICONS.RSC and proof/gmicons.png.
"""
import re
import struct
import sys
import icontools as T
import rsc
import shrink

HAND = ['stic', 'winicons', 'mini', 'ashmini']
EXTRA_CICONS = ['TERADESK', 'TREEVIEW', 'TASKBAR', 'KOBOLD', 'DIGGER', 'GFA BASIC',
                'MINT', 'CNTRL PANEL', 'TXT EDITOR', 'CORRECT', 'RAVEN', 'EMU MAC APP']
SPARE = re.compile(r'^[a-z][A-Z0-9_]')


def pad16(pens, mask):
    """centre a 16 x h icon in 16 x 16"""
    h = len(pens)
    if h >= 16:
        return pens[:16], mask[:16]
    top = (16 - h) // 2
    blank = [0] * 16
    return ([blank[:] for _ in range(top)] + pens + [blank[:] for _ in range(16 - h - top)],
            [blank[:] for _ in range(top)] + mask + [blank[:] for _ in range(16 - h - top)])


def strip_ring(pens, mask):
    """remove white pixels that touch the outside (one ring)"""
    h, w = len(pens), len(pens[0])
    out = [row[:] for row in mask]

    def outside(y, x):
        return y < 0 or x < 0 or y >= h or x >= w or not mask[y][x]
    for y in range(h):
        for x in range(w):
            if mask[y][x] and pens[y][x] == 0 and \
               any(outside(y + dy, x + dx) for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1))):
                out[y][x] = 0
    return pens, out


def short_name(n):
    n = n.strip()
    for pre in ('APP ', 'ACC '):
        if n.upper().startswith(pre):
            n = n[len(pre):]
    return n[:11]


def collect(method):
    icons = {}          # upper name -> dict(name, pens, mask, src, has8)

    def offer(name, pens, mask, src, has8):
        key = name.upper()
        old = icons.get(key)
        if old is None or (has8 and not old['has8'] and old['src'] != 'cicons'):
            icons[key] = dict(name=name, pens=pens, mask=mask, src=src, has8=has8)

    for src in HAND:
        for ic in rsc.read('src/%s.rsc' % src):
            if ic['w'] != 16 or ic['h'] > 16 or SPARE.match(ic['name']) or not ic['name'].strip():
                continue
            pens, mask = T.decode(ic)
            if src == 'winicons':
                pens, mask = strip_ring(pens, mask)
            pens, mask = pad16(pens, mask)
            offer(ic['name'].strip()[:11], pens, mask, src, 8 in ic['colour'])
    fn = dict(shrink.METHODS)[method]
    for ic in rsc.read('src/cicons.rsc'):
        n = ic['name'].strip()
        if not (n.upper().startswith(('APP ', 'ACC ')) or n in EXTRA_CICONS):
            continue
        name = short_name(n)
        if name.upper() in icons:
            continue
        pens, mask = fn(*T.decode(ic, 8))
        icons[name.upper()] = dict(name=name, pens=pens, mask=mask, src='cicons', has8=True)
    return sorted(icons.values(), key=lambda i: i['name'].upper())


# ---- writing the RSC ------------------------------------------------------
SYS16 = list(range(16))


def planes_of(pens, mask, planes, table):
    """pens -> plane data (whole planes, 2 bytes x 16 rows each)"""
    out = bytearray(32 * planes)
    for y in range(16):
        for x in range(16):
            if not mask[y][x]:
                continue
            reg = table[pens[y][x]]
            for p in range(planes):
                if reg >> p & 1:
                    out[p * 32 + y * 2 + (x >> 3)] |= 0x80 >> (x & 7)
    return bytes(out)


def bitmap(rows):
    out = bytearray(32)
    for y in range(16):
        for x in range(16):
            if rows[y][x]:
                out[y * 2 + (x >> 3)] |= 0x80 >> (x & 7)
    return bytes(out)


def to16(pens):
    cache = {}
    def m(p):
        if p < 16:
            return p
        if p not in cache:
            cache[p] = T.nearest(T.PAL[p], SYS16)
        return cache[p]
    return [[m(p) for p in row] for row in pens]


def lum(p):
    r, g, b = T.PAL[p]
    return r * 3 + g * 6 + b


def ciconblk(ic, idx):
    pens, mask = ic['pens'], ic['mask']
    mono = [[1 if mask[y][x] and lum(pens[y][x]) < 1280 else 0 for x in range(16)] for y in range(16)]
    # ICONBLK: pmask pdata ptext (0 in the file), char, xchar ychar,
    # xicon yicon wicon hicon, xtext ytext wtext htext
    ib = struct.pack('>3I11h', 0, 0, 0, 0x1000, 0, 0, 16, 0, 16, 16, 0, 16, 48, 8)
    b = bytearray(ib)
    b += struct.pack('>I', 2)                       # two colour versions
    b += bitmap(mono) + bitmap(mask)
    b += ic['name'].encode('latin-1')[:11].ljust(12, b'\0')
    p16 = to16(pens)
    for k, (planes, data, table) in enumerate(((4, p16, T.PEN2REG16), (8, pens, T.PEN2REG256))):
        b += struct.pack('>h5I', planes, 1, 1, 0, 0, 1 if k == 0 else 0)
        b += planes_of(data, mask, planes, table) + bitmap(mask)
    return bytes(b)


def write_rsc(icons, out):
    cols = 12
    n = len(icons)
    hdr = 36
    o_obj = hdr
    nobs = n + 1
    o_tr = o_obj + nobs * 24
    rssize = o_tr + 4
    objs = bytearray()
    rows = (n + cols - 1) // cols
    # root box: 6 chars per icon across, 2 lines (+8 px) per row
    objs += struct.pack('>3h3HI4h', -1, 1 if n else -1, n if n else -1, 20, 0, 0x10,
                        0x00021100, 0, 0, cols * 6, rows * 2 + 1)
    for i in range(n):
        nxt = i + 2 if i + 1 < n else 0
        flags = 0x20 if i + 1 == n else 0           # LASTOB
        x, y = (i % cols) * 6, (i // cols) * 2
        objs += struct.pack('>3h3HI4h', nxt, -1, -1, 33, flags, 0, i,
                            x, y, 6, (8 << 8) | 1)
    head = struct.pack('>18H', 4, o_obj, o_tr, o_tr, o_tr, o_tr, o_tr, o_tr, o_tr, o_tr,
                       nobs, 1, 0, 0, 0, 0, 0, rssize)
    body = bytearray(head) + objs + struct.pack('>I', o_obj)
    assert len(body) == rssize
    # extension: file size, offset of the CICON table, end
    ext_at = len(body)
    table_at = ext_at + 12
    blocks = b''.join(ciconblk(ic, i) for i, ic in enumerate(icons))
    table = b'\0\0\0\0' * n + b'\xff\xff\xff\xff'
    total = table_at + len(table) + len(blocks)
    body += struct.pack('>3I', total, table_at, 0) + table + blocks
    open(out, 'wb').write(body)
    return total


if __name__ == '__main__':
    method = 'mode'
    if '--method' in sys.argv:
        method = sys.argv[sys.argv.index('--method') + 1]
    icons = collect(method)
    size = write_rsc(icons, 'GMICONS.RSC')
    # check it reads back
    back = rsc.read('GMICONS.RSC')
    assert len(back) == len(icons), (len(back), len(icons))
    for a, b in zip(icons, back):
        p, m = T.decode(b, 8)
        assert m == a['mask'] and all(p[y][x] == a['pens'][y][x] for y in range(16)
                                      for x in range(16) if m[y][x]), a['name']
    tag = {'stic': 'S', 'winicons': 'W', 'mini': 'M', 'ashmini': 'A', 'cicons': 'c'}
    T.sheet([('%s %s' % (tag[i['src']], i['name']), [(i['pens'], i['mask'])]) for i in icons],
            'proof/gmicons.png', scale=3, cols=14, cell=76)
    from collections import Counter
    print('%d icons, %d bytes; sources %s' % (len(icons), size, dict(Counter(i['src'] for i in icons))))
