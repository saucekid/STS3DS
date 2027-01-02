// The rest site (RestRoom + CampfireUI, included by src/ui/proto.cpp after Screen).
//
// The top screen draws the room (TheBottomScene.renderCampfireRoom: campfire, its glow pulsing additively while the
// options are up, the kindling; CampfireBurningEffect's flames; the Ironclad's shoulder image sliding in from the left,
// charAnimTimer: exp10In from -300 px over 2 s, shoulder2 once the options hide) through a view.
// Top screen: the whole room at kGame, the character by the fire, nothing over it.
// Touch screen: its own warm dark ground (not a second copy of the room), and the original's middle at kB (about 1.6x
// the top): the cloud of CampfireBubbleEffect smoke bobbing (BobEffect 2.0), the camp message over it, the option
// buttons in it at the original's places (sleep.png / smith.png at 0.9, 1.0 focused, the gold hover outline at 1.075x,
// the shadow 11 / -8 off at a fifth of the alpha), their labels, greyed when unusable, and the focused option's
// description under them.
// Tap to focus, tap again (or A) to use; the D-pad moves the focus.
// Rest: SLEEP_BLANKET, CampfireSleepEffect (3 s: black over 0.5 s, then the jingle and 30% of max HP; at 1.5 s the
// room is complete) and 30 CampfireSleepScreenCoverEffect smoke puffs. Smith: CampfireSmithEffect (black over 0.5 s,
// then the grid select for upgrades, "Select a Card to Upgrade", cancellable); a confirmed upgrade plays
// UpgradeShineEffect's two clangs and ShowCardBrieflyEffect shows the upgraded card for 2.5 s. When an option is used
// the buttons hide after 0.5 s (hideStuffTimer) and the fire sound fades; Proceed comes up alone, as the original's.
struct RestRoomUi : RoomUi {
    Screen& s;
    explicit RestRoomUi(Screen& sc) : s(sc) {}
    ~RestRoomUi() override { sfx::loopFadeOut(); }   // cutFireSound, if it still burns

    enum Kind { Rest, Smith, Lift, Toke, Dig, Recall };
    struct Opt { Kind kind; bool usable; std::string label, desc; float scale = 0.9f; };
    std::vector<Opt> opts;
    int focus = -1;                        // the focused option (hovered), -1 none
    bool selected = false, hidden = false, complete = false;
    float hideTimer = 0.5f, charAnim = 2, fireTimer = 0, bobT = 0, t = 0;
    const char* msg = "";
    int bubbleAmt = 40;

    struct Flame { int spr; float x, y, vx, vy, vy2, scale, rot, dur, start, delay, bright, a; u8 r, g, b; bool flip; };
    struct Puff { int spr; float x, y, rot, av, scale, dur, start, a, target; u8 c; bool fx, fy; };
    std::vector<Flame> flames;
    std::vector<Puff> cloud, cover;
    float fireVol = 0;                     // cutFireSound: the loop fading out (1 -> 0)
    // the options' effects
    int sleepMax = 0;
    float sleepT = -1; bool healed = false;           // CampfireSleepEffect, seconds since use
    float smithT = -1; bool smithOpened = false, smithDone = false;
    float shineT = -1; const Card* shown = nullptr;   // UpgradeShineEffect + ShowCardBrieflyEffect
    float liftT = -1, tokeT = -1; bool liftDone = false, tokeOpened = false; Kind liftKind = Lift;
    std::vector<Screen::RwItem> digRewards;
    float recallT = -1; bool recalled = false;        // CampfireRecallEffect (2 s)
    // Port motion (none of it in the original, which is a 1080p screen that simply shows its buttons):
    // the buttons pop in one after the other once the cloud starts to fill; a tap squeezes the button; the used one
    // flashes outward while the others fade first; embers drift up the touch screen from the fire's side; Smith's
    // two clangs throw gold sparks off the upgraded card.
    int pressI = -1, usedI = -1; float pressT = 0, usedT = -1, emberT = 0;
    struct Spark { float x, y, vx, vy, life, dur, size, sway; u8 g; };
    std::vector<Spark> embers, sparks;
    // Once the fire is out (hidden: the top screen's flames and glow go, as the original's) the touch screen cools with
    // it: the warm light dies back to a few coals, grey-blue dark comes in, the last embers burn away, and smoke curls
    // up from the logs with ash drifting down.
    struct Wisp { int spr; float x, y, vx, vy, rot, av, k, life, dur, sway; bool flip; };
    std::vector<Wisp> wisps; std::vector<Spark> ash;
    float cold = 0, coldT = 0, wispT = 0, ashT = 0;       // cold: 0 burning, 1 out
    static float backOut(float a) { const float c1 = 1.70158f, c3 = c1 + 1; float b = a - 1; return 1 + c3 * b * b * b + c1 * b * b; }
    float popIn(int i) const { return std::max(0.0f, std::min(1.0f, (t - 0.35f - 0.12f * i) / 0.35f)); }
#if defined(STS3DS_DEV) && defined(STS3DS_RESTDEMO)
    int demoF = 0;
#endif

    static float rnd(float a, float b) { return a + (b - a) * (std::rand() / (float)RAND_MAX); }
    static int rndi(int n) { return std::rand() % (n + 1); }

    void makeOpts() {
        const int mhp = s.c->player.maxHealth;
        bool upgradable = false;
        for (const Card* k : s.c->masterDeck) if (Screen::canPreviewUpgrade(k)) { upgradable = true; break; }
        // RestOption: 30% of max HP, Regal Pillow's 15 on top (its line added to the description)
        const bool pillow = s.ownedRelic("Regal Pillow") != nullptr;
        const bool terrors = modOn(MOD_NIGHT_TERRORS);                // all of it, for 5 max HP
        const int restHeal = terrors ? mhp : (int)(mhp * 0.3f);
        char d[96]; std::snprintf(d, sizeof d, "%s%d).", spr::kRestOptionText[terrors ? 1 : 3], (Screen::fullBelly() ? restHeal / 2 : restHeal) + (pillow ? 15 : 0));
        // canUseCampfireOption: Coffee Dripper greys Rest, Fusion Hammer greys Smith (updateUsability(false): the
        // option's "can't" line)
        const bool dripper = s.ownedRelic("Coffee Dripper") != nullptr, hammer = s.ownedRelic("Fusion Hammer") != nullptr || modOn(MOD_MIDAS);
        opts.push_back({Rest, !dripper, spr::kRestOptionText[0], dripper ? spr::kRestOptionText[4] : d});
        opts.push_back({Smith, upgradable && !hammer, spr::kSmithOptionText[0], upgradable && !hammer ? spr::kSmithOptionText[1] : spr::kSmithOptionText[2]});
        // the relics' addCampfireOption, in the bar's order: Girya (Lift, 3 times), Peace Pipe (Toke), Shovel (Dig)
        for (auto& r : s.run.relics) {
            if (!std::strcmp(r.def->id, "Girya")) { bool ok = r.counter < 3; opts.push_back({Lift, ok, spr::kLiftOptionText[0], ok ? spr::kLiftOptionText[1] : spr::kLiftOptionText[2]}); }
            else if (!std::strcmp(r.def->id, "Peace Pipe")) opts.push_back({Toke, !s.purgeableDeck().empty(), spr::kTokeOptionText[0], spr::kTokeOptionText[1]});
            else if (!std::strcmp(r.def->id, "Shovel")) opts.push_back({Dig, true, spr::kDigOptionText[0], spr::kDigOptionText[1]});
        }
        // CampfireUI.initializeButtons: Recall last, while the Ruby Key is missing
        if (s.run.finalAct && !s.run.rubyKey) opts.push_back({Recall, true, spr::kRecallOptionText[0], spr::kRecallOptionText[1]});
    }
    void langNow() override {                              // the buttons made again, as they stand
        const std::vector<Opt> was = std::move(opts); opts.clear(); makeOpts();
        for (size_t i = 0; i < opts.size() && i < was.size(); i++) if (opts[i].kind == was[i].kind) { opts[i].usable = was[i].usable; opts[i].scale = was[i].scale; }
        msg = lang::moved(msg);
    }
    void enter() override {
        s.beginRoomless(RoomType::Rest);
        if (!s.inEnding()) music::silenceBGM();                // RestRoom.onPlayerEntry (The Ending's music plays on)
        sfx::loop("REST_FIRE_WET"); fireVol = 1;
        makeOpts();
        const int hp = s.c->player.currentHealth, mhp = s.c->player.maxHealth;
        bubbleAmt = opts.size() > 2 ? 60 : 40;
        // getCampMessage: TEXT 0-3, 4 with more than two buttons, 5-6 under half HP (MathUtils.random: unseeded)
        std::vector<const char*> m = {spr::kCampfireText[0], spr::kCampfireText[1], spr::kCampfireText[2], spr::kCampfireText[3]};
        if (opts.size() > 2) m.push_back(spr::kCampfireText[4]);
        if (hp < mhp / 2) { m.push_back(spr::kCampfireText[5]); m.push_back(spr::kCampfireText[6]); }
        msg = m[std::rand() % m.size()];
        bool any = false; for (auto& o : opts) any |= o.usable;
        if (!any) finish();
    }
    void unsilence() { if (!s.inEnding()) music::unsilenceBGM(); }   // RestRoom.fadeIn
    void finish() { if (!complete) { complete = true; s.openProceedOnly(); } }

    // ---- update
    void spawnFlame() {                                    // CampfireBurningEffect
        static const int kF[3] = {spr::camp::flame4, spr::camp::flame5, spr::camp::flame6};
        Flame f{};
        if (s.inEnding()) {                                // CampfireEndingBurningEffect: sparks shooting up the whole width
            f.spr = rndi(2) < 2 ? -1 : -2;                 // GLOW_SPARK (two in three), GLOW_SPARK_2
            f.x = rnd(0, 1920); f.y = -100; f.vx = rnd(-120, 120); f.vy2 = rnd(1500, 3000) - std::fabs(f.x - 1485) / 2;
            f.r = 255; f.g = (u8)(255 * rnd(0.5f, 0.9f)); f.b = (u8)(255 * rnd(0.2f, 0.5f));
            f.rot = f.vx > 0 ? rnd(-15, 0) : rnd(0, 15); f.scale = rnd(1.5f, 4);
            f.dur = f.start = 1; f.delay = rnd(0, 0.1f); f.flip = rndi(1); f.a = 0;
            flames.push_back(f); return;
        }
        f.spr = kF[rndi(2)];
        C2D_Image im = img(g_camp, f.spr);
        float w = im.subtex->width, h = im.subtex->height;   // packed at native size: the game's px
        f.x = rnd(1200, 1770) - w / 2; f.y = 540 - 200 - h / 2;
        f.vx = rnd(-70, 70); f.vy = 0; f.vy2 = rnd(250, 450) - std::fabs(f.x - 1485) / 2;
        float g = 1 - rnd(0, 0.5f), b = 1 - (g - rnd(0, 0.2f));
        f.r = 255; f.g = (u8)(255 * g); f.b = (u8)(255 * std::max(0.0f, std::min(1.0f, b)));
        f.rot = rnd(-10, 10); f.scale = rnd(3, 4); f.bright = rnd(0.2f, 0.6f);
        f.dur = f.start = 1.75f; f.delay = rnd(0, 0.1f); f.flip = rndi(1); f.a = 0;
        flames.push_back(f);
    }
    Puff makePuff(bool cover) {
        static const int kS[3] = {spr::camp::smoke1, spr::camp::smoke2, spr::camp::smoke3};
        Puff p{};
        p.spr = kS[rndi(2)];
        p.fx = rndi(1); p.fy = rndi(1); p.av = rnd(-30, 30); p.rot = rnd(0, 360); p.a = 0;
        if (cover) {                                       // CampfireSleepScreenCoverEffect
            p.dur = p.start = rnd(2, 2.5f); p.target = rnd(0.4f, 0.7f);
            p.x = rnd(-100, 1920 + 100); p.y = rnd(-100, 1080 + 100);
            p.c = (u8)(255 * rnd(0.5f, 0.7f)); p.scale = rnd(16, 30);
        } else {                                           // CampfireBubbleEffect, around the cloud's centre
            p.dur = p.start = rnd(10, 20); p.target = 0.5f;
            p.x = rnd(-300, 300); p.y = bubbleAmt == 60 ? rnd(-200, 230) : rnd(0, 230);
            p.c = (u8)(255 * rnd(0.8f, 1)); p.scale = rnd(6, 9);
        }
        return p;
    }
    void tick() override {
        const float dt = 1.0f / 60;
        t += dt; bobT += dt * 2;
        charAnim = std::max(0.0f, charAnim - dt);
        if (!hidden) {
            while ((int)cloud.size() < bubbleAmt) cloud.push_back(makePuff(false));
            for (size_t i = 0; i < cloud.size();) {
                Puff& p = cloud[i];
                p.rot += p.av * dt;
                float el = p.start - p.dur;
                if (el < 3) p.a = 0.5f * ease::fade(el / 3); else if (p.dur < 3) p.a = 0.5f * (1 - ease::fade(1 - p.dur / 3));
                p.dur -= dt;
                if (p.dur < 0) cloud.erase(cloud.begin() + i); else i++;
            }
            if ((fireTimer -= dt) < 0) { fireTimer = 0.05f; for (int k = 0; k < (s.inEnding() ? 4 : 2); k++) spawnFlame(); }
            for (size_t i = 0; i < flames.size();) {
                Flame& f = flames[i];
                if (f.delay > 0) { f.delay -= dt; i++; continue; }
                f.x += f.vx * dt; f.y += f.vy * dt;
                f.vy = std::fabs(f.vy - f.vy2) < 0.01f ? f.vy2 : ease::follow(f.vy, f.vy2, dt * 3);   // slowColorLerpSnap
                if (f.spr < 0) {
                    if ((f.dur -= dt) < 0) { flames.erase(flames.begin() + i); continue; }
                    f.a = 0.8f * ease::pow2Out(f.dur); i++; continue;
                }
                f.scale *= 1 - dt / 10;
                f.dur -= dt;
                if (f.dur < 0) { flames.erase(flames.begin() + i); continue; }
                if (f.start - f.dur < 0.75f) f.a = f.bright * ease::fade((f.start - f.dur) / 0.75f);
                else if (f.dur < 1) f.a = f.bright * ease::fade(f.dur);
                i++;
            }
            for (auto& o : opts) {
                float target = (&o - &opts[0]) == focus && o.usable && !selected ? 1.0f : 0.9f;
                o.scale = std::fabs(o.scale - target) < 0.003f ? target : ease::follow(o.scale, target, dt * 7.5f);   // scaleLerpSnap
            }
        }
        if (selected && !hidden && (hideTimer -= dt) < 0) hidden = true;
        if (pressT > 0) pressT = std::max(0.0f, pressT - dt);
        if (usedT >= 0) usedT += dt;
        cold = hidden ? std::min(1.0f, cold + dt / 1.4f) : std::max(0.0f, cold - dt / 0.5f);   // (Smith and Toke can be cancelled)
        coldT = hidden ? coldT + dt : 0;
        if (hidden && (wispT -= dt) < 0) {                 // thick at first, then a thin thread
            const float fresh = std::max(0.0f, 1 - coldT / 5);
            wispT = rnd(0.2f, 0.3f) - 0.08f * fresh;
            const float d = rnd(4.5f, 6.5f);
            wisps.push_back({rndi(2), rnd(170, 250), rnd(250, 270), rnd(-9, 5), rnd(-38, -26) - 14 * fresh, rnd(0, 6.28f), rnd(-0.35f, 0.35f), rnd(0.9f, 1.3f), d, d, rnd(0, 6.28f), rndi(1) != 0});
        }
        if (hidden && coldT > 0.8f && (ashT -= dt) < 0) {
            ashT = rnd(0.25f, 0.5f); const float d = rnd(6, 9);
            ash.push_back({rnd(-10, 330), -4, rnd(-6, 6), rnd(16, 30), d, d, rnd(0.9f, 1.8f), rnd(0, 6.28f), (u8)rnd(120, 175)});
        }
        for (size_t i = 0; i < wisps.size();) {
            Wisp& w = wisps[i];
            w.x += (w.vx + std::sin(t * 0.9f + w.sway) * 9) * dt; w.y += w.vy * dt; w.rot += w.av * dt; w.k += 0.38f * dt;
            if ((w.life -= dt) < 0) { wisps[i] = wisps.back(); wisps.pop_back(); } else i++;
        }
        for (size_t i = 0; i < ash.size();) {
            Spark& e = ash[i];
            e.x += (e.vx + std::sin(t * 1.3f + e.sway) * 12) * dt; e.y += e.vy * dt;
            if ((e.life -= dt) < 0) { ash[i] = ash.back(); ash.pop_back(); } else i++;
        }
        if (!hidden && (emberT -= dt) < 0) {               // embers: from the lower right, drifting up and left
            emberT = rnd(0.08f, 0.2f);
            embers.push_back({rnd(170, 330), 246, rnd(-28, -6), rnd(-48, -22), 0, rnd(2.5f, 4.5f), rnd(1.2f, 2.6f), rnd(0, 6.28f), (u8)rnd(110, 190)});
            embers.back().life = embers.back().dur;
        }
        for (auto* v : {&embers, &sparks})
            for (size_t i = 0; i < v->size();) {
                Spark& e = (*v)[i];
                e.x += (e.vx + (v == &embers ? std::sin(t * 2 + e.sway) * 8 : 0)) * dt; e.y += e.vy * dt;
                if (v == &sparks) { e.vx *= 1 - dt * 3; e.vy = e.vy * (1 - dt * 3) + 60 * dt; }
                if ((e.life -= dt) < 0) { (*v)[i] = v->back(); v->pop_back(); } else i++;
            }
        for (size_t i = 0; i < cover.size();) {
            Puff& p = cover[i];
            p.rot += p.av * dt;
            float el = p.start - p.dur;
            if (el < 1) p.a = p.target * ease::fade(el); else if (p.dur < 1) p.a = p.target * (1 - ease::fade(1 - p.dur));
            p.dur -= dt;
            if (p.dur < 0) cover.erase(cover.begin() + i); else i++;
        }
        if (sleepT >= 0) {
            sleepT += dt;
            if (sleepT >= 0.5f && !healed) {
                healed = true;
                if (s.run.act <= 3) {                          // playSleepJingle: the act's own three; The Ending has none
                    static const char* const kJ[3][3] = {{"SLEEP_1-1", "SLEEP_1-2", "SLEEP_1-3"}, {"SLEEP_2-1", "SLEEP_2-2", "SLEEP_2-3"}, {"SLEEP_3-1", "SLEEP_3-2", "SLEEP_3-3"}};
                    sfx::play(kJ[std::max(1, s.run.act) - 1][rndi(2)]);
                }
                Creature& p = s.c->player;
                // player.heal(healAmount, false): showEffect off, so no HealEffect, as in the original
                int amt = modOn(MOD_NIGHT_TERRORS) ? sleepMax : (int)(p.maxHealth * 0.3f);
                if (auto* pw = s.ownedRelic("Regal Pillow")) { amt += 15; pw->flash = 2; }   // CampfireSleepEffect
                if (!s.healBlocked()) p.currentHealth = std::min(p.maxHealth, p.currentHealth + Screen::healed(amt));   // Mark of the Bloom
                s.run.hp = p.currentHealth;
            }
            if (sleepT >= 1.5f) {                              // CampfireSleepEffect: RestRoom.fadeIn
                sleepT = -1; unsilence(); finish();
                if (auto* dc = s.ownedRelic("Dream Catcher")) {   // a card reward (cardRewardScreen with its own banner)
                    dc->flash = 2;
                    Screen::RwItem it; it.type = Screen::RwItem::Cards;
                    for (auto& rc : getRewardCards(s.run.cardRng, s.run.blizz, s.run.pools, RoomKind::Monster, s.cardUpgradedChance(), s.rewardCardCount(), s.rareMul(), s.anyColorRewards()))
                        it.cards.push_back(s.offerCard(rc.def, rc.upgraded));
                    if (!it.cards.empty()) { s.openEventRewards({it}); s.openCardReward(0); s.bannerAppear(spr::kSleepEffectText[0], true); }
                }
            }
        }
        if (smithT >= 0) {
            bool screenUp = s.viewPile == 5;
            if (!screenUp) smithT += dt;
            if (smithT >= 0.5f && !smithOpened) { smithOpened = true; openSmithGrid(); }
            if (smithT >= 1.5f) { smithT = -1; if (hidden) { unsilence(); finish(); cutFire(); } }   // CampfireSmithEffect: RestRoom.fadeIn
        }
        if (liftT >= 0) {                                      // CampfireLiftEffect (2 s), CampfireDigEffect (2 s): at 1 s
            liftT += dt;
            if (liftT >= 1.0f && !liftDone) {
                liftDone = true;
                if (liftKind == Lift) {
                    if (auto* g = s.ownedRelic("Girya")) { g->flash = 2; g->counter++; if (!s.run.path.empty()) s.run.path.back().rest = "LIFT " + std::to_string(g->counter); }
                    sfx::play("ATTACK_HEAVY"); s.screenShake(100, 0.3f, true);   // HIGH, SHORT, vertical
                } else {                                       // a relic of a random tier on the reward screen
                    sfx::play("SHOVEL");
                    Screen::RwItem it; it.type = Screen::RwItem::Relic;
                    it.relic = returnRandomRelic(s.run.relicPools, returnRandomRelicTier(s.run.relicRng), s.spawnContext());
                    std::vector<Screen::RwItem> items; if (it.relic) items.push_back(it);
                    digRewards = items;
                }
            }
            if (liftT >= 2.0f) {
                liftT = -1; unsilence(); finish();
                if (!digRewards.empty()) { s.openEventRewards(digRewards); digRewards.clear(); }
            }
        }
        if (recallT >= 0) {                                    // the screen dark, the key at 1 s (ObtainKeyEffect RED)
            recallT += dt;
            if (recallT >= 1 && !recalled) { recalled = true; sfx::play("ATTACK_MAGIC_SLOW_2"); s.obtainKey(0); }
            if (recallT >= 2) { recallT = -1; unsilence(); finish(); }
        }
        if (tokeT >= 0) {                                      // CampfireTokeEffect (1.5 s): the purge grid at 0.5 s
            if (s.viewPile != 5) tokeT += 1.0f / 60;
            if (tokeT >= 0.5f && !tokeOpened) {
                tokeOpened = true;
                Screen::GridSel g; g.tip = spr::kTokeEffectText[0]; g.offer = s.purgeableDeck(); g.canCancel = true;
                g.done = [this](const std::vector<int>& p) { sfx::play("CARD_EXHAUST"); s.removeDeckCards(p); };
                g.cancelled = [this]() { tokeT = -1; selected = false; hidden = false; hideTimer = 0.5f; usedI = -1; usedT = -1; };
                s.openGridSelect(g);
            }
            if (tokeT >= 1.5f) { tokeT = -1; unsilence(); finish(); cutFire(); }
        }
        if (shineT >= 0) {                                     // the clanks are the Screen's (upgradeShine)
            shineT += dt;
            if (shineT >= 2.5f) { shineT = -1; shown = nullptr; }
        }
#if defined(STS3DS_DEV) && defined(STS3DS_WALK)
        if (t > 2.5f && !selected && !complete) { focus = 0; use(0); }   // the walk rests
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_RESTDEMO)
        demoF++;
        int k = STS3DS_RESTDEMO - 1;
        if (demoF == 150) focus = k;
        if (demoF == 480) use(k);
        if (demoF == 1000 && complete) s.proceed();                       // Proceed: the map over both screens
        if (demoF == 1200 && s.viewPile == 4) { auto v = s.mapPickable(); if (!v.empty()) s.mapPick(v[0].first, v[0].second); }
        if (STS3DS_RESTDEMO == 2 && s.viewPile == 5) {
            static int g = 0; g++;
            if (g == 90) { if (!s.gsel.offer.empty()) s.gridPick(0); }
            if (g == 200) s.gridConfirm();
        }
#endif
    }
    // A mod can leave the fire open for another option (BaseMod: somethingSelected = publishPostCampfire()), once this one is over
    bool again = false;
    bool busy() const { return sleepT >= 0 || smithT >= 0 || liftT >= 0 || tokeT >= 0 || recallT >= 0 || s.viewPile == 5; }
    void cutFire() { if (fireVol >= 1) { fireVol = 0; sfx::loopFadeOut(); } }
    void use(int i) {
        if (i < 0 || i >= (int)opts.size() || selected || busy() || !opts[i].usable) return;
        again = !sts::modding::onCampfire(s.c.get()); selected = !again; focus = again ? -1 : focus; hideTimer = 0.5f; usedI = i; usedT = 0;
        const char* const did = opts[i].kind == Rest ? "REST" : opts[i].kind == Recall ? "RECALL" : opts[i].kind == Dig ? "DIG" : nullptr;   // addCampfireChoiceData
        if (did && !s.run.path.empty()) s.run.path.back().rest = did;
        if (opts[i].kind == Rest) {
            sfx::play("SLEEP_BLANKET");
            sleepT = 0; sleepMax = s.c->player.maxHealth; if (modOn(MOD_NIGHT_TERRORS)) s.loseMaxHealth(5); healed = false; cutFire();
            for (int k = 0; k < 30; k++) cover.push_back(makePuff(true));
        } else if (opts[i].kind == Smith) {
            smithT = 0; smithOpened = false;
        } else if (opts[i].kind == Recall) {
            recallT = 0; recalled = false; cutFire();
        } else if (opts[i].kind == Toke) {
            tokeT = 0; tokeOpened = false;
        } else {
            liftT = 0; liftDone = false; liftKind = opts[i].kind; cutFire();
        }
    }
    void openSmithGrid() {
        Screen::GridSel g; g.tip = spr::kSmithEffectText[0]; g.forUpgrade = true; g.canCancel = true;
        for (int i = 0; i < (int)s.c->masterDeck.size(); i++) if (Screen::canPreviewUpgrade(s.c->masterDeck[i])) g.offer.push_back(i);
        g.done = [this](const std::vector<int>& p) {
            for (int d : p) {
                Card* k = s.c->masterDeck[d];
                k->upgrade(); s.run.deck[d].upgraded++;
                k->damage = k->baseDamage; k->block = k->baseBlock; k->magicNumber = k->baseMagicNumber;   // out of combat: shown as base
                shown = s.c->masterDeck[d]; shineT = 0; s.upgradeShine(200, 120);   // UpgradeShineEffect at the middle
            }
        };
        g.cancelled = [this]() { selected = false; hidden = false; hideTimer = 0.5f; usedI = -1; usedT = -1; };   // CampfireUI.reopen
        s.openGridSelect(g);
    }

    // ---- the room as the original lays it out (1920 x 1080, y up), seen through a view on either screen:
    // screen = (ax + x * k, ay - y * k). The top screen shows the whole room at kGame; the touch screen shows the
    // part round the cloud larger (kB), so the cloud, the camp message and the buttons fill it as in the original,
    // with the fire's edge in the lower right and the shoulder in the lower left.
    struct View { float ax, ay, k; float x(float gx) const { return ax + gx * k; } float y(float gy) const { return ay - gy * k; } };
    static constexpr float kB = 0.33f, kCx = 950, kCy = 650;            // touch view: scale and the game point at its centre
    static View topView() { return {0, 240, kGame}; }
    static View bottomView() { return {160 - kCx * kB, 131 + kCy * kB, kB}; }
    // CampfireUI's button places (BUTTON_START_X = WIDTH * 0.416, 300 apart; BUTTON_START_Y = HEIGHT / 2 + 180)
    // Port: more than two options (the relics' Lift, Toke, Dig) go three to a row, 300 apart round the touch view's
    // middle, the next row lower and a short last row centred, the buttons smaller (btnK). The
    // original's two-column grid with a scroll bar would need three rows, past the bottom of the touch screen.
    float btnGx(int i) const {
        const int n = (int)opts.size();
        if (n <= 2) return n == 1 ? 1920 * 0.416f + 150 : 1920 * 0.416f + 300 * i;
        const int row = i / 3, inRow = std::min(3, n - row * 3);
        return kCx + 250 * ((i % 3) - (inRow - 1) / 2.0f);
    }
    // two rows: the buttons at 90%, 250 apart across and the rows 235 apart (the original's 270 down would push the
    // second row's labels off)
    float btnK() const { return opts.size() <= 2 ? 1.0f : 0.9f; }
    float btnGy(int i) const { return opts.size() <= 2 ? kBtnGy : kBtnGy + 25 - (i / 3) * 235; }
    static constexpr float kBtnGy = 540 + 180;

    // ---- input (the views and the relic bar go first)
    int btnAt(int px, int py) const {                       // the hitbox: 216 x 140
        View v = bottomView();
        for (int i = 0; i < (int)opts.size(); i++)
            if (std::fabs(px - v.x(btnGx(i))) < 108 * kB * btnK() && std::fabs(py - v.y(btnGy(i))) < 70 * kB * btnK()) return i;
        return -1;
    }
    bool input(u32 down, u32 up, u32 held) override {
        (void)up; (void)held;
        if ((complete && !again) || selected || busy() || (again && s.rwMode && !s.rwBare)) return false;
        if (complete && focus < 0 && (down & KEY_A)) return false;               // Proceed's
        int n = (int)opts.size();
        if (down & KEY_DLEFT) { focus = focus <= 0 ? n - 1 : focus - 1; sfx::play("UI_HOVER"); return true; }
        if (down & KEY_DRIGHT) { focus = focus < 0 || focus >= n - 1 ? 0 : focus + 1; sfx::play("UI_HOVER"); return true; }
        if ((down & (KEY_DUP | KEY_DDOWN)) && n > 3) {        // port: between the rows
            int f = focus < 0 ? 0 : focus;
            f = (down & KEY_DDOWN) ? std::min(n - 1, f + 3) : (f >= 3 ? f - 3 : f);
            focus = f; sfx::play("UI_HOVER"); return true;
        }
        if (down & KEY_A) { if (focus >= 0) { sfx::play("UI_CLICK_1"); use(focus); } return true; }
        if (down & KEY_TOUCH) {
            touchPosition tp; hidTouchRead(&tp);
            int b = btnAt(tp.px, tp.py);
            if (b < 0) return false;
            if (popIn(b) < 1) return true;                  // still popping in
            pressI = b; pressT = 0.12f;
            if (b == focus && opts[b].usable) { sfx::play("UI_CLICK_1"); use(b); }
            else { focus = b; sfx::play("UI_HOVER"); }
            return true;
        }
        return false;
    }

    // ---- drawing
    // a camp layer, packed in top-screen pixels at its kOffset: placed and scaled through the view
    static void layer(const View& v, int id, float z, const C2D_ImageTint* t = nullptr, float gdx = 0) {
        float ox = spr::camp::kOffset[id][0], oy = spr::camp::kOffset[id][1], k = v.k / kGame;
        C2D_DrawImageAt(img(g_camp, id), std::floor(v.x(ox / kGame + gdx)), std::floor(v.y((240 - oy) / kGame)), z, t, k, k);
    }
    // the class's shoulder images (its own sheet, placed as the campfire's layers are)
    static void shoulderLayer(const View& v, int id, float z, float gdx = 0) {
        const short* o = spr::kChrOffset[id - spr::kChrExtra]; float k = v.k / kGame;
        C2D_DrawImageAt(img(g_sheet, id), std::floor(v.x(o[0] / kGame + gdx)), std::floor(v.y((240 - o[1]) / kGame)), z, nullptr, k, k);
    }
    // the City's campfire (TheCityScene.renderCampfireRoom: its own campfire, glow and kindling), from the city sheet
    static void cityLayer(const View& v, int id, float z, const C2D_ImageTint* t = nullptr) {
        float ox = spr::city::kOffset[id][0], oy = spr::city::kOffset[id][1], k = v.k / kGame;
        C2D_DrawImageAt(img(g_city, id), std::floor(v.x(ox / kGame)), std::floor(v.y((240 - oy) / kGame)), z, t, k, k);
    }
    // the Beyond's (TheBeyondScene.renderCampfireRoom: the same three, from its sheet)
    static void beyondLayer(const View& v, int id, float z, const C2D_ImageTint* t = nullptr) {
        float ox = spr::beyond::kOffset[id][0], oy = spr::beyond::kOffset[id][1], k = v.k / kGame;
        C2D_DrawImageAt(img(g_beyond, id), std::floor(v.x(ox / kGame)), std::floor(v.y((240 - oy) / kGame)), z, t, k, k);
    }
    void drawRoom(const View& v, float z0) {
        if (s.inEnding()) {                                // TheEndingScene.renderCampfireRoom: the one picture
            C2D_DrawImageAt(img(g_sheet, spr::end_campBg), v.x(0), v.y(240 / kGame), z0, nullptr, v.k / kGame, v.k / kGame);
            drawFlames(v, z0); return;
        }
        if (s.inBeyond() && g_beyond) {
            beyondLayer(v, spr::beyond::campBg, z0);
            if (!hidden) {
                float a = std::cos((float)(std::fmod(t * 1000 / 3, 360.0)) * 3.14159265f / 180) / 10 + 0.8f;
                C2D_ImageTint g; C2D_AlphaImageTint(&g, a);
                additive(true); beyondLayer(v, spr::beyond::campGlow, z0 + 0.001f, &g); additive(false);
            }
            beyondLayer(v, spr::beyond::campfireKindling, z0 + 0.002f);
            drawFlames(v, z0); return;
        }
        if (s.inCity()) {
            cityLayer(v, spr::city::campBg, z0);
            if (!hidden) {
                float a = std::cos((float)(std::fmod(t * 1000 / 3, 360.0)) * 3.14159265f / 180) / 10 + 0.8f;
                C2D_ImageTint g; C2D_AlphaImageTint(&g, a);
                additive(true); cityLayer(v, spr::city::campGlow, z0 + 0.001f, &g); additive(false);
            }
            cityLayer(v, spr::city::campKindling, z0 + 0.002f);
            drawFlames(v, z0); return;
        }
        layer(v, spr::camp::bg, z0);
        if (!hidden) {                                     // the glow: cosDeg(ms / 3 % 360) / 10 + 0.8, additive
            float a = std::cos((float)(std::fmod(t * 1000 / 3, 360.0)) * 3.14159265f / 180) / 10 + 0.8f;
            C2D_ImageTint g; C2D_AlphaImageTint(&g, a);
            additive(true); layer(v, spr::camp::glow, z0 + 0.001f, &g); additive(false);
        }
        layer(v, spr::camp::kindling, z0 + 0.002f);
        drawFlames(v, z0);
    }
    // CampfireUI.renderFire and the shoulder: over every act's camp
    void drawFlames(const View& v, float z0) {
        if (!hidden) {
            additive(true);
            for (const Flame& f : flames) if (f.delay <= 0 && f.a > 0) {
                if (f.spr < 0) {                           // twice, the second a little off in size
                    C2D_Image sp = f.spr == -1 ? img(g_orbs, spr::orbs::glowSpark) : img(g_ghost, spr::ghost::glowSpark2);
                    Screen::MultTint mt;
                    for (int n = 0; n < 2; n++) {
                        const float k = f.scale * v.k / kGame * (n ? rnd(0.8f, 1.2f) : 1) / (f.spr == -1 ? 2 : 1);
                        Screen::fxImg(sp, v.x(f.x), v.y(f.y), z0 + 0.003f, f.rot, f.flip ? -k : k, k, 1, f.g / 255.0f, f.b / 255.0f, f.a);
                    }
                    continue;
                }
                C2D_Image im = img(g_camp, f.spr);
                float w = im.subtex->width, h = im.subtex->height;   // drawn about its centre, scale * Settings.scale
                C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(f.r, f.g, f.b, (u8)(255 * std::min(1.0f, f.a))), 1);
                float k = f.scale * v.k;
                drawCentred(im, v.x(f.x + w / 2), v.y(f.y + h / 2), z0 + 0.003f, -f.rot * 3.14159265f / 180, &ti, k * (f.flip ? -1 : 1), k);
            }
            additive(false);
        }
        stereo::Plane sp = stereo::flat(1.2f);             // 3D: the character this side of the screen, the camp behind it
        // the shoulder image: sliding in (animX) while choosing, shoulder2 once the options hide
        if (hidden) shoulderLayer(v, spr::shoulder2, z0 + 0.01f);
        else shoulderLayer(v, spr::shoulder, z0 + 0.01f, -300 * ease::exp10In(charAnim / 2));
    }
    // CampfireUI.render's cloud of CampfireBubbleEffects round (950, HEIGHT / 2 + 60 + bob / 4) and the camp message
    // at HEIGHT / 2 + 310 + bob / 3 (losePowerFont, CREAM)
    void drawCloud(const View& v, float z) {
        float bob = std::sin(bobT) * 5;                    // BobEffect(2): sin(timer) * 5 px
        float cx = v.x(950), cy = v.y(540 + 60 + bob / 4);
        soft(true);
        for (const Puff& p : cloud) if (p.a > 0) {
            C2D_Image im = img(g_camp, p.spr);
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(p.c, (u8)std::max(0, p.c - 8), (u8)std::max(0, p.c - 18), (u8)(255 * p.a)), 1);
            float k = p.scale * v.k;
            drawCentred(im, cx + p.x * v.k, cy - p.y * v.k, z, -p.rot * 3.14159265f / 180, &ti, k * (p.fx ? -1 : 1), k * (p.fy ? -1 : 1));
        }
        soft(false);
        float ty = v.y(540 + 310);   // port: without the bob / 3 (a third of a pixel), to stay sharp
        float ma = std::max(0.0f, std::min(1.0f, (t - 0.2f) / 0.4f));     // port: the message settles in as the cloud fills
        ty -= 6 * (1 - ease::pow3Out(ma));
        ui::setOutlineColor(C(77, 77, 77)); ui::setShadow(1, 0.25f);   // losePowerFont: 0.3 border, a shadow
        drawText(F_BIG, msg, cx, ty - ui::inkMid(F_BIG, 'H'), z + 0.005f, (kCream & 0x00FFFFFF) | ((u32)(255 * ma) << 24), 1);
        ui::setOutlineColor(0); ui::setShadow(0, 0);
    }
    // the effects' black screen (fadeColor) and the sleep smoke over the room
    void drawCover(const View& v, float z, float w, float h) {
        float black = 0;
        if (sleepT >= 0) black = sleepT < 0.5f ? ease::fade(sleepT * 2) : 1;
        if (smithT >= 0) black = smithT < 0.5f ? ease::fade(smithT * 2) : ease::fade(std::max(0.0f, (1.5f - smithT) / 1.5f));
        if (recallT >= 0) black = recallT < 0.5f ? ease::fade(recallT * 2) : recallT > 1.5f ? ease::fade((2 - recallT) * 2) : 1;
        if (black > 0) C2D_DrawRectSolid(-8, 0, z, w + 16, h, s.fadeRgb() | ((u32)(255 * black) << 24));
        soft(true);
        for (const Puff& p : cover) if (p.a > 0) {
            C2D_Image im = img(g_camp, p.spr);
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(p.c, (u8)std::max(0, p.c - 8), (u8)std::max(0, p.c - 18), (u8)(255 * p.a)), 1);
            float k = p.scale * v.k;
            drawCentred(im, v.x(p.x), v.y(p.y), z + 0.005f, -p.rot * 3.14159265f / 180, &ti, k * (p.fx ? -1 : 1), k * (p.fy ? -1 : 1));
        }
        soft(false);
    }
    // The touch screen's own ground: the room is on the top screen, so here only its warm dark (the campfire wall's
    // brown, darker at the foot) and the fire's light coming in from the lower right, breathing with the glow; cold once the fire is out.
    void drawBottomBackdrop() {
        const float c = ease::fade(cold);
        auto mix = [c](int r, int g, int b, int r2, int g2, int b2) { return C((u8)(r + (r2 - r) * c), (u8)(g + (g2 - g) * c), (u8)(b + (b2 - b) * c)); };
        const u32 hi = mix(44, 28, 22, 29, 29, 36), lo = mix(18, 11, 9, 11, 11, 15);
        C2D_DrawRectangle(0, 0, 0.01f, 320, 240, hi, hi, lo, lo);
        float a = (std::cos((float)(std::fmod(t * 1000 / 3, 360.0)) * 3.14159265f / 180) / 10 + 0.8f) * (1 - c);
        C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 120, 40, (u8)(255 * 0.22f * a)), 1);
        additive(true);
        drawCentred(img(g_camp, spr::camp::smoke1), 330, 250, 0.015f, 0, &g, 4.5f, 3.5f);
        drawCentred(img(g_camp, spr::camp::smoke2), -20, 260, 0.016f, 0, &g, 2.5f, 2.0f);
        if (c > 0) {                                       // the coals: low, breathing slowly, dimmer as they cool
            const float glow = c * (0.30f + 0.35f * std::exp(-coldT / 4)) * (0.8f + 0.2f * std::sin(t * 1.7f));
            C2D_ImageTint r; C2D_PlainImageTint(&r, C(205, 52, 20, (u8)(255 * glow * 0.5f)), 1);
            drawCentred(img(g_camp, spr::camp::smoke1), 215, 268, 0.017f, 0, &r, 6.0f, 2.8f);
            C2D_PlainImageTint(&r, C(255, 100, 36, (u8)(255 * glow * 0.35f)), 1);
            drawCentred(img(g_camp, spr::camp::smoke1), 220, 268, 0.018f, 0, &r, 3.6f, 2.0f);
        }
        additive(false);
        if (!wisps.empty() || !ash.empty()) {
            static const int kS[3] = {spr::camp::smoke1, spr::camp::smoke2, spr::camp::smoke3};
            soft(true);
            for (const Wisp& w : wisps) {
                const float u = 1 - w.life / w.dur, al = std::min(1.0f, u * 6) * (1 - u) * 0.15f * c;
                C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(168, 170, 178, (u8)(255 * al)), 1);
                drawCentred(img(g_camp, kS[w.spr]), w.x, w.y, 0.03f, w.rot, &ti, w.flip ? -w.k : w.k, w.k);
            }
            C2D_Image d = img(g_sheet, spr::vfx_blurDot2);
            for (const Spark& e : ash) {
                const float u = e.life / e.dur, al = std::min(1.0f, (1 - u) * 6) * std::min(1.0f, u * 3) * 0.6f * c, k = e.size * 2 / d.subtex->width;
                C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(e.g, e.g, (u8)(e.g + 10), (u8)(255 * al)), 1);
                C2D_DrawImageAtRotated(d, e.x, e.y, 0.035f, 0, &ti, k, k);
            }
            soft(false);
        }
        drawSparks(embers, 0.04f);
    }
    static void drawSparks(const std::vector<Spark>& v, float z) {
        if (v.empty()) return;
        additive(true);
        C2D_Image d = img(g_sheet, spr::vfx_blurDot2);
        for (const Spark& e : v) {
            float u = e.life / e.dur, a = std::min(1.0f, (1 - u) * 5) * std::min(1.0f, u * 2);
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(255, e.g, (u8)(e.g / 3), (u8)(255 * a)), 1);
            float k = e.size * 2 / d.subtex->width;
            C2D_DrawImageAtRotated(d, e.x, e.y, z, 0, &ti, k, k);
        }
        additive(false);
    }
    bool drawScene() override {
        View v = topView();
        { stereo::Overscan os; drawRoom(v, 0.10f); }
        drawCover(v, 0.28f, 400, 240);
        if (shown && shineT >= 0) {                            // ShowCardBrieflyEffect: the upgraded card, centred
            // drawScale 0.01 -> 1 (scaleLerpSnap), fading out over its last 0.6 s; a small kick at each clank
            float a = shineT > 1.9f ? std::max(0.0f, (2.5f - shineT) / 0.6f) : 1;
            float kick = 0; for (float at : {0.2f, 0.6f, 0.8f}) if (shineT >= at && shineT < at + 0.15f) kick = std::max(kick, 0.04f * (1 - (shineT - at) / 0.15f));
            const float w = 120 * (std::max(0.01f, 1 - std::pow(0.5f, shineT * 12)) + kick);
            CardGrow grow(120, 120); drawCardFace(shown, 200 - w / 2, 120 - w * 1.4f / 2, 0.92f, w, a);
        }
        drawSparks(sparks, 0.93f);
        return true;
    }
    bool covers() const override { return true; }
    void drawBottom() override {
        View v = bottomView();
        drawBottomBackdrop();
        float out = selected ? std::min(1.0f, (0.5f - hideTimer) / 0.5f) : 0;   // the buttons leaving with hideStuffTimer
        if (!hidden && !complete) {
            drawCloud(v, 0.05f);
            for (int i = 0; i < (int)opts.size(); i++) {           // AbstractCampfireOption.render
                const Opt& o = opts[i];
                float x = v.x(btnGx(i)), y = v.y(btnGy(i)) + 8 * ease::fade(out), a = 1 - out;
                float pi = popIn(i), pop = 0.6f + 0.4f * backOut(pi);
                a *= std::min(1.0f, pi * 2.5f);
                if (usedI >= 0 && i != usedI) a *= 1 - std::min(1.0f, usedT / 0.25f);   // the others leave first
                float squeeze = i == pressI && pressT > 0 ? 1 - 0.08f * std::sin(3.14159f * (1 - pressT / 0.12f)) : 1;
                float k = o.scale * v.k * 2 * pop * squeeze * btnK();   // the 256 px art is packed at 128
                if (a <= 0.004f) continue;
                static const int kIcon[] = {spr::camp::rest, spr::camp::smith, spr::camp::lift, spr::camp::toke, spr::camp::dig, spr::camp::recall};
                C2D_Image im = img(g_camp, kIcon[o.kind]);
                C2D_ImageTint sh; C2D_PlainImageTint(&sh, C(0, 0, 0, (u8)(255 * a / 5)), 1);   // the shadow, 11 / -8 off
                C2D_DrawImageAtRotated(im, x + 11 * v.k, y + 8 * v.k, 0.1f, 0, &sh, k, k);
                float hov = o.usable ? std::max(0.0f, std::min(1.0f, (o.scale - 0.9f) * 10)) : 0;
                if (hov > 0) {
                    C2D_ImageTint ot; C2D_PlainImageTint(&ot, C(255, 237, 115, (u8)(255 * hov * a)), 1);   // (1, 0.93, 0.45, scaler)
                    C2D_DrawImageAtRotated(img(g_camp, spr::camp::outline), x, y, 0.101f, 0, &ot, k * 1.075f, k * 1.075f);
                }
                C2D_ImageTint bt;
                if (o.usable) C2D_AlphaImageTint(&bt, a);
                else C2D_PlainImageTint(&bt, C(128, 128, 128, (u8)(255 * a)), 1);   // GRAYSCALE: grey, keeping the art's shading below
                C2D_DrawImageAtRotated(im, x, y, 0.102f, 0, &bt, k, k);
                if (i == usedI && usedT >= 0 && usedT < 0.45f) {    // the used one flashes outward
                    float u = usedT / 0.45f;
                    C2D_ImageTint ft; C2D_PlainImageTint(&ft, C(255, 245, 200, (u8)(160 * (1 - u))), 1);
                    additive(true); C2D_DrawImageAtRotated(im, x, y, 0.1025f, 0, &ft, k * (1 + 0.3f * ease::pow3Out(u)), k * (1 + 0.3f * ease::pow3Out(u))); additive(false);
                }
                if (!o.usable) {                                    // the shading back, multiplied, so the art reads grey, not flat
                    C2D_ImageTint sd; C2D_PlainImageTint(&sd, C(255, 255, 255, (u8)(110 * a)), 0.35f);
                    C2D_DrawImageAtRotated(im, x, y, 0.103f, 0, &sd, k, k);
                }
                if (o.kind == Rest && o.usable && modui::minty(modui::M_ALWAYS)) {   // RestButtonRelics: what resting will use
                    float rx = x; const float ry = y - 64 * v.k; C2D_ImageTint rt; C2D_AlphaImageTint(&rt, a);
                    for (const char* id : {"Regal Pillow", "Dream Catcher"}) if (auto* r = s.ownedRelic(id)) { C2D_DrawImageAtRotated(Screen::relicImg(r->def), rx, ry, 0.1035f, 0, &rt, 0.9f, 0.9f); rx += 43 * v.k; }
                }
                // the label, top-aligned at cY - 60 - 50 * scale (topPanelInfoFont): GOLD, LIGHT_GRAY when unusable
                u32 lc = o.usable ? kGold : C(191, 191, 191);
                float ly = v.y(btnGy(i) - (60 + 50 * o.scale) * btnK()) - 5;   // 5 px up: the 3DS face sits lower in its line
                ui::setOutlineColor(C(64, 64, 64)); ui::setShadow(1, 0.33f);   // topPanelInfoFont: DARK_GRAY border, a shadow
                drawText(F_BOLD, o.label.c_str(), x, ly, 0.104f, (lc & 0x00FFFFFF) | ((u32)(255 * a) << 24), 1);
                ui::setOutlineColor(0); ui::setShadow(0, 0);
            }
            if (focus >= 0 && !selected) {                      // the hovered option's description, under the buttons
                const Opt& o = opts[focus];
                float a = o.usable ? std::max(0.0f, std::min(1.0f, (o.scale - 0.9f) * 10)) : 1;
                drawText(F_BODY, o.desc.c_str(), 160, v.y(opts.size() <= 2 ? 540 + 20 : btnGy((int)opts.size() - 1) - 140), 0.105f, (kCream & 0x00FFFFFF) | ((u32)(255 * a) << 24), 1);
            }
        }
        drawCover(v, 0.30f, 320, 240);
        s.iconRow();
    }
};
