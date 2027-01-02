// DailyScreen and CustomModeScreen, inside HomeUi (included by home.inl); PLAY's panels open them (compendium.inl).
//
// CustomModeScreen: one long page, dragged or walked with the D-pad: the characters, the Ascension row (any level, round
// from 20 to 1), the seed, then every modifier with its tick box. The top screen has the title, its warning, the modifiers
// ticked and the one in focus read large (port: the original has the whole page on one screen).
// DailyScreen: the day's character, seed and three modifiers, from the console's clock ("[OFFLINE MODE]", as the original
// shows it without the time server; the leaderboards are not ported). The day turns at the clock's midnight.
struct CuMod { int mod; u32 col; };
std::vector<CuMod> cuMods; u64 cuOn = 0;             // the list; the ticked ones, a bit each
bool cuAsc = false; int cuLevel = 1, cuCls = 0;
float modeA = 0, cuScroll = 0, cuVel = 0, cuDragS = 0; int modeKind = 1, cuDragY = -1, cuTapX = 0, cuTapY = 0; bool cuMoved = false;   // modeKind: 1 the Daily, 2 Custom
int cuFocus = 0, cuShow = -1;                        // the row in focus (0 character, 1 ascension, 2 seed, 3.. the modifiers); the one read up top
static constexpr float kCuCharY = 48, kCuAscY = 104, kCuSeedY = 152, kCuModY = 196, kCuRow = 42, kCuFoot = 200;
static constexpr u32 kCuGreen = C(127, 255, 0), kCuRed = C(255, 101, 99), kCuBlue = C(135, 206, 235);

bool dailyOpen() const { return !cuForceLock && (const_cast<HomeUi*>(this)->statsUnlocked() || unlocks::everythingPref()); }
bool cuForceLock = false;                            // homedemo=31: the Daily and Custom shown locked, whatever the profile
bool customOpen() const { return !cuForceLock && (g_prefs.get("HIGHEST_DAILY", 0) > 0 || unlocks::everythingPref()); }

void openMode(int kind) {
    state = MODES; modeKind = kind; modeA = 0; s.retX = -400 * Screen::kRetK; s.retPress = false; s.confX = 400 * Screen::kRetK; s.confPress = false;
    if (!g_charsel) g_charsel = C2D_SpriteSheetLoad("romfs:/gfx/charsel.t3x");
    s.nextSeedSet = false; s.nextSeed = 0;            // Settings.seed = null
    if (kind == 1) { rollDaily(); return; }
    if (unlocks::charLocked((PlayerClass)cuCls)) cuCls = 0;
    cuScroll = cuVel = 0; cuFocus = 0; cuShow = -1;
    cuMods.clear();
    auto add = [&](u32 col, std::initializer_list<int> v) { for (int m : v) cuMods.push_back({m, col}); };
    add(kCuBlue, {MOD_DAILY_MODS, MOD_DRAFT, MOD_SEALED});
    if (ach::has("THE_ENDING")) add(kCuBlue, {MOD_THE_ENDING});
    add(kCuBlue, {MOD_ENDLESS, MOD_BLIGHT_CHESTS, MOD_HOARDER, MOD_INSANITY, MOD_CHIMERA, MOD_SNECKO, MOD_SHINY, MOD_SPECIALIZED, MOD_VINTAGE, MOD_CHAOS, MOD_INCEPTION});
    add(kCuGreen, {MOD_ALLSTAR, MOD_DIVERSE, MOD_RED, MOD_GREEN, MOD_BLUE});
    if (!unlocks::charLocked(PlayerClass::Watcher)) add(kCuGreen, {MOD_PURPLE});
    add(kCuGreen, {MOD_COLORLESS, MOD_HEIRLOOM, MOD_TIME_DILATION, MOD_FLIGHT, MOD_TRUE_FORM});
    add(kCuRed, {MOD_DEADLY_EVENTS, MOD_BINARY, MOD_ONE_HP, MOD_CURSED_RUN, MOD_ELITE_SWARM, MOD_LETHALITY, MOD_MIDAS, MOD_NIGHT_TERRORS, MOD_TERMINAL, MOD_UNCERTAIN, MOD_STARTER_DECK});
}
void modeBack() { sfx::play("UI_CLICK_1"); openPanels(2); }   // panelScreen.refresh
void modeGo(PlayerClass cls, int asc, const RunRules& r) {
    sfx::play("UI_CLICK_1", 1, 0.9f);
    s.nextClass = cls; s.nextAsc = asc; s.nextRules = r;
    state = FADING; music::fadeOutBGM(); sfx::loopFadeOut();
}

// ---- the Daily
int64_t dyDay = 0; PlayerClass dyCls = PlayerClass::Ironclad; int64_t dySeed = 0; ModPick dyMods{};
void rollDaily() {                                    // determineLoadout
    dyDay = (int64_t)std::time(nullptr) / 86400;
    StsRandom r(dyDay);
    dyCls = (PlayerClass)r.random((int32_t)kClassCount - 1);
    dySeed = r.randomLong();
    dyMods = todaysMods(dyDay, dyCls);
}
void embarkDaily() {
    RunRules r; r.daily = true; for (Mod m : {dyMods.starter, dyMods.generic, dyMods.difficulty}) r.mods |= modBit(m);
    s.nextDay = dyDay; s.nextSeed = (u64)dySeed; s.nextSeedSet = true;
    modeGo(dyCls, 0, r);
}
static bool modGood(int m) {                         // AbstractDailyMod.positive
    switch (m) { case MOD_INSANITY: case MOD_CURSED_RUN: case MOD_HOARDER: case MOD_UNCERTAIN: return false; default: return m < MOD_ELITE_SWARM; }
}
void dailyTop(float z, float a) {
    static const int kPortrait[] = {spr::charsel::portrait_ironclad, spr::charsel::portrait_silent, spr::charsel::portrait_defect, spr::charsel::portrait_watcher};
    C2D_ImageTint pt; C2D_AlphaImageTint(&pt, a);
    C2D_Image pi = img(g_charsel, kPortrait[(int)dyCls]);
    stereo::wide(pi, 0, std::floor((240 - pi.subtex->height) / 2.0f), z + 0.001f, &pt);
    for (int i = 0; i < 24; i++) C2D_DrawRectSolid(-8, 20 + i * 0.5f, z + 0.002f, 278 - i * 4, 190 - i, C(0, 0, 0, (u8)(10 * a)));
    const float x = 18, zt = z + 0.004f;
    ringText(F_BANNER, spr::kDailyText[0], x - 2, 28, zt, al(kGold, a), 0, kRingBanner);
    const std::time_t tt = (std::time_t)(dyDay * 86400); char d[48]; std::strftime(d, sizeof d, "%B %d, %Y", std::gmtime(&tt));
    ringMid(F_REG, d, x, 72, zt, al(kCuBlue, a), 0, kRingLabel);
    ringMid(F_BODY, spr::kDailyText[16] + 2, x, 90, zt, al(kCuBlue, a), 0, kRingLabel);   // [OFFLINE MODE]
    const int left = (int)(86400 - (int64_t)std::time(nullptr) % 86400);
    std::snprintf(d, sizeof d, "%s%02d:%02d:%02d", spr::kDailyText[7], left / 3600, left / 60 % 60, left % 60);
    ringMid(F_REG, d, x, 114, zt, al(kCream, a), 0, kRingLabel);
    if (g_prefs.get("LAST_DAILY", 0) == (int)dyDay) {  // done already: the note in the character's place
        auto tl = layoutRich(spr::kDailyText[2], F_BODY, 220, kTipText);
        drawRuns(tl, F_BODY, x, 136, ui::lineHeight(F_BODY) + 1, zt, a, 0, true);
    } else {
        ringMid(F_REG, spr::kCustomText[2], x, 142, zt, al(kGold, a), 0, kRingLabel);
        ringMid(F_REG, s.mintyName((PlayerClass)dyCls, spr::kCharName[(int)dyCls], false), x, 160, zt, al(kCream, a), 0, kRingLabel);
    }
    ringMid(F_SMALL, spr::kDailyText[15], x, 222, zt, al(kCream, a), 0, kRingLabel);
}
void dailyBottom(float z, float a) {
    ringMid(F_REG, spr::kDailyText[13], 16, 16, z + 0.004f, al(kGold, a), 0, kRingLabel);
    float y = 30; const Mod m[3] = {dyMods.starter, dyMods.generic, dyMods.difficulty};
    float h[3], sum = 0;                               // each row as tall as its text, the room left shared out
    for (int i = 0; i < 3; i++) sum += h[i] = 22 + ui::wrappedLines(F_SMALL, spr::kRunMods[m[i]].desc, 244) * ui::lineHeight(F_SMALL);
    const float gap = std::min(3.0f, std::max(0.0f, (158 - sum) / 2)), more = std::min(12.0f, std::max(0.0f, std::floor((158 - 2 * gap - sum) / 3)));
    for (int i = 0; i < 3; y += h[i] + gap, i++) {
        h[i] += more;
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawRectSolid(10, y, z + 0.002f, 300, h[i], C(255, 255, 255, (u8)(14 * a)));
        drawCentred(Screen::extraImg({false, m[i]}, 2), 34, y + std::floor(h[i] / 2), z + 0.004f, 0, &t, 0.625f, 0.625f);
        shadowed(F_BOLD, spr::kRunMods[m[i]].name, 60, y + 2, z + 0.004f, al(modGood(m[i]) ? kCuGreen : kCuRed, a));
        ui::drawWrapped(F_SMALL, spr::kRunMods[m[i]].desc, 60, y + 18, 244, z + 0.004f, al(kCream, a), 0, false);
    }
}

// ---- the Custom screen
float cuMax() const { return std::max(0.0f, kCuModY + cuMods.size() * kCuRow - kCuFoot + 6); }
float cuRowY(int i) const { return (i == 0 ? kCuCharY : i == 1 ? kCuAscY : i == 2 ? kCuSeedY : kCuModY + (i - 3) * kCuRow + kCuRow / 2) - cuScroll; }
static float cuCharX(int i) { return 160 + (i - 1.5f) * 62; }
void cuToggle(int i) {                               // CustomMod.update: a tick unticks what it can't go with
    const int m = cuMods[i].mod; sfx::play("UI_CLICK_1", 1, 0.9f); cuShow = i;
    cuOn ^= modBit(m);
    if (!(cuOn & modBit(m))) return;
    static const int kPair[][2] = {{MOD_THE_ENDING, MOD_ENDLESS}, {MOD_INSANITY, MOD_SHINY}, {MOD_SEALED, MOD_DRAFT}, {MOD_DIVERSE, MOD_RED}, {MOD_DIVERSE, MOD_GREEN}, {MOD_DIVERSE, MOD_BLUE}, {MOD_DIVERSE, MOD_PURPLE}};
    for (auto& p : kPair) { if (p[0] == m) cuOn &= ~modBit(p[1]); if (p[1] == m) cuOn &= ~modBit(p[0]); }
}
void cuStepAsc(int d) { sfx::play("UI_CLICK_1", 1, 0.9f); cuLevel += d; if (cuLevel < 1) cuLevel = 20; if (cuLevel > 20) cuLevel = 1; if (d > 0) cuAsc = true; }
void cuPickChar(int i) {
    if (unlocks::charLocked((PlayerClass)i)) return;
    if (i != cuCls) { sfx::play("UI_CLICK_1", 1, 0.6f); sfx::play(characterDef((PlayerClass)i).heartSound, 1, 1 + rnd(-0.2f, 0.2f)); }
    cuCls = i;
}
void embarkCustom() {
    RunRules r; r.trial = true; r.watcherLocked = unlocks::charLocked(PlayerClass::Watcher);
    for (auto& m : cuMods) if (cuOn & modBit(m.mod)) r.mods |= modBit(m.mod);
    if (r.mods & modBit(MOD_STARTER_DECK)) r.mods |= modBit(MOD_BINARY);
    r.endless = r.mods & modBit(MOD_ENDLESS);
    modeGo((PlayerClass)cuCls, cuAsc ? cuLevel : 0, r);
}
void cuTap(int px, int py) {
    if (std::fabs(py - cuRowY(0)) < 24) { for (int i = 0; i < 4; i++) if (std::fabs(px - cuCharX(i)) < 28) { cuFocus = 0; cuPickChar(i); } return; }
    if (std::fabs(py - cuRowY(1)) < 13) {
        cuFocus = 1;
        if (px < 170) { sfx::play("UI_CLICK_1", 1, 0.9f); cuAsc = !cuAsc; } else if (px < 224) cuStepAsc(-1); else if (px > 260) cuStepAsc(1);
        return;
    }
    if (std::fabs(py - cuRowY(2)) < 13) { cuFocus = 2; openSeedPanel(); return; }
    for (int i = 0; i < (int)cuMods.size(); i++) if (std::fabs(py - cuRowY(3 + i)) < kCuRow / 2) { cuFocus = 3 + i; cuToggle(i); return; }
}
void modesInput(u32 down, u32 up, u32 held, const touchPosition& tp) {
    if (down & KEY_TOUCH) {
        if (Screen::onReturn(tp.px, tp.py)) s.retPress = true;
        else if (Screen::onConfirm(tp.px, tp.py)) s.confPress = true;
        else if (modeKind == 2 && tp.py < kCuFoot) { cuDragY = tp.py; cuDragS = cuScroll; cuTapX = tp.px; cuTapY = tp.py; cuMoved = false; cuVel = 0; }
    }
    if (held & KEY_TOUCH) {
        lastX = tp.px; lastY = tp.py;
        if (cuDragY >= 0) {
            if (std::abs(tp.py - cuTapY) > 6) cuMoved = true;
            if (cuMoved) { const float ns = std::max(0.0f, std::min(cuMax(), cuDragS - (tp.py - cuDragY))); cuVel = (ns - cuScroll) * 60; cuScroll = ns; }
        }
    }
    if (up & KEY_TOUCH) {
        const bool drag = cuDragY >= 0; cuDragY = -1;
        if (drag && !cuMoved) { cuTap(cuTapX, cuTapY); return; }
        const bool rp = s.retPress, cp = s.confPress; s.retPress = s.confPress = false;
        if (rp && Screen::onReturn(lastX, lastY)) { modeBack(); return; }
        if (cp && Screen::onConfirm(lastX, lastY)) { if (modeKind == 1) embarkDaily(); else embarkCustom(); }
        return;
    }
    if (down & KEY_B) { modeBack(); return; }
    if (modeKind == 1) { if (down & (KEY_A | KEY_X)) embarkDaily(); return; }
    if (down & KEY_X) { embarkCustom(); return; }
    const int last = 2 + (int)cuMods.size();
    if (down & (KEY_DUP | KEY_DDOWN)) {
        cuFocus = std::max(0, std::min(last, cuFocus + ((down & KEY_DDOWN) ? 1 : -1))); cuShow = cuFocus - 3; sfx::play("UI_HOVER", 0.75f); cuVel = 0;
        const float y = cuRowY(cuFocus); if (y < 50) cuScroll = std::max(0.0f, cuScroll - (50 - y)); if (y > kCuFoot - 26) cuScroll = std::min(cuMax(), cuScroll + y - (kCuFoot - 26));
    }
    const int d = down & KEY_DRIGHT ? 1 : down & KEY_DLEFT ? -1 : 0;
    if (d && cuFocus == 0) { int i = cuCls; do i = (i + d + 4) % 4; while (unlocks::charLocked((PlayerClass)i)); cuPickChar(i); }
    if ((d && cuFocus == 1) || (down & (KEY_L | KEY_R))) cuStepAsc(down & KEY_L ? -1 : down & KEY_R ? 1 : d);
    if (down & KEY_Y) { sfx::play("UI_CLICK_1", 1, 0.9f); cuAsc = !cuAsc; }
    if (down & KEY_A) { if (cuFocus == 1) { sfx::play("UI_CLICK_1", 1, 0.9f); cuAsc = !cuAsc; } else if (cuFocus == 2) openSeedPanel(); else if (cuFocus > 2) cuToggle(cuFocus - 3); }
}
void modesTick(float dt) {
    modeA = ease::follow(modeA, state == MODES || (state == FADING && modeA > 0.5f) ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 4));
    if (state == MODES && modeKind == 1 && (int64_t)std::time(nullptr) / 86400 != dyDay) rollDaily();   // midnight
    if (cuDragY < 0 && std::fabs(cuVel) > 1) { cuScroll = std::max(0.0f, std::min(cuMax(), cuScroll + cuVel * dt)); cuVel *= 0.94f; }
}
void customTop(float z, float a) {
    static const int kPortrait[] = {spr::charsel::portrait_ironclad, spr::charsel::portrait_silent, spr::charsel::portrait_defect, spr::charsel::portrait_watcher};
    C2D_ImageTint pt; C2D_PlainImageTint(&pt, C(8, 10, 18, (u8)(255 * a)), 0.45f);   // the character's painting, dimmed so the text reads
    C2D_Image pi = img(g_charsel, kPortrait[cuCls]); stereo::wide(pi, 0, std::floor((240 - pi.subtex->height) / 2.0f), z + 0.001f, &pt);
    C2D_DrawRectangle(-8, 0, z + 0.002f, 416, 70, C(0, 0, 0, (u8)(200 * a)), C(0, 0, 0, (u8)(200 * a)), C(0, 0, 0, 0), C(0, 0, 0, 0));
    if (cuShow >= 0) for (int i = 0; i < 10; i++) C2D_DrawRectSolid(30 + i * 4, 76, z + 0.0025f, 340 - i * 8, 110, C(0, 0, 0, (u8)(18 * a)));
    ringMid(F_BANNER, spr::kCustomText[0], 200, 30, z + 0.004f, al(kGold, a), 1, kRingBanner);
    shadowedMid(F_BODY, spr::kCustomText[1], 200, 56, z + 0.004f, al(kCream, a), 1);
    if (cuShow >= 0 && cuShow < (int)cuMods.size()) {
        const CuMod& m = cuMods[cuShow]; C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        drawCentred(Screen::extraImg({false, m.mod}, 2), 200, 96, z + 0.004f, 0, &t, 0.8125f, 0.8125f);
        shadowedMid(F_BIG, spr::kRunMods[m.mod].name, 200, 128, z + 0.004f, al(m.col, a), 1);
        ui::drawWrapped(F_BODY, spr::kRunMods[m.mod].desc, 50, 144, 300, z + 0.004f, al(kCream, a), 1, false);
    } else shadowedMid(F_BIG, s.mintyName((PlayerClass)cuCls, spr::kCharName[cuCls], false), 200, 110, z + 0.004f, al(kCream, a), 1);
    int n = 0; for (auto& m : cuMods) n += (cuOn >> m.mod) & 1;   // the ticked ones, in a row along the foot
    const float step = n > 1 ? std::min(24.0f, 360.0f / (n - 1)) : 0; float x = 200 - (n - 1) * step / 2;
    for (auto& m : cuMods) if (cuOn & modBit(m.mod)) { C2D_ImageTint t; C2D_AlphaImageTint(&t, a); drawCentred(Screen::extraImg({false, m.mod}, 0), std::floor(x), 220, z + 0.004f, 0, &t, 1, 1); x += step; }
}
void customBottom(float z, float a) {
    auto head = [&](int row, const char* t, float dy) { const float y = cuRowY(row) + dy; if (y > -10 && y < 240) ringMid(F_REG, t, 12, y, z + 0.004f, al(kGold, a), 0, kRingLabel); };
    auto lit = [&](int row, float y, float h) { if (s.buttonsMode && cuFocus == row) C2D_DrawRectSolid(4, y - h / 2, z + 0.001f, 312, h, C(255, 255, 255, (u8)(26 * a))); };
    C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
    const C2D_Image box = img(g_sheet, spr::ui_checkbox); const float bh = box.subtex->height / 2.0f;
    float y = cuRowY(0);
    head(0, spr::kCustomText[2], -34);
    if (y > -40) {
        lit(0, y, 50);
        static const int kArt[4] = {spr::charsel::ironclad, spr::charsel::silent, spr::charsel::defect, spr::charsel::watcher};
        const float k = 44.0f / img(g_charsel, kArt[0]).subtex->width;
        for (int i = 0; i < 4; i++) {
            const bool lock = unlocks::charLocked((PlayerClass)i);
            if (i == cuCls) { C2D_ImageTint h; C2D_PlainImageTint(&h, C(255, 204, 51, (u8)(200 * a)), 1); drawCentred(img(g_charsel, spr::charsel::highlight), cuCharX(i), y, z + 0.003f, 0, &h, k, k); }
            C2D_ImageTint b; C2D_PlainImageTint(&b, C(0, 0, 0, (u8)(255 * a)), i == cuCls ? 0 : 0.35f);
            drawCentred(img(g_charsel, lock ? spr::charsel::locked : kArt[i]), cuCharX(i), y, z + 0.004f, 0, &b, k, k);
        }
    }
    head(1, spr::kCustomText[3], -22); y = cuRowY(1);
    if (y > -16) {
        lit(1, y, 24);
        C2D_DrawImageAt(box, 20, y - bh, z + 0.004f, &t, 1, 1);
        if (cuAsc) C2D_DrawImageAt(img(g_sheet, spr::ui_tick), 21, y - bh - 1, z + 0.005f, &t, 1, 1);
        ringMid(F_REG, spr::kCustomText[5], 20 + box.subtex->width + 6, y, z + 0.004f, al(kCream, a), 0, kRingLabel);
        ringMid(F_REG, (spr::kCustomText[4] + std::to_string(cuLevel)).c_str(), 242, y, z + 0.004f, al(cuAsc ? kCuBlue : C(150, 150, 150), a), 1, kRingLabel);
        for (int k = 0; k < 2; k++) drawCentred(img(g_charsel, k ? spr::charsel::right : spr::charsel::left), k ? 290 : 194, y, z + 0.004f, 0, &t, 1, 1);
        if (cuAsc) { const char* d = spr::kAscText[cuLevel - 1]; ui::drawWrapped(textWidth(F_SMALL, d) <= 304 ? F_SMALL : F_CARD, d, 8, y + 11, 304, z + 0.004f, al(kCream, a), 1, false); }
    }
    head(2, spr::kCustomText[7], -20); y = cuRowY(2);
    if (y > -16) {
        lit(2, y, 22);
        ringMid(F_REG, s.nextSeedSet ? sts::seedToString((int64_t)s.nextSeed).c_str() : spr::kCustomText[8], 160, y, z + 0.004f, al(s.nextSeedSet ? kCuBlue : kCream, a), 1, kRingLabel);
    }
    const float hy = kCuModY - 10 - cuScroll; if (hy > -10) ringMid(F_REG, spr::kCustomText[6], 12, hy - 6, z + 0.004f, al(kGold, a), 0, kRingLabel);
    for (int i = 0; i < (int)cuMods.size(); i++) {
        y = cuRowY(3 + i); if (y < -kCuRow || y > 240) continue;
        const CuMod& m = cuMods[i]; lit(3 + i, y, kCuRow - 2);
        C2D_DrawImageAt(box, 8, y - bh, z + 0.004f, &t, 1, 1);
        if (cuOn & modBit(m.mod)) C2D_DrawImageAt(img(g_sheet, spr::ui_tick), 9, y - bh - 1, z + 0.005f, &t, 1, 1);
        shadowed(F_BODY, spr::kRunMods[m.mod].name, 36, y - 18, z + 0.004f, al(m.col, a));
        ui::drawWrapped(F_CARD, spr::kRunMods[m.mod].desc, 36, y - 4, 278, z + 0.004f, al(kCream, a), 0, false);
    }
    if (cuMax() > 0) {                                // where the page stands
        const float h = 190 * 200 / (cuMax() + 200); C2D_DrawRectSolid(316, 4 + (190 - h) * cuScroll / cuMax(), z + 0.006f, 2, h, C(255, 255, 255, (u8)(110 * a)));
    }
    C2D_DrawRectangle(0, kCuFoot - 8, z + 0.007f, 320, 14, C(0, 0, 0, 0), C(0, 0, 0, 0), C(0, 0, 0, (u8)(255 * a)), C(0, 0, 0, (u8)(255 * a)));
    C2D_DrawRectSolid(0, kCuFoot + 6, z + 0.007f, 320, 40, C(0, 0, 0, (u8)(255 * a)));
}
void modesTop(float z) {
    C2D_DrawRectSolid(-8, 0, z, 416, 240, C(0, 0, 0, (u8)(255 * modeA)));
    if (g_charsel) { if (modeKind == 1) dailyTop(z, modeA); else customTop(z, modeA); }
}
void modesBottom(float z) {
    C2D_DrawRectSolid(0, 0, z, 320, 240, C(0, 0, 0, (u8)(255 * modeA)));
    if (!g_charsel) return;
    if (modeKind == 1) dailyBottom(z, modeA); else customBottom(z, modeA);
    s.returnButton(z + 0.01f, modeKind == 1 ? spr::kDailyText[3] : spr::kCharSelectText[5], 0, state != MODES);
    s.confirmButton(z + 0.01f, modeKind == 1 ? spr::kDailyText[4] : spr::kCharSelectText[1], state != MODES);
    if (s.buttonsMode) { C2D_ImageTint t; C2D_AlphaImageTint(&t, modeA); C2D_DrawImageAt(img(g_sheet, spr::btn_x), 200 + std::floor(s.confX), 198, z + 0.02f, &t, 1, 1); }   // X: Embark, at its left edge
}
