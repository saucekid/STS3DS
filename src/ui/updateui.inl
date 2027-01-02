// A newer version of the port (included inside Home): found behind the menu, offered once, then a button of the menu.
// An update is an upgrade, so it is shown as one: the version here as a common card, the new one as a rare card with its "+", and the
// campfire's arrows between them. While it comes in the new card fills the old one from its foot, a hammer strike every eighth, and
// UpgradeShineEffect ends it. The cards are romfs:/frames.bin's pieces round the title's painting, loaded while this is open.
C2D_SpriteSheet upArt[5] = {}; bool upTried = false;          // the back, then common and rare: frame, banner
float upA = 0, upIn = 0, upW = 0, upP = 0, upEnd = -1, upArrow = 0; int upHits = 0;   // shown, entering, at work, the share done, after the end, struck
#ifdef STS3DS_DEV                                               // dev upd=1: a made-up one (2: needs a full build, 3: breaks off on the way, 4: installed already)
float upFake = -1;
updater::State upNow() const { if (!dev::upd) return updater::state(); if (dev::upd == 2) return updater::REBUILD; if (dev::upd == 4) return updater::WAITS; if (upFake < 0) return updater::NEWER;
    return dev::upd == 3 && upFake > 2 ? updater::FAILED : upFake < 4 ? updater::GETTING : upFake < 6 ? updater::PLACING : updater::DONE; }
int upMille() const { return !dev::upd ? (int)net::permille : upFake < 4 ? (int)(upFake * 250) : (int)((upFake - 4) * 500); }
const char* upNew() const { return dev::upd ? "1.2.0" : updater::newest(); }
const char* upNote() const { return dev::upd == 1 ? "A new character\nFaster loading\nNew workshop mods\nFixes for Old 3DS" : dev::upd ? "" : updater::note(); }
void upGet() { if (dev::upd) upFake = 0; else updater::get(); }
#else
updater::State upNow() const { return updater::state(); }
int upMille() const { return net::permille; }
const char* upNew() const { return updater::newest(); }
const char* upNote() const { return updater::note(); }
void upGet() { updater::get(); }
#endif
bool upWorks() const { const auto u = upNow(); return u == updater::GETTING || u == updater::PLACING || u == updater::DONE; }
void upOpen() { state = UPDATE; popKind = 2; yesSel = true; upIn = upW = upP = 0; upEnd = -1; upHits = 0; }
void upLoad() {
    upTried = true; FILE* f = std::fopen("romfs:/frames.bin", "rb"); if (!f) return;
    static const char* const kPart[5] = {"bg_skill_gray", "frame_skill_common", "banner_common", "frame_skill_rare", "banner_rare"};
    u32 n = 0; std::fread(&n, 4, 1, f); std::vector<u8> head(36 * std::min<u32>(n, 64)), d; if (std::fread(head.data(), 1, head.size(), f) != head.size()) { std::fclose(f); return; }
    for (int k = 0; k < 5; k++) for (size_t i = 0; i + 36 <= head.size(); i += 36) if (!std::strncmp((const char*)&head[i], kPart[k], 28)) {
        u32 at, size; std::memcpy(&at, &head[i + 28], 4); std::memcpy(&size, &head[i + 32], 4); d.resize(size); std::fseek(f, at, SEEK_SET);
        if (std::fread(d.data(), 1, size, f) == size) upArt[k] = C2D_SpriteSheetLoadFromMem(d.data(), size);
        break;
    }
    std::fclose(f);
}
void upFree() { for (auto& h : upArt) if (h) { C2D_SpriteSheetFree(h); h = nullptr; } upTried = false; }
void upTick() {
    const float dt = 1.0f / 60; updater::tend(); const auto u = upNow();
#ifdef STS3DS_DEV
    if (upFake >= 0 && upFake < 7) upFake += dt;
    if (dev::upd) { if (!upSeen && activated && state == MENU && slider <= 0 && blackT <= 0) { upSeen = true; upOpen(); } } else
#endif
    {
        if (u == updater::OFF && activated && state == MENU) updater::look();
        if (!upSeen && state == MENU && slider <= 0 && blackT <= 0 && pressAt < 0 && (u == updater::NEWER || u == updater::REBUILD || u == updater::WAITS)) { upSeen = true; setButtons(); upOpen(); }
    }
    const bool on = state == UPDATE, work = on && upWorks();
    if (on && !upTried) upLoad();
    upA = ease::follow(upA, on ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 3)); if (!on && upA < 0.01f) { upA = 0; if (upTried) { C3D_FrameSync(); upFree(); } }
    if (upA <= 0) return;
    upArrow += dt * 6; upIn = std::min(1.0f, upIn + dt / 0.6f); upW = work ? std::min(1.0f, upW + dt / 0.5f) : std::max(0.0f, upW - dt / 0.4f);
    if (!work) { upP = 0; upHits = 0; upEnd = -1; }
    else if (upW >= 1) {
        const float to = u == updater::DONE ? 1 : (u == updater::PLACING ? 0.5f : 0) + upMille() / 2000.0f;
        upP = std::min(std::max(upP, to), upP + dt * 0.8f);                                       // (a fast line, still to be seen)
        const float y = upLine();
        if (upEnd < 0 && upP < 1 && (int)(upP * 8) > upHits) { upHits = (int)(upP * 8); s.clank(200 + frand(-45, 45), y, 0.97f); sfx::play("CARD_UPGRADE", 1, 0.3f); }
        if (upEnd < 0 && !g_opt.noFx && std::rand() % 4 == 0 && upP < 1) { auto q = s.shineSpark((200 + frand(-68, 68)) / kGame, (240 - y) / kGame); q.sc *= 0.5f; q.zz = 0.972f; q.late = true; s.mvfx.push_back(q); }
        if (upEnd < 0 && upP >= 1 && u == updater::DONE) { upEnd = 0; s.upgradeShine(200, 120); }
        if (upEnd >= 0 && (upEnd += dt) > 2.4f && !restart) { restart = quit = true; }
    }
    s.tickClanks(); s.tickMvfx();
}
void upInput(u32 down, u32 up, u32 held, int px, int py) {
    if (upWorks()) return;
    const bool two = upNow() != updater::REBUILD && upNow() != updater::WAITS; auto go = [&](bool yes) { sfx::play("UI_CLICK_1"); if (yes && two) upGet(); else state = MENU; };
    if (down & KEY_TOUCH) pressAt = two && onYes(px, py) ? 1 : (two ? onNo(px, py) : std::fabs(px - 160) < 42 && std::fabs(py - 176) < 18) ? 0 : -1;
    if (held & KEY_TOUCH) { lastX = px; lastY = py; }
    if ((up & KEY_TOUCH) && pressAt >= 0) { const int p = pressAt; pressAt = -1; if (!two || (p ? onYes(lastX, lastY) : onNo(lastX, lastY))) go(p); return; }
    if (two && (down & (KEY_DLEFT | KEY_DRIGHT))) { yesSel = !yesSel; sfx::play("UI_HOVER"); }
    if (down & KEY_A) go(yesSel); else if (down & KEY_B) go(false);
}
static constexpr float kUpTop = 120 - 104.5f, kUpTall = 209;       // a card's body on the screen
float upLine() const { return kUpTop + kUpTall * (1 - upP); }
// one card about (cx, 120): 175 x 227 pieces, the body's middle 89, 118 in them, the picture's window 125 x 92 at 26, 35
void upCard(float cx, float y0, float z, bool fresh, float a) {
    const float x = std::floor(cx) - 89, y = std::floor(y0) + 2; C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
    auto cut = [&](int i, float sx, float sy, float dz) {          // a piece of the title's painting, as it is drawn there
        C2D_Image im = img(g_title, i); const Tex3DS_SubTexture q = *im.subtex; Tex3DS_SubTexture st = q; st.width = 125; st.height = 92;
        st.left = q.left + (q.right - q.left) * sx / q.width; st.right = q.left + (q.right - q.left) * (sx + 125) / q.width;
        st.top = q.top + (q.bottom - q.top) * sy / q.height; st.bottom = q.top + (q.bottom - q.top) * (sy + 92) / q.height;
        im.subtex = &st; C2D_DrawImageAt(im, x + 26, y + 35, z + dz, &t, 1, 1);
    };
    auto part = [&](int k, float dz) { if (upArt[k]) C2D_DrawImageAt(img(upArt[k], 1), x, y, z + dz, &t, 1, 1); };
    part(0, 0); cut(spr::title::sky, 2, 200, 0.0002f); cut(spr::title::mg3Top, 2, 32, 0.0004f);
    if (fresh) { additive(true); C2D_DrawRectSolid(x + 26, y + 35, z + 0.0005f, 125, 92, C(255, 150, 40, (u8)(a * (26 + 14 * std::cos(upArrow * 0.5f))))); additive(false); }
    part(fresh ? 3 : 1, 0.0006f); part(fresh ? 4 : 2, 0.0008f);
    setOutlineColor(fresh ? C(52, 40, 14) : C(89, 89, 89)); drawText(F_REG, fresh ? "STS3DS+" : "STS3DS", x + 89, y + 31 - ui::inkMid(F_REG, 'H'), z + 0.001f, al(fresh ? kGreen : C(255, 255, 255), a), 1); setOutlineColor(0);
    shadowedMid(F_CARD, tr("Skill"), x + 89, y + 128, z + 0.001f, al(C(89, 89, 89), a), 1);
    const char* note = fresh ? upNote() : CHANGES;                 // the version's change log, as the card's own words
    for (const char *p = note, *e; *p; p = *e ? e + 1 : e) {
        for (e = p; *e && *e != '\n'; e++) {}
        const int i = std::count(note, p, '\n'), n = 1 + std::count(note, note + std::strlen(note), '\n'); if (i > 3) break;
        const std::string l(p, e); ui::Fit fit(F_BODY, l.c_str(), 114, 0.6f); shadowedMid(F_BODY, l.c_str(), x + 89, y + 187 + (i - (std::min(n, 4) - 1) / 2.0f) * 12, z + 0.001f, al(kCream, a), 1);
    }
    ringMid(F_BANNER, fresh ? upNew() : VERSION, x + 89, y + (*note ? 147 : 173), z + 0.001f, al(fresh ? kGreen : kCream, a), 1, kRingBanner);
}
void upTop(float z) {
    darken(upA * 0.78f, z, 400);
    const float e1 = ease::pow3Out(std::min(1.0f, upIn / 0.5f)), e2 = ease::pow3Out(std::max(0.0f, std::min(1.0f, (upIn - 0.2f) / 0.8f))), w = ease::fade(upW);
    const float lx = 101 + 99 * w, rx = lx + 198 * e2 * (1 - w), dy = 10 * (1 - e1); const bool rebuild = upNow() == updater::REBUILD;
    if (w < 1 && e2 > 0) {                                          // from behind the old one, and back into it as the work starts
        upCard(rx, kUpTop - 15.5f, z + 0.002f, true, upA * std::min(1.0f, e2 * 1.5f) * (rebuild ? 0.45f : 1));
        C2D_ImageTint at; C2D_AlphaImageTint(&at, upA * e2 * (1 - w) * (rebuild ? 0.35f : 1)); const C2D_Image ar = img(g_sheet, spr::ui_upgrade_arrow);      // renderArrows, as the preview's
        for (int i = 0; i < 3; i++) { const float k = 0.8f + (std::cos((rebuild ? 0 : upArrow) - 0.8f * i) + 1) / 8; drawCentred(ar, 200 - 12 + 12 * i, 120, z + 0.008f, 0, &at, k * 0.5f, k * 0.5f); }
    }
    upCard(lx, kUpTop - 15.5f + dy, z + 0.004f, false, upA * e1);
    if (upP > 0) {
        const float y = upLine();
        s.scissorTop(0, y, 400, 240 - y); upCard(200, kUpTop - 15.5f, z + 0.006f, true, upA); s.scissorOff();
        if (upP < 1) {                                              // where it is still hot
            const u32 hot = C(255, 190, 70, (u8)(220 * upA)), none = C(255, 110, 20, 0); additive(true);
            C2D_DrawRectangle(127, y - 1, z + 0.008f, 146, 14, hot, hot, none, none); C2D_DrawRectangle(127, y - 7, z + 0.008f, 146, 6, none, none, hot, hot);
            additive(false);
        }
    }
    s.drawMvfx(true);
}
void upBottom(float z) {
    const auto u = upNow(); const float a = popA;
    if (upWorks()) {                                                // the camp stays lit while it works
        darken(a * 0.55f, z, 320); char b[8]; std::snprintf(b, sizeof b, "%d%%", (int)(upP * 100));
        ringMid(F_BANNER, b, 160, 92, z + 0.02f, al(kGold, a), 1, kRingBanner);
        ringMid(F_REG, upEnd >= 0 ? tr("Starting again...") : u == updater::GETTING ? tr("Downloading...") : tr("Installing..."), 160, 122, z + 0.02f, al(kCream, a), 1, kRingLabel);
        if (upEnd < 0) { const char* l = tr("Don't turn the console off."); ui::Fit fit(F_BODY, l, 300, 0.6f); ringMid(F_BODY, l, 160, 142, z + 0.02f, al(C(190, 196, 202), a), 1, kRingLabel); }
        return;
    }
    std::string t;
    if (u == updater::REBUILD) t = tr("This one needs a new full build: make it with the newest STS3DS Builder.");
    else if (u == updater::WAITS) t = tr("This version is installed. Close the game, then open it again from the HOME Menu.");
    else if (u == updater::FAILED) t = netWhy(updater::why());
    else t = tr("A new version is out. It takes a moment to install, then the game starts again.");
    const std::string title = std::string(tr("Update")) + " " + upNew();
    deleteBottom(z, title.c_str(), t.c_str(), u == updater::FAILED ? tr("Try again") : tr("Update"), tr("Later"), u == updater::REBUILD || u == updater::WAITS ? 1 : 2);
}
