#!/usr/bin/env python3
"""OnRush .gso (EGO engine "OVE" scene object) reader -> Wavefront .obj.

Layout worked out from the Xbox files (little-endian):
  " OVE" u32 1, then the MASTER HEADER chunk ("RDHM" = MHDR reversed) listing
  chunk types + counts, the conditioner name/version and the dependency list
  (u32 count; per entry u32 len, u64 hash, path).
  Chunk tags are 4 chars stored reversed:
    VBLO vertex layout : u32 0, u32 0, u64 hash, u32 size, u32 n,
                         n x (u32 usage, u32 format, u32 stream, u32 offset),
                         u32 stride, u64 hash
    VERT vertex buffer : u32 0, u32 ?, u64 hash, u32 total, u32 bytes, u32 count,
                         u32 1, u64 hash, u64 layout hash, u8 len, name, data
    INDX index buffer  : u32 0, u32 ?, u64 hash, u32 total, u32 bytes, u32 count,
                         u32 1, u64 hash, u8 len, name, data (u32 or u16)
    MESH               : u32 len, name, u32 6, u64 hash, u32 size, u64 hash,
                         u8 len, name, u16 n, n x submesh(
                           u64 vb, u64 ib, u64 material, u32 topology(3=list),
                           u32 base?, u32 index_start, u32 index_count, f32)
    HRCY hierarchy     : u32 len, source path, u32 1, u64 hash, u32 size, u64 hash, u32 n,
                         n x 12 f32 local matrix (3x3 rows + translation, v' = v @ R + t),
                         n x i32 parent, n x (u32 len, u64 hash, name)
  Vertex usages: 1 position (fmt 3 = float3), 2 normal (0xd = half4), 4 tangent (0xe = half4),
  5 uv (0xc = half2), 6 = 4-byte packed extra streams (fmt 7).
  Meshes are named <file>:<NODE>[_SWPnn]_LODn and sit in the local space of hierarchy node
  <NODE>; swap parts (wheels, body shells, bars) use the node of the same name in <car>.gso.
"""
import re
import struct
import sys
import os

TAGS = [b'RDHM', b'ITAM', b'HSEM', b'PTOS', b'OLBV', b'TREV', b'XDNI', b'YCRH', b'MNAS', b'RTTA']
FMT = {  # format id -> (struct, components, size)
    3: ('<3f', 12),
    0xc: ('<2e', 4),
    0xd: ('<4e', 8),
    0xe: ('<4e', 8),
}


class Gso:
    def __init__(self, data):
        self.d = data
        self.layouts = {}
        self.vbs = {}
        self.ibs = {}
        self.meshes = []
        self.deps = []
        self.chunks = []
        self._walk()

    def _walk(self):
        d = self.d
        assert d[:4] == b' OVE', 'not an OVE file'
        # dependencies
        p = d.find(b'SceneObjectConditioner')
        if p > 0:
            q = p + 22
            vl = d[q]; q += 1 + vl
            n = struct.unpack_from('<I', d, q)[0]; q += 4
            for _ in range(n):
                ln, h = struct.unpack_from('<IQ', d, q); q += 12
                self.deps.append(d[q:q + ln - 8].split(b'\0')[0].decode('latin1')); q += ln - 8
        rx = re.compile(b'|'.join(TAGS))
        pos = 0x60
        while True:
            m = rx.search(d, pos)
            if not m:
                break
            p = m.start(); tag = m.group()[::-1].decode()
            self.chunks.append((p, tag))
            pos = p + 4
            try:
                if tag == 'VBLO':
                    _, _, h, size, n = struct.unpack_from('<IIQII', d, p + 4)
                    els = [struct.unpack_from('<4I', d, p + 28 + 16 * i) for i in range(n)]
                    stride = struct.unpack_from('<I', d, p + 28 + 16 * n)[0]
                    self.layouts[h] = (els, stride)
                    pos = p + 28 + 16 * n + 12
                elif tag == 'VERT':
                    _, _, h, total, nbytes, count, _, h2, lh = struct.unpack_from('<IIQIIIIQQ', d, p + 4)
                    q = p + 4 + 48
                    ln = d[q]; name = d[q + 1:q + 1 + ln].decode('latin1'); q += 1 + ln
                    self.vbs[h] = dict(name=name, layout=lh, count=count, off=q, nbytes=nbytes)
                    pos = q + nbytes
                elif tag == 'INDX':
                    _, _, h, total, nbytes, count, _, h2 = struct.unpack_from('<IIQIIIIQ', d, p + 4)
                    q = p + 4 + 40
                    ln = d[q]; name = d[q + 1:q + 1 + ln].decode('latin1'); q += 1 + ln
                    w = nbytes // count if count else 4
                    self.ibs[h] = dict(name=name, count=count, off=q, width=w)
                    pos = q + nbytes
                elif tag == 'MESH':
                    ln = struct.unpack_from('<I', d, p + 4)[0]
                    if ln > 200:
                        continue
                    name = d[p + 8:p + 8 + ln].decode('latin1')
                    q = p + 8 + ln
                    _, h, size, h2 = struct.unpack_from('<IQIQ', d, q); q += 24
                    l2 = d[q]; q += 1 + l2
                    n = struct.unpack_from('<H', d, q)[0]; q += 2
                    subs = []
                    for i in range(n):
                        vb, ib, mat, topo, base, ist, icn, f = struct.unpack_from('<QQQIIIIf', d, q)
                        subs.append(dict(vb=vb, ib=ib, mat=mat, topo=topo, base=base, start=ist, count=icn))
                        q += 44
                    self.meshes.append(dict(name=name, subs=subs))
                    pos = q
            except struct.error:
                pass

    def vertices(self, vbh):
        vb = self.vbs[vbh]
        els, stride = self.layouts[vb['layout']]
        out = {}
        for usage, fmt, stream, off in els:
            if fmt not in FMT:
                continue
            sf, sz = FMT[fmt]
            arr = []
            base = vb['off'] + off
            for i in range(vb['count']):
                arr.append(struct.unpack_from(sf, self.d, base + i * stride))
            out[usage] = arr
        return out

    def indices(self, ibh, start, count):
        ib = self.ibs[ibh]
        f = '<%d%s' % (count, 'I' if ib['width'] == 4 else 'H')
        return struct.unpack_from(f, self.d, ib['off'] + start * ib['width'])


def export_obj(gsos, out, lod='LOD0'):
    """gsos: list of (Gso, label, (dx,dy,dz))"""
    lines = ['# OnRush .gso export']
    vbase = 1
    for g, label, offs in gsos:
        cache = {}
        for m in g.meshes:
            if lod and not m['name'].upper().endswith(lod):
                continue
            for si, s in enumerate(m['subs']):
                if s['topo'] != 3 or s['vb'] not in g.vbs or s['ib'] not in g.ibs:
                    continue
                if s['vb'] not in cache:
                    cache[s['vb']] = g.vertices(s['vb'])
                v = cache[s['vb']]
                pos = v.get(1); nrm = v.get(2); uv = v.get(5)
                idx = g.indices(s['ib'], s['start'], s['count'])
                used = sorted(set(idx))
                remap = {o: i for i, o in enumerate(used)}
                lines.append('o %s_%s_%d' % (label, m['name'].split(':')[-1], si))
                lines.append('usemtl mat_%016x' % s['mat'])
                for o in used:
                    x, y, z = pos[o][:3]
                    lines.append('v %.5f %.5f %.5f' % (x + offs[0], y + offs[1], z + offs[2]))
                if uv:
                    for o in used:
                        lines.append('vt %.5f %.5f' % (uv[o][0], 1 - uv[o][1]))
                if nrm:
                    for o in used:
                        lines.append('vn %.4f %.4f %.4f' % tuple(nrm[o][:3]))
                for t in range(0, len(idx) - 2, 3):
                    a, b, c = (remap[idx[t]] + vbase, remap[idx[t + 1]] + vbase, remap[idx[t + 2]] + vbase)
                    if uv and nrm:
                        lines.append('f %d/%d/%d %d/%d/%d %d/%d/%d' % (a, a, a, b, b, b, c, c, c))
                    else:
                        lines.append('f %d %d %d' % (a, b, c))
                vbase += len(used)
    open(out, 'w').write('\n'.join(lines) + '\n')


def info(g):
    print('deps:', len(g.deps))
    for dp in g.deps:
        print('  ', dp)
    for h, (els, stride) in g.layouts.items():
        print('layout %016x stride %d: %s' % (h, stride, els))
    for h, vb in g.vbs.items():
        print('VB %016x %s count %d layout %016x' % (h, vb['name'], vb['count'], vb['layout']))
    for h, ib in g.ibs.items():
        print('IB %016x %s count %d width %d' % (h, ib['name'], ib['count'], ib['width']))
    for m in g.meshes:
        print('MESH', m['name'], [(s['start'], s['count'], '%016x' % s['mat']) for s in m['subs']])


if __name__ == '__main__':
    cmd = sys.argv[1]
    if cmd == 'info':
        info(Gso(open(sys.argv[2], 'rb').read()))
    elif cmd == 'obj':
        files = sys.argv[3:]
        export_obj([(Gso(open(f, 'rb').read()), os.path.splitext(os.path.basename(f))[0], (0, 0, 0)) for f in files], sys.argv[2])


def hierarchy(g):
    """returns list of (name, parent, local 3x4 as numpy (R 3x3, t 3)) from the last HRCY chunk"""
    import numpy as np
    d = g.d
    p = d.rfind(b'YCRH')
    if p < 0:
        return []
    ln = struct.unpack_from('<I', d, p + 4)[0]
    q = p + 8 + ln
    _, h, size, h2, n = struct.unpack_from('<IQIQI', d, q); q += 28
    mats = [struct.unpack_from('<12f', d, q + 48 * i) for i in range(n)]
    q += 48 * n
    parents = struct.unpack_from('<%di' % n, d, q); q += 4 * n
    names = []
    for i in range(n):
        l = struct.unpack_from('<I', d, q)[0]; q += 12
        names.append(d[q:q + l - 8].split(b'\0')[0].decode('latin1')); q += l - 8
    out = []
    for i in range(n):
        m = mats[i]
        out.append((names[i], parents[i], np.array(m[:9]).reshape(3, 3), np.array(m[9:12])))
    return out
