// BaseMod's own features for converted mods: the events a mod subscribes to, modifiers put on cards, card numbers of its own, keywords,
// potions, what it changes of a run's start and what it keeps in the save. When each is called follows BaseMod's patches. The names in
// HOOK(...) are read by tools/modconv/convert.py, as bridge.cpp's are.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include "core/character.h"
#include "core/potion.h"
#include "modding/modding.h"

#define HOOK(name) (std::strrchr(name, '.') + 1)

namespace sts::modding {
int potionPotency(Obj* o);
namespace {
Val I(int v) { return Val::in(v); }
Val cre(Creature* c) { return g_vm.wrap(K::Creature, c); }
Val dummy() { return Val::ob(g_vm.alloc(K::Dummy)); }
Val info(const DamageInfo& i) { Obj* o = g_vm.alloc(K::Damage); o->info = i; return Val::ob(o); }
Val dmgType(DamageType t) { static const char* const k[] = {"NORMAL", "THORNS", "HP_LOSS"}; return g_vm.enumOf("DamageType", k, 3, (int)t); }
Val playerClass(int c) { static const char* const k[] = {"IRONCLAD", "THE_SILENT", "DEFECT", "WATCHER"}; return g_vm.enumOf("PlayerClass", k, 4, c); }
const Method* methodOf(Mod* m, const Obj* o, const char* name) { if (o->cls < 0) return nullptr; Mod* was = g_vm.mod; g_vm.mod = m; const Method* r = g_vm.findNamed(o->cls, name); g_vm.mod = was; return r; }
Val* field(Obj* o, const char* k) { for (auto& e : o->x) if (e.first == k) return &e.second; return nullptr; }
struct Held { Obj* o; explicit Held(const Val& v) : o(v.obj()) { if (o) o->pins++; } ~Held() { if (o) o->pins--; } Held(const Held&) = delete; };

// ---- a Combat for what happens between fights
RunRngs& deskRngs() { static RunRngs r{StsRandom(1), StsRandom(2), StsRandom(3), StsRandom(4), StsRandom(5)}; return r; }
struct InFight { Combat* was; explicit InFight(Combat* c) : was(g_vm.c) { g_vm.c = c ? c : &desk(); } ~InFight() { g_vm.c = was; } };

// ---- BaseMod.subscribe
enum Ev { BATTLE_START, CARD_USED, DAMAGED, LOSE_BLOCK, DRAWN, EXHAUSTED, RECHARGED, TURN_START, TURN_POST_DRAW, MONSTER_TURN, POWER_APPLY, POWERS_MODIFIED, PRE_POTION, POST_POTION, POTION_GET, RELIC_GET, MAP_HP, MAX_HP, POST_BATTLE,
          START_DECK, START_RELICS, START_ACT, START_GAME, PRE_START_GAME, DUNGEON, DEATH, CAMPFIRE, EV_COUNT };
const char* const kEv[EV_COUNT] = {
    HOOK("Subscriber.receiveOnBattleStart"), HOOK("Subscriber.receiveCardUsed"), HOOK("Subscriber.receiveOnPlayerDamaged"), HOOK("Subscriber.receiveOnPlayerLoseBlock"), HOOK("Subscriber.receivePostDraw"), HOOK("Subscriber.receivePostExhaust"),
    HOOK("Subscriber.receivePostEnergyRecharge"), HOOK("Subscriber.receiveOnPlayerTurnStart"), HOOK("Subscriber.receiveOnPlayerTurnStartPostDraw"), HOOK("Subscriber.receivePreMonsterTurn"), HOOK("Subscriber.receivePostPowerApplySubscriber"),
    HOOK("Subscriber.receivePowersModified"), HOOK("Subscriber.receivePrePotionUse"), HOOK("Subscriber.receivePostPotionUse"), HOOK("Subscriber.receivePotionGet"), HOOK("Subscriber.receiveRelicGet"), HOOK("Subscriber.receiveMapHPChange"),
    HOOK("Subscriber.receiveMaxHPChange"), HOOK("Subscriber.receivePostBattle"), HOOK("Subscriber.receivePostCreateStartingDeck"), HOOK("Subscriber.receivePostCreateStartingRelics"), HOOK("Subscriber.receiveStartAct"), HOOK("Subscriber.receiveStartGame"),
    HOOK("Subscriber.receivePreStartGame"), HOOK("Subscriber.receivePostDungeonInitialize"), HOOK("Subscriber.receivePostDeath"), HOOK("Subscriber.receivePostCampfire")};
const char* const kIface[EV_COUNT] = {"OnStartBattle", "OnCardUse", "OnPlayerDamaged", "OnPlayerLoseBlock", "PostDraw", "PostExhaust", "PostEnergyRecharge", "OnPlayerTurnStart", "OnPlayerTurnStartPostDraw", "PreMonsterTurn", "PostPowerApply", "OnPowersModified", "PrePotionUse",
    "PostPotionUse", "PotionGet", "RelicGet", "MaxHPChange", "MaxHPChange", "PostBattle", "PostCreateStartingDeck", "PostCreateStartingRelics", "StartAct", "StartGame", "PreStartGame", "PostDungeonInitialize", "PostDeath", "PostCampfire"};   // ...Subscriber
bool ofIface(int e, const char* i) { const size_t n = std::strlen(kIface[e]); return !*i || (!std::strncmp(i, kIface[e], n) && !std::strcmp(i + n, "Subscriber")); }
struct Sub { Mod* m; Obj* o; const Method* me[EV_COUNT]; bool lasting; };   // lasting: from the mod's start, not from a fight's code
std::vector<Sub> subs;
bool heard[EV_COUNT];
void setHooks();
void listen(Mod* m, Obj* o, const char* iface, bool lasting) {
    Sub* s = nullptr; for (auto& q : subs) if (q.o == o) s = &q;
    if (!s) { o->pins++; subs.push_back({m, o, {}, lasting}); s = &subs.back(); }
    for (int i = 0; i < EV_COUNT; i++) if (ofIface(i, iface)) s->me[i] = methodOf(m, o, kEv[i]);
    if (s->me[MAP_HP]) s->me[MAX_HP] = nullptr;          // (the first's own default is to call the second)
    setHooks();
}
void unlisten(Obj* o, const char* iface) {
    for (size_t i = 0; i < subs.size(); i++) if (subs[i].o == o) {
        bool left = false; for (int e = 0; e < EV_COUNT; e++) { if (ofIface(e, iface)) subs[i].me[e] = nullptr; left |= subs[i].me[e] != nullptr; }
        if (!left) { o->pins--; subs.erase(subs.begin() + i); } setHooks(); return;
    }
}
// every listener that hears `e`, in the order they came (one may leave while it is told); f: its answer
template <class F> void tell(Combat* c, Ev e, std::initializer_list<Val> a, F&& f) {
    if (!heard[e]) return;
    InFight in(c); std::vector<Sub> v = subs; for (auto& x : a) if (x.obj()) x.o->pins++;
    for (auto& s : v) if (s.m->on && s.me[e] && std::any_of(subs.begin(), subs.end(), [&](const Sub& q) { return q.o == s.o; })) f(s);
    for (auto& x : a) if (x.obj()) x.o->pins--;
}
void tell(Combat* c, Ev e, std::initializer_list<Val> a = {}) { tell(c, e, a, [&](Sub& s) { g_vm.callMethod(s.m, s.me[e], s.o, a); }); }
int chain(Combat* c, Ev e, int n, Val with = {}) { tell(c, e, {with}, [&](Sub& s) { Val r = with.obj() ? g_vm.callMethod(s.m, s.me[e], s.o, {I(n), with}) : g_vm.callMethod(s.m, s.me[e], s.o, {I(n)}); if (r.t == Val::I) n = r.i; }); return n; }

// ---- AbstractCardModifier, CardModifierManager: kept with the card's own object, for as long as the fight lasts
bool cardMods = false;                                // a mod has such a class
std::vector<uint8_t> bornWith;                        // by card (past the game's own): its constructor adds some
Obj* listOn(Card* k, bool make) {
    if (!k || !cardMods) return nullptr;
    auto it = g_vm.wraps.find(k); int i = -1; Obj* o = it != g_vm.wraps.end() && it->second->kind == K::Card && it->second->n == (int)k->uuid ? it->second : nullptr;
    if (!o && !make) { Mod* m = modOfCard(k->def, &i); if (!m || !m->cards[i].modified) return nullptr; }
    if (!o) o = g_vm.wrapCard(k).o;
    Val* v = field(o, "cardmods"); if (v && v->obj()) return v->o;
    if (!make) return nullptr;
    Obj* l = g_vm.alloc(K::List); o->x.push_back({"cardmods", Val::ob(l)}); return l;
}
Mod* modOfObj(const Obj* o) { return o->mod ? o->mod : g_vm.mod; }
Val modCall(Obj* md, const char* name, std::initializer_list<Val> a, bool* had = nullptr) { Mod* m = modOfObj(md); const Method* me = m ? methodOf(m, md, name) : nullptr; if (had) *had = me; return me ? g_vm.callMethod(m, me, md, a) : Val(); }
int priority(Obj* md) { Val* v = field(md, "priority"); return v ? v->toI() : 0; }
template <class F> void eachMod(Card* k, F&& f) {
    Obj* l = listOn(k, false); if (!l || l->f.empty()) return;
    Held keep(Val::ob(l)); const std::vector<Val> v = l->f; for (auto& x : v) if (x.obj()) x.o->pins++;
    for (auto& x : v) if (x.obj() && modOfObj(x.o) && modOfObj(x.o)->on) f(x.o);
    for (auto& x : v) if (x.obj()) x.o->pins--;
}
void sortMods(Obj* l) { std::stable_sort(l->f.begin(), l->f.end(), [](const Val& a, const Val& b) { return a.obj() && b.obj() && priority(a.o) < priority(b.o); }); }
void modified(Card* k) { Val c = g_vm.wrapCard(k); eachMod(k, [&](Obj* m) { modCall(m, HOOK("AbstractCardModifier.onCardModified"), {c}); }); }
bool yes(Obj* md, const char* name, Card* k, bool none) { bool had; Val r = modCall(md, name, {g_vm.wrapCard(k)}, &had); return had ? r.toI() != 0 : none; }
std::string identifier(Obj* md, Card* k) { Val r = modCall(md, HOOK("AbstractCardModifier.identifier"), {g_vm.wrapCard(k)}); return r.obj() ? r.o->s : std::string(); }
void addMod(Card* k, Obj* md, bool settled = true) {
    Held keep(Val::ob(md)); if (!md->mod) md->mod = g_vm.mod;
    if (!yes(md, HOOK("AbstractCardModifier.shouldApply"), k, true)) return;
    Obj* l = listOn(k, true); if (!l) return;
    l->f.push_back(Val::ob(md)); if (settled) sortMods(l);
    modCall(md, HOOK("AbstractCardModifier.onInitialApplication"), {g_vm.wrapCard(k)}); if (settled) modified(k);
}
// those that `which` picks leave, then hear of it
template <class F> void removeMods(Card* k, F&& which) {
    std::vector<Obj*> out; eachMod(k, [&](Obj* m) { if (which(m)) out.push_back(m); }); Obj* l = listOn(k, false); if (!l) return;
    for (Obj* m : out) m->pins++;
    l->f.erase(std::remove_if(l->f.begin(), l->f.end(), [&](const Val& v) { return std::find(out.begin(), out.end(), v.obj()) != out.end(); }), l->f.end());
    for (Obj* m : out) { modCall(m, HOOK("AbstractCardModifier.onRemove"), {g_vm.wrapCard(k)}); m->pins--; }
    modified(k);
}
bool inherent(Obj* m, Card* k) { return yes(m, HOOK("AbstractCardModifier.isInherent"), k, false); }
void copyMods(Card* from, Card* to, bool withInherent, bool replace, bool take) {
    if (replace) removeMods(to, [&](Obj* m) { return withInherent || !inherent(m, to); });
    std::vector<Obj*> v; eachMod(from, [&](Obj* m) { if (withInherent || !inherent(m, from)) { m->pins++; v.push_back(m); } });
    if (Obj* l = take ? listOn(from, false) : nullptr) l->f.erase(std::remove_if(l->f.begin(), l->f.end(), [&](const Val& x) { return std::find(v.begin(), v.end(), x.obj()) != v.end(); }), l->f.end());
    for (Obj* m : v) {
        if (take) modCall(m, HOOK("AbstractCardModifier.onRemove"), {g_vm.wrapCard(from)});
        Val c = modCall(m, HOOK("AbstractCardModifier.makeCopy"), {}); if (c.obj()) { if (!c.o->mod) c.o->mod = modOfObj(m); addMod(to, c.o, false); } m->pins--;
    }
    if (take) modified(from);
    if (Obj* l = listOn(to, false)) sortMods(l);
    modified(to);
}
// deferredConditionalRemoval: picked now, gone once the queue gets there
void later(Combat& c, Card* k, const char* name) {
    std::vector<Obj*> v; eachMod(k, [&](Obj* m) { if (yes(m, name, k, false)) v.push_back(m); }); if (v.empty()) return;
    auto p = std::make_shared<std::vector<std::unique_ptr<Held>>>(); for (Obj* m : v) p->push_back(std::make_unique<Held>(Val::ob(m)));
    c.addToBottom(lambdaAction([k, p](Combat& cc) { InFight in(&cc); removeMods(k, [&](Obj* m) { for (auto& h : *p) if (h->o == m) return true; return false; }); }));
}
float cardNumber(Combat& c, Card& k, float v, Monster* t, CardNum w) {
    if (!listOn(&k, false)) return v;
    InFight in(&c); const Val card = g_vm.wrapCard(&k);
    static const char* const kName[] = {HOOK("AbstractCardModifier.modifyBaseDamage"), HOOK("AbstractCardModifier.modifyDamage"), HOOK("AbstractCardModifier.modifyDamageFinal"), HOOK("AbstractCardModifier.modifyBaseBlock"), HOOK("AbstractCardModifier.modifyBlock"), HOOK("AbstractCardModifier.modifyBlockFinal"), HOOK("AbstractCardModifier.modifyBaseMagic")};
    eachMod(&k, [&](Obj* m) { Val r = w <= CardNum::DamageFinal ? modCall(m, kName[(int)w], {Val::fl(v), dmgType(k.damageTypeForTurn), card, cre(t)}) : modCall(m, kName[(int)w], {Val::fl(v), card}); if (r.t == Val::F) v = r.f; });
    return v;
}
void cardEvent(Combat& c, Card& k, CardEv e, void* other) {
    if (!listOn(&k, false)) return;
    InFight in(&c); const Val card = g_vm.wrapCard(&k);
    auto all = [&](const char* name, std::initializer_list<Val> a) { for (auto& x : a) if (x.obj()) x.o->pins++; eachMod(&k, [&](Obj* m) { modCall(m, name, a); }); for (auto& x : a) if (x.obj()) x.o->pins--; };
    auto pileOf = [&]() -> Val { for (auto* g : {&c.hand, &c.drawPile, &c.discardPile}) if (std::find(g->begin(), g->end(), &k) != g->end()) return g_vm.wrap(K::Group, g); return dummy(); };
    switch (e) {
    case CardEv::BattleStart: all(HOOK("AbstractCardModifier.onBattleStart"), {card}); break;      // (true: the card is shown for a moment, no more)
    case CardEv::Use: all(HOOK("AbstractCardModifier.onUse"), {card, cre((Monster*)other), dummy()}); break;
    case CardEv::OtherPlayed: all(HOOK("AbstractCardModifier.onOtherCardPlayed"), {card, g_vm.wrapCard((Card*)other), pileOf()}); break;
    case CardEv::Played: later(c, &k, HOOK("AbstractCardModifier.removeOnCardPlayed")); break;
    case CardEv::Drawn: all(HOOK("AbstractCardModifier.onDrawn"), {card}); break;
    case CardEv::Exhausted: all(HOOK("AbstractCardModifier.onExhausted"), {card}); break;
    case CardEv::Retained: all(HOOK("AbstractCardModifier.onRetained"), {card}); break;
    case CardEv::TurnEnd: all(HOOK("AbstractCardModifier.atEndOfTurn"), {card, g_vm.wrap(K::Group, other)}); break;
    case CardEv::Reset: later(c, &k, HOOK("AbstractCardModifier.removeAtEndOfTurn")); break;
    case CardEv::Applied: all(HOOK("AbstractCardModifier.onApplyPowers"), {card}); break;
    case CardEv::Calculated: all(HOOK("AbstractCardModifier.onCalculateCardDamage"), {card, cre((Monster*)other)}); break;
    }
}
bool cardPlayable(Combat& c, const Card& k) {
    if (!listOn(const_cast<Card*>(&k), false)) return true;
    InFight in(&c); bool ok = true; eachMod(const_cast<Card*>(&k), [&](Obj* m) { ok = ok && yes(m, HOOK("AbstractCardModifier.canPlayCard"), const_cast<Card*>(&k), true); }); return ok;
}
void cardCopied(Combat& c, const Card& s, Card& k) { if (listOn(const_cast<Card*>(&s), false) || listOn(&k, false)) { InFight in(&c); copyMods(const_cast<Card*>(&s), &k, false, true, false); } }

// ---- potions
std::vector<PotionDef> allPotions; std::vector<std::pair<Mod*, int>> potionAt_; int basePotions = 0;
Mod::Potion* potionOf(const PotionDef* d, Mod** m = nullptr) { const int i = basePotions && d ? (int)(d - allPotions.data()) - basePotions : -1; if (i < 0 || i >= (int)potionAt_.size()) return nullptr; if (m) *m = potionAt_[i].first; return &potionAt_[i].first->potions[potionAt_[i].second]; }
int bark() { return g_vm.c && g_vm.c->hasRelic("SacredBark") ? 2 : 1; }
Val potionObj(const PotionDef* d) {
    Mod* m = nullptr; Mod::Potion* p = potionOf(d, &m); Obj* o;
    if (p) { Mod* was = g_vm.mod; g_vm.mod = m; o = g_vm.literal(p->fields).obj(); g_vm.mod = was; o->mod = m; o->cls = p->cls; } else o = g_vm.alloc(K::Plain);
    o->kind = K::Potion; o->p = (void*)d;
    auto set = [&](const char* k, Val v) { if (Val* f = field(o, k)) *f = v; else o->x.push_back({k, v}); };
    set("ID", g_vm.str(d->id)); set("isThrown", I(d->isThrown)); set("targetRequired", I(d->targetRequired)); set("potency", I(d->potency * bark()));
    if (p) { Held keep(Val::ob(o)); set("potency", I(potionPotency(o))); if (const Method* me = methodOf(m, o, HOOK("AbstractPotion.initializeData"))) g_vm.callMethod(m, me, o, {}); }
    return Val::ob(o);
}
int potionUsable(const Combat& c, const PotionDef& d, bool outside) {   // -1: not a mod's
    Mod* m; Mod::Potion* p = potionOf(&d, &m); if (!p) return -1;
    InFight in(const_cast<Combat*>(&c)); Val o = potionObj(&d); Held keep(o); const Method* me = methodOf(m, o.o, HOOK("AbstractPotion.canUse"));
    return me ? g_vm.callMethod(m, me, o.o, {}).toI() != 0 : !outside;       // AbstractPotion.canUse: in a fight only
}
bool potionUse(Combat& c, const PotionDef& d, Monster* t) {
    Mod* m; Mod::Potion* p = potionOf(&d, &m); if (!p) return false;
    InFight in(&c); Val o = potionObj(&d); Held keep(o); const Method* me = methodOf(m, o.o, HOOK("AbstractPotion.use")); if (me) g_vm.callMethod(m, me, o.o, {cre(t)}); return true;
}

void setHooks() {
    for (int e = 0; e < EV_COUNT; e++) { heard[e] = false; for (auto& s : subs) heard[e] |= s.me[e] != nullptr; }
    ModHooks h;
    if (heard[BATTLE_START]) h.battleStart = [](Combat& c) { tell(&c, BATTLE_START, {dummy()}); };
    if (heard[CARD_USED]) h.cardUsed = [](Combat& c, Card& k) { tell(&c, CARD_USED, {g_vm.wrapCard(&k)}); };
    if (heard[DAMAGED]) h.damaged = [](Combat& c, int n, DamageInfo& i) { Val v = info(i); Held keep(v); n = chain(&c, DAMAGED, n, v); i = v.o->info; return n; };
    if (heard[LOSE_BLOCK]) h.loseBlock = [](int n) { return chain(g_vm.c, LOSE_BLOCK, n); };
    if (heard[DRAWN]) h.drawn = [](Combat& c, Card& k) { tell(&c, DRAWN, {g_vm.wrapCard(&k)}); };
    if (heard[EXHAUSTED]) h.exhausted = [](Combat& c, Card& k) { tell(&c, EXHAUSTED, {g_vm.wrapCard(&k)}); };
    if (heard[RECHARGED]) h.recharged = [](Combat& c) { tell(&c, RECHARGED); };
    if (heard[TURN_START]) h.turnStart = [](Combat& c) { tell(&c, TURN_START); };
    if (heard[TURN_POST_DRAW]) h.turnStartPostDraw = [](Combat& c) { tell(&c, TURN_POST_DRAW); };
    if (heard[MONSTER_TURN]) h.monsterTurn = [](Combat& c, Monster& m) { bool ok = true; InFight in(&c); const Val v = cre(&m); tell(&c, MONSTER_TURN, {v}, [&](Sub& s) { ok &= g_vm.callMethod(s.m, s.me[MONSTER_TURN], s.o, {v}).toI() != 0; }); return ok; };
    if (heard[POWER_APPLY]) h.powerApplied = [](Combat& c, Power& p, Creature* t, Creature* s) { tell(&c, POWER_APPLY, {g_vm.wrap(K::Power, &p), cre(t), cre(s)}); };
    if (heard[POWERS_MODIFIED]) h.powersModified = [](Combat& c) { tell(&c, POWERS_MODIFIED); };
    if (heard[MAP_HP] || heard[MAX_HP]) h.maxHp = [](int n) { return chain(g_vm.c, MAX_HP, chain(g_vm.c, MAP_HP, n)); };   // (one listener has one of the two)
    if (heard[PRE_POTION] || heard[POST_POTION]) h.potion = [](Combat& c, const PotionDef* d, bool after) { const Ev e = after ? POST_POTION : PRE_POTION; if (heard[e]) { InFight in(&c); tell(&c, e, {potionObj(d)}); } };
    if (heard[POTION_GET]) h.potionGot = [](Combat& c, const PotionDef* d) { onPotionGet(&c, d); };
    if (!potionAt_.empty()) { h.potionUse = potionUse; h.potionUsable = potionUsable; }
    if (cardMods) { h.cardNumber = cardNumber; h.cardEvent = cardEvent; h.cardPlayable = cardPlayable; h.cardCopied = cardCopied; }
    modHooks = h;
}

// ---- what is kept in a save: numbers, words and lists of them
void encode(const Val& v, std::string& s, int deep = 0) {
    switch (v.t) {
    case Val::I: s += "i" + std::to_string(v.i) + ";"; break;
    case Val::J: s += "j" + std::to_string(v.j) + ";"; break;
    case Val::F: case Val::D: { char b[40]; std::snprintf(b, sizeof b, "%c%.9g;", v.t == Val::F ? 'f' : 'd', v.t == Val::F ? (double)v.f : v.d); s += b; break; }
    case Val::O:
        if (v.o->kind == K::Str) { s += "s"; for (unsigned char c : v.o->s) { if (c < 33 || c == '%' || c == ';' || c == '|' || c == '=') { char b[4]; std::snprintf(b, sizeof b, "%%%02x", c); s += b; } else s += (char)c; } s += ";"; break; }
        if (v.o->kind == K::List && deep < 8) { s += "l"; for (auto& x : v.o->f) encode(x, s, deep + 1); s += ";"; break; }
        [[fallthrough]];
    default: s += "n;";
    }
}
Val decode(const std::string& s, size_t& p, int deep = 0) {
    if (p >= s.size()) return {};
    const char t = s[p++];
    if (t == 'l') { Obj* l = g_vm.alloc(K::List); while (p < s.size() && s[p] != ';' && deep < 8) l->f.push_back(decode(s, p, deep + 1)); p++; return Val::ob(l); }
    size_t e = s.find(';', p); if (e == std::string::npos) e = s.size(); const std::string w = s.substr(p, e - p); p = e + 1;
    switch (t) {
    case 'i': return I((int)std::strtol(w.c_str(), nullptr, 10)); case 'j': return Val::lo(std::strtoll(w.c_str(), nullptr, 10)); case 'f': return Val::fl(std::strtof(w.c_str(), nullptr)); case 'd': return Val::db(std::strtod(w.c_str(), nullptr));
    case 's': { std::string o; for (size_t i = 0; i < w.size(); i++) if (w[i] == '%' && i + 2 < w.size()) { o += (char)std::strtol(w.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else o += w[i]; return g_vm.str(o); }
    default: return {};
    }
}
template <class F> void savables(const std::vector<const RelicDef*>& relics, F&& f) {
    for (auto* d : relics) { Mod* m; if (Obj* o = relicObjOf(d, m)) f(std::string("relic ") + d->id, m, o); }
    for (auto& m : g_vm.mods) if (m->on) { Mod* was = g_vm.mod; g_vm.mod = m.get(); for (auto& s : m->saves) f(std::string("mod ") + s.key, m.get(), g_vm.kept(s.kept)); g_vm.mod = was; }
}
// a mod's words as the cards' texts are written: no prefix on a keyword, NL for a new line
std::string tidy(const std::string& t, char orb) {
    std::string o; for (size_t i = 0; i < t.size();) {
        if (t[i] == '\n') { o += " NL "; i++; continue; }
        if (!t.compare(i, 3, "[E]")) { o += '['; o += orb; o += ']'; i += 3; continue; }
        if ((i == 0 || t[i - 1] == ' ') && std::isalpha((unsigned char)t[i])) { size_t e = i; while (e < t.size() && (std::isalnum((unsigned char)t[e]) || t[e] == '_' || t[e] == '-')) e++; if (e + 1 < t.size() && t[e] == ':' && std::isalpha((unsigned char)t[e + 1])) { i = e + 1; continue; } }
        o += t[i++];
    }
    return o;
}
} // namespace

Combat& desk() { static std::unique_ptr<Combat> c; if (!c) { c = std::make_unique<Combat>(); c->rng = &deskRngs(); c->player.isPlayer = true; } return *c; }
void fightGone(Combat* c) { if (g_vm.c == c) g_vm.c = nullptr; for (auto& k : c->cardPool) g_vm.gone(k.get()); }

// from the mod's code: BaseMod.subscribe(this), .unsubscribe(this)
void subscribe(Obj* o, const char* iface, bool on) { if (!o || o->cls < 0) return; if (on) listen(modOfObj(o), o, iface, false); else unlisten(o, iface); }
void fightStarts() { for (size_t i = subs.size(); i-- > 0;) if (!subs[i].lasting) unlisten(subs[i].o, ""); }
// AbstractPotion.getPotency(): the potion's own number at this ascension, twice with Sacred Bark
int potionPotency(Obj* o) {
    Mod* m = modOfObj(o); const PotionDef* d = (const PotionDef*)o->p; int n = d ? d->potency : 0; Mod* was = g_vm.mod; g_vm.mod = m;
    const Method* me = m && o->cls >= 0 ? g_vm.find(o->cls, HOOK("AbstractPotion.getPotency"), "(I)I") : nullptr; g_vm.mod = was;
    if (me) n = g_vm.callMethod(m, me, o, {I(g_vm.c ? g_vm.c->ascension : 0)}).toI();
    return n * bark();
}
bool g_deckOpen = false; bool deckOpen() { return g_deckOpen; }

Val cardMod(VM& m, Val* a, int n, CardModOp op) {
    Card* k = cardOf(a[0]); if (!k) return op == CardModOp::List || op == CardModOp::ById ? Val::ob(m.alloc(K::List)) : I(0);
    const std::string id = n > 1 && a[1].obj() && a[1].o->kind == K::Str ? a[1].o->s : std::string();
    switch (op) {
    case CardModOp::Add: if (a[1].obj()) addMod(k, a[1].o); break;
    case CardModOp::Remove: removeMods(k, [&](Obj* x) { return x == a[1].obj() && (a[2].toI() || !inherent(x, k)); }); break;
    case CardModOp::RemoveById: removeMods(k, [&](Obj* x) { return identifier(x, k) == id && (a[2].toI() || !inherent(x, k)); }); break;
    case CardModOp::RemoveAll: removeMods(k, [&](Obj* x) { return a[1].toI() || !inherent(x, k); }); break;
    case CardModOp::Has: { bool is = false; eachMod(k, [&](Obj* x) { is |= identifier(x, k) == id; }); return I(is); }
    case CardModOp::ById: { Obj* l = m.alloc(K::List); Held keep(Val::ob(l)); eachMod(k, [&](Obj* x) { if (identifier(x, k) == id) l->f.push_back(Val::ob(x)); }); return Val::ob(l); }
    case CardModOp::List: if (Obj* l = listOn(k, true)) return Val::ob(l); return Val::ob(m.alloc(K::List));
    case CardModOp::Copy: if (Card* to = cardOf(a[1])) copyMods(k, to, a[2].toI(), a[3].toI(), a[4].toI()); break;
    case CardModOp::Modified: modified(k); break;
    }
    return {};
}

void installBaseMod() {
    basePotions = kPotionCount; allPotions.assign(kPotions, kPotions + kPotionCount); cardMods = false; potionAt_.clear();
    for (auto& mp : g_vm.mods) {
        Mod* m = mp.get(); for (auto& c : m->cls) cardMods |= !std::strcmp(c.game, "AbstractCardModifier");
        for (auto& c : m->cards) { const Const& k = m->k[c.fields]; for (size_t i = 0; i + 1 < k.l.size(); i += 2) c.modified |= !std::strcmp(m->str[k.l[i]], "cardmods"); }
        for (size_t i = 0; i < m->potions.size(); i++) { bool taken = std::strpbrk(m->potions[i].def.id, ",|=\n") != nullptr; for (auto& d : allPotions) taken |= !std::strcmp(d.id, m->potions[i].def.id); if (!taken) { allPotions.push_back(m->potions[i].def); potionAt_.push_back({m, (int)i}); } }
        Mod* was = g_vm.mod; g_vm.mod = m; for (auto& s : m->subs) listen(m, g_vm.kept(s.kept), s.key, true); g_vm.mod = was;
    }
    if (!potionAt_.empty()) { kPotions = allPotions.data(); kPotionCount = (int)allPotions.size(); }
    modsChanged(); setHooks();
}
void modsChanged() { potionAllowed = [](const PotionDef* d, PlayerClass c) { Mod* m; Mod::Potion* p = potionOf(d, &m); return !p || (m->on && (p->only < 0 || p->only == (int)c)); }; }
const Mod::Potion* modPotion(const PotionDef* d, Mod** m) { return potionOf(d, m); }

// ---- for the run's screens
void onRelicGet(Combat* c, const RelicDef* d) { if (!heard[RELIC_GET] || !d) return; InFight in(c); Mod* m; Obj* o = relicObjOf(d, m); if (!o) { o = g_vm.alloc(K::Relic); o->p = (void*)d; o->n = 9999; } tell(c, RELIC_GET, {Val::ob(o)}); }
void onPotionGet(Combat* c, const PotionDef* d) { if (!heard[POTION_GET] || !d) return; InFight in(c); tell(c, POTION_GET, {potionObj(d)}); }
void onRun(Combat* c, RunEvent e) {
    static const Ev k[] = {POST_BATTLE, START_ACT, START_GAME, PRE_START_GAME, DUNGEON, DEATH}; const Ev v = k[(int)e]; if (!heard[v]) return;
    InFight in(c); if (v == POST_BATTLE) tell(c, v, {dummy()}); else tell(c, v);
    if (!c) desk().actions.clear();
}
bool hearsRun() { for (int e : {POST_BATTLE, START_ACT, START_GAME, PRE_START_GAME, DUNGEON, DEATH, RELIC_GET, POTION_GET}) if (heard[e]) return true; return false; }
bool onCampfire(Combat* c) { bool ok = true; tell(c, CAMPFIRE, {}, [&](Sub& s) { ok &= g_vm.callMethod(s.m, s.me[CAMPFIRE], s.o, {}).toI() != 0; }); return ok; }
void deskDeck(const std::vector<std::pair<const CardDef*, int>>& deck) {
    Combat& d = desk(); for (auto& k : d.cardPool) g_vm.gone(k.get());
    d.masterDeck.clear(); d.cardPool.clear(); for (auto& e : deck) d.masterDeck.push_back(d.makeCard(e.first, e.second));
}
void startingDeck(PlayerClass cls, std::vector<std::pair<const CardDef*, int>>& deck) {
    if (!heard[START_DECK]) return;
    InFight in(nullptr); auto& pile = desk().masterDeck; const auto was = pile; pile.clear(); for (auto& d : deck) pile.push_back(desk().makeCard(d.first, d.second));
    g_deckOpen = true; tell(nullptr, START_DECK, {playerClass((int)cls), g_vm.wrap(K::Group, &pile)}); g_deckOpen = false;
    std::vector<std::pair<const CardDef*, int>> out; for (Card* k : pile) out.push_back({k->def, k->timesUpgraded});
    if (!out.empty()) deck = out;
    pile = was;
}
void startingRelics(PlayerClass cls, std::vector<std::string>& ids) {
    if (!heard[START_RELICS]) return;
    InFight in(nullptr); Obj* l = g_vm.alloc(K::List); Held keep(Val::ob(l)); for (auto& s : ids) l->f.push_back(g_vm.str(s));
    tell(nullptr, START_RELICS, {playerClass((int)cls), Val::ob(l)});
    ids.clear(); for (auto& v : l->f) if (v.obj() && v.o->kind == K::Str) ids.push_back(v.o->s);
}
std::vector<std::pair<std::string, std::string>> saved(const std::vector<const RelicDef*>& relics) {
    std::vector<std::pair<std::string, std::string>> out; InFight in(nullptr);
    savables(relics, [&](const std::string& key, Mod* m, Obj* o) { if (const Method* me = methodOf(m, o, HOOK("CustomSavable.onSave"))) { Val v = g_vm.callMethod(m, me, o, {}); std::string s; encode(v, s); out.push_back({key, s}); } });
    return out;
}
void loadSaved(const std::vector<const RelicDef*>& relics, const std::vector<std::pair<std::string, std::string>>& data) {
    InFight in(nullptr);
    savables(relics, [&](const std::string& key, Mod* m, Obj* o) { const Method* me = methodOf(m, o, HOOK("CustomSavable.onLoad")); if (me) for (auto& e : data) if (e.first == key) { size_t p = 0; Val v = decode(e.second, p); if (v.t != Val::Null) { Held keep(v); g_vm.callMethod(m, me, o, {v}); } } });
}

// ---- for what a card says
bool cardNumberOf(const std::string& key, const Card* k, int& value, int& base, bool& upgraded) {
    for (auto& mp : g_vm.mods) for (auto& v : mp->vars) if (key == v.key) {
        InFight in(g_vm.c); Mod* was = g_vm.mod; g_vm.mod = mp.get(); Obj* o = g_vm.kept(v.kept); g_vm.mod = was; const Val card = g_vm.wrapCard(const_cast<Card*>(k));
        auto ask = [&](const char* n, int none) { const Method* me = methodOf(mp.get(), o, n); return me ? g_vm.callMethod(mp.get(), me, o, {card}).toI() : none; };
        base = ask(HOOK("DynamicVariable.baseValue"), 0); value = ask(HOOK("DynamicVariable.isModified"), 0) ? ask(HOOK("DynamicVariable.value"), base) : base; upgraded = ask(HOOK("DynamicVariable.upgraded"), 0); return true;
    }
    return false;
}
std::string potionWords(const PotionDef* d, Combat* c) {
    Mod::Potion* p = potionOf(d); if (!p) return {};
    InFight in(c ? c : g_vm.c); Val o = potionObj(d); Val* v = field(o.o, "description"); return v && v->obj() && !v->o->s.empty() ? v->o->s : p->desc;
}
bool hasCardText(const Card* k) { if (!cardMods || !k) return false; Obj* l = listOn(const_cast<Card*>(k), false); return l && !l->f.empty(); }
std::string cardText(const Card* k, const std::string& was, bool name) {
    Card* c = const_cast<Card*>(k); InFight in(g_vm.c); Val t = g_vm.str(was); const Val card = g_vm.wrapCard(c); std::string now = was; bool any = false;
    eachMod(c, [&](Obj* m) { bool had; Held keep(t); Val r = modCall(m, name ? HOOK("AbstractCardModifier.modifyName") : HOOK("AbstractCardModifier.modifyDescription"), {t, card}, &had); if (had && r.obj() && r.o->kind == K::Str) { t = r; now = r.o->s; any = true; } });
    static const char kOrb[] = {'R', 'G', 'B', 'W', 'R', 'R'}; return !any || name ? now : tidy(now, kOrb[(int)k->def->color % 6]);
}
} // namespace sts::modding
