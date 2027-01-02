"""The code-only update: the program without anything of Slay the Spire's, as a CIA that installs over a player's own full
game and takes the words, art and sound from it.
   python tools/make_update.py <sts3ds-update.elf> <out.elf>                     (see `make update`)
   python tools/make_update.py --check <sts3ds-update.cia> <assets> <romfs>      nothing of the game may be in it
The texts in .rodata are blanked and listed by hash, the card and relic tables locked with a key made from the game's own
files; src/update/ownwords.cpp puts them back at the start. Debug information and symbols are left out."""
import os, re, struct, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(HERE, "builder")]
import template, words

def make(elf, dst, assets, repo="."):
    was = open(elf, "rb").read(); b = bytearray(was); lits = sorted(words.texts(assets, repo), key=lambda s: (-len(s), s)); sec = {s[0]: s for s in template.sections(was)}
    _, _, _, addr, lo, size = sec[".rodata"]; hi = lo + size
    texts, holes, taken = {}, [], bytearray(len(b))
    for s in lits:
        at = was.find(s + b"\0", lo, hi)
        while at >= 0:
            if not taken[at]: holes.append((at, s)); b[at:at + len(s)] = bytes(len(s)); taken[at:at + len(s)] = b"\1" * len(s); texts[s] = 0
            at = was.find(s + b"\0", at + 1, hi)
    order = sorted(texts, key=words.fnv); texts = {s: i for i, s in enumerate(order)}; holes.sort()
    sy, tables, key, check = template.symbols(was), [], words.key(assets), 14695981039346656037
    for at, s in holes: check = words.fnv(s, check)
    for n in template.TABLES:
        hit = [v for k, v in sy.items() if re.fullmatch(r"(_ZN3stsL?\d+)?%sE?" % n, k)]
        if len(hit) != 1: sys.exit("update: table %s: %d symbols" % (n, len(hit)))
        at, n = hit[0]; va = addr + at - lo
        if not lo <= at < hi: sys.exit("update: a table outside .rodata")
        check = words.fnv(was[at:at + n], check); ks = template.keystream(key + struct.pack("<I", va), n); b[at:at + n] = bytes(x ^ y for x, y in zip(b[at:at + n], ks)); tables += [va, n]
    d = struct.pack("<8sIIIIQQ", b"STSBLANK", len(order), len(holes), len(tables) // 2, words.stamp(), words.layout(repo), check)
    d += b"".join(struct.pack("<Q", words.fnv(s)) for s in order) + b"".join(struct.pack("<I", addr + at - lo) for at, _ in holes) + struct.pack("<%dI" % len(tables), *tables) + b"".join(struct.pack("<H", texts[s]) for _, s in holes)
    at, room = sy["g_blanks"]
    if len(d) > room: sys.exit("update: g_blanks holds %d bytes, %d needed" % (room, len(d)))
    b[at:at + len(d)] = d
    off, n = struct.unpack_from("<I", b, 28)[0], struct.unpack_from("<H", b, 44)[0]; load = [p for p in (struct.unpack_from("<8I", b, off + 32 * i) for i in range(n)) if p[0] == 1]
    if [p[6] for p in load] != [5, 4, 6]: sys.exit("update: unexpected segments %s" % [p[6] for p in load])
    if not load[2][1] <= lo < load[2][1] + load[2][4]: sys.exit("update: .rodata can't be written to; meta/update.ld?")
    out, pos = bytearray(b[:52]), 0x1000; struct.pack_into("<I", out, 32, 0); struct.pack_into("<HHHH", out, 44, 3, 0, 0, 0); body = bytearray()
    for p in load: out += struct.pack("<8I", 1, pos + len(body), p[2], p[3], p[4], p[5], p[6], 0x1000); body += b[p[1]:p[1] + p[4]]; body += bytes(-len(body) % 0x1000)
    open(dst, "wb").write(bytes(out).ljust(pos, b"\0") + body)
    print("update: %d texts out of %d places (%d bytes), %d tables locked" % (len(order), len(holes), sum(len(s) for _, s in holes), len(tables) // 2))

def unpack(cia):
    """the code, decompressed, of a CIA made without encryption, and the whole file"""
    c = open(cia, "rb").read(); al = lambda v: v + 63 & ~63
    h, _, _, cert, tik, tmd, meta, size = struct.unpack_from("<IHHIIIIQ", c); at = al(al(al(al(h) + cert) + tik) + tmd); u = lambda o: struct.unpack_from("<I", c, at + o)[0] * 0x200
    if c[at + 0x100:at + 0x104] != b"NCCH": sys.exit("update: no NCCH in the CIA")
    if not 0 < u(0x1B4) <= 0x4000: sys.exit("update: its romfs has to be there, with one line in it: %d bytes" % u(0x1B4))
    if c[at + 0x18F] & 2 or c[at + 0x400 + 0x4F] & 1: sys.exit("update: it is marked as using no romfs")
    ex = at + u(0x1A0); files = {}
    for i in range(8):
        n, o, s = struct.unpack_from("<8sII", c, ex + 16 * i)
        if s: files[n.rstrip(b"\0").decode()] = c[ex + 0x200 + o:ex + 0x200 + o + s]
    d = files[".code"]
    if c[at + 0x200 + 0xD] & 1:                                          # BLZ: backwards, from the end
        ends, more = struct.unpack("<II", d[-8:]); n = len(d); o = bytearray(d + bytes(more)); src = n - (ends >> 24); stop = n - (ends & 0xFFFFFF); dst = len(o)
        while src > stop:
            src -= 1; f = o[src]
            for _ in range(8):
                if src <= stop: break
                if f & 0x80:
                    src -= 2; v = o[src] | o[src + 1] << 8; far = (v & 0xFFF) + 3
                    for _ in range((v >> 12) + 3): dst -= 1; o[dst] = o[dst + far]
                else: src -= 1; dst -= 1; o[dst] = o[src]
                f = f << 1 & 255
        d = bytes(o)
    for o in (0x400, 0x800):                                             # the exheader's and the access descriptor's: the game's own id, or a 3DS passes the update over
        if struct.unpack_from("<Q", c, at + o)[0] >> 32 != 0x00040000: sys.exit("update: its exheader names %016x, not the game" % struct.unpack_from("<Q", c, at + o)[0])
    files[".code"] = d; return files, c

def check(cia, assets, romfs, repo="."):
    files, whole = unpack(cia); code = files[".code"]; texts = words.texts(assets, repo, "*")
    eights = {code[i:i + 8] for i in range(len(code) - 7)}
    left = sorted((t for t in texts if len(t) >= 8 and t[:8] in eights and t in code), key=len, reverse=True)
    # any 24 bytes in a row of any file of romfs (taken every 4096 bytes), for art and sound
    grams = {}
    for d, _, fs in os.walk(romfs):
        for f in fs:
            p = os.path.join(d, f); s = open(p, "rb").read()
            for i in range(0, len(s) - 24, 4096):
                g = s[i:i + 24]
                if len(set(g)) > 8: grams[g] = p
    art = {p for blob in (code, whole) for i in range(len(blob) - 24) if (p := grams.get(blob[i:i + 24]))}
    print("check: %s, %d KB, holds %s; %d game texts of 8+ letters looked for, %d found; %d pieces of romfs looked for, %d found" % (os.path.basename(cia), len(whole) >> 10, ", ".join("%s %d KB" % (n, len(s) >> 10) for n, s in files.items()), len(texts), len(left), len(grams), len(art)))
    for t in left: print("   text:", t[:100].decode("utf8", "replace"))
    for p in sorted(art): print("   file:", p, [g for g, q in grams.items() if q == p and g in code])
    return left, art

if __name__ == "__main__":
    if len(sys.argv) == 5 and sys.argv[1] == "--check": check(*sys.argv[2:])
    elif len(sys.argv) == 4: make(*sys.argv[1:])
    else: sys.exit(__doc__)
