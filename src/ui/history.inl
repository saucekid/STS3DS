// Run History, inside HomeUi (included by home.inl): RunHistoryScreen, RunHistoryPath, RunPathElement, TinyCard.
//
// The original is one tall page for the run viewed: the character, the result, the score, the path's icons (an act a row),
// the relics and the deck as tiny cards, with a dropdown for the runs and three for the filters. Two screens here:
//  - the list: the runs on the touch screen, newest first, two filters over them (the character, the result: each tap the
//    next choice; the three filters), and the run in focus summed up on the top one;
//  - a run: its path, relics and deck on the touch screen, to scroll and tap (or walk with the D-pad); what is picked shows
//    on the top screen: a floor's account (getTipDescriptionText), a relic or a card as in the Compendium. The arrows (or
//    L / R) step to the next run, as the original's.
// The runs come from the profile's history.txt (core/runhistory.h); the list holds their headings only.
C2D_SpriteSheet hisSheet = nullptr;
float hisA = 0;
std::vector<RunHeader> hisAll; std::vector<int> hisRuns;    // the profile's; those the filters pass (indices)
int hisCls = -1, hisWin = -1;                               // the filters: a class, 1 wins / 0 losses; -1 all
int hisSel = 0; bool hisOpen = false;                       // the run in focus; its own page is up
RunRecord hisRun; bool hisLoaded = false;
float hisScroll = 0, hisVel = 0, hisDragS = 0; int hisDragY = -1, hisTapX = 0, hisTapY = 0, hisPress = -1; bool hisMoved = false;
float hisListScroll = 0;
struct HisItem { char kind; int idx; float x, y, w, h; };   // 'f' a floor, 'r' a relic, 'c' a card: the box on the page
std::vector<HisItem> hisItems; int hisItem = -1; float hisH = 0, hisRelicY = 0, hisDeckY = 0;
struct HisCard { Card* c; int n; };
std::unique_ptr<Combat> hisC; std::vector<HisCard> hisCards; std::vector<const RelicDef*> hisRelics;
std::string hisRelicLine, hisDeckLine; int hisDeckN = 0;
static constexpr float kHisTop = 27, kHisRow = 36;

static std::string fmtText(const char* t, const std::string& a, const std::string& b = "") {   // String.format: %s %d, %1$s %2$d
    std::string o; int n = 0;
    for (const char* p = t; *p; p++) {
        if (*p != '%') { o += *p; continue; }
        p++; int k = n++;
        if (*p >= '1' && *p <= '9' && p[1] == '$') { k = *p - '1'; p += 2; }
        o += k ? b : a;
        if (!*p) break;
    }
    return o;
}
// MonsterHelper.getEncounterName: a group's name, or its one monster's
static const char* encounterName(const std::string& key) {
    static const struct { const char* key; int mixed; const char* id; } k[] = {
        {"Gremlin Gang", 0}, {"Large Slime", 1}, {"Exordium Thugs", 2}, {"Exordium Wildlife", 3}, {"Lots of Slimes", 4}, {"Small Slimes", 5}, {"2 Thieves", 6},
        {"3 Byrds", 7}, {"4 Byrds", 8}, {"3 Cultists", 9}, {"Chosen and Byrds", 10}, {"Sentry and Sphere", 11}, {"Centurion and Healer", 12},
        {"Shelled Parasite and Fungi", 13}, {"Masked Bandits", 14}, {"Colosseum Nobs", 15}, {"Colosseum Slavers", 16}, {"3 Shapes", 17}, {"Jaw Worm Horde", 18},
        {"4 Shapes", 19}, {"Sphere and 2 Shapes", 20}, {"2 Orb Walkers", 21}, {"Donu and Deca", 22}, {"3 Sentries", 23}, {"Cultist and Chosen", 24},
        {"Flame Bruiser 1 Orb", 25}, {"Flame Bruiser 2 Orb", 25}, {"Slaver and Parasite", 26}, {"Snecko and Mystics", 27}, {"Shield and Spear", 28},
        {"Blue Slaver", -1, "SlaverBlue"}, {"Red Slaver", -1, "SlaverRed"}, {"Jaw Worm", -1, "JawWorm"}, {"3 Louse", -1, "FuzzyLouseNormal"}, {"2 Louse", -1, "FuzzyLouseNormal"},
        {"2 Fungi Beasts", -1, "FungiBeast"}, {"The Mushroom Lair", -1, "FungiBeast"}, {"Gremlin Nob", -1, "GremlinNob"}, {"Lagavulin Event", -1, "Lagavulin"},
        {"The Guardian", -1, "TheGuardian"}, {"Slime Boss", -1, "SlimeBoss"}, {"Shell Parasite", -1, "Shelled Parasite"}, {"Spheric Guardian", -1, "SphericGuardian"},
        {"Snake Plant", -1, "SnakePlant"}, {"Book of Stabbing", -1, "BookOfStabbing"}, {"Gremlin Leader", -1, "GremlinLeader"}, {"Slavers", -1, "SlaverBoss"},
        {"Automaton", -1, "BronzeAutomaton"}, {"Collector", -1, "TheCollector"}, {"3 Darklings", -1, "Darkling"}, {"Spire Growth", -1, "Serpent"},
        {"Writhing Mass", -1, "WrithingMass"}, {"Giant Head", -1, "GiantHead"}, {"Time Eater", -1, "TimeEater"}, {"Awakened One", -1, "AwakenedOne"}, {"The Heart", -1, "CorruptHeart"}};
    for (auto& e : k) if (key == e.key) return e.mixed >= 0 ? spr::kMixedCombatNames[e.mixed] : monsterName(e.id);
    for (auto& e : spr::kMonsterNames) if (key == e.id) return e.name;
    return key.c_str();                                     // (Mysterious Sphere, Mind Bloom Boss Battle: the key reads as a name)
}
static std::string hisCardName(const std::string& id) {     // getCardNameFromMetricID
    const bool up = !id.empty() && id.back() == '+'; const std::string base = up ? id.substr(0, id.size() - 1) : id;
    const CardDef* d = findCardDef(base.c_str()); if (!d) return id;
    Card k; k.def = d; k.type = d->type;
    return std::string(cardName(&k)) + (up ? "+" : "");
}
static std::string hisRelicName(const std::string& id) { const RelicDef* d = findRelicDef(id.c_str()); const spr::RelicText* t = d ? Screen::relicText(d) : nullptr; return t ? t->name : id; }
static std::string hisDate(int64_t t) {                     // TEXT[34] "M/d/yyyy, h:mm a" (the console's clock is local time)
    const std::time_t tt = (std::time_t)t; const std::tm* m = std::gmtime(&tt); if (!m || t <= 0) return "";
    std::string out;
    for (const char* p = spr::kRunHistoryText[34]; *p;) {                                  // SimpleDateFormat
        int n = 1; while (p[n] == *p) n++;
        char b[16]; const int h12 = m->tm_hour % 12 ? m->tm_hour % 12 : 12;
        const int v = *p == 'M' ? m->tm_mon + 1 : *p == 'd' ? m->tm_mday : *p == 'y' ? (n == 2 ? m->tm_year % 100 : m->tm_year + 1900) : *p == 'h' ? h12 : *p == 'H' ? m->tm_hour : *p == 'm' ? m->tm_min : -1;
        if (*p == 'M' && n == 4) {                                                         // only Russian writes it out
            static const char* const kMonth[] = {"января", "февраля", "марта", "апреля", "мая", "июня",
                                                 "июля", "августа", "сентября", "октября", "ноября", "декабря"};
            out += kMonth[m->tm_mon % 12];
        } else if (v >= 0) { std::snprintf(b, sizeof b, "%0*d", std::min(n, 4), v); out += b; }
        else if (*p == 'a') out += m->tm_hour < 12 ? "AM" : "PM";
        else if (*p != '\'') out.append(p, n);
        p += n;
    }
    return out;
}
static const char* hisClsName(int c) { static const int k[4] = {0, 1, 2, 35}; return spr::kRunHistoryText[k[c & 3]]; }
static u32 hisClsColor(int c) { static const u32 k[4] = {C(255, 102, 102), C(127, 255, 0), C(135, 206, 235), C(238, 130, 238)}; return k[c & 3]; }
static std::string hisResult(const RunHeader& h) {          // specialModeText: " (Daily)", " (Ascension Level: N)"
    const std::string m = h.mode == 1 ? std::string(" (") + spr::kRunHistoryText[27] + ")" : h.asc > 0 ? std::string(" (") + spr::kRunHistoryText[5] + std::to_string(h.asc) + ")" : "";
    if (h.victory) return spr::kRunHistoryText[8] + m;
    if (h.killedBy.empty()) return fmtText(spr::kRunHistoryText[7], std::to_string(h.floor)) + m;
    return fmtText(spr::kRunHistoryText[6], std::to_string(h.floor), encounterName(h.killedBy)) + m;
}
static u32 hisResultColor(const RunHeader& h) { return h.victory ? C(127, 255, 0) : C(255, 101, 99); }   // GREEN_TEXT_COLOR, RED_TEXT_COLOR

void openHistory() {
    if (!hisSheet) hisSheet = C2D_SpriteSheetLoad("romfs:/gfx/history.t3x");
    state = HISTORY; hisA = 0; hisOpen = false; hisItem = -1; hisCls = hisWin = hisType = -1; s.retX = -400 * Screen::kRetK; s.retPress = false;
    hisAll = listRuns(Screen::histPath(Screen::saveSlot()).c_str());
    hisFilter();
}
void hisFilter() {
    hisRuns.clear(); hisSel = 0; hisListScroll = 0; hisVel = 0;
    for (int i = 0; i < (int)hisAll.size(); i++) if ((hisCls < 0 || hisAll[i].cls == hisCls) && (hisWin < 0 || (int)hisAll[i].victory == hisWin) &&
        (hisType < 0 || (hisType == 0 ? !hisAll[i].asc && hisAll[i].mode != 1 : hisType == 1 ? hisAll[i].asc > 0 : hisAll[i].mode == 1))) hisRuns.push_back(i);
    hisLoad();
}
// The run in focus read whole and laid out: the path 17 floors to a row (a row an act), the relics ten to a row, the deck in
// two columns, the same cards together (reloadCards: sorted by rarity, then name)
void hisLoad() {
    hisLoaded = false; hisItems.clear(); hisItem = -1; hisScroll = hisVel = 0;
    hisCards.clear(); hisRelics.clear(); hisRelicLine.clear(); hisDeckLine.clear(); hisDeckN = 0;
    evictCardArt([](const CardDef*) { return false; });
    if (hisSel >= (int)hisRuns.size()) return;
    hisLoaded = loadRun(Screen::histPath(Screen::saveSlot()).c_str(), hisAll[hisRuns[hisSel]], hisRun);
    if (!hisLoaded) return;
    float y = 8; int col = 0;
    for (int i = 0; i < (int)hisRun.path.size(); i++) {
        if (col == 17) { col = 0; y += 23; }
        hisItems.push_back({'f', i, 7 + col * 18.0f, y, 18, 22}); col++;
        const char n = hisRun.path[i].node;
        if (n == 'C' || n == 'H') { col = 0; if (i + 1 < (int)hisRun.path.size()) y += 23; }   // isActEndNode
    }
    y += hisRun.path.empty() ? 0 : 29;
    static const int kRelRar[] = {17, 15, 14, 18, 13, 12, 11};                    // Boss, Special, Rare, Shop, Uncommon, Common, Starter
    static const RelicTier kRelTier[] = {RelicTier::Boss, RelicTier::Special, RelicTier::Rare, RelicTier::Shop, RelicTier::Uncommon, RelicTier::Common, RelicTier::Starter};
    auto counted = [](std::string& l, int n, const char* what) { if (n) { if (!l.empty()) l += ", "; l += std::to_string(n) + " " + what; } };   // COUNT_WITH_LABEL
    for (auto& id : hisRun.relics) if (const RelicDef* d = findRelicDef(id.c_str())) hisRelics.push_back(d);
    for (int k = 0; k < 7; k++) { int n = 0; for (auto* d : hisRelics) n += d->tier == kRelTier[k]; counted(hisRelicLine, n, spr::kRunHistoryText[kRelRar[k]]); }
    hisRelicY = y; y += 18;
    for (int i = 0; i < (int)hisRelics.size(); i++) hisItems.push_back({'r', i, 9 + (i % 10) * 30.2f, y + (i / 10) * 30.0f, 30, 30});
    y += ((int)hisRelics.size() + 9) / 10 * 30.0f + 6;
    hisC = std::make_unique<Combat>();
    static const int kCardRar[] = {15, 14, 13, 12, 11, 16};                       // Special, Rare, Uncommon, Common, Starter, Curse
    static const CardRarity kCR[] = {CardRarity::Special, CardRarity::Rare, CardRarity::Uncommon, CardRarity::Common, CardRarity::Basic, CardRarity::Curse};
    for (auto& id : hisRun.deck) {
        const bool up = !id.empty() && id.back() == '+';
        const CardDef* d = findCardDef((up ? id.substr(0, id.size() - 1) : id).c_str()); if (!d) continue;
        hisDeckN++;
        bool had = false; for (auto& k : hisCards) if (k.c->def == d && (k.c->upgraded != 0) == up) { k.n++; had = true; break; }
        if (!had) hisCards.push_back({hisC->makeCard(d, up), 1});
    }
    auto rank = [](const Card* k) { for (int i = 0; i < 6; i++) if (kCR[i] == k->def->rarity) return i; return 6; };
    std::stable_sort(hisCards.begin(), hisCards.end(), [&](const HisCard& a, const HisCard& b) {
        const int ra = rank(a.c), rb = rank(b.c); return ra != rb ? ra < rb : std::strcmp(cardName(a.c), cardName(b.c)) < 0; });
    for (int k = 0; k < 6; k++) { int n = 0; for (auto& e : hisCards) if (e.c->def->rarity == kCR[k]) n += e.n; counted(hisDeckLine, n, spr::kRunHistoryText[kCardRar[k]]); }
    hisDeckY = y; y += 19;
    for (int i = 0; i < (int)hisCards.size(); i++) hisItems.push_back({'c', i, 6 + (i % 2) * 155.0f, y + (i / 2) * 22.0f, 153, 22});
    y += ((int)hisCards.size() + 1) / 2 * 22.0f;
    hisH = y + 56;                                          // clear of Return
}
float hisMax() const { return std::max(0.0f, hisOpen ? hisH - (240 - kHisTop) : hisRuns.size() * kHisRow + 56 - (240 - kHisTop)); }
float& hisPos() { return hisOpen ? hisScroll : hisListScroll; }
void hisShow() {                                            // keep what the D-pad is on in view
    float y0, y1;
    if (hisOpen) { if (hisItem < 0) return; y0 = hisItems[hisItem].y - 22; y1 = hisItems[hisItem].y + hisItems[hisItem].h + 54; }
    else { y0 = hisSel * kHisRow; y1 = y0 + kHisRow + 54; }
    float& p = hisPos(); hisVel = 0;
    if (y1 - p > 240 - kHisTop) p = y1 - (240 - kHisTop);
    if (y0 < p) p = y0;
    p = std::max(0.0f, std::min(hisMax(), p));
}
void hisStep(int d) {                                       // the arrows: the next run of those listed
    const int n = hisSel + d; if (n < 0 || n >= (int)hisRuns.size()) return;
    sfx::play("UI_CLICK_1"); hisSel = n; hisLoad(); if (!hisOpen) hisShow();
}
void hisBack() {
    sfx::play("UI_CLICK_1");
    if (hisOpen && hisItem >= 0) { hisItem = -1; return; }
    if (hisOpen) { hisOpen = false; s.retX = -400 * Screen::kRetK; hisShow(); return; }
    openPanels(1); compA = 1;                               // MenuPanelScreen.refresh
    hisItems.clear(); hisCards.clear(); hisC.reset(); hisLoaded = false;
    evictCardArt([](const CardDef*) { return false; });
}
void hisEnter() { if (!hisLoaded) return; sfx::play("UI_CLICK_1"); hisOpen = true; hisItem = -1; hisScroll = hisVel = 0; s.retX = -400 * Screen::kRetK; }
void hisPick(int i) { hisItem = i; sfx::play("UI_CLICK_1"); }
void hisNextFilter(int which) {
    sfx::play("UI_CLICK_1");
    if (which == 0) hisCls = hisCls + 1 >= kClassCount ? -1 : hisCls + 1;
    else if (which == 2) hisType = hisType >= 2 ? -1 : hisType + 1;   // Any Game Type, Only Normal, Only Ascension, Only Daily Challenge
    else hisWin = hisWin < 0 ? 1 : hisWin == 1 ? 0 : -1;    // Wins and Losses, Wins, Losses
    hisFilter();
}
int hisType = -1;                                           // runTypeFilter: 0 normal, 1 ascension, 2 daily
int hisZone(int px, int py) const {                         // the bar at the top: 0 / 1 / 2 its thirds, or 0 / 1 the arrows; -1 none
    if (py >= kHisTop) return -1;
    if (!hisOpen) return px < 107 ? 0 : px < 214 ? 1 : 2;
    return px < 60 ? 0 : px > 260 ? 1 : -1;
}
void hisInput(u32 down, u32 up, u32 held, const touchPosition& tp) {
    if (down & KEY_TOUCH) {
        hisPress = -1; hisDragY = -1;
        if (Screen::onReturn(tp.px, tp.py)) s.retPress = true;
        else if (tp.py < kHisTop) hisPress = hisZone(tp.px, tp.py);
        else { hisDragY = tp.py; hisDragS = hisPos(); hisTapX = tp.px; hisTapY = tp.py; hisMoved = false; hisVel = 0; }
        lastX = tp.px; lastY = tp.py;
    }
    if (held & KEY_TOUCH) {
        if (hisDragY >= 0) {
            if (std::abs(tp.py - hisTapY) > 6) hisMoved = true;
            if (hisMoved) { const float ns = std::max(0.0f, std::min(hisMax(), hisDragS - (tp.py - hisDragY))); hisVel = (ns - hisPos()) * 60; hisPos() = ns; }
        }
        lastX = tp.px; lastY = tp.py;
    }
    if (up & KEY_TOUCH) {
        const bool tap = hisDragY >= 0 && !hisMoved; hisDragY = -1;
        const int z = hisPress; hisPress = -1;
        if (s.retPress) { s.retPress = false; if (Screen::onReturn(lastX, lastY)) { if (hisOpen) hisItem = -1; hisBack(); } return; }
        if (z >= 0 && hisZone(lastX, lastY) == z) { if (hisOpen) hisStep(z ? 1 : -1); else hisNextFilter(z); return; }
        if (tap && !hisOpen) {
            const int i = (int)std::floor((hisTapY - kHisTop + hisListScroll) / kHisRow);
            if (i >= 0 && i < (int)hisRuns.size()) { if (i == hisSel) hisEnter(); else { hisSel = i; hisLoad(); sfx::play("UI_CLICK_1"); } }
        } else if (tap) {
            const float x = hisTapX, y = hisTapY - kHisTop + hisScroll; int hit = -1;
            for (int i = 0; i < (int)hisItems.size(); i++) { const HisItem& e = hisItems[i]; if (x >= e.x && x < e.x + e.w && y >= e.y && y < e.y + e.h) hit = i; }
            if (hit >= 0 && hit != hisItem) hisPick(hit); else if (hisItem >= 0) { hisItem = -1; sfx::play("UI_CLICK_1"); }
        }
        return;
    }
    if (down & KEY_B) { hisBack(); return; }
    if (down & (KEY_L | KEY_R)) { hisStep(down & KEY_R ? 1 : -1); return; }
    if (!hisOpen) {
        if (down & (KEY_DUP | KEY_DDOWN)) { const int n = hisSel + (down & KEY_DDOWN ? 1 : -1); if (n >= 0 && n < (int)hisRuns.size()) { sfx::play("UI_HOVER"); hisSel = n; hisLoad(); hisShow(); } }
        if (down & KEY_X) hisNextFilter(0);
        if (down & KEY_Y) hisNextFilter(1);
        if (down & (KEY_DLEFT | KEY_DRIGHT)) hisNextFilter(2);
        if (down & KEY_A) hisEnter();
        return;
    }
    const int dx = down & KEY_DRIGHT ? 1 : down & KEY_DLEFT ? -1 : 0, dy = dx ? 0 : down & KEY_DDOWN ? 1 : down & KEY_DUP ? -1 : 0;
    if ((dx || dy) && !hisItems.empty()) {
        if (hisItem < 0) { hisItem = 0; sfx::play("UI_HOVER"); hisShow(); return; }
        const HisItem& a = hisItems[hisItem]; int best = -1; float bd = 1e9f;
        for (int i = 0; i < (int)hisItems.size(); i++) {
            const HisItem& b = hisItems[i]; const float ex = b.x + b.w / 2 - a.x - a.w / 2, ey = b.y + b.h / 2 - a.y - a.h / 2;
            if (dx ? ex * dx <= 1 || std::fabs(ey) > 2 : ey * dy <= 4) continue;         // sideways: its own row; up and down: the nearest row, then column
            const float d = dx ? std::fabs(ex) : std::fabs(ey) * 100 + std::fabs(ex);
            if (d < bd) { bd = d; best = i; }
        }
        if (best >= 0) { hisItem = best; sfx::play("UI_HOVER"); hisShow(); }
    }
}

// ---- drawing
static int hisIcon(const FloorRecord& f, bool big) {        // imageForType
    int i;
    if (f.node == '?') i = f.room == 'M' || f.room == 'E' ? spr::history::umonster_s : f.room == '$' ? spr::history::ushop_s : f.room == 'T' ? spr::history::uchest_s : spr::history::event_s;
    else switch (f.node) {
        case 'M': i = spr::history::monster_s; break; case 'E': i = spr::history::elite_s; break; case 'R': i = spr::history::rest_s; break;
        case '$': i = spr::history::shop_s; break; case 'T': i = spr::history::chest_s; break; case 'B': i = spr::history::boss_s; break;
        case 'C': i = spr::history::bosschest_s; break; default: i = spr::history::event_s; break;   // the Heart's: imageForType's default
    }
    return i + (big ? 1 : 0);
}
static const char* hisRoomName(const FloorRecord& f) {      // stringForType
    const char* const* T = spr::kRunPathText;
    if (f.node == '?') return f.room == 'M' || f.room == 'E' ? T[9] : f.room == '$' ? T[10] : f.room == 'T' ? T[11] : T[3];
    switch (f.node) { case 'M': return T[1]; case 'E': return T[2]; case 'R': return T[7]; case '$': return T[8]; case 'T': return T[5]; case 'B': return T[4]; case 'C': return T[6];
                      case 'H': return monsterName("CorruptHeart"); default: return T[0]; }
}
// RunPathElement.getTipDescriptionText in two columns: what the floor was and did; what it gave and what was passed over
void hisFloorText(const FloorRecord& f, std::string& l, std::string& r) const {
    const char* const* T = spr::kRunPathText; const std::string NL = " NL ";
    auto add = [&](std::string& s, const std::string& t) { if (!s.empty()) s += NL; s += t; };
    add(l, fmtText(T[16], std::to_string(f.hp), std::to_string(f.maxHp))); add(l, fmtText(T[17], std::to_string(f.gold)));
    std::vector<std::string> got, skip, gone, up; bool bowl = false;
    for (auto& n : f.notes) {
        const std::string id = n.substr(1);
        switch (n[0]) {
        case 'a': got.push_back(T[22] + hisCardName(id)); break; case 'r': got.push_back(T[23] + hisRelicName(id)); break;
        case 'p': { const PotionDef* p = findPotion(id.c_str()); got.push_back(T[24] + std::string(p ? potionText(p)->name : id.c_str())); break; }
        case 'b': bowl = true; break; case 's': skip.push_back(T[22] + hisCardName(id)); break;
        case '-': gone.push_back(fmtText(T[28], hisCardName(id))); break; case '+': up.push_back(fmtText(T[27], hisCardName(id))); break;
        case 'l': gone.push_back(fmtText(T[45], hisRelicName(id))); break;
        }
    }
    if (!f.event.empty()) {
        const char* nm = f.event.c_str(); for (auto& e : spr::kEventTexts) if (f.event == e.key) nm = e.name;
        add(l, ""); add(l, nm);
        if (f.fight.empty()) {                              // what it did to the player: the floor's difference
            const int dm = f.maxHp - f.maxHp0, dh = f.hp - f.hp0, dg = f.gold - f.gold0;
            if (dm < 0) add(l, T[34] + fmtText(T[35], std::to_string(-dm)));
            if (dh < 0 && !(dm < 0 && f.hp == f.maxHp)) add(l, T[33] + fmtText(T[42], std::to_string(-dh)));
            if (dg < 0) add(l, T[32] + fmtText(T[17], std::to_string(-dg)));
            if (dm > 0) add(l, T[37] + fmtText(T[35], std::to_string(dm)));
            if (dh > 0) add(l, T[36] + fmtText(T[39], std::to_string(dh)));
            if (dg > 0) add(l, T[37] + fmtText(T[17], std::to_string(dg)));
            if (!dm && !dh && !dg && f.notes.empty()) add(l, T[38]);
        }
    }
    if (!f.fight.empty()) { add(l, ""); add(l, encounterName(f.fight)); add(l, fmtText(T[14], std::to_string(f.damage))); add(l, fmtText(T[15], std::to_string(f.turns))); }
    if (!f.rest.empty()) {
        add(l, "");
        if (f.rest == "REST") add(l, T[26]); else if (f.rest == "DIG") add(l, T[29]); else if (f.rest == "RECALL") add(l, T[46]);
        else if (f.rest.compare(0, 4, "LIFT") == 0) add(l, fmtText(T[30], f.rest.size() > 5 ? f.rest.substr(5) : "", "3"));
    }
    if (!up.empty() || !gone.empty()) add(l, "");
    for (auto& t : up) add(l, t);
    for (auto& t : gone) add(l, t);
    if (!got.empty() || bowl) { add(r, f.room == '$' && !bowl ? T[31] : T[18]); for (auto& t : got) add(r, t); if (bowl) add(r, std::string(T[25]) + T[21]); }
    if (!skip.empty()) { if (!r.empty()) add(r, ""); add(r, T[19]); for (auto& t : skip) add(r, t); }
}
void hisSprite(int id, float x, float y, float z, float a, u32 tint = 0, float k = 1) {   // centred; tint: the art times it
    C2D_ImageTint t; if (tint) { C2D_PlainImageTint(&t, al(tint, a), 1); t.corners[0].blend = t.corners[1].blend = t.corners[2].blend = t.corners[3].blend = 1; } else C2D_AlphaImageTint(&t, a);
    drawCentred(img(hisSheet, id), x, y, z, 0, &t, k, k);
}
static ui::Font hisFit(const char* t, float w, std::initializer_list<ui::Font> fs) { ui::Font f = *fs.begin(); for (ui::Font e : fs) { f = e; if (ui::textWidth(e, t) <= w) break; } return f; }
void hisTop(float z) {
    const float a = hisA;
    C2D_DrawRectSolid(-8, 0, z, 416, 240, C(0, 0, 0, (u8)(248 * a)));
    if (hisRuns.empty() || !hisLoaded) {                    // no run: TEXT[4], "NL" its line break
        std::string t = hisAll.empty() || !hisRuns.empty() ? spr::kRunHistoryText[4] : tr("No runs match the filters.");
        const size_t n = t.find(" NL "); shadowedMid(F_LABEL, spr::kMenuPanelsText[24], 200, 70, z + 0.002f, al(kGold, a), 1);
        shadowedMid(F_REG, t.substr(0, n).c_str(), 200, 112, z + 0.002f, al(kCream, a), 1);
        if (n != std::string::npos) shadowedMid(F_REG, t.substr(n + 4).c_str(), 200, 134, z + 0.002f, al(kCream, a), 1);
        return;
    }
    if (hisOpen && hisItem >= 0) {
        const HisItem& e = hisItems[hisItem];
        if (e.kind == 'c') { s.inspectBody(hisCards[e.idx].c, z + 0.005f, 15); return; }
        if (e.kind == 'r') { s.relicPopup(hisRelics[e.idx], a, false, false); return; }
        const FloorRecord& f = hisRun.path[e.idx];
        hisSprite(hisIcon(f, true), 32, 28, z + 0.003f, a);
        ringMid(F_LABEL, fmtText(spr::kRunPathText[13], std::to_string(f.floor)).c_str(), 60, 20, z + 0.003f, al(kGold, a), 0, kRingDark);
        shadowedMid(F_REG, hisRoomName(f), 60, 39, z + 0.003f, al(kCream, a));
        C2D_DrawRectSolid(14, 53, z + 0.002f, 372, 1, C(200, 170, 90, (u8)(160 * a)));
        std::string l, r; hisFloorText(f, l, r);
        for (int k = 0; k < 2; k++) {
            const std::string& t = k ? r : l; if (t.empty()) continue;
            std::vector<TextLine> tl; ui::Font tf; float lh; fitRich(tl, tf, lh, t.c_str(), 180, 176);
            drawRuns(tl, tf, k ? 208 : 18, 60, lh, z + 0.004f, a, 0, true);
        }
        return;
    }
    const RunRecord& h = hisRun; const char* const* T = spr::kRunHistoryText;
    ringMid(F_LABEL, hisClsName(h.cls), 14, 16, z + 0.003f, al(kGold, a), 0, kRingDark);      // charTitleFont
    shadowedMid(F_BODY, hisDate(h.time).c_str(), 386, 16, z + 0.003f, al(kCream, a), 2);
    const std::string res = hisResult(h);
    const ui::Font rf = hisFit(res.c_str(), 372, {F_REG, F_BODY, F_DESC});
    shadowedMid(rf, res.c_str(), 14, 37, z + 0.003f, al(hisResultColor(h), a));
    if (h.victory) {                                        // TIMER_ICON and the time it took, a victory's only
        const float tx = 14 + ui::textWidth(rf, res.c_str()) + 14;
        hisSprite(spr::history::timer, tx, 37, z + 0.003f, a); shadowedMid(F_REG, statTime(h.playtime).c_str(), tx + 11, 37, z + 0.003f, al(kCream, a));
    }
    shadowedMid(F_BODY, fmtText(T[22], std::to_string(h.score)).c_str(), 14, 55, z + 0.003f, al(kGold, a));
    const std::string seed = fmtText(T[h.seedSet ? 33 : 32], seedToString(h.seed));
    shadowedMid(hisFit(seed.c_str(), 200, {F_BODY, F_DESC}), seed.c_str(), 386, 55, z + 0.003f, al(h.seedSet ? C(135, 206, 235) : kCream, a), 2);
    C2D_DrawRectSolid(14, 67, z + 0.002f, 372, 1, C(200, 170, 90, (u8)(160 * a)));
    float y = 72;
    { int col = 0; const int n = (int)h.path.size();        // the path, an act a row
      for (int i = 0; i < n; i++) {
          if (col == 17) { col = 0; y += 20; }
          hisSprite(hisIcon(h.path[i], false), 24 + col * 22.0f, y + 10, z + 0.003f, a); col++;
          if ((h.path[i].node == 'C' || h.path[i].node == 'H') && i + 1 < n) { col = 0; y += 20; }
      }
      if (n) y += 23; }
    for (int k = 0; k < 2; k++) {                           // "Relics (n):" and the counts by rarity
        const std::string head = fmtText(T[21], T[k ? 9 : 10], std::to_string(k ? hisDeckN : (int)hisRelics.size()));
        const std::string& line = k ? hisDeckLine : hisRelicLine;
        shadowed(F_BOLD, head.c_str(), 14, y, z + 0.003f, al(kGold, a));
        const float hx = 14 + ui::textWidth(F_BOLD, head.c_str()) + 6, w = 386 - hx;
        const ui::Font f = ui::textWidth(F_BODY, line.c_str()) <= w ? F_BODY : F_DESC;
        ui::drawWrapped(f, line.c_str(), hx + 1, y + 2, w, z + 0.0025f, C(0, 0, 0, (u8)(64 * a)), 0, false);
        const float dh = ui::drawWrapped(f, line.c_str(), hx, y + 1, w, z + 0.003f, al(kCream, a), 0, false);
        y += std::max(18.0f, dh + 4);
    }
}
void hisTiny(const HisCard& e, float x, float y, float z, float a, bool on) {   // TinyCard.render
    const CardColor cc = e.c->def->color; u32 bg, ds;
    switch (cc) {
    case CardColor::Red: bg = C(213, 35, 35); ds = C(96, 50, 50); break; case CardColor::Green: bg = C(106, 212, 91); ds = C(53, 87, 57); break;
    case CardColor::Blue: bg = C(105, 192, 255); ds = C(84, 125, 173); break; case CardColor::Purple: bg = C(157, 57, 227); ds = C(96, 18, 176); break;
    case CardColor::Curse: bg = C(59, 56, 60); ds = C(27, 27, 27); break; default: bg = C(122, 122, 122); ds = C(64, 64, 64); break;
    }
    const float cx = x + 11, cy = y + 11; const CardRarity r = e.c->def->rarity;
    hisSprite(spr::history::tc_back, cx, cy, z, a, bg); hisSprite(spr::history::tc_desc, cx, cy, z, a, ds);
    hisSprite(spr::history::tc_pshadow, cx, cy, z, a);
    hisSprite(e.c->type == CardType::Attack ? spr::history::tc_attack : e.c->type == CardType::Power ? spr::history::tc_power : spr::history::tc_skill, cx, cy, z, a);
    hisSprite(spr::history::tc_bshadow, cx, cy, z, a);
    hisSprite(spr::history::tc_banner, cx, cy, z, a, r == CardRarity::Uncommon ? C(140, 240, 246) : r == CardRarity::Rare ? C(249, 213, 103) : C(174, 174, 174));
    std::string t = (e.n > 1 ? std::to_string(e.n) + " x " : "") + cardName(e.c) + upMark(e.c);
    const ui::Font f = hisFit(t.c_str(), 126, {F_BODY, F_DESC});
    if (ui::textWidth(f, t.c_str()) > 126) { while (t.size() > 4 && ui::textWidth(f, (t + "...").c_str()) > 126) t.pop_back(); t += "..."; }
    shadowedMid(f, t.c_str(), x + 26, cy, z + 0.001f, al(on ? kGold : e.c->upgraded ? C(127, 255, 0) : kCream, a));
}
void hisBottom(float z) {
    const float a = hisA; const char* const* T = spr::kRunHistoryText;
    if (hisDragY < 0 && std::fabs(hisVel) > 1) { float& p = hisPos(); p = std::max(0.0f, std::min(hisMax(), p + hisVel / 60)); hisVel *= 0.9f; }   // the fling after a drag
    C2D_DrawRectSolid(0, 0, z, 320, 240, C(0, 0, 0, (u8)(255 * a)));
    const u32 rule = C(200, 170, 90, (u8)(120 * a));
    if (!hisOpen) {
        for (int i = 0; i < (int)hisRuns.size(); i++) {
            const float y = kHisTop + i * kHisRow - hisListScroll; if (y < -kHisRow || y > 240) continue;
            const RunHeader& h = hisAll[hisRuns[i]];
            if (i == hisSel) C2D_DrawRectSolid(3, y + 1, z + 0.001f, 314, kHisRow - 2, C(70, 62, 40, (u8)(200 * a)));
            C2D_DrawRectSolid(3, y + 4, z + 0.002f, 3, kHisRow - 8, al(hisClsColor(h.cls), a));
            shadowedMid(F_BOLD, hisClsName(h.cls), 13, y + 11, z + 0.003f, al(i == hisSel ? kGold : kCream, a));
            shadowedMid(F_BOLD, std::to_string(h.score).c_str(), 311, y + 11, z + 0.003f, al(kGold, a), 2);
            const std::string d = hisDate(h.time), r = hisResult(h);
            shadowedMid(F_DESC, d.c_str(), 311, y + 26, z + 0.003f, al(C(170, 170, 170), a), 2);
            const float w = 311 - ui::textWidth(F_DESC, d.c_str()) - 8 - 13; std::string t = r;
            if (ui::textWidth(F_DESC, t.c_str()) > w) { while (t.size() > 4 && ui::textWidth(F_DESC, (t + "...").c_str()) > w) t.pop_back(); t += "..."; }
            shadowedMid(F_DESC, t.c_str(), 13, y + 26, z + 0.003f, al(hisResultColor(h), a));
            C2D_DrawRectSolid(8, y + kHisRow - 1, z + 0.002f, 304, 1, C(255, 255, 255, (u8)(24 * a)));
        }
        C2D_DrawRectSolid(0, 0, z + 0.006f, 320, kHisTop - 1, C(14, 17, 22, (u8)(255 * a))); C2D_DrawRectSolid(0, kHisTop - 1, z + 0.006f, 320, 1, rule);
        const char* fl[3] = {hisCls < 0 ? T[23] : hisClsName(hisCls), hisWin < 0 ? T[24] : hisWin ? T[25] : T[26], T[29 + hisType]};
        for (int k = 0; k < 3; k++) {                       // the dropdowns' boxes: a tap takes the next choice
            const float x = 3 + k * 105.5f, w = 103; const bool on = hisPress == k;
            C2D_DrawRectSolid(x, 3, z + 0.007f, w, 20, on ? C(70, 80, 92, (u8)(255 * a)) : C(40, 48, 58, (u8)(255 * a)));
            const float tx = x + (s.buttonsMode ? 19 : 5);
            if (s.buttonsMode) { C2D_ImageTint kt; C2D_AlphaImageTint(&kt, a); C2D_DrawImageAt(img(g_sheet, k == 2 ? spr::btn_lr : k ? spr::btn_y : spr::btn_x), x + 2, 5, z + 0.008f, &kt, 0.9f, 0.9f); }
            const float fw = x + w - 14 - tx; const ui::Font ff = hisFit(fl[k], fw, {F_BODY, F_DESC, F_CARD}); ui::Fit fit(ff, fl[k], fw);
            shadowedMid(ff, fl[k], tx, 13, z + 0.008f, al(kCream, a));
            const float ax = x + w - 7; C2D_DrawTriangle(ax - 4, 10.5f, al(kGold, a), ax + 4, 10.5f, al(kGold, a), ax, 15.5f, al(kGold, a), z + 0.008f);
        }
    } else {
        const float o = kHisTop - hisScroll;
        for (int i = 0; i < (int)hisItems.size(); i++) {
            const HisItem& e = hisItems[i]; const float y = o + e.y; if (y > 240 || y + e.h < 0) continue;
            const bool on = i == hisItem;
            if (e.kind == 'f') { if (!on) hisSprite(hisIcon(hisRun.path[e.idx], false), e.x + 9, y + 11, z + 0.003f, a); }
            else if (e.kind == 'r') {
                const float x = e.x + 15, cy = y + 15, k = on ? 0.68f : 0.6f;
                if (on) s.rewardHalo(x, cy, a, kGold);
                C2D_ImageTint sh, t; C2D_PlainImageTint(&sh, C(0, 0, 0, (u8)(84 * a)), 1); C2D_AlphaImageTint(&t, a);
                C2D_DrawImageAtRotated(Screen::relicImgL(hisRelics[e.idx]), x, cy + 1, z + 0.005f, 0, &sh, k * 1.06f, k * 1.06f);
                C2D_DrawImageAtRotated(Screen::relicImgL(hisRelics[e.idx]), x, cy, z + 0.005f, 0, &t, k, k);
            } else { if (on) C2D_DrawRectSolid(e.x - 2, y, z + 0.002f, e.w, e.h, C(70, 62, 40, (u8)(200 * a))); hisTiny(hisCards[e.idx], e.x, y, z + 0.003f, a, on); }
        }
        if (hisItem >= 0 && hisItems[hisItem].kind == 'f') {   // the picked floor over its neighbours, twice the size
            const HisItem& e = hisItems[hisItem]; const float x = std::max(20.0f, std::min(300.0f, e.x + 9)), y = o + e.y + 11;
            s.rewardHalo(x, y, a, kGold); hisSprite(hisIcon(hisRun.path[e.idx], true), x, y, z + 0.0055f, a, 0, 0.8f);
        }
        shadowed(F_BOLD, fmtText(T[21], T[10], std::to_string(hisRelics.size())).c_str(), 9, o + hisRelicY, z + 0.003f, al(kGold, a));
        shadowed(F_BOLD, fmtText(T[21], T[9], std::to_string(hisDeckN)).c_str(), 9, o + hisDeckY, z + 0.003f, al(kGold, a));
        C2D_DrawRectSolid(0, 0, z + 0.006f, 320, kHisTop - 1, C(14, 17, 22, (u8)(255 * a))); C2D_DrawRectSolid(0, kHisTop - 1, z + 0.006f, 320, 1, rule);
        char b[80]; std::snprintf(b, sizeof b, tr("Run %d of %d"), hisSel + 1, (int)hisRuns.size());
        shadowedMid(F_BOLD, b, 160, 13, z + 0.008f, al(kGold, a), 1);
        for (int k = 0; k < 2; k++) {                       // renderArrows: only where there is a run that way
            if (k ? hisSel + 1 >= (int)hisRuns.size() : hisSel == 0) continue;
            const float ax = k ? 290 : 30, q = hisPress == k ? 0.9f : 1, d = (k ? 1 : -1) * 7 * q;
            C2D_DrawTriangle(ax + d, 13, al(kCream, a), ax - d, 13 - 8 * q, al(kCream, a), ax - d, 13 + 8 * q, al(kCream, a), z + 0.008f);
        }
    }
    if (state == HISTORY || state == MENU) s.returnButton(z + 0.01f, T[3], 0, state != HISTORY);
}
