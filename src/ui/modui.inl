// Converted PC mods (src/modding, tools/modconv) for the UI: found in sdmc:/3ds/sts3ds/mods/<folder> as the game starts, their texts and
// pictures beside the game's own, and which are on (mods.txt). Included by proto.cpp before the first of its tables' users.
namespace modui {
using namespace sts::modding;
constexpr const char* kDir = "sdmc:/3ds/sts3ds/mods"; constexpr const char* kList = "sdmc:/3ds/sts3ds/mods.txt";
constexpr int kIcon = 100000;                        // img(g_sheet, kIcon + 2 * power + big): a mod's power
struct Row { std::string id, name, author, version, about, error; bool on; int cards = 0, relics = 0; sts::modding::Mod* mod = nullptr; std::vector<bool> opt;   // opt: its options (Mod::options), on or off
             bool plays() const { return on && mod && mod->plays(); } };
std::vector<Row> rows;                               // every folder found, those that can't be used too
struct Icon { std::string id, name, path; C2D_SpriteSheet sh = nullptr; bool tried = false; };
std::vector<Icon> icons;
std::vector<spr::CardDesc> descs; std::vector<spr::RelicText> relTexts; std::vector<std::string> relPaths;
std::vector<Icon> relSmall; int baseCards = 0;
struct Pot { const PotionDef* def; spr::PotionText t; int icon; const char* like; bool set; };
std::vector<Pot> pots;                               // the mods' potions, in kPotions' order
struct Word { std::string names; spr::KeywordTip tip; const sts::modding::Mod* mod; };
std::vector<Word> words;                             // and their keywords

inline bool any() { for (auto& r : rows) if (r.plays()) return true; return false; }   // one that changes the game itself
// Minty Spire (minty.inl): its options, by its own names for them
enum Minty { M_ALWAYS, M_HALF, M_BOSSNAME, M_IRONCHAD, M_SUM, M_INCOMING, M_KEYWORDS, M_MINIMAP, M_ECHO, M_AFFORD, M_HAND, M_PREVIEW, M_PURGE, M_BIGPOW, M_CREDITS, M_COUNT };
bool g_minty[M_COUNT] = {};
inline bool minty(Minty m) { return g_minty[m]; }
inline const Row* mintyRow() { for (auto& r : rows) if (r.id == "mintyspire" && r.on && r.mod) return &r; return nullptr; }
struct Fast { int steps = 0; bool instant = false; } g_fast;   // Super Fast Mode: steps more a frame, and what moves to a place there at once
inline void fastSet() {
    g_fast = Fast{};
    for (auto& r : rows) if (r.id == "superfastmode" && r.on && r.mod) for (size_t i = 0; i < r.mod->options.size() && i < r.opt.size(); i++) if (r.opt[i]) {
        const std::string& k = r.mod->options[i].key; if (k == "isDeltaMultiplied") g_fast.steps = 1; else if (k == "deltaMultiplier3") g_fast.steps += g_fast.steps; else if (k == "isInstantLerp") g_fast.instant = true; }
}
ragdoll::Options g_rag;                              // Ragdoll Physics (ragdoll.h)
inline void ragSet() {
    g_rag = {};
    for (auto& r : rows) if (r.id == "RagdollPhysics" && r.on && r.mod) { g_rag.on = true; for (size_t i = 0; i < r.mod->options.size() && i < r.opt.size(); i++) {
        const std::string& k = r.mod->options[i].key; const bool v = r.opt[i];
        if (k == "enableZeroGravity") g_rag.zero = v; else if (k == "enableImageRagdolls") g_rag.image = v; else if (k == "enableQuickDespawn") g_rag.quick = v; else if (k == "enableAllShatter") g_rag.shatter = v; else if (k == "enablePlayerRagdolls") g_rag.player = v; } }
}
inline void mintySet() {
    fastSet(); ragSet();
    static const char* const kKey[M_COUNT] = {"", "ShowHalfHealth", "ShowBossName", "Ironchad", "SummedDamage", "TotalIncomingDamage", "RemoveBaseKeywords", "ShowMiniMap", "ShowEchoFormReminder",
                                              "WarnItemAffordability", "MakeHandTransparent", "ShowUpdatePreview", "PurgeCostDisplay", "BiggerPowerFonts", "CreditsSkip"};
    for (bool& b : g_minty) b = false;
    const Row* r = mintyRow(); if (!r) return;
    g_minty[M_ALWAYS] = true;
    for (size_t i = 0; i < r->mod->options.size() && i < r->opt.size(); i++) for (int k = 1; k < M_COUNT; k++) if (r->mod->options[i].key == kKey[k]) g_minty[k] = r->opt[i];
}
inline std::string mintyDir() { const Row* r = mintyRow(); return r ? r->mod->dir : ""; }
inline std::string mintyText(const char* key, const char* other) {   // in the game's language where the mod has it
    if (const Row* r = mintyRow()) for (const std::string& k : {std::string(key) + "." + lang::kAll[lang::now].code, std::string(key)}) for (auto& t : r->mod->texts) if (t.first == k) return t.second + " ";
    return other;
}
inline std::string optionText(const sts::modding::Mod& m, size_t i) {
    const std::string k = m.options[i].key + "." + lang::kAll[lang::now].code; for (auto& t : m.texts) if (t.first == k) return t.second;
    return m.options[i].text;
}
// What a run's save is called on top of its class: each set of mods has its own, so a run never loses the cards it was begun with
inline std::string savePrefix() {
    std::vector<std::string> v; for (auto& r : rows) if (r.plays()) v.push_back(r.id);
    if (v.empty()) return "";
    std::sort(v.begin(), v.end()); u32 h = 2166136261u; for (auto& s : v) { for (char c : s) h = (h ^ (u8)c) * 16777619u; h = (h ^ 10) * 16777619u; }
    char b[24]; std::snprintf(b, sizeof b, "mods_%08lx_", (unsigned long)h); return b;
}
inline void store() { std::string s; for (auto& r : rows) { s += r.id + "=" + (r.on ? "1" : "0") + "\n"; if (r.mod) for (size_t i = 0; i < r.opt.size(); i++) s += r.id + "." + r.mod->options[i].key + "=" + (r.opt[i] ? "1" : "0") + "\n"; } disk::write(kList, std::move(s)); }
inline void set(int i, bool on) { rows[i].on = on; if (rows[i].mod) rows[i].mod->on = on; applyMods(); ach::modsInPlay = any(); mintySet(); store(); }
inline void setOption(int i, int o) { rows[i].opt[o] = !rows[i].opt[o]; mintySet(); store(); }
inline void load() {                                 // once, before anything points into the card and relic tables
    workshop::settle(kDir);                          // what was fetched or taken out the last time
    DIR* d = opendir(kDir); if (!d) return;
    std::vector<std::string> names; while (dirent* e = readdir(d)) if (e->d_name[0] != '.' && names.size() < 64) names.push_back(e->d_name);
    closedir(d); std::sort(names.begin(), names.end());
    std::string kept; disk::read(kList, kept); kept = "\n" + kept;
    std::vector<std::unique_ptr<sts::modding::Mod>> ok;
    for (auto& n : names) {
        auto m = loadMod(std::string(kDir) + "/" + n); if (!m) continue;
        for (auto& r : rows) if (r.id == m->id && m->error.empty()) m->error = "installed twice";
        m->on = kept.find("\n" + m->id + "=0\n") == std::string::npos;
        rows.push_back({m->id, m->name, m->author, m->version, m->about, m->error, m->on, (int)m->cards.size(), (int)m->relics.size(), m->error.empty() ? m.get() : nullptr, {}});
        for (auto& o : m->options) { const std::string k = "\n" + m->id + "." + o.key + "="; rows.back().opt.push_back(o.def ? kept.find(k + "0\n") == std::string::npos : kept.find(k + "1\n") != std::string::npos); }
        if (m->error.empty()) ok.push_back(std::move(m));
    }
    if (ok.empty()) return;
    mintySet();
    for (auto& m : ok) for (auto& p : m->powers) icons.push_back({p.id, p.name, *p.img ? m->dir + "/" + p.img : ""});
    for (auto& m : ok) for (auto& k : m->keywords) {
        const char* first = k.names; words.push_back({std::string("|") + k.names + "|", {first, first, k.title, k.desc}, m.get()});
    }
    baseCards = kCardDefCount; const int baseRel = kRelicDefCount; installMods(std::move(ok));
    for (int i = baseCards; i < kCardDefCount; i++) { int k = 0; sts::modding::Mod* m = modOfCard(&kCardDefs[i], &k); auto& c = m->cards[k]; descs.push_back({c.def.id, c.name, c.desc, c.upDesc, {"", "", ""}}); }
    for (int i = baseRel; i < kRelicDefCount; i++) {
        int k = 0; sts::modding::Mod* m = modOfRelic(&kRelicDefs[i], &k); auto& r = m->relics[k]; relTexts.push_back({r.def.id, r.name, r.flavor, {r.desc, "", "", ""}, 1});
        std::string p = m->dir + "/" + r.img; relPaths.push_back(p); relSmall.push_back({r.def.id, "", p.size() > 4 ? p.substr(0, p.size() - 4) + "_s.t3x" : p});
    }
    for (int i = 0; i < kPotionCount; i++) { sts::modding::Mod* m = nullptr; if (auto* p = modPotion(&kPotions[i], &m)) {
        icons.push_back({std::string("potion:") + p->def.id, "", *p->img ? m->dir + "/" + p->img : ""});
        pots.push_back({&kPotions[i], {p->def.id, p->name, p->desc, 0, 0, nullptr, -1, -1, -1, -1}, (int)icons.size() - 1, p->like, false}); } }
}
inline C2D_SpriteSheet sheet(Icon& i) {
    if (!i.tried) { i.tried = true; if (!i.path.empty()) i.sh = C2D_SpriteSheetLoad(i.path.c_str()); if (i.sh) C3D_TexSetFilter(C2D_SpriteSheetGetImage(i.sh, 0).tex, GPU_LINEAR, GPU_LINEAR); }
    return i.sh;
}
// a potion's words and pictures: its own, or without them (a shared mod) those of the game's in the same bottle
inline const spr::PotionText* potion(const PotionDef* p) {
    for (auto& q : pots) if (q.def == p) {
        if (!q.set) {
            q.set = true;
            if (sheet(icons[q.icon])) { q.t.sprS = kIcon + 2 * q.icon; q.t.sprL = q.t.sprS + 1; }
            else for (auto& o : spr::kPotionText) if (!std::strcmp(o.id, q.like)) { const char *id = q.t.id, *name = q.t.name; q.t = o; q.t.id = id; q.t.name = name; q.t.descAlt = nullptr; }
        }
        return &q.t;
    }
    return nullptr;
}
inline const Pot* potOf(const spr::PotionText* t) { for (auto& q : pots) if (&q.t == t) return &q; return nullptr; }
inline const spr::KeywordTip* keyword(const std::string& w) { for (auto& k : words) if (k.mod->on && k.names.find("|" + w + "|") != std::string::npos) return &k.tip; return nullptr; }
inline int power(const std::string& id) { for (size_t i = 0; i < icons.size(); i++) if (icons[i].id == id && sheet(icons[i])) return kIcon + 2 * (int)i; return -1; }
inline const char* powerName(const std::string& id) { for (auto& i : icons) if (i.id == id && !i.name.empty()) return i.name.c_str(); return nullptr; }
inline const spr::CardDesc* desc(const CardDef* d) { const int i = baseCards ? (int)(d - kCardDefs) - baseCards : -1; return i >= 0 && i < (int)descs.size() ? &descs[i] : nullptr; }
inline std::string cardPath(const CardDef* d) { sts::modding::Mod* m = modOfCard(d); return m ? m->dir + "/" + d->art : ""; }
// 0: 72 px, 1: the bar's 44, 2: its outline
inline C2D_Image relic(int i, int which) { static const C2D_Image none{}; if (i < 0 || i >= (int)relSmall.size()) return none; C2D_SpriteSheet s = sheet(relSmall[i]); return s ? C2D_SpriteSheetGetImage(s, which) : none; }
}
