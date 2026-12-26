"""The game's other languages. pack_proto.py writes src/ui/sprites.gen.h from the English text; this runs the same code
on each language's files and packs what differs, in the header's order, as romfs/lang/<code>.bin:
   "STL1", the number of texts, the texts, then the labels written in the port's own source (English, translation), all
   zero-ended UTF-8. The header gets eachText(), which visits the same places in the same order (src/ui/lang.cpp).
tools/lang/labels.json: those labels. A string says which game text it is (file/key/part/index); an object is the port's
own translation, for the ones the game doesn't have.
   python tools/lang_text.py <assets> : checks the labels against the source"""
import io, json, os, re, struct, sys

LANGS = ("fra", "deu", "ita", "spa", "ptb", "pol", "tur", "rus", "ukr", "gre")
HERE = os.path.dirname(os.path.abspath(__file__))
# what is text in the header's structs (the rest: ids, sprites, counts)
FIELDS = {"AchItem": "name desc", "RunModText": "name desc", "BlightText": "name desc[4]", "CreditLine": "text", "EventText": "name", "ScoreBonusText": "name desc",
          "MonsterName": "name", "MonsterDialog": "text", "CardDesc": "name desc upDesc ext[3]", "KeywordTip": "name header desc", "PotionText": "name desc descAlt",
          "MoveText": "moves[8]", "PowerText": "name desc[6]", "RelicText": "name flavor desc[4]"}
NOT_TEXT = {"kRedPowerIcon", "kLanguageText"}

def lower(s):
    """as src/ui/lang.cpp folds words to look them up: small letters, Turkish's two i's as one"""
    return "".join(c.lower() for c in s).replace("i\u0307", "i").replace("\u0131", "i")

def merge(e, x):
    """a translation in the English one's shape: what is missing stays English, what is extra goes"""
    if isinstance(e, dict): return {k: merge(v, x[k]) if isinstance(x, dict) and k in x else v for k, v in e.items()}
    if isinstance(e, list) and isinstance(x, list): return [merge(v, x[i]) if i < len(x) else v for i, v in enumerate(e)]
    return x if type(x) is type(e) else e

def keyword_rows(kw):
    """GameDictionary: (key, a name it goes by in card text, the header, the tip)"""
    out = []
    for d in kw.values():
        for key, e in d.items():
            if not isinstance(e, dict) or "DESCRIPTION" not in e: continue
            head = " ".join(w[:1].upper() + w[1:] for w in e["NAMES"][0].split())   # parentWord, capitalized
            out += [(key.lower(), lower(n), head, e["DESCRIPTION"]) for n in e.get("NAMES", []) if " " not in n]
    return out

class Texts:
    def __init__(self, assets): self.dir, self.seen = os.path.join(assets, "localization"), {}
    def load(self, lang, name):
        if (lang, name) not in self.seen:
            x = json.load(open(os.path.join(self.dir, lang, name + ".json"), encoding="utf-8-sig"))
            if lang != "eng" and name != "keywords": x = merge(self.load("eng", name), x)      # keywords: each language's own names
            self.seen[lang, name] = x
        return self.seen[lang, name]
    def most_keywords(self): return max(len(keyword_rows(self.load(l, "keywords"))) for l in ("eng",) + LANGS)
    def at(self, lang, path):
        name, *keys = path.split("/"); x = self.load(lang, name)
        for k in keys: x = x[int(k)] if isinstance(x, list) else x[k]
        return x

TOKEN = re.compile(r'"((?:[^"\\]|\\.)*)"|//[^\n]*|([{},])|([^\s{},"]+(?: [^\s{},"]+)*)')
def values(src):
    """a C++ initializer as nested lists: texts as (text,), the rest as plain strings"""
    stack = [[]]
    for m in TOKEN.finditer(src):
        if m.group(1) is not None: stack[-1].append((json.loads('"' + m.group(1) + '"'),))
        elif m.group(2) == "{": stack.append([])
        elif m.group(2) == "}": v = stack.pop(); stack[-1].append(v)
        elif m.group(3): stack[-1].append(m.group(3))
    return stack[0][0]

DECL = re.compile(r'^inline constexpr (const char\*|%s) (k\w+)((?:\[\d*\])*) = (.*?);(?=\s*(?://[^\n]*)?$)' % "|".join(FIELDS), re.M | re.S)
STRUCT = re.compile(r'struct (\w+) \{ (.*?) \};')
def texts_of(head):
    """[(C++ that visits it, [texts])] for each declaration with text"""
    order = {n: [re.search(r'(\w+)(?:\[\d+\])?$', v.strip()).group(1) for f in body.split(";") if f.strip() for v in f.split(",")] for n, body in STRUCT.findall(head)}
    out = []
    for typ, name, dims, init in DECL.findall(head):
        if name in NOT_TEXT: continue
        v = values(init); got = []
        if typ == "const char*":
            def flat(x):
                if isinstance(x, list):
                    for y in x: flat(y)
                else: got.append(x[0])
            flat(v); n = dims.count("[")
            go = "f(%s);" % name if n == 0 else "for (auto& a : %s) f(a);" % name if n == 1 else "for (auto& a : %s) for (auto& b : a) f(b);" % name
        else:
            go = "for (auto& e : %s) { " % name
            for fd in FIELDS[typ].split(): go += ("for (auto& a : e.%s) f(a); " % fd[:fd.index("[")]) if "[" in fd else "f(e.%s); " % fd
            go += "}"
            for row in v:
                for fd in FIELDS[typ].split():
                    x = row[order[typ].index(fd.split("[")[0])]
                    if "[" in fd: n = int(re.search(r"\d+", fd).group(0)); got += ([y[0] for y in x] + [""] * n)[:n]
                    else: got.append(x[0] if isinstance(x, tuple) else "")                    # nullptr: stays that
        out.append((go, got))
    return out

def labels(): return json.load(open(os.path.join(HERE, "lang", "labels.json"), encoding="utf8"))
def label(texts, lang, en, v):
    return texts.at(lang, v) if isinstance(v, str) else v[lang]

def write(texts, write_header, header, out):
    os.makedirs(out, exist_ok=True)
    buf = io.StringIO(); write_header(buf, "eng"); head = buf.getvalue(); eng = texts_of(head)
    # text can be swapped: no longer constants
    def loosen(m): return m.group(0) if m.group(2) in NOT_TEXT else m.group(0).replace("inline constexpr", "inline", 1)
    head = DECL.sub(loosen, head); assert head.rstrip().endswith("}")
    head = head.rstrip()[:-1] + "// every text above that a language replaces, in romfs/lang's order\ntemplate <class F> void eachText(F&& f) {\n" + "".join("    %s\n" % go for go, _ in eng) + "}\n}\n"
    open(header, "w", encoding="utf8", newline="\n").write(head)
    for lang in LANGS:
        buf = io.StringIO(); write_header(buf, lang); got = texts_of(buf.getvalue())
        assert [g for g, _ in got] == [g for g, _ in eng] and [len(t) for _, t in got] == [len(t) for _, t in eng], lang
        t = [x for _, ts in got for x in ts]; lab = [(en, label(texts, lang, en, v)) for en, v in labels().items()]
        z = lambda xs: b"".join(x.encode("utf8") + b"\0" for x in xs)
        open(os.path.join(out, lang + ".bin"), "wb").write(b"STL1" + struct.pack("<HH", len(t), len(lab)) + z(t) + z(x for p in lab for x in p))
    print("languages: %d, %d texts each" % (len(LANGS), sum(len(t) for _, t in eng)))

def letters(texts, lang):
    """every letter a language's text uses, for its font sheet"""
    out = set()
    def walk(x):
        if isinstance(x, dict): [walk(v) for v in x.values()]
        elif isinstance(x, list): [walk(v) for v in x]
        elif isinstance(x, str): out.update(x)
    for f in ("achievements blights cards characters events keywords monsters orbs potions powers relics run_mods score_bonuses stances tutorials ui").split(): walk(texts.load(lang, f))
    for en, v in labels().items(): out.update(label(texts, lang, en, v))
    return out

def check(assets):
    texts, bad = Texts(assets), 0
    fmt = lambda s: re.findall(r"%[-0-9.]*[a-z%]", s)
    for en, v in labels().items():
        if isinstance(v, str) and texts.at("eng", v) != en: print("not that text:", en, "->", v, repr(texts.at("eng", v))); bad += 1
        for l in LANGS:
            if isinstance(v, dict) and not v.get(l): print("no", l, "for", en); bad += 1
            elif fmt(label(texts, l, en, v)) != fmt(en): print("values differ:", l, en, "->", label(texts, l, en, v)); bad += 1
    src = os.path.join(HERE, "..", "src"); have = labels()
    for d, _, fs in os.walk(src):
        for f in fs:
            if f.endswith((".cpp", ".inl", ".h")) and ".gen." not in f:
                for m in re.finditer(r'\btr\("((?:[^"\\]|\\.)*)"\)', open(os.path.join(d, f), encoding="utf8").read()):
                    if json.loads('"' + m.group(1) + '"') not in have: print("no label for", f, m.group(1)); bad += 1
    print("labels: %d, %d problems" % (len(have), bad)); return bad

if __name__ == "__main__":
    if len(sys.argv) != 2: sys.exit(__doc__)
    sys.exit(1 if check(sys.argv[1]) else 0)
