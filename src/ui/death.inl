    // ---- DeathScreen (included inside Screen), and GameOverScreen's score list (the act's end uses it too).
    //
    // The moment the player dies (AbstractPlayer.damage, or an event's damage) the game stops: no more actions, no
    // input to the room. OverlayMenu's black screen rises to opaque at 2/s over both screens; over it, as
    // DeathScreen.render: DeathScreenFloatyEffect's dark smoke (up to 50; 80% behind, the rest additive in front), the
    // creatures still breathing with no bars or intents, the player as the corpse after 1 s (playDeathAnimation), the
    // death line fading in over the next 5 s, DynamicBanner with a random defeat word, and the top panel.
    // Two screens: the smoke drifts over one 400 x 480 field across both (the touch screen is its lower half, 40 px
    // in); the scene and the words on top; ReturnToMenuButton (Continue, then Main Menu) and the score list on the
    // touch screen. Continue opens the stats: a 0.6 black over the scene, the banner and button easing up and down
    // (pow3In, 0.5 s), then GameOverStat's lines one every 0.1 s (fading in, sliding from the left), a rule, the Score.
    // Tapping a line (or the D-pad) shows its tip. Under the lines GameOverScreen's unlock bar fills (unlock.inl); what the
    // run unlocked shows on its own screens before the main menu.
    static constexpr float kBtnY0 = 198, kBtnY1 = 212;         // ReturnToMenuButton: HEIGHT * 0.15, then 0.1
    struct ScoreRow { std::string label, value; const char* desc = nullptr; bool rule = false, hidden = true; float a = 0, off = -12; };
    struct ScoreBoard { std::vector<ScoreRow> rows; int score = 0; float anim = 0; int focus = -1, touch = -1; float tx = 160; };
    struct DeathFloaty { int img; float x, y, vx, vy, vx2, vy2, rot = 0, av, scale, dur, start, a = 0; u32 rgb; bool behind; };
    struct DeathView {
        bool on = false; float t = 0, black = 0;
        float animWait = 1, textT = 5; bool corpse = false;     // deathAnimWaitTimer, deathTextTimer
        const char* text = nullptr;                            // getDeathText
        std::vector<DeathFloaty> parts;
        const char* btn = nullptr; float btnA = 0, btnTint = 0.7f, btnY = kBtnY0; bool btnShow = false, btnPress = false;
        bool stats = false; float statsT = 0;
        bool ending = false;                                   // VictoryScreen: The Ending's, after its cutscene
        bool victory = false;                                  // isVictory: the Spire Heart's room (VictoryRoom)
        ScoreBoard sb;
        std::string ascLine; float ascT = 0;                   // AscensionLevelUpTextEffect / AscensionUnlockedTextEffect: 3 s
        UnlockBar bar; float barA = 0, newT = 0;               // progressBarAlpha; UnlockTextEffect's time left
        int bundle = -1, newChar = -1;                         // the level whose bundle waits to be shown, the character unlocked
    } death;
    float scoreBottom() const { return kBtnY1 - (death.bar.maxLevel ? 24 : 48); }
    bool deathUp() const { return death.on; }

    // GameOverScreen.calcScore + DeathScreen.createGameOverStats (death: the victory-only bonuses never show)
    static const spr::ScoreBonusText* bonusText(const char* key) {
        for (auto& b : spr::kScoreBonus) if (!std::strcmp(b.key, key)) return &b;
        return nullptr;
    }
    int runScore(bool victory = false) {                             // GameOverScreen.calcScore's total (StatsScreen.updateHighestScore)
        RunTally t = run.tally; t.floorNum = floorNum();
        if (c) { t.overkill |= c->overkill; t.combo |= c->combo; }
        const int maxHp = c ? c->player.maxHealth : run.maxHp;
        return calcScore(t, run.deck, (int)run.relics.size(), ownedRelic("Spirit Poop") != nullptr, maxHp - chr().maxHp, victory, (long)run.playtime, victory && inEnding(), run.asc).total;
    }
    void buildScore(ScoreBoard& sb, bool victory = false) {
        RunTally t = run.tally; t.floorNum = floorNum();
        if (c) { t.overkill |= c->overkill; t.combo |= c->combo; }   // the fight under way counts too
        const int maxHp = c ? c->player.maxHealth : run.maxHp;
        Score s = calcScore(t, run.deck, (int)run.relics.size(), ownedRelic("Spirit Poop") != nullptr, maxHp - chr().maxHp, victory, (long)run.playtime, victory && inEnding(), run.asc);   // startingMaxHP
        sb = ScoreBoard(); sb.score = s.total;
        auto add = [&](const char* key, int count, int value) {      // NAME (+ " (count)"), its DESCRIPTIONS[0] as the tip
            const spr::ScoreBonusText* b = bonusText(key);
            ScoreRow r; r.label = b ? b->name : key; if (count >= 0) r.label += " (" + std::to_string(count) + ")";
            r.desc = b ? b->desc : nullptr; r.value = std::to_string(value); sb.rows.push_back(r);
        };
        auto plain = [&](const char* label, int count, int value) {
            ScoreRow r; r.label = std::string(label) + " (" + std::to_string(count) + ")"; r.value = std::to_string(value); sb.rows.push_back(r);
        };
        plain(spr::kDeathText[2], t.floorNum, s.floorPoints);
        plain(spr::kDeathText[43], t.monstersSlain, s.monsterPoints);
        add("Exordium Elites Killed", t.elites1Slain, s.elite1Points);
        if (run.endless ? t.elites2Slain > 0 : run.act >= 2) add("City Elites Killed", t.elites2Slain, s.elite2Points);   // the dungeon is TheCity or later
        if (run.endless ? t.elites3Slain > 0 : run.act >= 3) add("Beyond Elites Killed", t.elites3Slain, s.elite3Points);
        add("Bosses Slain", t.bossCount, s.bossPoints);
        if (s.poopy) add("Poopy", -1, -1);
        if (s.speedster) add("Speedster", -1, 25);
        if (s.lightSpeed) add("Light Speed", -1, 50);
        if (s.highlander) add("Highlander", -1, 100);
        if (s.shiny) add("Shiny", -1, 50);
        if (s.iLikeGold) add("I Like Gold", t.goldGained, 75);
        else if (s.rainingMoney) add("Raining Money", t.goldGained, 50);
        else if (s.moneyMoney) add("Money Money", t.goldGained, 25);
        if (s.mysteryMachine) add("Mystery Machine", t.mysteryMachine, 25);
        if (s.fullSet > 0) add("Collector", s.fullSet, 25 * s.fullSet);
        if (s.pauper) add("Pauper", -1, 50);
        if (s.library) add("Librarian", -1, 25);
        if (s.encyclopedia) add("Encyclopedian", -1, 50);
        if (s.stuffed) add("Stuffed", -1, 50);
        else if (s.wellFed) add("Well Fed", -1, 25);
        if (s.curses) add("Curses", -1, 100);
        if (t.champion > 0) add("Champion", t.champion, 25 * t.champion);
        if (t.perfect >= 3) add("Beyond Perfect", -1, 200);
        else if (t.perfect > 0) add("Perfect", t.perfect, 50 * t.perfect);
        if (t.overkill) add("Overkill", -1, 25);
        if (t.combo) add("Combo", -1, 25);
        if (run.asc > 0) add("Ascension", run.asc, s.ascension);
        if (s.heartbreaker) add("Heartbreaker", -1, 250);
        { ScoreRow r; r.rule = true; sb.rows.push_back(r); }         // new GameOverStat(): the line
        { ScoreRow r; r.label = spr::kDeathText[6]; r.value = std::to_string(s.total); sb.rows.push_back(r); }
    }
    // updateStatsScreen: the next hidden line every 0.1 s; each fades in (slowColorLerpSnap) and slides in (uiLerpSnap)
    void tickScore(ScoreBoard& sb) {
        const float dt = 1.0f / 60;
        for (auto& r : sb.rows) if (!r.hidden) {
            r.a = std::fabs(1 - r.a) < 0.01f ? 1 : ease::follow(r.a, 1, dt * 3);
            r.off = std::fabs(r.off) < 0.5f ? 0 : ease::follow(r.off, 0, dt * 9);
        }
        if (sb.anim < 0) { for (auto& r : sb.rows) if (r.hidden) { r.hidden = false; sb.anim = 0.1f; break; } }
        else sb.anim -= dt;
    }
    // Where each line sits: one column of up to 8 lines over the rule and the Score; more go in two (F_SMALL)
    struct RowPos { float x, y, w; ui::Font f; };
    RowPos scoreRowPos(const ScoreBoard& sb, int i, float bottom) const {
        const int n = (int)sb.rows.size() - 2;                   // the lines over the rule
        const bool two = n > 8; const int per = two ? (n + 1) / 2 : n;
        const float step = std::min(two ? 15.0f : 17.0f, std::floor((bottom - 8) / (per + 1))), h = per * step + 8 + step;
        const float y0 = std::floor((bottom - h) / 2) + 2;
        if (i >= n) return {30, y0 + per * step + (i == n ? 2 : 8), 260, F_BOLD};   // the rule, then the Score
        if (!two) return {30, y0 + i * step, 260, F_BOLD};
        return {i < per ? 10.0f : 166.0f, y0 + (i % per) * step, 144, F_SMALL};
    }
    int scoreRowAt(const ScoreBoard& sb, int px, int py, float bottom) const {
        for (int i = 0; i < (int)sb.rows.size(); i++) {
            const ScoreRow& r = sb.rows[i];
            if (r.rule || r.hidden) continue;
            RowPos p = scoreRowPos(sb, i, bottom);
            if (px >= p.x - 4 && px < p.x + p.w + 4 && py >= p.y - 2 && py < p.y + 15) return i;
        }
        return -1;
    }
    void drawScore(const ScoreBoard& sb, float bottom, float z) {
        const int hot = sb.touch >= 0 ? sb.touch : sb.focus;
        for (int i = 0; i < (int)sb.rows.size(); i++) {
            const ScoreRow& r = sb.rows[i];
            if (r.hidden || r.a <= 0.01f) continue;
            RowPos p = scoreRowPos(sb, i, bottom);
            const u8 al = (u8)(255 * r.a);
            if (r.rule) {                                        // renderLine: a 4 px cream bar, a 1 px dark edge on it
                C2D_DrawRectSolid(p.x, p.y, z, p.w, 2, (kCream & 0x00FFFFFF) | ((u32)al << 24));
                C2D_DrawRectSolid(p.x, p.y, z + 0.001f, p.w, 1, C(0, 0, 0, (u8)(al / 4)));
                continue;
            }
            // topPanelInfoFont, cream; the hovered line in green (0, 0.9, 0)
            u32 col = i == hot && r.desc ? C(0, 230, 0, al) : (kCream & 0x00FFFFFF) | ((u32)al << 24);
            float lw = textWidth(p.f, r.label.c_str()), vw = textWidth(p.f, r.value.c_str()), room = p.w - vw - 6;
            ui::setShadow(1, 0.25f);
            if (lw <= room) drawText(p.f, r.label.c_str(), p.x + r.off, p.y, z, col, 0);
            else drawTextScaled(p.f, r.label.c_str(), p.x + r.off + room / 2, p.y + 1, z, col, room / lw);
            drawText(p.f, r.value.c_str(), p.x + p.w + r.off, p.y, z, col, 2);
            ui::setShadow(0, 0);
        }
        // TipHelper.renderGenericTip(label, description) for the line touched or picked
        if (hot >= 0 && hot < (int)sb.rows.size() && sb.rows[hot].desc && !sb.rows[hot].hidden) {
            const ScoreRow& r = sb.rows[hot]; RowPos p = scoreRowPos(sb, hot, bottom);
            const float kTipW = 150, lh = 14, kHead = 15;
            auto body = layoutRich(r.desc, F_BODY, kTipW * 280 / 320, kTipText);
            float h = 9 + kHead + body.size() * lh + 7;
            float tx = std::floor(std::max(4.0f, std::min(316 - kTipW, sb.tx - kTipW / 2)));
            float ty = p.y > bottom / 2 ? p.y - h - 4 : p.y + 18;
            const float tz = z + 0.02f;
            draw(g_sheet, spr::ui_tips_top, tx, ty, tz);
            C2D_DrawImageAt(img(g_sheet, spr::ui_tips_mid), tx, ty + 15, tz, nullptr, 1, (h - 30) / 15.0f);
            draw(g_sheet, spr::ui_tips_bot, tx, ty + h - 15, tz);
            tipHeader([&] { drawText(F_SMALL, r.label.c_str(), tx + 10, ty + 7, tz + 0.01f, kGold, 0, true); });
            drawRuns(body, F_BODY, tx + 10, ty + 9 + kHead - 2, lh, tz + 0.01f, 1, 0, true);
        }
    }
    // the D-pad walks the lines that have a tip
    void scoreFocus(ScoreBoard& sb, int d) {
        const int n = (int)sb.rows.size();
        for (int k = 1; k <= n; k++) {
            int i = ((sb.focus < 0 ? (d > 0 ? -1 : 0) : sb.focus) + d * k + n * 4) % n;
            if (sb.rows[i].desc && !sb.rows[i].hidden) { sb.focus = i; sb.tx = 160; return; }
        }
    }

    // new DeathScreen(monsters); victory: in the VictoryRoom (the Spire Heart's [Sleep])
    void startDeath(bool victory = false) {
        death = DeathView(); death.on = true; death.victory = victory; death.ending = victory && inEnding();
        tellMods(sts::modding::RunEvent::Death, true);
        deleteSave();                                               // DeathScreen: SaveAndContinue.deleteSave
        const int hpEnd = victory ? c->player.currentHealth : -1;
        if (!death.ending) { c->player.isDead = true; c->player.currentHealth = 0; run.hp = 0; }   // (an event's damage) the clock stops (stopClock)
        inspecting = false; selected = -1; targeting = false; cancelDrag();
        potOpen = potAim = barFocus = -1; potTouch = false; viewPile = 0; enemyInspect = -1;
        bubbles.clear(); speech.clear();
        death.text = victory ? nullptr : spr::kDeathText[15 + std::rand() % 15];   // the death line: not on a victory
        bannerAppear(victory ? spr::kDeathText[1] : spr::kDeathText[7 + std::rand() % 8], false);   // TEXT[1] "Victory?" / getDeathBannerText
        death.btn = spr::kDeathText[0]; death.btnShow = true;       // returnButton.appear(.., TEXT[0] "Continue")
        if ((victory && run.asc == 10)) ach::unlock("ASCEND_10");    // Settings.isTrial: ach refuses a custom run's
        if (run.asc == 20 && (victory || run.act >= 4)) ach::unlock("ASCEND_20");
        if (death.ending) {                                          // VictoryScreen: "Victory!", Proceed; the stinger from the Heart plays on
            bannerAppear(spr::kVictoryText[12], false); death.btn = spr::kVictoryText[0]; death.black = 1;
            buildScore(death.sb, true); histRecord(true, death.sb.score, hpEnd); awardUnlocks(true); return;
        }
        music::dispose();
        sfx::playMusicVol("DEATH_STINGER");                         // play(key, true)
        static const char* kStinger[] = {"STS_DeathStinger_1_v3_MUSIC", "STS_DeathStinger_2_v3_MUSIC", "STS_DeathStinger_3_v3_MUSIC", "STS_DeathStinger_4_v3_MUSIC"};
        music::playTempBgmInstantly(kStinger[std::rand() % 4], false);
        buildScore(death.sb, victory); histRecord(victory, death.sb.score, hpEnd);
#if defined(STS3DS_DEV) && defined(STS3DS_UNLOCKDEMO)
        death.sb.score = 700;
#endif
        awardUnlocks(victory);
    }
    void deathCheck() {
#if defined(STS3DS_DEV) && defined(STS3DS_HOMEDEMO) && STS3DS_HOMEDEMO == 28
        { static int f = 0, n = 0;   // 28: Save & Quit at 10 s; once continued, the run dies at 10 s
          if (!death.on && run.active && c && ++f == 600) { f = 0; if (n++ == 0) { st.pop = 2; confirmSettings(); return; } c->player.currentHealth = 0; } }
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_UNLOCKDEMO)
        // dev: `unlockdemo=N` the run dies at 5 s with 700 points: 1 the first cards, then the Silent; 2 relics; 3 the last
        // bundle (the bar stays full); 4 a victory of the Silent's: cards, then the Defect; 5 the Watcher after a victory
        { static int f = 0;
          if (!death.on && run.active && c && ++f == 300) {
              auto chars = [&](int n) { for (int i = 1; i < kClassCount; i++) g_prefs.put(unlocks::charKey((PlayerClass)i).c_str(), i <= n); };
              int N = STS3DS_UNLOCKDEMO; UnlockProgress p;
              if (FILE* sf = std::fopen("sdmc:/unlockdemo.txt", "r")) { if (std::fscanf(sf, "%d", &N) != 1) N = STS3DS_UNLOCKDEMO; std::fclose(sf); }   // one build, any N
              if (N == 0) return;                              // 0 in the file: the run goes on
              if (N >= 4) run.cls = N == 4 ? PlayerClass::Silent : PlayerClass::Defect;
              p.level = N == 1 || N == 4 ? 0 : N == 3 ? 4 : N == 2 ? 1 : 5; p.cost = N == 2 ? 750 : 300; p.progress = 120;
              if (N == 2) p.progress = 300;
              unlocks::store(run.cls, p); chars(N == 1 ? 0 : N == 4 ? 1 : N == 5 ? 2 : 3);
              startDeath(N >= 4); return;
          } }
#endif
        if (death.on || !run.active || !c) return;
        if (c->player.currentHealth <= 0 || c->player.isDead) startDeath();
    }
    // DeathScreenFloatyEffect, on the 400 x 480 field of both screens
    void addFloaty() {
        DeathFloaty p;
        p.img = std::rand() % 6;
        p.dur = p.start = frand(3, 12);
        C2D_Image im = img(g_ftue, spr::ftue::death1 + p.img);
        p.x = frand(0, 400); p.y = frand(0, 480);
        (void)im;
        p.vx = frand(-20, 20) * kGame; p.vy = frand(-60, 60) * kGame;
        p.vx2 = frand(-20, 20) * kGame; p.vy2 = frand(-60, 60) * kGame;
        p.av = frand(-50, 50);
        float tmp = frand(0.2f, 0.4f);
        p.rgb = C((u8)(255 * (tmp + frand(0, 0.2f))), (u8)(255 * tmp), (u8)(255 * (tmp + frand(0, 0.2f))), 0) & 0x00FFFFFF;
        p.behind = frand(0, 1) < 0.8f;
        p.scale = frand(12, 20) * kGame;
        death.parts.push_back(p);
    }
    void deathTick() {
        const float dt = 1.0f / 60;
        DeathView& d = death;
        d.t += dt;
#if defined(STS3DS_DEV) && defined(STS3DS_HOMEDEMO) && STS3DS_HOMEDEMO == 28
        if ((!d.stats && d.t > 4) || (d.stats && d.t > 8)) { if (d.btnShow) deathPress(); }   // 28: Continue, then Main Menu
#endif
#if defined(STS3DS_DEV) && defined(STS3DS_UNLOCKDEMO)
        if (unl.on) { if (unl.t > 5) closeUnlock(); }                // unlockdemo: Continue at 4 s, each Unlock from 14 s
        else if (d.btnShow && ((!d.stats && d.t > 4) || (d.stats && d.t > 14))) deathPress();
#endif
#if defined(STS3DS_DEV)
        if (!dev::enddemo) {} else if (!unl.on && d.btnShow && ((!d.stats && d.t > 5) || (d.stats && d.t > 12))) deathPress(); else if (unl.on && unl.t > 4) closeUnlock();
#endif
        d.black = std::min(1.0f, d.black + dt * 2);                 // OverlayMenu.updateBlackScreen
        d.btnA = std::fabs((d.btnShow ? 1.0f : 0.0f) - d.btnA) < 0.01f ? (d.btnShow ? 1.0f : 0.0f) : ease::follow(d.btnA, d.btnShow ? 1.0f : 0.0f, dt * 9);
        const bool hot = d.btnPress || (buttonsMode && d.sb.focus < 0);
        d.btnTint = ease::follow(d.btnTint, hot ? 1.0f : 0.7f, dt * (hot ? 18 : 9));
        if (d.animWait > 0) { d.animWait -= dt; if (d.animWait <= 0) { d.animWait = 0; d.corpse = true; } }
        else d.textT = std::max(0.0f, d.textT - dt);
        if (d.ending) tickVictoryFx(); else if (d.parts.size() < 50) addFloaty();
        for (size_t i = 0; i < d.parts.size();) {
            DeathFloaty& p = d.parts[i];
            p.x += p.vx * dt; p.y -= p.vy * dt; p.vx += p.vx2 * dt; p.vy += p.vy2 * dt; p.rot += p.av * dt;
            if (p.start - p.dur < 1.5f) p.a = ease::lerp(0, 0.3f, ease::fade((p.start - p.dur) / 1.5f));
            else if (p.dur < 1.5f) p.a = ease::lerp(0.3f, 0, ease::fade(1 - p.dur / 1.5f));
            p.dur -= dt;
            if (p.dur < 0) d.parts.erase(d.parts.begin() + i); else i++;
        }
        if (d.stats) {
            d.statsT = std::max(0.0f, d.statsT - dt);
            float u = ease::pow3In(d.statsT / 0.5f);
            d.btnY = ease::lerp(kBtnY1, kBtnY0, u);
            dyn.y = ease::lerp((1080 - (540 + 320)) * kGame, (1080 - (540 + 260)) * kGame, u);
            tickScore(d.sb);
            d.ascT = std::max(0.0f, d.ascT - dt);
            unlockBarTick();
        }
    }
    bool onDeathBtn(int px, int py) const { return death.btnA > 0.5f && std::fabs(px - 160.0f) < 64 && std::fabs(py - death.btnY) < 26; }
    // updateAscensionProgress: a win (or an end in The Ending) at the highest level open opens the next one
    void ascProgress() {
        DeathView& d = death;
        if ((d.victory || run.act >= 4) && run.asc > 0 && run.standard() && run.asc < 20 && run.asc == std::max(1, charstat::get("ASCENSION_LEVEL"))) {
            charstat::put("ASCENSION_LEVEL", run.asc + 1); charstat::put("LAST_ASCENSION_LEVEL", run.asc + 1);
            d.ascLine = spr::kAscLevelText[0] + std::to_string(run.asc + 1) + spr::kAscLevelText[1];
        } else if (d.victory && charstat::get("WIN_COUNT") == 0 && !run.seedSet) {   // the class's first (counted as the screen closes)
            charstat::atLeast("ASCENSION_LEVEL", 1); charstat::atLeast("LAST_ASCENSION_LEVEL", 1);
            d.ascLine = spr::kAscUnlockText[0];
        } else return;
        d.ascT = 3; sfx::play("UNLOCK_PING");
    }
    void drawAscLine(float z) {                                      // over the middle of both screens: here the touch screen's top
        const DeathView& d = death; if (d.ascT <= 0) return;
        const float v = d.ascT > 2.5f ? (d.ascT - 2.5f) * 2 : 0, a = d.ascT > 2.5f ? 1 - ease::pow2In(v) : d.ascT < 0.5f ? ease::pow2In(d.ascT * 2) : 1;
        setOutlineColor(C(40, 50, 60, (u8)(255 * a))); ui::setShadow(1, 0.25f);
        drawTextInkCentred(F_BOLD, d.ascLine.c_str(), 200, ease::lerp(92, 116, d.ascT > 2.5f ? ease::elasticIn(v) : 0), z, C(127, 255, 0, (u8)(255 * a)));
        setOutlineColor(0); ui::setShadow(0, 0);
    }
    void deathPress() {
        DeathView& d = death;
        if (!d.stats) {                                              // Continue: the stats, a new button
            d.stats = true; d.statsT = 0.5f; d.sb.anim = 0;
            ascProgress();
            d.btn = deathLabel(); d.btnA = 0; d.btnTint = 0.7f; d.btnY = kBtnY0;
            return;
        }
        if (d.bundle >= 0) { openUnlockBundle(run.cls, d.bundle); return; }   // NEOW_UNLOCK, then back here
        if (d.newChar >= 0) { openUnlockCharacter((PlayerClass)d.newChar); return; }
        leaveDeath();
    }
    void leaveDeath() {
        DeathView& d = death;
        sfx::stop("UNLOCK_WHIR");
        d.btnShow = false;                                           // CardCrawlGame.startOver: the main menu
        if (d.victory && (d.ending || !run.daily) && !modui::minty(modui::M_CREDITS)) queueCredits = true;   // isVictory: startOverButShowCredits (a Daily won in Act 3: startOver)
        const bool lit = d.victory && openDoorMenu();                // doorUnlockScreenCheck: a class's first win lights its lock
        runOver(); run.active = false; toHome = !lit;
    }
    void deathInput(u32 down, u32 up, u32 held) {
        DeathView& d = death;
        touchPosition tp; hidTouchRead(&tp);
        if (down & KEY_TOUCH) {
            buttonsMode = false;
            if (onDeathBtn(tp.px, tp.py)) { d.btnPress = true; sfx::play("UI_CLICK_1"); }
            else if (d.stats) { d.sb.touch = scoreRowAt(d.sb, tp.px, tp.py, scoreBottom()); d.sb.tx = tp.px; d.sb.focus = -1; }
        }
        if (held & KEY_TOUCH) {
            if (d.sb.touch >= 0) { d.sb.touch = scoreRowAt(d.sb, tp.px, tp.py, scoreBottom()); d.sb.tx = tp.px; }
        }
        if (up & KEY_TOUCH) {
            d.sb.touch = -1;
            if (d.btnPress) { d.btnPress = false; if (onDeathBtn(lastTouch.px, lastTouch.py)) deathPress(); }
        }
        if (held & KEY_TOUCH) lastTouch = tp;
        if (d.stats && (down & (KEY_DUP | KEY_DDOWN))) { buttonsMode = true; scoreFocus(d.sb, (down & KEY_DUP) ? -1 : 1); }
        if (down & KEY_B) d.sb.focus = -1;
        if ((down & KEY_A) && d.btnA > 0.5f) { sfx::play("UI_CLICK_1"); d.sb.focus = -1; deathPress(); }
    }

    void drawFloaties(bool behind, bool top, float z) {
        if (death.parts.empty()) return;
        if (behind) soft(true); else additive(true);                // the front ones: setBlendFunction(770, 1)
        imageFilter(img(g_ftue, spr::ftue::death1), true, true);     // drawn some four times its size: smoothed, or its texels show as blocks
        for (auto& p : death.parts) {
            if (p.behind != behind || p.a <= 0) continue;
            C2D_Image im = img(g_ftue, spr::ftue::death1 + p.img);
            float x = top ? p.x : p.x - 40, y = top ? p.y : p.y - 240;
            float r = std::max(im.subtex->width, im.subtex->height) * p.scale / 2;
            if (y + r < 0 || y - r > 240 || x + r < 0 || x - r > (top ? 400 : 320)) continue;
            C2D_ImageTint t; C2D_PlainImageTint(&t, p.rgb | ((u32)(255 * p.a) << 24), 1);
            C2D_DrawImageAtRotated(im, x, y, z, -p.rot * 3.14159265f / 180, &t, p.scale, p.scale);
        }
        imageFilter(img(g_ftue, spr::ftue::death1), false, true);
        if (behind) soft(false); else additive(false);
    }
    // DeathScreen.render's creatures: their bodies only (no bars, intents or names once the player is dead)
    void deathCreature(const Creature* cr, float z) {
        Anim& a = animOf(cr);
        const bool esc = !cr->isPlayer && !cr->isDying && static_cast<const Monster*>(cr)->isEscaping;
        if (gone(cr) && (esc ? a.escT >= 3 : a.deathT <= 0)) return;
        if (a.doll) {
            gfx::SpineTint tint; tint.a = cr->isPlayer ? 1 : a.deathA; tint.flipX = a.doll->flip;
            if (!a.sk) { dollOrb(*a.doll, tint.a, z); return; }
            float x, y; a.doll->pose(*a.sk, x, y); gfx::spineDepth(z); gfx::spineDraw(*a.sk, *a.asset, x * kFieldScale, 180 - y * kFieldScale, kSpineScale * a.k, tint); gfx::spineDepth(0.5f); return;
        }
        if (cr == &c->player && death.corpse) {                      // renderCorpse: the corpse image on the feet
            C2D_Image im = img(g_sheet, spr::corpse);                 // the class's corpse.png
            C2D_DrawImageAt(im, creatureX(cr) - im.subtex->width / 2.0f, creatureFloor(cr) - im.subtex->height, z, nullptr, 1, 1);
            return;
        }
        skeletonFor(cr);
        gfx::SpineTint tint;
        if (gone(cr) && !esc) tint.a = a.deathA;
        if (esc && a.escT >= 0) tint.flipX = -1;
        if (cr->id == "Hexaghost") { creatureZ = z; drawGhost(cr, creatureX(cr), creatureFloor(cr), tint.a); creatureZ = 0.5f; }
        else if (cr->id == "BronzeOrb") drawOrb(cr, creatureX(cr), creatureFloor(cr), tint.a, z);
        else if (a.sk) {
            a.st->apply(*a.sk); a.sk->finish();
            gfx::spineDepth(z);
            gfx::spineDraw(*a.sk, *a.asset, creatureX(cr), creatureFloor(cr), kSpineScale * a.k, tint);
            gfx::spineDepth(0.5f);
        }
    }
    void deathDrawTop() {
        DeathView& d = death;
        if (d.black < 1) drawTop(false);
        stereo::Plane sp = stereo::over(0.9f);
        C2D_DrawRectSolid(-8, 0, 0.90f, 416, 240, C(0, 0, 0, (u8)(255 * d.black)));
        if (d.ending) { drawVictoryFx(true, true, 0.905f); drawVictoryFx(false, true, 0.91f); }
        else {
            drawFloaties(true, true, 0.905f);
            deathCreature(&c->player, 0.91f);
            for (auto& m : c->monsters) deathCreature(m.get(), 0.91f);
            drawFloaties(false, true, 0.915f);
        }
        if (d.stats) C2D_DrawRectSolid(-8, 0, 0.92f, 416, 240, C(0, 0, 0, (u8)(255 * (1 - d.statsT / 0.5f) * 0.6f)));
        else {                                                       // the death line: topPanelInfoFont, BLUE_TEXT_COLOR
            float a = ease::fade(1 - d.textT / 5);
            if (a > 0 && d.text) drawTextInkCentred(F_BOLD, d.text, 200, 90, 0.925f, C(135, 206, 235, (u8)(255 * a)));
        }
        drawBannerDyn(0.93f);
        drawAscLine(0.935f);
        barZ = 0.66f; drawTopPanel(); barZ = 0;
    }
    void drawDeathBtn(float z) {
        DeathView& d = death;
        if (d.btnA <= 0.01f || !d.btn) return;
        C2D_Image b = img(g_ftue, spr::ftue::menuBtn);
        float g = d.btnPress ? 0.75f : d.btnTint;                    // clickStarted: LIGHT_GRAY
        C2D_ImageTint t; C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * d.btnA)), 1 - g);   // the art times g (mixed with black)
        C2D_DrawImageAt(b, 160 - b.subtex->width / 2.0f, d.btnY - b.subtex->height / 2.0f, z, &t, 1, 1);
        u8 tc = (u8)(255 * (d.btnPress ? 0.75f : 0.9f));
        setOutlineColor(C(66, 81, 77)); ui::setShadow(1, 0.25f);    // panelEndTurnFont
        drawTextInkCentred(F_BOLD, d.btn, 160, d.btnY, z + 0.01f, C(tc, tc, tc, (u8)(255 * d.btnA)));
        setOutlineColor(0); ui::setShadow(0, 0);
    }
    void deathDrawBottom() {
        DeathView& d = death;
        if (d.black < 1) drawBottom();
        C2D_DrawRectSolid(0, 0, 0.90f, 320, 240, C(0, 0, 0, (u8)(255 * d.black)));
        if (d.ending) { drawVictoryFx(true, false, 0.905f); drawVictoryFx(false, false, 0.91f); }
        else { drawFloaties(true, false, 0.905f); drawFloaties(false, false, 0.915f); }
        if (d.stats) {
            C2D_DrawRectSolid(0, 0, 0.92f, 320, 240, C(0, 0, 0, (u8)(255 * (1 - d.statsT / 0.5f) * 0.6f)));
            drawScore(d.sb, scoreBottom(), 0.93f);
            drawUnlockBar(0.93f);
        }
        drawDeathBtn(0.96f);
    }
