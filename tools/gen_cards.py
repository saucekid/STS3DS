"""Stage 1 of the card codegen: reads the user's decompiled Java and writes build/gen/cards.json.
   python -I tools/gen_cards.py <sts-decomp> <outdir>
Extracts, per card class: id, cost, type, color, rarity, target, base numbers, flags, tags, the upgrade() operations it
recognises, and the raw use()/upgrade() bodies (for the next stage). Prints a coverage report: how many cards are
fully described by recognised operations, and which action classes use() bodies call (the vocabulary src/core needs).
Output is derived from the game: git-ignored, never published."""
import collections, json, os, re, sys

DIRS = ["red", "green", "blue", "purple", "colorless", "curses", "status", "tempCards", "optionCards"]

def match_brace(s, i):
    """index just past the brace block starting at s[i] == '{' (strings and comments skipped)"""
    depth, n = 0, len(s)
    while i < n:
        c = s[i]
        if c == '"':
            i += 1
            while s[i] != '"':
                i += 2 if s[i] == "\\" else 1
        elif s.startswith("//", i):
            i = s.index("\n", i)
        elif c == "{": depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0: return i + 1
        i += 1
    raise ValueError("unbalanced")

def method_body(src, sig):
    m = re.search(sig, src)
    if not m: return None
    i = src.index("{", m.end() - 1) if src[m.end() - 1] != "{" else m.end() - 1
    return src[i:match_brace(src, i)]

def split_args(s):
    out, depth, cur, instr = [], 0, "", False
    for ch in s:
        if ch == '"': instr = not instr
        if not instr:
            if ch in "([{": depth += 1
            elif ch in ")]}": depth -= 1
            elif ch == "," and depth == 0:
                out.append(cur.strip()); cur = ""; continue
        cur += ch
    if cur.strip(): out.append(cur.strip())
    return out

def enum(a): return a.split(".")[-1]

def parse_card(path, folder):
    src = open(path, encoding="utf8").read()
    cls = os.path.basename(path)[:-5]
    rec = {"class": cls, "folder": folder, "problems": []}
    m = re.search(r'public static final String ID = "([^"]+)"', src)
    rec["id"] = m.group(1) if m else None
    cm = re.search(r"\bpublic " + cls + r"\s*\(([^)]*)\)\s*\{", src)
    if not cm:
        rec["problems"].append("no simple constructor"); return rec, src
    ctor_start = cm.end() - 1
    ctor = src[ctor_start:match_brace(src, ctor_start)]
    sm = re.search(r"\bsuper\s*\(", ctor)
    if not sm and re.search(r"\bthis\s*\(", ctor):     # SearingBlow(): this(0) -> the constructor that calls super()
        for cm2 in re.finditer(r"\bpublic " + cls + r"\s*\(([^)]*)\)\s*\{", src):
            c2 = src[cm2.end() - 1:match_brace(src, cm2.end() - 1)]
            if re.search(r"\bsuper\s*\(", c2):
                rec["problems"].append("delegating constructor (hand-written)")
                ctor, sm = c2, re.search(r"\bsuper\s*\(", c2)
                break
    if not sm:
        rec["problems"].append("no super()"); return rec, src
    j, depth = sm.end(), 1
    while depth:
        depth += {"(": 1, ")": -1}.get(ctor[j], 0); j += 1
    args = split_args(ctor[sm.end():j - 1])
    if len(args) < 9:
        rec["problems"].append("super() has %d args" % len(args)); return rec, src
    rec.update(cost=args[3], type=enum(args[5]), color=enum(args[6]), rarity=enum(args[7]), target=enum(args[8]),
               art=args[2].strip('"'))
    body = ctor[j:]
    for f in ("baseDamage", "baseBlock", "baseMagicNumber", "baseHeal", "baseDraw", "baseDiscard", "misc"):
        mm = re.search(r"this\.%s\s*=\s*(-?\d+)\s*;" % f, body)
        if mm: rec[f] = int(mm.group(1))
    for f in ("exhaust", "isEthereal", "selfRetain", "isInnate", "returnToHand", "shuffleBackIntoDrawPile", "isMultiDamage", "purgeOnUse"):
        mm = re.search(r"this\.%s\s*=\s*(true|false)\s*;" % f, body)
        if mm: rec[f] = mm.group(1) == "true"
    mm = re.search(r"this\.magicNumber\s*=\s*(-?\d+)\s*;", body)
    if mm: rec["magicNumberInit"] = int(mm.group(1))        # set without a base value: upgrades add to it directly
    if re.search(r"this\.showEvokeValue\s*=\s*true", body): rec["showEvokeValue"] = True
    mm = re.search(r"this\.showEvokeOrbCount\s*=\s*(\d+)", body)
    if mm: rec["showEvokeOrbCount"] = int(mm.group(1))
    tags = re.findall(r"this\.tags\.add\(AbstractCard\.CardTags\.(\w+)\)", body)
    if tags: rec["tags"] = tags
    pv = re.search(r"this\.cardsToPreview\s*=\s*new\s+(\w+)\(", body)
    if pv: rec["preview"] = pv.group(1)
    # Anything else the constructor does (loops, conditionals, other assignments) is flagged for the hand-written pass.
    rest = re.sub(r"this\.(baseDamage|baseBlock|baseMagicNumber|baseHeal|baseDraw|baseDiscard|misc|exhaust|isEthereal|selfRetain|"
                  r"isInnate|returnToHand|shuffleBackIntoDrawPile|isMultiDamage|purgeOnUse)\s*=\s*[^;]+;", "", body)
    rest = re.sub(r"this\.tags\.add\([^;]*;", "", rest)
    rest = re.sub(r"this\.cardsToPreview\s*=[^;]*;", "", rest)
    rest = re.sub(r"this\.magicNumber\s*=\s*(this\.baseMagicNumber|-?\d+)\s*;", "", rest)
    rest = re.sub(r"this\.show(EvokeValue|EvokeOrbCount)\s*=\s*[^;]+;", "", rest)
    rest = re.sub(r"this\.block\s*=\s*this\.baseBlock\s*;", "", rest)
    rest = re.sub(r"[\s{};]", "", rest)
    if rest: rec["problems"].append("ctor has more: " + rest[:80])

    ub = method_body(src, r"public void upgrade\(\)\s*\{")
    ops = []
    if ub:
        inner = ub.strip()[1:-1]
        inner = re.sub(r"\bif\s*\(\s*!this\.upgraded\s*\)\s*\{", "{", inner, count=1)
        stmts = [s.strip() for s in re.split(r";", inner)]
        for s in stmts:
            s = s.strip("{} \n\t")
            if not s: continue
            mm = re.fullmatch(r"this\.upgrade(Damage|Block|MagicNumber|BaseCost)\((-?\d+)\)", s)
            if mm: ops.append([mm.group(1), int(mm.group(2))]); continue
            if s == "this.upgradeName()": continue
            if re.fullmatch(r"this\.rawDescription\s*=\s*cardStrings\.UPGRADE_DESCRIPTION", s): ops.append(["UpgradeDescription"]); continue
            if s == "this.initializeDescription()": continue
            mm = re.fullmatch(r"this\.(exhaust|isEthereal|selfRetain|isInnate|returnToHand|shuffleBackIntoDrawPile|isMultiDamage)\s*=\s*(true|false)", s)
            if mm: ops.append(["Flag", mm.group(1), mm.group(2) == "true"]); continue
            mm = re.fullmatch(r"this\.target\s*=\s*AbstractCard\.CardTarget\.(\w+)", s)
            if mm: ops.append(["Target", mm.group(1)]); continue
            ops.append(["UNKNOWN", s[:100]])
    rec["upgrade_ops"] = ops
    rec["has_unknown_upgrade"] = any(o[0] == "UNKNOWN" for o in ops)
    rec["can_upgrade_many"] = "timesUpgraded" in src or "canUpgrade" in src
    ub2 = method_body(src, r"public void use\(AbstractPlayer \w+, AbstractMonster \w+\)\s*\{")
    rec["use_actions"] = sorted(set(re.findall(r"new (\w+(?:Action|Effect))\(", ub2 or "")))
    rec["use_len"] = len((ub2 or "").splitlines())
    return rec, src

FLAGS = {"exhaust": "CF_EXHAUST", "isEthereal": "CF_ETHEREAL", "selfRetain": "CF_RETAIN", "isInnate": "CF_INNATE",
         "returnToHand": "CF_RETURN_TO_HAND", "shuffleBackIntoDrawPile": "CF_SHUFFLE_BACK", "isMultiDamage": "CF_MULTI_DAMAGE",
         "purgeOnUse": "CF_PURGE_ON_USE"}
TAGS = {"STRIKE": "CF_TAG_STRIKE", "STARTER_STRIKE": "CF_TAG_STARTER_STRIKE", "STARTER_DEFEND": "CF_TAG_STARTER_DEFEND",
        "HEALING": "CF_TAG_HEALING"}
CAMEL = lambda e: "".join(w.capitalize() for w in e.lower().split("_"))

def java_hash(s):
    h = 0
    for ch in s: h = (31 * h + ord(ch)) & 0xFFFFFFFF
    return h

def library_order(decomp, cards):
    """CardLibrary.cards is a HashMap<String, AbstractCard> filled by add() in initialize()'s order; the reward pools
    (CardLibrary.addRedCards(tmpPool) and friends) iterate it. Returns the card ids in that iteration order: Java 8
    HashMap buckets ((h ^ h >>> 16) & (capacity - 1)), insertion order within a bucket, capacity doubling from 16 at
    a 0.75 load. Tree bins (8+ keys in one bucket) would order differently: refused."""
    src = open(os.path.join(decomp, "com", "megacrit", "cardcrawl", "helpers", "CardLibrary.java"), encoding="utf8").read()
    init = method_body(src, r"public static void initialize\(\)\s*\{")
    by_class = {c["class"]: c["id"] for c in cards}
    ids = []
    for m in re.findall(r"\b(add\w+Cards)\(\);", init):
        body = method_body(src, r"private static void %s\(\)\s*\{" % m)
        for cls in re.findall(r"\badd\(new (\w+)\(\)\);", body):
            if cls not in by_class: raise SystemExit("CardLibrary adds %s, which stage 1 did not parse" % cls)
            if by_class[cls] not in ids: ids.append(by_class[cls])   # a second put keeps the first position
    return hash_order(ids)

def hash_order(ids):
    """the ids in the order a Java HashMap filled in this order iterates them"""
    cap = 16
    while len(ids) > cap * 0.75: cap *= 2
    bucket = lambda s: (java_hash(s) ^ (java_hash(s) >> 16)) & (cap - 1)
    worst = max(collections.Counter(bucket(s) for s in ids).values())
    if worst >= 8: raise SystemExit("HashMap bucket with %d keys: tree bin order not modelled" % worst)
    return sorted(ids, key=lambda s: bucket(s))    # sorted() is stable: insertion order within a bucket

def emit(cards, path, order=None):
    ops, lines = [], []
    for c in cards:
        if "cost" not in c: continue            # no usable constructor: nothing to table
        first = len(ops); n = 0
        for o in c.get("upgrade_ops", []):
            if o[0] == "UNKNOWN": continue
            if o[0] in ("Damage", "Block"): ops.append("{UpgradeKind::%s, %d}" % (o[0], o[1]))
            elif o[0] == "MagicNumber": ops.append("{UpgradeKind::Magic, %d}" % o[1])
            elif o[0] == "BaseCost": ops.append("{UpgradeKind::BaseCost, %d}" % o[1])
            elif o[0] == "UpgradeDescription": ops.append("{UpgradeKind::Description, 0}")
            elif o[0] == "Flag":
                ops.append("{UpgradeKind::%s, %s}" % ("SetFlag" if o[2] else "ClearFlag", FLAGS[o[1]]))
            elif o[0] == "Target": ops.append("{UpgradeKind::SetTarget, (int)CardTarget::%s}" % CAMEL(o[1]))
            n += 1
        fl = [FLAGS[k] for k in FLAGS if c.get(k)] + [TAGS[t] for t in c.get("tags", []) if t in TAGS]
        if c["problems"] or c.get("has_unknown_upgrade") or c.get("can_upgrade_many"): fl.append("CF_HAND_WRITTEN")
        magic = c.get("baseMagicNumber", c.get("magicNumberInit", -1))
        lines.append('    {"%s", "%s", CardType::%s, CardColor::%s, CardRarity::%s, CardTarget::%s, %s, %d, %d, %d, %s, %d, %d},  // %s' % (
            c["id"], c["art"], CAMEL(c["type"]), CAMEL(c["color"]), CAMEL(c["rarity"]), CAMEL(c["target"]), c["cost"],
            c.get("baseDamage", -1), c.get("baseBlock", -1), magic, " | ".join(fl) or "0", first, n, c["class"]))
    with open(path, "w", encoding="utf8") as f:
        f.write("// GENERATED by tools/gen_cards.py from the user's own game. Derived data: never commit or publish.\n")
        f.write('#include "core/card.h"\n#include <cstring>\nnamespace sts {\n')
        f.write("static const UpgradeOp kOwnOps[] = {\n    " + ",\n    ".join(ops + ["{UpgradeKind::Damage, 0}"]) + "\n};\nconst UpgradeOp* kUpgradeOps = kOwnOps;\nconst int kUpgradeOpCount = %d;\n" % (len(ops) + 1))
        f.write("static const CardDef kOwnCards[] = {\n" + "\n".join(lines) + "\n};\nconst CardDef* kCardDefs = kOwnCards;\n")
        f.write("int kCardDefCount = %d;\n" % len(lines))
        tabled = [c["id"] for c in cards if "cost" in c]
        missing = [i for i in (order or []) if i not in tabled]
        if missing: raise SystemExit("CardLibrary cards missing from the table (the pools would shift): %s" % missing)
        idx = [tabled.index(i) for i in (order or [])]
        f.write("// CardLibrary.cards' iteration order (Java HashMap), as indices into kCardDefs: the order of the reward pools.\n")
        f.write("static const int16_t kOwnOrder[] = {%s};\nconst int16_t* kCardLibraryOrder = kOwnOrder;\n" % ", ".join(map(str, idx or [-1])))
        f.write("int kCardLibraryOrderCount = %d;\n" % len(idx))
        f.write("const CardDef* findCardDef(const char* id) {\n    for (int i = 0; i < kCardDefCount; i++) if (!std::strcmp(kCardDefs[i].id, id)) return &kCardDefs[i];\n    return nullptr;\n}\n} // namespace sts\n")
    print("emitted %d card definitions, %d upgrade ops -> %s" % (len(lines), len(ops), path))

def main(decomp, out, emit_path=None):
    base = os.path.join(decomp, "com", "megacrit", "cardcrawl", "cards")
    cards = []
    for d in DIRS:
        dd = os.path.join(base, d)
        if not os.path.isdir(dd): continue
        for f in sorted(os.listdir(dd)):
            if f.endswith(".java"):
                rec, _ = parse_card(os.path.join(dd, f), d)
                cards.append(rec)
    os.makedirs(out, exist_ok=True)
    json.dump(cards, open(os.path.join(out, "cards.json"), "w"), indent=1)
    order = library_order(decomp, cards)
    json.dump(order, open(os.path.join(out, "library_order.json"), "w"))
    if emit_path: emit(cards, emit_path, order)
    ok = [c for c in cards if not c["problems"] and not c.get("has_unknown_upgrade") and not c.get("can_upgrade_many")]
    print("cards parsed: %d   fully described by stage 1: %d   with problems: %d" % (len(cards), len(ok), sum(1 for c in cards if c["problems"])))
    by = collections.Counter((c["folder"]) for c in cards)
    print("by folder:", dict(by))
    acts = collections.Counter(a for c in cards for a in c.get("use_actions", []))
    print("distinct actions called from use(): %d" % len(acts))
    print("top actions:", acts.most_common(30))
    pr = collections.Counter(p.split(":")[0] for c in cards for p in c["problems"])
    print("problem kinds:", dict(pr))
    unk = collections.Counter(o[1].split("(")[0] for c in cards for o in c.get("upgrade_ops", []) if o[0] == "UNKNOWN")
    print("unrecognised upgrade statements:", unk.most_common(12))

if __name__ == "__main__":
    if len(sys.argv) not in (3, 4): sys.exit(__doc__)
    main(*sys.argv[1:])
