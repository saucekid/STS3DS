    // ---- The card effects the rooms share (included inside Screen), at top-screen pixels:
    //   cardPoof      CardPoofEffect: 50 CardPoofParticles (smoke, grey, 0.6 s) behind a card that appears
    //                 (ShowCardAndAddToDiscard / DrawPile, ShowCardAndObtain)
    //   upgradeShine  UpgradeShineEffect: three clanks over 0.8 s (0.2, 0.6, 0.8), each a hammer imprint, 30
    //                 UpgradeShineParticles and a HIGH / SHORT screen shake; CARD_UPGRADE on the first
    //   purgeBurst    PurgeCardEffect at 0.5 s left: 16 DamageImpactCurvyEffects in the card's colour, 8 in its rarity's
    //   drawPurgeCard PurgeCardEffect's card and vfx: the card fading over its last 0.5 s while its colour, a power-card
    //                 silhouette, flattens to a line (x swingOut 1.6 -> 1, y fade 0.005 -> 1), the rarity's glow under it
    // The sparks, curls and imprints are `late` (drawn after the rooms, over their cards); the poof goes under the card.
    void cardPoof(float x, float y, float z) {
        for (int i = 0; i < 50; i++) {
            Mvfx m{}; m.kind = 17; m.spr = spr::vfx_smoke1 + std::rand() % 3; m.t = m.dur = 0.6f; m.stall = frand(0, 0.1f);
            m.x = x + frand(-160, 160) * kGame; m.y = y + frand(-180, 180) * kGame;
            float rg = frand(0.4f, 0.8f); m.r = rg + 0.05f; m.g = rg; m.b = rg + 0.05f;
            m.av = frand(-400, 400); m.vx = frand(-170, 170) * kGame; m.vy = frand(-170, 170) * kGame;
            m.sc = frand(0.8f, 2.5f); m.rot = frand(0, 360); m.trailN = std::rand() & 3; m.zz = z;
            mvfx.push_back(m);
        }
    }
    // SmokePuffEffect (AbstractRelic.spawn): 30 FastSmokes at (x, y), killed after 0.1 s, the effect gone at 0.8 s
    void smokePuff(float x, float y, float z) {
        for (int i = 0; i < 30; i++) {
            Mvfx m{}; m.kind = 19; m.t = m.dur = 0.8f; m.zz = z; m.late = true;
            m.sc2 = frand(1, 1.5f); m.stall = frand(1, 1.5f);           // targetScale, fadeInTime
            float dk = frand(0.4f, 0.9f); m.r = dk + 0.1f; m.g = dk + 0.1f; m.b = dk + 0.05f;
            m.spr = spr::vfx_smoke_l;                                  // targetScale > 0.5: always EXHAUST_L
            m.x = x + frand(-75, 75) * kGame; m.y = y + frand(-75, 75) * kGame;
            m.vy = frand(50, 400) * kGame; m.vx = frand(-140, 140) * kGame; m.rot = frand(0, 360);
            m.av = frand(1, 4); m.x2 = frand(1, 3) * kGame;            // killSpeed, decelerateY
            mvfx.push_back(m);
        }
    }
    struct Clank { float x, y, t; int n; float z; };
    std::vector<Clank> clanks;
    void upgradeShine(float x, float y, float z = 0.97f) { clanks.push_back({x, y, 0, 0, z}); }
    void clank(float x, float y, float z) {
        Mvfx h{}; h.kind = 18; h.t = h.dur = 0.7f; h.x = x; h.y = y; h.sc = 1 / frand(1, 1.5f); h.rot = frand(0, 360); h.zz = z; h.late = true;
        mvfx.push_back(h);
        if (!g_opt.noFx) for (int i = 0; i < 30; i++) {
            Mvfx q = shineSpark(x / kGame + frand(-10, 10), (240 - y) / kGame + frand(-10, 10));
            q.zz = z + 0.002f; q.late = true; mvfx.push_back(q);
        }
        screenShake(100, 0.3f);                                    // ShakeIntensity.HIGH, ShakeDur.SHORT
    }
    void tickClanks() {
        const float dt = 1.0f / 60;
        for (size_t i = 0; i < clanks.size();) {
            Clank& k = clanks[i]; k.t += dt;
            if (k.n == 0 && k.t >= 0.2f) { k.n = 1; sfx::play("CARD_UPGRADE"); clank(k.x - 80 * kGame, k.y, k.z); }
            if (k.n == 1 && k.t >= 0.6f) { k.n = 2; clank(k.x + 90 * kGame, k.y + 110 * kGame, k.z); }
            if (k.n == 2 && k.t >= 0.8f) { clank(k.x + 30 * kGame, k.y - 120 * kGame, k.z); clanks.erase(clanks.begin() + i); continue; }
            i++;
        }
    }
    static void purgeColours(const Card* k, float col[3], float rar[3]) {
        switch (k->def->rarity) {
        case CardRarity::Uncommon: rar[0] = 0.2f; rar[1] = 0.8f; rar[2] = 0.8f; break;
        case CardRarity::Rare: rar[0] = 0.8f; rar[1] = 0.7f; rar[2] = 0.2f; break;
        default: rar[0] = rar[1] = rar[2] = 0.6f;
        }
        switch (k->def->color) {
        case CardColor::Red: col[0] = 0.9f; col[1] = 0.3f; col[2] = 0.2f; break;
        case CardColor::Colorless: col[0] = col[1] = col[2] = 0.4f; break;
        default: col[0] = 0.2f; col[1] = 0.15f; col[2] = 0.2f;   // CURSE and the rest
        }
    }
    void purgeBurst(const Card* k, float x, float y, float z) {
        if (g_opt.noFx) return;
        float col[3], rar[3]; purgeColours(k, col, rar);
        for (int i = 0; i < 24; i++) {
            const float* c3 = i < 16 ? col : rar;
            Mvfx m{}; m.kind = 11; m.t = m.dur = frand(0.8f, 1.1f); m.x = x; m.y = y; m.spr = spr::vfx_strikeLine3;
            m.sc2 = frand(400, 900); m.vx = m.sc2; m.rot = frand(0, 360); m.av = frand(5, 30); m.stall = frand(-20, 20);
            m.r = c3[0]; m.g = c3[1]; m.b = c3[2]; m.zz = z; m.late = true; mvfx.push_back(m);
        }
    }
    // burnT: the effect's time left (2 -> 0). The card grows in (drawScale 0.01 -> 1, scaleLerpSnap), then burns.
    void drawPurgeCard(const Card* k, float cx, float cy, float w0, float burnT, float z) {
        const float grow = std::max(0.01f, 1 - std::pow(0.5f, (2 - burnT) * 12)), w = w0 * grow, h = w * 101 / 72;
        const float u = std::min(1.0f, burnT * 2);                // 1 until the last 0.5 s, then to 0
        drawCardFace(k, cx - w / 2, cy - h / 2, z, w, u);
        if (burnT >= 0.5f) return;
        float col[3], rar[3]; purgeColours(k, col, rar);
        const float va = 0.5f * (1 - std::pow(0.001f, (0.5f - burnT) * 2));   // color.a: fadeLerpSnap to 0.5
        auto swingOut = [](float a) { const float s2 = 1.5f; a -= 1; return a * a * ((s2 + 1) * a + s2) + 1; };
        const float sx = 1.6f + (1 - 1.6f) * swingOut(u), sy = 0.005f + (1 - 0.005f) * ease::fade(u);
        const float k1 = w / 72;                                   // the silhouette is cut at the 72 px card's size
        soft(true);                                                // half-clear: colour-only
        C2D_Image sil = img(g_sheet, spr::glow_power);
        C2D_ImageTint t; C2D_PlainImageTint(&t, C2D_Color32f(col[0], col[1], col[2], va), 1);
        C2D_DrawImageAtRotated(sil, cx, cy, z + 0.001f, 0, &t, k1 * sx * frand(0.95f, 1.05f), k1 * sy * frand(0.95f, 1.05f));
        additive(true);
        C2D_PlainImageTint(&t, C2D_Color32f(rar[0], rar[1], rar[2], va), 1);
        for (float f : {0.75f * 1.3f, 0.5f * 1.3f})               // CARD_SUPER_SHADOW at 0.75 and 0.5 (a wider art: the silhouette x1.3)
            C2D_DrawImageAtRotated(sil, cx, cy, z + 0.002f, 0, &t, k1 * sx * f * frand(0.95f, 1.05f), k1 * sy * f * frand(0.95f, 1.05f));
        additive(false); soft(false);
    }
