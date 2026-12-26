// Colorless cards' use(), following cards/colorless/* and their actions (actions/unique, actions/common). Numbers
// (damage, block, magic, upgrades) come from the card table. The random cards (Chrysalis, Metamorphosis, Jack Of All
// Trades) are drawn in use(), on cardRandomRng, as the original draws them; their spots when the actions run.
#include "core/lang.h"
#include "content/content.h"
#include <algorithm>
#include <cstring>

namespace sts {

namespace {
using AE = AttackEffect;
DamageInfo hit(Combat& c, const Card& card) { return DamageInfo(&c.player, card.damage, card.damageTypeForTurn); }
void dmg(Combat& c, Card& card, Monster* m, AE fx) { c.addToBottom(damageAction(m, hit(c, card), fx)); }
void block(Combat& c, Card& k) { c.addToBottom(gainBlockAction(&c.player, &c.player, k.block)); }
void draw(Combat& c, int n) { c.addToBottom(drawCardAction(c, n)); }
void heal(Combat& c, int n) {                                   // HealAction(p, p, n)
    c.addToBottom(lambdaAction([n](Combat& cc) {
        int b = cc.player.currentHealth; cc.player.heal(cc, n);
        cc.log(CombatEvent::Heal, &cc.player, cc.player.lastHeal);
    }, ActionType::Heal));
}
bool hasRelic(Combat& c, const char* id) { return c.relicSlot(id) >= 0; }

// MakeTempCardInDrawPileAction(card, 1, randomSpot, autoPosition) for a card made in use() (its cost already 0)
ActionPtr toDrawPileRandom(const CardDef* d) {
    return lambdaAction([d](Combat& c) {
        Card* k = c.makeCard(d);
        if (k->cost > 0) { k->cost = 0; k->costForTurn = 0; }                  // cost 0 for the combat
        masterReality(c, k);
        if (c.drawPile.empty()) c.drawPile.push_back(k);
        else c.drawPile.insert(c.drawPile.begin() + c.rng->cardRandomRng.random((int32_t)c.drawPile.size() - 1), k);
        c.log(CombatEvent::CardCreated, &c.player, (int)k->uuid, d->id, nullptr, 1);
    }, ActionType::CardManipulation);
}
// Chrysalis / Metamorphosis: magicNumber random Skills / Attacks, free for the combat, shuffled into the draw pile
void randomIntoDraw(Combat& c, CardType t, int n) {
    for (int i = 0; i < n; i++) if (const CardDef* d = trulyRandomCardInCombat(c, t)) c.addToBottom(toDrawPileRandom(d));
}

// A card from the draw pile into the hand (hand full: to the discard pile, "My hand is full!")
void drawPileToHand(Combat& c, Card* k) {
    auto it = std::find(c.drawPile.begin(), c.drawPile.end(), k); if (it == c.drawPile.end()) return;
    c.drawPile.erase(it);
    if (c.hand.size() >= 10) {
        c.discardPile.push_back(k); c.log(CombatEvent::Thought, &c.player, 102);
        c.log(CombatEvent::Discard, &c.player, (int)k->uuid);
        return;
    }
    addCardToHand(c, k);
    for (Card* h : c.hand) h->applyPowers(c);
}
// CardGroup.addToRandomSpot over the draw pile's cards of a type, in draw-pile order (cardRandomRng)
std::vector<Card*> randomSpotList(Combat& c, CardType t) {
    std::vector<Card*> tmp;
    for (Card* k : c.drawPile) if (k->type == t) {
        if (tmp.empty()) tmp.push_back(k);
        else tmp.insert(tmp.begin() + c.rng->cardRandomRng.random((int32_t)tmp.size() - 1), k);
    }
    return tmp;
}

// SkillFromDeckToHandAction / AttackFromDeckToHandAction(1): the only one of the type at once, else a grid pick
struct TypeFromDeckToHand : Action {
    CardType type; const char* tip; bool opened = false;
    TypeFromDeckToHand(CardType t, const char* msg) : type(t), tip(msg) { amount = 1; actionType = ActionType::CardManipulation; }
    void update(Combat& c) override {
        if (opened) {
            if (!c.choice.answered) return;
            std::vector<Card*> picks = c.choice.picked; c.choice = Combat::Choice();
            for (Card* k : picks) drawPileToHand(c, k);
            isDone = true; return;
        }
        isDone = true;
        std::vector<Card*> tmp = randomSpotList(c, type);
        if (tmp.empty()) return;
        // tmp.getTopCard(): the list's last
        if (tmp.size() == 1) { drawPileToHand(c, tmp.back()); return; }
        c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = tmp; c.choice.need = amount; c.choice.tip = tip;
        opened = true; isDone = false;
    }
};

// ForethoughtAction(upgraded): to the bottom of the draw pile, free to play once if it costs anything
struct ForethoughtAction : Action {
    bool any; bool opened = false;
    explicit ForethoughtAction(bool u) : any(u) { actionType = ActionType::CardManipulation; }
    static void toBottom(Combat& c, Card* k) {
        if (k->cost > 0) k->freeToPlayOnce = true;
        removeFromHand(c, k); c.drawPile.insert(c.drawPile.begin(), k);
        c.log(CombatEvent::ToDrawPile, &c.player, (int)k->uuid);
    }
    void update(Combat& c) override {
        if (opened) {
            std::vector<Card*> picks; if (!takePicks(c, picks)) return;
            for (Card* k : picks) toBottom(c, k);
            isDone = true; return;
        }
        isDone = true;
        if (c.hand.empty()) return;
        if (c.hand.size() == 1 && !any) { toBottom(c, c.hand.back()); return; }
        // ForethoughtAction.TEXT[0]: "put on bottom of your draw pile."
        if (!any) openHandPick(c, c.hand, 1, tr("put on bottom of your draw pile."));
        else { openHandPick(c, c.hand, 99, tr("put on bottom of your draw pile.")); c.choice.anyNumber = true;
               c.choice.tip = std::string(tr("Choose Any Number of Cards to ")) + tr("put on bottom of your draw pile."); }
        opened = true; isDone = false;
    }
};

// MadnessAction.findAndModifyCard: a random hand card (cardRandomRng) until one that costs something this turn
// (better) or at all; it costs 0 for the combat
void madness(Combat& c) {
    bool better = false, possible = false;
    for (Card* k : c.hand) { if (k->costForTurn > 0) better = true; else if (k->cost > 0) possible = true; }
    if (!better && !possible) return;
    while (true) {
        Card* k = c.hand[c.rng->cardRandomRng.random((int32_t)c.hand.size() - 1)];
        if (better ? k->costForTurn > 0 : k->cost > 0) {
            k->cost = 0; k->costForTurn = 0;
            c.log(CombatEvent::Upgraded, &c.player, (int)k->uuid, {}, nullptr, 1);   // superFlash(GOLD)
            return;
        }
    }
}

// ---- Uncommon ----
void useBandageUp(Combat& c, Card& k, Monster*) { heal(c, k.magicNumber); }
void useBlind(Combat& c, Card& k, Monster* m) {
    if (!k.upgraded) c.addToBottom(applyPowerAction(c, m, &c.player, makeWeak(m, k.magicNumber, false), k.magicNumber));
    else for (auto& mo : c.monsters) c.addToBottom(applyPowerAction(c, mo.get(), &c.player, makeWeak(mo.get(), k.magicNumber, false), k.magicNumber));
}
void useDarkShackles(Combat& c, Card& k, Monster* m) {
    int n = k.magicNumber;
    c.addToBottom(applyPowerAction(c, m, &c.player, makeStrength(m, -n), -n));
    if (m && !m->hasPower("Artifact")) c.addToBottom(applyPowerAction(c, m, &c.player, makeRedPower("Shackled", m, n), n));
}
void useDeepBreath(Combat& c, Card& k, Monster*) {
    if (!c.discardPile.empty()) {
        c.addToBottom(emptyDeckShuffleAction());
        c.addToBottom(lambdaAction([](Combat& cc) { cc.shufflePile(cc.drawPile, cc.rng->shuffleRng); }, ActionType::Shuffle));   // ShuffleAction(drawPile)
    }
    draw(c, k.magicNumber);
}
void useDiscovery(Combat& c, Card&, Monster*) { c.addToBottom(discoveryCardAction()); }
void useDramaticEntrance(Combat& c, Card& k, Monster*) {
    c.addToBottom(damageAllEnemiesAction(&c.player, k.multiDamage, k.damageTypeForTurn, AE::SlashDiagonal));
}
void useEnlightenment(Combat& c, Card& k, Monster*) {
    bool combat = k.upgraded;
    c.addToBottom(lambdaAction([combat](Combat& cc) {          // EnlightenmentAction
        for (Card* h : cc.hand) {
            if (h->costForTurn > 1) h->costForTurn = 1;
            if (combat && h->cost > 1) h->cost = 1;
        }
    }, ActionType::CardManipulation));
}
void useFinesse(Combat& c, Card& k, Monster*) { block(c, k); draw(c, 1); }
void useFlashOfSteel(Combat& c, Card& k, Monster* m) { dmg(c, k, m, AE::SlashHorizontal); draw(c, 1); }
void useForethought(Combat& c, Card& k, Monster*) { c.addToBottom(std::make_unique<ForethoughtAction>(k.upgraded)); }
void useGoodInstincts(Combat& c, Card& k, Monster*) { block(c, k); }
bool impatienceGlow(const Combat& c, const Card&) {
    for (auto& k : c.hand) if (k->type == CardType::Attack) return false;
    return true;
}
void useImpatience(Combat& c, Card& k, Monster*) {
    int n = k.magicNumber;
    c.addToBottom(lambdaAction([n](Combat& cc) {               // ConditionalDrawAction(n, ATTACK): no Attack in hand
        for (Card* h : cc.hand) if (h->type == CardType::Attack) return;
        cc.addToTop(drawCardAction(cc, n));
    }, ActionType::Draw));
}
void useJackOfAllTrades(Combat& c, Card& k, Monster*) {
    c.addToBottom(makeTempCardInHandAction(trulyRandomColorlessCardInCombat(c), 1));
    if (k.upgraded) c.addToBottom(makeTempCardInHandAction(trulyRandomColorlessCardInCombat(c), 1));
}
void useMadness(Combat& c, Card&, Monster*) { c.addToBottom(lambdaAction(madness, ActionType::CardManipulation)); }
void useMindBlast(Combat& c, Card& k, Monster* m) {
    c.addToBottom(vfxAction(&c.player, Vfx::MindBlast, 0));   // VFXAction(MindblastEffect(dialogX, dialogY))
    c.addToBottom(damageAction(m, DamageInfo(&c.player, k.damage, DamageType::Normal), AE::None));
}
void usePanacea(Combat& c, Card& k, Monster*) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeArtifact(&c.player, k.magicNumber), k.magicNumber)); }
void usePanicButton(Combat& c, Card& k, Monster*) {
    block(c, k);
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeNoBlock(c, &c.player, k.magicNumber, false), k.magicNumber));
}
void usePurity(Combat& c, Card& k, Monster*) { c.addToBottom(exhaustUpToAction(k.magicNumber)); }
void useSwiftStrike(Combat& c, Card& k, Monster* m) { dmg(c, k, m, AE::BluntLight); }
void useTrip(Combat& c, Card& k, Monster* m) {
    if (!k.upgraded) c.addToBottom(applyPowerAction(c, m, &c.player, makeVulnerable(c, m, k.magicNumber, false), k.magicNumber));
    else for (auto& mo : c.monsters) c.addToBottom(applyPowerAction(c, mo.get(), &c.player, makeVulnerable(c, mo.get(), k.magicNumber, false), k.magicNumber));
}

// ---- Rare ----
void useApotheosis(Combat& c, Card&, Monster*) {
    c.addToBottom(lambdaAction([](Combat& cc) {                // ApotheosisAction: upgradeAllCardsInGroup
        for (Card* k : cc.hand) if (k->canUpgrade()) upgradeInCombat(cc, k);
        for (auto* g : {&cc.drawPile, &cc.discardPile, &cc.exhaustPile})
            for (Card* k : *g) if (k->canUpgrade()) { k->upgrade(); k->applyPowers(cc); }
    }, ActionType::CardManipulation));
}
void useChrysalis(Combat& c, Card& k, Monster*) { randomIntoDraw(c, CardType::Skill, k.magicNumber); }
void useHandOfGreed(Combat& c, Card& k, Monster* m) {
    DamageInfo in = hit(c, k); int gold = k.magicNumber;
    c.addToBottom(lambdaAction([m, in, gold](Combat& cc) mutable {   // GreedAction
        if (!m) return;
        cc.log(CombatEvent::AttackFx, m, (int)AE::BluntHeavy, {}, &cc.player);
        m->damage(cc, in);
        if ((m->isDying || m->currentHealth <= 0) && !m->halfDead && !m->hasPower("Minion")) {
            gainGold(cc, gold, m);
        }
        if (cc.areMonstersBasicallyDead()) cc.clearPostCombatActions();
    }, ActionType::Damage));
}
void useMagnetism(Combat& c, Card& k, Monster*) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower("Magnetism", &c.player, k.magicNumber), k.magicNumber)); }
void useMasterOfStrategy(Combat& c, Card& k, Monster*) { draw(c, k.magicNumber); }
void useMayhem(Combat& c, Card& k, Monster*) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower("Mayhem", &c.player, k.magicNumber), k.magicNumber)); }
void useMetamorphosis(Combat& c, Card& k, Monster*) { randomIntoDraw(c, CardType::Attack, k.magicNumber); }
void usePanache(Combat& c, Card& k, Monster*) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower("Panache", &c.player, k.magicNumber), k.magicNumber)); }
void useSadisticNature(Combat& c, Card& k, Monster*) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower("Sadistic", &c.player, k.magicNumber), k.magicNumber)); }
void useSecretTechnique(Combat& c, Card&, Monster*) { c.addToBottom(std::make_unique<TypeFromDeckToHand>(CardType::Skill, tr("Choose a Skill to Add to Your Hand"))); }
void useSecretWeapon(Combat& c, Card&, Monster*) { c.addToBottom(std::make_unique<TypeFromDeckToHand>(CardType::Attack, tr("Choose an Attack to Add to Your Hand."))); }
void useTheBomb(Combat& c, Card& k, Monster*) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower("TheBomb", &c.player, 3, k.magicNumber), 3)); }
void useThinkingAhead(Combat& c, Card&, Monster*) {
    draw(c, 2);
    if (!c.hand.empty()) c.addToBottom(putOnDeckAction(1));    // checked in use(), as the original does
}
void useTransmutation(Combat& c, Card& k, Monster*) {
    bool up = k.upgraded, free = k.freeToPlayOnce;
    int onUse = std::max(k.energyOnUse, c.energy);              // energyOnUse < totalCount: totalCount
    c.addToBottom(lambdaAction([up, free, onUse](Combat& cc) {  // TransmutationAction
        int effect = onUse != -1 ? onUse : cc.energy;
        int cx = cc.relicSlot("Chemical X");
        if (cx >= 0) { effect += 2; cc.log(CombatEvent::RelicFlash, &cc.player, cx); }
        if (effect <= 0) return;
        for (int i = 0; i < effect; i++) {
            const CardDef* d = trulyRandomColorlessCardInCombat(cc); if (!d) break;
            Card* tmp = cc.makeCard(d); if (up) tmp->upgrade(); tmp->setCostForTurn(0);
            cc.addToBottom(makeTempCopyInHandAction(*tmp));
        }
        if (!free) cc.energy = 0;
    }, ActionType::CardManipulation));
}
void useViolence(Combat& c, Card& k, Monster*) {
    int n = k.magicNumber;
    c.addToBottom(lambdaAction([n](Combat& cc) {               // DrawPileToHandAction(n, ATTACK)
        if (cc.drawPile.empty()) return;
        std::vector<Card*> tmp = randomSpotList(cc, CardType::Attack);
        for (int i = 0; i < n && !tmp.empty(); i++) {
            cc.rng->shuffleRng.shuffleLikeCardGroup(tmp.data(), (int)tmp.size());   // tmp.shuffle(): shuffleRng
            Card* k = tmp.front(); tmp.erase(tmp.begin());                         // getBottomCard
            drawPileToHand(cc, k);
        }
    }, ActionType::CardManipulation));
}

// ---- Special (events) ----
void useApparition(Combat& c, Card&, Monster*) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower("IntangiblePlayer", &c.player, 1), 1)); }
void useBite(Combat& c, Card& k, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::Bite, 0.3f, 5));  // BiteEffect(hb.cX, hb.cY - 40, GOLD_COLOR): on the target
    dmg(c, k, m, AE::None);
    heal(c, k.magicNumber);
}
void useRitualDagger(Combat& c, Card& k, Monster* m) {   // RitualDaggerAction: a fatal blow grows this card (its uuid) by magicNumber
    DamageInfo in = hit(c, k); const int amt = k.magicNumber; Card* card = &k;
    c.addToBottom(lambdaAction([m, in, amt, card](Combat& cc) mutable {
        if (!m) return;
        cc.log(CombatEvent::AttackFx, m, (int)AE::SlashHorizontal, {}, &cc.player);
        m->damage(cc, in);
        if ((m->isDying || m->currentHealth <= 0) && !m->halfDead && !m->hasPower("Minion")) {
            for (auto& pc : cc.cardPool) if (pc->uuid == card->uuid) { pc->misc += amt; pc->baseDamage = pc->misc; }
        }
        if (cc.areMonstersBasicallyDead()) cc.clearPostCombatActions();
    }));
}
void useJAX(Combat& c, Card& k, Monster*) {
    c.addToBottom(loseHpAction(&c.player, &c.player, 3));
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, k.magicNumber), k.magicNumber));
}

// ---- Hooks ----
// Mind Blast: its damage is the draw pile's size (applyPowers)
void mindBlastPre(Combat& c, Card& k) { k.baseDamage = (int)c.drawPile.size(); }
// Secret Technique / Secret Weapon: only with a Skill / an Attack in the draw pile
bool secretTechCanUse(Combat& c, const Card&) { for (Card* x : c.drawPile) if (x->type == CardType::Skill) return true; return false; }
bool secretWeapCanUse(Combat& c, const Card&) { for (Card* x : c.drawPile) if (x->type == CardType::Attack) return true; return false; }
} // namespace

void registerColorlessCards() {
    static bool done = false;
    if (done) return;
    done = true;
    static const struct { const char* id; CardUseFn fn; } uses[] = {
        {"Bandage Up", useBandageUp}, {"Blind", useBlind}, {"Dark Shackles", useDarkShackles}, {"Deep Breath", useDeepBreath},
        {"Discovery", useDiscovery}, {"Dramatic Entrance", useDramaticEntrance}, {"Enlightenment", useEnlightenment},
        {"Finesse", useFinesse}, {"Flash of Steel", useFlashOfSteel}, {"Forethought", useForethought},
        {"Good Instincts", useGoodInstincts}, {"Impatience", useImpatience}, {"Jack Of All Trades", useJackOfAllTrades},
        {"Madness", useMadness}, {"Mind Blast", useMindBlast}, {"Panacea", usePanacea}, {"PanicButton", usePanicButton},
        {"Purity", usePurity}, {"Swift Strike", useSwiftStrike}, {"Trip", useTrip},
        {"Apotheosis", useApotheosis}, {"Chrysalis", useChrysalis}, {"HandOfGreed", useHandOfGreed}, {"Magnetism", useMagnetism},
        {"Master of Strategy", useMasterOfStrategy}, {"Mayhem", useMayhem}, {"Metamorphosis", useMetamorphosis},
        {"Panache", usePanache}, {"Sadistic Nature", useSadisticNature}, {"Secret Technique", useSecretTechnique},
        {"Secret Weapon", useSecretWeapon}, {"The Bomb", useTheBomb}, {"Thinking Ahead", useThinkingAhead},
        {"Transmutation", useTransmutation}, {"Violence", useViolence},
        {"Ghostly", useApparition}, {"Bite", useBite}, {"J.A.X.", useJAX}, {"RitualDagger", useRitualDagger},
    };
    for (auto& u : uses) {
        if (!findCardDef(u.id)) continue;   // a misspelt id would silently do nothing: the host test checks every one
        registerCardUse(u.id, u.fn);
    }
    CardHooks im; im.goldGlow = impatienceGlow; registerCardHooks("Impatience", im);
    CardHooks mb; mb.preCalc = mindBlastPre; registerCardHooks("Mind Blast", mb);
    CardHooks st; st.canUse = secretTechCanUse; registerCardHooks("Secret Technique", st);
    CardHooks sw; sw.canUse = secretWeapCanUse; registerCardHooks("Secret Weapon", sw);
}

} // namespace sts
