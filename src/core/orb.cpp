// The Defect's orbs: AbstractPlayer's orb methods, orbs/* (Lightning, Frost, Dark, Plasma, EmptyOrbSlot) and
// actions/defect's orb actions. The rules only; the UI draws the orbs from Combat::orbs and the Orb* events.
#include "core/combat.h"
#include <algorithm>
#include <cstring>

namespace sts {

namespace {
// VFXAction / an action's own duration: the UI waits this long (display only)
void logWait(Combat& c, float sec) { c.log(CombatEvent::Vfx, nullptr, packVfx(Vfx::Wait, sec)); }
int slotOf(const Combat& c, uint32_t uid) {
    for (int i = 0; i < (int)c.orbs.size(); i++) if (c.orbs[i].uid == uid) return i;
    return -1;
}
// VFXAction(new OrbFlareEffect(orb, color), dur): the flash on the orb, wherever it is when the action runs
ActionPtr orbFlareAction(uint32_t uid, float dur) {
    return lambdaAction([uid, dur](Combat& c) {
        int s = slotOf(c, uid);
        if (s >= 0) c.log(CombatEvent::OrbFlare, &c.player, s, orbId(c.orbs[s].type));
        logWait(c, dur);
    }, ActionType::Wait);
}
float speedTime(const Combat& c, float t) { return c.orbs.empty() ? 0.1f : t / (float)c.orbs.size(); }

// LightningOrbEvokeAction / LightningOrbPassiveAction: a random monster (or all, with Electro), THORNS damage
ActionPtr lightningAction(int amount, uint32_t flareUid, bool hitAll) {
    return lambdaAction([amount, flareUid, hitAll](Combat& c) {
        const float st = speedTime(c, 0.2f);
        if (!hitAll) {
            Monster* m = c.randomMonster(c.rng->cardRandomRng);
            if (!m) return;
            DamageInfo info(&c.player, amount, DamageType::Thorns);
            info.output = c.applyLockOn(m, info.base);
            c.addToTop(damageAction(m, info, AttackEffect::None));
            c.addToTop(vfxAction(m, Vfx::Lightning, st));
            c.addToTop(sfxAction("ORB_LIGHTNING_EVOKE"));
            if (flareUid) c.addToTop(orbFlareAction(flareUid, st));
        } else {
            std::vector<int> dmg;                 // DamageInfo.createDamageMatrix(base, true, true): Lock-On per monster
            for (auto& m : c.monsters) dmg.push_back(m->hasPower("Lockon") ? (int)(amount * 1.5f) : amount);
            c.addToTop(damageAllEnemiesAction(&c.player, dmg, DamageType::Thorns, AttackEffect::None));
            for (auto& m : c.monsters) if (!m->isDeadOrEscaped() && !m->halfDead) c.addToTop(vfxAction(m.get(), Vfx::Lightning, st));
            c.addToTop(sfxAction("ORB_LIGHTNING_EVOKE"));
            if (flareUid) c.addToTop(orbFlareAction(flareUid, st));
        }
    }, ActionType::Damage);
}

struct FocusPower : Power {
    FocusPower(Creature* o, int a) { id = "Focus"; owner = o; amount = a; canGoNegative = true; }
    void stackPower(Combat& c, int n) override {
        amount += n;
        if (amount == 0) c.addToTop(removeSpecificPowerAction(owner, owner, "Focus"));
        if (amount >= 25) c.achieve("FOCUSED");
        amount = std::max(-999, std::min(999, amount));
    }
    void reducePower(Combat& c, int n) override { stackPower(c, -n); }
};
}

std::unique_ptr<Power> makeFocus(Creature* o, int a) { return std::make_unique<FocusPower>(o, a); }

const char* orbId(OrbType t) {
    switch (t) {
        case OrbType::Lightning: return "Lightning";
        case OrbType::Frost: return "Frost";
        case OrbType::Dark: return "Dark";
        case OrbType::Plasma: return "Plasma";
        default: return "Empty";
    }
}

Orb makeOrb(OrbType t) {
    Orb o; o.type = t;
    switch (t) {
        case OrbType::Lightning: o.baseEvoke = 8; o.basePassive = 3; break;
        case OrbType::Frost: o.baseEvoke = 5; o.basePassive = 2; break;
        case OrbType::Dark: o.baseEvoke = 6; o.basePassive = 6; break;
        case OrbType::Plasma: o.baseEvoke = 2; o.basePassive = 1; break;
        default: break;
    }
    o.evoke = o.baseEvoke; o.passive = o.basePassive;
    return o;
}

// AbstractOrb.applyFocus: passive += Focus (not Plasma), never under 0. Dark's override is the same rule without the
// Plasma test, and it leaves the evoke amount alone, as every kind does (it grows on Dark's end of turn).
void Combat::orbApplyFocus(Orb& o) const {
    if (o.type == OrbType::Empty) return;
    Power* f = player.getPower("Focus");
    if (f && o.type != OrbType::Plasma) o.passive = std::max(0, o.basePassive + f->amount);
    else o.passive = o.basePassive;
}

int Combat::applyLockOn(const Creature* target, int dmg) const {
    return target && target->hasPower("Lockon") ? (int)(dmg * 1.5f) : dmg;
}

bool Combat::hasEmptyOrb() const {
    for (const Orb& o : orbs) if (o.type == OrbType::Empty) return true;
    return false;
}
int Combat::filledOrbCount() const {
    int n = 0; for (const Orb& o : orbs) if (o.type != OrbType::Empty) n++;
    return n;
}

void Combat::channelOrb(Orb o) {
    if (maxOrbs <= 0) { log(CombatEvent::Thought, &player, 104); return; }   // ThoughtBubble MSG[4]
    if (hasRelic("Dark Core") && o.type != OrbType::Dark) o = makeOrb(OrbType::Dark);
    int index = -1;
    for (int i = 0; i < (int)orbs.size(); i++) if (orbs[i].type == OrbType::Empty) { index = i; break; }
    if (index != -1) {
        if (!o.uid) o.uid = nextOrbUid++;
        orbs[index] = o;
        log(CombatEvent::OrbChannel, &player, index, orbId(o.type));   // playChannelSFX
        for (size_t i = 0; i < player.powers.size(); i++) player.powers[i]->onChannel(*this, o.type);
        orbsChanneledThisCombat.push_back(o.type);
        orbsChanneledThisTurn.push_back(o.type);
        int plasma = 0; for (OrbType t : orbsChanneledThisTurn) plasma += t == OrbType::Plasma;
        if (plasma == 9) achieve("NEON");
        orbApplyFocus(orbs[index]);
    } else {                                   // full: Animate, Evoke, then this channel again
        addToTop(channelOrbAction(o, true));
        addToTop(evokeOrbAction(1));
        addToTop(animateOrbAction(1));
    }
}

void Combat::evokeOrb() {
    if (orbs.empty() || orbs[0].type == OrbType::Empty) return;
    Orb gone = orbs[0];
    orbOnEvoke(gone);
    log(CombatEvent::OrbEvoke, &player, 0, orbId(gone.type), nullptr, 1);
    orbs.erase(orbs.begin());
    orbs.push_back(Orb{});
}
void Combat::evokeNewestOrb() {
    if (!orbs.empty() && orbs.back().type != OrbType::Empty) {
        orbOnEvoke(orbs.back());
        log(CombatEvent::OrbEvoke, &player, (int)orbs.size() - 1, orbId(orbs.back().type), nullptr, 0);
    }
}
void Combat::evokeWithoutLosingOrb() {
    if (!orbs.empty() && orbs[0].type != OrbType::Empty) {
        orbOnEvoke(orbs[0]);
        log(CombatEvent::OrbEvoke, &player, 0, orbId(orbs[0].type), nullptr, 0);
    }
}
void Combat::removeNextOrb() {
    if (orbs.empty() || orbs[0].type == OrbType::Empty) return;
    log(CombatEvent::OrbEvoke, &player, 0, orbId(orbs[0].type), nullptr, 1);
    orbs.erase(orbs.begin());
    orbs.push_back(Orb{});
}

void Combat::increaseMaxOrbSlots(int amount, bool playSfx) {
    if (maxOrbs == 10) { log(CombatEvent::Thought, &player, 103); return; }   // ThoughtBubble MSG[3]
    maxOrbs += amount;
    for (int i = 0; i < amount; i++) orbs.push_back(Orb{});
    log(CombatEvent::OrbSlots, &player, maxOrbs, {}, nullptr, playSfx ? 1 : 0);
}
void Combat::decreaseMaxOrbSlots(int amount) {
    if (maxOrbs <= 0) return;
    maxOrbs = std::max(0, maxOrbs - amount);
    if (!orbs.empty()) orbs.pop_back();
    log(CombatEvent::OrbSlots, &player, maxOrbs);
}

void Combat::applyStartOfTurnOrbs() {
    if (orbs.empty()) return;
    for (size_t i = 0; i < orbs.size(); i++) orbOnStartOfTurn(orbs[i]);
    if (hasRelic("Cables") && orbs[0].type != OrbType::Empty) orbOnStartOfTurn(orbs[0]);
}

void Combat::orbOnEvoke(const Orb& o) {
    switch (o.type) {
        case OrbType::Lightning:                  // LightningOrbEvokeAction on top
            addToTop(lightningAction(o.evoke, 0, player.hasPower("Electro")));
            break;
        case OrbType::Frost: addToTop(gainBlockAction(&player, &player, o.evoke)); break;
        case OrbType::Dark: {                     // DarkOrbEvokeAction: the weakest monster, picked now; FIRE
            Monster* weakest = nullptr;
            for (auto& m : monsters) if (!m->isDeadOrEscaped() && (!weakest || m->currentHealth < weakest->currentHealth)) weakest = m.get();
            const int amount = o.evoke;
            addToTop(lambdaAction([weakest, amount](Combat& c) {
                if (!weakest) return;
                DamageInfo info(&c.player, amount, DamageType::Thorns);
                info.output = c.applyLockOn(weakest, info.base);
                c.addToTop(vfxAction(nullptr, Vfx::Wait, 0.1f));   // its WaitAction(0.1F) after the hit
                c.addToTop(damageAction(weakest, info, AttackEffect::Fire));
                c.addToTop(vfxAction(nullptr, Vfx::Wait, 0.1f));   // the action's own 0.1 s before the hit
            }, ActionType::Damage));
            break;
        }
        case OrbType::Plasma: addToTop(gainEnergyAction(o.evoke)); break;
        default: break;
    }
}

void Combat::orbOnEndOfTurn(Orb& o) {
    switch (o.type) {
        case OrbType::Lightning:
            if (player.hasPower("Electro")) {
                addToBottom(orbFlareAction(o.uid, speedTime(*this, 0.2f)));
                addToBottom(lightningAction(o.passive, 0, true));
            } else {
                addToBottom(lightningAction(o.passive, o.uid, false));
            }
            break;
        case OrbType::Frost:
            addToBottom(orbFlareAction(o.uid, speedTime(*this, 0.6f)));
            addToBottom(gainBlockAction(&player, &player, o.passive));
            break;
        case OrbType::Dark:
            addToBottom(orbFlareAction(o.uid, speedTime(*this, 0.6f)));
            o.evoke += o.passive;
            orbApplyFocus(o);
            break;
        default: break;
    }
}

void Combat::orbOnStartOfTurn(const Orb& o) {
    if (o.type == OrbType::Plasma) {
        addToBottom(orbFlareAction(o.uid, 0.1f));
        addToBottom(gainEnergyAction(o.passive));
    }
}

ActionPtr channelOrbAction(Orb o, bool autoEvoke) {
    return lambdaAction([o, autoEvoke](Combat& c) {           // ChannelAction: ACTION_DUR_FAST, the channel on its first frame
        if (autoEvoke || c.hasEmptyOrb()) c.channelOrb(o);
        logWait(c, 0.25f);
    });
}
ActionPtr channelAction(OrbType t, bool autoEvoke) { return channelOrbAction(makeOrb(t), autoEvoke); }
ActionPtr evokeOrbAction(int amount) {
    return lambdaAction([amount](Combat& c) { for (int i = 0; i < amount; i++) c.evokeOrb(); });
}
ActionPtr evokeWithoutRemovingOrbAction(int amount) {
    return lambdaAction([amount](Combat& c) { for (int i = 0; i < amount; i++) c.evokeWithoutLosingOrb(); });
}
ActionPtr animateOrbAction(int amount) {
    return lambdaAction([amount](Combat& c) {
        if (c.maxOrbs <= 0) return;
        for (int i = 0; i < amount && i < (int)c.orbs.size(); i++)
            if (c.orbs[i].type != OrbType::Empty) c.log(CombatEvent::OrbAnimate, &c.player, i, orbId(c.orbs[i].type));
    });
}
ActionPtr triggerEndOfTurnOrbsAction() {
    return lambdaAction([](Combat& c) {
        if (c.orbs.empty()) return;
        for (size_t i = 0; i < c.orbs.size(); i++) c.orbOnEndOfTurn(c.orbs[i]);
        if (c.hasRelic("Cables") && c.orbs[0].type != OrbType::Empty) c.orbOnEndOfTurn(c.orbs[0]);
    });
}
ActionPtr increaseMaxOrbAction(int amount) {
    return lambdaAction([amount](Combat& c) { for (int i = 0; i < amount; i++) c.increaseMaxOrbSlots(1, true); logWait(c, 0.25f); }, ActionType::Block);
}
ActionPtr decreaseMaxOrbAction(int amount) {
    return lambdaAction([amount](Combat& c) { for (int i = 0; i < amount; i++) c.decreaseMaxOrbSlots(1); logWait(c, 0.25f); });
}

} // namespace sts
