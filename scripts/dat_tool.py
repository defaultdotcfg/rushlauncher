#!/usr/bin/env python3
"""ONRUSH (EGO engine) dat/*.dat + dat/index/dat.ndx reader.

Format (little-endian), worked out from the Xbox and PS4 builds:

  dat.ndx  (loader: game_release_xbox.exe 0x140075790, opened from "dat:index/dat.ndx")
    header   0x30 bytes: u32 0, u32 0, u32 version(5), u32 node_count, u32 block_count,
             u32 block_size(0x20000), u32 ?, u32 ?, u32 pack_count(59),
             u32 build tag (232 Xbox / 587 PS4), u64 string_pool_size
    nodes    node_count x 56 bytes from 0x30 (node 0 is the root "."):
               u64  path_off   offset of the full path ("art:textures/x.gtx") in the string pool
               u64  hash       first 8 bytes (little-endian) of MD5(full path) -- see path_hash()
               u64  name_off   offset of the bare name in the string pool
               u32  size       uncompressed file size (0 for directories)
               u32  block      first global block index (0xFFFFFFFF for directories)
               u32  offset     byte offset inside the first decompressed block
               i32  parent     parent node index (-1 for root)
               i32  next       next sibling node index (-1 = none)
               i32  child      first child node index (-1 = none / file)
               u64  flags      byte0 = 1 for a directory (root included), 0 for a file;
                               bytes 1..7 = a per-build constant (same for every node)
    blocks   block_count x 12 bytes: u32 pack, u32 offset_in_pack, u32 compressed_size
    packs    pack_count x u64: offset of the pack name in the string pool
    strings  NUL-terminated names (string_pool_size bytes).
  Nothing is checksummed. At load the game builds its own lookup table keyed by
  FNV-1a 64 of the lower-cased path (10000 buckets, exe 0x140073160); the number of pack
  handles is max(block.pack)+1, and packs are opened on first use as "dat:<name>.dat"
  (exe 0x1400754b0), i.e. fopen("./dat/<name>.dat").

  Textures (.gtx, and their .gmp "tier" mips) are "OVE" containers holding a PXLB (gtx) or
  PMIB (gmp) chunk; pixel data is linear BC7 (format id 43) with a normal mip chain.
  The .gtx holds the lower mips; _tier1.gmp / _tier2.gmp hold the 2x / 4x top levels.
  The texture's own hash is FNV-1a 64 of its bare name. See read_texture().

  <n>_<NAME>.dat
    Concatenated LZ4 *block* format chunks (no frame header). Every block decompresses to
    block_size bytes (the last block of a run may be shorter). A file is the byte range
    [offset, offset+size) of the concatenation of blocks block, block+1, ...

Directories are trees, so a directory's files are the chain child -> next -> next.
Paths use the engine's mount prefixes: "art:", "exe-xbox:", "exe-ps4:", ...

The index lists the files of every platform (PS, XB, WIN, HI packs), even when the build
ships only some of those packs; extracting an entry whose pack is missing fails cleanly.

Usage:
  dat_tool.py info    DATDIR
  dat_tool.py list    DATDIR [--grep TEXT] [--pack TEXT] [--csv OUT]
  dat_tool.py extract DATDIR PATTERN [-o OUTDIR]     (PATTERN = exact path or fnmatch glob)
  dat_tool.py cat     DATDIR PATH > file
  dat_tool.py diff    DATDIR_A DATDIR_B [--csv OUT]  (status: only_a/only_b/size/content/
                                                      moved/unknown = pack missing)
  dat_tool.py texture DATDIR PATH.gtx -o OUT.png|OUT.dds [--tier 0|1|2]
                      (png needs Pillow; tier 1/2 takes the top level from the .gmp)
  dat_tool.py hash    PATH...                         (index hash of a path)
  dat_tool.py mod     DATDIR MODDIR -o OUTDIR [--pack-name 59_MODS]
                      MODDIR holds files by engine path (code/metagame/lootItems.json =
                      code:metagame/lootItems.json). Writes OUTDIR/index/dat.ndx (the base index
                      plus one pack) and OUTDIR/59_MODS.dat. Existing files are redirected to the
                      new pack; new files get new nodes. The game opens ./dat/index/dat.ndx and
                      ./dat/<pack>.dat through fopen (hooked in d3d12_x), so the port only has to
                      send those two names to OUTDIR.
DATDIR is the folder holding the .dat packs (with index/dat.ndx, or dat.ndx beside them).
A patch folder (e.g. PS4 CUSA09559-5.00) only holds the changed packs: pass the base game's
folder with --packs BASEDIR (before the sub-command), or --other-packs for diff's 2nd build.
"""
import argparse
import csv
import fnmatch
import hashlib
import io
import os
import struct
import sys


def path_hash(path):
    """dat.ndx node hash: low 8 bytes of MD5 of the full path, e.g. "art:readme.txt"."""
    return struct.unpack("<Q", hashlib.md5(path.encode("utf-8")).digest()[:8])[0]


def fnv1a64(data):
    h = 0xCBF29CE484222325
    for c in data:
        h = ((h ^ c) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


BC7_FORMAT_ID = 43


def parse_texture(d):
    """Parse a .gtx (PXLB) or .gmp (PMIB) file. Returns a dict with w, h, mips, fmt,
    data (the pixel bytes) and, for .gtx, full=(W, H, mips) and tiers."""
    if d[:4] != b" OVE":
        raise ValueError("not an OVE container")
    o = 0x5C
    tag = d[o:o + 4]
    o += 4
    n = struct.unpack_from("<I", d, o)[0]
    o += 4
    name = d[o:o + n].decode("utf-8", "replace")
    o += n
    t = {"tag": tag.decode(), "name": name}
    if tag == b"BPIM":                # .gmp
        ver, h, _, w, hh, dep, mips, fmt, _ = struct.unpack_from("<IQIIIIIIQ", d, o)
        o += 44
        o += 1 + d[o]                 # own name
        o += 8                        # parent texture hash
        t["parent"] = d[o + 1:o + 1 + d[o]].decode("utf-8", "replace")
        o += 1 + d[o]
        size = struct.unpack_from("<I", d, o)[0]
        o += 4
    elif tag == b"BLXP":              # .gtx
        ver, h, _, w, hh, dep, mips, fmt, _ = struct.unpack_from("<IQQIIIIIQ", d, o)
        o += 48
        o += 1 + d[o]                 # name
        t["dir"] = d[o + 1:o + 1 + d[o]].decode("utf-8", "replace")
        o += 1 + d[o]
        fm, fw, fh, fd, tiers, _, size = struct.unpack_from("<7I", d, o)
        o += 28
        t["full"] = (fw, fh, fm)
        t["tiers"] = tiers
    else:
        raise ValueError("unknown texture chunk %r" % tag)
    t.update(hash=h, w=w, h=hh, depth=dep, mips=mips, fmt=fmt, data=d[o:o + size])
    return t


def bc7_dds(w, h, mips, data):
    """Wrap BC7 data in a DX10 DDS file."""
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x80000 | (0x20000 if mips > 1 else 0)
    hdr = struct.pack("<4s7I44x", b"DDS ", 124, flags, h, w, ((w + 3) // 4) * ((h + 3) // 4) * 16,
                      0, mips)
    hdr += struct.pack("<8I", 32, 4, 0x30315844, 0, 0, 0, 0, 0)          # "DX10" pixel format
    hdr += struct.pack("<5I", 0x1000 | (0x400008 if mips > 1 else 0), 0, 0, 0, 0)
    hdr += struct.pack("<5I", 98, 3, 0, 1, 0)                            # BC7_UNORM, 2D
    return hdr + data


def lz4_block_decompress(src, expected=None):
    """Decompress one raw LZ4 block (no frame)."""
    out = bytearray()
    i, n = 0, len(src)
    while i < n:
        token = src[i]
        i += 1
        lit = token >> 4
        if lit == 15:
            while True:
                b = src[i]
                i += 1
                lit += b
                if b != 255:
                    break
        out += src[i:i + lit]
        i += lit
        if i >= n:
            break
        off = src[i] | (src[i + 1] << 8)
        i += 2
        if off == 0 or off > len(out):
            raise ValueError("corrupt LZ4 block (offset %d, out %d)" % (off, len(out)))
        mlen = token & 15
        if mlen == 15:
            while True:
                b = src[i]
                i += 1
                mlen += b
                if b != 255:
                    break
        mlen += 4
        start = len(out) - off
        if off >= mlen:
            out += out[start:start + mlen]
        else:
            pat = bytes(out[start:])
            reps, rem = divmod(mlen, off)
            out += pat * reps + pat[:rem]
    if expected is not None and len(out) != expected:
        raise ValueError("LZ4 block size %d, expected %d" % (len(out), expected))
    return bytes(out)


def lz4_block_compress(src):
    """Greedy LZ4 block compressor (valid for any input; ratio is modest)."""
    n = len(src)
    out = bytearray()

    def emit(lit, off=0, mlen=0):
        ll = len(lit)
        ml = mlen - 4 if mlen else 0
        out.append((min(ll, 15) << 4) | (min(ml, 15) if mlen else 0))
        if ll >= 15:
            r = ll - 15
            while r >= 255:
                out.append(255)
                r -= 255
            out.append(r)
        out.extend(lit)
        if mlen:
            out.extend((off & 0xFF, off >> 8))
            if ml >= 15:
                r = ml - 15
                while r >= 255:
                    out.append(255)
                    r -= 255
                out.append(r)

    table = {}
    i = anchor = 0
    limit = n - 12          # LZ4 rule: the last match starts >= 12 bytes before the end
    while i < limit:
        key = src[i:i + 4]
        cand = table.get(key)
        table[key] = i
        if cand is not None and i - cand <= 0xFFFF:
            m = 4
            maxm = n - 5 - i  # the last 5 bytes stay literals
            while m < maxm and src[cand + m] == src[i + m]:
                m += 1
            emit(src[anchor:i], i - cand, m)
            i += m
            anchor = i
        else:
            i += 1
    emit(src[anchor:])
    return bytes(out)


class Entry:
    __slots__ = ("index", "path", "name", "hash", "flags", "size", "block", "offset",
                 "parent", "next", "child")

    @property
    def is_dir(self):
        return self.block == 0xFFFFFFFF


class DatIndex:
    def __init__(self, datdir, extra_dirs=()):
        self.datdir = datdir
        self.pack_dirs = [datdir] + [d for d in extra_dirs if d]
        ndx = os.path.join(datdir, "index", "dat.ndx")
        if not os.path.exists(ndx):
            ndx = os.path.join(datdir, "dat.ndx")
        with open(ndx, "rb") as f:
            d = f.read()
        self.raw = d
        h = struct.unpack_from("<10I", d, 0)
        self.header = h
        self.version, nn, nb, self.block_size, _, _, npk, self.build_tag = h[2:]
        node_off = 0x30
        blk_off = node_off + 56 * nn
        pack_off = blk_off + 12 * nb
        str_off = pack_off + 8 * npk
        self.flags_const = struct.unpack_from("<Q", d, node_off + 48)[0] & ~0xFF

        def s(o):
            e = d.index(b"\0", str_off + o)
            return d[str_off + o:e].decode("utf-8", "replace")

        self.pack_names = [s(o) for o in struct.unpack_from("<%dQ" % npk, d, pack_off)]
        self.blocks = [struct.unpack_from("<3I", d, blk_off + 12 * i) for i in range(nb)]
        self.entries = []
        for i in range(nn):
            po, hs, no, sz, bl, of, pa, nx, ch, fl = struct.unpack_from(
                "<QQQIIIiiiQ", d, node_off + 56 * i)
            e = Entry()
            e.index, e.flags, e.hash = i, fl, hs
            e.path = s(po)
            e.name = s(no)
            e.size, e.block, e.offset, e.parent, e.next, e.child = sz, bl, of, pa, nx, ch
            self.entries.append(e)
        self.by_path = {e.path: e for e in self.entries}
        self._pack_files = {}
        self._pack_paths = self._find_pack_files()

    def _find_pack_files(self):
        present = {}
        for d in reversed(self.pack_dirs):   # earlier dirs win
            for f in os.listdir(d):
                if f.lower().endswith(".dat"):
                    present[f.lower()] = os.path.join(d, f)
        paths = {}
        for i, n in enumerate(self.pack_names):
            f = present.get((n + ".dat").lower())
            if f:
                paths[i] = f
        return paths

    def has_pack(self, pack):
        return pack in self._pack_paths

    def files(self):
        return [e for e in self.entries if not e.is_dir]

    def pack_of(self, e):
        return self.blocks[e.block][0] if not e.is_dir and e.block < len(self.blocks) else None

    def blocks_of(self, e):
        """Global block indices covering the entry's bytes."""
        if e.is_dir:
            return []
        if e.size == 0:
            return []
        end = e.offset + e.size
        n = (end + self.block_size - 1) // self.block_size
        return list(range(e.block, e.block + n))

    def raw_block(self, bi):
        pack, off, csz = self.blocks[bi]
        p = self._pack_paths.get(pack)
        if p is None:
            raise FileNotFoundError("pack %s (#%d) is not in %s"
                                    % (self.pack_names[pack], pack, self.pack_dirs))
        f = self._pack_files.get(pack)
        if f is None:
            f = self._pack_files[pack] = open(p, "rb")
        f.seek(off)
        return f.read(csz)

    def block(self, bi, need=None):
        raw = self.raw_block(bi)
        if len(raw) == self.block_size and need == self.block_size:
            # A block stored without compression would be exactly block_size bytes.
            try:
                return lz4_block_decompress(raw, self.block_size)
            except (ValueError, IndexError):
                return raw
        return lz4_block_decompress(raw)

    def read(self, e):
        if e.is_dir:
            raise IsADirectoryError(e.path)
        out = bytearray()
        pos, left, bi = e.offset, e.size, e.block
        while left > 0:
            data = self.block(bi)
            chunk = data[pos:pos + left]
            if not chunk:
                raise ValueError("block %d too short for %s" % (bi, e.path))
            out += chunk
            left -= len(chunk)
            pos = 0
            bi += 1
        return bytes(out)

    def close(self):
        for f in self._pack_files.values():
            f.close()
        self._pack_files.clear()


def cmd_info(ix, a):
    h = ix.header
    print("version %d  nodes %d  blocks %d  block_size %#x  packs %d  build_tag %d"
          % (ix.version, h[3], h[4], ix.block_size, h[8], ix.build_tag))
    print("header u32[6..7] = %#x %d   flags const = %#018x" % (h[6], h[7], ix.flags_const))
    bad = sum(1 for e in ix.entries if path_hash(e.path) != e.hash)
    print("node hashes matching MD5(path): %d / %d" % (len(ix.entries) - bad, len(ix.entries)))
    cnt = {}
    for e in ix.files():
        p = ix.pack_of(e)
        c = cnt.setdefault(p, [0, 0])
        c[0] += 1
        c[1] += e.size
    for i, n in enumerate(ix.pack_names):
        c = cnt.get(i, [0, 0])
        print("%2d %-16s %s files %7d  %8.1f MB" % (i, n, "present" if ix.has_pack(i) else "missing",
                                                    c[0], c[1] / 1e6))


def cmd_list(ix, a):
    rows = []
    for e in ix.files():
        p = ix.pack_of(e)
        pn = ix.pack_names[p]
        if a.grep and a.grep.lower() not in e.path.lower():
            continue
        if a.pack and a.pack.lower() not in pn.lower():
            continue
        rows.append((e.path, e.size, pn, e.block, e.offset, "%016x" % e.hash))
    if a.csv:
        with open(a.csv, "w", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            w.writerow(["path", "size", "pack", "block", "offset", "hash"])
            w.writerows(rows)
        print("%d entries -> %s" % (len(rows), a.csv))
    else:
        for r in rows:
            print("%-14s %10d  %s" % (r[2], r[1], r[0]))


def safe_out_path(outdir, path):
    rel = path.replace(":", "/").replace("\\", "/")
    parts = [p for p in rel.split("/") if p not in ("", ".", "..")]
    return os.path.join(outdir, *parts)


def cmd_extract(ix, a):
    pat = a.pattern
    if pat in ix.by_path:
        sel = [ix.by_path[pat]]
    else:
        sel = [e for e in ix.files() if fnmatch.fnmatchcase(e.path, pat)]
    n = 0
    for e in sel:
        if e.is_dir:
            continue
        p = ix.pack_of(e)
        if not ix.has_pack(p):
            print("skip (pack %s missing): %s" % (ix.pack_names[p], e.path), file=sys.stderr)
            continue
        dst = safe_out_path(a.out, e.path)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, "wb") as f:
            f.write(ix.read(e))
        n += 1
    print("extracted %d of %d matching entries -> %s" % (n, len(sel), a.out))


def cmd_cat(ix, a):
    e = ix.by_path[a.path]
    sys.stdout.buffer.write(ix.read(e))


def same_pack_files(a, b, pa, pb):
    """Cheap test that two pack files are identical (size + head/tail 1 MB)."""
    fa, fb = a._pack_paths.get(pa), b._pack_paths.get(pb)
    if not fa or not fb or os.path.getsize(fa) != os.path.getsize(fb):
        return False
    with open(fa, "rb") as x, open(fb, "rb") as y:
        if x.read(1 << 20) != y.read(1 << 20):
            return False
        tail = max(0, os.path.getsize(fa) - (1 << 20))
        x.seek(tail)
        y.seek(tail)
        return x.read() == y.read()


def cmd_diff(a_ix, a):
    b_ix = DatIndex(a.other, a.other_packs or ())
    ident = {}
    for i, n in enumerate(a_ix.pack_names):
        j = b_ix.pack_names.index(n) if n in b_ix.pack_names else None
        ident[i] = j is not None and same_pack_files(a_ix, b_ix, i, j)
    rows = []
    fa = {e.path: e for e in a_ix.files()}
    fb = {e.path: e for e in b_ix.files()}
    for p in sorted(set(fa) | set(fb)):
        ea, eb = fa.get(p), fb.get(p)
        if ea is None or eb is None:
            e, ix = (ea, a_ix) if ea else (eb, b_ix)
            rows.append(("only_a" if ea else "only_b", p, ea.size if ea else "",
                         eb.size if eb else "", ix.pack_names[ix.pack_of(e)] if ea else "",
                         "" if ea else ix.pack_names[ix.pack_of(e)]))
            continue
        pna, pnb = a_ix.pack_names[a_ix.pack_of(ea)], b_ix.pack_names[b_ix.pack_of(eb)]
        status = None
        if ea.size != eb.size:
            status = "size"
        elif ea.size == 0:
            status = "same"
        else:
            ra = [a_ix.blocks[i] for i in a_ix.blocks_of(ea)]
            rb = [b_ix.blocks[i] for i in b_ix.blocks_of(eb)]
            if (ea.offset == eb.offset and len(ra) == len(rb)
                    and all(x[1:] == y[1:] and a_ix.pack_names[x[0]] == b_ix.pack_names[y[0]]
                            and ident.get(x[0]) for x, y in zip(ra, rb))):
                status = "same"
            elif a_ix.has_pack(a_ix.pack_of(ea)) and b_ix.has_pack(b_ix.pack_of(eb)):
                ba, bb = a_ix.blocks_of(ea), b_ix.blocks_of(eb)
                if (ea.offset == eb.offset and len(ba) == len(bb)
                        and all(a_ix.raw_block(x) == b_ix.raw_block(y) for x, y in zip(ba, bb))):
                    status = "same"
                else:
                    status = "same" if a_ix.read(ea) == b_ix.read(eb) else "content"
            else:
                status = "unknown"   # a pack is missing, cannot compare bytes
        if status != "same" or pna != pnb:
            rows.append((status if pna == pnb or status != "same" else "moved", p,
                         ea.size, eb.size, pna, pnb))
    with open(a.csv, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["status", "path", "size_a", "size_b", "pack_a", "pack_b"])
        w.writerows(rows)
    from collections import Counter
    print(Counter(r[0] for r in rows), "->", a.csv)
    b_ix.close()


def read_texture(ix, path, tier=0):
    """Return (w, h, mips, bc7_data) for a .gtx entry; tier 1/2 = top level from the .gmp."""
    t = parse_texture(ix.read(ix.by_path[path]))
    if t["fmt"] != BC7_FORMAT_ID:
        raise ValueError("texture format %d is not BC7 (43); not supported yet" % t["fmt"])
    if tier:
        gmp = path[:-4] + "_tier%d.gmp" % tier
        if gmp not in ix.by_path:
            raise KeyError("%s has no %s" % (path, gmp))
        g = parse_texture(ix.read(ix.by_path[gmp]))
        return g["w"], g["h"], 1, g["data"]
    return t["w"], t["h"], t["mips"], t["data"]


def cmd_texture(ix, a):
    w, h, mips, data = read_texture(ix, a.path, a.tier)
    if a.out.lower().endswith(".dds"):
        with open(a.out, "wb") as f:
            f.write(bc7_dds(w, h, mips, data))
    else:
        from PIL import Image
        top = ((w + 3) // 4) * ((h + 3) // 4) * 16
        im = Image.open(io.BytesIO(bc7_dds(w, h, 1, data[:top])))
        im.save(a.out)
    print("%s: %dx%d, %d mips -> %s" % (a.path, w, h, mips, a.out))


def cmd_hash(a):
    for p in a.paths:
        print("%016x  %s" % (path_hash(p), p))


def mod_files(moddir):
    """Files under MODDIR as engine paths: <moddir>/code/metagame/x.json -> code:metagame/x.json."""
    out = []
    for root, _, files in os.walk(moddir):
        for f in files:
            rel = os.path.relpath(os.path.join(root, f), moddir).replace("\\", "/")
            mount, _, rest = rel.partition("/")
            if not rest:
                continue
            out.append((mount + ":" + rest, os.path.join(root, f)))
    return sorted(out)


def build_mod(ix, files, outdir, pack_name="59_MODS"):
    """Write OUTDIR/index/dat.ndx (= the base index + pack `pack_name`) and OUTDIR/<pack_name>.dat.
    files: list of (engine path, local file). Existing paths are redirected to the new pack;
    new paths get new nodes (and directories) appended to the tree."""
    d = ix.raw
    nn, nb, npk = ix.header[3], ix.header[4], ix.header[8]
    pool_size = struct.unpack_from("<Q", d, 0x28)[0]
    node_off = 0x30
    blk_off = node_off + 56 * nn
    pack_off = blk_off + 12 * nb
    str_off = pack_off + 8 * npk
    nodes = [list(struct.unpack_from("<QQQIIIiiiQ", d, node_off + 56 * i)) for i in range(nn)]
    # fields: 0 path_off, 1 hash, 2 name_off, 3 size, 4 block, 5 offset, 6 parent, 7 next, 8 child, 9 flags
    blocks = [struct.pack("<3I", *b) for b in ix.blocks]
    pool = bytearray(d[str_off:str_off + pool_size])
    pack_offs = list(struct.unpack_from("<%dQ" % npk, d, pack_off))
    flag_rest = ix.flags_const & ~0xFF
    by_lower = {e.path.lower(): e.index for e in ix.entries}
    if any(n.lower() == pack_name.lower() for n in ix.pack_names):
        raise ValueError("pack name %s already exists in the index" % pack_name)
    pack_id = npk

    def add_str(s):
        o = len(pool)
        pool.extend(s.encode("utf-8") + b"\0")
        return o

    def add_node(path, name, parent):
        idx = len(nodes)
        is_dir = path.endswith(("/", ":"))
        nodes.append([add_str(path), path_hash(path), add_str(name), 0, 0xFFFFFFFF, 0,
                      parent, -1, -1, flag_rest | (1 if is_dir else 0)])
        p = nodes[parent]
        if p[8] < 0:
            p[8] = idx
        else:
            c = p[8]
            while nodes[c][7] >= 0:
                c = nodes[c][7]
            nodes[c][7] = idx
        by_lower[path.lower()] = idx
        return idx

    def ensure_dir(path):              # "code:" or "code:metagame/foo/"
        i = by_lower.get(path.lower())
        if i is not None:
            return i
        mount, _, rest = path.partition(":")
        if not rest:
            return add_node(path, mount, 0)
        parent = ensure_dir(path[:path.rstrip("/").rfind("/") + 1] if "/" in rest.rstrip("/")
                            else mount + ":")
        return add_node(path, rest.rstrip("/").split("/")[-1], parent)

    os.makedirs(os.path.join(outdir, "index"), exist_ok=True)
    bs = ix.block_size
    stream = bytearray()
    first_block = len(blocks)
    placed = []
    for path, local in files:
        with open(local, "rb") as f:
            data = f.read()
        placed.append((path, len(stream), len(data)))
        stream += data
    pack = bytearray(8)                # the base packs start with 8 zero bytes too
    max_c = 0
    for k in range(0, max(len(stream), 1), bs):
        c = lz4_block_compress(bytes(stream[k:k + bs]))
        blocks.append(struct.pack("<3I", pack_id, len(pack), len(c)))
        pack += c
        max_c = max(max_c, len(c))
    report = []
    for path, pos, size in placed:
        i = by_lower.get(path.lower())
        if i is None:
            dpath, _, name = path.rpartition("/")
            parent = ensure_dir(dpath + "/" if "/" in path.partition(":")[2] else path.partition(":")[0] + ":")
            i = add_node(path, name if "/" in path.partition(":")[2] else path.partition(":")[2], parent)
            report.append(("new", path, size))
        else:
            if nodes[i][4] == 0xFFFFFFFF and nodes[i][8] >= 0:
                raise ValueError("%s is a directory in the index" % path)
            report.append(("replaced", path, size))
        n = nodes[i]
        n[3], n[4], n[5] = size, first_block + pos // bs, pos % bs
    pack_offs.append(add_str(pack_name))
    hdr = bytearray(d[:0x30])
    struct.pack_into("<II", hdr, 0x0C, len(nodes), len(blocks))
    struct.pack_into("<I", hdr, 0x20, len(pack_offs))
    struct.pack_into("<Q", hdr, 0x28, len(pool))
    out = bytearray(hdr)
    for n in nodes:
        out += struct.pack("<QQQIIIiiiQ", *n)
    out += b"".join(blocks)
    out += struct.pack("<%dQ" % len(pack_offs), *pack_offs)
    out += pool
    with open(os.path.join(outdir, "index", "dat.ndx"), "wb") as f:
        f.write(out)
    with open(os.path.join(outdir, pack_name + ".dat"), "wb") as f:
        f.write(pack)
    return report, max_c


def cmd_mod(ix, a):
    files = mod_files(a.moddir)
    if not files:
        sys.exit("no files under %s (expected e.g. code/metagame/lootItems.json)" % a.moddir)
    report, max_c = build_mod(ix, files, a.out, a.pack_name)
    for r in report:
        print("%-8s %9d  %s" % (r[0], r[2], r[1]))
    print("-> %s (index/dat.ndx + %s.dat), largest block %d bytes" % (a.out, a.pack_name, max_c))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--packs", action="append", default=[],
                    help="extra folder to look for packs in, e.g. the base game's dat folder "
                         "when DATDIR is a patch (repeatable; DATDIR wins)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("info"); s.add_argument("datdir"); s.set_defaults(fn=cmd_info)
    s = sub.add_parser("list"); s.add_argument("datdir"); s.add_argument("--grep")
    s.add_argument("--pack"); s.add_argument("--csv"); s.set_defaults(fn=cmd_list)
    s = sub.add_parser("extract"); s.add_argument("datdir"); s.add_argument("pattern")
    s.add_argument("-o", "--out", default="dat_out"); s.set_defaults(fn=cmd_extract)
    s = sub.add_parser("cat"); s.add_argument("datdir"); s.add_argument("path")
    s.set_defaults(fn=cmd_cat)
    s = sub.add_parser("diff", help="entry-level diff of two builds into a CSV")
    s.add_argument("datdir"); s.add_argument("other"); s.add_argument("--csv", default="dat_diff.csv")
    s.add_argument("--other-packs", action="append",
                   help="extra pack folder for the second build (repeatable)")
    s.set_defaults(fn=cmd_diff)
    s = sub.add_parser("texture", help="convert a BC7 .gtx entry to PNG or DDS")
    s.add_argument("datdir"); s.add_argument("path"); s.add_argument("-o", "--out", required=True)
    s.add_argument("--tier", type=int, default=0, choices=(0, 1, 2))
    s.set_defaults(fn=cmd_texture)
    s = sub.add_parser("mod", help="build index/dat.ndx + a mod pack from a folder of files")
    s.add_argument("datdir"); s.add_argument("moddir"); s.add_argument("-o", "--out", required=True)
    s.add_argument("--pack-name", default="59_MODS")
    s.set_defaults(fn=cmd_mod)
    s = sub.add_parser("hash", help="print the dat.ndx hash of paths")
    s.add_argument("paths", nargs="+")
    a = ap.parse_args(argv)
    if a.cmd == "hash":
        return cmd_hash(a)
    ix = DatIndex(a.datdir, a.packs)
    try:
        a.fn(ix, a)
    finally:
        ix.close()


if __name__ == "__main__":
    main()
