#!/usr/bin/env python3
"""OnRush model viewer - local server.

  python server.py --game "C:\\path\\to\\OnRush" [--port 8765] [--open]

Reads the game's own dat packs (dat/index/dat.ndx + dat/*.dat) read-only and serves a web UI
(static/) on http://127.0.0.1:<port>/ . Nothing from the game is copied to disk, except what the
user explicitly saves or exports:
  - paint/livery/part edits of a vehicle preset -> <game>/mods/art/models/vehicles/vehicledefs/<name>.json
    (the launcher packs <game>/mods into mods_build at the next launch)
  - model exports -> <game>/exports/<name>.obj + .mtl + textures (.png)
"""
import argparse
import io
import json
import os
import re
import sys
import threading
import time
import urllib.parse
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

FROZEN = getattr(sys, 'frozen', False)            # running as OnRushViewer.exe (PyInstaller)
HERE = getattr(sys, '_MEIPASS', None) or os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'scripts'))
sys.path.insert(0, HERE)
import dat_tool  # noqa: E402
import ovmodel  # noqa: E402
import ovtex  # noqa: E402

STATIC = os.path.join(HERE, 'static')
MIME = {'.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8',
        '.png': 'image/png', '.json': 'application/json; charset=utf-8', '.svg': 'image/svg+xml'}
TEXT_EXT = ('.json', '.txt', '.cfg', '.csv', '.ini', '.xml', '.lua', '.inc', '.objects', '.layers')


def load_json(b):
    """json.loads that ignores trailing junk (two shipped vehicledefs have extra bytes after the object)."""
    t = b.decode('utf-8-sig') if isinstance(b, bytes) else b
    return json.JSONDecoder().raw_decode(t.lstrip())[0]


def bake_over(png, col):
    """PNG with alpha -> opaque PNG composited over a linear paint colour."""
    from PIL import Image
    im = Image.open(io.BytesIO(png)).convert('RGBA')
    bg = Image.new('RGBA', im.size, tuple(int(255 * c ** (1 / 2.2)) for c in col) + (255,))
    bg.alpha_composite(im)
    out = io.BytesIO()
    bg.convert('RGB').save(out, 'PNG')
    return out.getvalue()


def find_datdir(root):
    """The folder holding dat.ndx (index/dat.ndx or dat.ndx) for the known layouts:
    port/Xbox package root, Xbox 'Mount', PS4 dump ('data/dat'), or the dat folder itself."""
    for d in (root, os.path.join(root, 'dat'), os.path.join(root, 'Mount', 'dat'), os.path.join(root, 'data', 'dat')):
        if os.path.isfile(os.path.join(d, 'index', 'dat.ndx')) or os.path.isfile(os.path.join(d, 'dat.ndx')):
            return d
    return None


def platform_of(root, tag):
    if os.path.isfile(os.path.join(root, 'd3d12_x.dll')):
        return 'Xbox (port)'
    if os.path.isfile(os.path.join(root, 'eboot.bin')):
        return 'PS4'
    if tag == 232 or os.path.isfile(os.path.join(root, 'Mount', 'game_release_xbox.exe')):
        return 'Xbox'
    if tag == 587:
        return 'PS4'
    return 'Outra versão'


def resolve_source(folder):
    """folder -> {'root','datdir','extra','platform','label','tag','writable'} or None.
    Packs missing from the folder (e.g. a PS4 patch dump needs the base dump's packs) are looked up
    in sibling dumps of the same title (same name before the last '-')."""
    if not folder:
        return None
    root = os.path.abspath(folder)
    if os.path.basename(root).lower() in ('dat', 'data', 'mount'):
        root = os.path.dirname(root)
        if os.path.basename(root).lower() in ('data', 'mount'):
            root = os.path.dirname(root)
    datdir = find_datdir(root)
    if not datdir:
        return None
    ix = dat_tool.DatIndex(datdir)
    extra = []
    if len(ix._pack_paths) < len(set(b[0] for b in ix.blocks)):
        parent, name = os.path.split(root)
        stem = name.rsplit('-', 1)[0]
        for sib in sorted(os.listdir(parent)):
            sd = find_datdir(os.path.join(parent, sib))
            if sib != name and sib.rsplit('-', 1)[0] == stem and sd:
                extra.append(sd)
    tag = ix.header[9]
    plat = platform_of(root, tag)
    return {'root': root, 'datdir': datdir, 'extra': extra, 'platform': plat, 'tag': tag,
            'label': '%s - %s' % (plat, os.path.basename(root)),
            'writable': plat == 'Xbox (port)'}


class Store:
    def __init__(self, src):
        if isinstance(src, str):
            src = resolve_source(src)
        self.src = src
        self.game = src['root']
        self.writable = src['writable']
        self.ix = dat_tool.DatIndex(src['datdir'], src['extra'])
        self.lock = threading.Lock()
        self.files = [e for e in self.ix.entries if not e.is_dir]
        self.vehicle_paths = [e.path for e in self.files if e.path.startswith('art:models/vehicles/')]
        self.cache = {}
        self.cache_order = []

    # -- raw access (DatIndex keeps open file handles: serialize)
    def read(self, path):
        mp = self.mod_path(path)
        if mp and os.path.isfile(mp):
            with open(mp, 'rb') as f:
                return f.read()
        with self.lock:
            return self.ix.read(self.ix.by_path[path])

    def exists(self, path):
        return path in self.ix.by_path or (self.mod_path(path) and os.path.isfile(self.mod_path(path)))

    def mod_path(self, path):
        if ':' not in path or not self.writable:   # mods only exist for our port
            return None
        mount, rest = path.split(':', 1)
        if '..' in rest or mount not in ('art', 'code', 'audio'):
            return None
        return os.path.join(self.game, 'mods', mount, *rest.split('/'))

    def cached(self, key, fn, keep=24):
        v = self.cache.get(key)
        if v is None:
            v = fn()
            self.cache[key] = v
            self.cache_order.append(key)
            while len(self.cache_order) > keep:
                self.cache.pop(self.cache_order.pop(0), None)
        return v

    # -- tree / search
    def children(self, path):
        if path in ('', '.'):
            e = self.ix.entries[0]
        else:
            e = self.ix.by_path.get(path)
            if e is None:
                return []
        out = []
        c = e.child
        while c != -1:
            x = self.ix.entries[c]
            out.append({'path': x.path, 'name': x.name or x.path, 'dir': x.is_dir, 'size': x.size})
            c = x.next
        out.sort(key=lambda r: (not r['dir'], r['name'].lower()))
        return out

    def search(self, q, limit=400):
        q = q.lower().strip()
        terms = q.split()
        out = []
        for e in self.files:
            p = e.path.lower()
            if all(t in p for t in terms):
                out.append({'path': e.path, 'name': e.name, 'dir': False, 'size': e.size})
                if len(out) >= limit:
                    break
        return out

    # -- assets
    def texture_png(self, path, tier, maxsize):
        def make():
            t = ovtex.load(self.read, path, tier)
            im = ovtex.to_image(t)
            if maxsize and max(im.size) > maxsize:
                im.thumbnail((maxsize, maxsize))
            b = io.BytesIO()
            im.save(b, 'PNG', compress_level=1)
            return b.getvalue(), t
        return self.cached(('tex', path, tier, maxsize), make, 64)

    def texture_info(self, path):
        t = ovtex.parse(self.read(path))
        return {'w': t['w'], 'h': t['h'], 'mips': t['mips'], 'fmt': t['fmt'], 'full': t.get('full'),
                'tiers': t.get('tiers', 0), 'supported': t['fmt'] in ovtex.FORMATS}

    def model(self, path, lod):
        def make():
            g = ovmodel.Gso(self.read(path))
            objs = ovmodel.mesh_objects(g, None, lod, '', path)
            return objs
        return self.cached(('model', path, lod), make)

    def vehicle(self, name, vdef, lod):
        key = ('veh', name, json.dumps(vdef.get('swaps')), lod)
        return self.cached(key, lambda: ovmodel.assemble_vehicle(self.read, self.vehicle_paths, vdef, name, lod)[0])

    def vehicledefs(self):
        out = []
        for e in self.files:
            if e.path.startswith('art:models/vehicles/vehicledefs/') and e.path.endswith('.json'):
                name = e.name[:-5]
                out.append({'name': name, 'type': (ovmodel.vehicle_dir_of(name) or '?').split('_')[0],
                            'modded': bool(self.mod_path(e.path) and os.path.isfile(self.mod_path(e.path)))})
        out.sort(key=lambda r: r['name'])
        return out

    def vehicledef(self, name):
        path = 'art:models/vehicles/vehicledefs/%s.json' % name
        vd = load_json(self.read(path))
        orig = load_json(self.ix.read(self.ix.by_path[path])) if path in self.ix.by_path else None
        livery = 'art:textures/vehicles/liveries/%s.gtx' % name
        vd['_livery_texture'] = livery if self.exists(livery) and self.size_of(livery) > 1024 else None
        vd['_original'] = orig
        vd['_modded'] = bool(self.mod_path(path) and os.path.isfile(self.mod_path(path)))
        return vd

    def size_of(self, path):
        mp = self.mod_path(path)
        if mp and os.path.isfile(mp):
            return os.path.getsize(mp)
        e = self.ix.by_path.get(path)
        return e.size if e else 0

    def paints(self):
        def make():
            out = {}
            for e in self.files:
                if e.path.startswith('art:materials/car_paints/') and e.path.endswith('.json'):
                    try:
                        cp = load_json(self.read(e.path))['car_paint']
                        out[cp.get('name', e.name[:-5])] = cp
                    except Exception:
                        pass
            return out
        return self.cached(('paints',), make)

    def part_options(self, name):
        """for each swap slot, the swap numbers that exist for this vehicle"""
        veh = ovmodel.vehicle_dir_of(name)
        folder = 'art:models/vehicles/%s/' % veh
        res = {}
        for slot in ovmodel.SWAP_SLOTS:
            nums = set()
            rx = re.compile(r'^%s_%s(_[a-z]+)?_swp(\d+)\.gso$' % (re.escape(veh), re.escape(slot)), re.I)
            for p in self.vehicle_paths:
                if p.startswith(folder):
                    m = rx.match(p[len(folder):])
                    if m:
                        nums.add(int(m.group(2)))
            res[slot] = sorted(nums)
        return res

    def save_vehicledef(self, name, data):
        if not self.writable:
            raise ValueError('mods só podem ser salvos na versão do port (Xbox port)')
        if not re.match(r'^[A-Za-z0-9_]+$', name):
            raise ValueError('bad name')
        path = 'art:models/vehicles/vehicledefs/%s.json' % name
        clean = {k: v for k, v in data.items() if not k.startswith('_')}
        mp = self.mod_path(path)
        os.makedirs(os.path.dirname(mp), exist_ok=True)
        with open(mp, 'w', newline='\n') as f:
            json.dump(clean, f, indent=4, sort_keys=True)
        self.cache.clear()
        self.cache_order.clear()
        return mp

    def reset_vehicledef(self, name):
        mp = self.mod_path('art:models/vehicles/vehicledefs/%s.json' % name)
        if mp and os.path.isfile(mp):
            os.remove(mp)
            # drop the folders we created, up to (not including) <game>/mods
            top = os.path.join(self.game, 'mods')
            d = os.path.dirname(mp)
            while os.path.normcase(d) != os.path.normcase(top) and os.path.isdir(d) and not os.listdir(d):
                os.rmdir(d)
                d = os.path.dirname(d)
        self.cache.clear()
        self.cache_order.clear()

    def export(self, kind, name, lod, vdef=None):
        """write <game>/exports/<name>/<name>.obj + .mtl + textures"""
        if kind == 'vehicle':
            vdef = vdef or self.vehicledef(name)
            objs = self.vehicle(name, vdef, lod)
        else:
            objs = self.model(name, lod)
        base = re.sub(r'[^A-Za-z0-9_.-]', '_', name.split('/')[-1].replace('.gso', ''))
        if self.writable:
            outdir = os.path.join(self.game, 'exports', base)
        else:   # never write into a console dump / other build: Documents\OnRushViewer\exports\<platform>
            plat = re.sub(r'[^A-Za-z0-9]+', '_', self.src['platform']).strip('_')
            outdir = os.path.join(os.path.expanduser('~'), 'Documents', 'OnRushViewer', 'exports', plat, base)
        os.makedirs(outdir, exist_ok=True)
        paints = self.paints()
        mtl = []
        done_tex = {}
        livery = vdef.get('_livery_texture') if vdef else None
        for o in objs:
            key = '%s_%s' % (o['category'] or 'part', o['material'])
            o['mtl'] = key
            if any(m.startswith('newmtl %s\n' % key) for m in mtl):
                continue
            col, tex = (0.6, 0.6, 0.6), None
            tpl = o['template']
            if tpl.startswith('tyre'):
                col = (0.02, 0.02, 0.02)
            elif tpl.startswith('carbon'):
                col = (0.012, 0.012, 0.014)
            pk = ovmodel.PAINT_KEY.get(o['category'] or 'chassis')
            if vdef and pk and pk in vdef and tpl.startswith(('body_paint', 'body_fibre', 'metal_paint', 'metal_painted', 'wheel')):
                cp = paints.get(vdef[pk][0])
                if cp:
                    f = cp.get('metallicColour') or [0, 0, 0]
                    col = tuple(min(1.0, b + c) for b, c in zip(cp['baseColour'], f))   # same as the viewer
            if tpl.startswith('body_paint') and livery:
                tex = livery
            elif not tpl.startswith(('body_paint', 'body_fibre', 'metal_paint', 'wheel', 'tyre')):
                tex = next((t for t in o['textures'] if t.endswith('_c.gtx') and 'thin_film' not in t), None)
            m = 'newmtl %s\nKd %.4f %.4f %.4f\n' % (key, *[c ** (1 / 2.2) for c in col])
            if tex:
                m = 'newmtl %s\nKd 1 1 1\n' % key
                baked = tex == livery
                tkey = (tex, col) if baked else tex
                fn = done_tex.get(tkey)
                if not fn:
                    fn = tex.split('/')[-1].replace('.gtx', '.png')
                    if baked:   # livery = decals with alpha: bake them over the body paint (OBJ has no layers)
                        fn = fn.replace('.png', '_%02x%02x%02x.png' % tuple(int(255 * c ** (1 / 2.2)) for c in col))
                    try:
                        png, _ = self.texture_png(tex, None, 4096)
                        if baked:
                            png = bake_over(png, col)
                        with open(os.path.join(outdir, fn), 'wb') as f:
                            f.write(png)
                        done_tex[tkey] = fn
                    except Exception:
                        fn = None
                if fn:
                    m += 'map_Kd %s\n' % fn
            mtl.append(m)
        with open(os.path.join(outdir, base + '.mtl'), 'w') as f:
            f.write('\n'.join(mtl))
        ovmodel.write_obj(objs, os.path.join(outdir, base + '.obj'), base + '.mtl')
        return outdir


class Sources:
    """All known game folders; one is active. Stores load on first use."""
    def __init__(self):
        self.items = []        # resolved sources
        self.stores = {}
        self.active = 0
        self.lock = threading.Lock()

    def add(self, folder):
        src = resolve_source(folder)
        if not src:
            return None
        for i, x in enumerate(self.items):
            if os.path.normcase(x['root']) == os.path.normcase(src['root']):
                return i
        self.items.append(src)
        return len(self.items) - 1

    def store(self, i=None):
        i = self.active if i is None else i
        with self.lock:
            if i not in self.stores:
                self.stores[i] = Store(self.items[i])
            return self.stores[i]

    def listing(self):
        return [{'id': i, 'label': x['label'], 'platform': x['platform'], 'root': x['root'],
                 'writable': x['writable'], 'active': i == self.active} for i, x in enumerate(self.items)]

    def save(self):
        save_config({'sources': [x['root'] for x in self.items], 'active': self.items[self.active]['root']})


def ask_folder(title):
    import tkinter
    from tkinter import filedialog
    root = tkinter.Tk()
    root.withdraw()
    root.attributes('-topmost', True)
    d = filedialog.askdirectory(title=title)
    root.destroy()
    return d or None


class Handler(BaseHTTPRequestHandler):
    sources = None

    @property
    def store(self):
        return self.sources.store()
    server_version = 'OnRushViewer/0.1'

    def log_message(self, fmt, *a):
        pass

    def send(self, code, body, ctype='application/json; charset=utf-8', extra=None):
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode()
        elif isinstance(body, str):
            body = body.encode()
        self.send_response(code)
        self.send_header('Content-Type', ctype)
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Cache-Control', 'no-store')
        for k, v in (extra or {}).items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        u = urllib.parse.urlparse(self.path)
        q = {k: v[0] for k, v in urllib.parse.parse_qs(u.query).items()}
        s = self.store
        try:
            if not u.path.startswith('/api/'):
                rel = 'index.html' if u.path in ('/', '') else u.path.lstrip('/')
                fp = os.path.normpath(os.path.join(STATIC, rel))
                if not fp.startswith(STATIC) or not os.path.isfile(fp):
                    return self.send(404, {'error': 'not found'})
                with open(fp, 'rb') as f:
                    return self.send(200, f.read(), MIME.get(os.path.splitext(fp)[1], 'application/octet-stream'))
            ep = u.path[5:]
            if ep == 'info':
                return self.send(200, {'game': s.game, 'files': len(s.files), 'platform': s.src['platform'],
                                       'writable': s.writable, 'mods': os.path.join(s.game, 'mods')})
            if ep == 'sources':
                return self.send(200, self.sources.listing())
            if ep == 'tree':
                return self.send(200, s.children(q.get('path', '')))
            if ep == 'search':
                return self.send(200, s.search(q.get('q', '')))
            if ep == 'raw':
                p = q['path']
                data = s.read(p)
                if p.lower().endswith(TEXT_EXT):
                    return self.send(200, data, 'text/plain; charset=utf-8')
                return self.send(200, data, 'application/octet-stream')
            if ep == 'texture.png':
                tier = int(q['tier']) if q.get('tier') not in (None, '') else None
                png, _ = s.texture_png(q['path'], tier, int(q.get('max', 2048)))
                return self.send(200, png, 'image/png')
            if ep == 'texinfo':
                return self.send(200, s.texture_info(q['path']))
            if ep in ('model', 'model.bin'):
                objs = s.model(q['path'], int(q.get('lod', 0)))
                return self.mesh_reply(ep, objs)
            if ep in ('vehicle', 'vehicle.bin'):
                name = q['name']
                vd = json.loads(q['vdef']) if q.get('vdef') else s.vehicledef(name)
                objs = s.vehicle(name, vd, int(q.get('lod', 0)))
                return self.mesh_reply(ep, objs)
            if ep == 'vehicledefs':
                return self.send(200, s.vehicledefs())
            if ep == 'vehicledef':
                vd = s.vehicledef(q['name'])
                vd['_options'] = s.part_options(q['name'])
                return self.send(200, vd)
            if ep == 'paints':
                return self.send(200, s.paints())
            return self.send(404, {'error': 'unknown endpoint'})
        except KeyError as e:
            return self.send(404, {'error': 'not found: %s' % e})
        except Exception as e:
            import traceback
            traceback.print_exc()
            return self.send(500, {'error': '%s: %s' % (type(e).__name__, e)})

    def mesh_reply(self, ep, objs):
        meta, blob = ovmodel.pack(objs)
        if ep.endswith('.bin'):
            return self.send(200, blob, 'application/octet-stream')
        return self.send(200, {'objects': meta, 'bytes': len(blob)})

    def do_POST(self):
        u = urllib.parse.urlparse(self.path)
        n = int(self.headers.get('Content-Length', 0))
        body = json.loads(self.rfile.read(n) or b'{}')
        try:
            if u.path == '/api/source':
                i = int(body['id'])
                self.sources.store(i)              # load before switching
                self.sources.active = i
                self.sources.save()
                return self.send(200, {'ok': True})
            if u.path == '/api/add_source':
                d = body.get('path') or ask_folder('OnRush Viewer - escolha a pasta de uma versão do jogo')
                if not d:
                    return self.send(200, {'cancelled': True})
                i = self.sources.add(d)
                if i is None:
                    return self.send(200, {'error': 'Essa pasta não tem os arquivos do jogo (dat.ndx).'})
                self.sources.store(i)
                self.sources.active = i
                self.sources.save()
                return self.send(200, {'ok': True})
            s = self.store
            if u.path == '/api/save_vehicledef':
                mp = s.save_vehicledef(body['name'], body['vdef'])
                return self.send(200, {'saved': mp})
            if u.path == '/api/reset_vehicledef':
                s.reset_vehicledef(body['name'])
                return self.send(200, {'ok': True})
            if u.path == '/api/export':
                out = s.export(body['kind'], body['name'], int(body.get('lod', 0)), body.get('vdef'))
                return self.send(200, {'folder': out})
            return self.send(404, {'error': 'unknown endpoint'})
        except Exception as e:
            import traceback
            traceback.print_exc()
            return self.send(500, {'error': '%s: %s' % (type(e).__name__, e)})


CONFIG = os.path.join(os.environ.get('APPDATA') or os.path.expanduser('~'), 'OnRushViewer', 'config.json')


def load_config():
    try:
        with open(CONFIG, encoding='utf-8') as f:
            c = json.load(f)
    except Exception:
        return {}
    if 'game' in c and 'sources' not in c:      # old format
        c = {'sources': [c['game']], 'active': c['game']}
    return c


def save_config(c):
    try:
        os.makedirs(os.path.dirname(CONFIG), exist_ok=True)
        with open(CONFIG, 'w', encoding='utf-8') as f:
            json.dump(c, f, indent=2)
    except OSError:
        pass


def collect_sources(args_games):
    """--game folders, else the exe's folder / its parent / the current folder, plus the folders
    remembered in %APPDATA%/OnRushViewer/config.json. Asks with a dialog when nothing is found."""
    srcs = Sources()
    cfg = load_config()
    first = None
    for g in args_games or []:
        i = srcs.add(g)
        if i is None:
            print('Sem arquivos do jogo em:', g, flush=True)
        elif first is None:
            first = i
    if not args_games:
        exe_dir = os.path.dirname(os.path.abspath(sys.executable if FROZEN else __file__))
        for c in (exe_dir, os.path.dirname(exe_dir), os.getcwd()):
            i = srcs.add(c) if find_datdir(c) else None
            if i is not None and first is None:
                first = i
    for c in cfg.get('sources', []):
        if os.path.isdir(c):
            i = srcs.add(c)
            if i is not None and first is None and not args_games and \
                    os.path.normcase(c) == os.path.normcase(cfg.get('active', '')):
                first = i
    if not srcs.items:
        try:
            while True:
                d = ask_folder('OnRush Viewer - escolha a pasta do jogo')
                if not d:
                    return None
                if srcs.add(d) is not None:
                    break
                from tkinter import messagebox
                messagebox.showerror('OnRush Viewer', 'Essa pasta não tem os arquivos do jogo (dat.ndx).')
        except Exception:
            return None
    srcs.active = first or 0
    srcs.save()
    return srcs


def already_running(port):
    """True if an OnRush viewer already answers on this port."""
    import urllib.request
    try:
        with urllib.request.urlopen('http://127.0.0.1:%d/api/info' % port, timeout=1) as r:
            return r.status == 200
    except Exception:
        return False


def main():
    ap = argparse.ArgumentParser(description='OnRush Viewer')
    ap.add_argument('--game', action='append', help='game folder (repeat for more versions); default: next to the exe, '
                    'the folders used before, or asked once')
    ap.add_argument('--port', type=int, default=8765)
    ap.add_argument('--open', action='store_true', help='open the browser (default for the exe)')
    ap.add_argument('--no-open', action='store_true')
    a = ap.parse_args()
    open_browser = (a.open or FROZEN) and not a.no_open
    url = 'http://127.0.0.1:%d/' % a.port
    if already_running(a.port):
        print('O visualizador já está aberto em', url, flush=True)
        if open_browser:
            webbrowser.open(url)
        return
    srcs = collect_sources(a.game)
    if not srcs:
        print('Pasta do jogo não encontrada. Use --game "C:\\caminho\\do\\OnRush".', flush=True)
        if FROZEN:
            input('Enter para sair...')
        sys.exit(1)
    for x in srcs.listing():
        print(' %s %s  (%s)' % ('*' if x['active'] else ' ', x['label'], x['root']), flush=True)
    t = time.time()
    Handler.sources = srcs
    st = srcs.store()
    print('índice: %d arquivos (%.1f s)' % (len(st.files), time.time() - t), flush=True)
    srv = ThreadingHTTPServer(('127.0.0.1', a.port), Handler)
    print('Aberto em', url, '- feche esta janela para encerrar.', flush=True)
    if open_browser:
        webbrowser.open(url)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == '__main__':
    main()
