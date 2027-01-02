// InputSettingsScreen, inside Screen (included by proto.cpp): what each button does, and which button does it. Pick an
// action, then press the button for it: the two swap, so nothing is left without one. Kept with the profile's prefs
// (keymap, proto.cpp); the prompts everywhere show the button chosen. The D-pad keeps its place.
// The game's folder and rows (inputPaneBg2 / inputPaneFg / inputCell2) with its two tabs, on the touch screen. The main
// menu opens it as a screen of its own (HomeUi::INPUT); port: in a run it is the settings' other tab (st.input).
enum InDid { IN_NONE, IN_BACK, IN_GAME };                     // what its input asks of whoever opened it: back out, or the Game Settings tab
static u32 inCol(u32 c, float a) { return withAlpha(c, a * (c >> 24) / 255); }
static void inText(ui::Font f, const char* t, float x, float cy, float z, float dz, u32 col, int align = 0) {
    const float y = std::floor(cy - ui::inkMid(f, 'H') + 0.5f);
    drawText(f, t, x + 1, y + 1, z, C(0, 0, 0, (u8)(64 * (col >> 24) / 255)), align, false);
    drawText(f, t, x, y, z + dz * 0.5f, col, align, false);
}
float inA = 0; int inSel = 0, inWait = -1, inPress = -1; float inT = 0; bool inReset = false; int inLastX = -1, inLastY = -1, inLast = -1; float inLit[10] = {};
static constexpr float kInY = 46, kInDY = 19, kInX = 16;
static const char* inLabel(int i) {
    const char* const k[keymap::N] = {spr::kInputText[7], spr::kInputText[8], tr("Potions, deck and map"), tr("Look at enemies / Options"), tr("Inspect a card / Previous"), tr("Next / View upgrade"), tr("Proceed / End Turn"), spr::kMenuButtonText[12]};
    return k[i];
}
static float inRetDy() { return kOptRetDy - kOptY; }
static bool onReset(int px, int py) { return px >= 176 && py >= 212; }
static bool onGameTab(int px, int py) { return px < 108 && py < 20; }
static int inRowAt(int px, int py) { const int i = (int)std::floor((py - kInY) / kInDY); return px >= kInX && px < 304 && py >= kInY && i < keymap::N ? i : -1; }
void inOpen() { inA = 0; inSel = 0; inWait = inPress = inLast = -1; for (float& l : inLit) l = 1; inLastX = inLastY = -1; retX = -400 * kRetK; retPress = false; inReset = false; }
InDid inInput(u32 down, u32 up, u32 held, const touchPosition& tp) {
    if (inWait >= 0) {                                               // the next button, as pressed (not as mapped)
        if (down & (KEY_TOUCH | KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT)) { inWait = -1; sfx::play("UI_CLICK_2"); inLastX = inLastY = -1; return IN_NONE; }
        for (int z = 0; z < 2; z++) if (keymap::raw & keymap::kExt[z]) { keymap::second(inWait, z); inWait = -1; sfx::play("UI_CLICK_1"); return IN_NONE; }
        for (int i = 0; i < keymap::N; i++) if (keymap::raw & keymap::kKey[i]) { const bool ok = keymap::assign(inWait, i); inWait = -1; sfx::play(ok ? "UI_CLICK_1" : "CARD_REJECT"); return IN_NONE; }
        return IN_NONE;
    }
    if (down & KEY_TOUCH) {
        inPress = -1; inLastX = tp.px; inLastY = tp.py;
        if (onGameTab(tp.px, tp.py)) return IN_GAME;
        if (onReturn(tp.px, tp.py, inRetDy())) retPress = true; else if (onReset(tp.px, tp.py)) inReset = true; else inPress = inRowAt(tp.px, tp.py);
    } else if (held & KEY_TOUCH) { inLastX = tp.px; inLastY = tp.py; }
    if (up & KEY_TOUCH) {
        const bool r = retPress, c = inReset; const int p = inPress; retPress = inReset = false; inPress = -1;
        if (r && onReturn(inLastX, inLastY, inRetDy())) return IN_BACK;
        if (c && onReset(inLastX, inLastY)) { keymap::reset(); sfx::play("UI_CLICK_1"); return IN_NONE; }
        if (p >= 0 && inRowAt(inLastX, inLastY) == p) { inSel = inLast = inWait = p; inT = 0; sfx::play("UI_CLICK_1"); return IN_NONE; }
    }
    if (down & KEY_DUP) { inSel = (inSel + keymap::N) % (keymap::N + 1); sfx::play("UI_HOVER"); }
    if (down & KEY_DDOWN) { inSel = (inSel + 1) % (keymap::N + 1); sfx::play("UI_HOVER"); }
    if (down & KEY_L) return IN_GAME;                          // pageLeftViewDeck
    if ((down & KEY_A) && inSel == keymap::N) { keymap::reset(); sfx::play("UI_CLICK_1"); }
    else if (down & KEY_A) { inWait = inSel; inT = 0; sfx::play("UI_CLICK_1"); }
    else if (down & KEY_B) return IN_BACK;
    return IN_NONE;
}
// Which button does it: the console's own, where they are in the hands. The action's are lit; while it waits for a button, those
// it takes (START and SELECT trade only with each other). Its name stands between them, large; no rules to read.
int inRow() const { return inWait >= 0 ? inWait : inPress >= 0 ? inPress : buttonsMode ? inSel : inLast; }   // -1: none yet, N: Reset
bool inLights(int b) const {                                // b: as keymap::kKey, then ZL and ZR
    const int row = inRow(); using namespace keymap;
    if (row < 0 || row >= N) return true;
    if (b >= N) return inWait >= 0 || ext[b - N] == row;
    return inWait >= 0 ? takes(row, b) : phys[row] == b;
}
void inTop(float z, float dz = 0.001f) {                    // over the opener's own dark ground; dz: between its layers
    const float a = inA; const int row = inRow();
    static const struct { int spr; float x, y; } kAt[] = {
        {spr::opt::big_a, 376, 130}, {spr::opt::big_b, 352, 154}, {spr::opt::big_x, 352, 106}, {spr::opt::big_y, 328, 130}, {spr::opt::big_l, 26, 56},
        {spr::opt::big_r, 374, 56}, {spr::opt::big_select, 352, 212}, {spr::opt::big_start, 352, 189}, {spr::opt::big_zl, 60, 56}, {spr::opt::big_zr, 340, 56}};
    auto put = [&](int spr, float x, float y, float lit) {
        C2D_ImageTint t; C2D_PlainImageTint(&t, C(30, 34, 42, (u8)(255 * a)), 0.82f * (1 - lit));
        const C2D_Image im = C2D_SpriteSheetGetImage(g_options, spr);
        C2D_DrawImageAt(im, x - im.subtex->width / 2.0f, y - im.subtex->height / 2.0f, z, &t, 1, 1);
    };
    for (int b = 0; b < keymap::N + (pace::old ? 0 : 2); b++)   // an Old 3DS has no ZL and ZR, and these two in a row
        if (pace::old && b >= keymap::kProceed && b < keymap::N) put(kAt[b].spr, b == keymap::kProceed ? 160 : 222, 212, inLit[b]);
        else put(kAt[b].spr, kAt[b].x, kAt[b].y, inLit[b]);
    put(spr::opt::big_pad, 46, 130, row < 0 || row >= keymap::N ? 1 : 0);          // level with the four; it keeps its place, so it fades with the rest
    z += dz; const u32 grey = inCol(C(170, 176, 182), a);
    auto line = [&](ui::Font f, const char* t, float y, u32 col) { ui::Fit fit(f, t, 212, 0.6f); ringMid(f, t, 186, y, z, col, 1, kRingDark); };
    if (row < 0) {                                             // between the D-pad and Y
        const char* t = tr("Pick an action, then press the button for it."); const float h = ui::wrappedLines(F_REG, t, 200) * ui::lineHeight(F_REG);
        ringWrapped(F_REG, t, 86, std::floor(130 - h / 2), 200, z, inCol(kCream, a), 1, kRingDark); return;
    }
    line(F_BIG, row == keymap::N ? spr::kInputText[6] : inLabel(row), 120, inCol(kGold, a));
    if (inWait >= 0) {
        line(F_REG, tr("Press a button"), 148, inCol(kCream, a * (0.65f + 0.35f * std::cos(inT * 4))));
        ui::Fit fit(F_BODY, tr("Touch the screen to leave it as it is."), 236, 0.6f); inText(F_BODY, tr("Touch the screen to leave it as it is."), 188, 170, z, dz, grey, 1);
    }
}
// Reset to Default: the game's own right-hand ribbon, across from Return and as low
void sideRibbon(float z, float a, const char* l, bool on, bool press) {
    const ui::Font f = textWidth(F_REG, l) > 122 ? F_BODY : F_REG;
    const float ex = std::floor(std::max(0.0f, std::min(46.0f, textWidth(f, l) - 76)));   // longer with its words: drawn twice, the second to the left
    const float off = 400 * kRetK * (1 - ease::fade(a)), x = kConfX0 + 234 * kRetK + off, y = kConfY0 + inRetDy() + 21 * kRetK;
    C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
    C2D_DrawImageAt(img(g_sheet, spr::ui_confirm_shadow), x - ex, y, z, &t, 1, 1);
    C2D_ImageTint g; C2D_PlainImageTint(&g, inCol(kGold, a * (0.65f + 0.35f * std::cos(inT * 5))), 1);
    auto rim = [&](float rx, float rz) { if (on) C2D_DrawImageAt(img(g_sheet, spr::ui_confirm_outline), rx, y, rz, &g, 1, 1); };
    if (ex > 0) { rim(x, z + 0.0001f); C2D_DrawImageAt(img(g_sheet, spr::ui_confirm), x, y, z + 0.0002f, &t, 1, 1); }
    rim(x - ex, z + 0.0003f);
    C2D_DrawImageAt(img(g_sheet, spr::ui_confirm), x - ex, y, z + 0.0004f, &t, 1, 1);
    ui::Fit fit(f, l, 76 + ex, 0.6f);
    ringInk(f, l, std::floor(276 - ex / 2) + off, kConfY0 + inRetDy() + 71 * kRetK, z + 0.0006f, press ? C(191, 191, 191, (u8)(255 * a)) : C(255, 237, 167, (u8)(255 * a)), kRingLabel);
}
void resetRibbon(float z, float a) { sideRibbon(z, a, spr::kInputText[6], inReset || (buttonsMode && inSel == keymap::N), inReset); }
void inBottom(float z, float dz = 0.001f, bool leaving = false) {
    const float a = inA; inT += 1.0f / 60;
    for (int b = 0; b < 10; b++) inLit[b] = ease::lerp(inLit[b], inLights(b) ? 1.0f : 0.0f, 0.22f);
    C2D_DrawRectSolid(0, 0, z, 320, 240, C(0, 0, 0, (u8)(255 * a)));
    C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
    C2D_DrawImageAt(img(g_options, spr::opt::input_folder), 0, 0, z + 1 * dz, &t, 1, 1);
    ui::setOutlineColor(C(0, 0, 0)); ui::setShadow(1, 0.25f);
    { ui::Fit fit(F_SMALL, spr::kInputText[1], 90); drawTextInkCentred(F_SMALL, spr::kInputText[1], 57, 10, z + 3 * dz, inCol(C(191, 191, 191), a), 1, false); }
    { ui::Fit fit(F_SMALL, spr::kInputText[0], 86); drawTextInkCentred(F_SMALL, spr::kInputText[0], 163, 10, z + 3 * dz, inCol(kGold, a), 1, false); }
    ui::setOutlineColor(0); ui::setShadow(0, 0);
    inText(F_BODY, spr::kInputText[3], kInX + 10, 38, z + 3 * dz, dz, inCol(kGold, a));       // RemapInputElementHeader
    inText(F_BODY, tr("Button"), 276, 38, z + 3 * dz, dz, inCol(kGold, a), 1);
    for (int i = 0; i < keymap::N; i++) {
        const float y = kInY + i * kInDY, my = y + 8; const bool w = i == inWait, hot = inPress == i || (buttonsMode && i == inSel);
        C2D_ImageTint c; C2D_PlainImageTint(&c, w ? C(141, 68, 50, (u8)(255 * a)) : hot ? C(255, 255, 255, (u8)(63 * a)) : C(35, 14, 15, (u8)(255 * a)), 1);
        C2D_DrawImageAt(img(g_options, spr::opt::input_cell), kInX, y, z + 2 * dz, &c, 1, 0.85f);
        const u32 col = inCol(w ? kGreen : hot ? kGold : kCream, a);
        float end = 256;
        if (!pace::old) for (int q = 1; q >= 0; q--) if (keymap::ext[q] == i && !w) {      // ZL, ZR: the capsule, shorter
            end -= 24; const C2D_Image cap = C2D_SpriteSheetGetImage(g_sheet, spr::btn_select);
            C2D_DrawImageAt(cap, end, my - 7, z + 3 * dz, &t, 22.0f / cap.subtex->width, 1);
            drawText(F_TINY, q ? "ZR" : "ZL", end + 11, my - ui::inkMid(F_TINY, 'Z'), z + 4 * dz, C(255, 255, 255, (u8)(255 * a)), 1, false);
        }
        { ui::Fit fit(F_BODY, inLabel(i), end - 4 - kInX - 10); inText(F_BODY, inLabel(i), kInX + 10, my, z + 3 * dz, dz, col); }
        if (w) { inText(F_BODY, "...", 276, my, z + 3 * dz, dz, col, 1); continue; }
        keyPill(keymap::phys[i], 260, my, z + 3 * dz, a);
    }
    returnButton(z + 10 * dz, spr::kInputText[2], inRetDy(), leaving);
    resetRibbon(z + 10 * dz, a);
}
