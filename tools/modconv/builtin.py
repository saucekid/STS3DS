"""Mods that only patch the PC game's own classes, which no converter can carry over, and whose features the port has built in instead
(src/ui/minty.inl). Converting one writes a folder that switches them on: its options, with their texts, and its pictures, from the
user's own copy of the mod."""
import io, json

# Minty Spire: (the option's key in its settings, on by default, its line in the mod's OptionsMenu text)
MINTY = [("ShowHalfHealth", 1, 0), ("ShowBossName", 1, 1), ("Ironchad", 1, 2), ("SummedDamage", 1, 3), ("TotalIncomingDamage", 1, 4), ("RemoveBaseKeywords", 0, 5),
         ("ShowMiniMap", 0, 6), ("ShowEchoFormReminder", 1, 8), ("WarnItemAffordability", 1, 9), ("MakeHandTransparent", 1, 10), ("ShowUpdatePreview", 1, 11),
         ("PurgeCostDisplay", 1, 15), ("BiggerPowerFonts", 0, 17), ("CreditsSkip", 1, 18)]
MINTY_ALWAYS = ["a see-through body while Intangible", "a thief's stolen gold", "the power icon of The Bomb flashing before it goes off",
    "a purple glow and the relic on attacks Pen Nib or Necronomicon will act on", "the next turn's cards by the draw pile with Frozen Eye", "Regal Pillow and Dream Catcher on Rest",
    "the cursed chest with Cursed Key", "Maw Bank by the shop's Buy", "Pantograph, Hovering Kite and Tiny Chest pulsing as reminders", "Tiny Chest on the map's next ? rooms",
    "Stone Calendar behind the turn's words", "the boots on a room only Winged Boots reach", "burning eyes on Byrds with Philosopher's Stone", "the highest Ascension level in red"]
MINTY_HAD = ["the turn number in a fight (always in the top bar)", "powers over several lines", "the arrow at the end of the Ascension levels dimmed", "no splash screen at the start"]
MINTY_NOT = ["the joke dance of the Cultist and the Awakened One", "the Hide button while choosing cards (the top screen keeps showing the fight)",
    "the colours of the upgrade preview can't be picked (they are the mod's own)", "the map overview's icon scale", "the run statistics the mod sends to its author over the internet: left out on purpose"]
LANGS = ["rus"]                                        # its translations in a language the port has

def minty(z):
    def texts(lang):
        try: return json.loads(z.read("mintySpireResources/localization/%s/UI-Strings.json" % lang).decode("utf-8-sig"), strict=False)
        except (KeyError, ValueError): return {}
    def get(j, k, i=0):
        t = (j.get("mintySpire:" + k) or {}).get("TEXT") or []; return " ".join(t[i].replace("|", "/").split()) if i < len(t) else ""
    eng = texts("eng"); lines = []
    for k, on, i in MINTY: lines.append("option=%s|%d|%s" % (k, on, get(eng, "OptionsMenu", i) or k))
    lines.append("text=PurgeCostDeckView|" + (get(eng, "PurgeCostDeckView") or "Card removal:"))
    for l in LANGS:
        j = texts(l)
        lines += ["text=%s.%s|%s" % (k, l, t) for k, on, i in MINTY for t in [get(j, "OptionsMenu", i)] if t]
        if get(j, "PurgeCostDeckView"): lines.append("text=PurgeCostDeckView.%s|%s" % (l, get(j, "PurgeCostDeckView")))
    def pictures(t3x):
        from PIL import Image
        im = Image.open(io.BytesIO(z.read("images/powers/echoFormReminder/double_card.png"))).convert("RGBA")
        t3x("double_card.t3x", [im.resize((128, round(128 * im.height / im.width)), Image.LANCZOS)])
    rep = ["This mod only changes the PC game's own code, so its features are built into the port. They are on while this mod is on in the Mods screen.", "",
           "Its options (Mods screen: the gear, or X):", *("  %s%s" % (get(eng, "OptionsMenu", i) or k, "" if on else " (off at first, as on the PC)") for k, on, i in MINTY), "",
           "Always on with it:", *("  " + t for t in MINTY_ALWAYS), "", "In the port with or without it:", *("  " + t for t in MINTY_HAD), "", "Not there:", *("  " + t for t in MINTY_NOT)]
    return lines, pictures, rep

# Super Fast Mode: its two switches; its slider (5 to 1000%, 200 at first) is a third one here
def fast(z):
    lines = ["option=isDeltaMultiplied|1|Speed Up Game: fights twice as fast", "option=deltaMultiplier3|0|Three times as fast instead", "option=isInstantLerp|1|Make some Actions instant (choppy)"]
    rep = ["This mod only changes how the PC game counts time, so the port has it built in. It is on while this mod is on in the Mods screen.", "", "Its options (Mods screen: the gear, or X):",
           "  Speed Up Game: fights run at 200%", "  Three times as fast instead (off at first)", "  Make some Actions instant (on, as on the PC)", "", "Different here:",
           "  the speed is 200% or 300%, not any number from 5 to 1000%", "  only fights go faster; the mod leaves most menus, rooms and the map at their own speed too", "  inside a fight everything goes faster, also the few things the mod leaves alone (speech bubbles, the glow of buttons)"]
    return lines, None, rep

# Ragdoll Physics (src/spine/ragdoll.h): its options with its own words
RAG = [("enableZeroGravity", 0), ("enableImageRagdolls", 1), ("enableQuickDespawn", 1), ("enableAllShatter", 0), ("enablePlayerRagdolls", 1)]
def ragdoll(z):
    try: eng = json.loads(z.read("ragdollphysics/localization/eng/UIStrings.json").decode("utf-8-sig"), strict=False)["RagdollPhysics:ConfigMenu"]["TEXT"]
    except (KeyError, ValueError): eng = []
    lines = ["option=%s|%d|%s" % (k, on, eng[i].replace("|", "/") if i < len(eng) else k) for i, (k, on) in enumerate(RAG)]
    rep = ["This mod only changes the PC game's own code, so its ragdolls are built into the port. They are on while this mod is on in the Mods screen.", "", "Its options (Mods screen: the gear, or X):",
           *("  %s%s" % (eng[i] if i < len(eng) else k, "" if on else " (off at first, as on the PC)") for i, (k, on) in enumerate(RAG)), "", "Different here:",
           "  parts that come off start just where they were on the body; on the PC they turn a little as they come loose", "", "Not there:", "  the debug squares", "  characters and monsters from other mods"]
    return lines, None, rep

MODS = {"mintyspire": minty, "superfastmode": fast, "ragdollphysics": ragdoll}
LIBRARIES = {"basemod": "BaseMod is the library other PC mods are built on. It adds nothing to play by itself, so there is nothing to convert, and the 3DS does not need it: what mods use of it is built into the port. Give this tool the mod itself.",
             "stslib": "StSLib is a library other PC mods are built on. It adds nothing to play by itself, so there is nothing to convert."}
