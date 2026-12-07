"""OnRush .gtx/.gmp texture decoding (any header version) -> PIL image / PNG bytes."""
import io
import struct

# engine format id -> (DXGI format, bytes per 4x4 block)
FORMATS = {
    32: (71, 8),    # BC1
    40: (83, 16),   # BC5 (normal maps)
    43: (98, 16),   # BC7
    44: (98, 16),   # BC7 (masks)
}


def parse(d):
    if d[:4] != b' OVE':
        raise ValueError('not an OVE container')
    for tag in (b'BLXP', b'BPIM'):
        o = d.find(tag, 0x40)
        if o > 0:
            break
    else:
        raise ValueError('no texture chunk')
    o += 4
    n = struct.unpack_from('<I', d, o)[0]
    o += 4 + n
    t = {'tag': tag.decode()}
    if tag == b'BPIM':
        ver, h, _, w, hh, dep, mips, fmt, _ = struct.unpack_from('<IQIIIIIIQ', d, o)
    else:
        ver, h, _, w, hh, dep, mips, fmt, _ = struct.unpack_from('<IQQIIIIIQ', d, o)
        p = d.find(b'art:', o)
        if p > 0 and d[p - 1] < 128:
            t['dir'] = d[p:p + d[p - 1]].decode('utf-8', 'replace')
            q = p + d[p - 1]
            vals = struct.unpack_from('<6I', d, q)
            t['full'] = (vals[1], vals[2], vals[0])
            t['tiers'] = vals[3] if ver <= 6 else vals[4]
    # pixel data size is stored right before the data; find it by the expected size of the mip chain
    bs = FORMATS.get(fmt, (0, 16))[1]
    levels = 1 if tag == b'BPIM' else max(1, mips)
    expect, mw, mh = 0, w, hh
    for _ in range(levels):
        expect += max(1, (mw + 3) // 4) * max(1, (mh + 3) // 4) * bs * max(1, dep)
        mw, mh = max(1, mw // 2), max(1, mh // 2)
    size = None
    for q in range(o, min(len(d) - 4, o + 600)):
        if struct.unpack_from('<I', d, q)[0] == expect and q + 4 + expect <= len(d):
            size, o = expect, q + 4
            break
    if size is None:
        raise ValueError('pixel data not found (fmt %d %dx%d)' % (fmt, w, hh))
    t.update(hash=h, w=w, h=hh, depth=dep, mips=mips, fmt=fmt, data=d[o:o + size])
    return t


def dds(w, h, dxgi, data, mips=1):
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x80000
    hdr = struct.pack('<4s7I44x', b'DDS ', 124, flags, h, w, len(data), 0, mips)
    hdr += struct.pack('<8I', 32, 4, 0x30315844, 0, 0, 0, 0, 0)
    hdr += struct.pack('<5I', 0x1000, 0, 0, 0, 0)
    hdr += struct.pack('<5I', dxgi, 3, 0, 1, 0)
    return hdr + data


def to_image(t):
    """Top mip of a parsed texture as a PIL image."""
    from PIL import Image
    if t['fmt'] not in FORMATS:
        raise ValueError('texture format %d not supported' % t['fmt'])
    dxgi, bs = FORMATS[t['fmt']]
    w, h = t['w'], t['h']
    top = max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * bs
    im = Image.open(io.BytesIO(dds(w, h, dxgi, t['data'][:top])))
    im.load()
    if t['fmt'] == 40:            # BC5: R,G -> rebuild Z for display
        import numpy as np
        a = np.asarray(im.convert('RGB')).astype('float32') / 127.5 - 1
        z = np.sqrt(np.clip(1 - a[..., 0] ** 2 - a[..., 1] ** 2, 0, 1))
        a[..., 2] = z
        im = Image.fromarray(((a + 1) * 127.5).clip(0, 255).astype('uint8'))
    return im


def load(read, path, tier=None):
    """read(path) -> bytes. tier None = best available (tier2 > tier1 > gtx)."""
    t = parse(read(path))
    if tier is None:
        tier = t.get('tiers', 0)
    for tr in range(tier, 0, -1):
        try:
            g = parse(read(path[:-4] + '_tier%d.gmp' % tr))
            g['fmt'] = t['fmt']
            return g
        except Exception:
            continue
    return t
