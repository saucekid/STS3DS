// The Compendium, inside HomeUi (included by home.inl): MenuPanelScreen's COMPENDIUM panels (Card Library, Relic
// Collection, Potion Lab) and the three screens they open.
//
// The panels: MainMenuPanelButton's art at 0.25 (512 x 800 -> 128 x 200; the art's visible 399 x 729 -> 100 x 182)
// on the touch screen, side by side as the game puts them (105 px apart for its 450), each with its header (gold, 294
// above the centre, its 310 wide: the bold face, else the small one when it would overflow, as the original drops to
// 0.7), portrait (140 above) and description (cream, centred on 130 below, 330 wide: Kreon Regular, else the small
// face past five lines). A tap acts on release, as a hitbox click.
//
// CardLibraryScreen: the ColorTabBar along the touch screen's top (the ported colours: red, green, blue, colorless, curse),
// the visible cards four to a row at the hand's size under it, scrolling (sortAlphabetically, sortByRarity,
// sortByStatus); a tapped card shows large on the top screen with its tips (SingleCardViewPopup) and the arrows step
// through the tab. View Upgrade (the popup's checkbox) sits bottom right. The game hides unseen cards; every card is
// shown here (no seen-card tracking is ported). Locked ones come last, without their art, name or text.
//
// RelicViewScreen: the lists in its order (Starter, Common, Uncommon, Rare, Boss, Event, Shop), each its header
// (TEXT[1..13 odd], gold) and line (cream), six to a row; a tapped relic opens SingleRelicViewPopup on the top
// screen. The ported characters' relics and the shared ones.
//
// PotionViewScreen: the common, uncommon and rare potions under their headers; a tapped one shows its name and
// description on the top screen.

int compMode = 0;                       // 0 the panels, 1 the cards, 2 the relics, 3 the potions
float compA = 0;                        // the screen's fade
int compPress = -1, compFocus = -1;      // the panel the stylus went down on; the one the D-pad is on
std::vector<CardFit> libFit; std::vector<char> libFitOk; std::vector<float> libArt;   // libArt: each face fading in once it is read (artq)
// libFit: each card's words as laid out at rest: once, not every frame
std::vector<float> libGrow;              // each card's step up under the focus
int libTab = 0, libSel = -1;            // the colour tab; the card picked (-1 none)
std::unique_ptr<Combat> libC;           // makes the library's cards (Combat::makeCard; never fought)
std::vector<Card*> libCards;            // the tab's cards, sorted
float compScroll = 0, compVel = 0, compDragS = 0; int compDragY = -1, compTapX = 0, compTapY = 0; bool compMoved = false;
std::vector<const RelicDef*> relList; std::vector<float> relY, relXs; std::vector<std::pair<int, float>> relHead;   // relXs: each one's column in its own list; relHead: list, y
int relSel = -1;
std::vector<const PotionDef*> potList; std::vector<float> potY, potXs; std::vector<std::pair<int, float>> potHead;
int potSel = -1;
bool upPress = false;
// CardLibSortHeader over the grid, scrolling with it: Rarity, Type, Cost, A-Z. Each sorts what is there (stable), then
// sortByStatus(false) puts the locked cards first, those not met yet next, as there. A new tab starts over (setGroup).
int libSort = -1, libSortPress = -1; bool libAsc[4] = {};
static int libRank(const Card* k) { return k->isLocked ? 2 : k->unseen; }   // CardLockednessComparator
int libSortAt(int px, int py) const { return compMode == 1 && py > kTabY + 11 && std::fabs(py + compScroll - kSortY) < 13 ? std::min(3, std::max(0, px / 80)) : -1; }
void libSortBy(int i) {
    const bool asc = libAsc[i] = !libAsc[i]; libSort = i; sfx::play("UI_CLICK_1", 1, 0.8f);
    std::stable_sort(libCards.begin(), libCards.end(), [&](const Card* a, const Card* b) {
        if (!asc) std::swap(a, b);
        if (i == 0) return (int)a->def->rarity < (int)b->def->rarity;
        if (i == 1) return (int)a->type < (int)b->type;
        if (i == 2) return a->cost < b->cost;
        return std::strcmp(cardDesc(a)->name, cardDesc(b)->name) < 0; });   // the names, shown or not
    std::stable_sort(libCards.begin(), libCards.end(), [](const Card* a, const Card* b) { return libRank(a) > libRank(b); });
    libSel = -1; libFitOk.clear(); libArt.clear();
}

int compKind = 0;                       // 3 SETTINGS' three (Game Settings, Input Settings, Credits); MenuPanelScreen's panels: 0 COMPENDIUM's three, 1 STATS' two (Character Stats, Run History; no leaderboards), 2 PLAY's three
int panN() const { return compKind == 1 ? 2 : 3; }
float panX(int i) const { return compKind == 1 ? 160 + (i ? 60.0f : -60.0f) : 55 + 105.0f * i; }
int panAt(int px, int py) const { for (int i = 0; i < panN(); i++) if (std::fabs(px - panX(i)) < 50 && std::fabs(py - kPanY) < 90) return i; return -1; }
static constexpr float kPanY = 106, kPanK = 0.25f;
static constexpr int kLibTabs = 6;
static constexpr CardColor kLibColor[kLibTabs] = {CardColor::Red, CardColor::Green, CardColor::Blue, CardColor::Purple, CardColor::Colorless, CardColor::Curse};
static constexpr int kLibTabText[kLibTabs] = {1, 2, 3, 8, 4, 5};    // CardLibraryScreen.TEXT: Red, Green, Blue, Purple, Colorless, Curse
static constexpr float kTabY = 11, kTabW = 320 / 6.0f, kSortY = 42, kGridY = 56;   // six tabs across 320: each drawn at 0.86 wide for its share
// each tab as wide as its word, and the rest of the 320 shared out evenly between them
struct TabAt { float x, w; }; static TabAt tabAt(int i) {
    float all = 0, at = 0, w[kLibTabs]; for (int k = 0; k < kLibTabs; k++) all += w[k] = textWidth(F_SMALL, spr::kCardLibText[kLibTabText[k]]);
    const float f = std::min(1.0f, 200 / all), gap = (320 - all * f) / kLibTabs; for (int k = 0; k < i; k++) at += w[k] * f + gap;
    return {at + (w[i] * f + gap) / 2, w[i] * f + gap}; }

// MainMenuPanelButton: each panel rises from 100 px down (swingIn) and fades in over its own 0.2-0.35 s
float compPanT[3] = {0, 0, 0}, compPanDur[3] = {1, 1, 1};
void compPanelsIn() { for (int i = 0; i < 3; i++) compPanT[i] = compPanDur[i] = rnd(0.2f, 0.35f); }
void openPanels(int kind) {
    compPanelsIn(); compKind = kind; panelT = 0; if (kind == 0) { galleryFill(); libFill(); }   // the library's first faces are read while its panel is up
    if (kind && !panelBg) panelBg = C2D_SpriteSheetLoad("romfs:/gfx/panelbg.t3x");
    state = COMPENDIUM; compMode = 0; compA = 0; compPress = compFocus = -1; s.retX = -400 * Screen::kRetK; s.retPress = false;
    if (!g_charsel) g_charsel = C2D_SpriteSheetLoad("romfs:/gfx/charsel.t3x");
}
void openCompendium() { openPanels(0); }
void compBack() {
    sfx::play("UI_CLICK_1");                            // the CancelButton; the screens themselves close silently
    if (compMode == 0 && compKind == 3) {               // Unlock Everything may have changed: the buttons again, still off to the left
        setButtons(); for (int i = 0; i < (int)btns.size(); i++) btns[i].x = -1000 + 30.0f * i;
    }
    if (compMode == 0) { state = MENU; evictCardArt([](const CardDef*) { return false; }); libCards.clear(); libC.reset(); galleryDrop(); return; }
    if (compMode == 1) { libFill(); evictCardArt([this](const CardDef* d) { for (Card* k : galCards) if (k->def == d) return true; return d->color == kLibColor[libTab]; }); }
    compMode = 0; galT = 0; s.retX = -400 * Screen::kRetK; compPanelsIn();
}
static void libWants(const Card* k, std::vector<artq::Want>& v) {
    if (k->isLocked) { v.push_back({nullptr, lockedName(k->def)}); return; }
    if (!sheetCard(k)) v.push_back({k->def, {}});
    if (k->unseen && k->def->color != CardColor::Curse) v.push_back({nullptr, lockedName(k->def)});
}
static bool libReady(const Card* k) { std::vector<artq::Want> v; libWants(k, v); for (auto& w : v) if (!heldArt(w.def, w.locked)) return false; return true; }
void libStep() {                                        // the rows on the screen, then the next ones, then the last ones
    const int n = (int)libCards.size(); if (libFitOk.size() != libCards.size()) { libFitOk.assign(n, 0); libFit.assign(n, {}); libArt.assign(n, 0); for (int i = 0; i < n; i++) libArt[i] = libReady(libCards[i]); }
    const int r0 = std::max(0, (int)((compScroll - 50) / 108.0f)); std::vector<artq::Want> v;
    if (libSel >= 0 && libSel < n) libWants(libCards[libSel], v);
    for (int r : {r0, r0 + 1, r0 + 2, r0 + 3, r0 + 4, r0 - 1, r0 - 2}) {
        if (r < 0 || (pace::tight() && (r < r0 || r > r0 + 2))) continue;
        for (int i = r * 4; i < std::min(n, r * 4 + 4); i++) libWants(libCards[i], v);
    }
    artq::step(v);
    for (int i = std::max(0, (r0 - 2) * 4); i < std::min(n, (r0 + 5) * 4); i++)   // not read yet, or let go of since: away until it is
        libArt[i] = !libReady(libCards[i]) ? 0 : std::min(1.0f, libArt[i] + (i / 4 > r0 + 2 ? 1 : 0.2f));
    for (int i = 0; i < n; i++) if (i / 4 < r0 - 2 || i / 4 > r0 + 4) libArt[i] = 0;
}
void libFill() {
    if (!libC) libC = std::make_unique<Combat>();
    evictCardArt([this](const CardDef* d) { return d->color == kLibColor[libTab]; });   // the last tab's faces: freed next frame
    libC->cardPool.clear(); libCards.clear();
    for (int i = 0; i < kCardLibraryOrderCount; i++) {   // CardLibrary's cards (not the unused Discipline and Unraveling)
        const CardDef& d = kCardDefs[kCardLibraryOrder[i]];
        if (d.color == kLibColor[libTab]) libCards.push_back(libC->makeCard(&d));
    }
    std::stable_sort(libCards.begin(), libCards.end(), [](const Card* a, const Card* b) { return std::strcmp(cardName(a), cardName(b)) < 0; });
    std::stable_sort(libCards.begin(), libCards.end(), [](const Card* a, const Card* b) { return (int)a->def->rarity < (int)b->def->rarity; });
    std::stable_sort(libCards.begin(), libCards.end(), [](const Card* a, const Card* b) {
        return (a->type == CardType::Status) < (b->type == CardType::Status); });
    for (Card* k : libCards) { k->isLocked = isCardLocked(k->def->id); k->unseen = !k->isLocked && !seen::known('C', k->def->id); }
    std::stable_sort(libCards.begin(), libCards.end(), [](const Card* a, const Card* b) { return libRank(a) < libRank(b); });   // sortByStatus: not met yet, then the locked, last
    libSel = libSort = libSortPress = -1; for (bool& o : libAsc) o = false;
    compScroll = compVel = 0; libFitOk.clear(); libArt.clear();
}
static float relX(int i) { return 32 + (i % 6) * 51.0f; }
static bool relicShown(const RelicDef& d) {
    return sts::modding::relicOn(&d) && d.tier != RelicTier::Deprecated && (d.color == RelicColor::Shared || d.color == RelicColor::Red || d.color == RelicColor::Green || d.color == RelicColor::Blue || d.color == RelicColor::Purple) && Screen::relicText(&d);
}
void relFill() {
    static constexpr RelicTier kOrder[7] = {RelicTier::Starter, RelicTier::Common, RelicTier::Uncommon, RelicTier::Rare,
                                            RelicTier::Boss, RelicTier::Special, RelicTier::Shop};
    relList.clear(); relY.clear(); relXs.clear(); relHead.clear();
    float y = 8;
    for (int l = 0; l < 7; l++) {
        std::vector<const RelicDef*> v;
        for (int i = 0; i < kRelicDefCount; i++) if (kRelicDefs[i].tier == kOrder[l] && relicShown(kRelicDefs[i])) v.push_back(&kRelicDefs[i]);
        std::stable_sort(v.begin(), v.end(), [](const RelicDef* a, const RelicDef* b) { return std::strcmp(Screen::relicText(a)->name, Screen::relicText(b)->name) < 0; });
        relHead.push_back({l, y}); y += 24 + ui::wrappedLines(F_BODY, spr::kRelicViewText[2 + l * 2], 290) * ui::lineHeight(F_BODY);
        for (size_t i = 0; i < v.size(); i++) { relList.push_back(v[i]); relY.push_back(y + (i / 6) * 50.0f + 22); relXs.push_back(relX((int)i)); }
        y += ((v.size() + 5) / 6) * 50.0f + 10;
    }
    relY.push_back(y);                                  // the list's foot
    relSel = -1; compScroll = compVel = 0;
}
void potFill() {
    potList.clear(); potY.clear(); potXs.clear(); potHead.clear();
    float y = 8;
    for (int r = 0; r < 3; r++) {
        std::vector<const PotionDef*> v;
        for (int i = 0; i < kPotionCount; i++) if ((int)kPotions[i].rarity == r && potionText(&kPotions[i])) v.push_back(&kPotions[i]);
        potHead.push_back({r, y}); y += 24 + ui::wrappedLines(F_BODY, spr::kPotionViewText[2 + r * 2], 290) * ui::lineHeight(F_BODY);
        for (size_t i = 0; i < v.size(); i++) { potList.push_back(v[i]); potY.push_back(y + (i / 6) * 46.0f + 22); potXs.push_back(relX((int)i)); }
        y += ((v.size() + 5) / 6) * 46.0f + 10;
    }
    potY.push_back(y);
    potSel = -1; compScroll = compVel = 0;
}
float compMax() const {
    if (compMode == 1) { int rows = ((int)libCards.size() + 3) / 4; return std::max(0.0f, kGridY + rows * 108.0f + 40 - 240); }
    if (compMode == 2) return std::max(0.0f, relY.back() + 40 - 240);
    if (compMode == 3) return std::max(0.0f, potY.back() + 40 - 240);
    return 0;
}
int itemAt(int px, int py) const {                      // the relic or potion under a touch-screen point
    const auto& ys = compMode == 2 ? relY : potY;
    const int n = compMode == 2 ? (int)relList.size() : (int)potList.size();
    for (int i = 0; i < n; i++) {
        const float x = (compMode == 2 ? relXs : potXs)[i], y = ys[i] - compScroll;
        if (std::fabs(px - x) < 24 && std::fabs(py - y) < 22) return i;
    }
    return -1;
}
static bool onUpgrade(int px, int py) { return px > 210 && px < 318 && py > 206 && py < 236; }
void compStep(int d) {                                  // the arrows / L R: the next card, relic or potion
    int& sel = compMode == 1 ? libSel : compMode == 2 ? relSel : potSel;
    const int n = compMode == 1 ? (int)libCards.size() : compMode == 2 ? (int)relList.size() : (int)potList.size();
    if (!n) return;
    if (sel < 0) sel = 0;
    else if (compMode == 1 || d == 1 || d == -1) sel = Screen::gridTo(sel, d, n, 4);
    else {                                              // the relics' and potions' lists: the next row's nearest
        const auto& xs = compMode == 2 ? relXs : potXs; const auto& ys = compMode == 2 ? relY : potY; int to = -1;
        for (int i = 0; i < n; i++) if ((ys[i] - ys[sel]) * d > 0) {
            const float dy = std::fabs(ys[i] - ys[sel]), was = to < 0 ? 1e9f : std::fabs(ys[to] - ys[sel]);
            if (dy < was - 1 || (dy < was + 1 && std::fabs(xs[i] - xs[sel]) < std::fabs(xs[to] - xs[sel]))) to = i;
        }
        if (to >= 0) sel = to;
    }
    float y = compMode == 1 ? kGridY + (sel / 4) * 108.0f : (compMode == 2 ? relY : potY)[sel] - 24;   // the grid follows
    float h = compMode == 1 ? 105 : 48;
    if (compMode == 1 && sel < 4) compVel = 0; else if (y - compVel < 0) compVel = y - 8; else if (y + h - compVel > 196) compVel = y + h - 196;
    compVel = std::min(compMax(), std::max(0.0f, compVel));
}

void compInput(u32 down, u32 up, u32 held, const touchPosition& tp) {
    if (held & KEY_TOUCH) { lastX = tp.px; lastY = tp.py; }
    if (compMode == 0) {                                // the panels
        if (down & KEY_TOUCH) {
            compPress = -1;
            if (!Screen::overRet(tp.px, tp.py)) compPress = panAt(tp.px, tp.py);
            if (Screen::onReturn(tp.px, tp.py)) s.retPress = true;
        }
        int pick = -1;
        if (up & KEY_TOUCH) {
            if (compPress >= 0 && panAt(lastX, lastY) == compPress) pick = compPress;
            compPress = -1;
            if (s.retPress) { s.retPress = false; if (Screen::onReturn(lastX, lastY)) { compBack(); return; } }
        }
        if (down & KEY_DLEFT) { compFocus = std::max(0, compFocus - 1); sfx::play("UI_HOVER", 0.5f); }
        if (down & KEY_DRIGHT) { compFocus = std::min(panN() - 1, compFocus + 1); sfx::play("UI_HOVER", 0.5f); }
        if ((down & KEY_A) && compFocus >= 0) pick = compFocus;
        if (down & KEY_B) { compBack(); return; }
        if (pick >= 0 && compKind == 2) {               // PLAY_NORMAL, PLAY_DAILY, PLAY_CUSTOM; a gray one does nothing
            compPress = -1;
            if ((pick == 1 && !dailyOpen()) || (pick == 2 && !customOpen())) return;
            sfx::play("DECK_OPEN");
            if (pick) openMode(pick); else openCharSelect();
            return;
        }
        if (pick >= 0 && compKind == 3) {               // SETTINGS_GAME, SETTINGS_INPUT, SETTINGS_CREDITS
            compPress = -1;
            if (pick == 0) { s.openSettings(); s.st.fromMenu = true; sfx::play("END_TURN"); }
            else { sfx::play("DECK_OPEN"); if (pick == 1) openInput(); else { openCredits(); crPanels = true; } }
            return;
        }
        if (pick >= 0 && compKind) {                    // STAT_CHAR, STAT_HISTORY
            sfx::play("DECK_OPEN"); compPress = -1;
            if (pick) openHistory(); else openStats();
            return;
        }
        if (pick >= 0) {                                // MainMenuPanelButton.buttonEffect: INFO_CARD / RELIC / POTION
            sfx::play("DECK_OPEN"); compMode = 1 + pick; galT = 0; s.retX = -400 * Screen::kRetK;
            if (pick == 0) libFill(); else if (pick == 1) relFill(); else potFill();
        }
        return;
    }
    int& sel2 = compMode == 1 ? libSel : compMode == 2 ? relSel : potSel;
    if (down & KEY_B) { if (sel2 >= 0) sel2 = -1; else compBack(); return; }
    if (const int d = s.gridMove(down, held, 4)) compStep(d);
    if (compMode == 1 && (down & KEY_Y)) { s.viewUpgrade = !s.viewUpgrade; sfx::play("UI_CLICK_1", 1, 0.8f); }
    if (compMode == 1 && (down & KEY_SELECT)) { libSortBy(libSort < 0 ? 0 : libAsc[libSort] ? libSort : (libSort + 1) % 4); return; }   // up, down, the next one
    if (compMode == 1 && (down & (KEY_X))) { libTab = (libTab + 1) % kLibTabs; sfx::play("UI_CLICK_1", 1, 0.8f); libFill(); return; }
    if (down & KEY_TOUCH) {
        if (Screen::onReturn(tp.px, tp.py)) { s.retPress = true; return; }
        if (compMode == 1 && onUpgrade(tp.px, tp.py)) { upPress = true; return; }
        if (compMode == 1 && tp.py < kTabY + 11) {      // ColorTabBar: a tab
            for (int i = 0; i < kLibTabs; i++) if (std::fabs(tp.px - tabAt(i).x) < tabAt(i).w / 2 && i != libTab) { libTab = i; sfx::play("UI_CLICK_1", 1, 0.8f); libFill(); }
            return;
        }
        libSortPress = libSortAt(tp.px, tp.py);
        compDragY = tp.py; compDragS = compVel; compTapX = tp.px; compTapY = tp.py; compMoved = false;
    }
    if (s.retPress) {
        if ((held & KEY_TOUCH) && !Screen::onReturn(tp.px, tp.py)) s.retPress = false;
        if (up & KEY_TOUCH) { s.retPress = false; compBack(); }
        return;
    }
    if (upPress) {
        if (up & KEY_TOUCH) { upPress = false; if (onUpgrade(lastX, lastY)) { s.viewUpgrade = !s.viewUpgrade; sfx::play("UI_CLICK_1", 1, 0.8f); } }
        return;
    }
    if ((held & KEY_TOUCH) && compDragY >= 0 && (std::abs(tp.px - compTapX) > Screen::kTap || std::abs(tp.py - compTapY) > Screen::kTap)) compMoved = true;
    if (compMoved) libSortPress = -1;
    if ((up & KEY_TOUCH) && libSortPress >= 0) { const int p = libSortPress; libSortPress = -1; compDragY = -1; libSortBy(p); return; }
    if ((up & KEY_TOUCH) && compDragY >= 0 && !compMoved) {   // a tap: pick what is under it (not under Return / View Upgrade)
        int i = -1;
        const bool covered = Screen::overRet(compTapX, compTapY) || (compMode == 1 && compTapX >= 208 && compTapY >= 206);
        if (covered) {} else
        if (compMode == 1) {
            const int col = (compTapX - 4) / 80, row = (int)std::floor((compTapY + compScroll - kGridY) / 108);
            const float cx = compTapX - 4 - col * 80.0f, cy = compTapY + compScroll - kGridY - row * 108.0f;
            if (col >= 0 && col < 4 && row >= 0 && cx < 72 && cy >= 0 && cy < 105 && row * 4 + col < (int)libCards.size()) i = row * 4 + col;
        } else i = itemAt(compTapX, compTapY);
        if (i >= 0) { sel2 = sel2 == i ? -1 : i; sfx::play("UI_CLICK_1"); }
    }
    if ((held & KEY_TOUCH) && compDragY >= 0) compVel = compDragS + (compDragY - tp.py) * 1.6f;
    if (up & KEY_TOUCH) compDragY = -1;
    float v = 0;
    v -= stickY() / 20;
    compVel += v;
    if (compDragY < 0) {
        if (compVel > compMax()) compVel += (compMax() - compVel) * 10.0f / 60;
        if (compVel < 0) compVel += (0 - compVel) * 10.0f / 60;
        if (v) compVel = std::min(compMax(), std::max(0.0f, compVel));
    }
}
float compPick = 0;                     // SingleCardViewPopup / SingleRelicViewPopup: the black fades in over 0.25 s
void compTick(float dt) {
    compA = ease::follow(compA, state == COMPENDIUM || (compKind && (state == STATS || state == HISTORY)) || (compKind == 2 && (state == CHARSEL || state == MODES)) || (compKind == 3 && (state == INPUT || (state == CREDITS && crPanels))) ? 1.0f : 0.0f, 1 - std::pow(0.001f, dt * 4));
    compScroll += (compVel - compScroll) * 12.0f / 60;
    if (compKind == 0 && !libCards.empty() && (compMode == 0 || compMode == 1)) libStep();
    if (libGrow.size() != libCards.size()) libGrow.assign(libCards.size(), 0);
    growTo(libGrow, s.buttonsMode ? libSel : -1);
    const bool one = (compMode == 1 && libSel >= 0) || (compMode == 2 && relSel >= 0) || (compMode == 3 && potSel >= 0);
    compPick = one ? std::min(1.0f, compPick + dt / 0.25f) : 0;
}

// ---- drawing
void compTop(float z) {
    const float a = compA;
    const bool one = (compMode == 1 && libSel >= 0) || (compMode == 2 && relSel >= 0) || (compMode == 3 && potSel >= 0);
    const float pk = 1 - ease::pow2In(1 - compPick);     // 0 -> 1
    if (!one || pk < 1) Screen::backdrop(z, a, C(10, 14, 24));
    if (one) C2D_DrawRectSolid(-8, 0, z + 0.0005f, 416, 240, C(0, 0, 0, (u8)(225 * a * pk)));
    if (compMode == 1 && libSel >= 0 && libSel < (int)libCards.size()) {
        s.inspectBody(libCards[libSel], z + 0.005f, 15);
        C2D_Image ar = img(g_sheet, spr::ui_popup_arrow); const float ah = ar.subtex->height;
        if (libSel > 0) C2D_DrawImageAt(ar, 4, 120 - ah / 2, z + 0.06f, nullptr, 1, 1);
        if (libSel + 1 < (int)libCards.size()) C2D_DrawImageAt(ar, 396, 120 - ah / 2, z + 0.06f, nullptr, -1, 1);
        return;
    }
    if (compMode == 2 && relSel >= 0 && relSel < (int)relList.size()) {
        s.relicUnseen = !seen::known('R', relList[relSel]->id);
        s.relicPopup(relList[relSel], a * pk, relSel > 0, relSel + 1 < (int)relList.size());
        s.relicUnseen = false;
        return;
    }
    if (compMode == 3 && potSel >= 0 && potSel < (int)potList.size()) {
        const spr::PotionText* pt = potionText(potList[potSel]);
        const float a = compA * pk;
        potionLarge(pt, 200, 80, 100, z + 0.005f, a);
        shadowedMid(F_BIG, pt->name, 200, 150, z + 0.006f, al(kCream, a), 1);
        std::string desc = potionDescription(pt, potList[potSel]->potency);
        std::vector<TextLine> body; ui::Font bf; float blh;
        fitRich(body, bf, blh, desc.c_str(), 300, 238 - 172);
        drawRuns(body, bf, 200, 172, blh, z + 0.006f, a, 1, true);
        return;
    }
    const char* title = compMode == 1 ? spr::kMenuPanelsText[9] : compMode == 2 ? spr::kMenuPanelsText[12]
                      : compMode == 3 ? spr::kMenuPanelsText[43] : spr::kMenuButtonText[compKind == 3 ? 12 : compKind == 2 ? 1 : compKind ? 6 : 14];
    galT += 1.0f / 60;
    if (compMode == 0 && compKind) { panelTop(compKind == 2 ? 0 : compKind - 1 + (compKind == 1), z + 0.002f, a); s.ribbon(title, 30, z + 0.02f, a); return; }
    s.ribbon(title, compMode ? 34 : 40, z + 0.02f, a);
    galleryTop(compMode, z + 0.004f, a);
    if (compMode == 1) {
        char b[48]; std::snprintf(b, sizeof b, "%s (%d)", spr::kCardLibText[kLibTabText[libTab]], (int)libCards.size());
        shadowedMid(F_BODY, b, 200, 224, z + 0.034f, al(kGold, a), 1);
    } else if (compMode) shadowedMid(F_BODY, tr("Tap one to read it."), 200, 224, z + 0.034f, al(kGold, a), 1);
}
void compPanels(float z, float a) {
    const bool dy = dailyOpen(), cu = customOpen();
    const int kBgs[11] = {spr::charsel::panel_beige, spr::charsel::panel_blue, spr::charsel::panel_red, spr::charsel::panel_beige, spr::charsel::panel_red,
                         spr::charsel::panel_beige, dy ? spr::charsel::panel_blue : spr::charsel::panel_gray, cu ? spr::charsel::panel_red : spr::charsel::panel_gray,
                         spr::charsel::panel_blue, spr::charsel::panel_blue, spr::charsel::panel_red};
    static const int kPorts[11] = {spr::charsel::p_card, spr::charsel::p_relic, spr::charsel::p_potion, spr::charsel::p_charstat, spr::charsel::p_history,
                                  spr::charsel::p_standard, spr::charsel::p_daily, spr::charsel::p_loop,
                                  spr::charsel::p_game, spr::charsel::p_input, spr::charsel::p_credits};
    const int kHeads[11] = {9, 12, 43, 18, 24, 0, 3, 39, 27, 30, 33}, kDescs[11] = {11, 14, 44, 20, 26, 2, 5, cu ? 40 : 37, 42, 41, 35};   // the last three: the console builds' lines
    const int o = compKind == 3 ? 8 : compKind == 2 ? 5 : compKind ? 3 : 0; const int *kBg = kBgs + o, *kPort = kPorts + o, *kHead = kHeads + o, *kDesc = kDescs + o;
    // One look for the row: the headers share the largest face all of them fit, the descriptions the largest that keeps each
    // to five lines, starting level under the pictures with their longest centred in the room below.
    ui::Font hf = F_REG; for (ui::Font f : {F_REG, F_BODY, F_DESC}) { hf = f; bool ok = true; for (int i = 0; i < panN(); i++) ok = ok && ui::textWidth(f, spr::kMenuPanelsText[kHead[i]]) <= 310 * kPanK + 4; if (ok) break; }
    const float dw0 = 346 * kPanK; ui::Font df = F_DESC; int dl = 0;
    for (ui::Font f : {F_DESC, F_CARD}) { df = f; dl = 0; for (int i = 0; i < panN(); i++) dl = std::max(dl, ui::wrappedLines(f, spr::kMenuPanelsText[kDesc[i]], dw0)); if (dl <= 5) break; }
    for (int i = 0; i < panN(); i++) {
        const bool hov = compPress == i || (s.buttonsMode && compFocus == i);
        compPanT[i] = std::max(0.0f, compPanT[i] - 1.0f / 60);
        const float u = compPanT[i] / compPanDur[i];                 // animTimer / animTime: 1 -> 0
        const float x = panX(i), y = kPanY + 100 * kPanK * ease::swingIn(u), k = hov ? 1.04f : 1;   // uiScale: 1.025 hovered (a touch more to read here)
        const float a0 = a; a = a0 * (1 - u);                        // wColor.a
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAtRotated(img(g_charsel, kBg[i]), x, y, z, 0, &t, k, k);
        const bool lock = compKind == 2 && ((i == 1 && !dy) || (i == 2 && !cu));   // PanelColor.GRAY: the picture in Color.GRAY, P_LOCK over it
        C2D_ImageTint pt; C2D_PlainImageTint(&pt, C(0, 0, 0, (u8)(255 * a)), lock ? 0.5f : 0.0f);
        C2D_DrawImageAtRotated(img(g_charsel, kPort[i]), x, y - 140 * kPanK * k, z + 0.001f, 0, &pt, k, k);
        if (lock) C2D_DrawImageAtRotated(img(g_charsel, spr::charsel::p_lock), x, y - 140 * kPanK * k, z + 0.0015f, 0, &t, k, k);
        C2D_DrawImageAtRotated(img(g_charsel, spr::charsel::panel_frame), x, y, z + 0.002f, 0, &t, k, k);
        if (hov) { additive(true); C2D_ImageTint h; C2D_PlainImageTint(&h, C(255, 255, 255, (u8)(60 * a)), 0);
                   C2D_DrawImageAtRotated(img(g_charsel, spr::charsel::panel_blue), x, y, z + 0.003f, 0, &h, k, k); additive(false); }
        const char* head = spr::kMenuPanelsText[kHead[i]];
        const float hy = y - 294 * kPanK * k;
        { ui::Fit fit(hf, head, 310 * kPanK + 4); ringMid(hf, head, x, hy, z + 0.004f, al(kGold, a), 1, kRingDark); }
        const char* desc = spr::kMenuPanelsText[kDesc[i]];
        float dw = dw0;                                              // the narrowest that adds no line: the lines come out even
        for (const int n = ui::wrappedLines(df, desc, dw0); dw > 40 && ui::wrappedLines(df, desc, dw - 1) == n;) dw -= 1;
        const float dy = std::floor(y + 130 * kPanK * k - dl * ui::lineHeight(df) / 2 + 0.5f);
        ui::drawWrapped(df, desc, x - dw / 2 + 1, dy + 1, dw, z + 0.0035f, C(0, 0, 0, (u8)(64 * a)), 1, false);
        ui::drawWrapped(df, desc, x - dw / 2, dy, dw, z + 0.004f, al(kCream, a), 1, false);
        a = a0;
    }
}
void compBottom(float z) {
    const float a = compA;
    C2D_DrawRectSolid(0, 0, z, 320, 240, C(0, 0, 0, (u8)(255 * a)));
    if (compMode == 0) { compPanels(z + 0.002f, a); if (state == COMPENDIUM || state == MENU) s.returnButton(z + 0.03f, tr("Return"), 0, state != COMPENDIUM); return; }
    if (compMode == 1) {
        for (size_t i = 0; i < libCards.size(); i++) {
            const float x = 4 + (i % 4) * 80.0f, y = kGridY + (i / 4) * 108.0f - compScroll;
            if (y > 240 || y + 105 < kGridY - 110 || i >= libArt.size() || libArt[i] <= 0) continue;
            const bool foc = s.buttonsMode && (int)i == libSel;           // under the focus: a size up, as a hovered card is
            const float w = 72 + 12 * (i < libGrow.size() ? libGrow[i] : foc);
            if (!libFitOk[i]) { libFit[i] = fitCard(libCards[i], 72); libFitOk[i] = 1; }
            CardGrow grow(72, 84); g_growFit = &libFit[i]; drawCardFace(libCards[i], x - (w - 72) / 2, y - (w - 72) * 0.7f, z + 0.003f + (i % 4) * 0.004f + (foc ? 0.004f : 0), w, a * libArt[i]);
            g_growFit = nullptr;
        }
        if (kSortY - compScroll > 0) {
            static const int kLab[4] = {0, 1, 3, 2};
            Screen::sortLabels(kLab, libSort, libSortPress, libAsc, kSortY - compScroll, z + 0.019f, a);
        }
        // ColorTabBar over the grid: the tabs, the picked one lit and the bar under them in its colour
        C2D_DrawRectSolid(0, 0, z + 0.02f, 320, kTabY + 12, C(0, 0, 0, (u8)(220 * a)));
        static const int kTab[kLibTabs] = {spr::charsel::tab_red, spr::charsel::tab_green, spr::charsel::tab_blue, spr::charsel::tab_purple, spr::charsel::tab_colorless, spr::charsel::tab_curse};
        static const u32 kBar[kLibTabs] = {C(160, 40, 40), C(60, 140, 50), C(3, 87, 133), C(95, 45, 130), C(150, 150, 150), C(70, 50, 80)};   // ColorTabBar.getBarColor: BLUE (0.01, 0.34, 0.52)
        C2D_DrawRectSolid(0, kTabY + 9, z + 0.021f, 320, 3, al(kBar[libTab], a));
        for (int i = 0; i < kLibTabs; i++) {
            const TabAt at = tabAt(i); C2D_ImageTint t; C2D_PlainImageTint(&t, i == libTab ? C(255, 255, 255, (u8)(255 * a)) : C(128, 128, 128, (u8)(255 * a)), 0);
            C2D_DrawImageAtRotated(img(g_charsel, kTab[i]), at.x, kTabY, z + 0.022f + (i == libTab ? 0.002f : 0), 0, &t, 0.86f * at.w / kTabW, 1);
            const char* tl = spr::kCardLibText[kLibTabText[i]];   // buttonLabelFont at 0.9: GOLD, GRAY when not picked
            ui::Fit fit(F_SMALL, tl, at.w - 18, 0.5f);
            ringMid(F_SMALL, tl, at.x, kTabY + 1, z + 0.025f, i == libTab ? al(kGold, a) : al(C(150, 150, 150), a), 1, kRingLabel);
        }
        // View Upgrade (SingleCardViewPopup's checkbox), bottom right
        C2D_DrawRectSolid(208, 206, z + 0.028f, 112, 34, C(0, 0, 0, (u8)(160 * a)));
        C2D_DrawImageAtRotated(img(g_sheet, spr::ui_checkbox), 224, 222, z + 0.029f, 0, nullptr, 0.8f, 0.8f);
        if (s.viewUpgrade) C2D_DrawImageAtRotated(img(g_sheet, spr::ui_tick), 224, 222, z + 0.03f, 0, nullptr, 0.8f, 0.8f);
        { const char* t = spr::kSingleCardViewText[6]; const ui::Font f = textWidth(F_SMALL, t) > 110 ? F_CARD : F_SMALL; ui::Fit fit(f, t, 78); drawText(f, t, 238, 222 - inkMid(f, 'n'), z + 0.03f, al(kGold, a), 0, true); }
        s.returnButton(z + 0.03f, tr("Return"), 0, state != COMPENDIUM);
        return;
    }
    const bool rel = compMode == 2;
    const auto& heads = rel ? relHead : potHead;
    for (auto& h : heads) {                              // renderList: the list's header (gold) and its line (cream)
        const float y = h.second - compScroll;
        if (y < -40 || y > 240) continue;
        const char* const* T = rel ? spr::kRelicViewText : spr::kPotionViewText;
        ringText(F_REG, T[1 + h.first * 2], 16, y - 1, z + 0.004f, al(kGold, a), 0, kRingLabel);   // buttonLabelFont
        ui::drawWrapped(F_BODY, T[2 + h.first * 2], 17, y + 17, 290, z + 0.0035f, C(0, 0, 0, (u8)(64 * a)), 0, false);   // cardDescFont_N: a shadow
        ui::drawWrapped(F_BODY, T[2 + h.first * 2], 16, y + 16, 290, z + 0.004f, al(kCream, a), 0, false);
    }
    const int n = rel ? (int)relList.size() : (int)potList.size();
    for (int i = 0; i < n; i++) {
        const float x = (rel ? relXs : potXs)[i], y = (rel ? relY : potY)[i] - compScroll;
        if (y < -30 || y > 270) continue;
        const int sel3 = rel ? relSel : potSel;
        if (i == sel3) s.rewardHalo(x, y, a, kGold);
        C2D_ImageTint t; C2D_AlphaImageTint(&t, sel3 < 0 || i == sel3 ? a : a * 0.55f);
        if (rel && isRelicLocked(relList[i]->id)) Screen::drawRelicLock(relList[i], x, y, z + 0.005f, 0.75f, sel3 < 0 || i == sel3 ? a : a * 0.55f);
        else if (rel) {
            const bool un = !seen::known('R', relList[i]->id);           // AbstractRelic.render: black on a light grey outline
            const u8 g = sel3 < 0 || i == sel3 ? 191 : 95;               // the rest dimmed: a darker outline, the black kept whole over it
            C2D_ImageTint o; C2D_PlainImageTint(&o, un ? C(g, g, g, (u8)(255 * a)) : C(0, 0, 0, (u8)(84 * a)), 1);
            if (un) C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * a)), 1);
            C2D_DrawImageAtRotated(Screen::relicImgL(relList[i]), x, y + 1, z + 0.005f, 0, &o, 0.75f * 1.06f, 0.75f * 1.06f);
            C2D_DrawImageAtRotated(Screen::relicImgL(relList[i]), x, y, z + 0.006f, 0, &t, 0.75f, 0.75f);
        } else C2D_DrawImageAtRotated(img(g_sheet, potionText(potList[i])->sprL), x, y, z + 0.006f, 0, &t, 0.9f, 0.9f);
    }
    s.returnButton(z + 0.03f, tr("Return"), 0, state != COMPENDIUM);
}
