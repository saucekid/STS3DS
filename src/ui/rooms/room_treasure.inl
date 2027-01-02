// The treasure room (TreasureRoom + AbstractChest, included by src/ui/proto.cpp after Screen).
//
// The original: on entry getRandomChest and the chest's randomizeReward (treasureRng, in src/core/rooms.cpp); the
// ProceedButton reads "Skip Chest"; the chest stands at (WIDTH / 2 + 348, floorY + 192) on the room's floor, the player
// on the left; every 0.2 s while it is shut a ChestShineEffect (ROOM_SHINE_2, additive, bouncing up to its size, then
// fading by exp5In) and two SpookyChestEffects (env/smoke, grey-green, drifting and growing behind it). A click on the
// chest (or the select key) opens it: onChestOpen relics (Matryoshka), CHEST_OPEN, the gold (treasureRng, if it has
// any), the relic of its tier, the opened image, and the reward screen ("Treasure!" / "What's Inside?", no cards).
//
// Top screen: the room with the player and the chest in its place, its shine and smoke, nothing over it.
// Touch screen (as the campfire does): its own ground, not a second copy of the room: the dungeon's dark with the
// chest's gold light coming up from under it, and the chest itself at the touch view's scale (0.33, about 1.6x the
// top), its shine and smoke round it, as the thing to tap; the controller key's icon at the original's place
// (CHEST_LOC - (150, 210)); Skip Chest as the ProceedButton.
// Port motion (none of it in the original): the chest settles in with a small drop as the room opens; pressing it
// lights it (the original's hover: an additive 30% copy) and squeezes it; opening it kicks the lid open with a squash
// and throws gold sparks up out of it, on both screens; dust motes drift in the touch screen's light.
//
// The boss chest (TreasureRoomBoss + BossChest + BossRelicSelectScreen), the same room with `boss` set: SHRINE music,
// "Skip Chest", the chest rolled with three BOSS relics on entry, SpookierChestEffects (two every 0.02 s) behind it
// while it is shut. Opening it shows the three over the black screen and BOSS_CHEST_SMOKE in the original's
// triangle with "Choose a Relic", Skip (CancelButton) and, once one is touched, Confirm. Skip closes the chest (it can
// be opened again); a pick is obtained (Black Blood, Ring of the Serpent, Frozen Core and Holy Water replace the
// starter relic), and Proceed ("Proceed") goes on to the next act. BossChestShineEffects sparkle while it is up.
// Touch screen: the three large in the same triangle, tapped to pick, again (or Confirm) to take; the D-pad moves as
// the controller does (up the top one, left / right the lower ones). Top screen: the room dimmed, the relics over
// the smoke, the touched one's tip beside them.
struct TreasureRoomUi : RoomUi {
    Screen& s;
    explicit TreasureRoomUi(Screen& sc, bool bossChest = false) : s(sc), boss(bossChest) {}
    bool boss = false;
    bool blightChest = false; Blight chestBlights[3] = {BL_COUNT, BL_COUNT, BL_COUNT};   // Blight Chests past Act 3: two, in the lower slots
    bool slotOn(int i) const { return blightChest ? chestBlights[i] != BL_COUNT : i < (int)bossRelics.size() && bossRelics[i]; }
    C2D_Image slotImg(int i) const { return blightChest ? Screen::extraImg({true, (int)chestBlights[i]}, 2) : Screen::relicImgL(bossRelics[i]); }
    std::vector<const RelicDef*> bossRelics;      // BossChest.relics
    bool selUp = false, chose = false, confPress = false, skipPress = false;
    int sel = -1, focus = 0, pressRelic = -1;     // touchRelic, the D-pad's relic, the relic held under the stylus
    float selT = 0, bshineT = 0, spookT = 0, blackA = 0, procWait = -1, relK[3] = {1, 1, 1};
    struct BShine { float x, y, vy, dur, start, alpha, target, rot, scale, a; u8 g; };
    struct BSmoke { int spr; float x, y, vx, vy, av, rot, dur, scale, a, r, g, b; int flip; };
    struct Fly { const RelicDef* d; float x, y, t; int slot; };
    std::vector<BShine> bshines; std::vector<BSmoke> bsmokes; std::vector<Fly> flies;

    ChestSize size = ChestSize::Small;
    ChestRoll roll{};
    bool open = false, pressed = false;
    float t = 0, shinyTimer = 0, openT = -1, pressT = 0;

    struct Shine { float x, y, vy, dur, start, alpha, target, rot, scale; u8 b; float a; };
    struct Smoke { int spr; float x, y, vx, vy, av, rot, dur, start, scale, a; u8 c; };
    struct Spark { float x, y, vx, vy, life, dur, size; u8 g; };
    std::vector<Shine> shines; std::vector<Smoke> smokes; std::vector<Spark> sparksTop, sparksBot, motes;
    float moteT = 0;

    static float rnd(float a, float b) { return a + (b - a) * (std::rand() / (float)RAND_MAX); }
    static int rndi(int n) { return std::rand() % (n + 1); }
    static float backOut(float a) { const float c1 = 1.70158f, c3 = c1 + 1; float b = a - 1; return 1 + c3 * b * b * b + c1 * b * b; }

    // ---- the room in game coordinates (1920 x 1080, y up) seen through a view, as the campfire's
    struct View { float ax, ay, k; float x(float gx) const { return ax + gx * k; } float y(float gy) const { return ay - gy * k; } };
    static constexpr float kFloorGy = (240 - 180) / kGame;                 // AbstractDungeon.floorY: the creatures' feet
    static constexpr float kChestX = 960 + 348, kChestY = kFloorGy + 192;  // CHEST_LOC_X / CHEST_LOC_Y
    static constexpr float kFxPack = 3;                                    // the shine and the smoke are packed 3 times that: they grow
    static constexpr float kB = spr::treasure::kScale;                     // the touch view's scale (the art's packing)
    static View topView() { return {0, 240, kGame}; }
    // the chest's middle (its ink sits in the lower part of the 512 canvas, ~100 px under CHEST_LOC) at (150, 128)
    static View bottomView() { return {150 - kChestX * kB, 128 + (kChestY - 100) * kB, kB}; }

    int closedSpr() const { if (boss) return spr::treasure::bossChest; return size == ChestSize::Small ? spr::treasure::smallChest : size == ChestSize::Medium ? spr::treasure::mediumChest : spr::treasure::largeChest; }
    int chestSpr() const { return closedSpr() + (open ? 1 : 0); }

    void enter() override {
        if (boss) {
            s.beginRoomless(RoomType::Treasure);
            music::silenceBGM(); music::playTempBGM("SHRINE");           // TreasureRoomBoss.onPlayerEntry
            s.openProceedOnly(); s.procLabel = spr::kTreasureRoomBossText;  // "Skip Chest"
            blightChest = s.actNum() >= 4 && modOn(MOD_BLIGHT_CHESTS);
            if (blightChest) {                                           // the room INCOMPLETE until one is taken: no Skip Chest
                s.procShow = false; focus = 1;
                const auto p = rollChestBlights(s.run.relicRng, s.c->player.maxHealth); chestBlights[1] = p.first; chestBlights[2] = p.second;
            } else for (int i = 0; i < 3; i++) bossRelics.push_back(returnRandomRelic(s.run.relicPools, RelicTier::Boss, s.spawnContext()));
            for (auto* d : bossRelics) if (d) seen::mark('R', d->id);
            seen::flush();
            return;
        }
        s.beginRoomless(RoomType::Treasure);
        size = getRandomChest(s.run.treasureRng);                 // TreasureRoom.onPlayerEntry: getRandomChest
        roll = randomizeChestReward(size, s.run.treasureRng);     // the chest's constructor
        s.openProceedOnly(); s.procLabel = spr::kTreasureRoomText;   // proceedButton.setLabel("Skip Chest")
    }

    // ---- BossChest.open / BossRelicSelectScreen
    // the slots (game px, y up): SLOT_1 (W/2 + 4, floorY + 360), SLOT_2 (W/2 - 116, floorY + 225), SLOT_3 (W/2 + 124, ...)
    static constexpr float kSlotGx[3] = {960 + 4, 960 - 116, 960 + 124}, kSlotGy[3] = {kFloorGy + 360, kFloorGy + 225, kFloorGy + 225};
    // the touch screen's triangle: the same shape at half the game's size round (160, 104)
    static float botX(int i) { return 160 + (kSlotGx[i] - 960) * 0.55f; }
    static float botY(int i) { return 104 - (kSlotGy[i] - (kFloorGy + 290)) * 0.55f; }
    int relicAt(int px, int py) const {
        for (int i = 0; i < 3; i++) if (slotOn(i) && std::fabs(px - botX(i)) < 34 && std::fabs(py - botY(i)) < 34) return i;
        return -1;
    }
    void openBoss() {
        open = true; openT = 0; pressed = false;
        s.procLabel = spr::kBossChestText;                               // BossChest.open: "Proceed"
        sfx::play("CHEST_OPEN");
        for (int i = 0; i < 3; i++) if (slotOn(i)) s.smokePuff(kSlotGx[i] * kGame, 240 - kSlotGy[i] * kGame, 0.345f);   // AbstractRelic.spawn: SmokePuffEffect
        selUp = true; sel = -1; selT = 0; bshineT = 0; confPress = skipPress = false; pressRelic = -1;
        s.procShow = false;                                              // proceedButton.hide
        s.bannerAppear(spr::kBossRelicText[blightChest ? 6 : 2], false);                   // "Choose a Relic"
        s.retX = -400 * Screen::kRetK; s.confX = 400 * Screen::kRetK;
    }
    void closeSelect() { selUp = false; s.dyn.show = false; }
    void skipBoss() { if (blightChest) return;                                                   // relicSkipLogic: the chest shuts again
        sfx::play("CHEST_OPEN"); open = false; closeSelect();
        procWait = 0.25f;                                                // rewardPopOutTimer 0.25
    }
    void takeBoss(int i) {                                               // bossObtainLogic / relicObtainLogic
        if (!slotOn(i)) return;
        if (blightChest) { chose = true; closeSelect(); procWait = 0.6f; s.takeBlight(chestBlights[i]); return; }   // blightObtainLogic
        const RelicDef* d = bossRelics[i];
        chose = true; closeSelect();
        const char* id = d->id;
        if (!std::strcmp(id, "Black Blood") || !std::strcmp(id, "Ring of the Serpent") || !std::strcmp(id, "FrozenCore") || !std::strcmp(id, "HolyWater")) {
            s.replaceRelic(0, d); sfx::play(d->landing); procWait = 0.25f;   // instantObtain(player, 0, true)
        } else {
            s.obtainRelic(d); sfx::play(d->landing);
            flies.push_back({d, kSlotGx[i] * kGame, 240 - kSlotGy[i] * kGame, 0, (int)s.run.relics.size() - 1});
            procWait = 1.0f;                                             // Proceed once it has landed
        }
    }

    // AbstractChest.open(false)
    void openChest() {
        if (boss) { if (!open && !chose) openBoss(); return; }
        if (open) return;
        open = true; openT = 0; pressed = false;
        s.procLabel = nullptr;
        std::vector<Screen::RwItem> items;
        for (auto& r : s.run.relics)                               // onChestOpen: Matryoshka (counter 2 -> 0)
            if (r.def && !std::strcmp(r.def->id, "Matryoshka") && r.counter > 0) {
                r.counter--; r.flash = 2;
                RelicTier t = s.run.relicRng.randomBoolean(0.75f) ? RelicTier::Common : RelicTier::Uncommon;
                Screen::RwItem it; it.type = Screen::RwItem::Relic; it.relic = returnRandomRelic(s.run.relicPools, t, s.spawnContext());
                if (it.relic) items.push_back(it);
                if (r.counter == 0) r.counter = -2;
            } else if (r.def && !std::strcmp(r.def->id, "Cursed Key")) {   // onChestOpen(false): a curse (cardRng)
                s.obtainCardShown(randomCurse(s.run.cardRng));
            }
        sfx::play("CHEST_OPEN");
        if (roll.gold) { Screen::RwItem it; it.type = Screen::RwItem::Gold; it.gold = chestGold(size, s.run.treasureRng); items.push_back(it); }
        { Screen::RwItem it; it.type = Screen::RwItem::Relic; it.relic = returnRandomRelic(s.run.relicPools, roll.tier, s.spawnContext()); if (it.relic) items.push_back(it); }
        // addSapphireKey: linked to the chest's relic, one or the other
        if (s.run.finalAct && !s.run.sapphireKey && !items.empty() && items.back().type == Screen::RwItem::Relic) {
            items.back().linked = true; Screen::RwItem k; k.type = Screen::RwItem::SapphireKey; k.linked = true; items.push_back(k);
        }
        for (auto& r : s.run.relics)                               // onChestOpenAfter(false): N'loth's Mask takes a relic
            if (r.def && !std::strcmp(r.def->id, "NlothsMask") && r.counter > 0) {
                r.counter--; r.flash = 2;
                for (size_t i = 0; i < items.size(); i++) if (items[i].type == Screen::RwItem::Relic) {
                    const bool lk = items[i].linked; items.erase(items.begin() + i);   // removeOneRelicFromRewards: its linked key too
                    if (lk && i < items.size() && items[i].type == Screen::RwItem::SapphireKey) items.erase(items.begin() + i);
                    break; }
                if (r.counter == 0) r.counter = -2;
            }
        s.openChestRewards(items);
        // port: the lid kicks open and gold sparks fly up out of it
        for (int i = 0; i < 26; i++) {
            float ang = rnd(-2.6f, -0.55f), sp = rnd(70, 200);
            sparksTop.push_back({272 + rnd(-12, 12), 240 - (kChestY - 60) * kGame, std::cos(ang) * sp * 0.6f, std::sin(ang) * sp * 0.6f, 0, rnd(0.6f, 1.1f), rnd(1.5f, 2.5f), (u8)rnd(170, 235)});
            sparksTop.back().life = sparksTop.back().dur;
        }
    }

    // ---- update
    void spawnShine() {                                            // ChestShineEffect (centred: the packed image's middle)
        Shine e{};
        e.dur = e.start = rnd(1, 3);
        e.x = kChestX + rnd(-200, 170); e.y = kChestY + rnd(-250, 50);
        e.vy = rnd(10, 50); e.alpha = rnd(0.7f, 1); e.a = e.alpha; e.b = (u8)(255 * rnd(0.6f, 0.9f));
        e.target = rnd(0.5f, 1.2f); e.scale = 0.01f; e.rot = rnd(-3, 3);
        shines.push_back(e);
    }
    void spawnSmoke() {                                            // SpookyChestEffect (renderBehind)
        Smoke m{};
        m.spr = spr::treasure::smoke1 + rndi(2);
        m.dur = m.start = rnd(4, 7);
        m.x = kChestX; m.y = kChestY - 150;
        m.vx = rnd(-100, 100); m.vy = rnd(-30, 30); m.av = rnd(-100, 100); m.rot = 0;
        float tmp = rnd(0.4f, 0.9f); m.c = (u8)(255 * tmp);
        m.scale = rnd(0.8f, 1.2f); m.a = 0;
        smokes.push_back(m);
    }
    static void tickSparks(std::vector<Spark>& v, float dt, float grav) {
        for (size_t i = 0; i < v.size();) {
            Spark& e = v[i];
            e.x += e.vx * dt; e.y += e.vy * dt; e.vy += grav * dt; e.vx *= 0.985f;
            e.life -= dt;
            if (e.life <= 0) v.erase(v.begin() + i); else i++;
        }
    }
    void tickBoss(float dt) {
        if (!open && !chose && !g_opt.noFx && (spookT -= dt) < 0) {                     // TreasureRoomBoss.updateShiny: 2 every 0.02 s
            spookT = 0.02f;
            for (int k = 0; k < 2; k++) {
                BSmoke m{}; m.spr = spr::vfx_smoke1 + rndi(2); m.dur = 3;
                m.x = kChestX + rnd(-30, 30); m.y = kChestY - rnd(120, 190);
                m.vx = rnd(-120, 120); m.vy = rnd(-50, 100); m.av = rnd(-150, 150); m.rot = 0;
                float tmp = rnd(0.3f, 0.9f); m.r = tmp * rnd(0.7f, 1); m.g = tmp * rnd(0.5f, 0.9f); m.b = tmp;
                m.scale = rnd(0.5f, 3); m.flip = rndi(3);
                bsmokes.push_back(m);
            }
        }
        for (size_t i = 0; i < bsmokes.size();) {
            BSmoke& m = bsmokes[i];
            m.x += m.vx * dt; m.y += m.vy * dt; m.rot += m.av * dt;
            float el = 3 - m.dur;
            m.a = el < 1 ? 0.3f * ease::fade(el) : m.dur < 2 ? 0.3f - 0.3f * ease::fade(1 - m.dur / 2) : 0.3f;
            m.dur -= dt; m.scale += dt;
            if (m.dur < 0) bsmokes.erase(bsmokes.begin() + i); else i++;
        }
        blackA = selUp ? std::min(0.85f, blackA + dt * 2) : std::max(0.0f, blackA - dt * 2);   // showBlackScreen
        if (selUp) {
            selT += dt;
            if ((bshineT -= dt) < 0 && !g_opt.noFx) {                                   // BossChestShineEffect: over the middle, and anywhere
                bshineT = 0.1f;
                for (int k = 0; k < 2; k++) {
                    BShine e{}; e.dur = e.start = k == 0 ? rnd(1, 3) : rnd(1, 2);
                    e.x = k == 0 ? 960 + rnd(-450, 450) : rnd(0, 1920); e.y = k == 0 ? 540 + rnd(-200, 250) : rnd(0, 1080 - 128);
                    e.vy = rnd(10, 50); e.alpha = rnd(0.7f, 1); e.a = e.alpha; e.g = (u8)(255 * rnd(0.4f, 0.9f));
                    e.target = k == 0 ? rnd(0.5f, 1.3f) : rnd(0.7f, 1.3f); e.scale = 0.01f; e.rot = rnd(-3, 3);
                    bshines.push_back(e);
                }
            }
            for (int i = 0; i < 3; i++) {                                // hovered 1.25 (the touched one), else back to 1
                float tk = i == sel ? 1.25f : i == focus && s.buttonsMode ? 1.12f : 1;
                relK[i] += (tk - relK[i]) * std::min(1.0f, dt * 10);
            }
        }
        for (size_t i = 0; i < bshines.size();) {
            BShine& e = bshines[i];
            if (e.vy != 0) { e.y += e.vy * dt; if (e.vy < 0.5f) e.vy = 0; }
            float u = std::min(1.0f, (e.start - e.dur) * 2), tmp = 0.01f + (e.target - 0.01f) * ease::gdxBounceOut(u);
            e.scale = tmp * tmp; e.dur -= dt;
            if (e.dur < e.start / 2) e.a = e.alpha * ease::exp5In(e.dur / (e.start / 2));
            if (e.dur < 0) bshines.erase(bshines.begin() + i); else i++;
        }
        for (size_t i = 0; i < flies.size();) {                          // obtain(): lerp at 6/s to its slot on the bar
            flies[i].t += dt;
            if (flies[i].t > 1.1f) flies.erase(flies.begin() + i);   // obtain(): no flash()
            else i++;
        }
        s.flyingSlots.clear(); for (auto& f : flies) s.flyingSlots.push_back(f.slot);
        if (procWait > 0 && (procWait -= dt) <= 0) { procWait = -1; s.procShow = true; s.procX = Screen::kProcHide; }
#if defined(STS3DS_DEV) && defined(STS3DS_BOSSCHESTDEMO)
        if (t > 2.5f && !open && !chose) openChest();
        if (selUp && selT > 2.0f && sel < 0) sel = 1;
        if (selUp && selT > 4.0f) takeBoss(sel);
        { static float pt = 0; if (chose && s.procShow && (pt += dt) > 1.5f) { pt = -99; s.proceed(); } }
#endif
    }
    ~TreasureRoomUi() override { s.flyingSlots.clear(); }
    void tick() override {
        const float dt = 1.0f / 60;
        t += dt;
        if (boss) { tickBoss(dt); if (pressT > 0) pressT = std::max(0.0f, pressT - dt); return; }
        if (pressT > 0) pressT = std::max(0.0f, pressT - dt);
        if (!open) {                                               // TreasureRoom.updateShiny
            shinyTimer -= dt;
            if (shinyTimer < 0 && !g_opt.noFx) { shinyTimer = 0.2f; spawnShine(); spawnSmoke(); spawnSmoke(); }
        }
        for (size_t i = 0; i < shines.size();) {
            Shine& e = shines[i];
            if (e.vy != 0) { e.y += e.vy * dt; if (e.vy < 0.5f) e.vy = 0; }   // (its lerp's result is dropped: vY stays)
            float u = std::min(1.0f, (e.start - e.dur) * 2);
            float tmp = 0.01f + (e.target - 0.01f) * ease::gdxBounceOut(u);
            e.scale = tmp * tmp;
            e.dur -= dt;
            if (e.dur < e.start / 2) e.a = e.alpha * ease::exp5In(e.dur / (e.start / 2));
            if (e.dur < 0) shines.erase(shines.begin() + i); else i++;
        }
        for (size_t i = 0; i < smokes.size();) {
            Smoke& m = smokes[i];
            m.x += m.vx * dt; m.y += m.vy * dt; m.vx *= 0.99f; m.rot += m.av * dt;
            float el = m.start - m.dur;
            if (el < 1.5f) m.a = 0.4f * ease::fade(el / 1.5f);
            else if (m.dur < 4) m.a = 0.4f - 0.4f * ease::fade(1 - m.dur / 4);
            m.dur -= dt; m.scale += dt / 3;
            if (m.dur < 0) smokes.erase(smokes.begin() + i); else i++;
        }
        if (openT >= 0) {
            float before = openT; openT += dt;
            if (before < 0.02f && openT >= 0.02f) {                // the touch screen's burst, once the screen is set
                View v = bottomView();
                for (int i = 0; i < 40; i++) {
                    float ang = rnd(-2.7f, -0.45f), sp = rnd(120, 330);
                    sparksBot.push_back({v.x(kChestX) + rnd(-20, 20), v.y(kChestY - 60), std::cos(ang) * sp, std::sin(ang) * sp, 0, rnd(0.6f, 1.2f), rnd(2, 3.5f), (u8)rnd(170, 235)});
                    sparksBot.back().life = sparksBot.back().dur;
                }
            }
        }
        tickSparks(sparksTop, dt, 160); tickSparks(sparksBot, dt, 260);
        if ((moteT -= dt) < 0) {                                   // dust in the chest's light
            moteT = rnd(0.15f, 0.35f);
            motes.push_back({rnd(60, 250), rnd(150, 230), rnd(-6, 6), -rnd(8, 18), 0, rnd(3, 6), rnd(1, 2), (u8)rnd(150, 220)});
            motes.back().life = motes.back().dur;
        }
        tickSparks(motes, dt, 0);
#if defined(STS3DS_DEV) && defined(STS3DS_TREASUREDEMO)
        if (t > 2.5f && !open) openChest();
        if (t > 3.5f && t < 3.52f && open && !s.rw.empty()) { s.buttonsMode = true; s.rwFocus = (int)s.rw.size() - 1; }   // the relic's view
#endif
    }

    // ---- input: the chest is the button (its Hitbox, per size); A is the select key
    bool onChest(int px, int py) const {
        View v = bottomView();
        float w = size == ChestSize::Large ? 340 : 256, h = size == ChestSize::Medium ? 270 : 200;
        float cy = kChestY - (size == ChestSize::Small ? 150 : size == ChestSize::Medium ? 90 : 120);
        return std::fabs(px - v.x(kChestX)) < w / 2 * v.k && std::fabs(py - v.y(cy)) < h / 2 * v.k;
    }
    bool inputBoss(u32 down, u32 up, u32 held) {
        touchPosition tp; hidTouchRead(&tp);
        if (down & (KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT)) {     // updateControllerInput
            s.buttonsMode = true;
            if (down & KEY_DLEFT) focus = 1; else if (down & KEY_DRIGHT) focus = 2; else if ((down & KEY_DUP) && !blightChest) focus = 0;
            else if ((down & KEY_DDOWN) && focus == 0) focus = 1;
            sel = -1; return true;
        }
        if (down & KEY_A) { if (sel == focus) takeBoss(sel); else { sel = focus; s.confX = 400 * Screen::kRetK; sfx::play("UI_CLICK_1"); } return true; }
        if (down & KEY_B) { skipBoss(); return true; }
        if (down & KEY_TOUCH) {
            s.buttonsMode = false;
            if (sel >= 0 && Screen::onConfirm(tp.px, tp.py)) { confPress = true; return true; }
            if (!blightChest && Screen::onReturn(tp.px, tp.py)) { skipPress = true; return true; }
            pressRelic = relicAt(tp.px, tp.py);
            return true;
        }
        if (held & KEY_TOUCH) {
            if (confPress && !Screen::onConfirm(tp.px, tp.py)) confPress = false;
            if (skipPress && !Screen::onReturn(tp.px, tp.py)) skipPress = false;
            if (pressRelic >= 0 && relicAt(tp.px, tp.py) != pressRelic) pressRelic = -1;
            return true;
        }
        if (up & KEY_TOUCH) {
            if (confPress) { confPress = false; if (sel >= 0) takeBoss(sel); return true; }
            if (skipPress) { skipPress = false; skipBoss(); return true; }
            if (pressRelic >= 0) {                                       // a tap on a relic: touch it; on the touched one, take it
                int i = pressRelic; pressRelic = -1;
                if (sel == i) takeBoss(i); else { sel = i; focus = i; s.confX = 400 * Screen::kRetK; sfx::play("UI_CLICK_1"); }
                return true;
            }
            sel = -1;                                                    // a release elsewhere drops the touched relic
            return true;
        }
        return true;
    }
    bool input(u32 down, u32 up, u32 held) override {
        (void)held;
        if (boss && selUp) return inputBoss(down, up, held);
        if (boss && (chose || procWait > 0)) return false;
        if (open) return false;
        if (down & KEY_A) { openChest(); return true; }
        touchPosition tp; hidTouchRead(&tp);
        if (down & KEY_TOUCH) { if (onChest(tp.px, tp.py)) { pressed = true; pressT = 0.12f; return true; } return false; }
        if (pressed && (held & KEY_TOUCH)) { if (!onChest(tp.px, tp.py)) pressed = false; return true; }
        if (pressed && (up & KEY_TOUCH)) { pressed = false; openChest(); return true; }
        return false;
    }

    // ---- drawing
    // the chest: its crop placed on its 512 canvas centred at CHEST_LOC; port squash on opening, squeeze when pressed
    void drawChest(const View& v, float z, bool glow) {
        int id = chestSpr();
        C2D_Image im = img(g_treasure, id);
        const short* b = spr::treasure::kBox[id];
        float k = v.k / kB;                                        // packed at kB
        float settle = std::min(1.0f, t / 0.45f), drop = (1 - ease::pow3Out(settle)) * 14;
        float sq = 1, st = 1;
        if (openT >= 0 && openT < 0.4f) { float u = openT / 0.4f, w = std::sin(u * 3.14159f) * (1 - u); sq = 1 + 0.10f * w; st = 1 - 0.08f * w; }
        if (pressed || pressT > 0) { sq *= 1.03f; st *= 0.97f; }
        // the crop's bottom middle on the floor line it stands on, so the squash keeps its feet
        float bx = v.x(kChestX - 256 + (b[0] + b[2]) / 2.0f), by = v.y(kChestY + 256 - b[3]) - drop * v.k / kB * 0.5f;
        float w = im.subtex->width * k * sq, h = im.subtex->height * k * st;
        C2D_DrawImageAt(im, bx - w / 2, by - h, z, nullptr, k * sq, k * st);
        if (cursedKey() && openT < 0) if (auto* ck = s.ownedRelic("Cursed Key"))   // Minty Spire: the key hangs on the chest
            C2D_DrawImageAtRotated(Screen::relicImgL(ck->def), bx - w * 0.5f, by - h * 0.5f, z + 0.002f, -42 * 3.14159265f / 180, nullptr, 128 * v.k / 72, 128 * v.k / 72);
        if (glow) {                                                // the hover: an additive 30% copy
            C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 255, 255, 77), 0);
            additive(true); C2D_DrawImageAt(im, bx - w / 2, by - h, z + 0.001f, &g, k * sq, k * st); additive(false);
        }
    }
    bool cursedKey() const { return modui::minty(modui::M_ALWAYS) && s.ownedRelicDef("Cursed Key") && !boss; }
    void drawSmoke(const View& v, float z) {
        const bool cursed = cursedKey();
        soft(true);                                                // half-clear puffs: colour-only
        for (const Smoke& m : smokes) if (m.a > 0) {
            C2D_Image im = img(g_treasure, m.spr);
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, cursed ? (m.av > 0 ? C(160, 32, 240, (u8)(255 * m.a)) : C(178, 34, 34, (u8)(255 * m.a))) : C((u8)(m.c * 0.75f), m.c, m.c, (u8)(255 * m.a)), 1);
            float k = m.scale * v.k / kB / kFxPack;
            drawCentred(im, v.x(m.x), v.y(m.y), z, -m.rot * 3.14159265f / 180, &ti, k, k);
        }
        soft(false);
    }
    void drawShine(const View& v, float z) {
        additive(true);
        C2D_Image im = img(g_treasure, spr::treasure::shine); const bool cursed = cursedKey();
        for (const Shine& e : shines) if (e.a > 0) {
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, cursed ? C(178, 34, (u8)std::min(255, 34 + 255 - e.b), (u8)(255 * e.a)) : C(255, 255, e.b, (u8)(255 * e.a)), 1);
            float k = e.scale * v.k / kB / kFxPack;
            drawCentred(im, v.x(e.x), v.y(e.y), z, -e.rot * 3.14159265f / 180, &ti, k * rnd(0.9f, 1.1f), k * rnd(0.7f, 1.3f));
        }
        additive(false);
    }
    static void drawSparks(const std::vector<Spark>& v, float z) {
        if (v.empty()) return;
        additive(true);
        C2D_Image d = img(g_sheet, spr::vfx_blurDot2);
        for (const Spark& e : v) {
            float u = e.life / e.dur, a = std::min(1.0f, (1 - u) * 6) * std::min(1.0f, u * 2);
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(255, e.g, (u8)(e.g / 3), (u8)(255 * a)), 1);
            float k = e.size * 2 / d.subtex->width;
            C2D_DrawImageAtRotated(d, e.x, e.y, z, 0, &ti, k, k);
        }
        additive(false);
    }
    void drawBossSmoke(const View& v, float z) {
        soft(true);
        for (const BSmoke& m : bsmokes) if (m.a > 0) {
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, C2D_Color32f(m.r, m.g, m.b, m.a), 1);
            float k = m.scale * v.k;
            drawCentred(img(g_sheet, m.spr), v.x(m.x), v.y(m.y), z, -m.rot * 3.14159265f / 180, &ti, k * (m.flip & 1 ? -1 : 1), k * (m.flip & 2 ? -1 : 1));
        }
        soft(false);
    }
    void drawBShines(float z, bool top) {                                // BossChestShineEffect: additive, pinkish white
        additive(true);
        C2D_Image im = img(g_treasure, spr::treasure::shine);
        for (const BShine& e : bshines) if (e.a > 0) {
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, C(255, e.g, 255, (u8)(255 * e.a)), 1);
            float x = top ? e.x * kGame : 160 + (e.x - 960) * 0.2f, y = top ? 240 - e.y * kGame : 120 - (e.y - 540) * 0.2f;
            float k = e.scale * (top ? kGame : 0.2f) / kB / kFxPack;
            drawCentred(im, x, y, z, -e.rot * 3.14159265f / 180, &ti, k * rnd(0.9f, 1.1f), k * rnd(0.9f, 1.1f));
        }
        additive(false);
    }
    void drawRelicGlow(C2D_Image im, float x, float y, float z, float k, float a) {
        C2D_ImageTint o; C2D_PlainImageTint(&o, C(0, 0, 0, (u8)(90 * a)), 1);   // the outline's shadow
        C2D_DrawImageAtRotated(im, x, y + 2, z, 0, &o, k * 1.06f, k * 1.06f);
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAtRotated(im, x, y, z + 0.001f, 0, &t, k, k);
    }
    // GlowRelicParticle: every 0.5 s a copy leaves the relic, growing to twice its size and fading (from half) over 3 s
    void drawRelicGhosts(C2D_Image im, float x, float y, float z, float k, float a) {
        additive(true);
        for (float age = std::fmod(selT, 0.5f); age < 3 && age < selT; age += 0.5f) {
            const float e = ease::fade(age / 3), g = k * (1 + e);
            C2D_ImageTint t; C2D_AlphaImageTint(&t, (1 - e) / 2 * a); C2D_DrawImageAtRotated(im, x, y, z, 0, &t, g, g);
        }
        additive(false);
    }
    void drawBossTop() {
        View v = topView();
        const float a = std::min(1.0f, selT / 0.3f);
        if (blackA > 0) C2D_DrawRectSolid(-8, 22, 0.32f, 416, 218, C(0, 0, 0, (u8)(255 * blackA)));   // under the top panel
        drawBossSmoke(v, 0.30f);
        drawChest(v, 0.325f, pressed);
        if (selUp) {
            C2D_ImageTint ot; C2D_AlphaImageTint(&ot, a);                // BOSS_CHEST_SMOKE at (W/2 - 490, floorY - 58)
            C2D_Image ov = img(g_treasure, spr::treasure::bossOverlay);
            const float ok = kGame / kB;
            C2D_DrawImageAt(ov, (960 - 490) * kGame, 240 - (kFloorGy - 58) * kGame - ov.subtex->height * ok, 0.33f, &ot, ok, ok);
            for (int i = 0; i < 3; i++) if (slotOn(i)) {             // the relics, floating (FloatyEffect), larger when touched
                float bob = std::sin(t * 2 + i * 2.1f) * 1.5f;
                drawRelicGhosts(slotImg(i), kSlotGx[i] * kGame, 240 - kSlotGy[i] * kGame + bob, 0.3345f, 0.5f, a);
                drawRelicGlow(slotImg(i), kSlotGx[i] * kGame, 240 - kSlotGy[i] * kGame + bob, 0.335f + i * 0.002f, 0.55f * relK[i], a);
            }
            s.drawBannerDyn(0.885f);
            int tipI = sel >= 0 ? sel : s.buttonsMode ? focus : -1;
            if (blightChest && tipI >= 0 && slotOn(tipI)) {
                const Screen::TrayX e{true, (int)chestBlights[tipI]};
                ShopRoomUi::tipBox(tipI != 1 ? 262 : 8, 98, 130, spr::kBlights[e.id].name, s.extraDesc(e).c_str(), 0.37f);
            } else if (!blightChest && tipI >= 0 && bossRelics[tipI]) if (const spr::RelicText* rt = Screen::relicText(bossRelics[tipI])) {
                bool right = tipI != 1;                                  // beside it, away from the middle
                float tx = right ? 262 : 8;
                ShopRoomUi::tipBox(tx, 98, 130, rt->name, relicDescription(bossRelics[tipI], rt->desc, rt->descCount, ".").c_str(), 0.37f);
            }
        }
        drawBShines(0.38f, true);
        for (const Fly& f : flies) {                                     // to the bar, over it
            const float u = 1 - std::exp(-6 * f.t);
            float tx = Screen::kRowX + f.slot * s.rowStep(), ty = Screen::kRowY;
            float x = f.x + (tx - f.x) * u, y = f.y + (ty - f.y) * u, k = 0.55f + (44.0f / 72 - 0.55f) * u;
            drawCentred(Screen::relicImgL(f.d), x, y, 0.995f, 0, nullptr, k, k);
        }
    }
    void drawBossBottom() {
        const float a = std::min(1.0f, selT / 0.3f);
        C2D_DrawRectSolid(0, 0, 0.10f, 320, 240, C(0, 0, 0, (u8)(255 * 0.75f * a)));
        drawBShines(0.11f, false);
        C2D_ImageTint ot; C2D_AlphaImageTint(&ot, a * 0.9f);
        C2D_Image ov = img(g_treasure, spr::treasure::bossOverlay);
        // BOSS_CHEST_SMOKE where the triangle's scale (0.55 a game px) puts it: (W/2 - 490, floorY - 58), 1024 x 766
        const float ok = 0.55f / kB, ox = 160 + (470 - 960) * 0.55f, oy = 104 - (kFloorGy - 58 + 766 - (kFloorGy + 290)) * 0.55f;
        C2D_DrawImageAt(ov, ox, oy, 0.115f, &ot, ok, ok);
        for (int i = 0; i < 3; i++) if (slotOn(i)) {
            float x = botX(i), y = botY(i) + std::sin(t * 2 + i * 2.1f) * 2, k = relK[i] * (pressRelic == i ? 0.95f : 1);
            if (i == sel) {                                              // the touched one: a pulsing light under it
                additive(true); C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 200, 255, (u8)(110 + 50 * std::sin(t * 5))), 1);
                drawCentred(img(g_camp, spr::camp::smoke1), x, y, 0.12f, 0, &g, 1.1f, 1.1f); additive(false);
            }
            drawRelicGhosts(slotImg(i), x, y, 0.1295f, 0.9f, a * 0.6f);   // port: softer here, the names sit close
            C2D_SpriteSheet close = blightChest ? nullptr : relicSheet((int)(bossRelics[i] - kRelicDefs));   // the 200 px picture
            if (close) { const C2D_Image im = C2D_SpriteSheetGetImage(close, 0); drawRelicGlow(im, x, y, 0.13f + i * 0.002f, k * 72 / im.subtex->width, a); }
            else drawRelicGlow(slotImg(i), x, y, 0.13f + i * 0.002f, k, a);
            if (i == focus && s.buttonsMode && i != sel) s.reticleBox(x, y, 34, 34, 1, 0.14f);
        }
        if (!blightChest) { s.retPress = skipPress; s.returnButton(0.2f, spr::kBossRelicText[3]); }   // Skip
        if (sel >= 0) { s.confPress = confPress; s.confirmButton(0.2f); }       // Confirm
    }
    bool underFx() const override { return !boss; }
    void drawTop() override {
        if (boss) { drawBossTop(); return; }
        View v = topView();
        drawSmoke(v, 0.30f);
        drawChest(v, 0.31f, pressed);
        drawShine(v, 0.33f);
        drawSparks(sparksTop, 0.34f);
    }
    bool covers() const override { return true; }
    void drawBottom() override {
        View v = bottomView();
        if (boss && selUp) { drawBottomRoom(v); drawBossBottom(); s.iconRow(); return; }
        drawBottomRoom(v);
        if (!open && !boss) drawOpenHint(v);
        if (!open && boss && !chose) drawOpenHint(v);
        s.iconRow();
    }
    void drawBottomRoom(const View& v) {
        // the ground: the dungeon's dark, a little warmer at the foot, and the chest's light (gold, breathing slowly)
        C2D_DrawRectangle(0, 0, 0.01f, 320, 240, C(26, 22, 28), C(26, 22, 28), C(14, 10, 12), C(14, 10, 12));
        float breathe = 0.85f + 0.15f * std::sin(t * 1.6f), lit = open ? std::max(0.35f, 1 - std::max(0.0f, openT) * 0.8f) : 1;
        C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 190, 80, (u8)(255 * 0.20f * breathe * lit)), 1);
        additive(true);
        drawCentred(img(g_camp, spr::camp::smoke1), v.x(kChestX), v.y(kChestY - 130), 0.015f, 0, &g, 3.6f, 2.2f);
        if (openT >= 0 && openT < 0.6f) {                          // the light leaping out as the lid goes
            C2D_ImageTint f; C2D_PlainImageTint(&f, C(255, 220, 120, (u8)(255 * 0.45f * (1 - openT / 0.6f))), 1);
            drawCentred(img(g_camp, spr::camp::smoke2), v.x(kChestX), v.y(kChestY - 40), 0.016f, 0, &f, 2.5f + openT * 3, 3.0f + openT * 3);
        }
        additive(false);
        drawSparks(motes, 0.02f);
        // the floor it stands on: a soft shadow
        C2D_ImageTint sh; C2D_PlainImageTint(&sh, C(0, 0, 0, 110), 1);
        soft(true); drawCentred(img(g_camp, spr::camp::smoke3), v.x(kChestX), v.y(kChestY - 228), 0.03f, 0, &sh, 2.6f, 0.45f); soft(false);
        drawSmoke(v, 0.04f);
        if (boss) drawBossSmoke(v, 0.045f);
        drawChest(v, 0.05f, pressed);
        drawShine(v, 0.06f);
        drawSparks(sparksBot, 0.07f);
    }
    void drawOpenHint(const View& v) {
        {   // the select key's icon (the original's sits at CHEST_LOC - (150, 210), on the big chest's foot): under it here
            float a = std::min(1.0f, std::max(0.0f, (t - 0.5f) / 0.4f));
            C2D_ImageTint it; C2D_AlphaImageTint(&it, a);
            C2D_Image bi = img(g_sheet, spr::btn_a);
            float tw = textWidth(F_BODY, tr("Open")), bw = bi.subtex->width, w = bw + 3 + tw;
            float ix = v.x(kChestX) - w / 2, iy = v.y(kChestY - 280);
            C2D_DrawImageAt(bi, ix, iy - bi.subtex->height / 2.0f, 0.08f, &it, 1, 1);
            drawText(F_BODY, tr("Open"), ix + bw + 3, iy - ui::inkMid(F_BODY, 'O'), 0.08f, (kCream & 0x00FFFFFF) | ((u32)(255 * a) << 24), 0);
        }
    }
};
