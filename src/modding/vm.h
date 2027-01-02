// Runs the code of converted PC mods (tools/modconv): the mod's own Java methods, as 32-bit instructions, against the port's cards,
// powers, actions and creatures. Java objects are Obj; those that stand for something of the port hold a pointer to it. No 3DS
// headers: built and tested on the PC too.
#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "core/combat.h"
#include "core/potion.h"

namespace sts::modding {

constexpr uint32_t kModFormat = 3;

struct Obj; struct Mod;
struct Val {
    enum T : uint8_t { Null, I, F, J, D, O } t = Null;
    union { int32_t i; float f; int64_t j; double d; Obj* o; };
    Val() : j(0) {}
    static Val in(int v) { Val x; x.t = I; x.i = v; return x; }
    static Val fl(float v) { Val x; x.t = F; x.f = v; return x; }
    static Val lo(int64_t v) { Val x; x.t = J; x.j = v; return x; }
    static Val db(double v) { Val x; x.t = D; x.d = v; return x; }
    static Val ob(Obj* v) { Val x; if (v) { x.t = O; x.o = v; } return x; }
    Obj* obj() const { return t == O ? o : nullptr; }
    int toI() const { return t == I ? i : t == F ? (int)f : t == J ? (int)j : t == D ? (int)d : 0; }
    float toF() const { return t == I ? (float)i : t == F ? f : t == J ? (float)j : t == D ? (float)d : 0; }
    bool wide() const { return t == J || t == D; }
};

enum class K : uint8_t { Plain, Str, Enum, List, Map, Iter, Lambda, Card, Creature, Power, Action, Damage, Group, Rng, Relic, Class, Dummy, Potion };
struct Obj {
    K kind = K::Plain; bool mark = false, up = false; int pins = 0;
    int cls = -1;                                 // the mod's class, -1: none of its own
    int n = 0;                                    // an enum's ordinal, an iterator's place, a relic's slot
    Mod* mod = nullptr;                           // whose class it is, once known
    void* p = nullptr;                            // the port's Card, Creature, Power, Action, pile or random stream
    std::vector<Val> f;                           // the mod's fields; a list's or array's items; a lambda's captures
    std::string s;                                // a string; an enum's "Type.NAME"; a class's name
    std::unique_ptr<Power> power; ActionPtr action;   // made, and not handed over yet
    DamageInfo info;
    std::vector<std::pair<std::string, Val>> x;   // a game's field the port has no place for, by name
};

struct Insn { uint8_t op, a; uint16_t b; };
struct Method { const char* name; const char* desc; bool isStatic; uint16_t locals; std::vector<Insn> code; struct Catch { int from, to, at; const char* type; }; std::vector<Catch> catches; int cls; };
struct Class { const char* name; int super; const char* game; std::vector<char> fields; std::vector<Method> methods; };   // game: the first of the game's classes above it
struct VM;
using Native = Val (*)(VM&, Val* a, int n);      // a[0]: the object, unless the method is static
using Getter = Val (*)(VM&, Obj*); using Setter = void (*)(VM&, Obj*, Val);
struct NativeField { const char* key; Getter get; Setter set; };
Native findNative(const char* key);
const NativeField* findNativeField(const char* key);

struct Const {
    char tag = 'N'; Val v; int a = 0, b = 0, c = 0, d = 0;
    const char* s = ""; const char* s2 = ""; const char* s3 = "";
    std::vector<int> l;                           // an array's or object's items, a switch's cases
    Native fn = nullptr; const NativeField* fld = nullptr;
};

struct Mod {
    std::string id, name, dir, author, version, about; bool on = true;
    std::string blob; std::vector<const char*> str; std::vector<Const> k; std::vector<Class> cls; std::vector<Val> statics;
    struct Card { CardDef def; const char* name; const char* desc; const char* upDesc; const char* art; int cls, fields, upFields; bool pool, modified; };   // modified: its constructor puts card modifiers on it
    struct Relic { RelicDef def; const char* name; const char* flavor; const char* desc; const char* img; int cls, fields, counter, energy, hand; };
    struct PowerInfo { const char* id; const char* name; const char* img; int cls; };
    std::vector<Card> cards; std::vector<Relic> relics; std::vector<PowerInfo> powers; std::vector<UpgradeOp> ups;
    // BaseMod's: objects that live as long as the mod does (by their constants), those of them that listen (to one event, or "" for all
    // they can hear), work out a number on cards, or keep something in the save; keywords; potions
    struct Kept { int k; Obj* o; }; struct Use { int kept; const char* key; };
    struct Keyword { const char* names; const char* title; const char* desc; };            // names: joined by |, in lower case
    struct Potion { PotionDef def; const char* name; const char* desc; const char* img; const char* like; int cls, fields, only; };   // like: the game's own in the same bottle; only: a class's, or -1
    std::vector<Kept> kepts; std::vector<Use> subs, vars, saves; std::vector<Keyword> keywords; std::vector<Potion> potions;
    struct Option { std::string key, text; bool def; };    // mod.txt's option=<key>|<0 or 1>|<what it does>: the switches of a mod the port has built in
    std::vector<Option> options; std::vector<std::pair<std::string, std::string>> texts;   // text=<key>|<words>
    std::string error;
    bool plays() const { return !cards.empty() || !relics.empty() || !powers.empty() || !cls.empty() || !potions.empty(); }   // adds to the game: false for one that only shows things
};
bool parseMod(Mod& m, std::string data);         // false: m.error says why

// The one interpreter: every mod that is on, and what its objects are to each other.
struct VM {
    std::vector<std::unique_ptr<Mod>> mods; Mod* mod = nullptr;   // mod: whose code runs
    Combat* c = nullptr; const Card* inUse = nullptr;
    std::vector<std::unique_ptr<Obj>> heap; std::unordered_map<const void*, Obj*> wraps; std::unordered_map<std::string, Obj*> enums;
    int depth = 0, budget = 0; std::string thrown; std::vector<std::string> errors;   // what went wrong, for the Mods screen

    Obj* alloc(K k) { heap.push_back(std::make_unique<Obj>()); heap.back()->kind = k; return heap.back().get(); }
    Val str(const std::string& s) { Obj* o = alloc(K::Str); o->s = s; return Val::ob(o); }
    Val enumOf(const char* type, const char* const* names, int count, int i);
    Val enumNamed(const std::string& full, int ordinal);
    Val wrap(K k, void* p);                       // the one object that stands for p
    Val wrapCard(Card* k);
    void gone(const void* p);                     // p is no more: its object points at nothing
    void raise(const std::string& what) { if (thrown.empty()) thrown = what; }
    Val literal(int k);                           // a constant, made new where it can be changed
    Obj* kept(int i);                             // the running mod's i-th lasting object
    void fill(Obj* o, const Const& k);
    const Method* find(int cls, const char* name, const char* desc) const;
    const Method* findNamed(int cls, const char* name) const;
    Val run(const Method& m, Val* args, int n);
    Val callLambda(Obj* f, Val* args, int n);
    Val callMethod(Mod* m, const Method* me, Obj* self, std::initializer_list<Val> args);   // from the port: the top of a call
    void collect();
    void startCombat(Combat& cc);
};
extern VM g_vm;

Creature* creatureOf(const Val& v); Card* cardOf(const Val& v); Power* powerOf(const Val& v);
std::string text(VM& vm, const Val& v, char type = 0);   // String.valueOf
std::unique_ptr<Power> newModPower(VM& vm, Obj* self);   // tied to its object both ways
ActionPtr newModAction(VM& vm, Obj* self);
Mod* modOfCard(const CardDef* d, int* index = nullptr); Mod* modOfRelic(const RelicDef* d, int* index = nullptr);
Obj* relicObjOf(const RelicDef* d, Mod*& m);      // a mod's relic's own object, made the first time; its slot is left alone
// basemod.cpp, for the mods' code
enum class CardModOp { Add, Remove, RemoveById, RemoveAll, Has, ById, List, Copy, Modified };
Val cardMod(VM& m, Val* a, int n, CardModOp op);
void subscribe(Obj* o, const char* iface, bool on);
Combat& desk();                                   // stands in for a fight between them
int potionPotency(Obj* o);
bool deckOpen();                                  // the starting deck is being put together: the one time a mod can change the deck
Val stanceVal(VM& m, int s);                      // an AbstractStance, for its ID
} // namespace sts::modding
