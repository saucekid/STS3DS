// What a Daily Climb, a Custom run or Endless changes outside a fight (core/mods.h has the rules shared with the core).
// Included inside Screen.
int actNum() const { return run.act + 3 * run.loop; }                // AbstractDungeon.actNum: Endless counts on past 3
// AbstractDungeon.nextRoomTransitionStart: the fade; Terminal takes a max HP each time
void roomFade() {
    fadeDir = 1; fadeTimer = fadeTime();
    if (modOn(MOD_TERMINAL)) loseMaxHealth(1);
}
void loseMaxHealth(int n) {                                          // AbstractCreature.decreaseMaxHealth
    n = -modMaxHp(-n);
    run.maxHp = std::max(1, run.maxHp - n); run.hp = std::min(run.hp, run.maxHp);
    if (c) { c->player.maxHealth = std::max(1, c->player.maxHealth - n); c->player.currentHealth = std::min(c->player.currentHealth, c->player.maxHealth); }
}
static bool fullBelly() { return blight(BL_FULL_BELLY) != nullptr; }
static int healed(int n) { return fullBelly() && n > 0 ? std::max(1, n / 2) : n; }   // AbstractCreature.heal
// A card into the master deck (Soul.obtain): Hoarder puts two more of it after
void deckAdd(const CardDef* d, Card* k, int16_t misc = 0) {
    for (int i = 0; i < (modOn(MOD_HOARDER) ? 3 : 1); i++) {
        Card* x = i ? c->makeCard(d, k->timesUpgraded) : k;
        if (i && misc) x->misc = misc;
        run.deck.push_back({d, (uint8_t)k->timesUpgraded, 0, misc}); c->masterDeck.push_back(x);
    }
}
void dropFromPools(const char* id) {                                 // relicsToRemoveOnStart
    for (auto* v : {&run.relicPools.common, &run.relicPools.uncommon, &run.relicPools.rare, &run.relicPools.shop, &run.relicPools.boss})
        for (size_t i = 0; i < v->size(); i++) if (!std::strcmp((*v)[i]->id, id)) { v->erase(v->begin() + i); break; }
}
RunRules nextRules;                                                  // the Daily's or the Custom screen's, for the next startRun
// startRun's relics: initializeStarterRelics, then setupTrialPlayer's own; and what they take out of the pools
std::vector<const char*> startRelics() {
    std::vector<const char*> v = {chr().relic}, gone;
    if (modOn(MOD_CURSED_RUN)) v = {"Cursed Key", "Darkstone Periapt", "Du-Vu Doll"};
    if (modOn(MOD_CHAOS)) v.push_back("Frozen Eye");
    { std::vector<std::string> ids(v.begin(), v.end()); sts::modding::startingRelics(run.cls, ids);      // the mods' PostCreateStartingRelics
      v.clear(); for (auto& s : ids) if (const RelicDef* d = findRelicDef(s.c_str())) v.push_back(d->id); }
    gone = v;
    if (modOn(MOD_SNECKO) || modOn(MOD_INCEPTION)) v.clear();         // setShouldKeepStarterRelic(false)
    for (auto [m, id] : std::initializer_list<std::pair<Mod, const char*>>{{MOD_SNECKO, "Snecko Eye"}, {MOD_INCEPTION, "Unceasing Top"}, {MOD_STARTER_DECK, "Busted Crown"}})
        if (modOn(m)) { v.push_back(id); gone.push_back(id); }
    run.relics.clear();
    for (const char* id : v) if (const RelicDef* d = findRelicDef(id)) {
        run.relics.push_back({d, relicInitialCounter(d)}); seen::mark('R', id);
        RelicRun rr{run.hp, run.maxHp, run.gold}; relicOnEquip(d, rr); run.hp = rr.hp; run.maxHp = rr.maxHp; run.gold = rr.gold;
    }
    return gone;
}
void startRelicPools(const std::vector<const char*>& gone) {          // initializeRelicList
    initRelicPools(run.relicPools, chr().relicColor, run.relicRng);
    for (const char* id : gone) dropFromPools(id);
    if (run.loop) for (auto& r : run.relics) dropFromPools(r.def->id);   // floorNum >= 1: what is owned already
    for (const char* id : modRemovedRelics()) dropFromPools(id);
}
// AbstractDungeon.returnRandomCard: a rarity (cardRng, the blizzard with it, a monster room's chances), then a card of the
// run's starting pools (cardRandomRng). `at`: that stream, which is new Random(seed) at floor 0
const CardDef* randomCard(StsRandom& at) {
    const CardPools& p = sourceCardPools(chr().color);
    const CardRarity r = rollCardRarity(run.cardRng, run.blizz, RoomKind::Monster, rareMul());
    const auto& v = r == CardRarity::Common ? p.common : r == CardRarity::Uncommon ? p.uncommon : p.rare;
    return v[at.random((int32_t)v.size() - 1)];
}
int floor0Draws = 0;                                                 // cardRandomRng's count as the starting deck left it
void addStartingDeck() {                                             // setupTrialPlayer, dungeonTransitionSetup, initializeStarterDeck
    auto add = [&](const char* id) { if (const CardDef* d = findCardDef(id)) { run.deck.push_back({d, 0}); seen::mark('C', id); } };
    if (modOn(MOD_TRUE_FORM)) for (const char* id : {"Demon Form", "Wraith Form v2", "Echo Form", "DevaForm"}) add(id);
    if (run.asc >= 10) add("AscendersBane");
    if (modOn(MOD_CHIMERA)) for (const char* id : {"Bash", "Survivor", "Zap", "Eruption", "Strike_R", "Strike_G", "Strike_B", "Defend_R", "Defend_G", "Defend_P"}) add(id);
    StsRandom at((int64_t)run.seed);
    if (modOn(MOD_INSANITY)) for (int i = 0; i < 50; i++) add(randomCard(at)->id);
    floor0Draws = at.counter;
    if (modOn(MOD_SHINY)) for (const CardDef* d : run.pools.rare) add(d->id);
    if (!modOn(MOD_DRAFT) && !modOn(MOD_CHIMERA) && !modOn(MOD_SEALED) && !modOn(MOD_SHINY) && !modOn(MOD_INSANITY))
        for (const char* id : chr().deck) if (id) add(id);
    std::vector<std::pair<const CardDef*, int>> deck; for (auto& k : run.deck) deck.push_back({k.def, k.upgraded});
    const auto was = deck; sts::modding::startingDeck(run.cls, deck);                                    // the mods' PostCreateStartingDeck
    if (deck != was) { run.deck.clear(); for (auto& k : deck) { run.deck.push_back({k.first, (uint8_t)k.second}); seen::mark('C', k.first->id); } }
}
// ShowCardAndObtainEffects as a boss falls: Cursed Run's curse (cardRng) and Accursed's
void bossCurses() {
    if (roomKind != RoomKind::Boss || eventFight) return;
    if (modOn(MOD_CURSED_RUN)) obtainMade(randomCurse(run.cardRng), 0, 200);
    if (BlightState* b = blight(BL_ACCURSED)) {
        b->flash = 2; StsRandom r((int64_t)svcGetSystemTick());
        for (int i = 0; i < b->counter; i++) obtainMade(randomCurse(r), 0, frand(70, 330));
    }
}
// AbstractPlayer.obtainBlight / stack: the state, then Durian's half of the max HP and the Trophy's three Prides
void takeBlight(Blight b) {
    gainBlight(b); sfx::play("RELIC_DROP_MAGICAL");
    if (b == BL_DURIAN) loseMaxHealth((c ? c->player.maxHealth : run.maxHp) / 2);
    if (b == BL_TROPHY) {
        std::vector<Card*> v; for (int i = 0; i < 3; i++) v.push_back(c->makeCard(findCardDef("Pride")));
        confirmCards(v, spr::kBlights[BL_TROPHY].desc[2]);
    }
}
// GridCardSelectScreen.openConfirmationGrid: the cards shown, all of them taken with Confirm
void confirmCards(const std::vector<Card*>& v, const char* tip, std::function<void()> then = nullptr) {
    GridSel g; g.tip = tip; g.pool = v; g.canCancel = false; g.anyNumber = true; g.justConfirm = true; g.need = (int)v.size();
    for (int i = 0; i < (int)v.size(); i++) { g.offer.push_back(i); seen::mark('C', v[i]->def->id); }
    g.done = [this, v, then](const std::vector<int>&) {
        for (int i = 0; i < (int)v.size(); i++) obtainMade(v[i]->def, v[i]->timesUpgraded, spreadX(i % 5, std::min(5, (int)v.size())));
        if (then) then();
    };
    openGridSelect(std::move(g));
}
// CardRewardScreen.draftOpen: three different cards, one to be taken, fifteen times over
int draftLeft = 0; StsRandom draftRng{0};
void draftOpen() {
    RwItem it; it.type = RwItem::Cards;
    while (it.cards.size() < 3) {
        const CardDef* d = randomCard(draftRng);
        bool dupe = false; for (Card* k : it.cards) dupe |= k->def == d;
        if (!dupe) it.cards.push_back(c->makeCard(d));
    }
    openEventRewards({it}); openCardReward(0); bannerAppear(spr::kCardRewardText[1], true);
}
void draftTaken() {
    rw.clear(); cr.clear(); crItem = -1;
    if (--draftLeft > 0) { draftOpen(); return; }
    rwMode = RW_NONE; procShow = false; blackA = 0; dyn.show = false;
}
// NeowEvent.dailyBlessing (a Daily or a Custom run)
void dailyBlessing(std::function<void(const RelicDef*)> relic, std::string tip, std::string sealTip) {
    StsRandom at((int64_t)run.seed, floor0Draws);
    if (modOn(MOD_HEIRLOOM)) relic(returnRandomRelic(run.relicPools, RelicTier::Rare, spawnContext()));
    std::vector<Card*> v;
    if (modOn(MOD_ALLSTAR)) for (int i = 0; i < 5; i++)
        v.push_back(c->makeCard(colorlessCardFromPool(run.cardRng.randomBoolean(0.5f) ? CardRarity::Rare : CardRarity::Uncommon, run.cardRng)));
    if (modOn(MOD_SPECIALIZED)) {                                     // returnTrulyRandomCard: any of the class's
        const CardPools& p = sourceCardPools(chr().color); std::vector<const CardDef*> all;
        for (auto* q : {&p.common, &p.uncommon, &p.rare}) all.insert(all.end(), q->begin(), q->end());
        const CardDef* d = all[at.random((int32_t)all.size() - 1)];
        for (int i = 0; i < 5; i++) if (modOn(MOD_SEALED) || modOn(MOD_DRAFT)) obtainMade(d, 0, spreadX(i, 5)); else v.push_back(c->makeCard(d));
    }
    std::vector<Card*> sealed;
    if (modOn(MOD_SEALED)) for (int i = 0; i < 30; i++) {             // getCard(rollRarity()): the reward pools, on cardRng
        const CardRarity r = rollCardRarity(run.cardRng, run.blizz, RoomKind::Monster, rareMul());
        const auto& q = r == CardRarity::Common ? run.pools.common : r == CardRarity::Uncommon ? run.pools.uncommon : run.pools.rare;
        sealed.push_back(c->makeCard(q[run.cardRng.random((int32_t)q.size() - 1)])); seen::mark('C', sealed.back()->def->id);
    }
    draftRng = at;
    auto next = [this, sealed, tip, sealTip]() {
        if (modOn(MOD_DRAFT)) { draftLeft = 15; draftOpen(); }
        else if (!sealed.empty()) {
            GridSel g; g.tip = sealTip; g.pool = sealed; g.need = 10; g.canCancel = false;
            for (int i = 0; i < 30; i++) g.offer.push_back(i);
            g.done = [this, sealed, tip](const std::vector<int>& p) { std::vector<Card*> w; for (int i : p) w.push_back(sealed[i]); confirmCards(w, tip.c_str()); };
            openGridSelect(std::move(g));
        }
    };
    if (!v.empty()) confirmCards(v, tip.c_str(), next); else next();
}
// NeowEvent.endlessBlight: the spear and the shield, then the next of the four
void endlessBlight() {
    takeBlight(BL_DEADLY); takeBlight(BL_TOUGH);
    for (Blight b : {BL_MIMIC, BL_MAZE, BL_FULL_BELLY}) if (!blight(b)) { takeBlight(b); return; }
    takeBlight(BL_TROPHY);
}
// Settings.dailyDate's bookkeeping as a Daily ends (updateHighestDailyScore, uploadScoreHelper)
void dailyOver() {
    if (!run.daily) return;
    if (floorNum() > g_prefs.get("HIGHEST_DAILY", 0)) g_prefs.put("HIGHEST_DAILY", floorNum());
    g_prefs.put("LAST_DAILY", (int)run.day);
}
std::string modList() const { std::string s; for (int i = 0; i < MOD_COUNT; i++) if (modOn((Mod)i)) { if (!s.empty()) s += ','; s += modId(i); } return s; }

// ---- what the run carries, shown: the modifiers' icons in the top panel, the blights under the relics, and both after the
// relics in the tray, where a tap reads them
static C2D_SpriteSheet modeSheet() { if (!g_modes) { g_modes = C2D_SpriteSheetLoad("romfs:/gfx/modes.t3x"); sheetFilter(g_modes, true, false); } return g_modes; }
struct TrayX { bool isBlight; int id; };
std::vector<TrayX> trayExtras() const {
    std::vector<TrayX> v;
    for (auto& b : g_rules.blights) v.push_back({true, (int)b.id});
    for (int i = 0; i < MOD_COUNT; i++) if (modOn((Mod)i) && i != MOD_DAILY_MODS) v.push_back({false, i});
    return v;
}
int trayN() const { return (int)run.relics.size() + (int)trayExtras().size(); }
static C2D_Image extraImg(const TrayX& e, int size) {                // size 0 the bar's, 1 a blight's outline, 2 large
    return img(modeSheet(), e.isBlight ? spr::kBlightIcon + 3 * e.id + size : 2 * e.id + (size == 2));
}
static float extraK(const TrayX& e) { return e.isBlight ? 0.72f : 0.8125f; }   // to a relic's size in the tray
std::string extraDesc(const TrayX& e) const {
    if (!e.isBlight) return spr::kRunMods[e.id].desc;
    const char* const* d = spr::kBlights[e.id].desc; const BlightState* b = blight((Blight)e.id); const int n = b ? std::max(1, b->counter) : 1;
    int v = n;
    switch (e.id) {
    case BL_DEADLY: v = b ? (int)((deadlyMod() - 1) * 100) : 100; break;
    case BL_TOUGH: v = b ? (int)((toughMod() - 1) * 100) : 50; break;
    case BL_MAZE: v = kMazeCards; break;
    case BL_TROPHY: v = 3; break;
    case BL_DURIAN: v = 50; break;
    case BL_MIMIC: case BL_FULL_BELLY: return d[0];
    case BL_ACCURSED: v = b ? b->counter : 2; break;
    case BL_REBIRTH: return std::string(d[0]) + std::to_string(n) + d[1] + std::to_string(n * 10) + d[2] + std::to_string(n * 10) + d[3];
    default: break;
    }
    return std::string(d[0]) + std::to_string(v) + d[1];
}
void extraPopup(const TrayX& e, float a, bool prev, bool next, float ox, float oy) {
    const float cx = 200 + ox, cy = 117 + oy, z = 0.95f, k = 0.27f; const u8 al = (u8)(255 * a);
    auto withA = [&](u32 col) { return (col & 0x00FFFFFF) | (u32)al << 24; };
    C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
    C2D_DrawImageAtRotated(img(g_sheet, spr::relic_popup), cx - 4.5f * k, cy + 29 * k, z, 0, &t, 1, 1);
    C2D_DrawImageAtRotated(extraImg(e, 2), cx, cy - 22, z + 0.003f, 0, &t, e.isBlight ? 0.8f : 1, e.isBlight ? 0.8f : 1);
    drawText(F_BOLD, e.isBlight ? spr::kBlights[e.id].name : spr::kRunMods[e.id].name, cx, cy - 92, z + 0.004f, withA(kCream), 1);
    drawText(F_SMALL, e.isBlight ? tr("Blight") : tr("Modifier"), cx, cy - 76, z + 0.004f, withA(e.isBlight ? kRed : kGold), 1);
    auto tl = layoutRich(extraDesc(e).c_str(), F_CARD, 140, kTipText); const float lh = ui::lineHeight(F_CARD) + 1;
    drawRuns(tl, F_CARD, cx, std::floor(cy + 40 - tl.size() * lh / 2), lh, z + 0.004f, a, 1, false);
    (void)prev; (void)next;
}
void blightRowTop() {                                                // AbstractPlayer.renderBlights: a row under the relics
    float x = kRowX; const float y = kRowY + 24, z = 0.33f + barZ;
    for (auto& b : g_rules.blights) {
        const TrayX e{true, (int)b.id};
        if (barMain && b.flash > 0) b.flash = std::max(0.0f, b.flash - 1.0f / 60);
        C2D_ImageTint o; C2D_PlainImageTint(&o, C(0, 0, 0, 84), 1);
        C2D_DrawImageAtRotated(extraImg(e, 1), x, y, z, 0, &o, 1, 1);
        C2D_DrawImageAtRotated(extraImg(e, 0), x, y, z + 0.0001f, 0, nullptr, 1, 1);
        if (b.flash > 0) {
            const float tmp = 4 * ease::exp10In(b.flash / 2);
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * std::min(1.0f, b.flash * 0.2f))), 0);
            additive(true); for (float q : {1.0f, 0.66f, 1.0f / 3}) C2D_DrawImageAtRotated(extraImg(e, 0), x, y, z + 0.0003f, 0, &t, 1 + tmp * q, 1 + tmp * q); additive(false);
        }
        if (b.counter > 0 || (b.id == BL_MAZE && b.counter == 0)) { char n[12]; std::snprintf(n, sizeof n, "%d", b.counter); drawText(F_TINY, n, x + 10, y + 2, z + 0.0004f, C(255, 255, 255), 2); }
        x += kRowStep;
    }
}
