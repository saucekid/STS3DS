// A converted mod's cards, powers, actions and relics as the port's own. The names in HOOK(...) are the methods the port calls on
// them; tools/modconv/convert.py reads them to say which of a mod's overrides will never be called.
#include <algorithm>
#include <cstring>
#include "core/unlocks.h"
#include "modding/modding.h"
#include "modding/relichooks.h"

#define HOOK(name) (std::strrchr(name, '.') + 1)

namespace sts::modding {
namespace {
struct Pin { Obj* o; explicit Pin(Obj* x) : o(x) { o->pins++; } ~Pin() { o->pins--; } Pin(const Pin&) = delete; };
Val cre(Creature* c) { return g_vm.wrap(K::Creature, c); }
Val dummy() { return Val::ob(g_vm.alloc(K::Dummy)); }
Val dmgType(DamageType t) { static const char* const k[] = {"NORMAL", "THORNS", "HP_LOSS"}; return g_vm.enumOf("DamageType", k, 3, (int)t); }
Val info(const DamageInfo& i) { Obj* o = g_vm.alloc(K::Damage); o->info = i; return Val::ob(o); }

struct ModPower : Power {
    Mod* m; Obj* self; Pin pin;
    explicit ModPower(Obj* o) : m(g_vm.mod), self(o), pin(o) { g_vm.wraps[(Power*)this] = o; }
    ~ModPower() override { self->p = nullptr; auto it = g_vm.wraps.find((Power*)this); if (it != g_vm.wraps.end() && it->second == self) g_vm.wraps.erase(it); }
    const Method* has(const char* name) const { Mod* was = g_vm.mod; g_vm.mod = m; const Method* r = g_vm.findNamed(self->cls, name); g_vm.mod = was; return r; }
    bool go(Combat& c, const char* name, std::initializer_list<Val> a = {}, Val* out = nullptr) {
        const Method* me = has(name); if (!me) return false;
        g_vm.c = &c; Val r = g_vm.callMethod(m, me, self, a); if (out) *out = r; return true;
    }
    float num(const char* name, float d, DamageType t, const Card* k) { const Method* me = has(name); if (!me || !g_vm.c) return d; Val r = g_vm.callMethod(m, me, self, {Val::fl(d), dmgType(t), g_vm.wrapCard(const_cast<Card*>(k))}); return r.t == Val::F ? r.f : d; }
    int hit(Combat& c, const char* name, DamageInfo& i, int d) { const Method* me = has(name); if (!me) return d; g_vm.c = &c; Val in = info(i); in.o->pins++; Val r = g_vm.callMethod(m, me, self, {in, Val::in(d)}); i.output = in.o->info.output; in.o->pins--; return r.t == Val::I ? r.i : d; }
    void describe() { const Method* me = has("updateDescription"); if (me) g_vm.callMethod(m, me, self, {}); }

    void stackPower(Combat& c, int n) override { if (!go(c, HOOK("AbstractPower.stackPower"), {Val::in(n)})) Power::stackPower(c, n); describe(); }
    void reducePower(Combat& c, int n) override { if (!go(c, HOOK("AbstractPower.reducePower"), {Val::in(n)})) Power::reducePower(c, n); describe(); }
    float atDamageGive(float d, DamageType t, const Card* k) override { return num(HOOK("AbstractPower.atDamageGive"), d, t, k); }
    float atDamageFinalGive(float d, DamageType t, const Card* k) override { return num(HOOK("AbstractPower.atDamageFinalGive"), d, t, k); }
    float atDamageReceive(float d, DamageType t, const Card* k) override { return num(HOOK("AbstractPower.atDamageReceive"), d, t, k); }
    float atDamageFinalReceive(float d, DamageType t, const Card* k) override { return num(HOOK("AbstractPower.atDamageFinalReceive"), d, t, k); }
    float modifyBlock(float b, const Card* k) override { const Method* me = has(HOOK("AbstractPower.modifyBlock")); if (!me || !g_vm.c) return b; Val r = g_vm.callMethod(m, me, self, {Val::fl(b), g_vm.wrapCard(const_cast<Card*>(k))}); return r.t == Val::F ? r.f : b; }
    float modifyBlockLast(float b) override { const Method* me = has(HOOK("AbstractPower.modifyBlockLast")); if (!me || !g_vm.c) return b; Val r = g_vm.callMethod(m, me, self, {Val::fl(b)}); return r.t == Val::F ? r.f : b; }
    void atStartOfTurn(Combat& c) override { go(c, HOOK("AbstractPower.atStartOfTurn")); }
    void duringTurn(Combat& c) override { go(c, HOOK("AbstractPower.duringTurn")); }
    void atStartOfTurnPostDraw(Combat& c) override { go(c, HOOK("AbstractPower.atStartOfTurnPostDraw")); }
    void atEndOfTurnPreEndTurnCards(Combat& c, bool p) override { go(c, HOOK("AbstractPower.atEndOfTurnPreEndTurnCards"), {Val::in(p)}); }
    void atEndOfTurn(Combat& c, bool p) override { go(c, HOOK("AbstractPower.atEndOfTurn"), {Val::in(p)}); }
    void atEndOfRound(Combat& c) override { go(c, HOOK("AbstractPower.atEndOfRound")); }
    void onInitialApplication(Combat& c) override { go(c, HOOK("AbstractPower.onInitialApplication")); }
    void onRemove(Combat& c) override { go(c, HOOK("AbstractPower.onRemove")); }
    void onDeath(Combat& c) override { go(c, HOOK("AbstractPower.onDeath")); }
    int onAttacked(Combat& c, DamageInfo& i, int d) override { return hit(c, HOOK("AbstractPower.onAttacked"), i, d); }
    int onAttackedToChangeDamage(Combat& c, DamageInfo& i, int d) override { return hit(c, HOOK("AbstractPower.onAttackedToChangeDamage"), i, d); }
    int onAttackToChangeDamage(Combat& c, DamageInfo& i, int d) override { return hit(c, HOOK("AbstractPower.onAttackToChangeDamage"), i, d); }
    void wasHPLost(Combat& c, DamageInfo& i, int d) override { go(c, HOOK("AbstractPower.wasHPLost"), {info(i), Val::in(d)}); }
    int onLoseHp(Combat& c, int d) override { Val r; return go(c, HOOK("AbstractPower.onLoseHp"), {Val::in(d)}, &r) && r.t == Val::I ? r.i : d; }
    void onInflictDamage(Combat& c, DamageInfo& i, int d, Creature* t) override { go(c, HOOK("AbstractPower.onInflictDamage"), {info(i), Val::in(d), cre(t)}); }
    void onAttack(Combat& c, DamageInfo& i, int d, Creature* t) override { go(c, HOOK("AbstractPower.onAttack"), {info(i), Val::in(d), cre(t)}); }
    void onCardDraw(Combat& c, Card& k) override { g_vm.c = &c; go(c, HOOK("AbstractPower.onCardDraw"), {g_vm.wrapCard(&k)}); }
    bool canPlayCard(const Card& k) override { const Method* me = has(HOOK("AbstractPower.canPlayCard")); return !me || !g_vm.c || g_vm.callMethod(m, me, self, {g_vm.wrapCard(const_cast<Card*>(&k))}).toI(); }
    void onUseCard(Combat& c, Card& k) override { g_vm.c = &c; go(c, HOOK("AbstractPower.onUseCard"), {g_vm.wrapCard(&k), dummy()}); }
    void onAfterUseCard(Combat& c, Card& k) override { g_vm.c = &c; go(c, HOOK("AbstractPower.onAfterUseCard"), {g_vm.wrapCard(&k), dummy()}); }
    void onAfterCardPlayed(Combat& c, Card& k) override { g_vm.c = &c; go(c, HOOK("AbstractPower.onAfterCardPlayed"), {g_vm.wrapCard(&k)}); }
    void onChangeStance(Combat& c, Stance was, Stance now) override { g_vm.c = &c; go(c, HOOK("AbstractPower.onChangeStance"), {stanceVal(g_vm, (int)was), stanceVal(g_vm, (int)now)}); }
    void onSpecificTrigger(Combat& c) override { go(c, HOOK("AbstractPower.onSpecificTrigger")); }
    void onExhaust(Combat& c, Card& k) override { g_vm.c = &c; go(c, HOOK("AbstractPower.onExhaust"), {g_vm.wrapCard(&k)}); }
    void onGainedBlock(Combat& c, float b) override { go(c, HOOK("AbstractPower.onGainedBlock"), {Val::fl(b)}); }
    void onApplyPower(Combat& c, const Power& p, Creature* t, Creature* s) override { go(c, HOOK("AbstractPower.onApplyPower"), {g_vm.wrap(K::Power, const_cast<Power*>(&p)), cre(t), cre(s)}); }
    void onEnergyRecharge(Combat& c) override { go(c, HOOK("AbstractPower.onEnergyRecharge")); }
    void onVictory(Combat& c) override { go(c, HOOK("AbstractPower.onVictory")); }
    void onScry(Combat& c) override { go(c, HOOK("AbstractPower.onScry")); }
};

struct ModAction : Action {
    Mod* m; Obj* self; Pin pin;
    explicit ModAction(Obj* o) : m(g_vm.mod), self(o), pin(o) {}
    ~ModAction() override { self->p = nullptr; }
    // AbstractGameAction.update is called every frame until isDone; time stands still here, so each call is the next one's
    void update(Combat& c) override {
        g_vm.c = &c; Mod* was = g_vm.mod; g_vm.mod = m; const Method* me = g_vm.findNamed(self->cls, HOOK("AbstractGameAction.update")); g_vm.mod = was;
        for (int i = 0; i < 60 && !isDone && me && self; i++) { const size_t e = g_vm.errors.size(); g_vm.callMethod(m, me, self, {}); if (g_vm.errors.size() != e) break; }
        isDone = true;
    }
};

// ---- cards: one function for all of them, the class found by the card
const Method* cardMethod(Combat& c, Card& k, const char* name, Mod*& m, Obj*& self) {
    m = modOfCard(k.def); if (!m) return nullptr;
    g_vm.c = &c; self = g_vm.wrapCard(&k).o; Mod* was = g_vm.mod; g_vm.mod = m; const Method* me = g_vm.findNamed(self->cls, name); g_vm.mod = was; return me;
}
Val cardCall(Combat& c, Card& k, const char* name, std::initializer_list<Val> a, bool* had = nullptr) { Mod* m; Obj* o; const Method* me = cardMethod(c, k, name, m, o); if (had) *had = me; return me ? g_vm.callMethod(m, me, o, a) : Val(); }
void cardUse(Combat& c, Card& k, Monster* t) { g_vm.c = &c; cardCall(c, k, HOOK("AbstractCard.use"), {cre(&c.player), cre(t)}); }
bool cardCanUse(Combat& c, const Card& k, Monster* t) { g_vm.c = &c; bool had; Val r = cardCall(c, const_cast<Card&>(k), HOOK("AbstractCard.canUse"), {cre(&c.player), cre(t)}, &had); return had ? r.toI() != 0 : const_cast<Card&>(k).canUseBase(c, t); }
void cardApply(Combat& c, Card& k) { bool had; cardCall(c, k, HOOK("AbstractCard.applyPowers"), {}, &had); if (!had) k.applyPowersBase(c); }
void cardCalc(Combat& c, Card& k, Monster* t) { g_vm.c = &c; bool had; cardCall(c, k, HOOK("AbstractCard.calculateCardDamage"), {cre(t)}, &had); if (!had) k.calculateCardDamageBase(c, t); }
void cardExhaust(Combat& c, Card& k) { cardCall(c, k, HOOK("AbstractCard.triggerOnExhaust"), {}); }
void cardDiscard(Combat& c, Card& k) { cardCall(c, k, HOOK("AbstractCard.triggerOnManualDiscard"), {}); }
void cardDrawn(Combat& c, Card& k) { cardCall(c, k, HOOK("AbstractCard.triggerWhenDrawn"), {}); }
void cardRetained(Combat& c, Card& k) { cardCall(c, k, HOOK("AbstractCard.onRetained"), {}); }
void cardToDiscard(Combat& c, Card& k) { cardCall(c, k, HOOK("AbstractCard.onMoveToDiscard"), {}); }
void cardStance(Combat& c, Card& k) { cardCall(c, k, HOOK("AbstractCard.triggerExhaustedCardsOnStanceChange"), {stanceVal(g_vm, (int)c.stance)}); }
void cardScry(Combat& c, Card& k) { cardCall(c, k, HOOK("AbstractCard.triggerOnScry"), {}); }
void cardHurt(Combat& c, Card& k) { cardCall(c, k, HOOK("AbstractCard.tookDamage"), {}); }
void cardOther(Combat& c, Card& k, Card& p) { g_vm.c = &c; cardCall(c, k, HOOK("AbstractCard.triggerOnCardPlayed"), {g_vm.wrapCard(&p)}); }

// ---- relics
Obj* relicObj(Combat& c, int slot, Mod*& m) { g_vm.c = &c; Obj* o = relicObjOf(c.relics[slot], m); if (o) o->n = slot; return o; }
bool relicCall(Combat& c, int s, const char* name, std::initializer_list<Val> a, Val* out = nullptr) {
    Mod* m; Obj* o = relicObj(c, s, m); if (!o) return false;
    Mod* was = g_vm.mod; g_vm.mod = m; const Method* me = g_vm.findNamed(o->cls, name); g_vm.mod = was; if (!me) return false;
    Val r = g_vm.callMethod(m, me, o, a); if (out) *out = r; return true;
}
Val cardVal(Combat& c, const Card& k) { g_vm.c = &c; return g_vm.wrapCard(const_cast<Card*>(&k)); }
#define R0(f, name) h.f = [](Combat& c, int s) { relicCall(c, s, HOOK("AbstractRelic." name), {}); }
int relicHit(Combat& c, int s, const char* name, DamageInfo& i, int d) { g_vm.c = &c; Val in = info(i), r; in.o->pins++; const bool had = relicCall(c, s, name, {in, Val::in(d)}, &r); i.output = in.o->info.output; in.o->pins--; return had && r.t == Val::I ? r.i : d; }
} // namespace

Obj* relicObjOf(const RelicDef* d, Mod*& m) {
    int i = 0; m = modOfRelic(d, &i); if (!m) return nullptr;
    int slot = 9999; if (g_vm.c) for (size_t q = 0; q < g_vm.c->relics.size(); q++) if (g_vm.c->relics[q] == d) { slot = (int)q; break; }
    auto it = g_vm.wraps.find(d); if (it != g_vm.wraps.end()) { it->second->n = slot; return it->second; }
    Mod* was = g_vm.mod; g_vm.mod = m; Val t = g_vm.literal(m->relics[i].fields); g_vm.mod = was;
    t.o->kind = K::Relic; t.o->cls = m->relics[i].cls; t.o->n = slot; t.o->mod = m; t.o->p = (void*)d; g_vm.wraps[d] = t.o; return t.o;
}
RelicHooks relicHooks() {
    RelicHooks h;
    R0(preDraw, "atBattleStartPreDraw"); R0(battleStart, "atBattleStart"); R0(victory, "onVictory"); R0(preBattle, "atPreBattle"); R0(turnStart, "atTurnStart"); R0(endTurn, "onPlayerEndTurn"); R0(bloodied, "onBloodied"); R0(notBloodied, "onNotBloodied");
    R0(usePotion, "onUsePotion"); R0(manualDiscard, "onManualDiscard"); R0(postDraw, "atTurnStartPostDraw"); R0(refreshHand, "onRefreshHand"); R0(shuffle, "onShuffle");
    h.gainedBlock = [](Combat& c, int s) { relicCall(c, s, HOOK("AbstractRelic.onPlayerGainedBlock"), {Val::fl((float)c.player.currentBlock)}); };
    h.useCard = [](Combat& c, int s, Card& k) { relicCall(c, s, HOOK("AbstractRelic.onUseCard"), {cardVal(c, k), dummy()}); };
    h.playCard = [](Combat& c, int s, Card& k) { relicCall(c, s, HOOK("AbstractRelic.onPlayCard"), {cardVal(c, k), Val()}); };
    h.exhaust = [](Combat& c, int s, Card& k) { relicCall(c, s, HOOK("AbstractRelic.onExhaust"), {cardVal(c, k)}); };
    h.hpLost = [](Combat& c, int s, int d) { relicCall(c, s, HOOK("AbstractRelic.wasHPLost"), {Val::in(d)}); };
    h.attackChange = [](Combat& c, int s, DamageInfo& i, int d) { return relicHit(c, s, HOOK("AbstractRelic.onAttackToChangeDamage"), i, d); };
    h.attacked = [](Combat& c, int s, DamageInfo& i, int d) { return relicHit(c, s, HOOK("AbstractRelic.onAttacked"), i, d); };
    h.canPlay = [](Combat& c, int s, const Card& k) { Val r; return !relicCall(c, s, HOOK("AbstractRelic.canPlay"), {cardVal(c, k)}, &r) || r.toI() != 0; };
    h.heal = [](Combat& c, int s, int n) { Val r; return relicCall(c, s, HOOK("AbstractRelic.onPlayerHeal"), {Val::in(n)}, &r) ? r.toI() : n; };
    h.loseHpLast = [](Combat& c, int s, int n) { Val r; return relicCall(c, s, HOOK("AbstractRelic.onLoseHpLast"), {Val::in(n)}, &r) ? r.toI() : n; };
    h.spawn = [](Combat& c, int s, Monster& m) { g_vm.c = &c; relicCall(c, s, HOOK("AbstractRelic.onSpawnMonster"), {cre(&m)}); };
    h.monsterDeath = [](Combat& c, int s, Monster& m) { g_vm.c = &c; relicCall(c, s, HOOK("AbstractRelic.onMonsterDeath"), {cre(&m)}); };
    h.blockBroken = [](Combat& c, int s, Monster& m) { g_vm.c = &c; relicCall(c, s, HOOK("AbstractRelic.onBlockBroken"), {cre(&m)}); };
    h.damageModify = [](Combat& c, int s, float d, const Card& k) { Val r; return relicCall(c, s, HOOK("AbstractRelic.atDamageModify"), {Val::fl(d), cardVal(c, k)}, &r) && r.t == Val::F ? r.f : d; };
    return h;
}
int relicCounterOf(const RelicDef* d) { int i = 0; Mod* m = modOfRelic(d, &i); return m ? m->relics[i].counter : -1; }

int relicEnergyOf(const RelicDef* d) { int i = 0; Mod* m = modOfRelic(d, &i); return m ? m->relics[i].energy : 0; }
int relicHandOf(const RelicDef* d) { int i = 0; Mod* m = modOfRelic(d, &i); return m ? m->relics[i].hand : 0; }

std::unique_ptr<Power> newModPower(VM&, Obj* self) { return std::make_unique<ModPower>(self); }
ActionPtr newModAction(VM&, Obj* self) { return std::make_unique<ModAction>(self); }
bool powerText(const Power& p, std::string& name, std::string& desc, std::string& img) {
    auto it = g_vm.wraps.find(&p); if (it == g_vm.wraps.end() || it->second->kind != K::Power || it->second->cls < 0) return false;   // (no RTTI on the 3DS)
    auto* mp = static_cast<const ModPower*>(&p);
    for (auto& e : mp->self->x) if (e.second.obj() && e.second.o->kind == K::Str) { if (e.first == "name") name = e.second.o->s; if (e.first == "description") desc = e.second.o->s; }
    for (auto& i : mp->m->powers) if (i.cls == mp->self->cls) { img = mp->m->dir + "/" + i.img; if (name.empty()) name = i.name; }
    return true;
}

// ---- the tables. Every installed mod's cards and relics are in them from the start, so that a pointer into them lasts; whether a
// mod is on only decides what the pools hold
namespace {
std::vector<CardDef> allCards; std::vector<RelicDef> allRelics; std::vector<UpgradeOp> allUps; std::vector<int16_t> order;
std::vector<std::pair<Mod*, int>> cardAt, relicAt;       // past the game's own
int baseCards = 0, baseRelics = 0; const int16_t* baseOrder = nullptr; int baseOrderCount = 0;
}
Mod* modOfCard(const CardDef* d, int* i) { const int k = baseCards ? (int)(d - allCards.data()) - baseCards : -1; if (!d || k < 0 || k >= (int)cardAt.size()) return nullptr; if (i) *i = cardAt[k].second; return cardAt[k].first; }
Mod* modOfRelic(const RelicDef* d, int* i) { const int k = baseCards ? (int)(d - allRelics.data()) - baseRelics : -1; if (!d || k < 0 || k >= (int)relicAt.size()) return nullptr; if (i) *i = relicAt[k].second; return relicAt[k].first; }
int ownRelics() { return baseCards ? baseRelics : kRelicDefCount; }
bool relicOn(const RelicDef* d) { Mod* m = modOfRelic(d); return !m || m->on; }
void applyMods() {
    if (!baseCards) return;
    order.assign(baseOrder, baseOrder + baseOrderCount);
    for (size_t i = 0; i < cardAt.size(); i++) if (cardAt[i].first->on && cardAt[i].first->cards[cardAt[i].second].pool) order.push_back((int16_t)(baseCards + i));
    kCardLibraryOrder = order.data(); kCardLibraryOrderCount = (int)order.size(); bumpUnlockEpoch(); modsChanged();
}
void installMods(std::vector<std::unique_ptr<Mod>> mods) {     // once, before anything keeps a pointer into the tables
    if (baseCards || mods.empty()) return;
    powerGone = [](const Power* p) { g_vm.gone(p); }; combatGone = fightGone;
    baseCards = kCardDefCount; baseRelics = kRelicDefCount; baseOrder = kCardLibraryOrder; baseOrderCount = kCardLibraryOrderCount;
    allCards.assign(kCardDefs, kCardDefs + kCardDefCount); allRelics.assign(kRelicDefs, kRelicDefs + kRelicDefCount); allUps.assign(kUpgradeOps, kUpgradeOps + kUpgradeOpCount);
    for (auto& mp : mods) {
        Mod* m = mp.get();
        for (size_t i = 0; i < m->cards.size(); i++) {
            bool taken = std::strpbrk(m->cards[i].def.id, ",|=\n") != nullptr; for (auto& d : allCards) taken |= !std::strcmp(d.id, m->cards[i].def.id);
            if (taken || allCards.size() > 30000) { g_vm.errors.push_back(m->name + ": a card named " + m->cards[i].def.id + " is there already, or can't be saved"); continue; }
            CardDef d = m->cards[i].def; d.upFirst = (uint16_t)(d.upFirst + allUps.size()); allCards.push_back(d); cardAt.push_back({m, (int)i});
        }
        allUps.insert(allUps.end(), m->ups.begin(), m->ups.end());
        for (size_t i = 0; i < m->relics.size(); i++) { bool taken = false; for (auto& d : allRelics) taken |= !std::strcmp(d.id, m->relics[i].def.id); if (!taken) { allRelics.push_back(m->relics[i].def); relicAt.push_back({m, (int)i}); } }
        g_vm.mods.push_back(std::move(mp));
    }
    kCardDefs = allCards.data(); kCardDefCount = (int)allCards.size(); kRelicDefs = allRelics.data(); kRelicDefCount = (int)allRelics.size(); kUpgradeOps = allUps.data();
    for (size_t i = 0; i < cardAt.size(); i++) {
        const char* id = allCards[baseCards + i].id; registerCardUse(id, cardUse);
        Mod* m = cardAt[i].first; const int cls = m->cards[cardAt[i].second].cls; Mod* was = g_vm.mod; g_vm.mod = m; auto has = [&](const char* n) { return g_vm.findNamed(cls, n) != nullptr; };
        CardHooks h; if (has("applyPowers")) h.applyInstead = cardApply; if (has("calculateCardDamage")) h.calcInstead = cardCalc; if (has("canUse")) h.canUseInstead = cardCanUse;
        if (has("triggerOnExhaust")) h.triggerOnExhaust = cardExhaust; if (has("triggerOnManualDiscard")) h.triggerOnManualDiscard = cardDiscard; if (has("triggerWhenDrawn")) h.triggerWhenDrawn = cardDrawn; if (has("onRetained")) h.onRetained = cardRetained;
        if (has("onMoveToDiscard")) h.onMoveToDiscard = cardToDiscard; if (has("triggerExhaustedCardsOnStanceChange")) h.onStanceChange = cardStance;
        if (has("triggerOnScry")) h.triggerOnScry = cardScry; if (has("tookDamage")) h.tookDamage = cardHurt; if (has("triggerOnCardPlayed")) h.triggerOnCardPlayed = cardOther;
        g_vm.mod = was; registerCardHooks(id, h);
    }
    installBaseMod(); applyMods();
}
// the mods' relics start afresh: their own fields lasted the run
void newRun() { for (auto it = g_vm.wraps.begin(); it != g_vm.wraps.end();) if (it->second->kind == K::Relic) it = g_vm.wraps.erase(it); else ++it; }
} // namespace sts::modding
