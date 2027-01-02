// The home screen (MainMenuScreen + TitleBackground) and the profiles (SaveSlotScreen, SaveSlot, RenamePopup,
// DeleteSaveConfirmPopup). Included by proto.cpp after the rooms; run() owns one while no run is going.
//
// The title atlas is taller than the PC frame: TitleBackground draws mg3Bot (the Spire's base and the mountains)
// below the screen's foot, where a 16:9 window never shows it. The 3DS has the room for it: the top screen is the PC
// frame (the sky, the Spire's top, the logo and the clouds, 1920 -> 400 px), the touch screen carries on straight
// down to the Spire's base, so the two screens make one tall picture. The menu sits where the game keeps it, in the
// bottom-left corner of what you see: on the touch screen, over the base of the Spire. The save slots are on the
// touch screen too; the top screen shows the slot in focus, large.

// The world: the top screen is y 0..240, the touch screen 240..480, and 40 px in (the screens' own offset).
// libGDX y (up from the PC frame's foot) -> world y: the PC frame's 1080 rows are 225 px, 15 px down.
static constexpr float kTk = 400.0f / 1920;
static float tyw(float gy) { return (1080 - gy) * kTk + 15; }

struct HomeUi {
    Screen& s;
    explicit HomeUi(Screen& sc) : s(sc) {}
    enum State { MENU, SLOTS, DELETE, ABANDON, FADING, CHARSEL, STATS, CREDITS, COMPENDIUM, HISTORY, MODES, INPUT, MODS, UPDATE } state = MENU;
    ~HomeUi() { if (g_charsel) { C2D_SpriteSheetFree(g_charsel); g_charsel = nullptr; } if (hisSheet) C2D_SpriteSheetFree(hisSheet); if (panelBg) C2D_SpriteSheetFree(panelBg); }
    // TitleBackground
    float slider = 1, timer = 1, logoA = 1, t = 0, glowT = 0; bool activated = false;
    struct Cloud { int idx; float x, y, vx, vy, jiggle; };
    std::vector<Cloud> clouds;                       // midClouds (12) then topClouds (6), drawn in that order
    struct Dust { int img; float x, y, vx, vy, rot, av, life, life0, scale, a; u32 col; bool fx, fy; };
    std::vector<Dust> dust; float dustT = 2;
    struct Flame { int img; float ox, oy, vx, vy, life, life0, scale, a, r; };
    std::vector<Flame> flames; float flameT = 0.2f;
    // port: the campfire on the clearing (the art print's; the atlas keeps the clearing but no fire). The rest site's logs
    // and CampfireBurningEffect at kFireK of its size, in its px from the logs' middle, y up; embers over it
    struct Fire { int img; float x, y, vx, vy, vy2, scale, rot, life, bright, a; u32 col; bool flip; };
    std::vector<Fire> fires; float fireT = 0, emberT = 0;
    static constexpr float kFireK = 0.05f, kFireX = 312, kFireUp = 49;   // the title's px across, and up from mg3Bot's foot
    void fireTick(float dt) {
        if ((fireT -= dt) < 0) {
            fireT = 0.05f;
            for (int n = 0; n < 2; n++) {
                Fire f{}; f.img = spr::camp::flame4 + rndi(2); f.x = rnd(-150, 170); f.y = 60; f.vx = -(f.x - 10) * rnd(0.1f, 0.5f); f.vy2 = rnd(300, 560) - std::fabs(f.x - 10) * 1.6f;   // drawn in to one tongue
                f.col = C(255, (u8)rnd(95, 190), (u8)rnd(10, 60));             // oranger than the rest site's: this small, its flames add up to white
                f.rot = rnd(-10, 10); f.scale = rnd(2.6f, 3.6f); f.bright = rnd(0.2f, 0.5f); f.life = 1.75f; f.flip = rndi(1); fires.push_back(f);
            }
        }
        if ((emberT -= dt) < 0) {
            emberT = rnd(0.15f, 0.4f);
            Fire f{}; f.img = -1; f.x = rnd(-120, 160); f.y = 200; f.vx = rnd(-60, 60); f.vy = f.vy2 = rnd(350, 600); f.scale = rnd(1.6f, 2.8f);
            f.bright = rnd(0.6f, 1); f.life = 1.75f; f.col = C(255, (u8)rnd(110, 180), 50); fires.push_back(f);
        }
        for (size_t i = 0; i < fires.size();) {
            Fire& f = fires[i];
            f.x += f.vx * dt; f.y += f.vy * dt; f.vy = ease::follow(f.vy, f.vy2, dt * 3); f.life -= dt;
            if (f.life < 0) { f = fires.back(); fires.pop_back(); continue; }
            if (f.img >= 0) f.scale *= 1 - dt / 10;
            if (1.75f - f.life < 0.75f) f.a = f.bright * ease::fade((1.75f - f.life) / 0.75f); else if (f.life < 1) f.a = f.bright * ease::fade(f.life);
            i++;
        }
    }
    void fireDraw(float ox, float oy) {
        const float x = kFireX - ox, y = tyw(std::round(-45 * slider + 1080 - 2219)) - kFireUp - oy;
        C2D_Image dot = img(g_sheet, spr::vfx_blurDot2);
        const float pulse = std::cos(t * 1000 / 3 * 3.14159265f / 180) / 10 + 0.8f, dw = dot.subtex->width;
        additive(true);                                  // its light on the ground: the camp glow's pulse
        for (int n = 0; n < 2; n++) {
            // a drawn gradient: a sprite this stretched showed its texels as squares
            const u32 in = n ? C(255, 150, 50, (u8)(75 * pulse)) : C(255, 90, 20, (u8)(75 * pulse)), out = in & 0x00FFFFFF;
            const float rx = n ? 34 : 70, ry = n ? 11 : 24;
            for (int k = 0; k < 24; k++) {
                const float a0 = k * 3.14159265f / 12, a1 = (k + 1) * 3.14159265f / 12;
                C2D_DrawTriangle(x, y + 6, in, x + std::cos(a0) * rx, y + 6 + std::sin(a0) * ry, out, x + std::cos(a1) * rx, y + 6 + std::sin(a1) * ry, out, 0.131f);
            }
        }
        additive(false);
        drawCentred(img(g_title, spr::title::logs), x, y, 0.132f, 0, nullptr, 1, 1);
        additive(true);
        for (const Fire& f : fires) if (f.a > 0) {
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, (f.col & 0x00FFFFFF) | ((u32)(255 * std::min(1.0f, f.a)) << 24), 1);
            const float k = f.img < 0 ? f.scale / dw : f.scale * kFireK;
            drawCentred(f.img < 0 ? dot : img(g_camp, f.img), x + f.x * kFireK, y - f.y * kFireK, 0.133f, -f.rot * 3.14159265f / 180, &ti, f.flip ? -k : k, k);
        }
        additive(false);
    }
    // MainMenuScreen / MenuButton
    float blackT = 0;                                // CardCrawlGame.fadeIn(2): the menu comes up from black
    float blackLen = 2;
    float black() const { return ease::fade(blackT / blackLen); }
    // port: the title opens a screen higher, in the storm over the Spire, and pans down the painting to the campfire
    // (the game slides 45 px there). panT runs 1 -> 0; any press hurries it
    static constexpr float kPanTime = 3.2f, kPanH = 222;   // as far as title_roof reaches
    float panT = 0; bool panHurry = false;
    float cam() const { return -kPanH * ease::fade(panT); }
    struct Btn { int result; const char* label; float x = 0, hiA = 0; };   // result: 0 Play, 1 Quit, 2 Continue, 3 Abandon Run, 4 Statistics, 5 Settings, 6 Compendium, 7 Run History
    std::vector<Btn> btns; int sel = -1;
    float screenA = 0;                               // the darkening (0.8 under the slots; 1 fading out)
    bool quit = false, done = false, resume = false;   // resume: Continue (CardCrawlGame.loadingSave)
    // SaveSlotScreen
    int slotSel = 0; float slotA = 0; bool yesSel = false; float popA = 0;
    bool touchHeld = false; int pressAt = -1;        // what the stylus went down on (hitboxes act on release)
    float demoT = 0;
    // CreditsScreen (opened over the menu after a victory: DeathScreen's startOverButShowCredits). Its y's are the
    // game's px; here drawn at kCrK (the top screen's 400 / 1920, x 1.4 so the names read), the scroll kept in step.
    float crY = 0, crTarget = 0, crFadeT = 0, crThanksT = 3, crThanksA = 0, crSkipT = 0, crSkipX = -300, crA = 0;
    bool crSkippable = false, crClosing = false, crPanels = false;   // crPanels: opened from the Settings panels
    static constexpr float kCrStart = 400, kCrEnd = 15000, kCrK = 400.0f / 1920 * 1.4f;

    static float rnd(float a, float b) { return a + (b - a) * (std::rand() / (float)RAND_MAX); }
    static int rndi(int n) { return std::rand() % (n + 1); }

    // SaveSlot's completionPercentage: UnlockTracker.getCompletionPercentage for each profile, from its own prefs: the
    // ascension levels (of 60) 30%, the unlocks (of 15) 25%, the achievements 35%, the cards and relics seen 5% each
    float completion[3] = {};
    static float completionNow() {
        int asc = 0, un = 0, cards = 0, rel = 0, relN = 0;
        for (int c = 0; c < kClassCount; c++) { asc += charstat::get("ASCENSION_LEVEL", (PlayerClass)c); un += std::min(5, unlocks::progress((PlayerClass)c).level); }
        for (int i = 0; i < kCardLibraryOrderCount; i++) cards += seen::has('C', kCardDefs[kCardLibraryOrder[i]].id);
        for (int i = 0; i < kRelicDefCount; i++) if (relicShown(kRelicDefs[i])) { relN++; rel += seen::has('R', kRelicDefs[i].id); }
        auto of = [](float n, float d) { return std::min(1.0f, n / d); };
        return 100 * (of(asc, 60) * 0.3f + of(un, 15) * 0.25f + of(ach::count(), achCount()) * 0.35f + of(cards, kCardLibraryOrderCount) * 0.05f + of(rel, relN) * 0.05f);
    }
    void completionFill() {
        const Prefs keep = g_prefs;
        for (int i = 0; i < 3; i++) { completion[i] = 0; if (!g_profiles.name[i].empty()) { g_prefs.use(i); completion[i] = completionNow(); } }
        g_prefs = keep;
    }
    void enter(bool instant) {
        blackT = blackLen = instant ? 2 : 0.6f; panT = instant ? 0 : 1; panHurry = false;
        for (int i = 1; i <= 12; i++) clouds.push_back(newCloud(spr::clouds::mid1 + i - 1, rnd(-50, -10), rnd(-1920, 1920)));
        for (int i = 1; i <= 6; i++) clouds.push_back(newCloud(spr::clouds::top1 + i - 1, rnd(10, 50), rnd(-1920, 1920)));
        g_seededRun = false; setRules(RunRules());   // the menu: no run, so no seeded run and no modifiers
        setButtons();
        if (instant) { activated = true; timer = 0; slider = 0; }   // slideDownInstantly (back from a run)
        music::changeBGM("STS_MenuTheme_NewMix_v1"); // MainMenuScreen: changeBGM("MENU"), the WIND loop
        sfx::loop("WIND");
        sfx::ambienceFadeOut();                      // startOver: the run's scene fades its ambiance out
        g_profiles.load(); completionFill();
        if (g_profiles.def >= 0) useSlot(g_profiles.def);
    }
    // setMainMenuButtons, as a console build lists them: Settings, Statistics, then Abandon Run and Continue when the
    // profile has a run saved (anySaveFileExists), else Play. The 3DS keeps a Quit (MenuButton.QUIT: the PC's) since
    // a homebrew app leaves by itself. (Patch Notes are not ported.)
    void setButtons() {
        unlocks::runAll = -1; unlocks::load(g_profiles.def >= 0, g_profiles.def >= 0 && Screen::saveExists());   // UnlockTracker.refresh
        btns.clear();
        btns.push_back({1, spr::kMenuButtonText[8]});
        btns.push_back({5, spr::kMenuButtonText[12]});
        btns.push_back({8, tr("Mods")});             // BaseMod's button; the workshop is in there too
        if (upSeen) btns.push_back({9, tr("Update")});
        // StatsScreen.statScreenUnlocked, once a run has ended: Compendium (INFO; the port's Unlock Everything shows it
        // too) and Statistics
        if (statsUnlocked() || unlocks::everythingPref()) btns.push_back({6, spr::kMenuButtonText[14]});
        if (statsUnlocked()) btns.push_back({4, spr::kMenuButtonText[6]});
        if (g_profiles.def >= 0 && Screen::saveExists()) {
            btns.push_back({3, spr::kMenuButtonText[10]});
            btns.push_back({2, spr::kMenuButtonText[4]});
        } else btns.push_back({0, spr::kMenuButtonText[1]});
        sel = (int)btns.size() - 1;                  // updateMenuButtonController: the last one (Play / Continue)
    }
    // ConfirmPopup ABANDON_MAIN_MENU, yes: abandonRunFromMainMenu (the <class>_SPIRITS pref by the saved floor, the
    // save deleted), then the buttons again
    void abandon() {
        charstat::cur = Screen::savedClass();
        if (Screen::savedStandard()) g_prefs.put((std::string(characterDef(charstat::cur).id) + "_SPIRITS").c_str(), Screen::savedFloor() >= 16 ? 1 : 0);
        if (Screen::savedAsc() == 0) { charstat::add("LOSE_COUNT"); charstat::put("WIN_STREAK", 0); }   // StatsScreen.incrementDeath, not in Ascension Mode
        Screen::recordAbandoned();
        Screen::deleteSave();
        setButtons();
    }
    Cloud newCloud(int idx, float vx, float x) {
        Cloud c{idx, x, 1080 - 1100 + rnd(-50, 50), vx, 0, rnd(-4, 4)};
        c.vy = rnd(-vx / 10, vx / 10);
        return c;
    }
    void useSlot(int i) {
        g_profiles.def = i; g_profiles.save();
        g_prefs.use(i);
        std::snprintf(g_playerName, sizeof g_playerName, "%s", g_profiles.name[i].c_str());
        setButtons();                                // the slot's own run (or none)
    }

    // ---- update
    void tick() {
        const float dt = 1.0f / 60; t += dt; glowT += dt; s.tickShake();
        // TitleBackground.update
        {   // slowColorLerpSnap: lerp by dt * 3 a frame, snapping within 0.01
            const float to = state == COMPENDIUM || state == MODS || state == UPDATE ? 0.0f : state == SLOTS || state == DELETE ? 0.25f : 1.0f;   // the logo off the panels' and the galleries' top screen
            if (logoA != to) { logoA += (to - logoA) * dt * 3; if (std::fabs(logoA - to) < 0.01f) logoA = to; }
        }
        if (blackT > 0) { blackT = std::max(0.0f, blackT - dt); }
        if (panT > 0 && blackT <= 0) panT = std::max(0.0f, panT - dt / kPanTime * (panHurry ? 4 : 1));
        if (panT < 0.3f && black() < 0.55f) activate();   // renderBlackFadeScreen: the title slides by itself, here as the pan settles
        if (activated && timer != 0) { timer = std::max(0.0f, timer - dt); if (timer < 1) slider = timer * timer * timer * timer; }
        for (Cloud& c : clouds) {                    // TitleCloud.update: wrap round, new speed
            c.x += c.vx * dt; c.y += c.vy * dt;
            if (c.vx > 0 && c.x > 1920) { c.x = -1920; c.vx = rnd(10, 50); c.y = -20 + rnd(-50, 50); c.vy = rnd(-c.vx / 5, c.vx / 5); }
            else if (c.x < -1920) { c.x = 1920; c.vx = rnd(-50, -10); c.y = -20 + rnd(-50, 50); c.vy = rnd(-c.vx / 5, c.vx / 5); }
        }
        if ((dustT -= dt) < 0 && !g_opt.noFx) { dustT = 0.05f; dust.push_back(newDust()); }   // updateDust
        for (size_t i = 0; i < dust.size();) {
            Dust& d = dust[i];
            d.x += d.vx * dt; d.y += d.vy * dt; d.rot += d.av * dt;
            if (d.life0 - d.life >= 1 && d.life < 1) {      // Interpolation.fade from 0.2 to 0 over the last second
                const float u = 1 - d.life; d.a = 0.2f - 0.2f * (u * u * u * (u * (u * 6 - 15) + 10));
            }
            d.life -= dt; d.scale += dt / 3;
            if (d.life < 0) { d = dust.back(); dust.pop_back(); } else i++;
        }
        fireTick(dt);
        if (state != FADING) {                       // updateFlame (cleared while fading out)
            if ((flameT -= dt) < 0) { flameT = 0.05f; flames.push_back(newFlame()); }
        } else flames.clear();
        for (size_t i = 0; i < flames.size();) {
            Flame& f = flames[i];
            f.ox += f.vx * dt; f.oy += f.vy * dt; f.life -= dt;
            if (f.life < 0) { f = flames.back(); flames.pop_back(); continue; }
            if (f.life < 0.5f) { f.a = f.life; f.scale = f.life * 2; }
            else if (f.life0 - f.life < 0.5f) f.a = f.life0 - f.life;
            else f.a = 0.5f;
            i++;
        }
        if (s.st.on) s.settingsTick();
        upTick(); modesTick(dt); moA = ease::follow(moA, state == MODS ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 4));
        kbTick(dt); if (s.st.goInput) { s.st.goInput = false; openInput(); } s.inA = ease::follow(s.inA, state == INPUT ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 4));
        csA = ease::follow(csA, state == CHARSEL || (state == FADING && csA > 0.5f) ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 4));
        hisA = ease::follow(hisA, state == HISTORY ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 4));
        statsA = ease::follow(statsA, state == STATS ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 4));
        compTick(dt);
        if (state == CREDITS) creditsTick(dt);
        else crA = std::max(0.0f, crA - dt * 2);
        csGlowT += dt;
        // MenuButton.update: the focused one lights (0.9) and steps 25 px right; the rest fade back
        for (int i = 0; i < (int)btns.size(); i++) {
            Btn& b = btns[i]; const bool on = i == sel && state == MENU && slider < 0.5f;
            b.hiA = on ? 0.9f : std::max(0.0f, b.hiA - dt * 3);
            // hideMenuButtons: off to the left (-1000 + 30 each) while anything is open over the menu, back in after
            const bool gone = state != MENU && state != SLOTS && state != DELETE;
            const float to = gone ? -1000 + 30.0f * i : on ? 25 : 0;
            b.x = std::fabs(b.x - to) < 1 ? to : ease::follow(b.x, to, dt * 9);   // uiLerpSnap
        }
        // the darkening: SaveSlotScreen's 0.75, MainMenuScreen's fade to black
        const float target = state == FADING ? 1 : (state == SLOTS || state == DELETE) ? 0.75f : 0;
        if (state == FADING) screenA = std::min(1.0f, screenA + dt / 0.8f);
        else screenA = ease::follow(screenA, target, 1 - std::pow(0.001f, dt * 2));
        slotA = ease::follow(slotA, state == SLOTS || state == DELETE ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 2));
        popA = ease::follow(popA, state == DELETE || state == ABANDON || state == UPDATE ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 3));
        if (state == FADING && screenA >= 1) done = true;
        // updateRenameArea: no slot saved yet, so the slots open by themselves once the title has slid
        if (state == MENU && activated && slider <= 0.1f && g_profiles.def < 0) openSlots();
#if defined(STS3DS_DEV) && defined(STS3DS_HOMEDEMO)
        demo(dt);
#endif
    }
    Dust newDust() {                                 // TitleDustEffect
        Dust d; d.img = rndi(2); d.life = d.life0 = rnd(3, 4);
        d.x = -600 - 64 / 2; float y = rnd(1, 20); d.y = y * y - 64 / 2;
        d.vx = rnd(400, 1200); d.vy = rnd(-20, 20); d.av = rnd(-50, 50); d.rot = 0;
        float tmp = rnd(0.2f, 0.3f), g = tmp + rnd(0, 0.1f), r = g + rnd(0, 0.1f);
        d.col = C((u8)(r * 255), (u8)(g * 255), (u8)(tmp * 255)); d.a = 0.2f;
        d.scale = rnd(6, 8); d.fx = std::rand() & 1; d.fy = std::rand() & 1;
        return d;
    }
    Flame newFlame() {                               // LogoFlameEffect
        Flame f; f.img = rndi(2); f.ox = rnd(10, 30); f.oy = rnd(230, 240); f.vx = rnd(-10, 10); f.vy = rnd(30, 70);
        f.life = f.life0 = rnd(1, 1.5f); f.scale = 1; f.a = 0; f.r = rnd(0, 1);
        return f;
    }
    void activate() { if (!activated) { activated = true; timer = 1; } }   // TitleBackground: a click
    void openSlots() { state = SLOTS; slotSel = g_profiles.def >= 0 ? g_profiles.def : 0; s.retX = -400 * Screen::kRetK; }
    bool anySlot() const { for (int i = 0; i < 3; i++) if (!g_profiles.name[i].empty()) return true; return false; }
    void play() {                                    // CharacterSelectScreen's Embark: fadeOutMusic, isFadingOut
        sfx::play("UI_CLICK_1", 1, 0.9f);
        s.nextClass = (PlayerClass)csChosen;          // the run's class
        s.nextAsc = csAsc && ascOpen() ? csAscLevel : 0;
        if (!resume && s.nextSeedSet) if (const uint64_t m = trialSeedMods((int64_t)s.nextSeed)) {   // TrialHelper: a secret word for a seed
            RunRules r; r.trial = true; r.mods = m; s.nextRules = r;
            s.nextSeed = svcGetSystemTick();          // generateUnoffensiveSeed: the run's own is a new one
        }
        state = FADING; music::fadeOutBGM(); sfx::loopFadeOut();   // fadeOutMusic: the WIND over 5 s
    }
    // SaveSlotScreen.confirm
    void confirmSlot(int i) { useSlot(i); state = MENU; }
    // SaveSlotScreen.updateCancelButton: back to the current slot, or the first one with a name
    void cancelSlots() {
        if (g_profiles.def >= 0 && !g_profiles.name[g_profiles.def].empty()) { confirmSlot(g_profiles.def); return; }
        for (int i = 0; i < 3; i++) if (!g_profiles.name[i].empty()) { confirmSlot(i); return; }
    }
    // RenamePopup, on the port's keyboard (keyboard.inl). A new slot starts empty, as there.
    void rename(int i, bool fresh) {
        openKeyboard(spr::kRenameText[1], fresh ? std::string() : g_profiles.name[i], false, [this, i, fresh](const std::string& nm) {   // Enter  Your  Name
        g_profiles.name[i] = nm; g_profiles.save();
        if (fresh) confirmSlot(i);                   // RenamePopup on a new save: the slot is chosen
        else if (i == g_profiles.def) std::snprintf(g_playerName, sizeof g_playerName, "%s", nm.c_str());
        });
    }
    void deleteSlot(int i) {                         // SaveSlotScreen.deleteSlot (and SaveHelper.deletePrefs)
        g_profiles.name[i].clear(); g_profiles.playtime[i] = 0; completion[i] = 0; g_profiles.save();
        disk::remove(Prefs::pathFor(i)); disk::remove(Screen::histPath(i));
        if (i == g_profiles.def) { g_prefs.use(i); g_opt.path.clear(); }   // its options read again too
    }

    // ---- input
    // the bottom screen's hitboxes (local px)
    // MenuButton (touch): START_Y 120 over the foot, SPACE_Y * 2 apart, the hitbox SPACE_Y * 2 high (kU of each)
    // MenuButton: the game's 100 apart from 120 up would fill the touch screen at the game's label size; here the labels
    // are a size down (buttonLabelFont's 15 px), 26 px apart from the foot up; the last one (Play / Continue) leads: a
    // size up, set off from the rest. All on the profile icon's left edge, over a dark fade (menuBottom)
    static constexpr float kBtnX = 16, kBtnGap = 26;
    bool lead(int i) const { return i == (int)btns.size() - 1; }
    float btnGap() const { return btns.size() > 6 ? 24 : kBtnGap; }   // the seventh stays clear of the slot's icon
    float btnY(int i) const { return 218 - i * btnGap() - (lead(i) ? 7 : 0); }
    bool onBtn(int i, int px, int py) const { return px < 160 && std::fabs(py - btnY(i)) < (lead(i) ? 18 : btnGap() / 2); }
    // SaveSlot (kSk): 280 apart, the panel 800 x 234, the rename and delete hitboxes 90 px, 440 right of its middle
    static constexpr float kSlotCX = 156, kSlotW = 800 * 0.26f, kSlotH = 234 * 0.26f, kIconX = kSlotCX + 440 * 0.26f;
    static float slotY(int i) { return 34 + i * 66.0f; }   // the original's 280 apart at 0.26 is 73: closed up so the last clears Return
    static bool onSlot(int i, int px, int py) { return std::fabs(px - kSlotCX) < kSlotW / 2 && std::fabs(py - slotY(i)) < kSlotH / 2; }
    static bool onRename(int i, int px, int py) { return std::fabs(px - kIconX) < 14 && std::fabs(py - (slotY(i) - 11)) < 12; }
    static bool onDelete(int i, int px, int py) { return std::fabs(px - kIconX) < 14 && std::fabs(py - (slotY(i) + 13)) < 12; }
    static bool onName(int px, int py) { return px < 190 && py < 56; }
    static bool onYes(int px, int py) { return std::fabs(px - 116) < 42 && std::fabs(py - 176) < 18; }
    static bool onNo(int px, int py) { return std::fabs(px - 204) < 42 && std::fabs(py - 176) < 18; }

    void input(u32 down, u32 up, u32 held) {
        touchPosition tp; hidTouchRead(&tp);
        if (down & KEY_TOUCH) s.buttonsMode = false;
        else if (down & (KEY_A | KEY_B | KEY_X | KEY_Y | KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT)) s.buttonsMode = true;
        if (state == FADING) return;
        if (kbOn) { kbInput(down, up, held, tp); return; }
        if (s.st.on) { s.settingsInput(down, up, held); return; }
        if (state == CHARSEL) { charSelInput(down, up, held, tp); return; }
        if (state == MODES) { modesInput(down, up, held, tp); return; }
        if (state == MODS) { modsInput(down, up, held, tp); return; }
        if (state == INPUT) {
            const auto did = s.inInput(down, up, held, tp);
            if (did == Screen::IN_BACK) { sfx::play("UI_CLICK_1"); openPanels(3); compA = 1; }
            else if (did == Screen::IN_GAME) { openPanels(3); compA = 1; s.openSettings(); s.st.fromMenu = true; }      // the Game Settings tab
            return; }
        if (state == STATS) { statsInput(down, up, held, tp); return; }
        if (state == COMPENDIUM) { compInput(down, up, held, tp); return; }
        if (state == HISTORY) { hisInput(down, up, held, tp); return; }
        if (state == CREDITS) { creditsInput(down, held); return; }
        if (!activated) { if (down & (KEY_A | KEY_B | KEY_X | KEY_Y | KEY_TOUCH | KEY_DUP | KEY_DDOWN)) panHurry = true; return; }
        if (slider >= 0.5f) return;                  // MenuButton.update: hitboxes once the title has half slid
        const int px = tp.px, py = tp.py;
        if (state == UPDATE) { upInput(down, up, held, px, py); return; }
        if (state == MENU) {
            if (down & KEY_TOUCH) {
                pressAt = -1;
                for (int i = 0; i < (int)btns.size(); i++) if (onBtn(i, px, py)) { pressAt = i; if (sel != i) { sel = i; sfx::play("UI_HOVER", 0.75f); } }
                if (onName(px, py)) pressAt = 100;
            }
            if ((up & KEY_TOUCH) && pressAt >= 0) {
                const int p = pressAt; pressAt = -1;
                if (p == 100 && onName(lastX, lastY)) { sfx::play("UI_CLICK_1"); openSlots(); return; }
                if (p < (int)btns.size() && onBtn(p, lastX, lastY)) { click(p); return; }
            }
            if (held & KEY_TOUCH) { lastX = px; lastY = py; }
            if (down & (KEY_DUP | KEY_DDOWN)) {      // up: the next one higher (index + 1), as updateMenuButtonController
                sel = (sel + ((down & KEY_DUP) ? 1 : (int)btns.size() - 1)) % (int)btns.size();
                sfx::play("UI_HOVER", 0.75f);
            }
            if (down & KEY_A) click(sel);
            else if (down & KEY_X) { sfx::play("UI_CLICK_1"); openSlots(); }   // CInputActionSet.map: the profile
        } else if (state == SLOTS) {
            if (down & KEY_TOUCH) {
                pressAt = -1;
                for (int i = 0; i < 3; i++) {
                    const bool named = !g_profiles.name[i].empty();
                    if (named && onRename(i, px, py)) pressAt = 10 + i;
                    else if (named && onDelete(i, px, py)) pressAt = 20 + i;
                    else if (onSlot(i, px, py)) { pressAt = i; if (slotSel != i) { slotSel = i; sfx::play("UI_HOVER"); } }
                }
                if (anySlot() && Screen::onReturn(px, py)) { pressAt = 30; s.retPress = true; }
            }
            if (held & KEY_TOUCH) { lastX = px; lastY = py; }
            if ((up & KEY_TOUCH) && pressAt >= 0) {
                const int p = pressAt; pressAt = -1; s.retPress = false;
                if (p < 3 && onSlot(p, lastX, lastY)) slotClick(p);
                else if (p >= 10 && p < 13 && onRename(p - 10, lastX, lastY)) { sfx::play("UI_CLICK_1"); rename(p - 10, false); }
                else if (p >= 20 && p < 23 && onDelete(p - 20, lastX, lastY)) { sfx::play("UI_CLICK_1"); slotSel = p - 20; state = DELETE; popKind = 0; yesSel = false; }
                else if (p == 30 && Screen::onReturn(lastX, lastY)) cancelSlots();
                return;
            }
            if (down & (KEY_DUP | KEY_DDOWN)) { slotSel = (slotSel + ((down & KEY_DDOWN) ? 1 : 2)) % 3; sfx::play("UI_HOVER"); }
            if (down & KEY_A) slotClick(slotSel);
            else if ((down & KEY_X) && !g_profiles.name[slotSel].empty()) { sfx::play("UI_CLICK_1"); rename(slotSel, false); }   // proceed: rename
            else if ((down & KEY_Y) && !g_profiles.name[slotSel].empty()) { sfx::play("UI_CLICK_1"); state = DELETE; popKind = 0; yesSel = false; }   // topPanel: delete
            else if ((down & KEY_B) && anySlot()) cancelSlots();
        } else if (state == ABANDON) {
            if (down & KEY_TOUCH) pressAt = onYes(px, py) ? 1 : onNo(px, py) ? 0 : -1;
            if (held & KEY_TOUCH) { lastX = px; lastY = py; }
            if ((up & KEY_TOUCH) && pressAt >= 0) {
                const int p = pressAt; pressAt = -1;
                if (p == 1 && onYes(lastX, lastY)) { sfx::play("UI_CLICK_1"); abandon(); state = MENU; }
                else if (p == 0 && onNo(lastX, lastY)) { sfx::play("UI_CLICK_1"); state = MENU; }
                return;
            }
            if (down & (KEY_DLEFT | KEY_DRIGHT)) { yesSel = !yesSel; sfx::play("UI_HOVER"); }
            if (down & KEY_A) { sfx::play("UI_CLICK_1"); if (yesSel) abandon(); state = MENU; }
            else if (down & KEY_B) { sfx::play("UI_CLICK_1"); state = MENU; }
        } else if (state == DELETE) {
            if (down & KEY_TOUCH) pressAt = onYes(px, py) ? 1 : onNo(px, py) ? 0 : -1;
            if (held & KEY_TOUCH) { lastX = px; lastY = py; }
            if ((up & KEY_TOUCH) && pressAt >= 0) {
                const int p = pressAt; pressAt = -1;
                if (p == 1 && onYes(lastX, lastY)) { sfx::play("UI_CLICK_1"); deleteSlot(slotSel); state = SLOTS; }
                else if (p == 0 && onNo(lastX, lastY)) { sfx::play("UI_CLICK_1"); state = SLOTS; }
                return;
            }
            if (down & (KEY_DLEFT | KEY_DRIGHT)) { yesSel = !yesSel; sfx::play("UI_HOVER"); }
            if (down & KEY_A) { sfx::play("UI_CLICK_1"); if (yesSel) deleteSlot(slotSel); state = SLOTS; }
            else if (down & KEY_B) { sfx::play("UI_CLICK_1"); state = SLOTS; }
        }
    }
    int lastX = 0, lastY = 0;
    void click(int i) {
        sfx::play("UI_CLICK_1", 1, 0.9f);
        switch (btns[i].result) {
        case 0: openPanels(2); break;                // PLAY: Standard, Daily Climb, Custom
        case 2: resume = true; play(); break;        // RESUME_GAME
        case 4: openPanels(1); break;   // STAT: StatsScreen.open
        case 6: openCompendium(); break;
        case 8: openMods(); break;
        case 9: upOpen(); break;
        case 5: openPanels(3); break;                // SETTINGS: Game Settings, Input Settings, Credits
        case 3: state = ABANDON; popKind = 1; yesSel = false; break;   // ABANDON_RUN: abandonPopup.show()
        default: quit = true; break;
        }
    }
    void slotClick(int i) {                          // SaveSlot: an empty one asks for a name first
        sfx::play("UI_CLICK_1");
        slotSel = i;
        if (g_profiles.name[i].empty()) rename(i, true); else confirmSlot(i);
    }
#if defined(STS3DS_DEV) && defined(STS3DS_HOMEDEMO)
    // dev: `make homedemo=N`: 1 the title slides at 1.5 s (4: then Play at 4 s); 2 then the slots (slot 0 named after the console if
    // empty) at 3.5 s, the next slot in focus at 5 s; 3 then the delete popup at 6.5 s
    int demoStep = 0;
    void demo(float dt) {
        static const int hd = [] { int n = STS3DS_HOMEDEMO;                // sdmc:/homedemo.txt: one build, any N (28 needs its own)
                                   if (FILE* f = std::fopen("sdmc:/homedemo.txt", "r")) { if (std::fscanf(f, "%d", &n) != 1) n = STS3DS_HOMEDEMO; std::fclose(f); } return n; }();
        demoT += dt;
        if (demoStep == 0 && demoT > 1.5f) {
            if ((hd == 1 || hd >= 4) && g_profiles.def < 0 && !g_profiles.name[0].empty()) useSlot(0);   // the menu, not the slots
            activate(); demoStep = 1;
        }
        if ((hd == 30 || hd == 31) && demoStep == 1 && demoT > 2) { cuForceLock = hd == 31; openPanels(2); demoStep = 9; }   // 30: PLAY's three panels, 31: the Daily and Custom locked
        if (hd == 4 && demoStep == 1 && demoT > 4) { play(); demoStep = 9; }   // 4: Play at 4 s
        { static int visit = 0;   // 28: Play; Save & Quit at 10 s; Continue; the run dies at 10 s (death.inl); back here
          if (hd == 28 && demoStep == 1 && demoT > 3) { if (visit == 0) play(); else if (visit == 1) click(sel); visit++; demoStep = 9; } }
        if (hd == 5 && demoStep == 1 && demoT > 4) { click(sel); demoStep = 9; }   // 5: the last button (Continue) at 4 s
        if (hd == 6 && demoStep == 1 && demoT > 4) {   // 6: Abandon Run's popup at 4 s, No at 6 s
            for (int i = 0; i < (int)btns.size(); i++) if (btns[i].result == 3) { sel = i; click(i); }
            demoStep = 5; }
        if (hd == 6 && demoStep == 5 && demoT > 6) { state = MENU; demoStep = 9; }
        if (hd == 7 && demoStep == 1 && demoT > 3) { openCharSelect(); demoStep = 6; }   // 7: the character select, the Ironclad at 5 s
        if (hd == 7 && demoStep == 6 && demoT > 5) { csChoose(0); demoStep = 9; }
        if (hd == 27 && demoStep == 1 && demoT > 2) { openCharSelect(); demoStep = 40; }   // 27: the locked one's tip, then Back
        if (hd == 27 && demoStep == 40 && demoT > 3.5f) { csChoose(3); demoStep = 41; }
        if (hd == 27 && demoStep == 41 && demoT > 8) { csChoose(0); demoStep = 42; }   // then the Ironclad: his unlock lines
        if (hd == 27 && demoStep == 42 && demoT > 13) { closeCharSelect(); demoStep = 43; }
        if (hd == 25 && demoStep == 1 && demoT > 2) { openCharSelect(); demoStep = 6; }   // 25: the character select, the Defect
        if (hd == 29 && demoStep == 1 && demoT > 2) { openCharSelect(); csChoose(0); s.buttonsMode = true; demoStep = 50; }   // 29: a seed set, then Embark
        if (hd == 29 && demoStep == 50 && demoT > 3.5f) { s.nextSeed = (u64)sts::seedFromString("3DSPIRE"); s.nextSeedSet = true; demoStep = 51; }
        if (hd == 29 && demoStep == 51 && demoT > 7) { play(); demoStep = 9; }
        if (hd == 25 && demoStep == 6 && demoT > 3.5f) { csChoose(2); demoStep = 9; }
        if (hd == 26 && demoStep == 1 && demoT > 2) { openStats(); statsGo(-1); ach::put("SHRUG_IT_OFF"); demoStep = 30; }   // 26: Achievements
        if (hd == 26 && demoStep == 30 && demoT > 4) { achSel = 0; demoStep = 31; }   // one picked, then the grid scrolled
        if (hd == 26 && demoStep == 31 && demoT > 6) { achSel = 27; achShow(27); demoStep = 32; }
        if (hd == 8 && demoStep == 1 && demoT > 3) { openStats(); demoStep = 9; }       // 8: the statistics
        if (hd == 9 && demoStep == 1 && demoT > 3) { s.openSettings(); s.st.fromMenu = true; demoStep = 9; }   // 9: the settings
        if (hd >= 10 && hd <= 12 && demoStep == 1 && demoT > 1) { openCredits(); demoStep = 9; }
        // 20: the Compendium panels; 21: the cards (a card picked at 5 s, its upgrade at 6.5 s, the purple tab at 8 s);
        // 22: the relics (one picked at 5 s, scrolled at 7 s); 23: the potions; 24: the statistics, the Defect's at 5 s
        if (hd >= 20 && hd <= 23 && demoStep == 1 && demoT > 2) { openCompendium(); demoStep = 20; }
        if (hd >= 21 && hd <= 23 && demoStep == 20 && demoT > 3.5f) {
            compMode = hd - 20; if (compMode == 1) libFill(); else if (compMode == 2) relFill(); else potFill(); demoStep = 21; }
        if (hd >= 21 && hd <= 23 && demoStep == 21 && demoT > 5) { compStep(1); compStep(1); compStep(1); demoStep = 22; }
        if (hd == 21 && demoStep == 22 && demoT > 6.5f) { s.viewUpgrade = true; demoStep = 23; }
        if (hd == 21 && demoStep == 23 && demoT > 8) { s.viewUpgrade = false; libTab = 3; libFill(); compStep(1); demoStep = 24; }
        if (hd == 21 && demoStep == 24 && demoT > 11) { libSel = (int)libCards.size() - 2; compStep(1); demoStep = 25; }   // the last cards: the locked
        if (hd == 22 && demoStep == 22 && demoT > 7) { relSel = -1; compVel = 260; demoStep = 23; }
        if (hd == 22 && demoStep == 23 && demoT > 10) { for (int i = 0; i < (int)relList.size(); i++) if (isRelicLocked(relList[i]->id)) { relSel = i; break; } demoStep = 24; }   // a locked one
        if (hd == 24 && demoStep == 1 && demoT > 2) { openStats(); statsGo(0); demoStep = 30; }
        if (hd == 24 && demoStep == 30 && demoT > 5) { statsStep(-1); demoStep = 31; }   // 10: the credits; 11: from the
        if (hd == 11 && demoStep == 9 && demoT > 3) { crY = crTarget = kCrEnd - 100; demoStep = 10; }   // end, the thanks
        if (hd == 12 && demoStep == 9 && demoT > 3) { crY = crTarget = 9900; demoStep = 10; }   // 12: the accented names
        if (hd == 12 && demoStep == 10 && demoT > 4) { creditsInput(KEY_A, 0); demoStep = 11; }   // and the skip prompt
        if (hd >= 2 && hd <= 3 && demoStep == 1 && demoT > 3.5f) {
            if (g_profiles.name[0].empty()) { g_profiles.name[0] = "Player"; g_profiles.playtime[0] = 3723; g_profiles.save(); }
            openSlots(); slotSel = 0; demoStep = 2;
        }
        if (hd >= 2 && demoStep == 2 && demoT > 5) { slotSel = 1; demoStep = 3; }
        if (hd >= 3 && demoStep == 3 && demoT > 6.5f) { slotSel = 0; state = DELETE; demoStep = 4; }
    }
#endif

    // ---- drawing
    // a title layer whose canvas foot is at libGDX (gx, gy); world -> this screen: (ox, oy) off
    void layer(C2D_SpriteSheet sh, int i, const short (*place)[3], float gx, float gy, float ox, float oy, float z,
               const C2D_ImageTint* tint = nullptr) {
        C2D_Image im = img(sh, i);
        const float x = gx * kTk + place[i][0] - ox, y = tyw(gy) - place[i][2] + place[i][1] - oy;
        if (y > 240 || y + im.subtex->height < 0 || x > 400 || x + im.subtex->width < 0) return;
        C2D_DrawImageAt(im, x, y, z, tint, 1, 1);
    }
    void scene(bool top) {
        const float ox = top ? 0 : 40, oy = (top ? 0 : 240) + cam();
        const auto* P = spr::title::kPlace; C2D_SpriteSheet T = g_title;
        layer(T, spr::title::sky, P, 0, -100 * slider, ox, oy, 0.10f);
        layer(T, spr::title::mg3Bot, P, 0, std::round(-45 * slider + 1080 - 2219), ox, oy, 0.11f);
        layer(T, spr::title::mg3Top, P, 0, std::round(-45 * slider + 1080 - 1080), ox, oy, 0.12f);
        // the storm above the painting's first row (title_roof: 248 rows over it, 44 across it). It stays once the pan is over:
        // fading it showed the sky behind the painting's top edge
        C2D_DrawImageAt(img(T, spr::title::roof), -ox, std::round(15 + 45 * slider * kTk) - 248 - oy, 0.125f, nullptr, 1, 1);
        // the glows: additive, (1, 0.2, 0.1) at 0.1 + (cos + 1.25) / 5, the cosine turning once in 5.76 s
        additive(true);
        const float ga = 0.1f + (std::cos(glowT * 1000 / 16 * 3.14159265f / 180) + 1.25f) / 5;
        layer(T, spr::title::botGlow, P, 0, std::round(-45 * slider + 1080 - 2220), ox, oy, 0.13f, &gmMul(ga));
        layer(T, spr::title::topGlow, P, 0, -45 * slider + 1080 - 1080, ox, oy, 0.13f, &gmMul(ga));
        layer(T, spr::title::topGlow2, P, 0, -45 * slider + 1080 - 1080, ox, oy, 0.13f, &gmMul(ga));
        additive(false);
        if (!top && g_camp) fireDraw(ox, oy);
        // dust, then the clouds (mid, top), soft
        soft(true); sheetFilter(T, true);
        for (const Dust& d : dust) {
            C2D_Image im = img(T, spr::title::smoke1 + d.img * 2);
            const float x = (d.x + 32) * kTk - ox, y = tyw(d.y + 32 + (-50 * slider + 1080 - 1300)) - oy;
            const float sc = d.scale * kTk;
            if (y < -80 || y > 320) continue;
            C2D_ImageTint tt; C2D_PlainImageTint(&tt, (d.col & 0x00FFFFFF) | ((u32)(255 * d.a) << 24), 1);
            drawCentred(im, x, y, 0.14f, -d.rot * 3.14159265f / 180, &tt, d.fx ? -sc : sc, d.fy ? -sc : sc);
        }
        sheetFilter(T, false);
        for (const Cloud& c : clouds) layer(g_clouds, c.idx, spr::clouds::kPlace, c.x, (-55 + c.jiggle) * slider + c.y, ox, oy, 0.15f);
        soft(false);
        // the logo: 930 across, its middle 14 px over the frame's, 70 px lower while the title is up
        C2D_Image lg = img(T, spr::title::logo);
        C2D_ImageTint lt; C2D_PlainImageTint(&lt, C(255, 255, 255, (u8)(255 * logoA)), 0);
        C2D_DrawImageAt(lg, 930 * kTk - lg.subtex->width / 2.0f - ox, tyw(-70 * slider + 540 + 14) - lg.subtex->height / 2.0f - oy, 0.2f, &lt, 1, 1);
        // its blue flame: wisps (buffVFX1-3) rising from 260 px under the frame's middle, additive
        additive(true);
        for (const Flame& f : flames) {
            C2D_Image im = img(T, spr::title::flame1 + f.img * 2);
            C2D_ImageTint ft; C2D_PlainImageTint(&ft, C((u8)(255 * f.r), 255, 255, (u8)(255 * f.a * logoA)), 0);   // port: fades with its logo (the game leaves it lit)
            // sb.draw puts the region's corner at (x + offsetX, y + offsetY), scaled about its middle (buffVFX: 30 x 29)
            drawCentred(im, (960 + f.ox + 15) * kTk - ox, tyw(-70 * slider + 540 - 260 + f.oy + 14.5f) - oy, 0.21f, 0, &ft, f.scale * kTk, f.scale * kTk);
        }
        additive(false);
    }
    C2D_ImageTint gmTint;
    const C2D_ImageTint& gmMul(float ga) {           // (1, 0.2, 0.1, a) times the glow art (sb.setColor)
        const u32 c = C(255, 51, 25, (u8)(255 * std::min(1.0f, ga)));
        for (int k = 0; k < 4; k++) { gmTint.corners[k].color = c; gmTint.corners[k].blend = 0; }
        return gmTint;
    }
    void darken(float a, float z, float w) { if (a > 0.004f) C2D_DrawRectSolid(-8, 0, z, w + 16, 240, C(0, 0, 0, (u8)(255 * std::min(1.0f, a)))); }

    void drawTop() {
        additive(false); s.applyShake();             // the character select's
        { stereo::Plane sp(-8, 40); stereo::Overscan os; scene(true); }   // the sky (z 0.10) 4 px behind the screen, the logo (0.2) on it
        stereo::Plane sp = stereo::over(0.7f);
        darken(screenA, 0.7f, 400);
        if (slotA > 0.01f) slotsTop(0.75f);
        // each over the one it was opened from, which stays under it until it has faded in
        if (compA > 0.01f && std::max({statsA, hisA, csA, modeA, s.inA}) < 0.98f) compTop(0.8f);
        if (csA > 0.01f) charSelTop(0.84f);
        if (modeA > 0.01f) modesTop(0.84f);
        if (moA > 0.01f) modsTop(0.84f);
        if (upA > 0.01f) upTop(0.84f);
        if (const float a = s.inA; a > 0.01f) {
            C2D_DrawRectSolid(-8, 0, 0.84f, 416, 240, C(8, 10, 14, (u8)(255 * a)));
            panelTop(2, 0.841f, a); C2D_DrawRectSolid(-8, 0, 0.844f, 416, 240, C(0, 0, 0, (u8)(190 * a)));
            s.inTop(0.846f); }
        if (statsA > 0.01f && hisA < 0.98f) statsTop(0.84f);
        if (hisA > 0.01f) hisTop(0.87f);
        if (crA > 0.004f) creditsTop(0.9f);
        if (kbA > 0.01f) kbTop(0.92f);
        if (s.st.on) s.settingsTop();
        if (blackT > 0) C2D_DrawRectSolid(-8, 0, 0.999f, 416, 240, C(0, 0, 0, (u8)(255 * black())));
    }
    void drawBottom() {
        additive(false);
        scene(false);
        if (state != CREDITS && crA < 0.004f) menuBottom(0.5f);   // hideMenuButtons
        darken(screenA, 0.7f, 320);
        if (crA > 0.004f) creditsBottom(0.9f);
        if (slotA > 0.01f) slotsBottom(0.75f);
        if (popA > 0.01f) {
            if (state == UPDATE || (state != DELETE && state != ABANDON && popKind == 2)) upBottom(0.85f);
            else if (state == ABANDON || (state != DELETE && popKind == 1))   // ConfirmPopup ABANDON_MAIN_MENU: SettingsScreen TEXT[0], TEXT[2]
                deleteBottom(0.85f, spr::kSettingsScreenText[0], spr::kSettingsScreenText[2], spr::kConfirmPopupText[2], spr::kConfirmPopupText[3]);
            else deleteBottom(0.85f, spr::kDeletePopupText[0], spr::kDeletePopupText[3], spr::kDeletePopupText[1], spr::kDeletePopupText[2]);
        }
        if (compA > 0.01f && std::max({statsA, hisA, csA, modeA, s.inA}) < 0.98f) compBottom(0.8f);
        if (csA > 0.01f) charSelBottom(0.84f);
        if (modeA > 0.01f) modesBottom(0.84f);
        if (moA > 0.01f) modsBottom(0.84f);
        if (s.inA > 0.01f) s.inBottom(0.84f, 0.001f, state != INPUT);
        if (statsA > 0.01f && hisA < 0.98f) statsBottom(0.84f);
        if (hisA > 0.01f) hisBottom(0.87f);
        if (kbA > 0.01f) kbBottom(0.92f);
        if (s.st.on) s.settingsBottom();
        if (blackT > 0) C2D_DrawRectSolid(0, 0, 0.999f, 320, 240, C(0, 0, 0, (u8)(255 * black())));
    }
#include "ui/charsel.inl"
#include "ui/compendium.inl"
#include "ui/gallery.inl"
#include "ui/keyboard.inl"
void openInput() { state = INPUT; s.inOpen(); }
#include "ui/playmodes.inl"
#include "ui/modscreen.inl"
#include "ui/history.inl"
    // ---- CreditsScreen: the black fades in over 2 s, the logo and the lines scroll up at 50 px/s (D-pad up / down
    // 300, L / R 1000, as its controller keys), the thank-you fades in past the end. A press slides in "Tap again to
    // exit" for 2 s; a second press then closes it, back to the menu.
    void openCredits() {
        state = CREDITS; activated = true; timer = 0; slider = 0;
        crY = crTarget = kCrStart; crFadeT = 2; crThanksT = 3; crThanksA = 0; crSkipT = 0; crSkipX = -300;
        crSkippable = crClosing = false;
    }
    void creditsClose() { state = MENU; if (crPanels) { crPanels = false; openPanels(3); compA = 1; } }
    void creditsTick(float dt) {
        crTarget += dt * 50;
        if (crY > kCrEnd) { crThanksT = std::max(0.0f, crThanksT - dt); crThanksA = 1 - ease::fade(crThanksT / 3); }
        if (crY != crTarget) { crY += (crTarget - crY) * std::min(1.0f, dt * 10); if (std::fabs(crY - crTarget) < 0.5f) crY = crTarget; }   // scrollSnapLerpSpeed
        crFadeT = std::max(0.0f, crFadeT - dt);
        crA = 1 - ease::fade(crFadeT / 2);
        if (crSkipT != 0) {                          // skipLogic
            crSkipT -= dt;
            if (!crSkippable && !crClosing) crSkipX = ease::lerp(50, -300, ease::swingIn(std::max(0.0f, crSkipT * 2)));
            else if (crClosing) crSkipX = ease::lerp(-300, 50, ease::fade(std::max(0.0f, crSkipT * 2)));
            else crSkipX = 50;
            if (crSkipT < 0) {
                if (!crSkippable && !crClosing) { crSkippable = true; crSkipT = 2; }
                else if (!crClosing) { crClosing = true; crSkippable = false; crSkipT = 0.5f; }
                else { crSkippable = crClosing = false; crSkipT = 0; }
            }
        }
    }
    void creditsInput(u32 down, u32 held) {
        (void)held;
        if (down & KEY_B) { creditsClose(); return; }                    // pressedEscape
        if (crThanksA == 0) {
            if (down & KEY_DUP) crTarget -= 300; else if (down & KEY_DDOWN) crTarget += 300;
            else if (down & KEY_L) crTarget -= 1000; else if (down & KEY_R) crTarget += 1000;
        }
        if (down & (KEY_A | KEY_TOUCH)) {
            if (crSkippable) creditsClose();
            else if (crSkipT == 0) { crSkipT = 0.5f; crSkipX = 50; }
        }
    }
    // the black over the touch screen too, and the skip prompt there (where the taps are): SKIP_END_X 50 from the left,
    // 50 up from the bottom, BLUE_TEXT_COLOR; [A] "to exit" with buttons, "Tap again to exit" with the stylus
    void creditsBottom(float z) {
        C2D_DrawRectSolid(0, 0, z, 320, 240, C(0, 0, 0, (u8)(255 * crA)));
        if (crSkipX <= -300) return;
        const float x = 10 + (crSkipX - 50) * (320.0f / 1920), y = 240 - 50 * (320.0f / 1920) - ui::lineHeight(ui::F_BODY);
        const u32 blue = al(C(135, 206, 235), crA);
        if (s.buttonsMode) {
            drawCentred(img(g_sheet, spr::btn_a), x + 6, y + ui::lineHeight(ui::F_BODY) / 2, z + 0.004f, 0, nullptr, 1, 1);
            drawText(ui::F_BODY, spr::kCreditsScreenText[1], x + 15, y, z + 0.004f, blue, 0, false);
        } else drawText(ui::F_BODY, spr::kCreditsScreenText[2], x, y, z + 0.004f, blue, 0, false);
    }
    void creditsTop(float z) {
        C2D_DrawRectSolid(-8, 0, z, 416, 240, C(0, 0, 0, (u8)(255 * crA)));
        const float a = crA;
        auto sy = [&](float gyv) { return 240 - gyv * kCrK; };
        {   // the logo, centred on (WIDTH / 2, currentY)
            C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
            const C2D_Image lg = img(g_title, spr::title::creditsLogo);
            const float k = kCrK / (400.0f / 1920);
            C2D_DrawImageAtRotated(lg, 200, sy(crY), z + 0.001f, 0, &t, k, k);
        }
        float off = -400;                                            // tmpY: each header 150 under, each name 45
        for (const auto& L : spr::kCreditLines) {
            off -= L.header ? 150 : 45;
            const float y = sy(off + crY);
            if (y < -20 || y > 260) continue;
            const ui::Font f = L.header ? ui::F_SMALL : ui::F_BODY;   // tipBodyFont gold, panelNameFont cream
            const u32 col = L.header ? kGold : kCream;
            drawText(f, L.text, 200, y - ui::inkMid(f, 'H'), z + 0.002f, al(col, a), 1, false);
        }
        if (crThanksA > 0)                                           // THANKS_MSG, buttonLabelFont, the middle
            drawText(ui::F_REG, spr::kCreditsThanks, 200, 120 - ui::inkMid(ui::F_REG, 'H'), z + 0.003f, al(kCream, crThanksA), 1, false);
    }
    // ---- the touch screen's UI. The game lays its menu out for touch (Settings.isTouchScreen: SPACE_Y doubled, the
    // labels in losePowerFont at 1.25, the name in cardEnergyFont_L at 0.9); here at a third of its size (kU), the
    // text a little larger (0.4) so it reads on the small screen. Every face is the game's: Kreon Regular, no border,
    // its quarter-black drop shadow (FontHelper: shadowOffset 4, QUARTER_TRANSPARENT_BLACK), unless noted.
    static constexpr float kU = 1.0f / 3;
    static u32 al(u32 c, float a) { return (c & 0x00FFFFFF) | ((u32)((c >> 24) * std::min(1.0f, std::max(0.0f, a))) << 24); }
    static void shadowed(ui::Font f, const char* s, float x, float y, float z, u32 col, int align = 0) {
        drawText(f, s, x + 1, y + 1, z, C(0, 0, 0, (u8)(64 * (col >> 24) / 255)), align, false);
        drawText(f, s, x, y, z + 0.0005f, col, align, false);
    }
    static void shadowedMid(ui::Font f, const char* s, float x, float cy, float z, u32 col, int align = 0) {
        shadowed(f, s, x, std::floor(cy - ui::inkMid(f, 'H') + 0.5f), z, col, align);
    }
    // MainMenuScreen.renderNameEdit (mobile: the name in cardEnergyFont_L (Kreon Bold) at 0.9, gold; under it
    // "tap to edit", or the map key's image and "to edit" for a pad, in cardDescFont_N, SKY), sliding in with the title;
    // the MenuButtons (bottom left, from START_Y up by SPACE_Y * 2; menu_option_highlight additive under the focused
    // one at 1.2 high, which steps 25 right), sliding in from the left with circleIn
    void menuBottom(float z) {
        const float ma = (1 - slotA) * (1 - upW);        // hideMenuButtons: gone while the slots are up (and while an update works)
        if (ma <= 0.01f) return;
        const float lerper = 1 - std::sqrt(std::max(0.0f, 1 - slider * slider));   // circleIn
        // mobile: the save slot's picture (getSaveSlotImg: PROFILE_A-C, 100 px at 1, centred 70 in and 70 down), the
        // name and its line 140 in
        // port: the tag a size up (the game's is sized for a 1080p screen; at a third it read smaller than the buttons)
        const float nx = 58 - 500 * kU * slider;
        // port: a dark fade down the left behind the tag and the labels, so they read over the painting; goes with them
        const float sc = ma * (1 - lerper) * (btns.empty() ? 1 : 1 - std::min(1.0f, std::max(0.0f, -btns[0].x / 600)));
        if (sc > 0.01f) {
            const u32 d = C(8, 8, 14, (u8)(190 * sc)), m = C(8, 8, 14, (u8)(120 * sc)), n = C(8, 8, 14, 0);
            C2D_DrawRectangle(0, 0, z - 0.002f, 90, 240, d, m, d, m); C2D_DrawRectangle(90, 0, z - 0.002f, 100, 240, m, n, m, n);
        }
        const u32 sky = C(135, 206, 235);
        if (g_profiles.def >= 0 && !g_profiles.name[g_profiles.def].empty()) {
            C2D_ImageTint it; C2D_PlainImageTint(&it, C(255, 255, 255, (u8)(255 * ma)), 0);
            drawCentred(img(g_title, spr::title::icon1 + g_profiles.def), 29 - 500 * kU * slider, 29, z, 0, &it, 1.4f * kU / 0.45f, 1.4f * kU / 0.45f);
            ringText(F_BIG, g_playerName, nx, 7, z, al(pressAt == 100 ? kGreen : kGold, ma), 0, kRingGray);   // cardEnergyFont_L: its 0.3 grey border
            if (s.buttonsMode) {
                C2D_Image k = img(g_sheet, spr::btn_x);
                C2D_ImageTint kt; C2D_PlainImageTint(&kt, C(255, 255, 255, (u8)(255 * ma)), 0);
                C2D_DrawImageAt(k, nx, 33, z, &kt, 0.9f, 0.9f);
                shadowed(F_BODY, spr::kMainMenuText[4], nx + k.subtex->width * 0.9f + 3, 33, z, al(sky, ma));
            } else shadowed(F_BODY, spr::kMainMenuText[5], nx, 33, z, al(sky, ma));
        }
        for (int i = 0; i < (int)btns.size(); i++) {
            const Btn& b = btns[i];
            const float sx = (-1000 * lerper - i * 250 * lerper) * kU;
            const bool ld = lead(i); const float lx = kBtnX + b.x * kU * (b.x > 0 ? 0.7f : 1) + sx, cy = btnY(i);
            if (b.hiA > 0.01f) {
                additive(true);
                C2D_Image h = img(g_title, spr::title::highlight);   // packed at 0.5 of 358 x 104
                C2D_ImageTint ht; C2D_PlainImageTint(&ht, C(255, 255, 255, (u8)(130 * b.hiA * ma)), 0);   // port: softer, the label stays readable on it
                drawCentred(h, lx + (ld ? 47 : 36), cy - 1, z, 0, &ht, (ld ? 1.15f : 0.9f) * kU / 0.5f, (ld ? 1.2f : 0.95f) * kU / 0.5f);
                additive(false);
            }
            ringMid(ld ? F_BIG : F_REG, b.label, lx, cy, z + 0.01f, al(kCream, ma), 0, kRingDark);   // losePowerFont: 0.3 grey border
        }
    }
    // SaveSlot.render at kSk of the game's size (800 x 260 panel, squashed to 0.9 high; 1.02 and lit with half white
    // while hovered), PROFILE_A-C 290 left of its middle, the name (buttonLabelFont, gold) and "Playtime" (charDescFont,
    // cream) 180 in from its left, or "Empty Slot" (buttonLabelFont, gold) in the middle. The completion percentage
    // stands right of them.
    static constexpr float kSk = 0.26f;
    void slotPanel(int i, float cx, float cy, float k, float z, float a, bool big) {
        C2D_Image p = img(g_title, spr::title::slot);   // packed at 0.45 of 800 x 260
        const bool hov = i == slotSel && !big;
        const float sx = k / 0.45f * (hov ? 1.02f : 1), sy = sx * 0.9f;
        C2D_ImageTint pt; C2D_PlainImageTint(&pt, C(255, 255, 255, (u8)(255 * a)), 0);
        drawCentred(p, cx, cy, z, 0, &pt, sx, sy);
        if (hov) {
            additive(true); C2D_ImageTint ht; C2D_PlainImageTint(&ht, C(255, 255, 255, (u8)(128 * a)), 0);
            drawCentred(p, cx, cy, z + 0.001f, 0, &ht, sx, sy); additive(false);
        }
        const ui::Font nf = big ? F_LABEL : F_REG, tf = big ? F_REG : F_BODY;
        const std::string& nm = g_profiles.name[i];
        if (nm.empty()) { ringMid(nf, spr::kSaveSlotText[1], cx, cy, z + 0.002f, al(kGold, a), 1, kRingLabel); return; }   // buttonLabelFont
        C2D_Image ic = img(g_title, spr::title::icon1 + i);
        drawCentred(ic, cx - 290 * k, cy, z + 0.002f, 0, &pt, k / 0.45f, k / 0.45f);
        const float tx = cx - 400 * k + 180 * k, gap = big ? 11 : 8.5f;
        // the completion (charTitleFont, gold): 240 right of the middle; "0%" and "100%" whole, else to a tenth
        const float pc = completion[i]; char cb[16];
        if (pc <= 0 || pc >= 100) std::snprintf(cb, sizeof cb, "%d%%", (int)pc); else std::snprintf(cb, sizeof cb, "%.1f%%", pc);
        const ui::Font cf = big ? F_BIG : F_REG; const float cxr = cx + 328 * k;   // as far in as the icon is on the left, clear of the bevel
        ringMid(cf, cb, cxr, cy, z + 0.002f, al(kGold, a), 2, kRingLabel);
        const float room = cxr - ui::textWidth(cf, cb) - 6 - tx;     // a long name takes a smaller face beside it
        ringMid(ui::textWidth(nf, nm.c_str()) <= room ? nf : big ? F_REG : ui::textWidth(F_BODY, nm.c_str()) <= room ? F_BODY : F_SMALL, nm.c_str(), tx, cy - gap, z + 0.002f, al(kGold, a), 0, kRingLabel);
        char b[48]; long t_ = g_profiles.playtime[i];   // CharStat.formatHMSM(int): %01d:%02d:%02d
        std::snprintf(b, sizeof b, "%s%01d:%02d:%02d", spr::kSaveSlotText[0], (int)(t_ / 3600), (int)(t_ / 60 % 60), (int)(t_ % 60));
        shadowedMid(tf, b, tx, cy + gap, z + 0.002f, al(kCream, a));
    }
    void slotsBottom(float z) {
        for (int i = 0; i < 3; i++) {
            const float cy = slotY(i) + (1 - slotA) * 12;
            slotPanel(i, kSlotCX, cy, kSk, z, slotA, false);
            if (!g_profiles.name[i].empty()) {       // renameHb 44 over the middle, deleteHb 91 under it, 440 right
                C2D_ImageTint it; C2D_PlainImageTint(&it, C(255, 255, 255, (u8)(255 * slotA)), 0);
                const float ik = 90 * kSk / 36;       // 90 px hitboxes; the icons packed at 36 px
                drawCentred(img(g_title, spr::title::rename), kIconX, cy - 44 * kSk, z + 0.003f, 0, &it, ik, ik);
                drawCentred(img(g_title, spr::title::del), kIconX, cy + 47 * kSk + 1, z + 0.003f, 0, &it, ik, ik);
            }
        }
        if (anySlot()) s.returnButton(z + 0.01f, spr::kMainMenuText[2], 0, state != SLOTS);
    }
    // The slot in focus, large, on the top screen; renderSelectSlotMessage at the foot (topPanelAmountFont: "Choose a
    // Save Slot" cream, or Rename in BLUE / Delete this Save in RED while those are pointed at), with the pad's keys
    void slotsTop(float z) {
        slotPanel(slotSel, 200, 100, 0.42f, z, slotA, true);
        const bool named = !g_profiles.name[slotSel].empty() && state == SLOTS;
        if (named && s.buttonsMode) {
            float x = 200 - (ui::textWidth(F_BODY, spr::kSaveSlotScreenText[1]) + ui::textWidth(F_BODY, spr::kSaveSlotScreenText[2]) + 2 * 17 + 14) / 2;
            auto key = [&](int glyph, const char* label, u32 col) {
                C2D_Image k = img(g_sheet, glyph); C2D_DrawImageAt(k, x, 168, z, nullptr, 1, 1);
                x += k.subtex->width + 3;
                shadowed(F_BODY, label, x, 169, z, al(col, slotA)); x += ui::textWidth(F_BODY, label) + 14;
            };
            key(spr::btn_x, spr::kSaveSlotScreenText[1], C(135, 206, 235));
            key(spr::btn_y, spr::kSaveSlotScreenText[2], kRed);
        }
        int msg = 0; u32 mc = kCream;
        if (pressAt >= 10 && pressAt < 13) { msg = 1; mc = C(135, 206, 235); }
        else if (pressAt >= 20 && pressAt < 23) { msg = 2; mc = kRed; }
        ringMid(F_REG, spr::kSaveSlotScreenText[msg], 200, 240 - 80 * kTk * 1.6f, z, al(mc, slotA), 1, kRingHalf);   // topPanelAmountFont
    }
    // DeleteSaveConfirmPopup (ConfirmPopup): the darkening, OPTION_CONFIRM, its title (buttonLabelFont, gold), the
    // warning (tipBodyFont, cream), Yes and No (cardTitleFont, cream) on their buttons
    float warnT = 0;
    int popKind = 0;                                 // the popup fading out: 0 delete, 1 abandon, 2 a newer version
    void deleteBottom(float z, const char* title, const char* desc, const char* yesL, const char* noL, int buttons = 2) {      // 1: only No, in the middle
        darken(popA * 0.75f, z, 320);
        const float a = popA;
        C2D_ImageTint pt; C2D_PlainImageTint(&pt, C(255, 255, 255, (u8)(255 * a)), 0);
        drawCentred(img(g_title, spr::title::popup), 160, 120, z + 0.01f, 0, &pt, 1, 1);
        if (state == DELETE) {                       // WarningSignEffect over it, one a second: scarlet, in over 0.1 s, out by pow2Out
            warnT = std::fmod(warnT + 1.0f / 60, 1.0f);
            const float wa = warnT < 0.1f ? ease::fade(warnT * 10) : ease::pow2Out(1 - warnT);
            C2D_ImageTint w; C2D_PlainImageTint(&w, C(255, 52, 28, (u8)(255 * wa * a)), 1);
            additive(true); drawCentred(img(g_title, spr::title::warning), 160, 20, z + 0.011f, 0, &w, 1, 1); additive(false);
        } else warnT = 0;
        shadowedMid(F_REG, title, 160, 58, z + 0.02f, al(kGold, a), 1);
        const float wy = 76;
        ui::drawWrapped(F_BODY, desc, 92 + 1, wy + 1, 136, z + 0.02f, C(0, 0, 0, (u8)(64 * a)), 1, false);
        ui::drawWrapped(F_BODY, desc, 92, wy, 136, z + 0.021f, al(kCream, a), 1, false);
        for (int k = 2 - buttons; k < 2; k++) {
            const bool yes = k == 0, on = yes == yesSel && s.buttonsMode;
            const float bx = buttons == 1 ? 160 : yes ? 116 : 204;
            C2D_Image b = img(g_title, yes ? spr::title::yes : spr::title::no);
            C2D_ImageTint bt; C2D_PlainImageTint(&bt, C(255, 255, 255, (u8)(255 * a)), 0);
            drawCentred(b, bx, 176, z + 0.02f, 0, &bt, on ? 1.05f : 1, on ? 1.05f : 1);
            if (on) { additive(true); C2D_ImageTint h; C2D_PlainImageTint(&h, C(255, 255, 255, (u8)(64 * a)), 0);
                      drawCentred(b, bx, 176, z + 0.021f, 0, &h, 1.05f, 1.05f); additive(false); }
            ringMid(F_BODY, yes ? yesL : noL, bx, 175, z + 0.03f, al(kCream, a), 1, kRingLabel);   // buttonLabelFont
        }
    }
};
