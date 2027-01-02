// Hand-ported content (behaviour). Card numbers come from the generated table (cards.gen.cpp); what a card does and
// how a monster decides live here until the codegen can emit them.
#pragma once
#include "core/combat.h"
#include "core/monsterlist.h"

namespace sts {

void registerRedCards();          // Strike_R, Defend_R, Bash
void registerColorlessCards();    // cards/colorless (src/content/cards_colorless.cpp)
void registerGreenCards();        // cards/green and the Shiv (src/content/cards_green.cpp)
extern const char* const kGreenCardIds[];   // the Silent's cards ported so far (their pools are limited to these)
extern const int kGreenCardIdCount;
const Card* nightmareCard(const Power& p);    // the card Night Terror's power copies (its tip names it)
void registerBlueCards();         // cards/blue, batch 1: starters and commons (src/content/cards_blue.cpp)
extern const char* const kBlueCardIds[];
extern const int kBlueCardIdCount;
void registerPurpleCards();       // cards/purple, batch 1: starters and commons, and Miracle and Insight (src/content/cards_purple.cpp)

struct JawWorm : Monster {
    int bellowBlock, chompDmg, thrashDmg, thrashBlock, bellowStr;
    bool firstMove = true, hardMode;
    JawWorm(Combat& c, bool hard = false);
    void usePreBattleAction(Combat&) override;
    void takeTurn(Combat&) override; void die(Combat&, bool) override;
    void getMove(Combat&, int num) override;
};

struct Cultist : Monster {
    int ritualAmount;
    bool firstMove = true, talky = true;             // Cultist(x, y, false): no Incantation sound or line (the City's)
    explicit Cultist(Combat& c);
    void takeTurn(Combat&) override; void die(Combat&, bool) override;
    void getMove(Combat&, int num) override;
};

// Fuzzy louses: Bite, or rear up (Normal gains Strength, Defensive applies Weak). Curl Up from usePreBattleAction.
struct Louse : Monster {
    bool defensive, isOpen = true;
    int biteDamage;
    Louse(Combat& c, bool defensive, float x, float y);
    void usePreBattleAction(Combat&) override;
    void takeTurn(Combat&) override;
    void getMove(Combat&, int num) override;
    void changeState(Combat&, const char* state) override;
};

// Small and medium slimes (no Split; that is the large ones). Constructed with the encounter's offsets. A medium slime
// with hp >= 0 is the original's 4-argument constructor (a large slime's split): that HP, no monsterHpRng draw.
struct SpikeSlimeS : Monster { SpikeSlimeS(Combat& c, float x, float y); void takeTurn(Combat&) override; void getMove(Combat&, int) override; };
struct AcidSlimeS  : Monster { AcidSlimeS(Combat& c, float x, float y);  void takeTurn(Combat&) override; void getMove(Combat&, int) override; };
struct SpikeSlimeM : Monster { SpikeSlimeM(Combat& c, float x, float y, int hp = -1); void takeTurn(Combat&) override; void getMove(Combat&, int) override; };
struct AcidSlimeM  : Monster { AcidSlimeM(Combat& c, float x, float y, int hp = -1);  void takeTurn(Combat&) override; void getMove(Combat&, int) override; };

// ---- Act 1 strong pool (exordium_strong.cpp) ----
struct SlaverBlue : Monster { SlaverBlue(Combat& c, float x, float y); void takeTurn(Combat&) override; void getMove(Combat&, int) override; void die(Combat&, bool) override; };
struct SlaverRed : Monster {
    bool usedEntangle = false, firstTurn = true;
    SlaverRed(Combat& c, float x, float y); void takeTurn(Combat&) override; void getMove(Combat&, int) override; void die(Combat&, bool) override;
    void changeState(Combat&, const char* state) override;
};
// Looter and Mugger: stolenGold goes back into the rewards if it dies
int echoDoubled(const Power* p);      // EchoPower.cardsDoubledThisTurn
struct Thief : Monster { int goldAmt = 15, slashCount = 0, stolenGold = 0; };
struct Looter : Thief {
    Looter(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override; void die(Combat&, bool) override;
};
struct FungiBeast : Monster {
    void changeState(Combat&, const char* state) override; void damage(Combat&, DamageInfo&) override;
    int strAmt;
    FungiBeast(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};
// Gremlins: one move each (Wizard charges), and an escape branch (99) the original only reaches via escapeNext/deathReact.
struct GremlinWarrior : Monster {
    GremlinWarrior(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override; void die(Combat&, bool) override;
};
struct GremlinThief : Monster { GremlinThief(Combat& c, float x, float y); void takeTurn(Combat&) override; void getMove(Combat&, int) override; void die(Combat&, bool) override; };
struct GremlinFat : Monster { GremlinFat(Combat& c, float x, float y); void takeTurn(Combat&) override; void getMove(Combat&, int) override; void die(Combat&, bool) override; };
struct GremlinTsundere : Monster {
    int blockAmt;
    GremlinTsundere(Combat& c, float x, float y); void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};
struct GremlinWizard : Monster {
    int currentCharge = 1;
    GremlinWizard(Combat& c, float x, float y); void takeTurn(Combat&) override; void getMove(Combat&, int) override; void die(Combat&, bool) override;
};
// ---- The City, weak pool (city.cpp) ----
std::unique_ptr<Power> makeFlight(Creature* owner, int amount);   // FlightPower (Byrd)
std::unique_ptr<Power> makeHex(Creature* owner, int amount);      // HexPower (Chosen)
struct SphericGuardian : Monster {
    bool firstMove = true, secondMove = true;
    SphericGuardian(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override; void die(Combat&, bool) override;
};
struct Chosen : Monster {
    bool firstTurn = true, usedHex = false;
    Chosen(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override; void die(Combat&, bool) override;
};
struct ShelledParasite : Monster {
    bool firstMove = true;
    ShelledParasite(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override;
};
struct Byrd : Monster {
    bool firstMove = true, isFlying = true; int flightAmt, peckCount;
    Byrd(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void die(Combat&, bool) override;
};
struct Mugger : Thief {
    Mugger(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void die(Combat&, bool) override;
    void playSfx(Combat&);
};
// ---- The City, strong pool (city_strong.cpp) ----
std::unique_ptr<Power> makeMalleable(Creature* owner, int amount);   // MalleablePower (Snake Plant)
struct SnakePlant : Monster {
    SnakePlant(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override;
};
struct Snecko : Monster {
    bool firstTurn = true;
    Snecko(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override; void die(Combat&, bool) override;
};
struct Centurion : Monster {
    int blockAmount;
    Centurion(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override;
};
struct Healer : Monster {
    int strAmt, healAmt;
    Healer(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override; void die(Combat&, bool) override;
};
// The Masked Bandits event's fight (city_strong.cpp): Romeo, Bear and Pointy
struct BanditBear : Monster {
    int maulDmg, lungeDmg, conReduction;
    BanditBear(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override; void die(Combat&, bool) override;
};
struct BanditLeader : Monster {
    int weakAmount;
    BanditLeader(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override;
};
struct BanditPointy : Monster {
    BanditPointy(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override;
};
// ---- The City, elites (city_elites.cpp) ----
std::unique_ptr<Monster> makeGremlin(Combat& c, const std::string& key, float x, float y);   // MonsterHelper.getGremlin
struct GremlinLeader : Monster {
    Monster* gremlins[3] = {nullptr, nullptr, nullptr};   // the summon slots (GremlinLeader.POSX / POSY)
    int strAmt, blockAmt;
    explicit GremlinLeader(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override; void die(Combat&, bool) override;
    int numAliveGremlins(const Combat&) const;
};
struct Taskmaster : Monster {
    int woundCount;
    Taskmaster(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override; void die(Combat&, bool) override;
};
struct BookOfStabbing : Monster {
    int stabCount = 1;
    explicit BookOfStabbing(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override; void die(Combat&, bool) override;
};
// ---- The City, bosses (city_bosses.cpp) ----
struct Champ : Monster {
    int slashDmg, slapDmg, strAmt, forgeAmt, blockAmt, numTurns = 0, forgeTimes = 0, forgeThreshold = 2;
    bool thresholdReached = false, firstTurn = true;
    explicit Champ(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override; void die(Combat&, bool) override;
};
struct BronzeAutomaton : Monster {
    int blockAmt, strAmt, numTurns = 0; bool firstTurn = true;
    explicit BronzeAutomaton(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void die(Combat&, bool) override;
};
const Card* stasisCard(const Power& p);              // the card a Bronze Orb's Stasis holds (the tip names it)
struct BronzeOrb : Monster {
    int count; bool usedStasis = false;              // count: which way it bobs (the UI)
    BronzeOrb(Combat& c, float x, float y, int count);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};
struct TheCollector : Monster {
    int blockAmt, strAmt, megaDebuffAmt, turnsTaken = 0; bool ultUsed = false, initialSpawn = true;
    float spawnX = -100.0f;
    Monster* slots[2] = {nullptr, nullptr};          // enemySlots 1 and 2
    explicit TheCollector(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void die(Combat&, bool) override;
    bool isMinionDead() const;
};
struct TorchHead : Monster {
    TorchHead(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};
// Large slimes: at half HP or less they switch to Split, then die and spawn two medium slimes with their current HP.
struct LargeSlime : Monster {
    bool acid, splitTriggered = false;
    float saveX, saveY;
    LargeSlime(Combat& c, bool acid, float x, float y);
    LargeSlime(Combat& c, bool acid, float x, float y, int hp);   // (x, y, poisonAmount 0, newHealth): the Slime Boss's split, no HP roll
    void damage(Combat&, DamageInfo&) override;
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};
// Medium slimes made by a split: given HP, no HP roll.
std::unique_ptr<Monster> makeSplitSlime(Combat& c, bool acid, float x, float y, int hp);

// ---- Act 1 bosses (exordium_bosses.cpp) ----
struct SlimeBoss : Monster {
    bool firstTurn = true;
    explicit SlimeBoss(Combat& c);
    void usePreBattleAction(Combat&) override;
    void damage(Combat&, DamageInfo&) override;
    void takeTurn(Combat&) override; void getMove(Combat&, int) override; void die(Combat&, bool) override;
};

struct TheGuardian : Monster {
    int dmgThreshold, dmgTaken = 0;
    bool isOpen = true, closeUpTriggered = false;
    explicit TheGuardian(Combat& c);
    void usePreBattleAction(Combat&) override;
    void damage(Combat&, DamageInfo&) override;
    void changeState(Combat&, const char* state) override;
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};

// Hexaghost: six orbs light up one a turn; with all six it casts Inferno, which puts them out. `orbs` is display state
// (HexaghostOrb: 0 hidden, 1 lit, 2 out) the core keeps because the moves drive it.
struct Hexaghost : Monster {
    bool activated = false, burnUpgraded = false;
    int orbActiveCount = 0, searBurnCount, strAmount;
    int8_t orbs[6] = {0, 0, 0, 0, 0, 0};
    explicit Hexaghost(Combat& c);
    void usePreBattleAction(Combat&) override;
    void changeState(Combat&, const char* state) override;
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};

// ---- Act 1 elites (exordium_elites.cpp) ----
struct GremlinNob : Monster {
    bool usedBellow = false, canVuln;
    GremlinNob(Combat& c, float x, float y, bool canVuln = true);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};
// Asleep with Metallicize 8; wakes after three idle turns or when its HP changes (stunned for a turn), then alternates
// Attack and Siphon Soul (-1 Strength and Dexterity, -2 at A18).
struct Lagavulin : Monster {
    int attackDmg, debuff, idleCount = 0, debuffTurnCount = 0;
    bool isOut = false, asleep, isOutTriggered = false;
    Lagavulin(Combat& c, bool asleep);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char* state) override;
    void damage(Combat&, DamageInfo&) override;
    void die(Combat&, bool triggerRelics = true) override;
};
// Its first move depends on its slot (even: Bolt, two Dazed; odd: Beam); then it alternates.
struct Sentry : Monster {
    void changeState(Combat&, const char* state) override; void damage(Combat&, DamageInfo&) override;
    int beamDmg, dazedAmt; bool firstMove = true;
    Sentry(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};

// MonsterHelper.getEncounter for the encounters ported so far (encounters.cpp), drawing from miscRng exactly as the
// original does; the strong helpers construct every candidate (monsterHpRng draws) before picking one. Returns false
// (and adds nothing) for an unknown key.
bool buildEncounter(Combat& c, const char* key);
extern const char* const kAct1WeakEncounters[];     // Exordium.generateWeakEnemies, in its order
extern const int kAct1WeakEncounterCount;
extern const char* const kAct1StrongEncounters[];   // Exordium.generateStrongEnemies, in its order
extern const int kAct1StrongEncounterCount;
extern const char* const kAct1EliteEncounters[];    // Exordium.generateElites: "Gremlin Nob", "Lagavulin", "3 Sentries"
extern const int kAct1EliteEncounterCount;

// ---- The Beyond, weak pool (beyond.cpp) ----
struct Darkling : Monster {
    bool firstMove = true;
    Darkling(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override; void die(Combat&, bool) override;
};
struct OrbWalker : Monster {
    OrbWalker(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override;
};
struct Repulsor : Monster {
    Repulsor(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};
struct Spiker : Monster {
    int startingThorns, thornsCount = 0;
    Spiker(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};
struct Exploder : Monster {
    int turnCount = 0;
    Exploder(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
};

// ---- The Beyond, strong pool (beyond.cpp) ----
struct SpireGrowth : Monster {
    explicit SpireGrowth(Combat& c);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override;
};
struct Transient : Monster {
    int count = 0, startingDeathDmg;
    explicit Transient(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override;
};
struct Maw : Monster {
    bool roared = false; int turnCount = 1, strUp, terrifyDur;
    Maw(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override; void die(Combat&, bool) override;
};
struct WrithingMass : Monster {
    bool firstMove = true, usedMegaDebuff = false;
    explicit WrithingMass(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void changeState(Combat&, const char*) override; void damage(Combat&, DamageInfo&) override;
};
// The Beyond's elites
struct GiantHead : Monster {
    int count = 5, startingDeathDmg;
    explicit GiantHead(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void die(Combat&, bool) override;
};
struct Nemesis : Monster {
    int fireDmg, scytheCooldown = 0; bool firstMove = true;
    explicit Nemesis(Combat& c);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override; void damage(Combat&, DamageInfo&) override;
    void changeState(Combat&, const char*) override; void die(Combat&, bool) override;
};
struct Reptomancer : Monster {
    static constexpr float POSX[4] = {210.0f, -220.0f, 180.0f, -250.0f}, POSY[4] = {75.0f, 115.0f, 345.0f, 335.0f};
    int daggersPerSpawn; Monster* daggers[4] = {}; bool firstMove = true;
    explicit Reptomancer(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void damage(Combat&, DamageInfo&) override; void changeState(Combat&, const char*) override; void die(Combat&, bool) override;
    bool canSpawn(const Combat&) const;
};
// The Beyond's bosses
struct TimeEater : Monster {
    int reverbDmg, headSlamDmg; bool usedHaste = false, firstTurn = true;
    explicit TimeEater(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void damage(Combat&, DamageInfo&) override; void changeState(Combat&, const char*) override; void die(Combat&, bool) override;
};
struct Donu : Monster {
    bool isAttacking = false;
    explicit Donu(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void damage(Combat&, DamageInfo&) override; void changeState(Combat&, const char*) override;
};
struct Deca : Monster {
    bool isAttacking = true;
    explicit Deca(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void damage(Combat&, DamageInfo&) override; void changeState(Combat&, const char*) override;
};
struct AwakenedOne : Monster {
    bool form1 = true, firstTurn = true;
    AwakenedOne(Combat& c, float x, float y);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void damage(Combat&, DamageInfo&) override; void changeState(Combat&, const char*) override; void die(Combat&, bool) override;
};
// ---- The Ending (ending.cpp) ----
std::unique_ptr<Power> makePainfulStabs(Creature* owner);                       // city_elites.cpp
std::unique_ptr<Power> makeRegenerateMonster(Creature* owner, int amount);      // beyond.cpp
struct SpireShield : Monster {
    int moveCount = 0;
    explicit SpireShield(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void damage(Combat&, DamageInfo&) override; void changeState(Combat&, const char*) override; void die(Combat&, bool) override;
};
struct SpireSpear : Monster {
    int moveCount = 0, skewerCount;
    explicit SpireSpear(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void damage(Combat&, DamageInfo&) override; void changeState(Combat&, const char*) override; void die(Combat&, bool) override;
};
struct CorruptHeart : Monster {
    int bloodHitCount, moveCount = 0, buffCount = 0; bool isFirstMove = true;
    explicit CorruptHeart(Combat& c);
    void usePreBattleAction(Combat&) override; void takeTurn(Combat&) override; void getMove(Combat&, int) override;
    void die(Combat&, bool) override;
};
struct SnakeDagger : Monster {
    bool firstMove = true;
    SnakeDagger(Combat& c, float x, float y);
    void takeTurn(Combat&) override; void getMove(Combat&, int) override; void damage(Combat&, DamageInfo&) override;
    void changeState(Combat&, const char*) override;
};

// Exordium.generateMonsters: generateWeakEnemies(3), generateStrongEnemies(12) (its first strong pick avoids what
// generateExclusions names for the last weak one), generateElites(10), all from monsterRng. The strong and elite
// generators alone are what nextRoomTransition / getMonsterForRoomCreation call when a list runs out.
void generateExordiumMonsters(MonsterLists& out, StsRandom& monsterRng);
// Exordium.initializeBoss with every boss seen: The Guardian, Hexaghost, Slime Boss,
// Collections.shuffle(new java.util.Random(monsterRng.randomLong())). Runs right after generateExordiumMonsters.
std::vector<std::string> initializeExordiumBoss(StsRandom& monsterRng);
void generateExordiumStrong(MonsterLists& out, StsRandom& monsterRng, int count);
void generateExordiumElites(MonsterLists& out, StsRandom& monsterRng, int count);

// TheCity.generateMonsters: generateWeakEnemies(2), generateStrongEnemies(12), generateElites(10), from monsterRng
// as it stands when the act begins (it carries on from Act 1).
void generateCityMonsters(MonsterLists& out, StsRandom& monsterRng);
// TheCity.initializeBoss with every boss seen (as Exordium's): Automaton, Collector, Champ, then
// Collections.shuffle(new java.util.Random(monsterRng.randomLong())).
std::vector<std::string> initializeCityBoss(StsRandom& monsterRng);
void generateCityStrong(MonsterLists& out, StsRandom& monsterRng, int count);
void generateCityElites(MonsterLists& out, StsRandom& monsterRng, int count);
// The act's own generators (act 1: Exordium, 2: The City). generateActMonsters clears the lists first.
void generateActMonsters(int act, MonsterLists& out, StsRandom& monsterRng);
void generateActStrong(int act, MonsterLists& out, StsRandom& monsterRng, int count);
void generateActElites(int act, MonsterLists& out, StsRandom& monsterRng, int count);
// seen: the profile's bossSeenPref by UnlockTracker's key. While one of the act's bosses is unmet the act's boss is the
// first of those, with no draw from monsterRng; null: every boss counts as met.
std::vector<std::string> initializeActBoss(int act, StsRandom& monsterRng, bool (*seen)(const char* key) = nullptr);

} // namespace sts
