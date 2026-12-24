// AbstractDungeon's event pick, draw for draw (see events.h).
#include "core/events.h"
#include <algorithm>
#include <cstring>
#include "core/relic.h"

namespace sts {

void initExordiumEventLists(EventLists& l, bool noteForYourself) {
    l.events = {"Big Fish", "The Cleric", "Dead Adventurer", "Golden Idol", "Golden Wing", "World of Goop", "Liars Game",
                "Living Wall", "Mushrooms", "Scrap Ooze", "Shining Light"};
    l.shrines = {"Match and Keep!", "Golden Shrine", "Transmorgrifier", "Purifier", "Upgrade Shrine", "Wheel of Change"};
    l.special = {"Accursed Blacksmith", "Bonfire Elementals", "Designer", "Duplicator", "FaceTrader", "Fountain of Cleansing",
                 "Knowing Skull", "Lab", "N'loth"};
    if (noteForYourself) l.special.push_back("NoteForYourself");
    for (const char* e : {"SecretPortal", "The Joust", "WeMeetAgain", "The Woman in Blue"}) l.special.push_back(e);
}

void initCityEventLists(EventLists& l) {
    l.events = {"Addict", "Back to Basics", "Beggar", "Colosseum", "Cursed Tome", "Drug Dealer", "Forgotten Altar", "Ghosts",
                "Masked Bandits", "Nest", "The Library", "The Mausoleum", "Vampires"};
    l.shrines = {"Match and Keep!", "Wheel of Change", "Golden Shrine", "Transmorgrifier", "Purifier", "Upgrade Shrine"};
}

void initBeyondEventLists(EventLists& l) {
    l.events = {"Falling", "MindBloom", "The Moai Head", "Mysterious Sphere", "SensoryStone", "Tomb of Lord Red Mask", "Winding Halls"};
    l.shrines = {"Match and Keep!", "Wheel of Change", "Golden Shrine", "Transmorgrifier", "Purifier", "Upgrade Shrine"};
}

static void removeKey(std::vector<std::string>& v, const std::string& k) {   // ArrayList.remove(Object): the first
    auto it = std::find(v.begin(), v.end(), k);
    if (it != v.end()) v.erase(it);
}

std::string generateEvent(EventLists& l, StsRandom& rng, const EventPickContext& c) {
    if (rng.randomF(1.0f) < 0.25f) {                   // shrineChance
        if (!l.shrines.empty() || !l.special.empty()) return getShrine(l, rng, c);
        if (!l.events.empty()) return getEvent(l, rng, c);
        return "";
    }
    std::string e = getEvent(l, rng, c);
    return e.empty() ? getShrine(l, rng, c) : e;
}

std::string getShrine(EventLists& l, StsRandom& rng, const EventPickContext& c) {
    const std::string id = c.dungeon;
    const bool city = id == "TheCity", beyond = id == "TheBeyond";
    std::vector<std::string> tmp = l.shrines;
    for (const std::string& e : l.special) {
        bool ok = true;
        if (e == "Fountain of Cleansing") ok = c.cursed;
        else if (e == "Designer") ok = (city || beyond) && c.gold >= 75;
        else if (e == "Duplicator") ok = city || beyond;
        else if (e == "FaceTrader") ok = city || id == "Exordium";
        else if (e == "Knowing Skull") ok = city && c.hp > 12;
        else if (e == "N'loth") ok = city && c.relicCount >= 2;
        else if (e == "The Joust") ok = city && c.gold >= 50;
        else if (e == "The Woman in Blue") ok = c.gold >= 50;
        else if (e == "SecretPortal") ok = c.playtime >= 800.0f && beyond;
        if (ok) tmp.push_back(e);
    }
    if (tmp.empty()) return "";                         // (the original would throw)
    std::string key = tmp[rng.random((int32_t)tmp.size() - 1)];
    removeKey(l.shrines, key);
    removeKey(l.special, key);
    return key;
}

std::string getEvent(EventLists& l, StsRandom& rng, const EventPickContext& c) {
    std::vector<std::string> tmp;
    for (const std::string& e : l.events) {
        bool ok = true;
        if (e == "Dead Adventurer" || e == "Mushrooms") ok = c.floorNum > 6;
        else if (e == "The Moai Head") { volatile float f = (float)c.hp / c.maxHp; ok = c.hasGoldenIdol || !(f > 0.5f); }
        else if (e == "The Cleric") ok = c.gold >= 35;
        else if (e == "Beggar") ok = c.gold >= 75;
        else if (e == "Colosseum") ok = c.pastHalfMap;
        if (ok) tmp.push_back(e);
    }
    if (tmp.empty()) return getShrine(l, rng, c);
    std::string key = tmp[rng.random((int32_t)tmp.size() - 1)];
    removeKey(l.events, key);
    return key;
}

const CardDef* randomCurse(StsRandom& rng, const char* prohibitedId) {
    // CardLibrary.addCurseCards' put order into `curses` (a HashMap<String, AbstractCard>)
    static const std::vector<const char*> keys = {"AscendersBane", "CurseOfTheBell", "Clumsy", "Decay", "Doubt", "Injury",
                                                  "Necronomicurse", "Normality", "Pain", "Parasite", "Pride", "Regret", "Shame", "Writhe"};
    static std::vector<int> order;
    if (order.empty()) javaHashMapOrder(keys, order);
    std::vector<const char*> tmp;
    for (int i : order) {
        const char* k = keys[i];
        if ((prohibitedId && !std::strcmp(k, prohibitedId)) || !std::strcmp(k, "Necronomicurse") || !std::strcmp(k, "AscendersBane") ||
            !std::strcmp(k, "CurseOfTheBell") || !std::strcmp(k, "Pride")) continue;
        tmp.push_back(k);
    }
    return findCardDef(tmp[rng.random(0, (int32_t)tmp.size() - 1)]);
}

const CardDef* transformCardDef(const CardDef* c, const CardPools& pools, StsRandom& rng) {
    std::vector<const CardDef*> list;
    if (c->color == CardColor::Curse) return randomCurse(rng, c->id);
    if (c->color == CardColor::Colorless) {            // returnTrulyRandomColorlessCardFromAvailable
        for (int i = 0; i < kCardLibraryOrderCount; i++) {
            const CardDef& d = kCardDefs[kCardLibraryOrder[i]];
            if (d.color == CardColor::Colorless && d.rarity != CardRarity::Basic && d.rarity != CardRarity::Special &&
                d.type != CardType::Status && std::strcmp(d.id, c->id)) list.push_back(&d);
        }
    } else {                                           // returnTrulyRandomCardFromAvailable
        for (auto* v : {&pools.common, &pools.uncommon, &pools.rare})
            for (const CardDef* d : *v) if (std::strcmp(d->id, c->id)) list.push_back(d);
    }
    if (list.empty()) return c;
    return list[rng.random((int32_t)list.size() - 1)];
}

} // namespace sts
