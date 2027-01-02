"""Converts a Slay the Spire PC mod (a ModTheSpire .jar) for the 3DS port.

    python tools/modconv/convert.py MyMod.jar [-o out] [--game desktop-1.0.jar] [--class red|green|blue|purple] [--partial] [--no-art]

Writes out/<mod id>/, the folder to put in 3ds/sts3ds/mods/ on the SD card: mod.txt (what it is), mod.bin (its cards, relics and powers, and
their code as the port's instructions), its art, and report.txt. What the port has no counterpart for is left out and named in the report, never
dropped silently. The converted folder holds the mod author's work: keep it to yourself unless they allow sharing it."""
import argparse, shutil, json, os, re, struct, sys, zipfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(os.path.dirname(HERE)); sys.path[:0] = [HERE, os.path.dirname(HERE)]
from classfile import ClassFile, params
import builtin, evaluate as ev
from evaluate import CARD, RELIC, POWER, ACTION, Enum, Obj, Arr, JList, JMap, JClass, JThrow

FORMAT = 3
G = "com/megacrit/cardcrawl/"
GAME_JAR = "C:/Program Files (x86)/Steam/steamapps/common/SlayTheSpire/desktop-1.0.jar"
BASEMOD = {"basemod/abstracts/CustomCard": CARD, "basemod/abstracts/CustomRelic": RELIC, "basemod/abstracts/CustomPlayer": G + "characters/AbstractPlayer", "basemod/abstracts/CustomMonster": G + "monsters/AbstractMonster",
           "basemod/abstracts/CustomPotion": G + "potions/AbstractPotion", "basemod/abstracts/CustomOrb": G + "orbs/AbstractOrb"}
MODIFIER, VARIABLE, POTION = "basemod/abstracts/AbstractCardModifier", "basemod/abstracts/DynamicVariable", G + "potions/AbstractPotion"
# a mod's start, run on the PC already; and the changes to looks no screen here has a place for
# AbstractPotion.initializeColor: a PotionColor's liquid, hybrid and spots
POTION_COLOR = {"BLUE": ("SKY",), "WHITE": ("WHITE", "LIGHT_GRAY"), "FAIRY": ("CLEAR", None, "WHITE"), "ENERGY": ("GOLD",), "EXPLOSIVE": ("ORANGE",), "FIRE": ("RED", "ORANGE"), "GREEN": ("CHARTREUSE",),
                "POISON": ("LIME", None, "FOREST"), "STRENGTH": ("DARK_GRAY", None, "CORAL"), "STEROID": ("DARK_GRAY", "CORAL"), "SWIFT": ((13, 66, 157), None, "CYAN"), "WEAK": ("VIOLET", "MAROON"), "FEAR": ("BLACK", "SCARLET"),
                "ELIXIR": ("GOLD", None, "DARK_GRAY"), "ANCIENT": ("GOLD", "CYAN"), "FRUIT": ("ORANGE", "LIME"), "SNECKO": ("*GREEN_TEXT_COLOR", "*GOLD_COLOR"), "SMOKE": ("GRAY", "DARK_GRAY"), "ATTACK": ("*RED_TEXT_COLOR", "FIREBRICK"),
                "SKILL": ("FOREST", "CHARTREUSE"), "POWER": ("NAVY", "SKY")}
START = {"receiveEditStrings", "receiveEditCards", "receiveEditRelics", "receiveEditKeywords", "receivePostInitialize"}
PLAYER = ["IRONCLAD", "THE_SILENT", "DEFECT", "WATCHER"]
CLASSES = ["RED", "GREEN", "BLUE", "PURPLE"]
TYPES = ["ATTACK", "SKILL", "POWER", "STATUS", "CURSE"]; COLORS = CLASSES + ["COLORLESS", "CURSE"]; RARITIES = ["BASIC", "SPECIAL", "COMMON", "UNCOMMON", "RARE", "CURSE"]
TARGETS = ["ENEMY", "ALL_ENEMY", "SELF", "NONE", "SELF_AND_ENEMY", "ALL"]; TIERS = ["STARTER", "COMMON", "UNCOMMON", "RARE", "SHOP", "BOSS", "SPECIAL", "DEPRECATED"]
FLAGS = {"exhaust": 1, "isEthereal": 2, "selfRetain": 4, "isInnate": 8, "returnToHand": 16, "shuffleBackIntoDrawPile": 32, "isMultiDamage": 64, "purgeOnUse": 128}
TAGS = {"STRIKE": 256, "STARTER_STRIKE": 512, "STARTER_DEFEND": 1024, "HEALING": 2048}
UPS = {"Damage": 0, "Block": 1, "MagicNumber": 2, "BaseCost": 3, "Description": 4, "SetFlag": 5, "ClearFlag": 6, "SetTarget": 7}

# ---- what the port can do, read from its own source
def port():
    src = lambda f: open(os.path.join(ROOT, "src", "modding", f), encoding="utf8").read()
    n = src("natives.cpp"); i = n.index("const NativeField kFields")
    fns = set(re.findall(r'\{"([A-Za-z]+\.(?:<init>|\w+)(?::[A-Z])?)", ?(?:NATIVE|RED)', n[:i]))
    fields = set(re.findall(r'\{"([A-Za-z]+\.\w+)", ?(?:GET|monsters)', n[i:])) | {"AbstractCard." + x for x in re.findall(r"CARD_INT\((\w+)\)", n[i:])} | {"AbstractCard." + x for x in re.findall(r'CARD_FLAG\("(\w+)"', n[i:])}
    fields |= {"AbstractCreature." + x for x in re.findall(r"CRE_INT\((\w+)\)", n[i:])} | {"AbstractPlayer." + x for x in re.findall(r"PILE\((\w+)\)", n[i:])}
    hooks = {}
    b = src("bridge.cpp") + src("basemod.cpp")
    for c, m in re.findall(r'HOOK\("(\w+)\." (?:name)|HOOK\("(\w+\.\w+)"\)', b):
        if m: k, h = m.split("."); hooks.setdefault(k, set()).add(h)
    hooks.setdefault("AbstractRelic", set()).update(re.findall(r'R0\(\w+, "(\w+)"\)', b))
    return fns, fields, hooks, {m: k for k, m in enumerate(re.findall(r"OP\((\w+)\)", src("ops.def").split("unreadable")[1]))}
FNS, FIELDS, HOOKS, OP = port()

# Java's own classes that one of the port's stands in for
ALIAS = {"List": "ArrayList", "Collection": "ArrayList", "LinkedList": "ArrayList", "HashSet": "ArrayList", "Set": "ArrayList", "Iterable": "ArrayList", "AbstractList": "ArrayList", "IntStream": "Stream", "BaseStream": "Stream",
         "StringBuffer": "StringBuilder", "CharSequence": "String", "AbstractCollection": "ArrayList"}
# looks and sounds the port has its own of, or goes without: such a call does nothing
VISUAL = ("com/badlogic/gdx/graphics", G + "vfx/", G + "unlock/", G + "helpers/ImageMaster", G + "helpers/ScreenShake", G + "helpers/CardHelper", G + "helpers/Hitbox", G + "helpers/FontHelper", G + "audio/", "org/apache/logging", "com/badlogic/gdx/math/Vector",
          "com/badlogic/gdx/math/Interpolation", "java/io/PrintStream", "com/esotericsoftware/spine", G + "helpers/PowerTip", G + "helpers/TipHelper", G + "helpers/GameDictionary", G + "localization/Keyword")
VISUAL_METHODS = {"flash", "superFlash", "flashWithoutSound", "beginGlowing", "stopGlowing", "unhover", "lighten", "darken", "targetAngle", "setAngle", "moveToDiscardPileEffect", "loadRegion", "playApplyPowerSfx", "initializeDescription", "updateDescription",
                  "useFastAttackAnimation", "useSlowAttackAnimation", "useHopAnimation", "useShakeAnimation", "useStaggerAnimation", "useFastShakeAnimation", "initializeTips", "beginLongPulse", "beginPulse", "stopPulse", "healthBarUpdatedEvent", "refreshHandLayout",
                  "glowCheck", "shouldFlipVfx", "initializeTitle", "setAnimation", "addAnimation"}
VISUAL_FIELDS = {"effectList", "effectsQueue", "topLevelEffects", "topLevelEffectsQueue", "hb", "hb_x", "hb_y", "hb_w", "hb_h", "drawX", "drawY", "animX", "animY", "current_x", "current_y", "target_x", "target_y", "drawScale", "targetDrawScale", "angle", "targetAngle", "glowColor", "WIDTH",
                 "HEIGHT", "scale", "xScale", "yScale", "img", "region48", "region128", "outlineImg", "largeImg", "sound", "music", "screenShake", "tips", "rotation", "color", "c", "logger", "flipHorizontal", "state", "cX", "cY", "isGlowing", "dialogX", "dialogY", "transparency"}
# a game's field the port has no place for, which only the mod's own object reads back
OWN_FIELDS = {"AbstractCardModifier": {"priority"}, "AbstractPotion": {"ID", "name", "description", "potency", "isThrown", "targetRequired", "rarity", "size", "slot", "isObtained", "discarded", "canUse", "labOutlineColor", "liquidColor", "hybridColor", "spotsColor"},
              "AbstractGameAction": {"actionType", "duration", "startDuration", "attackEffect", "damageType"}, "AbstractPower": {"name", "description", "img", "region48", "region128", "DESCRIPTIONS", "isPostActionPower", "powerStrings"},
              "AbstractRelic": {"description", "DESCRIPTIONS", "name", "relicId", "tips", "pulse", "grayscale", "usedUp", "flavorText", "tier"}, "AbstractCard": {"name", "rawDescription", "tags", "cardsToPreview", "cantUseMessage", "upgradedDamage", "upgradedBlock", "upgradedMagicNumber", "upgradedCost", "isCostModified", "isCostModifiedForTurn"}}
# methods of the mod's the port does not call, and need not: looks, texts and what the converter has worked out already
FINE = {"<init>", "<clinit>", "upgrade", "makeCopy", "canUpgrade", "updateDescription", "getUpdatedDescription", "initializeDescription", "triggerOnGlowCheck", "render", "renderAmount", "renderIcons", "update", "updateParticles", "playApplyPowerSfx", "playLandingSFX", "loadRegion", "renderInTopPanel", "renderCounter",
        "getCustomSound", "unlock", "displayUpgrades", "toString", "initializeTips", "setDescription", "getCardDescriptors", "getTitleColor", "renderInCompendium", "getLargeImage", "dispose", "hover", "unhover", "renderCardTip", "renderSmallEnergy", "upgradeName", "loadCardImage", "makeSameInstanceOf", "makeStatEquivalentCopy"}

short = lambda c: re.split(r"[/$]", c)[-1]
letter = lambda d: "L" if d[0] in "L[" else d[0] if d[0] in "FJDV" else "I"

class Game:
    """The user's own copy, for what its classes are: who extends whom, the order of its enums, its cards' ids."""
    def __init__(s, path): s.z = zipfile.ZipFile(path); s.names = set(s.z.namelist()); s.k = {}
    def cls(s, n):
        if n not in s.k: s.k[n] = ClassFile(s.z.read(n + ".class")) if n + ".class" in s.names else None
        return s.k[n]
    def sup(s, n):
        if n in BASEMOD: return BASEMOD[n]
        k = s.cls(n); return k.sup if k else None
    def enum(s, n):
        k = s.cls(n); return [f for f, (fl, d, _) in k.fields.items() if fl & 0x4000] if k and k.sup == "java/lang/Enum" else None
    def card_id(s, n):
        k = s.cls(n); c = n
        while c and c != CARD: c = s.sup(c)
        return k.fields["ID"][2][1] if k and c and k.fields.get("ID", (0, 0, 0))[2] else None

class World(ev.World):
    """evaluate.World, with what it takes to run a whole mod's start."""
    def __init__(s, game, *a): super().__init__(*a); s.game = game; s.warn = []; s.vars = []; s.keys = set(); s.extra = []; s.words = []; s.potions = []; s.saves = []
    def make(s, cls):
        o = super().make(cls)
        if s.isa(cls, MODIFIER): o.f.setdefault("priority", 0)
        if s.isa(cls, POTION): o.f.update(potency=0, description="", name="", ID="", isThrown=0, targetRequired=0)
        return o
    def named(s, cls, name):
        """The method of that name the class has, its own or its parents' in the mod."""
        for k in s.chain(cls):
            if k in s.c:
                m = [x for (n, d), x in s.c[k].methods.items() if n == name and x.code is not None]
                if m: return next((x for x in m if not x.flags & 0x40), m[0])      # (not the bridge a generic one has)
    def says(s, o, name, d, *v): return s.call("invokevirtual", (o.cls, name, d), o, list(v), *params(d))
    def colour(s, n, owner="com/badlogic/gdx/graphics/Color"):
        """One of libGDX's colours (or of Settings'), as its own class sets them."""
        k = s.game.cls(owner); v = []
        for op, a in k.methods["<clinit>", "()V"].code:
            if op == "new": v = []
            elif op.startswith("fconst"): v.append(float(op[7]))
            elif op == "iconst_m1": v.append(-1)
            elif op.startswith("ldc"): v.append(a[1])
            elif op == "putstatic":
                if a[1] == n: return None if not v or isinstance(v[0], str) else v if len(v) == 4 else [(v[0] >> i & 255) / 255 for i in (24, 16, 8, 0)]
                v = []
        return None
    def getstatic(s, a):
        if a[1] == "player" and short(a[0]) == "AbstractDungeon" and getattr(s, "player", None): return s.player
        v = super().getstatic(a); t = a[2][1:-1]
        if t == "com/badlogic/gdx/graphics/Color" and a[0].startswith("com/") and a[0] not in s.c and isinstance(v, (Obj, Enum)):
            v = Obj(t); v.f["rgba"] = s.colour(a[1], a[0])
        if v is None and a[2][0] == "L" and s.game.enum(t) is not None: v = Enum(t, a[1])       # @SpireEnum: one the mod adds
        return v
    def native(s, cls, name, desc, o, v, ps, r):
        if isinstance(o, Enum) and name in ("ordinal", "compareTo", "hashCode"): e = s.game.enum(o.cls) or []; return e.index(o.name) if o.name in e else 90
        if name == "values" and s.game.enum(cls) is not None: return Arr("L", [Enum(cls, x) for x in s.game.enum(cls)])
        if short(cls) == "Color" and cls.startswith("com/badlogic"):
            if name == "<init>" and v: o.f["rgba"] = v[:] if len(v) == 4 else v[0].f.get("rgba") if isinstance(v[0], Obj) else [(v[0] >> i & 255) / 255 for i in (24, 16, 8, 0)] if isinstance(v[0], int) else None; return None
            if name == "cpy": return o
            if name == "valueOf" and isinstance(v[0], str): h = v[0].lstrip("#"); x = Obj(cls); x.f["rgba"] = [int(h[i:i + 2], 16) / 255 for i in range(0, len(h) - 1, 2)] + [1.0] * (len(h) < 8); return x
        if short(cls) == "CardHelper" and name == "getColor": x = Obj("com/badlogic/gdx/graphics/Color"); x.f["rgba"] = [q / 255 for q in v] + [1.0]; return x
        if cls == "basemod/helpers/CardModifierManager" and name == "addModifier":      # from a card's constructor: as the PC's does it
            c, m = v; D = "(L" + CARD + ";)"
            if s.named(m.cls, "shouldApply") and not s.says(m, "shouldApply", D + "Z", c): return None
            c.f.setdefault("cardmods", JList()).append(m); c.f["cardmods"].sort(key=lambda x: x.f.get("priority", 0))
            for n in ("onInitialApplication", "onCardModified"):
                if s.named(m.cls, n): s.says(m, n, D + "V", c)
            return None
        if isinstance(o, Obj) and o.cls in s.c and s.isa(o.cls, POTION):
            if name == "<init>":
                st = [x for x in v if isinstance(x, str)]; en = {short(x.cls): x for x in v if isinstance(x, Enum)}; cs = [x for x in v if x is None or (isinstance(x, Obj) and short(x.cls) == "Color")]
                o.f.update(name=st[0], ID=st[1], rarity=en.get("PotionRarity"), size=en.get("PotionSize"), colour=en.get("PotionColor"), colours=cs); return None
            if name == "getPotency" and not v: return s.says(o, "getPotency", "(I)I", 0)
        if cls == "basemod/BaseMod":
            if name == "addKeyword":
                w = next(x for x in v if isinstance(x, Arr)); i = v.index(w); d = v[i + 1]; s.words.append(([x for x in w if x], v[i - 1] if i else None, d)); return None
            if name == "addPotion": s.potions.append((str(v[0]), v[1:4], v[4], v[5].name if len(v) > 5 and v[5] else None)); return None
            if name == "addSaveField": s.saves.append((v[0], v[1])); return None
            if name in ("loadCustomStringsFile", "loadCustomStrings", "loadCustomStringsFile"):
                t = v[1] if name == "loadCustomStrings" else s.read(v[1]); kind = re.sub("Strings$", "", short(v[0]))
                try: s.strings.update({(kind, k): e for k, e in json.loads(t or "{}", strict=False).items()})
                except ValueError as e: s.warn.append("%s: %s" % (v[1][:60], e))
                return None
            if name == "addDynamicVariable": s.vars.append(v[0]); return None
            if name.startswith("add") and name not in ("addCard", "addRelic", "addRelicToCustomPool"): s.extra.append(name + " " + next((short(x.cls) if isinstance(x, Obj) else short(x) for x in v if isinstance(x, (Obj, JClass))), "")); return None
        if cls == "basemod/AutoAdd":
            if name == "<init>": o.f["under"] = ""; return None
            if name == "packageFilter": o.f["under"] = (v[0].rpartition("/")[0] if isinstance(v[0], JClass) else v[0].replace(".", "/")) + "/"; return o
            if name in ("cards", "any"):
                want = CARD if name == "cards" else v[0]
                for c in sorted(s.c):
                    k = s.c[c]
                    if c.startswith(o.f["under"]) and not k.flags & 0x400 and ("<init>", "()V") in k.methods and s.isa(c, want) and not any("AutoAdd$Ignore" in (x or "") for x in k.annotations):
                        try: x = s.new(c)
                        except JThrow as e: s.warn.append("%s: %s" % (short(c), e)); continue
                        s.cards.append(x) if want == CARD else s.lam(v[1], Obj("basemod/AutoAdd$Info"), x)
                return None
            return o
        return super().native(cls, name, desc, o, v, ps, r)

class Lack(Exception): pass
# what overriding these leaves different, when the rest still works
NOTED = {"canSpawn": "it may turn up where the PC game would hold it back"}

class Converter:
    def __init__(s, jar, game, cls="RED", partial=False, share=False):
        s.share = share; s.shared = []; s.z = zipfile.ZipFile(jar); s.game = game; s.partial = partial; s.home = cls; s.report = []; s.c = {}; s.taken = set()
        for n in s.z.namelist():
            if n.endswith(".class") and not n.startswith("META-INF"):
                try: k = ClassFile(s.z.read(n)); s.c[k.name] = k
                except (ValueError, IndexError, struct.error) as e: s.report.append("unreadable class %s: %s" % (n, e))
        s.info = s.meta(jar); strings = {}
        for k in ("card", "relic", "power"):                  # the game's own first, for its classes taken in below
            strings.update({(k.capitalize(), i): e for i, e in json.loads(game.z.read("localization/eng/%ss.json" % k).decode("utf-8-sig"), strict=False).items()})
        for n in s.z.namelist():                              # its English texts, also where it finds their place itself
            if n.endswith(".json") and not re.search(r"/(?!eng/)[a-z]{3}/", n.lower()):
                m = re.search(r"(card|relic|power)", n.rsplit("/", 1)[-1].lower())
                if m:
                    try: strings.update({(m[1].capitalize(), k): e for k, e in json.loads(s.z.read(n).decode("utf-8-sig"), strict=False).items() if isinstance(e, dict)})
                    except (ValueError, AttributeError): pass
        s.w = World(game, s.c, game.sup, strings, s.read); s.need = {}; s.str = {}; s.strs = []; s.k = {}; s.ks = []
        s.cls = {}; s.order = []; s.statics = {}; s.use = {}; s.pows = {}; s.keptl = []; s.kid = {}; s.live = []
    def read(s, p):
        try: return s.z.read(p.lstrip("/")).decode("utf-8-sig")
        except KeyError: return "{}"
    def meta(s, jar):
        try: j = json.loads(s.z.read("ModTheSpire.json").decode("utf-8-sig"), strict=False)
        except (KeyError, ValueError): j = {}
        n = os.path.splitext(os.path.basename(jar))[0]; a = j.get("author_list") or j.get("author") or []
        return {"id": re.sub(r"[^A-Za-z0-9_-]", "_", j.get("modid") or n)[:40], "name": j.get("name") or n, "author": ", ".join(a) if isinstance(a, list) else str(a), "version": str(j.get("version", "")), "about": j.get("description", "")}
    # ---- what the mod adds
    def start(s):
        if s.info["id"].lower() in builtin.LIBRARIES: raise SystemExit(builtin.LIBRARIES[s.info["id"].lower()])
        ini = [k for k in s.c.values() if any("SpireInitializer" in (a or "") for a in k.annotations)]
        if not ini: raise SystemExit("There is no mod in this file (no @SpireInitializer class). ModTheSpire.jar and BaseMod.jar are the PC's loader and library: nothing to convert in them.")
        for k in ini:
            m = k.methods.get(("initialize", "()V")); s.w.init(k.name)
            try:
                if m: s.w.run(m, [])
            except JThrow as e: s.report.append("its start stopped early (%s): what it would add after that is missing" % e)
            except (TypeError, KeyError, AttributeError, ValueError, IndexError, RecursionError) as e:
                s.report.append("its start could not be followed to its end (%s: %s): what it would add after that is missing" % (type(e).__name__, e))
        for o, only in list(s.w.subs):                                    # once everything is there
            m = s.w.find(o.cls, "receivePostInitialize", "()V")
            if not m or only not in ("", "PostInitializeSubscriber"): continue
            try: s.w.steps = 0; s.w.run(m, [o])
            except (JThrow, TypeError, KeyError, AttributeError, ValueError, IndexError, RecursionError) as e: s.report.append("its receivePostInitialize could not be followed to its end (%s): what it would add after that is missing" % e)
        s.report += s.w.warn if isinstance(s.w.warn, list) else [s.w.warn]
        for e in s.w.extra: s.report.append("not converted: BaseMod.%s" % e)
        pat = [short(k.name) for k in s.c.values() if any("SpirePatch" in (a or "") for a in k.annotations)]
        if pat: s.report.append("not converted: %d changes to the game's own code (%s)" % (len(pat), ", ".join(pat[:12]) + (" ..." if len(pat) > 12 else "")))
        known = {x.cls for x in s.w.cards} | {x[0].cls for x in s.w.relics}
        for k in s.c.values():
            if k.flags & 0x400 or k.name in known: continue
            for b, t in ((CARD, "card"), (RELIC, "relic")):
                if s.w.isa(k.name, b): s.report.append("%s %s: the mod never adds it, as far as its start could be followed" % (t, short(k.name)))
    # ---- which of a class's methods can run
    def base(s, c):
        for b in (CARD, RELIC, POWER, ACTION):
            if s.w.isa(c, b): return b
    def game_base(s, c): return s.w.base(c) or "java/lang/Object"
    def key(s, table, cls, name):
        c = cls
        while c:
            q = short(c); q = ALIAS.get(q, q) + "." + name
            if q in table: return q
            if name == "<init>": return None
            c = s.game.sup(c)
        q = ALIAS.get(short(cls), short(cls)) + "." + name
        return q if q in table else "Object." + name if "Object." + name in table else None
    def visual(s, cls, name=None, desc=""):
        if cls.startswith("com/badlogic/gdx/math/MathUtils"): return False
        r = desc.rpartition(")")[2]
        return cls.startswith(VISUAL) or (name in VISUAL_METHODS and not cls in s.c) or any(t in r for t in ("/Texture", "/AtlasRegion", "graphics/Color")) or s.w.isa(cls, G + "vfx/AbstractGameEffect")
    def take(s, c):
        """One of the game's own actions or powers that the port does not have by name: its code is converted like the mod's, from the user's copy."""
        if c in s.c: return True
        if s.share: return False                                         # nothing of the game goes into a shared mod
        k = s.game.cls(c); outer = c.rpartition("$")[0]
        if not k or k.flags & 0x200 or c in (ACTION, POWER) or s.key(FNS, c, "<init>"): return False
        if not (outer in s.taken or (c.startswith((G + "actions/", G + "powers/")) and (s.w.isa(c, ACTION) or s.w.isa(c, POWER)))): return False
        s.c[c] = k; s.taken.add(c)
        return True
    def roots(s, c):
        """The methods of a mod's class that the port calls by itself."""
        b = s.base(c); out = []; g = s.game_base(c); hs = list(HOOKS.get(short(b), ())) if b else []
        if g in (MODIFIER, VARIABLE): hs += HOOKS[short(g)]
        faces = {i for k in s.w.chain(c) if k in s.c for i in s.c[k].interfaces}
        if "basemod/abstracts/CustomSavable" in faces and b == RELIC: hs += HOOKS["CustomSavable"]
        if any(i.startswith("basemod/interfaces/") for i in faces): hs += HOOKS["Subscriber"]
        for h in sorted(hs):
            for k in s.w.chain(c):
                if k in s.c:
                    m = [x for (n, d), x in s.c[k].methods.items() if n == h and x.code is not None]
                    if m: out.append(m[0]); break
        return out
    def missed(s, c):
        """Overrides of the game's methods that nothing in the port will call."""
        b = s.base(c); out = []
        if not b: return out
        for k in s.w.chain(c):
            if k not in s.c: break
            for (n, d), m in s.c[k].methods.items():
                if m.static or n in FINE or n in NOTED or n in HOOKS.get(short(b), ()): continue
                g = s.game.cls(b)
                if (n, d) in g.methods: out.append("%s (the port never calls it)" % n) if n not in ("onEquip", "onUnequip") or not s.w.isa(c, RELIC) else None
        g = s.game_base(c)
        if g not in (b, *BASEMOD) and s.roots(c) and b: out.append("it builds on the game's own %s" % short(g))
        return out
    def reach(s, todo, also=()):
        """Everything that can run from these methods: {method}, and what is missing in the port for it."""
        seen = set(); lack = {}; todo = list(todo); made = set(); calls = set()
        def add(m):
            if m and m not in seen and m.code is not None: seen.add(m); todo.append(m)
        def made_(c):
            if c in made or c not in s.c: return
            made.add(c)
            for x in s.missed(c): lack.setdefault("%s of %s" % (x, short(c)), 0)
            for m in s.roots(c): add(m)
            for q in s.w.chain(c):                                       # what was called on its parents before it was made
                for (oc, n, d) in list(calls):
                    if q == oc: add(s.w.find(c, n, d))
            m = s.c[c]
            for i in m.interfaces:                                       # an interface's methods are called through it
                if i in s.c or i.startswith("java/util/function"):
                    for (n, d), x in m.methods.items():
                        if not x.static and n not in FINE: add(x)
        first, todo = todo, []
        for m in first: add(m)
        for c in also: made_(c)
        while todo:
            m = todo.pop()
            for op, a in m.code:
                try:
                    if op.startswith("invoke") and op != "invokedynamic": s.link(op, a, add, calls, made)
                    elif op == "invokedynamic":
                        k = s.c[m.cls]; b = k.bootstraps[a[0]]; h = k.const(b[0])
                        if h[1][1] != "makeConcatWithConstants": t = k.const(b[1][1]); s.link({6: "invokestatic", 7: "invokespecial", 8: "new"}.get(t[2], "invokevirtual"), t[1], add, calls, made)
                    elif op in ("getstatic", "putstatic", "getfield", "putfield"): s.field(op, a)
                    elif op == "new":
                        s.take(a)
                        if a in s.c and s.w.isa(a, CARD): s.cardid(a)
                        elif a in s.c: made_(a)
                        elif not s.visual(a) and not s.game.card_id(a) and not s.key(FNS, a, "<init>") and "Exception" not in a: raise Lack("new %s" % short(a))
                    elif op in ("multianewarray", "dup2_x2", "jsr", "ret"): raise Lack("the instruction " + op)
                except Lack as e: lack.setdefault(str(e), 0)
        return seen, made, list(lack)
    def cardid(s, c):
        for x in s.w.cards:
            if x.cls == c: return x.f["cardID"]
        raise Lack("a card the mod never registers (%s)" % short(c))
    def link(s, op, a, add, calls, made):
        c, n, d = a
        if c.startswith("["): return
        if n == "<init>" or op == "invokestatic": s.take(c)
        if c in s.c:
            if s.w.isa(c, CARD) and n in ("upgrade", "canUpgrade", "makeCopy", "<init>"): return s.cardid(c) if n == "<init>" else None
            if s.visual(c, n, d): return
            m = s.w.find(c, n, d)
            if m: add(m)
            if op in ("invokevirtual", "invokeinterface"):
                calls.add((c, n, d))
                for q in made:
                    if s.w.isa(q, c): add(s.w.find(q, n, d))
            if m or (s.c[c].flags & 0x600 and op != "invokespecial"): 
                if m and m.code is not None or not m: return
                return
            c = s.game_base(c)
        if s.visual(c, n, d) or "Exception" in c: return
        if op in ("invokevirtual", "invokeinterface"): calls.add((c, n, d)); [add(s.w.find(q, n, d)) for q in made if s.w.isa(q, c)]
        if c.startswith("java/util/function") or (c == "java/lang/Enum" and n == "valueOf"): return
        if c in BASEMOD: c = BASEMOD[c]
        if n == "<init>" and (s.game.card_id(c) or c in (CARD, RELIC)): return
        if c == G + "core/CardCrawlGame" and n == "getPrefs": return
        if not s.key(FNS, c, n): raise Lack("%s.%s" % (short(c), n))
    def field(s, op, a):
        c, n, d = a; s.take(c); o = s.w.owner(c, n)
        if o in s.c and n in s.c[o].fields: return
        c = s.game_base(c) if c in s.c else c; c = BASEMOD.get(c, c)
        if op == "getstatic" and (d[1:-1] == c or s.game.enum(d[1:-1]) is not None) and s.game.enum(d[1:-1]) is not None: return
        if s.visual(c) or n in VISUAL_FIELDS or (d[0] == "L" and s.visual(d[1:-1])): return
        if "/localization/" in c: return
        k = s.key(FIELDS, c, n)
        if k: return
        q = c
        while q:
            if n in OWN_FIELDS.get(short(q), ()): return
            q = s.game.sup(q)
        raise Lack("%s.%s" % (short(c), n))
    # ---- the file's tables
    def S(s, t):
        t = (t or "").replace("\0", "")
        if t not in s.str: s.str[t] = len(s.strs); s.strs.append(t)
        return s.str[t]
    def K(s, *v):
        if v not in s.k: s.k[v] = len(s.ks); s.ks.append(v)
        return s.k[v]
    def value(s, v, d="L", deep=0):
        """A value worked out on the PC, as a constant; what can't be one is null."""
        if d[0] == "F": return s.K("F", float(v or 0))
        if d[0] == "D": return s.K("D", float(v or 0))
        if d[0] == "J": return s.K("J", int(v or 0))
        if d[0] not in "L[": return s.K("I", ev.i32(int(v or 0)))
        if v is None or deep > 4: return s.K("N")
        if isinstance(v, Enum): return s.enum(v)
        if isinstance(v, JClass): return s.klass(str(v))
        if isinstance(v, str): return s.K("S", s.S(v))
        if isinstance(v, bool) or isinstance(v, int): return s.K("I", ev.i32(int(v)))
        if isinstance(v, float): return s.K("F", v)
        if isinstance(v, Arr): t = d[1:] if d[0] == "[" else "L" if v.t in "SL" else v.t; return s.K("A", *[s.value(x, t, deep + 1) for x in v])
        if isinstance(v, (list, tuple)): return s.K("A", *[s.value(x, "L", deep + 1) for x in v])
        if id(v) in s.kid: return s.K("P", s.kid[id(v)])
        if isinstance(v, Obj):
            if "v" in v.f and v.cls.startswith("java/util/"): return s.value(list(v.f["v"]), "L", deep + 1) if not isinstance(v.f["v"], dict) else s.K("N")
            if v.cls in s.c and not s.base(v.cls): return s.obj(v, deep)
            if "/localization/" in v.cls: return s.K("O", -1, s.S(short(v.cls)), *[q for k, x in v.f.items() if x is not None for q in (s.S(k), s.value(x, "L", deep + 1))])
        return s.K("N")
    def obj(s, v, deep=0):
        c = s.klass_index(v.cls); sl = s.slots(v.cls); w = s.c[v.cls]
        return s.K("O", c, s.S(short(v.cls)), *[q for (n, d), i in sl.items() if v.f.get(n) not in (None, 0, 0.0) for q in (s.S("#%d" % i), s.value(v.f[n], d, deep + 1))], *((s.S("priority"), s.K("I", int(v.f["priority"]))) if s.w.isa(v.cls, MODIFIER) and v.f.get("priority") else ()))
    def enum(s, e):
        o = s.game.enum(e.cls) or []; return s.K("E", s.S(short(e.cls) + "." + e.name), o.index(e.name) if e.name in o else 90)
    def klass(s, c):
        if c in s.c and not s.w.isa(c, CARD): return s.K("C", s.klass_index(c), s.S(short(c)), s.S(""))
        i = ""
        if c in s.c: i = next((x.f["cardID"] for x in s.w.cards if x.cls == c), "")
        elif "/" in c: i = s.game.card_id(c) or ""
        return s.K("C", s.klass_index(c) if c in s.c else -1, s.S(short(c)), s.S(i))
    def klass_index(s, c):
        if c not in s.cls:
            if s.c[c].sup in s.c: s.klass_index(s.c[c].sup)
            s.cls[c] = len(s.order); s.order.append(c)
        return s.cls[c]
    def slots(s, c):
        out = {}
        for k in [k for k in s.w.chain(c) if k in s.c][::-1]:
            for n, (fl, d, _) in s.c[k].fields.items():
                if not fl & 8: out[n, d] = len(out)
        return out
    def ref(s, op, a, here):
        c, n, d = a; ps, r = params(d); nat = ""; start = -1; L = letter(r)
        own = c in s.c; skip = own and s.w.isa(c, CARD) and n in ("upgrade", "canUpgrade", "makeCopy", "<init>")
        vis = s.visual(c, n, d)
        if own and not vis and not skip:
            m = s.w.find(c, n, d)
            if m: start = s.klass_index(c)
        if not vis and not (skip and n == "<init>"):
            g = BASEMOD.get(s.game_base(c) if own else c, s.game_base(c) if own else c)
            if g.startswith("["): nat = ""
            else:
                nat = s.key(FNS, g, n) or ""
                if nat and ps and ps[0] in "ZC" and nat + ":" + ps[0] in FNS: nat += ":" + ps[0]
                if n == "valueOf" and ps and ps[0] in "ZC" and nat == "String.valueOf": nat = "String.valueOf:" + ps[0]
        if vis and L == "L": L = "U"
        return s.K("M", s.S(n), s.S(d), s.S(nat), len(ps), ord(L), start)
    def fref(s, a):
        c, n, d = a; o = s.w.owner(c, n)
        if o in s.c and n in s.c[o].fields:
            fl, fd, _ = s.c[o].fields[n]
            if fl & 8:
                if (o, n) not in s.statics: s.w.init(o); s.statics[o, n] = len(s.statics)
                return s.K("f", s.S(n), s.S(""), s.statics[o, n], ord(letter(d)))
            s.klass_index(c if c in s.c else o); return s.K("f", s.S(n), s.S(""), s.slots(o)[n, d], ord(letter(d)))
        c = s.game_base(c) if c in s.c else c; c = BASEMOD.get(c, c); L = letter(d)
        k = s.key(FIELDS, c, n)
        if not k and L == "L" and (s.visual(c) or n in VISUAL_FIELDS or s.visual(d.strip("[L;"))): L = "U"
        return s.K("f", s.S(n), s.S(k or short(c) + "." + n), -1, ord(L))
    def code(s, m):
        out = []; k = s.c[m.cls]; C = {"eq": 0, "ne": 1, "lt": 2, "ge": 3, "gt": 4, "le": 5}
        E = lambda op, a=0, b=0: out.append((OP[op], a & 255, b & 65535))
        def lit(i):
            if i > 65535: raise SystemExit("this mod has more constants than the port can hold")
            return i
        for op, a in m.code:
            t = op[0]; o = op[1:]
            if op == "nop": E("NOP")
            elif op.startswith("iconst"): E("ICONST", 0, -1 if op[7] == "m" else int(op[7]))
            elif op in ("bipush", "sipush"): E("ICONST", 0, a)
            elif op == "aconst_null": E("ACONST")
            elif op[1:6] == "const": E("LDC", 0, lit(s.K({"l": "J", "f": "F", "d": "D"}[t], (int if t == "l" else float)(op[7]))))
            elif op.startswith("ldc"):
                if a[0] == "I" and -32768 <= a[1] < 32768: E("ICONST", 0, a[1])
                else: E("LDC", 0, lit(s.klass(a[1]) if a[0] == "C" else s.K("S", s.S(a[1])) if a[0] == "S" else s.K(a[0], a[1])))
            elif o == "load" and t in "ilfda": E("LOAD", 0, a)
            elif o == "store" and t in "ilfda": E("STORE", 0, a)
            elif o == "aload": E("ALOADX")
            elif o == "astore": E("ASTOREX")
            elif op in ("pop", "pop2", "dup", "dup_x1", "dup_x2", "dup2", "dup2_x1", "swap"): E(op.upper())
            elif t in "ilfd" and o in ("add", "sub", "mul", "div", "rem", "neg", "shl", "shr", "ushr", "and", "or", "xor"): E(o.upper())
            elif op == "iinc":
                E("IINC", a[0], a[1])
                if a[0] > 255: raise SystemExit("a method with more than 255 variables")
            elif len(op) == 3 and op[1] == "2": E("CONV", ord(op[2].upper() if op[2] != "l" else "J"))
            elif "cmp" in op and not op.startswith("if"): E("CMP", op[-1] == "g")
            elif op.startswith("if_icmp"): E("IFI", C[op[-2:]], a)
            elif op.startswith("if_acmp"): E("IFA", C[op[-2:]], a)
            elif op in ("ifnull", "ifnonnull"): E("IFNULL", op == "ifnonnull", a)
            elif op.startswith("if"): E("IF", C[op[2:]], a)
            elif op == "goto": E("GOTO", 0, a)
            elif op.endswith("switch"): E("SWITCH", 0, lit(s.K("W", a[0], *[q for p in a[1] for q in p])))
            elif op == "return": E("RET")
            elif op.endswith("return"): E("RETV")
            elif op == "getstatic" and a[0] not in s.c and a[2][0] == "L" and a[1] in (s.game.enum(a[2][1:-1]) or ()): E("LDC", 0, lit(s.enum(Enum(a[2][1:-1], a[1]))))
            elif op in ("getstatic", "putstatic", "getfield", "putfield"): E({"getstatic": "GETS", "putstatic": "PUTS", "getfield": "GETF", "putfield": "PUTF"}[op], 0, lit(s.fref(a)))
            elif op in ("invokevirtual", "invokeinterface"): E("INVV", 0, lit(s.ref(op, a, m.cls)))
            elif op == "invokespecial": E("INVS", 0, lit(s.ref(op, a, m.cls)))
            elif op == "invokestatic": E("INVT", 0, lit(s.ref(op, a, m.cls)))
            elif op == "invokedynamic":
                b = k.bootstraps[a[0]]; h = k.const(b[0]); ps, r = params(a[2])
                if h[1][1] == "makeConcatWithConstants":
                    cs = iter([k.const(c)[1] for c in b[1][1:]]); E("INDY", 0, lit(s.K("K", s.S("".join(ev.jstr(next(cs)) if ch == "\2" else ch for ch in k.const(b[1][0])[1])), s.S("".join("L" if p[0] in "L[" else p for p in ps)))))
                else: t_ = k.const(b[1][1]); E("INDY", 0, lit(s.K("B", s.ref("", t_[1], m.cls), t_[2], len(ps))))
            elif op == "new": E("NEW", 0, lit(s.klass(a)))
            elif op in ("newarray", "anewarray"): E("NEWARR", ord("L" if t == "a" else {6: "F", 7: "D", 11: "J"}.get(a, "I")))
            elif op == "arraylength": E("LEN")
            elif op == "checkcast": E("CAST", 0, lit(s.klass(a)))
            elif op == "instanceof": E("INSTOF", 0, lit(s.klass(a)))
            elif op == "athrow": E("THROW")
            elif op.startswith("monitor"): E("POP")
            else: E("THROW")
        return out
    # ---- cards, relics, powers
    def text(s, t, c, up):
        """A card's text: BaseMod's own variables worked out, the mod's prefix off its keywords."""
        for v in s.w.vars:
            try:
                key = s.w.says(v, "key", "()Ljava/lang/String;")
                if key in s.live: continue
                if key and "!" + key + "!" in t: t = t.replace("!" + key + "!", str(s.w.call("invokevirtual", (v.cls, "baseValue", "(L" + CARD + ";)I"), v, [c], ["L" + CARD + ";"], "I")))
            except JThrow: pass
        return s.tidy(t, {"RED": "R", "GREEN": "G", "BLUE": "B", "PURPLE": "W"}[c.f["color"].name if c.f.get("color") and c.f["color"].name in CLASSES else s.home])
    def tidy(s, t, orb="E"):
        t = re.sub(r"\[#[0-9A-Fa-f]{6,8}\]|\[\]|(?<!\S)\*(?=\w)", "", t).replace("[E]", "[%s]" % orb)
        return re.sub(r"(?<![\w!])[A-Za-z][\w-]*:(?=[A-Za-z])", "", t).replace("\n", " NL ").strip()
    def add_cards(s):
        out = []; seen = set()
        for c in s.w.cards:
            f = c.f; n = f["name"] or f["cardID"]
            try:
                if f["cardID"] in seen: continue
                seen.add(f["cardID"]); col = f["color"].name if f.get("color") else s.home; E = lambda k, l: l.index(f[k].name) if f.get(k) and f[k].name in l else 0
                if col not in COLORS:
                    if "own colour" not in " ".join(s.report): s.report.append("the cards of its own colour (%s) go to the %s's pool" % (col, {"RED": "Ironclad", "GREEN": "Silent", "BLUE": "Defect", "PURPLE": "Watcher"}[s.home]))
                    col = s.home
                flag = lambda g: sum(b for k, b in FLAGS.items() if g.get(k)) | sum(TAGS.get(t.name, 0) for t in s.coll(g.get("tags")) if isinstance(t, Enum))
                r = dict(id=f["cardID"], name=n, desc=s.text(f["rawDescription"] or "", c, 0), up="", art=s.art(f.get("img")), type=E("type", TYPES), color=COLORS.index(col), rarity=E("rarity", RARITIES), target=E("target", TARGETS), cost=f["cost"],
                         dmg=f["baseDamage"], blk=f["baseBlock"], mag=f["baseMagicNumber"], flags=flag(f), cls=c.cls, ups=[], obj=c)
                before = {k: v for k, v in f.items()}; tags = s.coll(f.get("tags")); before["tags"] = JList(tags); u = Obj(c.cls); u.f = {**f, "tags": JList(tags), "ops": []}
                if "cardmods" in f: before["cardmods"] = JList(f["cardmods"]); u.f["cardmods"] = JList(f["cardmods"])
                m = s.w.find(c.cls, "upgrade", "()V")
                if m:
                    try: s.w.steps = 0; s.w.run(m, [u])
                    except JThrow as e: s.report.append("card %s: its upgrade could not be followed to the end (%s)" % (n, e))
                ops = [(UPS[k], v) for k, v in u.f["ops"]]
                for k, kind in (("baseDamage", "Damage"), ("baseBlock", "Block"), ("baseMagicNumber", "MagicNumber")):       # set directly
                    d = u.f[k] - before[k] - sum(v for q, v in u.f["ops"] if q == kind)
                    if d: ops.append((UPS[kind], d))
                if u.f["cost"] != before["cost"] and not any(q == "BaseCost" for q, _ in u.f["ops"]): ops.append((UPS["BaseCost"], u.f["cost"]))
                a, b = flag(before), flag(u.f); ops += [(UPS["SetFlag"] if b >> i & 1 else UPS["ClearFlag"], ev.i32(1 << i)) for i in range(12) if (a ^ b) >> i & 1]
                if u.f.get("target") != before.get("target"): ops.append((UPS["SetTarget"], TARGETS.index(u.f["target"].name)))
                t2 = s.text(u.f["rawDescription"] or "", u, 1)
                if t2 != r["desc"]: r["up"] = t2; ops.append((UPS["Description"], 0))
                r["ups"] = ops; r["after"] = u; r["base"] = before; out.append(r)
            except (JThrow, TypeError, AttributeError, KeyError, ValueError) as e: s.report.append("card %s: could not be worked out (%s)" % (n, e))
        return out
    def coll(s, t): return list(t.f.get("v", []) if isinstance(t, Obj) else t or [])
    def art(s, p): return (p if isinstance(p, str) else "") or ""
    def card_fields(s, c, r):
        """A card's own fields as it is made, and its tags that the port has no place for."""
        o = Obj(c); o.f = {k: v for k, v in r.items()}; i = s.klass_index(c); sl = s.slots(c); it = []
        for (n, d), j in sl.items():
            if r.get(n) not in (None, 0, 0.0): it += [s.S("#%d" % j), s.value(r[n], d, 1)]
        tags = [t for t in s.coll(r.get("tags")) if isinstance(t, Enum) and t.name not in TAGS]
        if tags: it += [s.S("tags"), s.value(tags)]
        if r.get("cardmods"): it += [s.S("cardmods"), s.value(list(r["cardmods"]))]
        return s.K("O", i, s.S(short(c)), *it)
    def power(s, c):
        """What a power is called and looks like: its constructor is tried with plain arguments."""
        r = {"id": "", "name": "", "img": "", "cls": c}
        for (n, d), m in s.c[c].methods.items():
            if n != "<init>": continue
            a = [Obj(p[1:-1]) if p[0] == "L" else 1.0 if p in "FD" else 1 for p in params(d)[0]]
            for x in a:
                if isinstance(x, Obj): x.f.update(name="", currentHealth=50, maxHealth=50)
            try: o = s.w.new(c, d, a)
            except (JThrow, TypeError, AttributeError): continue
            f = o.f; im = next((f[k].f["path"] for k in ("region128", "img", "region48") if isinstance(f.get(k), Obj) and f[k].f.get("path")), ""); r.update(id=f.get("ID") or "", name=f.get("name") or "", img=im); break
        return r
    # ---- put together
    def build(s):
        s.start(); more = set(); mclass = set(); parts = s.parts(more, mclass); cards = s.add_cards(); relics = []; methods = set(); made = set()
        bornwith = {r["cls"]: {m.cls for f in (r["base"], r["after"].f) for m in f.get("cardmods", ())} for r in cards}
        for r, t in s.w.relics:
            c = t.name if isinstance(t, Enum) else "SHARED"; c = c if c in CLASSES + ["SHARED"] else s.home; relics.append(dict(obj=r, cls=r.cls, color=(["SHARED"] + CLASSES).index(c), id=r.f["relicId"], name=r.f["name"]))
        def keep(kind, name, cls, more=()):
            i = next((str(x["id"]) for x in cards + relics if x["cls"] == cls), "")
            if re.search(r"[,|=\n]", i): s.report.append("left out: %s %s, whose id (%s) can't be written in a save" % (kind, name, i)); return False
            lack = s.missed(cls); ms, mk, l2 = s.reach(s.roots(cls), bornwith.get(cls, ())); lack = [*lack, *l2, *more]; lack = list(dict.fromkeys(lack))
            if lack and not s.partial: s.report.append("left out: %s %s, which needs %s" % (kind, name, "; ".join(lack))); return False
            if lack: s.report.append("%s %s is in, without %s" % (kind, name, "; ".join(lack)))
            for n in NOTED:
                if s.w.find(cls, n, "()Z"): s.report.append("%s %s: %s" % (kind, name, NOTED[n]))
            methods.update(ms); made.update(mk); return True
        while True:                                                       # a card that makes one left out is left out too
            n = len(s.w.cards); cards = [r for r in cards if r.get("ok") or keep("card", r["name"], r["cls"])]
            for r in cards: r["ok"] = True
            left = {r["id"] for r in cards}; s.w.cards = [c for c in s.w.cards if c.f["cardID"] in left]
            if len(s.w.cards) == n: break
            for r in cards: r.pop("ok")
            methods.clear(); made.clear()
        relics = [r for r in relics if keep("relic", r["name"], r["cls"], s.equip(r["obj"]) or ())]
        kept = s.keeps(more, mclass); methods |= more; made |= mclass; s.methods = methods
        for c in sorted({m.cls for m in methods} | made | {r["cls"] for r in cards + relics}): s.klass_index(c)   # (sorted: the same file each time)
        rows = []
        for r in cards: r["k"] = s.card_fields(r["cls"], r["base"]); r["k2"] = s.card_fields(r["cls"], r["after"].f)
        for r in relics: r["k"] = s.card_fields(r["cls"], {**r["obj"].f, "tags": None})
        body = {m: s.code(m) for m in sorted(methods, key=lambda m: (m.cls, m.name, m.desc))}
        pows = [s.power(c) for c in s.order if s.w.isa(c, POWER) and not s.c[c].flags & 0x400]
        kept = [s.obj(o) for o in s.keptl]; parts[2] = [p for p in map(s.potion_row, parts[2])]
        done = 0; consts = []                                             # (working one out may bring in another class or static)
        while done < len(s.statics):
            for (o, n), i in list(s.statics.items())[done:]: consts.append(s.value(s.w.static.get((o, n)), s.c[o].fields[n][1])); done += 1
        # classes that came in through a value only have no code
        I = lambda *v: struct.pack("<%di" % len(v), *v); out = []
        for r in cards: out.append(I(*[s.S(r[k]) for k in ("id", "name", "desc", "up")], s.S(s.file("cards", r["id"])), r["type"], r["color"], r["rarity"], r["target"], r["cost"], r["dmg"], r["blk"], r["mag"], r["flags"], 1, s.klass_index(r["cls"]), r["k"], r["k2"], len(r["ups"]), *[x for u in r["ups"] for x in u]))
        rel = []
        for r in relics:
            f = r["obj"].f; tier = f.get("tier"); land = f.get("landing"); r["img"], r["outline"] = f.get("img"), f.get("outline")
            rel.append(I(*[s.S(x) for x in (r["id"], r["name"], f.get("flavorText"), f.get("description"), s.file("relics", r["id"]))], TIERS.index(tier.name) if tier and tier.name in TIERS else 1, r["color"], s.S(land.name if land else "FLAT"), s.klass_index(r["cls"]), r["k"], f.get("counter", -1), *r["obj"].gain))
        pw = [I(s.S(p["id"]), s.S(p["name"]), s.S(s.file("powers", p["id"] or short(p["cls"])) if p["img"] else ""), s.klass_index(p["cls"])) for p in pows]
        cl = []
        for c in s.order:
            ms = [m for m in body if m.cls == c]; b = s.base(c); g = b or s.game_base(c)
            if b in (None, CARD, RELIC, POWER, ACTION) and s.c[c].sup == "java/lang/Enum": g = "java/lang/Enum"
            extra = []                                                    # an interface's default methods, where the port looks for them
            for m in body:
                if s.c[m.cls].flags & 0x200 and m.cls != c and any(m.cls in s.c[q].interfaces for q in s.w.chain(c) if q in s.c) and s.w.find(c, m.name, m.desc) is m: extra.append(m)
            t = I(s.S(short(c)), s.cls.get(s.c[c].sup, -1), s.S(short(g)), s.S("".join(letter(d) for _, d in s.slots(c))), len(ms) + len(extra))
            for m in ms + extra:
                t += I(s.S(m.name), s.S(m.desc), int(m.static), m.locals, len(body[m])) + b"".join(struct.pack("<BBH", *x) for x in body[m])
                t += I(len(m.catches)) + b"".join(I(f, e, a, s.S(x or "")) for f, e, a, x in m.catches)
            cl.append(t)
        ks = []
        for k in s.ks:
            t, v = k[0], k[1:]; h = t.encode()
            if t in "IF": h += struct.pack("<" + t.lower(), *v)
            elif t in "JD": h += struct.pack("<" + {"J": "q", "D": "d"}[t], *v)
            elif t == "A": h += I(len(v), *v)
            elif t == "O": h += I(v[0], v[1], (len(v) - 2) // 2, *v[2:])
            elif t == "W": h += I(v[0], (len(v) - 1) // 2, *v[1:])
            else: h += I(*v)
            ks.append(h)
        L = lambda v: I(len(v)) + b"".join(v)
        use = lambda l: L([I(s.kid[id(o)], s.S(k)) for o, k in l])
        tail = I(len(kept), *kept) + use(s.subs) + use(parts[0]) + use(s.saves) + L([I(s.S("|".join(w)), s.S(t), s.S(d)) for w, t, d in parts[1]]) + L(parts[2])
        for t in s.strs:
            if len(t.encode("utf8")) > 65000: raise SystemExit("a text longer than the port can hold")
        st = b"".join(struct.pack("<H", len(t.encode("utf8"))) + t.encode("utf8") + b"\0" for t in s.strs)
        s.bin = b"STSM" + struct.pack("<I", FORMAT) + I(len(s.strs)) + st + L(ks) + L(cl) + I(len(consts), *consts) + L(out) + L(rel) + L(pw) + tail
        s.words, s.potions = parts[1], parts[3]; s.heard = ["listens: " + m.name for m in sorted(body, key=lambda m: m.name) if m.name in HOOKS["Subscriber"]] + ["in the save: " + k for _, k in s.saves]
        s.cards, s.relics, s.powers = cards, relics, [p for p in pows if p["img"]]
    # ---- BaseMod's: what lives as long as the mod does
    def keep_obj(s, o):
        if id(o) not in s.kid: s.kid[id(o)] = len(s.keptl); s.keptl.append(o); s.klass_index(o.cls)
    def parts(s, methods, made):
        """Its numbers on cards, its keywords and its potions: [numbers, keywords, potions to write, their names]."""
        nums = []; pots = []; names = []
        for v in s.w.vars:
            try: key = s.w.says(v, "key", "()Ljava/lang/String;")
            except JThrow: continue
            ms, mk, lack = s.reach(s.roots(v.cls))
            if lack or not key or " " in key: s.report.append("the number !%s! on cards stays what it is on a new card: working it out needs %s" % (key, "; ".join(lack) or "a name without spaces")); continue
            s.live.append(key); s.keep_obj(v); nums.append((v, key)); methods |= ms; made |= mk
        words = []
        for w, t, d in s.w.words:
            w = [x.split(":")[-1].lower() for x in w]
            if w: words.append((w, t or w[0].capitalize(), s.tidy(d or "")))
        for c, cols, i, only in s.w.potions:
            name = short(c)
            try:
                o = s.w.new(c); f = o.f; i = f["ID"] or i; name = f["name"] or i
                if not f["potency"]: f["potency"] = s.w.says(o, "getPotency", "(I)I", 0)
            except (JThrow, TypeError, AttributeError, KeyError, IndexError) as e: s.report.append("left out: potion %s, which could not be worked out (%s)" % (name, e)); continue
            m = {n: s.w.named(c, n) for n in HOOKS["AbstractPotion"]}; g = s.game_base(c)
            if g != POTION and g not in BASEMOD: s.report.append("left out: potion %s, which builds on the game's own %s" % (name, short(g))); continue
            if re.search(r"[,|=\n]", i): s.report.append("left out: potion %s, whose id (%s) can't be written in a save" % (name, i)); continue
            if s.w.named(c, "onPlayerDeath"): s.report.append("left out: potion %s, which acts at death (the port has only the game's own do that)" % name); continue
            m["getPotency"] = s.w.find(c, "getPotency", "(I)I"); data = m.pop("initializeData", None); ms, mk, lack = s.reach([x for x in m.values() if x])
            if lack and not s.partial: s.report.append("left out: potion %s, which needs %s" % (name, "; ".join(lack))); continue
            if data:
                m2, k2, l2 = s.reach([data])
                if l2: s.report.append("potion %s: its words stay those of a plain one (%s)" % (name, "; ".join(l2)))
                else: ms |= m2; mk |= k2
            methods |= ms; made |= mk | {c}; s.klass_index(c); rar = f["rarity"].name if f.get("rarity") else "COMMON"
            if rar not in ("COMMON", "UNCOMMON", "RARE"): s.report.append("left out: potion %s, of no rarity the game rolls" % name); continue
            size = (f["size"].name if f.get("size") else "M").lower(); cs = [x.f.get("rgba") if isinstance(x, Obj) else None for x in cols]
            if not cs[0]: cs = [x.f.get("rgba") if isinstance(x, Obj) else None for x in (f["colours"] + [None] * 3)[:3]]
            if not cs[0] and f.get("colour"): cs = [(c0 if not isinstance(c0, str) else s.w.colour(c0[1:], G + "core/Settings") if c0[0] == "*" else s.w.colour(c0)) if not isinstance(c0, tuple) else [q / 255 for q in c0] + [1.0] for c0 in (*POTION_COLOR.get(f["colour"].name, ("SKY",)), None, None)][:3]
            pots.append(dict(obj=o, cls=c, id=i, name=name, desc=s.tidy(f["description"] or ""), rarity=["COMMON", "UNCOMMON", "RARE"].index(rar), size=size, cols=cs, colour=f["colour"].name if f.get("colour") else None, only=PLAYER.index(only) if only in PLAYER else -1))
        return [nums, words, pots, list(pots)]
    def potion_row(s, p):
        import pack_proto as pp
        f = p["obj"].f; like = next((i for i, v in pp.POTION_ART.items() if v[0] == p["size"] and v[1] != pp.RAINBOW), "Block Potion"); c = p["cls"]; sl = s.slots(c)
        k = s.K("O", s.klass_index(c), s.S(short(c)), *[q for (n, d), i in sl.items() if f.get(n) not in (None, 0, 0.0) for q in (s.S("#%d" % i), s.value(f[n], d, 1))], s.S("name"), s.value(f["name"]), s.S("description"), s.value(f["description"]))
        return struct.pack("<12i", *[s.S(x) for x in (p["id"], p["name"], p["desc"], "" if s.share else s.file("potions", p["id"]), like)], p["rarity"], int(bool(f["targetRequired"])), int(bool(f["isThrown"])), int(f["potency"]), s.klass_index(c), k, p["only"])
    def keeps(s, methods, made):
        """What listens to the game's events and what is kept in a save: each of its methods that the port can run."""
        s.subs = []; s.saves = []
        for o, only in s.w.subs:
            if not isinstance(o, Obj) or o.cls not in s.c: continue
            n = short(o.cls); got = False
            if s.base(o.cls): s.report.append("not converted: what %s listens to (it starts listening before there is one in a game)" % n); continue
            for h in sorted({x for k in s.w.chain(o.cls) if k in s.c for x, d in s.c[k].methods if x.startswith("receive")} - START):
                if h not in HOOKS["Subscriber"]: s.report.append("not converted: %s of %s (the port has no such event)" % (h, n)); continue
                m = s.w.named(o.cls, h)
                if not m: continue
                ms, mk, lack = s.reach([m])
                if lack and not s.partial: s.report.append("not converted: %s of %s, which needs %s" % (h, n, "; ".join(lack))); continue
                methods |= ms; made |= mk; got = True
            if got: s.keep_obj(o); s.subs.append((o, only))
        for key, o in s.w.saves:
            m = [s.w.named(o.cls, n) for n in HOOKS["CustomSavable"]] if isinstance(o, Obj) and o.cls in s.c else [None]
            ms, mk, lack = s.reach([x for x in m if x])
            if None in m or lack or re.search(r"[=\n]", key): s.report.append("not converted: what it keeps in a save as %s%s" % (key, ", which needs " + "; ".join(lack) if lack else "")); continue
            methods |= ms; made |= mk; s.keep_obj(o); s.saves.append((o, key))
    def equip(s, r):
        """What a relic's onEquip does, tried on a stand-in for the player: more energy or cards a turn is all the port can take over."""
        m = s.w.find(r.cls, "onEquip", "()V"); r.gain = (0, 0)
        if not m: return None
        bad = s.reach([m])[2]; bad = [b for b in bad if b not in ("EnergyManager.energyMaster",)]
        for op, a in m.code:
            if op.startswith("invoke") or (op == "putfield" and a[1] not in ("energyMaster", "masterHandSize", "counter")): bad.append("onEquip's %s" % a[1])
        if bad: return bad
        e = Obj(G + "core/EnergyManager"); e.f["energyMaster"] = 3; p = s.w.player = Obj(G + "characters/AbstractPlayer"); p.f.update(energy=e, masterHandSize=5)
        try: s.w.steps = 0; s.w.run(m, [r])
        except JThrow as x: return [str(x)]
        r.gain = (e.f["energyMaster"] - 3, p.f["masterHandSize"] - 5); return None
    def file(s, kind, i): return kind + "/" + "".join(ch if ch.isalnum() and ch.isascii() else "_" for ch in i) + ".t3x"
    # ---- its art, in the port's textures
    def bottle(s, p, game):
        """AbstractPotion.render: the bottle's liquid, hybrid and spots in the potion's colours, the glass over them."""
        from PIL import Image
        import io, pack_proto as pp
        size = p["size"]; im = Image.new("RGBA", (64, 64)); cols = [tuple(int(max(0, min(1, q)) * 255) for q in c) if c else None for c in p["cols"]]
        if not any(cols): cols = [pp._G["SKY"], None, None]
        for part, col in zip(("liquid", "hybrid", "spots", "body"), cols + [(255,) * 4]):
            n = "images/potion/potion_%s_%s.png" % (size, "glass" if part == "body" else part) if size in "tsmh" else "images/potion/%s/%s.png" % (size, part)
            if col is None or n not in game.names: continue
            l = Image.open(io.BytesIO(game.z.read(n))).convert("RGBA").split(); im.alpha_composite(Image.merge("RGBA", [q.point(lambda v, k=k: v * k // 255) for q, k in zip(l, col)]))
        return im
    def pictures(s, out, tmp, game):
        from PIL import Image
        import pack_proto as pp, io, subprocess
        ui = os.path.join(tmp, "assets")
        for n in game.names:
            if n.startswith("cardui/") and not n.endswith("/") and not os.path.exists(os.path.join(ui, n)): game.z.extract(n, ui)
        def img(p):
            try: return Image.open(io.BytesIO(s.z.read(p.lstrip("/")))).convert("RGBA") if p else None
            except (KeyError, OSError): return None
        t3x, run = s.textures(out, tmp)
        fit = lambda im, n: pp.bleed(pp.shrink_clean(im, (n, n)))
        for r in s.cards:
            por = img(r["art"])
            if por is None: s.report.append("card %s: its picture (%s) is not in the mod" % (r["name"], r["art"] or "none")); por = Image.new("RGBA", (250, 190), (60, 60, 70, 255))
            if por.size != (250, 190): por = por.resize((250, 190), Image.LANCZOS)
            if s.share:                                                  # only the mod's picture, in its place: the console adds the game's frame round it
                import frames
                cv = Image.new("RGBA", (512, 512)); cv.paste(por, (256 - 125, 256 - 72 - 95)); ty, co, ra = TYPES[r["type"]].lower(), COLORS[r["color"]].lower(), RARITIES[r["rarity"]].lower()
                t3x(s.file("cards", r["id"]), frames.layer(cv)); s.shared.append("%s %s %s %s" % (s.file("cards", r["id"]), ty if ty in frames.TYPES else "skill", co, ra if ra in frames.TIERS else "common")); continue
            full = pp.compose_card(ui, {"type": TYPES[r["type"]], "color": COLORS[r["color"]], "rarity": RARITIES[r["rarity"]], "art": ""}, portrait=por)
            t3x(s.file("cards", r["id"]), [pp.bleed(pp.card_size(full, 84, 109)), pp.bleed(pp.card_size(full, 175, 227))])
        for r in s.relics:
            im = img(r["img"] if isinstance(r["img"], str) else "") or Image.new("RGBA", (128, 128)); ol = img(r["outline"] if isinstance(r["outline"], str) else "") or Image.new("RGBA", (128, 128))
            if im.getbbox() is None: s.report.append("relic %s: its picture is not in the mod" % r["name"])
            small = lambda i: pp.bleed(pp.pad_clear(pp.shrink_clean(i, (44, 44))))
            t3x(s.file("relics", r["id"]), [fit(im, 200), fit(im, 54)]); t3x(s.file("relics", r["id"])[:-4] + "_s.t3x", [fit(im, 72), small(im), small(ol)])
        for p in s.powers:
            im = img(p["img"])
            if im is None: s.report.append("power %s: its picture is not in the mod" % p["name"]); continue
            big = max(im.size); sq = Image.new("RGBA", (big, big)); sq.alpha_composite(im, ((big - im.width) // 2, (big - im.height) // 2)); t3x(s.file("powers", p["id"] or short(p["cls"])), [fit(sq, 12), fit(sq, 80)])
        for p in s.potions if not s.share else ():
            im = s.bottle(p, game); t3x(s.file("potions", p["id"]), [im.resize((22, 22), Image.LANCZOS), im.resize((40, 40), Image.LANCZOS), im])
        run()
    def textures(s, out, tmp):
        """(t3x(file, pictures), and what makes them all)"""
        import pack_proto as pp, subprocess
        jobs = []
        def t3x(rel, ims):
            b = os.path.join(tmp, rel[:-4].replace("/", "_")); fs = []
            for i, im in enumerate(ims): im.save("%s_%d.png" % (b, i)); fs.append("%s_%d.png" % (os.path.basename(b), i))
            with open(b + ".t3s", "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join(fs) + "\n")
            o = os.path.abspath(os.path.join(out, rel)); os.makedirs(os.path.dirname(o), exist_ok=True); jobs.append([pp.TEX3DS, "-i", os.path.abspath(b + ".t3s"), "-o", o])
        def make():
            run = []
            for j in jobs:
                run.append((j, subprocess.Popen(j, cwd=tmp, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)))
                if len(run) >= 8 or j is jobs[-1]:
                    for q, p in run:
                        t = p.communicate()[0]
                        if p.returncode: raise SystemExit("tex3ds: " + t.decode("utf8", "replace"))
                    run = []
        return t3x, make

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0]); ap.add_argument("jar"); ap.add_argument("-o", "--out", default=os.path.join(ROOT, "build", "mods")); ap.add_argument("--game", default=GAME_JAR)
    ap.add_argument("--class", dest="home", default="red", choices=[c.lower() for c in CLASSES], help="whose card pool takes the cards of a class the mod adds"); ap.add_argument("--partial", action="store_true", help="keep cards and relics whose code needs something the port lacks, without that part")
    ap.add_argument("--no-art", action="store_true"); ap.add_argument("--share", action="store_true", help="writes <id>.stsmod for the workshop instead: nothing of the game's own is in it"); a = ap.parse_args()
    if not os.path.exists(a.game): raise SystemExit("The game's desktop-1.0.jar is not at %s: give its place with --game" % a.game)
    try: g = Game(a.game); s = Converter(a.jar, g, a.home.upper(), a.partial, a.share)
    except zipfile.BadZipFile: raise SystemExit("%s is not a .jar file" % a.jar)
    special = builtin.MODS.get(s.info["id"].lower())
    if special: lines, pics, rep = special(s.z); s.w.cards.clear(); s.start = lambda: None
    s.build(); out = os.path.join(a.out, s.info["id"]); tmp = os.path.join(ROOT, "build", "modtmp", s.info["id"])
    if a.share: tmp += "-share"; out = os.path.join(tmp, "out"); shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out, exist_ok=True); os.makedirs(tmp, exist_ok=True)
    if not a.no_art and special and pics: t3x, make = s.textures(out, tmp); pics(t3x); make()
    elif not a.no_art and (s.cards or s.relics or s.potions): s.pictures(out, tmp, g)
    with open(os.path.join(out, "mod.bin"), "wb") as f: f.write(s.bin)
    line = lambda t: " ".join(str(t).split())[:300]
    with open(os.path.join(out, "mod.txt"), "w", encoding="utf8", newline="\n") as f: f.write("".join("%s=%s\n" % (k, line(v)) for k, v in s.info.items()) + "cards=%d\nrelics=%d\n" % (len(s.cards), len(s.relics)) + ("".join(l + "\n" for l in lines) if special else ""))
    if special: rep = ["%s %s" % (s.info["name"], s.info["version"]), "", *rep]
    else: rep = ["%s %s" % (s.info["name"], s.info["version"]), "", "Converted: %d cards, %d relics, %d potions, %d keywords." % (len(s.cards), len(s.relics), len(s.potions), len(s.words)), *("  " + r["name"] for r in s.cards + s.relics + s.potions), *("  " + n for n in s.heard), ""] + (["Not the same as on the PC:"] + ["  " + r for r in dict.fromkeys(s.report)] if s.report else ["Everything in it was converted."])
    with open(os.path.join(out, "report.txt"), "w", encoding="utf8", newline="\n") as f: f.write("\n".join(rep) + "\n")
    if a.share:
        fs = [("frames.txt", "".join(l + "\n" for l in s.shared).encode())] + [(os.path.relpath(os.path.join(d, n), out).replace("\\", "/"), open(os.path.join(d, n), "rb").read()) for d, _, ns in sorted(os.walk(out)) for n in sorted(ns)]
        p = os.path.join(a.out, s.info["id"] + ".stsmod"); open(p, "wb").write(b"STSW" + struct.pack("<II", 1, len(fs)) + b"".join(struct.pack("<H", len(n)) + n.encode() + struct.pack("<I", len(d)) for n, d in fs) + b"".join(d for _, d in fs))
        print("\n".join(rep)); print("\n%s is ready for the workshop. Share only mods whose author allows it." % p); return
    print("\n".join(rep)); print("\nPut the folder %s in 3ds/sts3ds/mods/ on the SD card." % out)

if __name__ == "__main__": main()
