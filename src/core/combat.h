// Headless combat core: creatures, powers, damage maths, the action queue and the turn loop.
// Ported in spirit from the original's AbstractCreature / AbstractPower / DamageInfo / GameActionManager /
// AbstractRoom, keeping the order of every hook call and every RNG draw. No 3DS or rendering headers here.
//
// Timing: the original drives actions from render-time `duration` fields. Here an action runs its logic in one
// update() and is done; the original also runs one action to completion before fetching the next, so the order of
// logic is the same. Pure-visual actions (WaitAction, ShowMoveName, animations) are not queued at all.
// The UI layer animates from the event log (Combat::events) instead.
#pragma once
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <vector>
#include "core/card.h"
#include "core/jrandom.h"
#include "core/relic.h"

namespace sts {

// libGDX MathUtils.floor(float): (int)(value + 16384.0) - 16384, computed in double.
inline int gdxFloor(float v) { return (int)((double)v + 16384.0) - 16384; }

struct Combat;
struct Creature;
struct Card;

enum class DamageType : uint8_t { Normal, Thorns, HpLoss };
enum class PowerType : uint8_t { Buff, Debuff };

// ---- Orbs (the Defect) ----------------------------------------------------------------------------------------
// AbstractOrb and its four kinds as plain values; Combat::orbs holds them, EmptyOrbSlot included (orbs/*.java).
enum class OrbType : uint8_t { Empty, Lightning, Frost, Dark, Plasma };
struct Orb {
    OrbType type = OrbType::Empty;
    int baseEvoke = 0, basePassive = 0, evoke = 0, passive = 0;   // baseEvokeAmount / evokeAmount ...
    uint32_t uid = 0;                                   // display only: follows the orb as the slots shift
};
const char* orbId(OrbType t);                           // ORB_ID: "Lightning", "Frost", "Dark", "Plasma", "Empty"
Orb makeOrb(OrbType t);                                 // the constructor's numbers, before Focus

// ---- Stances (the Watcher) ------------------------------------------------------------------------------------
// AbstractStance's four kinds as a value on Combat (stances/*.java; src/core/stance.cpp)
enum class Stance : uint8_t { Neutral, Wrath, Calm, Divinity };
const char* stanceId(Stance s);                         // STANCE_ID: "Neutral", "Wrath", "Calm", "Divinity"

// ---- Powers ---------------------------------------------------------------------------------------------------
// One class per power, virtual hooks named as in AbstractPower. The card-aware overloads of the original default
// to the plain ones, so a single hook with an optional card covers both.
struct Power; struct Card; struct Monster; struct DamageInfo; struct PotionDef;
// What converted mods are told of, where BaseMod tells them (src/modding sets these; null without a mod that listens)
enum class CardNum : uint8_t { BaseDamage, Damage, DamageFinal, BaseBlock, Block, BlockFinal, BaseMagic };
enum class CardEv : uint8_t { BattleStart, Use, OtherPlayed, Played, Drawn, Exhausted, Retained, TurnEnd, Reset, Applied, Calculated };
struct ModHooks {
    void (*battleStart)(Combat&) = nullptr, (*recharged)(Combat&) = nullptr, (*turnStart)(Combat&) = nullptr, (*turnStartPostDraw)(Combat&) = nullptr, (*powersModified)(Combat&) = nullptr;
    void (*cardUsed)(Combat&, Card&) = nullptr, (*drawn)(Combat&, Card&) = nullptr, (*exhausted)(Combat&, Card&) = nullptr;
    int (*damaged)(Combat&, int, DamageInfo&) = nullptr, (*loseBlock)(int) = nullptr, (*maxHp)(int) = nullptr;
    bool (*monsterTurn)(Combat&, Monster&) = nullptr;       // false: it does nothing this turn
    void (*powerApplied)(Combat&, Power&, Creature*, Creature*) = nullptr;
    void (*potion)(Combat&, const PotionDef*, bool) = nullptr;   // being drunk or thrown; true: it was
    void (*potionGot)(Combat&, const PotionDef*) = nullptr;
    bool (*potionUse)(Combat&, const PotionDef&, Monster*) = nullptr; int (*potionUsable)(const Combat&, const PotionDef&, bool outside) = nullptr;   // a mod's own potion; false, -1: it isn't one
    // the modifiers put on cards (AbstractCardModifier): on a number of the card's, at what happens to it, on whether it can be played, on a copy
    float (*cardNumber)(Combat&, Card&, float, Monster*, CardNum) = nullptr;
    void (*cardEvent)(Combat&, Card&, CardEv, void*) = nullptr;
    bool (*cardPlayable)(Combat&, const Card&) = nullptr;
    void (*cardCopied)(Combat&, const Card&, Card&) = nullptr;
};
extern ModHooks modHooks;
inline int modMaxHp(int n) { return modHooks.maxHp ? modHooks.maxHp(n) : n; }   // a change of the player's max HP (a loss below 0), as the mods leave it
void raiseMaxHp(int& maxHp, int& hp, int n);          // by a modMaxHp, which can have turned it into a loss
void gainMaxHp(Combat& c, int n);                     // AbstractCreature.increaseMaxHp on the player: the heal with it
extern void (*combatGone)(Combat*);
extern void (*powerGone)(const Power*);               // told of each that goes, while mods are in (src/modding)
struct Power {
    std::string id;
    Creature* owner = nullptr;
    int amount = -1;
    int priority = 5;
    PowerType type = PowerType::Buff;
    bool isTurnBased = false;
    bool canGoNegative = false;
    int misc = 0;                                       // a second number some powers keep (Combust's HP loss)
    virtual ~Power() { if (powerGone) powerGone(this); }

    virtual void stackPower(Combat&, int n) { if (amount != -1) amount += n; }
    virtual void reducePower(Combat&, int n) { amount = amount - n <= 0 ? 0 : amount - n; }
    virtual float atDamageGive(float d, DamageType, const Card* = nullptr) { return d; }
    virtual float atDamageFinalGive(float d, DamageType, const Card* = nullptr) { return d; }
    virtual float atDamageReceive(float d, DamageType, const Card* = nullptr) { return d; }
    virtual float atDamageFinalReceive(float d, DamageType, const Card* = nullptr) { return d; }
    virtual float modifyBlock(float b, const Card* = nullptr) { return b; }
    virtual float modifyBlockLast(float b) { return b; }
    virtual void atStartOfTurn(Combat&) {}
    virtual void duringTurn(Combat&) {}
    virtual void atStartOfTurnPostDraw(Combat&) {}
    virtual void atEndOfTurnPreEndTurnCards(Combat&, bool /*isPlayer*/) {}
    virtual void atEndOfTurn(Combat&, bool /*isPlayer*/) {}
    virtual void atEndOfRound(Combat&) {}
    virtual void onInitialApplication(Combat&) {}
    virtual void onRemove(Combat&) {}
    virtual void onDeath(Combat&) {}
    virtual int onAttacked(Combat&, struct DamageInfo&, int dmg) { return dmg; }
    virtual int onAttackedToChangeDamage(Combat&, struct DamageInfo&, int dmg) { return dmg; }
    virtual int onAttackToChangeDamage(Combat&, struct DamageInfo&, int dmg) { return dmg; }
    virtual void wasHPLost(Combat&, struct DamageInfo&, int) {}
    virtual int onLoseHp(Combat&, int dmg) { return dmg; }
    virtual void onInflictDamage(Combat&, struct DamageInfo&, int /*dmg*/, Creature* /*target*/) {}   // the attacker's (Painful Stabs)
    virtual void onCardDraw(Combat&, Card&) {}
    virtual bool canPlayCard(const Card&) { return true; }
    virtual void onUseCard(Combat&, Card&) {}           // UseCardAction's constructor, after the card's use()
    virtual void onAfterUseCard(Combat&, Card&) {}      // UseCardAction.update, first (Slow, Time Warp)
    virtual void onSpecificTrigger(Combat&) {}          // Artifact blocking a debuff
    virtual void onExhaust(Combat&, Card&) {}           // CardGroup.moveToExhaustPile (Feel No Pain, Dark Embrace)
    virtual void onGainedBlock(Combat&, float) {}       // AbstractCreature.addBlock on the player (Juggernaut)
    // ApplyPowerAction: each of the source's powers sees the power about to apply (Sadistic Nature)
    virtual void onApplyPower(Combat&, const Power& /*applied*/, Creature* /*target*/, Creature* /*source*/) {}
    virtual void onEnergyRecharge(Combat&) {}
    virtual void onAttack(Combat&, struct DamageInfo&, int /*dmg*/, Creature* /*target*/) {}   // the attacker's, in the target's damage (Envenom)
    virtual void onVictory(Combat&) {}                 // AbstractPlayer.onVictory, after the relics' (Self Repair)
    virtual void onChannel(Combat&, OrbType) {}        // AbstractPlayer.channelOrb, the orb in its slot (Storm)
    virtual void onChangeStance(Combat&, Stance /*old*/, Stance /*now*/) {}   // ChangeStanceAction, before the switch (Mental Fortress)
    virtual void onScry(Combat&) {}                    // ScryAction's start (Nirvana)
    virtual void triggerMarks(Combat&, struct Card&) {} // TriggerMarksAction (Pressure Points' MarkPower)
    virtual void onAfterCardPlayed(Combat&, Card&) {}  // hand.triggerOnOtherCardPlayed, after the card's use (A Thousand Cuts)         // PlayerTurnEffect, after the recharge (Energized)
};

std::unique_ptr<Power> makeStrength(Creature* owner, int amount);
std::unique_ptr<Power> makeDexterity(Creature* owner, int amount);
std::unique_ptr<Power> makeVulnerable(Combat&, Creature* owner, int amount, bool isSourceMonster);
std::unique_ptr<Power> makeWeak(Creature* owner, int amount, bool isSourceMonster);
std::unique_ptr<Power> makeFrail(Creature* owner, int amount, bool isSourceMonster);
std::unique_ptr<Power> makeRitual(Creature* owner, int amount, bool playerControlled);
std::unique_ptr<Power> makeArtifact(Creature* owner, int amount);
std::unique_ptr<Power> makeSlow(Creature* owner, int amount);         // beyond.cpp
std::unique_ptr<Power> makeRegenerateMonster(Creature* owner, int amount);
void modsOnSpawn(Combat& c, Monster* m);                          // Lethality and Time Dilation on a monster that joins a fight
std::unique_ptr<Power> makeMetallicize(Creature* owner, int amount);
std::unique_ptr<Power> makeEntangle(Creature* owner);
std::unique_ptr<Power> makeCurlUp(Creature* owner, int amount);
std::unique_ptr<Power> makeAngry(Creature* owner, int amount);
std::unique_ptr<Power> makeAnger(Creature* owner, int amount);     // Gremlin Nob's Enrage
std::unique_ptr<Power> makeSharpHide(Creature* owner, int amount); // The Guardian's Defensive Mode: thorns on Attacks
std::unique_ptr<Power> makeSporeCloud(Creature* owner, int amount);
std::unique_ptr<Power> makeConfusion(Creature* owner);                         // Snecko Eye: drawn cards cost 0-3
std::unique_ptr<Power> makeNextTurnBlock(Creature* owner, int amount);         // Self Forming Clay, Dodge and Roll
std::unique_ptr<Power> makePoison(Creature* owner, Creature* source, int amount);   // PoisonPower
std::unique_ptr<Power> makeEnergized(Creature* owner, int amount);             // EnergizedPower (Flying Knee, Outmaneuver)
std::unique_ptr<Power> makeMarkerPower(Creature* owner, const char* pid, int amount);   // Thievery, Split: no hooks
// The Ironclad's powers (src/content/powers_red.cpp), by POWER_ID: Barricade, No Draw, Berserk, Brutality, Combust,
// Corruption, Dark Embrace, Demon Form, Double Tap, Evolve, Feel No Pain, Fire Breathing, Flame Barrier, Flex
// (LoseStrengthPower), Juggernaut, Rage, Rupture. Combust takes its HP loss as `extra`. Also the relics' Vigor
// (Akabeko), Pen Nib and Thorns (Bronze Scales).
std::unique_ptr<Power> makeRedPower(const char* pid, Creature* owner, int amount, int extra = 0);
std::unique_ptr<Power> makeNoBlock(Combat&, Creature* owner, int amount, bool isSourceMonster);   // NoBlockPower (Panic Button)

// ---- Creatures ------------------------------------------------------------------------------------------------
struct Creature {
    std::string id;
    bool isPlayer = false;
    int currentHealth = 0, maxHealth = 0, currentBlock = 0, gold = 0;
    bool isDying = false, isDead = false, halfDead = false, isEscaping = false;
    int lastDamageTaken = 0;
    int overHit = 20;                              // display only (ragdoll.h): how far the hit that killed it went past its health, up to 50; 20 without one
    int blockTook = 0;                             // display only: CombatEvent::BlockHeld or BlockBroke, what the last hit did to the block
    int blockedShown = 0;                          // display only: the block a hit took, when SHOW_DMG_BLOCK would show it
    std::vector<std::unique_ptr<Power>> powers;     // kept stable-sorted by priority, like Collections.sort
    virtual ~Creature() = default;

    Power* getPower(const char* pid) const;
    bool hasPower(const char* pid) const { return getPower(pid) != nullptr; }
    int powerAmount(const char* pid) const { Power* p = getPower(pid); return p ? p->amount : 0; }
    bool isDeadOrEscaped() const { return isDying || halfDead || (!isPlayer && isEscaping); }

    void addBlock(Combat&, int amount);
    void loseBlock(int amount);
    void loseBlock() { loseBlock(currentBlock); }
    int decrementBlock(struct DamageInfo&, int dmg);
    std::vector<int>* healLog = nullptr;       // each of them, while someone listens (the relics' onVictory)
    int lastHeal = 0;                          // what the last heal() gave after the relics, over max HP or not: HealEffect's number
    void heal(Combat&, int amount);
    virtual void damage(Combat&, struct DamageInfo&) = 0;
};

struct DamageInfo {
    Creature* owner = nullptr;
    int base = 0, output = 0;
    DamageType type = DamageType::Normal;
    DamageInfo() = default;
    DamageInfo(Creature* o, int b, DamageType t = DamageType::Normal) : owner(o), base(b), output(b), type(t) {}
    void applyPowers(Combat&, Creature* owner, Creature* target);   // DamageInfo.applyPowers
};

struct Player : Creature {
    int energyMaster = 3, masterHandSize = 5, gameHandSize = 5;
    bool endTurnQueued = false, isEndingTurn = false;
    int cardsPlayedThisTurn = 0;
    int damagedThisCombat = 0;                 // HP lost to damage this combat (Blood for Blood's cost)
    bool isBloodied = false;                   // at or under half HP (Red Skull)
    Player() { isPlayer = true; id = "Player"; }
    void damage(Combat&, DamageInfo&) override;
};

enum class Intent : uint8_t { Attack, AttackBuff, AttackDebuff, AttackDefend, Buff, Debuff, StrongDebuff, Defend, DefendDebuff,
                              DefendBuff, Escape, Magic, None, Sleep, Stun, Unknown, Debug };

struct EnemyMoveInfo { int8_t nextMove = -1; Intent intent = Intent::None; int baseDamage = -1, multiplier = 0; bool isMultiDamage = false; };

enum class EnemyType : uint8_t { Normal, Elite, Boss };

struct Monster : Creature {
    std::string name;                      // display name (UI only)
    EnemyType type = EnemyType::Normal;
    float posX = 0, posY = 0;              // the encounter's offsets (original 1920-wide units); spawn order and layout use them
    std::vector<DamageInfo> damageInfos;   // the original's `damage` list
    std::vector<int8_t> moveHistory;
    int8_t nextMove = -1;
    EnemyMoveInfo move;
    Intent intent = Intent::None;
    int intentDmg = -1;                    // what the intent shows (createIntent/calculateDamage)
    int intentMulti = -1;                  // hits shown next to intentDmg, -1 for a single hit
    int intentSeq = 0;                     // createIntent calls so far: the screen fades the intent in again after each
    int8_t moveName = -1;                  // AbstractMonster.moveName: an index into its monsters.json MOVES, -1 none
    bool escapeNext = false, cannotEscape = false;
    void damage(Combat&, DamageInfo&) override;
    virtual void changeState(Combat&, const char* /*state*/) {}
    virtual void die(Combat&, bool triggerRelics = true);
    void escape(Combat&);
    void init(Combat& c) { rollMove(c); applyPowers(c); }   // AbstractMonster.init + SpawnMonsterAction's applyPowers
    virtual void usePreBattleAction(Combat&) {}
    virtual void takeTurn(Combat&) = 0;
    virtual void getMove(Combat&, int num) = 0;
    void rollMove(Combat&);
    void setMove(int8_t next, Intent in, int baseDamage = -1, int multiplier = 0, bool isMulti = false);
    void createIntent(Combat&);
    void applyPowers(Combat&);             // AbstractMonster.applyPowers: refresh damageInfos and the intent
    bool lastMove(int8_t m) const { return !moveHistory.empty() && moveHistory.back() == m; }
    bool lastMoveBefore(int8_t m) const { return moveHistory.size() >= 2 && moveHistory[moveHistory.size() - 2] == m; }
    bool lastTwoMoves(int8_t m) const { return moveHistory.size() >= 2 && moveHistory.back() == m && moveHistory[moveHistory.size() - 2] == m; }
protected:
    void setHp(Combat&, int minHp, int maxHp);
    void calculateDamage(Combat&, int dmg);
};

// ---- Cards ----------------------------------------------------------------------------------------------------
struct Card {
    const CardDef* def = nullptr;
    bool isLocked = false;          // the Card Library's (AbstractCard.lock): shown without its name, cost or text
    bool unseen = false;            // the Card Library's (!AbstractCard.isSeen): its art, but "Unknown", no cost or text
    uint32_t uuid = 0;
    CardType type = CardType::Attack; CardTarget target = CardTarget::Enemy;
    int cost = 0, costForTurn = 0;
    int baseDamage = -1, damage = -1, baseBlock = -1, block = -1, baseMagicNumber = -1, magicNumber = -1;
    std::vector<int> multiDamage;
    uint16_t flags = 0;
    int textCount = -1;                        // a count its text shows in hand (Finisher, Flechettes); -1 none
    bool retain = false;                       // AbstractCard.retain: kept in hand this end of turn (Well-Laid Plans)
    bool upgraded = false, freeToPlayOnce = false, exhaustOnUseOnce = false, dontTriggerOnUseCard = false;
    bool isInAutoplay = false;                 // played from the card queue as an autoplay item: no energy needed
    int timesUpgraded = 0;                     // Searing Blow upgrades without limit
    int misc = 0;                              // AbstractCard.misc: Ritual Dagger's damage, kept in the master deck
    void updateCost(int amt);                  // AbstractCard.updateCost (Blood for Blood)
    int energyOnUse = 0;
    DamageType damageTypeForTurn = DamageType::Normal;

    bool exhaust() const { return flags & CF_EXHAUST; }
    bool isMultiDamage() const { return flags & CF_MULTI_DAMAGE; }
    void upgrade();                            // applies the def's upgrade ops once
    bool canUpgrade() const;                   // not a curse or status, not upgraded yet (Searing Blow: always)
    void setCostForTurn(int amt);              // AbstractCard.setCostForTurn (Corruption's -9 -> 0)
    void resetAttributes();                    // AbstractCard.resetAttributes: the turn's numbers and cost back to base
    void applyPowers(Combat&);                 // AbstractCard.applyPowers (hand display)
    void calculateCardDamage(Combat&, Monster* m);
    bool hasEnoughEnergy(Combat&) const;
    bool freeToPlay(const Combat&) const;      // freeToPlayOnce, or an Attack under Swivel's FreeAttackPower
    bool canUse(Combat&, Monster* m) const;
    void applyPowersBase(Combat&);             // AbstractCard's own, without the card's override (what super.applyPowers() is)
    void calculateCardDamageBase(Combat&, Monster* m);
    bool canUseBase(Combat&, Monster* m) const;
    void applyPowersToBlock(Combat&);          // AbstractCard.applyPowersToBlock (Halt's own applyPowers calls it twice)
};

// What a card does when played (the original's use()). Registered per card id by src/content.
using CardUseFn = void (*)(Combat&, Card&, Monster* target);
void registerCardUse(const char* id, CardUseFn fn);
CardUseFn findCardUse(const char* id);
// The overrides some cards add to AbstractCard: around applyPowers / calculateCardDamage (Heavy Blade's Strength,
// Perfected Strike's Strikes, Body Slam's block), canUse (Clash), tookDamage (Blood for Blood).
struct CardHooks {
    void (*preCalc)(Combat&, Card&) = nullptr;
    void (*postCalc)(Combat&, Card&) = nullptr;
    bool (*canUse)(Combat&, const Card&) = nullptr;
    void (*tookDamage)(Combat&, Card&) = nullptr;
    void (*triggerOnExhaust)(Combat&, Card&) = nullptr;   // Sentinel
    void (*triggerOnManualDiscard)(Combat&, Card&) = nullptr;   // Reflex, Tactician
    void (*triggerWhenDrawn)(Combat&, Card&) = nullptr;         // Endless Agony, Eviscerate
    void (*didDiscard)(Combat&, Card&) = nullptr;               // AbstractPlayer.updateCardsOnDiscard (Eviscerate)
    bool (*goldGlow)(const Combat&, const Card&) = nullptr;     // triggerOnGlowCheck: GOLD_BORDER_GLOW_COLOR (Heel Hook, Sneaky Strike)
    void (*triggerOnCardPlayed)(Combat&, Card& self, Card& played) = nullptr;   // UseCardAction: hand, discard, draw pile (Force Field)
    void (*onMake)(Combat&, Card&) = nullptr;                   // the constructor's configureCostsOnNewCard (Force Field)
    void (*onStanceChange)(Combat&, Card&) = nullptr;           // triggerExhaustedCardsOnStanceChange, in the discard pile (Flurry of Blows)
    void (*triggerOnScry)(Combat&, Card&) = nullptr;            // ScryAction, in the discard pile (Weave)
    // a mod's own (src/modding): in the place of the whole method, which calls the ...Base one where its Java calls super's
    void (*applyInstead)(Combat&, Card&) = nullptr;
    void (*calcInstead)(Combat&, Card&, Monster*) = nullptr;
    bool (*canUseInstead)(Combat&, const Card&, Monster*) = nullptr;
    void (*onMoveToDiscard)(Combat&, Card&) = nullptr;
    void (*onRetained)(Combat&, Card&) = nullptr;               // RestoreRetainedCardsAction (Perseverance, Sands of Time)
};
void registerCardHooks(const char* id, CardHooks h);
const CardHooks* findCardHooks(const char* id);

// ---- Actions --------------------------------------------------------------------------------------------------
enum class ActionType : uint8_t { Block, Power, CardManipulation, Damage, Debuff, Discard, Draw, Exhaust, Heal, Energy,
                                  Text, Use, ClearCardQueue, Dialog, Special, Wait, Shuffle, ReducePower };

struct Action {
    ActionType actionType = ActionType::Special;
    bool isDone = false;
    Creature* target = nullptr; Creature* source = nullptr; int amount = 0;
    virtual ~Action() = default;
    virtual void update(Combat&) = 0;
};
using ActionPtr = std::unique_ptr<Action>;

struct CardQueueItem { Card* card = nullptr; Monster* monster = nullptr; int energyOnUse = 0; bool autoplay = false;
                       bool randomTarget = false; };   // the monster is rolled (cardRandomRng) when its turn comes

// Creating actions (the original's `new XxxAction(...)`).
// AbstractGameAction.AttackEffect: which FlashAtkImgEffect a DamageAction plays on its target (display only)
enum class AttackEffect : uint8_t { BluntLight, BluntHeavy, SlashDiagonal, Smash, SlashHeavy, SlashHorizontal, SlashVertical,
                                    None, Fire, Poison, Shield, Lightning };
// AbstractCreature's movement animations (AnimateSlowAttackAction etc.; display only)
enum class Motion : uint8_t { SlowAttack, FastAttack, Hop, Jump, Shake };
// The monsters' VFXActions (display only): BiteEffect, WebEffect, SmokeBombEffect, EntangleEffect, ShockWaveEffect
// (Color.ROYAL, additive), BorderFlashEffect (Color.SKY), SmallLaserEffect
enum class Vfx : uint8_t { Bite, Web, SmokeBomb, Entangle, ShockWaveRoyal, BorderFlashSky, SmallLaser, ExplosionSmall,
                           Wait, BorderFlashChartreuse, GhostIgnite, Fireball, ScreenOnFire, Inflame,   // Hexaghost's
                           WeightyImpactGreen, ShakeLowLong, IntenseZoom, Cleave,
                           // the Ironclad attacks': on the event's creature (the target, or the player for Anger, Reaper, Whirlwind)
                           WeightyImpact, ViolentAttack, StarBounce, Clash, BiteScarlet, VerticalImpact, VerticalAura,
                           Hemokinesis, Lightning, Reaper, Whirlwind, IronWave, SearingBlow,
                           // the Ironclad skills' (handled by startVfx, not startCardVfx): FlameBarrierEffect, OfferingEffect,
                           // IntimidateEffect, ShockWaveEffect (ORANGE chaotic / RED_TEXT additive), BorderLongFlashEffect(MAGENTA)
                           FlameBarrier, Offering, Intimidate, ShockWaveOrange, ShockWaveRed, BorderLongMagenta,
                           GoldenSlash, LaserBeam, CollectorCurse,
                           ShockWaveGreen,
                           // the Beyond's bosses: ShockWaveEffect CHAOTIC in BLUE_TEXT_COLOR (Time Eater), (0.1, 0, 0.2) and
                           // (0.3, 0.2, 0.4) (Awakened One's Dark Echo); Time Warp's turn end (gold border, its sound)
                           ShockWaveBlue, ShockWaveDark, ShockWavePurple, TimeWarp,
                           MindBlast,
                           // the Silent's: DaggerSprayEffect (12 FlyingDaggerEffects from the player), ThrowDaggerEffect at the target
                           DaggerSpray, ThrowDagger,
                           PotionBounce,
                           // the Silent's rares: AdrenalineEffect, BorderLongFlashEffect(LIGHT_GRAY) and DieDieDieEffect,
                           // ShakeScreenAction(MED, HIGH), GrandFinalEffect (spotlight and petals)
                           Adrenaline, BorderLongGray, DieDieDie, ShakeMedHigh, GrandFinale, FlyingOrb, ShakeMedShort,
                           // the Defect's: ClawEffect(CYAN, WHITE) on the event's creature, SweepingBeamEffect from the player
                           Claw, SweepingBeam,
                           // BlizzardEffect (extra: the Frost count), RainbowCardEffect, ScrapeEffect, RipAndTearEffect
                           Blizzard, RainbowCard, Scrape, RipAndTear,
                           // the Watcher's: EmptyStanceEffect on the player; Flying Sleeves' AnimatedSlashEffect (VIOLET, PINK;
                           // extra 0 the first, 1 the second); MiracleEffect (extra 0 its own colours, 1 CYAN/PURPLE with
                           // ATTACK_MAGIC_SLOW_1); BorderFlashEffect(GOLDENROD); LightBulbEffect; FlickCoinEffect at the target;
                           // PressurePointEffect; ThirdEyeEffect
                           EmptyStance, SleevesSlash, Miracle, BorderFlashGoldenrod, LightBulb, FlickCoin, PressurePoint, ThirdEye,
                           // her uncommons and rares: BorderFlash / BorderLong take the colour as extra (0xRRGGBB); Miracle's
                           // extra 2 is Live Forever's (CHARTREUSE, LIME, BLOCK_GAIN_1); Whirlwind's extra 1 is Vault's
                           // reversed (1, 0.9, 0.4); ViolentAttack's extra 1 is VIOLET; Wallop's extra is the damage dealt
                           BorderFlash, BorderLong, Devotion, Fasting, GiantEye, WeightyImpactGold, GiantText, Sanctity, Wallop,
                           ExpungeSlash, OmegaFlash, RainingGold,
                           // the Corrupt Heart's: BloodShotEffect from it to the player (extra: the shots), ViceCrushEffect on
                           // the player, HeartMegaDebuffEffect, HeartBuffEffect
                           BloodShot, ViceCrush, HeartMegaDebuff, HeartBuff };   // PotionBounceEffect onto the event's creature; extra 0 from the player, k + 1 from monster k   // MindblastEffect, from the player's dialog point   // Nemesis: ShockWaveEffect(GREEN_TEXT_COLOR, CHAOTIC)   // the City bosses' (GoldenSlash extra: 0 left, 1 left vertical, 2 right vertical)   // the Slime Boss's, The Guardian's   // Wait: a WaitAction the UI holds for (the 1.5 s after the monsters' turn, potion pauses)
// CombatEvent::Vfx's value: the effect in the low 8 bits, the action's duration in centiseconds above them
constexpr int packVfx(Vfx v, float sec) { return (int)v | ((int)(sec * 100 + 0.5f) << 8); }
constexpr Vfx vfxKind(int value) { return (Vfx)(value & 255); }
constexpr float vfxSeconds(int value) { return (value >> 8) / 100.0f; }
ActionPtr damageAction(Creature* target, DamageInfo info, AttackEffect fx = AttackEffect::None);
ActionPtr monsterDamageAction(Creature* target, DamageInfo& ref, AttackEffect fx = AttackEffect::None);   // reads `ref` when it runs, like the original
ActionPtr gainBlockAction(Creature* target, Creature* source, int amount);
ActionPtr applyPowerAction(Combat&, Creature* target, Creature* source, std::unique_ptr<Power> p, int stackAmount);
ActionPtr reducePowerAction(Creature* target, Creature* source, const char* pid, int amount);
ActionPtr removeSpecificPowerAction(Creature* target, Creature* source, const char* pid);
ActionPtr drawCardAction(Combat&, int amount, bool endTurnDraw = false);
ActionPtr drawCardFollowUpAction(Combat&, int amount, ActionPtr followUp);   // DrawCardAction(n, followUp): on top once it ends
ActionPtr rollMoveAction(Monster* m);
ActionPtr monsterDamageAction(Creature* target, DamageInfo& ref, int stealGold);   // DamageAction(target, info, goldAmount): SLASH_DIAGONAL
ActionPtr animateAction(Creature* who, Motion m, float shakeDur = 0);
ActionPtr vfxAction(Creature* source, Vfx v, float duration, int extra = 0);
ActionPtr sfxActionAdjust(const char* key, float pitchAdjust);   // SFXAction(key, pitch, true): playA, a fixed 1 + pitchAdjust
ActionPtr sfxAction(const char* key, float pitchVar = 0);   // SFXAction: display only, done at once   // extra: the event's flags (Searing Blow's upgrades)
// TalkAction(source, DIALOG[line], duration, bubbleDuration): display only, logs a Talk event (value = line | the
// action's duration in centiseconds << 8 | the bubble's << 20). line -1: the UI rolls the line (Cultist's
// MathUtils.random, not a game stream) and decides whether it talks at all.
// RelicAboveCreatureAction(creature, relic): display only, logs RelicAbove (value = the relic's slot).
ActionPtr relicAboveAction(Creature* who, int slot);
ActionPtr talkAction(Monster* m, int line, float duration, float bubbleDuration);
ActionPtr shoutAction(Monster* m, int line, float duration, float bubbleDuration);
ActionPtr shoutLineAction(Monster* m, const char* dialogOwner, int line, float duration, float bubbleDuration);   // another monster's DIALOG[line]   // ShoutAction: a MegaSpeechBubble (Talk, Shout)
// TextAboveCreatureAction (0.2 s): DIALOG[line], or AbstractCreature.TEXT[line] (STUNNED 3, INTERRUPTED 4) when creatureText
ActionPtr textAboveAction(Creature* who, int line, bool creatureText);   // VFXAction: logs a Vfx event; `duration` paces the queue   // AnimateSlow/FastAttack, Hop, Jump, Shake: logs a Motion event
ActionPtr setMoveAction(Monster* m, int8_t next, Intent in, int baseDamage = -1, int multiplier = 0, bool isMulti = false);
ActionPtr changeStateAction(Monster* m, const char* state);
ActionPtr setAnimationAction(Creature* who, const char* spec);   // SetAnimationAction: Combat::animate when it runs
ActionPtr escapeAction(Monster* m);
ActionPtr loseBlockAction(Creature* target, int amount);
ActionPtr makeTempCardInDiscardAction(const CardDef* def, int count, bool upgraded = false);
ActionPtr spawnMonsterAction(std::unique_ptr<Monster> m, bool minion = false);   // smart positioning by posX; minion: MinionPower at the top
ActionPtr suicideAction(Monster* m, bool triggerRelics);
ActionPtr gainBlockRandomMonsterAction(Monster* source, int amount);
ActionPtr burnIncreaseAction();
// The cards' actions
ActionPtr damageAllEnemiesAction(Creature* source, const std::vector<int>& dmg, DamageType t, AttackEffect fx, bool vampire = false);
ActionPtr loseHpAction(Creature* target, Creature* source, int amount);
ActionPtr gainEnergyAction(int amount);
// AbstractPower.flash() / flashWithoutSound(): GainPowerEffect (the icon pulse and the buff or debuff sound) and
// FlashPowerEffect, both the UI's, from the event this logs
void powerFlash(Combat& c, const Power& p, bool sound = true);
ActionPtr makeTempCardInDrawPileAction(const CardDef* def, int count, bool randomSpot);
ActionPtr makeCopyInDrawPileAction(const Card& card);         // the same with a card kept as it is (Conjure Blade), a random spot
ActionPtr makeCopyInDiscardAction(const Card& card);          // MakeTempCardInDiscardAction(makeStatEquivalentCopy())
ActionPtr exhaustSpecificCardAction(Card* card);              // from the hand
ActionPtr exhaustRandomCardAction();                          // ExhaustAction(1, true, true): cardRandomRng
ActionPtr discardPileToTopOfDeckAction();                     // Headbutt: a grid pick when more than one
// The Ironclad skills' actions. Hand picks (HandCardSelectScreen) open Combat::choice with fromHand set.
ActionPtr exhaustAction(int amount, bool isRandom);
ActionPtr exhaustAnyAction();                                  // ExhaustAction(false, true, true): Elixir
ActionPtr gamblingChipAction();                                // GamblingChipAction: Gambling Chip, Gambler's Brew           // ExhaustAction(amount, isRandom): Burning Pact, True Grit
ActionPtr putOnDeckAction(int amount);                        // PutOnDeckAction(p, p, amount, false): Warcry
ActionPtr armamentsAction(bool upgraded);
ActionPtr dualWieldAction(int dupeAmount);
ActionPtr exhumeAction(bool upgrade);
ActionPtr limitBreakAction();
ActionPtr spotWeaknessAction(int amount, Monster* m);
ActionPtr blockPerNonAttackAction(int block);                 // Second Wind
ActionPtr doubleYourBlockAction(Creature* target);            // Entrench
ActionPtr playTopCardAction(Monster* target, bool exhaust);   // Havoc
ActionPtr makeTempCardInHandAction(const CardDef* def, int count, bool upgraded = false);   // Power Through's Wounds
ActionPtr makeTempCopyInHandAction(const Card& card);
// the Watcher's (src/core/stance.cpp)
ActionPtr changeStanceAction(Stance s);                       // ChangeStanceAction
ActionPtr scryAction(int amount);                              // ScryAction: a pick of the draw pile's top cards to discard
ActionPtr chooseOneAction(std::vector<const char*> options, bool upgraded = false);   // ChooseOneAction: option cards (Wish, Stance Potion), the pick's onChoseThisOption
ActionPtr discardToHandAction(Card* card);                    // DiscardToHandAction: that card from the discard pile
std::unique_ptr<Power> makeMantra(Combat&, Creature* owner, int amount);   // MantraPower: 10 enters Divinity
std::unique_ptr<Power> makeMark(Creature* owner, int amount);             // MarkPower (Pressure Points)         // MakeTempCardInHandAction(makeStatEquivalentCopy())
ActionPtr damageRandomEnemyAction(DamageInfo info, AttackEffect fx);   // Juggernaut
// ---- for the colorless cards (src/content/cards_colorless.cpp)
const CardDef* trulyRandomCardInCombat(Combat& c, CardType type, bool anyType = false);   // returnTrulyRandomCardInCombat
const CardDef* trulyRandomColorlessCardInCombat(Combat& c);                            // returnTrulyRandomColorlessCardInCombat
ActionPtr discoveryCardAction();                                  // DiscoveryAction(): any Ironclad card, not skippable
ActionPtr emptyDeckShuffleAction();                               // EmptyDeckShuffleAction: the discard pile into the draw pile
ActionPtr exhaustUpToAction(int amount);
ActionPtr discardAction(int amount, bool isRandom = false);   // DiscardAction(p, p, amount, isRandom): a hand pick past `amount`
// actions/defect (src/core/orb.cpp)
ActionPtr channelAction(OrbType t, bool autoEvoke = true);   // ChannelAction(new Xxx()[, autoEvoke])
ActionPtr channelOrbAction(Orb o, bool autoEvoke);          // ChannelAction with an orb kept as it is (Redo)
ActionPtr evokeOrbAction(int amount);
ActionPtr evokeWithoutRemovingOrbAction(int amount);
ActionPtr animateOrbAction(int amount);
ActionPtr triggerEndOfTurnOrbsAction();
ActionPtr increaseMaxOrbAction(int amount);
ActionPtr decreaseMaxOrbAction(int amount);
std::unique_ptr<Power> makeFocus(Creature* owner, int amount);   // FocusPower
void incrementDiscard(Combat&, bool endOfTurn);             // GameActionManager.incrementDiscard                          // ExhaustAction(n, false, true, true): Purity
void openHandPick(Combat& c, const std::vector<Card*>& from, int need, const char* msg);   // HandCardSelectScreen.open
bool takePicks(Combat& c, std::vector<Card*>& out);
void removeFromHand(Combat& c, Card* k);
void addCardToHand(Combat& c, Card* k);
void upgradeInCombat(Combat& c, Card* k);
Card* masterReality(Combat& c, Card* k);                    // a card made in the fight: upgraded under Master Reality
void modifyCostForCombat(Card& k, int amt);                 // AbstractCard.modifyCostForCombat
void gainGold(Combat& c, int amount, const Creature* from); // AbstractPlayer.gainGold (Ectoplasm, Bloody Idol)
std::unique_ptr<Power> makeDrawCardNextTurn(Creature* owner, int amount);   // DrawCardNextTurnPower ("Draw Card")
// Anything else: a one-off action running `fn` (the original's anonymous AbstractGameAction subclasses).
template <class F> ActionPtr lambdaAction(F fn, ActionType t = ActionType::Special) {
    struct L : Action { F f; L(F ff) : f(std::move(ff)) {} void update(Combat& c) override { isDone = true; f(c); } };
    auto a = std::make_unique<L>(std::move(fn)); a->actionType = t; return a;
}

// ---- Combat ---------------------------------------------------------------------------------------------------
struct RunRngs {                                  // the AbstractDungeon streams combat uses
    StsRandom monsterHpRng, aiRng, shuffleRng, cardRandomRng, miscRng;
};

// What happened, in order, for the UI (animation and pacing) and tests. `src` is the attacker for Damage, the monster
// for MonsterMove, null otherwise. CardCreated: value = uuid, text = card id (it lands in the discard pile).
// The monsters' calls on CardCrawlGame.music, carried to the UI (CombatEvent::Music)
enum class MusicOp : uint8_t { Unsilence, TempInstantly, Precache, PlayPrecached, FadeOutTemp };
struct CombatEvent { enum Kind : uint8_t { Damage, Block, PowerApplied, PowerRemoved, Draw, Discard, Exhaust, Shuffle, Death, TurnStart,
                                           EnemyTurn, MonsterMove, CardPlayed, Escape, Spawn, CardCreated, GoldLost,
                                           Animate, Heal, PotionUsed, AttackFx, Motion, Vfx, Talk,
                                           RelicFlash, RelicAbove,   // value: the relic's slot in Combat::relics
                                           ToDrawPile,   // value: the card's uuid (Headbutt: discard -> top of the draw pile)
                                           Sfx,          // SFXAction: text = the SoundMaster key, value = pitch variation x 100
                                           Music,        // CardCrawlGame.music: value = MusicOp, text = the track key
                                           Upgraded,     // a card upgraded in combat (superFlash): value = uuid
                                           ToHand,       // a card put in the hand (Exhume, MakeTempCardInHand): value = uuid
                                           Thought,
                                           PotionObtained,
                                           PowerFlash,
                                           GoldGained,
                                           ToDeck,       // AddCardToDeckAction: text = the card id (the UI adds it to the run's deck)
                                           MoveSet,
                                           CardGone,
                                           // the Defect's orbs (port): value = the slot. OrbChannel/OrbEvoke text = the orb's id;
                                           // OrbEvoke flags 1 when the orb leaves (evokeOrb), 0 when it stays (Dualcast's first);
                                           // OrbSlots value = the new slot count, flags 1 with ORB_SLOT_GAIN; OrbFlare: OrbFlareEffect;
                                           // OrbAnimate: triggerEvokeAnimation (its sound and activate effect)
                                           OrbChannel, OrbEvoke, OrbSlots, OrbFlare, OrbAnimate,
                                           // the Watcher's stance changed (onEnterStance): value = the new Stance, flags = the old
                                           StanceChange,
                                           DeckUpgrade   // Lesson Learned: value = the masterDeck index, text = the card id
                                           , Downed      // port: the player at 0 HP, before what may save them
                                           } kind;   // port: the card in use leaves the screen: value = uuid; flags 0 a power (ShowCardAction), 1 a purge (ShowCardAndPoofAction)
                     //   // port: a monster's next move was rolled or set (the UI's next-turn forecast)   // player.gainGold (Hand of Greed): value = gold   // AbstractPower.flash(): text = id, value 1 with its sound, 0 without   // a potion into belt slot `value` (text: its id)   // ThoughtBubble over the player: text
                     const Creature* who; int value; std::string text; const Creature* src = nullptr;
                     // Display-only detail for the UI's effects (the rules never read it).
                     enum Flags : int { Stacked = 1, Debuff = 2, ShowBlocked = 4, NoNumber = 8,
                                         Shout = 16, TextAbove = 32, CreatureText = 64,
                                         RegenTint = 128,
                                         AllBlocked = 256, BlockHeld = 512, BlockBroke = 1024 };   // Held, Broke: decrementBlock, some block left or none
                       // Damage: block took all of it (the Blocked Damage option shows "Blocked"); text = the BlockedNumberEffect number   // Heal: RegenAction's CHARTREUSE tint on the target   // Talk: ShoutAction / TextAboveCreatureAction
                     int flags = 0; };

enum class PlayerClass : uint8_t;   // core/character.h

struct Combat {
    Combat() = default; ~Combat() { if (combatGone) combatGone(this); } Combat(Combat&&) = default; Combat& operator=(Combat&&) = default;
    PlayerClass cls{};                            // the run's character (AbstractDungeon.player's class)
    int totalDiscardedThisTurn = 0;
    std::vector<Card*> drawnCards;                // DrawCardAction.drawnCards (Scrape's follow-up)
    Card* lastDrawn = nullptr;                    // the last card drawn (DrawCardAction.drawnCards' last: Escape Plan)               // GameActionManager.totalDiscardedThisTurn (Sneaky Strike, Eviscerate)
    enum class Phase : uint8_t { WaitingOnUser, ExecutingActions };
    enum class Outcome : uint8_t { Ongoing, Victory, Defeat };

    RunRngs* rng = nullptr;
    std::vector<const RelicDef*> relics;          // the player's relics in pickup order (AbstractPlayer.relics)
    std::vector<int> relicCounter, relicState;     // AbstractRelic.counter (the run's), and each relic's per-fight fields
    bool eliteRoom = false;                        // AbstractRoom.eliteTrigger (Preserved Insect)
    void addRelic(const RelicDef* d, int counter) { relics.push_back(d); relicCounter.push_back(counter); relicState.push_back(0); }
    bool hasRelic(const char* id) const { for (auto* r : relics) if (r && !std::strcmp(r->id, id)) return true; return false; }
    // The run's potion belt (UI-owned): Fairy in a Bottle saves from death, Entropic Brew fills it. potionRng: the run's.
    const struct PotionDef** belt = nullptr; int beltSlots = 0; StsRandom* potionRng = nullptr;
    // Shield and Spear: the player stands in the middle and faces one of them (AbstractPlayer.flipHorizontal: left).
    bool surroundedFight = false, playerFlip = false;
    static float drawX(const Monster& m) { return 1920 * 0.75f + m.posX; }           // AbstractMonster.drawX, 1920-wide
    float playerDrawX() const { return surroundedFight ? 1920 * 0.5f : 1920 * 0.25f; }
    void facePlayer(const Monster* m) { playerFlip = drawX(*m) < playerDrawX(); }
    bool backAttack(const Monster& m) const;       // AbstractMonster.applyBackAttack
    // MonsterRoomElite.applyEmeraldEliteBuff on the burning elite: 0 Strength, 1 max HP, 2 Metallicize, 3 Regenerate (the
    // room's mapRng roll); -1 none
    int emeraldBuff = -1, actNum = 1;
    bool smoked = false;                           // AbstractRoom.smoked: Smoke Bomb, the player escaping (isEscaping)
    int relicSlot(const char* id) const { for (int i = 0; i < (int)relics.size(); i++) if (relics[i] && !std::strcmp(relics[i]->id, id)) return i; return -1; }
    // The run's card stream (AbstractDungeon.cardRng), for the one card that draws from it in a fight (Foreign
    // Influence); null outside a run. deckUpgrades: masterDeck indices upgraded for good (Lesson Learned; the UI's to
    // apply). deckUpgraded: the deck's own upgrades, kept apart since masterDeck's cards are the ones fought with.
    StsRandom* cardRng = nullptr;
    std::vector<int> deckUpgrades; std::vector<bool> deckUpgraded;
    int ascension = 0;
    Player player;
    std::vector<std::unique_ptr<Monster>> monsters;
    std::vector<std::unique_ptr<Card>> cardPool;      // owns every card instance of this combat
    std::vector<Card*> masterDeck, drawPile, hand, discardPile, exhaustPile, limbo;   // index back() = top
    int energy = 0;                                    // EnergyPanel.totalCount
    // AbstractPlayer's orbs: orbs.size() == maxOrbs, empties as OrbType::Empty (src/core/orb.cpp)
    std::vector<Orb> orbs;
    int maxOrbs = 0, masterMaxOrbs = 0;                // masterMaxOrbs: the class's slots (+ Prismatic Shard), set by start()
    uint32_t nextOrbUid = 1;
    std::vector<OrbType> orbsChanneledThisCombat, orbsChanneledThisTurn;   // GameActionManager's lists
    void channelOrb(Orb o);
    void evokeOrb();
    void evokeNewestOrb();
    void evokeWithoutLosingOrb();
    void removeNextOrb();
    bool hasEmptyOrb() const;
    bool hasOrb() const { return !orbs.empty() && orbs[0].type != OrbType::Empty; }
    int filledOrbCount() const;
    void increaseMaxOrbSlots(int amount, bool playSfx);
    void decreaseMaxOrbSlots(int amount);
    void applyStartOfTurnOrbs();
    void orbApplyFocus(Orb& o) const;                  // AbstractOrb.applyFocus (Dark's own)
    void orbsUpdateDescription() { for (Orb& o : orbs) orbApplyFocus(o); }
    void orbOnEvoke(const Orb& o);
    void orbOnEndOfTurn(Orb& o);
    void orbOnStartOfTurn(const Orb& o);
    int applyLockOn(const Creature* target, int dmg) const;   // AbstractOrb.applyLockOn
    // AbstractPlayer.stance (src/core/stance.cpp)
    Stance stance = Stance::Neutral;
    int mantraGained = 0;                              // GameActionManager.mantraGained
    int uniqueStances[4] = {};                         // GameActionManager.uniqueStancesThisCombat: entries per stance
    float stanceGive(float d, DamageType t) const;     // stance.atDamageGive
    float stanceReceive(float d, DamageType t) const;  // stance.atDamageReceive
    void stanceAtStartOfTurn();                        // stance.atStartOfTurn (Divinity leaves)

    // GameActionManager
    std::deque<ActionPtr> actions, preTurnActions;
    std::vector<CardQueueItem> cardQueue;
    std::vector<Monster*> monsterQueue;
    ActionPtr currentAction;
    Phase phase = Phase::WaitingOnUser;
    bool hasControl = true, turnHasEnded = false, usingCard = false, monsterAttacksQueued = true;
    int turn = 0;
    std::vector<Card*> cardsPlayedThisTurn, cardsPlayedThisCombat;
    int damageReceivedThisCombat = 0, hpLossThisCombat = 0;   // GameActionManager: Champion / Perfect when equal
    bool overkill = false, combo = false;              // CardCrawlGame's, read by the run's tally at the fight's end
    bool inCombat = false, isBattleOver = false, skipMonsterTurn = false, cannotLose = false;
    std::vector<CombatEvent> events;                   // for the UI and tests; drained by the caller
    // A card choice an action is waiting on (GridCardSelectScreen): the action opens it and stays current; advance()
    // returns false until the caller puts the picks in `picked` and sets `answered`.
    struct Choice { bool open = false, answered = false; std::vector<Card*> from; int need = 1; bool canCancel = false;
                    std::string tip; bool fromHand = false; std::vector<Card*> picked;
                    bool anyNumber = false; } choice;    // anyNumber: any count up to `need`, none included (Gambling Chip)
    // UnlockTracker.unlockAchievement: the keys this fight called it with, once each (the UI saves them). The checks
    // that read fight state run after every action step (checkAchievements); floorNum (AbstractDungeon.floorNum, for
    // Purity) is the UI's to set. poisonKillCount: AbstractPlayer's, back to 0 each fight (Plague).
    std::vector<const char*> achieved;
    int floorNum = 0, poisonKillCount = 0;
    void achieve(const char* key);
    void checkAchievements();
    bool reboundCard = false;                     // UseCardAction.reboundCard: the card in use goes on top of the draw pile
    Monster* useTarget = nullptr;                 // the card being used's target (UseCardAction.target: Double Tap)
    uint32_t nextUuid = 1;

    // Building a fight
    Card* makeCard(const CardDef* def, int upgrades = 0);
    Card* makeStatEquivalentCopy(const Card& src);
    Monster* randomMonster(StsRandom& rng);       // MonsterGroup.getRandomMonster(null, true, rng)
    template <class M, class... A> M* addMonster(A&&... a) {
        auto m = std::make_unique<M>(*this, std::forward<A>(a)...); M* r = m.get(); monsters.push_back(std::move(m)); return r; }
    Monster* adopt(std::unique_ptr<Monster> m) { Monster* r = m.get(); monsters.push_back(std::move(m)); return r; }
    int monsterIndex(const Monster* m) const { for (size_t i = 0; i < monsters.size(); i++) if (monsters[i].get() == m) return (int)i; return -1; }

    // Flow (call start(), then play()/endTurn() and settle() between inputs)
    void start();                                 // preBattlePrep + the room's combat-start block
    bool play(int handIndex, Monster* target);    // queue a card like AbstractPlayer.playCard; false if it can't be used
    void endTurn();                               // press End Turn
    void endTurnEarly();                          // Time Warp: callEndTurnEarlySequence (from inside an action)
    bool queueEndTurn();
    void settle(int maxSteps = 100000);           // run the action manager until it waits on the player again
    bool advance();                               // one step of settle(): false when it waits on the player
    bool autoSettle = true;                       // false: start/play/endTurn only queue; the caller advance()s (UI pacing)
    Outcome outcome() const;

    // GameActionManager API used by everything above
    void addToBottom(ActionPtr a) { if (inCombat) actions.push_back(std::move(a)); }
    void addToTop(ActionPtr a) { if (inCombat) actions.push_front(std::move(a)); }
    void addToTurnStart(ActionPtr a) { if (inCombat) preTurnActions.push_front(std::move(a)); }
    void clearPostCombatActions();
    void addCardQueueItem(CardQueueItem q, bool inFront);   // GameActionManager.addCardQueueItem

    // Helpers mirroring AbstractDungeon / AbstractPlayer / CardGroup
    bool areMonstersBasicallyDead() const;
    void onModifyPower();
    void handApplyPowers() { for (Card* c : hand) c->applyPowers(*this); }
    void drawOne();                               // AbstractPlayer.draw()
    void moveToDiscardPile(Card* c);
    void moveToExhaustPile(Card* c);
    void shufflePile(std::vector<Card*>& pile, StsRandom& r) { r.shuffleLikeCardGroup(pile.data(), (int)pile.size()); }
    // A creature's state.setAnimation / addAnimation calls, for the UI (no effect on the rules). spec: animation names
    // separated by '|', the first set and the rest queued (delay 0); a trailing '*' loops; a leading '=' keeps the current
    // track time. timeScale applies to the first entry.
    void animate(const Creature* who, const char* spec, float timeScale = 1) { log(CombatEvent::Animate, who, (int)(timeScale * 100 + 0.5f), spec); }
    void log(CombatEvent::Kind k, const Creature* who, int v, std::string t = {}, const Creature* src = nullptr, int flags = 0) {
        events.push_back({k, who, v, std::move(t), src, flags}); }

private:
    bool step();                                  // one GameActionManager.update() worth of logic; false = idle
    bool getNextAction();
    void useCard(Card* c, Monster* m, int energyOnUse);
    void callEndOfTurnActions();
    void roomEndTurn();
    void startOfPlayerTurn();
};

} // namespace sts
