#include <atomic>
#include <malloc.h>
#include <dirent.h>
#include "modding/modding.h"
#include "net/changes.h"
#include "net/updater.h"
#include "net/workshop.h"
#include "platform/disk.h"
#include <new>
#include "core/lang.h"
#include "lang.h"
#include "ui/proto.h"
#include "gfx/pace.h"
#include <3ds.h>
#include <citro2d.h>
#include <algorithm>
#include <functional>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include "content/content.h"
#include "core/unlocks.h"
#include "core/character.h"
#include "core/combat.h"
#include "core/score.h"
#include "core/runhistory.h"
#include <ctime>
#include "core/mapgen.h"
#include "core/potion.h"
#include "core/rewards.h"
#include "core/rooms.h"
#include "core/events.h"
#include "core/shop.h"
#include "core/seed.h"
#include "core/mods.h"
#include "ui/sprites.gen.h"
#include "gfx/spine_render.h"
#include "ui/font.h"
#include "audio/sfx.h"
#include "audio/music.h"
#include "spine/anim_state.h"
#include "spine/ragdoll.h"
#include <cstdlib>
#include <cmath>
#include <map>
#include <set>
#include <sys/stat.h>

// Combat screen on the real rules (src/core/combat.*). Top: battlefield, intents, HP, block, powers, damage numbers.
// Bottom: energy, focused-card text, piles, hand, End Turn. Controls (every action works without touch):
//   D-pad left/right  focus a card        A  select, A again plays (enemy cards: pick a target, A confirms)
//   tap a card        select; tap again plays; drag a card up past the line plays it
//   B  cancel         L  inspect the focused card on the top screen (hold to peek)
//   SELECT or the button  end turn       A after a fight  next fight     START  quit
//   R (dev builds only)  skip to the next encounter
// Card names and text come from a small table until localisation is loaded from the user's game.
namespace proto {
#if defined(STS3DS_DEV)
// dev: what a frame's CPU time goes to: PROF("name") times its scope; the overlay lists the dearest
struct Prof { const char* n; double ms = 0; u64 t = 0; };
static std::vector<Prof> g_prof; static std::vector<u64> g_spike;
struct ProfScope { int i; u64 t0; ProfScope(const char* n) { i = -1; for (int k = 0; k < (int)g_prof.size(); k++) if (g_prof[k].n == n) i = k; if (i < 0) { i = (int)g_prof.size(); g_prof.push_back({n}); } t0 = svcGetSystemTick(); }
                   ~ProfScope() { const u64 d = svcGetSystemTick() - t0; g_prof[i].t += d; if (g_spike.size() <= (size_t)i) g_spike.resize(i + 1, 0); g_spike[i] += d; } };
#define PROF(n) ProfScope prof_##__LINE__(n)
#else
#define PROF(n) ((void)0)
#endif
#if defined(STS3DS_DEVFILE)
// dev: sdmc:/prof.txt gets what each part of startFight took
static void fightLog(const char* what) { static u64 last = 0; const u64 now = svcGetSystemTick(); if (FILE* f = std::fopen("sdmc:/prof.txt", "a")) { std::fprintf(f, "fight %s +%.1f ms\n", what, (now - last) * 1000.0 / SYSCLOCK_ARM11); std::fclose(f); } last = svcGetSystemTick(); }
#define FIGHTLOG(w) fightLog(w)
#else
#define FIGHTLOG(w) ((void)0)
#endif
namespace {
using namespace sts;

// The game's preferences that outlive a run (CardCrawlGame.playerPref, TipTracker's STSTips): key = integer lines in
// sdmc:/3ds/sts3ds/prefs.txt, read once, written on every change.
struct Prefs {
    std::map<std::string, int> v; bool loaded = false;
    std::string path = pathFor(0);
    // each profile's own file (SaveHelper.slotName: slot 0 plain, the others prefixed with their number)
    static std::string pathFor(int slot) { return slot == 0 ? "sdmc:/3ds/sts3ds/prefs.txt" : "sdmc:/3ds/sts3ds/" + std::to_string(slot) + "_prefs.txt"; }
    void use(int slot) { path = pathFor(slot); v.clear(); loaded = false; }
    void load() {
        loaded = true;
        std::string s; disk::read(path, s);
        for (size_t at = 0; at < s.size();) {
            size_t e = s.find('\n', at); if (e == std::string::npos) e = s.size();
            const size_t q = s.find('=', at);
            if (q < e && q > at) v[s.substr(at, q - at)] = std::atoi(s.c_str() + q + 1);
            at = e + 1;
        }
    }
    int get(const char* k, int def = 0) { if (!loaded) load(); auto it = v.find(k); return it == v.end() ? def : it->second; }
    void put(const char* k, int x) {
        if (!loaded) load();
        v[k] = x; save();
    }
    void save() const {
        std::string s; for (auto& e : v) s += e.first + "=" + std::to_string(e.second) + "\n";
        disk::write(path, std::move(s));
    }
} g_prefs;
// Note For Yourself's card (NOTE_CARD, NOTE_UPGRADE), kept from run to run: "NOTE_CARD.<card id>" = its upgrades + 1, as
// the prefs hold only numbers.
namespace note {
inline std::string card(int& upgrades) {
    if (!g_prefs.loaded) g_prefs.load();
    for (auto& e : g_prefs.v) if (e.first.rfind("NOTE_CARD.", 0) == 0) { upgrades = e.second - 1; return e.first.substr(10); }
    upgrades = 0; return "Iron Wave";
}
inline void leave(const std::string& id, int upgrades) {
    if (!g_prefs.loaded) g_prefs.load();
    for (auto it = g_prefs.v.begin(); it != g_prefs.v.end();) it = it->first.rfind("NOTE_CARD.", 0) == 0 ? g_prefs.v.erase(it) : std::next(it);
    g_prefs.put(("NOTE_CARD." + id).c_str(), upgrades + 1);
}
}
// CharStat: each character's lifetime stats (the original's IRONCLAD / THE_SILENT / ... pref files), kept in the
// profile's prefs as "<CLASS>.<key>"; times in whole seconds. `cur` is the class the run being played or ended is.
namespace charstat {
inline sts::PlayerClass cur = sts::PlayerClass::Ironclad;
inline std::string key(sts::PlayerClass c, const char* k) { return std::string(sts::characterDef(c).id) + "." + k; }
inline int get(const char* k, sts::PlayerClass c) { return g_prefs.get(key(c, k).c_str(), 0); }
inline int get(const char* k) { return get(k, cur); }
inline void put(const char* k, int v) { g_prefs.put(key(cur, k).c_str(), v); }
inline void add(const char* k, int n = 1) { put(k, get(k) + n); }
inline void atLeast(const char* k, int v) { if (v > get(k)) put(k, v); }
}
// UnlockTracker.markCardAsSeen / markRelicAsSeen: what the profile has met ("SEEN.C.<id>", "SEEN.R.<id>" in its prefs).
// Marked where it is owned, offered or made; flush() writes the new ones together.
namespace seen {
inline bool fresh = false;
inline std::string key(char kind, const char* id) { return std::string("SEEN.") + kind + "." + id; }
inline bool has(char kind, const char* id) { return g_prefs.get(key(kind, id).c_str(), 0) != 0; }
inline bool known(char kind, const char* id) { return has(kind, id) || g_prefs.get("Unlock Everything", 0) != 0; }   // the Compendium's: the port's setting shows all
inline void mark(char kind, const char* id) { if (!has(kind, id)) { g_prefs.v[key(kind, id)] = 1; fresh = true; } }
inline void flush() { if (fresh) { fresh = false; g_prefs.put("SEEN", 1); } }
}
// UnlockTracker's achievements (achievementPref: "ACH.<KEY>" in the profile's prefs). The original's platforms show
// their own unlock popup; here a notice slides in on the top screen (toasts: kAchItems indices, oldest first).
// Settings.seedSet for the run being played: a seeded run is not a standard one (isStandardRun), so it unlocks no
// achievements, keeps no furthest ascent and leaves Neow's spirits alone (Neow gives all four blessings)
inline bool g_seededRun = false;
namespace ach {
inline std::vector<std::pair<int, float>> toasts;    // item, time shown
inline std::string key(const char* k) { return std::string("ACH.") + k; }
inline bool has(const char* k) { return g_prefs.get(key(k).c_str(), 0) != 0; }
inline int index(const char* k) { for (int i = 0; i < (int)(sizeof spr::kAchItems / sizeof spr::kAchItems[0]); i++) if (!std::strcmp(spr::kAchItems[i].key, k)) return i; return -1; }
inline int count() { int n = 0; for (auto& it : spr::kAchItems) n += has(it.key); return n; }
inline bool modsInPlay = false;                       // a converted mod is on (modui)
inline void put(const char* k) {
    if (has(k)) return;
    g_prefs.put(key(k).c_str(), 1);
    if (int i = index(k); i >= 0) toasts.push_back({i, 0.0f});
}
inline void unlock(const char* k) {                   // UnlockTracker.unlockAchievement: standard runs only
    if (g_seededRun || modsInPlay) return;             // (the PC game gives none with mods either)
    put(k);
    if (count() >= 45) put("ETERNAL_ONE");            // allAchievementsExceptPlatinumUnlocked
}
}
// UnlockTracker's prefs in the profile's file: each class's "<CLASS>.UnlockLevel / UnlockProgress / UnlockCost", the
// characters unlocked "UNLOCK.<CLASS>", the bosses met "BOSS.<KEY>". The rules are core/unlocks.h's.
namespace unlocks {
inline int runAll = -1;                              // the run's own answer while one is on (RunState::allUnlocked); -1 at the menu
inline bool everythingPref() { return g_prefs.get("Unlock Everything", 0) != 0; }   // port: a setting (Settings.treatEverythingAsUnlocked)
inline sts::UnlockProgress progress(sts::PlayerClass c) {
    return {charstat::get("UnlockLevel", c), charstat::get("UnlockProgress", c), g_prefs.get(charstat::key(c, "UnlockCost").c_str(), sts::kStartingUnlockCost)};
}
inline void store(sts::PlayerClass c, const sts::UnlockProgress& p) {
    g_prefs.put(charstat::key(c, "UnlockLevel").c_str(), p.level); g_prefs.put(charstat::key(c, "UnlockProgress").c_str(), p.progress);
    g_prefs.put(charstat::key(c, "UnlockCost").c_str(), p.cost);
}
inline std::string charKey(sts::PlayerClass c) { return std::string("UNLOCK.") + sts::characterDef(c).id; }
inline bool charLocked(sts::PlayerClass c, bool really = false) {   // really: whatever the setting says
    return c != sts::PlayerClass::Ironclad && (really || !everythingPref()) && !g_prefs.get(charKey(c).c_str(), 0);
}
inline void unlockChar(sts::PlayerClass c) { g_prefs.put(charKey(c).c_str(), 1); }
inline bool bossSeen(const char* k) { return g_prefs.get((std::string("BOSS.") + k).c_str(), 0) != 0; }
inline void seeBoss(const char* boss) { const char* k = sts::bossSeenKey(boss); if (k && !bossSeen(k)) g_prefs.put((std::string("BOSS.") + k).c_str(), 1); }
// The locks the pools and the Compendium read: the profile's, or none
inline void apply() {
    if (runAll >= 0 ? runAll != 0 : everythingPref()) { sts::unlockEverything(); return; }
    int lv[sts::kClassCount]; for (int c = 0; c < sts::kClassCount; c++) lv[c] = progress((sts::PlayerClass)c).level;
    sts::setUnlockLevels(lv);
}
// A profile from before the unlocks (a run ended, or one saved): it keeps the characters it could play and has met the
// bosses; its cards and relics start at the first level, as nothing recorded them.
inline void load(bool hasProfile, bool hasSave) {
    if (hasProfile && !g_prefs.get("UNLOCKS", 0)) {
        bool old = hasSave;
        for (int c = 0; c < sts::kClassCount; c++) for (const char* k : {"LOSE_COUNT", "WIN_COUNT", "PLAYTIME"}) old |= charstat::get(k, (sts::PlayerClass)c) > 0;
        g_prefs.put("UNLOCKS", 1);
        if (old) {
            for (int c = 1; c < sts::kClassCount; c++) unlockChar((sts::PlayerClass)c);
            for (int a = 1; a <= 3; a++) for (int i = 0; i < 3; i++) seeBoss(sts::actBossKeys(a)[i].boss);
        }
    }
    apply();
}
}
// The options panel's settings (Settings.soundPref / gamePref: per profile, as SaveHelper.getPrefs names them), read
// again whenever the profile's prefs file changes, and the volumes handed to the audio. Volumes as whole percents.
struct Options {
    std::string path; int master = 50, music = 50, sound = 50; bool shake = true, blocked = false, handConf = false, autoAim = true, unlockAll = false;
    bool sum = false, fast = false, noFx = false, noGap = false;        // SHOW_DMG_SUM, FAST_MODE, DISABLE_EFFECTS (pref "Particle Effects": on = none)
    void apply() const { sfx::setGain(master * sound / 10000.0f); music::setGain(master * music / 10000.0f); sfx::setMusicGain(master * music / 10000.0f); }
    void sync() {
        if (path == g_prefs.path) return;
        path = g_prefs.path;
        master = g_prefs.get("Master Volume", 50); music = g_prefs.get("Music Volume", 50); sound = g_prefs.get("Sound Volume", 50);
        shake = g_prefs.get("Screen Shake", 1) != 0; blocked = g_prefs.get("Blocked Damage", 0) != 0; handConf = g_prefs.get("Hand Confirmation", 0) != 0;
        autoAim = g_prefs.get("Auto Aim", 1) != 0;           // port only: on by default
        sum = g_prefs.get("Summed Damage", 0) != 0; fast = g_prefs.get("Fast Mode", 0) != 0; noFx = g_prefs.get("Particle Effects", 0) != 0;
        noGap = g_prefs.get("Map No Gap", 0) != 0;           // port only: the map goes on from screen to screen, no strip lost between them
        unlockAll = unlocks::everythingPref();
        apply();
    }
} g_opt;
// The save slots (CardCrawlGame.saveSlotPref): DEFAULT_SLOT, and each slot's PROFILE_NAME and PLAYTIME (seconds).
// An empty name is an empty slot.
struct Profiles {
    int def = -1; std::string name[3]; long playtime[3] = {}; std::string language;   // language: port, its code; empty until one is picked (the console's then)
    static constexpr const char* kPath = "sdmc:/3ds/sts3ds/slots.txt";
    void load() {
        def = -1; for (auto& n : name) n.clear(); for (long& p : playtime) p = 0;
        std::string s; if (!disk::read(kPath, s)) return;
        for (size_t at = 0, e; at < s.size(); at = e + 1) {
            e = std::min(s.find('\n', at), s.size());
            const size_t q = s.find('=', at); if (q >= e) continue;
            const std::string k = s.substr(at, q - at); std::string val = s.substr(q + 1, e - q - 1);
            while (!val.empty() && val.back() == '\r') val.pop_back();
            if (k == "DEFAULT_SLOT") def = std::atoi(val.c_str());
            if (k == "LANGUAGE") language = val;
            for (int i = 0; i < 3; i++) {
                if (k == "PROFILE_NAME_" + std::to_string(i)) name[i] = val;
                if (k == "PLAYTIME_" + std::to_string(i)) playtime[i] = std::atol(val.c_str());
            }
        }
        if (def < -1 || def > 2) def = -1;
    }
    void save() {
        std::string s = "DEFAULT_SLOT=" + std::to_string(def) + "\n"; if (!language.empty()) s += "LANGUAGE=" + language + "\n";
        for (int i = 0; i < 3; i++) { const std::string n = std::to_string(i); s += "PROFILE_NAME_" + n + "=" + name[i] + "\nPLAYTIME_" + n + "=" + std::to_string(playtime[i]) + "\n"; }
        disk::write(kPath, std::move(s));
    }
} g_profiles;

constexpr u32 C(u8 r, u8 g, u8 b, u8 a = 255) { return C2D_Color32(r, g, b, a); }
C2D_SpriteSheet g_powers, g_powbig, g_potions;
C2D_SpriteSheet g_char; int g_charLoaded = -1;   // the run's class sheet (gfx/char_<id>.t3x) and its class
void loadCharSheet(sts::PlayerClass c);
void loadShopSheet();       // with the language's own signs, if it has any
C2D_SpriteSheet g_city;   // TheCityScene's layers and campfire (gfx/city.t3x)
C2D_SpriteSheet g_beyond; // TheBeyondScene's (gfx/beyond.t3x), loaded once a run reaches Act 3
C2D_SpriteSheet g_ending; // The Ending's art and the keys (gfx/ending.t3x), spr::kEndExtra + i through img(g_sheet, ..)
C2D_SpriteSheet g_mapBg = nullptr;     // the map's parchment at its drawn size (gfx/mapbg.t3x)
C2D_SpriteSheet g_modes = nullptr;     // the modifiers' and blights' icons (gfx/modes.t3x), loaded once something shows them
C2D_SpriteSheet g_charsel = nullptr;   // CharacterSelectScreen (gfx/charsel.t3x), loaded while the home screen shows it
C2D_SpriteSheet g_sheet, g_scene, g_map, g_relics, g_relicsL, g_camp, g_ghost, g_orbs, g_ach, g_treasure, g_shop, g_event, g_title, g_clouds, g_ftue, g_eventBg, g_options;   // ghost: Hexaghost's art   // relics: bar size + outlines; large (kRelicDefs order)
// citro2d writes depth for every pixel of a quad, clear ones too, so a card's transparent margin (the cost orb's room,
// a turned card's texture cell) hid the glow drawn just behind it. With the alpha test on, fully clear pixels are
// dropped before they touch the depth buffer.
// The depth test also passes on equal depth (citro2d's own is GREATER): sprites at the same depth then paint over each
// other in draw order. With GREATER, the soft half-clear rim of one cloud, spark or dust mote blocked the next one at
// its depth, so the room showed through every rim as a dark ring.
void stateLost();
void cutClear() { C2D_Flush(); C3D_AlphaTest(true, GPU_GREATER, 1); C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL); stateLost(); }


using ui::drawText; using ui::drawWrapped; using ui::textWidth;
using ui::F_TINY; using ui::F_SMALL; using ui::F_BODY; using ui::F_BOLD; using ui::F_BIG; using ui::F_BANNER; using ui::F_CARD; using ui::F_TITLE9; using ui::F_REG; using ui::F_LABEL; using ui::F_DESC;
using ui::setOutlineColor; using ui::drawTextInkCentred;
// Settings.GOLD_COLOR / CREAM_COLOR / RED_TEXT_COLOR / BLUE_TEXT_COLOR / GREEN_TEXT_COLOR
constexpr u32 kGold = C(239, 200, 81), kCream = C(255, 246, 226), kRed = C(255, 101, 99), kGreen = C(127, 255, 0);

extern C2D_SpriteSheet g_sheet, g_powers, g_powbig, g_potions;
// The main sheet is full: ids from spr::kPowExtra up are the Ironclad powers' icons on gfx/powers.t3x, from
// kPotExtra the potions', from kChrExtra the run's character's (its energy orb, [E] icon, shoulders, corpse)
// The buttons as the player has set them (Input Settings; InputActionSet's bindings): action i is on button phys[i]. The
// game reads the actions, by the names of their first buttons; the prompts' glyphs follow through img().
// START and SELECT trade only with each other: the prompts have no small glyph for START. A New 3DS's ZL and ZR are second
// buttons for any action (`ext`, -1 none; at first L's and R's).
namespace keymap {
constexpr int N = 8, kProceed = 6, kOptions = 7;
constexpr u32 kKey[N] = {KEY_A, KEY_B, KEY_X, KEY_Y, KEY_L, KEY_R, KEY_SELECT, KEY_START}, kExt[2] = {KEY_ZL, KEY_ZR};
constexpr int kGlyph[N] = {spr::btn_a, spr::btn_b, spr::btn_x, spr::btn_y, spr::btn_lb, spr::btn_rb, spr::btn_select, spr::btn_select};
inline int phys[N] = {0, 1, 2, 3, 4, 5, 6, 7}, ext[2] = {4, 5}; inline u32 raw = 0; inline std::string path; inline bool moved = false;
inline std::string key(int i) { return "KEYMAP." + std::to_string(i); }
inline void check() {                                     // a damaged file: back to the first buttons
    u32 seen = 0; for (int p : phys) if (p >= 0 && p < N) seen |= 1u << p;
    if (seen != (1u << N) - 1 || (phys[kProceed] != 7 && phys[kOptions] != 7)) for (int i = 0; i < N; i++) phys[i] = i;
    for (int& e : ext) if (e < -1 || e >= N) e = -1;
    moved = false; for (int i = 0; i < N; i++) moved |= phys[i] != i;
}
inline void sync() { if (path == g_prefs.path) return; path = g_prefs.path; for (int i = 0; i < N; i++) phys[i] = g_prefs.get(key(i).c_str(), i); ext[0] = g_prefs.get("KEYMAP.ZL", 4); ext[1] = g_prefs.get("KEYMAP.ZR", 5); check(); }   // each profile its own
inline void store() { for (int i = 0; i < N; i++) g_prefs.v[key(i)] = phys[i]; g_prefs.v["KEYMAP.ZL"] = ext[0]; g_prefs.put("KEYMAP.ZR", ext[1]); check(); }
inline bool takes(int a, int b) { for (int i = 0; i < N; i++) if (phys[i] == b) return !((b == 7 && a < kProceed) || (phys[a] == 7 && i < kProceed)); return false; }
inline bool assign(int a, int b) {
    if (!takes(a, b)) return false;
    for (int i = 0; i < N; i++) if (phys[i] == b) {
        std::swap(phys[i], phys[a]); break; }
    store(); return true;
}
inline void second(int a, int z) { ext[z] = ext[z] == a ? -1 : a; store(); }   // ZL or ZR: on the action, or off it again
inline void reset() { for (int i = 0; i < N; i++) phys[i] = i; ext[0] = 4; ext[1] = 5; store(); }
inline u32 map(u32 k) {
    u32 r = k & ~(KEY_ZL | KEY_ZR); for (u32 b : kKey) r &= ~b;
    for (int i = 0; i < N; i++) if (k & kKey[phys[i]]) r |= kKey[i];
    for (int z = 0; z < 2; z++) if ((k & kExt[z]) && ext[z] >= 0) r |= kKey[ext[z]];
    return r;
}
inline int glyph(int i) { for (int a = 0; a <= kProceed; a++) if (kGlyph[a] == i) return a != kProceed && phys[a] == kProceed ? spr::btn_selsmall : kGlyph[phys[a]]; return i; }
}
#include "ui/modui.inl"
const char* encounterNameOf(const std::string& key);   // history.inl's
C2D_Image img(C2D_SpriteSheet sh, int i) {
    if (sh == g_sheet && i >= modui::kIcon) return C2D_SpriteSheetGetImage(modui::icons[(i - modui::kIcon) / 2].sh, (i - modui::kIcon) & 1);
    if (keymap::moved && sh == g_sheet && i >= spr::btn_a && i <= spr::btn_select) i = keymap::glyph(i);
    if (sh == g_sheet && i >= spr::kBigExtra) return C2D_SpriteSheetGetImage(g_powbig, i - spr::kBigExtra);
    if (sh == g_sheet && i >= spr::kEndExtra) return C2D_SpriteSheetGetImage(g_ending, i - spr::kEndExtra);
    if (sh == g_sheet && i >= spr::kChrExtra) return C2D_SpriteSheetGetImage(g_char, i - spr::kChrExtra);
    if (sh == g_sheet && i >= spr::kPotExtra) return C2D_SpriteSheetGetImage(g_potions, i - spr::kPotExtra);
    if (sh == g_sheet && i >= spr::kPowExtra) return C2D_SpriteSheetGetImage(g_powers, i - spr::kPowExtra);
    return C2D_SpriteSheetGetImage(sh, i);
}
// An image about its centre, mirrored by a negative scale. C2D_DrawImage mirrors a negative size by swapping the
// texture coordinates but keeps the (negative) centre offset, so the quad lands a full width or height away; flip the
// texture coordinates here and keep the size positive instead.
bool drawCentred(C2D_Image im, float x, float y, float z, float angle, const C2D_ImageTint* t, float sx, float sy) {
    // A vertical flip is a half turn plus a horizontal flip: swapping top and bottom would make top < bottom, which
    // citro2d reads as a subtexture packed rotated, and it then samples the wrong part of the atlas (the campfire
    // cloud's puffs came out as hard-edged squares).
    Tex3DS_SubTexture st = *im.subtex;
    if (sy < 0) { sy = -sy; sx = -sx; angle += 3.14159265f; }
    if (sx < 0) { std::swap(st.left, st.right); sx = -sx; }
    im.subtex = &st;
    return C2D_DrawImageAtRotated(im, x, y, z, angle, t, sx, sy);
}
// A button by its place in keymap::kKey, 32 px wide: START and SELECT as the packer's capsule with the word on it, the others
// their glyph (taken from the sheet directly: img() would follow Input Settings once more).
float keyPill(int b, float x, float yc, float z, float a) {
    C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
    const C2D_Image im = C2D_SpriteSheetGetImage(g_sheet, keymap::kGlyph[b]);
    C2D_DrawImageAt(im, x + 16 - im.subtex->width / 2.0f, yc - 7, z, &t, 1, 1);
    if (b >= keymap::kProceed) drawText(F_TINY, b == 7 ? "START" : "SELECT", x + 16, yc - ui::inkMid(F_TINY, 'S'), z + 0.0005f, C(255, 255, 255, (u8)(255 * a)), 1, false);
    return 32;
}
float startPill(float x, float yc, float z, float a) { return keyPill(keymap::phys[keymap::kOptions], x, yc, z, a); }   // the options' button
// The stick, up as positive: the Circle Pad or a New 3DS's C-Stick, whichever is pushed further; 0 at rest
float stickY() {
    circlePosition a, b = {}; hidCircleRead(&a); if (!pace::old) irrstCstickRead(&b);
    const int v = std::abs(a.dy) >= std::abs(b.dy) ? a.dy : b.dy;
    return std::abs(v) > 20 ? (float)v : 0;
}
void draw(C2D_SpriteSheet sh, int i, float x, float y, float z = 0.5f, float s = 1.0f) {
    C2D_DrawImageAt(img(sh, i), x, y, z, nullptr, s, s);
}

struct CardText { const char* id; const char* name; int smallSpr, largeSpr; };
const CardText kCards[] = {
    {"Strike_R", "Strike", spr::card_Strike_R_s, spr::card_Strike_R_l},
    {"Defend_R", "Defend", spr::card_Defend_R_s, spr::card_Defend_R_l},
    {"Bash", "Bash", spr::card_Bash_s, spr::card_Bash_l},
    {"Slimed", "Slimed", spr::card_Slimed_s, spr::card_Slimed_l},
    {"Dazed", "Dazed", spr::card_Dazed_s, spr::card_Dazed_l},
};
const CardText* sheetCard(const Card* c) {
    for (auto& t : kCards) if (std::strcmp(t.id, c->def->id) == 0) return &t;
    return nullptr;
}
const spr::CardDesc* cardDesc(const Card* c) {
    if (const spr::CardDesc* d = modui::desc(c->def)) return d;
    static std::vector<const spr::CardDesc*> known;   // by the card's place in kCardDefs: asked for many times a frame
    if (known.empty()) {
        known.assign(kCardDefCount, nullptr);
        for (int i = 0; i < kCardDefCount; i++) for (auto& e : spr::kCardDescs) if (!std::strcmp(e.id, kCardDefs[i].id)) { known[i] = &e; break; }
    }
    if (c->def >= kCardDefs && c->def < kCardDefs + kCardDefCount) return known[c->def - kCardDefs];
    for (auto& e : spr::kCardDescs) if (!std::strcmp(e.id, c->def->id)) return &e;
    return nullptr;
}
// The card's name (localization cards.json NAME).
const char* cardName(const Card* c) {
    if (c->isLocked) return spr::kSingleCardViewText[4];
    if (c->unseen) return spr::kSingleCardViewText[5];
    const spr::CardDesc* d = cardDesc(c); const char* n = d ? d->name : c->def->id;
    if (!sts::modding::hasCardText(c)) return n;
    static std::string s[4]; static int at = 0; at = (at + 1) % 4; s[at] = sts::modding::cardText(c, n, true); return s[at].c_str();   // (two can be compared)
}
// what follows an upgraded card's name: "+", or "+2" (SearingBlow.upgrade: always the count)
std::string upMark(const Card* c) { return !c->upgraded ? "" : !std::strcmp(c->def->id, "Searing Blow") ? "+" + std::to_string(std::max(1, c->timesUpgraded)) : "+"; }
// Every other card's face lives in romfs/cards/<id>.t3x (small, then large; tools/pack_proto.py card_file), loaded the
// first time it is drawn and kept while the run's deck or an offer holds it. evictCardArt() drops the rest; the sheets
// are freed a frame later (flushCardArt, after C3D_FrameBegin has waited for the GPU), since the last frame drew them.
struct CardArt { const CardDef* def; C2D_SpriteSheet sh; std::string locked = {}; u32 used = 0; };   // locked: a locked face's file, def null
std::vector<CardArt> g_cardArt; std::vector<C2D_SpriteSheet> g_cardArtFree; u32 g_artFrame = 0;   // used: the frame it was last asked for
std::string cardPath(const CardDef* d) {
    if (std::string m = modui::cardPath(d); !m.empty()) return m;
    std::string f = "romfs:/cards/"; for (const char* p = d->id; *p; p++) f += std::isalnum((unsigned char)*p) ? *p : '_';
    return f + ".t3x";
}
std::string lockedName(const CardDef* d) {   // the class, type and rarity's locked face (tools/pack_proto.py)
    const char* col = d->color == CardColor::Colorless ? "COLORLESS" : d->color == CardColor::Green ? "GREEN" : d->color == CardColor::Blue ? "BLUE" : d->color == CardColor::Purple ? "PURPLE" : "RED";
    return std::string("locked_") + col + (d->type == CardType::Attack ? "_ATTACK_" : d->type == CardType::Power ? "_POWER_" : "_SKILL_")
           + (d->rarity == CardRarity::Rare ? "RARE" : d->rarity == CardRarity::Uncommon ? "UNCOMMON" : "COMMON");
}
CardArt* heldArt(const CardDef* d, const std::string& locked) {   // d null: the locked face of that name
    for (auto& a : g_cardArt) if (d ? a.def == d : !a.def && a.locked == locked) { a.used = g_artFrame; return &a; }
    return nullptr;
}
C2D_SpriteSheet cardSheet(const CardDef* d) {
    if (CardArt* a = heldArt(d, {})) return a->sh;
    C2D_SpriteSheet sh = C2D_SpriteSheetLoad(cardPath(d).c_str());
    g_cardArt.push_back({d, sh, {}, g_artFrame});
    return sh;
}
C2D_SpriteSheet lockedSheet(const CardDef* d) {
    const std::string f = lockedName(d);
    if (CardArt* a = heldArt(nullptr, f)) return a->sh;
    C2D_SpriteSheet sh = C2D_SpriteSheetLoad(("romfs:/cards/" + f + ".t3x").c_str());
    g_cardArt.push_back({nullptr, sh, f, g_artFrame});
    return sh;
}
// The Card Library's faces, read ahead of the scroll: a file is ~50 ms to read and unpack, so a thread does both and
// leaves the sheet as if stored unpacked; the main one only copies it into its texture. One file at a time (`at`).
namespace artq {
struct Want { const CardDef* def; std::string locked; };
Thread g_th = nullptr; LightEvent g_go; std::atomic<bool> g_run{false}; std::atomic<int> g_at{0};   // 0 free, 1 the thread's, 2 read
Want g_job; std::string g_raw;
std::string pathOf(const Want& w) { return w.def ? cardPath(w.def) : "romfs:/cards/" + w.locked + ".t3x"; }
void read() {
    g_raw.clear();
    std::string path = pathOf(g_job), in; const std::string low = pace::lowPath(path.c_str()); if (!low.empty()) path = low;
    FILE* f = std::fopen(path.c_str(), "rb"); if (!f) return;
    std::fseek(f, 0, SEEK_END); in.resize(std::ftell(f)); std::rewind(f);
    const bool ok = std::fread(&in[0], 1, in.size(), f) == in.size(); std::fclose(f);
    const size_t head = in.size() > 5 ? 5 + 12 * ((u8)in[0] | (u8)in[1] << 8) : in.size();   // tex3ds: its header, 12 bytes a picture, then the packed texels
    if (!ok || in.size() < head + 4) return;
    decompressType type; size_t size = 0;
    if (decompressHeader(&type, &size, nullptr, &in[head], in.size() - head) < 0 || !size || size >= 1u << 24) return;
    g_raw.resize(head + 4 + size); std::memcpy(&g_raw[0], in.data(), head);
    g_raw[head] = 0; for (int i = 0; i < 3; i++) g_raw[head + 1 + i] = (char)(size >> (8 * i));                    // DECOMPRESS_DUMMY
    if (!decompress(&g_raw[head + 4], size, nullptr, &in[head], in.size() - head)) g_raw.clear();
}
void main(void*) { while (g_run) { LightEvent_Wait(&g_go); if (g_run && g_at == 1) { read(); g_at = 2; } } }
void stop() { if (g_th) { g_run = false; LightEvent_Signal(&g_go); threadJoin(g_th, U64_MAX); threadFree(g_th); g_th = nullptr; } }
void step(const std::vector<Want>& v) {     // once a frame: the faces wanted, the most wanted first
    if (!g_th && !g_run) {
        g_run = true; LightEvent_Init(&g_go, RESET_ONESHOT);
        s32 prio = 0x30; svcGetThreadPriority(&prio, CUR_THREAD_HANDLE); prio = std::min<s32>(prio + 1, 0x3F);
        bool isNew = false; APT_CheckNew3DS(&isNew);
        if (isNew) g_th = threadCreate(main, nullptr, 32 * 1024, prio, 2, false);
        if (!g_th) g_th = threadCreate(main, nullptr, 32 * 1024, prio, -2, false);
    }
    const Want* next = nullptr;
    for (auto& w : v) if (!heldArt(w.def, w.locked) && !next) next = &w;
    if (g_at == 2) {
        bool still = false; for (auto& w : v) still |= w.def == g_job.def && w.locked == g_job.locked;
        if (still && !heldArt(g_job.def, g_job.locked)) {
            C2D_SpriteSheet sh = g_raw.empty() ? nullptr : C2D_SpriteSheetLoadFromMem(g_raw.data(), g_raw.size());
            if (sh && C2D_SpriteSheetCount(sh)) pace::shrink(C2D_SpriteSheetGetImage(sh, 0).tex);
            if (!sh) sh = C2D_SpriteSheetLoad(pathOf(g_job).c_str());
            g_cardArt.push_back({g_job.def, sh, g_job.locked, g_artFrame});
        }
        std::string().swap(g_raw); g_at = 0;
    } else if (next && g_at == 0) {
        g_job = *next;
        if (g_th) { g_at = 1; LightEvent_Signal(&g_go); }
        else g_cardArt.push_back({g_job.def, C2D_SpriteSheetLoad(pathOf(g_job).c_str()), g_job.locked, g_artFrame});
    }
    if (pace::small || linearSpaceFree() > 12 * 1024 * 1024) return;    // a whole tab's would fill the memory: the one not wanted for longest goes
    size_t o = g_cardArt.size();
    for (size_t i = 0; i < g_cardArt.size(); i++) if (g_artFrame - g_cardArt[i].used > 30 && (o == g_cardArt.size() || g_cardArt[i].used < g_cardArt[o].used)) o = i;
    if (o == g_cardArt.size()) return;
    if (g_cardArt[o].sh) g_cardArtFree.push_back(g_cardArt[o].sh);
    g_cardArt.erase(g_cardArt.begin() + o);
}
}
template <class Keep> void evictCardArt(Keep keep) {
    for (size_t i = 0; i < g_cardArt.size();)
        if (!g_cardArt[i].def || !keep(g_cardArt[i].def)) { if (g_cardArt[i].sh) g_cardArtFree.push_back(g_cardArt[i].sh); g_cardArt[i] = g_cardArt.back(); g_cardArt.pop_back(); }
        else i++;
}
// A relic for a close look (romfs/relics/<index>.t3x: 200 px for the shop's preview, then 54 px for its shelf), loaded when
// first drawn; the last eight stay.
struct RelicArt { int idx; C2D_SpriteSheet sh; u32 used; };
std::vector<RelicArt> g_relicArt; u32 g_relicUse = 0;
C2D_SpriteSheet relicSheet(int idx) {
    g_relicUse++;
    for (auto& a : g_relicArt) if (a.idx == idx) { a.used = g_relicUse; return a.sh; }
    if (g_relicArt.size() >= (pace::small ? 5u : 8u)) {
        size_t o = 0; for (size_t i = 1; i < g_relicArt.size(); i++) if (g_relicArt[i].used < g_relicArt[o].used) o = i;
        if (g_relicArt[o].sh) g_cardArtFree.push_back(g_relicArt[o].sh);
        g_relicArt.erase(g_relicArt.begin() + o);
    }
    char path[40]; std::snprintf(path, sizeof path, "romfs:/relics/%03d.t3x", idx);
    const int mr = idx - sts::modding::ownRelics();
    C2D_SpriteSheet sh = C2D_SpriteSheetLoad(mr >= 0 && mr < (int)modui::relPaths.size() ? modui::relPaths[mr].c_str() : path);
    if (sh) C3D_TexSetFilter(C2D_SpriteSheetGetImage(sh, 0).tex, GPU_LINEAR, GPU_LINEAR);
    g_relicArt.push_back({idx, sh, g_relicUse});
    return sh;
}
// The same for a potion: romfs/potions/<index in kPotionText>.t3x, 100 px (the sheet's is 40); the last ten stay. The
// rainbow one's liquid and glass follow it
std::vector<RelicArt> g_potArt;
C2D_SpriteSheet potionSheet(int idx) {
    g_relicUse++;
    for (auto& a : g_potArt) if (a.idx == idx) { a.used = g_relicUse; return a.sh; }
    if (g_potArt.size() >= 10) {   // more than any screen shows (the Potion Lab five): fewer, and each would push out the next, all read again every frame
        size_t o = 0; for (size_t i = 1; i < g_potArt.size(); i++) if (g_potArt[i].used < g_potArt[o].used) o = i;
        if (g_potArt[o].sh) g_cardArtFree.push_back(g_potArt[o].sh);
        g_potArt.erase(g_potArt.begin() + o);
    }
    char path[40]; std::snprintf(path, sizeof path, "romfs:/potions/%02d.t3x", idx);
    C2D_SpriteSheet sh = C2D_SpriteSheetLoad(path);
    if (sh) C3D_TexSetFilter(C2D_SpriteSheetGetImage(sh, 0).tex, GPU_LINEAR, GPU_LINEAR);
    g_potArt.push_back({idx, sh, g_relicUse});
    return sh;
}
void flushCardArt() {
    if (pace::dry) return;
    for (auto sh : g_cardArtFree) C2D_SpriteSheetFree(sh);
    g_cardArtFree.clear(); g_artFrame++;
    if (!pace::tight() && !pace::low()) return;                   // running low: the face not seen for longest, past two seconds
    size_t o = g_cardArt.size();
    for (size_t i = 0; i < g_cardArt.size(); i++) if (g_artFrame - g_cardArt[i].used > 120 && (o == g_cardArt.size() || g_cardArt[i].used < g_cardArt[o].used)) o = i;
    if (o == g_cardArt.size()) return;
    if (g_cardArt[o].sh) g_cardArtFree.push_back(g_cardArt[o].sh);
    g_cardArt.erase(g_cardArt.begin() + o);
}
// The card's composed frame + portrait: the packed sheet's for the starter cards, else its own file.
C2D_Image cardImage(const Card* c, bool large) {
    if (c->isLocked) if (C2D_SpriteSheet sh = lockedSheet(c->def)) return img(sh, large ? 1 : 0);
    if (const CardText* t = sheetCard(c)) return img(g_sheet, large ? t->largeSpr : t->smallSpr);
    if (C2D_SpriteSheet sh = cardSheet(c->def)) return img(sh, large ? 1 : 0);
    return img(g_sheet, large ? spr::card_Strike_R_l : spr::card_Strike_R_s);
}
// Card text from the game's templates (localization cards.json, generated into sprites.gen.h): !D! / !B! / !M! are the
// card's damage / block / magic number, NL a line break; words in the keyword dictionary render gold. An upgraded card
// whose upgrade() sets rawDescription = UPGRADE_DESCRIPTION reads that text.
const Combat* g_costFight = nullptr;   // the fight whose powers can make a card free (Swivel), for the cost it shows
const char* cardOwnTemplate(const Card* c) {
    if (c->isLocked || c->unseen) return "";
    const spr::CardDesc* d = cardDesc(c);
    if (!d) return "";
    const char* base = d->desc;
    if (c->upgraded && d->upDesc[0])
        for (int i = 0; i < c->def->upCount; i++) if (kUpgradeOps[c->def->upFirst + i].kind == UpgradeKind::Description) base = d->upDesc;
    if (!std::strcmp(d->id, "Expunger")) return c->baseMagicNumber > 0 ? d->ext[c->baseMagicNumber == 1 ? 1 : 0] : base;   // Expunger.setX
    if (c->textCount < 0 || !d->ext[0][0]) return base;
    // Finisher / Flechettes in hand: DESCRIPTION + EXTENDED_DESCRIPTION[0] + n + [1] (one) or [2] (more)
    static std::string s;
    if (!std::strcmp(d->id, "SpiritShield")) { s = std::string(base) + d->ext[0]; return s.c_str(); }   // (Gain !B! Block.)
    s = std::string(base) + d->ext[0] + std::to_string(c->textCount) + (c->textCount == 1 ? d->ext[1] : d->ext[2]);
    return s.c_str();
}
const char* cardTemplate(const Card* c) {                // with what a mod's modifiers on it add
    const char* t = cardOwnTemplate(c); if (!sts::modding::hasCardText(c)) return t;
    static std::string s[2]; static int at = 0; at ^= 1; s[at] = sts::modding::cardText(c, t, false); return s[at].c_str();
}
void loadShopSheet() {
    char path[32]; const char* own = lang::kAll[lang::now].shop; std::snprintf(path, sizeof path, "romfs:/gfx/shop%s%s.t3x", *own ? "_" : "", own);
    g_shop = C2D_SpriteSheetLoad(path);
}
ui::Font flavorFont() { return lang::english() ? F_TINY : ui::F_QUOTE; }   // the small pixel face has only English's letters
const spr::KeywordTip* keyword(const std::string& w) {   // a word as card text writes it (lang::lower)
    if (!w.empty()) for (auto& k : spr::kKeywordTips) if (w == k.name) return &k;
    return w.empty() ? nullptr : modui::keyword(w);
}
const spr::KeywordTip* keywordOf(const char* key) { for (auto& k : spr::kKeywordTips) if (!std::strcmp(k.key, key)) return &k; return nullptr; }
struct Run { std::string s; u32 col; float pad = 0; int icon = -1; bool struck = false; };   // pad: the word gap after it; icon: [R] (a sprite)
// [R] in card text: the colour's small energy orb (AbstractCard.renderSmallEnergy, orb_red), sized to the font.
float runWidth(ui::Font f, const Run& r) { return r.icon >= 0 ? (f == F_CARD ? 9.0f : 12.0f) : textWidth(f, r.s.c_str()); }
struct TextLine { std::vector<Run> runs; float w = 0; };
// AbstractCard.initializeDescription + renderDynamicVariable, and FontHelper's smart text for tooltips: words wrap at
// boxW; NL breaks. On a card (c set): !D! / !B! / !M! become the card's damage / block / magic number, green when powers
// raised it above its base, red when lowered, else cream; with `before` (the View Upgrade preview, displayUpgrades) a
// value the upgrade changed shows its new base in green. autoKeywords: dictionary words gold, their punctuation cream.
// Colour marks (#y gold, #b blue, #r red, #g green) colour one word, as in the game's tooltip text.
struct RichCtx { const Card* c = nullptr; const Card* before = nullptr; bool autoKeywords = false;
                 u32 base = kCream; };   // plain text: CREAM_COLOR on cards, TipHelper.BASE_COLOR in tips
const RichCtx kTipText{nullptr, nullptr, false, C(255, 248, 223)};   // TipHelper.BASE_COLOR
std::vector<TextLine> layoutRich(const char* p, ui::Font f, float boxW, const RichCtx& x) {
    std::vector<TextLine> lines(1);
    const float space = textWidth(f, " ") + (f == F_CARD ? 1 : 0);   // Kreon's 9 px space is 2 px: one more to read
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        const char* e = p; while (*e && *e != ' ') e++;
        std::string tok(p, e); p = e;
        if (tok == "NL") { lines.emplace_back(); continue; }
        std::vector<Run> word;
        u32 mark = 0;
        const char diff = tok[0] == '\1' || tok[0] == '\2' ? tok[0] : 0; if (diff) tok.erase(0, 1);   // upgradeDiff: added, taken away
        if (tok.size() > 2 && tok[0] == '#') {
            switch (tok[1]) { case 'y': mark = kGold; break; case 'b': mark = C(135, 206, 235); break;
                              case 'r': mark = kRed; break; case 'g': mark = kGreen; break; case 'p': mark = C(238, 130, 238); break; default: break; }
            if (mark) tok = tok.substr(2);
        }
        if (tok.size() >= 3 && tok[0] == '[' && tok[2] == ']' && std::strchr("RGBWE", tok[1])) {   // the energy icon: [R] / [G] (/ [B] / [W])
            // on the colour's cards, [E] in tips: the character's (its sheet's orb), then any punctuation
            word.push_back({"", x.base, 0, f == F_CARD ? spr::card_energy_s : spr::card_energy_l});
            if (tok.size() > 3) word.push_back({tok.substr(3), x.base});
        } else if (tok.size() > 1 && tok[0] == '*') {              // *Wound: a card name, in gold (renderDescription)
            word.push_back({tok.substr(1), kGold});
        } else if (x.c && tok.size() >= 3 && tok[0] == '!' && tok[2] == '!') {
            const Card* c = diff == '\2' && x.before ? x.before : x.c; int v = 0, base = 0, was = 0;
            switch (tok[1]) { case 'D': v = c->damage; base = c->baseDamage; was = x.before ? x.before->baseDamage : base; break;
                              case 'B': v = c->block; base = c->baseBlock; was = x.before ? x.before->baseBlock : base; break;
                              default: v = c->magicNumber; base = c->baseMagicNumber; was = x.before ? x.before->baseMagicNumber : base; }
            u32 col = v > base ? kGreen : v < base ? kRed : x.base;
            if (x.before && base != was) { v = base; col = kGreen; }
            word.push_back({std::to_string(v), col});
            if (tok.size() > 3) word.push_back({tok.substr(3), x.base});
        } else if (size_t a = 0, b = 0; x.c && (b = tok.rfind('!')) != std::string::npos && (a = tok.find('!')) + 1 < b) {   // BaseMod's: (.*)!(.+)!(.*)
            const std::string key = tok.substr(a + 1, b - a - 1); int v = 0, base = 0; bool up = false;
            if (a) word.push_back({tok.substr(0, a), x.base});
            if (key == "D" || key == "B" || key == "M") { v = key == "D" ? x.c->damage : key == "B" ? x.c->block : x.c->magicNumber; base = key == "D" ? x.c->baseDamage : key == "B" ? x.c->baseBlock : x.c->baseMagicNumber; }
            else if (!sts::modding::cardNumberOf(key, x.c, v, base, up)) { word.push_back({tok.substr(a), x.base}); b = tok.size(); }
            if (b < tok.size()) {
                word.push_back({std::to_string(v), v > base || (x.before && up) ? kGreen : v < base ? kRed : x.base});
                if (b + 1 < tok.size()) word.push_back({tok.substr(b + 1), x.base});
            }
        } else {
            const size_t end = lang::wordEnd(tok); std::string core = tok.substr(0, end);
            u32 col = mark ? mark : (x.autoKeywords && keyword(lang::lower(core))) ? kGold : 0;
            if (col && !core.empty()) { word.push_back({core, col}); if (end < tok.size()) word.push_back({tok.substr(end), x.base}); }
            else word.push_back({tok, x.base});
        }
        if (diff) for (auto& r : word) { r.col = diff == '\1' ? C(127, 255, 0) : C(255, 101, 99); r.struck = diff == '\2'; }
        float ww = 0; for (auto& r : word) ww += runWidth(f, r);
        TextLine* L = &lines.back();
        if (!L->runs.empty() && L->w + space + ww > boxW) { lines.emplace_back(); L = &lines.back(); }
        if (!L->runs.empty()) { L->runs.back().pad = space; L->w += space; }
        for (auto& r : word) L->runs.push_back(r);
        L->w += ww;
    }
    while (lines.size() > 1 && lines.back().runs.empty()) lines.pop_back();
    return lines;
}
// Minty Spire's upgrade preview: the two texts as one, what the upgrade adds marked \1 and what it takes away \2 (the longest run of
// words in both stays plain)
std::string upgradeDiff(const char* was, const char* now) {
    auto words = [](const char* p) { std::vector<std::string> v; while (*p) { while (*p == ' ') p++; const char* e = p; while (*e && *e != ' ') e++; if (e > p) v.push_back({p, e}); p = e; } return v; };
    const auto a = words(was), b = words(now); const int n = a.size(), m = b.size();
    std::vector<u8> t((n + 1) * (m + 1)); auto T = [&](int i, int j) -> u8& { return t[i * (m + 1) + j]; };
    for (int i = n - 1; i >= 0; i--) for (int j = m - 1; j >= 0; j--) T(i, j) = a[i] == b[j] ? T(i + 1, j + 1) + 1 : std::max(T(i + 1, j), T(i, j + 1));
    if (!T(0, 0)) return now;                                // nothing in common
    std::string s;
    for (int i = 0, j = 0; i < n || j < m;) {
        if (i < n && j < m && a[i] == b[j]) { s += a[i++] + " "; j++; }
        else if (i < n && (j >= m || T(i + 1, j) >= T(i, j + 1))) { if (a[i] != "NL") s += "\2" + a[i] + " "; i++; }
        else { s += (b[j] == "NL" ? "" : "\1") + b[j] + " "; j++; }
    }
    return s;
}
std::vector<TextLine> layoutCardText(const Card* c, ui::Font f, float boxW, const Card* before = nullptr) {
    RichCtx x; x.c = c; x.before = before; x.autoKeywords = true;
    if (before && modui::minty(modui::M_PREVIEW)) {
        const std::string was = cardTemplate(before), now = cardTemplate(c);
        if (was != now && was.size() < 400 && now.size() < 400) return layoutRich(upgradeDiff(was.c_str(), now.c_str()).c_str(), f, boxW, x);
    }
    return layoutRich(cardTemplate(c), f, boxW, x);
}
// The card's keywords in the order its text names them, once each (AbstractCard.keywords -> GameDictionary).
std::vector<const spr::KeywordTip*> cardKeywords(const Card* c) {
    std::vector<const spr::KeywordTip*> out;
    if (c->isLocked || c->unseen) { if (auto* k = keywordOf(c->isLocked ? "locked" : "unknown")) out.push_back(k); return out; }   // lockedTips, unseenTips
    if (modui::minty(modui::M_KEYWORDS)) return out;
    const char* p = cardTemplate(c);
    while (*p) {
        while (*p == ' ') p++;
        const char* e = p; while (*e && *e != ' ') e++;
        std::string w(p, e); p = e;
        w.resize(lang::wordEnd(w));
        if (auto* k = keyword(lang::lower(w))) { bool seen = false; for (auto* o : out) if (!std::strcmp(o->desc, k->desc)) seen = true; if (!seen) out.push_back(k); }
    }
    return out;
}
// Draws laid-out lines: each line's runs left to right from x (align 1: centred on x), tops at y + i * lh.
// shadow: the game's card text shadow (1 px, quarter-transparent black), a little darker to read at 3DS size.
// tipHeaderFont: a DARK_GRAY border and a 1 px shadow at 0.33
// A text box that must stay in maxH: laid out at 12 px, else 11, else 9 with closer lines. False: over even then.
bool fitRich(std::vector<TextLine>& tl, ui::Font& f, float& lh, const char* s, float w, float maxH, const RichCtx& cx = kTipText) {
    static constexpr struct { ui::Font f; float gap; } k[] = {{F_BODY, 0}, {F_SMALL, 0}, {F_CARD, 1}, {F_CARD, -1}};
    for (auto& e : k) {
        f = e.f; lh = ui::lineHeight(f) + e.gap; tl = layoutRich(s, f, w, cx);
        if (tl.size() * lh <= maxH) return true;
    }
    return false;
}
// A stack of tip boxes (9 + the 15 px header + the lines + 7, 6 apart) in maxH: one column at 12 px, else 11, then a
// second column when there is room for one (TipHelper.renderPowerTips starts another past its height too), then 9 px.
// The keyword tips a potion adds after its own (its initializeData's tips.add)
std::vector<const spr::KeywordTip*> potionKeywords(const char* id) {
    static const char* const k[][3] = {
        {"Ambrosia", "stance"}, {"Ancient Potion", "artifact"}, {"BlessingOfTheForge", "upgrade"}, {"Block Potion", "block"},
        {"CultistPotion", "ritual", "strength"}, {"Dexterity Potion", "dexterity"}, {"ElixirPotion", "exhaust"},
        {"EssenceOfDarkness", "channel", "dark"}, {"FearPotion", "vulnerable"}, {"FocusPotion", "focus"}, {"GhostInAJar", "intangible"},
        {"LiquidBronze", "thorns"}, {"Poison Potion", "poison"}, {"Regen Potion", "regen"}, {"SpeedPotion", "dexterity"},
        {"StancePotion", "calm", "wrath"}, {"SteroidPotion", "strength"}, {"Strength Potion", "strength"}, {"Weak Potion", "weak"}};
    std::vector<const spr::KeywordTip*> out;
    for (auto& e : k) if (!std::strcmp(e[0], id))
        for (int i = 1; i < 3 && e[i]; i++) if (auto* t = keywordOf(e[i])) out.push_back(t);
    return out;
}
struct TipStack { ui::Font f = F_BODY; float lh = 14, colH[2] = {}; std::vector<std::vector<TextLine>> body; std::vector<int> col; std::vector<float> y, h; bool ok = false; };
TipStack fitTips(const std::vector<const char*>& text, float w, float maxH, int maxCols, int from = 0) {   // from 1: no larger than 11 px
    static constexpr struct { ui::Font f; float lh; int cols; } k[] = {{F_BODY, 14, 1}, {F_SMALL, 12, 1}, {F_SMALL, 12, 2}, {F_CARD, 10, 1}, {F_CARD, 10, 2}, {F_CARD, 9, 2}};
    TipStack s;
    for (auto& e : k) {
        if (&e - k < from) continue;
        s = {}; s.f = e.f; s.lh = e.lh; s.ok = true;
        int c = 0; float y = 0; const int cols = std::min(maxCols, e.cols);
        for (auto* t : text) {
            s.body.push_back(layoutRich(t, e.f, w, kTipText));
            const float h = 9 + 15 + s.body.back().size() * e.lh + 7;
            if (y + h > maxH && y > 0 && c + 1 < cols) { c++; y = 0; }
            s.col.push_back(c); s.y.push_back(y); s.h.push_back(h);
            s.colH[c] = y + h; y += h + 6;
        }
        for (float h : s.colH) if (h > maxH) s.ok = false;
        if (s.ok) break;
    }
    return s;
}
// a tip's header, one size down when it would run past the box
ui::Font tipHeadFont(const char* s, float w) { return textWidth(F_SMALL, s) <= w ? F_SMALL : F_CARD; }
template <class F> void tipHeader(F&& draw) { setOutlineColor(C(64, 64, 64)); ui::setShadow(1, 0.33f); draw(); ui::setShadow(0, 0); setOutlineColor(0); }
// The game's text borders at our size (FontHelper), each with its 1 px quarter-black drop shadow: buttonLabelFont's
// quarter-black ring (Return, Embark, the save slots, the character's info); losePowerFont's 0.3 grey (the main menu,
// "Choose Your Character") and cardEnergyFont_L's; DARK_GRAY for damageNumberFont, tipHeaderFont and
// topPanelInfoFont (the Compendium panels' headers, the starting relic); topPanelAmountFont's half-clear 0.1 grey;
// bannerNameFont's third-black (the character's name).
struct Ring { u32 rgb; float a; };
constexpr Ring kRingLabel{0, 0.3f}, kRingGray{C(77, 77, 77), 1}, kRingDark{C(64, 64, 64), 1}, kRingHalf{C(26, 26, 26), 0.5f},
               kRingBanner{0, 0.4f};
template <class Fn> static void withRing(Ring r, Fn fn) {
    ui::setOutlineColor(r.rgb); ui::setOutlineAlpha(r.a); ui::setShadow(1, 0.25f);
    fn();
    ui::setShadow(0, 0); ui::setOutlineAlpha(0.85f); ui::setOutlineColor(0);
}
static void ringText(ui::Font f, const char* s, float x, float y, float z, u32 col, int align, Ring r) {
    withRing(r, [&] { ui::drawText(f, s, x, y, z, col, align, true); });
}
static void ringMid(ui::Font f, const char* s, float x, float cy, float z, u32 col, int align, Ring r) {
    ringText(f, s, x, std::floor(cy - ui::inkMid(f, 'H') + 0.5f), z, col, align, r);
}
static float ringWrapped(ui::Font f, const char* s, float x, float y, float w, float z, u32 col, int align, Ring r) {
    float h = 0; withRing(r, [&] { h = ui::drawWrapped(f, s, x, y, w, z, col, align, true); }); return h;
}
static void ringInk(ui::Font f, const char* s, float cx, float cy, float z, u32 col, Ring r) {
    withRing(r, [&] { ui::drawTextInkCentred(f, s, cx, cy, z, col, 1, true); });
}
void drawRuns(const std::vector<TextLine>& lines, ui::Font f, float x, float y, float lh, float z, float alpha, int align, bool shadow) {
    for (size_t i = 0; i < lines.size(); i++) {
        float px = std::floor(align == 1 ? x - lines[i].w / 2 + 0.5f : x), py = std::floor(y + i * lh + 0.5f);
        for (auto& r : lines[i].runs) {
            if (r.icon >= 0) {
                float sz = runWidth(f, r); C2D_ImageTint t; C2D_AlphaImageTint(&t, alpha);
                C2D_DrawImageAt(img(g_sheet, r.icon), px, py + (f == F_CARD ? 0 : 1), z + 0.0005f, &t, 1, 1);
                px += sz + r.pad; continue;
            }
            u32 col = (r.col & 0x00FFFFFF) | ((u32)(((r.col >> 24) & 0xFF) * alpha) << 24);
            if (shadow) drawText(f, r.s.c_str(), px + 1, py + 1, z, C(0, 0, 0, (u8)(64 * alpha)), 0, false);   // cardDescFont / tipBodyFont shadowColor 0.25
            drawText(f, r.s.c_str(), px, py, z + 0.0005f, col, 0, false);
            const float rw = runWidth(f, r);
            if (r.struck) C2D_DrawRectSolid(px - 1, py + std::floor(inkMid(f, 'n') + 0.5f), z + 0.0007f, rw + (r.pad > 0 ? r.pad : 0) + 1, 1, col);
            px += rw + r.pad;
        }
    }
}

// Fitting a card's text to its frame without scaling glyphs below what reads. The game's own sizes are relatively
// smaller (24 px on a 300 px card); ours are the smallest that read on the 3DS (9 px on a 72 px card), so long names
// and long rules need more room than the game's boxes give:
//  - title: the game's box (60% of the width, 70% without a cost) in the hand / inspect title font; else the banner's
//    flat 76%; else one size down (Kreon Bold 9 on hand cards, 11 on the inspected card); only then squeezed.
//  - rules: the game's box (79%) and spacing (1.45 cap heights) at the game's anchor; else the text panel's full
//    86%, centred in the panel; else spacing 1.25, then 1.15; else (shown at 100 px and up) the next font down, 11 then
//    9 px. The text never climbs over the type plate, whose label (Attack, Skill ...) the larger cards print.
// tOk / dOk say whether it fit without squeezing or spilling (dev text audit).
struct CardFit { char title[96]; ui::Font tf; float tScale = 1, tFit = 1, dFit = 1; std::vector<TextLine> lines; ui::Font df; float lh, firstMid; bool tOk = true, dOk = true, cut = false, tCut = false; int step = 0; };
CardFit fitCard(const Card* card, float w, const Card* before = nullptr) {
    CardFit f; bool large = w > 100; float H = w * 101 / 72;
    std::snprintf(f.title, sizeof f.title, "%s%s", cardName(card), upMark(card).c_str());
    const float gameBox = w * (card->cost == -2 ? 0.7f : 0.6f), wide = w * 0.76f;
    ui::Font big = large ? F_BOLD : F_SMALL, small = large ? F_SMALL : F_TITLE9;
    if (textWidth(big, f.title) <= gameBox) f.tf = big;
    else if (textWidth(big, f.title) <= wide) f.tf = big;
    else {
        // one size down, out to the banner's ends (84%); a little squeeze (to 90%) reads, more doesn't: then the
        // title is cut with "..." (resting cards only in practice: focusing or inspecting shows it whole)
        f.tf = small; const float ends = w * 0.84f; float tw = textWidth(small, f.title);
        if (tw > ends) {
            if (ends / tw >= 0.9f) f.tScale = ends / tw;
            else if (!lang::english() && ends / tw >= 0.7f) f.tFit = ends / tw;   // the long names of a translation: narrower letters
            else {
                int len = (int)std::strlen(f.title); char t[96];
                do { len--; while (len > 0 && (f.title[len - 1] == ' ' || (f.title[len] & 0xC0) == 0x80)) len--; std::snprintf(t, sizeof t, "%.*s...", len, f.title); }
                while (len > 1 && textWidth(small, t) > ends);
                std::snprintf(f.title, sizeof f.title, "%s", t); f.tOk = false; f.tCut = true;
            }
        }
    }
    const float cardK = w / 300.0f, bot = (large ? 0.925f : 0.945f) * H, box = w * (large ? 0.81f : 0.86f);   // a margin inside the frame where there is room for one
    // under the type plate; on a larger card also under its label's ink (F_SMALL, centred at 0.5476 of the height)
    const float top = large ? std::max(0.585f * H, H * (0.5f + 40.0f / 840) + 3.7f + 2) : 0.585f * H;
    static constexpr struct { ui::Font f; float cap; } kSizes[] = {{F_BODY, 8.3f}, {F_SMALL, 7.4f}, {F_CARD, 6.2f}};
    float capH = 6.2f;
    auto fits = [&] {                                           // the block inside the panel, no word wider than it
        for (auto& l : f.lines) if (l.w > (large ? w * 0.83f : w * 0.9f)) return false;
        return ((int)f.lines.size() - 1) * f.lh + capH <= bot - top; };
    int n = 0;
    f.dOk = false;
    for (int s = large ? 0 : 2; s < 3 && !f.dOk; s++) {
        f.df = kSizes[s].f; capH = kSizes[s].cap;
        // step 0: the game's box and anchor (renderDescription: 0.255 of the height above the bottom)
        f.lh = 1.45f * capH; f.lines = layoutCardText(card, f.df, w * 0.79f, before); n = (int)f.lines.size();
        if (s == (large ? 0 : 2) && fits()) {
            f.firstMid = H - (0.255f * H + n * capH * 0.775f - capH * 0.375f - 6 * cardK);
            if (f.firstMid - capH / 2 >= top && f.firstMid + (n - 1) * f.lh + capH / 2 <= bot) { f.dOk = true; return f; }
        }
        f.lines = layoutCardText(card, f.df, box, before); n = (int)f.lines.size();
        for (float k : {1.45f, 1.25f, 1.15f}) { f.step++; f.lh = k * capH; if ((f.dOk = fits())) break; }
    }
    if (!f.dOk && !lang::english()) for (float k : {0.9f, 0.82f}) {   // a translation's longer text: narrower letters, in wider lines
        f.lines = layoutCardText(card, f.df, box / k, before); n = (int)f.lines.size(); f.lh = 1.15f * capH; f.dFit = k;
        for (auto& l : f.lines) { l.w *= k; for (auto& r : l.runs) r.pad *= k; }
        if ((f.dOk = fits())) break;
    }
    if (!f.dOk && !large) {
        f.dFit = 1; f.lines = layoutCardText(card, f.df, box, before); n = (int)f.lines.size();
        // A resting card (72 px in the fan and on the reward screen) whose rules still overflow: the lines that fit,
        // the last ending "...", never smaller glyphs. Focusing it (96 px) or inspecting it shows the whole text.
        // Cut anyway, so it keeps the roomy spacing.
        f.lh = 1.45f * capH;
        int keep = std::min(n, std::max(1, (int)((bot - top - capH) / f.lh) + 1));
        f.lines.resize(keep);
        TextLine& L = f.lines.back(); Run dots{"...", kCream};
        while (!L.runs.empty() && L.w + runWidth(f.df, dots) > box) {
            L.w -= runWidth(f.df, L.runs.back()) + L.runs.back().pad; L.runs.pop_back();
            if (!L.runs.empty()) L.w -= L.runs.back().pad, L.runs.back().pad = 0;
        }
        L.runs.push_back(dots); L.w += runWidth(f.df, dots);
        n = keep; f.cut = true;
    }
    f.firstMid = (top + bot) / 2 - (n - 1) * f.lh / 2;
    return f;
}

// A card as the game lays it out (AbstractCard.renderTitle / renderDescription), on the composed frame sprite. Title:
// white (green upgraded) with a grey ring, its middle 175 / 420 of the card above the centre, shrunk to fit 60% of
// the width (70% without a cost). Description: lines centred in a box 79% of the width, spaced 1.45 cap heights,
// the block anchored 0.255 of the height above the bottom (+ 0.775 cap heights a line - 0.375, - 6 px); cream with
// a soft shadow, no ring. Fonts: the game's Kreon, at the size that reads: 9 px in hand (the game's 24 px card font
// would be 5.8 px on a 72 px card), 12 px on the 150 px inspected card (exactly the game's 24 at half size).
void faceFilter(C2D_Image im, bool on);
// While one lives, the cards drawn grow and shrink between these two widths (a highlighted one). Laid out anew at every
// width, their words changed line breaks and face on the way: now they keep the smaller size's lines, at both ends too.
// Where those don't fit (a text cut there, a larger face at the other end) the one layout, scaled, gives way to the other.
float g_grow0 = 0, g_grow1 = 0;
const CardFit* g_growFit = nullptr;     // the card's layout at g_grow0, where the caller keeps it (the library)
void growTo(std::vector<float>& g, int focus) {   // a tick: the focused card up in a few frames, the rest back down
    for (int i = 0; i < (int)g.size(); i++) { float& v = g[i]; const float t = i == focus; v += (t - v) * (t > 0 ? 0.33f : 0.15f); if (std::fabs(t - v) < 0.02f) v = t; }
}
struct CardGrow { float a = g_grow0, b = g_grow1; CardGrow(float w0, float w1) { g_grow0 = w0; g_grow1 = w1; } ~CardGrow() { g_grow0 = a; g_grow1 = b; } CardGrow(const CardGrow&) = delete; };
void cardFaceText(const Card* card, float x, float y, float z, float w, float alpha, bool dim, const Card* before, const CardFit* small = nullptr, float k = 1);   // small: laid out at w / k
void drawCardFace(const Card* card, float x, float y, float z, float w, float alpha = 1, bool dim = false, const Card* before = nullptr) {
    if (pace::dry) return;
    const bool hi = w > 74 || (g_grow1 > 74 && w > g_grow0 + 0.3f);   // past the hand's 72 px the inspect size's picture, scaled down: the small one was blown up a third at 96
    float H = w * 101 / 72;
    C2D_ImageTint tint; C2D_AlphaImageTint(&tint, alpha);
    float sc = hi ? w / 150.0f : w / 72.0f;
    // the sprite carries the cost orb and banner ends that stick out of the card, and an 8 px clear margin: its body
    // starts 28, 26 source px in
    float m = hi ? 0.5f : 0.24f;
    const C2D_Image face = cardImage(card, hi); const bool smooth = std::fabs(sc - 1) > 0.005f;
    if (smooth) faceFilter(face, true);
    C2D_SpriteSheet bare = card->unseen && card->def->color != CardColor::Curse ? lockedSheet(card->def) : nullptr;
    if (!bare) C2D_DrawImageAt(face, x - 28 * m * sc, y - 26 * m * sc, z, &tint, sc, sc);
    else {   // renderEnergy draws no orb for one not met: that corner (84 source px) from the locked face, which has none
        auto part = [&](C2D_Image im, float x0, float y0, float x1, float y1) {
            const Tex3DS_SubTexture s0 = *im.subtex; const float W = s0.width, H = s0.height; if (x1 <= 0) x1 = W; if (y1 <= 0) y1 = H;
            Tex3DS_SubTexture st = s0; st.width = (u16)(x1 - x0); st.height = (u16)(y1 - y0);
            st.left = s0.left + (s0.right - s0.left) * x0 / W; st.right = s0.left + (s0.right - s0.left) * x1 / W;
            st.top = s0.top + (s0.bottom - s0.top) * y0 / H; st.bottom = s0.top + (s0.bottom - s0.top) * y1 / H;
            im.subtex = &st; C2D_DrawImageAt(im, x + (x0 - 28 * m) * sc, y + (y0 - 26 * m) * sc, z, &tint, sc, sc);
        };
        const float o = std::ceil(84 * m);
        const C2D_Image corner = img(bare, hi ? 1 : 0); if (smooth) faceFilter(corner, true);
        part(corner, 0, 0, o, o); part(face, o, 0, 0, o); part(face, 0, o, 0, 0);
        if (smooth) faceFilter(corner, false);
    }
    if (smooth) faceFilter(face, false);
    if (g_grow1 > g_grow0 && g_grow0 >= 60 && g_grow1 <= 100) {
        CardFit own; if (!g_growFit) own = fitCard(card, g_grow0, before);
        const CardFit& f = g_growFit ? *g_growFit : own;
        if ((!f.cut && !f.tCut) || std::fabs(w - g_grow0) < 0.3f) { cardFaceText(card, x, y, z, w, alpha, dim, before, &f, w / g_grow0); return; }
    }
    if (g_grow1 <= 0 || std::fabs(w - g_grow0) < 0.3f || std::fabs(w - g_grow1) < 0.3f) { cardFaceText(card, x, y, z, w, alpha, dim, before); return; }
    float u = g_grow1 > g_grow0 ? std::max(0.0f, std::min(1.0f, (w - g_grow0) / (g_grow1 - g_grow0))) : 1;
    C3D_Mtx view; C2D_Flush(); C2D_ViewSave(&view); ui::textSmooth(true);
    for (int k = 0; k < 2; k++) {
        const float w0 = k ? g_grow1 : g_grow0, al = alpha * std::max(0.0f, k ? (u - 0.4f) / 0.6f : 1 - 2.5f * u); if (al < 0.01f) continue;
        C2D_ViewTranslate(x, y); C2D_ViewScale(w / w0, w / w0);
        cardFaceText(card, 0, 0, z + k * 0.0005f, w0, al, dim, before);
        C2D_Flush(); C2D_ViewRestore(&view);
    }
    ui::textSmooth(false);
}
void cardFaceText(const Card* card, float x, float y, float z, float w, float alpha, bool dim, const Card* before, const CardFit* small, float k) {
    const bool large = w > 100; const float H = w * 101 / 72;
    auto fade = [&](u32 col) { return (col & 0x00FFFFFF) | ((u32)(((col >> 24) & 0xFF) * alpha) << 24); };
    char b[96];
    if (card->cost >= 0 && w >= 40 && !card->isLocked && !card->unseen) {
        const bool free = card->freeToPlayOnce || (g_costFight && card->freeToPlay(*g_costFight));   // getCost: "0"
        std::snprintf(b, sizeof b, "%d", free ? 0 : card->costForTurn);
        u32 cc = dim ? kRed : free && card->cost > 0 ? kGreen : (before && card->cost != before->cost) ? kGreen : kCream;   // renderCost: green once upgraded
        // renderEnergy: on the orb's centre, 132 px left of and 192 px above the card's (of 300 x 420); centred on the
        // digits' ink so every size sits in the middle of the orb
        setOutlineColor(C(77, 77, 77));   // cardEnergyFont_L borderColor 0.3
        drawTextInkCentred(large ? F_BIG : F_BOLD, b, x + w * 18 / 300, y + H * 18 / 420, z + 0.002f, fade(cc));
        setOutlineColor(0);
    }
    if (w < 60) return;   // flying to or from a pile: too small for text
    CardFit own; if (!small) own = fitCard(card, w, before);
    const CardFit& fit = small ? *small : own; const float half = ((int)fit.lines.size() - 1) * fit.lh / 2;   // the block about its middle
    float tcx = x + w / 2, tcy = y + H * (0.5f - 175.0f / 420);
    u32 tcol = fade(card->upgraded ? kGreen : C(255, 255, 255));
    setOutlineColor(C(89, 89, 89));                                              // cardTitleFont borderColor 0.35
    if (fit.tFit < 1) { ui::Fit q(fit.tFit); drawText(fit.tf, fit.title, tcx, tcy - inkMid(fit.tf, 'H'), z + 0.002f, tcol, 1); }
    else if (fit.tScale >= 0.999f) drawText(fit.tf, fit.title, tcx, tcy - inkMid(fit.tf, 'H'), z + 0.002f, tcol, 1);
    else drawTextScaled(fit.tf, fit.title, tcx, tcy, z + 0.002f, tcol, fit.tScale);
    setOutlineColor(0);
    const char* const kType[] = {tr("Attack"), tr("Skill"), tr("Power"), tr("Status"), tr("Curse")};   // SingleCardViewPopup
    // renderCardTypeText: panelNameFont in CARD_TYPE_COLOR (0.35 grey), 40 of 840 px below the middle, 3 px right
    const ui::Font ty = w < 135 ? F_CARD : F_SMALL;   // the plate is narrower than 11 px letters on the mid sizes
    if (large) { ui::Fit q(ty, kType[(int)card->type], w * 0.17f); drawText(ty, kType[(int)card->type], x + w / 2 + 0.75f, y + H / 2 + H * 40 / 840 - inkMid(ty, 'k'), z + 0.002f, fade(C(89, 89, 89)), 1, false); }   // too small to read in hand
    ui::Fit q(fit.dFit);
    drawRuns(fit.lines, fit.df, x + w / 2, y + (fit.firstMid + half) * k - half - inkMid(fit.df, 'H'), fit.lh, z + 0.002f, alpha, 1, true);
}


// The game's intent icon (AbstractMonster.getIntentImg): attacks by total damage in 5-point tiers.
int intentIconFor(Intent in, int dmg) {   // dmg: the total over the hits
    switch (in) {
    case Intent::Attack: case Intent::AttackDefend: case Intent::AttackBuff: case Intent::AttackDebuff: {
        int tier = dmg < 5 ? 0 : dmg < 10 ? 1 : dmg < 15 ? 2 : dmg < 20 ? 3 : dmg < 25 ? 4 : dmg < 30 ? 5 : 6;
        return spr::intent_atk_1 + tier; }
    case Intent::Buff: return spr::intent_buff;
    case Intent::Debuff: return spr::intent_debuff;
    case Intent::StrongDebuff: return spr::intent_debuff2;
    case Intent::Defend: case Intent::DefendDebuff: return spr::intent_defend;
    case Intent::Magic: return spr::intent_magic;
    case Intent::DefendBuff: return spr::intent_defend_buff;
    case Intent::Escape: return spr::intent_escape;
    case Intent::Sleep: return spr::intent_sleep;
    case Intent::Stun: return spr::intent_stun;
    default: return spr::intent_unknown;
    }
}
int intentIcon(const Monster* m) {
    return intentIconFor(m->intent, m->intentDmg * (m->intentMulti >= 0 ? m->intentMulti : 1));   // createIntent's multiplier: the move may have been rolled since
}
int intentTipIcon(const Monster* m) {   // updateIntentTip: attacks have icons of their own there
    switch (m->intent) {
    case Intent::Attack: return spr::intent_tip_1 + (intentIcon(m) - spr::intent_atk_1);
    case Intent::AttackBuff: return spr::intent_tip_buff;
    case Intent::AttackDebuff: return spr::intent_tip_debuff;
    case Intent::AttackDefend: return spr::intent_tip_defend;
    default: return intentIcon(m);
    }
}
int powerIcon(const std::string& id) {
    static const struct { const char* id; int spr; } k[] = {
        {"Strength", spr::power_strength}, {"Dexterity", spr::power_dexterity}, {"Vulnerable", spr::power_vulnerable},
        {"Weakened", spr::power_weak}, {"Frail", spr::power_frail}, {"Ritual", spr::power_ritual}, {"Curl Up", spr::power_closeUp},
        {"Angry", spr::power_anger}, {"Anger", spr::power_anger}, {"Spore Cloud", spr::power_sporeCloud},
        {"Entangled", spr::power_entangle}, {"Metallicize", spr::power_armor}, {"Artifact", spr::power_artifact},
        {"Thievery", spr::power_thievery}, {"Split", spr::power_split}, {"Mode Shift", spr::power_modeShift},
        {"Sharp Hide", spr::power_sharpHide}, {"Rage", spr::power_anger},
        {"Flight", spr::power_flight}, {"Hex", spr::power_hex}, {"Malleable", spr::power_malleable},
        {"Minion", spr::power_minion}, {"Painful Stabs", spr::power_painfulStabs}, {"Stasis", spr::power_stasis}};
    for (auto& e : k) if (id == e.id) return e.spr;
    if (id == "DexLoss") return powerIcon("Flex");                   // LoseDexterityPower.loadRegion("flex")
    if (id == "Generic Strength Up Power") return spr::power_stasis;
    if (id == "Intangible") return powerIcon("IntangiblePlayer");
    if (id == "Regenerate") return powerIcon("Regeneration");           // RegenerateMonsterPower.loadRegion("regen")       // IntangiblePower.loadRegion("intangible")   // GenericStrengthUpPower.loadRegion("stasis")
    if (id == "DuplicationPower") return powerIcon("Double Tap");
    if (id == "Equilibrium") return powerIcon("Retain Cards");         // EquilibriumPower.loadRegion("retain")    // DuplicationPower.loadRegion("doubleTap")
    // the Ironclad's (their POWER_IDs, in spr::kRedPowerIcon's order)
    static const char* const kRed[] = {"Barricade", "No Draw", "Berserk", "Brutality", "Combust", "Corruption", "Dark Embrace",
                                       "Demon Form", "Double Tap", "Evolve", "Feel No Pain", "Fire Breathing", "Flame Barrier",
                                       "Flex", "Juggernaut", "Rupture", "Vigor", "Pen Nib", "Thorns", "Confusion", "Next Turn Block",
                                       "Buffer", "Plated Armor", "IntangiblePlayer", "Regeneration",
                                       "Magnetism", "Mayhem", "Panache", "Sadistic", "TheBomb", "NoBlockPower", "Shackled",
                                       "Life Link", "Explosive", "Constricted", "Fading", "Shifting", "Compulsive", "Slow",
                                       "Time Warp", "Draw Reduction", "Curiosity", "Unawakened",
                                       "Poison", "Energized", "Accuracy", "Blur", "Choked", "Infinite Blades",
                                       "Noxious Fumes", "Draw Card", "Retain Cards", "Thousand Cuts", "After Image", "Burst",
                                       "CorpseExplosionPower", "Envenom", "Night Terror", "Phantasmal", "Tools Of The Trade",
                                       "Wraith Form v2", "Double Damage",   // the Silent's
                                       "Focus", "EnergizedBlue", "Rebound", "Lockon",   // the Defect's
                                       "Heatsink", "Hello", "Loop", "Repair", "StaticDischarge", "Storm", "Bias", "Creative AI",
                                       "Echo Form", "Amplify", "Electro", "Draw",
                                       "Mantra", "PathToVictoryPower",   // the Watcher's
                                       "BattleHymn", "BlockReturnPower", "DevaForm", "DevotionPower", "EndTurnDeath", "EnergyDownPower",
                                       "EstablishmentPower", "WireheadingPower", "FreeAttackPower", "LikeWaterPower", "MasterRealityPower",
                                       "Controlled", "Nirvana", "OmegaPower", "Adaptation", "WaveOfTheHandPower",
                                       "BackAttack", "BackAttackR", "Surrounded", "BeatOfDeath", "Invincible"};   // The Ending's (BackAttackR: from the right)
    if (id == "Study") return powerIcon("Draw");                       // StudyPower.loadRegion("draw")
    if (id == "Collect") return powerIcon("EnergizedBlue");            // CollectPower.loadRegion("energized_blue")
    if (id == "WrathNextTurnPower") return spr::power_anger;
    if (id.rfind("TheBomb", 0) == 0 && id != "TheBomb") return powerIcon("TheBomb");   // TheBombPower: "TheBomb" + bombIdOffset
    static_assert(sizeof kRed / sizeof *kRed == sizeof spr::kRedPowerIcon / sizeof *spr::kRedPowerIcon, "power icon list");
    for (int i = 0; i < (int)(sizeof kRed / sizeof *kRed); i++) if (id == kRed[i]) return spr::kPowExtra + i;
    return modui::power(id);
}
int powerIconBig(int small) {
    if (small >= modui::kIcon) return small + 1;
    if (small >= spr::kPowExtra) return small - spr::kPowExtra + spr::kMainPowers + spr::kBigExtra;
    return small < 0 ? -1 : small - spr::power_strength + spr::kBigExtra;
}



#if defined(STS3DS_DEV)
// The scene a dev build starts in: the make flags, or (devfile=1) sdmc:/sts3ds_dev.txt
#define STS3DS_STR2(x) #x
#define STS3DS_STR(x) STS3DS_STR2(x)
namespace dev {
inline int ftue = 0, clean = 0, upd = 0;   // clean=1: no timing text (footage)
#ifndef STS3DS_ACTDEMO
#define STS3DS_ACTDEMO 1
#define STS3DS_ACTDEMO_NONE 1
#endif
#ifndef STS3DS_KEYS
#define STS3DS_KEYS -1
#endif
#ifndef STS3DS_EMERALD
#define STS3DS_EMERALD 0
#endif
#ifndef STS3DS_ENDDEMO
#define STS3DS_ENDDEMO 0
#endif
std::string press;                  // buttons pressed on their own, one each `pressms` from 4 s in: A B X Y L R U D (up, down) < > S (start) E (select) Z z (ZL, ZR), . waits
int pressms = 1200, cont = 0, settings = 0, home = 0, toast = 0;   // home=1: the menu first; toast=N: achievement N - 1's popup, again and again
u32 pressed() {
    static int f = 0; static size_t i = 0;
    if (++f < 240 || i >= press.size() || (f - 240) * 1000 / 60 < (int)i * pressms) return 0;
    switch (press[i++]) { case 'A': return KEY_A; case 'B': return KEY_B; case 'X': return KEY_X; case 'Y': return KEY_Y; case 'L': return KEY_L; case 'R': return KEY_R; case 'U': return KEY_DUP; case 'D': return KEY_DDOWN;
                          case '<': return KEY_DLEFT; case '>': return KEY_DRIGHT; case 'S': return KEY_START; case 'E': return KEY_SELECT; case 'Z': return KEY_ZL; case 'z': return KEY_ZR; case 'M': return KEY_L | KEY_R | KEY_START;   // the hidden dev menu's
                          default: return 0; }
}
int act = STS3DS_ACTDEMO, keys = STS3DS_KEYS, emerald = STS3DS_EMERALD, enddemo = STS3DS_ENDDEMO, cls = -1, hp = 0; char room = 0;
int asc = 0, daily = 0, loop = 0, tray = 0, view = 0, ink = 0, soak = 0;   // view=N: pile view N (1 the deck, 4 the map) at 8 s
std::string pots, mods, blights;   // mods=Draft,Midas (a Custom run); daily=1; loop=N: Endless, N times round; blights=TimeMaze; tray=N: the relic tray at 8 s, its Nth item read; room=C: the boss chest
         // pots=Fire Potion,StancePotion: the belt; asc=N: the ascension level
int gold = 0, nopre = 0; std::string relics, event, deck, mpow, language;   // deck=Glacier,Multi-Cast: in place of the starting one; mpow=7: Poison on every monster
   // gold=, relics=The Courier,Molten Egg 2 ; event=NoteForYourself (with room=?); nopre=1: no skeletons read ahead
#ifdef STS3DS_DEVFILE
int play = 0, end = 0;
#else
int play = 1, end = 1;             // autoplay=1 / endturn=1 build them in
#endif
#ifdef STS3DS_CITYFIGHT
std::string fight = STS3DS_STR(STS3DS_CITYFIGHT);
#else
std::string fight;
#endif
void load() {
    for (char& ch : fight) if (ch == '_') ch = ' ';
#ifdef STS3DS_DEVFILE
    if (FILE* f = std::fopen("sdmc:/sts3ds_dev.txt", "r")) {
        char l[512];
        while (std::fgets(l, sizeof l, f)) {
            char* e = std::strchr(l, '='); if (!e) continue;
            *e++ = 0; e[std::strcspn(e, "\r\n")] = 0; const std::string k = l; const int v = std::atoi(e);
            if (k == "act") act = v; else if (k == "lang") language = e; else if (k == "keys") keys = v; else if (k == "emerald") emerald = v; else if (k == "enddemo") enddemo = v; else if (k == "cls") cls = v;
            else if (k == "ftue") ftue = v; else if (k == "dry") pace::force = v; else if (k == "clean") clean = v; else if (k == "play") play = v; else if (k == "end") end = v; else if (k == "hp") hp = v; else if (k == "press") press = e; else if (k == "pressms") pressms = v; else if (k == "cont") cont = v; else if (k == "settings") settings = v; else if (k == "room") room = e[0]; else if (k == "home") home = v; else if (k == "view") view = v; else if (k == "ink") ink = v; else if (k == "soak") soak = v; else if (k == "toast") toast = v; else if (k == "upd") upd = v; else if (k == "fight") fight = e; else if (k == "gold") gold = v; else if (k == "nopre") nopre = v; else if (k == "relics") relics = e; else if (k == "event") event = e; else if (k == "deck") deck = e; else if (k == "pots") pots = e; else if (k == "asc") asc = v; else if (k == "daily") daily = v; else if (k == "loop") loop = v; else if (k == "tray") tray = v; else if (k == "mods") mods = e; else if (k == "blights") blights = e; else if (k == "mpow") mpow = e;
        }
        std::fclose(f);
    }
#endif
}
}
#ifdef STS3DS_DEVFILE
namespace dev {
// sdmc:/mem.txt: each new low in free memory and where; every ten seconds the steps and frames a second
inline void watch(const char* where) {
    static u32 low = ~0u; static int steps = 0, frames = 0; static u64 t0 = 0;
    const u32 f = linearSpaceFree(); const u64 now = osGetTime();
    steps++; if (!pace::dry) frames++;
    const bool sec = t0 && now - t0 >= 10000;
    if (f + 131072 < low || sec) if (FILE* o = std::fopen("sdmc:/mem.txt", "a")) {
        if (f + 131072 < low) { low = f; std::fprintf(o, "low %u K heap %u K app %u M | %s\n", (unsigned)(f >> 10), (unsigned)(mallinfo().arena >> 10), (unsigned)(osGetMemRegionSize(MEMREGION_APPLICATION) >> 20), where); }
        if (sec) std::fprintf(o, "steps %.1f/s frames %.1f/s x%d drawn %.1f ms undrawn %.1f wait %.1f gpu %.1f | %s\n", steps * 1000.0 / (now - t0), frames * 1000.0 / (now - t0), pace::rate, pace::ms[0] / std::max(1, pace::n[0]), pace::ms[1] / std::max(1, pace::n[1]), pace::ms[2] / std::max(1, pace::n[0]), C3D_GetDrawingTime(), where);
        std::fclose(o);
    }
    if (!t0 || sec) { t0 = now; steps = frames = 0; for (double& v : pace::ms) v = 0; pace::n[0] = pace::n[1] = 0; }
}
}
#endif
#endif

// Floating numbers fed from Combat::events.
// libGDX Interpolation curves the game's effects use (a in 0..1).
namespace ease {
inline float pow2In(float a) { return a * a; }
inline float pow3In(float a) { return a * a * a; }
inline float pow5In(float a) { return a * a * a * a * a; }
inline float pow2Out(float a) { return 1 - (a - 1) * (a - 1); }
inline float pow2(float a) { return a <= 0.5f ? 2 * a * a : 1 - 2 * (a - 1) * (a - 1); }   // Interpolation.pow2
inline float pow5Out(float a) { float b = a - 1; return b * b * b * b * b + 1; }
inline float pow3Out(float a) { float b = a - 1; return b * b * b + 1; }
inline float pow4In(float a) { return a * a * a * a; }
inline float pow4Out(float a) { float b = a - 1; return 1 - b * b * b * b; }
inline float fade(float a) { return a * a * a * (a * (a * 6 - 15) + 10); }
inline float exp10In(float a) { const float mn = 1.0f / 1024; return (std::pow(2.0f, 10 * (a - 1)) - mn) / (1 - mn); }
inline float exp10(float a) {             // Interpolation.exp10 (in-out)
    const float mn = 1.0f / 1024, k = 1 / (1 - mn);
    if (a <= 0.5f) return (std::pow(2.0f, 10 * (a * 2 - 1)) - mn) * k / 2;
    return (2 - (std::pow(2.0f, -10 * (a * 2 - 1)) - mn) * k) / 2;
}
inline float exp10Out(float a) { const float mn = 1.0f / 1024; return 1 - (std::pow(2.0f, -10 * a) - mn) / (1 - mn); }
inline float bounceOut(float a) {
    if (a < 1 / 2.75f) return 7.5625f * a * a;
    if (a < 2 / 2.75f) { a -= 1.5f / 2.75f; return 7.5625f * a * a + 0.75f; }
    if (a < 2.5f / 2.75f) { a -= 2.25f / 2.75f; return 7.5625f * a * a + 0.9375f; }
    a -= 2.625f / 2.75f; return 7.5625f * a * a + 0.984375f;
}
inline float bounceIn(float a) { return 1 - bounceOut(1 - a); }
// libGDX Interpolation.bounceOut (BounceOut(4)), as the game has it: past 1 it holds at 1
inline float gdxBounceOut(float a) {
    if (a == 1) return 1;
    const float widths[4] = {0.68f, 0.34f, 0.2f, 0.15f}, heights[4] = {1, 0.26f, 0.11f, 0.03f};
    a += widths[0] / 2;
    float width = 0, height = 0;
    for (int i = 0; i < 4; i++) { width = widths[i]; if (a <= width) { height = heights[i]; break; } a -= width; }
    a /= width;
    float z = 4 / width * height * a;
    return 1 - (z - z * a) * width;
}
inline float gdxBounceIn(float a) { return 1 - gdxBounceOut(1 - a); }   // Interpolation.bounceIn (BounceIn(4))
inline float exp5In(float a) { const float mn = 1.0f / 32; return (std::pow(2.0f, 5 * (a - 1)) - mn) / (1 - mn); }
inline float exp5Out(float a) { const float mn = 1.0f / 32; return 1 - (std::pow(2.0f, -5 * a) - mn) / (1 - mn); }
inline float circleOut(float a) { a -= 1; return std::sqrt(std::max(0.0f, 1 - a * a)); }
// Interpolation.elasticOut = ElasticOut(value 2, power 10, bounces 7, scale 1)
inline float elasticOut(float a) {
    if (a <= 0) return 0;
    const float bounces = 7 * 3.14159265f * -1;
    a = 1 - a;
    return 1 - std::pow(2.0f, 10 * (a - 1)) * std::sin(a * bounces);
}
inline float elasticIn(float a) {   // ElasticIn(2, 10, 7, 1)
    if (a >= 0.99f) return 1;
    return std::pow(2.0f, 10 * (a - 1)) * std::sin(a * 7 * 3.14159265f * -1);
}
inline float swing(float a) {                    // Interpolation.swing (scale 1.5)
    const float k = 3;                           // Swing's constructor doubles it
    if (a <= 0.5f) { a *= 2; return a * a * ((k + 1) * a - k) / 2; }
    a -= 1; a *= 2; return a * a * ((k + 1) * a + k) / 2 + 1;
}
inline float pow2OutInverse(float a) { return a < 1e-6f ? 0 : 1 - std::sqrt(std::max(0.0f, 1 - a)); }
inline float swingIn(float a) { const float k = 2; return a * a * ((k + 1) * a - k); }   // Interpolation.swingIn
inline float swingOut(float a) { const float k = 2; a -= 1; return a * a * ((k + 1) * a + k) + 1; }
inline float lerp(float x, float y, float f) { return x + (y - x) * f; }
// MathUtils.lerp towards where something is going, a bit each frame (Interpolation.apply is lerp): there at once with Super Fast Mode
inline float follow(float x, float y, float f) { return modui::g_fast.instant ? y : lerp(x, y, f); }
}
constexpr float kGame = 400.0f / 1920.0f;      // the game's 1920-wide pixels -> top-screen pixels

// The game draws glows and flashes with additive blending (setBlendFunction(770, 1)); citro2d batches, so flush first.
// Additive light (glows, trails, flames, sparks) is tested against depth, so what stands in front still covers it, but
// writes none: its soft half-clear edges would otherwise cut the light drawn behind them (a card's glow clipped by the
// glow of the card on top of it).
static bool g_soft = false;   // soft() held: additive(false) goes back to soft (colour-only), not to writing depth
// The blend and depth-write state is remembered and only sent when it changes: each change breaks citro2d's batch.
static int g_bAdd = -1, g_dCol = -1, g_sEpoch = -1;       // -1: not known
// A change waits for something to draw with it (pace.cpp calls stateNow before a draw or a flush): most are taken back first.
static int g_wAdd = 0, g_wCol = 0;                        // what was asked for last
int g_stateSet = 0, g_stateSkip = 0;                      // dev: changes sent and saved
static void stateSync() { if (g_sEpoch != gfx::spineEpoch()) { g_sEpoch = gfx::spineEpoch(); g_bAdd = g_wAdd = 0; g_dCol = g_wCol = 0; pace::stale = false; } }   // spineDraw leaves the plain state
void stateLost() { stateSync(); g_dCol = -1; }            // C2D_Prepare set citro2d's own depth test
static void stateNow();
static void setState(int add, int col) {
    stateSync();
    g_wAdd = add; g_wCol = col;
    pace::stale = add != g_bAdd || col != g_dCol; pace::stateNow = stateNow;
    if (!pace::stale) g_stateSkip++;
}
static void stateNow() {
    stateSync();
    pace::stale = false;                                  // first: the flush below comes back here
    const int add = g_wAdd, col = g_wCol;
    if (add == g_bAdd && col == g_dCol) return;
    g_stateSet++;
    C2D_Flush();
    if (add != g_bAdd) {
        if (add) C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_SRC_ALPHA, GPU_ONE);
        else C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
    }
    C3D_DepthTest(true, GPU_GEQUAL, col ? GPU_WRITE_COLOR : GPU_WRITE_ALL);
    g_bAdd = add; g_dCol = col;
}
void additive(bool on) { setState(on, on || g_soft); }
void stateAgain() { stateLost(); setState(g_wAdd > 0, g_wAdd > 0 || g_soft); }   // after a C2D_Prepare
// Soft, normally blended sprites (fog, dust, smoke, clouds, puffs) get the additive rule too: tested against depth,
// writing none. Their half-clear rims would otherwise write depth and leave a dark ring wherever something drawn later
// sits behind them.
// citro2d's sheets sample nearest texels: crisp for the UI drawn 1:1, but an effect stretched past its packed size (an
// intent's flash at 5x, a slash, a blur wave) showed its texels as blocks. The effect passes switch the main sheet to
// bilinear while they draw (LinearFx); the ghost sheet (effects and the large intents) stays bilinear.
// inFrame: between C3D_FrameBegin and C3D_FrameEnd. citro2d remembers the texture it last bound and skips binding it
// again; binding another one behind its back would make its next batch draw from the wrong texture. So it binds this
// sheet itself first (an invisible, off-screen draw), and the rebind then only reloads the filter.
void imageFilter(C2D_Image im, bool linear, bool inFrame) {
    C3D_Tex* t = im.tex;
    inFrame = inFrame && !pace::dry;                     // a step not drawn binds nothing: the next frame's first card kept that sheet, not its own
    if (inFrame) { C2D_ImageTint z; C2D_AlphaImageTint(&z, 0); C2D_DrawImageAt(im, -512, -512, 0, &z, 0.01f, 0.01f); }
    C2D_Flush();
    C3D_TexSetFilter(t, linear ? GPU_LINEAR : GPU_NEAREST, linear ? GPU_LINEAR : GPU_NEAREST);
    if (inFrame) C3D_TexBind(0, t);                      // the state is read at bind: rebind so the next batch sees it
}
void sheetFilter(C2D_SpriteSheet sh, bool linear, bool inFrame = true) { if (sh) imageFilter(C2D_SpriteSheetGetImage(sh, 0), linear, inFrame); }
struct LinearFx {
    static int depth;
    LinearFx() { if (depth++ == 0) sheetFilter(g_sheet, true); }
    ~LinearFx() { if (--depth == 0) sheetFilter(g_sheet, false); }
};
int LinearFx::depth = 0;
// A card's face drawn off its packed size: smoothed while it draws (a file of its own, or the main sheet's starter cards)
void faceFilter(C2D_Image im, bool on) {
    if (im.tex != C2D_SpriteSheetGetImage(g_sheet, 0).tex) imageFilter(im, on, true);
    else if (on) { if (LinearFx::depth++ == 0) sheetFilter(g_sheet, true); }
    else if (--LinearFx::depth == 0) sheetFilter(g_sheet, false);
}
void soft(bool on) {   // the main sheet's puffs and fog are drawn at two to four times their size: smoothed while they are
    stateSync(); if (g_bAdd < 0) additive(false);
    if (on != g_soft) { if (on ? LinearFx::depth++ == 0 : --LinearFx::depth == 0) sheetFilter(g_sheet, on); }
    g_soft = on; setState(g_wAdd, on); }
#include "ui/stereo.h"
// Monster display names (localization monsters.json NAME, generated).
const char* monsterName(const std::string& id) {
    for (auto& e : spr::kMonsterNames) if (id == e.id) return e.name;
    return id.c_str();
}
// Power names (localization powers.json NAME) for the ids the port has.
const char* powerName(const std::string& id) {
    static const struct { const char* id; const char* name; } k[] = {{"Anger", "Enrage"}, {"IntangiblePlayer", "Intangible"}};
    for (auto& e : k) if (id == e.id) return e.name;
    for (auto& e : spr::kPowerText) if (id == e.id) return e.name;   // powers.json NAME (Flex: Strength Down)
    if (const char* n = modui::powerName(id)) return n;
    return id.c_str();
}
char g_playerName[24] = "Player";   // TopPanel shows the profile name

// Damage numbers hop out on an arc and fall back (DamageNumberEffect); other text drifts up (TextAboveCreatureEffect).
// DamageNumberEffect: 1.2 s, launched 150 px above the hit at 100-150 px/s sideways and 400-500 px/s up under
// -2000 px/s^2, red fading to white (+4/s), scale pow4Out 6 -> 1.2, fading out over the second half.
// HealNumberEffect: the same arc, chartreuse throughout, shrinking from 3x to nothing over its 1.2 s.
struct Popup { float x, y, vx, vy, g; char s[16]; u32 col; int life, dur; bool big, heal = false; };
Popup g_pop[24]; int g_popN = 0;
float frand(float a, float b) { return a + (b - a) * (std::rand() % 1000) / 999.0f; }
void popup(float x, float y, const char* s, u32 col, bool hop = false) {
    if (g_popN == 24) { for (int i = 1; i < 24; i++) g_pop[i - 1] = g_pop[i]; g_popN--; }
    Popup& p = g_pop[g_popN++]; p.x = x; p.y = y; std::snprintf(p.s, sizeof p.s, "%s", s); p.col = col; p.big = hop;
    if (hop) {
        p.y -= 150 * kGame; p.dur = p.life = 72;
        p.vx = (std::rand() & 1 ? 1 : -1) * frand(100, 150) * kGame / 60; p.vy = -frand(400, 500) * kGame / 60; p.g = 2000 * kGame / 3600;
    } else { p.dur = p.life = 60; p.vx = 0; p.vy = -0.5f; p.g = 0; }
}

// SumDamageEffect (the Summed Damage option): a second damage number on a target while its last is still up starts a
// gold total over it, 200 px above the hit, which every further hit adds to and holds for another 2.5 s. x, y in game px
// from the hit's place; the numbers still up are kept by target (DamageNumberEffect: 1.2 s).
struct SumDmg { const void* who; float x, y, vy = 90, d = 2.5f; int amt; };
struct DmgUp { const void* who; int amt; float d; };
std::vector<SumDmg> g_sums; std::vector<DmgUp> g_dmgUp;
void sumDamage(const void* who, float x, float y, int amt) {
    if (g_opt.sum && amt > 0) {
        bool had = false;
        for (auto& s : g_sums) if (s.who == who) { had = true; s.amt += amt; s.d = 2.5f; }
        if (!had) for (auto it = g_dmgUp.rbegin(); it != g_dmgUp.rend(); ++it) if (it->who == who) { g_sums.push_back({who, x, y - 200 * kGame, 90, 2.5f, it->amt + amt}); break; }
    }
    g_dmgUp.push_back({who, amt, 1.2f});
}
void tickSums(float dt) {
    for (size_t i = 0; i < g_dmgUp.size();) if ((g_dmgUp[i].d -= dt) < 0) g_dmgUp.erase(g_dmgUp.begin() + i); else i++;
    for (size_t i = 0; i < g_sums.size();) {
        SumDmg& s = g_sums[i]; s.d -= dt; s.y -= s.vy * dt * kGame; if (s.vy > 0) s.vy -= 50 * dt;
        if (s.d < 0) g_sums.erase(g_sums.begin() + i); else i++;
    }
}

const spr::PotionText* potionText(const PotionDef* p) {
    if (p) for (const auto& t : spr::kPotionText) if (!std::strcmp(t.id, p->id)) return &t;
    return p ? modui::potion(p) : nullptr;
}
// The potion's description at potency n (initializeData; Sacred Bark's 2 switches some to their plural text)
std::string potionDescription(const spr::PotionText* pt, int n) {
    if (!pt) return {};
    if (auto* q = modui::potOf(pt)) return sts::modding::potionWords(q->def, nullptr);
    const char* t = n != 1 && pt->descAlt ? pt->descAlt : pt->desc;
    char b[256]; std::snprintf(b, sizeof b, t, n, n); return b;
}
// PotionEffect.RAINBOW: the liquid's colour, (cosDeg((ms + k) / 10 % 360) + 1.25) / 2.3 with k 0, 1000, 2000
u32 rainbowColour(float alpha) {
    u64 ms = osGetTime();
    auto ch = [&](u64 k) { float d = (float)(((ms + k) / 10) % 360) * 3.14159265f / 180; return (u8)(255 * std::min(1.0f, (std::cos(d) + 1.25f) / 2.3f)); };
    return C(ch(0), ch(1000), ch(2000), (u8)(255 * alpha));
}
// A rainbow potion's cycling liquid and its glass over the baked sprite (top-left at x, y, scale k)
void rainbowOver(const spr::PotionText* pt, bool large, float x, float y, float z, float k, float alpha) {
    if (!pt || pt->rainS < 0) return;
    C2D_ImageTint t; C2D_PlainImageTint(&t, rainbowColour(alpha), 1);
    C2D_DrawImageAt(img(g_sheet, large ? pt->rainL : pt->rainS), x, y, z + 0.0002f, &t, k, k);
    C2D_ImageTint g; C2D_AlphaImageTint(&g, alpha);
    C2D_DrawImageAt(img(g_sheet, large ? pt->glassL : pt->glassS), x, y, z + 0.0004f, &g, k, k);
}
// A potion h px tall for a close look, from its own 100 px picture
void potionLarge(const spr::PotionText* pt, float cx, float cy, float h, float z, float alpha) {
    if (!pt) return;
    const modui::Pot* own = modui::potOf(pt); int like = (int)(pt - spr::kPotionText); C2D_SpriteSheet sh = nullptr;
    if (own) { like = -1; sh = modui::icons[own->icon].sh; if (!sh) for (auto& o : spr::kPotionText) if (!std::strcmp(o.id, own->like)) like = (int)(&o - spr::kPotionText); }
    if (!sh && like >= 0) sh = potionSheet(like);
    C2D_Image im = sh ? C2D_SpriteSheetGetImage(sh, own && like < 0 ? 2 : 0) : img(g_sheet, pt->sprL); const float k = h / im.subtex->height;
    const float x = std::floor(cx - h / 2 + 0.5f), y = cy - h / 2;
    C2D_ImageTint t; C2D_AlphaImageTint(&t, alpha);
    C2D_DrawImageAt(im, x, y, z, &t, k, k);
    if (!sh) { rainbowOver(pt, true, x, y, z, k, alpha); return; }
    if (pt->rainS < 0) return;
    C2D_ImageTint r; C2D_PlainImageTint(&r, rainbowColour(alpha), 1);
    C2D_DrawImageAt(C2D_SpriteSheetGetImage(sh, 1), x, y, z + 0.0002f, &r, k, k);
    C2D_DrawImageAt(C2D_SpriteSheetGetImage(sh, 2), x, y, z + 0.0004f, &t, k, k);
}
using spr::PotionText;

struct Screen;
// A room without a fight (RestRoom, TreasureRoom, ShopRoom, EventRoom), one file each in src/ui/rooms/, included after
// Screen at the end of this file so it can use the screen's parts. Screen owns the current one and calls it in its
// frame; it keeps the shared parts itself (the scene, the top bar, the potions, the relic bar, the grid select, the
// reward screen and Proceed, the fade). enterRoom makes it from the map node's type.
struct RoomUi {
    virtual ~RoomUi() = default;
    virtual void enter() {}
    virtual void tick() {}                                        // once a frame, before the screen's own effects
    virtual bool input(u32 down, u32 up, u32 held) { return false; }   // true: consumed (the views and the relic bar go first)
    virtual void langWas() {}                                     // the language is about to change / has changed: its stored texts
    virtual void langNow() {}
    virtual void drawTop() {}                                     // over the room's scene, under the banner and rewards
    virtual void drawBottom() {}                                  // the touch screen, when no reward screen is up
    virtual bool covers() const { return false; }                 // true: drawBottom replaces the combat's touch screen
    virtual bool underFx() const { return false; }                // true: drawTop is the room itself, under the effects and speech; false: a screen over them
    virtual bool drawScene() { return false; }
    virtual bool drawsSpeech() const { return false; }
    virtual bool noPotions() const { return false; }               // the room's event refuses potions (We Meet Again)             // true: it draws the speech bubbles itself (over its npc)                    // true: it drew the top screen's scene (no creatures)
};
std::unique_ptr<RoomUi> makeRoom(Screen& s, RoomType t);
std::unique_ptr<RoomUi> makeNeowRoom(Screen& s, bool done = false);   // done: NeowEvent(true), the blessing taken
std::unique_ptr<RoomUi> makeResumedEvent(Screen& s, const char* key);   // an event back from its fight (reopen)
std::unique_ptr<RoomUi> makeBossChest(Screen& s);
std::unique_ptr<RoomUi> makeActEnd(Screen& s);
std::unique_ptr<RoomUi> makeSpireHeart(Screen& s);              // VictoryRoom(HEART): the SpireHeart event

struct Screen {
    RunRngs rngs; std::unique_ptr<Combat> c;
#if !defined(STS3DS_DEVFILE) && (defined(STS3DS_FIRST_FIGHT) || defined(STS3DS_POTIONDEMO) || defined(STS3DS_REWARDDEMO) || defined(STS3DS_AUTOPLAY) || \
    defined(STS3DS_AIMDEMO) || defined(STS3DS_VFXDEMO) || defined(STS3DS_INSPECTDEMO) || defined(STS3DS_TEXTAUDIT)) && !defined(STS3DS_WALK)
#define STS3DS_DIRECT_FIGHT 1            // dev captures boot straight into a fight (no map intro)
#endif
#if defined(STS3DS_FTUEDEMO) && (STS3DS_FTUEDEMO == 2 || STS3DS_FTUEDEMO == 3) && !defined(STS3DS_DIRECT_FIGHT)
#define STS3DS_DIRECT_FIGHT 1            // dev: `make ftuedemo=2/3` the first fight's tutorial
#endif
#if defined(STS3DS_DEV) && !defined(STS3DS_FTUEDEMO) && (defined(STS3DS_DIRECT_FIGHT) || defined(STS3DS_ROOM) || defined(STS3DS_BOSSDEMO) || \
    defined(STS3DS_WALK) || defined(STS3DS_EVENTFILE) || defined(STS3DS_STUBROOM) || defined(STS3DS_GRIDDEMO) || defined(STS3DS_CARDDEMO) || \
    defined(STS3DS_RELICDEMO) || defined(STS3DS_BOSSCHESTDEMO) || (defined(STS3DS_ACTDEMO) && !defined(STS3DS_ACTDEMO_NONE)))
#define STS3DS_NO_FTUE 1                 // dev captures play on without the tutorial's popups
#endif
#ifndef STS3DS_FIRST_FIGHT
#define STS3DS_FIRST_FIGHT 0             // dev: `make first_fight=N` starts at encounter N (screenshots without key input)
#endif
    int fight = STS3DS_FIRST_FIGHT;
    int focus = 0, selected = -1, target = 0;
    bool targeting = false;
    // --- kept between fights (until the run layer owns it): the potion belt, its drop odds, the act's map (made in startRun)
    const PotionDef* potions[kMaxPotionSlots] = {};   // potSlots() of them in use (Potion Belt: 5)
    StsRandom potionRng{0}; int potionMod = 0; bool potionRolled = false; const PotionDef* potionDrop = nullptr;
    DungeonMap actMap; int mapBoss = 0;
    // The run's place on the map: the current room (row -1 before the first, as currNode (0, -1)), firstRoomChosen,
    // the taken edges (MapEdge.taken, by id), the hovered room (-1: none; set by the map's input) and each room's
    // MapRoomNode look: scale, colour (AVAILABLE or NOT_TAKEN, and its alpha), oscillateTimer, angle, taken.
    int mapCurX = 0, mapCurY = -1, mapHoverX = -1, mapHoverY = -1; bool firstRoomChosen = false;
    std::vector<uint32_t> mapTakenEdges;
    struct MapVis { float scale = 0.5f, alpha = 1, osc = 0, angle = 0; bool avail = false, taken = false, highlighted = false; };
    MapVis mapVis[MAP_HEIGHT][MAP_WIDTH];
    // Map travel (DungeonMapScreen + the room transition): `roomless` is the run's start before its first room (the
    // Neow room's place: no fight, complete); the intro's scrollWaitTimer and the "Select a Starting Room" tip; a
    // picked room's animWaitTimer; MapCircleEffect, FadeWipeParticle and AbstractDungeon's 0.8 s fade.
    bool roomless = false, mapDismissable = true;
    float scrollWait = 0, tipFader = 0, tipTimer = 0;
    int pickX = -1, pickY = -1; float pickWait = 0;
    int mapTapX = -1, mapTapY = -1;                 // the room a touch went down on
    struct MapCircle { bool on = false; int x = 0, y = 0; float dur = 0, scale = 3, angle = 0; } mcircle;
    struct Wipe { bool on = false; float delay = 0, dur = 1, lerp = 0, a = 0; } wipe;
    static float fadeTime() { return g_opt.fast ? 0.001f : 0.8f; }   // AbstractDungeon.fadeIn / fadeOut
    int fadeDir = 0; float fadeTimer = 0, fadeA = 0;  // 1 fading out, -1 fading in; fadeColor's alpha
#if defined(STS3DS_DEV) && defined(STS3DS_POTIONDEMO)
    bool mapDemoComplete = false;        // the potion demo shows the map as if the fight were won (the pulse, for captures)
#endif
    // The potion pop-up (PotionPopUp) on a slot, its highlighted half (0 Drink / Throw, 1 Discard), a thrown potion
    // being aimed (the card's targeting arrow, from the slot), and the top bar under the buttons (X).
    int potOpen = -1, potSel = 0, potAim = -1; bool potTouch = false;
    int barFocus = -1;
    // The pile and map views: 1 deck, 2 draw pile, 3 discard pile, 4 map; scrolled by the D-pad, circle pad or a drag.
    int viewSel = -1, viewTapX = 0, viewTapY = 0; bool viewTapMoved = false;                                // the pile card shown large on the top screen
    float selT = 0, liftA = 0;                       // the picked card's black (SingleCardViewPopup); OverlayMenu's black screen as it lifts
    int viewPile = 0; float viewScroll = 0, viewT = 0, viewDragS = 0, viewVel = 0; int viewDragY = -1;
    std::vector<float> viewGrow;   // each card's step up under the focus, 0 .. 1
    std::vector<float> viewRise;   // MasterDeckViewScreen.hideCards: each card starts 100-200 px under its slot, then cardLerpSnap   // viewVel: the scroll target
    // The inspect view (SingleCardViewPopup): open on L (tap: stays open; hold: a peek that closes on release),
    // closed by B / L / a tap off the hand. viewUpgrade is the View Upgrade checkbox, kept between cards as in the game.
    bool inspecting = false, viewUpgrade = false;
    float inspectT = 0, lHeld = 0;
    static bool canPreviewUpgrade(const Card* k) {   // allowUpgradePreview: not curses or statuses (or done already)
        return !k->upgraded && !k->isLocked && !k->unseen && k->type != CardType::Status && k->type != CardType::Curse;
    }
    static bool onCheckbox(int px, int py) { return px >= 88 && px < 232 && py >= 70 && py < 100; }
    // Stylus: a tap selects (a second tap plays); a drag carries the card. Above the hand (y < kDropY) a card that
    // needs no target plays on release; one that does goes to the middle of the hand, as the game holds a card being
    // aimed, and the stylus aims the game's targeting arrow on the top screen instead (see aimPoint). No guide text,
    // zone or markers: the arrow, its colour and the reticle are the feedback, as in the game.
    static constexpr int kDropY = 96;
    int touchCard = -1; bool dragging = false, aimTouch = false, inDrop = false; int touchX0 = 0, touchY0 = 0; touchPosition lastTouch{};
    int hover = -1;                                      // the living monster under the arrow (index into living())
    float arrowX = 200, arrowY = 120, arrowTimer = 0;     // the arrow tip (mouseLerpSnap) and its elasticOut pop
    const Card* aimCard = nullptr;                       // the card being aimed (held at the hand's centre)
    bool arrowFresh = true;
    char msg[48] = ""; int msgLife = 0;
    bool enemyPhase = false;   // End Turn button reads "Enemy Turn" from EnemyTurn to the next TurnStart
    // Turn banners (BattleStartEffect 4 s, PlayerTurnEffect / EnemyTurnEffect 2 s). The banner font is drawn at 28 px
    // where the game's is 72, so the strip, offsets and swords use the same 28/72.
    struct Banner { int kind = 0, frame = 0, turn = 1; float h = 0, a = 0, scale = 1, x1 = 200, x2 = 600, t1 = 1, t2 = 1;
                    bool boss = false, turnSound = false, swordShake = false; float swordT = 0.5f; } ban;
    static constexpr float kBan = 28.0f / 72.0f;
    // AbstractDungeon.fadeColor: Exordium 1e0f0a, TheCity 0a1e1e, TheBeyond and TheEnding 140a1e; the strips use half of it
    // (bgColor = fadeColor / 2)
    u32 fadeRgb(int div = 1) const {
        static const u8 k[3][3] = {{0x1e, 0x0f, 0x0a}, {0x0a, 0x1e, 0x1e}, {0x14, 0x0a, 0x1e}};
        const u8* q = k[run.act <= 1 ? 0 : run.act == 2 ? 1 : 2]; return C(q[0] / div, q[1] / div, q[2] / div, 0);
    }
    void startBanner(int kind) {
        ban = Banner(); ban.kind = kind; ban.turn = c->turn;
        if (kind == 1) {   // BattleStartEffect(): the boss sting, else one of the two at random
            ban.boss = roomKind == RoomKind::Boss;
            sfx::play(ban.boss ? "BATTLE_START_BOSS" : std::rand() & 1 ? "BATTLE_START_1" : "BATTLE_START_2");
        } else if (kind == 2) sfx::play("TURN_EFFECT");   // PlayerTurnEffect()
        else sfx::play("ENEMY_TURN");                     // EnemyTurnEffect()
    }
    void tickBanner() {
        if (!ban.kind) return;
        const float dt = 1.0f / 60, dur = ban.kind == 1 ? 4 : 2, d = dur - ban.frame * dt, H = 150 * kBan;
        if (ban.kind == 1) {
            if (d > 3) ban.h = ease::follow(ban.h, H, dt * 3); else if (d < 0.5f) ban.h = ease::follow(ban.h, 0, dt * 3);
            if (d < 3 && ban.t1 != 0) { ban.t1 = std::max(0.0f, ban.t1 - dt); ban.x1 = ease::lerp(ban.x1, -100, ease::pow2In(1 - ban.t1)); }
            else if (d < 3 && ban.t2 != 0) {
                if (!ban.turnSound) {   // "Player Turn" starts in: TURN_EFFECT and showIntent
                    ban.turnSound = true; sfx::play("TURN_EFFECT");
                    for (auto& a : anims) a.second.intentTarget = 1;
                }
                ban.t2 = std::max(0.0f, ban.t2 - dt); ban.x2 = ease::lerp(ban.x2, 200, ease::pow2In(1 - ban.t2));
            }
            ban.a = ease::follow(ban.a, d > 1 ? 1 : 0, dt * 5);
            // updateSwords: the boss's swords hit at 0.1 s left of their 0.5 s: a MED / SHORT shake and 30
            // UpgradeShineParticleEffects round the screen's centre (150 either side, 10 below to 50 above), half of
            // them on the top-level queue (over the banner)
            ban.swordT = std::max(0.0f, ban.swordT - dt);
            if (ban.boss && ban.swordT < 0.1f && !ban.swordShake) {
                ban.swordShake = true; screenShake(50);
                for (int i = 0; i < 30; i++) mvfx.push_back(shineSpark(960 + frand(-150, 150), (240 - 120) / kGame + frand(-10, 50), std::rand() & 1));
            }
        } else {
            if (d > 1.5f) ban.h = ease::follow(ban.h, H, dt * 3); else if (d < 0.5f) ban.h = ease::follow(ban.h, 0, dt * 3);
            if (d > 1.5f) { float x = (d - 1.5f) * 2; ban.scale = ease::lerp(1, 3, ease::exp10In(x)); ban.a = ease::lerp(1, 0, ease::exp10In(x)); }
            else if (d < 0.5f) { ban.scale = ease::lerp(0.9f, 1, ease::pow3In(d * 2)); ban.a = ease::pow3In(d * 2); }
        }
        ban.frame += g_opt.fast ? 2 : 1;                  // Fast Mode: its duration runs twice as fast
        if (ban.frame > dur * 60) ban.kind = 0;
    }
    // renderSwords: two copies of the sword, centred on swordX and its mirror, 20 px above the middle, riding with
    // "Battle Start" as it leaves. swordColor (0.9, 0.9, 0.85) fades in over 0.5 s and stays. Outside a boss fight
    // they sit crossed at the centre (angle -50); a boss's fly in from 50 px off each side, spinning from 500 degrees.
    void drawSwords() {
        float k = ban.swordT / 0.5f, sa = ease::lerp(1, 0.01f, ease::fade(k));
        float sx = 200, ang = -50;
        if (ban.boss) { float p = ease::pow3Out(k); sx = ease::lerp(200, -50 * kBan, p); ang = ease::lerp(-50, 500, p); }
        C2D_ImageTint t; C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * sa)), 0.12f);   // ~x0.88 for its (0.9, 0.9, 0.85)
        C2D_Image sw = img(g_sheet, spr::vfx_battle_sword);
        const float deg = 3.14159265f / 180, cy = 120 - 20 * kBan, shift = ban.x1 - 200;
        // libGDX turns counter-clockwise with y up; C2D turns clockwise with y down, so the angles flip sign. The
        // mirror copy's scale (-1, -1) plus its -angle + 180 is a plain turn by -angle (C2D's negative scale moves the
        // pivot off the centre, so it is drawn that way)
        C2D_DrawImageAtRotated(sw, 400 - sx + shift, cy, 0.882f, ang * deg, &t, 1, 1);
        C2D_DrawImageAtRotated(sw, sx + shift, cy, 0.882f, -ang * deg, &t, 1, 1);
    }
    void drawBanner() {
        PROF("banner");
        if (!ban.kind) return;
        char sub[48];   // "1st turn" (getOrdinalNaming + BattleStartEffect TEXT[3])
        int n = ban.turn; const char* ord = (n % 100 >= 11 && n % 100 <= 13) ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
        std::snprintf(sub, sizeof sub, "%d%s%s", n, lang::english() ? ord : "", tr(" turn"));
        float a = std::max(0.0f, std::min(1.0f, ban.a));
        C2D_DrawRectSolid(-8, 120 - ban.h / 2, 0.88f, 416, ban.h, fadeRgb(2) | ((u32)(255 * a * (ban.kind == 3 ? 0.8f : 0.75f)) << 24));
        u32 gold = C(239, 200, 81, (u8)(255 * a)), grey = C(179, 179, 179, (u8)(255 * a));
        float my = 120 - 20 * kBan, sy = 120 + 30 * kBan;
        if (ban.kind == 1) {
            drawSwords();
            drawTextScaled(F_BANNER, tr("Battle Start"), ban.x1, my, 0.884f, gold, 1);
            drawTextScaled(F_BANNER, tr("Player Turn"), ban.x2, my, 0.884f, gold, 1);
            drawTextScaled(F_BOLD, sub, ban.x2, sy, 0.884f, grey, 1);
        } else if (ban.kind == 2) {
            mintyCalendar(a);
            drawTextScaled(F_BANNER, tr("Player Turn"), 200, my, 0.884f, gold, ban.scale);
            drawTextScaled(F_BOLD, sub, 200, sy, 0.884f, grey, ban.scale);
        } else drawTextScaled(F_BANNER, tr("Enemy Turn"), 200, 120, 0.884f, gold, ban.scale);
    }
    // Pacing: the combat advances one action at a time; each action's events set how many frames to wait after it.
    int wait = 0; bool idle = false;
    // Skeleton units -> top-screen pixels (tools/pack_proto.py SPINE_SCALE: the textures are packed at this size).
    static constexpr float kSpineScale = 0.26f;
    // updateIntentVFX's particles round the intent (intentHb centre = ix, iy): 0 DebuffParticleEffect, 1 BuffParticleEffect,
    // 2 ShieldParticleEffect, 3 UnknownParticleEffect, 4 StunStarEffect. Art packed at 2x the top screen's scale.
    struct Anim;
    struct IPart { int kind, spr; float x, y, d, rot = 0, spin = 0, sc = 0, ts = 1, vy = 0, r = 1, g = 1, b = 1, a = 0; bool behind = false; };
    int debuffImgNum = 0, unknownNum = 0;         // DebuffParticleEffect.IMG_NUM, UnknownParticleEffect.renderNum (static)
    void spawnIntentPart(Anim& a, Intent in) {
        IPart q{}; q.x = a.ix; q.y = a.iy;
        switch (in) {
        case Intent::AttackDebuff: case Intent::Debuff: case Intent::StrongDebuff: case Intent::DefendDebuff:
            q.kind = 0; q.d = 4; q.x += frand(-36, 36) * kGame; q.y += frand(-36, 36) * kGame; q.rot = frand(0, 360);
            q.spin = (std::rand() & 1) ? -120 : 120;   // spinClockwise: rotation + (libGDX), here turned the other way
            q.spr = debuffImgNum == 0 ? spr::ghost::debuffVFX1 : debuffImgNum == 1 ? spr::ghost::debuffVFX3 : spr::ghost::debuffVFX2;
            q.behind = debuffImgNum == 0; debuffImgNum = (debuffImgNum + 1) % 3; break;
        case Intent::AttackBuff: case Intent::Buff: case Intent::DefendBuff: {
            q.kind = 1; q.d = 0.5f; q.x += frand(-25, 25) * kGame; q.y -= frand(-20, 10) * kGame; q.rot = frand(-5, 5);
            int r = std::rand() % 3; q.spr = r == 0 ? spr::ghost::buffVFX1 : r == 1 ? spr::ghost::buffVFX2 : spr::ghost::buffVFX3;
            q.behind = std::rand() & 1; q.vy = frand(30, 50); q.sc = frand(1, 1.5f); break; }
        case Intent::AttackDefend:
            q.kind = 2; q.d = 2; q.sc = 0.5f; q.spr = spr::ghost::intentDefend; q.behind = true; break;
        case Intent::Unknown:
            q.kind = 3; q.d = 1.5f; q.sc = 0.01f; q.spr = spr::ghost::intentUnknownL; q.a = 1;
            if (unknownNum == 1) { q.ts = 1.2f; q.r = q.g = q.b = 1; }
            else {
                q.ts = 0.8f; q.rot = unknownNum == 0 ? 24 : -24; q.x += (unknownNum == 0 ? -24 : 24) * kGame; q.y += frand(6, 10) * kGame;
                if (std::rand() & 1) { q.r = 0.855f; q.g = 0.647f; q.b = 0.125f; } else { q.r = 1; q.g = 0.843f; q.b = 0; }   // GOLDENROD / GOLD
                q.behind = true;
            }
            unknownNum = (unknownNum + 1) % 3; break;
        case Intent::Stun:
            q.kind = 4; q.d = 2; q.sc = 1; q.spr = spr::ghost::tinyStar; q.rot = frand(0, 360); break;
        default: return;
        }
        a.ip.push_back(q);
    }
    void tickIntentVfx(const Monster* m, Anim& a) {
        const float dt = 1.0f / 60;
        if (a.intentA > 0 && !m->isDying && !m->isEscaping) {   // update(): updateIntentVFX only while alive and staying
            float every = 0;
            switch (m->intent) {
            case Intent::AttackDebuff: case Intent::Debuff: case Intent::StrongDebuff: case Intent::DefendDebuff: every = 1; break;
            case Intent::AttackBuff: case Intent::Buff: case Intent::DefendBuff: every = 0.1f; break;
            case Intent::AttackDefend: case Intent::Unknown: every = 0.5f; break;
            case Intent::Stun: every = 0.67f; break;
            default: break;
            }
            if (every > 0 && (a.ipTimer -= dt) < 0) { a.ipTimer = every; spawnIntentPart(a, m->intent); }
        }
        for (size_t i = 0; i < a.ip.size();) {
            IPart& q = a.ip[i]; const float d = q.d;
            switch (q.kind) {
            case 0:
                q.rot += q.spin * dt;
                if (d > 3) q.a = ease::fade(1 - (d - 3));
                else if (d <= 1) { q.a = 1 - ease::fade(1 - d); q.sc = 1 - ease::fade(1 - d); }
                if (d > 2) q.sc = ease::gdxBounceOut(4 - d);
                break;
            case 1:
                q.sc += dt / 2;
                if (d < 0.5f) q.a = 1 - ease::fade(1 - d * 2);
                q.y -= dt * q.vy * kGame; break;
            case 2:
                q.sc += dt * 1.1f;
                q.a = d > 1 ? 0.3f * ease::fade(1 - (d - 1)) : 0.3f - 0.3f * ease::fade(1 - d); break;
            case 3:
                if (d > 0.5f) q.sc = ease::lerp(0.01f, q.ts, ease::elasticOut(1.5f - d));
                break;
            case 4: {
                q.rot -= dt * 60;
                float u = d < 1 ? d : 1 - (d - 1);
                q.a = ease::pow5Out(u); float c = d < 1 ? ease::pow2Out(u) : ease::pow4Out(u);
                q.r = c; q.g = c * 0.9f; q.b = c * 0.3f; break; }
            }
            q.d -= dt;
            if (q.kind == 3 && q.d >= 0 && q.d < 0.5f) q.a = q.d * 2;
            if (q.d < 0) { a.ip.erase(a.ip.begin() + i); continue; }
            i++;
        }
    }
    void drawIntentParts(const Anim& a, bool behind, float z) {
        LinearFx lfx;
        C2D_ImageTint t;
        soft(true);
        C2D_Flush(); C2D_SetTintMode(C2D_TintMult);   // sb.setColor: the art times the colour
        for (const IPart& q : a.ip) {
            if (q.behind != behind) continue;
            C2D_PlainImageTint(&t, C((u8)(255 * q.r), (u8)(255 * q.g), (u8)(255 * q.b), (u8)(255 * std::max(0.0f, std::min(1.0f, q.a)))), 1);
            bool add = q.kind == 1 || q.kind == 2;   // BuffParticleEffect / ShieldParticleEffect: additive
            if (add) additive(true);
            float x = q.x, y = q.y;
            if (q.kind == 4) { x -= std::cos(3.14159265f * q.d) * 30 * kGame; y += std::cos(3.14159265f * q.d * 2) * 5 * kGame; }
            C2D_DrawImageAtRotated(img(g_ghost, q.spr), x, y, z, -q.rot * 3.14159265f / 180, &t, q.sc * 0.5f, q.sc * 0.5f);
            if (add) additive(false);
        }
        C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
        soft(false);
    }
    struct Anim {
        int shake = 0; bool acted = false;
        // AbstractMonster's deathTimer (1.8 s, more for bosses and last words) and its tint's alpha: once under 1.8 s the
        // alpha lerps to 0 at 3 a second (TintEffect.fadeOut); escT: seconds since escape() (3 s off to the right)
        float deathT = 0, deathA = 1, escT = -1;
        float k = 1;                             // the skeleton's scale (1 / loadAnimation's scale: The Guardian 0.5)
        bool fixedHb = false;                    // the hitbox is the constructor's, not the pose's outline (Writhing Mass)
        bool hbLive = false;                     // the outline has been taken from a drawn pose (the first one snaps)
        // AbstractCreature's animX / animY (game px; the hitbox, bar and intent follow them) and its animation
        float animX = 0, animY = 0, animT = 0, vY = 0; int motion = -1; bool shakeToggle = false;
        float tintT = 0, tintC[3] = {1, 1, 1};   // DamageAction's FIRE / POISON tint, easing back to white
        const gfx::SpineAsset* asset = nullptr;
        std::shared_ptr<spine::Skeleton> sk;
        std::shared_ptr<ragdoll::Doll> doll; float dollX = 0, dollY = 0;     // thrown by the hit that killed it (ragdoll.inl)
        std::shared_ptr<spine::AnimationStateData> sd;
        std::shared_ptr<spine::AnimationState> st;   // track 0, driven like the game's (see Combat::animate)
        // the Watcher's eye (watcher/eye_anim), its own skeleton set on the body's eye_anchor bone
        const gfx::SpineAsset* eyeAsset = nullptr; int eyeBone = -1;
        std::shared_ptr<spine::Skeleton> eyeSk; std::shared_ptr<spine::AnimationStateData> eyeSd; std::shared_ptr<spine::AnimationState> eyeSt;
        float left = 20, right = 20, top = 60;   // idle bounds around the feet, in pixels
        float hbShown = -1; int hbDelay = 0;      // the orange trail of lost health, catching up after a pause
        float deadA = 1;                           // the bar's alpha once dead
        float escA = 1;                            // and while escaping (hbAlpha, fadeLerpSnap)
        int intentSeq = -1;                        // the last createIntent shown
        float retT = 0, retA = 0;                  // reticleAnimTimer, reticleAlpha
        std::map<std::string, std::pair<int, float>> amt;   // a power's amount as drawn and its fontScale (8 on a change, then 1)
        int blockPop = 0;                          // gainBlockAnimation: 0.7 s
        int hbShow = 42;                           // showHealthBar: the bar fades and drops in over 0.7 s
        float blockScale = 1;                     // more block on top of block: the number flashes gold at 5x, less: scarlet
        float blockCol[3] = {0.9f, 0.9f, 0.9f};  // blockTextColor's rgb, easing back to white (slowColorLerpSnap)
        int lastBlock = 0;                        // loseBlock to 0 (any cause but death) -> HbBlockBrokenEffect
        float intentA = 0, intentTarget = 1;      // intentAlpha: +1/s in after showIntent, -1/1.5 s out after acting
        float ix = 0, iy = 0; int intentSpr = -1; // where the intent was last drawn (for its flash)
        float nameT = 0, nameA = 0;               // renderName's hoverTimer and nameColor.a
        float fireT = 0;                          // the Collector's and the Torch Heads' fireTimer
        // AwakenedWingParticle (the Awakened One's second form): x, y its spot off the Hips bone (game px), tScale the
        // size it bounces out to over its first second, b its blue, a its alpha; 1 in 5 behind the body
        struct Wing { float x, y, tScale, rot, dur, scale, b, a; bool behind; };
        std::vector<Wing> wings;
        std::vector<int> intentFlash;             // FlashIntentParticle ages (frames), one every 0.17 s for 1 s
        int intentFlashSpawn = 0, intentFlashLeft = 0;
        std::vector<std::pair<std::string, int>> iconFlash;   // GainPowerEffect on a power icon: (power id, frame)
        float ipTimer = 0.5f;                     // intentParticleTimer (createIntent: 0.5)
        float intentAngle = 0;                    // Debuff / Strong Debuff icons turn at 150 deg/s
        std::vector<IPart> ip;                    // intentVfx
    };
    // Hand cards glide to their slots (AbstractCard's lerped current_x / current_y); cards leaving the hand fly to
    // where they went. w is the drawn width (72 in hand).
    // x, y: the card's centre; a: its angle (radians, clockwise, as citro2d turns)
    struct HandPos { const Card* c; float x, y, w, a = 0; bool glowing = false; float glowTimer = 0; std::vector<float> pulses;
                     float flashT = 0; u32 flashCol = 0; bool flashSuper = false; };   // flashVfx (smallfx.inl)
    std::vector<HandPos> handPos;
    // A card leaving the hand. Into the draw or discard pile it rides a Soul: it sets off in a random direction, turns
    // (faster and faster) until it faces the pile, then speeds up into it, drawing an ember trail behind.
    // rot / ang are the game's degrees (counter-clockwise, y up); ang is the card's own turn, following rot + 90.
    struct Soul { float px, py, speed, rot, rate, backUp, ang = 0, stutter = 0; bool cw, stop = false; std::vector<std::pair<float, float>> ctrl; };
    struct Ghost { const Card* c; float x, y, w, tx, ty, tw; int life; bool fade; int pile = 0; bool soul = false; Soul s{}; };
    int shuffleLeft = 0;                                             // EmptyDeckShuffleAction: one card a frame, the first 10 seen
    // ShowCardAndAddToDiscardEffect / ShowCardAndAddToDrawPileEffect (a monster's Slimed, Burn, Dazed, Wound...): the
    // new card at the top screen's centre, the next ones a card and 30 px padding to the left, then the right, then two
    // out (identifySpawnLocation, by the effects still showing; past five anywhere), growing from 0.01 to full size
    // (scaleLerpSnap), held 1.5 s, then off to its pile as a soul across the gap. Cards at the 72 px of the played card.
    struct Shown { const Card* c; float x, y, s, t; bool toDraw; };
    std::vector<Shown> shown;
    void showCreated(int uuid, bool toDraw, bool sound) {   // sound: ShowCardAndAddToDiscardEffect(card) alone has none
        const Card* k = nullptr;
        for (Card* x : toDraw ? c->drawPile : c->discardPile) if ((int)x->uuid == uuid) k = x;
        if (!k) return;
        int n = 0; for (auto& q : shown) if (q.toDraw == toDraw) n++;
        const float step = 72 + 30 * kGame * 72 / (300 * kGame);   // IMG_WIDTH + PADDING, at the 72 px card
        static const float kSlot[5] = {0, -1, 1, -2, 2};
        float x = n < 5 ? 200 + kSlot[n] * step : frand(40, 360), y = n < 5 ? 120 : frand(48, 192);
        shown.push_back({k, x, y, 0.01f, 1.5f, toDraw});
        cardPoof(x, y, 0.785f);                          // CardPoofEffect, behind the card
        if (sound) sfx::play("CARD_OBTAIN");
    }
    void tickShown() {
        const float dt = 1.0f / 60;
        for (size_t i = 0; i < shown.size();) {
            Shown& q = shown[i];
            q.s += (1 - q.s) * std::min(1.0f, dt * 7.5f);
            if ((q.t -= dt) < 0) {                       // card.shrink(); souls.discard / onToDeck
                ghosts.push_back(makeSoul(q.c, q.x, q.y - (240 + kScreenGap), 72 * q.s, 0, q.toDraw ? 1 : 0));
                shown.erase(shown.begin() + i); continue;
            }
            i++;
        }
    }
    void drawShown() {
        PROF("shown");
        for (size_t i = 0; i < shown.size(); i++) {
            const Shown& q = shown[i]; float w = 72 * q.s;
            drawCardFace(q.c, q.x - w / 2, q.y - w * 101 / 72 / 2, 0.79f + i * 0.001f, w);
        }
    }
    // Soul.discard / onToDeck / shuffle after setSharedVariables (rotation rate 150-300 deg/s, 1.5 s backstop). A card
    // shrinks to drawScale 0.12 as it goes: 0.12 / 0.75 of the hand's size here.
    Ghost makeSoul(const Card* k, float cx, float cy, float w, float handAng, int kind) {   // kind 0 discard, 1 to deck, 2 shuffle, 3 obtain, 4 empower
        Ghost g{k, cx - w / 2, cy - w * 101 / 72 / 2, w, 0, 0, 72 * 0.12f / 0.75f, 999, false, kind == 0 ? 2 : kind == 3 ? 3 : kind == 4 ? 4 : 1};
        g.soul = true;
        Soul& s = g.s;
        s.px = cx; s.py = cy; s.rate = 150 * frand(1, 2); s.backUp = 1.5f; s.ang = handAng;
        if (kind == 0) { s.rot = std::fmod(handAng + 270 + 360, 360); s.cw = false; s.speed = 200 * kSoulK * frand(1, 4); }
        else if (kind == 1) { s.rot = std::fmod(handAng + 270 + 360, 360); s.cw = true; s.speed = 200 * kSoulK * frand(0.2f, 1); }
        else if (kind == 3 || kind == 4) { s.rot = (float)(std::rand() % 360); s.cw = std::rand() & 1; s.speed = 200 * kSoulK * frand(0.2f, 1); }   // Soul.obtain
        else { s.rot = frand(260, 310); s.cw = true; s.speed = 200 * kSoulK * frand(2, 5); s.stutter = frand(0, 0.12f); }
        if (g_opt.fast) {                                 // Fast Mode: setSharedVariables, discard and shuffle all quicker
            s.rate = 150 * frand(4, 6); s.backUp = 0.5f;
            s.speed = 200 * kSoulK * (kind == 0 ? frand(4, 6) : kind == 2 ? frand(8, 12) : frand(1, 1.5f));
        }
        return g;
    }   // pile: 1 draw, 2 discard (pops on landing), 3 the master deck (the band's deck icon)
    struct Dot { float x, y, life; };                                // CardTrailEffect
    std::vector<Dot> trail;
    struct PileP { int spr; float x, y, vx, vy, rot, av, scale, dur, life; u32 col; bool add, above; };   // around the pile buttons
    std::vector<PileP> drawGlow, discGlow;
    std::vector<Ghost> ghosts;
    const Card* playedPtr = nullptr;
    // Text and icon effects above creatures (PowerBuffEffect / PowerDebuffEffect, PowerExpireTextEffect,
    // BlockedWordEffect, HbBlockBrokenEffect, FlashPowerEffect), in frames.
    enum FxKind { FxBuff, FxDebuff, FxExpire, FxBlocked, FxBlockBreak, FxPowerFlash, FxTextAbove, FxMoveName, FxBlockedNum };
    struct Fx { FxKind kind; const Creature* who; int frame, dur; std::string text; int icon; float x, y, lift = 0, top = 0, push = -1; bool spiked = false; };
    // FlyingSpikeEffect (0.75 s, additive, renderBehind): THICK_3D_LINE at scale duration*2, alpha up over 0.25 s then
    // = duration. Power Buff / Debuff / Expire texts throw 20 of them. Screen coordinates; rot in degrees, libGDX's sense.
    struct Spike { float x, y, vx, vy, rot, d; u32 col; };
    std::vector<Spike> spikes;
    void addSpike(float gx, float gy, float rot, float vx, float vy, u32 col) {   // gx/gy: screen px; vx/vy: game px/s, y up
        spikes.push_back({gx, gy, vx * kGame, -vy * kGame, rot + frand(-5, 5), 0.75f, col});
    }
    void spikeBurst(const Fx& f) {
        if (g_opt.noFx) return;
        const float x = f.x, y = f.top;   // the effect's (x, y): hitbox centre-x, hitbox top
        if (f.kind == FxBuff) {           // PowerBuffEffect: two rows of vertical spikes, falling and rising
            const u32 g = C(127, 255, 0);
            for (int i = 0; i < 10; i++) addSpike(x - frand(-120, 120) * kGame, y - frand(90, 110) * kGame, -90, 0, frand(-200, -50), g);
            for (int i = 0; i < 10; i++) addSpike(x - frand(-120, 120) * kGame, y - frand(90, 110) * kGame, 90, 0, frand(50, 200), g);
        } else if (f.kind == FxDebuff) {  // PowerDebuffEffect: any angle, flung left and right
            const u32 r = C(255, 101, 99);
            for (int i = 0; i < 10; i++) addSpike(x - frand(0, 20) * kGame, y - frand(40, 160) * kGame, frand(0, 360), frand(50, 400), 0, r);
            for (int i = 0; i < 10; i++) addSpike(x + frand(0, 20) * kGame, y - frand(40, 160) * kGame, frand(0, 360), frand(-400, -50), 0, r);
        } else if (f.kind == FxExpire) {  // PowerExpireTextEffect (x already 64 px left), once under 80 % of its duration
            const u32 b = C(135, 206, 235);
            const float ex = x - 64 * kGame;
            for (int i = 0; i < 10; i++) addSpike(ex - frand(0, 20) * kGame + 70 * kGame, y - frand(80, 160) * kGame, 0, frand(50, 400), 0, b);
            for (int i = 0; i < 10; i++) addSpike(ex + frand(0, 20) * kGame, y - frand(80, 160) * kGame, 0, frand(-400, -50), 0, b);
        }
    }
    void tickSpikes() {
        const float dt = 1.0f / 60;
        for (Fx& f : fx) {
            if (f.spiked) continue;
            if (f.kind == FxBuff || f.kind == FxDebuff) { f.spiked = true; spikeBurst(f); }
            else if (f.kind == FxExpire && f.frame > f.dur / 5) { f.spiked = true; spikeBurst(f); }
        }
        for (size_t i = 0; i < spikes.size();) {
            Spike& k = spikes[i];
            k.x += k.vx * dt; k.y += k.vy * dt; k.d -= dt;
            if (k.d < 0) { spikes.erase(spikes.begin() + i); continue; }
            i++;
        }
    }
    void drawSpikes() {
        if (spikes.empty()) return;
        C2D_Image im = img(g_ghost, spr::ghost::spike);
        additive(true); soft(true);
        C2D_Flush(); C2D_SetTintMode(C2D_TintMult);   // the grey spike times its colour, as sb.setColor
        for (const Spike& k : spikes) {
            float sc = k.d * 2, a = k.d > 0.5f ? (0.75f - k.d) * 2 : k.d;
            C2D_ImageTint t; C2D_PlainImageTint(&t, (k.col & 0x00FFFFFF) | ((u32)(255 * std::max(0.0f, std::min(1.0f, a))) << 24), 1);
            C2D_DrawImageAtRotated(im, k.x, k.y, 0.55f, -k.rot * 3.14159265f / 180, &t, sc, sc);
        }
        C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
        soft(false); additive(false);
    }
    std::vector<Fx> fx;
    void addFx(FxKind k, const Creature* who, int dur, std::string text = {}, int icon = -1) {
        Anim& a = animOf(who);
        // Texts that start together (Vajra and Oddly Smooth Stone, a card applying two powers) share one place and
        // rise through each other, as PowerBuff/Debuff/ExpireTextEffect do: no stacking (it climbed into the top bar).
        const float lift = 0;
        // The texts (PowerBuff/Debuff/ExpireText, TextAboveCreature, MoveName) are placed once, at (hb.cX - animX, hb top):
        // the hitbox carries the lunge (animX) but not a hop (animY), and the effect never follows the creature after.
        // The others (BlockedWord, HbBlockBroken, FlashPower) start on the hitbox itself, lunge included.
        bool pinned = k == FxBuff || k == FxDebuff || k == FxExpire || k == FxTextAbove || k == FxMoveName;
        fx.push_back({k, who, 0, dur, std::move(text), icon, pinned ? baseX(who) : creatureX(who), creatureFloor(who) - a.top / 2, lift,
                      baseFloor(who) - a.top});
    }
    int displayGold = -1;   // TopPanel.updateGold counts toward the real gold
    // Bottom screen layout. The game's HUD keeps the piles in the bottom corners with the exhaust pile above the discard
    // pile, and the energy orb and End Turn beside the hand; on a screen a sixth as wide the hand needs all of it, so
    // the orb and End Turn move up to the top corners, level with each other, and the prompts sit between them.
    static constexpr float kDrawCX = 22, kDrawCY = 218, kDiscCX = 298, kDiscCY = 218;   // pile centres (40 px art)
    // Rows: the band (y 0-22: potions | incoming damage | deck, map, settings, on the game's top-bar art, where those
    // icons live in the game); the controls (orb | prompts | End Turn, on one centre line, y 56); the hand.
    static constexpr float kIconY = 0;                                                  // the band
    static constexpr float kOrbX = 36, kOrbY = 56;                                      // energy orb centre (64 px)
    static constexpr float kEndX = 226, kEndY = 35;                                     // End Turn, 90 x 43, centred on y 56
    static constexpr float kExhCX = 300, kExhCY = 182;                                  // exhaust count, above the discard pile
    static constexpr float kDrawX = kDrawCX - 8, kDrawY = kDrawCY - 11, kDiscX = kDiscCX - 8, kDiscY = kDiscCY - 11;   // flying cards (16 px)
    // Keyed by creature, not list index: a split inserts monsters in the middle of the list.
    std::vector<std::pair<const Creature*, Anim>> anims;
    int playedSpr = -1, playedLife = 0; const Card* playedCard = nullptr; int blink = 0;   // blink: frame counter
    // die() on the last monster: ExhaustCardEffect on the cards in limbo (the card being played burns where it is shown):
    // 1 s; CARD_EXHAUST, 90 ExhaustBlurEffects and 50 ExhaustEmberEffects; the card fades (2 a second) from 0.7 s left
    float playedBurn = -1;
    // the card in use stays shown (cardInUse / limbo) until its UseCardAction moves it: playedHeld; playedT counts the
    // frames since it came up (the rise in), playedUuid finds it in the events
    bool playedHeld = false; int playedT = 0, playedUuid = -1;
    // ExhaustCardEffect's particles, in screen pixels (bottom: the bottom screen's hand, else the top screen)
    struct BurnP { float x, y, vx, vy, sc, ts, rot, av, life, dur, k; int spr; u8 r, g, b; bool smoke, bottom; };
    std::vector<BurnP> burnPs;
    // ExhaustCardEffect at (sx, sy) screen px: CARD_EXHAUST, 90 ExhaustBlurEffects and 50 ExhaustEmberEffects; k: the
    // screen's px per game px
    // cardW: the card's width as drawn here, against the game's: the card in use at drawScale 1 (300 px), a hand card
    // at 0.75 (225), so the cloud covers the card as it does there
    void burnAt(float sx, float sy, bool bottom, float cardW) {
        sfx::playVar("CARD_EXHAUST", 0.2f);
        const float k = cardW / (bottom ? 225.0f : 300.0f);
        for (int i = 0; i < 90; i++) {                    // ExhaustBlurEffect: dark grey, swelling (swing), turning, rising
            BurnP q{}; q.smoke = true; q.bottom = bottom; q.k = k; const bool big = std::rand() & 1;
            q.spr = big ? spr::vfx_smoke_l : spr::vfx_smoke_s;
            q.dur = q.life = big ? frand(0.9f, 1.2f) : frand(0.6f, 1.4f); q.ts = big ? frand(0.5f, 1.3f) : frand(0.3f, 1);
            q.x = sx + frand(-150, 150) * k; q.y = sy - frand(-240, 150) * k; q.sc = 0.01f; q.rot = frand(0, 360);
            q.av = frand(-250, 250); q.vy = frand(1, 5) * 60;   // game px / s, up
            const float gr = frand(0.1f, 0.4f); q.r = q.g = (u8)(255 * gr); q.b = (u8)(255 * (gr + 0.05f));
            burnPs.push_back(q);
        }
        static const u8 kC[3][3] = {{255, 127, 80}, {255, 165, 0}, {255, 36, 0}};   // CORAL, ORANGE, SCARLET
        for (int i = 0; i < 50; i++) {                    // ExhaustEmberEffect: dust motes, thrown, swelling and turning
            BurnP q{}; q.bottom = bottom; q.k = k; q.spr = spr::vfx_dust1 + std::rand() % 6; const int c3 = std::rand() % 3;
            q.r = kC[c3][0]; q.g = kC[c3][1]; q.b = kC[c3][2];
            const float d = frand(0.6f, 1.4f); q.dur = q.life = d * d; q.ts = frand(0.4f, 0.8f);
            q.vx = frand(-150, 150); q.vy = frand(-100, 300); q.x = sx + frand(-170, 170) * k; q.y = sy - frand(-220, 150) * k;
            q.sc = 0.01f; q.av = frand(-700, 700); burnPs.push_back(q);
        }
    }
    void showPlayed(int uuid, const char* id) {   // the card in use: the real card (its numbers), else the pool's
        playedCard = nullptr;
        for (auto* g : {&c->limbo, &c->hand, &c->drawPile, &c->discardPile, &c->exhaustPile})
            for (Card* k : *g) if ((int)k->uuid == uuid) playedCard = k;
        if (!playedCard) for (auto& pc : c->cardPool) if ((int)pc->uuid == uuid || (id && pc->def->id == id)) { playedCard = pc.get(); break; }
        playedUuid = uuid; playedHeld = playedCard != nullptr; playedT = 0; playedBurn = -1;
    }
    void tickBurn() {
        const float dt = 1.0f / 60;
        for (size_t i = 0; i < burnPs.size();) {
            BurnP& p = burnPs[i];
            if (p.smoke) { p.x += frand(-2, 2) * p.k; p.y -= (frand(-2, 2) + p.vy * dt) * p.k; }
            else { p.x += p.vx * dt * p.k; p.y -= p.vy * dt * p.k; }
            p.rot += p.av * dt; p.sc = ease::lerp(0.01f, p.ts, ease::swing(1 - p.life / p.dur));
            if ((p.life -= dt) < 0) burnPs.erase(burnPs.begin() + i); else i++;
        }
    }
    void drawBurn(bool bottom, float z) {
        for (size_t i = 0; i < burnPs.size(); i++) {
            const BurnP& p = burnPs[i];
            if (p.bottom != bottom) continue;
            const float a = p.smoke ? (p.life < 0.33f ? p.life * 3 : 1) : (p.life < 0.5f ? p.life * 2 : 1);
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(p.r, p.g, p.b, (u8)(255 * std::max(0.0f, std::min(1.0f, a)))), 1);
            const float sc = p.smoke ? p.sc * p.k / kGame : p.sc * p.k;   // the blurs are packed at the top screen's scale
            drawCentred(img(g_sheet, p.spr), p.x, p.y, z + i * 0.000001f, -p.rot * 3.14159265f / 180, &t, sc, sc);
            if (!p.smoke) {   // ExhaustEmberEffect.render: again, additive (770, 1), at a third of the alpha: the glow
                C2D_ImageTint g; C2D_PlainImageTint(&g, C(p.r, p.g, p.b, (u8)(255 / 3.0f * std::max(0.0f, std::min(1.0f, a)))), 1);
                additive(true);
                drawCentred(img(g_sheet, p.spr), p.x, p.y, z + i * 0.000001f + 0.0000005f, -p.rot * 3.14159265f / 180, &g, sc, sc);
                additive(false);
            }
        }
    }
    Anim& animOf(const Creature* cr) {
        for (auto& a : anims) if (a.first == cr) return a.second;
        anims.push_back({cr, Anim()}); return anims.back().second;
    }
    static bool gone(const Creature* cr) { return !cr->isPlayer && (cr->isDying || static_cast<const Monster*>(cr)->isEscaping); }
    bool ready() const { return idle && wait == 0; }
    bool deathsDone() const {   // updateDeathAnimation / updateEscapeAnimation: endBattle only once the last one is gone
        for (auto& p : anims) { const Anim& a = p.second; if (a.deathT > 0 || (a.escT >= 0 && a.escT < 3)) return false; }
        return true;
    }

    // The original places monsters at drawX = 0.75 * 1920 + offsetX, drawY = floor + offsetY; the top screen shows the
    // same 1920-wide field at 400/1920.
    static constexpr float kFieldScale = 400.0f / 1920.0f;
    const Anim* findAnim(const Creature* cr) const {
        for (auto& a : anims) if (a.first == cr) return &a.second;
        return nullptr;
    }
    float baseX(const Creature* cr) const {
        // The Ending's elites stand on either side of the player, who starts mid-screen (SurroundedPower: drawX WIDTH / 2)
        if (c->surroundedFight) return cr == &c->player ? 200 : (float)gx(cr->id == "SpireShield" ? 440 : 1510);
        if (cr == &c->player) return 74;
        return (1440.0f + static_cast<const Monster*>(cr)->posX) * kFieldScale;
    }
    float creatureX(const Creature* cr) const {
        const Anim* a = findAnim(cr); return baseX(cr) + (a ? a->animX * kFieldScale : 0);
    }
    float baseFloor(const Creature* cr) const {   // the hitbox's floor: no hop (animY)
        if (cr == &c->player) return 180;
        return 180 - static_cast<const Monster*>(cr)->posY * kFieldScale;
    }
    float creatureFloor(const Creature* cr) const {
        const Anim* a = findAnim(cr); float up = a ? a->animY * kFieldScale : 0;
        if (cr == &c->player) return 180 - up;
        return 180 - static_cast<const Monster*>(cr)->posY * kFieldScale - up;
    }
    // HP bars as wide as the closest neighbour allows (Lots of Slimes and Gremlin Gang stand ~33 px apart).
    void barGeom(const Creature* cr, float& bx, float& by, float& bw) const {
        bw = cr == &c->player ? 66 : barWidth(cr) - 14; bx = creatureX(cr) - bw / 2; by = 184 - barLift(cr) - (findAnim(cr) ? findAnim(cr)->animY * kFieldScale : 0);
    }
    // The bars share a row under the feet; those of what floats over the others stand under it, as in the game (at the hitbox's
    // foot: hb_y -50 for a Snake Dagger, 0 for a Bronze Orb).
    float barLift(const Creature* cr) const {
        const float foot = cr->id == "Dagger" ? -50 : cr->id == "BronzeOrb" ? 0 : -1e9f;
        return foot < -1e8f ? 0 : std::max(0.0f, (static_cast<const Monster*>(cr)->posY + foot) * kFieldScale);
    }
    float barWidth(const Creature* cr) const {
        if (cr->id == "Dagger" || cr->id == "Reptomancer") return cr->id == "Dagger" ? 42 : 56;   // their hitboxes': side by side they just fit
        float gap = 1e9f;
        for (size_t i = 0; i < c->monsters.size(); i++) for (size_t j = i + 1; j < c->monsters.size(); j++) {
            if (gone(c->monsters[i].get()) || gone(c->monsters[j].get())) continue;
            float d = baseX(c->monsters[i].get()) - baseX(c->monsters[j].get()); if (d < 0) d = -d; if (d < gap) gap = d; }
        float w = gap - 4; return w > 70 ? 70 : w < 28 ? 28 : w;
    }
    bool crowded(const Creature* cr) const { return barWidth(cr) < 50; }
    // The skeleton (romfs/spine/<name>) and looping animation the game plays for each creature.
    const char* skeletonOf(const Creature* cr, const char*& anim, float* scale = nullptr) const {
        static const struct { const char* id; const char* skel; const char* anim; float k = 1; } kSkel[] = {
            {"Cultist", "cultist", "waving"}, {"JawWorm", "jawWorm", "idle"}, {"FuzzyLouseNormal", "louseRed", "idle"},
            {"FuzzyLouseDefensive", "louseGreen", "idle"}, {"SpikeSlime_S", "slimeAltS", "idle"}, {"AcidSlime_S", "slimeS", "idle"},
            {"SpikeSlime_M", "slimeAltM", "idle"}, {"AcidSlime_M", "slimeM", "idle"}, {"SpikeSlime_L", "slimeAltL", "idle"},
            {"AcidSlime_L", "slimeL", "Idle"}, {"SlaverBlue", "blueSlaver", "idle"}, {"SlaverRed", "redSlaver", "idle"},
            {"Looter", "looter", "idle"}, {"FungiBeast", "fungi", "Idle"}, {"GremlinWarrior", "angryGremlin", "idle"},
            {"GremlinThief", "thiefGremlin", "animation"}, {"GremlinFat", "fatGremlin", "animation"},
            {"GremlinTsundere", "femaleGremlin", "idle"}, {"GremlinWizard", "wizardGremlin", "animation"},
            {"GremlinNob", "nobGremlin", "animation"}, {"Lagavulin", "lagavulin", "Idle_1"}, {"Sentry", "sentry", "idle"},
            {"SlimeBoss", "slimeBoss", "idle"}, {"TheGuardian", "guardian", "idle", 0.5f},
            {"SphericGuardian", "sphere", "Idle"}, {"Chosen", "chosen", "Idle"}, {"Shelled Parasite", "shellMonster", "Idle"},
            {"Byrd", "byrdFlying", "idle_flap"}, {"Mugger", "looterAlt", "idle"}, {"SnakePlant", "snakePlant", "Idle"},
            {"Snecko", "reptile", "Idle"}, {"Centurion", "tank", "Idle"}, {"Healer", "healer", "Idle"},
            {"GremlinLeader", "gremlinleader", "Idle"}, {"SlaverBoss", "slaverMaster", "idle"}, {"BookOfStabbing", "stabBook", "Idle"},
            {"Champ", "champ", "Idle"}, {"BronzeAutomaton", "automaton", "idle"}, {"TheCollector", "collector", "idle"},
            {"TorchHead", "torchHead", "idle"}, {"BanditBear", "bear", "Idle"}, {"BanditLeader", "romeo", "Idle"},
            {"BanditChild", "pointy", "Idle"}, {"Darkling", "darkling", "Idle"}, {"Orb Walker", "orbWalker", "Idle"},
            {"Repulsor", "repulser", "idle"}, {"Spiker", "spiker", "idle"}, {"Exploder", "exploder", "idle"},
            {"Serpent", "spireGrowth", "Idle"}, {"Transient", "transient", "Idle"}, {"Maw", "maw", "idle"},
            {"WrithingMass", "spaghetti", "Idle"}, {"GiantHead", "head", "idle_open"}, {"Nemesis", "nemesis", "Idle"},
            {"Reptomancer", "mage", "Idle"}, {"Dagger", "mage_dagger", "Idle"}, {"TimeEater", "timeEater", "Idle"},
            {"Donu", "donu", "Idle"}, {"Deca", "deca", "Idle"}, {"AwakenedOne", "awakenedOne", "Idle_1"},
            {"SpireShield", "shield", "Idle"}, {"SpireSpear", "spear", "Idle"}, {"CorruptHeart", "heart", "idle"}};
        if (cr == &c->player) { anim = "Idle"; return chr().skeleton; }
        for (auto& k : kSkel) if (cr->id == k.id) {
            anim = k.anim; if (scale) *scale = k.k;
            if (cr->id == "TheGuardian" && !static_cast<const TheGuardian*>(cr)->isOpen) anim = "defensive";
            if (cr->id == "Lagavulin" && static_cast<const Lagavulin*>(cr)->isOut) anim = "Idle_2";        // awake
            if (cr->id == "SlaverRed" && static_cast<const SlaverRed*>(cr)->usedEntangle) anim = "idleNoNet";
            if (cr->id == "Byrd" && !static_cast<const Byrd*>(cr)->isFlying) { anim = "idle"; return "byrdGrounded"; }   // grounded.json
            return k.skel;
        }
        anim = "idle"; return "jawWorm";
    }
    // Loads the creature's skeleton on first use and measures its idle pose.
    Anim& skeletonFor(const Creature* cr) {
        Anim& a = animOf(cr);
        if (a.sk) return a;
        if (cr->id == "Hexaghost") {                  // no skeleton: hb 450 x 450 at (20, 0) from its feet
            a.left = (225 - 20) * kGame; a.right = (225 + 20) * kGame; a.top = 450 * kGame;
            return a;
        }
        if (cr->id == "BronzeOrb") {                  // an image (automaton/orb.png): hb 160 x 160 from its feet
            a.left = a.right = 80 * kGame; a.top = 160 * kGame;
            return a;
        }
        const char* an; const char* name = skeletonOf(cr, an, &a.k);
        a.asset = gfx::spineAsset(name);
        if (!a.asset) return a;
        a.sk = std::make_shared<spine::Skeleton>(a.asset->data);
        const spine::Animation* anim = a.asset->data.findAnimation(an);
        a.sk->pose(anim, 0);
        float x0, y0, x1, y1; a.sk->bounds(x0, y0, x1, y1);
        const float ks = kSpineScale * a.k;
        a.left = -x0 * ks; a.right = x1 * ks; a.top = y1 * ks;
        {   // Writhing Mass: its skeleton's outline reaches ~190 game px above the body (the intent floated there), so the
            // constructor's hitbox (hb_x 5, hb_y -26, 450 x 310 from the feet). Every other skeleton's top is within ~60 of
            // its hitbox's (checked against all the ported monsters), a little lower, which keeps intents near the body.
            if (cr->id == "WrithingMass") { a.left = (225 - 5) * kSpineScale; a.right = (225 + 5) * kSpineScale; a.top = 284 * kSpineScale; a.fixedHb = true; }
        }
        a.sk->setToSetupPose();
        // What the creature's constructor sets up: crossfade times, the idle's speed, and a random start in the idle
        // (setTime(endTime * random), visual only).
        a.sd = std::make_shared<spine::AnimationStateData>(a.asset->data);
        a.st = std::make_shared<spine::AnimationState>(*a.sd);
        float ts = 1;
        if (cr == &c->player) {
            a.sd->setMix("Hit", "Idle", 0.1f); ts = c->cls == PlayerClass::Watcher ? 0.7f : 0.6f;
            if (c->cls == PlayerClass::Watcher && (a.eyeAsset = gfx::spineAsset("watcherEye"))) {   // loadEyeAnimation
                a.eyeBone = a.asset->data.findBone("eye_anchor");
                a.eyeSk = std::make_shared<spine::Skeleton>(a.eyeAsset->data); a.eyeSk->setToSetupPose();
                a.eyeSd = std::make_shared<spine::AnimationStateData>(a.eyeAsset->data); a.eyeSd->defaultMix = 0.2f;
                a.eyeSt = std::make_shared<spine::AnimationState>(*a.eyeSd);
                static const char* kEye[4] = {"None", "Wrath", "Calm", "Divinity"};
                a.eyeSt->setAnimation(kEye[(int)c->stance], true);
            }
        }
        else if (cr->id == "Lagavulin") { a.sd->setMix("Attack", "Idle_2", 0.25f); a.sd->setMix("Hit", "Idle_2", 0.25f); a.sd->setMix("Idle_1", "Idle_2", 0.5f); }
        else if (cr->id == "Sentry") { a.sd->setMix("idle", "attack", 0.1f); a.sd->setMix("idle", "spaz1", 0.1f); a.sd->setMix("idle", "hit", 0.1f); ts = 2; }
        else if (cr->id == "TheGuardian") { a.sd->setMix("idle", "transition", 0.1f); a.sd->setMix("defensive", "idle", 0.2f); }
        else if (cr->id == "SphericGuardian") { a.sd->setMix("Hit", "Idle", 0.2f); a.sd->setMix("Idle", "Attack", 0.1f); }
        else if (cr->id == "Chosen") { a.sd->setMix("Hit", "Idle", 0.2f); a.sd->setMix("Attack", "Idle", 0.2f); }
        else if (cr->id == "Shelled Parasite") a.sd->setMix("Hit", "Idle", 0.2f);
        else if (cr->id == "SnakePlant" || cr->id == "Snecko") { a.sd->setMix("Hit", "Idle", 0.1f); ts = 0.8f; }
        else if (cr->id == "Centurion" || cr->id == "Healer") { a.sd->setMix("Hit", "Idle", 0.2f); ts = 0.8f; }
        else if (cr->id == "GremlinLeader") { a.sd->setMix("Hit", "Idle", 0.1f); ts = 0.8f; }
        else if (cr->id == "BookOfStabbing") { a.sd->setMix("Hit", "Idle", 0.2f); ts = 0.8f; }
        else if (cr->id == "Champ") ts = 0.8f;
        else if (cr->id == "BanditBear" || cr->id == "BanditChild") a.sd->setMix("Hit", "Idle", 0.2f);
        else if (cr->id == "BanditLeader") { a.sd->setMix("Hit", "Idle", 0.2f); ts = 0.8f; }
        else if (cr->id == "FungiBeast") ts = 0.7f + 0.3f * (float)(std::rand() % 1000) / 1000.0f;
        else if (cr->id == "GiantHead") ts = 0.5f;
        else if (cr->id == "TimeEater") { a.sd->setMix("Hit", "Idle", 0.1f); ts = 0.8f; }
        else if (cr->id == "Donu" || cr->id == "Deca") { a.sd->setMix("Hit", "Idle", 0.1f); a.sd->setMix("Attack_2", "Idle", 0.1f); }
        else if (cr->id == "AwakenedOne") {
            a.sd->setMix("Hit", "Idle_1", 0.3f); a.sd->setMix("Hit", "Idle_2", 0.2f); a.sd->setMix("Attack_1", "Idle_1", 0.2f);
            a.sd->setMix("Attack_2", "Idle_2", 0.2f); a.sd->setMix("Idle_1", "Idle_2", 1.0f);
        }
        else if (cr->id == "Nemesis") { a.sd->setMix("Hit", "Idle", 0.1f); ts = 0.8f; }
        else if (cr->id == "SpireShield") a.sd->setMix("Hit", "Idle", 0.1f);
        else if (cr->id == "SpireSpear") { a.sd->setMix("Hit", "Idle", 0.1f); ts = 0.7f; }
        else if (cr->id == "CorruptHeart") ts = 1.5f;
        else if (cr->id == "Reptomancer") {
            a.sd->setMix("Idle", "Sumon", 0.1f); a.sd->setMix("Sumon", "Idle", 0.1f); a.sd->setMix("Hurt", "Idle", 0.1f);
            a.sd->setMix("Idle", "Hurt", 0.1f); a.sd->setMix("Attack", "Idle", 0.1f);
        }
        else if (cr->id == "Dagger") { a.sd->setMix("Hurt", "Idle", 0.1f); a.sd->setMix("Idle", "Hurt", 0.1f); }
        if (spine::TrackEntry* e = a.st->setAnimation(an, true)) { e->time = e->endTime * (float)(std::rand() % 1000) / 1000.0f; e->timeScale = ts; }
        return a;
    }
    const char* encounter = "";

    // BronzeOrb: its image on its feet, bobbing 6 px on cos(ms / 6) (the second orb the other way)
    void drawOrb(const Creature* cr, float x, float floor, float alpha, float z) {
        C2D_Image im = img(g_ftue, spr::ftue::orb);
        const float deg = (float)((osGetTime() / 6) % 360) * 3.14159265f / 180.0f;
        const float bob = std::cos(deg) * 6 * kGame * (static_cast<const BronzeOrb*>(cr)->count % 2 == 0 ? 1 : -1);
        C2D_ImageTint t; C2D_AlphaImageTint(&t, alpha);
        C2D_DrawImageAt(im, x - im.subtex->width / 2.0f, floor - bob - im.subtex->height, z, &t, 1, 1);
    }
    // ---- The Defect's orbs: AbstractOrb.setSlot / updateAnimation and each kind's render (orbs/*.java) ----
    // A display entry per orb, keyed by its uid (an empty slot by its index), so an evoke slides the rest along as the
    // original's orbs lerp to their new slots (orbLerpSnap, 6/s). Every new orb (empties too) comes in over 0.5 s:
    // alpha pow2In, scale swingIn. BobEffect(3, 3). The art is packed at twice the top screen's scale.
    struct OrbV { float x = 0, y = 0, chan = 0.5f, angle = 0, bob = 0, vfxT = 1, fontScale = 0.7f; bool f1 = false, f2 = false, seen = false; };
    std::map<uint32_t, OrbV> orbV;
    // OrbFlareEffect (0.5 s), the activate effects (evoke) and the passive ones (ambient): one particle list
    enum OrbFxKind : uint8_t { OF_Flare, OF_LActivate, OF_LPassive, OF_Shine, OF_Dark, OF_Spark, OF_Burst, OF_FrostShard, OF_DarkBurst };
    struct OrbFx { OrbFxKind k; uint32_t key; float x, y, t, dur, sc, rot, vx, vy, vr; u32 col, col2; int frame; bool behind = true, flipX = false, flipY = false; float a0 = 1, sx = 0, sy = 0; };   // sx, sy: where a spark or shard ends up
    std::vector<OrbFx> orbFx;
    static uint32_t orbKey(const Orb& o, int slot) { return o.uid ? o.uid : 0x80000000u | (uint32_t)slot; }
    // AbstractOrb.setSlot: on an arc over the player's hitbox centre (hb_h / 2, each class's own), slot 0 at the right
    void orbSlotPos(int slot, int maxOrbs, float& x, float& y) const {
        static const float kHbH[4] = {290, 240, 244, 270};   // initializeClass's hb_h
        const float px = creatureX(&c->player), floor = creatureFloor(&c->player), hb = kHbH[(int)c->cls] / 2;
        float dist = 160.0f + maxOrbs * 10.0f, ang = 100.0f + maxOrbs * 12.0f;
        const float off = ang / 2;
        ang = maxOrbs > 1 ? ang * slot / (maxOrbs - 1.0f) + 90 - off : 90;
        if (maxOrbs == 1) dist = 160;
        const float r = ang * 3.14159265f / 180;
        x = px + dist * std::cos(r) * kGame; y = floor - (dist * std::sin(r) + hb) * kGame;
    }
    // the card held over the field shows the orbs' evoke values (showEvokeValue / showEvokeOrbCount)
    int evokePreviewCount() const {
        const Card* k = aimCard;
        if (!k && dragging && touchCard >= 0 && touchCard < (int)c->hand.size()) k = c->hand[touchCard];
        if (!k && selected >= 0 && selected < (int)c->hand.size()) k = c->hand[selected];
        if (!k) return -1;
        static const struct { const char* id; int n; } kShow[] = {{"Zap", 1}, {"Dualcast", 0}, {"Ball Lightning", 1}, {"Cold Snap", 1}, {"Coolheaded", 1},
                                                                 {"Chaos", 1}, {"Chill", 3}, {"Darkness", 1}, {"Doom and Gloom", 1}, {"Glacier", 2}, {"Multi-Cast", 0}, {"Rainbow", 3}, {"Tempest", 3}};
        for (auto& e : kShow) if (!std::strcmp(k->def->id, e.id)) {
            if (e.n == 0) return 99;
            int empty = 0; for (const Orb& o : c->orbs) if (o.type == OrbType::Empty) empty++;
            return std::max(0, e.n + (k->upgraded && !std::strcmp(e.id, "Chaos")) - empty);
        }
        return -1;
    }
    static u32 plasmaCol() { const int r = std::rand() % 3; return r == 0 ? C(255, 246, 170) : r == 1 ? C(0, 255, 255) : C(250, 128, 114); }   // LIGHT_YELLOW, CYAN, SALMON
    void tickOrbs() {
        if (!c) { orbV.clear(); orbFx.clear(); return; }
        const float dt = 1.0f / 60;
        std::set<uint32_t> live;
        int preview = evokePreviewCount(), shown = 0;
        for (int i = 0; i < (int)c->orbs.size(); i++) {
            const Orb& o = c->orbs[i]; const uint32_t key = orbKey(o, i); live.insert(key);
            OrbV& v = orbV[key];
            float tx, ty; orbSlotPos(i, c->maxOrbs, tx, ty);
            if (!v.seen) {
                v.seen = true; v.x = tx; v.y = ty; v.bob = frand(0, 359);
                v.angle = (o.type == OrbType::Lightning || o.type == OrbType::Plasma) ? frand(0, 360) : 0;
                v.f1 = std::rand() & 1; v.f2 = std::rand() & 1;
                v.vfxT = o.type == OrbType::Dark ? 0.5f : 1.0f;
            }
            v.x += (tx - v.x) * dt * 6; v.y += (ty - v.y) * dt * 6;        // orbLerpSnap
            if (std::fabs(tx - v.x) < 0.2f) v.x = tx;
            if (std::fabs(ty - v.y) < 0.2f) v.y = ty;
            v.bob += dt * 3;
            v.chan = std::max(0.0f, v.chan - dt);
            const bool show = o.type != OrbType::Empty && preview >= 0 && (preview == 99 || shown < preview);
            if (o.type != OrbType::Empty && preview >= 0) shown++;
            if (show) v.fontScale = 1.5f;                                   // showEvokeValue
            else v.fontScale = std::fabs(v.fontScale - 0.7f) < 0.01f ? 0.7f : v.fontScale + (0.7f - v.fontScale) * dt * 8;   // scaleLerpSnap
            const float spin[] = {10, 180, 180, 120, 45};                   // Empty, Lightning, Frost, Dark, Plasma (deg/s)
            v.angle += dt * spin[(int)o.type];
            // the passive effects (updateAnimation's vfxTimer)
            v.vfxT -= dt;
            const float ox = v.x, oy = v.y;
            if (v.vfxT < 0) switch (o.type) {
                case OrbType::Lightning:                                    // LightningOrbPassiveEffect, one or two
                    for (int n = 0, m = 1 + coin(); n < m; n++) {
                        const float rot = frand(0, 360);
                        orbFx.push_back({OF_LPassive, key, ox, oy, 0, frand(0.03f, 0.06f), frand(0.6f, 1.0f), rot, 0, 0, 0, C(255, 246, 170), 0, 0, rot < 120 || coin(), coin(), coin()});
                    }
                    v.vfxT = frand(0.15f, 0.8f); break;
                case OrbType::Frost:                                        // FrostOrbPassiveEffect: ROOM_SHINE_1 motes, those right of the middle behind
                    for (int n = 0, m = 1 + coin(); n < m; n++) {
                        const float off = frand(-34, 34);
                        orbFx.push_back({OF_Shine, key, ox + off * kGame, oy - frand(-28, 20) * kGame, 0, frand(0.4f, 0.8f), frand(0.5f, 1.2f), 0, 0, -frand(2, 20) * kGame, 0, C((u8)frand(153, 230), 255, 255), 0, 0, off > 0, false, false, frand(0.5f, 1)});
                    }
                    v.vfxT = frand(0.15f, 0.8f); break;
                case OrbType::Dark:                                         // DarkOrbPassiveEffect: d1-3 over the orb, 2 s, shrinking into it (swingOut)
                    orbFx.push_back({OF_Dark, key, ox, oy, 0, 2.0f, frand(1.2f, 1.8f), frand(0, 360), 0, 0, frand(100, 360), C((u8)frand(0, 255), 77, (u8)frand(178, 255)), 0, std::rand() % 3, false});
                    v.vfxT = 0.25f; break;
                case OrbType::Plasma:                                       // PlasmaOrbPassiveEffect: a GLOW_SPARK_2 drawn in over 1 s
                    orbFx.push_back({OF_Spark, key, ox + frand(-30, 30) * kGame, oy + frand(-30, 30) * kGame, 0, 1, frand(0.3f, 1.2f), 0, 0, 0, 0, plasmaCol(), 0, 0, true, false, false, 1, ox, oy});
                    v.vfxT = frand(0.1f, 0.4f); break;
                default: v.vfxT = 1; break;
            }
        }
        for (auto it = orbV.begin(); it != orbV.end();) it = live.count(it->first) ? std::next(it) : orbV.erase(it);
        for (size_t i = 0; i < orbFx.size();) {
            OrbFx& f = orbFx[i]; f.t += dt;
            if (f.k == OF_LPassive && f.t >= f.dur) { f.t = 0; if (++f.frame > 4) { orbFx.erase(orbFx.begin() + i); continue; } }
            if (f.k == OF_LActivate && f.t >= f.dur) { f.t = 0; if (++f.frame > 5) { orbFx.erase(orbFx.begin() + i); continue; } }
            if (f.k != OF_LPassive && f.k != OF_LActivate && f.t >= f.dur) { orbFx.erase(orbFx.begin() + i); continue; }
            f.x += f.vx * dt; f.y += f.vy * dt; f.rot += f.vr * dt; i++;
        }
    }
    // OrbFlareEffect on the orb in `slot`; the activate effects for triggerEvokeAnimation
    void orbFlare(int slot) {
        if (slot < 0 || slot >= (int)c->orbs.size()) return;
        const Orb& o = c->orbs[slot]; auto it = orbV.find(orbKey(o, slot)); if (it == orbV.end()) return;
        u32 a, b;   // color, color2
        switch (o.type) {
            case OrbType::Dark: a = C(238, 130, 238); b = C(0, 0, 0); break;          // VIOLET, BLACK
            case OrbType::Frost: a = C(135, 206, 235); b = C(191, 191, 191); break;   // BLUE_TEXT_COLOR, LIGHT_GRAY
            case OrbType::Plasma: a = C(255, 127, 80); b = C(0, 255, 255); break;     // CORAL, CYAN
            default: a = C(127, 255, 0); b = C(255, 255, 255); break;                  // CHARTREUSE, WHITE
        }
        orbFx.push_back({OF_Flare, orbKey(o, slot), it->second.x, it->second.y, 0, 0.5f, 2, 0, 0, 0, 0, a, b, 0});
    }
    void orbActivate(int slot) {
        if (slot < 0 || slot >= (int)c->orbs.size()) return;
        const Orb& o = c->orbs[slot]; auto it = orbV.find(orbKey(o, slot)); if (it == orbV.end()) return;
        const float x = it->second.x, y = it->second.y;
        switch (o.type) {
            case OrbType::Lightning:   // LightningOrbActivateEffect: l_orb1-6, 0.03 s a frame, at 2x, alpha -2 / s
                orbFx.push_back({OF_LActivate, 0, x, y, 0, 0.03f, 2, 0, 0, 0, 0, C(255, 246, 170), 0, 0, false}); break;
            case OrbType::Frost:       // FrostOrbActivateParticle x 3: the shards at 2x easing apart (swingIn) and fading, 0.3 s
                for (int i = 0; i < 3; i++) {
                    const float r0 = frand(-5, 5), rot = i == 0 ? frand(-5, 5) : i == 1 ? r0 + frand(-30, 30) : r0 - frand(-30, 30);
                    orbFx.push_back({OF_FrostShard, 0, x, y, 0, 0.3f, 2, rot, 0, 0, 0, C(128, 242, 255), 0, i, false, false, false, 0.9f,
                                     x + (i == 0 ? 0 : i == 1 ? -10 : 10) * kGame, y - (i == 0 ? 5 : -5) * kGame});
                }
                break;
            case OrbType::Dark:        // DarkOrbActivateParticle x 4: darkEvoke2 flattening out to 5x its width, 0.25 s
                for (int i = 0; i < 4; i++)
                    orbFx.push_back({OF_DarkBurst, 0, x, y, 0, 0.25f, 1, frand(-8, 8), 0, 0, frand(-100, 100), C((u8)frand(128, 255), (u8)frand(153, 255), 255), 0, 0, true, coin(), coin()});
                break;
            case OrbType::Plasma:      // PlasmaOrbActivateParticle x 12: sparks out along the orb's height, 0.5 s (swing)
                for (int i = 0; i < 12; i++)
                    orbFx.push_back({OF_Burst, 0, x, y, 0, 0.5f, frand(0.6f, 1.8f), 0, 0, 0, 0, plasmaCol(), 0, 0, true, false, false, 1, x + frand(-100, 100) * kGame, y + frand(-30, 30) * kGame});
                break;
            default: break;
        }
    }
    void drawOrbImg(int spr, float x, float y, float z, float sx, float sy, float deg, u32 col, float alpha, bool add, bool flipX = false, bool flipY = false) {
        if (alpha <= 0.004f) return;
        C2D_Image im = img(g_orbs, spr);
        // sb.setColor: white and cream keep the art's colours; the effects' colours tint it
        const bool plain = (col & 0x00FFFFFF) == 0x00FFFFFF || col == kCream;
        C2D_ImageTint t; C2D_PlainImageTint(&t, (col & 0x00FFFFFF) | ((u32)(alpha * 255) << 24), plain ? 0 : 1);   // (the effects' art is white, d1-3 apart: MultTint)
        if (add) additive(true);
        drawCentred(im, x, y, z, -deg * 3.14159265f / 180, &t, 0.5f * sx * (flipX ? -1 : 1), 0.5f * sy * (flipY ? -1 : 1));
        if (add) additive(false);
    }
    // The effects, each with its renderBehind: under or over the orbs
    void drawOrbFx(bool behind) {
        bool dark = false;
        for (auto& f : orbFx) {
            if (f.behind != behind) continue;
            const float u = f.t / f.dur, d = 1 - u, z = behind ? 0.549f : 0.566f;   // d: the effect's duration, 1 -> 0
            switch (f.k) {
                case OF_Flare: {                              // OrbFlareEffect: follows its orb
                    const float sy = ease::lerp(2.2f, 0.8f, ease::elasticIn(d)), sx = ease::lerp(2.1f, 1.9f, ease::elasticIn(d)), a = ease::lerp(0, 0.6f, ease::pow2Out(d));
                    auto it = orbV.find(f.key); const float x = it != orbV.end() ? it->second.x : f.x, y = it != orbV.end() ? it->second.y : f.y;
                    drawOrbImg(spr::orbs::flareInner, x, y, 0.547f, sx * 1.1f, sy, frand(-1, 1), f.col2, a, false);
                    for (int i = 0; i < 2; i++) drawOrbImg(spr::orbs::flareOuter, x, y, 0.548f, sx, sy, frand(-2, 2), f.col, a, true);
                    drawOrbImg(spr::orbs::flareInner, x, y, 0.549f, sx * 1.1f, sy, frand(-1, 1), f.col2, a, false);
                    break; }
                case OF_LPassive: drawOrbImg(spr::orbs::lpassive1 + f.frame, f.x, f.y, z, f.sc, f.sc, f.rot, f.col, 1, true, f.flipX, f.flipY); break;
                case OF_LActivate: drawOrbImg(spr::orbs::lorb1 + f.frame, f.x, f.y, z, f.sc, f.sc, 0, f.col, std::max(0.0f, 1 - 2 * (f.frame * f.dur + f.t)), true); break;
                case OF_Shine: drawOrbImg(spr::orbs::shine1, f.x, f.y, z, f.sc * frand(0.75f, 1.25f), f.sc * frand(0.75f, 1.25f), 0, f.col, d < 0.5f ? f.a0 * ease::exp5In(d * 2) : f.a0, true); break;
                case OF_Spark: {                              // in to the orb
                    const float e = ease::swingOut(d);
                    drawOrbImg(spr::orbs::glowSpark2, ease::lerp(f.sx, f.x, e), ease::lerp(f.sy, f.y, e), z, f.sc * frand(0.7f, 1.4f), f.sc * frand(0.7f, 1.4f), 0, f.col, std::min(1.0f, d * 2), true); break; }
                case OF_Burst: {                              // out from it: swing(duration), which starts at 0.5
                    const float e = ease::swing(d * 0.5f);
                    drawOrbImg(spr::orbs::glowSpark2, ease::lerp(f.sx, f.x, e), ease::lerp(f.sy, f.y, e), z, f.sc * frand(0.7f, 1.4f), f.sc * frand(0.7f, 1.4f), 0, f.col, std::min(1.0f, d * 2), true); break; }
                case OF_FrostShard: {
                    const float e = ease::swingIn(d), sc = ease::lerp(2.4f, 2, ease::fade(d));
                    drawOrbImg(spr::orbs::f1 + f.frame, ease::lerp(f.sx, f.x, e), ease::lerp(f.sy, f.y, e), z, sc, sc, f.rot * (1 - e), f.col, ease::lerp(0.2f, 0.9f, ease::pow2Out(d)), true); break; }
                case OF_DarkBurst: drawOrbImg(spr::orbs::darkEvoke2, f.x, f.y, z, ease::lerp(5, 1, ease::pow4Out(d)), ease::lerp(0.2f, 2, ease::bounceOut(d)), f.rot, f.col, ease::lerp(0.01f, 0.5f, ease::pow5Out(d)), true, f.flipX, f.flipY); break;
                case OF_Dark: dark = true; break;
            }
        }
        if (dark) {                                          // d1-3 are shaded: the art times the colour
            MultTint mt; additive(true);
            for (auto& f : orbFx) if (f.k == OF_Dark && f.behind == behind) {
                const float d = 2 - f.t, sc = ease::lerp(0.01f, f.sc, ease::swingOut(d / 2)), a = d > 1 ? 1 - ease::fade(d - 1) : ease::fade(std::max(0.0f, d));
                if (sc <= 0) continue;
                C2D_ImageTint t; C2D_PlainImageTint(&t, (f.col & 0x00FFFFFF) | ((u32)(a * 255) << 24), 1);
                C2D_DrawImageAtRotated(img(g_orbs, spr::orbs::d1 + f.frame), f.x, f.y, 0.566f, -f.rot * 3.14159265f / 180, &t, 0.5f * sc, 0.5f * sc);
            }
            additive(false);
        }
    }
    void drawOrbs(bool behind) {
        if (!c || c->orbs.empty() || !g_orbs) return;
        if (behind) { drawOrbFx(true); return; }
        int preview = evokePreviewCount(), shown = 0;
        for (int i = 0; i < (int)c->orbs.size(); i++) {
            const Orb& o = c->orbs[i]; auto it = orbV.find(orbKey(o, i)); if (it == orbV.end()) continue;
            const OrbV& v = it->second;
            const float t = v.chan / 0.5f, a = ease::lerp(1, 0.01f, ease::pow2In(t)), sc = ease::lerp(1, 0.01f, ease::swingIn(t));
            const float bob = std::sin(v.bob) * 3, by = bob * kGame, x = v.x, y = v.y;
            const u32 cream = kCream;
            const float z = 0.55f + i * 0.0005f;
            const float wav = std::sin(v.angle / (3.14159265f * 4));
            switch (o.type) {
                case OrbType::Empty:
                    drawOrbImg(spr::orbs::empty2, x - bob / 8 * kGame, y - bob / 8 * kGame, z, sc, sc, 0, cream, a, false);
                    drawOrbImg(spr::orbs::empty1, x + bob / 8 * kGame, y + bob / 8 * kGame, z + 0.0001f, sc, sc, v.angle, cream, a, false);
                    break;
                case OrbType::Lightning:
                    drawOrbImg(spr::orbs::lightning, x, y - by, z, sc + wav * 0.05f + 3.14159265f / 16, sc * 1.2f, v.angle, 0xFFFFFFFF, a / 2, true);
                    drawOrbImg(spr::orbs::lightning, x, y - by, z, sc * 1.2f, sc + wav * 0.05f + 3.14159265f / 16, -v.angle, 0xFFFFFFFF, a / 2, true);
                    drawOrbImg(spr::orbs::lightning, x, y - by, z + 0.0001f, sc, sc, v.angle / 12, cream, a, false);
                    break;
                case OrbType::Frost:
                    drawOrbImg(spr::orbs::frostRight, x + bob / 4 * kGame, y - bob / 4 * kGame, z, sc, sc, 0, cream, a, false, v.f1);
                    drawOrbImg(spr::orbs::frostLeft, x + bob / 4 * kGame, y + bob / 4 * kGame, z + 0.0001f, sc, sc, 0, cream, a, false, v.f1);
                    drawOrbImg(spr::orbs::frostMid, x - bob / 4 * kGame, y - bob / 2 * kGame, z + 0.0002f, sc, sc, 0, cream, a, false, v.f2);
                    break;
                case OrbType::Dark:
                    drawOrbImg(spr::orbs::dark, x, y - by, z, sc, sc, v.angle, cream, a, false);
                    drawOrbImg(spr::orbs::dark, x, y - by, z + 0.0001f, sc * 1.2f, sc * 1.2f, v.angle / 1.2f, 0xFFFFFFFF, a / 3, true);
                    drawOrbImg(spr::orbs::dark, x, y - by, z + 0.0001f, sc * 1.5f, sc * 1.5f, v.angle / 1.4f, 0xFFFFFFFF, a / 3, true);
                    break;
                case OrbType::Plasma:
                    drawOrbImg(spr::orbs::plasma, x, y - by, z, sc + wav * 0.04f, sc, v.angle, 0xFFFFFFFF, a / 2, false);
                    drawOrbImg(spr::orbs::plasma, x, y - by, z + 0.0001f, sc, sc + wav * 0.04f, -v.angle, 0xFFFFFFFF, a / 2, true);
                    break;
            }
            if (o.type == OrbType::Empty) continue;
            // renderText: the passive amount in cream at (+20, -12), or the evoke amount in (0.2, 1, 1) while shown;
            // Dark shows both (evoke 4 lower, passive 20 higher); Plasma only the evoke amount, only while shown
            const bool show = preview >= 0 && (preview == 99 || shown < preview);
            if (preview >= 0) shown++;
            const float nx = x + 20 * kGame, ny = y + (12 - bob / 2) * kGame;
            const u32 cyan = C(51, 255, 255, (u8)(255 * a)), cr = (kCream & 0x00FFFFFF) | ((u32)(255 * a) << 24);
            const float fs = std::min(1.6f, v.fontScale / 0.7f);   // the pixel font the power amounts use: legible at this size
            char b[8];
            setOutlineColor(C(0, 0, 0, (u8)(220 * a)));
            if (o.type == OrbType::Dark) {
                std::snprintf(b, sizeof b, "%d", o.evoke); drawTextScaled(F_TINY, b, nx, ny + 4 * kGame, 0.565f, cyan, fs);
                std::snprintf(b, sizeof b, "%d", o.passive); drawTextScaled(F_TINY, b, nx, ny - 20 * kGame, 0.565f, cr, fs);
            } else if (o.type == OrbType::Plasma) {
                if (show) { std::snprintf(b, sizeof b, "%d", o.evoke); drawTextScaled(F_TINY, b, nx, ny + 4 * kGame, 0.565f, cyan, fs); }
            } else {
                std::snprintf(b, sizeof b, "%d", show ? o.evoke : o.passive);
                drawTextScaled(F_TINY, b, nx, ny, 0.565f, show ? cyan : cr, fs);
            }
            setOutlineColor(0);
        }
        drawOrbFx(false);
    }
    // Combat::animate's spec onto the creature's track: "set|queued|...", '*' loops, a leading '=' keeps the time,
    // a leading '!' reloads the skeleton first (loadAnimation: the Byrd's flying / grounded).
    void playAnimation(const Creature* cr, std::string spec, float timeScale) {
        if (!spec.empty() && spec[0] == '!') {
            spec.erase(0, 1);
            Anim& o = animOf(cr); o.sk.reset(); o.st.reset(); o.sd.reset(); o.asset = nullptr;
            skeletonFor(cr); return;                                    // its idle, at a random time
        }
        Anim& a = skeletonFor(cr);
        if (!a.st) return;
        size_t p = 0; bool first = true;
        while (p <= spec.size()) {
            size_t q = spec.find('|', p); if (q == std::string::npos) q = spec.size();
            std::string n = spec.substr(p, q - p); p = q + 1;
            bool keep = !n.empty() && n[0] == '=', loop = !n.empty() && n.back() == '*';
            if (keep) n.erase(0, 1);
            if (loop) n.pop_back();
            if (first) {
                const spine::TrackEntry* cur = a.st->current();
                float t0 = cur ? cur->time : 0;
                spine::TrackEntry* e = a.st->setAnimation(n.c_str(), loop);
                if (!e) return;
                e->timeScale = timeScale;
                if (keep) e->time = t0;
                first = false;
            } else if (spine::TrackEntry* e = a.st->addAnimation(n.c_str(), loop, 0)) e->timeScale = timeScale;
        }
    }

    // Dev cycling (`make first_fight=N`): the Act 1 weak pool, then the strong pool, then the elites.
    void newFight() {
        int k = fight % (kAct1WeakEncounterCount + kAct1StrongEncounterCount + kAct1EliteEncounterCount);
        const char* e = k < kAct1WeakEncounterCount ? kAct1WeakEncounters[k]
                      : k < kAct1WeakEncounterCount + kAct1StrongEncounterCount ? kAct1StrongEncounters[k - kAct1WeakEncounterCount]
                      : kAct1EliteEncounters[k - kAct1WeakEncounterCount - kAct1StrongEncounterCount];
        startFight(e, k >= kAct1WeakEncounterCount + kAct1StrongEncounterCount ? RoomKind::Elite : RoomKind::Monster);
    }
    // A fresh Combat carrying the run (HP, gold, the master deck); no monsters yet.
    void freshCombat(u64 seed) {
        rngs = RunRngs{StsRandom((int64_t)seed), StsRandom((int64_t)seed + 1), StsRandom((int64_t)seed + 2), StsRandom((int64_t)seed + 3), StsRandom((int64_t)seed + 4)};
        if (run.active) {   // nextRoomTransition: monsterHpRng, aiRng, shuffleRng, cardRandomRng, miscRng each new Random(seed + floorNum)
            const int64_t fs = (int64_t)run.seed + floorNum();
            rngs = RunRngs{StsRandom(fs), StsRandom(fs), StsRandom(fs), StsRandom(fs), StsRandom(fs)};
        }
        c = std::make_unique<Combat>();
        c->rng = &rngs; playerEscapeT = -1;
        if (!run.active) startRun(seed);
        c->cls = run.cls; c->floorNum = floorNum(); c->ascension = run.asc;
        c->player.maxHealth = run.maxHp; c->player.currentHealth = run.hp; c->player.gold = run.gold;
        for (auto& rc : run.deck) {
            Card* k = c->makeCard(rc.def, rc.upgraded);
            if (rc.misc > 0) {                                       // Ritual Dagger's growth, Genetic Algorithm's
                k->misc = rc.misc;
                if (!std::strcmp(rc.def->id, "Genetic Algorithm")) k->baseBlock = k->block = rc.misc; else k->baseDamage = k->damage = rc.misc;
            }
            if (rc.bottle) k->flags |= CF_INNATE;                    // the Bottled relics: in the opening hand
            c->masterDeck.push_back(k);
        }
        for (auto& r : run.relics) { c->addRelic(r.def, r.counter); r.gray = false; }   // justEnteredRoom; a flash or a pulse carries on
        c->player.isBloodied = c->player.currentHealth <= c->player.maxHealth / 2.0f;
        relicSel = -1; relicFx.clear();
    }
    // What the relics' canSpawn reads: the floor, the act, the deck's card kinds and the relics owned.
    RelicSpawnContext spawnContext(bool inShop = false) const {
        RelicSpawnContext x; x.floorNum = run.endless ? 0 : floorNum(); x.actNum = actNum(); x.inShop = inShop;   // canSpawn: Settings.isEndless || floorNum <= ..
        for (auto& rc : run.deck) {
            if (rc.def->type == CardType::Attack && rc.def->rarity != CardRarity::Basic) x.nonBasicAttack = true;
            if (rc.def->type == CardType::Skill && rc.def->rarity != CardRarity::Basic) x.nonBasicSkill = true;
            if (rc.def->type == CardType::Power) x.hasPower = true;
        }
        for (auto& r : run.relics) x.owned.push_back(r.def->id);
        return x;
    }
    // AbstractRelic.obtain + onEquip: onto the bar (and the fight's list, so its hooks run), then its pickup effect on
    // the run's HP and gold.
    void obtainRelic(const RelicDef* d) {
        if (!d) return;
        if (!std::strcmp(d->id, "Circlet")) if (OwnedRelic* o = ownedRelic("Circlet")) { o->counter++; o->flash = 2; return; }   // another one only counts
        run.relics.push_back({d, relicInitialCounter(d)}); if (c) c->addRelic(d, relicInitialCounter(d));
        RelicRun r{c ? c->player.currentHealth : run.hp, c ? c->player.maxHealth : run.maxHp, c ? c->player.gold : run.gold};
        { const int g0 = r.gold; relicOnEquip(d, r); if (r.gold > g0) run.tally.goldGained += r.gold - g0; }   // Old Coin's gainGold
        if (r.maxHp > (c ? c->player.maxHealth : run.maxHp) || r.hp > (c ? c->player.currentHealth : run.hp)) healSfx();   // increaseMaxHp / heal: a HealEffect
        run.hp = r.hp; run.maxHp = r.maxHp; run.gold = r.gold;
        if (c) { c->player.currentHealth = r.hp; c->player.maxHealth = r.maxHp; c->player.gold = r.gold; }
        if (!std::strcmp(d->id, "War Paint")) upgradeRandom(CardType::Skill);
        else if (!std::strcmp(d->id, "Whetstone")) upgradeRandom(CardType::Attack);
        else if (!std::strcmp(d->id, "Necronomicon")) { sfx::play("NECRONOMICON"); obtainCardShown(findCardDef("Necronomicurse")); }   // onEquip
        for (auto& it : rw) for (Card* k : it.cards) eggPreview(k, d->id);   // the eggs' onEquip: the cards on the reward screen
        relicTip();
        relicPickup(d);
        if (sts::modding::hearsRun()) { sts::modding::onRelicGet(c.get(), d); if (c) tookFromFight(); }
    }
    // A mod that listens to the run (BaseMod's events): told with the fight's state, or between two with the run's in the stand-in
    void tookFromFight() {
        run.hp = c->player.currentHealth; run.maxHp = c->player.maxHealth; run.gold = c->player.gold;
        for (size_t i = 0; i < run.relics.size() && i < c->relics.size() && i < c->relicCounter.size(); i++) if (c->relics[i] == run.relics[i].def) run.relics[i].counter = c->relicCounter[i];
    }
    void tellMods(sts::modding::RunEvent e, bool fight = false) {
        if (!sts::modding::hearsRun()) return;
        if (fight && c) { sts::modding::onRun(c.get(), e); tookFromFight(); return; }
        Combat& d = sts::modding::desk(); d.cls = run.cls; d.floorNum = floorNum(); d.actNum = actNum(); d.ascension = run.asc;
        d.player.currentHealth = run.hp; d.player.maxHealth = run.maxHp; d.player.gold = run.gold; d.relics.clear(); d.relicCounter.clear();
        for (auto& r : run.relics) { d.relics.push_back(r.def); d.relicCounter.push_back(r.counter); }
        std::vector<std::pair<const CardDef*, int>> deck; for (auto& k : run.deck) deck.push_back({k.def, k.upgraded});
        sts::modding::deskDeck(deck); sts::modding::onRun(nullptr, e);
        run.hp = d.player.currentHealth; run.maxHp = d.player.maxHealth; run.gold = d.player.gold;
        for (size_t i = 0; i < run.relics.size(); i++) run.relics[i].counter = d.relicCounter[i];
    }
    void potionGot(const PotionDef* p) { if (p && sts::modding::hearsRun()) { sts::modding::onPotionGet(c.get(), p); if (c) tookFromFight(); } }
    // The relics whose onEquip opens the grid select on the deck (or transforms it outright)
    std::vector<int> purgeableDeck(int type = -1) const {         // getPurgeableCards: no bottled card, no unremovable curse
        std::vector<int> v;
        for (int i = 0; i < (int)c->masterDeck.size() && i < (int)run.deck.size(); i++) {
            const char* id = c->masterDeck[i]->def->id;
            if (!std::strcmp(id, "Necronomicurse") || !std::strcmp(id, "CurseOfTheBell") || !std::strcmp(id, "AscendersBane")) continue;
            if (run.deck[i].bottle) continue;
            if (type >= 0 && (int)c->masterDeck[i]->type != type) continue;
            v.push_back(i);
        }
        return v;
    }
    void removeDeckCards(std::vector<int> idx) {                    // masterDeck.removeCard, highest index first
        std::sort(idx.rbegin(), idx.rend());
        for (int d : idx) if (d >= 0 && d < (int)c->masterDeck.size()) {
            const bool parasite = !std::strcmp(c->masterDeck[d]->def->id, "Parasite");
            c->masterDeck.erase(c->masterDeck.begin() + d); run.deck.erase(run.deck.begin() + d);
            if (parasite) parasiteGone();
        }
    }
    // Parasite.onRemoveFromMasterDeck: decreaseMaxHealth(3), BLOOD_SWISH
    void parasiteGone() {
        loseMaxHealth(3);
        sfx::play("BLOOD_SWISH");
    }
    void healSfx(bool player = true) { if (player) heartHeal = 1.5f;   // and TopPanel.panelHealEffect
        static const char* const k[] = {"HEAL_1", "HEAL_2", "HEAL_3"}; sfx::play(k[std::rand() % 3]); }   // HealEffect.playSfx
    // ShowCardAndObtainEffect for a card made here (upgraded or not), its soul from x down into the deck
    void obtainMade(const CardDef* d, int up, float x) {
        if (!d) return;
        Card* k = c->makeCard(d, up);
        if (!cardObtain(d, k)) return;
        deckAdd(d, k);
        cardPoof(x, 120, 0.785f); sfx::play("CARD_OBTAIN");
        ghosts.push_back(makeSoul(k, x, 120, 96 * 0.75f, 0, 3));
    }
    static float spreadX(int i, int n) { return 200 + (i - (n - 1) / 2.0f) * 90; }
    void relicPickup(const RelicDef* d) {
        if (!c) return;
        const spr::RelicText* rt = relicText(d);
        auto tip = [&](bool named) { std::string t = rt && rt->descCount > 1 ? rt->desc[1] : ""; if (named && rt) t += std::string(rt->name) + "."; return t; };
        const char* id = d->id;
        int bottle = !std::strcmp(id, "Bottled Flame") ? 1 : !std::strcmp(id, "Bottled Lightning") ? 2 : !std::strcmp(id, "Bottled Tornado") ? 3 : 0;
        if (bottle) {                                               // one card of the type goes in the bottle
            const CardType t = bottle == 1 ? CardType::Attack : bottle == 2 ? CardType::Skill : CardType::Power;
            GridSel g; g.tip = tip(true); g.offer = purgeableDeck((int)t); g.canCancel = false;
            if (g.offer.empty()) return;
            g.done = [this, bottle](const std::vector<int>& p) {
                if (p.empty() || p[0] >= (int)run.deck.size()) return;
                run.deck[p[0]].bottle = (uint8_t)bottle; c->masterDeck[p[0]]->flags |= CF_INNATE;
            };
            openGridSelect(std::move(g));
        } else if (!std::strcmp(id, "DollysMirror")) {              // a copy of one card
            GridSel g; g.tip = tip(false); g.canCancel = false;
            for (int i = 0; i < (int)c->masterDeck.size(); i++) g.offer.push_back(i);
            if (g.offer.empty()) return;
            g.done = [this](const std::vector<int>& p) {
                if (p.empty()) return;
                Card* k = c->masterDeck[p[0]]; obtainMade(k->def, k->timesUpgraded, 200);
            };
            openGridSelect(std::move(g));
        } else if (!std::strcmp(id, "Empty Cage")) {                // remove 2
            GridSel g; g.tip = tip(false); g.offer = purgeableDeck(); g.canCancel = false;
            g.need = std::min(2, (int)g.offer.size());
            if (g.need == 0) return;
            g.done = [this](const std::vector<int>& p) { sfx::play("CARD_EXHAUST"); removeDeckCards(p); };
            openGridSelect(std::move(g));
        } else if (!std::strcmp(id, "Astrolabe")) {                 // transform 3, each upgraded (miscRng)
            GridSel g; g.tip = tip(true); g.offer = purgeableDeck(); g.canCancel = false;
            g.need = std::min(3, (int)g.offer.size());
            if (g.need == 0) return;
            g.done = [this](const std::vector<int>& p) {
                std::vector<const CardDef*> was; for (int i : p) was.push_back(c->masterDeck[i]->def);
                removeDeckCards(p);
                for (int i = 0; i < (int)was.size(); i++) obtainMade(transformCardDef(was[i], run.pools, rngs.miscRng), true, spreadX(i, (int)was.size()));
            };
            openGridSelect(std::move(g));
        } else if (!std::strcmp(id, "Orrery") || !std::strcmp(id, "Cauldron") || !std::strcmp(id, "Tiny House") || !std::strcmp(id, "Calling Bell")) {
            pendingRelicRw = d;                                     // opened by tick once no screen is up (their update())
            if (!std::strcmp(id, "Tiny House")) {                   // onEquip: one random upgradable card, +5 max HP
                std::vector<int> up;
                for (int i = 0; i < (int)c->masterDeck.size(); i++) if (c->masterDeck[i]->canUpgrade()) up.push_back(i);
                rngs.miscRng.shuffleLikeCardGroup(up.data(), (int)up.size());
                if (!up.empty()) {
                    Card* cd = c->masterDeck[up[0]];
                    cd->upgrade(); cd->damage = cd->baseDamage; cd->block = cd->baseBlock; cd->magicNumber = cd->baseMagicNumber;
                    if (up[0] < (int)run.deck.size()) run.deck[up[0]].upgraded++;
                    ghosts.push_back(makeSoul(cd, 200, 120, 96 * 0.75f, 0, 3)); upgradeShine(200, 120);
                }
                if (!fullBelly()) { const int g = modMaxHp(5); raiseMaxHp(run.maxHp, run.hp, g);
                    c->player.maxHealth = std::max(1, c->player.maxHealth + g); if (g > 0) { c->player.heal(*c, g); healSfx(); } else c->player.currentHealth = std::min(c->player.currentHealth, c->player.maxHealth); }
            }
            if (!std::strcmp(id, "Calling Bell")) {                 // its curse, shown as it goes in
                obtainCardShown(findCardDef("CurseOfTheBell"));
                sfx::play("BELL", 1, 1 + frand(-0.3f, -0.2f));      // playA(key, random(-0.3, -0.2))
            }
        } else if (!std::strcmp(id, "Pandora's Box")) {             // every starter Strike and Defend: a random card
            std::vector<int> starters;
            for (int i = 0; i < (int)c->masterDeck.size(); i++) if (c->masterDeck[i]->def->flags & (CF_TAG_STARTER_STRIKE | CF_TAG_STARTER_DEFEND)) starters.push_back(i);
            if (starters.empty()) return;
            int n = (int)starters.size();
            removeDeckCards(starters);
            std::vector<const CardDef*> list;                       // returnTrulyRandomCard: the class's three pools
            for (auto* v : {&run.pools.common, &run.pools.uncommon, &run.pools.rare}) for (const CardDef* x : *v) list.push_back(x);
            for (int i = 0; i < n && !list.empty(); i++)
                obtainMade(list[rngs.cardRandomRng.random((int32_t)list.size() - 1)], false, spreadX(i % 5, std::min(n, 5)));
        }
    }
    // War Paint / Whetstone onEquip: the deck's upgradable cards of a type, Collections.shuffle(.., new Random(
    // miscRng.randomLong())), the first two upgraded; ShowCardBriefly over UpgradeShineEffect (port: the card's soul
    // rises from the middle with the shine's clanks).
    void upgradeRandom(CardType t) {
        if (!c) return;
        std::vector<int> up;
        for (int i = 0; i < (int)c->masterDeck.size(); i++) if (c->masterDeck[i]->canUpgrade() && c->masterDeck[i]->type == t) up.push_back(i);
        rngs.miscRng.shuffleLikeCardGroup(up.data(), (int)up.size());
        int n = std::min<int>(2, (int)up.size());
        for (int k = 0; k < n; k++) {
            Card* cd = c->masterDeck[up[k]];
            cd->upgrade(); cd->damage = cd->baseDamage; cd->block = cd->baseBlock; cd->magicNumber = cd->baseMagicNumber;
            if (up[k] < (int)run.deck.size()) run.deck[up[k]].upgraded++;
            float x = n == 1 ? 200 : 200 + (k ? 60 : -60);
            ghosts.push_back(makeSoul(cd, x, 120, 96 * 0.75f, 0, 3));
        }
        if (n) upgradeShine(200, 120);
    }
    // AbstractPlayer.relics: the def, its counter (-1: none shown), the bar's flash (2 s) and grayscale (used up)
    struct OwnedRelic { const RelicDef* def; int counter = -1; float flash = 0; bool gray = false, pulse = false; };   // pulse: the glow comes back every second
    OwnedRelic* ownedRelic(const char* id) { for (auto& r : run.relics) if (!std::strcmp(r.def->id, id)) return &r; return nullptr; }
    // getRewardCards' numCards after the relics' changeNumberOfCardsInReward (Busted Crown: 2 fewer)
    int potency(const PotionDef* p) const { return p->potency * (ownedRelicDef("SacredBark") ? 2 : 1); }   // Sacred Bark: initializeData again
    const RelicDef* ownedRelicDef(const char* id) const {
        for (auto& r : run.relics) if (r.def && !std::strcmp(r.def->id, id)) return r.def;
        return nullptr;
    }
    // AbstractDungeon.returnRandomNonCampfireRelic: draws again while it is Peace Pipe, Shovel or Girya
    const RelicDef* nonCampfireRelic(RelicTier t) {
        const RelicDef* d = returnRandomRelic(run.relicPools, t, spawnContext());
        while (d && (!std::strcmp(d->id, "Peace Pipe") || !std::strcmp(d->id, "Shovel") || !std::strcmp(d->id, "Girya")))
            d = returnRandomRelic(run.relicPools, t, spawnContext());
        return d;
    }
    int rareMul() const { return ownedRelicDef("Nloth's Gift") ? 3 : 1; }   // NlothsGift.changeRareCardRewardChance: x3
    bool anyColorRewards() const { return ownedRelicDef("PrismaticShard") != nullptr; }
    int rewardCardCount() { return 3 + (ownedRelic("Question Card") ? 1 : 0) - (ownedRelic("Busted Crown") ? 2 : 0) - (modOn(MOD_BINARY) ? 1 : 0); }   // + Question Card; Binary one fewer
    // AbstractPlayer.gainGold's first check: Ectoplasm flashes and no gold comes in. True: the gold is refused.
    bool goldBlocked() { if (OwnedRelic* e = ownedRelic("Ectoplasm")) { e->flash = 2; return true; } return false; }
    // MarkOfTheBloom.onPlayerHeal outside a fight: it flashes and no healing comes in. True: refused.
    bool healBlocked() { if (OwnedRelic* m = ownedRelic("Mark of the Bloom")) { m->flash = 2; return true; } return false; }
    // BloodyIdol.onGainGold: it flashes and heals 5 (player.heal(5, true)) after every gold gain
    void onGoldGained() {
        OwnedRelic* b = ownedRelic("Bloody Idol"); if (!b) return;
        b->flash = 2;
        if (healBlocked()) return;
        if (c) {
            const int h0 = c->player.currentHealth; c->player.currentHealth = std::min(c->player.maxHealth, h0 + healed(5)); if (c->player.currentHealth > h0) healSfx();
            if (!fighting()) run.hp = std::min(run.maxHp, run.hp + 5);   // on the way into a room: the next one starts from the run's
        }
        else run.hp = std::min(run.maxHp, run.hp + 5);
    }
    // Sozu (RewardItem.claimReward, StorePotion.purchasePotion): it flashes and no potion is taken. True: refused.
    bool potionBlocked() { if (OwnedRelic* z = ownedRelic("Sozu")) { z->flash = 2; return true; } return false; }
    // ShowCardAndObtainEffect from a room with no event screen (Cursed Key's curse): the card into the deck and its soul
    // from the middle of the top screen down to it
    void obtainCardShown(const CardDef* d) {
        if (!d || !c) return;
        Card* k = c->makeCard(d);
        if (!cardObtain(d, k)) return;
        deckAdd(d, k);
        cardPoof(200, 120, 0.785f); sfx::play("CARD_OBTAIN");
        ghosts.push_back(makeSoul(k, 200, 120, 96 * 0.75f, 0, 3));
    }
    // Why a card can't be played, in the order of its canUse and AbstractCard.hasEnoughEnergy (its cantUseMessage)
    std::string cantUseText(const Card* k) {
        auto is = [&](const char* id) { return !std::strcmp(k->def->id, id); };
        auto own = [&](const char* id) { for (auto& e : spr::kCardDescs) if (!std::strcmp(e.id, id)) return e.ext[0]; return spr::kCantUse[3]; };
        if (is("Reflex") || is("Tactician")) return own(k->def->id);
        if ((k->type == CardType::Status || k->type == CardType::Curse) && k->costForTurn < -1) return spr::kCantUse[3];
        if (c->turnHasEnded) return spr::kCantUse[0];
        for (auto& p : c->player.powers) if (!p->canPlayCard(*k)) return spr::kCantUse[3];
        if (c->player.hasPower("Entangled") && k->type == CardType::Attack) return spr::kCantUse[1];
        for (int i = 0; i < (int)c->relics.size(); i++)
            if (!relicCanPlay(*c, i, *k)) {
                if (!std::strcmp(c->relics[i]->id, "Velvet Choker")) {   // DESCRIPTIONS[3] + 6 + DESCRIPTIONS[1]
                    const spr::RelicText* rt = relicText(c->relics[i]);
                    if (rt && rt->descCount > 3) return std::string(rt->desc[3]) + "6" + rt->desc[1];
                }
                return spr::kCantUse[3];
            }
        if (k->type != CardType::Curse && blightN(BL_MAZE) >= kMazeCards) return std::string(spr::kBlights[BL_MAZE].desc[2]) + std::to_string(kMazeCards) + spr::kBlights[BL_MAZE].desc[1];
        if (c->cardsPlayedThisTurn.size() >= 3) for (const Card* h : c->hand) if (!std::strcmp(h->def->id, "Normality")) return own("Normality");
        if (k->costForTurn <= c->energy || k->freeToPlay(*c)) {
            if (is("SignatureMove")) return spr::kSignatureMoveText[0];
            if (is("Clash") || is("Secret Technique") || is("Secret Weapon")) return own(k->def->id);
            if (is("Grand Finale")) for (auto& e : spr::kCardDescs) if (is(e.id)) return e.upDesc;
        }
        return spr::kCantUse[2];
    }
    // The eggs' onPreviewObtainCard: a card on offer (rewards, the shop, The Library, Match and Keep) shows upgraded, once.
    // `relic`: that relic's alone (one just bought), else whatever is owned.
    void eggPreview(Card* k, const char* relic = nullptr) {
        if (!k || !k->def || k->upgraded || !k->canUpgrade()) return;
        const char* egg = k->def->type == CardType::Attack ? "Molten Egg 2" : k->def->type == CardType::Skill ? "Toxic Egg 2" : k->def->type == CardType::Power ? "Frozen Egg 2" : nullptr;
        if (egg && (relic ? !std::strcmp(relic, egg) : ownedRelic(egg) != nullptr)) k->upgrade();
    }
    Card* offerCard(const CardDef* d, bool up) { Card* k = c->makeCard(d, up ? 1 : 0); eggPreview(k); return k; }
    // ShowCardAndObtainEffect / FastCardObtainEffect: Omamori eats a curse (use(): counter down, used up at 0), else
    // the card goes in and the relics' onObtainCard run (Ceramic Fish: 9 gold). False: the card never arrives.
    bool cardObtain(const CardDef* d, Card* k = nullptr) {
        if (d && d->color == CardColor::Curse)
            if (OwnedRelic* o = ownedRelic("Omamori")) if (o->counter != 0) {
                o->flash = 2; o->counter--;
                return false;
            }
        eggPreview(k);                                             // the eggs' onObtainCard (k: the copy that goes in the deck)
        if (ownedRelic("CeramicFish") && !goldBlocked()) { if (c) c->player.gold += 9; run.gold += 9; run.tally.goldGained += 9; onGoldGained(); }   // gainGold, no flash
        if (d && d->color == CardColor::Curse)                     // Darkstone Periapt: increaseMaxHp(6, true)
            if (OwnedRelic* p = ownedRelic("Darkstone Periapt")) {
                p->flash = 2;
                for (int i = 0; i < (modOn(MOD_HOARDER) ? 3 : 1) && !fullBelly(); i++) {   // increaseMaxHp(6, true); Hoarder's two copies too
                    const int g = modMaxHp(6); raiseMaxHp(run.maxHp, run.hp, g);
                    if (i == 0 && g > 0) healSfx();
                    if (c) { c->player.maxHealth = std::max(1, c->player.maxHealth + g); if (g > 0) c->player.heal(*c, g); else c->player.currentHealth = std::min(c->player.currentHealth, c->player.maxHealth); }
                }
            }
        return true;
    }
    // Shop purchases: AbstractPlayer.loseGold in a ShopRoom, the relics' onSpendGold (Maw Bank: used up)
    void spendGold() {
        if (OwnedRelic* m = ownedRelic("MawBank")) if (m->counter != -2) { m->flash = 2; m->counter = -2; }
    }
    // AbstractRelic.instantObtain(player, slot, true): the boss relics that upgrade the starter take its place
    void replaceRelic(int slot, const RelicDef* d) {
        if (!d) return;
        if (slot >= (int)run.relics.size()) { obtainRelic(d); return; }
        run.relics[slot] = {d, relicInitialCounter(d)};       // no flash()
        if (c && slot < (int)c->relics.size()) { c->relics[slot] = d; c->relicCounter[slot] = run.relics[slot].counter; }
        RelicRun r{c ? c->player.currentHealth : run.hp, c ? c->player.maxHealth : run.maxHp, c ? c->player.gold : run.gold};
        { const int g0 = r.gold; relicOnEquip(d, r); if (r.gold > g0) run.tally.goldGained += r.gold - g0; }   // Old Coin's gainGold
        if (r.maxHp > (c ? c->player.maxHealth : run.maxHp) || r.hp > (c ? c->player.currentHealth : run.hp)) healSfx();   // increaseMaxHp / heal: a HealEffect
        run.hp = r.hp; run.maxHp = r.maxHp; run.gold = r.gold;
        if (c) { c->player.currentHealth = r.hp; c->player.maxHealth = r.maxHp; c->player.gold = r.gold; }
    }
    // Port-only, until The City's monsters are in (docs/act2-plan.md steps 3 to 5): an Act 1 fight of about the same
    // weight stands in for a City encounter that content can't build yet. The list, the room and the rewards are
    // still the City's.
    static const char* standIn(const char* key) {
        static const char* const k[][2] = {{"", ""}};
        for (auto& e : k) if (!std::strcmp(key, e[0])) return e[1];
        return "Jaw Worm";
    }
    int nextEmerald = -1;                                            // the next fight's burning-elite buff (Combat::emeraldBuff)
    // The skeletons of the fights that may come next, read ahead on the worker thread while the map or a room is up: the
    // lists' front two of each kind and the act's boss, their monsters as three rolls of the encounter make them. A list a
    // floor, an encounter a frame; the textures while no fight moves. An Old 3DS reads in the time the game leaves over on
    // its one core: not while the map opens on a new act, then an encounter at a time and a texture every third of a second.
    std::vector<std::string> prefetch; u64 prefetchKey = ~0ull; int prefetchWait = 0;
    void prefetchTick() {
        if (!run.active) return;
#if defined(STS3DS_DEVFILE)
        if (dev::nopre) return;
#endif
        if (const u64 key = run.seed * 1000 + (u64)(actNum() * 100 + floorNum()); key != prefetchKey) {
            prefetchKey = key; prefetch.clear();
            const auto& L = run.lists;
            for (int i = 0; i < 2; i++) { if (i < (int)L.monsters.size()) prefetch.push_back(L.monsters[i]); if (i < (int)L.elites.size()) prefetch.push_back(L.elites[i]); }
            if (!run.bosses.empty()) prefetch.push_back(run.bosses[0]);
            gfx::spinePrefetch(chr().skeleton);
            return;
        }
        if (pace::old) {
            if (viewPile == 4 && scrollWait > 0) return;
            if (prefetchWait > 0) { prefetchWait--; return; }
            prefetchWait = 20;
            if (viewPile || !fighting()) gfx::spinePump();
            if (gfx::spineReading()) return;
        }
        if (!prefetch.empty()) {
            PROF("prefetch");
            const std::string key = prefetch.front(); prefetch.erase(prefetch.begin());
            for (int roll = 0; roll < 3; roll++) {
                RunRngs r{StsRandom(roll * 977 + 1), StsRandom(roll * 977 + 2), StsRandom(roll * 977 + 3), StsRandom(roll * 977 + 4), StsRandom(roll * 977 + 5)};
                Combat t; t.rng = &r; t.cls = run.cls; t.actNum = run.act; t.player.maxHealth = t.player.currentHealth = 80;
                if (!buildEncounter(t, key.c_str())) return;
                for (auto& m : t.monsters) {
                    if (m->id == "Hexaghost" || m->id == "BronzeOrb") continue;   // no skeleton
                    const char* an; float k; gfx::spinePrefetch(skeletonOf(m.get(), an, &k));
                }
            }
        } else if (viewPile || !fighting()) { PROF("skeltex"); gfx::spinePump(); }
    }
    // The skeletons read so far stay (a megabyte of heap for every seven or so), until they are many: then, as a fight starts and
    // nothing holds one, those not seen for longest go. The run's own, the next fights' and the unlock screen's stay.
    void forgetSkeletons() {
        unl.sk.reset();
        gfx::spineForget([&](const std::string& n) {
            if (n == chr().skeleton || n == "watcherEye") return true;
            for (auto& m : c->monsters) { const char* an; if (n == skeletonOf(m.get(), an)) return true; }
            return false; });
    }
    void startFight(const char* key, RoomKind kind) {
        FIGHTLOG("begin");
        unlocks::seeBoss(key);                                       // the boss's usePreBattleAction: markBossAsSeen
        u64 seed = svcGetSystemTick() ^ (u64)(fight * 7919);
        freshCombat(seed);
        roomless = false; stubRoom = RoomType::None; roomUi.reset();
        evictCardArt([&](const CardDef* d) { return inRunDeck(d); });   // the last fight's offers go
        encounter = key; roomKind = kind; c->eliteRoom = kind == RoomKind::Elite;
        c->actNum = actNum(); c->emeraldBuff = nextEmerald; nextEmerald = -1;
        if (!buildEncounter(*c, encounter) && !buildEncounter(*c, standIn(encounter))) svcBreak(USERBREAK_PANIC);   // a name the lists made but content lacks
        for (size_t ri = 0; ri < run.relics.size(); ri++) {           // Neow's Lament.atBattleStart: the enemies at 1 HP
            OwnedRelic& r = run.relics[ri];
            if (!std::strcmp(r.def->id, "NeowsBlessing") && r.counter > 0) {
                if (--r.counter == 0) r.counter = -2;   // usedUp
                if (ri < c->relicCounter.size()) c->relicCounter[ri] = r.counter;   // the fight's copy goes back to the run at the end
                r.flash = 2;
                for (auto& m : c->monsters) m->currentHealth = 1;
            }
        }
#if defined(STS3DS_DEV) && defined(STS3DS_BOSSHP)
        for (auto& m : c->monsters) if (m->type == EnemyType::Boss) m->currentHealth = STS3DS_BOSSHP;   // dev: `make boss=N bosshp=H`
#endif
        fight++;
        c->autoSettle = false;           // pump() advances it so every action can be seen
        FIGHTLOG("start");
        randomizeScene();                // AbstractScene.nextRoom
        potOpen = potAim = barFocus = -1; potTouch = false; potionRolled = false; potionDrop = nullptr; viewPile = 0;
        rwMode = RW_NONE; rwBare = false; rw.clear(); cr.clear(); crItem = -1; endBattleTimer = 0.25f; blackA = 0; dyn = DynBanner{}; procShow = false; potRed = 0;
        bubbles.clear(); speech.clear(); saidPower.clear(); anims.clear(); forgetSkeletons(); handPos.clear(); ghosts.clear(); shown.clear(); trail.clear(); shuffleLeft = 0; healLines.clear(); playedPtr = nullptr; fx.clear(); spikes.clear(); cparts.clear(); cemits.clear(); resetStance(); displayGold = -1;
        wait = 0; idle = false; playedLife = 0; playedBurn = -1; playedHeld = false; playedUuid = -1; burnPs.clear(); ban = Banner(); enemyPhase = false; lastEnergy = -1; ripples.clear(); ledger.clear(); ledgerCur = nullptr; victoryHealed = false; exhParts.clear(); exhX = 360; endX = kEndX + 110; endPress = false;
        syncBelt(); c->start();
#if defined(STS3DS_DEVFILE)
        if (!dev::mpow.empty()) for (auto& m : c->monsters) c->addToBottom(applyPowerAction(*c, m.get(), &c->player, makePoison(m.get(), &c->player, std::atoi(dev::mpow.c_str())), std::atoi(dev::mpow.c_str())));
#endif
        ftCombatTip();                   // AbstractPlayer.preBattlePrep: MultiPageFtue, the first fight
        wait = 6;                        // MonsterRoom.onPlayerEntry: waitTimer 0.1 s before BattleStartEffect
        battleStarted = false;           // health bars and combat panels come with it (showHealthBar, showCombatPanels)
        focus = 0; selected = -1; targeting = false; target = 0; g_popN = 0;
        touchCard = -1; dragging = aimTouch = false; hover = -1; aimCard = nullptr; arrowFresh = true; g_sums.clear(); g_dmgUp.clear();
        FIGHTLOG("ready");
        for (auto& m : c->monsters) skeletonFor(m.get());
        skeletonFor(&c->player);
        FIGHTLOG("skeletons");
    }

    // ---- ThoughtBubble (3 s): 18 CloudBubbles round a point 190 right of / 124 above the player's dialog point (its
    // body + 220 up), and SpeechTextEffect's words, one every 0.03 s, each bumping up 20 px into place (lerp 12/s) and
    // fading in (colour lerp 8/s) in DARK_GRAY, #r words red, NL a line break; the last 0.3 s the words fade out and
    // the clouds die (alpha lerp at 8-24/s). Clouds grow in with swingIn over 0.7-2.5 s and drift (FloatyEffect).
    // A new bubble kills the old one's clouds, as the game does (and here its words too, so two never overlap).
    // Scale: the game's sizes at kBub (about twice the room's 400 / 1920), so the words read at the 3DS's smallest
    // readable font; the game's own would be 7 px.
    static constexpr float kBub = 0.43f;
    struct Cloud { float x, y, target, scale = 0.01f, time, timer, fx = 0, fy = 0, vx, vy, amp, minV, maxV, killSpeed, a = 1; u8 r, g, b; bool small, killed = false; };
    struct Speech;
    struct Bubble { float life; std::vector<Cloud> clouds; std::unique_ptr<Speech> text; bool dying = false; };   // text: SpeechTextEffect
    std::vector<Bubble> bubbles;
    void think(const char* text) {
        for (auto& b : bubbles) { b.dying = true; for (auto& cl : b.clouds) cl.killed = true; }
        Bubble bb; bb.life = 3;
        Anim& pa = animOf(&c->player);
        (void)pa;
        float x = creatureX(&c->player) + 190 * kBub, y = creatureFloor(&c->player) - 220 * kGame - 124 * kBub;   // screen y down
        // the clouds: {x lo, x hi (cloud widths), y lo, y hi (cloud heights), scale lo, hi}; the trail is in offsets
        static const float big[10][6] = {
            {0.7f, 1.1f, 0.1f, 0.3f, 1.0f, 1.2f}, {-1.1f, -0.7f, 0.1f, 0.3f, 1.0f, 1.2f}, {0.7f, 1.1f, -0.3f, -0.1f, 0.9f, 1.1f},
            {-1.1f, -0.7f, -0.3f, -0.1f, 0.9f, 1.1f}, {-0.2f, 0.2f, 0.65f, 0.72f, 0.9f, 1.1f}, {-0.2f, 0.2f, -0.72f, -0.65f, 1.0f, 1.2f},
            {0.3f, 0.8f, 0.3f, 0.7f, 0.9f, 1.1f}, {-0.8f, -0.3f, 0.3f, 0.7f, 0.9f, 1.1f}, {0.3f, 0.8f, -0.7f, -0.3f, 0.9f, 1.1f},
            {-0.8f, -0.3f, -0.7f, -0.3f, 0.9f, 1.1f}};
        static const float trail[8][6] = {   // toward the player: x as a share of 190 back, y as a share of 124 down
            {-0.15f, -0.05f, 0.67f, 0.72f, 0.4f, 0.45f}, {0.07f, 0.15f, 0.65f, 0.7f, 0.4f, 0.45f}, {0.1f, 0.2f, 0.9f, 1.02f, 0.35f, 0.4f},
            {0.3f, 0.35f, 1.05f, 1.1f, 0.18f, 0.23f}, {0.35f, 0.45f, 1.1f, 1.2f, 0.1f, 0.13f}, {0.45f, 0.5f, 1.1f, 1.16f, 0.08f, 0.09f},
            {0.5f, 0.6f, 1.1f, 1.16f, 0.08f, 0.09f}, {0.6f, 0.65f, 1.05f, 1.12f, 0.08f, 0.09f}};
        auto add = [&](float cx, float cy, float sc) {
            Cloud cl; cl.x = cx; cl.y = cy; cl.small = sc <= 0.5f; cl.target = sc * (cl.small ? 3 : 1);
            cl.time = cl.timer = frand(0.7f, 2.5f);
            cl.amp = cl.target * 3; cl.minV = 0.4f * cl.amp; cl.maxV = 3 * cl.amp;   // FloatyEffect(targetScale * 3, 1)
            cl.vx = frand(-cl.maxV, cl.maxV); cl.vy = frand(-cl.maxV, cl.maxV);
            float d = frand(0.8f, 0.9f); cl.r = (u8)(255 * d); cl.g = (u8)(255 * (d - 0.04f)); cl.b = (u8)(255 * (d - 0.05f));
            cl.killSpeed = frand(8, 24);
            bb.clouds.push_back(cl);
        };
        for (auto& q : big) add(x + 100 * kBub * frand(q[0], q[1]), y - 50 * kBub * frand(q[2], q[3]), frand(q[4], q[5]));
        for (auto& q : trail) add(x - 190 * kBub * frand(q[0], q[1]), y + 124 * kBub * frand(q[2], q[3]), frand(q[4], q[5]));
        // the words: SpeechTextEffect(x, y, 3, msg, BUMP_IN), the same engine as a monster's speech (one word every
        // 0.03 s re-centring its line, NL / the 280 px wrap pushing the earlier lines up, @shaky@ / ~wavy~ words)
        bb.text = std::make_unique<Speech>();
        bb.text->ax = x; bb.text->ay = y; bb.text->dur = 3;
        { std::string t = text; size_t p = 0;
          while (p < t.size()) { size_t e = t.find(' ', p); if (e == std::string::npos) e = t.size(); if (e > p) bb.text->toks.push_back(t.substr(p, e - p)); p = e + 1; } }
        bubbles.push_back(std::move(bb));
    }
    void say(const char* s) { think(s); }

    // ---- SpeechBubble + SpeechTextEffect + SpeechWord: what a monster says (TalkAction, or die() / an escape adding
    // the bubble directly). The bubble (speechBubble2, flipped for monsters) sits 170 left of and 116 above the
    // monster's dialog point (hitbox centre + dialogX/Y), grows from 0.5 to 1 with swingIn over 0.3 s, bobs
    // (sin(4t) * 2), its alpha lerps in at 12/s and out over the last 0.3 s, and its shadow (black, a / 4) slides
    // out to 16 px at 4/s. The words arrive one every 0.03 s (an NL takes a slot too), BUMP_IN from 20 below
    // (lerp 12/s) in DARK_GRAY (#r #g #b #y colours) fading in at 8/s. Each word re-centres its line, so the line's
    // words slide left as it grows; a new line (NL, or past the 280 px wrap) pushes the earlier lines up by half a
    // line and starts half a line down, so the block stays centred on the text point (124 above the dialog point).
    // @word@ shakes (each letter jumps up to 2 px every frame), ~word~ waves (each letter on cos, 70 ms apart, 3 px).
    // Distances at kBub, as the thought bubble; the 3DS font's line height stands in for the game's 2 x 15 px.
    struct SWord { std::string s; float r, g, b, a = 0, tr, tg, tb, ta = 1, x, y, tx, ty; int fx = 0, line = 0; };   // fx 1 shaky, 2 wavy
    struct Speech { float bx, by, ax, ay, dur, scaleT = 0.3f, a = 0, shadow = 0, wavy = 0, wordTimer = 0, lineW = 0;
                    std::vector<std::string> toks; size_t next = 0; int line = 0; std::vector<SWord> words;
                    bool mega = false, flipX = false, fadeIn = false; };   // fadeIn: DialogWord FADE_IN (no bump)   // flipX: the tail on the right (a speaker on the right); MegaSpeechBubble (ShoutAction): grows from 0.7, waves at 5/s, panelNameFont wrapped at 320
    std::vector<Speech> speech;
    std::vector<const Creature*> saidPower;            // Cultist.saidPower: it said line 0, so it has a death line
    int speechClock = 0;                               // frames, for the wavy words' System.currentTimeMillis()
    static void dialogOffset(const std::string& id, float& dx, float& dy) {   // each monster's dialogX / dialogY
        static const struct { const char* id; float x, y; } k[] = {
            {"Cultist", -50, 50}, {"GremlinNob", -60, 50}, {"TheGuardian", -100, 50}, {"Lagavulin", -100, 0}, {"Looter", -30, 50}, {"GremlinWizard", 0, 50},
            {"GremlinFat", 0, 30}, {"GremlinThief", 0, 50}, {"GremlinTsundere", 0, 60}, {"GremlinWarrior", 0, 30},
            {"Chosen", -30, 50}, {"Shelled Parasite", -50, 0}, {"Mugger", -30, 50}, {"GiantHead", -100, -20}, {"TimeEater", -200, 10}, {"AwakenedOne", -200, 10},
            {"CorruptHeart", 0, 0}, {"GremlinLeader", -80, 50}, {"BookOfStabbing", -70, 50}, {"Champ", -100, 10}, {"BronzeAutomaton", -100, 10},
            {"TheCollector", -90, 10}, {"BanditLeader", 0, 50}, {"BanditChild", 0, 50}};
        dx = dy = 0; for (auto& e : k) if (id == e.id) { dx = e.x; dy = e.y; }
    }
    static const char* dialogLine(const std::string& id, int i) {
        for (auto& d : spr::kMonsterDialog) if (d.index == i && id == d.id) return d.text;
        return nullptr;
    }
    void speak(const Creature* m, const char* text, float dur, bool mega = false) {
        if (!text || !*text) return;
        float dx, dy; dialogOffset(m->id, dx, dy);
        float x = creatureX(m) + dx * kGame, y = hbCY(m) - dy * kGame;   // screen y down
        Speech sp; sp.bx = x - 170 * kBub; sp.by = y - 116 * kBub; sp.ax = x - 170 * kBub; sp.ay = y - 124 * kBub; sp.dur = dur; sp.mega = mega;
        std::string t = text; size_t p = 0;
        while (p < t.size()) { size_t e = t.find(' ', p); if (e == std::string::npos) e = t.size(); if (e > p) sp.toks.push_back(t.substr(p, e - p)); p = e + 1; }
        speech.push_back(std::move(sp));
    }
    // InfiniteSpeechBubble: a speech bubble at a top-screen point (its tail's tip) that stays until dismissed
    // (cx, cy): the bubble's middle; flipX puts its tail on the right, toward a speaker there
    void speakAt(float cx, float cy, const char* text, float dur = 1e9f, bool flipX = false) {
        if (!text || !*text) return;
        Speech sp; sp.bx = cx; sp.by = cy; sp.ax = cx; sp.ay = cy - 8 * kBub; sp.dur = dur; sp.flipX = flipX;
        std::string t = text; size_t p = 0;
        while (p < t.size()) { size_t e = t.find(' ', p); if (e == std::string::npos) e = t.size(); if (e > p) sp.toks.push_back(t.substr(p, e - p)); p = e + 1; }
        speech.push_back(std::move(sp));
    }
    void dismissSpeech() { for (auto& sp : speech) sp.dur = std::min(sp.dur, 0.3f); }
    void speechAddWord(Speech& sp) {                   // SpeechTextEffect.addWord
        sp.wordTimer = 0.03f;
        const ui::Font fnt = sp.mega ? F_BOLD : F_SMALL;
        const float lh = lineHeight(fnt), gap = textWidth(fnt, " "), wrap = (sp.mega ? 320 : 280) * kBub;
        auto newLine = [&] { sp.line++; for (auto& w : sp.words) w.ty -= lh / 2; };
        std::string w = sp.toks[sp.next++];
        if (w == "NL") { newLine(); sp.lineW = 0; return; }
        float r = 64 / 255.0f, g = r, b = r;           // Color.DARK_GRAY
        if (w.size() > 2 && w[0] == '#') {
            switch (w[1]) { case 'r': r = 1; g = 0.2f; b = 0.3f; break; case 'g': r = 0.3f; g = 1; b = 0.1f; break;
                            case 'b': r = 135 / 255.0f; g = 206 / 255.0f; b = 235 / 255.0f; break; case 'y': r = 239 / 255.0f; g = 200 / 255.0f; b = 81 / 255.0f; break; }
            w = w.substr(2);
        }
        int fx = 0;
        if (w.size() > 2 && w.front() == '@' && w.back() == '@') fx = 1;
        else if (w.size() > 2 && w.front() == '~' && w.back() == '~') fx = 2;
        if (fx) w = w.substr(1, w.size() - 2);
        const float ww = textWidth(fnt, w.c_str());
        float temp;
        if (sp.lineW + ww > wrap) { newLine(); sp.lineW = ww + gap; temp = -sp.lineW / 2; }
        else {
            sp.lineW += ww; temp = -sp.lineW / 2;
            for (auto& o : sp.words) if (o.line == sp.line) { o.tx = sp.ax + temp; temp += textWidth(fnt, o.s.c_str()) + gap; }
            sp.lineW += gap;
        }
        SWord sw; sw.s = w; sw.r = sw.tr = r; sw.g = sw.tg = g; sw.b = sw.tb = b; sw.fx = fx; sw.line = sp.line;
        sw.x = sw.tx = sp.ax + temp; sw.ty = sp.ay + sp.line * lh / 2; sw.y = sw.ty + (sp.fadeIn ? 0 : 20 * kBub);   // BUMP_IN
        sp.words.push_back(sw);
    }
    void tickSpeech() {
        const float dt = 1.0f / 60;
        speechClock++;
        for (size_t i = 0; i < speech.size();) {
            Speech& sp = speech[i];
            sp.scaleT = std::max(0.0f, sp.scaleT - dt);
            sp.wavy += dt * (sp.mega ? 5 : 4);
            sp.dur -= dt;
            sp.a += ((sp.dur > 0.3f ? 1.0f : 0.0f) - sp.a) * std::min(1.0f, dt * 12);
            sp.shadow += (16 - sp.shadow) * std::min(1.0f, dt * 4);
            tickWords(sp, dt, false);
            if (sp.dur < 0) speech.erase(speech.begin() + i); else i++;
        }
    }
    // SpeechTextEffect.update's words: the next one every 0.03 s, SpeechWord.update (x, y lerp 12/s, colour 8/s),
    // fadeOut (to clear black) for the last 0.3 s
    void tickWords(Speech& sp, float dt, bool fade) {
        if ((sp.wordTimer -= dt) < 0 && sp.next < sp.toks.size()) speechAddWord(sp);
        for (auto& w : sp.words) {
            if (sp.dur < 0.3f || fade) { w.tr = w.tg = w.tb = 0; w.ta = 0; }
            const float k = std::min(1.0f, dt * 12), kc = std::min(1.0f, dt * 8);
            w.x += (w.tx - w.x) * k; w.y += (w.ty - w.y) * k;
            w.r += (w.tr - w.r) * kc; w.g += (w.tg - w.g) * kc; w.b += (w.tb - w.b) * kc; w.a += (w.ta - w.a) * kc;
        }
    }
    void drawSpeech() {
        if (speech.empty()) return;
        soft(true);
        C2D_Image im = img(g_sheet, spr::dlg_speech);
        const float iw = im.subtex->width * 2 * kBub, ih = im.subtex->height * 2 * kBub;   // packed at half the game's size
        for (auto& sp : speech) {
            float u = sp.scaleT / 0.3f, sc = 1 + ((sp.mega ? 0.7f : 0.5f) - 1) * (u * u * (3 * u - 2));   // swingIn.apply(1, 0.5 / 0.7, scaleTimer / 0.3)
            const ui::Font fnt = sp.mega ? F_BOLD : F_SMALL;
            float cx = sp.bx, cy = sp.by - std::sin(sp.wavy) * 2 * kBub + 31 * kBub * sc;   // the cut's centre: 31 px under the canvas's
            float w = iw * sc, h = ih * sc, so = sp.shadow * kBub;
            C2D_ImageTint t;
            C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * sp.a / 4)), 1);
            Tex3DS_SubTexture fs = *im.subtex; if (sp.flipX) std::swap(fs.left, fs.right);   // mirrored: the texture's edges swapped
            C2D_Image bim{im.tex, &fs}; const float x0 = cx - w / 2;
            C2D_DrawImageAt(bim, x0 + so, cy - h / 2 + so, 0.83f, &t, sc * 2 * kBub, sc * 2 * kBub);
            C2D_ImageTint t2; C2D_PlainImageTint(&t2, C(204, 230, 230, (u8)(255 * sp.a)), 1);   // (0.8, 0.9, 0.9) on white art: a multiply
            C2D_DrawImageAt(bim, x0, cy - h / 2, 0.831f, &t2, sc * 2 * kBub, sc * 2 * kBub);
            drawWords(sp, fnt, 0.835f);
        }
        soft(false);
    }
    void drawWords(const Speech& sp, ui::Font fnt, float z, bool outline = false) {   // SpeechWord.render
        for (auto& wd : sp.words) {
            if (wd.a < 0.01f) continue;
            u32 col = C((u8)(255 * wd.r), (u8)(255 * wd.g), (u8)(255 * wd.b), (u8)(255 * std::min(1.0f, wd.a)));
            if (!wd.fx) { drawText(fnt, wd.s.c_str(), wd.x, wd.y, z, col, 0, outline); continue; }
            float ox = 0; char ch[5];
            for (size_t j = 0, at = 0; at < wd.s.size(); j++) {   // letter by letter (a UTF-8 one is up to four bytes)
                size_t len = 1; while (len < 4 && at + len < wd.s.size() && (wd.s[at + len] & 0xC0) == 0x80) len++;
                std::memcpy(ch, wd.s.data() + at, len); ch[len] = 0; at += len;
                float dx = 0, dy = 0;
                if (wd.fx == 1) { dx = frand(-2, 2) * kBub; dy = frand(-2, 2) * kBub; }
                else dy = -std::cos(((speechClock * 1000 / 60 + (int)j * 70) / 4 % 360) * 3.14159265f / 180) * 3 * kBub;
                drawText(fnt, ch, wd.x + ox + dx, wd.y + dy, z, col, 0, outline);
                ox += textWidth(fnt, ch);
            }
        }
    }

    void feedNote(const std::string& t, u32 col) {   // (unused: the ledger keeps icons, not notes)
        (void)t; (void)col; return;
    }
    // Turn the events of one step into popups and animations; returns the frames to wait before the next step.
    // The waits follow the original's action durations at 60 Hz, rounded (damage 0.1 s + 0.1 s wait, turn banners ~0.7 s).
    // Fast Mode's shorter VFXActions: the effects whose action the original gives another duration
    static float fastVfx(const Creature* who, Vfx v, float dur, int extra) {
        switch (v) {
        case Vfx::Wait: return std::min(dur, 0.1f);                    // WaitAction: 0.1 s at most
        case Vfx::Blizzard: case Vfx::BloodShot: return 0.25f;
        case Vfx::GrandFinale: return 0.7f;
        case Vfx::FlameBarrier: case Vfx::Offering: case Vfx::ShockWaveRoyal: return 0.1f;
        case Vfx::Devotion: case Vfx::OmegaFlash: case Vfx::GoldenSlash: return 0;
        case Vfx::Bite: return extra == 5 ? 0.1f : dur;                // the Bite card
        case Vfx::SmallLaser: return who && who->id == "Sentry" ? 0.1f : dur;
        case Vfx::ShockWaveGreen: return who && who->isPlayer ? 0.3f : dur;   // Piercing Wail
        case Vfx::ViolentAttack: return extra ? dur : 0;               // Carnage
        case Vfx::Cleave: return dur > 0.15f ? 0 : dur;                // A Thousand Cuts
        case Vfx::Miracle: return extra == 1 ? 0 : dur;                // Follow-Up
        default: return dur;
        }
    }
    int drainEvents() {
        const bool fast = g_opt.fast;                     // Settings.FAST_MODE: the actions' other durations
        int w = 0;
        auto at = [&](int f) { if (f > w) w = f; };
        for (auto& e : c->events) {
            char b[16];
            float x = e.who ? creatureX(e.who) : 200, y = 110;
            switch (e.kind) {
            case CombatEvent::CardPlayed:
                showPlayed(e.value, e.text.c_str());
                if (playedCard && playedCard->def->type == CardType::Attack) startMotion(&c->player, (int)Motion::FastAttack, 0);
                at(8); break;
            case CombatEvent::MonsterMove: {
                const Monster* m = static_cast<const Monster*>(e.who);
                Anim& a = animOf(m); a.acted = true;
                a.intentTarget = 0; a.intentFlashLeft = 60; a.intentFlashSpawn = 0;   // flashIntent
                bool atk = m->intent == Intent::Attack || m->intent == Intent::AttackDefend || m->intent == Intent::AttackBuff || m->intent == Intent::AttackDebuff;
                (void)atk;
                if (enemyPhase) {
                    Ledger& L = ledger[m]; L.acted = true; L.rolled = false; L.fuse = 0; L.seen = 0; ledgerCur = m;
                    L.plan = plannedHit(m);
                }
                if (e.flags > 0 && !m->isDying)          // ShowMoveNameAction -> MoveNameEffect (2.5 s)
                    for (const auto& mt : spr::kMoveText)
                        if (m->id == mt.id && e.flags - 1 < mt.n) addFx(FxMoveName, m, 150, mt.moves[e.flags - 1]);
                if (m->intent != Intent::None) at(fast ? 30 : 90);   // IntentFlashAction: ACTION_DUR_XLONG, 1.5 s (Fast Mode: 0.5), before the move's actions
                break; }
            case CombatEvent::Damage:
                if (enemyPhase && e.who == &c->player && e.src && e.src != &c->player) {
                    Ledger& L = ledger[static_cast<const Monster*>(e.src)];
                    const int soak = std::atoi(e.text.c_str());      // what block took of it
                    L.taken += e.value; L.hits++; L.hitT = 1; if (soak > 0 || (e.flags & CombatEvent::ShowBlocked)) L.blocked = true;
                    L.seen += e.value + soak;
                    if (L.x >= 0 && feedA > 0.3f && (e.value > 0 || soak > 0)) lhits.push_back({L.x, kLedNameY + 26, 0, e.value, soak});   // it flies down to your bar
                }
                { Anim& d = animOf(e.who);
                  if (e.flags & CombatEvent::ShowBlocked) addFx(FxBlocked, e.who, 138, tr("Blocked"));   // 2.3 s
                  // the Blocked Damage option (SHOW_DMG_BLOCK): decrementBlock's BlockedNumberEffect with the block the hit
                  // took, and AbstractMonster.damage's BlockedWordEffect when block took all of it
                  if (g_opt.blocked && !e.text.empty()) addFx(FxBlockedNum, e.who, 138, e.text);
                  if (g_opt.blocked && (e.flags & CombatEvent::AllBlocked)) addFx(FxBlocked, e.who, 138, "Blocked");
                  else if (!(e.flags & CombatEvent::NoNumber)) { std::snprintf(b, sizeof b, "%d", e.value); popup(x, creatureFloor(e.who) - d.top / 2, b, kCream, true); sumDamage(e.who, x, creatureFloor(e.who) - d.top / 2, e.value); }
                  d.hbDelay = 72;                                                    // HEALTH_BAR_PAUSE_DURATION 1.2 s
                  if (e.value > 0) d.shake = 14;
                  if (e.value > 0 && e.src != e.who && d.animY == 0) { d.motion = kStagger; d.animX = 0; d.animT = 0.3f; }   // useStaggerAnimation
                  // decrementBlock: block took some of it (MED shake; lines if block is left); StrikeEffect: the hit
                  const bool absorbed = e.flags & (CombatEvent::BlockHeld | CombatEvent::BlockBroke);
                  if (absorbed) {
                      screenShake(50);
                      if (e.flags & CombatEvent::BlockHeld) { impactBurst(e.who, true); sfx::play("BLOCK_ATTACK"); }   // decrementBlock: block left
                      else sfx::play("BLOCK_BREAK");                                                       // brokeBlock
                  }
                  // a hit weakened to nothing, with no block in its way, is a StrikeEffect too (damage 0)
                  const bool nil = e.value <= 0 && !absorbed && !(e.flags & (CombatEvent::NoNumber | CombatEvent::AllBlocked | CombatEvent::ShowBlocked));
                  if (e.value > 0 || nil) { impactBurst(e.who, false); screenShake(e.value < 5 ? 20 : e.value < 20 ? 50 : 100); }
                  if (e.value > 0 && e.who == &c->player && c->player.currentHealth > 0 && c->player.currentHealth < c->player.maxHealth / 4) {
                      Mvfx f{}; f.kind = 3; f.t = f.dur = 1; f.r = 1; f.g = 0.1f; f.b = 0.05f; mvfx.push_back(f);   // AbstractPlayer.damage: red BorderFlashEffect below 1/4 HP
                  } }
                at(fast ? 8 : 14); break;   // DamageAction (Fast Mode: no wait after): its 0.1 s, then WaitAction(0.1), the same for a monster's hit
            case CombatEvent::Motion: {               // AnimateSlowAttackAction etc.: start the motion, wait out the action
                int m = e.value & 15; float dur = (e.value >> 4) / 100.0f;
                if (fast && m == (int)Motion::SlowAttack) m = (int)Motion::FastAttack;
                startMotion(e.who, m, dur);
                at(m == (int)Motion::SlowAttack ? 30 : m == (int)Motion::Shake ? 6 : 15);   // 0.5 s; AnimateShakeAction 0.1 s; else ACTION_DUR_FAST
                break; }
            case CombatEvent::AttackFx:               // DamageAction: FlashAtkImgEffect on the target, FIRE / POISON tint
                attackFlash(e.who, (AttackEffect)e.value, e.flags & 1); break;
            case CombatEvent::Music:                  // the monsters' CardCrawlGame.music calls
                switch ((MusicOp)e.value) {
                case MusicOp::Unsilence: music::unsilenceBGM(); sfx::ambienceFadeOut(); break;   // every unsilenceBGM is with fadeOutAmbiance
                case MusicOp::TempInstantly: music::playTempBgmInstantly(e.text.c_str()); break;
                case MusicOp::Precache: music::precacheTempBgm(e.text.c_str()); break;
                case MusicOp::PlayPrecached: music::playPrecachedTempBgm(); break;
                case MusicOp::FadeOutTemp: music::fadeOutTempBGM(); break;
                }
                break;
            case CombatEvent::Sfx:                    // SFXAction(key, pitchVariation); flags 1: playA(key, pitchAdjust)
                if (e.flags & 1) sfx::play(e.text.c_str(), 1, 1 + e.value / 100.0f);
                else sfx::playVar(e.text.c_str(), e.value / 100.0f);
                break;
            case CombatEvent::Vfx: {                  // VFXAction: the effect, then the action's duration
                const Vfx v = vfxKind(e.value); float dur = vfxSeconds(e.value);
                vfxExtra = e.flags;
                if (fast) { dur = fastVfx(e.who, v, dur, vfxExtra); if (v == Vfx::Entangle) break; }   // the Slaver's net is not thrown
                if (g_opt.noFx && v == Vfx::BorderFlashGoldenrod) break;   // Miracle's border
                if (v != Vfx::Wait && e.who) startVfx(e.who, v);
                at((int)(dur * 60 + 0.5f)); break; }
            case CombatEvent::Block: {                // AbstractCreature.addBlock
                if (enemyPhase && e.who != &c->player) { Ledger& L = ledger[ledgerCur ? ledgerCur : static_cast<const Monster*>(e.who)]; L.block += e.value; L.blockT = 1; }   // by who gave it (the Shield Gremlin's)
                Anim& d = animOf(e.who);
                attackFlash(e.who, AttackEffect::Shield);   // GainBlockAction: FlashAtkImgEffect SHIELD
                if (e.who->currentBlock == e.value) d.blockPop = 42; else { d.blockScale = 5; d.blockCol[0] = 239 / 255.0f; d.blockCol[1] = 200 / 255.0f; d.blockCol[2] = 81 / 255.0f; }   // GOLD_COLOR
                at(12); break; }
            case CombatEvent::PowerApplied: {   // ApplyPowerAction: the power flashes and its name floats up
                if (e.text == "Negated" || e.text == "Immune") {     // Artifact: flashWithoutSound and NULLIFY_SFX
                    if (e.text == "Negated") sfx::play("NULLIFY_SFX");
                    addFx(FxDebuff, e.who, 120, tr(e.text.c_str())); at(16); break; }
                bool stacked = e.flags & CombatEvent::Stacked, deb = e.flags & CombatEvent::Debuff;
                bool statDown = (e.text == "Strength" || e.text == "Dexterity") && e.value < 0;
                char m[96];
                if (statDown) std::snprintf(m, sizeof m, tr("%s Down"), powerName(e.text));
                else if (stacked && e.value > 0) std::snprintf(m, sizeof m, "+%d %s", e.value, powerName(e.text));
                else std::snprintf(m, sizeof m, "%s", powerName(e.text));
                bool red = statDown || deb;
                powerSfx(e.text, red);                    // flash() -> GainPowerEffect -> playApplyPowerSfx
                addFx(red ? FxDebuff : FxBuff, e.who, 120, m);
                if (enemyPhase && ledgerCur && powerIcon(e.text) >= 0) {
                    auto& pw = ledger[ledgerCur].pows;
                    const int icn = powerIcon(e.text), kind = e.who == &c->player ? 1 : red ? 2 : 0; bool same = false;
                    for (auto& q : pw) if (q.icon == icn && q.kind == kind) { q.amt += e.value; q.pop = 1; same = true; }
                    if (!same && pw.size() < 4) pw.push_back({icn, kind, e.value, 1});
                }
                int ic = powerIcon(e.text);
                if (ic >= 0) { addFx(FxPowerFlash, e.who, 42, {}, powerIconBig(ic)); animOf(e.who).iconFlash.push_back({e.text, 0}); }
                at(fast ? 6 : 16); break; }
            case CombatEvent::PowerRemoved: addFx(FxExpire, e.who, 120, powerName(e.text), powerIconBig(powerIcon(e.text))); at(6); break;
            case CombatEvent::Draw: sfx::play("CARD_DRAW_8", 0.25f, 0.88f); at(fast ? 6 : 12); break;   // onCardDrawOrDiscard: playAV(key, -0.12, 0.25)
                  // DrawCardAction: one card per ACTION_DUR_FASTER (0.2 s)
            case CombatEvent::Discard:                // UseCardAction: the card in use goes to the discard pile (a Soul)
                if (playedHeld && e.value == playedUuid && playedCard) {
                    playedHeld = false;
                    ghosts.push_back(makeSoul(playedCard, 164 + 36 - 40, 56 + 50 - (240 + kScreenGap), 72, 0, 0));
                }
                at(3); break;
            case CombatEvent::Exhaust:                // UseCardAction: the card in use burns where it is (ExhaustCardEffect)
                if (playedHeld && e.value == playedUuid && playedCard) { playedHeld = false; playedBurn = 1; burnAt(200, 106, false, 72); }
                at(8); break;
            case CombatEvent::CardGone:               // a power: ShowCardAction takes it away; a purge: ShowCardAndPoofAction
                if (playedHeld && e.value == playedUuid) {
                    playedHeld = false;
                    if (e.flags & 1) cardPoof(200, 106, 0.785f);
                    else if (playedCard) {                    // hand.empower: Soul.empower flies it into the player
                        sfx::playVar("CARD_POWER_WOOSH", 0.1f);
                        ghosts.push_back(makeSoul(playedCard, 164 + 36 - 40, 56 + 50 - (240 + kScreenGap), 72, 0, 4));
                    }
                }
                at(0); break;
            case CombatEvent::Shuffle: shuffleLeft = std::min(10, (int)c->drawPile.size()); at(24);   // EmptyDeckShuffleAction
                ftTip("SHUFFLE_TIP", spr::kTutShuffleTipLabel[0], spr::kTutShuffleTipText[0], FS_SHUFFLE); break;
            case CombatEvent::Death: {
                Anim& a = animOf(e.who); a.hbDelay = 72; a.deadA = 1; a.deathT = fast ? 1.0f : 1.8f; a.deathA = 1;   // die(): deathTimer += 1.8 (Fast Mode: 1)
                if (!e.who->isPlayer && !e.who->halfDead) {   // Lagavulin.die, and onBossVictoryLogic (the boss room's last one
                    const auto* dm = static_cast<const Monster*>(e.who);   // down, split slimes too): fadeInAmbiance
                    bool left = false;
                    for (auto& m : c->monsters) if (m.get() != dm && !m->isDeadOrEscaped()) left = true;
                    if (dm->id == "Lagavulin" || (curRoom == RoomType::Boss && !left)) sfx::ambience(ambianceKey());
                }
                if (!e.who->isPlayer) charstat::add("ENEMY_KILL");      // AbstractMonster.die: StatsScreen.incrementEnemySlain
                if (!e.who->isPlayer && c->areMonstersBasicallyDead() && playedHeld && playedCard) {   // die(): limbo burns
                    playedHeld = false; playedBurn = 1; burnAt(200, 106, false, 72);
                }
                // the bosses' die(): useFastShakeAnimation(5), screenShake.rumble(4) and onBossVictoryLogic (deathTimer
                // += 1.5, so it holds 1.5 s before it fades): the Slime Boss only when its HP is gone (not when it splits),
                // Deca and Donu only for the second of them; the boss room's last split slime gets the 1.5 s alone; the
                // Collector adds 1.5 s more of its own
                if (!e.who->isPlayer && !e.who->halfDead) {
                    const auto* dm = static_cast<const Monster*>(e.who);
                    bool left = false;
                    for (auto& m : c->monsters) if (m.get() != dm && !m->isDying && !m->isDeadOrEscaped()) left = true;
                    const bool pair = dm->id == "Deca" || dm->id == "Donu";
                    if (dm->type == EnemyType::Boss && dm->currentHealth <= 0 && (!pair || !left)) {
                        if (a.animY == 0) { a.animX = 0; a.animT = 5; a.motion = kFastShake; }
                        rumble(4); a.deathT += fast ? 0.7f : 1.5f;
                        music::silenceTempBgmInstantly(); music::silenceBGMInstantly();
                        sfx::play("BOSS_VICTORY_STINGER");             // onBossVictoryLogic: playBossStinger
                        static const char* const kSt[] = {"STS_BossVictoryStinger_1_v3_MUSIC", "STS_BossVictoryStinger_2_v3_MUSIC", "STS_BossVictoryStinger_3_v3_MUSIC", "STS_BossVictoryStinger_4_v3_MUSIC"};
                        music::playTempBgmInstantly(inEnding() ? "STS_EndingStinger_v1" : kSt[std::rand() % 4], false);
                        if (dm->id == "TheCollector") a.deathT += 1.5f;
                    } else if (curRoom == RoomType::Boss && !left && dm->id.find("Slime") != std::string::npos) a.deathT += fast ? 0.7f : 1.5f;
                }
                if (a.st && (e.who->id == "Cultist" || e.who->id == "Looter" || e.who->id == "Mugger" ||
                             e.who->id == "Centurion" || e.who->id == "Healer")) a.st->timeScale = 0.1f;   // their die()
                // die()'s last words: Cultist if it said line 0, Looter 30% of the time (MathUtils: not a game
                // stream); deathTimer += 1.5 s, so it stays 1.5 s longer before it fades
                bool said = std::find(saidPower.begin(), saidPower.end(), e.who) != saidPower.end();
                if (e.who->id == "Cultist" && said) { speak(e.who, dialogLine("Cultist", 2), 2.5f); a.deathT += 1.5f; }
                if (e.who->id == "Looter" && frand(0, 1) < 0.3f) { speak(e.who, dialogLine("Looter", 1), 2.0f); if (!fast) a.deathT += 1.5f; }
                dollMake(e.who); at(0); break; }   // dying holds no action: the battle's end waits for the fade instead (deathsDone)
            case CombatEvent::RelicFlash: case CombatEvent::RelicAbove: relicEvent(e); break;
            case CombatEvent::Talk: {                 // TalkAction: the bubble, then the action's duration
                int line = (int8_t)(e.value & 0xFF); float dur = ((e.value >> 8) & 0xFFF) / 100.0f, bub = (e.value >> 20) / 100.0f;
                if (e.flags & CombatEvent::TextAbove) {   // TextAboveCreatureAction: TextAboveCreatureEffect, then 0.2 s
                    const char* t = (e.flags & CombatEvent::CreatureText) ? (line >= 0 && line < 6 ? spr::kCreatureText[line] : nullptr) : dialogLine(e.who->id, line);
                    if (t) addFx(FxTextAbove, e.who, 132, t);
                    at((int)(dur * 60 + 0.5f)); break;
                }
                if (line == 127) {                    // a line of its own (the Giant Head's countdown)
                    speak(e.who, e.text.c_str(), bub, (e.flags & CombatEvent::Shout) != 0);
                    at((int)(dur * 60 + 0.5f)); break;
                }
                if (line < 0) {                       // Cultist: temp = MathUtils.random(1, 10); < 4 line 0 (saidPower), < 7 line 1
                    if (fast) break;                  // Cultist(): talky off
                    int temp = 1 + std::rand() % 10;
                    if (temp >= 7) break;
                    line = temp < 4 ? 0 : 1;
                    if (line == 0) saidPower.push_back(e.who);
                }
                speak(e.who, dialogLine(e.text.empty() ? e.who->id : e.text, line), bub, (e.flags & CombatEvent::Shout) != 0);
                at(fast ? 30 : (int)(dur * 60 + 0.5f)); break; }
            case CombatEvent::Animate: playAnimation(e.who, e.text, e.value / 100.0f); break;
            case CombatEvent::EnemyTurn: startBanner(3); enemyPhase = true; ledger.clear(); ledgerCur = nullptr; lhits.clear(); lembers.clear(); hpAt0 = c->player.currentHealth; ledHp = (float)hpAt0; at(fast ? 25 : 50); break;
            case CombatEvent::MoveSet: if (enemyPhase && e.who) { Ledger& L = ledger[static_cast<const Monster*>(e.who)]; L.rolled = true; } break;
            case CombatEvent::TurnStart: refreshEnergy(); for (auto& a : anims) a.second.acted = false; startBanner(c->turn <= 1 ? 1 : 2); enemyPhase = false;
                if (c->turn <= 1 && !battleStarted) {   // BattleStartEffect's first update: showHealthBar on everyone
                    battleStarted = true;
                    for (auto& a : anims) a.second.hbShow = 42;
                }
                // showIntent -> createIntent: PlayerTurnEffect does it at once; BattleStartEffect once "Player Turn" slides in
                for (auto& a : anims) { a.second.intentA = 0; a.second.intentTarget = c->turn <= 1 ? 0 : 1; a.second.ipTimer = 0.5f; }
                // turn 1: GainEnergyAndEnableControlsAction runs next (its wait comes as a Vfx Wait); later turns:
                // the draw's first 0.2 s tick (DrawCardAction, ACTION_DUR_FASTER)
                at(c->turn <= 1 ? 0 : fast ? 6 : 12); break;
            case CombatEvent::CardCreated: showCreated(e.value, e.flags & 1, e.flags & 3); at(fast ? 15 : 20); break;
            case CombatEvent::OrbChannel:             // playChannelSFX: ORB_<KIND>_CHANNEL, pitch +-0.1
                { std::string k = "ORB_" + e.text + "_CHANNEL"; for (char& ch : k) ch = (char)std::toupper((unsigned char)ch); sfx::playVar(k.c_str(), 0.1f); }
                at(0); break;
            case CombatEvent::OrbAnimate:             // triggerEvokeAnimation: ORB_<KIND>_EVOKE and the activate effect
                { std::string k = "ORB_" + e.text + "_EVOKE"; for (char& ch : k) ch = (char)std::toupper((unsigned char)ch); sfx::playVar(k.c_str(), 0.1f); }
                orbActivate(e.value); at(0); break;
            case CombatEvent::OrbFlare: orbFlare(e.value); at(0); break;
            case CombatEvent::OrbSlots: if (e.flags & 1) sfx::playVar("ORB_SLOT_GAIN", 0.1f); at(0); break;
            case CombatEvent::OrbEvoke: at(0); break;  // the orb leaves its slot; the rest slide along (tickOrbs)
            case CombatEvent::Downed: dollMake(e.who); at(0); break;
            case CombatEvent::DeckUpgrade:                            // Lesson Learned: UpgradeShineEffect, ShowCardBrieflyEffect
                if (const CardDef* d = findCardDef(e.text.c_str())) {
                    ghosts.push_back(makeSoul(c->makeCard(d, 1), 200, 120, 96 * 0.75f, 0, 3)); upgradeShine(200, 120);
                }
                break;
            case CombatEvent::StanceChange: enterStance((Stance)e.flags, (Stance)e.value); at(0); break;
            case CombatEvent::ToDrawPile:   // CardGroup.moveToDeck: its soul flies from the discard pile to the draw pile
                if (playedHeld && e.value == playedUuid && playedCard) {   // Rebound: the card in use goes on top of the draw pile
                    playedHeld = false;
                    ghosts.push_back(makeSoul(playedCard, 164 + 36 - 40, 56 + 50 - (240 + kScreenGap), 72, 0, 1));
                    at(6); break;
                }
                for (Card* k : c->drawPile) if ((int)k->uuid == e.value) { ghosts.push_back(makeSoul(k, kDiscCX, kDiscCY, 72 * 0.12f / 0.75f, 0, 1)); break; }
                at(6); break;
            case CombatEvent::Spawn: at(fast ? 15 : 20); break;
            case CombatEvent::Upgraded:                               // superFlash: the hand redraws the card upgraded, flashing
                for (Card* k : c->hand) if ((int)k->uuid == e.value) flashCard(k, e.flags ? C(255, 215, 0) : C(255, 204, 51), true);
                at(6); break;
            case CombatEvent::ToDeck:                                 // AddCardToDeckAction: ShowCardAndObtainEffect into the run's deck
                obtainMade(findCardDef(e.text.c_str()), false, 200); at(30); break;
            case CombatEvent::ToHand:                                 // Exhume, MakeTempCardInHand (0.8 s wait queued by the action);
                if (e.flags & 1) {                                    // flags 1: PlayTopCardAction shows the draw pile's top card
                    showPlayed(e.value, nullptr);
                }
                at(6); break;
            case CombatEvent::Thought:                // ThoughtBubble; an empty text with value 100 + i: AbstractPlayer.MSG[i]
                thoughtText = e.text.empty() && e.value >= 100 && e.value - 100 < (int)(sizeof spr::kPlayerTips / sizeof *spr::kPlayerTips) ? spr::kPlayerTips[e.value - 100] : e.text;
                say(thoughtText.c_str()); at(6); break;
            case CombatEvent::Heal:
                if (e.flags & CombatEvent::RegenTint) { Anim& a = animOf(e.who); a.tintT = 1; a.tintC[0] = 0.5f; a.tintC[1] = 1; a.tintC[2] = 0; }   // CHARTREUSE -> WHITE
                if (e.value > 0) healFx(creatureX(e.who), creatureFloor(e.who) - animOf(e.who).top / 2, e.value, e.who->isPlayer);
                at(fast ? 15 : 20); break;
            case CombatEvent::PotionUsed:
                if (e.flags & CombatEvent::NoNumber) {             // Fairy in a Bottle on death: flash() (FlashPotionEffect
                    int s = e.value;                               // draws the potion itself), destroyPotion
                    if (s >= 0 && s < kMaxPotionSlots) if (const PotionText* pt = potionText(findPotion(e.text.c_str()))) {
                        potFlash[s] = 1; potFlashSpr[s] = pt->sprS; iconPop[potIcon(s)] = 1.3f; potLeave.push_back({pt->sprS, s, 0}); }
                }
                at(10); break;
            case CombatEvent::PowerFlash: {                       // AbstractPower.flash: GainPowerEffect + FlashPowerEffect
                if (e.value) powerSfx(e.text, e.flags & CombatEvent::Debuff);
                int ic = powerIcon(e.text);
                if (ic >= 0) { addFx(FxPowerFlash, e.who, 42, {}, powerIconBig(ic)); animOf(e.who).iconFlash.push_back({e.text, 0}); }
                break; }
            case CombatEvent::PotionObtained:                          // ObtainPotionAction: flash, playPotionSound
                if (e.value >= 0 && e.value < kMaxPotionSlots) { potFlash[e.value] = 1; playPotionSound(); }
                at(6); break;
            case CombatEvent::Escape:
                if (e.who == &c->player) { at(0); break; }   // Smoke Bomb: the run starts with SmokeBombEffect (startVfx)
                animOf(e.who).escT = 0; at(30); break;   // EscapeAction: 0.5 s; escape(): off to the right for 3 s
            case CombatEvent::GoldGained: if (e.src) coinsBetween(e.value, e.src, &c->player); else sfx::play("GOLD_GAIN"); run.tally.goldGained += e.value; at(0); break;   // GreedAction: gainGold (GainPennyEffect)
            case CombatEvent::GoldLost: sfx::play("GOLD_JINGLE"); if (e.src) coinsBetween(e.value, &c->player, e.src);   // stealGold: a GainPennyEffect a coin
                if (enemyPhase && ledgerCur) ledger[ledgerCur].gold += e.value;
                at(16); break;                                                    // DamageAction.stealGold: no text
            }
        }
        c->events.clear();
        return w;
    }

    // Once per frame: wait out the current action's time, then advance until something visible happens.
    void pump() {
        PROF("pump");
        prefetchTick();
        if (roomless) return;                // no fight before the first room
        if (focus >= (int)c->hand.size()) focus = c->hand.empty() ? 0 : (int)c->hand.size() - 1;
        if (selected >= (int)c->hand.size()) selected = -1;
        for (const char* k : c->achieved) ach::unlock(k);
        c->achieved.clear();
        if (wait > 0) { wait--; return; }
        if (dollWait()) return;
        for (int guard = 0; guard < 500; guard++) {
            idle = !c->advance();
            if (!c->events.empty()) { wait = drainEvents(); return; }
            if (idle) { openCombatChoice(); return; }
        }
    }

    // An action waiting on a card pick (Headbutt's DiscardPileToTopOfDeckAction): AbstractDungeon.gridSelectScreen.open
    // over the pile, the pick handed back as the action's selectedCards.
    void openCombatChoice() {
        if (!c->choice.open || c->choice.answered || viewPile == 5) return;
        GridSel g; g.tip = c->choice.tip == "@BetterToHand0" ? std::string(spr::kBetterToHandText[0])
            : c->choice.tip == "@BetterToHandN" ? spr::kBetterToHandText[1] + std::to_string(c->choice.need) + spr::kBetterToHandText[2]
            : c->choice.tip == "@Omniscience" ? std::string(spr::kWishText[0])   // WishAction's
            : c->choice.tip == "@Scry" ? std::string(spr::kReprogramText[0]) : c->choice.tip; g.need = c->choice.need; g.canCancel = c->choice.canCancel; g.pool = c->choice.from;
        g.anyNumber = c->choice.anyNumber;
        g.fromHand = c->choice.fromHand;
        for (int i = 0; i < (int)g.pool.size(); i++) g.offer.push_back(i);
        auto pool = g.pool;
        g.done = [this, pool](const std::vector<int>& p) {
            c->choice.picked.clear(); for (int d : p) if (d >= 0 && d < (int)pool.size()) c->choice.picked.push_back(pool[d]);
            c->choice.answered = true; idle = false; };
        g.cancelled = [this]() { c->choice.picked.clear(); c->choice.answered = true; idle = false; };
        openGridSelect(std::move(g));
    }
    std::vector<Monster*> living() const {
        std::vector<Monster*> v; for (auto& m : c->monsters) if (!m->isDeadOrEscaped()) v.push_back(m.get()); return v;
    }

    // A card was chosen to be played: pick a target when it needs one, otherwise play it.
    void tryPlay(int i) {
        if (i < 0 || i >= (int)c->hand.size()) return;
        Card* card = c->hand[i];
        if (!card->hasEnoughEnergy(*c)) { refuse(card); selected = -1; return; }
        bool needsTarget = card->target == CardTarget::Enemy || card->target == CardTarget::SelfAndEnemy;
        auto alive = living();
        if (needsTarget && alive.size() > 1) { selected = i; targeting = true; if (target >= (int)alive.size()) target = 0; return; }
        playNow(i, needsTarget ? alive.empty() ? nullptr : alive[0] : nullptr);
    }
    void refuse(const Card* card) {               // the thought bubble, then energyTip whatever the reason was
        sfx::play("CARD_REJECT");
        cantUseLine = cantUseText(card); say(cantUseLine.c_str());
        energyTip(card);
    }
    std::string cantUseLine;
    void playNow(int i, Monster* m) {
        playedPtr = c->hand[i];
        bool attack = c->hand[i]->type == CardType::Attack;
        if (!c->play(i, m)) { sfx::play("CARD_REJECT"); say(c->player.powerAmount("Entangled") != 0 && attack ? spr::kCantUse[1] : spr::kCantUse[3]); }
        selected = -1; targeting = false; idle = false;
    }

    void endTurn() { selected = -1; targeting = false; c->endTurn(); idle = false; sfx::play("END_TURN"); }   // EndTurnButton.disable(true)

    // Hand geometry on the bottom screen.
    // A card parked on the top screen leaves the hand's layout (AbstractPlayer: hand.refreshHandLayout()).
    int aimIdx() const { if (!aimCard) return -1; for (int i = 0; i < (int)c->hand.size(); i++) if (c->hand[i] == aimCard) return i; return -1; }
    // The hand at rest, as CardGroup.refreshHandLayout fans it: angles over 50 - (10 - n) * 5 degrees, the cards sinking
    // toward the ends (sinkStart 80, sinkRange 300, the game's per-size tweaks), x from the game's IMG_WIDTH_S tables.
    // Sizes are the game's at 0.32 px a 1080p px (a 72 px card is drawScale 0.75), so cards rest low with their
    // name and art showing, as in the game; the x step shrinks with the hand so the fan stays between the pile corners
    // (the game's screen is six times as wide as ours).
    static void restLayout(int n, int i, float& cx, float& cy, float& deg) {
        static const float xs[11][10] = {{0}, {0}, {-0.47f, 0.53f}, {-0.9f, 0, 0.9f}, {-1.36f, -0.46f, 0.46f, 1.36f},
            {-1.7f, -0.9f, 0, 0.9f, 1.7f}, {-2.1f, -1.3f, -0.43f, 0.43f, 1.3f, 2.1f}, {-2.4f, -1.7f, -0.9f, 0, 0.9f, 1.7f, 2.4f},
            {-2.5f, -1.82f, -1.1f, -0.38f, 0.38f, 1.1f, 1.77f, 2.5f}, {-2.8f, -2.2f, -1.53f, -0.8f, 0, 0.8f, 1.53f, 2.2f, 2.8f},
            {-2.9f, -2.4f, -1.8f, -1.1f, -0.4f, 0.4f, 1.1f, 1.8f, 2.4f, 2.9f}};
        static const float ya[11][10] = {{0}, {0}, {0}, {20, 0, 20}, {0, -10, -10, 0}, {25, 0, -10, 0, 25}, {10, 0, 0, 0, 0, 10},
            {25, 18, 0, -6, 0, 18, 25}, {0, 10, 0, 0, 0, 0, 10, 0}, {0, 22, 18, 12, 0, 12, 18, 22, 0}, {0, 20, 17, 12, 5, 5, 12, 17, 20, 0}};
        int m = std::min(n, 10), k = std::min(i, 9);
        float range = 50.0f - (10 - m) * 5.0f, inc = range / m;
        deg = range / 2 - inc * k - inc / 2;
        int middle = m / 2, t = k - middle;
        if (t >= 0) { if (m % 2 == 0) t = -(t + 1); else t = -t; }
        if (m % 2 == 0) t++;
        t = (int)(t * 1.7f);
        float ty = 80 + 300.0f / m / 2 * t + ya[m][k];
        float edge = std::max(std::fabs(xs[m][0]), std::fabs(xs[m][m - 1]));
        float u = edge > 0 ? std::min(67.2f, 82.0f / edge) : 67.2f;
        cx = 160 + xs[m][k] * u; cy = 232 - ty * 0.32f;   // 8 px above the game's sink, so the art shows
    }
    // Where card i goes: rest in the fan; the focused card upright at full size (AbstractCard.hover: drawScale 1,
    // HOVER_CARD_Y_POSITION 210 -> centre 67 px above the bottom) with CardGroup.hoverCardPush moving the others aside
    // (0.4 card widths, 0.2 with two cards, 0.27 with three or four, a quarter as much each card further out); a card
    // picked with A a little higher; the aimed card held upright in the middle while the fan closes up behind it.
    struct Slot { float cx, cy, w, ang; };
    static constexpr float kHoverW = 96;
    bool popped(int i) const { return i == focus || i == selected; }
    Slot slot(int i) const {
        int n = (int)c->hand.size(), a = aimIdx();
        if (i == a) return {160, 173, kHoverW, 0};
        int m = n - (a >= 0 ? 1 : 0), j = (a >= 0 && i > a) ? i - 1 : i;
        Slot s{160, 214, 72, 0};
        if (m <= 0) return s;
        float deg; restLayout(m, j, s.cx, s.cy, deg); s.ang = -deg * 3.14159265f / 180;
        if (popped(i)) {
            s.w = kHoverW; s.ang = 0; s.cy = i == selected ? 160 : 173;
            // clear of the pile corners (and the exhaust count), so their counts stay in view
            s.cx = std::max(kDrawCX + 20 + kHoverW / 2, std::min(kExhCX - 14 - kHoverW / 2, s.cx));
        } else if (m > 1 && focus >= 0 && focus < n && focus != a) {
            int f = (a >= 0 && focus > a) ? focus - 1 : focus;
            float amt = m == 2 ? 0.2f : m <= 4 ? 0.27f : 0.4f;
            for (int k = 1; k < std::abs(j - f); k++) amt *= 0.25f;
            s.cx += (j > f ? 1 : -1) * 72 * amt;
        }
        return s;
    }
    // Is (px, py) on the card in slot s (turned with it)?
    static bool onSlot(const Slot& s, float px, float py) {
        float dx = px - s.cx, dy = py - s.cy, ca = std::cos(-s.ang), sa = std::sin(-s.ang);
        float lx = dx * ca - dy * sa, ly = dx * sa + dy * ca;
        return std::fabs(lx) < s.w / 2 && std::fabs(ly) < s.w * 101 / 72 / 2;
    }
    int cardAt(int px, int py) const {   // the card under the stylus: the popped one first, then later over earlier
        if (enemyShow()) return -1;       // waiting under the edge
        int n = (int)c->hand.size();
        if (selected >= 0 && selected < n && onSlot(slot(selected), px, py)) return selected;
        if (focus < n && onSlot(slot(focus), px, py)) return focus;
        for (int i = n - 1; i >= 0; i--) if (onSlot(slot(i), px, py)) return i;
        return -1;
    }
    bool onEndTurn(int px, int py) const { return px >= endX && px < endX + 90 && py >= kEndY - 2 && py < kEndY + 46; }

    bool needsTarget(const Card* k) const { return k->target == CardTarget::Enemy || k->target == CardTarget::SelfAndEnemy; }
    // The aim zone (the bottom screen above the hand) maps onto the top screen's field: x stretched 320 -> 400, y from
    // the top of the zone (the back of the room) down to its edge (just above the parked card).
    static void aimPoint(float tx, float ty, float& ax, float& ay) { ax = tx * 400.0f / 320; ay = 30 + ty * 175.0f / kDropY; }
    static void aimInverse(float ax, float ay, float& tx, float& ty) { tx = ax * 320.0f / 400; ty = (ay - 30) * kDropY / 175.0f; }
    // A monster's hitbox for aiming: its idle bounds around the feet, widened a little so "near" counts.
    // The monster's hitbox (its body from the floor up), with no margin: the arrow points where the stylus is, and a
    // monster is aimed at only while the point is on it (AbstractPlayer.updateTargetArrowWithKeyboard / hb.hovered).
    bool overMonster(const Monster* m, float ax, float ay) {
        Anim& am = skeletonFor(m);
        float cx = creatureX(m), fl = creatureFloor(m);
        return ax >= cx - std::max(am.left, 14.0f) && ax <= cx + std::max(am.right, 14.0f) && ay >= fl - am.top && ay <= fl;
    }
    void cancelDrag() { touchCard = -1; dragging = aimTouch = false; hover = -1; }

    // ---- the top bar's buttons -------------------------------------------------------------------------------------
    // Potions: a tap on a filled slot (or X, then the D-pad and A) opens the game's pop-up under it; its top half
    // drinks or throws, the bottom half discards. A thrown potion that needs a target is aimed like a card: the arrow
    // leaves the slot, the stylus or D-pad picks the monster, A or a release over it throws. Opening is always allowed;
    // using waits for the player's turn with nothing playing out (AbstractPotion.canUse).
    static constexpr float kPotPopY = 22;
    float potPopX(int slot) const { return std::min(258.0f, std::max(62.0f, potX(slot) + 11)); }
    int potHalf(int slot, int px, int py) const {
        float cx = potPopX(slot);
        if (px < cx - 52 || px > cx + 52) return -1;
        if (py >= kPotPopY + 12 && py < kPotPopY + 56) return 0;
        if (py >= kPotPopY + 56 && py < kPotPopY + 92) return 1;
        return -1;
    }
    // a fight is on: the room's monsters are not all dead and it hasn't been fled (RoomPhase.COMBAT)
    bool fighting() const { return c && !roomless && c->outcome() == Combat::Outcome::Ongoing; }
    bool canUsePotionNow() const {                       // the open potion's own canUse (Fairy never, Smoke Bomb not vs bosses)
        int s = potOpen >= 0 ? potOpen : potAim;
        if (!fighting()) return s >= 0 && s < kMaxPotionSlots && potions[s] && canUsePotionOutside(*potions[s], roomUi && roomUi->noPotions());
        if (s >= 0 && s < kMaxPotionSlots && potions[s]) return ready() && canUsePotion(*c, *potions[s]);
        return ready() && canUsePotion(*c);
    }
    // PotionPopUp's canUse: true while the turn's actions still play out. The use then waits for them (tickPotionQueue)
    bool potionLit(int s) const { return s >= 0 && s < kMaxPotionSlots && potions[s] && (fighting() ? canQueuePotion(*c, *potions[s]) : canUsePotionOutside(*potions[s], roomUi && roomUi->noPotions())); }
    int potQ = -1; const PotionDef* potQDef = nullptr; Monster* potQAt = nullptr;
    void usePotionSoon(int slot, Monster* m) {
        if (!fighting() || ready()) { usePotionAt(slot, m); return; }
        potQ = slot; potQDef = potions[slot]; potQAt = m; potOpen = potAim = -1; potTouch = false; hover = -1;
    }
    void tickPotionQueue() {
        if (potQ < 0) return;
        bool there = !potQAt; if (potQAt) for (Monster* m : living()) there |= m == potQAt;
        if (!there || potions[potQ] != potQDef || !potionLit(potQ) || !fighting()) { potQ = -1; return; }
        if (!ready() || !canUsePotion(*c, *potQDef)) return;
        const int s = potQ; potQ = -1; usePotionAt(s, potQAt);
    }
    // the core's view of the belt (Fairy in a Bottle, Entropic Brew) and the run's potionRng
    void syncBelt() { g_costFight = fighting() ? c.get() : nullptr; if (c) { c->cardRng = &run.cardRng; c->belt = potions; c->beltSlots = potSlots(); c->potionRng = &potionRng; } }
    void usePotionAt(int slot, Monster* m) {
        const PotionDef* p = potions[slot];
        if (p && !fighting()) {                                   // out of combat: use() acts at once, no actions
            syncBelt();
            potionGone(slot); potions[slot] = nullptr;
            if (usePotionOutside(*c, *p)) {
                sfx::play("POTION_1"); iconPop[potIcon(slot)] = 1.3f;
                run.hp = c->player.currentHealth; run.maxHp = c->player.maxHealth;
                drainEvents();                                    // the heal's number, Entropic's flashes, Toy Ornithopter
            } else { potions[slot] = p; if (!potLeave.empty()) potLeave.pop_back(); }
            potOpen = potAim = -1; potTouch = false; hover = -1;
            return;
        }
        if (p) {
            syncBelt();
            potionGone(slot); potions[slot] = nullptr;           // destroyPotion empties the slot before the queued
            if (usePotion(*c, *p, m)) {                           // actions run (Entropic Brew refills it)
                if (!p->targetRequired) sfx::play("POTION_1");    // PotionPopUp: the untargeted use's sound
                idle = false; iconPop[potIcon(slot)] = 1.3f;
            } else { potions[slot] = p; if (!potLeave.empty()) potLeave.pop_back(); }
        }
        potOpen = potAim = -1; potTouch = false; hover = -1;
    }
    void potionChoose(int slot, int half) {
        const PotionDef* p = potions[slot];
        if (!p) { potOpen = -1; return; }
        if (half == 1 && roomUi && roomUi->noPotions()) return;   // canDiscard: not in front of Ranwid (We Meet Again)
        if (half == 1) { sfx::play("POTION_DROP_2"); potionGone(slot); potions[slot] = nullptr; potOpen = -1; return; }   // discard: TopPanel.destroyPotion
        if (!potionLit(slot)) {                          // PotionPopUp: the greyed option does nothing
            if (!std::strcmp(p->id, "SmokeBomb") && fighting()) for (auto& m : c->monsters) if (m->hasPower("BackAttack")) {   // SmokeBomb.canUse: "I'm Surrounded!"
                say(tr("I'm Surrounded!")); break; }
            return;
        }
        if (p->targetRequired) {
            potAim = slot; potOpen = -1; target = 0; arrowFresh = true; selected = -1; targeting = false; cancelDrag();
            return;
        }
        usePotionSoon(slot, nullptr);
    }
    void openPotion(int slot) { sfx::playVar(std::rand() & 1 ? "POTION_1" : "POTION_3", 0.1f); potOpen = slot; potSel = potionLit(slot) ? 0 : 1; barFocus = -1; selected = -1; targeting = false; cancelDrag(); }
    bool potionInput(u32 down, u32 up, u32 held) {
        touchPosition t; hidTouchRead(&t);
        tickPotionQueue();
        if (potAim >= 0) {                                    // aiming a thrown potion
            auto alive = living();
            if (alive.empty() || !potions[potAim] || c->outcome() != Combat::Outcome::Ongoing) { potAim = -1; potTouch = false; return false; }
            if (down & KEY_TOUCH) { potTouch = true; lastTouch = t; return true; }
            if ((held & KEY_TOUCH) && potTouch) { lastTouch = t; return true; }
            if ((up & KEY_TOUCH) && potTouch) {               // released: over a monster throws, anywhere else cancels
                potTouch = false; int h = hover;
                if (h >= 0 && h < (int)alive.size() && potionLit(potAim)) usePotionSoon(potAim, alive[h]); else { potAim = -1; hover = -1; }
                return true;
            }
            if (down & (KEY_DLEFT | KEY_DUP)) target = (target + (int)alive.size() - 1) % (int)alive.size();
            if (down & (KEY_DRIGHT | KEY_DDOWN)) target = (target + 1) % (int)alive.size();
            if ((down & KEY_A) && potionLit(potAim)) usePotionSoon(potAim, alive[std::min(target, (int)alive.size() - 1)]);
            if (down & (KEY_B | KEY_X)) { potAim = -1; hover = -1; }
            return true;
        }
        if (potOpen >= 0) {                                   // the pop-up
            if (!potions[potOpen]) { potOpen = -1; return false; }
            if (down & (KEY_DUP | KEY_DDOWN)) potSel = potSel && potionLit(potOpen) ? 0 : 1;   // a greyed Drink can't be stepped to
            if (down & (KEY_DLEFT | KEY_DRIGHT)) {            // the next filled slot that way
                int d = (down & KEY_DLEFT) ? -1 : 1;
                for (int k = 1; k < potSlots(); k++) { int j = (potOpen + d * k + potSlots()) % potSlots(); if (potions[j]) { openPotion(j); break; } }
            }
            if (down & KEY_A) { potionChoose(potOpen, potSel); return true; }
            if (down & (KEY_B | KEY_X)) { potOpen = -1; return true; }
            if (down & KEY_TOUCH) {
                int h = potHalf(potOpen, t.px, t.py), ic = iconAt(t.px, t.py);
                if (h >= 0) { potSel = h; potionChoose(potOpen, h); }
                else if (iconPot(ic) >= 0 && potions[iconPot(ic)] && iconPot(ic) != potOpen) openPotion(iconPot(ic));
                else potOpen = -1;                            // a click off the pop-up closes it
                return true;
            }
            return true;
        }
        if (barFocus >= 0) {                                  // X: the top bar under the D-pad
            // the icons left to right: the potion slots (icons 0-2, then 6-7 with Potion Belt), deck (3), map (4)
            std::vector<int> order; for (int k = 0; k < potSlots(); k++) if (potions[k]) order.push_back(potIcon(k));
            order.push_back(3); order.push_back(4); order.push_back(5);
            if (down & (KEY_DLEFT | KEY_DRIGHT)) {
                int d = (down & KEY_DLEFT) ? -1 : 1, n = (int)order.size();
                int at = (int)(std::find(order.begin(), order.end(), barFocus) - order.begin());
                if (at < n) barFocus = order[(at + d + n) % n];
            }
            if (down & KEY_A) {
                int f = barFocus; barFocus = -1;
                if (iconPot(f) >= 0) openPotion(iconPot(f)); else if (f == 5) { iconPop[5] = 1.2f; if (canOpenSettings()) openSettings(); } else openView(f == 3 ? 1 : 4);
                return true;
            }
            if (down & (KEY_B | KEY_X)) barFocus = -1;
            return !(down & KEY_TOUCH);
        }
        if (down & KEY_X) {
            if (touchCard >= 0) return false;
            barFocus = 3; for (int i = 0; i < potSlots(); i++) if (potions[i]) { barFocus = potIcon(i); break; }
            selected = -1; targeting = false;
            return true;
        }
        if (down & KEY_TOUCH) {
            int ic = iconAt(t.px, t.py);
            if (iconPot(ic) >= 0) { iconPop[ic] = 1.2f; if (potions[iconPot(ic)]) openPotion(iconPot(ic)); cancelDrag(); return true; }
        }
        return false;
    }
    // Deck (MasterDeckViewScreen), draw / discard pile (DrawPileViewScreen, DiscardPileViewScreen) and map
    // (DungeonMapScreen, view only in combat as in the game): opened from the top bar or by tapping a pile; B, the
    // Return button or the same button again closes it.
    // CancelButton at 0.375 (192 x 96), flush with the bottom-left corner as the game shows it (SHOW_X 256, DRAW_Y
    // 128 for a 512 x 256 canvas); its label centred 90 px in and 71 px down the canvas (SHOW_X + TEXT_OFFSET_X - 30,
    // DRAW_Y + TEXT_OFFSET_Y), on the ribbon's body; the hitbox 300 x 100 round (150, 188) from the corner.
    static constexpr float kRetK = 0.375f, kRetX = 0, kRetDrop = 34, kRetY = 240 - 256 * kRetK + kRetDrop;   // 34 px under the game's place: near the bottom edge, off the grid
    // the ribbon's drawn art (wider and lower than its hitbox): taps there go to nothing under it
    static bool overRet(int px, int py) { return px < 128 && py > 192; }
    static bool onReturn(int px, int py, float dy = 0) { return std::fabs(px - 150 * kRetK) < 150 * kRetK && std::fabs(py - (240 - 188 * kRetK + kRetDrop + dy)) < 50 * kRetK; }
    // CancelButton: slides in from 400 px left (lerp 9/s, snapping within the UI threshold), shadow, then the outline
    // in gold whose alpha pulses |cos(3t)| / 2 + 0.3, then the ribbon; its label centred 136 px left of SHOW_X and
    // 57 px over DRAW_Y (120 px in, 71 px down the 512 x 256 art) in LIGHT_YELLOW, light grey while pressed.
    float retX = -400 * kRetK, retGlow = 0; bool retPress = false;
    // hide: CancelButton.hide(), sliding back out to HIDE_X (SHOW_X - 400) at the same lerp, while its screen closes
    void returnButton(float z, const char* label = tr("Return"), float dy = 0, bool hide = false) {   // dy: lower still (the pause menu)
        const float tx = hide ? -400 * kRetK : 0;
        retX = std::fabs(retX - tx) < 0.5f ? tx : ease::follow(retX, tx, 9.0f / 60);
        retGlow += 3.0f / 60;
        float x = kRetX + retX, ga = std::fabs(std::cos(retGlow)) / 2 + 0.3f;
        const float y = kRetY + dy + 21 * kRetK;         // the packed layers start 21 px down the canvas
        draw(g_sheet, spr::ui_cancel_shadow, x, y, z);
        C2D_ImageTint t; C2D_PlainImageTint(&t, (kGold & 0x00FFFFFF) | ((u32)(255 * ga) << 24), 1);
        C2D_DrawImageAt(img(g_sheet, spr::ui_cancel_outline), x, y, z + 0.0002f, &t, 1, 1);
        draw(g_sheet, spr::ui_cancel, x, y, z + 0.0004f);
        ui::Fit fit(F_REG, label, 84);
        ringInk(F_REG, label, x + 120 * kRetK, kRetY + dy + 71 * kRetK, z + 0.0006f, retPress ? C(191, 191, 191) : C(255, 237, 167), kRingLabel);   // buttonLabelFont
    }
    // ======== GridCardSelectScreen: pick cards from the deck (Smith, card removal, transforms, the shrines). The
    // touch screen is the pile view's grid: tap a card to pick it (again to drop it, when several are wanted). Once
    // enough are picked the top screen shows the confirm view, as confirmScreenUp does: for an upgrade the card and its
    // upgraded copy with the campfire's arrow between, else the picked cards large; Confirm (bottom right, the
    // GridSelectConfirmButton) finishes, Cancel / B goes back to the grid, or leaves when the caller allows.
    struct GridSel {
        std::string tip;                   // tipMsg, e.g. "Choose a card to Upgrade."
        std::vector<int> offer;            // indices into the master deck (or into pool), in its order
        std::vector<Card*> pool;           // a combat pile's cards (Headbutt's discard pile); empty: the master deck
        int need = 1; bool forUpgrade = false, canCancel = true;
        bool justConfirm = false;          // openConfirmationGrid: the cards only shown, Confirm takes them all
        bool anyNumber = false;            // any count up to need, none included: Confirm always up (X, or a tap)
        bool fromHand = false;             // HandCardSelectScreen (the Hand Confirmation option skips its confirm)
        int autoClose = 0;                 // frames left of waitToCloseTimer (0.25 s) before the pick confirms itself
        std::vector<int> picked;           // indices into the master deck
        bool confirmUp = false;
        std::function<void(const std::vector<int>&)> done;   // Confirm, with the picked deck indices
        std::function<void()> cancelled;
    } gsel;
    float confX = 400 * kRetK, confGlow = 0; bool confPress = false;
    // GridSelectConfirmButton: the canvas flush with the bottom-right corner (current_x - 256, DRAW_Y - 128), dropped
    // as far as Return so the two sit level; its label 136 px into the canvas' right half, 57 up from the bottom;
    // the hitbox 300 x 100 round (SHOW_X + 106, DRAW_Y + 60).
    static constexpr float kConfX0 = 320 - 512 * kRetK, kConfY0 = 240 - 256 * kRetK + kRetDrop;
    static bool onConfirm(int px, int py) { return std::fabs(px - (320 - 150 * kRetK)) < 150 * kRetK && std::fabs(py - (240 - 188 * kRetK + kRetDrop)) < 50 * kRetK; }
    void confirmButton(float z, const char* label = nullptr, bool hide = false) {
        const float tx = hide ? 400 * kRetK : 0;
        confX = std::fabs(confX - tx) < 0.5f ? tx : ease::follow(confX, tx, 9.0f / 60);
        confGlow += 3.0f / 60;
        float x = kConfX0 + 234 * kRetK + confX, y = kConfY0 + 21 * kRetK, ga = std::fabs(std::cos(confGlow)) / 2 + 0.3f;
        draw(g_sheet, spr::ui_confirm_shadow, x, y, z);
        C2D_ImageTint t; C2D_PlainImageTint(&t, (kGold & 0x00FFFFFF) | ((u32)(255 * ga) << 24), 1);
        C2D_DrawImageAt(img(g_sheet, spr::ui_confirm_outline), x, y, z + 0.0002f, &t, 1, 1);
        draw(g_sheet, spr::ui_confirm, x, y, z + 0.0004f);
        ringInk(F_REG, label ? label : spr::kGridSelectText[0], 320 - 120 * kRetK + confX, kConfY0 + 71 * kRetK, z + 0.0006f, confPress ? C(191, 191, 191) : C(255, 237, 167), kRingLabel);
    }
    const Card* gselCard(int d) const {
        const std::vector<Card*>& src = gsel.pool.empty() ? c->masterDeck : gsel.pool;
        return d >= 0 && d < (int)src.size() ? src[d] : nullptr;
    }
    void openGridSelect(GridSel g) {
        gsel = std::move(g); gsel.picked.clear(); gsel.confirmUp = false;
        openView(5); confX = 400 * kRetK; confPress = false;
    }
    void pickSfx() { sfx::play(gsel.fromHand ? "CARD_OBTAIN" : "CARD_SELECT"); }   // HandCardSelectScreen / GridCardSelectScreen
    void gridPick(int i) {                                         // i: index into gsel.offer
        if (i < 0 || i >= (int)gsel.offer.size() || gsel.justConfirm) return;
        int d = gsel.offer[i];
        if (gsel.autoClose > 0) return;                            // confirming itself
        if (gsel.confirmUp) {                                      // port: a tap on the grid behind the confirm view
            auto in = std::find(gsel.picked.begin(), gsel.picked.end(), d);
            if (in != gsel.picked.end()) { gsel.confirmUp = false; gsel.picked.erase(in); return; }   // the picked one: back to the grid
            if (gsel.need == 1) { gsel.picked = {d}; confT = 0; pickSfx(); }        // another: it becomes the pick
            return;
        }
        auto it = std::find(gsel.picked.begin(), gsel.picked.end(), d);
        if (it != gsel.picked.end()) { gsel.picked.erase(it); return; }
        if (gsel.anyNumber && gsel.need > 0 && (int)gsel.picked.size() >= gsel.need) {   // selectHoveredCard: no more than numCardsToSelect (Well-Laid Plans, Purity)
            if (gsel.need > 1) return;
            gsel.picked.clear();                                   // a single one is changed for the new
        }
        gsel.picked.push_back(d); pickSfx();
        if (g_opt.handConf && gsel.fromHand && gsel.need == 1 && !gsel.anyNumber) { gsel.autoClose = 15; return; }   // FAST_HAND_CONF
        if ((int)gsel.picked.size() == gsel.need && !gsel.anyNumber) { gsel.confirmUp = true; confX = 400 * kRetK; viewSel = -1; confT = 0; }
    }
    void gridBack() {                                              // Cancel: out of the confirm view, or out of the screen
        if (gsel.confirmUp) { gsel.confirmUp = false; gsel.picked.clear(); return; }
        if (!gsel.canCancel) return;
        viewPile = 0; if (gsel.cancelled) gsel.cancelled();
    }
    void gridConfirm() {
        if (!gsel.confirmUp && !gsel.anyNumber) return;
        viewPile = 0; auto picked = gsel.picked; gsel.confirmUp = false;
        if (gsel.done) gsel.done(picked);
    }
    float viewMax() const {
        if (viewPile == 4) return mapSpan() + mapPull();
        if (viewPile == 6) { int rows = (trayN() + 5) / 6; return std::max(0.0f, kTrayY + rows * kTrayH + 40 - 240); }
        int n = (int)pileFor(viewPile).size(), rows = (n + 3) / 4;
        return std::max(0.0f, gridY0() + rows * 108.0f + 40 - 240);          // room under the last row for Return
    }
    // MasterDeckSortHeader over the deck's grid, scrolling with it: Obtained, Type, Cost, A-Z. A click turns that button's
    // arrow (SortHeaderButton: isAscending starts false) and sorts by it. The order stays for the run's next look
    int sortBy = 0; bool sortAsc[4] = {}, sortTouched = false; int sortPress = -1;   // sortTouched: open() shows the order obtained until a click
    static constexpr float kSortH = 28;
    // A choice of a few cards (Toolbox, Discovery, Nilry's Codex) stands in the middle, as the game's does, not in the corner
    bool gridFew() const { return viewPile == 5 && !gsel.offer.empty() && gsel.offer.size() < 4; }
    float gridX0() const { return gridFew() ? 160 - (gsel.offer.size() * 80.0f - 8) / 2 : 4; }
    float gridY0() const { return gridFew() ? 62 : viewPile == 1 ? 8 + kSortH : 8; }
    int sortAt(int px, int py) const { return viewPile == 1 && py + viewScroll >= 2 && py + viewScroll < 6 + kSortH ? std::min(3, std::max(0, px / 80)) : -1; }
    void sortClick(int i) {
        sortAsc[i] = !sortAsc[i]; sortBy = i; sortTouched = true; viewSel = -1; sfx::play("UI_CLICK_1", 1, 0.8f);
        for (float& r : viewRise) r = (40 + std::rand() % 60) * 0.32f;                // the cards settle into their new places
    }
    void sortDeck(std::vector<Card*>& v) const {
        if (sortBy == 0) { if (sortTouched && !sortAsc[0]) std::reverse(v.begin(), v.end()); return; }   // null, or PURE_REVERSE
        static const char* kTypes[] = {"ATTACK", "SKILL", "POWER", "STATUS", "CURSE"};
        std::vector<std::pair<std::string, Card*>> k;                                 // BY_TYPE, BY_COST, ALPHA: compared as text, as there
        for (Card* x : v) k.push_back({(sortBy == 1 ? kTypes[(int)x->type] : sortBy == 2 ? std::to_string(x->cost) : std::string()) + cardName(x) + upMark(x), x});
        const bool asc = sortAsc[sortBy];
        std::stable_sort(k.begin(), k.end(), [asc](const auto& a, const auto& b) { return asc ? a.first < b.first : b.first < a.first; });
        for (size_t i = 0; i < v.size(); i++) v[i] = k[i].second;
    }
    // SortHeaderButton.render, four across the touch screen: the label and FILTER_ARROW, gold when active or pressed
    static void sortLabels(const int* lab, int active, int press, const bool* asc, float cy, float z, float a) {
        for (int i = 0; i < 4; i++) {
            const char* l = spr::kSortText[lab[i]]; const u32 col = withAlpha(i == active || i == press ? kGold : kCream, a);
            C2D_Image ar = img(g_sheet, spr::ui_sort_arrow); const float w = textWidth(F_BODY, l), aw = ar.subtex->width + 3, x = 40 + 80 * i - (w + aw) / 2;
            ringMid(F_BODY, l, x, cy, z, col, 0, kRingLabel);
            C2D_ImageTint t; C2D_PlainImageTint(&t, col, 1);
            drawCentred(ar, x + w + 3 + ar.subtex->width / 2.0f, cy, z, 0, &t, 1, asc[i] ? 1 : -1);
        }
    }
    void sortHeader(float a) {
        const float cy = 4 + kSortH / 2 - viewScroll;
        if (viewPile != 1 || cy < -20) return;
        static const u32 kBar[4] = {C(128, 26, 26), C(64, 140, 0), C(3, 87, 133), C(102, 102, 102)};
        { MultTint mt; C2D_ImageTint t; C2D_PlainImageTint(&t, withAlpha(kBar[std::min(3, (int)run.cls)], a), 1);
          C2D_Image b = img(g_sheet, spr::ui_sort_bar); drawCentred(b, 160, cy, 0.9345f, 0, &t, 1, 1); }
        static const int kLab[4] = {5, 1, 3, 2};
        sortLabels(kLab, sortBy, sortPress, sortAsc, cy, 0.9348f, a);
    }
    std::vector<Card*> pileFor(int k) const {
        std::vector<Card*> v = k == 1 ? c->masterDeck : k == 2 ? c->drawPile : k == 3 ? c->discardPile : k == 7 ? c->exhaustPile : std::vector<Card*>{};
        if (k == 5) for (int d : gsel.offer) if (const Card* x = gselCard(d)) v.push_back(const_cast<Card*>(x));
        if (k == 3) std::reverse(v.begin(), v.end());
        if (k == 1) sortDeck(v);
        if ((k == 2 && !ownedRelicDef("Frozen Eye")) || k == 7) {   // Frozen Eye: the draw pile as it lies. Else shown sorted, so the draw order stays hidden: DrawPileViewScreen's (and ExhaustPileViewScreen's)
            // sortAlphabetically then sortByRarityPlusStatusCardType (stable sorts: status last, then rarity, then name)
            auto name = [](const Card* x) { return std::string(cardName(x)) + upMark(x); };
            std::stable_sort(v.begin(), v.end(), [&](const Card* a, const Card* b) {
                bool sa = a->type == CardType::Status, sb = b->type == CardType::Status;
                if (sa != sb) return sb;
                if (a->def->rarity != b->def->rarity) return (int)a->def->rarity < (int)b->def->rarity;
                return name(a) < name(b); });
        }
        return v;
    }
    void closeView() {                                    // CancelButton / TopPanel: MAP_CLOSE at 0.05 when it's the map
        if (viewPile == 4) sfx::play("MAP_CLOSE", 1, 1 + frand(-0.05f, 0.05f))   /* play(key, pitchVariation) */;
        if (viewPile == 4) { ink.on = ink.touch = false; inkSave(); }
        viewPile = 0;
    }
    void openView(int k) {
        int cnt = k == 6 ? trayN() : k == 4 ? 0 : 0;
        viewPile = k; legendSel = -1;
        if (k == 1 || k == 2 || k == 3 || k == 7) sfx::play("DECK_OPEN");   // MasterDeckViewScreen, the pile screens
        else if (k == 4) sfx::play(std::rand() & 1 ? "MAP_OPEN" : "MAP_OPEN_2", 1, 1 + frand(-0.1f, 0.1f));   // DungeonMapScreen.open
        else if (k == 6) sfx::play("DECK_OPEN", 1, 0.9f);                    // the relics' page (TopPanel)
        if (k != 4 && k != 6) cnt = (int)pileFor(k).size();
        viewRise.assign(cnt, 0); viewGrow.assign(cnt, 0);
        for (float& r : viewRise) r = (100 + std::rand() % 101) * 0.32f;   // at the grid's 72 / 225 of the game's card
        trayK.assign(k == 6 ? cnt : 0, 0.75f); popShown = -1; popOut = 0; popT = 1;
        viewT = 0; viewScroll = k == 4 ? mapScrollAtNode(mapCurY) : 0; viewDragY = -1; viewVel = viewScroll; retX = -400 * kRetK; retGlow = 0; retPress = false; viewSel = -1;
        potOpen = potAim = barFocus = -1; inspecting = false; selected = -1; targeting = false; cancelDrag();
    }
    // The D-pad in a grid of `cols`: how many places it moves the focus, again and again while it is held. L / R: one
    int gridRep = 0;
    int gridMove(u32 down, u32 held, int cols) {
        auto dir = [&](u32 k) { return k & (KEY_L | KEY_DLEFT) ? -1 : k & (KEY_R | KEY_DRIGHT) ? 1 : k & KEY_DUP ? -cols : k & KEY_DDOWN ? cols : 0; };
        if (const int d = dir(down)) { gridRep = 0; return d; }
        if (!dir(held)) { gridRep = 0; return 0; }
        return ++gridRep >= 20 && gridRep % 6 == 0 ? dir(held) : 0;
    }
    // From place i of n: a row up or down stays on the grid, and the last row's gaps fall to its last place
    static int gridTo(int i, int d, int n, int cols) {
        if (d == 1 || d == -1) return std::max(0, std::min(n - 1, i + d));
        if (d < 0) return i >= cols ? i + d : i;
        return i + d < n ? i + d : i / cols < (n - 1) / cols ? n - 1 : i;
    }
    static constexpr int kTap = 10;                                // px a finger may slide in a tap
    bool viewInput(u32 down, u32 up, u32 held) {
        touchPosition t; hidTouchRead(&t);
        bool over = c->outcome() != Combat::Outcome::Ongoing;
        if (!viewPile) {
            if (!(down & KEY_TOUCH) || inspecting) return false;
            int ic = iconAt(t.px, t.py);
            if (ic == 3 || ic == 4) { iconPop[ic] = 1.2f; openView(ic == 3 ? 1 : 4); return true; }
            if (ic == 5) { iconPop[5] = 1.2f; if (canOpenSettings()) openSettings(); return true; }   // SettingsScreen.open
            if (onShelf(t.px, t.py) && trayN() > 0) { openView(6); relicSel = -1; return true; }
            if (!over && potAim < 0 && cardAt(t.px, t.py) < 0) {
                if (std::hypot(t.px - kDrawCX, t.py - kDrawCY) < 22) { pileScale[0] = 1.3f; openView(2); return true; }
                if (std::hypot(t.px - kDiscCX, t.py - kDiscCY) < 22) { pileScale[1] = 1.3f; openView(3); return true; }
                // ExhaustPanel: its hitbox opens ExhaustPileViewScreen once the pile has cards
                if (!c->exhaustPile.empty() && exhX < 340 && std::hypot(t.px - exhX, t.py - kExhCY) < 18) { openView(7); return true; }
            }
            return false;
        }
        if (viewPile == 4 && (scrollWait > 0 || mcircle.on || pickWait > 0 || fadeDir)) return true;   // the intro, a pick
        if (viewPile == 4 && inkInput(down, up, held, t)) return true;
        if (viewPile == 4 && mapTravelInput(down, up, held, t)) return true;
        const bool canClose = viewPile != 4 || mapDismissable;
        int n = viewPile == 4 ? 0 : viewPile == 6 ? trayN() : (int)pileFor(viewPile).size();
        if (viewPile == 6) {                                       // the popup's arrows step through the tray; B closes it
            int m = trayN();
            if (const int d = m ? gridMove(down, held, 6) : 0) {
                relicSel = relicSel < 0 ? 0 : gridTo(relicSel, d, m, 6);
                const float y = kTrayY + relicSel / 6 * kTrayH;
                if (relicSel < 6) viewVel = 0; else if (y - 24 < viewVel) viewVel = y - 24; else if (y + 24 - viewVel > 200) viewVel = y + 24 - 200;
                viewVel = std::min(viewMax(), std::max(0.0f, viewVel));
                return true;
            }
            if (down & KEY_B) { if (relicSel >= 0) relicSel = -1; else viewPile = 0; return true; }
        }
        if (viewPile == 5) {                                       // the grid select's own buttons
            if (down & KEY_B) { if (viewSel >= 0 && !gsel.confirmUp) viewSel = -1; else gridBack(); return true; }
            if (down & KEY_A) { if (gsel.confirmUp || gsel.justConfirm) gridConfirm(); else if (viewSel >= 0) gridPick(viewSel); return true; }
            if ((down & KEY_X) && gsel.anyNumber) { gridConfirm(); return true; }
            if (down & KEY_TOUCH) {
                if ((gsel.confirmUp || gsel.anyNumber) && onConfirm(t.px, t.py)) { confPress = true; sfx::play("UI_CLICK_1"); return true; }
                if ((gsel.confirmUp || gsel.canCancel) && onReturn(t.px, t.py)) { retPress = true; sfx::play("UI_CLICK_1"); return true; }
            }
            if (confPress) {
                if ((held & KEY_TOUCH) && !onConfirm(t.px, t.py)) confPress = false;
                if (up & KEY_TOUCH) { confPress = false; gridConfirm(); }
                return true;
            }
            if (retPress) {
                if ((held & KEY_TOUCH) && !onReturn(t.px, t.py)) retPress = false;
                if (up & KEY_TOUCH) { retPress = false; gridBack(); }
                return true;
            }
            if (gsel.confirmUp && !(down & KEY_TOUCH) && !(held & KEY_TOUCH) && !(up & KEY_TOUCH)) return true;   // keys: its two buttons; a tap may change the pick
        }
        if (viewPile == 1) {                                       // the sort buttons; on the pad Y takes the next one, X turns it
            if (down & KEY_Y) { sortClick((sortBy + 1) % 4); return true; }
            if (down & KEY_X) { sortClick(sortBy); return true; }
            if (down & KEY_TOUCH) sortPress = sortAt(t.px, t.py);
            else if ((held & KEY_TOUCH) && sortPress >= 0 && viewTapMoved) sortPress = -1;
            else if ((up & KEY_TOUCH) && sortPress >= 0) { const int p = sortPress; sortPress = -1; viewDragY = -1; sortClick(p); return true; }
        } else sortPress = -1;
        if (down & KEY_B) { if (viewSel >= 0) viewSel = -1; else if (canClose) closeView(); else if (viewPile == 4) sfx::play("CARD_REJECT"); return true; }
        if (const int d = n && viewPile != 6 ? gridMove(down, held, 4) : 0) {   // about the pile, from the first card in sight; the grid follows
            viewSel = viewSel < 0 ? std::min(n - 1, 4 * std::max(0, (int)std::ceil((viewScroll - gridY0() - 20) / 108))) : gridTo(viewSel, d, n, 4);
            float y = gridY0() + (viewSel / 4) * 108.0f;
            if (viewSel < 4) viewVel = 0; else if (y - viewVel < 0) viewVel = y - 8; else if (y + 105 - viewVel > 196) viewVel = y + 105 - 196;
            viewVel = std::min(viewMax(), std::max(0.0f, viewVel));
        }
        if (down & KEY_TOUCH) {
            int ic = iconAt(t.px, t.py);
            if (viewPile == 5 || sortPress >= 0) ic = -1;          // the deck and map wait until the pick is done
            if (canClose && viewPile != 5 && onReturn(t.px, t.py)) { retPress = true; sfx::play("UI_CLICK_1"); return true; }   // CancelButton acts on release
            if ((ic == 3 && viewPile == 1) || (ic == 4 && viewPile == 4)) { if (canClose) { if (viewPile == 1) sfx::playVar("DECK_CLOSE", 0.05f); closeView(); } else sfx::play("CARD_REJECT"); return true; }   // TopPanel: CARD_REJECT on the intro map
            if (!canClose && ic == 3) return true;              // the intro map stays until a room is picked
            if (ic == 3 || ic == 4) { iconPop[ic] = 1.2f; openView(ic == 3 ? 1 : 4); return true; }
            viewDragY = t.py; viewDragS = viewVel; viewTapX = t.px; viewTapY = t.py; viewTapMoved = false;
        }
        if (retPress) {
            if ((held & KEY_TOUCH) && !onReturn(t.px, t.py)) retPress = false;          // slid off: no click
            if (up & KEY_TOUCH) { retPress = false; closeView(); return true; }
            return true;
        }
        if ((held & KEY_TOUCH) && viewDragY >= 0 && (std::abs(t.px - viewTapX) > kTap || std::abs(t.py - viewTapY) > kTap)) viewTapMoved = true;
        if ((up & KEY_TOUCH) && viewDragY >= 0 && !viewTapMoved && n) {   // a tap, not a drag: pick that card
            int col = (int)std::floor((viewTapX - gridX0()) / 80), row = (int)std::floor((viewTapY + viewScroll - gridY0()) / 108), i = row * 4 + col;
            float cx = viewTapX - gridX0() - col * 80.0f, cy = viewTapY + viewScroll - gridY0() - row * 108.0f;
            if (viewPile == 6) { int r = trayAt(viewTapX, viewTapY); if (r >= 0) { relicSel = relicSel == r ? -1 : r; relicRung(r); } }
            else if (col >= 0 && col < 4 && cx < 72 && cy >= 0 && cy < 105 && i < n) { if (viewPile == 5) gridPick(i); else viewSel = viewSel == i ? -1 : i; }
        }
        // DungeonMapScreen / the grid views: the grab sets a target the sheet follows 1:1 (no momentum); the shown
        // offset lerps to it at 12/s, and a target past either end eases back at 10/s (scrollSnapLerpSpeed).
        if ((held & KEY_TOUCH) && viewDragY >= 0)
            viewVel = viewDragS + (viewPile == 4 ? (t.py - viewDragY) : (viewDragY - t.py) * 1.6f);
        if (up & KEY_TOUCH) viewDragY = -1;
        float v = 0;
        if (!n && (held & KEY_DUP)) v += viewPile == 4 ? 6 : -6;      // a grid's moves the focus
        if (!n && (held & KEY_DDOWN)) v += viewPile == 4 ? -6 : 6;
        v += (viewPile == 4 ? 1 : -1) * stickY() / 20;
        viewVel += v;                                     // viewVel is the target offset
        if (viewDragY < 0) {
            if (viewVel > viewMax()) viewVel += (viewMax() - viewVel) * 10.0f / 60;
            if (viewVel < 0) viewVel += (0 - viewVel) * 10.0f / 60;
            if (v) viewVel = std::min(viewMax(), std::max(0.0f, viewVel));
        }
        viewScroll += (viewVel - viewScroll) * 12.0f / 60;
        return true;
    }

    void input(u32 down, u32 up, u32 held) {
        if (down & KEY_TOUCH) buttonsMode = false;     // prompts fade out for the stylus, back in for buttons
        else if (down & (KEY_A | KEY_B | KEY_L | KEY_X | KEY_Y | KEY_DLEFT | KEY_DRIGHT | KEY_DUP | KEY_DDOWN | KEY_SELECT)) buttonsMode = true;
        {   // the gear, on every screen (TopPanel.updateSettingsButtonLogic): SettingsScreen.open over whatever is up
            touchPosition tp; hidTouchRead(&tp);
            if ((down & KEY_TOUCH) && iconAt(tp.px, tp.py) == 5 && canOpenSettings()) { iconPop[5] = 1.2f; openSettings(); return; }
        }
        {   // the belt first, on every screen: its pop-up, the X bar, or a tap on a potion (TopPanel.updatePotions)
            touchPosition tp; hidTouchRead(&tp);
            bool onPot = (down & KEY_TOUCH) && iconPot(iconAt(tp.px, tp.py)) >= 0;
            if (!viewPile && (potOpen >= 0 || barFocus >= 0 || onPot) && potionInput(down, up, held)) return;
        }
        if (roomUi && !viewPile && !relicRw && roomUi->input(down, up, held)) return;   // relic rewards sit over the room
        if (rewardsInput(down, up, held)) return;
        if (viewInput(down, up, held)) return;
        if (inspectInput(down, up, held)) return;
        if (enemyInspectInput(down)) return;
        if (potionInput(down, up, held)) return;
        if (!ready()) { cancelDrag(); endPress = false; return; }   // actions are playing out
        if (endPress) {                               // End Turn acts on release over it, like a clicked hitbox
            touchPosition tt; hidTouchRead(&tt);
            if (held & KEY_TOUCH) endTouch = tt;
            if (up & KEY_TOUCH) { endPress = false; if (onEndTurn(endTouch.px, endTouch.py)) endTurn(); }
            return;
        }
        bool over = c->outcome() != Combat::Outcome::Ongoing;
        if (over) {                                   // Defeat: a new run (Victory goes to the reward screen)
            return;
        }
        int n = (int)c->hand.size();
        touchPosition t; hidTouchRead(&t);
        if (targeting && touchCard < 0) {             // buttons: the D-pad picks the target
            auto alive = living();
            if (alive.empty()) { targeting = false; selected = -1; return; }
            if (down & (KEY_DLEFT | KEY_DUP)) target = (target + (int)alive.size() - 1) % (int)alive.size();
            if (down & (KEY_DRIGHT | KEY_DDOWN)) target = (target + 1) % (int)alive.size();
            if (down & KEY_A) { playNow(selected, alive[target]); return; }
            if (down & KEY_B) { sfx::play("UI_CLICK_2"); targeting = false; selected = -1; return; }
            if ((down & KEY_TOUCH) && t.py < kDropY) { touchCard = selected; dragging = true; aimTouch = true; inDrop = true; lastTouch = t; flashCard(c->hand[selected], kSkyFlash, false); return; }
            if (!(down & KEY_TOUCH)) return;
            targeting = false; selected = -1;         // touching the hand drops the button aim
        }
        if (touchCard < 0) {
            if ((down & KEY_DLEFT) && focus > 0) { focus--; if (selected >= 0) selected = -1; }
            if ((down & KEY_DRIGHT) && focus < n - 1) { focus++; if (selected >= 0) selected = -1; }
            if (down & KEY_A) { if (selected == focus) tryPlay(focus); else if (n) { selected = focus; sfx::play("CARD_OBTAIN"); flashCard(c->hand[focus], kSkyFlash, false); } }   // manuallySelectCard
            if (down & KEY_B) { if (selected >= 0) sfx::play("UI_CLICK_2"); selected = -1; }
            if (down & KEY_SELECT) { endFlash = 8; endTurn(); return; }
        }
        if (down & KEY_TOUCH) {
            if (onEndTurn(t.px, t.py)) { endPress = true; endTouch = t; cancelDrag(); flashPlayable(); return; }
            touchCard = cardAt(t.px, t.py); dragging = aimTouch = inDrop = false; touchX0 = t.px; touchY0 = t.py; lastTouch = t;
            if (touchCard >= 0) { focus = touchCard; if (selected != touchCard) sfx::play("CARD_OBTAIN"); }   // picked up
        }
        if ((held & KEY_TOUCH) && touchCard >= 0 && touchCard < n) {
            lastTouch = t;
            if (!dragging && (std::abs(t.px - touchX0) > 5 || std::abs(t.py - touchY0) > 5)) { dragging = true; selected = -1; }
            if (dragging) aimTouch = t.py < kDropY && needsTarget(c->hand[touchCard]) && !living().empty();
            const bool in = dragging && t.py < kDropY;         // isHoveringDropZone: the carried card flashes as it crosses the line
            if (in && !inDrop) flashCard(c->hand[touchCard], kSkyFlash, false);
            inDrop = in;
        }
        if ((up & KEY_TOUCH) && touchCard >= 0) {      // (the touch position reads 0,0 on release: use the last one)
            int i = touchCard; bool wasDrag = dragging, wasAim = aimTouch; int h = hover;
            cancelDrag();
            if (i >= n) return;
            if (wasAim) {
                auto alive = living();
                if (h >= 0 && h < (int)alive.size()) {
                    if (!c->hand[i]->hasEnoughEnergy(*c)) { refuse(c->hand[i]); targeting = false; selected = -1; }
                    else playNow(i, alive[h]);
                } else sfx::play("UI_CLICK_1");                                      // released off any enemy: the card goes back
            } else if (wasDrag) {
                if (lastTouch.py < kDropY) tryPlay(i); else sfx::play("CARD_OBTAIN");   // put back;  // the drop zone
            } else if (selected == i) tryPlay(i);
            else selected = i;
        }
    }
    // The inspect view's input; true while it has the controls. It opens over anything but a drag or a button aim,
    // and stays usable while actions play out (it only reads the hand).
    bool inspectInput(u32 down, u32 up, u32 held) {
        int n = (int)c->hand.size();
        bool over = c->outcome() != Combat::Outcome::Ongoing;
        if (!inspecting) {
            if ((down & KEY_L) && n && !over && touchCard < 0 && !targeting && enemyInspect < 0) {   // (there L steps between the units)
                inspecting = true; inspectT = 0; lHeld = 0; focus = std::min(focus, n - 1);
                return true;
            }
            return false;
        }
        if (!n || over) { inspecting = false; return false; }
        if (focus >= n) focus = n - 1;
        if (held & KEY_L) lHeld += 1.0f / 60;
        if (((up & KEY_L) && lHeld > 0.35f) || (down & (KEY_B | KEY_L))) { inspecting = false; return true; }
        if ((down & KEY_DLEFT) && focus > 0) focus--;     // prevCard / nextCard
        if ((down & KEY_DRIGHT) && focus < n - 1) focus++;
        if ((down & KEY_A) && canPreviewUpgrade(c->hand[focus])) viewUpgrade = !viewUpgrade;
        if (down & KEY_TOUCH) {
            touchPosition t; hidTouchRead(&t);
            int k = cardAt(t.px, t.py);
            if (onCheckbox(t.px, t.py)) { if (canPreviewUpgrade(c->hand[focus])) viewUpgrade = !viewUpgrade; }
            else if (k >= 0) focus = k;                   // another card in the hand: inspect that one
            else inspecting = false;                      // off the card: close, as a click outside the popup does
        }
        return true;
    }
    // Once a frame: where the arrow points and what it is over.
    void updateAim() {
        bool potAiming = potAim >= 0;
        bool aiming = potAiming || (aimTouch && touchCard >= 0 && touchCard < (int)c->hand.size()) || (targeting && selected >= 0 && selected < (int)c->hand.size());
        auto alive = living();
        aimCard = aiming && !potAiming ? c->hand[aimTouch ? touchCard : selected] : nullptr;
        if (!aiming) { hover = -1; arrowTimer = 0; arrowFresh = true; return; }
        float tx, ty;
        if (potAiming ? potTouch : aimTouch) {
            aimPoint(lastTouch.px, lastTouch.py, tx, ty);
            hover = -1;                                // where boxes overlap the later monster wins, as the game's loop does
            if (g_opt.autoAim && !potAiming && !alive.empty()) {   // port option: lock onto the enemy nearest the finger's line
                float best = 1e9f;
                for (int k = 0; k < (int)alive.size(); k++) { float dx = std::fabs(creatureX(alive[k]) - tx); if (dx < best) { best = dx; hover = k; } }
                Anim& am = skeletonFor(alive[hover]); tx = creatureX(alive[hover]); ty = creatureFloor(alive[hover]) - am.top / 2;
            } else
            for (int k = 0; k < (int)alive.size(); k++) if (overMonster(alive[k], tx, ty)) hover = k;
        } else {                                       // buttons: the arrow goes to the chosen monster's centre
            hover = target < (int)alive.size() ? target : -1;
            if (hover < 0) return;
            Anim& am = skeletonFor(alive[hover]); tx = creatureX(alive[hover]); ty = creatureFloor(alive[hover]) - am.top / 2;
        }
        if (arrowFresh) { arrowX = tx; arrowY = ty; arrowFresh = false; }   // first frame: start at the point
        approach(arrowX, tx, 20.0f / 60, 0.5f); approach(arrowY, ty, 20.0f / 60, 0.5f);   // mouseLerpSnap
        arrowTimer = hover >= 0 ? std::min(1.0f, arrowTimer + 1.0f / 60) : 0.0001f;
    }
    // AbstractPlayer.renderTargetingUi + drawCurvedLine: 19 reticleBlock segments along a quadratic Bezier from the
    // card to the tip (control point a quarter of the way back and half again above the tip), each growing (radius 7,
    // +0.4 a segment, drawn at radius/18) and turned along the curve, then the reticleArrow head; white, or
    // ARROW_COLOR with an elasticOut pop to 1.2x over the first second on a monster.
    // Both screens share one space for it: the top screen at (0, 0), the bottom one centred under it (x + 40) past a
    // 24 px gap, so the curve leaves the held card on the bottom screen and carries on into the room. ox / oy move the
    // shared space onto the screen being drawn; the head is on the top screen only.
    static constexpr float kScreenGap = 24;
    bool arrowStart(float& sx, float& sy) const {
        if (potAim >= 0) { sx = potX(potAim) + 11 + 40; sy = 240 + kScreenGap + kIconY + 11; return true; }
        const HandPos* hp = aimCard ? posOf(aimCard) : nullptr;
        if (!hp) return false;
        sx = hp->x + 40; sy = 240 + kScreenGap + hp->y - hp->w * 101 / 72 / 2 + 4;
        return true;
    }
    void drawArrow(float sx, float sy, float ox = 0, float oy = 0, bool withHead = true) {
        bool hot = hover >= 0;
        float ex = arrowX, ey = arrowY, cx = sx - (ex - sx) / 4, cy = ey + (ey - sy) / 2;
        const float k = kGame / 0.25f;               // the pieces are packed at 1/4 of the game's size
        C2D_Image seg = img(g_sheet, hot ? spr::arrow_seg_r : spr::arrow_seg_w), head = img(g_sheet, hot ? spr::arrow_head_r : spr::arrow_head_w);
        float px = sx, py = sy, radius = 7;
        for (int i = 0; i < 19; i++) {
            float u = i / 20.0f, a = (1 - u) * (1 - u), b = 2 * (1 - u) * u, cc = u * u;
            float x = a * sx + b * cx + cc * ex, y = a * sy + b * cy + cc * ey;
            radius += 0.4f;
            float dx = i ? x - px : cx - x, dy = i ? y - py : cy - y;       // every segment points along the curve
            C2D_DrawImageAtRotated(seg, x + ox, y + oy, 0.79f + i * 0.0001f, std::atan2(dx, -dy), nullptr, radius / 18 * k, radius / 18 * k);
            px = x; py = y;
        }
        float sc = hot ? ease::lerp(1, 1.2f, ease::elasticOut(arrowTimer)) : 1;
        if (withHead) C2D_DrawImageAtRotated(head, ex + ox, ey + oy, 0.795f, std::atan2(ex - cx, -(ey - cy)), nullptr, sc * k, sc * k);
    }

    // The game's health bar (AbstractCreature.renderHealthBar): shadow, dark background, red (blue with block) fill
    // with its caps, the block outline and shield; pieces are pre-tinted in the packer.
    void healthBar(const Creature* cr, float bx, float by, float bw, bool tight) {
        auto piece = [&](int l, int bdy, int r, float x, float y, float w, float z, const C2D_ImageTint* t = nullptr) {
            C2D_DrawImageAt(img(g_sheet, l), x - 9, y, z, t, 1, 1);
            C2D_DrawImageAt(img(g_sheet, bdy), x, y, z, t, w / 4.0f, 1);
            C2D_DrawImageAt(img(g_sheet, r), x + w, y, z, t, 1, 1);
        };
        Anim& an = animOf(cr);
        if (!battleStarted) return;                      // hbAlpha 0 until BattleStartEffect shows them
        float show = 1;                                  // pop-in: Interpolation.fade alpha, exp10Out drop from 60 px
        if (an.hbShow > 0) { float t = 1 - an.hbShow / 42.0f; show = ease::fade(t); by -= ease::lerp(60 * kGame, 0, ease::exp10Out(t)); an.hbShow--; }
        show *= an.escA;                                 // updateHbAlpha: an escaping monster's fades
        C2D_ImageTint fadeT; C2D_AlphaImageTint(&fadeT, show);
        const C2D_ImageTint* ft = show < 1 ? &fadeT : nullptr;
        if (cr->currentHealth > 0) an.deadA = 1;
        else if (!cr->isPlayer) {                        // no health left: the bar empties at once to "Dead", and after 1.2 s fades (fadeLerpSnap)
            if (an.hbDelay > 0) an.hbDelay--; else if ((an.deadA -= an.deadA * 12 / 60) < 0.01f) an.deadA = 0;
            show *= an.deadA; if (show <= 0) return;
            C2D_AlphaImageTint(&fadeT, show);
            piece(spr::hb_shadow_l, spr::hb_shadow_b, spr::hb_shadow_r, bx, by + 2, bw, 0.60f, &fadeT);
            piece(spr::hb_bg_l, spr::hb_bg_b, spr::hb_bg_r, bx, by, bw, 0.61f, &fadeT);
            setOutlineColor(C(115, 26, 31, (u8)(255 * show)));
            drawTextInkCentred(F_SMALL, tr("Dead"), bx + bw / 2, by + img(g_sheet, spr::hb_shadow_l).subtex->height / 2.0f, 0.64f, C(255, 255, 255, (u8)(255 * show)));   // AbstractCreature.TEXT[0]
            setOutlineColor(0);
            return;
        }
        auto withA = [&](u32 col) { return (col & 0x00FFFFFF) | ((u32)(((col >> 24) & 0xFF) * show) << 24); };
        piece(spr::hb_shadow_l, spr::hb_shadow_b, spr::hb_shadow_r, bx, by + 2, bw, 0.60f, ft);
        if (cr->currentHealth != cr->maxHealth) piece(spr::hb_bg_l, spr::hb_bg_b, spr::hb_bg_r, bx, by, bw, 0.61f, ft);
        float f = cr->maxHealth ? (float)cr->currentHealth / cr->maxHealth : 0;
        // healthBarUpdatedEvent: healing (or full health) snaps; a loss leaves the orange bar for 1.2 s, then uiLerpSnap
        if (an.hbShown < f || cr->currentHealth == cr->maxHealth) an.hbShown = f;
        if (an.hbDelay > 0) an.hbDelay--;
        else if (an.hbShown > f) approach(an.hbShown, f, 9.0f / 60, 0.3f / std::max(bw, 1.0f));
        if (an.hbShown > f + 0.001f) {
            C2D_ImageTint orange; C2D_PlainImageTint(&orange, withA(C(255, 128, 0)), 1.0f);   // orangeHbBarColor
            piece(spr::hb_red_l, spr::hb_red_b, spr::hb_red_r, bx, by, bw * an.hbShown, 0.615f, &orange);
        }
        if (cr->currentHealth > 0) {
            bool blue = cr->currentBlock > 0;
            float f0 = f;                                // renderGreenHealthBar: poison's next loss, green at the bar's end
            if (int poison = cr->powerAmount("Poison"); poison > 0) {
                C2D_ImageTint green; C2D_PlainImageTint(&green, withA(C(0x78, 0xC1, 0x3C)), 1.0f);
                piece(spr::hb_red_l, spr::hb_red_b, spr::hb_red_r, bx, by, bw * f, 0.617f, &green);
                if (cr->hasPower("Intangible")) poison = 1;
                f0 = cr->currentHealth > poison ? f * (cr->currentHealth - poison) / cr->currentHealth : -1;
            }
            if (f0 >= 0)
            piece(blue ? spr::hb_blue_l : spr::hb_red_l, blue ? spr::hb_blue_b : spr::hb_red_b, blue ? spr::hb_blue_r : spr::hb_red_r, bx, by, bw * f0, 0.62f, ft);
        }
        char b[24];
        std::snprintf(b, sizeof b, "%d/%d", cr->currentHealth, cr->maxHealth);
        if (modui::minty(modui::M_HALF) && (cr->id == "SlimeBoss" || cr->id == "AcidSlime_L" || cr->id == "SpikeSlime_L" || cr->id == "Champ" || cr->id == "TimeEater"))
            std::snprintf(b, sizeof b, "%d/%d (%d)", cr->currentHealth, cr->maxHealth, cr->maxHealth / 2);
        setOutlineColor(C(115, 26, 31));   // healthInfoFont borderColor (0.45, 0.1, 0.12)
        if (tight) drawText(F_TINY, b, bx + bw / 2, by + 10, 0.64f, withA(C(255, 255, 255)), 1);   // hbTextColor: white   // narrow bar: number under it
        else drawTextInkCentred(F_SMALL, b, bx + bw / 2, by + img(g_sheet, spr::hb_shadow_l).subtex->height / 2.0f, 0.64f, withA(C(255, 255, 255)));
        setOutlineColor(0);
        if (cr->currentBlock > 0) {
            additive(true);   // renderBlockOutline: setBlendFunction(770, 1), so its dark inside adds nothing over the blue bar
            piece(spr::hb_block_l, spr::hb_block_b, spr::hb_block_r, bx, by, bw, 0.63f, ft);
            additive(false);
            C2D_Image sh = img(g_sheet, spr::ui_block);
            float sx = bx - 20, sy = by + 4 - sh.subtex->height / 2.0f;     // BLOCK_ICON_X: left of the bar
            // gainBlockAnimation (0.7 s): the shield swings down 36 px into place and fades in; the number shrinks
            // 3x -> 1x (pow3In) and fades in (pow5In). More block later: the number flashes gold at 5x.
            float off = 0, ia = 1, ta = 1;
            if (an.blockPop > 0) {
                float t = 1 - an.blockPop / 42.0f; an.blockPop--;
                off = ease::lerp(36 * kGame, 0, ease::swingOut(t)); an.blockScale = ease::lerp(3, 1, ease::pow3In(t));
                ia = ease::pow2Out(t); ta = ease::pow5In(t);
            } else approach(an.blockScale, 1, 8.0f / 60, 0.003f);
            for (float& ch : an.blockCol) approach(ch, 1, 3.0f / 60, 0.01f);
            C2D_ImageTint it; C2D_AlphaImageTint(&it, ia * show);
            C2D_DrawImageAt(sh, sx, sy - off, 0.65f, &it, 1, 1);
            std::snprintf(b, sizeof b, "%d", cr->currentBlock);
            u8 gr = (u8)(255 * an.blockCol[0]), gg = (u8)(255 * an.blockCol[1]), gbb = (u8)(255 * an.blockCol[2]);
            setOutlineColor(C(0, 84, 51));   // blockInfoFont borderColor (0, 0.33, 0.2)
            // (grown, from the large face: F_SMALL's 11 px drawn at 3x to 5x is all blocks)
            const bool grown = an.blockScale > 1.4f;
            const float bk = grown ? an.blockScale * textWidth(F_SMALL, "0") / textWidth(F_BIG, "0") : an.blockScale;
            drawTextInkCentred(grown ? F_BIG : F_SMALL, b, sx + sh.subtex->width / 2.0f, sy + sh.subtex->height / 2.0f, 0.66f, C(gr, gg, gbb, (u8)(255 * ta * show)), bk);
            setOutlineColor(0);
        }
    }

    // ---- TheBottomScene: the room, rebuilt each fight (randomizeScene), and its living effects -----------------------
    // Game space is 1920 x 1080 with y up; the top screen shows it at kGame with the canvas 3 px down.
    static float gx(float x) { return x * kGame; }
    static float gy(float y) { return 240 - y * kGame; }
    static float frand(float a, float b) { return a + (b - a) * (std::rand() / (float)RAND_MAX); }
    static bool coin(float p = 0.5f) { return std::rand() / (float)RAND_MAX < p; }
    static float fade(float t) { t = std::min(1.0f, std::max(0.0f, t)); return t * t * t * (t * (t * 6 - 15) + 10); }   // Interpolation.fade
    struct Room { bool solid = true, hollow = false, left = false, ceil[6] = {}; float ov[3] = {}; bool green = false; } room;
    struct Torch { float x, y; int size; float timer; };          // InteractableTorchEffect: size 0 S, 1 M, 2 L
    struct Part { int spr; float x, y, vx, vy, rot, av, scale, dur, life; u8 r, g, b; float base; bool flipX, flipY; };
    struct HealLine { float x, y, vy, life, dur, stagger; bool green; };   // rises, thins, flickers (alpha + 0-0.2)
    std::vector<HealLine> healLines;
    // HealEffect at (hx, hy) on the top screen: the green number hopping up and 18 HealVerticalLineEffects
    void healFx(float hx, float hy, int amount, bool player = true) {
        healSfx(player);
        char b[16]; std::snprintf(b, sizeof b, "%d", amount); popup(hx, hy, b, kGreen, true); g_pop[g_popN - 1].heal = true;
        for (int i = 0; i < 18; i++) {
            float v = frand(5, 20);
            healLines.push_back({hx + frand(-180, 180) * kGame, hy - (-50 + frand(-120, 120)) * kGame, v * v * kGame / 60,
                                 frand(0.6f, 1.3f), 0, frand(0, 0.5f), coin()});
            healLines.back().dur = healLines.back().life;
        }
    }
    std::vector<Torch> torches; std::vector<Part> dust, fog, fire, flares;
    // ---- TheCityScene (Act 2): randomizeScene's picks, the overlay colour, the fireflies and the ceiling's dust
    struct CityRoom { bool flies = false, blueFlies = false, darkDay = false, altBg = false, mgAlt = false, mgGlow = false,
                      wall = false, chains = false, fg2 = false, throne = false; int pillars = 0; u8 ov[3] = {230, 230, 250}; } city;
    struct Fly { float x, y, vx, vy, ax, wave, scale, dur, life, trailT; u8 r, g, b; std::vector<std::pair<float, float>> trail; };
    struct Dust { bool cloud, behind; int spr; float x, y, vx, vy, ay, rot, av, scale, dur, life, a0; u8 c; };
    std::vector<Fly> flies; std::vector<Dust> cdust; float ceilingDustT = 1;
    bool inCity() const { return run.act == 2; }
    bool inBeyond() const { return run.act == 3; }
    bool inEnding() const { return run.act >= 4; }
    void randomizeCity() {
        CityRoom& r = city;
        auto rnd = [&](float a, float b) { return frand(a, b); };
        r.flies = coin(); r.blueFlies = coin();
        r.ov[0] = (u8)(255 * rnd(0.8f, 0.9f)); r.ov[1] = (u8)(255 * rnd(0.8f, 0.9f)); r.ov[2] = (u8)(255 * rnd(0.95f, 1.0f));
        r.darkDay = coin(0.33f);
        if (r.darkDay) { r.ov[0] = (u8)(255 * 0.6f); r.ov[1] = (u8)(255 * rnd(0.7f, 0.8f)); r.ov[2] = (u8)(255 * rnd(0.8f, 0.95f)); }
        r.altBg = coin();
        r.mgAlt = coin(); r.mgGlow = !r.mgAlt && coin();
        const bool boss = !roomless && roomKind == RoomKind::Boss;
        r.wall = !boss && std::rand() % 5 == 4;
        r.chains = r.wall && coin();
        r.fg2 = coin();
        const int roll = std::rand() % 3;              // OPEN, then LEFT_1 / LEFT_2 by a wall, SIDES_ONLY / FULL without
        r.pillars = roll == 0 ? 0 : r.wall ? (roll == 1 ? 3 : 4) : (roll == 1 ? 1 : 2);
        r.throne = boss && !std::strcmp(encounter, "Collector");
        flies.clear();                                 // nextRoom: fireFlies.clear()
    }
    void updateCity() {
        const float dt = 1.0f / 60;
        for (size_t i = 0; i < flies.size();) {        // FireFlyEffect
            Fly& f = flies[i];
            if ((f.trailT -= dt) < 0) { f.trailT = 0.04f; f.trail.push_back({f.x, f.y}); if (f.trail.size() > 30) f.trail.erase(f.trail.begin()); }
            f.life -= dt; f.x += f.vx * dt; f.vx += f.ax * dt;
            f.y += f.vy * dt + std::sin(f.life * f.wave) * f.wave / 4 * dt * 60;
            bool off = !f.trail.empty() && (f.trail[0].first < 0 || f.trail[0].first > 1920);
            if (off || f.life < 0) { flies[i] = std::move(flies.back()); flies.pop_back(); } else i++;
        }
        if (flies.size() < 9 && !g_opt.noFx && coin(0.1f)) {
            Fly f{}; f.dur = f.life = frand(6, 14);
            f.x = frand(0, 1920); f.y = frand(-100, 400) + 340;
            f.vx = frand(18, 90); f.ax = frand(-5, 5); f.wave = f.vx * frand(0.03f, 0.07f); f.scale = f.vx / 60;
            if (coin()) f.vx = -f.vx;
            f.vy = frand(-36, 36);
            if (city.blueFlies) { f.r = (u8)(255 * frand(0.1f, 0.2f)); f.g = (u8)(255 * frand(0.6f, 0.8f)); f.b = (u8)(255 * frand(0.8f, 1)); }
            else { f.r = (u8)(255 * frand(0.8f, 1)); f.g = (u8)(255 * frand(0.5f, 0.8f)); f.b = (u8)(255 * frand(0.3f, 0.5f)); }
            flies.push_back(std::move(f));
        }
        if (curRoom != RoomType::Rest && curRoom != RoomType::Event && !g_opt.noFx && (ceilingDustT -= dt) < 0) {   // updateParticles
            const int roll = std::rand() % 5, n = roll == 0 ? 1 : roll == 1 ? 2 : 3;
            for (int k = 0; k < n; k++) {                // CeilingDustEffect: 20 grains at one x, a cloud with most
                const float x = frand(0, 1870), y = 340 + 640;
                for (int left = 20; left > 0;) {
                    int num = std::rand() % 9; left -= num;
                    for (int i = 0; i < num; i++) {
                        Dust d{}; d.cloud = false; float ry = frand(-10, 10); d.behind = ry < 0;
                        d.spr = spr::vfx_dust1 + std::rand() % 6; d.x = x + frand(-6, 6); d.y = y;
                        d.vy = frand(0, 140); d.vx = coin() ? frand(-20, 20) : 0; d.ay = frand(4, 9);
                        d.dur = d.life = frand(3, 7); d.scale = frand(0.5f, 0.7f); d.rot = frand(0, 360);
                        d.c = (u8)(255 * frand(0.1f, 0.3f)); d.a0 = frand(0.8f, 0.9f); d.av = frand(-1, 1);
                        cdust.push_back(d);
                        if (coin(0.8f)) {                    // CeilingDustCloudEffect (its vYAccel is never set: 0)
                            Dust c{}; c.cloud = true; float cy = frand(-10, 10); c.behind = cy < 0;
                            c.x = x + frand(-40, 40); c.y = y; c.vy = frand(0, 20); c.vx = frand(-30, 30);
                            c.dur = c.life = frand(3, 7); c.scale = frand(0.1f, 0.7f); c.rot = frand(0, 360);
                            c.c = (u8)(255 * frand(0.1f, 0.3f)); c.a0 = frand(0.1f, 0.2f); c.av = frand(-0.1f, 0.1f);
                            cdust.push_back(c);
                        }
                    }
                }
            }
            static const char* const kDust[3] = {"CEILING_DUST_1", "CEILING_DUST_2", "CEILING_DUST_3"};
            static const char* const kBoom[3] = {"CEILING_BOOM_1", "CEILING_BOOM_2", "CEILING_BOOM_3"};
            sfx::playVar((n == 3 ? kBoom : kDust)[std::rand() % 3], 0.2f);
            ceilingDustT = frand(0.5f, 60);
        }
        for (size_t i = 0; i < cdust.size();) {
            Dust& d = cdust[i];
            d.rot += d.av; d.y -= d.vy * dt; d.x += d.vx * dt; d.vy += d.ay * dt; d.vx *= 0.99f;
            if (d.cloud) d.scale += dt * 0.2f;
            if ((d.life -= dt) < 0) { cdust[i] = cdust.back(); cdust.pop_back(); } else i++;
        }
    }
    void cityLayer(int id, float z, const C2D_ImageTint* t) {
        C2D_DrawImageAt(img(g_city, id), spr::city::kOffset[id][0], spr::city::kOffset[id][1], z, t, 1, 1);
    }
    void cityDust(bool behind, float z) {
        soft(true);
        for (auto& d : cdust) {
            if (d.behind != behind) continue;
            float a = d.life < 3 ? d.a0 * (1 - fade(1 - d.life / 3)) : d.a0;
            C2D_ImageTint t; C2D_PlainImageTint(&t, C((u8)std::min(255, d.c + 25), d.c, d.c, (u8)(255 * a)), 1);
            C2D_Image im = d.cloud ? img(g_city, spr::city::dustCloud) : img(g_sheet, d.spr);
            drawCentred(im, gx(d.x), gy(d.y), z, d.rot * 3.14159265f / 180, &t, d.scale * kGame, d.scale * kGame);
        }
        soft(false);
    }
    // renderCombatRoomBg: the layers multiplied by the overlay colour (a WHITE stretch on a dark day), the glows
    // additive, the chains' and mg's glows pulsing, then mg2, the pillars and the throne (yellowTint after a pulsing mg glow).
    void cityBack() {
        const CityRoom& r = city;
        const u32 ov = C(r.ov[0], r.ov[1], r.ov[2]), white = C(255, 255, 255), yellow = C(255, 255, 230);
        const float ms = (float)(osGetTime() % 3600000);
        auto tinted = [&](u32 col, float a = 1) { C2D_ImageTint t; C2D_PlainImageTint(&t, (col & 0x00FFFFFF) | ((u32)(255 * std::max(0.0f, std::min(1.0f, a))) << 24), 1); return t; };
        C2D_Flush(); C2D_SetTintMode(C2D_TintMult);
        C2D_ImageTint t = tinted(ov);
        cityLayer(spr::city::bg, 0.100f, &t);
        additive(true);
        cityLayer(spr::city::bgGlow, 0.101f, &t);
        u32 cur = ov;
        if (r.darkDay) { C2D_ImageTint w = tinted(white); cityLayer(spr::city::bgGlow2, 0.102f, &w); cityLayer(spr::city::bgGlow2, 0.1021f, &w); cur = white; }
        additive(false);
        C2D_ImageTint c = tinted(cur);
        if (r.altBg) { cityLayer(spr::city::bg2, 0.103f, &c); additive(true); cityLayer(spr::city::bg2Glow, 0.104f, &c); additive(false); }
        cityLayer(spr::city::floor, 0.105f, &t);
        cityLayer(spr::city::ceiling, 0.106f, &t);
        if (r.wall) cityLayer(spr::city::wall, 0.107f, &t);
        if (r.chains) {
            cityLayer(spr::city::chains, 0.108f, &t);
            additive(true);
            C2D_ImageTint g = tinted(white, std::cos(std::fmod(ms, 360.0f) * 3.14159265f / 180) / 10 + 0.9f);
            cityLayer(spr::city::chainsGlow, 0.109f, &g); cityLayer(spr::city::chainsGlow, 0.1091f, &g);
            additive(false);
        }
        cityLayer(spr::city::mg, 0.110f, &t);
        additive(true);
        cur = ov;
        if (r.mgGlow) {
            C2D_ImageTint g = tinted(white, std::cos(std::fmod(ms / 10, 360.0f) * 3.14159265f / 180) / 2 + 0.5f);
            cityLayer(spr::city::mgGlow, 0.111f, &g); cityLayer(spr::city::mgGlow, 0.1111f, &g);
            cur = yellow;
        } else cityLayer(spr::city::mgGlow, 0.111f, &t);
        additive(false);
        C2D_ImageTint y = tinted(cur);
        if (r.mgAlt) cityLayer(spr::city::mg2, 0.112f, &y);
        static const int kP[5][5] = {{0}, {spr::city::p1, spr::city::p5}, {spr::city::p1, spr::city::p2, spr::city::p3, spr::city::p4, spr::city::p5},
                                     {spr::city::p1}, {spr::city::p1, spr::city::p2}};
        static const int kN[5] = {0, 2, 5, 1, 2};
        for (int i = 0; i < kN[r.pillars]; i++) cityLayer(kP[r.pillars][i], 0.113f + i * 0.0002f, &y);
        if (r.throne) { cityLayer(spr::city::throne, 0.115f, &y); additive(true); cityLayer(spr::city::throneGlow, 0.116f, &y); additive(false); }
        C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
        cityDust(true, 0.12f);
    }
    // renderCombatRoomFg: the fireflies (their trail of 30 shrinking points, additive), fg, fgGlow, fgHideWindow
    void cityFront() {
        cityDust(false, 0.515f);
        if (city.flies && curRoom != RoomType::Rest) {
            additive(true);
            C2D_Image dot = img(g_ghost, spr::ghost::blurDot);
            for (auto& f : flies) {
                float h = f.dur / 2, a = (f.life > h ? fade(f.dur - f.life) : fade(f.life / h)) * 0.25f;   // (the rise: fade of the seconds, capped)
                float ta = a; const int n = (int)f.trail.size();
                for (int i = n - 1; i > 0; i--) {
                    ta *= 0.95f;
                    C2D_ImageTint t; C2D_PlainImageTint(&t, C(f.r, f.g, f.b, (u8)(255 * ta)), 1);
                    float k = f.scale * (i + 5) / n * kGame;
                    drawCentred(dot, gx(f.trail[i].first), gy(f.trail[i].second), 0.516f, 0, &t, k, k);
                }
                C2D_ImageTint t; C2D_PlainImageTint(&t, C(f.r, f.g, f.b, (u8)(255 * a)), 1);
                float k = f.scale * frand(2.5f, 3) * kGame;
                drawCentred(dot, gx(f.x), gy(f.y), 0.517f, 0, &t, k, k);
            }
            additive(false);
        }
        cityLayer(spr::city::fg, 0.53f, nullptr);
        additive(true); cityLayer(spr::city::fgGlow, 0.531f, nullptr); additive(false);
        if (city.fg2) cityLayer(spr::city::fg2, 0.532f, nullptr);
    }
    // ---- TheBeyondScene (Act 3): randomizeScene's picks and the overlay colour; its floaters bob and turn on the clock
    struct BeyondRoom { bool altBg = false, m[4] = {}, f[5] = {}, i[5] = {}, st[5] = {}; int cols = 0; float ov[4] = {1, 1, 1, 0.2f}; } beyond;
    void randomizeBeyond() {
        if (!g_beyond) g_beyond = C2D_SpriteSheetLoad("romfs:/gfx/beyond.t3x");   // loaded once a run reaches the act
        BeyondRoom& r = beyond;
        r.ov[0] = frand(0.7f, 0.9f); r.ov[1] = frand(0.7f, 0.9f); r.ov[2] = frand(0.7f, 1.0f); r.ov[3] = frand(0.0f, 0.2f);
        r.altBg = coin(0.2f);
        for (bool& b : r.m) b = false;
        if (!r.altBg && coin(0.8f)) { r.m[0] = coin(); r.m[1] = coin(); r.m[2] = coin(); if (!r.m[2]) r.m[3] = coin(); }
        // ColumnConfig: OPEN, SMALL_ONLY, SMALL_PLUS_LEFT, SMALL_PLUS_RIGHT
        r.cols = coin(0.6f) ? 0 : coin() ? 1 : coin() ? 2 : 3;
        for (bool& b : r.f) b = false;
        int floaters = 0;
        r.f[0] = coin(0.25f); floaters += r.f[0];
        r.f[1] = coin(0.25f); floaters += r.f[1];
        if (floaters < 2) { r.f[2] = coin(0.25f); floaters += r.f[2]; }
        if (floaters < 2) { r.f[3] = coin(0.25f); floaters += r.f[3]; }
        if (floaters < 2) r.f[4] = coin(0.25f);
        if (coin(0.3f) || g_opt.noFx) for (bool& b : r.f) b = false;
        const bool ice = coin();
        for (bool& b : r.i) b = ice && coin();
        const bool stal = coin();
        for (bool& b : r.st) b = stal && coin();
    }
    void beyondLayer(int id, float z, const C2D_ImageTint* t) {
        C2D_DrawImageAt(img(g_beyond, id), spr::beyond::kOffset[id][0], spr::beyond::kOffset[id][1], z, t, 1, 1);
    }
    // renderCombatRoomBg: the layers in the overlay colour (alpha 1), again additive at the overlay's alpha, then the
    // ice in the overlay colour and the floaters in tmpColor (halfway from white to the overlay)
    void beyondBack() {
        if (!g_beyond) return;
        const BeyondRoom& r = beyond;
        auto tinted = [&](float rr, float gg, float bb, float a) { C2D_ImageTint t; C2D_PlainImageTint(&t, C((u8)(255 * rr), (u8)(255 * gg), (u8)(255 * bb), (u8)(255 * std::max(0.0f, std::min(1.0f, a)))), 1); return t; };
        static const int kCols[4][3] = {{0}, {spr::beyond::c1, spr::beyond::c4}, {spr::beyond::c1, spr::beyond::c2, spr::beyond::c4}, {spr::beyond::c1, spr::beyond::c3, spr::beyond::c4}};
        static const int kColN[4] = {0, 2, 3, 3};
        static const int kMg[4] = {spr::beyond::mg2, spr::beyond::mg1, spr::beyond::mg3, spr::beyond::mg4};   // drawn mg2, mg1, mg3, mg4
        static const int kMgOn[4] = {1, 0, 2, 3};
        C2D_Flush(); C2D_SetTintMode(C2D_TintMult);
        const C2D_ImageTint solid = tinted(r.ov[0], r.ov[1], r.ov[2], 1), glow = tinted(r.ov[0], r.ov[1], r.ov[2], r.ov[3]);
        float z = 0.100f;
        auto pass = [&](const C2D_ImageTint* t, bool withFloorCeiling) {
            if (withFloorCeiling) { beyondLayer(spr::beyond::floor, z, t); z += 0.0005f; beyondLayer(spr::beyond::ceiling, z, t); z += 0.0005f; }
            beyondLayer(spr::beyond::bg1, z, t); z += 0.0005f;
            if (r.altBg) { beyondLayer(spr::beyond::bg2, z, t); z += 0.0005f; }
            for (int k = 0; k < 4; k++) if (r.m[kMgOn[k]]) { beyondLayer(kMg[k], z, t); z += 0.0005f; }
            for (int k = 0; k < kColN[r.cols]; k++) { beyondLayer(kCols[r.cols][k], z, t); z += 0.0005f; }
            for (int k = 0; k < 5; k++) if (r.st[k]) { beyondLayer(spr::beyond::s1 + k, z, t); z += 0.0005f; }
        };
        pass(&solid, true);
        additive(true); pass(&glow, false); additive(false);
        for (int k = 0; k < 5; k++) if (r.i[k]) { beyondLayer(spr::beyond::i1 + k, z, &solid); z += 0.0005f; }
        const C2D_ImageTint tmp = tinted((1 + r.ov[0]) / 2, (1 + r.ov[1]) / 2, (1 + r.ov[2]) / 2, 1);
        const long ms = (long)(osGetTime() % 360000000ULL);
        auto cosd = [](double d) { return (float)std::cos(d * 3.14159265358979 / 180); };
        // renderAtlasRegionIf(x, y, angle): game px from the layer's place, the angle (counter-clockwise) about its middle
        const float fx[5] = {cosd((double)((ms + 180) / 180 % 360)) * 40, cosd((double)((ms + 91723) / 72 % 360)) * 20, -80, 0, 0};
        const float fy[5] = {cosd((double)((ms + 500) / 72 % 360)) * 20, 0, cosd((double)(ms + 73)) * 10 - 90,
                             cosd((double)((ms + 4442) / 20 % 360)) * 30, cosd((double)(ms / 48 % 360)) * 20};
        const float fa[5] = {cosd((double)((ms + 180) / 180 % 360)), (float)(ms / 120 % 360), (float)(ms / 1000 % 360) * 2,
                             cosd((double)((ms + 4442) / 10 % 360)) * 20, 0};
        for (int k = 0; k < 5; k++) {
            if (!r.f[k]) continue;
            const int id = spr::beyond::f1 + k;
            C2D_Image im = img(g_beyond, id);
            const float cx = spr::beyond::kOffset[id][0] + im.subtex->width / 2.0f + fx[k] * kGame;
            const float cy = spr::beyond::kOffset[id][1] + im.subtex->height / 2.0f - fy[k] * kGame;
            drawCentred(im, cx, cy, z, -fa[k] * 3.14159265f / 180, &tmp, 1, 1); z += 0.0005f;
        }
        C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
    }
    // renderCombatRoomFg: fg in tmpColor
    void beyondFront() {
        if (!g_beyond) return;
        const BeyondRoom& r = beyond;
        C2D_Flush(); C2D_SetTintMode(C2D_TintMult);
        C2D_ImageTint t; C2D_PlainImageTint(&t, C((u8)(255 * (1 + r.ov[0]) / 2), (u8)(255 * (1 + r.ov[1]) / 2), (u8)(255 * (1 + r.ov[2]) / 2), 255), 1);
        beyondLayer(spr::beyond::fg, 0.53f, &t);
        C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
    }
    // The scene's ambiance (TheBottomScene, TheCityScene, TheBeyondScene: ambianceName)
    const char* ambianceKey() const { return run.act >= 3 ? "AMBIANCE_BEYOND" : run.act == 2 ? "AMBIANCE_CITY" : "AMBIANCE_BOTTOM"; }
    void randomizeScene() {
        sfx::ambience(ambianceKey());   // AbstractScene.nextRoom ends in fadeInAmbiance (and the scene's constructor)
        if (inEnding()) return;                    // TheEndingScene.randomizeScene: nothing to pick
        if (inBeyond()) { randomizeBeyond(); return; }
        if (inCity()) { randomizeCity(); return; }
        Room& r = room;
        if (coin()) { r.solid = false; r.left = false; r.hollow = true; if (coin()) { r.solid = true; if (coin()) r.left = true; } }
        else { r.left = false; r.hollow = false; r.solid = true; if (coin()) r.left = true; }
        for (bool& b : r.ceil) b = coin();
        torches.clear();                                                                       // randomizeTorch
        auto T = [&](float x, float y, int sz = 1) { torches.push_back({x, y, sz, 0}); };
        if (coin(0.1f)) T(1790, 850, 0);
        if (r.hollow && !r.solid) { int roll = std::rand() % 3; if (roll == 0) { T(800, 768); T(1206, 768); } else if (roll == 1) T(328, 865, 0); }
        else if (!r.left && !r.hollow) { if (coin(0.75f)) { T(613, 860); T(613, 672); if (coin(0.3f)) { T(1482, 860); T(1482, 672); } } }
        else if (r.solid && r.hollow) {
            if (!r.left) { int roll = std::rand() % 4; if (roll == 0) { T(912, 790); T(912, 526); T(844, 658, 0); T(980, 658, 0); } else if (roll <= 2) T(1828, 720); }
            else if (coin(0.75f)) T(970, 874, 2);
        } else if (r.left && !r.hollow && coin(0.75f)) { T(970, 873, 2); T(616, 813); T(1266, 708); }
        r.green = coin();
        r.ov[0] = frand(0, 0.05f); r.ov[1] = frand(0, 0.2f); r.ov[2] = frand(0, 0.2f);
        fire.clear(); flares.clear();
        if (dust.empty() && !g_opt.noFx) for (int i = 0; i < 900; i++) updateScene();   // the scene was already alive before the fight
    }
    void updateScene() {
        if (inEnding()) { updateEnding(); return; }
        if (inBeyond()) return;                    // TheBeyondScene has no particles of its own
        if (inCity()) { updateCity(); return; }
        const float dt = 1.0f / 60;
        auto step = [&](std::vector<Part>& v) { for (size_t i = 0; i < v.size();) { if ((v[i].life -= dt) < 0) { v[i] = v.back(); v.pop_back(); } else i++; } };
        if (dust.size() < 96 && !g_opt.noFx) {                                                                  // DustEffect
            float t = frand(0.1f, 0.7f);
            Part d{spr::vfx_dust1 + std::rand() % 6, frand(0, 1920), frand(-100, 400) + 340, frand(-12, 12), frand(-12, 30), frand(0, 360), frand(-120, 120),
                   frand(0.1f, 0.8f), 0, 0, (u8)(255 * t), (u8)(255 * t), (u8)(255 * t), 1 - t, false, false};
            d.dur = d.life = frand(5, 14); dust.push_back(d);
        }
        if (fog.size() < 50 && !g_opt.noFx) {                                                                   // BottomFogEffect
            float t = frand(0.1f, 0.15f), rr = t + frand(0, 0.1f);
            Part f{spr::vfx_smoke1 + std::rand() % 3, frand(-200, 2120), 540 + frand(60, 410), frand(-200, 200), 0, 0, frand(-10, 10), frand(4, 6), 0, 0,
                   (u8)(255 * rr), (u8)(255 * t), (u8)(255 * std::min(1.0f, rr + frand(0, 0.05f))), 0, coin(), coin()};
            f.dur = f.life = frand(10, 12); fog.push_back(f);
        }
        for (auto& v : {&dust, &fog}) for (auto& p : *v) { p.x += p.vx * dt; p.y += p.vy * dt; p.rot += p.av * dt; }
        for (auto& p : fog) p.scale += dt / 3;
        if (!g_opt.noFx) for (auto& t : torches) {                                               // every 0.1 s: a flame and a flare
            if ((t.timer -= dt) >= 0) continue;
            t.timer = 0.1f;
            float yo = t.size == 0 ? -10 : t.size == 2 ? 14 : 0;
            const float fs[3][2] = {{0.5f, 1}, {1, 2}, {2, 3}}, ls[3][2] = {{3, 3.5f}, {4, 5}, {6, 7}};
            bool g = room.green;
            float vy = frand(1, 10);
            Part f{spr::vfx_fire1 + std::rand() % 3, t.x + frand(-3, 3), t.y + yo, 0, vy * vy, frand(-20, 20), 0, frand(fs[t.size][0], fs[t.size][1]), 0, 0,
                   (u8)(255 * (g ? frand(0.1f, 0.3f) : frand(0.6f, 1))), (u8)(255 * (g ? frand(0.5f, 0.9f) : frand(0.3f, 0.6f))), (u8)(255 * (g ? frand(0.1f, 0.3f) : frand(0, 0.3f))), 0, false, false};
            f.dur = f.life = frand(1.5f, 3); fire.push_back(f);
            Part l{spr::vfx_lightFlare1 + std::rand() % 2, t.x, t.y + yo, 0, 0, frand(0, 360), 0, frand(ls[t.size][0], ls[t.size][1]), 0, 0,
                   (u8)(255 * (g ? frand(0.1f, 0.3f) : frand(0.6f, 1))), (u8)(255 * (g ? frand(0.5f, 0.9f) : frand(0.4f, 0.7f))), (u8)(255 * (g ? frand(0.1f, 0.3f) : frand(0.2f, 0.3f))), 0, false, false};
            l.dur = l.life = frand(2, 3); flares.push_back(l);
        }
        for (auto& p : fire) p.y += p.vy * dt;
        step(dust); step(fog); step(fire); step(flares);
    }
    void part(const Part& p, float a, float z, float flip = 1) {
        C2D_ImageTint t; C2D_PlainImageTint(&t, C(p.r, p.g, p.b, (u8)(255 * std::min(1.0f, std::max(0.0f, a)))), 1);
        float s2 = p.scale * kGame;
        drawCentred(img(g_sheet, p.spr), gx(p.x), gy(p.y), z, p.rot * 3.14159265f / 180, &t, s2 * (p.flipX ? -1 : 1) * flip, s2 * (p.flipY ? -1 : 1));
    }
    void layer(int id, float z, float darken = 0) {   // darken: the colour times (1 - darken), as sb.setColor(GRAY) does at 0.5
        C2D_ImageTint t; C2D_PlainImageTint(&t, C(0, 0, 0, 255), darken);
        C2D_DrawImageAt(img(g_scene, id), spr::scene::kOffset[id][0], spr::scene::kOffset[id][1], z, darken > 0 ? &t : nullptr, 1, 1);
    }
    // renderCombatRoomBg: bg, the fog, mg, the walls (the solid one GRAY behind a hollow one), the ceiling and its
    // pieces, the torches and their flames and flares (additive), then the overlay colour (src * src + dst).
    void sceneBack() {
        PROF("back");
        stereo::Plane sp(-10, 60); stereo::Overscan os;           // z 0.10 to 0.125: 4 px behind the screen, the near walls 2.5
        if (inEnding()) { draw(g_sheet, spr::end_bg, 0, 0, 0.10f); return; }
        if (inBeyond()) { beyondBack(); return; }
        if (inCity()) { cityBack(); return; }
        layer(spr::scene::bg, 0.10f);
        soft(true);
        for (auto& f : fog) {
            float e = f.dur - f.life;
            float a = e < 5 ? 0.3f * fade(e / 5) : f.life < 5 ? 0.3f * fade(f.life / 5) : 0.3f;
            part(f, a, 0.105f);
        }
        soft(false);
        layer(spr::scene::mg, 0.11f);
        if (room.solid) layer(spr::scene::solid, 0.111f, room.hollow && (room.solid || room.left) ? 0.5f : 0);
        if (room.hollow) layer(spr::scene::hollow, 0.112f);
        if (room.left) layer(spr::scene::left, 0.113f);
        layer(spr::scene::ceiling, 0.114f);
        for (int i = 0; i < 6; i++) if (room.ceil[i]) layer(spr::scene::c1 + i, 0.115f + i * 0.0005f);
        if (!g_opt.noFx) for (auto& t : torches) {
            C2D_ImageTint ti; C2D_AlphaImageTint(&ti, 0.4f);
            float sz = t.size == 0 ? 0.6f : t.size == 2 ? 1.4f : 1;
            C2D_DrawImageAtRotated(img(g_sheet, spr::vfx_torch), gx(t.x), gy(t.y - 24), 0.12f, 0, &ti, sz * kGame, sz * kGame);
        }
        additive(true);
        for (auto& l : flares) {                       // LightFlare*: up to 0.2 over the first second, then down
            float u = l.life / l.dur, a = l.dur - l.life < 1 ? 0.2f * (1 - fade(u)) : 0.2f * fade(u);
            part(l, a, 0.121f);
        }
        for (auto& f : fire) part(f, 0.75f * fade(f.life / f.dur), 0.122f);
        C2D_DrawRectSolid(-8, 0, 0.125f, 416, 240, C((u8)(255 * room.ov[0] * room.ov[0]), (u8)(255 * room.ov[1] * room.ov[1]), (u8)(255 * room.ov[2] * room.ov[2]), 255));
        additive(false);
    }
    // renderCombatRoomFg: the dust, then fg, in front of the creatures.
    void sceneFront() {
        PROF("front");
        stereo::Plane sp = stereo::flat(1.5f); stereo::Overscan os;
        if (inEnding()) { endingFront(); return; }
        if (inBeyond()) { beyondFront(); return; }
        if (inCity()) { cityFront(); return; }
        soft(true);
        for (auto& d : dust) {
            float h = d.dur / 2, a = d.life > h ? fade(d.dur - d.life) : fade(d.life / h);
            part(d, a * d.base, 0.52f);
        }
        soft(false);
        layer(spr::scene::fg, 0.53f);
    }

    // Souls and their trails cross both screens: the top screen draws the part above the gap.
    void soulsOnTop() {
        PROF("souls");
        const float ox = 40, oy = 240 + kScreenGap;
        additive(true);
        C2D_Image dot = img(g_sheet, spr::vfx_blurDot2);
        for (auto& d : trail) if (d.y < 0) {
            float sc = (d.life < 0.25f ? d.life : d.life - 0.25f) * 22 * kSoulK;
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 102, 25, (u8)(255 * 0.18f * fade(d.life / 0.5f))), 1);
            C2D_DrawImageAtRotated(dot, d.x + ox, d.y + oy, 0.9f, 0, &t, sc, sc);
        }
        additive(false);
        for (auto& g : ghosts) if (g.soul && g.y < 0) soulCard(g, ox, oy, 0.89f);
    }
    // A monster's name over its column of the enemy turn, cut to a word where it doesn't fit (one alone has the room to itself).
    static std::string columnName(const Monster* m, float gap) {
        std::string nm = monsterName(m->id);
        if (textWidth(F_BOLD, nm.c_str()) <= gap - 2) return nm;
        const size_t sp = nm.find(' ');
        if (sp == std::string::npos) return nm;
        return m->id == "SpireShield" || m->id == "SpireSpear" ? nm.substr(sp + 1) : nm.substr(0, sp);   // both begin with "Spire"
    }
    void drawTop(bool inspect) {
        applyShake();   // ScreenShake: the whole top screen; reset by the frame loop before the bottom screen
        const bool ownScene = roomUi && roomUi->drawScene();      // a room with its own scene (the campfire)
        if (!ownScene) sceneBack();
        char b[96];

        auto alive = living();
        auto drawCreature = [&](const Creature* cr) {
            Anim& a = animOf(cr);
            const bool esc = !cr->isPlayer && !cr->isDying && static_cast<const Monster*>(cr)->isEscaping;
            if (gone(cr) && (esc ? a.escT >= 3 : a.deathT <= 0)) return;
            skeletonFor(cr);
            float cx = creatureX(cr), h = a.top;
            float ox = 0;
            gfx::SpineTint tint;
            if (a.tintT > 0) { tint.r = ease::lerp(1, a.tintC[0], a.tintT); tint.g = ease::lerp(1, a.tintC[1], a.tintT); tint.b = ease::lerp(1, a.tintC[2], a.tintT); }
            if (a.shake > 0) { tint.flash = 0.45f; tint.fr = 1.0f; tint.fg = 0.16f; tint.fb = 0.16f; }
            if (gone(cr) && !esc) tint.a = a.deathA;
            tint.a *= mintyFade(cr);
            if (esc && a.escT >= 0) { tint.flipX = -1; ox = 400 * kGame * std::min(a.escT, 3.0f); }   // flipHorizontal, drawX += 400 / s
            const bool turned = cr == &c->player && c->playerFlip;    // Surrounded: turned to the monster on the left
            if (turned) tint.flipX = -1;
            if (cr == &c->player && playerEscapeT >= 0) {             // flipHorizontal, drawX -= 400 game px a second
                tint.flipX = -1; ox = -400 * kGame * std::min(playerEscapeT, 2.5f);
                if (c->smoked && !c->player.isEscaping) return;       // gone off the left edge
            }
            float floor = creatureFloor(cr); const float barX = ox, cx0 = cx;
            if (cr->id == "Hexaghost") drawGhost(cr, cx + ox, floor, tint.a);
            else if (cr->id == "BronzeOrb") { if (a.doll) dollOrb(*a.doll, tint.a, 0.5f); else drawOrb(cr, cx + ox, floor, tint.a, 0.5f); }
            else if (a.sk) {                                  // feet (the skeleton origin) on the spot
                { PROF("pose"); const bool still = pace::dry && !a.sk->drawList().empty() && (a.doll || a.st->pass());   // not drawn: the pose can wait
                if (a.doll) { if (!still) a.doll->pose(*a.sk, a.dollX, a.dollY); cx = a.dollX * kFieldScale; floor = 180 - a.dollY * kFieldScale; ox = 0; tint.flipX = a.doll->flip; }
                else if (!still) a.st->apply(*a.sk);
                if (a.st->fired && !viewPile && !settingsUp() && rwMode == RW_NONE &&       // SlimeAnimListener (not with a screen up)
                    (cr->id == "AcidSlime_L" || cr->id == "AcidSlime_M" || cr->id == "AcidSlime_S" || cr->id == "SpikeSlime_S")) for (int n = a.st->fired; n--;) {
                    static const char* const kBlink[4] = {"SLIME_BLINK_1", "SLIME_BLINK_2", "SLIME_BLINK_3", "SLIME_BLINK_4"}; sfx::play(kBlink[std::rand() % 4]); FIGHTLOG("blink"); }
                if (!still && !a.doll) a.sk->finish(); }
                // follow the pose (Lagavulin stands up, attacks reach out), smoothed so idles don't jitter the UI
                float x0, y0, x1, y1; a.sk->bounds(x0, y0, x1, y1);
                const float ks = kSpineScale * a.k;
                if (!a.fixedHb && !a.doll) {
                    // the first drawn pose sets it outright: the setup pose at time 0 can be far from the idle
                    // (Deca's), and easing from it slid the intent up, trailing its particles down the body
                    const float k = a.hbLive ? 0.12f : 1.0f; a.hbLive = true;
                    a.top += (y1 * ks - a.top) * k;
                    a.left += (-x0 * ks - a.left) * k; a.right += (x1 * ks - a.right) * k;
                }
                const bool ao = cr->id == "AwakenedOne";
                if (ao) drawWings(a, cx + ox, floor, ks, true);
                { PROF("spine"); gfx::spineDraw(*a.sk, *a.asset, cx + ox, floor, ks, tint); }
                if (ao) drawWings(a, cx + ox, floor, ks, false);
                mintyByrd(cr, a, cx + ox, floor, ks);
                if (a.eyeSk && a.eyeBone >= 0 && a.eyeBone < (int)a.sk->bones.size()) {   // the eye at the body's eye_anchor
                    a.eyeSt->apply(*a.eyeSk); a.eyeSk->finish();
                    const spine::Bone& eb = a.sk->bones[a.eyeBone];
                    gfx::spineDraw(*a.eyeSk, *a.eyeAsset, cx + ox + eb.worldX * ks * tint.flipX, floor - eb.worldY * ks, ks, tint);
                }
            }
            cx = cx0; ox = barX;
            const bool dead = cr->isDying && !cr->isPlayer;          // its bar and powers stay, fading, until it is gone
            if (gone(cr) && !dead) {                                 // escaping: the bar and powers fade (12/s) as it runs
                if (!esc || (a.escA -= a.escA * 12 / 60) < 0.01f) { a.escA = 0; return; }
            }
            if (!cr->isPlayer && c->player.isDead) return;           // AbstractMonster.render: no bars once the player is dead
            if (cr == &c->player && playerEscapeT >= 0) return;      // hideHealthBar: hbAlpha 0 (bar, block, powers)
            // one row of bars for every unit, so neighbours' bars line up
            bool tight = cr != &c->player && crowded(cr);
            float bw, bx, by; barGeom(cr, bx, by, bw); bx += ox;
            float popA = battleStarted ? a.escA : 0, popY = 0;       // hbAlpha and hbYOffset: the powers come in with the bar
            if (a.hbShow > 0) { const float t = 1 - a.hbShow / 42.0f; popA *= ease::fade(t); popY = ease::lerp(60 * kGame, 0, ease::exp10Out(t)); }
            if (a.lastBlock > 0 && cr->currentBlock == 0 && !cr->isDying && !cr->isDead) addFx(FxBlockBreak, cr, 66);
            else if (cr->currentBlock > 0 && cr->currentBlock < a.lastBlock) {   // loseBlock, some left: Color.SCARLET at 5x
                a.blockScale = 5; a.blockCol[0] = 1; a.blockCol[1] = 52 / 255.0f; a.blockCol[2] = 28 / 255.0f;
            }
            a.lastBlock = cr->currentBlock;
            PROF("bars");
            healthBar(cr, bx, by, bw, tight);
            if (!dead) mintyThief(cr, cx + ox, floor, a.right);
            int idx = cr == &c->player ? 0 : c->monsterIndex(static_cast<const Monster*>(cr));
            {   // power icons, amount at the icon's lower right in 04b03 (AbstractPower.renderAmount)
                float px = bx - 6, py = by + (tight ? 19 : 12) + (tight && (idx & 1) && barLift(cr) == 0 ? 11 : 0) - popY;
                const float pwA = a.deadA * popA;
                C2D_ImageTint pt; C2D_AlphaImageTint(&pt, pwA); const u8 pa = (u8)(255 * pwA);
                for (auto it = a.amt.begin(); it != a.amt.end();) it = cr->hasPower(it->first.c_str()) ? std::next(it) : a.amt.erase(it);   // gone: one applied again is new
                if (pwA > 0) for (auto& pw : cr->powers) {
                    if (px + 13 > bx + bw + 10) { px = bx - 6; py += 14; }
                    int ic = powerIcon(pw->id == "BackAttack" && cr->id != "SpireShield" ? "BackAttackR" : pw->id);
                    if (ic >= 0) {
                        C2D_DrawImageAt(img(g_sheet, ic), px, py, 0.68f, pwA < 1 ? &pt : nullptr, 1, 1);   // over the intent (0.66-0.67)
                        // GainPowerEffect (2 s): the icon at 3x shrinking to 1x (exp5Out over 1.5 s) at alpha 0.5, then fading
                        for (auto& f : a.iconFlash) if (f.first == pw->id) {
                            float d = 2 - f.second / 60.0f, sc, al = 0.5f;
                            if (d > 0.5f) sc = ease::lerp(3, 1, ease::exp5Out(-(d - 2) / 1.5f));
                            else { sc = 1; al = ease::lerp(0.5f, 0, ease::fade(1 - d)); }
                            C2D_Image big = img(g_sheet, powerIconBig(ic));
                            float k = sc * 12.0f / std::max(big.subtex->width, big.subtex->height);
                            additive(true);
                            C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * al)), 0);
                            C2D_DrawImageAtRotated(big, px + 6, py + 6, 0.685f, 0, &t, k, k);
                            additive(false);
                        }
                    }
                    else { char nm[4]; std::snprintf(nm, sizeof nm, "%.2s", pw->id.c_str()); drawText(F_TINY, nm, px, py + 2, 0.68f, kGold); }
                    // AbstractPower.renderAmount: above 0 in pure green, or white if turn-based; below 0 in pure red
                    // only if the power can go negative; otherwise no number
                    if (pw->amount > 0 || (pw->amount < 0 && pw->canGoNegative)) {
                        std::snprintf(b, sizeof b, "%d", pw->amount);
                        u32 col = pw->amount < 0 ? C(255, 0, 0, pa) : pw->isTurnBased ? C(255, 255, 255, pa) : C(0, 255, 0, pa);
                        setOutlineColor(C(64, 64, 64, pa));   // powerAmountFont borderColor DARK_GRAY
                        auto [am, fresh] = a.amt.try_emplace(pw->id, pw->amount, 1.0f); (void)fresh;
                        float& fs = am->second.second;            // stackPower / reducePower: fontScale 8, back to 1 at 10/s
                        if (am->second.first != pw->amount) {
                            static const char* const kQuiet[] = {"Time Warp", "Invincible", "Malleable", "Panache", "Burst", "Amplify", "Double Tap", "DuplicationPower", "FreeAttackPower"};
                            const bool quiet = std::any_of(std::begin(kQuiet), std::end(kQuiet), [&](const char* q) { return pw->id == q; });   // these set amount themselves
                            am->second.first = pw->amount; if (!quiet) fs = 8;
                        }
                        else if (fs != 1 && (fs = ease::follow(fs, 1, 10.0f / 60)) - 1 < 0.05f) fs = 1;
                        if (fs > 1.3f) {                          // right-top aligned as it shrinks (from the large face: the 6 px one would be blocks)
                            const float k = fs * textWidth(F_TINY, "0") / textWidth(F_BIG, "0"), w = textWidth(F_BIG, b) * k;
                            drawTextInkCentred(F_BIG, b, px + 15 - w / 2, py + 7 + 3.5f * fs, 0.691f, col, k);
                        } else if (modui::minty(modui::M_BIGPOW)) drawTextInkCentred(F_SMALL, b, px + 15 - textWidth(F_SMALL, b) / 2, py + 10, 0.69f, col);
                        else drawText(F_TINY, b, px + 15, py + 6, 0.69f, col, 2);
                        setOutlineColor(0);
                    }
                    px += 15;
                }
            }
            if (cr != &c->player && !dead) {
                PROF("intent");
                const Monster* m = static_cast<const Monster*>(cr);
                if (a.intentSeq != m->intentSeq) {   // createIntent: from nothing again, a change of mind mid-turn too
                    const bool again = a.intentSeq >= 0 && battleStarted && !(c->turn <= 1 && !enemyPhase && a.intentTarget == 0);
                    a.intentSeq = m->intentSeq;
                    if (again) { a.intentA = 0; a.intentTarget = 1; a.ipTimer = 0.5f; a.acted = false; }
                }
                // intentAlpha: in over 1 s after showIntent, out over 1.5 s once the monster acts
                if (a.intentA < a.intentTarget) a.intentA = std::min(a.intentTarget, a.intentA + 1.0f / 60);
                else if (a.intentA > a.intentTarget) a.intentA = std::max(0.0f, a.intentA - 1.0f / 90);
                bool tight = crowded(m) && barLift(m) == 0;             // stagger crowded intents on two rows
                // refreshIntentHbLocation every frame: on the hitbox, so it follows a lunge (animX) but not a hop (animY)
                if (!a.acted) a.intentSpr = intentIcon(m);
                if (a.intentSpr >= 0) {
                    C2D_Image im = img(g_sheet, a.intentSpr);
                    a.iy = std::max(30.0f, baseFloor(m) - h - 26 - (tight && (idx & 1) ? 14 : 0)) + im.subtex->height / 2.0f;
                    a.ix = cx;
                }
                // render(): the intent (its vfx, icon and damage) only for a living, staying monster with an intent
                const bool showIntent = !m->isDying && !m->isEscaping && !c->player.isDead && m->intent != Intent::None && !c->hasRelic("Runic Dome");
                if (showIntent) drawIntentParts(a, true, 0.659f);    // renderIntentVfxBehind
                // renderIntent: no icon for UNKNOWN (its UnknownParticleEffects are the "?") or STUN (no image)
                const bool iconless = m->intent == Intent::Unknown || m->intent == Intent::Stun;
                if (m->intent == Intent::Debuff || m->intent == Intent::StrongDebuff) a.intentAngle += 150.0f / 60;
                else a.intentAngle = 0;
                if (showIntent && a.intentA > 0 && a.intentSpr >= 0) {
                    C2D_Image im = img(g_sheet, a.intentSpr);
                    // BobEffect: 5 px at 4 rad/s, its own phase per monster; it keeps going while the intent fades
                    // out (the FlashIntentEffect below sits on the intent hitbox, without it)
                    float bob = std::sin(blink * 4.0f / 60 + idx * 1.7f) * 5 * kGame;
                    float ia = a.intentA, x0 = a.ix - im.subtex->width / 2.0f, y0 = a.iy + bob - im.subtex->height / 2.0f;
                    C2D_ImageTint t; C2D_AlphaImageTint(&t, ia);
                    // soft: the icon's feathered edge (and the whole icon while it fades) would write depth through the
                    // alpha test and cut a clear halo out of the effects drawn after it, so it paints colour only
                    soft(true);
                    if (!iconless) {   // rotation: libGDX turns counter-clockwise, citro2d (y down) clockwise
                        if (a.intentAngle != 0) C2D_DrawImageAtRotated(im, a.ix, a.iy + bob, 0.66f, -a.intentAngle * 3.14159265f / 180, &t, 1, 1);
                        else C2D_DrawImageAt(im, x0, y0, 0.66f, &t, 1, 1);
                    }
                    soft(false);
                }
                if (showIntent) drawIntentParts(a, false, 0.665f);   // renderIntentVfxAfter
                bool atk = m->intent == Intent::Attack || m->intent == Intent::AttackDefend || m->intent == Intent::AttackBuff || m->intent == Intent::AttackDebuff;
                if (showIntent && atk && a.intentA > 0) {   // renderDamageRange: left-top at (cX - 30, cY + bob - 12), intentColor
                    if (m->intentMulti >= 0) std::snprintf(b, sizeof b, "%dx%d", m->intentDmg, m->intentMulti);   // isMultiDmg, one hit too
                    else std::snprintf(b, sizeof b, "%d", m->intentDmg);
                    if (m->intentMulti >= 0 && modui::minty(modui::M_SUM)) std::snprintf(b, sizeof b, "%dx%d (%d)", m->intentDmg, m->intentMulti, m->intentDmg * m->intentMulti);
                    float bob = std::sin(blink * 4.0f / 60 + idx * 1.7f) * 5 * kGame;
                    soft(true);
                    drawText(F_BOLD, b, a.ix - 30 * kGame, a.iy + bob + 12 * kGame - 2, 0.667f, C(255, 255, 255, (u8)(255 * a.intentA)), 0);
                    soft(false);
                }
            }
        };
        if (!ownScene) {
            drawSpikes();   // renderBehind: under the creatures
            drawCardVfx(true, 0.551f);
            drawEndFx(true);
            drawEmpower();
            drawMvfxBehind();   // renderBehind: the room tint, the staff's fire, half the Torch Heads' fire
            drawOrbs(true);     // OrbFlareEffect and the orbs' passive effects render behind
            if (!gone(&c->player) && playerEscapeT < 0) drawOrbs(false);   // AbstractPlayer.render: the orbs, then the body
            drawCreature(&c->player);
            for (auto& m : c->monsters) drawCreature(m.get());
            mintyIncoming();
            sceneFront();
        }
        // AbstractDungeon.render: the room and its event, then the effects (effectList: speech, slashes, numbers), then the
        // screens (shop, boss relics), then the top bar and the banners
        const bool under = roomUi && roomUi->underFx();
        if (under) roomUi->drawTop();

        if (!ownScene) { PROF("names"); enemyNames(); intentFlashes(); }   // AbstractMonster.render's last, and its FlashIntentEffects over every monster
        std::vector<Creature*> units(alive.begin(), alive.end()); units.push_back(&c->player);
        for (Creature* u : units) {                     // updateReticle: in at 3/s, springing out from 15 px inside over 1 s
            Anim& r = animOf(u);
            if (reticled(u)) { r.retA = std::min(1.0f, r.retA + 3.0f / 60); r.retT = std::min(1.0f, r.retT + 1.0f / 60); } else r.retA = r.retT = 0;
        }
        for (Creature* m : units) if (!ownScene && animOf(m).retA > 0) {   // the game's reticle corners around the target
            Anim& am = skeletonFor(m); float h = am.top + 10;
            float w = 2.0f * (am.left < am.right ? am.left : am.right) + 10;     // centred on the feet; weapons stick out
            if (w < 30) w = 30;
            float cx = creatureX(m), x0 = cx - w / 2, y0 = creatureFloor(m) - h + 5;
            const float pulse = -ease::lerp(15 * kGame, 0, ease::elasticOut(am.retT));
            C2D_Image rc = img(g_sheet, spr::ui_reticle);
            const float pi = 3.14159265f;
            soft(true);
            for (int s = 1; s >= 0; s--) {                       // its shadow (a quarter, 4 px off), then itself
                C2D_ImageTint rt; if (s) C2D_PlainImageTint(&rt, C(0, 0, 0, (u8)(255 * am.retA / 4)), 1); else C2D_AlphaImageTint(&rt, am.retA);
                const float z = s ? 0.6995f : 0.7f, l = x0 - pulse + 4.5f + s, r = x0 + w + pulse - 4.5f + s, t = y0 - pulse + 4.5f + s, b2 = y0 + h + pulse - 4.5f + s;
                C2D_DrawImageAtRotated(rc, l, t, z, 0, &rt, 1, 1); C2D_DrawImageAtRotated(rc, r, t, z, pi / 2, &rt, 1, 1);
                C2D_DrawImageAtRotated(rc, r, b2, z, pi, &rt, 1, 1); C2D_DrawImageAtRotated(rc, l, b2, z, -pi / 2, &rt, 1, 1);
            }
            soft(false);
        }
        { float sx, sy; if (arrowStart(sx, sy)) drawArrow(sx, sy); }   // from the held card, below this screen
        drawGhostParts();
        drawMvfx(); drawEndFx(false);
        drawCardVfx(false, 0.752f);
        drawFx();
        drawShown();
        additive(true);
        for (auto& h : healLines) if (h.stagger <= 0) {
            float u = h.life / h.dur, sc = u * kGame, a = std::min(1.0f, (u > 0.5f ? 1 - u : u) + frand(0, 0.2f));
            // the coloured streak, then a pale core drawn twice over it (1.5 wide, 1.2-2.4 long)
            C2D_ImageTint t; C2D_PlainImageTint(&t, h.green ? C(128, 255, 0, (u8)(255 * a)) : C(255, 255, 128, (u8)(255 * a)), 1);
            const float r90 = -3.14159265f / 2;
            C2D_DrawImageAtRotated(img(g_sheet, spr::vfx_strikeLine2), h.x, h.y, 0.77f, r90 - frand(-2, 2) * 3.14159265f / 180, &t, sc * frand(0.7f, 2), sc * 0.8f);
            C2D_PlainImageTint(&t, C(255, 255, 178, (u8)(255 * a)), 1);
            for (int k = 0; k < 2; k++)
                C2D_DrawImageAtRotated(img(g_sheet, spr::vfx_strikeLine3), h.x, h.y, 0.771f, r90, &t, sc * 1.5f, sc * frand(1.2f, 2.4f));
        }
        additive(false);
        // the damage and heal numbers: over the fight here; in a room after the room's own top (its dialog shade and
        // text sit lower, and a number drawn first would keep them off its whole glyph cells: the heart's hits)
        auto drawPopups = [&]() {
        setOutlineColor(C(64, 64, 64));   // damageNumberFont borderColor DARK_GRAY
            for (int i = 0; i < g_popN; i++) { Popup& p = g_pop[i]; float t = 1.0f - p.life / 60.0f;
                (void)t;
                float half = p.dur / 2.0f, a = p.life < half ? p.life / half : 1, el = (p.dur - p.life) / 60.0f;
                if (p.heal) drawTextScaled(F_BIG, p.s, p.x, p.y, 0.78f, C(128, 255, 0, (u8)(255 * a)), std::max(0.01f, 3.0f * p.life / p.dur) / 1.2f);
                else if (p.big) {
                    u8 gb = (u8)(255 * std::min(1.0f, el * 4));                          // Color.RED -> white
                    float sc = ease::lerp(6.0f, 1.2f, ease::pow4Out(1 - p.life / (float)p.dur)) / 1.2f;
                    drawTextScaled(F_BIG, p.s, p.x, p.y, 0.78f, C(255, gb, gb, (u8)(255 * a)), sc);
                } else drawText(F_BOLD, p.s, p.x, p.y - 10, 0.78f, (p.col & 0x00FFFFFF) | ((u32)(255 * a) << 24), 1); }
            for (auto& s : g_sums) {                      // SumDamageEffect: scale 2.3 -> 1.3, fading over its last second
                char b[16]; std::snprintf(b, sizeof b, "%d", s.amt);
                drawTextScaled(F_BIG, b, s.x, std::max(34.0f, s.y), 0.781f, withAlpha(kGold, std::min(1.0f, s.d)), (s.d / 2.5f + 1.3f) / 1.2f);
            }
            setOutlineColor(0);
        };
        if (!roomUi) drawPopups();
        if ((playedHeld || playedBurn >= 0) && playedCard) {   // rises in from the hand below and holds while in use
            float x = 164, y = 56, w = 72, a = 1;
            if (playedT < 8) { float e = 1 - (playedT / 8.0f); e *= e; y = 56 + 190 * e; }
            if (playedBurn >= 0) a = std::max(0.0f, std::min(1.0f, 1 - (0.7f - playedBurn) * 2));   // fadingOut: 2 a second
            if (a > 0) drawCardFace(playedCard, x, y, 0.75f, w, a);
        }
        drawBurn(false, 0.76f);
        if (!bubbles.empty()) soft(true);
        for (auto& b : bubbles) {                                    // clouds, then the words over them
            for (auto& cl : b.clouds) {
                C2D_ImageTint t; C2D_PlainImageTint(&t, C(cl.r, cl.g, cl.b, (u8)(255 * std::max(0.0f, cl.a))), 1);
                float k = cl.scale * kBub * 128 / 64;                    // packed at half of the 128 px art
                C2D_DrawImageAtRotated(img(g_sheet, cl.small ? spr::dlg_cloud_s : spr::dlg_cloud_l), cl.x + cl.fx * kBub, cl.y - cl.fy * kBub, 0.83f, 0, &t, k, k);
            }
            if (b.text) drawWords(*b.text, F_SMALL, 0.835f);
        }
        if (!bubbles.empty()) soft(false);
        if (!(roomUi && roomUi->drawsSpeech())) drawSpeech();
        drawRelicFx();
        barZ = kBarMain; barMain = true; drawTopPanel(); barMain = false; barZ = 0;
        if (roomUi && !under) roomUi->drawTop();
        drawBanner();
        auto o = c->outcome();
        if (rwMode != RW_NONE && viewPile != 4) rewardsTop();
        soulsOnTop();
        if (inspect && focus < (int)c->hand.size()) { PROF("inspect"); drawInspect(); }
        { PROF("einspect"); enemyInspectTop(); }
        { PROF("viewer"); viewerTop(); }
        drawCoins();
        drawMvfx(true);                                  // the shared card effects' sparks, curls and imprints, over the room
        if (roomUi) drawPopups();                         // a room's numbers last, over its effects (StrikeEffect's queue order)
    }
    // The grid select's top screen: the tip (and how many are picked), or the D-pad's card large; in the confirm view
    // "Confirm Your Selection" over the card and its upgraded copy (renderArrows' arrow between them, the copy's
    // changed numbers in green) or the picked cards.
    float confT = 0, arrowT = 0;   // the confirm view's age (its cards easing in) and renderArrows' arrowTimer (2/s)
    // HandCardSelectScreen with anyNumber (Gambling Chip, Purity, Forethought+): the fight stays in view, the message
    // centred near the top in cream (buttonLabelFont at HEIGHT - 180), and the picked cards risen into a row in the
    // middle (refreshSelectedCards: HEIGHT / 2 + 160, 240 apart, closer as more come), each easing to its place.
    std::vector<float> handPickX;
    void handPickTop(float a) {
        const int n = (int)gsel.picked.size(); std::string tip = gsel.tip;
        if (gsel.need > 1 && gsel.need < (int)gsel.pool.size()) tip += "  " + std::to_string(n) + "/" + std::to_string(gsel.need);   // port: how many of the most allowed
        C2D_DrawRectSolid(-8, 0, 0.94f, 416, 240, C(0, 0, 0, (u8)(110 * a)));   // port: a light dim so the words read
        setOutlineColor(C(0, 0, 0)); ui::setShadow(1, 0.5f);
        float fit = std::min(1.0f, 384.0f / std::max(1.0f, textWidth(F_BOLD, tip.c_str())));   // one line, as the game's
        drawTextScaled(F_BOLD, tip.c_str(), 200, g_rules.blights.empty() ? 56 : 76, 0.95f, withAlpha(kCream, a), fit);
        setOutlineColor(0); ui::setShadow(0, 0);
        if ((int)handPickX.size() != n) handPickX.resize(n, 200);
        const float W = 66, gap = n <= 1 ? 0 : std::min(W + 10, 330.0f / (n - 1)), x0 = 200 - gap * (n - 1) / 2;
        for (int i = 0; i < n; i++) {
            handPickX[i] = ease::lerp(handPickX[i], x0 + gap * i, 0.25f);
            drawCardFace(gselCard(gsel.picked[i]), handPickX[i] - W / 2, 92, 0.95f + i * 0.002f, W, a);
        }
    }
    void gridTop(float a) {
        if (gsel.anyNumber && !gsel.justConfirm && !gsel.pool.empty() && viewSel < 0 && !gsel.confirmUp) { handPickTop(a); return; }
        if (gsel.confirmUp || viewSel >= 0) C2D_DrawRectSolid(-8, 0, 0.94f, 416, 240, C(0, 0, 0, (u8)(230 * a)));
        else backdrop(0.94f, a, fadeRgb(2));
        if (gsel.confirmUp && !gsel.picked.empty()) {
            // the title under the relic row (it is drawn again over the views, y 35 +- 12), above the cards' cost orbs,
            // which stand ~9 px over them
            drawTextInkCentred(F_BOLD, spr::kGridSelectText[2], 200, 56, 0.95f, C(255, 237, 167));
            const Card* k = gselCard(gsel.picked[0]);
            // Port motion: the card rises into place and grows from 0.9 (0.25 s, exp-out); its upgraded copy comes out
            // from behind it to the right (0.35 s, after 0.1 s), so the change reads as one card becoming the other.
            float e1 = ease::pow3Out(std::min(1.0f, confT / 0.25f)), e2 = ease::pow3Out(std::max(0.0f, std::min(1.0f, (confT - 0.1f) / 0.35f)));
            if (gsel.forUpgrade) {
                static Card up; up = *k; up.upgrade();
                const float W = 112, top = 76, lx = 200 - 24 - W, rx = 200 + 24;
                float w1 = W * (0.9f + 0.1f * e1);
                CardGrow grow(W, W); drawCardFace(k, lx + (W - w1) / 2, top + (W - w1) * 0.7f + 10 * (1 - e1), 0.951f, w1, a * e1);
                if (e2 > 0) drawCardFace(&up, lx + (rx - lx) * e2, top, 0.95f, W, a * std::min(1.0f, e2 * 1.5f), false, k);
                // renderArrows: three arrows 64 apart, each 0.8 + (cos(arrowTimer - 0.8 i) + 1) / 8, a wave left to right
                C2D_Image ar = img(g_sheet, spr::ui_upgrade_arrow);
                C2D_ImageTint at; C2D_AlphaImageTint(&at, a * e2);
                for (int i = 0; i < 3; i++) {
                    float sc = 0.8f + (std::cos(arrowT - 0.8f * i) + 1) / 8;
                    C2D_DrawImageAtRotated(ar, 200 - 14 + 14 * i, top + W * 0.7f, 0.96f, 0, &at, sc * 0.5f, sc * 0.5f);
                }
            } else {
                int n = (int)gsel.picked.size(); float w = n == 1 ? 112 : std::min(112.0f, 380.0f / n - 8), x0 = 200 - (n * (w + 8) - 8) / 2;
                for (int i = 0; i < n; i++) {
                    float ei = ease::pow3Out(std::max(0.0f, std::min(1.0f, (confT - 0.05f * i) / 0.25f)));
                    drawCardFace(gselCard(gsel.picked[i]), x0 + i * (w + 8), 76 + 10 * (1 - ei), 0.95f + i * 0.002f, w, a * ei);
                }
            }
            return;
        }
        if (viewSel >= 0 && viewSel < (int)gsel.offer.size()) { inspectBody(gselCard(gsel.offer[viewSel]), 0.945f, 26); return; }
        // the tip, and under it what is picked so far (or, to be confirmed, what is coming)
        std::vector<Card*> show;
        if (gsel.justConfirm) show = gsel.pool; else if (gsel.need > 1) for (int d : gsel.picked) show.push_back(const_cast<Card*>(gselCard(d)));
        const float tipY = gsel.justConfirm || gsel.need > 1 ? g_rules.blights.empty() ? 56 : 74 : 84, cntY = tipY + 30;
        ui::drawWrapped(F_BIG, gsel.tip.c_str(), 40, tipY, 320, 0.95f, C(255, 237, 167), 1);
        showCards(show, 200, g_rules.blights.empty() ? 116 : 124, 0.951f, 76, 384, a);   // under the blights' row
        if (gsel.justConfirm) {}
        else if (gsel.anyNumber) {
            char b[32]; std::snprintf(b, sizeof b, "%d", (int)gsel.picked.size());
            drawText(F_BOLD, b, 200, cntY, 0.95f, kCream, 1);
        } else if (gsel.need > 1) {
            char b[32]; std::snprintf(b, sizeof b, "%d / %d", (int)gsel.picked.size(), gsel.need);
            drawText(F_BOLD, b, 200, cntY, 0.95f, kCream, 1);
        }
        if (gsel.offer.empty()) drawText(F_BODY, tr("No cards to choose"), 200, 160, 0.95f, C(170, 170, 170), 1);
    }
    // The views' top-screen half: the cards five to a row at the hand's size (MasterDeckViewScreen draws them in rows
    // of five), or the act's map; the top bar stays over them.
    void viewerTop() {
        if (!viewPile) return;
        stereo::Plane sp = stereo::over(0.935f);
        float a = std::min(1.0f, viewT * 4);
        if (viewPile == 4) {                              // DungeonMapScreen.open: showBlackScreen, 0.85 over the room
            mapUpdate();
            C2D_DrawRectSolid(-8, 0, 0.935f, 416, 240, C(0, 0, 0, (u8)(217 * a)));
            drawMap(a); legend(a); mintyMiniMap(a); mintyBossName(a);
            if (actTitleT > 0) {                          // LevelTransitionTextOverlayEffect (not higher): centred
                float ta = actTitleT > 4 ? 1 - ease::pow5Out((actTitleT - 4) / 4) : std::min(1.0f, fade(actTitleT / 2.5f));
                ta *= a;                                  // with the map (the tutorial's question holds it closed)
                const int k = 2 * std::min(run.act, 4);
                // no depth written: its half-clear edge and shadow would cut what is drawn after it out in their shape. The
                // outline goes ahead of the letters as it fades (it lies under them, and showed through)
                soft(true); ui::setOutlineAlpha(0.85f * ta);
                ui::setShadow(1, 0.25f); setOutlineColor(C(20, 24, 34));   // port: outlined, as it stands on the pale sheet
                drawTextInkCentred(F_BOLD, spr::kDungeonText[k], 200, 100, 0.985f, C(135, 206, 235, (u8)(255 * ta)), 1, false);   // BLUE_TEXT_COLOR
                ui::setShadow(0, 0); setOutlineColor(0);
                drawTextInkCentred(F_BANNER, spr::kDungeonText[k + 1], 200, 122, 0.986f, (kGold & 0x00FFFFFF) | ((u32)(255 * ta) << 24));
                ui::setOutlineAlpha(0.85f); soft(false);
            }
        }
        else if (viewPile == 5) gridTop(a);
        else if (viewPile == 6) trayTop(a);
        else if (viewSel >= 0 && viewSel < (int)pileFor(viewPile).size()) {   // the picked card, large, with its tips
            if (selT < 1) backdrop(0.94f, a, fadeRgb(2));
            C2D_DrawRectSolid(-8, 0, 0.9405f, 416, 240, C(0, 0, 0, (u8)(230 * a * (1 - ease::pow2In(1 - selT)))));   // fadeColor: pow2In over 0.25 s
            inspectBody(pileFor(viewPile)[viewSel], 0.945f, 26);   // under the top bar
            C2D_Image ar = img(g_sheet, spr::ui_popup_arrow);
            float ah = ar.subtex->height;
            if (viewSel > 0) C2D_DrawImageAt(ar, 4, 120 - ah / 2, 0.99f, nullptr, 1, 1);
            if (viewSel < (int)pileFor(viewPile).size() - 1) C2D_DrawImageAt(ar, 396, 120 - ah / 2, 0.99f, nullptr, -1, 1);
        }
        else {                                            // the pile's name and its line over the dimmed room
            backdrop(0.94f, a, fadeRgb(2));
            const char* const kName[] = {"", tr("Deck"), tr("Draw Pile"), tr("Discard Pile"), "", "", "", tr("Exhaust Pile")};
            const char* const kLine[] = {"", tr("You start each combat with all the cards in here."), tr("Cards are drawn from here at the start of each turn."),
                                          tr("Cards here are shuffled into your draw pile when it runs out of cards."), "", "", "",
                                          tr("These cards were exhausted this combat.")};   // ExhaustViewScreen TEXT[0]
            char title[64]; std::snprintf(title, sizeof title, "%s (%d)", kName[viewPile], (int)pileFor(viewPile).size());
            ribbon(title, 68, 0.95f, a);
            ui::drawWrapped(F_BODY, kLine[viewPile], 24, 88, 352, 0.95f, withAlpha(kCream, a), 1);
            showCards(sample(pileFor(viewPile), 5), 200, 124, 0.951f, 66, 372, a);
            if (viewPile == 1) mintyPurge(a);
            if (viewPile == 1 && buttonsMode) {                    // port: the sort buttons' keys
                float x = 200 - (textWidth(F_BODY, tr("Sort")) + textWidth(F_BODY, tr("Reverse")) + 2 * 17 + 14) / 2;
                C2D_ImageTint kt; C2D_AlphaImageTint(&kt, a);
                for (int i = 0; i < 2; i++) {
                    C2D_Image g = img(g_sheet, i ? spr::btn_x : spr::btn_y); const char* l = i ? tr("Reverse") : tr("Sort");
                    C2D_DrawImageAt(g, x, 231 - g.subtex->height / 2.0f, 0.98f, &kt, 1, 1); x += g.subtex->width + 3;
                    ringMid(F_BODY, l, x, 231, 0.98f, withAlpha(kCream, a), 0, kRingLabel); x += textWidth(F_BODY, l) + 14;
                }
            }
            if (viewPile == 2 || viewPile == 7) drawText(F_SMALL, tr("(Cards shown are sorted by rarity)"), 200, 226, 0.98f, withAlpha(kGold, a), 1);   // BODY_INFO
        }
        if (!(viewPile == 6 && (relicSel >= 0 || popOut > 0))) { barZ = 0.66f; drawTopPanel(); barZ = 0; }   // the relic popup covers the bar, as in the original
    }
    // DungeonMap at 0.3 of the game's size. Both screens show it as one sheet, in the targeting arrow's shared space
    // (the bottom screen centred under the top past a 24 px gap); ox / oy put that space on the screen drawn.
    // Game units are measured up from DungeonMapScreen.offsetY: a room at y * MAP_DST_Y (150) + OFFSET_Y (180) plus
    // jitter, x * 128 + OFFSET_X (560); the parchment: mapBot from -119 to 961 (-mapMidDist + mapOffsetY + 1, with
    // mapMidDist 1020 and mapOffsetY 900), mapMid 900 to 1980, mapTop 1920 to 3000, drawn top, mid, bot (bot over mid);
    // the boss's 512 px square from 2316 (mapOffsetY + BOSS_OFFSET_Y 1416); mapBlend over the joins (feet 680 and 1700).
    // Shared-space y = kMapY0 + sc - units * 0.3.
    static constexpr float kMapK = 0.3f, kMapY0 = 533;
    // DungeonMapScreen's scroll range, MAP_SCROLL_LOWER 190 (the sheet's foot shown 190 up from the screen's bottom)
    // to its upper end, as sc for the shared space: viewScroll runs 0..kMapScrollSpan and sc = viewScroll + kMapScrollLo.
    // Port: the upper end has the parchment's edge just under the bar (kMapEdge: mapTop's art begins 71 to 93 below its
    // 3000). MAP_UPPER_SCROLL_DEFAULT -2300 is 380 above the sheet, a black band half a small screen high.
    static constexpr float kMapEdge = 3000 - 71, kBarFoot = 24;
    static constexpr float kMapScrollLo = 504 - kMapY0 - 190 * kMapK, kMapScrollHi = kBarFoot + kMapEdge * kMapK - kMapY0;
    // Port: the strip between the screens hides a room's row at times. An option takes it out (mapGap 0): the touch screen
    // shows the same, the top one 24 px further down the sheet.
    static float mapGap() { return g_opt.noGap ? 0 : kScreenGap; }
    static float mapLo() { return kMapScrollLo - (kScreenGap - mapGap()); }
    static float mapTouch() { return mapLo() - (240 + mapGap()); }     // sc for the touch screen's own y
    // The Ending's map (DungeonMap.renderFinalActMap): three rooms and the Heart on one sheet, mapTop's upper edge at 1200
    // and the boss square's middle at 772 (mapOffsetY is -900 here). Port: both are 200 higher, so the Heart is whole on the
    // top screen (it sat across the gap) with the three rooms on the touch screen; the sheet fits both without scrolling,
    // with its top edge already under the bar: nothing to scroll (the game has 490 units, all of them above the sheet).
    static constexpr float kEndLift = 200;
    // Port: a hand can pull the sheet on until its top edge is the touch screen's, so the last rooms and the boss are in reach
    static float mapPull() { return 240 + mapGap() + 4 - kBarFoot; }
    float mapSpan() const { return inEnding() ? 0 : kMapScrollHi - mapLo(); }
    int mapLastRow() const { return (inEnding() ? ENDING_ROWS : MAP_HEIGHT) - 1; }
    float bossUnits() const { return inEnding() ? 772 + kEndLift : 2572; }
    // The scroll for a DungeonMapScreen offsetY (sc = kMapY0' terms: the screen's bottom is at units -offsetY).
    static float mapScrollFor(float offsetY) { return 504 - kMapY0 - offsetY * kMapK - kMapScrollLo; }
    // open(false): offsetY = -50 + currNode.y * -ICON_SPACING_Y (120); before the first room currNode is (0, -1)
    float mapScrollAtNode(int y) const { return inEnding() ? 0 : std::max(0.0f, std::min(mapSpan(), mapScrollFor(-50 - y * 120.0f))); }
    // MapRoomNode's place, jitter included (the game's is unseeded; this one is a hash of the room)
    void mapNodePos(int x, int y, float ox, float sc, float& px, float& py) const {
        uint32_t h = (uint32_t)(x * 73856093) ^ (uint32_t)(y * 19349663) ^ 0x9E3779B9u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
        px = 200 + ox + ((x - 3) * 128 + ((h & 255) / 255.0f * 2 - 1) * 27 * 0.6f) * kMapK;
        py = kMapY0 + sc - (y * 150 + 180 + (((h >> 8) & 255) / 255.0f * 2 - 1) * 37 * 0.6f) * kMapK;
    }
    // MapEdge: dots SPACING (17) apart along the line, from ICON_DST_RADIUS (20) short of the target (164 for the
    // boss) back to ICON_SRC_RADIUS (29) off the source, each turned to the line; the start shifted by up to half a
    // spacing (unseeded in the game, a hash of the edge here).
    template <class Pos> void mapEdges(float a, float ox, float sc, Pos pos) {
        const float k = kMapK;
        for (const auto& row : actMap.rows)
            for (const MapNode& n : row)
                for (const MapEdge& e : n.edges) {
                    float sx, sy, dx, dy, rad = 20 * k;
                    pos(e.srcX, e.srcY, sx, sy);
                    if (e.dstY > mapLastRow()) { dx = 200 + ox; dy = kMapY0 + sc - (inEnding() ? bossUnits() : 16 * 150 + 180) * k; rad = 164 * k; }
                    else pos(e.dstX, e.dstY, dx, dy);
                    float vx = dx - sx, vy = dy - sy, len = std::hypot(vx, vy);
                    if (len < 1 || std::max(sy, dy) < -4 || std::min(sy, dy) > 244) continue;
                    uint32_t h = e.id * 2654435761u; h ^= h >> 16;
                    const float sp = 17 * k, start = sp * ((h & 1023) / 1023.0f) / 2, ang = std::atan2(-vy, -vx) + 1.5707963f;
                    // MapRoomNode.update: untaken edges NOT_TAKEN_COLOR every frame; the current room's edges
                    // AVAILABLE_COLOR once its room is complete; taken edges AVAILABLE_COLOR (markAsTaken)
                    const bool dark = mapEdgeTaken(e) || (mapRoomComplete() && firstRoomChosen && e.srcX == mapCurX && e.srcY == mapCurY);
                    C2D_ImageTint t; C2D_PlainImageTint(&t, dark ? C(23, 33, 43, (u8)(255 * a)) : C(87, 87, 87, (u8)(255 * a)), 1);
                    C2D_Image dot = img(g_map, spr::map::map_dot);
                    for (float i = start + rad; i < len - 29 * k; i += sp) {
                        float f = (len - i) / len, x = sx + vx * f, y = sy + vy * f;
                        if (y < -4 || y > 244) continue;
                        C2D_DrawImageAtRotated(dot, x, y, 0.945f, ang, &t, 1, 1);
                    }
                }
    }
    // Rooms with edges (DungeonMap renders only those), drawn as MapRoomNode.render: the outline (OUTLINE_COLOR, 0.9 white
    // when highlighted), then the icon (NOT_TAKEN_COLOR 0.34 grey, AVAILABLE_COLOR once taken), both 128 px art at
    // `scale`; taken rooms get MAP_CIRCLE_5 (192 px) at scale * 0.95 + 0.2, turned by the room's angle. The art is
    // packed white at 48 / 96 px and tinted flat (blend 1), an exact multiply like sb.setColor. Until the run state
    // exists every room is untaken at scale 0.5.
    bool mapEdgeTaken(const MapEdge& e) const { return std::find(mapTakenEdges.begin(), mapTakenEdges.end(), e.id) != mapTakenEdges.end(); }
    // AbstractDungeon.getCurrRoom().phase == COMPLETE: the fight is over (won; the rewards are up)
    bool mapRoomComplete() const {
#if defined(STS3DS_DEV) && defined(STS3DS_POTIONDEMO)
        if (mapDemoComplete) return true;
#endif
        return roomless || c->outcome() == Combat::Outcome::Victory;
    }
    // The boss: off the grid (the original's MapRoomNode(-1, 15)), picked from the last row by its icon. `atBoss`
    // (DungeonMap.atBoss) once the boss room is entered; the current room stays the row-14 one it was picked from.
    static constexpr int kBossX = -1, kBossY = MAP_HEIGHT;
    bool atBoss = false, bossHover = false; float bossShade = 0, mapPulseT = 0;
    bool inBossChest = false, actDone = false;     // TreasureRoomBoss (floor 17), then the act's end
    int nextRoom = 0;                               // the fade's target: 0 the map's pick, 1 the boss chest, 2 the act's end
    // AbstractDungeon.floorNum: it runs on through the acts (each is 17 floors: 15 rows, the boss, its chest)
    int floorNum() const {
        if (inEnding()) return run.floorBase + (actDone ? ENDING_ROWS + 2 : atBoss ? ENDING_ROWS + 1 : mapCurY + 1);   // 52 to 54, the Heart 55, TrueVictoryRoom 56
        return run.floorBase + (run.secondBoss ? 1 : 0) + (inBossChest || actDone ? MAP_HEIGHT + 2 : atBoss ? MAP_HEIGHT + 1 : mapCurY + 1);
    }
    static bool isBoss(int x, int y) { return x == kBossX && y == kBossY; }
    void bossPos(float ox, float sc, float& px, float& py) const { px = 200 + ox; py = kMapY0 + sc - bossUnits() * kMapK; }
    bool mapConnected(int x, int y) const {               // getCurrMapNode().isConnectedTo(node)
        if (!firstRoomChosen || mapCurY < 0) return false;
        for (const MapEdge& e : actMap.rows[mapCurY][mapCurX].edges) if (e.dstX == x && e.dstY == y) return true;
        return false;
    }
    // MapRoomNode.wingedIsConnectedTo: Winged Greaves (counter > 0) reaches any room on the next row
    bool mapWinged(int x, int y) const {
        (void)x;
        if (!firstRoomChosen || mapCurY < 0) return false;
        bool greaves = false; for (auto& r : run.relics) if (r.def && !std::strcmp(r.def->id, "WingedGreaves") && r.counter > 0) greaves = true;
        if (!greaves && !modOn(MOD_FLIGHT)) return false;
        for (const MapEdge& e : actMap.rows[mapCurY][mapCurX].edges) if (e.dstY == y) return true;
        return false;
    }
    bool mapReachable(int x, int y) const { return mapConnected(x, y) || mapWinged(x, y); }
    void mapReset(uint32_t seed) {
        inkForget();
        mapCurX = 0; mapCurY = -1; mapHoverX = mapHoverY = -1; firstRoomChosen = false; mapTakenEdges.clear(); atBoss = bossHover = false; inBossChest = actDone = false; nextRoom = 0;
        for (int y = 0; y < MAP_HEIGHT; y++)
            for (int x = 0; x < MAP_WIDTH; x++) {           // the game's random oscillateTimer and angle, as hashes
                uint32_t h = (uint32_t)(x * 2246822519u) ^ (uint32_t)(y * 3266489917u) ^ (uint32_t)seed; h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12;
                mapVis[y][x] = MapVis{};
                mapVis[y][x].osc = (h & 0xFFFF) / 65535.0f * 6.28f;
                mapVis[y][x].angle = ((h >> 16) & 0xFFFF) / 65535.0f * 360;
            }
    }
    // MapRoomNode.update, once a frame while the map is shown (no emerald key, no Winged Greaves; picking a room is the
    // map's input, step 6). scaleLerpSnap: lerp at 8/s, snapping within 0.003.
    void mapUpdate() {
        mapPulseT += 5.0f / 60; inkTick();
        const float dt = 1.0f / 60;
        tickMapFlames(dt);
        auto snap = [&](float v, float to) { if (v != to) { v += (to - v) * dt * 8; if (std::fabs(v - to) < 0.003f) v = to; } return v; };
        const bool complete = mapRoomComplete();
        for (const auto& row : actMap.rows)
            for (const MapNode& n : row) {
                if (!n.hasEdges()) continue;
                MapVis& v = mapVis[n.y][n.x];
                const bool hovered = n.x == mapHoverX && n.y == mapHoverY, cur = firstRoomChosen && n.x == mapCurX && n.y == mapCurY;
                auto setCol = [&](bool avail) { v.avail = avail; v.alpha = 1; };
                auto oscillate = [&]() {
                    if (!v.taken) { v.osc += dt * 5; v.alpha = 0.66f + (std::cos(v.osc) + 1) / 6; v.scale = 0.25f + v.alpha; }
                    else v.scale = snap(v.scale, 1);
                };
                v.highlighted = false;
                v.scale = snap(v.scale, 0.5f);
                if (complete) {
                    if (!mapReachable(n.x, n.y)) {
                        if (hovered && !v.taken) { v.scale = 1; setCol(true); } else setCol(false);
                    } else {
                        if (hovered) v.highlighted = true; else setCol(true);
                        oscillate();
                    }
                } else if (hovered) { v.scale = 1; setCol(true); }
                else setCol(false);
                if (!firstRoomChosen && n.y == 0 && complete) {
                    if (hovered) v.highlighted = true; else setCol(true);
                    oscillate();
                }
                if (cur) { setCol(true); v.scale = snap(v.scale, 0.5f); }
            }
    }
    static void mapRoomArt(RoomType r, int& ic, int& ol) {
        switch (r) {
        case RoomType::Monster:  ic = spr::map::map_monster_ic; ol = spr::map::map_monster_ol; break;
        case RoomType::Elite:    ic = spr::map::map_elite_ic;   ol = spr::map::map_elite_ol; break;
        case RoomType::Rest:     ic = spr::map::map_rest_ic;    ol = spr::map::map_rest_ol; break;
        case RoomType::Shop:     ic = spr::map::map_shop_ic;    ol = spr::map::map_shop_ol; break;
        case RoomType::Treasure: ic = spr::map::map_chest_ic;   ol = spr::map::map_chest_ol; break;
        case RoomType::Event:    ic = spr::map::map_event_ic;   ol = spr::map::map_event_ol; break;
        default: ic = ol = -1; break;
        }
    }
    void mapRoom(RoomType r, float x, float y, float a, float scale, u32 outline, u32 icon, bool ring, float ringAng) {
        int ic, ol; mapRoomArt(r, ic, ol);
        if (ic < 0) return;
        // port: at rest (0.5) the icons draw at 0.62 so they read at 3DS size; hovered (1.0) is unchanged
        const float f = (0.62f + (scale - 0.5f) * 0.76f) * 128 * kMapK / 48;
        auto tinted = [&](int id, u32 col, float s, float ang, float z) {
            C2D_ImageTint t; C2D_PlainImageTint(&t, (col & 0x00FFFFFF) | ((u32)(((col >> 24) & 255) * a) << 24), 1);
            C2D_DrawImageAtRotated(img(g_map, id), x, y, z, ang, &t, s, s);
        };
        if (outline >> 24) tinted(ol, outline, f, 0, 0.946f);
        tinted(ic, icon, f, 0, 0.9462f);
        if (ring) tinted(spr::map::map_circle5, C(23, 33, 43), (scale * 0.95f + 0.2f) * 192 * kMapK / 96, -ringAng * 3.14159265f / 180, 0.9464f);
    }
    template <class Pos> void mapNodes(float a, float, float, Pos pos) {
        for (const auto& row : actMap.rows)
            for (const MapNode& n : row) {
                if (!n.hasEdges()) continue;
                float x, y; pos(n.x, n.y, x, y);
                if (y < -20 || y > 260) continue;
                // render: the outline 0.9 white when highlighted, else OUTLINE_COLOR; the icon AVAILABLE_COLOR when
                // taken, else its colour; MAP_CIRCLE_5 on taken rooms and, once a room was chosen, the current one
                const MapVis& v = mapVis[n.y][n.x];
                const bool cur = firstRoomChosen && n.x == mapCurX && n.y == mapCurY;
                u32 icon = v.taken || v.avail ? C(23, 33, 43, (u8)(255 * (v.taken ? 1 : v.alpha))) : C(87, 87, 87, (u8)(255 * v.alpha));
                // legend hover (Legend.isIconHovered): scale 0.68, LIGHT_GRAY outline. Port: no outline at rest (the
                // icons read on their own), only the hovered / highlighted one keeps its pale outline
                const bool leg = legendHover >= 0 && legendRoom(legendHover) == n.room;
                const u32 out = leg ? C(191, 191, 191) : v.highlighted ? C(230, 230, 230) : 0;
                if (n.x == actMap.emeraldX && n.y == actMap.emeraldY) drawMapFlames(x, y, a, leg ? 0.68f : v.scale);   // renderEmeraldVfx
                mintyNode(n, x, y, a);
                mapRoom(n.room, x, y, a, leg ? 0.68f : v.scale, out, icon, v.taken || cur, v.angle);
            }
    }
    int bossArt() const {
        static const int kBoss[] = {spr::map::map_boss_guardian, spr::map::map_boss_hexaghost, spr::map::map_boss_slime,
                                    spr::map::map_boss_champ, spr::map::map_boss_automaton, spr::map::map_boss_collector,
                                    spr::map::map_boss_awakened, spr::map::map_boss_timeeater, spr::map::map_boss_donu};
        return kBoss[mapBoss];
    }
    void drawMap(float a, float ox = 0, float oy = 0) {
        PROF("map");
        const float sc = viewScroll + mapLo() + oy, k = kMapK;
        static const float kSheet[3][2] = {{3000, 0}, {1980, 0.0001f}, {961, 0.0002f}};   // top, mid, bot: upper edge, depth
        for (int i = 0; i < 3; i++) {
            if (i == 1 && inEnding()) continue;                  // renderFinalActMap: top and bottom only
            const int id = i;                                     // gfx/mapbg: top, mid, bot, blend, cut to x 72..504 of 576
            float y = kMapY0 + sc - (i == 0 && inEnding() ? 1200 + kEndLift : kSheet[i][0]) * k;
            if (y > 240 || y + 324 < 0) continue;
            C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
            C2D_DrawImageAt(img(g_mapBg, id), -16 + ox, y, 0.94f + kSheet[i][1], &t, 1, 1);
        }
        // renderMapBlender: mapBlend (512 high) with its foot at mapOffsetY + 800 and mapOffsetY - 220 (1700 and 680),
        // over the mid / top and bot / mid joins, after the sheets
        for (float foot : {1700.0f, 680.0f}) {
            if (inEnding()) break;
            float y = kMapY0 + sc - (foot + 512) * k;
            if (y > 240 || y + 154 < 0) continue;
            C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
            C2D_DrawImageAt(img(g_mapBg, 3), -16 + ox, y, 0.9404f, &t, 1, 1);
        }
        auto pos = [&](int x, int y, float& px, float& py) { mapNodePos(x, y, ox, sc, px, py); };
        const float bx = 200 + ox, by = kMapY0 + sc - bossUnits() * k;          // the boss's centre
        mapEdges(a, ox, sc, pos);
        if (by > -80 && by < 320) {
            // bossNodeColor: AVAILABLE while hovered or at the boss, else lerping to NOT_TAKEN (a shade on the art here).
            // Port: while it can be picked it breathes like a pickable room, so the last row's way on is plain.
            bool canPick = firstRoomChosen && !atBoss && mapCurY == mapLastRow() && mapRoomComplete();
            bool hov = isBoss(mapHoverX, mapHoverY) || atBoss;
            approach(bossShade, hov ? 1.0f : 0.0f, 8.0f / 60, 0.01f);
            float s = canPick ? 1 + (std::cos(mapPulseT) + 1) / 40 + 0.06f * bossShade : 1;
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * a)), 0.25f * (1 - bossShade));
            C2D_DrawImageAtRotated(mapBoss == kHeartIcon ? img(g_sheet, spr::end_boss_heart) : img(g_map, bossArt()), bx, by, 0.9456f, 0, &t, s, s);
        }
        drawInk(a, ox, sc);                               // over the boss, under the rooms
        mapNodes(a, ox, sc, pos);
        drawInkMarks(a, ox, sc);
        if (mcircle.on) {                                 // MapCircleEffect: circle1 to 5 over its first 0.2 s, AVAILABLE_COLOR
            float x, y; pos(mcircle.x, mcircle.y, x, y);
            const float d = mcircle.dur;
            int id = d < 1.0f ? spr::map::map_circle5 : d < 1.05f ? spr::map::map_circle4 : d < 1.1f ? spr::map::map_circle3 : d < 1.15f ? spr::map::map_circle2 : spr::map::map_circle1;
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(23, 33, 43, (u8)(255 * a)), 1);
            const float f = mcircle.scale * 192 * kMapK / 96;
            const C2D_Image ci = img(g_map, id); imageFilter(ci, true, true);   // drawn larger than packed: smoothed
            Tex3DS_SubTexture st; C2D_DrawImageAtRotated(inkArt(id, st), x, y, 0.9468f, -mcircle.angle * 3.14159265f / 180, &t, f, f); imageFilter(ci, false, true);
        }
    }
    // ---- Map travel. DungeonMapScreen.open: MAP_OPEN or MAP_OPEN_2 at 0.1; with the scrolling animation (the run's
    // start) it isn't dismissable and scrollWaitTimer runs 4 s: the sheet waits at the upper limit for 1 s, then
    // Interpolation.exp10 brings it down to MAP_SCROLL_LOWER over 3 s. Otherwise it opens at the current room.
    void openMap(bool intro) {
        openView(4);
        mapDismissable = !intro; mapHoverX = mapHoverY = -1; mapTapX = mapTapY = -1; legendSel = -1;
        tipFader = tipTimer = 0;
        if (intro) { scrollWait = inEnding() ? 2 : 4; viewScroll = viewVel = mapSpan(); }
        else scrollWait = 0;
    }
    // DeathScreen (or the end of the act, the port's end of a run): <class>_SPIRITS, Neow's full blessing next run,
    // when the run reached floor 16
    // The profile's playtime gains the run's clock (CardCrawlGame: PLAYTIME on the way back to the menu).
    int nextLang = -1;                               // a language picked (settings.inl), for applyLanguage
    // Between frames, the GPU done with the last one: the texts, the letters and the shop's signs
    static bool setLanguage(int i) {
        const char* const was = lang::kAll[lang::now].shop;
        if (!lang::use(i)) return false;
        if (g_shop && std::strcmp(was, lang::kAll[i].shop)) { C2D_SpriteSheetFree(g_shop); loadShopSheet(); }
        return true;
    }
    static void startLanguage(const std::string& code = {}) {   // the one picked before, else the console's
        const int i = lang::find((code.empty() ? g_profiles.language : code).c_str());
        setLanguage(i >= 0 ? i : lang::ofConsole());
    }
    void applyLanguage() {
        if (nextLang < 0) return;
        if (roomUi) roomUi->langWas();
        if (setLanguage(nextLang)) {
            g_profiles.language = lang::kAll[nextLang].code; g_profiles.save();
            // what a run keeps: the room's own texts, the grid's line, the button's label (the rest is looked up as it is drawn)
            procLabel = lang::moved(procLabel); rwSaved.label = lang::moved(rwSaved.label); gsel.tip = lang::moved(gsel.tip.c_str());
            speech.clear(); savedFx.reset();
            if (roomUi) roomUi->langNow();
        }
        nextLang = -1;
    }
    bool toHome = false;                              // run() swaps in the home screen (the run ended)
    bool homeCut = false;                             // already black (the Ending's cutscene): no fade out first
    // OverlayMenu.updateBlackScreen: a view or the settings closed, the black behind it lifts at 2 a second
    void liftTick() {
        if (viewPile) liftA = 0.85f * std::min(1.0f, viewT * 4); else if (st.on) liftA = 0.85f * st.a; else liftA = std::max(0.0f, liftA - 2.0f / 60);
    }
    void liftDraw(bool top) {
        if (viewPile || st.on || liftA <= 0 || (rwMode != RW_NONE && !rwBare)) return;   // the rewards keep it down
        const float y = top ? 22 : kIconY + 24;                          // under the bars
        C2D_DrawRectSolid(-8, y, 0.9955f, 416, 240 - y, C(0, 0, 0, (u8)(255 * liftA)));
    }
    bool queueCredits = false;                        // CardCrawlGame.queueCredits: the menu opens the credits (a victory)
    void runOver() {
        // DeathScreen: incrementDeath (the win streak back to 0); the run's time and score. The port's run ends after
        // The City, which the original never counts as a victory, so that end counts as neither.
        const bool won = death.on && death.victory;
        if (won) {                                                 // StatsScreen.incrementVictory, updateVictoryTime
            static const char* const kWinKey[4] = {"RUBY", "EMERALD", "SAPPHIRE", "AMETHYST"};   // getAchievementKey
            ach::unlock(kWinKey[(int)run.cls & 3]);
            charstat::add("WIN_COUNT");
            if (run.asc == 0) { charstat::add("WIN_STREAK"); charstat::atLeast("BEST_WIN_STREAK", charstat::get("WIN_STREAK")); }   // not in Ascension Mode
            const int fast = charstat::get("FAST_VICTORY");
            if (fast == 0 || (int)run.playtime < fast) charstat::put("FAST_VICTORY", (int)run.playtime);
        } else if (!actDone) { charstat::add("LOSE_COUNT"); charstat::put("WIN_STREAK", 0); }
        if (!won && !actDone && run.standard() && run.act > 3 && charstat::get("WIN_COUNT") == 0) charstat::add("WIN_COUNT");   // incrementVictoryIfZero: lost in The Ending, Act 3 beaten
        charstat::add("PLAYTIME", (int)run.playtime);
        if (!run.trial && !run.seedSet && !run.endless) charstat::atLeast("HIGHEST_SCORE", runScore(won));   // canUploadLeaderboards
        dailyOver();
        histRecord(won, runScore(won));                           // (an end without a death screen; startDeath has the others)
        deleteSave();                                             // SaveAndContinue.deleteSave
        if (run.standard()) g_prefs.put((std::string(chr().id) + "_SPIRITS").c_str(), floorNum() >= 16 ? 1 : 0);   // isStandardRun
        if (g_profiles.def >= 0) { g_profiles.playtime[g_profiles.def] += (long)run.playtime; g_profiles.save(); }
        music::fadeOutBGM();
    }
    // A new run: its streams and map (startRun), then Neow's room (the act's intro); Leave opens the map's intro.
    void beginRun() {
#if defined(STS3DS_DEV) && defined(STS3DS_BOSSDEMO)
        {   // dev: `make boss=1` boots on the map at a last-floor room (complete), the walk picks the boss icon, autoplay fights
            run.active = false; freshCombat(svcGetSystemTick());
            curRoom = stubRoom = RoomType::None; roomUi.reset(); roomless = true; rwMode = RW_NONE; randomizeScene();
            firstRoomChosen = true; mapCurY = MAP_HEIGHT - 1;
            for (const MapNode& n : actMap.rows[MAP_HEIGHT - 1]) if (n.hasEdges()) { mapCurX = n.x; break; }
            // boss=1 the Slime Boss, boss=2 The Guardian, boss=3 Hexaghost
            static const char* kDemoBoss[] = {"Slime Boss", "The Guardian", "Hexaghost"}; static const int kArt[] = {2, 0, 1};
            const int bi = (STS3DS_BOSSDEMO >= 1 && STS3DS_BOSSDEMO <= 3 ? STS3DS_BOSSDEMO : 1) - 1;
            run.bosses[0] = kDemoBoss[bi]; mapBoss = kArt[bi];
            openMap(false); mapDismissable = false;
            return;
        }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_FTUEDEMO) && STS3DS_FTUEDEMO == 4
        {   // dev: `make ftuedemo=4` boots on the map before the first room; ftDemoPick picks one, so the first fight's
            // tutorial opens under the pick's wipe and fade, as in a real run
            run.active = false; freshCombat(svcGetSystemTick());
            curRoom = stubRoom = RoomType::None; roomUi.reset(); roomless = true; rwMode = RW_NONE; randomizeScene();
            openMap(false); mapDismissable = false;
            return;
        }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_ROOM)
        {   // dev: `make room=N` boots straight into a room of RoomType N (3 Rest, ...), at half HP so Rest shows its heal
            run.active = false; freshCombat(svcGetSystemTick());
            run.hp = run.maxHp / 2; c->player.currentHealth = run.hp;
            mapCurY = 0; firstRoomChosen = true;
            for (const MapNode& n : actMap.rows[0]) if (n.hasEdges()) { mapCurX = n.x; break; }   // a first-floor room with paths
            curRoom = (RoomType)STS3DS_ROOM; relicsEnterRoom(curRoom); const bool mealUp = relicsJustEntered(curRoom);
            roomUi = makeRoom(*this, curRoom); roomUi->enter();
            if (mealUp) if (const RelicDef* d = ownedRelicDef("MealTicket")) relicFx.push_back({d, creatureX(&c->player), hbCY(&c->player)});
            return;
        }
#endif
#ifdef STS3DS_DIRECT_FIGHT
        newFight();
#else
        run.active = false;               // freshCombat starts the run
        freshCombat(nextSeedSet ? nextSeed : svcGetSystemTick());   // the character select's seed, else a random one
        run.seedSet = nextSeedSet && !run.daily; nextSeedSet = false;   // the Daily's seed is its own
        g_seededRun = !run.standard();
        curRoom = stubRoom = RoomType::None; roomUi.reset();
        roomless = true; procLabel = nullptr; battleStarted = false; rwMode = RW_NONE; rwBare = false; rw.clear(); cr.clear(); displayGold = -1; anims.clear(); ghosts.clear(); shown.clear(); fx.clear(); spikes.clear(); cparts.clear(); cemits.clear(); resetStance();
        randomizeScene();
        ftEnergyUse = ftRelics = 0; ftRelicSlot = -1; ftBellTip = true;   // TipTracker.refresh
        // TipTracker NEOW_SKIP: a profile's very first run has no Neow: the EmptyRoom, the map open with the act's name,
        // nothing saved until the first room. (NEOW_INTRO: a profile from before the port kept NEOW_SKIP.)
        const bool noNeow = !g_prefs.get("NEOW_SKIP") && !g_prefs.get("NEOW_INTRO") && !run.daily && !run.trial;
        if (!g_prefs.get("NEOW_SKIP")) g_prefs.put("NEOW_SKIP", 1);
        if (noNeow) { openMap(true); actTitleT = 5; }
        else {
            roomUi = makeNeowRoom(*this); roomUi->enter();   // NeowRoom
            saveRun(SAVE_ENTER_ROOM);                     // Exordium's constructor: saveIfAppropriate(ENTER_ROOM) with Neow
        }
        ftSkipQuestion();                                 // DungeonTransitionScreen("Exordium")
#if defined(STS3DS_DEV) && defined(STS3DS_BOSSCHESTDEMO)
        roomUi.reset(); atBoss = true; firstRoomChosen = true; mapCurY = MAP_HEIGHT - 1;   // dev: `make bosschest=1`
        enterBossChest();
#endif
#if defined(STS3DS_DEV)
        while (run.act + 3 * run.loop < dev::act + 3 * dev::loop) { roomUi.reset(); inBossChest = true; enterNextAct(); }   // dev: `make act=2` .. `act=4`: that act's map, as after the last act's chest
        if (!dev::deck.empty()) run.deck.clear();
        for (size_t a = 0; a < dev::deck.size();) { size_t b = dev::deck.find(',', a); if (b == std::string::npos) b = dev::deck.size(); if (const CardDef* d = findCardDef(dev::deck.substr(a, b - a).c_str())) run.deck.push_back({d}); a = b + 1; }
        for (size_t a = 0; a < dev::relics.size();) { size_t b = dev::relics.find(',', a); if (b == std::string::npos) b = dev::relics.size(); obtainRelic(findRelicDef(dev::relics.substr(a, b - a).c_str())); a = b + 1; }
        for (size_t a = 0, n = 0; a < dev::pots.size() && n < (size_t)potSlots();) { size_t b = dev::pots.find(',', a); if (b == std::string::npos) b = dev::pots.size(); potions[n++] = findPotion(dev::pots.substr(a, b - a).c_str()); a = b + 1; }
        if (dev::gold) { run.gold = dev::gold; if (c) c->player.gold = dev::gold; }
        if (!dev::fight.empty()) {   // dev: `make act=2 cityfight=3_Byrds` goes straight into that fight ('_' for spaces; act=3 for the Beyond's)
            const std::string& key = dev::fight;
            const bool elite = key == "Gremlin Leader" || key == "Slavers" || key == "Book of Stabbing" || key == "Gremlin Nob" || key == "Lagavulin" || key == "3 Sentries" ||
                               key == "Giant Head" || key == "Nemesis" || key == "Reptomancer" || key == "Shield and Spear";
            const bool boss = key == "Champ" || key == "Automaton" || key == "Collector" ||
                              key == "Awakened One" || key == "Time Eater" || key == "Donu and Deca" || key == "The Heart";
            viewPile = 0; firstRoomChosen = true; curRoom = boss ? RoomType::Boss : elite ? RoomType::Elite : RoomType::Monster;
            if (boss) { atBoss = true; mapCurY = mapLastRow(); }
            if (dev::emerald) { nextEmerald = dev::emerald - 1; mapCurX = actMap.emeraldX; mapCurY = actMap.emeraldY; }
            startFight(key.c_str(), boss ? RoomKind::Boss : elite ? RoomKind::Elite : RoomKind::Monster);
            if (dev::hp) for (auto& m : c->monsters) m->currentHealth = dev::hp;
        } else if (dev::enddemo) {
            viewPile = 0; firstRoomChosen = true; atBoss = true; mapCurY = mapLastRow();
            if (dev::enddemo == 1) enterActEnd(); else if (dev::enddemo == 2) enterTrueVictory(); else { g_prefs.put((std::string(chr().id) + "_WIN").c_str(), 0); openDoorMenu(); }
        } else if (dev::room == 'C') {
            dev::room = 0; viewPile = 0; firstRoomChosen = true; atBoss = true; roomUi.reset(); enterBossChest();
        } else if (dev::room) {
            const RoomType want = dev::room == 'M' ? RoomType::Monster : dev::room == 'E' ? RoomType::Elite : dev::room == 'R' ? RoomType::Rest : dev::room == '$' ? RoomType::Shop : dev::room == 'T' ? RoomType::Treasure : RoomType::Event;
            for (auto& row : actMap.rows) for (auto& n : row) if (dev::room && n.hasEdges() && n.room == want) { dev::room = 0; viewPile = 0; firstRoomChosen = true; mapCurX = n.x; mapCurY = n.y; enterRoom(n.x, n.y); }
        }
#endif
#endif
    }
    // The rooms a pick can go to (updateControllerInput's list): the first row before the first room, else the
    // current room's edges' targets; empty while the room isn't complete.
    std::vector<std::pair<int, int>> mapPickable() const {
        std::vector<std::pair<int, int>> v;
        if (!mapRoomComplete()) return v;
        for (const auto& row : actMap.rows)
            for (const MapNode& n : row)
                if (n.hasEdges() && (firstRoomChosen ? mapReachable(n.x, n.y) : n.y == 0)) v.push_back({n.x, n.y});
        if (firstRoomChosen && !atBoss && mapCurY == mapLastRow()) v.push_back({kBossX, kBossY});   // DungeonMap.update: y == 14
        return v;
    }
    void mapHover(int x, int y, bool sound = true) {
        if (x == mapHoverX && y == mapHoverY) return;
        mapHoverX = x; mapHoverY = y;
        if (y >= 0 && sound) { static const char* k[] = {"MAP_HOVER_1", "MAP_HOVER_2", "MAP_HOVER_3", "MAP_HOVER_4"}; sfx::play(k[std::rand() & 3]); }
    }
    // A room is picked (MapRoomNode.update on a click): MAP_SELECT, a MapCircleEffect, a FadeWipeParticle, and
    // animWaitTimer 0.25 s before the move. The first pick sets firstRoomChosen and makes the map dismissable.
    // SecretPortal: a MonsterRoomBoss node next, through a FadeWipeParticle (no map, no circle)
    void portalToBoss() {
        if (fadeDir) return;
        music::fadeOutTempBGM();
        wipe = Wipe{true, 0.1f, 1, 0, 0};
        pickX = kBossX; pickY = kBossY; nextRoom = 0; roomFade(); procShow = false;
    }
    void mapPick(int x, int y) {
        static const char* k[] = {"MAP_SELECT_1", "MAP_SELECT_2", "MAP_SELECT_3", "MAP_SELECT_4"}; sfx::play(k[std::rand() & 3]);
        if (!isBoss(x, y) && firstRoomChosen && !mapConnected(x, y) && mapWinged(x, y))   // a flight: one of Winged Greaves' 3
            if (OwnedRelic* w = ownedRelic("WingedGreaves")) { w->counter--; if (w->counter <= 0) w->counter = -2; }
        if (!isBoss(x, y)) mcircle = MapCircle{true, x, y, 1.2f, 3, mapVis[y][x].angle};   // the boss icon has none
        if (!g_opt.fast) wipe = Wipe{true, 0.1f, 1, 0, 0};
        pickX = x; pickY = y; pickWait = 0.25f; ink.on = ink.touch = false; inkSave();
        music::fadeOutTempBGM();                          // nextRoomTransitionStart's company in MapRoomNode.update
        if (!firstRoomChosen) { firstRoomChosen = true; mapDismissable = true; }
    }
    // updateControllerInput: left / right step through the pickable rooms (the middle one first), A picks; a tap on
    // the touch screen hovers a pickable room and picks it on release (a drag still scrolls).
    bool mapTravelInput(u32 down, u32 up, u32 held, const touchPosition& t) {
        auto v = mapPickable();
        // the hitboxes: every room hovers under the stylus (hb.hovered), the legend's rows too; justHovered's sound only
        // on the rooms that can be picked (MapRoomNode.playNodeHoveredSound)
        // the legend is on the top screen, out of the stylus's reach: Y steps into it as the controller's proceed does
        // (Legend.updateControllerInput: up / down through the rows, Y or B out)
        if (down & KEY_Y) { legendSel = legendSel < 0 ? 0 : -1; if (legendSel >= 0) sfx::play("UI_HOVER"); return true; }
        if (legendSel >= 0) {
            if (down & KEY_B) { legendSel = -1; return true; }
            if (down & KEY_DDOWN) { legendSel = (legendSel + 1) % 6; sfx::play("UI_HOVER"); }
            if (down & KEY_DUP) { legendSel = (legendSel + 5) % 6; sfx::play("UI_HOVER"); }
            legendHover = legendSel;
            if (!(down & KEY_TOUCH)) return true;
            legendSel = legendHover = -1;                                  // a tap leaves it
        }
        legendHover = demoLegend >= 0 ? demoLegend : -1;
        if (held & KEY_TOUCH) {
            int hx = -1, hy = -1;
            mapNodeAt(t.px, t.py, hx, hy);
            bool pickable = false; for (auto& p : v) if (p.first == hx && p.second == hy) pickable = true;
            if (hy >= 0 || !buttonsMode) mapHover(hx, hy, pickable);
        } else if ((up & KEY_TOUCH) && !buttonsMode) mapHoverX = mapHoverY = -1;
        if (v.empty()) { if (!(held & KEY_TOUCH) && !demoNode) mapHoverX = mapHoverY = -1; return false; }
        int idx = -1;
        for (int i = 0; i < (int)v.size(); i++) if (v[i].first == mapHoverX && v[i].second == mapHoverY) idx = i;
        if (buttonsMode && idx < 0 && !(held & KEY_TOUCH)) { idx = (int)v.size() / 2; mapHover(v[idx].first, v[idx].second); }
        if (down & (KEY_DLEFT | KEY_DRIGHT)) {
            idx = idx < 0 ? (int)v.size() / 2 : (idx + ((down & KEY_DRIGHT) ? 1 : (int)v.size() - 1)) % (int)v.size();
            mapHover(v[idx].first, v[idx].second);
            // keep it on screen: the shared space shows y 0..504
            float px, py;
            if (isBoss(v[idx].first, v[idx].second)) bossPos(0, viewScroll + mapLo(), px, py);
            else mapNodePos(v[idx].first, v[idx].second, 0, viewScroll + mapLo(), px, py);
            if (py < 30) viewVel += 30 - py; else if (py > 470) viewVel -= py - 470;
            viewVel = std::min(viewMax(), std::max(0.0f, viewVel));
            return true;
        }
        if ((down & KEY_A) && idx >= 0) { mapPick(v[idx].first, v[idx].second); return true; }
        auto roomAt = [&](int tx, int ty) {
            for (auto& p : v) { float px, py; const float sc = viewScroll + mapTouch();
                                if (isBoss(p.first, p.second)) {                // bossHb: 400 x 360
                                    bossPos(-40, sc, px, py);
                                    if (std::fabs(tx - px) < 200 * kMapK && std::fabs(ty - py) < 180 * kMapK) return (int)(&p - &v[0]);
                                    continue; }
                                mapNodePos(p.first, p.second, -40, sc, px, py);
                                if (std::hypot(tx - px, ty - py) < 14) return (int)(&p - &v[0]); }
            return -1;
        };
        if (down & KEY_TOUCH) {
            int i = roomAt(t.px, t.py);
            mapTapX = i >= 0 ? v[i].first : -1; mapTapY = i >= 0 ? v[i].second : -1;
        }
        if ((up & KEY_TOUCH) && mapTapY >= 0) {
            int i = roomAt(lastTouch.px, lastTouch.py);
            bool same = i >= 0 && v[i].first == mapTapX && v[i].second == mapTapY;
            mapTapX = mapTapY = -1;
            if (same && !viewTapMoved) { mapPick(v[i].first, v[i].second); viewDragY = -1; return true; }
        }
        if (held & KEY_TOUCH) lastTouch = t;
        return false;                                     // scrolling and closing stay with viewInput
    }
    // The screen's transitions: the map's circle, the screen wipe and the room fade. Under a tutorial popup (canEnter
    // false) they keep going, except a fade out, which would enter the next room under it.
    void tickTransition(bool canEnter) {
        const float dt = 1.0f / 60;
        if (mcircle.on) {
            mcircle.dur -= g_opt.fast ? 2 * dt : dt;
            if (mcircle.scale != 1.5f) { mcircle.scale += (1.5f - mcircle.scale) * dt * 8; if (std::fabs(mcircle.scale - 1.5f) < 0.003f) mcircle.scale = 1.5f; }
            if (mcircle.dur < 0) mcircle.on = false;
        }
        if (wipe.on) {
            if (wipe.delay > 0) wipe.delay -= dt;
            else if ((wipe.dur -= dt) < 0) {
                wipe.dur = 0;
                if ((wipe.lerp += dt) > 0.5f) {               // slowColorLerpSnap: lerp at 3/s, snapping under 0.01
                    wipe.a += (0 - wipe.a) * dt * 3;
                    if (wipe.a < 0.01f) wipe = Wipe{};
                }
            } else wipe.a = 1 - ease::pow5In(wipe.dur);
        }
        if (fadeDir == 1 && canEnter) {
            fadeTimer -= dt; fadeA = 1 - ease::fade(std::max(0.0f, fadeTimer) / 0.8f);
            if (fadeTimer < 0) {
                fadeA = 1; fadeDir = -1; fadeTimer = fadeTime();
                const int k = nextRoom; nextRoom = 0;
                if (k == 1) enterBossChest(); else if (k == 2) enterActEnd(); else if (k == 3) enterNextAct(); else if (k == 4) enterTrueVictory(); else if (k == 5) enterSecondBoss(); else enterRoom(pickX, pickY);
            }
        } else if (fadeDir == -1) {
            fadeTimer -= dt; fadeA = ease::fade(std::max(0.0f, fadeTimer) / 0.8f);
            if (fadeTimer < 0) { fadeA = 0; fadeDir = 0; }
        }
    }
    // Once a frame: the intro scroll, the tip, the picked room's wait and the move, then the transitions.
    void mapTravelTick() {
#if defined(STS3DS_DEVFILE)
        { static int f = 0; if (dev::view && ++f == 480) openView(dev::view); if (f == 480 && dev::ink) { f++; if (dev::ink == 2) viewScroll = viewVel = viewMax(); inkDemo(); } }
        { static int f = 0; if (dev::tray && ++f == 480) { openView(6); relicSel = -1; } if (f == 560) { f++; relicSel = std::min(dev::tray, trayN()) - 1; } }
        { static int f = 0; if (dev::settings < 0) buttonsMode = false;   // -1: as if touched
          if (dev::settings && ++f == 200) { closeView(); openSettings(); st.fromMenu = dev::settings == 2; } if (f == 330 && dev::settings > 2) pressOption(dev::settings == 3 ? OPT_ABANDON : OPT_EXIT); }
#endif
        const float dt = 1.0f / 60;
        if (actTitleT > 0) actTitleT -= dt;
        if (viewPile == 4 && scrollWait > 0) {
            scrollWait -= dt;
            float u = std::max(0.0f, scrollWait) / 3;
            if (scrollWait < 3) viewScroll = viewVel = mapSpan() * ease::exp10(std::min(1.0f, u));
            if (scrollWait <= 0) viewScroll = viewVel = 0;
        }
        if (viewPile == 4 && !mapDismissable && scrollWait <= 0) {   // oscillateColor: fades in over 1 s, then pulses
            tipFader += dt;
            if (tipFader > 1) { tipFader = 1; tipTimer += dt * 5; }
        }
        if (pickWait > 0 && (pickWait -= dt) <= 0) {      // animWaitTimer: the old room taken, its edge taken
            pickWait = 0;
            if (mapCurY >= 0 && firstRoomChosen) {
                mapVis[mapCurY][mapCurX].taken = true;
                for (const MapEdge& e : actMap.rows[mapCurY][mapCurX].edges)   // to the boss: every edge (markAsTaken)
                    if (isBoss(pickX, pickY) || (e.dstX == pickX && e.dstY == pickY)) mapTakenEdges.push_back(e.id);
            }
            roomFade();                                         // nextRoomTransitionStart: fadeOut
        }
        tickTransition(true);
    }
    // nextRoomTransition: the last room's list entry goes (monsterList / eliteMonsterList.remove(0), or the list
    // is refilled if it ran dry), the picked room becomes the current one and is entered. Monster and elite rooms
    // fight the list's front (getMonsterForRoomCreation: refilled first if empty). Rooms not ported yet (rest,
    // shop, treasure, event) are empty rooms with only Proceed.
    RoomType curRoom = RoomType::None, stubRoom = RoomType::None;
    // ProceedButton in MonsterRoomBoss: TreasureRoomBoss (floor 17); then, the act won, its end
    void enterBossChest() {
        if (!loadingChest) histLeave();
        inBossChest = true; curRoom = RoomType::Treasure; eventFight = false;
        if (!loadingChest) histEnter('C', 'C');
        if (!loadingChest) { charstat::add("TOTAL_FLOORS"); if (run.standard()) charstat::atLeast("HIGHEST_FLOOR", floorNum()); }
        if (!loadingChest) saveRun(SAVE_ENTER_ROOM);      // TreasureRoomBoss: entered through nextRoomTransition
        loadingChest = false;
        relicsEnterRoom(RoomType::Boss); relicsJustEntered(RoomType::Boss);   // TreasureRoomBoss is no TreasureRoom
        roomUi = makeBossChest(*this); roomUi->enter();
    }
    bool loadingChest = false;
    // ProceedButton.goToNextDungeon, then CardCrawlGame's new TheCity(p, specialOneTimeEventList): the AbstractDungeon
    // constructor's dungeonTransitionSetup (actNum++, cardRng to the next 250, the lists cleared, a full heal),
    // generateMonsters and initializeBoss on the running monsterRng, the act's event and shrine lists (the one-time
    // list carries on), then TheCity's own: mapRng = seed + actNum * 100, generateMap, changeBGM, currMapNode (0, -1)
    // in an EmptyRoom. DungeonTransitionScreen completes at once; the map opens with its scroll and the act's title
    // (LevelTransitionTextOverlayEffect). No save here: the next is on entering a room, as in the original.
    float actTitleT = 0;
    // The act's map from its mapRng, which the burning elite's buff draws from next (Settings.isFinalActAvailable and no
    // Emerald Key yet: setEmeraldElite marks an elite); The Ending's is fixed.
    void makeActMap() {
        StsRandom mr(mapRngSeed((int64_t)run.seed, actNum()));
        if (inEnding()) generateEndingMap(actMap);
        else { MapParams p; p.ascension = run.asc; p.placeEmeraldKey = run.finalAct && !run.emeraldKey; 
               p.eliteSwarm = modOn(MOD_ELITE_SWARM); p.onePath = modOn(MOD_UNCERTAIN); p.mimicInfestation = run.mimicMap; generateMap(actMap, mr, p); }
        run.mapRng = mr; mapFlames.clear(); mapFlameT = 0;
    }
    void enterNextAct() {
        run.floorBase = floorNum(); run.secondBoss = false;
        if (++run.act > 3 && run.endless) { run.act = 1; run.loop++; }         // Endless: TheBeyond, then Exordium again
        run.mimicMap = run.endless && blight(BL_MIMIC);
        sfx::ambience(ambianceKey());   // DUNGEON_TRANSITION fades the old scene's ambiance out; the new scene fades its own in
        {   // dungeonTransitionSetup
            StsRandom& cr = run.cardRng;
            if (cr.counter > 0 && cr.counter < 250) cr.setCounter(250);
            else if (cr.counter > 250 && cr.counter < 500) cr.setCounter(500);
            else if (cr.counter > 500 && cr.counter < 750) cr.setCounter(750);
            run.eventChances = EventChances{};               // EventHelper.resetProbabilities
            potionMod = 0;                                   // AbstractRoom.blizzardPotionMod
            heartHeal = 1.5f;                                // floorNum > 1: panelHealEffect
            if (!healBlocked()) run.hp = std::min(run.maxHp, run.hp + healed(run.asc >= 5 ? (int)std::floor((run.maxHp - run.hp) * 0.75f + 0.5f) : run.maxHp));   // player.heal
        }
        generateActMonsters(run.act, run.lists, run.monsterRng);
        run.bosses = initializeActBoss(run.act, run.monsterRng, unlocks::bossSeen);
        if (run.act == 3) initBeyondEventLists(run.events); else if (run.act == 2) initCityEventLists(run.events);   // The Ending has no events
        else if (run.act == 1) {                             // Exordium again: its relic pools and one-time events too
            initExordiumEventLists(run.events, noteAvailable()); startRelicPools({}); tellMods(sts::modding::RunEvent::Dungeon);
        }
        mapReset((uint32_t)run.seed + (uint32_t)run.act);   // currMapNode (0, -1), no room chosen, no path
        makeActMap();
        mapBoss = bossIcon(run.bosses[0]);
        curRoom = RoomType::None; roomUi.reset(); procLabel = nullptr; procShow = false;
        beginRoomless(RoomType::None);                       // the EmptyRoom behind the map (freshCombat: the healed player)
        tellMods(sts::modding::RunEvent::StartAct, true);
        {   // TheCity's constructor: changeBGM(id), the track by miscRng (seed + floorNum, as the last room left it)
            StsRandom misc((int64_t)run.seed + floorNum());
            music::justFadeOutTempBGM();
            music::changeBGM(actTrack(run.act, misc));
        }
        if (run.act == 1) {                                  // Exordium's NeowRoom, saved (ENDLESS_NEOW); no map before it
            roomUi = makeNeowRoom(*this); roomUi->enter(); saveRun(SAVE_ENTER_ROOM);
            return;
        }
        openMap(true);                                       // CardCrawlGame: dungeonMapScreen.open(true)
        actTitleT = 5;
    }
    // ProceedButton.goToDoubleBoss: ascension 20, The Beyond's first boss down (and two more on the list): the next one, in
    // the same room, a floor on
    bool doubleBoss() const { return run.asc >= 20 && run.act == 3 && !run.secondBoss && run.bosses.size() == 3; }
    void enterSecondBoss() {
        histLeave();
        run.bosses.erase(run.bosses.begin()); run.secondBoss = true; mapBoss = bossIcon(run.bosses[0]);
        enterRoom(kBossX, kBossY);
    }
    void enterActEnd() {
        histLeave();
        inBossChest = false; actDone = true; curRoom = RoomType::None;
        if (run.act >= 3) histEnter('H', 'H');
        roomUi = run.act >= 3 ? makeSpireHeart(*this) : makeActEnd(*this); roomUi->enter();
    }
    // ---- The run history (MetricData): each floor noted as it is entered and left
    static char histSym(RoomType r) {
        switch (r) { case RoomType::Monster: return 'M'; case RoomType::Elite: return 'E'; case RoomType::Rest: return 'R'; case RoomType::Shop: return '$';
                     case RoomType::Treasure: return 'T'; case RoomType::Boss: return 'B'; default: return '?'; }
    }
    std::vector<std::string> histDeck() const { std::vector<std::string> v; for (auto& k : run.deck) v.push_back(std::string(k.def->id) + (k.upgraded ? "+" : "")); return v; }
    std::vector<std::string> histRelics() const { std::vector<std::string> v; for (auto& r : run.relics) v.push_back(r.def->id); return v; }
    // What the deck and the relics gained and lost since the last look goes to the floor under way (before the first one,
    // Neow's, to none). Also before each save, whose deck the next look starts from.
    void histLook() {
        const auto d = histDeck(), r = histRelics();
        for (auto& k : run.deck) seen::mark('C', k.def->id);
        for (auto& k : run.relics) seen::mark('R', k.def->id);
        seen::flush();
        if (!run.path.empty()) { diffRelics(run.pathRelics, r, run.path.back().notes); diffDeck(run.pathDeck, d, run.path.back().notes); }
        run.pathDeck = d; run.pathRelics = r;
    }
    void histSkip(const Card* k) { if (!run.path.empty()) run.path.back().notes.push_back(std::string("s") + k->def->id + (k->upgraded ? "+" : "")); }
    void histFight() {                                    // addEncounterData, at a fight's end or in it (the death)
        if (c) for (auto* pile : {&c->drawPile, &c->hand, &c->discardPile, &c->exhaustPile}) for (Card* k : *pile) seen::mark('C', k->def->id);   // those made in it
        seen::flush();
        if (run.path.empty() || !c || !*encounter) return;
        FloorRecord& f = run.path.back(); f.fight = encounter; f.damage = c->damageReceivedThisCombat; f.turns = c->turn;
    }
    void histLeave() {
        histLook();
        if (run.path.empty()) return;
        FloorRecord& f = run.path.back();
        f.hp = c ? c->player.currentHealth : run.hp; f.maxHp = c ? c->player.maxHealth : run.maxHp; f.gold = c ? c->player.gold : run.gold;
        if (rwMode != RW_NONE) for (auto& r : rw) if (r.type == RwItem::Cards) for (Card* k : r.cards) histSkip(k);   // card rewards left behind
    }
    void histEnter(char node, char room) {
        FloorRecord f; f.floor = floorNum(); f.node = node; f.room = room;
        f.hp = f.hp0 = run.hp; f.maxHp = f.maxHp0 = run.maxHp; f.gold = f.gold0 = run.gold;
        run.path.push_back(f);
    }
    // The run is over (Metrics.gatherAllDataAndSave): its record goes to the profile's file, once
    void histRecord(bool won, int score, int hp = -1) {   // hp: before the end took it (the Spire Heart's sleep)
        if (run.recorded || !run.active) return;
        run.recorded = true;
        const bool inFight = c && !c->monsters.empty() && *encounter && c->outcome() != Combat::Outcome::Victory;
        if (inFight) histFight();
        histLeave();
        if (hp >= 0 && !run.path.empty()) run.path.back().hp = hp;
        RunRecord r; r.cls = (int)run.cls; r.victory = won; r.score = score; r.floor = floorNum(); r.seed = (int64_t)run.seed; r.seedSet = run.seedSet; r.asc = run.asc; r.mode = run.daily ? 1 : run.trial ? 2 : 0; r.mods = modList();
        r.time = (int64_t)std::time(nullptr); r.playtime = (int)run.playtime; r.gold = c ? c->player.gold : run.gold;
        r.hp = c ? c->player.currentHealth : run.hp; r.maxHp = c ? c->player.maxHealth : run.maxHp;
        if (hp >= 0) r.hp = hp;
        if (!won && inFight) r.killedBy = encounter;
        r.deck = histDeck(); r.relics = histRelics(); r.path = run.path;
        disk::append(histPath(saveSlot()), runText(r));
    }
    // The relics' onEnterRoom, in pickup order. node: the room as the map has it, before a ? is rolled (so a shop behind
    // a ? wakes none of these)
    void relicsEnterRoom(RoomType node) {
        const bool shop = node == RoomType::Shop;
        for (size_t i = 0; i < run.relics.size(); i++) {
            OwnedRelic& r = run.relics[i]; const char* id = r.def->id;
            if (!std::strcmp(id, "MawBank") && r.counter != -2) { r.flash = 2; if (!goldBlocked()) { run.gold += 12; run.tally.goldGained += 12; onGoldGained(); } }
            else if (!std::strcmp(id, "SsserpentHead") && node == RoomType::Event) { r.flash = 2; if (!goldBlocked()) { run.gold += 50; run.tally.goldGained += 50; onGoldGained(); } }
            else if (!std::strcmp(id, "Smiling Mask") || !std::strcmp(id, "The Courier") || !std::strcmp(id, "Membership Card")) { r.pulse = shop; if (shop) r.flash = 2; }
            else if (!std::strcmp(id, "Black Star")) { r.pulse = node == RoomType::Elite; if (r.pulse) r.flash = 1; }
        }
    }
    // justEnteredRoom: the room after the roll (Meal Ticket's 15 HP in a shop, Cursed Key at a chest). True: Meal Ticket
    // shows over the player once the room is up
    bool relicsJustEntered(RoomType room) {
        bool meal = false;
        for (auto& r : run.relics) {
            if (!std::strcmp(r.def->id, "MealTicket") && room == RoomType::Shop) { r.flash = 2; meal = true; if (!healBlocked()) { run.hp = std::min(run.maxHp, run.hp + healed(15)); healSfx(); } }   // player.heal(15)
            if (!std::strcmp(r.def->id, "Cursed Key")) { r.pulse = room == RoomType::Treasure; if (r.pulse) r.flash = 2; }
        }
        return meal;
    }
    void enterRoom(int x, int y, bool loading = false) {   // loading: a continued run's room (no list step, no save)
        auto& L = run.lists;
        if (!loading) histLeave();
        if (!loading && !run.noteLeft.empty()) { note::leave(run.noteLeft, run.noteLeftUp); run.noteLeft.clear(); }   // nextRoomTransition: NOTE_CARD, as the event's room is left
        if (loading) {}
        else if (curRoom == RoomType::Elite) { if (!L.elites.empty()) L.elites.erase(L.elites.begin()); else generateActElites(run.act, L, run.monsterRng, 10); }
        else if (curRoom == RoomType::Monster) { if (!L.monsters.empty()) L.monsters.erase(L.monsters.begin()); else generateActStrong(run.act, L, run.monsterRng, 12); }
        mapHoverX = mapHoverY = -1; pickX = pickY = -1;
        mapDismissable = true;
        eventFight = false; eventRw.clear();
        if (isBoss(x, y)) {                               // MonsterRoomBoss: the boss list's front
            atBoss = true; curRoom = RoomType::Boss;
            if (!loading) histEnter('B', 'B');
            if (!loading) { charstat::add("TOTAL_FLOORS"); if (run.standard()) charstat::atLeast("HIGHEST_FLOOR", floorNum()); }
            if (!loading) saveRun(SAVE_ENTER_ROOM);       // saveIfAppropriate(ENTER_ROOM)
            music::silenceBGM();                          // MonsterRoomBoss.onPlayerEntry (the boss brings its own)
            relicsEnterRoom(curRoom); relicsJustEntered(curRoom);
            startFight(forced(run.bosses[0].c_str()), RoomKind::Boss);
            return;
        }
        mapCurX = x; mapCurY = y; firstRoomChosen = true;
        if (!loading) histEnter(histSym(actMap.rows[y][x].room), '?');
        if (!loading) { charstat::add("TOTAL_FLOORS"); if (run.standard()) charstat::atLeast("HIGHEST_FLOOR", floorNum()); }   // nextRoomTransition: incrementFloorClimbed; updateFurthestAscent on standard runs
        if (!loading) saveRun(SAVE_ENTER_ROOM);           // saveIfAppropriate(ENTER_ROOM): before the event roll and onEnterRoom
        curRoom = actMap.rows[y][x].room;
#if defined(STS3DS_DEV) && defined(STS3DS_STUBROOM)
        if (y > 0) curRoom = (RoomType)STS3DS_STUBROOM;
#endif
        const bool leftShop = run.lastWasShop; run.lastWasShop = false;
        relicsEnterRoom(curRoom);                         // onEnterRoom sees the ? node's EventRoom, before its roll
        if (curRoom == RoomType::Event) {                 // nextRoomTransition: EventHelper.roll on eventRng, the room it makes
            run.tally.mysteryMachine++;                   // MapRoomNode: an EventRoom node
            EventRollContext ctx; ctx.inShop = leftShop; ctx.floorNum = floorNum();
            for (auto& r : run.relics) if (!std::strcmp(r.def->id, "Juzu Bracelet")) ctx.juzu = true;
            bool juzuUsed = false; ctx.juzuUsed = &juzuUsed;
            OwnedRelic* tiny = ownedRelic("Tiny Chest");
            if (tiny) ctx.tinyChestCounter = &tiny->counter;
            int tinyWas = tiny ? tiny->counter : -1;
            RoomResult rr = forceEvent.empty() ? rollEventRoom(run.eventChances, run.eventRng, ctx) : RoomResult::Event;
#if defined(STS3DS_DEV) && defined(STS3DS_EVENT)
            rr = RoomResult::Event;
#endif
            if (tiny && tiny->counter == 0 && tinyWas == 3) tiny->flash = 2;   // the 4th: flash()
            if (juzuUsed) if (OwnedRelic* j = ownedRelic("Juzu Bracelet")) j->flash = 2;
            if (rr == RoomResult::Monster) curRoom = RoomType::Monster;          // a fight from the list (the map keeps "?")
            else if (rr == RoomResult::Elite) curRoom = RoomType::Elite;
            else if (rr == RoomResult::Shop) curRoom = RoomType::Shop;
            else if (rr == RoomResult::Treasure) curRoom = RoomType::Treasure;
        }
        if (curRoom == RoomType::Shop) run.lastWasShop = true;
        if (!run.path.empty()) run.path.back().room = histSym(curRoom);
        const bool mealUp = relicsJustEntered(curRoom);
        if (curRoom == RoomType::Monster) {
            if (L.monsters.empty()) generateActStrong(run.act, L, run.monsterRng, 12);
            startFight(forced(L.monsters[0].c_str()), RoomKind::Monster);
        } else if (curRoom == RoomType::Elite) {
            if (L.elites.empty()) generateActElites(run.act, L, run.monsterRng, 10);
            // AbstractPlayer.preBattlePrep's company in the burning elite's room: one of four buffs (mapRng.random(0, 3))
            nextEmerald = x == actMap.emeraldX && y == actMap.emeraldY ? (int)run.mapRng.random((int32_t)3) : -1;
            startFight(forced(L.elites[0].c_str()), RoomKind::Elite);
        } else {
            if (curRoom == RoomType::Rest)                         // RestRoom.onPlayerEntry: relics' onEnterRestRoom
                for (auto& r : run.relics) {
                    if (!std::strcmp(r.def->id, "Ancient Tea Set")) { r.counter = -2; r.flash = 2; r.pulse = true; }
                    if (!std::strcmp(r.def->id, "Eternal Feather")) {   // 3 HP per 5 cards in the deck
                        int h = (int)run.deck.size() / 5 * 3;
                        r.flash = 2; if (h > 0 && c) { c->player.heal(*c, h); run.hp = c->player.currentHealth; healSfx(); }
                    }
                }
            roomUi = makeRoom(*this, curRoom); roomUi->enter();
            if (mealUp) if (const RelicDef* d = ownedRelicDef("MealTicket")) relicFx.push_back({d, creatureX(&c->player), hbCY(&c->player)});
        }
    }
    std::unique_ptr<RoomUi> roomUi;         // the non-combat room being shown (null in fights)
    // What every room without a fight starts with: a fresh run-backed combat with no monsters (so the bars and piles
    // read the run), the room's scene, and nothing left over from the last room.
    void beginRoomless(RoomType t) {
        freshCombat(svcGetSystemTick() ^ (u64)(fight * 7919));
        fight++;
        roomless = true; stubRoom = RoomType::None; encounter = "";   // (StubRoom marks itself: the "not ported" line)
        (void)t;
        battleStarted = false; anims.clear(); ghosts.clear(); shown.clear(); fx.clear(); spikes.clear(); cparts.clear(); cemits.clear(); resetStance(); bubbles.clear(); speech.clear(); saidPower.clear(); handPos.clear(); trail.clear(); ledger.clear(); ledgerCur = nullptr;
        ban = Banner(); displayGold = -1; potOpen = potAim = barFocus = -1; potTouch = false; viewPile = 0;
        randomizeScene();
        rw.clear(); cr.clear(); crItem = -1; rwMode = RW_NONE; rwBare = false; blackA = 0;
    }
    // The reward screen with nothing on it under `label`, so Proceed goes on to the map (how a room ends).
    void openEmptyRewards(const char* label) {
        rw.clear(); cr.clear(); crItem = -1; rwBare = false;
        rwMode = RW_LIST; rwAnim = 0.5f; rwFocus = 0; rwPress = -1; blackA = 0;
        bannerAppear(label, false);
        procShow = true; procX = kProcHide; procPress = false; procWavy = 0;
    }
    // A room's end where the original shows only ProceedButton (phase COMPLETE in a rest site).
    void openProceedOnly() {
        rw.clear(); cr.clear(); crItem = -1; rwBare = true;
        rwMode = RW_LIST; rwAnim = 0; rwFocus = 0; rwPress = -1; blackA = 0;
        procShow = true; procX = kProcHide; procPress = false; procWavy = 0;
    }
    static const char* stubRoomName(RoomType t) {         // the map legend's names
        switch (t) { case RoomType::Event: return spr::kLegendText[0]; case RoomType::Shop: return spr::kLegendText[1];
                     case RoomType::Treasure: return spr::kLegendText[2]; case RoomType::Rest: return spr::kLegendText[3];
                     case RoomType::Boss: return "Boss"; default: return ""; }
    }
    // FadeWipeParticle and the fade, over both screens as one tall sheet (the touch screen 264 below the top one's
    // top, 40 in): the fader band (720 x 388 at 240 / 1080) sliding down with the flat block above it, then
    // AbstractDungeon's fadeColor square over everything.
    void drawTransition(bool top) {
        const float oy = top ? 0 : 240 + kScreenGap, w = top ? 400 : 320;
        const u32 fc = fadeRgb();
        if (wipe.on && wipe.a > 0 && wipe.delay <= 0) {
            // The band and the block meet on a whole pixel and don't overlap, and the band starts at the middle of its first
            // row of texels: half clear there, or doubled, the seam was a thin line across the screen
            C2D_Image im = img(g_sheet, spr::vfx_wipe_fader);
            Tex3DS_SubTexture cut = *im.subtex;
            if (!Tex3DS_SubTextureRotated(&cut)) cut.top -= 0.5f / im.tex->height; else cut.left += (cut.right > cut.left ? 0.5f : -0.5f) / im.tex->width;
            im.subtex = &cut;
            const float hb = 388 * 240.0f / 1080, Hs = 240 * 2 + kScreenGap;
            float yb = -hb + (Hs + 2 * hb) * ease::pow3In(wipe.dur);   // the band's foot, measured up from the bottom
            const float bandTop = std::floor(Hs - (yb + hb) - oy + 0.5f);
            C2D_ImageTint t; C2D_PlainImageTint(&t, (fc & 0x00FFFFFF) | ((u32)(255 * wipe.a) << 24), 1);
            C2D_DrawImageAt(im, -8, bandTop, 0.996f, &t, (w + 16) / im.subtex->width, hb / im.subtex->height);
            if (bandTop > 0) C2D_DrawRectSolid(-8, 0, 0.996f, w + 16, std::min(240.0f, bandTop), (fc & 0x00FFFFFF) | ((u32)(255 * wipe.a) << 24));
        }
        if (fadeA > 0) C2D_DrawRectSolid(-8, 0, 0.998f, w + 16, 240, (fc & 0x00FFFFFF) | ((u32)(255 * fadeA) << 24));
    }
    // SingleCardViewPopup on the top screen: the screen fades to 90% black (pow2In over 0.25 s) behind the card at the
    // popup's size (150 x 210, a quarter of its 600 x 840), the card's keyword tooltips beside it (TipHelper, 10 px off
    // the card's right edge, from 64% of its height down, raised to fit), and the prev / next arrows at the screen's
    // edges when the hand has a card that way. With keywords the card and tips are centred as a pair, so all fits.
    // View Upgrade shows an upgraded copy, its changed numbers in green (displayUpgrades).
    void drawInspect() {
        inspectT = std::min(0.25f, inspectT + 1.0f / 60);
        float u = 1 - inspectT * 4;
        C2D_DrawRectSolid(-8, 0, 0.888f, 416, 240, C(0, 0, 0, (u8)(0.9f * (1 - u * u) * 255)));
        inspectBody(c->hand[focus], 0.9f);
        C2D_Image ar = img(g_sheet, spr::ui_popup_arrow);
        float ah = ar.subtex->height;
        if (focus > 0) C2D_DrawImageAt(ar, 4, 120 - ah / 2, 0.92f, nullptr, 1, 1);
        if (focus < (int)c->hand.size() - 1) C2D_DrawImageAt(ar, 396, 120 - ah / 2, 0.92f, nullptr, -1, 1);
    }
    // Enemy inspect: the game shows a monster's name and tips while the mouse is over it (AbstractMonster.renderName,
    // renderTip). Here Y enters the mode on the first living enemy, the D-pad (or L / R) steps between them, B or Y
    // leaves; it works on either side's turn and doesn't touch the hand.
    int enemyInspect = -1;
    int aimedAt() const {                 // the monster inspected or aimed at (hb.hovered): the reticle and its name
        return enemyInspect >= (int)living().size() ? -1 : enemyInspect >= 0 ? enemyInspect : (aimCard || potAim >= 0) ? hover : -1;
    }
    // The reticle: the unit inspected or aimed at, and those a held or raised card reaches (AbstractPlayer.renderHoverReticle)
    bool reticled(const Creature* u) const {
        const bool self = u == &c->player; const int at = aimedAt(); auto alive = living();
        if (enemyInspect >= 0) return enemyInspect >= (int)alive.size() ? self : alive[enemyInspect] == u;
        if (at >= 0 && at < (int)alive.size() && alive[at] == u) return true;
        const int n = (int)c->hand.size(), i = dragging ? (inDrop ? touchCard : -1) : selected;
        if (viewPile || potAim >= 0 || i < 0 || i >= n || c->player.isDead) return false;
        const CardTarget t = c->hand[i]->def->target;
        return self ? t == CardTarget::Self || t == CardTarget::SelfAndEnemy || t == CardTarget::All : t == CardTarget::AllEnemy || t == CardTarget::All;
    }
    // FlashIntentEffect: every 0.17 s for 1 s a copy of the intent grows from nothing to 5x (Interpolation.fade) and fades
    // (alpha duration / 2), additive, over the monsters and their bars
    void intentFlashes() {
        for (auto& p : c->monsters) {
            const Monster* m = p.get(); Anim& a = animOf(m);
            if (m->isDying || (!a.intentFlashLeft && a.intentFlash.empty())) continue;
            if (a.intentFlashLeft > 0) { if (--a.intentFlashSpawn <= 0) { a.intentFlash.push_back(0); a.intentFlashSpawn = 10; } a.intentFlashLeft--; }
            if (a.intentFlash.empty() || a.intentSpr < 0 || m->intent == Intent::Stun) continue;
            LinearFx lfx;
            additive(true);
            for (size_t i = 0; i < a.intentFlash.size();) {
                float dur = 1 - a.intentFlash[i] / 60.0f, sc = ease::lerp(5, 0.01f, ease::fade(dur));
                C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * dur / 2)), 0);
                C2D_DrawImageAtRotated(img(g_sheet, a.intentSpr), a.ix, a.iy, 0.6945f, 0, &t, sc, sc);
                if (++a.intentFlash[i] >= 60) a.intentFlash.erase(a.intentFlash.begin() + i); else i++;
            }
            additive(false);
        }
    }
    bool enemyInspectInput(u32 down) {
        auto alive = living();
        bool on = c->outcome() == Combat::Outcome::Ongoing && !alive.empty();
        if (enemyInspect < 0) {
            if (!(down & KEY_Y) || !on || viewPile || inspecting || potOpen >= 0 || potAim >= 0) return false;
            enemyInspect = 0; selected = -1; targeting = false; barFocus = -1; cancelDrag();
            return true;
        }
        if (!on || (down & (KEY_B | KEY_Y | KEY_TOUCH))) { enemyInspect = -1; return !(down & KEY_TOUCH); }
        int n = (int)alive.size() + 1;                          // and the player: the stance and powers (renderPowerTips)
        if (enemyInspect >= n) enemyInspect = n - 1;
        if (down & (KEY_DLEFT | KEY_DUP | KEY_L)) enemyInspect = (enemyInspect + n - 1) % n;
        if (down & (KEY_DRIGHT | KEY_DDOWN | KEY_R)) enemyInspect = (enemyInspect + 1) % n;
        return true;
    }
    struct EnemyTip { std::string header, body; int icon; };
    // updateIntentTip: the header and the sentence around the damage (TEXT indices as the game's switch)
    static bool intentTip(const Monster* m, EnemyTip& t) {
        const char* const* T = spr::kIntentText;
        bool multi = m->intentMulti >= 0;
        std::string d = std::to_string(m->intentDmg), x = std::to_string(m->intentMulti);
        t.icon = intentTipIcon(m);
        switch (m->intent) {
        case Intent::Attack:       t.header = T[0];  t.body = multi ? T[1] + d + T[2] + x + T[3] : T[4] + d + T[5]; break;
        case Intent::AttackBuff:   t.header = T[6];  t.body = multi ? T[7] + d + T[2] + x + T[8] : T[9] + d + T[5]; break;
        case Intent::AttackDebuff: t.header = T[10]; t.body = T[11] + d + T[5]; break;
        case Intent::AttackDefend: t.header = T[0];  t.body = multi ? T[12] + d + T[2] + x + T[3] : T[12] + d + T[5]; break;
        case Intent::Buff:         t.header = T[10]; t.body = T[19]; break;
        case Intent::Debuff:       t.header = T[10]; t.body = T[20]; break;
        case Intent::StrongDebuff: t.header = T[10]; t.body = T[21]; break;
        case Intent::Defend:       t.header = T[13]; t.body = T[22]; break;
        case Intent::DefendDebuff: t.header = T[13]; t.body = T[23]; break;
        case Intent::DefendBuff:   t.header = T[13]; t.body = T[24]; break;
        case Intent::Escape:       t.header = T[14]; t.body = T[25]; break;
        case Intent::Magic:        t.header = T[15]; t.body = T[26]; break;
        case Intent::Sleep:        t.header = T[16]; t.body = T[27]; break;
        case Intent::Stun:         t.header = T[17]; t.body = T[28]; break;
        case Intent::Unknown:      t.header = T[18]; t.body = T[29]; break;
        default: return false;
        }
        return true;
    }
    static std::string goldWords(const std::string& s) {           // FontHelper.colorString(s, "y"): every word gold
        std::string g; size_t i = 0;
        while (i < s.size()) { size_t j = s.find(' ', i); if (j == std::string::npos) j = s.size(); g += (g.empty() ? "#y" : " #y") + s.substr(i, j - i); i = j + 1; }
        return g;
    }
    // Each power's updateDescription, joined from its localization DESCRIPTIONS
    bool powerTip(const Power* p, const Creature* owner, bool onPlayer, EnemyTip& t) {
        const spr::PowerText* pt = nullptr;
        const bool bomb = p->id.rfind("TheBomb", 0) == 0;                  // "TheBomb" + bombIdOffset
        for (auto& e : spr::kPowerText) if (p->id == e.id || (bomb && !std::strcmp(e.id, "TheBomb"))) pt = &e;
        if (std::string nm, ds, im; !pt && sts::modding::powerText(*p, nm, ds, im)) { t.header = nm; t.body = ds; t.icon = powerIcon(p->id); return true; }
        if (!pt) return false;
        const char* const* D = pt->desc;
        int a = p->amount; std::string n = std::to_string(a), on = onPlayer ? "" : monsterName(static_cast<const Monster*>(owner)->id);
        const std::string& id = p->id;
        t.header = pt->name; t.icon = powerIcon(id);
        if (id == "BackAttack" || id == "Surrounded") {
            t.body = D[0];
            if (id == "BackAttack" && owner && owner->id != "SpireShield") t.icon = powerIcon("BackAttackR");   // BackAttackPower: by its side of the player
        }
        else if (id == "BeatOfDeath") t.body = D[0] + n + D[1];
        else if (id == "Invincible") t.body = a > 0 ? D[0] + n + D[1] : std::string(D[2]);
        else if (id == "Strength" || id == "Dexterity") t.body = a > 0 ? D[0] + n + D[2] : D[1] + std::to_string(-a) + D[2];
        else if (id == "Vulnerable") t.body = D[0] + std::string(onPlayer && c->hasRelic("Odd Mushroom") ? "25" : !onPlayer && c->hasRelic("Paper Frog") ? "75" : "50") + D[1] + n + (a == 1 ? D[2] : D[3]);
        else if (id == "Weakened") t.body = D[0] + std::string(!onPlayer && c->hasRelic("Paper Crane") ? "40" : "25") + D[1] + n + (a == 1 ? D[2] : D[3]);
        else if (id == "Frail" || id == "Artifact") t.body = D[0] + n + (a == 1 ? D[1] : D[2]);
        else if (id == "Ritual") t.body = (onPlayer ? D[2] : D[0]) + n + D[1];
        else if (id == "Angry") t.body = D[1] + n + D[2];
        else if (id == "Entangled") t.body = D[0];
        else if (id == "Metallicize") t.body = onPlayer ? D[0] + n + D[1] : D[2] + n + D[3];
        else if (id == "Thievery") t.body = on + D[0] + n + D[1];
        else if (id == "Flight" || id == "Hex") t.body = D[0] + n + D[1];
        else if (id == "Minion" || id == "Painful Stabs" || id == "Life Link") t.body = D[0];
        else if (id == "Generic Strength Up Power" || id == "Constricted") t.body = D[0] + n + D[1];
        else if (id == "Fading") t.body = a == 1 ? std::string(D[2]) : D[0] + n + D[1];
        else if (id == "Shifting") t.body = D[1];
        else if (id == "Compulsive" || id == "Intangible" || id == "Unawakened") t.body = D[0];
        else if (id == "Time Warp") t.body = D[0] + std::string("12") + D[1] + "2" + D[2];
        else if (id == "Draw Reduction") t.body = a == 1 ? std::string(D[0]) : D[1] + n + D[2];
        else if (id == "Regenerate" || id == "Curiosity") t.body = D[0] + n + D[1];
        else if (id == "Slow") { t.body = D[0] + goldWords(on) + D[1]; if (a != 0) t.body += D[2] + std::to_string(a * 10) + D[3]; }
        else if (id == "Explosive") t.body = a == 1 ? D[3] + std::string("30") + D[2] : D[0] + n + D[1] + "30" + D[2];
        else if (id == "Stasis") { const Card* k = stasisCard(*p); t.body = D[0] + goldWords(k ? cardName(k) : "") + D[1]; }
        else if (id == "Malleable") t.body = D[0] + n + D[1] + pt->name + D[2] + std::to_string(p->misc) + D[3];
        else if (id == "Barricade") t.body = onPlayer ? D[0] : D[1];
        else if (id == "No Draw" || id == "IntangiblePlayer" || id == "Pen Nib") t.body = D[0];
        else if (id == "Corruption") t.body = D[1];
        else if (id == "Mantra") t.body = D[0] + std::string("10") + D[1];   // what it takes, not what there is
        else if (id == "Buffer") t.body = a <= 1 ? std::string(D[0]) : D[1] + n + D[2];
        else if (id == "Plated Armor") t.body = onPlayer ? D[0] + n + D[1] : D[2] + n + D[3];
        else if (id == "Berserk") { t.body = D[0]; for (int i = 0; i < a; i++) t.body += "[R] "; t.body += "."; }
        else if (id == "Brutality") t.body = a == 1 ? D[0] + n + D[1] + n + D[2] : D[3] + n + D[4] + n + D[5];
        else if (id == "Combust") t.body = D[0] + std::to_string(p->misc) + D[1] + n + D[2];
        else if (id == "Dark Embrace" || id == "Evolve" || id == "Double Tap" || id == "DuplicationPower") t.body = a == 1 ? D[0] : D[1] + n + D[2];
        else if (id == "Split") {                                  // FontHelper.colorString(name, "y"): every word gold
            std::string g; size_t i = 0;
            while (i < on.size()) { size_t j = on.find(' ', i); if (j == std::string::npos) j = on.size(); g += (g.empty() ? "#y" : " #y") + on.substr(i, j - i); i = j + 1; }
            t.body = D[0] + g + D[1];
        }
        else if (id == "Magnetism") { std::string f = a > 1 ? D[1] : D[0]; if (size_t k = f.find("%s"); k != std::string::npos) f.replace(k, 2, n); t.body = f; }
        else if (id == "Mayhem") t.body = a == 1 ? std::string(D[0]) : D[1] + n + D[2];
        else if (id == "Panache") t.body = D[0] + n + (a == 1 ? D[1] : D[3]) + std::to_string(p->misc) + D[2];
        else if (bomb) {                                           // String.format(%1$s turns, %2$s damage)
            std::string f = a == 1 ? D[1] : D[0], dm = std::to_string(p->misc);
            auto put = [&](const char* k, const std::string& v) { size_t q = f.find(k); if (q != std::string::npos) f.replace(q, 4, v); };
            if (a == 1) put("%1$s", dm); else { put("%1$s", n); put("%2$s", dm); }
            t.body = f;
        }
        else if (id == "NoBlockPower") t.body = D[0];
        // the Silent's (their updateDescription)
        else if (id == "Poison") t.body = (onPlayer ? D[0] : D[2]) + n + D[1];
        else if (id == "Energized" || id == "EnergizedBlue" || id == "Retain Cards" || id == "Double Damage" || id == "Heatsink")
            t.body = D[0] + n + (a <= 1 ? D[1] : D[2]);
        else if (id == "Infinite Blades" || id == "Draw Card" || id == "Hello") t.body = D[0] + n + (a > 1 ? D[1] : D[2]);
        else if (id == "Creative AI") t.body = D[0] + n + (a > 1 ? D[2] : D[1]);
        else if (id == "Blur" || id == "Burst" || id == "CorpseExplosionPower" || id == "Phantasmal" || id == "Echo Form" ||
                 id == "Amplify" || id == "Equilibrium" || id == "Loop" || id == "Rebound") t.body = a <= 1 ? std::string(D[0]) : D[1] + n + D[2];
        else if (id == "Tools Of The Trade") t.body = a == 1 ? D[0] + n + D[1] + n + D[2] : D[0] + n + D[3] + n + D[4];
        else if (id == "Wraith Form v2") t.body = D[0] + std::to_string(-a) + D[1];
        else if (id == "Night Terror") {                           // the card's name in gold, word by word (colorString)
            const Card* k = nightmareCard(*p); std::string nm = k ? cardName(k) : "", g; size_t i = 0;
            while (i < nm.size()) { size_t j = nm.find(' ', i); if (j == std::string::npos) j = nm.size(); g += (g.empty() ? "#y" : " #y") + nm.substr(i, j - i); i = j + 1; }
            t.body = D[0] + n + " " + g + D[1];
        }
        // the Defect's
        else if (id == "Focus") t.body = a > 0 ? D[0] + n + D[2] : D[1] + std::to_string(-a) + D[2];
        else if (id == "Lockon") t.body = D[0] + std::string("50") + D[1] + n + (a == 1 ? D[2] : D[3]);
        else if (id == "Electro") t.body = D[0];
        else if (id == "Draw") t.body = D[0] + n + (a > 0 ? (a == 1 ? D[1] : D[3]) : (a == -1 ? D[2] : D[4]));
        // the Watcher's
        else if (id == "BattleHymn" || id == "Study") t.body = D[0] + n + (id == "Study" ? (a > 1 ? D[2] : D[1]) : (a > 1 ? D[1] : D[2]));
        else if (id == "Adaptation") t.body = D[0] + n + (a > 1 ? D[2] : D[1]);
        else if (id == "Collect" || id == "FreeAttackPower") t.body = a == 1 ? std::string(D[0]) : D[1] + n + D[2];
        else if (id == "DevaForm") t.body = p->misc == 1 ? D[0] + std::string(D[3]) + n + D[4] : D[1] + std::to_string(p->misc) + D[2] + D[3] + n + D[4];
        else if (id == "EndTurnDeath" || id == "MasterRealityPower" || id == "WrathNextTurnPower") t.body = D[0];
        else if (id == "EnergyDownPower") { t.body = D[0]; for (int i = 0; i < a; i++) t.body += "[E] "; t.body += D[1][0] ? D[1] : "."; }
        else if (!D[1][0]) t.body = D[0];                          // no number in it: Confusion, No Skills, no stance change
        else t.body = D[0] + n + D[1];                             // Curl Up, Spore Cloud, Anger, Sadistic, Shackled
        return true;
    }
    // The inspected enemy's name (AbstractMonster.renderName, run for every monster so the last one fades out): while
    // it is inspected hoverTimer counts up, else falls back (fadeLerpSnap 12/s); the name's alpha is 2 x hoverTimer
    // (capped at 1), else it fades (3/s). Its colour runs DARK_GRAY -> CREAM (red over 0.1 s, green and blue over
    // 0.33 s), it drops 8 game px into place (exp10Out on the alpha), and MOVE_NAME_BG behind it at half the alpha opens
    // from 1.5x to 2x wide (exp5Out). The backdrop is widened to fit our larger name font.
    void enemyNames() {
        auto alive = living(); const int named = aimedAt();
        const float dt = 1.0f / 60;
        for (int i = 0; i < (int)alive.size(); i++) {
            Monster* m = alive[i]; Anim& an = animOf(m);
            if (i == named) an.nameT += dt;
            else { an.nameT = ease::follow(an.nameT, 0, dt * 12); if (an.nameT < 0.01f) an.nameT = 0; }
            if (an.nameT != 0) an.nameA = std::min(1.0f, an.nameT * 2);
            else if (an.nameA > 0) { an.nameA = ease::follow(an.nameA, 0, dt * 3); if (an.nameA < 0.01f) an.nameA = 0; }
            if (an.nameA <= 0 || m->isDying) continue;
            float t = std::min(1.0f, an.nameT);
            float open = ease::lerp(1.5f, 2.0f, ease::exp5Out(t));
            auto ch = [&](float k, u8 to) { return (u8)ease::lerp(64, to, ease::fade(std::min(1.0f, t * k))); };
            u32 col = C(ch(10, 255), ch(3, 246), ch(3, 226), (u8)(255 * an.nameA));
            float bx, by, bw; barGeom(m, bx, by, bw);
            // under the bar, over the power row, as the game's (healthHb.cY: 36 game px under the hitbox, the bar's
            // centre 18), then the 8 px drop
            float ncx = bx + bw / 2, ncy = std::floor(by + 9 + 9 + 0.5f) + ease::lerp(0, 8 * kGame, ease::exp10Out(an.nameA));
            const char* nm = monsterName(m->id);
            C2D_Image bg = img(g_sheet, spr::ui_name_bg);
            float fit = std::max(1.0f, (textWidth(F_BOLD, nm) + 24) / bg.subtex->width);
            C2D_ImageTint bt; C2D_PlainImageTint(&bt, C(0, 0, 0, (u8)(255 * an.nameA / 2)), 1);
            { LinearFx lfx; C2D_DrawImageAtRotated(bg, ncx, ncy, 0.692f, 0, &bt, fit * open / 2, 1); }
            drawTextInkCentred(F_BOLD, nm, ncx, ncy, 0.6922f, col);
        }
    }
    // The inspected enemy's tips (renderTip: the intent's while it shows, then one a power) beside it on the top
    // screen: right of it, or left once it stands past TIP_X_THRESHOLD (1544 of 1920), clear of its name strip;
    // from the creature's middle height, lifted to stay on screen (calculateAdditionalOffset / ToAvoidOffscreen).
    void enemyInspectTop() {
        if (enemyInspect < 0) return;
        auto alive = living();
        if (enemyInspect > (int)alive.size()) return;
        const bool self = enemyInspect == (int)alive.size();
        Monster* m = self ? nullptr : alive[enemyInspect];
        Creature* who = self ? (Creature*)&c->player : (Creature*)m;
        std::vector<EnemyTip> tips; EnemyTip t;
        if (self) {                                             // AbstractPlayer.renderPowerTips: the stance's tip, then the powers'
            if (c->stance != Stance::Neutral) tips.push_back({spr::kStanceText[(int)c->stance][0], spr::kStanceText[(int)c->stance][1], -1});
            for (auto& p : c->player.powers) if (powerTip(p.get(), &c->player, true, t)) tips.push_back(t);
            if (tips.empty()) tips.push_back({chr().stringsKey, tr("No powers."), -1});
        } else {
        if (animOf(m).intentTarget >= 1 && !c->hasRelic("Runic Dome") && intentTip(m, t)) tips.push_back(t);   // Runic Dome: no intents
        for (auto& p : m->powers) if (powerTip(p.get(), m, false, t)) tips.push_back(t);
        }
        if (tips.empty()) return;
        const float kTipW = 150, kHead = 15, tz = 0.9f;
        std::vector<const char*> text; for (auto& e : tips) text.push_back(e.body.c_str());
        const TipStack ts = fitTips(text, kTipW * 280 / 320, 236 - 26, 2);
        Anim& am = self ? animOf(who) : skeletonFor(m);
        float bx, by, bw; barGeom(who, bx, by, bw);
        float nw = self ? 0 : textWidth(F_BOLD, monsterName(m->id)) + 24, ncx = bx + bw / 2;
        float cx = creatureX(who), half = std::max(15.0f, std::min(am.left, am.right)) + 6;
        float rEdge = std::max(cx + half, ncx + nw / 2 + 4), lEdge = std::min(cx - half, ncx - nw / 2 - 4);
        float tx = rEdge < 400.0f * 1544 / 1920 && rEdge + kTipW <= 398 ? rEdge : lEdge - kTipW;
        tx = std::floor(std::max(2.0f, tx));
        float tx2 = tx;                                          // a second column: outward, else on the other side
        if (ts.colH[1] > 0) {
            if (tx + 2 * kTipW + 4 <= 398) tx2 = tx + kTipW + 4;
            else { tx = std::max(tx, kTipW + 6); tx2 = tx - kTipW - 4; }
        }
        const float ty0 = std::floor(std::max(26.0f, std::min(creatureFloor(who) - am.top / 2 - 20, 236 - std::max(ts.colH[0], ts.colH[1]))));
        const float tx1 = tx;
        for (size_t i = 0; i < tips.size(); i++) {
            const float h = ts.h[i], ty = ty0 + ts.y[i], tx = ts.col[i] ? tx2 : tx1;
            draw(g_sheet, spr::ui_tips_top, tx, ty, tz);
            C2D_DrawImageAt(img(g_sheet, spr::ui_tips_mid), tx, ty + 15, tz, nullptr, 1, (h - 30) / 15.0f);
            draw(g_sheet, spr::ui_tips_bot, tx, ty + h - 15, tz);
            float hx = tx + 10;
            if (tips[i].icon >= 0) {                               // the tip's image left of the header, as TipHelper
                C2D_Image ic = img(g_sheet, tips[i].icon);
                float k = 13.0f / std::max(ic.subtex->width, ic.subtex->height);
                C2D_DrawImageAtRotated(ic, hx + 6, ty + 13, tz + 0.01f, 0, nullptr, k, k);
                hx += 15;
            }
            const char* hd = tips[i].header.c_str();
            tipHeader([&] { drawText(tipHeadFont(hd, tx + kTipW - 8 - hx), hd, hx, ty + 7, tz + 0.01f, kGold, 0, true); });
            drawRuns(ts.body[i], ts.f, tx + 10, ty + 9 + kHead - 2, ts.lh, tz + 0.01f, 1, 0, true);   // tipBodyFont: no border, a shadow
        }
    }
    // The card large with its keyword tips beside it (SingleCardViewPopup at the top screen's size); z is the card's
    // depth, the tips just over it.
    void inspectBody(const Card* card, float z, float cardY = 15) {
        Card up; const Card* show = card; const Card* before = nullptr;
        if (viewUpgrade && canPreviewUpgrade(card)) { up = *card; up.upgrade(); show = &up; before = card; }
        auto tips = cardKeywords(show);
        const float kTipW = 150, kPad = 10;
        float cx = tips.empty() ? 125 : 45;
        const float tz = z + 0.02f;
        // tooltips: header in the tip header font (gold), body cream, wrapped at BODY_TEXT_WIDTH (280 of 320)
        std::vector<const char*> text; for (auto* k : tips) text.push_back(k->desc);
        const float kTop = barOver() ? 26 : 4;                   // under the top bar where it stays up
        TipStack ts = fitTips(text, kTipW * 280 / 320, 236 - kTop, 1);
        float tw = kTipW;                                        // Rainbow's five tips: two narrower columns between the
        if (!ts.ok) { tw = 92; cx = 30; ts = fitTips(text, tw - 14, 236 - kTop, 2, 1); }   // card, moved left, and the arrow
        const float kx = tw / kTipW, pad = tw < kTipW ? 7 : 10;
        drawCardFace(show, cx, cardY, z, 150, 1, false, before);
        const float ty0 = std::floor(std::max(kTop, std::min(cardY + 210 * 0.64f, 236 - std::max(ts.colH[0], ts.colH[1])))), tx0 = cx + 150 + (tw < kTipW ? 4 : kPad);
        for (size_t i = 0; i < tips.size(); i++) {
            const float h = ts.h[i], ty = ty0 + ts.y[i], tx = tx0 + ts.col[i] * (tw + 2);
            C2D_DrawImageAt(img(g_sheet, spr::ui_tips_top), tx, ty, tz, nullptr, kx, 1);
            C2D_DrawImageAt(img(g_sheet, spr::ui_tips_mid), tx, ty + 15, tz, nullptr, kx, (h - 30) / 15.0f);
            C2D_DrawImageAt(img(g_sheet, spr::ui_tips_bot), tx, ty + h - 15, tz, nullptr, kx, 1);
            tipHeader([&] { drawText(tipHeadFont(tips[i]->header, tw - 2 * pad), tips[i]->header, tx + pad, ty + 7, tz + 0.01f, kGold, 0, true); });
            drawRuns(ts.body[i], ts.f, tx + pad, ty + 22, ts.lh, tz + 0.01f, 1, 0, true);   // tipBodyFont: no border, a shadow
        }
    }
    bool barOver() const { return viewPile != 0; }               // viewerTop draws the bar over an inspected card

    // TopPanel, in the game's order and colours: name (white) and title (light grey), heart + HP (salmon), gold bag + gold
    // (gold; red / green while it counts down / up), floor icon + floor (cream). The top screen is for status; the
    // potion slots and the deck (things you tap or own) are on the touch screen, and the map / settings buttons wait for
    // the run layer. Sized to read on the top screen rather than at the game's 400/1920 (its 26 px info font would be
    // 5 px). Layout: everything sits on the band's centre line (y 11 of its 22 px), icons in the game's untrimmed 22 px
    // boxes, numbers centred on their digits' ink, name and title on one baseline; 6 px margins, 14 px between groups,
    // each number 2 px past its icon's visible edge. If a long name leaves no room, the title gives way, then the name
    // is cut.
    float barFree0 = 250, barFree1 = 350;   // the bar between the floor number and the turn / timer (last drawn)
    static constexpr float kBarMain = 0.54f; bool barMain = false;   // the frame's own draw (it ticks): over the effects (to 0.84), under the banners (0.88) and the screens
    float barZ = 0;   // drawn again over a view (deck, map) so it stays on top, as the game's top panel does
    void drawTopPanel() {
        PROF("panel");
        stereo::Plane sp = stereo::flat();
        char hp[16], gold[12], fl[8];
        draw(g_sheet, spr::ui_bar, 0, 0, 0.3f + barZ);
        relicRowTop(); blightRowTop();
        const float yc = 11, z = 0.32f + barZ, kIcon = 22, kGap = 14, kMargin = 6;
        auto icon = [&](int spr, float x) { draw(g_sheet, spr, x, yc - kIcon / 2, 0.31f + barZ); };
        auto num = [&](const char* t, float x, u32 col) {   // topPanelInfoFont: DARK_GRAY border, shadow 2 px at 0.33
            setOutlineColor(C(64, 64, 64)); ui::setShadow(1, 0.33f);
            drawText(F_BOLD, t, x, yc - inkMid(F_BOLD), z, col);
            setOutlineColor(0); ui::setShadow(0, 0); };
        // updateGold: steps of 10 / 3 / 1 a frame toward the real amount
        if (displayGold < 0) displayGold = c->player.gold;
        int dg = c->player.gold - displayGold, step = std::abs(dg) > 99 ? 10 : std::abs(dg) > 9 ? 3 : 1;
        if (dg && barMain) displayGold += dg > 0 ? step : -step;
        std::snprintf(hp, sizeof hp, "%d/%d", c->player.currentHealth, c->player.maxHealth);
        std::snprintf(gold, sizeof gold, "%d", displayGold);
        std::snprintf(fl, sizeof fl, "%d", firstRoomChosen || actNum() > 1 ? floorNum() : roomless ? 0 : fight);   // floorNum
        // a number starts 2 px past its icon's visible edge (the art's own padding differs: heart 51, bag 56, floor 52 of 64)
        const float kHpX = 19, kGoldX = 21, kFloorX = 20;
        const std::string ascS = std::to_string(run.asc); const float ascW = run.asc > 0 ? kGap + kFloorX + textWidth(F_BOLD, ascS.c_str()) : 0;
        float stats = (kHpX + textWidth(F_BOLD, hp)) + kGap + (kGoldX + textWidth(F_BOLD, gold)) + kGap + (kFloorX + textWidth(F_BOLD, fl)) + ascW;
        // right end: the turn and the relic bar (the Ironclad's Burning Blood), right-aligned
        char turnS[32]; std::snprintf(turnS, sizeof turnS, tr("Turn %d"), std::max(1, c->turn));
        float right = textWidth(F_SMALL, turnS);
        // On the map the right end is the run timer instead (TopPanel: TIMER_ICON, then CharStat.formatHMSM(playtime)
        // in GOLD_COLOR, shown while AbstractDungeon.screen is MAP)
        const bool timer = viewPile == 4 && run.active;
        char timeS[16];
        { long d = (long)run.playtime; int sec = (int)(d % 60), mn = (int)(d / 60 % 60), h = (int)run.playtime / 3600;
          if (h > 0) std::snprintf(timeS, sizeof timeS, "%02d:%02d:%02d", h, mn, sec); else std::snprintf(timeS, sizeof timeS, "%02d:%02d", mn, sec); }
        if (timer) right = kIcon + 2 + textWidth(F_BOLD, timeS);
        const float keysW = run.active && (run.finalAct || run.endless) ? kIcon + 2 : 0;   // the key slots, left of the name (TopPanel: 46, the name moved to 88)
        float room = 400 - 2 * kMargin - keysW - stats - kGap - right - kGap;   // for name + title
        char name[24]; std::snprintf(name, sizeof name, "%s", g_playerName);
        const char* title = mintyName(run.cls, spr::kPlayerText[1 + (int)run.cls], true);        // getTitle: AbstractPlayer TEXT[1 + class]
        bool showTitle = textWidth(F_BOLD, name) + 4 + textWidth(F_SMALL, title) <= room;
        while (!showTitle && name[0] && textWidth(F_BOLD, name) > room) name[std::strlen(name) - 1] = 0;
        if (run.endless) icon(spr::ui_endless, kMargin - 2);                // TopPanel.renderName: ENDLESS_ICON
        else if (keysW > 0) drawKeys(kMargin - 2, yc, 0.31f + barZ);
        float x = kMargin + keysW;
        float nameTop = std::floor(yc - inkMid(F_BOLD, 'H') + 0.5f);
        ui::setShadow(1, 0.25f);                                       // panelNameFont / tipBodyFont: no border, a shadow
        drawText(F_BOLD, name, x, nameTop, z, C(255, 255, 255), 0, false);
        x += textWidth(F_BOLD, name);
        if (showTitle) {                                               // Color.LIGHT_GRAY, on the name's baseline
            drawText(F_SMALL, title, x + 4, nameTop + inkBottom(F_BOLD) - inkBottom(F_SMALL), z, C(191, 191, 191), 0, false);
            x += 4 + textWidth(F_SMALL, title);
        }
        ui::setShadow(0, 0);
        x += kGap;
        icon(spr::ui_heart, x); drawHeartFx(x + kIcon / 2, yc, 0.312f + barZ); num(hp, x + kHpX, C(250, 128, 114));                         // Color.SALMON
        x += kHpX + textWidth(F_BOLD, hp) + kGap;
        icon(spr::ui_gold, x); num(gold, x + kGoldX, dg < 0 ? kRed : dg > 0 ? kGreen : kGold);
        x += kGoldX + textWidth(F_BOLD, gold) + kGap;
        icon(spr::ui_floor, x); num(fl, x + kFloorX, kCream);
        if (run.asc > 0) {                                             // TP_ASCENSION: RED_TEXT_COLOR, gold at 20
            x += kFloorX + textWidth(F_BOLD, fl) + kGap;
            icon(spr::ui_ascension, x); num(ascS.c_str(), x + kFloorX, run.asc == 20 ? kGold : kRed);
        }
        barFree0 = x + kFloorX + textWidth(F_BOLD, run.asc > 0 ? ascS.c_str() : fl) + kGap;            // the free stretch: "Game Saved" goes at its right end
        const bool turn = !timer && rwMode != RW_LIST && !roomless;
        barFree1 = 400 - kMargin - (timer || turn ? right + kGap : 0);
        if (g_rules.mods && run.active)                                // renderDailyMods: as many icons as the bar has room for
            for (int i = 0; i < MOD_ENDLESS && barFree0 + 18 <= barFree1; i++) if (modOn((Mod)i)) {
                C2D_Image im = extraImg({false, i}, 0); C2D_DrawImageAt(im, barFree0, yc - im.subtex->height / 2.0f, 0.31f + barZ, nullptr, 1, 1); barFree0 += 20;
            }
        if (timer) {
            float tx = 400 - kMargin - textWidth(F_BOLD, timeS);
            draw(g_ghost, spr::ghost::timer, tx - kIcon - 2, yc - kIcon / 2, 0.31f + barZ);
            num(timeS, tx, kGold);
        } else if (turn) {
            ui::setShadow(1, 0.25f); drawText(F_SMALL, turnS, 400 - kMargin, yc - inkMid(F_SMALL), z, C(191, 191, 191), 2, false); ui::setShadow(0, 0); }
        // TopPanel.render (displayVersion): the seed, right-aligned at the bar's lower edge in QUARTER_TRANSPARENT_WHITE;
        // the 3DS's bar has no room under its numbers, so it sits just below the bar, over the room
        if (run.active) {
            const std::string sd = sts::seedToString((int64_t)run.seed);
            const float rowEnd = kRowX + ((int)run.relics.size() - 1) * rowStep() + 12;   // a long relic row takes its place
            if (rowEnd < 400 - kMargin - textWidth(F_TINY, sd.c_str())) drawText(F_TINY, sd.c_str(), 400 - kMargin, 24, z, C(255, 255, 255, 64), 2, false);
        }
    }
    bool victoryHealed = false;

    // Effects above creatures, with the game's curves (positions from the hitbox centre / top, 1920 px -> top screen).
    // ---- Creature motions (AbstractCreature.update*Animation), in game px at 60 Hz ----
    static constexpr int kStagger = 100, kFastShake = 101;   // UI-only motions: stagger, useFastShakeAnimation
    void startMotion(const Creature* cr, int m, float shakeDur) {
        Anim& a = animOf(cr);
        switch ((Motion)m) {
        // useSlowAttackAnimation 1.0 s (an exp10In wind-up to 90, then fade back); useFastAttackAnimation 0.4 s, which
        // never reaches the wind-up branch (timer > 0.5): an instant lunge to fade(0.8) of 90 that eases home
        case Motion::SlowAttack: a.animX = 0; a.animY = 0; a.animT = 1.0f; a.motion = m; break;
        case Motion::FastAttack: a.animX = 0; a.animY = 0; a.animT = 0.4f; a.motion = m; break;
        case Motion::Hop:  a.animX = 0; a.animY = 0; a.vY = 300; a.animT = 0.7f; a.motion = m; break;
        case Motion::Jump: a.animX = 0; a.animY = 0; a.vY = 500; a.animT = 0.7f; a.motion = m; break;
        case Motion::Shake: if (a.animY == 0) { a.animX = 0; a.animT = shakeDur; a.motion = m; } break;
        }
    }
    void updateMotion(const Creature* cr, Anim& a) {
        const float dt = 1.0f / 60;
        float target = cr == &c->player ? 90.0f : -90.0f;
        if (a.tintT > 0) a.tintT = std::max(0.0f, a.tintT - dt / 0.6f);
        if (a.motion < 0) return;
        switch (a.motion) {
        case (int)Motion::SlowAttack: case (int)Motion::FastAttack:
            a.animT -= dt;
            if (a.animT > 0.5f) a.animX = target * (a.motion == (int)Motion::SlowAttack ? ease::exp10In((1 - a.animT) * 2) : ease::exp5In((1 - a.animT) * 2));
            else if (a.animT < 0) { a.animT = 0; a.animX = 0; a.motion = -1; }
            else a.animX = target * ease::fade(a.animT * 2);
            break;
        case (int)Motion::Hop: case (int)Motion::Jump:
            a.vY -= 17; a.animY += a.vY * dt;
            if (a.animY < 0) { a.animY = 0; a.animT = 0; a.motion = -1; }
            break;
        case (int)Motion::Shake:
            a.animT -= dt;
            if (a.animT < 0) { a.animT = 0; a.animX = 0; a.motion = -1; }
            else if (a.shakeToggle) { a.animX += 150 * dt; if (a.animX > 8) a.shakeToggle = false; }
            else { a.animX -= 150 * dt; if (a.animX < -8) a.shakeToggle = true; }
            break;
        case kFastShake:                                // as SHAKE, turning at half the threshold
            a.animT -= dt;
            if (a.animT < 0) { a.animT = 0; a.animX = 0; a.motion = -1; }
            else if (a.shakeToggle) { a.animX += 150 * dt; if (a.animX > 4) a.shakeToggle = false; }
            else { a.animX -= 150 * dt; if (a.animX < -4) a.shakeToggle = true; }
            break;
        case kStagger: {
            a.animT -= dt;
            float sp = cr == &c->player ? -20.0f : 20.0f;   // knocked back, away from the attacker
            float u = 1 - a.animT / 0.3f;
            a.animX = sp * (1 - (u < 0.5f ? 2 * u * u : 1 - 2 * (1 - u) * (1 - u)));   // Interpolation.pow2
            if (a.animT < 0) { a.animT = 0; a.animX = 0; a.motion = -1; }
            break; }
        }
    }
    // ---- Attack flashes and the monsters' VFX (top screen) ----
    struct Mvfx {
        int kind;                    // 0 flash, 1 bite, 2 laser, 3 border flash, 4 blur wave, 5 web line, 6 web particle, 7 entangle, 8 smoke, 9 ember,
                                     // 13 weighty impact, 14 intense zoom cone, 15 cleave, 16 upgrade shine spark (10-12: impact lines, curls)
        int spr; float t, dur;       // time left, starting duration (s)
        float x, y, x2, y2;          // position; the laser's far end / the entangle's destination
        float rot, sc, sc2, vx, vy, av, stall;
        float r, g, b;
        float trail[8][2]; int trailN;   // DamageImpactCurvyEffect: its last positions, drawn as a fading trail
        float zz = 0;                    // a depth of its own (the shared card effects: over or under a room's card)
        bool late = false;               // drawn after the room (drawLateFx): over the cards the rooms draw
        bool behind = false;             // renderBehind: under the creatures (drawMvfxBehind)
        bool chaos = false;              // BlurWaveChaoticEffect (drawn with more jitter) rather than BlurWaveAdditiveEffect
    };
    std::vector<Mvfx> mvfx;
    // GlowyFireEyesEffect / StaffFireEffect / TorchHeadFireEffect: a GHOST_ORB at (x, y) game px from the skeleton
    // (screen here), drifting (vx, vy game px/s), CHARTREUSE, additive; alpha = time left x aK
    void ghostFire(float x, float y, float vx, float vy, float sc, float sx, float dur, float aK, bool behind) {
        Mvfx q{}; q.kind = 20; q.t = q.dur = dur; q.x = x; q.y = y; q.vx = vx * kGame; q.vy = -vy * kGame;
        q.sc = sc; q.sc2 = sx; q.av = aK; q.rot = (std::rand() & 1) ? -1 : 1; q.behind = behind;
        q.spr = (std::rand() & 1) ? spr::ghost::orb1 : spr::ghost::orb2; q.r = 0.5f; q.g = 1; q.b = 0;
        mvfx.push_back(q);
    }
    // TheCollector.update / TorchHead.update: the fire, from bones' local positions (findBone(..).getX(), as the game
    // reads them) plus the skeleton's spot, every 0.07 s (the Collector) or 0.04 s (a Torch Head) while not dying
    void bossFires(float dt) {
        if (!c || !c->inCombat) return;
        for (auto& mp : c->monsters) {
            Monster* m = mp.get();
            if (m->id == "AwakenedOne") { awakenedParticles(m, dt); continue; }
            const bool col = m->id == "TheCollector", torch = m->id == "TorchHead", nem = m->id == "Nemesis";
            if ((!col && !torch && !nem) || m->isDying || m->isDeadOrEscaped()) continue;
            Anim& a = animOf(m);
            if (!a.sk) continue;
            if ((a.fireT -= dt) >= 0) continue;
            a.fireT = col ? 0.07f : torch ? 0.04f : 0.05f;
            const float ks = kSpineScale * a.k, X = creatureX(m), Y = creatureFloor(m);
            if (nem) {   // Nemesis.update: a NemesisFireParticle at each eye bone's world spot every 0.05 s
                for (const char* nm : {"eye0", "eye1", "eye2"}) {
                    int b = a.sk->data.findBone(nm); if (b < 0) continue;
                    GPart p{}; p.kind = 7; p.spr = torchFire(); p.dur = p.life = frand(0.5f, 1);
                    p.x = (X + a.sk->bones[b].worldX * ks) / kGame; p.y = (240 - (Y - a.sk->bones[b].worldY * ks)) / kGame;
                    p.scale = frand(0.25f, 0.5f); float v = frand(1, 10); p.vy = v * v; p.rot = frand(-20, 20);
                    p.r = 26; p.g = 51; p.b = 26;   // (0.1, 0.2, 0.1)
                    gparts.push_back(p);
                }
                continue;
            }
            auto bone = [&](const char* nm, float dx, float dy, float& x, float& y) {
                int b = a.sk->data.findBone(nm); if (b < 0) return false;
                x = X + a.sk->bones[b].x * ks + dx * kGame; y = Y - a.sk->bones[b].y * ks - dy * kGame; return true;
            };
            float x, y;
            if (col) {
                if (bone("lefteyefireslot", 0, 140, x, y)) ghostFire(x, y, frand(-10, 10), frand(30, 90), 0.45f, 1, 1, 0.5f, false);
                if (bone("righteyefireslot", 0, 140, x, y)) ghostFire(x, y, frand(-10, 10), frand(30, 90), 0.45f, 1, 1, 0.5f, false);
                if (bone("fireslot", -120, 390, x, y)) ghostFire(x, y, frand(-50, 50), frand(20, 140), frand(1.1f, 1.2f), -1, 0.7f, 0.75f, true);
            } else if (bone("fireslot", 10, 110, x, y)) {
                ghostFire(x + frand(-5, 5) * kGame, y + frand(-5, 5) * kGame, frand(-30, 30), frand(20, 100), frand(0.8f, 0.9f), 1.2f, 0.7f, 0.5f, std::rand() & 1);
            }
        }
    }
    // AwakenedOne.update: once reborn (animateParticles) and not dying, every 0.1 s an AwakenedEyeParticle at the Eye
    // bone and an AwakenedWingParticle off the Hips; the wings age on while it dies
    void awakenedParticles(Monster* m, float dt) {
        Anim& a = animOf(m);
        for (size_t i = 0; i < a.wings.size();) {
            Anim::Wing& w = a.wings[i];
            if ((w.dur -= dt) < 0) { a.wings.erase(a.wings.begin() + i); continue; }
            if (w.dur > 1) w.scale = w.tScale + (0.01f - w.tScale) * ease::gdxBounceIn(w.dur - 1);
            if (w.dur < 0.2f) w.a = 0.5f * ease::fade(w.dur * 5);
            i++;
        }
        const auto* ao = static_cast<const AwakenedOne*>(m);
        if (!a.sk || m->isDying || m->isDeadOrEscaped() || ao->form1 || m->halfDead) return;
        if ((a.fireT -= dt) >= 0) return;
        a.fireT = 0.1f;
        const float ks = kSpineScale * a.k, X = creatureX(m), Y = creatureFloor(m);
        if (int b = a.sk->data.findBone("Eye"); b >= 0) {
            GPart p{}; p.kind = 8; p.gs = true; p.spr = spr::ghost::shine2; p.dur = p.life = frand(0.5f, 1);
            p.x = (X + a.sk->bones[b].worldX * ks) / kGame; p.y = (240 - (Y - a.sk->bones[b].worldY * ks)) / kGame;
            p.scale = frand(0.5f, 1);
            p.r = (u8)(255 * frand(0.2f, 0.4f)); p.g = (u8)(255 * frand(0.8f, 1)); p.b = (u8)(255 * frand(0.8f, 1));
            gparts.push_back(p);
        }
        Anim::Wing w{};
        w.dur = 2; w.scale = 0.01f; w.rot = frand(25, 85); w.behind = frand(0, 1) < 0.2f;
        w.b = frand(0.3f, 0.35f); w.a = frand(0.5f, 0.9f);
        switch (std::rand() % 3) {
        case 0: w.x = frand(-340, -170); w.y = frand(-20, 20); w.tScale = frand(0.4f, 0.5f); break;
        case 1: w.x = frand(-220, -20); w.y = frand(-40, -10); w.tScale = frand(0.4f, 0.5f); break;
        default: w.x = frand(-270, -60); w.y = frand(-30, 0); w.tScale = frand(0.4f, 0.7f); break;
        }
        w.x += 155; w.y += 30;
        a.wings.push_back(w);
    }
    // AwakenedWingParticle.render at the Hips bone: THICK_3D_LINE_2 turned about a point 8% in from its left end, an
    // additive cyan copy a little longer, the line in its own grey-blue, and a faint black one 40 degrees off
    void drawWings(const Anim& a, float X, float Y, float ks, bool behind) {
        if (a.wings.empty() || !a.sk) return;
        const int b = a.sk->data.findBone("Hips"); if (b < 0) return;
        const float bx = X + a.sk->bones[b].worldX * ks, by = Y - a.sk->bones[b].worldY * ks;
        const C2D_Image im = img(g_ghost, spr::ghost::spike2);
        const float w = im.subtex->width, d2r = 3.14159265f / 180;   // packed at the top screen's scale
        C2D_Flush(); C2D_SetTintMode(C2D_TintMult);
        for (const Anim::Wing& wg : a.wings) {
            if (wg.behind != behind) continue;
            const float derp = frand(3, 5), px = bx + wg.x * kGame - 0.42f * w, py = by - wg.y * kGame;
            auto one = [&](float sx, float sy, float deg, u32 col) {
                const float th = deg * d2r, d = 0.42f * w * sx;
                C2D_ImageTint t; C2D_PlainImageTint(&t, col, 1);
                C2D_DrawImageAtRotated(im, px + std::cos(th) * d, py - std::sin(th) * d, creatureZ, -th, &t, sx, sy);
            };
            auto cl = [](float v) { return std::max(0.0f, std::min(1.0f, v)); };
            additive(true);
            one(wg.scale * frand(1.1f, 1.25f), wg.scale, wg.rot + derp, C2D_Color32f(0.4f, 1, 1, cl(wg.a / 2)));
            additive(false);
            one(wg.scale, wg.scale, wg.rot + derp, C2D_Color32f(0.3f, 0.3f, wg.b, cl(wg.a)));
            one(wg.scale * 0.7f, wg.scale * 0.7f, wg.rot + derp - 40, C2D_Color32f(0, 0, 0, cl(wg.a / 5)));
        }
        C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
    }
    // ---- ScreenShake: the game resizes the viewport by x = cos(ms / 0.3 deg) * fade(0.1 -> intensity) for 0.3 s ----
    float shakeT = 0, shakeDur = 0, shakeI = 0, shakeInterval = 0.3f; int shakeFrame = 0; bool shakeVert = false;
    // ShakeIntensity LOW 20, MED 50, HIGH 100; ShakeDur SHORT 0.3 s, MED 0.5, LONG 1, XLONG 3
    void screenShake(float intensity, float dur = 0.3f, bool vertical = false) {
        if (!g_opt.shake) return;                    // ScreenShake.shake: Settings.SCREEN_SHAKE
        shakeT = shakeDur = dur; shakeI = intensity; shakeInterval = 0.3f; shakeVert = vertical;
    }
    void rumble(float dur) { if (!g_opt.shake) return; shakeT = shakeDur = dur; shakeI = 10; shakeInterval = 0.7f; shakeVert = false; }   // ScreenShake.rumble
    void mildRumble(float dur) { rumble(dur); shakeI = 3; }              // ScreenShake.mildRumble
    void tickShake() { shakeFrame++; if (shakeT > 0) shakeT = std::max(0.0f, shakeT - 1.0f / 60); }
    // Applies the shake to the top screen's view (FitViewport: a wider viewport shifts the scene right by half the
    // extra width; a narrower one shrinks it about the centre). The caller resets the view after the top screen.
    void applyShake() {
        C2D_ViewReset();
        if (shakeT <= 0) return;
        float tmp = ease::lerp(0.1f, shakeI, ease::fade(shakeT / shakeDur));
        float ms = shakeFrame * (1000.0f / 60);
        float x = std::cos(std::fmod(ms, 360.0f) / shakeInterval * 3.14159265f / 180) * tmp;   // game px
        if (shakeVert) { C2D_ViewTranslate(0, -std::fabs(x) / 2 * kGame); return; }   // taller viewport: the scene centred higher
        if (x > 0) C2D_ViewTranslate(x / 2 * kGame, 0);
        else { float k = (1920 + x) / 1920; C2D_ViewTranslate(200, 120); C2D_ViewScale(k, k); C2D_ViewTranslate(-200, -120); }
    }
    // StrikeEffect / decrementBlock: 18 impact lines (red / orange on a hit, light grey / cyan on block) and, on a hit,
    // 5 goldenrod curls, at the hitbox centre
    void impactBurst(const Creature* who, bool block) { impactBurstAt(creatureX(who), hbCY(who), block); }
    void impactBurstAt(float x, float y, bool block) {
        for (int i = 0; i < 18; i++) {
            Mvfx m{}; m.kind = block ? 12 : 10; m.t = m.dur = 0.5f; m.x = x; m.y = y;
            m.spr = (std::rand() & 1) ? spr::vfx_strikeLine2 : spr::vfx_strikeLine3;
            float dx = frand(-1, 1), dy = frand(-1, 1), n = std::sqrt(dx * dx + dy * dy); if (n < 1e-3f) { dx = 1; dy = 0; n = 1; }
            m.vx = dx / n; m.vy = dy / n; m.rot = std::atan2(dy, dx) * 180 / 3.14159265f; m.sc = frand(20, 40);   // speed, game px/frame
            bool alt = std::rand() & 1;
            if (block) { m.r = alt ? 0.75f : 0; m.g = alt ? 0.75f : 1; m.b = alt ? 0.75f : 1; }
            else { m.r = 1; m.g = alt ? 0 : 0.647f; m.b = 0; }
            mvfx.push_back(m);
        }
        if (block) return;
        for (int i = 0; i < 5; i++) {
            Mvfx m{}; m.kind = 11; m.t = m.dur = frand(0.8f, 1.1f); m.x = x; m.y = y; m.spr = spr::vfx_strikeLine3;
            m.sc2 = frand(400, 900); m.vx = m.sc2; m.rot = frand(0, 360); m.av = frand(5, 30); m.stall = frand(-20, 20);   // wave intensity / speed
            m.r = 0.855f; m.g = 0.647f; m.b = 0.125f; mvfx.push_back(m);
        }
    }
    float hbCY(const Creature* cr) { return creatureFloor(cr) - animOf(cr).top / 2; }
    int blockSound = 0;   // FlashAtkImgEffect.blockSound: BLOCK_GAIN_1, 2, 3 in turn
    void attackFlash(const Creature* who, AttackEffect fx, bool mute = false) {
        if (!mute) switch (fx) {                     // FlashAtkImgEffect.playSound
        case AttackEffect::Shield: { static const char* k[] = {"BLOCK_GAIN_1", "BLOCK_GAIN_2", "BLOCK_GAIN_3"}; sfx::play(k[blockSound]); blockSound = (blockSound + 1) % 3; break; }
        case AttackEffect::SlashHeavy: sfx::play("ATTACK_HEAVY"); break;
        case AttackEffect::BluntLight: sfx::play("BLUNT_FAST"); break;
        case AttackEffect::BluntHeavy: sfx::play("BLUNT_HEAVY"); break;
        case AttackEffect::Fire: sfx::play("ATTACK_FIRE"); break;
        case AttackEffect::Poison: sfx::play("ATTACK_POISON"); break;
        case AttackEffect::None: break;
        default: sfx::play("ATTACK_FAST"); break;
        }
        int sp = -1; float rot = 0;
        switch (fx) {
        case AttackEffect::SlashDiagonal: sp = spr::atk_slash_light; break;
        case AttackEffect::SlashHeavy: sp = spr::atk_slash_heavy; break;
        case AttackEffect::SlashHorizontal: sp = spr::atk_slash_horizontal; break;
        case AttackEffect::SlashVertical: sp = spr::atk_slash_vertical; break;
        case AttackEffect::BluntLight: sp = spr::atk_blunt_light; break;
        case AttackEffect::BluntHeavy: sp = spr::atk_blunt_heavy; rot = frand(0, 360); break;
        case AttackEffect::Fire: sp = spr::atk_fire; break;
        case AttackEffect::Poison: sp = spr::atk_poison; break;
        case AttackEffect::Shield: sp = spr::atk_shield; break;
        case AttackEffect::None: break;
        default: sp = spr::atk_slash_light; break;
        }
        Anim& a = animOf(who);
        if (fx == AttackEffect::Fire) { a.tintT = 1; a.tintC[0] = 1; a.tintC[1] = 0; a.tintC[2] = 0; }                // Color.RED
        if (fx == AttackEffect::Poison) { a.tintT = 1; a.tintC[0] = 0.5f; a.tintC[1] = 1; a.tintC[2] = 0; }          // CHARTREUSE
        if (sp < 0) return;
        Mvfx m{}; m.kind = 0; m.spr = sp; m.t = m.dur = 0.6f; m.x = creatureX(who); m.y = hbCY(who); m.rot = rot; m.r = m.g = m.b = 1;
        if (fx == AttackEffect::Shield) { m.y2 = m.y; m.vy = 1; }   // SHIELD drops 80 px onto the target
        mvfx.push_back(m);
    }
    // ---- Hexaghost's look: it has no skeleton. HexaghostBody (three plasma layers turning at rotationSpeed, /2, /3,
    // which eases to 30 and to 120 once its orbs are lit, and a shadow), its img (core.png) and six HexaghostOrbs,
    // which draw nothing themselves: lit, each throws a GhostlyFireEffect every 0.06 s (chartreuse, rising, shrinking);
    // put out, a GhostlyWeakFireEffect (sky, smaller); hidden until first lit and again when it dies. Positions in the
    // game's px, y up (gx / gy), from the monster's drawX / drawY (its feet).
    struct GPart { int kind, spr; bool gs;   // gs: spr is on the ghost sheet (the flames)
                    float x, y, vx, vy, scale, dur, life, rot, floor, bright, delay, vy2, vs; u8 r, g, b; bool flip; };
    // kind 0 GhostlyFire, 1 GhostlyWeakFire, 2 FireBurstParticle, 3 GiantFire, 4 FlameParticle, 5 LightFlareParticle
    // (vx: speed, vy: speedStart, vy2: speedTarget, vs: waveSpeed, bright: waveIntensity), 6 ExhaustEmber (floor: target scale, vs: spin)
    struct GhostView { const Creature* who = nullptr; float rot = 1, target = 30, a1 = 0, a2 = 0, a3 = 0, bobT = 0, bobY = 0;
                   float ox[6], oy[6], oBobT[6], oBobY[6], oTimer[6], oPart[6], oA[6]; bool lit[6]; int8_t prev[6]; };
    struct Fireball { float x0, y0, x1, y1, t, timer; float x = 0, y = 0; };
    GhostView ghost; std::vector<GPart> gparts; std::vector<Fireball> fireballs; float screenFireT = 0, screenFireTimer = 0;
    static int torchFire() { return spr::vfx_fire1 + std::rand() % 3; }
    GPart fireBurst(float x, float y) {                // FireBurstParticleEffect
        GPart p{}; p.kind = 2; p.spr = torchFire(); p.dur = p.life = frand(0.5f, 1); p.x = x; p.y = y;
        p.r = (u8)(255 * frand(0.1f, 0.3f)); p.g = (u8)(255 * frand(0.8f, 1)); p.b = (u8)(255 * frand(0.1f, 0.3f));
        p.rot = frand(-10, 10); p.scale = frand(2, 4); p.vx = frand(-900, 900); p.vy = frand(0, 500); p.floor = frand(100, 250);
        return p;
    }
    GPart flameParticle(float x, float y) {            // FlameParticleEffect
        GPart p{}; p.kind = 4; p.gs = true; p.spr = spr::ghost::flame4 + std::rand() % 3; p.flip = std::rand() & 1; p.delay = frand(0, 0.15f);
        p.dur = p.life = frand(0.6f, 1.5f);
        float r = frand(-13, 13) * frand(-13, 13); p.x = x + r; p.y = y + frand(-180, 0);
        p.vx = frand(-25, 25); r = frand(3, 30); p.vy = r * r / p.dur; p.vy2 = frand(-100, 100); p.vs = frand(-0.5f, 0.5f);
        float g = 1 - frand(0, 0.5f); p.r = 255; p.g = (u8)(255 * g); p.b = (u8)(255 * std::max(0.0f, std::min(1.0f, 1 - (g - frand(0, 0.5f)))));
        p.rot = frand(-10, 10); p.scale = frand(0.2f, 1.5f);
        return p;
    }
    GPart torchXL(float x, float y) {                  // TorchParticleXLEffect: env/fire1-3, rising, additive, fading
        GPart p{}; p.kind = 9; p.spr = torchFire(); p.dur = p.life = frand(0.5f, 1); p.x = x + frand(-3, 3); p.y = y;
        p.scale = frand(1, 3); float v = frand(1, 10); p.vy = v * v; p.rot = frand(-20, 20);
        p.r = (u8)(255 * frand(0.6f, 1)); p.g = (u8)(255 * frand(0.3f, 0.6f)); p.b = (u8)(255 * frand(0, 0.3f));
        return p;
    }
    GPart lightFlare(float x, float y) {               // LightFlareParticleEffect(x, y, Color.CHARTREUSE)
        GPart p{}; p.kind = 5; p.gs = true; p.spr = spr::ghost::blurDot; p.dur = p.life = frand(0.5f, 1.1f); p.x = x; p.y = y;
        p.vx = p.vy = frand(200, 300); p.vy2 = frand(0.1f, 0.5f); p.rot = frand(0, 360); p.bright = frand(5, 10); p.vs = frand(-20, 20);
        p.scale = frand(0.2f, 1); p.r = 127; p.g = 255; p.b = 0;
        return p;
    }
    GPart ember(float x, float y) {                    // ExhaustEmberEffect: CORAL / ORANGE / SCARLET dust
        static const u8 kC[3][3] = {{255, 127, 80}, {255, 165, 0}, {255, 36, 0}};
        GPart p{}; p.kind = 6; p.spr = spr::vfx_dust1 + std::rand() % 6; int k = std::rand() % 3; p.r = kC[k][0]; p.g = kC[k][1]; p.b = kC[k][2];
        float d = frand(0.6f, 1.4f); p.dur = p.life = d * d; p.floor = frand(0.4f, 0.8f);
        p.vx = frand(-150, 150); p.vy = frand(-100, 300); p.x = x + frand(-170, 170); p.y = y + frand(-220, 150); p.scale = 0.01f; p.vs = frand(-700, 700);
        return p;
    }
    void ghostIgnite(float x, float y) {               // GhostIgniteEffect: 25 FireBurstParticles and 25 light flares
        for (int i = 0; i < 25; i++) { gparts.push_back(fireBurst(x, y)); gparts.push_back(lightFlare(x, y)); }
    }
    const Hexaghost* findGhost() const {
        if (!c) return nullptr;
        for (auto& m : c->monsters) if (m->id == "Hexaghost") return static_cast<const Hexaghost*>(m.get());
        return nullptr;
    }
    void tickGhost() {
        const float dt = 1.0f / 60;
        auto fadeSnap = [&](float& v, float t) { if (v != t) { v += (t - v) * dt * 12; if (std::fabs(v - t) < 0.01f) v = t; } };
        if (const Hexaghost* h = findGhost()) {
            GhostView& g = ghost;
            if (g.who != h) {
                static const float kOrb[6][2] = {{-90, 380}, {90, 380}, {160, 250}, {90, 120}, {-90, 120}, {-160, 250}};
                g = GhostView{}; g.who = h; g.bobT = frand(0, 359);
                for (int i = 0; i < 6; i++) { g.ox[i] = kOrb[i][0] + frand(-10, 10); g.oy[i] = kOrb[i][1] + frand(-10, 10); g.oBobT[i] = frand(0, 359);
                                              g.oTimer[i] = i * 0.3f; g.oPart[i] = 0; g.oA[i] = 0; g.oBobY[i] = 0; g.lit[i] = false; g.prev[i] = 0; }
            }
            const float dx = creatureX(h) / kGame, dy = (240 - creatureFloor(h)) / kGame;
            for (int i = 0; i < 6; i++) if (h->orbs[i]) g.target = 120;            // changeState("Activate")
            g.a1 += g.rot * dt; g.a2 += g.rot / 2 * dt; g.a3 += g.rot / 3 * dt;
            fadeSnap(g.rot, g.target);
            g.bobY = std::sin(g.bobT) * 5; g.bobT += dt * (g.rot * dt);          // BobEffect(0.75), speed = rotationSpeed * dt
            const bool hidden = h->isDying || h->isDead;
            for (int i = 0; i < 6; i++) {
                const int st = hidden ? 0 : h->orbs[i];
                auto bob = [&] { g.oBobY[i] = std::sin(g.oBobT[i]) * 5; g.oBobT[i] += dt * 2; };   // BobEffect(2)
                const float x = g.ox[i] + dx, y = g.oy[i] + dy;
                if (st == 1) {
                    if (g.prev[i] != 1) g.lit[i] = false;                          // activate(): playedSfx = false
                    g.oTimer[i] -= dt;
                    if (g.oTimer[i] < 0) {
                        if (!g.lit[i]) { g.lit[i] = true; ghostIgnite(x, y); sfx::playVar(std::rand() & 1 ? "GHOST_ORB_IGNITE_1" : "GHOST_ORB_IGNITE_2", 0.3f); }
                        fadeSnap(g.oA[i], 1); bob(); bob();
                        if ((g.oPart[i] -= dt) < 0) {
                            GPart p{}; p.kind = 0; p.spr = torchFire(); p.x = x + g.oBobY[i] * 2 + frand(-2, 2); p.y = y + g.oBobY[i] * 2 + frand(-2, 2);
                            p.vx = frand(-10, 10); p.vy = frand(20, 150); p.dur = p.life = 1; p.scale = frand(5, 6); p.r = 127; p.g = 255; p.b = 0;
                            gparts.push_back(p); g.oPart[i] = 0.06f;
                        }
                    }
                } else if (st == 2) {
                    bob();
                    if ((g.oPart[i] -= dt) < 0) {
                        GPart p{}; p.kind = 1; p.spr = torchFire(); p.x = x + g.oBobY[i] * 2 + frand(-2, 2); p.y = y + g.oBobY[i] * 2 + frand(-2, 2);
                        p.vx = frand(-2, 2); p.vy = frand(0, 80); p.dur = p.life = 1; p.scale = frand(2, 3); p.r = 135; p.g = 206; p.b = 235;
                        gparts.push_back(p); g.oPart[i] = 0.06f;
                    }
                } else fadeSnap(g.oA[i], 0);
                g.prev[i] = (int8_t)st;
            }
        } else ghost.who = nullptr;
        for (size_t i = 0; i < fireballs.size();) {       // FireballEffect: eased across, a burst every 0.016 s, ignites at the end
            Fireball& f = fireballs[i];
            float k = ease::fade(f.t / 0.5f); f.x = ease::lerp(f.x1, f.x0, k); f.y = ease::lerp(f.y1, f.y0, k);
            if ((f.timer -= dt) < 0) { f.timer = 0.016f; gparts.push_back(lightFlare(f.x, f.y)); gparts.push_back(fireBurst(f.x, f.y)); }
            f.t -= dt;
            if (f.t < 0) {
                ghostIgnite(f.x, f.y);
                GPart p{}; p.kind = 1; p.spr = torchFire(); p.x = f.x; p.y = f.y; p.vx = frand(-2, 2); p.vy = frand(0, 80);
                p.dur = p.life = 1; p.scale = frand(2, 3); p.r = 135; p.g = 206; p.b = 235; gparts.push_back(p);
                fireballs.erase(fireballs.begin() + i);
            } else i++;
        }
        if (screenFireT > 0) {                             // GiantFireEffect x8 every 0.05 s
            screenFireT -= dt;
            if ((screenFireTimer -= dt) < 0) {
                screenFireTimer = 0.05f;
                for (int n = 0; n < 8; n++) {
                    GPart p{}; p.kind = 3; p.gs = true; p.spr = spr::ghost::flame4 + std::rand() % 3; p.flip = std::rand() & 1; p.delay = frand(0, 0.1f);
                    p.dur = p.life = 1.5f; p.x = frand(0, 1920); p.y = frand(-400, -200); p.vx = frand(-70, 70); p.vy = frand(500, 1700);
                    float gg = 1 - frand(0, 0.5f); p.r = 255; p.g = (u8)(255 * gg); p.b = (u8)(255 * std::max(0.0f, std::min(1.0f, 1 - (gg - frand(0, 0.2f)))));
                    p.rot = frand(-10, 10); p.scale = frand(0.5f, 7); p.bright = frand(0.2f, 0.6f);
                    gparts.push_back(p);
                }
            }
        }
        for (size_t i = 0; i < gparts.size();) {
            GPart& p = gparts[i];
            if (p.delay > 0) { p.delay -= dt; i++; continue; }
            switch (p.kind) {
            case 0: p.x += p.vx * dt; p.y += p.vy * dt; if (p.scale > 0.1f) p.scale -= dt / 4; break;
            case 1: p.x += p.vx * dt; p.y += p.vy * dt; break;
            case 2:                                         // as the game: the sideways speed times sinDeg(dt), so ~0
                p.vy += 180 / p.scale * dt; p.x += p.vx * dt * std::sin(dt * 3.14159265f / 180); p.y += p.vy * dt;
                if (p.scale > 0.3f) p.scale -= dt * 2;
                if (p.y < p.floor) { p.vy = -p.vy * 0.75f; p.y = p.floor + 0.1f; p.vx *= 1.1f; }
                break;
            case 3: p.x += p.vx * dt; p.y += p.vy * dt; p.scale *= frand(0.95f, 1.05f); break;
            case 4: p.x += p.vx * dt; p.y += p.vy * dt; p.vy += p.vy2 * dt; p.vy *= 59 * dt; p.scale += p.vs * dt; break;
            case 5: {
                const float r = p.rot * 3.14159265f / 180;
                p.x += std::cos(r) * p.vx * dt; p.y += std::sin(r) * p.vx * dt;
                p.vx = ease::lerp(p.vy, p.vy2, ease::pow2OutInverse(1 - p.life / p.dur));
                p.rot += std::cos(p.life * p.vs) * p.bright;
                break; }
            case 6: p.x += p.vx * dt; p.y += p.vy * dt; p.rot += p.vs * dt; p.scale = ease::lerp(0.01f, p.floor, ease::swing(1 - p.life / p.dur)); break;
            case 7: p.y += p.vy * dt; break;       // NemesisFireParticle
            case 9: p.y += p.vy * dt * 2; break;   // TorchParticleXLEffect
            }
            p.life -= dt;
            if (p.life < 0) gparts.erase(gparts.begin() + i); else i++;
        }
    }
    float creatureZ = 0.5f;   // the depth creatures draw at (the death screen lifts them over its black)
    void drawGhost(const Creature* cr, float cx, float floor, float alpha) {   // HexaghostBody.render, then its img
        const GhostView& g = ghost;
        if (g.who != cr) return;
        C2D_ImageTint t; C2D_AlphaImageTint(&t, alpha);
        const float r = -3.14159265f / 180, cy = floor - 256 * kGame;
        drawCentred(img(g_ghost, spr::ghost::plasma3), cx + 12 * kGame, cy - g.bobY * 2 * kGame, creatureZ, g.a3 * r, &t, 0.95f, 0.95f);
        drawCentred(img(g_ghost, spr::ghost::plasma2), cx + 6 * kGame, cy - g.bobY * kGame, creatureZ, g.a2 * r, &t, 1, 1);
        drawCentred(img(g_ghost, spr::ghost::plasma1), cx, cy - g.bobY * 0.5f * kGame, creatureZ, g.a1 * r, &t, 1, 1);
        drawCentred(img(g_ghost, spr::ghost::shadow), cx + 12 * kGame, cy - (g.bobY / 4 - 15) * kGame, creatureZ, 0, &t, 1, 1);
        drawCentred(img(g_ghost, spr::ghost::core), cx, cy, creatureZ, 0, &t, 1, 1);
    }
    void drawGhostParts() {
        PROF("gparts");
        LinearFx lfx;
        additive(true);
        for (auto& p : gparts) {
            if (p.delay > 0) continue;
            float a = 0, e = p.dur - p.life, sc = p.scale;
            switch (p.kind) {
            case 0: a = p.life / 2; sc *= frand(0.95f, 1.05f); break;
            case 1: a = p.life / 2; break;
            case 2: a = 1 - p.life < 0.1f ? ease::fade((1 - p.life) * 10) : ease::pow2Out(p.life); break;
            case 3: a = e < 0.75f ? p.bright * ease::fade(e / 0.75f) : p.life < 1 ? p.bright * ease::fade(p.life) : p.bright; break;
            case 4: a = 0.5f * ease::fade(p.life > p.dur / 2 ? e / (p.dur / 2) : p.life / (p.dur / 2)); break;
            case 9: a = ease::fade(std::max(0.0f, p.life / p.dur)); break;
            case 5: {                               // twice: a / 4 at 4x, then a at 1x
                a = p.life < 0.5f ? ease::fade(p.life * 2) : 1;
                C2D_ImageTint t4; C2D_PlainImageTint(&t4, C(p.r, p.g, p.b, (u8)(255 * std::max(0.0f, std::min(1.0f, a / 4)))), 1);
                drawCentred(img(g_ghost, p.spr), gx(p.x), gy(p.y), 0.6f, -p.rot * 3.14159265f / 180, &t4, sc * 4 * kGame, sc * 4 * kGame);
                break; }
            case 6: {                               // normal blend at a, then additive at a / 3
                a = p.life < 0.5f ? p.life * 2 : 1;
                C2D_ImageTint tn; C2D_PlainImageTint(&tn, C(p.r, p.g, p.b, (u8)(255 * std::max(0.0f, std::min(1.0f, a)))), 1);
                additive(false);
                drawCentred(img(g_sheet, p.spr), gx(p.x), gy(p.y), 0.6f, -p.rot * 3.14159265f / 180, &tn, sc * kGame, sc * kGame);
                additive(true);
                a /= 3; break; }
            case 8: {                               // AwakenedEyeParticle: additive, a long flat streak and a short tall one
                a = 0.5f * ease::fade(p.life / p.dur);
                C2D_ImageTint t8; C2D_PlainImageTint(&t8, C(p.r, p.g, p.b, (u8)(255 * std::max(0.0f, std::min(1.0f, a)))), 1);
                const C2D_Image si = img(g_ghost, spr::ghost::shine2);
                const float d2 = 3.14159265f / 180;
                drawCentred(si, gx(p.x), gy(p.y), 0.6f, -frand(-1, 1) * d2, &t8, sc * frand(6, 12), sc * frand(0.7f, 0.8f));
                drawCentred(si, gx(p.x), gy(p.y), 0.6f, -frand(-1, 1) * d2, &t8, sc * frand(0.2f, 0.5f), sc * frand(2, 3));
                continue; }
            case 7: {                               // NemesisFireParticle: normal blend, alpha fade(life / dur)
                a = ease::fade(p.life / p.dur);
                C2D_ImageTint tn; C2D_PlainImageTint(&tn, C(p.r, p.g, p.b, (u8)(255 * std::max(0.0f, std::min(1.0f, a)))), 1);
                additive(false);
                drawCentred(img(g_sheet, p.spr), gx(p.x), gy(p.y), 0.6f, -p.rot * 3.14159265f / 180, &tn, sc * kGame, sc * kGame);
                additive(true);
                continue; }
            }
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(p.r, p.g, p.b, (u8)(255 * std::max(0.0f, std::min(1.0f, a)))), 1);
            drawCentred(img(p.gs ? g_ghost : g_sheet, p.spr), gx(p.x), gy(p.y), 0.6f, -p.rot * 3.14159265f / 180, &t, sc * kGame * (p.flip ? -1 : 1), sc * kGame);
        }
        additive(false);
    }

    // ======== The Ironclad attacks' VFX (cards/red/*.use): the original effects' update rules in game coordinates
    // (1920 x 1080, y up, as gx / gy map them), drawn on the top screen. Art packed at the top screen's scale times f.
    struct CPart {
        int kind;   // 0 AnimatedSlash, 1 StarBounce, 2 ImpactSpark, 3 VerticalAuraParticle, 4 GenericSmoke, 5 Lightning,
                    // 6 VerticalImpact, 7 IronWaveParticle, 8 RedFireBurstParticle, 9 WindyParticle, 10 HemokinesisParticle,
                    // 11 FlyingDaggerEffect, 12 ThrowDaggerEffect / ThrowShivEffect, 13 PotionBounceEffect,
                    // 14 AdrenalineEffect, 15 SpotlightEffect, 16 PetalEffect, 17 FlyingOrbEffect, 18 WaterDropEffect,
                    // 19 WaterSplashParticleEffect
        float x = 0, y = 0, vx = 0, vy = 0, d = 0, d0 = 0, sc = 1, sc2 = 1, rot = 0, floor = 0, stall = 0;
        float sx = 0, sy = 0, tx = 0, ty = 0;           // AnimatedSlash's ends; Hemokinesis: target; Lightning / impact: pivot
        float r = 1, g = 1, b = 1, a = 0, r2 = 1, g2 = 1, b2 = 1;
        int spr = 0; bool behind = false, hook = false, cw = false, stop = false;
        float rate = 0, speed = 0, fin = 0.2f, fout = 0.8f;
        int up = 0; float timer = 0;                    // PetalEffect: its frame and frame timer
        std::vector<std::pair<float, float>> cps;       // Hemokinesis: its last positions (CatmullRomSpline control points)
    };
    struct CEmit { int kind; float x, y, tx, ty, t, timer = 0; int count = 0, up = 0; };   // 0 Violent, 1 IronWave, 2 Hemokinesis, 3 Whirlwind, 4 RedFireball, 5 DieDieDie, 6 GrandFinal,
                                                                                            // 7 FlameBarrier, 8 Offering
    std::vector<CPart> cparts; std::vector<CEmit> cemits; int vfxExtra = 0;
    std::string thoughtText;                     // the ThoughtBubble's text (think() keeps the pointer)
    float hbX(const Creature* cr) { return creatureX(cr) / kGame; }
    float hbY(const Creature* cr) { return (240 - hbCY(cr)) / kGame; }
    void cardSlash(float x, float y, float dX, float dY, float ang, float ts, float r1, float g1, float b1, float r2, float g2, float b2) {
        CPart p; p.kind = 0; p.x = x - dX / 2; p.y = y - dY / 2; p.sx = p.x; p.sy = p.y; p.tx = p.x + dX / 2; p.ty = p.y + dY / 2;
        p.r = r1; p.g = g1; p.b = b1; p.r2 = r2; p.g2 = g2; p.b2 = b2; p.d = p.d0 = 0.4f; p.sc2 = ts; p.sc = 0.01f; p.rot = ang;
        cparts.push_back(p);
    }
    // BorderFlashEffect(color, true): the screen's border, additive, 1 s
    void borderFlash(float r, float g, float b) { Mvfx m{}; m.kind = 3; m.t = m.dur = 1; m.r = r; m.g = g; m.b = b; mvfx.push_back(m); }
    // ---- the Watcher's stance, as drawn: AbstractStance.updateAnimation's two timers spawn its particles and aura
    Stance shownStance = Stance::Neutral; float stanceT1 = 0, stanceT2 = 0; bool auraSwitch = true, stanceLoop = false;
    void resetStance() { if (stanceLoop) sfx::stopLoop(); stanceLoop = false; shownStance = Stance::Neutral; }
    void tickStance(float dt) {
        if (stanceLoop && c && c->outcome() != Combat::Outcome::Ongoing) { sfx::stopLoop(); stanceLoop = false; }   // endBattle: stopIdleSfx
        if (!c || shownStance == Stance::Neutral) return;
        const Creature* pl = &c->player;
        const float X = hbX(pl), Y = hbY(pl), W = 240, H = 270;   // Watcher's hitbox (240 x 270)
        stanceT1 -= dt;
        if (stanceT1 < 0 && !g_opt.noFx) {
            CPart p;
            if (shownStance == Stance::Wrath) {              // WrathParticleEffect, every 0.05 s
                stanceT1 = 0.05f; p.kind = 24; p.d = p.d0 = frand(1.3f, 1.8f); p.sc = frand(0.6f, 1);
                p.r = frand(0.5f, 1); p.g = 0; p.b = frand(0, 0.2f);
                p.x = X + frand(-W / 2 - 30, W / 2 + 30); p.y = Y + frand(-H / 2 + 10, H / 2 - 10);
                p.behind = frand(0, 1) < 0.2f + (p.sc - 0.5f); p.rot = frand(-8, 8);
            } else if (shownStance == Stance::Calm) {        // CalmParticleEffect, every 0.04 s
                stanceT1 = 0.04f; p.kind = 25; p.d = p.d0 = frand(0.6f, 1); p.sc = frand(0.6f, 1.2f);
                p.r = frand(0.2f, 0.3f); p.g = frand(0.65f, 0.8f); p.b = 1;
                p.vx = frand(-300, -50); p.vy = frand(-200, -100);
                p.x = X + frand(100, 160); p.y = Y + frand(-50, 220); p.behind = frand(0, 1) < 0.2f + (p.sc - 0.5f);
            } else {                                         // DivinityParticleEffect, every 0.2 s
                stanceT1 = 0.2f; p.kind = 26; const float k = frand(1, 1.5f); p.sc = k; p.d = p.d0 = k + 0.8f;
                p.r = frand(0.8f, 1); p.g = frand(0.5f, 0.7f); p.b = frand(0.8f, 1);
                p.x = X + frand(-W / 2 - 50, W / 2 + 50); p.y = Y + frand(-H / 2 + 10, H / 2 - 20);
                p.behind = std::rand() & 1; p.rot = frand(6, 12); if (p.x > X) p.rot = -p.rot; p.vy = 12;
            }
            cparts.push_back(p);
        }
        stanceT2 -= dt;
        if (stanceT2 < 0) {                                  // StanceAuraEffect: Wrath every 0.3-0.4 s, the others 0.45-0.55
            stanceT2 = shownStance == Stance::Wrath ? frand(0.3f, 0.4f) : frand(0.45f, 0.55f);
            CPart p; p.kind = 23; p.d = p.d0 = 2; p.sc = frand(2.5f, 2.7f);
            if (shownStance == Stance::Wrath) { p.r = frand(0.6f, 0.7f); p.g = frand(0, 0.1f); p.b = frand(0.1f, 0.2f); }
            else if (shownStance == Stance::Calm) { p.r = frand(0.5f, 0.55f); p.g = frand(0.6f, 0.7f); p.b = 1; }
            else { p.r = frand(0.6f, 0.7f); p.g = frand(0, 0.1f); p.b = frand(0.6f, 0.7f); }
            p.x = X + frand(-W / 16, W / 16); p.y = Y + frand(-H / 16, H / 12);
            auraSwitch = !auraSwitch; p.behind = auraSwitch; p.rot = frand(0, 360);
            p.rate = auraSwitch ? frand(0, 40) : frand(-40, 0);
            cparts.push_back(p);
        }
    }
    // onEnterStance: its sound and loop, the border flash and StanceChangeParticleGenerator; the Watcher's eye
    void enterStance(Stance from, Stance to) {
        static const char* kEnter[4] = {nullptr, "STANCE_ENTER_WRATH", "STANCE_ENTER_CALM", "STANCE_ENTER_DIVINITY"};
        static const char* kLoop[4] = {nullptr, "STANCE_LOOP_WRATH", "STANCE_LOOP_CALM", "STANCE_LOOP_DIVINITY"};
        if (stanceLoop) { sfx::stopLoop(); stanceLoop = false; }   // onExitStance: stopIdleSfx
        shownStance = to; stanceT1 = stanceT2 = 0;
        const Creature* pl = &c->player;
        const float X = hbX(pl), Y = hbY(pl);
        (void)from;
        if (to != Stance::Neutral) { sfx::play(kEnter[(int)to]); sfx::loop(kLoop[(int)to]); stanceLoop = true; }
        if (to == Stance::Wrath) {
            borderFlash(1, 0.204f, 0.11f);                      // SCARLET
            for (int i = 0; i < 10; i++) {                      // WrathStanceChangeParticle
                CPart p; p.kind = 27; p.d = p.d0 = 1; p.r = 1; p.g = frand(0.1f, 0.3f); p.b = 0.1f;
                p.x = frand(-30, 30); p.y = 540 + frand(-150, 150); p.sc = frand(2.2f, 2.5f); p.stall = frand(0, 0.5f);
                p.rot = frand(89, 91); p.behind = frand(0, 1) < 0.9f; cparts.push_back(p);
            }
        } else if (to == Stance::Calm) borderFlash(0.53f, 0.81f, 0.92f);   // SKY
        else if (to == Stance::Divinity) borderFlash(1, 0.412f, 0.706f);     // PINK
        if (to != Stance::Calm && to != Stance::Wrath && (to == Stance::Divinity || to == Stance::Neutral)) {
            // DivinityStanceChangeParticle x 20: PINK for Divinity; WHITE otherwise (none of the stances calls it for Neutral)
            if (to == Stance::Divinity)
                for (int i = 0; i < 20; i++) {
                    CPart p; p.kind = 28; p.d = p.d0 = 0.5f; p.r = 1; p.g = 0.412f; p.b = 0.706f; p.rot = frand(0, 360);
                    p.sx = X + frand(-10, 10); p.sy = Y + frand(-10, 10); p.speed = frand(800, 1200); p.sc2 = frand(4, 5);
                    p.stall = frand(0, 0.4f); p.behind = true; p.x = p.sx; p.y = p.sy; cparts.push_back(p);
                }
        }
        static const char* kEye[4] = {"None", "Wrath", "Calm", "Divinity"};   // Watcher.onStanceChange
        Anim& a = animOf(pl);
        if (a.eyeSt) a.eyeSt->setAnimation(kEye[(int)to], true);
    }
    void starBounce(float x, float y) {
        CPart p; p.kind = 1; p.d = p.d0 = frand(0.5f, 1); p.x = x; p.y = y; p.r = frand(0.8f, 1); p.g = frand(0.6f, 0.8f); p.b = frand(0, 0.6f);
        p.rot = frand(0, 360); p.sc = frand(0.5f, 2); p.vx = frand(-900, 900); p.vy = frand(500, 1000); p.floor = frand(100, 250);
        cparts.push_back(p);
    }
    void impactSpark(float x, float y) {
        CPart p; p.kind = 2; p.d = frand(0.5f, 1); p.x = x; p.y = y; p.rot = frand(0, 360); p.sc = frand(0.2f, 1);
        p.vx = frand(-1500, 1500); p.vy = frand(0, 1000); p.floor = frand(100, 250); cparts.push_back(p);
    }
    void genericSmoke(float x, float y) {
        CPart p; p.kind = 4; p.r = frand(0.4f, 0.6f); p.g = p.r - 0.05f; p.b = p.r - 0.1f;
        bool big = std::rand() & 1; p.spr = big ? spr::vfx_smoke_l : spr::vfx_smoke_s;
        p.d = p.d0 = big ? frand(0.9f, 1.2f) : frand(0.6f, 1.4f); p.sc2 = big ? frand(0.9f, 1.3f) : frand(0.7f, 1);
        p.x = x; p.y = y; p.sc = 0.01f; p.rot = frand(0, 360); p.rate = frand(-250, 250); p.vy = frand(1, 5); cparts.push_back(p);
    }
    void lightning(float x, float y) {   // LightningEffect at (x, y): its bottom centre; 15 ImpactSparks; LOW / MED shake
        CPart p; p.kind = 5; p.x = x; p.y = y; p.d = p.d0 = 0.5f; cparts.push_back(p);
        screenShake(20, 0.5f);
        for (int i = 0; i < 15; i++) impactSpark(x - 150 + frand(-20, 20) + 150, y + frand(-20, 20));   // (x - w / 2) + 150: about the centre
    }
    void damageLine(float x, float y) {   // DamageImpactLineEffect
        Mvfx m{}; m.kind = 10; m.t = m.dur = 0.5f; m.x = gx(x); m.y = gy(y);
        m.spr = (std::rand() & 1) ? spr::vfx_strikeLine2 : spr::vfx_strikeLine3;
        float dx = frand(-1, 1), dy = frand(-1, 1), n = std::sqrt(dx * dx + dy * dy); if (n < 1e-3f) { dx = 1; dy = 0; n = 1; }
        m.vx = dx / n; m.vy = dy / n; m.rot = std::atan2(dy, dx) * 180 / 3.14159265f; m.sc = frand(20, 40);
        bool alt = std::rand() & 1; m.r = 1; m.g = alt ? 0 : 0.647f; m.b = 0; mvfx.push_back(m);
    }
    void startCardVfx(const Creature* who, Vfx v, int extra) {
        const Creature* pl = &c->player;
        const float X = hbX(who), Y = hbY(who), PX = hbX(pl), PY = hbY(pl);
        const Anim& wa = animOf(who);
        const float H = wa.top / kGame, W = (wa.left + wa.right) / kGame;
        switch (v) {
        case Vfx::WeightyImpact: {   // (1, 1, 0.1) at the hitbox centre: the Slime Boss's effect, yellow
            Mvfx m{}; m.kind = 13; m.t = m.dur = 1; m.x = creatureX(who); m.y = hbCY(who); m.rot = frand(-1, 1); m.r = 1; m.g = 1; m.b = 0.1f; m.sc = 1;
            mvfx.push_back(m); break; }
        case Vfx::ViolentAttack: { CEmit e{}; e.kind = 0; e.x = X; e.y = Y; e.count = 5; e.up = extra; cemits.push_back(e); screenShake(50, 0.3f); break; }
        case Vfx::StarBounce: starBounce(X, Y); break;
        case Vfx::Clash:             // two AnimatedSlashEffects crossing (SCARLET / GOLD, SKY / CYAN) and 15 shine sparks
            sfx::play("ATTACK_WHIFF_1", 1, 1.4f); sfx::play("ATTACK_IRON_1", 1, 0.9f); sfx::play("ATTACK_IRON_3", 1, 0.9f);
            cardSlash(X, Y - 30, -500, -500, 135, 4, 1, 0.204f, 0.11f, 1, 0.843f, 0);
            cardSlash(X, Y - 30, 500, -500, 225, 4, 0.529f, 0.808f, 0.922f, 0, 1, 1);
            for (int i = 0; i < 15; i++) mvfx.push_back(shineSpark(X + frand(-40, 40), Y + frand(-40, 40)));
            break;
        case Vfx::BiteScarlet: {     // BiteEffect(hb.cX, hb.cY - 40, SCARLET)
            Mvfx m{}; m.kind = 1; m.t = m.dur = 1; m.x = gx(X); m.y = gy(Y - 40); m.r = 1; m.g = 0.204f; m.b = 0.11f; mvfx.push_back(m); break; }
        case Vfx::VerticalImpact: {  // at (hb.cX + w / 4, hb.cY - h / 4), SCARLET with GOLD, 0.6 s; 50 GenericSmokes 80 px below
            const float ix = X + W / 4, iy = Y - H / 4;
            CPart p; p.kind = 6; p.x = ix; p.y = iy - 683 * 0.01f; p.d = p.d0 = 0.6f; p.rot = frand(40, 50); p.r = 1; p.g = 0.204f; p.b = 0.11f;
            cparts.push_back(p);
            for (int i = 0; i < 50; i++) genericSmoke(ix + frand(-280, 250), iy - 80);
            break; }
        case Vfx::VerticalAura: {    // 20 VerticalAuraParticles, the colour +- 0.1 (FIREBRICK; Corruption's BLACK, PURPLE, CYAN), round the hitbox centre
            static const float kAura[4][3] = {{0.698f, 0.133f, 0.133f}, {0, 0, 0}, {0.627f, 0.125f, 0.941f}, {0, 1, 1}};
            const float* ac = kAura[extra >= 0 && extra < 4 ? extra : 0];
            for (int i = 0; i < 20; i++) {
                CPart p; p.kind = 3; p.r = std::max(0.0f, std::min(1.0f, ac[0] + frand(-0.1f, 0.1f)));
                p.g = std::max(0.0f, std::min(1.0f, ac[1] + frand(-0.1f, 0.1f))); p.b = std::max(0.0f, std::min(1.0f, ac[2] + frand(-0.1f, 0.1f)));
                p.x = X + frand(-200, 200); p.y = Y + frand(-200, 200); p.vy = frand(-300, 300); p.stall = frand(0, 0.2f);
                p.sc = frand(0.6f, 1.7f); p.behind = true; p.d = 1; cparts.push_back(p);
            }
            break; }
        case Vfx::Hemokinesis: { CEmit e{}; e.kind = 2; e.x = PX; e.y = PY; e.tx = X; e.ty = Y; e.t = 0.5f; e.timer = 0.12f; cemits.push_back(e); break; }
        case Vfx::Lightning: lightning(creatureX(who) / kGame, (240 - creatureFloor(who)) / kGame); break;   // (drawX, drawY)
        case Vfx::Reaper:
            sfx::play("ORB_LIGHTNING_EVOKE", 1, 1.9f); sfx::play("ORB_LIGHTNING_PASSIVE", 1, 0.7f);
            for (auto& mo : c->monsters) if (!mo->isDeadOrEscaped()) lightning(hbX(mo.get()), hbY(mo.get()));
            break;
        case Vfx::Whirlwind: { CEmit e{}; e.kind = 3; e.up = extra; cemits.push_back(e); break; }
        case Vfx::Claw:              // ClawEffect(hb.cX, hb.cY, CYAN, WHITE): three AnimatedSlashEffects, 35 apart on the diagonal
            for (int k = -1; k <= 1; k++) cardSlash(X + 35 * k, Y + 35 * k, 150, -150, -135, 4, 0, 1, 1, 1, 1, 1);
            break;
        case Vfx::Scrape: {          // ScrapeEffect: MAROON / SCARLET, four slashes down each side, a dagger sound
            sfx::play(std::rand() & 1 ? "ATTACK_DAGGER_5" : "ATTACK_DAGGER_6", 1, 1 + frand(-0.3f, 0));
            for (int side = -1; side <= 1; side += 2)
                for (float k : {1.5f, 0.5f, -0.5f, -1.5f})
                    cardSlash(X + side * 35 * k + side * 50, Y + 20 * k + 20, side * 150, -400, side * -155, 2, 0.69f, 0.188f, 0.376f, 1, 0.14f, 0);
            break; }
        case Vfx::RipAndTear: {      // RipAndTearEffect(RED, GOLD): three slashes, the diagonal flipping each time
            static bool flipped = false;
            sfx::play(std::rand() & 1 ? "ATTACK_DAGGER_5" : "ATTACK_DAGGER_6", 1, 1 + frand(-0.3f, 0));
            if (!flipped) for (int k = -1; k <= 1; k++) cardSlash(X + 45 * k, Y - 45 * k, -150, -150, 135 + frand(-10, 10), 2, 1, 0, 0, 1, 0.843f, 0);
            else {
                const float off[3][2] = {{-45, -45}, {0, 0}, {40, 40}};
                for (auto& o : off) cardSlash(X + o[0], Y + o[1], 150, -150, -135 + frand(-10, 10), 2, 1, 0, 0, 1, 0.843f, 0);
            }
            flipped = !flipped; break; }
        case Vfx::Blizzard: {        // BlizzardEffect: 5 + frost (50 at most) FallingIceEffects, a SKY border, a heavy shake
            const int n = std::min(50, 5 + std::max(0, extra));
            sfx::play("ORB_FROST_CHANNEL", 1, 1 - 0.25f - n / 200.0f);
            screenShake(100, 0.5f, true);
            { Mvfx f{}; f.kind = 3; f.t = f.dur = 2; f.r = 0.53f; f.g = 0.81f; f.b = 0.92f; mvfx.push_back(f); }
            for (int i = 0; i < n; i++) {
                CPart p; p.kind = 20; p.spr = spr::orbs::frostLeft + std::rand() % 3; p.stall = frand(0, 0.5f);
                p.x = frand(500, 1500); p.vx = frand(600, 900) - n * 5.0f;
                p.y = 1080 + frand(100, 300); p.vy = frand(2500, 4000) - n * 10.0f;
                p.sc = frand(1, 1.5f) + n * 0.04f; p.vx *= p.sc;
                p.r = 0.9f; p.g = 0.9f; p.b = 1; p.a = frand(0.9f, 1);
                p.rot = std::atan2(p.vy, p.vx) * 180 / 3.14159265f - 45 + n / 3.0f;   // derp.angle() - 45 + frost / 3
                p.behind = std::rand() & 1; p.floor = 340 + frand(-200, 50) + 48; p.up = n;   // its corner at floorY: the centre 48 up
                cparts.push_back(p);
            }
            break; }
        // ---- the Watcher's
        case Vfx::EmptyStance:       // EmptyStanceEffect: a SKY border, then 3 EmptyStanceParticles a frame for 10 frames
            borderFlash(0.53f, 0.81f, 0.92f);
            for (int i = 0; i < 30; i++) {
                CPart p; p.kind = 29; p.x = PX; p.y = PY; p.stall = (i / 3) / 60.0f; p.d = p.d0 = 0.6f; p.rate = frand(120, 150);
                p.rot = frand(0, 360); p.sc = frand(0.7f, 2.5f); p.r = frand(0.2f, 0.4f); p.g = frand(0.6f, 0.8f); p.b = 1;
                p.behind = frand(0, 1) < 0.8f; cparts.push_back(p);
            }
            break;
        case Vfx::SleevesSlash:      // AnimatedSlashEffect(cX, cY - 30, 500, +-200, 290 / 250, 3, VIOLET, PINK)
            cardSlash(X, Y - 30, 500, extra ? -200 : 200, extra ? 250 : 290, 3, 0.933f, 0.51f, 0.933f, 1, 0.412f, 0.706f); break;
        case Vfx::Miracle: {         // MiracleEffect: CRYSTAL_IMPACT shrinking in on the player, 0.7 s, its sound pitched up 0.5
            sfx::play(extra == 2 ? "BLOCK_GAIN_1" : extra ? "ATTACK_MAGIC_SLOW_1" : "HEAL_3", 1, 1.5f);
            CPart p; p.kind = 30; p.x = PX; p.y = PY; p.d = p.d0 = 0.7f; p.up = extra;
            if (extra == 2) { p.r = 0.498f; p.g = 1; p.b = 0; p.r2 = 0.196f; p.g2 = 0.804f; p.b2 = 0.196f; }   // CHARTREUSE, LIME
            else if (extra) { p.r = 0; p.g = 1; p.b = 1; p.r2 = 0.627f; p.g2 = 0.125f; p.b2 = 0.941f; }      // CYAN, PURPLE
            else { p.r = 0.937f; p.g = 0.784f; p.b = 0.318f; p.r2 = 1; p.g2 = 0.6f; p.b2 = 0.2f; }       // GOLD_COLOR, (1, 0.6, 0.2)
            cparts.push_back(p); break; }
        case Vfx::BorderFlashGoldenrod: borderFlash(0.855f, 0.647f, 0.125f); break;
        case Vfx::FlickCoin: {       // FlickCoinEffect: spinning from the player over to the target in 0.5 s, sparkling, 600 up
            sfx::play("ATTACK_WHIFF_2", 1, 1 + frand(0.7f, 0.8f));
            CPart p; p.kind = 36; p.sx = PX; p.sy = PY; p.tx = X; p.ty = Y - 100; p.x = PX; p.y = PY; p.d = p.d0 = 0.5f; p.r = 1; p.g = 1; p.b = 0;
            p.floor = p.sy > p.ty ? 600 : p.ty - p.sy + 600; p.cw = p.tx > p.sx; cparts.push_back(p); break; }
        case Vfx::LightBulb: {       // LightBulbEffect: the curiosity icon popping up over the head, 0.8 s
            CPart p; p.kind = 31; p.x = X; p.y = p.sy = Y + H / 2; p.d = p.d0 = 0.8f; cparts.push_back(p); break; }
        case Vfx::PressurePoint: {   // PressurePointEffect: a violet streak driving in from the upper left, 0.3 s
            CPart p; p.kind = 37; p.tx = X - 120; p.ty = Y + 80; p.x = p.tx - frand(450, 550); p.y = p.ty + frand(320, 380);
            p.d = p.d0 = 0.3f; p.sc2 = frand(0.05f, 0.2f); p.rot = 150; p.r = p.b = 0.933f; p.g = 0.51f; cparts.push_back(p); break; }
        case Vfx::ThirdEye: {        // ThirdEyeEffect: eight violet flames thrown out along the axes, 0.6 s
            static const float kV[8][2] = {{800, 0}, {-800, 0}, {0, 500}, {0, -500}, {600, 0}, {-600, 0}, {0, 400}, {0, -400}};
            for (auto& v2 : kV) {
                CPart p; p.kind = 34; p.spr = std::rand() % 3 ? spr::ghost::flame6 : spr::ghost::flame4; p.x = X; p.y = Y; p.vx = v2[0]; p.vy = v2[1];
                p.rot = std::atan2(p.vy, p.vx) * 180 / 3.14159265f - 90; p.sc = 3; p.d = p.d0 = 0.6f; p.r = p.b = 0.933f; p.g = 0.51f; p.behind = true; cparts.push_back(p);
            }
            break; }
        case Vfx::BorderFlash: case Vfx::BorderLong:   // BorderFlashEffect / BorderLongFlashEffect(extra: 0xRRGGBB)
            borderFlash(((extra >> 16) & 255) / 255.0f, ((extra >> 8) & 255) / 255.0f, (extra & 255) / 255.0f);
            if (v == Vfx::BorderLong) mvfx.back().t = mvfx.back().dur = 2;
            break;
        case Vfx::Devotion: { CEmit e{}; e.kind = 9; e.y = (240 - creatureFloor(pl)) / kGame; cemits.push_back(e); borderFlash(0.53f, 0.81f, 0.92f); mvfx.back().t = mvfx.back().dur = 2; break; }
        case Vfx::Fasting: {         // FastingEffect(hb.cX, hb.cY, CHARTREUSE): WHITE_RING turning, then closing in, 1 s
            CPart p; p.kind = 32; p.x = X; p.y = Y; p.d = p.d0 = 1; p.sc = 3; p.rot = frand(0, 360); p.r = 0.498f; p.g = 1; p.b = 0; cparts.push_back(p); break; }
        case Vfx::GiantEye: {        // GiantEyeEffect(hb.cX, hb.cY + 300, (1, 0.8, 1)): an eye opening at 3x, 1 s
            CPart p; p.kind = 33; p.x = X; p.y = Y + 300; p.d = p.d0 = 1; p.r = 1; p.g = 0.8f; p.b = 1; cparts.push_back(p); break; }
        case Vfx::WeightyImpactGold: {   // WeightyImpactEffect(hb.cX, hb.cY, GOLD)
            Mvfx m{}; m.kind = 13; m.t = m.dur = 1; m.x = creatureX(who); m.y = hbCY(who); m.rot = frand(-1, 1); m.r = 1; m.g = 1; m.b = 0; m.sc = 1;
            mvfx.push_back(m); break; }
        case Vfx::GiantText: { CPart p; p.kind = 38; p.x = X; p.y = Y + 100; p.d = p.d0 = 1; cparts.push_back(p); break; }   // "JUDGED"
        case Vfx::Sanctity: { CEmit e{}; e.kind = 10; e.x = X; e.y = Y; e.count = 10; cemits.push_back(e); break; }
        case Vfx::Wallop: for (int i = 0; i < std::min(50, extra); i++) starBounce(X, Y); break;       // WallopEffect: a star a point of damage
        case Vfx::ExpungeSlash: cardSlash(X, Y - 30, -500, -500, 135, 4, 0.933f, 0.51f, 0.933f, 1, 0, 1); break;   // VIOLET, MAGENTA
        case Vfx::OmegaFlash: {      // OmegaFlashEffect: the omega icon at 3x, fading over 0.5 s
            sfx::play("BLOCK_ATTACK", 1, 0.5f);
            CPart p; p.kind = 39; p.x = X; p.y = Y; p.d = p.d0 = 0.5f; cparts.push_back(p); break; }
        case Vfx::RainingGold: {     // RainingGoldEffect(gold * 2, true) round the player, SpotlightPlayerEffect
            CEmit e{}; e.kind = 11; e.count = extra; cemits.push_back(e);
            sfx::play("INTIMIDATE", 1, 0.4f);
            CPart p; p.kind = 41; p.d = p.d0 = 3; cparts.push_back(p); break; }
        case Vfx::RainbowCard: {     // RainbowCardEffect: CRYSTAL_IMPACT on the player, four colours, 1.5 s, HEAL_3 low
            sfx::play("HEAL_3", 1, 1.5f);
            CPart p; p.kind = 22; p.x = PX; p.y = PY; p.d = p.d0 = 1.5f; p.behind = true; cparts.push_back(p);
            break; }
        case Vfx::FlyingOrb: {       // FlyingOrbEffect (Reaper): from the monster to just left of the player, +-50 high, 1.3 s at most
            CPart p; p.kind = 17; p.x = X; p.y = Y; p.tx = PX - 12 - 100; p.ty = PY + frand(-50, 50); p.cw = std::rand() & 1;
            p.rot = (float)(std::rand() % 360); p.rate = frand(300, 350); p.speed = 100 * frand(0.2f, 1); p.d = 1.3f;
            p.r = 1; p.g = 0.15f; p.b = 0.2f; p.a = 0.4f; cparts.push_back(p); break; }
        case Vfx::IronWave: { CEmit e{}; e.kind = 1; e.x = PX + 120; e.y = PY - 20; e.tx = X; cemits.push_back(e); break; }
        case Vfx::DaggerSpray:       // DaggerSprayEffect(false): 12 FlyingDaggerEffects ahead of the player, fanned upward
            for (int i = 0; i < 12; i++) {
                CPart p; p.kind = 11; p.x = PX + frand(0, 450); p.y = PY - 100 + i * 18; p.rot = i * 4 - 20.0f;
                p.d = p.d0 = 0.5f; p.sc2 = frand(1.2f, 1.5f); p.sc = 0.25f; p.a = 0; cparts.push_back(p);
            }
            break;
        case Vfx::PotionBounce: {    // from the player (extra 0) or monster extra - 1, arcing 400 px over the higher end
            const Creature* from = extra > 0 && extra - 1 < (int)c->monsters.size() ? (const Creature*)c->monsters[extra - 1].get() : (const Creature*)pl;
            CPart p; p.kind = 13; p.sx = hbX(from); p.sy = hbY(from); p.tx = X; p.ty = Y; p.x = p.sx; p.y = p.sy;
            if (extra == 0) p.ty = 540;   // the card's first: (monster's x, the played card's y), the card at mid-screen
            p.floor = p.sy > p.ty ? 400 : p.ty - p.sy + 400; p.d = p.d0 = 0.6f; p.a = 0; p.r = 0.4f; p.g = 1; p.b = 0;
            p.rot = 0; p.cw = p.tx > p.sx; cparts.push_back(p); break; }
        case Vfx::ThrowDagger: {     // ThrowDaggerEffect(cX, cY): 320-360 px short of the target, pivoting near its tip
            CPart p; p.kind = 12; p.tx = X - frand(320, 360); p.y = Y + frand(-25, 25); p.rot = frand(-3, 3);
            p.d = p.d0 = 0.4f; p.sc = 1; p.a = 1; p.r = 0.5f; p.g = 1; p.b = 0; cparts.push_back(p); break; }   // CHARTREUSE
        case Vfx::Adrenaline: {      // AdrenalineEffect: a GLOW_SPARK_2 zig-zagging across mid-screen, the trail behind it
            static bool flipper = false;
            sfx::play("ATTACK_WHIFF_1", 1, 0.4f); sfx::play("ORB_LIGHTNING_CHANNEL", 1, 1.6f);
            { Mvfx f{}; f.kind = 3; f.t = f.dur = 1; f.r = 0; f.g = 0; f.b = 1; mvfx.push_back(f); }   // BorderFlashEffect(BLUE, additive)
            CPart p; p.kind = 14; p.x = flipper ? -100.0f : -50.0f; p.y = 540; flipper = !flipper;
            p.vx = 3000; p.vy = 0; p.d = p.d0 = 1.5f; p.sc = 3; p.a = 1; cparts.push_back(p); break; }
        case Vfx::DieDieDie: { CEmit e{}; e.kind = 5; e.t = 0.5f; cemits.push_back(e); break; }   // ThrowShivEffects for 0.5 s
        case Vfx::GrandFinale: {     // GrandFinalEffect: a SpotlightEffect, two PetalEffects every 0.1 s for 2 s
            CPart s; s.kind = 15; s.d = s.d0 = 3; s.a = 0; cparts.push_back(s);
            sfx::play("GHOST_ORB_IGNITE_1", 1, 0.4f);
            CEmit e{}; e.kind = 6; e.t = 2; cemits.push_back(e); break; }
        case Vfx::SearingBlow: {     // HIGH / SHORT vertical shake; a RedFireballEffect across the target
            screenShake(100, 0.3f, true);
            sfx::play("ATTACK_FIRE", 1, 1.3f); sfx::play("ATTACK_HEAVY", 1, 0.7f);
            float dst = 180 + extra * 3.0f;
            CEmit e{}; e.kind = 4; e.x = X - dst; e.y = Y; e.tx = X + dst; e.ty = Y - 50; e.t = 0.3f; e.up = extra; cemits.push_back(e); break; }
        default: break;
        }
    }
    void tickCardVfx() {
        const float dt = 1.0f / 60;
        for (size_t i = 0; i < cemits.size();) {
            CEmit& e = cemits[i]; bool done = false;
            switch (e.kind) {
            case 0:                  // ViolentAttackEffect: 5 hits 0.05-0.1 s apart (a RED slash, a BLUNT flash)
                if ((e.timer -= dt) < 0) {
                    sfx::play("ATTACK_HEAVY", 1, 1 + frand(0.2f, 0.5f));
                    cardSlash(e.x + frand(-100, 100), e.y + frand(-100, 100), 0, 0, frand(0, 360), frand(2.5f, 4), e.up ? 0.933f : 1, e.up ? 0.51f : 0, e.up ? 0.933f : 0, e.up ? 0.933f : 1, e.up ? 0.51f : 0, e.up ? 0.933f : 0);   // RED, or VIOLET
                    Mvfx f{}; f.kind = 0; f.spr = (std::rand() & 1) ? spr::atk_blunt_heavy : spr::atk_blunt_light; f.t = f.dur = 0.6f;
                    f.x = gx(e.x + frand(-150, 150)); f.y = gy(e.y + frand(-150, 150)); f.r = f.g = f.b = 1;
                    if (f.spr == spr::atk_blunt_heavy) f.rot = frand(0, 360);
                    mvfx.push_back(f);
                    e.timer = frand(0.05f, 0.1f);
                    if (--e.count == 0) done = true;
                }
                break;
            case 9:                  // DevotionEffect: every 0.1-0.2 s five fires along the floor, 6 steps across
                if ((e.timer -= dt) < 0) {
                    e.timer = frand(0.1f, 0.2f); e.count++;
                    const float x = 1920 * e.count / 7.0f, y = e.y + frand(-80, 50);
                    for (int k = 0; k < 5; k++) { GPart g = torchXL(x, y); g.scale *= frand(1.1f, 1.6f); gparts.push_back(g); }
                    if (e.count >= 6) done = true;
                }
                break;
            case 10:                 // SanctityEffect: 3 LightRayFlyOutEffects every 0-0.02 s, ten times
                if ((e.timer -= dt) < 0) {
                    e.timer = frand(0, 0.02f);
                    for (int k = 0; k < 3; k++) {
                        CPart p; p.kind = 35; p.x = e.x; p.y = e.y; p.rot = frand(0, 360); p.sc = frand(1, 1.4f); p.sc2 = frand(0, 1.5f); p.d = p.d0 = 2;
                        p.behind = std::rand() & 1; p.speed = p.rate = frand(500, 1000); p.floor = (std::rand() & 1) ? 90 : 270;
                        p.r = 1; p.g = 0.9f - frand(0, 0.1f); p.b = 0.7f - frand(0, 0.2f); cparts.push_back(p);
                    }
                    if (--e.count <= 0) done = true;
                }
                break;
            case 11:                 // RainingGoldEffect: 1-7 coins (3-18 from 100 on) every 0-0.3 s, over the player
                if ((e.timer -= dt) < 0) {
                    if (!e.up) e.up = e.count < 100 ? 1 : 2;
                    int n = e.up == 1 ? 1 + std::rand() % 7 : 3 + std::rand() % 16;
                    if (n <= e.count) e.count -= n; else { n = e.count; done = true; }
                    const float px = creatureX(&c->player) / kGame, fl = (240 - creatureFloor(&c->player)) / kGame;
                    for (int k = 0; k < n; k++) {
                        CPart p; p.kind = 40; p.spr = std::rand() & 1; p.x = px + frand(-220, 220); p.y = 1080 * frand(1.1f, 1.3f); p.vy = -0.2f;
                        p.floor = fl + frand(-54, 86); p.rot = frand(0, 360);
                        p.hook = std::rand() % 4 == 0;                          // hook: hasBounced
                        if (!p.hook) { p.ty = frand(1, 4); p.tx = frand(-3, 3); }   // bounceY, bounceX
                        cparts.push_back(p);
                    }
                    e.timer = frand(0, 0.3f);
                }
                break;
            case 1:                  // IronWaveEffect: every 0.03 s a step 160 right, 15 down, until past the target's centre
                if ((e.timer -= dt) < 0) {
                    e.timer = 0.03f; e.x += 160; e.y -= 15;
                    CPart p; p.kind = 7; p.x = e.x; p.y = 1080; p.ty = e.y - 180; p.d = p.d0 = 0.5f; p.sc = 1; p.r = 1; p.b = 0.1f;
                    cparts.push_back(p);
                    if (e.x > e.tx) { done = true; sfx::play("ATTACK_DAGGER_6", 1, 0.7f); }
                }
                break;
            case 2:                  // HemokinesisEffect: a HemokinesisParticle every 0.04 s (the first after 0.12) for 0.5 s
                if ((e.timer -= dt) < 0) {
                    CPart p; p.kind = 10; p.x = e.x + frand(-60, 60); p.y = e.y + frand(-60, 60); p.tx = e.tx + 42; p.ty = e.ty;
                    p.cw = std::rand() & 1; p.rot = (float)(std::rand() % 360); p.rate = frand(600, 650); p.speed = 1000;
                    p.r = 1; p.g = 0; p.b = 0.02f; p.a = 0.6f; p.d = 0.7f; p.sc = 1; p.behind = std::rand() & 1;
                    cparts.push_back(p); e.timer = 0.04f;
                }
                if ((e.t -= dt) < 0) done = true;
                break;
            case 3:                  // WhirlwindEffect: every 0.05 s a WindyParticle, 18 of them; a BorderLongFlash with the first
                if ((e.timer -= dt) < 0) {
                    e.timer += 0.05f;
                    if (e.count == 0) { Mvfx f{}; f.kind = 3; f.t = f.dur = 2; f.r = e.up ? 1 : 0.9f; f.g = 0.9f; f.b = e.up ? 0.4f : 1; mvfx.push_back(f); }
                    CPart p; p.kind = 9; p.x = frand(-400, -100); p.y = frand(0.15f, 0.85f) * 1080; p.vy = frand(-100, 100);
                    p.d = 2; float k = frand(1.5f, 3); p.vx = frand(1500, 2500) * k; p.sc = k; p.sc2 = frand(0.5f, 2);
                    p.r = e.up ? 1 : 0.9f; p.g = 0.9f; p.b = e.up ? 0.4f : 1; p.a = frand(0.5f, 1); p.behind = p.sc2 < 1;
                    if (e.up) { p.x = 1920 - p.x; p.vx = -p.vx; }   // Vault's: reversed, (1, 0.9, 0.4)
                    cparts.push_back(p);
                    if (++e.count == 18) done = true;
                }
                break;
            case 4: {                // RedFireballEffect: eased across, down then up, two RedFireBurstParticles every 0.016 s
                float d = e.t, D = 0.3f, x = ease::lerp(e.tx, e.x, ease::fade(d / D)), y;
                if (d > D / 2) y = ease::lerp(e.y, e.ty, ease::pow4In((d - D / 2) / D * 2));
                else y = ease::lerp(e.ty, e.y, ease::pow4Out(d / D * 2));
                if ((e.timer -= dt) < 0) {
                    e.timer += 0.016f;
                    for (int k = 0; k < 2; k++) {
                        CPart p; p.kind = 8; p.spr = spr::ghost::flame4 + std::rand() % 3; p.d = frand(0.5f, 1); p.x = x; p.y = y + frand(-20, 20);
                        p.r = frand(0.8f, 1); p.g = frand(0.3f, 0.8f); p.b = frand(0.1f, 0.2f); p.rot = frand(-10, 10);
                        p.sc = frand(1.5f, 2) + e.up * 0.1f; p.vx = frand(-900, 900); p.vy = frand(0, 300); p.floor = frand(100, 250);
                        cparts.push_back(p);
                    }
                }
                if ((e.t -= dt) < 0) done = true;
                break; }
            case 5:                  // DieDieDieEffect: every 0.02-0.05 s, 1-4 ThrowShivEffects over the enemies' side
                if ((e.timer -= dt) < 0) {
                    e.timer = frand(0.02f, 0.05f);
                    for (int k = 1 + std::rand() % 4; k > 0; k--) {
                        CPart p; p.kind = 12; p.tx = frand(1200, 2000) - frand(320, 360); p.y = 340 + frand(-100, 500) + frand(-25, 25);
                        p.rot = frand(-30, 30); p.d = p.d0 = 0.4f; p.sc = 1; p.sc2 = 1; p.a = 1;   // its random scale is overwritten before it draws
                        p.r = p.g = p.b = frand(0.5f, 0.8f); cparts.push_back(p);
                    }
                }
                if ((e.t -= dt) < 0) done = true;
                break;
            case 6:                  // GrandFinalEffect's petals: PetalEffect x 2 every 0.1 s
                if ((e.timer -= dt) < 0) {
                    e.timer += 0.1f;
                    for (int k = 0; k < 2; k++) {
                        CPart p; p.kind = 16; p.x = frand(100, 1820); p.y = 1080 + frand(20, 300); p.up = std::rand() % 9;
                        p.rot = frand(-10, 10); float sc = frand(1, 2.5f); p.sc2 = frand(1, 1.2f); p.behind = sc < 1.5f;
                        p.vy = frand(200, 300) * sc; p.vx = frand(-100, 100) * sc; p.sc = sc; if (std::rand() & 1) p.rot += 180;
                        p.r = 1; p.g = frand(0.7f, 0.9f); p.b = frand(0.7f, 0.9f); p.a = 1; p.d = 4; p.timer = 0; cparts.push_back(p);
                    }
                }
                if ((e.t -= dt) < 0) done = true;
                break;
            case 7: {                // FlameBarrierEffect: each frame for 0.5 s, 3 TorchParticleXLs and an ember on an arc
                const float a = ease::lerp(-209, 30, ease::fade(std::max(0.0f, e.t) / 0.5f)) * 3.14159265f / 180;   // 30 -> -209 degrees
                const float ax = e.x + std::cos(a) * 200, ay = e.y - std::sin(a) * 250;
                for (int k = 0; k < 3; k++) gparts.push_back(torchXL(ax + frand(-30, 30), ay + frand(-10, 10)));
                gparts.push_back(ember(ax, ay));
                if ((e.t -= dt) < 0) done = true;
                break; }
            case 8:                  // OfferingEffect: every 0.3 s a blood drop about the player (the first with the sounds and flash)
                if ((e.timer -= dt) < 0) {
                    e.timer += 0.3f;
                    static const float kDrop[5][2] = {{0, 250}, {150, -80}, {-200, 50}, {200, 50}, {-150, -80}};
                    if (e.count == 0) {   // BorderLongFlashEffect(1, 0.1, 0.1)
                        sfx::play("ATTACK_FIRE", 1, 0.5f); sfx::play("BLOOD_SPLAT", 1, 0.25f);
                        Mvfx f{}; f.kind = 3; f.t = f.dur = 2; f.r = 1; f.g = 0.1f; f.b = 0.1f; mvfx.push_back(f);
                    }
                    if (e.count < 5) {
                        CPart p; p.kind = 18; p.x = e.x + kDrop[e.count][0]; p.y = e.y + kDrop[e.count][1]; p.sc = frand(2.5f, 3);
                        p.r = 1; p.g = 0.05f; p.b = 0.05f; p.a = 0; p.timer = 0; p.up = 0; cparts.push_back(p);
                    }
                    if (++e.count == 6) done = true;
                }
                break;
            }
            if (done) cemits.erase(cemits.begin() + i); else i++;
        }
        std::vector<CPart> spawnParts;   // parts the parts make (WaterDropEffect's splashes), added after the pass
        for (size_t i = 0; i < cparts.size();) {
            CPart& p = cparts[i]; bool done = false;
            switch (p.kind) {
            case 0: {                // AnimatedSlashEffect
                float h = p.d0 / 2;
                if (p.d > h) {
                    float u = (p.d - h) / h;
                    p.a = ease::lerp(0.8f, 0, ease::exp10In(u)); p.sc = ease::lerp(p.sc2, 0.1f, ease::exp10In(u));
                    p.x = ease::lerp(p.tx, p.sx, ease::fade(u)); p.y = ease::lerp(p.ty, p.sy, ease::fade(u));
                } else {
                    p.sc = ease::lerp(0.5f, p.sc2, ease::pow2In(p.d / h)); p.a = ease::lerp(0, 0.8f, ease::pow5In(p.d / h));
                }
                p.d -= dt; done = p.d < 0; break; }
            case 1: case 2: {        // StarBounceEffect / ImpactSparkEffect: thrown, bouncing off a floor
                if (p.kind == 1) p.vy -= 3000 / p.sc * dt; else p.vy -= 20 / p.sc;
                p.x += p.vx * dt; p.y += p.vy * dt;
                p.rot = std::atan2(p.vy, p.vx) * 180 / 3.14159265f;
                if (p.y < p.floor) { p.vy = -p.vy * 0.75f; p.y = p.floor + 0.1f; p.vx *= 1.1f; }
                float top = p.kind == 1 ? 1 : 0.5f;
                p.a = 1 - p.d < 0.1f ? top * ease::fade((1 - p.d) * 10) : top * ease::pow2Out(p.d);
                p.d -= dt; done = p.d < 0; break; }
            case 3:                  // VerticalAuraParticle: a stall, then in over 0.2 s to 0.5, out over 0.8 s
                if (p.stall > 0) { p.stall -= dt; break; }
                p.y += p.vy * dt;
                if (p.fin != 0) { p.fin = std::max(0.0f, p.fin - dt); p.a = ease::lerp(0.5f, 0, ease::fade(p.fin / 0.2f)); }
                else if (p.fout != 0) { p.fout = std::max(0.0f, p.fout - dt); p.a = ease::lerp(0, 0.5f, ease::fade(p.fout / 0.8f)); }
                else done = true;
                break;
            case 4:                  // GenericSmokeEffect: swelling (swing), visible only in its second half
                p.d -= dt; done = p.d < 0;
                p.x += frand(-2, 2); p.y += frand(-2, 2) + p.vy; p.rot += p.rate * dt;
                p.sc = ease::lerp(0.01f, p.sc2, ease::swing(1 - p.d / p.d0));
                if (p.d < p.d0 / 2) p.a = p.d * 3;
                break;
            case 5:                  // LightningEffect: alpha bounceIn(duration * 2)
                p.d -= dt; done = p.d < 0; p.a = 1 - ease::gdxBounceOut(1 - std::max(0.0f, p.d * 2)); break;
            case 6:                  // VerticalImpactEffect
                p.d -= dt; done = p.d < 0;
                if (p.d < 0.5f && !p.hook) { p.hook = true; sfx::play("BLUNT_HEAVY", 1, 0.7f); }
                p.a = p.d > 0.2f ? ease::lerp(0.5f, 0, ease::fade(std::min(1.0f, std::max(0.0f, (p.d - 0.34f) * 5)))) : ease::lerp(0, 0.5f, ease::fade(p.d * 5));
                p.sc = ease::lerp(1.1f, 1.05f, ease::fade(p.d / 0.6f)); break;
            case 7:                  // IronWaveParticle: falls from the top over 0.5 s; LOW / SHORT shake at 0.2 s left
                p.y = ease::lerp(1080, p.ty, ease::fade(1 - p.d / 0.5f)); p.sc += dt; p.d -= dt;
                if (p.d < 0) done = true;
                else if (p.d < 0.2f) { if (!p.hook) { p.hook = true; screenShake(20, 0.3f); } p.a = ease::pow2Out(p.d * 5); }
                else p.a = ease::lerp(1, 0, ease::fade(p.d / 0.5f));
                break;
            case 8:                  // RedFireBurstParticleEffect (its sideways speed times sinDeg(dt): ~0)
                p.vy += 180 / p.sc * dt; p.x += p.vx * dt * std::sin(dt * 3.14159265f / 180); p.y += p.vy * dt;
                if (p.sc > 0.3f) p.sc -= dt * 2;
                if (p.y < p.floor) { p.vy = -p.vy * 0.75f; p.y = p.floor + 0.1f; p.vx *= 1.1f; }
                p.a = 1 - p.d < 0.1f ? ease::fade((1 - p.d) * 10) : ease::pow2Out(p.d);
                p.d -= dt; done = p.d < 0; break;
            case 9: p.x += p.vx * dt; p.y += p.vy * dt; p.d -= dt; done = p.d < 0; break;   // WindyParticleEffect
            case 10: {               // HemokinesisParticle: turns toward the target, speeding up; lines and a shake on arrival
                float ux = p.x - p.tx, uy = p.y - p.ty, n = std::sqrt(ux * ux + uy * uy); if (n > 0) { ux /= n; uy /= n; }
                float tgt = std::atan2(uy, ux) * 180 / 3.14159265f; if (tgt < 0) tgt += 360;
                p.rate += dt * 2000; p.sc += dt;
                if (!p.stop) {
                    if (p.cw) p.rot += dt * p.rate; else { p.rot -= dt * p.rate; if (p.rot < 0) p.rot += 360; }
                    p.rot = std::fmod(p.rot, 360.0f);
                    if (std::fabs(p.rot - tgt) < dt * p.rate) { p.rot = tgt; p.stop = true; }
                }
                float ra = p.rot * 3.14159265f / 180;
                p.x -= std::cos(ra) * dt * p.speed; p.y -= std::sin(ra) * dt * p.speed;
                p.speed = std::min(4000.0f, p.speed + dt * 3000 * (p.stop ? 3 : 1.5f));
                float ddx = p.tx - p.x, ddy = p.ty - p.y;
                if (std::sqrt(ddx * ddx + ddy * ddy) < 42) {
                    for (int k = 0; k < 5; k++) damageLine(p.tx - 42, p.ty);
                    sfx::play("BLUNT_HEAVY", 0.5f, 1 + frand(0.6f, 0.9f));
                    screenShake(50, 0.3f); done = true;
                }
                p.cps.push_back({p.x, p.y});
                if (p.cps.size() > 10) p.cps.erase(p.cps.begin());
                p.d -= dt; if (p.d < 0) done = true;
                break; }
            case 13: {               // PotionBounceEffect: POTION_DROP_1/2 a little low and POTION_1/2; linear across, an arc up
                if (!p.hook) { p.hook = true; sfx::play(std::rand() % 2 ? "POTION_DROP_1" : "POTION_DROP_2", 1, 1 + frand(-0.3f, -0.2f));
                               sfx::play(std::rand() % 2 ? "POTION_1" : "POTION_2"); }
                const float u = std::max(0.0f, p.d / 0.6f), yo = p.d > 0.3f ? ease::lerp(p.floor, 0, 1 - std::sqrt(std::max(0.0f, 1 - std::pow((p.d - 0.3f) / 0.3f, 2.0f))))
                                                                            : ease::lerp(0, p.floor, ease::circleOut(p.d / 0.3f));
                p.x = ease::lerp(p.tx, p.sx, u); p.y = ease::lerp(p.ty, p.sy, u) + yo;
                p.cps.push_back({p.x + frand(-30, 30), p.y + frand(-30, 30)});
                if (p.cps.size() > 20) p.cps.erase(p.cps.begin());
                p.rot += (p.cw ? -1 : 1) * dt * 1000;
                if (p.d > 0.3f) p.a = 1 - ease::exp5In((p.d - 0.3f) / 0.3f);
                p.d -= dt; done = p.d < 0;
                break; }
            case 11: case 12: {      // the dagger streaks: a random ATTACK_DAGGER_1-6 on the first frame
                if (!p.hook) { p.hook = true; static const char* k[] = {"ATTACK_DAGGER_1", "ATTACK_DAGGER_2", "ATTACK_DAGGER_3",
                                                                        "ATTACK_DAGGER_4", "ATTACK_DAGGER_5", "ATTACK_DAGGER_6"};
                               sfx::play(k[std::rand() % 6]); }
                p.d -= dt; done = p.d < 0;
                if (p.kind == 11) {  // flies along its angle at 3500 x its multiplier, fading in then out, growing
                    const float ra = p.rot * 3.14159265f / 180;
                    p.x += std::cos(ra) * dt * 3500 * p.sc2; p.y += std::sin(ra) * dt * 3500 * p.sc2;
                    p.a = p.d > 0.25f ? 1 - ease::pow5In(std::min(1.0f, (p.d - 0.25f) * 4)) : ease::fade(std::max(0.0f, p.d * 4));
                    p.sc += dt * p.sc2;
                } else {             // fades in then out over 0.4 s; its scale bounceIn(0.5, 1.5, duration / 0.4)
                    p.a = p.d > 0.2f ? 1 - ease::fade(std::min(1.0f, (p.d - 0.2f) * 5)) : ease::fade(std::max(0.0f, p.d * 5));
                    p.sc = 0.5f + ease::gdxBounceIn(std::max(0.0f, p.d / 0.4f));
                }
                break; }
            case 14: {               // AdrenalineEffect: 3000 px/s across; up, down, up between 35 % and 55 % of the width
                const float lx = p.x - 40.5f;   // its position is GLOW_SPARK_2's corner (packedWidth 81), tested against the width
                if (lx > 1920 * 0.55f && p.y > 540) { p.vy = 0; p.y = 540; p.vx = 3000; }
                else if (lx > 1920 * 0.5f) p.vy = 6000;
                else if (lx > 1920 * 0.4f) p.vy = -6000;
                else if (lx > 1920 * 0.35f) { p.vy = 6000; p.vx = 2000; }
                p.cps.push_back({p.x, p.y}); if (p.cps.size() > 30) p.cps.erase(p.cps.begin());
                p.x += p.vx * dt; p.y += p.vy * dt;
                p.d -= dt; done = p.d < 0; break; }
            case 15:                 // SpotlightEffect: in over 1.5 s (pow5In), out over the last 1.5 s (exp10In)
                p.d -= dt; done = p.d < 0;
                p.a = p.d > 1.5f ? ease::lerp(0.5f, 0, ease::pow5In((p.d - 1.5f) / 1.5f)) : ease::lerp(0, 0.5f, ease::exp10In(std::max(0.0f, p.d / 1.5f)));
                break;
            case 16:                 // PetalEffect: falls and drifts, flutters through 12 frames, fades its last second
                p.y -= p.vy * dt; p.x += p.vx * dt;
                if ((p.timer -= dt / p.sc) < 0) { p.timer += 0.05f; if (++p.up > 11) p.up = 0; }
                p.d -= dt; done = p.d < 0; if (p.d < 1) p.a = std::max(0.0f, p.d);
                break;
            case 17: {               // FlyingOrbEffect: turns toward the target, speeding up; gone on arrival or off the side
                float ux = p.x - p.tx, uy = p.y - p.ty, n = std::sqrt(ux * ux + uy * uy); if (n > 0) { ux /= n; uy /= n; }
                float tgt = std::atan2(uy, ux) * 180 / 3.14159265f; if (tgt < 0) tgt += 360;
                p.rate += dt * 700;
                if (!p.stop) {
                    if (p.cw) p.rot += dt * p.rate; else { p.rot -= dt * p.rate; if (p.rot < 0) p.rot += 360; }
                    p.rot = std::fmod(p.rot, 360.0f);
                    if (n < 36 || std::fabs(p.rot - tgt) < dt * p.rate) { p.rot = tgt; p.stop = true; }
                }
                float ra = p.rot * 3.14159265f / 180;
                p.x -= std::cos(ra) * dt * p.speed; p.y -= std::sin(ra) * dt * p.speed;
                p.speed = std::min(5000.0f, p.speed + dt * 2000 * (p.stop ? 3 : 1.5f));
                float ddx = p.tx - p.x, ddy = p.ty - p.y;
                if ((p.tx < 960 && p.x < 0) || (p.tx > 960 && p.x > 1920) || std::sqrt(ddx * ddx + ddy * ddy) < 36) { done = true; break; }
                if (p.cps.empty() || p.cps.back().first != p.x || p.cps.back().second != p.y) p.cps.push_back({p.x, p.y});
                if (p.cps.size() > 10) p.cps.erase(p.cps.begin());
                p.d -= dt; if (p.d < 0) done = true;
                break; }
            case 18:                 // WaterDropEffect: fades in, a frame every 0.1 s; 3 splashes on the 4th; gone after the 6th
                p.a = p.a + (1 - p.a) * std::min(1.0f, dt * 12); if (p.a > 0.99f) p.a = 1;   // fadeLerpSnap toward 1
                if ((p.timer -= dt) < 0) {
                    p.timer += 0.1f;
                    if (++p.up == 3) for (int k = 0; k < 3; k++) {
                        CPart q; q.kind = 19; q.d = frand(0.5f, 1); q.x = p.x + frand(-10, 10); q.y = p.y - 40; q.floor = p.y - 40;
                        q.r = 1; q.g = 0.2f; q.b = 0.1f; q.a = 0; q.sc = frand(1.5f, 3.5f); q.vx = frand(-120, 120); q.vy = frand(150, 300);
                        spawnParts.push_back(q);
                    }
                    if (p.up > 5) { p.up = 5; done = true; }
                }
                break;
            case 20:                 // FallingIceEffect: after its wait, straight down its line; shattering (four IceShatters) at its floor
                if (p.stall > 0) { p.stall -= dt; break; }
                p.x += p.vx * dt; p.y -= p.vy * dt;
                if (p.y < p.floor) {
                    sfx::play("ORB_FROST_EVOKE", 1, 1 + 0.8f - p.up * 0.025f + frand(-0.2f, 0.2f));   // playA: 1 + the adjust
                    for (int k = 0; k < 4; k++) {
                        CPart q; q.kind = 21; q.spr = spr::orbs::f1 + (std::rand() & 1); q.x = p.x; q.y = p.y;
                        q.vx = frand(-300, 300); q.vy = frand(-900, 200); q.d = 0.5f; q.sc = frand(0.75f, 1.25f);
                        q.r = 0.5f; q.g = 0.8f; q.b = 1; q.a = 1; q.rot = std::atan2(q.vy, q.vx) * 180 / 3.14159265f - 45;
                        spawnParts.push_back(q);
                    }
                    done = true;
                }
                break;
            case 21:                 // IceShatterEffect: thrown, falling (y -= vY, vY grows), spinning by vX, fading over 0.5 s
                p.x += p.vx * dt; p.y -= p.vy * dt; p.rot += dt * p.vx; p.vy += 2000 * dt;
                p.a = p.d * 2; p.d -= dt; done = p.d < 0; break;
            case 22: {               // RainbowCardEffect: alpha fades in then out; the scale elasticIn from 4 to 0.01
                p.d -= dt; done = p.d < 0;
                const float h = p.d0 / 2, d = std::max(0.0f, p.d);
                p.a = d > h ? 1 + (0.01f - 1) * ease::fade(std::min(1.0f, d - h)) : 0.01f + 0.99f * ease::fade(d / h);
                const float u = d / p.d0;   // Interpolation.elasticIn (2, 10, 7 bounces, 1)
                const float el = u >= 0.99f ? 1 : std::pow(2.0f, 10 * (u - 1)) * std::sin(u * -7 * 3.14159265f);
                p.sc = 4 + (0.01f - 4) * el;
                break; }
            // ---- the Watcher's stances (stances/*, vfx/stance/*)
            case 23: {               // StanceAuraEffect: 2 s, in then out to 0.3, turning at vY
                p.d -= dt; done = p.d < 0;
                p.a = p.d > 1 ? 0.3f * (1 - ease::fade(p.d - 1)) : 0.3f * ease::fade(std::max(0.0f, p.d));
                p.rot += dt * p.rate; break; }
            case 24: {               // WrathParticleEffect: rising (vY += 40 / s), stretching up
                const float h = p.d0 / 2;
                p.a = p.d > h ? 1 - ease::fade((p.d - h) / h) : ease::fade(std::max(0.0f, p.d / h));
                p.vy += dt * 40; p.d -= dt; done = p.d < 0; break; }
            case 25: {               // CalmParticleEffect: swept left and up, turned along its path
                p.x += p.vx * dt; p.y += p.vy * dt; p.vy += dt * 100; p.vx -= dt * 400 * p.sc;
                p.rot = -(std::atan2(p.vx, p.vy) * 180 / 3.14159265f);
                const float h = p.d0 / 2;
                p.a = p.d > h ? 1 - ease::fade((p.d - h) / h) : ease::fade(std::max(0.0f, p.d / h));
                p.d -= dt; done = p.d < 0; break; }
            case 26: {               // DivinityParticleEffect: an eye opening and closing (EYE_ANIM_0-6), lifted while it blinks
                const float h = p.d0 / 2, u = p.d / p.d0;
                p.a = p.d > h ? 1 - ease::fade((p.d - h) / h) : ease::fade(std::max(0.0f, p.d / h));
                static const float kAt[12] = {0.85f, 0.8f, 0.75f, 0.7f, 0.65f, 0.6f, 0.55f, 0.38f, 0.3f, 0.25f, 0.2f, 0.15f};
                static const int kImg[13] = {0, 1, 2, 3, 4, 5, 6, 5, 4, 3, 2, 1, 0};
                static const float kVy[13] = {12, 8, 4, 3, -1, -1, -1, -1, -1, 3, 4, 8, 12};
                int k = 0; while (k < 12 && u <= kAt[k]) k++;
                p.up = kImg[k]; if (kVy[k] >= 0) p.vy = kVy[k];
                p.d -= dt; done = p.d < 0; break; }
            case 27: {               // WrathStanceChangeParticle: after its delay, a tall streak in then out over 1 s
                if (p.stall > 0) { p.stall -= dt; break; }
                p.d -= dt; done = p.d < 0;
                const float h = p.d0 / 2;
                p.a = p.d > h ? 0.6f * (1 - std::pow((p.d - h) / h, 3.0f)) : 0.6f * ease::fade(std::max(0.0f, p.d / h));
                break; }
            case 28: {               // DivinityStanceChangeParticle: rushing in from 800-1200 px to the player (its duration ticks twice a frame)
                if (p.stall > 0) { p.stall -= dt; break; }
                p.d -= dt;
                if (p.d < 0) { done = true; break; }
                const float u = p.d * 2, a2 = u * u, a3 = a2 * u;   // pow2In / pow3In
                p.x = p.sx + std::cos(p.rot * 3.14159265f / 180) * p.speed * (0.02f + 0.93f * a2);
                p.y = p.sy + std::sin(p.rot * 3.14159265f / 180) * p.speed * (0.02f + 0.93f * a3);
                p.d -= dt;
                p.sc = p.sc2 * (std::max(0.0f, p.d) + 0.1f);
                p.a = std::pow(std::max(0.0f, p.d * 2), 3.0f); break; }
            case 29: {               // EmptyStanceParticleEffect: its spot walks 10 px a frame along its turning angle
                if (p.stall > 0) { p.stall -= dt; break; }
                p.x -= std::cos(p.rot * 3.14159265f / 180) * 10; p.y -= std::sin(p.rot * 3.14159265f / 180) * 10;
                p.rot += dt * p.rate; p.d -= dt; done = p.d < 0;
                const float h = p.d0 / 2;
                p.a = p.d > h ? 1 - ease::fade((p.d - h) * 2) : ease::fade(std::max(0.0f, p.d * 2));
                break; }
            case 30: {               // MiracleEffect: alpha in then out, the scale pow5In from 2.4 to 0.3
                p.d -= dt; done = p.d < 0;
                const float h = p.d0 / 2, d = std::max(0.0f, p.d);
                p.a = d > h ? 1 + (0.01f - 1) * ease::fade(d - h) : 0.01f + 0.99f * ease::fade(d / h);
                p.sc = 2.4f + (0.3f - 2.4f) * std::pow(d / p.d0, 5.0f); break; }
            case 31: {               // LightBulbEffect
                p.y = ease::lerp(p.sy + 70, p.sy - 50, ease::swingIn(std::max(0.0f, p.d / p.d0))); p.d -= dt; done = p.d < 0;
                p.a = p.d < p.d0 * 0.8f ? ease::fade(std::min(1.0f, std::max(0.0f, p.d / p.d0 / 0.5f))) : 0; break; }
            case 32:                 // FastingEffect
                p.d -= dt; done = p.d < 0; p.rot -= dt * 205;
                if (p.d > 0.5f) p.a = 0.45f * (1 - ease::fade((p.d - 0.5f) * 2));
                else { const float u = std::max(0.0f, p.d * 2); p.a = 0.45f * ease::fade(u); p.sc = 3 * ease::swingOut(u); }
                break;
            case 33: {               // GiantEyeEffect
                static const float kAt[8] = {0.85f, 0.8f, 0.75f, 0.7f, 0.65f, 0.6f, 0.55f, 0.38f}; static const int kImg[8] = {0, 1, 2, 3, 4, 5, 6, 5};
                p.a = 1 - p.d < 0.1f ? 0.9f * ease::fade((1 - p.d) * 10) : 0.9f * ease::pow2Out(p.d);
                for (int k = 0; k < 8; k++) if (p.d > kAt[k]) { p.up = kImg[k]; break; }
                p.d -= dt; done = p.d < 0; break; }
            case 34: {               // ThirdEyeParticleEffect
                p.x += p.vx * dt; p.y += p.vy * dt;
                if (p.d > 0.3f) p.a = 0.7f * (1 - ease::pow2Out((p.d - 0.3f) / 0.3f));
                else { const float u = ease::fade(std::max(0.0f, p.d / 0.3f)); p.a = 0.5f * u; p.sc = ease::lerp(0.01f, 3, u); }
                p.d -= dt; done = p.d < 0; break; }
            case 35: {               // LightRayFlyOutEffect
                const float ra = p.rot * 3.14159265f / 180;
                p.x += std::cos(ra) * p.speed * dt; p.y += std::sin(ra) * p.speed * dt;
                p.speed = ease::lerp(p.rate, 1300, ease::fade(1 - p.d / 2)); p.sc += dt;
                p.d -= dt; done = p.d < 0;
                if (p.d > 1.5f) p.a = 0.7f * ease::fade((2 - p.d) * 2); else if (p.d < 0.5f) p.a = 0.7f * ease::fade(std::max(0.0f, p.d * 2));
                break; }
            case 36: {               // FlickCoinEffect: the arc up (circleIn) and down (circleOut), ShineSparkles on the way
                const float u = p.d / 0.5f;
                if (p.d < 0.4f && (p.timer -= dt) < 0) { for (int k = 2 + std::rand() % 4; k > 0; k--) mvfx.push_back(shineSpark(p.x, p.y + p.speed)); p.timer = frand(0.05f, 0.1f); }
                p.x = ease::lerp(p.tx, p.sx, u); p.y = ease::lerp(p.ty, p.sy, u); p.rot += (p.cw ? -1000 : 1000) * dt;
                if (p.d > 0.25f) {
                    const float q = std::min(1.0f, (p.d - 0.25f) / 0.25f);
                    p.a = 1 - ease::exp5In(std::min(1.0f, (p.d - 0.25f) / 0.2f)); p.speed = p.floor * std::sqrt(std::max(0.0f, 1 - q * q));
                } else p.speed = p.floor * ease::circleOut(std::max(0.0f, p.d / 0.25f));
                p.d -= dt;
                if (p.d < 0) {       // AdditiveSlashImpactEffect(GOLD) where it lands
                    done = true; sfx::play("GOLD_GAIN", 1, 1 + frand(0, 0.1f));
                    Mvfx q{}; q.kind = 24; q.t = q.dur = 0.4f; q.x = gx(p.tx); q.y = gy(p.ty + 100); q.sc2 = frand(3, 5); q.rot = frand(0, 360);
                    q.r = 1; q.g = 0.843f; q.b = 0; mvfx.push_back(q);
                }
                break; }
            case 37: {               // PressurePointEffect
                p.d -= dt; done = p.d < 0; const float d = std::max(0.0f, p.d), u = ease::swingIn(d * 3.33f);
                p.x = ease::lerp(p.tx, p.x, u); p.y = ease::lerp(p.ty, p.y, u); p.a = 1 - d; p.sc = d + p.sc2; break; }
            case 38: p.a = std::max(0.0f, std::min(1.0f, 0.8f * ease::pow5Out(p.d) + frand(-0.05f, 0.05f))); p.d -= dt; done = p.d < 0; break;   // GiantTextEffect
            case 39: p.a = p.d < p.d0 / 2 ? std::max(0.0f, p.d / (p.d0 / 2)) : 1; p.d -= dt; done = p.d < 0; break;                              // OmegaFlashEffect
            case 40:                 // TouchPickupGold(true): falling, a bounce or more, then picked up where it settles
                p.x += p.vx; p.y += p.vy; p.vy -= 0.7f;
                if (p.y < p.floor) {
                    p.y = p.floor;
                    if (p.hook) { done = true; static const char* const kG[3] = {"GOLD_GAIN", "GOLD_GAIN_3", "GOLD_GAIN_5"}; sfx::playVar(kG[std::rand() % 3], 0.1f); }
                    else { if (std::rand() & 1) p.hook = true; p.vy = p.ty; p.vx = p.tx; p.ty *= 0.5f; p.tx *= 0.3f; }
                }
                break;
            case 41:                 // SpotlightPlayerEffect
                p.d -= dt; done = p.d < 0;
                p.a = p.d > 1.5f ? 0.5f * (1 - ease::pow5In((p.d - 1.5f) / 1.5f)) : 0.5f * ease::exp10In(std::max(0.0f, p.d / 1.5f)); break;
            case 19:                 // WaterSplashParticleEffect: thrown up, falling; turned along its path; quick fade on landing
                p.vy -= 1000 * dt; p.x += p.vx * dt; p.y += p.vy * dt;
                p.rot = std::atan2(p.vy, p.vx) * 180 / 3.14159265f + 45; p.sc -= dt / 2;
                if (p.y < p.floor && p.vy < 0 && p.d > 0.2f) p.d = 0.2f;
                p.a = p.d < 0.2f ? ease::fade(std::max(0.0f, p.d * 5)) : 1;
                p.d -= dt; done = p.d < 0;
                break;
            }
            if (done) cparts.erase(cparts.begin() + i); else i++;
        }
        cparts.insert(cparts.end(), spawnParts.begin(), spawnParts.end());
    }
    // libGDX CatmullRomSpline (not continuous) through the control points, at t in [0, 1]
    static void catmull(const std::vector<std::pair<float, float>>& c, float t, float& ox, float& oy) {
        int spans = (int)c.size() - 3; float u = t * spans; int i = std::min((int)u, spans - 1); float l = u - i;
        auto f = [&](float p0, float p1, float p2, float p3) {
            float l2 = l * l, l3 = l2 * l;
            return 0.5f * ((2 * p1) + (-p0 + p2) * l + (2 * p0 - 5 * p1 + 4 * p2 - p3) * l2 + (-p0 + 3 * p1 - 3 * p2 + p3) * l3); };
        ox = f(c[i].first, c[i + 1].first, c[i + 2].first, c[i + 3].first); oy = f(c[i].second, c[i + 1].second, c[i + 2].second, c[i + 3].second);
    }
    void drawCardVfx(bool behind, float z) {
        LinearFx lfx;
        auto tint = [](float r, float g, float b, float a) {
            C2D_ImageTint t; C2D_PlainImageTint(&t, C((u8)(255 * std::max(0.0f, std::min(1.0f, r))), (u8)(255 * std::max(0.0f, std::min(1.0f, g))),
                                                      (u8)(255 * std::max(0.0f, std::min(1.0f, b))), (u8)(255 * std::max(0.0f, std::min(1.0f, a)))), 1);
            return t; };
        // the art's game size from its packed size: packed at kGame * f
        auto drawAt = [&](C2D_Image im, float x, float y, float rotDeg, float sx, float sy, float f, const C2D_ImageTint& t, float zz) {
            drawCentred(im, gx(x), gy(y), zz, -rotDeg * 3.14159265f / 180, &t, sx / f, sy / f); };
        // a region drawn with its origin at its bottom centre (LightningEffect, VerticalImpactEffect): the centre after the turn
        auto drawFromBottom = [&](C2D_Image im, float px, float py, float hGame, float rotDeg, float sx, float sy, float f, const C2D_ImageTint& t, float zz) {
            float ra = rotDeg * 3.14159265f / 180, half = hGame * sy / 2;
            drawAt(im, px - std::sin(ra) * half, py + std::cos(ra) * half, rotDeg, sx, sy, f, t, zz); };
        soft(true);
        for (const CPart& p : cparts) {
            if (p.behind != behind) continue;
            switch (p.kind) {
            case 0: {                // two layers, additive: color2 (full alpha) narrower, then color
                C2D_Image im = img(g_ghost, spr::ghost::slash1);
                additive(true);
                float cx = p.x, cy = p.y;   // already the centre (the game's x - 64 + 64)
                C2D_ImageTint t2 = tint(p.r2, p.g2, p.b2, 1);
                drawAt(im, cx, cy, p.rot, p.sc * 0.4f * frand(0.95f, 1.05f), p.sc * 0.7f * frand(0.95f, 1.05f), 2, t2, z);
                C2D_ImageTint t1 = tint(p.r, p.g, p.b, p.a);
                drawAt(im, cx, cy, p.rot, p.sc * 0.7f * frand(0.95f, 1.05f), p.sc * frand(0.95f, 1.05f), 2, t1, z + 0.0001f);
                additive(false); break; }
            case 1: case 2: {        // twice, additive, jittered
                C2D_Image im = p.kind == 1 ? img(g_ghost, spr::ghost::tinyStar) : img(g_ghost, spr::ghost::glowSpark2);
                float f = p.kind == 1 ? 2 : 1 / kGame, j = p.kind == 1 ? 0.2f : 0.3f;
                additive(true);
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                for (int k = 0; k < 2; k++) drawAt(im, p.x, p.y, p.rot, p.sc * frand(1 - j, 1 + j), p.sc * frand(1 - j, 1 + j), f, t, z);
                additive(false); break; }
            case 3: {                // normal blend
                if (p.stall > 0) break;
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_ghost, spr::ghost::verticalAura), p.x, p.y, 0, p.sc, p.sc, 1, t, z);
                break; }
            case 4: {
                if (p.a <= 0) break;
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_sheet, p.spr), p.x, p.y, p.rot, p.sc, p.sc, 1, t, z);
                break; }
            case 5: {
                additive(true);
                C2D_Image im = img(g_ghost, spr::ghost::lightning);
                C2D_ImageTint t = tint(1, 1, 1, p.a);
                drawFromBottom(im, p.x, p.y, im.subtex->height / kGame, 0, 1, 1, 1, t, z);
                additive(false); break; }
            case 6: {                // eight copies about its foot: SCARLET, then GOLD
                C2D_Image im = img(g_ghost, spr::ghost::verticalImpact);
                const float h = im.subtex->height / (kGame * 2);
                struct L { float sx, sy, rot; bool gold; } ls[8] = {
                    {0.3f, 0.8f, p.rot - 18, false}, {0.3f, 0.8f, p.rot + frand(12, 18), false}, {0.4f, 0.5f, p.rot - frand(-10, 14), false},
                    {0.7f, 0.9f, p.rot + frand(20, 28), false}, {1.5f, frand(1.4f, 1.6f), p.rot, false},
                    {1, frand(0.8f, 1.2f), p.rot, true}, {1, frand(0.4f, 0.6f), p.rot, true}, {0.5f, 0.7f, p.rot + frand(20, 28), true}};
                additive(true);
                for (auto& l : ls) {
                    C2D_ImageTint t = l.gold ? tint(1, 0.843f, 0, p.a) : tint(p.r, p.g, p.b, p.a);
                    drawFromBottom(im, p.x + frand(-10, 10), p.y, h, l.rot, p.sc * l.sx, p.sc * l.sy, 2, t, z);
                }
                additive(false); break; }
            case 7: {                // IronWaveParticle: weightyImpact in three stretched layers, g 1 / 0.7 / 0.5
                C2D_Image wi = img(g_ghost, spr::ghost::weightyImpact);
                const float w = 251, h = 170, dd = std::max(0.0f, p.d);
                struct L { float dx, wk, hk, sx; float g; } ls[3] = {{0, 0.5f, 3, 0.5f, 1}, {-50, 0.5f, 2, 0.6f, 0.7f}, {-100, 1, 1, 0.75f, 0.5f}};
                additive(true);
                for (auto& l : ls) {
                    float W2 = w * l.wk, H2 = h * (dd + 0.2f) * l.hk, sx = p.sc * frand(0.99f, 1.01f) * l.sx, sy = p.sc * frand(0.99f, 1.01f) * 2 * (dd + 0.8f);
                    float bx = p.x - w / 2 + l.dx, by = p.y - h / 2 + 140;         // the rect's bottom left
                    float pvx = bx + w / 2, pvy = by + h / 2;                         // scaled about the region's own centre
                    float cx = pvx + (W2 / 2 - w / 2) * sx, cy = pvy + (H2 / 2 - h / 2) * sy;
                    C2D_ImageTint t = tint(1, l.g, 0.1f, p.a);
                    drawCentred(wi, gx(cx), gy(cy), z, 0, &t, sx * W2 * kGame / wi.subtex->width, sy * H2 * kGame / wi.subtex->height);
                }
                additive(false); break; }
            case 8: {
                additive(true);
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_ghost, p.spr), p.x, p.y, p.rot, p.sc, p.sc, 1 / kGame, t, z);
                additive(false); break; }
            case 9: {                // horizontal_line, 256 px, scaled about its centre
                additive(true);
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_sheet, spr::vfx_hline), p.x, p.y, 0, p.sc * frand(0.7f, 1.3f), p.sc2 * frand(0.7f, 1.3f), 1, t, z);
                additive(false); break; }
            case 10: {               // a black trail, then the red one additive, each 0.98 smaller toward the tail
                if (p.cps.size() <= 3) break;
                C2D_Image im = img(g_ghost, spr::ghost::glowSpark2);
                for (int pass = 0; pass < 2; pass++) {
                    if (pass) additive(true);
                    C2D_ImageTint t = pass ? tint(p.r, p.g, p.b, p.a) : tint(0, 0, 0, 1);
                    float s2 = p.sc * (pass ? 1 : 1.5f);
                    for (int k = 59; k > 0; k -= 3) {   // every third of the 60 points: the 3DS draws far fewer pixels
                        float x, y; catmull(p.cps, k / 59.0f, x, y);
                        drawAt(im, x, y, p.rot, s2, s2, 1 / kGame, t, z + (pass ? 0.0002f : 0));
                        s2 *= 0.98f * 0.98f * 0.98f;
                    }
                    if (pass) additive(false);
                }
                break; }
            case 14: {               // the trail (1, 0.9, 0.3) additive, the head RED additive x 2.5, then YELLOW
                C2D_Image im = img(g_ghost, spr::ghost::glowSpark2);
                additive(true);
                C2D_ImageTint tt = tint(1, 0.9f, 0.3f, 1);
                for (size_t i = 0; i < p.cps.size(); i++) {
                    const float k = p.sc / 8 * (i * 0.05f + 1);
                    drawAt(im, p.cps[i].first, p.cps[i].second, 0, k * frand(1.5f, 3), k * frand(0.5f, 2), 1 / kGame, tt, z);
                }
                C2D_ImageTint rt = tint(1, 0, 0, 1);
                drawAt(im, p.x, p.y, 0, p.sc * 2.5f, p.sc * 2.5f, 1 / kGame, rt, z + 0.0002f);
                additive(false);
                C2D_ImageTint yt = tint(1, 1, 0, 1);
                drawAt(im, p.x, p.y, 0, p.sc, p.sc, 1 / kGame, yt, z + 0.0004f);
                break; }
            case 15: {               // SPOTLIGHT_VFX over the whole screen, additive, (1, 1, 0.8)
                additive(true);
                C2D_ImageTint t = tint(1, 1, 0.8f, p.a);
                drawAt(img(g_ghost, spr::ghost::spotlight), 960, 540, 0, 1, 1, 0.5f, t, z);
                additive(false); break; }
            case 16: {               // the frame's petal, flipped both ways on the way back (frames 4-9), additive
                static const int kImg[12] = {0, 1, 2, 3, 2, 1, 0, 1, 2, 3, 2, 1};
                const bool flip = p.up >= 4 && p.up <= 9;
                additive(true);
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_ghost, spr::ghost::petal1 + kImg[p.up]), p.x + 16, p.y + 16, p.rot + (flip ? 180 : 0), p.sc, p.sc * p.sc2, 1 / kGame, t, z);
                additive(false); break; }
            case 17: {               // GLOW_SPARK_2 along the path's spline, additive, 1.5 at the head, 0.975 smaller each point back
                if (p.cps.size() <= 3) break;
                C2D_Image im = img(g_ghost, spr::ghost::glowSpark2);
                additive(true);
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                float s2 = 1.5f * 0.975f;   // points[59] is drawn after one 0.975 step
                for (int k = 59; k > 0; k -= 3) {   // every third of the 60 points, as Hemokinesis's
                    float x, y; catmull(p.cps, k / 59.0f, x, y);
                    drawAt(im, x, y, p.rot, s2, s2, 1 / kGame, t, z);
                    s2 *= 0.975f * 0.975f * 0.975f;
                }
                additive(false); break; }
            case 18: {               // WATER_DROP_VFX[frame], 40 / 20 / 10 px high in its first frames
                static const float kLift[6] = {40, 20, 10, 0, 0, 0};
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_ghost, spr::ghost::drop1 + std::min(p.up, 5)), p.x, p.y + kLift[std::min(p.up, 5)], 0, p.sc, p.sc, 1 / kGame, t, z);
                break; }
            case 20: case 21: {      // FROST_ORB_* (96 px) / FROST_ACTIVATE_VFX (64 px), additive
                if (p.kind == 20 && p.stall > 0) break;
                additive(true);
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_orbs, p.spr), p.x, p.y, p.rot, p.sc, p.sc, 2, t, z);
                additive(false); break; }
            case 22: {               // four rings, additive: red 1.15, yellow 1, green 0.85, blue 0.7 of the scale
                static const float kRing[4][4] = {{1, 0.2f, 0.2f, 1.15f}, {1, 1, 0.2f, 1}, {0.2f, 1, 0.2f, 0.85f}, {0.2f, 0.7f, 1, 0.7f}};
                additive(true);
                for (auto& r : kRing) { C2D_ImageTint t = tint(r[0], r[1], r[2], p.a); drawAt(img(g_orbs, spr::orbs::blurRing), p.x, p.y, 0, p.sc * r[3], p.sc * r[3], 2, t, z); }
                additive(false); break; }
            case 23: case 24: case 26: case 27: case 28: case 29: {   // the stances' sprites, additive
                if (p.stall > 0) break;
                additive(true);
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                if (p.kind == 23) drawAt(img(g_orbs, spr::orbs::bigBlur), p.x, p.y, p.rot, p.sc, p.sc, 2, t, z);
                else if (p.kind == 24) drawAt(img(g_orbs, spr::orbs::glowSpark), p.x, p.y + p.vy, p.rot, p.sc * 0.8f, 0.1f + (p.d0 - p.d) * 2 * p.sc, 2, t, z);
                else if (p.kind == 26) drawAt(img(g_orbs, spr::orbs::eye0 + p.up), p.x, p.y + p.vy, p.rot, p.sc, p.sc, 2, t, z);
                else if (p.kind == 27) drawAt(img(g_orbs, spr::orbs::strikeLine), hbX(&c->player) + p.x, p.y, p.rot, p.sc * frand(2.9f, 3.1f), p.sc * frand(0.95f, 1.05f), 2, t, z);
                else if (p.kind == 28) drawAt(img(g_orbs, spr::orbs::strikeLine), p.x, p.y, p.rot, p.sc, p.sc, 2, t, z);
                else { const float j = frand(-0.08f, 0.08f); drawAt(img(g_orbs, spr::orbs::blurDot), p.x, p.y, p.rot, p.sc + j, p.sc + j, 2, t, z); }
                additive(false); break; }
            case 25: {               // FROST_ACTIVATE_VFX_1 drawn 25 x 128 from its 64 px, about (32, 32), additive
                additive(true);
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                const float sx = p.sc * 25 / 64, sy = (p.sc + (p.d0 / 2 * 0.4f - p.d)) * 2;
                const float ra = p.rot * 3.14159265f / 180, ox = (12.5f - 32) * p.sc, oy = (64 - 32) * (sy / 2);
                drawAt(img(g_orbs, spr::orbs::f1), p.x + ox * std::cos(ra) - oy * std::sin(ra), p.y + ox * std::sin(ra) + oy * std::cos(ra), p.rot, sx, sy, 2, t, z);
                additive(false); break; }
            case 30: {               // CRYSTAL_IMPACT twice, additive: the alt colour at 1.1, the colour at 0.9
                additive(true);
                C2D_ImageTint t2 = tint(p.r2, p.g2, p.b2, p.a), t1 = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_orbs, spr::orbs::blurRing), p.x, p.y, 0, p.sc * 1.1f, p.sc * 1.1f, 2, t2, z);
                drawAt(img(g_orbs, spr::orbs::blurRing), p.x, p.y, 0, p.sc * 0.9f, p.sc * 0.9f, 2, t1, z + 0.0002f);
                additive(false); break; }
            case 31: case 39: {      // a power's 128 px icon, additive: curiosity (67 x 88) at 1x, omega (88 x 84) twice at 2.9-3.1x
                C2D_Image im = img(g_sheet, powerIconBig(powerIcon(p.kind == 31 ? "Curiosity" : "OmegaPower")));
                const float k0 = (p.kind == 31 ? 88 : 84) * kGame / im.subtex->height;
                additive(true); C2D_ImageTint t; C2D_AlphaImageTint(&t, std::max(0.0f, std::min(1.0f, p.a)));   // its own colours
                for (int n = p.kind == 31 ? 1 : 2; n > 0; n--) {
                    const float sx = p.kind == 31 ? 1 : frand(2.9f, 3.1f), sy = p.kind == 31 ? 1 : frand(2.9f, 3.1f);
                    drawCentred(im, gx(p.x), gy(p.y), z, 0, &t, sx * k0, sy * k0);
                }
                additive(false); break; }
            case 32: {               // WHITE_RING (116 px) twice, the second half a turn on, additive
                C2D_Image im = img(g_sheet, spr::vfx_white_ring); const float k0 = 116 * kGame / im.subtex->width;
                additive(true); C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                for (int n = 0; n < 2; n++) drawCentred(im, gx(p.x), gy(p.y), z, -(p.rot + 180 * n) * 3.14159265f / 180, &t, (p.sc + frand(-0.05f, 0.05f)) * k0, (p.sc + frand(-0.05f, 0.05f)) * k0);
                additive(false); break; }
            case 33: {               // EYE_ANIM_0-6 twice at 3x, additive
                additive(true); C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                for (int n = 0; n < 2; n++) drawAt(img(g_orbs, spr::orbs::eye0 + p.up), p.x, p.y, 0, 3 * frand(0.98f, 1.02f), 3 * frand(0.97f, 1.03f), 2, t, z);
                additive(false); break; }
            case 34: {
                additive(true); C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_ghost, p.spr), p.x, p.y, p.rot, p.sc + frand(-0.05f, 0.05f), p.sc + frand(-0.05f, 0.05f), 1 / kGame, t, z);
                additive(false); break; }
            case 35: {               // GLOW_SPARK across its path
                additive(true); C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_orbs, spr::orbs::glowSpark), p.x, p.y, p.rot + p.floor + frand(-5, 5), p.sc + frand(-0.08f, 0.08f), p.sc + p.sc2 + frand(-0.08f, 0.08f), 2, t, z);
                additive(false); break; }
            case 36: {               // POWER_UP_1, 0.7 x 0.4, additive
                additive(true); C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_ghost, spr::ghost::empowerCircle1), p.x, p.y + p.speed, p.rot, 0.7f, 0.4f, 1, t, z);
                additive(false); break; }
            case 37: {               // DAGGER_STREAK at (s, 1.5 s), then additive at 0.75 s
                C2D_Image im = img(g_ghost, spr::ghost::streak); C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(im, p.x, p.y, p.rot, p.sc, p.sc * 1.5f, 1, t, z);
                additive(true); drawAt(im, p.x, p.y, p.rot, p.sc * 0.75f, p.sc * 0.75f, 1, t, z + 0.0002f); additive(false); break; }
            case 38: {               // Judgment's EXTENDED_DESCRIPTION[0], growing 2.25 -> 2.5, then again additive
                const char* s = "JUDGED"; for (auto& cd : spr::kCardDescs) if (!std::strcmp(cd.id, "Judgement")) s = cd.ext[0];
                const float k = (2.5f - p.d / 4 + frand(0, 0.05f)) * 0.5f; const u32 col = C(255, 255, 255, (u8)(255 * p.a));
                drawTextInkCentred(F_BIG, s, gx(p.x), gy(p.y), z, col, k);
                additive(true); drawTextInkCentred(F_BIG, s, gx(p.x), gy(p.y), z + 0.0002f, col, k * 1.02f, false); additive(false); break; }
            case 40: {               // COPPER_COIN_1 / 2
                C2D_ImageTint t; C2D_AlphaImageTint(&t, 1);
                drawAt(img(g_event, p.spr ? spr::ev::coin2 : spr::ev::coin1), p.x, p.y, p.rot, 1, 1, 0.45f / kGame, t, z); break; }
            case 41: {               // SPOTLIGHT_VFX stretched from the left edge to drawX + 2 hb_w, additive, (1, 1, 0.8)
                C2D_Image im = img(g_ghost, spr::ghost::spotlight); const float w = creatureX(&c->player) + 440 * kGame;
                additive(true); C2D_ImageTint t = tint(1, 1, 0.8f, p.a);
                drawCentred(im, w / 2, 120, z, 0, &t, w / im.subtex->width, 240.0f / im.subtex->height);
                additive(false); break; }
            case 19: {               // DECK_GLOW_1, squashed to 0.54 high
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(img(g_sheet, spr::vfx_p1), p.x, p.y, p.rot, p.sc, p.sc * 0.54f, 1 / kGame, t, z);
                break; }
            case 13: {               // additive: the trail (POWER_UP_2, growing toward the head, a third of the alpha), the flask twice
                additive(true);
                C2D_ImageTint tt = tint(0.4f, 1, 1, p.a / 3);
                for (size_t i = 5; i < p.cps.size(); i++)   // POWER_UP_2 stretched to the flask's packed size (76 x 88; its own 39 x 39)
                    drawAt(img(g_ghost, spr::ghost::empowerCircle2), p.cps[i].first, p.cps[i].second, p.rot, i / 40.0f * 76 / 39, i / 40.0f * 88 / 39, 1, tt, z);
                C2D_ImageTint ft = tint(p.r, p.g, p.b, p.a);
                for (int k = 0; k < 2; k++) drawAt(img(g_ghost, spr::ghost::flask), p.x, p.y, p.rot, 1, 1, 1, ft, z + 0.0002f);
                additive(false); break; }
            case 11: case 12: {      // CHARTREUSE at (s, 1.5 s), then additive at 0.75 s
                C2D_Image im = img(g_ghost, spr::ghost::streak);
                const float w = 724, ra = p.rot * 3.14159265f / 180;
                float cx = p.x, cy = p.y;
                if (p.kind == 12) {  // origin (0.85 w, h / 2): the centre is 0.35 w x scale behind the pivot, along the angle
                    const float px = p.tx + 0.35f * w;
                    cx = px - 0.35f * w * p.sc * std::cos(ra); cy = p.y - 0.35f * w * p.sc * std::sin(ra);
                }
                C2D_ImageTint t = tint(p.r, p.g, p.b, p.a);
                drawAt(im, cx, cy, p.rot, p.sc, p.sc * 1.5f, 1, t, z);
                additive(true);
                drawAt(im, cx, cy, p.rot, p.sc * 0.75f, p.sc * 0.75f, 1, t, z + 0.0002f);
                additive(false); break; }
            }
        }
        soft(false);
    }
    void explodeAt(float sx, float sy) {   // ExplosionSmallEffect: a dark smoke puff and 12 smoking embers at the hitbox centre
        sfx::play("ATTACK_FIRE", 1, 1 + frand(-0.2f, -0.1f));
        for (int i = 0; i < 10; i++) {
            Mvfx q{}; q.kind = 8; q.spr = (std::rand() & 1) ? spr::vfx_smoke_l : spr::vfx_smoke_s; q.t = q.dur = frand(0.8f, 1.2f);
            q.sc2 = frand(0.6f, 1.2f); q.x = sx + frand(-30, 30) * kGame; q.y = sy + frand(-30, 30) * kGame; q.rot = frand(0, 360);
            q.av = frand(-100, 100); q.vy = frand(0.5f, 1.5f) * kGame; q.r = q.g = q.b = frand(0.05f, 0.15f); mvfx.push_back(q);
        }
        for (int i = 0; i < 12; i++) {
            Mvfx q{}; q.kind = 9; q.t = q.dur = frand(0.6f, 1.2f); q.x = sx + frand(-50, 50) * kGame; q.y = sy + frand(-50, 50) * kGame;
            q.vx = frand(-60, 60) * kGame; q.vy = -frand(150, 300) * kGame; q.sc = frand(0.4f, 0.8f);
            q.r = 1; q.g = frand(0.4f, 0.7f); q.b = 0.1f; mvfx.push_back(q);
        }
        Mvfx f{}; f.kind = 0; f.spr = spr::atk_fire; f.t = f.dur = 0.6f; f.x = sx; f.y = sy; mvfx.push_back(f);
    }
    void startVfx(const Creature* src, Vfx v) {
        if (endingVfx(src, v, vfxExtra)) return;
        const Creature* p = &c->player;
        float sx = creatureX(src), sy = hbCY(src), px = creatureX(p), py = hbCY(p);
        Mvfx m{};
        if ((v >= Vfx::WeightyImpact && v < Vfx::FlameBarrier) || v == Vfx::DaggerSpray || v == Vfx::ThrowDagger || v == Vfx::PotionBounce || v == Vfx::Adrenaline || v == Vfx::DieDieDie || v == Vfx::GrandFinale || v == Vfx::FlyingOrb || v == Vfx::Claw ||
            v == Vfx::Blizzard || v == Vfx::RainbowCard || v == Vfx::Scrape || v == Vfx::RipAndTear || v >= Vfx::EmptyStance) { startCardVfx(src, v, vfxExtra); return; }
        // ShockWaveEffect: 40 BlurWaveEffects. ADDITIVE: each colour a little off (g - 0.1, b - 0.2 at most); CHAOTIC: a
        // HIGH / SHORT screen shake, the colour as given, and BlurWaveChaoticEffect's wilder jitter as it draws
        auto wave = [&](float r, float g, float b, float lo, float hi, bool chaotic = false) {
            float speed = frand(lo, hi);
            if (chaotic) screenShake(100, 0.3f);
            for (int i = 0; i < 40; i++) {
                Mvfx w{}; w.kind = 4; w.t = w.dur = 2; w.x = sx; w.y = sy; w.stall = frand(0, 0.3f); w.rot = frand(0, 360);
                w.sc = frand(0.5f, 0.9f); w.vx = w.sc2 = speed; w.r = r; w.chaos = chaotic;
                w.g = chaotic ? g : g - frand(0, 0.1f); w.b = chaotic ? b : std::max(0.0f, b - frand(0, 0.2f));
                mvfx.push_back(w);
            }
        };
        auto flash = [&](float r, float g, float b, float dur) { Mvfx f{}; f.kind = 3; f.t = f.dur = dur; f.r = r; f.g = g; f.b = b; mvfx.push_back(f); };
        switch (v) {
        default: break;
        case Vfx::ShockWaveOrange: wave(1, 0.647f, 0, 1000, 1200, true); break;      // Rage: (ORANGE, CHAOTIC)
        case Vfx::ShockWaveGreen: wave(0.498f, 1, 0, 1000, 1200, true); break;       // Piercing Wail, Nemesis: (GREEN_TEXT_COLOR, CHAOTIC)
        case Vfx::ShockWaveBlue: wave(0.529f, 0.808f, 0.922f, 1000, 1200, true); break;   // Time Eater: (BLUE_TEXT_COLOR, CHAOTIC)
        case Vfx::ShockWaveDark: wave(0.1f, 0.0f, 0.2f, 1000, 1200, true); break;    // Awakened One's Dark Echo (CHAOTIC)
        case Vfx::ShockWavePurple: wave(0.3f, 0.2f, 0.4f, 1000, 1200, true); break;  // and its rebirth (CHAOTIC)
        case Vfx::TimeWarp:                                                          // TimeWarpPower: its sound twice, a GOLD border
            sfx::playVar("POWER_TIME_WARP", 0.05f); sfx::playVar("POWER_TIME_WARP", 0.05f); flash(1, 0.84f, 0, 1); break;            // Nemesis: (GREEN_TEXT_COLOR, CHAOTIC)         // Rage: ShockWaveEffect(ORANGE, CHAOTIC)
        case Vfx::ShockWaveRed: wave(1, 0.396f, 0.388f, 1000, 1200); break;          // Warcry: (RED_TEXT_COLOR, ADDITIVE)
        case Vfx::Intimidate: wave(1, 0.96f, 0.98f, 500, 700); break;                // IntimidateEffect: CREAM WobblyLines for 1 s
        case Vfx::BorderLongMagenta: flash(1, 0, 1, 2); break;
        case Vfx::BorderLongGray: flash(0.75f, 0.75f, 0.75f, 2); break;                // BorderLongFlashEffect(LIGHT_GRAY), 2 s (Die Die Die)
        case Vfx::ShakeMedHigh: screenShake(100, 0.5f); break;
        case Vfx::ShakeMedShort: screenShake(50, 0.3f); break;                         // ShakeScreenAction(MED, SHORT)                         // ShakeScreenAction(MED, HIGH)                       // BorderLongFlashEffect(MAGENTA), 2 s
        case Vfx::GoldenSlash: {     // GoldenSlashEffect: the Champ's AnimatedSlashEffect in GOLD at the player -+ 60 (extra 0 diagonal, 1 / 2 vertical)
            sfx::play("ATTACK_IRON_2", 1, 0.6f); sfx::play("ATTACK_HEAVY", 1, 0.6f);
            const float X = hbX(p) + (vfxExtra == 2 ? 60 : -60), Y = hbY(p);
            if (vfxExtra) cardSlash(X, Y - 30, 0, -500, 180, 5, 1, 0.843f, 0, 1, 0.843f, 0);
            else cardSlash(X, Y - 30, -500, -500, 135, 4, 1, 0.843f, 0, 1, 0.843f, 0);
            break; }
        case Vfx::LaserBeam:         // LaserBeamEffect: laserThick from 60 over the hitbox centre at 186-189 deg for 2 s,
            flash(0.53f, 0.81f, 0.92f, 2); sfx::play("ATTACK_MAGIC_BEAM"); rumble(2);   // BorderLongFlashEffect(SKY), a rumble
            m.kind = 21; m.t = m.dur = 2; m.x = sx; m.y = sy - 60 * kGame; mvfx.push_back(m); break;
        case Vfx::MindBlast:         // MindblastEffect: BorderLongFlashEffect(SKY), the short beam sound, a 2 s rumble; laserThick
            flash(0.53f, 0.81f, 0.92f, 2); sfx::play("ATTACK_MAGIC_BEAM_SHORT"); rumble(2);   // rightward from the dialog point for 1 s
            m.kind = 21; m.vx = 1; m.t = m.dur = 1; m.x = px; m.y = creatureFloor(p) - 220 * kGame; mvfx.push_back(m); break;
        case Vfx::CollectorCurse: {  // CollectorCurseEffect: ATTACK_HEAVY, RoomTintEffect(BLACK, 0.8), BorderLongFlashEffect(1, 0, 1, 0.7),
            sfx::play("ATTACK_HEAVY", 1, 0.5f); flash(0.7f, 0, 0.7f, 2);              // then 13 CollectorStakeEffects 0.04 s apart
            Mvfx tn{}; tn.kind = 22; tn.t = tn.dur = 2; tn.sc = 0.8f; tn.behind = true; mvfx.push_back(tn);
            for (int k = 0; k < 13; k++) {
                const float tx = px + frand(-50, 50) * kGame, ty = py - frand(-60, 60) * kGame;   // the stake's target (its centre)
                const float ra = frand(-50, 230) * 3.14159265f / 180, dxg = std::cos(ra) * frand(200, 600), dyg = std::sin(ra) * frand(200, 500);
                Mvfx q{}; q.kind = 23; q.dur = 1; q.t = 1 + k * 0.04f;
                q.x2 = tx; q.y2 = ty; q.vx = tx + dxg * kGame; q.vy = ty - dyg * kGame; q.x = q.vx; q.y = q.vy;
                q.sc2 = frand(0.4f, 1.1f);                                                      // targetScale
                q.av = std::atan2(-dyg, -dxg) * 180 / 3.14159265f + 90;                        // targetAngle (game degrees)
                q.stall = frand(0, 360); q.rot = q.stall;                                       // startingAngle
                q.r = frand(0.5f, 1); q.g = frand(0, 0.4f); q.b = frand(0.5f, 1);
                mvfx.push_back(q);
            }
            break; }
        case Vfx::Offering: {                                                        // OfferingEffect: 5 blood drops 0.3 s apart
            CEmit e{}; e.kind = 8; e.x = px / kGame; e.y = (240 - py) / kGame; cemits.push_back(e); break; }
        case Vfx::FlameBarrier: {                                                    // FlameBarrierEffect: an arc of torch fire, 0.5 s
            sfx::playVar("ATTACK_FLAME_BARRIER", 0.05f); flash(1, 1, 0.1f, 1); flash(1, 0.4f, 0.1f, 2);
            CEmit e{}; e.kind = 7; e.x = px / kGame; e.y = (240 - py) / kGame; e.t = 0.5f; cemits.push_back(e);   // the arc, frame by frame
            break; }
        case Vfx::Bite:                // BiteEffect at the player: jaws close and open over 1 s, additive (0.7, 0.9, 1)
            m.kind = 1; m.t = m.dur = 1; m.x = px; m.y = py; m.r = 0.7f; m.g = 0.9f; m.b = 1;
            if (vfxExtra == 1) { m.r = 1; m.g = 0.84f; m.b = 0; m.x += frand(-25, 25) * kGame; m.y += frand(-25, 25) * kGame; }   // Color.GOLD, +-25 (Shelled Parasite)
            else if (vfxExtra == 3) { m.r = 0.53f; m.g = 0.81f; m.b = 0.92f; m.x += frand(-50, 50) * kGame; m.y += frand(-50, 50) * kGame; }   // Color.SKY, +-50 (Maw)
            else if (vfxExtra == 4) { m.r = 1; m.g = 0.647f; m.b = 0; m.x += frand(-50, 50) * kGame; m.y += frand(-50, 50) * kGame; }   // Color.ORANGE, +-50 (Reptomancer)
            else if (vfxExtra == 2) { m.r = 0.5f; m.g = 1; m.b = 0; m.x += frand(-50, 50) * kGame; m.y += frand(-50, 50) * kGame; }   // CHARTREUSE, +-50 (Snake Plant, Snecko)
            else if (vfxExtra == 5) { m.r = 0.937f; m.g = 0.784f; m.b = 0.318f; m.x = sx; m.y = sy + 40 * kGame; }   // the Bite card: on its target, 40 below, GOLD_COLOR
            mvfx.push_back(m); break;
        case Vfx::SmallLaser:          // SmallLaserEffect: player -> Sentry, 0.5 s, cyan with a blue core
            m.kind = 2; m.t = m.dur = 0.5f; m.x = px; m.y = py; m.x2 = sx; m.y2 = sy; mvfx.push_back(m); break;
        case Vfx::SweepingBeam:        // SweepingBeamEffect: laserThin from (hb.cX + 40, hb.cY + 50), its end sweeping from
            // mid-screen to the right edge along the floor (dX = W - W / 2 * pow3Out(duration)), the SmallLaser's colours and fade
            m.kind = 2; m.t = m.dur = 0.5f; m.x = px + 40 * kGame; m.y = py - 50 * kGame; m.sc2 = 1; mvfx.push_back(m); break;
        case Vfx::BorderFlashSky:      // BorderFlashEffect(Color.SKY), additive, 1 s
            m.kind = 3; m.t = m.dur = 1; m.r = 0.53f; m.g = 0.81f; m.b = 0.92f; mvfx.push_back(m); break;
        case Vfx::ShockWaveRoyal: {    // ShockWaveEffect ADDITIVE: 40 BlurWaveAdditiveEffects
            float speed = frand(1000, 1200);
            for (int i = 0; i < 40; i++) {
                Mvfx w{}; w.kind = 4; w.t = w.dur = 2; w.x = sx; w.y = sy; w.stall = frand(0, 0.3f); w.rot = frand(0, 360);
                w.sc = frand(0.5f, 0.9f); w.vx = w.sc2 = speed; w.r = 0.255f; w.g = 0.412f - frand(0, 0.1f); w.b = 0.882f - frand(0, 0.2f);
                mvfx.push_back(w);
            }
            break; }
        case Vfx::Web: {               // WebEffect: line pairs at 0, 0.1, 0.2 s from beside the louse; particles on the player
            float wx = sx - 70 * kGame, wy = sy - 10 * kGame;
            for (int i = 0; i < 6; i++) {
                Mvfx l{}; l.kind = 5; l.dur = 1; l.t = 1 + 0.1f * (i / 2); l.x = wx + frand(-20, 20) * kGame; l.y = wy + frand(-10, 10) * kGame;
                l.rot = frand(170, 185); l.sc = frand(0.8f, 1.0f); mvfx.push_back(l);
            }
            const float off[3][3] = {{-90, -10, 0}, {70, 80, 0.2f}, {30, -100, 0.4f}};
            for (auto& o : off) { Mvfx q{}; q.kind = 6; q.dur = 1; q.t = 1 + o[2]; q.x = px + o[0] * kGame; q.y = py - o[1] * kGame; mvfx.push_back(q); }
            break; }
        case Vfx::Entangle:            // EntangleEffect: a web flies from beside the Slaver onto the player, swelling 1 -> 5x
            m.kind = 7; m.t = m.dur = 1; m.x = sx - 70 * kGame; m.y = sy - 10 * kGame; m.x2 = px; m.y2 = py; mvfx.push_back(m); break;
        case Vfx::ExplosionSmall: explodeAt(sx, sy); break;   // ExplosionSmallEffect
        case Vfx::Wait: break;
        case Vfx::WeightyImpactGreen:      // WeightyImpactEffect on the player, (0.1, 1, 0.1): falls from the top over 1 s
            m.kind = 13; m.t = m.dur = 1; m.x = px; m.y = py; m.rot = frand(-1, 1); m.r = 0.1f; m.g = 1; m.b = 0.1f; m.stall = 0; m.sc = 1; mvfx.push_back(m); break;
        case Vfx::ShakeLowLong: screenShake(20, 1.0f); break;   // ShakeScreenAction(LONG, LOW)
        case Vfx::IntenseZoom: {           // IntenseZoomEffect(hb centre, gold): a gold BorderFlashEffect and 10 IntenseZoomParticles
            m.kind = 3; m.t = m.dur = 1; m.r = 0.94f; m.g = 0.78f; m.b = 0.32f;
            if (vfxExtra == 1) m.r = m.g = m.b = 0;   // isBlack (the Awakened One's rebirth)
            mvfx.push_back(m);
            for (int i = 0; i < 10; i++) {
                Mvfx z{}; z.kind = 14; z.t = z.dur = 1.5f; z.x = sx; z.y = sy; z.spr = spr::ghost::cone8 + std::rand() % 3; z.stall = 0; mvfx.push_back(z);
            }
            break; }
        case Vfx::Cleave: {                // CleaveEffect(): 70% across, over the enemies (the player's cards); CleaveEffect(true): 30%,
            // over the player (a monster's: the Guardian); 100 px over the floor, drifting right
            Mvfx q{}; q.kind = 15; q.stall = frand(0, 0.2f); q.t = q.dur = 0.45f + q.stall; q.y = 180 - 100 * kGame;   // (the port's floor line)
            q.x = 1920 * (src == p ? 0.7f : 0.3f) * kGame;
            q.sc = 1.2f; q.rot = frand(-5, 1); mvfx.push_back(q); break; }
        case Vfx::BorderFlashChartreuse:   // BorderFlashEffect(Color.CHARTREUSE)
            m.kind = 3; m.t = m.dur = 1; m.r = 0.5f; m.g = 1; m.b = 0; mvfx.push_back(m); break;
        case Vfx::GhostIgnite:             // GhostIgniteEffect at the player's hitbox centre +- 120
            ghostIgnite(px / kGame + frand(-120, 120), (240 - py) / kGame + frand(-120, 120)); break;
        case Vfx::Fireball:                // FireballEffect: the ghost's centre -> the player's +- 20, 0.5 s
            fireballs.push_back({sx / kGame, (240 - sy) / kGame, px / kGame + frand(-20, 20), (240 - py) / kGame + frand(-20, 20), 0.5f, 0});
            break;
        case Vfx::ScreenOnFire:            // ScreenOnFireEffect: BorderLongFlashEffect(FIREBRICK), 8 GiantFires every 0.05 s, 3 s
            m.kind = 3; m.t = m.dur = 2; m.r = 0.7f; m.g = 0.13f; m.b = 0.13f; mvfx.push_back(m);
            sfx::play("GHOST_FLAMES"); screenFireT = 3; screenFireTimer = 0; break;
        case Vfx::Inflame:                 // InflameEffect: 75 FlameParticleEffects and 20 ExhaustEmberEffects at its centre
            sfx::play("ATTACK_FIRE");
            for (int i = 0; i < 75; i++) gparts.push_back(flameParticle(sx / kGame, (240 - sy) / kGame));
            for (int i = 0; i < 20; i++) gparts.push_back(ember(sx / kGame, (240 - sy) / kGame));
            break;
        case Vfx::SmokeBomb:           // SmokeBombEffect: ATTACK_WHIFF_2 and 90 SmokeBlurEffects at the creature (the
            sfx::play("ATTACK_WHIFF_2"); appearT = 0.2f;   // Looter, or the player's Smoke Bomb), APPEAR when its 0.2 s ends
            if (src == p && c->player.isEscaping) playerEscapeT = 0;   // use(): flipHorizontal, escapeTimer 2.5, same frame
            for (int i = 0; i < 90; i++) {
                Mvfx q{}; q.kind = 8; bool big = std::rand() & 1;
                q.spr = big ? spr::vfx_smoke_l : spr::vfx_smoke_s; q.t = q.dur = frand(2, 2.5f); q.sc2 = big ? frand(0.8f, 2.2f) : frand(0.8f, 1.2f);
                q.x = sx + frand(-180, 150) * kGame; q.y = sy - frand(-240, 150) * kGame; q.rot = frand(0, 360); q.av = frand(-250, 250);
                q.vy = frand(1, 5) * kGame; q.r = frand(0.5f, 0.6f); q.g = q.r + frand(0, 0.2f); q.b = 0.2f;
                mvfx.push_back(q);
            }
            break;
        }
    }
    float appearT = -1;                  // SmokeBombEffect's 0.2 s, then APPEAR
    void tickMvfx() {
        const float dt = 1.0f / 60;
        if (appearT >= 0 && (appearT -= dt) < 0) sfx::play("APPEAR");
        tickShake();
        std::vector<Mvfx> spawn;
        bossFires(dt);
        for (size_t i = 0; i < mvfx.size();) {
            Mvfx& m = mvfx[i];
            if (m.kind >= 20 && m.t > m.dur) { m.t -= dt; i++; continue; }   // staggered: not started yet
            if (m.kind == 20) { m.x += m.vx * dt; m.y += m.vy * dt; }
            else if (m.kind == 23) {                     // CollectorStakeEffect.update (d: duration, 1 -> 0)
                const float d = m.t;
                m.rot = m.av + (m.stall - m.av) * ease::elasticIn(d);
                if (d > 0.5f) { m.sc = m.sc2 + 9 * m.sc2 * ease::elasticIn((d - 0.5f) * 2); m.zz = 0.6f - 0.6f * ease::fade((d - 0.5f) * 2); }
                else { float k = ease::exp10Out(d * 2); m.x = m.x2 + (m.vx - m.x2) * k; m.y = m.y2 + (m.vy - m.y2) * k; }
                if (d < 0.05f && !m.trailN) {            // AdditiveSlashImpactEffect at the target, the stake's colour (once)
                    m.trailN = 1;
                    Mvfx q{}; q.kind = 24; q.t = q.dur = 0.4f; q.x = m.x2; q.y = m.y2; q.sc2 = frand(3, 5); q.rot = frand(0, 360);
                    q.r = m.r; q.g = m.g; q.b = m.b; spawn.push_back(q);
                }
                if (d - dt < 0) { screenShake(50, 0.3f, std::rand() & 1); sfx::playVar("ATTACK_FAST", 0.2f); }
            }
            if (m.kind == 13 && m.t < 0.2f && m.stall == 0) {   // WeightyImpactEffect's impact (once, the last 0.2 s)
                m.stall = 1;
                Mvfx f{}; f.kind = 3; f.t = f.dur = 1; f.r = 1; f.g = 0.647f; f.b = 0; spawn.push_back(f);   // BorderFlashEffect(ORANGE)
                screenShake(100, 0.5f, true);                                                                 // HIGH, MED, vertical
                const float ix = m.x, iy = weightyY(m) - 251 / 2.0f * kGame;   // (this.x, this.y) + packedWidth / 2
                for (int k = 0; k < 5; k++) {
                    Mvfx q{}; q.kind = 11; q.t = q.dur = frand(0.8f, 1.1f); q.x = ix; q.y = iy; q.spr = spr::vfx_strikeLine3;
                    q.sc2 = frand(400, 900); q.vx = q.sc2; q.rot = frand(0, 360); q.av = frand(5, 30); q.stall = frand(-20, 20);
                    q.r = 0.855f; q.g = 0.647f; q.b = 0.125f; spawn.push_back(q);
                }
                for (int k = 0; k < 30; k++)       // UpgradeShineParticleEffect: in game px, y up (x2, y2), falling to a floor
                    spawn.push_back(shineSpark(ix / kGame + frand(-100, 100), (240 - weightyY(m)) / kGame + frand(-50, 120) + 85));
            }
            if (m.kind == 4) {
                if (m.stall > 0) { m.stall -= dt; i++; continue; }
                float rad = m.rot * 3.14159265f / 180;
                m.x += std::cos(rad) * m.vx * dt * kGame; m.y -= std::sin(rad) * m.vx * dt * kGame;
                m.vx = ease::lerp(m.sc2, 2000, ease::fade(1 - m.t / 2));   // speedStart -> 2000 px/s
                m.sc *= 1 + dt * 2;
            } else if (m.kind == 10 || m.kind == 12) {   // impact lines: speed drops 1 px a frame
                m.sc -= 1; if (m.sc < 0) m.sc = 0;
                m.x += m.vx * m.sc * kGame; m.y -= m.vy * m.sc * kGame;
            } else if (m.kind == 11) {                // curls: slowing, waving
                float rad = m.rot * 3.14159265f / 180;
                m.x += std::cos(rad) * m.vx * dt * kGame; m.y -= std::sin(rad) * m.vx * dt * kGame;
                m.vx = ease::lerp(m.sc2, 0.3f, ease::pow2Out(1 - m.t / m.dur));
                m.rot += std::cos(m.t * m.stall) * m.av;
                if (m.trailN < 8) m.trailN++;
                for (int k = m.trailN - 1; k > 0; k--) { m.trail[k][0] = m.trail[k - 1][0]; m.trail[k][1] = m.trail[k - 1][1]; }
                m.trail[0][0] = m.x; m.trail[0][1] = m.y;
            } else if (m.kind == 9) {                // embers: thrown up, falling back, slowing
                m.x += m.vx * dt; m.y += m.vy * dt; m.vy += 400 * kGame * dt; m.vx *= 0.97f;
            } else if (m.kind == 8) {
                m.x += frand(-2, 2) * kGame + m.vy; m.y -= frand(-2, 2) * kGame + m.vy; m.rot += m.av * dt;
            } else if (m.kind == 13) {
                m.sc += dt;                                    // this.scale += dt (from 1)
            } else if (m.kind == 14) {                      // IntenseZoomParticle: re-rolled every 0-0.05 s
                if ((m.av -= dt) < 0) {
                    m.rot = frand(0, 360); m.sc = frand(200, 600) * (2 - m.t); m.sc2 = frand(1, 1.3f); m.vx = frand(0.9f, 1.2f);
                    m.r = frand(0.2f, 0.7f) * ease::pow2Out(m.t / 1.5f); m.av = frand(0, 0.05f);
                }
            } else if (m.kind == 15) {                      // CleaveEffect: a stall, then drifting right
                if (m.stall > 0) { m.stall -= dt; i++; continue; }
                m.x += 100 * kGame * dt; m.rot += frand(-0.5f, 0.5f); m.sc += 0.005f;
            } else if (m.kind == 17) {                      // CardPoofParticle: a delay, then drifting, turning, swelling
                if (m.stall > 0) { m.stall -= dt; i++; continue; }
                m.rot += m.av * dt; m.x += m.vx * dt; m.y += m.vy * dt; m.sc += dt * 5;
            } else if (m.kind == 19) {                      // FastSmoke: rising, slowing; killed 0.1 s in (fading, swelling 5/s)
                float e = m.dur - m.t;
                m.x += m.vx * dt; m.y -= m.vy * dt; m.vy = std::max(0.0f, m.vy - dt * m.x2); m.rot += m.vx / kGame * 2 * dt;
                if (e > 0.1f) m.y2 += 5 * dt;
            } else if (m.kind == 18) {                      // UpgradeHammerImprintEffect: slowly growing; the glow (1.7 - t)^3
                m.sc += dt / 20;
            } else if (m.kind == 16) {
                m.vy -= 3000 / m.sc * dt; m.x2 += m.vx * dt; m.y2 += m.vy * dt;
                if (m.y2 < m.sc2) { m.vy = -m.vy * 0.75f; m.y2 = m.sc2 + 0.1f; m.vx *= 1.1f; }
            }
            if (m.kind == 1 && m.dur - m.t > 0.3f && m.av == 0) { m.av = 1; sfx::playVar("EVENT_VAMP_BITE", 0.05f); }   // BiteEffect, 0.3 s in
            m.t -= dt;
            if (m.t < 0) {
                if (m.kind == 13) sfx::play("ATTACK_IRON_2", 1, 0.5f);   // WeightyImpactEffect, when done
                mvfx.erase(mvfx.begin() + i);
            } else i++;
        }
        for (auto& q : spawn) mvfx.push_back(q);
    }
    Mvfx shineSpark(float x, float y, bool top = false) {   // UpgradeShineParticleEffect at (x, y) game px, y up
        Mvfx q{}; q.kind = 16; q.t = q.dur = frand(0.5f, 1); q.x2 = x; q.y2 = y; q.av = top ? 1 : 0;
        q.trailN = std::rand() & 1; q.spr = q.trailN ? spr::ghost::glowSpark2 : spr::vfx_strikeLine2;
        q.r = frand(0.5f, 1); q.g = frand(0.4f, 0.6f); q.b = frand(0, 0.2f); q.sc = frand(0.5f, 2);
        q.vx = frand(-900, 900); q.vy = frand(-500, 1000); q.sc2 = frand(100, 250);
        return q;
    }
    // WeightyImpactEffect: its y (screen, the art's bottom) eases from the screen top to 180 under the player's centre
    float weightyY(const Mvfx& m) const { return ease::lerp(0, m.y + 180 * kGame, ease::fade(1 - m.t / m.dur)); }   // this.y, screen
    void drawMvfx(bool late = false, bool behind = false) {
        LinearFx lfx;
        const float d2r = -3.14159265f / 180;   // libGDX degrees (counter-clockwise) -> citro2d radians
        if (mvfx.empty()) return;
        soft(true);                             // all of them half-clear (smoke, poofs, flashes): colour-only, as the rest
        drawMvfxPass(late, d2r, behind);
        soft(false);
    }
    void drawMvfxBehind() { drawMvfx(false, true); }
    // sb.setColor multiplies the art by the colour: the effects' tints do too (a replacing tint turned coloured art,
    // Cleave's orange slash and its dark edge, into a white smudge)
    void drawMvfxPass(bool late, const float d2r, bool behind = false) {
        C2D_Flush(); C2D_SetTintMode(C2D_TintMult);
        drawMvfxPassBody(late, d2r, behind);
        C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
    }
    void drawMvfxPassBody(bool late, const float d2r, bool behind) {
        // runs of upgrade sparks share one additive switch: each switch flushes and sets blending, and twenty upgrade
        // shines at once (Mind Bloom) are about 1800 sparks, which overran the GPU command buffer
        bool addOn = false;
        for (auto& m : mvfx) {
            if (m.behind != behind) continue;
            if (!behind && (m.late || m.kind == 3 || roomUi) != late) continue;   // (3, the border flash: topLevelEffects)   // in a room all of them after it (its shade under them, its card's depth over a poof)
            float d = m.t;
            if (d > m.dur) continue;           // not started yet (staggered spawns)
            if ((m.kind == 16) != addOn) { addOn = !addOn; additive(addOn); }
            C2D_ImageTint t;
            auto tintA = [&](float r, float g, float b, float a) { C2D_PlainImageTint(&t, C2D_Color32f(r, g, b, std::max(0.0f, std::min(1.0f, a))), 1); };
            switch (m.kind) {
            case 20: {                          // the ghost-orb fires: additive CHARTREUSE, 128 px at sc (x stretched)
                tintA(m.r, m.g, m.b, d * m.av);
                const float sx = (m.sc2 < 0 ? frand(1.05f, 1.1f) : m.sc2) * m.sc * kGame * m.rot, sy = m.sc * kGame;
                additive(true);
                C2D_DrawImageAtRotated(img(g_ghost, m.spr), m.x, m.y, 0.743f, 0, &t, sx, sy);
                additive(false);
                break; }
            case 21: {                          // LaserBeamEffect: two wide (0.5, 0.7, 1) passes, two thin CYAN ones, additive,
                // from the left middle; vx 1: MindblastEffect (1 s, pointing right, the thin ones SKY)
                const bool mb = m.vx > 0; const float h = mb ? 0.5f : 1;
                const float a = d > h ? 1 - (d - h) * (d - h) : 1 - (1 - d) * (1 - d);
                const C2D_Image li = img(g_ghost, spr::ghost::laserThick);
                const float W = li.subtex->width;
                additive(true);
                auto beam = [&](float deg, float sx, float sy, float zz) {      // sx, sy: game scale (the art is packed at 2x)
                    const float ang = deg * d2r, hw = W * sx / 2 / 2;
                    C2D_DrawImageAtRotated(li, m.x + std::cos(ang) * hw, m.y + std::sin(ang) * hw, zz, ang, &t, sx / 2, sy / 2);
                };
                tintA(0.5f, 0.7f, 1, a);
                for (int k = 0; k < 2; k++) beam(mb ? frand(-4, 4) : frand(186, 189), 2 + frand(-0.05f, 0.05f), 1.5f + frand(-0.1f, 0.1f), 0.744f);
                if (mb) tintA(0.529f, 0.808f, 0.922f, a); else tintA(0, 1, 1, a);
                for (int k = 0; k < 2; k++) beam(mb ? frand(-2, 2) : frand(187, 188), 2, 0.5f, 0.7445f);
                additive(false);
                break; }
            case 22: {                          // RoomTintEffect: BLACK at up to sc, behind the creatures
                const float a = d > 1 ? m.sc - m.sc * ease::fade((d - 1) / 2) : m.sc * ease::fade(d);
                C2D_DrawRectSolid(-8, 0, 0.305f, 416, 240, C2D_Color32f(0, 0, 0, std::max(0.0f, std::min(1.0f, a))));   // under the top panel
                break; }
            case 23: {                          // CollectorStakeEffect: additive, two jittered draws
                tintA(m.r, m.g, m.b, m.zz);                  // zz: the stake's colour.a (0 -> 0.6)
                const C2D_Image si = img(g_ghost, spr::ghost::stake);
                additive(true);
                for (int k = 0; k < 2; k++) {
                    const float j1 = k ? frand(0.9f, 1.1f) : frand(1, 1.2f), j2 = k ? frand(0.9f, 1.1f) : frand(1, 1.2f);
                    C2D_DrawImageAtRotated(si, m.x, m.y, 0.746f, m.rot * d2r, &t, m.sc * j1 / 2, m.sc * j2 / 2);
                }
                additive(false);
                break; }
            case 24: {                          // AdditiveSlashImpactEffect: a cross of impactLineThick, swelling then shrinking
                const float u = d > 0.2f ? (d - 0.2f) * 5 : d * 5, k = ease::fade(u);
                const float a = 0.8f * k, sc = 0.01f + (m.sc2 - 0.01f) * k;
                tintA(m.r, m.g, m.b, a);
                const C2D_Image ii = img(g_ghost, spr::ghost::impactLineThick);
                additive(true);
                C2D_DrawImageAtRotated(ii, m.x, m.y, 0.747f, m.rot * d2r, &t, sc / 3 / 2, sc / 2);
                C2D_DrawImageAtRotated(ii, m.x, m.y, 0.747f, (m.rot + 90) * d2r, &t, sc / 6 / 2, sc * 0.5f / 2);
                additive(false);
                break; }
            case 0: {                           // FlashAtkImgEffect: solid, fading out over its last 0.3 s
                float a = d < m.dur / 2 ? d / (m.dur / 2) : 1, y = m.y;
                if (m.vy > 0) {                 // SHIELD
                    a = d < 0.2f ? d * 5 : 1 - ease::fade(d * 0.75f / 0.6f);
                    y = ease::lerp(m.y2, m.y2 - 80 * kGame, ease::exp10In(d / 0.6f));
                }
                C2D_AlphaImageTint(&t, a);
                C2D_DrawImageAtRotated(img(g_sheet, m.spr), m.x, y, 0.74f, m.rot * d2r, &t, 1, 1);
                break; }
            case 1: {                           // BiteEffect
                float a, u, yT, yB;
                const float sT = m.y - 150 * kGame, dT = m.y - 65 * kGame, sB = m.y + 100 * kGame, dB = m.y + 25 * kGame;
                if (d > 0.5f) { u = (d - 0.5f) * 2; a = ease::lerp(1, 0, ease::fade(u)); float k = ease::bounceIn(u); yT = ease::lerp(dT, sT, k); yB = ease::lerp(dB, sB, k); }
                else { u = d * 2; a = ease::fade(u); float k = ease::fade(u); yT = ease::lerp(sT, dT, k); yB = ease::lerp(sB, dB, k); }
                tintA(m.r, m.g, m.b, a);
                additive(true);
                const auto& ti = img(g_sheet, spr::vfx_bite_top); const auto& bi = img(g_sheet, spr::vfx_bite_bot);
                float j1 = 1 + frand(-0.05f, 0.05f), j2 = 1 + frand(-0.05f, 0.05f);
                C2D_DrawImageAtRotated(ti, m.x, yT, 0.74f, 0, &t, j1, j1);
                // the game draws the lower jaw at the upper jaw's size
                C2D_DrawImageAtRotated(bi, m.x, yB, 0.74f, 0, &t, j2 * ti.subtex->width / bi.subtex->width, j2 * ti.subtex->height / bi.subtex->height);
                additive(false);
                break; }
            case 2: {                           // SmallLaserEffect
                if (m.sc2 == 1) { m.x2 = (1920 - 960 * ease::pow3Out(d)) * kGame; m.y2 = 180 - 30 * kGame; }   // SweepingBeamEffect's end
                float a = d > 0.25f ? ease::pow2In((0.5f - d) * 4) : ease::bounceIn(d * 4);
                a = std::max(0.0f, std::min(1.0f, a));
                float dx = m.x2 - m.x, dy = m.y2 - m.y, len = std::sqrt(dx * dx + dy * dy), ang = std::atan2(dy, dx);
                const auto& li = img(g_sheet, spr::vfx_laser);
                float sx = len / li.subtex->width, cx = (m.x + m.x2) / 2, cy = (m.y + m.y2) / 2;
                additive(true);
                tintA(0, 1, 1, a);
                C2D_DrawImageAtRotated(li, cx, cy - 10 * kGame, 0.74f, ang, &t, sx * (1 + frand(-0.01f, 0.01f)), 50 * kGame / li.subtex->height);
                tintA(0.3f, 0.3f, 1, a);
                C2D_DrawImageAtRotated(li, cx, cy, 0.741f, ang, &t, sx * (1 + frand(-0.02f, 0.02f)), frand(50, 90) * kGame / li.subtex->height);
                additive(false);
                break; }
            case 3: {                           // BorderFlashEffect
                float e = m.dur - d, a = e < 0.1f * m.dur ? ease::fade(std::max(0.0f, std::min(1.0f, e * 10))) : ease::pow2Out(d / m.dur);   // 2 s: BorderLongFlashEffect
                tintA(m.r, m.g, m.b, a);
                const auto& bi = img(g_sheet, spr::vfx_border_glow);
                additive(true);
                { const float e3 = stereo::on ? 4 : 0; C2D_DrawImageAt(bi, -e3, 0, 0.899f, &t, (400 + 2 * e3) / bi.subtex->width, 240.0f / bi.subtex->height); }
                additive(false);
                break; }
            case 4: {                           // BlurWaveAdditiveEffect
                if (m.stall > 0) break;
                float a = d > 1.5f ? 0.7f * ease::fade((2 - d) * 2) : d < 0.5f ? 0.7f * ease::fade(d * 2) : 0.7f;
                tintA(m.r, m.g, m.b, a);
                const float js = m.chaos ? 0.1f : 0.08f, jr = m.chaos ? 30 : 3;   // BlurWaveChaoticEffect: +-0.1, +-30 degrees
                float j = m.sc + frand(-js, js), j2 = m.sc + frand(-js, js);
                additive(true);
                C2D_DrawImageAtRotated(img(g_sheet, spr::vfx_blur_wave), m.x, m.y, 0.745f, (m.rot + 270 + frand(-jr, jr)) * d2r, &t, j, j2);
                additive(false);
                break; }
            case 5: {                           // WebLineEffect: a stretched line from its start, swaying in length
                float a = d > 0.5f ? ease::lerp(0.8f, 0.01f, ease::fade(d - 0.5f)) : ease::lerp(0.01f, 0.8f, ease::pow5Out(d * 2));
                tintA(1, 1, 1, a);
                const auto& hi = img(g_sheet, spr::vfx_hline);
                float sx = m.sc * 2 * (std::cos(d * 16) / 4 + 1.5f), w = hi.subtex->width * sx, rad = m.rot * d2r;
                float cx = m.x + std::cos(rad) * w / 2, cy = m.y + std::sin(rad) * w / 2;   // origin at the line's left end
                additive(true);
                C2D_DrawImageAtRotated(hi, cx, cy, 0.74f, rad, &t, sx, m.sc);
                additive(false);
                break; }
            case 6: case 7: {                   // WebParticleEffect / EntangleEffect
                float half = m.dur / 2;
                float a = d > half ? ease::lerp(1, 0.01f, ease::fade(d - half)) : ease::lerp(0.01f, 1, ease::fade(d / half));
                float sc, x = m.x, y = m.y;
                if (m.kind == 6) sc = ease::lerp(2.5f, 0.01f, ease::elasticIn(d));
                else { sc = ease::lerp(5, 1, ease::bounceIn(d)); float k = ease::pow5In(d); x = ease::lerp(m.x2, m.x, k); y = ease::lerp(m.y2, m.y, k); }
                tintA(1, 1, 1, a);
                additive(true);
                C2D_DrawImageAtRotated(img(g_sheet, spr::vfx_web), x, y, 0.742f, 0, &t, sc, sc);
                additive(false);
                break; }
            case 10: case 12: {                 // DamageImpactLineEffect / BlockImpactLineEffect: shrinking with time
                float sc = d / 0.5f * kGame;
                tintA(m.r, m.g, m.b, 1);
                C2D_DrawImageAtRotated(img(g_sheet, m.spr), m.x, m.y, 0.746f, m.rot * d2r, &t, sc, sc);
                break; }
            case 11: {                          // DamageImpactCurvyEffect: additive, a trail at 0.25 alpha fading by 0.95
                float sc = d / m.dur * 0.75f * kGame, a = 0.25f;
                additive(true);
                for (int k = 0; k < m.trailN && a > 0.05f; k++, a *= 0.95f) {
                    tintA(m.r, m.g, m.b, a);
                    C2D_DrawImageAtRotated(img(g_sheet, m.spr), m.trail[k][0], m.trail[k][1], m.zz > 0 ? m.zz : 0.747f, m.rot * d2r, &t, sc, sc);
                }
                additive(false);
                break; }
            case 9: {                           // SmokingEmberEffect: a small additive spark
                float a = std::min(1.0f, d / (m.dur * 0.5f));
                tintA(m.r, m.g, m.b, a);
                additive(true);
                C2D_DrawImageAtRotated(img(g_sheet, spr::vfx_blurDot2), m.x, m.y, 0.744f, 0, &t, m.sc * 0.3f, m.sc * 0.3f);
                additive(false);
                break; }
            case 13: {                          // WeightyImpactEffect: three stretched layers, additive, g 1 / 0.6 / 0.2
                float a = d < 0.2f ? std::min(1.0f, ease::fade(0.2f / std::max(d, 0.001f)) * 0.5f) : 0.6f - 0.6f * ease::pow2Out(d);
                const C2D_Image wi = img(g_ghost, spr::ghost::weightyImpact);
                const float w = 251, h = 170, by = weightyY(m), H = h * (d + 0.2f) * 5;
                const struct { float dy, sx, sy, g; } L[3] = {{140, 0.3f, 2 * (d + 0.8f), 1}, {40, 0.7f, 1.3f * (d + 0.8f), 0.6f}, {0, 1, d + 0.8f, 0.2f}};
                additive(true);
                for (auto& l : L) {
                    float sx = m.sc * frand(0.99f, 1.01f) * l.sx, sy = m.sc * frand(0.99f, 1.01f) * l.sy;
                    // the rect's bottom at y + dy (game px up), H tall, scaled about (w / 2, h / 2) from its bottom-left
                    float oy = by - l.dy * kGame - h / 2 * kGame;               // the origin, screen
                    float cy = oy - ((H / 2) - h / 2) * sy * kGame;             // the rect's centre
                    tintA(m.r, l.g, m.b, a);
                    C2D_DrawImageAtRotated(wi, m.x, cy, 0.748f, m.rot * d2r, &t, sx * w * kGame / wi.subtex->width, sy * H * kGame / wi.subtex->height);
                }
                additive(false);
                break; }
            case 14: {                          // IntenseZoomParticle: a cone offsetX out from the centre, turned about it, gold, additive
                if (m.av == 0 && m.sc == 0) break;
                const C2D_Image ci = img(g_ghost, m.spr);
                float w = ci.subtex->width * 2 * m.sc2, h = ci.subtex->height * 2 * m.vx, ang = m.rot * d2r;
                float dist = (m.sc + w / 2) * kGame;
                tintA(0.94f, 0.78f, 0.32f, m.r);
                additive(true);
                C2D_DrawImageAtRotated(ci, m.x + std::cos(ang) * dist, m.y + std::sin(ang) * dist, 0.749f, ang, &t, w * kGame / ci.subtex->width, h * kGame / ci.subtex->height);
                additive(false);
                break; }
            case 15: {                          // CleaveEffect: fade in 0.05 s, out (pow2) over 0.4 s; normal, then additive
                if (m.stall > 0) break;
                float e = m.dur - d, a = e < 0.05f ? ease::fade(e / 0.05f) : ease::pow2(std::min(1.0f, d / 0.4f));
                const C2D_Image cl = img(g_ghost, spr::ghost::cleave);
                float sc = m.sc * 2 * kGame;
                tintA(1, 1, 1, a);
                C2D_DrawImageAtRotated(cl, m.x, m.y, 0.749f, m.rot * d2r, &t, sc, sc);
                additive(true);
                C2D_DrawImageAtRotated(cl, m.x, m.y, 0.7491f, m.rot * d2r, &t, sc, sc);
                additive(false);
                break; }
            case 17: {                          // CardPoofParticle: normal blend, alpha pow3Out up to 0.7 then fading
                if (m.stall > 0) break;
                float a = d > m.dur / 2 ? ease::pow3Out(std::min(1.0f, 1 - d)) * 0.7f : ease::fade(d * 2) * 0.7f;
                tintA(m.r, m.g, m.b, a);
                C2D_DrawImageAtRotated(img(g_sheet, m.spr), m.x, m.y, m.zz, m.rot * d2r, &t, m.sc * kGame * (m.trailN & 1 ? -1 : 1), m.sc * kGame * (m.trailN & 2 ? -1 : 1));
                break; }
            case 19: {                          // FastSmoke: scale swingIn from 0.01 over its fade-in, alpha down at killSpeed
                float e = m.dur - m.t, fi = std::max(0.0f, m.stall - e) / m.stall, s2 = 2;
                float sw = fi * fi * ((s2 + 1) * fi - s2), sc = m.sc2 + (0.01f - m.sc2) * sw + m.y2;
                float a = e > 0.1f ? 1 - m.av * (e - 0.1f) : 1;
                if (a <= 0 || sc <= 0) break;
                tintA(m.r, m.g, m.b, a);
                C2D_DrawImageAtRotated(img(g_sheet, m.spr), m.x, m.y, m.zz, m.rot * d2r, &t, sc, sc);
                break; }
            case 18: {                          // UpgradeHammerImprintEffect: additive, white at alpha t, jittering 2 px; the glow at t / 10
                C2D_Image h = img(g_ftue, spr::ftue::hammer);
                additive(true);
                tintA(1, 1, 1, d);
                C2D_DrawImageAtRotated(h, m.x + frand(-2, 2) * kGame, m.y + frand(-2, 2) * kGame, m.zz, m.rot * d2r, &t, m.sc, m.sc);
                float g = 1.7f - d; g = g * g * g;
                tintA(1, 1, 1, d / 10);
                C2D_DrawImageAtRotated(h, m.x, m.y, m.zz + 0.0001f, m.rot * d2r, &t, g, g);
                additive(false);
                break; }
            case 16: {                          // UpgradeShineParticleEffect: turned along its velocity, additive
                float a = 1 - d < 0.1f ? ease::fade((1 - d) * 10) : ease::pow2Out(d);
                tintA(m.r, m.g, m.b, a);
                C2D_DrawImageAtRotated(img(m.trailN ? g_ghost : g_sheet, m.spr), gx(m.x2), gy(m.y2), m.zz > 0 ? m.zz : m.av > 0 ? 0.85f : 0.746f,
                                       -std::atan2(m.vy, m.vx), &t, m.sc * kGame, m.sc * kGame);   // additive: the run's switch above
                break; }
            case 8: {                           // SmokeBlurEffect: normal blend, swelling, fading over its last 0.33 s
                float a = d < 0.33f ? d * 3 : 1, sc = ease::lerp(0.01f, m.sc2, ease::exp10Out(1 - d / m.dur));
                tintA(m.r, m.g, m.b, a);
                C2D_DrawImageAtRotated(img(g_sheet, m.spr), m.x, m.y, 0.743f, m.rot * d2r, &t, sc, sc);
                break; }
            }
        }
        if (addOn) additive(false);
    }
    void drawFx() {
        PROF("fx");
        LinearFx lfx;
        // Every status text on a creature (buff / debuff names, "Wears Off", TextAboveCreature) keeps clear of the ones
        // spawned before it: fx is in spawn order, so each is placed no lower than a gap above the last one still
        // visible on that creature. The game's texts are small enough that they rarely meet; at the 3DS's sizes they do.
        std::vector<std::pair<const Creature*, float>> above;   // per creature: the top of the last text placed
        // A monster's intent icon (and its damage) counts as the first thing placed: the texts start above it, not over it
        for (auto& p : anims) {
            const Anim& a = p.second;
            if (p.first == &c->player || a.intentSpr < 0 || a.intentA < 0.05f) continue;
            bool used = false; for (auto& f : fx) if (f.who == p.first) { used = true; break; }
            if (used) above.push_back({p.first, a.iy - img(g_sheet, a.intentSpr).subtex->height / 2.0f - 1});
        }
        // Clear of the intent and the texts before it: the push is set on the text's first frame and kept, so its own
        // opening glide (80 -> 120 px etc.) still plays on top of it, as in the game, instead of being held under the limit.
        // The power texts are where the original puts them (no push over the intent or the texts before); port-only,
        // a tall creature's text stops under the top bar's 22 px band instead of running into it.
        auto stack = [&](Fx& f, float ty, float h, float al) { (void)f; (void)h; (void)al; return std::max(ty, 24.0f); };
        for (auto& f : fx) {
            float d = (f.dur - f.frame) / 60.0f, D = f.dur / 60.0f;            // remaining / starting duration, seconds
            float top = f.top;
            switch (f.kind) {
            case FxBuff: case FxDebuff: {
                // offsetY exp10In 60 -> 100 px, white -> green / red (pow2In), alpha exp10Out
                float off = ease::lerp(100, 60, ease::exp10In(d / 2)) * kGame, al = ease::exp10Out(d / 2), w = ease::pow2In(d / D);
                u32 tc = f.kind == FxBuff ? kGreen : kRed;
                u8 r = (u8)ease::lerp((tc & 0xFF), 255, w), g = (u8)ease::lerp((tc >> 8) & 0xFF, 255, w), bb = (u8)ease::lerp((tc >> 16) & 0xFF, 255, w);
                const float lh = ui::lineHeight(F_BOLD);         // centred text: stacked by its top
                float ty = stack(f, top - off - f.lift - lh / 2, lh, al) + lh / 2;   // never into the one before it, as both rise
                setOutlineColor(C(77, 77, 77));   // losePowerFont borderColor 0.3
                drawTextScaled(F_BOLD, f.text.c_str(), f.x, ty, 0.77f, C(r, g, bb, (u8)(255 * al)), 1);
                setOutlineColor(0);
                break; }
            case FxExpire: {   // name and "Wears Off" left-aligned 64 px left of centre, icon beside, offset 80 -> 160 px
                float off = ease::lerp(160, 80, ease::exp10In(d / 2)) * kGame, al = ease::exp10Out(d / 2);
                float x = f.x - 64 * kGame, y = stack(f, top - off - 14 - f.lift, 13 + ui::lineHeight(F_BOLD), al);
                setOutlineColor(C(77, 77, 77));   // losePowerFont borderColor 0.3
                drawText(F_BOLD, f.text.c_str(), x, y, 0.77f, C(255, 255, 255, (u8)(255 * al)));
                setOutlineColor(0);
                drawText(F_BOLD, tr("Wears Off"), x, y + 13, 0.77f, C(255, 255, 255, (u8)(255 * al)));
                if (f.icon >= 0) {
                    C2D_Image big = img(g_sheet, f.icon); float k = 0.7f * 128 * kGame / big.subtex->width;
                    additive(true);
                    C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * al)), 0);
                    C2D_DrawImageAtRotated(big, x - 64 * kGame - 4, y + 10, 0.77f, 0, &t, k, k);
                    additive(false);
                }
                break; }
            case FxTextAbove: {   // TextAboveCreatureEffect: white, 2.2 s, at the hitbox top plus an offset lerping 80 -> 120
                // at 5/s, rising 12 px/s, fading over the second half (losePowerFont at 1.2)
                float e = (f.frame) / 60.0f, off = 120 - 40 * std::pow(1 - 5.0f / 60, (float)f.frame);
                float al = d < D / 2 ? d / (D / 2) : 1;
                const float lh = ui::lineHeight(F_BOLD);
                float ty = stack(f, top - (off + 12 * e) * kGame - lh / 2, lh, al) + lh / 2;
                setOutlineColor(C(77, 77, 77));   // losePowerFont borderColor 0.3
                drawTextScaled(F_BOLD, f.text.c_str(), f.x, ty, 0.78f, C(255, 255, 255, (u8)(255 * al)), 1);
                setOutlineColor(0);
                break; }
            case FxMoveName: {   // MoveNameEffect: MOVE_NAME_BG in black and the name in CREAM (cardTitleFont) at the
                // hitbox top plus offsetY exp10In 100 -> 120 px; in over 0.5 s (fade), out over the last 1 s
                float off = ease::lerp(190, 170, ease::exp10In(d / D)) * kGame;   // port: 70 px higher, clear of the intent
                float al = d > 2 ? ease::fade(1 - (d - 2) / 0.5f) : d < 1 ? ease::fade(d) : 1;
                // the smudge is sized to the game's text; the 3DS text is relatively larger, so it grows to the name's width
                C2D_Image bg = img(g_ghost, spr::ghost::moveNameBg);
                const float ts = 0.92f;   // port: larger than the game's, to read on the 3DS
                // packed at twice the top screen's scale, so the longer names' smudge is never enlarged past its art
                const float bk = std::max(0.6f, (textWidth(F_BOLD, f.text.c_str()) * ts + 18) / bg.subtex->width), bh = bg.subtex->height * bk;
                // ShowMoveNameAction places it once at (hb.cX - animX, hb top); no stacking. It still holds its place for
                // the texts that come after it. Kept under the relic row on the tall ones.
                float y = std::max(top - off, 46.0f);
                if (al > 0.15f) {
                    auto it = std::find_if(above.begin(), above.end(), [&](auto& p) { return p.first == f.who; });
                    float yt = y - bh / 2;
                    if (it != above.end()) it->second = std::min(it->second, yt); else above.push_back({f.who, yt});
                }
                C2D_ImageTint t; C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * al)), 1);
                C2D_DrawImageAtRotated(bg, f.x, y, 0.775f, 0, &t, bk, bk);
                setOutlineColor(C(89, 89, 89));   // cardTitleFont borderColor 0.35
                drawTextInkCentred(F_BOLD, f.text.c_str(), f.x, y, 0.776f, C(255, 246, 226, (u8)(255 * al)), ts);   // Settings.CREAM_COLOR
                setOutlineColor(0);
                break; }
            case FxBlocked: {   // BlockedWordEffect: 150 px above centre, rising at duration*100 px/s, scale 2 -> 1
                f.y -= d * 100 * kGame / 60;
                float al = d < D / 2 ? d / (D / 2) : 1;
                setOutlineColor(C(64, 64, 64));   // damageNumberFont borderColor DARK_GRAY
                drawTextScaled(F_BIG, f.text.c_str(), f.x, f.y - 150 * kGame, 0.78f, C(255, 255, 255, (u8)(255 * al)), (1 + d / 2.3f) / 2 + 0.5f);
                setOutlineColor(0);
                break; }
            case FxBlockedNum: {   // BlockedNumberEffect (2.3 s): from the hitbox's top, rising 75 px/s and swaying (x +=
                // cos(sway) * 2 a frame, sway -4/s: 30 sin(4t) px), damageNumberFont at 3 x duration / 2.3, (0.4, 0.8, 0.9)
                const float t = D - d;
                float bx = f.x + 30 * std::sin(4 * t) * kGame, by = f.top - 75 * t * kGame;
                setOutlineColor(C(64, 64, 64));
                drawTextScaled(F_BIG, f.text.c_str(), bx, by, 0.78f, C(102, 204, 230), std::max(0.01f, 1.5f * d / 2.3f));
                setOutlineColor(0);
                break; }
            case FxBlockBreak: {   // HbBlockBrokenEffect: 0.4 s drift, then 0.7 s falling away left, turning, fading
                float bx, by, bw; barGeom(f.who, bx, by, bw);
                C2D_Image sh = img(g_sheet, spr::ui_block);
                float ox, oy, ang, al = 1;
                if (d >= 0.7f) { float t = 1.1f - d; ox = -t * 5 * kGame; oy = 0; ang = t * 5; }
                else { float t = 1 - d / 0.7f; ox = -0.4f * 5 * kGame + ease::lerp(0, -15 * kGame, ease::circleOut(t)); oy = ease::lerp(0, 10 * kGame, ease::fade(t));
                       ang = 2 + t * 0.7f * 55; al = ease::lerp(1, 0, ease::fade(t)); }
                C2D_ImageTint t; C2D_PlainImageTint(&t, C(153, 237, 250, (u8)(255 * al)), 0.6f);
                C2D_DrawImageAtRotated(sh, bx - 20 + sh.subtex->width / 2.0f + ox, by + 4 + oy, 0.655f, -ang * 3.14159265f / 180, &t, 1, 1);
                break; }
            case FxPowerFlash: {   // FlashPowerEffect (0.7 s): the icon at the centre, 3x region grown from 0.3 (exp5In), additive
                if (f.icon < 0) break;
                C2D_Image big = img(g_sheet, f.icon);
                float sc = ease::lerp(1, 0.3f, ease::exp5In(d / D)) * 3 * kGame / 0.625f;   // the region's own size: the icons fill it differently
                float al = d < D / 2 ? d / (D / 2) : 1;
                additive(true);
                C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * al)), 0);
                C2D_DrawImageAtRotated(big, f.x, f.y, 0.76f, 0, &t, sc, sc);
                additive(false);
                break; }
            }
        }
    }

    // EnergyOrbRed.updateOrb / renderOrb: five layers turning at their own speeds under the rim (layer 6), the dim set
    // when the energy is spent.
    float orbAngle[5] = {0, 0, 0, 0, 0};
    int lastEnergy = -1; float energyScale = 1, energyVfx = 0, energyVfxAngle = 0, ringLife = 0, ringScale = 1;
    // EnergyPanel.setEnergy / addEnergy: the white ring, the 2 s flash and the number's pop (also at a turn's start
    // when the energy comes back to the same amount)
    void refreshEnergy() { ringLife = 0.4f; ringScale = 1 / 1.2f; energyVfx = 2; energyScale = 2; }
    float pileScale[2] = {1, 1};                     // draw / discard pile pop (scaleLerpSnap back to 1)
    bool battleStarted = false;                      // BattleStartEffect has begun (health bars, combat panels)
    float panelHide = 1;                             // combat panels: 0 shown .. 1 hidden (AbstractPanel lerp 7/s)
    float endX = kEndX + 110;                        // End Turn slides in from the right (EndTurnButton show / hide)
    bool endPress = false; touchPosition endTouch{}; int endFlash = 0;
    float exhX = 360;                                // the exhaust count slides in once the pile has cards
    struct ExhP { float x, y, rot, vr, ts, life, g; };
    std::vector<ExhP> exhParts; int exhSpawn = 0;
    bool buttonsMode = true; float promptA = 1;      // prompts show while buttons are in use
    // The backdrop: a gradient tinted by the phase (cool on your turn, ember red on the enemies') under slow drifting
    // smoke (the game's env/smoke puffs, large and faint).
    float phaseT = 0;
    struct Wisp { float x, y, vx, rot, vr, sc, a; int spr; };
    std::vector<Wisp> wisps;
    // The enemy turn's touch screen (port): a fuse hangs under each monster. As one winds up, a spark burns down its
    // fuse to its name; what it did shows under it, and each hit flies on into your own bar at the foot, which keeps
    // the health lost this turn and pulses over what the monsters still to act will take past your block.
    struct LPow { int icon, kind, amt; float pop; };                  // kind: 0 a buff on itself / 1 on you / 2 a debuff elsewhere
    struct Ledger { int taken = 0, hits = 0, block = 0, gold = 0, plan = 0, seen = 0; bool blocked = false, acted = false, rolled = false;
                    std::vector<LPow> pows;
                    float glow = 0, a = 0, x = -1, grow = 0, takenShown = 0, hitT = 0, blockT = 0, fuse = -1; };
    std::map<const Monster*, Ledger> ledger; const Monster* ledgerCur = nullptr;
    struct LHit { float x, y, t; int dmg, soak; };                    // a hit on its way to your bar
    std::vector<LHit> lhits;
    static constexpr float kLedNameY = 86, kLedBarX = 78, kLedBarW = 164, kLedBarY = 212;
    int hpAt0 = 0; float feedA = 0, ledHp = 0, ledJolt = 0, ledBlockA = 0, ledBlockPop = 0; int ledBlock = 0;
    int plannedHit(const Monster* m) const {                          // the intent's whole damage
        const Intent in = m->intent;
        if (in != Intent::Attack && in != Intent::AttackBuff && in != Intent::AttackDebuff && in != Intent::AttackDefend) return 0;
        return std::max(0, m->intentDmg) * (m->intentMulti >= 0 ? m->intentMulti : 1);
    }
    struct LEmber { float x, y, vx, vy, life, dur, sc; bool smoke; };   // embers (the soul trail's orange) and smoke
    std::vector<LEmber> lembers;
    void ledgerBurst(float x, float y, int n) {
        for (int i = 0; i < n; i++) {
            const float ang = frand(0, 6.2832f), sp = frand(30, 90);
            lembers.push_back({x, y, std::cos(ang) * sp, std::sin(ang) * sp - 30, 0, frand(0.4f, 0.8f), frand(0.25f, 0.5f), false});
        }
        for (int i = 0; i < 3; i++) lembers.push_back({x + frand(-6, 6), y + frand(-4, 4), frand(-12, 12), -frand(10, 25), 0, frand(0.7f, 1.0f), frand(0.25f, 0.4f), true});
    }
    // Resting hand cards are drawn once a frame into this texture, then turned into the fan from it (the bitmap text
    // can't turn). Cells 84 x 113, the card at (6, 6) in each (room for the orb), six to a row.
    C3D_Tex cacheTex; C3D_RenderTarget* cacheRT = nullptr;
    Tex3DS_SubTexture cellSub[12]; const Card* cellCard[12]; int cellN = 0; std::vector<u32> cacheKey; int cacheAge = 0;
    void initCache() {
        if (!C3D_TexInitVRAM(&cacheTex, 512, 256, GPU_RGBA8)) return;
        C3D_TexSetFilter(&cacheTex, GPU_LINEAR, GPU_LINEAR);
        cacheRT = C3D_RenderTargetCreateFromTex(&cacheTex, GPU_TEXFACE_2D, 0, GPU_RB_DEPTH16);
    }
    void renderHandCache() {
        PROF("handcache");
        if (!cacheRT) { cellN = 0; return; }
        c->handApplyPowers();
        if (pace::dry) return;
        C2D_Prepare(); stateLost();                       // citro2d remembers the last frame's texture: bound afresh
        // The same cards with the same words as in the last frame: they are still in the texture (drawn again twice a second
        // all the same, should anything else have been in that memory)
        static std::vector<u32> key; key.clear();
        for (const Card* k : c->hand) {
            const HandPos* hp = posOf(k);
            if (!hp || std::fabs(hp->a) < 0.002f) continue;
            const C2D_Image im = cardImage(k, false); const spr::CardDesc* d = k->isLocked || k->unseen ? nullptr : cardDesc(k);
            for (const void* p : {(const void*)k, (const void*)k->def, (const void*)im.tex, (const void*)im.subtex, (const void*)d}) key.push_back((u32)p);
            for (int v : {(int)k->uuid, (int)k->type, k->cost, k->costForTurn, k->baseDamage, k->damage, k->baseBlock, k->block, k->baseMagicNumber, k->magicNumber, k->textCount, k->timesUpgraded, k->misc,
                          k->isLocked | k->unseen << 1 | k->upgraded << 2 | k->freeToPlayOnce << 3 | (g_costFight && k->freeToPlay(*g_costFight)) << 4 | k->hasEnoughEnergy(*c) << 5}) key.push_back((u32)v);
        }
        if (key == cacheKey && ++cacheAge < 30) return;
        cacheKey = key; cacheAge = 0; cellN = 0;
        if (key.empty()) return;
        C2D_TargetClear(cacheRT, C(0, 0, 0, 0)); C2D_SceneBegin(cacheRT); cutClear();
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA); stateSync(); g_bAdd = -1;
        for (Card* k : c->hand) {
            const HandPos* hp = posOf(k);
            if (cellN >= 12 || !hp || std::fabs(hp->a) < 0.002f) continue;
            float x = (cellN % 6) * 84.0f, y = (cellN / 6) * 113.0f;
            drawCardFace(k, x + 6, y + 6, 0.5f, 72, 1, !k->hasEnoughEnergy(*c));
            Tex3DS_SubTexture& st = cellSub[cellN];
            st.width = 84; st.height = 113; st.left = x / 512; st.right = (x + 84) / 512; st.top = 1 - y / 256; st.bottom = 1 - (y + 113) / 256;
            cellCard[cellN++] = k;
        }
        additive(false);
    }
    int cellOf(const Card* k) const { for (int i = 0; i < cellN; i++) if (cellCard[i] == k) return i; return -1; }
    std::vector<int> ripples; int rippleTimer = 0;   // EndTurnGlowEffect ages, in frames
    void energyOrb(float cx, float cy) {
        bool on = c->energy > 0;
        static const float fast[5] = {360, 40, -40, 20, -20}, slow[5] = {72, 8, -8, 5, -5};
        const bool blue = c->cls == PlayerClass::Defect;      // EnergyOrbBlue: its first layer stands still
        const bool green = c->cls == PlayerClass::Silent;     // EnergyOrbGreen: angles 2-4 only (no 5, no fast 1)
        const bool purple = c->cls == PlayerClass::Watcher;   // EnergyOrbPurple: layers 2-4 turning at 40 / -40 / 20 (8 / -8 / 5 spent)
        if (purple) { orbAngle[1] += (on ? 40 : 8) / 60.0f; orbAngle[2] += (on ? -40 : -8) / 60.0f; orbAngle[3] += (on ? 20 : 5) / 60.0f; }
        else for (int i = 0; i < 5; i++) orbAngle[i] += ((blue || green) && i == 0 ? 0 : green && i == 4 ? 0 : on ? fast[i] : slow[i]) / 60.0f;
        const float d2r = -3.14159265f / 180;                 // libGDX turns counter-clockwise
        if (purple) {
            // renderOrb: layer 1 still, 2-4 at their angles; spent: layer 1 alone in GRAY. The border over them.
            if (on) for (int i = 0; i < 4; i++)
                C2D_DrawImageAtRotated(img(g_sheet, spr::orb_1 + i), cx, cy, 0.30f + i * 0.001f, i ? orbAngle[i] * d2r : 0, nullptr, 1, 1);
            else { C2D_ImageTint gt; C2D_PlainImageTint(&gt, C(127, 127, 127, 255), 1);
                   C2D_DrawImageAtRotated(img(g_sheet, spr::orb_1), cx, cy, 0.30f, 0, &gt, 1, 1); }
        } else if (green) {
            // renderOrb: layers 2, 3, 4 (turning at angle3), 5, then 1 (at angle4) over them, additive at half white;
            // spent: 2 turns at angle2 and 1 is drawn plainly. Layer 6 is the 256 px rim, packed at its own 128.
            const float ang[5] = {orbAngle[3], on ? 0 : orbAngle[1], 0, orbAngle[2], 0};
            for (int i = 1; i < 5; i++)
                C2D_DrawImageAtRotated(img(g_sheet, (on ? spr::orb_1 : spr::orb_1d) + i), cx, cy, 0.30f + i * 0.001f, ang[i] * d2r, nullptr, 1, 1);
            C2D_ImageTint ht; C2D_PlainImageTint(&ht, C(255, 255, 255, on ? 128 : 255), 0);
            if (on) additive(true);
            C2D_DrawImageAtRotated(img(g_sheet, on ? spr::orb_1 : spr::orb_1d), cx, cy, 0.3052f, ang[0] * d2r, &ht, 1, 1);
            if (on) additive(false);
        } else for (int i = 0; i < 5; i++) {
            int spr = on ? spr::orb_1 + i : spr::orb_1d + i;
            C2D_DrawImageAtRotated(img(g_sheet, spr), cx, cy, 0.30f + i * 0.001f, -orbAngle[i] * 3.14159265f / 180, nullptr, 1, 1);
        }
        C2D_DrawImageAtRotated(img(g_sheet, spr::orb_6), cx, cy, 0.306f, 0, nullptr, 1, 1);
        // EnergyPanel: the number pops to 2x when the energy changes and settles (scaleLerpSnap)
        if (c->energy != lastEnergy) { if (lastEnergy >= 0) energyScale = 2; if (c->energy > lastEnergy) refreshEnergy(); lastEnergy = c->energy; }
        approach(energyScale, 1, 8.0f / 60, 0.003f);
        // renderVfx: on gaining energy the orb's flash twice, additive, alpha 0.5 -> 0 and scale 1 -> 0.1 (exp10In over
        // 2 s: it holds, then snaps in): a mirrored copy at 50 - angle and one at angle, the angle turning -30 deg/s,
        // so the two turn against each other
        if (energyVfx > 0) {
            float u = 1 - energyVfx / 2; energyVfxAngle -= 30.0f / 60;
            C2D_ImageTint t; C2D_AlphaImageTint(&t, ease::lerp(0.5f, 0, ease::exp10In(u)));
            float sc = ease::lerp(1, 0.1f, ease::exp10In(u));
            const float d2r = -3.14159265f / 180;                 // libGDX degrees, counter-clockwise
            additive(true);
            C2D_DrawImageAtRotated(img(g_sheet, spr::orb_vfx_flip), cx, cy, 0.307f, (-energyVfxAngle + 50) * d2r, &t, sc, sc);
            C2D_DrawImageAtRotated(img(g_sheet, spr::orb_vfx), cx, cy, 0.3071f, energyVfxAngle * d2r, &t, sc, sc);
            additive(false);
            energyVfx = std::max(0.0f, energyVfx - 1.0f / 60);
        }
        // RefreshEnergyEffect (0.4 s): WHITE_RING at the orb, additive, growing x(1 + 2.5 dt) a frame from 1.25x, alpha
        // fade 0.75 -> 0
        if (ringLife > 0) {
            ringScale *= 1 + 2.5f / 60; ringLife -= 1.0f / 60;
            float al = std::max(0.0f, ease::lerp(0, 0.75f, ease::fade(std::max(0.0f, ringLife) / 0.4f)));
            C2D_Image rg = img(g_sheet, spr::vfx_white_ring);
            float k = ringScale * 1.5f * 116 * 0.25f / rg.subtex->width;   // the packed 116 px at the orb's 0.25
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * al)), 0);
            additive(true);
            C2D_DrawImageAtRotated(rg, cx, cy, 0.3075f, 0, &t, k, k);
            additive(false);
        }
        char b[16]; std::snprintf(b, sizeof b, "%d/%d", c->energy, c->player.energyMaster);
        // getEnergyNumFont: energyNumFontRed / Green / Blue's borderColor
        setOutlineColor(c->cls == PlayerClass::Silent ? C(38, 102, 38) : c->cls == PlayerClass::Defect ? C(26, 51, 102)
                        : c->cls == PlayerClass::Watcher ? C(95, 29, 122) : C(102, 38, 38));
        drawTextInkCentred(F_BIG, b, cx, cy, 0.31f, C(255, 255, 219), energyScale);   // ENERGY_TEXT_COLOR
        setOutlineColor(0);
    }

    static u32 mix(u32 a, u32 b, float t) {   // C2D colours are 0xAABBGGRR
        u32 r = 0;
        for (int sh = 0; sh < 32; sh += 8) { float x = ((a >> sh) & 0xFF) * (1 - t) + ((b >> sh) & 0xFF) * t; r |= (u32)(x + 0.5f) << sh; }
        return r;
    }
    void drawBackdrop() {
        PROF("backdrop");
        approach(phaseT, enemyPhase && c->outcome() == Combat::Outcome::Ongoing ? 1.0f : 0.0f, 2.5f / 60, 0.002f);
        u32 top = mix(C(27, 34, 54), C(54, 24, 30), phaseT), bot = mix(C(10, 13, 23), C(22, 8, 10), phaseT);
        C2D_DrawRectangle(0, 0, 0.01f, 320, 240, top, top, bot, bot);
        if (wisps.empty())
            for (int i = 0; i < 7; i++)
                wisps.push_back({(float)(std::rand() % 400 - 40), 20.0f + std::rand() % 200, 0.08f + (std::rand() % 10) / 100.0f,
                                 (float)(std::rand() % 360), (std::rand() % 11 - 5) / 10.0f, 2.5f + (std::rand() % 15) / 10.0f,
                                 0.05f + (std::rand() % 5) / 100.0f, spr::vfx_smoke1 + i % 3});
        u32 tint = mix(C(150, 175, 220), C(230, 120, 100), phaseT);
        soft(true);
        for (size_t i = 0; i < wisps.size(); i++) {
            Wisp& w = wisps[i];
            w.x += w.vx * (1 + phaseT); w.rot += w.vr / 60;
            if (w.x > 380) { w.x = -60; w.y = 20.0f + std::rand() % 200; }
            C2D_ImageTint t; C2D_PlainImageTint(&t, (tint & 0x00FFFFFF) | ((u32)(255 * w.a) << 24), 1);
            C2D_DrawImageAtRotated(img(g_sheet, w.spr), w.x, w.y, 0.02f + i * 0.0001f, w.rot * 3.14159265f / 180, &t, w.sc, w.sc);
        }
        soft(false);
    }
    bool enemyShow() const { return enemyPhase && c && c->outcome() == Combat::Outcome::Ongoing; }
    void enemyFeed() {
        PROF("feed");
        const bool on = enemyShow();
        approach(feedA, on ? 1.0f : 0.0f, 8.0f / 60, 0.01f);
        if (feedA <= 0.01f) return;
        const auto al = [](u32 col, float a) { return (col & 0x00FFFFFF) | ((u32)(255 * std::max(0.0f, std::min(1.0f, a))) << 24); };
        const float A = feedA, dt = 1.0f / 60;
        LinearFx lfx;                                     // the glows are drawn larger than packed
        {   // smoke that swells, behind everything (the bar is drawn soft: it leaves no depth to hide it)
            C2D_Image sm = img(g_sheet, spr::vfx_smoke_s); soft(true);
            for (auto& e : lembers) if (e.smoke) {
                const float t = e.life / e.dur;
                C2D_ImageTint et; C2D_PlainImageTint(&et, al(C(30, 14, 14), A * 0.5f * (1 - t)), 1);
                const float sc = e.sc * (1 + t) * 40 / sm.subtex->width;
                C2D_DrawImageAtRotated(sm, e.x, e.y, 0.3594f, t * 2, &et, sc, sc);
            }
            soft(false);
        }
        // columns: under each monster's top-screen x (the bottom screen sits 40 px in), kept apart
        std::vector<const Monster*> ms;
        for (auto& m : c->monsters) {
            Ledger& L = ledger[m.get()];
            approach(L.a, m->isDeadOrEscaped() ? 0.0f : 1.0f, 6.0f / 60, 0.01f);
            if (L.a > 0.01f) ms.push_back(m.get());
        }
        if (!ms.empty()) {
            const float kL = 54, kR = 290;
            std::vector<float> xs;
            for (auto* m : ms) xs.push_back(std::min(kR, std::max(kL, creatureX(m) - 40)));
            std::vector<size_t> ord(ms.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = i;
            std::stable_sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { return xs[a] < xs[b]; });
            const float gap = ms.size() > 1 ? std::min(58.0f, (kR - kL) / (ms.size() - 1)) : 106;
            for (size_t k = 1; k < ord.size(); k++) xs[ord[k]] = std::max(xs[ord[k]], xs[ord[k - 1]] + gap);
            const float over = xs[ord.back()] - kR; if (over > 0) for (auto& x : xs) x -= over;
            float nameK = 1;                              // one size for every name: the widest that fits its column
            for (auto* m : ms) nameK = std::min(nameK, (gap - 2) / std::max(1.0f, textWidth(F_BOLD, columnName(m, gap).c_str())));
            nameK = std::max(0.75f, nameK);
            C2D_Image dot = img(g_sheet, spr::led_dot);
            auto blot = [&](float x, float y, float w, float h, float z, u32 col) {   // a soft round spot
                C2D_ImageTint t; C2D_PlainImageTint(&t, col, 1);
                C2D_DrawImageAtRotated(dot, x, y, z, 0, &t, w / dot.subtex->width, h / dot.subtex->height);
            };
            for (size_t i = 0; i < ms.size(); i++) {
                const Monster* m = ms[i]; Ledger& L = ledger[m];
                if (L.x < 0) L.x = xs[i]; else approach(L.x, xs[i], 6.0f / 60, 0.2f);
                const float x = std::floor(L.x + 0.5f), a = A * L.a, top = 24, foot = kLedNameY - 11;
                const bool acting = m == ledgerCur && !L.rolled && L.acted;
                // the fuse lowers from under the top bar as the enemy turn opens, a beat apart
                L.grow = std::min(1.0f, L.grow + 1.0f / 22);
                const float g = ease::pow3Out(std::max(0.0f, std::min(1.0f, L.grow * 1.6f - i * 0.15f)));
                const float bottom = top + (foot - top) * g;
                // the spark's run takes the intent's flash (1.5 s, Fast Mode 0.5): it is there as the move begins
                if (L.fuse >= 0 && L.fuse < 1 && (L.fuse += 1.0f / (g_opt.fast ? 30 : 90)) >= 1) { L.fuse = 1; ledgerBurst(x, foot, 7); }
                approach(L.glow, acting && L.fuse >= 1 ? 1.0f : 0.0f, 8.0f / 60, 0.01f);
                const float sy = top + (bottom - top) * std::max(0.0f, L.fuse);
                C2D_DrawRectSolid(x, sy, 0.355f, 1, std::max(0.0f, bottom - sy), al(C(168, 136, 110), a * 0.6f));   // still to burn
                if (L.fuse > 0) {                         // burnt: glowing behind the spark, then ash
                    const u32 ash = al(C(90, 66, 60), a * 0.45f), hot = al(C(255, 120, 40), a * std::max(L.glow, L.fuse < 1 ? 0.9f : 0.0f));
                    C2D_DrawRectSolid(x, top, 0.355f, 1, sy - top, ash);
                    if ((hot >> 24) > 0) C2D_DrawRectangle(x, top, 0.3551f, 1, sy - top, hot & 0x00FFFFFF, hot & 0x00FFFFFF, hot, hot);
                }
                if (L.fuse >= 0 && L.fuse < 1) {
                    const float fl = frand(0.8f, 1.2f);
                    additive(true);
                    blot(x + 0.5f, sy, 26 * fl, 26 * fl, 0.356f, al(C(255, 96, 24), a * 0.55f)); blot(x + 0.5f, sy, 11 * fl, 11 * fl, 0.3561f, al(C(255, 226, 150), a));
                    additive(false);
                    if (std::rand() % 2) lembers.push_back({x, sy, frand(-26, 26), frand(-34, 6), 0, frand(0.3f, 0.7f), frand(0.1f, 0.22f), false});
                }
                // its name: gold while it acts, dimmed once it has
                const u32 nameC = mix(L.acted && !acting ? C(176, 156, 146) : C(255, 246, 226), kGold, acting ? std::max(L.glow, std::max(0.0f, L.fuse) * 0.6f) : L.glow);
                drawTextScaled(F_BOLD, columnName(m, gap).c_str(), x + 0.5f, kLedNameY, 0.362f, al(nameC, a * g), nameK * (1 + 0.08f * L.glow));
                // what it did: HP taken (counting up, a jolt per hit) or Blocked, block given, gold, powers
                L.hitT = std::max(0.0f, L.hitT - 1.0f / 16); L.blockT = std::max(0.0f, L.blockT - 1.0f / 16);
                approach(L.takenShown, (float)L.taken, 10.0f / 60, 0.3f);
                const int rows = (L.taken > 0 || L.blocked) + (L.block > 0) + (L.gold > 0) + !L.pows.empty();
                const float step = rows > 3 ? 22 : 25; float y = kLedNameY + 26;
                char b[24];
                auto chip = [&](const char* t, u32 col, float pop, int icon) {
                    C2D_Image ic = img(g_sheet, std::max(icon, 0)); const float iw = icon < 0 ? 0 : ic.subtex->width + 3;
                    const ui::Font f = std::isdigit((unsigned char)t[std::strlen(t) - 1]) && textWidth(F_BIG, t) + iw < gap ? F_BIG : F_BOLD;   // numbers large where they fit
                    const float k = 1 + 0.35f * ease::pow2In(pop), tw = textWidth(f, t) * k, sx = std::floor(x + std::sin(pop * 40) * 2.5f * pop + 0.5f);
                    blot(sx, y, (tw + iw) * 2 + 8, 50, 0.36f, al(C(0, 0, 0), a * 0.8f));   // a soft shade keeps it off the red
                    if (pop > 0) { additive(true); blot(sx, y, (tw + iw) * 2.2f, 44, 0.3605f, al(col, a * pop * 0.6f)); additive(false); }
                    C2D_ImageTint it; C2D_AlphaImageTint(&it, a);
                    if (icon >= 0) C2D_DrawImageAt(ic, std::floor(sx - (tw + iw) / 2), std::floor(y - ic.subtex->height / 2.0f), 0.3615f, &it, 1, 1);
                    drawTextInkCentred(f, t, sx + iw / 2, y, 0.362f, al(mix(col, C(255, 255, 255), pop), a), k);
                    y += step;
                };
                if (L.taken > 0) { std::snprintf(b, sizeof b, "-%d", std::max(1, (int)std::ceil(L.takenShown - 0.01f))); chip(b, C(250, 128, 114), L.hitT, spr::led_heart); }
                else if (L.blocked) chip(tr("Blocked"), C(135, 206, 235), L.hitT, gap < 72 ? -1 : spr::led_block_s);   // the word alone in a crowd
                if (L.block > 0) { std::snprintf(b, sizeof b, "+%d", L.block); chip(b, C(135, 206, 235), L.blockT, spr::led_block_s); }
                if (L.gold > 0) { std::snprintf(b, sizeof b, "-%d", L.gold); chip(b, kGold, 0, spr::ui_gold19); }
                if (!L.pows.empty()) {                    // the powers it put out, lit from behind: red on you, green its own, violet elsewhere
                    const float st = std::min(24.0f, (gap - 2) / L.pows.size());
                    float px = x - (L.pows.size() - 1) * st / 2.0f;
                    for (auto& pw : L.pows) {
                        pw.pop = std::max(0.0f, pw.pop - 1.0f / 20);
                        const u32 glow = pw.kind == 1 ? C(230, 60, 50) : pw.kind == 2 ? C(200, 90, 220) : C(70, 190, 80);
                        additive(true); blot(px, y, 36, 36, 0.3605f, al(glow, a * (0.5f + 0.5f * pw.pop))); additive(false);
                        C2D_Image ic = img(g_sheet, powerIconBig(pw.icon));
                        const float k = 19.0f / std::max(ic.subtex->width, ic.subtex->height) * (1 + 0.8f * ease::pow2In(pw.pop));
                        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
                        C2D_DrawImageAtRotated(ic, px, y, 0.3616f, 0, &t, k, k);
                        if (pw.amt > 0) { std::snprintf(b, sizeof b, "%d", pw.amt); setOutlineColor(C(30, 16, 16, (u8)(255 * a))); drawText(F_SMALL, b, px + 11, y + 1, 0.3625f, al(C(255, 255, 255), a), 2); setOutlineColor(0); }
                        px += st;
                    }
                }
            }
        }
        sheetFilter(g_sheet, false); yourBar(A); sheetFilter(g_sheet, true);   // its 4 px body is stretched: smoothed, it would fade out at both ends
        {   // the hits on their way, embers that rise and fade
            C2D_Image dot = img(g_sheet, spr::led_dot);
            additive(true);
            for (size_t i = 0; i < lhits.size();) {
                LHit& h = lhits[i]; h.t += dt / 0.24f;
                const float tx = h.dmg > 0 ? hpX((float)shownHp()) : kLedBarX - 14, ty = kLedBarY;
                auto at = [&](float u, float& px, float& py) { u = std::max(0.0f, std::min(1.0f, u)); const float e = u * u; px = ease::lerp(h.x, tx, e); py = ease::lerp(h.y, ty, e) - 22 * std::sin(3.14159f * u); };
                const u32 col = h.dmg > 0 ? C(255, 84, 40) : C(110, 190, 255);
                for (int k = 0; k < 9; k++) {
                    float px, py; at(h.t - k * 0.045f, px, py); const float f = 1 - k / 9.0f;
                    C2D_ImageTint t; C2D_PlainImageTint(&t, al(k ? col : C(255, 240, 200), A * f * 0.9f), 1);
                    const float s = (k ? 15 : 12) * f / dot.subtex->width; C2D_DrawImageAtRotated(dot, px, py, 0.375f, 0, &t, s, s);
                }
                if (h.t >= 1) {
                    ledgerBurst(tx, ty, h.dmg > 0 ? 9 : 4); if (h.dmg > 0) ledJolt = 1; if (h.soak > 0) ledBlockPop = 1;
                    lhits.erase(lhits.begin() + i);
                } else i++;
            }
            for (auto& e : lembers) if (!e.smoke) {
                const float t = e.life / e.dur;
                C2D_ImageTint et; C2D_PlainImageTint(&et, al(mix(C(255, 200, 90), C(255, 70, 20), t), A * (1 - t)), 1);
                const float sc = e.sc * (1 - 0.5f * t) * 40 / dot.subtex->width;
                C2D_DrawImageAtRotated(dot, e.x, e.y, 0.376f, 0, &et, sc, sc);
            }
            additive(false);
            for (size_t i = 0; i < lembers.size();) {
                LEmber& e = lembers[i];
                e.x += e.vx * dt; e.y += e.vy * dt; e.vx *= 0.96f; e.vy = e.vy * 0.96f - 8 * dt;
                if ((e.life += dt) >= e.dur) { lembers[i] = lembers.back(); lembers.pop_back(); } else i++;
            }
        }
    }
    int shownHp() const { int h = c->player.currentHealth; for (auto& q : lhits) h += q.dmg; return std::min(h, c->player.maxHealth); }   // as the hits land
    float hpX(float hp) const { return kLedBarX + kLedBarW * std::max(0.0f, std::min(1.0f, hp / std::max(1, c->player.maxHealth))); }
    // Your health bar, large (the game's pieces): the red you keep, the part the monsters still to act will take past
    // your block pulsing at its end, then what this turn has already cost, dark. Your block on its left.
    void yourBar(float A) {
        const auto al = [](u32 col, float a) { return (col & 0x00FFFFFF) | ((u32)(255 * std::max(0.0f, std::min(1.0f, a))) << 24); };
        const int maxHp = std::max(1, c->player.maxHealth), hp = shownHp();
        int block = c->player.currentBlock; for (auto& q : lhits) block += q.soak;
        approach(ledHp, (float)hp, 14.0f / 60, 0.2f);
        ledJolt = std::max(0.0f, ledJolt - 1.0f / 18); ledBlockPop = std::max(0.0f, ledBlockPop - 1.0f / 18);
        if (block > 0) ledBlock = block;
        approach(ledBlockA, block > 0 ? 1.0f : 0.0f, 10.0f / 60, 0.01f);
        int coming = 0;
        if (enemyPhase && !c->hasRelic("Runic Dome")) for (auto& m : c->monsters) {   // Runic Dome: nothing told ahead
            if (m->isDeadOrEscaped()) continue;
            const Ledger& L = ledger[m.get()];
            if (!L.acted) coming += plannedHit(m.get());
            else if (m.get() == ledgerCur && !L.rolled) coming += std::max(0, L.plan - L.seen);
        }
        coming = std::max(0, coming - block);
        const float x0 = kLedBarX + std::sin(ledJolt * 34) * 3 * ledJolt, y = kLedBarY - 8 + 34 * (1 - ease::pow3Out(A));
        auto piece = [&](float hpv, float z, u32 col, float y) {
            if (hpv <= 0) return;
            const float w = kLedBarW * std::min(1.0f, hpv / maxHp);
            C2D_ImageTint t; C2D_PlainImageTint(&t, al(col, A * (col >> 24) / 255.0f), 1);
            C2D_DrawImageAt(img(g_sheet, spr::led_l), x0 - 16, y, z, &t, 1, 1);
            C2D_DrawImageAt(img(g_sheet, spr::led_b), x0, y, z, &t, w / 4, 1);
            C2D_DrawImageAt(img(g_sheet, spr::led_r), x0 + w, y, z, &t, 1, 1);
        };
        const float pulse = 0.5f + 0.5f * std::sin(blink * 0.13f);
        const bool lethal = coming >= hp && hp > 0;
        soft(true);
        for (int i = 3; i >= 1; i--) piece((float)maxHp, 0.3645f, C(0, 0, 0, 70), y + i);         // one soft drop shadow
        piece((float)maxHp, 0.365f, C(70, 38, 40), y);
        if (hpAt0 > hp) piece((float)hpAt0, 0.366f, C(104, 34, 32), y);                        // lost this turn
        if (ledHp > hp + 0.3f) piece(ledHp, 0.367f, C(255, 214, 170), y);                       // the bite just taken
        if (coming > 0) piece((float)hp, 0.368f, mix(C(150, 40, 20), C(255, 150, 50), pulse), y);   // still to come
        piece((float)(hp - coming), 0.369f, block > 0 ? C(0x31, 0x56, 0x8c) : C(204, 13, 13), y);
        if (ledBlockA > 0.01f) {                         // renderBlockOutline, the shield and its number
            C2D_ImageTint t; C2D_AlphaImageTint(&t, A * ledBlockA);
            additive(true);
            C2D_DrawImageAt(img(g_sheet, spr::led_block_l), x0 - 16, y, 0.370f, &t, 1, 1);
            C2D_DrawImageAt(img(g_sheet, spr::led_block_b), x0, y, 0.370f, &t, kLedBarW / 4, 1);
            C2D_DrawImageAt(img(g_sheet, spr::led_block_r), x0 + kLedBarW, y, 0.370f, &t, 1, 1);
            additive(false);
            const float sx = x0 - 16, sy = y + 8, k = 1 + 0.25f * ease::pow2In(ledBlockPop) + 0.4f * (1 - ledBlockA);
            C2D_DrawImageAtRotated(img(g_sheet, spr::led_block), sx, sy, 0.371f, 0, &t, k, k);
            char b[12]; std::snprintf(b, sizeof b, "%d", ledBlock);
            setOutlineColor(C(0, 84, 51));
            drawTextInkCentred(F_BOLD, b, sx, sy, 0.372f, al(C(255, 255, 255), A * ledBlockA), k);
            setOutlineColor(0);
        }
        soft(false);
        char b[24]; std::snprintf(b, sizeof b, "%d/%d", hp, c->player.maxHealth);
        setOutlineColor(C(70, 12, 16));
        drawTextInkCentred(F_BOLD, b, x0 + kLedBarW / 2, y + 8, 0.373f, al(lethal ? mix(C(255, 255, 255), C(255, 190, 90), pulse) : C(255, 255, 255), A));
        if (hpAt0 > hp) {                                // the turn's cost, over the part it took
            std::snprintf(b, sizeof b, "-%d", hpAt0 - hp);
            const float mid = std::max(x0 + 14, std::min(x0 + kLedBarW - 4, (hpX((float)hp) + hpX((float)hpAt0)) / 2));
            C2D_Image d = img(g_sheet, spr::led_dot); C2D_ImageTint dt; C2D_PlainImageTint(&dt, al(C(0, 0, 0), A * 0.8f), 1);
            sheetFilter(g_sheet, true); soft(true); C2D_DrawImageAtRotated(d, mid, y - 11, 0.3645f, 0, &dt, (textWidth(F_BIG, b) * 2 + 8) / 32, 44 / 32.0f); soft(false); sheetFilter(g_sheet, false);
            drawTextInkCentred(F_BIG, b, mid, y - 11, 0.373f, al(mix(C(250, 128, 114), C(255, 255, 255), ledJolt), A), 1 + 0.4f * ease::pow2In(ledJolt));
        }
        setOutlineColor(0);
    }
    // The top bar's buttons, on the touch screen: the potion belt (three empty slots, potion_placeholder) after the orb,
    // and the deck (master deck size in its corner), map and settings at the right, in the game's 64 px boxes at 22 px.
    // A tap pops one to 1.2x (the game's hover scale). The potions, map and settings come alive with the run layer.
    float iconPop[8] = {1, 1, 1, 1, 1, 1, 1, 1};
    float playerEscapeT = -1;             // Smoke Bomb: seconds since the player started running (escapeTimer 2.5)
    // FlashPotionEffect (AbstractPotion.flash on obtainPotion): 1 s, the potion from 16x its size down to 1x
    // (exp10In) with its alpha rising 0.05 -> 0.4 (pow2) then fading over the last 0.3 s, drawn plain then additive.
    float potFlash[kMaxPotionSlots] = {};
    int potFlashSpr[kMaxPotionSlots] = {-1, -1, -1, -1, -1};   // a flash whose potion has left its slot (Fairy in a Bottle)
    // playApplyPowerSfx: the powers with a sound of their own (+-0.05), else a buff's or a debuff's
    static void powerSfx(const std::string& id, bool debuff) {
        static const struct { const char* id; const char* key; } kOwn[] = {
            {"Confusion", "POWER_CONFUSION"}, {"Constricted", "POWER_CONSTRICTED"}, {"Dexterity", "POWER_DEXTERITY"}, {"Entangled", "POWER_ENTANGLED"},
            {"NoSkills", "POWER_ENTANGLED"}, {"Flight", "POWER_FLIGHT"}, {"Focus", "POWER_FOCUS"}, {"Shackled", "POWER_SHACKLE"},
            {"Intangible", "POWER_INTANGIBLE"}, {"IntangiblePlayer", "POWER_INTANGIBLE"}, {"Metallicize", "POWER_METALLICIZE"}, {"Plated Armor", "POWER_PLATED"},
            {"Poison", "POWER_POISON"}, {"Strength", "POWER_STRENGTH"}, {"Time Warp", "POWER_TIME_WARP"}, {"Mantra", "POWER_MANTRA"}};
        for (auto& o : kOwn) if (id == o.id) { sfx::playVar(o.key, 0.05f); return; }
        applyPowerSfx(debuff);
    }
    static void applyPowerSfx(bool debuff) {                     // AbstractPower.playApplyPowerSfx: one of three
        static const char* b[] = {"BUFF_1", "BUFF_2", "BUFF_3"}, *d[] = {"DEBUFF_1", "DEBUFF_2", "DEBUFF_3"};
        sfx::play((debuff ? d : b)[std::rand() % 3]);
    }
    // Port addition (the original's slot just empties): the potion lifts out of its slot and fades over 0.3 s.
    struct PotLeave { int spr; int slot; float t; };
    std::vector<PotLeave> potLeave;
    void potionGone(int slot) {
        if (const PotionDef* p = potions[slot]) if (const PotionText* pt = potionText(p)) potLeave.push_back({pt->sprS, slot, 0});
    }
    static void playPotionSound() {                       // AbstractPotion.playPotionSound: one of three
        static const char* k[] = {"POTION_1", "POTION_2", "POTION_3"};
        sfx::play(k[std::rand() % 3]);
    }
    // The band's icons: 0-2 the potion slots, 3 deck, 4 map, 5 settings, 6-7 Potion Belt's two slots after the third.
    static float iconX(int i) { return i < 3 ? 4 + i * 22 : i >= 6 ? 4 + (i - 3) * 22 : 250 + (i - 3) * 23; }
    static int potIcon(int slot) { return slot < 3 ? slot : slot + 3; }
    int iconPot(int ic) const { int k = ic >= 0 && ic < 3 ? ic : ic >= 6 ? ic - 3 : -1; return k < potSlots() ? k : -1; }
    static float potX(int slot) { return iconX(potIcon(slot)); }
    int potSlots() const {                               // AbstractPlayer.potionSlots: 3, Potion Belt's onEquip +2
        int n = kPotionSlots - (run.asc >= 11 ? 1 : 0);
        for (auto& r : run.relics) if (r.def && !std::strcmp(r.def->id, "Potion Belt")) n += 2;
        return n;
    }
    int iconAt(int px, int py) const {
        if (py < kIconY - 2 || py > kIconY + 24) return -1;
        for (int i = 0; i < 8; i++) if ((i < 6 || iconPot(i) >= 0) && px >= iconX(i) - 1 && px < iconX(i) + 23) return i;
        return -1;
    }
    float bandZ = 0;   // drawn again over the map view, which covers the touch screen below it
    // TopPanel's button angles (degrees, counter-clockwise as libGDX draws them; angleLerpSnap 12/s): while its screen
    // is open the deck or map rocks (sin of a 4/s timer, 15 degrees) and settings spins (300 degrees/s; it has no
    // screen yet); focused it leans (deck 15, map 10, settings -90) and gets an additive copy at 25%; else rest (map -5).
    float deckAngle = 0, mapAngle = -5, settingsAngle = 0, rotateTimer = 0;
    void updateIconAngles() {
        const float dt = 1.0f / 60;
        auto snap = [&](float& v, float to) { v = ease::follow(v, to, dt * 12); if (std::fabs(v - to) < 0.003f) v = to; };
        if (viewPile == 1) { rotateTimer += dt * 4; snap(deckAngle, std::sin(rotateTimer) * 15); }
        else snap(deckAngle, barFocus == 3 ? 15.0f : 0.0f);
        if (viewPile == 4) { rotateTimer += dt * 4; snap(mapAngle, std::sin(rotateTimer) * 15); }
        else snap(mapAngle, barFocus == 4 ? 10.0f : -5.0f);
        if (st.on) { settingsAngle += dt * 300; if (settingsAngle > 360) settingsAngle -= 360; }   // while its screen is up
        else snap(settingsAngle, barFocus == 5 ? -90.0f : 0.0f);
    }
    void potionFx() {
        bool tick = bandZ == 0;
        for (int i = 0; i < potSlots(); i++) {
            if (potFlash[i] <= 0) continue;
            float d = potFlash[i];
            if (tick) potFlash[i] = std::max(0.0f, potFlash[i] - 1.0f / 60);
            int sprIdx = -1;
            if (potions[i]) { if (const PotionText* pt = potionText(potions[i])) sprIdx = pt->sprS; }
            else sprIdx = potFlashSpr[i];
            if (potFlash[i] <= 0) potFlashSpr[i] = -1;
            if (sprIdx < 0) continue;
            float sc = ease::lerp(1, 16, ease::exp10In(d));
            float p2 = d <= 0.5f ? 2 * d * d : 1 - 2 * (d - 1) * (d - 1);   // Interpolation.pow2
            float al = d > 0.3f ? ease::lerp(0.4f, 0.05f, p2) : d * 2;
            float x = potX(i) + 11, y = kIconY + 11, z = 0.97f + i * 0.001f;   // over everything on the touch screen
            C2D_ImageTint t; C2D_AlphaImageTint(&t, al);
            const C2D_Image fi = img(g_sheet, sprIdx); imageFilter(fi, true, true);   // up to 16 times its size: smoothed
            C2D_DrawImageAtRotated(fi, x, y, z, 0, &t, sc, sc);
            additive(true); C2D_DrawImageAtRotated(fi, x, y, z + 0.0005f, 0, &t, sc, sc); additive(false); imageFilter(fi, false, true);
        }
        for (size_t i = 0; i < potLeave.size();) {
            PotLeave& l = potLeave[i];
            if (tick) l.t += 1.0f / 60 / 0.3f;
            if (l.t >= 1) { potLeave.erase(potLeave.begin() + i); continue; }
            float e = ease::pow2Out(l.t);
            C2D_ImageTint t; C2D_AlphaImageTint(&t, 1 - l.t);
            C2D_DrawImageAtRotated(img(g_sheet, l.spr), potX(l.slot) + 11, kIconY + 11 - 10 * e, 0.41f + bandZ, 0, &t, 1 + 0.3f * e, 1 + 0.3f * e);
            i++;
        }
    }
    void iconRow() {
        PROF("icons");
        if (bandZ == 0) updateIconAngles();   // once a frame (the band is drawn twice over the map)
        static const int kSpr[8] = {spr::ui_potion_slot, spr::ui_potion_slot, spr::ui_potion_slot, spr::ui_deck, spr::ui_map, spr::ui_settings, spr::ui_potion_slot, spr::ui_potion_slot};
        C2D_DrawImageAt(img(g_sheet, spr::ui_bar), 0, kIconY, 0.38f + bandZ, nullptr, 320.0f / 400, 1);   // the game's bar, 22 px band
        for (int i = 0; i < 8; i++) {
            const int ps = iconPot(i);
            if (i >= 6 && ps < 0) continue;
            bool lit = i == barFocus || (ps >= 0 && (ps == potOpen || ps == potAim));
            approach(iconPop[i], lit ? 1.2f : 1.0f, 8.0f / 60, 0.003f);
            float x = iconX(i) + 11, y = kIconY + 11;
            if (ps >= 0 && potions[ps]) {
                const PotionText* pt = potionText(potions[ps]);
                if (pt) {
                    C2D_DrawImageAtRotated(img(g_sheet, pt->sprS), x, y, 0.40f + bandZ, 0, nullptr, iconPop[i], iconPop[i]);
                    rainbowOver(pt, false, x - 11 * iconPop[i], y - 11 * iconPop[i], 0.40f + bandZ, iconPop[i], 1);
                }
            } else {
                C2D_ImageTint t; C2D_AlphaImageTint(&t, ps >= 0 ? 0.75f : 1.0f);   // PLACEHOLDER_COLOR: 75% white
                float deg = i == 3 ? deckAngle : i == 4 ? mapAngle : i == 5 ? settingsAngle : 0;
                float rad = -deg * 3.14159265f / 180;           // libGDX turns counter-clockwise, y up
                C2D_DrawImageAtRotated(img(g_sheet, kSpr[i]), x, y, 0.40f + bandZ, rad, &t, iconPop[i], iconPop[i]);
                if (i >= 3 && i == barFocus) {
                    C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 255, 255, 64), 0);
                    additive(true);
                    C2D_DrawImageAtRotated(img(g_sheet, kSpr[i]), x, y, 0.401f + bandZ, rad, &g, iconPop[i], iconPop[i]);
                    additive(false);
                }
            }
            if (i == barFocus) {                                 // the controller reticle (renderReticle) on the focused one
                C2D_Image rc = img(g_sheet, spr::ui_reticle); const float pi = 3.14159265f, r = 12;
                C2D_DrawImageAtRotated(rc, x - r + 4.5f, y - r + 4.5f, 0.405f, 0, nullptr, 1, 1);
                C2D_DrawImageAtRotated(rc, x + r - 4.5f, y - r + 4.5f, 0.405f, pi / 2, nullptr, 1, 1);
                C2D_DrawImageAtRotated(rc, x + r - 4.5f, y + r - 4.5f, 0.405f, pi, nullptr, 1, 1);
                C2D_DrawImageAtRotated(rc, x - r + 4.5f, y + r - 4.5f, 0.405f, -pi / 2, nullptr, 1, 1);
            }
        }
        char b[16]; std::snprintf(b, sizeof b, "%d", (int)c->masterDeck.size());
        drawText(F_TINY, b, iconX(3) + 22, kIconY + 13, 0.401f + bandZ, C(255, 255, 255), 2);
        relicShelf();
        potionFx();
    }
    // Relics live where the original hangs them: a row under the top panel (AbstractRelic.renderInTopPanel), here on
    // the top screen, where they also flash as they fire. 24 px apart from the left edge; past sixteen the step
    // shrinks so the row always fits (they overlap like stacked cards instead of paging). Each: its outline in
    // PASSIVE_OUTLINE_COLOR, the art (grey once used up), the counter, flash()'s three swelling copies over 2 s.
    // The touch bar keeps the relics' outlines cut into the wood between the potions and the deck: tapping them
    // opens the relic tray (viewPile 6), whose picked relic is read on the top screen and glows in the row.
    static constexpr float kRowY = 35, kRowX = 18, kRowStep = 24;
    int relicSel = -1;                  // the tray's picked relic (index into run.relics)
    // The popup's motion: popT 0->1 as it comes in (rising; sliding from the arrow's side when stepped), popOut 1->0
    // as the last one leaves; trayK the tray relics' sizes, eased as cardScaleLerpSnap does (7.5/s).
    int popShown = -1, popDir = 0; float popT = 1, popOut = 0; const RelicDef* popDef = nullptr; std::vector<float> trayK;
    static C2D_Image relicImg(const RelicDef* d, bool outline = false) { const int i = (int)(d - kRelicDefs), own = sts::modding::ownRelics(); return i >= own ? modui::relic(i - own, outline ? 2 : 1) : img(g_relics, i + (outline ? own : 0)); }
    static C2D_Image relicImgL(const RelicDef* d) { const int m = (int)(d - kRelicDefs) - sts::modding::ownRelics(); return m >= 0 ? modui::relic(m, 0) : img(g_relicsL, (int)(d - kRelicDefs)); }
    static const spr::RelicText* relicText(const RelicDef* d) { int i = (int)(d - kRelicDefs); const int own = sts::modding::ownRelics(); return i < 0 || i >= kRelicDefCount ? nullptr : i < own ? &spr::kRelicText[i] : &modui::relTexts[i - own]; }
    float rowStep() const { int n = (int)run.relics.size(); return n <= 1 ? kRowStep : std::min(kRowStep, (400 - 2 * kRowX) / (n - 1.0f)); }
    std::vector<int> flyingSlots;           // relics still flying to the bar (a room draws them): their slots wait empty
    // The counter to show: in a fight, the fight's live one (Velvet Choker, Pen Nib ...); Du-Vu Doll counts the deck's curses
    int relicCount(int i) const {
        const OwnedRelic& r = run.relics[i];
        if (!std::strcmp(r.def->id, "Du-Vu Doll")) { int n = 0; for (auto& rc : run.deck) if (rc.def->type == CardType::Curse) n++; return n; }
        if (c && !roomless && c->inCombat && i < (int)c->relicCounter.size() && i < (int)c->relics.size() && c->relics[i] == r.def) return c->relicCounter[i];
        return r.counter;
    }
    bool relicGray(int i) const { return run.relics[i].gray || relicUsedUp(run.relics[i].def, relicCount(i)); }
    // The description as it stands (setCounter, onMasterDeckChange): used up, the last charge, Du-Vu Doll's count
    std::string relicDescNow(int i) const {
        const RelicDef* d = run.relics[i].def; const spr::RelicText* rt = relicText(d); if (!rt) return "";
        const int n = relicCount(i);
        if (relicUsedUp(d, n)) return "This relic is used up.";                                    // tutorials.json "Relic Tip" TEXT[2]
        if (n == 1 && (!std::strcmp(d->id, "Omamori") || !std::strcmp(d->id, "Matryoshka"))) return rt->desc[1];
        if (n > 0 && !std::strcmp(d->id, "Du-Vu Doll")) return std::string(rt->desc[0]) + "1" + rt->desc[1] + rt->desc[3] + std::to_string(n) + " #rCurses.";
        return relicDescription(d, rt->desc, rt->descCount, ".");
    }
    // ShaderHelper's GRAYSCALE around one draw
    template <class Draw> static void grayDraw(bool on, Draw&& draw) {
        if (on) { C2D_Flush(); C2D_SetTintMode(C2D_TintLuma); }
        draw();
        if (on) { C2D_Flush(); C2D_SetTintMode(C2D_TintSolid); }
    }
    int bloodWas = -1;                      // outside a fight, onBloodied / onNotBloodied: Meat on the Bone and Red Skull
    void tickBlood() {
        if (!c) return;
        const int now = c->player.currentHealth <= c->player.maxHealth / 2.0f;
        if (bloodWas >= 0 && now != bloodWas && !fighting())
            for (auto& r : run.relics) if (!std::strcmp(r.def->id, "Meat on the Bone") || !std::strcmp(r.def->id, "Red Skull")) { r.pulse = now; if (now) r.flash = 2; }
        bloodWas = now;
    }
    void relicRowTop() {
        const float z = 0.33f + barZ, step = rowStep();
        bool tick = barMain || viewPile;   // once a frame: the row is drawn again over the views
        if (barMain) tickBlood();
        for (int i = 0; i < (int)run.relics.size(); i++) {
            OwnedRelic& r = run.relics[i];
            if (std::find(flyingSlots.begin(), flyingSlots.end(), i) != flyingSlots.end()) continue;
            float x = kRowX + i * step, zi = z + i * 0.0004f;
            if (tick && barMain && r.flash > 0 && (r.flash -= 1.0f / 60) <= 0) r.flash = r.pulse ? 1 : 0;   // updateFlash
            C2D_ImageTint o; C2D_PlainImageTint(&o, C(0, 0, 0, 84), 1);   // PASSIVE_OUTLINE_COLOR (0, 0, 0, 0.33)
            C2D_DrawImageAtRotated(relicImg(r.def, true), x, kRowY, zi, 0, &o, 1, 1);
            const bool gray = relicGray(i);
            C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 255, 255), 1);
            grayDraw(gray, [&] { C2D_DrawImageAtRotated(relicImg(r.def), x, kRowY, zi + 0.0001f, 0, gray ? &g : nullptr, 1, 1); });
            if (viewPile == 6 && i == relicSel) {                // read in the tray: the hover glow, a size up
                C2D_ImageTint h; C2D_PlainImageTint(&h, C(255, 255, 255, 90), 0);
                additive(true); C2D_DrawImageAtRotated(relicImg(r.def), x, kRowY, zi + 0.0002f, 0, &h, 1.15f, 1.15f); additive(false);
            }
            if (r.flash > 0) {                                     // renderFlash: exp10In(0, 4, t / 2), alpha t * 0.2
                float tmp = 4 * ease::exp10In(r.flash / 2);
                C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * std::min(1.0f, r.flash * 0.2f))), 0);
                additive(true);
                const float lk = 44.0f / 72;                       // the 72 px picture: the bar's went blocky at 5x
                for (float k2 : {1.0f, 0.66f, 1.0f / 3}) C2D_DrawImageAtRotated(relicImgL(r.def), x, kRowY, zi + 0.0003f, 0, &t, (1 + tmp * k2) * lk, (1 + tmp * k2) * lk);
                additive(false);
            }
            const int cnt = relicCount(i);
            if (cnt > -1) {
                char b[12]; std::snprintf(b, sizeof b, "%d", cnt);
                drawText(F_TINY, b, x + 10, kRowY + 2, zi + 0.0003f, C(255, 255, 255), 2);
            }
        }
    }
    // The touch bar's share: each relic's outline cut into the bar (dark, with a light lip a pixel under it, as the
    // groove beside the potions), packed tighter as more come; one lights while its relic flashes up top.
    static constexpr float kShelfX1 = 240;
    float shelfX0() const { return potSlots() > 3 ? 136 : 92; }   // Potion Belt's two slots push the shelf right (4 relics shown)
    bool onShelf(int px, int py) const { return py >= kIconY - 2 && py <= kIconY + 24 && px >= shelfX0() - 12 && px <= kShelfX1 + 8; }
    void relicShelf() {
        PROF("shelf");
        const float yc = kIconY + 11;
        {   // a strip sunk into the bar (darker, shadowed along its top, a light lip along its bottom), apart from the
            // potions by the gap after the third one; corners cut a pixel so it reads as pressed in, not pasted on
            const float x0 = shelfX0() - 12, x1 = 240, y0 = kIconY + 2, y1 = kIconY + 21, z0 = 0.399f + bandZ;
            u32 fill = C(0, 0, 0, 60);
            C2D_DrawRectSolid(x0 + 1, y0, z0, x1 - x0 - 2, y1 - y0, fill);
            C2D_DrawRectSolid(x0, y0 + 1, z0, 1, y1 - y0 - 2, fill);
            C2D_DrawRectSolid(x1 - 1, y0 + 1, z0, 1, y1 - y0 - 2, fill);
            C2D_DrawRectSolid(x0 + 1, y0, z0, x1 - x0 - 2, 2, C(0, 0, 0, 50));            // the shadow under its top edge
            C2D_DrawRectSolid(x0 + 1, y1, z0, x1 - x0 - 2, 1, C(255, 255, 255, 34));       // the lip
        }
        // Six slots, 25 px apart, never closer. Past six, the first slot is a fanned stack of the older relics (up
        // to three edges showing behind the top one) and the five newest sit beside it; the tray has them all.
        const int n = (int)run.relics.size(), kSlots = potSlots() > 3 ? 4 : 6;
        const float kShelfX0 = shelfX0();
        const float k = 0.52f, step = 25;                          // the 44 px outline: about 15 px of relic
        const int older = n > kSlots ? n - (kSlots - 1) : 0;      // relics folded into the stack
        auto shape = [&](const OwnedRelic& r, int i, float x, float y, float z, bool back) {
            bool sel = viewPile == 6 && i == relicSel;
            // a plain dark silhouette; the stack's back ones lighter so their edges show; the tray's pick warm
            C2D_ImageTint cut; C2D_PlainImageTint(&cut, sel ? C(120, 96, 40) : back ? C(84, 100, 110) : C(18, 24, 30), 1);
            C2D_DrawImageAtRotated(relicImg(r.def, true), x, y, z + 0.0001f, 0, &cut, k, k);
        };
        auto glow = [&](const OwnedRelic& r, float x, float z, float f) {   // fills with light while it flashes up top
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 200, 120, (u8)(255 * std::min(1.0f, f * 0.4f))), 1);
            additive(true); C2D_DrawImageAtRotated(relicImg(r.def, true), x, yc, z, 0, &t, k, k); additive(false);
        };
        float z = 0.40f + bandZ;
        if (older) {
            int layers = std::min(older, 4);                       // the top one and up to three behind it
            float f = 0;
            for (int i = 0; i < older; i++) f = std::max(f, run.relics[i].flash);
            for (int l = layers - 1; l >= 0; l--) {                // back to front: each edge 3 px left of the next
                int i = older - 1 - l;
                shape(run.relics[i], i, kShelfX0 + 6 - 3 * l, yc, z, l > 0);
                z += 0.0004f;
            }
            if (f > 0) glow(run.relics[older - 1], kShelfX0 + 6, z + 0.0002f, f);
        }
        for (int i = older; i < n; i++) {
            float x = kShelfX0 + (older ? 6 + (i - older + 1) * step : (i - older) * step);
            shape(run.relics[i], i, x, yc, z, false);
            if (run.relics[i].flash > 0) glow(run.relics[i], x, z + 0.0002f, run.relics[i].flash);
            z += 0.0004f;
        }
    }
    // The relics that ring when clicked on the bar (their update): the sound, flash()
    void relicRung(int i) {
        OwnedRelic& r = run.relics[i]; const char* id = r.def->id;
        const char* key = !std::strcmp(id, "Damaru") ? "DAMARU" : !std::strcmp(id, "Tingsha") ? "TINGSHA" : !std::strcmp(id, "Singing Bowl") ? "SINGING_BOWL" : !std::strcmp(id, "Calling Bell") ? "BELL" : nullptr;
        if (!key) return;
        sfx::play(key, 1, 1 + (*key == 'B' ? frand(-0.3f, -0.2f) : frand(-0.2f, 0.1f))); r.flash = 2;
    }
    // The relic tray (viewPile 6): every relic at the bar art's size, six to a row; a tap reads it on the top screen.
    static constexpr float kTrayX = 32, kTrayY = 56, kTrayW = 51, kTrayH = 54;
    int trayAt(int px, int py) const {
        int col = (int)std::floor((px - kTrayX + kTrayW / 2) / kTrayW), row = (int)std::floor((py + viewScroll - kTrayY + kTrayH / 2) / kTrayH);
        int i = row * 6 + col;
        return col >= 0 && col < 6 && row >= 0 && i < trayN() ? i : -1;
    }
    void trayOverlay() {                                  // after everything else on the touch screen (call order)
        if (viewPile != 6) return;
        float a = std::min(1.0f, viewT * 4);
        C2D_DrawRectSolid(0, kIconY + 24, 0.95f, 320, 240, C(14, 18, 30, (u8)(240 * a)));   // the bar stays readable above
        trayBottom(a);
    }
    void trayBottom(float a) {
        for (int i = 0; i < (int)run.relics.size(); i++) {
            float x = kTrayX + (i % 6) * kTrayW, y = kTrayY + (i / 6) * kTrayH - viewScroll + (i < (int)viewRise.size() ? viewRise[i] : 0);
            if (y < -30 || y > 270) continue;
            const OwnedRelic& r = run.relics[i];
            const float k = i < (int)trayK.size() ? trayK[i] : 0.75f;   // the 72 px art (54 px frame, ~28 px of relic); picked, larger
            if (i == relicSel) rewardHalo(x, y, a, kGold);
            C2D_ImageTint o; C2D_PlainImageTint(&o, C(0, 0, 0, (u8)(84 * a)), 1);
            C2D_DrawImageAtRotated(relicImgL(r.def), x, y + 1, 0.941f, 0, &o, k * 1.06f, k * 1.06f);
            const float al = i == relicSel || relicSel < 0 ? a : a * 0.55f; const bool gray = relicGray(i);
            C2D_ImageTint t; if (gray) C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * al)), 1); else C2D_AlphaImageTint(&t, al);
            grayDraw(gray, [&] { C2D_DrawImageAtRotated(relicImgL(r.def), x, y, 0.961f, 0, &t, k, k); });
        }
        const auto ex = trayExtras();
        for (int j = 0, i = (int)run.relics.size(); j < (int)ex.size(); j++, i++) {   // the blights, then the modifiers
            float x = kTrayX + (i % 6) * kTrayW, y = kTrayY + (i / 6) * kTrayH - viewScroll + (i < (int)viewRise.size() ? viewRise[i] : 0);
            if (y < -30 || y > 270) continue;
            const float k = (i < (int)trayK.size() ? trayK[i] : 0.75f) * extraK(ex[j]);
            if (i == relicSel) rewardHalo(x, y, a, kGold);
            C2D_ImageTint t; C2D_AlphaImageTint(&t, i == relicSel || relicSel < 0 ? a : a * 0.55f);
            C2D_DrawImageAtRotated(extraImg(ex[j], 2), x, y, 0.961f, 0, &t, k, k);
        }
        returnButton(0.97f);
    }
    // ...and its top screen: the picked relic as the reward screen shows one (art, name, description, flavour,
    // the not-ported note), or what the tray is.
    void trayTop(float a) {
        if (relicSel >= 0 || popOut > 0) C2D_DrawRectSolid(-8, 0, 0.94f, 416, 240, C(0, 0, 0, (u8)(230 * a)));   // fadeColor: black at 0.9
        const int nr = (int)run.relics.size();
        if (relicSel >= nr && relicSel < trayN()) {
            const float e = ease::pow2Out(popT);
            extraPopup(trayExtras()[relicSel - nr], a * e, relicSel > 0, relicSel + 1 < trayN(), std::floor(popDir * 18 * (1 - e)), popDir ? 0 : std::floor(14 * (1 - e)));
            return;
        }
        if (relicSel < 0 || relicSel >= nr) {
            if (popOut > 0 && popDef) {                            // the last one sinking away as it fades
                relicPopup(popDef, a * popOut, false, false, 0, std::floor(10 * (1 - popOut)));
                return;
            }
            backdrop(0.9401f, a, fadeRgb(2));
            char t[48]; std::snprintf(t, sizeof t, "%s (%d)", tr("Relics"), (int)run.relics.size());
            ribbon(t, g_rules.blights.empty() ? 70 : 84, 0.95f, a);
            showRelics(g_rules.blights.empty() ? 116 : 126, 0.95f, a);
            drawText(F_BODY, tr("Tap one to read it."), 200, 218, 0.955f, withAlpha(kCream, a), 1);
            return;
        }
        float e = ease::pow2Out(popT);
        relicPopup(run.relics[relicSel].def, a * e, relicSel > 0, relicSel + 1 < trayN(),
                   std::floor(popDir * 18 * (1 - e)), popDir ? 0 : std::floor(14 * (1 - e)), relicDescNow(relicSel).c_str());
    }
#if defined(STS3DS_DEV) && defined(STS3DS_TEXTAUDIT)
    struct { int lines; float over, quoteOver; } auditRelic{};   // px past the box, for the text audit
#endif
    // SingleRelicViewPopup at 0.27 (the panel's ink fills the top screen's height), its centre 3 px above the
    // screen's: the panel, the tier's frame, the large art over its outline at 0.5 black, the name
    // (SCP_cardDescFont), "<tier> Relic" in the tier's colour, the description centred on -140, the flavour quote
    // on -310 (ZillaSlab italic), and the arrows at +-400 when there is a relic either side.
    // AbstractRelic.renderLock: RELIC_LOCK over its outline, in the class's colour (RelicViewScreen's *_OUTLINE_COLOR)
    static void drawRelicLock(const RelicDef* d, float x, float y, float z, float k, float a) {
        const u32 oc = d->color == RelicColor::Red ? C(255, 101, 99) : d->color == RelicColor::Green ? C(127, 255, 0)
                     : d->color == RelicColor::Blue ? C(135, 206, 235) : d->color == RelicColor::Purple ? C(238, 130, 238) : C(0, 0, 0);
        C2D_ImageTint o; C2D_PlainImageTint(&o, (oc & 0x00FFFFFF) | ((u32)(168 * a) << 24), 1);
        C2D_DrawImageAtRotated(img(g_ftue, spr::ftue::lockOutline), x, y, z, 0, &o, k, k);
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAtRotated(img(g_ftue, spr::ftue::lock), x, y, z + 0.001f, 0, &t, k, k);
    }
    bool relicUnseen = false;                                      // set round the Relic Collection's call
    void relicPopup(const RelicDef* d, float a, bool prev, bool next, float ox = 0, float oy = 0, const char* now = nullptr) {   // now: an owned one's description as it stands
        const spr::RelicText* rt = relicText(d);
        if (!rt) return;
        const bool lk = !now && isRelicLocked(d->id);              // the Relic Collection's: the lock, "Locked", no tier or quote
        const bool un = !lk && relicUnseen;                        // and one not met yet: its black shape, "Unknown"
        const float k = 0.27f, cx = 200 + ox, cy = 117 + oy, z = 0.95f;
        auto at = [&](float sx, float sy) { return std::pair{cx + sx * k, cy - sy * k}; };   // the game's offsets (y up)
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        auto [px, py] = at(-4.5f, -29);                            // relicPopup's ink centre: (955.5, 569) of 1920 x 1080
        C2D_DrawImageAtRotated(img(g_sheet, spr::relic_popup), px, py, z, 0, &t, 1, 1);
        int frame = un ? spr::relic_frame_common : d->tier == RelicTier::Boss ? spr::relic_frame_boss : d->tier == RelicTier::Uncommon ? spr::relic_frame_uncommon
                  : d->tier == RelicTier::Rare || d->tier == RelicTier::Shop || d->tier == RelicTier::Special ? spr::relic_frame_rare
                  : spr::relic_frame_common;
        auto [fx, fy] = at(-1.5f, 69);                             // the frames' ink centre: (958.5, 471)
        C2D_DrawImageAtRotated(img(g_sheet, frame), fx, fy, z + 0.001f, 0, &t, 1, 1);
        auto [rx, ry] = at(0, 76);                                 // RELIC_OFFSET_Y
        C2D_ImageTint o; C2D_PlainImageTint(&o, un ? C(255, 255, 255, (u8)(191 * a)) : C(0, 0, 0, (u8)(128 * a)), 1);
        if (un) C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * a)), 1);
        if (lk) drawRelicLock(d, rx, ry, z + 0.002f, 1, a);
        else {
            C2D_DrawImageAtRotated(relicImgL(d), rx, ry, z + 0.002f, 0, &o, 1.06f, 1.06f);
            C2D_DrawImageAtRotated(relicImgL(d), rx, ry, z + 0.003f, 0, &t, 1, 1);
        }
        // The text keeps the original's order and bands, respaced for the 3DS's fonts (larger than 0.27 of the
        // game's): the name and "<tier> Relic" stacked above the frame, the description centred between the frame
        // and the panel's rule (source y 770: 179 here), the quote centred between the rule and the panel's foot.
        u8 al = (u8)(255 * a);
        auto withA = [&](u32 c) { return (c & 0x00FFFFFF) | (u32)al << 24; };
        const char* title = lk ? spr::kRelicPopupText[8] : un ? spr::kRelicPopupText[9] : rt->name;
        { ui::Fit fit(F_BOLD, title, 146); drawText(F_BOLD, title, cx, cy - 92, z + 0.004f, withA(kCream), 1); }   // the panel's solid part: y 22-227
        u32 tc = d->tier == RelicTier::Boss ? C(255, 101, 99) : d->tier == RelicTier::Uncommon ? C(135, 206, 235)
               : d->tier == RelicTier::Rare || d->tier == RelicTier::Shop || d->tier == RelicTier::Special ? kGold : kCream;
        if (!lk && !un) drawText(F_SMALL, relicTierName(d->tier).c_str(), cx, cy - 76, z + 0.004f, withA(tc), 1);
                const float kRule = cy + (770 - 540) * k, kFoot = cy + (947 - 540) * k - 3, kFrameBot = fy + 41;
        std::string desc = lk ? spr::kRelicPopupText[11] : un ? spr::kRelicPopupText[12] : now ? now : relicDescription(d, rt->desc, rt->descCount, ".");
        // cardDescFont_N's face at the card text's 9 px (0.27 of its 24 would be 6.5)
        bool ported = relicPorted(d);
        float band = kRule - (ported ? 3 : 10);                    // clear of the rule, and of the note above it
        // a long one: closer lines, then out to the panel's sides, so it stays between the frame and the rule
        std::vector<TextLine> tl = layoutRich(desc.c_str(), F_CARD, 136, kTipText);
        float lh = ui::lineHeight(F_CARD) + 1; const float room = band - kFrameBot;
        if (tl.size() * lh > room) lh = std::max(8.0f, std::floor(room / tl.size()));
        if (tl.size() * lh > room) { tl = layoutRich(desc.c_str(), F_CARD, 150, kTipText); lh = std::max(7.4f, std::min(ui::lineHeight(F_CARD) + 1, room / tl.size())); }
        const float dh = tl.size() * lh;
#if defined(STS3DS_DEV) && defined(STS3DS_TEXTAUDIT)
        auditRelic = {(int)tl.size(), dh - room, 0};
#endif
        drawRuns(tl, F_CARD, cx, std::floor((kFrameBot + band) / 2 - dh / 2 + 0.5f), lh, z + 0.004f, a, 1, false);
        if (!ported) drawText(F_TINY, "effect not ported yet", cx, kRule - 10, z + 0.004f, C(40, 52, 56, al), 1, false);
        float qlh = ui::lineHeight(ui::F_QUOTE);
        int ql = ui::wrappedLines(ui::F_QUOTE, rt->flavor, 136), qw = 136;
        if (ql * qlh > kFoot - kRule) { qw = 150; ql = ui::wrappedLines(ui::F_QUOTE, rt->flavor, qw); }
        float qgap = 0;                                            // still too tall: the lines closer
        if (ql * qlh > kFoot - kRule) { qgap = std::max(-3.0f, std::floor((kFoot - kRule) / ql - qlh)); qlh += qgap; }
#if defined(STS3DS_DEV) && defined(STS3DS_TEXTAUDIT)
        auditRelic.quoteOver = ql * qlh - (kFoot - kRule);
#endif
        if (!lk && !un) ui::drawWrapped(ui::F_QUOTE, rt->flavor, cx - qw / 2, std::floor(std::max(kRule + 2, (kRule + kFoot) / 2 - ql * qlh / 2) + 0.5f), qw, z + 0.004f, withA(kCream), 1, true, qgap);
        C2D_ImageTint h; C2D_AlphaImageTint(&h, a * 0.9f);
        if (prev) C2D_DrawImageAtRotated(img(g_sheet, spr::relic_popup_arrow), 200 - 400 * k, 117, z + 0.004f, 0, &h, 1, 1);
        if (next) drawCentred(img(g_sheet, spr::relic_popup_arrow), 200 + 400 * k, 117, z + 0.004f, 0, &h, -1, 1);
    }
    // RelicAboveCreatureEffect (1.5 s over the player's hitbox centre): fades in (exp5In over the first half second),
    // rises 60 px (lerp 5/s) and drifts up 12 px/s, growing 1x to 2.5x, its outline at half alpha and an additive shine
    // a size ahead; AbstractGameEffect fades it over the last 0.75 s.
    struct RelicFx { const RelicDef* def; float x, y, offY = 0, t = 1.5f; };
    std::vector<RelicFx> relicFx;
    void relicEvent(const CombatEvent& e) {
        if (e.value < 0 || e.value >= (int)run.relics.size()) return;
        if (e.kind == CombatEvent::RelicFlash) {
            OwnedRelic& r = run.relics[e.value];
            if (e.text.empty()) r.flash = 2;
            else if (e.text == "gray") r.gray = true;
            else if (e.text == "ungray") r.gray = false;
            else if (e.text == "stop") r.pulse = false;            // the glow under way still fades out
            else if (e.text == "pulseon") r.pulse = true;
            else if (e.text == "pulse" || !r.pulse) { r.flash = 1; r.pulse = true; }   // beginLongPulse; "pulsenew"
            return;
        }
        const Creature* who = e.who ? e.who : &c->player;           // RelicAboveCreatureAction: over its creature
        relicFx.push_back({run.relics[e.value].def, creatureX(who), hbCY(who)});
    }
    void drawRelicFx() {
        PROF("relicfx");
        const float dt = 1.0f / 60, k = 400.0f / 1920 * 128 / 72;   // the room's scale, on the 72 px art
        for (size_t i = 0; i < relicFx.size();) {
            RelicFx& f = relicFx[i];
            f.t -= dt; if (f.t < 0) { relicFx.erase(relicFx.begin() + i); continue; }
            f.offY = ease::follow(f.offY, (run.cls == PlayerClass::Defect ? 140.0f : 60.0f) * 400 / 1920, dt * 5);   // over the orbs
             f.y -= dt * 12 * 400 / 1920;
            float a = f.t > 1 ? 1 - ease::exp5In((f.t - 1) * 2) : 1;   // exp5In.apply(1, 0, ..)
            if (f.t < 0.75f) a = f.t / 0.75f;
            float y = f.y - f.offY, sc = k * (2.5f - f.t), sh = k * (2.7f - f.t);
            C2D_Image im = relicImgL(f.def);
            C2D_ImageTint o; C2D_PlainImageTint(&o, C(0, 0, 0, (u8)(255 * a / 2)), 1);
            C2D_DrawImageAtRotated(im, f.x, y, 0.80f, 0, &o, sc * 1.04f, sc * 1.04f);
            C2D_ImageTint w; C2D_AlphaImageTint(&w, a);
            C2D_DrawImageAtRotated(im, f.x, y, 0.801f, 0, &w, sc, sc);
            C2D_ImageTint s2; C2D_PlainImageTint(&s2, C(255, 255, 255, (u8)(255 * a / 4)), 0);
            additive(true);
            for (float sz : {sh, k * (3.0f - f.t)}) C2D_DrawImageAtRotated(im, f.x, y, 0.802f, 0, &s2, sz, sz);
            additive(false);
            i++;
        }
    }
    // PotionPopUp under the slot: the game's art, "Throw" / "Drink" in cream (grey when it can't be used now), "Discard"
    // in red, the focused half lit for a pad, the potion's tip beside it. It opens out of the slot (0.15 s: from 0.85,
    // fading in) and the touch screen behind it dims a little.
    float potA = 0; int potShown = -1;
    void tickPotionView() {
        if (potOpen != potShown) { potShown = potOpen; potA = 0; }
        if (potOpen >= 0) potA = std::min(1.0f, potA + 1.0f / 60 / 0.2f);
    }
    void potionPopup() {
        PROF("potpop");
        tickPotionView();
        if (potOpen < 0 || !potions[potOpen]) return;
        const PotionDef* p = potions[potOpen];
        const float o = std::min(1.0f, potA / 0.75f), e = 1 - (1 - o) * (1 - o) * (1 - o), k = 0.85f + 0.15f * e;
        C2D_DrawRectSolid(0, 22, 0.895f, 320, 218, C(0, 0, 0, (u8)(80 * o)));   // the band stays: the slots are on it
        float cx = potPopX(potOpen), x0 = cx - 60, y0 = kPotPopY;
        // grown about the slot's foot (the popup hangs from it)
        auto X = [&](float x) { return cx + (x - cx) * k; };
        auto Y = [&](float y) { return y0 + (y - y0) * k; };
        C2D_ImageTint bt; C2D_AlphaImageTint(&bt, o);
        C2D_DrawImageAt(img(g_sheet, spr::pot_pop_bg), X(x0), Y(y0), 0.90f, &bt, k, k);
        if (buttonsMode) {
            C2D_ImageTint t; C2D_AlphaImageTint(&t, 0.5f * o);
            additive(true); C2D_DrawImageAt(img(g_sheet, potSel ? spr::pot_pop_bot : spr::pot_pop_top), X(x0), Y(y0), 0.901f, &t, k, k); additive(false);
        }
        if (e < 0.98f) return;                          // the words once it has opened
        const bool can = potionLit(potOpen);
        // on each half's own middle (the art's ink: top 15-106 x 14-56, bottom 14-106 x 58-88), by the words' ink
        // (the top half's face starts under the slot's notch: its middle is lower than the ink box says)
        drawTextInkCentred(F_BOLD, p->isThrown ? tr("Throw") : tr("Drink"), x0 + 60.5f, y0 + 38, 0.902f, can ? kCream : C(128, 128, 128));
        drawTextInkCentred(F_BOLD, tr("Discard"), x0 + 60, y0 + 74, 0.902f, kRed);   // RED_TEXT_COLOR
        // the potion's tip beside it (the game shows it on hover), fading in with the words
        const PotionText* pt = potionText(p); if (!pt) return;
        // potion.tips: its own, then a tip for each keyword it adds (the pop-up's "Discard this potion" hints never show in
        // the game: the potion's tips take the frame's one tip slot first)
        const std::string desc = potionDescription(pt, potency(p));
        std::vector<const char*> heads{pt->name}, text{desc.c_str()};
        for (auto* k : potionKeywords(p->id)) { heads.push_back(k->header); text.push_back(k->desc); }
        const float tx = cx + 64 + 150 <= 318 ? cx + 64 : cx - 64 - 150, ty0 = y0 + 6;
        const TipStack ts = fitTips(text, 130, 236 - ty0, 1);
        for (size_t i = 0; i < text.size(); i++) {
            const float h = ts.h[i], ty = ty0 + ts.y[i];
            draw(g_sheet, spr::ui_tips_top, tx, ty, 0.90f);
            C2D_DrawImageAt(img(g_sheet, spr::ui_tips_mid), tx, ty + 15, 0.90f, nullptr, 1, (h - 30) / 15.0f);
            draw(g_sheet, spr::ui_tips_bot, tx, ty + h - 15, 0.90f);
            tipHeader([&] { drawText(tipHeadFont(heads[i], 130), heads[i], tx + 10, ty + 7, 0.91f, kGold, 0, true); });
            drawRuns(ts.body[i], ts.f, tx + 10, ty + 22, ts.lh, 0.91f, 1, 0, true);   // tipBodyFont: no border, a shadow
        }
    }
    // The pile and map views' touch-screen half: the screen dimmed, the view's name and the game's line about it, the
    // map's legend (Legend: the room icons and their names), and the Return button bottom left, as in the game.
    void viewerBottom() {
        if (!viewPile) return;
        if (viewPile == 4) { mapBottom(); return; }
        float a = std::min(1.0f, viewT * 4);
        C2D_DrawRectSolid(0, 0, 0.93f, 320, 240, C(0, 0, 0, (u8)(215 * a)));
        if (viewPile == 6) return;                        // drawn last instead (trayOverlay), over the fight's prompts
        sortHeader(a);
        auto v = pileFor(viewPile);                       // the cards, four to a row at the hand's size, scrolling
        if (v.empty()) drawText(F_BOLD, tr("Empty"), 160, 100, 0.96f, C(170, 170, 170), 1);
        for (size_t i = 0; i < v.size(); i++) {
            float x = gridX0() + (i % 4) * 80.0f, y = gridY0() + (i / 4) * 108.0f - viewScroll + (i < viewRise.size() ? std::floor(viewRise[i]) : 0);
            if (y > 240 || y + 105 < 0) continue;
            bool chosen = viewPile == 5 && std::find(gsel.picked.begin(), gsel.picked.end(), gsel.offer[i]) != gsel.picked.end();
            // GridCardSelectScreen: a picked card glows until its confirmation is up; HandCardSelectScreen's leaves the hand
            // for the top screen (faded here). The one under the buttons' focus is a size up, as a hovered card is.
            const bool foc = (int)i == viewSel, left = chosen && gsel.fromHand;
            const float w = 72 + 12 * (i < viewGrow.size() ? viewGrow[i] : foc), gx = x - (w - 72) / 2, gy = y - (w - 72) * 0.7f, z = foc ? 0.9505f : 0.935f + (i % 4) * 0.004f;   // the focused one over its neighbours, under Return
            if (chosen && !left && !(gsel.confirmUp && gsel.need == 1)) pickedGlow(v[i], gx + w / 2, gy + w * 0.7f, w, z - 0.001f, a);
            if (foc && viewPile != 5) pickedGlow(v[i], gx + w / 2, gy + w * 0.7f, w, z - 0.001f, a);   // port: the one shown large above, tapped or under the buttons
            CardGrow grow(72, 84); drawCardFace(v[i], gx, gy, z, w, left ? a * 0.35f : a, viewPile == 5 && gsel.confirmUp && !chosen && !gsel.fromHand);
        }
        if (viewPile != 5) { returnButton(0.955f); return; }
        if (gsel.confirmUp || gsel.canCancel) returnButton(0.955f, spr::kGridSelectText[1]);
        if (gsel.confirmUp || gsel.anyNumber) confirmButton(0.956f);
    }
    // The map's touch-screen half: the sheet carries on from the top screen and fills it (the band is hidden), the legend sits in
    // the bottom right corner (the game's Legend is at the right edge) and Return bottom left.
    void legend(float a) {
        // Legend: legend2 at the screen's 240 / 1080, where the game puts it on the map (centred 250 px in from the right
        // edge and 600 up); the title 170 above its centre, then the six rooms 58 apart (the icon 95 left of the centre,
        // the label 50 right of the icon line), in AVAILABLE_COLOR. The game's 22 px label font would be 5 px here, so
        // the labels use the smallest readable size, left-aligned on the game's line.
        const float s = 240.0f / 1080, lx = 400 - 250 * s, ly = 240 - 600 * s;
        C2D_ImageTint lt; C2D_AlphaImageTint(&lt, a);
        C2D_Image lg = img(g_map, spr::map::map_legend);
        C2D_DrawImageAt(lg, lx - lg.subtex->width / 2.0f, ly + 5 - lg.subtex->height / 2.0f, 0.955f, &lt, 1, 1);
        const u32 ink = C(23, 33, 43, (u8)(255 * a));
        const C2D_Image yb = img(g_sheet, spr::btn_y); const float tw = textWidth(F_BOLD, spr::kLegendText[6]), bw = yb.subtex->width + 3.0f, ty = 240 - 780 * s + 1.5f;
        const bool badge = buttonsMode && legendSel < 0;       // port: Y opens the legend (out of the stylus's reach); it and the title are centred as one
        const float tx = badge ? lx + std::min(bw / 2, std::max(0.0f, 36 - tw / 2)) : lx;
        drawTextInkCentred(F_BOLD, spr::kLegendText[6], tx, ty, 0.957f, ink, 1, false);
        if (badge) {
            C2D_ImageTint yt; C2D_AlphaImageTint(&yt, a * 0.9f);
            C2D_DrawImageAt(yb, std::floor(tx - tw / 2 - bw), std::floor(ty - yb.subtex->height / 2.0f + 0.5f), 0.957f, &yt, 1, 1);
        }
        // Readability over the game's spacing: each icon packed from its own art at 13 px and drawn 1:1 on a whole
        // pixel, the rows 15 px apart from y 85 (the game's 58 is 13 px, where the icons ran together), on paper 10 px longer. The block is
        // centred on the paper (measured in Azahar: paper x 306..383, y 58 under the top curl to 170 at the roll):
        // icons 4 px left of the game's line, so the longest label ("Unknown") clears the right edge as far as the
        // icons clear the left, and the title 2 px lower, off the top curl.
        static const int kIc[] = {spr::map::map_event_leg, spr::map::map_shop_leg, spr::map::map_chest_leg, spr::map::map_rest_leg, spr::map::map_monster_leg, spr::map::map_elite_leg};
        const float ix = std::floor(lx - 95 * s) - 4;
        for (int i = 0; i < 6; i++) {
            float yc = 85.0f + 15 * i;
            C2D_Image ic = img(g_map, kIc[i]);
            C2D_ImageTint it; C2D_PlainImageTint(&it, ink, 1);        // LegendItem: the icon in the legend's colour too
            if (i == legendHover)                                      // hovered: scale / 1.2 instead of / 1.65
                C2D_DrawImageAtRotated(ic, ix, yc, 0.957f, 0, &it, 1.2f, 1.2f);   // port: 1.2, the rows are 14 px
            else C2D_DrawImageAt(ic, ix - std::floor(ic.subtex->width / 2.0f), yc - std::floor(ic.subtex->height / 2.0f), 0.957f, &it, 1, 1);
            ui::Fit fit(F_SMALL, spr::kLegendText[i], 51, 0.6f);           // a long name stays on the paper
            drawText(F_SMALL, spr::kLegendText[i], ix + 10, yc - inkMid(F_SMALL, 'n'), 0.957f, ink, 0, false);
        }
        if (legendHover >= 0 && a > 0.8f) {                            // TipHelper.renderGenericTip beside the legend
            auto body = layoutRich(spr::kLegendTip[legendHover][1], F_BODY, 130, kTipText);
            const float lh = ui::lineHeight(F_BODY), h = 9 + 15 + body.size() * lh + 7;
            const float tx = 300 - 150 - 4, ty = std::min(240 - h - 4, 85.0f + 15 * legendHover - 12);
            draw(g_sheet, spr::ui_tips_top, tx, ty, 0.958f);
            C2D_DrawImageAt(img(g_sheet, spr::ui_tips_mid), tx, ty + 15, 0.958f, nullptr, 1, (h - 30) / 15.0f);
            draw(g_sheet, spr::ui_tips_bot, tx, ty + h - 15, 0.958f);
            tipHeader([&] { drawText(F_SMALL, spr::kLegendTip[legendHover][0], tx + 10, ty + 7, 0.959f, kGold, 0, true); });
            drawRuns(body, F_BODY, tx + 10, ty + 22, lh, 0.959f, 1, 0, true);   // tipBodyFont: no border, a shadow
        }
    }
    int legendHover = -1;                     // the legend row under the stylus (LegendItem.hb.hovered), -1 none
    int demoLegend = -1;                      // dev captures: a legend row held hovered
    int legendSel = -1;                       // Y: the legend row the D-pad is on, -1 out of the legend
    bool demoNode = false;                    // dev captures: a room held hovered
    static RoomType legendRoom(int i) {
        static const RoomType k[] = {RoomType::Event, RoomType::Shop, RoomType::Treasure, RoomType::Rest, RoomType::Monster, RoomType::Elite};
        return i >= 0 && i < 6 ? k[i] : RoomType::None;
    }
    bool mapNodeAt(int tx, int ty, int& ox, int& oy) const {   // any room with paths under a touch-screen point
        const float sc = viewScroll + mapTouch();
        for (const auto& row : actMap.rows)
            for (const MapNode& n : row) {
                if (!n.hasEdges()) continue;
                float px, py; mapNodePos(n.x, n.y, -40, sc, px, py);
                if (std::hypot(tx - px, ty - py) < 12) { ox = n.x; oy = n.y; return true; }
            }
        ox = oy = -1; return false;
    }
    void mapBottom() {
        float a = std::min(1.0f, viewT * 4);
        C2D_DrawRectSolid(0, 0, 0.93f, 320, 240, C(0, 0, 0, (u8)(215 * a)));   // the room dimmed where the sheet ends
        drawMap(a, -40, -(240 + mapGap()));
        drawInkTools(a);
        if (mapDismissable) returnButton(0.957f);
        else if (scrollWait <= 0 && tipFader > 0) {      // renderDeckViewTip: TEXT[0], 80 up from the bottom, GOLD oscillating
            float ta = (0.33f + (std::cos(tipTimer) + 1) / 3) * tipFader * a;
            drawTextInkCentred(F_BOLD, tr("Select a Starting Room"), 160, 240 - 80 * 240.0f / 1080, 0.958f, (kGold & 0x00FFFFFF) | ((u32)(255 * ta) << 24), 1, false);
        }
    }
    // DrawPilePanel / DiscardPilePanel: the pile's art (popping to 1.75x when a card lands, scaleLerpSnap back) and its
    // count circle at the outer lower corner, which doesn't pop.
    void pileButton(int spr, int count, float cx, float cy, float sc, bool right) {
        C2D_DrawImageAtRotated(img(g_sheet, spr), cx, cy, 0.40f, 0, nullptr, sc, sc);
        C2D_Image cc = img(g_sheet, spr::ui_count);
        float ccx = cx + (right ? -15 : 15), ccy = cy + 13;
        C2D_DrawImageAtRotated(cc, ccx, ccy, 0.401f, 0, nullptr, 1, 1);
        char b[16]; std::snprintf(b, sizeof b, "%d", count);
        drawTextInkCentred(F_SMALL, b, ccx, ccy, 0.402f, C(255, 255, 255), 1, false);   // turnNumFont, white: no border, no shadow
    }
    // ExhaustPanel: shown once the exhaust pile has cards; a third-opaque black count circle with the count in purple,
    // and an ExhaustPileParticle every 0.05 s: a blur of dark blue-grey smoke that grows (bounceIn, 0.1 -> 0.5-0.7)
    // and fades over 2 s, turning.
    void exhaustPanel() {
        PROF("exh");
        bool has = !c->exhaustPile.empty() && panelsUp();       // hideCombatPanels takes it with the piles
        approach(exhX, has ? kExhCX : 360, 9.0f / 60, 0.5f);
        if (has && ++exhSpawn >= 3) {
            exhSpawn = 0;
            exhParts.push_back({exhX, kExhCY, (float)(std::rand() % 360), (std::rand() % 41 - 20) * 2.0f,
                                0.5f + (std::rand() % 21) / 100.0f, 2, 0.2f + (std::rand() % 21) / 100.0f});
        }
        soft(true);
        for (size_t i = 0; i < exhParts.size();) {
            ExhP& p = exhParts[i];
            p.x = exhX; p.rot += p.vr / 60; p.life -= 1.0f / 60;
            if (p.life <= 0) { exhParts.erase(exhParts.begin() + i); continue; }
            float sc = ease::lerp(p.ts, 0.1f, ease::bounceIn(p.life / 2));
            C2D_ImageTint t; C2D_PlainImageTint(&t, C((u8)((p.g + 0.1f) * 255), (u8)(p.g * 255), (u8)((p.g + 0.2f) * 255), (u8)(255 * p.life / 2)), 1);
            C2D_DrawImageAtRotated(img(g_sheet, spr::vfx_exhaust), p.x, p.y, 0.395f + i * 0.00001f, p.rot * 3.14159265f / 180, &t, sc, sc);
            i++;
        }
        soft(false);
        if (exhX > 340) return;
        C2D_ImageTint t; C2D_PlainImageTint(&t, C(0, 0, 0, 85), 1);
        C2D_DrawImageAtRotated(img(g_sheet, spr::ui_count_l), exhX, kExhCY, 0.40f, 0, &t, 1, 1);
        char b[16]; std::snprintf(b, sizeof b, "%d", (int)c->exhaustPile.size());
        drawTextInkCentred(F_BOLD, b, exhX, kExhCY, 0.401f, C(238, 130, 238));   // PURPLE_COLOR
    }

    // Button prompts: the port's own icons (tools/btn_glyphs.py: the New 3DS's buttons). Each prompt is icon(s) + a label in 04b03, centred on a line.
    // SELECT: the packer's capsule with the label in white, as the other icons' letters are.
    float selectPill(float x, float yc, float z) {
        return keyPill(keymap::phys[keymap::kProceed], x, yc, z, promptA);
    }
    struct Prompt { int a, b; const char* label; };   // icon sprites (-1 none, -2 the SELECT pill, -3 START's), label
    // The button guide: a 2 x 2 grid on the game's tip panel (the keyword tips' box, 150 px), between the orb and End
    // Turn on their centre line. Fixed columns, so a prompt keeps its place when the state changes; icons in a 32 px
    // column, labels in Kreon, actions cream and backing out (B) grey. Fades with promptA.
    void promptGrid(std::initializer_list<Prompt> ps, float yc, float z) {
        int rows = ((int)ps.size() + 1) / 2;
        const float w = 150, h = rows * 18 + 6.0f, x0 = std::floor((kOrbX + 34 + kEndX - 4) / 2 - w / 2), y0 = std::floor(yc - h / 2);
        C2D_ImageTint t; C2D_AlphaImageTint(&t, promptA * 0.92f);
        C2D_DrawImageAt(img(g_sheet, spr::ui_tips_top), x0, y0, z, &t, 1, 1);
        C2D_DrawImageAt(img(g_sheet, spr::ui_tips_mid), x0, y0 + 15, z, &t, 1, (h - 30) / 15.0f);
        C2D_DrawImageAt(img(g_sheet, spr::ui_tips_bot), x0, y0 + h - 15, z, &t, 1, 1);
        u8 a = (u8)(255 * promptA);
        int i = 0;
        for (auto& p : ps) {
            float cx = x0 + 9 + (i % 2) * 72, cy = y0 + 12 + (i / 2) * 18;
            float ix = cx;
            for (int s2 : {p.a, p.b}) {
                if (s2 == -2) ix += selectPill(ix, cy, z + 0.002f) + 2;
                else if (s2 == -3) ix += startPill(ix, cy, z + 0.002f, promptA) + 2;
                else if (s2 >= 0) { C2D_ImageTint ti; C2D_AlphaImageTint(&ti, promptA); C2D_DrawImageAt(img(g_sheet, s2), ix, cy - 7, z + 0.002f, &ti, 1, 1); ix += 16; }
            }
            bool back = p.a == spr::btn_b; const float lx = std::max(ix + 1, cx + 17);
            ui::Fit fit(F_SMALL, p.label, cx + 70 - lx);
            drawText(F_SMALL, p.label, lx, cy - inkMid(F_SMALL, 'a'), z + 0.002f,
                     ((back ? C(170, 170, 170) : kCream) & 0x00FFFFFF) | ((u32)a << 24), 0, false);
            i++;
        }
    }

    // Bottom screen, after the game's combat HUD (draw pile and energy orb at the left, discard pile, End Turn and
    // exhaust at the right, the hand fanned between, resting low; see restLayout / slot). The open space above the
    // hand is the drop zone. Button prompts sit on one line at the top, shown while buttons are in use and faded out
    // for the stylus. The focused card is the one to read: it stands up at full size; L inspects it.
    bool panelsUp() const { return battleStarted && c && (c->outcome() == Combat::Outcome::Ongoing || (c->outcome() == Combat::Outcome::Victory && !deathsDone())); }
    // The energy orb and the three piles, sliding in or out. The rewards draw them too until they are off the screen: they
    // open 0.25 s after endBattle, before the slide is done when frames are slow
    void combatPanels() {
        approach(panelHide, panelsUp() ? 0 : 1, 7.0f / 60, 0.004f);
        const float ph = panelHide;
        energyOrb(kOrbX - 110 * ph, kOrbY);
        for (float& sc : pileScale) approach(sc, 1, 8.0f / 60, 0.003f);
        drawPileGlow(false);
        pileButton(spr::ui_draw_pile, (int)c->drawPile.size(), kDrawCX - 50 * ph, kDrawCY + 50 * ph, pileScale[0], false);
        pileButton(spr::ui_discard_pile, (int)c->discardPile.size(), kDiscCX + 50 * ph, kDiscCY + 50 * ph, pileScale[1], true);
        drawPileGlow(true);
        exhaustPanel();
    }
    void drawBottom() {
        flushCardArt();                                   // last frame's evicted card sheets (the GPU is done with them)
        // the belt's pop-up opens over every screen: the TopPanel is up out of combat too (rewards, rooms)
        if (rwMode != RW_NONE) { rewardsBottom(); if (!viewPile) potionPopup(); return; }
        if (roomUi && roomUi->covers()) { roomUi->drawBottom(); if (!viewPile) potionPopup(); viewerBottom(); return; }
        if (roomUi) roomUi->drawBottom();
        c->handApplyPowers();   // the numbers a card shows follow the current powers
        drawBackdrop();
        // showCombatPanels / hideCombatPanels: the energy panel slides in from the left, the draw pile from the
        // bottom left, the discard pile from the bottom right (AbstractPanel.updatePositions, lerp 7/s); they go
        // again when the last monster dies
        // endBattle (hideCombatPanels) runs when the last death fade ends; a defeat goes at once
        const bool panels = panelsUp();
        combatPanels();
        enemyFeed();
        iconRow();
        bool carrying = dragging && touchCard >= 0 && touchCard < (int)c->hand.size();
        // prompts: one line, by state
        approach(promptA, buttonsMode && panels && !enemyShow() ? 1 : 0, 6.0f / 60, 0.01f);   // the ledger has the enemy turn
        bool picked = selected >= 0 && selected < (int)c->hand.size();
        if (promptA > 0.01f) {                       // two short lines between the orb and End Turn
            Card* k = inspecting && focus < (int)c->hand.size() ? c->hand[focus] : nullptr;
            bool anyPot = false; for (auto* pp : potions) anyPot |= pp != nullptr;
            if (viewPile) promptGrid({{spr::btn_ud, -1, viewPile == 4 ? tr("Scroll") : tr("Choose")}, {spr::btn_b, -1, tr("Return")}}, kOrbY, 0.41f);
            else if (enemyInspect >= 0) promptGrid({{spr::btn_lr, -1, enemyInspect >= (int)living().size() ? tr("You") : tr("Enemy")}, {spr::btn_b, -1, tr("Close")}}, kOrbY, 0.41f);
            else if (potAim >= 0) promptGrid({{spr::btn_lr, -1, tr("Target")}, {spr::btn_a, -1, tr("Throw")}, {spr::btn_b, -1, tr("Cancel")}}, kOrbY, 0.41f);
            else if (potOpen >= 0) promptGrid({{spr::btn_lr, -1, tr("Potion")}, {spr::btn_a, -1, potSel ? tr("Discard") : potions[potOpen] && potions[potOpen]->isThrown ? tr("Throw") : tr("Drink")}, {spr::btn_b, -1, tr("Close")}}, kOrbY, 0.41f);
            else if (barFocus >= 0) promptGrid({{spr::btn_lr, -1, tr("Choose")}, {spr::btn_a, -1, tr("Open")}, {spr::btn_b, -1, tr("Back")}, {-3, -1, tr("Options")}}, kOrbY, 0.41f);
            else if (inspecting && k && canPreviewUpgrade(k)) promptGrid({{spr::btn_lr, -1, tr("Card")}, {spr::btn_a, -1, tr("Upgrade")}, {spr::btn_b, -1, tr("Close")}}, kOrbY, 0.41f);
            else if (inspecting) promptGrid({{spr::btn_lr, -1, tr("Card")}, {spr::btn_b, -1, tr("Close")}}, kOrbY, 0.41f);
            else if (targeting) promptGrid({{spr::btn_lr, -1, tr("Target")}, {spr::btn_a, -1, tr("Play")}, {spr::btn_b, -1, tr("Cancel")}}, kOrbY, 0.41f);
            else if (picked) promptGrid({{spr::btn_a, -1, tr("Play")}, {spr::btn_b, -1, tr("Cancel")}, {spr::btn_lb, -1, tr("Inspect")}}, kOrbY, 0.41f);
            else promptGrid({{spr::btn_lr, -1, tr("Card")}, {spr::btn_a, -1, tr("Pick")}, {spr::btn_lb, -1, tr("Inspect")}, {-2, -1, tr("End")}, {spr::btn_x, -1, anyPot ? tr("Potions") : tr("Deck, map")}, {spr::btn_y, -1, tr("Enemies")}}, kOrbY, 0.41f);
        }
        // inspecting: the View Upgrade toggle (renderUpgradeViewToggle: checkbox, tick, the label in gold, blue when on)
        if (inspecting && focus < (int)c->hand.size()) {
            Card* k = c->hand[focus];
            if (canPreviewUpgrade(k)) {
                float w = 28 + textWidth(F_BOLD, tr("View Upgrade")), x = std::floor(160 - w / 2);
                draw(g_sheet, spr::ui_checkbox, x, 74, 0.42f);
                if (viewUpgrade) draw(g_sheet, spr::ui_tick, x + 1, 73, 0.43f);
                drawText(F_BOLD, tr("View Upgrade"), x + 28, 86 - inkMid(F_BOLD), 0.42f, viewUpgrade ? C(135, 206, 235) : kGold);
            } else drawText(F_BODY, k->upgraded ? tr("Upgraded") : tr("Can't be upgraded"), 160, 86 - inkMid(F_BODY), 0.42f, C(170, 170, 170), 1, false);
        }
        bool ended = c->turnHasEnded || c->outcome() != Combat::Outcome::Ongoing || !ready() || c->player.isEscaping;   // disable(): Smoke Bomb
        bool enemy = enemyPhase && c->outcome() == Combat::Outcome::Ongoing;
        bool glow = !ended && [&] { for (Card* k : c->hand) if (k->hasEnoughEnergy(*c) && k->cost >= 0) return false; return true; }();
        // EndTurnButton: slides in (lerp 9/s) and out at the end of combat; glowing (nothing left to play) swaps in the
        // glow art and every 1.2 s sends out a copy that grows to 2x and fades over 2 s (Interpolation.fade, alpha
        // 0.4 -> 0, halved); held under the stylus it shows the hover art and its label sinks 2 px (clickStarted).
        approach(endX, panels && !enemy ? kEndX : kEndX + 110, 9.0f / 60, 0.5f);   // port: away for the enemy turn too, back with yours
        C2D_ImageTint dimT; C2D_PlainImageTint(&dimT, C(90, 90, 90), 0.6f);
        C2D_Image btn = img(g_sheet, glow ? spr::ui_end_turn_glow : spr::ui_end_turn);
        float bcx = endX + btn.subtex->width / 2.0f, bcy = kEndY + btn.subtex->height / 2.0f;
        if (glow) { if (--rippleTimer < 0) { ripples.push_back(0); rippleTimer = 72; } } else rippleTimer = 0;
        if (!ripples.empty()) additive(true);
        for (size_t i = 0; i < ripples.size();) {
            float t = ripples[i] / 120.0f;
            C2D_ImageTint rt; C2D_AlphaImageTint(&rt, ease::lerp(0.4f, 0, ease::fade(t)) / 2);
            float sc = ease::lerp(1, 2, ease::fade(t));
            C2D_DrawImageAtRotated(img(g_sheet, spr::ui_end_turn_glow), bcx, bcy, 0.405f, 0, &rt, sc, sc);
            if (++ripples[i] > 120) ripples.erase(ripples.begin() + i); else i++;
        }
        additive(false);
        bool pressed = !ended && ((endPress && onEndTurn(endTouch.px, endTouch.py)) || endFlash > 0);
        if (endFlash > 0) endFlash--;
        C2D_DrawImageAt(btn, endX, kEndY, 0.41f, ended ? &dimT : nullptr, 1, 1);
        if (pressed) draw(g_sheet, spr::ui_end_turn_hover, endX, kEndY, 0.411f);
        {   // EndTurnButton.render: the label centred on the button, shrunk to fit inside its face ("Enemy Turn" is wider)
            const char* lbl = tr("End Turn");
            const float face = btn.subtex->width * 0.7f, ts = std::min(1.0f, face / textWidth(F_BOLD, lbl));
            u32 col = ended ? C(191, 191, 191) : pressed ? C(0, 255, 255) : glow ? kGold : kCream;
            setOutlineColor(C(66, 81, 77)); ui::setShadow(1, 0.25f);   // panelEndTurnFont: border #42514d, shadow 4 px
            if (ts >= 1) drawText(F_BOLD, lbl, bcx, std::floor(bcy - inkMid(F_BOLD, 'E') + 0.5f) + (pressed ? 2 : 0), 0.42f, col, 1);
            else drawTextInkCentred(F_BOLD, lbl, bcx, bcy + (pressed ? 2 : 0), 0.42f, col, ts);
            setOutlineColor(0); ui::setShadow(0, 0);
        }
        // hand: resting cards turned into the fan from the cache; upright ones (the focused / selected / aimed /
        // carried card, and the middle of an odd hand) drawn directly; depth follows draw order
        mintyEye();
        int n = (int)c->hand.size();
        int order = 0;
        struct GlowItem { const Card* card; float cx, cy, w, a, z; bool sel; };
        // Card glow, additive, drawn just before its card and just behind it (so it shows over the cards below it): the
        // type's silhouette in BLUE_BORDER_GLOW_COLOR plus the CardGlowBorder pulses (see decisions.md for the sizes). A
        // card's own gold glow (goldGlow) is the only other colour; a tap adds no light (the flashes: smallfx.inl). Drawn after the card, the card's soft
        // edge (partly clear, but writing depth) rejected it and left a see-through rim round every glowing card.
        auto drawGlow = [&](const GlowItem& gi) {
            additive(true);
            [&] {
                const HandPos* hp = posOf(gi.card);
                if (!hp) return;
                int sil = gi.card->type == CardType::Attack ? spr::glow_attack : gi.card->type == CardType::Power ? spr::glow_power : spr::glow_skill;
                C2D_Image im = img(g_sheet, sil);
                float k = gi.w / 72;
                const CardHooks* hk = findCardHooks(gi.card->def->id);
                const bool gold = (hp->glowing && hk && hk->goldGlow && hk->goldGlow(*c, *gi.card));   // triggerOnGlowCheck
                const MintyAff af = mintyAffects(gi.card); const bool purple = !gold && hp->glowing && (af.nib || af.book);
                if (hp->glowing) {
                    C2D_ImageTint t; C2D_PlainImageTint(&t, gold ? C(255, 215, 0, 150) : purple ? C(170, 40, 255, 170) : C(51, 230, 255, 64), 1);   // BLUE_BORDER_GLOW_COLOR
                    C2D_DrawImageAtRotated(im, gi.cx, gi.cy, gi.z, gi.a, &t, 1.04f * k, 1.03f * k);
                }
                for (float d : hp->pulses) {
                    float sc = 1 + ease::lerp(0.03f, 0.11f, ease::pow2Out(1 - d));
                    C2D_ImageTint t; C2D_PlainImageTint(&t, gold ? C(255, 215, 0, (u8)(255 * std::max(0.0f, d / 2))) : purple ? C(160, 32, 240, (u8)(255 * std::max(0.0f, d / 2))) : C(48, 200, 220, (u8)(255 * std::max(0.0f, d / 2))), 1);
                    // in front of the steady glow (still behind the card): its quad writes depth where it is clear, which
                    // rejected the pulses round it and left a dim band and holes at the corners
                    C2D_DrawImageAtRotated(im, gi.cx, gi.cy, gi.z + 0.001f, gi.a, &t, sc * k, sc * k);
                }
            }();
            additive(false);
        };
        auto drawCard = [&](int i) {
            PROF("card");
            Card* card = c->hand[i];
            bool held = card == aimCard;
            float z = held ? 0.7f : (carrying && i == touchCard) ? 0.69f : 0.46f + 0.01f * order++;
            auto alive = living();
            if (held && hover >= 0 && hover < (int)alive.size()) card->calculateCardDamage(*c, alive[hover]);   // as the game does
            const HandPos* hp = posOf(card);
            Slot sl = slot(i);
            float cx = hp ? hp->x : sl.cx, cy = hp ? hp->y : sl.cy, w = hp ? hp->w : 72, a = hp ? hp->a : 0, h = w * 101 / 72;
            drawGlow({card, cx, cy, w, a, z - 0.004f, !held && (i == selected || (carrying && i == touchCard && lastTouch.py < kDropY))});
            int cell = cellOf(card);
            if (std::fabs(a) >= 0.002f && cell >= 0) {
                C2D_Image ci{&cacheTex, &cellSub[cell]};
                C2D_DrawImageAtRotated(ci, cx, cy, z, a, nullptr, w / 72, w / 72);
            } else { CardGrow grow(72, kHoverW); drawCardFace(card, cx - w / 2, cy - h / 2, z, w, 1, !card->hasEnoughEnergy(*c)); }   // unaffordable: red cost
            if (modui::minty(modui::M_ALWAYS)) mintyCard(card, cx, cy, w, a, z + 0.004f);
            if (hp) drawCardFlash(*hp, cx, cy, w, a, z + 0.009f);
            if (held) card->applyPowers(*c);
        };
        int held = aimIdx();
        for (int i = 0; i < n; i++) if (i != focus && i != selected && i != held) drawCard(i);
        if (focus < n && focus != selected && focus != held) drawCard(focus);
        if (selected >= 0 && selected < n && selected != held) drawCard(selected);
        if (held >= 0) drawCard(held);
        { float sx, sy; if (arrowStart(sx, sy)) drawArrow(sx, sy, -40, -(240 + kScreenGap), false); }   // its first stretch
        drawTrail();
        for (auto& g : ghosts) if (g.soul) soulCard(g, 0, 0, 0.58f); else drawCardFace(g.c, g.x, g.y, 0.58f, g.w, g.fade ? std::max(0.0f, std::min(1.0f, (g.life - 12) / 30.0f)) : 1);
        drawBurn(true, 0.59f);
        potionPopup();
        viewerBottom();
    }

    // MathHelper's *LerpSnap: lerp by k a frame, snap once within `snap`.
    static void approach(float& v, float t, float k, float snap = 0.3f) { v += (t - v) * k; if (std::fabs(t - v) < snap) v = t; }
    void moveHand() {
        PROF("movehand");
        auto in = [](const std::vector<Card*>& g, const Card* k) { for (Card* x : g) if (x == k) return true; return false; };
        for (size_t i = 0; i < handPos.size();) {            // left the hand: fly to where it went
            HandPos& h = handPos[i];
            if (in(c->hand, h.c)) { i++; continue; }
            float gx = h.x - h.w / 2, gy = h.y - h.w * 101 / 72 / 2;
            Ghost g{h.c, gx, gy, h.w, kDiscX, kDiscY, 16, 18, false, 2};
            if (h.c == playedPtr) { g.tx = gx; g.ty = -110; g.tw = 72; g.life = 12; g.pile = 0; playedPtr = nullptr; }   // up to the top screen
            else if (in(c->exhaustPile, h.c)) {          // ExhaustCardEffect where it is: 1 s, fading from 0.7 s left at 2 a second
                g.tx = gx; g.ty = gy; g.tw = h.w; g.fade = true; g.life = 60; g.pile = 0; burnAt(h.x, h.y, true, h.w);
            }
            else if (in(c->drawPile, h.c)) { g.tx = kDrawX; g.ty = kDrawY; g.pile = 1; }
            if (g.pile) g = makeSoul(h.c, h.x, h.y, h.w, -h.a * 180 / 3.14159265f, g.pile == 2 ? 0 : 1);
            ghosts.push_back(g);
            handPos.erase(handPos.begin() + i);
        }
        for (int i = 0; i < (int)c->hand.size(); i++) {      // in the hand: glide to the slot; new cards come from the draw pile
            const Card* k = c->hand[i];
            HandPos* h = nullptr;
            for (auto& e : handPos) if (e.c == k) h = &e;
            if (!h) { handPos.push_back({k, kDrawCX, kDrawCY, 16}); h = &handPos.back(); }
            // cardLerpSnap (6/s) for position; size pops up at once on hover and eases back (cardScaleLerpSnap 7.5/s)
            Slot sl = slot(i);
            if (dragging && i == touchCard && k != aimCard) {            // carried by the stylus, held above its tip
                h->x = lastTouch.px; h->y = lastTouch.py - h->w * 101 / 72 * 0.1f; sl.ang = 0;
            } else if (c->outcome() == Combat::Outcome::Victory && deathsDone()) {   // hideCombatPanels: target_y = -IMG_HEIGHT
                approach(h->y, 240 + h->w * 101 / 72, 6.0f / 60, 0.5f);
            } else if (enemyShow()) {                        // port: kept cards (Retain) wait under the edge while the enemy turn has the screen
                approach(h->x, sl.cx, 6.0f / 60, 0.5f); approach(h->y, 250 + h->w * 101 / 72 / 2, 8.0f / 60, 0.5f);
            } else for (int n = g_opt.fast ? 2 : 1; n--;) { approach(h->x, sl.cx, 6.0f / 60, 0.5f); approach(h->y, sl.cy, 6.0f / 60, 0.5f); }   // Fast Mode: the lerp twice
            // size and angle pop at once on hover (upright, full size) and ease back (cardScaleLerpSnap, angleLerpSnap)
            if (sl.w > h->w && h->w >= 60) { h->w = sl.w; h->a = sl.ang; }
            else { approach(h->w, sl.w, 7.5f / 60, 0.2f); approach(h->a, sl.ang, 12.0f / 60, 0.002f); }
            // CardGroup.glowCheck (run when the actions settle): playable cards glow; stopGlowing speeds their pulses up 5x
            if (ready()) {
                bool g = !enemyPhase && !c->turnHasEnded && c->outcome() == Combat::Outcome::Ongoing && k->canUse(*c, nullptr);
                if (h->glowing && !g) for (float& p : h->pulses) p /= 5;
                h->glowing = g;
            }
            // AbstractCard.update: while glowing, a CardGlowBorder every 0.3 s (each lives 1.2 s)
            if (h->glowing && (h->glowTimer -= 1.0f / 60) < 0) { h->pulses.push_back(1.2f); h->glowTimer = 0.3f; }
            for (size_t q = 0; q < h->pulses.size();) { if ((h->pulses[q] -= 1.0f / 60) < 0) h->pulses.erase(h->pulses.begin() + q); else q++; }
        }
        for (size_t i = 0; i < ghosts.size();) {
            Ghost& g = ghosts[i];
            if (g.soul) {                                    // AbstractCard.update: cardScaleLerpSnap 7.5/s, angleLerpSnap 12/s
                g.w += (g.tw - g.w) * 7.5f / 60; if (std::fabs(g.w - g.tw) < 0.003f * 72 / 0.75f) g.w = g.tw;
                g.s.ang += (g.s.rot + 90 - g.s.ang) * 12.0f / 60;
                if (g.s.stutter > 0) g.s.stutter -= 1.0f / 60;
                else if (flySoul(g)) g.life = 0;
                g.x = g.s.px - g.w / 2; g.y = g.s.py - g.w * 101 / 72 / 2;
            }
            else { approach(g.x, g.tx, 0.2f); approach(g.y, g.ty, 0.2f); approach(g.w, g.tw, 0.2f); }
            if (--g.life <= 0) { if (g.pile == 1 || g.pile == 2) pileScale[g.pile - 1] = 1.75f; if (g.pile == 4) { sfx::playVar("CARD_POWER_IMPACT", 0.1f); rumble(0.25f); empower((g.s.px + 40) / kGame, -(g.s.py + kScreenGap) / kGame); } ghosts.erase(ghosts.begin() + i); }   // pop(): 1.75x
            else i++;
        }
    }
    // Soul.updateMovement in bottom-screen pixels (the game's 1920 px wide screen is 320 here). Returns true on landing.
    static constexpr float kSoulK = 320.0f / 1920;
    bool flySoul(Ghost& g) {
        const float dt = 1.0f / 60;
        Soul& s = g.s;
        float tx = g.pile == 1 ? kDrawCX : g.pile == 3 ? iconX(3) + 11 : kDiscCX, ty = g.pile == 1 ? kDrawCY : g.pile == 3 ? kIconY + 11 : kDiscCY;
        if (g.pile == 4 && c) { tx = creatureX(&c->player) - 40; ty = creatureFloor(&c->player) - animOf(&c->player).top / 2 - (240 + kScreenGap); }   // the player's middle
        float dx = s.px - tx, dy = -(s.py - ty);                   // y up, as the game measures angles
        float want = std::atan2(dy, dx) * 180 / 3.14159265f; if (want < 0) want += 360;
        s.rate += dt * 800;
        if (!s.stop) {
            s.rot += (s.cw ? 1 : -1) * dt * s.rate;
            s.rot = std::fmod(s.rot + 360, 360);
            if (std::hypot(dx, dy) < 72 * kSoulK || std::fabs(s.rot - want) < dt * s.rate) { s.rot = want; s.stop = true; }
        }
        float r = s.rot * 3.14159265f / 180;
        s.px -= std::cos(r) * dt * s.speed; s.py += std::sin(r) * dt * s.speed;
        s.speed = std::min(6000 * kSoulK, s.speed + dt * 3000 * kSoulK * (s.stop && s.backUp < 1.35f ? 3 : 1.5f));
        bool done = std::hypot(s.px - tx, s.py - ty) < 36 * kSoulK || (s.backUp -= dt) < 0
                 || (g.pile == 1 && s.px < 0) || (g.pile == 2 && s.px > 320);
        if (!done) {                                               // the trail, every 0.015 s (so every frame): the point joins
            if (s.ctrl.empty() || s.ctrl[0].first != s.px || s.ctrl[0].second != s.py) s.ctrl.push_back({s.px, s.py});
            if (s.ctrl.size() > 10) s.ctrl.erase(s.ctrl.begin());  // the last 10, and 20 dots along a Catmull-Rom through them
            int n = (int)s.ctrl.size();
            if (n > 3) for (int k = 0; k < 20; k++) {
                float u = k / 19.0f * (n - 3); int i = std::min(n - 4, (int)u); float t = u - i;
                auto cr = [&](float a, float b, float c2, float d) {
                    return 0.5f * (2 * b + (c2 - a) * t + (2 * a - 5 * b + 4 * c2 - d) * t * t + (3 * b - a - 3 * c2 + d) * t * t * t); };
                trail.push_back({cr(s.ctrl[i].first, s.ctrl[i + 1].first, s.ctrl[i + 2].first, s.ctrl[i + 3].first),
                                 cr(s.ctrl[i].second, s.ctrl[i + 1].second, s.ctrl[i + 2].second, s.ctrl[i + 3].second), 0.5f});
            }
        }
        return done;
    }
    // The pile buttons' particles. Draw pile (GameDeckGlowEffect, up to 25, behind the button): dim cream specks that
    // drift apart and fade over 2-5 s. Discard pile (DiscardGlowEffect, 9 behind and 9 in front): violet sparks that
    // rise off its rim for under a second, half of them additive. Positions are the game's, in its 128 px button.
    void updatePileGlow() {
        const float dt = 1.0f / 60, k = 40.0f / 128;
        if (drawGlow.size() < 25 && !g_opt.noFx) {
            float dk = frand(0.1f, 0.4f);
            PileP p{spr::vfx_p1 + std::rand() % 6, frand(35, 85) - 76, frand(35, 85) - 74, frand(10, 20) * (coin() ? 1 : -1), frand(10, 20) * (coin() ? 1 : -1),
                    0, frand(-120, 120), 0.75f, 0, 0, C((u8)(255 * (1 - dk)), (u8)(255 * (0.96f - dk)), (u8)(255 * (0.88f - dk)), 255), false, false};
            p.dur = p.life = frand(2, 5); drawGlow.push_back(p);
        }
        static const float above[10][2] = {{1886, 86}, {1883, 80}, {1881, 67}, {1876, 54}, {1873, 45}, {1865, 36}, {1849, 32}, {1841, 36}, {1830, 36}, {1819, 43}};
        static const float below[10][2] = {{1810, 84}, {1820, 88}, {1830, 94}, {1834, 96}, {1837, 96}, {1841, 98}, {1854, 99}, {1859, 91}, {1871, 87}, {1877, 84}};
        int nAbove = 0; for (auto& p : discGlow) nAbove += p.above;
        for (int side = 0; side < 2; side++) {
            if ((side ? nAbove : (int)discGlow.size() - nAbove) >= 9 || g_opt.noFx) continue;
            const float* q = (side ? above : below)[std::rand() % 10];
            PileP p{spr::vfx_p1 + std::rand() % 6, q[0] - 1844, q[1] - 70, 0, frand(30, 60), 0, frand(-180, 180), frand(0.9f, 1.1f), 0, 0,
                    C((u8)(255 * (0.541f - frand(0, 0.1f))), (u8)(255 * std::min(1.0f, 0.463f + frand(0, 0.1f))), (u8)(255 * std::min(1.0f, 0.608f + frand(0, 0.1f))), 255), coin(), side == 1};
            p.dur = p.life = frand(0.4f, 0.9f); discGlow.push_back(p);
        }
        for (auto* v : {&drawGlow, &discGlow}) for (size_t i = 0; i < v->size();) {
            PileP& p = (*v)[i];
            p.rot += p.av * dt; p.x += p.vx * dt; p.y += p.vy * dt;
            if (v == &drawGlow) { p.vx = std::fabs(p.vx) < 0.5f ? 0 : p.vx * (1 - dt / 4); p.vy = std::fabs(p.vy) < 0.5f ? 0 : p.vy * (1 - dt / 4); }
            if ((p.life -= dt) < 0) { (*v)[i] = v->back(); v->pop_back(); } else i++;
        }
        for (size_t i = 0; i < trail.size();) { if ((trail[i].life -= dt) < 0) { trail[i] = trail.back(); trail.pop_back(); } else i++; }
        if (trail.size() > 2400) trail.erase(trail.begin(), trail.begin() + (trail.size() - 2400));   // GPU budget: 5+ souls at once
        if (shuffleLeft > 0 && !c->drawPile.empty()) {          // EmptyDeckShuffleAction: discard pile -> draw pile, a card a frame
            const Card* k = c->drawPile[std::min((int)c->drawPile.size() - 1, 10 - shuffleLeft)];
            ghosts.push_back(makeSoul(k, kDiscCX, kDiscCY, 72 * 0.12f / 0.75f, 0, 2));
            shuffleLeft--;
        }
        (void)k;
    }
    void drawPileGlow(bool front) {
        const float k = 40.0f / 128;
        auto put = [&](const PileP& p, float cx, float cy, float z) {
            float a, sc = p.scale;
            if (&p >= drawGlow.data() && &p < drawGlow.data() + drawGlow.size()) a = p.life / p.dur;
            else { a = p.life < 0.25f ? p.life * 4 : 1; if (p.life < 0.1f) sc *= p.life / p.dur * 2 + 0.5f; }
            C2D_ImageTint t; C2D_PlainImageTint(&t, (p.col & 0x00FFFFFF) | ((u32)(255 * std::max(0.0f, std::min(1.0f, a))) << 24), 1);
            C2D_DrawImageAtRotated(img(g_sheet, p.spr), cx + p.x * k, cy - p.y * k, z, -p.rot * 3.14159265f / 180, &t, sc * k, sc * k);
        };
        const float o = 50 * panelHide;                         // with the piles as they slide out
        // The plain ones, then the lit ones: a change of blending for each was two thirds of the frame's
        for (const bool add : {false, true}) {
            if (add) additive(true); else soft(true);
            if (!front) for (auto& p : drawGlow) if (p.add == add) put(p, kDrawCX - o, kDrawCY + o, 0.399f);
            for (auto& p : discGlow) if (p.above == front && p.add == add) put(p, kDiscCX + o, kDiscCY + o, front ? 0.4005f : 0.399f);
            if (add) additive(false); else soft(false);
        }
    }
    // The card a Soul carries turns with it (rotation + 90): upright and large it is the full face, once it is turning
    // and small (its text is gone below 60 px anyway) the frame sprite, rotated about its middle.
    void soulCard(const Ghost& g, float ox, float oy, float z) {
        float a = std::fmod(std::fabs(g.s.ang), 360.0f);
        if (g.w >= 40 && (a < 2 || a > 358)) { drawCardFace(g.c, g.x + ox, g.y + oy, z, g.w); return; }
        float sc = g.w / 72.0f;
        C2D_DrawImageAtRotated(cardImage(g.c, false), g.s.px + ox, g.s.py + oy, z, -g.s.ang * 3.14159265f / 180, nullptr, sc, sc);
    }
    void drawTrail() {
        additive(true);
        C2D_Image dot = img(g_sheet, spr::vfx_blurDot2);
        for (auto& d : trail) {
            float sc = (d.life < 0.25f ? d.life : d.life - 0.25f) * 22 * kSoulK;
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 102, 25, (u8)(255 * 0.18f * fade(d.life / 0.5f))), 1);
            C2D_DrawImageAtRotated(dot, d.x, d.y, 0.6f, 0, &t, sc, sc);
        }
        additive(false);
    }
    const HandPos* posOf(const Card* k) const { for (auto& e : handPos) if (e.c == k) return &e; return nullptr; }

#if defined(STS3DS_DEV) && defined(STS3DS_AUTOPLAY)
    int autoWait = 90;
    // Dev: once the screen settles, play the first playable card at the first living enemy, else end the turn.
    void autoplay() {
#ifdef STS3DS_EXHVIEW
        {   // dev: `exhview=1` opens the exhaust pile for 3 s the first time it has cards
            static int shown = 0;
            if (!shown && !c->exhaustPile.empty() && viewPile == 0 && exhX < 340) { shown = 1; openView(7); }
            if (shown && shown++ == 180 && viewPile == 7) viewPile = 0;
            if (viewPile == 7) return;
        }
#endif
        if (viewPile == 5 && !gsel.pool.empty()) {   // a combat pick (Headbutt): the first card, then Confirm
            if (--autoWait > 0) return;
            autoWait = 45;
            if (gsel.anyNumber) { if (gsel.picked.size() < 2 && (int)gsel.offer.size() > (int)gsel.picked.size()) gridPick((int)gsel.picked.size()); else gridConfirm(); }   // Gambling Chip: 2
            else if (!gsel.confirmUp) gridPick(0); else gridConfirm();
            return;
        }
        if (!ready() || c->outcome() != Combat::Outcome::Ongoing) return;
        if (--autoWait > 0) return;
        autoWait = 45;
        auto alive = living();
        for (int i = 0; i < (int)c->hand.size(); i++)
            if (c->hand[i]->hasEnoughEnergy(*c)) { Card* k = c->hand[i]; if (c->play(i, alive.empty() ? nullptr : alive[0])) { playedPtr = k; idle = false; return; } }
        endTurn();
    }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_AIMDEMO)
    int demoT = 0;
    // Dev: a scripted stylus picks up the first card that needs a target, carries it up into the aim pad and over
    // to the first enemy, holds, and starts again (never releases), so captures show the arrow white then red.
    void aimDemo() {
        if (!ready() || c->outcome() != Combat::Outcome::Ongoing || c->turn != 1) return;
        int i = -1; for (int k = 0; k < (int)c->hand.size(); k++) if (needsTarget(c->hand[k])) { i = k; break; }
        auto alive = living();
        if (i < 0 || alive.empty() || ++demoT < 60) return;
        Anim& am = skeletonFor(alive[0]); float tx, ty;
        aimInverse(creatureX(alive[0]), creatureFloor(alive[0]) - am.top / 2, tx, ty);
        float u = ((demoT - 60) % 360) / 360.0f;
        touchCard = i; dragging = true; focus = i;
        lastTouch.px = (u16)ease::lerp(slot(i).cx, tx, std::min(1.0f, u * 2.2f));
        lastTouch.py = (u16)ease::lerp(150, ty, std::min(1.0f, u * 3.0f));
        aimTouch = lastTouch.py < kDropY;
    }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_INSPECTDEMO)
    int inspT = 0;
    // Dev: after the banner, inspects the first card with keywords (else the last), then ticks View Upgrade, then
    // steps to the previous card, on a loop, for captures.
    void inspectDemo() {
        int n = (int)c->hand.size();
        if (!ready() || !n || c->turn != 1) return;
        int t = ++inspT % 600;
        if (t == 120) {
            int i = n - 1; for (int k = 0; k < n; k++) if (!cardKeywords(c->hand[k]).empty() && k > 0) { i = k; break; }
            focus = i; inspecting = true; inspectT = 0; viewUpgrade = false;
        }
        if (t == 300) viewUpgrade = true;
        if (t == 450 && focus > 0) { focus--; viewUpgrade = false; }
        if (t == 590) inspecting = false;
    }
#endif
    // The relics' onVictory at the end of a won combat (Burning Blood heals 6): their flash, the relic over the
    // player, and the green number.
    // The achievements a won fight checks: AbstractRoom.endBattle (Shrug It Off, Come at Me), the bosses' die and
    // onBossVictoryLogic (You Are Nothing, Perfect), The Beyond's boss's onFinalBossVictoryLogic (Speed Climber,
    // Minimalist, Common Sense, One Relic), and the monsters whose deaths unlock one (Transient's anywhere)
    void achFightEnd() {
        for (const char* k : c->achieved) ach::unlock(k);
        c->achieved.clear();
        if (c->player.currentHealth == 1) ach::unlock("SHRUG_IT_OFF");
        bool attacked = false; for (Card* k : c->cardsPlayedThisCombat) if (k->type == CardType::Attack) { attacked = true; break; }
        if (!attacked && !c->smoked) ach::unlock("COME_AT_ME");
        const bool boss = !eventFight && roomKind == RoomKind::Boss;
        bool finalBoss = false;
        for (auto& m : c->monsters) {
            if (!m->isDying || m->isEscaping) continue;
            const std::string& id = m->id;
            if (id == "Transient") ach::unlock("TRANSIENT");
            else if (id == "TheGuardian") ach::unlock("GUARDIAN");
            else if (id == "Hexaghost") ach::unlock("GHOST_GUARDIAN");
            else if (id == "BronzeAutomaton") ach::unlock("AUTOMATON");
            else if (id == "TheCollector") ach::unlock("COLLECTOR");
            else if (id == "Champ") ach::unlock("CHAMP");
            else if (id == "AwakenedOne") { ach::unlock("CROW"); finalBoss = true; }
            else if (id == "TimeEater") { ach::unlock("TIME_EATER"); finalBoss = true; }
            else if (id == "CorruptHeart") finalBoss = true;       // onFinalBossVictoryLogic; its own achievements are VictoryScreen's
            else if (id == "Deca" || id == "Donu") { if (c->areMonstersBasicallyDead()) ach::unlock("SHAPES"); finalBoss = true; }
            else if (boss && (id == "SlimeBoss" || id.rfind("AcidSlime", 0) == 0 || id.rfind("SpikeSlime", 0) == 0)) ach::unlock("SLIME_BOSS");
        }
        if (boss) {
            if (c->turn <= 1) ach::unlock("YOU_ARE_NOTHING");
            if (c->damageReceivedThisCombat - c->hpLossThisCombat <= 0) ach::unlock("PERFECT");
        }
        if (boss && finalBoss && !doubleBoss() && run.daily && !run.seedSet) ach::put("LUCKY_DAY");   // unlockLuckyDay
        if (boss && finalBoss && !doubleBoss() && !run.endless) {                 // onFinalBossVictoryLogic
            if (run.playtime <= 1200) ach::unlock("SPEED_CLIMBER");
            if (run.deck.size() <= 5) ach::unlock("MINIMALIST");
            bool common = true; for (auto& rc : run.deck) if (rc.def->rarity == CardRarity::Uncommon || rc.def->rarity == CardRarity::Rare) { common = false; break; }
            if (common) ach::unlock("COMMON_SENSE");
            if (run.relics.size() == 1) ach::unlock("ONE_RELIC");
        }
    }
    void victoryRelics() {
        if (roomless || victoryHealed || c->outcome() != Combat::Outcome::Victory || !ready()) return;
        victoryHealed = true;
        achFightEnd();
        std::vector<int> heals; c->player.healLog = &heals;
        relicEndBattle(*c);                                     // Meat on the Bone, before onVictory
        for (int i = 0; i < (int)c->relics.size(); i++) relicOnVictory(*c, i);
        if (BlightState* z = blight(BL_MAZE)) z->counter = -1;  // AbstractPlayer.onVictory: the blights (TimeMaze.onVictory), then the powers
        for (size_t i = 0; i < c->player.powers.size(); i++) c->player.powers[i]->onVictory(*c);
        tellMods(sts::modding::RunEvent::PostBattle, true);
        for (int i = 0; i < (int)c->relics.size() && i < (int)run.relics.size() && i < (int)c->relicCounter.size(); i++)
            run.relics[i].counter = c->relicCounter[i];          // the counters the fight moved (Pen Nib, Nunchaku ...) stay
        for (auto& e : c->events) relicEvent(e);
        c->events.clear();
        c->player.healLog = nullptr;
        for (int h : heals) healFx(creatureX(&c->player), hbCY(&c->player), h);   // AbstractCreature.heal: a HealEffect each, the heart in the bar too
    }
    // AbstractRoom.addPotionToRewards at the end of a won combat; the potion goes straight to a free slot.
    bool potionKept = false;
    void potionReward() {
        if (roomless || potionRolled || c->outcome() != Combat::Outcome::Victory || !ready()) return;
        potionRolled = true; potionKept = false;
        bool escaped = false; for (auto& m : c->monsters) escaped |= m->isEscaping;
        potionDrop = rollPotionDrop(potionRng, potionMod, escaped && !eventFight, ownedRelic("White Beast Statue") != nullptr);   // a RewardItem (an EventRoom: 40 + mod, escapes or not)
    }
#if defined(STS3DS_DEV) && defined(STS3DS_POTIONDEMO)
    int potT = 0;
    // Dev: opens the Fire Potion's pop-up, throws it (aiming at the first enemy when there are several), drinks the
    // Block Potion, then opens the deck and the map and scrolls the map up, once, for captures.
    void potionDemo() {
#if STS3DS_POTIONDEMO == 4
        {   // out of combat (`make dev=1 potiondemo=4 room=4`, the shop at half HP): Blood Potion, Fruit Juice, Entropic
            // Brew drunk in turn, then a potion Entropic brought, opened (greyed: no use outside a fight)
            int t = ++potT; buttonsMode = true;
            if (t == 90) openPotion(0);
            if (t == 150) potionChoose(0, 0);
            if (t == 260) openPotion(1);
            if (t == 320) potionChoose(1, 0);
            if (t == 430) openPotion(2);
            if (t == 490) potionChoose(2, 0);
            if (t == 600) { for (int i = 0; i < potSlots(); i++) if (potions[i] && !canUsePotionOutside(*potions[i], false)) { openPotion(i); break; } }
            if (t == 680) potionChoose(potOpen >= 0 ? potOpen : 0, 0);   // pressing the greyed Drink does nothing
            return;
        }
#endif
#if STS3DS_POTIONDEMO >= 2 && STS3DS_POTIONDEMO <= 3
        {
        if (c->turn != 1 && potT < 60) return;
        int t = ++potT;
        buttonsMode = true;
        auto pick = [&] { if (c->choice.open && !c->choice.answered && !c->choice.from.empty()) {
                              c->choice.picked = {c->choice.from[0]}; c->choice.answered = true; } };
#if STS3DS_POTIONDEMO == 2
        if (t == 60) openPotion(1);
        if (t == 110) potionChoose(1, 0);                 // Attack Potion: the pick of three
        if (t == 260) pick();
        if (t == 330) openPotion(0);
        if (t == 380) potionChoose(0, 0);                 // Duplication
        if (t == 450) { int i = -1; for (int k = 0; k < (int)c->hand.size(); k++) if (c->hand[k]->type == CardType::Attack) { i = k; break; }
                        auto al = living(); if (i >= 0 && !al.empty()) { c->energy = std::max(c->energy, 3); c->play(i, al[0]); } }
        if (t == 640) openPotion(2);
        if (t == 690) potionChoose(2, 0);                 // Smoke Bomb
#else
        if (t == 200) openPotion(0);
        if (t == 250) potionChoose(0, 0);                 // Entropic Brew
        if (t == 470) { c->player.currentHealth = 3; DamageInfo d(c->monsters[0].get(), 12, DamageType::Normal); c->player.damage(*c, d); }
#endif
        return;
        }
#endif
        if (c->turn != 1 && potT < 560) return;
        if (potT < 560 && !ready() && potAim < 0) return;
        int t = ++potT;
        buttonsMode = true;
        if (t == 30) say(spr::kCantUse[2]);           // the thought bubble, for captures
        if (t == 40) { potFlash[2] = 1; playPotionSound(); }   // as if just obtained: FlashPotionEffect
#if STS3DS_POTIONDEMO == 6
        if (t == 540) potionChoose(2, 0);             // `potiondemo=6`: the Silent's three, Ghost in a Jar drunk
#else
        if (t == 540) potionChoose(2, 1);             // discard the Explosive Potion
#endif
        if (t == 100) openPotion(0);
        if (t == 190) potionChoose(0, 0);
        if (t == 280 && potAim >= 0) { auto al = living(); if (!al.empty()) usePotionAt(potAim, al[0]); }
        if (t == 380) openPotion(1);
        if (t == 440) potSel = 1;
        if (t == 480) { potSel = 0; potionChoose(1, 0); }
        if (t == 580) openView(1);
        if (t == 700) { openView(4); mapDemoComplete = true; }
        if (t == 780) for (int x = 0; x < MAP_WIDTH; x++) if (actMap.rows[0][x].hasEdges()) { mapHoverX = x; mapHoverY = 0; break; }   // highlighted
        if (t == 850) mapHoverX = mapHoverY = -1;
#if STS3DS_POTIONDEMO == 5
        // `make dev=1 potiondemo=5`: the map's hovers held for captures: an unreachable room on row 3, then the legend's Enemy
        if (t == 860) for (int x = 0; x < MAP_WIDTH; x++) if (actMap.rows[2][x].hasEdges()) { mapHoverX = x; mapHoverY = 2; demoNode = true; break; }
        if (t == 960) { mapHoverX = mapHoverY = -1; demoNode = false; demoLegend = 4; }
        if (t == 1100) demoLegend = -1;
        if (t < 1150) return;
#endif
        if (t > 860 && t < 1010) viewVel = viewScroll = std::min(viewMax(), viewScroll + 4);
        if (t == 640) viewSel = 4;                        // the pile inspector, for captures
        if (t == 1040) { viewPile = 0; mapDemoComplete = false; }
    }
#endif
    // ======== The run, until a run layer owns it: HP, gold, the master deck and the reward streams carry from fight
    // to fight, and a defeat starts a new run. cardRng and treasureRng are seeded once a run (generateSeeds: new
    // Random(seed)) and the card blizzard offset carries over, as in the game.
    // OwnedRelic: declared with the relic helpers (it is used there before the run's state)
    struct RunState { bool active = false; std::string noteLeft; int noteLeftUp = 0;   // Note For Yourself: the card left, until the room is
                      u64 seed = 0;   // Settings.seed (NeowEvent.rng)
                      int asc = 0;                                  // AbstractDungeon.ascensionLevel (0: isAscensionMode off)
                      int floorBase = 0; bool secondBoss = false;   // the floors before this act's map; The Beyond's second boss (ascension 20)
                      bool daily = false, trial = false, endless = false; int loop = 0;   // Settings.isDailyRun / isTrial / isEndless; Endless: times round
                      int64_t day = 0; bool mimicMap = false;       // the Daily's day; this map was made under Mimic Infestation
                      bool standard() const { return !seedSet && !daily && !trial; }   // Settings.isStandardRun
                      bool seedSet = false;                         // Settings.seedSet: typed on the character select
                      int hp = 80, maxHp = 80, gold = 99; std::vector<RewardCard> deck;
                      StsRandom cardRng, treasureRng; int blizz = kCardBlizzStart; CardPools pools;
                      StsRandom monsterRng; MonsterLists lists;      // monsterList / eliteMonsterList, front first
                      StsRandom eventRng, merchantRng, relicRng;     // generateSeeds: each new Random(seed)
                      RelicPools relicPools; EventChances eventChances;
                      EventLists events;                             // eventList / shrineList / specialOneTimeEventList
                      bool lastWasShop = false;                      // the room left was a ShopRoom (EventHelper.roll: no shop)
                      std::vector<OwnedRelic> relics;                // AbstractPlayer.relics, pickup order
                      std::vector<std::string> bosses;               // bossList: the act's boss is the front
                      float playtime = 0;                            // CardCrawlGame.playtime: the run's clock, in seconds
                      RunTally tally;                                // CardCrawlGame's counters for the score (core/score.h)
                      int purgeCost = 75;                            // ShopScreen.purgeCost (+25 a removal)
                      bool allUnlocked = false;                      // begun with the Unlock everything setting on
                      int act = 1;                                   // AbstractDungeon.actNum (1 Exordium, 2 The City, 3 The Beyond, 4 The Ending)
                      bool finalAct = false;                         // Settings.isFinalActAvailable, as the run began
                      bool rubyKey = false, emeraldKey = false, sapphireKey = false;   // Settings.hasRubyKey ...
                      StsRandom mapRng;                              // AbstractDungeon.mapRng, after the act's map
                      bool doorReady() const { return finalAct && rubyKey && emeraldKey && sapphireKey; }
                      std::vector<FloorRecord> path;                 // MetricData: the floors so far (core/runhistory.h)
                      std::vector<std::string> pathDeck, pathRelics; // the deck and relics when they were last compared
                      bool recorded = false;                         // the run is in the history
                      PlayerClass cls = PlayerClass::Ironclad; };    // AbstractDungeon.player's class
    RunState run;
    int64_t nextDay = 0;                                 // the Daily Climb's day (since 1970, UTC)
    int nextAsc = 0;                                     // the picker's ascension level for the next run (0: off)
    u64 nextSeed = 0; bool nextSeedSet = false;          // SeedPanel's seed for the next run (Settings.seed / seedSet)
#if defined(STS3DS_DEV) && defined(STS3DS_CLASS)
    PlayerClass nextClass = (PlayerClass)STS3DS_CLASS;   // dev: `cls=N`
#else
    PlayerClass nextClass = PlayerClass::Ironclad;   // the character select's pick: the next startRun's class
#endif
    const CharacterDef& chr() const { return characterDef(run.cls); }
    // AbstractPlayer.relics: the def, its counter (-1: none shown) and the bar's flash (AbstractRelic.flashTimer, 2 s)
    // and grayscale (used up this fight).
    RoomKind roomKind = RoomKind::Monster;
    // The act's initializeLevelSpecificChances: cardUpgradedChance (Exordium 0, The City 0.25; 0.125 from A12)
    float cardUpgradedChance() const { const float k = run.asc >= 12 ? 0.5f : 1; return run.act >= 3 ? 0.5f * k : run.act == 2 ? 0.25f * k : 0.0f; }
    const char* dungeonId() const { return run.act >= 4 ? "TheEnding" : run.act == 3 ? "TheBeyond" : run.act == 2 ? "TheCity" : "Exordium"; }   // AbstractDungeon.id
    // MainMusic for the act: one of its two tracks, by miscRng.random(1)
    static const char* actTrack(int act, StsRandom& misc) {
        if (act >= 4) return "STS_Act4_BGM_v2";                   // MainMusic "TheEnding": one track, no roll
        const bool a = misc.random((int32_t)1) == 0;
        if (act >= 3) return a ? "STS_Level3_v2" : "STS_Level3-2_v2";
        if (act == 2) return a ? "STS_Level2_NewMix_v1" : "STS_Level2-2_v2";
        return a ? "STS_Level1_NewMix_v1" : "STS_Level1-2_v2";
    }
    // The map's boss icon (DungeonMap.boss): its index in drawMap's kBoss
    static constexpr int kHeartIcon = 9;                 // on the ending sheet (the map's is full)
    static int bossIcon(const std::string& b) {
        static const char* const k[] = {"The Guardian", "Hexaghost", "Slime Boss", "Champ", "Automaton", "Collector",
                                        "Awakened One", "Time Eater", "Donu and Deca", "The Heart"};
        for (int i = 0; i < 10; i++) if (b == k[i]) return i;
        return 0;
    }
    bool noteAvailable() const {                         // isNoteForYourselfAvailable
        return !run.daily && (run.asc == 0 || (run.asc < 15 && run.asc < charstat::get("ASCENSION_LEVEL")));
    }
    void startRun(u64 seed) {
        sts::modding::newRun();
        run = RunState{}; death = DeathView();   // the last run's death screen goes with it
        run.active = true; run.seed = seed; run.cls = nextClass; sortBy = 0; sortTouched = false; for (bool& o : sortAsc) o = false;
        const RunRules rules = nextRules; nextRules = RunRules{}; setRules(rules);
#ifdef STS3DS_DEVFILE
        if (!dev::mods.empty() || dev::daily || dev::loop) {
            RunRules q; q.trial = !dev::daily; q.daily = dev::daily; q.endless = dev::loop > 0;
            for (size_t a = 0; a < dev::mods.size();) { size_t b = dev::mods.find(',', a); if (b == std::string::npos) b = dev::mods.size();
                const int i = findMod(dev::mods.substr(a, b - a)); if (i >= 0) q.mods |= modBit(i); a = b + 1; }
            q.endless |= (q.mods & modBit(MOD_ENDLESS)) != 0;
            setRules(q);
        }
        for (size_t a = 0; a < dev::blights.size();) { size_t b = dev::blights.find(',', a); if (b == std::string::npos) b = dev::blights.size();
            const int i = findBlight(dev::blights.substr(a, b - a)); if (i >= 0) gainBlight((Blight)i); a = b + 1; }
#endif
        run.daily = g_rules.daily; run.trial = g_rules.trial; run.endless = g_rules.endless; run.day = nextDay;
        if (modOn(MOD_DAILY_MODS)) {                                      // setTodaysMods(seed): in place of the screen's daily modifiers
            const ModPick t = todaysMods((int64_t)seed, run.cls);
            g_rules.mods = (g_rules.mods >> MOD_ENDLESS << MOD_ENDLESS) | modBit(t.starter) | modBit(t.generic) | modBit(t.difficulty); setRules(RunRules(g_rules));
        }
        g_rules.watcherLocked = unlocks::charLocked(PlayerClass::Watcher); setRules(RunRules(g_rules));
        unlocks::runAll = -1; run.allUnlocked = unlocks::everythingPref() || run.daily || run.trial; unlocks::runAll = run.allUnlocked; unlocks::apply();
        run.hp = run.maxHp = chr().maxHp; run.gold = chr().gold;          // getLoadout: the class's HP and gold
        setPotionClass(run.cls);                                          // PotionHelper.initialize(chosenClass)
        charstat::cur = run.cls; loadCharSheet(run.cls);
        {   // Exordium's constructor: changeBGM, its track by miscRng.random(1) (miscRng fresh from the seed, nothing drawn yet)
            StsRandom misc((int64_t)seed);
            music::fadeOutBGM(); music::justFadeOutTempBGM();
            music::changeBGM(actTrack(1, misc));
        }
        run.cardRng = StsRandom((int64_t)seed); run.treasureRng = StsRandom((int64_t)seed);
        run.eventRng = StsRandom((int64_t)seed); run.merchantRng = StsRandom((int64_t)seed); run.relicRng = StsRandom((int64_t)seed);
        // the class's starting relic, then initializeRelicList: the pools in RelicLibrary's HashMap order, shuffled
        // by relicRng (common, uncommon, rare, shop, boss)
#ifdef STS3DS_DEVFILE
        if (dev::asc) nextAsc = dev::asc;
#endif
        run.asc = nextAsc;
        if (modOn(MOD_ONE_HP)) run.hp = run.maxHp = 1;                    // setMaxHpOverride
        const std::vector<const char*> gone = startRelics();
        tellMods(sts::modding::RunEvent::PreStartGame);
        initExordiumEventLists(run.events, noteAvailable());              // Exordium's lists
        startRelicPools(gone);
#if defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && (STS3DS_RELICDEMO == 8 || STS3DS_RELICDEMO == 9)
        // dev: `relicdemo=8 autoplay=1` the last batch: Toolbox's pick, Gambling Chip's discard, Potion Belt's five slots
        for (const char* id : {"Toolbox", "Gambling Chip", "Potion Belt", "SacredBark", "Singing Bowl", "Prayer Wheel", "Frozen Eye", "Black Star"})
            run.relics.push_back({findRelicDef(id), relicInitialCounter(findRelicDef(id))});
#elif defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO == 11
        // dev: `relicdemo=11` the pulses and the greyed ones: used up (Omamori, Maw Bank, Lizard Tail), once a fight
        // (Anchor, Fossilized Helix, Horn Cleat), pulsing (Pen Nib at 8, Ink Bottle at 8, Pocketwatch, Orichalcum ...)
        for (auto [id, n] : std::initializer_list<std::pair<const char*, int>>{{"Omamori", 0}, {"MawBank", -2}, {"Lizard Tail", -2}, {"Anchor", -1},
                 {"FossilizedHelix", -1}, {"HornCleat", -1}, {"Pen Nib", 8}, {"InkBottle", 8}, {"Pocketwatch", -1}, {"Orichalcum", -1},
                 {"Centennial Puzzle", -1}, {"Art of War", -1}, {"Du-Vu Doll", -1}, {"Bottled Flame", -1}})
            if (const RelicDef* d = findRelicDef(id)) run.relics.push_back({d, n}); else svcOutputDebugString(id, std::strlen(id));
#elif defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO == 13
        // dev: `relicdemo=13` the Prismatic Shard: one orb slot, and rewards of every colour (with rewarddemo=1)
        run.relics.push_back({findRelicDef("PrismaticShard"), -1});
#elif defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO == 12
        // dev: `relicdemo=12 room=N` the relics that answer a room: a shop (4), a chest, a rest site
        for (const char* id : {"Smiling Mask", "The Courier", "Membership Card", "MealTicket", "MawBank", "Cursed Key", "Ancient Tea Set", "Eternal Feather", "Black Star", "Singing Bowl"})
            if (const RelicDef* d = findRelicDef(id)) run.relics.push_back({d, relicInitialCounter(d)}); else svcOutputDebugString(id, std::strlen(id));
#elif defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO == 10
        // dev: `relicdemo=10 cls=1` the Silent's relics: 3 Shivs and 4 Poison at the start, +4 on Shivs, the discard relics
        for (const char* id : {"Ninja Scroll", "TwistedFunnel", "Snake Skull", "Paper Crane", "WristBlade", "Tingsha", "Tough Bandages",
                               "HoveringKite", "The Specimen"})
            run.relics.push_back({findRelicDef(id), relicInitialCounter(findRelicDef(id))});
#elif defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO == 7
        // dev: `relicdemo=7 restdemo=N` the rest site's relics: Lift (3), Toke (4), Dig (5); Rest (1) with Dream Catcher
        for (const char* id : {"Girya", "Peace Pipe", "Shovel", "Dream Catcher"})
            run.relics.push_back({findRelicDef(id), relicInitialCounter(findRelicDef(id))});
#elif defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO == 4
        // dev: `relicdemo=4` the second batch: Artifact at the start, Vulnerable when a block breaks, 6 block on a shuffle
        for (const char* id : {"ClockworkSouvenir", "HandDrill", "TheAbacus", "Sundial", "Bird Faced Urn", "OrangePellets", "Strange Spoon"})
            run.relics.push_back({findRelicDef(id), relicInitialCounter(findRelicDef(id))});
#elif defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO == 3
        // dev: `relicdemo=3` the uncommon and rare combat relics: Plated Armor, Buffer, Intangible on turn 1 (Incense
        // Burner at 5), 3 damage to all each turn, the counters of Kunai and Pocketwatch
        for (const char* id : {"Thread and Needle", "FossilizedHelix", "Mercury Hourglass", "Kunai", "Pocketwatch", "Torii", "StrikeDummy"})
            run.relics.push_back({findRelicDef(id), relicInitialCounter(findRelicDef(id))});
        run.relics.push_back({findRelicDef("Incense Burner"), 5});
#elif defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO == 2
        // dev: `relicdemo=2` holds boss and Ironclad relics: the live Velvet Choker counter, Snecko Eye's costs and seven
        // cards, no intents (Runic Dome), Strength each turn (Brimstone, Philosopher's Stone), Charon's Ashes on exhausts
        for (const char* id : {"Velvet Choker", "Snecko Eye", "Runic Dome", "Brimstone", "Philosopher's Stone", "Charon's Ashes", "Mark of Pain"})
            run.relics.push_back({findRelicDef(id), relicInitialCounter(findRelicDef(id))});
#elif defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO)
        {   // dev: Anchor, Vajra and Oddly Smooth Stone (ported battle-start hooks), then the common pool's first six
            RelicSpawnContext ctx; ctx.owned = {"Burning Blood"};
            for (const char* id : {"Anchor", "Vajra", "Oddly Smooth Stone"}) {
                const RelicDef* d = findRelicDef(id); run.relics.push_back({d});
                auto& pool = run.relicPools.common; pool.erase(std::remove(pool.begin(), pool.end(), d), pool.end());   // no doubles
            }
            for (int i = 0; i < 6; i++) {
                const RelicDef* d = returnRandomRelic(run.relicPools, RelicTier::Common, ctx);
                run.relics.push_back({d}); RelicRun rr{run.hp, run.maxHp, run.gold}; relicOnEquip(d, rr); run.hp = rr.hp; run.maxHp = rr.maxHp; run.gold = rr.gold;
            }
        }
#endif
        buildCardPools(run.pools, chr().color);
#if defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 2
        // dev: `cards=2` starts with Ironclad skills and powers (their effects, hand picks, power icons)
        for (const char* id : {"Flame Barrier", "Inflame", "Rage", "Armaments", "Corruption", "Feel No Pain", "Burning Pact",
                               "Intimidate", "Warcry", "Offering", "Demon Form", "Shrug It Off", "Juggernaut", "Strike_R", "Strike_R"})
            run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 3
        // dev: `cards=3` starts with colorless cards (their grey frames and cost orbs, powers, picks)
        for (const char* id : {"Panache", "The Bomb", "Trip", "Swift Strike", "Flash of Steel", "Sadistic Nature", "Mayhem",
                               "Purity", "Forethought", "Transmutation", "Apotheosis", "Dark Shackles", "Strike_R", "Defend_R"})
            run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 5
        // dev: `cards=5` starts with the Silent's cards that have their own effects or picks
        for (const char* id : {"Dagger Spray", "Dagger Throw", "Deadly Poison", "Blade Dance", "PiercingWail", "Poisoned Stab",
                               "Survivor", "Bane", "Flying Knee", "Prepared", "Dagger Spray", "Neutralize"})
            run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 6
        // dev: `cards=6` starts with the Silent's uncommons with effects, picks and powers
        for (const char* id : {"Bouncing Flask", "Flechettes", "Noxious Fumes", "Infinite Blades", "Choke", "Well Laid Plans",
                               "Setup", "Accuracy", "Catalyst", "Blur", "Defend_G", "Riddle With Holes"})
            run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 7
        // dev: `cards=7` a small deck of the Silent's rares (all drawn on turn 1, so Grand Finale is playable)
        for (const char* id : {"Adrenaline", "Die Die Die", "Grand Finale", "Storm of Steel", "Corpse Explosion", "Glass Knife", "Envenom"})
            run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 8
        // dev: `cards=8 cls=2` the Defect's orb cards and commons with their own effects (best with cls=2)
        for (const char* id : {"Zap", "Cold Snap", "Ball Lightning", "Dualcast", "Coolheaded", "Sweeping Beam", "Gash",
                               "Barrage", "Compile Driver", "Turbo", "Rebound", "Hologram"})
            run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 9
        // dev: `cards=9 cls=2` the Defect's uncommons
        for (const char* id : {"Glacier", "Blizzard", "Doom and Gloom", "Lockon", "Melter", "Rip and Tear", "Scrape", "Sunder",
                               "Storm", "Loop", "Chaos", "Fusion", "FTL", "Static Discharge", "Heatsinks", "Tempest"})
            run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 10
        // dev: `cards=10 cls=2` the Defect's rares
        for (const char* id : {"Rainbow", "Thunder Strike", "Meteor Strike", "Hyperbeam", "Echo Form", "Electrodynamics",
                               "Multi-Cast", "Fission", "All For One", "Core Surge", "Seek", "Amplify", "Creative AI"})
            run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 11
        // dev: `cards=11 cls=2` the Defect's own effects: Blizzard's ice, Rainbow's rings, Scrape's and Rip and Tear's slashes
        for (const char* id : {"Glacier", "Rainbow", "Scrape", "Blizzard", "Blizzard", "Blizzard", "Blizzard", "Rip and Tear", "Rip and Tear", "Rip and Tear"})
            run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 12
        // dev: `cards=12 cls=3` the Watcher's stances: Wrath, Calm, Mantra into Divinity, Empty Fist out, Scry
        for (const char* id : {"Eruption", "Vigilance", "Prostrate", "Prostrate", "Prostrate", "Prostrate", "Prostrate", "EmptyFist",
                               "ThirdEye", "FlurryOfBlows", "Crescendo", "FlyingSleeves", "FollowUp", "Halt"})
            run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 13
        // dev: `cards=13 cls=3` the Watcher's second batch: powers, picks and effects, all free to play
        for (const char* id : {"Wireheading", "Swivel", "Fasting2", "PathToVictory", "FollowUp", "Omega", "Wish"}) run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 16
        // dev: `cards=16 relicdemo=13` other classes' cards on the Ironclad (Prismatic Shard): orbs in one slot, stances, poison
        for (const char* id : {"Zap", "Dualcast", "Eruption", "Vigilance", "Deadly Poison", "Ball Lightning", "Cold Snap"}) run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 14
        // dev: `cards=14 cls=3` more of them
        for (const char* id : {"Judgement", "Sanctity", "Tantrum", "Ragnarok", "Devotion", "ConjureBlade", "SpiritShield"}) run.deck.push_back({findCardDef(id), false});
#elif defined(STS3DS_CARDDEMO) && STS3DS_CARDDEMO == 4
        // dev: `cards=4` starts with Mind Blasts (MindblastEffect)
        for (int i = 0; i < 6; i++) run.deck.push_back({findCardDef("Mind Blast"), false});
        for (int i = 0; i < 4; i++) run.deck.push_back({findCardDef("Defend_R"), false});
#elif defined(STS3DS_CARDDEMO)
        // dev: `cards=1` starts with the Ironclad attacks that have their own effects
        // and those with their own effects: Carnage, Clash, Bludgeon, Heavy Blade, Hemokinesis, Feed, Searing Blow, Reaper
        for (const char* id : {"Carnage", "Clash", "Bludgeon", "Heavy Blade", "Hemokinesis", "Feed", "Searing Blow", "Reaper",
                               "Iron Wave", "Thunderclap", "Whirlwind", "Anger"})
            run.deck.push_back({findCardDef(id), false});
#else
        addStartingDeck();                                               // with Ascender's Bane, which goes in first
#endif
        {   // dungeonTransitionSetup on the first floor: Lower Max HP, Start each run damaged, Start each run cursed
            if (run.asc >= 14) { run.maxHp = std::max(1, run.maxHp - (run.cls == PlayerClass::Ironclad ? 5 : 4)); run.hp = std::min(run.hp, run.maxHp); }   // getAscensionMaxHPLoss
            if (run.asc >= 6) run.hp = (int)std::floor(run.maxHp * 0.9f + 0.5f);
        }
        for (auto e : {sts::modding::RunEvent::Dungeon, sts::modding::RunEvent::StartGame, sts::modding::RunEvent::StartAct}) tellMods(e);
        for (auto*& p : potions) p = nullptr;
        potionMod = 0;
        // Exordium's constructor: the act's map (mapRng seed + 1), its fight order (monsterRng, new Random(seed):
        // 3 weak, the first strong and 12 more, 10 elites) and the boss; the port's potion stream (seed + 7). The
        // run starts before its first room (currNode (0, -1), firstRoomChosen false).
        run.finalAct = run.trial ? modOn(MOD_THE_ENDING) : !run.daily && finalActAvailable();                               // Settings.setFinalActAvailability
#if defined(STS3DS_DEV)
        // dev: `keys=N` the final act is available; N's bits: 1 Ruby, 2 Emerald, 4 Sapphire already held
        if (dev::keys >= 0) { run.finalAct = true; run.rubyKey = dev::keys & 1; run.emeraldKey = dev::keys & 2; run.sapphireKey = dev::keys & 4; }
#endif
        makeActMap(); mapReset((uint32_t)seed);
        run.monsterRng = StsRandom((int64_t)seed); generateActMonsters(1, run.lists, run.monsterRng);
        run.bosses = initializeActBoss(1, run.monsterRng, unlocks::bossSeen);                // Exordium's constructor: right after the lists
        mapBoss = bossIcon(run.bosses[0]);                                // the map's boss icon
        potionRng = StsRandom((int64_t)seed + 7);
#if defined(STS3DS_DEV) && defined(STS3DS_POTIONDEMO)
#if STS3DS_POTIONDEMO == 2
        potions[0] = findPotion("DuplicationPotion"); potions[1] = findPotion("AttackPotion"); potions[2] = findPotion("SmokeBomb");
#elif STS3DS_POTIONDEMO == 3
        potions[0] = findPotion("EntropicBrew"); potions[1] = findPotion("FairyPotion"); potions[2] = nullptr;
#elif STS3DS_POTIONDEMO == 7
        potions[0] = findPotion("BottledMiracle"); potions[1] = findPotion("StancePotion"); potions[2] = findPotion("Ambrosia");
#elif STS3DS_POTIONDEMO == 8
        potions[0] = findPotion("FocusPotion"); potions[1] = findPotion("PotionOfCapacity"); potions[2] = findPotion("EssenceOfDarkness");
#elif STS3DS_POTIONDEMO == 6
        potions[0] = findPotion("Poison Potion"); potions[1] = findPotion("CunningPotion"); potions[2] = findPotion("GhostInAJar");
#elif STS3DS_POTIONDEMO == 4
        potions[0] = findPotion("BloodPotion"); potions[1] = findPotion("Fruit Juice"); potions[2] = findPotion("EntropicBrew");
#else
        potions[0] = findPotion("Fire Potion"); potions[1] = findPotion("Block Potion"); potions[2] = findPotion("Explosive Potion");
#endif
#endif
    }
    bool inRunDeck(const CardDef* d) const { for (auto& r : run.deck) if (r.def == d) return true; return false; }

    // ======== Combat rewards: CombatRewardScreen, RewardItem, CardRewardScreen, ProceedButton, SkipCardButton,
    // DynamicBanner and OverlayMenu's black screen, with their timings. The reward list is on the touch screen (the
    // game's sheet and item plates at 0.3 of 1080p) and the top screen shows the focused reward large. The card reward
    // puts its three cards and Skip on the touch screen, and the focused card full size with its tips on the top.
    enum { RW_NONE, RW_LIST, RW_CARDS };
    int rwMode = RW_NONE;
    float endBattleTimer = 0.25f;        // AbstractRoom.endBattle: the rewards open 0.25 s after the last action
    struct RwItem { enum Type { Gold, StolenGold, Potion, Cards, Relic, EmeraldKey, SapphireKey } type; int gold = 0, bonus = 0; const PotionDef* pot = nullptr; const RelicDef* relic = nullptr;
                    std::vector<Card*> cards; float flash = 0, glow = 0, glowScale = 1, reticle = 0; bool boss = false;
                    bool linked = false; };   // RewardItem.relicLink: a chest's relic and its Sapphire Key, one or the other
    std::vector<RwItem> rw;
    int linkOf(int i) const {                             // the other half of the pair
        if (i < 0 || i >= (int)rw.size() || !rw[i].linked) return -1;
        for (int k = 0; k < (int)rw.size(); k++) if (k != i && rw[k].linked) return k;
        return -1;
    }
    // RewardItem.applyGoldBonus: Golden Idol adds a quarter (MathUtils.round), but not in a treasure room
    int goldBonus(int g) {                               // and Midas twice as much again
        if (curRoom == RoomType::Treasure) return 0;
        return (ownedRelic("Golden Idol") ? (int)std::floor(g * 0.25f + 0.5f) : 0) + (modOn(MOD_MIDAS) ? 2 * g : 0);
    }
    // An event's fight (AbstractEvent.enterCombat: the EventRoom's own monsters): the rewards the event added before it
    // (addGoldToRewards / addRelicToRewards), no room gold or elite relic, the EventRoom's potion chance.
    const char* forceFight = nullptr; std::string forceEvent;   // the hidden dev menu's next fight / event (enterRoom, EventRoomUi)
    const char* forced(const char* key) { if (forceFight) { key = forceFight; forceFight = nullptr; } return key; }
    bool eventFight = false; std::vector<RwItem> eventRw;
    // An event whose fight hands back to it (Colosseum: rewardAllowed false, then reopen()): no rewards, the event
    // again with the fight's HP and gold
    std::string eventResume;
    void resumeEvent() {
        syncDeckMisc();
        run.hp = c->player.currentHealth; run.maxHp = c->player.maxHealth; run.gold = c->player.gold;
        const std::string k = eventResume; eventResume.clear();
        eventFight = false; eventRw.clear();
        roomUi = makeResumedEvent(*this, k.c_str()); roomUi->enter();
    }
    int rwFocus = 0, rwPress = -1;       // the D-pad's item (rw.size() = Proceed) and the plate the stylus pressed
    float rwAnim = 0, blackA = 0, potRed = 0;   // rewardAnimTimer; the black screen's alpha; TopPanel.flashRed
    struct DynBanner { const char* label = nullptr; float y = 0, startY = 0, targetY = 0, scale = 0, timer = 0, a = 0; bool show = false, bottom = false; };
    DynBanner dyn;
    float procX = 0, procWavy = 0; bool procShow = false, procPress = false;
    bool rwBare = false;   // Proceed alone over the room (a rest site's end): no black screen, sheet or banner
    struct CrCard { Card* c; float x, y, s, ts; bool hovered = false; };
    std::vector<CrCard> cr;
    int crItem = -1, crFocus = 0, crTouch = -1; float skipA = 0; bool skipPress = false, bowl = false, bowlPress = false;
    // kPlateSX: the plates are packed 15% wider than the game's (139 -> 160 px, still inside the 184 px sheet) so the
    // labels, at fonts that read on the 3DS, fit on one line; the icon and text keep the game's offsets from the left.
    static constexpr float kPlateSX = 160.0f / 139, kPlateL = 160 - 80, kItemK = 0.3f, kSheetY = 24, kProcShow = 280, kProcHide = 280 + 500 * kItemK, kProcY = 170;
    static constexpr float kCrY = 134, kCrStep = 340 * 72.0f / 225, kSkipY = 214;   // 3 cards (IMG_WIDTH + PAD_X) apart at 0.75
    // A reward card's place: a fourth (Question Card) brings them closer (and they grow less, to leave the next one's cost clear); all stay on the screen
    float crX(int k, float s) const {
        const int n = (int)cr.size(); const float step = n > 3 ? std::min(kCrStep, (320 - 8 - 72.0f) / (n - 1)) : kCrStep, half = 48 * s + 3;
        return std::clamp(160 + (k - (n - 1) / 2.0f) * step, half, 320 - half);
    }
    float sheetCY() const { return kSheetY + img(g_sheet, spr::rw_sheet).subtex->height / 2.0f; }
    // move(H/2 + 124 - 100i): sheet centre + 170 - 100i. Port: from six on they start higher and closer (the original's list
    // scrolls), so that the last one stays on the sheet
    float itemY(int i) const {
        const int n = (int)rw.size(); const float top = sheetCY() - 170 * kItemK;
        return n > 5 ? top - 16 + i * std::min(100 * kItemK, 146.0f / (n - 1)) : top + 100 * kItemK * i;
    }
    bool itemHovered(int i) const { return buttonsMode ? i == rwFocus : i == rwPress; }
    bool procHovered() const { return buttonsMode ? rwFocus == (int)rw.size() : procPress; }
    static bool onProceed(float x, int px, int py) { return std::fabs(px - x) < 140 * kItemK && std::fabs(py - kProcY) < 78 * kItemK; }
    int itemAt(int px, int py) const {
        for (int i = 0; i < (int)rw.size(); i++) if (std::fabs(px - 160.0f) < 230 * kItemK * kPlateSX && std::fabs(py - itemY(i)) < 45 * kItemK) return i;
        return -1;
    }
    // DynamicBanner.appear: from 50 px under its place, swingOut up and from scale 0 to 1.2 over 0.5 s; its tint
    // (IDLE_COLOR 0.7, text 0.9) fades in at 9/s and out at 18/s.
    static constexpr float kBottomBanner = 0.8f;   // the touch screen's ribbon ("Choose a Card"): its scale of the top's
    void bannerAppear(const char* label, bool bottom) {
        float ty = bottom ? 40 : (1080 - (540 + 260)) * kGame, off = 50 * kGame * (bottom ? kBottomBanner : 1.0f);
        dyn.label = label; dyn.bottom = bottom; dyn.targetY = ty; dyn.startY = dyn.y = ty + off; dyn.scale = 0.25f; dyn.timer = 0.5f; dyn.show = true;
    }
    void tickBannerDyn() {
        const float dt = 1.0f / 60;
        dyn.a = ease::follow(dyn.a, dyn.show ? 1.0f : 0.0f, std::min(1.0f, dt * (dyn.show ? 9 : 18)));
        if (dyn.show && dyn.timer > 0) {
            dyn.timer = std::max(0.0f, dyn.timer - dt);
            float u = (0.5f - dyn.timer) * 2;
            dyn.y = ease::lerp(dyn.startY, dyn.targetY, ease::swingOut(u));
            dyn.scale = std::max(0.01f, ease::lerp(0, 1.2f, ease::swingOut(u)));
        }
    }
    void drawBannerDyn(float z) {
        if (dyn.a < 0.01f || !dyn.label) return;
        // The ribbon is drawn 1.5x the game's proportion (the 3DS's screens made it read too small), packed at that size
        float k = dyn.bottom ? kBottomBanner : 1.0f, cx = dyn.bottom ? 160 : 200;
        C2D_Image b = img(g_ghost, spr::ghost::banner);
        C2D_ImageTint t; C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * dyn.a)), 0.3f);    // IDLE_COLOR: the art times 0.7
        // soft(): the ribbon's half-clear edges write no depth, so they don't cut the reward's glow drawn after it
        soft(true);
        C2D_DrawImageAt(b, cx - b.subtex->width * k / 2, dyn.y - b.subtex->height * k / 2, z, &t, k, k);
        soft(false);
        // losePowerFont at the banner's scale (1.2 at rest), 22 px above its middle
        // kept inside the ribbon's flat middle (about 46% of the art's width): the long labels ("What's  Inside?") shrink
        float ts = dyn.scale / 1.2f * (dyn.bottom ? 0.8f : 1.15f), fit = b.subtex->width * k * 0.46f / std::max(1.0f, textWidth(F_BIG, dyn.label));
        drawTextScaled(F_BIG, dyn.label, cx, dyn.y - 22 * kGame * k * 1.5f, z + 0.001f, C(230, 230, 230, (u8)(255 * dyn.a)),
                       std::min(ts, fit * dyn.scale / 1.2f));
    }
    const char* procLabel = nullptr;   // a room's own label for the bare ProceedButton (TreasureRoom: "Skip Chest")
    const char* proceedLabel() const {                          // CombatRewardScreen.setLabel
        if (procLabel && (rwBare || relicRw)) return procLabel;   // and a relic's reward screen (Calling Bell)
        if (rw.empty()) return spr::kRewardScreenText[0];
        if (rw.size() > 1) return spr::kRewardScreenText[5];
        switch (rw[0].type) { case RwItem::Cards: return spr::kRewardScreenText[1]; case RwItem::Potion: return spr::kRewardScreenText[3]; case RwItem::Relic: return spr::kRewardScreenText[4]; default: return spr::kRewardScreenText[2]; }
    }
    const char* rewardText(const RwItem& r, char* b, size_t n) const {
        switch (r.type) {
        case RwItem::Gold:
            if (r.bonus) std::snprintf(b, n, "%d%s (%d)", r.gold, spr::kRewardItemText[1], r.bonus);
            else std::snprintf(b, n, "%d%s", r.gold, spr::kRewardItemText[1]);
            break;
        case RwItem::StolenGold: std::snprintf(b, n, "%d%s", r.gold, spr::kRewardItemText[0]); break;
        case RwItem::Potion: { const PotionText* pt = potionText(r.pot); std::snprintf(b, n, "%s", pt ? pt->name : r.pot->id); break; }
        case RwItem::Relic: { const spr::RelicText* rt = relicText(r.relic); std::snprintf(b, n, "%s", rt ? rt->name : r.relic->id); break; }   // relic.name
        case RwItem::EmeraldKey: std::snprintf(b, n, "%s", spr::kRewardLinkText[5]); break;
        case RwItem::SapphireKey: std::snprintf(b, n, "%s", spr::kRewardLinkText[6]); break;
        default: std::snprintf(b, n, "%s", spr::kRewardItemText[2]);
        }
        return b;
    }
    // AbstractChest.open's rewards, then combatRewardScreen.open(): no card reward in a TreasureRoom, and the banner
    // is getRandomBannerLabel's treasure pair ("Treasure!" / "What's Inside?").
    // GameTips: the "Random Tips" shuffled, one drawn (and dropped) each time the reward screen opens, refilled when
    // spent; the console build leaves out the "PC Tips". Shown at the foot of the reward list (CombatRewardScreen:
    // TEXT[12] + tip, panelNameFont, LIGHT_GRAY).
    std::vector<int> tipDeck; std::string rwTip;
    void nextTip() {
        if (tipDeck.empty()) for (int i = 0; i < (int)(sizeof spr::kTutRandomTipsText / sizeof *spr::kTutRandomTipsText); i++) tipDeck.push_back(i);
        int i = std::rand() % (int)tipDeck.size();
        rwTip = spr::kTutRandomTipsText[tipDeck[i]]; tipDeck.erase(tipDeck.begin() + i);
    }
    void rewardTip(float v) {
        if (rwTip.empty() || v <= 0) return;
        std::string t = std::string(spr::kCombatRewardText[12]) + rwTip;
        // inside the sheet's face (its ink: 163 of 184 px, screen x 68-231), 12 px in from each side
        auto tl = layoutRich(t.c_str(), F_BODY, 139, RichCtx{nullptr, nullptr, false, C(191, 191, 191)});
        const float lh = ui::lineHeight(F_BODY), bottom = kSheetY + img(g_sheet, spr::rw_sheet).subtex->height - 14;
        const float top = bottom - tl.size() * lh;
        if (!rw.empty() && itemY((int)rw.size() - 1) + 14 > top - 4) return;   // a long list: the plates come first
        drawRuns(tl, F_BODY, 160, top, lh, 0.53f, v * 0.9f, 1, false);
    }
    // The relics that hand out a reward screen (Orrery, Cauldron, Tiny House, Calling Bell): opened over whatever is
    // up (a shop, the boss chest) once no other screen is; Proceed closes it and puts the screen under back.
    const RelicDef* pendingRelicRw = nullptr;
    struct SavedRw { std::vector<RwItem> rw; bool bare = false; const char* label = nullptr; int mode = RW_NONE; bool show = false; } rwSaved;
    bool relicRw = false;
    const RelicDef* screenlessRelicOf(RelicTier tier) {           // returnRandomScreenlessRelic
        for (;;) {
            const RelicDef* d = returnRandomRelic(run.relicPools, tier, spawnContext());
            if (!d) return nullptr;
            if (std::strcmp(d->id, "Bottled Flame") && std::strcmp(d->id, "Bottled Lightning") && std::strcmp(d->id, "Bottled Tornado") && std::strcmp(d->id, "Whetstone")) return d;
        }
    }
    void serveRelicRewards() {
        if (!pendingRelicRw || viewPile || fadeDir || wipe.on || ftueUp()) return;
        const RelicDef* d = pendingRelicRw; pendingRelicRw = nullptr;
        const spr::RelicText* rt = relicText(d);
        auto line = [&](int i) -> const char* { return rt && rt->descCount > i ? rt->desc[i] : nullptr; };
        auto cardsItem = [&]() { RwItem it; it.type = RwItem::Cards;
            for (auto& rc : getRewardCards(run.cardRng, run.blizz, run.pools, RoomKind::Monster, cardUpgradedChance(), rewardCardCount(), rareMul(), anyColorRewards())) it.cards.push_back(offerCard(rc.def, rc.upgraded));
            return it; };
        std::vector<RwItem> items; const char* banner = nullptr; const char* proc = nullptr;
        if (!std::strcmp(d->id, "Orrery")) { for (int i = 0; i < 5; i++) if (RwItem it = cardsItem(); !it.cards.empty()) items.push_back(it); banner = line(1); }
        else if (!std::strcmp(d->id, "Cauldron")) {
            for (int i = 0; i < 5; i++) { RwItem it; it.type = RwItem::Potion; it.pot = returnRandomPotion(potionRng); items.push_back(it); }
            banner = line(1);
        } else if (!std::strcmp(d->id, "Tiny House")) {
            RwItem g; g.type = RwItem::Gold; g.gold = 50; g.bonus = goldBonus(50); items.push_back(g);
            RwItem p; p.type = RwItem::Potion; p.pot = returnRandomPotion(rngs.miscRng); items.push_back(p);
            if (RwItem it = cardsItem(); !it.cards.empty()) items.push_back(it);
            banner = line(3);
        } else {                                                    // Calling Bell: a common, an uncommon and a rare relic
            for (RelicTier t : {RelicTier::Common, RelicTier::Uncommon, RelicTier::Rare}) {
                RwItem r; r.type = RwItem::Relic; r.relic = screenlessRelicOf(t); if (r.relic) items.push_back(r);
            }
            proc = line(2);
        }
        if (!relicRw) rwSaved = {rw, rwBare, procLabel, rwMode, procShow};
        relicRw = true;
        openChestRewards(items);
        if (banner) bannerAppear(banner, false);
        procLabel = proc;
    }
    void closeRelicRewards() {                                      // back to the screen it opened over
        relicRw = false; cr.clear(); crItem = -1; blackA = 0;
        rw = rwSaved.rw; rwBare = rwSaved.bare; procLabel = rwSaved.label; rwMode = rwSaved.mode; procShow = rwSaved.show;
        procX = kProcHide; procPress = false; rwFocus = 0; rwPress = -1;
    }
    void seeRewardRelics() { for (auto& r : rw) if (r.type == RwItem::Relic && r.relic) seen::mark('R', r.relic->id); seen::flush(); }   // CombatRewardScreen: those on show
    void openChestRewards(const std::vector<RwItem>& items) {
        nextTip();
        rw = items; seeRewardRelics(); cr.clear(); crItem = -1; rwBare = false; procLabel = nullptr;
        rwMode = RW_LIST; rwAnim = 0.5f; rwFocus = 0; rwPress = -1; blackA = 0;
        bannerAppear(spr::kRewardScreenText[7 + std::rand() % 2], false);
        procShow = true; procX = kProcHide; procPress = false; procWavy = 0;
    }
    // An event's reward screen (CombatRewardScreen.open with the event's items: the Lab's potions, the Woman in Blue's,
    // the Wheel's relic): getRandomBannerLabel's Rewards! / Spoils! / Loot!
    void openEventRewards(const std::vector<RwItem>& items) {
        openChestRewards(items);
        bannerAppear(spr::kRewardScreenText[9 + std::rand() % 3], false);
    }
    // AbstractRoom.update when the battle is over: Looter's stolen gold (added when it died), the room's gold, the
    // potion (addPotionToRewards, rolled at victory), then setupItemReward's card reward; open() shows them.
    void syncDeckMisc() {                                 // the master deck's misc (Ritual Dagger) back into the run's deck
        if (!c) return;
        for (size_t i = 0; i < run.deck.size() && i < c->masterDeck.size(); i++)
            if (c->masterDeck[i]->def == run.deck[i].def && c->masterDeck[i]->misc > 0) run.deck[i].misc = (int16_t)c->masterDeck[i]->misc;
        for (int i : c->deckUpgrades) if (i < (int)run.deck.size() && c->masterDeck[i]->def == run.deck[i].def) run.deck[i].upgraded++;   // Lesson Learned
        c->deckUpgrades.clear();
    }
    bool tallyFight() {
        bool escaped = false; for (auto& m : c->monsters) escaped |= m->isEscaping;
        // AbstractRoom.update at the battle's end, by room (not by monster; an event's fight counts none):
        // bossCount (onBossVictoryLogic) and perfect, elites1Slain, monstersSlain (none escaped); endBattle's champion
        {
            RunTally& tl = run.tally; const bool unhurt = c->damageReceivedThisCombat - c->hpLossThisCombat <= 0;
            if (!eventFight) {
                if (roomKind == RoomKind::Boss) { tl.bossCount++; if (unhurt) tl.perfect++; charstat::add("BOSS_KILL"); }   // incrementBossSlain
                else if (roomKind == RoomKind::Elite) { if (!inEnding()) (run.act >= 3 ? tl.elites3Slain : run.act == 2 ? tl.elites2Slain : tl.elites1Slain)++; }   // The Ending's elites count for none
                else if (!escaped) tl.monstersSlain++;
                if (roomKind == RoomKind::Elite && !c->smoked && unhurt) tl.champion++;
            }
            tl.overkill |= c->overkill; tl.combo |= c->combo;
        }
        histFight();
        return escaped;
    }
    // The Beyond's boss or the Heart is dead: MonsterRoomBoss there drops nothing, only Proceed (AbstractRoom.update)
    bool lastBoss() const { return run.act >= 3 && roomKind == RoomKind::Boss && !eventFight && !run.endless; }
    void openHeartWon() {
        syncDeckMisc(); tallyFight(); bossCurses();
        openProceedOnly();
        inspecting = false; selected = -1; targeting = false; cancelDrag(); potOpen = potAim = barFocus = -1;
        saveRun(SAVE_POST_COMBAT);
    }
    void openRewards() {
        if (lastBoss()) { openHeartWon(); return; }
        syncDeckMisc();
        nextTip();
        rw.clear();
        int stolen = 0; for (auto& m : c->monsters) if ((m->id == "Looter" || m->id == "Mugger") && !m->isEscaping && m->isDying) stolen += static_cast<Thief*>(m.get())->stolenGold;   // Looter.die
        if (stolen) { RwItem r; r.type = RwItem::StolenGold; r.gold = stolen; rw.push_back(r); }
        const bool escaped = tallyFight(); bossCurses();
        int g = eventFight ? 0 : rollCombatGold(run.treasureRng, rngs.miscRng, roomKind, escaped, run.asc);   // an EventRoom: no room gold
        if (g) { RwItem r; r.type = RwItem::Gold; r.gold = g; r.bonus = goldBonus(g); rw.push_back(r); }
        if (eventFight) { for (auto& r : eventRw) rw.push_back(r); eventRw.clear(); }   // what the event put in the room's rewards
        if (roomKind == RoomKind::Elite && !eventFight) {                      // MonsterRoomElite.dropReward: relicRng 0-99 for the tier
            const int up = modOn(MOD_ELITE_SWARM) ? 10 : 0;
            RelicTier t = returnRandomRelicTier(run.relicRng, 50, 33, up);
            BlightState* mimic = blight(BL_MIMIC); if (mimic) mimic->flash = 2;   // Mimic Infestation: the elites carry nothing
            if (!mimic) {
            RwItem r; r.type = RwItem::Relic; r.relic = returnRandomRelic(run.relicPools, t, spawnContext()); if (r.relic) rw.push_back(r);
            if (const RelicDef* bs = ownedRelicDef("Black Star")) {   // addNoncampRelicToRewards(returnRandomRelicTier())
                (void)bs;
                RwItem b; b.type = RwItem::Relic; b.relic = nonCampfireRelic(returnRandomRelicTier(run.relicRng, 50, 33, up)); if (b.relic) rw.push_back(b);
            }
            // addEmeraldKey: the burning elite's, after its relics
            if (run.finalAct && !run.emeraldKey && !rw.empty() && mapCurX == actMap.emeraldX && mapCurY == actMap.emeraldY) { RwItem k; k.type = RwItem::EmeraldKey; rw.push_back(k); }
            }
        }
        const bool vintage = modOn(MOD_VINTAGE) && roomKind == RoomKind::Monster && !eventFight;
        if (vintage) {                                            // MonsterRoom.dropReward: a relic in place of the cards
            const int roll = run.relicRng.random((int32_t)0, (int32_t)99);
            RwItem r; r.type = RwItem::Relic; r.relic = returnRandomRelic(run.relicPools, roll < 50 ? RelicTier::Common : roll > 85 ? RelicTier::Rare : RelicTier::Uncommon, spawnContext());
            if (r.relic) rw.push_back(r);
        }
        if (potionDrop) { RwItem r; r.type = RwItem::Potion; r.pot = potionDrop; rw.push_back(r); }
        if (c->smoked) {                                          // openCombat(TEXT[1] "Fled...", true): the room's rewards were
            rw.clear();                                           // rolled but none show, no card reward (no cardRng), Proceed
            rwMode = RW_LIST; rwAnim = 0.5f; rwFocus = 0; rwPress = -1;
            bannerAppear(spr::kRoomText[1], false);
            procShow = true; procX = kProcHide; procPress = false; procWavy = 0;
            inspecting = false; selected = -1; targeting = false; cancelDrag(); potOpen = potAim = barFocus = -1;
            saveRun(SAVE_POST_COMBAT);
            return;
        }
        RwItem cards; cards.type = RwItem::Cards; cards.boss = roomKind == RoomKind::Boss;
        if (!vintage) for (auto& rc : getRewardCards(run.cardRng, run.blizz, run.pools, roomKind, cardUpgradedChance(), rewardCardCount(), rareMul(), anyColorRewards())) cards.cards.push_back(offerCard(rc.def, rc.upgraded));
        if (!cards.cards.empty()) rw.push_back(cards);
        if (roomKind == RoomKind::Monster && !eventFight && !vintage && ownedRelic("Prayer Wheel")) {   // CombatRewardScreen.setupItemReward: a second card reward
            RwItem more; more.type = RwItem::Cards;
            for (auto& rc : getRewardCards(run.cardRng, run.blizz, run.pools, roomKind, cardUpgradedChance(), rewardCardCount(), rareMul(), anyColorRewards())) more.cards.push_back(offerCard(rc.def, rc.upgraded));
            if (!more.cards.empty()) rw.push_back(more);
        }
        seeRewardRelics();
        rwMode = RW_LIST; rwAnim = 0.5f; rwFocus = 0; rwPress = -1;
        static const int kLabels[3] = {9, 10, 11};               // getRandomBannerLabel: Rewards! / Spoils! / Loot!
        bool mugged = false; for (auto& m : c->monsters) mugged |= (m->id == "Looter" || m->id == "Mugger") && m->isEscaping;   // Looter's escape: room.mugged
        bannerAppear(mugged ? spr::kRoomText[0] : spr::kRewardScreenText[kLabels[std::rand() % 3]], false);   // openCombat(TEXT[0])
        procShow = true; procX = kProcHide; procPress = false; procWavy = 0;
        inspecting = false; selected = -1; targeting = false; cancelDrag(); potOpen = potAim = barFocus = -1;
        saveRun(SAVE_POST_COMBAT);                                // AbstractRoom.update: SaveFile(POST_COMBAT)
    }
    // reopen(): back from the card reward, the sheet fades in again (0.2 s) under a new banner label.
    void reopenRewards() {
        rwMode = RW_LIST; rwAnim = 0.2f; crItem = -1; cr.clear();
        static const int kLabels[3] = {9, 10, 11};
        bannerAppear(spr::kRewardScreenText[kLabels[std::rand() % 3]], false);
        procShow = true; procPress = false;
        rwFocus = std::min(rwFocus, (int)rw.size());
    }
    void openCardReward(int item) {
        crItem = item; rwMode = RW_CARDS; cr.clear(); crFocus = 0; crTouch = -1; skipA = 0; skipPress = false; viewUpgrade = false;
        bowl = draftLeft == 0 && ownedRelic("Singing Bowl") != nullptr; bowlPress = false;
        for (Card* k : rw[item].cards) seen::mark('C', k->def->id);
        seen::flush();
        for (Card* k : rw[item].cards) cr.push_back({k, 160, kCrY, 0.75f, 0.75f});   // placeCards: all start mid-screen at 0.75
        bannerAppear(spr::kRewardItemText[4], true);               // "Choose a Card"
        procShow = false; procPress = false;
        for (int k = 0; k < (int)cr.size(); k++)                   // CardRewardScreen.open: a Power among them, once
            if (cr[k].c->type == CardType::Power && ftTip("POWER_TIP", spr::kTutPlayerTipsLabel[0], spr::kTutPlayerTipsText[0], FS_CARD, k)) break;
    }
    // RewardItem.claimReward
    void claim(int i) {
        RwItem& r = rw[i];
        switch (r.type) {
        case RwItem::Gold: case RwItem::StolenGold: sfx::play("GOLD_GAIN"); if (!goldBlocked()) { c->player.gold += r.gold + r.bonus; run.tally.goldGained += r.gold + r.bonus; onGoldGained(); } break;
        case RwItem::Potion: {
            if (potionBlocked()) break;                            // Sozu: the reward is used up, no potion
            int slot = -1; for (int k = 0; k < potSlots(); k++) if (!potions[k]) { slot = k; break; }
            if (slot < 0) { potRed = 1; rwTip = spr::kTutRandomTipsLabel[0]; return; }   // no room: TopPanel.flashRed, the reward stays, getPotionTip
            if (!run.path.empty()) run.path.back().notes.push_back(std::string("p") + r.pot->id);
            potions[slot] = r.pot; potFlash[slot] = 1; playPotionSound(); potionGot(r.pot);   // obtainPotion: flash(), playPotionSound()
            ftTip("POTION_TIP", spr::kTutPotionTipLabel[0], spr::kTutPotionTipText[0], FS_POTION, slot); break;
        }
        case RwItem::Cards:
            for (const char* id : {"Question Card", "Busted Crown"}) if (OwnedRelic* q = ownedRelic(id)) q->flash = 2;
            openCardReward(i); return;             // claimReward returns false: stays until a card is taken
        case RwItem::Relic: obtainRelic(r.relic); sfx::play(r.relic->landing); run.relics.back().flash = 2; break;   // instantObtain
        case RwItem::EmeraldKey: obtainKey(1); break;
        case RwItem::SapphireKey: obtainKey(2); break;
        }
        if (const int k = linkOf(i); k >= 0) { rw.erase(rw.begin() + k); if (k < i) i--; }   // relicLink: ignoreReward, the other goes
        rw.erase(rw.begin() + i);                                  // positionRewards: the rest move up at once
        rwFocus = std::min(rwFocus, (int)rw.size());
    }
    // CardRewardScreen.acquireCard: FastCardObtainEffect -> Soul.obtain, the card shrinking on its way to the deck.
    void takeCard(int k) {
        CrCard& cc = cr[k];
        for (int i = 0; i < (int)cr.size(); i++) if (i != k) histSkip(cr[i].c);
        if (cardObtain(cc.c->def, cc.c)) deckAdd(cc.c->def, cc.c);
        ghosts.push_back(makeSoul(cc.c, cc.x, cc.y, 96 * cc.s, 0, 3));
        sfx::play("CARD_SELECT"); sfx::play("CARD_OBTAIN");         // FastCardObtainEffect, its soul 0.01 s later
        if (draftLeft > 0) { draftTaken(); return; }               // the draft: the next three
        rw.erase(rw.begin() + crItem);                             // takeReward
        reopenRewards();
    }
    // ProceedButton: the map opens over the rewards (dismissable: Return goes back to them).
    void proceed(bool click = true) {
        if (click) sfx::play("UI_CLICK_1");                         // ProceedButton (an event's way out has no sound)
        if (relicRw) {                                    // callingBellCheck: its three relics all left behind, once a run
            int n = 0; for (auto& r : rw) n += r.type == RwItem::Relic;
            if (n == 3 && ftBellTip && !ftueUp()) { ftBellTip = false; ftShow(spr::kTutRewardsTipLabel[0], spr::kTutRewardsTipText[1], FS_NONE); return; }
            closeRelicRewards(); return;
        }
        // rewards left behind, the first time (not after an event's fight or a boss): the console's MSG[1]
        if (!atBoss && !eventFight && curRoom != RoomType::Event && !rw.empty() && !rwBare &&
            ftTip("CARD_REWARD_TIP", spr::kTutRewardsTipLabel[0], spr::kTutRewardsTipText[1], FS_NONE)) return;
        run.hp = c->player.currentHealth; run.maxHp = c->player.maxHealth; run.gold = c->player.gold;
        if (actDone) { runOver(); run.active = false; toHome = true; return; }   // Main Menu
        if (inBossChest) {                                // goToNextDungeon: the next act (the port stops after The City)
            if (!fadeDir) { nextRoom = run.act < 3 || run.endless ? 3 : 2; if (nextRoom == 3) { fadeDir = 1; fadeTimer = fadeTime(); } else roomFade(); procShow = false;
                            if (nextRoom == 3) { music::fadeOutBGM(); music::fadeOutTempBGM(); } }
            return;
        }
        if (atBoss) {                                     // the boss chest; after The Beyond's, the VictoryRoom (goToVictoryRoomOrTheDoor)
            if (!fadeDir) { nextRoom = inEnding() ? 4 : doubleBoss() ? 5 : run.act >= 3 && !run.endless ? 2 : 1; roomFade(); procShow = false;
                            if (nextRoom >= 2) { music::fadeOutBGM(); music::fadeOutTempBGM(); } }
            return;
        }

        openMap(false);
    }
    // Card faces come off the SD card one every few frames while the player looks elsewhere, not all in the frame that opens
    // on them. True while there was one to load.
    int preloadT = 0;
    bool preload(const std::vector<Card*>& v) {
        if (++preloadT % 6) return true;
        for (Card* k : v) { const size_t n = g_cardArt.size(); cardImage(k, true); if (g_cardArt.size() != n) return true; }
        return false;
    }
    void tickRewards() {
        const float dt = 1.0f / 60;
        if (rwMode == RW_LIST) for (auto& r : rw) if (r.type == RwItem::Cards && preload(r.cards)) break;
        tickBannerDyn();
        if (potRed > 0) potRed = std::max(0.0f, potRed - dt);
        if (rwMode == RW_NONE) {
            if (!roomless && c->outcome() == Combat::Outcome::Victory && ready() && deathsDone() && victoryHealed && potionRolled && (endBattleTimer -= dt) < 0) { if (!lastBoss() || inEnding()) sfx::play("VICTORY"); if (!eventResume.empty()) resumeEvent(); else openRewards(); }   // AbstractRoom: VICTORY as the phase completes (not after The Beyond's boss)
            return;
        }
        blackA = rwBare ? 0 : std::min(0.85f, blackA + dt * 2);    // showBlackScreen: to 0.85 at 2/s
        if (rwAnim > 0) rwAnim = std::max(0.0f, rwAnim - dt);
        procWavy += dt * 3;
        float pt = procShow ? kProcShow : kProcHide;
        procX = std::fabs(procX - pt) < 0.5f ? pt : ease::follow(procX, pt, dt * 9);
        for (int i = 0; i < (int)rw.size(); i++) {
            RwItem& r = rw[i];
            if (r.flash > 0) r.flash = std::max(0.0f, r.flash - dt);
            if (r.glow <= 0) { r.glow = 1.1f; r.glowScale = 1; }   // a RewardGlowEffect at a time, 1.1 s, growing dt / 20
            r.glow -= dt; r.glowScale += dt / 20;
            r.reticle = itemHovered(i) && buttonsMode ? std::min(1.0f, r.reticle + dt * 3) : 0;
        }
        if (rwMode == RW_CARDS) {
            for (int k = 0; k < (int)cr.size(); k++) {
                CrCard& cc = cr[k];
                bool hv = buttonsMode ? k == crFocus : k == crTouch;
                if (hv && !cc.hovered) cc.ts = cr.size() > 3 ? 0.86f : 1.0f; else if (!hv && cc.hovered) cc.ts = 0.75f;   // hover() / unhover(); port: up in a few frames, where hover() jumps
                cc.hovered = hv;
                float tx = crX(k, cc.s);
                cc.x = std::fabs(cc.x - tx) < 0.2f ? tx : ease::follow(cc.x, tx, dt * 6);        // cardLerpSnap
                cc.s = std::fabs(cc.s - cc.ts) < 0.003f ? cc.ts : ease::follow(cc.s, cc.ts, std::min(1.0f, dt * (hv ? 20 : 7.5f)));   // cardScaleLerpSnap
            }
            skipA = std::fabs(skipA - 1) < 0.01f ? 1 : ease::follow(skipA, 1, dt * 12);            // fadeLerpSnap
        }
    }
    // ---- input
    int crAt(int px, int py) const {
        for (int k = (int)cr.size() - 1; k >= 0; k--) { float w = 96 * cr[k].s, h = w * 101 / 72;
            if (std::fabs(px - cr[k].x) < w / 2 && std::fabs(py - cr[k].y) < h / 2) return k; }
        return -1;
    }
    // SkipCardButton.show(true) slides 165 left and SingingBowlButton (SHOW_X + 165) comes out on the right
    float skipX() const { return 160 - (bowl ? 165 * kItemK * skipA : 0); }
    float bowlX() const { return 160 + 165 * kItemK * skipA; }
    bool onSkip(int px, int py) const { return std::fabs(px - skipX()) < 130 * kItemK && std::fabs(py - kSkipY) < 40 * kItemK; }
    bool onBowl(int px, int py) const { return bowl && std::fabs(px - bowlX()) < 130 * kItemK && std::fabs(py - kSkipY) < 40 * kItemK; }
    void takeBowl() {                                                // SingingBowlButton.onClick: +2 max HP, the reward gone
        if (OwnedRelic* r = ownedRelic("Singing Bowl")) r->flash = 2;
        sfx::play("SINGING_BOWL", 1, 1 + frand(-0.2f, 0.1f));   // playA(key, random(-0.2, 0.1))
        if (!run.path.empty()) run.path.back().notes.push_back("bSinging Bowl");
        for (auto& k : cr) histSkip(k.c);
        if (!fullBelly()) {
            const int g = modMaxHp(2); raiseMaxHp(run.maxHp, run.hp, g);
            if (c) { c->player.maxHealth = std::max(1, c->player.maxHealth + g); if (g > 0) c->player.heal(*c, g); else c->player.currentHealth = std::min(c->player.currentHealth, c->player.maxHealth); }
            if (g > 0) healSfx();
        }
        rw.erase(rw.begin() + crItem);
        reopenRewards();
    }
    bool rewardsInput(u32 down, u32 up, u32 held) {
        if (rwMode == RW_NONE) return false;
        if (viewInput(down, up, held)) return true;              // the deck and map stay open to look at
        touchPosition t; hidTouchRead(&t);
        if (rwMode == RW_LIST) {
            int n = (int)rw.size();
            if (down & KEY_DUP) { rwFocus = rwFocus <= 0 ? n : rwFocus - 1; sfx::play("UI_HOVER"); }   // updateControllerInput wraps; Proceed below the last
            if (down & KEY_DDOWN) { rwFocus = rwFocus >= n ? 0 : rwFocus + 1; sfx::play("UI_HOVER"); }   // RewardItem: UI_HOVER as the hover starts
            if (down & KEY_A) { if (rwFocus < n) { rw[rwFocus].flash = 0.5f; sfx::play("UI_CLICK_1", 1, 1.1f); claim(rwFocus); } else proceed(); return true; }
            if (down & KEY_SELECT) { proceed(); return true; }
            if (down & KEY_TOUCH) { rwPress = itemAt(t.px, t.py); procPress = rwPress < 0 && onProceed(procX, t.px, t.py);
                                    if (rwPress >= 0 || procPress) sfx::play("UI_HOVER"); }
            if (held & KEY_TOUCH) { lastTouch = t; }
            if (up & KEY_TOUCH) {                                  // a hitbox acts on release over it
                int i = itemAt(lastTouch.px, lastTouch.py);
                if (rwPress >= 0 && i == rwPress) { rw[i].flash = 0.5f; rwPress = -1; sfx::play("UI_CLICK_1", 1, 1.1f); claim(i); return true; }
                if (procPress && onProceed(procX, lastTouch.px, lastTouch.py)) { procPress = false; proceed(); return true; }
                rwPress = -1; procPress = false;
            }
            return true;
        }
        // RW_CARDS
        int n = (int)cr.size();
        if (down & KEY_DLEFT) crFocus = (crFocus + n - 1) % n;
        if (down & KEY_DRIGHT) crFocus = (crFocus + 1) % n;
        if (down & (KEY_DLEFT | KEY_DRIGHT)) sfx::play("CARD_OBTAIN", 0.4f);   // justHovered
        if (down & (KEY_L | KEY_R)) viewUpgrade = !viewUpgrade;   // the View Upgrade toggle (the top screen's preview)
        if (down & KEY_A) { takeCard(crFocus); return true; }
        if ((down & KEY_B) && draftLeft == 0) { sfx::play("UI_CLICK_1"); reopenRewards(); return true; }   // SkipCardButton: the card reward stays on the list
        if ((down & KEY_Y) && bowl) { takeBowl(); return true; }
        if (down & KEY_TOUCH) { skipPress = draftLeft == 0 && onSkip(t.px, t.py); bowlPress = onBowl(t.px, t.py); }
        if (held & KEY_TOUCH) lastTouch = t;
        if (up & KEY_TOUCH) {
            if (bowlPress) { bowlPress = false; if (onBowl(lastTouch.px, lastTouch.py)) takeBowl(); return true; }
            if (skipPress) { skipPress = false; if (onSkip(lastTouch.px, lastTouch.py)) { sfx::play("UI_CLICK_1"); reopenRewards(); } return true; }
            int k = crAt(lastTouch.px, lastTouch.py);
            if (k >= 0) { if (k == crTouch) takeCard(k); else { crTouch = k; sfx::play("CARD_OBTAIN", 0.4f); } }   // touch screens: a tap picks, a second takes
        }
        return true;
    }
    // ---- drawing
    void reticleBox(float cx, float cy, float hw, float hh, float a, float z) {   // renderReticle: corners close in as it fades in
        if (a <= 0) return;
        float off = ease::lerp(18, 12, ease::fade(a)) * kItemK;
        C2D_Image rc = img(g_sheet, spr::ui_reticle); const float pi = 3.14159265f;
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAtRotated(rc, cx - hw + off, cy - hh + off, z, 0, &t, 1, 1);
        C2D_DrawImageAtRotated(rc, cx + hw - off, cy - hh + off, z, pi / 2, &t, 1, 1);
        C2D_DrawImageAtRotated(rc, cx + hw - off, cy + hh - off, z, pi, &t, 1, 1);
        C2D_DrawImageAtRotated(rc, cx - hw + off, cy + hh - off, z, -pi / 2, &t, 1, 1);
    }
    // What the buttons do here, on one line at the foot of the top screen (the combat prompts' icons, Kreon).
    void rewardTopHints(float a) {
        if (a <= 0) return;
        u32 col = C(191, 191, 191, (u8)(255 * a));
        const bool none = rw.empty();                             // nothing to claim (fled, or all taken): only Proceed
        if (!buttonsMode) { if (!none) drawText(F_SMALL, tr("Tap a reward to claim it"), 200, 218, 0.92f, col, 1); return; }
        struct H { int icon; const char* label; };
        const H all[3] = {{spr::btn_ud, tr("Choose")}, {spr::btn_a, tr("Claim")}, {-2, tr("Proceed")}};
        const H* hs = none ? all + 2 : all; const int nh = none ? 1 : 3;
        float w = 0; for (int k = 0; k < nh; k++) w += (hs[k].icon == -2 ? 34 : 18) + textWidth(F_SMALL, hs[k].label) + 16;
        float x = std::floor(200 - (w - 16) / 2), yc = 224;
        float keep = promptA; promptA = a;
        for (int k = 0; k < nh; k++) { const H& h = hs[k];
            if (h.icon == -2) x += selectPill(x, yc, 0.92f) + 2;
            else { C2D_ImageTint t; C2D_AlphaImageTint(&t, a); C2D_DrawImageAt(img(g_sheet, h.icon), x, yc - 7, 0.92f, &t, 1, 1); x += 18; }
            drawText(F_SMALL, h.label, x, yc - inkMid(F_SMALL, 'a'), 0.92f, col, 0, false);
            x += textWidth(F_SMALL, h.label) + 16;
        }
        promptA = keep;
    }
    // ---- The top screen of the reward list. The touch screen already lists the rewards on the game's plates, so the
    // top screen is a calm, centred view of the focused one, over the dimmed room. The top bar stays bright above the
    // black screen (the game draws TopPanel over it), so the gold counts up as it is claimed. Three bands, one axis:
    //   y  40-  76  the DynamicBanner (Rewards! / Spoils! / Loot!)
    //   y  96- 200  the focused reward: its icon (48 px) on a faint halo, its name in GOLD under it, then one quiet
    //               line saying what claiming does. Rises and fades in on each new focus.
    //               Proceed instead: its name and line at 92-110, then a strip of the map (122-210, proceedRoad).
    //   y 216- 232  the button line, dimmed so it reads as a footnote
    static constexpr float kRwIconY = 120, kRwNameY = 162, kRwLineY = 176;
    static constexpr float kProcNameY = 92, kProcLineY = 104;   // Proceed: its name and line above the map strip
    int topKey = -99; float topIn = 1;   // what the top screen shows (item index, -1 Proceed) and its rise-in, 0 -> 1
    int rewardIcon(const RwItem& r) const {
        if (r.type == RwItem::Potion) { const PotionText* pt = potionText(r.pot); return pt ? pt->sprL : -1; }
        if (r.type == RwItem::EmeraldKey) return spr::end_green_rwl;
        if (r.type == RwItem::SapphireKey) return spr::end_blue_rwl;
        return r.type == RwItem::Cards ? spr::rw_card_l : spr::rw_gold_l;
    }
    static u32 withAlpha(u32 col, float a) { return (col & 0x00FFFFFF) | ((u32)(((col >> 24) & 0xFF) * std::max(0.0f, std::min(1.0f, a))) << 24); }
    // The faint halo: a few wide, very faint additive circles that breathe slowly.
    void rewardHalo(float cx, float cy, float a, u32 rgb) {
        float pulse = 0.94f + 0.06f * std::sin(procWavy * 1.1f);
        additive(true);
        for (int k = 0; k < 5; k++) C2D_DrawCircleSolid(cx, cy, 0.905f, (14 + k * 5) * pulse, (rgb & 0x00FFFFFF) | ((u32)(u8)(11 * a) << 24));
        additive(false);
    }
    // The icon (or Proceed's chevrons) and the name, centred; rise is how far below its place it still is.
    void rewardHero(int icon, const char* name, u32 nameCol, float a, float rise, const RelicDef* relic = nullptr, const PotionDef* pot = nullptr) {
        float iy = kRwIconY + rise;
        if (relic) {                                             // the relic's 128 px art at 0.5625, outline first
            rewardHalo(200, iy, a, kGold);
            C2D_ImageTint o; C2D_PlainImageTint(&o, C(0, 0, 0, (u8)(64 * a)), 1);
            C2D_DrawImageAtRotated(relicImgL(relic), 200, iy, 0.909f, 0, &o, 1.06f, 1.06f);
            C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
            C2D_DrawImageAtRotated(relicImgL(relic), 200, iy, 0.91f, 0, &t, 1, 1);
        } else if (pot && potionText(pot)) {                     // from its own large picture
            rewardHalo(200, iy, a, kGold); potionLarge(potionText(pot), 200, iy, 48, 0.91f, a);
        } else if (icon >= 0) {
            C2D_Image im = img(g_sheet, icon); float s = 48.0f / im.subtex->height;
            rewardHalo(200, iy, a, kGold);
            C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
            C2D_DrawImageAt(im, std::floor(200 - im.subtex->width * s / 2), std::floor(iy - 24), 0.91f, &t, s, s);
        }
        ui::Font nf = textWidth(F_BIG, name) <= 340 ? F_BIG : F_BOLD;
        drawText(nf, name, 200, kRwNameY + rise - inkMid(nf, 'H'), 0.92f, withAlpha(nameCol, a), 1);
    }
    // One quiet line under the name, centred and wrapped in 300 px, in the tip fonts' cream with their colour marks.
    void rewardLine(const char* d, float a, float rise, const char* warn = nullptr, float y0 = kRwLineY) {
        std::vector<TextLine> tl; ui::Font f; float lh, y = y0 + rise;
        fitRich(tl, f, lh, d, 300, 238 - y0 - (warn ? 16 : 0));
        drawRuns(tl, f, 200, y, lh, 0.92f, a * 0.85f, 1, false);
        if (warn) drawText(F_BODY, warn, 200, y + tl.size() * lh + 2, 0.92f, withAlpha(kRed, a * std::max(0.5f, std::min(1.0f, potRed * 2))), 1);
    }
    // RewardItem's tip on a linked reward (TEXT[8] + the other's name in gold + TEXT[9])
    std::string linkLine(const RwItem& r) const {
        const int k = linkOf((int)(&r - rw.data())); if (k < 0) return tr("One of three keys");
        char nm[128]; rewardText(rw[k], nm, sizeof nm);
        std::string g; for (const char* p = nm; *p; p++) { if (p == nm || p[-1] == ' ') g += "#y"; g += *p; }
        return spr::kRewardLinkText[8] + g + spr::kRewardLinkText[9];
    }
    void rewardEffect(const RwItem& r, float a, float rise) {
        char d[640] = "";
        switch (r.type) {
        case RwItem::Gold: std::snprintf(d, sizeof d, tr("Brings your gold to #g%d"), c->player.gold + r.gold + r.bonus); break;
        case RwItem::StolenGold: std::snprintf(d, sizeof d, tr("The Looter's take, back: gold to #g%d"), c->player.gold + r.gold); break;
        case RwItem::EmeraldKey: std::snprintf(d, sizeof d, tr("One of three keys")); break;
        case RwItem::SapphireKey: std::snprintf(d, sizeof d, "%s", linkLine(r).c_str()); break;
        case RwItem::Cards: std::snprintf(d, sizeof d, r.boss ? tr("Choose 1 of %d rare cards, or skip") : tr("Choose 1 of %d cards, or skip"), (int)r.cards.size()); break;
        case RwItem::Relic: {                                    // its description, then its flavour text, quieter
            const spr::RelicText* rt = relicText(r.relic); if (!rt) return;
            std::string desc = relicDescription(r.relic, rt->desc, rt->descCount, ".");
            std::vector<TextLine> tl; ui::Font f; float lh, y = kRwLineY + rise;
            std::vector<TextLine> fl = layoutRich(rt->flavor, flavorFont(), 340, RichCtx{nullptr, nullptr, false, C(180, 170, 150)});
            if (!fitRich(tl, f, lh, desc.c_str(), 300, 238 - kRwLineY - 2 - fl.size() * ui::lineHeight(flavorFont()))) {   // Tiny House: no room for its quote
                fl.clear(); fitRich(tl, f, lh, desc.c_str(), 300, 238 - kRwLineY); }
            drawRuns(tl, f, 200, y, lh, 0.92f, a * 0.85f, 1, false);
            y += tl.size() * lh + 2;
            drawRuns(fl, flavorFont(), 200, y, ui::lineHeight(flavorFont()), 0.92f, a * 0.7f, 1, false);
            y += fl.size() * ui::lineHeight(flavorFont()) + 1;
            if (!relicPorted(r.relic)) drawText(F_TINY, "(Its effect is not ported yet)", 200, y, 0.92f, withAlpha(C(150, 150, 150), a), 1);
            return;
        }
        case RwItem::Potion: {
            const PotionText* pt = potionText(r.pot); if (pt) std::snprintf(d, sizeof d, "%s", potionDescription(pt, potency(r.pot)).c_str());
            int used = 0; for (auto* p : potions) used += p != nullptr;
            rewardLine(d, a, rise, used >= potSlots() ? tr("No free potion slot") : nullptr); return;
        }
        }
        rewardLine(d, a, rise);
    }
    // Proceed always leads to the map, so its top screen is the road ahead: a strip of the act's map paper unrolls
    // between the name and the button line, the current room near its foot (the first floor before the first room)
    // and the rooms it leads to pulsing above it, as they will on the map. Clipped by the scissor, since the sheets
    // are taller than the screen; its top and foot fade into the black screen.
    static constexpr float kRoadTop = 122, kRoadH = 88, kRoadFoot = 22;   // the current room sits kRoadFoot above the foot
    void scissorTop(float x, float y, float w, float h) {   // the top screen's framebuffer is 240 x 400, turned
        C2D_Flush();
        C3D_SetScissor(GPU_SCISSOR_NORMAL, (u32)std::max(0.0f, 240 - (y + h)), (u32)std::max(0.0f, 400 - (x + w)), (u32)std::min(240.0f, 240 - y), (u32)std::min(400.0f, 400 - x));
    }
    void scissorOff() { C2D_Flush(); C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0); }
    void proceedRoad(float a, float e) {
        const float h = std::floor(kRoadH * e);
        if (h < 1) return;
        mapUpdate();
        const int row = std::max(0, mapCurY);
        const float units = row * 150 + 180, rel = kMapY0 + viewScroll + mapLo() - units * kMapK;
        const float want = kRoadTop + kRoadH - kRoadFoot;
        scissorTop(0, kRoadTop, 400, h);
        drawMap(a, 0, want - rel);
        // the paper's ends fade into the black screen (z over the map's 0.94-0.95)
        const u32 b0 = C(0, 0, 0, (u8)(255 * blackA)), b1 = C(0, 0, 0, 0);
        C2D_DrawRectangle(-8, kRoadTop, 0.952f, 416, 14, b0, b0, b1, b1);
        C2D_DrawRectangle(-8, kRoadTop + h - 14, 0.952f, 416, 14, b1, b1, b0, b0);
        scissorOff();
    }
    void proceedEffect(float a, float rise) {
        int n = (int)rw.size(); char d[192];
        if (stubRoom != RoomType::None) std::snprintf(d, sizeof d, "This room is not ported yet");
        else if (n == 0 && c && c->smoked) d[0] = 0;              // openCombat(.., smoked): only the Proceed label
        else if (n == 0) std::snprintf(d, sizeof d, tr("Every reward claimed"));
        else std::snprintf(d, sizeof d, n == 1 ? tr("%d reward will be left behind") : tr("%d rewards will be left behind"), n);
        rewardLine(d, a, rise, nullptr, kProcLineY);
    }
    // what the top screen shows: the D-pad's focus (Proceed: -1), else the pressed plate, else the first reward
    int topItem() const {
        if (buttonsMode) return rwFocus < (int)rw.size() ? rwFocus : -1;
        return rwPress >= 0 ? rwPress : (rw.empty() ? -1 : 0);
    }
    // A relic's top screen (port): the relic in a slow gold light (soft glow, a ring of faint rays turning), bobbing
    // gently; under it one centred column: its name in GOLD, its tier (SingleViewRelicPopup's "Common Relic"), its
    // description (the effect only) in the tip fonts' cream. No controls row while a relic is in focus.
    static std::string relicTierName(RelicTier t) {
        const int i = t == RelicTier::Starter ? 6 : t == RelicTier::Common ? 1 : t == RelicTier::Uncommon ? 7 : t == RelicTier::Rare ? 3 : t == RelicTier::Shop ? 4 : t == RelicTier::Boss ? 0 : 5;
        return std::string(spr::kRelicPopupText[i]) + spr::kRelicPopupText[10];
    }
    void relicSpotlight(const RelicDef* r, float a, float rise, const std::string& link = {}) {   // link: a linked reward's line, for the tier's
        const float cx = 200, cy = 106 + rise + std::sin(procWavy * 0.9f) * 1.5f;
        additive(true);
        C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 200, 90, (u8)(255 * 0.30f * a)), 1);
        drawCentred(img(g_camp, spr::camp::smoke1), cx, cy, 0.905f, 0, &g, 1.5f, 1.5f);
        C2D_Image ray = img(g_treasure, spr::treasure::shine);
        for (int k = 0; k < 8; k++) {                               // faint rays, turning slowly
            float ang = procWavy * 0.12f + k * 3.14159265f / 4;
            C2D_ImageTint rt; C2D_PlainImageTint(&rt, C(255, 230, 150, (u8)(255 * 0.16f * a * (k % 2 ? 0.6f : 1.0f))), 1);
            float len = (k % 2 ? 0.45f : 0.62f) * (0.95f + 0.05f * std::sin(procWavy * 1.3f + k));
            C2D_DrawImageAtRotated(ray, cx + std::cos(ang) * 32, cy + std::sin(ang) * 32, 0.906f, ang + 1.5708f, &rt, 0.16f / 3, len / 3);
        }
        additive(false);
        const float k = 0.95f;
        C2D_ImageTint o; C2D_PlainImageTint(&o, C(0, 0, 0, (u8)(70 * a)), 1);
        C2D_DrawImageAtRotated(relicImgL(r), cx + 2, cy + 3, 0.909f, 0, &o, k, k);     // a soft drop shadow
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAtRotated(relicImgL(r), cx, cy, 0.91f, 0, &t, k, k);
        const spr::RelicText* rt = relicText(r);
        const char* nm = rt ? rt->name : r->id;
        ui::Font nf = textWidth(F_BIG, nm) <= 340 ? F_BIG : F_BOLD;
        drawText(nf, nm, 200, 148 + rise - inkMid(nf, 'H'), 0.92f, withAlpha(kGold, a), 1);
        if (!link.empty()) { auto ll = layoutRich(link.c_str(), F_SMALL, 380, kTipText); drawRuns(ll, F_SMALL, 200, std::floor(166 + rise - inkMid(F_SMALL, 'H') + 0.5f), ui::lineHeight(F_SMALL), 0.92f, a * 0.9f, 1, false); }
        else drawText(F_SMALL, relicTierName(r->tier).c_str(), 200, 166 + rise - inkMid(F_SMALL, 'H'), 0.92f, withAlpha(C(191, 184, 165), a * 0.9f), 1);
        if (!rt) return;
        std::string desc = relicDescription(r, rt->desc, rt->descCount, ".");
        std::vector<TextLine> tl; ui::Font f; float lh, y = 182 + rise;
        fitRich(tl, f, lh, desc.c_str(), 320, 238 - 182);
        drawRuns(tl, f, 200, y, lh, 0.92f, a * 0.95f, 1, false);
    }
    void rewardsTop() {
        stereo::Plane sp = stereo::over(0.9f);
        if (rwBare) return;                                        // the room's own scene stays
        C2D_DrawRectSolid(-8, 0, 0.9f, 416, 240, C(0, 0, 0, (u8)(255 * blackA)));
        if (viewPile) return;                                      // a view (the relic tray, the deck) has the screen
        if (rwMode == RW_LIST) {
            // what to show: the D-pad's focus (Proceed included), else the pressed plate, else the first reward
            int i = topItem();
            int key = i < 0 ? -1 : i * 4 + (int)rw[i].type;
            if (key != topKey) { topKey = key; topIn = 0; }
            topIn = std::min(1.0f, topIn + 1.0f / 60 * 5);
            float a = 1 - std::min(1.0f, rwAnim / 0.2f), e = ease::fade(topIn), ha = a * e, rise = std::floor((1 - e) * 8);
            if (a > 0) {
                if (i >= 0 && rw[i].type == RwItem::Relic && rw[i].relic) relicSpotlight(rw[i].relic, ha, rise, linkOf(i) >= 0 ? linkLine(rw[i]) : std::string());
                else if (i >= 0) {
                    char b[64]; rewardText(rw[i], b, sizeof b);
                    rewardHero(rewardIcon(rw[i]), b, kGold, ha, rise, rw[i].type == RwItem::Relic ? rw[i].relic : nullptr, rw[i].type == RwItem::Potion ? rw[i].pot : nullptr);
                    rewardEffect(rw[i], ha, rise);
                } else {
                    const char* lb = proceedLabel();
                    ui::Font nf = textWidth(F_BIG, lb) <= 340 ? F_BIG : F_BOLD;
                    drawText(nf, lb, 200, kProcNameY + rise - inkMid(nf, 'H'), 0.92f, withAlpha(kCream, ha), 1);
                    proceedEffect(ha, rise);
                    proceedRoad(a, e);
                }
            }
            if (!(i >= 0 && rw[i].type == RwItem::Relic)) rewardTopHints(a * 0.7f);   // a relic's view keeps the screen to itself
        } else if (rwMode == RW_CARDS) {
            int k = buttonsMode ? crFocus : crTouch;
            if (k >= 0 && k < (int)cr.size()) inspectBody(cr[k].c, 0.92f, 15);
            else drawText(F_BODY, tr("Tap a card to read it, tap again to take it."), 200, 112, 0.92f, C(191, 191, 191), 1);
        }
        // TopPanel stays above the black screen on the list (the card reward's full-size card reaches over it)
        // (a view open over the list draws the bar itself, under the relic popup: viewerTop)
        if (rwMode == RW_LIST && !viewPile) {
            barZ = 0.645f; drawTopPanel(); barZ = 0;          // a long row's last relics still under the ribbon
            drawBannerDyn(0.995f);   // port: the ribbon over the relic row (the game draws the top panel last, over it)
        }
    }
    void rewardsBottom() {
        // Proceed alone over a room that draws its own touch screen (the rest site): the room stays under it
        if (rwMode == RW_LIST && rwBare && roomUi && roomUi->covers()) { roomUi->drawBottom(); proceedButton(0.6f); if (viewPile) viewerBottom(); return; }   // the map / deck over it
        drawBackdrop();
        if (c && battleStarted && !panelsUp() && (panelHide < 0.99f || exhX < 358)) combatPanels();
        C2D_DrawRectSolid(0, 0, 0.37f, 320, 240, C(0, 0, 0, (u8)(255 * blackA)));
        iconRow();
        if (potRed > 0) for (int i = 0; i < potSlots(); i++) {   // TopPanel.flashRed: red over the slots, alpha timer / 2
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 0, 0, (u8)(255 * potRed / 2)), 1);
            C2D_DrawImageAt(img(g_sheet, spr::ui_potion_slot), potX(i), kIconY, 0.41f, &t, 1, 1);
        }
        if (rwMode == RW_LIST && rwBare) { proceedButton(0.6f); if (viewPile) viewerBottom(); return; }
        if (rwMode == RW_LIST) {
            // the sheet, faded in from black (uiColor = 1 - rewardAnimTimer / 0.2)
            float v = std::max(0.0f, std::min(1.0f, 1 - rwAnim / 0.2f));
            C2D_Image sh = img(g_sheet, spr::rw_sheet);
            C2D_ImageTint st; C2D_PlainImageTint(&st, C(0, 0, 0, (u8)(255 * v)), 1 - v);   // port: alpha too (no black screen behind it here)
            C2D_DrawImageAt(sh, 160 - sh.subtex->width / 2.0f, kSheetY, 0.5f, &st, 1, 1);
            C2D_Image pl = img(g_sheet, spr::rw_item);
            float pw = pl.subtex->width, ph = pl.subtex->height;
            for (int i = 0; i < (int)rw.size(); i++) {
                const RwItem& r = rw[i]; float y = itemY(i); bool hv = itemHovered(i), press = i == rwPress;
                float k = press ? 0.98f : 1.0f;
                C2D_ImageTint pt; C2D_PlainImageTint(&pt, C(0, 0, 0, (u8)(255 * (hv ? 1.0f : 0.8f) * v)), 1 - v);
                C2D_DrawImageAt(img(g_sheet, hv ? spr::rw_item_h : spr::rw_item_n), 160 - pw * k / 2, y - ph * k / 2, 0.51f, &pt, k, k);
                additive(true);
                if (r.flash > 0) {                                 // flash(): (0.6, 1, 1) at flashTimer * 1.5, 1.03 x 1.15
                    C2D_ImageTint ft; C2D_AlphaImageTint(&ft, std::min(1.0f, r.flash * 1.5f));
                    C2D_DrawImageAt(img(g_sheet, spr::rw_item_f), 160 - pw * 1.03f / 2, y - ph * 1.15f / 2, 0.515f, &ft, 1.03f, 1.15f);
                }
                if (!hv) {                                         // RewardGlowEffect: fade(duration / 1.1) / 12, y grows
                    C2D_ImageTint gt; C2D_AlphaImageTint(&gt, ease::fade(std::max(0.0f, r.glow) / 1.1f) / 12 * v);
                    float gs = r.glowScale + 0.05f;
                    C2D_DrawImageAt(pl, 160 - pw / 2, y - ph * gs / 2, 0.516f, &gt, 1, gs);
                }
                additive(false);
                int icon = r.type == RwItem::Potion ? (potionText(r.pot) ? potionText(r.pot)->sprS : -1) : r.type == RwItem::Cards ? (r.boss ? spr::rw_card_boss : spr::rw_card)
                         : r.type == RwItem::EmeraldKey ? spr::end_green_rw : r.type == RwItem::SapphireKey ? spr::end_blue_rw : spr::rw_gold;
                C2D_ImageTint it; C2D_PlainImageTint(&it, C(0, 0, 0, (u8)(255 * v)), 1 - v);
                if (r.type == RwItem::Relic) {                     // renderWithoutAmount: the outline at (0, 0, 0, 0.25), then the art
                    float ix = kPlateL + (232 - 172.8f) * kItemK, iy = y + 0.6f;
                    C2D_ImageTint ot; C2D_PlainImageTint(&ot, C(0, 0, 0, (u8)(64 * v)), 1);
                    C2D_DrawImageAtRotated(relicImg(r.relic, true), ix, iy, 0.519f, 0, &ot, 1, 1);
                    C2D_DrawImageAtRotated(relicImg(r.relic), ix, iy, 0.52f, 0, &it, 1, 1);
                } else if (icon >= 0) { C2D_Image im = img(g_sheet, icon); C2D_DrawImageAt(im, kPlateL + (232 - 172.8f) * kItemK - im.subtex->width / 2.0f, y + 0.6f - im.subtex->height / 2.0f, 0.52f, &it, 1, 1);
                    if (r.type == RwItem::Potion) potionSparkles(10 + i, r.pot, kPlateL + (232 - 172.8f) * kItemK, y + 0.6f, 0.521f, kItemK, v); }
                char b[64]; rewardText(r, b, sizeof b);
                u32 col = hv ? kGold : kCream;                     // GOLD_COLOR hovered, else CREAM
                const int lk = linkOf(i);
                if (lk >= 0 && itemHovered(lk)) col = kRed;         // the linked one: what taking the other would remove
                if (r.type == RwItem::SapphireKey && lk >= 0) {     // renderRelicLink: the chain over the pair's join
                    C2D_Image ch = img(g_sheet, spr::end_link); C2D_ImageTint ct; C2D_AlphaImageTint(&ct, v);
                    C2D_DrawImageAt(ch, 160 - ch.subtex->width / 2.0f, y - 52 * kItemK - ch.subtex->height / 2.0f, 0.535f, &ct, 1, 1);
                }
                col = (col & 0x00FFFFFF) | ((u32)(255 * v) << 24);
                drawPlateText(b, kPlateL + (232 - 126.7f) * kItemK, y - 5 * kItemK, col);
                reticleBox(160, y, 230 * kItemK * kPlateSX, 45 * kItemK, r.reticle * v, 0.53f);
            }
            // port: no GameTips line at the foot of the list (the original's TEXT[12] + tip); rewardTip() stays unused
            proceedButton(0.6f);
        } else if (rwMode == RW_CARDS) {
            drawBannerDyn(0.5f);
            // SkipCardButton (takeAll art), fading in (fadeLerpSnap); white label, an additive 30% copy while hovered
            C2D_Image sk = img(g_sheet, spr::rw_skip);
            C2D_ImageTint st; C2D_AlphaImageTint(&st, skipA);
            auto takeButton = [&](float bx, const char* label, bool press, int key) {   // the takeAll art, label and key prompt
                C2D_DrawImageAt(sk, bx - sk.subtex->width / 2.0f, kSkipY - sk.subtex->height / 2.0f, 0.5f, &st, 1, 1);
                if (press) { additive(true); C2D_ImageTint ht; C2D_PlainImageTint(&ht, C(255, 255, 255, (u8)(77 * skipA)), 0);
                    C2D_DrawImageAt(sk, bx - sk.subtex->width / 2.0f, kSkipY - sk.subtex->height / 2.0f, 0.501f, &ht, 1, 1); additive(false); }
                ui::Fit fit(F_BOLD, label, 67);
                drawTextInkCentred(F_BOLD, label, bx, kSkipY, 0.502f, C(255, 255, 255, (u8)(255 * skipA)));
                if (buttonsMode) {
                    C2D_ImageTint bt; C2D_AlphaImageTint(&bt, skipA);
                    C2D_DrawImageAt(img(g_sheet, key), bx - textWidth(F_BOLD, label) / 2 - 18, kSkipY - 7, 0.503f, &bt, 1, 1);
                }
            };
            if (draftLeft == 0) takeButton(skipX(), spr::kCardRewardText[0], skipPress, spr::btn_b);
            else { char b[16]; std::snprintf(b, sizeof b, "%d / 15", 16 - draftLeft); drawTextInkCentred(F_BOLD, b, 160, kSkipY, 0.502f, C(255, 246, 226, (u8)(255 * skipA))); }   // port: how far along
            if (bowl) takeButton(bowlX(), spr::kCardRewardText[2], bowlPress, spr::btn_y);
            const int n = (int)cr.size(); std::vector<int> order(n); for (int k = 0; k < n; k++) order[k] = k;
            for (int k = 0; k < n; k++) if (cr[k].hovered) std::swap(order[k], order[n - 1]);   // the hovered card on top
            for (int q = 0; q < n; q++) { const CrCard& cc = cr[order[q]]; float w = 96 * cc.s, h = w * 101 / 72;
                CardGrow grow(72, n > 3 ? 96 * 0.86f : 96); drawCardFace(cc.c, cc.x - w / 2, cc.y - h / 2, 0.52f + q * 0.01f, w); }
            if (buttonsMode && crFocus < n) { const CrCard& cc = cr[crFocus]; float w = 96 * cc.s, h = w * 101 / 72;
                reticleBox(cc.x, cc.y, w / 2 + 4, h / 2 + 4, 1, 0.56f); }
        }
        drawTrail();
        for (auto& g : ghosts) if (g.soul) soulCard(g, 0, 0, 0.58f);
        if (viewPile) viewerBottom();
    }
    // ProceedButton.render: shadow, the outline tinted (1, 0.9, 0.2, cos(wavy) / 5 + 0.6) on the reward screen, the
    // button, all breathing at 1.1 + cos(wavy) / 50; an additive 30% copy while hovered; the label LIGHT_YELLOW,
    // CREAM hovered, LIGHT_GRAY pressed; the proceed key's icon left of it with buttons.
    // The ribbon's flat body (the art's ink less the arrow head) is ~66 px: Kreon Bold 14, or 11 for the long labels.
    static constexpr float kProcLabelW = 64, kPlateTextW = 160 - (232 - 126.7f) * 0.3f - 8;   // to 8 px short of the plate's right end
    // A reward plate's label: Kreon 12, or Bold 11 for the long ones, or Bold 11 on two lines balanced at a space
    // (the 29 px plate holds two 11 px lines; "Add a card to your deck", "N Gold (Stolen Back)" need it).
    struct PlateText { ui::Font f; int n; char l[2][64]; };
    static PlateText plateText(const char* t, float w = kPlateTextW) {
        PlateText p{}; p.n = 1; std::snprintf(p.l[0], sizeof p.l[0], "%s", t);
        if (textWidth(F_BODY, t) <= w) { p.f = F_BODY; return p; }
        p.f = F_SMALL;
        if (textWidth(F_SMALL, t) <= w) return p;
        float best = 1e9f; int at = -1, len = (int)std::strlen(t);
        for (int i = 1; i < len; i++) if (t[i] == ' ') {
            char a[64], b[64]; std::snprintf(a, sizeof a, "%.*s", i, t); std::snprintf(b, sizeof b, "%s", t + i + 1);
            float m = std::max(textWidth(F_SMALL, a), textWidth(F_SMALL, b));
            if (m < best) { best = m; at = i; }
        }
        if (at < 0) return p;
        p.n = 2; std::snprintf(p.l[0], sizeof p.l[0], "%.*s", at, t); std::snprintf(p.l[1], sizeof p.l[1], "%s", t + at + 1);
        return p;
    }
    static float plateTextWidth(const PlateText& p) { float w = 0; for (int i = 0; i < p.n; i++) w = std::max(w, textWidth(p.f, p.l[i])); return w; }
    void drawPlateText(const char* t, float x, float mid, u32 col) {
        PlateText p = plateText(t);
        float lh = p.n == 1 ? 0 : std::floor(inkBottom(p.f, 'H') + 2.5f);       // cap height plus a 2 px gap
        if (p.n == 2) mid += 5 * kItemK;                                          // two lines: on the plate's middle
        for (int i = 0; i < p.n; i++)
            drawText(p.f, p.l[i], x, mid - lh / 2 + i * lh - inkMid(p.f, 'H'), 0.52f, col);
    }
    static ui::Font proceedFont(const char* lb) { return textWidth(F_BOLD, lb) <= kProcLabelW ? F_BOLD : F_SMALL; }
    void proceedButton(float z) {
        if (procX >= kProcHide - 1) return;
        float k = (1.1f + std::cos(procWavy) / 50) / 1.1f;
        C2D_Image sh = img(g_sheet, spr::rw_proceed_shadow), ol = img(g_sheet, spr::rw_proceed_outline), bt = img(g_sheet, spr::rw_proceed);
        float w = bt.subtex->width * k, h = bt.subtex->height * k, x = procX - w / 2, y = kProcY - h / 2;
        C2D_DrawImageAt(sh, x, y, z, nullptr, k, k);
        // the outline pulses yellow on the reward screen; elsewhere (a room's bare button) QUARTER_TRANSPARENT_BLACK
        C2D_ImageTint ot;
        if (rwBare) C2D_PlainImageTint(&ot, C(0, 0, 0, 64), 1);
        else C2D_PlainImageTint(&ot, C(255, 230, 51, (u8)(255 * std::max(0.0f, std::cos(procWavy) / 5 + 0.6f))), 1);
        C2D_DrawImageAt(ol, x, y, z + 0.001f, &ot, k, k);
        C2D_DrawImageAt(bt, x, y, z + 0.002f, nullptr, k, k);
        bool hv = procHovered();
        if (hv) { additive(true); C2D_ImageTint ht; C2D_PlainImageTint(&ht, C(255, 255, 255, 77), 0); C2D_DrawImageAt(bt, x, y, z + 0.003f, &ht, k, k); additive(false); }
        const char* lb = proceedLabel();
        u32 col = procPress ? C(191, 191, 191) : hv ? kCream : C(255, 237, 167);
        ui::Font f = proceedFont(lb);
        // the art's ink is 254 of its 512 px; the game's labels fill about 60% of it. A long one ("Skip
        // Merchant") is shrunk to that instead of running off the ribbon
        float fitW = w * 254 / 512 * 0.7f, ts = std::min(1.0f, fitW / std::max(1.0f, textWidth(f, lb)));
        const PlateText two = plateText(lb, fitW);
        if (ts < 0.85f && two.n == 2 && !lang::english()) {        // a translation's long label: two lines, each fitted
            for (int i = 0; i < 2; i++) { ui::Fit fit(F_SMALL, two.l[i], fitW + 6, 0.6f); drawTextInkCentred(F_SMALL, two.l[i], procX - 4 * k, kProcY + (i ? 6 : -5), z + 0.004f, col); }
            return;
        }
        drawTextInkCentred(f, lb, procX - 4 * k, kProcY, z + 0.004f, col, ts);   // on the ribbon's body, left of the arrow head
    }
#if defined(STS3DS_DEV) && defined(STS3DS_TEXTAUDIT)
    // Dev: measures every card (plain and upgraded) at each size a screen draws one, every relic's popup and the reward
    // screens' labels against their boxes; lists what had to squeeze, cut or spill, whole in sdmc:/textaudit_<language>.txt.
    std::vector<std::string> audit; int auditSteps[16] = {}, auditCards = 0, auditBad[3] = {};
    void runAudits() {                                 // each language's, to sdmc:/textaudit_<code>.txt
        static bool done = false; if (done) return;
        done = true; pace::dry = true; gspWaitForVBlank(); gspWaitForVBlank();
        for (int i = lang::kCount - 1; i >= 0; i--) { if (setLanguage(i)) runAudit(); }
        pace::dry = false;
    }
    void runAudit() {
        audit.clear(); auditCards = 0; for (int& n : auditSteps) n = 0; for (int& n : auditBad) n = 0;
        char b[160];
        for (int i = 0; i < kCardDefCount; i++) {
            const CardDef* d = &kCardDefs[i];
            for (int up = 0; up < 2; up++) {
                Card* k = c->makeCard(d, up == 1); auditCards++;
                for (float w : {66.0f, 72.0f, 84.0f, 96.0f, 110.0f, 112.0f, 116.0f, 120.0f, 124.0f, 150.0f}) {
                    CardFit f = fitCard(k, w);
                    auditSteps[f.step]++;
                    if (!f.tOk || !f.dOk) {
                        int si = w < 80 ? 0 : w < 120 ? 1 : 2; auditBad[si]++;
                        std::snprintf(b, sizeof b, "%s @%d: %s%s (%d lines, step %d; title %d/%d px)", f.title, (int)w, f.tOk ? "" : f.tCut ? "title cut " : "title squeezed ", f.dOk ? "" : f.cut ? "text cut" : "text spills", (int)f.lines.size(), f.step, (int)textWidth(f.tf, f.title), (int)(w * 0.84f));
                        if (si) audit.insert(audit.begin(), b); else audit.push_back(b);
                    }
                }
            }
        }
        for (int i = 0; i < kRelicDefCount; i++) {
            relicPopup(&kRelicDefs[i], 0, false, false);
            if (auditRelic.over > 0.5f || auditRelic.quoteOver > 0.5f) { std::snprintf(b, sizeof b, "Relic popup %s: text %+.0f px (%d lines), quote %+.0f px", kRelicDefs[i].id, auditRelic.over, auditRelic.lines, auditRelic.quoteOver); audit.insert(audit.begin(), b); }
        }
        auto misfit = [&](const char* what, const char* id) { std::snprintf(b, sizeof b, "%s: %s", what, id); audit.insert(audit.begin(), b); };
        std::vector<TextLine> tl; ui::Font ff; float flh; int shrunk = 0;
        auto box = [&](const char* what, const char* id, const char* text, float w, float h) {
            if (!fitRich(tl, ff, flh, text, w, h)) misfit(what, id);
            if (ff != F_BODY) shrunk++;
            for (auto& l : tl) if (l.w > w + 1) misfit("line too wide", id), misfit("  in", what); };
        for (int i = 0; i < kCardDefCount; i++) for (int up = 0; up < 2; up++) {
            Card* k = c->makeCard(&kCardDefs[i], up == 1);
            std::vector<const char*> t; for (auto* kw : cardKeywords(k)) { t.push_back(kw->desc); if (textWidth(tipHeadFont(kw->header, 132), kw->header) > 132) misfit("tip header", kw->header); }
            TipStack st = fitTips(t, 150.0f * 280 / 320, 210, 1);
            if (!st.ok && !fitTips(t, 78, 210, 2, 1).ok) misfit("card tips", kCardDefs[i].id);
            if (!fitTips(t, 82, 202, 2, 1).ok) misfit("shop card tips", kCardDefs[i].id);
            if (st.f != F_BODY) shrunk++;
        }
        for (int i = 0; i < kRelicDefCount; i++) if (const spr::RelicText* rt = relicText(&kRelicDefs[i])) {
            const std::string d = relicDescription(&kRelicDefs[i], rt->desc, rt->descCount, "."); const char* id = kRelicDefs[i].id;
            const int fl = (int)layoutRich(rt->flavor, flavorFont(), 340, kTipText).size();
            if (!fitRich(tl, ff, flh, d.c_str(), 300, 238 - kRwLineY - 2 - fl * ui::lineHeight(flavorFont()))) box("relic reward", id, d.c_str(), 300, 238 - kRwLineY);
            box("unlocked relic", id, d.c_str(), 120, 236 - 134);
            box("boss relic", id, d.c_str(), 320, 238 - 182);
            if (textWidth(F_BOLD, rt->name) * (lang::english() ? 1 : 0.7f) > 146) misfit("relic popup name", rt->name);
            if (textWidth(F_BOLD, rt->name) > 340) misfit("relic name", rt->name);
        }
        for (auto& pt : spr::kPotionText) for (int n : {5, 40}) {
            const std::string d = potionDescription(&pt, n);
            box("potion popup", pt.name, d.c_str(), 130, 236 - kPotPopY - 6 - 31);
            box("potion reward", pt.name, d.c_str(), 300, 238 - kRwLineY - 16);
            box("potion compendium", pt.name, d.c_str(), 300, 238 - 172);
            if (textWidth(F_SMALL, pt.name) > 132) misfit("potion tip header", pt.name);
        }
        for (auto& it : spr::kAchItems) if (ui::wrappedLines(F_BODY, it.desc, 300) * ui::lineHeight(F_BODY) > 70 || textWidth(F_SMALL, it.name) > 98) misfit("achievement", it.name);
        std::snprintf(b, sizeof b, "(boxes a size down: %d)", shrunk); audit.push_back(b);
        for (int i = 0; i < 6; i++) { const char* lb = spr::kRewardScreenText[i];
            PlateText two = plateText(lb, 58); if (textWidth(proceedFont(lb), lb) > kProcLabelW && (lang::english() || plateTextWidth(two) * 0.6f > 64)) { std::snprintf(b, sizeof b, "Proceed label too wide: %s (%d px)", lb, (int)textWidth(proceedFont(lb), lb)); audit.insert(audit.begin(), b); } }
        auto plate = [&](const char* t) { PlateText p = plateText(t);
            if (plateTextWidth(p) > kPlateTextW) { char m[160]; std::snprintf(m, sizeof m, "Reward plate too wide: %s (%d px)", t, (int)plateTextWidth(p)); audit.insert(audit.begin(), m); } };
        for (auto& pt : spr::kPotionText) plate(pt.name);
        std::snprintf(b, sizeof b, "135%s", spr::kRewardItemText[0]); plate(b);
        std::snprintf(b, sizeof b, "135%s", spr::kRewardItemText[1]); plate(b);
        plate(spr::kRewardItemText[2]);
        if (textWidth(F_BOLD, spr::kCardRewardText[0]) * (lang::english() ? 1 : 0.7f) > 67) audit.insert(audit.begin(), "Skip label too wide");
        for (int i : {9, 10, 11}) if (textWidth(F_BIG, spr::kRewardScreenText[i]) > 150) { std::snprintf(b, sizeof b, "Banner too wide: %s", spr::kRewardScreenText[i]); audit.push_back(b); }
        if (textWidth(F_BOLD, spr::kRewardItemText[4]) > 115) audit.push_back("Card reward banner too wide");
        if (FILE* o = std::fopen((std::string("sdmc:/textaudit_") + lang::kAll[lang::now].code + ".txt").c_str(), "w")) {
            std::fprintf(o, "%d faces, steps", auditCards * 9); for (int s : auditSteps) std::fprintf(o, " %d", s); std::fprintf(o, "\n");
            for (auto& s : audit) std::fprintf(o, "%s\n", s.c_str());
            std::fclose(o);
        }
    }
    void drawAudit(bool top) {
        C2D_DrawRectSolid(-8, 0, 0.96f, 416, 240, C(10, 10, 20));
        char b[96];
        if (top) { std::snprintf(b, sizeof b, "audit: %d faces, steps %d/%d/%d/%d; misfits @72 %d @96 %d @150 %d, labels %d", auditCards * 9, auditSteps[0], auditSteps[1], auditSteps[2], auditSteps[3],
                                 auditBad[0], auditBad[1], auditBad[2], (int)audit.size() - auditBad[0] - auditBad[1] - auditBad[2]);
                   drawText(F_TINY, b, 4, 4, 0.98f, C(120, 255, 120)); }
        if (!top) {   // the worst fits as drawn: the hand / reward rest size (72) above, the focused size (96) below
            static const char* k72[] = {"Perfected Strike", "Blood for Blood", "Fire Breathing", "Dropkick"};
            static const char* k96[] = {"Sword Boomerang", "Perfected Strike", "Clash"};
            auto def = [](const char* id) { return findCardDef(id); };
            for (int i = 0; i < 4; i++) if (const CardDef* d = def(k72[i])) drawCardFace(c->makeCard(d, i & 1), 8 + i * 78, 2, 0.98f, 72);
            for (int i = 0; i < 3; i++) if (const CardDef* d = def(k96[i])) drawCardFace(c->makeCard(d, i == 0), 6 + i * 104, 104, 0.98f, 96);
            return;
        }
        static int n = 0; const int page = n++ / 150 % 3;          // 2.5 s each: the list, the shop's size, the inspected card with the most tips
        if (page == 1) { static const char* k116[] = {"Headbutt", "Genetic Algorithm", "Blood for Blood"};
            for (int i = 0; i < 3; i++) if (const CardDef* d = findCardDef(k116[i])) drawCardFace(c->makeCard(d, i == 2), 12 + i * 128, 40, 0.98f, 116); return; }
        if (page == 2) { if (const CardDef* d = findCardDef("Rainbow")) inspectBody(c->makeCard(d, false), 0.965f); return; }
        int first = 0;
        for (int i = first; i < (int)audit.size() && i < first + 16; i++) drawText(F_TINY, audit[i].c_str(), 4, (top ? 18 : 4) + (i - first) * 13, 0.98f, kCream);
    }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_REWARDDEMO)
    int rdT = 0; bool rdHurt = false;
    // Dev: every monster at 1 HP on turn 1 (autoplay then wins), then on the reward screen: focus moves, gold is
    // claimed, the card reward opens, each card is focused (one with View Upgrade), the middle one is taken, Proceed,
    // and on the map the middle room it can go to is picked.
    void rewardDemo() {
        if (!rdHurt && c->turn == 1 && ready() && c->outcome() == Combat::Outcome::Ongoing) { for (auto& m : c->monsters) m->currentHealth = 1; rdHurt = true; }
        if (rwMode == RW_NONE) { rdT = 0; return; }
        int t = ++rdT; buttonsMode = true;
        if (t == 80) rwFocus = 1;
        if (t == 140) rwFocus = 0;
        if (t == 200 && !rw.empty() && rw[0].type != RwItem::Cards) { rw[0].flash = 0.5f; claim(0); }
        if (t == 280) for (int i = 0; i < (int)rw.size(); i++) if (rw[i].type == RwItem::Cards) { rwFocus = i; break; }
        if (t == 330 && rwFocus < (int)rw.size()) { rw[rwFocus].flash = 0.5f; claim(rwFocus); }
        if (t == 420) crFocus = 1;
        if (t == 480) viewUpgrade = true;
        if (t == 540) { viewUpgrade = false; crFocus = 2; }
        if (t == 610 && rwMode == RW_CARDS) takeCard(1);
        if (t == 700) rwFocus = (int)rw.size();
        if (t == 820) { rdHurt = false; proceed(); }     // the map opens over the rewards
#ifdef STS3DS_WALK
        if (t == 940 && viewPile == 4) { auto v = mapPickable(); if (!v.empty()) { auto p = v[walkChoice((int)v.size())]; mapPick(p.first, p.second); } }
#else
        if (t == 940 && viewPile == 4) { auto v = mapPickable(); if (!v.empty()) mapPick(v[v.size() / 2].first, v[v.size() / 2].second); }
#endif
    }
#endif
#if defined(STS3DS_DEVFILE)
    // Dev (`soak=1`): hours of play in minutes. Every encounter of the game in turn, won by autoplay, its cards looked at, then
    // a room or the deck, each character in turn; sdmc:/soak.txt: a line a fight, with the memory left and the longest step.
    int soakN = 0, soakT = 0, soakTurn = 0; double soakMs = 0; u64 soakWas = 0;
    void soakStep() {
        static bool armed = false;
        if (!armed) { armed = true; std::set_new_handler([] {       // out of heap: who asked, and what there was
            std::set_new_handler(nullptr);
            static const char* m = "sdmc:/oom.txt"; if (FILE* f = std::fopen(m, "a")) { const auto i = mallinfo(); std::fprintf(f, "out of memory: used %u free %u arena %u, biggest piece", (unsigned)i.uordblks, (unsigned)i.fordblks, (unsigned)i.arena);
                size_t lo = 0, hi = 4 << 20; while (hi - lo > 1024) { const size_t k = (lo + hi) / 2; if (void* q = std::malloc(k)) { std::free(q); lo = k; } else hi = k; }
                std::fprintf(f, " %u\n", (unsigned)lo); std::fclose(f); } }); }
        const u64 now = svcGetSystemTick(); const double ms = soakWas ? (now - soakWas) / 268111.856 : 0; soakWas = now;
        soakMs = std::max(soakMs, ms);
        static const char* const kF[] = {"Cultist", "Jaw Worm", "2 Louse", "3 Louse", "Small Slimes", "Blue Slaver", "Red Slaver", "Looter", "Large Slime", "2 Fungi Beasts", "Gremlin Gang", "Lots of Slimes", "Exordium Thugs", "Exordium Wildlife",
            "Gremlin Nob", "Lagavulin", "3 Sentries", "Slime Boss", "The Guardian", "Hexaghost", "Spheric Guardian", "Chosen", "Shell Parasite", "3 Byrds", "4 Byrds", "2 Thieves", "Chosen and Byrds", "Sentry and Sphere", "Cultist and Chosen", "3 Cultists",
            "Snake Plant", "Snecko", "Centurion and Healer", "Shelled Parasite and Fungi", "Gremlin Leader", "Slavers", "Book of Stabbing", "Champ", "Automaton", "Collector", "Masked Bandits", "3 Darklings", "Orb Walker", "2 Orb Walkers", "Spire Growth",
            "Transient", "Maw", "Writhing Mass", "Giant Head", "Time Eater", "Donu and Deca", "Awakened One", "Shield and Spear", "The Heart", "Nemesis", "Reptomancer", "Jaw Worm Horde", "Sphere and 2 Shapes", "3 Shapes", "4 Shapes"};
        constexpr int kN = sizeof kF / sizeof *kF;
        auto log = [&](const char* what) {
            if (FILE* f = std::fopen("sdmc:/soak.txt", "a")) {
                std::fprintf(f, "%4d %5.1f min lin %6u K heap %6u K of %6u worst %6.1f ms | %s\n", soakN, now / 268111856.0 / 60, (unsigned)(linearSpaceFree() >> 10), (unsigned)(mallinfo().uordblks >> 10), (unsigned)(mallinfo().arena >> 10), soakMs, what);
                std::fclose(f); }
            soakMs = 0; soakWas = svcGetSystemTick(); };
        c->player.currentHealth = c->player.maxHealth;
        if (!roomless && c->outcome() == Combat::Outcome::Ongoing) {
            if (c->turn != soakTurn) { soakTurn = c->turn; if (c->turn >= 3) for (auto& m : c->monsters) m->currentHealth = std::min(m->currentHealth, 1); }
            if (++soakT < 60 * 90) return;                  // a fight that will not end: on to the next
        } else if (!roomless && rwMode == RW_NONE && viewPile == 0 && ++soakT < 60 * 120) return;
        static int t = 0; t++;
        if (rwMode == RW_LIST && t == 60) { for (int i = 0; i < (int)rw.size(); i++) if (rw[i].type == RwItem::Cards) { claim(i); break; } }
        if (rwMode == RW_CARDS && t == 150) takeCard(soakN % 3);
        if (t == 200) openView(soakN % 5 == 4 ? 4 : 1);
        if (t == 280) { viewPile = 0; saveRun(SAVE_POST_COMBAT); }
        if (t == 300 && soakN % 4 == 3) {
            rwMode = RW_NONE; static const RoomType kR[] = {RoomType::Shop, RoomType::Rest, RoomType::Treasure, RoomType::Event};
            curRoom = kR[soakN / 4 % 4]; if (curRoom == RoomType::Event) curRoom = RoomType::Shop;
            beginRoomless(curRoom); roomUi = makeRoom(*this, curRoom); roomUi->enter(); }
        if (t < (soakN % 4 == 3 ? 480 : 310)) return;
        log(encounter); t = soakT = soakTurn = 0;
        rwMode = RW_NONE; viewPile = 0; rw.clear(); cr.clear();
        while (run.deck.size() > 25) run.deck.pop_back();
        const int lap = soakN / kN; soakN++;
        if (soakN % kN == 0) { run.cls = (PlayerClass)((lap + 1) % kClassCount); charstat::cur = run.cls; loadCharSheet(run.cls); buildCardPools(run.pools, chr().color); }
        run.act = soakN % kN < 20 ? 1 : soakN % kN < 41 ? 2 : 3;
        startFight(kF[soakN % kN], RoomKind::Monster);
    }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_WALK)
    // Dev (`make walk=1`): a run from boot with no keys. The intro scrolls, the middle first-floor room is picked, each
    // fight is won (rewardDemo), rest sites Rest, the placeholder rooms Proceed, and on until the map has nothing to
    // pick. Picks alternate left / middle / right of what's offered so the walk sees more room kinds.
    int walkT = 0, walkN = 0;
    void walkDemo() {
        if (viewPile == 4 && rwMode == RW_NONE && scrollWait <= 0 && pickX < 0) {   // mapPickable: only once the room is done
            if (++walkT % 60 == 0) { auto v = mapPickable(); if (!v.empty()) { auto p = v[v.size() / 2]; mapPick(p.first, p.second); } }
        } else if (curRoom == RoomType::Shop && viewPile == 0 && procShow && rwBare) {   // the walk skips the Merchant
            if (++walkT == 120) proceed();
        } else walkT = 0;
    }
    int walkChoice(int n) { return n <= 0 ? 0 : (walkN++ % 3 == 0 ? 0 : walkN % 3 == 1 ? n / 2 : n - 1) % n; }
#endif
    // The effects (the original's effectList / topLevelEffects, the creatures' animations, banners, numbers, souls):
    // they keep running under a tutorial popup, which holds only the game's logic and input (AbstractDungeon.update
    // under the FTUE screen still updates its effects).
    void tickEffects() {
        for (size_t i = 0; i < healLines.size();) {
            HealLine& h = healLines[i];
            if (h.stagger > 0) { h.stagger -= 1.0f / 60; i++; continue; }
            h.y -= h.vy;
            if ((h.life -= 1.0f / 60) < 0) { h = healLines.back(); healLines.pop_back(); } else i++;
        }
        tickSums(1.0f / 60);
        for (int i = 0; i < g_popN;) {
            Popup& p = g_pop[i]; p.x += p.vx; p.y += p.vy; p.vy += p.g;
            if (--p.life <= 0) { for (int j = i + 1; j < g_popN; j++) g_pop[j - 1] = g_pop[j]; g_popN--; } else i++;
        }
        for (size_t i = 0; i < fx.size();) { if (++fx[i].frame >= fx[i].dur) fx.erase(fx.begin() + i); else i++; }
        for (auto& p : anims) { auto& v = p.second.iconFlash;
            for (size_t i = 0; i < v.size();) { if (++v[i].second >= 120) v.erase(v.begin() + i); else i++; } }
        for (size_t i = 0; i < bubbles.size();) {
            Bubble& b = bubbles[i]; const float dt = 1.0f / 60;
            b.life -= dt;
            if (b.life < 0.3f) b.dying = true;
            for (auto& cl : b.clouds) {
                if (b.life < 0.3f) cl.killed = true;
                cl.fx += cl.vx * dt; cl.fy += cl.vy * dt;                          // FloatyEffect
                if (cl.fy > 0.95f * cl.amp) cl.vy = -frand(cl.minV, cl.maxV); else if (cl.fy < -0.95f * cl.amp) cl.vy = frand(cl.minV, cl.maxV);
                if (cl.fx > 0.95f * cl.amp) cl.vx = -frand(cl.minV, cl.maxV); else if (cl.fx < -0.95f * cl.amp) cl.vx = frand(cl.minV, cl.maxV);
                if (cl.timer > 0) {                                                   // swingIn from 0 to the target
                    cl.timer = std::max(0.0f, cl.timer - dt);
                    float u = cl.timer / cl.time, sw = u * u * (3 * u - 2);
                    cl.scale = cl.target + (0 - cl.target) * sw;
                }
                if (cl.killed) cl.a += (0 - cl.a) * std::min(1.0f, dt * cl.killSpeed);
            }
            if (b.text) { b.text->dur = b.life; tickWords(*b.text, dt, b.dying); }
            if (b.life < 0) bubbles.erase(bubbles.begin() + i); else i++;
        }
        tickSpeech();
        tickBanner();
        blink++;
        for (auto& p : anims) if (p.first != &c->player) tickIntentVfx(static_cast<const Monster*>(p.first), p.second);
        tickSpikes();
        tickStance(1.0f / 60);
        tickCardVfx();
        for (auto& p : anims) { Anim& a = p.second; updateMotion(p.first, a); if (a.shake > 0) a.shake--;
            if (a.doll) dollTick(p.first, a);
            else if (a.deathT > 0) { a.deathT -= 1.0f / 60; if (a.deathT < 1.8f) a.deathA += (0 - a.deathA) * (3.0f / 60); }
            if (a.escT >= 0 && a.escT < 3) a.escT += 1.0f / 60;
            if (a.st) a.st->update(1.0f / 60.0f);
            if (a.eyeSt) a.eyeSt->update(1.0f / 60.0f); }
        syncBelt();                                                     // Potion Belt can add slots mid-run
        if (c && playerEscapeT >= 0 && c->player.isEscaping) {          // updateEscapeAnimation: 2.5 s, then endBattle
            playerEscapeT += 1.0f / 60;
            if (playerEscapeT >= 2.5f) c->player.isEscaping = false;
        }
        tickMvfx(); tickGhost(); tickOrbs(); tickShown(); tickClanks(); tickSmallFx();
    }
    // CardCrawlGame.stopClock: set as The Beyond's last boss dies, unless the run holds the three keys (onFinalBossVictoryLogic),
    // and as the Heart does
    bool clockStopped() const {
        if (run.act < 3 || run.endless || (run.act == 3 && run.doorReady()) || (!atBoss && !actDone)) return false;
        return roomless || c->outcome() == Combat::Outcome::Victory;
    }
    void tick() {
        PROF("tick");
        updateScene(); tickEnding();
        updatePileGlow();
        if (roomUi) roomUi->tick();
        if (run.active && !c->player.isDead && !clockStopped()) run.playtime += 1.0f / 60 / (1 + pace::extra);   // AbstractDungeon.update, until stopClock
        victoryRelics();
        potionReward();
        serveRelicRewards();
#if defined(STS3DS_DEV) && defined(STS3DS_GRIDDEMO)
        {   // dev: Smith's grid select (getUpgradableCards, 1, "Select a Card to Upgrade"), a pick, then Confirm
            static int f = 0; f++;
            if (f == 300) {
                GridSel g; g.tip = "Select a Card to Upgrade"; g.forUpgrade = true;
                for (int i = 0; i < (int)c->masterDeck.size(); i++) if (canPreviewUpgrade(c->masterDeck[i])) g.offer.push_back(i);
                g.done = [this](const std::vector<int>& p) { for (int d : p) { c->masterDeck[d]->upgrade(); run.deck[d].upgraded++; } };
                openGridSelect(g);
            }
            if (f == 480) viewSel = 9;
            if (f == 660) { viewSel = -1; gridPick(9); }
            if (f == 780) gridPick(2);                           // a tap on another card in the confirm view: the pick moves
            if (f == 900) gridConfirm();
            if (f == 960) openView(1);
        }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO == 9
        {   // dev: `relicdemo=9 autoplay=1` the relic tray over the reward list: opened, a relic read, closed
            static int f = 0; if (rwMode == RW_LIST) f++;
            if (f == 90) { openView(6); relicSel = -1; } else if (f == 200) relicSel = 2; else if (f == 380) relicSel = -1; else if (f == 460) viewPile = 0;
        }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO < 5
        {   // dev: the tips of Anchor (ported) and the sixth relic, then the second page
            static int f = 0; f++;
            if (f == 480) { openView(6); relicSel = -1; } else if (f == 660) relicSel = trayAt(83, 56); else if (f == 760) relicSel = 2; else if (f == 840) relicSel = trayAt(32 + 3 * 51, 56 + 54); else if (f == 1020) viewPile = 0;
        }
#endif
        tickRewards();
#if defined(STS3DS_DEV) && defined(STS3DS_REWARDDEMO)
        if (!st.on) rewardDemo();
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_SETTINGSDEMO)
        { static bool done = false; if (!done && rwMode == RW_LIST && !st.on) { done = true; openSettings(); } }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_WALK)
        walkDemo();
#endif
        if (viewPile) viewT = std::min(1.0f, viewT + 1.0f / 60);
        selT = viewPile && viewSel >= 0 ? std::min(1.0f, selT + 1.0f / 60 / 0.25f) : 0;
        if (viewPile == 5 && gsel.confirmUp) { confT += 1.0f / 60; arrowT += 2.0f / 60; }
        if (viewPile == 5 && gsel.autoClose > 0 && --gsel.autoClose == 0) { gsel.confirmUp = true; gridConfirm(); }
        growTo(viewGrow, viewSel);
        for (float& r : viewRise) r = r < 0.32f ? 0 : ease::follow(r, 0, 6.0f / 60);   // cardLerpSnap: 6/s, snapping at 1 px
        if (viewPile == 6) {
            if (relicSel != popShown) {
                if (relicSel >= 0) { popDir = popShown >= 0 ? (relicSel > popShown ? 1 : -1) : 0; popT = 0; popDef = relicSel < (int)run.relics.size() ? run.relics[relicSel].def : nullptr; }
                else popOut = 1;
                popShown = relicSel;
            }
            popT = std::min(1.0f, popT + 1.0f / 60 / 0.25f);       // the original's fade: 0.25 s
            popOut = std::max(0.0f, popOut - 1.0f / 60 / 0.18f);
            for (size_t i = 0; i < trayK.size(); i++) {
                float tk = (int)i == relicSel ? 0.92f : 0.75f;
                trayK[i] = std::fabs(trayK[i] - tk) < 0.003f ? tk : ease::follow(trayK[i], tk, 7.5f / 60);
            }
        }
        mapTravelTick();
#if defined(STS3DS_DEV) && defined(STS3DS_POTIONDEMO)
        potionDemo();
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_INSPECTDEMO)
        inspectDemo();
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_VFXTEST)
        {   // dev: `vfxtest=1` the Collector's curse, `vfxtest=2` Hyper Beam, from the first monster every 2 s;
            // `vfxtest=3` Cleave from the player every 0.25 s
            static int f = 0;
            if (STS3DS_VFXTEST == 3) { if (c && c->inCombat && ++f % 15 == 1) startVfx(&c->player, Vfx::Cleave); }
            else if (c && c->inCombat && !c->monsters.empty() && ++f % 120 == 1)
                startVfx(c->monsters[0].get(), STS3DS_VFXTEST == 1 ? Vfx::CollectorCurse : Vfx::LaserBeam);
        }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_ENDTURN)
        {   // dev: `endturn=1` ends every player turn unplayed after 1 s (captures of the enemy turn's touch screen)
            static int wait = 60;
            if (dev::end && c && ready() && c->outcome() == Combat::Outcome::Ongoing && !c->turnHasEnded && !enemyPhase && --wait <= 0) { wait = 60; endTurn(); }
        }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_AUTOPLAY)
        if (dev::play) autoplay();
#if defined(STS3DS_DEVFILE)
        if (dev::soak && run.active) soakStep();
#endif
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_VFXDEMO)
        {   // dev: `vfxdemo=1` (Makefile)
            struct D { Vfx v; int extra; bool self; };
            static const D kD[] = {{Vfx::LightBulb, 0, true}, {Vfx::FlickCoin, 0, false}, {Vfx::PressurePoint, 0, false}, {Vfx::ThirdEye, 0, true},
                {Vfx::Miracle, 2, true}, {Vfx::Devotion, 0, true}, {Vfx::Fasting, 0, true}, {Vfx::GiantEye, 0, true}, {Vfx::WeightyImpactGold, 0, false},
                {Vfx::GiantText, 0, false}, {Vfx::Sanctity, 0, true}, {Vfx::Wallop, 12, false}, {Vfx::ExpungeSlash, 0, false}, {Vfx::OmegaFlash, 0, false},
                {Vfx::Whirlwind, 1, true}, {Vfx::ViolentAttack, 1, false}, {Vfx::RainingGold, 50, true}, {Vfx::BorderLong, 0xB22222, true}};
            constexpr int n = sizeof kD / sizeof *kD;
            static int f = 0;
            if (ready() || f) f++;
            if (f && f % 90 == 0 && f / 90 <= n && !living().empty()) {
                const D& d = kD[f / 90 - 1]; vfxExtra = d.extra; startVfx(d.self ? (const Creature*)&c->player : living()[0], d.v);
            }
            if (f == 90 * (n + 2)) {
                c->addToBottom(changeStanceAction(Stance::Wrath)); c->addToBottom(applyPowerAction(*c, &c->player, &c->player, makeMantra(*c, &c->player, 3), 3)); idle = false; }
            if (f == 90 * (n + 4)) enemyInspect = (int)living().size();
        }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_AIMDEMO)
        aimDemo();
#endif
        updateAim();
        moveHand(); mintyTick();
        if (msgLife > 0) msgLife--;
        playedT++;
        if (playedHeld && playedT > 30 && ready()) {   // out of limbo with no event for it (left the combat some other way)
            bool inLimbo = false; for (Card* k : c->limbo) inLimbo |= k == playedCard;
            if (!inLimbo) playedHeld = false;
        }
        if (playedBurn >= 0 && (playedBurn -= 1.0f / 60) < 0) playedBurn = -1;
        tickBurn();
        tickEffects();
        ftRelicTipWhenLanded();
#if defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO == 6
        {   static int f = 0;                     // dev: `relicdemo=6` Tiny House 2 s in, Calling Bell after its Proceed
            ++f;
            if (f == 120) obtainRelic(findRelicDef("Tiny House"));
            if (f == 420 && relicRw) proceed();
            if (f == 480) obtainRelic(findRelicDef("Calling Bell"));
            if (f == 720 && relicRw) proceed(); }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_RELICDEMO) && STS3DS_RELICDEMO == 5
        {   static int f = 0;                     // dev: `relicdemo=5` Astrolabe obtained 2 s in, then three picks
            ++f;
            if (f == 120) obtainRelic(findRelicDef("Astrolabe"));
            if (viewPile == 5 && (f == 240 || f == 270 || f == 300)) gridPick((f - 240) / 30 * 2);
            if (f == 420 && viewPile == 5) gridConfirm(); }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_FTUEDEMO) && STS3DS_FTUEDEMO == 4
        {   static int f = 0;                     // dev: the first room picked 1 s after boot
            if (++f == 60 && viewPile == 4) { auto v = mapPickable(); if (!v.empty()) mapPick(v[0].first, v[0].second); } }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_FTUEDEMO)
        ftDemoTips();
#endif
    }
#include "ui/ftue.inl"
#include "ui/modes.inl"
#include "ui/showcase.inl"
#include "ui/death.inl"
#include "ui/ending.inl"
#include "ui/unlock.inl"
#include "ui/runsave.inl"
#include "ui/settings.inl"
#include "ui/inputset.inl"
#include "ui/mapink.inl"
#include "ui/cardfx.inl"
#include "ui/smallfx.inl"
#include "ui/minty.inl"
#include "ui/ragdoll.inl"
};

// ---- the rooms (src/ui/rooms/*.inl: one struct each, sharing this file's helpers)
#include "ui/rooms/room_stub.inl"
#include "ui/rooms/room_rest.inl"
#include "ui/rooms/room_shop.inl"
#include "ui/rooms/room_treasure.inl"                                   // after the shop: the boss chest's tips use its tipBox
#include "ui/rooms/room_actend.inl"
#include "ui/rooms/room_event.inl"
#include "ui/home.inl"
const char* encounterNameOf(const std::string& key) { return HomeUi::encounterName(key); }
#include "ui/devmenu.inl"

std::unique_ptr<RoomUi> makeNeowRoom(Screen& s, bool done) { auto r = std::make_unique<EventRoomUi>(s, "Neow"); r->neowDone = done; return r; }
std::unique_ptr<RoomUi> makeResumedEvent(Screen& s, const char* key) { auto r = std::make_unique<EventRoomUi>(s, key); r->resumed = true; return r; }
std::unique_ptr<RoomUi> makeBossChest(Screen& s) { return std::make_unique<TreasureRoomUi>(s, true); }
std::unique_ptr<RoomUi> makeActEnd(Screen& s) { return std::make_unique<ActEndUi>(s); }
std::unique_ptr<RoomUi> makeSpireHeart(Screen& s) { return std::make_unique<EventRoomUi>(s, "Spire Heart"); }
std::unique_ptr<RoomUi> makeRoom(Screen& s, RoomType t) {
    switch (t) {
    case RoomType::Rest: return std::make_unique<RestRoomUi>(s);
    case RoomType::Treasure: return std::make_unique<TreasureRoomUi>(s);
    case RoomType::Shop: return std::make_unique<ShopRoomUi>(s);
    case RoomType::Event: return std::make_unique<EventRoomUi>(s);
    default: return std::make_unique<StubRoom>(s, t);
    }
}
// The class's own sheet, swapped in when a run of another class starts or continues (only one is ever resident).
// A class with no sheet yet (not ported) keeps the one loaded.
void loadCharSheet(PlayerClass c) {
    if (g_charLoaded == (int)c && g_char) return;
    std::string id = characterDef(c).id; for (char& ch : id) ch = (char)std::tolower((unsigned char)ch);
    C2D_SpriteSheet sh = C2D_SpriteSheetLoad(("romfs:/gfx/char_" + id + ".t3x").c_str());
    if (!sh) return;
    if (g_char) { C3D_FrameSync(); C2D_SpriteSheetFree(g_char); }
    g_char = sh; g_charLoaded = (int)c;
}

// The achievement notice (Steam's, on the PC): a panel in the top screen's bottom-right corner, clear of the banners, the
// top bar and the relics, with the unlocked art, a heading, the name and its line (as wide as they need, the line on two
// at most). It slides up, stays 4 s and goes back down. One at a time.
void achToastDraw() {
    if (ach::toasts.empty() || !g_ach) return;
    auto& t = ach::toasts.front();
    t.second += 1.0f / 60;
    const float T = t.second, kHold = 4.6f;
    if (T > kHold) { ach::toasts.erase(ach::toasts.begin()); return; }
    const auto& it = spr::kAchItems[t.first];
    const float k = T < 0.35f ? ease::pow3Out(T / 0.35f) : T > kHold - 0.35f ? 1 - ease::pow3In((T - kHold + 0.35f) / 0.35f) : 1;
    const char* const head = tr("Achievement Unlocked");
    // as wide as its words: the line whole up to 176, else on two lines
    const float dw = ui::textWidth(F_DESC, it.desc), nw = std::max(ui::textWidth(F_BOLD, it.name), ui::textWidth(F_DESC, head));
    float bodyW = std::min(176.0f, std::max(nw, dw) + 2);
    if (dw > bodyW) bodyW = std::max(nw + 2, std::max(140.0f, std::min(176.0f, dw * 0.6f)));
    int lines = ui::wrappedLines(F_DESC, it.desc, bodyW);
    if (lines > 2) { bodyW = 230; lines = ui::wrappedLines(F_DESC, it.desc, bodyW); }
    const float kPad = 6, kIcon = 40, lh = ui::lineHeight(F_DESC);
    const float w = std::floor(kPad + kIcon + 8 + bodyW + 8), h = std::floor(std::max(kIcon + kPad * 2, 6 + 12 + 17 + lines * lh + 6));
    const float x = 400 - w - 6, y = std::floor(240 + 2 - (h + 8) * k + 0.5f), z = 0.9985f, tx = x + kPad + kIcon + 8;
    C2D_DrawRectSolid(x + 2, y + 2, z, w, h, C(0, 0, 0, 90));                         // its shadow
    C2D_DrawRectSolid(x, y, z, w, h, C(196, 160, 74));                                // a gold edge
    C2D_DrawRectangle(x + 1, y + 1, z, w - 2, h - 2, C(48, 66, 78), C(48, 66, 78), C(26, 37, 46), C(26, 37, 46));
    if (T > 0.35f && T < 1.0f) {                                                       // a light passing over it once in place
        const float u = (T - 0.35f) / 0.65f, sx = x + 1 + (w - 2 - 24) * u;
        C2D_DrawRectangle(sx, y + 1, z + 0.0001f, 24, h - 2, C(255, 240, 200, 0), C(255, 240, 200, (u8)(70 * (1 - u))), C(255, 240, 200, 0), C(255, 240, 200, (u8)(70 * (1 - u))));
    }
    C2D_DrawImageAtRotated(img(g_ach, t.first * 2 + 1), x + kPad + kIcon / 2, y + h / 2, z + 0.0002f, 0, nullptr, kIcon / 64, kIcon / 64);
    drawText(F_DESC, head, tx, y + 5, z + 0.0003f, C(150, 196, 214), 0, false);
    drawText(F_BOLD, it.name, tx, y + 17, z + 0.0003f, kGold, 0, true);
    drawWrapped(F_DESC, it.desc, tx, y + 34, bodyW, z + 0.0003f, C(255, 248, 223), 0, false);
}
} // namespace

// SplashScreen: the MegaCrit logo drops in (elastic, 1.2 s), its ground goes from black to blue and the logo to cream (3 s), a
// wait (1.5 s) and out (1 s). A press goes to the fade out. The touch screen shares the ground's colour.
void splash(C3D_RenderTarget* top, C3D_RenderTarget* bot) {
    enum { Bounce, Fade, Wait, Out } ph = Bounce;
    float t = 1.2f, a = 0, bgA = 1, y = 0, f = 0; bool rung = false;
    auto elasticIn = [](float v) { return v >= 0.99f ? 1.0f : std::pow(2.0f, 10 * (v - 1)) * std::sin(v * 6 * 3.14159265f); };
    while (aptMainLoop()) {
        hidScanInput();
        if (ph != Out && (hidKeysDown() & (KEY_A | KEY_B | KEY_X | KEY_Y | KEY_START | KEY_TOUCH))) { ph = Out; t = 1; }
        t -= 1.0f / 60; const float u = std::max(0.0f, t);
        if (ph == Bounce) {
            a = 1 - ease::fade(u / 1.2f); y = 200 * elasticIn(u / 1.2f);                   // game px under the middle
            if (t < 0.96f && !rung) { rung = true; sfx::play("SPLASH"); }
            if (t < 0) { ph = Fade; t = 3; }
        } else if (ph == Fade) { f = 1 - ease::fade(u / 3); if (t < 0) { ph = Wait; t = 1.5f; } }
        else if (ph == Wait) { if (t < 0) { ph = Out; t = 1; } }
        else { bgA = std::min(bgA, ease::fade(u)); a = std::min(a, ease::fade(u)); if (t < 0) break; }
        sfx::update();
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW); ui::textFrame();
        const u32 bg = C((u8)(7 * f * bgA), (u8)(66 * f * bgA), (u8)(84 * f * bgA));
        C2D_TargetClear(top, bg); C2D_SceneBegin(top); cutClear();
        C2D_Image im = img(g_title, spr::title::splash);
        C2D_ImageTint sh, lt; C2D_PlainImageTint(&sh, C(0, 0, 0, (u8)(255 * a / 5)), 1); C2D_PlainImageTint(&lt, C(255, 255, (u8)(255 - 36 * f), (u8)(255 * a)), 1);
        const float cy = 120 + y * 240 / 1080;
        drawCentred(im, 200 + 4, cy + 4, 0.1f, 0, &sh, 1, 1);
        C2D_Flush(); C2D_SetTintMode(C2D_TintMult); drawCentred(im, 200, cy, 0.2f, 0, &lt, 1, 1); C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
        C2D_TargetClear(bot, bg); C2D_SceneBegin(bot);
        C3D_FrameEnd(0);
    }
}
int run() {
    gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 4); C2D_Init(C2D_DEFAULT_MAX_OBJECTS * 4); C2D_Prepare(); romfsInit(); sfx::init(); music::init();
    // (4x citro2d's default batch: bitmap text costs two quads a glyph)
    C3D_RenderTarget* top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT); C3D_RenderTarget* bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    stereo::init();
    g_sheet = C2D_SpriteSheetLoad("romfs:/gfx/sprites.t3x"); g_scene = C2D_SpriteSheetLoad("romfs:/gfx/scene.t3x"); g_map = C2D_SpriteSheetLoad("romfs:/gfx/map.t3x");
    g_relics = C2D_SpriteSheetLoad("romfs:/gfx/relics.t3x"); g_relicsL = C2D_SpriteSheetLoad("romfs:/gfx/relics_l.t3x");
    g_camp = C2D_SpriteSheetLoad("romfs:/gfx/camp.t3x"); g_ghost = C2D_SpriteSheetLoad("romfs:/gfx/ghost.t3x"); sheetFilter(g_ghost, true, false); g_orbs = C2D_SpriteSheetLoad("romfs:/gfx/orbs.t3x"); if (g_orbs) sheetFilter(g_orbs, true, false); for (C2D_SpriteSheet paint : {g_camp, g_relicsL}) sheetFilter(paint, true, false); g_ach = C2D_SpriteSheetLoad("romfs:/gfx/ach.t3x"); g_treasure = C2D_SpriteSheetLoad("romfs:/gfx/treasure.t3x"); sheetFilter(g_treasure, true, false); loadShopSheet(); sheetFilter(g_shop, true, false); g_mapBg = C2D_SpriteSheetLoad("romfs:/gfx/mapbg.t3x"); g_event = C2D_SpriteSheetLoad("romfs:/gfx/event.t3x"); g_options = C2D_SpriteSheetLoad("romfs:/gfx/options.t3x"); g_city = C2D_SpriteSheetLoad("romfs:/gfx/city.t3x");
    g_title = C2D_SpriteSheetLoad("romfs:/gfx/title.t3x"); g_clouds = C2D_SpriteSheetLoad("romfs:/gfx/clouds.t3x");
    g_ftue = C2D_SpriteSheetLoad("romfs:/gfx/ftue.t3x");
    g_ending = C2D_SpriteSheetLoad("romfs:/gfx/ending.t3x");
    g_eventBg = C2D_SpriteSheetLoad("romfs:/gfx/eventbg.t3x");
    g_potions = C2D_SpriteSheetLoad("romfs:/gfx/potions.t3x");    // the potions' bottles (img routes spr::kPotExtra + i)
    g_powbig = C2D_SpriteSheetLoad("romfs:/gfx/powbig.t3x");      // FlashPowerEffect's large ones
    g_powers = C2D_SpriteSheetLoad("romfs:/gfx/powers.t3x");      // the Ironclad powers' icons   // the event backdrop (renderEventRoom)
    loadCharSheet(PlayerClass::Ironclad);                         // until a run picks its class
    bool fontsOk = ui::fontsLoad();
    if (!g_sheet || !g_scene || !fontsOk) {   // missing romfs: say so instead of quitting silently
        consoleInit(GFX_BOTTOM, nullptr);
        std::printf("STS3DS: romfs assets missing (run make assets)\nsprites %d scene %d fonts %d\n\nSTART to exit", g_sheet != nullptr, g_scene != nullptr, fontsOk);
        while (aptMainLoop()) { hidScanInput(); if (hidKeysDown() & KEY_START) break; gspWaitForVBlank(); }
    }
    registerRedCards(); registerColorlessCards(); registerGreenCards(); registerBlueCards(); registerPurpleCards();
    modui::load(); ach::modsInPlay = modui::any();    // before anything points into the card tables
    gfx::spineInit(); std::srand((unsigned)svcGetSystemTick());
    auto s = std::make_unique<Screen>();
    s->initCache();
    for (C2D_SpriteSheet sh : {g_sheet, g_map, g_shop, g_powbig, g_orbs}) if (sh) pace::toVram(C2D_SpriteSheetGetImage(sh, 0).tex);
    // The home screen first (dev builds that boot into a room or a fight skip it)
#if defined(STS3DS_DEV) && (defined(STS3DS_ROOM) || defined(STS3DS_BOSSDEMO) || defined(STS3DS_DIRECT_FIGHT) || defined(STS3DS_WALK) || \
    defined(STS3DS_EVENTFILE) || defined(STS3DS_STUBROOM) || defined(STS3DS_TREASUREDEMO) || defined(STS3DS_SHOPDEMO) || \
    defined(STS3DS_RESTDEMO) || defined(STS3DS_GRIDDEMO) || defined(STS3DS_CARDDEMO) || defined(STS3DS_RELICDEMO) || defined(STS3DS_FTUEDEMO) || defined(STS3DS_BOSSCHESTDEMO) || (defined(STS3DS_ACTDEMO) && !defined(STS3DS_ACTDEMO_NONE)))
    std::unique_ptr<HomeUi> home;
    dev::load(); if (dev::cls >= 0) s->nextClass = (PlayerClass)dev::cls;
    g_profiles.load(); if (g_profiles.def >= 0) g_prefs.use(g_profiles.def);
    Screen::startLanguage(dev::language);
    if (dev::home == 3) { g_opt.sync(); splash(top, bot); }              // home=3: the splash first
    if (dev::home) { home = std::make_unique<HomeUi>(*s); home->enter(dev::home < 2); }   // home=2: as at launch
    else if (g_sheet && g_scene && !(dev::cont && s->continueRun())) s->beginRun();
#else
    std::unique_ptr<HomeUi> home;
    if (g_sheet && g_scene && g_title && g_clouds) {
#if !defined(STS3DS_HOMEDEMO)
        g_profiles.load(); if (g_profiles.def >= 0) g_prefs.use(g_profiles.def);   // the volumes, before its sound
        Screen::startLanguage();
        g_opt.sync(); splash(top, bot);
#endif
        home = std::make_unique<HomeUi>(*s); home->enter(false);
    }
    else if (g_sheet && g_scene) s->beginRun();
#endif
    #if defined(STS3DS_AUTOPLAY)
    devMenu.timing = true;    // dev autoplay: the timings and memory up from the start
#endif
    bool again = false;                              // a new version or new mods: the system starts the game once more
    int homeOut = 0; constexpr int kHomeOut = 120;   // frames of the fade out to the menu
    double cpuMs = 0, frameMs = 0; u64 last = svcGetSystemTick();
    double pf[4] = {}, pk[2] = {}; int pkN = 0; (void)pf; (void)pk; (void)pkN;   // dev: logic, hand, top, touch (ms); the worst frame of the last two seconds
    while (aptMainLoop() && g_sheet && g_scene) {
        const u64 tLoop = svcGetSystemTick(); (void)tLoop;
        // Super Fast Mode: more steps a frame while a fight goes on. What the mod leaves at its own speed (menus, the map, rooms, speech) is mostly elsewhere
        pace::extra = !home && s && s->c && !s->roomless && !s->viewPile && !s->rwMode && !s->deathUp() && !s->settingsUp() && !s->ftueShown() && !devMenu.on ? modui::g_fast.steps : 0;
        pace::step();                                 // an Old 3DS behind time: this step is not drawn
#if defined(STS3DS_DEVFILE)
        dev::watch(home ? "home" : s->encounter);
        {   // sdmc:/spike.txt: every step that took over 20 ms by the clock, and its dearest parts
            static u64 was = 0; static int n = 0; static std::string out; const u64 now = svcGetSystemTick(); const double k = 1 / 268111.856, ms = was ? (now - was) * k : 0; was = now;
            if (++n < 1500 && ms > 20) {
                char b[96]; std::snprintf(b, sizeof b, "%d %.1f x%d", n, ms, pace::rate); out += b;
                for (size_t i = 0; i < g_prof.size(); i++) if (g_spike.size() > i && g_spike[i] * k > 1.5) { std::snprintf(b, sizeof b, " %s %.1f", g_prof[i].n, g_spike[i] * k); out += b; }
                out += "\n";
            }
            for (u64& v : g_spike) v = 0;
            if (n % 600 == 0 && n <= 1800) { if (FILE* f = std::fopen("sdmc:/spike.txt", "a")) { std::fprintf(f, "== %s step %d\n%s", s->encounter, n, out.c_str()); std::fclose(f); } out.clear(); was = svcGetSystemTick(); }
        }
#endif
        hidScanInput(); keymap::sync(); keymap::raw = hidKeysDown();
        u32 down = keymap::map(hidKeysDown()), up = keymap::map(hidKeysUp()), held = keymap::map(hidKeysHeld());
#if defined(STS3DS_DEVFILE)
        if (dev::clean == 1) { devMenu.timing = false; dev::clean = 2; }   // for footage: once, so the dev menu can still turn it on
        { const u32 d = dev::pressed(); keymap::raw |= d; down |= keymap::map(d); }
        if (dev::toast && ach::toasts.empty()) ach::toasts.push_back({(dev::toast++ - 1) % (int)(sizeof spr::kAchItems / sizeof spr::kAchItems[0]), 0.0f});
#endif
        // L and R held, then START: the hidden dev menu (devmenu.inl). START alone is CInputActionSet.settings, open and
        // shut; on the menu's keyboard it is Confirm. Quitting is the main menu's Quit.
        if (const u32 rd = keymap::raw, rh = hidKeysHeld() | rd; (rd & KEY_START) && (rh & KEY_L) && (rh & KEY_R)) { devMenu.toggle(*s, home.get()); down = up = held = 0; }
        if (devMenu.on) { devMenu.input(*s, home.get(), down, up, held); down = up = held = 0; }
        if ((down & KEY_START) && !home && !(s->st.on && s->st.input && s->inWait >= 0)) {   // (not while Input Settings waits for a button)
            if (s->settingsUp()) { if (s->st.pop) s->st.pop = 0; else s->closeSettings(); sfx::play("UI_CLICK_1"); down = 0; }
            else if (s->canOpenSettings() && !s->unlockUp() && !s->finaleUp()) { s->iconPop[5] = 1.2f; s->openSettings(); down = 0; }
        }
        g_opt.sync();                                 // a profile picked or changed: its options
        if (s->toHome && !s->homeCut && homeOut < kHomeOut) { pace::dry = false;   // startOver: fadeToBlack(2) over the last frame, left on the targets
            const float lit0 = 1 - ease::fade(homeOut / (float)kHomeOut); homeOut += 2;
            const float lit1 = 1 - ease::fade(homeOut / (float)kHomeOut);
            const u32 k = C(0, 0, 0, (u8)std::ceil(255 * (homeOut >= kHomeOut || lit0 <= 0 ? 1.0f : 1 - lit1 / lit0)));
            sfx::update(); music::update(1.0f / 60);
            C3D_FrameBegin(C3D_FRAME_SYNCDRAW); ui::textFrame();
            for (C3D_RenderTarget* t : {top, stereo::on ? stereo::right : nullptr, bot}) {
                if (!t) continue;
                C3D_RenderTargetClear(t, C3D_CLEAR_DEPTH, 0, 0); C2D_SceneBegin(t); cutClear(); additive(false);
                C2D_DrawRectSolid(0, 0, 0.5f, 400, 240, k); C2D_Flush();
            }
            C3D_FrameEnd(0); gspWaitForVBlank(); sfx::update(); music::update(1.0f / 60);
            continue;
        }
        if (s->toHome) {
            homeOut = 0; s->homeCut = false;
            if (pace::small) {                        // the run's art goes, for the menu's large sheets (an Old 3DS)
                evictCardArt([](const CardDef*) { return false; });
                for (auto* v : {&g_relicArt, &g_potArt}) { for (auto& a : *v) if (a.sh) g_cardArtFree.push_back(a.sh); v->clear(); }
                gfx::spinePurge(); sfx::purge();
            }
            s->toHome = false; home = std::make_unique<HomeUi>(*s); home->enter(true);
            if (s->queueCredits) { s->queueCredits = false; home->openCredits(); if (s->death.ending) music::playTempBgmInstantly("CREDITS"); }   // playCreditsBgm: only after the Heart   // startOverButShowCredits
        }
        if (home) {                                   // MainMenuScreen: the run starts once it has faded out
            u64 h0 = svcGetSystemTick();
            home->input(down, up, held);
            if (home->quit) { again = home->restart; break; }
            home->tick();
            sfx::update(); music::update(1.0f / 60);
            if (home->done) {
                const bool resume = home->resume;
                sfx::loopFadeOut(); home.reset();
                if (!resume || !s->continueRun()) s->beginRun();   // MenuButton RESUME_GAME: CardCrawlGame.loadingSave
                s->fadeA = 1; s->fadeDir = -1; s->fadeTimer = Screen::fadeTime();
                continue;
            }
            C3D_FrameBegin(C3D_FRAME_SYNCDRAW); ui::textFrame(); gfx::spineBeginFrame();
            s->applyLanguage();
            flushCardArt();                                   // the Compendium's evicted card faces (the GPU is done with them)
            static double hcpu = 0; (void)hcpu;
            C2D_TargetClear(top, C(0, 0, 0)); C2D_SceneBegin(top); cutClear();
            stereo::begin();
            home->drawTop();
            stereo::set(0, 0);
            achToastDraw();
            C2D_ViewReset();
            stereo::end(top);
            C2D_TargetClear(bot, C(0, 0, 0)); C2D_SceneBegin(bot); cutClear();
            home->drawBottom();
            if (devMenu.on) devMenu.draw(*s, home.get());
#if defined(STS3DS_DEV) && defined(STS3DS_HOMEDEMO)
            { char b[96]; std::snprintf(b, sizeof b, "cpu %.1f ms  gpu %.1f  draw %.1f  lin %.1fM  heap %.1fM", hcpu, C3D_GetProcessingTime(), C3D_GetDrawingTime(), linearSpaceFree() / 1048576.0, mallinfo().uordblks / 1048576.0); drawText(F_TINY, b, 4, 228, 0.99f, C(120, 255, 120)); }
#endif
            C3D_FrameEnd(0);
            hcpu = hcpu * 0.9 + 0.1 * (svcGetSystemTick() - h0) / 268123.480;
            continue;
        }
#if defined(STS3DS_DEV) && defined(STS3DS_BUTTONS)
        s->buttonsMode = true;                          // dev: `make buttons=1`
#endif
        if (s->unlockUp()) { s->unlockInput(down, up, held); s->unlockTick(); s->deathTick(); }   // an unlock screen over the death screen's
        else if (s->finaleUp()) { const bool run = s->fin.mode != Screen::Finale::Menu; s->finaleInput(down); s->finaleTick(); if (run) s->tick(); }   // the Ending's door or its cutscene
        else if (s->deathUp()) { s->deathInput(down, up, held); s->deathTick(); s->tick(); }   // DeathScreen: no actions, no room input
        else if (s->ftueUp()) { s->ftueInput(down, up, held); s->ftueTick(); }   // a tutorial popup holds the game
        else if (s->settingsUp()) { s->settingsInput(down, up, held); s->settingsTick(); s->tick(); }   // isScreenUp: no actions
        else { s->pump(); s->input(down, up, held); s->tick(); s->deathCheck(); }
        s->liftTick();
        sfx::update(); music::update(1.0f / 60);   // MusicMaster.update
        const u64 tLogic = svcGetSystemTick(); (void)tLogic;
#if defined(STS3DS_DEV) && defined(STS3DS_TEXTAUDIT)
        s->runAudits();
#endif
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW); ui::textFrame(); u64 frameStart = svcGetSystemTick(); gfx::spineBeginFrame();
        s->applyLanguage();
        s->renderHandCache();
        const u64 tHand = svcGetSystemTick();
        C2D_TargetClear(top, C(0, 0, 0)); C2D_SceneBegin(top); cutClear();
        stereo::begin();
        if (s->unlockUp()) s->unlockDrawTop(); else if (s->finaleUp()) s->finaleDraw(true); else if (s->deathUp()) s->deathDrawTop(); else s->drawTop(s->inspecting);
        stereo::set(0, 0);
        if (!s->unlockUp() && !s->finaleUp() && !s->deathUp()) s->liftDraw(true);
        s->settingsTop();
        const bool tip = s->ftueShown();                                  // a tutorial goes over all text, these two too
        if (tip) { if (!s->deathUp() && !s->finaleUp()) s->drawGameSaved(); achToastDraw(); }
        s->ftueDraw(true);
        s->drawTransition(true);
        if (!tip) { if (!s->deathUp() && !s->finaleUp()) s->drawGameSaved(); achToastDraw(); }   // topLevelEffects: over everything
#if defined(STS3DS_DEV) && defined(STS3DS_TEXTAUDIT)
        s->drawAudit(true);
#endif
        C2D_ViewReset();
        stereo::end(top);
        const u64 tTop = svcGetSystemTick();
        C2D_TargetClear(bot, C(20, 26, 44)); C2D_SceneBegin(bot); cutClear();
        if (s->unlockUp()) s->unlockDrawBottom(); else if (s->finaleUp()) s->finaleDraw(false); else if (s->deathUp()) s->deathDrawBottom(); else { { PROF("bottom"); s->drawBottom(); } s->trayOverlay(); s->liftDraw(false); s->settingsBottom(); }
        s->ftueDraw(false);
        s->drawTransition(false);
        if (devMenu.on) devMenu.draw(*s, nullptr);
#if defined(STS3DS_DEV) && defined(STS3DS_TEXTAUDIT)
        s->drawAudit(false);
#endif
        if (devMenu.timing) { char b[112]; std::snprintf(b, sizeof b, "cpu %.1f ms  frame %.1f ms x%d  lin %.1fM heap %.1fM  %s", cpuMs, frameMs, pace::rate, linearSpaceFree() / 1048576.0, mallinfo().uordblks / 1048576.0, s->encounter); drawText(F_TINY, b, 4, 4, 0.95f, C(120, 255, 120)); }
#if defined(STS3DS_DEV) && defined(STS3DS_WALK)
        if (!dev::clean) { char b[96]; std::snprintf(b, sizeof b, "linear %u K  vram %u K  spine %s", (unsigned)(linearSpaceFree() >> 10), (unsigned)(vramSpaceFree() >> 10),
              gfx::spineLastFail() ? gfx::spineLastFail() : "ok"); drawText(F_TINY, b, 4, 16, 0.99f, C(120, 255, 120)); }
#endif
#if defined(STS3DS_DEV)
        if (devMenu.timing) {
            const u64 tEnd = svcGetSystemTick(); const double k = 1 / 268123.480;
            if (pace::dry) for (auto& p : g_prof) p.t = 0;
            const double d[4] = {(tLogic - tLoop) * k, (tHand - frameStart) * k, (tTop - tHand) * k, (tEnd - tTop) * k};
            for (int i = 0; i < 4; i++) pf[i] = pf[i] * 0.9 + d[i] * 0.1;
            pk[0] = std::max(pk[0], d[1] + d[2] + d[3]); if (++pkN >= 120) { pk[1] = pk[0]; pk[0] = 0; pkN = 0; }
            char b[128]; std::snprintf(b, sizeof b, "logic %.1f hand %.1f top %.1f touch %.1f peak %.1f  draws %d cmd %uK state %d/%d", pf[0], pf[1], pf[2], pf[3], pk[1], stereo::draws, (unsigned)(stereo::words >> 8), g_stateSet, g_stateSkip);
            drawText(F_TINY, b, 4, 14, 0.95f, C(120, 255, 120)); const int stSet = g_stateSet, stSkip = g_stateSkip; (void)stSet; (void)stSkip; g_stateSet = g_stateSkip = 0;
#if defined(STS3DS_DEVFILE)
            {   // sdmc:/prof.txt: a line every two seconds, the averages over them
                static double sum[5] = {}; static int n = 0; static std::vector<double> ps;
                for (int i = 0; i < 4; i++) sum[i] += d[i];
                sum[4] += stereo::draws; ps.resize(g_prof.size()); for (size_t i = 0; i < g_prof.size(); i++) ps[i] += g_prof[i].t * k;
                if (++n == 120) {
                    if (FILE* f = std::fopen("sdmc:/prof.txt", "a")) {
                        std::fprintf(f, "%s hand%d logic %.2f hand %.2f top %.2f touch %.2f peak %.1f draws %.0f words %u set %d skip %d |", s->encounter, (int)s->c->hand.size(), sum[0] / n, sum[1] / n, sum[2] / n, sum[3] / n, pk[1], sum[4] / n, (unsigned)stereo::words, stSet, stSkip);
                        for (size_t i = 0; i < g_prof.size(); i++) if (ps[i] / n > 0.05) std::fprintf(f, " %s %.2f", g_prof[i].n, ps[i] / n);
                        std::fprintf(f, "\n"); std::fclose(f);
                    }
                    n = 0; for (double& v : sum) v = 0; for (double& v : ps) v = 0;
                }
            }
#endif
            for (auto& p : g_prof) { p.ms = p.ms * 0.95 + p.t * k * 0.05; p.t = 0; }
            std::vector<Prof> top5 = g_prof; std::sort(top5.begin(), top5.end(), [](const Prof& a, const Prof& b) { return a.ms > b.ms; });
            char l[160] = ""; size_t ln = 0; int row = 0;
            for (size_t i = 0; i < top5.size() && i < 16; i++) { ln += std::snprintf(l + ln, sizeof l - ln, "%s %.2f  ", top5[i].n, top5[i].ms); if (i % 4 == 3 || i + 1 == top5.size()) { drawText(F_TINY, l, 4, 24 + 10 * row++, 0.95f, C(120, 255, 120)); ln = 0; l[0] = 0; } }
        }
#endif
        if (!pace::dry) cpuMs = cpuMs * 0.9 + 0.1 * (svcGetSystemTick() - frameStart) / 268123.480;
        C3D_FrameEnd(0);
        if (pace::dry) continue;
        u64 now = svcGetSystemTick(); frameMs = frameMs * 0.9 + 0.1 * (now - last) / 268123.480; last = now;
    }
    s.reset();
    gfx::spineFini();
    ui::fontsFree();
    for (C2D_SpriteSheet sh : {g_sheet, g_scene, g_map, g_relics, g_relicsL, g_camp, g_ghost, g_treasure, g_shop, g_event, g_title, g_clouds, g_ftue, g_eventBg, g_powers, g_powbig, g_potions, g_options, g_city, g_beyond}) if (sh) C2D_SpriteSheetFree(sh);
    net::stop(); disk::stop(); artq::stop(); music::exit(); sfx::exit(); C2D_Fini(); C3D_Fini(); romfsExit(); gfxExit(); if (again) updater::restart(); return 0;
}
} // namespace proto
