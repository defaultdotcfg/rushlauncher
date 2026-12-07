"""OnRush .gso scene objects -> render-ready meshes (numpy), vehicle assembly from vehicledefs.

Builds on scripts/gso_tool.py (chunk walker + hierarchy). Everything here works on bytes read
straight from the game's dat packs, nothing is extracted to disk.
"""
import os
import re
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'scripts'))
from gso_tool import Gso, hierarchy  # noqa: E402


def fnv1a64(b):
    h = 0xCBF29CE484222325
    for c in b:
        h = ((h ^ c) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


# ---------------------------------------------------------------- geometry
def vertex_arrays(g, vbh):
    """dict usage -> numpy array (n, k) float32, read with strided views (fast)."""
    vb = g.vbs[vbh]
    els, stride = g.layouts[vb['layout']]
    n = vb['count']
    raw = np.frombuffer(g.d, np.uint8, n * stride, vb['off']).reshape(n, stride)
    out = {}
    for usage, fmt, stream, off in els:
        if usage in out:
            continue
        if fmt == 3:
            a = raw[:, off:off + 12].copy().view(np.float32).reshape(n, 3)
        elif fmt == 0xc:
            a = raw[:, off:off + 4].copy().view(np.float16).reshape(n, 2).astype(np.float32)
        elif fmt in (0xd, 0xe):
            a = raw[:, off:off + 8].copy().view(np.float16).reshape(n, 4).astype(np.float32)
        else:
            continue
        out[usage] = a
    return out


def index_array(g, ibh, start, count):
    ib = g.ibs[ibh]
    dt = np.uint32 if ib['width'] == 4 else np.uint16
    return np.frombuffer(g.d, dt, count, ib['off'] + start * ib['width']).astype(np.uint32)


# ---------------------------------------------------------------- materials
def deps_with_hashes(g):
    """[(path, fnv-of-bare-name, fnv-of-full-path)] from the master header."""
    d = g.d
    p = d.find(b'SceneObjectConditioner')
    out = []
    if p < 0:
        return out
    q = p + 22
    q += 1 + d[q]
    n = struct.unpack_from('<I', d, q)[0]
    q += 4
    for _ in range(n):
        ln = struct.unpack_from('<I', d, q)[0]
        q += 12
        path = d[q:q + ln - 8].split(b'\0')[0].decode('latin1')
        q += ln - 8
        out.append(path)
    return out


def materials(g):
    """material hash -> {'template': 'body_paint', 'textures': [paths in slot order]}"""
    d = g.d
    cand = {}
    for path in deps_with_hashes(g):
        stem = path.split('/')[-1].split(':')[-1].rsplit('.', 1)[0]
        cand[fnv1a64(stem.encode())] = path       # engine refers to assets by FNV-1a 64 of the bare stem
    tags = sorted(m.start() for m in re.finditer(b'ITAM|HSEM|YCRH|PTOS|RTTA|OLBV', d) if m.start() > 0x60)
    out = {}
    for i, a in enumerate(tags):
        if d[a:a + 4] != b'ITAM':
            continue
        end = tags[i + 1] if i + 1 < len(tags) else len(d)
        mh = struct.unpack_from('<Q', d, a + 12)[0]
        seg = d[a:end]
        tpl, texs = None, []
        for o in range(16, len(seg) - 8):
            h = struct.unpack_from('<Q', seg, o)[0]
            pth = cand.get(h)
            if not pth:
                continue
            if pth.endswith('.gmt'):
                if tpl is None:
                    tpl = pth.split(':')[-1][:-4]
            elif pth not in texs:
                texs.append(pth)
        out[mh] = {'template': tpl or '', 'textures': texs}
    return out


# ---------------------------------------------------------------- hierarchy
def world_xforms(g):
    H = hierarchy(g)
    cache = [None] * len(H)

    def get(i):
        if cache[i] is not None:
            return cache[i]
        n, p, R, t = H[i]
        if i == 0 or p == i or p < 0:
            cache[i] = (R, t)
        else:
            PR, Pt = get(p)
            cache[i] = (R @ PR, t @ PR + Pt)
        return cache[i]

    W = {}
    for i in range(len(H)):
        W.setdefault(H[i][0].upper(), get(i))
    return W


def node_of(name):
    nm = re.sub(r'_LOD\d+$', '', name.upper())
    return re.sub(r'_SWP\d+', '', nm)


SKIP_NODES = ('BODY_SIMPLE', 'BODY_COL', 'SIMPLE')


def mesh_objects(g, W=None, lod=0, category='', source=''):
    """List of render objects for one gso. W = transforms of the hosting vehicle (or own)."""
    if W is None:
        W = world_xforms(g)
    own = None
    mats = materials(g)
    objs = []
    cache = {}
    suffix = '_LOD%d' % lod
    names = [m['name'] for m in g.meshes]
    has_lod = any(n.upper().endswith(suffix) for n in names)
    for m in g.meshes:
        nm = m['name'].split(':')[-1]
        if has_lod and not nm.upper().endswith(suffix):
            continue
        if not has_lod and re.search(r'_LOD[1-9]$', nm.upper()):
            continue
        node = node_of(nm)
        if node.startswith(SKIP_NODES):
            continue
        # host node: exact, _INNER twin, plural/singular (BOOST_BOTTLE[S]), else the part's main node
        # (e.g. CHAIN lives in the swingarm file but the bike only has a SWINGARM node)
        x = (W.get(node) or W.get(node.replace('_INNER', '')) or W.get(node + 'S') or W.get(node.rstrip('S'))
             or (W.get(category.upper()) if category else None))
        if x is None:
            if own is None:
                own = world_xforms(g)
            x = own.get(node) or (np.eye(3), np.zeros(3))
        R, t = x
        for s in m['subs']:
            if s['topo'] != 3 or s['vb'] not in g.vbs or s['ib'] not in g.ibs:
                continue
            if s['vb'] not in cache:
                cache[s['vb']] = vertex_arrays(g, s['vb'])
            va = cache[s['vb']]
            idx = index_array(g, s['ib'], s['start'], s['count'])
            used, inv = np.unique(idx, return_inverse=True)
            P = va[1][used] @ R + t
            N = va[2][used][:, :3] @ R if 2 in va else None
            UV = va[5][used] if 5 in va else None
            mat = mats.get(s['mat'], {'template': '', 'textures': []})
            objs.append({
                'name': nm, 'node': node, 'category': category, 'source': source,
                'material': '%016x' % s['mat'], 'template': mat['template'], 'textures': mat['textures'],
                'pos': P.astype(np.float32), 'nrm': None if N is None else N.astype(np.float32),
                'uv': None if UV is None else UV.astype(np.float32),
                'idx': inv.astype(np.uint32).reshape(-1),
            })
    return objs


# ---------------------------------------------------------------- vehicles
# vehicledef "swaps" slots (verified against the max values of all 603 vehicledefs)
SWAP_SLOTS = ['body_shell', 'wheel', 'boost_bottles', 'bars_roof', 'bars_f', 'bars_b', 'bars_side',
              'swingarm', 'lights_f', 'bars_engine']
SLOT_PARTS = {'body_shell': ['body_shell', 'mudguard', 'forks_t_shell', 'forks_b_shell']}
# part -> vehicledef paint key
PAINT_KEY = {'body_shell': 'paint_bodyshell', 'mudguard': 'paint_bodyshell', 'forks_t_shell': 'paint_bodyshell',
             'forks_b_shell': 'paint_bodyshell', 'wheel': 'paint_wheel', 'boost_bottles': 'paint_chassis',
             'bars_roof': 'paint_barsroof', 'bars_f': 'paint_barsfront', 'bars_b': 'paint_barsback',
             'bars_side': 'paint_barsside', 'swingarm': 'paint_swingarm', 'lights_f': 'paint_lightsf',
             'bars_engine': 'paint_barsengine', 'chassis': 'paint_chassis'}


def vehicle_dir_of(vdef_name):
    m = re.match(r'(?:fodder_)?(bike|buggy|car|truck)_(\d\d)', vdef_name)
    return '%s_%s' % (m.group(1), m.group(2)) if m else None


def part_files(all_paths, veh, slot, swap):
    """gso paths for one swap slot value."""
    if not swap:
        return []
    out = []
    folder = 'art:models/vehicles/%s/' % veh
    for part in SLOT_PARTS.get(slot, [slot]):
        rx = re.compile(r'^%s_%s(_[a-z]+)?_swp0*%d\.gso$' % (re.escape(veh), re.escape(part), swap), re.I)
        for p in all_paths:
            if p.startswith(folder) and rx.match(p[len(folder):]):
                out.append((part, p))
    return out


def assemble_vehicle(read, all_paths, vdef, vdef_name, lod=0):
    veh = vehicle_dir_of(vdef_name)
    base_path = 'art:models/vehicles/%s/%s.gso' % (veh, veh)
    base = Gso(read(base_path))
    W = world_xforms(base)
    objs = mesh_objects(base, W, lod, 'chassis', base_path)
    parts = []
    for slot, swap in zip(SWAP_SLOTS, vdef.get('swaps', [])):
        for part, p in part_files(all_paths, veh, slot, swap):
            g = Gso(read(p))
            objs += mesh_objects(g, W, lod, part, p)
            parts.append(p)
    return objs, parts


def pack(objs):
    """objects -> (json-able meta, bytes). Arrays are little-endian float32/uint32, 4-byte aligned."""
    blob = bytearray()
    meta = []

    def put(a):
        if a is None:
            return None
        off = len(blob)
        blob.extend(np.ascontiguousarray(a).tobytes())
        return [off, int(a.size)]

    for o in objs:
        meta.append({k: o[k] for k in ('name', 'node', 'category', 'source', 'material', 'template', 'textures')}
                    | {'pos': put(o['pos']), 'nrm': put(o['nrm']), 'uv': put(o['uv']), 'idx': put(o['idx']),
                       'tris': int(o['idx'].size // 3)})
    return meta, bytes(blob)


def write_obj(objs, path, mtl_name=None):
    with open(path, 'w') as f:
        f.write('# OnRush model export (onrush_viewer)\n')
        if mtl_name:
            f.write('mtllib %s\n' % mtl_name)
        base = 1
        for o in objs:
            f.write('o %s_%s\nusemtl %s\n' % (o['category'] or 'part', o['name'], o.get('mtl', 'm' + o['material'])))
            # engine space is left-handed with clockwise front faces: mirroring Z gives right-handed CCW (OBJ/Blender)
            P, N, UV = o['pos'] * (1, 1, -1), None if o['nrm'] is None else o['nrm'] * (1, 1, -1), o['uv']
            f.write(''.join('v %.5f %.5f %.5f\n' % tuple(v) for v in P))
            if UV is not None:
                f.write(''.join('vt %.5f %.5f\n' % (u, 1 - v) for u, v in UV))
            if N is not None:
                f.write(''.join('vn %.4f %.4f %.4f\n' % tuple(n) for n in N))
            T = o['idx'].reshape(-1, 3) + base
            if UV is not None and N is not None:
                f.write(''.join('f %d/%d/%d %d/%d/%d %d/%d/%d\n' % (a, a, a, b, b, b, c, c, c) for a, b, c in T))
            else:
                f.write(''.join('f %d %d %d\n' % (a, b, c) for a, b, c in T))
            base += len(P)
