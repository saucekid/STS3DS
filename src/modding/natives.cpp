// What the game's and Java's own methods and fields do for a mod's code. tools/modconv/convert.py reads the keys of these tables
// (the quoted names before a comma) to tell which cards it can convert: a method missing here leaves its card out.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include "core/character.h"
#include "modding/vm.h"

namespace sts::modding {
Creature* creatureOf(const Val& v) { Obj* o = v.obj(); return o && o->kind == K::Creature ? (Creature*)o->p : nullptr; }
Card* cardOf(const Val& v) { Obj* o = v.obj(); return o && o->kind == K::Card ? (Card*)o->p : nullptr; }
Power* powerOf(const Val& v) { Obj* o = v.obj(); return o && o->kind == K::Power ? (Power*)o->p : nullptr; }
namespace {
Monster* monsterOf(const Val& v) { Creature* c = creatureOf(v); return c && !c->isPlayer ? (Monster*)c : nullptr; }
const std::string& strOf(const Val& v) { static const std::string none; Obj* o = v.obj(); return o && (o->kind == K::Str || o->kind == K::Enum) ? o->s : none; }
#define ARGS VM& m, Val* a, int n
#define NATIVE [](ARGS) -> Val
Val I(int v) { return Val::in(v); }

const char* const kTypes[] = {"ATTACK", "SKILL", "POWER", "STATUS", "CURSE"};
const char* const kColors[] = {"RED", "GREEN", "BLUE", "PURPLE", "COLORLESS", "CURSE"};
const char* const kRarities[] = {"BASIC", "SPECIAL", "COMMON", "UNCOMMON", "RARE", "CURSE"};
const char* const kTargets[] = {"ENEMY", "ALL_ENEMY", "SELF", "NONE", "SELF_AND_ENEMY", "ALL"};
const char* const kDamage[] = {"NORMAL", "THORNS", "HP_LOSS"};
const char* const kPower[] = {"BUFF", "DEBUFF"};
const char* const kIntents[] = {"ATTACK", "ATTACK_BUFF", "ATTACK_DEBUFF", "ATTACK_DEFEND", "BUFF", "DEBUFF", "STRONG_DEBUFF", "DEFEND", "DEFEND_DEBUFF", "DEFEND_BUFF", "ESCAPE", "MAGIC", "NONE", "SLEEP", "STUN", "UNKNOWN", "DEBUG"};
const char* const kEffects[] = {"BLUNT_LIGHT", "BLUNT_HEAVY", "SLASH_DIAGONAL", "SMASH", "SLASH_HEAVY", "SLASH_HORIZONTAL", "SLASH_VERTICAL", "NONE", "FIRE", "POISON", "SHIELD", "LIGHTNING"};
const char* const kStances[] = {"Neutral", "Wrath", "Calm", "Divinity"};
template <size_t N> Val en(VM& m, const char* type, const char* const (&names)[N], int i) { return m.enumOf(type, names, N, i); }
template <size_t N> int of(const char* const (&names)[N], const Val& v, int none) { const std::string& s = strOf(v); const size_t d = s.rfind('.'); for (size_t i = 0; i < N; i++) if (!s.compare(d == std::string::npos ? 0 : d + 1, std::string::npos, names[i])) return (int)i; return none; }
bool isEnum(const Val& v, const char* type) { Obj* o = v.obj(); return o && o->kind == K::Enum && !o->s.compare(0, std::strlen(type), type); }
AttackEffect fxOf(const Val* a, int n) { for (int i = 1; i < n; i++) if (isEnum(a[i], "AttackEffect.")) return (AttackEffect)of(kEffects, a[i], 7); return AttackEffect::None; }
// the i-th whole number among the arguments (booleans are numbers too)
int num(const Val* a, int n, int i, int none = 0) { for (int q = 1; q < n; q++) if (a[q].t == Val::I && i-- == 0) return a[q].i; return none; }
Creature* who(const Val* a, int n, int i) { for (int q = 1; q < n; q++) if (creatureOf(a[q]) && i-- == 0) return creatureOf(a[q]); return nullptr; }

Obj* listOf(VM& m) { return m.alloc(K::List); }
Val cards(VM& m, const std::vector<Card*>& v) { Obj* l = listOf(m); for (Card* k : v) l->f.push_back(m.wrapCard(k)); return Val::ob(l); }
Val group(VM& m, std::vector<Card*>& v) { return m.wrap(K::Group, &v); }
std::vector<Card*>* pile(const Val& v) { Obj* o = v.obj(); return o && o->kind == K::Group ? (std::vector<Card*>*)o->p : nullptr; }
// a pile's `group` is the pile: what is done to that list is done to it. The deck only as it is first put together (the rest of the game keeps its own count of it)
std::vector<Card*>* open(VM& m, std::vector<Card*>* p) { if (p && m.c && p == &m.c->masterDeck && !deckOpen()) { m.raise("the deck can only be changed as a run starts"); return nullptr; } return p; }
std::vector<Card*>* behind(VM& m, Obj* o) { if (o->kind != K::List || !o->p || !m.c) return nullptr; for (auto* p : {&m.c->hand, &m.c->drawPile, &m.c->discardPile, &m.c->exhaustPile, &m.c->limbo, &m.c->masterDeck}) if (p == o->p) return open(m, p); return nullptr; }
struct Live {                                     // around a change to a list
    Obj* o; std::vector<Card*>* p;
    Live(VM& m, const Val& v) : o(v.o), p(behind(m, v.o)) { if (p) { o->f.clear(); for (Card* k : *p) o->f.push_back(m.wrapCard(k)); } }
    ~Live() { if (p) { p->clear(); for (auto& x : o->f) if (Card* k = cardOf(x)) p->push_back(k); } }
};
Val powerVal(VM& m, Power* p) { return p ? m.wrap(K::Power, p) : Val(); }
Val extra(Obj* o, const char* k) { for (auto& e : o->x) if (e.first == k) return e.second; return {}; }
void setExtra(Obj* o, const char* k, Val v) { for (auto& e : o->x) if (e.first == k) { e.second = v; return; } o->x.push_back({k, v}); }

// `new XxxAction(...)`: the object takes the port's action, until it is queued
Val act(const Val& self, ActionPtr p) { if (Obj* o = self.obj()) { o->kind = K::Action; o->action = std::move(p); o->p = o->action.get(); } return {}; }
Val pow(const Val& self, std::unique_ptr<Power> p) { if (Obj* o = self.obj()) { o->kind = K::Power; o->power = std::move(p); o->p = o->power.get(); g_vm.wraps[o->p] = o; } return {}; }
ActionPtr take(const Val& v) { Obj* o = v.obj(); return o ? std::move(o->action) : nullptr; }
Val queue(VM& m, const Val& v, bool top) { if (ActionPtr p = take(v)) { if (top) m.c->addToTop(std::move(p)); else m.c->addToBottom(std::move(p)); } return {}; }
DamageInfo infoOf(const Val& v) { Obj* o = v.obj(); return o && o->kind == K::Damage ? o->info : DamageInfo(); }
const DamageInfo* infoIn(const Val* a, int n) { for (int i = 1; i < n; i++) if (a[i].obj() && a[i].o->kind == K::Damage) return &a[i].o->info; return nullptr; }
#define ON_COMBAT if (!m.c) return {}

bool isList(const Val& v) { return v.obj() && v.o->kind == K::List; }
bool same(const Val& x, const Val& y) { if (x.obj() && y.obj()) return x.o == y.o || (x.o->kind == K::Str && y.o->kind == K::Str && x.o->s == y.o->s); if (x.t == Val::Null || y.t == Val::Null) return x.t == y.t; if (x.obj() || y.obj()) return false; return x.toF() == y.toF(); }
Val sub(VM& m, const Val& list, const Val& fn, bool keep) { Obj* l = listOf(m); if (isList(list)) for (size_t i = 0; i < list.o->f.size(); i++) { Val x = list.o->f[i], r = m.callLambda(fn.obj(), &x, 1); if (!m.thrown.empty()) break; if (!keep) l->f.push_back(r); else if (r.toI()) l->f.push_back(x); } return Val::ob(l); }
int matches(VM& m, const Val& list, const Val& fn) { int k = 0; if (isList(list)) for (size_t i = 0; i < list.o->f.size(); i++) { Val x = list.o->f[i]; k += m.callLambda(fn.obj(), &x, 1).toI() != 0; if (!m.thrown.empty()) break; } return k; }

Val flash(VM& m, Obj* o) {
    if (m.c && o && o->kind == K::Power && o->p) powerFlash(*m.c, *(Power*)o->p);
    if (m.c && o && o->kind == K::Relic) m.c->log(CombatEvent::RelicFlash, &m.c->player, o->n);
    return {};
}
Val red(ARGS, const char* id) { (void)m; return pow(a[0], makeRedPower(id, who(a, n, 0), num(a, n, 0, -1))); }
#define RED(id) NATIVE { return red(m, a, n, id); }

struct Fn { const char* key; Native fn; };
const Fn kFns[] = {
    // ---- java.lang, java.util
    {"Object.<init>", NATIVE { return {}; }}, {"Object.equals", NATIVE { return I(same(a[0], a[1])); }}, {"Object.hashCode", NATIVE { return I((int)(intptr_t)a[0].obj()); }}, {"Object.toString", NATIVE { return m.str(text(m, a[0])); }},
    {"String.equals", NATIVE { return I(same(a[0], a[1])); }}, {"String.length", NATIVE { return I((int)strOf(a[0]).size()); }}, {"String.isEmpty", NATIVE { return I(strOf(a[0]).empty()); }},
    {"String.contains", NATIVE { return I(strOf(a[0]).find(strOf(a[1])) != std::string::npos); }}, {"String.startsWith", NATIVE { return I(!strOf(a[0]).compare(0, strOf(a[1]).size(), strOf(a[1]))); }},
    {"String.valueOf", NATIVE { return m.str(text(m, a[0])); }}, {"String.valueOf:Z", NATIVE { return m.str(text(m, a[0], 'Z')); }}, {"String.valueOf:C", NATIVE { return m.str(text(m, a[0], 'C')); }}, {"Class.getSimpleName", NATIVE { return m.str(a[0].o->s); }},
    {"SoundMaster.play", NATIVE { ON_COMBAT; m.c->log(CombatEvent::Sfx, nullptr, 0, strOf(a[1])); return {}; }}, {"SoundMaster.playV", NATIVE { ON_COMBAT; m.c->log(CombatEvent::Sfx, nullptr, 0, strOf(a[1])); return {}; }}, {"String.toString", NATIVE { return a[0]; }}, {"String.hashCode", NATIVE { return I(javaStringHash(strOf(a[0]).c_str())); }},
    {"String.replace", NATIVE { std::string s = strOf(a[0]); const std::string f = text(m, a[1], a[1].t == Val::I ? 'C' : 0), t = text(m, a[2], a[2].t == Val::I ? 'C' : 0); if (!f.empty()) for (size_t p = 0; (p = s.find(f, p)) != std::string::npos; p += t.size()) s.replace(p, f.size(), t); return m.str(s); }},
    {"String.concat", NATIVE { return m.str(strOf(a[0]) + strOf(a[1])); }},
    {"StringBuilder.<init>", NATIVE { a[0].o->kind = K::Str; a[0].o->s = n > 1 && a[1].obj() ? strOf(a[1]) : ""; return {}; }}, {"StringBuilder.append", NATIVE { a[0].o->s += text(m, a[1]); return a[0]; }},
    {"StringBuilder.append:Z", NATIVE { a[0].o->s += text(m, a[1], 'Z'); return a[0]; }}, {"StringBuilder.append:C", NATIVE { a[0].o->s += text(m, a[1], 'C'); return a[0]; }},
    {"StringBuilder.toString", NATIVE { return m.str(a[0].o->s); }}, {"StringBuilder.length", NATIVE { return I((int)a[0].o->s.size()); }},
    {"Integer.valueOf", NATIVE { return a[0]; }}, {"Integer.intValue", NATIVE { return a[0]; }}, {"Integer.toString", NATIVE { return m.str(text(m, a[0])); }}, {"Integer.max", NATIVE { return I(std::max(a[0].toI(), a[1].toI())); }}, {"Integer.min", NATIVE { return I(std::min(a[0].toI(), a[1].toI())); }},
    {"Boolean.valueOf", NATIVE { return a[0]; }}, {"Boolean.booleanValue", NATIVE { return a[0]; }}, {"Float.valueOf", NATIVE { return a[0]; }}, {"Float.floatValue", NATIVE { return a[0]; }},
    {"Math.max", NATIVE { return a[0].t == Val::I ? I(std::max<int>(a[0].i, a[1].toI())) : a[0].t == Val::D ? Val::db(std::max(a[0].d, a[1].d)) : Val::fl(std::max(a[0].toF(), a[1].toF())); }},
    {"Math.min", NATIVE { return a[0].t == Val::I ? I(std::min<int>(a[0].i, a[1].toI())) : a[0].t == Val::D ? Val::db(std::min(a[0].d, a[1].d)) : Val::fl(std::min(a[0].toF(), a[1].toF())); }},
    {"Math.abs", NATIVE { return a[0].t == Val::I ? I(std::abs(a[0].i)) : a[0].t == Val::D ? Val::db(std::fabs(a[0].d)) : Val::fl(std::fabs(a[0].toF())); }},
    {"Math.floor", NATIVE { return Val::db(std::floor(a[0].d)); }}, {"Math.ceil", NATIVE { return Val::db(std::ceil(a[0].d)); }}, {"Math.pow", NATIVE { return Val::db(std::pow(a[0].d, a[1].d)); }}, {"Math.sqrt", NATIVE { return Val::db(std::sqrt(a[0].d)); }},
    {"Math.round", NATIVE { return a[0].t == Val::D ? Val::lo((int64_t)std::floor(a[0].d + 0.5)) : I((int)std::floor(a[0].toF() + 0.5f)); }},
    {"MathUtils.floor", NATIVE { return I(gdxFloor(a[0].toF())); }}, {"MathUtils.ceil", NATIVE { return I((int)std::ceil(a[0].toF())); }}, {"MathUtils.round", NATIVE { return I((int)std::floor(a[0].toF() + 0.5f)); }},
    {"Enum.ordinal", NATIVE { return I(a[0].o->n); }}, {"Enum.name", NATIVE { const std::string& s = strOf(a[0]); return m.str(s.substr(s.rfind('.') + 1)); }}, {"Enum.equals", NATIVE { return I(same(a[0], a[1])); }},
    {"ArrayList.<init>", NATIVE { a[0].o->kind = K::List; if (n > 1 && isList(a[1])) a[0].o->f = a[1].o->f; return {}; }}, {"ArrayList.size", NATIVE { return I((int)a[0].o->f.size()); }}, {"ArrayList.isEmpty", NATIVE { return I(a[0].o->f.empty()); }},
    {"ArrayList.get", NATIVE { const int i = a[1].toI(); if (i < 0 || i >= (int)a[0].o->f.size()) { m.raise("index " + std::to_string(i)); return {}; } return a[0].o->f[i]; }},
    {"ArrayList.set", NATIVE { Live live(m, a[0]); const int i = a[1].toI(); if (i >= 0 && i < (int)a[0].o->f.size()) std::swap(a[0].o->f[i], a[2]); else m.raise("index"); return a[2]; }},
    {"ArrayList.add", NATIVE { Live live(m, a[0]); auto& f = a[0].o->f; if (f.size() > 20000) { m.raise("list too long"); return {}; } if (n == 3) { const int i = a[1].toI(); if (i < 0 || i > (int)f.size()) m.raise("index"); else f.insert(f.begin() + i, a[2]); } else f.push_back(a[1]); return I(1); }},
    {"ArrayList.addAll", NATIVE { Live live(m, a[0]); if (isList(a[1])) { const auto v = a[1].o->f; a[0].o->f.insert(a[0].o->f.end(), v.begin(), v.end()); } return I(1); }}, {"ArrayList.clear", NATIVE { Live live(m, a[0]); a[0].o->f.clear(); return {}; }},
    {"ArrayList.contains", NATIVE { for (auto& x : a[0].o->f) if (same(x, a[1])) return I(1); return I(0); }}, {"ArrayList.indexOf", NATIVE { for (size_t i = 0; i < a[0].o->f.size(); i++) if (same(a[0].o->f[i], a[1])) return I((int)i); return I(-1); }},
    {"ArrayList.remove", NATIVE { Live live(m, a[0]); auto& f = a[0].o->f; if (a[1].t == Val::I) { if (a[1].i < 0 || a[1].i >= (int)f.size()) { m.raise("index"); return {}; } Val v = f[a[1].i]; f.erase(f.begin() + a[1].i); return v; } for (size_t i = 0; i < f.size(); i++) if (same(f[i], a[1])) { f.erase(f.begin() + i); return I(1); } return I(0); }},
    {"ArrayList.iterator", NATIVE { Obj* o = m.alloc(K::Iter); o->f.push_back(a[0]); return Val::ob(o); }}, {"Iterator.hasNext", NATIVE { return I(!a[0].o->f.empty() && a[0].o->n < (int)a[0].o->f[0].o->f.size()); }},
    {"Iterator.next", NATIVE { auto& f = a[0].o->f[0].o->f; if (a[0].o->n >= (int)f.size()) { m.raise("no more"); return {}; } return f[a[0].o->n++]; }},
    {"Iterator.remove", NATIVE { Live live(m, a[0].o->f[0]); auto& f = a[0].o->f[0].o->f; if (a[0].o->n > 0 && a[0].o->n <= (int)f.size()) f.erase(f.begin() + --a[0].o->n); return {}; }},
    {"ArrayList.forEach", NATIVE { matches(m, a[0], a[1]); return {}; }}, {"ArrayList.removeIf", NATIVE { Live live(m, a[0]); Obj* keep = listOf(m); for (size_t i = 0; i < a[0].o->f.size(); i++) { Val x = a[0].o->f[i]; if (!m.callLambda(a[1].obj(), &x, 1).toI()) keep->f.push_back(x); } const bool any = keep->f.size() != a[0].o->f.size(); a[0].o->f = keep->f; return I(any); }},
    {"ArrayList.stream", NATIVE { Obj* l = listOf(m); l->f = a[0].o->f; return Val::ob(l); }}, {"Arrays.asList", NATIVE { Obj* l = listOf(m); if (isList(a[0])) l->f = a[0].o->f; return Val::ob(l); }},
    {"Stream.filter", NATIVE { return sub(m, a[0], a[1], true); }}, {"Stream.map", NATIVE { return sub(m, a[0], a[1], false); }}, {"Stream.mapToInt", NATIVE { return sub(m, a[0], a[1], false); }}, {"Stream.count", NATIVE { return Val::lo((int64_t)a[0].o->f.size()); }},
    {"Stream.anyMatch", NATIVE { return I(matches(m, a[0], a[1]) > 0); }}, {"Stream.allMatch", NATIVE { return I(matches(m, a[0], a[1]) == (int)a[0].o->f.size()); }}, {"Stream.noneMatch", NATIVE { return I(!matches(m, a[0], a[1])); }}, {"Stream.forEach", NATIVE { matches(m, a[0], a[1]); return {}; }},
    {"Stream.sum", NATIVE { int s = 0; for (auto& x : a[0].o->f) s += x.toI(); return I(s); }}, {"Stream.collect", NATIVE { return a[0]; }}, {"Collectors.toList", NATIVE { return {}; }}, {"Collectors.toCollection", NATIVE { return {}; }},
    // ---- cards
    {"AbstractCard.addToBot", NATIVE { ON_COMBAT; return queue(m, a[1], false); }}, {"AbstractCard.addToTop", NATIVE { ON_COMBAT; return queue(m, a[1], true); }},
    {"AbstractCard.hasTag", NATIVE { Card* k = cardOf(a[0]); const std::string& t = strOf(a[1]); const Val own = a[0].obj() ? extra(a[0].o, "tags") : Val(); if (isList(own)) for (auto& x : own.o->f) if (same(x, a[1])) return I(1); return I(k && ((t == "CardTags.STRIKE" && (k->flags & CF_TAG_STRIKE)) || (t == "CardTags.STARTER_STRIKE" && (k->flags & CF_TAG_STARTER_STRIKE)) || (t == "CardTags.STARTER_DEFEND" && (k->flags & CF_TAG_STARTER_DEFEND)) || (t == "CardTags.HEALING" && (k->flags & CF_TAG_HEALING)))); }},
    {"AbstractCard.makeCopy", NATIVE { ON_COMBAT; Card* k = cardOf(a[0]); return k ? m.wrapCard(m.c->makeCard(k->def)) : Val(); }}, {"AbstractCard.makeStatEquivalentCopy", NATIVE { ON_COMBAT; Card* k = cardOf(a[0]); return k ? m.wrapCard(m.c->makeStatEquivalentCopy(*k)) : Val(); }},
    {"AbstractCard.makeSameInstanceOf", NATIVE { ON_COMBAT; Card* k = cardOf(a[0]); return k ? m.wrapCard(m.c->makeStatEquivalentCopy(*k)) : Val(); }},
    {"AbstractCard.upgrade", NATIVE { if (Card* k = cardOf(a[0])) if (k->canUpgrade()) k->upgrade(); return {}; }}, {"AbstractCard.canUpgrade", NATIVE { Card* k = cardOf(a[0]); return I(k && k->canUpgrade()); }},
    {"AbstractCard.setCostForTurn", NATIVE { if (Card* k = cardOf(a[0])) k->setCostForTurn(a[1].toI()); return {}; }}, {"AbstractCard.updateCost", NATIVE { if (Card* k = cardOf(a[0])) k->updateCost(a[1].toI()); return {}; }}, {"AbstractCard.modifyCostForCombat", NATIVE { if (Card* k = cardOf(a[0])) modifyCostForCombat(*k, a[1].toI()); return {}; }},
    {"AbstractCard.applyPowers", NATIVE { ON_COMBAT; if (Card* k = cardOf(a[0])) { if (modOfCard(k->def)) k->applyPowersBase(*m.c); else k->applyPowers(*m.c); } return {}; }}, {"AbstractCard.calculateCardDamage", NATIVE { ON_COMBAT; if (Card* k = cardOf(a[0])) { if (modOfCard(k->def)) k->calculateCardDamageBase(*m.c, monsterOf(a[1])); else k->calculateCardDamage(*m.c, monsterOf(a[1])); } return {}; }},
    {"AbstractCard.canUse", NATIVE { ON_COMBAT; Card* k = cardOf(a[0]); Monster* t = n > 2 ? monsterOf(a[2]) : nullptr; return I(k && (modOfCard(k->def) ? k->canUseBase(*m.c, t) : k->canUse(*m.c, t))); }}, {"AbstractCard.hasEnoughEnergy", NATIVE { ON_COMBAT; Card* k = cardOf(a[0]); return I(k && k->hasEnoughEnergy(*m.c)); }},
    {"AbstractCard.isInAutoplay", NATIVE { Card* k = cardOf(a[0]); return I(k && k->isInAutoplay); }}, {"AbstractCard.resetAttributes", NATIVE { if (Card* k = cardOf(a[0])) k->resetAttributes(); return {}; }},
    {"AbstractCard.upgradeDamage", NATIVE { if (Card* k = cardOf(a[0])) k->baseDamage += a[1].toI(); return {}; }}, {"AbstractCard.upgradeBlock", NATIVE { if (Card* k = cardOf(a[0])) k->baseBlock += a[1].toI(); return {}; }}, {"AbstractCard.upgradeMagicNumber", NATIVE { if (Card* k = cardOf(a[0])) k->magicNumber = k->baseMagicNumber += a[1].toI(); return {}; }},
    {"AbstractCard.initializeDescription", NATIVE { return {}; }}, {"AbstractCard.flash", NATIVE { return {}; }}, {"AbstractCard.superFlash", NATIVE { return {}; }}, {"AbstractCard.triggerOnExhaust", NATIVE { return {}; }}, {"AbstractCard.triggerWhenDrawn", NATIVE { return {}; }},
    {"AbstractCard.triggerOnManualDiscard", NATIVE { return {}; }}, {"AbstractCard.triggerOnGlowCheck", NATIVE { return {}; }}, {"AbstractCard.onRetained", NATIVE { return {}; }}, {"AbstractCard.triggerOnCardPlayed", NATIVE { return {}; }}, {"AbstractCard.onMoveToDiscard", NATIVE { return {}; }},
    {"CardGroup.size", NATIVE { auto* p = pile(a[0]); return I(p ? (int)p->size() : 0); }}, {"CardGroup.isEmpty", NATIVE { auto* p = pile(a[0]); return I(!p || p->empty()); }}, {"CardGroup.contains", NATIVE { auto* p = pile(a[0]); return I(p && std::find(p->begin(), p->end(), cardOf(a[1])) != p->end()); }},
    {"CardGroup.getTopCard", NATIVE { auto* p = pile(a[0]); return p && !p->empty() ? m.wrapCard(p->back()) : Val(); }}, {"CardGroup.getBottomCard", NATIVE { auto* p = pile(a[0]); return p && !p->empty() ? m.wrapCard(p->front()) : Val(); }},
    {"CardGroup.getRandomCard", NATIVE { ON_COMBAT; auto* p = pile(a[0]); return p && !p->empty() ? m.wrapCard((*p)[m.c->rng->cardRandomRng.random((int32_t)p->size() - 1)]) : Val(); }},
    {"CardGroup.moveToExhaustPile", NATIVE { ON_COMBAT; auto* p = pile(a[0]); Card* k = cardOf(a[1]); if (p && k) { auto it = std::find(p->begin(), p->end(), k); if (it != p->end()) { p->erase(it); m.c->moveToExhaustPile(k); } } return {}; }},
    {"CardGroup.moveToDiscardPile", NATIVE { ON_COMBAT; auto* p = pile(a[0]); Card* k = cardOf(a[1]); if (p && k) { auto it = std::find(p->begin(), p->end(), k); if (it != p->end()) { p->erase(it); m.c->moveToDiscardPile(k); } } return {}; }},
    {"CardGroup.addToTop", NATIVE { if (auto* p = open(m, pile(a[0]))) if (Card* k = cardOf(a[1])) p->push_back(k); return {}; }}, {"CardGroup.addToBottom", NATIVE { if (auto* p = open(m, pile(a[0]))) if (Card* k = cardOf(a[1])) p->insert(p->begin(), k); return {}; }},
    {"CardGroup.removeCard", NATIVE { auto* p = open(m, pile(a[0])); if (!p) return I(0); Card* k = cardOf(a[1]); const std::string& id = strOf(a[1]); for (size_t i = 0; i < p->size(); i++) if (k ? (*p)[i] == k : id == (*p)[i]->def->id) { p->erase(p->begin() + i); return I(1); } return I(0); }},
    {"CardGroup.clear", NATIVE { if (auto* p = open(m, pile(a[0]))) p->clear(); return {}; }}, {"CardGroup.findCardById", NATIVE { if (auto* p = pile(a[0])) for (Card* k : *p) if (strOf(a[1]) == k->def->id) return m.wrapCard(k); return {}; }},
    {"CardLibrary.getCopy", NATIVE { ON_COMBAT; const CardDef* d = findCardDef(strOf(a[0]).c_str()); return d ? m.wrapCard(m.c->makeCard(d, n > 1 ? a[1].toI() : 0)) : Val(); }}, {"CardLibrary.getCard", NATIVE { ON_COMBAT; const CardDef* d = findCardDef(strOf(a[n - 1]).c_str()); return d ? m.wrapCard(m.c->makeCard(d)) : Val(); }},
    // ---- BaseMod (basemod.cpp)
    {"BaseMod.subscribe", NATIVE { subscribe(a[0].obj(), n > 1 && a[1].obj() ? a[1].o->s.c_str() : "", true); return {}; }}, {"BaseMod.unsubscribe", NATIVE { subscribe(a[0].obj(), n > 1 && a[1].obj() ? a[1].o->s.c_str() : "", false); return {}; }}, {"BaseMod.unsubscribeLater", NATIVE { subscribe(a[0].obj(), "", false); return {}; }},
    {"CardModifierManager.addModifier", NATIVE { return cardMod(m, a, n, CardModOp::Add); }}, {"CardModifierManager.removeSpecificModifier", NATIVE { return cardMod(m, a, n, CardModOp::Remove); }}, {"CardModifierManager.removeModifiersById", NATIVE { return cardMod(m, a, n, CardModOp::RemoveById); }},
    {"CardModifierManager.removeAllModifiers", NATIVE { return cardMod(m, a, n, CardModOp::RemoveAll); }}, {"CardModifierManager.hasModifier", NATIVE { return cardMod(m, a, n, CardModOp::Has); }}, {"CardModifierManager.getModifiers", NATIVE { return cardMod(m, a, n, CardModOp::ById); }},
    {"CardModifierManager.modifiers", NATIVE { return cardMod(m, a, n, CardModOp::List); }}, {"CardModifierManager.copyModifiers", NATIVE { return cardMod(m, a, n, CardModOp::Copy); }}, {"CardModifierManager.onCardModified", NATIVE { return cardMod(m, a, n, CardModOp::Modified); }},
    // what the overrides of a modifier, a potion and a card number call on the class above them
    {"AbstractCardModifier.<init>", NATIVE { return {}; }}, {"AbstractCardModifier.addToBot", NATIVE { ON_COMBAT; return queue(m, a[1], false); }}, {"AbstractCardModifier.addToTop", NATIVE { ON_COMBAT; return queue(m, a[1], true); }}, {"AbstractCardModifier.identifier", NATIVE { return m.str(""); }},
    {"AbstractCardModifier.modifyBaseDamage", NATIVE { return a[1]; }}, {"AbstractCardModifier.modifyDamage", NATIVE { return a[1]; }}, {"AbstractCardModifier.modifyDamageFinal", NATIVE { return a[1]; }}, {"AbstractCardModifier.modifyBaseBlock", NATIVE { return a[1]; }}, {"AbstractCardModifier.modifyBlock", NATIVE { return a[1]; }},
    {"AbstractCardModifier.modifyBlockFinal", NATIVE { return a[1]; }}, {"AbstractCardModifier.modifyBaseMagic", NATIVE { return a[1]; }}, {"AbstractCardModifier.modifyDescription", NATIVE { return a[1]; }}, {"AbstractCardModifier.modifyName", NATIVE { return a[1]; }},
    {"AbstractCardModifier.shouldApply", NATIVE { return I(1); }}, {"AbstractCardModifier.canPlayCard", NATIVE { return I(1); }}, {"AbstractCardModifier.isInherent", NATIVE { return I(0); }}, {"AbstractCardModifier.removeOnCardPlayed", NATIVE { return I(0); }}, {"AbstractCardModifier.removeAtEndOfTurn", NATIVE { return I(0); }}, {"AbstractCardModifier.onBattleStart", NATIVE { return I(0); }},
    {"AbstractCardModifier.onUse", NATIVE { return {}; }}, {"AbstractCardModifier.onDrawn", NATIVE { return {}; }}, {"AbstractCardModifier.onExhausted", NATIVE { return {}; }}, {"AbstractCardModifier.onRetained", NATIVE { return {}; }}, {"AbstractCardModifier.onInitialApplication", NATIVE { return {}; }}, {"AbstractCardModifier.onRemove", NATIVE { return {}; }},
    {"AbstractCardModifier.onApplyPowers", NATIVE { return {}; }}, {"AbstractCardModifier.onCalculateCardDamage", NATIVE { return {}; }}, {"AbstractCardModifier.atEndOfTurn", NATIVE { return {}; }}, {"AbstractCardModifier.onOtherCardPlayed", NATIVE { return {}; }}, {"AbstractCardModifier.onCardModified", NATIVE { return {}; }},
    {"DynamicVariable.<init>", NATIVE { return {}; }}, {"AbstractPotion.<init>", NATIVE { return {}; }}, {"AbstractPotion.initializeData", NATIVE { return {}; }}, {"AbstractPotion.getPotency", NATIVE { return I(potionPotency(a[0].o)); }}, {"AbstractPotion.addToBot", NATIVE { ON_COMBAT; return queue(m, a[1], false); }}, {"AbstractPotion.addToTop", NATIVE { ON_COMBAT; return queue(m, a[1], true); }},
    {"AbstractPotion.canUse", NATIVE { return I(m.c && a[0].o->p && m.c->inCombat && !m.c->turnHasEnded && m.c->outcome() == Combat::Outcome::Ongoing); }},
    {"CardGroup.applyPowers", NATIVE { ON_COMBAT; m.c->handApplyPowers(); return {}; }}, {"CardGroup.glowCheck", NATIVE { return {}; }}, {"CardGroup.refreshHandLayout", NATIVE { return {}; }},
    // ---- creatures
    {"AbstractCreature.hasPower", NATIVE { Creature* c = creatureOf(a[0]); return I(c && c->hasPower(strOf(a[1]).c_str())); }}, {"AbstractCreature.getPower", NATIVE { Creature* c = creatureOf(a[0]); return c ? powerVal(m, c->getPower(strOf(a[1]).c_str())) : Val(); }},
    {"AbstractCreature.isDeadOrEscaped", NATIVE { Creature* c = creatureOf(a[0]); return I(!c || c->isDeadOrEscaped()); }}, {"AbstractCreature.isDying", NATIVE { Creature* c = creatureOf(a[0]); return I(!c || c->isDying); }},
    {"AbstractCreature.damage", NATIVE { ON_COMBAT; Creature* c = creatureOf(a[0]); DamageInfo i = infoOf(a[1]); if (c) c->damage(*m.c, i); return {}; }}, {"AbstractCreature.heal", NATIVE { ON_COMBAT; if (Creature* c = creatureOf(a[0])) c->heal(*m.c, a[1].toI()); return {}; }},
    {"AbstractCreature.addBlock", NATIVE { ON_COMBAT; if (Creature* c = creatureOf(a[0])) c->addBlock(*m.c, a[1].toI()); return {}; }}, {"AbstractCreature.loseBlock", NATIVE { if (Creature* c = creatureOf(a[0])) { if (n > 1) c->loseBlock(a[1].toI()); else c->loseBlock(); } return {}; }},
    {"GameActionManager.clearPostCombatActions", NATIVE { ON_COMBAT; m.c->clearPostCombatActions(); return {}; }}, {"AbstractPlayer.loseEnergy", NATIVE { ON_COMBAT; m.c->energy = std::max(0, m.c->energy - a[1].toI()); return {}; }},
    {"GetAllInBattleInstances.get", NATIVE { ON_COMBAT; Obj* l = listOf(m); for (auto* g : {&m.c->hand, &m.c->drawPile, &m.c->discardPile, &m.c->exhaustPile, &m.c->limbo}) for (Card* k : *g) if ((int)k->uuid == a[0].toI()) l->f.push_back(m.wrapCard(k)); return Val::ob(l); }},
    {"AbstractPlayer.getRelic", NATIVE { ON_COMBAT; const int s = m.c->relicSlot(strOf(a[1]).c_str()); if (s < 0) return {}; const RelicDef* d = m.c->relics[s]; auto it = m.wraps.find(d); if (it != m.wraps.end()) { it->second->n = s; return Val::ob(it->second); } Obj* o = m.alloc(K::Relic); o->n = s; o->p = (void*)d; return Val::ob(o); }},
    {"AbstractPlayer.hasRelic", NATIVE { ON_COMBAT; return I(m.c->hasRelic(strOf(a[1]).c_str())); }}, {"AbstractPlayer.gainGold", NATIVE { ON_COMBAT; gainGold(*m.c, a[1].toI(), nullptr); return {}; }}, {"AbstractPlayer.gainEnergy", NATIVE { ON_COMBAT; m.c->energy = std::min(999, m.c->energy + a[1].toI()); return {}; }},
    {"AbstractPlayer.draw", NATIVE { ON_COMBAT; for (int i = n > 1 ? a[1].toI() : 1; i-- > 0 && m.c->hand.size() < 10 && !m.c->drawPile.empty();) m.c->drawOne(); return {}; }}, {"AbstractPlayer.useFastAttackAnimation", NATIVE { return {}; }}, {"AbstractPlayer.useJumpAnimation", NATIVE { return {}; }},
    {"AbstractMonster.getIntentDmg", NATIVE { Monster* k = monsterOf(a[0]); return I(k ? k->intentDmg : -1); }}, {"AbstractMonster.getIntentBaseDmg", NATIVE { Monster* k = monsterOf(a[0]); return I(k ? k->move.baseDamage : -1); }}, {"AbstractMonster.applyPowers", NATIVE { ON_COMBAT; if (Monster* k = monsterOf(a[0])) k->applyPowers(*m.c); return {}; }},
    {"MonsterGroup.areMonstersBasicallyDead", NATIVE { ON_COMBAT; return I(m.c->areMonstersBasicallyDead()); }}, {"MonsterGroup.areMonstersDead", NATIVE { ON_COMBAT; return I(m.c->areMonstersBasicallyDead()); }},
    {"MonsterGroup.getRandomMonster", NATIVE { ON_COMBAT; return m.wrap(K::Creature, (Creature*)m.c->randomMonster(m.c->rng->cardRandomRng)); }},
    // ---- the dungeon
    {"AbstractDungeon.getMonsters", NATIVE { return Val::ob(m.alloc(K::Dummy)); }}, {"AbstractDungeon.getCurrRoom", NATIVE { return Val::ob(m.alloc(K::Dummy)); }}, {"AbstractDungeon.onModifyPower", NATIVE { ON_COMBAT; m.c->onModifyPower(); return {}; }},
    {"AbstractDungeon.getRandomMonster", NATIVE { ON_COMBAT; return m.wrap(K::Creature, (Creature*)m.c->randomMonster(m.c->rng->cardRandomRng)); }},
    {"AbstractDungeon.returnTrulyRandomCardInCombat", NATIVE { ON_COMBAT; const bool any = n < 1 || !a[0].obj(); const CardDef* d = trulyRandomCardInCombat(*m.c, any ? CardType::Attack : (CardType)of(kTypes, a[0], 0), any); return d ? m.wrapCard(m.c->makeCard(d)) : Val(); }},
    {"AbstractDungeon.returnTrulyRandomColorlessCardInCombat", NATIVE { ON_COMBAT; const CardDef* d = trulyRandomColorlessCardInCombat(*m.c); return d ? m.wrapCard(m.c->makeCard(d)) : Val(); }},
    {"GameActionManager.addToBottom", NATIVE { ON_COMBAT; return queue(m, a[1], false); }}, {"GameActionManager.addToTop", NATIVE { ON_COMBAT; return queue(m, a[1], true); }}, {"GameActionManager.addToTurnStart", NATIVE { ON_COMBAT; if (ActionPtr p = take(a[1])) m.c->addToTurnStart(std::move(p)); return {}; }},
    {"EnergyManager.use", NATIVE { ON_COMBAT; m.c->energy = std::max(0, m.c->energy - a[1].toI()); return {}; }}, {"EnergyPanel.getCurrentEnergy", NATIVE { return I(m.c ? m.c->energy : 0); }}, {"EnergyPanel.useEnergy", NATIVE { ON_COMBAT; m.c->energy = std::max(0, m.c->energy - a[0].toI()); return {}; }}, {"EnergyPanel.addEnergy", NATIVE { ON_COMBAT; m.c->energy = std::min(999, m.c->energy + a[0].toI()); return {}; }},
    {"Random.random", NATIVE { StsRandom* r = a[0].obj() ? (StsRandom*)a[0].o->p : nullptr; if (!r) return I(0); if (n == 1) return Val::fl(r->random()); if (a[1].t == Val::F) return Val::fl(n > 2 ? r->randomF(a[1].f, a[2].toF()) : r->randomF(a[1].f)); return I(n > 2 ? r->random((int32_t)a[1].toI(), (int32_t)a[2].toI()) : r->random((int32_t)a[1].toI())); }},
    {"Random.randomBoolean", NATIVE { StsRandom* r = a[0].obj() ? (StsRandom*)a[0].o->p : nullptr; return I(r && (n > 1 ? r->randomBoolean(a[1].toF()) : r->randomBoolean())); }},
    {"DamageInfo.<init>", NATIVE { Obj* o = a[0].o; o->kind = K::Damage; o->info = DamageInfo(creatureOf(a[1]), a[2].toI(), n > 3 ? (DamageType)of(kDamage, a[3], 0) : DamageType::Normal); return {}; }},
    {"DamageInfo.applyPowers", NATIVE { ON_COMBAT; a[0].o->info.applyPowers(*m.c, creatureOf(a[1]), creatureOf(a[2])); return {}; }},
    // DamageInfo.createDamageMatrix(base[, pure]): a number for each monster, the player's powers and its own on it
    {"DamageInfo.createDamageMatrix", NATIVE { Obj* l = listOf(m); if (m.c) for (auto& mo : m.c->monsters) { DamageInfo i(&m.c->player, a[0].toI(), DamageType::Normal); if (n < 2 || !a[1].toI()) i.applyPowers(*m.c, &m.c->player, mo.get()); l->f.push_back(I(i.output)); } return Val::ob(l); }},
    // ---- powers
    {"AbstractPower.<init>", NATIVE { return {}; }}, {"AbstractPower.addToBot", NATIVE { ON_COMBAT; return queue(m, a[1], false); }}, {"AbstractPower.addToTop", NATIVE { ON_COMBAT; return queue(m, a[1], true); }}, {"AbstractPower.flash", NATIVE { return flash(m, a[0].obj()); }}, {"AbstractPower.flashWithoutSound", NATIVE { if (m.c && powerOf(a[0])) powerFlash(*m.c, *powerOf(a[0]), false); return {}; }},
    {"AbstractPower.updateDescription", NATIVE { return {}; }}, {"AbstractPower.loadRegion", NATIVE { return {}; }}, {"AbstractPower.playApplyPowerSfx", NATIVE { return {}; }}, {"AbstractPower.onInitialApplication", NATIVE { return {}; }}, {"AbstractPower.onRemove", NATIVE { return {}; }}, {"AbstractPower.atStartOfTurn", NATIVE { return {}; }}, {"AbstractPower.atEndOfTurn", NATIVE { return {}; }},
    {"AbstractPower.stackPower", NATIVE { if (Power* p = powerOf(a[0])) if (p->amount != -1) p->amount += a[1].toI(); return {}; }}, {"AbstractPower.reducePower", NATIVE { if (Power* p = powerOf(a[0])) p->amount = std::max(0, p->amount - a[1].toI()); return {}; }},
    {"StrengthPower.<init>", NATIVE { return pow(a[0], makeStrength(who(a, n, 0), num(a, n, 0))); }}, {"DexterityPower.<init>", NATIVE { return pow(a[0], makeDexterity(who(a, n, 0), num(a, n, 0))); }}, {"FocusPower.<init>", NATIVE { return pow(a[0], makeFocus(who(a, n, 0), num(a, n, 0))); }},
    {"VulnerablePower.<init>", NATIVE { ON_COMBAT; return pow(a[0], makeVulnerable(*m.c, who(a, n, 0), num(a, n, 0), num(a, n, 1))); }}, {"WeakPower.<init>", NATIVE { return pow(a[0], makeWeak(who(a, n, 0), num(a, n, 0), num(a, n, 1))); }}, {"FrailPower.<init>", NATIVE { return pow(a[0], makeFrail(who(a, n, 0), num(a, n, 0), num(a, n, 1))); }},
    {"ArtifactPower.<init>", NATIVE { return pow(a[0], makeArtifact(who(a, n, 0), num(a, n, 0))); }}, {"MetallicizePower.<init>", NATIVE { return pow(a[0], makeMetallicize(who(a, n, 0), num(a, n, 0))); }}, {"PoisonPower.<init>", NATIVE { return pow(a[0], makePoison(who(a, n, 0), who(a, n, 1), num(a, n, 0))); }},
    {"RitualPower.<init>", NATIVE { return pow(a[0], makeRitual(who(a, n, 0), num(a, n, 0), num(a, n, 1))); }}, {"NextTurnBlockPower.<init>", NATIVE { return pow(a[0], makeNextTurnBlock(who(a, n, 0), num(a, n, 0))); }}, {"EnergizedPower.<init>", NATIVE { return pow(a[0], makeEnergized(who(a, n, 0), num(a, n, 0))); }}, {"DrawCardNextTurnPower.<init>", NATIVE { return pow(a[0], makeDrawCardNextTurn(who(a, n, 0), num(a, n, 0))); }},
    {"NoBlockPower.<init>", NATIVE { ON_COMBAT; return pow(a[0], makeNoBlock(*m.c, who(a, n, 0), num(a, n, 0), num(a, n, 1))); }}, {"MantraPower.<init>", NATIVE { ON_COMBAT; return pow(a[0], makeMantra(*m.c, who(a, n, 0), num(a, n, 0))); }},
    {"IntangiblePlayerPower.<init>", RED("IntangiblePlayer")}, {"BufferPower.<init>", RED("Buffer")}, {"GainStrengthPower.<init>", RED("Shackled")}, {"PlatedArmorPower.<init>", RED("Plated Armor")}, {"RegenPower.<init>", RED("Regeneration")}, {"DuplicationPower.<init>", RED("DuplicationPower")},
    {"LoseDexterityPower.<init>", RED("DexLoss")}, {"BerserkPower.<init>", RED("Berserk")}, {"BrutalityPower.<init>", RED("Brutality")}, {"FireBreathingPower.<init>", RED("Fire Breathing")}, {"CorruptionPower.<init>", RED("Corruption")},
    {"BarricadePower.<init>", RED("Barricade")}, {"NoDrawPower.<init>", RED("No Draw")}, {"DemonFormPower.<init>", RED("Demon Form")}, {"LoseStrengthPower.<init>", RED("Flex")}, {"JuggernautPower.<init>", RED("Juggernaut")}, {"RagePower.<init>", RED("Rage")}, {"RupturePower.<init>", RED("Rupture")},
    {"FeelNoPainPower.<init>", RED("Feel No Pain")}, {"DarkEmbracePower.<init>", RED("Dark Embrace")}, {"EvolvePower.<init>", RED("Evolve")}, {"DoubleTapPower.<init>", RED("Double Tap")}, {"FlameBarrierPower.<init>", RED("Flame Barrier")}, {"VigorPower.<init>", RED("Vigor")}, {"ThornsPower.<init>", RED("Thorns")},
    // ---- actions
    {"AbstractGameAction.<init>", NATIVE { return {}; }}, {"AbstractGameAction.addToBot", NATIVE { ON_COMBAT; return queue(m, a[1], false); }}, {"AbstractGameAction.addToTop", NATIVE { ON_COMBAT; return queue(m, a[1], true); }},
    {"AbstractGameAction.setValues", NATIVE { if (Obj* o = a[0].obj()) if (Action* p = (Action*)o->p) { p->target = creatureOf(a[1]); if (a[2].obj() && a[2].o->kind == K::Damage) { p->source = a[2].o->info.owner; p->amount = a[2].o->info.output; } else p->source = creatureOf(a[2]); if (n > 3) p->amount = a[3].toI(); } return {}; }},
    {"AbstractGameAction.tickDuration", NATIVE { if (Obj* o = a[0].obj()) { setExtra(o, "duration", Val::fl(-1)); if (o->p) ((Action*)o->p)->isDone = true; } return {}; }},   // an action takes one step here: it ends with it
    {"AbstractGameAction.isDeadOrEscaped", NATIVE { Creature* c = creatureOf(a[1]); return I(!c || c->isDeadOrEscaped()); }}, {"AbstractGameAction.shouldCancelAction", NATIVE { Action* p = (Action*)a[0].o->p; return I(!p || !p->target || p->target->isDeadOrEscaped() || (p->source && p->source->isDying)); }},
    {"DamageAction.<init>", NATIVE { const DamageInfo* i = infoIn(a, n); return act(a[0], i && who(a, n, 0) ? damageAction(who(a, n, 0), *i, fxOf(a, n)) : nullptr); }}, {"PummelDamageAction.<init>", NATIVE { const DamageInfo* i = infoIn(a, n); return act(a[0], i && who(a, n, 0) ? damageAction(who(a, n, 0), *i, AttackEffect::BluntLight) : nullptr); }},
    {"DamageAllEnemiesAction.<init>", NATIVE { std::vector<int> d; DamageType t = DamageType::Normal; for (int i = 1; i < n; i++) { if (isList(a[i])) for (auto& x : a[i].o->f) d.push_back(x.toI()); if (isEnum(a[i], "DamageType.")) t = (DamageType)of(kDamage, a[i], 0); }
        if (d.empty() && m.c) d.assign(m.c->monsters.size(), num(a, n, 0)); return act(a[0], damageAllEnemiesAction(who(a, n, 0), d, t, fxOf(a, n))); }},
    {"DamageRandomEnemyAction.<init>", NATIVE { const DamageInfo* i = infoIn(a, n); return act(a[0], i ? damageRandomEnemyAction(*i, fxOf(a, n)) : nullptr); }},
    // AttackDamageRandomEnemyAction(card, effect): a random enemy, the card's damage worked out on it
    {"AttackDamageRandomEnemyAction.<init>", NATIVE { Card* k = cardOf(a[1]); const AttackEffect fx = fxOf(a, n); return act(a[0], k ? lambdaAction([k, fx](Combat& c) { if (Monster* t = c.randomMonster(c.rng->cardRandomRng)) { k->calculateCardDamage(c, t); c.addToTop(damageAction(t, DamageInfo(&c.player, k->damage, k->damageTypeForTurn), fx)); } }) : nullptr); }},
    {"GainBlockAction.<init>", NATIVE { Creature* t = who(a, n, 0); return act(a[0], t ? gainBlockAction(t, who(a, n, 1) ? who(a, n, 1) : t, num(a, n, 0)) : nullptr); }}, {"LoseBlockAction.<init>", NATIVE { return act(a[0], who(a, n, 0) ? loseBlockAction(who(a, n, 0), num(a, n, 0)) : nullptr); }}, {"RemoveAllBlockAction.<init>", NATIVE { return act(a[0], who(a, n, 0) ? loseBlockAction(who(a, n, 0), 9999) : nullptr); }},
    {"ApplyPowerAction.<init>", NATIVE { ON_COMBAT; Obj* p = nullptr; for (int i = 1; i < n; i++) if (a[i].obj() && a[i].o->kind == K::Power) p = a[i].o; Creature* t = creatureOf(a[1]); if (!p || !p->power || !t) return act(a[0], nullptr); const int amt = num(a, n, 0, p->power->amount); return act(a[0], applyPowerAction(*m.c, t, creatureOf(a[2]), std::move(p->power), amt)); }},
    {"ReducePowerAction.<init>", NATIVE { Power* p = powerOf(a[3]); const std::string id = p ? p->id : strOf(a[3]); Creature *t = creatureOf(a[1]), *s = creatureOf(a[2]); const int k = a[4].toI(); return act(a[0], lambdaAction([=](Combat& c) { c.addToTop(reducePowerAction(t, s, id.c_str(), k)); }, ActionType::ReducePower)); }},
    {"RemoveSpecificPowerAction.<init>", NATIVE { Power* p = powerOf(a[3]); const std::string id = p ? p->id : strOf(a[3]); Creature *t = creatureOf(a[1]), *s = creatureOf(a[2]); return act(a[0], lambdaAction([=](Combat& c) { if (Power* q = t ? t->getPower(id.c_str()) : nullptr) { const std::string keep = q->id; c.addToTop(removeSpecificPowerAction(t, s, keep.c_str())); } }, ActionType::ReducePower)); }},
    {"DrawCardAction.<init>", NATIVE { ON_COMBAT; return act(a[0], drawCardAction(*m.c, num(a, n, 0))); }}, {"GainEnergyAction.<init>", NATIVE { return act(a[0], gainEnergyAction(num(a, n, 0))); }}, {"LoseHPAction.<init>", NATIVE { Creature* t = who(a, n, 0); return act(a[0], t ? loseHpAction(t, who(a, n, 1), num(a, n, 0)) : nullptr); }},
    {"HealAction.<init>", NATIVE { Creature* t = who(a, n, 0); const int k = num(a, n, 0); return act(a[0], t ? lambdaAction([t, k](Combat& c) { t->heal(c, k); }, ActionType::Heal) : nullptr); }},
    {"DiscardAction.<init>", NATIVE { return act(a[0], discardAction(num(a, n, 0), num(a, n, 1))); }}, {"ExhaustSpecificCardAction.<init>", NATIVE { return act(a[0], cardOf(a[1]) ? exhaustSpecificCardAction(cardOf(a[1])) : nullptr); }}, {"GainGoldAction.<init>", NATIVE { const int k = num(a, n, 0); return act(a[0], lambdaAction([k](Combat& c) { gainGold(c, k, nullptr); })); }},
    {"ExhaustAction.<init>", NATIVE { const int k = num(a, n, 0); const bool creatures = who(a, n, 0); return act(a[0], exhaustAction(k, num(a, n, 1))); (void)creatures; }},
    {"MakeTempCardInHandAction.<init>", NATIVE { Card* k = cardOf(a[1]); return act(a[0], k ? makeTempCardInHandAction(k->def, std::max(1, num(a, n, 0, 1)), k->upgraded) : nullptr); }}, {"MakeTempCardInDiscardAction.<init>", NATIVE { Card* k = cardOf(a[1]); return act(a[0], k ? makeTempCardInDiscardAction(k->def, std::max(1, num(a, n, 0, 1)), k->upgraded) : nullptr); }},
    {"MakeTempCardInDrawPileAction.<init>", NATIVE { Card* k = cardOf(a[1]); return act(a[0], k ? makeTempCardInDrawPileAction(k->def, std::max(1, num(a, n, 0, 1)), num(a, n, 1, 1)) : nullptr); }},
    {"ScryAction.<init>", NATIVE { return act(a[0], scryAction(num(a, n, 0))); }}, {"ChangeStanceAction.<init>", NATIVE { return act(a[0], changeStanceAction((Stance)of(kStances, a[1], 0))); }}, {"ArmamentsAction.<init>", NATIVE { return act(a[0], armamentsAction(num(a, n, 0))); }}, {"PutOnDeckAction.<init>", NATIVE { return act(a[0], putOnDeckAction(num(a, n, 0))); }}, {"DiscardToHandAction.<init>", NATIVE { return act(a[0], cardOf(a[1]) ? discardToHandAction(cardOf(a[1])) : nullptr); }},
    {"DoubleYourBlockAction.<init>", NATIVE { return act(a[0], who(a, n, 0) ? doubleYourBlockAction(who(a, n, 0)) : nullptr); }}, {"LimitBreakAction.<init>", NATIVE { return act(a[0], limitBreakAction()); }}, {"IncreaseMaxOrbAction.<init>", NATIVE { return act(a[0], increaseMaxOrbAction(num(a, n, 0))); }}, {"EvokeOrbAction.<init>", NATIVE { return act(a[0], evokeOrbAction(num(a, n, 0))); }},
    {"ChannelAction.<init>", NATIVE { const std::string t = a[1].obj() ? a[1].o->s : ""; return act(a[0], channelAction(t == "Frost" ? OrbType::Frost : t == "Dark" ? OrbType::Dark : t == "Plasma" ? OrbType::Plasma : OrbType::Lightning)); }}, {"Lightning.<init>", NATIVE { return {}; }}, {"Frost.<init>", NATIVE { return {}; }}, {"Dark.<init>", NATIVE { return {}; }}, {"Plasma.<init>", NATIVE { return {}; }},
    {"SFXAction.<init>", NATIVE { const std::string k = strOf(a[1]); return act(a[0], lambdaAction([k](Combat& c) { c.log(CombatEvent::Sfx, nullptr, 0, k); })); }}, {"WaitAction.<init>", NATIVE { return act(a[0], nullptr); }}, {"VFXAction.<init>", NATIVE { return act(a[0], nullptr); }}, {"RelicAboveCreatureAction.<init>", NATIVE { Obj* r = nullptr; for (int i = 1; i < n; i++) if (a[i].obj() && a[i].o->kind == K::Relic) r = a[i].o; return act(a[0], r && who(a, n, 0) ? relicAboveAction(who(a, n, 0), r->n) : nullptr); }},
    // ---- relics
    {"AbstractRelic.flash", NATIVE { return flash(m, a[0].obj()); }}, {"AbstractRelic.addToBot", NATIVE { ON_COMBAT; return queue(m, a[1], false); }}, {"AbstractRelic.addToTop", NATIVE { ON_COMBAT; return queue(m, a[1], true); }}, {"AbstractRelic.beginLongPulse", NATIVE { return {}; }}, {"AbstractRelic.stopPulse", NATIVE { return {}; }}, {"AbstractRelic.beginPulse", NATIVE { return {}; }},
    {"AbstractRelic.setCounter", NATIVE { Obj* o = a[0].obj(); if (m.c && o && o->n < (int)m.c->relicCounter.size()) m.c->relicCounter[o->n] = a[1].toI(); return {}; }},
};

#define GET [](VM& m, Obj* o) -> Val
#define SET [](VM& m, Obj* o, Val v)
#define CARD_INT(f) {"AbstractCard." #f, GET { (void)m; Card* k = (Card*)o->p; return I(k ? (int)k->f : 0); }, SET { (void)m; if (Card* k = (Card*)o->p) k->f = v.toI(); }}
#define CARD_FLAG(name, bit) {"AbstractCard." name, GET { (void)m; Card* k = (Card*)o->p; return I(k && (k->flags & bit)); }, SET { (void)m; if (Card* k = (Card*)o->p) k->flags = (uint16_t)(v.toI() ? k->flags | bit : k->flags & ~bit); }}
#define CRE_INT(f) {"AbstractCreature." #f, GET { (void)m; Creature* k = (Creature*)o->p; return I(k ? (int)k->f : 0); }, SET { (void)m; if (Creature* k = (Creature*)o->p) k->f = v.toI(); }}
#define PILE(f) {"AbstractPlayer." #f, GET { (void)o; return m.c ? group(m, m.c->f) : Val(); }, nullptr}
#define ACT(o) ((Action*)(o)->p)
Val monsters(VM& m, Obj*) { Obj* l = listOf(m); if (m.c) for (auto& x : m.c->monsters) l->f.push_back(m.wrap(K::Creature, (Creature*)x.get())); return Val::ob(l); }
Val rngOf(VM& m, StsRandom RunRngs::*r) { return m.c && m.c->rng ? m.wrap(K::Rng, &(m.c->rng->*r)) : Val(); }
const NativeField kFields[] = {
    CARD_INT(damage), CARD_INT(baseDamage), CARD_INT(block), CARD_INT(baseBlock), CARD_INT(magicNumber), CARD_INT(baseMagicNumber), CARD_INT(cost), CARD_INT(costForTurn), CARD_INT(upgraded), CARD_INT(timesUpgraded), CARD_INT(misc), CARD_INT(energyOnUse), CARD_INT(freeToPlayOnce), CARD_INT(retain), CARD_INT(isInAutoplay), CARD_INT(exhaustOnUseOnce), CARD_INT(dontTriggerOnUseCard),
    CARD_FLAG("exhaust", CF_EXHAUST), CARD_FLAG("isEthereal", CF_ETHEREAL), CARD_FLAG("selfRetain", CF_RETAIN), CARD_FLAG("isInnate", CF_INNATE), CARD_FLAG("isMultiDamage", CF_MULTI_DAMAGE), CARD_FLAG("purgeOnUse", CF_PURGE_ON_USE), CARD_FLAG("returnToHand", CF_RETURN_TO_HAND), CARD_FLAG("shuffleBackIntoDrawPile", CF_SHUFFLE_BACK),
    {"AbstractCard.type", GET { Card* k = (Card*)o->p; return k ? en(m, "CardType", kTypes, (int)k->type) : Val(); }, nullptr}, {"AbstractCard.color", GET { Card* k = (Card*)o->p; return k ? en(m, "CardColor", kColors, (int)k->def->color) : Val(); }, nullptr},
    {"AbstractCard.rarity", GET { Card* k = (Card*)o->p; return k ? en(m, "CardRarity", kRarities, (int)k->def->rarity) : Val(); }, nullptr}, {"AbstractCard.target", GET { Card* k = (Card*)o->p; return k ? en(m, "CardTarget", kTargets, (int)k->target) : Val(); }, nullptr},
    {"AbstractCard.damageTypeForTurn", GET { Card* k = (Card*)o->p; return en(m, "DamageType", kDamage, k ? (int)k->damageTypeForTurn : 0); }, nullptr}, {"AbstractCard.damageType", GET { (void)o; return en(m, "DamageType", kDamage, 0); }, nullptr}, {"AbstractCard.cardID", GET { Card* k = (Card*)o->p; return k ? m.str(k->def->id) : Val(); }, nullptr},
    {"AbstractCard.multiDamage", GET { Obj* l = listOf(m); if (Card* k = (Card*)o->p) for (int d : k->multiDamage) l->f.push_back(I(d)); return Val::ob(l); }, SET { (void)m; if (Card* k = (Card*)o->p) { k->multiDamage.clear(); if (isList(v)) for (auto& x : v.o->f) k->multiDamage.push_back(x.toI()); } }},
    {"AbstractCard.isDamageModified", GET { Card* k = (Card*)o->p; (void)m; return I(k && k->damage != k->baseDamage); }, nullptr}, {"AbstractCard.isBlockModified", GET { Card* k = (Card*)o->p; (void)m; return I(k && k->block != k->baseBlock); }, nullptr}, {"AbstractCard.isMagicNumberModified", GET { Card* k = (Card*)o->p; (void)m; return I(k && k->magicNumber != k->baseMagicNumber); }, nullptr},
    {"AbstractCard.uuid", GET { (void)m; Card* k = (Card*)o->p; return I(k ? (int)k->uuid : 0); }, nullptr}, {"Settings.isDebug", GET { (void)m; (void)o; return I(0); }, nullptr}, {"Settings.isInfo", GET { (void)m; (void)o; return I(0); }, nullptr},
    {"AbstractCard.glowColor", GET { (void)o; return Val::ob(m.alloc(K::Dummy)); }, nullptr}, {"AbstractCard.rawDescription", GET { (void)m; return extra(o, "raw"); }, nullptr},
    CRE_INT(currentHealth), CRE_INT(maxHealth), CRE_INT(currentBlock), CRE_INT(isDying), CRE_INT(isDead), CRE_INT(halfDead), CRE_INT(isEscaping), CRE_INT(lastDamageTaken), CRE_INT(isPlayer), CRE_INT(gold),
    {"AbstractCreature.powers", GET { Obj* l = listOf(m); if (Creature* c = (Creature*)o->p) for (auto& p : c->powers) l->f.push_back(powerVal(m, p.get())); return Val::ob(l); }, nullptr}, {"AbstractCreature.id", GET { Creature* c = (Creature*)o->p; return c ? m.str(c->id) : Val(); }, nullptr},
    {"AbstractCreature.isBloodied", GET { Creature* c = (Creature*)o->p; (void)m; return I(c && c->currentHealth <= c->maxHealth / 2.0f); }, nullptr}, {"AbstractMonster.intent", GET { Creature* c = (Creature*)o->p; if (!c || c->isPlayer) return Val(); const int i = (int)((Monster*)c)->intent; return m.enumNamed(std::string("Intent.") + kIntents[i], i < 7 ? i : i == 16 ? 7 : i + 1); }, nullptr},
    PILE(hand), PILE(drawPile), PILE(discardPile), PILE(exhaustPile), PILE(masterDeck), PILE(limbo),
    {"AbstractPlayer.gameHandSize", GET { (void)o; return I(m.c ? m.c->player.gameHandSize : 5); }, SET { (void)o; if (m.c) m.c->player.gameHandSize = v.toI(); }}, {"AbstractPlayer.masterHandSize", GET { (void)o; return I(m.c ? m.c->player.masterHandSize : 5); }, nullptr}, {"AbstractPlayer.energy", GET { (void)o; return Val::ob(m.alloc(K::Dummy)); }, nullptr}, {"EnergyManager.energyMaster", GET { (void)o; return I(m.c ? m.c->player.energyMaster : 3); }, nullptr}, {"EnergyManager.energy", GET { (void)o; return I(m.c ? m.c->player.energyMaster : 3); }, nullptr},
    {"AbstractPlayer.cardsPlayedThisTurn", GET { (void)o; return I(m.c ? m.c->player.cardsPlayedThisTurn : 0); }, nullptr}, {"AbstractPlayer.damagedThisCombat", GET { (void)o; return I(m.c ? m.c->player.damagedThisCombat : 0); }, nullptr},
    {"AbstractPlayer.stance", GET { (void)o; return stanceVal(m, m.c ? (int)m.c->stance : 0); }, nullptr}, {"AbstractStance.ID", GET { (void)m; return extra(o, "ID"); }, nullptr},
    {"AbstractPower.fontScale", GET { (void)m; (void)o; return Val::fl(1); }, SET { (void)m; (void)o; (void)v; }}, {"GameActionManager.mantraGained", GET { (void)o; return I(m.c ? m.c->mantraGained : 0); }, nullptr},
    {"BaseMod.MAX_HAND_SIZE", GET { (void)m; (void)o; return I(10); }, nullptr}, {"BaseMod.DEFAULT_MAX_HAND_SIZE", GET { (void)m; (void)o; return I(10); }, nullptr},
    {"CardGroup.group", GET { auto* p = (std::vector<Card*>*)o->p; if (o->kind != K::Group || !p) return Val::ob(listOf(m)); Val l = cards(m, *p); l.o->p = p; return l; }, nullptr},
    {"MonsterGroup.monsters", monsters, nullptr}, {"AbstractRoom.monsters", GET { (void)o; return Val::ob(m.alloc(K::Dummy)); }, nullptr}, {"AbstractRoom.phase", GET { (void)o; return m.enumNamed("RoomPhase.COMBAT", 0); }, nullptr}, {"AbstractRoom.eliteTrigger", GET { (void)o; return I(m.c && m.c->eliteRoom); }, nullptr},
    {"AbstractDungeon.player", GET { (void)o; return m.c ? m.wrap(K::Creature, (Creature*)&m.c->player) : Val(); }, nullptr}, {"AbstractDungeon.actionManager", GET { (void)o; return Val::ob(m.alloc(K::Dummy)); }, nullptr},
    {"AbstractDungeon.cardRandomRng", GET { (void)o; return rngOf(m, &RunRngs::cardRandomRng); }, nullptr}, {"AbstractDungeon.miscRng", GET { (void)o; return rngOf(m, &RunRngs::miscRng); }, nullptr}, {"AbstractDungeon.aiRng", GET { (void)o; return rngOf(m, &RunRngs::aiRng); }, nullptr}, {"AbstractDungeon.monsterRng", GET { (void)o; return rngOf(m, &RunRngs::miscRng); }, nullptr},
    {"AbstractDungeon.actNum", GET { (void)o; return I(m.c ? m.c->actNum : 1); }, nullptr}, {"AbstractDungeon.floorNum", GET { (void)o; return I(m.c ? m.c->floorNum : 0); }, nullptr}, {"AbstractDungeon.ascensionLevel", GET { (void)o; return I(m.c ? m.c->ascension : 0); }, nullptr},
    {"GameActionManager.turn", GET { (void)o; return I(m.c ? m.c->turn : 0); }, nullptr}, {"GameActionManager.totalDiscardedThisTurn", GET { (void)o; return I(m.c ? m.c->totalDiscardedThisTurn : 0); }, nullptr}, {"GameActionManager.damageReceivedThisCombat", GET { (void)o; return I(m.c ? m.c->damageReceivedThisCombat : 0); }, nullptr},
    {"GameActionManager.cardsPlayedThisTurn", GET { (void)o; return m.c ? cards(m, m.c->cardsPlayedThisTurn) : Val::ob(listOf(m)); }, nullptr}, {"GameActionManager.cardsPlayedThisCombat", GET { (void)o; return m.c ? cards(m, m.c->cardsPlayedThisCombat) : Val::ob(listOf(m)); }, nullptr}, {"GameActionManager.turnHasEnded", GET { (void)o; return I(m.c && m.c->turnHasEnded); }, nullptr},
    {"EnergyPanel.totalCount", GET { (void)o; return I(m.c ? m.c->energy : 0); }, SET { (void)o; if (m.c) m.c->energy = v.toI(); }},
    {"DamageInfo.base", GET { (void)m; return I(o->info.base); }, SET { (void)m; o->info.base = v.toI(); }}, {"DamageInfo.output", GET { (void)m; return I(o->info.output); }, SET { (void)m; o->info.output = v.toI(); }}, {"DamageInfo.owner", GET { return m.wrap(K::Creature, o->info.owner); }, SET { (void)m; o->info.owner = creatureOf(v); }}, {"DamageInfo.type", GET { return en(m, "DamageType", kDamage, (int)o->info.type); }, SET { (void)m; o->info.type = (DamageType)of(kDamage, v, 0); }},
    {"AbstractPower.amount", GET { (void)m; return I(o->p ? ((Power*)o->p)->amount : 0); }, SET { (void)m; if (o->p) ((Power*)o->p)->amount = v.toI(); }}, {"AbstractPower.priority", GET { (void)m; return I(o->p ? ((Power*)o->p)->priority : 5); }, SET { (void)m; if (o->p) ((Power*)o->p)->priority = v.toI(); }},
    {"AbstractPower.owner", GET { return o->p ? m.wrap(K::Creature, ((Power*)o->p)->owner) : Val(); }, SET { (void)m; if (o->p) ((Power*)o->p)->owner = creatureOf(v); }}, {"AbstractPower.ID", GET { return o->p ? m.str(((Power*)o->p)->id) : Val(); }, SET { (void)m; if (o->p) ((Power*)o->p)->id = strOf(v); }},
    {"AbstractPower.type", GET { return en(m, "PowerType", kPower, o->p ? (int)((Power*)o->p)->type : 0); }, SET { (void)m; if (o->p) ((Power*)o->p)->type = (PowerType)of(kPower, v, 0); }}, {"AbstractPower.isTurnBased", GET { (void)m; return I(o->p && ((Power*)o->p)->isTurnBased); }, SET { (void)m; if (o->p) ((Power*)o->p)->isTurnBased = v.toI(); }}, {"AbstractPower.canGoNegative", GET { (void)m; return I(o->p && ((Power*)o->p)->canGoNegative); }, SET { (void)m; if (o->p) ((Power*)o->p)->canGoNegative = v.toI(); }},
    {"AbstractGameAction.target", GET { return ACT(o) ? m.wrap(K::Creature, ACT(o)->target) : Val(); }, SET { (void)m; if (ACT(o)) ACT(o)->target = creatureOf(v); }}, {"AbstractGameAction.source", GET { return ACT(o) ? m.wrap(K::Creature, ACT(o)->source) : Val(); }, SET { (void)m; if (ACT(o)) ACT(o)->source = creatureOf(v); }},
    {"AbstractGameAction.amount", GET { (void)m; return I(ACT(o) ? ACT(o)->amount : 0); }, SET { (void)m; if (ACT(o)) ACT(o)->amount = v.toI(); }}, {"AbstractGameAction.isDone", GET { (void)m; return I(ACT(o) && ACT(o)->isDone); }, SET { (void)m; if (ACT(o)) ACT(o)->isDone = v.toI(); }},
    {"Settings.ACTION_DUR_FAST", GET { (void)m; (void)o; return Val::fl(0.25f); }, nullptr}, {"Settings.ACTION_DUR_XFAST", GET { (void)m; (void)o; return Val::fl(0.1f); }, nullptr}, {"Settings.ACTION_DUR_MED", GET { (void)m; (void)o; return Val::fl(0.5f); }, nullptr}, {"Settings.ACTION_DUR_LONG", GET { (void)m; (void)o; return Val::fl(1); }, nullptr}, {"Settings.ACTION_DUR_XLONG", GET { (void)m; (void)o; return Val::fl(1.5f); }, nullptr}, {"Settings.ACTION_DUR_FASTER", GET { (void)m; (void)o; return Val::fl(0.2f); }, nullptr}, {"Settings.FAST_MODE", GET { (void)m; (void)o; return I(0); }, nullptr}, {"Settings.scale", GET { (void)m; (void)o; return Val::fl(1); }, nullptr},
    {"AbstractRelic.relicId", GET { return o->p ? m.str(((const RelicDef*)o->p)->id) : extra(o, "relicId"); }, nullptr},
    {"AbstractRelic.counter", GET { return I(m.c && o->n < (int)m.c->relicCounter.size() ? m.c->relicCounter[o->n] : -1); }, SET { if (m.c && o->n < (int)m.c->relicCounter.size()) m.c->relicCounter[o->n] = v.toI(); }},
};
} // namespace

std::string text(VM& vm, const Val& v, char type) {
    char b[40];
    switch (v.t) {
    case Val::Null: return "null";
    case Val::I: if (type == 'Z') return v.i ? "true" : "false"; if (type == 'C') return v.i < 128 ? std::string(1, (char)v.i) : "?"; return std::to_string(v.i);
    case Val::J: return std::to_string(v.j);
    case Val::F: case Val::D: { const double d = v.t == Val::F ? v.f : v.d; if (d == std::floor(d) && std::fabs(d) < 1e7) std::snprintf(b, sizeof b, "%.1f", d); else std::snprintf(b, sizeof b, "%.7g", d); return b; }
    default: break;
    }
    if (v.o->kind == K::Enum) return v.o->s.substr(v.o->s.rfind('.') + 1);
    (void)vm; return v.o->s;
}
Native findNative(const char* key) { for (auto& f : kFns) if (!std::strcmp(f.key, key)) return f.fn; return nullptr; }
const NativeField* findNativeField(const char* key) { for (auto& f : kFields) if (!std::strcmp(f.key, key)) return &f; return nullptr; }
Val stanceVal(VM& m, int s) { Obj* o = m.alloc(K::Plain); setExtra(o, "ID", m.str(kStances[s & 3])); return Val::ob(o); }
} // namespace sts::modding
