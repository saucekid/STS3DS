// What a `?` room's event is, picked as the original picks it (AbstractDungeon.generateEvent / getEvent / getShrine):
//  - the act's lists, kept in run state: eventList (Exordium.initializeEventList), shrineList (initializeShrineList)
//    and specialOneTimeEventList (AbstractDungeon.initializeSpecialOneTimeEventList, once a run);
//  - generateEvent(rng): rng.random(1.0F) < 0.25 picks a shrine (the shrine list plus the one-time events whose
//    conditions hold), else an event (the act's list with its conditions); each falls back to the other; the pick
//    leaves its list.
// EventRoom.onPlayerEntry draws from a copy of eventRng (new Random(seed, eventRng.counter)) and throws it away, so
// the pick never advances eventRng: pass a copy.
// No 3DS or rendering headers: src/core builds on the PC for tests.
#pragma once
#include <string>
#include <vector>
#include "core/jrandom.h"
#include "core/card.h"
#include "core/rewards.h"

namespace sts {

struct EventLists { std::vector<std::string> events, shrines, special; };

// Exordium's lists. noteForYourself: isNoteForYourselfAvailable (no daily run, ascension 0 or below the unlocked
// level and under 15).
void initExordiumEventLists(EventLists& l, bool noteForYourself = true);
// The City's event and shrine lists (TheCity.initializeEventList / initializeShrineList); the one-time list is the
// run's and is kept.
void initCityEventLists(EventLists& l);
void initBeyondEventLists(EventLists& l);   // TheBeyond.initializeEventList / initializeShrineList

struct EventPickContext {
    const char* dungeon = "Exordium";    // AbstractDungeon.id: "Exordium", "TheCity", "TheBeyond"
    int floorNum = 1, gold = 99, hp = 80, maxHp = 80, relicCount = 1;
    bool cursed = false;                 // AbstractPlayer.isCursed: a curse other than Necronomicurse, the Bell, Ascender's Bane
    bool hasGoldenIdol = false;
    bool pastHalfMap = false;            // Colosseum: currMapNode.y > map.size() / 2
    float playtime = 0;                  // SecretPortal: CardCrawlGame.playtime >= 800
};

// Returns the event's key (EventHelper.getEvent's names), or "" when every list is empty.
std::string generateEvent(EventLists& l, StsRandom& rng, const EventPickContext& c);
std::string getShrine(EventLists& l, StsRandom& rng, const EventPickContext& c);
std::string getEvent(EventLists& l, StsRandom& rng, const EventPickContext& c);

// CardLibrary.getCurse(prohibited, rng): the curses in the library's HashMap order, without the prohibited one,
// Necronomicurse, Ascender's Bane, Curse of the Bell and Pride; rng.random(0, n - 1). With no prohibited card this is
// getCurse() (returnRandomCurse), which the original draws on cardRng.
const CardDef* randomCurse(StsRandom& rng, const char* prohibitedId = nullptr);
// AbstractDungeon.transformCard(c, false, rng): a colorless card becomes another colorless one (the colorless pool in
// library order), a curse another curse, anything else a card from the common, uncommon and rare pools (in that
// order) that isn't the same card.
const CardDef* transformCardDef(const CardDef* c, const CardPools& pools, StsRandom& rng);

} // namespace sts
