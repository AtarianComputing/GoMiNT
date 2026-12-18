# SPDX-License-Identifier: GPL-3.0-or-later
"""Build GMICONS.RSC, GoMiNT's standard 16x16 icon set.

The icons are picked from icon collections that are not part of this
repository: put the resource files in src/ (see LOCAL below) to rebuild.
  HAND     hand-made 16x16 minis, taken as they are
  BIG      48x48 icons made into clean 16x16 ones by minify.py
  OWN      icons drawn for GoMiNT: own/NAME.png, 16x16 with a transparent
           background, in colours of the NVDI palette
Each icon is written with a 256-colour, a 16-colour and a mono version.
    python3 build_icons.py
writes GMICONS.RSC and proof/gmicons.png.
"""
import os
import struct
import sys
import icontools as T
import minify
import rsc

# the local collections, best first when a name is in more than one
LOCAL = ['stic', 'winicons', 'mini', 'ashmini']
BIGFILE = 'cicons'

# hand-made minis: name in the collection, or (name, new name)
HAND = [
    '*.ACC', '*.APP', 'VT52', 'QED',
    '1STVIEW', 'ADAMAS', 'AFTP', 'ArtWorx', 'BUBBLE', 'CAB', 'CALAMUS', 'CALC',
    'CAT', 'CHATWIN', 'CONNECT', 'COPS', 'DIALER', 'DISKUTIL', 'EASE', 'EMAILER',
    'EVEREST', 'FIFFI', 'FIND_IT', 'GEMVIEW', 'Gemini', 'GET_IP', 'HYP',
    'ICONNECT', 'INTRFACE', 'jinnee', 'JOE', ('KOBOLD_3', 'KOBOLD'), 'KRONOS',
    'LUNA', 'LZHSHELL', 'MAGXDESK', 'MIDNIGHT', 'MSWEEPER', 'MYMAIL', 'NET_TIME',
    'Netscape', 'PAPILLON', 'PAPYRUS', 'PLAYMYCD', 'POPFOLD', 'PROTEXT', 'PURE_C',
    'RSM', 'SCRIPT', 'SCRIPTER', 'SCSITOOL', 'SOCKETS', 'ST-GUIDE', 'STRIPPER',
    'STZIP', 'SYSTIME', 'TEXEL', 'TREEVIEW', 'WINCOM', 'WINVIEW', 'XGEMSTYL',
    'YUKON', 'ZControl', 'ZVIEW',
    ('_PAINT', 'PAINT'), ('_Sound', 'SOUND'), ('_TTF', 'TTF'),
]

# big icons: (name in the collection, kind for minify, names to give it)
BIG = [
    ('TERADESK',    'object', ['TERADESK', 'DESKTOP']),
    ('NETSURF',     'app',    ['NETSURF', 'NS']),
    ('APP ANIPLAY', 'app',    ['ANIPLAY']),
    ('APP MX',      'app',    ['MXPLAY']),
    ('APP SHUTDWN', 'app',    ['SHUTDOWN']),
    ('APP VISION',  'app',    ['VISION']),
    ('APP VNC',     'app',    ['VNC']),
    ('APP TELNET',  'app',    ['TELNET']),
    ('APP XSERVER', 'app',    ['XSERVER']),
    ('APP FINDIT',  'app',    ['FINDIT']),
    ('GFA BASIC',   'app',    ['GFABASIC']),
    ('APP FTP',     'app',    ['FTP']),
    ('APP CLOCK',   'app',    ['CLOCK']),
    ('APP TROLL',   'app',    ['TROLL']),
    ('APP AIRC',    'app',    ['AIRC']),
    ('APP ADDRESS', 'app',    ['ADDRESS']),
    ('APP LITCHI',  'app',    ['LITCHI']),
    ('APP CHESS',   'app',    ['CHESS']),
    ('APP PACMAN',  'app',    ['PACMAN']),
    ('APP OPENTTD', 'app',    ['OPENTTD']),
    ('APP SCUMM',   'app',    ['SCUMMVM']),
    ('HOME',        'app',    ['HOME']),
    ('PDF',         'file',   ['PDF']),
    ('FLOPPY',      'object', ['FLOPPY']),
    ('CD-ROM',      'object', ['CD-ROM']),
    ('USB STICK',   'object', ['USB']),
]

# drawn here: own/NAME.png
OWN = [
    'TWENTY20',      # Twenty20, the backup program: glasses, for 20/20 hindsight
]


def own_icon(name):
    from PIL import Image
    img = Image.open('own/%s.png' % name).convert('RGBA')
    assert img.size == (16, 16), name
    pens = [[0] * 16 for _ in range(16)]
    mask = [[0] * 16 for _ in range(16)]
    for y in range(16):
        for x in range(16):
            r, g, b, a = img.getpixel((x, y))
            if a >= 128:
                pens[y][x] = T.nearest((r, g, b), range(256))
                mask[y][x] = 1
    return pens, mask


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
    """remove white pixels that touch the outside (one ring): the XGEM
    minis have one around each shape for dark backgrounds"""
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


def collect():
    for f in LOCAL + [BIGFILE]:
        if not os.path.exists('src/%s.rsc' % f):
            sys.exit('src/%s.rsc is missing: the icon collections are not in the repository' % f)
    minis = {}                                   # upper name -> best 16x16
    for src in LOCAL:
        for ic in rsc.read('src/%s.rsc' % src):
            n = ic['name'].strip()
            if ic['w'] != 16 or ic['h'] > 16 or not n:
                continue
            has8 = 8 in ic['colour']
            old = minis.get(n.upper())
            if old and (old['has8'] or not has8):
                continue
            pens, mask = T.decode(ic)
            if src == 'winicons':
                pens, mask = strip_ring(pens, mask)
            pens, mask = pad16(pens, mask)
            minis[n.upper()] = dict(pens=pens, mask=mask, src=src, has8=has8)
    icons = []
    for h in HAND:
        old, new = h if isinstance(h, tuple) else (h, h)
        m = minis.get(old.upper())
        assert m, 'no mini named %s' % old
        icons.append(dict(name=new, pens=m['pens'], mask=m['mask'], src=m['src']))
    big = {ic['name'].strip(): ic for ic in rsc.read('src/%s.rsc' % BIGFILE)}
    for old, kind, names in BIG:
        assert old in big, 'no big icon named %s' % old
        pens, mask = minify.minify(big[old], kind)
        for n in names:
            icons.append(dict(name=n, pens=pens, mask=mask, src='big'))
    for n in OWN:
        pens, mask = own_icon(n)
        icons.append(dict(name=n, pens=pens, mask=mask, src='own'))
    seen = set()
    for i in icons:
        assert i['name'].upper() not in seen, 'two icons named ' + i['name']
        assert len(i['name']) <= 11, i['name']
        seen.add(i['name'].upper())
    return sorted(icons, key=lambda i: i['name'].upper())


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
    icons = collect()
    size = write_rsc(icons, 'GMICONS.RSC')
    # check it reads back
    back = rsc.read('GMICONS.RSC')
    assert len(back) == len(icons), (len(back), len(icons))
    for a, b in zip(icons, back):
        p, m = T.decode(b, 8)
        assert m == a['mask'] and all(p[y][x] == a['pens'][y][x] for y in range(16)
                                      for x in range(16) if m[y][x]), a['name']
    T.sheet([(i['name'], [(i['pens'], i['mask'])]) for i in icons],
            'proof/gmicons.png', scale=3, cols=14, cell=76)
    from collections import Counter
    print('%d icons, %d bytes (%s)' % (len(icons), size, dict(Counter(i['src'] for i in icons))))
