// The Mods screen's second page, the workshop (src/net/workshop.h), and the main menu's offer of a newer version (src/net/updater.h).
// Inside HomeUi, included by modscreen.inl.
int moTab = 0, wsSel = 0, wsAsked = 0; float wsScroll = 0, wsT = 0; bool restart = false, upSeen = false;   // wsAsked: the row whose last try went wrong; restart: quit, and the system starts the game again
static constexpr float kWsRow = 38;
const workshop::Item* wsItem() const { const auto& v = workshop::items(); return wsSel >= 0 && wsSel < (int)v.size() ? &v[wsSel] : nullptr; }
static const modui::Row* wsHave(const std::string& id) { for (auto& r : modui::rows) if (r.id == id) return &r; return nullptr; }
enum WsIs { WS_NEW, WS_OLDER, WS_HERE, WS_WAITS, WS_LEAVES, WS_COMING, WS_TOONEW };
static WsIs wsIs(int i) {
    const auto& m = workshop::items()[i]; const modui::Row* r = wsHave(m.id);
    if (workshop::getting() == i) return WS_COMING;
    if (workshop::leaving(m.id)) return WS_LEAVES;
    if (workshop::waiting(m.id)) return WS_WAITS;
    if (m.format != sts::modding::kModFormat) return WS_TOONEW;
    return !r ? WS_NEW : r->version != m.version || !r->mod ? WS_OLDER : WS_HERE;
}
static const char* wsWord(WsIs k) { switch (k) { case WS_NEW: return tr("Install"); case WS_OLDER: return tr("Update"); case WS_HERE: return tr("Installed"); case WS_WAITS: case WS_LEAVES: return tr("After a restart"); case WS_COMING: return tr("Downloading..."); default: return tr("Needs an update"); } }
static const char* netWhy(net::Error e) {
    switch (e) {
    case net::NO_WIFI: return tr("No Wi-Fi connection."); case net::NO_ANSWER: return tr("GitHub didn't answer."); case net::BROKEN: return tr("The download broke off."); case net::NO_SPACE: return tr("Not enough space on the SD card.");
    case net::CARD: return tr("The SD card can't be written to."); case net::REFUSED: return tr("The update can't be installed."); case net::OLD: return tr("This needs a newer version of the port."); default: return tr("The file is damaged."); }
}
float wsMax() const { return std::max(0.0f, (int)workshop::items().size() * kWsRow - (kMoFoot - kMoY)); }
void wsOpen() { moTab = 1; wsT = 0; sfx::play("UI_CLICK_1", 1, 0.9f); if (workshop::state() == workshop::OFF || workshop::state() == workshop::FAILED) workshop::look(); }
void wsGo(int i) {
    const auto st = workshop::state(); if (st == workshop::FAILED) { sfx::play("UI_CLICK_1"); workshop::look(); return; }
    if (i < 0 || i >= (int)workshop::items().size()) return;
    wsSel = i; const WsIs k = wsIs(i);
    if (k == WS_LEAVES) { workshop::remove(workshop::items()[i].id, false); sfx::play("UI_CLICK_1"); return; }
    if ((k == WS_NEW || k == WS_OLDER) && workshop::get(i)) { wsAsked = i; sfx::play("UI_CLICK_1"); } else sfx::play("CARD_REJECT");
}
void wsRemove() {
    const auto* m = wsItem(); if (!m || !wsHave(m->id) || workshop::leaving(m->id) || workshop::waiting(m->id) || workshop::getting() >= 0) return;
    // the folder has its own name when it was put there by hand: only one named after its mod can go
    sfx::play("UI_CLICK_1"); workshop::remove(m->id, true);
}
bool wsCanRestart() const { return workshop::changed() && workshop::getting() < 0; }
void wsInput(u32 down, u32 up, u32 held, const touchPosition& tp) {
    const int n = (int)workshop::items().size(); if (wsSel >= n) wsSel = std::max(0, n - 1);
    if (up & KEY_TOUCH) { if (moDragY >= 0 && !moMoved) { const int i = (int)((moTapY - kMoY + wsScroll) / kWsRow); if (n && i < n) { if (i == wsSel || moTapX >= 220) wsGo(i); else { wsSel = i; sfx::play("UI_HOVER", 0.75f); } } else if (!n) wsGo(0); } moDragY = -1; return; }
    if (down & KEY_TOUCH) { if (tp.py >= kMoY && tp.py < kMoFoot) { moDragY = moTapY = tp.py; moTapX = tp.px; moDragS = wsScroll; moMoved = false; } }
    if ((held & KEY_TOUCH) && moDragY >= 0) { if (std::abs(tp.py - moTapY) > 6) moMoved = true; if (moMoved) wsScroll = std::max(0.0f, std::min(wsMax(), moDragS - (tp.py - moDragY))); }
    if (n && (down & (KEY_DUP | KEY_DDOWN))) {
        wsSel = (wsSel + (down & KEY_DDOWN ? 1 : n - 1)) % n; sfx::play("UI_HOVER", 0.75f);
        const float y = wsSel * kWsRow; if (y < wsScroll) wsScroll = y; if (y + kWsRow > wsScroll + kMoFoot - kMoY) wsScroll = y + kWsRow - (kMoFoot - kMoY);
    }
    if (down & KEY_A) wsGo(wsSel); else if (down & KEY_X) wsRemove();
}
// a button's picture with its word, centred on x
void wsHint(int icon, const char* l, float x, float y, float z, float a) {
    const C2D_Image g = img(g_sheet, icon); const float w = g.subtex->width + 4 + textWidth(F_BODY, l); C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
    C2D_DrawImageAt(g, std::floor(x - w / 2), std::floor(y - g.subtex->height / 2.0f), z, &t, 1, 1); ringMid(F_BODY, l, x - w / 2 + g.subtex->width + 4, y, z, al(kCream, a), 0, kRingLabel);
}
void wsTop(float zt, float a) {
    const auto* m = wsItem(); const auto st = workshop::state();
    if (!m) {
        ringMid(F_BANNER, tr("Workshop"), 200, 60, zt, al(kGold, a), 1, kRingBanner);
        const char* l = st == workshop::FAILED ? netWhy(workshop::why()) : st == workshop::READY ? tr("No mods yet.") : tr("Looking for mods...");
        ui::drawWrapped(F_REG, l, 60, 104, 280, zt, al(st == workshop::FAILED ? kCuRed : kCream, a), 1, false); return;
    }
    { ui::Fit fit(F_BANNER, m->name.c_str(), 340, 0.5f); ringMid(F_BANNER, m->name.c_str(), 200, 44, zt, al(kGold, a), 1, kRingBanner); }
    std::string by = m->author; if (!m->version.empty()) by += (by.empty() ? "" : "  ") + m->version;
    { ui::Fit fit(F_BODY, by.c_str(), 340, 0.6f); shadowedMid(F_BODY, by.c_str(), 200, 74, zt, al(C(170, 176, 182), a), 1); }
    ui::drawWrapped(F_BODY, m->about.c_str(), 50, 94, 300, zt, al(kCream, a), 1, false);
    char b[96]; int n = m->cards || m->relics ? std::snprintf(b, sizeof b, "%s: %d     %s: %d     ", tr("Cards"), m->cards, tr("Relics"), m->relics) : 0;   // (a built-in mod has neither)
    if (m->size < 100000) std::snprintf(b + n, sizeof b - n, "%d KB", std::max(1, (int)(m->size + 500) / 1000)); else std::snprintf(b + n, sizeof b - n, "%.1f MB", m->size / 1e6);
    { ui::Fit fit(F_REG, b, 340, 0.6f); ringMid(F_REG, b, 200, 180, zt, al(kCuBlue, a), 1, kRingLabel); }
    const WsIs k = wsIs(wsSel); const bool bad = workshop::why() != net::NONE && wsAsked == wsSel && k != WS_COMING;
    if (bad) { const char* e = netWhy(workshop::why()); ui::Fit fit(F_BODY, e, 340, 0.6f); ringMid(F_BODY, e, 200, 206, zt, al(kCuRed, a), 1, kRingLabel); }
    else if (k == WS_COMING) { const int p = net::permille; const char* l = p > 1000 ? tr("Installing...") : tr("Downloading..."); ringMid(F_BODY, l, 200, 200, zt, al(kCream, a), 1, kRingLabel); wsBar(100, 212, 200, p / 2000.0f, zt, a); }
    else if (k == WS_WAITS || k == WS_LEAVES) ringMid(F_BODY, k == WS_WAITS ? tr("It will be there after a restart.") : tr("It will be gone after a restart."), 200, 206, zt, al(kGold, a), 1, kRingLabel);
    else if (k == WS_TOONEW) ringMid(F_BODY, tr("This needs a newer version of the port."), 200, 206, zt, al(kCuRed, a), 1, kRingLabel);
    else if (s.buttonsMode) { const bool x = wsHave(m->id), act = k != WS_HERE; if (act) wsHint(spr::btn_a, wsWord(k), x ? 140 : 200, 206, zt, a); if (x) wsHint(spr::btn_x, tr("Remove"), act ? 260 : 200, 206, zt, a); }
}
void wsBar(float x, float y, float w, float u, float z, float a) {
    C2D_DrawRectSolid(x - 1, y - 1, z, w + 2, 8, C(0, 0, 0, (u8)(200 * a))); C2D_DrawRectSolid(x, y, z + 0.0005f, w, 6, C(60, 62, 70, (u8)(255 * a))); C2D_DrawRectSolid(x, y, z + 0.001f, w * std::max(0.0f, std::min(1.0f, u)), 6, al(kGold, a)); }
void wsBottom(float z, float a) {
    if (state == MODS && workshop::state() == workshop::OFF) workshop::look();      // (the look for a newer version may still have had the line)
    const auto& v = workshop::items(); wsT += 1.0f / 60;
    if (v.empty()) {
        const bool bad = workshop::state() == workshop::FAILED; std::string l = bad ? netWhy(workshop::why()) : workshop::state() == workshop::READY ? tr("No mods yet.") : tr("Looking for mods...");
        ui::drawWrapped(F_REG, l.c_str(), 30, 84, 260, z + 0.003f, al(kCream, a), 1, false); if (bad) ringMid(F_REG, tr("Try again"), 160, 136, z + 0.003f, al(kGold, a * (0.7f + 0.3f * std::cos(wsT * 4))), 1, kRingLabel);
        return;
    }
    for (int i = 0; i < (int)v.size(); i++) {
        const float y = std::floor(kMoY + i * kWsRow - wsScroll + kWsRow / 2); if (y < kMoY - kWsRow || y > kMoFoot + kWsRow) continue;
        const WsIs k = wsIs(i); const char* w = wsWord(k);
        if (i == wsSel) C2D_DrawRectSolid(6, y - kWsRow / 2 + 1, z + 0.001f, 308, kWsRow - 2, C(255, 255, 255, (u8)((s.buttonsMode ? 30 : 16) * a)));
        { ui::Fit fit(F_REG, v[i].name.c_str(), 200, 0.6f); ringMid(F_REG, v[i].name.c_str(), 14, y - 7, z + 0.003f, al(kCream, a), 0, kRingLabel); }
        const std::string by = v[i].author + (v[i].author.empty() || v[i].version.empty() ? "" : "  ") + v[i].version;
        { ui::Fit fit(F_SMALL, by.c_str(), 200, 0.6f); shadowedMid(F_SMALL, by.c_str(), 14, y + 10, z + 0.003f, al(C(170, 176, 182), a), 0); }
        if (k == WS_COMING) wsBar(228, y - 3, 78, net::permille / 2000.0f, z + 0.003f, a);
        else { ui::Fit fit(F_BODY, w, 88, 0.6f); ringMid(F_BODY, w, 308, y, z + 0.003f, al(k == WS_NEW || k == WS_OLDER ? kGold : k == WS_TOONEW ? kCuRed : C(170, 176, 182), a), 2, kRingLabel); }
    }
    if (wsMax() > 0) { const float h0 = kMoFoot - kMoY, h = h0 * h0 / (wsMax() + h0); C2D_DrawRectSolid(316, kMoY + (h0 - h) * wsScroll / wsMax(), z + 0.007f, 2, h, C(255, 255, 255, (u8)(110 * a))); }
}
