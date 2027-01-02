"""romfs/words.bin: the game's texts that are compiled into the program, for a code-only update to put back into itself
(src/update/ownwords.cpp). Made from the player's own copy, with the rest of romfs.
   python tools/words.py <assets> <romfs>        (after pack_proto; run in the repo or the builder's work folder)
A text is found by its hash. Every English text of the game is in it too, so an update may use ones this build doesn't."""
import glob, hashlib, json, os, re, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "builder"))
import template

def version():
    """the Makefile's VERSION; in the builder, that of the program it holds (make_exe.py leaves it beside the tools)"""
    here = os.path.dirname(os.path.abspath(__file__)); p = os.path.join(here, "version.txt")
    return open(p).read().strip() if os.path.exists(p) else re.search(r"^VERSION\s*:=\s*(\d+\.\d+\.\d+)", open(os.path.join(here, "..", "Makefile"), encoding="utf8").read(), re.M)[1]
def stamp():
    a, b, c = map(int, version().split(".")); c += 8 * ((a, b) == (1, 1))   # (1.1.1 went out as 1, and its rebuilds as up to 9)
    if c > 15: sys.exit("words: the last number of VERSION is too high: makerom drops bits 4 to 9 of a title version")
    return (a * 10 + b) * 1024 + c   # which build is newer, and the update title's own version
ART = 1                                              # goes up when an update's program needs files an older full build doesn't have
def fnv(s, h=14695981039346656037):
    for c in s: h = (h ^ c) * 1099511628211 & 0xFFFFFFFFFFFFFFFF
    return h
def key(assets):
    d = os.path.join(assets, "localization", "eng")
    return hashlib.sha256(b"sts3ds words 1" + b"".join(open(os.path.join(d, f), "rb").read() for f in ("cards.json", "relics.json"))).digest()
def layout(repo):
    """what the program and romfs must agree on: the sheets' indexes and sizes (the header's lines without texts)"""
    t = open(os.path.join(repo, template.GEN[2]), encoding="utf8").read().replace("\r", "")
    return fnv(b"art %d\n" % ART + "\n".join(l for l in t.split("\n") if '"' not in l and "const char" not in l).encode("utf8"))

def texts(assets, repo=".", lang="eng"):
    """the generated files' texts and every one of the game's own in that language"""
    out = set(template.generated(repo)[0])
    def walk(v):
        if isinstance(v, str): out.add(v.encode("utf8"))
        elif isinstance(v, (list, dict)): [walk(x) for x in (v.values() if isinstance(v, dict) else v)]
    for f in glob.glob(os.path.join(assets, "localization", lang, "*.json")):
        t = open(f, encoding="utf-8-sig").read()
        try: walk(json.loads(t))
        except ValueError: out.update(template.unquote(m) for m in re.findall(r'"((?:[^"\\\n]|\\.)*)"', t))   # (one of the game's own is not quite JSON)
    return {t for t in out if len(t) >= 4}

def write(assets, romfs, repo="."):
    e = sorted((fnv(t), t) for t in texts(assets, repo))
    if len({h for h, _ in e}) != len(e): sys.exit("words: two texts with one hash")
    head = 64; at = head + 16 * len(e); rows, blob = b"", b""
    for h, t in e: rows += struct.pack("<QII", h, at + len(blob), len(t)); blob += t
    out = struct.pack("<8sIIIIQ32s", b"STS3WORD", 1, len(e), stamp(), at + len(blob), layout(repo), key(assets))
    open(os.path.join(romfs, "words.bin"), "wb").write(out + rows + blob)
    print("words: %d texts, %d KB" % (len(e), (at + len(blob)) >> 10))

if __name__ == "__main__":
    if sys.argv[1:] == ["--number"]: print(stamp()); sys.exit()
    if len(sys.argv) != 3: sys.exit(__doc__)
    write(*sys.argv[1:])
