// The run's end after the last ported act (port-only: Act 3 is not ported, so the run stops after The City's boss chest). The original's Proceed in
// TreasureRoomBoss leads to the DungeonTransitionScreen ("Act 2" / "The City"); here the act just won stands in its
// style on the top screen ("Act 1" / "Exordium", from DungeonTransitionScreen's text), and the touch screen counts
// the run up as DeathScreen does (its labels: Floors Climbed, Bosses Defeated, Enemies Slain, Elites Killed, Unspent
// Gold, Play Time), one line after another, with Main Menu (DeathScreen's button) as the ProceedButton.
struct ActEndUi : RoomUi {
    Screen& s;
    explicit ActEndUi(Screen& sc) : s(sc) {}
    float t = 0;
    void enter() override {
        s.beginRoomless(RoomType::None);
        music::fadeOutTempBGM(); music::fadeOutBGM();
        s.openProceedOnly(); s.procLabel = spr::kDeathText[34];          // "Main Menu"
        s.procShow = false;
    }
    void tick() override {
        t += 1.0f / 60;
        if (t > 3.2f && !s.procShow) { s.procShow = true; s.procX = Screen::kProcHide; }
    }
    bool input(u32 down, u32, u32) override { (void)down; return !s.procShow; }   // nothing to touch until Main Menu
    bool covers() const override { return true; }
    void drawTop() override {
        float bg = std::min(1.0f, t / 1.0f);
        C2D_DrawRectSolid(-8, 0, 0.885f, 416, 240, C(0, 0, 0, (u8)(200 * bg)));
        // DungeonTransitionScreen: the act's number, then its name larger, each fading in and drifting up a little
        auto line = [&](ui::Font f, const char* txt, float y, float start, u32 col) {
            float a = std::max(0.0f, std::min(1.0f, (t - start) / 0.8f)), rise = (1 - ease::pow3Out(a)) * 10;
            drawTextInkCentred(f, txt, 200, y + rise, 0.89f, (col & 0x00FFFFFF) | ((u32)(255 * a) << 24));
        };
        const int k = 2 * std::min(s.run.act, 4);                       // the act just won: "Act 2" / "The City"
        line(F_BIG, spr::kDungeonText[k], 92, 0.3f, kCream);
        line(F_BANNER, spr::kDungeonText[k + 1], 122, 0.7f, kGold);
        // the port's word: the run ends here
        line(F_BODY, tr("Complete"), 156, 1.5f, C(190, 190, 190));
    }
    void drawBottom() override {
        C2D_DrawRectangle(0, 0, 0.01f, 320, 240, C(20, 16, 22), C(20, 16, 22), C(8, 6, 8), C(8, 6, 8));
        char play[32]; { long d = (long)s.run.playtime; std::snprintf(play, sizeof play, "%ld:%02ld:%02ld", d / 3600, d / 60 % 60, d % 60); }
        const std::pair<const char*, std::string> rows[] = {
            {spr::kDeathText[2], std::to_string(s.floorNum())}, {spr::kDeathText[3], std::to_string(s.run.tally.bossCount)},
            {spr::kDeathText[43], std::to_string(s.run.tally.monstersSlain)}, {spr::kDeathText[44], std::to_string(s.run.tally.elites1Slain)},
            {spr::kDeathText[45], std::to_string(s.c ? s.c->player.gold : s.run.gold)}, {spr::kDeathText[4], play}};
        for (int i = 0; i < 6; i++) {                                    // DeathScreen's stats, a line every 0.25 s
            float a = std::max(0.0f, std::min(1.0f, (t - 1.2f - i * 0.25f) / 0.3f));
            if (a <= 0) continue;
            float y = 26 + i * 22, dx = (1 - ease::pow3Out(a)) * 12;
            drawText(F_BODY, rows[i].first, 48 - dx, y, 0.05f, (kCream & 0x00FFFFFF) | ((u32)(255 * a) << 24), 0);
            drawText(F_BOLD, rows[i].second.c_str(), 272 + dx, y - 1, 0.05f, (kGold & 0x00FFFFFF) | ((u32)(255 * a) << 24), 2);
            C2D_DrawRectSolid(48, y + 16, 0.04f, 224, 1, C(255, 255, 255, (u8)(30 * a)));
        }
    }
};
