// The event room (EventRoom + AbstractImageEvent / AbstractEvent with GenericEventDialog / RoomEventDialog, included
// by src/ui/proto.cpp after Screen).
//
// The original: a `?` room rolls EventHelper.roll first (src/core/rooms.cpp: a fight, a shop, a chest or an event);
// an event is AbstractDungeon.generateEvent on a copy of eventRng (src/core/events.cpp). An image event fades in its
// black panel, then its title (gold, on the panel's cloth ribbon) and its framed picture, then types its body a word
// every 0.02 s (#y #r #g #b #p colour a word, ~wavy~ and @shaky@ move it, NL breaks the line); its options are
// LargeDialogOptionButtons (enabledButton.png, grey when not hovered, white when hovered with a 15% additive copy;
// disabledButton.png with FIREBRICK text when disabled) that fade in by exp5In over 0.5 s, some showing a card or
// relic beside them on hover. EventBgParticles (two teal blobs, 10% a frame, 20 s each, slowly turning) drift behind.
// Room events (Dead Adventurer, Mushrooms) keep the room and the player, their text in the smudged RoomEventDialog
// panel. Effects: RainingGoldEffect (copper coins falling, bouncing, chiming), HealEffect, FlashAtkImgEffect on a hit,
// ShowCardAndObtainEffect (the card shown, then into the deck), spawnRelicAndObtain (the relic shown, then onto the
// bar), PurgeCardEffect (CARD_BURN), UpgradeShineEffect; ScreenShake where the event shakes it.
//
// Top screen: the panel over the dimmed room, the picture on the left in its white frame with the title's cloth
// ribbon pinned across its top edge, the body typed in the column on its right. The focused option's card or relic
// is held up over the picture (the picture dims under it), its tooltip under it.
// Touch screen: the picture again, blurred and dark, filling the screen as the ground under the options, the teal
// particles over it; the option buttons stacked and centred (three-sliced from the original art to two lines' height).
// A or a tap picks; the D-pad moves; disabled options can be focused but not picked.
// The two gremlin games: Match and Keep's twelve cards are dealt face down on the touch screen (the original's
// i % 4 / i % 3 grid), a turned card also shown large on the top screen; the Wheel of Change bounces in on the top
// screen in place of the panel and its spin button rises on the touch screen.
// Port motion (none in the original): the picture swings in; a hit flashes it red and shakes it; gold rains over
// both screens; a card leaving for the deck drops off the top screen and lands on the touch screen's deck icon.
struct EventRoomUi : RoomUi {
    Screen& s;
    explicit EventRoomUi(Screen& sc) : s(sc) {}
    EventRoomUi(Screen& sc, const char* k) : s(sc), key(k), forced(true) {}   // a set event (Neow's room)
    bool forced = false;
    bool neowDone = false, neowSaved = false;   // NeowEvent(true): a continued run after the blessing; the POST_NEOW save made
    bool noPotions() const override { return ev == WeMeetAgain; }   // WeMeetAgain: AbstractPotion.canUse refuses
    ~EventRoomUi() override { s.flyingSlots.clear(); if (art) g_cardArtFree.push_back(art); }   // freed between frames (flushCardArt)

    enum Ev { BigFish, Cleric, DeadAdventurer, GoldenIdol, GoldenWing, Goop, Liars, LivingWall, Mushrooms, ScrapOoze,
              ShiningLight, MatchKeep, GoldShrine, Transmog, Purifier, UpgradeShrine, Wheel, Blacksmith, Bonfire, FaceTrader,
              Fountain, Lab, Note, WeMeetAgain, WomanInBlue, Neow,
              Addict, BackToBasics, Beggar, DrugDealer, ForgottenAltar, Ghosts, Nest, Vampires,   // The City
              Library, CursedTome, Colosseum, MaskedBandits, Mausoleum,
              Designer, Duplicator, KnowingSkull, Nloth, Joust,          // the act-gated specials
              Falling, MindBloom, MoaiHead, Sphere, SensoryStone, RedMaskTomb, WindingHalls, SecretPortal,   // The Beyond
              Heart,                                                     // VictoryRoom: SpireHeart
              Unported };
    std::string key; Ev ev = Unported; const spr::EventText* tx = nullptr; C2D_SpriteSheet art = nullptr;
    bool roomEvent = false;                      // AbstractEvent: the room and the player, RoomEventDialog's panel
    int screen = 0;                              // the event's CUR_SCREEN / screenNum
    float t = 0, dialogT = 0;                    // the room's age; the dialog's (panel, title, picture fade in)
    bool dialogShown = true;                     // GenericEventDialog.show / hide
    bool dead = false; float deadT = 0;

    static float rnd(float a, float b) { return a + (b - a) * (std::rand() / (float)RAND_MAX); }
    static int rndi(int n) { return std::rand() % (n + 1); }
    static float backOut(float a) { const float c1 = 1.70158f, c3 = c1 + 1; float b = a - 1; return 1 + c3 * b * b * b + c1 * b * b; }
    const char* D(int i) const { return tx && i >= 0 && i < tx->nDesc ? tx->desc[i] : ""; }
    std::string O(int i) const { return tx && i >= 0 && i < tx->nOpt ? tx->opt[i] : ""; }
    static std::string num(int v) { return std::to_string(v); }
    Player& P() { return s.c->player; }

    // ======== the dialog: body words and option buttons
    struct Word { std::string s; u32 col; int fx; float x, y, a = 0, rise = 0; };   // fx 1 shaky (@), 2 wavy (~)
    std::vector<Word> words; size_t shown = 0; float wordT = 0, bodyLh = 14; ui::Font bodyF = F_BODY;
    std::string body;
    struct Opt { std::string text; bool disabled = false; const CardDef* card = nullptr; int cardUp = 0; const RelicDef* relic = nullptr; float lit = 0; };
    std::vector<Opt> opts; int focus = 0; float optT = 0; int pressed = -1;
    Card* preview = nullptr; const CardDef* previewDef = nullptr; int previewUp = 0;

    // the top screen's layout
    // the picture at 0.7 (106 px, its frame 108) under the bar on the left, the text in a wide column on its right, both
    // on a black fade from the top; the room shows below them
    static constexpr float kPicK = 0.7f;
    static constexpr float kImgCX = 64, kImgCY = 116;                  // the picture's middle: the ribbon clears the relic row (y 23-47)
    static constexpr float kImgBot = kImgCY + 155 * kPicK / 2;         // the frame's bottom edge
    static constexpr float kColX = 132, kColW = 256, kColY0 = 56, kColY1 = 214;
    static constexpr float kRoomColX = 30, kRoomColW = 340, kRoomColY0 = 56;   // a room event's text, over the room

    static u32 wordColor(char c) {
        switch (c) { case 'r': return kRed; case 'g': return kGreen; case 'b': return C(135, 206, 235); case 'y': return kGold;
                     case 'p': return C(238, 130, 238); default: return 0; }
    }
    void setBody(const std::string& b) {                                  // updateBodyText: typed afresh
        body = b; words.clear(); shown = 0; wordT = 0;
        size_t p = 0;
        while (p < b.size()) {
            size_t e = b.find(' ', p); if (e == std::string::npos) e = b.size();
            if (e > p) {
                std::string w = b.substr(p, e - p); u32 col = kCream; int fx = 0;
                if (w.size() > 2 && w[0] == '#') { if (u32 c = wordColor(w[1])) { col = c; w = w.substr(2); } }
                if (w.size() > 2 && w.front() == '@' && w.back() == '@') { fx = 1; w = w.substr(1, w.size() - 2); }
                else if (w.size() > 2 && w.front() == '~' && w.back() == '~') { fx = 2; w = w.substr(1, w.size() - 2); }
                else if (w.size() > 1 && w.front() == '~') { fx = 2; w = w.substr(1); }
                else if (w.size() > 1 && w.back() == '~') { fx = 2; w.pop_back(); }
                else if (w.size() > 2 && w.front() == '@' && w[w.size() - 2] == '@') { fx = 1; w = w.substr(1, w.size() - 3) + w.back(); }
                words.push_back({w, col, fx, 0, 0});
            }
            p = e + 1;
        }
        layoutBody();
    }
    void layoutBody() {
        const float colW = roomEvent ? kRoomColW : kColW, colH = roomEvent ? 120 : kColY1 - kColY0;
        for (ui::Font f : {F_BODY, F_SMALL, F_CARD}) {                    // the long bodies (Face Trader's) step down
            bodyF = f; bodyLh = ui::lineHeight(f) + (f == F_CARD ? 2 : 1);
            const float gap = textWidth(f, " ");
            float x = 0; int line = 0;
            for (Word& w : words) {
                if (w.s == "NL") { line++; x = 0; w.x = -1; continue; }
                float ww = textWidth(f, w.s.c_str());
                if (x > 0 && x + ww > colW) { line++; x = 0; }
                w.x = x; w.y = line * bodyLh; x += ww + gap;
            }
            if ((line + 1) * bodyLh <= colH) break;
        }
    }
    void setOpts(std::vector<Opt> o) { opts = std::move(o); focus = 0; optT = 0.5f; pressed = -1; for (int i = 0; i < (int)opts.size(); i++) if (!opts[i].disabled) { focus = i; break; } }
    Opt opt(const std::string& text, bool disabled = false) { Opt o; o.text = text; o.disabled = disabled; return o; }
    Opt cardOpt(const std::string& text, const char* cardId, bool disabled = false, int up = 0) { Opt o = opt(text, disabled); o.card = findCardDef(cardId); o.cardUp = up; return o; }
    // The language changed on this page: its lines are the event's own texts, names and numbers strung together, so each
    // is read again, longest piece first, in the new one
    std::vector<std::pair<std::string, const char* const*>> pieces;
    void langWas() override {
        pieces.clear(); if (!tx) return;
        auto add = [&](const char* const* p) { if (*p && **p) pieces.push_back({*p, p}); };
        for (int i = 0; i < tx->nDesc; i++) add(&tx->desc[i]);
        for (int i = 0; i < tx->nOpt; i++) add(&tx->opt[i]);
        for (auto& e : spr::kCardDescs) add(&e.name);
        for (auto& e : spr::kRelicText) add(&e.name);
        for (auto& e : spr::kPotionText) add(&e.name);
    }
    std::string again(const std::string& s) const {
        std::string out;
        for (size_t i = 0; i < s.size();) {
            const std::pair<std::string, const char* const*>* best = nullptr;
            for (auto& p : pieces) if ((!best || p.first.size() > best->first.size()) && !s.compare(i, p.first.size(), p.first)) best = &p;
            if (best) { out += *best->second; i += best->first.size(); } else out += s[i++];
        }
        return out;
    }
    void langNow() override {
        if (pieces.empty()) return;
        const bool typed = shown >= words.size();
        setBody(again(body)); if (typed) { shown = words.size(); for (Word& w : words) w.a = w.rise = 1; }
        for (Opt& o : opts) o.text = again(o.text);
        pieces.clear(); pieces.shrink_to_fit();
    }
    void leaveOpt(const std::string& label) { setOpts({opt(label)}); }

    // ======== effects
    struct Coin { float x, y, vx, vy, rot, av, landY, bounceY, bounceX; bool bounces, bounced, top; int spr; float life; };
    struct Spark { float x, y, vx, vy, life, dur, size; u32 col; bool top; };
    struct Num { float x, y, vy, life; std::string s; u32 col; };
    struct Blob { int spr; float rot, av, off, scale, dur, a; u8 g; bool top; };
    // ShowCardAndObtainEffect / ShowCardBriefly; tx >= 0: ShowCardBrieflyEffect(card, x, y), flying from the middle to (tx, ty)
    struct Shown { Card* c = nullptr; float t = -1; bool obtain = true; float x = 200, y = 120, tx = -1, ty = 120, w = 110; };
    struct RelicFly { const RelicDef* d; float t; int slot; };
    std::vector<Coin> coins; std::vector<Spark> sparks; std::vector<Num> nums; std::vector<Blob> blobs;
    std::vector<Shown> showns; std::vector<RelicFly> relicFlies; std::vector<std::pair<float, float>> landings;   // deck-icon landings (x, t)
    int goldLeft = 0, goldMin = 1, goldMax = 7; float goldT = 0;
    float hitT = 0, healT = 0, burnT = -1, shineT = -1; Card* burn = nullptr; Card* shine = nullptr;

    void rainGold(int amount) {                                          // RainingGoldEffect: 1-7 (3-18 from 100) a burst
        goldLeft += amount; goldMin = amount < 100 ? 1 : 3; goldMax = amount < 100 ? 7 : 18; goldT = 0;
    }
    void gainGold(int n) { if (s.goldBlocked()) return; P().gold += n; rainGold(n); s.onGoldGained(); }   // Ectoplasm: none comes in
    void loseGold(int n) { P().gold = std::max(0, P().gold - n); sfx::play("EVENT_PURCHASE"); }   // AbstractPlayer.loseGold
    void heal(int n) {                                                   // AbstractCreature.heal + HealEffect
        if (s.healBlocked()) return;                                     // Mark of the Bloom.onPlayerHeal: 0
        int before = P().currentHealth;
        P().currentHealth = std::min(P().maxHealth, P().currentHealth + Screen::healed(n));
        int got = P().currentHealth - before; if (got <= 0) return;
        s.healSfx();
        nums.push_back({kImgCX, kImgCY - 20, -40, 1.2f, "+" + num(got), kGreen}); healT = 1;
        for (int i = 0; i < 18; i++) sparks.push_back({kImgCX + rnd(-70, 70), kImgCY + rnd(-40, 70), 0, -rnd(30, 90), 0, rnd(0.6f, 1.3f), rnd(1.5f, 2.5f), C(127, 255, 60), true});
        for (auto& e : sparks) if (e.life == 0) e.life = e.dur;
    }
    void damage(int n, const char* snd = "ATTACK_FIRE") {                // AbstractPlayer.damage outside a fight: no block
        if (n <= 0) return;
        P().currentHealth = std::max(0, P().currentHealth - n);
        if (snd) sfx::play(snd);
        nums.push_back({kImgCX, kImgCY - 10, -30, 1.2f, num(n), kRed}); hitT = 1;
        s.screenShake(n < 5 ? 20 : n < 20 ? 50 : 100);                 // StrikeEffect, by the damage
        if (P().currentHealth <= 0) { dead = true; deadT = 0; }
    }
    void loseMaxHp(int n) { n = -modMaxHp(-n); if (n <= 0) { if (n < 0) { raiseMaxHp(P().maxHealth, P().currentHealth, -n); healT = 1; s.healSfx(); } return; }
                            P().maxHealth = std::max(1, P().maxHealth - n); P().currentHealth = std::min(P().currentHealth, P().maxHealth); hitT = 1;
                            nums.push_back({kImgCX, kImgCY - 10, -30, 1.2f, "-" + num(n) + " " + tr("Max HP"), kRed}); }
    void gainMaxHp(int n) { if (Screen::fullBelly()) return; n = modMaxHp(n); if (n <= 0) { raiseMaxHp(P().maxHealth, P().currentHealth, n); return; } P().maxHealth += n; P().currentHealth += n; healT = 1; s.healSfx();
                            nums.push_back({kImgCX, kImgCY - 20, -40, 1.2f, "+" + num(n) + " " + tr("Max HP"), kGreen}); }
    // ShowCardAndObtainEffect: the card into the master deck at once, shown in the middle, then down into the deck
    void obtainCard(const CardDef* d, int up = 0) {
        if (!d) return;
        Card* k = s.c->makeCard(d, up);
        if (!s.cardObtain(d, k)) return;                                 // Omamori: the curse never shows
        s.deckAdd(d, k);
        showns.push_back({k, 0, true, spawnX(true)});
        s.cardPoof(showns.back().x, 120, 0.825f);                         // CardPoofEffect at its spot, under the card
    }   // CARD_OBTAIN comes with its soul, 2 s on (tick)
    void showBriefly(Card* k) { showns.push_back({k, 0, false, spawnX(false)}); }
    // identifySpawnLocation: by the effects of its kind still showing, the middle, then a card and 30 px padding left,
    // right, two out; past five anywhere
    float spawnX(bool obtain) const {
        int n = 0; for (auto& h : showns) if (h.obtain == obtain) n++;
        static const float kSlot[5] = {0, -1, 1, -2, 2};
        return n < 5 ? 200 + kSlot[n] * (110 + 30 * kGame * 110 / 72) : rnd(60, 340);
    }
    void obtainRelic(const RelicDef* d) {                                // spawnRelicAndObtain: shown, then onto the bar
        if (!d) return;
        s.obtainRelic(d); sfx::play(d->landing);
        relicFlies.push_back({d, 0, (int)s.run.relics.size() - 1});
        s.smokePuff(200, 120, 0.985f);                                   // spawn(): SmokePuffEffect where it appears
    }
    // master deck changes
    void removeCard(int d, bool burnIt = true) {                         // masterDeck.removeCard (+ PurgeCardEffect)
        if (d < 0 || d >= (int)s.c->masterDeck.size()) return;
        Card* k = s.c->masterDeck[d];
        if (burnIt) { burn = k; burnT = 2; sfx::play("CARD_BURN"); }
        s.c->masterDeck.erase(s.c->masterDeck.begin() + d); s.run.deck.erase(s.run.deck.begin() + d);
        if (!std::strcmp(k->def->id, "Parasite")) { loseMaxHp(3); sfx::play("BLOOD_SWISH"); }   // Parasite.onRemoveFromMasterDeck
    }
    void upgradeCard(int d) {                                            // upgrade + ShowCardBriefly + UpgradeShineEffect
        Card* k = s.c->masterDeck[d];
        k->upgrade(); s.run.deck[d].upgraded++;
        k->damage = k->baseDamage; k->block = k->baseBlock; k->magicNumber = k->baseMagicNumber;
        shine = k; shineT = 0; s.upgradeShine(200, 120);                 // UpgradeShineEffect at the middle
    }
    void loseRelic(const char* id) {                                     // AbstractPlayer.loseRelic: off the bar and the fight's list
        for (size_t i = 0; i < s.run.relics.size(); i++) if (!std::strcmp(s.run.relics[i].def->id, id)) {
            if (s.c) { auto& cr = s.c->relics; auto it = std::find(cr.begin(), cr.end(), s.run.relics[i].def);
                if (it != cr.end()) { const size_t k = it - cr.begin(); cr.erase(it); s.c->relicCounter.erase(s.c->relicCounter.begin() + k); s.c->relicState.erase(s.c->relicState.begin() + k); } }
            s.run.relics.erase(s.run.relics.begin() + i); return;
        }
    }
    std::vector<int> purgeable() const { return s.purgeableDeck(); }     // getPurgeableCards (bottled cards stay)
    std::vector<int> upgradable() const {
        std::vector<int> v;
        for (int i = 0; i < (int)s.c->masterDeck.size(); i++) if (Screen::canPreviewUpgrade(s.c->masterDeck[i])) v.push_back(i);
        return v;
    }
    bool hasUpgradable() const { return !upgradable().empty(); }
    void grid(const std::string& tip, std::vector<int> offer, bool forUpgrade, std::function<void(int)> done) {
        Screen::GridSel g; g.tip = tip; g.offer = std::move(offer); g.forUpgrade = forUpgrade; g.canCancel = false;
        g.done = [done](const std::vector<int>& p) { if (!p.empty()) done(p[0]); };
        s.openGridSelect(g);
    }
    RelicTier relicTier() { return returnRandomRelicTier(s.run.relicRng); }
    const RelicDef* screenlessRelic(RelicTier tier) {                    // returnRandomScreenlessRelic
        for (;;) {
            const RelicDef* d = returnRandomRelic(s.run.relicPools, tier, s.spawnContext());
            if (!d) return nullptr;
            if (std::strcmp(d->id, "Bottled Flame") && std::strcmp(d->id, "Bottled Lightning") && std::strcmp(d->id, "Bottled Tornado") && std::strcmp(d->id, "Whetstone")) return d;
        }
    }
    bool hasRelic(const char* id) const { for (auto& r : s.run.relics) if (!std::strcmp(r.def->id, id)) return true; return false; }
    void leave() { s.proceed(false); }                                   // openMap
    void fight(const char* encounter, std::vector<Screen::RwItem> rewards, bool elite = false) {   // enterCombat: the event's monsters
        Screen& sc = s;                                                  // (startFight frees this room: nothing of it after)
        sc.run.hp = P().currentHealth; sc.run.maxHp = P().maxHealth; sc.run.gold = P().gold;
        sc.eventFight = true; sc.eventRw = std::move(rewards);
        sc.startFight(encounter, RoomKind::Monster);
        if (elite && sc.c) sc.c->eliteRoom = true;                       // room.eliteTrigger (the relics that read it)
    }
    void rewards(std::vector<Screen::RwItem> items) { s.openEventRewards(items); }
    Screen::RwItem goldReward(int g) { Screen::RwItem r; r.type = Screen::RwItem::Gold; r.gold = g; r.bonus = s.goldBonus(g); return r; }
    static Screen::RwItem relicReward(const RelicDef* d) { Screen::RwItem r; r.type = Screen::RwItem::Relic; r.relic = d; return r; }
    static Screen::RwItem potionReward(const PotionDef* p) { Screen::RwItem r; r.type = Screen::RwItem::Potion; r.pot = p; return r; }
    const PotionDef* randomPotion() { return getRandomPotion(s.potionRng); }   // PotionHelper.getRandomPotion

    // ======== entering
    void enter() override {
        s.beginRoomless(RoomType::Event);
        if (!forced) {   // EventRoom.onPlayerEntry: generateEvent on a copy of eventRng
            EventPickContext x; x.floorNum = s.floorNum(); x.gold = P().gold; x.hp = P().currentHealth; x.maxHp = P().maxHealth;
            x.relicCount = (int)s.run.relics.size(); x.hasGoldenIdol = hasRelic("Golden Idol"); x.dungeon = s.dungeonId(); x.playtime = s.run.playtime; x.pastHalfMap = s.mapCurY > MAP_HEIGHT / 2;
            for (Card* k : s.c->masterDeck) if (k->type == CardType::Curse && std::strcmp(k->def->id, "Necronomicurse") && std::strcmp(k->def->id, "CurseOfTheBell") && std::strcmp(k->def->id, "AscendersBane")) x.cursed = true;
            StsRandom rng = s.run.eventRng;
            key = s.forceEvent.empty() ? generateEvent(s.run.events, rng, x) : s.forceEvent; s.forceEvent.clear();
            if (!s.run.path.empty()) s.run.path.back().event = key;
#if defined(STS3DS_DEVFILE)
            if (!dev::event.empty()) key = dev::event;
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_EVENTFILE)
#define STS3DS_STR2(x) #x
#define STS3DS_STR(x) STS3DS_STR2(x)
            for (auto& e : spr::kEventTexts) {                          // dev: `make event=Big_Fish`
                std::string f; for (const char* p = e.key; *p; p++) f += std::isalnum((unsigned char)*p) ? *p : '_';
                if (f == STS3DS_STR(STS3DS_EVENTFILE)) key = e.key;
            }
#endif
        }
        static const std::pair<const char*, Ev> kIds[] = {
            {"Big Fish", BigFish}, {"The Cleric", Cleric}, {"Dead Adventurer", DeadAdventurer}, {"Golden Idol", GoldenIdol},
            {"Golden Wing", GoldenWing}, {"World of Goop", Goop}, {"Liars Game", Liars}, {"Living Wall", LivingWall},
            {"Mushrooms", Mushrooms}, {"Scrap Ooze", ScrapOoze}, {"Shining Light", ShiningLight}, {"Match and Keep!", MatchKeep},
            {"Golden Shrine", GoldShrine}, {"Transmorgrifier", Transmog}, {"Purifier", Purifier}, {"Upgrade Shrine", UpgradeShrine},
            {"Wheel of Change", Wheel}, {"Accursed Blacksmith", Blacksmith}, {"Bonfire Elementals", Bonfire}, {"FaceTrader", FaceTrader},
            {"Fountain of Cleansing", Fountain}, {"Lab", Lab}, {"NoteForYourself", Note}, {"WeMeetAgain", WeMeetAgain},
            {"The Woman in Blue", WomanInBlue}, {"Neow", Neow},
            {"Addict", Addict}, {"Back to Basics", BackToBasics}, {"Beggar", Beggar}, {"Drug Dealer", DrugDealer},
            {"Forgotten Altar", ForgottenAltar}, {"Ghosts", Ghosts}, {"Nest", Nest}, {"Vampires", Vampires},
            {"The Library", Library}, {"Cursed Tome", CursedTome}, {"Colosseum", Colosseum}, {"Masked Bandits", MaskedBandits},
            {"The Mausoleum", Mausoleum}, {"Designer", Designer}, {"Duplicator", Duplicator},
            {"Knowing Skull", KnowingSkull}, {"N'loth", Nloth}, {"The Joust", Joust},
            {"Falling", Falling}, {"MindBloom", MindBloom}, {"The Moai Head", MoaiHead}, {"Mysterious Sphere", Sphere},
            {"SensoryStone", SensoryStone}, {"Tomb of Lord Red Mask", RedMaskTomb}, {"Winding Halls", WindingHalls},
            {"SecretPortal", SecretPortal}, {"Spire Heart", Heart}};
        for (auto& e : kIds) if (key == e.first) ev = e.second;
        for (auto& e : spr::kEventTexts) if (key == e.key) tx = &e;
        roomEvent = ev == DeadAdventurer || ev == Mushrooms || ev == Neow || ev == MaskedBandits || ev == Sphere || ev == Heart;
        {   // romfs:/events/<key>.t3x (the key with anything but letters and digits as '_')
            std::string path = "romfs:/events/";
            for (char ch : key) path += std::isalnum((unsigned char)ch) ? ch : '_';
            art = C2D_SpriteSheetLoad((path + ".t3x").c_str());
        }
        begin();
    }
    // the constructors and onEnterRoom: the first body and options, the ambience
    int healAmt = 0, goldAmt = 0, dmgAmt = 0, maxHpAmt = 0, cost = 0, chance = 0, enemy = 0;
    int fallIdx[3] = {-1, -1, -1};                                       // Falling: the skill, power and attack picked
    // CardHelper.returnCardOfType: the deck's cards of the type (no bottled card), one taken on the rng
    int cardOfType(CardType t, StsRandom& rng) {
        std::vector<int> v;
        for (int i = 0; i < (int)s.c->masterDeck.size() && i < (int)s.run.deck.size(); i++)
            if (s.c->masterDeck[i]->type == t && !s.run.deck[i].bottle) v.push_back(i);
        return v.empty() ? -1 : v[rng.random((int32_t)v.size() - 1)];
    }
    static std::string redWords(const std::string& n) {                  // FontHelper.colorString(name, "r")
        std::string o; size_t p = 0;
        while (p < n.size()) { size_t e = n.find(' ', p); if (e == std::string::npos) e = n.size(); o += (o.empty() ? "#r" : " #r") + n.substr(p, e - p); p = e + 1; }
        return o;
    }
    // getColorlessRewardCards: 3 (the relics' changeNumberOfCardsInReward), each RARE or UNCOMMON on cardRng
    // (colorlessRareChance 0.3); a rare resets the blizzard; a repeated card is drawn again
    Screen::RwItem colorlessReward() {
        Screen::RwItem it; it.type = Screen::RwItem::Cards;
        std::vector<const CardDef*> got;
        const int n = s.rewardCardCount();
        for (int i = 0; i < n; i++) {
            const bool rare = s.run.cardRng.randomBoolean(0.3f);
            const CardRarity r = rare ? CardRarity::Rare : CardRarity::Uncommon;
            const CardDef* d = colorlessCardFromPool(r, s.run.cardRng);
            if (rare) s.run.blizz = 5;                                   // cardBlizzStartOffset
            for (int g = 0; d && std::find(got.begin(), got.end(), d) != got.end() && g < 1000; g++) d = colorlessCardFromPool(r, s.run.cardRng);
            if (d) got.push_back(d);
        }
        for (auto* d : got) it.cards.push_back(s.offerCard(d, false));
        return it;
    }
    std::vector<std::string> deadRewards; const PotionDef* potionOpt = nullptr; int potionSlot = -1; int cardOptIdx = -1;
    const CardDef* noteCard = nullptr; int noteUp = 0;
    int picIdx = 0;                                                      // the sheet image shown (Beggar's cleric: 2)
    bool resumed = false;
    const RelicDef* nlothPick[2] = {nullptr, nullptr};                   // N'loth's two asks
    int skullCost[3] = {6, 6, 6};                                        // Knowing Skull: potion, gold, card
    bool betFor = false, ownerWins = false; float joustT = 0; int clangs = 0;   // The Joust                                                // back from the event's first fight (Colosseum.reopen)
    bool a15() const { return s.run.asc >= 15; }                          // Unfavorable Events
    static int part(int maxHp, float k) { return (int)std::floor(maxHp * k + 0.5f); }   // MathUtils.round
    void begin() {
        const int maxHp = P().maxHealth, gold = P().gold;
        StsRandom& misc = s.rngs.miscRng;
        switch (ev) {
        // ---- The Beyond
        case Falling: {                                                  // setCards: a skill, a power, an attack (miscRng)
            fallIdx[0] = cardOfType(CardType::Skill, misc); fallIdx[1] = cardOfType(CardType::Power, misc); fallIdx[2] = cardOfType(CardType::Attack, misc);
            setBody(D(0)); setOpts({opt(O(0))});
            sfx::play("EVENT_FALLING");
            break; }
        case MindBloom:
            setBody(D(0));
            setOpts({opt(O(0)), opt(O(3)), s.floorNum() % 50 <= 40 ? cardOpt(O(1), "Normality") : cardOpt(O(2), "Doubt")});
            break;
        case MoaiHead: {
            const bool idol = hasRelic("Golden Idol");
            maxHpAmt = part(maxHp, a15() ? 0.18f : 0.125f);
            setBody(D(0)); setOpts({opt(O(0) + num(maxHpAmt) + O(1)), opt(idol ? O(2) : O(3), !idol), opt(O(4))});
            break; }
        case Sphere:
            setBody(D(0)); setOpts({opt(O(0)), opt(O(1))});
            break;
        case SensoryStone:
            setBody(D(0)); setOpts({opt(O(5))});
            sfx::play("EVENT_SENSORY");
            break;
        case RedMaskTomb: {
            setBody(D(0));
            if (hasRelic("Red Mask")) setOpts({opt(O(0)), opt(O(4))});
            else { Opt r = opt(O(2) + num(gold) + O(3)); r.relic = findRelicDef("Red Mask"); setOpts({opt(O(1), true), r, opt(O(4))}); }
            break; }
        case WindingHalls:
            dmgAmt = part(maxHp, a15() ? 0.18f : 0.125f);
            healAmt = part(maxHp, a15() ? 0.2f : 0.25f);
            maxHpAmt = (int)std::floor(maxHp * 0.05f + 0.5f);
            setBody(D(0)); setOpts({opt(O(0))});
            sfx::play("EVENT_WINDING");
            break;
        case SecretPortal:
            setBody(D(0)); setOpts({opt(O(0)), opt(O(1))});
            sfx::play("EVENT_PORTAL");
            break;
        case Heart: heartBegin(); break;
        // ---- The City
        case Addict:
            setBody(D(0));
            setOpts({gold >= 85 ? opt(O(0) + "85" + O(1), gold < 85) : opt(O(2) + "85" + O(3), true), cardOpt(O(4), "Shame"), opt(O(5))});
            break;
        case BackToBasics:
            setBody(D(0)); setOpts({opt(O(0)), opt(O(1))});
            sfx::play("EVENT_ANCIENT");                                 // onEnterRoom (AMBIANCE_ON)
            break;
        case Beggar:
            setBody(D(0));
            setOpts({gold >= 75 ? opt(O(0) + "75" + O(1), gold < 75) : opt(O(2) + "75" + O(3), true), opt(O(5))});
            break;
        case DrugDealer: {
            Opt r = opt(O(2)); r.relic = findRelicDef("MutagenicStrength");
            setBody(D(0));
            setOpts({cardOpt(O(0), "J.A.X."), purgeable().size() >= 2 ? opt(O(1)) : opt(O(4), true), r});
            break; }
        case ForgottenAltar: {
            const bool idol = hasRelic("Golden Idol");
            dmgAmt = part(maxHp, a15() ? 0.35f : 0.25f);
            Opt o = opt(idol ? O(0) : O(1), !idol); o.relic = findRelicDef("Bloody Idol");
            setBody(D(0));
            setOpts({o, opt(O(2) + "5" + O(3) + num(dmgAmt) + O(4)), cardOpt(O(6), "Decay")});
            sfx::play("EVENT_FORGOTTEN");
            break; }
        case Ghosts:
            maxHpAmt = (int)std::ceil(maxHp * 0.5f);                    // MathUtils.ceil(maxHealth * 0.5), at most maxHealth - 1
            if (maxHpAmt >= maxHp) maxHpAmt = maxHp - 1;
            setBody(D(0));
            setOpts({cardOpt((a15() ? O(3) : O(0)) + num(maxHpAmt) + O(1), "Ghostly"), opt(O(2))});
            sfx::play("EVENT_GHOSTS");
            break;
        case Library:
            healAmt = part(maxHp, a15() ? 0.2f : 0.33f);
            setBody(D(0)); setOpts({opt(O(0)), opt(O(1) + num(healAmt) + O(2))});
            break;
        case CursedTome:
            dmgAmt = a15() ? 15 : 10;                                     // finalDmg
            setBody(D(0)); setOpts({opt(O(0)), opt(O(7))});
            break;
        case Colosseum:
            if (resumed) {                                               // reopen: the slavers beaten
                setBody(D(4)); setOpts({opt(O(2)), opt(O(3))}); screen = 2;
            } else { setBody(D(0)); setOpts({opt(O(0))}); }
            break;
        case Designer:                                                   // adjustmentUpgradesOne, cleanUpRemovesCards: miscRng
            chance = misc.randomBoolean(); enemy = misc.randomBoolean();
            setBody(D(0)); setOpts({opt(O(0))});
            break;
        case Duplicator:
            setBody(D(0)); setOpts({opt(O(0)), opt(O(1))}); music::playTempBGM("SHRINE");
            break;
        case KnowingSkull:
            setBody(D(0)); setOpts({opt(O(0))}); sfx::play("EVENT_SKULL");
            break;
        case Nloth: {
            std::vector<const RelicDef*> r; for (auto& o : s.run.relics) r.push_back(o.def);
            misc.shuffleLikeCardGroup(r.data(), (int)r.size());          // Collections.shuffle(relics, new Random(miscRng.randomLong()))
            nlothPick[0] = r.size() > 0 ? r[0] : nullptr; nlothPick[1] = r.size() > 1 ? r[1] : nullptr;
            auto ask = [&](const RelicDef* d) {
                const spr::RelicText* t = d ? s.relicText(d) : nullptr;
                Opt o = opt(O(0) + std::string(t ? t->name : (d ? d->id : "")) + O(1)); o.relic = findRelicDef("Nloth's Gift"); return o;
            };
            setBody(D(0)); setOpts({ask(nlothPick[0]), ask(nlothPick[1]), opt(O(2))});
            sfx::play("EVENT_SERPENT");
            break; }
        case Joust:
            setBody(D(0)); setOpts({opt(O(0))});
            break;
        case Mausoleum:
            setBody(D(0)); setOpts({cardOpt(O(0) + (a15() ? "100" : "50") + O(1), "Writhe"), opt(O(2))});
            sfx::play("EVENT_GHOSTS");
            break;
        case MaskedBandits:
            setBody(D(4)); setOpts({opt(O(0)), opt(O(1))});
            break;
        case Nest:
            goldAmt = a15() ? 50 : 99;
            setBody(D(0)); setOpts({opt(O(5))});
            break;
        case Vampires: {
            maxHpAmt = (int)std::ceil(maxHp * 0.3f);
            if (maxHpAmt >= maxHp) maxHpAmt = maxHp - 1;
            chance = hasRelic("Blood Vial");
            setBody(D(s.chr().vampireText));                             // player.getVampireText()
            std::vector<Opt> o = {cardOpt(O(0) + num(maxHpAmt) + O(1), "Bite")};
            if (chance) { const spr::RelicText* rt = s.relicText(findRelicDef("Blood Vial")); o.push_back(cardOpt(O(3) + std::string(rt ? rt->name : "Blood Vial") + O(4), "Bite")); }
            o.push_back(opt(O(2)));
            setOpts(o);
            break; }
        case BigFish:
            healAmt = maxHp / 3; maxHpAmt = 5;
            setBody(D(0));
            setOpts({opt(O(0) + num(healAmt) + O(1)), opt(O(2) + num(maxHpAmt) + O(3)), cardOpt(O(4), "Regret")});
            break;
        case Cleric:
            cost = a15() ? 75 : 50;                                      // purifyCost
            healAmt = (int)(maxHp * 0.25f);
            setBody(D(0));
            setOpts({gold >= 35 ? opt(O(0) + num(healAmt) + O(8), gold < 35) : opt(O(1) + "35" + O(2), true),
                     gold >= 50 ? opt(O(3) + num(cost) + O(4), gold < cost) : opt(O(5), true), opt(O(6))});
            break;
        case DeadAdventurer: {
            std::vector<std::string> r = {"GOLD", "NOTHING", "RELIC"};
            misc.shuffleLikeCardGroup(r.data(), (int)r.size());          // Collections.shuffle(rewards, new Random(miscRng.randomLong()))
            deadRewards = r;
            chance = a15() ? 35 : 25; enemy = misc.random(0, 2);
            setBody(std::string(D(2)) + D(enemy == 0 ? 3 : enemy == 1 ? 4 : 5) + D(6));
            setOpts({opt(O(0) + num(chance) + O(4)), opt(O(1))});
            break; }
        case GoldenIdol: {
            dmgAmt = (int)(maxHp * (a15() ? 0.35f : 0.25f)); maxHpAmt = std::max(1, (int)(maxHp * (a15() ? 0.1f : 0.08f)));
            Opt o = opt(O(0)); o.relic = findRelicDef("Golden Idol");
            setBody(D(0)); setOpts({o, opt(O(1))});
            sfx::play("EVENT_GOLDEN");
            break; }
        case GoldenWing: {
            dmgAmt = 7;
            bool canAttack = false;                                       // CardHelper.hasCardWithXDamage(10)
            for (Card* k : s.c->masterDeck) if (k->type == CardType::Attack && k->baseDamage >= 10) canAttack = true;
            chance = canAttack;
            setBody(D(0));
            setOpts({opt(O(0) + num(dmgAmt) + O(1)), canAttack ? opt(O(2) + "50" + O(3) + "80" + O(4)) : opt(O(5) + "10" + O(6), true), opt(O(7))});
            break; }
        case Goop:
            goldAmt = 75; dmgAmt = 11;
            cost = std::min((int)(a15() ? misc.random(35, 75) : misc.random(20, 50)), gold);
            setBody(D(0)); setOpts({opt(O(0) + num(goldAmt) + O(1) + num(dmgAmt) + O(2)), opt(O(3) + num(cost) + O(4))});
            sfx::play("EVENT_SPIRITS");
            break;
        case Liars:
            goldAmt = a15() ? 150 : 175;
            setBody(D(0)); setOpts({cardOpt(O(0) + num(goldAmt) + O(1), "Doubt"), opt(O(2))});
            sfx::play("EVENT_SERPENT");
            break;
        case LivingWall:
            setBody(D(0));
            setOpts({opt(O(0)), opt(O(1)), hasUpgradable() ? opt(O(2)) : opt(O(7), true)});
            sfx::play("EVENT_LIVING_WALL");
            break;
        case Mushrooms:
            healAmt = (int)(maxHp * 0.25f);
            setBody(D(2)); setOpts({opt(O(0)), cardOpt(O(1) + num(healAmt) + O(2), "Parasite")});
            break;
        case ScrapOoze:
            dmgAmt = a15() ? 5 : 3; chance = 25;
            setBody(D(0)); setOpts({opt(O(0) + num(dmgAmt) + O(1) + num(chance) + O(2)), opt(O(3))});
            sfx::play("EVENT_OOZE");
            break;
        case ShiningLight:
            dmgAmt = part(maxHp, a15() ? 0.3f : 0.2f);
            setBody(D(0));
            setOpts({hasUpgradable() ? opt(O(0) + num(dmgAmt) + O(1)) : opt(O(3), true), opt(O(2))});
            sfx::play("EVENT_SHINING");
            break;
        case MatchKeep: setBody(D(2)); setOpts({opt(O(0))}); dealMatch(); break;
        case GoldShrine:
            goldAmt = a15() ? 50 : 100;
            setBody(D(0)); setOpts({opt(O(0) + num(goldAmt) + O(1)), cardOpt(O(2), "Regret"), opt(O(3))});
            music::playTempBGM("SHRINE");
            break;
        case Transmog: case Purifier: setBody(D(0)); setOpts({opt(O(0)), opt(O(1))}); music::playTempBGM("SHRINE"); break;
        case UpgradeShrine:
            setBody(D(0)); setOpts({hasUpgradable() ? opt(O(0)) : opt(O(3), true), opt(O(1))});
            music::playTempBGM("SHRINE");
            break;
        case Wheel: goldAmt = 100; setBody(D(0)); setOpts({opt(O(0))}); break;
        case Blacksmith: {
            setBody(D(0));
            Opt rum = cardOpt(O(1), "Pain"); rum.relic = findRelicDef("WarpedTongs");
            setOpts({hasUpgradable() ? opt(O(0)) : opt(O(4), true), rum, opt(O(2))});
            sfx::play("EVENT_FORGE");
            break; }
        case Bonfire: setBody(D(0)); setOpts({opt(O(0))}); sfx::play("EVENT_GOOP"); break;
        case FaceTrader:
            goldAmt = a15() ? 50 : 75; dmgAmt = std::max(1, maxHp / 10);
            setBody(D(0)); setOpts({opt(O(4))});
            break;
        case Fountain: setBody(D(0)); setOpts({opt(O(0)), opt(O(1))}); music::playTempBGM("SHRINE"); sfx::play("EVENT_FOUNTAIN"); break;
        case Lab: setBody(D(0)); setOpts({opt(O(0))}); sfx::play("EVENT_LAB"); break;
        case Neow: neowBegin(); break;
        case Note:
            noteCard = findCardDef(note::card(noteUp).c_str());          // initializeObtainCard: what the last run left, else Iron Wave
            if (!noteCard) { noteCard = findCardDef("Iron Wave"); noteUp = 0; }
            setBody(D(0)); setOpts({opt(O(0))});
            break;
        case WeMeetAgain: {
            std::vector<int> owned; for (int i = 0; i < s.potSlots(); i++) if (s.potions[i]) owned.push_back(i);
            if (!owned.empty()) { misc.shuffleLikeCardGroup(owned.data(), (int)owned.size()); potionSlot = owned[0]; potionOpt = s.potions[potionSlot]; }
            goldAmt = gold < 50 ? 0 : gold > 150 ? misc.random(50, 150) : misc.random(50, gold);
            std::vector<int> cards;
            for (int i = 0; i < (int)s.c->masterDeck.size(); i++) { Card* k = s.c->masterDeck[i]; if (k->def->rarity != CardRarity::Basic && k->type != CardType::Curse) cards.push_back(i); }
            if (!cards.empty()) { misc.shuffleLikeCardGroup(cards.data(), (int)cards.size()); cardOptIdx = cards[0]; }
            const PotionText* pt = potionText(potionOpt);
            std::vector<Opt> o;
            if (potionOpt) { std::string nm; std::string pn = pt ? pt->name : potionOpt->id; size_t p = 0;   // FontHelper.colorString(name, "r")
                             while (p < pn.size()) { size_t e = pn.find(' ', p); if (e == std::string::npos) e = pn.size(); nm += (nm.empty() ? "#r" : " #r") + pn.substr(p, e - p); p = e + 1; }
                             o.push_back(opt(O(0) + nm + O(6))); } else o.push_back(opt(O(1), true));
            o.push_back(goldAmt ? opt(O(2) + num(goldAmt) + O(9) + O(6)) : opt(O(3), true));
            if (cardOptIdx >= 0) { Card* k = s.c->masterDeck[cardOptIdx]; Opt c = opt(O(4) + std::string(cardName(k)) + O(6)); c.card = k->def; c.cardUp = k->timesUpgraded; o.push_back(c); }
            else o.push_back(opt(O(5), true));
            o.push_back(opt(O(7)));
            setBody(D(0)); setOpts(o);
            break; }
        case WomanInBlue:
            setBody(D(0));
            setOpts({opt(O(0) + "20" + O(3), gold < 20), opt(O(1) + "30" + O(3), gold < 30), opt(O(2) + "40" + O(3), gold < 40),
                     a15() ? opt(O(5) + num((int)std::ceil(maxHp * 0.05f)) + O(6)) : opt(O(4))});
            break;
        default:
            setBody(std::string("This event is not ported yet. NL ") + (tx ? tx->name : key.c_str()));
            setOpts({opt(spr::kEventTexts[0].key ? "[Leave]" : "[Leave]")});
            break;
        }
    }

    // ======== choosing (buttonEffect)
    void choose(int b) {
        if (b < 0 || b >= (int)opts.size() || opts[b].disabled) return;                 // LargeDialogOptionButton: silent
        StsRandom& misc = s.rngs.miscRng;
        switch (ev) {
        // ---- The Beyond
        case Falling:
            if (screen == 0) {
                setBody(D(1));
                const bool none = fallIdx[0] < 0 && fallIdx[1] < 0 && fallIdx[2] < 0;
                if (none) setOpts({opt(O(8))});
                else {
                    auto pick = [&](int i, int on, int off) {           // the card's name in red, its copy shown beside
                        if (fallIdx[i] < 0) return opt(O(off), true);
                        Card* k = s.c->masterDeck[fallIdx[i]];
                        Opt o = opt(O(on) + redWords(std::string(cardName(k)) + upMark(k))); o.card = k->def; o.cardUp = k->timesUpgraded; return o;
                    };
                    setOpts({pick(0, 1, 2), pick(1, 3, 4), pick(2, 5, 6)});
                }
                screen = 1;
            } else if (screen == 1) {
                if (fallIdx[0] < 0 && fallIdx[1] < 0 && fallIdx[2] < 0) setBody(D(5));
                else { setBody(D(2 + b)); removeCard(fallIdx[b]); }
                leaveOpt(O(7)); screen = 2;
            } else leave();
            break;
        case MindBloom:
            if (screen == 0) {
                if (b == 0) {                                            // I am War: an Act 1 boss, 50 gold and a rare relic
                    setBody(D(1));
                    music::playTempBgmInstantly("MINDBLOOM");
                    std::vector<std::string> list = {"The Guardian", "Hexaghost", "Slime Boss"};
                    misc.shuffleLikeCardGroup(list.data(), (int)list.size());   // Collections.shuffle(new Random(miscRng.randomLong()))
                    std::vector<Screen::RwItem> rw;
                    rw.push_back(goldReward(s.run.asc >= 13 ? 25 : 50));
                    rw.push_back(relicReward(returnRandomRelic(s.run.relicPools, RelicTier::Rare, s.spawnContext())));
                    static std::string boss; boss = list[0];
                    fight(boss.c_str(), rw);
                    return;
                }
                if (b == 1) {                                            // I am Awake: every card upgraded, Mark of the Bloom
                    setBody(D(2));
                    int shown = 0;
                    for (int d : upgradable()) {
                        Card* k = s.c->masterDeck[d];
                        k->upgrade(); s.run.deck[d].upgraded++;
                        k->damage = k->baseDamage; k->block = k->baseBlock; k->magicNumber = k->baseMagicNumber;
                        if (shown++ < 20) {                              // ShowCardBrieflyEffect at a random spot, its UpgradeShineEffect
                            const float tx = rnd(0.1f, 0.9f) * 400, ty = 240 - rnd(0.2f, 0.8f) * 240;
                            Shown h; h.c = k; h.t = 0; h.obtain = false; h.tx = tx; h.ty = ty; h.w = 72;   // the card at drawScale 1
                            showns.push_back(h); s.upgradeShine(tx, ty);
                        }
                    }
                    obtainRelic(findRelicDef("Mark of the Bloom"));
                } else if (s.floorNum() % 50 <= 40) {                    // I am Rich: 999 gold, two Normality
                    setBody(D(1)); gainGold(999);
                    obtainCard(findCardDef("Normality")); obtainCard(findCardDef("Normality"));
                } else {                                                 // I am Healthy: a full heal, Doubt
                    setBody(D(1)); heal(P().maxHealth); obtainCard(findCardDef("Doubt"));
                }
                leaveOpt(O(4)); screen = 1;
            } else leave();
            break;
        case MoaiHead:
            if (screen == 0) {
                if (b == 0) {
                    setBody(D(1)); s.screenShake(100, 0.5f, true); sfx::play("BLUNT_HEAVY");   // HIGH, MED, vertical
                    loseMaxHp(maxHpAmt); heal(P().maxHealth);
                } else if (b == 1) { setBody(D(2)); loseRelic("Golden Idol"); gainGold(333); }
                else setBody(D(3));
                leaveOpt(O(4)); screen = 1;
            } else leave();
            break;
        case Sphere:
            if (screen == 0) {
                if (b == 0) { setBody(D(1)); setOpts({opt(O(2))}); screen = 1; }
                else { setBody(D(2)); leaveOpt(O(1)); screen = 2; }
            } else if (screen == 1) {                                    // the sentries: 45-55 gold and a rare relic
                std::vector<Screen::RwItem> rw;
                rw.push_back(goldReward(s.run.daily ? misc.random((int32_t)50) : misc.random(45, 55)));
                rw.push_back(relicReward(screenlessRelic(RelicTier::Rare)));
                fight("2 Orb Walkers", rw);
                return;
            } else leave();
            break;
        case SensoryStone:
            if (screen == 0) {
                setBody(D(1));
                setOpts({opt(O(0)), opt(O(1) + "5" + O(3)), opt(O(2) + "10" + O(3))});
                screen = 1;
            } else if (screen == 1) {
                std::vector<int> mem = {2, 3, 4, 5};                     // getRandomMemory
                misc.shuffleLikeCardGroup(mem.data(), (int)mem.size());
                setBody(D(mem[0]));
                std::vector<Screen::RwItem> rw;                          // reward(num): num colorless card rewards
                for (int i = 0; i <= b; i++) rw.push_back(colorlessReward());
                if (b == 1) damage(5); else if (b == 2) damage(10);
                leaveOpt(O(4)); screen = 2;
                rewards(rw);
            } else leave();
            break;
        case RedMaskTomb:
            if (screen == 0) {
                const bool mask = hasRelic("Red Mask");
                if (b == 0 && mask) { gainGold(222); setBody(D(1)); }
                else if (b == 1 && !mask) { loseGold(P().gold); obtainRelic(findRelicDef("Red Mask")); setBody(D(2)); }
                else { leave(); return; }
                leaveOpt(O(4)); screen = 1;
            } else leave();
            break;
        case WindingHalls:
            if (screen == 0) {
                setBody(D(1));
                setOpts({cardOpt(O(1) + num(dmgAmt) + O(2), "Madness"), cardOpt(O(3) + num(healAmt) + O(5), "Writhe"), opt(O(6) + num(maxHpAmt) + O(7))});
                screen = 1;
            } else if (screen == 1) {
                if (b == 0) { setBody(D(2)); damage(dmgAmt, "ATTACK_MAGIC_SLOW_1"); obtainCard(findCardDef("Madness")); obtainCard(findCardDef("Madness")); }
                else if (b == 1) { setBody(D(3)); heal(healAmt); obtainCard(findCardDef("Writhe")); }
                else { setBody(D(4)); loseMaxHp(maxHpAmt); s.screenShake(20, 0.3f, true); }   // LOW, SHORT, vertical
                leaveOpt(O(4)); screen = 2;
            } else leave();
            break;
        case SecretPortal:
            if (screen == 0) {
                if (b == 0) { setBody(D(1)); s.mildRumble(5); sfx::play("ATTACK_MAGIC_SLOW_2"); screen = 1; }
                else { setBody(D(2)); screen = 2; }
                leaveOpt(O(1));
            } else if (screen == 1) s.portalToBoss();                    // a MonsterRoomBoss node, FadeWipeParticle
            else leave();
            break;
        case Heart: heartChoose(); break;
        // ---- The City
        case Addict:
            if (screen == 0) {
                if (b == 0) { setBody(D(1)); if (P().gold >= 85) { const RelicDef* r = screenlessRelic(relicTier()); loseGold(85); obtainRelic(r); } }
                else if (b == 1) { setBody(D(2)); obtainCard(findCardDef("Shame")); obtainRelic(screenlessRelic(relicTier())); }
                else { leave(); return; }
                screen = 1; leaveOpt(O(5));
            } else leave();
            break;
        case BackToBasics:
            if (screen == 0) {
                if (b == 0) { if (!purgeable().empty()) { setBody(D(1)); grid(O(2), purgeable(), false, [this](int d) { removeCard(d); }); } }
                else {
                    setBody(D(2));
                    for (int i = 0; i < (int)s.c->masterDeck.size(); i++) {   // upgradeStrikeAndDefends: every starter Strike and Defend
                        Card* k = s.c->masterDeck[i];
                        if ((k->flags & (CF_TAG_STARTER_STRIKE | CF_TAG_STARTER_DEFEND)) && k->canUpgrade()) upgradeCard(i);
                    }
                }
                screen = 1; leaveOpt(O(3));
            } else leave();
            break;
        case Beggar:
            if (screen == 0) {
                if (b == 0) { setBody(D(2)); loseGold(75); setOpts({opt(O(4))}); screen = 1; picIdx = 2; }   // GAVE_MONEY: loadImage(cleric.jpg)
                else { setBody(D(1)); setOpts({opt(O(5))}); screen = 2; }                          // LEAVE
            } else if (screen == 1) {
                Screen::GridSel g; g.tip = O(6); g.offer = purgeable(); g.canCancel = false;
                g.done = [this](const std::vector<int>& p) { if (!p.empty()) { sfx::play("CARD_EXHAUST"); removeCard(p[0]); } };
                s.openGridSelect(g);
                setBody(D(3)); setOpts({opt(O(5))}); screen = 2;
            } else leave();
            break;
        case DrugDealer:
            if (screen == 0) {
                if (b == 0) { setBody(D(1)); obtainCard(findCardDef("J.A.X.")); }
                else if (b == 1) {
                    setBody(D(2));
                    Screen::GridSel g; g.tip = O(5); g.offer = purgeable(); g.need = 2; g.canCancel = false;
                    g.done = [this](const std::vector<int>& p) {           // each removed, then transformCard(miscRng), in the pick order
                        std::vector<const CardDef*> was; for (int d : p) was.push_back(s.c->masterDeck[d]->def);
                        std::vector<int> ds = p; std::sort(ds.rbegin(), ds.rend());
                        for (int d : ds) removeCard(d, false);
                        for (auto* w : was) obtainCard(transformCardDef(w, s.run.pools, s.rngs.miscRng));
                    };
                    s.openGridSelect(g);
                } else { setBody(D(3)); obtainRelic(hasRelic("MutagenicStrength") ? findRelicDef("Circlet") : findRelicDef("MutagenicStrength")); }
                screen = 1; leaveOpt(O(3));
            } else leave();
            break;
        case ForgottenAltar:
            if (screen == 0) {
                if (b == 0) {                                            // gainChalice: the Golden Idol becomes the Bloody Idol in its slot
                    if (hasRelic("Bloody Idol")) obtainRelic(findRelicDef("Circlet"));
                    else for (auto& r : s.run.relics) if (!std::strcmp(r.def->id, "Golden Idol")) { const RelicDef* gi = r.def; r.def = findRelicDef("Bloody Idol"); r.counter = -1; r.flash = 2;
                        if (s.c) for (auto*& cr : s.c->relics) if (cr == gi) cr = r.def; sfx::play(r.def->landing); break; }
                    sfx::play("HEAL_1"); setBody(D(1));
                } else if (b == 1) { gainMaxHp(5); damage(dmgAmt); setBody(D(2)); }
                else { sfx::play("BLUNT_HEAVY"); s.screenShake(100, 0.5f, true); obtainCard(findCardDef("Decay")); setBody(D(3)); }
                screen = 1; leaveOpt(O(5));
            } else leave();
            break;
        case Ghosts:
            if (screen == 0) {
                if (b == 0) { setBody(D(2)); loseMaxHp(maxHpAmt); for (int i = 0; i < (a15() ? 3 : 5); i++) obtainCard(findCardDef("Ghostly")); }
                else setBody(D(3));
                screen = 1; leaveOpt(O(5));
            } else leave();
            break;
        case Library:
            if (screen == 0) {
                if (b == 0) {
                    setBody(D(2 + std::rand() % 3));                     // getBook: MathUtils.random(2), unseeded
                    // 20 cards of different ids, each getCard(rollRarity()) on cardRng; a dupe id draws again
                    std::vector<Card*> pool; std::vector<const CardDef*> ids;
                    auto draw = [&]() -> const CardDef* {
                        CardRarity r = rollCardRarity(s.run.cardRng, s.run.blizz, RoomKind::Monster, s.rareMul());   // EventRoom: 3 / 37
                        const std::vector<const CardDef*>& v = r == CardRarity::Rare ? s.run.pools.rare : r == CardRarity::Uncommon ? s.run.pools.uncommon : s.run.pools.common;
                        return v.empty() ? nullptr : v[s.run.cardRng.random((int32_t)v.size() - 1)];
                    };
                    for (int i = 0; i < 20; i++) {
                        const CardDef* d = draw(); int guard = 0;
                        while (d && std::find(ids.begin(), ids.end(), d) != ids.end() && guard++ < 1000) d = draw();
                        if (!d) break;
                        ids.push_back(d); pool.push_back(s.offerCard(d, false));
                    }
                    for (auto* d : ids) seen::mark('C', d->id);
                    seen::flush();
                    Screen::GridSel g; g.tip = O(4); g.pool = pool; g.canCancel = false;
                    for (int i = 0; i < (int)pool.size(); i++) g.offer.push_back(i);
                    g.done = [this, pool](const std::vector<int>& p) { if (!p.empty() && p[0] < (int)pool.size()) obtainCard(pool[p[0]]->def, pool[p[0]]->upgraded ? 1 : 0); };
                    s.openGridSelect(g);
                } else { setBody(D(1)); heal(healAmt); }
                screen = 1; leaveOpt(O(3));
            } else leave();
            break;
        case CursedTome:                                                  // screens: 0 intro, 1-3 pages, 4 last page, 5 end
            if (screen == 0) {
                if (b == 0) { sfx::play("EVENT_TOME"); setBody(D(1)); setOpts({opt(O(1))}); screen = 1; }
                else { setBody(D(6)); leaveOpt(O(7)); screen = 5; }
            } else if (screen >= 1 && screen <= 3) {
                sfx::play("EVENT_TOME"); damage(screen);                  // HP_LOSS 1, 2, 3
                setBody(D(screen + 1));
                if (screen < 3) setOpts({opt(O(screen + 1))});
                else setOpts({opt(O(5) + num(dmgAmt) + O(6)), opt(O(4))});
                screen++;
            } else if (screen == 4) {
                if (b == 0) {
                    damage(dmgAmt); setBody(D(5));
                    std::vector<const RelicDef*> books;                  // randomBook: the ones not owned, else a Circlet
                    for (const char* id : {"Necronomicon", "Enchiridion", "Nilry's Codex"}) if (!hasRelic(id)) books.push_back(findRelicDef(id));
                    if (books.empty()) books.push_back(findRelicDef("Circlet"));
                    const RelicDef* r = books[s.rngs.miscRng.random((int32_t)books.size() - 1)];
                    leaveOpt(O(7)); screen = 5;
                    rewards({relicReward(r)});
                } else { damage(3); setBody(D(7)); leaveOpt(O(7)); screen = 5; }
            } else leave();
            break;
        case Colosseum:
            if (screen == 0) { setBody(std::string(D(1)) + D(2) + "4200" + D(3)); setOpts({opt(O(1))}); screen = 1; }
            else if (screen == 1) {                                      // the slavers: no rewards, then back here
                s.eventResume = "Colosseum";
                fight("Colosseum Slavers", {});
                return;
            } else if (screen == 2) {
                if (b == 1) {                                            // the nobs: a rare and an uncommon relic, 100 gold
                    std::vector<Screen::RwItem> rw;
                    rw.push_back(relicReward(returnRandomRelic(s.run.relicPools, RelicTier::Rare, s.spawnContext())));
                    rw.push_back(relicReward(returnRandomRelic(s.run.relicPools, RelicTier::Uncommon, s.spawnContext())));
                    rw.push_back(goldReward(100));
                    fight("Colosseum Nobs", rw, true);                   // eliteTrigger
                    return;
                }
                leave();
            } else leave();
            break;
        case Designer: {
            const int adjust = a15() ? 50 : 40, clean = a15() ? 75 : 60, full = a15() ? 110 : 90, hpLoss = a15() ? 5 : 3;
            if (screen == 0) {
                const int gold = P().gold; const bool up = hasUpgradable(); const int pc = (int)purgeable().size();
                setBody(D(1));
                std::vector<Opt> o;
                o.push_back(chance ? opt(O(1) + num(adjust) + O(6) + O(9), gold < adjust || !up)
                                   : opt(O(1) + num(adjust) + O(6) + O(7) + "2" + O(8), gold < adjust || !up));
                o.push_back(enemy ? opt(O(2) + num(clean) + O(6) + O(10), gold < clean || pc == 0)
                                  : opt(O(2) + num(clean) + O(6) + O(11) + "2" + O(12), gold < clean || pc < 2));
                o.push_back(opt(O(3) + num(full) + O(6) + O(13), gold < full || pc == 0));
                o.push_back(opt(O(4) + num(hpLoss) + O(5)));
                setOpts(o); screen = 1;
            } else if (screen == 1) {
                auto upgradeRandomOf = [this](int n) {                   // the upgradable cards, shuffled on a miscRng long
                    std::vector<int> u = upgradable();
                    s.rngs.miscRng.shuffleLikeCardGroup(u.data(), (int)u.size());
                    for (int k = 0; k < n && k < (int)u.size(); k++) upgradeCard(u[k]);
                };
                if (b == 0) {
                    setBody(D(2)); loseGold(adjust);
                    if (chance) grid(O(15), upgradable(), true, [this](int d) { upgradeCard(d); });
                    else upgradeRandomOf(2);
                } else if (b == 1) {
                    setBody(D(2)); loseGold(clean);
                    if (enemy) grid(O(17), purgeable(), false, [this](int d) { sfx::play("CARD_EXHAUST"); removeCard(d); });
                    else {
                        Screen::GridSel g; g.tip = O(16); g.offer = purgeable(); g.need = 2; g.canCancel = false;
                        g.done = [this](const std::vector<int>& p) {    // each removed and transformCard(miscRng), in order
                            std::vector<const CardDef*> was; for (int d : p) was.push_back(s.c->masterDeck[d]->def);
                            std::vector<int> ds = p; std::sort(ds.rbegin(), ds.rend());
                            for (int d : ds) removeCard(d, false);
                            for (auto* w : was) obtainCard(transformCardDef(w, s.run.pools, s.rngs.miscRng));
                        };
                        s.openGridSelect(g);
                    }
                } else if (b == 2) {
                    setBody(D(2)); loseGold(full);
                    grid(O(17), purgeable(), false, [this, upgradeRandomOf](int d) { sfx::play("CARD_EXHAUST"); removeCard(d); upgradeRandomOf(1); });
                } else {
                    picIdx = 2; setBody(D(3)); sfx::play("BLUNT_FAST"); damage(hpLoss, nullptr);   // designerPunched2.jpg
                }
                screen = 2; leaveOpt(O(14));
            } else leave();
            break; }
        case Duplicator:
            if (screen == 0) {
                if (b == 0) {                                            // any card of the deck, a stat-equivalent copy (no bottle)
                    setBody(D(1));
                    std::vector<int> all; for (int i = 0; i < (int)s.c->masterDeck.size(); i++) all.push_back(i);
                    grid(O(2), all, false, [this](int d) {
                        Card* src = s.c->masterDeck[d];
                        Card* k = s.c->makeStatEquivalentCopy(*src);
                        if (!s.cardObtain(k->def, k)) return;
                        s.deckAdd(k->def, k, (int16_t)k->misc);
                        showns.push_back({k, 0, true, spawnX(true)});
                        s.cardPoof(showns.back().x, 120, 0.825f);
                    });
                } else setBody(D(2));
                screen = 1; leaveOpt(O(1));
            } else leave();
            break;
        case KnowingSkull: {
            auto skullOpts = [this]() {
                setOpts({opt(O(4) + num(skullCost[0]) + O(1)), opt(O(5) + "90" + O(6) + num(skullCost[1]) + O(1)),
                         opt(O(3) + num(skullCost[2]) + O(1)), opt(O(7) + "6" + O(1))});
            };
            if (screen == 0) { setBody(D(1)); skullOpts(); screen = 1; }
            else if (screen == 1) {
                sfx::play("DEBUFF_2");
                if (b == 0) {
                    damage(skullCost[0]++, nullptr); setBody(std::string(D(4)) + D(2));
                    if (s.potionBlocked()) {}                            // Sozu flashes
                    else {
                        const PotionDef* p = getRandomPotion(s.potionRng);   // PotionHelper.getRandomPotion
                        for (int k = 0; k < s.potSlots(); k++) if (!s.potions[k]) { s.potions[k] = p; s.potFlash[k] = 1; s.playPotionSound(); s.potionGot(p); break; }
                    }
                } else if (b == 1) { damage(skullCost[1]++, nullptr); setBody(std::string(D(6)) + D(2)); gainGold(90); }
                else if (b == 2) {
                    damage(skullCost[2]++, nullptr); setBody(std::string(D(5)) + D(2));
                    obtainCard(colorlessCardFromPool(CardRarity::Uncommon, s.rngs.shuffleRng));   // returnColorlessCard(UNCOMMON)
                } else { damage(6, nullptr); setBody(D(7)); leaveOpt(O(8)); screen = 2; break; }
                skullOpts();
            } else leave();
            break; }
        case Nloth:
            if (screen == 0) {
                if (b <= 1) {
                    setBody(D(1));
                    if (hasRelic("Nloth's Gift")) obtainRelic(findRelicDef("Circlet"));
                    else { if (nlothPick[b]) loseRelic(nlothPick[b]->id); obtainRelic(findRelicDef("Nloth's Gift")); }
                } else setBody(D(2));
                screen = 1; leaveOpt(O(2));
            } else leave();
            break;
        case Joust:
            if (screen == 0) {
                setBody(D(1)); setOpts({opt(O(1) + "50" + O(2) + "100" + O(3)), opt(O(4) + "50" + O(5) + "250" + O(3))}); screen = 1;
            } else if (screen == 1) {
                betFor = b != 0; setBody(betFor ? D(3) : D(2));
                loseGold(50); setOpts({opt(O(6))}); screen = 2;
            } else if (screen == 2) {
                setBody(D(4)); setOpts({opt(O(6))});
                ownerWins = misc.randomBoolean(0.3f);
                joustT = 0.01f; clangs = 0; screen = 3;
            } else if (screen == 3) {
                std::string t = ownerWins ? D(5) : D(6);
                if (ownerWins == betFor) { t += D(7); gainGold(ownerWins ? 250 : 100); sfx::play("GOLD_GAIN"); }
                else t += D(8);
                setBody(t); leaveOpt(O(7)); screen = 4;
            } else leave();
            break;
        case Mausoleum:
            if (screen == 0) {
                if (b == 0) {
                    const bool cursed = misc.randomBoolean() || a15();       // (the roll is made all the same)
                    setBody(cursed ? D(1) : D(2));
                    if (cursed) obtainCard(findCardDef("Writhe"));
                    sfx::play("BLUNT_HEAVY"); s.rumble(2);
                    obtainRelic(screenlessRelic(relicTier()));
                } else setBody(D(3));
                screen = 1; leaveOpt(O(2));
            } else leave();
            break;
        case MaskedBandits:
            if (screen == 0) {
                if (b == 0) {                                            // stealGold: every coin to the bandits
                    if (P().gold > 0) { sfx::play("GOLD_JINGLE");
                        static const float kBx[3] = {1440 - 320, 1440 - 75, 1440 + 150};   // each coin to one of the three
                        for (int k = 0; k < P().gold; k++) s.goldCoins(1, s.midGX(&P()), s.midGY(&P()), kBx[rndi(2)], 460, false); }
                    loseGold(P().gold);
                    setBody(D(0)); setOpts({opt(O(2))}); screen = 1;
                } else {
                    std::vector<Screen::RwItem> rw;
                    rw.push_back(goldReward(s.run.daily ? misc.random((int32_t)30) : misc.random(25, 35)));
                    rw.push_back(relicReward(hasRelic("Red Mask") ? findRelicDef("Circlet") : findRelicDef("Red Mask")));
                    fight("Masked Bandits", rw);
                    return;
                }
            } else if (screen == 1) { setBody(D(1)); setOpts({opt(O(2))}); screen = 2; }
            else if (screen == 2) { setBody(D(2)); setOpts({opt(O(3))}); screen = 3; }
            else leave();                                                // PAID_3: openMap at once
            break;
        case Nest:
            if (screen == 0) {
                setBody(D(1));
                Opt d = cardOpt(O(0) + "6" + O(1), "RitualDagger");
                setOpts({opt(O(2) + num(goldAmt) + O(3)), d});
                screen = 1;
            } else if (screen == 1) {
                if (b == 0) { setBody(D(3)); gainGold(goldAmt); }
                else { setBody(D(2)); damage(6); obtainCard(findCardDef("RitualDagger")); }
                screen = 2; leaveOpt(O(4));
            } else leave();
            break;
        case Vampires:
            if (screen == 0) {
                const bool vial = chance && b == 1, bite = b == 0 || vial;
                if (bite) {
                    sfx::play("EVENT_VAMP_BITE");
                    if (vial) { setBody(D(4)); for (size_t i = 0; i < s.run.relics.size(); i++) if (!std::strcmp(s.run.relics[i].def->id, "Blood Vial")) {
                        if (s.c) { auto& cr = s.c->relics; auto it = std::find(cr.begin(), cr.end(), s.run.relics[i].def);
                            if (it != cr.end()) { const size_t k = it - cr.begin(); cr.erase(it); s.c->relicCounter.erase(s.c->relicCounter.begin() + k); s.c->relicState.erase(s.c->relicState.begin() + k); } }
                        s.run.relics.erase(s.run.relics.begin() + i); break; } }
                    else { setBody(D(2)); loseMaxHp(maxHpAmt); }
                    for (int i = (int)s.c->masterDeck.size() - 1; i >= 0; i--)   // replaceAttacks: every starter Strike out, five Bites in
                        if (s.c->masterDeck[i]->flags & CF_TAG_STARTER_STRIKE) removeCard(i, false);
                    for (int i = 0; i < 5; i++) obtainCard(findCardDef("Bite"));
                } else setBody(D(3));
                screen = 1; leaveOpt(O(5));
            } else leave();
            break;
        case BigFish:
            if (screen == 0) {
                if (b == 0) { heal(healAmt); setBody(D(1)); }
                else if (b == 1) { gainMaxHp(maxHpAmt); setBody(D(2)); }
                else { setBody(std::string(D(4)) + D(5)); obtainCard(findCardDef("Regret")); obtainRelic(screenlessRelic(relicTier())); }
                screen = 1; leaveOpt(O(5));
            } else leave();
            break;
        case Cleric:
            if (screen == 0) {
                screen = 1;
                if (b == 0) { loseGold(35); heal(healAmt); setBody(D(1)); }
                else if (b == 1) {
                    if (!purgeable().empty()) { loseGold(cost); grid(O(7), purgeable(), false, [this](int d) { removeCard(d); }); }
                    setBody(D(2));
                } else setBody(D(3));
                leaveOpt(O(6));
            } else leave();
            break;
        case DeadAdventurer:
            if (screen == 0) {
                if (b == 0) {
                    if (misc.random(0, 99) < chance) {                   // the monster comes back
                        screen = 1; setBody(D(0)); setOpts({opt(O(2))});
                        deadGold = s.run.daily ? misc.random((int32_t)30) : misc.random(25, 35);
                    } else deadReward();
                } else { screen = 3; setBody(D(1)); setOpts({opt(O(1))}); }
            } else if (screen == 1) {
                std::vector<Screen::RwItem> rw; int g = deadGold;
                for (auto& r : deadRewards) if (r == "GOLD") g += 30;
                rw.push_back(goldReward(g));                             // addGoldToRewards: one gold reward, summed
                for (auto& r : deadRewards) if (r == "RELIC") rw.push_back(relicReward(returnRandomRelic(s.run.relicPools, relicTier(), s.spawnContext())));
                fight(enemy == 0 ? "3 Sentries" : enemy == 1 ? "Gremlin Nob" : "Lagavulin Event", rw);
                return;
            } else leave();
            break;
        case GoldenIdol:
            if (screen == 0) {
                if (b == 0) {
                    setBody(D(1));
                    obtainRelic(hasRelic("Golden Idol") ? findRelicDef("Circlet") : findRelicDef("Golden Idol"));
                    s.mildRumble(5); sfx::play("BLUNT_HEAVY");
                    screen = 1;
                    setOpts({cardOpt(O(2), "Injury"), opt(O(3) + num(dmgAmt) + O(4)), opt(O(5) + num(maxHpAmt) + O(6))});
                } else { setBody(D(5)); screen = 2; leaveOpt(O(1)); }
            } else if (screen == 1) {
                s.screenShake(50, 0.5f);
                if (b == 0) { setBody(D(2)); obtainCard(findCardDef("Injury")); }
                else if (b == 1) { setBody(D(3)); damage(dmgAmt, "BLUNT_FAST"); }
                else { setBody(D(4)); loseMaxHp(maxHpAmt); sfx::play("BLUNT_FAST"); }
                screen = 2; leaveOpt(O(1));
            } else leave();
            break;
        case GoldenWing:
            if (screen == 0) {
                if (b == 0) { setBody(D(1)); damage(dmgAmt); screen = 1; setOpts({opt(O(8))}); }
                else if (b == 1) { goldAmt = misc.random(50, 80); gainGold(goldAmt); setBody(D(2)); screen = 2; leaveOpt(O(7)); }
                else { setBody(D(3)); screen = 2; leaveOpt(O(7)); }
            } else if (screen == 1) {
                grid(O(9), purgeable(), false, [this](int d) { removeCard(d); });
                screen = 2; leaveOpt(O(7));
            } else leave();
            break;
        case Goop:
            if (screen == 0) {
                if (b == 0) { setBody(D(1)); damage(dmgAmt); gainGold(goldAmt); }
                else { setBody(D(2)); loseGold(cost); }
                screen = 1; leaveOpt(O(5));
            } else leave();
            break;
        case Liars:
            if (screen == 0) {
                if (b == 0) { setBody(D(1)); screen = 1; setOpts({opt(O(3))}); }
                else { setBody(D(2)); screen = 2; leaveOpt(O(4)); }
            } else if (screen == 1) {
                obtainCard(findCardDef("Doubt")); gainGold(goldAmt); setBody(D(3)); screen = 2; leaveOpt(O(4));
            } else leave();
            break;
        case LivingWall:
            if (screen == 0) {
                if (b == 0) grid(O(3), purgeable(), false, [this](int d) { sfx::play("CARD_EXHAUST"); removeCard(d); });
                else if (b == 1) grid(O(4), purgeable(), false, [this](int d) { transformCard(d); });
                else grid(O(5), upgradable(), true, [this](int d) { upgradeCard(d); });
                setBody(D(1)); screen = 1; leaveOpt(O(6));
            } else leave();
            break;
        case Mushrooms:
            if (screen == 0) {
                if (b == 0) { setBody(D(1)); screen = 2; setOpts({opt(O(3))}); }
                else { heal(healAmt); obtainCard(findCardDef("Parasite")); setBody(D(0)); screen = 1; leaveOpt(O(4)); }
            } else if (screen == 2) {
                std::vector<Screen::RwItem> rw;
                rw.push_back(goldReward(s.run.daily ? misc.random((int32_t)25) : misc.random(20, 30)));
                const RelicDef* om = hasRelic("Odd Mushroom") ? findRelicDef("Circlet") : findRelicDef("Odd Mushroom");
                if (om) rw.push_back(relicReward(om));
                fight("The Mushroom Lair", rw);
                return;
            } else leave();
            break;
        case ScrapOoze:
            if (screen == 0) {
                if (b == 0) {
                    damage(dmgAmt, "ATTACK_POISON");
                    if (dead) break;
                    if (misc.random(0, 99) >= 99 - chance) {
                        setBody(D(2)); obtainRelic(screenlessRelic(relicTier())); screen = 1; leaveOpt(O(3));
                    } else {
                        setBody(D(1)); chance += 10; dmgAmt++;
                        setOpts({opt(O(4) + num(dmgAmt) + O(1) + num(chance) + O(2)), opt(O(3))});
                    }
                } else { setBody(D(3)); screen = 1; leaveOpt(O(3)); }
            } else leave();
            break;
        case ShiningLight:
            if (screen == 0) {
                if (b == 0) {
                    setBody(D(1)); damage(dmgAmt);
                    std::vector<int> up = upgradable();
                    if (!up.empty()) { misc.shuffleLikeCardGroup(up.data(), (int)up.size()); }
                    for (int i = 0; i < (int)up.size() && i < 2; i++) upgradeCard(up[i]);
                    if (up.size() >= 2) { shine2 = s.c->masterDeck[up[0]]; shine = s.c->masterDeck[up[1]]; }
                } else setBody(D(2));
                screen = 1; leaveOpt(O(2));
            } else leave();
            break;
        case MatchKeep:
            if (screen == 0) { setBody(D(0)); setOpts({opt(O(2))}); screen = 1; }
            else if (screen == 1) { dialogShown = false; opts.clear(); screen = 2; placeMatch(); }   // PLAY
            else leave();
            break;
        case GoldShrine:
            if (screen == 0) {
                if (b == 0) { setBody(D(1)); gainGold(goldAmt); }
                else if (b == 1) { gainGold(275); obtainCard(findCardDef("Regret")); setBody(D(2)); }
                else setBody(D(3));
                screen = 1; leaveOpt(O(3));
            } else leave();
            break;
        case Transmog: case Purifier: case UpgradeShrine:
            if (screen == 0) {
                if (b == 0) {
                    setBody(D(1));
                    if (ev == Transmog) grid(O(2), purgeable(), false, [this](int d) { transformCard(d); });
                    else if (ev == Purifier) grid(O(2), purgeable(), false, [this](int d) { sfx::play("CARD_EXHAUST"); removeCard(d); });
                    else grid(O(2), upgradable(), true, [this](int d) { upgradeCard(d); });
                } else setBody(D(2));
                screen = 1; leaveOpt(O(1));
            } else leave();
            break;
        case Wheel:
            if (screen == 0) {                                           // the spin: the result now, on miscRng
                dialogShown = false; opts.clear();
                wheelResult = misc.random(0, 5);
                wheelResultAngle = wheelResult * 60.0f + rnd(-10, 10);
                wheelAngle = 0; wheelPhase = 1; wheelT = 0; wheelBtnY = 300;
                screen = 1;
            } else if (screen == 2) applyWheel();
            else leave();
            break;
        case Blacksmith:
            if (screen == 0) {
                if (b == 0) { grid(O(3), upgradable(), true, [this](int d) { upgradeCard(d); }); setBody(D(1)); }
                else if (b == 1) { setBody(std::string(D(2)) + D(4)); obtainCard(findCardDef("Pain")); obtainRelic(findRelicDef("WarpedTongs")); }
                else setBody(D(5));
                screen = 2; leaveOpt(O(2));
            } else leave();
            break;
        case Bonfire:
            if (screen == 0) { setBody(D(1)); setOpts({opt(O(2))}); screen = 1; }
            else if (screen == 1) {
                if (!purgeable().empty()) grid(O(3), purgeable(), false, [this](int d) { offerBonfire(d); });
                else { setBody(D(4)); leaveOpt(O(1)); screen = 2; }
            } else leave();
            break;
        case FaceTrader:
            if (screen == 0) {
                setBody(D(1)); screen = 1;
                setOpts({opt(O(0) + num(dmgAmt) + O(5) + num(goldAmt) + O(1)), opt(O(2)), opt(O(3))});
            } else if (screen == 1) {
                if (b == 0) { setBody(D(2)); gainGold(goldAmt); damage(dmgAmt, "ATTACK_POISON"); }
                else if (b == 1) {
                    std::vector<const char*> ids;
                    for (const char* id : {"CultistMask", "FaceOfCleric", "GremlinMask", "NlothsMask", "SsserpentHead"}) if (!hasRelic(id)) ids.push_back(id);
                    if (ids.empty()) ids.push_back("Circlet");
                    misc.shuffleLikeCardGroup(ids.data(), (int)ids.size());
                    obtainRelic(findRelicDef(ids[0])); setBody(D(3));
                } else setBody(D(4));
                screen = 2; leaveOpt(O(3));
            } else leave();
            break;
        case Fountain:
            if (screen == 0) {
                if (b == 0) {
                    setBody(D(1));
                    for (int i = (int)s.c->masterDeck.size() - 1; i >= 0; i--) {
                        Card* k = s.c->masterDeck[i];
                        if (k->type == CardType::Curse && std::strcmp(k->def->id, "AscendersBane") && std::strcmp(k->def->id, "CurseOfTheBell") && std::strcmp(k->def->id, "Necronomicurse")) removeCard(i);
                    }
                } else setBody(D(2));
                screen = 1; leaveOpt(O(1));
            } else leave();
            break;
        case Lab:
            if (screen == 0) {
                screen = 1; dialogShown = false;
                std::vector<Screen::RwItem> pr; for (int i = 0; i < (a15() ? 2 : 3); i++) pr.push_back(potionReward(randomPotion()));
                rewards(pr);
            } else leave();
            break;
        case Note:
            if (screen == 0) {
                setBody(D(1)); screen = 1;
                Card tmp(*s.c->makeCard(noteCard, noteUp));
                Opt o = opt(O(1) + std::string(cardName(&tmp)) + upMark(&tmp) + O(2)); o.card = noteCard; o.cardUp = noteUp;
                setOpts({o, opt(O(3))});
            } else if (screen == 1) {
                if (b == 0) {
                    obtainCard(noteCard, noteUp);
                    // the card to leave for the next run: picked and taken out of the deck; kept as the room is left (enterRoom)
                    Screen::GridSel g; g.tip = D(2); g.offer = purgeable(); g.canCancel = false;
                    g.done = [this](const std::vector<int>& p) {
                        if (p.empty() || p[0] >= (int)s.c->masterDeck.size()) return;
                        const Card* k = s.c->masterDeck[p[0]];
                        s.run.noteLeft = k->def->id; s.run.noteLeftUp = k->timesUpgraded;
                        removeCard(p[0], false);
                    };
                    s.openGridSelect(g);
                }
                setBody(D(3)); leaveOpt(O(4)); screen = 2;
            } else leave();
            break;
        case WeMeetAgain:
            if (screen == 0) {
                if (b == 0) { setBody(std::string(D(1)) + D(5)); s.potions[potionSlot] = nullptr; obtainRelic(screenlessRelic(relicTier())); }
                else if (b == 1) { setBody(std::string(D(2)) + D(5)); loseGold(goldAmt); obtainRelic(screenlessRelic(relicTier())); }
                else if (b == 2) { setBody(std::string(D(3)) + D(5)); removeCard(cardOptIdx); obtainRelic(screenlessRelic(relicTier())); }
                else { setBody(D(4)); s.screenShake(100, 0.3f); sfx::play("BLUNT_HEAVY"); }
                screen = 1; leaveOpt(O(8));
            } else leave();
            break;
        case WomanInBlue:
            if (screen == 0) {
                if (b < 3) {
                    loseGold(20 + 10 * b); setBody(D(1));
                    std::vector<Screen::RwItem> rw; for (int i = 0; i <= b; i++) rw.push_back(potionReward(randomPotion()));
                    rewards(rw);
                } else { setBody(D(2)); s.screenShake(50, 0.5f); sfx::play("BLUNT_FAST"); if (a15()) damage((int)std::ceil(P().maxHealth * 0.05f), nullptr); }
                screen = 1; leaveOpt(O(4));
            } else leave();
            break;
        case Neow: neowChoose(b); break;
        default: leave(); break;
        }
    }
    int deadGold = 0; Card* shine2 = nullptr;
    void deadReward() {                                                  // DeadAdventurer.randomReward
        chance += 25;
        std::string r = deadRewards.front(); deadRewards.erase(deadRewards.begin());
        if (r == "GOLD") { setBody(D(7)); gainGold(30); }
        else if (r == "NOTHING") setBody(D(8));
        else { setBody(D(9)); obtainRelic(screenlessRelic(relicTier())); }
        if (deadRewards.empty()) { setBody(D(10)); screen = 2; setOpts({opt(O(1))}); }
        else setOpts({opt(O(3) + num(chance) + O(4)), opt(O(1))});
    }
    void transformCard(int d) {                                          // removeCard + transformCard(miscRng) + ShowCardAndObtain
        const CardDef* was = s.c->masterDeck[d]->def;
        removeCard(d, false);
        obtainCard(transformCardDef(was, s.run.pools, s.rngs.miscRng));
    }
    void offerBonfire(int d) {                                           // Bonfire.setReward by the offered card's rarity
        const Card* k = s.c->masterDeck[d];
        CardRarity r = k->def->rarity;
        std::string dialog = D(2);
        removeCard(d);
        switch (r) {
        case CardRarity::Curse:
            dialog += D(3);
            obtainRelic(hasRelic("Spirit Poop") ? findRelicDef("Circlet") : findRelicDef("Spirit Poop"));
            break;
        case CardRarity::Basic: dialog += D(4); break;
        case CardRarity::Common: case CardRarity::Special: dialog += D(5); heal(5); break;
        case CardRarity::Uncommon: dialog += D(6); heal(P().maxHealth); break;
        case CardRarity::Rare: dialog += D(7); gainMaxHp(10); heal(P().maxHealth); break;
        }
        setBody(dialog); leaveOpt(O(1)); screen = 2;
    }

    // ======== Neow (NeowEvent / NeowReward): the act's intro
    // Neow speaks in an InfiniteSpeechBubble (no body text); the act's name fades in over the room (5 s). The blessings
    // draw on NeowEvent.rng, new Random(seed), in NeowReward's order.
    enum NType { N_RANDOM_COLORLESS_2, N_THREE_CARDS, N_ONE_RANDOM_RARE_CARD, N_REMOVE_CARD, N_UPGRADE_CARD, N_RANDOM_COLORLESS,
                 N_TRANSFORM_CARD, N_THREE_SMALL_POTIONS, N_RANDOM_COMMON_RELIC, N_TEN_PERCENT_HP_BONUS, N_HUNDRED_GOLD, N_THREE_ENEMY_KILL,
                 N_REMOVE_TWO, N_TRANSFORM_TWO_CARDS, N_ONE_RARE_RELIC, N_THREE_RARE_CARDS, N_TWO_FIFTY_GOLD, N_TWENTY_PERCENT_HP_BONUS, N_BOSS_RELIC };
    enum NDraw { D_NONE, D_TEN_PERCENT_HP_LOSS, D_NO_GOLD, D_CURSE, D_PERCENT_DAMAGE };
    struct NReward { NType type; NDraw drawback = D_NONE; std::string label; };
    std::vector<NReward> nrw; StsRandom neowRng{0}; float titleT = 0;
    std::shared_ptr<spine::Skeleton> nsk; std::shared_ptr<spine::AnimationStateData> nsd; std::shared_ptr<spine::AnimationState> nst;
    const gfx::SpineAsset* nasset = nullptr;
    static const char* NR(int i) { return i >= 0 && i < (int)(sizeof spr::kNeowReward / sizeof *spr::kNeowReward) ? spr::kNeowReward[i] : ""; }
    // InfiniteSpeechBubble (the game's at 1100, floorY + 60, over Neow's mouth): in the open air between the player
    // and Neow, under the act's title, its tail (on the right, as for monsters) toward Neow's mouth
    void talk(const std::string& msg) { s.speakAt(166, 120, msg.c_str()); }
    void neowBegin() {
        static const char* kVo[] = {"VO_NEOW_1A", "VO_NEOW_1B", "VO_NEOW_2A", "VO_NEOW_2B"};
        sfx::play(kVo[rndi(3)]);
        nasset = gfx::spineAsset("neow");
        if (nasset) {
            nsk = std::make_shared<spine::Skeleton>(nasset->data); nsd = std::make_shared<spine::AnimationStateData>(nasset->data);
            nst = std::make_shared<spine::AnimationState>(*nsd); nst->setAnimation("idle", true);
        }
        setBody("");
        if (neowDone) { screen = 99; talk(D(8)); leaveOpt(O(3)); neowSaved = true; return; }   // NeowEvent(true): TEXT[8], OPTIONS[3]
        if (s.run.loop) {                                                // Endless, back in the Exordium
            screen = 999; neowSaved = true; talk(D(12 + rndi(2))); setOpts({opt(O(0))}); return;
        }
        if (s.run.daily || s.run.trial) {                                // shouldSkipNeowDialog: no blessing of his
            screen = 10; neowSaved = true; talk(D(10)); setOpts({opt(O(1))}); return;   // no act title, as there
        }
        if (!g_prefs.get("NEOW_INTRO")) { screen = 0; g_prefs.put("NEOW_INTRO", 1); talk(D(0)); }
        else { screen = 1; talk(D(1 + rndi(2))); }
        setOpts({opt(O(1))});                                            // [Talk]
        titleT = 5;                                                      // LevelTransitionTextOverlayEffect (higher)
    }
    void neowChoose(int b) {
        switch (screen) {
        case 0: case 1:
            s.dismissSpeech();
            if (screen == 0) talk(D(4));
            {
                bool full = s.run.seedSet || g_prefs.get((std::string(s.chr().id) + "_SPIRITS").c_str()) != 0;   // a seeded run: bossCount 1
#if defined(STS3DS_DEV) && defined(STS3DS_NEOWFULL)
                full = true;                                             // dev: `make neowfull=1`
#endif
                if (full) neowBlessing(); else neowMini();
            }
            break;
        case 3:
            s.dismissSpeech();
            neowActivate(nrw[b]);
            talk(D(b < 2 ? 8 : 9));
            screen = 99; leaveOpt(O(3));
            break;
        case 10:                                                         // dailyBlessing
            s.dismissSpeech(); talk(D(8)); screen = 99; leaveOpt(O(3));
            s.dailyBlessing([this](const RelicDef* d) { obtainRelic(d); }, D(11), O(4));
            break;
        case 999:
            s.dismissSpeech(); screen = 99; leaveOpt(O(3)); s.endlessBlight();
            break;
        default:                                                         // openMap
            s.dismissSpeech();
            s.run.hp = P().currentHealth; s.run.maxHp = P().maxHealth; s.run.gold = P().gold;
            s.openMap(true);
            break;
        }
    }
    int hpBonus() { return (int)(P().maxHealth * 0.1f); }
    void neowMini() {
        s.dismissSpeech(); talk(D(4 + rndi(2)));
        nrw = {{N_THREE_ENEMY_KILL, D_NONE, NR(28)}, {N_TEN_PERCENT_HP_BONUS, D_NONE, NR(7) + num(hpBonus()) + " ]"}};
        neowOptions();
    }
    void neowBlessing() {
        neowRng = StsRandom((int64_t)s.run.seed);
        s.dismissSpeech(); talk(D(7));
        nrw.clear();
        for (int cat = 0; cat < 4; cat++) nrw.push_back(neowReward(cat));
        neowOptions();
    }
    void neowOptions() {
        std::vector<Opt> o;                                              // the labels alone: no card or relic previews
        for (auto& r : nrw) o.push_back(opt(r.label));
        setOpts(o); screen = 3;
    }
    NReward neowReward(int cat) {                                        // NeowReward(int category)
        const int hp = hpBonus();
        std::vector<NReward> v; NReward d{N_THREE_CARDS};
        switch (cat) {
        case 0:
            v = {{N_THREE_CARDS, D_NONE, NR(0)}, {N_ONE_RANDOM_RARE_CARD, D_NONE, NR(1)}, {N_REMOVE_CARD, D_NONE, NR(2)},
                 {N_UPGRADE_CARD, D_NONE, NR(3)}, {N_TRANSFORM_CARD, D_NONE, NR(4)}, {N_RANDOM_COLORLESS, D_NONE, NR(30)}};
            break;
        case 1:
            v = {{N_THREE_SMALL_POTIONS, D_NONE, NR(5)}, {N_RANDOM_COMMON_RELIC, D_NONE, NR(6)}, {N_TEN_PERCENT_HP_BONUS, D_NONE, NR(7) + num(hp) + " ]"},
                 {N_THREE_ENEMY_KILL, D_NONE, NR(28)}, {N_HUNDRED_GOLD, D_NONE, NR(8) + num(100) + NR(9)}};
            break;
        case 2: {
            std::vector<std::pair<NDraw, std::string>> dv = {{D_TEN_PERCENT_HP_LOSS, NR(17) + num(hp) + NR(18)}, {D_NO_GOLD, NR(19)}, {D_CURSE, NR(20)},
                                                             {D_PERCENT_DAMAGE, NR(21) + num(P().currentHealth / 10 * 3) + NR(29) + " "}};
            auto pick = dv[neowRng.random(0, (int32_t)dv.size() - 1)];
            d.drawback = pick.first; d.label = pick.second;
            v.push_back({N_RANDOM_COLORLESS_2, D_NONE, NR(31)});
            if (d.drawback != D_CURSE) v.push_back({N_REMOVE_TWO, D_NONE, NR(10)});
            v.push_back({N_ONE_RARE_RELIC, D_NONE, NR(11)});
            v.push_back({N_THREE_RARE_CARDS, D_NONE, NR(12)});
            if (d.drawback != D_NO_GOLD) v.push_back({N_TWO_FIFTY_GOLD, D_NONE, NR(13) + num(250) + NR(14)});
            v.push_back({N_TRANSFORM_TWO_CARDS, D_NONE, NR(15)});
            if (d.drawback != D_TEN_PERCENT_HP_LOSS) v.push_back({N_TWENTY_PERCENT_HP_BONUS, D_NONE, NR(16) + num(hp * 2) + " ]"});
            break; }
        default: v = {{N_BOSS_RELIC, D_NONE, spr::kNeowUnique[0]}}; break;
        }
        NReward r = v[neowRng.random(0, (int32_t)v.size() - 1)];
        r.drawback = d.drawback; r.label = d.label + r.label;
        return r;
    }
    Card* neowCard(CardRarity r) {                                       // NeowReward.getCard: the pool's getRandomCard(rng)
        const std::vector<const CardDef*>& v = r == CardRarity::Rare ? s.run.pools.rare : r == CardRarity::Uncommon ? s.run.pools.uncommon : s.run.pools.common;
        return v.empty() ? nullptr : s.c->makeCard(v[neowRng.random((int32_t)v.size() - 1)], 0);
    }
    void neowCards(bool rareOnly, bool colorless) {                      // getRewardCards / getColorlessRewardCards, opened
        std::vector<Card*> got;
        for (int i = 0; i < 3; i++) {
            CardRarity r = neowRng.randomBoolean(0.33f) ? CardRarity::Uncommon : CardRarity::Common;   // rollRarity
            if (rareOnly) r = CardRarity::Rare; else if (colorless && r == CardRarity::Common) r = CardRarity::Uncommon;
            auto same = [&](Card* k) { for (Card* g : got) if (k && g->def == k->def) return true; return false; };
            Card* k = nullptr;
            for (int tries = 0; tries < 50; tries++) {
                k = colorless ? s.c->makeCard(colorlessCardFromPool(r, s.run.cardRng), 0) : neowCard(r);
                if (!same(k)) break;
            }
            if (k) got.push_back(k);
        }
        Screen::RwItem it; it.type = Screen::RwItem::Cards; it.cards = got;
        s.openEventRewards({it});
        s.openCardReward(0);
    }
    void grid2(const std::string& tip, bool transform) {                 // REMOVE_TWO / TRANSFORM_TWO_CARDS
        Screen::GridSel g; g.tip = tip; g.offer = purgeable(); g.need = 2; g.canCancel = false;
        g.done = [this, transform](const std::vector<int>& p) {
            if (p.size() < 2) return;
            const CardDef* d0 = s.c->masterDeck[p[0]]->def; const CardDef* d1 = s.c->masterDeck[p[1]]->def;
            int hi = std::max(p[0], p[1]), lo = std::min(p[0], p[1]);
            if (!transform) sfx::play("CARD_EXHAUST");
            removeCard(hi, !transform); removeCard(lo, !transform);
            if (transform) { obtainCard(transformCardDef(d0, s.run.pools, neowRng)); obtainCard(transformCardDef(d1, s.run.pools, neowRng)); }
        };
        s.openGridSelect(g);
    }
    void neowActivate(const NReward& r) {                                // NeowReward.activate
        switch (r.drawback) {
        case D_CURSE: { StsRandom tmp((int64_t)std::rand()); obtainCard(randomCurse(tmp)); break; }   // getCardWithoutRng(CURSE)
        case D_NO_GOLD: loseGold(P().gold); break;
        case D_TEN_PERCENT_HP_LOSS: loseMaxHp(hpBonus()); break;
        case D_PERCENT_DAMAGE: damage(P().currentHealth / 10 * 3, nullptr); break;
        default: break;
        }
        switch (r.type) {
        case N_UPGRADE_CARD: grid(NR(27), upgradable(), true, [this](int d) { upgradeCard(d); }); break;
        case N_REMOVE_CARD: grid(NR(23), purgeable(), false, [this](int d) { sfx::play("CARD_EXHAUST"); removeCard(d); }); break;
        case N_REMOVE_TWO: grid2(NR(24), false); break;
        case N_TRANSFORM_CARD: grid(NR(25), purgeable(), false, [this](int d) {
                                   const CardDef* was = s.c->masterDeck[d]->def; removeCard(d, false);
                                   obtainCard(transformCardDef(was, s.run.pools, neowRng)); }); break;
        case N_TRANSFORM_TWO_CARDS: grid2(NR(26), true); break;
        case N_RANDOM_COLORLESS_2: neowCards(true, true); break;
        case N_RANDOM_COLORLESS: neowCards(false, true); break;
        case N_THREE_RARE_CARDS: neowCards(true, false); break;
        case N_THREE_CARDS: neowCards(false, false); break;
        case N_HUNDRED_GOLD: sfx::play("GOLD_JINGLE"); gainGold(100); break;
        case N_TWO_FIFTY_GOLD: sfx::play("GOLD_JINGLE"); gainGold(250); break;
        case N_ONE_RANDOM_RARE_CARD: if (Card* k = neowCard(CardRarity::Rare)) obtainCard(k->def); break;
        case N_RANDOM_COMMON_RELIC: obtainRelic(returnRandomRelic(s.run.relicPools, RelicTier::Common, s.spawnContext())); break;
        case N_ONE_RARE_RELIC: obtainRelic(returnRandomRelic(s.run.relicPools, RelicTier::Rare, s.spawnContext())); break;
        case N_BOSS_RELIC:
            if (!s.run.relics.empty()) {                                       // loseRelic(the starter): off the bar and the room's list
                if (s.c && !s.c->relics.empty() && s.c->relics[0] == s.run.relics[0].def) {
                    s.c->relics.erase(s.c->relics.begin()); s.c->relicCounter.erase(s.c->relicCounter.begin()); s.c->relicState.erase(s.c->relicState.begin());
                }
                s.run.relics.erase(s.run.relics.begin());
            }
            obtainRelic(returnRandomRelic(s.run.relicPools, RelicTier::Boss, s.spawnContext()));
            for (auto& f : relicFlies) f.slot = (int)s.run.relics.size() - 1;
            break;
        case N_THREE_ENEMY_KILL:
            obtainRelic(findRelicDef("NeowsBlessing"));
            if (!s.run.relics.empty()) s.run.relics.back().counter = 3;  // NeowsLament.onEquip
            break;
        case N_TEN_PERCENT_HP_BONUS: gainMaxHp(hpBonus()); break;
        case N_TWENTY_PERCENT_HP_BONUS: gainMaxHp(hpBonus() * 2); break;
        case N_THREE_SMALL_POTIONS:
            sfx::play("POTION_1");
            rewards({potionReward(randomPotion()), potionReward(randomPotion()), potionReward(randomPotion())});
            break;
        }
    }
    // ======== SpireHeart (VictoryRoom after The Beyond's boss). The heart at (1300, floorY - 80), idle at 1.5x, its
    // maxbeat a HEART_SIMPLE and a light shake; the run's score as the damage dealt (calcScore(true)), split over the
    // Ironclad's six slashes (DamageHeartEffect: each after a further 0.05-0.2 s, 150 px about the heart's middle at
    // (1300, HEIGHT / 2 + 40), its sound, the image for 0.6 s, a StrikeEffect); then the total of every run's damage
    // (DMG_DEALT; there is no global count offline), and [Sleep]: the player dies into the victory DeathScreen. With all
    // three keys the heart rises away instead and [Approach Door] opens the door to The Ending (ending.inl).
    float leaveT = -1, leaveA = 0;                                       // eventFadeTimer (3 s), fadeColor's alpha
    int heartDmg = 0; long heartTotal = 0; float beatT = 0, beatDur = 1;
    struct HeartHit { float delay, x, y; AttackEffect fx; int dmg; bool done; };
    std::vector<HeartHit> heartHits;
    static constexpr float kHeartX = 1300, kHeartFeet = ShopRoomUi::kFloorG - 80, kHeartMidY = 1080 / 2 + 40;   // HEIGHT / 2 + 40 (the game's 1080-high screen)
    static std::string usNum(long v) {                                   // NumberFormat.getNumberInstance(Locale.US)
        std::string d = std::to_string(v), o;
        for (size_t i = 0; i < d.size(); i++) { if (i && (d.size() - i) % 3 == 0) o += ','; o += d[i]; }
        return o;
    }
    void heartBegin() {
        nasset = gfx::spineAsset("heart");
        if (nasset) {
            nsk = std::make_shared<spine::Skeleton>(nasset->data); nsd = std::make_shared<spine::AnimationStateData>(nasset->data);
            nst = std::make_shared<spine::AnimationState>(*nsd); nst->setAnimation("idle", true); nst->timeScale = 1.5f;
            if (const spine::Animation* an = nasset->data.findAnimation("idle")) beatDur = std::max(0.1f, an->duration);
        }
        heartDmg = s.runScore(true);                                     // GameOverScreen.calcScore(true)
        heartTotal = (long)g_prefs.get("DMG_DEALT") + heartDmg;          // playerPref DMG_DEALT
        g_prefs.put("DMG_DEALT", (int)heartTotal);
        setBody(D(0)); setOpts({opt(O(0))}); screen = 0;
    }
    void heartChoose() {
        if (screen == 0) { setBody(D(s.chr().heartText)); setOpts({opt(O(1))}); screen = 1; }   // getSpireHeartText
        else if (screen == 1) {
            setBody(std::string(D(1)) + num(heartDmg) + D(2)); setOpts({opt(O(0))}); screen = 2;
            const AttackEffect* kFx = s.chr().heartEffects;               // getSpireHeartSlashEffect
            int per = heartDmg / 6, rem = heartDmg % 6; float tmp = 0;
            for (int i = 0; i < 6; i++) {
                tmp += rnd(0.05f, 0.2f);
                heartHits.push_back({tmp, kHeartX + rnd(-150, 150), kHeartMidY + rnd(-150, 150), kFx[i], per + (rem > 0 ? 1 : 0), false});
                if (rem > 0) rem--;
            }
            const uint32_t sc = s.chr().slashColor;                     // BorderFlashEffect(getSlashAttackColor(), additive)
            Screen::Mvfx f{}; f.kind = 3; f.t = f.dur = 1; f.r = (sc >> 16 & 255) / 255.0f; f.g = (sc >> 8 & 255) / 255.0f; f.b = (sc & 255) / 255.0f; s.mvfx.push_back(f);
        } else if (screen == 2 && s.run.doorReady()) {                    // GO_TO_ENDING: the heart rises, a door behind it
            leaveT = 3; s.screenShake(100, 2.0f); s.rumble(5);           // HIGH, XLONG; then rumble(5)
            setBody(std::string(D(11)) + D(12) + D(13) + D(14)); setOpts({opt(O(3))}); screen = 4;
        } else if (screen == 4) {                                        // [Approach Door]: DoorUnlockScreen.open(true)
            dialogShown = false; opts.clear(); s.openDoor();
        } else if (screen == 2) {                                        // DEATH: no global count, so DESCRIPTIONS 3, 4, 7
            setBody(std::string(D(3)) + usNum(heartTotal) + D(4) + D(7)); setOpts({opt(O(2))}); screen = 3;
        } else {                                                         // [Sleep]: isDying, a new DeathScreen in the VictoryRoom
            dialogShown = false; opts.clear();
            s.startDeath(true);
        }
    }
    void tickHeart(float dt) {
        if (!nst) return;
#if defined(STS3DS_DEV)
        { static float w = 0; if (dev::enddemo && dialogShown && (w += dt) > (screen == 4 ? 4 : 2.5f)) { w = 0; heartChoose(); } }
#endif
        if (leaveT >= 0) {
            leaveT = std::max(0.0f, leaveT - dt); leaveA = ease::follow(leaveA, 1, dt * 3);
            nst->timeScale = ease::lerp(0.8f, 1.5f, ease::fade(leaveT / 3));
        }
        const float before = beatT; beatT += dt * nst->timeScale;
        const float kMax = 0.3666f;                                      // the idle's maxbeat event (HeartAnimListener)
        if (std::floor((before - kMax) / beatDur) != std::floor((beatT - kMax) / beatDur) && !s.deathUp()) {
            sfx::play("HEART_SIMPLE", 0.75f, 1 + frand(-0.05f, 0.05f)); s.screenShake(20, 0.3f);           // playAV(-0.05..0.05, 0.75); LOW, SHORT
        }
        nst->update(dt);
        for (auto& h : heartHits) if (!h.done && (h.delay -= dt) < 0) {
            h.done = true;
            const float x = Screen::gx(h.x), y = Screen::gy(h.y);
            Screen::Mvfx m{}; m.kind = 0; m.t = m.dur = 0.6f; m.x = x; m.y = y; m.r = m.g = m.b = 1;
            switch (h.fx) {
            case AttackEffect::SlashHeavy: m.spr = spr::atk_slash_heavy; sfx::play("ATTACK_HEAVY"); break;
            case AttackEffect::Fire: m.spr = spr::atk_fire; sfx::play("ATTACK_FIRE"); break;
            case AttackEffect::Poison: m.spr = spr::atk_poison; sfx::play("ATTACK_POISON"); break;          // the Silent's
            case AttackEffect::SlashDiagonal: m.spr = spr::atk_slash_light; sfx::play("ATTACK_FAST"); break;
            case AttackEffect::BluntLight: m.spr = spr::atk_blunt_light; sfx::play("BLUNT_FAST"); break;   // the Watcher's
            default: m.spr = spr::atk_blunt_heavy; m.rot = rnd(0, 360); sfx::play("BLUNT_HEAVY"); break;
            }
            s.mvfx.push_back(m);
            char b[16]; std::snprintf(b, sizeof b, "%d", h.dmg);          // StrikeEffect: the number and the impact
            popup(x, y, b, kCream, true);
            s.impactBurstAt(x, y, false);
            s.screenShake(h.dmg < 5 ? 20 : h.dmg < 20 ? 50 : 100);      // StrikeEffect: LOW / MED / HIGH, SHORT
        }
    }
    void drawHeart() {
        if (!nsk || !nasset) return;
        if (leaveA > 0) C2D_DrawRectSolid(-8, 0, 0.49f, 416, 240, C(0, 0, 0, (u8)(255 * leaveA)));
        nst->apply(*nsk); nsk->finish();
        gfx::spineDraw(*nsk, *nasset, Screen::gx(kHeartX), Screen::gy(leaveT < 0 ? kHeartFeet : ease::lerp(1080 + 80, kHeartFeet, ease::pow2Out(leaveT / 3))), Screen::kSpineScale);
    }
    void drawNeow(float z) {                                             // the npc at (1534, floorY - 60)
        if (nsk && nasset) {
            nst->apply(*nsk); nsk->finish();
            gfx::spineDraw(*nsk, *nasset, Screen::gx(1534), Screen::gy(ShopRoomUi::kFloorG - 60), Screen::kSpineScale);
        }
        (void)z;
    }
    void drawActTitle(float z) {                                         // LevelTransitionTextOverlayEffect, higher
        if (titleT <= 0) return;
        float a = titleT > 4 ? 1 - ease::pow5Out((titleT - 4) / 4) : std::min(1.0f, Screen::fade(titleT / 2.5f));
        if (a <= 0.01f) return;
        // (raised to just under the bar, so Neow's bubble below stays clear of it)
        soft(true); ui::setOutlineAlpha(0.85f * a);                      // no depth written (its edges cut out what came after); the outline fades first
        ui::setShadow(1, 0.25f);                                         // SCP_cardDescFont: no border, a shadow
        drawTextInkCentred(F_BOLD, spr::kDungeonText[2], 200, 36, z, C(135, 206, 235, (u8)(255 * a)), 1, false);   // BLUE_TEXT_COLOR
        ui::setShadow(0, 0);
        ui::setOutlineColor(0);                                          // dungeonTitleFont: a black border (0.5)
        drawTextInkCentred(F_BANNER, spr::kDungeonText[3], 200, 57, z + 0.001f, (kGold & 0x00FFFFFF) | ((u32)(255 * a) << 24));
        ui::setOutlineColor(0); ui::setOutlineAlpha(0.85f); soft(false);
    }

    // ======== Match and Keep (GremlinMatchGame)
    struct MCard { Card* c; float x, y, tx, ty, w, tw; bool faceUp = false; float flip = 0; bool gone = false; };
    std::vector<MCard> mcards; int chosen = -1, hovered = -1, attempts = 5, mFocus = 0; float mWait = 0; bool mDone = false; int mPress = -1;
    void dealMatch() {
        std::vector<const CardDef*> defs;
        auto byRarity = [&](CardRarity r) -> const CardDef* {             // AbstractDungeon.getCard(rarity): cardRng
            const std::vector<const CardDef*>& v = r == CardRarity::Rare ? s.run.pools.rare : r == CardRarity::Uncommon ? s.run.pools.uncommon : s.run.pools.common;
            return v.empty() ? nullptr : v[s.run.cardRng.random((int32_t)v.size() - 1)];
        };
        defs.push_back(byRarity(CardRarity::Rare)); defs.push_back(byRarity(CardRarity::Uncommon)); defs.push_back(byRarity(CardRarity::Common));
        defs.push_back(a15() ? randomCurse(s.run.cardRng) : colorlessCardFromPool(CardRarity::Uncommon, s.rngs.shuffleRng));   // returnColorlessCard (shuffleRng); a second curse from ascension 15
        defs.push_back(randomCurse(s.run.cardRng));                     // returnRandomCurse (cardRng)
        defs.push_back(findCardDef(s.chr().startCardForEvent));          // getStartCardForEvent
        std::vector<Card*> cs;
        for (int pass = 0; pass < 2; pass++) for (const CardDef* d : defs) if (d) cs.push_back(s.offerCard(d, false));
        s.rngs.miscRng.shuffleLikeCardGroup(cs.data(), (int)cs.size());
        for (Card* k : cs) { MCard m; m.c = k; m.x = m.tx = 160; m.y = m.ty = 300; m.w = m.tw = 46; mcards.push_back(m); }
    }
    void placeMatch() {                                                   // placeCards: i % 4 across, i % 3 down
        for (int i = 0; i < (int)mcards.size(); i++) { mcards[i].tx = 49 + (i % 4) * 74; mcards[i].ty = 61 + (i % 3) * 72; mcards[i].tw = 46; mcards[i].faceUp = false; }
        mFocus = 0;
    }
    int matchAt(int px, int py) const {
        for (int i = (int)mcards.size() - 1; i >= 0; i--) {
            const MCard& m = mcards[i]; if (m.gone) continue;
            if (std::fabs(px - m.x) < m.w / 2 && std::fabs(py - m.y) < m.w * 0.7f) return i;
        }
        return -1;
    }
    void flipMatch(int i) {
        if (i < 0 || mWait > 0 || mDone || mcards[i].gone || mcards[i].faceUp) return;
        mcards[i].faceUp = true; mcards[i].flip = 1; sfx::play("CARD_SELECT");
        if (chosen < 0) { chosen = i; return; }
        hovered = i;
        if (!std::strcmp(mcards[chosen].c->def->id, mcards[i].c->def->id)) {
            mWait = 1.0f; mcards[chosen].tx = 130; mcards[i].tx = 190; mcards[chosen].ty = mcards[i].ty = 120; mcards[chosen].tw = mcards[i].tw = 70;
        } else mWait = 1.25f;
    }
    void tickMatch(float dt) {
        for (auto& m : mcards) {
            m.x += (m.tx - m.x) * std::min(1.0f, dt * 9); m.y += (m.ty - m.y) * std::min(1.0f, dt * 9); m.w += (m.tw - m.w) * std::min(1.0f, dt * 9);
            m.flip = std::max(0.0f, m.flip - dt * 5);
        }
        if (screen != 2) return;
        if (mWait > 0) {
            mWait -= dt;
            if (mWait <= 0 && !mDone) {
                mWait = 0;
                if (chosen >= 0 && hovered >= 0) {
                    if (!std::strcmp(mcards[chosen].c->def->id, mcards[hovered].c->def->id)) {
                        mcards[chosen].gone = mcards[hovered].gone = true;
                        obtainCard(mcards[chosen].c->def, 0);
                    } else { mcards[chosen].faceUp = mcards[hovered].faceUp = false; mcards[chosen].flip = mcards[hovered].flip = 1; }
                }
                chosen = hovered = -1;
                if (--attempts == 0) { mDone = true; mWait = 1; }
            } else if (mWait <= 0 && mDone) {                              // CLEAN_UP, then COMPLETE
                for (auto& m : mcards) { m.tx = 160; m.ty = 320; m.tw = 23; }
                screen = 3; mWait = 1.0f;
            }
        } else if (mDone && screen == 2) { screen = 3; mWait = 1; }
    }

    // ======== Wheel of Change (GremlinWheelGame)
    int wheelResult = 0, wheelPhase = 0; float wheelResultAngle = 0, wheelAngle = 0, wheelT = 0, wheelTmp = 0, wheelBtnY = 300, wheelY = -200, wheelA = 0; bool wheelPress = false, wheelGray = false;
    void tickWheel(float dt) {
        switch (wheelPhase) {
        case 1:                                                          // bounce in (2 s), the button rising
            wheelT += dt; { float u = std::min(1.0f, wheelT / 2); wheelA = ease::fade(u); wheelY = -200 + (kWheelY + 200) * ease::gdxBounceOut(u); }
            if (wheelT >= 2) { wheelPhase = 2; wheelT = 0; }
            break;
        case 2: wheelBtnY += (150 - wheelBtnY) * std::min(1.0f, dt * 9); break;   // waiting for the press
        case 3:                                                          // spinning 2 s at 1500 deg/s
            wheelT += dt; wheelAngle += 1500 * dt; wheelBtnY += (330 - wheelBtnY) * std::min(1.0f, dt * 9);
            if (wheelT >= 2) { wheelPhase = 4; wheelT = 3; wheelTmp = wheelResultAngle; }
            break;
        case 4: {                                                        // elasticIn from -180 to the result over 3 s
            wheelT -= dt; float a = std::max(0.0f, wheelT / 3);
            wheelAngle = wheelTmp + (-180 - wheelTmp) * ease::elasticIn(a);
            if (wheelT <= 0) { wheelAngle = wheelTmp; wheelPhase = 5; wheelT = 1; }
            break; }
        case 5: wheelT -= dt; if (wheelT <= 0) { wheelPhase = 6; wheelT = 1; } break;   // a beat on the result
        case 6:                                                          // swing out (1 s), then the dialog
            wheelT -= dt; { float u = std::max(0.0f, wheelT); wheelA = ease::fade(u); wheelY = -200 + (kWheelY + 200) * u; }
            if (wheelT <= 0) { wheelPhase = 7; preApplyWheel(); }
            break;
        default: break;
        }
    }
    static constexpr float kWheelY = 128;
    void preApplyWheel() {                                               // preApplyResult
        dialogShown = true; dialogT = 0.5f; screen = 2;
        switch (wheelResult) {
        case 0: setBody(D(1)); setOpts({opt(O(1))}); gainGold(goldAmt); break;
        case 1: setBody(D(2)); setOpts({opt(O(2))}); break;
        case 2: setBody(D(3)); setOpts({opt(O(3))}); break;
        case 3: setBody(D(4)); setOpts({opt(O(4))}); break;
        case 4: setBody(D(5)); setOpts({opt(O(5))}); break;
        default: setBody(D(6)); setOpts({opt(O(6) + num((int)(P().maxHealth * (a15() ? 0.15f : 0.1f))) + O(7))}); wheelGray = true; break;
        }
    }
    void applyWheel() {                                                  // applyResult
        screen = 3; leaveOpt(O(8));
        switch (wheelResult) {
        case 0: break;
        case 1: rewards({relicReward(screenlessRelic(relicTier()))}); break;
        case 2: heal(P().maxHealth); break;
        case 3: obtainCard(findCardDef("Decay")); break;
        case 4: if (!purgeable().empty()) grid(O(9), purgeable(), false, [this](int d) { removeCard(d); }); break;
        default: setBody(D(7)); sfx::play("ATTACK_DAGGER_6"); sfx::play("BLOOD_SPLAT"); damage((int)(P().maxHealth * (a15() ? 0.15f : 0.1f)), nullptr); break;
        }
    }
    bool onSpin(int px, int py) const { return std::fabs(px - 160) < 70 && std::fabs(py - wheelBtnY) < 50; }

    // ======== update
    void tick() override {
        const float dt = 1.0f / 60;
        t += dt; dialogT += dt;
        // NeowReward.update: saveIfAppropriate(POST_NEOW) once the blessing is done (a card pick: once it is picked)
        if (ev == Neow && screen == 99 && !neowSaved && s.viewPile != 5) { neowSaved = true; s.saveRun(Screen::SAVE_POST_NEOW); }
        if (dead) deadT += dt;
        if (dialogShown && (wordT -= dt) <= 0 && shown < words.size() && dialogT > 0.6f) {   // a word every 0.02 s
            wordT = 0.02f; shown++;
            while (shown < words.size() && words[shown - 1].s == "NL") shown++;
        }
        for (size_t i = 0; i < shown; i++) { Word& w = words[i]; w.a = std::min(1.0f, w.a + dt * 6); w.rise = std::min(1.0f, w.rise + dt * 5); }
        if (optT > 0) optT = std::max(0.0f, optT - dt);
        for (int i = 0; i < (int)opts.size(); i++) { float g = i == focus ? 1.0f : 0.0f; opts[i].lit += (g - opts[i].lit) * std::min(1.0f, dt * 10); }
        // EventBgParticle: 10% a frame on each screen
        for (int sc = 0; sc < 2; sc++) if (rnd(0, 1) < 0.1f) {
            Blob b; b.spr = rndi(1) ? spr::ev::bgp1 : spr::ev::bgp2; b.rot = rnd(0, 360); b.off = rnd(600, 670);
            b.av = rnd(0.01f, 7) + b.off / 300; b.scale = rnd(0.3f, 3) + b.off / 900; b.dur = 20; b.g = (u8)(255 * rnd(0.05f, 0.1f)); b.a = 0; b.top = sc == 0;
            blobs.push_back(b);
        }
        for (size_t i = 0; i < blobs.size();) {
            Blob& b = blobs[i]; b.dur -= dt; b.rot += dt * b.av;
            b.a = b.dur > 16 ? 0.3f * ease::fade((20 - b.dur) / 4) : b.dur < 4 ? 0.3f * ease::fade(b.dur / 4) : 0.3f;
            if (b.dur < 0) blobs.erase(blobs.begin() + i); else i++;
        }
        // RainingGoldEffect -> TouchPickupGold: falling from above the top screen, bouncing, chiming as they land
        if (goldLeft > 0 && (goldT -= dt) < 0) {
            int n = std::min(goldLeft, goldMin + rndi(goldMax - goldMin)); goldLeft -= n;
            for (int i = 0; i < n; i++) {
                Coin c; c.top = true; c.spr = rndi(1) ? spr::ev::coin1 : spr::ev::coin2;
                c.x = rnd(400 * 0.3f, 400 * 0.95f); c.y = -rnd(0.1f, 0.3f) * 240; c.vx = 0; c.vy = 0.2f * 0.208f * 60; c.rot = rnd(0, 6.28f); c.av = rnd(-6, 6);
                c.landY = rnd(170, 205); c.bounces = rndi(3) != 0; c.bounced = !c.bounces; c.bounceY = rnd(1, 4) * 0.208f * 60; c.bounceX = rnd(-3, 3) * 0.208f * 60; c.life = 0;
                coins.push_back(c);
            }
            goldT = rnd(0, 0.3f);
        }
        for (size_t i = 0; i < coins.size();) {
            Coin& c = coins[i]; c.life += dt;
            if (c.life < 0) { i++; continue; }
            c.x += c.vx * dt; c.y += c.vy * dt; c.vy += 0.3f * 0.208f * 3600 * dt; c.rot += c.av * dt;
            if (c.y > c.landY) {
                if (c.bounced) {                                          // picked up: the chime and its shine
                    static const char* const kG[3] = {"GOLD_GAIN", "GOLD_GAIN_3", "GOLD_GAIN_5"}; sfx::playVar(kG[rndi(2)], 0.1f);
                    for (int k = 0; k < 4; k++) { float a = rnd(0, 6.28f); sparks.push_back({c.x, c.y, std::cos(a) * 40, std::sin(a) * 40, 0.4f, 0.4f, 1.5f, C(255, 220, 110), true}); }
                    coins.erase(coins.begin() + i); continue;
                }
                if (rndi(1) == 0) c.bounced = true;
                c.y = c.landY; c.vy = -c.bounceY; c.vx = c.bounceX; c.bounceY *= 0.5f; c.bounceX *= 0.3f;
            }
            i++;
        }
        for (size_t i = 0; i < sparks.size();) { Spark& e = sparks[i]; e.x += e.vx * dt; e.y += e.vy * dt; e.vx *= 0.97f; e.vy *= 0.97f; e.life -= dt; if (e.life <= 0) sparks.erase(sparks.begin() + i); else i++; }
        for (size_t i = 0; i < nums.size();) { Num& n = nums[i]; n.y += n.vy * dt; n.vy *= 0.97f; n.life -= dt; if (n.life <= 0) nums.erase(nums.begin() + i); else i++; }
        if (hitT > 0) hitT = std::max(0.0f, hitT - dt * 2.5f);
        if (healT > 0) healT = std::max(0.0f, healT - dt * 2);
        if (burnT >= 0) {
            float before = burnT; burnT -= dt;
            if (burn && before >= 0.5f && burnT < 0.5f) s.purgeBurst(burn, 200, 120, 0.9f);   // the card fades: the curls
            if (burnT < 0) burn = nullptr;
        }
        if (shineT >= 0) {                                               // the clanks are the Screen's (upgradeShine)
            shineT += dt;
            if (shineT >= 2.5f) { shineT = -1; shine = shine2 = nullptr; }
        }
        for (size_t i = 0; i < showns.size();) {                         // together, each at its own spot
            Shown& h = showns[i];
            h.t += dt;
            if (h.obtain && h.t >= 2 && h.t - dt < 2) sfx::play("CARD_OBTAIN");   // SoulGroup.obtain
            if (h.tx >= 0) { const float k = std::min(1.0f, dt * 6); h.x += (h.tx - h.x) * k; h.y += (h.ty - h.y) * k; }   // cardLerpSnap
            float end = h.obtain ? 2.6f : 2.5f;                          // ShowCardAndObtain 2 s, then the soul; Briefly 2.5 s
            if (h.t >= end) {
                if (h.obtain) { landings.push_back({rnd(150, 190), 0}); }
                showns.erase(showns.begin() + i); continue;
            }
            i++;
        }
        for (size_t i = 0; i < landings.size();) {
            landings[i].second += dt;
            if (landings[i].second >= 0.45f) { s.iconPop[3] = 1.3f; landings.erase(landings.begin() + i); continue; }
            i++;
        }
        for (size_t i = 0; i < relicFlies.size();) { relicFlies[i].t += dt; if (relicFlies[i].t >= 1.1f) { if (relicFlies[i].slot < (int)s.run.relics.size()) s.run.relics[relicFlies[i].slot].flash = 2; relicFlies.erase(relicFlies.begin() + i); } else i++; }
        s.flyingSlots.clear(); for (auto& f : relicFlies) s.flyingSlots.push_back(f.slot);
        // the focused option's card, made once for the preview
        const CardDef* pd = focus >= 0 && focus < (int)opts.size() ? opts[focus].card : nullptr;
        int pu = pd ? opts[focus].cardUp : 0;
        if (pd != previewDef || pu != previewUp) { previewDef = pd; previewUp = pu; preview = pd ? s.c->makeCard(pd, pu) : nullptr; }
        if (ev == MatchKeep) tickMatch(dt);
        if (ev == MatchKeep && screen == 3 && mWait > 0) {
            mWait -= dt;
            if (mWait <= 0) { dialogShown = true; dialogT = 0.5f; setBody(D(1)); leaveOpt(O(1)); screen = 4; }
        }
        if (ev == Wheel) tickWheel(dt);
        if (ev == Neow) { if (nst) nst->update(dt); if (titleT > 0) titleT -= dt; }
        if (ev == Heart) tickHeart(dt);
        if (ev == Joust && joustT != 0 && (joustT -= dt) < 0) {          // the clangs: HIGH/MED, MED/SHORT, MED/LONG
            clangs++;
            if (clangs == 1) { s.screenShake(100, 0.5f); sfx::play("BLUNT_HEAVY"); joustT = 1.0f; }
            else if (clangs == 2) { s.screenShake(50, 0.3f); sfx::play("BLUNT_FAST"); joustT = 0.25f; }
            else { s.screenShake(50, 1.0f); sfx::play("BLUNT_HEAVY"); joustT = 0; }
        }
#if defined(STS3DS_DEV) && defined(STS3DS_EVENTDEMO)
        demo(dt);
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_WALK)
        walkEvent(dt);
#endif
    }
#if defined(STS3DS_DEV) && defined(STS3DS_WALK)
    // dev walk: through any event (Neow included): every 3 s its first open option; a grid select takes its first card
    float walkT = 0;
    void walkEvent(float dt) {
        if ((walkT += dt) < 3.0f || s.deathUp()) return;
        walkT = 0;
        if (s.viewPile == 5) { if (!s.gsel.confirmUp) s.gridPick(0); else s.gridConfirm(); return; }
        if (s.rwMode != Screen::RW_NONE || s.viewPile) return;
        for (int i = 0; i < (int)opts.size(); i++) if (!opts[i].disabled) { choose(i); return; }
    }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_EVENTDEMO)
    // dev: `make eventdemo=N`: picks option N - 1 after the body is typed (0: wait), then plays Match and Keep / spins
    float demoT = 0; int demoStep = 0;
    void demo(float dt) {
        demoT += dt;
        if (STS3DS_EVENTDEMO == 0) return;
        if (s.viewPile == 5) {                                           // a grid select: the first card, then Confirm
            static float gt = 0; gt += dt;
            if (gt > 1.5f && !s.gsel.confirmUp) s.gridPick(0);
            if (gt > 2.5f) { s.gridConfirm(); gt = 0; }
            return;
        }
        if (ev == Heart && demoStep >= 1 && demoT > 4.0f && !opts.empty() && !s.deathUp()) { choose(0); demoT = 0; return; }   // through to [Sleep]
        if (demoStep == 0 && demoT > 4.0f) { demoStep = 1; focus = std::min((int)opts.size() - 1, STS3DS_EVENTDEMO - 1); choose(focus); demoT = 0; }
        if (demoStep == 1 && demoT > 4.0f && ev != MatchKeep && ev != Wheel && dialogShown && !opts.empty() && s.rwMode == Screen::RW_NONE && !s.viewPile) { demoStep = 2; focus = 0; choose(0); return; }
        if (ev == MatchKeep && screen == 1 && demoT > 2.5f) { choose(0); demoT = 0; }
        if (ev == MatchKeep && screen == 2 && mWait <= 0 && demoT > 1.2f) { flipMatch(mFocus); mFocus = (mFocus + 1) % (int)mcards.size(); while (mcards[mFocus].gone) mFocus = (mFocus + 1) % (int)mcards.size(); demoT = 0; }
        if (ev == Wheel && wheelPhase == 2 && demoT > 7.0f) { wheelPhase = 3; wheelT = 0; sfx::play("WHEEL"); }
    }
#endif

    // ======== input
    float optY(int i) const {                                            // the stack centred under the icon row
        const float h = kOptH + kOptGap, total = opts.size() * h - kOptGap;
        return 22 + (218 - total) / 2 + i * h;
    }
    static constexpr float kOptH = 38, kOptGap = 6, kOptX = 8, kOptW = 304;
    int optAt(int px, int py) const {
        for (int i = 0; i < (int)opts.size(); i++) if (px >= kOptX && px < kOptX + kOptW && py >= optY(i) && py < optY(i) + kOptH) return i;
        return -1;
    }
    bool input(u32 down, u32 up, u32 held) override {
        if (s.rwMode != Screen::RW_NONE) return false;
        touchPosition tp; hidTouchRead(&tp);
        if (dead) {                                                     // the death screen waits for the run layer: a new run
            if (deadT > 1.5f && (down & (KEY_A | KEY_TOUCH))) { s.runOver(); s.run.active = false; s.beginRun(); }
            return true;
        }
        if (ev == MatchKeep && screen == 2) {
            int n = (int)mcards.size();
            auto step = [&](int d) { for (int k = 0; k < n; k++) { mFocus = (mFocus + d + n) % n; if (!mcards[mFocus].gone) break; } };
            auto at = [&](int col, int row) { for (int i = 0; i < n; i++) if (i % 4 == col && i % 3 == row && !mcards[i].gone) return i; return -1; };
            if (down & (KEY_DLEFT | KEY_DRIGHT | KEY_DUP | KEY_DDOWN)) {
                int col = mFocus % 4, row = mFocus % 3;
                for (int k = 0; k < 4; k++) {
                    if (down & KEY_DLEFT) col = (col + 3) % 4; if (down & KEY_DRIGHT) col = (col + 1) % 4;
                    if (down & KEY_DUP) row = (row + 2) % 3; if (down & KEY_DDOWN) row = (row + 1) % 3;
                    int j = at(col, row); if (j >= 0) { mFocus = j; break; }
                }
                if (mcards[mFocus].gone) step(1);
                return true;
            }
            if (down & KEY_A) { flipMatch(mFocus); return true; }
            if (down & KEY_TOUCH) { mPress = matchAt(tp.px, tp.py); if (mPress >= 0) { mFocus = mPress; return true; } return false; }
            if (mPress >= 0 && (up & KEY_TOUCH)) { int i = mPress; mPress = -1; flipMatch(i); return true; }
            return mPress >= 0;
        }
        if (ev == Wheel && wheelPhase == 2) {
            auto spin = [&] { wheelPhase = 3; wheelT = 0; wheelPress = false; sfx::play("WHEEL"); };
            if (down & KEY_A) { spin(); return true; }
            if (down & KEY_TOUCH) { if (onSpin(tp.px, tp.py)) { wheelPress = true; return true; } return false; }
            if (wheelPress && (held & KEY_TOUCH)) { if (!onSpin(tp.px, tp.py)) wheelPress = false; return true; }
            if (wheelPress && (up & KEY_TOUCH)) { spin(); return true; }
            return false;
        }
        if (!dialogShown || opts.empty() || optT > 0.4f) return false;
        int n = (int)opts.size();
        if (down & KEY_DUP) { focus = (focus + n - 1) % n; sfx::play("UI_HOVER"); return true; }
        if (down & KEY_DDOWN) { focus = (focus + 1) % n; sfx::play("UI_HOVER"); return true; }
        if (down & KEY_A) { pressT = 0.12f; choose(focus); return true; }
        if (down & KEY_TOUCH) { int i = optAt(tp.px, tp.py); if (i >= 0) { focus = i; pressed = i; return true; } return false; }
        if (pressed >= 0 && (held & KEY_TOUCH)) { if (optAt(tp.px, tp.py) != pressed) pressed = -1; return true; }
        if (pressed >= 0 && (up & KEY_TOUCH)) { int i = pressed; pressed = -1; pressT = 0.12f; choose(i); return true; }
        return false;
    }
    float pressT = 0;

    // ======== drawing: the top screen
    C2D_Image artImg(int i) const { return img(art, i); }
    bool hasArt() const { return art != nullptr; }
    void drawBlobs(bool top, float z) {
        additive(false);
        C2D_Image im[2] = {img(g_event, spr::ev::bgp1), img(g_event, spr::ev::bgp2)};
        const float k = top ? kGame : 320.0f / 1920;
        const float cx = top ? 200 : 160, cy = 120;
        soft(true);                                                      // half-clear blobs: colour-only
        for (const Blob& b : blobs) if (b.top == top && b.a > 0) {
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(0, b.g, b.g, (u8)(255 * b.a)), 1);
            // drawn round a pivot offX left of the middle: a slow orbit about the screen's centre
            float r = b.rot * 3.14159265f / 180, ox = -b.off * k, px = cx + ox * std::cos(r), py = cy - ox * std::sin(r);
            C2D_Image& m = im[b.spr == spr::ev::bgp1 ? 0 : 1];
            drawCentred(m, px, py, z, -r, &ti, b.scale * k * 2.2f, b.scale * k * 2.2f);
        }
        soft(false);
    }
    // a black wash from the panel's soft block (its edges soften the wash's own)
    static void shade(float x, float y, float w, float h, float z, float a) {
        C2D_ImageTint t; C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * std::min(1.0f, a))), 1);
        soft(true);                                                      // its soft edge: colour-only
        C2D_DrawImageAt(img(g_event, spr::ev::panel), x, y, z, &t, w / 128.0f, h / 64.0f);
        soft(false);
    }
    float fadeIn(float delay, float dur = 0.35f) const { return std::max(0.0f, std::min(1.0f, (dialogT - delay) / dur)); }
    // RoomEventDialog's smudge, used by both kinds: black from the top down past the text (or the picture), then a
    // soft fade into the room (the panel block's soft edge, stretched)
    float textBottom(float y0) const { return y0 + (words.empty() ? 0 : words.back().y + bodyLh); }
    void topFade(float bottom, float z) {
        float a = fadeIn(0);
        // its edge is h / 8: black to just under bottom, then soft. Port: 25 px further down than it was, so the black
        // reaches a little past the text before it fades into the room
        const float h = bottom + 40 + 55;
        shade(-30, -40, 460, h, z, 0.88f * a);
    }
    void drawPicture(float z) {
        float ia = fadeIn(0.3f, 0.4f);
        if (ia <= 0) return;
        float sw = backOut(std::min(1.0f, (dialogT - 0.3f) / 0.5f)), rot = (1 - sw) * -0.06f, sc = (0.92f + 0.08f * sw) * kPicK;
        float shx = hitT > 0 ? std::sin(t * 70) * 3 * hitT : 0;
        float dim = preview || hoveredRelic() ? 0.45f : 1;
        C2D_ImageTint ti;                                                // (citro2d mixes toward the tint: black darkens, red flashes)
        if (hitT > 0.01f) C2D_PlainImageTint(&ti, C(255, 40, 30, (u8)(255 * ia)), 0.55f * hitT);
        else C2D_PlainImageTint(&ti, C(0, 0, 0, (u8)(255 * ia)), 1 - dim);
        if (hasArt()) drawCentred(artImg(picIdx), kImgCX + shx, kImgCY, z, rot, &ti, sc, sc);
        C2D_ImageTint ft; C2D_AlphaImageTint(&ft, ia);                    // borderColor: the frame with the title
        drawCentred(img(g_event, spr::ev::frame), kImgCX + shx, kImgCY, z + 0.002f, rot, &ft, sc, sc);
        if (healT > 0) {
            additive(true); C2D_ImageTint h; C2D_PlainImageTint(&h, C(120, 255, 90, (u8)(120 * healT)), 1);
            drawCentred(img(g_camp, spr::camp::smoke1), kImgCX, kImgCY, z + 0.003f, 0, &h, 1.3f, 1.3f); additive(false);
        }
    }
    void drawTitle(float z) {
        float a = fadeIn(0.15f);
        if (a <= 0 || !tx) return;
        C2D_Image rb = img(g_event, spr::ev::ribbon);
        // the cloth is the art's rows 1-15 (its tail hangs below on the left); stretched to hold the name with room for
        // its folded ends, and tall enough for 11 px
        // centred on the frame, a little wider than it (or the name), its middle on the frame's top edge
        const float rw0 = rb.subtex->width, frameW = 155 * kPicK, tw = textWidth(F_SMALL, tx->name);
        // packed at 0.32 of the art; drawn at 0.27 tall (1.35 x the old 0.2), so it is only ever scaled down
        const float kx = std::max(frameW + 16, tw + 38) / rw0, ky = 1.35f * 0.2f / 0.32f, kyO = 1.35f;
        const float w = rw0 * kx, frameTop = kImgCY - 155 * kPicK / 2;
        const float rx = std::max(1.0f, kImgCX - w / 2), ry = frameTop - 8 * kyO - 1;
        C2D_ImageTint rt; C2D_AlphaImageTint(&rt, a);
        C2D_DrawImageAt(rb, rx, ry, z, &rt, kx, ky);
        u32 col = C(255, 213, 99);                                       // titleColor (1, 0.835, 0.39)
        ui::setOutlineColor(C(40, 26, 14));
        drawTextInkCentred(F_SMALL, tx->name, rx + w / 2, ry + 8 * kyO, z + 0.001f, (col & 0x00FFFFFF) | ((u32)(255 * a) << 24));
        ui::setOutlineColor(0);
    }
    void drawBody(float z, float x0, float y0) {
        for (size_t i = 0; i < shown && i < words.size(); i++) {
            const Word& w = words[i]; if (w.x < 0 || w.a <= 0) continue;
            float ox = 0, oy = (1 - ease::pow3Out(w.rise)) * 4;
            if (w.fx == 1) { ox = rnd(-1, 1) * 0.8f; oy += rnd(-1, 1) * 0.8f; }
            if (w.fx == 2) oy += std::sin(t * 4 + w.x * 0.05f) * 1.6f;
            ui::setShadow(1, 0.25f);   // charDescFont: no border, a shadow
            drawText(bodyF, w.s.c_str(), std::floor(x0 + w.x + ox + 0.5f), y0 + w.y + oy, z, (w.col & 0x00FFFFFF) | ((u32)(255 * w.a) << 24), 0, false);
            ui::setShadow(0, 0);
        }
    }
    const RelicDef* hoveredRelic() const { return focus >= 0 && focus < (int)opts.size() && dialogShown ? opts[focus].relic : nullptr; }
    void drawPreview(float z) {                                          // renderCardPreview / renderRelicPreview, over the picture
        if (!dialogShown || optT > 0.3f) return;
        if (preview) {
            const float w = 96; float a = 1;
            float x = std::max(6.0f, kImgCX - w / 2 - (hoveredRelic() ? 22 : 0)), y = kImgCY - w * 0.7f + 2;
            drawCardFace(preview, x, y, z, w, a);
        }
        if (const RelicDef* r = hoveredRelic()) {
            float rx = preview ? kImgCX + 46 : kImgCX, ry = kImgCY - 22;
            additive(true); C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 220, 140, 70), 1);
            drawCentred(img(g_camp, spr::camp::smoke1), rx, ry, z, 0, &g, 1.2f, 1.2f); additive(false);
            drawCentred(Screen::relicImgL(r), rx, ry + std::sin(t * 2) * 2, z + 0.002f, 0, nullptr, 1, 1);
            if (!preview) {
                const spr::RelicText* rt = Screen::relicText(r);
                if (rt) ShopRoomUi::tipBox(6, ry + 30, 116, rt->name, relicDescription(r, rt->desc, rt->descCount, ".").c_str(), z + 0.004f);
            }
        }
    }
    void drawFx(float z) {
        soft(true);                                                      // the numbers, sparks and coins: colour-only
        for (const Num& n : nums) {                                      // the hop of a heal / hit number
            float a = std::min(1.0f, n.life * 2);
            ui::setOutlineColor(C(64, 64, 64));   // damageNumberFont borderColor DARK_GRAY
            drawTextInkCentred(F_BIG, n.s.c_str(), n.x, n.y, z, (n.col & 0x00FFFFFF) | ((u32)(255 * a) << 24));
            ui::setOutlineColor(0);
        }
        additive(true);
        C2D_Image d = img(g_sheet, spr::vfx_blurDot2);
        for (const Spark& e : sparks) if (e.top) {
            float u = e.life / e.dur, a = std::min(1.0f, u * 2);
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, (e.col & 0x00FFFFFF) | ((u32)(255 * a) << 24), 1);
            float k = e.size * 2 / d.subtex->width; C2D_DrawImageAtRotated(d, e.x, e.y, z + 0.001f, 0, &ti, k, k);
        }
        additive(false);
        for (const Coin& c : coins) if (c.life >= 0) drawCentred(img(g_event, c.spr), c.x, c.y, z + 0.002f, c.rot, nullptr, 1, 1);
        soft(false);
        // ShowCardAndObtainEffect / ShowCardBriefly: in the middle, then (obtained) down off the screen toward the deck
        for (size_t i = 0; i < showns.size(); i++) {                     // drawScale 0.01 -> 1 (scaleLerpSnap)
            const Shown& h = showns[i];
            float a = 1, w = h.w * std::max(0.01f, 1 - std::pow(0.5f, h.t * 12));
            float x = h.x, y = h.y;
            if (h.obtain && h.t > 2.0f) { float u = ease::pow3In((h.t - 2.0f) / 0.6f); y += u * 200; x += u * (170 - x) * 0.4f; w *= 1 - 0.55f * u; }   // shrink(), then down to the deck
            else if (!h.obtain && h.t > 1.9f) a = std::max(0.0f, 1 - (h.t - 1.9f) / 0.6f);   // fadingOut, the last 0.6 s
            CardGrow grow(h.w, h.w); drawCardFace(h.c, x - w / 2, y - w * 0.7f, z + 0.01f + i * 0.001f, w, a);
        }
        for (const RelicFly& f : relicFlies) {                           // spawnRelicAndObtain: from the middle straight to its slot
            float tx_ = Screen::kRowX + f.slot * s.rowStep(), ty_ = Screen::kRowY;
            const float u = 1 - std::exp(-6 * f.t);                      // currentX/Y = lerp(current, target, dt * 6)
            const float x = 200 + (tx_ - 200) * u, y = 120 + (ty_ - 120) * u, sc = 1 - (1 - 44.0f / 72) * u;
            drawCentred(Screen::relicImgL(f.d), x, y, 0.995f, 0, nullptr, sc, sc);   // over the bar it lands on
        }
        if (burn && burnT >= 0) s.drawPurgeCard(burn, 200, 120, 96, burnT, z + 0.03f);   // PurgeCardEffect
        if (shine && shineT >= 0) {                                      // the upgraded card(s), briefly (ShowCardBriefly)
            float a = shineT > 1.9f ? std::max(0.0f, (2.5f - shineT) / 0.6f) : 1;
            const float w = 110 * std::max(0.01f, 1 - std::pow(0.5f, shineT * 12));
            if (shine2) { drawCardFace(shine2, 200 - 60 - w / 2, 120 - w * 0.7f, z + 0.04f, w, a); drawCardFace(shine, 200 + 60 - w / 2, 120 - w * 0.7f, z + 0.041f, w, a); }
            else drawCardFace(shine, 200 - w / 2, 120 - w * 0.7f, z + 0.04f, w, a);
        }
    }
    void drawWheelTop(float z) {
        if (!art || wheelPhase == 0 || wheelPhase == 7) return;
        C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(0, 0, 0, (u8)(255 * wheelA)), wheelGray ? 0.5f : 0);
        float r = -wheelAngle * 3.14159265f / 180;
        drawCentred(artImg(2), 200, wheelY, z, r, &ti, 1, 1);           // the wheel (1024 at 200 / 1024)
        // the arrow: 300 + 180 game px right of the wheel's middle, at the wheel's scale
        drawCentred(artImg(3), 200 + 480 * 200.0f / 1024 - 18, wheelY, z + 0.002f, 0, &ti, 1, 1);
    }
    bool underFx() const override { return true; }
    void drawTop() override {
        const float z = 0.72f;                                           // over the room (to ~0.7), under the grid select (0.94)
        additive(false);                                                 // (the frame's earlier effects can leave it on)
        if (roomEvent) drawRoomEventTop(z);
        else {
            // renderEventRoom: the painted backdrop in place of the dungeon, cross-faded in from the room over 0.4 s
            C2D_ImageTint bt; C2D_PlainImageTint(&bt, C(255, 255, 255, (u8)(255 * std::min(1.0f, t / 0.4f))), 0);
            { stereo::Plane sp = stereo::flat(-2.5f); stereo::Overscan os;                       // 3D: behind the screen
              C2D_DrawImageAt(img(g_eventBg, s.inBeyond() ? 2 : s.inCity() ? 1 : 0), 0, 0, z - 0.02f, &bt, 1, 1); }   // the act's scene's "event"
            stereo::Plane tp = stereo::flat(0.3f);                       // the text all but on it, easy to read
            drawBlobs(true, z - 0.005f);
            bool panel = dialogShown || (ev == MatchKeep && screen >= 2);
            if (panel) {
                bool match = ev == MatchKeep && screen >= 2 && screen < 4;
                topFade(std::max(kImgBot + 2, match ? kColY0 + 24.0f : textBottom(kColY0) - 4), z);   // just under the picture
                { stereo::Plane pp = stereo::flat(1); drawPicture(z + 0.01f); drawTitle(z + 0.02f); }
                if (ev == MatchKeep && screen >= 2 && screen < 4) drawMatchTop(z + 0.03f);
                else drawBody(z + 0.03f, kColX, kColY0);
                drawPreview(z + 0.05f);
            }
            drawWheelTop(z + 0.06f);
        }
        drawFx(z + 0.10f);
        if (dead && deadT > 1) {
            float a = std::min(1.0f, (deadT - 1) * 2);
            shade(-10, 80, 420, 74, z + 0.2f, 0.75f * a);
            drawText(F_BANNER, tr("Defeat"), 200, 88, z + 0.21f, (kRed & 0x00FFFFFF) | ((u32)(255 * a) << 24), 1);
            drawText(F_BOLD, "A or tap: new run", 200, 126, z + 0.21f, (kCream & 0x00FFFFFF) | ((u32)(255 * a) << 24), 1);
        }
    }
    void drawMatchTop(float z) {
        // OPTIONS[3] + attemptCount ("Remaining Attempts: #y5") over the column, the turned cards large under it
        std::string at = O(3) + num(attempts);
        std::vector<TextLine> tl = layoutRich(at.c_str(), F_BIG, kColW, kTipText);
        drawRuns(tl, F_BIG, kColX + kColW / 2, kColY0 + 2, ui::lineHeight(F_BIG), z, 1, 1, true);
        int show[2] = {chosen, hovered}; int n = 0; for (int i : show) if (i >= 0) n++;
        const float w = 96, gap = 10, x0 = kColX + kColW / 2 - (n * (w + gap) - gap) / 2;
        for (int k = 0, j = 0; k < 2; k++) if (show[k] >= 0) {
            const MCard& m = mcards[show[k]];
            float e = ease::pow3Out(std::min(1.0f, (1 - m.flip))), y = 90 + 8 * (1 - e);
            drawCardFace(m.c, x0 + j * (w + gap), y, z + 0.002f + j * 0.001f, w, e); j++;
        }
    }
    // Dead Adventurer and Mushrooms: the room itself (the Screen drew the scene and the player), the event's own art
    // in it, RoomEventDialog's dark smudge at the top with the text
    void drawRoomEventTop(float z) {
        if (ev == Mushrooms && art) {
            stereo::wide(artImg(0), 0, 15, z - 0.02f, nullptr);
            stereo::wide(artImg(1), 0, 15, z - 0.019f, nullptr);
        }
        if (ev == Heart) drawHeart();
        if (ev == Sphere && art)                                         // sphereClosed at (1120, floorY - 50), its corner
            drawCentred(artImg(0), (1120 + 256) * kGame, 240 - (ShopRoomUi::kFloorG - 50 + 256) * kGame, z - 0.02f, 0, nullptr, 1, 1);
        if (ev == DeadAdventurer && art) {                               // (800, floorY), its middle on the floor line
            drawCentred(artImg(0), 800 * kGame, 240 - ((240 - 180) / kGame) * kGame, z - 0.02f, 0, nullptr, 1, 1);
        }
        if (ev == Neow) { drawNeow(z - 0.02f); s.drawSpeech(); drawPreview2(z + 0.02f); drawActTitle(0.99f); return; }
        if (!dialogShown) return;
        float a = fadeIn(0);
        // RoomEventDialog's smudge: dark under the bar, fading out down the room
        (void)a; topFade(textBottom(kRoomColY0) + 2, z);
        drawBody(z + 0.01f, kRoomColX, kRoomColY0);
        drawPreview2(z + 0.02f);
    }
    void drawPreview2(float z) {                                         // a room event's option card, to the right
        if (preview && optT < 0.3f) drawCardFace(preview, 400 - 90, 120 - 42, z, 76, 1);
        if (const RelicDef* r = hoveredRelic(); r && optT < 0.3f && ev != Neow) {   // its relic, top left over the room, with its tooltip (not in Neow's room)
            const float rx = 34, ry = 66 + std::sin(t * 2) * 2;
            additive(true); C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 220, 140, 70), 1);
            drawCentred(img(g_camp, spr::camp::smoke1), rx, ry, z, 0, &g, 1.1f, 1.1f); additive(false);
            drawCentred(Screen::relicImgL(r), rx, ry, z + 0.002f, 0, nullptr, 0.8f, 0.8f);
            if (const spr::RelicText* rt = Screen::relicText(r))
                ShopRoomUi::tipBox(62, 44, 150, rt->name, relicDescription(r, rt->desc, rt->descCount, ".").c_str(), z + 0.004f);
        }
    }

    // ======== drawing: the touch screen
    bool covers() const override { return true; }
    bool drawsSpeech() const override { return ev == Neow; }
    void drawButton(int i, float z) {
        const Opt& o = opts[i];
        float a = 1 - ease::exp5In(std::min(1.0f, optT / 0.5f));          // animTimer: exp5In over 0.5 s
        if (a <= 0) return;
        float y = optY(i), lit = o.disabled ? 0 : o.lit, sc = (pressed == i || (i == focus && pressT > 0)) ? 0.98f : 1;
        // port: over the fade, each slides in from the left after the one above it (0.05 s apart), settling with pow3Out
        const float e = std::max(0.0f, std::min(1.0f, (0.5f - optT - 0.05f * i) / 0.35f));
        if (e <= 0) return;
        a *= std::min(1.0f, e * 2);
        float x = kOptX + (1 - sc) * kOptW / 2 - 16 * (1 - ease::pow3Out(e)), w = kOptW * sc, h = kOptH * sc;
        C2D_Image bi = img(g_event, o.disabled ? spr::ev::btn_off : spr::ev::btn_on);
        C2D_ImageTint ti;                                                // boxColor: 0.4 grey (toward black), white hovered
        C2D_PlainImageTint(&ti, C(0, 0, 0, (u8)(255 * a)), o.disabled ? 0 : 0.6f * (1 - lit));
        // three-sliced: 18 px ends at the art's scale (39 px tall at half), the middle stretched
        const float cap = 18, ky = h / 39.0f, kc = ky;
        Tex3DS_SubTexture l = *bi.subtex, m = *bi.subtex, r = *bi.subtex;
        float u0 = l.left, u1 = l.right, du = (u1 - u0) * cap / 445.0f;
        l.width = (u16)cap; l.right = u0 + du;
        r.width = (u16)cap; r.left = u1 - du;
        m.width = (u16)(445 - 2 * cap); m.left = u0 + du; m.right = u1 - du;
        C2D_Image il{bi.tex, &l}, im_{bi.tex, &m}, ir{bi.tex, &r};
        float cw = cap * kc;
        C2D_DrawImageAt(il, x, y, z, &ti, kc, ky);
        C2D_DrawImageAt(im_, x + cw, y, z, &ti, (w - 2 * cw) / (445 - 2 * cap), ky);
        C2D_DrawImageAt(ir, x + w - cw, y, z, &ti, kc, ky);
        if (lit > 0.01f) {                                               // the hovered button's 15% additive copy
            C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 255, 255, (u8)(38 * lit * a)), 0);
            additive(true);
            C2D_DrawImageAt(il, x, y, z + 0.001f, &g, kc, ky); C2D_DrawImageAt(im_, x + cw, y, z + 0.001f, &g, (w - 2 * cw) / (445 - 2 * cap), ky); C2D_DrawImageAt(ir, x + w - cw, y, z + 0.001f, &g, kc, ky);
            additive(false);
        }
        // the text: colours kept (white when hovered, 0.8 grey when not); a disabled option's in FIREBRICK, plain
        std::string txt = o.text;
        RichCtx rc = kTipText; rc.base = o.disabled ? C(178, 34, 34) : lit > 0.5f ? C(255, 255, 255) : C(204, 204, 204);
        if (o.disabled) { std::string p; size_t q = 0; while (q < txt.size()) { if (txt[q] == '#' && q + 1 < txt.size() && std::isalpha((unsigned char)txt[q + 1]) && (q == 0 || txt[q - 1] == ' ')) { q += 2; continue; } p += txt[q++]; } txt = p; }
        ui::Font f = F_BODY;
        std::vector<TextLine> tl = layoutRich(txt.c_str(), f, w - 30, rc);
        if (tl.size() > 2) { f = F_SMALL; tl = layoutRich(txt.c_str(), f, w - 30, rc); }
        if (tl.size() * (ui::lineHeight(f) - 1) > h - 6) { f = F_CARD; tl = layoutRich(txt.c_str(), f, w - 30, rc); }
        float lh = ui::lineHeight(f) + (tl.size() > 1 ? -1 : 0), th = tl.size() * lh;
        drawRuns(tl, f, x + 16, y + h / 2 - th / 2, lh, z + 0.002f, a, 0, true);   // largeDialogOptionFont: no border, a shadow
        if (o.card || o.relic) {                                         // a little mark: this option shows something on top
            C2D_Image dot = img(g_sheet, spr::vfx_blurDot2);
            C2D_ImageTint dt_; C2D_PlainImageTint(&dt_, C(255, 220, 120, (u8)(200 * a * (0.6f + 0.4f * std::sin(t * 3)))), 1);
            additive(true); C2D_DrawImageAtRotated(dot, x + w - 14, y + h / 2, z + 0.003f, 0, &dt_, 0.25f, 0.25f); additive(false);
        }
    }
    void drawBackdrop(float z) {
        C2D_DrawRectSolid(0, 0, z, 320, 240, C(8, 12, 14));
        if (hasArt() && !roomEvent) {                                     // the picture, blurred and dark, drifting
            C2D_Image bl = artImg(1);
            float k = 360.0f / bl.subtex->width, dx = std::sin(t * 0.07f) * 12, dy = std::cos(t * 0.05f) * 10;
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(4, 10, 12, (u8)(255 * std::min(1.0f, t * 1.5f))), 0.55f);
            drawCentred(bl, 160 + dx, 120 + dy, z + 0.001f, 0, &ti, k, k);
        }
        if (roomEvent && art) {
            float in = std::min(1.0f, t * 1.5f);
            if (ev == Mushrooms) {                                       // the lair's floor up close: its mushrooms at 1.6x
                C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(6, 10, 12, (u8)(255 * in)), 0.35f);
                const float k = 1.6f, x0 = 160 - 285 * k, y0 = 246 - 200 * k;
                C2D_DrawImageAt(artImg(0), x0 + std::sin(t * 0.1f) * 6, y0, z + 0.001f, &ti, k, k);
                C2D_DrawImageAt(artImg(1), x0 - 40 + std::sin(t * 0.1f) * 9, y0 + 8, z + 0.0015f, &ti, k, k);
            }
            if (ev == DeadAdventurer) {                                  // the body at half size, along the bottom edge
                C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(6, 10, 12, (u8)(255 * in)), 0.3f);
                C2D_Image b = artImg(1);
                drawCentred(b, 168, 240 - b.subtex->height * 0.42f, z + 0.001f, 0, &ti, 1, 1);
            }
        }
        // a vignette so the buttons read
        C2D_DrawRectangle(0, 0, z + 0.002f, 320, 60, C(0, 0, 0, 120), C(0, 0, 0, 120), C(0, 0, 0, 0), C(0, 0, 0, 0));
        C2D_DrawRectangle(0, 180, z + 0.002f, 320, 60, C(0, 0, 0, 0), C(0, 0, 0, 0), C(0, 0, 0, 140), C(0, 0, 0, 140));
        drawBlobs(false, z + 0.003f);
    }
    void drawMatchBottom(float z) {
        C2D_Image back = img(g_event, spr::ev::cardBack);
        for (int i = 0; i < (int)mcards.size(); i++) {
            const MCard& m = mcards[i]; if (m.gone) continue;
            float fl = m.flip > 0 ? std::fabs(std::cos(m.flip * 3.14159f)) : 1;   // the turn: narrows, then the other side
            bool faceShown = m.flip > 0.5f ? !m.faceUp : m.faceUp;
            float w = m.w * std::max(0.05f, fl), h = m.w * 1.4f;
            bool foc = i == mFocus && screen == 2 && s.buttonsMode;
            float zi = z + i * 0.002f + (foc ? 0.03f : 0);
            float lift = foc ? 1.08f : 1; w *= lift; h *= lift;
            if (faceShown) drawCardFace(m.c, m.x - w / 2, m.y - h / 2, zi, w, 1);
            else C2D_DrawImageAt(back, m.x - w / 2, m.y - h / 2, zi, nullptr, w / back.subtex->width, h / back.subtex->height);
            if (foc) { additive(true); C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 230, 150, 60), 0); C2D_DrawImageAt(back, m.x - w / 2, m.y - h / 2, zi + 0.001f, &g, w / back.subtex->width, h / back.subtex->height); additive(false); }
        }
    }
    void drawWheelBottom(float z) {
        if (!art || wheelPhase < 2 || wheelPhase > 4) return;
        C2D_Image bt = artImg(4);
        float sc = wheelPress ? 1.05f : 1;
        drawCentred(bt, 160, wheelBtnY, z, 0, nullptr, sc, sc);
        additive(true);
        float pulse = wheelPress ? 0.25f : (std::cos(t * 1.2f) + 1.25f) / 3.5f;   // the button's additive copy, pulsing
        C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 255, 255, (u8)(255 * pulse)), 0);
        drawCentred(bt, 160, wheelBtnY, z + 0.001f, 0, &g, sc, sc);
        additive(false);
        if (wheelPhase == 2) {                                           // the proceed key's icon on the button
            C2D_Image bi = img(g_sheet, spr::btn_a);
            C2D_DrawImageAt(bi, 160 - 48 - bi.subtex->width / 2.0f, wheelBtnY + 21 - bi.subtex->height / 2.0f, z + 0.002f, nullptr, 1, 1);
        }
    }
    void drawBottom() override {
        const float z = 0.02f;
        additive(false);
        drawBackdrop(z);
        if (ev == MatchKeep && screen >= 2 && screen < 4) drawMatchBottom(z + 0.05f);
        if (ev == Wheel) drawWheelBottom(z + 0.05f);
        if (dialogShown && s.rwMode == Screen::RW_NONE) for (int i = 0; i < (int)opts.size(); i++) drawButton(i, z + 0.1f + i * 0.004f);
        // the cards landing on the deck icon
        for (auto& l : landings) {
            float u = ease::pow3In(l.second / 0.45f), w = 46 * (1 - 0.7f * u), x = l.first + (s.iconX(3) + 11 - l.first) * u, y = -40 + (11 + 40) * u;
            C2D_Image back = img(g_event, spr::ev::cardBack);
            C2D_DrawImageAt(back, x - w / 2, y - w * 0.7f, z + 0.2f, nullptr, w / back.subtex->width, w * 1.4f / back.subtex->height);
        }
        s.iconRow();
    }
};
