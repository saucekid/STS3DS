// Ironclad cards' use(), following cards/red/*. Numbers (damage, block, magic, upgrades) come from the card table.
// VFXActions keep the original's order and durations (the queue waits on them); the effects are drawn by the UI. SFX are the UI's.
#include "content/content.h"
#include "core/mods.h"
#include "core/rewards.h"
#include "core/character.h"
#include <cstring>

namespace sts {

namespace {
using AE = AttackEffect;
DamageInfo hit(Combat& c, const Card& card) { return DamageInfo(&c.player, card.damage, card.damageTypeForTurn); }
void dmg(Combat& c, Card& card, Monster* m, AE fx) { c.addToBottom(damageAction(m, hit(c, card), fx)); }
void weak(Combat& c, Monster* m, int n) { c.addToBottom(applyPowerAction(c, m, &c.player, makeWeak(m, n, false), n)); }
void vuln(Combat& c, Monster* m, int n) { c.addToBottom(applyPowerAction(c, m, &c.player, makeVulnerable(c, m, n, false), n)); }

// ---- Basic ----
void useStrike(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashDiagonal); }
void useDefend(Combat& c, Card& card, Monster*) { c.addToBottom(gainBlockAction(&c.player, &c.player, card.block)); }
void useBash(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::BluntHeavy); vuln(c, m, card.magicNumber); }

// ---- Attacks ----
void useAnger(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::BluntHeavy);
    c.addToBottom(vfxAction(&c.player, Vfx::VerticalAura, 0));   // VerticalAuraEffect(FIREBRICK) on the player
    c.addToBottom(makeCopyInDiscardAction(card));          // MakeTempCardInDiscardAction(makeStatEquivalentCopy(), 1)
}
void useBloodForBlood(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashHeavy); }
void useBludgeon(Combat& c, Card& card, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::WeightyImpact, 0));   // WeightyImpactEffect(hb centre)
    c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.8f));      // WaitAction(0.8F)
    dmg(c, card, m, AE::None);
}
void useBodySlam(Combat& c, Card& card, Monster* m) {
    card.baseDamage = c.player.currentBlock;
    card.calculateCardDamage(c, m);
    c.addToBottom(damageAction(m, DamageInfo(&c.player, card.damage, DamageType::Normal), AE::BluntHeavy));
}
void useCarnage(Combat& c, Card& card, Monster* m) {
    c.addToBottom(vfxAction(m, Vfx::ViolentAttack, 0.4f));   // ViolentAttackEffect(RED), 0.4 s
    for (int i = 0; i < 5; i++) c.addToBottom(vfxAction(m, Vfx::StarBounce, 0));
    dmg(c, card, m, AE::BluntHeavy);
}
void useClash(Combat& c, Card& card, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::Clash, 0.1f));
    dmg(c, card, m, AE::None);
}
void useCleave(Combat& c, Card& card, Monster*) {
    c.addToBottom(sfxAction("ATTACK_HEAVY"));
    c.addToBottom(vfxAction(&c.player, Vfx::Cleave, 0.1f));
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::None));
}
void useClothesline(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::BluntHeavy); weak(c, m, card.magicNumber); }
bool dropkickGlow(const Combat& c, const Card&) {
    for (auto& m : c.monsters) if (!m->isDeadOrEscaped() && m->hasPower("Vulnerable")) return true;
    return false;
}
void useDropkick(Combat& c, Card& card, Monster* m) {
    DamageInfo in = hit(c, card);
    c.addToBottom(lambdaAction([m, in](Combat& cc) {         // DropkickAction
        if (m && m->hasPower("Vulnerable")) {
            cc.addToTop(drawCardAction(cc, 1));
            cc.addToTop(gainEnergyAction(1));
        }
        cc.addToTop(damageAction(m, in, AE::BluntHeavy));
    }));
}
void useFeed(Combat& c, Card& card, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::BiteScarlet, 0.3f));   // BiteEffect(hb.cX, hb.cY - 40, SCARLET)
    DamageInfo in = hit(c, card); int amt = card.magicNumber;
    c.addToBottom(lambdaAction([m, in, amt](Combat& cc) mutable {   // FeedAction
        if (!m) return;
        cc.log(CombatEvent::AttackFx, m, (int)AE::None, {}, &cc.player);
        m->damage(cc, in);
        if ((m->isDying || m->currentHealth <= 0) && !m->halfDead && !m->hasPower("Minion")) {
            if (!blight(BL_FULL_BELLY)) {                    // increaseMaxHp(amount, false)
                cc.player.maxHealth += amt;
                int b = cc.player.currentHealth; cc.player.heal(cc, amt);
                cc.log(CombatEvent::Heal, &cc.player, cc.player.currentHealth - b);
            }
            if (m->id == "Donu") cc.achieve("DONUT");
        }
        if (cc.areMonstersBasicallyDead()) cc.clearPostCombatActions();
    }, ActionType::Damage));
}
void useFiendFire(Combat& c, Card& card, Monster* m) {
    DamageInfo in(&c.player, card.damage, card.damageTypeForTurn);
    c.addToBottom(lambdaAction([m, in](Combat& cc) {         // FiendFireAction: the exhausts end up first
        int count = (int)cc.hand.size();
        for (int i = 0; i < count; i++) cc.addToTop(damageAction(m, in, AE::Fire));
        for (int i = 0; i < count; i++) cc.addToTop(exhaustRandomCardAction());
    }));
}
void useHeadbutt(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::BluntHeavy); c.addToBottom(discardPileToTopOfDeckAction()); }
void useHeavyBlade(Combat& c, Card& card, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::VerticalImpact, 0));   // VerticalImpactEffect(hb.cX + w / 4, hb.cY - h / 4)
    dmg(c, card, m, AE::BluntHeavy);
}
void useHemokinesis(Combat& c, Card& card, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::Hemokinesis, 0.5f));   // HemokinesisEffect(player -> target), 0.5 s
    c.addToBottom(loseHpAction(&c.player, &c.player, card.magicNumber));
    dmg(c, card, m, AE::BluntHeavy);
}
void useImmolate(Combat& c, Card& card, Monster*) {
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::Fire));
    c.addToBottom(makeTempCardInDiscardAction(findCardDef("Burn"), 1));
}
void useIronWave(Combat& c, Card& card, Monster* m) {
    c.addToBottom(gainBlockAction(&c.player, &c.player, card.block));
    c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.1f));          // WaitAction(0.1F)
    if (m) c.addToBottom(vfxAction(m, Vfx::IronWave, 0.5f));     // IronWaveEffect(player -> hb.cX), 0.5 s
    dmg(c, card, m, AE::SlashVertical);
}
void usePerfectedStrike(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashDiagonal); }
void usePommelStrike(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashDiagonal); c.addToBottom(drawCardAction(c, card.magicNumber)); }
void usePummel(Combat& c, Card& card, Monster* m) {
    for (int i = 1; i < card.magicNumber; i++) {
        DamageInfo in = hit(c, card);
        c.addToBottom(lambdaAction([m, in](Combat& cc) mutable {   // PummelDamageAction (BLUNT_LIGHT, then WaitAction 0.1)
            if (!m || m->currentHealth <= 0) return;
            if (in.type != DamageType::Thorns && in.owner && in.owner->isDying) return;
            cc.log(CombatEvent::AttackFx, m, (int)AE::BluntLight, {}, &cc.player);
            m->damage(cc, in);
            if (cc.areMonstersBasicallyDead()) cc.clearPostCombatActions();
            cc.addToTop(vfxAction(nullptr, Vfx::Wait, 0.1f));
        }, ActionType::Damage));
    }
    dmg(c, card, m, AE::BluntHeavy);
}
void useRampage(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::SlashDiagonal);
    uint32_t id = card.uuid; int amt = card.magicNumber;
    c.addToBottom(lambdaAction([id, amt](Combat& cc) {       // ModifyDamageAction over GetAllInBattleInstances
        for (auto* g : {&cc.hand, &cc.drawPile, &cc.discardPile, &cc.exhaustPile, &cc.limbo})
            for (Card* k : *g) if (k->uuid == id) { k->baseDamage += amt; if (k->baseDamage < 0) k->baseDamage = 0; }
    }));
}
void useReaper(Combat& c, Card& card, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::Reaper, 0));       // ReaperEffect: LightningEffect on every living monster
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::None, true));
}
void useRecklessCharge(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::SlashHeavy);
    c.addToBottom(makeTempCardInDrawPileAction(findCardDef("Dazed"), 1, true));
}
void useSearingBlow(Combat& c, Card& card, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::SearingBlow, 0.2f, card.timesUpgraded));   // SearingBlowEffect, 0.2 s
    dmg(c, card, m, AE::BluntHeavy);
}
void useSeverSoul(Combat& c, Card& card, Monster* m) {
    c.addToBottom(lambdaAction([](Combat& cc) {              // ExhaustAllNonAttackAction
        for (Card* k : cc.hand) if (k->type != CardType::Attack) cc.addToTop(exhaustSpecificCardAction(k));
    }, ActionType::Exhaust));
    dmg(c, card, m, AE::Fire);
}
void useSwordBoomerang(Combat& c, Card& card, Monster*) {
    Card* k = &card;
    for (int i = 0; i < card.magicNumber; i++)
        c.addToBottom(lambdaAction([k](Combat& cc) {         // AttackDamageRandomEnemyAction(SLASH_HORIZONTAL)
            Monster* t = cc.randomMonster(cc.rng->cardRandomRng);
            if (!t) return;
            k->calculateCardDamage(cc, t);
            cc.addToTop(damageAction(t, DamageInfo(&cc.player, k->damage, k->damageTypeForTurn), AE::SlashHorizontal));
        }, ActionType::Damage));
}
void useThunderclap(Combat& c, Card& card, Monster*) {
    c.addToBottom(sfxAction("THUNDERCLAP", 0.05f));
    for (auto& mo : c.monsters)   // LightningEffect(drawX, drawY), 0.05 s each
        if (!mo->isDeadOrEscaped()) c.addToBottom(vfxAction(mo.get(), Vfx::Lightning, 0.05f));
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::None));
    for (auto& mo : c.monsters) {
        Monster* t = mo.get();
        c.addToBottom(applyPowerAction(c, t, &c.player, makeVulnerable(c, t, 1, false), 1));
    }
}
void useTwinStrike(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashHorizontal); dmg(c, card, m, AE::SlashVertical); }
void useUppercut(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::BluntHeavy); weak(c, m, card.magicNumber); vuln(c, m, card.magicNumber); }
void useWhirlwind(Combat& c, Card& card, Monster*) {
    std::vector<int> md = card.multiDamage; DamageType t = card.damageTypeForTurn;
    bool free = card.freeToPlayOnce; int onUse = card.energyOnUse;
    c.addToBottom(lambdaAction([md, t, free, onUse](Combat& cc) {   // WhirlwindAction
        int effect = onUse != -1 ? onUse : cc.energy;
        for (const RelicDef* r : cc.relics) if (std::strcmp(r->id, "Chemical X") == 0) effect += 2;
        if (effect <= 0) return;
        for (int i = 0; i < effect; i++) {
            if (i == 0) { cc.addToBottom(sfxAction("ATTACK_WHIRLWIND")); cc.addToBottom(vfxAction(&cc.player, Vfx::Whirlwind, 0)); }   // WhirlwindEffect
            cc.addToBottom(sfxAction("ATTACK_HEAVY"));
            cc.addToBottom(vfxAction(&cc.player, Vfx::Cleave, 0));
            cc.addToBottom(damageAllEnemiesAction(&cc.player, md, t, AE::None));
        }
        if (!free) cc.energy = 0;                            // energy.use(EnergyPanel.totalCount)
    }));
}
void useWildStrike(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::SlashHeavy);
    c.addToBottom(makeTempCardInDrawPileAction(findCardDef("Wound"), 1, true));
}

// ---- Skills and powers ----
void block(Combat& c, Card& k) { c.addToBottom(gainBlockAction(&c.player, &c.player, k.block)); }
void power(Combat& c, const char* pid, int n, int extra = 0) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower(pid, &c.player, n, extra), n)); }
void str(Combat& c, Creature* who, int n) { c.addToBottom(applyPowerAction(c, who, &c.player, makeStrength(who, n), n)); }
void draw(Combat& c, int n) { c.addToBottom(drawCardAction(c, n)); }

void useArmaments(Combat& c, Card& k, Monster*) { block(c, k); c.addToBottom(armamentsAction(k.upgraded)); }
void useBarricade(Combat& c, Card&, Monster*) { if (!c.player.hasPower("Barricade")) power(c, "Barricade", -1); }
void useBattleTrance(Combat& c, Card& k, Monster*) { draw(c, k.magicNumber); power(c, "No Draw", -1); }
void useBerserk(Combat& c, Card& k, Monster*) {
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeVulnerable(c, &c.player, k.magicNumber, false), k.magicNumber));
    power(c, "Berserk", 1);
}
void useBloodletting(Combat& c, Card& k, Monster*) { c.addToBottom(loseHpAction(&c.player, &c.player, 3)); c.addToBottom(gainEnergyAction(k.magicNumber)); }
void useBrutality(Combat& c, Card&, Monster*) { power(c, "Brutality", 1); }
void useBurningPact(Combat& c, Card& k, Monster*) { c.addToBottom(exhaustAction(1, false)); draw(c, k.magicNumber); }
void useCombust(Combat& c, Card& k, Monster*) { power(c, "Combust", k.magicNumber, 1); }
void useCorruption(Combat& c, Card&, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::VerticalAura, 0.33f, 1));   // VerticalAuraEffect(BLACK), extra = colour
    c.addToBottom(sfxAction("ATTACK_FIRE"));
    c.addToBottom(vfxAction(&c.player, Vfx::VerticalAura, 0.33f, 2));   // PURPLE
    c.addToBottom(vfxAction(&c.player, Vfx::VerticalAura, 0, 3));       // CYAN
    c.addToBottom(vfxAction(&c.player, Vfx::BorderLongMagenta, 0));
    if (!c.player.hasPower("Corruption")) power(c, "Corruption", -1);
}
void useDarkEmbrace(Combat& c, Card&, Monster*) { power(c, "Dark Embrace", 1); }
void useDemonForm(Combat& c, Card& k, Monster*) { power(c, "Demon Form", k.magicNumber); }
void useDisarm(Combat& c, Card& k, Monster* m) { if (m) str(c, m, -k.magicNumber); }
void useDoubleTap(Combat& c, Card& k, Monster*) { power(c, "Double Tap", k.magicNumber); }
void useDualWield(Combat& c, Card& k, Monster*) { c.addToBottom(dualWieldAction(k.magicNumber)); }
void useEntrench(Combat& c, Card&, Monster*) { c.addToBottom(doubleYourBlockAction(&c.player)); }
void useEvolve(Combat& c, Card& k, Monster*) { power(c, "Evolve", k.magicNumber); }
void useExhume(Combat& c, Card&, Monster*) { c.addToBottom(exhumeAction(false)); }
void useFeelNoPain(Combat& c, Card& k, Monster*) { power(c, "Feel No Pain", k.magicNumber); }
void useFireBreathing(Combat& c, Card& k, Monster*) { power(c, "Fire Breathing", k.magicNumber); }
void useFlameBarrier(Combat& c, Card& k, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::FlameBarrier, 0.5f));
    block(c, k);
    power(c, "Flame Barrier", k.magicNumber);
}
void useFlex(Combat& c, Card& k, Monster*) { str(c, &c.player, k.magicNumber); power(c, "Flex", k.magicNumber); }
void useGhostlyArmor(Combat& c, Card& k, Monster*) { block(c, k); }
void useHavoc(Combat& c, Card&, Monster*) { c.addToBottom(playTopCardAction(c.randomMonster(c.rng->cardRandomRng), true)); }
void useImpervious(Combat& c, Card& k, Monster*) { block(c, k); }
void useInfernalBlade(Combat& c, Card&, Monster*) {
    const CardPools& pools = sourceCardPools(characterDef(c.cls).color);
    std::vector<const CardDef*> list;   // returnTrulyRandomCardInCombat(ATTACK): the source pools, no HEALING cards
    for (auto* v : {&pools.common, &pools.uncommon, &pools.rare})
        for (const CardDef* d : *v) if (d->type == CardType::Attack && !(d->flags & CF_TAG_HEALING)) list.push_back(d);
    if (list.empty()) return;
    Card* k = c.makeCard(list[c.rng->cardRandomRng.random((int32_t)list.size() - 1)]);
    k->setCostForTurn(0);
    c.addToBottom(makeTempCopyInHandAction(*k));
}
void useInflame(Combat& c, Card& k, Monster*) { c.addToBottom(vfxAction(&c.player, Vfx::Inflame, 1.0f)); str(c, &c.player, k.magicNumber); }
void useIntimidate(Combat& c, Card& k, Monster*) {
    c.addToBottom(sfxAction("INTIMIDATE"));
    c.addToBottom(vfxAction(&c.player, Vfx::Intimidate, 1.0f));
    for (auto& mo : c.monsters) weak(c, mo.get(), k.magicNumber);
}
void useJuggernaut(Combat& c, Card& k, Monster*) { power(c, "Juggernaut", k.magicNumber); }
void useLimitBreak(Combat& c, Card&, Monster*) { c.addToBottom(limitBreakAction()); }
void useMetallicize(Combat& c, Card& k, Monster*) {
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeMetallicize(&c.player, k.magicNumber), k.magicNumber));
}
void useOffering(Combat& c, Card& k, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::Offering, 0.5f));
    c.addToBottom(loseHpAction(&c.player, &c.player, 6));
    c.addToBottom(gainEnergyAction(2));
    draw(c, k.magicNumber);
}
void usePowerThrough(Combat& c, Card& k, Monster*) { c.addToBottom(makeTempCardInHandAction(findCardDef("Wound"), 2)); block(c, k); }
void useRage(Combat& c, Card& k, Monster*) {
    c.addToBottom(sfxAction("RAGE"));
    c.addToBottom(vfxAction(&c.player, Vfx::ShockWaveOrange, 1.0f));
    power(c, "Rage", k.magicNumber);
}
void useRupture(Combat& c, Card& k, Monster*) { power(c, "Rupture", k.magicNumber); }
void useSecondWind(Combat& c, Card& k, Monster*) { c.addToBottom(blockPerNonAttackAction(k.block)); }
void useSeeingRed(Combat& c, Card&, Monster*) { c.addToBottom(gainEnergyAction(2)); }
void useSentinel(Combat& c, Card& k, Monster*) { block(c, k); }
void useShockwave(Combat& c, Card& k, Monster*) { for (auto& mo : c.monsters) { weak(c, mo.get(), k.magicNumber); vuln(c, mo.get(), k.magicNumber); } }
void useShrugItOff(Combat& c, Card& k, Monster*) { block(c, k); draw(c, 1); }
void useSpotWeakness(Combat& c, Card& k, Monster* m) { c.addToBottom(spotWeaknessAction(k.magicNumber, m)); }
void useTrueGrit(Combat& c, Card& k, Monster*) { block(c, k); c.addToBottom(exhaustAction(1, !k.upgraded)); }
void useWarcry(Combat& c, Card& k, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::ShockWaveRed, 0.5f));
    draw(c, k.magicNumber);
    c.addToBottom(putOnDeckAction(1));
}

// ---- Hooks ----
// Heavy Blade: Strength counts magicNumber times (applyPowers / calculateCardDamage multiply, then divide back)
void hbPre(Combat& c, Card& k) { if (Power* s = c.player.getPower("Strength")) s->amount *= k.magicNumber; }
void hbPost(Combat& c, Card& k) { if (Power* s = c.player.getPower("Strength")) s->amount /= k.magicNumber; }
// Perfected Strike: +magicNumber per STRIKE-tagged card in hand, draw and discard (this one included when held)
int psSaved = 0;
void psPre(Combat& c, Card& k) {
    int n = 0;
    for (auto* g : {&c.hand, &c.drawPile, &c.discardPile}) for (Card* x : *g) if (x->def->flags & CF_TAG_STRIKE) n++;
    psSaved = k.baseDamage; k.baseDamage += k.magicNumber * n;
}
void psPost(Combat&, Card& k) { k.baseDamage = psSaved; }
// Body Slam: its damage is the player's block
void bsPre(Combat& c, Card& k) { k.baseDamage = c.player.currentBlock; }
// Clash: only with nothing but attacks in hand
// Sentinel: energy when exhausted
void sentinelExhaust(Combat& c, Card& k) { c.addToTop(gainEnergyAction(k.upgraded ? 3 : 2)); }
bool clashCanUse(Combat& c, const Card&) { for (Card* x : c.hand) if (x->type != CardType::Attack) return false; return true; }
// Blood for Blood: a point cheaper each time the player loses HP
void bfbTookDamage(Combat&, Card& k) { k.updateCost(-1); }
}

// ---- status and curse cards autoplayed at the end of the turn (dontTriggerOnUseCard set by the trigger)
void useBurn(Combat& c, Card& k, Monster*) {      // Burn: magicNumber THORNS damage to the player (addToBot)
    if (k.dontTriggerOnUseCard) c.addToBottom(damageAction(&c.player, DamageInfo(&c.player, k.magicNumber, DamageType::Thorns), AE::Fire));
}
void useDecay(Combat& c, Card& k, Monster*) {     // Decay: 2 THORNS (addToTop)
    if (k.dontTriggerOnUseCard) c.addToTop(damageAction(&c.player, DamageInfo(&c.player, 2, DamageType::Thorns), AE::Fire));
}
void useRegret(Combat& c, Card& k, Monster*) {    // Regret: lose HP equal to the hand's size when it triggered
    if (k.dontTriggerOnUseCard) c.addToTop(loseHpAction(&c.player, &c.player, k.magicNumber));
}
void useDoubt(Combat& c, Card& k, Monster*) {     // Doubt: 1 Weak
    if (k.dontTriggerOnUseCard) c.addToTop(applyPowerAction(c, &c.player, &c.player, makeWeak(&c.player, 1, true), 1));
}
void useShame(Combat& c, Card& k, Monster*) {     // Shame: 1 Frail
    if (k.dontTriggerOnUseCard) c.addToTop(applyPowerAction(c, &c.player, &c.player, makeFrail(&c.player, 1, true), 1));
}

void registerRedCards() {
    static bool done = false;
    if (done) return;
    done = true;
    static const struct { const char* id; CardUseFn fn; } uses[] = {
        {"Strike_R", useStrike}, {"Defend_R", useDefend}, {"Bash", useBash},
        {"Anger", useAnger}, {"Blood for Blood", useBloodForBlood}, {"Bludgeon", useBludgeon}, {"Body Slam", useBodySlam},
        {"Carnage", useCarnage}, {"Clash", useClash}, {"Cleave", useCleave}, {"Clothesline", useClothesline},
        {"Dropkick", useDropkick}, {"Feed", useFeed}, {"Fiend Fire", useFiendFire}, {"Headbutt", useHeadbutt},
        {"Heavy Blade", useHeavyBlade}, {"Hemokinesis", useHemokinesis}, {"Immolate", useImmolate}, {"Iron Wave", useIronWave},
        {"Perfected Strike", usePerfectedStrike}, {"Pommel Strike", usePommelStrike}, {"Pummel", usePummel},
        {"Rampage", useRampage}, {"Reaper", useReaper}, {"Reckless Charge", useRecklessCharge}, {"Searing Blow", useSearingBlow},
        {"Sever Soul", useSeverSoul}, {"Sword Boomerang", useSwordBoomerang}, {"Thunderclap", useThunderclap},
        {"Twin Strike", useTwinStrike}, {"Uppercut", useUppercut}, {"Whirlwind", useWhirlwind}, {"Wild Strike", useWildStrike},
        {"Armaments", useArmaments}, {"Barricade", useBarricade}, {"Battle Trance", useBattleTrance}, {"Berserk", useBerserk},
        {"Bloodletting", useBloodletting}, {"Brutality", useBrutality}, {"Burning Pact", useBurningPact}, {"Combust", useCombust},
        {"Corruption", useCorruption}, {"Dark Embrace", useDarkEmbrace}, {"Demon Form", useDemonForm}, {"Disarm", useDisarm},
        {"Double Tap", useDoubleTap}, {"Dual Wield", useDualWield}, {"Entrench", useEntrench}, {"Evolve", useEvolve},
        {"Exhume", useExhume}, {"Feel No Pain", useFeelNoPain}, {"Fire Breathing", useFireBreathing}, {"Flame Barrier", useFlameBarrier},
        {"Flex", useFlex}, {"Ghostly Armor", useGhostlyArmor}, {"Havoc", useHavoc}, {"Impervious", useImpervious},
        {"Infernal Blade", useInfernalBlade}, {"Inflame", useInflame}, {"Intimidate", useIntimidate}, {"Juggernaut", useJuggernaut},
        {"Limit Break", useLimitBreak}, {"Metallicize", useMetallicize}, {"Offering", useOffering}, {"Power Through", usePowerThrough},
        {"Rage", useRage}, {"Rupture", useRupture}, {"Second Wind", useSecondWind}, {"Seeing Red", useSeeingRed},
        {"Sentinel", useSentinel}, {"Shockwave", useShockwave}, {"Shrug It Off", useShrugItOff}, {"Spot Weakness", useSpotWeakness},
        {"True Grit", useTrueGrit}, {"Warcry", useWarcry},
        {"Burn", useBurn}, {"Decay", useDecay}, {"Regret", useRegret}, {"Doubt", useDoubt}, {"Shame", useShame},
    };
    for (auto& u : uses) {
        if (!findCardDef(u.id)) continue;   // a misspelt id would silently do nothing: the host test checks every one
        registerCardUse(u.id, u.fn);
    }
    CardHooks dk; dk.goldGlow = dropkickGlow; registerCardHooks("Dropkick", dk);
    CardHooks hb; hb.preCalc = hbPre; hb.postCalc = hbPost; registerCardHooks("Heavy Blade", hb);
    CardHooks ps; ps.preCalc = psPre; ps.postCalc = psPost; registerCardHooks("Perfected Strike", ps);
    CardHooks bs; bs.preCalc = bsPre; registerCardHooks("Body Slam", bs);
    CardHooks cl; cl.canUse = clashCanUse; registerCardHooks("Clash", cl);
    CardHooks bb; bb.tookDamage = bfbTookDamage; registerCardHooks("Blood for Blood", bb);
    CardHooks se; se.triggerOnExhaust = sentinelExhaust; registerCardHooks("Sentinel", se);
    CardHooks nc; nc.triggerOnExhaust = [](Combat& c, Card&) {           // Necronomicurse: a new copy into the hand
        int s = c.relicSlot("Necronomicon"); if (s >= 0) c.log(CombatEvent::RelicFlash, &c.player, s);
        c.addToBottom(makeTempCardInHandAction(findCardDef("Necronomicurse"), 1));
    };
    registerCardHooks("Necronomicurse", nc);
}

} // namespace sts
