// The four characters: AbstractPlayer's per-class answers (Ironclad, TheSilent, Defect, Watcher) as one table, so
// a run, a fight and the screens ask the table instead of naming the Ironclad. All four are
// playable
// (docs/characters-plan.md).
// No 3DS or rendering headers: src/core builds on the PC for tests.
#pragma once
#include <cstdint>
#include "core/card.h"
#include "core/combat.h"
#include "core/relic.h"

namespace sts {

enum class PlayerClass : uint8_t { Ironclad, Silent, Defect, Watcher };
constexpr int kClassCount = 4;

struct CharacterDef {
    PlayerClass cls;
    const char* id;                  // PlayerClass.name(): the prefs and save prefix ("IRONCLAD.autosave")
    const char* stringsKey;          // localization characters.json ("Ironclad", "Silent", "Defect", "Watcher")
    CardColor color; RelicColor relicColor;
    int maxHp, gold, orbSlots;       // getLoadout's CharSelectInfo (A0)
    const char* deck[12];            // getStartingDeck, nullptr-ended
    const char* relic;               // getStartingRelics
    const char* potions[3];          // PotionHelper.getPotions(class): its own three, before the shared ones
    const char* skeleton;            // images/characters/<skeleton>/idle
    const char* startCardForEvent;   // getStartCardForEvent (the Gremlin Match Game's deck)
    uint32_t cardTrail, slashColor;  // getCardTrailColor, getSlashAttackColor (0xRRGGBB)
    int heartText, vampireText;      // SpireHeart.DESCRIPTIONS / Vampires.DESCRIPTIONS index
    AttackEffect heartEffects[6];    // getSpireHeartSlashEffect
    const char* heartSound;          // getCustomModeCharacterButtonSoundKey (the Heart's blows and the select)
    bool playable;                   // ported: its cards, relics and art are in
};

const CharacterDef& characterDef(PlayerClass c);
const CharacterDef* findCharacter(const char* id);   // by id ("IRONCLAD"); nullptr if none

} // namespace sts
