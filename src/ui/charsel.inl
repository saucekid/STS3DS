// CharacterSelectScreen and StatsScreen, inside HomeUi (included by home.inl).
//
// CharacterSelectScreen: the selected character's portrait fills the top screen (bgCharImg) with its info over the
// left side, as CharacterOption.renderInfo lays it out: the name (bannerNameFont, gold), HP and gold with their top
// panel icons, the flavor text (cream), the starting relic with its name and description. The touch screen holds the
// four CharacterOption buttons in a row under "Choose Your Character", the Back button (CancelButton) and Embark
// (ConfirmButton). A locked one shows the locked button and, tapped, its tip (TEXT[0] and the unlock line the original
// gives each). Once one is picked, the seed line (renderSeedSettings) sits under the row: TEXT[13] "Set Seed", or
// TEXT[10] and the seed in BLUE_TEXT_COLOR; tapped, or X (the original's controller uses its draw-pile button), it opens
// SeedPanel, here with the port's own keyboard (keyboard.inl).
// A typed seed makes the run a non-standard one: TEXT[4]'s warning in red under the line. A class that has won shows
// renderAscensionMode's row over it: the Ascension tick, "Level N" between its arrows and what the level adds.
//
// StatsScreen: the top screen is Overall Statistics (CharStat's "all" info summed over the characters); the touch
// screen one character's (its playtime, best score, best win streak and fastest victory when there are any, then the
// counts), stepping between the unlocked ones.

// ---- the character select
int csSel = 0;                                   // the option in focus (PlayerClass order)
bool csPicked = false;                           // one chosen (its portrait up, Embark shown)
float csA = 0, csGlowT = 0, csTipT = 0; int csTip = -1;
// a pick: bgCharColor fades in from 0 (fadeLerpSnap, 12/s) and the option's info slides in from START_INFO_X
// (-800, off the left) at uiLerpSnap (9/s)
float csPortA = 0, csInfoX = -170;   // csTip: the locked option whose tip shows
int csPress = -1;                                // what the stylus went down on: 0-3 options, 10 Back, 11 Embark
static float csX(int i) { return 160 + (i - 1.5f) * 74; }
static constexpr float kCsY = 66;
static bool onCs(int i, int px, int py) { return std::fabs(px - csX(i)) < 32 && std::fabs(py - kCsY) < 32; }

void openCharSelect() {
    state = CHARSEL; stripT = 0; csSel = 0; csPicked = false; csTip = -1; csPress = -1;
    s.nextSeedSet = false; s.nextSeed = 0;             // open(): Settings.seedSet false, the seed null
    s.retX = -400 * Screen::kRetK; s.retPress = false; s.confX = 400 * Screen::kRetK; s.confPress = false;
    if (!g_charsel) g_charsel = C2D_SpriteSheetLoad("romfs:/gfx/charsel.t3x");
}
void closeCharSelect() { csPicked = false; openPanels(2); }        // MenuPanelScreen.refresh
// CharacterOption.updateHitbox on a click: the class's select effect (doCharSelectScreenSelectEffect: its sound at a
// random pitch, a medium short shake), its portrait in; a locked one only shows its tip
int csChosen = 0;                                // the class picked (PlayerClass order)
// the seed line: its centre and the stretch a tap takes (seedHb), once a character is picked
static constexpr float kAscY = 146;
bool csAsc = false; int csAscLevel = 1;             // isAscensionMode, ascensionLevel
bool ascOpen() const { return csPicked && charstat::get("WIN_COUNT", (PlayerClass)csChosen) > 0; }   // UnlockTracker.isAscensionUnlocked
static int ascMax(PlayerClass c) { return std::min(20, std::max(1, charstat::get("ASCENSION_LEVEL", c))); }
float seedY() const { return ascOpen() ? 194 : 165; }                // with the ascension's panel: down between Back and Embark
bool onSeed(int px, int py) const { return std::fabs(px - 160) < (ascOpen() ? 57 : 92) && std::fabs(py - seedY()) < 15; }
// A packed sprite in nine pieces, its corners (cx x cy) at their own size
static void slices(C2D_Image im, float x, float y, float w, float h, float cx, float cy, float z, float a, float lit = 0) {
    const Tex3DS_SubTexture s0 = *im.subtex; const float W = s0.width, H = s0.height;
    cy = std::min(cy, h / 2);
    const float sx[4] = {0, cx, W - cx, W}, sy[4] = {0, cy, H - cy, H}, dx[4] = {0, cx, w - cx, w}, dy[4] = {0, cy, h - cy, h};
    C2D_ImageTint t; C2D_PlainImageTint(&t, C(255, 255, 255, (u8)(255 * a)), lit);
    for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) {
        if (dx[i + 1] <= dx[i] || dy[j + 1] <= dy[j]) continue;
        Tex3DS_SubTexture st = s0;
        st.width = (u16)(sx[i + 1] - sx[i] + 0.5f); st.height = (u16)(sy[j + 1] - sy[j] + 0.5f);
        st.left = s0.left + (s0.right - s0.left) * sx[i] / W; st.right = s0.left + (s0.right - s0.left) * sx[i + 1] / W;
        st.top = s0.top + (s0.bottom - s0.top) * sy[j] / H; st.bottom = s0.top + (s0.bottom - s0.top) * sy[j + 1] / H;
        C2D_Image p = {im.tex, &st};
        C2D_DrawImageAt(p, x + dx[i], y + dy[j], z, &t, (dx[i + 1] - dx[i]) / st.width, (dy[j + 1] - dy[j]) / st.height);
    }
}
void csPanel(float x, float y, float w, float h, float z, float a) { slices(img(g_charsel, spr::charsel::slot), x, y, w, h, 13, 13, z, a); }
int onAsc(int px, int py) const {                   // 13 the tick, 14 / 15 the arrows
    if (!ascOpen() || std::fabs(py - kAscY) > 12) return -1;
    return px < 158 ? 13 : px < 212 ? 14 : px > 264 ? 15 : -1;
}
void ascPress(int p) {
    if (p == 13) { sfx::play("UI_CLICK_1", 1, 0.6f); csAsc = !csAsc; g_prefs.put("Ascension Mode Default", csAsc); return; }   // playA(-0.4)
    const int n = csAscLevel + (p == 15 ? 1 : -1);  // CharacterOption.incrementAscensionLevel / decrementAscensionLevel
    if (n < 1 || n > ascMax((PlayerClass)csChosen)) return;
    sfx::play("UI_CLICK_1"); csAscLevel = n;
    g_prefs.put(charstat::key((PlayerClass)csChosen, "LAST_ASCENSION_LEVEL").c_str(), n);
}
// SeedPanel.show / confirm: the port's keyboard (keyboard.inl) under the panel's title; what is typed
// goes through getValidCharacter (upper case, O as 0, anything else dropped) up to SEED_DEFAULT_LENGTH; empty unsets it
void openSeedPanel() {
    sfx::play("UI_CLICK_1");
    const std::string cur = s.nextSeedSet ? sts::seedToString((int64_t)s.nextSeed) : std::string();
    openKeyboard(spr::kSeedPanelText[1], cur, true, [this](const std::string& t) {
    s.nextSeedSet = !t.empty(); s.nextSeed = s.nextSeedSet ? (u64)sts::seedFromString(t) : 0;   // SeedHelper.setSeed
    });
}
void csChoose(int i) {
    csSel = i; sfx::play("UI_CLICK_1", 1, 0.6f);                // CharacterOption: playA(-0.4)
    if (unlocks::charLocked((PlayerClass)i)) { csTip = i; csTipT = 2.5f; return; }
    csTip = -1;
    if (csPicked && csChosen == i) return;
    csPicked = true; csChosen = i; csPortA = 0; csInfoX = -170;
    csAscLevel = std::max(1, std::min(ascMax((PlayerClass)i), charstat::get("LAST_ASCENSION_LEVEL", (PlayerClass)i)));
    csAsc = ascOpen() && g_prefs.get("Ascension Mode Default", 0);
    if (charstat::get("WIN_COUNT", (PlayerClass)i) > 0) ach::unlock("ASCEND_0");   // UnlockTracker.isAscensionUnlocked
    sfx::play(characterDef((PlayerClass)i).heartSound, 1, 1 + rnd(-0.2f, 0.2f)); 
    s.screenShake(50, 0.3f, (PlayerClass)i == PlayerClass::Ironclad);   // doCharSelectScreenSelectEffect: MED, SHORT; the Ironclad's up and down
}
void charSelInput(u32 down, u32 up, u32 held, const touchPosition& tp) {
    if (csTipT > 0) csTipT -= 1.0f / 60;
    const int px = tp.px, py = tp.py;
    if (down & KEY_TOUCH) {
        csPress = -1;
        for (int i = 0; i < 4; i++) if (onCs(i, px, py)) csPress = i;
        if (Screen::onReturn(px, py)) { csPress = 10; s.retPress = true; }
        if (csPicked && Screen::onConfirm(px, py)) { csPress = 11; s.confPress = true; }
        if (csPicked && csTip < 0 && onSeed(px, py)) csPress = 12;
        if (csTip < 0 && onAsc(px, py) >= 0) csPress = onAsc(px, py);
    }
    if (held & KEY_TOUCH) { lastX = px; lastY = py; }
    if ((up & KEY_TOUCH) && csPress >= 0) {
        const int p = csPress; csPress = -1; s.retPress = s.confPress = false;
        if (p < 4 && onCs(p, lastX, lastY)) csChoose(p);
        else if (p == 10 && Screen::onReturn(lastX, lastY)) { sfx::play("UI_CLICK_1"); closeCharSelect(); }
        else if (p == 11 && Screen::onConfirm(lastX, lastY)) play();
        else if (p == 12 && onSeed(lastX, lastY)) openSeedPanel();
        else if (p > 12 && onAsc(lastX, lastY) == p) ascPress(p);
        return;
    }
    if (down & (KEY_DLEFT | KEY_DRIGHT)) { csSel = (csSel + ((down & KEY_DRIGHT) ? 1 : 3)) % 4; sfx::play("UI_HOVER", 1, 0.7f); }
    if (down & KEY_A) { if (csPicked && csSel == csChosen) play(); else csChoose(csSel); }
    else if ((down & KEY_X) && csPicked) openSeedPanel();
    else if ((down & KEY_Y) && ascOpen()) ascPress(13);
    else if ((down & (KEY_L | KEY_R)) && ascOpen()) ascPress(down & KEY_R ? 15 : 14);
    else if (down & KEY_B) { sfx::play("UI_CLICK_1"); closeCharSelect(); }
}
void charSelTop(float z) {
    const float a = csA;
    C2D_DrawRectSolid(-8, 0, z, 416, 240, C(0, 0, 0, (u8)(255 * a)));
    if (!g_charsel) return;
    if (csPicked) {
        csPortA = csPortA > 0.995f ? 1 : ease::follow(csPortA, 1, 12.0f / 60);
        csInfoX = std::fabs(csInfoX) < 0.5f ? 0 : ease::follow(csInfoX, 0, 9.0f / 60);
        C2D_ImageTint pt; C2D_PlainImageTint(&pt, C(255, 255, 255, (u8)(255 * a * csPortA)), 0);
        static const int kPortrait[] = {spr::charsel::portrait_ironclad, spr::charsel::portrait_silent, spr::charsel::portrait_defect, spr::charsel::portrait_watcher};
        C2D_Image pi = img(g_charsel, kPortrait[csChosen < (int)(sizeof kPortrait / sizeof *kPortrait) ? csChosen : 0]);
        stereo::wide(pi, 0, std::floor((240 - pi.subtex->height) / 2.0f), z + 0.001f, &pt);
        // a soft dark wash under the info, so the cream text reads on the painting
        for (int i = 0; i < 24; i++) {
            const float w = 230 - i * 4;
            C2D_DrawRectSolid(-8, 46 + i * 0.5f, z + 0.002f, w + 8, 176 - i, C(0, 0, 0, (u8)(8 * a)));
        }
        const float x = 18 + std::floor(csInfoX), zt = z + 0.004f;
        ringText(F_BANNER, s.mintyName((PlayerClass)csChosen, spr::kCharName[csChosen], false), x - 4, 46, zt, al(kGold, a), 0, kRingBanner);   // bannerNameFont
        C2D_ImageTint it; C2D_PlainImageTint(&it, C(255, 255, 255, (u8)(255 * a)), 0);
        drawCentred(img(g_sheet, spr::ui_heart), x + 6, 94, zt, 0, &it, 0.8f, 0.8f);
        const CharacterDef& cd = characterDef((PlayerClass)csChosen);
        const std::string hp = std::to_string(cd.maxHp);
        ringMid(F_REG, (std::string(spr::kCharOptionText[4]) + hp + "/" + hp).c_str(), x + 17, 94, zt, al(kRed, a), 0, kRingLabel);   // buttonLabelFont, RED_TEXT_COLOR
        drawCentred(img(g_sheet, spr::ui_gold), x + 104, 94, zt, 0, &it, 0.8f, 0.8f);
        ringMid(F_REG, (std::string(spr::kCharOptionText[5]) + std::to_string(cd.gold)).c_str(), x + 115, 94, zt, al(kGold, a), 0, kRingLabel);
        std::string flavor = spr::kCharFlavor[csChosen];                       // " NL " is a line break
        for (size_t p; (p = flavor.find(" NL ")) != std::string::npos;) flavor.replace(p, 4, "\n");
        const float fh = ringWrapped(F_BODY, flavor.c_str(), x, 110, 210, zt + 0.0005f, al(kCream, a), 0, kRingLabel);   // buttonLabelFont at 0.9
        if (const RelicDef* r = findRelicDef(cd.relic)) {        // the starting relic under the flavour (the Defect's runs 4 lines)
            const float ry = std::max(158.0f, std::floor(110 + fh + 6));
            drawCentred(Screen::relicImgL(r), x + 14, ry + 12, zt, 0, &it, 0.55f, 0.55f);
            if (const spr::RelicText* rt = Screen::relicText(r)) {
                ringText(F_BOLD, rt->name, x + 36, ry, zt, al(kGold, a), 0, kRingDark);   // topPanelInfoFont
                const std::string d = relicDescription(r, rt->desc, rt->descCount, ".");
                auto tl = layoutRich(d.c_str(), F_SMALL, 180, kTipText); float lh = ui::lineHeight(F_SMALL) + 1;
                if (ry + 16 + tl.size() * lh > 238) lh = std::max(10.0f, std::floor((238 - ry - 16) / tl.size()));
                drawRuns(tl, F_SMALL, x + 36, ry + 16, lh, zt + 0.0005f, a, 0, true);
            }
        }
    } else {
        stripsTop(z + 0.002f, a, s.buttonsMode || csTip >= 0 ? csSel : -1);
        s.ribbon(spr::kCharSelectText[0], 30, z + 0.01f, a);   // "Choose Your Character": losePowerFont at 1.2, cream
    }
}
void charSelBottom(float z) {
    const float a = csA;
    // opaque: the menu's buttons don't show through. Port: slate, then the chosen character's painting, dimmed, in their colour
    { const u32 hi = al(C(30, 40, 50), a), lo = al(C(8, 11, 16), a); C2D_DrawRectangle(0, 0, z, 320, 240, hi, hi, lo, lo); }
    if (!g_charsel) return;
    if (csPicked) {
        static const int kPt[4] = {spr::charsel::portrait_ironclad, spr::charsel::portrait_silent, spr::charsel::portrait_defect, spr::charsel::portrait_watcher};
        const C2D_Image pi = img(g_charsel, kPt[csChosen]); const float pa = a * csPortA;
        C2D_ImageTint pt; C2D_PlainImageTint(&pt, C(6, 8, 13, (u8)(255 * pa)), 0.62f);
        C2D_DrawImageAt(pi, -60, std::floor((240 - pi.subtex->height) / 2.0f), z + 0.0004f, &pt, 1, 1);
        const u32 c = stColor(csChosen), up = al(c, 0.16f * pa), no = al(c, 0);
        C2D_DrawRectangle(0, 0, z + 0.0006f, 320, 120, up, up, no, no);
        C2D_DrawRectangle(0, 150, z + 0.0006f, 320, 90, C(0, 0, 0, 0), C(0, 0, 0, 0), C(0, 0, 0, (u8)(200 * pa)), C(0, 0, 0, (u8)(200 * pa)));
    }
    static const int kArt[4] = {spr::charsel::ironclad, spr::charsel::silent, spr::charsel::defect, spr::charsel::watcher};
    C2D_Flush(); C2D_SetTintMode(C2D_TintMult);                         // sb.setColor: the art times the colour
    for (int i = 0; i < 4; i++) {
        const bool sel = i == csChosen && csPicked, hov = i == csSel && (s.buttonsMode || csPress == i);
        // CHAR_OPT_HIGHLIGHT: gold, pulsing, behind the selected one; half black behind the rest
        const float ga = 0.25f + (std::cos(csGlowT * 250 * 3.14159f / 180) + 1.25f) / 3.5f;
        C2D_ImageTint ht; C2D_PlainImageTint(&ht, sel ? C(255, 204, 51, (u8)(255 * ga * a)) : C(0, 0, 0, (u8)(128 * a)), 1);
        drawCentred(img(g_charsel, spr::charsel::highlight), csX(i), kCsY, z + 0.003f, 0, &ht, 1, 1);
        C2D_ImageTint bt; const u8 v = sel || hov ? 255 : 191;   // LIGHT_GRAY unless selected or hovered
        C2D_PlainImageTint(&bt, C(v, v, v, (u8)(255 * a)), 1);
        const float k = hov && !sel ? 1.06f : 1;
        const int art = !unlocks::charLocked((PlayerClass)i) ? kArt[i] : spr::charsel::locked;
        drawCentred(img(g_charsel, art), csX(i), kCsY, z + 0.004f, 0, &bt, k, k);
    }
    C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
    if (csPicked) {                                                     // renderInfo's two unlock lines, on one here: TEXT[6], [9]
        const UnlockProgress p = unlocks::progress((PlayerClass)csChosen);
        const bool asc = ascOpen(); const float unY = asc ? s.nextSeedSet ? 99 : 102 : 107, unH = asc ? s.nextSeedSet ? 33 : 28 : 36;   // the save slot's panel
        if (s.nextSeedSet) {                                             // SeedPanel's warning (TEXT[4], 1, 0.3, 0.3): a seeded run unlocks nothing
            csPanel(10, unY, 300, unH, z + 0.002f, a);
            const float wh = ui::wrappedLines(F_SMALL, spr::kSeedPanelText[4], 280) * ui::lineHeight(F_SMALL);
            ui::drawWrapped(F_SMALL, spr::kSeedPanelText[4], 20, std::floor(unY + (unH - wh) / 2), 280, z + 0.004f, C(255, 110, 110, (u8)(255 * a)), 1, false);
        } else if (p.level < kUnlockLevels) {
            csPanel(10, unY, 300, unH, z + 0.002f, a);
            const float ty = unY + (asc ? 4 : 7), by = unY + unH - (asc ? 10 : 12);
            shadowed(F_SMALL, (std::to_string(kUnlockLevels - p.level) + spr::kCharOptionText[6]).c_str(), 24, ty, z + 0.004f, al(kCream, a));
            shadowed(F_SMALL, (std::to_string(p.progress) + "/" + std::to_string(p.cost) + spr::kCharOptionText[9]).c_str(), 296, ty, z + 0.004f, al(kCream, a), 2);
            C2D_DrawRectSolid(23, by - 1, z + 0.003f, 274, 6, C(0, 0, 0, (u8)(150 * a)));
            stPair(24, by, 272.0f * std::min(1.0f, p.progress / (float)std::max(1, p.cost)) * csPortA, 4, z + 0.0032f, a, C(255, 222, 120), C(196, 146, 50));
        }
    }
    if (csTip > 0 && csTipT > 0) {                                       // the locked one's tip (renderGenericTip)
        static const int kWhy[4] = {0, 1, 3, 10};                       // Silent: one run; Defect: a Silent run; Watcher
        const float ta = a * std::min(1.0f, csTipT / 0.3f);
        const char* why = spr::kCharOptionText[kWhy[csTip]];             // the box sized to its lines, clear of the ribbons
        const float lh = ui::lineHeight(F_SMALL), bh = 22 + ui::wrappedLines(F_SMALL, why, 264) * lh + 5;
        csPanel(14, 106, 292, bh + 8, z + 0.005f, ta);
        ringText(F_BOLD, spr::kCharOptionText[0], 28, 113, z + 0.006f, al(kGold, ta), 0, kRingDark);   // tipHeaderFont
        ui::drawWrapped(F_SMALL, why, 28, 130, 264, z + 0.006f, al(kCream, ta), 0, false);
    } else if (!csPicked) {
        shadowedMid(F_BODY, tr("Tap a character"), 160, 124, z + 0.004f, al(C(160, 160, 160), a), 1);
    } else {                                                             // renderAscensionMode, renderSeedSettings
        const float kSeedY = seedY();
        if (ascOpen()) {
            csPanel(10, 133, 300, csAsc ? 47 : 27, z + 0.002f, a);
            float x = s.buttonsMode ? 38 : 24; C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
            if (s.buttonsMode) C2D_DrawImageAt(img(g_sheet, spr::btn_y), 20, kAscY - 7, z + 0.004f, &t, 1, 1);
            C2D_Image box = img(g_sheet, spr::ui_checkbox);
            C2D_DrawImageAt(box, x, kAscY - box.subtex->height / 2.0f, z + 0.004f, &t, 1, 1);
            if (csAsc) C2D_DrawImageAt(img(g_sheet, spr::ui_tick), x + 1, kAscY - box.subtex->height / 2.0f - 1, z + 0.005f, &t, 1, 1);
            ringMid(F_REG, spr::kCharSelectText[6], x + box.subtex->width + 5, kAscY, z + 0.004f, al(csPress == 13 ? C(127, 255, 0) : kGold, a), 0, kRingLabel);   // GREEN hovered, GOLD
            ringMid(F_REG, (spr::kCharSelectText[7] + std::to_string(csAscLevel)).c_str(), 238, kAscY, z + 0.004f, al(modui::minty(modui::M_ALWAYS) && csAscLevel >= ascMax((PlayerClass)csChosen) ? C(250, 128, 114) : C(135, 206, 235), a), 1, kRingLabel);   // BLUE_TEXT_COLOR
            for (int k = 0; k < 2; k++) {                                 // CF_LEFT_ARROW / CF_RIGHT_ARROW; dim at the end of the range (port)
                const bool can = k ? csAscLevel < ascMax((PlayerClass)csChosen) : csAscLevel > 1;
                C2D_ImageTint at; C2D_PlainImageTint(&at, C(0, 0, 0, (u8)(255 * a)), can ? (csPress == 14 + k ? 0 : 0.2f) : 0.65f);
                drawCentred(img(g_charsel, k ? spr::charsel::right : spr::charsel::left), k ? 286 : 190, kAscY, z + 0.004f, 0, &at, 1, 1);
            }
            if (csAsc) { const char* d = spr::kAscText[csAscLevel - 1];   // smallDialogOptionFont, cream: what the level adds
                ui::drawWrapped(textWidth(F_SMALL, d) <= 280 * 2 ? F_SMALL : F_CARD, d, 18, kAscY + 9, 284, z + 0.004f, al(kCream, a), 1, false); }
        }
        const u32 col = csPress == 12 ? C(127, 255, 0) : kGold;         // GOLD_COLOR; GREEN_TEXT_COLOR under the stylus
        const std::string sd = s.nextSeedSet ? sts::seedToString((int64_t)s.nextSeed) : std::string();
        const char* label = !s.nextSeedSet ? spr::kCharSelectText[13] : ascOpen() ? "" : spr::kCharSelectText[10];   // the short pill: the seed alone
        const float gl = s.buttonsMode ? 16 : 0, room = (ascOpen() ? 114 : 184) - 22 - gl;
        ui::Font f = F_SMALL; for (ui::Font g : {F_REG, F_BODY}) if (textWidth(g, label) + textWidth(g, sd.c_str()) <= room) { f = g; break; }
        const float lw = textWidth(f, label), sw = sd.empty() ? 0 : textWidth(f, sd.c_str());
        // Take All's pill: its lit one under the stylus or with a seed set
        const float bw = std::max(110.0f, gl + lw + sw + 26);
        slices(img(g_charsel, csPress == 12 || s.nextSeedSet ? spr::charsel::pill_lit : spr::charsel::pill), std::floor(160 - bw / 2), kSeedY - 13, bw, 27, 20, 13, z + 0.002f, a);
        float x = std::floor(160 - (gl + lw + sw) / 2);
        if (s.buttonsMode) {                                             // controller mode: its button before the line
            C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
            C2D_DrawImageAt(img(g_sheet, spr::btn_x), x, kSeedY - 7, z + 0.004f, &t, 1, 1);
        }
        x += gl;
        ringMid(f, label, x, kSeedY, z + 0.004f, al(col, a), 0, kRingDark);
        if (!sd.empty()) ringMid(f, sd.c_str(), x + lw, kSeedY, z + 0.004f, al(kCream, a), 0, kRingDark);
    }
    s.returnButton(z + 0.01f, spr::kCharSelectText[5], 0, state != CHARSEL);              // Back (slides out as the screen closes)
    if (csPicked) s.confirmButton(z + 0.01f, spr::kCharSelectText[1], state != CHARSEL);   // Embark
}

// ---- the statistics
// StatsScreen's sections in its order, a tab each along the touch screen (port: the original scrolls one long page):
// Overall Statistics (CharStat(allChars)), Achievements, then each character's renderStatScreen. The headings and the
// lines are the original's: Overall has info and info2 side by side on the top screen, over the characters compared; a
// character has info over its art there and info2 on the touch screen. Port: the art, the victories against the deaths
// as a bar, the last runs kept, and the numbers counting up as they come in.
//
// Achievements (AchievementGrid): five to a row, as the original lays them, each its art (locked ones at
// LOCKED_COLOR's 0.8 alpha); the grid scrolls by drag or the D-pad. A tapped one takes the top screen (the
// hover tip's title and line, larger); a hidden one still locked shows NAMES[26] / TEXT[26].
float statsA = 0; int statsCls = -2, statsPress = -9;      // the fade; the tab: -2 overall, -1 the achievements, a class; the tab held, -9 none
int achSel = -1, achDragY = -1, achTapX = 0, achTapY = 0; float achScroll = 0, achVel = 0, achDragS = 0; bool achMoved = false;
static constexpr float kAchX0 = 44, kAchDX = 58, kAchY0 = 64, kAchDY = 56, kAchK = 0.72f;
static int achCount() { return (int)(sizeof spr::kAchItems / sizeof spr::kAchItems[0]); }
static float achMax() { return std::max(0.0f, kAchY0 + ((achCount() + 4) / 5 - 1) * kAchDY + 30 - 200); }
int achAt(int px, int py) const {
    if (py < 34 || py > 202 || Screen::overRet(px, py)) return -1;
    for (int i = 0; i < achCount(); i++)
        if (std::fabs(px - (kAchX0 + (i % 5) * kAchDX)) < 26 && std::fabs(py - (kAchY0 + (i / 5) * kAchDY - achScroll)) < 26) return i;
    return -1;
}
void achShow(int i) {                              // keep the picked one inside the grid's window
    const float y = kAchY0 + (i / 5) * kAchDY - achScroll;
    if (y < 60) achScroll = std::max(0.0f, achScroll - (60 - y));
    if (y > 176) achScroll = std::min(achMax(), achScroll + (y - 176));
}
static constexpr int kStTabs = kClassCount + 2; static constexpr float kStTabH = 35;
static float stTabX(int cls) { return (cls + 2.5f) * 320.0f / kStTabs; }
static int stTabAt(int px, int py) { return py < kStTabH ? std::min(kStTabs - 1, px * kStTabs / 320) - 2 : -9; }
static constexpr float kStRowY = 41, kStRowH = 36;          // the overall page's row a character
static int stRowAt(int px, int py) { const int i = (int)std::floor((py - kStRowY) / kStRowH); return py >= kStRowY && i < kClassCount && !Screen::overRet(px, py) ? i : -9; }
int stRow = -9; float stT = 1; std::vector<RunHeader> stRuns;   // the row held; the page's age; the profile's kept runs, newest first
void openStats() {
    state = STATS; statsA = 0; statsCls = -2; statsPress = stRow = -9; achSel = -1; achScroll = achVel = 0; stT = 0; s.retX = -400 * Screen::kRetK;
    if (!g_charsel) g_charsel = C2D_SpriteSheetLoad("romfs:/gfx/charsel.t3x");
    stRuns = listRuns(Screen::histFile(Screen::saveSlot()).c_str());
    for (int c = 0; c <= kClassCount; c++) { const int k = c == kClassCount ? -1 : c; stMet[c] = stCards(k); stOpen[c] = stUnlocked(false, k); }
    stMetR = stRelics(); stOpenR = stUnlocked(true, -1); stFill(0);
}
void statsBack() { sfx::play("UI_CLICK_1"); sfx::playVar("DECK_CLOSE", 0.1f); openPanels(1); compA = 1; }     // MenuPanelScreen.refresh: its panels again
void statsGo(int cls) {
    if (cls == statsCls) return;
    statsCls = cls; stT = 0; stFill(0); sfx::play("UI_CLICK_1"); achSel = -1; achScroll = achVel = 0;
}
void statsStep(int d) { statsGo((statsCls + 2 + d + kStTabs) % kStTabs - 2); }
void statsInput(u32 down, u32 up, u32 held, const touchPosition& tp) {
    const bool achPage = statsCls == -1;
    if (down & KEY_TOUCH) {
        lastX = tp.px; lastY = tp.py;
        if (Screen::onReturn(tp.px, tp.py)) s.retPress = true;
        else if ((statsPress = stTabAt(tp.px, tp.py)) > -9) {}
        else if (statsCls == -2) stRow = stRowAt(tp.px, tp.py);
        else if (achPage) { achDragY = tp.py; achDragS = achScroll; achTapX = tp.px; achTapY = tp.py; achMoved = false; achVel = 0; }
    }
    if (held & KEY_TOUCH) {
        if (achDragY >= 0) {
            if (std::abs(tp.py - achTapY) > 6) achMoved = true;
            if (achMoved) { const float ns = std::max(0.0f, std::min(achMax(), achDragS - (tp.py - achDragY))); achVel = (ns - achScroll) * 60; achScroll = ns; }
        }
        lastX = tp.px; lastY = tp.py;
    }
    if (up & KEY_TOUCH) {
        if (achDragY >= 0 && !achMoved) { const int i = achAt(achTapX, achTapY); if (i >= 0) { achSel = achSel == i ? -1 : i; sfx::play("UI_CLICK_1"); } }
        achDragY = -1;
        const int tab = statsPress, row = stRow; statsPress = stRow = -9;
        if (tab > -9 && stTabAt(lastX, lastY) == tab) { statsGo(tab); return; }
        if (row >= 0 && stRowAt(lastX, lastY) == row) { statsGo(row); return; }
        if (s.retPress) { s.retPress = false; if (Screen::onReturn(lastX, lastY)) statsBack(); return; }
    }
    if (achPage && (down & (KEY_DLEFT | KEY_DRIGHT | KEY_DUP | KEY_DDOWN))) {   // the D-pad walks the grid
        int i = achSel < 0 ? 0 : achSel;
        if (achSel >= 0) {
            if (down & KEY_DLEFT) i = i % 5 ? i - 1 : i;
            if (down & KEY_DRIGHT) i = i % 5 < 4 && i + 1 < achCount() ? i + 1 : i;
            if (down & KEY_DUP) i = i >= 5 ? i - 5 : i;
            if (down & KEY_DDOWN) i = i + 5 < achCount() ? i + 5 : i;
        }
        if (i != achSel) sfx::play("UI_HOVER");
        achSel = i; achShow(i);
    } else {
        if (down & KEY_DLEFT) statsStep(-1);
        if (down & KEY_DRIGHT) statsStep(1);
    }
    if (down & KEY_L) statsStep(-1);
    if (down & KEY_R) statsStep(1);
    if (down & KEY_B) { if (achPage && achSel >= 0) { achSel = -1; return; } statsBack(); }
}

static std::string statTime(int t) { char b[32]; std::snprintf(b, sizeof b, "%01d:%02d:%02d", t / 3600, t / 60 % 60, t % 60); return b; }
static std::string stripY(const char* s) {               // the #y / #r colour marks dropped
    std::string r = s; for (size_t p; (p = r.find('#')) != std::string::npos && p + 1 < r.size();) r.erase(p, 2); return r; }
static int statSum(const char* k) { int n = 0; for (int c = 0; c < kClassCount; c++) n += charstat::get(k, (PlayerClass)c); return n; }
static int statFastest() { int f = 0; for (int c = 0; c < kClassCount; c++) { int t = charstat::get("FAST_VICTORY", (PlayerClass)c); if (t && (!f || t < f)) f = t; } return f; }
bool statsUnlocked() { return statSum("BOSS_KILL") > 0 || statSum("LOSE_COUNT") > 0; }   // StatsScreen.statScreenUnlocked
// FontHelper.renderSmartText on one line: a word's "#y" and the like colour it, the rest is cream. Returns its width.
static float stSmart(ui::Font f, const std::string& t, float x, float y, float z, float a, bool draw = true) {
    const float x0 = x, sp = ui::textWidth(f, "n n") - ui::textWidth(f, "nn");
    for (size_t i = 0; i < t.size();) {
        if (t[i] == ' ') { x += sp; i++; continue; }
        const size_t e = std::min(t.size(), t.find(' ', i)); std::string w = t.substr(i, e - i); i = e; u32 c = kCream;
        if (w.size() > 1 && w[0] == '#') { c = w[1] == 'y' ? kGold : w[1] == 'r' ? C(255, 102, 102) : w[1] == 'g' ? C(127, 255, 0) : w[1] == 'b' ? C(135, 206, 235) : C(238, 130, 238); w = w.substr(2); }
        if (draw) shadowedMid(f, w.c_str(), x, y, z, al(c, a));
        x += ui::textWidth(f, w.c_str());
    }
    return x - x0;
}
static std::string stHMSM(int t) {                          // CharStat.formatHMSM: "#y87h #y48m #y20s", no hours: "#y48m #y20s"
    char b[48]; const int h = t / 3600, m = t / 60 % 60, sec = t % 60;
    if (h > 0) std::snprintf(b, sizeof b, spr::kCharStatText[26], h, m, sec); else std::snprintf(b, sizeof b, spr::kCharStatText[27], m, sec);
    return b;
}
// The counts of info2: CardLibrary's and RelicLibrary's cards and relics met so far, and the unlock bundles' items open
struct StCount { int n = 0, of = 0; std::string str() const { return std::to_string(n) + "/" + std::to_string(of); } };
StCount stCards(int cls) const {                            // -1: every colour
    StCount r; static constexpr CardColor k[4] = {CardColor::Red, CardColor::Green, CardColor::Blue, CardColor::Purple};
    for (int i = 0; i < kCardLibraryOrderCount; i++) { const CardDef& d = kCardDefs[kCardLibraryOrder[i]]; if (cls < 0 || d.color == k[cls]) { r.of++; r.n += seen::has('C', d.id); } }
    return r;
}
StCount stRelics() const { StCount r; for (int i = 0; i < kRelicDefCount; i++) if (relicShown(kRelicDefs[i])) { r.of++; r.n += seen::has('R', kRelicDefs[i].id); } return r; }
static StCount stUnlocked(bool relic, int cls) {
    StCount r;
    for (int c = 0; c < kClassCount; c++) if (cls < 0 || c == cls) for (int l = 0; l < kUnlockLevels; l++) if (const UnlockItem* u = unlockBundle((PlayerClass)c, l))
        for (int i = 0; i < kUnlockBundleSize; i++) if (u[i].relic == relic) { r.of++; r.n += !(relic ? isRelicLocked(u[i].id) : isCardLocked(u[i].id)); }
    return r;
}
std::vector<std::string> stInfo[kClassCount + 1][2];        // each section's info and info2
StCount stMet[kClassCount + 1], stOpen[kClassCount + 1], stMetR, stOpenR;
void stFill(float grow) {                                   // grow: how far the stop in view has counted up
    const char* const* T = spr::kCharStatText; float g1 = 1;
    auto up = [&](int n) { return (int)std::lround(n * g1); };
    auto num = [&](int n) { return std::to_string(up(n)); };
    auto of = [&](StCount k) { k.n = up(k.n); return k.str(); };
    for (int c = 0; c <= kClassCount; c++) {
        auto &l = stInfo[c][0], &r = stInfo[c][1]; l.clear(); r.clear();
        g1 = grow;
        if (c == kClassCount) {                             // CharStat(ArrayList): all of them
            l = {T[0] + stHMSM(up(statSum("PLAYTIME"))), T[1] + num(statSum("WIN_COUNT")), T[2] + num(statSum("LOSE_COUNT")), T[3] + num(statSum("TOTAL_FLOORS")),
                 T[4] + num(statSum("BOSS_KILL")), T[5] + num(statSum("ENEMY_KILL"))};
            r = {T[7] + of(stMet[c]), T[8] + of(stOpen[c]), T[9] + of(stMetR), T[10] + of(stOpenR)};
            if (const int f = statFastest()) r.push_back(T[13] + stHMSM(f));
            continue;
        }
        auto g = [&](const char* k) { return charstat::get(k, (PlayerClass)c); };
        l = {T[0] + stHMSM(up(g("PLAYTIME"))), T[7] + of(stMet[c]), T[8] + of(stOpen[c])};
        if (g("FAST_VICTORY") > 0) l.push_back(T[13] + stHMSM(g("FAST_VICTORY")));
        l.push_back(T[23] + num(g("HIGHEST_SCORE")));
        if (g("BEST_WIN_STREAK") > 0) l.push_back(T[22] + num(g("BEST_WIN_STREAK")));
        r = {T[17] + num(g("WIN_COUNT")), T[18] + num(g("LOSE_COUNT")), T[19] + num(g("TOTAL_FLOORS")), T[20] + num(g("BOSS_KILL")), T[21] + num(g("ENEMY_KILL"))};
    }
}
static u32 stColor(int cls) { static const u32 k[4] = {C(255, 102, 102), C(127, 255, 0), C(135, 206, 235), C(238, 130, 238)}; return cls < 0 ? kGold : k[cls & 3]; }   // #r #g #b #p
float stGrow() const { return ease::pow3Out(std::min(1.0f, stT / 0.7f)); }
static std::string stRate(int w, int l) { return w + l ? std::to_string((int)std::lround(100.0 * w / (w + l))) + "%" : "-"; }
void stBox(float x, float y, float w, float h, float z, float a, u32 accent, bool hot = false) {   // a tile: lit from above, its colour down the left edge
    const u32 hi = al(hot ? C(74, 86, 98) : C(50, 60, 70), a), lo = al(hot ? C(48, 58, 68) : C(28, 35, 42), a);
    C2D_DrawRectangle(x, y, z, w, h, hi, hi, lo, lo);
    C2D_DrawRectSolid(x, y, z + 0.0002f, w, 1, C(255, 255, 255, (u8)(34 * a)));
    C2D_DrawRectSolid(x, y + h - 1, z + 0.0002f, w, 1, C(0, 0, 0, (u8)(110 * a)));
    C2D_DrawRectSolid(x, y, z + 0.0003f, 2, h, al(accent, a));
}
void stPair(float x, float y, float w, float h, float z, float a, u32 c0, u32 c1) { if (w > 0) C2D_DrawRectangle(x, y, z, w, h, al(c0, a), al(c0, a), al(c1, a), al(c1, a)); }
void stBarOf(float x, float y, float w, float z, float a, int win, int loss, float grow) {   // victories against deaths
    C2D_DrawRectSolid(x, y, z, w, 8, C(0, 0, 0, (u8)(170 * a)));
    const int n = win + loss; if (!n) return;
    const float g = (w - 2) * grow, gw = std::floor(g * win / n + 0.5f);
    stPair(x + 1, y + 1, gw, 6, z + 0.0001f, a, C(142, 222, 104), C(84, 160, 60)); stPair(x + 1 + gw, y + 1, g - gw, 6, z + 0.0001f, a, C(214, 92, 80), C(150, 48, 44));
}
void stRecent(int cls, float x1, float y, float z, float a) {   // the last ten, the newest on the right: green a victory
    int i = 0;
    for (auto& r : stRuns) {
        if (cls >= 0 && r.cls != cls) continue;
        const float bx = x1 - 10 - i * 13.0f; if (++i > 10) { i = 10; break; }
        C2D_DrawRectSolid(bx - 1, y - 6, z, 12, 12, C(0, 0, 0, (u8)(180 * a)));
        stPair(bx, y - 5, 10, 10, z + 0.0001f, a, r.victory ? C(142, 222, 104) : C(214, 92, 80), r.victory ? C(84, 160, 60) : C(150, 48, 44));
    }
    if (i) shadowedMid(F_DESC, tr("Recent Runs"), x1 - i * 13.0f - 4, y, z, al(C(166, 172, 178), a), 2);
}
void achTop(float z, float a) {                           // the picked achievement, its tip at the top screen's size
    const auto& it = spr::kAchItems[achSel];
    const bool got = ach::has(it.key), hide = it.hidden && !got;
    if (g_ach) {
        C2D_ImageTint t; C2D_AlphaImageTint(&t, (got ? 1 : 0.8f) * a);
        static C2D_SpriteSheet big = nullptr; static int bigOf = -1;       // romfs/ach/<index>.t3x: both at 96 px, the picked one's
        if (bigOf != achSel) {
            if (big) g_cardArtFree.push_back(big);
            char path[32]; std::snprintf(path, sizeof path, "romfs:/ach/%02d.t3x", achSel); big = C2D_SpriteSheetLoad(path); bigOf = achSel;
        }
        if (big) C2D_DrawImageAt(C2D_SpriteSheetGetImage(big, got ? 1 : 0), 152, 36, z + 0.003f, &t, 1, 1);
    }
    ringMid(F_BIG, hide ? spr::kAchHiddenName : it.name, 200, 150, z + 0.003f, al(kGold, a), 1, kRingDark);   // as a tip: tipHeaderFont
    ui::drawWrapped(F_BODY, hide ? spr::kAchHiddenText : it.desc, 51, 169, 300, z + 0.0025f, C(0, 0, 0, (u8)(64 * a)), 1, false);   // tipBodyFont: a shadow, no border
    ui::drawWrapped(F_BODY, hide ? spr::kAchHiddenText : it.desc, 50, 168, 300, z + 0.003f, al(kCream, a), 1, false);
}
void statsTop(float z) {
    const float a = statsA, z2 = z + 0.003f; const int c = statsCls;
    if (state == STATS && stT < 1) { stT += 1.0f / 60; stFill(stGrow()); }
    C2D_DrawRectSolid(-8, 0, z, 416, 240, C(0, 0, 0, (u8)((c < 0 ? 246 : 255) * a)));
    if (c == -1) {
        if (achSel >= 0) { achTop(z, a); return; }
        ringMid(F_LABEL, stripY(spr::kStatsScreenNames[1]).c_str(), 200, 70, z2, al(kGold, a), 1, kRingDark);
        const int n = ach::count(), all = achCount();       // how far along (port)
        ringMid(ui::F_BANNER, (std::to_string((int)std::lround(n * stGrow())) + " / " + std::to_string(all)).c_str(), 200, 110, z2, al(kCream, a), 1, kRingDark);
        C2D_DrawRectSolid(80, 138, z2, 240, 12, C(0, 0, 0, 0)); C2D_DrawRectSolid(80, 138, z2, 240, 12, C(255, 255, 255, (u8)(26 * a)));
        stPair(81, 139, 238.0f * n / all * stGrow(), 10, z2 + 0.0002f, a, C(255, 222, 120), C(196, 146, 50));
        return;
    }
    if (c < 0) {                                            // Overall: info and info2 side by side
        const float x = 26, x2 = 214;
        withRing(kRingDark, [&] {
            stSmart(F_LABEL, spr::kStatsScreenNames[0], x, 28, z2, a);
            for (int k = 0; k < 2; k++) {
                ui::Font f = F_REG; for (auto& s2 : stInfo[kClassCount][k]) if (stSmart(f, s2, 0, 0, 0, 0, false) > 180) f = F_BODY;
                for (size_t i = 0; i < stInfo[kClassCount][k].size(); i++) stSmart(f, stInfo[kClassCount][k][i], k ? x2 : x, 76 + i * 25.0f, z2, a);
            }
        });
        stBarOf(x, 46, 348, z2, a, statSum("WIN_COUNT"), statSum("LOSE_COUNT"), stGrow()); stRecent(-1, 374, 28, z2, a);
        return;
    }
    const float in = ease::pow2Out(std::min(1.0f, stT / 0.35f));   // the select screen's art, dark on the left under the words
    C2D_ImageTint pt; C2D_AlphaImageTint(&pt, a * (0.35f + 0.65f * in));
    stereo::wide(img(g_charsel, spr::charsel::portrait_ironclad + c), std::floor(8 * (1 - in)), -5, z + 0.001f, &pt);
    const u32 d1 = C(0, 0, 0, (u8)(225 * a)), d2 = C(0, 0, 0, (u8)(170 * a)), d3 = C(0, 0, 0, 0);
    C2D_DrawRectangle(-8, 0, z + 0.002f, 178, 240, d1, d2, d1, d2); C2D_DrawRectangle(170, 0, z + 0.002f, 120, 240, d2, d3, d2, d3);
    withRing(kRingDark, [&] {
        stSmart(ui::F_BANNER, spr::kStatsScreenNames[2 + c], 16, 32, z2, a);
        for (size_t i = 0; i < stInfo[c][0].size(); i++) stSmart(F_REG, stInfo[c][0][i], 16, 82 + i * 25.0f, z2, a);
    });
    stBarOf(16, 54, 196, z2, a, charstat::get("WIN_COUNT", (PlayerClass)c), charstat::get("LOSE_COUNT", (PlayerClass)c), stGrow());
}
void achBottom(float z, float a) {
    if (achDragY < 0 && std::fabs(achVel) > 1) {          // the fling after a drag
        achScroll = std::max(0.0f, std::min(achMax(), achScroll + achVel / 60)); achVel *= 0.9f;
    }
    for (int i = 0; i < achCount(); i++) {
        const float x = kAchX0 + (i % 5) * kAchDX, y = kAchY0 + (i / 5) * kAchDY - achScroll;
        if (y < 10 || y > 262) continue;
        const bool got = ach::has(spr::kAchItems[i].key);
        const float k = kAchK * (i == achSel ? 1.1f : 1);  // the hover's 1.1
        if (i == achSel) s.rewardHalo(x, y, a, kGold);
        C2D_ImageTint t; C2D_AlphaImageTint(&t, (got ? 1 : 0.8f) * a);
        if (g_ach) C2D_DrawImageAtRotated(img(g_ach, i * 2 + (got ? 1 : 0)), x, y, z + 0.004f, 0, &t, k, k);
    }
}
void statsTabs(float z, float a) {                          // over the page (the grid passes under)
    C2D_DrawRectSolid(0, 0, z, 320, kStTabH, C(14, 17, 22, (u8)(255 * a)));
    const float tw = 320.0f / kStTabs;
    for (int c = -2; c < kClassCount; c++) {
        const bool on = c == statsCls; const float cx = stTabX(c), cy = 17, k = statsPress == c ? 0.92f : 1; const u32 col = stColor(c);
        if (on) {
            const u32 g0 = al(col, 0), g1 = al(col, a * 0.32f);
            C2D_DrawRectangle(cx - tw / 2, 0, z + 0.0002f, tw, kStTabH, g0, g0, g1, g1); C2D_DrawRectSolid(cx - tw / 2, kStTabH - 3, z + 0.0004f, tw, 3, al(col, a));
        }
        const float ia = a * (on ? 1  : 0.6f);
        C2D_ImageTint t; C2D_AlphaImageTint(&t, ia);
        if (c == -2) {                                      // three bars
            static const float h[3] = {9, 19, 14};
            for (int i = 0; i < 3; i++) C2D_DrawRectSolid(cx - 11 + i * 8, cy + 9 - h[i] * k, z + 0.001f, 6, h[i] * k, al(kGold, ia));
        } else if (c == -1) { if (g_ach) C2D_DrawImageAtRotated(img(g_ach, ach::index("ETERNAL_ONE") * 2 + 1), cx, cy - 1, z + 0.001f, 0, &t, 0.4f * k, 0.4f * k); }
        else C2D_DrawImageAtRotated(img(g_charsel, spr::charsel::ironclad + c), cx, cy - 1, z + 0.001f, 0, &t, 0.48f * k, 0.48f * k);
    }
    C2D_DrawRectSolid(0, kStTabH, z + 0.0002f, 320, 1, al(stColor(statsCls), a * 0.7f));
}
void statsBottom(float z) {
    const float a = statsA, z2 = z + 0.003f;
    C2D_DrawRectSolid(0, 0, z, 320, 240, C(0, 0, 0, (u8)(255 * a)));   // opaque: the menu's buttons don't show through
    { const u32 g0 = C(20, 25, 31, (u8)(255 * a)), g1 = C(6, 8, 10, (u8)(255 * a)); C2D_DrawRectangle(0, 0, z + 0.0005f, 320, 240, g0, g0, g1, g1); }
    statsTabs(z + 0.006f, a);
    if (statsCls == -1) achBottom(z, a);
    else if (statsCls < 0) for (int c = 0; c < kClassCount; c++) {   // the characters side by side (port); a tap opens one's page
        const float y = kStRowY + c * kStRowH, h = kStRowH - 3; const int w = charstat::get("WIN_COUNT", (PlayerClass)c), l = charstat::get("LOSE_COUNT", (PlayerClass)c);
        stBox(8, y, 304, h, z2, a, stColor(c), stRow == c);
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAtRotated(img(g_charsel, spr::charsel::ironclad + c), 28, y + h / 2, z2 + 0.001f, 0, &t, 0.46f, 0.46f);
        shadowedMid(F_BODY, stripY(spr::kStatsScreenNames[2 + c]).c_str(), 49, y + 11, z2 + 0.001f, al(stColor(c), a));
        char rec[64]; std::snprintf(rec, sizeof rec, w + l ? tr("%d won, %d lost") : tr("No runs yet"), w, l);
        shadowedMid(F_DESC, rec, 262, y + 11, z2 + 0.001f, al(C(166, 172, 178), a), 2);
        stBarOf(49, y + 20, 213, z2 + 0.001f, a, w, l, stGrow());
        shadowedMid(F_BOLD, stRate(w, l).c_str(), 304, y + h / 2, z2 + 0.001f, al(w + l ? kCream : C(166, 172, 178), a), 2);
    } else {                                                // info2, a line a row
        for (size_t i = 0; i < stInfo[statsCls][1].size(); i++) {
            const float u = ease::pow2Out(std::max(0.0f, std::min(1.0f, (stT - i * 0.04f) / 0.25f))), y = 41 + i * 28.0f + std::floor(6 * (1 - u) + 0.5f);
            stBox(8, y, 304, 25, z2, a * u, stColor(statsCls)); stSmart(F_REG, stInfo[statsCls][1][i], 20, y + 13, z2 + 0.001f, a * u);
        }
        stRecent(statsCls, 310, 218, z2, a);
    }
    if (state == STATS || state == MENU) s.returnButton(z + 0.01f, spr::kStatsScreenText[0], 0, state != STATS);
}
