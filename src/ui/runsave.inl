// Saving and continuing a run (SaveAndContinue, SaveFile, SaveHelper.saveIfAppropriate, GameSavedEffect). Included
// inside Screen.
//
// The original saves at three points, and so does the port:
//  - ENTER_ROOM: a room is entered (nextRoomTransition), after the last room's fight leaves the monster list and
//    before the event roll and the relics' onEnterRoom. Continuing enters the same room again from the same streams,
//    so it comes out the same: the same fight (its streams are seed + floorNum), event, shop and chest.
//    The Neow room at the run's start saves this way too.
//  - POST_COMBAT: the reward screen opens after a fight. Continuing shows the room with the same rewards. The game
//    keeps the card stream's count from before the roll and rolls the cards again; the port keeps the cards.
//  - POST_NEOW: Neow's blessing is done. Continuing puts you back with Neow, who only says farewell (NeowEvent(true)).
// The file is the slot's <CLASS>.autosave (IRONCLAD.autosave: the game's name, SaveHelper.slotName), one `key=value` a line, lists
// joined by '|'. Port-only: a text file instead of the game's obfuscated JSON. A stream is kept as its draw count and
// rebuilt as the game rebuilds it, new Random(seed, counter).
// It goes when the run ends: a death, the act's end, or Abandon Run.
enum { SAVE_ENTER_ROOM = 0, SAVE_POST_COMBAT = 1, SAVE_POST_NEOW = 2 };
static std::string savePath(int slot, PlayerClass c) {
    const std::string name = modui::savePrefix() + characterDef(c).id + ".autosave";
    return slot <= 0 ? "sdmc:/3ds/sts3ds/" + name : "sdmc:/3ds/sts3ds/" + std::to_string(slot) + "_" + name;
}
static int saveSlot() { return g_profiles.def >= 0 ? g_profiles.def : 0; }
// The class whose save the slot holds (one run at a time, as the menu allows: Play only without a save); -1 none
static int savedClassIndex() {
    for (int k = 0; k < kClassCount; k++)
        if (disk::exists(savePath(saveSlot(), (PlayerClass)k))) return k;
    return -1;
}
static PlayerClass savedClass() { const int k = savedClassIndex(); return k < 0 ? PlayerClass::Ironclad : (PlayerClass)k; }
static bool saveExists() { return savedClassIndex() >= 0; }
static void deleteSave() { for (int k = 0; k < kClassCount; k++) { const std::string p = savePath(saveSlot(), (PlayerClass)k); disk::remove(p); disk::remove(p + ".ink"); } }

// The profile's finished runs (the original's runs/<slot>_<CLASS> folders, a file a run)
static std::string histFile(int slot) { disk::flush(); return histPath(slot); }   // to read it: all of it on the card first
static std::string histPath(int slot) { return "sdmc:/3ds/sts3ds/" + (slot <= 0 ? std::string() : std::to_string(slot) + "_") + "history.txt"; }

struct SaveMap {
    std::vector<std::pair<std::string, std::string>> kv;
    void put(const char* k, const std::string& v) { kv.push_back({k, v}); }
    void put(const char* k, long long v) { put(k, std::to_string(v)); }
    void putf(const char* k, float v) { char b[32]; std::snprintf(b, sizeof b, "%.6f", v); put(k, std::string(b)); }
    void list(const char* k, const std::vector<std::string>& v) {
        std::string s; for (size_t i = 0; i < v.size(); i++) { if (i) s += '|'; s += v[i]; } put(k, s);
    }
    const std::string* find(const char* k) const { for (auto& e : kv) if (e.first == k) return &e.second; return nullptr; }
    std::string str(const char* k) const { const std::string* v = find(k); return v ? *v : std::string(); }
    long long num(const char* k, long long def = 0) const { const std::string* v = find(k); return v && !v->empty() ? std::strtoll(v->c_str(), nullptr, 10) : def; }
    float flt(const char* k) const { const std::string* v = find(k); return v ? std::strtof(v->c_str(), nullptr) : 0; }
    std::vector<std::string> items(const char* k) const {
        std::vector<std::string> out; const std::string* v = find(k); if (!v || v->empty()) return out;
        size_t p = 0;
        while (true) { size_t e = v->find('|', p); out.push_back(v->substr(p, e == std::string::npos ? std::string::npos : e - p)); if (e == std::string::npos) break; p = e + 1; }
        return out;
    }
    static std::vector<std::string> split(const std::string& s, char c) {
        std::vector<std::string> out; size_t p = 0;
        while (true) { size_t e = s.find(c, p); out.push_back(s.substr(p, e == std::string::npos ? std::string::npos : e - p)); if (e == std::string::npos) break; p = e + 1; }
        return out;
    }
};
template <class T> static std::vector<std::string> ids(const std::vector<T>& v) { std::vector<std::string> o; for (auto* d : v) o.push_back(d->id); return o; }
static std::vector<const RelicDef*> relicList(const std::vector<std::string>& v) {
    std::vector<const RelicDef*> o; for (auto& s : v) if (const RelicDef* d = findRelicDef(s.c_str())) o.push_back(d); return o;
}

std::vector<const RelicDef*> relicDefs() const { std::vector<const RelicDef*> v; for (auto& r : run.relics) v.push_back(r.def); return v; }
// ---- writing
void saveRun(int type) {
    if (!run.active) return;
    histLook();                                              // what this floor gave so far, before the deck is written
    SaveMap m;
    m.put("version", 1);
    m.put("type", type);
    m.put("seed", std::to_string((long long)run.seed));
    m.put("all_unlocked", run.allUnlocked ? 1 : 0);
    m.put("seed_set", run.seedSet ? 1 : 0);                  // SaveFile.seed_set
    m.put("daily", run.daily ? 1 : 0); m.put("trial", run.trial ? 1 : 0); m.put("endless", run.endless ? 1 : 0);   // is_daily, is_trial, is_endless_mode
    m.put("loop", run.loop); m.put("day", (long long)run.day); m.put("mimic_map", run.mimicMap ? 1 : 0); m.put("floor0", floor0Draws);
    m.put("mods", modList());                                // daily_mods, custom_mods
    { std::vector<std::string> b; for (auto& x : g_rules.blights) b.push_back(std::string(blightId(x.id)) + "," + std::to_string(x.counter) + "," + std::to_string(x.increment)); m.list("blights", b); }
    const bool live = c != nullptr;
    m.put("hp", live ? c->player.currentHealth : run.hp);
    m.put("max_hp", live ? c->player.maxHealth : run.maxHp);
    m.put("gold", live ? c->player.gold : run.gold);
    m.put("ascension", run.asc); m.put("floor_base", run.floorBase); m.put("second_boss", run.secondBoss ? 1 : 0);   // SaveFile.ascension_level
    m.put("final_act", run.finalAct ? 1 : 0);                // is_final_act_on, has_ruby_key ...; map_rng for the burning elites' buffs
    m.put("ruby_key", run.rubyKey ? 1 : 0); m.put("emerald_key", run.emeraldKey ? 1 : 0); m.put("sapphire_key", run.sapphireKey ? 1 : 0);
    m.put("map_rng", run.mapRng.counter); m.put("emerald_x", actMap.emeraldX); m.put("emerald_y", actMap.emeraldY);
    m.put("floor", floorNum()); m.put("act", run.act);   // act_num (level_name follows from it)
    // where: the room being entered, or the one whose rewards are up
    const char* where = !firstRoomChosen ? "neow" : inBossChest ? "bosschest" : atBoss ? "boss" : "map";
    m.put("room", where);
    m.put("x", mapCurX); m.put("y", mapCurY);
    m.put("first_room", firstRoomChosen ? 1 : 0);
    { std::vector<std::string> d;
      for (auto& rc : run.deck) d.push_back(std::string(rc.def->id) + "," + std::to_string(rc.upgraded) + "," + std::to_string(rc.bottle) + "," + std::to_string(rc.misc));
      m.list("deck", d); }
    { std::vector<std::string> r; for (auto& o : run.relics) r.push_back(std::string(o.def->id) + "," + std::to_string(o.counter)); m.list("relics", r); }
    for (auto& e : sts::modding::saved(relicDefs())) m.put(e.first.c_str(), e.second);      // what the mods keep (CustomSavable, addSaveField)
    { std::vector<std::string> p; for (int i = 0; i < kMaxPotionSlots; i++) p.push_back(potions[i] ? potions[i]->id : ""); m.list("potions", p); }
    m.put("potion_mod", potionMod); m.put("potion_rng", potionRng.counter);
    m.put("card_rng", run.cardRng.counter); m.put("treasure_rng", run.treasureRng.counter); m.put("monster_rng", run.monsterRng.counter);
    m.put("event_rng", run.eventRng.counter); m.put("merchant_rng", run.merchantRng.counter); m.put("relic_rng", run.relicRng.counter);
    m.put("blizz", run.blizz); m.put("purge_cost", run.purgeCost); m.put("last_was_shop", run.lastWasShop ? 1 : 0);
    m.putf("playtime", run.playtime);
    m.list("monsters", run.lists.monsters); m.list("elites", run.lists.elites); m.list("bosses", run.bosses);
    m.list("events", run.events.events); m.list("shrines", run.events.shrines); m.list("special", run.events.special);
    m.putf("chance_elite", run.eventChances.elite); m.putf("chance_monster", run.eventChances.monster);
    m.putf("chance_shop", run.eventChances.shop); m.putf("chance_treasure", run.eventChances.treasure);
    m.list("pool_common", ids(run.relicPools.common)); m.list("pool_uncommon", ids(run.relicPools.uncommon)); m.list("pool_rare", ids(run.relicPools.rare));
    m.list("pool_shop", ids(run.relicPools.shop)); m.list("pool_boss", ids(run.relicPools.boss));
    { const RunTally& t = run.tally;
      m.list("tally", {std::to_string(t.floorNum), std::to_string(t.monstersSlain), std::to_string(t.elites1Slain), std::to_string(t.bossCount),
                       std::to_string(t.champion), std::to_string(t.perfect), std::to_string(t.overkill ? 1 : 0), std::to_string(t.combo ? 1 : 0),
                       std::to_string(t.goldGained), std::to_string(t.mysteryMachine), std::to_string(t.elites2Slain), std::to_string(t.elites3Slain)}); }
    // the path: the rooms passed (MapRoomNode.taken) and the edges taken
    { std::vector<std::string> n;
      for (int y = 0; y < MAP_HEIGHT; y++) for (int x = 0; x < MAP_WIDTH; x++) if (mapVis[y][x].taken) n.push_back(std::to_string(x) + "," + std::to_string(y));
      m.list("taken", n);
      for (auto& f : run.path) m.put("fl", writeFloor(f));       // MetricData, a line a floor
      std::vector<std::string> e; for (uint32_t id : mapTakenEdges) e.push_back(std::to_string(id)); m.list("edges", e); }
    if (type == SAVE_POST_COMBAT) {   // SaveFile.combat_rewards, and the room it stands in
        m.put("cur_room", (int)curRoom); m.put("room_kind", (int)roomKind); m.put("event_fight", eventFight ? 1 : 0);
        m.put("banner", dyn.label ? std::string(dyn.label) : std::string());
        std::vector<std::string> r;
        for (auto& it : rw) {
            switch (it.type) {
            case RwItem::Gold: r.push_back("G," + std::to_string(it.gold)); break;
            case RwItem::StolenGold: r.push_back("S," + std::to_string(it.gold)); break;
            case RwItem::EmeraldKey: r.push_back("E,1"); break;
            case RwItem::SapphireKey: r.push_back("K,1"); break;
            case RwItem::Potion: if (it.pot) r.push_back(std::string("P,") + it.pot->id); break;
            case RwItem::Relic: if (it.relic) r.push_back(std::string("R,") + it.relic->id); break;
            case RwItem::Cards: { std::string s = std::string("C,") + (it.boss ? "1" : "0");
                                  for (Card* k : it.cards) s += std::string(",") + k->def->id + ":" + (k->upgraded ? "1" : "0");
                                  r.push_back(s); break; }
            }
        }
        m.list("rewards", r);
    }
    std::string s; for (auto& e : m.kv) { s += e.first; s += '='; s += e.second; s += '\n'; }
    disk::write(savePath(saveSlot(), run.cls), std::move(s));
    gameSaved();
}

// ---- GameSavedEffect: SpeechTextEffect(1450, HEIGHT - 26, 2 s, "#y~Game~ #y~Saved~", FADE_IN) in the top panel, in
// turnNumFont (bordered): the words fade in where they stand, one every 0.03 s, waving, and fade for the last 0.3 s.
// Port: on the bar's centre line, in its right corner while that is clear, else just left of the turn.
std::unique_ptr<Speech> savedFx;
// The bar changes under it (the turn comes up as a fight starts), so drawGameSaved follows it, sliding over.
// Too narrow (the map's run timer takes the bar's end): under the bar and the seed, flush right.
static float savedW() {                                     // the words alone, not their marks ("#y~Game~")
    std::string t; for (const char* p = spr::kGameSavedText[0]; *p; p++) { if (*p == '#' && p[1]) p++; else if (*p != '~') t += *p; }
    return textWidth(F_BOLD, t.c_str());
}
float savedEnd() const {                                    // its right end in the bar, 0 if it has no room there; closer to its neighbours (7 px, not 14) if it must
    const float w = savedW(), lo = barFree0 - 7, tight = barFree1 < 390 ? barFree1 + 7 : barFree1;
    return barFree1 - barFree0 >= w ? barFree1 : tight - lo >= w ? tight : 0;
}
float savedX() const { const float e = savedEnd(); return (e > 0 ? e : 400 - 6) - savedW() / 2; }
float savedY() const { return std::floor((savedEnd() > 0 ? 11 : 40) - inkMid(F_BOLD, 'H') + 0.5f); }
void gameSaved() {
    savedFx = std::make_unique<Speech>();
    Speech& sp = *savedFx;
    sp.mega = true;                                         // the bold face (addWord's font)
    sp.ax = savedX(); sp.ay = savedY(); sp.dur = 2; sp.fadeIn = true;
    std::string t = spr::kGameSavedText[0]; size_t p = 0;
    while (p < t.size()) { size_t e = t.find(' ', p); if (e == std::string::npos) e = t.size(); if (e > p) sp.toks.push_back(t.substr(p, e - p)); p = e + 1; }
}
void drawGameSaved() {                                      // ticked here: once a frame, on the top screen
    if (!savedFx) return;
    Speech& sp = *savedFx;
    const float dt = 1.0f / 60;
    sp.dur -= dt;
    const float wx = savedX(), wy = savedY();
    if (wx != sp.ax || wy != sp.ay) {
        const float dx = std::fabs(wx - sp.ax) < 1 ? wx - sp.ax : (wx - sp.ax) * 0.2f, dy = wy - sp.ay; sp.ax += dx; sp.ay = wy;
        for (auto& w : sp.words) { w.x += dx; w.tx += dx; w.y += dy; w.ty += dy; }
    }
    tickWords(sp, dt, false);
    if (sp.dur < 0) { savedFx.reset(); return; }
    setOutlineColor(C(0, 0, 0, 160));
    drawWords(sp, F_BOLD, 0.997f, true);
    setOutlineColor(0);
}

// ---- reading
static bool readSave(SaveMap& m) {
    const int k = savedClassIndex(); if (k < 0) return false;
    std::string all; if (!disk::read(savePath(saveSlot(), (PlayerClass)k), all)) return false;
    m.put("class", characterDef((PlayerClass)k).id);                      // the class is the file's name
    for (size_t at = 0, e; at < all.size(); at = e + 1) {
        e = std::min(all.find('\n', at), all.size());
        std::string l = all.substr(at, e - at); while (!l.empty() && l.back() == '\r') l.pop_back();
        size_t eq = l.find('='); if (eq == std::string::npos) continue;
        m.kv.push_back({l.substr(0, eq), l.substr(eq + 1)});
    }
    return m.num("version") == 1 && m.find("seed") && m.find("deck") && m.find("room");
}
// A saved run given up from the menu, for the history (the original writes none for it; the port keeps it, as a run given
// up from inside it is)
static void recordAbandoned() {
    SaveMap m; if (!readSave(m) || m.num("floor") < 1) return;
    const CharacterDef* ch = findCharacter(m.str("class").c_str()); if (!ch) return;
    RunRecord r; r.cls = (int)ch->cls; r.floor = (int)m.num("floor"); r.seed = m.num("seed"); r.seedSet = m.num("seed_set") != 0; r.asc = (int)m.num("ascension");
    r.mode = m.num("daily") ? 1 : m.num("trial") ? 2 : 0; r.mods = m.str("mods");
    r.time = (int64_t)std::time(nullptr); r.playtime = (int)m.flt("playtime"); r.gold = (int)m.num("gold"); r.hp = (int)m.num("hp"); r.maxHp = (int)m.num("max_hp");
    std::vector<RewardCard> deck; bool poop = false;
    for (auto& s : m.items("deck")) {
        auto p = SaveMap::split(s, ','); const CardDef* d = findCardDef(p[0].c_str()); if (!d) continue;
        const uint8_t up = (uint8_t)(p.size() > 1 ? std::atoi(p[1].c_str()) : 0); deck.push_back({d, up}); r.deck.push_back(p[0] + (up ? "+" : ""));
    }
    for (auto& s : m.items("relics")) { r.relics.push_back(s.substr(0, s.rfind(','))); poop |= r.relics.back() == "Spirit Poop"; }
    for (auto& e : m.kv) if (e.first == "fl") { FloorRecord f; if (readFloor(e.second, f)) r.path.push_back(f); }
    if (!r.path.empty()) { FloorRecord& f = r.path.back(); f.hp = r.hp; f.maxHp = r.maxHp; f.gold = r.gold; }
    RunTally t; { auto v = m.items("tally"); auto at = [&](size_t i) { return i < v.size() ? std::atoi(v[i].c_str()) : 0; };
        t.monstersSlain = at(1); t.elites1Slain = at(2); t.bossCount = at(3); t.champion = at(4); t.perfect = at(5); t.overkill = at(6) != 0; t.combo = at(7) != 0;
        t.goldGained = at(8); t.mysteryMachine = at(9); t.elites2Slain = at(10); t.elites3Slain = at(11); }
    t.floorNum = r.floor;
    r.score = calcScore(t, deck, (int)r.relics.size(), poop, r.maxHp - ch->maxHp, false, r.playtime, false, r.asc).total;
    disk::append(histPath(saveSlot()), runText(r));
}
static int savedFloor() { SaveMap m; return readSave(m) ? (int)m.num("floor") : 0; }
static bool savedStandard() { SaveMap m; return readSave(m) && !m.num("daily") && !m.num("trial") && !m.num("seed_set"); }   // Settings.isStandardRun
static int savedAsc() { SaveMap m; return readSave(m) ? (int)m.num("ascension") : 0; }

// CardCrawlGame's loadingSave path: the dungeon made again from the save (Exordium(p, saveFile): the map from mapRng,
// populatePathTaken), then the saved room entered again (nextRoomTransition(saveFile)) or the rewards shown again
// (loadPostCombat). False: no save, or one that doesn't read.
bool continueRun() {
    SaveMap m;
    if (!readSave(m)) return false;
    const u64 seed = (u64)std::strtoll(m.str("seed").c_str(), nullptr, 10);
    sts::modding::newRun();
    run = RunState{}; death = DeathView();
    run.active = true; run.seed = seed;
    run.seedSet = m.num("seed_set") != 0; run.asc = (int)m.num("ascension"); run.secondBoss = m.num("second_boss") != 0;
    run.floorBase = (int)m.num("floor_base", (std::max(1, (int)m.num("act", 1)) - 1) * (MAP_HEIGHT + 2));
    run.daily = m.num("daily") != 0; run.trial = m.num("trial") != 0; run.endless = m.num("endless") != 0;
    run.loop = (int)m.num("loop"); run.day = m.num("day"); run.mimicMap = m.num("mimic_map") != 0; floor0Draws = (int)m.num("floor0"); draftLeft = 0;
    { RunRules q; q.daily = run.daily; q.trial = run.trial; q.endless = run.endless; q.watcherLocked = unlocks::charLocked(PlayerClass::Watcher);
      for (auto& s : SaveMap::split(m.str("mods"), ',')) if (const int i = findMod(s); i >= 0) q.mods |= modBit(i);
      for (auto& s : m.items("blights")) { auto p = SaveMap::split(s, ','); const int i = findBlight(p[0]);
          if (i >= 0 && p.size() > 2) q.blights.push_back({(Blight)i, std::atoi(p[1].c_str()), std::atoi(p[2].c_str())}); }
      setRules(q); }
    g_seededRun = !run.standard();
    run.allUnlocked = m.num("all_unlocked", 1) != 0;   // a save from before the unlocks had every card and relic
    unlocks::runAll = run.allUnlocked; unlocks::apply();
    if (const CharacterDef* ch = findCharacter(m.str("class").c_str())) run.cls = ch->cls;
    setPotionClass(run.cls); charstat::cur = run.cls; loadCharSheet(run.cls);
    run.hp = (int)m.num("hp"); run.maxHp = (int)m.num("max_hp"); run.gold = (int)m.num("gold");
    for (auto& s : m.items("deck")) {
        auto p = SaveMap::split(s, ',');
        if (const CardDef* d = findCardDef(p[0].c_str())) run.deck.push_back({d, (uint8_t)(p.size() > 1 ? std::atoi(p[1].c_str()) : 0), (uint8_t)(p.size() > 2 ? std::atoi(p[2].c_str()) : 0), (int16_t)(p.size() > 3 ? std::atoi(p[3].c_str()) : 0)});
    }
    for (auto& s : m.items("relics")) {
        size_t k = s.rfind(',');
        if (const RelicDef* d = findRelicDef(s.substr(0, k).c_str())) run.relics.push_back({d, k == std::string::npos ? -1 : std::atoi(s.c_str() + k + 1)});
    }
    for (auto& e : m.kv) if (e.first == "fl") { FloorRecord f; if (readFloor(e.second, f)) run.path.push_back(f); }
    sts::modding::loadSaved(relicDefs(), m.kv);
    run.pathDeck = histDeck(); run.pathRelics = histRelics();
    { auto p = m.items("potions"); for (int i = 0; i < kMaxPotionSlots; i++) potions[i] = i < (int)p.size() && !p[i].empty() ? findPotion(p[i].c_str()) : nullptr; }
    potionMod = (int)m.num("potion_mod");
    potionRng = StsRandom((int64_t)seed + 7, (int)m.num("potion_rng"));
    run.cardRng = StsRandom((int64_t)seed, (int)m.num("card_rng")); run.treasureRng = StsRandom((int64_t)seed, (int)m.num("treasure_rng"));
    run.monsterRng = StsRandom((int64_t)seed, (int)m.num("monster_rng")); run.eventRng = StsRandom((int64_t)seed, (int)m.num("event_rng"));
    run.merchantRng = StsRandom((int64_t)seed, (int)m.num("merchant_rng")); run.relicRng = StsRandom((int64_t)seed, (int)m.num("relic_rng"));
    run.blizz = (int)m.num("blizz", kCardBlizzStart); run.purgeCost = (int)m.num("purge_cost", 75); run.lastWasShop = m.num("last_was_shop") != 0;
    run.playtime = m.flt("playtime");
    run.lists.monsters = m.items("monsters"); run.lists.elites = m.items("elites"); run.bosses = m.items("bosses");
    if (run.bosses.empty()) return false;
    run.events.events = m.items("events"); run.events.shrines = m.items("shrines"); run.events.special = m.items("special");
    run.eventChances.elite = m.flt("chance_elite"); run.eventChances.monster = m.flt("chance_monster");
    run.eventChances.shop = m.flt("chance_shop"); run.eventChances.treasure = m.flt("chance_treasure");
    run.relicPools.common = relicList(m.items("pool_common")); run.relicPools.uncommon = relicList(m.items("pool_uncommon"));
    run.relicPools.rare = relicList(m.items("pool_rare")); run.relicPools.shop = relicList(m.items("pool_shop")); run.relicPools.boss = relicList(m.items("pool_boss"));
    { auto t = m.items("tally"); auto at = [&](size_t i) { return i < t.size() ? std::atoi(t[i].c_str()) : 0; };
      RunTally& r = run.tally; r.floorNum = at(0); r.monstersSlain = at(1); r.elites1Slain = at(2); r.bossCount = at(3); r.champion = at(4);
      r.perfect = at(5); r.overkill = at(6) != 0; r.combo = at(7) != 0; r.goldGained = at(8); r.mysteryMachine = at(9); r.elites2Slain = at(10); r.elites3Slain = at(11); }
    buildCardPools(run.pools, chr().color);
    // Exordium / TheCity(p, saveFile): the map from mapRng (seed + act), then populatePathTaken
    run.act = std::max(1, std::min(4, (int)m.num("act", 1)));
    run.finalAct = m.num("final_act") != 0; run.rubyKey = m.num("ruby_key") != 0; run.emeraldKey = m.num("emerald_key") != 0; run.sapphireKey = m.num("sapphire_key") != 0;
    // the elite burning on this act's map stays the one it was, whatever was drawn since (generateMap's own draw is the
    // same only while the Emerald Key is still to be had)
    makeActMap();
    actMap.emeraldX = (int)m.num("emerald_x", -1); actMap.emeraldY = (int)m.num("emerald_y", -1);
    if (m.num("map_rng") > 0) run.mapRng = StsRandom(mapRngSeed((int64_t)seed, actNum()), (int)m.num("map_rng"));
    mapReset((uint32_t)seed); inkLoad();
    for (auto& s : m.items("taken")) { auto p = SaveMap::split(s, ','); int x = std::atoi(p[0].c_str()), y = p.size() > 1 ? std::atoi(p[1].c_str()) : -1;
                                       if (y >= 0 && y < MAP_HEIGHT && x >= 0 && x < MAP_WIDTH) mapVis[y][x].taken = true; }
    for (auto& s : m.items("edges")) mapTakenEdges.push_back((uint32_t)std::strtoul(s.c_str(), nullptr, 10));
    mapBoss = bossIcon(run.bosses[0]);
    const std::string where = m.str("room");
    const int type = (int)m.num("type");
    firstRoomChosen = m.num("first_room") != 0 && where != "neow";
    mapCurX = (int)m.num("x"); mapCurY = firstRoomChosen ? (int)m.num("y") : -1;
    mapDismissable = true;
    {   // Exordium(p, saveFile): changeBGM, the track by miscRng (seed + the saved floor)
        StsRandom misc((int64_t)seed + m.num("floor"));
        music::fadeOutBGM(); music::justFadeOutTempBGM();
        music::changeBGM(actTrack(run.act, misc));
    }
    // the room: beginRun's resets, then the room
    curRoom = stubRoom = RoomType::None; roomUi.reset(); atBoss = inBossChest = actDone = false;
    procLabel = nullptr; battleStarted = false; rwMode = RW_NONE; rwBare = false; rw.clear(); cr.clear(); displayGold = -1;
    anims.clear(); ghosts.clear(); shown.clear(); fx.clear(); spikes.clear(); cparts.clear(); cemits.clear();
    eventFight = false; eventRw.clear();
    freshCombat(seed);
    tellMods(sts::modding::RunEvent::StartGame, true);
    roomless = true;
    randomizeScene();
    if (where == "neow") {                                   // isLoadingIntoNeow: NeowRoom(chose_neow_reward)
        roomUi = makeNeowRoom(*this, type == SAVE_POST_NEOW); roomUi->enter();
        return true;
    }
    if (where == "bosschest") { atBoss = true; loadingChest = true; enterBossChest(); return true; }
    if (type == SAVE_POST_COMBAT) {                          // loadPostCombat: the room's battle over, its rewards again
        atBoss = where == "boss";
        curRoom = (RoomType)m.num("cur_room"); roomKind = (RoomKind)m.num("room_kind");
        beginRoomless(curRoom);
        eventFight = m.num("event_fight") != 0;
        for (auto& s : m.items("rewards")) {
            auto p = SaveMap::split(s, ','); if (p.size() < 2) continue;
            RwItem r;
            if (p[0] == "G" || p[0] == "S") { r.type = p[0] == "G" ? RwItem::Gold : RwItem::StolenGold; r.gold = std::atoi(p[1].c_str()); }
            else if (p[0] == "P") { r.type = RwItem::Potion; r.pot = findPotion(p[1].c_str()); if (!r.pot) continue; }
            else if (p[0] == "R") { r.type = RwItem::Relic; r.relic = findRelicDef(p[1].c_str()); if (!r.relic) continue; }
            else if (p[0] == "C") {
                r.type = RwItem::Cards; r.boss = p[1] == "1";
                for (size_t i = 2; i < p.size(); i++) { size_t k = p[i].rfind(':');
                    if (const CardDef* d = findCardDef(p[i].substr(0, k).c_str())) r.cards.push_back(c->makeCard(d, k != std::string::npos && p[i][k + 1] == '1')); }
                if (r.cards.empty()) continue;
            } else if (p[0] == "E") r.type = RwItem::EmeraldKey;
            else if (p[0] == "K") { r.type = RwItem::SapphireKey; if (!rw.empty() && rw.back().type == RwItem::Relic) rw.back().linked = r.linked = true; }
            else continue;
            rw.push_back(r);
        }
        if (run.act >= 3 && atBoss && !run.endless) { openProceedOnly(); return true; }   // the last bosses: no rewards
        rwMode = RW_LIST; rwAnim = 0.5f; rwFocus = 0; rwPress = -1;
        std::string label = m.str("banner");
        const char* lb = spr::kRewardScreenText[9];          // the label it had, if it is one of the game's
        for (const char* k : {spr::kRewardScreenText[9], spr::kRewardScreenText[10], spr::kRewardScreenText[11], spr::kRoomText[0], spr::kRoomText[1]})
            if (label == k) lb = k;
        bannerAppear(lb, false);
        procShow = true; procX = kProcHide; procPress = false; procWavy = 0;
        return true;
    }
    // ENTER_ROOM: the room entered again from the saved streams (the list's front already gone, no second save)
    if (where == "boss") enterRoom(kBossX, kBossY, true);
    else enterRoom(mapCurX, mapCurY, true);
    return true;
}
