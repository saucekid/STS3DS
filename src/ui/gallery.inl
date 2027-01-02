// The menu's top screens while the touch screen has the panels or a list (port), inside HomeUi (included by home.inl):
// a painting (Play, Statistics), the four characters side by side (the character select), and the Compendium's cards, relics
// and potions on show.
std::unique_ptr<Combat> galC; std::vector<Card*> galCards; std::vector<const RelicDef*> galRel; std::vector<const PotionDef*> galPot;
int galCount[3] = {}, galSeen[2] = {}; float galT = 0;               // cards, relics, potions; those met in a run
void galleryFill() {
    galT = 0; if (galC) return;
    galC = std::make_unique<Combat>(); galCards.clear(); galRel.clear(); galPot.clear();
    galSeen[0] = galSeen[1] = 0;
    std::vector<const CardDef*> cs; std::vector<const RelicDef*> rs; std::vector<const PotionDef*> ps;
    for (int i = 0; i < kCardLibraryOrderCount; i++) {
        const CardDef& d = kCardDefs[kCardLibraryOrder[i]]; bool in = false; for (CardColor k : kLibColor) in |= d.color == k;
        if (!in) continue;
        galCount[0]++; galSeen[0] += seen::has('C', d.id);
        if (d.color != CardColor::Curse && d.type != CardType::Status && d.rarity != CardRarity::Basic && !isCardLocked(d.id)) cs.push_back(&d);
    }
    galCount[0] = 0; for (int i = 0; i < kCardLibraryOrderCount; i++) for (CardColor k : kLibColor) galCount[0] += kCardDefs[kCardLibraryOrder[i]].color == k;
    galCount[1] = 0; for (int i = 0; i < kRelicDefCount; i++) if (relicShown(kRelicDefs[i])) { galCount[1]++; galSeen[1] += seen::has('R', kRelicDefs[i].id); if (!isRelicLocked(kRelicDefs[i].id)) rs.push_back(&kRelicDefs[i]); }
    galCount[2] = 0; for (int i = 0; i < kPotionCount; i++) if (potionText(&kPotions[i])) { galCount[2]++; ps.push_back(&kPotions[i]); }
    auto take = [](auto& v, int n) { for (int i = 0; i < n && i < (int)v.size(); i++) std::swap(v[i], v[i + std::rand() % (v.size() - i)]); if ((int)v.size() > n) v.resize(n); };
    take(cs, 999); take(rs, 999); take(ps, 5);           // shuffled; those met in a run first, the rest as the lists show them
    std::stable_partition(cs.begin(), cs.end(), [](const CardDef* d) { return seen::known('C', d->id); });
    std::stable_partition(rs.begin(), rs.end(), [](const RelicDef* d) { return seen::known('R', d->id); });
    if (cs.size() > 5) cs.resize(5);
    if (rs.size() > 9) rs.resize(9);
    for (auto* d : cs) { galCards.push_back(galC->makeCard(d)); galCards.back()->unseen = !seen::known('C', d->id); }
    galRel = rs; galPot = ps;
}
void galleryDrop() { galCards.clear(); galC.reset(); }
void galRelic(int i, float x, float y, float z, float k, float a) {
    y += Screen::bob(i); const C2D_Image im = Screen::relicImgL(galRel[i]);
    const bool un = !seen::known('R', galRel[i]->id);
    C2D_ImageTint o; C2D_PlainImageTint(&o, un ? C(191, 191, 191, (u8)(255 * a)) : C(0, 0, 0, (u8)(130 * a)), 1); drawCentred(im, x + (un ? 0 : 1), y + (un ? 0 : 3), z, 0, &o, k * (un ? 1.08f : 1.04f), k * (un ? 1.08f : 1.04f));
    C2D_ImageTint t; if (un) C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * a)), 1); else C2D_AlphaImageTint(&t, a); drawCentred(im, x, y, z + 0.001f, 0, &t, k, k);
}
void galCountLine(int kind, float x, float y, float z, float a) {    // "123 / 364 seen"; the potions aren't tracked: their number
    char b[80]; if (kind < 2) std::snprintf(b, sizeof b, tr("%d / %d seen"), galSeen[kind], galCount[kind]); else std::snprintf(b, sizeof b, tr("%d potions"), galCount[2]);
    ringMid(F_BODY, b, x, y, z, al(kCream, a), 1, kRingDark);
}
void galleryTop(int mode, float z, float a) {                        // mode 0 all three, over their panels; 1-3 one of them
    const float in = ease::pow3Out(std::min(1.0f, galT / 0.45f)), up = 16 * (1 - in); a *= in;
    if (mode == 0 || mode == 1) {
        std::vector<Card*> v(galCards.begin(), galCards.begin() + std::min<int>(mode ? 5 : 2, (int)galCards.size()));
        s.showCards(v, mode ? 200 : 72, (mode ? 82 : 98) + up, z + 0.002f, mode ? 70 : 62, mode ? 380 : 130, a);
    }
    if (mode == 0 || mode == 2) {
        const int n = std::min<int>(mode ? 9 : 5, (int)galRel.size());
        for (int i = 0; i < n; i++) {
            const int row = mode ? (i < 5 ? 0 : 1) : (i < 2 ? 0 : i < 3 ? 1 : 2), c0 = mode ? (row ? 5 : 0) : (row == 0 ? 0 : row == 1 ? 2 : 3), cn = mode ? (row ? 4 : 5) : (row == 1 ? 1 : 2);
            const float x = 200 + (i - c0 - (cn - 1) / 2.0f) * (mode ? 66 : 50), y = (mode ? 104 + row * 56 : 110 + row * 32) + up;
            galRelic(i, x, y, z + 0.004f, mode ? 1.25f : 0.95f, a);
        }
    }
    if (mode == 0 || mode == 3) {
        const int n = std::min<int>(mode ? 5 : 3, (int)galPot.size());
        for (int i = 0; i < n; i++) {
            const float x = mode ? 200 + (i - (n - 1) / 2.0f) * 72 : 326 + (i - 1) * 34, y = (mode ? 130 : i == 1 ? 118 : 146) + up + Screen::bob(i + 3);
            potionLarge(potionText(galPot[i]), x, y, mode ? 84 : 60, z + 0.004f + (i == 1 ? 0 : 0.002f), a);
        }
    }
    if (mode) galCountLine(mode - 1, 200, 206, z + 0.03f, a);
    else for (int k = 0; k < 3; k++) galCountLine(k, k == 0 ? 72 : k == 1 ? 200 : 328, 206, z + 0.03f, a);
}
// The four paintings, a strip each round the character: up from the foot one after another; a locked one in the dark with
// the lock. line: what stands under the name; lit: the one in focus (-1 none, all alike)
float stripT = 0;
void stripsTop(float z, float a, int lit = -1) {
    if (!g_charsel) return;
    stripT += 1.0f / 60;
    static const int kArt[4] = {spr::charsel::portrait_ironclad, spr::charsel::portrait_silent, spr::charsel::portrait_defect, spr::charsel::portrait_watcher};
    static const float kMid[4] = {282, 350, 312, 214};               // the middle of the figure in its 400
    for (int i = 0; i < 4; i++) {
        const float u = ease::pow3Out(std::max(0.0f, std::min(1.0f, (stripT - 0.06f * i) / 0.4f))), x = -3 + i * 102.0f, dy = std::floor((1 - u) * (i & 1 ? -36 : 36)), ta = a * u;
        const bool lock = unlocks::charLocked((PlayerClass)i);
        C2D_Image im = img(g_charsel, kArt[i]); Tex3DS_SubTexture st = *im.subtex; const float W = st.width, l = st.left, r = st.right;
        const float x0 = std::max(0.0f, std::min(W - 100, kMid[i] * W / 400 - 50));
        st.left = l + (r - l) * x0 / W; st.right = l + (r - l) * (x0 + 100) / W; st.width = 100; im.subtex = &st;
        const float dark = lock ? 0.88f : lit < 0 || lit == i ? 0.0f : 0.45f;
        C2D_ImageTint t; C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * ta)), dark);
        C2D_DrawImageAt(im, x, std::floor((240 - st.height) / 2.0f) + dy, z, &t, 1, 1);
        C2D_DrawRectangle(x, 150, z + 0.001f, 100, 90, C(0, 0, 0, 0), C(0, 0, 0, 0), C(0, 0, 0, (u8)(235 * ta)), C(0, 0, 0, (u8)(235 * ta)));
        if (lit == i) for (int e = 0; e < 2; e++) C2D_DrawRectSolid((e ? x + 98 : std::max(x, 0.0f)) - (e && i == 3 ? 3 : 0), 0, z + 0.001f, 2, 240, al(kGold, ta * 0.8f));
        if (lock) { C2D_ImageTint lt; C2D_AlphaImageTint(&lt, ta); drawCentred(img(g_ftue, spr::ftue::lock), x + 50, 128, z + 0.002f, 0, &lt, 0.9f, 0.9f); }
        ringMid(F_BODY, s.mintyName((PlayerClass)i, spr::kCharName[i], false), x + 50, 204, z + 0.002f, al(lock ? C(150, 150, 150) : kGold, ta), 1, kRingDark);
        char b[80] = ""; const PlayerClass c = (PlayerClass)i; const int w = charstat::get("WIN_COUNT", c), d = charstat::get("LOSE_COUNT", c);
        if (lock) std::snprintf(b, sizeof b, "%s", tr("Locked"));
        else if (w > 0) std::snprintf(b, sizeof b, tr("Ascension %d"), ascMax(c));
        else if (d) std::snprintf(b, sizeof b, tr("Floor %d"), charstat::get("HIGHEST_FLOOR", c));
        if (*b) ringMid(F_SMALL, b, x + 50, 221, z + 0.002f, al(kCream, ta), 1, kRingDark);
    }
}
// Play's and Statistics' painting (the event art of the portal and of the tome), shaded at the edges, with motes of its
// light rising
C2D_SpriteSheet panelBg = nullptr; float panelT = 0;
void panelTop(int which, float z, float a) {                         // 0 Play, 1 Statistics
    if (!panelBg) return;
    panelT += 1.0f / 60; const float u = ease::pow3Out(std::min(1.0f, panelT / 0.5f)), k = 1 + 0.05f * (1 - u); a *= u;
    C2D_ImageTint t; C2D_PlainImageTint(&t, C(0, 0, 0, (u8)(255 * a)), which ? 0.34f : 0.12f);
    drawCentred(img(panelBg, which), 200, 120, z, 0, &t, k, k);
    const u32 d = C(0, 0, 0, (u8)(190 * a)), n = C(0, 0, 0, 0);
    C2D_DrawRectangle(-8, 0, z + 0.001f, 416, 70, d, d, n, n); C2D_DrawRectangle(-8, 170, z + 0.001f, 416, 70, n, n, d, d);
    C2D_DrawRectangle(-8, 0, z + 0.0012f, 98, 240, d, n, d, n); C2D_DrawRectangle(310, 0, z + 0.0012f, 98, 240, n, d, n, d);
    const u32 lit = which ? C(226, 130, 255) : C(255, 176, 84);
    for (int i = 0; i < 18; i++) {
        const float p = std::fmod(panelT * (0.07f + 0.013f * (i % 5)) + i * 0.377f, 1.0f), x = 60 + (i * 83) % 280 + 10 * std::sin(panelT * 0.9f + i * 2.1f);
        const float r = 0.8f + (i % 3) * 0.5f, m = std::sin(p * 3.14159f) * 0.7f * a;
        C2D_DrawCircleSolid(x, 235 - p * 190, z + 0.002f, r * 2.2f, al(lit, m * 0.3f)); C2D_DrawCircleSolid(x, 235 - p * 190, z + 0.0021f, r, al(lit, m));
    }
}
