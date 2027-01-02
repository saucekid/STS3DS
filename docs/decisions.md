# Decisions and findings

## Verified against the original game (tools/gen_golden_*.sh, `make test`)
- `src/core/jrandom.*`: libGDX `RandomXS128`, the game's `Random` (counter), `java.util.Random` and `CardGroup.shuffle`
  (a `java.util.Random` seeded from `randomLong()`): 2,538 values, 9 seeds.
- `src/spine`: world vertices and texture coordinates of every drawn attachment of the 24 creature idle loops used
  (1,152 samples, 195,112 vertices) against the game's Spine runtime run headless by `tools/java/DumpSpine.java`
  (`tools/gen_golden_spine.sh` -> `local/golden/spine.txt`, game-derived, git-ignored). Worst 1.3 units, UVs exact.
- `src/core/mapgen.*`: act map generation, 1,200 maps (200 seeds x 3 acts x ascension 0/5), node by node.
  `Collections.shuffle(roomList, rng.random)` uses the XS128 directly and does NOT advance the game's counter.
- Card data (`tools/gen_cards.py` -> `src/content/cards.gen.cpp`, git-ignored): 374 definitions, 367 complete. Cross-checked
  against `localization/eng/cards.json` (!D!/!B!/!M! placeholders vs. base values): 5 oddities, all dynamic-value cards.

## Not possible headless
Instantiating cards, powers or monsters in the original needs fonts, atlases and a GL context (`AbstractDungeon.<clinit>`
builds every screen). The map harness stubs localisation and `Gdx.files`, which is enough for rooms only. Combat rules
are therefore ported from the decompile and tested against rules read from it, not diffed against the original.

## Combat screen (src/ui/proto.cpp)
- Runs the real rules from `src/core/combat.*`: Ironclad's starter deck against Jaw Worm or Cultist, fight after fight
  (A after Victory/Defeat). Top = battlefield (scene, sprites, HP bars with block, intents, powers, floating numbers from
  `Combat::events`), bottom = energy, focused-card text, hand, piles, End Turn. 60 FPS in Azahar 2127.1.1.
- Controls: D-pad focus, A selects then plays, enemy cards with several enemies ask for a target (D-pad, A, B cancels),
  tap selects / tap again plays, drag a card above the line plays it, hold L inspects, SELECT or the button ends the turn.
- Checked in Azahar (`docs/evidence/combat_turn1.png`, `combat_turn2.png`): Defend + Strike, end turn, Chomp 11 - 5 block,
  turn 2 with 3 energy and a fresh hand; the numbers match the rules tests.
- Pacing: the screen sets `Combat::autoSettle = false` and calls `advance()` once per frame; each step's events set how many
  frames to wait (damage from a monster 26, power 16, draw 5 per card, turn banners ~50), roughly the original's action
  durations at 60 Hz. Input is locked until the queue is idle. Draw and the end-of-turn discard move one card per step,
  like the original. `make test` checks that stepped and instant play end 60 fights identically.
- Animations: monster lunge before an attack (from the `MonsterMove` event), hit shake with a red flash, fade on death,
  the played card shown on the top screen, "Enemy turn" / "Your turn" banners, intents hidden once a monster has acted.
  Evidence: `docs/evidence/enemy_turn_{1_banner,2_lunge,3_hit,4_redraw}.png` (0.4 / 0.9 / 1.5 / 2.6 s after SELECT).
- Still placeholder: card names/text from a table (localisation later); sprites are still poses, not Spine animation.
- Fights cycle through the Act 1 weak pool (`kAct1WeakEncounters`), then the strong pool (`kAct1StrongEncounters`: Blue
  Slaver, Gremlin Gang, Looter, Large Slime, Lots of Slimes, Exordium Thugs, Exordium Wildlife, Red Slaver, 3 Louse,
  2 Fungi Beasts), built by `buildEncounter` (src/content/encounters.cpp) with the original's `miscRng` draws. Monsters stand at the original's encounter offsets
  (`drawX = 1440 + offsetX` on the 1920-wide field, times 400/1920). Evidence: `docs/evidence/weak_pool_{0_cultist,2_louse,3_slimes}.png`,
  `docs/evidence/strong_pool_{gremlin_gang,large_slime,lots_of_slimes,exordium_thugs}.png`.
- Crowded encounters (Gremlin Gang, Lots of Slimes: ~33 px apart) get HP bars as wide as the closest neighbour allows and
  intents staggered on two rows. Animation state is keyed by creature, because a split inserts monsters mid-list.
- Creatures are their Spine skeletons, posed every frame by STS3DS's own evaluator (`src/spine`) and drawn with
  citro3d (`src/gfx/spine_render.*`) between citro2d batches, each looping the animation the game sets
  (`state.setAnimation(0, ..., true)`: "idle", "Idle", "animation", "waving"; Lagavulin Idle_1 asleep / Idle_2 awake; Red
  Slaver idleNoNet after its net), from a random point as the game's `setTime(end * random)` does (visual only, so not
  an RNG stream). IK props (whips, the shield, the Ironclad's sword) now sit where the game puts them.
  `docs/evidence/spine_posed_host.png`, `spine_idle_gremlin_gang_{a,b}.png` (one run, 0.9 s apart: 6,490 pixels moved).
- The evaluator was written from the Spine 3.4 JSON format and checked as a black box against the game's own runtime
  (below); it is not the official runtime. It matches libGDX `MathUtils` (16,384-entry sine table, approximate atan2)
  because the game's runtime uses them. Rotated atlas regions keep their unrotated size: TextureAtlas.load builds the AtlasRegion with the stored (rotated)
  rectangle, so packedWidth/Height are swapped, and RegionAttachment.updateOffset reads them swapped back. (Until
  2026-12-21 DumpSpine set them unrotated, so the golden and the port both squashed every rotated region.) libGDX stores rotated regions turned counter-clockwise (the old `region_image` assumed the
  opposite; no card or scene region is rotated, so it never showed).
- In game, creatures run through `spine::AnimationState` (`src/spine/anim_state.*`), stateful like the game's player:
  the skeleton keeps its pose between frames, timelines apply with a mix weight (rotation the short way round,
  attachments and draw order unmixed, deform mixes only once it has values), and track 0 sets / queues entries with
  per-pair crossfade times. Two orderings observed in the game's runtime and kept: a queued entry takes over at
  `lastTime - delay`, then advances by that frame's delta, and the entry it fades from advances twice that frame.
  `Skeleton::pose(anim, t)` stays as the stateless form (setup + anim; before a timeline's first key it uses the last
  key), used for bounds and host previews.
- Animation triggers live in the rules code, as `Combat::animate` events (no effect on the rules) at the game's
  `setAnimation`/`addAnimation` calls: Ironclad Hit (x0.6, only when the hit gets through block), Fungi Beast,
  Sentry and Lagavulin hits, attacks via ChangeStateAction (Fungi Beast and Sentry now queue it as the game does: no
  RNG), Lagavulin Coming_out / Attack / Debuff, louse curl, open and rear, Jaw Worm chomp (SetAnimationAction) and
  tailslam (immediate), Red Slaver's idleNoNet (keeping the time). Creature constructors' crossfades and idle speeds
  (Ironclad 0.6, Sentry 2, Fungi Beast 0.7-1) are set in the UI; Cultist and Looter slow to 0.1 when they die.
  `docs/evidence/anim_lagavulin_{coming_out,hit}.png`. The UI keeps its lunge and red flash on top.
- `tools/pack_proto.py` repacks each skeleton's regions as stored (rotated ones stay rotated), scaled to the on-screen
  size (0.26) channel by channel so premultiplied alpha survives, onto one power-of-two page (Nob: 128x128) with a
  `tex: x, y, w, h` line per region; `romfs/spine/<name>.{json,atlas,t3x}`. Textures are premultiplied (as the game's
  `setPremultipliedAlpha(true)`): normal slots blend ONE / ONE_MINUS_SRC_ALPHA, additive ones (Lagavulin) ONE / ONE.
- citro2d interop: the creature texture is bound on unit 1 (citro2d caches what it bound on unit 0), and after
  `C2D_Prepare` the straight-alpha blend is set again: `C2D_Prepare` does not reset blending, and with the premultiplied
  blend left on, text (vertex colour + glyph alpha) filled its whole quads.
- Combat UI: cards show cost (orb), name and text over the composed frame (hand, inspect and the played card);
  intents use the game's icons (attacks by total damage: <5, <10, ... <30, 30+) with the damage, floating gently, at
  the live pose's top (smoothed bounds: Lagavulin standing up no longer hides its intent); block is the game's shield on
  the HP bar; powers are their `powers.atlas` icons with the amount at the icon's lower right.
- Text: the game's own fonts (FontHelper), baked by `tools/bake_fonts.py` into bitmap fonts at the exact pixel sizes the
  screens use (`romfs/gfx/fonts.{t3x,bin}`, `src/ui/font.*`): 04b03 8 px (power amounts, prompts), Kreon Regular 9 (hand-card text), Kreon Bold 11 /
  14 / 19 (HP, labels, titles, energy, damage numbers), Kreon Regular 12 (card text in the tip box, inspected cards),
  FeDPrm 28 (turn banners). Glyphs are drawn 1:1 at whole pixels with a baked 1-2 px outline ring, so nothing is scaled
  on the GPU; the 3DS system font scaled to ~10 px dropped strokes and was unreadable over icons. Effects that grow or
  shrink (banners, damage numbers, block and energy numbers) scale the glyph quads only while they animate.
- Top bar follows TopPanel (2.3.4) left to right: profile name (the console's user name, from the config block),
  "the Ironclad" in light grey, `panelHeart` + HP in Color.SALMON, `panelGoldBag` + gold (GOLD_COLOR; red / green while
  `updateGold` counts it in steps of 10 / 3 / 1 a frame), `floor` + the floor number in cream. The top screen shows
  status: the three `potion_placeholder` slots, the `deck` (+ master deck size), `map` and `settings` are the icon row
  on the touch screen, where what you tap belongs on a 3DS (the potions, map and settings come alive with the run
  layer; a tap pops them 1.2x, the game's hover scale). The bar's right end holds the turn ("Turn N", light grey);
  the relic bar sits under the bar at the left, as in the game: the Ironclad's Burning Blood, which heals 6 at the end of a won combat with AbstractRelic.flash (the
  icon swells and fades over a second) and the green heal number. The game's sizes would give 5 px text at
  400/1920, so it is laid out for reading instead: the bar drawn 43 px tall so its opaque band is 22 px; every item
  sits on the band's centre line (icons in the game's untrimmed 22 px boxes, numbers centred on their digits' ink via
  `ui::inkMid`, name and title on one baseline via `ui::inkBottom`); 6 px margins, 8 px between groups, each number
  2 px past its icon's visible edge; packed left to right by width rather than at the game's fixed offsets. The title
  shows only when it fits (it gives way first, then the name is cut), so the left group never meets the right end. The
  encounter name is on the dev overlay. Ascension and relics wait
  for the run layer.
- Card text follows AbstractCard.renderTitle / renderDescription. Descriptions come from the game's templates
  (localization cards.json, generated into the git-ignored sprites.gen.h with the keyword names of keywords.json):
  !D! / !B! / !M! values green above their base, red below, cream otherwise; keyword words gold, their punctuation
  cream; NL breaks. Lines wrap in a box 79% of the card's width, are centred, spaced 1.45 cap heights, and the block
  is anchored 0.255 of the card's height above its bottom (+0.775 cap heights a line, -0.375, -6 px), so text stays in
  the body panel inside the frame. Cream with a 1 px soft shadow and no ring, as cardDescFont_N. Titles: white (green
  upgraded) with the grey ring of cardTitleFont (0.35), centred 175/420 of the card above its middle, shrunk to fit
  60% of the width (70% without a cost). Faces are the game's Kreon at readable sizes: description 9 px on hand cards
  (the game's 24 px at 72/300 would be 5.8 px; the space gets 1 px more), 12 px on the 150 px inspected card (exactly
  24 at half size); titles Kreon Bold 11 / 14. The card glow has no sprite of its own in the assets: CardGlowBorder
  and renderMainBorder draw the `bg_*_silhouette` regions, which is what the port uses.
- The inspect view follows SingleCardViewPopup. L opens it on the focused card (a tap keeps it open; holding L is a
  peek that closes on release); B, L or a tap off the hand closes it. Top screen: the screen fades to 90% black
  (pow2In, 0.25 s), the card at the popup's size scaled to the 3DS (150 x 210, a quarter of its 600 x 840) with its
  type label in CARD_TYPE_COLOR, the card's keyword tooltips beside it (TipHelper: the dictionary's text, header gold,
  #b / #y marks coloured, 10 px off the card, from 64% of its height down and raised to fit), and POPUP_ARROW at the
  screen edges when the hand has a card that way. With tooltips the card and tips are centred as a pair so both fit
  the 400 px screen; without, the card is centred. Touch screen: the tip panel holds the View Upgrade checkbox (the
  game's checkbox, tick and gold text; blue when on), the D-pad or a tap on a hand card steps through the hand
  (prev / next), A toggles View Upgrade (as the game's controller proceed button does). The preview is an upgraded
  copy: changed numbers and cost green, the title green with "+" (displayUpgrades); curses, statuses and upgraded
  cards have no toggle. The title stays at the hand card's 175/420, since the popup's 338/840 is set for its larger
  title font and sat under the banner's middle with ours.
- Combat art is the game's: top bar (see above), health bars built from the `combat/` pieces (shadow,
  background, red or blue fill, block outline; tinted as `AbstractCreature` tints them), the rotating energy orb
  (`topPanel/red/layer1-6`, dim set at 0 energy, layer speeds from `EnergyOrbRed`), End Turn button (+ glow art), draw /
  discard pile buttons with `countCircle`, the keyword tip box for the focused card, reticle corners for targeting.
  Card type labels ("Attack", "Skill", from `SingleCardViewPopup`) only on the inspected card: on a 72 px hand card the
  plate is too small to read. Banner words follow the game: "Battle Start" / "Player Turn" + "1st turn" / "Enemy Turn";
  the End Turn button reads "Enemy Turn" during the enemy phase.
- UI animations use the game's own constants (sts/ decompile), at 60 fps, the top screen being the game's 1920-wide field
  at 400/1920: hand cards glide with `cardLerpSnap` (6/s); the focused card pops to full size at once (`hover`, here
  72 -> 88 px) and eases back (`cardScaleLerpSnap` 7.5/s) while `hoverCardPush` moves the others 0.4 card widths (0.2 /
  0.27 for 2 / 3-4 cards), x0.25 further out; drawn cards come from the draw pile, discarded ones fly to the discard
  pile, exhausted ones fade, played ones leave upward, rise into the top screen, hold and shrink away.
  DamageNumberEffect: 1.2 s, 150 px above the hit, 100-150 px/s sideways, 400-500 px/s up, gravity -2000, red to white
  (+4/s), scale pow4Out 6 -> 1.2, fade over the second half. Health bar: a loss keeps the orange bar for 1.2 s
  (HEALTH_BAR_PAUSE_DURATION) then `uiLerpSnap` (9/s); healing or full health snaps; bars pop in over 0.7 s (fade alpha,
  exp10Out drop from 60 px). Block from zero: 0.7 s, shield swingOut down 36 px and pow2Out alpha, number pow3In 3x -> 1x
  and pow5In alpha; more block on block: the number flashes gold at 5x and settles (scaleLerpSnap, slowColorLerpSnap).
  Banners: PlayerTurnEffect / EnemyTurnEffect 2 s (strip lerps to 150 px at 3/s; text exp10In from 3x and transparent
  over the first 0.5 s, pow3In 0.9x and out over the last 0.5 s; strip alpha 0.75 / 0.8 of the text's);
  BattleStartEffect 4 s ("Battle Start" leaves left, "Player Turn" + "1st turn" arrives from the right, pow2In, after
  1 s; swords not drawn). The banner font is 28 px where the game's is 72, so the strip and offsets scale by 28/72.
  Energy number pops to 2x on change (EnergyPanel FONT_POP_SCALE). End Turn glowing (nothing playable) swaps in the glow
  art and every 1.2 s sends a copy growing to 2x and fading over 2 s (EndTurnGlowEffect).
  Card glow: `CardGroup.glowCheck` when the actions settle (glow while `canUse` and the player has control);
  `renderMainBorder` draws the type's `bg_*_silhouette` behind the card, additive, in BLUE_BORDER_GLOW_COLOR; every 0.3 s
  a CardGlowBorder (1.2 s, colour 30c8dc, alpha duration/2, scale 1 + pow2Out from 0.03) grows out of it; stopGlowing
  speeds the live ones up 5x. The game's sizes as they are: the border 1.04 x 1.03 at alpha 0.25, the pulses growing
  0.03 -> 0.11 (1-4 px on a 72 px card; an earlier enlargement was dropped for faithfulness). The card picked with A glows gold in the same way (the 3DS has
  no held card to show the pick); the old solid blue / yellow rectangles and the dimming of unaffordable cards are gone.
  Power effects: ApplyPowerAction's text (name, "+N Name" when stacked, "Strength Down" for a negative stat, "Negated")
  rises 60 -> 100 px (exp10In) and tints from white to green (buff) or red (debuff), PowerBuffEffect /
  PowerDebuffEffect, 2 s; FlashPowerEffect puts the icon at the creature's centre (0.7 s, exp5In, additive) and
  GainPowerEffect flashes the bar icon (3x -> 1x exp5Out over 1.5 s at alpha 0.5, then fades). Removal shows
  PowerExpireTextEffect (name + "Wears Off", 80 -> 160 px, with the icon). Names come from powers.json (Anger is
  "Enrage"). "Blocked" (BlockedWordEffect, 2.3 s, scale 2 -> 1, rising) follows the game's rules with the Blocked
  Damage option at its default (off): the player shows it when block took the hit; a monster shows nothing for a hit
  block absorbed, and "Blocked" only for a hit weakened to 0 that took its last block. Block reaching 0 for any reason
  but death (hits, turn start, Lose Block) plays HbBlockBrokenEffect (1.1 s: drift, then circleOut / fade fall to the
  left while turning, pale cyan); the UI sees it from the block value, as every `loseBlock` path in the game animates.
  Intents fade in over 1 s when shown (turn start), fade out over 1.5 s once the monster acts, with FlashIntentEffect
  (a copy every 0.17 s for 1 s growing to 5x, additive), and bob 5 px at 4 rad/s (BobEffect). The core records the
  display detail on events (`CombatEvent::flags`: stacked, debuff, show "Blocked", no number); the rules never read it.
  Not done: the hand's fan (rotated cards would need rotated text; the bottom screen is small), the energy VFX burst,
  the 20 spike particles of PowerBuff/DebuffEffect, potion flashRed (no potions yet). Damage numbers fall onto the
  power row as in the game. `docs/evidence/ui_anim_*.png`, `ui_topbar_card_glow.png`, `ui_intents_fade_in.png`.
- Bottom screen (320x240), after the game's combat HUD, rebuilt for the 3DS:
  - Hand: CardGroup.refreshHandLayout's fan (angles over 50 - (10 - n) * 5 degrees, sinkStart 80 / sinkRange 300 and
    the per-size tweaks, x from its IMG_WIDTH_S tables) at 0.32 px per 1080p px, so cards rest low with name and art
    showing, as in the game, 8 px higher than its sink so the art reads; the x step shrinks with the hand so the fan
    stays between the pile corners. The focused card stands up at drawScale 1 (96 px, centre 67 px above the bottom,
    HOVER_CARD_Y_POSITION), kept clear of the pile corners, while hoverCardPush moves the rest aside; size and angle
    pop at once and ease back (cardScaleLerpSnap, angleLerpSnap). Turned cards are drawn once a frame into a 512 x 256
    texture and turned from it, since the bitmap text can't turn; upright cards (focused, picked, held, carried) are
    drawn directly, so the card you read is always sharp. The glow silhouettes turn with their cards.
  - Card sprites keep what sticks out of the card's 300 x 420 frame (the cost orb's top left, the banner's ends), so
    they are packed 20 / 18 source px larger at the top left and drawn that much up and left; the cache cells leave
    room for it.
  - Corners: draw pile bottom left, discard pile bottom right (each pops to 1.75x when a card lands, scaleLerpSnap
    back, as DrawPilePanel / DiscardPilePanel.pop), the exhaust count above the discard pile once it has cards
    (ExhaustPanel: a third-opaque circle, the count in PURPLE_COLOR, an ExhaustPileParticle of smoke every 0.05 s,
    sliding in). The game keeps the energy orb and End Turn beside the hand, but on a screen a sixth as wide the hand
    needs the width, so they sit in the top corners, level: the orb (its layers turning, the number popping 2x, and
    EnergyPanel's gain flash: additive, -30 deg/s, alpha 0.5 -> 0 and scale 1 -> 0.1 on exp10In over 2 s) and End
    Turn (sliding in and out, the glow ripples, the hover art and a 2 px sink while pressed; it acts on release over
    it, like a clicked hitbox), with the prompts between them on the same centre line (y 56).
  - The band (y 0-22): the game's top-bar art across the top, holding the potion slots at the left, the deck, map and
    settings at the right (see the top bar), and between them on your turn the incoming damage.
  - Information: on your turn the band shows each enemy's intent as the top screen does (fading in with
    it) and what you would take after your Block ("Take 7", or "Blocked"). On the enemies' turn, with the hand gone,
    a feed lists each monster as it acts: its intent and damage, its name, and what it did (HP lost or Blocked, block
    gained, powers on you or it, gold stolen), each part in its colour, the newest row marked gold and sliding in.
  - Backdrop: a gradient tinted by the phase (cool blue on your turn, easing to ember red on the enemies') under slow
    drifting puffs of the game's `env/smoke` art, large and faint, drifting faster on the enemy turn.
  - Button guide: a 2 x 2 grid on the game's tip panel (the keyword tips' 150 px box) between the orb and End Turn,
    by state (browsing, picked, targeting, inspecting), in fixed columns so a prompt keeps its place as the state
    changes; labels in Kreon, actions cream and backing out grey. Shown while buttons are in use, faded out once the
    stylus is. The game's controller icons from the Switch set (its
    A / B / X / Y / L / R / D-pad layout is the 3DS's), a D-pad with left and right lit composited from two, and
    SELECT (which the set lacks) made from its A button: the letter filled with the face grey and the button stretched
    through its middle column into a capsule, the label drawn on it in white.
  - Removed: the focused card's text panel and "Cost" (the card is readable now, and L inspects it) and the
    "Exhaust N" label (the exhaust panel replaces it).
- Stylus: tap a card to pick it, tap again to play; or drag it. Above the hand (y < 96) is the drop zone (unmarked,
  as in the game): a card that needs no target plays on release. One that needs a target is held full size in the
  middle of the hand (the game's hoveredCard at WIDTH / 2; the hand closes up as `refreshHandLayout` does) and the
  zone aims at the top screen (x stretched 320 -> 400, y from the back of the room to the bottom edge). No guide
  text, zone shading or markers: the arrow, its colour and the reticle are the feedback, as in the game. Warnings
  ("Not enough energy") are a thought bubble above the player, as the game's ThoughtBubble. The targeting arrow is
  the game's (AbstractPlayer.renderTargetingUi / drawCurvedLine): 19 `reticleBlock` segments on a quadratic Bezier
  from the held card, drawn on both screens in one space (the bottom screen centred under the top past a 24 px gap),
  so it leaves the card on the touch screen and carries on into the room; control point (card.x - (tip.x - card.x) / 4, tip.y + (tip.y - card.y) / 2), radius 7 + 0.4 a
  segment drawn at radius / 18, each turned along the curve, and the `reticleArrow` head; the tip follows with
  mouseLerpSnap (20/s); white with nothing under it, ARROW_COLOR (1, 0.2, 0.3) with an elasticOut pop to 1.2x over a
  monster, whose reticle shows and whose damage the held card shows. Releasing over a monster plays the card at
  it; anywhere else returns it to its place in the hand. The game multiplies the art's grey by the colour; citro2d
  tints by mixing, so the packer stores a white and a pre-multiplied red set. Choosing a target with the D-pad draws
  the same arrow to the chosen monster's centre.
- Dev builds: R skips to the next encounter; `make first_fight=N` starts at encounter N (Azahar screenshots need no keys,
  since Windows often refuses to give Azahar the foreground for scripted key presses); `make autoplay=1` plays the
  first playable card at the first enemy or ends the turn once the screen settles, so captures show hits and attacks
  (`tools/azahar_shot.ps1 -Series N -SeriesMs M` takes a run of shots).
- Room (TheBottomScene): the scene is packed as layers (bg, mg, three walls, ceiling and its six pieces, fg) and rebuilt
  each fight as randomizeScene / randomizeTorch roll it; fog, torch flames and flares (additive, green half the time),
  the overlay colour, then the creatures, then dust and fg in front. Particles are pre-warmed so a fight opens alive.
- Depth: citro2d writes depth even for clear pixels, which hid the card glow behind transparent card margins; the
  alpha test now drops fully clear pixels (`cutClear`, restored after Spine draws).
- Text centring: the card cost, energy, block, HP and pile counts centre on the digits' ink (`drawTextInkCentred`),
  so every size sits in the middle of its orb or badge.
- Souls (cards/Soul.java): a card going to the discard or draw pile sets off along its own angle + 270 (up), turning
  counter-clockwise to the discard or clockwise to the draw pile at 150-300 deg/s (+800 deg/s each second) until it
  faces the pile, accelerating 3000 px/s^2 (x2 once homing) to 6000 px/s, landing within 36 px or after 1.5 s; the
  card shrinks to drawScale 0.12 (7.5/s) and turns to face its heading (12/s). Distances scale by 320/1920. Each frame
  a Catmull-Rom through its last 10 points drops 20 CardTrailEffect dots (0.5 s, the Ironclad's orange, additive);
  the total is capped at 2400 for the GPU. A played card leaves the top screen the same way, across the gap. Shuffles
  send the first 10 cards from the discard to the draw pile, one a frame. Pile particles: GameDeckGlowEffect (25,
  behind the draw pile) and DiscardGlowEffect (9 behind, 9 in front of the discard pile) at the game's positions.
- Heals (HealEffect): the number takes the damage number's arc but stays chartreuse and shrinks from 3x to nothing
  over 1.2 s; 18 streaks (strikeLine2 tinted chartreuse or pale yellow, a pale strikeLine3 core twice) rise at
  25-400 px/s after a 0-0.5 s stagger, flickering. Map and pile views scroll as DungeonMapScreen does: the stylus sets a
  target 1:1, the sheet lerps to it at 12/s, and past an end it eases back at 10/s; no momentum.
- Animation audit against the source: room effects, pile particles, souls and trail, pile pop (1.75x, 8/s), card
  glow, heals and the map scroll now use the game's constants. Kept different on purpose: the trail is capped at
  2400 dots; shrunk cards scale against our larger hand cards; the played card crosses the screen gap; pile-particle
  positions map the game's 128 px buttons onto 40 px art; torches cannot be tapped out (the top screen has no touch).
- Map legend (Legend / LegendItem): the game's legend2 panel at the bottom screen's 240 / 1080, where the game places
  it (250 px in from the right edge, 600 up), title and six rooms 58 apart in AVAILABLE_COLOR, labels from the
  localization. Labels use the smallest readable font (the game's size would be 5 px).
- Aiming: the stylus point maps onto the room and a monster is targeted only while the point is on its body (no
  margin, no nearest-monster pick); where bodies overlap the later monster wins, as the game's loop does.
- Additive draws (glows, trails, flames, sparks) test depth but write none, so soft glow edges no longer cut the glow
  of the card behind. Sprites drawn at a negative scale are culled by citro2d: flip art in the packer instead.

## Combat core (src/core/combat.*, src/content/{exordium,cards_red}.cpp)
- Ported from `AbstractCreature`, `AbstractPower`, `DamageInfo`, `AbstractCard.applyPowers/calculateCardDamage`,
  `GameActionManager.getNextAction`, `AbstractRoom.endTurn` and the room's combat-start block, keeping hook order and RNG draws.
- Actions run their logic in one `update()`. The original also finishes one action before it fetches the next, so the
  order of logic is the same; visual waits (`WaitAction`, move names, animations) are not queued. The UI animates from
  `Combat::events`.
- Details that matter: `MathUtils.floor` is `(int)(v + 16384.0) - 16384` in double; power lists are stable-sorted by
  priority (Weak 99, Frail 10, others 5); monster attacks hold a reference to the monster's own `DamageInfo`, so the
  damage is read when the action runs; turn-start energy and intents come from `PlayerTurnEffect`'s constructor, which
  the turn-start `DrawCardAction` creates; reshuffled cards go onto the draw pile in shuffled discard order.
- Content so far: Strike_R, Defend_R, Bash, Slimed; Strength, Dexterity, Vulnerable, Weakened, Frail, Ritual, Curl Up,
  Angry, Spore Cloud, Entangled, Anger, Metallicize, Artifact, Thievery and Split (markers); Dazed (ethereal); Act 1 weak
  and strong pools and elites (Gremlin Nob, Lagavulin incl. the event variant, 3 Sentries): Jaw Worm (incl. hard mode),
  Cultist, both louses, Spike/Acid Slime S, M and L, Blue and Red Slaver, Looter, Fungi Beast, the five gremlins.
- RNG parity details from the strong pool: `bottomGetStrongHumanoid` / `...Wildlife` construct every candidate (each one
  rolls its HP on monsterHpRng) before miscRng picks one; Looter rolls `aiRng.randomBoolean(0.6)` for its first taunt;
  Spike Slime (L) still queues a RollMoveAction after splitting (an aiRng draw on a dead monster), Acid Slime (L) does not.
  Split children use the 4-argument constructor (the parent's current HP, no HP roll). The split runs between
  CannotLose / CanLose actions (`Combat::cannotLose`), so the fight does not end while the parent is dead and the children
  are not yet spawned. Gremlins' escape branch (99) is ported but only Act 2+ content (escapeNext, deathReact) reaches it.
- Elites: Lagavulin's sleep has no RNG (its roll during the first two idle turns only re-sets Sleep, but still draws
  aiRng); a hit that changes its HP while asleep stuns it for a turn and queues ChangeState OPEN, which removes
  Metallicize 8. Sentries choose their opening from `monsters.lastIndexOf(this) % 2` (slots 0 and 2 Bolt, 1 Beam).
  `docs/evidence/elite_{gremlin_nob,lagavulin,3_sentries}.png`.
- Not yet: Looter's stolen gold returned as a reward (kept in `Looter::stolenGold`), the room's `mugged` flag.
- `GameActionManager` progress: `getNextAction()` returns whether a branch ran. It used to compare queue sizes before and
  after, which read a monster turn that queues exactly one action (Acid Slime S, which sets its next move without a
  RollMoveAction) as "idle" and froze the fight. Not yet: relics, potions, Artifact, stances, orbs, retain, card triggers (`onPlayCard`, `triggerWhenDrawn`,
  end-of-turn cards), Rebound / shuffle-back / return-to-hand, X-cost energy handling beyond `energyOnUse`, combat rewards.
- `Combat` needs the generated card table, so `make test` only builds it when `src/content/cards.gen.cpp` exists.

## Environment
- Azahar 2127.1.1 (latest upstream) is installed; `tools/azahar_shot.ps1` points at it.
  The script needs `powershell -ExecutionPolicy Bypass` on this machine.
- Bare `.3dsx` in Azahar gets 96 MB app memory; the 124 MB mode needs the `.cia` plus the relaunch trick (not yet built).

## Soft sprite edges (dark rims)
- Clear pixels are bled with the colour of the nearest ink in the packer (`bleed()`), so bilinear filtering no longer
  pulls black into soft edges.
- Depth test is GEQUAL (citro2d's default is GREATER): sprites at the same depth paint in draw order instead of the
  first one's half-clear rim blocking the next (this was the ring round every thought-bubble cloud).
- Soft, normally blended sprites (fog, dust, smoke wisps, exhaust puffs, pile particles, bubble clouds) use `soft()`:
  tested against depth but writing none, as additive light already did.

## Return button and pile inspector
- CancelButton's shadow, gold outline (alpha |cos 3t|/2 + 0.3) and ribbon are packed to their shared box at 0.375
  (about 100 x 30 px), so the button covers little of the grid. It slides in from 400 px left (lerp 9/s). The label
  is centred 120 px in and 71 px down the canvas, in LIGHT_YELLOW, and turns light grey while pressed. It acts on release.
- Deck, draw and discard views: tap a card (or L/R, D-pad left/right) to show it large with its keyword tips on the
  top screen. B closes the inspector first, then the view.
- Text audit: End Turn label is cream, gold while glowing, cyan while pressed, light grey when disabled, and cream
  for Enemy Turn. The energy number uses ENERGY_TEXT_COLOR (255, 255, 219). Banners already matched.
- Text audit, part 2 (`docs/evidence/ui_text_audit_numbers.png`): white where the game uses white (health bar numbers
  `hbTextColor`, intent damage `intentColor`, draw / discard counts: `renderFontCentered`'s default). Block number
  starts at 0.9 grey, flashes GOLD_COLOR at 5x on more block and Color.SCARLET (255, 52, 28) at 5x when some is lost,
  then eases to white at 3/s. Power amounts follow `AbstractPower.renderAmount`: above 0 pure green, or white for
  turn-based powers; below 0 pure red only if the power can go negative; otherwise no number. Exhaust count is
  PURPLE_COLOR (238, 130, 238); potion Discard is RED_TEXT_COLOR. Tip bodies use TipHelper.BASE_COLOR
  (255, 248, 223), and `#p` marks purple as in `FontHelper.identifyColor`. Draw pile view: the note reads
  "(Cards shown are sorted by rarity)" in gold and the sort is the game's (status last, then rarity, then name); the
  pile name is LIGHT_YELLOW. Already matched: top bar (SALMON HP, gold red / green while counting, CREAM floor, white
  name, LIGHT_GRAY title), damage numbers, potion Drink / Throw (CREAM, GRAY when unusable), View Upgrade (GOLD).
- Kept different on purpose: the pile view title adds the card count; the "Turn N" label on the top bar is ours.
- Not yet audited: card faces (title / type / cost colours), map legend, combat feed, victory / potion reward text.
- Block outline is drawn additively (renderBlockOutline's `setBlendFunction(770, 1)`); drawn normally its dark
  inside covered the blue health bar, which then looked empty.
- The bottom screen's band holds the relic bar (moved from under the top screen's bar), right of the potions, behind a
  7 px gap and a groove so relics don't read as potion slots. The incoming-damage strip that sat there is gone.
- Map Legend: icons packed from their own art (cropped, 13 px) and drawn 1:1; rows 14 px apart from y 81, the title
  10 units higher, so the last row ends above the scroll's roll. The game's 58-unit spacing (13 px) ran them together.
- Return ribbon sits 34 px lower than the game's place, so it covers less of the pile grid.
- Power icons draw over the monster's intent (depth 0.68-0.69, intent 0.66-0.67).
- Enemy inspect (the game's mouse hover: AbstractMonster.renderName / renderTip), `docs/evidence/ui_enemy_inspect.png`:
  Y enters it on the first living enemy, D-pad or L / R steps, B / Y / a touch leaves; it works on the enemy's turn too.
  The enemy gets the reticle and its name under its health bar, over the power row (renderName: hoverTimer, alpha
  2 x t, DARK_GRAY -> CREAM, an 8 game px drop, MOVE_NAME_BG at half alpha opening 1.5x -> 2x wide, widened to fit our
  font; the last one fades out). The tips (intent first, while the intent shows, then one per power) sit right of it,
  or left past TIP_X_THRESHOLD, clear of the name. Text is the
  game's: `updateIntentTip` from ui.json AbstractMonster, each power's `updateDescription` from powers.json (generated
  into `sprites.gen.h`). Relic variants of Vulnerable / Weak numbers wait for those relics. The dev perf overlay
  moved from Y to ZL.
- Band icons (TopPanel's angles, angleLerpSnap 12/s): deck and map rock (sin 4/s x 15 degrees) while their view is
  open, lean when focused (deck 15, map 10, settings -90) with a 25% additive copy, and rest at 0 / -5 / 0. The views
  still cover the band (a try at drawing the band over them was reverted), so the rocking only shows as a view
  opens and closes.

## Energy orb effects, enemy attack motions and VFX, combat pacing (2026-12-19)

- Energy orb: the layers turn the game's way (citro2d angles are clockwise, so libGDX degrees are negated).
  RefreshEnergyEffect runs on every energy gain and at each turn start: a white ring grows from the orb (alpha 0.75,
  0.4 s), the number pops at 2x, and both flash layers are drawn additively at opposite angles.
- Motions are display-only actions in the core. `animateAction` (AnimateSlowAttack / FastAttack / Hop / Shake) and
  `vfxAction` log events; the UI plays them and waits out the action's duration. Damage actions carry an
  `AttackEffect` that logs an `AttackFx` event before the hit. None of these touch game state or RNG: goldens, soaks
  and stepped-vs-settled are unchanged.
- Each Act 1 monster queues the motion, effect and VFX its takeTurn uses in the game:
  - Cultist and the Slavers slash, the slimes and Nob blunt.
  - Jaw Worm: Chomp bites (BiteEffect), Thrash hops.
  - Spike Slime S: fast attack. Large slimes shake before splitting.
  - Sentry: the beam (border flash plus two lasers) and the Bolt shock wave.
  - Red Slaver: Entangle net. Defensive Louse: web. Looter: smoke bomb. Gremlin Wizard: fire, tinting the target red.
- The UI moves creatures by AbstractCreature's animX / animY curves (slow attack exp10In then fade, fast attack exp5In,
  hop vY 300, shake ±8 at 150 px/s, stagger 20 px over 0.3 s on any hit). The hitbox follows them, as in the game:
  health bar, intent and effects move with the creature. Bar widths use the resting positions. This replaces the old
  generic lunge.
- Player: attack cards play the fast attack animation (useCard). Strike flashes SLASH_DIAGONAL, Bash BLUNT_HEAVY (with a
  random turn). Fire Potion hits with FIRE. Explosive Potion blasts each enemy (smoke puff and embers), waits 0.5 s,
  then deals its damage, as in the game. Only Strike and Bash exist as card code yet. Each new attack card should pass
  its game AttackEffect to `damageAction`.
- Pacing follows the game's monster loop:
  - Each monster's move holds 1.5 s for IntentFlashAction (normal speed, not fast mode) before its actions.
  - A 1.5 s WaitAction follows the last monster, before the player's turn.
  - Enemy turns used to take about 0.3 s per move.
- Effects are approximations at the top screen's scale, with fewer particles where the game spawns many (the
  explosion's embers are additive dots). Sounds are not played.
- Evidence: docs/evidence/ui_enemy_attack.png (Cultist Dark Strike: lunge, horizontal slash on the Ironclad, Blocked),
  docs/evidence/ui_jaw_worm_bite.png (Chomp).

## Screen shake, hit particles, block shield (2026-12-19)

- ScreenShake: the game resizes its viewport by x = cos(ms / 0.3 degrees) * fade(0.1 -> intensity) for 0.3 s. On
  the 3DS the top screen's view matrix copies that. A wider viewport shifts the scene right by x/2; a narrower one
  shrinks it about the centre. Only the top screen shakes, because the bottom screen is the touch HUD. The view is
  reset before the bottom screen. Triggers:
  - StrikeEffect on any hit that deals damage: LOW 20 under 5, MED 50 under 20, HIGH 100 above.
  - decrementBlock when block absorbs part of a hit: MED 50.
- Hit particles are drawn at the hitbox centre:
  - A hit that deals damage throws 18 red / orange DamageImpactLineEffect streaks (speed 20-40 px a frame, losing 1 a
    frame, shrinking over 0.5 s). It also throws 5 goldenrod DamageImpactCurvyEffect curls (additive, waving, with a
    fading 8-step trail).
  - A hit that leaves block standing throws 18 light grey / cyan BlockImpactLineEffect streaks.
- GainBlockAction: every block gain drops the SHIELD flash onto the creature (80 px fall, exp10In, 0.6 s).
- Not done: the game's screen-shake setting (shake is always on), and BlockedNumberEffect, which needs SHOW_DMG_BLOCK,
  off by default.
- Evidence: docs/evidence/ui_hit_fx.png. Top: Strike streaks on the Jaw Worm, then the bite on the Ironclad with its
  hit streaks. Bottom: Defend's shield dropping onto the Ironclad. In the capture the scene shifted 6 px and 2 px just
  after hits.

## Combat rewards, card reward, run state (2026-12-19)

- Run state (proto.cpp `RunState`): HP, max HP, gold, the deck, cardRng / treasureRng (seeded once a run, as the game
  does) and the card blizzard counter carry from fight to fight. Defeat starts a new run.
- Card rewards (src/core/rewards.*): getRewardCards with the game's draw order. That means the rarity roll plus
  blizzard, re-picks on duplicates, and the upgrade roll drawn even in Act 1. Gold: monster 10-20 (no draw if a
  monster escaped), elite 25-35, boss 100 +/- 5 on miscRng. Pools are in CardLibrary's HashMap iteration order:
  gen_cards.py models java.util.HashMap and writes `kCardLibraryOrder`. This was checked against a real JVM for all
  370 ids. `make test` replays 300 seeds draw by draw.
- Screens: CombatRewardScreen (DynamicBanner, black fade to 0.85, sheet and plates with glow, flash, press and
  reticle, ProceedButton sliding in with its wavy outline) and CardRewardScreen (three cards gliding out at 0.75
  scale, popping when focused, Skip, the picked card flying to the deck as a soul). The timings are the decompile's
  constants; see the comments in proto.cpp.
- Not done: elite relic rewards, potion sparkles and the light outline on reward potions, the tip line (no tips
  localization found), sounds, and card unlocks (done since: "Unlocks" below). Reward cards other than Strike,
  Defend and Bash have no ported effects yet.

## Text fitting (2026-12-19)

The fonts are the smallest that read on the 3DS (9 px Kreon on a 72 px card), so they are larger relative to the
card than the game's. Nothing is scaled below 90% of a baked size. `make dev=1 textaudit=1` measures every Ironclad
card (plain and upgraded) at 72 / 96 / 150 px, plus every reward label, and lists the misfits.

- Titles: the game's box in the regular title font, then the banner's flat body (76%). After that one size down out
  to the banner's ends (84%), then a squeeze to 90%. If it still doesn't fit, the title is cut with "...". That
  happens only on 72 px resting cards (Perfected Strike, Blood for Blood, ...); focused and inspected cards show it
  whole.
- Rules: the game's box and spacing, then the full text panel, then tighter spacing, then the panel reaching over the
  type plate. On a 72 px card whose text still overflows, the lines that fit at normal spacing are kept and the last
  one ends in "..." (4 lines). Focus (96 px) or the inspect view show the whole text.
- Result: 0 misfits at 96 and 150 px, 0 label misfits; 44 cut faces at 72 px.
- Reward plates are drawn 15% wider than the game's (139 -> 160 px, inside the 184 px sheet), with the icon and text
  at the game's offsets from the left. That gives every label one line in Kreon 12, or Bold 11 for the long ones.
  The fallback, two lines broken at the most balanced space, is no longer needed by any label.
- Top screen in the reward list (redesigned 2026-12-19): it no longer repeats the touch screen's plates, which
  already list the rewards. Three bands on one centre line, over the black screen: the banner; the focused reward
  (its 48 px icon on a faint gold halo, its name in GOLD in Kreon Bold 19 under it, then one quiet cream line saying
  what claiming does); and the button line, at 70% so it reads as a footnote. The reward rises 8 px and fades in on
  each new focus. The line reads "Brings your gold to N" (N in green), "Choose 1 of 3 cards, or skip", the potion's
  text (plus "No free potion slot" in red when the belt is full), or, with Proceed focused (red chevrons in the
  icon's place), how many rewards would be left behind. Earlier versions with a before/after box and a strip of
  reward icons were dropped as cluttered. Evidence: docs/evidence/reward_top_screen.png.
- The top bar is drawn again above the black screen on the reward list (the game draws TopPanel over it), so the gold
  counts up as it is claimed. The "Turn N" label is hidden there. The card reward doesn't redraw it, because its
  full-size card reaches over the bar.
- The reward banner is drawn with `soft()`: its half-clear edges wrote depth, which cut the halo drawn after it and
  left a black box behind the label.
- Proceed labels: Bold 14, or 11 if wider than the ribbon's body. No SELECT icon under the ribbon (the top screen's
  button line already names it).
- Evidence: docs/evidence/ui_text_audit.png (the audit, with the worst faces drawn at 72 and 96 px),
  reward_list.png, reward_flow.png (the whole flow: win, Loot! banner, gold claimed, card reward, a card taken, Proceed,
  the next fight with gold 119 and an 11-card deck).

- Bosses: the profile keeps which act bosses were met (BOSS.<KEY>), and an act gives the ones not met first, as in the original (since 2026-12-22).

## Unlocks (2026-12-22)
- As in the original: a run's score fills the character's bar on the death screen, five levels of three cards or three
  relics each; the Silent after any run, the Defect and the Watcher by the original's rules. Locked cards and relics
  stay out of every pool. Rules: `src/core/unlocks.*`; screens: `src/ui/unlock.inl`; the profile: `prefs.txt`.
- A profile from before this (a finished or a saved run) keeps all four characters and counts every boss as met; its
  card and relic progress starts at level 0. A run saved before this keeps every card and relic (`all_unlocked`).
- Port addition: Unlock everything, in the hidden dev menu (L + R + START) on the main menu only. It applies to runs begun with it on, and turning
  it off brings the profile's own progress back.
- The progress is saved when the death screen opens, not after the bar has filled, so quitting there loses nothing.
- Not ported: the seen / unseen marks on cards and relics.

## PC mods (src/modding, tools/modconv)
- A mod's Java bytecode is translated on the PC into a small instruction set (`ops.def`) and run by an interpreter (`vm.cpp`); `natives.cpp` holds the game methods and fields it may use, and the converter reads that file to know what exists. Nothing missing is skipped silently: the card or relic is left out and `report.txt` says why.
- The game's own actions and powers the port has under no Java name (ModifyDamageAction, BufferPower ...) are taken in with the mod, from the user's own jar.
- The card and relic tables are pointers, replaced when mods load; a mod turned off stays in the tables (old runs still read) and out of the pools.
- A relic's own fields last the run, a card's the fight, as the PC's objects do (neither is in a save).
- Saves are named after the set of mods that are on. No achievements with mods, as on the PC.
- A mod made only of patches (MintySpire) has nothing to convert: its features are written in the port (src/ui/minty.inl, `modui::minty(M_...)`), and its converted folder only switches them on and brings its texts and pictures (tools/modconv/builtin.py). `plays()` is false for it: the normal saves, and achievements.
- Left out of MintySpire: the dab, the Hide button, the color picker, the mini map's icon size, and its metrics (they send data). Its turn counter is in the port's top bar already.
- BaseMod: its hooks, custom variables, card modifiers, potions, keywords, `CustomSavable` and the starting deck and relic edits are written natively (`src/modding/basemod.cpp`), checked against BaseMod's own classes; the library itself is never converted.
- Ragdoll Physics (`src/spine/ragdoll.h`, `src/ui/ragdoll.inl`): the mod's own constants and lists. The parts of a broken body start exactly where they were drawn (the PC snaps them a little). Quick despawn and a 6 s limit keep the loot from waiting.
- SuperFastMode: whole undrawn steps per drawn frame (`pace::extra`), in fights only, so nothing depends on a scaled delta. `ease::follow` is every glide that chases a target per frame; "instant" makes it jump.

## Updates and the workshop (src/net, src/update)
- **Code-only update**: the program without the game's texts, as an update title (0004000E) over the player's full build. At the start it puts the texts back from the base's `romfs:/words.bin`, found by hash (`src/update/ownwords.cpp`). `layout()` in tools/words.py is a hash of the sheets' indexes: an update with another layout is not offered, a new full build is asked for. Raise `ART` when an update needs new romfs files.
- **Signed**: `sts3ds-update.txt` and the workshop's `index.txt` end with an RSA-2048 signature, the files are checked by SHA-256. The private key `release-key.pem` is in no repository; without it no update or workshop change is accepted by games already out there.
- **Releasing**: raise `VERSION` in the Makefile, write its changes in `src/net/changes.h`, `make dev=0 cia update`, `tools/release_update.py`, then a GitHub release tagged `v<VERSION>`, marked latest, with both files of `build/release/`. The game reads `releases/latest`.
- **Workshop**: `*.stsmod` from `convert.py --share` hold nothing of the game; the console lays the game's card frames (`romfs:/frames.bin`) round the mod's pictures as it installs. `tools/workshop.py <repo>` checks and signs.
- **The updater's screen** (`src/ui/updateui.inl`): an update is an upgrade, so it is shown as the campfire shows one: a common card with this version, a rare one with a "+" and the new one, each with its change log, the upgrade arrows between. The new card fills the old from its foot, a hammer strike each eighth, `UpgradeShineEffect` at the end. The cards are `frames.bin`'s pieces round the title's painting, loaded while it is open. Dev `upd=1` plays a made-up one (2: needs a full build, 3: breaks off).
