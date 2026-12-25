    // ---- The tutorial: TipTracker's keys, DungeonTransitionScreen's SKIP_FTUE question, MultiPageFtue on the first
    // fight and the FtueTips (included inside Screen).
    //
    // While one is up the game holds still, as AbstractDungeon.update does under the FTUE screen: no actions, no input
    // to the room; the scene keeps breathing (the dust, the torches, the creatures' idle loops) and a room fade goes on.
    //
    // Two screens, one rule: what to read goes on the top screen, what to tap on the touch screen.
    //   FtueTip         top: the dimmed scene and the game's red brush panel (ftue.png at 0.55, where its two fonts land
    //                   on F_BOLD and F_BODY), "Tip: " + the header in gold, the body in cream. Touch: dimmed, the thing
    //                   the tip is about left lit (the game draws it again over its black screen; here the dark has a
    //                   soft-edged hole there), and the blue Got It brush to tap.
    //   MultiPageFtue   top: the page's picture on the #1c262a screen, sliding to the next (0.3 s). Touch: "Tutorial",
    //                   the page's text, "(Page n of 3)", and Next / I'm Ready! on the same brush.
    //   SKIP_FTUE       touch: ConfirmPopup ("Tutorials", the question, Yes / No) over the first room.
    enum FtKind { FT_NONE, FT_SKIP, FT_MULTI, FT_TIP };
    enum FtSubject { FS_NONE, FS_ENERGY, FS_SHUFFLE, FS_RELIC, FS_POTION, FS_CARD };
    struct Ftue {
        int kind = FT_NONE, subject = FS_NONE, idx = -1;
        std::string header, body;
        float a = 0, t = 0;                    // fade in; time up
        int page = 0; float pageX = 0, pageT = 1, textA = 1;   // MultiPageFtue: the strip's offset (pages), the text's fade
        int press = -1, lastX = 0, lastY = 0;  // a touch press (0 the button / No, 1 Yes), acting on release
        bool yesSel = true;
    } ft, ftOut;                               // ftOut: the one just closed, fading away over the game (0.18 s)
    int ftEnergyUse = 0, ftRelics = 0;         // TipTracker.energyUseCounter / relicCounter (this run: refresh)
    bool ftBellTip = true;                     // ProceedButton.callingBellCheck
    bool ftueUp() const { return ft.kind != FT_NONE; }
    bool ftueShown() const { return ftueUp() || ftOut.kind != FT_NONE; }   // the one fading away as well

    // TipTracker.tips / neverShowAgain, in the profile's prefs. `make ftuedemo=N` keeps them in memory (all unseen).
#if defined(STS3DS_DEV) && defined(STS3DS_FTUEDEMO)
    std::set<std::string> ftSeen;
    bool tipSeen(const char* k) { return ftSeen.count(k) != 0; }
    void neverShowAgain(const char* k) { ftSeen.insert(k); }
#else
    bool tipSeen(const char* k) {
#if defined(STS3DS_DEVFILE)
        if (!dev::ftue) return true;           // the dev file's `ftue=1` turns the tutorial on
        return g_prefs.get(k) != 0;
#elif defined(STS3DS_NO_FTUE)
        (void)k; return true;                  // dev captures that boot into a room or a fight play on
#else
        return g_prefs.get(k) != 0;
#endif
    }
    void neverShowAgain(const char* k) { g_prefs.put(k, 1); }
#endif
    // TipTracker.disableAllFtues (the No of the skip question)
    void disableAllFtues() {
        for (const char* k : {"BLOCK TIP", "CARD_REWARD_TIP", "COMBAT_TIP", "ENERGY_USE_TIP", "INTENT_TIP", "M_POWER_TIP", "NO_FTUE",
                              "POTION_TIP", "POWER_TIP", "RELIC_TIP", "SHUFFLE_TIP"}) neverShowAgain(k);
    }

    void ftOpen(int kind) {
        ft.kind = kind; ft.a = 0; ft.t = 0; ft.press = -1;
        cancelDrag(); selected = -1; targeting = false;   // FtueTip.openScreen: player.releaseCard()
    }
    // DungeonTransitionScreen: the question, unless it was answered once
    void ftSkipQuestion() {
        if (tipSeen("NO_FTUE")) return;
        ftOpen(FT_SKIP); ft.yesSel = true;
    }
    // AbstractPlayer.preBattlePrep: the three pages, once
    void ftCombatTip() {
        if (tipSeen("COMBAT_TIP")) return;
        ftOpen(FT_MULTI); ft.page = 0; ft.pageX = 0; ft.pageT = 1; ft.textA = 1;
        neverShowAgain("COMBAT_TIP");
    }
    // new FtueTip(header, body, ..., type) + TipTracker.neverShowAgain(key)
    bool ftTip(const char* key, const char* header, const char* body, int subject, int idx = -1) {
        if (tipSeen(key) || ftueUp()) return false;
        ftShow(header, body, subject, idx);
        neverShowAgain(key);
        return true;
    }
    void ftShow(const char* header, const char* body, int subject, int idx = -1) {
        ftOpen(FT_TIP); ft.header = header; ft.body = body; ft.subject = subject; ft.idx = idx;
    }
    // AbstractPlayer.energyTip: the second time a card costs more than there is
    void energyTip(const Card* k) {
        if (k->cost > c->energy && !tipSeen("ENERGY_USE_TIP") && ++ftEnergyUse >= 2)
            ftTip("ENERGY_USE_TIP", spr::kTutPlayerTipsLabel[1], spr::kTutPlayerTipsText[1], FS_ENERGY);
    }
    // AbstractRelic.relicTip: the first relic obtained (the starting one isn't)
    // AbstractRelic.obtain's relicTip. The tip lights the new relic's slot on the bar, so it waits until a relic
    // flying there from a room (an event's, a chest's) has landed; the original's relic is on the bar from obtain.
    int ftRelicSlot = -1;
    void relicTip() {
        if (ftRelics < 20 && ++ftRelics >= 1 && !tipSeen("RELIC_TIP")) ftRelicSlot = (int)run.relics.size() - 1;
    }
    void ftRelicTipWhenLanded() {
        if (ftRelicSlot < 0 || ftueUp() || fadeA > 0 || wipe.on) return;
        if (std::find(flyingSlots.begin(), flyingSlots.end(), ftRelicSlot) != flyingSlots.end()) return;
        int slot = ftRelicSlot; ftRelicSlot = -1;
        if (slot < (int)run.relics.size()) ftTip("RELIC_TIP", spr::kTutRelicTipLabel[0], spr::kTutRelicTipText[0], FS_RELIC, slot);
    }

    void ftClose() {
        if (ft.kind == FT_MULTI) sfx::play("DECK_CLOSE");
        else if (ft.kind == FT_TIP) sfx::play("DECK_OPEN");
        ftOut = ft; ftOut.a = 1; ftOut.press = -1;
        ft.kind = FT_NONE; ft.press = -1;
    }
    // ---- input
    static bool ftOnButton(int x, int y) { return std::fabs(x - 160.0f) < 84 && std::fabs(y - kFtBtnY) < 22; }
    static bool ftOnYes(int x, int y) { return std::fabs(x - 116.0f) < 40 && std::fabs(y - 176.0f) < 18; }
    static bool ftOnNo(int x, int y) { return std::fabs(x - 204.0f) < 40 && std::fabs(y - 176.0f) < 18; }
    void ftNext() {                             // MultiPageFtue: the proceed button
        if (ft.page >= 2) { ftClose(); return; }
        sfx::play("DECK_CLOSE");
        ft.page++; ft.pageT = 0; ft.textA = 0;
    }
    void ftAnswer(bool yes) {                   // ConfirmPopup SKIP_FTUE: Yes keeps the tips, No turns them all off
        sfx::play("UI_CLICK_1");
        if (yes) neverShowAgain("NO_FTUE"); else disableAllFtues();
        ftOut = ft; ftOut.a = 1; ftOut.press = -1; ft.kind = FT_NONE;
    }
    void ftueInput(u32 down, u32 up, u32 held) {
        if (down & KEY_TOUCH) buttonsMode = false;
        else if (down & (KEY_A | KEY_B | KEY_DLEFT | KEY_DRIGHT | KEY_DUP | KEY_DDOWN)) buttonsMode = true;
        if (ft.t < 0.25f) return;                // a press meant for what was there before doesn't land on it
        touchPosition tp; hidTouchRead(&tp);
        if (held & KEY_TOUCH) { ft.lastX = tp.px; ft.lastY = tp.py; }
        if (ft.kind == FT_SKIP) {
            if (down & KEY_TOUCH) ft.press = ftOnYes(tp.px, tp.py) ? 1 : ftOnNo(tp.px, tp.py) ? 0 : -1;
            if ((up & KEY_TOUCH) && ft.press >= 0) {
                int p = ft.press; ft.press = -1;
                if (p == 1 && ftOnYes(ft.lastX, ft.lastY)) ftAnswer(true);
                else if (p == 0 && ftOnNo(ft.lastX, ft.lastY)) ftAnswer(false);
                return;
            }
            if (down & (KEY_DLEFT | KEY_DRIGHT)) { ft.yesSel = !ft.yesSel; sfx::play("UI_HOVER"); }
            if (down & KEY_A) ftAnswer(ft.yesSel);
            else if (down & KEY_B) ftAnswer(false);   // the cancel key: noButtonEffect
            return;
        }
        if (down & KEY_TOUCH) ft.press = ftOnButton(tp.px, tp.py) ? 0 : -1;
        bool hit = false;
        if ((up & KEY_TOUCH) && ft.press == 0) { ft.press = -1; hit = ftOnButton(ft.lastX, ft.lastY); }
        if (down & KEY_A) hit = true;            // CInputActionSet.proceed
        if (!hit) return;
        if (ft.kind == FT_MULTI) ftNext(); else ftClose();
    }
    // ---- the frame while one is up: the scene only
    void ftueTick() {
        const float dt = 1.0f / 60;
        ft.t += dt;
        ft.a = std::min(1.0f, ft.a + dt * 4);
        if (ft.kind == FT_MULTI) {
            if (ft.pageT < 1) ft.pageT = std::min(1.0f, ft.pageT + dt / 0.3f);
            ft.pageX = ft.page - 1 + ease::fade(ft.pageT) * (ft.page > 0 ? 1 : 0);
            if (ft.page == 0) ft.pageX = 0;
            ft.textA = ease::fade(ft.pageT);
        }
        updateScene();
        if (run.active) run.playtime += dt;      // the run's clock doesn't stop for a tip
        tickEffects();                            // the effects and animations go on under it
        tickTransition(false);                    // and so do the wipe and the room's fade-in
#if defined(STS3DS_DEV) && defined(STS3DS_FTUEDEMO)
        ftDemo();
#endif
    }
#if defined(STS3DS_DEV) && defined(STS3DS_FTUEDEMO)
    // dev: `make ftuedemo=N`: 1 the skip question, answered Yes (pad) at 4 s; 2 the three pages of the first fight,
    // turning at 3 and 5 s, closed at 7 s; 3 the same, then each FtueTip for 3 s (energy, shuffle, relic, potion,
    // rewards, power)
    float ftDemoT = 0; int ftDemoStep = 0;
    void ftDemo() {
        ftDemoT += 1.0f / 60;
        if (ft.kind == FT_SKIP && ftDemoT > 4) { buttonsMode = true; ftAnswer(true); ftDemoT = 0; }
        if (ft.kind == FT_MULTI) {
            if (ftDemoT > 3 && ft.page == 0) ftNext(); else if (ftDemoT > 5 && ft.page == 1) ftNext(); else if (ftDemoT > 7 && ft.page == 2) { ftNext(); ftDemoT = 0; }
        }
        if (ft.kind == FT_TIP && ftDemoT > 3) { ftClose(); ftDemoT = 0; }
    }
    void ftDemoTips() {                          // called from tick(): the next tip once the last one is gone
        if (STS3DS_FTUEDEMO < 3 || ftueUp() || !battleStarted) return;
        ftDemoT += 1.0f / 60;
        if (ftDemoT < 1) return;
        ftDemoT = 0;
        switch (ftDemoStep++) {
        case 0: { Card* k = c->hand.empty() ? nullptr : c->hand[0]; if (k) { c->energy = 0; ftEnergyUse = 1; int keep = k->cost; k->cost = 9; energyTip(k); k->cost = keep; c->energy = 3; } break; }
        case 1: ftTip("SHUFFLE_TIP", spr::kTutShuffleTipLabel[0], spr::kTutShuffleTipText[0], FS_SHUFFLE); break;
        case 2: obtainRelic(findRelicDef("Anchor")); relicTip(); break;
        case 3: potions[1] = findPotion("Fire Potion"); ftTip("POTION_TIP", spr::kTutPotionTipLabel[0], spr::kTutPotionTipText[0], FS_POTION, 1); break;
        case 4: ftTip("CARD_REWARD_TIP", spr::kTutRewardsTipLabel[0], spr::kTutRewardsTipText[1], FS_NONE); break;
        default: break;
        }
    }
#endif

    // ---- drawing
    static constexpr float kFtBtnY = 210, kFtPanelY = 124, kFtK = 0.55f;
    struct FtHole { float x0, y0, x1, y1; };
    // The black screen with soft-edged holes where the tip's subject is (the game renders it again over the black)
    static void ftDim(const std::vector<FtHole>& holes, float a, float z, float w = 400, u32 rgb = 0) {
        if (a <= 0.004f) return;
        const u32 dark = (rgb & 0x00FFFFFF) | ((u32)(255 * std::min(1.0f, a)) << 24), clear = rgb & 0x00FFFFFF;
        std::vector<float> ys{0, 240};
        for (auto& h : holes) { ys.push_back(std::max(0.0f, h.y0)); ys.push_back(std::min(240.0f, h.y1)); }
        std::sort(ys.begin(), ys.end()); ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
        for (size_t i = 0; i + 1 < ys.size(); i++) {
            float ya = ys[i], yb = ys[i + 1]; if (yb <= ya) continue;
            std::vector<std::pair<float, float>> xs;
            for (auto& h : holes) if (h.y0 <= ya && h.y1 >= yb) xs.push_back({h.x0, h.x1});
            std::sort(xs.begin(), xs.end());
            float x = -8;                                             // past the sides, for the 3D shift
            for (auto& r : xs) { if (r.first > x) C2D_DrawRectSolid(x, ya, z, r.first - x, yb - ya, dark); x = std::max(x, r.second); }
            if (x < w + 8) C2D_DrawRectSolid(x, ya, z, w + 8 - x, yb - ya, dark);
        }
        const float f = 10;                       // the hole's edge: the dark thinning out over 10 px
        for (auto& h : holes) {
            float hw = h.x1 - h.x0, hh = h.y1 - h.y0;
            C2D_DrawRectangle(h.x0, h.y0, z, hw, f, dark, dark, clear, clear);
            C2D_DrawRectangle(h.x0, h.y1 - f, z, hw, f, clear, clear, dark, dark);
            C2D_DrawRectangle(h.x0, h.y0, z, f, hh, dark, clear, dark, clear);
            C2D_DrawRectangle(h.x1 - f, h.y0, z, f, hh, clear, dark, clear, dark);
        }
    }
    static void ftShadowed(ui::Font f, const char* s, float x, float y, float z, u32 col, int align = 0) {
        drawText(f, s, x + 1, y + 1, z, C(0, 0, 0, (u8)(64 * (col >> 24) / 255)), align, false);
        drawText(f, s, x, y, z + 0.0005f, col, align, false);
    }
    // where the subject is: on the top screen (the relic in the row) or the touch screen
    std::vector<FtHole> ftHoles(const Ftue& ft, bool top) const {
        std::vector<FtHole> v;
        auto box = [&](float cx, float cy, float hw, float hh) { v.push_back({cx - hw, cy - hh, cx + hw, cy + hh}); };
        switch (ft.subject) {
        case FS_RELIC: if (top && ft.idx >= 0) box(kRowX + ft.idx * rowStep(), kRowY, 18, 18); break;
        case FS_ENERGY: if (!top) box(kOrbX, kOrbY, 38, 38); break;
        case FS_SHUFFLE: if (!top) { box(kDrawCX, kDrawCY, 26, 26); box(kDiscCX, kDiscCY, 26, 26); } break;
        case FS_POTION: if (!top && ft.idx >= 0) box(iconX(ft.idx) + 10, kIconY + 11, 18, 16); break;
        case FS_CARD: if (!top && ft.idx >= 0 && ft.idx < (int)cr.size()) box(cr[ft.idx].x, cr[ft.idx].y, 46 * cr[ft.idx].s / 0.75f, 62 * cr[ft.idx].s / 0.75f); break;
        default: break;
        }
        return v;
    }
    // the blue brush with its label (gold, the game's GOLD_COLOR), the A key beside it for a pad
    void ftButton(const Ftue& ft, const char* label, float a, float z) {
        const bool down = ft.press == 0 && ftOnButton(ft.lastX, ft.lastY);
        // it rises into place a beat after the panel (0.1 s late, 14 px, out-cubic)
        const float e = 1 - std::pow(1 - std::max(0.0f, std::min(1.0f, (ft.t - 0.1f) / 0.25f)), 3.0f), by = kFtBtnY + std::floor((1 - e) * 14);
        a *= e;
        C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * a)), 0);
        const float k = down ? 0.96f : 1;
        drawCentred(img(g_ftue, spr::ftue::gotit), 160, by, z, 0, &t, k, k);
        if (!down && ft.t > 0.25f) {               // the game's glow: alpha 0.7 + (cos + 1.25) / 5, here added on top
            float g = (std::cos(ft.t * 3.14159f) + 1.25f) / 5 * 0.35f;
            C2D_ImageTint h; C2D_PlainImageTint(&h, C(255, 255, 255, (u8)(255 * a * g)), 0);
            additive(true); drawCentred(img(g_ftue, spr::ftue::gotit), 160, by, z + 0.001f, 0, &h, k, k); additive(false);
        }
        float tw = textWidth(F_BIG, label), x = 168 - tw / 2;
        if (buttonsMode) {
            C2D_Image g = img(g_sheet, spr::btn_a); x += 10;
            C2D_ImageTint gt; C2D_AlphaImageTint(&gt, a);
            C2D_DrawImageAt(g, x - g.subtex->width - 5, std::floor(by - g.subtex->height / 2.0f), z + 0.002f, &gt, 1, 1);
        }
        ftShadowed(F_BIG, label, x, std::floor(by - inkMid(F_BIG, 'H') + 0.5f), z + 0.002f, withAlpha(kGold, a));
    }
    void ftueDraw(bool top) {
        if (!ftueShown()) return;
        // Over everything drawn so far, whatever depth it was at (the act's title and the ribbons lie nearer than a
        // tip): the depth goes back to a flat 0.9, the picture untouched.
        additive(false); C2D_Flush(); C3D_DepthTest(true, GPU_ALWAYS, GPU_WRITE_DEPTH);
        C2D_DrawRectSolid(-8, 0, 0.9f, 416, 240, C(0, 0, 0)); cutClear();
        if (ftOut.kind != FT_NONE) {                       // the closed one goes: fading, the panel sinking a little
            ftDraw(ftOut, top, ftOut.a * ftOut.a, true);
            if (!top && (ftOut.a -= 1.0f / 60 / 0.18f) <= 0) ftOut.kind = FT_NONE;
        }
        if (ftueUp()) ftDraw(ft, top, ease::fade(ft.a), false);
    }
    // One state at alpha a. In: everything fades with the dim; the tip panel rises 10 px (out-cubic) with a slight
    // grow, the brush follows a beat later; the popup grows from 0.92. Out: the same backwards, faster.
    void ftDraw(const Ftue& ft, bool top, float a, bool leaving) {
        const float z = leaving ? 0.974f : 0.975f;
        const float e = 1 - (1 - a) * (1 - a) * (1 - a);   // out-cubic on the fade
        if (ft.kind == FT_SKIP) {
            if (top) { ftDim({}, 0.5f * a, z); return; }
            ftDim({}, 0.75f * a, z, 320);          // ConfirmPopup: the darkening, OPTION_CONFIRM, its title and text
            C2D_ImageTint pt; C2D_PlainImageTint(&pt, C(255, 255, 255, (u8)(255 * a)), 0);
            const float pk = 0.92f + 0.08f * e;
            drawCentred(img(g_ftue, spr::ftue::popup), 160, 120, z + 0.001f, 0, &pt, pk, pk);
            if (e < 0.999f) return;                         // the text and buttons once it has landed
            ftShadowed(F_REG, spr::kDungeonTransitionText[0], 160, std::floor(58 - inkMid(F_REG, 'H') + 0.5f), z + 0.002f, withAlpha(kGold, a), 1);
            ui::drawWrapped(F_BODY, spr::kDungeonTransitionText[1], 92 + 1, 77, 136, z + 0.002f, C(0, 0, 0, (u8)(64 * a)), 1, false);
            ui::drawWrapped(F_BODY, spr::kDungeonTransitionText[1], 92, 76, 136, z + 0.0025f, withAlpha(kCream, a), 1, false);
            for (int k = 0; k < 2; k++) {
                const bool yes = k == 0, on = yes == ft.yesSel && buttonsMode, pressed = ft.press == (yes ? 1 : 0);
                const float bx = yes ? 116 : 204, sc = pressed ? 0.95f : on ? 1.05f : 1;
                C2D_Image b = img(g_ftue, yes ? spr::ftue::yes : spr::ftue::no);
                drawCentred(b, bx, 176, z + 0.002f, 0, &pt, sc, sc);
                if (on) { additive(true); C2D_ImageTint h; C2D_PlainImageTint(&h, C(255, 255, 255, (u8)(64 * a)), 0);
                          drawCentred(b, bx, 176, z + 0.0021f, 0, &h, sc, sc); additive(false); }
                ftShadowed(F_BODY, spr::kConfirmPopupText[yes ? 2 : 3], bx, std::floor(175 - inkMid(F_BODY, 'H') + 0.5f), z + 0.003f, withAlpha(kCream, a), 1);
            }
            return;
        }
        if (ft.kind == FT_MULTI) {
            const u32 scr = C(0x1c, 0x26, 0x2a);   // MultiPageFtue.screen, to 0.8
            if (top) {
                ftDim({}, 0.8f * a, z, 400, scr);
                C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * a)), 0);
                for (int i = 0; i < 3; i++) {
                    float cx = 200 + (i - ft.pageX) * 400;
                    if (cx < -200 || cx > 600) continue;
                    drawCentred(img(g_ftue, spr::ftue::t1 + i), std::floor(cx), 126, z + 0.001f, 0, &t, 1, 1);
                }
                return;
            }
            ftDim({}, 0.8f * a, z, 320, scr);
            ftShadowed(F_LABEL, spr::kTutMainTutLabel[2], 160, std::floor(20 - inkMid(F_LABEL, 'H') + 0.5f), z + 0.002f, withAlpha(kGold, a), 1);
            // the page's text, left-aligned in a column; the big face when it fits
            const char* body = spr::kTutMainTutText[ft.page];
            ui::Font f = F_REG; auto tl = layoutRich(body, f, 272, kTipText);
            float lh = ui::lineHeight(f);
            if (tl.size() * lh > 140) { f = F_BODY; tl = layoutRich(body, f, 272, kTipText); lh = ui::lineHeight(f); }
            float y = std::floor(108 - tl.size() * lh / 2), tx = 24 + std::floor((1 - ft.textA) * 24);   // in from the right with the picture
            drawRuns(tl, f, tx, y, lh, z + 0.002f, a * ft.textA, 0, true);
            char pg[32]; std::snprintf(pg, sizeof pg, "%s%d%s", spr::kTutMainTutLabel[3], ft.page + 1, spr::kTutMainTutLabel[4]);
            drawText(F_SMALL, pg, 160, std::floor(181 - inkMid(F_SMALL, 'H') + 0.5f), z + 0.002f, C(191, 191, 191, (u8)(255 * a)), 1, false);
            ftButton(ft, spr::kTutMainTutLabel[ft.page >= 2 ? 1 : 0], a, z + 0.003f);
            return;
        }
        // FtueTip
        ftDim(ftHoles(ft, top), 0.7f * a, z, top ? 400 : 320);
        if (!top) { ftButton(ft, spr::kTutFtueTipsLabel[1], a, z + 0.003f); return; }
        C2D_Image p = img(g_ftue, spr::ftue::panel);
        const float pk = 0.97f + 0.03f * e;               // grows to size about the panel's centre as it rises
        const float pw = p.subtex->width, ph = p.subtex->height, px = std::floor(200 - pw / 2), py = std::floor(kFtPanelY - ph / 2 + (1 - e) * (leaving ? -6 : 10));
        C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * a)), 0);
        C2D_DrawImageAt(p, std::floor(200 - pw * pk / 2), std::floor(py + ph * (1 - pk) / 2), z + 0.001f, &t, pk, pk);
        std::string head = std::string(spr::kTutFtueTipsLabel[0]) + ft.header;   // "Tip: " + header, topPanelInfoFont, GOLD
        drawText(F_BOLD, head.c_str(), px + 121 * kFtK, py + 62 * kFtK - 4, z + 0.002f, withAlpha(kGold, a), 0, false);
        auto tl = layoutRich(ft.body.c_str(), F_BODY, 450 * kFtK, kTipText);   // tipBodyFont, CREAM, 26 apart
        drawRuns(tl, F_BODY, px + 61 * kFtK, py + 122 * kFtK - 8, 26 * kFtK, z + 0.002f, a, 0, false);
    }
