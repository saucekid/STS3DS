// Per-character soak: whole fights played by a bot over many seeds, for hangs, bad states and a rough balance figure.
//   test_soak runs  <class 0-3> <seeds> [first] [hp]   (hp: the starting HP times this, 3 by default: the bot is a poor
//                                                 player, and with the real HP it rarely leaves Act 1) runs of four acts (won: past the third) from the class's own deck, with rewards, relics,
//                                                 potions, rest sites and a shop between fights; reports how far they get
//                                                 [wrath] [draft]: how the bot plays the Watcher and picks cards (below)
//   test_soak chaos <class 0-3> <seeds> [first]   one fight each with a random deck of every colour, random relics and
//                                                 potions against any encounter; covers every card, relic and potion
// With one seed it prints every card, pile and power as it goes (to look into a seed that failed).
// The map is a fixed list of rooms, so the win rates compare the classes with each other, not with a person's.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "content/cards.gen.cpp"
#include "content/content.h"
#include "core/character.h"
#include "core/combat.h"
#include "core/potion.h"
#include "core/relic.h"
#include "core/rewards.h"
#include "core/unlocks.h"

using namespace sts;

static bool g_trace = false; static float g_hp = 3; static int g_fails = 0; static std::string g_where;
static std::map<std::string, int> g_bad; static std::set<std::string> g_played, g_relics, g_potions;
static int g_draft = 3;   // 0 no card rewards, 1 the rarest, 2 the rarest but never Blasphemy, 3 the best plain numbers
static int g_wrathMode = 3;   // how the bot takes Wrath: 0 never, 1 when few blows are due, 2 with a way out in hand, 3 the Calm combo
static long g_lost[2] = {}, g_turns[2] = {};   // HP lost and turns ended, outside / in Wrath
static int g_fights = 0, g_stale = 0, g_longest = 0;
static void bad(const std::string& what) {
    g_fails++;
    if (g_bad[what]++ < 3) { std::printf("  BAD %s: %s\n", what.c_str(), g_where.c_str()); std::fflush(stdout); }
}
#define WANT(cond) do { if (!(cond)) bad(#cond); } while (0)

struct Owned { const RelicDef* def; int counter; };
struct Run {
    const CharacterDef* ch; int hp, maxHp, gold; std::vector<RewardCard> deck; std::vector<Owned> relics;
    const PotionDef* belt[kPotionSlots] = {}; StsRandom cardRng, potionRng; int blizz = kCardBlizzStart; CardPools pools; RelicPools relicPools;
    bool has(const char* id) const { for (auto& r : relics) if (!std::strcmp(r.def->id, id)) return true; return false; }
};

static void invariants(Combat& c) {
    WANT(c.phase == Combat::Phase::WaitingOnUser || c.choice.open || c.outcome() != Combat::Outcome::Ongoing);   // else settle() gave up
    WANT(c.player.currentHealth >= 0); WANT(c.player.currentHealth <= c.player.maxHealth); WANT(c.player.currentBlock >= 0);
    WANT(c.energy >= 0); WANT(c.hand.size() <= 10);
    WANT(c.maxOrbs >= 0 && c.maxOrbs <= 10); WANT((int)c.orbs.size() == c.maxOrbs);
    for (auto& m : c.monsters) { WANT(m->currentHealth >= 0); WANT(m->currentHealth <= m->maxHealth); WANT(m->currentBlock >= 0); }
    // a card is in one pile at most. (Once the fight is over a copy still in play stays in limbo twice: useCard parks it
    // beside the power's own entry, and the actions that take both out no longer run.)
    if (c.outcome() != Combat::Outcome::Ongoing) return;
    std::set<const Card*> seen;
    for (auto* pile : {&c.drawPile, &c.hand, &c.discardPile, &c.exhaustPile, &c.limbo})
        for (Card* k : *pile) { WANT(k && k->def); if (!seen.insert(k).second) bad("a card twice: " + std::string(k->def->id)); }
}

static void trace(Combat& c, const std::string& did) {
    std::printf("turn %d %s | hp %d block %d energy %d |", c.turn, did.c_str(), c.player.currentHealth, c.player.currentBlock, c.energy);
    for (auto& p : c.player.powers) std::printf(" %s %d,", p->id.c_str(), p->amount);
    const char* names[] = {"draw", "hand", "discard", "exhaust", "limbo"}; int n = 0;
    for (auto* pile : {&c.drawPile, &c.hand, &c.discardPile, &c.exhaustPile, &c.limbo}) { std::printf("\n    %s:", names[n++]); for (Card* k : *pile) std::printf(" %s#%u", k->def->id, k->uuid); }
    std::printf("\n");
}

static void answer(Combat& c, StsRandom& pick) {
    for (int n = 0; c.choice.open && n < 50; n++) {
        auto& ch = c.choice; std::vector<Card*> v = ch.from, got;
        int want = std::min(ch.need, (int)v.size());
        if (ch.anyNumber) want = pick.random((int32_t)want);
        else if (ch.canCancel && pick.random((int32_t)9) == 0) want = 0;
        while ((int)got.size() < want) { int i = pick.random((int32_t)v.size() - 1); got.push_back(v[i]); v.erase(v.begin() + i); }
        ch.picked = got; ch.answered = true; c.settle();
        if (n == 49) bad("a choice that never closes");
    }
}

static int incoming(Combat& c) {
    int d = 0; for (auto& m : c.monsters) if (!m->isDeadOrEscaped() && m->intentDmg > 0) d += m->intentDmg * std::max(1, m->intentMulti);
    return d;
}
// What playing the card looks worth now (the balance bot): damage that lands, a kill, block that is needed, powers early.
static float worth(Combat& c, Card& k, Monster* m) {
    float v = 0; const int need = std::max(0, incoming(c) - c.player.currentBlock);
    if (k.type == CardType::Curse || k.type == CardType::Status) return 0.5f;
    if (k.type == CardType::Attack) {
        k.calculateCardDamage(c, m);
        if (k.isMultiDamage()) { for (size_t i = 0; i < k.multiDamage.size() && i < c.monsters.size(); i++) if (!c.monsters[i]->isDeadOrEscaped()) v += (float)std::min(k.multiDamage[i], c.monsters[i]->currentHealth + c.monsters[i]->currentBlock); }
        else {
            const int hp = m->currentHealth + m->currentBlock; v += (float)std::min(std::max(0, k.damage), hp);
            if (k.damage >= hp) v += 6 + (m->intentDmg > 0 ? m->intentDmg * std::max(1, m->intentMulti) : 0);
        }
        v += 1;
    }
    if (k.baseBlock > 0) v += 1.2f * std::min(std::max(0, k.block), need) + 0.1f;
    if (k.type == CardType::Power) v += c.turn <= 3 ? 14 : 6;
    if (k.type == CardType::Skill && k.baseBlock <= 0) v += 5;
    // the Watcher's stances: into Wrath only when the turn's blows are few or the hit kills, out of it before they land
    auto one = [&](std::initializer_list<const char*> ids) { for (auto* s : ids) if (!std::strcmp(k.def->id, s)) return true; return false; };
    if (c.stance == Stance::Wrath) { if (one({"Vigilance", "EmptyFist", "EmptyBody", "EmptyMind", "ClearTheMind", "InnerPeace", "FearNoEvil"})) v += (float)incoming(c); }
    else if (one({"Eruption", "Crescendo", "Tantrum", "Indignation"})) {
        bool out = false; for (Card* h : c.hand) if (!std::strcmp(h->def->id, "Vigilance") || !std::strncmp(h->def->id, "Empty", 5)) out = true;
        if (g_wrathMode == 3) {                                      // 3: the combo. From Calm it pays for itself; Attacks in hand gain from it
            int atk = 0; for (Card* h : c.hand) if (h != &k && h->type == CardType::Attack) atk += std::max(0, h->baseDamage);
            const int left = c.energy - std::max(0, k.costForTurn) + (c.stance == Stance::Calm ? 2 : 0);
            v += std::min((float)atk, 7.0f * left) + (c.stance == Stance::Calm ? 10 : 0);
            if (!out) v -= (float)need;
            return v / std::max(0.7f, (float)k.costForTurn);
        }
        if (g_wrathMode == 0) return 0;                              // never
        if (g_wrathMode == 2 ? !out && need > 0 : need > 6) v -= (float)need * 2;   // 2: only with a way out in hand
    }
    if (g_wrathMode == 3 && c.stance == Stance::Neutral && one({"Vigilance", "FearNoEvil", "InnerPeace", "ClearTheMind", "LikeWater"})) v += 10;   // Calm: 2 energy later
    const int cost = k.costForTurn == -1 ? c.energy : k.costForTurn;
    return v / std::max(0.7f, (float)cost);
}

static void throwPotion(Combat& c, const PotionDef** belt, int slots, StsRandom& pick) {
    for (int i = 0; i < slots; i++) {
        const PotionDef* p = belt[i]; if (!p || !canUsePotion(c, *p)) continue;
        std::vector<Monster*> alive; for (auto& m : c.monsters) if (!m->isDeadOrEscaped()) alive.push_back(m.get());
        if (alive.empty()) return;
        belt[i] = nullptr; g_potions.insert(p->id);                 // TopPanel.destroyPotion
        usePotion(c, *p, alive[pick.random((int32_t)alive.size() - 1)]); c.settle(); answer(c, pick); invariants(c); return;
    }
}

// Plays the fight out. smart: the balance bot; else random legal play.
static Combat::Outcome playOut(Combat& c, StsRandom& pick, bool smart, bool bigFight, int maxTurns) {
    answer(c, pick); invariants(c);
    int guard = 0, lastTurn = -1, played = 0;
    while (c.outcome() == Combat::Outcome::Ongoing && !c.smoked && c.turn < maxTurns) {
        if (++guard > 20000) { bad("a fight that never ends"); break; }
        if (c.turn != lastTurn) { lastTurn = c.turn; played = 0; if (c.belt && (!smart ? pick.random((int32_t)3) == 0 : bigFight || c.player.currentHealth < c.player.maxHealth / 3)) throwPotion(c, c.belt, c.beltSlots, pick); }
        if (c.outcome() != Combat::Outcome::Ongoing || c.smoked) break;
        std::vector<Monster*> alive; for (auto& m : c.monsters) if (!m->isDeadOrEscaped()) alive.push_back(m.get());
        int card = -1; Monster* tgt = nullptr;
        if (!alive.empty() && played < 60) {
            if (smart) {
                float best = 0;
                for (int i = 0; i < (int)c.hand.size(); i++) for (Monster* m : alive) {
                    if (!c.hand[i]->canUse(c, m)) continue;
                    float w = worth(c, *c.hand[i], m); if (w > best) { best = w; card = i; tgt = m; }
                }
            } else for (int t = 0; t < 8 && card < 0 && !c.hand.empty(); t++) {
                int i = pick.random((int32_t)c.hand.size() - 1); Monster* m = alive[pick.random((int32_t)alive.size() - 1)];
                if (c.hand[i]->canUse(c, m)) { card = i; tgt = m; }
            }
        }
        std::string id = card >= 0 ? c.hand[card]->def->id : "";
        const int hp0 = c.player.currentHealth, w0 = c.stance == Stance::Wrath;
        if (card >= 0 && c.play(card, tgt)) { g_played.insert(id); played++; } else c.endTurn();
        c.settle(); answer(c, pick);
        if (id.empty()) { g_turns[w0]++; g_lost[w0] += std::max(0, hp0 - c.player.currentHealth); }
        if (g_trace) trace(c, id.empty() ? "End Turn" : id);
        const std::string w = g_where; g_where += " turn " + std::to_string(c.turn) + " after " + (id.empty() ? "End Turn" : id); invariants(c); g_where = w;
        c.events.clear();
    }
    g_fights++; g_longest = std::max(g_longest, c.turn);
    return c.outcome();
}

static std::unique_ptr<Combat> build(Run& r, RunRngs& rngs, int64_t seed) {
    rngs = RunRngs{StsRandom(seed), StsRandom(seed), StsRandom(seed), StsRandom(seed), StsRandom(seed)};
    auto c = std::make_unique<Combat>(); c->rng = &rngs; c->cls = r.ch->cls;
    c->player.maxHealth = r.maxHp; c->player.currentHealth = r.hp; c->player.gold = r.gold;
    for (auto& rc : r.deck) {
        Card* k = c->makeCard(rc.def, rc.upgraded);
        if (rc.misc > 0) { k->misc = rc.misc; if (!std::strcmp(rc.def->id, "Genetic Algorithm")) k->baseBlock = k->block = rc.misc; else k->baseDamage = k->damage = rc.misc; }
        c->masterDeck.push_back(k); c->deckUpgraded.push_back(rc.upgraded);
    }
    for (auto& o : r.relics) { c->addRelic(o.def, o.counter); g_relics.insert(o.def->id); }
    c->player.isBloodied = c->player.currentHealth <= c->player.maxHealth / 2.0f;
    c->belt = r.belt; c->beltSlots = kPotionSlots; c->potionRng = &r.potionRng; c->cardRng = &r.cardRng;
    return c;
}

static Run newRun(PlayerClass cls, int64_t seed) {
    Run r; r.ch = &characterDef(cls); r.hp = r.maxHp = r.ch->maxHp; r.gold = r.ch->gold; r.cardRng = StsRandom(seed); r.potionRng = StsRandom(seed);
    for (int i = 0; i < 12 && r.ch->deck[i]; i++) r.deck.push_back({findCardDef(r.ch->deck[i]), false});
    r.relics.push_back({findRelicDef(r.ch->relic), relicInitialCounter(findRelicDef(r.ch->relic))});
    setPotionClass(cls); buildCardPools(r.pools, r.ch->color);
    StsRandom rr(seed); initRelicPools(r.relicPools, r.ch->relicColor, rr);
    return r;
}
static void gainRelic(Run& r, RelicTier t, int act, int floor, bool shop = false) {
    RelicSpawnContext x; x.floorNum = floor; x.actNum = act; x.inShop = shop; for (auto& o : r.relics) x.owned.push_back(o.def->id);
    x.nonBasicAttack = x.nonBasicSkill = x.hasPower = true;
    const RelicDef* d = returnRandomRelic(r.relicPools, t, x); if (!d) return;
    r.relics.push_back({d, relicInitialCounter(d)});
    RelicRun e{r.hp, r.maxHp, r.gold}; relicOnEquip(d, e); r.hp = e.hp; r.maxHp = e.maxHp; r.gold = e.gold;
}

static double g_kindLost[3] = {}; static int g_kindN[3] = {}, g_kindTurns[3] = {};   // Act 1: HP lost a fight, by monster / elite / boss room
struct Tally { int won = 0, heart = 0, diedAct[5] = {}, diedBoss = 0, floors = 0; std::map<std::string, int> killers; };

static void oneRun(PlayerClass cls, int64_t seed, Tally& t) {
    Run r = newRun(cls, seed); r.hp = r.maxHp = (int)(r.maxHp * g_hp); StsRandom pick(seed * 31 + 7), monsterRng(seed), misc(seed + 5); int floor = 0, blizzPot = 0;
    // m monster, e elite, r rest, t chest, s shop, b boss: a plain path through an act
    static const char* kPath = "mmmsmretmmermrb";
    for (int act = 1; act <= 4; act++) {
        if (act == 4) { t.won++; kPath = "rseb"; }                   // The Ending, as with the three keys
        const int burning = pick.random((int32_t)2);                 // which of the act's elites burns (the emerald key's)
        MonsterLists lists; generateActMonsters(act, lists, monsterRng); auto bosses = initializeActBoss(act, monsterRng);
        size_t mi = 0, ei = 0;
        for (const char* p = kPath; *p; p++) {
            floor++;
            if (*p == 'r') {
                if (r.hp < r.maxHp * 0.6f) r.hp = std::min(r.maxHp, r.hp + (int)(r.maxHp * 0.3f));
                else for (int n = 0; n < 40; n++) { auto& k = r.deck[pick.random((int32_t)r.deck.size() - 1)]; if (!k.upgraded && k.def->type != CardType::Curse) { k.upgraded = true; break; } }
                continue;
            }
            if (*p == 't') { gainRelic(r, returnRandomRelicTier(misc), act, floor); continue; }
            if (*p == 's') {
                if (r.gold >= 150) { gainRelic(r, RelicTier::Shop, act, floor, true); r.gold -= 150; }
                for (size_t i = 0; r.gold >= 75 && i < r.deck.size(); i++) if (!std::strncmp(r.deck[i].def->id, "Strike", 6)) { r.deck.erase(r.deck.begin() + i); r.gold -= 75; break; }
                continue;
            }
            const RoomKind kind = *p == 'b' ? RoomKind::Boss : *p == 'e' ? RoomKind::Elite : RoomKind::Monster;
            const std::string key = kind == RoomKind::Boss ? bosses[0] : kind == RoomKind::Elite ? lists.elites[ei++] : lists.monsters[mi++];
            RunRngs rngs; auto c = build(r, rngs, seed + floor); c->eliteRoom = kind == RoomKind::Elite; c->floorNum = floor; c->actNum = act;
            if (kind == RoomKind::Elite && act < 4 && (int)ei - 1 == burning) c->emeraldBuff = misc.random((int32_t)0, (int32_t)3);
            g_where = std::string(r.ch->id) + " seed " + std::to_string(seed) + " floor " + std::to_string(floor) + " " + key;
            if (!buildEncounter(*c, key.c_str())) { bad("no encounter " + key); return; }
            c->start(); c->settle();
            auto out = playOut(*c, pick, true, kind != RoomKind::Monster, 100);
            if (out == Combat::Outcome::Ongoing && !c->smoked) { g_stale++; out = Combat::Outcome::Defeat; }
            if (act == 1) { const int kd = (int)kind; g_kindLost[kd] += r.hp - c->player.currentHealth; g_kindN[kd]++; g_kindTurns[kd] += c->turn; }
            if (act == 4 && kind == RoomKind::Boss && out == Combat::Outcome::Victory) { t.heart++; t.floors += floor; return; }
            if (out == Combat::Outcome::Defeat) { t.diedAct[act]++; t.diedBoss += kind == RoomKind::Boss; t.killers[key]++; t.floors += floor; return; }
            r.hp = c->player.currentHealth; r.maxHp = c->player.maxHealth; r.gold = c->player.gold;
            WANT(r.hp > 0);
            for (size_t i = 0; i < r.relics.size() && i < c->relicCounter.size(); i++) r.relics[i].counter = c->relicCounter[i];
            for (int i : c->deckUpgrades) if (i < (int)r.deck.size()) r.deck[i].upgraded = true;
            r.gold += rollCombatGold(misc, misc, kind, false);
            if (kind == RoomKind::Elite) gainRelic(r, returnRandomRelicTier(misc), act, floor);
            if (kind == RoomKind::Boss) { if (act < 3) { gainRelic(r, RelicTier::Boss, act, floor); r.hp = r.maxHp; } }
            if (const PotionDef* d = rollPotionDrop(r.potionRng, blizzPot, false)) for (auto& b : r.belt) if (!b) { b = d; break; }
            auto cards = getRewardCards(r.cardRng, r.blizz, r.pools, kind, act >= 3 ? 0.5f : act == 2 ? 0.25f : 0, 3, 1, r.has("PrismaticShard"));
            WANT(cards.size() == 3);
            if (g_draft && !cards.empty() && r.deck.size() < 28) {
                auto rate = [&](const RewardCard& k) {
                    if (g_draft >= 2 && !std::strcmp(k.def->id, "Blasphemy")) return -1.0f;
                    if (g_draft < 3) return (float)k.def->rarity;
                    Card* q = c->makeCard(k.def, k.upgraded); return (float)(std::max(0, q->baseDamage) + std::max(0, q->baseBlock)) / std::max(1, q->cost);
                };
                size_t b = 0; for (size_t i = 1; i < cards.size(); i++) if (rate(cards[i]) > rate(cards[b])) b = i;
                if (rate(cards[b]) >= 0) r.deck.push_back(cards[b]);
            }
        }
    }
    t.floors += floor;
}

static void oneChaos(PlayerClass cls, int64_t seed, const std::vector<const CardDef*>& all, const std::vector<std::string>& keys) {
    Run r = newRun(cls, seed); StsRandom pick(seed * 131 + 11); r.deck.clear();
    r.hp = r.maxHp = seed % 3 ? 400 : 60;
    for (int i = 0; i < 24; i++) r.deck.push_back({all[(size_t)(seed * 24 + i) % all.size()], pick.random((int32_t)2) == 0});   // every card in turn
    for (int i = 0; i < 6; i++) { const RelicDef* d = &kRelicDefs[(size_t)(seed * 6 + i) % kRelicDefCount]; if (!r.has(d->id)) r.relics.push_back({d, relicInitialCounter(d)}); }
    if (seed % 2) r.relics.push_back({findRelicDef("PrismaticShard"), -1});
    for (int i = 0; i < kPotionSlots; i++) r.belt[i] = &kPotions[(size_t)(seed * 3 + i) % kPotionCount];
    const std::string& key = keys[(size_t)pick.random((int32_t)keys.size() - 1)];
    RunRngs rngs; auto c = build(r, rngs, seed); c->ascension = (int)(seed % 21); c->eliteRoom = seed % 5 == 0;
    c->actNum = 1 + (int)(seed % 3); if (seed % 7 == 0) c->emeraldBuff = pick.random((int32_t)3);
    g_where = std::string("chaos ") + r.ch->id + " seed " + std::to_string(seed) + " " + key;
    if (!buildEncounter(*c, key.c_str())) { bad("no encounter " + key); return; }
    if (g_trace) { for (auto& o : r.relics) std::printf("%s, ", o.def->id); std::printf("\n"); }
    c->start(); c->settle();
    if (playOut(*c, pick, false, false, 40) == Combat::Outcome::Ongoing && !c->smoked) g_stale++;
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 4) { std::printf("test_soak runs|chaos <class 0-3> <seeds> [first]\n"); return 2; }
    const bool chaos = !std::strcmp(argv[1], "chaos"); const PlayerClass cls = (PlayerClass)std::atoi(argv[2]);
    const int n = std::atoi(argv[3]); const int64_t first = argc > 4 ? std::atoll(argv[4]) : 1; if (argc > 5) g_hp = (float)std::atof(argv[5]); if (argc > 6) g_wrathMode = std::atoi(argv[6]); if (argc > 7) g_draft = std::atoi(argv[7]);
    g_trace = n == 1;
    registerRedCards(); registerColorlessCards(); registerGreenCards(); registerBlueCards(); registerPurpleCards();
    const char* id = characterDef(cls).id;
    if (!chaos) {
        Tally t; for (int i = 0; i < n; i++) oneRun(cls, first + i, t);
        std::printf("%s: %d runs, %d won (%.1f%%), %d beat the Heart, died in act 1/2/3/4: %d/%d/%d/%d (%d at a boss), mean floor %.1f; %d fights, longest %d turns, %d cut off\n",
                    id, n, t.won, 100.0 * t.won / n, t.heart, t.diedAct[1], t.diedAct[2], t.diedAct[3], t.diedAct[4], t.diedBoss, (double)t.floors / n, g_fights, g_longest, g_stale);
        std::printf("  %.1f turns a fight, HP lost an enemy turn: %.1f", (double)(g_turns[0] + g_turns[1]) / std::max(1, g_fights), (double)g_lost[0] / std::max(1L, g_turns[0]));
        if (g_turns[1]) std::printf(", in Wrath %.1f (%.0f%% of turns)", (double)g_lost[1] / g_turns[1], 100.0 * g_turns[1] / (g_turns[0] + g_turns[1]));
        std::printf("\n");
        std::printf("  Act 1, HP lost (turns) a fight:"); const char* kn[] = {"monster", "elite", "boss"};
        for (int i = 0; i < 3; i++) std::printf(" %s %.1f (%.1f)%s", kn[i], g_kindLost[i] / std::max(1, g_kindN[i]), (double)g_kindTurns[i] / std::max(1, g_kindN[i]), i < 2 ? "," : "\n");
        std::vector<std::pair<int, std::string>> k; for (auto& e : t.killers) k.push_back({e.second, e.first}); std::sort(k.rbegin(), k.rend());
        std::printf("  most deaths:"); for (size_t i = 0; i < k.size() && i < 6; i++) std::printf(" %s %d%s", k[i].second.c_str(), k[i].first, i < 5 ? "," : ""); std::printf("\n");
    } else {
        std::vector<const CardDef*> all; for (int i = 0; i < kCardDefCount; i++) if (std::strncmp(kCardDefs[i].id, "DEPRECATED", 10)) all.push_back(&kCardDefs[i]);
        std::vector<std::string> keys; std::set<std::string> ks;
        for (int act = 1; act <= 4; act++) for (int s = 1; s < 40; s++) {
            StsRandom m(s); MonsterLists l; generateActMonsters(act, l, m);
            for (auto& e : l.monsters) ks.insert(e); for (auto& e : l.elites) ks.insert(e); for (auto& e : initializeActBoss(act, m)) ks.insert(e);
        }
        keys.assign(ks.begin(), ks.end());
        for (int i = 0; i < n; i++) oneChaos(cls, first + i, all, keys);
        std::printf("%s chaos: %d fights over %d encounters, longest %d turns, %d cut off; cards played %d/%d, relics %d/%d, potions %d/%d\n", id, g_fights, (int)keys.size(),
                    g_longest, g_stale, (int)g_played.size(), (int)all.size(), (int)g_relics.size(), kRelicDefCount, (int)g_potions.size(), kPotionCount);
        std::string miss; for (auto* d : all) if (!g_played.count(d->id)) miss += std::string(" ") + d->id + ",";
        if (!miss.empty()) std::printf("  never played:%s\n", miss.c_str());
    }
    for (auto& b : g_bad) std::printf("  %d x %s\n", b.second, b.first.c_str());
    std::printf(g_fails ? "%s: %d FAILED\n" : "%s: soak passed\n", id, g_fails);
    return g_fails ? 1 : 0;
}
