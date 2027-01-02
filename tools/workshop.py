"""The mod workshop's list: reads every mods/*.stsmod in the workshop's repository, checks it, and writes index.txt (signed: the
game takes nothing that isn't in it) and the table in README.md.
   python tools/workshop.py <the workshop repository's folder>
   python tools/workshop.py --check <file.stsmod> ...            only looks at them
A .stsmod is what tools/modconv/convert.py --share writes: "STSW", 1, count, {u16 length, name, u32 size}, the files."""
import glob, hashlib, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import signing

LIMIT = 48 << 20
def read(path):
    """({name: bytes}, its mod.txt), or exits saying what is wrong"""
    d = open(path, "rb").read(); n = os.path.basename(path)
    def bad(t): sys.exit("%s: %s" % (n, t))
    if len(d) > LIMIT: bad("bigger than 48 MB")
    if d[:4] != b"STSW" or len(d) < 12 or struct.unpack_from("<I", d, 4)[0] != 1: bad("not a shared mod (convert.py --share makes one)")
    at, rows = 12, []
    for _ in range(min(4000, struct.unpack_from("<I", d, 8)[0])):
        k = struct.unpack_from("<H", d, at)[0]; name = d[at + 2:at + 2 + k].decode("ascii", "replace"); rows.append((name, struct.unpack_from("<I", d, at + 2 + k)[0])); at += 6 + k
        if not re.fullmatch(r"([A-Za-z0-9_-][A-Za-z0-9_.-]*/)?[A-Za-z0-9_-][A-Za-z0-9_.-]*", name) or not re.search(r"\.(t3x|txt|bin)$", name): bad("an unexpected file in it: %r" % name)
    f = {}
    for name, z in rows: f[name] = d[at:at + z]; at += z
    if at != len(d) or len(f) != len(rows): bad("damaged")
    if rows[0][0] != "frames.txt" or "mod.txt" not in f or f.get("mod.bin", b"")[:4] != b"STSM": bad("incomplete")
    t = dict(l.split("=", 1) for l in f["mod.txt"].decode("utf8").split("\n") if "=" in l)
    if not re.fullmatch(r"[A-Za-z0-9_-]{1,40}", t.get("id", "")): bad("a mod's id has only letters, digits, _ and -")
    if n != t["id"] + ".stsmod": bad("must be called %s.stsmod" % t["id"])
    framed = {l.split(" ")[0] for l in f["frames.txt"].decode("utf8").split("\n") if l}
    loose = [x for x in f if x.startswith("cards/") and x not in framed]
    if loose: bad("card pictures with the game's own frame in them: %s" % ", ".join(loose[:5]))
    return f, t
def main(repo):
    rows, table = [], []
    for p in sorted(glob.glob(os.path.join(repo, "mods", "*.stsmod")), key=str.lower):
        f, t = read(p); d = open(p, "rb").read(); g = lambda k, n: " ".join(t.get(k, "").replace("|", "/").split())[:n]
        rows.append("mod " + "|".join([t["id"], g("name", 60) or t["id"], g("author", 60), g("version", 20), str(struct.unpack_from("<I", f["mod.bin"], 4)[0]), t.get("cards", "0"), t.get("relics", "0"), str(len(d)), hashlib.sha256(d).hexdigest(), g("about", 240)]))
        table.append("| %s | %s | %s | %s | %s |" % (g("name", 60), g("author", 60), g("version", 20), g("about", 240), "%.1f MB" % (len(d) / 1e6) if len(d) >= 1e5 else "%d KB" % max(1, round(len(d) / 1e3))))
    if not rows: sys.exit("no mods/*.stsmod in " + repo)
    with open(os.path.join(repo, "index.txt"), "wb") as o: o.write(signing.sign(("sts3ds workshop 1\n" + "".join(r + "\n" for r in rows)).encode("utf8")))
    p = os.path.join(repo, "README.md")
    if os.path.exists(p):
        s = open(p, encoding="utf8").read(); a, b = "<!-- mods -->\n", "<!-- /mods -->"
        if a in s and b in s: s = s[:s.index(a) + len(a)] + "| Mod | Author | Version | | Size |\n|---|---|---|---|---|\n" + "\n".join(table) + "\n" + s[s.index(b):]; open(p, "w", encoding="utf8", newline="\n").write(s)
    print("%d mods listed in index.txt" % len(rows))

if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[1] == "--check":
        for p in sys.argv[2:]: f, t = read(p); print("%s: fine (%s %s, %d files)" % (os.path.basename(p), t.get("name"), t.get("version"), len(f)))
    elif len(sys.argv) == 2: main(sys.argv[1])
    else: sys.exit(__doc__)
