"""What a GitHub release needs for the game to update itself: sts3ds-update.cia (from `make dev=0 update`) and the signed note it looks for.
   python tools/release_update.py
What is new comes from src/net/changes.h.
Writes both into build/release. Upload them to a release marked as the latest, with the tag v<VERSION>: the note holds its address."""
import hashlib, os, re, shutil, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import signing, words
ROOT = os.path.normpath(os.path.join(HERE, "..")); AT = "https://github.com/saucekid/STS3DS/releases/download/v%s/sts3ds-update.cia"

def changes(repo):
    """the version's change log: its card in the updater has room for four lines"""
    l = "".join(re.findall(r'"([^"]*)"', open(os.path.join(repo, "src", "net", "changes.h"), encoding="utf8").read().split("CHANGES[]")[1])).split("\\n")
    if len(l) > 4 or any(len(x) > 24 for x in l): sys.exit("src/net/changes.h: at most four lines of 24 letters")
    return l

def note(cia):
    up = lambda n: n + 63 & ~63; w = lambda o: int.from_bytes(cia[o:o + 4], "little"); tmd = up(w(0)) + up(w(8)) + up(w(12))
    if cia[tmd + 0x18C:tmd + 0x194].hex() != "0004000e0b7e1000": sys.exit("that is not the code-only update")
    if int.from_bytes(cia[tmd + 0x1DC:tmd + 0x1DE], "big") != words.stamp(): sys.exit("the .cia is of another version than the Makefile's %s" % words.version())
    s = "sts3ds update 1\nversion %s\nlayout %016x\ncia %d %s %s\n" % (words.version(), words.layout(ROOT), len(cia), hashlib.sha256(cia).hexdigest(), AT % words.version())
    return signing.sign((s + "".join("note %s\n" % x for x in changes(ROOT))).encode("utf8"))

if __name__ == "__main__":
    src = os.path.join(ROOT, "sts3ds-update.cia"); out = os.path.join(ROOT, "build", "release"); d = open(src, "rb").read(); t = note(d); os.makedirs(out, exist_ok=True)
    shutil.copy(src, out); open(os.path.join(out, "sts3ds-update.txt"), "wb").write(t); print("version %s in %s:\n%s" % (words.version(), out, t.decode("utf8")[:-518]))
