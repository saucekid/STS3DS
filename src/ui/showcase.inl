// What fills the top screen while the touch screen has a list or a choice (port: the original has one screen, so it has no
// such view): the scene behind shaded instead of blacked out, the reward ribbon with the title, and the things listed on
// show. Included inside Screen.
static void backdrop(float z, float a, u32 rgb) {                    // dark at the top and foot, thinner in the middle; past the edges for the 3D shift
    rgb &= 0x00FFFFFF; auto k = [&](float v) { return rgb | (u32)(255 * v * a) << 24; };
    C2D_DrawRectangle(-8, 0, z, 416, 120, k(0.93f), k(0.93f), k(0.70f), k(0.70f));
    C2D_DrawRectangle(-8, 120, z, 416, 120, k(0.70f), k(0.70f), k(0.95f), k(0.95f));
    C2D_DrawRectangle(-8, 0, z + 0.0001f, 90, 240, k(0.6f), k(0), k(0.6f), k(0));
    C2D_DrawRectangle(318, 0, z + 0.0001f, 90, 240, k(0), k(0.6f), k(0), k(0.6f));
}
// DynamicBanner's art and face, at rest. The ribbon widens for a long title (its flat part is 54% of the art's width),
// then the title takes the next face down; drawn at the face's own size, in the middle of the flat part
void ribbon(const char* label, float y, float z, float a, float k = 0.8f, float cx = 200) {
    std::string t = label; for (size_t p; (p = t.find("  ")) != std::string::npos;) t.erase(p, 1);   // the game's double spaces suit its own face
    C2D_Image b = img(g_ghost, spr::ghost::banner);
    const float flat = b.subtex->width * 0.54f, most = cx < 200 ? 0.9f : 1.1f; float kx = k; ui::Font f = F_BIG;
    for (ui::Font g : {F_BIG, ui::F_LABEL, ui::F_REG}) { f = g; kx = std::max(k, (textWidth(g, t.c_str()) + 26) / flat); if (kx <= most) break; }
    kx = std::min(kx, most); const float ky = k * (1 + (kx / k - 1) * 0.3f);
    C2D_ImageTint bt; C2D_PlainImageTint(&bt, C(0, 0, 0, (u8)(255 * a)), 0.2f);
    soft(true); C2D_DrawImageAtRotated(b, cx, y, z, 0, &bt, kx, ky); soft(false);
    setOutlineColor(C(40, 34, 28, (u8)(255 * a)));
    drawText(f, t.c_str(), cx, y - 21 * kGame * ky * 1.5f - ui::inkMid(f, 'H'), z + 0.001f, C(245, 240, 225, (u8)(255 * a)), 1);
    setOutlineColor(0);
}
static float bob(int i) { return std::sin(svcGetSystemTick() / 268123480.0f * 1.4f + i * 1.7f) * 2.2f; }
// cards in a row about (200, top), closer as more come, the middle ones in front
void showCards(const std::vector<Card*>& v, float cx, float top, float z, float w, float span, float a) {
    const int n = (int)v.size(); if (!n) return;
    const float step = n > 1 ? std::min(w + 6, (span - w) / (n - 1)) : 0;
    for (int i = 0; i < n; i++) {
        const float x = cx - w / 2 + (i - (n - 1) / 2.0f) * step, d = std::fabs(i - (n - 1) / 2.0f);
        // no bob, as the relics have: a pixel's worth ticked up and down, and between pixels their words would blur
        drawCardFace(v[i], std::floor(x), top + std::floor(d * d * 1.2f + 0.5f), z + 0.003f * (n - d), w, a);
    }
}
static std::vector<Card*> sample(const std::vector<Card*>& v, int n) {    // n of them, evenly along the list
    if ((int)v.size() <= n) return v;
    std::vector<Card*> r; for (int i = 0; i < n; i++) r.push_back(v[i * (v.size() - 1) / (n - 1)]);
    return r;
}
void showRelics(float top, float z, float a) {                       // the run's, eight to a row
    const int n = (int)run.relics.size(), rows = std::min(3, (n + 7) / 8), shown = std::min(n, 24);
    for (int i = 0; i < shown; i++) {
        const int r = i / 8, in = std::min(8, shown - r * 8); const RelicDef* d = run.relics[n - shown + i].def;
        const float x = 200 + (i % 8 - (in - 1) / 2.0f) * 44, y = top + (r + (3 - rows) / 2.0f) * 38 + bob(i);
        C2D_ImageTint o; C2D_PlainImageTint(&o, C(0, 0, 0, (u8)(120 * a)), 1); C2D_DrawImageAtRotated(relicImgL(d), x + 1, y + 3, z, 0, &o, 0.94f, 0.94f);
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a); C2D_DrawImageAtRotated(relicImgL(d), x, y, z + 0.001f, 0, &t, 0.9f, 0.9f);
    }
}
