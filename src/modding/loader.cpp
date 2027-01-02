// Reads a converted mod's folder: mod.txt (what it is) and mod.bin (its content). Nothing else here knows of files.
#include <cstdio>
#include "modding/modding.h"

namespace sts::modding {
static bool slurp(const std::string& path, std::string& out, size_t most) {
    FILE* f = std::fopen(path.c_str(), "rb"); if (!f) return false;
    std::fseek(f, 0, SEEK_END); const long n = std::ftell(f); std::fseek(f, 0, SEEK_SET);
    bool ok = n >= 0 && (size_t)n <= most; if (ok) { out.resize(n); ok = !n || std::fread(out.data(), 1, n, f) == (size_t)n; }
    std::fclose(f); return ok;
}
std::unique_ptr<Mod> loadMod(const std::string& dir) {
    std::string t; if (!slurp(dir + "/mod.txt", t, 64 * 1024)) return nullptr;     // not a mod's folder
    auto m = std::make_unique<Mod>(); m->dir = dir;
    for (size_t p = 0; p < t.size();) {
        size_t e = t.find('\n', p); if (e == std::string::npos) e = t.size();
        const size_t q = t.find('=', p); if (q < e) { const std::string k = t.substr(p, q - p); std::string v = t.substr(q + 1, e - q - 1); if (!v.empty() && v.back() == '\r') v.pop_back();
            if (k == "id") m->id = v; else if (k == "name") m->name = v; else if (k == "author") m->author = v; else if (k == "version") m->version = v; else if (k == "about") m->about = v;
            else if (k == "text") { const size_t a = v.find('|'); if (a != std::string::npos) m->texts.push_back({v.substr(0, a), v.substr(a + 1)}); }
            else if (k == "option" && m->options.size() < 64) { const size_t a = v.find('|'); if (a != std::string::npos && a + 2 < v.size() && v[a + 2] == '|') m->options.push_back({v.substr(0, a), v.substr(a + 3), v[a + 1] == '1'}); } }
        p = e + 1;
    }
    if (m->id.empty()) m->id = dir.substr(dir.find_last_of('/') + 1); if (m->name.empty()) m->name = m->id;
    std::string b; if (!slurp(dir + "/mod.bin", b, 3u << 20)) m->error = "mod.bin is missing or too big"; else parseMod(*m, std::move(b));
    return m;
}
} // namespace sts::modding
