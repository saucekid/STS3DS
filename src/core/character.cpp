// The original's characters/*.java getters, one row each.
#include "core/character.h"
#include <cstring>

namespace sts {

namespace {
using AE = AttackEffect;
const CharacterDef kChars[kClassCount] = {
    {PlayerClass::Ironclad, "IRONCLAD", "Ironclad", CardColor::Red, RelicColor::Red, 80, 99, 0,
     {"Strike_R", "Strike_R", "Strike_R", "Strike_R", "Strike_R", "Defend_R", "Defend_R", "Defend_R", "Defend_R", "Bash"},
     "Burning Blood", {"BloodPotion", "ElixirPotion", "HeartOfIron"}, "ironclad", "Bash",
     0xFF661A, 0xFF0000, 8, 0,   // (1, 0.4, 0.1); RED
     {AE::SlashHeavy, AE::Fire, AE::BluntHeavy, AE::SlashHeavy, AE::Fire, AE::BluntHeavy}, "ATTACK_HEAVY", true},
    {PlayerClass::Silent, "THE_SILENT", "Silent", CardColor::Green, RelicColor::Green, 70, 99, 0,
     {"Strike_G", "Strike_G", "Strike_G", "Strike_G", "Strike_G", "Defend_G", "Defend_G", "Defend_G", "Defend_G", "Defend_G",
      "Survivor", "Neutralize"},
     "Ring of the Snake", {"Poison Potion", "CunningPotion", "GhostInAJar"}, "theSilent", "Neutralize",
     0x7FFF00, 0x00FF00, 9, 1,   // CHARTREUSE; GREEN
     {AE::SlashHeavy, AE::Poison, AE::SlashDiagonal, AE::SlashHeavy, AE::Poison, AE::SlashDiagonal}, "ATTACK_DAGGER_2", true},
    {PlayerClass::Defect, "DEFECT", "Defect", CardColor::Blue, RelicColor::Blue, 75, 99, 3,
     {"Strike_B", "Strike_B", "Strike_B", "Strike_B", "Defend_B", "Defend_B", "Defend_B", "Defend_B", "Zap", "Dualcast"},
     "Cracked Core", {"FocusPotion", "PotionOfCapacity", "EssenceOfDarkness"}, "defect", "Zap",
     0x87CEEB, 0x87CEEB, 10, 5,  // SKY; SKY
     {AE::SlashHeavy, AE::Fire, AE::SlashDiagonal, AE::SlashHeavy, AE::Fire, AE::SlashDiagonal}, "ATTACK_MAGIC_BEAM_SHORT", true},
    {PlayerClass::Watcher, "WATCHER", "Watcher", CardColor::Purple, RelicColor::Purple, 72, 99, 0,
     {"Strike_P", "Strike_P", "Strike_P", "Strike_P", "Defend_P", "Defend_P", "Defend_P", "Defend_P", "Eruption", "Vigilance"},
     "PureWater", {"BottledMiracle", "StancePotion", "Ambrosia"}, "watcher", "Eruption",
     0xA020F0, 0xFF00FF, 15, 1,  // PURPLE; MAGENTA
     {AE::BluntLight, AE::BluntHeavy, AE::BluntLight, AE::BluntHeavy, AE::BluntHeavy, AE::BluntLight}, "SELECT_WATCHER", true},
};
}

const CharacterDef& characterDef(PlayerClass c) { return kChars[(int)c < kClassCount ? (int)c : 0]; }
const CharacterDef* findCharacter(const char* id) {
    for (const CharacterDef& d : kChars) if (id && !std::strcmp(d.id, id)) return &d;
    return nullptr;
}

} // namespace sts
