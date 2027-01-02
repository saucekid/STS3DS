    // ---- NeowUnlockScreen and UnlockCharacterScreen (included inside Screen, after the death screen that opens them).
    //
    // A run's end unlocked something: three cards or three relics of the class, or a new character. The original's one
    // screen over both of the 3DS's: its flat colour, 30 light cones turning about its centre (the top screen's; they
    // reach down into the touch screen, 40 px in), RoomShineEffect's glints; the banner and the three items on top
    // (the cards large enough to read, a relic with its description under its name, which the original shows on a hover);
    // the note line on its blur and the Continue button (UnlockConfirmButton) on the touch screen.
    struct UnlockCone { int img; float dur, start, rot, av, g, a = 0; };
    struct UnlockShine { bool two; float x, y, vy, dur, start, alpha, a, b, scale, target, rot; };
    struct UnlockView {
        bool on = false; int cls = -1;                          // cls: the new character (PlayerClass), or -1
        const UnlockItem* items = nullptr;
        std::unique_ptr<Combat> maker; std::vector<Card*> cards; std::vector<const RelicDef*> relics;
        float t = 0, shineT = 0; bool press = false;
        std::vector<UnlockCone> cones; std::vector<UnlockShine> shines;
        const gfx::SpineAsset* asset = nullptr; std::shared_ptr<spine::Skeleton> sk;
        std::shared_ptr<spine::AnimationStateData> sd; std::shared_ptr<spine::AnimationState> st;
    } unl;
    bool unlockUp() const { return unl.on; }
    static constexpr float kUnlX[3] = {70, 200, 330}, kUnlCardW = 124, kUnlBtnY = 188;

    void newCone(UnlockCone& k) {                               // ConeEffect
        k.img = std::rand() % 6 == 0 ? spr::ftue::cone9 : std::rand() % 2 ? spr::ftue::cone7 : spr::ftue::cone8;
        k.dur = k.start = frand(2, 5); k.rot = frand(0, 360); k.av = frand(-20, 20); k.g = frand(0.7f, 0.8f); k.a = 0;
    }
    void openUnlockCommon(const char* banner) {
        unl.on = true; sfx::play("UNLOCK_SCREEN");
        for (int i = 0; i < 30; i++) { unl.cones.push_back({}); newCone(unl.cones.back()); }
        bannerAppear(banner, false);                            // dynamicBanner.appearInstantly
        dyn.timer = 0; dyn.a = 1; dyn.scale = 1.2f; dyn.y = dyn.targetY = 27;
    }
    void openUnlockBundle(PlayerClass cls, int level) {         // NeowUnlockScreen.open
        unl = UnlockView(); unl.items = unlockBundle(cls, level);
        if (!unl.items) return;
        unl.maker = std::make_unique<Combat>();
        for (int i = 0; i < kUnlockBundleSize; i++) {
            if (unl.items[i].relic) { if (const RelicDef* d = findRelicDef(unl.items[i].id)) unl.relics.push_back(d); seen::mark('R', unl.items[i].id); }
            else if (const CardDef* d = findCardDef(unl.items[i].id)) { unl.cards.push_back(unl.maker->makeCard(d)); seen::mark('C', d->id); }
        }
        seen::flush();
        openUnlockCommon(spr::kUnlockText[unl.relics.empty() ? 0 : 1]);   // "Cards Unlocked!" / "Relics Unlocked!"
    }
    void openUnlockCharacter(PlayerClass cls) {                 // UnlockCharacterScreen.open
        unl = UnlockView(); unl.cls = (int)cls;
        if ((unl.asset = gfx::spineAsset(characterDef(cls).skeleton))) {
            unl.sk = std::make_shared<spine::Skeleton>(unl.asset->data); unl.sk->setToSetupPose();
            unl.sd = std::make_shared<spine::AnimationStateData>(unl.asset->data);
            unl.st = std::make_shared<spine::AnimationState>(*unl.sd);
            unl.st->setAnimation("Idle", true); unl.st->timeScale = cls == PlayerClass::Watcher ? 0.7f : 0.6f;
        }
        openUnlockCommon(spr::kUnlockText[2]);                  // "New Character"
    }
    void unlockTick() {
        const float dt = 1.0f / 60;
        unl.t += dt;
        for (auto& k : unl.cones) {
            k.rot += k.av * dt; k.dur -= dt;
            if (k.dur < 0) newCone(k);
            else if (k.start - k.dur < 1) k.a = (k.start - k.dur) / 3;
            else if (k.dur < 1) k.a = 0.33f * ease::fade(k.dur);
        }
        unl.shineT -= dt;
        if (unl.shineT < 0) {                                   // two RoomShineEffects and a RoomShineEffect2
            unl.shineT = 0.2f;
            for (int i = 0; i < 3; i++) {
                UnlockShine s{}; s.two = i == 2;
                s.dur = s.start = s.two ? frand(1, 3) : frand(2, 3);
                s.x = frand(10, 390); s.y = frand(24, 460);     // the two screens' 400 x 480
                s.vy = frand(10, 50) * kGame; s.alpha = s.a = s.two ? frand(0.7f, 1) : frand(0.5f, 1); s.b = frand(0.6f, 0.9f);
                s.scale = s.two ? 0.01f : frand(0.5f, 1.5f); s.target = frand(1, 1.5f); s.rot = s.two ? frand(-3, 3) : 0;
                unl.shines.push_back(s);
            }
        }
        for (size_t i = 0; i < unl.shines.size();) {
            UnlockShine& s = unl.shines[i];
            s.y -= s.vy * dt;
            if (s.two) { const float b = 0.01f + (s.target - 0.01f) * ease::gdxBounceOut(std::min(1.0f, (s.start - s.dur) * 2)); s.scale = b * b; }
            s.dur -= dt;
            if (s.dur < s.start / 2) s.a = s.alpha * ease::exp5In(std::max(0.0f, s.dur / (s.start / 2)));
            if (s.dur < 0) unl.shines.erase(unl.shines.begin() + i); else i++;
        }
        if (unl.st) unl.st->update(dt);
    }
    void drawUnlockBack(bool top) {
        const float z = 0.90f, ox = top ? 0 : -40, oy = top ? 0 : -240;
        C2D_DrawRectSolid(-8, 0, z, 416, 240, unl.cls >= 0 ? C(26, 51, 64) : C(13, 38, 46));   // (0.1, 0.2, 0.25) / (0.05, 0.15, 0.18)
        additive(true);
        imageFilter(img(g_ftue, spr::ftue::death1), true, true);     // the rays are stretched: smoothed
        for (auto& k : unl.cones) {                             // from the centre outwards, turning about it; at 1.7 (1.1 in the original), to reach past the touch screen's corners
            if (k.a <= 0.004f) continue;
            C2D_Image im = img(g_ftue, k.img); const float w = im.subtex->width * 1.7f, h = im.subtex->height * 1.7f;
            C2D_DrawParams p = {{200 + ox, 120 + oy, w, h}, {0, h / 2}, z + 0.001f, -k.rot * 3.14159265f / 180};
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, (u8)(255 * k.g), 51, (u8)(255 * k.a)), 1);
            C2D_DrawImage(im, &p, &t);
        }
        imageFilter(img(g_ftue, spr::ftue::death1), false, true);
        for (auto& s : unl.shines) {
            const float x = s.x + ox, y = s.y + oy;
            if (y < -20 || y > 260) continue;
            C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, (u8)(255 * s.b), (u8)(255 * std::min(1.0f, s.a))), 1);
            if (s.two) C2D_DrawImageAtRotated(img(g_ghost, spr::ghost::shine2), x, y, z + 0.002f, -s.rot * 3.14159265f / 180, &t, s.scale * frand(0.9f, 1.1f), s.scale * frand(0.7f, 1.3f));
            else C2D_DrawImageAtRotated(img(g_orbs, spr::orbs::shine1), x, y, z + 0.002f, 0, &t, 0.5f * s.scale * frand(0.75f, 1.25f), 0.5f * s.scale * frand(0.75f, 1.25f));
        }
        additive(false);
    }
    void unlockDrawTop() {
        stereo::Plane sp = stereo::over(0.9f);
        drawUnlockBack(true);
        // the items grow from nothing (AbstractCard / AbstractRelic's drawScale: cardScaleLerpSnap, scaleLerpSnap)
        const float g = 1 - 0.99f * std::pow(1 - 7.5f / 60, unl.t * 60);
        for (size_t i = 0; i < unl.cards.size(); i++) {
            const float w = kUnlCardW * g;
            CardGrow grow(kUnlCardW, kUnlCardW); drawCardFace(unl.cards[i], kUnlX[i] - w / 2, 143 - w * 101 / 144, 0.92f + i * 0.004f, w);
        }
        for (size_t i = 0; i < unl.relics.size(); i++) {
            const RelicDef* d = unl.relics[i]; const float x = kUnlX[i], y = 80;
            C2D_ImageTint o; C2D_PlainImageTint(&o, C(0, 0, 0, 84), 1);
            C2D_DrawImageAtRotated(relicImgL(d), x, y + 1, 0.92f, 0, &o, 1.06f * g, 1.06f * g);
            C2D_DrawImageAtRotated(relicImgL(d), x, y, 0.921f, 0, nullptr, g, g);
            const spr::RelicText* rt = relicText(d); if (!rt) continue;
            const ui::Font nf = textWidth(F_BOLD, rt->name) <= 122 ? F_BOLD : F_SMALL;
            setOutlineColor(C(66, 66, 66)); drawTextInkCentred(nf, rt->name, x, 122, 0.922f, withAlpha(kGold, g)); setOutlineColor(0);
            std::vector<TextLine> tl; ui::Font f; float lh;
            fitRich(tl, f, lh, relicDescription(d, rt->desc, rt->descCount, ".").c_str(), 120, 236 - 134);
            drawRuns(tl, f, x, 134, lh, 0.922f, g, 1, true);
        }
        if (unl.sk) {
            unl.st->apply(*unl.sk); unl.sk->finish();
            gfx::spineDepth(0.92f); gfx::spineDraw(*unl.sk, *unl.asset, 200, 212, kSpineScale * 1.6f); gfx::spineDepth(0.5f);
        }
        drawBannerDyn(0.95f);
    }
    static bool onUnlockBtn(int px, int py) { return std::fabs(px - 160) < 56 && std::fabs(py - kUnlBtnY) < 20; }
    void unlockDrawBottom() {
        drawUnlockBack(false);
        const float z = 0.93f;
        // the note line on unlockBlur (black at 0.5); a new character: the name in its place
        const char* s = unl.cls >= 0 ? spr::kCharName[unl.cls] : spr::kUnlockText[unl.relics.empty() ? 3 : 4];
        C2D_ImageTint bt; C2D_PlainImageTint(&bt, C(0, 0, 0, 128), 1);
        imageFilter(img(g_ftue, spr::ftue::unlockBlur), true, true);
        C2D_DrawImageAtRotated(img(g_ftue, spr::ftue::unlockBlur), 160, 120, z, 0, &bt, 1.25f, 0.9f);
        imageFilter(img(g_ftue, spr::ftue::unlockBlur), false, true);
        ui::setShadow(1, 0.25f);
        drawTextInkCentred(unl.cls >= 0 ? F_BIG : F_BODY, s, 160, 120, z + 0.001f, unl.cls >= 0 ? kGold : kCream);
        ui::setShadow(0, 0);
        const float k = (unl.t < 0.4f ? 0.6f + 0.4f * ease::swingOut(unl.t / 0.4f) : 1) * (unl.press ? 0.95f : 1);   // elasticIn in the original
        C2D_Image b = img(g_sheet, spr::rw_skip);
        C2D_DrawImageAtRotated(b, 160, kUnlBtnY, z + 0.002f, 0, nullptr, k, k);
        if (unl.press || buttonsMode) {
            additive(true); C2D_ImageTint h; C2D_PlainImageTint(&h, C(255, 255, 255, 64), 0);
            C2D_DrawImageAtRotated(b, 160, kUnlBtnY, z + 0.003f, 0, &h, k, k); additive(false);
        }
        setOutlineColor(C(66, 81, 77)); ui::setShadow(1, 0.25f);
        drawTextInkCentred(F_BOLD, spr::kUnlockConfirmText[0], 160, kUnlBtnY, z + 0.004f, kCream);
        setOutlineColor(0); ui::setShadow(0, 0);
    }
    void closeUnlock() {
        const bool character = unl.cls >= 0;
        sfx::stop("UNLOCK_SCREEN"); sfx::play("UI_CLICK_1");
        unl = UnlockView();
        evictCardArt([&](const CardDef* d) { return inRunDeck(d); });
        if (character) { leaveDeath(); return; }                // on to the menu (a victory: the credits)
        death.bundle = -1;
        bannerAppear(spr::kDeathText[death.victory ? 1 : 30], false);   // DeathScreen.reopen
        dyn.timer = 0; dyn.a = 1; dyn.scale = 1.2f; dyn.y = dyn.targetY; death.statsT = 0.5f;
        death.btn = deathLabel(); death.btnA = 0; death.btnTint = 0.7f; death.btnShow = true;
    }
    void unlockInput(u32 down, u32 up, u32 held) {
        touchPosition tp; hidTouchRead(&tp);
        if (down & KEY_TOUCH) { buttonsMode = false; unl.press = onUnlockBtn(tp.px, tp.py); }
        if (held & KEY_TOUCH) { lastTouch = tp; if (unl.press && !onUnlockBtn(tp.px, tp.py)) unl.press = false; }
        const bool ready = unl.t > 0.4f;
        if (up & KEY_TOUCH) { const bool hit = unl.press; unl.press = false; if (hit && ready) { closeUnlock(); return; } }
        if ((down & KEY_A) && ready) closeUnlock();
    }

    // ---- GameOverScreen's unlock progress on the death screen
    // At the screen's creation, as calculateUnlockProgress and addScore: the profile keeps the result at once.
    void awardUnlocks(bool victory) {
        DeathView& d = death;
        UnlockProgress p = unlocks::progress(run.cls);
        d.bar.begin(p, d.sb.score); d.bundle = d.bar.bundle; d.barA = 0; d.newT = 0;
        addUnlockScore(p, d.sb.score); unlocks::store(run.cls, p);
        bool lk[kClassCount]; for (int i = 0; i < kClassCount; i++) lk[i] = unlocks::charLocked((PlayerClass)i, true);
        // RUBY / EMERALD / SAPPHIRE: a Standard run won with one of the first three (this one counts: runOver grants it)
        const bool won = ach::has("RUBY") || ach::has("EMERALD") || ach::has("SAPPHIRE") || (victory && run.standard() && run.cls != PlayerClass::Watcher);
        d.newChar = victory && run.daily ? -1 : nextCharacterUnlock(lk, run.cls, won, false);   // a Daily won goes to the menu before it asks
        if (d.newChar >= 0) unlocks::unlockChar((PlayerClass)d.newChar);
        unlocks::apply();
    }
    const char* deathLabel() const {                            // TEXT[40] "Unlock" while one waits, [37] "Main Menu" / [39] "Proceed"
        return spr::kDeathText[death.bundle >= 0 || death.newChar >= 0 ? 40 : death.victory ? 39 : 37];
    }
    void unlockBarTick() {
        DeathView& d = death; const float dt = 1.0f / 60;
        if (d.newT > 0) d.newT = std::max(0.0f, d.newT - dt);
        if (d.bar.maxLevel || d.sb.rows.empty() || d.sb.rows.back().hidden) return;   // after every line
        d.barA = std::fabs(1 - d.barA) < 0.01f ? 1 : ease::follow(d.barA, 1, dt * 3);
        const int ev = d.bar.tick(dt);
        if (ev & UnlockBar::StopWhir) sfx::stop("UNLOCK_WHIR");
        if (ev & UnlockBar::PlayWhir) sfx::play("UNLOCK_WHIR");
        if (ev & UnlockBar::LevelUp) { sfx::play("UNLOCK_PING"); d.newT = 3; }   // UnlockTextEffect
    }
    void drawUnlockBar(float z) {
        const DeathView& d = death;
        if (d.bar.maxLevel) return;
        const float a = d.barA, x = 40, w = 240, y = 166;       // 576..1344 of 1920, under the score
        C2D_DrawRectSolid(x, y, z, w, 5, C(255, 255, 255, (u8)(77 * a)));
        C2D_DrawRectSolid(x, y, z + 0.0005f, w * d.bar.percent, 5, C(255, 204, 77, (u8)(230 * a)));
        C2D_DrawRectSolid(x, y + 4, z + 0.001f, w * d.bar.percent, 1, C(0, 0, 0, (u8)(64 * a)));
        const std::string l = "[" + std::to_string((int)d.bar.progress) + "/" + std::to_string(d.bar.cost) + "]";
        const int left = kUnlockLevels - d.bar.level;
        const std::string r = spr::kDeathText[left == 1 ? 42 : 41] + std::to_string(left);
        ui::setShadow(1, 0.25f);
        drawText(F_SMALL, l.c_str(), x, y + 7, z, withAlpha(kCream, a * 0.9f), 0);
        drawText(F_SMALL, r.c_str(), x + w, y + 7, z, withAlpha(kCream, a * 0.9f), 2);
        ui::setShadow(0, 0);
        if (d.newT > 0) {                                       // UnlockTextEffect: 3 s, rising past the bar's right end
            const float v = d.newT > 2.5f ? (d.newT - 2.5f) * 2 : 0;
            const float na = d.newT > 2.5f ? 1 - ease::pow2In(v) : d.newT < 0.5f ? ease::pow2In(d.newT * 2) : 1;
            const float u = d.newT > 2.5f ? ease::elasticIn(v) : 0;
            setOutlineColor(C(40, 50, 60)); ui::setShadow(1, 0.25f);
            drawTextInkCentred(F_BOLD, spr::kNewUnlockText[0], 236, ease::lerp(152, 196, u), z + 0.03f, C(135, 206, 235, (u8)(255 * na)));
            setOutlineColor(0); ui::setShadow(0, 0);
        }
    }
