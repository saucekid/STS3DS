// The hidden dev menu (port only, in every build): L and R held, then START, on the main menu or in a run. A list on the
// touch screen: up / down picks a row, left / right its value (L / R by ten), A does it, B or the same buttons close it.
// Anything that changes a run makes it a seeded one (run.seedSet), so it earns no unlocks, achievements or records.
struct DevMenu {
    enum Row { R_UNLOCK, R_TIMING, R_CLASS, R_ASC, R_START, R_ACT, R_ROOM, R_FIGHT, R_EVENT, R_WIN, R_ENERGY, R_DRAW, R_HEAL, R_GOLD, R_RELIC, R_POTION, R_CARD, R_HAND };
    struct Fight { const char* key; RoomType room; };
    static constexpr int kRowH = 14, kTop = 24, kValX = 224;
    bool on = false, timing = false;                       // timing: the frame's cost and the free memory, at the touch screen's top
    int sel = 0, val[18] = {}, rep = 0, press = -1; std::vector<Row> rows;
    std::vector<int> relics, cards, pots, events;          // by name
    std::string note; float noteT = 0;

    static const std::vector<Fight>& fights() {
        const RoomType M = RoomType::Monster, E = RoomType::Elite, B = RoomType::Boss;
        static const std::vector<Fight> v = {
            {"Cultist", M}, {"Jaw Worm", M}, {"2 Louse", M}, {"Small Slimes", M}, {"Blue Slaver", M}, {"Gremlin Gang", M}, {"Looter", M}, {"Large Slime", M},
            {"Lots of Slimes", M}, {"Exordium Thugs", M}, {"Exordium Wildlife", M}, {"Red Slaver", M}, {"3 Louse", M}, {"2 Fungi Beasts", M}, {"The Mushroom Lair", M},
            {"Gremlin Nob", E}, {"Lagavulin", E}, {"3 Sentries", E}, {"The Guardian", B}, {"Hexaghost", B}, {"Slime Boss", B},
            {"Spheric Guardian", M}, {"Chosen", M}, {"Shell Parasite", M}, {"3 Byrds", M}, {"2 Thieves", M}, {"Chosen and Byrds", M}, {"Sentry and Sphere", M},
            {"Snake Plant", M}, {"Snecko", M}, {"Centurion and Healer", M}, {"Cultist and Chosen", M}, {"3 Cultists", M}, {"Shelled Parasite and Fungi", M}, {"Masked Bandits", M},
            {"Gremlin Leader", E}, {"Slavers", E}, {"Book of Stabbing", E}, {"Automaton", B}, {"Collector", B}, {"Champ", B},
            {"3 Darklings", M}, {"Orb Walker", M}, {"3 Shapes", M}, {"Spire Growth", M}, {"Transient", M}, {"4 Shapes", M}, {"Maw", M}, {"Sphere and 2 Shapes", M},
            {"Jaw Worm Horde", M}, {"Writhing Mass", M}, {"2 Orb Walkers", M}, {"Giant Head", E}, {"Nemesis", E}, {"Reptomancer", E},
            {"Awakened One", B}, {"Time Eater", B}, {"Donu and Deca", B}, {"Shield and Spear", E}, {"The Heart", B}};
        return v;
    }
    static const char* cardLabel(int i) { for (auto& e : spr::kCardDescs) if (!std::strcmp(e.id, kCardDefs[i].id)) return e.name; return nullptr; }
    static const char* relicLabel(int i) { const spr::RelicText* t = Screen::relicText(&kRelicDefs[i]); return t ? t->name : nullptr; }
    static const char* potLabel(int i) { const spr::PotionText* t = potionText(&kPotions[i]); return t ? t->name : nullptr; }
    static const char* rowName(Row r) {
        static const char* const k[] = {"Unlock everything", "Frame timing", "Character", "Ascension", "Start a run", "Go to act", "Go to a room", "Fight", "Event", "Win this fight", "Energy", "Draw cards",
                                        "Heal", "Gold", "Get a relic", "Get a potion", "Card to deck", "Card to hand"};
        return k[r];
    }
    static const char* roomName(int i) { static const char* const k[] = {"Enemy", "Elite", "Rest", "Merchant", "Treasure", "Boss", "Boss chest"}; return k[i]; }
    int count(Row r) const {
        switch (r) {
        case R_UNLOCK: case R_TIMING: return 2; case R_CLASS: return 4; case R_ASC: return 21; case R_ACT: return 4; case R_ROOM: return 7; case R_FIGHT: return (int)fights().size();
        case R_EVENT: return (int)events.size(); case R_RELIC: return (int)relics.size(); case R_POTION: return (int)pots.size(); case R_CARD: case R_HAND: return (int)cards.size();
        default: return 1; }
    }
    std::string value(Row r) const {
        const int v = val[r];
        switch (r) {
        case R_UNLOCK: return g_opt.unlockAll ? "On" : "Off";
        case R_TIMING: return timing ? "On" : "Off";
        case R_CLASS: { static const char* const k[] = {"The Ironclad", "The Silent", "The Defect", "The Watcher"}; return k[v]; }
        case R_ASC: return v ? std::to_string(v) : "Off";
        case R_ACT: return std::to_string(v + 1);
        case R_ROOM: return roomName(v);
        case R_FIGHT: return fights()[v].key;
        case R_EVENT: return events.empty() ? "" : spr::kEventTexts[events[v]].name;
        case R_ENERGY: return "+3"; case R_DRAW: return "3"; case R_HEAL: return "Full"; case R_GOLD: return "+500";
        case R_RELIC: return relics.empty() ? "" : relicLabel(relics[v]);
        case R_POTION: return pots.empty() ? "" : potLabel(pots[v]);
        case R_CARD: case R_HAND: return cards.empty() ? "" : cardLabel(cards[v]);
        default: return ""; }
    }
    template <class Name> static void byName(std::vector<int>& v, int n, Name name) {
        if (!v.empty()) return;
        for (int i = 0; i < n; i++) if (name(i)) v.push_back(i);
        std::sort(v.begin(), v.end(), [&](int a, int b) { return std::strcmp(name(a), name(b)) < 0; });
    }
    void say(const char* t) { note = t; noteT = 3; }
    void toggle(Screen& s, HomeUi* home) {
        if (on) { on = false; sfx::play("UI_CLICK_1"); return; }
        if (home ? home->state != HomeUi::MENU || !home->activated || home->kbOn || s.st.on : !s.canOpenSettings() || s.settingsUp() || s.unlockUp() || s.finaleUp()) return;
        byName(relics, kRelicDefCount, relicLabel); byName(cards, kCardDefCount, cardLabel); byName(pots, kPotionCount, potLabel);
        byName(events, (int)(sizeof spr::kEventTexts / sizeof spr::kEventTexts[0]), [](int i) -> const char* {
            const auto& e = spr::kEventTexts[i]; return !std::strcmp(e.key, "Neow") || !std::strcmp(e.key, "Spire Heart") ? nullptr : e.name; });
        if (home) rows = {R_CLASS, R_ASC, R_START, R_UNLOCK, R_TIMING};
        else rows = {R_ACT, R_ROOM, R_FIGHT, R_EVENT, R_WIN, R_ENERGY, R_DRAW, R_HEAL, R_GOLD, R_RELIC, R_POTION, R_CARD, R_HAND, R_TIMING};
        on = true; rep = -1; sel = std::min(sel, (int)rows.size() - 1); press = -1; noteT = 0; sfx::play("UI_CLICK_1");
        if (!home) { s.inspecting = false; s.cancelDrag(); }
    }
    // every character, card and relic without earning them (Settings.treatEverythingAsUnlocked); the progress is kept. On the
    // main menu only: the unlocks can't change under a run
    static void flipUnlocks() { g_opt.unlockAll = !g_opt.unlockAll; g_prefs.put("Unlock Everything", g_opt.unlockAll ? 1 : 0); unlocks::apply(); }
    void step(int d) { const Row r = rows[sel]; const int n = count(r); if (n < 2) return; if (r == R_TIMING) timing = !timing; else if (r == R_UNLOCK) flipUnlocks(); else val[r] = ((val[r] + d) % n + n) % n; sfx::play("UI_HOVER"); }
    static void cheat(Screen& s) { s.run.seedSet = true; g_seededRun = !s.run.standard(); }
    static void hpBack(Screen& s) { s.run.hp = s.c->player.currentHealth; s.run.maxHp = s.c->player.maxHealth; s.run.gold = s.c->player.gold; }
    // the next row's first room (or this act's boss) made the wanted kind and entered through the usual fade
    bool jump(Screen& s, RoomType want) {
        int x = -1, y = -1;
        if (want == RoomType::Boss) { x = Screen::kBossX; y = Screen::kBossY; }
        else {
            const int last = s.mapLastRow(), from = s.atBoss || !s.firstRoomChosen ? (s.atBoss ? last : 0) : std::min(last, s.mapCurY + 1);
            for (int pass = 0; pass < 2 && y < 0; pass++)
                for (int r = pass ? 0 : from; r <= last && y < 0; r++) for (auto& n : s.actMap.rows[r]) if (n.hasEdges()) { x = n.x; y = n.y; break; }
            if (y < 0) return false;
            s.actMap.rows[y][x].room = want;
        }
        hpBack(s); s.viewPile = 0; s.atBoss = s.inBossChest = false; s.firstRoomChosen = true;
        music::fadeOutTempBGM();
        s.wipe = Screen::Wipe{true, 0.1f, 1, 0, 0}; s.pickX = x; s.pickY = y; s.pickWait = 0; s.nextRoom = 0; s.procShow = false; s.roomFade();
        return true;
    }
    void act(Screen& s, HomeUi* home) {
        const Row r = rows[sel]; const int v = val[r];
        if (r == R_TIMING || r == R_UNLOCK) { step(1); return; }
        sfx::play("UI_CLICK_1");
        if (home) {
            if (r != R_START) { step(1); return; }
            if (Screen::saveExists()) { say("This save has a run in progress. Finish or abandon it first."); return; }
            if (g_profiles.def < 0) { say("Make a save slot first."); return; }
            s.nextClass = (PlayerClass)val[R_CLASS]; s.nextAsc = val[R_ASC]; s.nextSeed = ((u64)std::rand() << 31) ^ svcGetSystemTick(); s.nextSeedSet = true;
            home->resume = false; home->state = HomeUi::FADING; music::fadeOutBGM(); sfx::loopFadeOut(); on = false;
            return;
        }
        if (s.fadeDir || !s.c) { say("Wait for the room."); return; }
        const bool turn = s.fighting() && s.ready() && !s.enemyPhase && !s.c->turnHasEnded;
        if (r >= R_WIN && r <= R_DRAW && !turn) { say("Only on your turn in a fight."); return; }
        if (r == R_HAND && !turn) { say("Only on your turn in a fight."); return; }
        cheat(s);
        switch (r) {
        case R_ACT:
            hpBack(s); s.viewPile = 0; s.roomUi.reset(); s.inBossChest = true; s.run.act = v; s.enterNextAct();
            s.fadeA = 1; s.fadeDir = -1; s.fadeTimer = Screen::fadeTime(); on = false; break;
        case R_ROOM: {
            static const RoomType k[] = {RoomType::Monster, RoomType::Elite, RoomType::Rest, RoomType::Shop, RoomType::Treasure, RoomType::Boss};
            if (v == 6) { hpBack(s); s.viewPile = 0; s.atBoss = true; s.mapCurY = s.mapLastRow(); s.firstRoomChosen = true; music::fadeOutTempBGM(); s.procShow = false; s.nextRoom = 1; s.roomFade(); }
            else if (!jump(s, k[v])) { say("No room to go to here."); break; }
            on = false; break; }
        case R_FIGHT: s.forceFight = fights()[v].key; if (jump(s, fights()[v].room)) on = false; else s.forceFight = nullptr; break;
        case R_EVENT: s.forceEvent = spr::kEventTexts[events[v]].key; if (jump(s, RoomType::Event)) on = false; else s.forceEvent.clear(); break;
        case R_WIN:
            for (auto& m : s.c->monsters) if (!m->isDeadOrEscaped()) { m->currentHealth = 1; m->currentBlock = 0; s.c->addToBottom(loseHpAction(m.get(), &s.c->player, 1)); }
            s.idle = false; on = false; break;
        case R_ENERGY: s.c->energy += 3; say("+3 energy"); break;
        case R_DRAW: s.c->addToBottom(drawCardAction(*s.c, 3)); s.idle = false; say("Drawing 3"); break;
        case R_HEAL: s.c->player.currentHealth = s.c->player.maxHealth; s.run.hp = s.c->player.currentHealth; s.healSfx(); say("Healed"); break;
        case R_GOLD: s.c->player.gold += 500; s.run.gold = s.c->player.gold; sfx::play("GOLD_GAIN"); say("+500 gold"); break;
        case R_RELIC: s.obtainRelic(&kRelicDefs[relics[v]]); say("Relic added"); break;
        case R_POTION: {
            int i = 0; while (i < s.potSlots() && s.potions[i]) i++;
            if (i >= s.potSlots()) { say("No free potion slot."); break; }
            s.potions[i] = &kPotions[pots[v]]; s.potFlash[i] = 1; s.syncBelt(); Screen::playPotionSound(); s.potionGot(s.potions[i]); say("Potion added"); break; }
        case R_CARD: s.obtainCardShown(&kCardDefs[cards[v]]); say("Card added to the deck"); break;
        case R_HAND: s.c->addToBottom(makeTempCardInHandAction(&kCardDefs[cards[v]], 1)); s.idle = false; say("Card added to the hand"); break;
        default: break; }
    }
    int rowAt(int py) const { const int i = (py - kTop) / kRowH; return py >= kTop && i < (int)rows.size() ? i : -1; }
    void input(Screen& s, HomeUi* home, u32 down, u32 up, u32 held) {
        touchPosition t; hidTouchRead(&t);
        if (down & KEY_TOUCH) { press = rowAt(t.py); if (press >= 0) { sel = press; if (t.px >= 128) { step(t.px < kValX ? -1 : 1); press = -1; } } rep = 0; return; }
        if ((up & KEY_TOUCH) && press >= 0) { press = -1; act(s, home); return; }
        if (down & KEY_B) { toggle(s, home); return; }
        if (down & KEY_A) { act(s, home); return; }
        const int n = (int)rows.size();
        if (down & (KEY_DUP | KEY_DDOWN)) { sel = (sel + ((down & KEY_DDOWN) ? 1 : n - 1)) % n; sfx::play("UI_HOVER"); }
        const int d = (held & KEY_DRIGHT) ? 1 : (held & KEY_DLEFT) ? -1 : (held & KEY_R) ? 10 : (held & KEY_L) ? -10 : 0;
        if (down & (KEY_DLEFT | KEY_DRIGHT | KEY_L | KEY_R)) { rep = 0; step((down & KEY_DRIGHT) ? 1 : (down & KEY_DLEFT) ? -1 : (down & KEY_R) ? 10 : -10); }
        else if (!d) rep = -1;                                             // L and R still held from opening it: not a step
        else if (rep >= 0 && ++rep > 24 && rep % 4 == 0) step(d);                 // held: it runs on
    }
    void draw(Screen& s, HomeUi* home) {
        const float z = 0.99905f;
        additive(false);
        C2D_DrawRectSolid(0, 0, z, 320, 240, C(10, 14, 20, 238));
        C2D_DrawRectSolid(0, 20, z + 0.00005f, 320, 1, C(239, 200, 81, 120));
        HomeUi::shadowedMid(F_REG, "Dev Menu", 10, 10, z + 0.0002f, kGold);
        if (noteT > 0) { noteT -= 1.0f / 60; HomeUi::shadowedMid(F_SMALL, note.c_str(), 310, 11, z + 0.0002f, kGreen, 2); }
        for (int i = 0; i < (int)rows.size(); i++) {
            const Row r = rows[i]; const float cy = kTop + i * kRowH + kRowH / 2.0f; const bool hot = i == sel;
            if (hot) C2D_DrawRectSolid(4, kTop + i * kRowH, z + 0.0001f, 312, kRowH, C(255, 255, 255, 30));
            HomeUi::shadowedMid(F_BODY, rowName(r), 10, cy, z + 0.0002f, hot ? kGold : kCream);
            const std::string v = value(r);
            if (v.empty()) continue;
            if (count(r) > 1) { HomeUi::shadowedMid(F_BODY, "<", 134, cy, z + 0.0002f, hot ? kGold : C(130, 140, 146), 1); HomeUi::shadowedMid(F_BODY, ">", 312, cy, z + 0.0002f, hot ? kGold : C(130, 140, 146), 1); }
            HomeUi::shadowedMid(textWidth(F_BODY, v.c_str()) > 162 ? F_SMALL : F_BODY, v.c_str(), kValX, cy, z + 0.0002f, hot ? kCream : C(170, 176, 182), 1);
        }
        HomeUi::shadowedMid(F_SMALL, home ? "A does it, left and right change it, B closes." : "Changing a run turns its unlocks and scores off.", 160, 230, z + 0.0002f, C(150, 158, 166), 1);
    }
};
inline DevMenu devMenu;
