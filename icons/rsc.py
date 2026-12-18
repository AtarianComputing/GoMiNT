# SPDX-License-Identifier: GPL-3.0-or-later
"""Read GEM resource files (.RSC) and pull out their icons.

Handles G_ICON (mono ICONBLK) and G_CICON (colour icons from the extended
RSC format: the CICONBLK table after rsh_rssize).  Each icon comes back as
a dict: name, w, h, mono (data, mask as bit rows), and colour versions
{planes: (data planes, mask, sel_data, sel_mask)}.

    python rsc.py FILE.RSC...      print an inventory
"""
import struct
import sys

G_ICON, G_CICON = 31, 33


def be16(b, o): return struct.unpack_from('>H', b, o)[0]
def be32(b, o): return struct.unpack_from('>I', b, o)[0]


def bits(buf, w, h):
    """bit rows (lists of 0/1), w rounded up to 16"""
    wb = (w + 15) // 16 * 2
    return [[(buf[r * wb + (c >> 3)] >> (7 - (c & 7))) & 1 for c in range(w)]
            for r in range(h)]


def cstr(b, o, n=64):
    e = b.index(0, o) if 0 in b[o:o + n] else o + n
    return b[o:e].decode('latin-1')


def iconblk(b, o):
    pmask, pdata, ptext = be32(b, o), be32(b, o + 4), be32(b, o + 8)
    char, xc, yc, xi, yi, wi, hi, xt, yt, wt, ht = struct.unpack_from('>11h', b, o + 12)
    return dict(pmask=pmask, pdata=pdata, ptext=ptext, char=char, xi=xi, yi=yi,
                w=wi, h=hi, xt=xt, yt=yt, wt=wt, ht=ht)


def read(path):
    b = open(path, 'rb').read()
    hdr = struct.unpack_from('>18H', b, 0)
    (vrsn, o_obj, o_ted, o_ib, o_bb, o_fs, o_str, o_img, o_fi, o_tr,
     nobs, ntree, nted, nib, nbb, nstr, nimg, rssize) = hdr
    objs = []
    for i in range(nobs):
        o = o_obj + i * 24
        nx, hd, tl, typ, fl, stt = struct.unpack_from('>3h3H', b, o)
        spec = be32(b, o + 12)
        x, y, w, h = struct.unpack_from('>4h', b, o + 16)
        objs.append(dict(i=i, type=typ & 0xff, ext=typ >> 8, spec=spec, flags=fl))
    icons = []
    # mono icons
    for ob in objs:
        if ob['type'] == G_ICON:
            ib = iconblk(b, ob['spec'])
            wb = (ib['w'] + 15) // 16 * 2
            sz = wb * ib['h']
            icons.append(dict(name=cstr(b, ib['ptext']), w=ib['w'], h=ib['h'], obj=ob['i'],
                              mono=(b[ib['pdata']:ib['pdata'] + sz], b[ib['pmask']:ib['pmask'] + sz]),
                              colour={}, kind='ICON'))
    # colour icons: extension array at rssize
    if vrsn & 4 and any(o['type'] == G_CICON for o in objs):
        ext = rssize
        cic_off = be32(b, ext + 4)
        table = []
        o = cic_off
        while be32(b, o) != 0xFFFFFFFF:
            table.append(o); o += 4
        o += 4
        blocks = []
        for _ in table:
            ib = iconblk(b, o); o += 34
            nres = be32(b, o); o += 4
            wb = (ib['w'] + 15) // 16 * 2
            sz = wb * ib['h']
            mdata = b[o:o + sz]; o += sz
            mmask = b[o:o + sz]; o += sz
            text = cstr(b, o, 12); o += 12
            colour = {}
            for _r in range(nres):
                planes = be16(b, o)
                col_data, col_mask, sel_data, sel_mask, nxt = struct.unpack_from('>5I', b, o + 2)
                o += 22
                d = b[o:o + sz * planes]; o += sz * planes
                m = b[o:o + sz]; o += sz
                sd = sm = None
                if sel_data:
                    sd = b[o:o + sz * planes]; o += sz * planes
                    sm = b[o:o + sz]; o += sz
                colour[planes] = (d, m, sd, sm)
            blocks.append(dict(name=text, w=ib['w'], h=ib['h'], mono=(mdata, mmask),
                               colour=colour, kind='CICON'))
        for ob in objs:
            if ob['type'] == G_CICON and ob['spec'] < len(blocks):
                ic = dict(blocks[ob['spec']]); ic['obj'] = ob['i']
                icons.append(ic)
    return icons


def plane_pixels(d, w, h, planes):
    """VDI device-dependent interleaved?  No: RSC colour icons store whole
    planes one after another (plane 0 first); returns pen-index rows."""
    wb = (w + 15) // 16 * 2
    psz = wb * h
    px = [[0] * w for _ in range(h)]
    for p in range(planes):
        base = p * psz
        for r in range(h):
            for c in range(w):
                if (d[base + r * wb + (c >> 3)] >> (7 - (c & 7))) & 1:
                    px[r][c] |= 1 << p
    return px


if __name__ == '__main__':
    for f in sys.argv[1:]:
        ics = read(f)
        print('== %s: %d icons' % (f, len(ics)))
        for ic in ics:
            print('  %-10s %-6s %2dx%-2d planes %s' % (ic['name'] or '(none)', ic['kind'], ic['w'], ic['h'],
                                                     sorted(ic['colour'].keys()) or '-'))
