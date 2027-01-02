// The pause menu: SettingsScreen and its OptionsPanel, opened from the gear on the bar (TopPanel's settings button;
// with X, the bar's D-pad focus). Included inside Screen.
//
// The game lays the panel out as a folder of four boxes (Graphics, Sound, Preferences, Miscellaneous) with the
// Abandon Run ribbon at its tab and the Save & Quit ribbon curling up from its bottom-right corner, over the room
// darkened to 0.85 black (showBlackScreen). Here the folder is the touch screen: the game's art, cut to 320 px under
// the bar (tools/pack_proto.py, the options sheet), holding the options a 3DS has. The PC-only ones (resolution,
// fullscreen, VSync, framerate, background mute, ambience, data upload, card hotkeys) are left out.
//
// The top screen keeps the game's dark room. Port: it is also where a changed option shows itself, on the paused
// scene: the black lifts for a moment and Screenshake shakes it, Display blocked damage floats a blue number off the
// player, Summed damage a gold total, Disable Particle Effects shows the room without them, Effects Volume plays the game's dagger sound on release (that one is the game's own).
//
// The folder covers the touch screen's bar, in a run as on the main menu.
// Touch: tap a toggle, drag a slider, tap a ribbon; Return or B closes. Buttons: the D-pad moves
// the focus (the controller highlight), left / right move a slider by 5, A toggles or presses.
struct SettingsView {
    bool on = false;
    float a = 0;                 // the black screen and the panel, 0 -> 1 (closing: back to 0)
    int focus = 1;               // OPT_* below, for the D-pad
    int grab = -1;               // the slider being dragged (sliderGrabbed)
    int press = -1;              // a toggle or ribbon under the stylus, acted on at release
    int pop = 0, popKind = 0;    // 0 none, 1 ABANDON_MID_RUN, 2 EXIT (popKind: the last one, while it fades)
    float popA = 0; bool yesSel = false; int popPress = -1;
    float bench = 0;             // port: the top screen's lift for a demonstration, seconds left
    int lastX = 0, lastY = 0;
    bool saved = false;          // saveExists() as the menu opened: a look at the SD card each frame took 40 ms
    bool goInput = false;        // the Input Settings tab was picked on the main menu: HomeUi opens it
    bool input = false;          // port: that tab is up, in a run (inputset.inl)
    bool fromMenu = false;       // opened from the main menu: no run, so no Abandon Run or Save & Quit ribbons
    int langPick = -1;           // the language list: the one lit, -1 closed
} st;
enum { OPT_SHAKE, OPT_MASTER, OPT_MUSIC, OPT_SOUND, OPT_BLOCKED, OPT_HANDCONF, OPT_AUTOAIM, OPT_SUM, OPT_FAST, OPT_NOFX, OPT_GAP, OPT_LANG, OPT_ABANDON, OPT_EXIT, OPT_N };
bool settingsUp() const { return st.on; }
bool canOpenSettings() const { return run.active && !deathUp() && !ftueUp() && fadeDir == 0; }

// The panel's places on the touch screen (the folder at y 22, then all of it drawn kOptY higher, over the bar). The four boxes' insides: x 10-157 and
// 164-311, y 64-141 and 148-226.
static constexpr float kOptY = 22;
static constexpr float kSlX = 216, kSlW = 60;                       // Slider: the bar's left end and travel
static constexpr float kOptRetDy = 41;                              // Return sits under the folder, clear of Preferences
static float optRowY(int k) {                                        // a row's centre line
    switch (k) {
    case OPT_SHAKE: return 89;
    case OPT_GAP: return 132;
    case OPT_NOFX: return textWidth(F_DESC, spr::kOptionsText[21]) <= 120 ? 110 : 106;   // one line midway, or two
    case OPT_SUM: return 168; case OPT_BLOCKED: return 182; case OPT_FAST: return 219;
    case OPT_MASTER: case OPT_MUSIC: case OPT_SOUND: return 94 + (k - OPT_MASTER) * 17;
    case OPT_HANDCONF: return 195;                                   // two lines (11 apart)
    case OPT_AUTOAIM: return 189;
    case OPT_LANG: return 171;
    }
    return 0;
}
static constexpr float langEnd() { return 310; }
// a row's touch box (x0, y0, x1, y1)
static constexpr float kOptLine = 12;
void optBox(int k, float& x0, float& y0, float& x1, float& y1) const {
    switch (k) {
    case OPT_SHAKE: case OPT_GAP: x0 = 10; x1 = 157; y0 = optRowY(k) - 8; y1 = optRowY(k) + 8; break;
    case OPT_SUM: case OPT_BLOCKED: case OPT_FAST: x0 = 10; x1 = 157; y0 = optRowY(k) - 7; y1 = optRowY(k) + 7; break;
    case OPT_NOFX: x0 = 10; x1 = 157; y0 = optRowY(k) - 7; y1 = optRowY(k) < 110 ? 124 : 118; break;
    case OPT_HANDCONF: x0 = 10; x1 = 157; y0 = optRowY(k) - 7; y1 = optRowY(k) + kOptLine + 6; break;
    case OPT_AUTOAIM:
        x0 = 164; x1 = st.fromMenu ? 311 : 280; y0 = optRowY(k) - 8; y1 = optRowY(k) + (st.fromMenu ? 8 : kOptLine + 6); break;   // in a run: beside Save & Quit's curl
    case OPT_LANG: x0 = 164; x1 = langEnd() + 1; y0 = optRowY(k) - 8; y1 = optRowY(k) + 8; break;
    case OPT_ABANDON: x0 = 200; x1 = 318; y0 = 41; y1 = 63; break;
    case OPT_EXIT: x0 = 196; x1 = 320; y0 = 216 + kOptY; y1 = 240 + kOptY; break;   // in the screen's corner
    default: x0 = 164; x1 = 311; y0 = optRowY(k) - 8; y1 = optRowY(k) + 8; break;
    }
}
bool optShown(int k) const { return !st.fromMenu || (k != OPT_ABANDON && k != OPT_EXIT); }   // port: the language in a run too (the game: on the main menu only)
bool onOpt(int k, int px, int py) const { if (!optShown(k)) return false; float x0, y0, x1, y1; optBox(k, x0, y0, x1, y1); return px >= x0 && px < x1 && py >= y0 && py < y1; }
int& optVolume(int k) { return k == OPT_MASTER ? g_opt.master : k == OPT_MUSIC ? g_opt.music : g_opt.sound; }
bool& optToggle(int k) { return k == OPT_SHAKE ? g_opt.shake : k == OPT_BLOCKED ? g_opt.blocked : k == OPT_AUTOAIM ? g_opt.autoAim : k == OPT_SUM ? g_opt.sum : k == OPT_FAST ? g_opt.fast : k == OPT_NOFX ? g_opt.noFx : k == OPT_GAP ? g_opt.noGap : g_opt.handConf; }
static bool isSlider(int k) { return k >= OPT_MASTER && k <= OPT_SOUND; }

// SettingsScreen.open: UI_CLICK_1, the cancel button ("Return"), the black screen; the hand and the bar's pop-ups put away
void openSettings() {
    st = SettingsView(); st.on = true; st.saved = saveExists();
    sfx::play("UI_CLICK_1");
    retX = -400 * kRetK; retGlow = 0; retPress = false;
    potOpen = potAim = barFocus = -1; inspecting = false; selected = -1; targeting = false; cancelDrag();
}
// DropdownMenu.renderBorder: the keyword tip's box
static void dropBox(float x, float y, float w, float h, float z, float a) {
    C2D_ImageTint t; C2D_AlphaImageTint(&t, a); const float k = w / 150, e = std::min(15.0f, h * 0.42f);
    C2D_DrawImageAt(img(g_sheet, spr::ui_tips_top), x, y, z, &t, k, e / 15);
    C2D_DrawImageAt(img(g_sheet, spr::ui_tips_mid), x, y + e, z, &t, k, (h - 2 * e) / 15);
    C2D_DrawImageAt(img(g_sheet, spr::ui_tips_bot), x, y + h - e, z, &t, k, e / 15);
}
// closeCurrentScreen
void closeSettings() { if (st.input) { st.input = false; inA = 0; } st.on = false; st.grab = st.press = -1; st.pop = 0; }

// ToggleButton.toggle: the pref written at once (gamePref.flush)
void flipOption(int k) {
    bool& v = optToggle(k); v = !v;
    g_prefs.put(k == OPT_SHAKE ? "Screen Shake" : k == OPT_BLOCKED ? "Blocked Damage" : k == OPT_AUTOAIM ? "Auto Aim" : k == OPT_SUM ? "Summed Damage" : k == OPT_FAST ? "Fast Mode" : k == OPT_NOFX ? "Particle Effects" : k == OPT_GAP ? "Map No Gap" : "Hand Confirmation", v ? 1 : 0);
    sfx::play("UI_CLICK_1");
    if (k == OPT_SHAKE && v) { st.bench = 1.2f; screenShake(50, 0.5f); }            // port: shown on the room
    if (k == OPT_BLOCKED && v && c && c->inCombat && !c->player.isDead) {
        st.bench = 2.3f; addFx(FxBlockedNum, &c->player, 138, "5");
    }
    if (k == OPT_SUM) {
        g_sums.clear();
        if (v && c && c->inCombat && !c->player.isDead) { st.bench = 2.5f; g_sums.push_back({&c->player, creatureX(&c->player), creatureFloor(&c->player) - animOf(&c->player).top / 2 - 200 * kGame, 90, 2.5f, 15}); }
    }
    if (k == OPT_NOFX) st.bench = 2;                                                // port: the room with or without them
}
// Slider.modifyVolume while it moves; on release soundPref.flush, and the Effects slider's ATTACK_DAGGER_1-3
void setVolume(int k, int v) {
    v = std::max(0, std::min(100, v));
    int& cur = optVolume(k); if (cur == v) return;
    cur = v; g_opt.apply();
}
void releaseSlider(int k) {
    g_prefs.put(k == OPT_MASTER ? "Master Volume" : k == OPT_MUSIC ? "Music Volume" : "Sound Volume", optVolume(k));
    if (k == OPT_SOUND) { static const char* kDagger[] = {"ATTACK_DAGGER_1", "ATTACK_DAGGER_2", "ATTACK_DAGGER_3"}; sfx::play(kDagger[std::rand() % 3]); }
}
void pressOption(int k) {
    if (isSlider(k)) return;
    if (k == OPT_ABANDON) { sfx::play("UI_CLICK_1"); st.pop = st.popKind = 1; st.yesSel = false; return; }   // popup(ABANDON_MID_RUN)
    if (k == OPT_EXIT) { sfx::play("UI_CLICK_1"); st.pop = st.popKind = 2; st.yesSel = false; return; }      // popup(EXIT)
    if (k == OPT_LANG) { sfx::play("UI_CLICK_1"); st.langPick = lang::now; return; }
    flipOption(k);
}
// LanguageDropdown as a list of its own over the folder, two columns; picked, every text and the letters change at once
static constexpr float kLgX = 40, kLgY = 52, kLgW = 120, kLgH = 24; static constexpr int kLgRows = 6;
static void langBox(int i, float& x, float& y) { x = kLgX + i / kLgRows * kLgW; y = kLgY + i % kLgRows * kLgH; }
static int langAt(int px, int py) { for (int i = 0; i < lang::kCount; i++) { float x, y; langBox(i, x, y); if (px >= x && px < x + kLgW && py >= y && py < y + kLgH) return i; } return -1; }
void pickLanguage(int i) {
    sfx::play("UI_CLICK_1"); st.langPick = -1;
    if (i != lang::now) nextLang = i;                    // once this frame is drawn (run())
}
// ConfirmPopup.yesButtonEffect
void confirmSettings() {
    const int p = st.pop;
    closeSettings();
    if (p == 1) { startDeath(); return; }                // ABANDON_MID_RUN: player.isDead, a new DeathScreen
    // EXIT: music.fadeAll, startOver: back to the main menu; the run stays in its last autosave
    sfx::stopLoop(); music::fadeOutBGM(); music::justFadeOutTempBGM();
    run.active = false; toHome = true;
}

// The D-pad's moves between the rows: up, down, left, right (-1 stays; a slider's left / right move it instead)
static int optNext(int k, int dir) {
    static const int kNext[OPT_N][4] = {
        /* SHAKE    */ {OPT_ABANDON, OPT_NOFX, -1, OPT_MASTER},
        /* MASTER   */ {OPT_ABANDON, OPT_MUSIC, -1, -1},
        /* MUSIC    */ {OPT_MASTER, OPT_SOUND, -1, -1},
        /* SOUND    */ {OPT_MUSIC, OPT_LANG, -1, -1},
        /* BLOCKED  */ {OPT_SUM, OPT_HANDCONF, -1, OPT_AUTOAIM},
        /* HANDCONF */ {OPT_BLOCKED, OPT_FAST, -1, OPT_AUTOAIM},
        /* AUTOAIM  */ {OPT_LANG, OPT_EXIT, OPT_BLOCKED, -1},
        /* SUM      */ {OPT_GAP, OPT_BLOCKED, -1, OPT_AUTOAIM},
        /* FAST     */ {OPT_HANDCONF, -1, -1, OPT_EXIT},
        /* NOFX     */ {OPT_SHAKE, OPT_GAP, -1, OPT_MUSIC},
        /* GAP      */ {OPT_NOFX, OPT_SUM, -1, OPT_SOUND},
        /* LANG     */ {OPT_SOUND, OPT_AUTOAIM, OPT_BLOCKED, -1},
        /* ABANDON  */ {-1, OPT_MASTER, OPT_SHAKE, -1},
        /* EXIT     */ {OPT_AUTOAIM, -1, OPT_FAST, -1},
    };
    return kNext[k][dir];
}

static bool onPopYes(int px, int py) { return std::fabs(px - 116) < 42 && std::fabs(py - 176) < 18; }
static bool onPopNo(int px, int py) { return std::fabs(px - 204) < 42 && std::fabs(py - 176) < 18; }

void inputTab() { sfx::play("UI_CLICK_1"); if (!st.fromMenu) { st.input = true; inOpen(); return; } closeSettings(); st.goInput = true; }   // OptionsPanel.clicked(inputSettingsHb)
void settingsInput(u32 down, u32 up, u32 held) {
    touchPosition t; hidTouchRead(&t);
    if (down & KEY_TOUCH) buttonsMode = false;
    else if (down & (KEY_A | KEY_B | KEY_X | KEY_Y | KEY_DLEFT | KEY_DRIGHT | KEY_DUP | KEY_DDOWN)) buttonsMode = true;
    if (st.input) {                                      // the other tab: its Return and its first tab both lead back to this one
        if (inInput(down, up, held, t) != IN_NONE) { st.input = false; inA = 0; sfx::play("UI_CLICK_1"); retX = -400 * kRetK; retPress = false; }
        return;
    }
    if (st.pop) {                                        // ConfirmPopup: Yes / No
        if (down & KEY_TOUCH) st.popPress = onPopYes(t.px, t.py) ? 1 : onPopNo(t.px, t.py) ? 0 : -1;
        if (held & KEY_TOUCH) { st.lastX = t.px; st.lastY = t.py; }
        if ((up & KEY_TOUCH) && st.popPress >= 0) {
            const int p = st.popPress; st.popPress = -1;
            if (p == 1 && onPopYes(st.lastX, st.lastY)) { sfx::play("UI_CLICK_1"); confirmSettings(); }
            else if (p == 0 && onPopNo(st.lastX, st.lastY)) { sfx::play("UI_CLICK_1"); st.pop = 0; }
            return;
        }
        if (down & (KEY_DLEFT | KEY_DRIGHT)) { st.yesSel = !st.yesSel; sfx::play("UI_HOVER"); }
        if (down & KEY_A) { sfx::play("UI_CLICK_1"); if (st.yesSel) confirmSettings(); else st.pop = 0; }
        else if (down & KEY_B) { sfx::play("UI_CLICK_1"); st.pop = 0; }
        return;
    }
    if (st.langPick >= 0) {
        if (down & KEY_TOUCH) { st.lastX = t.px; st.lastY = t.py; st.press = langAt(t.px, t.py); if (st.press >= 0) st.langPick = st.press; return; }
        if (held & KEY_TOUCH) { st.lastX = t.px; st.lastY = t.py; return; }
        if (up & KEY_TOUCH) { const int p = langAt(st.lastX, st.lastY), was = st.press; st.press = -1; if (p >= 0 && p == was) pickLanguage(p); else if (p < 0 && was < 0) { sfx::play("UI_CLICK_1"); st.langPick = -1; } return; }
        const int d = (down & KEY_DUP) ? -1 : (down & KEY_DDOWN) ? 1 : (down & KEY_DLEFT) ? -kLgRows : (down & KEY_DRIGHT) ? kLgRows : 0;
        if (d && st.langPick + d >= 0 && st.langPick + d < lang::kCount) { st.langPick += d; sfx::play("UI_HOVER"); }
        if (down & KEY_A) pickLanguage(st.langPick);
        else if (down & KEY_B) { sfx::play("UI_CLICK_1"); st.langPick = -1; }
        return;
    }
    t.py = (u16)(t.py + kOptY);                          // the folder is drawn kOptY higher
    if (down & KEY_TOUCH) {
        st.lastX = t.px; st.lastY = t.py;
        if (onReturn(t.px, t.py, kOptRetDy)) { retPress = true; return; }
        if (t.px >= 112 && t.px < 214 && t.py >= kOptY && t.py < kOptY + 20) { inputTab(); return; }
        for (int k = 0; k < OPT_N; k++) {
            if (!onOpt(k, t.px, t.py)) continue;
            st.focus = k;
            if (isSlider(k)) { if (t.px >= kSlX - 12) { st.grab = k; setVolume(k, (int)std::lround((t.px - kSlX) / kSlW * 100)); } }
            else st.press = k;
            break;
        }
        return;
    }
    if (held & KEY_TOUCH) {
        st.lastX = t.px; st.lastY = t.py;
        if (st.grab >= 0) setVolume(st.grab, (int)std::lround((t.px - kSlX) / kSlW * 100));
        if (retPress && !onReturn(t.px, t.py, kOptRetDy)) retPress = false;
        return;
    }
    if (up & KEY_TOUCH) {
        if (st.grab >= 0) { releaseSlider(st.grab); st.grab = -1; }
        if (retPress) { retPress = false; sfx::play("UI_CLICK_1"); closeSettings(); return; }
        if (st.press >= 0) { int k = st.press; st.press = -1; if (onOpt(k, st.lastX, st.lastY)) pressOption(k); }
        return;
    }
    if (down & KEY_R) { inputTab(); return; }   // pageRightViewExhaust
    if (down & KEY_B) { sfx::play("UI_CLICK_1"); closeSettings(); return; }   // the cancel button's key
    const int dir = (down & KEY_DUP) ? 0 : (down & KEY_DDOWN) ? 1 : (down & KEY_DLEFT) ? 2 : (down & KEY_DRIGHT) ? 3 : -1;
    if (dir >= 2 && isSlider(st.focus)) {                // Slider: inspectLeft / inspectRight
        setVolume(st.focus, optVolume(st.focus) + (dir == 2 ? -5 : 5)); releaseSlider(st.focus);
    } else if (dir >= 0) {
        const int n = optNext(st.focus, dir);
        if (n >= 0 && optShown(n)) { st.focus = n; sfx::play("UI_HOVER"); }
    }
    if (down & KEY_A) pressOption(st.focus);
}

void settingsTick() {
    const float dt = 1.0f / 60;
#if defined(STS3DS_DEV) && defined(STS3DS_SETTINGSDEMO)
    {   static int f = 0; f++;
        if (STS3DS_SETTINGSDEMO >= 2) buttonsMode = true;
        if (STS3DS_SETTINGSDEMO == 2) { static const int path[] = {OPT_MASTER, OPT_MUSIC, OPT_SOUND, OPT_EXIT, OPT_HANDCONF, OPT_BLOCKED, OPT_SHAKE, OPT_ABANDON};
            if (f % 40 == 0 && f / 40 <= 8) st.focus = path[f / 40 - 1];
            if (f == 360) { st.focus = OPT_SHAKE; flipOption(OPT_SHAKE); flipOption(OPT_SHAKE); } }
        if (STS3DS_SETTINGSDEMO == 3 && f == 60) pressOption(OPT_ABANDON);
        if (STS3DS_SETTINGSDEMO == 4 && f == 60) pressOption(OPT_EXIT);
    }
#endif
    st.a = std::min(1.0f, st.a + dt / 0.2f);
    if (st.input) inA = std::min(1.0f, inA + dt / 0.2f);
    st.popA = ease::follow(st.popA, st.pop ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 3));
    if (st.bench > 0) st.bench = std::max(0.0f, st.bench - dt);
}

// ---- the top screen: the room under the black screen (0.85), lifted while an option shows itself; the button line
void settingsTop() {
    if (!st.on) return;
    float lift = st.bench > 0 ? std::min(1.0f, std::min(st.bench / 0.3f, 1.0f)) : 0;   // fades back over its last 0.3 s
    float dark = 0.85f * st.a * (1 - 0.6f * lift);
    const float y0 = st.fromMenu ? 0 : 22;               // the main menu has no bar: the black covers the whole screen
    C2D_DrawRectSolid(-8, y0, 0.996f, 416, 240 - y0, C(0, 0, 0, (u8)(255 * dark)));
    if (st.input) { C2D_DrawRectSolid(-8, y0, 0.9965f, 416, 240 - y0, C(8, 10, 14, (u8)(170 * inA))); inTop(0.997f, 0.0001f); return; }
    if (!buttonsMode) return;
    C2D_DrawRectSolid(-8, 212, 0.9965f, 416, 28, C(0, 0, 0, (u8)(255 * st.a)));   // the room's own button line goes under it
    u32 col = C(191, 191, 191, (u8)(255 * st.a));
    struct H { int icon; const char* label; };
    const bool slider = isSlider(st.focus) && !st.pop;
    const H hs[3] = {{st.pop ? spr::btn_lr : spr::btn_ud, tr("Choose")},
                     {slider ? spr::btn_lr : spr::btn_a, slider ? tr("Adjust") : st.pop ? tr("Confirm") : st.focus >= OPT_LANG ? tr("Select") : tr("Toggle")},
                     {spr::btn_b, st.pop ? tr("Back") : spr::kSettingsScreenText[4]}};
    float w = 0; for (const H& h : hs) w += 18 + textWidth(F_SMALL, h.label) + 16;
    float x = std::floor(200 - (w - 16) / 2), yc = 224;
    for (const H& h : hs) {
        C2D_ImageTint tt; C2D_AlphaImageTint(&tt, st.a); C2D_DrawImageAt(img(g_sheet, h.icon), x, yc - 7, 0.997f, &tt, 1, 1); x += 18;
        drawText(F_SMALL, h.label, x, yc - inkMid(F_SMALL, 'a'), 0.997f, col, 0, false);
        x += textWidth(F_SMALL, h.label) + 16;
    }
}

// ---- the touch screen: the folder and its options (OptionsPanel.render), the ribbons, Return, the popup
static void optText(const char* s, float x, float cy, float z, u32 col, float a, int align = 0, float end = 0) {   // renderSmartText: cream, soft shadow; end: where the room for it ends (its box's side)
    ui::Fit fit(F_DESC, s, align ? 400 : (end > 0 ? end : x < 160 ? 153 : 308) - x);
    ui::setShadow(1, 0.25f);
    drawText(F_DESC, s, x, cy - inkMid(F_DESC, 'H'), z, withAlpha(col, a), align, false);   // 11 px (the game's size here would be 6)
    ui::setShadow(0, 0);
}
static void optWrap(const std::string& s, float x, float cy, float w, float z, u32 col, float a, float lh = kOptLine) {   // a label over two lines at most, `lh` apart
    auto lines = [&] { int n = 1; std::string l; size_t at = 0; while (at < s.size()) { size_t e = s.find(' ', at); if (e == std::string::npos) e = s.size(); const std::string wd = s.substr(at, e - at), nx = l.empty() ? wd : l + " " + wd; if (!l.empty() && textWidth(F_DESC, nx.c_str()) > w) { n++; l = wd; } else l = nx; at = e + 1; } return n; };
    for (int i = 0; i < 6 && lines() > 2; i++) w *= 1.12f;         // Greek's: wider lines, their letters narrowed to fit
    std::string line; size_t at = 0;
    while (at < s.size()) {
        size_t e = s.find(' ', at); if (e == std::string::npos) e = s.size();
        const std::string word = s.substr(at, e - at), next = line.empty() ? word : line + " " + word;
        if (!line.empty() && textWidth(F_DESC, next.c_str()) > w) { optText(line.c_str(), x, cy, z, col, a); cy += lh; line = word; } else line = next;
        at = e + 1;
    }
    optText(line.c_str(), x, cy, z, col, a);
}
static std::string optPart(const char* s, int i) {     // one line of a " NL "-joined label
    std::string all = s; size_t at = 0;
    for (int k = 0; k < i; k++) { size_t n = all.find(" NL ", at); if (n == std::string::npos) return ""; at = n + 4; }
    size_t e = all.find(" NL ", at); return all.substr(at, e == std::string::npos ? std::string::npos : e - at);
}
// "Master Volume": its box says Sound, so the words the three names share go and the text can be read
static std::string volumeName(int i) {
    static int of = -1; static std::string out[3];
    if (of == lang::now) return out[i];
    of = lang::now; std::vector<std::string> w[3];
    for (int k = 0; k < 3; k++) { std::string s = optPart(spr::kOptionsText[6], k); size_t at = 0; while (at < s.size()) { size_t e = s.find(' ', at); if (e == std::string::npos) e = s.size(); w[k].push_back(s.substr(at, e - at)); at = e + 1; } }
    size_t tail = 0;                                     // or the end of a compound (Musiklautstärke)
    { const std::string &a = w[0].back(), &b = w[1].back(), &d = w[2].back(); while (tail < a.size() && tail < b.size() && tail < d.size() && a[a.size() - 1 - tail] == b[b.size() - 1 - tail] && a[a.size() - 1 - tail] == d[d.size() - 1 - tail]) tail++; }
    for (int k = 0; k < 3; k++) {
        out[k].clear();
        for (auto& x : w[k]) { int in = 0; for (auto& o : w) in += std::find(o.begin(), o.end(), x) != o.end(); if (in == 1) out[k] += (out[k].empty() ? "" : " ") + x; }
        if (out[k].empty()) out[k] = w[k][0];
        if (tail >= 6 && w[k].size() == 1) out[k].resize(out[k].size() - tail);
        if (textWidth(F_DESC, out[k].c_str()) > kSlX - 171 && out[k].find(' ') != std::string::npos) {   // one word: the first, or the last when all three start alike (Volume da Música)
            int in = 0; for (auto& o : w) in += std::find(o.begin(), o.end(), w[k][0]) != o.end();
            out[k] = in == 1 ? w[k][0] : out[k].substr(out[k].rfind(' ') + 1);
        }
        out[k][0] = (char)std::toupper((unsigned char)out[k][0]);
    }
    return out[i];
}
void optHighlight(int k, float z, float a) {             // renderControllerUi: (0.7, 0.9, 1, 0.25) additive on the hitbox
    float x0, y0, x1, y1; optBox(k, x0, y0, x1, y1);
    additive(true); C2D_DrawRectSolid(x0, y0, z, x1 - x0, y1 - y0, C(179, 230, 255, (u8)(64 * a))); additive(false);
}
void languageList(float a) {                             // the languages, the one on in gold
    const float lz = 0.9976f, w = 2 * kLgW, h = kLgRows * kLgH;
    C2D_DrawRectSolid(0, 0, lz, 320, 240, C(0, 0, 0, (u8)(150 * a)));
    dropBox(kLgX - 12, kLgY - 10, w + 24, h + 20, lz + 0.00002f, a);
    std::string t = spr::kOptionsText[13]; if (t[0] == '#') t.erase(0, 2);
    while (!t.empty() && (t.back() == ':' || t.back() == ' ')) t.pop_back();
    const float tw = textWidth(F_REG, t.c_str()), tx = std::floor(160 - tw / 2);
    ui::setShadow(1, 0.25f); drawText(F_REG, t.c_str(), tx, 28 - inkMid(F_REG, 'H'), lz + 0.00008f, withAlpha(kGold, a), 0, false); ui::setShadow(0, 0);
    for (int i = 0; i < lang::kCount; i++) {
        float x, y; langBox(i, x, y);
        const bool lit = i == st.langPick && (buttonsMode || st.press >= 0);   // DropdownRow: green under the cursor, gold the one on
        ui::setShadow(1, 0.25f);
        drawText(F_BODY, spr::kLanguageText[lang::kAll[i].name], x + 8, y + kLgH / 2 - inkMid(F_BODY, 'n'), lz + 0.00008f, withAlpha(lit ? kGreen : i == lang::now ? kGold : kCream, a), 0, false);
        ui::setShadow(0, 0);
    }
}
void settingsBottom() {
    if (!st.on) return;
    const float a = st.a, z = 0.996f;
    if (st.input) { C2D_DrawRectSolid(0, 0, z, 320, 240, C(0, 0, 0)); inBottom(z + 0.0002f, 0.0001f); return; }
    C2D_DrawRectSolid(0, 0, z, 320, 240, C(0, 0, 0, (u8)(255 * a)));   // port: all black, or the hand shows in the strip under the folder
    // port: the folder stands over the bar (the touch boxes follow: settingsInput)
    C2D_Flush(); C2D_ViewReset(); C2D_ViewTranslate(0, -kOptY);
    C2D_ImageTint at; C2D_AlphaImageTint(&at, a);
    C2D_DrawImageAt(img(g_options, spr::opt::input_tab), 0, kOptY, z + 0.0001f, &at, 1, 1);   // INPUT_SETTINGS_EDGES behind it: the other tab
    C2D_DrawImageAt(img(g_options, spr::opt::folder), 0, kOptY, z + 0.0002f, &at, 1, 1);
    setOutlineColor(C(0, 0, 0)); ui::setShadow(1, 0.25f);
    auto header = [&](const char* s, float cx, float y) { drawText(F_BOLD, s, cx, y, z + 0.0004f, withAlpha(kGold, a), 1, false); };
    { ui::Fit fit(F_SMALL, spr::kOptionsText[1], 90); drawTextInkCentred(F_SMALL, spr::kOptionsText[1], 60, 32, z + 0.0004f, withAlpha(kGold, a), 1, false); }   // HEADER_TEXT on the tab
    { ui::Fit fit(F_SMALL, spr::kInputText[0], 86); drawTextInkCentred(F_SMALL, spr::kInputText[0], 163, 32, z + 0.0004f, withAlpha(C(191, 191, 191), a), 1, false); }   // the other tab
    header(spr::kOptionsText[2], 83, 66); header(spr::kOptionsText[5], 238, 66);              // Graphics, Sound
    header(spr::kOptionsText[8], 83, 145); header(spr::kOptionsText[12], 238, 145);           // Preferences, Miscellaneous
    ui::setShadow(0, 0); setOutlineColor(0);
    const float zw = z + 0.0006f;
    // ToggleButton.render: the base LIGHT_GRAY when on, WHITE when off; focused SKY and 1.25x; the tick over it when on
    auto toggle = [&](int k, float cx, float cy) {
        const bool on = optToggle(k), hot = buttonsMode && st.focus == k && !st.pop;
        C2D_Image b = img(g_options, spr::opt::toggle);
        C2D_ImageTint t; C2D_PlainImageTint(&t, hot ? C(135, 206, 235, (u8)(255 * a)) : on ? C(191, 191, 191, (u8)(255 * a)) : C(255, 255, 255, (u8)(255 * a)), 1);
        const float k_ = hot ? 1.25f : 1;
        drawCentred(b, cx, cy, zw, 0, &t, k_, k_);
        if (on) drawCentred(img(g_options, spr::opt::toggle_on), cx, cy, zw + 0.00005f, 0, &at, k_, k_);
    };
    toggle(OPT_SHAKE, 23, optRowY(OPT_SHAKE)); optText(optPart(spr::kOptionsText[4], 2).c_str(), 34, optRowY(OPT_SHAKE), zw, kCream, a);
    for (int k = OPT_MASTER; k <= OPT_SOUND; k++) {      // Slider.render: the bar, the knob, the percent (green while held)
        const float y = optRowY(k);
        optText(volumeName(k - OPT_MASTER).c_str(), 169, y, zw, kCream, a, 0, kSlX - 4);
        C2D_DrawRectSolid(kSlX, y - 1, zw - 0.00005f, kSlW, 2, C(96, 118, 128, (u8)(255 * a)));   // port: the rail, too dark to see at this size
        C2D_DrawImageAt(img(g_options, spr::opt::slider_bg), kSlX, y - 3, zw, &at, kSlW / 60, 1);
        drawCentred(img(g_options, spr::opt::slider), kSlX + kSlW * optVolume(k) / 100.0f, y, zw + 0.00005f, 0, &at, 1, 1);
        char b[8]; std::snprintf(b, sizeof b, "%d%%", optVolume(k));
        drawText(F_DESC, b, 308, y - inkMid(F_DESC), zw, withAlpha(st.grab == k ? kGreen : C(135, 206, 235), a), 2, false);
    }
    // port: Disable Particle Effects stands under Graphics (the game has it with the preferences, five long lines), and
    // the two damage numbers' labels are short enough for a line each ("Display summed up damage in gold", "... blocked ...")
    toggle(OPT_NOFX, 23, optRowY(OPT_NOFX)); optWrap(spr::kOptionsText[21], 34, optRowY(OPT_NOFX), 120, zw, kCream, a, 11);
    toggle(OPT_GAP, 23, optRowY(OPT_GAP)); optText(tr("No gap across the map"), 34, optRowY(OPT_GAP), zw, kCream, a);   // port
    toggle(OPT_SUM, 21, optRowY(OPT_SUM)); optText(tr("Summed damage in gold"), 31, optRowY(OPT_SUM), zw, kCream, a);
    toggle(OPT_BLOCKED, 21, optRowY(OPT_BLOCKED)); optText(tr("Blocked damage in blue"), 31, optRowY(OPT_BLOCKED), zw, kCream, a);
    toggle(OPT_HANDCONF, 21, optRowY(OPT_HANDCONF)); optWrap(optPart(spr::kOptionsText[9], 2), 31, optRowY(OPT_HANDCONF), 125, zw, kCream, a, 11);
    toggle(OPT_FAST, 21, optRowY(OPT_FAST)); optText(spr::kOptionsText[10], 31, optRowY(OPT_FAST), zw, kCream, a);
    {   // LANGUAGE_TEXT, then DropdownMenu.render closed: the box, the pick in cream (green under the cursor), FILTER_ARROW
        const char* t = spr::kOptionsText[13]; if (t[0] == '#') t += 2;              // (French's has a stray colour mark)
        const float y = optRowY(OPT_LANG), end = langEnd();
        const bool lit = st.press == OPT_LANG || (buttonsMode && st.focus == OPT_LANG && !st.pop);
        const char* name = spr::kLanguageText[lang::kAll[lang::now].name]; float bx = std::floor(169 + textWidth(F_DESC, t) + 3);
        if (textWidth(F_DESC, name) * 0.8f > end - 22 - bx) bx = 166; else optText(t, 169, y, zw, kCream, a);   // a long name (Brazilian Portuguese) has the row to itself
        dropBox(bx, y - 10, end + 2 - bx, 20, zw - 0.0001f, a);
        optText(name, bx + 7, y, zw, lit ? kGreen : kCream, a, 0, end - 16);
        drawCentred(img(g_sheet, spr::ui_sort_arrow), end - 9, y, zw, 0, &at, 1, 1);
    }
    // port: a dragged card's arrow locks onto the nearest enemy (on by default; off is the game's free aim)
    toggle(OPT_AUTOAIM, 177, optRowY(OPT_AUTOAIM)); optWrap(tr("Aim at nearest enemy"), 187, optRowY(OPT_AUTOAIM), st.fromMenu ? 122 : 92, zw, kCream, a);
    // AbandonRunButton at the tab (its label 15 px right of the art's centre in buttonLabelFont, gold), and
    // ExitGameButton's ribbon from the bottom-right corner (the label 50 px right of and 170 px under its centre,
    // losePowerFont, gold; Exit Game when there is no save); additive white at 0.2 over the focused or pressed one
    auto ribbon = [&](int k, int sprite, float cx, float cy, float lx, float ly, const char* label, float sc, float sy) {
        C2D_Image im = img(g_options, sprite);
        drawCentred(im, cx, cy, z + 0.001f, 0, &at, sc, sy);
        if ((buttonsMode && st.focus == k && !st.pop) || st.press == k) {
            additive(true); C2D_ImageTint h; C2D_PlainImageTint(&h, C(255, 255, 255, (u8)(51 * a)), 0);
            drawCentred(im, cx, cy, z + 0.0011f, 0, &h, sc, sy); additive(false);
        }
        setOutlineColor(C(0, 0, 0)); ui::setShadow(1, 0.25f);
        const float room = k == OPT_ABANDON ? 88 : 78;       // the ribbon's flat part; a longer label in the smaller letters
        const ui::Font f = textWidth(F_BOLD, label) > room ? F_SMALL : F_BOLD;
        ui::Fit fit(f, label, room);
        drawTextInkCentred(f, label, lx, ly, z + 0.0012f, withAlpha(kGold, a), 1, false);
        ui::setShadow(0, 0); setOutlineColor(0);
    };
    if (!st.fromMenu) {                                  // in a run only (CardCrawlGame.mode GAMEPLAY)
        // Abandon Run hangs on the folder's top edge as in the game (19 px under its top), in the empty band over Sound, clear
        // of the other tab; Save & Quit's curl is drawn smaller, up the folder's right edge and under the language box
        ribbon(OPT_ABANDON, spr::opt::abandon, 259, 52, 262, 51, spr::kAbandonRunText[0], 0.88f, 0.84f);
        ribbon(OPT_EXIT, spr::opt::exit, 260, 198 + kOptY, 263, 229 + kOptY, st.saved ? spr::kOptionsText[16] : spr::kExitGameText[0], 0.8f, 0.7f);
    }
    if (buttonsMode && !st.pop && st.langPick < 0 && st.focus < OPT_ABANDON) optHighlight(st.focus, z + 0.0008f, a);
    returnButton(z + 0.0014f, spr::kSettingsScreenText[4], kOptRetDy);
    C2D_Flush(); C2D_ViewReset();                        // the popup stays where it is
    if (st.langPick >= 0) languageList(a);
    // ConfirmPopup: "Are you sure?" and the case's line (ABANDON_MID_RUN TEXT[2]; EXIT TEXT[1], or TEXT[3] without a
    // save), Yes / No
    if (st.popA > 0.01f) {
        const float pa = st.popA, pz = 0.998f;
        C2D_DrawRectSolid(0, 0, pz, 320, 240, C(0, 0, 0, (u8)(191 * pa)));
        C2D_ImageTint pt; C2D_AlphaImageTint(&pt, pa);
        drawCentred(img(g_title, spr::title::popup), 160, 120, pz + 0.0001f, 0, &pt, 1, 1);
        ui::setShadow(1, 0.25f);
        drawText(F_REG, spr::kSettingsScreenText[0], 160, 58 - inkMid(F_REG, 'H'), pz + 0.0002f, withAlpha(kGold, pa), 1, false);
        const char* desc = st.popKind == 1 ? spr::kSettingsScreenText[2] : st.saved ? spr::kSettingsScreenText[1] : spr::kSettingsScreenText[3];
        ui::drawWrapped(F_BODY, desc, 92, 76, 136, pz + 0.0002f, withAlpha(kCream, pa), 1, false);
        for (int k = 0; k < 2; k++) {
            const bool yes = k == 0, on = yes == st.yesSel && buttonsMode;
            const float bx = yes ? 116 : 204;
            C2D_Image b = img(g_title, yes ? spr::title::yes : spr::title::no);
            drawCentred(b, bx, 176, pz + 0.0002f, 0, &pt, on ? 1.05f : 1, on ? 1.05f : 1);
            if (on) { additive(true); C2D_ImageTint h; C2D_PlainImageTint(&h, C(255, 255, 255, (u8)(64 * pa)), 0);
                      drawCentred(b, bx, 176, pz + 0.00025f, 0, &h, 1.05f, 1.05f); additive(false); }
            drawTextInkCentred(F_BODY, spr::kConfirmPopupText[yes ? 2 : 3], bx, 175, pz + 0.0003f, withAlpha(kCream, pa), 1, false);
        }
        ui::setShadow(0, 0);
    }
}
