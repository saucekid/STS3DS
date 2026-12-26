// InputSettingsScreen, inside HomeUi (included by home.inl): what each button does, and which button does it. Pick an
// action, then press the button for it: the two swap, so nothing is left without one. Kept with the profile's prefs
// (keymap, proto.cpp); the prompts everywhere show the button chosen. START and the D-pad keep their places.
// The game's folder and rows (inputPaneBg2 / inputPaneFg / inputCell2) with its two tabs, on the touch screen.
float inA = 0; int inSel = 0, inWait = -1, inPress = -1; float inT = 0; bool inReset = false;
static constexpr float kInY = 48, kInDY = 22, kInX = 16;
static const char* inLabel(int i) {
    const char* const k[keymap::N] = {spr::kInputText[7], spr::kInputText[8], tr("Potions, deck and map"), tr("Look at enemies / Options"), tr("Inspect a card / Previous"), tr("Next / View upgrade"), tr("Proceed / End Turn")};
    return k[i];
}
static float inRetDy() { return Screen::kOptRetDy - Screen::kOptY; }
static bool onReset(int px, int py) { return px >= 184 && py >= 218; }
static bool onGameTab(int px, int py) { return px < 108 && py < 20; }
static int inRowAt(int px, int py) { const int i = (int)std::floor((py - kInY) / kInDY); return px >= kInX && px < 304 && py >= kInY && i < keymap::N ? i : -1; }
void openInput() { state = INPUT; inA = 0; inSel = 0; inWait = inPress = -1; s.retX = -400 * Screen::kRetK; s.retPress = false; inReset = false; }
void inBack() { sfx::play("UI_CLICK_1"); openPanels(3); compA = 1; }
void inGame() { openPanels(3); compA = 1; s.openSettings(); s.st.fromMenu = true; }      // the Game Settings tab
void inInput(u32 down, u32 up, u32 held, const touchPosition& tp) {
    if (inWait >= 0) {                                               // the next button, as pressed (not as mapped)
        if (down & (KEY_TOUCH | KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT)) { inWait = -1; sfx::play("UI_CLICK_2"); lastX = lastY = -1; return; }
        for (int i = 0; i < keymap::N; i++) if (keymap::raw & keymap::kKey[i]) { keymap::assign(inWait, i); inWait = -1; sfx::play("UI_CLICK_1"); return; }
        return;
    }
    if (down & KEY_TOUCH) {
        inPress = -1; lastX = tp.px; lastY = tp.py;
        if (onGameTab(tp.px, tp.py)) { inGame(); return; }
        if (Screen::onReturn(tp.px, tp.py, inRetDy())) s.retPress = true; else if (onReset(tp.px, tp.py)) inReset = true; else inPress = inRowAt(tp.px, tp.py);
    } else if (held & KEY_TOUCH) { lastX = tp.px; lastY = tp.py; }
    if (up & KEY_TOUCH) {
        const bool r = s.retPress, c = inReset; const int p = inPress; s.retPress = inReset = false; inPress = -1;
        if (r && Screen::onReturn(lastX, lastY, inRetDy())) { inBack(); return; }
        if (c && onReset(lastX, lastY)) { keymap::reset(); sfx::play("UI_CLICK_1"); return; }
        if (p >= 0 && inRowAt(lastX, lastY) == p) { inSel = inWait = p; inT = 0; sfx::play("UI_CLICK_1"); return; }
    }
    if (down & KEY_DUP) { inSel = (inSel + keymap::N) % (keymap::N + 1); sfx::play("UI_HOVER"); }
    if (down & KEY_DDOWN) { inSel = (inSel + 1) % (keymap::N + 1); sfx::play("UI_HOVER"); }
    if (down & KEY_L) { inGame(); return; }                          // pageLeftViewDeck
    if ((down & KEY_A) && inSel == keymap::N) { keymap::reset(); sfx::play("UI_CLICK_1"); }
    else if (down & KEY_A) { inWait = inSel; inT = 0; sfx::play("UI_CLICK_1"); }
    else if (down & KEY_B) inBack();
}
void inTop(float z) {
    const float a = inA;
    C2D_DrawRectSolid(-8, 0, z, 416, 240, C(8, 10, 14, (u8)(255 * a)));
    panelTop(2, z + 0.001f, a); C2D_DrawRectSolid(-8, 0, z + 0.004f, 416, 240, C(0, 0, 0, (u8)(110 * a)));
    s.ribbon(spr::kMenuPanelsText[30], 40, z + 0.006f, a);
    if (inWait >= 0) {
        shadowedMid(F_BODY, inLabel(inWait), 200, 104, z + 0.006f, al(kGold, a), 1);
        ringMid(F_LABEL, tr("Press a button"), 200, 130, z + 0.006f, al(kCream, a * (0.65f + 0.35f * std::cos(inT * 4))), 1, kRingDark);
        shadowedMid(F_BODY, tr("Touch the screen to leave it as it is."), 200, 158, z + 0.006f, al(C(170, 176, 182), a), 1);
    } else {
        ringMid(F_REG, tr("Pick an action, then press the button for it."), 200, 118, z + 0.006f, al(kCream, a), 1, kRingDark);
        shadowedMid(F_BODY, tr("The two buttons trade places."), 200, 142, z + 0.006f, al(C(170, 176, 182), a), 1);
        const char* st = tr("opens the settings during a run."); const float w = 36 + textWidth(F_BODY, st), x = std::floor(200 - w / 2);
        startPill(x, 166, z + 0.006f, a); shadowedMid(F_BODY, st, x + 36, 166, z + 0.006f, al(C(170, 176, 182), a));
    }
}
void inBottom(float z) {
    const float a = inA; inT += 1.0f / 60;
    C2D_DrawRectSolid(0, 0, z, 320, 240, C(0, 0, 0, (u8)(255 * a)));
    C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
    C2D_DrawImageAt(img(g_options, spr::opt::input_folder), 0, 0, z + 0.001f, &t, 1, 1);
    ui::setOutlineColor(C(0, 0, 0)); ui::setShadow(1, 0.25f);
    { ui::Fit fit(F_SMALL, spr::kInputText[1], 90); drawTextInkCentred(F_SMALL, spr::kInputText[1], 57, 10, z + 0.003f, al(C(191, 191, 191), a), 1, false); }
    { ui::Fit fit(F_SMALL, spr::kInputText[0], 86); drawTextInkCentred(F_SMALL, spr::kInputText[0], 163, 10, z + 0.003f, al(kGold, a), 1, false); }
    ui::setOutlineColor(0); ui::setShadow(0, 0);
    shadowedMid(F_BODY, spr::kInputText[3], kInX + 10, 39, z + 0.003f, al(kGold, a));       // RemapInputElementHeader
    shadowedMid(F_BODY, tr("Button"), 276, 39, z + 0.003f, al(kGold, a), 1);
    for (int i = 0; i < keymap::N; i++) {
        const float y = kInY + i * kInDY, my = y + 10; const bool w = i == inWait, hot = inPress == i || (s.buttonsMode && i == inSel);
        C2D_ImageTint c; C2D_PlainImageTint(&c, w ? C(141, 68, 50, (u8)(255 * a)) : hot ? C(255, 255, 255, (u8)(63 * a)) : C(35, 14, 15, (u8)(255 * a)), 1);
        C2D_DrawImageAt(img(g_options, spr::opt::input_cell), kInX, y, z + 0.002f, &c, 1, 1);
        const u32 col = al(w ? kGreen : hot ? kGold : kCream, a);
        shadowedMid(F_BODY, inLabel(i), kInX + 10, my, z + 0.003f, col);
        if (w) { shadowedMid(F_BODY, "...", 276, my, z + 0.003f, col, 1); continue; }
        drawCentred(img(g_sheet, keymap::kGlyph[i]), 276, my, z + 0.003f, 0, &t, 1, 1);   // img() shows the button it is on
        if (i == keymap::N - 1 && keymap::phys[i] == i) drawText(F_TINY, "SELECT", 276, std::floor(my - ui::inkMid(F_TINY, 'S') + 0.5f), z + 0.004f, C(255, 255, 255, (u8)(255 * a)), 1, false);
    }
    s.returnButton(z + 0.01f, spr::kInputText[2], inRetDy(), state != INPUT);
    ringMid(F_LABEL, spr::kInputText[6], 250, 229, z + 0.01f, al(inReset || (s.buttonsMode && inSel == keymap::N) ? kGreen : kCream, a), 1, kRingDark);
}
