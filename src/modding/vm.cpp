#include "modding/vm.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sts::modding {
VM g_vm;
enum Op : uint8_t {
#define OP(n) n,
#include "modding/ops.def"
#undef OP
};

// ---- the file
namespace {
struct In {
    const std::string& s; size_t p = 0; bool bad = false;
    template <class T> T get() { T v{}; if (p + sizeof v > s.size()) { bad = true; p = s.size(); return v; } std::memcpy(&v, s.data() + p, sizeof v); p += sizeof v; return v; }
    int i() { return get<int32_t>(); }
    int count() { const int n = i(); if (n < 0 || (size_t)n > s.size() - p) { bad = true; return 0; } return n; }   // at least a byte an item
};
}
bool parseMod(Mod& m, std::string data) {
    m.blob = std::move(data); In f{m.blob};
    if (m.blob.size() < 12 || m.blob.compare(0, 4, "STSM")) { m.error = "not a converted mod"; return false; }
    f.p = 4; if (f.get<uint32_t>() != kModFormat) { m.error = "made by another version of the converter"; return false; }
    for (int n = f.count(); n-- && !f.bad;) { const int len = f.get<uint16_t>(); m.str.push_back(m.blob.data() + f.p); f.p += len + 1; if (f.p > m.blob.size() || m.blob[f.p - 1]) f.bad = true; }
    auto S = [&]() -> const char* { const int i = f.i(); if (i < 0 || i >= (int)m.str.size()) { f.bad = true; return ""; } return m.str[i]; };
    for (int n = f.count(); n-- && !f.bad;) {
        Const k; k.tag = f.get<char>();
        auto items = [&](int per) { for (int q = f.count() * per; q-- > 0 && !f.bad;) k.l.push_back(f.i()); };
        switch (k.tag) {
        case 'N': break;
        case 'I': k.v = Val::in(f.i()); break;
        case 'F': k.v = Val::fl(f.get<float>()); break;
        case 'J': k.v = Val::lo(f.get<int64_t>()); break;
        case 'D': k.v = Val::db(f.get<double>()); break;
        case 'S': k.s = S(); break;
        case 'E': k.s = S(); k.a = f.i(); break;
        case 'A': items(1); break;
        case 'O': k.a = f.i(); k.s = S(); items(2); break;                       // class, its name, (field, value)
        case 'M': k.s = S(); k.s2 = S(); k.s3 = S(); k.a = f.i(); k.b = f.i(); k.c = f.i(); if (*k.s3) k.fn = findNative(k.s3); break;   // name, type, native key; arguments, what it returns, the class it starts from
        case 'f': k.s = S(); k.s3 = S(); k.a = f.i(); k.b = f.i(); if (*k.s3) k.fld = findNativeField(k.s3); break;                     // name, native key; slot, type
        case 'C': k.a = f.i(); k.s = S(); k.s2 = S(); break;                     // the mod's class or -1, its short name, a card's id
        case 'W': k.a = f.i(); items(2); break;
        case 'B': k.a = f.i(); k.b = f.i(); k.c = f.i(); break;                  // method, kind, captures
        case 'K': k.s = S(); k.s2 = S(); break;
        case 'P': k.a = f.i(); break;                                            // one of the mod's lasting objects
        default: f.bad = true;
        }
        m.k.push_back(std::move(k));
    }
    for (int n = f.count(); n-- && !f.bad;) {
        Class c; c.name = S(); c.super = f.i(); c.game = S(); for (const char* t = S(); *t; t++) c.fields.push_back(*t);
        for (int q = f.count(); q-- && !f.bad;) {
            Method me; me.name = S(); me.desc = S(); me.isStatic = f.i(); me.locals = (uint16_t)f.i(); me.cls = (int)m.cls.size();
            const int len = f.count(); if (f.p + len * 4ull > m.blob.size()) { f.bad = true; break; }
            me.code.resize(len); if (len) std::memcpy(me.code.data(), m.blob.data() + f.p, len * 4); f.p += len * 4;
            for (int r = f.count(); r-- && !f.bad;) { Method::Catch ca; ca.from = f.i(); ca.to = f.i(); ca.at = f.i(); ca.type = S(); me.catches.push_back(ca); }
            c.methods.push_back(std::move(me));
        }
        m.cls.push_back(std::move(c));
    }
    std::vector<int> st; for (int n = f.count(); n-- && !f.bad;) st.push_back(f.i());
    const int nc = f.count(); std::vector<std::pair<int, int>> ups;
    for (int n = nc; n-- && !f.bad;) {
        Mod::Card c{}; c.def.id = S(); c.name = S(); c.desc = S(); c.upDesc = S(); c.art = S(); c.def.art = c.art;
        c.def.type = (CardType)f.i(); c.def.color = (CardColor)f.i(); c.def.rarity = (CardRarity)f.i(); c.def.target = (CardTarget)f.i(); c.def.cost = (int8_t)f.i();
        c.def.baseDamage = (int16_t)f.i(); c.def.baseBlock = (int16_t)f.i(); c.def.baseMagic = (int16_t)f.i(); c.def.flags = (uint16_t)f.i(); c.pool = f.i(); c.cls = f.i(); c.fields = f.i(); c.upFields = f.i();
        const int q = f.count(); ups.push_back({(int)m.ups.size(), q}); for (int i = 0; i < q && !f.bad; i++) { UpgradeOp u; u.kind = (UpgradeKind)f.i(); u.arg = (int16_t)f.i(); m.ups.push_back(u); }
        c.def.upFirst = (uint16_t)ups.back().first; c.def.upCount = (uint8_t)q; m.cards.push_back(c);
    }
    for (int n = f.count(); n-- && !f.bad;) {
        Mod::Relic r{}; r.def.id = S(); r.name = S(); r.flavor = S(); r.desc = S(); r.img = S(); r.def.cls = r.def.id; r.def.img = r.img; r.def.desc = "{0}"; r.def.tier = (RelicTier)f.i(); r.def.color = (RelicColor)f.i(); r.def.landing = S();
        r.cls = f.i(); r.fields = f.i(); r.counter = f.i(); r.energy = f.i(); r.hand = f.i(); m.relics.push_back(r);
    }
    for (int n = f.count(); n-- && !f.bad;) { Mod::PowerInfo p; p.id = S(); p.name = S(); p.img = S(); p.cls = f.i(); m.powers.push_back(p); }
    for (int n = f.count(); n-- && !f.bad;) m.kepts.push_back({f.i(), nullptr});
    for (auto* v : {&m.subs, &m.vars, &m.saves}) for (int n = f.count(); n-- && !f.bad;) { const int i = f.i(); v->push_back({i, S()}); f.bad |= i < 0 || i >= (int)m.kepts.size(); }
    for (int n = f.count(); n-- && !f.bad;) { Mod::Keyword k; k.names = S(); k.title = S(); k.desc = S(); m.keywords.push_back(k); }
    for (int n = f.count(); n-- && !f.bad;) {
        Mod::Potion p{}; p.def.id = S(); p.name = S(); p.desc = S(); p.img = S(); p.like = S(); const int r = f.i(); p.def.rarity = (PotionRarity)r; p.def.targetRequired = f.i(); p.def.isThrown = f.i(); p.def.potency = f.i();
        p.cls = f.i(); p.fields = f.i(); p.only = f.i(); f.bad |= r < (int)PotionRarity::Common || r > (int)PotionRarity::Rare; m.potions.push_back(p);
    }
    // every index the code can reach, checked once here so that running it need not
    auto okClass = [&](int i) { return i >= -1 && i < (int)m.cls.size(); };
    for (size_t at = 0; at < m.k.size(); at++) {             // (a constant's parts come before it: no end without one)
        auto& k = m.k[at]; if (k.tag == 'A' || k.tag == 'O') for (size_t i = k.tag == 'O'; i < k.l.size(); i += k.tag == 'O' ? 2 : 1) f.bad |= k.l[i] >= (int)at;
        if (k.tag == 'P') f.bad |= k.a < 0 || k.a >= (int)m.kepts.size();
        if (k.tag == 'A') for (int i : k.l) f.bad |= i < 0 || i >= (int)m.k.size();
        if (k.tag == 'O') { f.bad |= !okClass(k.a); for (size_t i = 0; i < k.l.size(); i++) f.bad |= k.l[i] < 0 || k.l[i] >= (int)(i % 2 ? m.k.size() : m.str.size()); }
        if (k.tag == 'M') f.bad |= !okClass(k.c) || k.a < 0 || k.a > 60;
        if (k.tag == 'C') f.bad |= !okClass(k.a);
        if (k.tag == 'B') f.bad |= k.a < 0 || k.a >= (int)m.k.size() || m.k[k.a].tag != 'M' || k.c < 0 || k.c > 40;
    }
    for (int i : st) f.bad |= i < 0 || i >= (int)m.k.size();
    for (size_t i = 0; i < m.cls.size(); i++) f.bad |= m.cls[i].super >= (int)i || m.cls[i].super < -1;      // above it, before it
    for (auto& c : m.cards) f.bad |= !okClass(c.cls) || c.cls < 0 || c.fields < 0 || c.fields >= (int)m.k.size() || c.upFields < 0 || c.upFields >= (int)m.k.size() || (unsigned)c.def.type > 4 || (unsigned)c.def.color > 5 || (unsigned)c.def.rarity > 5 || (unsigned)c.def.target > 5;
    for (auto& r : m.relics) f.bad |= !okClass(r.cls) || r.cls < 0 || r.fields < 0 || r.fields >= (int)m.k.size();
    for (auto& o : m.kepts) f.bad |= o.k < 0 || o.k >= (int)m.k.size() || m.k[o.k].tag != 'O' || m.k[o.k].a < 0;
    for (auto& p : m.potions) f.bad |= !okClass(p.cls) || p.cls < 0 || p.fields < 0 || p.fields >= (int)m.k.size() || m.k[p.fields].tag != 'O' || p.only < -1 || p.only > 3;
    for (auto& c : m.cards) f.bad |= !f.bad && (m.k[c.fields].tag != 'O' || m.k[c.upFields].tag != 'O');
    for (auto& r : m.relics) f.bad |= !f.bad && m.k[r.fields].tag != 'O';
    for (auto& c : m.cls) for (auto& me : c.methods) for (auto& o : me.code) {
        const char want = o.op == SWITCH ? 'W' : o.op == INVV || o.op == INVS || o.op == INVT ? 'M' : o.op == GETF || o.op == PUTF || o.op == GETS || o.op == PUTS ? 'f' : o.op == NEW || o.op == CAST || o.op == INSTOF ? 'C' : 0;
        if (want || o.op == LDC || o.op == INDY) f.bad |= o.b >= m.k.size() || (want && m.k[o.b].tag != want) || (o.op == INDY && m.k[o.b].tag != 'B' && m.k[o.b].tag != 'K');
        if (o.op == LOAD || o.op == STORE) f.bad |= o.b >= me.locals;
        if (o.op == IINC) f.bad |= o.a >= me.locals;
        if (o.op >= IF && o.op <= GOTO) f.bad |= o.b >= me.code.size();
        if (o.op == SWITCH && !f.bad) { const Const& w = m.k[o.b]; f.bad |= w.a < 0 || w.a >= (int)me.code.size(); for (size_t i = 1; i < w.l.size(); i += 2) f.bad |= w.l[i] < 0 || w.l[i] >= (int)me.code.size(); }
        if ((o.op == GETS || o.op == PUTS) && !f.bad && !*m.k[o.b].s3) f.bad |= m.k[o.b].a < 0 || m.k[o.b].a >= (int)st.size();
        f.bad |= o.op > THROW;
    }
    if (f.bad) { m.error = "the file is damaged"; return false; }
    Mod* was = g_vm.mod; g_vm.mod = &m; for (int i : st) { Val v = g_vm.literal(i); if (v.obj()) v.o->pins++; m.statics.push_back(v); } g_vm.mod = was;
    return true;
}

// ---- objects
Val VM::enumNamed(const std::string& full, int ordinal) {
    auto it = enums.find(full); if (it != enums.end()) return Val::ob(it->second);
    Obj* o = alloc(K::Enum); o->s = full; o->n = ordinal; o->pins = 1; enums[full] = o; return Val::ob(o);
}
Val VM::enumOf(const char* type, const char* const* names, int count, int i) { return i < 0 || i >= count ? Val() : enumNamed(std::string(type) + "." + names[i], i); }
Val VM::wrap(K k, void* p) {
    if (!p) return {};
    auto it = wraps.find(p); if (it != wraps.end() && it->second->kind == k) return Val::ob(it->second);
    Obj* o = alloc(k); o->p = p; wraps[p] = o; return Val::ob(o);
}
Val VM::wrapCard(Card* k) {
    if (!k) return {};
    // its own fields as the constructor left them, and those upgrade() changes once it is upgraded
    auto fill = [&](Obj* o) {
        int i = 0; Mod* m = modOfCard(k->def, &i); if (!m) return;
        Mod* was = mod; mod = m; Val t = literal(k->upgraded ? m->cards[i].upFields : m->cards[i].fields);
        if (o->cls < 0) { o->cls = m->cards[i].cls; o->f = t.o->f; o->x = t.o->x; }
        else { Val b = literal(m->cards[i].fields); auto same = [](const Val& p, const Val& q) { return p.t == q.t && (p.t == Val::O ? p.o->s == q.o->s && p.o->f.size() == q.o->f.size() : p.j == q.j); }; for (size_t q = 0; q < o->f.size() && q < t.o->f.size(); q++) if (!same(t.o->f[q], b.o->f[q])) o->f[q] = t.o->f[q]; }
        mod = was; o->up = k->upgraded;
    };
    auto it = wraps.find(k); if (it != wraps.end() && it->second->n == (int)k->uuid) { if (it->second->up != k->upgraded) fill(it->second); return Val::ob(it->second); }
    if (it != wraps.end()) it->second->p = nullptr;
    Obj* o = alloc(K::Card); o->p = k; o->n = (int)k->uuid; wraps[k] = o;
    fill(o);
    return Val::ob(o);
}
void VM::gone(const void* p) { auto it = wraps.find(p); if (it != wraps.end()) { it->second->p = nullptr; wraps.erase(it); } }
Val VM::literal(int i) {
    const Const& k = mod->k[i];
    switch (k.tag) {
    case 'S': return str(k.s);
    case 'E': return enumNamed(k.s, k.a);
    case 'A': { Obj* o = alloc(K::List); for (int q : k.l) o->f.push_back(literal(q)); return Val::ob(o); }
    case 'C': { Obj* o = alloc(K::Class); o->cls = k.a; o->s = k.s; return Val::ob(o); }
    case 'O': {
        Obj* o = alloc(K::Plain); fill(o, k); return Val::ob(o);
    }
    case 'P': return Val::ob(kept(k.a));
    default: return k.v;
    }
}
void VM::fill(Obj* o, const Const& k) {
        o->cls = k.a; o->s = k.s; if (k.a >= 0) o->mod = mod;
        if (k.a >= 0) { for (char t : mod->cls[k.a].fields) o->f.push_back(t == 'L' ? Val() : t == 'F' ? Val::fl(0) : t == 'J' ? Val::lo(0) : t == 'D' ? Val::db(0) : Val::in(0)); }
        for (size_t q = 0; q + 1 < k.l.size(); q += 2) {
            const char* nm = mod->str[k.l[q]]; Val v = literal(k.l[q + 1]);
            if (*nm == '#') { const size_t at = std::atoi(nm + 1); if (at < o->f.size()) o->f[at] = v; } else o->x.push_back({nm, v});
        }
}
Obj* VM::kept(int i) {
    Mod::Kept& h = mod->kepts[i]; if (!h.o) { h.o = alloc(K::Plain); h.o->pins++; fill(h.o, mod->k[h.k]); }
    return h.o;
}
const Method* VM::find(int cls, const char* name, const char* desc) const {
    for (; cls >= 0; cls = mod->cls[cls].super) for (auto& m : mod->cls[cls].methods) if (!std::strcmp(m.name, name) && !std::strcmp(m.desc, desc)) return &m;
    return nullptr;
}
const Method* VM::findNamed(int cls, const char* name) const {
    for (; cls >= 0; cls = mod->cls[cls].super) for (auto& m : mod->cls[cls].methods) if (!std::strcmp(m.name, name)) return &m;
    return nullptr;
}
void VM::collect() {
    std::vector<Obj*> todo; auto add = [&](Obj* o) { if (o && !o->mark) { o->mark = true; todo.push_back(o); } };
    for (auto& o : heap) if (o->pins > (o->power || o->action ? 1 : 0) || (o->pins && !o->power && !o->action)) add(o.get());   // (one not handed over yet pins itself)
    for (auto& [p, o] : wraps) if (o->kind == K::Card || o->kind == K::Relic) add(o);   // a card's own fields last the fight
    while (!todo.empty()) { Obj* o = todo.back(); todo.pop_back(); for (auto& v : o->f) add(v.obj()); for (auto& v : o->x) add(v.second.obj()); }
    for (auto it = wraps.begin(); it != wraps.end();) if (!it->second->mark) it = wraps.erase(it); else ++it;
    heap.erase(std::remove_if(heap.begin(), heap.end(), [](auto& o) { const bool dead = !o->mark; o->mark = false; return dead; }), heap.end());
}
void VM::startCombat(Combat& cc) {
    c = &cc; for (auto& [p, o] : wraps) if (o->kind != K::Relic) o->p = nullptr;
    for (auto it = wraps.begin(); it != wraps.end();) if (it->second->kind != K::Relic) it = wraps.erase(it); else ++it;   // a relic's own fields last the run
    if (!depth) collect();
}

// ---- the interpreter
Val VM::callLambda(Obj* f, Val* args, int n) {
    if (!f || f->kind != K::Lambda) { raise("a function that isn't one"); return {}; }
    const Const& b = mod->k[f->n]; const Const& me = mod->k[b.a];
    std::vector<Val> v = f->f; v.insert(v.end(), args, args + n);
    if (b.b == 8) { raise("a constructor used as a function"); return {}; }
    const Method* m = nullptr;
    if (b.b == 6 || b.b == 7) m = find(me.c, me.s, me.s2); else if (!v.empty() && v[0].obj() && v[0].o->cls >= 0) m = find(v[0].o->cls, me.s, me.s2);
    if (m) return run(*m, v.data(), (int)v.size());
    return me.fn ? me.fn(*this, v.data(), (int)v.size()) : Val();
}
Val VM::callMethod(Mod* m, const Method* me, Obj* self, std::initializer_list<Val> args) {
    if (!me) return {};
    Mod* was = mod; mod = m; if (!depth) { budget = 200000; thrown.clear(); }
    std::vector<Val> v; if (!me->isStatic) v.push_back(Val::ob(self)); v.insert(v.end(), args.begin(), args.end());
    if (self) self->pins++;
    Val r = run(*me, v.data(), (int)v.size());
    if (self) self->pins--;
    if (!depth) {
        if (!thrown.empty()) { const std::string e = m->name + ": " + m->cls[me->cls].name + "." + me->name + ": " + thrown; if (errors.size() < 20 && std::find(errors.begin(), errors.end(), e) == errors.end()) errors.push_back(e); thrown.clear(); r = Val(); }
        if (r.obj()) r.o->pins++;
        if (heap.size() > 3000) collect();
        if (r.obj()) r.o->pins--;
    }
    mod = was; return r;
}
Val VM::run(const Method& m, Val* args, int n) {
    if (depth > 60) { raise("calls too deep"); return {}; }
    struct Deep { int& d; Deep(int& x) : d(x) { d++; } ~Deep() { d--; } } deep(depth);
    std::vector<Val> L(m.locals + 2), S; S.reserve(16);
    for (int i = 0, at = 0; i < n && at < (int)L.size(); i++) { L[at] = args[i]; at += args[i].wide() ? 2 : 1; }
    size_t pc = 0; const size_t end = m.code.size();
    auto pop = [&]() -> Val { if (S.empty()) { raise("stack"); return {}; } Val v = S.back(); S.pop_back(); return v; };
    auto cond = [](int k, int x) { return k == 0 ? x == 0 : k == 1 ? x != 0 : k == 2 ? x < 0 : k == 3 ? x >= 0 : k == 4 ? x > 0 : x <= 0; };
    while (pc < end) {
        const size_t here = pc; const Insn o = m.code[pc++];
        if (--budget < 0) { raise("runs too long"); return {}; }
        switch (o.op) {
        case NOP: break;
        case LDC: S.push_back(literal(o.b)); break;
        case ICONST: S.push_back(Val::in((int16_t)o.b)); break;
        case ACONST: S.push_back({}); break;
        case LOAD: S.push_back(L[o.b]); break;
        case STORE: L[o.b] = pop(); break;
        case ALOADX: { const int i = pop().toI(); Obj* r = pop().obj(); if (!r) raise("null[]"); else if (i < 0 || i >= (int)r->f.size()) raise("index " + std::to_string(i)); else S.push_back(r->f[i]); break; }
        case ASTOREX: { Val v = pop(); const int i = pop().toI(); Obj* r = pop().obj(); if (!r) raise("null[]"); else if (i < 0 || i >= (int)r->f.size()) raise("index " + std::to_string(i)); else r->f[i] = v; break; }
        case POP: pop(); break;
        case POP2: if (!pop().wide()) pop(); break;
        case DUP: { Val a = pop(); S.push_back(a); S.push_back(a); break; }
        case DUP_X1: { Val a = pop(), b = pop(); S.push_back(a); S.push_back(b); S.push_back(a); break; }
        case DUP_X2: { Val a = pop(), b = pop(); if (b.wide()) { S.push_back(a); } else { Val d = pop(); S.push_back(a); S.push_back(d); } S.push_back(b); S.push_back(a); break; }
        case DUP2: { Val a = pop(); if (a.wide()) { S.push_back(a); S.push_back(a); } else { Val b = pop(); for (int q = 0; q < 2; q++) { S.push_back(b); S.push_back(a); } } break; }
        case DUP2_X1: { Val a = pop(), b = pop(); if (a.wide()) { S.push_back(a); S.push_back(b); S.push_back(a); } else { Val d = pop(); S.push_back(b); S.push_back(a); S.push_back(d); S.push_back(b); S.push_back(a); } break; }
        case SWAP: { Val a = pop(), b = pop(); S.push_back(a); S.push_back(b); break; }
        case ADD: case SUB: case MUL: case DIV: case REM: {
            Val y = pop(), x = pop(); const int k = o.op;
            auto real = [&](auto p, auto q) { return k == ADD ? p + q : k == SUB ? p - q : k == MUL ? p * q : k == DIV ? p / q : (decltype(p))std::fmod(p, q); };
            auto whole = [&](auto p, auto q) -> decltype(p) {     // wraps round, as Java's
                using U = std::make_unsigned_t<decltype(p)>;
                if (k == ADD) return (decltype(p))((U)p + (U)q); if (k == SUB) return (decltype(p))((U)p - (U)q); if (k == MUL) return (decltype(p))((U)p * (U)q);
                if (!q) { raise("divided by zero"); return 0; }
                if (q == -1) return k == DIV ? (decltype(p))(0 - (U)p) : 0;
                return k == DIV ? p / q : p % q; };
            if (x.t == Val::F) x.f = real(x.f, y.toF()); else if (x.t == Val::D) x.d = real(x.d, y.d); else if (x.t == Val::J) x.j = whole(x.j, y.j); else x = Val::in(whole(x.toI(), y.toI()));
            S.push_back(x); break;
        }
        case NEG: { Val x = pop(); if (x.t == Val::F) x.f = -x.f; else if (x.t == Val::D) x.d = -x.d; else if (x.t == Val::J) x.j = (int64_t)(0 - (uint64_t)x.j); else x = Val::in((int)(0u - (unsigned)x.toI())); S.push_back(x); break; }
        case SHL: case SHR: case USHR: {
            const int s = pop().toI(); Val x = pop();
            if (x.t == Val::J) { const int q = s & 63; x.j = o.op == SHL ? (int64_t)((uint64_t)x.j << q) : o.op == SHR ? x.j >> q : (int64_t)((uint64_t)x.j >> q); }
            else { const int q = s & 31, v = x.toI(); x = Val::in(o.op == SHL ? (int)((unsigned)v << q) : o.op == SHR ? v >> q : (int)((unsigned)v >> q)); }
            S.push_back(x); break;
        }
        case AND: case OR: case XOR: { Val y = pop(), x = pop(); if (x.t == Val::J) x.j = o.op == AND ? x.j & y.j : o.op == OR ? x.j | y.j : x.j ^ y.j; else { const int p = x.toI(), q = y.toI(); x = Val::in(o.op == AND ? p & q : o.op == OR ? p | q : p ^ q); } S.push_back(x); break; }
        case IINC: L[o.a] = Val::in((int)((unsigned)L[o.a].toI() + (int16_t)o.b)); break;
        case CONV: {
            Val x = pop(); double d = x.t == Val::F ? x.f : x.t == Val::D ? x.d : x.t == Val::J ? (double)x.j : x.toI(); const bool real = x.t == Val::F || x.t == Val::D;
            if (o.a == 'F') x = Val::fl(x.t == Val::F ? x.f : (float)d); else if (o.a == 'D') x = Val::db(d);
            else {
                int64_t v = !real ? (x.t == Val::J ? x.j : x.toI()) : d != d ? 0 : o.a == 'J' ? (d >= 9.2e18 ? INT64_MAX : d <= -9.2e18 ? INT64_MIN : (int64_t)d) : d >= 2147483647.0 ? INT32_MAX : d <= -2147483648.0 ? INT32_MIN : (int64_t)d;
                x = o.a == 'J' ? Val::lo(v) : Val::in(o.a == 'B' ? (int8_t)v : o.a == 'C' ? (uint16_t)v : o.a == 'S' ? (int16_t)v : (int32_t)v);
            }
            S.push_back(x); break;
        }
        case CMP: { Val y = pop(), x = pop(); int r; if (x.t == Val::J) r = (x.j > y.j) - (x.j < y.j); else { const double p = x.t == Val::D ? x.d : x.toF(), q = y.t == Val::D ? y.d : y.toF(); r = p != p || q != q ? (o.a ? 1 : -1) : (p > q) - (p < q); } S.push_back(Val::in(r)); break; }
        case IF: if (cond(o.a, pop().toI())) pc = o.b; break;
        case IFI: { const int y = pop().toI(), x = pop().toI(); if (cond(o.a, (x > y) - (x < y))) pc = o.b; break; }
        case IFA: { Obj *y = pop().obj(), *x = pop().obj(); const bool same = x == y || (x && y && x->kind == K::Str && y->kind == K::Str && x->s == y->s); if (same == (o.a == 0)) pc = o.b; break; }   // (constants are one object in Java)
        case IFNULL: if (!pop().obj() == (o.a == 0)) pc = o.b; break;
        case GOTO: pc = o.b; break;
        case SWITCH: { const Const& w = mod->k[o.b]; const int x = pop().toI(); pc = w.a; for (size_t i = 0; i + 1 < w.l.size(); i += 2) if (w.l[i] == x) { pc = w.l[i + 1]; break; } break; }
        case RET: return {};
        case RETV: return pop();
        case GETS: { const Const& k = mod->k[o.b]; if (k.fld) S.push_back(k.fld->get(*this, nullptr)); else if (*k.s3) S.push_back(k.b == 'L' || k.b == 'U' ? Val::ob(alloc(K::Dummy)) : k.b == 'F' ? Val::fl(0) : k.b == 'J' ? Val::lo(0) : k.b == 'D' ? Val::db(0) : Val::in(0)); else S.push_back(mod->statics[k.a]); break; }
        case PUTS: { const Const& k = mod->k[o.b]; Val v = pop(); if (*k.s3) { if (k.fld && k.fld->set) k.fld->set(*this, nullptr, v); } else { if (v.obj()) v.o->pins++; if (mod->statics[k.a].obj()) mod->statics[k.a].o->pins--; mod->statics[k.a] = v; } break; }
        case GETF: {
            const Const& k = mod->k[o.b]; Obj* r = pop().obj(); if (!r) { raise(std::string("null.") + k.s); break; }
            if (!*k.s3) { S.push_back(k.a >= 0 && k.a < (int)r->f.size() ? r->f[k.a] : Val()); break; }
            if (k.fld) { S.push_back(k.fld->get(*this, r)); break; }
            Val v = k.b == 'L' ? Val() : k.b == 'U' ? Val::ob(alloc(K::Dummy)) : k.b == 'F' ? Val::fl(0) : k.b == 'J' ? Val::lo(0) : k.b == 'D' ? Val::db(0) : Val::in(0);
            for (auto& e : r->x) if (e.first == k.s) v = e.second;
            S.push_back(v); break;
        }
        case PUTF: {
            const Const& k = mod->k[o.b]; Val v = pop(); Obj* r = pop().obj(); if (!r) { raise(std::string("null.") + k.s); break; }
            if (!*k.s3) { if (k.a >= 0 && k.a < (int)r->f.size()) r->f[k.a] = v; break; }
            if (k.fld && k.fld->set) { k.fld->set(*this, r, v); break; }
            bool had = false; for (auto& e : r->x) if (e.first == k.s) { e.second = v; had = true; }
            if (!had) r->x.push_back({k.s, v}); break;
        }
        case INVV: case INVS: case INVT: {
            const Const& k = mod->k[o.b]; const int want = k.a + (o.op != INVT);
            if ((int)S.size() < want) { raise("stack"); break; }
            std::vector<Val> v(S.end() - want, S.end()); S.resize(S.size() - want);
            if (o.op != INVT && !v[0].obj() && v[0].t != Val::Null) { S.push_back(k.fn ? k.fn(*this, v.data(), want) : v[0]); if (k.b == 'V') S.pop_back(); break; }   // a boxed number
            if (o.op != INVT && !v[0].obj()) { raise(std::string("null.") + k.s + "()"); break; }
            const Method* me = nullptr;
            if (o.op == INVV) { if (v[0].o->cls >= 0 && v[0].o->kind != K::Class) me = find(v[0].o->cls, k.s, k.s2); } else if (k.c >= 0) me = find(k.c, k.s, k.s2);
            Val r;
            if (me) r = me->code.empty() ? Val() : run(*me, v.data(), want);
            else if (o.op != INVT && v[0].o->kind == K::Lambda) r = callLambda(v[0].o, v.data() + 1, want - 1);
            else if (k.fn) r = k.fn(*this, v.data(), want);
            if (k.b != 'V') {
                if (r.t == Val::Null && k.b != 'L') r = k.b == 'U' ? Val::ob(alloc(K::Dummy)) : k.b == 'F' ? Val::fl(0) : k.b == 'J' ? Val::lo(0) : k.b == 'D' ? Val::db(0) : Val::in(0);
                S.push_back(r);
            }
            break;
        }
        case INDY: {
            const Const& k = mod->k[o.b];
            if (k.tag == 'B') { if ((int)S.size() < k.c) { raise("stack"); break; } Obj* f = alloc(K::Lambda); f->n = o.b; f->f.assign(S.end() - k.c, S.end()); S.resize(S.size() - k.c); S.push_back(Val::ob(f)); break; }
            const size_t cnt = std::strlen(k.s2); if (S.size() < cnt) { raise("stack"); break; }
            std::string out; size_t at = S.size() - cnt, i = 0; for (const char* q = k.s; *q; q++) if (*q == 1 && i < cnt) { out += text(*this, S[at + i], k.s2[i]); i++; } else out += *q;
            S.resize(at); S.push_back(str(out)); break;
        }
        case NEW: {
            const Const& k = mod->k[o.b];
            if (*k.s2) { const CardDef* d = findCardDef(k.s2); S.push_back(d && c ? wrapCard(c->makeCard(d)) : Val()); if (!d || !c) raise(std::string("no card ") + k.s2); break; }
            Obj* n = alloc(K::Plain); n->cls = k.a; n->s = k.s;
            if (k.a >= 0) {
                n->mod = mod;
                const Class& cl = mod->cls[k.a]; for (char t : cl.fields) n->f.push_back(t == 'L' ? Val() : t == 'F' ? Val::fl(0) : t == 'J' ? Val::lo(0) : t == 'D' ? Val::db(0) : Val::in(0));
                if (!std::strcmp(cl.game, "AbstractPower")) { n->kind = K::Power; n->power = newModPower(*this, n); n->p = n->power.get(); }
                if (!std::strcmp(cl.game, "AbstractGameAction")) { n->kind = K::Action; n->action = newModAction(*this, n); n->p = n->action.get(); }
            }
            S.push_back(Val::ob(n)); break;
        }
        case NEWARR: { const int len = pop().toI(); if (len < 0 || len > 20000) { raise("array size"); break; } Obj* a = alloc(K::List); a->f.assign(len, o.a == 'L' ? Val() : o.a == 'F' ? Val::fl(0) : o.a == 'J' ? Val::lo(0) : o.a == 'D' ? Val::db(0) : Val::in(0)); S.push_back(Val::ob(a)); break; }
        case LEN: { Obj* a = pop().obj(); if (!a) raise("null.length"); else S.push_back(Val::in((int)a->f.size())); break; }
        case CAST: break;
        case INSTOF: {
            const Const& k = mod->k[o.b]; Obj* r = pop().obj(); bool is = false;
            if (r) {
                if (k.a >= 0) for (int q = r->cls; q >= 0; q = mod->cls[q].super) is |= q == k.a;
                else if (*k.s2) is = r->kind == K::Card && r->p && !std::strcmp(((Card*)r->p)->def->id, k.s2);
                else { const char* t = k.s; is = r->s == t || (r->cls >= 0 && !std::strcmp(mod->cls[r->cls].game, t)) || (!std::strcmp(t, "AbstractPlayer") && r->kind == K::Creature && r->p && ((Creature*)r->p)->isPlayer)
                    || (!std::strcmp(t, "AbstractMonster") && r->kind == K::Creature && r->p && !((Creature*)r->p)->isPlayer) || (!std::strcmp(t, "AbstractCard") && r->kind == K::Card) || (!std::strcmp(t, "AbstractPower") && r->kind == K::Power); }
            }
            S.push_back(Val::in(is)); break;
        }
        case THROW: { Obj* e = pop().obj(); raise(e && !e->s.empty() ? e->s : "exception"); break; }
        }
        if (!thrown.empty()) {
            if (budget < 0) return {};
            bool caught = false; for (auto& ct : m.catches) if ((int)here >= ct.from && (int)here < ct.to) { Obj* e = alloc(K::Plain); e->s = thrown; thrown.clear(); S.clear(); S.push_back(Val::ob(e)); pc = ct.at; caught = true; break; }
            if (!caught) return {};
        }
    }
    return {};
}
} // namespace sts::modding
