// The mod interpreter on the PC: the converted example mod (tools/modconv/testmod) put into the card and relic tables and played, each
// effect against what its Java says; then every mod given, at random, and damaged files.  Usage: test_mods <mod folder>...
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include "content/cards.gen.cpp"
#include "content/content.h"
#include "core/character.h"
#include "core/rewards.h"
#include "modding/modding.h"
using namespace sts; using namespace sts::modding;
static int bad = 0, n = 0;
#define CHECK(x) do { n++; if (!(x)) { bad++; std::printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)
struct Fight { RunRngs r; Combat c; };
static std::unique_ptr<Fight> fight(std::initializer_list<const char*> deck, const char* relic = nullptr, const char* key = "3 Louse", int seed = 5) {
    auto f = std::make_unique<Fight>(); f->r = RunRngs{StsRandom(seed), StsRandom(seed), StsRandom(seed), StsRandom(seed), StsRandom(seed)};
    f->c.rng = &f->r; f->c.cls = PlayerClass::Ironclad; f->c.player.maxHealth = f->c.player.currentHealth = 80;
    for (const char* d : deck) { const CardDef* k = findCardDef(d); if (!k) { std::printf("no card %s\n", d); std::exit(1); } f->c.masterDeck.push_back(f->c.makeCard(k)); }
    if (relic) { f->c.relics.push_back(findRelicDef(relic)); f->c.relicCounter.push_back(relicInitialCounter(findRelicDef(relic))); }
    CHECK(buildEncounter(f->c, key)); f->c.start(); f->c.settle(); return f;
}
static bool play(Combat& c, const char* id, Monster* t) { c.energy = 9; for (int i = 0; i < (int)c.hand.size(); i++) if (!std::strcmp(c.hand[i]->def->id, id)) { const bool ok = c.play(i, t); c.settle(); return ok; } return false; }
// what the probe mod (testmod/probe) wrote down since the last time
static std::string heard() {
    for (auto& m : g_vm.mods) if (m->id == "probe") for (auto& v : m->statics) if (v.obj() && v.o->kind == K::Str && !v.o->s.compare(0, 4, "log:")) { std::string t = v.o->s.substr(4); v.o->s = "log:"; return t; }
    return "no log";
}
static bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }
static bool inOrder(const std::string& s, std::initializer_list<const char*> v) { size_t p = 0; for (const char* t : v) { p = s.find(t, p); if (p == std::string::npos) { std::printf("  not there, or not in its place: %s\n  in:%s\n", t, s.c_str()); return false; } p += std::strlen(t); } return true; }
static void probe() {                             // BaseMod's events and card modifiers, each where the PC's BaseMod has it
    const bool talk = std::getenv("TALK") != nullptr;
    { auto f = fight({"probe:Worn", "probe:Nap", "Strike_R", "Defend_R", "Bash", "Strike_R", "Strike_R"}, nullptr, "Cultist"); Combat& c = f->c; Monster* a = c.monsters[0].get(); a->maxHealth = a->currentHealth = 300;
      std::string l = heard(); if (talk) std::printf("start:%s\n", l.c_str()); CHECK(inOrder(l, {" OnStartBattle:", " battle1", " battle2", " OnPlayerTurnStart:", " OnPlayerTurnStartPostDraw:", " PostDraw:"})); CHECK(has(l, " OnPlayerTurnStart:"));
      c.hand.clear(); c.drawPile.clear(); auto give = [&](const char* id) { Card* k = c.makeCard(findCardDef(id)); c.hand.push_back(k); k->applyPowers(c); return k; }; heard();
      Card* w = give("probe:Worn"); give("Strike_R"); w->applyPowers(c); w->calculateCardDamage(c, a); CHECK(w->damage == 29 && w->block == 10 && w->magicNumber == 4 && w->baseDamage == 4); std::printf("Worn: %d damage, %d Block, %d\n", w->damage, w->block, w->magicNumber);
      CHECK(hasCardText(w) && cardText(w, "Worn", true) == "Worn12" && !hasCardText(c.hand[1]));
      Card* q = c.makeStatEquivalentCopy(*w); q->calculateCardDamage(c, a); CHECK(q->damage == 29);                        // what its constructor put on is there once
      CHECK(play(c, "probe:Worn", a)); l = heard(); if (talk) std::printf("play:%s\n", l.c_str()); CHECK(a->currentHealth == 271 && c.player.currentBlock == 10); CHECK(inOrder(l, {" OnCardUse:probe:Worn", " use1", " use2"})); CHECK(!has(l, "other"));
      c.hand.clear(); w = give("probe:Worn"); give("Strike_R"); heard(); play(c, "Strike_R", a); l = heard(); CHECK(inOrder(l, {" OnCardUse:Strike_R", " other1", " other2"}));
      // one put on in the fight: kept by a copy, gone with the others or by its name; 5 once played, 4 as the turn ends; 9 can't be played
      c.hand.clear(); w = give("probe:Worn"); auto nap = [&](int n) { Card* k = give("probe:Nap"); k->baseMagicNumber = k->magicNumber = n; CHECK(play(c, "probe:Nap", nullptr)); return heard(); };
      l = nap(3); CHECK(inOrder(l, {" applied3", " has3true"})); w->calculateCardDamage(c, a); CHECK(w->damage == (4 + 6) * 8 + 1); q = c.makeStatEquivalentCopy(*w); q->calculateCardDamage(c, a); CHECK(q->damage == 81); l = heard(); CHECK(has(l, " applied3"));
      l = nap(21); CHECK(has(l, " removed3") && !has(l, "removed1")); w->calculateCardDamage(c, a); CHECK(w->damage == 29); l = nap(22); CHECK(has(l, " removed1")); w->calculateCardDamage(c, a); CHECK(w->damage == (4 + 2) * 2);
      nap(5); heard(); play(c, "probe:Worn", a); l = heard(); CHECK(inOrder(l, {" use2", " removed5"})); CHECK(!has(l, "removed2"));
      c.hand.clear(); w = give("probe:Worn"); nap(9); c.energy = 9; CHECK(!w->hasEnoughEnergy(c)); nap(21); CHECK(w->hasEnoughEnergy(c));
      nap(4); w->flags |= CF_RETAIN; w->retain = true; c.discardPile.clear(); c.player.currentBlock = 0; const int hp = c.player.currentHealth; c.monsters[0]->move.intent = Intent::Attack; heard();
      c.endTurn(); c.settle(); l = heard(); if (talk) std::printf("turn:%s\n", l.c_str()); CHECK(inOrder(l, {" end1", " removed4", " PreMonsterTurn:", " OnPlayerTurnStart:", " PostEnergyRecharge:", " OnPlayerTurnStartPostDraw:"})); CHECK(has(l, " retained1")); (void)hp;
      // hit for 20: BaseMod's listener takes one off; max HP doubled; a potion; an exhausted card; a power
      c.player.currentBlock = 0; const int h0 = c.player.currentHealth; DamageInfo d; d.base = d.output = 20; d.type = DamageType::Thorns; c.player.damage(c, d); c.settle(); CHECK(c.player.currentHealth == h0 - 19); l = heard(); CHECK(has(l, " OnPlayerDamaged:20,20"));
      const int m0 = c.player.maxHealth; gainMaxHp(c, 5); CHECK(c.player.maxHealth == m0 + 10); CHECK(modMaxHp(-3) == -6); heard();
      const PotionDef* p = findPotion("example:KindlingFlask"); CHECK(p != nullptr); if (p) { CHECK(usePotion(c, *p, nullptr)); CHECK(c.player.powerAmount("example:Kindle") == 2); l = heard(); if (talk) std::printf("potion:%s\n", l.c_str()); CHECK(inOrder(l, {" PrePotionUse:example:KindlingFlask,2", " PostPotionUse:example:KindlingFlask", " PostPowerApply:example:Kindle,true", " OnPowersModified:"})); }
      c.hand.clear(); w = give("probe:Worn"); heard(); c.hand.clear(); c.moveToExhaustPile(w); c.settle(); l = heard(); CHECK(inOrder(l, {" PostExhaust:probe:Worn", " exhausted1"}));
      // asleep: no monster takes its turn
      c.hand.clear(); nap(20); c.player.currentBlock = 0; const int h1 = c.player.currentHealth; for (int i = 0; i < 3; i++) { c.endTurn(); c.settle(); } CHECK(c.player.currentHealth == h1); }
    // between fights
    heard(); std::vector<std::pair<const CardDef*, int>> deck = {{findCardDef("Strike_R"), 0}, {findCardDef("Bash"), 0}}; startingDeck(PlayerClass::Ironclad, deck); CHECK(deck.size() == 3 && !std::strcmp(deck[0].first->id, "Strike_R") && !std::strcmp(deck[1].first->id, "probe:Worn") && !std::strcmp(deck[2].first->id, "probe:Worn"));
    std::vector<std::string> rel = {"Burning Blood"}; startingRelics(PlayerClass::Ironclad, rel); CHECK(rel.size() == 2 && rel[1] == "Anchor"); CHECK(hearsRun());
    desk().player.gold = 99; for (RunEvent e : {RunEvent::PreStartGame, RunEvent::Dungeon, RunEvent::StartGame, RunEvent::StartAct, RunEvent::PostBattle, RunEvent::Death}) onRun(nullptr, e); CHECK(desk().player.gold == 106);
    onRelicGet(nullptr, findRelicDef("Anchor")); onPotionGet(nullptr, findPotion("Fire Potion")); CHECK(!onCampfire(nullptr));
    std::string l = heard(); if (talk) std::printf("run:%s\n", l.c_str()); CHECK(inOrder(l, {" PostCreateStartingDeck:", " PostCreateStartingRelics:", " PreStartGame:", " PostDungeonInitialize:", " StartGame:", " StartAct:", " PostBattle:", " PostDeath:", " RelicGet:Anchor", " PotionGet:Fire Potion", " PostCampfire:"}));
    { auto s = saved({}); CHECK(s.size() == 1 && s[0].first == "mod probe" && s[0].second.find_first_of("|\n") == std::string::npos); loadSaved({}, s); l = heard(); CHECK(l == " loaded a=b|c%;d 2"); }
}
int main(int argc, char** argv) {
    registerRedCards(); registerColorlessCards(); registerGreenCards(); registerBlueCards(); registerPurpleCards();
    std::vector<std::unique_ptr<Mod>> mods; std::string raw;
    for (int i = 1; i < argc; i++) { auto m = loadMod(argv[i]); if (!m) { std::printf("%s: no mod\n", argv[i]); return 1; } if (!m->error.empty()) { std::printf("%s: %s\n", argv[i], m->error.c_str()); return 1; } raw = m->blob; mods.push_back(std::move(m)); }
    const int had = kCardDefCount, hadR = kRelicDefCount; installMods(std::move(mods));
    std::printf("%d cards and %d relics added\n", kCardDefCount - had, kRelicDefCount - hadR);
    CHECK(ownRelics() == hadR);
    if (findCardDef("probe:Worn")) probe();
    else if (findCardDef("example:SparkStrike")) {
        { // Hone: the Attacks in hand deal 3 more, the next time they are played
          auto f = fight({"example:Hone", "Strike_R", "Defend_R", "example:Tally"}); Combat& c = f->c; for (auto& m : c.monsters) { m->powers.clear(); m->maxHealth = m->currentHealth = 100; } Monster* a = c.monsters[0].get();
          Card *s = nullptr, *d = nullptr, *t = nullptr; for (Card* k : c.hand) { if (!std::strcmp(k->def->id, "Strike_R")) s = k; if (!std::strcmp(k->def->id, "Defend_R")) d = k; if (!std::strcmp(k->def->id, "example:Tally")) t = k; }
          int v = 0, b = 0; bool up = false; CHECK(cardNumberOf("example:Tally", t, v, b, up) && v == 8 && b == 2 && !up && !cardNumberOf("example:None", t, v, b, up));
          CHECK(!hasCardText(s)); CHECK(play(c, "example:Hone", nullptr)); CHECK(hasCardText(s) && !hasCardText(d)); std::printf("%s\n", cardText(s, "Deal !D! damage.", false).c_str()); CHECK(cardText(s, "Deal !D! damage.", false) == "Honed 3. NL Deal !D! damage.");
          CHECK(play(c, "Strike_R", a)); CHECK(a->currentHealth == 91); CHECK(!hasCardText(s)); CHECK(play(c, "example:Tally", nullptr)); CHECK(c.player.currentBlock == 4); }
        { // the potion: 2 Kindle, 4 with Sacred Bark, and its words with it; drawn by the class's list
          const PotionDef* p = findPotion("example:KindlingFlask"); CHECK(p && modPotion(p) && !std::strcmp(modPotion(p)->like, "Energy Potion")); setPotionClass(PlayerClass::Ironclad); bool in = false; for (int i = 0; i < potionListSize(); i++) in |= potionAt(i) == p; CHECK(in && potionListSize() == 34);
          auto f = fight({"Strike_R"}, "SacredBark"); CHECK(usePotion(f->c, *p, nullptr)); CHECK(f->c.player.powerAmount("example:Kindle") == 4); CHECK(has(potionWords(p, &f->c), "#b4 #y")); CHECK(has(potionWords(p, &desk()), "#b2 #y")); CHECK(!canUsePotionOutside(*p, false)); }
        { // Ledger: a Block for each combat won, also after saving
          const RelicDef* r = findRelicDef("example:Ledger"); newRun(); { auto f = fight({"Strike_R"}, "example:Ledger"); CHECK(f->c.player.currentBlock == 0); relicOnVictory(f->c, 0); } auto s = saved({r}); CHECK(s.size() == 1 && s[0].second == "i1;"); newRun(); s[0].second = "i6;"; loadSaved({r}, s); auto f = fight({"Strike_R"}, "example:Ledger"); CHECK(f->c.player.currentBlock == 6); newRun(); }
        CHECK(g_vm.mods[0]->keywords.size() == 1 && !std::strcmp(g_vm.mods[0]->keywords[0].names, "honed"));
        { auto f = fight({"example:SparkStrike", "example:ChainSweep", "example:Siphon", "example:Kindle", "example:SecondHelping"}); Combat& c = f->c; for (auto& m : c.monsters) { m->powers.clear(); m->maxHealth = m->currentHealth = 60; }
          Monster *a = c.monsters[0].get(), *b = c.monsters[1].get();
          CHECK(play(c, "example:SparkStrike", a)); CHECK(a->currentHealth == 53 && a->powerAmount("Vulnerable") == 1);
          CHECK(play(c, "example:ChainSweep", nullptr)); CHECK(a->currentHealth == 53 - 13 && b->currentHealth == 51 && c.player.currentBlock == 9);      // 9 x 1.5; 3 Block for each of the three
          CHECK(play(c, "example:Siphon", b)); CHECK(b->currentHealth == 45 && c.player.currentBlock == 15 && c.exhaustPile.size() == 1);
          CHECK(play(c, "example:Kindle", nullptr)); CHECK(c.player.powerAmount("example:Kindle") == 2);
          const int hand = (int)c.hand.size(), blk = c.player.currentBlock; CHECK(play(c, "example:SecondHelping", nullptr)); CHECK(c.player.currentBlock == blk + 6 && (int)c.hand.size() == hand - 1);   // no two other skills: no card
          std::string nm, ds, im; CHECK(powerText(*c.player.getPower("example:Kindle"), nm, ds, im)); CHECK(nm == "Kindle" && ds.find("2") != std::string::npos && !im.empty()); std::printf("Kindle: %s (%s)\n", ds.c_str(), im.c_str()); }
        { // Kindle counts two attacks; the counter starts again each turn
          auto f = fight({"example:Kindle", "Strike_R", "Strike_R", "Strike_R", "Strike_R"}); Combat& c = f->c; for (auto& m : c.monsters) { m->powers.clear(); m->maxHealth = m->currentHealth = 200; } Monster* a = c.monsters[0].get();
          play(c, "example:Kindle", nullptr); play(c, "Strike_R", a); CHECK(!c.player.hasPower("Strength")); play(c, "Strike_R", a); CHECK(c.player.powerAmount("Strength") == 2); play(c, "Strike_R", a); CHECK(c.player.powerAmount("Strength") == 2);
          c.endTurn(); c.settle(); play(c, "Strike_R", a); CHECK(c.player.powerAmount("Strength") == 2); play(c, "Strike_R", a); CHECK(c.player.powerAmount("Strength") == 4); }
        { // Second Helping with two other skills in hand; upgraded: 8 Block, two cards
          auto f = fight({"example:SecondHelping", "Defend_R", "Defend_R", "Strike_R", "Strike_R", "Strike_R", "Strike_R", "Strike_R"}); Combat& c = f->c; c.settle();
          for (auto* k : c.drawPile) c.hand.push_back(k); c.drawPile.clear(); while (c.hand.size() > 5) { Card* k = nullptr; for (auto it = c.hand.begin(); it != c.hand.end(); ++it) if (!std::strcmp((*it)->def->id, "Strike_R")) { k = *it; c.hand.erase(it); break; } c.drawPile.push_back(k); }
          for (auto* k : c.hand) if (!std::strcmp(k->def->id, "example:SecondHelping")) k->upgrade();
          play(c, "example:SecondHelping", nullptr); CHECK(c.player.currentBlock == 8 && c.hand.size() == 6); }
        { // upgrades, as the constructor and upgrade() give them
          auto f = fight({"Strike_R"}); auto up = [&](const char* id) { Card* k = f->c.makeCard(findCardDef(id)); k->upgrade(); return k; };
          CHECK(up("example:SparkStrike")->baseDamage == 9 && up("example:SparkStrike")->baseMagicNumber == 2 && up("example:ChainSweep")->baseDamage == 12 && up("example:Siphon")->baseMagicNumber == 9 && up("example:Kindle")->cost == 0 && up("example:SecondHelping")->baseBlock == 8);
          CHECK(f->c.makeCard(findCardDef("example:SparkStrike"))->flags & CF_TAG_STRIKE); CHECK(f->c.makeCard(findCardDef("example:Siphon"))->flags & CF_EXHAUST); }
        { // Warm Stone: 4 Block as the fight starts, a card at every fifth played
          auto f = fight({"Anger", "Anger", "Anger", "Anger", "Anger", "Anger", "Strike_R", "Strike_R"}, "example:WarmStone"); Combat& c = f->c; for (auto& m : c.monsters) m->maxHealth = m->currentHealth = 200;
          CHECK(c.player.currentBlock == 4 && c.relicCounter[0] == 0); int k = 0; for (; k < 4; k++) { c.energy = 9; c.play(0, c.monsters[0].get()); c.settle(); } CHECK(c.relicCounter[0] == 4); const int h = (int)c.hand.size(); c.energy = 9; c.play(0, c.monsters[0].get()); c.settle(); CHECK(c.relicCounter[0] == 0 && (int)c.hand.size() == h); }
        { // the game's own classes that the port has no name for, taken in with the mod: ModifyDamageAction, IntangiblePlayerPower, GainStrengthPower, BufferPower
          auto f = fight({"example:Whet", "example:Veil", "example:Bide", "Strike_R", "Strike_R"}); Combat& c = f->c; for (auto& m : c.monsters) { m->powers.clear(); m->maxHealth = m->currentHealth = 200; } Monster* a = c.monsters[0].get();
          CHECK(play(c, "example:Whet", a)); CHECK(a->currentHealth == 195); Card* w = c.discardPile.back(); CHECK(w->baseDamage == 8 && !std::strcmp(w->def->id, "example:Whet"));
          CHECK(play(c, "example:Bide", nullptr)); CHECK(c.player.powerAmount("Buffer") == 1 && !c.player.hasPower("Strength"));
          DamageInfo d; d.base = d.output = 20; d.type = DamageType::Thorns; c.player.damage(c, d); c.settle(); CHECK(c.player.currentHealth == 80 && !c.player.hasPower("Buffer"));
          CHECK(play(c, "example:Veil", nullptr)); CHECK(c.player.powerAmount("IntangiblePlayer") == 1); d.output = 20; c.player.damage(c, d); c.settle(); CHECK(c.player.currentHealth == 79);
          c.endTurn(); c.settle(); CHECK(c.player.powerAmount("Strength") == 2 && !c.player.hasPower("IntangiblePlayer")); c.player.currentHealth = 80; c.player.currentBlock = 0; d.output = 20; c.player.damage(c, d); c.settle(); CHECK(c.player.currentHealth == 60); }
        { // Heavy Lamp: onEquip's energy; a new run's Warm Stone is a new one
          CHECK(relicMasterEnergy(findRelicDef("example:HeavyLamp")) == 1 && relicMasterHandSize(findRelicDef("example:HeavyLamp")) == 0 && relicMasterEnergy(findRelicDef("example:WarmStone")) == 0);
          const RelicDef* ws = findRelicDef("example:WarmStone"); CHECK(g_vm.wraps.count(ws) == 1); { auto f = fight({"Strike_R"}); CHECK(g_vm.wraps.count(ws) == 1); } newRun(); CHECK(g_vm.wraps.count(ws) == 0); }
    }
    { // off: in no pool; on again: in them
      auto inPools = [] { int k = 0; for (int i = 0; i < kCardLibraryOrderCount; i++) k += modOfCard(&kCardDefs[kCardLibraryOrder[i]]) != nullptr; return k; };
      const int all = inPools(); CHECK(all == kCardDefCount - had); for (auto& m : g_vm.mods) m->on = false; applyMods(); CHECK(inPools() == 0); RelicPools p; StsRandom r(1); initRelicPools(p, RelicColor::Red, r); for (auto* d : p.common) CHECK(!modOfRelic(d)); for (auto& m : g_vm.mods) m->on = true; applyMods(); CHECK(inPools() == all); }
    // every mod's cards at random, with its relics
    std::mt19937 g(7); const auto t0 = std::chrono::steady_clock::now(); long plays = 0; size_t most = 0;
    for (int s = 0; s < 300; s++) {
        auto f = std::make_unique<Fight>(); f->r = RunRngs{StsRandom(s), StsRandom(s + 1), StsRandom(s + 2), StsRandom(s + 3), StsRandom(s + 4)}; Combat& c = f->c; c.rng = &f->r; c.cls = PlayerClass::Ironclad; c.player.maxHealth = c.player.currentHealth = 300;
        heard();
        for (int i = had; i < kCardDefCount; i++) for (int q = 0; q < 2; q++) c.masterDeck.push_back(c.makeCard(&kCardDefs[i], g() % 2)); while (c.masterDeck.size() > 25) c.masterDeck.erase(c.masterDeck.begin() + g() % c.masterDeck.size()); c.masterDeck.push_back(c.makeCard(findCardDef("Strike_R")));
        for (int i = hadR; i < kRelicDefCount; i++) { c.relics.push_back(&kRelicDefs[i]); c.relicCounter.push_back(relicInitialCounter(&kRelicDefs[i])); }
        const char* const keys[] = {"3 Louse", "Gremlin Nob", "Cultist", "Automaton"}; buildEncounter(c, keys[s % 4]); c.start(); c.settle();
        for (int t = 0; t < 12 && !c.player.isDying && !c.areMonstersBasicallyDead(); t++) {
            for (int q = 0; q < 12 && !c.hand.empty(); q++) { c.energy = 5; Monster* m = c.monsters[g() % c.monsters.size()].get(); if (m->isDeadOrEscaped()) continue; plays += c.play(g() % c.hand.size(), m); c.settle(); if (c.areMonstersBasicallyDead()) break; }
            if (!c.areMonstersBasicallyDead()) { c.endTurn(); c.settle(); } most = std::max(most, g_vm.heap.size()); }
    }
    std::printf("%ld cards played at random, %.1f us each, at most %zu objects\n", plays, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / std::max(1l, plays), most);
    for (auto& e : g_vm.errors) { std::printf("  %s\n", e.c_str()); bad++; }
    // damaged files: refused, or harmless to read
    int refused = 0; for (int i = 0; i < 20000 && !raw.empty(); i++) { std::string b = raw; for (int q = 1 + g() % 3; q--;) b[g() % b.size()] = (char)g(); if (g() % 4 == 0) b.resize(g() % b.size()); Mod m; refused += !parseMod(m, b); for (auto& v : m.statics) if (v.obj()) v.o->pins--; if (i % 200 == 0) g_vm.collect(); }
    std::printf("20000 damaged files: %d refused\n%d checks, %d failed\n", refused, n, bad); return bad != 0;
}
