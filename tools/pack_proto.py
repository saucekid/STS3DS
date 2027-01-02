"""Prototype asset packer: the user's extracted game -> small 3DS sprite sheets (romfs/gfx/*.t3x) via tex3ds.
   python -I tools/pack_proto.py <sts-assets> <romfs> <build dir> <gen header>
Pieces: top-screen combat scene (400x240), the Act 1 creatures' Spine skeletons (romfs/spine: json, repacked atlas, texture),
Ironclad starter cards composed from
the game's own frame layers (bg + portrait + frame + banner + orb), at hand size and inspect size. Output is derived from the
game: git-ignored, never published. Needs pillow + numpy (tools/requirements.txt)."""
import os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
try:
    import numpy as np
    from PIL import Image, ImageFilter
except ImportError as e:
    sys.exit("%s. To only make the game's files, use STS3DS-Builder.exe from the releases page: nothing to install.\n"
             "To build from source: python -m venv tools/.venv && tools/.venv/Scripts/pip install -r tools/requirements.txt" % e)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import spine_pose as sp

TEX3DS = os.environ.get("TEX3DS", "C:/devkitPro/tools/bin/tex3ds.exe")
# The conversions run eight at a time beside the drawing; main's end waits for them all and raises the first failure.
# Each call's inputs must be its own files (the characters' shared char.t3s is converted in line instead).
_pool, _jobs = ThreadPoolExecutor(8), []
# Beside each sheet a copy for the consoles with 64 MB (an Old 3DS: src/gfx/lowmem.cpp), at romfs/low/<the same path>: the
# same picture and places as ETC1A4, a quarter of the size. Not the fonts and the acts' rooms, which keep their own there.
def convert(args, cwd):
    out = args[args.index("-o") + 1].replace("\\", "/"); at = out.rfind("/romfs/")
    if at < 0 or os.path.basename(out).startswith("fonts") or os.path.basename(out) in ("scene.t3x", "city.t3x", "beyond.t3x", "sprites.t3x"):
        subprocess.check_call(args, cwd=cwd); return
    low = out[:at] + "/romfs/low/" + out[at + 7:]; png = out[:at] + "/build/low/" + out[at + 7:-4].replace("/", "_") + ".png"
    os.makedirs(os.path.dirname(low), exist_ok=True); os.makedirs(os.path.dirname(png), exist_ok=True)
    subprocess.check_call(args + ["-p", png], cwd=cwd)                  # the finished sheet as a picture
    im = np.asarray(Image.open(png).convert("RGBA")).astype("f4")
    if "/spine/" not in out:                                            # (premultiplied: black outside is right)
        rgb, known = im[..., :3] * (im[..., 3:] > 0), (im[..., 3] > 0).astype("f4")
        for _ in range(6):                                              # a block's colours are shared: the art's run on past its edges
            if known.all(): break
            p, k = np.pad(rgb, ((1, 1), (1, 1), (0, 0))), np.pad(known, 1)
            s = sum(np.roll(p, d, (0, 1)) for d in ((0, 1), (0, -1), (1, 0), (-1, 0)))[1:-1, 1:-1]
            n = sum(np.roll(k, d, (0, 1)) for d in ((0, 1), (0, -1), (1, 0), (-1, 0)))[1:-1, 1:-1]
            new = (known == 0) & (n > 0); rgb[new] = s[new] / n[new][:, None]; known[new] = 1
        im = np.dstack([rgb, im[..., 3]])
    Image.fromarray(np.clip(im, 0, 255).astype("u1"), "RGBA").save(png)
    subprocess.check_call([TEX3DS, "-f", "etc1a4", "-q", "high", "-z", "auto", "-o", low, png])
    a, b = open(out, "rb").read(), open(low, "rb").read()               # its own header and places, the new texels
    na, nb = a[0] | a[1] << 8, b[0] | b[1] << 8
    assert a[2] == b[2] and b[3] == 13, "%s: %r %r" % (out, a[:5], b[:5])
    open(low, "wb").write(a[:3] + b[3:5] + a[5:5 + 12 * na] + b[5 + 12 * nb:])
def tex3ds(args, cwd=None):
    # A clear pixel round every sprite of a sheet: turned, stretched or smoothed, one drew slivers of its neighbours along
    # its edges (dotted lines circling Hexaghost). Not the map (it would double in size), the fonts and the cards' art:
    # drawn straight, unsmoothed. (tex3ds 2.3's short -b is broken.)
    if "-i" in args:
        sheet = args[args.index("-i") + 1].replace("\\", "/")
        if os.path.basename(sheet) not in ("map.t3s", "mapbg.t3s") and not os.path.basename(sheet).startswith("fonts") and "/cards" not in sheet: args = args + ["--border", "transparent"]
    _jobs.append(_pool.submit(convert, args, cwd))
def tex3ds_wait():
    for j in _jobs: j.result()

def canvas_layer(pages, base, name, size=512):
    """an atlas region placed on its original-size canvas (libGDX offsets are measured from the bottom)"""
    img, r = sp.region_image(pages, base, name)
    ow, oh = r.get("orig", r["size"]); ox, oy = r.get("offset", (0, 0)); w, h = r["size"]
    out = Image.new("RGBA", (ow, oh), (0, 0, 0, 0)); out.paste(img, (ox, oh - oy - h)); return out

# libGDX colours (Color.SKY etc.) as 0-255 RGBA
_G = {"SKY": (135, 206, 235, 255), "WHITE": (255, 255, 255, 255), "LIGHT_GRAY": (191, 191, 191, 255), "CLEAR": (0, 0, 0, 0),
      "GOLD": (255, 215, 0, 255), "ORANGE": (255, 165, 0, 255), "RED": (255, 0, 0, 255), "CHARTREUSE": (127, 255, 0, 255),
      "DARK_GRAY": (64, 64, 64, 255), "CORAL": (255, 127, 80, 255), "CYAN": (0, 255, 255, 255), "VIOLET": (238, 130, 238, 255),
      "MAROON": (176, 48, 96, 255), "BLACK": (0, 0, 0, 255), "SCARLET": (255, 52, 28, 255), "LIME": (50, 205, 50, 255),
      "FOREST": (34, 139, 34, 255), "GRAY": (127, 127, 127, 255), "TEAL": (0, 127, 127, 255)}
RAINBOW = "rainbow"      # PotionEffect.RAINBOW: the liquid's colour cycles (packed white, tinted at draw time)
# potion id -> (PotionSize, liquid, hybrid, spots), from each potion's constructor and AbstractPotion.initializeColor
POTION_ART = {
    "BloodPotion": ("h", _G["WHITE"], _G["LIGHT_GRAY"], None),           # PotionColor.WHITE
    "Block Potion": ("s", _G["SKY"], None, None),                         # BLUE
    "Dexterity Potion": ("s", _G["CHARTREUSE"], None, None),              # GREEN
    "Energy Potion": ("bolt", _G["GOLD"], None, None),                    # ENERGY
    "Explosive Potion": ("h", _G["ORANGE"], None, None),                  # EXPLOSIVE
    "Fire Potion": ("sphere", _G["RED"], _G["ORANGE"], None),             # FIRE
    "Strength Potion": ("s", _G["DARK_GRAY"], None, _G["CORAL"]),         # STRENGTH
    "Swift Potion": ("h", (13, 66, 157, 255), None, _G["CYAN"]),          # SWIFT
    "Weak Potion": ("h", _G["VIOLET"], _G["MAROON"], None),               # WEAK
    "FearPotion": ("h", _G["BLACK"], _G["SCARLET"], None),                # FEAR
    "Ancient Potion": ("fairy", _G["GOLD"], _G["CYAN"], None),            # ANCIENT
    "CultistPotion": ("moon", (40, 83, 188, 255), (28, 44, 96, 255), None),   # new Color(0x2853bcff), new Color(0x1c2c60ff)
    "Fruit Juice": ("heart", _G["ORANGE"], _G["LIME"], None),             # FRUIT
    "HeartOfIron": ("heart", (13, 66, 157, 255), None, _G["CYAN"]),       # SWIFT
    "ElixirPotion": ("t", _G["WHITE"], _G["LIGHT_GRAY"], None),          # WHITE
    "AttackPotion": ("card", _G["RED"], _G["ORANGE"], None),              # FIRE
    "SkillPotion": ("card", _G["CHARTREUSE"], None, None),                # GREEN
    "PowerPotion": ("card", _G["SKY"], None, None),                       # BLUE
    "ColorlessPotion": ("card", _G["WHITE"], _G["LIGHT_GRAY"], None),     # WHITE
    "SteroidPotion": ("fairy", _G["DARK_GRAY"], _G["CORAL"], None),       # STEROID
    "SpeedPotion": ("bolt", _G["FOREST"], _G["CHARTREUSE"], None),        # SKILL
    "BlessingOfTheForge": ("anvil", _G["RED"], _G["ORANGE"], None),       # FIRE
    "Regen Potion": ("heart", _G["WHITE"], _G["LIGHT_GRAY"], None),       # WHITE
    "LiquidBronze": ("spiky", (226, 184, 33, 255), (24, 188, 192, 255), None),                              # new Color(-491249153), new Color(415023359)
    "GamblersBrew": ("s", _G["GRAY"], _G["DARK_GRAY"], None),             # SMOKE
    "EssenceOfSteel": ("anvil", _G["TEAL"], None, None),                  # Color.TEAL
    "DuplicationPotion": ("card", RAINBOW, None, None),                   # PotionEffect.RAINBOW
    "DistilledChaos": ("t", RAINBOW, None, None),                         # RAINBOW
    "LiquidMemories": ("eye", (13, 116, 187, 255), (23, 48, 149, 255), None),                              # new Color(225754111), new Color(389060095)
    "SneckoOil": ("snecko", (127, 255, 0, 255), (239, 200, 81, 255), None),                                # SNECKO: GREEN_TEXT_COLOR, GOLD_COLOR
    "FairyPotion": ("fairy", _G["CLEAR"], None, _G["WHITE"]),             # FAIRY
    "SmokeBomb": ("sphere", _G["GRAY"], _G["DARK_GRAY"], None),           # SMOKE
    "EntropicBrew": ("m", RAINBOW, None, None),                           # RAINBOW
    "Poison Potion": ("m", _G["LIME"], None, _G["FOREST"]),               # POISON
    "CunningPotion": ("spiky", _G["GRAY"], _G["DARK_GRAY"], None),        # Color.GRAY, Color.DARK_GRAY
    "GhostInAJar": ("ghost", _G["WHITE"], _G["LIGHT_GRAY"], None),        # WHITE
    "FocusPotion": ("s", (13, 66, 157, 255), None, _G["CYAN"]),           # SWIFT
    "PotionOfCapacity": ("sphere", _G["SKY"], None, None),                # BLUE
    "EssenceOfDarkness": ("moon", _G["GRAY"], _G["DARK_GRAY"], None),     # SMOKE
    "BottledMiracle": ("bottle", _G["GOLD"], None, None),                 # ENERGY
    "StancePotion": ("sphere", _G["VIOLET"], _G["MAROON"], None),         # WEAK
    "Ambrosia": ("eye", _G["VIOLET"], _G["MAROON"], None),                # WEAK
}
# the potion's description, as its initializeData builds it from DESCRIPTIONS: a printf template around the potency
# (%d, maybe twice), and a second one for a potency other than 1 (Sacred Bark) where the text changes
def potion_desc(pid, d):
    if pid in ("AttackPotion", "SkillPotion", "PowerPotion", "ColorlessPotion", "DuplicationPotion"): return d[0], d[1]
    if pid == "LiquidMemories": return d[0], d[1] + "%d" + d[2]
    if pid in ("SteroidPotion", "SpeedPotion"): return d[0] + "%d" + d[1] + "%d" + d[2], None
    if pid in ("ElixirPotion", "BlessingOfTheForge", "GamblersBrew", "SmokeBomb", "EntropicBrew", "StancePotion", "Ambrosia"): return d[0], None
    parts = d[1:3] if d[0] == "" else d[0:2]                              # Swift Potion: [1] + potency + [2]
    return parts[0] + "%d" + parts[1], None

kTop = 400 / 1920

def card_file(cid):
    """romfs/cards/<this>.t3x: the card id with anything but letters and digits as '_' (proto.cpp cardFile matches)"""
    return "".join(ch if ch.isalnum() else "_" for ch in cid)

def card_size(full, w, h):
    """A composed card at w x h. Its frame's edge lands mid-pixel at hand size, a row 20-40% opaque whose coverage
    follows the art's uneven rim: the glow behind it showed through in dashes. The alpha ramp is steepened (port-only)
    so a partly covered edge pixel is solid and the clear margin stays clear."""
    img = full.resize((w, h), Image.LANCZOS)
    r, g, b, a = img.split()
    a = a.point(lambda v: 0 if v < 12 else min(255, int((v - 12) * 255 / 60)))
    return Image.merge("RGBA", (r, g, b, a))

def compose_card(assets, rec, locked=False, portrait=None):
    """portrait: a 250x190 picture of its own (tools/modconv), not one of the game's
    locked: AbstractCard.isLocked, the type's images/cards/locked_*.png for a portrait and no cost orb"""
    cu_pages = sp.parse_atlas(os.path.join(assets, "cardui", "cardui.atlas")); cu = os.path.join(assets, "cardui")
    cd_pages = None if portrait else sp.parse_atlas(os.path.join(assets, "cards", "cards.atlas")); cd = os.path.join(assets, "cards")
    t, col, rar = rec["type"].lower(), rec["color"].lower(), rec["rarity"].lower()
    # AbstractCard.renderCardBg: statuses and curses use the skill frame; colourless is gray, curses black.
    if t in ("status", "curse"): t = "skill"
    shade = {"colorless": "gray", "curse": "black"}.get(col, col)
    bg = "bg_%s_%s" % (t, shade)
    tier = "common" if rar in ("basic", "common", "special", "curse") else rar
    layers = [("512/" + bg)]
    canvas = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
    def put(img, dy=0): canvas.alpha_composite(img, (0, dy))
    put(canvas_layer(cu_pages, cu, "512/" + bg))
    # AbstractCard's portrait: cards/cards.atlas, else oldCards/cards.atlas (jokePortrait), else "status/beta"
    try: por = portrait if portrait else Image.open(os.path.join(assets, "images", "cards", "locked_%s.png" % t)).convert("RGBA") if locked else sp.region_image(cd_pages, cd, rec["art"])[0]
    except KeyError:
        od = os.path.join(assets, "oldCards")
        try: por, _ = sp.region_image(sp.parse_atlas(os.path.join(od, "cards.atlas")), od, rec["art"])
        except KeyError: por, _ = sp.region_image(cd_pages, cd, "status/beta")
    canvas.alpha_composite(por, (256 - por.width // 2, 256 - 72 - por.height // 2))      # portrait: centred, 72 px above the middle
    put(canvas_layer(cu_pages, cu, "512/frame_%s_%s" % (t, tier)))
    put(canvas_layer(cu_pages, cu, "512/banner_" + tier))
    if rec["type"].lower() != "curse" and not locked:
        put(canvas_layer(cu_pages, cu, "512/card_%s_orb" % col))
    # the 300x420 card (106, 46) plus what sticks out of it: the cost orb (to x 87, y 29) and the banner's ends (94-418),
    # and 8 clear px all round so no ink (the colorless orb's tips) touches the sprite's edge, where filtering cuts it
    return canvas.crop((78, 20, 428, 474))

# Creature skeletons: romfs/spine/<name>.{json,atlas,t3x}. Names are the skeleton folders.
M = "images/monsters/theBottom/"
# The playable characters (src/core/character.cpp's rows with playable = true): PlayerClass id, the folder under
# images/characters (also the skeleton's name), the card colour, the energy orb's folder under topPanel and its
# energyXxxVFX, and orbs/orb.atlas's region for the [E] icon in card text. Each gets its own small sheet,
# gfx/char_<id>.t3x (spr::kChrExtra + i), loaded for the run's class.
# AchievementGrid's items in its order: key, NAMES / TEXT index, art (locked/ and unlocked/ in achievements.atlas), hidden
# ModHelper's modifiers and CustomModeScreen's own (id, icon in images/ui/run_mods: a CustomMod has none, so it borrows one)
RUN_MODS = [("Shiny", "shiny.png"), ("Allstar", "all_star.png"), ("Draft", "draft.png"), ("SealedDeck", "sealed_deck.png"),
            ("Insanity", "restless_journey.png"), ("Heirloom", "heirloom.png"), ("Specialized", "specialized.png"), ("Chimera", "chimera.png"),
            ("Cursed Run", "cursed_run.png"), ("Diverse", "diverse.png"), ("Red Cards", "red.png"), ("Green Cards", "green.png"),
            ("Blue Cards", "blue.png"), ("Purple Cards", "purple.png"), ("Colorless Cards", "colorless.png"), ("Time Dilation", "slow_start.png"),
            ("Vintage", "vintage.png"), ("Hoarder", "greed.png"), ("Flight", "flight.png"), ("Uncertain Future", "certain_future.png"),
            ("ControlledChaos", "controlled_chaos.png"), ("Elite Swarm", "elite_swarm.png"), ("Lethality", "lethal_enemies.png"),
            ("Night Terrors", "night_terrors.png"), ("Binary", "binary.png"), ("Midas", "midas.png"), ("Terminal", "tough_enemies.png"),
            ("DeadlyEvents", "deadly_events.png"), ("Endless", "endless.png"), ("The Ending", "endless.png"), ("Blight Chests", "endless.png"),
            ("Daily Mods", "endless.png"), ("Praise Snecko", "endless.png"), ("Inception", "endless.png"), ("My True Form", "endless.png"),
            ("One Hit Wonder", "endless.png"), ("Starter Deck", "endless.png")]
BLIGHTS = [("DeadlyEnemies", "spear.png"), ("ToughEnemies", "shield.png"), ("TimeMaze", "maze.png"), ("MimicInfestation", "mimic.png"),
           ("FullBelly", "muzzle.png"), ("GrotesqueTrophy", "trophy.png"), ("TwistingMind", "twist.png"), ("Accursed", "accursed.png"),
           ("Scatterbrain", "scatter.png"), ("BlightedDurian", "durian.png"), ("VoidEssence", "void.png"), ("GraspOfShadows", "hauntings.png"),
           ("MetallicRebirth", "ancient.png")]

ACH_ITEMS = [
    ("SHRUG_IT_OFF", 0, "shrugItOff", 0), ("PURITY", 1, "purity", 0), ("COME_AT_ME", 2, "comeAtMe", 0), ("THE_PACT", 3, "thePact", 0),
    ("ADRENALINE", 4, "adrenaline", 0), ("POWERFUL", 5, "powerful", 0), ("JAXXED", 6, "jaxxed", 0), ("IMPERVIOUS", 7, "impervious", 0),
    ("BARRICADED", 8, "barricaded", 0), ("CATALYST", 9, "catalyst", 0), ("PLAGUE", 10, "plague", 0), ("NINJA", 11, "ninja", 0),
    ("INFINITY", 12, "infinity", 0), ("FOCUSED", 35, "focused", 0), ("NEON", 36, "neon", 0), ("YOU_ARE_NOTHING", 13, "youAreNothing", 0),
    ("MINIMALIST", 31, "minimalist", 0), ("DONUT", 32, "donut", 0), ("PERFECT", 14, "perfect", 0), ("ONE_RELIC", 27, "onerelic", 0),
    ("SPEED_CLIMBER", 28, "speed", 0), ("COMMON_SENSE", 34, "commonSense", 0), ("LUCKY_DAY", 38, "luckyDay", 0), ("ASCEND_0", 29, "0", 0),
    ("ASCEND_10", 30, "10", 0), ("ASCEND_20", 40, "20", 0), ("TRANSIENT", 39, "transient", 0), ("GUARDIAN", 15, "guardian", 1),
    ("GHOST_GUARDIAN", 16, "ghostGuardian", 1), ("SLIME_BOSS", 17, "slimeBoss", 1), ("AUTOMATON", 18, "automaton", 1),
    ("COLLECTOR", 19, "collector", 1), ("CHAMP", 20, "champ", 1), ("CROW", 21, "awakenedOne", 1), ("SHAPES", 22, "shapes", 1),
    ("TIME_EATER", 23, "timeEater", 1), ("RUBY", 24, "ironclad", 0), ("EMERALD", 25, "silent", 0), ("SAPPHIRE", 33, "sapphire", 0),
    ("AMETHYST", 46, "amethyst", 0), ("RUBY_PLUS", 41, "rubyPlus", 1), ("EMERALD_PLUS", 42, "emeraldPlus", 1),
    ("SAPPHIRE_PLUS", 43, "sapphirePlus", 1), ("AMETHYST_PLUS", 47, "amethyst_plus", 1), ("THE_ENDING", 44, "theEnding", 1),
    ("ETERNAL_ONE", 45, "eternal_one", 1),
]
CLASSES = [("IRONCLAD", "ironclad", "RED", "red", "energyRedVFX", "red"),
           ("THE_SILENT", "theSilent", "GREEN", "green", "energyGreenVFX", "green"),
           ("DEFECT", "defect", "BLUE", "blue", "energyBlueVFX", "blue"),
           ("WATCHER", "watcher", "PURPLE", "purple", "energyPurpleVFX", "purple")]
CREATURES = [(sk, "images/characters/%s/idle" % sk) for _, sk, _, _, _, _ in CLASSES] + [("watcherEye", "images/characters/watcher/eye_anim")] + [(n, M + n) for n in (
    "cultist", "jawWorm", "louseRed", "louseGreen", "slimeAltS", "slimeS", "slimeAltM", "slimeM", "slimeAltL", "slimeL",
    "blueSlaver", "redSlaver", "looter", "fungi", "angryGremlin", "thiefGremlin", "fatGremlin", "femaleGremlin",
    "wizardGremlin", "nobGremlin", "lagavulin", "sentry")] + [("slimeBoss", M + "boss/slime"), ("guardian", M + "boss/guardian", 0.5)] + [(n, "images/monsters/theCity/" + d) for n, d in (
    ("sphere", "sphere"), ("chosen", "chosen"), ("shellMonster", "shellMonster"), ("byrdFlying", "byrd/flying"),
    ("byrdGrounded", "byrd/grounded"), ("looterAlt", "looterAlt"), ("snakePlant", "snakePlant"), ("reptile", "reptile"),
    ("tank", "tank"), ("healer", "healer"), ("gremlinleader", "gremlinleader"), ("slaverMaster", "slaverMaster"),
    ("stabBook", "stabBook"), ("champ", "champ"), ("automaton", "automaton"), ("collector", "collector"),
    ("torchHead", "torchHead"), ("bear", "bear"), ("romeo", "romeo"), ("pointy", "pointy"))] + [(n, "images/monsters/theForest/" + n) for n in (
    "darkling", "orbWalker", "repulser", "spiker", "exploder", "spireGrowth", "transient", "maw", "spaghetti", "head", "nemesis", "mage", "mage_dagger", "timeEater", "donu", "deca", "awakenedOne")] + [("merchant", "images/npcs/merchant", 3.2), ("neow", "images/npcs/neow"), ("heart", "images/npcs/heart")] + [(n, "images/monsters/theEnding/" + n) for n in ("shield", "spear")]   # the merchant: drawn up to 0.82 on the top screen
# (a third field: the skeleton's scale, 1 / loadAnimation's scale argument; src/ui/proto.cpp skeletonOf has the same)
# Power icon regions (powers/powers.atlas, "128/<name>": each power's loadRegion) for the powers ported so far.
POWER_ICONS = ("strength", "dexterity", "vulnerable", "weak", "frail", "ritual", "closeUp", "anger", "sporeCloud", "entangle",
               "armor", "artifact", "thievery", "split", "modeShift", "sharpHide", "flight", "hex", "malleable", "minion", "painfulStabs", "stasis")
# The Ironclad's powers (BarricadePower ... RupturePower's loadRegion; Rage uses "anger", already in POWER_ICONS)
RED_POWER_ICONS = ("barricade", "noDraw", "berserk", "brutality", "combust", "corruption", "darkembrace", "demonForm",
                   "doubleTap", "evolve", "noPain", "firebreathing", "flameBarrier", "flex", "juggernaut", "rupture",
                   "vigor", "penNib", "thorns", "confusion", "defenseNext", "buffer", "platedarmor", "intangible", "regen",
                   "magnet", "mayhem", "panache", "sadistic", "the_bomb", "noBlock", "shackle", "regrow", "explosive", "constricted", "fading", "shift", "reactive", "slow", "time", "lessdraw", "curiosity", "unawakened",
                   "poison", "energized_green", "accuracy", "blur", "choke", "infiniteBlades", "fumes", "carddraw", "retain",
                   "thousandCuts", "afterImage", "burst", "cExplosion", "envenom", "nightmare", "phantasmal", "tools", "wraithForm",
                   "doubleDamage",   # the Silent's after them (PoisonPower, EnergizedPower)
                   "focus", "energized_blue", "rebound", "lockon",   # the Defect's
                   "heatsink", "hello", "loop", "repair", "static_discharge", "storm", "bias", "ai", "echo", "amplify", "mastery", "draw",
                   "mantra", "pressure_points",   # the Watcher's (MantraPower, MarkPower)
                   "hymn", "talk_to_hand", "deva2", "devotion", "end_turn_death", "fasting", "establishment", "wireheading",
                   "swivel", "like_water", "master_reality", "mental_fortress", "nirvana", "omega", "rushdown", "wave_of_the_hand",
                   "backAttack", "backAttack2", "surrounded", "beat", "heartDef")   # The Ending's
SPINE_SCALE = 0.26       # skeleton units -> top-screen pixels (src/ui/proto.cpp kSpineScale)
SPINE_DETAIL = 2         # texels per drawn pixel: at 1 the small monsters' parts (a louse's leg, a gremlin's face) went soft
                         # under bilinear filtering at their sub-pixel spots; at 2 they stay sharp (no mipmaps: tex3ds's
                         # mip levels came out garbled on these pages)

def scale_pma(img, w, h):
    """resize a premultiplied RGBA image channel by channel (Pillow would premultiply RGBA again)"""
    return Image.merge("RGBA", [ch.resize((w, h), Image.LANCZOS) for ch in img.split()])

def pack_skeleton(skel_dir, name, out_dir, build, k=1.0):
    """Repacks the regions the default skin uses, as stored (rotated ones stay rotated: src/spine maps them), scaled to
    SPINE_SCALE, onto one power-of-two page; writes <name>.json, <name>.atlas (the source fields plus "tex: x, y, w, h",
    the stored rectangle on the new page) and <name>.t3x."""
    import json, shutil
    # a folder holding skeleton.{json,atlas}, or a path to <stem>.{json,atlas} (the Byrd's flying / grounded)
    stem = skel_dir if os.path.exists(skel_dir + ".json") else os.path.join(skel_dir, "skeleton")
    sk = json.load(open(stem + ".json", encoding="utf8"))
    used = set()
    for slot, atts in sk["skins"]["default"].items():
        for an, a in atts.items():
            if a.get("type", "region") in ("region", "mesh", "skinnedmesh", "weightedmesh"): used.add(a.get("path", an))
    src = sp.parse_atlas(stem + ".atlas")
    pages = {}
    items = []
    for page in src:
        for rn, r in page["regions"].items():
            if rn not in used: continue
            if page["file"] not in pages: pages[page["file"]] = Image.open(os.path.join(os.path.dirname(stem), page["file"])).convert("RGBA")
            x, y = r["xy"]; w, h = r["size"]
            sw, sh = (h, w) if r.get("rotate") else (w, h)            # stored rectangle
            crop = pages[page["file"]].crop((x, y, x + sw, y + sh))
            tw, th = max(1, round(sw * SPINE_SCALE * k * SPINE_DETAIL)), max(1, round(sh * SPINE_SCALE * k * SPINE_DETAIL))
            items.append((rn, r, scale_pma(crop, tw, th)))
    pad = 4                                                       # so the mip levels keep the parts apart
    area = sum((im.width + pad) * (im.height + pad) for _, _, im in items)
    W = 64
    while W * W < area * 1.3 and W < 1024: W *= 2
    items.sort(key=lambda it: -it[2].height)
    while True:
        x = y = pad; row = 0; place = {}
        for rn, r, im in items:
            if x + im.width + pad > W: x = pad; y += row + pad; row = 0
            place[rn] = (x, y); x += im.width + pad; row = max(row, im.height)
        H = 8
        while H < y + row + pad: H *= 2
        if H <= 1024 or W >= 1024: break
        W *= 2
    page = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    lines = ["%s.png" % name, "size: %d,%d" % (W, H), "format: RGBA8888", "filter: Linear,Linear", "repeat: none"]
    for rn, r, im in items:
        px, py = place[rn]
        page.paste(im, (px, py))
        ow, oh = r.get("orig", r["size"]); ox, oy = r.get("offset", (0, 0))
        lines += [rn, "  rotate: %s" % ("true" if r.get("rotate") else "false"), "  xy: %d, %d" % r["xy"], "  size: %d, %d" % r["size"],
                  "  orig: %d, %d" % (ow, oh), "  offset: %d, %d" % (ox, oy), "  tex: %d, %d, %d, %d" % (px, py, im.width, im.height)]
    png = os.path.join(build, "spine_%s.png" % name)
    page.save(png)
    open(os.path.join(out_dir, name + ".atlas"), "w").write("\n".join(lines) + "\n")
    shutil.copyfile(stem + ".json", os.path.join(out_dir, name + ".json"))
    tex3ds([TEX3DS, "-f", "rgba8", "-z", "auto", "-o", os.path.abspath(os.path.join(out_dir, name + ".t3x")), os.path.abspath(png)])
    return W, H

def shrink_clean(img, size):
    """Shrink RGBA art without halos: Lanczos on premultiplied colour (straight alpha let the clear pixels' black seep
    into the edges), then the filter's ringing cut off (it left faint alpha specks and rims round the shape, which
    showed as dots and dark fringes over light art such as the reward banner), then the colour un-premultiplied."""
    import numpy as np
    a = np.asarray(img.convert("RGBA")).astype(np.float32) / 255.0
    pm = np.concatenate([a[..., :3] * a[..., 3:4], a[..., 3:4]], axis=2)
    chans = [Image.fromarray((pm[..., i] * 255).astype(np.uint8)).resize(size, Image.LANCZOS) for i in range(4)]
    out = np.stack([np.asarray(ch).astype(np.float32) / 255.0 for ch in chans], axis=2)
    al = out[..., 3]
    al[al < 10 / 255.0] = 0                                   # the ringing round the shape
    rgb = np.where(al[..., None] > 0, out[..., :3] / np.maximum(al[..., None], 1e-6), 0)
    res = np.concatenate([np.clip(rgb, 0, 1), al[..., None]], axis=2)
    return Image.fromarray((res * 255 + 0.5).astype(np.uint8), "RGBA")

def pad_clear(img, m=2):
    """A clear margin round a sprite packed edge to edge in an atlas, so filtering at its border never reads the
    neighbour's ink (a stray dot or sliver beside the relic). Centred, so a sprite drawn by its centre stays put."""
    out = Image.new("RGBA", (img.width + 2 * m, img.height + 2 * m)); out.paste(img, (m, m)); return out

def bleed(img):
    """Give fully clear pixels the colour of the nearest ink (alpha kept). The art stores them black, and the 3DS's
    bilinear filtering mixes that black into soft edges when a sprite is scaled: dark rims round clouds, glows, smoke."""
    import numpy as np
    if img.mode != "RGBA": img = img.convert("RGBA")
    a = np.asarray(img).astype(np.float32)
    rgb, al = a[..., :3], a[..., 3:4] / 255.0
    if al.min() > 0: return img
    acc, w = rgb * al, al.copy()
    out = rgb.copy(); hole = (a[..., 3] == 0)
    for _ in range(64):                               # grow the ink outward one pixel a pass, averaging the colours
        if not hole.any(): break
        sa = np.zeros_like(acc); sw = np.zeros_like(w)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            sa += np.roll(np.roll(acc, dy, 0), dx, 1); sw += np.roll(np.roll(w, dy, 0), dx, 1)
        reach = (sw[..., 0] > 0) & hole
        out[reach] = sa[reach] / sw[reach]
        acc[reach] = out[reach]; w[reach] = 1; hole &= ~reach
    a[..., :3] = out
    return Image.fromarray(a.clip(0, 255).astype(np.uint8), "RGBA")

def main(assets, romfs, build, header):
    import json
    os.makedirs(build, exist_ok=True); os.makedirs(os.path.join(romfs, "gfx"), exist_ok=True)
    names = []; pot_names = []
    def add(name, img):
        bleed(img).save(os.path.join(build, name + ".png")); names.append(name)
    def add_pot(name, img):   # the potions' own sheet (gfx/potions.t3x: the main sheet is full), spr::kPotExtra + index
        bleed(img).save(os.path.join(build, name + ".png")); pot_names.append(name)
    # --- scene sheet: TheBottomScene's layers (the 1920 x 1136 canvas at 400 x 237, 3 px down), each cropped to its
    # ink with its offset kept, so the 3DS can stack them as the game does and pick the room's walls and ceiling pieces
    bp = sp.parse_atlas(os.path.join(assets, "bottomScene", "scene.atlas"))
    scene_layers = []
    for key, nm in (("bg", "bg"), ("mg", "mod/mg"), ("solid", "mod/midWall"), ("hollow", "mod/mod2"), ("left", "mod/mod1"),
                    ("ceiling", "mod/ceiling"), ("c1", "mod/ceilingMod1"), ("c2", "mod/ceilingMod2"), ("c3", "mod/ceilingMod3"),
                    ("c4", "mod/ceilingMod4"), ("c5", "mod/ceilingMod5"), ("c6", "mod/ceilingMod6"), ("fg", "mod/fg")):
        im = canvas_layer(bp, os.path.join(assets, "bottomScene"), nm).resize((400, 237), Image.LANCZOS)
        if key == "bg":
            full = Image.new("RGBA", (400, 240), (0, 0, 0, 255)); full.alpha_composite(im, (0, 3)); im, ox, oy = full, 0, 0
        else:
            a = im.split()[3].point(lambda v: 255 if v > 3 else 0); bb = a.getbbox() or (0, 0, 1, 1)
            im, ox, oy = im.crop(bb), bb[0], bb[1] + 3
        bleed(im).save(os.path.join(build, "scene_" + key + ".png")); scene_layers.append((key, ox, oy))
    # --- camp sheet: the rest room (TheBottomScene.renderCampfireRoom: campfire, mod/campfireGlow drawn at twice its
    # size from twice its x offset (renderQuadrupleSize), mod/campfireKindling) and the Ironclad's shoulder images
    # (AbstractPlayer.renderShoulderImg: shoulder.png while choosing, shoulder2.png after), all on the 1920 x 1136
    # canvas at 400 x 237, 3 px down, cropped to their ink with the offset kept, as the scene layers are
    camp_layers = []
    def camp_add(key, canvas):
        im = canvas.resize((400, 237), Image.LANCZOS)
        if key == "bg":
            full = Image.new("RGBA", (400, 240), (0, 0, 0, 255)); full.alpha_composite(im, (0, 3)); im, ox, oy = full, 0, 0
        else:
            a = im.split()[3].point(lambda v: 255 if v > 3 else 0); bb = a.getbbox() or (0, 0, 1, 1)
            im, ox, oy = im.crop(bb), bb[0], bb[1] + 3
        bleed(im).save(os.path.join(build, "camp_" + key + ".png")); camp_layers.append((key, ox, oy))
    camp_add("bg", canvas_layer(bp, os.path.join(assets, "bottomScene"), "campfire"))
    gimg, gr = sp.region_image(bp, os.path.join(assets, "bottomScene"), "mod/campfireGlow")
    gw, gh = gr["size"]; gox, goy = gr.get("offset", (0, 0))
    gcan = Image.new("RGBA", (1920, 1136), (0, 0, 0, 0))
    gcan.paste(gimg.resize((gw * 2, gh * 2), Image.LANCZOS), (gox * 2, 1136 - goy - gh * 2))
    camp_add("glow", gcan)
    camp_add("kindling", canvas_layer(bp, os.path.join(assets, "bottomScene"), "mod/campfireKindling"))
    # CampfireUI's option buttons (256 px, drawn at 0.9, 1.0 hovered) at 0.5 for the touch screen; the hover outline
    # (CAMPFIRE_HOVER_BUTTON, drawn at 1.075x); CampfireBurningEffect's flames (combat/flame4-6) at native size
    def camp_img(key, im):
        bleed(im).save(os.path.join(build, "camp_" + key + ".png")); camp_layers.append((key, 0, 0))
    for k, f in (("rest", "sleep.png"), ("smith", "smith.png"), ("outline", "outline.png"), ("lift", "train.png"), ("toke", "toke.png"), ("dig", "dig.png"), ("recall", "recall.png")):
        camp_img(k, Image.open(os.path.join(assets, "images", "ui", "campfire", f)).convert("RGBA").resize((128, 128), Image.LANCZOS))
    vp_ = sp.parse_atlas(os.path.join(assets, "vfx", "vfx.atlas"))
    for i in (4, 5, 6): camp_img("flame%d" % i, canvas_layer(vp_, os.path.join(assets, "vfx"), "combat/flame%d" % i))
    # CampfireBubbleEffect / CampfireSleepScreenCoverEffect draw env/smoke1-3 at 6-30x: a 2 px clear border keeps the
    # filter from reaching the next sprite (the content stays 64 px, so the scale is unchanged)
    for i in (1, 2, 3):
        sm = canvas_layer(vp_, os.path.join(assets, "vfx"), "env/smoke%d" % i)
        # the art's faint alpha reaches its edges; scaled 6-30x and stacked 40 deep it showed as hard-edged squares,
        # so the outer 8 px fade to clear
        a = sm.split()[3]; W, H = sm.size
        a = Image.eval(a, lambda v: v).copy(); ap = a.load()
        for y in range(H):
            for x in range(W):
                d = min(x, y, W - 1 - x, H - 1 - y)
                if d < 8: ap[x, y] = int(ap[x, y] * (d / 8.0) ** 2)
        sm.putalpha(a)
        pad = Image.new("RGBA", (sm.width + 4, sm.height + 4), (0, 0, 0, 0)); pad.paste(sm, (2, 2))
        camp_img("smoke%d" % i, pad)
    # --- treasure sheet: the chests (images/npcs, 512 x 512 canvases with the chest in the lower part) cropped to their
    # ink at 0.33 (the touch screen's view of the room; the top screen draws them smaller), the crop's canvas box
    # kept; ROOM_SHINE_2 (ChestShineEffect) and env/smoke1-3 (SpookyChestEffect) at the same scale.
    tr_names = []; tr_boxes = []
    TK = 0.33
    def tr_add(key, im, box):
        bleed(im).save(os.path.join(build, "tr_" + key + ".png")); tr_names.append(key); tr_boxes.append(box)
    for nm in ("smallChest", "smallChestOpened", "mediumChest", "mediumChestOpened", "largeChest", "largeChestOpened",
               "bossChest", "bossChestOpened"):                    # BossChest (TreasureRoomBoss) on the same 512 canvas
        im = Image.open(os.path.join(assets, "images", "npcs", nm + ".png")).convert("RGBA")
        bx = im.getbbox(); cr = im.crop(bx)
        tr_add(nm, cr.resize((max(1, round(cr.width * TK)), max(1, round(cr.height * TK))), Image.LANCZOS), bx)
    # BOSS_CHEST_SMOKE (images/ui/bossRelicScreenOverlay.png, 1024 x 766): BossRelicSelectScreen's smoke over the chest
    ov = Image.open(os.path.join(assets, "images", "ui", "bossRelicScreenOverlay.png")).convert("RGBA")
    tr_add("bossOverlay", ov.resize((round(ov.width * TK), round(ov.height * TK)), Image.LANCZOS), (0, 0, ov.width, ov.height))
    for key, reg in (("shine", "shine2"), ("smoke1", "env/smoke1"), ("smoke2", "env/smoke2"), ("smoke3", "env/smoke3")):
        im, _ = sp.region_image(vp_, os.path.join(assets, "vfx"), reg); im = im.convert("RGBA")
        pad = Image.new("RGBA", (im.width + 4, im.height + 4)); pad.paste(im, (2, 2))
        tr_add(key, pad.resize((max(1, round(pad.width * TK * 3)), max(1, round(pad.height * TK * 3))), Image.LANCZOS), (0, 0, pad.width, pad.height))   # kFxPack: they grow as they go
    # --- shop sheet (ShopScreen / Merchant): the rug (images/npcs/rug/eng.png, the whole 1920 x 1136 screen) at the top
    # screen's kGame; merchantObjects (the merchant's floor rug, 512) at kGame and at 0.82 (the top screen's open view); the hand
    # (merchantHand, 512 x 1024) at kGame; the removal service and sold-out cards (512) at 0.42 and the sale tag (128) at 0.25
    # (drawn smaller on the rug, full on the touch screen); speechBubble3 (ShopSpeechBubble) cut to its ink at half.
    sh_names = []; sh_boxes = []
    def sh_add(key, im, box):
        bleed(im).save(os.path.join(build, "sh_" + key + ".png")); sh_names.append(key); sh_boxes.append(box)
    npc = os.path.join(assets, "images", "npcs")
    def sc(im, k): return im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS)
    def rug_art(lang): return sc(Image.open(os.path.join(npc, "rug", lang + ".png")).convert("RGBA"), 400 / 1920)
    def sign_art(key, d, lang):                                # each language's, cut as the English one
        im, en = (Image.open(os.path.join(npc, d, l + ".png")).convert("RGBA") for l in (lang, "eng")); bx = en.getbbox()
        return sc(im.crop(bx), 0.3 if key == "saleTag" else 0.42), bx
    SIGNS = (("purge", "purge"), ("soldOut", "sold_out"), ("saleTag", "sale_tag"))
    sh_add("rug", rug_art("eng"), (0, 0, 1920, 1136))
    mo = Image.open(os.path.join(npc, "merchantObjects.png")).convert("RGBA"); bx = mo.getbbox(); mc = mo.crop(bx)
    sh_add("floorRug", sc(mc, 0.26), bx); sh_add("floorRugL", sc(mc, 0.82), bx)
    hd = Image.open(os.path.join(npc, "merchantHand.png")).convert("RGBA"); bx = hd.getbbox(); hc = hd.crop(bx)
    sh_add("hand", sc(hc, 400 / 1920), bx)
    for key, d in SIGNS: sh_add(key, *sign_art(key, d, "eng"))
    bb = Image.open(os.path.join(assets, "images", "ui", "dialog", "speechBubble3.png")).convert("RGBA"); bx = bb.getbbox()
    sh_add("bubble", sc(bb.crop(bx), 0.5), bx)
    # --- event sheet (GenericEventDialog / LargeDialogOptionButton / EventBgParticle / TouchPickupGold): the dialog's
    # black panel (its body only, rebuilt as a soft-edged block: the art's ribbon sits over its corner), the title ribbon
    # cut from the panel art, the image frame at the top screen's picture size (600 -> EV_IMG), the option buttons at
    # half (drawn three-sliced), the room events' text panel, EventBgParticle's two blobs and the copper coins.
    EV_IMG = 152
    ev_names = []
    def ev_add(key, im):
        bleed(im).save(os.path.join(build, "ev_" + key + ".png")); ev_names.append(key)
    evd = os.path.join(assets, "images", "ui", "event")
    pan = Image.open(os.path.join(evd, "panel.png")).convert("RGBA")
    import numpy as np
    pa = np.asarray(pan).copy()
    rib = pa[14:160, 15:1030].copy()                     # the cloth: light pixels only (the black body shows behind it)
    lum = rib[..., :3].max(axis=2).astype(np.float32)
    rib[..., 3] = (np.clip((lum - 30) / 50.0, 0, 1) * rib[..., 3]).astype(np.uint8)
    rim = Image.fromarray(rib, "RGBA"); bx = rim.getbbox(); rim = rim.crop(bx)
    ev_add("ribbon", rim.resize((round(rim.width * 0.32), round(rim.height * 0.32)), Image.LANCZOS))   # drawn near 1:1 (was 0.2, stretched)
    from PIL import ImageFilter
    body = Image.new("L", (128, 64), 0); body.paste(255, (8, 8, 120, 56))
    body = body.filter(ImageFilter.GaussianBlur(3))
    blk = Image.new("RGBA", (128, 64), (0, 0, 0, 0)); blk.putalpha(body); ev_add("panel", blk)
    fr = Image.open(os.path.join(evd, "imgFrame.png")).convert("RGBA")
    fk = EV_IMG / 600.0
    ev_add("frame", fr.resize((round(610 * fk), round(610 * fk)), Image.LANCZOS))
    for k, f in (("btn_on", "enabledButton.png"), ("btn_off", "disabledButton.png")):
        ev_add(k, Image.open(os.path.join(evd, f)).convert("RGBA").resize((445, 39), Image.LANCZOS))
    rtp = Image.open(os.path.join(evd, "roomTextPanel.png")).convert("RGBA")
    ev_add("roomPanel", rtp.resize((round(rtp.width * 0.3), round(rtp.height * 0.3)), Image.LANCZOS))
    for k, reg in (("bgp1", "eventBgParticle1"), ("bgp2", "eventBgParticle2"), ("coin1", "copperCoin"), ("coin2", "copperCoin2")):
        im, _ = sp.region_image(vp_, os.path.join(assets, "vfx"), reg); im = im.convert("RGBA")
        pad = Image.new("RGBA", (im.width + 4, im.height + 4)); pad.paste(im, (2, 2))
        if k.startswith("coin"): pad = pad.resize((round(pad.width * 0.45), round(pad.height * 0.45)), Image.LANCZOS)
        ev_add(k, pad)
    # the card back (AbstractCard.renderBack: the red card's back) for Match and Keep's face-down cards
    cup = sp.parse_atlas(os.path.join(assets, "cardui", "cardui.atlas"))
    im, _ = sp.region_image(cup, os.path.join(assets, "cardui"), "512/card_back"); im = im.convert("RGBA"); im = im.crop(im.getbbox())
    ev_add("cardBack", im.resize((80, round(80 * im.height / im.width)), Image.LANCZOS))
    with open(os.path.join(build, "event.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("ev_%s.png" % k for k in ev_names) + "\n")
    # each event's own pictures, one small t3x each (romfs/events/<key>.t3x), loaded when the event starts: the image
    # (EV_IMG square) and a blurred copy for the touch screen's backdrop; the wheel game's wheel, arrow and button;
    # Dead Adventurer's body (images/npcs/nopants.png) and the Mushrooms' forest (bgShrooms / fgShrooms) at the room's
    # 400 / 1920
    ev_dir = os.path.join(build, "events"); os.makedirs(ev_dir, exist_ok=True); os.makedirs(os.path.join(romfs, "events"), exist_ok=True)
    EV_FILES = {"Big Fish": "fishing.jpg", "The Cleric": "cleric.jpg", "Golden Idol": "goldenIdol.jpg", "Golden Wing": "goldenWing.jpg",
                "World of Goop": "goopPuddle.jpg", "Liars Game": "liarsGame.jpg", "Living Wall": "livingWall.jpg", "Scrap Ooze": "scrapOoze.jpg",
                "Shining Light": "shiningLight.jpg", "Accursed Blacksmith": "blacksmith.jpg", "Bonfire Elementals": "bonfire.jpg",
                "Designer": "designer2.jpg", "Duplicator": "shrine4.jpg", "FaceTrader": "facelessTrader.jpg", "Fountain of Cleansing": "fountain.jpg",
                "Golden Shrine": "goldShrine.jpg", "Match and Keep!": "matchAndKeep.jpg", "Wheel of Change": "spinTheWheel.jpg", "Lab": "lab.jpg",
                "N'loth": "nloth.jpg", "NoteForYourself": "selfNote.jpg", "Purifier": "shrine3.jpg", "Transmorgrifier": "shrine1.jpg",
                "Upgrade Shrine": "shrine2.jpg", "WeMeetAgain": "weMeetAgain.jpg", "The Woman in Blue": "ladyInBlue.jpg",
                "Knowing Skull": "knowingSkull.jpg", "The Joust": "joust.jpg", "SecretPortal": "secretPortal.jpg",
                "Addict": "addict.jpg", "Back to Basics": "backToBasics.jpg", "Beggar": "beggar.jpg", "Drug Dealer": "drugDealer.jpg",
                "Forgotten Altar": "forgottenAltar.jpg", "Ghosts": "ghost.jpg", "Nest": "theNest.jpg", "Vampires": "vampires.jpg",
                "The Library": "library.jpg", "Cursed Tome": "cursedTome.jpg", "Colosseum": "colosseum.jpg", "The Mausoleum": "mausoleum.jpg",
                "Falling": "falling.jpg", "MindBloom": "mindBloom.jpg", "The Moai Head": "moaiHead.jpg", "SensoryStone": "sensoryStone.jpg",
                "Tomb of Lord Red Mask": "redMaskTomb.jpg", "Winding Halls": "winding.jpg"}
    evi = os.path.join(assets, "images", "events")
    def ev_file(key, parts):
        fn = card_file(key); names_ = []
        for nm, im in parts:
            bleed(im).save(os.path.join(ev_dir, fn + "_" + nm + ".png")); names_.append(fn + "_" + nm + ".png")
        with open(os.path.join(ev_dir, fn + ".t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join(names_) + "\n")
        tex3ds([TEX3DS, "-i", os.path.abspath(os.path.join(ev_dir, fn + ".t3s")), "-o", os.path.abspath(os.path.join(romfs, "events", fn + ".t3x"))], cwd=ev_dir)
    for key, f in EV_FILES.items():
        im = Image.open(os.path.join(evi, f)).convert("RGBA")
        parts = [("img", im.resize((EV_IMG, EV_IMG), Image.LANCZOS)),
                 ("blur", im.resize((96, 96), Image.LANCZOS).filter(ImageFilter.GaussianBlur(4)))]
        if key == "Designer":                                   # loadImage("designerPunched2.jpg") once punched
            parts.append(("punched", Image.open(os.path.join(evi, "designerPunched2.jpg")).convert("RGBA").resize((EV_IMG, EV_IMG), Image.LANCZOS)))
        if key == "Beggar":                                     # loadImage("cleric.jpg") once the gold is given
            parts.append(("cleric", Image.open(os.path.join(evi, "cleric.jpg")).convert("RGBA").resize((EV_IMG, EV_IMG), Image.LANCZOS)))
        if key == "Wheel of Change":
            wk = 200 / 1024.0
            for nm, ff in (("wheel", "wheel.png"), ("arrow", "wheelArrow.png"), ("button", "spinButton.png")):
                w_ = Image.open(os.path.join(evi, ff)).convert("RGBA")
                k_ = wk if nm != "button" else 0.3
                parts.append((nm, w_.resize((round(w_.width * k_), round(w_.height * k_)), Image.LANCZOS)))
        ev_file(key, parts)
    na = Image.open(os.path.join(npc, "nopants.png")).convert("RGBA")
    ev_file("Dead Adventurer", [("body", na.resize((round(na.width * 400 / 1920), round(na.height * 400 / 1920)), Image.LANCZOS)),
                                ("bodyL", na.resize((round(na.width * 0.5), round(na.height * 0.5)), Image.LANCZOS))])
    # Mysterious Sphere: the bony sphere in the room (initializeImage at 1120, floorY - 50), shut, and open once struck
    ev_file("Mysterious Sphere", [(nm, Image.open(os.path.join(evi, ff)).convert("RGBA").resize((round(512 * 400 / 1920),) * 2, Image.LANCZOS))
                                  for nm, ff in (("closed", "sphereClosed.png"), ("open", "sphereOpen.png"))])
    sh_parts = []
    for nm, ff in (("bg", "bgShrooms.png"), ("fg", "fgShrooms.png")):
        w_ = Image.open(os.path.join(evi, ff)).convert("RGBA").resize((400, 225), Image.LANCZOS)
        sh_parts.append((nm, w_))
    ev_file("Mushrooms", sh_parts)
    # --- options sheet (SettingsScreen / OptionsPanel on the touch screen). The folder (settingsBackground, ink box
    # x 307..1610, y 129..945) at 218 / 816 so it fills the screen under the bar; the 105 game px it is too wide for
    # 320 are cut from the middle of its two panel columns (dark painted fill), so the frame, tab and crossbar keep
    # their proportions. Its widgets at the sizes drawn: ToggleButton 32 -> 14, Slider's bar 250 x 24 -> 60 x 6 and
    # knob 44 -> 18, AbandonRunButton 440 x 100 at 0.3, ExitGameButton's ribbon 635 x 488 at the folder's scale.
    op_names = []
    def op_add(key, im):
        bleed(im).save(os.path.join(build, "op_" + key + ".png")); op_names.append(key)
    opd = os.path.join(assets, "images", "ui", "option")
    fold = Image.open(os.path.join(opd, "settingsBackground.png")).convert("RGBA").crop((307, 129, 1610, 945))
    OPK = 218 / 816; cut = fold.width - round(320 / OPK)
    cl, cr = cut // 2, cut - cut // 2
    # the left cut sits right of the tab (its ink ends at x 405), so the tab keeps its full width for HEADER_TEXT
    parts = [fold.crop((0, 0, 440, fold.height)), fold.crop((440 + cl, 0, 960, fold.height)),
             fold.crop((960, 0, 1000, fold.height)), fold.crop((1000 + cr, 0, fold.width, fold.height))]
    narrow = Image.new("RGBA", (fold.width - cut, fold.height)); x_ = 0
    for pc in parts: narrow.paste(pc, (x_, 0)); x_ += pc.width
    op_add("folder", shrink_clean(narrow, (320, 218)))
    # InputSettingsScreen's folder: inputPaneFg over inputPaneBg2 (without its scroll bar's slot: every row fits), cut the
    # same way right of its two tabs; inputCell2 is white, tinted per row
    ifg = Image.open(os.path.join(opd, "inputPaneFg.png")).convert("RGBA").crop((303, 127, 1611, 946))
    ibg = Image.open(os.path.join(opd, "inputPaneBg2.png")).convert("RGBA").crop((344, 249, 1500, 888)).resize((1240, 651), Image.LANCZOS)
    ipane = Image.new("RGBA", ifg.size); ipane.paste(ibg, (34, 115)); ipane.alpha_composite(ifg)
    icut = ipane.width - round(320 / (218 / ipane.height)); inar = Image.new("RGBA", (ipane.width - icut, ipane.height))
    inar.paste(ipane.crop((0, 0, 860, ipane.height)), (0, 0)); inar.paste(ipane.crop((860 + icut, 0, ipane.width, ipane.height)), (860, 0))
    op_add("input_folder", shrink_clean(inar, (320, 218)))
    # OptionsPanel.renderBg: that folder's sheet stands behind the settings', its Input tab showing beside the other
    itab = Image.open(os.path.join(opd, "inputPaneFg.png")).convert("RGBA").crop((307, 129, 1610, 945)); icut = itab.width - round(320 / OPK)
    ibk = Image.new("RGBA", (itab.width - icut, itab.height))
    ibk.paste(itab.crop((0, 0, 860, itab.height)), (0, 0)); ibk.paste(itab.crop((860 + icut, 0, itab.width, itab.height)), (860, 0))
    op_add("input_tab", shrink_clean(ibk, (320, 218)).crop((0, 0, 320, 24)))
    icell = Image.open(os.path.join(opd, "inputCell2.png")).convert("RGBA"); op_add("input_cell", shrink_clean(icell.crop(icell.getbbox()), (288, 20)))
    op_add("toggle", shrink_clean(Image.open(os.path.join(opd, "toggleButtonBase.png")), (14, 14)))
    op_add("toggle_on", shrink_clean(Image.open(os.path.join(opd, "toggleButtonOverlay2.png")), (14, 14)))
    op_add("slider_bg", shrink_clean(Image.open(os.path.join(opd, "sliderBg.png")), (60, 6)))
    op_add("slider", shrink_clean(Image.open(os.path.join(opd, "slider.png")), (18, 18)))
    op_add("abandon", shrink_clean(Image.open(os.path.join(opd, "abandon.png")), (132, 30)))
    ex = Image.open(os.path.join(opd, "quitButton.png"))
    op_add("exit", shrink_clean(ex, (round(ex.width * OPK), round(ex.height * OPK))))
    import btn_glyphs                                          # Input Settings' top screen: the console's buttons, large
    for nm, im in btn_glyphs.big(os.path.join(assets, "font", "Kreon-Bold.ttf")).items(): op_add(nm, im)
    with open(os.path.join(build, "options.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("op_%s.png" % k for k in op_names) + "\n")
    with open(os.path.join(build, "shop.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("sh_%s.png" % k for k in sh_names) + "\n")
    # ShopScreen, OnSaleTag: the languages with signs of their own, the same sheet with those
    SIGN_LANGS = ("deu", "fra", "ita", "rus", "ukr")
    for lang in SIGN_LANGS:
        own = {"rug": rug_art(lang), **{key: sign_art(key, d, lang)[0] for key, d in SIGNS}}
        for key, im in own.items(): bleed(im).save(os.path.join(build, "sh_%s_%s.png" % (key, lang)))
        with open(os.path.join(build, "shop_%s.t3s" % lang), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("sh_%s%s.png" % (k, "_" + lang if k in own else "") for k in sh_names) + "\n")
    with open(os.path.join(build, "treasure.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("tr_%s.png" % k for k in tr_names) + "\n")
    with open(os.path.join(build, "camp.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("camp_%s.png" % k for k, _, _ in camp_layers) + "\n")
    # --- city sheet: TheCityScene's layers. renderAtlasRegionIf places a region by its offset from the screen's foot
    # (the canvas heights differ: 1136 and 1080), so each goes on a 1920 x 1136 canvas from the bottom, then 400 x 237,
    # 3 px down, cropped to its ink with the offset kept, as the Bottom's. The City's campfire (its own campfire,
    # mod/campfireGlow at twice its size, mod/campfireKindling) and CeilingDustCloudEffect's env/dustCloud (native) too.
    cbase = os.path.join(assets, "cityScene"); cp = sp.parse_atlas(os.path.join(cbase, "scene.atlas"))
    city_layers = []
    def foot_canvas(name, k=1):
        img, r = sp.region_image(cp, cbase, name); w, h = r["size"]; ox, oy = r.get("offset", (0, 0))
        out = Image.new("RGBA", (1920, 1136), (0, 0, 0, 0))
        if k != 1: img = img.resize((w * k, h * k), Image.LANCZOS)
        out.paste(img, (ox * k, 1136 - oy - h * k)); return out
    def city_add(key, canvas, opaque=False):
        im = canvas.resize((400, 237), Image.LANCZOS)
        if opaque:
            full = Image.new("RGBA", (400, 240), (0, 0, 0, 255)); full.alpha_composite(im, (0, 3)); im, ox, oy = full, 0, 0
        else:
            a = im.split()[3].point(lambda v: 255 if v > 3 else 0); bb = a.getbbox() or (0, 0, 1, 1)
            im, ox, oy = im.crop(bb), bb[0], bb[1] + 3
        bleed(im).save(os.path.join(build, "city_" + key + ".png")); city_layers.append((key, ox, oy))
    for key, nm in (("bg", "mod/bg1"), ("bgGlow", "mod/bgGlowv2"), ("bgGlow2", "mod/bgGlowBlur"), ("bg2", "mod/bg2"),
                    ("bg2Glow", "mod/bg2Glow"), ("floor", "mod/floor"), ("ceiling", "mod/ceiling"), ("wall", "mod/wall"),
                    ("chains", "mod/chains"), ("chainsGlow", "mod/chainsGlow"), ("p1", "mod/p1"), ("p2", "mod/p2"), ("p3", "mod/p3"),
                    ("p4", "mod/p4"), ("p5", "mod/p5"), ("throne", "mod/throne"), ("throneGlow", "mod/throneGlow"), ("mg", "mod/mg1"),
                    ("mgGlow", "mod/mg1Glow"), ("mg2", "mod/mg2"), ("fg", "mod/fg"), ("fgGlow", "mod/fgGlow"), ("fg2", "mod/fgHideWindow"),
                    ("campKindling", "mod/campfireKindling")):
        city_add(key, foot_canvas(nm))
    city_add("campBg", foot_canvas("campfire"), opaque=True)
    city_add("campGlow", foot_canvas("mod/campfireGlow", 2))
    dc = sp.region_image(sp.parse_atlas(os.path.join(assets, "vfx", "vfx.atlas")), os.path.join(assets, "vfx"), "env/dustCloud")[0].convert("RGBA")
    bleed(dc).save(os.path.join(build, "city_dustCloud.png")); city_layers.append(("dustCloud", 0, 0))
    with open(os.path.join(build, "city.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("city_%s.png" % k for k, _, _ in city_layers) + "\n")
    # --- beyond sheet: TheBeyondScene's layers, placed as the City's (a 1920 x 1136 canvas from the foot, 400 x 237,
    # 3 px down, cropped to the ink with its offset). The floaters (f1-f5) turn about their own centre: their offset is
    # the crop's corner, the 3DS adds half the image. Its campfire as the City's (the glow at twice its size).
    bbase = os.path.join(assets, "beyondScene"); bpg = sp.parse_atlas(os.path.join(bbase, "scene.atlas"))
    beyond_layers = []
    def bfoot(name, k=1):
        img, r = sp.region_image(bpg, bbase, name); w, h = r["size"]; ox, oy = r.get("offset", (0, 0))
        out = Image.new("RGBA", (1920, 1136), (0, 0, 0, 0))
        if k != 1: img = img.resize((w * k, h * k), Image.LANCZOS)
        out.paste(img, (ox * k, 1136 - oy - h * k)); return out
    def beyond_add(key, canvas, opaque=False):
        im = canvas.resize((400, 237), Image.LANCZOS)
        if opaque:
            full = Image.new("RGBA", (400, 240), (0, 0, 0, 255)); full.alpha_composite(im, (0, 3)); im, ox, oy = full, 0, 0
        else:
            a = im.split()[3].point(lambda v: 255 if v > 3 else 0); bb = a.getbbox() or (0, 0, 1, 1)
            im, ox, oy = im.crop(bb), bb[0], bb[1] + 3
        bleed(im).save(os.path.join(build, "beyond_" + key + ".png")); beyond_layers.append((key, ox, oy))
    for key in ("bg1", "bg2", "floor", "ceiling", "fg", "c1", "c2", "c3", "c4", "i1", "i2", "i3", "i4", "i5",
                "s1", "s2", "s3", "s4", "s5", "f1", "f2", "f3", "f4", "f5", "campfireKindling"):
        beyond_add(key, bfoot("mod/" + key))
    for i in range(1, 5): beyond_add("mg%d" % i, bfoot("mod/mod%d" % i))
    beyond_add("campBg", bfoot("campfire"), opaque=True)
    beyond_add("campGlow", bfoot("mod/campfireGlow", 2))
    with open(os.path.join(build, "beyond.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("beyond_%s.png" % k for k, _, _ in beyond_layers) + "\n")
    # --- creatures: Spine skeletons, drawn and animated on the 3DS by src/spine + src/gfx/spine_render
    names.clear()
    os.makedirs(os.path.join(romfs, "spine"), exist_ok=True)
    for cr in CREATURES:
        pack_skeleton(os.path.join(assets, cr[1]), cr[0], os.path.join(romfs, "spine"), build, cr[2] if len(cr) > 2 else 1.0)
    cards = json.load(open(os.path.join(os.path.dirname(build.rstrip("/\\")), "gen", "cards.json"), encoding="utf8"))
    by = {c["id"]: c for c in cards if "cost" in c}
    for cid in ("Strike_R", "Defend_R", "Bash", "Slimed", "Dazed"):
        full = compose_card(assets, by[cid])
        # at 72 / 300 and 150 / 300 of the card's width; the card body starts (20, 18) source px into the image
        add("card_%s_s" % cid, card_size(full, 84, 109))
        add("card_%s_l" % cid, card_size(full, 175, 227))
    # --- combat UI icons from the game: intents (attack tiers by total damage), block, powers
    def fit(img, size):
        """trim transparent borders and fit inside size x size, keeping the aspect"""
        img = img.convert("RGBA"); bb = img.getbbox()
        if bb: img = img.crop(bb)
        k = size / max(img.width, img.height)
        return img.resize((max(1, round(img.width * k)), max(1, round(img.height * k))), Image.LANCZOS)
    ui = os.path.join(assets, "images", "ui")
    for i in range(1, 8):
        add("intent_atk_%d" % i, fit(Image.open(os.path.join(ui, "intent", "attack", "attack_intent_%d.png" % i)), 24))
    for nm, f in (("buff", "buff1"), ("debuff", "debuff1"), ("debuff2", "debuff2"), ("defend", "defend"), ("defend_buff", "defendBuff"),
                  ("escape", "escape"), ("magic", "magic"), ("sleep", "sleep"), ("stun", "stun"), ("unknown", "unknown")):
        add("intent_" + nm, fit(Image.open(os.path.join(ui, "intent", f + ".png")), 20))
    add("ui_block", fit(Image.open(os.path.join(ui, "combat", "block.png")), 20))
    for i in range(1, 8): add("intent_tip_%d" % i, fit(Image.open(os.path.join(ui, "intent", "tip", "%d.png" % i)), 13))   # updateIntentTip's own icons
    for nm in ("Buff", "Debuff", "Defend"): add("intent_tip_" + nm.lower(), fit(Image.open(os.path.join(ui, "intent", "attack%s.png" % nm)), 13))
    # the enemy turn's touch screen: the shield and heart at the sizes drawn
    add("led_block", fit(Image.open(os.path.join(ui, "combat", "block.png")), 34))
    add("led_block_s", fit(Image.open(os.path.join(ui, "combat", "block.png")), 15))
    dotI = Image.new("RGBA", (32, 32), (255, 255, 255, 0))   # a soft round glow with a clear margin, so it can be stretched smoothly
    for dy in range(32):
        for dx in range(32):
            q = max(0.0, 1 - ((dx - 15.5) ** 2 + (dy - 15.5) ** 2) ** 0.5 / 14); dotI.putpixel((dx, dy), (255, 255, 255, round(255 * q * q * (3 - 2 * q))))
    add("led_dot", dotI)
    add("led_heart", fit(Image.open(os.path.join(ui, "topPanel", "panelHeart.png")), 15))
    pw_pages = sp.parse_atlas(os.path.join(assets, "powers", "powers.atlas"))
    for region in POWER_ICONS:
        img, _ = sp.region_image(pw_pages, os.path.join(assets, "powers"), "128/" + region)
        add("power_" + region, fit(img, 12))
    # --- the game's combat UI art (ImageMaster), at 3DS size
    def scaled(path, w=None, h=None, box=None):
        img = Image.open(os.path.join(ui, path)).convert("RGBA")
        if box: img = img.crop(box)
        if w and not h: h = max(1, round(img.height * w / img.width))
        if h and not w: w = max(1, round(img.width * h / img.height))
        return img.resize((w, h), Image.LANCZOS)
    def tinted(img, rgb, a=1.0):
        """sb.setColor(c) multiplies the texture: bake it, citro2d's tint mixes instead"""
        r, g, b, al = img.split()
        mul = lambda ch, k: ch.point(lambda v: round(v * k))
        return Image.merge("RGBA", (mul(r, rgb[0]), mul(g, rgb[1]), mul(b, rgb[2]), mul(al, a)))
    # TopPanel: the bar's opaque band is its top 70 of 128 rows; at 37 px tall the band is 20 px, which the 64 px icons
    # (here 18 px, untrimmed, as the game draws them) fill as in the game.
    # 43 px tall: the opaque band (rows 0-64 of 128) is 22 px, the shadow below it 4 px more.
    add("ui_bar", scaled("topPanel/bar.png", 400, 43))
    for nm, f in (("ui_heart", "topPanel/panelHeart.png"), ("ui_gold", "topPanel/panelGoldBag.png"), ("ui_floor", "topPanel/floor.png"), ("ui_ascension", "topPanel/ascension.png"), ("ui_endless", "topPanel/endless.png"),
                  ("ui_map", "topPanel/map.png"), ("ui_deck", "topPanel/deck.png"), ("ui_settings", "topPanel/settings.png")):
        add(nm, scaled(f, 22, 22))       # untrimmed: the game draws them all in the same 64 px box
    # the shop's price bags, cut to their ink (48 x 38 of the 64 px art) at the sizes drawn (16 tall under the rug's
    # items, 25 under the held one), drawn 1:1
    add("ui_gold19", scaled("topPanel/panelGoldBag.png", 20, 16, box=(8, 12, 56, 50)))
    add("ui_gold30", scaled("topPanel/panelGoldBag.png", 32, 25, box=(8, 12, 56, 50)))
    add("ui_potion_slot", Image.open(os.path.join(assets, "images", "potion", "potion_placeholder.png")).convert("RGBA").resize((22, 22), Image.LANCZOS))
    # Potions (AbstractPotion.render): the size's liquid, hybrid and spots layers tinted by the potion's colours, then the
    # container on top, composed at the game's 64 px and packed at the belt's 22 px and a 40 px for the pop-up.
    big_pots = []                                   # romfs/potions, below
    for pid, (size, liq, hyb, spt) in POTION_ART.items():
        pdir = os.path.join(assets, "images", "potion")
        def layer(part):
            if size in ("t", "s", "m", "h"):
                f = os.path.join(pdir, "potion_%s_%s.png" % (size, "glass" if part == "body" else part))
            else:
                f = os.path.join(pdir, size, part + ".png")
            return Image.open(f).convert("RGBA") if os.path.exists(f) else None
        def tint(im, col):
            r, g, b_, a = im.split(); cr, cg, cb, ca = col
            return Image.merge("RGBA", (r.point(lambda v: v * cr // 255), g.point(lambda v: v * cg // 255), b_.point(lambda v: v * cb // 255), a.point(lambda v: v * ca // 255)))
        img = Image.new("RGBA", (64, 64))
        key = "potion_" + "".join(ch for ch in pid if ch.isalnum())
        if liq == RAINBOW:   # baked at the cycle's start (time 0); the liquid (white, tinted each frame) and the glass alone
            l, gl = layer("liquid"), layer("body")      # for the belt, the pop-up and the shop to draw it cycling
            add_pot(key + "_rs", l.resize((22, 22), Image.LANCZOS)); add_pot(key + "_rl", l.resize((40, 40), Image.LANCZOS))
            add_pot(key + "_gs", gl.resize((22, 22), Image.LANCZOS)); add_pot(key + "_gl", gl.resize((40, 40), Image.LANCZOS))
            liq = (249, 119, 34, 255)                   # (cosDeg(t) + 1.25) / 2.3 at t = 0, 100, 200 degrees
        for part, col in (("liquid", liq), ("hybrid", hyb), ("spots", spt)):
            l = layer(part)
            if col is not None and l is not None: img = Image.alpha_composite(img, tint(l, col))
        img = Image.alpha_composite(img, layer("body"))
        add_pot(key + "_s", img.resize((22, 22), Image.LANCZOS))
        add_pot(key + "_l", img.resize((40, 40), Image.LANCZOS))
        big_pots.append((img, layer("liquid"), layer("body")) if POTION_ART[pid][1] == RAINBOW else (img,))
    # PotionPopUp (bg + the hover art of its two halves) at 0.3 of the game's 400 x 338, and the Return button
    for nm in ("bg", "top", "bot"):
        add("pot_pop_" + nm, Image.open(os.path.join(ui, "potionPopUp", nm + ".png")).convert("RGBA").resize((120, 101), Image.LANCZOS))
    # CancelButton's three layers, cut to their shared box (x 0..278, y 21..126 of the 512 x 256 canvas) so they stay
    # registered, at 0.375: a ribbon about 100 x 30 on the touch screen (proto.cpp, returnButton)
    for nm, f in (("ui_cancel", "cancelButton"), ("ui_cancel_shadow", "cancelButtonShadow"), ("ui_cancel_outline", "cancelButtonOutline")):
        im = Image.open(os.path.join(ui, "topPanel", f + ".png")).convert("RGBA").crop((0, 21, 278, 126))
        add(nm, im.resize((round(278 * 0.375), round(105 * 0.375)), Image.LANCZOS))
    # GridSelectConfirmButton's three layers (topPanel/confirmButton*, drawn flush with the bottom-right corner), cut to
    # their shared box (x 234..512, y 21..130 of the 512 x 256 canvas) at the Return button's 0.375
    for nm, f in (("ui_confirm", "confirmButton"), ("ui_confirm_shadow", "confirmButtonShadow"), ("ui_confirm_outline", "confirmButtonOutline")):
        im = Image.open(os.path.join(ui, "topPanel", f + ".png")).convert("RGBA").crop((234, 21, 512, 130))
        add(nm, im.resize((round(278 * 0.375), round(109 * 0.375)), Image.LANCZOS))
    # SingleRelicViewPopup at 0.27 (its 834 px of ink to the top screen's 240): relicPopup (the panel, its gem and the
    # rule between description and quote) and the tier frames, each cut to its ink, and the popup arrow (unflipped: prev)
    rp = 0.27
    def cut(path, box):
        im = Image.open(path).convert("RGBA").crop(box)
        return im.resize((round(im.width * rp), round(im.height * rp)), Image.LANCZOS)
    add("relic_popup", cut(os.path.join(ui, "relicPopup.png"), (627, 152, 1284, 986)))
    for t in ("Common", "Uncommon", "Rare", "Boss"):
        add("relic_frame_" + t.lower(), cut(os.path.join(ui, "relicFrame%s.png" % t), (802, 320, 1115, 622)))
    add("relic_popup_arrow", cut(os.path.join(ui, "popupArrow.png"), (48, 52, 184, 204)))
    # the upgrade preview's arrow between the card and its upgraded copy (campfire/upgradeArrow, 65 px) at half size
    add("ui_upgrade_arrow", Image.open(os.path.join(ui, "campfire", "upgradeArrow.png")).convert("RGBA").resize((33, 33), Image.LANCZOS))
    # ThoughtBubble's clouds (CloudBubble: largeCircle2 / smallCircle, 128 px), packed at half size
    for nm, f in (("dlg_cloud_l", "largeCircle2.png"), ("dlg_cloud_s", "smallCircle.png")):
        add(nm, Image.open(os.path.join(ui, "dialog", f)).convert("RGBA").resize((64, 64), Image.LANCZOS))
    # SpeechBubble (speechBubble2, 512 px, drawn flipped for monsters: facingRight), cut to its ink (x 80..433,
    # y 162..412; the cut's centre sits 31 px under the canvas centre) and flipped here, packed at half size
    sb = Image.open(os.path.join(ui, "dialog", "speechBubble2.png")).convert("RGBA").transpose(Image.FLIP_LEFT_RIGHT)
    sb = sb.crop((512 - 433, 162, 512 - 80, 412))
    add("dlg_speech", sb.resize((sb.width // 2, sb.height // 2), Image.LANCZOS))
    # Targeting arrow (AbstractPlayer.renderTargetingUi): reticleBlock segments and the reticleArrow head, untrimmed so
    # they turn about their centres, at 1/4 size. The game tints them by multiplying (white, or ARROW_COLOR (1, 0.2, 0.3)
    # over a monster); citro2d tints only by mixing, so the red set is pre-multiplied here.
    for nm, f, sz in (("arrow_seg", "combat/reticleBlock.png", 32), ("arrow_head", "combat/reticleArrow.png", 64)):
        im = Image.open(os.path.join(ui, f)).convert("RGBA").resize((sz, sz), Image.LANCZOS)
        add(nm + "_w", im)
        r, g, b_, a = im.split()
        add(nm + "_r", Image.merge("RGBA", (r, g.point(lambda v: v * 0.2), b_.point(lambda v: v * 0.3), a)))
    # Button prompts: drawn as one set at 14 px (tools/btn_glyphs.py); SELECT's / START's word is drawn in the game.
    import btn_glyphs
    for nm, im in btn_glyphs.build().items(): add(nm, im)
    # Card glow (AbstractCard.renderMainBorder / CardGlowBorder): the type's 512 silhouette on the card canvas, cropped with
    # room for the pulse's 1.11x, at hand scale (300 px card -> 72), white so the glow colour is a tint.
    cu_pages = sp.parse_atlas(os.path.join(assets, "cardui", "cardui.atlas"))
    for t in ("attack", "skill", "power"):
        sil = canvas_layer(cu_pages, os.path.join(assets, "cardui"), "512/bg_%s_silhouette" % t)
        sil = sil.crop((106 - 30, 46 - 30, 406 + 30, 466 + 30))          # 360 x 480 around the 300 x 420 card
        a = sil.split()[3]
        # At 72 px the game's 1.04x band is ~1.4 px and breaks into dashes and corner holes: the alpha is grown a
        # pixel and softened at hand size so the ring reads whole (port-only)
        from PIL import ImageFilter
        a = a.resize((86, 115), Image.LANCZOS).filter(ImageFilter.MaxFilter(3)).filter(ImageFilter.GaussianBlur(0.7))
        white = Image.merge("RGBA", (Image.new("L", a.size, 255),) * 3 + (a,))
        add("glow_" + t, white)
    add("ui_end_turn", scaled("topPanel/endTurnButton.png", 90, box=(8, 71, 251, 187)))
    add("ui_end_turn_glow", scaled("topPanel/endTurnButtonGlow.png", 90, box=(8, 71, 251, 187)))
    add("ui_end_turn_hover", scaled("topPanel/endTurnHover.png", 90, box=(8, 71, 251, 187)))   # pressed / hovered overlay
    # EnergyPanel gain flash: 256 px over the 128 px orb layers, so twice the orb (64 here); it spreads past the rim
    vp = sp.parse_atlas(os.path.join(assets, "vfx", "vfx.atlas"))
    blur = canvas_layer(vp, os.path.join(assets, "vfx"), "exhaust/bigBlur")                  # ExhaustPileParticle (EXHAUST_L)
    # TheBottomScene's effects (DustEffect, InteractableTorchEffect, TorchParticle*, LightFlare*), at native size
    for nm in ("dust1", "dust2", "dust3", "dust4", "dust5", "dust6", "fire1", "fire2", "fire3", "lightFlare1", "lightFlare2", "torch"):
        add("vfx_" + nm, canvas_layer(vp, os.path.join(assets, "vfx"), "env/" + nm))
    # --- ghost sheet (romfs/gfx/ghost.t3x; the main sheet is full): Hexaghost has no skeleton, so its core (the
    # monster's img) and HexaghostBody's three plasma layers and shadow, 512 px at the top screen's scale; and FLAME_1-3
    # (combat/flame4-6: GiantFireEffect, FlameParticleEffect), at native size
    ghost_names = []
    def ghost_img(key, im):
        bleed(im).save(os.path.join(build, "ghost_" + key + ".png")); ghost_names.append(key)
    for nm in ("core", "plasma1", "plasma2", "plasma3", "shadow"):
        g = Image.open(os.path.join(assets, "images", "monsters", "theBottom", "boss", "ghost", nm + ".png")).convert("RGBA")
        ghost_img(nm, g.resize((round(512 * 400 / 1920),) * 2, Image.LANCZOS))
    for i in (4, 5, 6):
        ghost_img("flame%d" % i, canvas_layer(vp, os.path.join(assets, "vfx"), "combat/flame%d" % i))
    ghost_img("blurDot", canvas_layer(vp, os.path.join(assets, "vfx"), "combat/blurDot"))   # STRIKE_BLUR (LightFlareParticleEffect)
    # the other bosses' effects: WeightyImpactEffect, CleaveEffect, IntenseZoomParticle's CONE_2/4/5 (cone8/5/6),
    # UpgradeShineParticleEffect's GLOW_SPARK_2; the long ones at half size (drawn 2x)
    ghost_img("weightyImpact", canvas_layer(vp, os.path.join(assets, "vfx"), "combat/weightyImpact"))
    cl = canvas_layer(vp, os.path.join(assets, "vfx"), "combat/cleave"); ghost_img("cleave", cl.resize((cl.width // 2, cl.height // 2), Image.LANCZOS))
    for nm in ("cone8", "cone5", "cone6"):
        cn = canvas_layer(vp, os.path.join(assets, "vfx"), nm); ghost_img(nm, cn.resize((max(1, cn.width // 2), max(1, cn.height // 2)), Image.LANCZOS))
    ghost_img("glowSpark2", canvas_layer(vp, os.path.join(assets, "vfx"), "glowSpark2"))
    # the reward screen's DynamicBanner (selectBanner), at 1.5x the top screen's 400 / 1920 so the ribbon reads larger
    mb = canvas_layer(vp, os.path.join(assets, "vfx"), "combat/moveNameBg")   # MoveNameEffect's MOVE_NAME_BG, at the top screen's scale
    # The Ironclad attacks' effects, trimmed as sb.draw(AtlasRegion) draws them (packedWidth x packedHeight): at the top
    # screen's scale (f 1) or twice it (f 2, drawn at half)
    def trimmed(name, f):
        im = sp.region_image(vp, os.path.join(assets, "vfx"), name)[0].convert("RGBA")
        return im.resize((max(1, round(im.width * kTop * f)), max(1, round(im.height * kTop * f))), Image.LANCZOS)
    ghost_img("lightning", trimmed("combat/lightning", 1))            # LightningEffect (Thunderclap, Reaper)
    # the City bosses: GHOST_ORB_1 / 2 (theBottom/boss/fire1-2.png, 128 px, drawn at 0.45-1.2 game scale: the Collector's
    # eyes and staff, the Torch Heads), LaserBeamEffect's laserThick (drawn at 2x: twice the top screen's scale, drawn
    # at 1), CollectorStakeEffect's stake and AdditiveSlashImpactEffect's impactLineThick (2x, drawn at half)
    for i in (1, 2):
        ghost_img("orb%d" % i, Image.open(os.path.join(assets, "images", "monsters", "theBottom", "boss", "fire%d.png" % i)).convert("RGBA"))
    ghost_img("laserThick", trimmed("combat/laserThick", 2))
    ghost_img("stake", trimmed("combat/stake", 2))
    ghost_img("impactLineThick", trimmed("ui/impactLineThick", 2))
    ghost_img("verticalImpact", trimmed("combat/verticalImpact", 2))  # VerticalImpactEffect (Heavy Blade)
    ghost_img("verticalAura", trimmed("combat/verticalAura", 1))      # VerticalAuraParticle (Anger)
    ghost_img("streak", trimmed("combat/streak", 1))
    ghost_img("flask", trimmed("combat/flask", 1))                    # PotionBounceEffect (Bouncing Flask) and its trail's POWER_UP_2
    ghost_img("empowerCircle1", trimmed("combat/empowerCircle1", 1))  # FlickCoinEffect's POWER_UP_1
    ghost_img("empowerCircle2", trimmed("combat/empowerCircle2", 1))
    # GainPennyEffect's coins and ShineLinesEffect's GRAB_COIN (2x, drawn at half); CardFlashVfx's CARD_FLASH_VFX about its
    # canvas's middle, at the hand's scale (300 px card -> 72), white so the flash's colour is a tint
    ghost_img("penny1", trimmed("copperCoin", 2)); ghost_img("penny2", trimmed("copperCoin2", 2)); ghost_img("shineLines", trimmed("shineLines", 2))
    cf = canvas_layer(cu_pages, os.path.join(assets, "cardui"), "512/card_flash_vfx")
    cf = cf.crop((cf.width // 2 - 176, cf.height // 2 - 316, cf.width // 2 + 176, cf.height // 2 + 316)).resize((round(352 * 0.24), round(632 * 0.24)), Image.LANCZOS)
    ghost_img("cardFlash", Image.merge("RGBA", (Image.new("L", cf.size, 255),) * 3 + (cf.split()[3],)))
    # GrandFinalEffect: SpotlightEffect's SPOTLIGHT_VFX (1920 x 1080, at half the top screen's scale: a soft wash) and
    # PetalEffect's PETAL_VFX 1-4 (32 px, at their own size)
    spl = Image.open(os.path.join(assets, "images", "vfx", "spotlight.jpg")).convert("RGBA")
    spl = spl.resize((200, 113), Image.LANCZOS)                       # drawn additive and tinted flat: its light goes in the alpha
    lum = spl.convert("L"); spl = Image.merge("RGBA", (Image.new("L", spl.size, 255),) * 3 + (lum,))
    ghost_img("spotlight", spl)
    for i in range(1, 5):
        ghost_img("petal%d" % i, Image.open(os.path.join(assets, "images", "vfx", "petal", "petal%d.png" % i)).convert("RGBA"))                  # DAGGER_STREAK (FlyingDaggerEffect, ThrowDaggerEffect)
    # OfferingEffect's WaterDropEffect: WATER_DROP_VFX 1-6 (64 px, raw; its splash's DECK_GLOW_1 is vfx_p1)
    for i in range(1, 7):
        ghost_img("drop%d" % i, Image.open(os.path.join(assets, "images", "vfx", "water_drop", "drop%d.png" % i)).convert("RGBA"))
    sl = Image.open(os.path.join(assets, "images", "vfx", "combat", "slash_1.png")).convert("RGBA")   # ANIMATED_SLASH_VFX
    ghost_img("slash1", sl.resize((round(sl.width * kTop * 2), round(sl.height * kTop * 2)), Image.LANCZOS))
    sk = canvas_layer(vp, os.path.join(assets, "vfx"), "combat/spike")   # FlyingSpikeEffect's THICK_3D_LINE
    ghost_img("spike", sk.resize((max(1, round(sk.width * kTop)), max(1, round(sk.height * kTop))), Image.LANCZOS))
    ghost_img("shine2", trimmed("shine2", 1))                        # AwakenedEyeParticle's ROOM_SHINE_2
    ghost_img("spike2", trimmed("combat/spike2", 1))                 # AwakenedWingParticle's THICK_3D_LINE_2
    ghost_img("moveNameBg", mb.resize((round(mb.width * kTop * 2), round(mb.height * kTop * 2)), Image.LANCZOS))   # drawn at 0.6 and up
    # updateIntentVFX's particles, at twice the top screen's scale (drawn at half): DebuffParticleEffect, BuffParticleEffect,
    # ShieldParticleEffect (INTENT_DEFEND), UnknownParticleEffect (INTENT_UNKNOWN_L), StunStarEffect (tinyStar2)
    def k2(im): return im.resize((max(1, round(im.width * kTop * 2)), max(1, round(im.height * kTop * 2))), Image.LANCZOS)
    for i in (1, 2, 3):
        ghost_img("debuffVFX%d" % i, k2(Image.open(os.path.join(ui, "intent", "debuffVFX%d.png" % i)).convert("RGBA")))
        ghost_img("buffVFX%d" % i, k2(canvas_layer(vp, os.path.join(assets, "vfx"), "buffVFX%d" % i)))
    ghost_img("intentDefend", k2(Image.open(os.path.join(ui, "intent", "defend.png")).convert("RGBA")))
    ghost_img("intentUnknownL", k2(Image.open(os.path.join(ui, "intent", "unknownL.png")).convert("RGBA")))
    ghost_img("tinyStar", k2(canvas_layer(vp, os.path.join(assets, "vfx"), "combat/tinyStar2")))
    ghost_img("timer", scaled("timerIcon.png", 22, 22))   # TopPanel.TIMER_ICON at the bar's 22 px icons
    ghost_img("banner", pad_clear(scaled("selectBanner.png", round(1112 * kTop * 1.5), round(238 * kTop * 1.5))))   # padded: drawn scaled, its foot showed a line of the sprite packed under it
    # --- the Defect's orbs (romfs/gfx/orbs.t3x): the four kinds and the empty slot (images/orbs, 96 px) at twice the top
    # screen's scale (drawn at half: they scale up to 1.5x), OrbFlareEffect's inner and outer flares, the activate and
    # passive effects' art (LightningOrbActivateEffect's l_orb1-6, LIGHTNING_PASSIVE_VFX, DARK_ORB_PASSIVE_VFX d1-3,
    # FrostOrbActivateParticle f1-3, ROOM_SHINE_1, GLOW_SPARK_2) at the same 2x
    orb_names = []
    def orb_img(key, im):
        bleed(im).save(os.path.join(build, "orbs_" + key + ".png")); orb_names.append(key)
    def orb_file(path):
        im = Image.open(os.path.join(assets, "images", path)).convert("RGBA")
        return im.resize((max(1, round(im.width * kTop * 2)), max(1, round(im.height * kTop * 2))), Image.LANCZOS)
    for nm in ("lightning", "dark", "plasma", "frostLeft", "frostMid", "frostRight", "empty1", "empty2", "d1", "d2", "d3", "f1", "f2", "f3"):
        orb_img(nm, orb_file("orbs/%s.png" % nm))
    orb_img("darkEvoke2", orb_file("orbs/darkEvoke2.png"))
    for i in range(1, 6): orb_img("lpassive%d" % i, orb_file("vfx/defect/lightning_passive_%d.png" % i))
    for nm, reg in (("flareOuter", "combat/orbFlareOuter"), ("flareInner", "combat/orbFlareInner"), ("shine1", "shine1"), ("glowSpark2", "glowSpark2")):
        orb_img(nm, trimmed(reg, 2))
    for i in range(1, 7): orb_img("lorb%d" % i, trimmed("combat/defect/l_orb%d" % i, 2))
    orb_img("blurRing", trimmed("blurRing", 2))                      # CRYSTAL_IMPACT (RainbowCardEffect)
    # the Watcher's stances: StanceAuraEffect (EXHAUST_L), WrathParticleEffect (GLOW_SPARK), the stance-change streaks
    # (STRIKE_LINE), DivinityParticleEffect's blinking eye (EYE_ANIM_0-6); CalmParticleEffect draws f1, above
    for nm, reg in (("bigBlur", "exhaust/bigBlur"), ("glowSpark", "glowSpark"), ("strikeLine", "combat/strikeLine2"), ("blurDot", "combat/blurDot")):
        orb_img(nm, trimmed(reg, 2))
    for i in range(7): orb_img("eye%d" % i, trimmed("combat/stance/eye%d" % i, 2))
    # --- the achievements (romfs/gfx/ach.t3x): AchievementGrid's items in its order, each its locked / unlocked art
    # (achievements/achievements.atlas, 160 px) at 64: the touch-screen grid draws them at 0.75, the top screen larger
    ach_at = sp.parse_atlas(os.path.join(assets, "achievements", "achievements.atlas"))
    for i, (key, ni, imgu, hid) in enumerate(ACH_ITEMS):
        for st in ("locked", "unlocked"):
            im, _ = sp.region_image(ach_at, os.path.join(assets, "achievements"), st + "/" + imgu)
            bleed(im.convert("RGBA").resize((64, 64), Image.LANCZOS)).save(os.path.join(build, "ach_%02d_%s.png" % (i, st)))
            bleed(im.convert("RGBA").resize((96, 96), Image.LANCZOS)).save(os.path.join(build, "achbig_%02d_%s.png" % (i, st)))
        # the picked one's close-up on the top screen, a file each (romfs/ach/<index>.t3x: locked, unlocked)
        os.makedirs(os.path.join(romfs, "ach"), exist_ok=True)
        with open(os.path.join(build, "achbig_%02d.t3s" % i), "w") as f: f.write("--atlas -f rgba -z auto\nachbig_%02d_locked.png\nachbig_%02d_unlocked.png\n" % (i, i))
        tex3ds([TEX3DS, "-i", os.path.abspath(os.path.join(build, "achbig_%02d.t3s" % i)), "-o", os.path.abspath(os.path.join(romfs, "ach", "%02d.t3x" % i))], cwd=build)
    with open(os.path.join(build, "ach.t3s"), "w") as f:
        f.write("--atlas -f rgba -z auto\n" + "\n".join("ach_%02d_%s.png" % (i, st) for i in range(len(ACH_ITEMS)) for st in ("locked", "unlocked")) + "\n")
    with open(os.path.join(build, "orbs.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("orbs_%s.png" % k for k in orb_names) + "\n")
    with open(os.path.join(build, "ghost.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("ghost_%s.png" % k for k in ghost_names) + "\n")
    # pile particles (GameDeckGlowEffect / DiscardGlowEffect: ui/p1-p6) and the card trail dot (CardTrailEffect)
    for i in range(1, 7):
        add("vfx_p%d" % i, canvas_layer(vp, os.path.join(assets, "vfx"), "ui/p%d" % i))
    add("vfx_blurDot2", canvas_layer(vp, os.path.join(assets, "vfx"), "combat/blurDot2"))
    # AbstractMonster.renderName's MOVE_NAME_BG: its packed 169 x 48 drawn 2x tall and 1.5-2x wide; packed at the full
    # (2x) size at the top screen's scale, 70 x 20, and drawn narrower while it opens
    # RefreshEnergyEffect's WHITE_RING (packed 116 px; drawn from 1.25x to about 3.3x at the orb's 0.25 scale)
    wr, _ = sp.region_image(vp, os.path.join(assets, "vfx"), "whiteRing")
    add("vfx_white_ring", wr.convert("RGBA").resize((96, 96), Image.LANCZOS))
    nb, _ = sp.region_image(vp, os.path.join(assets, "vfx"), "combat/moveNameBg")
    add("ui_name_bg", nb.convert("RGBA").resize((70, 20), Image.LANCZOS))
    # FlashAtkImgEffect's art (ImageMaster.ATK_*), at the top screen's scale (the game draws the packed region at 1x)
    for nm in ("slash_light", "slash_horizontal", "slash_vertical", "slash_heavy", "blunt_light", "blunt_heavy", "fire", "poison", "shield"):
        im, _ = sp.region_image(vp, os.path.join(assets, "vfx"), "attack/" + nm)
        im = im.convert("RGBA")
        add("atk_" + nm, im.resize((max(1, round(im.width * 400 / 1920)), max(1, round(im.height * 400 / 1920))), Image.LANCZOS))
    # The monsters' VFXActions: BiteEffect, SmallLaserEffect, BorderFlashEffect, BlurWave (ShockWaveEffect), Web
    # (Entangle / WebEffect), HORIZONTAL_LINE (WebLineEffect), EXHAUST (SmokeBlurEffect); at the top screen's scale
    def vfx_scaled(name, region, k=400 / 1920):
        im, _ = sp.region_image(vp, os.path.join(assets, "vfx"), region)
        im = im.convert("RGBA")
        add(name, im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS))
    # BattleStartEffect's crossed swords (drawn at Settings.scale, i.e. its packed size), at the turn banners' 28/72
    # so they keep their size against the banner text and strip
    vfx_scaled("vfx_battle_sword", "combat/battleStartSword", 28 / 72)
    # FadeWipeParticle's SCENE_TRANSITION_FADER (720 x 388, drawn the screen's width wide); stretched to 400 when drawn
    vfx_scaled("vfx_wipe_fader", "ui/topDownFader")
    vfx_scaled("vfx_bite_top", "combat/biteTop"); vfx_scaled("vfx_bite_bot", "combat/biteBot")
    vfx_scaled("vfx_laser", "combat/laserThin"); vfx_scaled("vfx_blur_wave", "combat/blurWave")
    vfx_scaled("vfx_border_glow", "borderGlow2", 0.25)         # 320 x 180, stretched over the screen
    vfx_scaled("vfx_smoke_l", "exhaust/bigBlur"); vfx_scaled("vfx_smoke_s", "exhaust/smallBlur")
    for nm, f in (("vfx_web", "web.png"), ("vfx_hline", "horizontal_line.png")):
        im = Image.open(os.path.join(assets, "images", "vfx", f)).convert("RGBA")
        add(nm, im.resize((max(1, round(im.width * 400 / 1920)), max(1, round(im.height * 400 / 1920))), Image.LANCZOS))
    add("vfx_strikeLine2", canvas_layer(vp, os.path.join(assets, "vfx"), "combat/strikeLine2"))   # HealVerticalLineEffect
    add("vfx_strikeLine3", canvas_layer(vp, os.path.join(assets, "vfx"), "combat/strikeLine3"))   # HealVerticalLineEffect
    for i in (1, 2, 3):                                                                      # env/smoke*: the bottom screen's drifting smoke
        add("vfx_smoke%d" % i, canvas_layer(vp, os.path.join(assets, "vfx"), "env/smoke%d" % i))
    add("vfx_exhaust", blur.resize((max(1, round(blur.width * 0.32)), max(1, round(blur.height * 0.32))), Image.LANCZOS))
    add("ui_draw_pile", scaled("deckButton/base.png", 40, box=(18, 18, 110, 113)))
    add("ui_discard_pile", scaled("discardButton/base.png", 40, box=(18, 18, 110, 113)))
    add("ui_count", scaled("topPanel/countCircle.png", 18, box=(37, 36, 91, 90)))
    add("ui_count_l", scaled("topPanel/countCircle.png", 24, box=(37, 36, 91, 90)))   # the exhaust pile's
    for part in ("Top", "Mid", "Bot"):                            # keyword tip box (FontHelper tip fonts sit on it)
        add("ui_tips_" + part.lower(), scaled("tip/tip%s.png" % part, 150, 15))   # the inspect view's (BOX_W 320 -> 150)
    add("ui_sort_bar", scaled("cardlibrary/colorTabBar.png", 320))                  # MasterDeckSortHeader: its bar and FILTER_ARROW
    add("ui_sort_arrow", scaled("filterArrow.png", 12))
    add("ui_popup_arrow", scaled("popupArrow.png", 34, box=(40, 40, 216, 216)))    # SingleCardViewPopup prev / next
    add("ui_checkbox", scaled("checkbox.png", 24))                                # View Upgrade toggle
    add("ui_tick", scaled("tick.png", 24))
    hb = 9                                                        # HEALTH_BAR_HEIGHT at 3DS scale
    caps = {"l": "combat/left7.png", "b": "combat/body7.png", "r": "combat/right7.png"}
    for nm, rgb, a in (("red", (0.8, 0.05, 0.05), 1), ("blue", (0x31 / 255, 0x56 / 255, 0x8c / 255), 1), ("bg", (0, 0, 0), 0.5)):   # hbBgColor.a = hbAlpha * 0.5
        for k, f in caps.items():
            im = scaled(f, hb if k != "b" else 4, hb)
            add("hb_%s_%s" % (nm, k), tinted(im, rgb, a))
    for k, f in {"l": "combat/leftBg.png", "b": "combat/bodyBg.png", "r": "combat/rightBg.png"}.items():
        add("hb_shadow_%s" % k, tinted(scaled(f, hb if k != "b" else 4, hb), (0, 0, 0), 0.2))   # hbShadowColor.a: 0.2
    for k, f in caps.items(): add("led_%s" % k, scaled(f, 16 if k != "b" else 4, 16))   # the enemy turn's bar: white, tinted as drawn
    # Every Ironclad card's face, one small t3x each (romfs/cards/<id>.t3x: the hand size, then the inspect size), so
    # the 3DS loads only the cards in the deck or on offer (a sheet of all 75 would hold ~10 MB of linear memory).
    os.makedirs(os.path.join(romfs, "cards"), exist_ok=True)
    cdir = os.path.join(build, "cards"); os.makedirs(cdir, exist_ok=True)
    for cid, rec in by.items():
        if rec["color"] not in [c[2] for c in CLASSES] + ["COLORLESS", "CURSE"]: continue   # the classes'; colorless: the merchant's; curses: events; statuses (Wound, Burn, Void ...)
        fn = card_file(cid); out = os.path.join(romfs, "cards", fn + ".t3x")
        full = compose_card(assets, rec)
        bleed(card_size(full, 84, 109)).save(os.path.join(cdir, fn + "_s.png"))
        bleed(card_size(full, 175, 227)).save(os.path.join(cdir, fn + "_l.png"))
        with open(os.path.join(cdir, fn + ".t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n%s_s.png\n%s_l.png\n" % (fn, fn))
        tex3ds([TEX3DS, "-i", os.path.abspath(os.path.join(cdir, fn + ".t3s")), "-o", os.path.abspath(out)], cwd=cdir)
    # The locked cards' faces (the Card Library): one for each class, type and rarity, romfs/cards/locked_<COLOR>_<TYPE>_<RARITY>
    # (the colourless ones cover the empty cost orb of a card not met yet)
    for col in [c[2] for c in CLASSES] + ["COLORLESS"]:
        for ty in ("ATTACK", "SKILL", "POWER"):
            for ra in ("COMMON", "UNCOMMON", "RARE"):
                fn = "locked_%s_%s_%s" % (col, ty, ra); full = compose_card(assets, {"type": ty, "color": col, "rarity": ra}, locked=True)
                bleed(card_size(full, 84, 109)).save(os.path.join(cdir, fn + "_s.png"))
                bleed(card_size(full, 175, 227)).save(os.path.join(cdir, fn + "_l.png"))
                with open(os.path.join(cdir, fn + ".t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n%s_s.png\n%s_l.png\n" % (fn, fn))
                tex3ds([TEX3DS, "-i", os.path.abspath(os.path.join(cdir, fn + ".t3s")), "-o", os.path.abspath(os.path.join(romfs, "cards", fn + ".t3x"))], cwd=cdir)
    # The reward screens (CombatRewardScreen, RewardItem, CardRewardScreen, ProceedButton, DynamicBanner) at the bottom
    # screen's 0.3 of the game's 1080p (the sheet, item plates and icons) and the top screen's 400 / 1920 (the banner).
    add("rw_sheet", scaled("reward/rewardScreenSheet.png", round(612 * 0.3), round(716 * 0.3)))
    rwi = scaled("reward/rewardListItemPanel.png", 160, round(98 * 0.3))   # kPlateSX: 15% wider than the game's 139
    add("rw_item", rwi)                                   # white: RewardGlowEffect's additive copy
    add("rw_item_n", tinted(rwi, (0.5, 0.6, 0.6)))        # RewardItem.render multiplies: (0.5, 0.6, 0.6, 0.8), hovered (0.4, 0.6, 0.6, 1)
    add("rw_item_h", tinted(rwi, (0.4, 0.6, 0.6)))
    add("rw_item_f", tinted(rwi, (0.6, 1.0, 1.0)))        # the claim flash (additive)
    # the top screen's view of the focused reward: a hovered item plate at 0.6 (the bottom's x2, sharp) and the keyword
    # tip box at 278 px for its description
    add("rw_item_big", tinted(scaled("reward/rewardListItemPanel.png", round(464 * 0.6), round(98 * 0.6)), (0.4, 0.6, 0.6)))
    for part in ("Top", "Mid", "Bot"):
        add("rw_tip_" + part.lower(), scaled("tip/tip%s.png" % part, 278, 28))
    add("rw_gold_l", scaled("topPanel/panelGoldBag.png", 48, 48))     # the top screen's large view of the focused reward
    add("rw_card_l", scaled("reward/normalCardReward.png", 48, 48))
    add("rw_card", scaled("reward/normalCardReward.png", 20, 20))
    add("rw_card_boss", scaled("reward/bossCardReward.png", 20, 20))
    add("rw_gold", scaled("topPanel/panelGoldBag.png", 20, 20))
    add("rw_skip", scaled("reward/takeAll.png", round(512 * 0.3), round(256 * 0.3)))      # SkipCardButton (REWARD_SCREEN_TAKE_BUTTON)
    add("rw_banner", scaled("selectBanner.png", round(1112 * kTop), round(238 * kTop)))
    for nm, f in (("rw_proceed", "proceedButton"), ("rw_proceed_shadow", "proceedButtonShadow"), ("rw_proceed_outline", "proceedButtonOutline")):
        add(nm, scaled("topPanel/%s.png" % f, round(512 * 0.3 * 1.1), round(512 * 0.3 * 1.1)))
    orbs = sp.parse_atlas(os.path.join(assets, "orbs", "orb.atlas"))
    # --- each class's own sheet (gfx/char_<id>.t3x): EnergyOrb<Colour> (layers 1-5 turn, 6 the rim; the 'd' set when
    # out of energy) at 64 px, its gain flash (energy<Colour>VFX at 128 and a flipX copy), the [E] icon in card text at
    # the 9 / 12 px fonts' size, the rest site's shoulder images (on the scene's 1920 x 1136 canvas at 400 x 237, 3 px
    # down, cropped to the ink, as the campfire's layers) and the death screen's corpse at the top screen's scale.
    chr_names, chr_off = [], []
    for cid, folder, _, orbdir, vfx, eregion in CLASSES:
        cdir = os.path.join(build, "char_" + cid.lower()); os.makedirs(cdir, exist_ok=True)
        got = []
        def cadd(key, im, off=(0, 0)):
            bleed(im).save(os.path.join(cdir, key + ".png")); got.append((key, off))
        # EnergyOrbBlue's files are 1..5(d) and border (ImageMaster.ENERGY_BLUE_LAYER*); the others' layer1..6(d)
        lay = (lambda i, d="": "topPanel/blue/%s%s.png" % ("border" if i == 6 else i, d)) if orbdir == "blue" else (lambda i, d="": "topPanel/%s/layer%d%s.png" % (orbdir, i, d))
        if orbdir == "purple":   # EnergyOrbPurple: l1-l4 and the border at ORB_IMG_SCALE 1.15 (74 px); no spent set (l1 in GRAY)
            lay = lambda i, d="": "topPanel/purple/%s.png" % ("border" if i == 6 else "l%d" % min(i, 4))
            for i in range(1, 7): cadd("orb_%d" % i, scaled(lay(i), 74, 74))
            for i in range(1, 6): cadd("orb_%dd" % i, scaled(lay(1), 74, 74))
        else:
            for i in range(1, 7):   # 128 px art at 64; EnergyOrbGreen's rim (layer6) is 256 px, drawn at its own size: 128
                rs = Image.open(os.path.join(assets, "images", "ui", lay(i))).width // 2
                cadd("orb_%d" % i, scaled(lay(i), rs, rs))
            for i in range(1, 6): cadd("orb_%dd" % i, scaled(lay(i, "d"), 64, 64))
        cadd("orb_vfx", scaled("topPanel/%s.png" % vfx, 128, 128))
        cadd("orb_vfx_flip", scaled("topPanel/%s.png" % vfx, 128, 128).transpose(Image.FLIP_LEFT_RIGHT))
        eo, _ = sp.region_image(orbs, os.path.join(assets, "orbs"), eregion)
        cadd("card_energy_s", eo.convert("RGBA").resize((9, 9), Image.LANCZOS))
        cadd("card_energy_l", eo.convert("RGBA").resize((12, 12), Image.LANCZOS))
        for k in ("shoulder", "shoulder2"):
            sh = Image.open(os.path.join(assets, "images", "characters", folder, k + ".png")).convert("RGBA").resize((1920, 1136), Image.LANCZOS)
            im = sh.resize((400, 237), Image.LANCZOS)
            a = im.split()[3].point(lambda v: 255 if v > 3 else 0); bb = a.getbbox() or (0, 0, 1, 1)
            cadd(k, im.crop(bb), (bb[0], bb[1] + 3))
        cp = Image.open(os.path.join(assets, "images", "characters", folder, "corpse.png")).convert("RGBA")
        cadd("corpse", cp.resize((round(cp.width * 400 / 1920), round(cp.height * 400 / 1920)), Image.LANCZOS))
        if not chr_names: chr_names, chr_off = [k for k, _ in got], [o for _, o in got]
        assert [k for k, _ in got] == chr_names
        with open(os.path.join(cdir, "char.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("%s.png" % k for k in chr_names) + "\n")
        subprocess.check_call([TEX3DS, "-i", os.path.abspath(os.path.join(cdir, "char.t3s")), "-o", os.path.abspath(os.path.join(romfs, "gfx", "char_%s.t3x" % cid.lower()))], cwd=cdir)
    for k, f in {"l": "combat/blockLeft3.png", "b": "combat/blockBody3.png", "r": "combat/blockRight3.png"}.items():
        add("hb_block_%s" % k, tinted(scaled(f, hb if k != "b" else 4, hb), (0.6, 0.93, 0.98), 1))
        add("led_block_%s" % k, tinted(scaled(f, 16 if k != "b" else 4, 16), (0.6, 0.93, 0.98), 1))
    add("ui_reticle", scaled("combat/reticleCorner.png", 9, 9))
    # --- the game's fonts, baked at the sizes drawn (tools/bake_fonts.py): romfs/gfx/fonts.{t3x,bin}
    # a set for each script the languages are written in, only one of them loaded (the letters are alpha alone)
    import bake_fonts, lang_text
    texts = lang_text.Texts(assets)
    for which, langs in bake_fonts.SETS.items():
        font_names = bake_fonts.bake(assets, build, os.path.join(romfs, "gfx"), which, set().union(*(lang_text.letters(texts, l) for l in langs)))
        # more letters than one texture holds: the large faces in a second sheet (src/ui/font.cpp: F_BIG, F_BANNER, F_REG, F_LABEL)
        big = [n for n in font_names if which and n.split("_")[-1] in ("big", "banner", "reg", "label")]
        for sheet, part in (("fonts" + which, [n for n in font_names if n not in big]), ("fonts%s_big" % which, big)):
            if not part: continue
            with open(os.path.join(build, sheet + ".t3s"), "w") as f: f.write("--atlas -f %s -z auto\n" % ("a8" if which else "rgba") + "\n".join(n + ".png" for n in part) + "\n")
            tex3ds([TEX3DS, "-i", os.path.abspath(os.path.join(build, sheet + ".t3s")), "-o", os.path.abspath(os.path.join(romfs, "gfx", sheet + ".t3x"))], cwd=build)
    # --- t3s files and conversion
    with open(os.path.join(build, "scene.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("scene_%s.png" % k for k, _, _ in scene_layers) + "\n")
    with open(os.path.join(build, "sprites.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join(n + ".png" for n in names) + "\n")
    # --- the map sheet (DungeonMap / MapRoomNode / MapEdge art), shown by the map view at 0.3 of the game's size:
    # the room icons and their outlines, the edge dot, the bosses
    mp = os.path.join(ui, "map"); map_names = []
    def madd(nm, img):
        bleed(img).save(os.path.join(build, nm + ".png")); map_names.append(nm)
    # the parchment and renderMapBlender's patch over its joins: gfx/mapbg.t3x, at the size drawn (0.3 of 1920 = 576), cut to
    # the columns the two screens can show (72..504). Compressed (etc1a4): a megabyte, where rgba would take four.
    for nm, h_ in (("mapTop", 324), ("mapMid", 324), ("mapBot", 324), ("mapBlend", 154)):
        Image.open(os.path.join(mp, nm + ".png")).convert("RGBA").resize((576, h_), Image.LANCZOS).crop((72, 0, 504, h_)).save(os.path.join(build, "mapbg_" + nm + ".png"))
    with open(os.path.join(build, "mapbg.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("mapbg_%s.png" % n for n in ("mapTop", "mapMid", "mapBot", "mapBlend")) + "\n")
    def mul(im, rgb):                     # sb.setColor(c) then draw: the art multiplied by the colour
        r, g, b_, al = im.split()
        return Image.merge("RGBA", (r.point(lambda v: v * rgb[0] // 255), g.point(lambda v: v * rgb[1] // 255), b_.point(lambda v: v * rgb[2] // 255), al))
    # rooms as MapRoomNode draws an untaken one: the outline in OUTLINE_COLOR (8c8c80), the icon in NOT_TAKEN_COLOR (0.34)
    for nm in ("monster", "elite", "rest", "shop", "chest", "event"):
        icon = Image.open(os.path.join(mp, nm + ".png")).convert("RGBA")
        node = Image.alpha_composite(mul(Image.open(os.path.join(mp, nm + "Outline.png")).convert("RGBA"), (140, 140, 128)), mul(icon, (87, 87, 87)))
        madd("map_" + nm, node.resize((20, 20), Image.LANCZOS))
        madd("map_" + nm + "_raw", icon.resize((20, 20), Image.LANCZOS))
        # the Legend's copy: the art cropped to its own pixels and fitted to 13 px, drawn 1:1 (a 20 px canvas scaled up
        # left the picture a 12 px blur)
        art = icon.crop(icon.split()[3].getbbox()); k = 13 / max(art.size)
        madd("map_" + nm + "_leg", art.resize((max(1, round(art.width * k)), max(1, round(art.height * k))), Image.LANCZOS))
        # MapRoomNode's own two draws, kept white so the port tints them as the game's sb.setColor does (an exact
        # multiply): the whole 128 px canvas at 48 px, so the room's centre stays the image's centre
        madd("map_" + nm + "_ic", icon.resize((48, 48), Image.LANCZOS))
        madd("map_" + nm + "_ol", Image.open(os.path.join(mp, nm + "Outline.png")).convert("RGBA").resize((48, 48), Image.LANCZOS))
    # MAP_CIRCLE_1..5 (MapCircleEffect's frames; 5 also rings taken rooms), the 192 px canvas at 96 px, white
    for i in range(1, 6):
        madd("map_circle%d" % i, Image.open(os.path.join(mp, "circle%d.png" % i)).convert("RGBA").resize((96, 96), Image.LANCZOS))
    madd("map_dot", Image.open(os.path.join(mp, "dot1.png")).convert("RGBA").resize((5, 5), Image.LANCZOS))
    # Legend: legend2 (512 x 800) at the bottom screen's 240 / 1080 (DungeonMap's own scale for the panel)
    lg = Image.open(os.path.join(mp, "legend2.png")).convert("RGBA").resize((114, 178), Image.LANCZOS); lo = Image.new("RGBA", (114, 188))   # its paper 10 px longer, for the port's rows
    lo.paste(lg.crop((0, 0, 114, 66)), (0, 0)); lo.paste(lg.crop((0, 66, 114, 116)).resize((114, 60), Image.LANCZOS), (0, 66)); lo.paste(lg.crop((0, 116, 114, 178)), (0, 126)); madd("map_legend", lo)
    for nm in ("guardian", "hexaghost", "slime", "champ", "automaton", "collector", "awakened", "timeeater", "donu"):
        # renderBossIcon: the outline in white, the boss in NOT_TAKEN_COLOR over it
        boss = Image.alpha_composite(Image.open(os.path.join(mp, "bossOutline", nm + ".png")).convert("RGBA"), mul(Image.open(os.path.join(mp, "boss", nm + ".png")).convert("RGBA"), (87, 87, 87)))
        madd("map_boss_" + nm, boss.resize((154, 154), Image.LANCZOS))
    # drawing on the map (src/ui/mapink.inl): the legend's scroll cut narrow and long, the Ink Bottle in the map's ink and the
    # three keys' colours, the Pen Nib, and the map's own scribble and cross
    lg = Image.open(os.path.join(mp, "legend2.png")).convert("RGBA"); lg = lg.crop((56, 172, 490, 690)); lg = lg.resize((round(lg.width * 0.26), round(lg.height * 0.26)), Image.LANCZOS)
    lw = Image.new("RGBA", (62, lg.height)); lw.paste(lg.crop((0, 0, 31, lg.height)), (0, 0)); lw.paste(lg.crop((lg.width - 31, 0, lg.width, lg.height)), (31, 0))
    madd("map_inkroll", lw.crop((0, 0, 62, 40))); madd("map_inkroll_m", lw.crop((0, 40, 62, 96)).resize((62, 118), Image.LANCZOS)); madd("map_inkroll_f", lw.crop((0, 96, 62, lw.height)))   # its curl, its paper, its roll
    def fit(im, px):
        im = im.crop(im.split()[3].getbbox()); k = px / max(im.size); return pad_clear(shrink_clean(im, (max(1, round(im.width * k)), max(1, round(im.height * k)))))
    blot = sp.region_image(sp.parse_atlas(os.path.join(assets, "vfx", "vfx.atlas")), os.path.join(assets, "vfx"), "attack/poison")[0].convert("RGBA"); lit = blot.convert("L")
    blot = blot.split()[3].point(lambda v: max(0, min(255, (v - 110) * 3)))          # the poison's splash without its glow: a blot of ink
    for i, rgb in enumerate(((17, 34, 51), (170, 34, 51), (34, 119, 51), (34, 85, 153))):   # inkNib's colours
        im = Image.merge("RGBA", tuple(lit.point(lambda v, k=k: min(255, int(k * (0.8 + 0.4 * v / 255)))) for k in rgb) + (blot,)).rotate(-90 * i, expand=True)
        madd("map_ink%d" % i, fit(im, 25))
    madd("map_nib", fit(Image.open(os.path.join(assets, "images", "largeRelics", "penNib.png")).convert("RGBA"), 34))
    madd("map_rub", fit(Image.open(os.path.join(mp, "purgeWellIcon.png")).convert("RGBA"), 19))
    madd("map_cross", fit(Image.open(os.path.join(mp, "mapCompleteIcon.png")).convert("RGBA"), 17))
    with open(os.path.join(build, "map.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join(n + ".png" for n in map_names) + "\n")
    # Relics (AbstractRelic.img / outlineImg, 128 px, drawn untrimmed so each keeps its place in the frame), in
    # kRelicDefs order: gfx/relics.t3x holds every relic at the relic bar's size (0.34 of 128: the original's 72 px
    # spacing at the bar's 22) and then every outline; gfx/relics_l.t3x every relic at 0.5625 for the top screen.
    relic_rows = [ln.rstrip("\n").split("|") for ln in open(os.path.join(os.path.dirname(build.rstrip("/\\")), "gen", "relics.txt"), encoding="utf8")]
    relic_rows = [(r[0], r[3]) for r in relic_rows]
    rdir = os.path.join(assets, "images", "relics"); rs, rl = [], []
    for i, (rid, im_) in enumerate(relic_rows):
        def relic_img(sub):
            f = os.path.join(rdir, sub, im_) if sub else os.path.join(rdir, im_)
            return Image.open(f).convert("RGBA") if os.path.exists(f) else Image.new("RGBA", (128, 128))
        main_ = relic_img("")
        bleed(pad_clear(shrink_clean(main_, (44, 44)))).save(os.path.join(build, "relic_s%03d.png" % i)); rs.append("relic_s%03d.png" % i)
        bleed(shrink_clean(main_, (72, 72))).save(os.path.join(build, "relic_l%03d.png" % i)); rl.append("relic_l%03d.png" % i)
    for i, (rid, im_) in enumerate(relic_rows):
        f = os.path.join(rdir, "outline", im_)
        o = Image.open(f).convert("RGBA") if os.path.exists(f) else Image.new("RGBA", (128, 128))
        bleed(pad_clear(shrink_clean(o, (44, 44)))).save(os.path.join(build, "relic_o%03d.png" % i)); rs.append("relic_o%03d.png" % i)
    # gfx/../relics/<index>.t3x: a relic for the shop's close look, 200 px (from largeRelics' 256 px picture where the game has
    # one, else the 128) and the shelf's 54
    os.makedirs(os.path.join(build, "relics"), exist_ok=True); os.makedirs(os.path.join(romfs, "relics"), exist_ok=True)
    for i, (rid, im_) in enumerate(relic_rows):
        big = os.path.join(assets, "images", "largeRelics", im_); small = os.path.join(rdir, im_)
        src_ = Image.open(big if os.path.exists(big) else small).convert("RGBA") if os.path.exists(big) or os.path.exists(small) else Image.new("RGBA", (128, 128))
        for nm, px_ in (("l", 200), ("s", 54)): bleed(shrink_clean(src_, (px_, px_))).save(os.path.join(build, "relics", "%03d_%s.png" % (i, nm)))
        with open(os.path.join(build, "relics", "%03d.t3s" % i), "w") as f: f.write("--atlas -f rgba -z auto\n%03d_l.png\n%03d_s.png\n" % (i, i))
        tex3ds([TEX3DS, "-i", os.path.abspath(os.path.join(build, "relics", "%03d.t3s" % i)), "-o", os.path.abspath(os.path.join(romfs, "relics", "%03d.t3x" % i))], cwd=os.path.join(build, "relics"))
    # romfs/potions/<index in kPotionText>.t3x: a potion for the shop's and the Potion Lab's close look, the game's whole
    # 64 px art taken to the 100 px it is drawn at (the sheet's is 40); the rainbow one's liquid and glass after it
    os.makedirs(os.path.join(build, "potbig"), exist_ok=True); os.makedirs(os.path.join(romfs, "potions"), exist_ok=True)
    for i, parts in enumerate(big_pots):
        fs = []
        for j, im in enumerate(parts):
            r, g, b_, a = bleed(im).resize((100, 100), Image.BICUBIC).split()
            rgb = Image.merge("RGB", (r, g, b_)).filter(ImageFilter.UnsharpMask(radius=1.4, percent=70, threshold=2))
            Image.merge("RGBA", (*rgb.split(), a)).save(os.path.join(build, "potbig", "%02d_%d.png" % (i, j))); fs.append("%02d_%d.png" % (i, j))
        with open(os.path.join(build, "potbig", "%02d.t3s" % i), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join(fs) + "\n")
        tex3ds([TEX3DS, "-i", os.path.abspath(os.path.join(build, "potbig", "%02d.t3s" % i)), "-o", os.path.abspath(os.path.join(romfs, "potions", "%02d.t3x" % i))], cwd=os.path.join(build, "potbig"))
    with open(os.path.join(build, "relics.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join(rs) + "\n")
    with open(os.path.join(build, "relics_l.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join(rl) + "\n")
    for sheet in ("scene", "sprites", "map", "mapbg", "relics", "relics_l", "camp", "ghost", "orbs", "ach", "treasure", "shop", *("shop_" + l for l in SIGN_LANGS), "event", "options", "city", "beyond"):
        tex3ds([TEX3DS, "-i", os.path.abspath(os.path.join(build, sheet + ".t3s")), "-o", os.path.abspath(os.path.join(romfs, "gfx", sheet + ".t3x"))], cwd=build)
    # --- title sheets (TitleBackground, the main menu and the save slots): the title atlas's layers at the top screen's
    # scale (1920 -> 400), each on its original canvas, cropped to its ink with (x, y from the canvas top) and the
    # canvas height kept, so the 3DS places them from the libGDX y the game gives them. The sky (1920 x 1469) ends at
    # the top screen's foot; the lower screen shows mg3Bot (the Spire's base, under the PC frame), so the sky's last
    # rows run on down behind it. The clouds get their own sheet (too many for one 1024 texture).
    tp = sp.parse_atlas(os.path.join(assets, "title", "title.atlas"))
    tk = 400 / 1920
    def title_layer(nm, canvas, extra=0, above=0):
        im = canvas.resize((round(canvas.width * tk), round(canvas.height * tk)), Image.LANCZOS)
        if extra:   # run on down: the last row repeated (the sky behind the Spire's base, mg3Bot under the screen)
            ext = Image.new("RGBA", (im.width, im.height + extra)); ext.paste(im, (0, 0))
            row = im.crop((0, im.height - 1, im.width, im.height)).resize((im.width, extra))
            if extra <= 24: row = im.crop((0, im.height - extra, im.width, im.height)).transpose(Image.FLIP_TOP_BOTTOM)   # paint, not sky: mirrored, a repeated row shows as streaks
            ext.paste(row, (0, im.height)); im = ext
        if above:   # run on up: the first rows mirrored (mg3Top's cloud roof, over the top screen's edge as it slides)
            ext = Image.new("RGBA", (im.width, im.height + above)); ext.paste(im, (0, above))
            ext.paste(im.crop((0, 0, im.width, above)).transpose(Image.FLIP_TOP_BOTTOM), (0, 0)); im = ext
        a = im.split()[3].point(lambda v: 255 if v > 3 else 0); bb = a.getbbox() or (0, 0, 1, 1)
        return im.crop(bb), bb[0], bb[1] - above, round(canvas.height * tk)
    def fill_foot(c):
        # mg3Bot is unpainted at the bottom right: the atlas still holds the layers that stood before it (mg2 the dunes, mg1
        # the near ledge, fg the rocky clearing), which TitleBackground no longer loads. Their canvases share its foot
        out = c.copy()
        for nm2 in ("mg2", "mg1", "fg"):
            l = canvas_layer(tp, os.path.join(assets, "title"), nm2).convert("RGBA"); out.alpha_composite(l, (0, c.height - l.height))
        return out
    def title_roof(cv, H=248, D=44):
        # port: the storm over mg3Top for the opening pan, which starts a screen above the painting. Painted from the title's
        # own cloud pictures, each laid once at its own size in the storm's dark tones, nothing mirrored or repeated; the last
        # D rows lie over the painting and thin out, so the clouds cross its top edge
        import numpy as np, random
        from PIL import ImageFilter
        rg = random.Random(7); bg = Image.new("RGBA", cv.size, (48, 36, 42, 255)); bg.alpha_composite(cv.convert("RGBA"))
        small = np.asarray(bg.convert("RGB").resize((400, round(cv.height * tk)), Image.LANCZOS)).astype(float)
        edge = small[:10].mean(axis=0); k = np.ones(41) / 41
        edge = np.stack([np.convolve(np.pad(edge[:, c], 20, mode="edge"), k, mode="valid") for c in range(3)], axis=1)
        N = H + D; up = np.clip(H - np.arange(N), 0, H)[:, None, None]      # rows over the painting's edge
        w = np.clip(up / 110.0, 0, 1); w = w * w * (3 - 2 * w)
        tone = edge[None] * (1 - w) + np.array([45.0, 34.0, 41.0]) * w
        light = np.zeros((N, 400)); cover = np.zeros((N, 400))              # the clouds' light and shade, and where they lie
        names = ["topCloud%d" % i for i in range(1, 7)] + ["midCloud%d" % i for i in range(1, 13)]; rg.shuffle(names)
        for n, nm in enumerate(names):
            c = canvas_layer(tp, os.path.join(assets, "title"), nm).convert("RGBA"); c = c.crop(c.getbbox())
            W = rg.randint(230, 420); c = c.resize((W, max(8, round(c.height * W / c.width * rg.uniform(1.0, 1.5)))), Image.LANCZOS)
            c = c.rotate(rg.uniform(-9, 9), Image.BICUBIC, expand=True)
            x = round((n * 0.618 % 1) * 520 - 60 - c.width / 2); y = round((n + 0.5) / len(names) * (N + 10) - c.height / 2)
            t = Image.new("RGBA", (400, N), (0, 0, 0, 0)); t.paste(c, (x, y))
            q = np.asarray(t).astype(float); al = q[:, :, 3] / 255; lum = q[:, :, :3].mean(axis=2)
            if al.sum() < 50: continue
            m = (lum * al).sum() / al.sum(); sd = ((((lum - m) ** 2) * al).sum() / al.sum()) ** 0.5 + 1
            soft_a = np.asarray(Image.fromarray((al * 255).astype("uint8")).filter(ImageFilter.GaussianBlur(3))).astype(float) / 255 * al
            light = light * (1 - soft_a * 0.8) + (lum - m) / sd * soft_a * 0.8 + 0.12 * soft_a; cover = np.maximum(cover, soft_a)
        out = (tone + light[:, :, None] * np.array([13.0, 9.5, 9.5])) * (1 - 0.55 * np.clip((up - 30) / (H - 30.0), 0, 1))
        a = np.where(np.arange(N) < H - 1, 1.0, 0.0)[:, None] * np.ones((1, 400))
        fall = np.clip((N - np.arange(N)) / float(D), 0, 1)[:, None] ** 1.5
        a = np.maximum(a, cover * fall * 0.9); a = np.maximum(a, np.clip((H + 12 - np.arange(N)) / 13.0, 0, 1)[:, None])
        return Image.fromarray(np.dstack([np.clip(out, 0, 255), a * 255]).astype("uint8"), "RGBA")
    title_names, title_meta = [], []
    cloud_names, cloud_meta = [], []
    for key, nm in (("sky", "jpg/sky"), ("mg3Top", "mg3Top"), ("mg3Bot", "mg3Bot"), ("topGlow", "mg3TopGlow1"),
                    ("topGlow2", "mg3TopGlow2"), ("botGlow", "mg3BotGlow")):
        cv = canvas_layer(tp, os.path.join(assets, "title"), nm)
        im, ox, oy, ch = title_layer(nm, fill_foot(cv.convert("RGBA")) if key == "mg3Bot" else cv,
                                     {"sky": 260, "mg3Bot": 24}.get(key, 0), 24 if key == "mg3Top" else 0)
        bleed(im).save(os.path.join(build, "ti_" + key + ".png")); title_names.append(key); title_meta.append((ox, oy, ch))
    for i in range(1, 7):
        im, ox, oy, ch = title_layer("topCloud%d" % i, canvas_layer(tp, os.path.join(assets, "title"), "topCloud%d" % i))
        bleed(im).save(os.path.join(build, "cl_top%d.png" % i)); cloud_names.append("top%d" % i); cloud_meta.append((ox, oy, ch))
    for i in range(1, 13):
        im, ox, oy, ch = title_layer("midCloud%d" % i, canvas_layer(tp, os.path.join(assets, "title"), "midCloud%d" % i))
        bleed(im).save(os.path.join(build, "cl_mid%d.png" % i)); cloud_names.append("mid%d" % i); cloud_meta.append((ox, oy, ch))
    def title_img(key, im):
        bleed(im).save(os.path.join(build, "ti_" + key + ".png")); title_names.append(key); title_meta.append((0, 0, im.height))
    lg = Image.open(os.path.join(assets, "images", "ui", "title_logo", "eng.png")).convert("RGBA")
    title_img("logo", lg.resize((round(lg.width * tk), round(lg.height * tk)), Image.LANCZOS))
    cr = Image.open(os.path.join(assets, "images", "ui", "credits_logo", "eng.png")).convert("RGBA")   # CreditsScreen's logo, 720 px
    title_img("creditsLogo", cr.resize((round(cr.width * kTop), round(cr.height * kTop)), Image.LANCZOS))
    kd = canvas_layer(bp, os.path.join(assets, "bottomScene"), "mod/campfireKindling"); kd = kd.crop(kd.getbbox())   # port: the clearing's fire, as on the game's art print
    mc = Image.open(os.path.join(assets, "images", "megaCrit.png")).convert("RGBA")   # SplashScreen: 512 px, a third larger than to scale
    title_img("splash", mc.resize((154, 154), Image.LANCZOS))
    title_img("roof", title_roof(canvas_layer(tp, os.path.join(assets, "title"), "mg3Top")))
    title_img("logs", kd.resize((round(kd.width * 0.05), round(kd.height * 0.05)), Image.LANCZOS))
    vpa = sp.parse_atlas(os.path.join(assets, "vfx", "vfx.atlas"))
    for i in (1, 2, 3):   # TitleDustEffect (ImageMaster.SMOKE_1-3) and LogoFlameEffect (buffVFX1-3), at their own size
        title_img("smoke%d" % i, canvas_layer(vpa, os.path.join(assets, "vfx"), "env/smoke%d" % i))
        title_img("flame%d" % i, canvas_layer(vpa, os.path.join(assets, "vfx"), "buffVFX%d" % i))
    prof = os.path.join(ui, "profile")
    def ui_img(key, path, k):
        im = Image.open(path).convert("RGBA"); title_img(key, im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS))
    ui_img("slot", os.path.join(prof, "save_panel.png"), 0.45)          # SaveSlot: PROFILE_SLOT (800 x 260)
    for i in (1, 2, 3): ui_img("icon%d" % i, os.path.join(prof, "%d.png" % i), 0.45)   # PROFILE_A-C
    ui_img("rename", os.path.join(prof, "rename_button.png"), 0.36)
    ui_img("del", os.path.join(prof, "delete_button.png"), 0.36)
    ui_img("highlight", os.path.join(ui, "mainMenu", "menu_option_highlight.png"), 0.5)
    ui_img("warning", os.path.join(assets, "images", "vfx", "ui", "warning.png"), 0.5)   # WarningSignEffect
    ui_img("popup", os.path.join(ui, "option", "confirm.png"), 0.5)     # ConfirmPopup: OPTION_CONFIRM, OPTION_YES / NO
    ui_img("yes", os.path.join(ui, "option", "yes.png"), 0.5)
    ui_img("no", os.path.join(ui, "option", "no.png"), 0.5)
    # --- CharacterSelectScreen: the selected character's portrait (bgCharImg, 1920 x 1200) at the top screen's width,
    # and the CharacterOption buttons (220 x 220, with CHAR_OPT_HIGHLIGHT behind them) at 0.32 for the touch screen
    cs_names = []
    def cs_add(key, im):
        bleed(im).save(os.path.join(build, "cs_" + key + ".png")); cs_names.append(key)
    csd = os.path.join(ui, "charSelect")
    for cid in ("ironclad", "silent", "defect", "watcher")[:len(CLASSES)]:   # the packed classes', in PlayerClass order
        pt = Image.open(os.path.join(csd, cid + "Portrait.jpg")).convert("RGBA")
        cs_add("portrait_" + cid, pt.resize((400, round(pt.height * 400 / pt.width)), Image.LANCZOS))
    for key in ("ironclad", "silent", "defect", "watcher", "locked", "highlight"):
        b = Image.open(os.path.join(csd, key + "Button.png")).convert("RGBA")
        cs_add(key, b.resize((round(b.width * 0.32), round(b.height * 0.32)), Image.LANCZOS))
    # the touch screen's boxes: the save slot's panel and Take All's pill (idle, lit), drawn there in slices at any size
    for key, f2, k in (("slot", "profile/save_panel.png", 0.24), ("pill", "reward/takeAllUsed.png", 0.36), ("pill_lit", "reward/takeAll.png", 0.36)):
        b = Image.open(os.path.join(ui, f2)).convert("RGBA"); b = b.crop(b.getbbox())
        cs_add(key, b.resize((round(b.width * k), round(b.height * k)), Image.LANCZOS))
    # --- the Compendium (MenuPanelScreen's three MainMenuPanelButtons, ColorTabBar's tabs), on the same sheet
    mmd = os.path.join(ui, "mainMenu")
    for key, f2 in (("panel_blue", "menuPanel.png"), ("panel_beige", "menuPanel2.png"), ("panel_red", "menuPanel3.png"), ("panel_gray", "menuPanel4.png"), ("panel_frame", "menuPanelFrame.png")):
        b = Image.open(os.path.join(mmd, f2)).convert("RGBA"); cs_add(key, b.resize((round(b.width * 0.25), round(b.height * 0.25)), Image.LANCZOS))
    for key, f2 in (("p_card", "card.jpg"), ("p_relic", "relics.jpg"), ("p_potion", "potion.jpg"), ("p_charstat", "charstat.jpg"), ("p_history", "history.jpg"),
                    ("p_standard", "standard.jpg"), ("p_daily", "daily.jpg"), ("p_loop", "loop.jpg"), ("p_game", "gamesettings.jpg"), ("p_input", "input_settings.jpg"), ("p_credits", "credits.jpg"), ("p_lock", "lock.png")):
        b = Image.open(os.path.join(mmd, "portrait", f2)).convert("RGBA"); cs_add(key, b.resize((round(b.width * 0.25), round(b.height * 0.25)), Image.LANCZOS))
    for key in ("red", "green", "blue", "purple", "colorless", "curse"):
        b = Image.open(os.path.join(ui, "cardlibrary", key + "Tab.png")).convert("RGBA"); cs_add("tab_" + key, b.resize((round(b.width * 0.27), round(b.height * 0.27)), Image.LANCZOS))
    for key, f2 in (("left", "tinyLeftArrow.png"), ("right", "tinyRightArrow.png")):   # the ascension level's arrows
        cs_add(key, Image.open(os.path.join(csd, f2)).convert("RGBA").resize((24, 24), Image.LANCZOS))
    # --- the run modifiers' icons (images/ui/run_mods, 64 x 64) and the blights (images/blights, 128 x 128, with their
    # outlines): gfx/modes.t3x, loaded by the Custom and Daily screens and by a run that has any
    mo_names = []
    def mo_add(key, im):
        bleed(im).save(os.path.join(build, "mo_" + key + ".png")); mo_names.append(key)
    for i, (_, f2) in enumerate(RUN_MODS):
        im = Image.open(os.path.join(ui, "run_mods", f2)).convert("RGBA")
        mo_add("mod%d_s" % i, im.resize((18, 18), Image.LANCZOS)); mo_add("mod%d_l" % i, im.resize((48, 48), Image.LANCZOS))
    for i, (_, f2) in enumerate(BLIGHTS):
        im = Image.open(os.path.join(assets, "images", "blights", f2)).convert("RGBA")
        ol = Image.open(os.path.join(assets, "images", "blights", "outline", f2)).convert("RGBA")
        mo_add("bl%d_s" % i, im.resize((38, 38), Image.LANCZOS)); mo_add("bl%d_o" % i, ol.resize((38, 38), Image.LANCZOS)); mo_add("bl%d_l" % i, im.resize((100, 100), Image.LANCZOS))
    with open(os.path.join(build, "modes.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("mo_%s.png" % k for k in mo_names) + "\n")
    # port: the paintings behind the Play and Statistics panels' top screen (event art, 8 px past the screen's sides for the 3D shift)
    for key, f2, y0 in (("play", "secretPortal", 0), ("stats", "cursedTome", 0), ("settings", "blacksmith", 150)):
        Image.open(os.path.join(assets, "images", "events", f2 + ".jpg")).convert("RGBA").crop((0, y0, 600, y0 + 360)).resize((416, 250), Image.LANCZOS).save(os.path.join(build, "pbg_%s.png" % key))
    with open(os.path.join(build, "panelbg.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\npbg_play.png\npbg_stats.png\npbg_settings.png\n")
    with open(os.path.join(build, "charsel.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("cs_%s.png" % k for k in cs_names) + "\n")
    with open(os.path.join(build, "title.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("ti_%s.png" % k for k in title_names) + "\n")
    with open(os.path.join(build, "clouds.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("cl_%s.png" % k for k in cloud_names) + "\n")
    # --- the tutorial. FtueTip's panel (ftue.png, 622 x 284) at 0.55, where its fonts land on the port's (the header's
    # topPanelInfoFont 26 -> 14, F_BOLD; the body's tipBodyFont 22 -> 12, F_BODY); the Got It brush (210 x 52) at 0.8
    # for a tap target; MultiPageFtue's three pictures (760 x 580) at 0.36 for the top screen; ConfirmPopup's art for
    # DungeonTransitionScreen's SKIP_FTUE question (the home sheet is freed by then).
    tip_dir = os.path.join(ui, "tip"); ftue_names = []
    for key, f, k in (("panel", os.path.join(tip_dir, "ftue.png"), 0.55), ("gotit", os.path.join(tip_dir, "ftueButton.png"), 0.8),
                      ("t1", os.path.join(tip_dir, "t1.png"), 0.36), ("t2", os.path.join(tip_dir, "t2.png"), 0.36), ("t3", os.path.join(tip_dir, "t3.png"), 0.36),
                      ("popup", os.path.join(ui, "option", "confirm.png"), 0.5), ("yes", os.path.join(ui, "option", "yes.png"), 0.5), ("no", os.path.join(ui, "option", "no.png"), 0.5),
                      # UpgradeHammerImprintEffect's imprint at Settings.scale (the room's 400 / 1920), for the shared card
                      # effects (the main sheet is full; this one is always loaded)
                      ("hammer", None, 400 / 1920)):
        im = canvas_layer(vp, os.path.join(assets, "vfx"), "ui/hammerImprint").convert("RGBA") if f is None else Image.open(f).convert("RGBA")
        bleed(im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)).save(os.path.join(build, "ft_" + key + ".png")); ftue_names.append(key)
    # DeathScreen (this sheet is always loaded): the Ironclad's corpse.png (playDeathAnimation) at the room's 400 / 1920,
    # DeathScreenFloatyEffect's DEATH_VFX_1-6 (env/death1-6) at native size (drawn 12-20x the game's scale), and
    # ReturnToMenuButton's DYNAMIC_BTN_IMG2 (topPanel/buttonL.png, its ink 134..378 x 211..301) at 0.5 for a tap target
    def ft_add(key, im):
        bleed(im).save(os.path.join(build, "ft_" + key + ".png")); ftue_names.append(key)
    for i in range(1, 7):
        ft_add("death%d" % i, sp.region_image(vp, os.path.join(assets, "vfx"), "env/death%d" % i)[0].convert("RGBA"))   # packedWidth: the trimmed region
    bl = Image.open(os.path.join(ui, "topPanel", "buttonL.png")).convert("RGBA").crop((134, 211, 378, 301))
    ob = Image.open(os.path.join(assets, "images", "monsters", "theCity", "automaton", "orb.png")).convert("RGBA")   # BronzeOrb's img
    ft_add("orb", ob.resize((round(ob.width * 400 / 1920), round(ob.height * 400 / 1920)), Image.LANCZOS))
    ft_add("menuBtn", bl.resize((round(bl.width * 0.5), round(bl.height * 0.5)), Image.LANCZOS))
    # The unlock screens: ConeEffect's CONE_1-3 (cone7-9, their packed regions) at the room's 400 / 1920, the note line's
    # unlockBlur.png, and the locked relic (RELIC_LOCK and its outline) on the large relics' 72 px canvas
    for nm in ("cone7", "cone8", "cone9"):
        im = sp.region_image(vp, os.path.join(assets, "vfx"), nm)[0].convert("RGBA")
        ft_add(nm, im.resize((round(im.width * 400 / 1920), round(im.height * 400 / 1920)), Image.LANCZOS))
    im = Image.open(os.path.join(ui, "unlockBlur.png")).convert("RGBA")
    ft_add("unlockBlur", im.resize((250, 65), Image.LANCZOS))
    for nm, f in (("lock", "lock.png"), ("lockOutline", os.path.join("outline", "lock.png"))):
        ft_add(nm, Image.open(os.path.join(assets, "images", "relics", f)).convert("RGBA").resize((72, 72), Image.LANCZOS))
    with open(os.path.join(build, "ftue.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("ft_%s.png" % k for k in ftue_names) + "\n")
    # --- the event backdrop (AbstractScene.renderEventRoom: the scene atlas's "event", drawn over the whole screen
    # instead of the dungeon for the dialog events), the 1920 x 1136 canvas at the top screen's 400 x 240, opaque
    evbg = canvas_layer(bp, os.path.join(assets, "bottomScene"), "event").resize((400, 240), Image.LANCZOS)
    bleed(evbg).save(os.path.join(build, "evbg_bg.png"))
    evc = canvas_layer(sp.parse_atlas(os.path.join(assets, "cityScene", "scene.atlas")), os.path.join(assets, "cityScene"), "event").resize((400, 240), Image.LANCZOS)
    bleed(evc).save(os.path.join(build, "evbg_city.png"))   # index 1: TheCityScene's
    evb = canvas_layer(sp.parse_atlas(os.path.join(assets, "beyondScene", "scene.atlas")), os.path.join(assets, "beyondScene"), "event").resize((400, 240), Image.LANCZOS)
    bleed(evb).save(os.path.join(build, "evbg_beyond.png"))   # index 2: TheBeyondScene's
    with open(os.path.join(build, "eventbg.t3s"), "w") as f: f.write("--atlas -f rgb565 -z auto\nevbg_bg.png\nevbg_city.png\nevbg_beyond.png\n")
    # --- the Ironclad's powers' icons (the main sheet is full): small at i, big (FlashPowerEffect) at i + len; the port
    # addresses them as spr::kPowExtra + index through img(g_sheet, ..)
    pw_pages2 = sp.parse_atlas(os.path.join(assets, "powers", "powers.atlas")); pow_names = []
    big_names = []                  # FlashPowerEffect draws the 128 px icon at 3x: 80 px here. gfx/powbig.t3x, both lists in order
    for region in POWER_ICONS + RED_POWER_ICONS:
        img, _ = sp.region_image(pw_pages2, os.path.join(assets, "powers"), "128/" + region)
        img = img.convert("RGBA"); bb = img.getbbox(); img = img.crop(bb) if bb else img
        bleed(img.resize((max(1, round(img.width * 0.625)), max(1, round(img.height * 0.625))), Image.LANCZOS)).save(os.path.join(build, "pwbig_%s.png" % region)); big_names.append(region)
    with open(os.path.join(build, "powbig.t3s"), "w") as f: f.write("--atlas -f rgba4 -z auto\n" + "\n".join("pwbig_%s.png" % k for k in big_names) + "\n")
    for big in (False,):
        for region in RED_POWER_ICONS:
            img, _ = sp.region_image(pw_pages2, os.path.join(assets, "powers"), "128/" + region)
            img = img.convert("RGBA"); bb = img.getbbox(); img = img.crop(bb) if bb else img
            size = 40 if big else 12; k = size / max(img.width, img.height)
            bleed(img.resize((max(1, round(img.width * k)), max(1, round(img.height * k))), Image.LANCZOS)).save(os.path.join(build, "pw_%s%s.png" % ("b_" if big else "", region)))
            pow_names.append(("b_" if big else "") + region)
    with open(os.path.join(build, "powers.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("pw_%s.png" % k for k in pow_names) + "\n")
    # --- The Ending (Act 4): gfx/ending.t3x, always loaded (addressed as spr::kEndExtra + index through img(g_sheet, ..)):
    # TheEndingScene's room and campfire backgrounds, the top bar's key slots and keys (64 px art; s at the bar icons'
    # 22 px, l whole for ObtainKeyEffect), the keys as rewards, RELIC_LINKED at the reward plates' 0.3, FLAME_ANIM_1-6
    # (the burning elite's flames on the map), WOBBLY_ORB_VFX, the Heart's map icon and DefectVictoryEyesEffect's eyes
    end_names = []; ebase = os.path.join(assets, "endingScene"); ep = sp.parse_atlas(os.path.join(ebase, "scene.atlas"))
    def end_add(key, im):
        bleed(im).save(os.path.join(build, "end_" + key + ".png")); end_names.append("end_" + key)
    for key, nm in (("bg", "bg"), ("campBg", "campfire")):
        full = Image.new("RGBA", (400, 240), (0, 0, 0, 255)); full.paste(canvas_layer(ep, ebase, nm).convert("RGBA").resize((400, 237), Image.LANCZOS), (0, 3)); end_add(key, full)
    for key, f in (("slots", "key_slots"), ("red", "key_red"), ("green", "key_green"), ("blue", "key_blue")):
        kim = Image.open(os.path.join(ui, "topPanel", f + ".png")).convert("RGBA")
        end_add(key + "_s", kim.resize((22, 22), Image.LANCZOS)); end_add(key + "_l", kim)
        if key in ("green", "blue"):
            cut_ = kim.crop(kim.getbbox()); sq = Image.new("RGBA", (max(cut_.size),) * 2, (0, 0, 0, 0)); sq.paste(cut_, ((sq.width - cut_.width) // 2, (sq.height - cut_.height) // 2))
            end_add(key + "_rw", sq.resize((20, 20), Image.LANCZOS)); end_add(key + "_rwl", sq.resize((48, 48), Image.LANCZOS))
    end_add("link", Image.open(os.path.join(ui, "reward", "relic_link.png")).convert("RGBA").resize((38, 38), Image.LANCZOS))
    for i in range(6): end_add("flame%d" % (i + 1), Image.open(os.path.join(assets, "images", "vfx", "map", "flame_1_%d.png" % i)).convert("RGBA").resize((64, 64), Image.LANCZOS))
    end_add("orb", Image.open(os.path.join(assets, "images", "vfx", "orb.png")).convert("RGBA"))
    boss = Image.alpha_composite(Image.open(os.path.join(mp, "bossOutline", "heart.png")).convert("RGBA"), mul(Image.open(os.path.join(mp, "boss", "heart.png")).convert("RGBA"), (87, 87, 87)))
    end_add("boss_heart", boss.resize((154, 154), Image.LANCZOS))
    end_add("eyes", Image.open(os.path.join(assets, "images", "vfx", "defect", "eyes2.png")).convert("RGBA").resize((320, 112), Image.LANCZOS))
    with open(os.path.join(build, "ending.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("%s.png" % k for k in end_names) + "\n")
    # DoorUnlockScreen: gfx/door.t3x, loaded while it is up. Every piece is 1920 x 1200 art drawn at the screen's middle:
    # packed at 400 / 1920 and cut to its ink, with the cut's place on the 400 x 250 canvas (spr::door::kOffset)
    door_layers = []
    for nm in ("door_left", "door_right", "circle_left", "circle_right", "lock_red", "lock_green", "lock_blue", "glow_red", "glow_green", "glow_blue"):
        im = Image.open(os.path.join(ui, "door", nm + ".png")).convert("RGBA").resize((400, 250), Image.LANCZOS)
        bb = im.split()[3].point(lambda v: 255 if v > 3 else 0).getbbox() or (0, 0, 1, 1)
        bleed(im.crop(bb)).save(os.path.join(build, "door_%s.png" % nm)); door_layers.append((nm, bb[0], bb[1]))
    with open(os.path.join(build, "door.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("door_%s.png" % k for k, _, _ in door_layers) + "\n")
    # RunHistoryScreen: gfx/history.t3x, loaded while it is up. The path's icons (64 px, drawn at 48 of 1080, twice that under
    # the pointer): _s at the port's 20 px, _l at 40; TinyCard's layers at 20 px, the tinted ones apart
    his_names = []
    def his_add(key, im): bleed(im).save(os.path.join(build, "his_%s.png" % key)); his_names.append(key)
    his_add("timer", Image.open(os.path.join(ui, "timerIcon.png")).convert("RGBA").resize((18, 18), Image.LANCZOS))   # TIMER_ICON
    for key, f_ in (("monster", "monster"), ("elite", "elite"), ("event", "unknown"), ("boss", "boss"), ("chest", "chest"), ("bosschest", "bosschest"),
                    ("rest", "rest"), ("shop", "shop"), ("umonster", "unknownMonster"), ("ushop", "unknownShop"), ("uchest", "unknownChest")):
        im = Image.open(os.path.join(ui, "runHistory", "mapIcons", f_ + ".png")).convert("RGBA")
        if key[0] != "u": im = im.crop((4, 4, 44, 44))   # their empty margin: a fifth larger here (the ? pairs fill the frame)
        his_add(key + "_s", im.resize((20, 20), Image.LANCZOS)); his_add(key + "_l", im.resize((40, 40), Image.LANCZOS))
    for key, f_ in (("tc_back", "cardBack"), ("tc_desc", "descBox"), ("tc_pshadow", "portraitShadow"), ("tc_attack", "attackPortrait"), ("tc_skill", "skillPortrait"),
                    ("tc_power", "powerPortrait"), ("tc_bshadow", "bannerShadow"), ("tc_banner", "banner")):
        his_add(key, Image.open(os.path.join(assets, "images", "tinyCards", f_ + ".png")).convert("RGBA").resize((20, 20), Image.LANCZOS))
    with open(os.path.join(build, "history.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("his_%s.png" % k for k in his_names) + "\n")
    # Cutscene (TrueVictoryRoom): gfx/cut_<class>.t3x, the class's background and three panels, whole at 400 x 248
    # (drawn 1920 x 1190 in the game), loaded while it plays
    cut_sheets = []
    for (cid, _, _, _, _, _), bg_, stem in zip(CLASSES, ("redBg", "greenBg", "blueBg", "purpleBg"), ("ironclad", "silent", "defect", "watcher")):
        fs = []
        for i, f_ in enumerate((bg_ + ".jpg", stem + "1.png", stem + "2.png", stem + "3.png")):
            im = Image.open(os.path.join(assets, "images", "scenes", f_)).convert("RGBA").resize((400, 248), Image.LANCZOS)
            n = "cut_%s_%d.png" % (cid.lower(), i); bleed(im).save(os.path.join(build, n)); fs.append(n)
        with open(os.path.join(build, "cut_%s.t3s" % cid.lower()), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join(fs) + "\n")
        cut_sheets.append("cut_" + cid.lower())
    with open(os.path.join(build, "potions.t3s"), "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join("%s.png" % k for k in pot_names) + "\n")
    for sheet in ["title", "clouds", "ftue", "eventbg", "powers", "powbig", "potions", "charsel", "ending", "door", "history", "modes", "panelbg"] + cut_sheets:
        tex3ds([TEX3DS, "-i", os.path.abspath(os.path.join(build, sheet + ".t3s")), "-o", os.path.abspath(os.path.join(romfs, "gfx", sheet + ".t3x"))], cwd=build)
    # Everything below again for each language: its text goes to romfs/lang (tools/lang_text.py), the header keeps English
    kw_rows = texts.most_keywords()
    def write_header(f, lang):
        eng = lambda name: texts.load("eng", name)
        loc = lambda name: texts.load(lang, name)
        f.write("// GENERATED by tools/pack_proto.py: indices into gfx/sprites.t3x (same order as the sheet).\n#pragma once\nnamespace spr {\nenum {\n")
        for i, n in enumerate(names): f.write("    %s = %d,\n" % (n.replace("-", "_"), i))
        f.write("    COUNT = %d\n};\n" % len(names))
        f.write("namespace scene {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, (k, _, _) in enumerate(scene_layers)) + "};\n")
        f.write("inline constexpr short kOffset[][2] = {" + ", ".join("{%d, %d}" % (x, y) for _, x, y in scene_layers) + "};\n}\n")
        for ns, nms, meta in (("title", title_names, title_meta), ("clouds", cloud_names, cloud_meta)):
            f.write("namespace %s {\nenum {\n" % ns + "".join("    %s = %d,\n" % (k, i) for i, k in enumerate(nms)) + "};\n")
            f.write("inline constexpr short kPlace[][3] = {" + ", ".join("{%d, %d, %d}" % m for m in meta) + "};   // x, y on the canvas, canvas height\n}\n")
        f.write("namespace ftue {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, k in enumerate(ftue_names)) + "};\n}\n")
        f.write("namespace history {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, k in enumerate(his_names)) + "};\n}\n")
        f.write("namespace charsel {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, k in enumerate(cs_names)) + "};\n}\n")
        f.write("inline constexpr int kBigExtra = 60000;   // + index into gfx/powbig.t3x: the main sheet's power icons, then kRedPowerIcon's, at 80 / 128\n")
        f.write("inline constexpr int kPowExtra = 20000;   // + index into gfx/powers.t3x (img(g_sheet, ..) routes there)\n")
        f.write("inline constexpr int kPotExtra = 30000;   // + index into gfx/potions.t3x (img(g_sheet, ..) routes there)\n")
        f.write("inline constexpr int kChrExtra = 40000;   // + index into the run's class sheet gfx/char_<id>.t3x (img(g_sheet, ..) routes there)\n")
        f.write("enum {\n" + "".join("    %s = %d,\n" % (k, 40000 + i) for i, k in enumerate(chr_names)) + "};\n")
        f.write("inline constexpr short kChrOffset[][2] = {" + ", ".join("{%d, %d}" % o for o in chr_off) + "};   // the shoulders' place on the 400 x 240 top screen\n")
        f.write("enum {\n" + "".join("    %s = %d,\n" % (k, 30000 + i) for i, k in enumerate(pot_names)) + "};\n")
        f.write("inline constexpr int kEndExtra = 50000;   // + index into gfx/ending.t3x (img(g_sheet, ..) routes there)\n")
        f.write("enum {\n" + "".join("    %s = %d,\n" % (k, 50000 + i) for i, k in enumerate(end_names)) + "};\n")
        f.write("namespace door {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, (k, _, _) in enumerate(door_layers)) + "};\n")
        f.write("inline constexpr short kOffset[][2] = {" + ", ".join("{%d, %d}" % (x, y) for _, x, y in door_layers) + "};   // on the 400 x 250 canvas\n}\n")
        f.write("inline constexpr const char* kRedPowerIcon[%d] = {%s};   // small at kPowExtra + i\ninline constexpr int kMainPowers = %d;\n"
                % (len(RED_POWER_ICONS), ", ".join(json.dumps(x) for x in RED_POWER_ICONS), len(POWER_ICONS)))
        tut = loc("tutorials")
        for cname, key in (("MainTut", "Main Tutorial"), ("FtueTips", "FTUE Tips"), ("PlayerTips", "Player Tips"), ("ShuffleTip", "Shuffle Tip"),
                           ("RelicTip", "Relic Tip"), ("PotionTip", "Potion Tip"), ("RewardsTip", "Rewards Tip"), ("RandomTips", "Random Tips")):
            for part in ("TEXT", "LABEL"):
                tx = tut[key].get(part, []) or [""]
                f.write("inline constexpr const char* kTut%s%s[%d] = {%s};\n" % (cname, part.capitalize(), len(tx), ", ".join(json.dumps(t) for t in tx)))
        ttl = loc("ui")
        ach = loc("achievements")
        for cname, key in (("kCardLibText", "CardLibraryScreen"), ("kSortText", "CardLibSortHeader"), ("kRelicViewText", "RelicViewScreen"), ("kPotionViewText", "PotionViewScreen"),
                           ("kMenuPanelsText", "MenuPanels"), ("kSingleCardViewText", "SingleCardViewPopup"),
                           ("kRunHistoryText", "RunHistoryScreen"), ("kRunPathText", "RunHistoryPathNodes"), ("kMixedCombatNames", "RunHistoryMonsterNames")):
            tx = ttl[key]["TEXT"]
            f.write("inline constexpr const char* %s[%d] = {%s};\n" % (cname, len(tx), ", ".join(json.dumps(t) for t in tx)))
        # AchievementGrid: its items (key, NAMES / TEXT, hidden: "???" until unlocked, NAMES[26] / TEXT[26]); sprite 2i
        # locked, 2i + 1 unlocked in gfx/ach.t3x
        ag = ach["AchievementGrid"]
        f.write("struct AchItem { const char* key; const char* name; const char* desc; bool hidden; };\ninline constexpr AchItem kAchItems[%d] = {\n" % len(ACH_ITEMS))
        for key, ni, imgu, hid in ACH_ITEMS: f.write("    {%s, %s, %s, %s},\n" % (json.dumps(key), json.dumps(ag["NAMES"][ni]), json.dumps(ag["TEXT"][ni]), "true" if hid else "false"))
        f.write("};\ninline constexpr const char* kAchHiddenName = %s;\ninline constexpr const char* kAchHiddenText = %s;\n" % (json.dumps(ag["NAMES"][26]), json.dumps(ag["TEXT"][26])))
        for cname, key, part in (("kCharStatText", "CharStat", "TEXT"), ("kStatsScreenNames", "StatsScreen", "NAMES"), ("kStatsScreenText", "StatsScreen", "TEXT")):
            tx = ach[key][part]
            f.write("inline constexpr const char* %s[%d] = {%s};\n" % (cname, len(tx), ", ".join(json.dumps(t) for t in tx)))
        chj = loc("characters")
        f.write("inline constexpr const char* kIroncladName = %s;\ninline constexpr const char* kIroncladFlavor = %s;\n" % (json.dumps(chj["Ironclad"]["NAMES"][0]), json.dumps(chj["Ironclad"]["TEXT"][0])))
        # every character's name and flavour (characters.json, PlayerClass order) and AbstractPlayer's titles (getTitle: TEXT[1 + class])
        cls_keys = ("Ironclad", "Silent", "Defect", "Watcher")
        f.write("inline constexpr const char* kCharName[4] = {%s};\n" % ", ".join(json.dumps(chj[k]["NAMES"][0]) for k in cls_keys))
        f.write("inline constexpr const char* kCharFlavor[4] = {%s};\n" % ", ".join(json.dumps(chj[k]["TEXT"][0]) for k in cls_keys))
        apt = loc("ui")["AbstractPlayer"]["TEXT"]
        f.write("inline constexpr const char* kPlayerText[%d] = {%s};\n" % (len(apt), ", ".join(json.dumps(t) for t in apt)))
        for cname, key in (("kMainMenuText", "MainMenuScreen"), ("kMenuButtonText", "MenuButton"), ("kSaveSlotText", "SaveSlot"),
                           ("kSaveSlotScreenText", "SaveSlotScreen"), ("kRenameText", "RenamePanel"), ("kDeletePopupText", "DeletePopup"),
                           ("kDungeonTransitionText", "DungeonTransitionScreen"), ("kConfirmPopupText", "ConfirmPopup"), ("kCombatRewardText", "CombatRewardScreen"),
                           ("kRoomText", "AbstractRoom"), ("kSettingsScreenText", "SettingsScreen"), ("kGameSavedText", "GameSavedEffect"),
                           ("kOptionsText", "OptionsPanel"), ("kInputText", "InputSettingsScreen"), ("kAbandonRunText", "AbandonRunButton"), ("kExitGameText", "ExitGameButton"), ("kLanguageText", "LanguageDropdown"),
                           ("kCharSelectText", "CharacterSelectScreen"), ("kAscText", "AscensionModeDescriptions"), ("kAscLevelText", "AscensionTextEffect"), ("kAscUnlockText", "AscensionUnlockEffect"), ("kCharOptionText", "CharacterOption"), ("kSeedPanelText", "SeedPanel"), ("kReprogramText", "ReprogramAction"),
                           ("kWishText", "WishAction"), ("kUnlockText", "UnlockScreen"), ("kNewUnlockText", "UnlockTextEffect"),
                           ("kUnlockConfirmText", "Unlock Confirm Button"), ("kRelicPopupText", "SingleViewRelicPopup"), ("kSignatureMoveText", "SignatureMoveMessage"), ("kVictoryText", "VictoryScreen"), ("kRewardLinkText", "RewardItem"),
                           ("kCustomText", "CustomModeScreen"), ("kDailyText", "DailyScreen"), ("kTopPanelText", "TopPanel")):
            tx = ttl[key]["TEXT"]
            f.write("inline constexpr const char* %s[%d] = {%s};\n" % (cname, len(tx), ", ".join(json.dumps(t) for t in tx)))
        rmj = loc("run_mods")
        blj = loc("blights")
        f.write("struct RunModText { const char* id; const char* name; const char* desc; };   // icons: gfx/modes.t3x, 2i small and 2i + 1 large\n")
        f.write("inline constexpr RunModText kRunMods[%d] = {\n%s};\n" % (len(RUN_MODS), "".join("    {%s, %s, %s},\n" % (json.dumps(k), json.dumps(rmj[k]["NAME"]), json.dumps(rmj[k]["DESCRIPTION"])) for k, _ in RUN_MODS)))
        f.write("struct BlightText { const char* id; const char* name; const char* desc[4]; };   // icons: kBlightIcon + 3i small, outline, large\n")
        f.write("inline constexpr int kBlightIcon = %d;\n" % (2 * len(RUN_MODS)))
        f.write("inline constexpr BlightText kBlights[%d] = {\n%s};\n" % (len(BLIGHTS), "".join("    {%s, %s, {%s}},\n" % (json.dumps(k), json.dumps(blj[k]["NAME"]), ", ".join(json.dumps(t) for t in (blj[k]["DESCRIPTION"] + [""] * 4)[:4])) for k, _ in BLIGHTS)))
        # CreditsScreen: its sections in the order it adds them (a PC build: no PORTING, PUBLISHING, KAKEHASHI), each a
        # header then its names
        crj = loc("credits")
        cr_order = ["DEV", "OPS", "SOUND", "VOICE", "PORTRAITS", "ILLUSTRATION", "ANIMATION"] + ["LOC_" + x for x in
                    "ZHS ZHT DEU DUT EPO FIN FRA GRE IND ITA JPN KOR NOR POL PTB RUS SPA SRB THA TUR UKR VIE ADDITIONAL".split()] + ["TEST", "SPECIAL"]
        cr_lines = []
        for k in cr_order:
            cr_lines.append((crj[k]["HEADER"], 1))
            cr_lines += [(n, 0) for n in crj[k].get("NAMES", [])]
        f.write("struct CreditLine { const char* text; bool header; };\n")
        f.write("inline constexpr CreditLine kCreditLines[%d] = {%s};\n" % (len(cr_lines), ", ".join("{%s, %s}" % (json.dumps(t), "true" if h else "false") for t, h in cr_lines)))
        f.write("inline constexpr const char* kCreditsThanks = %s;\n" % json.dumps(crj["THANKS_MSG"]["HEADER"]))
        tx = ttl["CreditsScreen"]["TEXT"]
        f.write("inline constexpr const char* kCreditsScreenText[%d] = {%s};\n" % (len(tx), ", ".join(json.dumps(t) for t in tx)))
        f.write("namespace ghost {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, k in enumerate(ghost_names)) + "};\n}\n")
        f.write("namespace orbs {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, k in enumerate(orb_names)) + "};\n}\n")
        pt = loc("tutorials")["Player Tips"]["TEXT"]
        f.write("inline constexpr const char* kPlayerTips[%d] = {%s};   // AbstractPlayer.MSG (ThoughtBubbles)\n" % (len(pt), ", ".join(json.dumps(x) for x in pt)))
        stj = loc("stances")   # StanceStrings: NAME, DESCRIPTION[0]
        stk = ("Neutral", "Wrath", "Calm", "Divinity")
        f.write("inline constexpr const char* kStanceName[4] = {%s};\n" % ", ".join(json.dumps(stj.get(k, {}).get("NAME", "")) for k in stk))
        f.write("inline constexpr const char* kStanceDesc[4] = {%s};\n" % ", ".join(json.dumps((stj.get(k, {}).get("DESCRIPTION") or [""])[0]) for k in stk))
        bt = loc("ui")["BetterToHandAction"]["TEXT"]
        f.write("inline constexpr const char* kBetterToHandText[%d] = {%s};\n" % (len(bt), ", ".join(json.dumps(x) for x in bt)))
        f.write("namespace camp {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, (k, _, _) in enumerate(camp_layers)) + "};\n")
        f.write("inline constexpr short kOffset[][2] = {" + ", ".join("{%d, %d}" % (x, y) for _, x, y in camp_layers) + "};\n}\n")
        f.write("namespace city {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, (k, _, _) in enumerate(city_layers)) + "};\n")
        f.write("inline constexpr short kOffset[][2] = {" + ", ".join("{%d, %d}" % (x, y) for _, x, y in city_layers) + "};\n}\n")
        f.write("namespace beyond {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, (k, _, _) in enumerate(beyond_layers)) + "};\n")
        f.write("inline constexpr short kOffset[][2] = {" + ", ".join("{%d, %d}" % (x, y) for _, x, y in beyond_layers) + "};\n}\n")
        cj = loc("ui")
        for key, nm in (("CampfireUI", "kCampfireText"), ("Rest Option", "kRestOptionText"), ("Smith Option", "kSmithOptionText"),
                        ("CampfireSmithEffect", "kSmithEffectText"), ("Lift Option", "kLiftOptionText"), ("Toke Option", "kTokeOptionText"),
                        ("Dig Option", "kDigOptionText"), ("CampfireTokeEffect", "kTokeEffectText"), ("CampfireSleepEffect", "kSleepEffectText"), ("Recall Option", "kRecallOptionText")):
            t = cj[key]["TEXT"]; f.write("inline constexpr const char* %s[%d] = {%s};\n" % (nm, len(t), ", ".join(json.dumps(x) for x in t)))
        f.write("namespace shop {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, k in enumerate(sh_names)) + "};\n")
        f.write("inline constexpr short kBox[][4] = {" + ", ".join("{%d, %d, %d, %d}" % b for b in sh_boxes) + "};   // the crop on its source canvas (x0, y0 down, x1, y1)\n}\n")
        chj = loc("characters")
        for key, sub, nm in (("Merchant", "NAMES", "kMerchantNames"), ("Merchant", "TEXT", "kMerchantText"), ("Merchant", "OPTIONS", "kMerchantEndingText"), ("Shop Screen", "NAMES", "kShopNames"), ("Shop Screen", "TEXT", "kShopText")):
            t = chj[key][sub]; f.write("inline constexpr const char* %s[%d] = {%s};\n" % (nm, len(t), ", ".join(json.dumps(x) for x in t)))
        tj = loc("tutorials")["Shop Tip"]
        f.write("inline constexpr const char* kShopTip[2] = {%s};\ninline constexpr const char* kShopTipLabel = %s;\n" % (", ".join(json.dumps(x) for x in tj["TEXT"]), json.dumps(tj["LABEL"][0])))
        f.write("inline constexpr const char* kShopRoomText = %s;\n" % json.dumps(loc("ui")["ShopRoom"]["TEXT"][0]))
        f.write("namespace ev {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, k in enumerate(ev_names)) + "};\n")
        f.write("inline constexpr int kImg = %d;   // the event picture's size on the top screen (600 px in the game)\n}\n" % EV_IMG)
        ej = loc("events")
        f.write("struct EventText { const char* key; const char* name; const char* const* desc; int nDesc; const char* const* opt; int nOpt; };\n")
        rows = []
        for i, (k, e) in enumerate(ej.items()):
            d = e.get("DESCRIPTIONS", []); o = e.get("OPTIONS", [])
            f.write("inline constexpr const char* kEvD%d[] = {%s};\n" % (i, ", ".join(json.dumps(x) for x in d) or '""'))
            f.write("inline constexpr const char* kEvO%d[] = {%s};\n" % (i, ", ".join(json.dumps(x) for x in o) or '""'))
            rows.append("    {%s, %s, kEvD%d, %d, kEvO%d, %d}," % (json.dumps(k), json.dumps(e.get("NAME", k)), i, len(d), i, len(o)))
        ne = chj["Neow Event"]; i = len(ej)                          # Neow's lines, as an event the event room can run
        f.write("inline constexpr const char* kEvD%d[] = {%s};\n" % (i, ", ".join(json.dumps(x) for x in ne["TEXT"])))
        f.write("inline constexpr const char* kEvO%d[] = {%s};\n" % (i, ", ".join(json.dumps(x) for x in ne["OPTIONS"])))
        rows.append("    {\"Neow\", %s, kEvD%d, %d, kEvO%d, %d}," % (json.dumps(ne["NAMES"][0]), i, len(ne["TEXT"]), i, len(ne["OPTIONS"])))
        f.write("inline constexpr EventText kEventTexts[] = {\n" + "\n".join(rows) + "\n};\n")
        nr = chj["Neow Reward"]
        f.write("inline constexpr const char* kNeowReward[%d] = {%s};\n" % (len(nr["TEXT"]), ", ".join(json.dumps(x) for x in nr["TEXT"])))
        f.write("inline constexpr const char* kNeowUnique[%d] = {%s};\n" % (len(nr["UNIQUE_REWARDS"]), ", ".join(json.dumps(x) for x in nr["UNIQUE_REWARDS"])))
        dt = loc("ui")["DungeonTransitionScreen"]["TEXT"]
        f.write("inline constexpr const char* kDungeonText[%d] = {%s};   // DungeonTransitionScreen\n" % (len(dt), ", ".join(json.dumps(x) for x in dt)))
        f.write("namespace opt {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, k in enumerate(op_names)) + "};\n}\n")
        f.write("namespace treasure {\nenum {\n" + "".join("    %s = %d,\n" % (k, i) for i, k in enumerate(tr_names)) + "};\n")
        f.write("inline constexpr float kScale = %g;   // packed at this many px per game px\n" % TK)
        f.write("inline constexpr short kBox[][4] = {" + ", ".join("{%d, %d, %d, %d}" % b for b in tr_boxes) + "};   // the crop on its 512 canvas (x0, y0 down, x1, y1)\n}\n")
        tt = loc("ui")
        f.write("inline constexpr const char* kTreasureRoomText = %s;\n" % json.dumps(tt["TreasureRoom"]["TEXT"][0]))
        f.write("inline constexpr const char* kTreasureRoomBossText = %s;   // TreasureRoomBoss: Skip Chest\n" % json.dumps(tt["TreasureRoomBoss"]["TEXT"][0]))
        f.write("inline constexpr const char* kBossChestText = %s;   // BossChest: the ProceedButton once open\n" % json.dumps(tt["BossChest"]["TEXT"][0]))
        ds = tt["DeathScreen"]["TEXT"]
        f.write("inline constexpr const char* kDeathText[%d] = {%s};   // DeathScreen\n" % (len(ds), ", ".join(json.dumps(x) for x in ds)))
        sbj = loc("score_bonuses")
        f.write("struct ScoreBonusText { const char* key; const char* name; const char* desc; };   // score_bonuses.json\n")
        f.write("inline constexpr ScoreBonusText kScoreBonus[] = {%s};\n" % ", ".join(
            "{%s, %s, %s}" % (json.dumps(k), json.dumps(v["NAME"]), json.dumps(v["DESCRIPTIONS"][0]) if v["DESCRIPTIONS"] else "nullptr") for k, v in sbj.items()))
        br = tt["BossRelicSelectScreen"]["TEXT"]
        f.write("inline constexpr const char* kBossRelicText[%d] = {%s};   // BossRelicSelectScreen\n" % (len(br), ", ".join(json.dumps(x) for x in br)))
        f.write("namespace map {\nenum {\n" + "".join("    %s = %d,\n" % (n, i) for i, n in enumerate(map_names)) + "};\n}\n")
        # AbstractCard.cantUseMessage (SingleCardViewPopup 9: not your turn, 10: entangled, 11: energy, 13: can't play)
        sv = loc("ui")["SingleCardViewPopup"]["TEXT"]
        f.write("inline constexpr const char* kCantUse[4] = {%s};\n" % ", ".join(json.dumps(sv[i]) for i in (9, 10, 11, 13)))
        uj = loc("ui")
        for key, nm in (("CombatRewardScreen", "kRewardScreenText"), ("RewardItem", "kRewardItemText"), ("CardRewardScreen", "kCardRewardText")):
            t = uj[key]["TEXT"]; f.write("inline constexpr const char* %s[%d] = {%s};\n" % (nm, len(t), ", ".join(json.dumps(x) for x in t)))
        # the map Legend's labels (ui.json "Legend": every third entry is a label, the 19th the title)
        lg = loc("ui")["Legend"]["TEXT"]
        f.write("inline constexpr const char* kLegendText[7] = {%s};\n" % ", ".join(json.dumps(lg[i]) for i in (0, 3, 6, 9, 12, 15, 18)))
        # LegendItem's TipHelper.renderGenericTip(header, body): the two entries after each label
        f.write("inline constexpr const char* kLegendTip[6][2] = {%s};\n" % ", ".join("{%s, %s}" % (json.dumps(lg[3 * i + 1]), json.dumps(lg[3 * i + 2])) for i in range(6)))
        # monster display names (localization/eng/monsters.json NAME) for the aim pad's labels
        mon = loc("monsters"); mon_e = eng("monsters")
        f.write("struct MonsterName { const char* id; const char* name; };\ninline constexpr MonsterName kMonsterNames[] = {\n")
        for k, v in sorted(mon.items()):
            nm = v.get("NAME", "")
            if mon_e[k].get("NAME") and all(32 <= ord(ch) < 127 for ch in k + mon_e[k]["NAME"]): f.write("    {%s, %s},\n" % (json.dumps(k), json.dumps(nm)))
        f.write("};\n")
        # monster dialogue (monsters.json DIALOG) for the speech bubbles: id, index, the line with its NL / @ ~ # marks
        f.write("struct MonsterDialog { const char* id; int index; const char* text; };\ninline constexpr MonsterDialog kMonsterDialog[] = {\n")
        for k, v in sorted(mon.items()):
            for i, ln in enumerate(v.get("DIALOG") or []):
                en = mon_e[k]["DIALOG"][i]
                if en and all(32 <= ord(ch) < 127 for ch in k + en): f.write("    {%s, %d, %s},\n" % (json.dumps(k), i, json.dumps(ln)))
        f.write("};\n")
        # card description templates (localization cards.json: !D! / !B! / !M! values, NL breaks) and the keyword
        # names that render gold (keywords.json, GameDictionary), for the packed cards' text
        cj = loc("cards")
        # ext: EXTENDED_DESCRIPTION's first three (Finisher's and Flechettes' live counts in hand)
        f.write("struct CardDesc { const char* id; const char* name; const char* desc; const char* upDesc; const char* ext[3]; };\ninline constexpr CardDesc kCardDescs[] = {\n")
        for cid in [k for k, r in by.items() if r["color"] in [c[2] for c in CLASSES] + ["CURSE", "COLORLESS"]]:   # statuses too (Wound, Burn, Void)
            if cid not in cj: continue                      # Impulse: in the code, never in the library or cards.json
            e = cj[cid]
            ext = (list(e.get("EXTENDED_DESCRIPTION") or []) + ["", "", ""])[:3]
            f.write("    {%s, %s, %s, %s, {%s}},\n" % (json.dumps(cid), json.dumps(e["NAME"]), json.dumps(e["DESCRIPTION"]), json.dumps(e.get("UPGRADE_DESCRIPTION", "")),
                                                   ", ".join(json.dumps(x) for x in ext)))
        f.write("};\n")
        kw = loc("keywords")
        # keyword tooltips (GameDictionary: the proper name for the header, the body with #b / #y colour marks)
        # key: the dictionary's own (the same in every language). A language has its own number of names: empty rows after
        f.write("struct KeywordTip { const char* key; const char* name; const char* header; const char* desc; };\ninline constexpr KeywordTip kKeywordTips[] = {\n")
        rows = lang_text.keyword_rows(kw)
        for row in rows + [("", "", "", "")] * (kw_rows - len(rows)): f.write("    {%s},\n" % ", ".join(json.dumps(x) for x in row))
        f.write("};\n")
        # potions: name, the description as a printf template around the potency (DESCRIPTIONS[0] + potency + [1], or
        # [1] + potency + [2] when [0] is empty, as Swift Potion's), and the packed art
        pj = loc("potions")
        f.write("struct PotionText { const char* id; const char* name; const char* desc; int sprS, sprL; const char* descAlt; int rainS, rainL, glassS, glassL; };\n"
                "inline constexpr PotionText kPotionText[] = {\n")
        for pid in POTION_ART:
            d = [x.replace("%", "%%") for x in pj[pid]["DESCRIPTIONS"]]
            tmpl, alt = potion_desc(pid, d)
            key = "potion_" + "".join(ch for ch in pid if ch.isalnum())
            rain = POTION_ART[pid][1] == RAINBOW
            f.write("    {%s, %s, %s, %s_s, %s_l, %s, %s},\n" % (json.dumps(pid), json.dumps(pj[pid]["NAME"]), json.dumps(tmpl), key, key,
                    json.dumps(alt) if alt else "nullptr",
                    ", ".join(key + s if rain else "-1" for s in ("_rs", "_rl", "_gs", "_gl"))))
        f.write("};\n")
        # the enemy inspect: AbstractMonster's intent tip text (ui.json) and each ported power's name and DESCRIPTIONS
        # (powers.json), which the UI joins around the amounts as each power's updateDescription does
        am = loc("ui")["AbstractMonster"]["TEXT"]
        ct = loc("ui")["AbstractCreature"]["TEXT"]
        f.write("inline constexpr const char* kCreatureText[%d] = {%s};   // AbstractCreature.TEXT (Stunned!, Interrupted!)\n" % (len(ct), ", ".join(json.dumps(t) for t in ct)))
        # MoveNameEffect: each monster's monsters.json MOVES (the core's kMoveNames picks the index)
        mj = loc("monsters")
        mids = ["AcidSlime_L", "AcidSlime_M", "Cultist", "FungiBeast", "GremlinFat", "GremlinNob", "GremlinTsundere", "GremlinWizard",
                "Hexaghost", "JawWorm", "Lagavulin", "Looter", "FuzzyLouseDefensive", "FuzzyLouseNormal", "SlaverBlue", "SlaverRed",
                "SlimeBoss", "SpikeSlime_L", "SpikeSlime_M", "TheGuardian", "Mugger", "SnakePlant", "Snecko", "GremlinLeader", "Champ", "BronzeAutomaton"]
        f.write("struct MoveText { const char* id; const char* moves[8]; int n; };\ninline constexpr MoveText kMoveText[] = {\n")
        for mid in mids:
            mv = (mj.get(mid, {}).get("MOVES") or [])[:8]
            f.write("    {%s, {%s}, %d},\n" % (json.dumps(mid), ", ".join(json.dumps(t) for t in (mv + [""] * 8)[:8]), len(mv)))
        f.write("};\n")
        f.write("inline constexpr const char* kIntentText[%d] = {%s};\n" % (len(am), ", ".join(json.dumps(t) for t in am)))
        pw = loc("powers")
        stj = loc("stances")
        f.write("inline constexpr const char* kStanceText[4][2] = {%s};   // stances.json, in Stance's order: NAME, DESCRIPTION\n" % ", ".join(
            "{%s, %s}" % (json.dumps(stj[k]["NAME"]), json.dumps(stj[k]["DESCRIPTION"][0].replace("[W]", "[E]"))) for k in ("Neutral", "Wrath", "Calm", "Divinity")))
        f.write("struct PowerText { const char* id; const char* name; const char* desc[6]; };\ninline constexpr PowerText kPowerText[] = {\n")
        for pid in ("Strength", "Dexterity", "Vulnerable", "Weakened", "Frail", "Ritual", "Curl Up", "Angry", "Spore Cloud",
                    "Entangled", "Anger", "Metallicize", "Artifact", "Thievery", "Split", "Mode Shift", "Sharp Hide",
                    "Barricade", "No Draw", "Berserk", "Brutality", "Combust", "Corruption", "Dark Embrace", "Demon Form", "Double Tap",
                    "Evolve", "Feel No Pain", "Fire Breathing", "Flame Barrier", "Flex", "Juggernaut", "Rage", "Rupture",
                    "Buffer", "Plated Armor", "IntangiblePlayer", "Vigor", "Pen Nib", "Thorns", "DexLoss", "Regeneration", "DuplicationPower",
                    "Magnetism", "Mayhem", "Panache", "Sadistic", "TheBomb", "NoBlockPower", "Shackled", "Flight", "Hex", "Malleable", "Minion", "Painful Stabs", "Stasis",
                    "BackAttack", "Surrounded", "BeatOfDeath", "Invincible",
                    "Life Link", "Explosive", "Generic Strength Up Power", "Constricted", "Fading", "Shifting", "Compulsive", "Slow", "Intangible",
                    "Time Warp", "Draw Reduction", "Regenerate", "Curiosity", "Unawakened",
                    # the Silent's
                    "Poison", "Energized", "Accuracy", "Blur", "Choked", "Infinite Blades", "Noxious Fumes", "Draw Card",
                    "Retain Cards", "Thousand Cuts", "After Image", "Burst", "CorpseExplosionPower", "Envenom", "Night Terror",
                    "Phantasmal", "Tools Of The Trade", "Wraith Form v2", "Double Damage",
                    # the Defect's
                    "Focus", "EnergizedBlue", "Rebound", "Lockon", "Heatsink", "Hello", "Loop", "Repair", "StaticDischarge",
                    "Storm", "Bias", "Creative AI", "Echo Form", "Amplify", "Electro", "Draw", "Equilibrium",
                    # the Watcher's
                    "Mantra", "PathToVictoryPower", "BattleHymn", "BlockReturnPower", "Collect", "DevaForm", "DevotionPower",
                    "EndTurnDeath", "EnergyDownPower", "EstablishmentPower", "WireheadingPower", "FreeAttackPower", "LikeWaterPower",
                    "MasterRealityPower", "Controlled", "Nirvana", "OmegaPower", "Adaptation", "Study", "WaveOfTheHandPower", "WrathNextTurnPower"):
            d = (pw[pid]["DESCRIPTIONS"] + [""] * 6)[:6]
            nm = pw[pid]["NAME"] or mj["Orb Walker"]["MOVES"][0]   # GenericStrengthUpPower takes its name from the monster (Orb Walker's MOVES[0])
            f.write("    {%s, %s, {%s}},\n" % (json.dumps(pid), json.dumps(nm), ", ".join(json.dumps(t) for t in d)))
        f.write("};\n")
        # relics, in kRelicDefs order (build/gen/relics.txt): NAME, FLAVOR and DESCRIPTIONS (relics.json), which
        # relicDescription joins as the relic's getUpdatedDescription does
        rj = loc("relics")
        f.write("struct RelicText { const char* id; const char* name; const char* flavor; const char* desc[4]; int descCount; };\n"
                "inline constexpr RelicText kRelicText[] = {\n")
        for rid, _ in relic_rows:
            e = rj.get(rid, {}); d = e.get("DESCRIPTIONS", [])[:4]
            f.write("    {%s, %s, %s, {%s}, %d},\n" % (json.dumps(rid), json.dumps(e.get("NAME", rid)), json.dumps(e.get("FLAVOR", "")),
                    ", ".join(json.dumps(t) for t in (d + ["", "", "", ""])[:4]), len(d)))
        f.write("};\n")
        gs = uj["GridCardSelectScreen"]["TEXT"]   # Confirm, Cancel, Confirm Your Selection, Leave
        f.write("inline constexpr const char* kGridSelectText[%d] = {%s};\n" % (len(gs), ", ".join(json.dumps(t) for t in gs)))
        # GameTips: the "Random Tips" tutorial strings (a console build leaves out "PC Tips"), shown under the rewards
        tu = loc("tutorials")
        tips = tu.get("Random Tips", {}).get("TEXT", [])
        f.write("inline constexpr const char* kGameTips[] = {%s};\ninline constexpr int kGameTipCount = %d;\n"
                % (", ".join(json.dumps(t) for t in tips) or "\"\"", len(tips)))
        f.write("}\n")
    lang_text.write(texts, write_header, header, os.path.join(romfs, "lang"))
    pack_sfx(assets, romfs)
    pack_music(assets, romfs)
    open(os.path.join(romfs, "manifest.txt"), "w").write("sts3ds romfs, generated by tools/pack_proto.py\n")
    print("packed:", names)

# Sound effects: SoundMaster's keys -> romfs/sfx/<KEY>.pcm, 16-bit mono at SFX_RATE (src/audio/sfx.cpp kRate), by
# ffmpeg from the user's audio/sound files. Skipped, with a note, when ffmpeg isn't on PATH.
SFX_RATE = 22050
SFX = {
    # the scenes' ambiance loops (streamed, not loaded: src/audio/sfx.cpp ambience)
    "AMBIANCE_BOTTOM": "SOTE_Level1_Ambience_v6.ogg", "AMBIANCE_CITY": "SOTE_SFX_CityAmb_v1.ogg", "AMBIANCE_BEYOND": "STS_SFX_BeyondAmb_v1.ogg",
    # The City's weak pool: Byrd, Chosen, Spheric Guardian, Mugger, and Flight's apply sound
    "BYRD_DEATH": "STS_SFX_ByrdDefeat_v2.ogg", "CHOSEN_DEATH": "STS_SFX_ChosenDefeat_v2.ogg", "POWER_FLIGHT": "STS_SFX_Flight_v2.ogg",
    **{"MONSTER_BYRD_ATTACK_%d" % i: "STS_SFX_ByrdAtk%d_v2.ogg" % (i + 1) for i in range(6)},
    "SPHERE_DETECT_VO_1": "STS_SFX_GuardianOutsiderDetected_1_v1.ogg", "SPHERE_DETECT_VO_2": "STS_SFX_GuardianOutsiderDetected_2_v1.ogg",
    "VO_MUGGER_1A": "vo/STS_VO_Mugger_1a.ogg", "VO_MUGGER_1B": "vo/STS_VO_Mugger_1b.ogg",
    "SNECKO_DEATH": "STS_SFX_SerpentSneckoDefeat_v2.ogg", "MONSTER_SNECKO_GLARE": "STS_SFX_SneckoGlareWave_v1.ogg",
    "VO_TANK_1A": "vo/STS_VO_Centurion_1_v2.ogg", "VO_TANK_1B": "vo/STS_VO_Centurion_2_v2.ogg",
    "VO_HEALER_1A": "vo/STS_VO_Healer_1a.ogg", "VO_HEALER_1B": "vo/STS_VO_Healer_1b.ogg", "VO_HEALER_2A": "vo/STS_VO_Healer_2a.ogg",
    "VO_HEALER_2B": "vo/STS_VO_Healer_2b.ogg", "VO_HEALER_2C": "vo/STS_VO_Healer_2c.ogg",
    **{"MONSTER_BOOK_STAB_%d" % i: "STS_SFX_BookofStabbing%d_v1.ogg" % (i + 1) for i in range(4)},
    "STAB_BOOK_DEATH": "STS_SFX_BookOfStabbingDefeat_v2.ogg",
    # heard in the code but never packed (the audit of 2026-12-21), and the UI's missing ones
    "BELL": "SOTE_SFX_Bell_v1.ogg", "ATTACK_FLAME_BARRIER": "STS_SFX_FlameBarrier_v2.ogg",
    "INTIMIDATE": "SOTE_SFX_IntimidateCard_v1.ogg", "RAGE": "SOTE_SFX_RageCard_v1.ogg",
    "ATTACK_DAGGER_1": "STS_SFX_DaggerThrow_1.ogg", "ATTACK_DAGGER_2": "STS_SFX_DaggerThrow_2.ogg", "ATTACK_DAGGER_3": "STS_SFX_DaggerThrow_3.ogg",
    # the Silent's (FlyingDaggerEffect / ThrowDaggerEffect pick 1-6; Piercing Wail; PoisonPower.playApplyPowerSfx)
    "ATTACK_DAGGER_4": "STS_SFX_DaggerThrow_2_1.ogg", "ATTACK_DAGGER_5": "STS_SFX_DaggerThrow_2_2.ogg",
    "ATTACK_PIERCING_WAIL": "STS_SFX_PiercingWail_v2.ogg", "POWER_POISON": "STS_SFX_PoisonApply_v1.ogg",
    # the Defect's orbs (playChannelSFX, triggerEvokeAnimation, increaseMaxOrbSlots), Sweeping Beam, FocusPower
    "ORB_DARK_CHANNEL": "orb/STS_SFX_DarkOrb_Channel_v1.ogg", "ORB_DARK_EVOKE": "orb/STS_SFX_DarkOrb_Evoke_v1.ogg",
    "ORB_FROST_CHANNEL": "orb/STS_SFX_FrostOrb_Channel_v1.ogg", "ORB_FROST_EVOKE": "orb/STS_SFX_FrostOrb_Evoke_v1.ogg",
    "ORB_PLASMA_CHANNEL": "orb/STS_SFX_PlasmaOrb_Channel_v1.ogg", "ORB_PLASMA_EVOKE": "orb/STS_SFX_PlasmaOrb_Evoke_v1.ogg",
    "ORB_SLOT_GAIN": "orb/STS_SFX_GainSlot_v1.ogg", "ATTACK_DEFECT_BEAM": "STS_SFX_DefectBeam_v1.ogg", "POWER_FOCUS": "STS_SFX_Focus_v2.ogg",
    "POTION_DROP_1": "SOTE_SFX_DropPotion_1_v1.ogg", "POTION_DROP_2": "SOTE_SFX_DropPotion_2_v1.ogg",
    "ORB_LIGHTNING_CHANNEL": "orb/STS_SFX_LightningOrb_Channel_v1.ogg",   # AdrenalineEffect
    # the Watcher's: the stances' enter sounds and loops (onEnterStance / playAndLoop), her select, MantraPower, Bowling Bash
    "STANCE_ENTER_CALM": "watcher/STS_SFX_Watcher-Calm_v2.ogg", "STANCE_ENTER_WRATH": "watcher/STS_SFX_Watcher-Wrath_v2.ogg",
    "STANCE_ENTER_DIVINITY": "watcher/STS_SFX_Watcher-Divinity_v3.ogg", "STANCE_LOOP_CALM": "watcher/STS_SFX_Watcher-CalmLoop_v2.ogg",
    "STANCE_LOOP_WRATH": "watcher/STS_SFX_Watcher-WrathLoop_v2.ogg", "STANCE_LOOP_DIVINITY": "watcher/STS_SFX_Watcher-DivinityLoop_v2.ogg",
    "SELECT_WATCHER": "watcher/STS_SFX_Watcher-Select_v2.ogg", "POWER_MANTRA": "watcher/STS_SFX_Watcher-Mantra_v3.ogg",
    "ATTACK_BOWLING": "bowling.ogg",
    "TINGSHA": "SOTE_SFX_Relic_Tingsha.ogg",
    "BLOCK_ATTACK": "SOTE_SFX_BlockAtk_v2.ogg", "BLOCK_BREAK": "SOTE_SFX_DefenseBreak_v2.ogg", "END_TURN": "SOTE_SFX_EndTurn_v2.ogg",
    "MAP_CLOSE": "SOTE_SFX_UI_Parchment_1_v2.ogg", "CARD_REJECT": "SOTE_SFX_CardReject_v1.ogg", "VICTORY": "SOTE_SFX_Victory_v1.ogg",
    # The City's bosses
    "MONSTER_CHAMP_CHARGE": "STS_SFX_ChampChargeUp_v2.ogg", "MONSTER_CHAMP_SLAP": "STS_SFX_ChampSlap_v2.ogg",
    "VO_CHAMP_2A": "vo/STS_VO_TheChamp_2a.ogg", "VO_CHAMP_3A": "vo/STS_VO_TheChamp_3a.ogg", "VO_CHAMP_3B": "vo/STS_VO_TheChamp_3b.ogg",
    "AUTOMATON_ORB_SPAWN": "STS_SFX_AutomatonOrbSpawn_v1.ogg", "MONSTER_AUTOMATON_SUMMON": "STS_SFX_BronzeAutomatonSummon_v2.ogg",
    "ATTACK_MAGIC_BEAM_SHORT": "SOTE_SFX_SlowMagic_BeamShort_v1.ogg", "ATTACK_MAGIC_BEAM": "SOTE_SFX_SlowMagic_Beam_v1.ogg",
    "MONSTER_COLLECTOR_DEBUFF": "STS_SFX_CollectorDebuff_v2.ogg", "MONSTER_COLLECTOR_SUMMON": "STS_SFX_CollectorSummon_v2.ogg",
    "VO_SLAVERLEADER_1A": "vo/STS_VO_SlaverLeader_1a.ogg", "VO_SLAVERLEADER_1B": "vo/STS_VO_SlaverLeader_1b.ogg",
    "VO_SLAVERLEADER_2A": "vo/STS_VO_SlaverLeader_2a.ogg", "VO_SLAVERLEADER_2B": "vo/STS_VO_SlaverLeader_2b.ogg",
    "VO_MUGGER_2A": "vo/STS_VO_Mugger_2a.ogg", "VO_MUGGER_2B": "vo/STS_VO_Mugger_2b.ogg",
    # TheCityScene: the ceiling's dust and its booms
    "CEILING_BOOM_1": "SOTE_SFX_CeilingDust1_Boom_v1.ogg", "CEILING_BOOM_2": "SOTE_SFX_CeilingDust2_Boom_v1.ogg",
    "CEILING_BOOM_3": "SOTE_SFX_CeilingDust3_Boom_v1.ogg", "CEILING_DUST_1": "SOTE_SFX_CeilingDust1_v1.ogg",
    "CEILING_DUST_2": "SOTE_SFX_CeilingDust2_v1.ogg", "CEILING_DUST_3": "SOTE_SFX_CeilingDust3_v1.ogg",
    # the events: each one's ambience (onEnterRoom), the wheel, the blood and the heal / exhaust / gold sounds they use
    "EVENT_FORGE": "STS_SFX_OminousForge_v1.ogg", "EVENT_FOUNTAIN": "STS_SFX_CursedTome_v1.ogg", "EVENT_GOLDEN": "STS_SFX_GoldenIdolBoulder_v1.ogg",
    "EVENT_GOOP": "STS_SFX_WorldOfGoop_v1.ogg", "EVENT_LAB": "STS_SFX_Lab_v1.ogg", "EVENT_LIVING_WALL": "STS_SFX_LivingWall_v1.ogg",
    "EVENT_OOZE": "STS_SFX_ScrapOoze_v1.ogg", "EVENT_SERPENT": "STS_SFX_Ssserpent_v1.ogg", "EVENT_SHINING": "STS_SFX_ShiningLight_v1.ogg",
    "EVENT_SPIRITS": "STS_SFX_BonfireSpirits_v1.ogg", "WHEEL": "SOTE_SFX_Wheel_v2.ogg", "BLOOD_SPLAT": "SOTE_SFX_Blood_2_v2.ogg",
    "CARD_EXHAUST": "SOTE_SFX_ExhaustCard.ogg", "HEAL_1": "SOTE_SFX_HealShort_1_v2.ogg", "HEAL_2": "SOTE_SFX_HealShort_2_v2.ogg",
    "HEAL_3": "SOTE_SFX_HealShort_3_v2.ogg", "GOLD_JINGLE": "SOTE_SFX_Gold_v1.ogg",
    "SPLASH": "SOTE_Logo_Echoing_ShortTail.ogg",
    "UI_HOVER": "SOTE_SFX_UIHover_v2.wav", "UI_CLICK_1": "SOTE_SFX_UIClick_1_v2.wav", "UI_CLICK_2": "SOTE_SFX_UIClick_2_v2.wav",
    "GOLD_GAIN": "SOTE_SFX_Gold_RR1_v3.ogg", "CARD_OBTAIN": "SOTE_SFX_ObtainCard_v2.ogg", "CARD_SELECT": "SOTE_SFX_CardSelect_v2.ogg",
    "POTION_1": "SOTE_SFX_Potion_1_v2.ogg", "POTION_2": "SOTE_SFX_Potion_2_v2.ogg", "POTION_3": "SOTE_SFX_Potion_3_v2.ogg",
    "POTION_DROP_2": "SOTE_SFX_DropPotion_2_v1.ogg",
    "DECK_OPEN": "SOTE_SFX_UI_Parchment_3_v1.ogg", "DECK_CLOSE": "SOTE_SFX_UI_Parchment_2_v1.ogg",   # FtueTip / MultiPageFtue
    # RestRoom / CampfireSleepEffect / RestOption / UpgradeShineEffect
    "REST_FIRE_WET": "SOTE_SFX_RestFireWet_v2.ogg", "SLEEP_BLANKET": "SOTE_SFX_SleepBlanket_v1.ogg",
    "SLEEP_1-1": "STS_SleepJingle_1a_NewMix_v1.ogg", "SLEEP_1-2": "STS_SleepJingle_1b_NewMix_v1.ogg",
    "SLEEP_1-3": "STS_SleepJingle_1c_NewMix_v1.ogg", "CARD_UPGRADE": "SOTE_SFX_UpgradeCard_v1.ogg",
    "RELIC_DROP_CLINK": "SOTE_SFX_DropRelic_Clink.ogg", "RELIC_DROP_FLAT": "SOTE_SFX_DropRelic_Flat.ogg",
    "RELIC_DROP_HEAVY": "SOTE_SFX_DropRelic_Heavy.ogg", "RELIC_DROP_MAGICAL": "SOTE_SFX_DropRelic_Magical.ogg",
    "RELIC_DROP_ROCKY": "SOTE_SFX_DropRelic_Rocky.ogg",
    "BATTLE_START_1": "STS_SFX_BattleStart_1_v1.ogg", "BATTLE_START_2": "STS_SFX_BattleStart_2_v1.ogg",
    "BATTLE_START_BOSS": "STS_SFX_BattleStart_Boss_v1.ogg", "TURN_EFFECT": "SOTE_SFX_PlayerTurn_v4_1.ogg",
    "ENEMY_TURN": "SOTE_SFX_EnemyTurn_v3.ogg",
    # DungeonMapScreen.open, MapRoomNode.playNodeHoveredSound / playNodeSelectedSound
    "MAP_OPEN": "SOTE_SFX_Map_1_v3.ogg", "MAP_OPEN_2": "SOTE_SFX_Map_2_v3.ogg",
    "MAP_HOVER_1": "SOTE_SFX_MapHover_1_v1.ogg", "MAP_HOVER_2": "SOTE_SFX_MapHover_2_v1.ogg",
    "MAP_HOVER_3": "SOTE_SFX_MapHover_3_v1.ogg", "MAP_HOVER_4": "SOTE_SFX_MapHover_4_v1.ogg",
    "MAP_SELECT_1": "SOTE_SFX_MapSelect_1_v1.ogg", "MAP_SELECT_2": "SOTE_SFX_MapSelect_2_v1.ogg",
    "MAP_SELECT_3": "SOTE_SFX_MapSelect_3_v1.ogg", "MAP_SELECT_4": "SOTE_SFX_MapSelect_4_v1.ogg",
    # FlashAtkImgEffect.playSound / playBlockSound, and the attacks' SFXActions and effects
    # CampfireDigEffect, SingingBowlButton
    "SHOVEL": "sts_sfx_shovel_v1.ogg", "DAMARU": "damaru.ogg", "SINGING_BOWL": "SOTE_SFX_Relic_PrayerBowl_Soft.ogg",
    "ATTACK_FAST": "SOTE_SFX_FastAtk_v2.ogg", "ATTACK_HEAVY": "SOTE_SFX_HeavyAtk_v2.ogg",
    "BLUNT_FAST": "SOTE_SFX_FastBlunt_v2.ogg", "BLUNT_HEAVY": "SOTE_SFX_HeavyBlunt_v2.ogg",
    "ATTACK_FIRE": "SOTE_SFX_FireIgnite_2_v1.ogg", "ATTACK_POISON": "SOTE_SFX_PoisonCard_1_v1.ogg",
    "BLOCK_GAIN_1": "SOTE_SFX_GainDefense_RR1_v3.ogg", "BLOCK_GAIN_2": "SOTE_SFX_GainDefense_RR3_v3.ogg",
    "BLOCK_GAIN_3": "SOTE_SFX_GainDefense_RR2_v3.ogg", "ATTACK_WHIFF_1": "SOTE_SFX_SlowThrow_1_v1.ogg",
    "ATTACK_WHIFF_2": "SOTE_SFX_SlowThrow_2_v1.ogg", "APPEAR": "SOTE_SFX_Appear_v2.ogg",
    "BUFF_1": "SOTE_SFX_Buff_1_v1.ogg", "BUFF_2": "SOTE_SFX_Buff_2_v1.ogg", "BUFF_3": "SOTE_SFX_Buff_3_v1.ogg",
    "DEBUFF_1": "SOTE_SFX_Debuff_1_v1.ogg", "DEBUFF_2": "SOTE_SFX_Debuff_2_v1.ogg", "DEBUFF_3": "SOTE_SFX_Debuff_3_v1.ogg",
    "NULLIFY_SFX": "STS_SFX_Nullify_v1.ogg",
    "ATTACK_IRON_1": "SOTE_SFX_IronClad_Atk_RR1_v2.ogg", "ATTACK_IRON_2": "SOTE_SFX_IronClad_Atk_RR2_v2.ogg",
    "ATTACK_IRON_3": "SOTE_SFX_IronClad_Atk_RR3_v2.ogg", "ATTACK_DAGGER_6": "STS_SFX_DaggerThrow_2_3.ogg",
    "ORB_LIGHTNING_EVOKE": "orb/STS_SFX_LightningOrb_Evoke_v1.ogg", "ORB_LIGHTNING_PASSIVE": "orb/STS_SFX_LightningOrb_Passive_v1.ogg",
    # City / Beyond events and the book relics
    "EVENT_ANCIENT": "STS_SFX_AncientWriting_v1.ogg", "EVENT_FORGOTTEN": "STS_SFX_ForgottenShrine_v1.ogg", "EVENT_GHOSTS": "STS_SFX_CouncilGhosts-Mausoleum_v1.ogg", "EVENT_TOME": "STS_SFX_CursedTome_v1.ogg", "EVENT_NLOTH": "STS_SFX_NLoth_v1.ogg", "EVENT_SENSORY": "STS_SFX_SensoryStone_v1.ogg", "EVENT_SKULL": "STS_SFX_KnowingSkull_v1.ogg", "EVENT_WINDING": "STS_SFX_WindingHalls_v1.ogg", "EVENT_FALLING": "STS_SFX_Falling_v1.ogg", "EVENT_PORTAL": "STS_SFX_SecretPortal_v1.ogg", "NECRONOMICON": "SOTE_SFX_NecroLaugh_v2.ogg",
    "EVENT_VAMP_BITE": "STS_SFX_VampireBite_v2.ogg", "THUNDERCLAP": "SOTE_SFX_ThunderclapCard_v1.ogg",
    "ATTACK_WHIRLWIND": "STS_SFX_Whirlwind_v2.ogg",
    "DEATH_STINGER": "STS_DeathStinger_v4_SFX.ogg",   # DeathScreen
    "CHEST_OPEN": "SOTE_SFX_ChestOpen_v2.ogg",   # AbstractChest.open
    "CARD_BURN": "STS_SFX_BurnCard_v1.ogg",      # PurgeCardEffect
    # the shop (ShopScreen.open / purchases; Merchant's and ShopScreen's voice lines)
    "WIND": "SOTE_SFX_WindAmb_v1.ogg",           # MainMenuScreen: the menu's ambience, looped
    "SHOP_OPEN": "SOTE_SFX_ShopRugOpen_v1.ogg", "SHOP_CLOSE": "SOTE_SFX_ShopRugClose_v1.ogg", "SHOP_PURCHASE": "SOTE_SFX_CashRegister.ogg",
    "VO_NEOW_1A": "vo/STS_VO_Neow_1a.ogg", "VO_NEOW_1B": "vo/STS_VO_Neow_1b.ogg", "VO_NEOW_2A": "vo/STS_VO_Neow_2a.ogg", "VO_NEOW_2B": "vo/STS_VO_Neow_2b.ogg",
    "VO_MERCHANT_2A": "vo/STS_VO_Merchant_2a.ogg", "VO_MERCHANT_2B": "vo/STS_VO_Merchant_2b.ogg", "VO_MERCHANT_2C": "vo/STS_VO_Merchant_2c.ogg",
    "VO_MERCHANT_3A": "vo/STS_VO_Merchant_3a.ogg", "VO_MERCHANT_3B": "vo/STS_VO_Merchant_3b.ogg", "VO_MERCHANT_3C": "vo/STS_VO_Merchant_3c.ogg",
    "VO_MERCHANT_KA": "vo/STS_VO_Merchant_Kekeke_a.ogg", "VO_MERCHANT_KB": "vo/STS_VO_Merchant_Kekeke_b.ogg", "VO_MERCHANT_KC": "vo/STS_VO_Merchant_Kekeke_c.ogg",
    "VO_MERCHANT_MA": "vo/STS_VO_Merchant_Mlyah_a.ogg", "VO_MERCHANT_MB": "vo/STS_VO_Merchant_Mlyah_b.ogg", "VO_MERCHANT_MC": "vo/STS_VO_Merchant_Mlyah_c.ogg",
    # Act 1 monsters: voices (playSfx / playDeathSfx) and their SFXActions
    "ATTACK_MAGIC_FAST_3": "SOTE_SFX_MagicFast_3_v1.ogg", "ATTACK_MAGIC_SLOW_1": "SOTE_SFX_SlowMagic_1_v1.ogg", "HEART_SIMPLE": "SLS_SFX_HeartBeat_Simple_v1.ogg", "ATTACK_MAGIC_SLOW_2": "SOTE_SFX_SlowMagic_2_v1.ogg", "GHOST_ORB_IGNITE_1": "SOTE_SFX_BossOrbIgnite1_v2.ogg", "GHOST_ORB_IGNITE_2": "SOTE_SFX_BossOrbIgnite2_v2.ogg", "GUARDIAN_ROLL_UP": "SOTE_SFX_BossBallTransform_v1.ogg", "JAW_WORM_DEATH": "STS_SFX_JawWormDefeat_v2.ogg", "MONSTER_GUARDIAN_DESTROY": "STS_SFX_Guardian3Destroy_v2.ogg", "MONSTER_JAW_WORM_BELLOW": "STS_SFX_JawWormBellow_v1.ogg", "MONSTER_SLIME_ATTACK": "STS_SFX_SlimedAtk_v2.ogg", "SLIME_SPLIT": "SOTE_SFX_SlimeSplit_v1.ogg", "SLIME_BLINK_1": "SOTE_SFX_SlimeBlink_1_v2.ogg", "SLIME_BLINK_2": "SOTE_SFX_SlimeBlink_2_v1.ogg", "SLIME_BLINK_3": "SOTE_SFX_SlimeBlink_3_v1.ogg", "SLIME_BLINK_4": "SOTE_SFX_SlimeBlink_4_v1.ogg", "VO_CULTIST_1A": "vo/STS_VO_CrowCultist_1a.ogg", "VO_CULTIST_1B": "vo/STS_VO_CrowCultist_1b.ogg", "VO_CULTIST_1C": "vo/STS_VO_CrowCultist_1c.ogg", "VO_CULTIST_2A": "vo/STS_VO_CrowCultist_2a.ogg", "VO_CULTIST_2B": "vo/STS_VO_CrowCultist_2b.ogg", "VO_CULTIST_2C": "vo/STS_VO_CrowCultist_2c.ogg", "VO_GREMLINANGRY_1A": "vo/STS_VO_GremlinAngry_1a.ogg", "VO_GREMLINANGRY_1B": "vo/STS_VO_GremlinAngry_1b.ogg", "VO_GREMLINANGRY_1C": "vo/STS_VO_GremlinAngry_1c.ogg", "VO_GREMLINANGRY_2A": "vo/STS_VO_GremlinAngry_2a.ogg", "VO_GREMLINANGRY_2B": "vo/STS_VO_GremlinAngry_2b.ogg", "VO_GREMLINDOPEY_1A": "vo/STS_VO_GremlinDopey_1a.ogg", "VO_GREMLINDOPEY_1B": "vo/STS_VO_GremlinDopey_1b.ogg", "VO_GREMLINDOPEY_2A": "vo/STS_VO_GremlinDopey_2a.ogg", "VO_GREMLINDOPEY_2B": "vo/STS_VO_GremlinDopey_2b.ogg", "VO_GREMLINDOPEY_2C": "vo/STS_VO_GremlinDopey_2c.ogg", "VO_GREMLINFAT_1A": "vo/STS_VO_GremlinFat_1a.ogg", "VO_GREMLINFAT_1B": "vo/STS_VO_GremlinFat_1b.ogg", "VO_GREMLINFAT_1C": "vo/STS_VO_GremlinFat_1c.ogg", "VO_GREMLINFAT_2A": "vo/STS_VO_GremlinFat_2a.ogg", "VO_GREMLINFAT_2B": "vo/STS_VO_GremlinFat_2b.ogg", "VO_GREMLINFAT_2C": "vo/STS_VO_GremlinFat_2c.ogg", "VO_GREMLINNOB_1A": "vo/STS_VO_GremlinNob_1a_v3.ogg", "VO_GREMLINNOB_1B": "vo/STS_VO_GremlinNob_1b_v3.ogg", "VO_GREMLINNOB_1C": "vo/STS_VO_GremlinNob_1d2b_v3.ogg", "VO_GREMLINNOB_2A": "vo/STS_VO_GremlinNob_2a_v3.ogg", "VO_GREMLINSPAZZY_1A": "vo/STS_VO_GremlinSpazzy_1a.ogg", "VO_GREMLINSPAZZY_1B": "vo/STS_VO_GremlinSpazzy_1b.ogg", "VO_GREMLINSPAZZY_2A": "vo/STS_VO_GremlinSpazzy_2a.ogg", "VO_GREMLINSPAZZY_2B": "vo/STS_VO_GremlinSpazzy_2b.ogg", "VO_GREMLINSPAZZY_2C": "vo/STS_VO_GremlinSpazzy_2c.ogg", "VO_LOOTER_1A": "vo/STS_VO_Looter_1a.ogg", "VO_LOOTER_1B": "vo/STS_VO_Looter_1b.ogg", "VO_LOOTER_1C": "vo/STS_VO_Looter_1c.ogg", "VO_LOOTER_2A": "vo/STS_VO_Looter_2a.ogg", "VO_LOOTER_2B": "vo/STS_VO_Looter_2b.ogg", "VO_LOOTER_2C": "vo/STS_VO_Looter_2c.ogg", "VO_SLAVERBLUE_1A": "vo/STS_VO_SlaverBlue_1a.ogg", "VO_SLAVERBLUE_1B": "vo/STS_VO_SlaverBlue_1b.ogg", "VO_SLAVERBLUE_2A": "vo/STS_VO_SlaverBlue_2a.ogg", "VO_SLAVERBLUE_2B": "vo/STS_VO_SlaverBlue_2b.ogg", "VO_SLAVERRED_1A": "vo/STS_VO_SlaverRed_1a.ogg", "VO_SLAVERRED_1B": "vo/STS_VO_SlaverRed_1b.ogg", "VO_SLAVERRED_2A": "vo/STS_VO_SlaverRed_2a.ogg", "VO_SLAVERRED_2B": "vo/STS_VO_SlaverRed_2b.ogg", "VO_SLIMEBOSS_1A": "vo/STS_VO_SlimeBoss_1a.ogg", "VO_SLIMEBOSS_1B": "vo/STS_VO_SlimeBoss_1b.ogg", "VO_SLIMEBOSS_1C": "vo/STS_VO_SlimeBoss_1c.ogg", "VO_SLIMEBOSS_2A": "vo/STS_VO_SlimeBoss_2a.ogg",
    # the unlock bar and screens
    "UNLOCK_SCREEN": "STS_UnlockScreen_v1.ogg", "UNLOCK_WHIR": "STS_XPBar_Classic_v1.ogg", "UNLOCK_PING": "STS_NewUnlock_v1.ogg",
    # The Ending: the keys, the door, the cutscenes, the Heart
    "KEY_OBTAIN": "SOTE_SFX_Key_v2.ogg", "POWER_SHACKLE": "STS_SFX_Shackled_v1.ogg", "EVENT_WINDING": "STS_SFX_WindingHalls_v1.ogg",
    "ATTACK_POISON2": "SOTE_SFX_PoisonCard_2_v1.ogg", "WATCHER_HEART_PUNCH": "SOTE_SFX_BossGhostFireAtk_3_v1.ogg",
    # the sound audit of 2026-12-22: the powers' own apply sounds, cards drawn, power cards, gold, the boss stinger
    "BOSS_VICTORY_STINGER": "STS_BossVictoryStinger_1_v3_SFX.ogg", "GOLD_GAIN_3": "SOTE_SFX_Gold_RR3_v3.ogg", "GOLD_GAIN_5": "SOTE_SFX_Gold_RR5_v3.ogg",
    "BLOOD_SWISH": "SOTE_SFX_Blood_1_v2.ogg", "CARD_DRAW_8": "STS_SFX_CardDeal8_v1.ogg", "CARD_POWER_WOOSH": "STS_SFX_PowerWoosh_v1.ogg",
    "CARD_POWER_IMPACT": "STS_SFX_Power_v1.ogg", "EVENT_PURCHASE": "SOTE_SFX_EventPurchase.ogg", "GHOST_FLAMES": "SOTE_SFX_GhostGuardianFlames_v1.ogg",
    "POWER_CONFUSION": "STS_SFX_Confused_v2.ogg", "POWER_DEXTERITY": "STS_SFX_Dexterity_v2.ogg", "POWER_ENTANGLED": "STS_SFX_Entangle_v2.ogg",
    "POWER_METALLICIZE": "STS_SFX_Metallicize_v2.ogg", "POWER_PLATED": "STS_SFX_PlateArmor_v2.ogg", "POWER_STRENGTH": "STS_SFX_Strength_v1.ogg",
    "SPORE_CLOUD_RELEASE": "STS_SFX_SporeCloud.ogg",
    **{"SLEEP_%d-%d" % (a, i + 1): "STS_SleepJingle_%d%s_NewMix_v1.ogg" % (a, "abc"[i]) for a in (2, 3) for i in range(3)},
    # The Beyond's monsters
    "DARKLING_REGROW_1": "STS_SFX_DarklingRegrow_v2.ogg", "DARKLING_REGROW_2": "STS_SFX_DarklingRegrow_2_v2.ogg",
    "MAW_DEATH": "STS_SFX_MawDefeat_v2.ogg", "POWER_CONSTRICTED": "STS_SFX_Constrict_v2.ogg",
    "POWER_INTANGIBLE": "STS_SFX_Intangible_v1.ogg", "POWER_TIME_WARP": "STS_SFX_TimeWarp_v2.ogg",
    "MONSTER_AWAKENED_ATTACK": "STS_SFX_AwakenedOne3Atk_v1.ogg", "MONSTER_AWAKENED_POUNCE": "STS_SFX_AwakenedOnePounce_v2.ogg",
    "MONSTER_DONU_DEFENSE": "STS_SFX_DonuDecaDefense_v2.ogg",
    **{"VO_AWAKENEDONE_%d" % n: "vo/STS_VO_AwakenedOne_%d_v2.ogg" % n for n in (1, 2, 3)},
    **{"VO_GIANTHEAD_%d%s" % (n, l): "vo/STS_VO_GiantHead_%d%s.ogg" % (n, l.lower()) for n in (1, 2) for l in "ABC"},
    **{"VO_NEMESIS_1%s" % l: "vo/STS_VO_Nemesis_1%s.ogg" % l.lower() for l in "ABC"},
    **{"VO_NEMESIS_2%s" % l: "vo/STS_VO_Nemesis_2%s.ogg" % l.lower() for l in "AB"},
}
def pack_sfx(assets, romfs):
    ff = shutil.which("ffmpeg")
    if not ff: print("sfx: ffmpeg not on PATH, no sounds packed"); return
    out = os.path.join(romfs, "sfx"); os.makedirs(out, exist_ok=True)
    for key, fn in SFX.items():
        src = os.path.join(assets, "audio", "sound", fn); dst = os.path.join(out, key + ".pcm")
        if not os.path.exists(src): print("sfx: missing", fn); continue
        if os.path.exists(dst) and os.path.getmtime(dst) >= os.path.getmtime(src): continue
        subprocess.check_call([ff, "-v", "error", "-y", "-i", src, "-ac", "1", "-ar", str(SFX_RATE), "-f", "s16le", dst])
    print("sfx: %d sounds" % len(SFX))

# Music (MainMusic / TempMusic): the act's two tracks, the elite and boss themes, the shop and shrine; re-encoded to
# 32 kHz Vorbis (q2) so Tremor keeps up on the old 3DS. romfs/music/<name>.ogg, streamed by src/audio/music.cpp.
MUSIC = ["STS_MenuTheme_NewMix_v1", "STS_Level1_NewMix_v1", "STS_Level1-2_v2", "STS_EliteBoss_NewMix_v1", "STS_Boss1_NewMix_v1",
         "STS_Merchant_NewMix_v1", "STS_Shrine_NewMix_v1",
         # The City (TheCity: MainMusic's two tracks; BOSS_CITY)
         "STS_Level2_NewMix_v1", "STS_Level2-2_v2", "STS_Boss2_NewMix_v1",
         # The Beyond (TheBeyond: MainMusic's two tracks; BOSS_BEYOND)
         "STS_Level3_v2", "STS_Level3-2_v2", "STS_Boss3_NewMix_v1",
         # The Ending (its one track; BOSS_ENDING; the stinger as the Heart dies) and the credits after it
         "STS_Act4_BGM_v2", "STS_Boss4_v6", "STS_EndingStinger_v1", "STS_Credits_v5",
         # Mind Bloom's fight (playTempBgmInstantly("MINDBLOOM"))
         "STS_Boss1MindBloom_v1",
         # DeathScreen: one of the four stingers, once
         "STS_DeathStinger_1_v3_MUSIC", "STS_DeathStinger_2_v3_MUSIC", "STS_DeathStinger_3_v3_MUSIC", "STS_DeathStinger_4_v3_MUSIC",
         # AbstractMonster.playBossStinger: one of the four, once
         "STS_BossVictoryStinger_1_v3_MUSIC", "STS_BossVictoryStinger_2_v3_MUSIC", "STS_BossVictoryStinger_3_v3_MUSIC", "STS_BossVictoryStinger_4_v3_MUSIC"]
def pack_music(assets, romfs):
    ff = shutil.which("ffmpeg")
    if not ff: print("music: ffmpeg not on PATH, no music packed"); return
    out = os.path.join(romfs, "music"); os.makedirs(out, exist_ok=True)
    for name in MUSIC:
        src = os.path.join(assets, "audio", "music", name + ".ogg"); dst = os.path.join(out, name + ".ogg")
        if not os.path.exists(src): print("music: missing", name); continue
        if os.path.exists(dst) and os.path.getmtime(dst) >= os.path.getmtime(src): continue
        subprocess.check_call([ff, "-v", "error", "-y", "-i", src, "-ar", "32000", "-c:a", "libvorbis", "-q:a", "2", dst])
    print("music: %d tracks" % len(MUSIC))

if __name__ == "__main__":
    if len(sys.argv) != 5: sys.exit(__doc__)
    main(*sys.argv[1:])
    tex3ds_wait()
