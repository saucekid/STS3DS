# Testing

1. `make test`: host tests of `src/core`.
2. **Golden values come from the original game.** `tools/gen_golden_random.sh` compiles `tools/java/DumpRandom.java`
   against the user's `desktop-1.0.jar` (extract it from the release archive into `local/jar`, git-ignored; `bsdtar` from
   the devkitPro MSYS2 reads the .rar) and writes `tests/host/golden_random.txt` (git-ignored). `make test` replays it
   through `src/core/jrandom.*`. Status: 1,521 values over 9 seeds match exactly. The test skips if the file is absent.
3. **Map generation** (`src/core/mapgen.*`): `tools/gen_golden_map.sh` runs the original `MapGenerator` and
   `RoomTypeAssigner` (plus the short orchestration from `AbstractDungeon.generateMap`, with the room classes' UI-string
   lookups stubbed) over 200 seeds x 3 acts x ascension 0/5 and writes `tests/host/golden_map.txt`. Status: all 1,200
   maps match, node by node: edges, room types, parent counts, emerald-key elite, RNG counter and next draw.
   Not covered: the Uncertain Future / Elite Swarm mods, act 4's fixed map, `passesDonutCheck` (not called by the game).
4. **Combat** (`src/core/combat.*`): rule tests written from the decompile (damage and block maths in priority order,
   upgrades, Jaw Worm opening and Chomp, Vulnerable countdown, Cultist hitting 6/9/12, block absorbing, Curl Up firing once,
   monsterHpRng draw order for louses, Slimed created/played/exhausted, Acid Slime S alternating without rolls, encounter
   determinism), a soak of 400 random-play fights over the Act 1 weak pool (random living targets, ascension 0-20); for the
   strong pool: miscRng/monsterHpRng draw counts for every encounter, Large Slime splitting into two medium slimes with its
   HP, Looter stealing 15 gold a hit and escaping, Angry, Spore Cloud (not on the last death), Red Slaver's Entangle, and a
   500-fight strong-pool soak; for the elites: Nob's Bellow then Anger on Skills only, Lagavulin sleeping three turns
   (aiRng draws only after the first two) or stunned by a hit, losing Metallicize and Siphon Soul at -1/-1, Sentries'
   slot-based openings with Artifact and Dazed, a 300-fight elite soak, and the animation events (Lagavulin wake, hit
   once awake, attack, drain; Ironclad Hit at x0.6 only through block); and a soak of 400
   random-play fights (Jaw Worm, Cultist, hard Jaw Worm, ascension 0-20): every fight ends, cards are conserved, nothing
   goes negative; and 60 fights over both pools played in stepped mode (`advance()`, as the UI does) end exactly as in instant mode. Not diffed against the original (see decisions.md, "Not possible headless").
4b. **Relics and room rolls** (`src/core/relic.*`, `src/core/rooms.*`, `src/content/relics.cpp`): `tools/gen_relics.py`
   (part of `make gen`) reads `RelicLibrary.initialize`'s order and each relic class's id, tier, art, landing sound and
   description expression into `src/content/relics.gen.cpp` and `build/gen/relics.txt` (both git-ignored).
   `tools/gen_golden_relics.sh` runs `tools/java/DumpRelics.java` with the real `java.util.HashMap`, `Collections.shuffle`
   and the game's Random: the Ironclad's five relic pools after `initializeRelicList` and 30 `returnRandomRelicTier`
   rolls, over 10 seeds (`tests/host/golden_relics.txt`). `tools/gen_golden_rooms.sh` runs `tools/java/DumpRooms.java`:
   60 `EventHelper.roll` results in a row (its ramping float chances, a shop left behind) and 40 chests
   (`getRandomChest`, `randomizeReward`, the gold), over 12 seeds (`tests/host/golden_rooms.txt`). Status: all match,
   RNG counters included. Unit checks: String.hashCode, front / back draws and the fallback chain to Circlet, every
   `canSpawn` rule kind, the battle-start hooks (Anchor, Vajra, Oddly Smooth Stone), Burning Blood, Strawberry.
   `make test` prints how many of the Ironclad's relics have their effects ported.
5. **Spine** (`src/spine`, `tests/host/test_spine.cpp`, part of `make test`): `tools/gen_golden_spine.sh` runs the game's
   own Spine runtime from the jar headless (texture-less atlas regions) over every creature's looping animation and
   writes the world vertices and texture coordinates of each drawn attachment (`local/golden/spine.txt`, git-ignored).
   Status: 1,152 samples, 195,112 vertices; worst 1.324 units (the stateful-player case in decisions.md), UVs within
   0.00001. Six crossfade scenarios (DumpSpine scripts: set / queue / mix / entry time scale at given frames, 60 fps;
   Lagavulin wake, attack and hit; Sentry attack and hit; Ironclad Hit twice; louse curl and rear; Jaw Worm chomp and
   tailslam; Fungi Beast attack and hit) replay through `spine::AnimationState`: worst 0.089 units. `--verbose` prints
   both players' track state (entry, time, mix time, previous) per sample next to each other. Skipped when the golden file is absent. `build/host/spine_dump.exe` + `tools/spine_pose.py` render host
   previews of any pose.
6. **UI** (Azahar, `make first_fight=N autoplay=1`, `tools/azahar_shot.ps1 -Series`): compared with the game's Steam
   screenshots (top bar, HP bars, orb, End Turn, piles, card faces) and, for animations, the decompile's constants (see
   decisions.md). Checked on device: Battle Start sliding to Player Turn + "1st turn" (Azahar: BattleStartEffect's crossed swords fading in and leaving with "Battle Start", the strip in Exordium's fadeColor / 2, intents only once "Player Turn" slides in; the boss variant, forced for one capture, flies the swords in spinning: `ui_battle_start_swords.png`, `ui_battle_start_boss_swords.png`), cards flying in from the draw pile,
   the focused card popping with neighbours pushed, played card leaving up / rising / shrinking away, damage number
   arc and red-to-white shrink, orange health trail holding then catching up, block shield swinging in, Enemy Turn
   banner and button label, crowded fights (4 gremlins: HP numbers moved under the narrow bars). Captures slow the
   emulator (2-5 frames between shots at 100 ms), so long effects need sparse series; a temporary on-screen probe of the
   banner state confirmed the 4 s timeline frame by frame. Also checked: the new top bar, the card glow on playable
   cards (a probe confirmed glowing + live pulses), intents fading in at turn start, Ritual's green text with the icon
   flash at the Cultist and on its power bar, and the block break tumbling away at turn start. Targeting arrow:
   `make aimdemo=1` drives a scripted stylus (the emulator capture cannot touch), checked on the Cultist and two lice:
   white arrow off target, red with reticle and the held card's damage on target, the hand closing up around it.
   The real touch handler (tap / drag / release) needs a stylus: check on device or by clicking in Azahar.
   `docs/evidence/ui_anim_*.png`, `ui_fonts_*.png`, `ui_topbar_card_glow.png`, `ui_intents_fade_in.png`,
   `ui_targeting_arrow.png`, `ui_bottom_screen_prompts.png`, `ui_card_text.png` (Kreon card text, gold keywords,
   wrapping inside the body panel), `ui_enemy_turn_feed.png` (`make dev=1 autoplay=1
   first_fight=4`: the red-tinted backdrop and the feed row of the acting enemy), `ui_inspect_view.png` (`make dev=1 inspectdemo=1 first_fight=2`: the inspect view
   opens, View Upgrade ticks, then it steps to the previous card).
7. Later: differential fights (same seed + card plays through the original and `src/core`), per-card golden tests,
   emulator autotests with screenshots under `docs/evidence/`.
- Potions: `make dev=1 potiondemo=1 first_fight=4` fills the belt (Fire, Block, Explosive); checked throw, drink,
  the pop-up and its tip. `make test` covers the potion effects and the drop chance. Souls and pile particles:
  `make dev=1 autoplay=1 first_fight=4` with `-Series 16 -SeriesMs 50` shows the played card's arc across the gap and
  the end-of-turn hand swirling into the discard pile. Not captured: the shuffle souls, touch dragging on the map.
- Rewards: `make test` covers pool sizes and order, the rarity formula, a 300-seed draw-by-draw replay of
  getRewardCards, blizzard bounds and gold ranges. `make dev=1 rewarddemo=1` wins each fight at once and walks the
  screens (focus, claim gold, open the cards, View Upgrade, take one, Proceed). Capture it with
  `-Seconds 7 -Series 16 -SeriesMs 700`. Not captured: touch on the plates and cards (needs a stylus).
- Relics: `relicdemo=11 autoplay=1` (pulses, greyed used-up relics); `relicdemo=12 room=N` (4 shop, 5 chest, 3 rest: the
  room-entry flashes).
- Text boxes: `textaudit=1` also checks relic popups, rewards, potions and card tips, and writes the whole list to
  sdmc:/textaudit.txt. Nothing may be listed at 96 px and up except the deprecated card.
- Text: `make dev=1 textaudit=1` lists every card face and reward label that needed a squeeze or a cut, by size, and
  draws the worst cards at 72 / 96 px on the bottom screen.
- Map travel: a plain `make dev=1` boots into a run on the map: the 4 s intro (the boss, then exp10 down to the first
- Fight intro: after a pick, the fade-in shows "Battle Start" about 0.1 s in, with the energy at 3/3 straight away. Health bars pop in, the orb and piles slide in, and the 5 cards arrive 0.2 s apart from about 0.7 s. "Player Turn" and the intents follow at about 2 s. No seams show on the map paper at either join.
  floor), "Select a Starting Room" pulsing under the sheet, the middle first-floor room hovered for the D-pad. A (or
  `-Keys "a"` in `tools/azahar_shot.ps1`, with `-OutAfter x.png -AfterSeries N -SeriesMs 90` for frames after the key)
  picks it: MapCircleEffect's strokes close round the room, the wipe comes down both screens in fadeColor, then the
  0.8 s fade into the fight (floor 1). `make dev=1 rewarddemo=1 autoplay=1` walks rewards -> Proceed -> map (Return
  shown) -> pick, twice: on the second map the current room has its ring, its edges are dark and the rooms it leads to
  pulse; floor 2. Dev builds with a demo or `first_fight=N` still boot straight into a fight. Evidence:
  docs/evidence/map_intro_series.png, map_intro_tip.png, map_pick_wipe.png, map_second_trip.png. Not captured: the tap
  to pick (needs a stylus), the map sounds (Azahar's audio isn't recorded).
- Rest site: `make room=3` boots into it at half HP (`-Seconds 8` for the cloud to fill in); `make restdemo=1` hovers Rest at 2.5 s and uses it at 8 s (heal, Proceed); `make restdemo=2` uses Smith (grid select, a pick, Confirm, the upgraded card). Dev flags change -> proto.cpp rebuilds by itself.
- Whole run: `make walk=1` plays from boot by itself (`-Seconds 3 -Series 40 -SeriesMs 4000` reaches about floor 10).
- Boss: `make boss=1` boots on the last floor, picks the boss icon and autoplays the Slime Boss (the split comes at about 70 s); `make boss=2` does the same with The Guardian (the shift to Defensive Mode comes at about 40 s), `make boss=3` with Hexaghost. `make test` covers the three bosses' move cycles (the split, the mode shifts, the orbs and Burns) and the boss order (golden).
- Ironclad attacks: `make boss=1 cards=1` starts the boss fight with the Ironclad attacks that have their own effects and sounds (Carnage, Clash, Bludgeon, Heavy Blade, Hemokinesis, Feed, Searing Blow, Reaper, Iron Wave, Thunderclap, Whirlwind, Anger); `make test` checks every red attack. `make exhview=1` opens the exhaust pile view once it has cards.
- The Silent: `make boss=1 cls=1 cards=5` autoplays the Slime Boss as the Silent with her effect cards (Dagger Spray's
  and Dagger Throw's streaks, poison ticks, the discard pick, Shivs, Piercing Wail); `make test` checks every ported
  green card ("green cards ok"). `cards=6` gives her uncommons (Bouncing Flask, Flechettes, Blur, Choke, Well-Laid Plans...); `cards=7` a small deck
  of rares (Grand Finale's spotlight and petals, Adrenaline, Die Die Die). `relicdemo=10 potiondemo=6` adds her relics
  and potions (Shivs at the start, +4 Shivs, Tingsha and Tough Bandages on a discard, Poison Potion at +7).
- The Watcher: `make cards=12 cls=3` her stances; `autoplay=1 cards=13 cls=3` (Foresight, Swivel, Fasting, Omega, Wish) and
  `cards=14` (Judgment, Sanctity, Tantrum, Ragnarok, Devotion, Conjure Blade, Spirit Shield) play her second batch.
  `vfxdemo=1 cls=3` starts each of her effects 1.5 s apart, then inspects the player (stance and power tips).
  `potiondemo=7` her potions, `potiondemo=8` the Defect's, `homedemo=21` the Compendium's purple tab at 8 s. Host:
  purpleCardTests plays every card, relic and potion of hers ("purple cards ok").
- Mind Blast: `make cards=4 autoplay=1` starts a fight with a deck of six Mind Blasts and four Defends (the beam).
- Credits: `make homedemo=10` opens them from the menu; `homedemo=11` jumps near the end (the thank-you), `homedemo=12` to the Spanish names (accents) and presses A (the skip prompt).
- Boss deaths: `make boss=3 bosshp=1` (any boss) starts it at 1 HP: the intro, the kill, the death shake and the boss rewards in under 10 s.
- Unlocks: `make homedemo=4 unlockdemo=N` (1 cards then the Silent, 2 relics, 3 the last bundle, 4 a Silent win: cards
  then the Defect, 5 a Defect win: the Watcher). The run dies at 5 s with 700 points and the screens press on by
  themselves. One build does all: `sdmc:/unlockdemo.txt` and `sdmc:/homedemo.txt` override N (unlockdemo 0: no death;
  homedemo 21 / 22 end on a locked card / relic, 27 a locked character then the Ironclad's unlock lines). A fresh card
  needs `NO_FTUE=1` in prefs.txt, or the Tutorials question holds the run. Host: `unlockTests()`.
- Prismatic Shard: `make relicdemo=13 rewarddemo=1` (rewards of every colour); `make relicdemo=13 cards=16 autoplay=1
  first_fight=0` other classes' cards on the Ironclad (the one orb slot, Wrath, poison). Host: `prismaticTests()`.
- Soak: `make test` runs a short one. Longer, and with the memory checker: `tools/host_soak.cmd asan <sources>` (the
  Makefile's COMBAT_SRCS), then `tools/soak.sh asan 200 4000 <first seed> 5`, about 80 s. `runs` plays three acts with the
  class's deck, rewards, relics and potions (HP x3 by default, as the bot plays badly); `chaos` plays one fight with a
  random deck of every colour. A failure prints its class and seed; `test_soak chaos <class> 1 <seed>` replays it with
  every pile printed. The win rates compare builds and classes with this bot, they are not a person's.
- Many scenes from one build: `make devfile=1` reads `sdmc:/sts3ds_dev.txt`, a `key=value` a line: `act` 1-4, `cls` 0-3,
  `keys` (bits: 1 ruby, 2 emerald, 4 sapphire), `fight` (an encounter's key, with its spaces), `emerald` 1-4 (the burning
  elite's buff), `room` (M E R $ T ?: enters the first such room on the map), `enddemo` (1 the Spire Heart and the door, 2 the
  cutscene and victory, 3 the menu's door), `play=1` / `end=1` (plays / ends turns by itself), `hp` (the monsters'), `cont=1`
  (continues the save), `home=1` (the main menu), `settings` (1 in a run, 2 as from the menu, 3 / 4 its popups), `toast=N`
  (achievement popups from the Nth on), `press` (buttons from 4 s in, one each `pressms`: A B X Y L R, U D < > the D-pad,
  S Start, `.` waits). `make act=N`, `keys=N`, `emerald=N` and `enddemo=N` also work on their own.
- Act 4: `endingTests()` in `make test`; the soak's runs go through it.
- Run History: `historyTests()` (the floor notes, the file, a torn block). On screen: `home=1` with a
  `sdmc:/3ds/sts3ds/history.txt` (core/runhistory.cpp has the format), Statistics unlocked in prefs.txt; Run History is Statistics' second
  panel (`press=DA..>A` with no save, `DDA..>A` with one; `<A` for Character Stats).

## Mods
`bash tools/modconv/testmod/build.sh && python tools/modconv/convert.py build/mods/ExampleMod.jar`, then `make test`: each card and relic of the example mod against what its Java says, 300 fights at random, 20,000 damaged files.
MintySpire: seen in the emulator only, scene by scene (dev `fight=`, `room=`, `relics=`, `deck=`); `mintyspire.<option>=0|1` in `mods.txt` sets an option.
