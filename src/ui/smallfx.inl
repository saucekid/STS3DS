    // ---- Small effects that hang off the UI rather than a card or a monster (included inside Screen):
    //   heartHeal / heartPing  HealPanelEffect and PingHpEffect on the top bar's heart
    //   flashCard              CardFlashVfx on a card in the hand: superFlash on an upgrade; SKY as a carried card crosses the drop line or a
    //                          button picks it (never on a tap); flashPlayable: every playable card as End Turn is touched
    //   (DeckPoofEffect, the smoke over both piles as the fight's last monster dies, is left out on purpose)
    //   empower                EmpowerEffect: 18 EmpowerCircleEffects where a used power card lands
    //   goldCoins              GainPennyEffect (a coin each), its ShineLinesEffect and GainGoldTextEffect
    //   potionSparkles         AbstractPotion.generateSparkles, on an uncommon or rare potion in the shop or a reward
    // tickSmallFx runs once a frame. Positions are game px, y up, unless said otherwise.
    float heartHeal = 0, heartPing = 0;                   // time left (1.5 s each)
    void drawHeartFx(float cx, float cy, float z) {       // screen px: the heart icon's middle
        const C2D_Image h = img(g_sheet, spr::ui_heart);
        C2D_ImageTint t;
        if (heartHeal <= 0 && heartPing <= 0) return;
        LinearFx lfx;
        additive(true);
        if (heartHeal > 0) {                              // the white heart in CHARTREUSE, from 2x down to 1.2x
            const float d = heartHeal, s = ease::lerp(1.2f, 2.0f, ease::exp10In(std::min(1.0f, d / 1.5f)));
            const float a = d > 1 ? ease::lerp(0.6f, 0, ease::pow5In(std::min(1.0f, (d - 1) * 2))) : 0.6f * ease::fade(d);
            C2D_PlainImageTint(&t, C2D_Color32f(0.498f, 1, 0, a), 1);
            C2D_DrawImageAtRotated(h, cx, cy, z, 0, &t, s, s);
        }
        if (heartPing > 0) {                              // the heart itself, yellowed, swelling to 1.15x
            const float u = heartPing / 1.5f, s = ease::lerp(1.15f, 1, ease::pow5In(u));
            C2D_Flush(); C2D_SetTintMode(C2D_TintMult);
            C2D_PlainImageTint(&t, C2D_Color32f(1, 1, 0.2f, 0.7f * ease::pow2Out(u)), 1);
            C2D_DrawImageAtRotated(h, cx, cy, z, 0, &t, s, s);
            C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
        }
        additive(false);
    }

    void flashCard(const Card* k, u32 rgb, bool super) {
        for (auto& h : handPos) if (h.c == k) { h.flashT = 0.5f; h.flashCol = rgb & 0x00FFFFFF; h.flashSuper = super; }
    }
    static constexpr u32 kSkyFlash = 0xEBCE87;            // Color.SKY (135, 206, 235)
    void flashPlayable() {                                // EndTurnButton, justHovered: superFlash(glowColor) on each glowing card
        for (auto& h : handPos) if (h.glowing) {
            const CardHooks* hk = findCardHooks(h.c->def->id);
            flashCard(h.c, hk && hk->goldGlow && hk->goldGlow(*c, *h.c) ? C(255, 215, 0) : C(51, 230, 255), true);
        }
    }
    // A picked card in a grid: renderMainBorder and its CardGlowBorders, blue in a fight and green outside one
    void pickedGlow(const Card* k, float cx, float cy, float w, float z, float a) {
        const int sil = k->type == CardType::Attack ? spr::glow_attack : k->type == CardType::Power ? spr::glow_power : spr::glow_skill;
        const C2D_Image im = img(g_sheet, sil);
        const bool fight = c && c->inCombat; const float s = w / 72, t0 = std::fmod(osGetTime() / 1000.0, 0.3);
        additive(true);
        C2D_ImageTint t; C2D_PlainImageTint(&t, fight ? C(51, 230, 255, (u8)(64 * a)) : C(0, 255, 0, (u8)(64 * a)), 1);
        C2D_DrawImageAtRotated(im, cx, cy, z, 0, &t, 1.04f * s, 1.03f * s);
        for (int i = 0; i < 4; i++) {
            const float d = 1.2f - t0 - 0.3f * i, sc = 1 + ease::lerp(0.03f, 0.11f, ease::pow2Out(std::min(1.0f, 1 - d)));
            const u8 al8 = (u8)(255 * a * std::max(0.0f, d / 2));
            C2D_PlainImageTint(&t, fight ? C(48, 200, 220, al8) : C(0, 255, 0, al8), 1);
            C2D_DrawImageAtRotated(im, cx, cy, z + 0.0002f, 0, &t, sc * s, sc * s);
        }
        additive(false);
    }
    void drawCardFlash(const HandPos& h, float cx, float cy, float w, float a, float z) {   // touch-screen px
        if (h.flashT <= 0) return;
        const int sil = h.c->type == CardType::Attack ? spr::glow_attack : h.c->type == CardType::Power ? spr::glow_power : spr::glow_skill;
        const C2D_Image im = h.flashSuper ? img(g_ghost, spr::ghost::cardFlash) : img(g_sheet, sil);
        const float y1 = ease::lerp(1.2f, 1.1f, ease::bounceIn(std::min(1.0f, h.flashT * 2))) + 1, k = w / 72;
        static const float kS[3][3] = {{0.52f, 0.52f, 0.53f}, {0.55f, 0.55f, 0.57f}, {0.58f, 0.58f, 0.60f}};   // x; y, y when super
        C2D_ImageTint t; C2D_PlainImageTint(&t, h.flashCol | (u32)(255 * h.flashT) << 24, 1);
        additive(true);
        for (auto& s : kS) C2D_DrawImageAtRotated(im, cx, cy, z, a, &t, y1 * s[0] * k, y1 * s[h.flashSuper ? 2 : 1] * k);
        additive(false);
    }

    struct Circ { float x, y, vx, vy, rot, d, dur; bool two, cream; };
    std::vector<Circ> circs;
    void empower(float x, float y) {
        for (int i = 0; i < 18; i++) {
            Circ q{}; q.d = q.dur = frand(0.8f, 3.2f); q.two = std::rand() & 1; q.cream = std::rand() & 1;
            q.x = x; q.y = y; q.vx = frand(-6000, 6000); q.vy = frand(-6000, 6000); q.rot = std::atan2(q.vy, q.vx);
            circs.push_back(q);
        }
    }
    void drawEmpower() {                                  // renderBehind
        if (circs.empty()) return;
        LinearFx lfx; soft(true);
        C2D_Flush(); C2D_SetTintMode(C2D_TintMult);
        for (auto& q : circs) {
            const float s = q.d / q.dur, half = q.dur / 2, a = q.d < half ? q.d / half : 1;   // AbstractGameEffect.update: out over the second half
            C2D_ImageTint t; C2D_PlainImageTint(&t, q.cream ? C(255, 246, 226, (u8)(255 * a)) : C(112, 128, 144, (u8)(255 * a)), 1);
            C2D_DrawImageAtRotated(img(g_ghost, q.two ? spr::ghost::empowerCircle2 : spr::ghost::empowerCircle1), gx(q.x), gy(q.y), 0.55f, -q.rot, &t,
                                   s * frand(0.9f, 1.1f), s * frand(0.9f, 1.1f));
        }
        C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
        soft(false);
    }

    struct Coin2 { float x, y, vx, vy, tx, ty, rot, vr, a, suck, wait; bool two, text; };
    struct Glint { float x, y, rot, d; };
    std::vector<Coin2> coins2; std::vector<Glint> glints;
    struct { bool on = false, up = false; int n = 0; float x, y, dest, wait, fade; } goldText;
    void goldCoins(int n, float x, float y, float tx, float ty, bool text) {
        for (int i = 0; i < n && coins2.size() < 200; i++) {
            Coin2 q{}; q.two = std::rand() & 1; q.text = text; q.x = x; q.y = y;
            q.tx = tx + frand(-50, 50); q.ty = ty + frand(-50, 100); q.wait = frand(0, 0.5f); q.suck = 0.7f;
            q.vx = frand(150, 300); q.vr = frand(500, 2000); if (std::rand() & 1) { q.vx = -q.vx; q.vr = -q.vr; }
            q.vy = frand(400, 800);
            coins2.push_back(q);
        }
    }
    float midGX(const Creature* k) const { return creatureX(k) / kGame; }
    float midGY(const Creature* k) { return (240 - (creatureFloor(k) - animOf(k).top / 2)) / kGame; }
    void coinsBetween(int n, const Creature* from, const Creature* to) { goldCoins(n, midGX(from), midGY(from), midGX(to), midGY(to), to->isPlayer); }
    void drawCoins() {
        if (coins2.empty() && glints.empty() && !goldText.on) return;
        { LinearFx lfx; soft(true);
          C2D_ImageTint t;
          for (auto& q : coins2) {
              if (q.wait > 0) continue;
              C2D_AlphaImageTint(&t, q.a);
              C2D_DrawImageAtRotated(img(g_ghost, q.two ? spr::ghost::penny2 : spr::ghost::penny1), gx(q.x), gy(q.y), 0.76f, -q.rot * 3.14159265f / 180, &t, 0.5f, 0.5f);
          }
          for (auto& g : glints) {
              C2D_AlphaImageTint(&t, std::min(1.0f, g.d / 0.125f));
              const float s = (0.25f - g.d) * 8 / 2;
              C2D_DrawImageAtRotated(img(g_ghost, spr::ghost::shineLines), gx(g.x), gy(g.y), 0.761f, g.rot, &t, s, s);
          }
          soft(false); }
        if (goldText.on) {
            char b[48]; std::snprintf(b, sizeof b, "+ %d%s", goldText.n, tr(" Gold"));
            drawText(F_BOLD, b, gx(goldText.x), gy(goldText.y) - 7, 0.762f, C(255, 215, 0, (u8)(255 * std::max(0.0f, std::min(1.0f, goldText.fade)))), 1);
        }
    }

    struct Twinkle { float ox, oy, vx, vy, d, dur, sc, rot, r, g, b; };
    struct PotSpark { const PotionDef* p = nullptr; float timer = 0; std::vector<Twinkle> v; };
    std::map<int, PotSpark> potSparks;                    // by the slot that shows the potion
    // (x, y): the potion's middle on the screen being drawn; k: screen px a game px there. Once a frame a slot.
    void potionSparkles(int slot, const PotionDef* p, float x, float y, float z, float k, float alpha = 1) {
        if (!p || p->rarity == PotionRarity::Common || g_opt.noFx) return;
        const bool rare = p->rarity == PotionRarity::Rare;
        PotSpark& s = potSparks[slot];
        if (s.p != p) s = PotSpark{p};
        const float dt = 1.0f / 60;
        if ((s.timer -= dt) < 0) {
            Twinkle w{};
            if (rare) { w.d = frand(0.9f, 1.2f); w.sc = frand(0.4f, 0.6f); w.r = 1; w.g = frand(0.7f, 1); w.b = 0.4f; w.ox = frand(-27, 27); w.oy = frand(-27, 27); w.rot = frand(-5, 5); }
            else { w.d = frand(0.8f, 1); w.sc = frand(0.4f, 0.7f); w.r = 0.6f; w.g = 0.7f; w.b = frand(0.8f, 1); w.ox = frand(-25, 25); w.oy = frand(-25, 25);
                   w.vx = frand(-5, 5); w.vy = frand(-7, 7); w.rot = frand(-8, 8); }
            w.dur = w.d; s.v.push_back(w); s.timer = rare ? frand(0.35f, 0.5f) : frand(0.25f, 0.3f);
        }
        const C2D_Image im = img(g_ghost, rare ? spr::ghost::shine2 : spr::ghost::glowSpark2);
        const float art = rare ? k / kGame : k;           // shine2 is packed at the top screen's scale, glowSpark2 at its own
        LinearFx lfx; additive(true);
        C2D_Flush(); C2D_SetTintMode(C2D_TintMult);
        for (size_t i = 0; i < s.v.size();) {
            Twinkle& w = s.v[i];
            const float half = w.dur / 2, u = w.d > half ? 1 - ease::pow3In((w.d - half) / half) : ease::pow3In(w.d / half);
            C2D_ImageTint t; C2D_PlainImageTint(&t, C2D_Color32f(w.r, w.g, w.b, (rare ? 0.6f : 0.5f) * u * alpha), 1);
            const float sx = rare ? 1 : frand(0.8f, 1.2f), sy = rare ? frand(0.6f, 1.4f) : frand(0.8f, 1.2f);
            C2D_DrawImageAtRotated(im, x + w.ox * k, y - w.oy * k, z, -w.rot * 3.14159265f / 180, &t, w.sc * art * sx, w.sc * art * sy);
            w.ox += w.vx * dt; w.oy += w.vy * dt;
            if ((w.d -= dt) < 0) s.v.erase(s.v.begin() + i); else i++;
        }
        C2D_Flush(); C2D_SetTintMode(C2D_TintSolid);
        additive(false);
    }

    void tickSmallFx() {
        const float dt = 1.0f / 60;
        if (heartHeal > 0) heartHeal -= dt;
        if (heartPing > 0) heartPing -= dt;
        else if (c && c->inCombat && !viewPile && !roomUi && rwMode == RW_NONE && c->player.currentHealth > 0 && c->player.currentHealth < c->player.maxHealth / 4) heartPing = 1.5f;
        for (auto& h : handPos) if (h.flashT > 0) h.flashT -= dt;
        for (size_t i = 0; i < circs.size();) {
            Circ& q = circs[i];
            q.x += q.vx * dt; q.y += q.vy * dt; q.vx -= q.vx * dt * 12; q.vy -= q.vy * dt * 12;   // fadeLerpSnap
            if ((q.d -= dt) < 0) { circs[i] = circs.back(); circs.pop_back(); } else i++;
        }
        for (size_t i = 0; i < glints.size();) { if ((glints[i].d -= dt) < 0) { glints[i] = glints.back(); glints.pop_back(); } else i++; }
        for (size_t i = 0; i < coins2.size();) {
            Coin2& q = coins2[i];
            if (q.wait > 0) { q.wait -= dt; i++; continue; }
            q.a = std::min(1.0f, q.a + dt * 2); q.rot += dt * q.vr; q.x += dt * q.vx; q.y += dt * q.vy; q.vy -= dt * 2000;
            if (q.suck > 0) { q.suck -= dt; i++; continue; }
            q.vy -= q.vy * dt * 5; q.vx -= q.vx * dt * 5; q.x += (q.tx - q.x) * dt * 4; q.y += (q.ty - q.y) * dt * 4;
            if (std::fabs(q.x - q.tx) >= 20) { i++; continue; }
            if (std::rand() & 1) sfx::playVar("GOLD_GAIN", 0.1f);
            glints.push_back({q.x, q.y, frand(0, 6.28f), 0.25f});
            if (goldText.on && goldText.wait > 0) { goldText.wait = 1; goldText.n++; }
            else if (q.text && c) {
                goldText.on = true; goldText.up = false; goldText.n = 1; goldText.wait = goldText.fade = 1;
                goldText.x = midGX(&c->player); goldText.y = midGY(&c->player); goldText.dest = goldText.y + 150;
            }
            coins2[i] = coins2.back(); coins2.pop_back();
        }
        if (goldText.on) {                                // GainGoldTextEffect: up 150, a second's wait after the last coin, then off
            if (goldText.wait > 0) {
                if (!goldText.up) { goldText.y += (goldText.dest - goldText.y) * dt * 9; if (goldText.dest - goldText.y < 1) { goldText.y = goldText.dest; goldText.up = true; } }
                else goldText.wait -= dt;
            } else { goldText.y += dt * 100; if ((goldText.fade -= dt) < 0) goldText.on = false; }
        }
    }
