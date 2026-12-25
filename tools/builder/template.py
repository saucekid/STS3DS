"""The compiled game without the game's words and tables, so it can be handed out: the release build's sts3ds.elf with
every piece that was generated from Slay the Spire taken out. The builder puts them back from the player's own copy.
   python tools/builder/template.py <sts3ds.elf> <repo> <template.bin>
The text (card, relic and event text, names ...) is cut out and listed by where it goes; the card and relic tables are
locked with a key made from the same tables. fill() checks the result against the build it was cut from."""
import hashlib, json, os, re, struct, sys, zlib

GEN = ("src/content/cards.gen.cpp", "src/content/relics.gen.cpp", "src/ui/sprites.gen.h")
TABLES = ("kCardDefs", "kUpgradeOps", "kRelicDefs", "kCardLibraryOrder")
ESC = {"n": 10, "t": 9, "r": 13, "\\": 92, '"': 34, "'": 39, "0": 0, "b": 8, "f": 12, "/": 47}

def unquote(s):
    out, i = bytearray(), 0
    while i < len(s):
        c = s[i]
        if c != "\\": out += c.encode("utf8"); i += 1; continue
        c = s[i + 1]
        if c == "u": out += chr(int(s[i + 2:i + 6], 16)).encode("utf8", "surrogatepass"); i += 6
        elif c == "x": m = re.match(r"[0-9a-fA-F]+", s[i + 2:]).group(0); out.append(int(m, 16)); i += 2 + len(m)
        else: out.append(ESC[c]); i += 2
    return bytes(out)

def generated(repo):
    """the generated files' texts, longest first (a shorter one may be the end of a longer one), and the tables' key"""
    text = [open(os.path.join(repo, f), encoding="utf8").read() for f in GEN]
    lits = {unquote(m) for t in text for m in re.findall(r'"((?:[^"\\\n]|\\.)*)"', t)}
    return sorted((s for s in lits if len(s) >= 4), key=lambda s: (-len(s), s)), hashlib.sha256("".join(text[:2]).encode("utf8")).digest()

def keystream(key, n):
    return b"".join(hashlib.sha256(key + struct.pack("<I", i)).digest() for i in range(n // 32 + 1))[:n]
def lock(b, at, n, key): b[at:at + n] = bytes(x ^ y for x, y in zip(b[at:at + n], keystream(key + struct.pack("<I", at), n)))

def sections(b):
    """(name, type, flags, address, offset, size) of a little-endian ELF32"""
    off, = struct.unpack_from("<I", b, 32); n, names = struct.unpack_from("<HH", b, 48)
    sh = [struct.unpack_from("<10I", b, off + 40 * i) for i in range(n)]; base = sh[names][4]
    return [(bytes(b[base + s[0]:b.index(0, base + s[0])]).decode(), s[1], s[2], s[3], s[4], s[5]) for s in sh]

def symbols(b):
    """name -> (file offset, size) of the data symbols"""
    sec = sections(b); out = {}
    tab = next(s for s in sec if s[0] == ".symtab"); strs = next(s for s in sec if s[0] == ".strtab")[4]
    for i in range(tab[4], tab[4] + tab[5], 16):
        nm, val, size, info, _, idx = struct.unpack_from("<IIIBBH", b, i)
        if size and info & 15 == 1 and 0 < idx < len(sec) and sec[idx][1] == 1: out[bytes(b[strs + nm:b.index(0, strs + nm)]).decode()] = (sec[idx][4] + val - sec[idx][3], size)
    return out

def make(elf, repo, dst):
    b = bytearray(open(elf, "rb").read()); whole = hashlib.sha256(b).hexdigest(); lits, key = generated(repo)
    spans = [(s[4], s[4] + s[5]) for s in sections(b) if s[1] == 1 and s[2] & 2]
    holes, was = [], bytes(b); taken = bytearray(len(b))
    for k, s in enumerate(lits):
        for lo, hi in spans:
            at = was.find(s + b"\0", lo, hi)
            while at >= 0:
                if not taken[at]: holes.append((at, k)); b[at:at + len(s)] = bytes(len(s)); taken[at:at + len(s)] = b"\1" * len(s)
                at = was.find(s + b"\0", at + 1, hi)
    sy, tables = symbols(was), []
    for n in TABLES:
        hit = [v for k, v in sy.items() if re.fullmatch(r"(_ZN3stsL?\d+)?%sE?" % n, k)]
        if len(hit) != 1: sys.exit("template: table %s: %d symbols" % (n, len(hit)))
        lock(b, *hit[0], key); tables.append(hit[0])
    left = [s for s in lits if len(s) >= 12 and s in b]
    head = json.dumps({"sha256": whole, "texts": hashlib.sha256(b"\0".join(lits)).hexdigest(), "holes": holes, "tables": tables}).encode()
    open(dst, "wb").write(zlib.compress(struct.pack("<I", len(head)) + head + bytes(b), 9))
    print("template: %d places for %d texts (%d bytes), %d tables, %d bytes packed" % (len(holes), len(lits), sum(len(lits[k]) for _, k in holes), len(tables), os.path.getsize(dst)))
    print("texts of 12+ letters still in it: %d %s" % (len(left), left[:40]))

class WrongVersion(Exception): pass
def fill(src, repo, elf):
    raw = zlib.decompress(open(src, "rb").read()); n, = struct.unpack_from("<I", raw)
    h = json.loads(raw[4:4 + n]); b = bytearray(raw[4 + n:]); lits, key = generated(repo)
    if hashlib.sha256(b"\0".join(lits)).hexdigest() != h["texts"]: raise WrongVersion("the game's texts differ")
    for at, k in h["holes"]: b[at:at + len(lits[k])] = lits[k]
    for at, size in h["tables"]: lock(b, at, size, key)
    if hashlib.sha256(b).hexdigest() != h["sha256"]: raise WrongVersion("the finished program differs")
    open(elf, "wb").write(b)

if __name__ == "__main__":
    if len(sys.argv) != 4: sys.exit(__doc__)
    make(*sys.argv[1:])
