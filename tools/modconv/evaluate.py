"""Runs a mod's constructors and upgrade() on the PC, to read off what a card, relic or power is. The game itself is not there: what
it would do is either written here or answered with an empty stand-in."""
import math, struct
from classfile import params

class JThrow(Exception): pass
class Enum:
    """A constant of a game's enum."""
    def __init__(s, cls, name): s.cls, s.name = cls, name
    def __eq__(s, o): return isinstance(o, Enum) and (s.cls, s.name) == (o.cls, o.name)
    def __hash__(s): return hash((s.cls, s.name))
    def __repr__(s): return s.cls.split("/")[-1].split("$")[-1] + "." + s.name
class Obj:
    def __init__(s, cls): s.cls = cls; s.f = {}
class Arr(list):
    def __init__(s, t, v): super().__init__(v); s.t = t
class JList(list): __hash__ = object.__hash__
class JMap(dict): __hash__ = object.__hash__
class JClass(str): pass
class SB:
    def __init__(s, t=""): s.t = t

short = lambda c: c.split("/")[-1].split("$")[-1]
def zero(d): return None if d[0] in "L[" else 0.0 if d in "FD" else 0
def i32(v): v &= 0xFFFFFFFF; return v - (1 << 32) if v >> 31 else v
def i64(v): v &= (1 << 64) - 1; return v - (1 << 64) if v >> 63 else v
def f32(v):
    try: return struct.unpack("f", struct.pack("f", v))[0]
    except OverflowError: return math.copysign(math.inf, v)
def jstr(v, d="I"):
    if v is None: return "null"
    if d == "Z": return "true" if v else "false"
    if d == "C": return chr(v)
    if isinstance(v, float): return str(int(v)) + ".0" if v == int(v) and abs(v) < 1e7 else repr(round(v, 7))
    return v.name if isinstance(v, Enum) else v.t if isinstance(v, SB) else str(v)

CARD, RELIC, POWER, ACTION = ("com/megacrit/cardcrawl/" + k for k in ("cards/AbstractCard", "relics/AbstractRelic", "powers/AbstractPower", "actions/AbstractGameAction"))

class World:
    def __init__(s, classes, supers, strings, read):
        s.c = classes; s.supers = supers; s.strings = strings; s.read = read; s.static = {}; s.ready = set(); s.steps = 0; s.cards = []; s.relics = []; s.log = None; s.subs = []
    def chain(s, cls):
        while cls: yield cls; cls = s.c[cls].sup if cls in s.c else s.supers(cls)
    def isa(s, cls, base): return base in s.chain(cls)
    def base(s, cls):                                       # the first class up that is not the mod's
        for c in s.chain(cls):
            if c not in s.c: return c
    def find(s, cls, name, desc):
        for c in s.chain(cls):
            if c in s.c and (name, desc) in s.c[c].methods: return s.c[c].methods[name, desc]
        for c in s.chain(cls):                               # an interface's default method
            if c in s.c:
                for i in s.c[c].interfaces:
                    if i in s.c and (name, desc) in s.c[i].methods: return s.c[i].methods[name, desc]
    def init(s, cls):
        if cls in s.ready or cls not in s.c: return
        s.ready.add(cls); k = s.c[cls]; s.init(k.sup)
        for n, (fl, d, const) in k.fields.items():
            if fl & 8: s.static[cls, n] = const[1] if const else zero(d)
        m = k.methods.get(("<clinit>", "()V"))
        if m:
            try: s.run(m, [])
            except JThrow: pass
    def make(s, cls):
        s.init(cls); o = Obj(cls)
        for c in s.chain(cls):
            if c in s.c:
                for n, (fl, d, _) in s.c[c].fields.items():
                    if not fl & 8: o.f.setdefault(n, zero(d))
        b = s.base(cls)
        if s.isa(cls, CARD): o.f.update(baseDamage=-1, damage=-1, baseBlock=-1, block=-1, baseMagicNumber=-1, magicNumber=-1, cost=0, costForTurn=0, upgraded=0, timesUpgraded=0, misc=0, exhaust=0,
                                        isEthereal=0, selfRetain=0, retain=0, isInnate=0, isMultiDamage=0, purgeOnUse=0, shuffleBackIntoDrawPile=0, returnToHand=0, tags=JList(), rawDescription="", name="", ops=[])
        elif s.isa(cls, RELIC): o.f.update(counter=-1, description="", DESCRIPTIONS=Arr("S", []), tips=JList(), usedUp=0, pulse=0, grayscale=0)
        elif s.isa(cls, POWER): o.f.update(amount=-1, priority=5, name="", ID=None, description="", type=Enum(POWER + "$PowerType", "BUFF"), isTurnBased=0, canGoNegative=0)
        return o
    def new(s, cls, desc="()V", args=()):
        o = s.make(cls); m = s.c[cls].methods[("<init>", desc)]; s.steps = 0; s.run(m, [o] + list(args)); return o
    # ---- the code
    def run(s, m, args):
        if m.code is None: return zero(params(m.desc)[1]) if params(m.desc)[1] != "V" else None
        L = [None] * (m.locals + 2); i = 0
        if not m.static: L[0] = args[0]; args = args[1:]; i = 1
        for a, d in zip(args, params(m.desc)[0]): L[i] = a; i += 2 if d in "JD" else 1
        S = []; pc = 0; w = []                               # w: whether each value is a long or a double
        code = m.code; k = s.c[m.cls]
        def push(v, wide=False): S.append((v, wide))
        pop = lambda: S.pop()[0]
        while True:
            s.steps += 1
            if s.steps > 400000: raise JThrow("runs too long")
            op, a = code[pc]; pc += 1
            try:
                if op[1:] in ("load", "store") and op[0] in "ilfda":
                    if op[1:] == "load": push(L[a], op[0] in "ld")
                    else: L[a] = pop()
                elif op.startswith("iconst"): push(-1 if op[7] == "m" else int(op[7]))
                elif op.startswith("lconst"): push(int(op[7]), True)
                elif op[1:6] == "const" and op != "aconst_null": push(float(op[7]), op[0] == "d")
                elif op == "aconst_null": push(None)
                elif op in ("bipush", "sipush"): push(a)
                elif op.startswith("ldc"): push(JClass(a[1]) if a[0] == "C" else a[1], a[0] in "JD")
                elif op.endswith("aload") and op != "aload": i = pop(); r = pop(); push(s.at(r, i), op[0] in "ld")
                elif op.endswith("astore") and op != "astore": v = pop(); i = pop(); r = pop(); s.at(r, i); r[i] = v
                elif op == "pop": pop()
                elif op == "pop2": S.pop() if S[-1][1] else (pop(), pop())
                elif op == "dup": S.append(S[-1])
                elif op == "dup_x1": x = S.pop(); y = S.pop(); S += [x, y, x]
                elif op == "dup_x2": x = S.pop(); y = S.pop(); S += [x, y, x] if y[1] else [x, *(lambda z: (z,))(S.pop()), y, x]
                elif op == "dup2": S += [S[-1]] if S[-1][1] else S[-2:]
                elif op == "dup2_x1":
                    if S[-1][1]: x = S.pop(); y = S.pop(); S += [x, y, x]
                    else: x = S.pop(); y = S.pop(); z = S.pop(); S += [y, x, z, y, x]
                elif op == "swap": x = S.pop(); y = S.pop(); S += [x, y]
                elif op[0] in "ilfd" and op[1:] in ("add", "sub", "mul", "div", "rem"):
                    y = pop(); x = pop(); t = op[0]; o = op[1:]
                    if o in ("div", "rem") and y == 0:
                        if t in "il": raise JThrow("divided by zero")
                        r = math.nan if o == "rem" or x == 0 else math.copysign(math.inf, x)
                    elif o == "div": r = x / y if t in "fd" else abs(x) // abs(y) * (1 if (x < 0) == (y < 0) else -1)
                    elif o == "rem": r = math.fmod(x, y) if t in "fd" else abs(x) % abs(y) * (-1 if x < 0 else 1)
                    else: r = x + y if o == "add" else x - y if o == "sub" else x * y
                    push({"i": i32, "l": i64, "f": f32, "d": float}[t](r), t in "ld")
                elif op[1:] == "neg": x = pop(); push({"i": i32, "l": i64}.get(op[0], lambda v: v)(-x), op[0] in "ld")
                elif op[1:] in ("shl", "shr", "ushr", "and", "or", "xor"):
                    y = pop(); x = pop(); b = 32 if op[0] == "i" else 64; o = op[1:]
                    r = x << (y % b) if o == "shl" else x >> (y % b) if o == "shr" else (x % (1 << b)) >> (y % b) if o == "ushr" else x & y if o == "and" else x | y if o == "or" else x ^ y
                    push((i32 if b == 32 else i64)(r), b == 64)
                elif op == "iinc": L[a[0]] = i32(L[a[0]] + a[1])
                elif len(op) == 3 and op[1] == "2":
                    x = pop(); t = op[2]
                    if t in "il" and isinstance(x, float): x = 0 if x != x else int(max(-2.0 ** (31 if t == "i" else 63), min(2.0 ** (31 if t == "i" else 63) - 1, x)))
                    push(float(x) if t == "d" else f32(x) if t == "f" else i64(x) if t == "l" else i32(x) if t == "i" else (x + 128) % 256 - 128 if t == "b" else x % 65536 if t == "c" else (x + 32768) % 65536 - 32768, t in "ld")
                elif "cmp" in op and not op.startswith("if"): y = pop(); x = pop(); push((1 if op[-1] == "g" else -1) if x != x or y != y else (x > y) - (x < y))
                elif op.startswith("if_"):
                    y = pop(); x = pop(); c = op[-2:]
                    if op.startswith("if_a"): same = x is y or (isinstance(x, (Enum, str)) and x == y); t = same == (c == "eq")
                    else: t = {"eq": x == y, "ne": x != y, "lt": x < y, "ge": x >= y, "gt": x > y, "le": x <= y}[c]
                    if t: pc = a
                elif op in ("ifnull", "ifnonnull"):
                    if (pop() is None) == (op == "ifnull"): pc = a
                elif op.startswith("if"):
                    x = pop() or 0; c = op[2:]
                    if {"eq": x == 0, "ne": x != 0, "lt": x < 0, "ge": x >= 0, "gt": x > 0, "le": x <= 0}[c]: pc = a
                elif op == "goto": pc = a
                elif op.endswith("switch"): x = pop(); pc = dict(a[1]).get(x, a[0])
                elif op == "return": return None
                elif op.endswith("return"): return pop()
                elif op == "getstatic": push(s.getstatic(a), a[2] in "JD")
                elif op == "putstatic": s.init(a[0]); s.static[s.owner(a[0], a[1]), a[1]] = pop()
                elif op == "getfield":
                    o = pop()
                    if o is None: raise JThrow("null." + a[1])
                    push(s.getfield(o, a), a[2] in "JD")
                elif op == "putfield":
                    v = pop(); o = pop()
                    if o is None: raise JThrow("null." + a[1])
                    if hasattr(o, "f"): o.f[a[1]] = v
                elif op in ("invokevirtual", "invokeinterface", "invokespecial", "invokestatic"):
                    ps, r = params(a[2]); v = [pop() for _ in ps][::-1]; o = None
                    if op != "invokestatic":
                        o = pop()
                        if o is None: raise JThrow("null." + a[1])
                    x = s.call(op, a, o, v, ps, r)
                    if r != "V": push(x, r in "JD")
                elif op == "invokedynamic":
                    b = k.bootstraps[a[0]]; h = k.const(b[0]); ps, r = params(a[2]); v = [pop() for _ in ps][::-1]
                    if h[1][1] == "makeConcatWithConstants":
                        t = k.const(b[1][0])[1]; cs = iter([k.const(c)[1] for c in b[1][1:]]); it = iter(zip(v, ps)); out = ""
                        for ch in t: out += jstr(*next(it)) if ch == "\1" else jstr(next(cs)) if ch == "\2" else ch
                        push(out)
                    else: f = Obj("lambda"); f.impl = k.const(b[1][1]); f.cap = v; push(f)
                elif op == "new": push(s.make(a))
                elif op in ("newarray", "anewarray"): n = pop(); push(Arr("L" if op[0] == "a" else {4: "Z", 5: "C", 6: "F", 7: "D", 8: "B", 9: "S", 10: "I", 11: "J"}[a], [None if op[0] == "a" else 0.0 if a in (6, 7) else 0] * n))
                elif op == "arraylength": push(len(pop()))
                elif op == "checkcast": pass
                elif op == "instanceof": o = pop(); push(int(isinstance(o, Obj) and (s.isa(o.cls, a) or any(a in s.c[c].interfaces for c in s.chain(o.cls) if c in s.c))))
                elif op == "athrow": o = pop(); raise JThrow(getattr(o, "cls", "exception"))
                elif op.startswith("monitor"): pop()
                elif op == "nop": pass
                else: raise JThrow("instruction " + op)
            except JThrow as e:
                for st, en, tg, c in m.catches:
                    if st <= pc - 1 < en: S[:] = [(Obj(c or "java/lang/Throwable"), False)]; pc = tg; break
                else: raise
    def at(s, r, i):
        if r is None: raise JThrow("null[]")
        if not 0 <= i < len(r): raise JThrow("index %d of %d" % (i, len(r)))
        return r[i]
    def owner(s, cls, n):
        for c in s.chain(cls):
            if c in s.c and n in s.c[c].fields: return c
        return cls
    def getstatic(s, a):
        c = s.owner(a[0], a[1])
        if c in s.c: s.init(c); return s.static.get((c, a[1]))
        if a[2][0] == "L" and a[2][1:-1] == a[0]: return Enum(a[0], a[1])
        if a[2] == "Ljava/lang/String;": return ""
        return zero(a[2]) if a[2][0] not in "L[" else Obj(a[2].strip("L;"))
    def getfield(s, o, a):
        if isinstance(o, Obj):
            if a[1] in o.f: return o.f[a[1]]
            v = Obj(a[2][1:-1]) if a[2][0] == "L" and a[2] != "Ljava/lang/String;" else zero(a[2]); o.f[a[1]] = v; return v
        return zero(a[2])
    def lam(s, f, *v):
        _, r, kind = f.impl; v = f.cap + list(v)
        if kind == 6: return s.call("invokestatic", r, None, v, *params(r[2]))
        if kind == 8: o = s.make(r[0]); s.call("invokespecial", r, o, v, *params(r[2])); return o
        return s.call("invokevirtual", r, v[0], v[1:], *params(r[2]))
    def call(s, op, a, o, v, ps, r):
        cls, name, desc = a
        if op == "invokestatic": s.init(cls); m = s.find(cls, name, desc)
        elif op == "invokespecial": m = s.find(cls, name, desc)
        else: m = s.find(o.cls, name, desc) if isinstance(o, Obj) and o.cls in s.c else None
        if m: return s.run(m, v if m.static else [o] + v)
        return s.native(cls, name, desc, o, v, ps, r)
    # ---- the game's side and Java's, as far as constructors need them
    def native(s, cls, name, desc, o, v, ps, r):
        sh = cls.split("/")[-1]
        if isinstance(o, str) or cls == "java/lang/String":
            if name == "format": return s.fmt(v[0], v[1])
            if name == "valueOf": return jstr(v[0], ps[0])
            if name == "join": return v[0].join(v[1])
            if name == "<init>": return None
            if name in ("equals", "equalsIgnoreCase"): return int(o == v[0] if name == "equals" else isinstance(v[0], str) and o.lower() == v[0].lower())
            f = {"length": lambda: len(o), "isEmpty": lambda: int(not o), "toLowerCase": o.lower, "toUpperCase": o.upper, "trim": o.strip, "toString": lambda: o, "getName": lambda: o.replace("/", "."), "intern": lambda: o,
                 "getSimpleName": lambda: o.split("/")[-1].split("$")[-1], "concat": lambda: o + v[0], "hashCode": lambda: s.hash(o), "charAt": lambda: ord(o[v[0]]), "contains": lambda: int(jstr(v[0]) in o),
                 "startsWith": lambda: int(o.startswith(v[0])), "endsWith": lambda: int(o.endswith(v[0])), "replace": lambda: o.replace(*(jstr(x, p) for x, p in zip(v, ps))), "replaceFirst": lambda: o.replace(v[0], v[1], 1),
                 "replaceAll": lambda: s.regex(o, v), "substring": lambda: o[v[0]:v[1] if len(v) > 1 else None], "indexOf": lambda: o.find(jstr(v[0], "C" if ps[0] == "I" else "S")), "lastIndexOf": lambda: o.rfind(jstr(v[0], "C" if ps[0] == "I" else "S")),
                 "split": lambda: Arr("S", o.split(v[0].replace("\\", "")))}.get(name)
            if f: return f()
        if sh in ("StringBuilder", "StringBuffer"):
            if name == "<init>": o.f["t"] = v[0] if v and isinstance(v[0], str) else ""; return None
            if name == "append": o.f["t"] += jstr(v[0], ps[0]); return o
            if name == "toString": return o.f["t"]
            if name == "length": return len(o.f["t"])
        if sh in ("Integer", "Boolean", "Float", "Long", "Double", "Byte", "Short", "Character"):
            if name in ("valueOf", "intValue", "booleanValue", "floatValue", "longValue", "doubleValue", "parseInt", "charValue"): x = v[0] if v else o; return int(x) if name == "parseInt" else x
            if name == "toString": return jstr(v[0] if v else o, ps[0] if ps else "I")
        if sh == "Math" or sh == "MathUtils":
            f = {"max": max, "min": min, "abs": abs, "floor": math.floor, "ceil": math.ceil, "round": lambda x: math.floor(x + 0.5), "pow": math.pow, "sqrt": math.sqrt}.get(name)
            if f: x = f(*v); return float(x) if r in "FD" else int(x)
        if sh in ("ArrayList", "LinkedList", "List", "Collection", "HashSet", "Set", "HashMap", "Map", "Arrays", "Collections", "Iterator", "Iterable", "TreeMap", "LinkedHashMap", "AbstractList") and not sh.startswith("Abstract"):
            x = s.coll(sh, name, o, v)
            if x is not NotImplemented: return x
        if name in ("getCardStrings", "getRelicStrings", "getPowerStrings", "getUIString", "getOrbString", "getPotionString"):
            e = s.strings.get((name[3:-7] if name.endswith("Strings") else name[3:-6], v[0])) or {}; x = Obj("com/megacrit/cardcrawl/localization/" + name[3:].rstrip("s") + "s")
            x.f = {k: Arr("S", e[k]) if isinstance(e.get(k), list) else e.get(k) for k in ("NAME", "DESCRIPTION", "UPGRADE_DESCRIPTION", "EXTENDED_DESCRIPTION", "DESCRIPTIONS", "FLAVOR", "TEXT")}; return x
        if cls == "basemod/BaseMod":
            if name == "subscribe":
                only = short(v[1]) if len(v) > 1 and v[1] else ""; s.subs.append((v[0], only))
                for n in ("receiveEditStrings", "receiveEditKeywords", "receiveEditCards", "receiveEditRelics"):
                    m = s.find(v[0].cls, n, "()V")
                    if m and only in ("", n[7:] + "Subscriber"):
                        try: s.run(m, [v[0]])
                        except JThrow as e: s.warn = str(e)
                return None
            if name == "addCard": s.cards.append(v[0]); return None
            if name in ("addRelic", "addRelicToCustomPool"): s.relics.append((v[0], v[1])); return None
        if isinstance(o, Obj) and o.cls == "lambda": return s.lam(o, *v)
        if isinstance(o, Obj) and o.cls in s.c and s.isa(o.cls, CARD): return s.card(o, name, v, ps, r)
        if isinstance(o, Obj) and o.cls in s.c and s.isa(o.cls, RELIC):
            if name == "<init>":
                st = [x for x in v if isinstance(x, str)]; en = [x for x in v if isinstance(x, Enum)]; tx = [x for x in v if isinstance(x, Obj) and "path" in x.f]; o.f["relicId"] = st[0]
                e = s.strings.get(("Relic", st[0])) or {}; o.f.update(name=e.get("NAME", st[0]), flavorText=e.get("FLAVOR", ""), DESCRIPTIONS=Arr("S", e.get("DESCRIPTIONS", [])), img=tx[0].f["path"] if tx else st[1] if len(st) > 1 else "", outline=tx[1].f["path"] if len(tx) > 1 else "")
                for x in en: o.f["tier" if x.cls.endswith("RelicTier") else "landing"] = x
                m = s.find(o.cls, "getUpdatedDescription", "()Ljava/lang/String;"); o.f["description"] = s.run(m, [o]) if m else ""; return None
        if name == "<init>" and isinstance(o, Obj):
            if sh in ("Texture", "AtlasRegion", "TextureRegion"): o.f["path"] = v[0] if v and isinstance(v[0], str) else getattr(v[0], "f", {}).get("path") if v else None
            for x in v:
                if isinstance(x, str) and "path" not in o.f: o.f["path"] = x
            return None
        if name in ("internal", "getTexture", "loadImage", "get") and v and isinstance(v[0], str): x = Obj(r.strip("L;")); x.f["path"] = v[0]; return x
        if name == "readString" and isinstance(o, Obj) and o.f.get("path"): return s.read(o.f["path"])
        if isinstance(o, Enum):
            if name in ("name", "toString"): return o.name
            if name == "equals": return int(o == v[0])
            if name == "ordinal": return 0
        if name == "equals": return int(o is v[0])
        if name == "getClass": return JClass(o.cls if isinstance(o, Obj) else "java/lang/Object")
        if name == "desiredAssertionStatus": return 0
        if r == "V": return None
        if r == "Ljava/lang/String;": return ""
        return zero(r) if r[0] not in "L[" else Obj(r.strip("L;"))
    def hash(s, t):
        h = 0
        for ch in t: h = h * 31 + ord(ch)
        return i32(h)
    def regex(s, o, v):
        import re
        try: return re.sub(v[0], v[1].replace("$", "\\"), o)
        except re.error: return o
    def fmt(s, f, v):
        try: return f.replace("%n", "\n") % tuple(v[:f.count("%") - 2 * f.count("%%")])
        except (TypeError, ValueError): return f
    def coll(s, sh, name, o, v):
        if name == "<init>":
            o.f["v"] = JMap() if "Map" in sh else JList(v[0].f["v"] if v and isinstance(v[0], Obj) and "v" in v[0].f else v[0] if v and isinstance(v[0], list) else []); return None
        if name == "asList": x = Obj("java/util/ArrayList"); x.f["v"] = JList(v[0]); return x
        if sh == "Collections": return NotImplemented
        c = o.f.setdefault("v", JList()) if isinstance(o, Obj) else o
        if name == "add": c.insert(v[0], v[1]) if len(v) == 2 else c.append(v[0]); return 1
        if name == "addAll": c.extend(v[0].f["v"] if isinstance(v[0], Obj) else v[0]); return 1
        if name == "put": c[v[0]] = v[1]; return None
        if name == "get": return c.get(v[0]) if isinstance(c, dict) else s.at(c, v[0])
        if name == "size": return len(c)
        if name == "isEmpty": return int(not c)
        if name in ("contains", "containsKey"): return int(v[0] in c)
        if name == "clear": c.clear(); return None
        if name in ("iterator",): x = Obj("java/util/Iterator"); x.f["v"] = JList(c); return x
        if name == "hasNext": return int(bool(c))
        if name == "next": return c.pop(0)
        if name == "forEach": [s.lam(v[0], x) for x in list(c)]; return None
        if name == "values": x = Obj("java/util/ArrayList"); x.f["v"] = JList(c.values()); return x
        if name == "remove" and isinstance(c, list): return c.pop(v[0]) if isinstance(v[0], int) else int(v[0] in c and not c.remove(v[0]))
        return NotImplemented
    def card(s, o, name, v, ps, r):
        f = o.f; ops = f["ops"]
        if name == "<init>":
            st = [x for x in v if isinstance(x, str)]; en = {x.cls.split("$")[-1]: x.name for x in v if isinstance(x, Enum)}; n = [x for x, p in zip(v, ps) if p == "I"]
            path = next((x.f["path"] for x in v if isinstance(x, Obj) and x.f.get("path")), None)
            if path is None and len(st) > 3: path = st[2]
            f.update(cardID=st[0], name=st[1] if len(st) > 1 else st[0], img=path, rawDescription=st[-1] if len(st) > 2 else "", cost=n[0] if n else -2, costForTurn=n[0] if n else -2)
            for k, x in (("CardType", "type"), ("CardColor", "color"), ("CardRarity", "rarity"), ("CardTarget", "target")): f[x] = next((q for q in v if isinstance(q, Enum) and q.cls.endswith("$" + k)), None)
            return None
        if name == "upgradeName": f["upgraded"] = 1; f["timesUpgraded"] += 1; f["name"] += "+"; return None
        for m, b, c in (("upgradeDamage", "baseDamage", "damage"), ("upgradeBlock", "baseBlock", "block"), ("upgradeMagicNumber", "baseMagicNumber", "magicNumber")):
            if name == m: f[b] += v[0]; f[c] = f[b]; ops.append((m[7:], v[0])); return None
        if name == "upgradeBaseCost": f["cost"] = f["costForTurn"] = v[0]; ops.append(("BaseCost", v[0])); return None
        if name == "hasTag": return int(v[0] in f["tags"])
        if name == "canUpgrade": return int(not f["upgraded"])
        if name == "makeCopy": return None
        return None if r == "V" else zero(r) if r[0] not in "L[" else None
