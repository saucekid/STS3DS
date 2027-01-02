    // ---- The Ending (included inside Screen): the three keys and their place in the top bar, the burning elite's flames
    // on the map, TheEndingScene, the Corrupt Heart's effects, the door (DoorUnlockScreen), the cutscene (TrueVictoryRoom)
    // and the victory screen's backgrounds (VictoryScreen). Its boss, elites and powers are content/ending.cpp.

    // Settings.setFinalActAvailability: the first three classes have each won a run (<CLASS>_WIN, written by the menu's door
    // screen). Port: a class with a win from before the keys existed counts too.
    static bool classWon(PlayerClass k) { return g_prefs.get((std::string(characterDef(k).id) + "_WIN").c_str(), 0) || charstat::get("WIN_COUNT", k) > 0; }
    static bool finalActAvailable() { return classWon(PlayerClass::Ironclad) && classWon(PlayerClass::Silent) && classWon(PlayerClass::Defect); }

    static void playA(const char* key, float adj) { sfx::play(key, 1, 1 + adj); }   // SoundMaster.playA: the pitch, 1 + adj
    // One centred, rotated image; r g b multiply the art (the callers hold TintMult). Screen px, y down; degrees as libGDX's
    static void fxImg(C2D_Image im, float x, float y, float z, float deg, float sx, float sy, float r, float g, float b, float a) {
        if (a <= 0.003f) return;
        const float w = im.subtex->width * std::fabs(sx), h = im.subtex->height * std::fabs(sy), rad = (w + h) / 2;
        if (x + rad < 0 || x - rad > 400 || y + rad < 0 || y - rad > 240) return;
        auto cl = [](float v) { return std::max(0.0f, std::min(1.0f, v)); };
        C2D_ImageTint t; C2D_PlainImageTint(&t, C2D_Color32f(cl(r), cl(g), cl(b), cl(a)), 1);
        drawCentred(im, x, y, z, -deg * 3.14159265f / 180, &t, sx, sy);
    }
    struct MultTint { MultTint() { C2D_Flush(); C2D_SetTintMode(C2D_TintMult); } ~MultTint() { C2D_Flush(); C2D_SetTintMode(C2D_TintSolid); } };

    // ======== The keys. ObtainKeyEffect: 0.33 s at the bar's slot: the key drops in from 5x (pow4In), turning, a white copy
    // over it; then KEY_OBTAIN. The run has the key at once (a save in that third of a second keeps it).
    struct KeyFx { int k; float t; };                                    // k: 0 Ruby, 1 Emerald, 2 Sapphire
    std::vector<KeyFx> keyFx;
    void obtainKey(int k) {
        (k == 0 ? run.rubyKey : k == 1 ? run.emeraldKey : run.sapphireKey) = true;
        keyFx.push_back({k, 0.33f});
    }
    void drawKeys(float x, float yc, float z) {
        const bool own[3] = {run.rubyKey, run.emeraldKey, run.sapphireKey};
        static const int kS[3] = {spr::end_red_s, spr::end_green_s, spr::end_blue_s}, kL[3] = {spr::end_red_l, spr::end_green_l, spr::end_blue_l};
        draw(g_sheet, spr::end_slots_s, x, yc - 11, z);
        for (int k = 0; k < 3; k++) {
            bool flying = false; for (auto& f : keyFx) flying |= f.k == k;
            if (own[k] && !flying) draw(g_sheet, kS[k], x, yc - 11, z + 0.001f);
        }
        for (auto& f : keyFx) {
            const float d = std::max(0.0f, f.t * 3), s = ease::lerp(1.1f, 5, ease::pow4In(std::min(1.0f, d))) * 22 / 64, rot = 180 * d;
            MultTint mt;
            fxImg(img(g_sheet, kL[f.k]), x + 11, yc, 0.99f, rot, s, s, 1, 1, 1, ease::fade(std::max(0.0f, 1 - d)));
            additive(true); fxImg(img(g_sheet, kL[f.k]), x + 11, yc, 0.991f, rot, s, s, 1, 1, 1, d); additive(false);
        }
    }

    // ======== The burning elite on the map: FlameAnimationEffect, a new one every 0.2-0.4 s for 0.5 s
    struct MapFlame { float t, scale, rot, ox, oy; bool flip; };
    std::vector<MapFlame> mapFlames; float mapFlameT = 0; bool mapFlameAlt = true;
    void tickMapFlames(float dt) {
        if (actMap.emeraldY < 0) return;
        if ((mapFlameT -= dt) < 0) {
            mapFlameT = frand(0.2f, 0.4f);
            mapFlameAlt = !mapFlameAlt;
            const float x = frand(0, 8);
            mapFlames.push_back({0.5f, frand(0.9f, 1.3f), frand(-30, 30), mapFlameAlt ? x : -x, frand(-3, 14), mapFlameAlt});
        }
        for (size_t i = 0; i < mapFlames.size();) { if ((mapFlames[i].t -= dt) < 0) mapFlames.erase(mapFlames.begin() + i); else i++; }
    }
    void drawMapFlames(float x, float y, float a, float nodeScale) {
        const float f = (0.62f + (nodeScale - 0.5f) * 0.76f) * 256 * kMapK / 64;   // as mapRoom sizes the icon
        MultTint mt; soft(true);
        for (auto& m : mapFlames) {
            if (m.t < 0.1f) continue;
            const int fr = m.t < 0.2f ? 3 : m.t < 0.3f ? 2 : m.t < 0.4f ? 1 : 0;
            fxImg(img(g_sheet, spr::end_flame1 + fr), x + m.ox * kMapK, y - m.oy * kMapK, 0.9461f, m.rot, f * m.scale * (m.flip ? -1 : 1), f * m.scale, 0.34f, 0.34f, 0.34f, a * m.t / 0.5f);
        }
        soft(false);
    }

    // ======== TheEndingScene: up to 72 slow lights over the room (one more a frame), a fifth of them small crosses
    struct EndMote { bool shiny; float x, y, vx, vy, t, dur, sc, r, g, b, k; };
    std::vector<EndMote> motes;
    void updateEnding() {
        const float dt = 1.0f / 60;
        const bool camp = curRoom == RoomType::Rest;
        if (!camp && !g_opt.noFx && motes.size() < 72) {
            EndMote m{}; m.shiny = frand(0, 1) < 0.2f;
            const float floorY = 240 - 180;                                // the floor line, in screen px up
            if (m.shiny) {
                m.dur = frand(1, 2); m.sc = frand(0.4f, 1); m.y = frand(-100, 550); m.vx = frand(-24, 24); m.vy = frand(-24, 36);
                const float c1 = frand(0.6f, 1); m.r = c1 - 0.3f; m.g = c1; m.b = c1 + frand(-0.1f, 0.1f); m.k = 0.25f;
            } else {
                m.dur = frand(2, 3); m.sc = frand(0.2f, 0.5f); m.y = frand(-100, 500); m.vx = frand(-72, 72); m.vy = frand(-24, 24);
                m.r = frand(0.7f, 0.8f); m.g = m.b = frand(0.7f, 1); m.k = frand(0.2f, 0.4f);
            }
            m.t = m.dur; m.x = frand(0, 1920) * kGame; m.y = 240 - floorY - m.y * kGame; m.vx *= kGame; m.vy *= -kGame;
            motes.push_back(m);
        }
        for (size_t i = 0; i < motes.size();) {
            EndMote& m = motes[i]; m.x += m.vx * dt; m.y += m.vy * dt;
            if ((m.t -= dt) < 0) { motes[i] = motes.back(); motes.pop_back(); } else i++;
        }
    }
    void endingFront() {
        const C2D_Image im = img(g_sheet, spr::end_orb);                  // 32 px, native
        MultTint mt; additive(true);
        for (auto& m : motes) {
            const float h = m.dur / 2, a = m.k * (m.t > h ? fade(h - (m.t - h)) : fade(m.t / h)), s = m.sc * kGame;
            if (m.shiny) {
                fxImg(im, m.x, m.y, 0.52f, 0, s * frand(1, 1.2f), s / 4, m.r, m.g, m.b, a);
                fxImg(im, m.x, m.y, 0.52f, 90, s * frand(1, 1.5f), s / 4, m.r, m.g, m.b, a);
            } else fxImg(im, m.x, m.y, 0.52f, 0, s, s, m.r, m.g, m.b, a);
        }
        additive(false);
    }

    // ======== The Corrupt Heart's effects (screen px, y down)
    struct EndFx {
        enum Kind { Shots, Shot, Vice, Debuff, Buff, Swirl } k; float t, dur; float x = 0, y = 0, tx = 0, ty = 0, vx = 0, vy = 0, sx = 0, sy = 0;
        float r = 1, g = 1, b = 1, sc = 0, rot = 0, av = 0, speed = 0, next = 0; int n = 0; bool behind = false, hook = false;
        float px[5] = {}, py[5] = {}; int pn = 0;
    };
    std::vector<EndFx> endFx;
    bool endingVfx(const Creature* src, Vfx v, int extra) {
        const float cx = creatureX(src), cy = hbCY(src);
        EndFx e{};
        switch (v) {
        case Vfx::BloodShot:                                              // BloodShotEffect: a shot every 0.05-0.15 s
            e.k = EndFx::Shots; e.t = e.dur = 60; e.n = extra; e.x = cx - 20 * kGame; e.y = cy - 80 * kGame;
            e.tx = creatureX(&c->player); e.ty = hbCY(&c->player); break;
        case Vfx::ViceCrush: e.k = EndFx::Vice; e.t = e.dur = 0.7f; e.x = cx; e.y = cy; e.sc = 1.1f; playA("ATTACK_MAGIC_FAST_3", -0.4f); break;
        case Vfx::HeartMegaDebuff: e.k = EndFx::Debuff; e.t = e.dur = 4; e.behind = true; playA("GHOST_ORB_IGNITE_1", -0.6f); break;
        case Vfx::HeartBuff: e.k = EndFx::Buff; e.t = e.dur = 0.5f; e.x = cx; e.y = cy; playA("BUFF_2", -0.6f); break;
        default: return false;
        }
        endFx.push_back(e); return true;
    }
    void tickEndFx(float dt) {
        std::vector<EndFx> add;
        for (size_t i = 0; i < endFx.size();) {
            EndFx& e = endFx[i]; e.t -= dt; bool done = e.t < 0;
            switch (e.k) {
            case EndFx::Shots:
                if ((e.next -= dt) < 0) {
                    e.next += frand(0.05f, 0.15f);
                    EndFx s{}; s.k = EndFx::Shot; s.t = s.dur = 0.8f; s.behind = frand(0, 1) < 0.2f;
                    s.sx = e.x + frand(-90, 90) * kGame; s.sy = e.y + frand(-90, 90) * kGame;
                    s.tx = e.tx + frand(-50, 50) * kGame; s.ty = e.ty + frand(-50, 50) * kGame;
                    s.vx = s.sx + frand(-200, 200) * kGame; s.vy = s.sy + frand(-200, 200) * kGame;
                    s.x = s.sx; s.y = s.sy; s.r = 1; s.g = 0.1f; s.b = frand(0.2f, 0.5f);
                    add.push_back(s);
                    if (--e.n <= 0) done = true;
                }
                break;
            case EndFx::Shot: {                                           // out to one side (swingIn), then into the player (swingOut)
                const float h = e.dur / 2, d = std::max(0.0f, e.t);
                if (d > h) {
                    const float u = (d - h) / h;
                    e.sc = ease::lerp(2.5f, h, ease::pow3In(u)); e.x = ease::lerp(e.sx, e.vx, ease::swingIn(u)); e.y = ease::lerp(e.sy, e.vy, ease::swingIn(u));
                } else {
                    const float u = d / h;
                    e.sc = ease::lerp(2, 2.5f, ease::pow3Out(u)); e.x = ease::lerp(e.tx, e.vx, ease::swingOut(u)); e.y = ease::lerp(e.ty, e.vy, ease::swingOut(u));
                }
                if (done) {                                               // AdditiveSlashImpactEffect in the shot's colour
                    Mvfx q{}; q.kind = 24; q.t = q.dur = 0.4f; q.x = e.tx; q.y = e.ty; q.sc2 = frand(3, 5); q.rot = frand(0, 360); q.r = e.r; q.g = e.g; q.b = e.b;
                    mvfx.push_back(q); screenShake(50, 0.3f, coin());
                }
                break; }
            case EndFx::Vice:
                e.sc += 1.1f * dt;
                if (e.t < 0.2f && !e.hook) { e.hook = true; borderFlash(0.627f, 0.125f, 0.941f); screenShake(100, 0.5f, true); }
                break;
            case EndFx::Buff:
                if ((e.next -= dt) < 0) {
                    e.next = 0.05f;
                    for (int k = 0; k < 2; k++) {
                        EndFx s{}; s.k = EndFx::Swirl; s.t = s.dur = frand(1, 1.5f); s.x = e.x + frand(-150, 150) * kGame; s.y = e.y + frand(-150, 150) * kGame;
                        s.rot = frand(0, 360); s.av = frand(800, 1000); s.speed = s.av / 2; if (coin()) s.av = -s.av;
                        s.r = frand(0.3f, 1); s.g = 0.3f; s.b = frand(0.6f, 1); s.behind = coin();
                        add.push_back(s);
                    }
                }
                break;
            case EndFx::Swirl: {                                          // SwirlyBloodEffect: tight circles that open out as it speeds up
                e.rot += e.av * dt;
                const float ra = e.rot * 3.14159265f / 180;
                e.x -= std::cos(ra) * e.speed * kGame * dt; e.y += std::sin(ra) * e.speed * kGame * dt; e.speed += 4500 * dt;
                if (e.pn == 5) { for (int k = 1; k < 5; k++) { e.px[k - 1] = e.px[k]; e.py[k - 1] = e.py[k]; } e.pn = 4; }
                e.px[e.pn] = e.x; e.py[e.pn++] = e.y;
                break; }
            default: break;
            }
            if (done) endFx.erase(endFx.begin() + i); else i++;
        }
        for (auto& a : add) endFx.push_back(a);
    }
    void drawEndFx(bool behind) {
        if (endFx.empty()) return;
        MultTint mt; soft(true);
        const float z = behind ? 0.45f : 0.77f;
        const C2D_Image spark = img(g_ghost, spr::ghost::glowSpark2), wi = img(g_ghost, spr::ghost::weightyImpact);
        for (auto& e : endFx) {
            if (e.behind != behind) continue;
            switch (e.k) {
            case EndFx::Shot:
                fxImg(spark, e.x, e.y, z, 0, e.sc * 2, e.sc * 2, 0, 0, 0, 1);
                fxImg(spark, e.x, e.y, z, 0, e.sc, e.sc, e.r, e.g, e.b, 1); break;
            case EndFx::Vice: {
                const float d = std::max(0.0f, e.t), u = ease::fade(d / 0.7f), off = ease::lerp(120, 300, u) * kGame;
                const float a = d < 0.2f ? ease::fade(d * 5) : 1 - u, s2 = e.sc * e.sc;
                const float k[3][5] = {{0.5f, 0.5f, 0.9f, 0.5f, 0.8f}, {0.7f, 0.5f, 0.9f, 0.75f, 0.8f}, {0.627f, 0.125f, 0.941f, 1, 1}};
                additive(true);
                for (auto& q : k) for (int side = -1; side <= 1; side += 2)
                    fxImg(wi, e.x + side * off, e.y, z, side < 0 ? 90 : -90, s2 * q[3], e.sc * (d + q[4]), q[0], q[1], q[2], a);
                additive(false); break; }
            case EndFx::Debuff: {                                         // the room blacked out behind everyone, a violet rim
                const float a = e.t > 2 ? 1 - ease::gdxBounceIn(std::min(1.0f, (e.t - 2) / 2)) : ease::gdxBounceOut(std::max(0.0f, std::min(1.0f, e.t * 2)));
                C2D_DrawRectSolid(-8, 0, z, 416, 240, C(0, 0, 0, (u8)(255 * 0.8f * a)));
                const C2D_Image bi = img(g_sheet, spr::vfx_border_glow);
                fxImg(bi, 200, 120, z + 0.001f, 0, 400.0f / bi.subtex->width, 240.0f / bi.subtex->height, 0.9f, 0.7f, 1, a); break; }
            case EndFx::Swirl: {
                if (e.pn < 2) break;
                const float d = std::max(0.0f, e.t), sc = ease::lerp(2, 0.01f, ease::pow2In(std::min(1.0f, d))), a = d < 0.5f ? d / 2 : 0.25f;
                constexpr int N = 12;                                     // the original's 60 points along the last five positions
                for (int pass = 0; pass < 2; pass++) {
                    if (pass) additive(true);
                    float s = sc * (pass ? 1.5f : 2);
                    for (int i = N - 1; i > 0; i--, s *= 0.88f) {
                        const float u = i / (float)(N - 1) * (e.pn - 1); const int j = std::min(e.pn - 2, (int)u); const float f = u - j;
                        const float x = e.px[j] + (e.px[j + 1] - e.px[j]) * f, y = e.py[j] + (e.py[j + 1] - e.py[j]) * f;
                        if (pass) fxImg(spark, x, y, z, e.rot, s, s, e.r, e.g, e.b, std::min(1.0f, a * 2.5f)); else fxImg(spark, x, y, z, e.rot, s, s, 0, 0, 0, a);
                    }
                    if (pass) additive(false);
                }
                break; }
            default: break;
            }
        }
        soft(false);
    }
    // HeartAnimListener: HEART_SIMPLE and a light shake on the idle's maxbeat (0.3666 s in), while no screen is up
    float heartLast = -1;
    void tickEnding() {
        const float dt = 1.0f / 60;
        for (size_t i = 0; i < keyFx.size();) { if ((keyFx[i].t -= dt) < 0) { playA("KEY_OBTAIN", -0.2f); keyFx.erase(keyFx.begin() + i); } else i++; }
        tickEndFx(dt);
        if (!inEnding() || roomless || !c) return;
        for (auto& m : c->monsters) if (m->id == "CorruptHeart" && !m->isDying && !m->isDead) {
            Anim& a = animOf(m.get());
            const spine::TrackEntry* e = a.st ? a.st->current() : nullptr;
            if (!e || e->endTime <= 0) continue;
            const float at = std::fmod(e->time, e->endTime);
            if ((heartLast < 0.3666f || heartLast > at) && at >= 0.3666f && at < 0.5f && !viewPile && !deathUp() && !finaleUp()) {
                sfx::play("HEART_SIMPLE", 0.75f, 1 + frand(-0.05f, 0.05f)); screenShake(20, 0.3f);
            }
            heartLast = at;
        }
    }

    // ======== The door and the cutscene: they take over both screens (the loop asks finaleUp first)
    struct DoorBit { float x, y, vx, vy, t, sc; float r, g, b; bool line; };
    struct Finale {
        enum Mode { Off, Door, Menu, Cut } mode = Off;
        // DoorUnlockScreen
        float fadeT = 3, lightUp = 3, circleT = 3, autoT = 0.5f, angle = -45, off = 0, bgk = 1, lockT = -1, outA = 0; bool animate = false, rotating = true, leaving = false;
        bool flashed[3] = {}; float flashT[3] = {-1, -1, -1}; bool glow[3] = {};
        std::vector<DoorBit> bits;
        // Cutscene
        float darken = 1, fadeIn = 0, sw = 1, bgA = 1, pa[3] = {}; bool on[3] = {}, fin[3] = {}, done = false;
    } fin;
    C2D_SpriteSheet finSheet = nullptr;
    bool finaleUp() const { return fin.mode != Finale::Off; }
    void finaleSheet(const char* path) { if (finSheet) { C3D_FrameSync(); C2D_SpriteSheetFree(finSheet); finSheet = nullptr; } if (path) finSheet = C2D_SpriteSheetLoad(path); }
    // DoorUnlockScreen.open(true): from the Spire Heart's [Approach Door]
    void openDoor() {
        fin = Finale{}; fin.mode = Finale::Door; finaleSheet("romfs:/gfx/door.t3x");
        for (bool& g : fin.glow) g = true;
        music::silenceBGM(); inspecting = false; viewPile = 0;
    }
    // CardCrawlGame.doorUnlockScreenCheck, on the way back to the menu: the first win of each of the first three classes
    // lights its lock (<CLASS>_WIN)
    bool openDoorMenu() {
        if (run.cls == PlayerClass::Watcher || !run.standard()) return false;
        const std::string k = std::string(chr().id) + "_WIN";
        if (g_prefs.get(k.c_str(), 0)) return false;
        g_prefs.put(k.c_str(), 1);
        fin = Finale{}; fin.mode = Finale::Menu; finaleSheet("romfs:/gfx/door.t3x");
        for (int i = 0; i < 3; i++) fin.glow[i] = classWon((PlayerClass)i);
        return true;
    }
    // ProceedButton after the Heart: TrueVictoryRoom (floor 56), its Cutscene
    void enterTrueVictory() {
        actDone = true; curRoom = RoomType::None; procShow = false;
        charstat::add("TOTAL_FLOORS"); if (run.standard()) charstat::atLeast("HIGHEST_FLOOR", floorNum());
        static const char* const kCut[4] = {"romfs:/gfx/cut_ironclad.t3x", "romfs:/gfx/cut_the_silent.t3x", "romfs:/gfx/cut_defect.t3x", "romfs:/gfx/cut_watcher.t3x"};
        fin = Finale{}; fin.mode = Finale::Cut; finaleSheet(kCut[(int)run.cls & 3]);
        fin.darken = 0; fin.fadeIn = 1;                                  // the way out of the fight has already darkened the screen
        fadeA = 0; fadeDir = 0;
    }
    void finaleInput(u32 down) {
        const bool press = down & (KEY_TOUCH | KEY_A);
        if (!press) return;
        if (fin.mode == Finale::Menu && fin.fadeT == 0 && !fin.leaving) { fin.leaving = true; fin.fadeT = 1; }
        if (fin.mode == Finale::Cut && fin.darken == 0 && !fin.done && fin.sw > 1) fin.sw = 1;
    }
    void finaleTick() {
        const float dt = 1.0f / 60; Finale& f = fin;
#if defined(STS3DS_DEV)
        if (dev::enddemo && f.mode == Finale::Menu && f.fadeT == 0) { static float w = 0; if ((w += dt) > 2) finaleInput(KEY_A); }
#endif
        if (f.mode == Finale::Cut) {
            if (f.fadeIn > 0) f.fadeIn = std::max(0.0f, f.fadeIn - dt);
            if (!f.done && (f.sw -= dt) < 0) {
                int i = 0; while (i < 3 && f.on[i]) i++;
                if (i < 3) {
                    f.on[i] = true; f.sw = 5;
                    if (i == 0) {
                        static const char* const kSfx[4] = {"ATTACK_HEAVY", "ATTACK_POISON2", "ATTACK_MAGIC_BEAM_SHORT", "WATCHER_HEART_PUNCH"};
                        const char* k = kSfx[(int)run.cls & 3];
                        screenShake(100, 0.3f); sfx::play(k); playA(k, -0.2f);
                    }
                } else f.done = true;
            }
            for (int i = 0; i < 3; i++) {
                if (f.done) f.pa[i] = std::max(0.0f, f.pa[i] - dt);
                else if (f.on[i]) f.pa[i] = std::min(1.0f, f.pa[i] + dt * (i == 0 ? 10 : 1));
            }
            if (f.done) {
                f.bgA = std::max(0.0f, f.bgA - dt);
                if (f.bgA <= 0) { f.mode = Finale::Off; startTrueVictory(); }
            }
            return;
        }
        for (size_t i = 0; i < f.bits.size();) {
            DoorBit& b = f.bits[i]; b.vy += 3000 / b.sc * dt; b.x += b.vx * kGame * dt; b.y += b.vy * kGame * dt;
            if ((b.t -= dt) < 0) { b = f.bits.back(); f.bits.pop_back(); } else i++;
        }
        for (float& t : f.flashT) if (t >= 0 && (t -= dt) < 0) t = -1;
        if (f.lockT > 0) f.lockT = std::max(0.0f, f.lockT - dt);
        if (f.leaving) {
            f.fadeT -= dt; f.outA = std::min(1.0f, 1 - f.fadeT);
            if (f.fadeT < 0) { f.mode = Finale::Off; finaleSheet(nullptr); toHome = homeCut = true; }
            return;
        }
        if (f.fadeT > 0) { f.fadeT = std::max(0.0f, f.fadeT - dt); if (f.fadeT == 0) f.animate = f.mode == Finale::Door; return; }
        if (f.mode != Finale::Door) return;
        if (!f.animate) {
            if ((f.autoT -= dt) < 0) {                                    // exit: CardCrawlGame.nextDungeon = "TheEnding"
                f.mode = Finale::Off; finaleSheet(nullptr);
                music::fadeOutBGM(); music::fadeOutTempBGM();
                fadeA = 1; fadeDir = -1; fadeTimer = fadeTime();
                enterNextAct();
            }
            return;
        }
        if (f.lightUp > 0) {
            f.lightUp -= dt;
            for (int i = 0; i < 3; i++) if (f.lightUp < 3 - 0.5f * i && !f.flashed[i]) { f.flashed[i] = true; f.flashT[i] = 1.3f; playA("ATTACK_MAGIC_SLOW_2", 1.0f); }
            if (f.lightUp > 0) return;
            f.lightUp = 0; f.lockT = 2;                                   // unlock
            playA("ATTACK_HEAVY", 0.4f); playA("POWER_SHACKLE", 0.1f); screenShake(100, 0.3f, true);
            for (int i = 0; i < 50; i++)
                f.bits.push_back({frand(180, 220), 240 - 1080 * kGame * frand(0.45f, 0.55f), frand(-2000, 2000), -frand(-1500, 2500), frand(0.2f, 1), frand(0.5f, 1.5f), frand(0.7f, 1), frand(0.6f, 0.7f), frand(0.1f, 0.3f), coin()});
            return;
        }
        f.circleT -= dt;
        if (f.rotating) {
            f.angle = -45 * ease::fade(std::max(0.0f, f.circleT / 3));
            if (f.circleT < 0) {
                f.rotating = false; f.circleT = 5; f.angle = 0;
                mildRumble(4.75f);
                playA("RELIC_DROP_ROCKY", 0.3f); playA("RELIC_DROP_ROCKY", -0.6f); playA("EVENT_GOLDEN", -0.3f); playA("EVENT_WINDING", 0.5f);
            }
        } else {
            if (f.circleT < 0) { f.circleT = 0; f.animate = false; }
            f.bgk = ease::follow(f.bgk, 0, dt * 3);
            const float u = 1 - f.circleT / 5; f.off = 1200 * (u <= 0.5f ? 4 * u * u * u : 1 - 4 * (1 - u) * (1 - u) * (1 - u));   // Interpolation.pow3
        }
    }
    // A door layer (its art cut to its own pixels on the 400 x 250 canvas) about the canvas's middle
    void doorLayer(int id, float cx, float cy, float z, float deg, float s, float a) {
        const C2D_Image im = C2D_SpriteSheetGetImage(finSheet, id);
        const float dx = (spr::door::kOffset[id][0] + im.subtex->width / 2.0f - 200) * s, dy = (spr::door::kOffset[id][1] + im.subtex->height / 2.0f - 125) * s;
        const float ra = -deg * 3.14159265f / 180, co = std::cos(ra), si = std::sin(ra);
        fxImg(im, cx + dx * co - dy * si, cy + dx * si + dy * co, z, deg, s, s, 1, 1, 1, a);
    }
    void drawDoor(bool top) {
        Finale& f = fin;
        const bool ev = f.mode == Finale::Door;
        const float ox = top ? 0 : 40, oy = top ? 0 : 240 + kScreenGap;    // the locks and sparks fall on through to the touch screen
        const float cx = 200 - ox, cy = 120 + (ev ? 48 * kGame : 0) - oy;
        C2D_DrawRectSolid(-8, 0, 0.5f, 416, 240, C((u8)(0x14 * f.bgk), (u8)(0x17 * f.bgk), (u8)(0x20 * f.bgk)));
        if (finSheet) {
            MultTint mt;
            const float o = f.off * kGame;
            if (top && o < 400) {
                doorLayer(spr::door::door_left, cx - o, cy, 0.51f, 0, 1, 1); doorLayer(spr::door::door_right, cx + o, cy, 0.511f, 0, 1, 1);
                doorLayer(spr::door::circle_right, cx + o, cy, 0.52f, ev ? f.angle : -45, 1, 1); doorLayer(spr::door::circle_left, cx - o, cy, 0.521f, ev ? f.angle : -45, 1, 1);
            }
            const float u = f.lockT < 0 ? 0 : 1 - ease::pow5In(f.lockT / 2) ;   // pow5In from the target back to 0 as the time runs out
            for (int i = 0; i < 3; i++) {
                const float lx = (i == 0 ? -1000 : i == 2 ? 1000 : 0) * u * kGame, ly = (i == 1 ? -848 : 700) * u * kGame;
                doorLayer(spr::door::lock_red + i, cx + lx, cy + ly, 0.53f + 0.002f * i, 0, 1, 1);
                if (f.glow[i]) {
                    const float a = (std::cos((float)((osGetTime() / 4) % 360) * 3.14159265f / 180) + 3) / 4;
                    additive(true); doorLayer(spr::door::glow_red + i, cx + lx, cy + ly, 0.531f + 0.002f * i, 0, 1, a); additive(false);
                }
            }
        }
        const float fa = f.leaving ? f.outA : f.fadeT > 0 ? ease::fade(f.fadeT / 3) : 0;
        if (fa > 0) C2D_DrawRectSolid(-8, 0, 0.6f, 416, 240, C(0, 0, 0, (u8)(255 * fa)));
        if (!finSheet) return;
        MultTint mt; additive(true);
        for (int i = 0; i < 3; i++) if (f.flashT[i] >= 0) {               // DoorFlashEffect
            const float d = f.flashT[i] / 1.3f, s = ease::lerp(0.95f, 1.3f, ease::swingIn(d)), a = ease::fade(d);
            doorLayer(spr::door::glow_red + i, cx, cy, 0.61f, 0, s, a); doorLayer(spr::door::glow_red + i, cx, cy, 0.61f, 0, s * 1.1f, a);
        }
        for (auto& b : f.bits) {
            const float d = b.t, a = 1 - d < 0.1f ? ease::fade((1 - d) * 10) : ease::pow2Out(d), ang = std::atan2(-b.vy, b.vx) * 180 / 3.14159265f;
            const C2D_Image im = b.line ? img(g_sheet, spr::vfx_strikeLine2) : img(g_ghost, spr::ghost::glowSpark2);
            for (int k = 0; k < 2; k++) fxImg(im, b.x - ox, b.y - oy, 0.62f, ang, b.sc * frand(0.9f, 1.1f), b.sc * frand(0.9f, 1.1f), b.r, b.g, b.b, a);
        }
        additive(false);
    }
    void finaleDraw(bool top) {
        if (top) applyShake();
        stereo::Plane sp = top ? stereo::over(0.5f) : stereo::flat();
        if (fin.mode != Finale::Cut) { drawDoor(top); return; }
        C2D_DrawRectSolid(-20, -20, 0.5f, 440, 280, C(0, 0, 0));
        if (!top || !finSheet) return;
        MultTint mt;                                                     // 1920 x 1190 at y -50: 400 x 248, over the whole screen
        fxImg(C2D_SpriteSheetGetImage(finSheet, 0), 200, 120, 0.51f, 0, stereo::on ? 1.02f : 1, stereo::on ? 1.02f : 1, 1, 1, 1, fin.bgA);
        for (int i = 0; i < 3; i++) fxImg(C2D_SpriteSheetGetImage(finSheet, 1 + i), 200, 120, 0.52f + 0.01f * i, 0, stereo::on ? 1.02f : 1, stereo::on ? 1.02f : 1, 1, 1, 1, fin.pa[i]);
        if (fin.fadeIn > 0) C2D_DrawRectSolid(-20, -20, 0.6f, 440, 280, C(0, 0, 0, (u8)(255 * fin.fadeIn)));
    }

    // ======== VictoryScreen's backgrounds, on one tall field over both screens (y 0-240 the top, 264-504 the touch screen,
    // which is 40 px in). Ironclad: violet flames climbing it and slow sparks; the Silent: a hundred drifting stars and her
    // shoulder; the Defect: its eyes on the top screen and strings of bits; the Watcher: a turning wheel of eyes, centred on
    // the top screen (its outer rings lie past both screens and are left out).
    struct VicFx { int k; float x, y, vx, vy, t, dur, sc, rot; float r, g, b, a = 0; bool behind = true, flip = false; int spr = 0; std::string s; float inc = 0; bool fixed = false; };
    std::vector<VicFx> vic; float vicT = 0, vicT2 = 0, vicA = 0;
    static constexpr float kTall = 504;
    // new VictoryScreen(null)
    void startTrueVictory() {
        finaleSheet(nullptr);
        vic.clear(); vicT = vicT2 = vicA = 0;
        startDeath(true);
        static const char* const kPlus[4] = {"RUBY_PLUS", "EMERALD_PLUS", "SAPPHIRE_PLUS", "AMETHYST_PLUS"};
        ach::unlock(kPlus[(int)run.cls & 3]);
        if (ach::has("RUBY_PLUS") && ach::has("EMERALD_PLUS") && ach::has("SAPPHIRE_PLUS")) ach::unlock("THE_ENDING");
    }
    void tickVictoryFx() {
        const float dt = 1.0f / 60;
        vicT2 = std::min(1.0f, vicT2 + dt); vicT -= dt;
        const int cl = (int)run.cls;
        if (cl == 0 && vicT < 0) {
            vicT = 0.1f;
            for (int i = 0; i < 2; i++) {                                 // SlowFireParticleEffect
                VicFx p{}; p.k = 0; p.t = p.dur = 2; p.x = frand(0, 400); p.y = kTall + 20; p.vx = frand(-120, 120) * kGame; const float v = frand(5, 30); p.vy = -v * v * kGame * 1.6f;
                p.r = frand(0.3f, 0.4f); p.g = frand(0.3f, 0.7f); p.b = frand(0.8f, 1); p.rot = p.vx > 0 ? frand(-15, 0) : frand(0, 15); p.sc = frand(0.3f, 3); p.flip = coin(); vic.push_back(p);
            }
            for (int i = 0; i < 3; i++) {                                 // IroncladVictoryFlameEffect
                VicFx p{}; p.k = 1; p.t = p.dur = 1; p.x = frand(600, 1320) * kGame; p.y = kTall + 60; p.vx = (p.x > 200 ? -1 : 1) * frand(0, 120) * kGame; p.vy = -frand(600, 800) * kGame * 2.1f;
                p.r = frand(0.4f, 0.8f); p.g = frand(0.1f, 0.4f); p.b = frand(0.4f, 0.9f); p.sc = frand(6, 7); p.flip = coin(); p.behind = false; p.spr = std::rand() % 3; vic.push_back(p);
            }
        } else if (cl == 1 && vicT < 0) {
            vicT = 0.1f;
            for (int i = 0; i < 4 && vic.size() < 100; i++) {             // SilentVictoryStarEffect
                VicFx p{}; p.k = 2; p.t = p.dur = frand(10, 20); const float h = frand(0.15f, 0.9f); p.x = frand(-100, 1870) * kGame; p.y = kTall * (1 - h); p.vx = frand(12, 20) * kGame; p.vy = frand(-5, 5) * kGame;
                p.flip = coin(); p.rot = p.flip ? frand(-5, 5) : 0; p.r = frand(0.55f, 0.6f); p.g = frand(0.8f, 1); p.b = frand(0.95f, 1); p.sc = h * frand(1.5f, 1.8f); vic.push_back(p);
            }
        } else if (cl == 2 && vic.size() < 14) {                           // DefectVictoryNumberEffect
            VicFx p{}; p.k = 3; p.t = p.dur = frand(2, 4); p.x = frand(0, 380); p.y = frand(20, 480); p.r = frand(0.5f, 1); p.g = frand(0.5f, 1); p.b = frand(0.5f, 1); p.sc = frand(0.7f, 1.3f); p.inc = frand(0.02f, 0.1f);
            const int w = std::rand() % 101; if (w < 3) { p.s = w == 0 ? "H3110" : w == 1 ? "D00T D00T" : "<ERR0R>"; p.fixed = true; }
            vic.push_back(p);
        }
        vicA = ease::follow(vicA, 1, dt * 3);
        for (size_t i = 0; i < vic.size();) {
            VicFx& p = vic[i]; p.x += p.vx * dt; p.y += p.vy * dt; p.t -= dt;
            if (p.t < 0) { vic.erase(vic.begin() + i); continue; }
            const float h = p.dur / 2;
            switch (p.k) {
            case 0: p.a = 0.7f * ease::pow2Out(std::min(1.0f, p.t)); break;
            case 1: p.a = 0.8f * ease::pow3Out(p.t); p.sc += dt; break;
            case 2: p.a = 0.9f * (p.t > h ? 1 - ease::fade((p.t - h) / h) : ease::fade(p.t / h)); break;
            default:
                if (!p.fixed && (p.inc -= dt) < 0) { p.s += coin() ? '0' : '1'; p.inc = frand(0.1f, 0.4f); }
                p.a = p.t < 1 ? 0.5f * ease::gdxBounceOut(p.t) : ease::follow(p.a, 0.5f, dt * 3);
            }
            i++;
        }
    }
    void drawVictoryFx(bool behind, bool top, float z) {
        const float ox = top ? 0 : 40, oy = top ? 0 : 240 + kScreenGap;
        const int cl = (int)run.cls;
        if (cl == 1 && !behind && top) {                                 // renderShoulderImg (CampfireUI.hidden: shoulder2)
            const short* o = spr::kChrOffset[spr::shoulder2 - spr::kChrExtra]; C2D_ImageTint t; C2D_AlphaImageTint(&t, vicT2);
            C2D_DrawImageAt(img(g_sheet, spr::shoulder2), o[0], o[1], z, &t, 1, 1);
        }
        additive(true);
        if (behind && cl == 2 && top) {                                   // DefectVictoryEyesEffect, twice, breathing
            MultTint mt; const C2D_Image im = img(g_sheet, spr::end_eyes); const float t = death.t, y = 120 + 50 * kGame;
            fxImg(im, 200, y, z, 0, std::cos(t * 4) / 20 + 1, frand(0.99f, 1.01f), 0.5f, 0.8f, 1, vicA / 2);
            fxImg(im, 200, y, z, 0, (std::cos(t * 5) / 30 + 1) * frand(0.99f, 1.01f), frand(0.99f, 1.01f), 0.5f, 0.8f, 1, vicA / 2);
        }
        if (behind && cl == 3) {                                          // WatcherVictoryEffect
            MultTint mt;                                                  // an eye's offset turns and stretches with it (scale 1.5 x 3)
            static const float kR[7] = {100, 130, 170, 220, 300, 400, 510};
            const float rot = death.t * 5;
            for (int i = 0; i < 24; i++) for (float o : kR) for (int side = -1; side <= 1; side += 2) {
                const float ang = rot + i * 15, ra = ang * 3.14159265f / 180, dx = side * 1.5f * o * kGame, dy = -3 * o * kGame;
                const float in = std::fmod(ang + side * o / 100, 10.0f);
                const int fr = in < 0.5f ? 1 : in < 1.2f ? 2 : in < 2 ? 3 : in < 3 ? 4 : in < 4.2f ? 5 : in < 6 ? 6 : in < 7.5f ? 5 : in < 8.5f ? 4 : in < 9.3f ? 3 : 2;
                fxImg(img(g_orbs, spr::orbs::eye0 + fr), 200 + dx * std::cos(ra) - dy * std::sin(ra) - ox, 120 - (dx * std::sin(ra) + dy * std::cos(ra)) - oy, z, ang, 0.75f, 1.5f,
                      0.9f, 0.46f + i * 0.01f, 0.3f + (12 - i) * 0.05f, vicA);
            }
        }
        for (auto& p : vic) {
            if (p.behind != behind) continue;
            const float x = p.x - ox, y = p.y - oy;
            if (p.k == 3) {
                if (y > -20 && y < 240) { setOutlineColor(C(0, 0, 0, 1)); drawText(p.sc > 1 ? F_BIG : F_BOLD, p.s.c_str(), x, y, z, C2D_Color32f(p.r, p.g, p.b, p.a), 0, false); setOutlineColor(0); }
                continue;
            }
            MultTint mt;
            if (p.k == 1) fxImg(img(g_ghost, spr::ghost::flame4 + p.spr), x, y, z, 0, p.sc * (p.flip ? -1 : 1), p.sc, p.r, p.g, p.b, p.a * (top ? 1 : 0.3f));   // dimmer under the score and button
            else if (p.k == 0) { for (int k = 0; k < 2; k++) { const float s = p.sc * (k ? frand(0.8f, 1.2f) : 1); if (p.flip) fxImg(img(g_orbs, spr::orbs::glowSpark), x, y, z, p.rot, s / 2, s / 2, p.r, p.g, p.b, p.a); else fxImg(img(g_ghost, spr::ghost::glowSpark2), x, y, z, p.rot, s, s, p.r, p.g, p.b, p.a); } }
            else if (p.flip) fxImg(img(g_orbs, spr::orbs::shine1), x, y, z, p.rot, p.sc * frand(0.9f, 1.1f) / 2, p.sc * frand(0.8f, 1.3f) / 2, p.r, p.g, p.b, p.a);
            else fxImg(img(g_ghost, spr::ghost::glowSpark2), x, y, z, 0, p.sc * frand(0.9f, 1.1f), p.sc * frand(0.8f, 1.3f), p.r, p.g, p.b, p.a);
        }
        additive(false);
    }
