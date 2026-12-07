"""Assemble a whole car from its .gso parts, export one .obj and render preview PNGs.
usage: gso_car.py GSODIR CAR PARTS OUTDIR
  GSODIR = folder with <car>/<car>.gso etc. (extract with: dat_tool.py extract DAT "art:models/vehicles/car_01/*" -o X; GSODIR = X/art/models/vehicles)
  PARTS  = comma list of swap parts, e.g. body_shell_swp01,wheel_fl_swp01,wheel_fr_swp01,wheel_bl_swp01,wheel_br_swp01
  Writes OUTDIR/<car>.obj and three preview PNGs (numpy + Pillow software renderer).
"""
import os
import sys
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gso_tool import Gso


def mesh_tris(g, lod='LOD0', want=None):
    """yield (name, mat, V[n,3], N[n,3], T[m,3])"""
    cache = {}
    for m in g.meshes:
        nm = m['name'].split(':')[-1]
        if not nm.upper().endswith(lod):
            continue
        if want and not want(nm):
            continue
        for s in m['subs']:
            if s['topo'] != 3 or s['vb'] not in g.vbs or s['ib'] not in g.ibs:
                continue
            if s['vb'] not in cache:
                v = g.vertices(s['vb'])
                cache[s['vb']] = (np.array(v[1], np.float32), np.array([x[:3] for x in v[2]], np.float32))
            P, N = cache[s['vb']]
            idx = np.array(g.indices(s['ib'], s['start'], s['count']), np.int64).reshape(-1, 3)
            used, inv = np.unique(idx, return_inverse=True)
            yield nm, s['mat'], P[used], N[used], inv.reshape(-1, 3)


def bbox_center(g, name):
    for nm, mat, V, N, T in mesh_tris(g, want=lambda n: n.upper().startswith(name)):
        return (V.min(0) + V.max(0)) / 2
    return None


ROWVEC = True


def world_xforms(g):
    from gso_tool import hierarchy
    H = hierarchy(g)
    W = {}
    cache = [None] * len(H)
    def get(i):
        if cache[i] is not None:
            return cache[i]
        n, p, R, t = H[i]
        if i == 0 or p == i:
            cache[i] = (R, t)
        else:
            PR, Pt = get(p)
            if ROWVEC:   # v' = v @ R + t
                cache[i] = (R @ PR, t @ PR + Pt)
            else:        # v' = R v + t
                cache[i] = (PR @ R, PR @ t + Pt)
        return cache[i]
    for i in range(len(H)):
        W[H[i][0].upper()] = get(i)
    return W


def apply(V, N, x):
    R, t = x
    if ROWVEC:
        return V @ R + t, N @ R
    return V @ R.T + t, N @ R.T


import re
def node_of(nm):
    nm = re.sub(r'_LOD\d+$', '', nm.upper())
    return re.sub(r'_SWP\d+', '', nm)


def build(gdir, car, parts):
    base = Gso(open(os.path.join(gdir, car, car + '.gso'), 'rb').read())
    W = world_xforms(base)
    objs = []
    missing = set()
    for nm, mat, V, N, T in mesh_tris(base):
        if nm.upper().startswith(('BODY_SIMPLE', 'BODY_COL')):
            continue
        x = W.get(node_of(nm)) or W.get(node_of(nm).replace('_INNER', ''))
        if x is None:
            missing.add(nm); continue
        V2, N2 = apply(V, N, x)
        objs.append((car + ':' + nm, mat, V2, N2, T))
    for part in parts:
        f = os.path.join(gdir, car, '%s_%s.gso' % (car, part))
        g = Gso(open(f, 'rb').read())
        for nm, mat, V, N, T in mesh_tris(g):
            x = W.get(node_of(nm)) or W.get(node_of(nm).replace('_INNER', ''))
            if x is None:
                missing.add(nm); x = (np.eye(3), np.zeros(3))
            V2, N2 = apply(V, N, x)
            objs.append((part + ':' + nm, mat, V2, N2, T))
    if missing:
        print('no node for', sorted(missing))
    return objs


def write_obj(objs, path):
    with open(path, 'w') as f:
        f.write('# OnRush car export (gso_tool)\n')
        base = 1
        for nm, mat, V, N, T in objs:
            f.write('o %s\nusemtl m%016x\n' % (nm.replace(':', '_'), mat))
            f.write(''.join('v %.5f %.5f %.5f\n' % tuple(v) for v in V))
            f.write(''.join('vn %.4f %.4f %.4f\n' % tuple(n) for n in N))
            f.write(''.join('f %d//%d %d//%d %d//%d\n' % (a, a, b, b, c, c) for a, b, c in (T + base)))
            base += len(V)


def render(objs, path, yaw=35.0, pitch=18.0, W=1280, H=800):
    rng = np.random.default_rng(7)
    mats = {}
    allV = np.concatenate([o[2] for o in objs])
    center = (allV.min(0) + allV.max(0)) / 2
    radius = np.linalg.norm(allV.max(0) - allV.min(0)) / 2
    cy, sy = np.cos(np.radians(yaw)), np.sin(np.radians(yaw))
    cp, sp = np.cos(np.radians(pitch)), np.sin(np.radians(pitch))
    Ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    Rx = np.array([[1, 0, 0], [0, cp, sp], [0, -sp, cp]])
    R = Rx @ Ry
    scale = 1.25 * min(W, H) / (2 * radius)
    zbuf = np.full((H, W), np.inf, np.float32)
    img = np.zeros((H, W, 3), np.float32)
    light = np.array([0.4, 0.8, -0.45]); light /= np.linalg.norm(light)
    for nm, mat, V, N, T in objs:
        if mat not in mats:
            mats[mat] = rng.uniform(0.35, 0.95, 3)
        col = mats[mat]
        P = (V - center) @ R.T
        Nn = N @ R.T
        sx = W / 2 + P[:, 0] * scale
        syy = H / 2 - P[:, 1] * scale
        z = P[:, 2]
        tri = T
        x0, x1, x2 = sx[tri[:, 0]], sx[tri[:, 1]], sx[tri[:, 2]]
        y0, y1, y2 = syy[tri[:, 0]], syy[tri[:, 1]], syy[tri[:, 2]]
        # face normal (camera space) for shading
        a = P[tri[:, 1]] - P[tri[:, 0]]; b = P[tri[:, 2]] - P[tri[:, 0]]
        fn = np.cross(a, b); ln = np.linalg.norm(fn, axis=1) + 1e-12; fn /= ln[:, None]
        vn = Nn[tri].mean(1); vn /= (np.linalg.norm(vn, axis=1) + 1e-9)[:, None]
        shade = 0.25 + 0.75 * np.abs(vn @ light)
        for i in range(len(tri)):
            xa = (x0[i], x1[i], x2[i]); ya = (y0[i], y1[i], y2[i])
            minx = max(int(np.floor(min(xa))), 0); maxx = min(int(np.ceil(max(xa))), W - 1)
            miny = max(int(np.floor(min(ya))), 0); maxy = min(int(np.ceil(max(ya))), H - 1)
            if minx > maxx or miny > maxy:
                continue
            X, Y = np.meshgrid(np.arange(minx, maxx + 1) + 0.5, np.arange(miny, maxy + 1) + 0.5)
            d = (y1[i] - y2[i]) * (x0[i] - x2[i]) + (x2[i] - x1[i]) * (y0[i] - y2[i])
            if abs(d) < 1e-9:
                continue
            w0 = ((y1[i] - y2[i]) * (X - x2[i]) + (x2[i] - x1[i]) * (Y - y2[i])) / d
            w1 = ((y2[i] - y0[i]) * (X - x2[i]) + (x0[i] - x2[i]) * (Y - y2[i])) / d
            w2 = 1 - w0 - w1
            m = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
            if not m.any():
                continue
            zz = w0 * z[tri[i, 0]] + w1 * z[tri[i, 1]] + w2 * z[tri[i, 2]]
            sub = zbuf[miny:maxy + 1, minx:maxx + 1]
            upd = m & (zz < sub)
            sub[upd] = zz[upd]
            img[miny:maxy + 1, minx:maxx + 1][upd] = col * shade[i]
    bg = np.isinf(zbuf)
    img[bg] = (0.12, 0.13, 0.16)
    Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8)).save(path)


if __name__ == '__main__':
    gdir, car, parts, out = sys.argv[1], sys.argv[2], sys.argv[3].split(','), sys.argv[4]
    os.makedirs(out, exist_ok=True)
    if os.environ.get('COLVEC'):
        globals()['ROWVEC'] = False
    objs = build(gdir, car, parts)
    print('objects', len(objs), 'tris', sum(len(o[4]) for o in objs), 'verts', sum(len(o[2]) for o in objs))
    write_obj(objs, os.path.join(out, car + '.obj'))
    for i, (yw, pt) in enumerate([(35, 15), (-120, 20), (90, 0)]):
        render(objs, os.path.join(out, '%s_view%d.png' % (car, i)), yw, pt)
        print('rendered', i)
