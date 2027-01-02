// The Mods screen, inside HomeUi (included by home.inl): the main menu's "Mods", there once a converted PC mod is on the SD card
// (tools/modconv). The list with its tick boxes on the touch screen; the one in focus, large, on the top one.
float moA = 0, moScroll = 0, moDragS = 0; int moSel = 0, moOpt = -1, moOptSel = 0, moDragY = -1,   // moOpt: the mod whose options are shown instead of the list
    moTapX = 0, moTapY = 0; bool moMoved = false;
#include "ui/workshopui.inl"
#include "ui/updateui.inl"
static constexpr float kMoY = 34, kMoRow = 38, kMoFoot = 186;
int moCount() const { return moOpt >= 0 ? (int)modui::rows[moOpt].opt.size() : (int)modui::rows.size(); }
bool moHasOpts(int i) const { return modui::rows[i].mod && !modui::rows[i].opt.empty(); }
void moOpen(int i) { if (moHasOpts(i)) { sfx::play("UI_CLICK_1"); moSel = moOpt = i; moOptSel = 0; moScroll = 0; } }
float moMax() const { return std::max(0.0f, moCount() * kMoRow - (kMoFoot - kMoY)); }
void openMods() {
    if (!panelBg) panelBg = C2D_SpriteSheetLoad("romfs:/gfx/panelbg.t3x");
    panelT = 0; state = MODS; moScroll = 0; moOpt = -1; moDragY = -1; moSel = std::max(0, std::min(moSel, (int)modui::rows.size() - 1)); if (modui::rows.empty() || moTab) wsOpen(); s.retX = -400 * Screen::kRetK; s.retPress = false; }
void moBack() {
    sfx::play("UI_CLICK_1"); if (moOpt >= 0) { moScroll = 0; moOpt = -1; return; }
    state = MENU; completionFill(); setButtons(); }      // another set of mods: another save, or none
void moToggle(int i) {
    if (moOpt >= 0) { moOptSel = i; sfx::play("UI_CLICK_1", 1, 0.9f); modui::setOption(moOpt, i); return; }
    moSel = i; if (!modui::rows[i].mod) { sfx::play("CARD_REJECT"); return; }
    sfx::play("UI_CLICK_1", 1, 0.9f); modui::set(i, !modui::rows[i].on);
}
void modsInput(u32 down, u32 up, u32 held, const touchPosition& tp) {
    if (moOpt < 0) {                                 // the two pages; and the restart that new mods wait for
        const bool tap = (down & KEY_TOUCH) && tp.py < kMoY; const int to = tap ? tp.px >= 160 : down & KEY_L ? 0 : down & KEY_R ? 1 : moTab;
        if (to != moTab) { if (to) wsOpen(); else { moTab = 0; sfx::play("UI_CLICK_1", 1, 0.9f); } return; }
        if (wsCanRestart() && ((down & KEY_START) || ((down & KEY_TOUCH) && tp.px >= 176 && tp.py >= 206))) { sfx::play("UI_CLICK_1"); restart = quit = true; return; }
    }
    if (moTab && moOpt < 0) {
        if ((down & KEY_TOUCH) && Screen::onReturn(tp.px, tp.py)) s.retPress = true;
        if (held & KEY_TOUCH) { lastX = tp.px; lastY = tp.py; }
        if (up & KEY_TOUCH) { const bool rp = s.retPress; s.retPress = false; if (rp) { if (Screen::onReturn(lastX, lastY)) moBack(); return; } }
        if (down & KEY_B) { moBack(); return; }
        wsInput(down, up, held, tp); return;
    }
    const int n = moCount(); int& sel = moOpt >= 0 ? moOptSel : moSel;
    if (down & KEY_TOUCH) { if (Screen::onReturn(tp.px, tp.py)) s.retPress = true; else if (tp.py >= kMoY && tp.py < kMoFoot) { moDragY = moTapY = tp.py; moTapX = tp.px; moDragS = moScroll; moMoved = false; } }
    if (held & KEY_TOUCH) { lastX = tp.px; lastY = tp.py; if (moDragY >= 0) { if (std::abs(tp.py - moTapY) > 6) moMoved = true; if (moMoved) moScroll = std::max(0.0f, std::min(moMax(), moDragS - (tp.py - moDragY))); } }
    if (up & KEY_TOUCH) {
        const bool rp = s.retPress, drag = moDragY >= 0; s.retPress = false; moDragY = -1;
        if (rp && Screen::onReturn(lastX, lastY)) { moBack(); return; }
        if (drag && !moMoved) { const int i = (int)((moTapY - kMoY + moScroll) / kMoRow); if (i >= 0 && i < n) { if (moOpt < 0 && moTapX >= 272 && moHasOpts(i)) moOpen(i); else moToggle(i); } }
        return;
    }
    if (down & KEY_B) { moBack(); return; }
    if (!n) return;
    if (down & (KEY_DUP | KEY_DDOWN)) {
        sel = (sel + (down & KEY_DDOWN ? 1 : n - 1)) % n; sfx::play("UI_HOVER", 0.75f);
        const float y = sel * kMoRow; if (y < moScroll) moScroll = y; if (y + kMoRow > moScroll + kMoFoot - kMoY) moScroll = y + kMoRow - (kMoFoot - kMoY);
    }
    if (down & KEY_A) moToggle(sel);
    else if ((down & KEY_X) && moOpt < 0) moOpen(moSel);
}
void modsTop(float z) {
    const float a = moA; C2D_DrawRectSolid(-8, 0, z, 416, 240, C(8, 10, 14, (u8)(255 * a)));
    panelTop(2, z + 0.001f, a); C2D_DrawRectSolid(-8, 0, z + 0.004f, 416, 240, C(0, 0, 0, (u8)(170 * a)));
    const float zt = z + 0.006f; if (moTab && moOpt < 0) { wsTop(zt, a); return; }
    if (modui::rows.empty()) { ringMid(F_BANNER, tr("Mods"), 200, 60, zt, al(kGold, a), 1, kRingBanner); ui::drawWrapped(F_REG, tr("No mods yet."), 60, 104, 280, zt, al(kCream, a), 1, false); return; }
    if (moSel < 0 || moSel >= (int)modui::rows.size()) return;
    const auto& r = modui::rows[moSel];
    { ui::Fit fit(F_BANNER, r.name.c_str(), 340, 0.5f); ringMid(F_BANNER, r.name.c_str(), 200, 44, zt, al(kGold, a), 1, kRingBanner); }
    std::string by = r.author; if (!r.version.empty()) by += (by.empty() ? "" : "  ") + r.version;
    { ui::Fit fit(F_BODY, by.c_str(), 340, 0.6f); shadowedMid(F_BODY, by.c_str(), 200, 74, zt, al(C(170, 176, 182), a), 1); }
    const bool bad = !r.mod;
    std::string t = bad ? std::string(tr("This mod can't be used")) + ": " + r.error : moOpt >= 0 ? modui::optionText(*r.mod, moOptSel) : r.about; if (t.size() > 240) { t.resize(240); while (!t.empty() && (t.back() & 0xC0) == 0x80) t.pop_back(); if (!t.empty() && (t.back() & 0x80)) t.pop_back(); t += "..."; }
    ui::drawWrapped(F_BODY, t.c_str(), 50, 94, 300, zt, al(bad ? kCuRed : kCream, a), 1, false);
    if (!bad && r.mod->plays()) { const std::string k = std::string(tr("Cards")) + ": " + std::to_string(r.cards) + "     " + tr("Relics") + ": " + std::to_string(r.relics); ringMid(F_REG, k.c_str(), 200, 184, zt, al(r.on ? kCuBlue : C(150, 150, 150), a), 1, kRingLabel); }
    const std::string err = [&] { for (auto& e : sts::modding::g_vm.errors) if (!e.compare(0, r.name.size() + 1, r.name + ":")) return e; return std::string(); }();   // what went wrong in it this time
    if (!err.empty()) { ui::Fit fit(F_SMALL, err.c_str(), 370, 0.6f); shadowedMid(F_SMALL, err.c_str(), 200, 204, zt, al(kCuRed, a), 1); }
    else if (moHasOpts(moSel) && moOpt < 0) {                            // X, or its gear: its options
        const char* l = tr("Options"); const C2D_Image g = img(g_sheet, s.buttonsMode ? spr::btn_x : spr::ui_settings); const float w = g.subtex->width + 4 + textWidth(F_BODY, l); C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAt(g, std::floor(200 - w / 2), std::floor(210 - g.subtex->height / 2.0f), zt, &t, 1, 1); ringMid(F_BODY, l, 200 - w / 2 + g.subtex->width + 4, 210, zt, al(kCream, a), 0, kRingLabel);
    } else if (r.mod && r.mod->plays()) ringMid(F_SMALL, tr("Runs with mods keep their own save."), 200, 214, zt, al(kCream, a), 1, kRingLabel);
}
void modsBottom(float z) {
    const float a = moA; C2D_DrawRectSolid(0, 0, z, 320, 240, C(0, 0, 0, (u8)(255 * a)));
    C2D_ImageTint t, dim; C2D_AlphaImageTint(&t, a); C2D_AlphaImageTint(&dim, a * 0.35f);
    const C2D_Image box = img(g_sheet, spr::ui_checkbox); const float bh = box.subtex->height / 2.0f;
    const bool ws = moTab && moOpt < 0; if (ws) wsBottom(z, a);
    for (int i = 0; i < (ws ? 0 : moCount()); i++) {
        const float y = std::floor(kMoY + i * kMoRow - moScroll + kMoRow / 2); if (y < kMoY - kMoRow || y > kMoFoot + kMoRow) continue;
        if (moOpt >= 0) {                                                // one of its options: a tick box and what it does
            const auto& r = modui::rows[moOpt]; const std::string tx = modui::optionText(*r.mod, i);
            if (i == moOptSel) C2D_DrawRectSolid(6, y - kMoRow / 2 + 1, z + 0.001f, 308, kMoRow - 2, C(255, 255, 255, (u8)((s.buttonsMode ? 30 : 16) * a)));
            C2D_DrawImageAt(box, 14, y - bh, z + 0.003f, &t, 1, 1); if (r.opt[i]) C2D_DrawImageAt(img(g_sheet, spr::ui_tick), 15, y - bh - 1, z + 0.004f, &t, 1, 1);
            const ui::Font f = ui::wrappedLines(F_BODY, tx.c_str(), 264) <= 2 ? F_BODY : F_SMALL; const float h = ui::wrappedLines(f, tx.c_str(), 264) * ui::lineHeight(f);
            ui::drawWrapped(f, tx.c_str(), 44, std::floor(y - h / 2), 264, z + 0.003f, al(r.opt[i] ? kCream : C(160, 164, 168), a), 0, false); continue;
        }
        const auto& r = modui::rows[i];
        if (moHasOpts(i)) { const C2D_Image g = img(g_sheet, spr::ui_settings); C2D_DrawImageAt(g, 284, std::floor(y - g.subtex->height / 2.0f), z + 0.003f, &t, 1, 1); }
        if (i == moSel) C2D_DrawRectSolid(6, y - kMoRow / 2 + 1, z + 0.001f, 308, kMoRow - 2, C(255, 255, 255, (u8)((s.buttonsMode ? 30 : 16) * a)));
        C2D_DrawImageAt(box, 14, y - bh, z + 0.003f, r.mod ? &t : &dim, 1, 1);
        if (r.on && r.mod) C2D_DrawImageAt(img(g_sheet, spr::ui_tick), 15, y - bh - 1, z + 0.004f, &t, 1, 1);
        { ui::Fit fit(F_REG, r.name.c_str(), moHasOpts(i) ? 232 : 258, 0.6f); ringMid(F_REG, r.name.c_str(), 44, y - 7, z + 0.003f, al(!r.mod ? kCuRed : r.on ? kGold : C(170, 176, 182), a), 0, kRingLabel); }
        const std::string by = r.author + (r.author.empty() || r.version.empty() ? "" : "  ") + r.version;
        { ui::Fit fit(F_SMALL, by.c_str(), moHasOpts(i) ? 232 : 258, 0.6f); shadowedMid(F_SMALL, by.c_str(), 44, y + 10, z + 0.003f, al(C(170, 176, 182), a), 0); }
    }
    C2D_DrawRectSolid(0, 0, z + 0.006f, 320, kMoY, C(0, 0, 0, (u8)(255 * a))); C2D_DrawRectSolid(0, kMoFoot, z + 0.006f, 320, 240 - kMoFoot, C(0, 0, 0, (u8)(255 * a)));
    if (moOpt >= 0) ringMid(F_BIG, tr("Options"), 160, 17, z + 0.007f, al(kGold, a), 1, kRingLabel);
    else for (int i = 0; i < 2; i++) {                                   // the pages' names, the open one lit and underlined
        const char* l = i ? tr("Workshop") : tr("Mods"); const bool on = i == moTab; const float x = i ? 240 : 80; ui::Fit fit(F_BIG, l, 128, 0.6f);
        ringMid(F_BIG, l, x, 15, z + 0.007f, al(on ? kGold : C(140, 144, 150), a), 1, kRingLabel); if (on) C2D_DrawRectSolid(x - 56, 29, z + 0.007f, 112, 2, al(kGold, a));
        if (s.buttonsMode) { const C2D_Image g = img(g_sheet, i ? spr::btn_rb : spr::btn_lb); C2D_DrawImageAt(g, i ? 316 - g.subtex->width : 4, std::floor(15 - g.subtex->height / 2.0f), z + 0.007f, &t, 1, 1); }
    }
    if (moOpt < 0 && wsCanRestart()) s.sideRibbon(z + 0.01f, a, tr("Restart"), s.buttonsMode, false);
    if (!ws && moMax() > 0) { const float v = kMoFoot - kMoY, h = v * v / (moMax() + v); C2D_DrawRectSolid(316, kMoY + (v - h) * moScroll / moMax(), z + 0.007f, 2, h, C(255, 255, 255, (u8)(110 * a))); }
    s.returnButton(z + 0.01f, tr("Return"), 0, state != MODS);
}
