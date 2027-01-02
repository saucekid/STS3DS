// The port's own keyboard, inside HomeUi (included by home.inl), for the two places the game asks for text: RenamePopup
// (the profile's name) and SeedPanel (the run's seed). The keys are cut from the character buttons' stone; the title and
// the text stand on the top screen too. A types the key in focus, B deletes (closes when there is nothing left), START
// confirms, L or X is shift; the stylus types as it goes down, and a held delete repeats.
struct KbKey { char ch; float x, y, w; };                            // ch: '\b' delete, '\t' shift, else what it types
bool kbOn = false, kbSeed = false, kbShift = false; float kbA = 0, kbT = 0; int kbSel = 0, kbHeld = -1, kbRep = 0, kbBtn = 0;
std::string kbText; const char* kbTitle = ""; std::function<void(const std::string&)> kbDone;
std::vector<KbKey> kbKeys; float kbLit[64] = {};
static constexpr float kKbW = 31, kKbH = 27;
void kbRow(const char* row, float x, float y) { for (; *row; row++, x += kKbW) kbKeys.push_back({*row, x, y, kKbW - 2}); }
void openKeyboard(const char* title, const std::string& text, bool seed, std::function<void(const std::string&)> done) {
    kbOn = true; kbSeed = seed; kbTitle = title; kbDone = std::move(done); kbHeld = -1; kbRep = kbBtn = 0; kbT = 0; kbText.clear();
    for (unsigned char c : text) if (c >= 32 && c < 127) kbText += (char)c;   // the fonts are ASCII
    kbShift = !seed && kbText.empty(); for (float& l : kbLit) l = 0;
    kbKeys.clear();
    if (seed) {
        kbRow("1234567890", 6, 46); kbRow("QWERTYUIOP", 6, 78); kbRow("ASDFGHJKL", 21, 110); kbRow("ZXCVBNM", 37, 142);
        kbKeys.push_back({'\b', 37 + 7 * kKbW, 142, kKbW * 1.5f - 2});
    } else {
        kbRow("1234567890", 6, 42); kbRow("qwertyuiop", 6, 71); kbRow("asdfghjkl'", 6, 100); kbRow("\tzxcvbnm-\b", 6, 129);
        kbRow(".,", 6, 158); kbKeys.push_back({' ', 6 + 2 * kKbW, 158, kKbW * 5 - 2}); kbRow("_!?", 6 + 7 * kKbW, 158);
    }
    kbSel = 10; s.retX = -400 * Screen::kRetK; s.confX = 400 * Screen::kRetK; s.retPress = s.confPress = false;
}
bool kbOk() const { return kbSeed || kbText.find_first_not_of(' ') != std::string::npos; }   // an empty seed unsets it; a name needs a letter
char kbChar(char c) const { return kbShift && c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
void kbType(int i) {
    const char c = kbKeys[i].ch; kbLit[i] = 1; kbT = 0;
    if (c == '\t') { kbShift = !kbShift; sfx::play("UI_HOVER"); return; }
    if (c == '\b') { if (!kbText.empty()) { kbText.pop_back(); sfx::play("UI_CLICK_1", 1, 0.8f); } if (!kbSeed && kbText.empty()) kbShift = true; return; }
    const char t = kbSeed ? sts::seedValidChar(c) : kbChar(c);       // getValidCharacter: O is typed as 0
    if (!t || (int)kbText.size() >= (kbSeed ? sts::kSeedMaxLength : 20)) return;
    kbText += t; if (c != ' ') kbShift = false;
    sfx::play("UI_CLICK_1", 1, 1.1f);
}
void kbClose(bool ok) {
    if (ok && !kbOk()) return;
    sfx::play("UI_CLICK_1"); kbOn = false; s.retPress = s.confPress = false;
    if (ok) { auto f = kbDone; f(kbText); }
}
int kbAt(int px, int py) const {
    for (int i = 0; i < (int)kbKeys.size(); i++) { const KbKey& k = kbKeys[i]; if (px >= k.x - 1 && px < k.x + k.w + 1 && py >= k.y - 1 && py < k.y + kKbH + 2) return i; }
    return -1;
}
int kbFind(char c) const { for (int i = 0; i < (int)kbKeys.size(); i++) if (kbKeys[i].ch == c) return i; return 0; }
void kbMove(int dx, int dy) {                                        // the nearest key that way; past an edge, round
    const KbKey& k = kbKeys[kbSel]; const float cx = k.x + k.w / 2; int best = -1; float bd = 1e9f;
    for (int pass = 0; pass < 2 && best < 0; pass++)
        for (int i = 0; i < (int)kbKeys.size(); i++) {
            const KbKey& q = kbKeys[i]; const float ox = q.x + q.w / 2 - cx, oy = q.y - k.y; float d;
            if (i == kbSel) continue;
            if (dx) { if (oy != 0) continue; d = ox * dx; } else { d = oy * dy * 10 + std::fabs(ox) * 0.1f; if (oy == 0) continue; }
            if (pass == 0 && (dx ? d <= 0 : oy * dy <= 0)) continue;
            if (d < bd) { bd = d; best = i; }
        }
    if (best >= 0) { kbSel = best; sfx::play("UI_HOVER", 1, 0.7f); }
}
void kbInput(u32 down, u32 up, u32 held, const touchPosition& tp) {
    if (down & KEY_TOUCH) {
        kbHeld = -1; kbRep = 0;
        if (Screen::onReturn(tp.px, tp.py)) s.retPress = true;
        else if (Screen::onConfirm(tp.px, tp.py)) s.confPress = kbOk();
        else if ((kbHeld = kbAt(tp.px, tp.py)) >= 0) { kbSel = kbHeld; kbType(kbHeld); }
        lastX = tp.px; lastY = tp.py;
    } else if (held & KEY_TOUCH) {
        lastX = tp.px; lastY = tp.py;
        if (kbHeld >= 0) { if (kbKeys[kbHeld].ch == '\b' && ++kbRep > 24 && kbRep % 5 == 0) kbType(kbHeld); else kbLit[kbHeld] = 1; }
    }
    if (up & KEY_TOUCH) {
        kbHeld = -1; const bool r = s.retPress, c = s.confPress; s.retPress = s.confPress = false;
        if (r && Screen::onReturn(lastX, lastY)) { kbClose(false); return; }
        if (c && Screen::onConfirm(lastX, lastY)) { kbClose(true); return; }
    }
    if ((down | keymap::raw) & KEY_START) { kbClose(true); return; }
    if ((down & KEY_B) && kbText.empty()) { kbClose(false); return; }
    if (down & KEY_B) { kbBtn = 0; kbType(kbFind('\b')); }
    else if ((held & KEY_B) && ++kbBtn > 24 && kbBtn % 5 == 0) kbType(kbFind('\b'));
    if (down & KEY_A) kbType(kbSel);
    if (!kbSeed && (down & (KEY_L | KEY_X))) kbType(kbFind('\t'));
    if (down & KEY_DLEFT) kbMove(-1, 0); else if (down & KEY_DRIGHT) kbMove(1, 0);
    else if (down & KEY_DUP) kbMove(0, -1); else if (down & KEY_DDOWN) kbMove(0, 1);
}
void kbTick(float dt) {
    kbA = ease::follow(kbA, kbOn ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 4)); kbT += dt;
    for (float& l : kbLit) l = std::max(0.0f, l - dt * 5);
}
void kbField(float x, float y, float w, float h, ui::Font f, float z, float a) {   // the text in a sunken slot, with its caret
    C2D_DrawRectSolid(x - 1, y - 1, z, w + 2, h + 2, al(C(120, 100, 58), a));
    C2D_DrawRectangle(x, y, z + 0.0002f, w, h, al(C(10, 14, 18), a), al(C(10, 14, 18), a), al(C(26, 34, 42), a), al(C(26, 34, 42), a));
    float tw = textWidth(f, kbText.c_str()); const float tx = std::floor(x + (w - tw) / 2), my = y + h / 2;
    if (kbText.empty() && kbSeed) shadowedMid(f, spr::kSeedPanelText[0], x + w / 2, my, z + 0.0004f, al(C(70, 78, 86), a), 1);
    else shadowedMid(f, kbText.c_str(), tx, my, z + 0.0004f, al(kbSeed ? C(135, 206, 235) : kGold, a));
    if (kbOn && std::fmod(kbT, 1.0f) < 0.55f && !(kbSeed && kbText.empty())) C2D_DrawRectSolid(tx + tw + 1, y + 4, z + 0.0006f, 2, h - 8, al(kCream, a));
}
void kbTop(float z) {
    const float a = kbA;
    Screen::backdrop(z, a, C(10, 14, 24)); C2D_DrawRectSolid(-8, 0, z + 0.0002f, 416, 240, C(6, 9, 15, (u8)(200 * a)));
    s.ribbon(kbTitle, 52, z + 0.002f, a);
    kbField(60, 100, 280, 34, ui::F_BIG, z + 0.004f, a);
    char b[16]; std::snprintf(b, sizeof b, "%d / %d", (int)kbText.size(), kbSeed ? sts::kSeedMaxLength : 20);
    shadowedMid(F_SMALL, b, 340, 144, z + 0.004f, al(C(160, 166, 172), a), 2);
    if (kbSeed) ui::drawWrapped(F_SMALL, spr::kSeedPanelText[4], 50, 160, 300, z + 0.004f, C(255, 77, 77, (u8)(255 * a)), 1, false);   // SeedPanel's warning
    if (s.buttonsMode) {
        const char* const lab[3] = {tr("Type"), tr("Delete"), tr("Shift")}; const int gl[3] = {spr::btn_a, spr::btn_b, spr::btn_x}; const int n = kbSeed ? 2 : 3;
        float w = 0; for (int i = 0; i < n; i++) w += 34 + textWidth(F_BODY, lab[i]);
        const float sw = 36 + textWidth(F_BODY, tr("Confirm")); float x = 200 - (w + sw) / 2; C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        for (int i = 0; i < n; i++) { C2D_DrawImageAt(img(g_sheet, gl[i]), x, 204, z + 0.004f, &t, 1, 1); shadowedMid(F_BODY, lab[i], x + 17, 211, z + 0.004f, al(kCream, a)); x += 34 + textWidth(F_BODY, lab[i]); }
        startPill(x, 211, z + 0.004f, a); shadowedMid(F_BODY, tr("Confirm"), x + 36, 211, z + 0.004f, al(kCream, a));
    }
}
void kbBottom(float z) {
    const float a = kbA, up = std::floor(18 * (1 - a));
    C2D_DrawRectangle(0, 0, z, 320, 240, al(C(24, 32, 40), a), al(C(24, 32, 40), a), al(C(8, 11, 16), a), al(C(8, 11, 16), a));
    kbField(20, 8 + up, 280, 26, ui::F_LABEL, z + 0.001f, a);
    for (int i = 0; i < (int)kbKeys.size(); i++) {                   // a stone key: lit edge above, dark below, its letter cut in
        const KbKey& k = kbKeys[i]; const float l = kbLit[i], y = k.y + up + (l > 0.5f ? 1 : 0); const bool foc = s.buttonsMode && i == kbSel, on = k.ch == '\t' && kbShift;
        const bool dim = kbSeed && k.ch == 'O';                       // a seed has no O: it types 0
        auto mix = [&](int r, int g, int b) { const float m = dim ? 0.6f : 1; return al(C((u8)std::min(255.0f, r * m + 60 * l), (u8)std::min(255.0f, g * m + 50 * l), (u8)std::min(255.0f, b * m + 20 * l)), a); };
        const u32 hi = on ? mix(226, 196, 112) : mix(158, 184, 180), lo = on ? mix(170, 136, 62) : mix(112, 138, 136);
        C2D_DrawRectSolid(k.x + 1, k.y + up + 2, z + 0.0010f, k.w, kKbH, C(0, 0, 0, (u8)(120 * a)));
        if (foc) C2D_DrawRectSolid(k.x - 2, y - 2, z + 0.0012f, k.w + 4, kKbH + 4, al(kGold, a));
        C2D_DrawRectSolid(k.x, y, z + 0.0014f, k.w, kKbH, on ? mix(120, 92, 40) : mix(74, 94, 94));
        C2D_DrawRectSolid(k.x, y, z + 0.0016f, k.w - 1, 2, on ? mix(250, 228, 160) : mix(198, 220, 214)); C2D_DrawRectSolid(k.x, y, z + 0.0016f, 2, kKbH - 1, on ? mix(236, 208, 136) : mix(178, 202, 198));
        C2D_DrawRectangle(k.x + 2, y + 2, z + 0.0018f, k.w - 4, kKbH - 4, hi, hi, lo, lo);
        const float cx = k.x + k.w / 2, cy = y + kKbH / 2; const u32 ink = al(C(38, 46, 48), a), lite = C(230, 244, 240, (u8)(110 * a));
        auto tri = [&](float x0, float y0, float x1, float y1, float x2, float y2) { C2D_DrawTriangle(x0, y0, ink, x1, y1, ink, x2, y2, ink, z + 0.0022f); };
        if (k.ch == '\t') { tri(cx, cy - 8, cx - 8, cy, cx + 8, cy); C2D_DrawRectSolid(cx - 3.5f, cy, z + 0.0022f, 7, 7, ink); }
        else if (k.ch == '\b') { tri(cx - 9, cy, cx - 1, cy - 7, cx - 1, cy + 7); C2D_DrawRectSolid(cx - 1, cy - 2.5f, z + 0.0022f, 10, 5, ink); }
        else if (k.ch == ' ') C2D_DrawRectSolid(cx - 34, cy + 3, z + 0.0022f, 68, 3, ink);
        else {
            const char b[2] = {kbChar(k.ch), 0}; const float ty = std::floor(cy - ui::inkMid(F_REG, 'H') + 0.5f);
            drawText(F_REG, b, cx, ty + 1, z + 0.0020f, lite, 1, false); drawText(F_REG, b, cx, ty, z + 0.0022f, ink, 1, false);
        }
    }
    s.returnButton(z + 0.004f, kbSeed ? spr::kSeedPanelText[3] : spr::kRenameText[3], 0, !kbOn);    // Cancel
    s.confirmButton(z + 0.004f, kbSeed ? spr::kSeedPanelText[2] : spr::kRenameText[2], !kbOn);       // Confirm
}
