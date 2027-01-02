#include "workshop.h"
#include <3ds.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include "modding/modding.h"
namespace workshop {
namespace {
constexpr char AT[] = "https://raw.githubusercontent.com/saucekid/STS3DS-Workshop/main/", MODS[] = "sdmc:/3ds/sts3ds/mods", TEMP[] = "sdmc:/3ds/sts3ds/mod.tmp", GONE[] = "/remove.txt";
std::atomic<int> st{OFF}, err{net::NONE}, now{-1}; std::vector<Item> list; std::vector<std::string> fresh, gone;
bool there(const std::string& p) { struct stat s; return !stat(p.c_str(), &s); }
void wipe(const std::string& dir, int deep = 0) {                // a mod's folder: files, and folders of files
    DIR* d = opendir(dir.c_str()); if (!d) return;
    std::vector<std::string> v; while (dirent* e = readdir(d)) if (std::strcmp(e->d_name, ".") && std::strcmp(e->d_name, "..")) v.push_back(dir + "/" + e->d_name);
    closedir(d); for (auto& p : v) { struct stat s; if (!stat(p.c_str(), &s) && S_ISDIR(s.st_mode)) { if (deep < 2) wipe(p, deep + 1); } else std::remove(p.c_str()); }
    rmdir(dir.c_str());
}
void lookJob(void*) {
    std::string t; net::Error e = net::text(net::address(AT, "index.txt").c_str(), t, 256 << 10); std::vector<Item> v;
    if (e == net::NONE && t.compare(0, 18, "sts3ds workshop 1\n")) e = net::OLD;
    for (size_t p = 18; e == net::NONE && p < t.size() && v.size() < 500;) {      // mod id|name|author|version|format|cards|relics|size|sha256|about
        const size_t q = t.find('\n', p); std::string l = t.substr(p, q - p); p = q + 1; if (l.compare(0, 4, "mod ")) continue;
        std::string f[10]; size_t a = 4; for (int i = 0; i < 10; i++) { const size_t b = i < 9 ? l.find('|', a) : std::string::npos; f[i] = l.substr(a, b == std::string::npos ? b : b - a); if (b == std::string::npos) { a = l.size(); continue; } a = b + 1; }
        Item m; m.id = f[0]; m.name = f[1]; m.author = f[2]; m.version = f[3]; m.format = std::atoi(f[4].c_str()); m.cards = std::atoi(f[5].c_str()); m.relics = std::atoi(f[6].c_str()); m.size = std::strtoul(f[7].c_str(), nullptr, 10); m.about = f[9];
        if (goodId(m.id) && !m.name.empty() && m.size && m.size <= (48u << 20) && f[8].size() == 64 && net::hex(f[8].c_str(), m.sha, 32)) v.push_back(m);
    }
    if (e == net::NONE) list = std::move(v);
    err = e; st = e == net::NONE ? READY : FAILED;
}
// ---- a card's picture: the mod's own, between the card's back and its frame, banner and cost. All of them are the same sheet (two sizes),
// so they are laid over each other texel by texel, whatever order the GPU keeps those in.
constexpr u32 HEAD = 5 + 2 * 12;                                 // tex3ds: count, size, format, levels, then two pictures' places
struct Frames {                                                  // romfs:/frames.bin (tools/pack_proto.py): count, {name[28], offset, size}, the sheets
    std::vector<u8> d; bool read() { FILE* f = std::fopen("romfs:/frames.bin", "rb"); if (!f) return false; std::fseek(f, 0, SEEK_END); d.resize(std::ftell(f)); std::rewind(f); const bool ok = std::fread(d.data(), 1, d.size(), f) == d.size() && d.size() > 4; std::fclose(f); return ok; }
    const u8* find(const std::string& n, u32& size) const { u32 c; std::memcpy(&c, d.data(), 4); for (u32 i = 0; i < c && 4 + 36 * (i + 1) <= d.size(); i++) { const char* e = (const char*)d.data() + 4 + 36 * i; if (!std::strncmp(e, n.c_str(), 28)) { u32 o; std::memcpy(&o, e + 28, 4); std::memcpy(&size, e + 32, 4); return o + size <= d.size() ? d.data() + o : nullptr; } } return nullptr; }
};
bool open(const u8* p, u32 n, std::vector<u8>& out, const u8* like) {      // like: the sheet it must be the same as
    if (n < HEAD + 4 || p[0] != 2 || p[1] != 0 || p[3] != GPU_RGBA8 || p[4] != 0 || (like && std::memcmp(p, like, HEAD))) return false;
    const u32 px = (8u << (p[2] & 7)) * (8u << (p[2] >> 3 & 7)) * 4; if (px > (1u << 20)) return false;
    u32 z = p[HEAD + 1] | p[HEAD + 2] << 8 | p[HEAD + 3] << 16; if (z != px) return false;
    out.resize(px); return decompress(out.data(), px, nullptr, (void*)(p + HEAD), n - HEAD);
}
void over(std::vector<u8>& to, const std::vector<u8>& x) {       // ABGR in memory
    for (size_t i = 0; i < to.size(); i += 4) {
        const u32 a = x[i]; if (!a) continue;
        const u32 b = to[i]; if (a == 255 || !b) { std::memcpy(&to[i], &x[i], 4); continue; }
        const u32 o = a * 255 + b * (255 - a); for (int k = 1; k < 4; k++) to[i + k] = (u8)((x[i + k] * a * 255 + to[i + k] * b * (255 - a) + o / 2) / o);
        to[i] = (u8)((o + 127) / 255);
    }
}
void pack(const std::vector<u8>& in, std::vector<u8>& out) {     // LZ11, as tex3ds writes it: a third of the size, so a card opens sooner
    const u32 n = in.size(); out.insert(out.end(), {0x11, (u8)n, (u8)(n >> 8), (u8)(n >> 16)}); std::vector<s32> head(4096, -1), prev(4096, -1); size_t flag = 0; int bit = 0;
    auto h = [&](u32 i) { return ((in[i] << 8 ^ in[i + 1] << 4 ^ in[i + 2] ^ in[i + 3] << 2) * 2654435761u) >> 20; };
    auto put = [&](u32 i) { if (i + 4 <= n) { const u32 k = h(i); prev[i & 4095] = head[k]; head[k] = (s32)i; } };
    for (u32 i = 0; i < n;) {
        if (!bit) { flag = out.size(); out.push_back(0); bit = 8; }
        bit--; u32 best = 0, far = 0;
        if (i + 4 <= n) for (s32 q = head[h(i)], tries = 12; q >= 0 && i - q <= 4096 && tries--;) {
            u32 l = 0; while (l < 0x110 && i + l < n && in[q + l] == in[i + l]) l++;
            if (l > best) { best = l; far = i - q; if (l == 0x110) break; }
            const s32 w = prev[q & 4095]; if (w >= q) break;
            q = w;
        }
        if (best < 3) { out.push_back(in[i]); put(i++); continue; }
        out[flag] |= 1 << bit; const u32 d = far - 1;
        if (best <= 16) out.push_back((best - 1) << 4 | d >> 8); else { const u32 l = best - 17; out.push_back(l >> 4); out.push_back((l & 15) << 4 | d >> 8); }
        out.push_back(d); for (const u32 e = i + best; i < e;) put(i++);
    }
}
bool card(const Frames& fr, std::vector<u8>& sheet, const std::string& how) {      // how: "attack red common"
    char t[12], c[12], r[12]; if (std::sscanf(how.c_str(), "%11s %11s %11s", t, c, r) != 3) return false;
    const std::string shade = !std::strcmp(c, "colorless") ? "gray" : !std::strcmp(c, "curse") ? "black" : c;
    std::vector<u8> pic, out, l; if (!open(sheet.data(), sheet.size(), pic, nullptr)) return false;
    auto lay = [&](const std::string& n, bool first = false) { u32 z = 0; const u8* p = fr.find(n, z); if (!p || !open(p, z, first ? out : l, sheet.data())) return false; if (!first) over(out, l); return true; };
    if (!lay(std::string("bg_") + t + "_" + shade, true)) return false;
    over(out, pic); if (!lay(std::string("frame_") + t + "_" + r) || !lay(std::string("banner_") + r)) return false;
    if (std::strcmp(c, "curse") && !lay(std::string("card_") + c + "_orb")) return false;
    for (size_t i = 0; i < out.size(); i += 4) out[i] = out[i] < 12 ? 0 : (u8)std::min(255, (out[i] - 12) * 255 / 60);      // pack_proto.py: card_size
    sheet.resize(HEAD); pack(out, sheet); return true;
}
bool goodPath(const std::string& s) {                            // one folder deep, nothing odd
    if (s.empty() || s.size() > 100 || s[0] == '.' || s[0] == '/') return false;
    int deep = 0; for (size_t i = 0; i < s.size(); i++) { const char c = s[i]; if (c == '/') { if (++deep > 1 || i + 1 == s.size() || s[i + 1] == '.' || s[i + 1] == '/') return false; } else if (!(std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.')) return false; }
    return true;
}
net::Error unpack(const Item& m) {                               // "STSW", 1, count, {u16 length, name, u32 size}, the files; frames.txt: "file how"
    FILE* f = std::fopen(TEMP, "rb"); if (!f) return net::CARD;
    struct End { FILE* f; ~End() { std::fclose(f); } } end{f}; std::setvbuf(f, nullptr, _IOFBF, 0x8000);
    char mg[4]; u32 ver = 0, n = 0; auto in = [&](void* p, size_t k) { return std::fread(p, 1, k, f) == k; };
    if (!in(mg, 4) || std::memcmp(mg, "STSW", 4) || !in(&ver, 4) || !in(&n, 4) || n > 4000) return net::DAMAGED;
    if (ver != 1) return net::OLD;
    struct E { std::string name; u32 size; }; std::vector<E> v; u64 all = 0;
    for (u32 i = 0; i < n; i++) { u16 k = 0; char s[128]; u32 z = 0; if (!in(&k, 2) || !k || k > 100 || !in(s, k) || !in(&z, 4) || z > (4u << 20)) return net::DAMAGED; v.push_back({std::string(s, k), z}); if (!goodPath(v.back().name)) return net::DAMAGED; all += z; }
    if (all > m.size || v.empty() || v[0].name != "frames.txt") return net::DAMAGED;
    std::string how; how.resize(v[0].size); if (!how.empty() && !in(&how[0], how.size())) return net::DAMAGED;
    how = "\n" + how; Frames fr; if (how.size() > 2 && !fr.read()) return net::OLD;      // a game from before the workshop
    const std::string dir = std::string(MODS) + "/" + m.id + ".new"; wipe(dir); mkdir("sdmc:/3ds", 0777); mkdir("sdmc:/3ds/sts3ds", 0777); mkdir(MODS, 0777); mkdir(dir.c_str(), 0777);
    net::Error e = net::NONE; std::vector<u8> b;
    for (size_t i = 1; i < v.size() && e == net::NONE; i++) {
        if (net::stopping()) { e = net::BROKEN; break; }
        b.resize(v[i].size); if (!b.empty() && !in(b.data(), b.size())) { e = net::DAMAGED; break; }
        const size_t at = how.find("\n" + v[i].name + " ");
        if (at != std::string::npos) { const size_t a = at + v[i].name.size() + 2; if (!card(fr, b, how.substr(a, how.find('\n', a) - a))) { e = net::DAMAGED; break; } }
        const size_t sl = v[i].name.find('/'); if (sl != std::string::npos) mkdir((dir + "/" + v[i].name.substr(0, sl)).c_str(), 0777);
        FILE* o = std::fopen((dir + "/" + v[i].name).c_str(), "wb"); if (!o) { e = net::CARD; break; }
        std::setvbuf(o, nullptr, _IONBF, 0); const bool put = b.empty() || std::fwrite(b.data(), 1, b.size(), o) == b.size(); if (std::fclose(o) || !put) e = net::CARD;
        net::permille = 1000 + (int)(1000 * i / v.size());
    }
    if (e == net::NONE) { auto x = sts::modding::loadMod(dir); if (!x || !x->error.empty() || x->id != m.id) e = net::DAMAGED; }
    if (e == net::NONE) { FILE* o = std::fopen((dir + "/whole.txt").c_str(), "wb"); if (!o || std::fclose(o)) e = net::CARD; }      // the last thing: one cut off before it doesn't count
    if (e != net::NONE) wipe(dir);
    return e;
}
void getJob(void*) {
    const Item& m = list[now]; net::Error e = net::file(net::address(AT, ("mods/" + m.id + ".stsmod").c_str()).c_str(), TEMP, m.size, m.sha);
    if (e == net::NONE) e = unpack(m);
    std::remove(TEMP); if (e == net::NONE) fresh.push_back(m.id);
    err = e; now = -1; st = READY;
}
bool in(const std::vector<std::string>& v, const std::string& s) { for (auto& x : v) if (x == s) return true; return false; }
}
State state() { return (State)st.load(); }
net::Error why() { return (net::Error)err.load(); }
const std::vector<Item>& items() { static const std::vector<Item> none; return st == LOOKING ? none : list; }
void look() { if (st == LOOKING || st == GETTING) return; const int was = st; st = LOOKING; err = net::NONE; if (!net::run(lookJob, nullptr)) st = was; }
bool get(int i) {
    if ((st != READY) || i < 0 || i >= (int)list.size()) return false;
    now = i; st = GETTING; err = net::NONE; if (!net::run(getJob, nullptr)) { now = -1; st = READY; return false; }
    remove(list[i].id, false); return true;
}
int getting() { return now; }
bool leaving(const std::string& id) { return in(gone, id); }
bool waiting(const std::string& id) { return st != GETTING && in(fresh, id); }
bool changed() { return !gone.empty() || (st != GETTING && !fresh.empty()); }
void remove(const std::string& id, bool yes) {
    for (size_t i = 0; i < gone.size(); i++) if (gone[i] == id) { gone.erase(gone.begin() + i); break; }
    const std::string p = std::string(MODS) + "/" + id + GONE;
    if (yes && goodId(id)) { if (FILE* f = std::fopen(p.c_str(), "wb")) { std::fclose(f); gone.push_back(id); } } else std::remove(p.c_str());
}
void settle(const char* mods) {
    std::remove(TEMP); DIR* d = opendir(mods); if (!d) return;
    std::vector<std::string> v; while (dirent* e = readdir(d)) v.push_back(e->d_name);
    closedir(d);
    for (auto& n : v) {
        const std::string p = std::string(mods) + "/" + n;
        if (n.size() > 4 && !n.compare(n.size() - 4, 4, ".new") && goodId(n.substr(0, n.size() - 4))) {
            if (!there(p + "/whole.txt")) { wipe(p); continue; }
            const std::string to = p.substr(0, p.size() - 4); wipe(to); if (!std::rename(p.c_str(), to.c_str())) std::remove((to + "/whole.txt").c_str());
        } else if (goodId(n) && there(p + GONE)) wipe(p);
    }
}
bool goodId(const std::string& s) { if (s.empty() || s.size() > 40) return false; for (char c : s) if (!(std::isalnum((unsigned char)c) || c == '_' || c == '-')) return false; return true; }
}
