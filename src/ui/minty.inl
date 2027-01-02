// "Minty Spire" (a PC mod of small comforts), built in: its code patches the PC game's own classes, which can't be converted, so
// what it does is written again here and is there only while the converted mod's folder is on the card and switched on
// (modui::minty). Its options' names come with the folder. Included inside Screen. What it changes in the middle of the game's own
// drawing is at that place, behind modui::minty(...).
static u32 mixCol(u32 a, u32 b, float t) {
    auto m = [&](int s) { const float x = (a >> s) & 255, y = (b >> s) & 255; return (u32)(x + (y - x) * t) << s; };
    return m(0) | m(8) | m(16) | m(24);
}
static constexpr u32 kSalmon = C(250, 128, 114);
float mtT = 0, mtBomb = 0; bool mtTicked = false;
bool mintyOn() const { return modui::minty(modui::M_ALWAYS); }
// CreatureIntangibleTransparency: cos at 1.5 a second between a fifth and two thirds
float mintyFade(const Creature* cr) const { return mintyOn() && (cr->hasPower("IntangiblePlayer") || cr->hasPower("Intangible")) ? (0.33f + (std::cos(mtT * 1.5f) + 1) / 3) * 0.66f : 1; }
// The relics that pulse to remind: Pantograph before the boss, Hovering Kite until a card was discarded, Tiny Chest before its chest
void mintyTick() {
    mtT += 1.0f / 60;
    if (!mintyOn()) return;
    auto pulse = [&](const char* id, bool on) { if (OwnedRelic* r = ownedRelic(id)) { if (on && !r->pulse && r->flash <= 0) r->flash = 1; r->pulse = on; } };
    const bool fight = c && battleStarted && !roomless && !living().empty() && !c->player.isDead;
    pulse("Pantograph", firstRoomChosen && !atBoss && mapCurY == mapLastRow());
    pulse("Tiny Chest", [&] { OwnedRelic* r = ownedRelic("Tiny Chest"); return r && r->counter == 3; }());
    if (ownedRelicDef("HoveringKite")) {
        bool on = fight; for (size_t i = 0; on && i < c->relics.size(); i++) if (!std::strcmp(c->relics[i]->id, "HoveringKite")) on = c->relicState[i] == 0;
        pulse("HoveringKite", on);
    }
    if (fight && (mtBomb -= 1.0f / 60) <= 0) {                   // FlashingBomb: about to go off, once a second
        mtBomb = 1; for (auto& p : c->player.powers) if (p->amount == 1 && p->id.rfind("TheBomb", 0) == 0) animOf(&c->player).iconFlash.push_back({p->id, 0});
    }
}
// RenderIncomingDamage: two or more attacking, the sum over the player with its intent's icon
void mintyIncoming() {
    if (!modui::minty(modui::M_INCOMING) || !battleStarted || c->player.isDead || c->hasRelic("Runic Dome")) return;
    int n = 0, sum = 0; float a = 1;
    for (auto& m : c->monsters) if (!gone(m.get()) && m->intent != Intent::None) if (const int h = plannedHit(m.get()); h > 0) { n++; sum += h; a = std::min(a, animOf(m.get()).intentA); }
    if (n < 2 || a <= 0) return;
    const Anim& p = animOf(&c->player); const float y = std::max(52.0f, creatureFloor(&c->player) - p.top - (c->orbs.empty() ? 12 : 34)), x = creatureX(&c->player);
    const std::string s = std::to_string(sum); const C2D_Image ic = img(g_sheet, intentIconFor(Intent::Attack, sum));
    const float w = textWidth(F_BIG, s.c_str()), k = 0.75f, iw = ic.subtex->width * k, x0 = std::floor(x - (w + 2 + iw) / 2);
    C2D_ImageTint t; C2D_AlphaImageTint(&t, a); soft(true);
    C2D_DrawImageAt(ic, x0, y - ic.subtex->height * k / 2, 0.72f, &t, k, k);
    ringMid(F_BIG, s.c_str(), x0 + iw + 2, y, 0.7205f, (kSalmon & 0xFFFFFF) | ((u32)(255 * a) << 24), 0, kRingDark); soft(false);
}
// ThiefStoleGoldDisplay: what it has on it, beside its feet
void mintyThief(const Creature* cr, float cx, float floor, float right) {
    if (!mintyOn() || (cr->id != "Looter" && cr->id != "Mugger")) return;
    const std::string s = std::to_string(static_cast<const Thief*>(static_cast<const Monster*>(cr))->stolenGold);
    const float x = std::floor(cx + right * 0.7f), y = floor - 6;
    ringMid(F_SMALL, s.c_str(), x, y, 0.695f, kGold, 0, kRingDark);
    const C2D_Image g = img(g_sheet, spr::ui_gold19); C2D_DrawImageAt(g, x + textWidth(F_SMALL, s.c_str()) + 1, y - g.subtex->height * 0.35f, 0.695f, nullptr, 0.7f, 0.7f);
}
// WokeByrds: with Philosopher's Stone, a flying Byrd's eye burns
void mintyByrd(const Creature* cr, const Anim& a, float cx, float floor, float ks) {
    if (!mintyOn() || cr->id != "Byrd" || !cr->hasPower("Flight") || gone(cr) || !ownedRelicDef("Philosopher's Stone")) return;
    const int b = a.asset ? a.asset->data.findBone("eye") : -1; if (b < 0 || b >= (int)a.sk->bones.size()) return;
    const float x = cx + a.sk->bones[b].worldX * ks, y = floor - a.sk->bones[b].worldY * ks;
    C2D_Image d = img(g_sheet, spr::vfx_blurDot2); additive(true);
    for (int i = 0; i < 2; i++) { C2D_ImageTint t; C2D_PlainImageTint(&t, i ? C(255, 200, 80, 200) : C(255, 60, 30, 190), 1); const float w = frand(0.8f, 1.1f);
        C2D_DrawImageAtRotated(d, x, y, 0.64f, 0, &t, (i ? 5 : 16) * w / d.subtex->width, (i ? 4 : 6) * w / d.subtex->height); }
    additive(false);
}
// StoneCalendarReminder: its picture behind the turn's words, plainer every turn
void mintyCalendar(float a) {
    if (!mintyOn() || !c) return;
    for (size_t i = 0; i < run.relics.size(); i++) if (!std::strcmp(run.relics[i].def->id, "StoneCalendar")) {
        const int n = relicCount((int)i); if (n < 0 || n >= 7) return;
        C2D_Image im = relicImgL(run.relics[i].def); C2D_ImageTint t; C2D_AlphaImageTint(&t, a * std::max(1, n) / 7.0f);
        C2D_DrawImageAtRotated(im, 306, 120, 0.8805f, 0, &t, 1, 1); return;
    }
}
// FrozenEyePreview: the next turn's cards by the draw pile, the next one in front; the draw pile itself opens as ever
void mintyEye() {
    if (!mintyOn() || !c || !ownedRelicDef("Frozen Eye") || enemyPhase || viewPile || focus >= 0 && inspecting) return;
    const int n = std::min((int)c->drawPile.size(), c->player.gameHandSize);
    for (int i = n - 1; i >= 0; i--) {                           // from the last of them: each nearer one over it
        const C2D_Image im = cardImage(c->drawPile[c->drawPile.size() - 1 - i], false); const float w = 27, k = w / 72;
        C2D_DrawImageAt(im, 3 - 28 * 0.24f * k, kDrawCY - 62 - (n - 1 - i) * 0.0f - i * 15 - 26 * 0.24f * k, 0.43f + (n - i) * 0.001f, nullptr, k, k);
    }
}
// RelicAffection: an attack the full Pen Nib or the waiting Necronomicon will act on
struct MintyAff { bool nib = false, book = false; };
MintyAff mintyAffects(const Card* k) const {
    MintyAff r; if (!mintyOn() || k->type != CardType::Attack) return r;
    for (size_t i = 0; i < c->relics.size(); i++) {
        if (!std::strcmp(c->relics[i]->id, "Pen Nib")) r.nib = c->relicCounter[i] == 9;
        else if (!std::strcmp(c->relics[i]->id, "Necronomicon")) r.book = !c->relicState[i] && ((k->costForTurn > 1 && !k->freeToPlayOnce) || (k->cost == -1 && c->energy > 1));
    }
    return r;
}
C2D_SpriteSheet mtEcho = nullptr; bool mtEchoTried = false;
bool mintyEcho(const Card* k) {                                  // EchoReminder: this one will be played twice
    if (!modui::minty(modui::M_ECHO) || enemyPhase || !battleStarted) return false;
    (void)k; const Power* p = c->player.getPower("Echo Form");
    return p && p->amount > 0 && (int)c->cardsPlayedThisTurn.size() - sts::echoDoubled(p) < p->amount;
}
void mintyCard(const Card* k, float cx, float cy, float w, float a, float z) {   // over a card in the hand
    const float ca = std::cos(a), sa = std::sin(a), s = w / 300;
    auto at = [&](float x, float y, float& px, float& py) { px = cx + x * s * ca - y * s * sa; py = cy + x * s * sa + y * s * ca; };
    const MintyAff f = mintyAffects(k); float py = -182;
    for (int i = 0; i < 2; i++) if (i ? f.nib : f.book) {        // the relic on its top right corner
        const RelicDef* d = ownedRelicDef(i ? "Pen Nib" : "Necronomicon"); if (!d) continue;
        float x, y; at(130, py, x, y); py += 76;
        C2D_ImageTint o; C2D_PlainImageTint(&o, C(0, 0, 0, 150), 1); const float q = 0.5f * w / 72;
        C2D_DrawImageAtRotated(relicImg(d, true), x, y, z + 0.0015f, a, &o, q * 1.06f, q * 1.06f); C2D_DrawImageAtRotated(relicImg(d), x, y, z + 0.0018f, a, nullptr, q, q);
    }
    if (!mintyEcho(k)) return;
    if (!mtEchoTried) { mtEchoTried = true; mtEcho = C2D_SpriteSheetLoad((modui::mintyDir() + "/double_card.t3x").c_str()); if (mtEcho) C3D_TexSetFilter(C2D_SpriteSheetGetImage(mtEcho, 0).tex, GPU_LINEAR, GPU_LINEAR); }
    if (!mtEcho) return;
    const C2D_Image im = C2D_SpriteSheetGetImage(mtEcho, 0); const float q = 512 * s / im.subtex->width;
    C2D_DrawImageAtRotated(im, cx, cy, z + 0.002f, a, nullptr, q, q);
    C2D_ImageTint t; C2D_AlphaImageTint(&t, std::min(1.0f, (std::cos(mtT * 200 * 3.14159265f / 180) + 1.25f) / 3));
    additive(true); C2D_DrawImageAtRotated(im, cx, cy, z + 0.0021f, a, &t, q, q); additive(false);
}
// MapBossNameDisplay: who waits at the top, breathing, under the bar
void mintyBossName(float a) {
    if (!modui::minty(modui::M_BOSSNAME) || run.bosses.empty() || actTitleT > 0) return;
    const char* n = mapBoss == kHeartIcon ? monsterName("CorruptHeart") : encounterNameOf(run.bosses[0]);
    const float p = std::min(1.0f, 0.33f + (std::cos(mtT * 5) + 1) / 3) * a;
    soft(true); ringMid(F_BOLD, n, 200, 54, 0.985f, C(178, 34, 34, (u8)(255 * p)), 1, {C(255, 240, 210), 0.45f * p}); soft(false);
}
// MiniMapDisplay: the whole act at once, left of the map
void mintyMiniMap(float a) {
    if (!modui::minty(modui::M_MINIMAP) || inEnding()) return;
    const float k = 0.0655f, x0 = 4, w = 72, y0 = 46, h = 190,   // under the relics
                 foot = y0 + h - 4; const u32 ink = C(23, 33, 43, (u8)(235 * a));
    C2D_DrawRectSolid(x0 - 1, y0 - 1, 0.95f, w + 2, h + 2, C(70, 50, 34, (u8)(200 * a))); C2D_DrawRectSolid(x0, y0, 0.9501f, w, h, C(196, 175, 142, (u8)(245 * a)));
    auto pos = [&](int x, int y, float& px, float& py) { mapNodePos(x, y, 0, 0, px, py); px = x0 + w / 2 + (px - 200) * k / kMapK; py = foot + (py - kMapY0) * k / kMapK + 100 * k; };
    for (const auto& row : actMap.rows) for (const MapNode& n : row) for (const MapEdge& e : n.edges) {
        float ax, ay, bx, by; pos(e.srcX, e.srcY, ax, ay);
        if (e.dstY > mapLastRow()) { bx = x0 + w / 2; by = y0 + 24; } else pos(e.dstX, e.dstY, bx, by);
        const bool was = std::find(mapTakenEdges.begin(), mapTakenEdges.end(), e.id) != mapTakenEdges.end(); const u32 col = was ? ink : C(23, 33, 43, (u8)(70 * a));
        C2D_DrawLine(ax, ay, col, bx, by, col, was ? 1.5f : 1, 0.9502f);
    }
    for (const auto& row : actMap.rows) for (const MapNode& n : row) if (n.hasEdges()) {
        float x, y; pos(n.x, n.y, x, y); const MapVis& v = mapVis[n.y][n.x]; int ic, ol; mapRoomArt(n.room, ic, ol); if (ic < 0) continue;
        const bool cur = firstRoomChosen && n.x == mapCurX && n.y == mapCurY;
        C2D_ImageTint t; C2D_PlainImageTint(&t, cur ? C(178, 34, 34, (u8)(255 * a)) : v.taken || v.avail ? C(10, 16, 22, (u8)(255 * a)) : C(78, 74, 68, (u8)(255 * a)), 1);
        const C2D_Image im = img(g_map, ic); const float q = (cur ? 15.0f : 11.5f) / std::max(im.subtex->width, im.subtex->height); C2D_DrawImageAtRotated(im, x, y, 0.9504f, 0, &t, q, q);
    }
    const C2D_Image b = img(g_map, bossArt()); const float q = 34.0f / std::max(b.subtex->width, b.subtex->height); C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
    C2D_DrawImageAtRotated(b, x0 + w / 2, y0 + 17, 0.9505f, 0, &t, q, q);
}
// TinyChestPatches: its picture behind the next "?" rooms when one of them is a chest; WingedBootsCursor: the boots at a room only they reach
void mintyNode(const MapNode& n, float x, float y, float a) {
    if (!mintyOn()) return;
    const MapVis& v = mapVis[n.y][n.x];
    C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
    if (n.room == RoomType::Event && v.avail && !v.taken) if (OwnedRelic* r = ownedRelic("Tiny Chest")) if (r->counter == 3) C2D_DrawImageAtRotated(relicImg(r->def), x, y, 0.9458f, 0, &t, 0.9f, 0.9f);
    if (n.x == mapHoverX && n.y == mapHoverY && mapWinged(n.x, n.y) && !mapConnected(n.x, n.y)) if (const RelicDef* d = ownedRelicDef("WingedGreaves")) C2D_DrawImageAtRotated(relicImg(d), x + 15, y - 11, 0.9469f, 0, &t, 0.6f, 0.6f);
}
// PurgeCostDisplay: under the deck's cards, what the next removal costs
void mintyPurge(float a) {
    if (!modui::minty(modui::M_PURGE) || !run.active) return;
    sts::ShopOwned own; own.ascension = run.asc;
    for (auto& r : run.relics) { const char* id = r.def->id; if (!std::strcmp(id, "The Courier")) own.courier = true; if (!std::strcmp(id, "Membership Card")) own.membership = true; if (!std::strcmp(id, "Smiling Mask")) own.smilingMask = true; }
    const int cost = sts::shopPurgeCost(run.purgeCost, own), gold = c ? c->player.gold : run.gold;
    const std::string s = modui::mintyText("PurgeCostDeckView", "Card removal: ") + std::to_string(cost);
    const C2D_Image g = img(g_sheet, spr::ui_gold19); const float y = 231; C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
    ui::Fit fit(F_BODY, s.c_str(), 108, 0.6f);
    ringMid(F_BODY, s.c_str(), 6, y, 0.98f, withAlpha(cost > gold ? kSalmon : kGold, a), 0, kRingLabel);
    C2D_DrawImageAt(g, 6 + std::min(108.0f, textWidth(F_BODY, s.c_str())) + 2, std::floor(y - g.subtex->height / 2.0f), 0.98f, &t, 1, 1);
}
// IronchadName
const char* mintyName(PlayerClass k, const char* s, bool title) const {
    return k == PlayerClass::Ironclad && lang::english() && modui::minty(modui::M_IRONCHAD) ? (title ? "the Ironchad" : "The Ironchad") : s;
}
