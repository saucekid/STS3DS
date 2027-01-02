// Converted PC mods, for the rest of the game: installed once as it starts, then switched on and off.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "modding/vm.h"

namespace sts::modding {
std::unique_ptr<Mod> loadMod(const std::string& dir);      // null: no mod there; Mod::error: one that can't be used
void installMods(std::vector<std::unique_ptr<Mod>> mods);
void newRun();                                    // at each new run: the mods' relics start afresh
void applyMods();                                         // after a Mod::on changed: what the pools hold
int ownRelics();                                          // kRelicDefs' first so many are the game's: the sheets hold those
bool relicOn(const RelicDef* d);
bool powerText(const Power& p, std::string& name, std::string& desc, std::string& img);   // false: not a mod's power
// basemod.cpp: BaseMod's events and the rest of it, for the run's screens. c: the fight on, or null for the stand-in (desk())
enum class RunEvent { PostBattle, StartAct, StartGame, PreStartGame, Dungeon, Death };
void installBaseMod(); void modsChanged(); void fightStarts(); void fightGone(Combat* c);
bool hearsRun();                                          // whether any mod listens to those below
void onRun(Combat* c, RunEvent e); void onRelicGet(Combat* c, const RelicDef* d); void onPotionGet(Combat* c, const PotionDef* d);
void deskDeck(const std::vector<std::pair<const CardDef*, int>>& deck);   // the deck the stand-in has
bool onCampfire(Combat* c);                               // false: another option can be taken
void startingDeck(PlayerClass cls, std::vector<std::pair<const CardDef*, int>>& deck); void startingRelics(PlayerClass cls, std::vector<std::string>& ids);
std::vector<std::pair<std::string, std::string>> saved(const std::vector<const RelicDef*>& relics);   // what the mods keep in a save
void loadSaved(const std::vector<const RelicDef*>& relics, const std::vector<std::pair<std::string, std::string>>& data);
bool cardNumberOf(const std::string& key, const Card* k, int& value, int& base, bool& upgraded);      // !key!: a number of a mod's own on a card
bool hasCardText(const Card* k); std::string cardText(const Card* k, const std::string& was, bool name);   // as its modifiers leave it
const Mod::Potion* modPotion(const PotionDef* d, Mod** m = nullptr); std::string potionWords(const PotionDef* d, Combat* c);
inline void startCombat(Combat& c) { if (!g_vm.mods.empty()) { fightStarts(); g_vm.startCombat(c); } }
} // namespace sts::modding
