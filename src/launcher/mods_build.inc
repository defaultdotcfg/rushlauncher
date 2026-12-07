// Mods pack: <game>\mods\<mount>\<path> (e.g. mods\code\metagame\lootItems.json = "code:metagame/lootItems.json")
// becomes <game>\mods_build\index\dat.ndx (the game's index + pack 59_MODS) and <game>\mods_build\59_MODS.dat.
// The bridge (d3d12_x HookedFopen / ModsRedirect) opens those two in place of ./dat/... when the index exists,
// so the original copy is never touched. C++ port of scripts/dat_tool.py build_mod; format notes are there.
// Rebuilt only when the mod files or the game's dat.ndx change (mods_build\stamp.txt); with no mods the
// generated files are removed and the game runs unmodded.
#include <bcrypt.h>
#include <unordered_map>
#include <functional>
#pragma comment(lib, "bcrypt.lib")

#pragma pack(push, 1)
struct ModNdxNode { uint64_t pathOff, hash, nameOff; uint32_t size, block, offset; int32_t parent, next, child; uint64_t flags; };
#pragma pack(pop)
static_assert(sizeof(ModNdxNode) == 56, "dat.ndx node is 56 bytes");

static const char *kModsPackName = "59_MODS";

struct ModFile { std::string path; std::wstring local; uint64_t size, mtime; };

static std::string ModsUtf8(const std::wstring &w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

static std::string ModsLower(std::string s)
{
    for (char &c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

static void ModsCollect(const std::wstring &root, const std::wstring &rel, std::vector<ModFile> &out)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((root + L"\\" + rel + (rel.empty() ? L"*" : L"\\*")).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do
    {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        std::wstring r = rel.empty() ? std::wstring(fd.cFileName) : rel + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { ModsCollect(root, r, out); continue; }
        if (rel.empty()) continue;  // files directly in mods\ have no mount (readme etc.)
        std::string p = ModsUtf8(r);
        for (char &c : p) if (c == '\\') c = '/';
        size_t slash = p.find('/');
        ModFile m;
        m.path = p.substr(0, slash) + ":" + p.substr(slash + 1);
        m.local = root + L"\\" + r;
        m.size = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        m.mtime = ((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
        out.push_back(m);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static bool ModsReadFile(const std::wstring &path, std::vector<uint8_t> &data)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz;
    bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart < 0x7FFFFFFF;
    if (ok)
    {
        data.resize((size_t)sz.QuadPart);
        DWORD got = 0;
        ok = data.empty() || (ReadFile(h, data.data(), (DWORD)data.size(), &got, nullptr) && got == data.size());
    }
    CloseHandle(h);
    return ok;
}

static bool ModsWriteFile(const std::wstring &path, const void *data, size_t len)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = !len || (WriteFile(h, data, (DWORD)len, &put, nullptr) && put == len);
    CloseHandle(h);
    return ok;
}

// Node hash = low 8 bytes (little-endian) of MD5 of the full path (game exe 0x14007c490).
static uint64_t ModsPathHash(const std::string &path)
{
    uint8_t md5[16] = {};
    BCryptHash(BCRYPT_MD5_ALG_HANDLE, nullptr, 0, (PUCHAR)path.data(), (ULONG)path.size(), md5, 16);
    uint64_t h;
    memcpy(&h, md5, 8);
    return h;
}

// Greedy LZ4 block compressor (raw block format, no frame), same rules as dat_tool.py.
static void ModsLz4Compress(const uint8_t *src, size_t n, std::vector<uint8_t> &out)
{
    out.clear();
    auto emit = [&](size_t litStart, size_t litLen, size_t off, size_t mlen) {
        size_t ml = mlen ? mlen - 4 : 0;
        out.push_back((uint8_t)(((litLen < 15 ? litLen : 15) << 4) | (mlen ? (ml < 15 ? ml : 15) : 0)));
        if (litLen >= 15) { size_t r = litLen - 15; while (r >= 255) { out.push_back(255); r -= 255; } out.push_back((uint8_t)r); }
        out.insert(out.end(), src + litStart, src + litStart + litLen);
        if (mlen)
        {
            out.push_back((uint8_t)(off & 0xFF)); out.push_back((uint8_t)(off >> 8));
            if (ml >= 15) { size_t r = ml - 15; while (r >= 255) { out.push_back(255); r -= 255; } out.push_back((uint8_t)r); }
        }
    };
    std::vector<int32_t> table(1 << 16, -1);
    size_t i = 0, anchor = 0;
    while (n >= 13 && i < n - 12)  // the last match starts >= 12 bytes before the end
    {
        uint32_t key;
        memcpy(&key, src + i, 4);
        uint32_t slot = (key * 2654435761u) >> 16;
        int32_t cand = table[slot];
        table[slot] = (int32_t)i;
        if (cand >= 0 && i - (size_t)cand <= 0xFFFF && memcmp(src + cand, src + i, 4) == 0)
        {
            size_t m = 4, maxm = n - 5 - i;  // the last 5 bytes stay literals
            while (m < maxm && src[cand + m] == src[i + m]) ++m;
            emit(anchor, i - anchor, i - (size_t)cand, m);
            i += m;
            anchor = i;
        }
        else ++i;
    }
    emit(anchor, n - anchor, 0, 0);
}

static void ModsRemoveBuild(const std::wstring &build)
{
    DeleteFileW((build + L"\\index\\dat.ndx").c_str());
    DeleteFileW((build + L"\\index\\dat.ndx.tmp").c_str());
    DeleteFileW((build + L"\\59_MODS.dat").c_str());
    DeleteFileW((build + L"\\stamp.txt").c_str());
    RemoveDirectoryW((build + L"\\index").c_str());
    RemoveDirectoryW(build.c_str());  // only when empty
}

static bool ModsBuildPack(const std::wstring &ndxPath, std::vector<ModFile> &files, const std::wstring &build, std::wstring &err)
{
    std::vector<uint8_t> d;
    if (!ModsReadFile(ndxPath, d) || d.size() < 0x30) { err = L"não consegui ler " + ndxPath; return false; }
    uint32_t nn, nb, bs, npk;
    uint64_t poolSize;
    memcpy(&nn, &d[0x0C], 4); memcpy(&nb, &d[0x10], 4); memcpy(&bs, &d[0x14], 4);
    memcpy(&npk, &d[0x20], 4); memcpy(&poolSize, &d[0x28], 8);
    const size_t nodeOff = 0x30, blkOff = nodeOff + 56ull * nn, packOff = blkOff + 12ull * nb, strOff = packOff + 8ull * npk;
    if (!bs || strOff + poolSize > d.size()) { err = L"dat.ndx com formato inesperado"; return false; }

    std::vector<ModNdxNode> nodes(nn);
    memcpy(nodes.data(), &d[nodeOff], 56ull * nn);
    std::vector<uint8_t> blocks(d.begin() + blkOff, d.begin() + packOff);
    std::vector<uint64_t> packOffs(npk);
    memcpy(packOffs.data(), &d[packOff], 8ull * npk);
    std::vector<uint8_t> pool(d.begin() + strOff, d.begin() + strOff + poolSize);
    auto str = [&](uint64_t o) { return std::string((const char *)&pool[o]); };
    for (uint64_t o : packOffs)
        if (_stricmp(str(o).c_str(), kModsPackName) == 0) { err = L"o índice já tem um pack 59_MODS"; return false; }
    const uint64_t flagRest = nodes.empty() ? 0 : (nodes[0].flags & ~0xFFull);
    std::unordered_map<std::string, int32_t> byLower;
    byLower.reserve(nn * 2);
    for (uint32_t i = 0; i < nn; ++i) byLower[ModsLower(str(nodes[i].pathOff))] = (int32_t)i;

    auto addStr = [&](const std::string &s) { uint64_t o = pool.size(); pool.insert(pool.end(), s.begin(), s.end()); pool.push_back(0); return o; };
    auto addNode = [&](const std::string &path, const std::string &name, int32_t parent) {
        int32_t idx = (int32_t)nodes.size();
        bool isDir = !path.empty() && (path.back() == '/' || path.back() == ':');
        ModNdxNode n = { addStr(path), ModsPathHash(path), addStr(name), 0, 0xFFFFFFFFu, 0, parent, -1, -1, flagRest | (isDir ? 1u : 0u) };
        nodes.push_back(n);
        if (nodes[parent].child < 0) nodes[parent].child = idx;
        else
        {
            int32_t c = nodes[parent].child;
            while (nodes[c].next >= 0) c = nodes[c].next;
            nodes[c].next = idx;
        }
        byLower[ModsLower(path)] = idx;
        return idx;
    };
    // "code:" or "code:metagame/foo/" -> node index, creating missing directories
    std::function<int32_t(const std::string &)> ensureDir = [&](const std::string &path) -> int32_t {
        auto it = byLower.find(ModsLower(path));
        if (it != byLower.end()) return it->second;
        size_t colon = path.find(':');
        std::string mount = path.substr(0, colon), rest = path.substr(colon + 1);
        if (rest.empty()) return addNode(path, mount, 0);
        std::string trimmed = rest.substr(0, rest.size() - 1);  // without the trailing '/'
        size_t ls = trimmed.rfind('/');
        int32_t parent = ensureDir(ls == std::string::npos ? mount + ":" : mount + ":" + trimmed.substr(0, ls + 1));
        return addNode(path, ls == std::string::npos ? trimmed : trimmed.substr(ls + 1), parent);
    };

    // Data stream (files back to back), cut into block_size chunks, each LZ4-compressed.
    std::vector<uint8_t> stream;
    std::vector<uint64_t> placedPos;
    for (ModFile &f : files)
    {
        std::vector<uint8_t> data;
        if (!ModsReadFile(f.local, data)) { err = L"não consegui ler " + f.local; return false; }
        placedPos.push_back(stream.size());
        f.size = data.size();
        stream.insert(stream.end(), data.begin(), data.end());
    }
    if (stream.size() >= 0xFFFFFFFFull) { err = L"mods grandes demais"; return false; }
    const uint32_t packId = npk, firstBlock = nb;
    std::vector<uint8_t> pack(8, 0), c;  // the base packs start with 8 zero bytes too
    for (size_t k = 0; k < (stream.empty() ? 1 : stream.size()); k += bs)
    {
        size_t len = stream.size() - k < bs ? stream.size() - k : bs;
        ModsLz4Compress(stream.data() + k, len, c);
        uint32_t rec[3] = { packId, (uint32_t)pack.size(), (uint32_t)c.size() };
        blocks.insert(blocks.end(), (uint8_t *)rec, (uint8_t *)rec + 12);
        pack.insert(pack.end(), c.begin(), c.end());
    }
    int replaced = 0, added = 0;
    for (size_t fi = 0; fi < files.size(); ++fi)
    {
        const std::string &path = files[fi].path;
        auto it = byLower.find(ModsLower(path));
        int32_t i;
        if (it == byLower.end())
        {
            size_t colon = path.find(':');
            std::string mount = path.substr(0, colon), rest = path.substr(colon + 1);
            size_t ls = rest.rfind('/');
            int32_t parent = ensureDir(ls == std::string::npos ? mount + ":" : mount + ":" + rest.substr(0, ls + 1));
            i = addNode(path, ls == std::string::npos ? rest : rest.substr(ls + 1), parent);
            ++added;
        }
        else
        {
            i = it->second;
            if (nodes[i].flags & 1) { err = L"é uma pasta no jogo: " + std::wstring(files[fi].local); return false; }
            ++replaced;
        }
        uint64_t pos = placedPos[fi];
        nodes[i].size = (uint32_t)files[fi].size;
        nodes[i].block = firstBlock + (uint32_t)(pos / bs);
        nodes[i].offset = (uint32_t)(pos % bs);
    }
    packOffs.push_back(addStr(kModsPackName));

    std::vector<uint8_t> out(d.begin(), d.begin() + 0x30);
    uint32_t v;
    v = (uint32_t)nodes.size(); memcpy(&out[0x0C], &v, 4);
    v = (uint32_t)(blocks.size() / 12); memcpy(&out[0x10], &v, 4);
    v = (uint32_t)packOffs.size(); memcpy(&out[0x20], &v, 4);
    uint64_t ps = pool.size(); memcpy(&out[0x28], &ps, 8);
    out.insert(out.end(), (uint8_t *)nodes.data(), (uint8_t *)nodes.data() + nodes.size() * 56);
    out.insert(out.end(), blocks.begin(), blocks.end());
    out.insert(out.end(), (uint8_t *)packOffs.data(), (uint8_t *)packOffs.data() + packOffs.size() * 8);
    out.insert(out.end(), pool.begin(), pool.end());

    CreateDirectoryW(build.c_str(), nullptr);
    CreateDirectoryW((build + L"\\index").c_str(), nullptr);
    std::wstring ndxOut = build + L"\\index\\dat.ndx";
    if (!ModsWriteFile(build + L"\\59_MODS.dat", pack.data(), pack.size()) ||
        !ModsWriteFile(ndxOut + L".tmp", out.data(), out.size()) ||
        !MoveFileExW((ndxOut + L".tmp").c_str(), ndxOut.c_str(), MOVEFILE_REPLACE_EXISTING))
    {
        err = L"não consegui gravar em " + build;
        return false;
    }
    LogPrintf(L"[Mods] %d arquivo(s) substituído(s), %d novo(s), pack de %zu KB\r\n", replaced, added, pack.size() / 1024);
    return true;
}

// Called before the game starts. Never fails the launch: on error the game runs without mods.
static void PrepareModsPack(const wchar_t *gameDir)
{
    std::wstring dir(gameDir), mods = dir + L"\\mods", build = dir + L"\\mods_build", ndx = dir + L"\\dat\\index\\dat.ndx";
    std::vector<ModFile> files;
    ModsCollect(mods, L"", files);
    if (files.empty())
    {
        if (GetFileAttributesW(build.c_str()) != INVALID_FILE_ATTRIBUTES) { ModsRemoveBuild(build); LogPrintf(L"[Mods] sem mods: pack removido\r\n"); }
        return;
    }
    std::sort(files.begin(), files.end(), [](const ModFile &a, const ModFile &b) { return a.path < b.path; });
    for (size_t i = 1; i < files.size(); ++i)
        if (ModsLower(files[i].path) == ModsLower(files[i - 1].path)) { files.erase(files.begin() + i); --i; }

    // Stamp: game index size/time + every mod file's path/size/time.
    WIN32_FILE_ATTRIBUTE_DATA na = {};
    if (!GetFileAttributesExW(ndx.c_str(), GetFileExInfoStandard, &na))
    {
        LogPrintf(L"[Mods] dat.ndx do jogo não encontrado (%ls): mods ignorados\r\n", ndx.c_str());
        ModsRemoveBuild(build);
        return;
    }
    char line[64];
    sprintf_s(line, "ndx %lu %lu %lu v1\n", na.nFileSizeLow, na.ftLastWriteTime.dwHighDateTime, na.ftLastWriteTime.dwLowDateTime);
    std::string stamp = line;
    for (const ModFile &f : files)
    {
        sprintf_s(line, " %llu %llu\n", (unsigned long long)f.size, (unsigned long long)f.mtime);
        stamp += f.path + line;
    }
    std::vector<uint8_t> old;
    if (ModsReadFile(build + L"\\stamp.txt", old) && std::string(old.begin(), old.end()) == stamp &&
        GetFileAttributesW((build + L"\\index\\dat.ndx").c_str()) != INVALID_FILE_ATTRIBUTES &&
        GetFileAttributesW((build + L"\\59_MODS.dat").c_str()) != INVALID_FILE_ATTRIBUTES)
    {
        LogPrintf(L"[Mods] %zu arquivo(s), pack já atualizado\r\n", files.size());
        return;
    }
    LogPrintf(L"[Mods] montando o pack com %zu arquivo(s) de %ls\r\n", files.size(), mods.c_str());
    ModsRemoveBuild(build);
    std::wstring err;
    DWORD t0 = GetTickCount();
    if (!ModsBuildPack(ndx, files, build, err))
    {
        LogPrintf(L"[Mods] ERRO: %ls. O jogo vai abrir sem mods.\r\n", err.c_str());
        ModsRemoveBuild(build);
        return;
    }
    ModsWriteFile(build + L"\\stamp.txt", stamp.data(), stamp.size());
    LogPrintf(L"[Mods] pack pronto em %lu ms\r\n", GetTickCount() - t0);
}
