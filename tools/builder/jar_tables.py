"""The card and relic tables (what gen_cards.py and gen_relics.py read from decompiled Java), read straight from the
game's own desktop-1.0.jar instead: no Java and no decompiler needed.
   python tools/builder/jar_tables.py <desktop-1.0.jar> <outdir> <cards.gen.cpp> <relics.gen.cpp>
Output is derived from the game: git-ignored, never published."""
import json, os, re, struct, sys, zipfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import gen_cards, gen_relics

ROOT = "com/megacrit/cardcrawl/"

class ClassFile:
    """constant pool, fields' constant values and methods' bytecode of one .class"""
    def __init__(self, b):
        self.b, n, i = b, struct.unpack_from(">H", b, 8)[0], 10
        cp = self.cp = [None] * n; k = 1
        while k < n:
            t = b[i]; i += 1
            if t == 1: l = struct.unpack_from(">H", b, i)[0]; cp[k] = b[i + 2:i + 2 + l].decode("utf8", "surrogatepass"); i += 2 + l
            elif t == 3: cp[k] = ("num", struct.unpack_from(">i", b, i)[0]); i += 4
            elif t == 4: cp[k] = ("num", struct.unpack_from(">f", b, i)[0]); i += 4
            elif t in (5, 6): cp[k] = ("num", struct.unpack_from(">q" if t == 5 else ">d", b, i)[0]); i += 8; k += 1
            elif t in (7, 8, 16, 19, 20): cp[k] = ("cls" if t == 7 else "str", struct.unpack_from(">H", b, i)[0]); i += 2
            elif t in (9, 10, 11, 12, 17, 18): cp[k] = ("ref",) + struct.unpack_from(">HH", b, i); i += 4
            elif t == 15: i += 3
            else: raise ValueError("constant pool tag %d" % t)
            k += 1
        i += 6; i += 2 + 2 * self.u2(i)
        self.consts, self.methods = {}, []
        for what in ("field", "method"):
            c = self.u2(i); i += 2
            for _ in range(c):
                acc, nm, ds, na = struct.unpack_from(">HHHH", b, i); i += 8
                for _ in range(na):
                    an, al = cp[self.u2(i)], struct.unpack_from(">I", b, i + 2)[0]; d = i + 6; i = d + al
                    if what == "field" and an == "ConstantValue": self.consts[cp[nm]] = self.const(self.u2(d))
                    if what == "method" and an == "Code": self.methods.append((cp[nm], cp[ds], acc, b[d + 8:d + 8 + struct.unpack_from(">I", b, d + 4)[0]]))
    def u2(self, i): return struct.unpack_from(">H", self.b, i)[0]
    def const(self, k):
        c = self.cp[k]
        return ("s", self.cp[c[1]]) if c[0] == "str" else ("class", self.cp[c[1]]) if c[0] == "cls" else ("n", c[1])
    def ref(self, k):
        _, c, nt = self.cp[k]; _, n, d = self.cp[nt]
        return self.cp[self.cp[c][1]], self.cp[n], self.cp[d]
    def code(self, name, public=None):
        return [m[3] for m in self.methods if m[0] == name and (public is None or m[2] & 1)]

def params(desc):
    a = desc[1:desc.index(")")]; return len(re.findall(r"\[*(?:L[^;]+;|[A-Z])", a))

LEN = {16: 2, 17: 3, 18: 2, 19: 3, 20: 3, 132: 3, 188: 2, 189: 3, 192: 3, 193: 3, 197: 4, 185: 5, 186: 5}
LEN.update({o: 2 for o in list(range(21, 26)) + list(range(54, 59)) + [169]})
LEN.update({o: 3 for o in list(range(153, 169)) + list(range(178, 185)) + [187, 198, 199]})

def run(cf, code):
    """Follows the bytecode in a straight line (a branch is noted and not taken) and yields what a reader of the source
    would see: ("put", target, field, value), ("call", owner, name, target, args), ("branch", condition), ("goto", top),
    ("return", value)"""
    st, i = [], 0
    pop = lambda: st.pop() if st else ("?",)
    while i < len(code):
        o = code[i]; ln = LEN.get(o, 1); w = struct.unpack_from(">H", code, i + 1)[0] if ln >= 3 else code[i + 1] if ln == 2 else 0
        if o == 1: st.append(("null",))
        elif 2 <= o <= 8: st.append(("n", o - 3))
        elif 9 <= o <= 15: st.append(("n", [0, 1, 0, 1, 2, 0, 1][o - 9]))
        elif o == 16: st.append(("n", struct.unpack_from(">b", code, i + 1)[0]))
        elif o == 17: st.append(("n", struct.unpack_from(">h", code, i + 1)[0]))
        elif o in (18, 19, 20): st.append(cf.const(w))
        elif 21 <= o <= 25: st.append(("local", w))
        elif 26 <= o <= 45: st.append(("local", (o - 26) % 4))
        elif 46 <= o <= 53: k = pop(); a = pop(); st.append(("at", a, k))
        elif 54 <= o <= 78: yield ("store", pop())
        elif 79 <= o <= 86: v = pop(); pop(); pop(); yield ("astore", v)
        elif o == 87: pop()
        elif o == 89: v = pop(); st += [v, v]
        elif o == 90: v = pop(); u = pop(); st += [v, u, v]
        elif 96 <= o <= 115 or 120 <= o <= 131: b = pop(); a = pop(); st.append(("op", o, a, b))
        elif 116 <= o <= 119: v = pop(); st.append(("n", -v[1]) if v[0] == "n" else ("op", o, v))
        elif o == 132: yield ("inc",)
        elif 133 <= o <= 147 or o in (190, 192, 193): v = pop(); st.append(v if o == 192 or 133 <= o <= 147 else ("op", o, v))
        elif 153 <= o <= 158 or o in (198, 199): yield ("branch", pop())
        elif 159 <= o <= 166: b = pop(); a = pop(); yield ("branch", ("op", o, a, b))
        elif o == 167: yield ("goto", st[-1] if st else None)
        elif 172 <= o <= 176: yield ("return", pop())
        elif o == 177: yield ("return", None)
        elif o == 178: c, n, _ = cf.ref(w); st.append(("static", c, n))
        elif o == 179: yield ("putstatic", cf.ref(w)[1], pop())
        elif o == 180: a = pop(); st.append(("field", a, cf.ref(w)[1]))
        elif o == 181: v = pop(); t = pop(); yield ("put", t, cf.ref(w)[1], v)
        elif 182 <= o <= 185:
            c, n, d = cf.ref(w); a = [pop() for _ in range(params(d))][::-1]; t = pop() if o != 184 else None
            if n == "<init>" and t and t[0] == "new":
                v = ("new", t[1], a)
                for q in range(len(st)):
                    if st[q] is t: st[q] = v
            r = ("call", c, n, t, a)
            if not d.endswith(")V"): st.append(r)
            yield r
        elif o == 187: st.append(("new", cf.cp[cf.cp[w][1]], []))
        elif o in (188, 189): pop(); st.append(("array",))
        elif o == 0: pass
        else: yield ("branch", ("op", o)); return           # a switch, a throw ...: past what a table needs
        i += ln

THIS = ("local", 0)
short = lambda c: c.rsplit("/", 1)[-1]
name_of = lambda v: v[2] if v[0] == "static" else None
NUMS = ("baseDamage", "baseBlock", "baseMagicNumber", "baseHeal", "baseDraw", "baseDiscard", "misc")
BOOLS = ("exhaust", "isEthereal", "selfRetain", "isInnate", "returnToHand", "shuffleBackIntoDrawPile", "isMultiDamage", "purgeOnUse")

def card(cf, cls, folder):
    rec = {"class": cls, "folder": folder, "problems": [], "id": cf.consts.get("ID", (0, None))[1]}
    own = ROOT + "cards/" + folder + "/" + cls
    ctors = [list(run(cf, c)) for c in cf.code("<init>", public=True)]
    if not ctors: rec["problems"].append("no simple constructor"); return rec
    sup = lambda ev: next((k for k, e in enumerate(ev) if e[0] == "call" and e[2] == "<init>" and e[3] == THIS and e[1] != own), None)
    ev = ctors[0]
    if sup(ev) is None:
        rec["problems"].append("delegating constructor (hand-written)"); ev = next((e for e in ctors if sup(e) is not None), None)
        if ev is None: rec["problems"].append("no super()"); return rec
    k = sup(ev); a = ev[k][4]
    if len(a) < 9: rec["problems"].append("super() has %d args" % len(a)); return rec
    if a[3][0] != "n" or a[2][0] != "s" or not all(name_of(v) for v in a[5:9]): rec["problems"].append("super() is not constant"); return rec
    rec.update(cost=str(a[3][1]), type=name_of(a[5]), color=name_of(a[6]), rarity=name_of(a[7]), target=name_of(a[8]), art=a[2][1])
    for e in ev[k + 1:]:
        if e[0] == "return": continue
        if e[0] == "put" and e[1] == THIS:
            f, v = e[2], e[3]
            if f in NUMS:
                if v[0] == "n": rec.setdefault(f, v[1])
                continue
            if f in BOOLS and v[0] == "n": rec.setdefault(f, bool(v[1])); continue
            if f == "magicNumber":
                if v[0] == "n": rec.setdefault("magicNumberInit", v[1]); continue
                if v == ("field", THIS, "baseMagicNumber"): continue
            if f == "block" and v == ("field", THIS, "baseBlock"): continue
            if f == "cardsToPreview": rec["preview"] = short(v[1]) if v[0] == "new" else None; continue
            if f == "showEvokeValue": rec[f] = bool(v[1]); continue
            if f == "showEvokeOrbCount": rec[f] = v[1]; continue
        if e[0] == "call":
            if e[2] == "add" and e[3] == ("field", THIS, "tags"): rec.setdefault("tags", []).append(name_of(e[4][0])); continue
            if e[2] == "<init>" and e[3] != THIS: continue                # the preview card's own
        rec["problems"].append("ctor has more: " + str(e)[:80])
    ops, guard, unknown = [], False, False
    for e in (list(run(cf, cf.code("upgrade")[0])) if cf.code("upgrade") else []):
        if e[0] == "return": continue
        if e[0] == "goto": unknown = True; continue                       # an else: hand-written
        if e[0] == "branch":
            if not guard and e[1] == ("field", THIS, "upgraded"): guard = True
            else: unknown = True
            continue
        if unknown: ops.append(["UNKNOWN", str(e)[:100]]); unknown = False; continue
        if e[0] == "call" and e[3] == THIS:
            m = re.fullmatch(r"upgrade(Damage|Block|MagicNumber|BaseCost)", e[2])
            if m and e[4][0][0] == "n": ops.append([m.group(1), e[4][0][1]]); continue
            if e[2] in ("upgradeName", "initializeDescription"): continue
        if e[0] == "put" and e[1] == THIS:
            f, v = e[2], e[3]
            if f == "rawDescription" and v[0] == "field" and v[2] == "UPGRADE_DESCRIPTION": ops.append(["UpgradeDescription"]); continue
            if f in BOOLS[:-1] and v[0] == "n": ops.append(["Flag", f, bool(v[1])]); continue
            if f == "target" and name_of(v): ops.append(["Target", name_of(v)]); continue
        if e[0] == "call" and e[2] == "<init>": continue                  # part of the statement that uses it
        ops.append(["UNKNOWN", str(e)[:100]])
    rec["upgrade_ops"] = ops
    rec["has_unknown_upgrade"] = any(o[0] == "UNKNOWN" for o in ops)
    rec["can_upgrade_many"] = any(isinstance(s, str) and ("timesUpgraded" in s or "canUpgrade" in s) for s in cf.cp)
    return rec

def added(cf, method, names=("add",)):
    """the classes of `add(new X());` in order, with the method that takes each"""
    return [(e[2], short(e[4][0][1])) for e in run(cf, cf.code(method)[0]) if e[0] == "call" and e[2] in names and e[4] and e[4][0][0] == "new"]

def description(cf, cls):
    """getUpdatedDescription as gen_relics' template"""
    def result(m):
        for e in run(cf, cf.code(m)[0]):
            if e[0] in ("goto", "return"): return e[1]
    if not cf.code("getUpdatedDescription"): sys.exit("jar_tables: no getUpdatedDescription in " + cls)
    v = result("getUpdatedDescription")
    if v[0] == "call" and v[2] == "setDescription": v = result("setDescription")
    parts = []
    def walk(v):
        if v[0] == "call" and v[2] == "toString": return walk(v[3])
        if v[0] == "call" and v[2] == "append": walk(v[3]); return walk(v[4][0])
        if v[0] == "new": return
        if v[0] == "at" and v[1] == ("field", THIS, "DESCRIPTIONS"): return parts.append("{%d}" % v[2][1])
        if v[0] == "static" and v[2] == "PERIOD": return parts.append("{.}")
        if v[0] == "n": return parts.append(str(v[1]))
        if v == ("s", ""): return
        sys.exit("jar_tables: can't read the description of %s: %r" % (cls, v))
    walk(v); return "".join(parts)

def main(jar, out, cards_cpp, relics_cpp):
    z = zipfile.ZipFile(jar); names = z.namelist()
    load = lambda p: ClassFile(z.read(ROOT + p + ".class"))
    cards = []
    for d in gen_cards.DIRS:
        pre = ROOT + "cards/" + d + "/"
        for n in sorted(n[len(pre):-6] + ".java" for n in names if n.startswith(pre) and n.endswith(".class") and "$" not in n and "/" not in n[len(pre):]):
            cards.append(card(load("cards/%s/%s" % (d, n[:-5])), n[:-5], d))
    by, ids = {c["class"]: c["id"] for c in cards}, []
    lib = load("helpers/CardLibrary")
    for e in run(lib, lib.code("initialize")[0]):
        if e[0] == "call" and re.fullmatch(r"add\w+Cards", e[2]):
            for _, cls in added(lib, e[2]):
                if by[cls] not in ids: ids.append(by[cls])
    order = gen_cards.hash_order(ids)
    os.makedirs(out, exist_ok=True)
    json.dump(cards, open(os.path.join(out, "cards.json"), "w"), indent=1)
    json.dump(order, open(os.path.join(out, "library_order.json"), "w"))
    gen_cards.emit(cards, cards_cpp, order)
    rows, lib = [], load("helpers/RelicLibrary")
    for fn, cls in added(lib, "initialize", tuple(gen_relics.COLORS)) + [("add", "Circlet"), ("add", "RedCirclet")]:
        cf = load("relics/" + cls)
        a = next(e[4] for c in cf.code("<init>") for e in run(cf, c) if e[0] == "call" and e[2] == "<init>" and e[3] == THIS)
        rows.append((a[0][1], cls, a[1][1], name_of(a[2]), gen_relics.COLORS[fn], description(cf, cls), gen_relics.LANDING.get(name_of(a[3]), "RELIC_DROP_CLINK")))
    gen_relics.write(rows, out, relics_cpp)

if __name__ == "__main__":
    if len(sys.argv) != 5: sys.exit(__doc__)
    main(*sys.argv[1:])
