// The merchant (ShopRoom + Merchant + ShopScreen, included by src/ui/proto.cpp after Screen).
//
// The room, as the original: on entry the SHOP theme and "Skip Merchant" on the ProceedButton; the merchant
// (AnimatedNpc, images/npcs/merchant, "idle") on his rug (merchantObjects at DRAW_X / DRAW_Y), an additive copy of
// the rug while he is hovered, the select key's icon by him. His SpeechBubble 1.5 s in ("~Welcome!~" and a
// VO_MERCHANT_3 line), then an idle line every 40-60 s. A tap on him (or the select key) opens the ShopScreen, and
// the ProceedButton reads "Proceed" from then on.
// The stock comes from src/core/shop.cpp (Merchant's constructor and ShopScreen.init, draw for draw).
//
// The ShopScreen's rug on the touch screen, without the icon row, recomposed larger than the game's 1920 x 1080 (its
// rows and blocks kept in their order and places): SHOP_OPEN; the rug slides down (rugY: lerp at 5/s); the five
// coloured cards along the top, the two colorless cards bottom left, the relics over the potions in the middle, the
// removal service bottom right (sold out once used); prices under each in the bold face, outlined (white, SALMON when
// short, SKY on the sale card); the sale tag pulsing on its card; the focused card at drawScale 1 (else 0.75), the
// focused relic at 1.25; the merchant's hand gliding to the focused item (moveHand, after 1 s, at 6/s, floating).
// Tap an item (or walk the D-pad) to choose it; Buy (the touchscreen ConfirmButton: GridSelectConfirmButton's ribbon,
// bottom right, dimmed when it can't be bought) or A buys it; Leave (CancelButton's ribbon) or B rolls the rug back up
// (SHOP_CLOSE).
// The top screen while it is open (the port's): the room dimmed (showBlackScreen); the merchant in the bottom-left
// corner on his rug under his lamp, his ShopSpeechBubble over him, upside down so its tail hangs toward him
// (welcome after 1.5 s, an idle line every 40-60 s, a buy line with VO_MERCHANT_K, a can't-buy line with
// VO_MERCHANT_2); the focused item held up in its rarity's light, swinging in from his side when the focus moves, its
// price under it and its tooltips in a column on its left (a card's keywords, as its face shows the rest; a relic's,
// potion's or the service's name and effect).
// A bought card flies from the rug to the deck; a removal opens the grid select ("Select a card to remove from your
// deck.") and PurgeCardEffect burns the card on the top screen (CARD_BURN).
// The Courier: whatever is bought is replaced at once (core/shop.h's restock functions); an egg shows the cards of its
// type upgraded, from the start or as it is bought (onPreviewObtainCard).
struct ShopRoomUi : RoomUi {
    Screen& s;
    explicit ShopRoomUi(Screen& sc) : s(sc) {}

    // ---- the stock
    enum Kind { KCard, KColorless, KRelic, KPotion, KPurge };
    struct Item { Kind kind; int idx; };                 // idx into its list
    ShopStock stock;
    std::vector<Card*> colored, colorless;               // the cards as Card (the roomless combat owns them)
    std::vector<bool> relicSold, potionSold;
    bool purgeAvailable = true;
    ShopOwned own; int purgeNow = 75;                    // actualPurgeCost

    // ---- the room
    bool shopOpen = false, opened = false;
    float t = 0, roomSpeech = 1.5f; bool merchantWelcomed = false;
    const gfx::SpineAsset* npc = nullptr;
    std::shared_ptr<spine::Skeleton> sk; std::shared_ptr<spine::AnimationStateData> sd; std::shared_ptr<spine::AnimationState> st;
    bool merchPress = false; float merchGlow = 0;
    // ---- the shop screen
    float rugY = 1080, handX = 160, handY = -20, handTX = 160, handTY = -20, handTimer = 1, shopSpeech = 1.5f, closeT = -1;   // hand: touch px
    bool shopWelcomed = false;
    int focus = 0, pressI = -1; float pressT = 0;
    std::vector<float> scaleOf;                         // per chip: the rug's drawScale lerp
    // a bought card flying to the deck (touch screen), the purge burn (top screen)
    struct Fly { Card* c; float x0, y0, t; };
    std::vector<Fly> flies;
    Card* burn = nullptr; float burnT = -1;
    struct Spark { float x, y, vx, vy, life, dur, size; u32 col; };
    std::vector<Spark> sparks, burnSparks;   // the touch screen's (purchases), the top screen's (the burn)
    // the top screen's stage: the focused item presented (presentT 0 -> 1 when the focus moves to another item)
    int shownKind = -1, shownIdx = -1; float presentT = 1;
    // the Buy ribbon (the touchscreen ConfirmButton: GridSelectConfirmButton's art, bottom right)
    float buyX = 400 * Screen::kRetK, buyGlow = 0; bool buyPress = false;

    // ---- the speech bubbles (SpeechBubble / ShopSpeechBubble + SpeechTextEffect), top screen
    // A word: fx 1 shaking (@w@), 2 wavy (~w~), 3 the energy icon ([R] / [E] / [W]); f: the face (^w: bold)
    struct Word { std::string s; u32 col; int fx; float x, y, a, bump; ui::Font f = F_SMALL; };
    struct Bubble { float x, y, k, dur, total, scaleT = 0.3f, a = 0, wavy = 0, shadow = 0; bool facingRight; std::vector<Word> words; float wordT = 0; size_t shown = 0; bool flipY = false; };   // flipY: the tail hangs down
    std::vector<Bubble> bubbles;

    static float rnd(float a, float b) { return a + (b - a) * (std::rand() / (float)RAND_MAX); }
    static int rndi(int n) { return std::rand() % (n + 1); }
    static float backOut(float a) { const float c1 = 1.70158f, c3 = c1 + 1; float b = a - 1; return 1 + c3 * b * b * b + c1 * b * b; }
    static float gx(float x) { return x * kGame; }
    static float gy(float y) { return 240 - y * kGame; }
    static constexpr float kFloorG = (240 - 180) / kGame;                      // AbstractDungeon.floorY
    static constexpr float kDrawX = 960 + 34, kDrawY = kFloorG - 109;          // Merchant.DRAW_X / DRAW_Y
    static constexpr float kNpcX = kDrawX + 256, kNpcY = kFloorG + 30;         // the AnimatedNpc's feet
    static constexpr float kHbX = kDrawX + 250, kHbY = kDrawY + 130;           // Merchant.hb centre (360 x 300)

    void enter() override {
        s.beginRoomless(RoomType::Shop);
        music::playTempBGM("SHOP");                                             // ShopRoom.onPlayerEntry
        s.openProceedOnly(); s.procLabel = spr::kShopRoomText;                  // "Skip Merchant"
        own.ascension = s.run.asc;
        for (auto& r : s.run.relics) {
            if (!std::strcmp(r.def->id, "The Courier")) own.courier = true;
            if (!std::strcmp(r.def->id, "Membership Card")) own.membership = true;
            if (!std::strcmp(r.def->id, "Smiling Mask")) own.smilingMask = true;
        }
        stock = generateShop(s.run.cardRng, s.run.blizz, s.run.pools, s.run.merchantRng, s.run.relicPools, s.spawnContext(true), s.potionRng, own);
        for (auto& c : stock.colored) if (c.def) seen::mark('C', c.def->id);
        for (auto& c : stock.colorless) if (c.def) seen::mark('C', c.def->id);
        for (auto& c : stock.relics) if (c.def) seen::mark('R', c.def->id);
        seen::flush();
        purgeNow = shopPurgeCost(s.run.purgeCost, own);
        if (modOn(MOD_HOARDER)) purgeAvailable = false;
        for (auto& c : stock.colored) colored.push_back(shelfCard(c.def));
        for (auto& c : stock.colorless) colorless.push_back(shelfCard(c.def));
        relicSold.assign(stock.relics.size(), false); potionSold.assign(stock.potions.size(), false);
        npc = gfx::spineAsset("merchant");
        if (npc) {
            sk = std::make_shared<spine::Skeleton>(npc->data);
            sd = std::make_shared<spine::AnimationStateData>(npc->data);
            st = std::make_shared<spine::AnimationState>(*sd);
            st->setAnimation("idle", true);
        }
    }
    int purgeCost() const { return purgeNow; }
    Card* shelfCard(const CardDef* d) { if (!d) return nullptr; Card* k = s.c->makeCard(d); s.eggPreview(k); return k; }

    // ---- the chips: every item still for sale, in the rug's order (cards, service, colorless, relics, potions)
    std::vector<Item> items() const {
        std::vector<Item> v;
        for (int i = 0; i < (int)colored.size(); i++) if (colored[i]) v.push_back({KCard, i});
        v.push_back({KPurge, 0});
        for (int i = 0; i < (int)colorless.size(); i++) if (colorless[i]) v.push_back({KColorless, i});
        for (int i = 0; i < (int)stock.relics.size(); i++) if (!relicSold[i] && stock.relics[i].def) v.push_back({KRelic, i});
        for (int i = 0; i < (int)stock.potions.size(); i++) if (!potionSold[i]) v.push_back({KPotion, i});
        return v;
    }
    int priceOf(const Item& it) const {
        switch (it.kind) {
        case KCard: return stock.colored[it.idx].price; case KColorless: return stock.colorless[it.idx].price;
        case KRelic: return stock.relics[it.idx].price; case KPotion: return stock.potions[it.idx].price;
        default: return purgeCost();
        }
    }
    bool saleOf(const Item& it) const { return it.kind == KCard && stock.colored[it.idx].sale; }
    Card* cardOf(const Item& it) const { return it.kind == KCard ? colored[it.idx] : it.kind == KColorless ? colorless[it.idx] : nullptr; }
    int gold() const { return s.c->player.gold; }

    int canBuyFocus() const {                            // the focus, if it is something for sale (not the used service)
        std::vector<Item> v = items();
        if (focus < 0 || focus >= (int)v.size() || (v[focus].kind == KPurge && !purgeAvailable)) return -1;
        return focus;
    }

    // ---- speech
    // The game's colour words, darkened enough to read on the pale bubble (the game sets them on the same art)
    static std::vector<Word> parseWords(const std::string& m) {
        std::vector<Word> out; size_t p = 0;
        while (p < m.size()) {
            size_t e = m.find(' ', p); if (e == std::string::npos) e = m.size();
            if (e > p) {
                std::string w = m.substr(p, e - p); u32 col = C(64, 64, 64); int fx = 0; ui::Font f = F_SMALL;   // DARK_GRAY
                if (w.size() > 1 && w[0] == '^') { f = F_BOLD; w = w.substr(1); col = C(40, 34, 30); }
                if (w.size() > 2 && w[0] == '#') { if (w[1] == 'r') col = C(196, 34, 56); else if (w[1] == 'g') col = C(46, 132, 24); else if (w[1] == 'b') col = C(28, 104, 170); else if (w[1] == 'y') col = C(168, 112, 6); w = w.substr(2); }
                if (w.size() > 2 && w.front() == '@' && w.back() == '@') { fx = 1; w = w.substr(1, w.size() - 2); }
                else if (w.size() > 2 && w.front() == '~' && w.back() == '~') { fx = 2; w = w.substr(1, w.size() - 2); }
                else if (w.size() > 1 && w.front() == '~') { fx = 2; w = w.substr(1); }
                else if (w.size() > 1 && w.back() == '~') { fx = 2; w.pop_back(); }
                if (w.size() >= 3 && w[0] == '[' && w[2] == ']' && (w[1] == 'R' || w[1] == 'E' || w[1] == 'W')) { fx = 3; }
                Word wd{w, col, fx, 0, 0, 0, 0}; wd.f = f; out.push_back(wd);
            }
            p = e + 1;
        }
        return out;
    }
    static float wordW(const Word& w) { return w.fx == 3 ? 12 + textWidth(w.f, w.s.c_str() + 3) : textWidth(w.f, w.s.c_str()); }
    // x, y: the speaker's anchor on the top screen; k: the bubble's scale (game px -> screen px)
    void say(float x, float y, float k, const char* msg, float dur, bool facingRight) {
        Bubble b; b.x = x; b.y = y; b.k = k; b.dur = b.total = dur; b.facingRight = facingRight;
        b.words = parseWords(msg);
        layoutWords(b);
        bubbles.clear();                                     // one at a time (speechBubble / dialogTextEffect)
        bubbles.push_back(std::move(b));
    }
    // lays the words out at the bubble's scale; returns the block's height
    float layoutWords(Bubble& b) {
        const float kBub = b.k, lh = ui::lineHeight(F_SMALL) + 1, gap = textWidth(F_SMALL, " "), wrap = 280 * kBub;
        std::vector<std::vector<int>> lines(1); std::vector<float> widths(1, 0);
        for (int i = 0; i < (int)b.words.size(); i++) {
            Word& w = b.words[i];
            if (w.s == "NL") { if (!lines.back().empty()) { lines.emplace_back(); widths.push_back(0); } continue; }
            float ww = wordW(w);
            if (widths.back() > 0 && widths.back() + gap + ww > wrap) { lines.emplace_back(); widths.push_back(0); }
            if (widths.back() > 0) widths.back() += gap;
            w.x = widths.back(); widths.back() += ww; lines.back().push_back(i);
        }
        // the text's centre: the bubble's (SPEECH_TEXT_R_X 164 / L_X -166 off the anchor, 126 up), lines centred;
        // every face sits on the small face's baseline
        float cx = b.facingRight ? -166 : 164, cy = 126;
        if (b.flipY) cy = 186;                               // mirrored about the cloud's centre (156 up): the text 30 over it
        float tx = b.x + cx * kBub, ty = b.y - cy * kBub - lines.size() * lh / 2;
        for (size_t l = 0; l < lines.size(); l++)
            for (int i : lines[l]) { Word& w = b.words[i]; w.x += tx - widths[l] / 2; w.y = ty + l * lh + ui::inkBottom(F_SMALL) - ui::inkBottom(w.f); }
        return lines.size() * lh;
    }
    // The shop's bubble on the top screen: its cloud centred at kBubX / kBubY over the merchant, upside down so
    // its tail hangs down to his hood; scaled to the words (0.36 - 0.46).
    static constexpr float kBubX = 84, kBubY = 76;
    void speak(const std::string& msg, float dur) {
        Bubble b; b.words = parseWords(msg); b.dur = b.total = dur; b.facingRight = false; b.flipY = true;
        for (float k = 0.36f; ; k += 0.02f) {
            b.k = k; b.x = kBubX - 170 * k; b.y = kBubY + 156 * k;   // the art's centre: (170, -116) off the anchor, its ink 40 up
            if (layoutWords(b) <= 150 * k || k >= 0.46f) break;
        }
        bubbles.clear(); bubbles.push_back(std::move(b));
    }
    void tickBubbles(float dt) {
        for (size_t i = 0; i < bubbles.size();) {
            Bubble& b = bubbles[i];
            b.scaleT = std::max(0.0f, b.scaleT - dt); b.wavy += dt * 4; b.dur -= dt;
            b.a += ((b.dur > 0.3f ? 1.0f : 0.0f) - b.a) * std::min(1.0f, dt * 12);
            b.shadow += (16 - b.shadow) * std::min(1.0f, dt * 4);
            if ((b.wordT -= dt) <= 0 && b.shown < b.words.size()) { b.wordT = 0.03f; b.shown++; }
            for (size_t k = 0; k < b.shown; k++) { Word& w = b.words[k]; w.bump = std::min(1.0f, w.bump + dt * 6); w.a = b.dur > 0.3f ? std::min(1.0f, w.a + dt * 6) : std::max(0.0f, w.a - dt * 4); }
            if (b.dur < 0) bubbles.erase(bubbles.begin() + i); else i++;
        }
    }
    void drawBubbles(float z) {
        for (const Bubble& b : bubbles) {
            const float kBub = b.k;
            float u = b.scaleT / 0.3f, sc = 1 + (0.5f - 1) * (u * u * (3 * u - 2));   // swingIn(1, 0.5, scaleTimer / 0.3)
            C2D_Image im = img(g_shop, spr::shop::bubble);
            const short* bx = spr::shop::kBox[spr::shop::bubble];
            // ShopSpeechBubble: the 512 canvas centred ADJUST (170, 116) off the anchor, toward the speaker's side
            float ox = b.facingRight ? -170 : 170, cx = b.x + ox * kBub, cy = b.y - 116 * kBub - std::sin(b.wavy) * 2 * kBub;
            float k = sc * kBub * 2;                                   // packed at half size
            float ccx = ((bx[0] + bx[2]) / 2.0f - 256) * sc * kBub, ccy = ((bx[1] + bx[3]) / 2.0f - 256) * sc * kBub;
            float so = b.shadow * kBub;
            float fx = b.facingRight ? -1 : 1, dx = cx + ccx * fx;   // facingRight: the art drawn flipped (its tail the other way)   // facingRight: the art drawn flipped (its tail the other way)
            soft(true);
            C2D_ImageTint sh; C2D_PlainImageTint(&sh, C(0, 0, 0, (u8)(255 * b.a / 4)), 1);
            const float fy = b.flipY ? -1 : 1;
            drawCentred(im, dx + so, cy + ccy + so, z, 0, &sh, k * fx, k * fy);
            C2D_ImageTint t2; C2D_PlainImageTint(&t2, C(204, 230, 230, (u8)(255 * b.a)), 1);
            drawCentred(im, dx, cy + ccy, z + 0.001f, 0, &t2, k * fx, k * fy);
            soft(false);
            const float wob = 0;                                        // port: the words don't ride the cloud's bob (a pixel or so), to stay sharp
            for (size_t i = 0; i < b.shown; i++) {
                const Word& wd = b.words[i];
                if (wd.a < 0.01f || wd.s == "NL") continue;
                float wa = std::min(1.0f, wd.a) * std::min(1.0f, b.a * 1.5f);
                u32 col = (wd.col & 0x00FFFFFF) | ((u32)(255 * wa) << 24);
                float by = -(1 - ease::pow3Out(wd.bump)) * 4 + (b.flipY ? wob : 0);   // BUMP_IN
                if (wd.fx == 3) {                                       // the energy orb, then any trailing punctuation
                    C2D_Image e = img(g_sheet, spr::card_energy_s); float ek = 12.0f / e.subtex->height;
                    C2D_ImageTint et; C2D_AlphaImageTint(&et, wa);
                    float lh = ui::lineHeight(F_SMALL);
                    C2D_DrawImageAt(e, wd.x, wd.y + by + lh / 2 - 6, z + 0.002f, &et, ek, ek);
                    if (wd.s.size() > 3) drawText(wd.f, wd.s.c_str() + 3, wd.x + 12, wd.y + by, z + 0.002f, col, 0, false);
                    continue;
                }
                if (!wd.fx) { drawText(wd.f, wd.s.c_str(), wd.x, wd.y + by, z + 0.002f, col, 0, false); continue; }
                float ox2 = 0; char ch[2] = {0, 0};
                for (size_t j = 0; j < wd.s.size(); j++) {
                    ch[0] = wd.s[j]; float ddx = 0, ddy = 0;
                    if (wd.fx == 1) { ddx = rnd(-2, 2) * kBub; ddy = rnd(-2, 2) * kBub; }
                    else ddy = -std::cos(((int)(t * 1000) + (int)j * 70) / 4 % 360 * 3.14159265f / 180) * 3 * kBub;
                    drawText(wd.f, ch, wd.x + ox2 + ddx, wd.y + by + ddy, z + 0.002f, col, 0, false);
                    ox2 += textWidth(wd.f, ch);
                }
            }
        }
    }
    // ShopScreen.createSpeech (4 s), in the shop's bubble
    void shopSay(const char* msg) { speak(msg, 4); }
    static void vo(const char* const* keys, int n) { sfx::play(keys[std::rand() % n]); }
    void welcomeSfx() { static const char* k[] = {"VO_MERCHANT_3A", "VO_MERCHANT_3B", "VO_MERCHANT_3C"}; vo(k, 3); }
    void miscSfx() { static const char* k[] = {"VO_MERCHANT_MA", "VO_MERCHANT_MB", "VO_MERCHANT_MC", "VO_MERCHANT_3A", "VO_MERCHANT_3B", "VO_MERCHANT_3C"}; vo(k, 6); }
    void buySfx() { static const char* k[] = {"VO_MERCHANT_KA", "VO_MERCHANT_KB", "VO_MERCHANT_KC"}; vo(k, 3); }
    void cantBuySfx() { static const char* k[] = {"VO_MERCHANT_2A", "VO_MERCHANT_2B", "VO_MERCHANT_2C"}; vo(k, 3); }
    void cantBuy() { shopSpeech = rnd(40, 60); cantBuySfx(); shopSay(spr::kShopNames[1 + rndi(5)]); }
    void bought() { shopSpeech = rnd(40, 60); buySfx(); shopSay(spr::kShopNames[7 + rndi(4)]); }

    // ---- opening and closing (Merchant.update / ShopScreen.open, closeCurrentScreen)
    void openShop() {
        if (shopOpen) return;
        shopOpen = true; opened = true; merchantWelcomed = true; closeT = -1; s.dismissSpeech();
        s.procLabel = spr::kMerchantNames[0]; s.procShow = false;   // proceedButton.setLabel(NAMES[0]), then hidden
        sfx::play("SHOP_OPEN");
        rugY = 1080; handX = 160; handY = -20; handTX = handX; handTY = handY; handTimer = 1; shopSpeech = 1.5f;
        s.retX = -400 * Screen::kRetK; s.retGlow = 0; s.retPress = false; buyX = 400 * Screen::kRetK; buyGlow = 0; buyPress = false;
        shownKind = -1; presentT = 0;
        bubbles.clear();
        std::vector<Item> v = items(); focus = std::min(focus, (int)v.size() - 1); if (focus < 0) focus = 0;
        scaleOf.assign(16, 0.75f);
    }
    void closeShop() {
        if (!shopOpen) return;
        sfx::play("SHOP_CLOSE");
        shopOpen = false; closeT = 0; bubbles.clear();
        s.procShow = true; s.procX = Screen::kProcHide;
    }

    // ---- buying
    void buy(int fi) {
        std::vector<Item> v = items();
        if (fi < 0 || fi >= (int)v.size()) return;
        Item it = v[fi];
        int price = priceOf(it);
        if (it.kind == KPurge) {
            if (!purgeAvailable) return;
            if (gold() < price) { cantBuy(); return; }
            openPurge(); return;
        }
        if (it.kind == KPotion && s.potionBlocked()) return;           // StorePotion.purchasePotion: Sozu flashes, nothing sold
        if (gold() < price) { cantBuy(); return; }
        float cx, cy; chipPos(fi, cx, cy);
        switch (it.kind) {
        case KCard: case KColorless: {
            Card* k = cardOf(it);
            if (s.cardObtain(k->def, k)) s.deckAdd(k->def, k);
            (it.kind == KCard ? colored : colorless)[it.idx] = nullptr;
            if (own.courier) {                                          // The Courier: another in its place
                static StsRandom mathRng((int64_t)std::rand() * 7919 + std::rand());   // MathUtils: not a game stream
                const ShopCard nw = it.kind == KCard ? restockCard(k->type, s.run.cardRng, s.run.blizz, s.run.pools, mathRng, s.run.merchantRng, own)
                                                     : restockColorless(s.run.cardRng, s.run.merchantRng, own);
                (it.kind == KCard ? stock.colored : stock.colorless)[it.idx] = nw;
                (it.kind == KCard ? colored : colorless)[it.idx] = shelfCard(nw.def);
                if (nw.def) seen::mark('C', nw.def->id);
                seen::flush(); shownKind = -1;                          // the new one swings in on the top screen
            }
            flies.push_back({k, cx, cy, 0});
            sfx::play("CARD_SELECT"); sfx::play("CARD_OBTAIN");                                   // FastCardObtainEffect
            break;
        }
        case KRelic: {
            const RelicDef* d = stock.relics[it.idx].def;
            s.obtainRelic(d); sfx::play(d->landing); s.run.relics.back().flash = 2;   // instantObtain, flash()
            relicSold[it.idx] = true;
            if (!std::strcmp(d->id, "Membership Card")) {               // applyDiscount(0.5, true)
                own.membership = true;
                for (auto& r : stock.relics) r.price = (int)std::floor(r.price * 0.5f + 0.5f);
                for (auto& p : stock.potions) p.price = (int)std::floor(p.price * 0.5f + 0.5f);
                for (auto& c : stock.colored) c.price = (int)std::floor(c.price * 0.5f + 0.5f);
                for (auto& c : stock.colorless) c.price = (int)std::floor(c.price * 0.5f + 0.5f);
                purgeNow = own.smilingMask ? 50 : (int)std::floor(s.run.purgeCost * 0.5f + 0.5f);
            }
            if (!std::strcmp(d->id, "Smiling Mask")) { own.smilingMask = true; purgeNow = 50; }
            if (!std::strcmp(d->id, "The Courier")) own.courier = true;   // no discount on what is already priced
            for (Card* k : colored) s.eggPreview(k, d->id);             // the bought relic's onPreviewObtainCard
            for (Card* k : colorless) s.eggPreview(k, d->id);
            if (own.courier) {                                          // The Courier's own place is filled too
                const ShopRelic nw = restockRelic(s.run.merchantRng, s.run.relicPools, s.spawnContext(true), own);
                stock.relics[it.idx] = nw; relicSold[it.idx] = !nw.def; shownKind = -1;
                if (nw.def) { seen::mark('R', nw.def->id); seen::flush(); }
            }
            break;
        }
        case KPotion: {
            int slot = -1; for (int k = 0; k < s.potSlots(); k++) if (!s.potions[k]) { slot = k; break; }
            if (slot < 0) { s.potRed = 1; return; }                     // obtainPotion fails: TopPanel.flashRed
            if (!s.run.path.empty()) s.run.path.back().notes.push_back(std::string("p") + stock.potions[it.idx].def->id);
            s.potions[slot] = stock.potions[it.idx].def; s.potFlash[slot] = 1; Screen::playPotionSound(); s.potionGot(stock.potions[it.idx].def);
            if (own.courier) { stock.potions[it.idx] = restockPotion(s.potionRng, s.run.merchantRng, own); shownKind = -1; }
            else potionSold[it.idx] = true;
            break;
        }
        default: break;
        }
        s.c->player.gold -= price; s.spendGold();                        // loseGold (onSpendGold)
        sfx::play("SHOP_PURCHASE", 1.0f, 1.0f + rnd(-0.1f, 0.1f));
        bought();
        burstAt(cx, cy, false);
        std::vector<Item> nv = items(); focus = std::min(fi, (int)nv.size() - 1);
    }
    void openPurge() {
        Screen::GridSel g; g.tip = spr::kShopNames[13]; g.canCancel = true;
        for (int i = 0; i < (int)s.c->masterDeck.size(); i++) {         // getPurgeableCards
            const char* id = s.c->masterDeck[i]->def->id;
            if (!std::strcmp(id, "Necronomicurse") || !std::strcmp(id, "CurseOfTheBell") || !std::strcmp(id, "AscendersBane")) continue;
            g.offer.push_back(i);
        }
        g.done = [this](const std::vector<int>& p) {
            s.c->player.gold -= purgeCost(); s.spendGold();              // purgeCard
            sfx::play("SHOP_PURCHASE", 1.0f, 1.0f + rnd(-0.1f, 0.1f));
            s.run.purgeCost += 25;
            for (int d : p) {
                burn = s.c->masterDeck[d]; burnT = 2;                    // PurgeCardEffect
                sfx::play("CARD_BURN");
                s.c->masterDeck.erase(s.c->masterDeck.begin() + d);
                s.run.deck.erase(s.run.deck.begin() + d);
                if (!std::strcmp(burn->def->id, "Parasite")) s.parasiteGone();
            }
            purgeAvailable = false;
        };
        g.cancelled = [] {};
        s.openGridSelect(g);
    }
    void burstAt(float x, float y, bool top) {
        for (int i = 0; i < 18; i++) {
            float a = rnd(0, 6.2832f), sp = rnd(40, 120);
            sparks.push_back({x, y, std::cos(a) * sp, std::sin(a) * sp - 40, 0, rnd(0.35f, 0.7f), rnd(1.2f, 2.2f), top ? C(255, 120, 60) : C(255, 220, 110)});
            sparks.back().life = sparks.back().dur;
        }
    }

    // ---- update
    void tick() override {
        const float dt = 1.0f / 60;
        t += dt; merchGlow += dt;
        if (st) st->update(dt);
        if (pressT > 0) pressT = std::max(0.0f, pressT - dt);
        tickBubbles(dt);
        if (!shopOpen) {                                               // the wares' art, a piece at a time before the shop opens
            std::vector<Card*> v; for (const Item& it : items()) if (Card* k = cardOf(it)) v.push_back(k);
            if (!s.preload(v)) for (const Item& it : items()) if (it.kind == KRelic) { const size_t n = g_relicArt.size(); relicSheet((int)(stock.relics[it.idx].def - kRelicDefs)); if (g_relicArt.size() != n) break; }
            if (closeT >= 0) closeT += dt;
            if ((roomSpeech -= dt) < 0) {                                // Merchant.update's speech
                const char* msg = s.inEnding() ? spr::kMerchantEndingText[std::rand() % 8] : spr::kMerchantText[std::rand() % 16];
                if (!merchantWelcomed) { merchantWelcomed = true; welcomeSfx(); msg = spr::kMerchantNames[1]; } else miscSfx();
                // new SpeechBubble(hb.cX - 50, hb.cY + 70, 3, msg, isPlayer): the room's ordinary bubble (speechBubble2,
                // its tail down to him), left of him as a monster's, or right of him (isPlayer) mirrored
                const bool right = std::rand() & 1; const float x = gx(kHbX - 50), y = gy(kHbY + 70);
                s.speech.clear();
                s.speakAt(x + (right ? 170 : -170) * Screen::kBub, y - 116 * Screen::kBub, msg, 3, right);
                roomSpeech = rnd(40, 60);
            }
        } else {
            if (rugY != 0) { rugY += (0 - rugY) * std::min(1.0f, dt * 5); if (std::fabs(rugY) < 0.5f) rugY = 0; }   // updateRug
            if (handTimer > 0) handTimer = std::max(0.0f, handTimer - dt);
            std::vector<Item> v = items();
            if (focus >= (int)v.size()) focus = (int)v.size() - 1;
            if (focus >= 0) {                                            // moveHand to the focused item (game offsets at the rug's scale)
                float x, y; chipPos(focus, x, y);
                if (v[focus].kind == KCard || v[focus].kind == KColorless || v[focus].kind == KPurge) { handTX = x - 200 * kRS * kHand; handTY = y - 90 * kRS; }
                else { handTX = x - 240 * kRS * kHand; handTY = y - 20 * kRS; }
                if (v[focus].kind != shownKind || v[focus].idx != shownIdx) { shownKind = v[focus].kind; shownIdx = v[focus].idx; presentT = 0; }
            }
            presentT = std::min(1.0f, presentT + dt / 0.4f);
            if (handTimer == 0) {                                        // updateHand: down at 6/s, up at a quarter of it
                handX += (handTX - handX) * std::min(1.0f, dt * 6);
                handY += (handTY - handY) * std::min(1.0f, dt * (handY < handTY ? 6 : 1.5f));
            }
            for (int i = 0; i < (int)v.size() && i < (int)scaleOf.size(); i++) {
                float target = i == focus ? (v[i].kind == KRelic ? 1.25f : 1.0f) : (v[i].kind == KRelic || v[i].kind == KPotion ? 1.0f : 0.75f);
                scaleOf[i] += (target - scaleOf[i]) * std::min(1.0f, dt * (i == focus ? 20 : 9)); if (std::fabs(target - scaleOf[i]) < 0.004f) scaleOf[i] = target;   // unhover lerps; port: up in a few frames, where hover() jumps
            }
            if ((shopSpeech -= dt) <= 0 && bubbles.empty()) {             // updateSpeech
                shopSpeech = rnd(40, 60);
                if (!shopWelcomed) { shopWelcomed = true; shopSay(spr::kShopNames[0]); welcomeSfx(); }
                else { miscSfx(); shopSay(spr::kShopText[std::rand() % 16]); }
            }
        }
        for (size_t i = 0; i < flies.size();) { flies[i].t += dt / 0.55f; if (flies[i].t >= 1) { flies.erase(flies.begin() + i); } else i++; }
        if (burnT >= 0) {
            float before = burnT; burnT -= dt;
            if (burn && before >= 0.5f && burnT < 0.5f) s.purgeBurst(burn, 200, 120, 0.98f);   // the card fades: DamageImpactCurvyEffects
            if (burnT < 0) { burn = nullptr; }
        }
        for (auto* vs : {&sparks, &burnSparks})
            for (size_t i = 0; i < vs->size();) {
                Spark& e = (*vs)[i]; e.x += e.vx * dt; e.y += e.vy * dt; e.vy += 140 * dt; e.vx *= 0.98f; e.life -= dt;
                if (e.life <= 0) vs->erase(vs->begin() + i); else i++;
            }
#if defined(STS3DS_DEV) && defined(STS3DS_SHOPDEMO)
        static int f = 0; f++;
        if (f == 150) openShop();
        if (f == 400) { focus = 1; }
        if (f == 520) { auto v = items(); for (int i = 0; i < (int)v.size(); i++) if (v[i].kind == KRelic) { focus = i; break; } }
        if (f == 640) { auto v = items(); for (int i = 0; i < (int)v.size(); i++) if (v[i].kind == KPotion) { focus = i; break; } }
        if (f == 700) buy(focus);
        if (f == 760) { focus = 5; }
#endif
    }

    // ---- the rug on the touch screen, recomposed larger: the original's rows and blocks in their order and places
    // (five coloured cards along the top; the two colorless cards bottom left, the relics over the potions in the
    // middle, the removal service bottom right), the bottom edge left to the Leave and Buy ribbons. The rug slides
    // down with rugY (1080 -> 0).
    static constexpr float kCardW = 50;                  // a card on the rug at drawScale 0.75 (66.7 focused, at 1)
    static constexpr float kRS = kCardW / 225;           // the rug's game px -> touch px (a 0.75 card is 225 wide)
    static constexpr float kHand = 0.72f;                // the hand smaller than the rug's scale, so it covers less
    float rugDrop() const { return -rugY / 1080 * 250; }
    void chipPos(const Item& it, float& x, float& y) const {
        switch (it.kind) {
        // columns 45 apart between the colorless cards (to x 123) and the service (from 259), so a price (bag and
        // three digits, ~43 px) never meets its neighbour's; rows spaced so no price touches the item under it or the ribbons
        case KCard: x = 36 + 62 * it.idx; y = 50; break;
        case KColorless: x = 36 + 62 * it.idx; y = 140; break;
        case KRelic: x = 146 + 45 * it.idx; y = 119; break;
        case KPotion: x = 146 + 45 * it.idx; y = 163; break;
        default: x = 284; y = 140; break;
        }
        y += rugDrop();
    }
    void chipPos(int fi, float& x, float& y) const {    // the item's centre on the touch screen
        std::vector<Item> v = items();
        if (fi < 0 || fi >= (int)v.size()) { x = 160; y = 130; return; }
        chipPos(v[fi], x, y);
    }
    bool chipHit(int fi, int px, int py) const {
        float x, y; chipPos(fi, x, y);
        std::vector<Item> v = items(); Kind k = v[fi].kind;
        float hw = k == KRelic || k == KPotion ? 21 : 27, hh = k == KRelic || k == KPotion ? 20 : 38;
        return std::fabs(px - x) < hw && std::fabs(py - y) < hh;
    }
    // The top screen while the shop is open: the merchant at the bottom left, his bubble over him, the item at the right
    static constexpr float kTopNpcX = 76, kTopNpcY = 207, kTopNpcK = 0.82f;              // his feet (his rug reaches 80 px under them)
    // the top screen's grid: 12 px under the bar and at the right edge, 8 px between the columns; the card and the
    // tooltips share a top (kTop), the item's group (card over price) is centred in the space under the bar
    static constexpr float kTop = 34, kCardTW = 116, kMidY = kTop + kCardTW * 0.7f, kPriceY = kTop + kCardTW * 1.4f + 18;
    static constexpr float kTipX = 162, kTipW = 100, kTipGap = 6;                         // the tooltips' column, between him and the item
    float itemX() const {                                // the item's column: right of the tooltips, or nearer him without any
        std::vector<Item> v = items(); if (focus < 0 || focus >= (int)v.size()) return 300;
        if (Card* c = cardOf(v[focus])) return cardKeywords(c).empty() ? 300 : 388 - kCardTW / 2;
        return 388 - kCardTW / 2;
    }
    // the merchant on the touch screen while the shop is shut: his rug and him, larger, as the thing to tap
    static constexpr float kBK = 0.42f;                  // touch view scale (game px -> touch px)
    static float bx(float x) { return 150 + (x - kNpcX) * kBK; }
    static float by(float y) { return 172 - (y - kNpcY) * kBK; }
    bool onMerchant(int px, int py) const { return std::fabs(px - bx(kHbX)) < 180 * kBK && std::fabs(py - by(kHbY)) < 150 * kBK; }

    // ---- input
    void moveFocus(int dx, int dy) {
        std::vector<Item> v = items(); if (v.empty()) return;
        float fx, fy; chipPos(focus, fx, fy);
        int best = -1; float bd = 1e9f;
        for (int i = 0; i < (int)v.size(); i++) {
            if (i == focus) continue;
            float x, y; chipPos(i, x, y); float ddx = x - fx, ddy = y - fy;
            if (dx && (ddx * dx <= 4)) continue;
            if (dy && (ddy * dy <= 4)) continue;
            float d = dx ? std::fabs(ddx) + std::fabs(ddy) * 2.5f : std::fabs(ddy) + std::fabs(ddx) * 1.2f;
            if (d < bd) { bd = d; best = i; }
        }
        if (best >= 0) { focus = best; sfx::play("UI_HOVER"); }
    }
    bool input(u32 down, u32 up, u32 held) override {
        touchPosition tp; hidTouchRead(&tp);
        if (!shopOpen) {
            if (down & KEY_A) { openShop(); return true; }
            if (down & KEY_TOUCH) { if (onMerchant(tp.px, tp.py)) { merchPress = true; return true; } return false; }
            if (merchPress && (held & KEY_TOUCH)) { if (!onMerchant(tp.px, tp.py)) merchPress = false; return true; }
            if (merchPress && (up & KEY_TOUCH)) { merchPress = false; openShop(); return true; }
            return false;
        }
        if (down & KEY_B) { closeShop(); return true; }
        if (down & KEY_DLEFT) { moveFocus(-1, 0); return true; }
        if (down & KEY_DRIGHT) { moveFocus(1, 0); return true; }
        if (down & KEY_DUP) { moveFocus(0, -1); return true; }
        if (down & KEY_DDOWN) { moveFocus(0, 1); return true; }
        if (down & KEY_A) { buy(focus); return true; }
        if (down & KEY_TOUCH) {
            // the ribbons act on release, as CancelButton / ConfirmButton; an item is chosen on touch
            if (Screen::onReturn(tp.px, tp.py)) { s.retPress = true; return true; }
            if (canBuyFocus() >= 0 && Screen::onConfirm(tp.px, tp.py)) { buyPress = true; return true; }
            std::vector<Item> v = items();
            for (int i = 0; i < (int)v.size(); i++) if (chipHit(i, tp.px, tp.py)) {
                pressI = i; pressT = 0.12f;
                if (i != focus) { focus = i; sfx::play("UI_HOVER"); }
                return true;
            }
            return true;
        }
        if (s.retPress) {
            if ((held & KEY_TOUCH) && !Screen::onReturn(tp.px, tp.py)) s.retPress = false;   // slid off: no click
            if (up & KEY_TOUCH) { s.retPress = false; closeShop(); }
            return true;
        }
        if (buyPress) {
            if ((held & KEY_TOUCH) && !Screen::onConfirm(tp.px, tp.py)) buyPress = false;
            if (up & KEY_TOUCH) { buyPress = false; buy(focus); }
            return true;
        }
        return shopOpen;
    }

    // ---- drawing helpers
    // UI_GOLD for a price: the bag cut to its ink, packed at the two sizes the shop draws (1:1). big: under the held
    // item. Drawn left-aligned at x, its middle on cy; returns its width.
    static float drawGold(float x, float cy, bool big, float z, float a = 1) {
        C2D_Image g = img(g_sheet, big ? spr::ui_gold30 : spr::ui_gold19);
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAt(g, x, std::floor(cy - g.subtex->height / 2.0f + 0.5f), z, &t, 1, 1);
        return g.subtex->width;
    }
    static float goldW(bool big) { return img(g_sheet, big ? spr::ui_gold30 : spr::ui_gold19).subtex->width; }
    static u32 priceCol(int price, int gold, bool sale) { return price > gold ? C(250, 128, 114) : sale ? C(135, 206, 235) : C(255, 255, 255); }   // SALMON / SKY / WHITE
    // Minty Spire: with the focused item bought, what could no longer be paid for turns to salmon and back (ShopItemAffordabilityPredictor)
    u32 mintyPrice(const Item& it, u32 col) {
        if (!modui::minty(modui::M_AFFORD)) return col;
        std::vector<Item> v = items(); if (focus < 0 || focus >= (int)v.size()) return col;
        const Item& f = v[focus]; if (f.kind == it.kind && f.idx == it.idx) return col;
        const int g = gold(), cost = priceOf(f); if (g < cost || (f.kind == KPurge && !purgeAvailable)) return col;
        const bool card = f.kind == KRelic && !std::strcmp(stock.relics[f.idx].def->id, "Membership Card");
        int p = priceOf(it); const int now = p; if (card && !(it.kind == KPurge && own.smilingMask)) p = (int)std::floor(p * 0.5f + 0.5f);
        if (g < now || g - cost >= p) return col;
        const float u = std::fmod(t * 3, 2.0f); return Screen::mixCol(col, Screen::kSalmon, u > 1 ? 2 - u : u);
    }
    static void drawPurgeArt(int id, float cx, float cy, float w, float z, float a = 1) {   // the 512 card art, w = its canvas width on screen
        C2D_Image im = img(g_shop, id); const short* b = spr::shop::kBox[id];
        float k = w / 512 / 0.42f;                       // packed at 0.42
        float x = cx + (b[0] - 256) * w / 512, y = cy + (b[1] - 256) * w / 512;
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAt(im, x, y, z, &t, k, k);
    }
    void drawPotion(const PotionDef* p, float cx, float cy, float h, float z, float a = 1) {
        const PotionText* pt = potionText(p); if (!pt) return;
        if (h > 60) { potionLarge(pt, cx, cy, h, z, a); return; }      // held up for a close look
        C2D_Image im = img(g_sheet, pt->sprL); float k = h / im.subtex->height;
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAt(im, cx - im.subtex->width * k / 2, cy - h / 2, z, &t, k, k);
        rainbowOver(pt, true, cx - im.subtex->width * k / 2, cy - h / 2, z, k, a);
    }
    static void drawRelic(const RelicDef* r, float cx, float cy, float size, float z, float a = 1) {   // size: the 128 px art's width on screen
        C2D_Image im = Screen::relicImgL(r); float k = size / 72;
        if (C2D_SpriteSheet sh = relicSheet((int)(r - kRelicDefs))) { im = C2D_SpriteSheetGetImage(sh, size > 80 ? 0 : 1); k = size / im.subtex->width; }
        C2D_ImageTint o; C2D_PlainImageTint(&o, C(0, 0, 0, (u8)(64 * a)), 1);
        C2D_DrawImageAtRotated(im, cx, cy, z, 0, &o, k * 1.06f, k * 1.06f);       // renderWithoutAmount's outline (0, 0, 0, 0.25)
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAtRotated(im, cx, cy, z + 0.0005f, 0, &t, k, k);
    }
    static void drawSparks(const std::vector<Spark>& v, float z) {
        if (v.empty()) return;
        additive(true);
        C2D_Image d = img(g_sheet, spr::vfx_blurDot2);
        for (const Spark& e : v) {
            float u = e.life / e.dur, a = std::min(1.0f, (1 - u) * 6) * std::min(1.0f, u * 2);
            C2D_ImageTint ti; C2D_PlainImageTint(&ti, (e.col & 0x00FFFFFF) | ((u32)(255 * a) << 24), 1);
            float k = e.size * 2 / d.subtex->width;
            C2D_DrawImageAtRotated(d, e.x, e.y, z, 0, &ti, k, k);
        }
        additive(false);
    }

    // ---- top screen
    void drawMerchantRoom(float z) {
        // Merchant.render: the rug (512 at DRAW_X, DRAW_Y), its additive half copy while hovered, the npc, the key icon.
        // Drawn at the creatures' scale (kSpineScale), about the npc's feet, so rug and merchant match the player.
        const float k = Screen::kSpineScale, ax = gx(kNpcX), ay = gy(kNpcY);
        auto X = [&](float x) { return ax + (x - kNpcX) * k; };
        auto Y = [&](float y) { return ay - (y - kNpcY) * k; };
        const short* b = spr::shop::kBox[spr::shop::floorRug];
        C2D_Image rug = img(g_shop, spr::shop::floorRug); float rk = k / 0.26f;   // packed at kSpineScale
        float rx = X(kDrawX + b[0]), ry = Y(kDrawY + 512 - b[1]);
        C2D_DrawImageAt(rug, rx, ry, z, nullptr, rk, rk);
        if (merchPress) { additive(true); C2D_ImageTint h; C2D_PlainImageTint(&h, C(255, 255, 255, 128), 0); C2D_DrawImageAt(rug, rx, ry, z + 0.001f, &h, rk, rk); additive(false); }
        if (sk && npc) {
            st->apply(*sk); sk->finish();
            gfx::spineDraw(*sk, *npc, ax, ay, k);
        }
        // the select key's icon at (DRAW_X - 32 + 150, DRAW_Y - 32 + 100), 64 px
        C2D_Image key = img(g_sheet, spr::btn_a);
        C2D_DrawImageAt(key, X(kDrawX + 150) - key.subtex->width / 2.0f, Y(kDrawY + 100) - key.subtex->height / 2.0f, z + 0.01f, nullptr, 1, 1);
    }
    // the price under an item: the gold icon and the number in the bold face, outlined, centred on cx
    static void drawPrice(float cx, float cy, int p, u32 col, float z, ui::Font f = F_BOLD) {
        char b[8]; std::snprintf(b, sizeof b, "%d", p);
        float icon = goldW(false), tw = textWidth(f, b), w = icon + 1 + tw, x0 = std::floor(cx - w / 2 + 0.5f);
        drawGold(x0, cy, false, z);
        ui::setOutlineColor(C(64, 64, 64)); ui::setShadow(1, 0.33f);   // prices: tipHeaderFont, DARK_GRAY border and a shadow
        drawText(f, b, x0 + icon + 1, cy - inkMid(f), z + 0.0005f, col);
        ui::setOutlineColor(0); ui::setShadow(0, 0);
    }
    // The Buy ribbon: the touchscreen ConfirmButton (GridSelectConfirmButton's art and place, bottom right), sliding
    // in when the shop opens; dimmed, without its glow, when the focused item can't be bought.
    void buyButton(float z) {
        const float k = Screen::kRetK;
        buyX = std::fabs(buyX) < 0.5f ? 0 : ease::follow(buyX, 0, 9.0f / 60);
        buyGlow += 3.0f / 60;
        int fi = canBuyFocus(); std::vector<Item> v = items();
        bool can = fi >= 0 && gold() >= priceOf(v[fi]);
        float x = Screen::kConfX0 + 234 * k + buyX, y = Screen::kConfY0 + 21 * k, ga = std::fabs(std::cos(buyGlow)) / 2 + 0.3f;
        draw(g_sheet, spr::ui_confirm_shadow, x, y, z);
        if (can) { C2D_ImageTint t; C2D_PlainImageTint(&t, (kGold & 0x00FFFFFF) | ((u32)(255 * ga) << 24), 1); C2D_DrawImageAt(img(g_sheet, spr::ui_confirm_outline), x, y, z + 0.0002f, &t, 1, 1); }
        C2D_ImageTint d; C2D_PlainImageTint(&d, C(70, 70, 70), can ? 0 : 0.55f);
        C2D_DrawImageAt(img(g_sheet, spr::ui_confirm), x, y, z + 0.0004f, &d, 1, 1);
        if (modui::minty(modui::M_ALWAYS) && can) if (auto* mb = s.ownedRelic("MawBank")) if (mb->counter != -2)   // MawBankPatches: what buying breaks
            C2D_DrawImageAtRotated(Screen::relicImg(mb->def), 320 - 218 * k + buyX, Screen::kConfY0 + 60 * k, z + 0.0007f, 0, nullptr, 0.9f, 0.9f);
        drawTextInkCentred(F_BOLD, tr("Buy"), 320 - 120 * k + buyX, Screen::kConfY0 + 71 * k, z + 0.0006f, !can ? C(150, 145, 135) : buyPress ? C(191, 191, 191) : C(255, 237, 167));
    }
    // ShopScreen.render on the touch screen: the rug, the cards and prices, the sale tag, relics, potions, the
    // removal service, the hand, then Leave and Buy
    void drawRugBottom() {
        const float z = 0.2f, drop = rugDrop();
        C2D_DrawRectangle(0, 0, 0.01f, 320, 240, C(14, 9, 12), C(14, 9, 12), C(6, 4, 6), C(6, 4, 6));
        C2D_Image rug = img(g_shop, spr::shop::rug);                   // the rug's middle, a little larger than the screen
        C2D_DrawImageAt(rug, -32, drop - 8, z, nullptr, 384.0f / rug.subtex->width, 258.0f / rug.subtex->height);
        std::vector<Item> v = items();
        const int g = gold();
        for (int i = 0; i < (int)v.size(); i++) {
            const Item& it = v[i]; float x, y; chipPos(it, x, y);
            float ds = i < (int)scaleOf.size() ? scaleOf[i] : 0.75f;
            float pq = i == pressI && pressT > 0 ? 0.95f : 1.0f;
            float zi = z + 0.004f + (i == focus ? 0.02f : 0);
            if (it.kind == KCard || it.kind == KColorless) {
                float w = kCardW / 0.75f * ds * pq, h = w * 1.4f;
                if (it.kind == KColorless) y -= std::max(0.0f, h / 2 - 35);   // grown when focused: upward, its price clear of the ribbon
                if (i == focus) {                                       // a soft gold light under the focused card
                    additive(true); C2D_ImageTint gl; C2D_PlainImageTint(&gl, C(255, 220, 140, (u8)(255 * (0.25f + 0.08f * std::sin(t * 3)))), 1);
                    drawCentred(img(g_camp, spr::camp::smoke1), x, y, zi - 0.002f, 0, &gl, 0.9f, 1.1f); additive(false);
                }
                C2D_DrawRectSolid(x - w / 2 + 2, y - h / 2 + 3, zi - 0.001f, w, h, C(0, 0, 0, 70));
                CardGrow grow(kCardW, kCardW / 0.75f); drawCardFace(cardOf(it), x - w / 2, y - h / 2, zi, w);
                drawPrice(x, y + h / 2 + 6, priceOf(it), mintyPrice(it, priceCol(priceOf(it), g, saleOf(it))), zi + 0.003f);
                if (saleOf(it)) {                                       // OnSaleTag on the card's corner, pulsing additively
                    C2D_Image tag = img(g_shop, spr::shop::saleTag);
                    float k = ds / 0.75f * 0.8f / 1.2f, tx = x + w / 2 - 4, ty = y - h / 2 + 4;
                    drawCentred(tag, tx, ty, zi + 0.006f, 0, nullptr, k, k);
                    float pa = (std::cos(((int)(t * 1000) / 5 % 360) * 3.14159265f / 180) + 1.25f) / 3;
                    additive(true); C2D_ImageTint pt; C2D_PlainImageTint(&pt, C(255, 255, 255, (u8)(255 * std::min(1.0f, pa))), 0);
                    drawCentred(tag, tx, ty, zi + 0.007f, 0, &pt, k, k); additive(false);
                }
            } else if (it.kind == KRelic) {
                if (i == focus) { additive(true); C2D_ImageTint gl; C2D_PlainImageTint(&gl, C(255, 220, 140, 70), 1); drawCentred(img(g_camp, spr::camp::smoke1), x, y, zi - 0.002f, 0, &gl, 0.5f, 0.5f); additive(false); }
                drawRelic(stock.relics[it.idx].def, x, y - 2, 54 * ds * pq, zi);
                drawPrice(x, y + 17, priceOf(it), mintyPrice(it, priceCol(priceOf(it), g, false)), zi + 0.003f);
            } else if (it.kind == KPotion) {
                if (i == focus) { additive(true); C2D_ImageTint gl; C2D_PlainImageTint(&gl, C(255, 220, 140, 70), 1); drawCentred(img(g_camp, spr::camp::smoke1), x, y, zi - 0.002f, 0, &gl, 0.5f, 0.5f); additive(false); }
                drawPotion(stock.potions[it.idx].def, x, y - 2, 26 * (i == focus ? 1.15f : 1.0f) * pq, zi);
                s.potionSparkles(it.idx, stock.potions[it.idx].def, x, y - 2, zi + 0.001f, 26 / 64.0f * pq);
                drawPrice(x, y + 17, priceOf(it), mintyPrice(it, priceCol(priceOf(it), g, false)), zi + 0.003f);
            } else {                                                    // renderPurge (QUARTER_TRANSPARENT_BLACK silhouette)
                float cw = kCardW / 0.75f * ds * pq, w = cw * 512 / 300;
                y -= std::max(0.0f, cw * 0.7f - 35);
                C2D_DrawRectSolid(x - cw / 2 + 3, y - cw * 0.7f + 3, zi - 0.001f, cw, cw * 1.4f, C(0, 0, 0, 64));
                drawPurgeArt(purgeAvailable ? spr::shop::purge : spr::shop::soldOut, x, y, w, zi);
                if (purgeAvailable) drawPrice(x, y + cw * 0.7f + 6, priceOf(it), mintyPrice(it, priceCol(priceOf(it), g, false)), zi + 0.003f);
            }
        }
        // the hand (handImg at handX, handY: its foot, floating with FloatyEffect), reaching down from the top
        C2D_Image hand = img(g_shop, spr::shop::hand); const short* hb = spr::shop::kBox[spr::shop::hand];
        const float hs = kRS * kHand;
        float fx = std::sin(t * 1.3f) * 6 * hs, fy = std::cos(t * 1.7f) * 8 * hs, hk = hs / (400.0f / 1920);
        C2D_ImageTint ht; C2D_AlphaImageTint(&ht, modui::minty(modui::M_HAND) ? 0.5f : 1.0f);
        C2D_DrawImageAt(hand, handX + fx + hb[0] * hs, handY + fy - (1024 - hb[1]) * hs, z + 0.05f, &ht, hk, hk);
        // the cards flying to the deck (FastCardObtainEffect): up, off the top edge, toward the top screen
        for (const Fly& f : flies) {
            float u = ease::pow3In(f.t), x = f.x0 + (290 - f.x0) * u, y = f.y0 + (-60 - f.y0) * u - std::sin(f.t * 3.14159f) * 20;
            float w = 50 * (1 - 0.4f * u);
            drawCardFace(f.c, x - w / 2, y - w * 0.7f, 0.5f, w, 1 - u * 0.3f);
        }
        drawSparks(sparks, 0.55f);
        s.returnButton(0.6f, spr::kShopNames[12]);                      // Leave
        buyButton(0.6f);
    }
    // a tooltip in the game's tip art (TipHelper), w wide: the header in gold (broken at a space when too wide), the
    // body cream; returns its height
    static float tipBox(float x, float y, float w, const char* header, const char* body, float z, float a = 1, bool measure = false, ui::Font bf = F_SMALL, float lh = 12) {
        const float kx = w / 150;
        std::vector<std::string> hl(1, header);
        while (textWidth(F_SMALL, hl.back().c_str()) > w - 18) {
            std::string& h = hl.back(); size_t cut = std::string::npos;
            for (size_t i = h.find(' '); i != std::string::npos; i = h.find(' ', i + 1)) if (textWidth(F_SMALL, h.substr(0, i).c_str()) <= w - 18) cut = i;
            if (cut == std::string::npos) break;
            std::string rest = h.substr(cut + 1); h.resize(cut); hl.push_back(rest);
        }
        const float kHead = 15 + (hl.size() - 1) * lh;
        std::vector<TextLine> tl = layoutRich(body, bf, w - 18, kTipText);
        float h = 9 + kHead + tl.size() * lh + 8;
        if (measure) return h;
        C2D_ImageTint t; C2D_AlphaImageTint(&t, a);
        C2D_DrawImageAt(img(g_sheet, spr::ui_tips_top), x, y, z, &t, kx, 1);
        C2D_DrawImageAt(img(g_sheet, spr::ui_tips_mid), x, y + 15, z, &t, kx, (h - 30) / 15.0f);
        C2D_DrawImageAt(img(g_sheet, spr::ui_tips_bot), x, y + h - 15, z, &t, kx, 1);
        for (size_t i = 0; i < hl.size(); i++) { ui::setOutlineColor(C(64, 64, 64)); ui::setShadow(1, 0.33f); drawText(F_SMALL, hl[i].c_str(), x + 9, y + 7 + i * lh, z + 0.01f, (kGold & 0x00FFFFFF) | ((u32)(255 * a) << 24), 0, true); ui::setOutlineColor(0); ui::setShadow(0, 0); }
        drawRuns(tl, bf, x + 9, y + 9 + kHead - 2, lh, z + 0.01f, a, 0, false);
        return h;
    }
    // The top screen while the shop is open: the merchant in the bottom-left corner on his rug under his lamp, his
    // bubble over him when he speaks; the focused item held up in its rarity's light with its price under it, its
    // tooltips in a column on its left (a card's keywords, as its face shows the rest; a relic's, potion's or the
    // service's name and effect). The item swings in from his side when the focus moves (backOut) and floats; the
    // tooltips follow it in, one after another.
    void drawShopTop(float z) {
        C2D_DrawRectSolid(-8, 0, z, 416, 240, C(0, 0, 0, (u8)(255 * 0.8f)));                 // showBlackScreen (a little lighter: the room shows through)
        // the merchant on his rug, in a little lamp light
        additive(true); C2D_ImageTint lg; C2D_PlainImageTint(&lg, C(255, 190, 110, (u8)(255 * 0.18f)), 1);
        drawCentred(img(g_camp, spr::camp::smoke1), kTopNpcX + 14, kTopNpcY - 30, z + 0.001f, 0, &lg, 3.0f, 2.4f); additive(false);
        const short* b = spr::shop::kBox[spr::shop::floorRugL];
        C2D_Image rug = img(g_shop, spr::shop::floorRugL); float rk = kTopNpcK / 0.82f;
        float ox = kTopNpcX + (kDrawX + b[0] - kNpcX) * kTopNpcK, oy = kTopNpcY - (kDrawY + 512 - b[1] - kNpcY) * kTopNpcK;
        C2D_DrawImageAt(rug, ox, oy, z + 0.002f, nullptr, rk, rk);
        if (sk && npc) { stereo::Plane mp = stereo::flat(0.5f); st->apply(*sk); sk->finish(); gfx::spineDraw(*sk, *npc, kTopNpcX, kTopNpcY, kTopNpcK); }
        drawBubbles(z + 0.05f);
        std::vector<Item> v = items(); if (focus < 0 || focus >= (int)v.size()) return;
        const Item& it = v[focus];
        const float zt = z + 0.06f, e = presentT, u = backOut(e), al = std::min(1.0f, e * 3);
        const float cx0 = itemX(), bob = std::sin(t * 1.6f) * 2, ix = cx0 - (1 - u) * 50;
        // the light it is held in: the card's rarity (grey, blue, gold), the potions' green, the service's red
        u32 glow = C(255, 214, 140);
        if (Card* c = cardOf(it)) glow = c->def->rarity == CardRarity::Rare ? C(255, 205, 90) : c->def->rarity == CardRarity::Uncommon ? C(120, 185, 255) : C(200, 196, 186);
        else if (it.kind == KPotion) glow = C(150, 230, 200);
        else if (it.kind == KPurge) glow = C(255, 130, 100);
        additive(true);
        float pulse = 0.85f + 0.15f * std::sin(t * 2.2f);
        C2D_ImageTint gt; C2D_PlainImageTint(&gt, (glow & 0x00FFFFFF) | ((u32)(255 * 0.26f * pulse * al) << 24), 1);
        drawCentred(img(g_camp, spr::camp::smoke1), cx0, kMidY, zt - 0.004f, 0, &gt, 2.0f, 2.5f);
        additive(false);
        // the tooltips, sliding in after the item, one after another
        // (a lone tooltip of a relic or potion sits level with it)
        // the column's block centred on the item's middle, its top no higher than the card's
        auto tips = [&](const std::vector<std::pair<const char*, std::string>>& tt) {
            float total = -kTipGap;
            for (auto& x : tt) total += tipBox(0, 0, kTipW, x.first, x.second.c_str(), 0, 1, true) + kTipGap;
            TipStack ts; const bool tall = total > 236 - kTop;   // a tall stack goes on in a second column, over the merchant
            if (tall) { std::vector<const char*> b; for (auto& x : tt) b.push_back(x.second.c_str()); ts = fitTips(b, kTipW - 18, 236 - kTop, 2, 1); }
            float ty = std::max(kTop, std::floor(kMidY - total / 2));
            for (size_t i = 0; i < tt.size(); i++) {
                float ta = std::min(1.0f, std::max(0.0f, e * 3 - 0.6f - i * 0.4f));
                const float tx = kTipX - (1 - ta) * 10;
                if (tall) tipBox(tx - ts.col[i] * (kTipW + kTipGap), kTop + ts.y[i], kTipW, tt[i].first, tt[i].second.c_str(), zt + 0.02f, ta, false, ts.f, ts.lh);
                else ty += tipBox(tx, ty, kTipW, tt[i].first, tt[i].second.c_str(), zt + 0.02f, ta) + kTipGap;
            }
        };
        float priceY = kPriceY;
        if (Card* k = cardOf(it)) {
            float w = kCardTW * (0.84f + 0.16f * u), h = w * 1.4f, cy = std::floor(kMidY - h / 2 + (1 - e) * 10 + 0.5f) + h / 2;   // no bob: its words stay sharp
            C2D_DrawRectSolid(ix - w / 2 + 4, cy - h / 2 + 5, zt - 0.001f, w, h, C(0, 0, 0, (u8)(90 * al)));
            CardGrow grow(kCardTW, kCardTW); drawCardFace(k, ix - w / 2, cy - h / 2, zt, w, al);
            if (saleOf(it)) {
                C2D_Image tag = img(g_shop, spr::shop::saleTag); float tk = 1;
                drawCentred(tag, ix + w / 2 - 6, cy - h / 2 + 8, zt + 0.01f, 0, nullptr, tk, tk);
                float pa = (std::cos(((int)(t * 1000) / 5 % 360) * 3.14159265f / 180) + 1.25f) / 3;
                additive(true); C2D_ImageTint pt; C2D_PlainImageTint(&pt, C(255, 255, 255, (u8)(255 * std::min(1.0f, pa) * al)), 0);
                drawCentred(tag, ix + w / 2 - 6, cy - h / 2 + 8, zt + 0.011f, 0, &pt, tk, tk); additive(false);
            }
            std::vector<std::pair<const char*, std::string>> tt;
            for (const spr::KeywordTip* kw : cardKeywords(k)) tt.push_back({kw->header, kw->desc});
            tips(tt);
        } else if (it.kind == KRelic) {
            const RelicDef* r = stock.relics[it.idx].def; const spr::RelicText* rt = Screen::relicText(r);
            drawRelic(r, ix, kMidY - 8 + bob + (1 - e) * 8, 200 * (0.8f + 0.2f * u), zt, al);
            tips({{rt ? rt->name : r->id, rt ? relicDescription(r, rt->desc, rt->descCount, ".") : std::string()}});
            priceY = kPriceY - 22;
        } else if (it.kind == KPotion) {
            const PotionDef* p = stock.potions[it.idx].def; const PotionText* pt = potionText(p);
            drawPotion(p, ix, kMidY - 8 + bob + (1 - e) * 8, 100 * (0.8f + 0.2f * u), zt, al);
            char d[320] = ""; if (pt) std::snprintf(d, sizeof d, "%s", potionDescription(pt, s.potency(p)).c_str());
            tips({{pt ? pt->name : p->id, d}});
            priceY = kPriceY - 22;
        } else {
            float cw = kCardTW * (0.84f + 0.16f * u), cy = kMidY + (1 - e) * 10;
            drawPurgeArt(purgeAvailable ? spr::shop::purge : spr::shop::soldOut, ix, cy, cw * 512 / 300, zt, al);
            char d[200]; std::snprintf(d, sizeof d, "%s25%s", spr::kShopTip[0], spr::kShopTip[1]);
            tips({{spr::kShopTipLabel, d}});
            if (!purgeAvailable) return;
        }
        // the price: the gold icon and the number (SALMON when short, SKY on sale)
        int price = priceOf(it);
        char pb[8]; std::snprintf(pb, sizeof pb, "%d", price);
        const float gi = goldW(true);
        float pw = gi + 2 + textWidth(F_BIG, pb), px0 = std::floor(cx0 - pw / 2 + 0.5f);
        drawGold(px0, priceY, true, zt + 0.031f, al);
        u32 pc = priceCol(price, gold(), saleOf(it));
        ui::setOutlineColor(C(64, 64, 64)); ui::setShadow(1, 0.33f);   // tipHeaderFont
        drawText(F_BIG, pb, px0 + gi + 2, priceY - inkMid(F_BIG), zt + 0.032f, (pc & 0x00FFFFFF) | ((u32)(255 * al) << 24));
        ui::setOutlineColor(0); ui::setShadow(0, 0);
    }
    bool drawScene() override { return false; }
    bool underFx() const override { return !shopOpen; }
    void drawTop() override {
        if (!shopOpen) {
            drawMerchantRoom(0.30f);
            drawBubbles(0.83f);
        } else {
            stereo::Plane sp = stereo::over(0.85f);
            drawShopTop(0.85f);
            if (!s.viewPile) { s.barZ = 0.66f; s.drawTopPanel(); s.barZ = 0; }   // over the dim and the stage (depth stays under 1; a view draws its own)
        }
        if (burn && burnT >= 0) s.drawPurgeCard(burn, 200, 120, 96, burnT, 0.97f);   // PurgeCardEffect at the screen's middle
        drawSparks(burnSparks, 0.98f);
    }

    // ---- touch screen
    void drawRoomBottom() {
        // its own ground: the shop's dim purple, the merchant's lamp light on him; him and his rug larger, to tap
        C2D_DrawRectangle(0, 0, 0.01f, 320, 240, C(34, 24, 40), C(34, 24, 40), C(16, 11, 18), C(16, 11, 18));
        float breathe = 0.9f + 0.1f * std::sin(t * 1.3f);
        C2D_ImageTint g; C2D_PlainImageTint(&g, C(255, 200, 120, (u8)(255 * 0.18f * breathe)), 1);
        additive(true); drawCentred(img(g_camp, spr::camp::smoke1), bx(kHbX), by(kHbY) - 6, 0.015f, 0, &g, 3.4f, 2.6f); additive(false);
        const short* b = spr::shop::kBox[spr::shop::floorRugL];
        C2D_Image rug = img(g_shop, spr::shop::floorRugL); float rk = kBK / 0.82f;
        float rx = bx(kDrawX + b[0]), ry = by(kDrawY + 512 - b[1]);
        C2D_DrawImageAt(rug, rx, ry, 0.03f, nullptr, rk, rk);
        if (merchPress) { additive(true); C2D_ImageTint h; C2D_PlainImageTint(&h, C(255, 255, 255, 128), 0); C2D_DrawImageAt(rug, rx, ry, 0.031f, &h, rk, rk); additive(false); }
        if (sk && npc) { gfx::spineTarget(320); gfx::spineDraw(*sk, *npc, bx(kNpcX), by(kNpcY), kBK * (merchPress ? 0.97f : 1.0f)); gfx::spineTarget(400); }
        float a = std::min(1.0f, std::max(0.0f, (t - 0.4f) / 0.4f));
        C2D_ImageTint it; C2D_AlphaImageTint(&it, a);
        C2D_Image bi = img(g_sheet, spr::btn_a);
        const char* lb = tr("Shop");
        float tw = textWidth(F_BODY, lb), w = bi.subtex->width + 3 + tw, ix = bx(kHbX) - w / 2, iy = 214;
        C2D_DrawImageAt(bi, ix, iy - bi.subtex->height / 2.0f, 0.05f, &it, 1, 1);
        drawText(F_BODY, lb, ix + bi.subtex->width + 3, iy - ui::inkMid(F_BODY, 'S'), 0.05f, (kCream & 0x00FFFFFF) | ((u32)(255 * a) << 24), 0);
        s.iconRow();
    }
    bool covers() const override { return true; }
    void drawBottom() override { if (shopOpen) drawRugBottom(); else drawRoomBottom(); }
};
