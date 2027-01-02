// Static card data. The table itself (src/content/cards.gen.cpp) is generated from the user's game by
// tools/gen_cards.py and is not committed. Runtime card instances and effects live elsewhere (later slices).
#pragma once
#include <cstdint>

namespace sts {

enum class CardType : uint8_t { Attack, Skill, Power, Status, Curse };
enum class CardColor : uint8_t { Red, Green, Blue, Purple, Colorless, Curse };
enum class CardRarity : uint8_t { Basic, Special, Common, Uncommon, Rare, Curse };
enum class CardTarget : uint8_t { Enemy, AllEnemy, Self, None, SelfAndEnemy, All };

enum CardFlag : uint16_t {
    CF_EXHAUST = 1 << 0, CF_ETHEREAL = 1 << 1, CF_RETAIN = 1 << 2, CF_INNATE = 1 << 3, CF_RETURN_TO_HAND = 1 << 4,
    CF_SHUFFLE_BACK = 1 << 5, CF_MULTI_DAMAGE = 1 << 6, CF_PURGE_ON_USE = 1 << 7,
    CF_TAG_STRIKE = 1 << 8, CF_TAG_STARTER_STRIKE = 1 << 9, CF_TAG_STARTER_DEFEND = 1 << 10, CF_TAG_HEALING = 1 << 11,
    CF_HAND_WRITTEN = 1 << 15,       // the generator could not describe this card completely: finish it by hand
};

enum class UpgradeKind : uint8_t {
    Damage,          // upgradeDamage(arg)
    Block,           // upgradeBlock(arg)
    Magic,           // upgradeMagicNumber(arg)
    BaseCost,        // upgradeBaseCost(arg): sets the base cost to arg
    Description,     // rawDescription = UPGRADE_DESCRIPTION
    SetFlag,         // flag arg on
    ClearFlag,       // flag arg off
    SetTarget,       // target = arg
};
struct UpgradeOp { UpgradeKind kind; int16_t arg; };

struct CardDef {
    const char* id;                  // e.g. "Bash", "Strike_R": the key into localization/<lang>/cards.json
    const char* art;                 // portrait region name, e.g. "red/attack/bash"
    CardType type; CardColor color; CardRarity rarity; CardTarget target;
    int8_t cost;                     // -1 = X, -2 = unplayable
    int16_t baseDamage, baseBlock, baseMagic;   // -1 = unused, like the original
    uint16_t flags;                  // CardFlag bits
    uint16_t upFirst; uint8_t upCount;          // slice of kUpgradeOps
};

// The generated tables; converted mods put longer ones in their place as the game starts (src/modding)
extern const CardDef* kCardDefs;
extern int kCardDefCount;
extern const UpgradeOp* kUpgradeOps;
extern const int kUpgradeOpCount;

const CardDef* findCardDef(const char* id);      // linear search; fine for tests and loading
// CardLibrary.cards' iteration order (a Java HashMap), indices into kCardDefs; the reward pools are built in it.
extern const int16_t* kCardLibraryOrder;
extern int kCardLibraryOrderCount;

} // namespace sts
