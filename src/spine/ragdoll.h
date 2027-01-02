// "Ragdoll Physics" (a PC mod by Cany0udance), built in: its code patches the PC game's own classes, which can't be converted, so what it
// does is written again here, with its numbers, and is there only while the converted mod is on (modui::g_rag). A creature that dies is thrown into the air by the
// hit that killed it: the body falls and bounces as one, its bones swing, and weapons and loose parts fly off by themselves.
// Lengths are the game's pixels (1920 x 1080, y up), angles degrees, one step a frame. No platform code (tests/host/test_spine.cpp).
#pragma once
#include "spine.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace ragdoll {
constexpr float kDt = 1.0f / 60, kGravity = -1200, kRad = 3.14159265f / 180;
inline float rnd(float a, float b) { return a + (b - a) * (std::rand() / (float)RAND_MAX); }
struct Options { bool on = false, zero = false, image = false, quick = false, shatter = false, player = false; };

inline std::string low(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }
// `list`: names between bars. Is one of them inside s?
inline bool holds(const std::string& s, const char* list) {
    for (const char* p = list; *p;) { const char* e = std::strchr(p, '|'); const size_t n = e ? (size_t)(e - p) : std::strlen(p); if (n && s.find(std::string(p, n)) != std::string::npos) return true; if (!e) break; p = e + 1; }
    return false;
}
// What always comes off (*: all but the shadow), what may after a big enough hit, and the bones taken for the body's middle
struct Kind { const char* id; const char* off; const char* limbs; const char* body; };
inline const Kind& kind(const std::string& id) {
    static const Kind k[] = {
        {"JawWorm", "jaw", "", ""}, {"GremlinThief", "wepon", "head", ""}, {"GremlinWarrior", "", "legleft|legright", ""}, {"GremlinWizard", "", "head", ""}, {"GremlinNob", "", "hornleft|hornright", ""},
        {"Looter", "bandana|pouch", "", ""}, {"Mugger", "goggles|pouch", "", ""}, {"BanditLeader", "mask", "", "tunic"}, {"BanditBear", "", "mask", "Torso"}, {"BanditChild", "", "head", "shirt"},
        {"Sentry", "top|bottom|jewel", "", ""}, {"Snecko", "eye", "tail", ""}, {"Centurion", "shield", "", "chestArmor"}, {"Healer", "book", "", "coat"}, {"SlaverRed", "weponred|net", "", "cloak"}, {"SlaverBlue", "", "", "cloakblue"},
        {"SphericGuardian", "orb (left)|orb (right)|orb (back)", "", "orb_main"}, {"Repulsor", "orb|head|rib1|rib2|tailback|tailfront", "", ""}, {"Exploder", "shell", "", "inside"}, {"Spiker", "body|cover|nose", "", ""},
        {"Orb Walker", "orb|leg_left|leg_right|head_sw|head_se|head_nw|head_ne|head_bg|outline", "", ""}, {"Shelled Parasite", "leftleg|tentaclehorn1|tentaclehorn2|tentaclehorn3|tentaclehorn4|rightleg|lowerbody", "", "upperBody"},
        {"SnakePlant", "t1|t2|t3|leafcenter|leaffront|leafleftfront|leafleftback|leafrightfront|leafrightback", "", ""}, {"SlimeBoss", "hat", "", ""}, {"Champ", "crown|sword|shield", "", "lowerChest"}, {"TimeEater", "clock|tail", "", "cloak_fg"},
        {"Nemesis", "scythe|skull|leftmass|rightmass", "", "cloak"}, {"Serpent", "tentacle_left|tentacle_right", "", "tentacle_center"}, {"TheGuardian", "*", "", ""}, {"Defect", "*", "", "crackedOrb"}, {"BronzeAutomaton", "*", "", "chest"},
        {"TorchHead", "halberd", "", ""}, {"TheSilent", "kris", "", ""}, {"Ironclad", "", "", "shirt"}, {"Watcher", "", "", "robe_upper"}, {"Cultist", "", "", "body"}, {"FuzzyLouseNormal", "", "", "seg3"}, {"FuzzyLouseDefensive", "", "", "seg3"},
        {"Byrd", "", "wingback|wingfront|wingleft|wingright", "flying/torso|grounded/torso"}, {"Chosen", "", "", "skin"}, {"Lagavulin", "", "", "Shell1|Shell2"}, {"SlaverBoss", "", "", "cloak"}, {"WrithingMass", "", "", "leftMass"}, {"GiantHead", "", "", "head"}, {"CorruptHeart", "", "", "cloak_fg"},
    };
    static const Kind none{"", "", "", ""};
    for (auto& x : k) if (id == x.id) return x;
    return none;
}
// What stays on a part that came off: the thing, and what goes with it
inline bool goesWith(const std::string& id, const std::string& off, const std::string& part) {
    static const struct { const char *id, *off, *with; } k[] = {{"GremlinThief", "head", "eyes|hornleft|hornright"}, {"GremlinWarrior", "legleft", "footleft"}, {"GremlinWarrior", "legright", "footright"}, {"GremlinWizard", "head", "eyes|eyelids|horns"},
        {"BanditBear", "mask", "right_eye|left_eye"}, {"Snecko", "eye", "pupil|iris"}, {"Shelled Parasite", "lowerbody", "mouth"}, {"Centurion", "shield", "shieldhandles"}, {"Champ", "sword", "swordhilt"}, {"Champ", "shield", "handle"}};
    for (auto& x : k) if (id == x.id && holds(off, x.off) && holds(part, x.with)) return true;
    return false;
}
inline float weight(const std::string& id) {        // light ones fly further
    for (const char* x : {"FuzzyLouseDefensive", "FuzzyLouseNormal", "AcidSlime_S", "SpikeSlime_S", "GremlinWarrior", "GremlinThief", "GremlinFat", "GremlinTsundere", "GremlinWizard", "Byrd", "Repulsor", "Spiker", "Exploder", "BronzeOrb", "Dagger"}) if (id == x) return 1.5f;
    for (const char* x : {"SpikeSlime_L", "AcidSlime_L", "GremlinNob", "BanditBear", "Maw", "WrithingMass", "Serpent", "Transient", "TheGuardian", "SlimeBoss", "Champ", "BronzeAutomaton", "GiantHead", "Donu", "Deca", "TimeEater", "AwakenedOne", "CorruptHeart", "SpireSpear", "SpireShield"}) if (id == x) return 0.6f;
    return 1;
}

struct Doll {
    struct Body { float x = 0, y = 0, vx = 0, vy = 0, rot = 0, av = 0, turned = 0, last = 0; } m;
    struct Wobble { float rot = 0, av = 0, pose = 0, limit = 0, pull = 0; int depth = 0, parent = -1; bool seen = false, limb = false, loose = false; };
    struct Part { const spine::Attachment* a; int slot; float x, y, vx = 0, vy = 0, rot = 0, av = 0, relX = 0, relY = 0; int on = -1; std::vector<float> v; };   // on: the part it stays with; v: its corners round its middle
    std::vector<Wobble> w; std::vector<Part> parts; std::vector<const spine::Attachment*> fades;
    std::string id; bool zero = false, allZero = false; float ground = 0, left = 50, right = 1850, top = 1100, unit = 1, flip = 1, offX = 0, offY = 0, age = 0, fade = 0;
    int bone = -1;                                   // the one turned with the body; none: the root
    bool burst = false; float burstT = 0;            // the Exploder's second explosion

    static int boneOf(const spine::Skeleton& sk, const char* list, bool clothes) {
        for (const char* p = list; *p;) {
            const char* e = std::strchr(p, '|'); const std::string n(p, e ? (size_t)(e - p) : std::strlen(p));
            for (auto& it : sk.drawList()) if (it.attachment->name == n) return sk.data.slots[it.slot].bone;
            const int b = sk.data.findBone(n); if (b >= 0) return b;
            if (!e) break;
            p = e + 1;
        }
        for (const char* n : {"body", "torso", "chest", "spine", "hip", "pelvis", "trunk"}) if (const int b = sk.data.findBone(n); b >= 0) return b;
        if (clothes) for (const char* n : {"shirt", "cloak"}) if (const int b = sk.data.findBone(n); b >= 0) return b;
        return -1;
    }
    static bool comesOff(const std::string& id, const std::string& name, float over, bool all) {
        if (all) return name.find("shadow") == std::string::npos;
        if (holds(name, "weapon|sword|blade|staff|wand|rod|dagger|spear|axe|club|mace|bow|shield|orb|crystal|gem|whip")) return true;
        const Kind& k = kind(id);
        if (*k.off == '*' ? name.find("shadow") == std::string::npos : holds(name, k.off)) return true;
        return holds(name, k.limbs) && over >= 25 && rnd(0, 1) < std::min(2 + (over - 25) * 1.92f, 50.0f) / 100;
    }
    // The push: by how far the last hit went past the health left (20 when nothing hit it), and by weight
    struct Push { float h, v, a; };
    Push push(float over, bool player) const {
        const float r = std::clamp(over / 50, 0.0f, 1.0f), lo = player ? 0.5f : 0.2f, t = player ? 0.6f : 0.3f, s = player ? 0.8f : 0.4f, wt = weight(id) - 1;
        const float v = over <= 5 ? t : over <= 19 ? t + (s - t) * (over - 5) / 14 : over < 20 ? s + (1 - s) * (over - 19) : 1 + 0.3f * std::min(1.0f, (over - 20) / 30);
        return {(lo + (1.5f - lo) * r) * (1 + wt), v * (1 + wt * 0.7f), (t + (1.4f - t) * r) * (1 + wt * 0.8f)};
    }

    // sk: posed as it died (null: a picture, turned about its middle at x, y). x, y: its feet; units: game pixels in one of the skeleton's
    void make(const spine::Skeleton* sk, const std::string& who, float x, float y, float groundY, float units, float flipX, float over, bool player, float playerX, const Options& o) {
        id = who; ground = groundY; unit = units; flip = flipX; allZero = o.zero; zero = o.zero || id == "BronzeOrb";
        m.x = x; m.y = y; m.av = rnd(-144, 144);
        if (sk) {
            const Kind& k = kind(id); const int mid = boneOf(*sk, k.body, true); bone = boneOf(*sk, k.body, false);
            if (mid >= 0) { m.x += flip * sk->bones[mid].worldX * unit; m.y += sk->bones[mid].worldY * unit; } else m.y += id == "TheGuardian" ? -60 : 60;
            offX = x - m.x; offY = y - m.y;
            std::vector<bool> off(sk->drawList().size()); const spine::Attachment* shadow = nullptr;
            auto add = [&](const spine::DrawItem& it, int on) {
                Part p; p.a = it.attachment; p.slot = it.slot; p.on = on; p.v.resize(it.vertexCount * 2); float cx = 0, cy = 0;
                for (int i = 0; i < it.vertexCount; i++) { p.v[2 * i] = x + flip * sk->world[2 * (it.firstVertex + i)] * unit; p.v[2 * i + 1] = y + sk->world[2 * (it.firstVertex + i) + 1] * unit; cx += p.v[2 * i]; cy += p.v[2 * i + 1]; }
                p.x = cx / it.vertexCount; p.y = cy / it.vertexCount;
                for (int i = 0; i < it.vertexCount; i++) { p.v[2 * i] -= p.x; p.v[2 * i + 1] -= p.y; }
                if (on >= 0) { p.relX = p.x - parts[on].x; p.relY = p.y - parts[on].y; }
                parts.push_back(std::move(p));
            };
            for (size_t i = 0; i < off.size(); i++) { const auto& it = sk->drawList()[i]; if (it.vertexCount > 0 && comesOff(id, low(it.attachment->name), over, o.shatter)) { off[i] = true; add(it, -1); } }
            const int loose = (int)parts.size();
            for (size_t i = 0; i < off.size(); i++) if (!off[i]) { const auto& it = sk->drawList()[i]; const std::string n = low(it.attachment->name);
                for (int p = 0; p < loose; p++) if (it.vertexCount > 0 && goesWith(id, low(parts[p].a->name), n)) { off[i] = true; add(it, p); break; }
                if (!shadow && (sk->data.slots[it.slot].name == "shadow" || sk->data.bones[sk->data.slots[it.slot].bone].name == "shadow" || n.find("shadow") != std::string::npos)) fades.push_back(shadow = it.attachment);
                else if (holds(n, id == "Dagger" ? "glow" : id == "SnakePlant" ? "leafshadow" : id == "WrithingMass" ? "bgcolor" : "")) fades.push_back(it.attachment); }
            const bool free = std::string("|FuzzyLouseNormal|FuzzyLouseDefensive|AcidSlime_S|SpikeSlime_S|AcidSlime_M|SpikeSlime_M|").find("|" + id + "|") != std::string::npos;
            w.resize(sk->bones.size());
            for (size_t b = 0; b < w.size(); b++) {
                Wobble& q = w[b]; const auto& d = sk->data.bones[b]; q.parent = d.parent; q.depth = d.parent < 0 ? 0 : w[d.parent].depth + 1; q.pose = sk->bones[b].rotation;
                bool gone = false; for (size_t i = 0; i < off.size(); i++) if (sk->data.slots[sk->drawList()[i].slot].bone == (int)b) { q.seen = true; if (off[i]) gone = true; }
                std::string n = low(d.name); q.loose = free && !(id.compare(0, 10, "FuzzyLouse") == 0 && n.find("ant") != std::string::npos);
                for (const char* l : {"arm", "leg", "wing"}) if (n.compare(0, std::strlen(l), l) == 0) { const std::string e = n.substr(std::strlen(l)); for (const char* s : {"", "_bg", "_fg", "l", "r", "left", "right"}) if (e == s) q.limb = q.seen; }
                q.limit = q.seen ? (q.depth ? std::max(25.0f, 45 - q.depth * 2.0f) : 60) : q.depth ? std::max(12.0f, 25 - (float)q.depth) : 45; q.pull = q.seen ? 0.2f : 0.4f;
                const float less = std::min(q.depth * 0.08f, 0.4f);
                q.av = rnd(-360, 360) * (1 - less) * (gone ? rnd(1.2f, 1.8f) : q.limb ? rnd(1.8f, 2.5f) * (1 - less * 0.3f) : q.seen ? rnd(0.8f, 1.3f) * (1 - less * 0.2f) : rnd(0.2f, 0.5f) * (1 - less * 0.5f));
                q.rot = rnd(-2, 2);
            }
        }
        const Push p = push(over, player); float fx = rnd(600, 900), fy = rnd(1000, 1500);
        if (player) { fx *= -p.h; fy *= p.v; for (auto& q : w) q.av *= p.a; } else if (x < playerX) fx = -fx;
        m.vx += fx * 0.8f * p.h; m.vy += fy * 0.8f * p.v;
        const float spin = std::min(std::max(0.0f, m.vy) / 1200, 0.5f);
        m.av += rnd(-72, 72) * (1 + spin * 0.3f) * p.a;
        for (auto& q : parts) { q.vx += (fx * rnd(0.5f, 1.2f) + rnd(-75, 75)) * p.h; q.vy += (fy * rnd(0.4f, 1.0f) + rnd(-50, 100)) * p.v; q.av += rnd(-360, 360) * (1 + spin * 0.5f) * p.a; }
        for (auto& q : w) q.av += rnd(-90, 90) * (1 + spin * 0.5f) * p.a;
    }
    bool settled() const { return std::fabs(m.vx) + std::fabs(m.vy) + std::fabs(m.av) / 10 < 25 && m.y <= ground + 10; }
    void step() {
        age += kDt; fade = std::min(0.5f, fade + kDt);
        body(); for (auto& p : parts) part(p);
        const bool still = settled(); for (auto& q : w) wobble(q, still);
    }
    // The pose into sk, its loose parts last, as they are drawn over the rest. x, y: where its feet go
    void pose(spine::Skeleton& sk, float& x, float& y) const {
        float r = std::fmod(m.rot, 360.0f); if (r < 0) r += 360;
        for (size_t b = 0; b < w.size(); b++) sk.bones[b].rotation = w[b].pose + w[b].rot;
        if (bone >= 0) sk.bones[bone].rotation = sk.data.bones[bone].rotation + r; else if (!w.empty()) sk.bones[0].rotation = r;
        sk.finish();
        if (bone >= 0) { x = m.x - flip * sk.bones[bone].worldX * unit; y = m.y - sk.bones[bone].worldY * unit; } else { x = m.x + offX; y = m.y + offY; }
        auto& it = sk.drawItems(); size_t n = 0; std::vector<spine::DrawItem> last(parts.size());
        for (size_t i = 0; i < it.size(); i++) {
            size_t p = 0; while (p < parts.size() && (parts[p].a != it[i].attachment || parts[p].slot != it[i].slot)) p++;
            if (p == parts.size()) { for (auto* f : fades) if (f == it[i].attachment) it[i].color.a *= 1 - fade / 0.5f; it[n++] = it[i]; continue; }
            last[p] = it[i]; const Part& q = parts[p]; const float c = std::cos(q.rot * kRad), s = std::sin(q.rot * kRad);
            for (int k = 0; k < it[i].vertexCount && 2 * k + 1 < (int)q.v.size(); k++) { float* o = &sk.world[2 * (it[i].firstVertex + k)];
                o[0] = (q.x + q.v[2 * k] * c - q.v[2 * k + 1] * s - x) / (unit * flip); o[1] = (q.y + q.v[2 * k] * s + q.v[2 * k + 1] * c - y) / unit; }
        }
        it.resize(n); for (auto& l : last) if (l.attachment) it.push_back(l);
    }

private:
    void body() {
        if (!zero) m.vy += kGravity * kDt;
        m.x += m.vx * kDt; m.y += m.vy * kDt; m.rot += m.av * kDt;
        if (m.y > ground + 5 && m.vy > 200) m.av *= 1 + std::min(m.vy / 600, 1.0f) * 0.02f;
        auto wall = [&](float at) { m.x = at; m.vx *= -0.4f; m.vy *= 0.7f; m.av += rnd(-90, 90) * (1 + std::fabs(m.vx) / 800 * 0.3f); };
        if (m.x > right && m.vx > 0) wall(right);
        if (m.x < left && m.vx < 0) wall(left);
        if (m.y > top && m.vy > 0) { m.y = top; m.vy *= -0.6f; m.av += rnd(-120, 120) * (1 + std::fabs(m.vy) / 600 * 0.4f); }
        if (m.y <= ground && m.vy <= 0) {
            m.y = ground;
            if (m.vy < -200) { m.vy *= -0.4f; m.vx *= 0.8f; m.av *= 0.6f; } else { m.vy = 0; m.vx *= 0.92f; m.av *= 0.85f; }
        }
        m.vx *= 0.999f; if (m.y > ground) m.av *= 0.999f;
        float d = m.rot - m.last; if (d > 180) d -= 360; else if (d < -180) d += 360;
        const bool down = m.y <= ground + 1;
        if (down && std::fabs(m.vx) + std::fabs(m.vy) < 150) { m.turned += std::fabs(d); m.av *= 1 - std::min(0.02f * m.turned / 360, 0.3f); }
        else { if (!down || std::fabs(m.vy) > 100) m.turned = 0; m.av *= 0.9995f; }
        m.last = m.rot;
    }
    void part(Part& p) {
        if (p.on >= 0) {
            const Part& q = parts[p.on]; const float c = std::cos(q.rot * kRad), s = std::sin(q.rot * kRad);
            p.x = q.x + p.relX * c - p.relY * s; p.y = q.y + p.relX * s + p.relY * c; p.rot = q.rot + rnd(-0.05f, 0.05f); return;
        }
        if (!allZero) p.vy += kGravity * kDt;
        p.x += p.vx * kDt; p.y += p.vy * kDt; p.rot += p.av * kDt;
        if (p.y < ground && p.vy < 0) { p.y = ground; if (p.vy < -150) { p.vy *= -0.4f; p.vx *= 0.85f; p.av *= 0.6f; } else { p.vy = 0; p.vx *= 0.95f; p.av *= 0.7f; } }
        if (p.y > top && p.vy > 0) { p.y = top; if (p.vy > 150) { p.vy *= -0.5f; p.vx *= 0.85f; p.av = rnd(-450, 450); } else { p.vy = 0; p.vx *= 0.95f; p.av *= 0.8f; } }
        if (p.x > right + 60 && p.vx > 0) { p.x = right + 60; p.vx *= -0.7f; p.av = rnd(-360, 360); }
        if (p.x < left - 40 && p.vx < 0) { p.x = left - 40; p.vx *= -0.7f; p.av = rnd(-360, 360); }
        if (p.y > ground) { p.vx *= 0.999f; p.av *= 0.999f; }
    }
    void wobble(Wobble& q, bool still) {
        if (still) { q.av = 0; return; }             // it lies still
        const float speed = std::sqrt(m.vx * m.vx + m.vy * m.vy); const bool air = std::fabs(m.vy) > 30 || speed > 150, hit = m.y <= ground + 5;
        q.rot += q.av * kDt;
        if (q.depth && hit && air && !q.loose) {
            const float pr = (q.parent >= 0 ? w[q.parent].rot : 0) * q.pull, rel = q.rot - pr, most = q.limit * (1 - std::min(q.depth * 0.05f, 0.3f));
            if (std::fabs(rel) > most) { q.rot = q.rot * 0.99f + (pr + (rel < 0 ? -most : most)) * 0.01f; q.av *= 1 - (std::fabs(rel) - most) / most * 0.1f; }
        }
        const float over = std::max(0.0f, std::fabs(q.rot) - q.limit) / q.limit;
        const float keep = !hit ? 0.995f : air ? 0.98f : 0.92f + 0.06f * std::min(speed / 200, 1.0f) - over * 0.05f;
        q.av *= std::max(0.7f, keep);
        if (over > 0.2f && (!hit || air) && !q.loose) q.av -= (q.rot < 0 ? -1 : 1) * over * (hit ? 5 : 3);
    }
};
} // namespace ragdoll
