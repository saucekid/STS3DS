#include "core/runhistory.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace sts {
namespace {
std::vector<std::string> split(const std::string& s, char c) {
    std::vector<std::string> out; size_t p = 0;
    while (true) {
        size_t e = s.find(c, p); out.push_back(s.substr(p, e == std::string::npos ? std::string::npos : e - p));
        if (e == std::string::npos) return out;
        p = e + 1;
    }
}
std::vector<std::string> list(const std::string& s) { return s.empty() ? std::vector<std::string>() : split(s, '|'); }
std::string join(const std::vector<std::string>& v) { std::string s; for (size_t i = 0; i < v.size(); i++) { if (i) s += '|'; s += v[i]; } return s; }
int num(const std::string& s) { return std::atoi(s.c_str()); }
bool line(FILE* f, std::string& s) {                    // any length; false at the end
    s.clear(); char b[512];
    while (std::fgets(b, sizeof b, f)) {
        s += b;
        if (s.back() == '\n') { while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); return true; }
    }
    return !s.empty();
}
bool field(const std::string& l, const char* k, std::string& v) {
    const size_t e = l.find('='); if (e == std::string::npos || l.compare(0, e, k) != 0) return false;
    v = l.substr(e + 1); return true;
}
std::string writeHeader(const RunHeader& r) {
    std::string s = "1";
    for (long long v : {(long long)r.cls, (long long)r.victory, (long long)r.score, (long long)r.floor, (long long)r.seed, (long long)r.seedSet,
                        (long long)r.time, (long long)r.playtime, (long long)r.gold, (long long)r.hp, (long long)r.maxHp}) s += '\t' + std::to_string(v);
    return s + '\t' + r.killedBy + '\t' + std::to_string(r.asc) + '\t' + std::to_string(r.mode) + '\t' + r.mods;
}
bool readHeader(const std::string& s, RunHeader& r) {
    const auto p = split(s, '\t'); if (p.size() < 13 || p[0] != "1") return false;
    r.cls = num(p[1]); r.victory = num(p[2]) != 0; r.score = num(p[3]); r.floor = num(p[4]);
    r.seed = std::strtoll(p[5].c_str(), nullptr, 10); r.seedSet = num(p[6]) != 0; r.time = std::strtoll(p[7].c_str(), nullptr, 10);
    r.playtime = num(p[8]); r.gold = num(p[9]); r.hp = num(p[10]); r.maxHp = num(p[11]); r.killedBy = p[12];
    r.asc = p.size() > 13 ? num(p[13]) : 0; r.mode = p.size() > 14 ? num(p[14]) : 0; r.mods = p.size() > 15 ? p[15] : std::string();   // (records from before the modes: none)
    return true;
}
}

void diffDeck(const std::vector<std::string>& before, const std::vector<std::string>& after, std::vector<std::string>& notes) {
    struct N { int plain = 0, up = 0; };                // after minus before
    std::map<std::string, N> n; std::vector<std::string> order;
    auto count = [&](const std::vector<std::string>& v, int d) {
        for (auto& s : v) {
            const bool up = !s.empty() && s.back() == '+'; const std::string id = up ? s.substr(0, s.size() - 1) : s;
            auto it = n.find(id); if (it == n.end()) { it = n.emplace(id, N()).first; order.push_back(id); }
            (up ? it->second.up : it->second.plain) += d;
        }
    };
    count(before, -1); count(after, 1);
    for (int pass = 0; pass < 2; pass++) for (auto& id : order) {   // the upgraded and removed, then the added
        N& k = n[id];
        if (pass == 0) {
            const int u = std::min(std::max(0, k.up), std::max(0, -k.plain));   // one fewer plain, one more upgraded
            k.up -= u; k.plain += u;
            for (int i = 0; i < u; i++) notes.push_back("+" + id);
            for (; k.plain < 0; k.plain++) notes.push_back("-" + id);
            for (; k.up < 0; k.up++) notes.push_back("-" + id + "+");
        } else if (pass == 1) {
            for (; k.plain > 0; k.plain--) notes.push_back("a" + id);
            for (; k.up > 0; k.up--) notes.push_back("a" + id + "+");
        }
    }
}
void diffRelics(const std::vector<std::string>& before, const std::vector<std::string>& after, std::vector<std::string>& notes) {
    std::vector<std::string> gone = before;
    std::vector<std::string> got;
    for (auto& s : after) { auto it = std::find(gone.begin(), gone.end(), s); if (it != gone.end()) gone.erase(it); else got.push_back(s); }
    for (auto& s : gone) notes.push_back("l" + s);
    for (auto& s : got) notes.push_back("r" + s);
}

std::string writeFloor(const FloorRecord& f) {
    std::string s = std::to_string(f.floor) + '\t' + f.node + '\t' + f.room;
    for (int v : {f.hp0, f.maxHp0, f.gold0, f.hp, f.maxHp, f.gold}) s += '\t' + std::to_string(v);
    s += '\t' + f.fight + '\t' + std::to_string(f.damage) + '\t' + std::to_string(f.turns) + '\t' + f.event + '\t' + f.rest + '\t' + join(f.notes);
    return s;
}
bool readFloor(const std::string& s, FloorRecord& f) {
    const auto p = split(s, '\t'); if (p.size() < 15 || p[1].size() != 1 || p[2].size() != 1) return false;
    f.floor = num(p[0]); f.node = p[1][0]; f.room = p[2][0];
    f.hp0 = num(p[3]); f.maxHp0 = num(p[4]); f.gold0 = num(p[5]); f.hp = num(p[6]); f.maxHp = num(p[7]); f.gold = num(p[8]);
    f.fight = p[9]; f.damage = num(p[10]); f.turns = num(p[11]); f.event = p[12]; f.rest = p[13]; f.notes.clear();
    for (auto& k : list(p[14])) if (k.size() > 0) f.notes.push_back(k);
    return true;
}

std::string runText(const RunRecord& r) {
    std::string s = "\nrun=" + writeHeader(r) + "\ndeck=" + join(r.deck) + "\nrelics=" + join(r.relics) + "\n";   // a new line first: a torn block may have left none
    for (auto& f : r.path) s += "fl=" + writeFloor(f) + "\n";
    return s + "end=1\n";
}
bool appendRun(const char* path, const RunRecord& r) {
    const std::string s = runText(r);
    FILE* f = std::fopen(path, "ab"); if (!f) return false;
    const bool ok = std::fwrite(s.data(), 1, s.size(), f) == s.size();
    return std::fclose(f) == 0 && ok;
}
std::vector<RunHeader> listRuns(const char* path) {
    std::vector<RunHeader> out;
    FILE* f = std::fopen(path, "rb"); if (!f) return out;
    std::setvbuf(f, nullptr, _IOFBF, 32768);
    std::string l, v; RunHeader h; bool in = false; long at = 0;
    while (line(f, l)) {
        if (field(l, "run", v)) { h = RunHeader(); h.at = at; in = readHeader(v, h); }
        else if (in && field(l, "end", v)) { out.push_back(h); in = false; }
        at = std::ftell(f);
    }
    std::fclose(f);
    std::reverse(out.begin(), out.end());               // appended as they end: the last is the newest (the clock can be set back)
    return out;
}
bool loadRun(const char* path, const RunHeader& h, RunRecord& r) {
    r = RunRecord();
    FILE* f = std::fopen(path, "rb"); if (!f) return false;
    std::string l, v; bool ok = false;
    if (std::fseek(f, h.at, SEEK_SET) == 0 && line(f, l) && field(l, "run", v) && readHeader(v, r)) {
        r.at = h.at;
        while (line(f, l)) {
            if (field(l, "deck", v)) r.deck = list(v);
            else if (field(l, "relics", v)) r.relics = list(v);
            else if (field(l, "fl", v)) { FloorRecord fl; if (readFloor(v, fl)) r.path.push_back(fl); }
            else { ok = field(l, "end", v); break; }
        }
    }
    std::fclose(f);
    return ok;
}
}
