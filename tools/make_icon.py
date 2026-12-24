"""Makes the 3DS home-menu icon (build/meta/icon.png, 48x48) from the game's desktop icon: the largest icon in the
user's SlayTheSpire.exe resources (RT_ICON), scaled down. Nothing is committed: the output is under build/, which the
Makefile's APP_ICON picks up when it exists (else devkitPro's default icon).

Usage: python -I tools/make_icon.py <SlayTheSpire.exe> <out.png> [fallback.png]
With no exe at that path it uses the fallback (the game's 32 px window icon) if given, else does nothing."""
import io, os, struct, sys
from PIL import Image

RT_ICON = 3


def rva_to_off(sections, rva):
    for va, vsize, raw, rsize in sections:
        if va <= rva < va + max(vsize, rsize):
            return rva - va + raw
    raise ValueError("rva %x outside the sections" % rva)


def icon_blobs(exe):
    d = open(exe, "rb").read()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    if d[pe:pe + 4] != b"PE\0\0":
        raise ValueError("not a PE file")
    nsec, optsize = struct.unpack_from("<H", d, pe + 6)[0], struct.unpack_from("<H", d, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", d, opt)[0]
    ddir = opt + (96 if magic == 0x10B else 112)
    res_rva, res_size = struct.unpack_from("<II", d, ddir + 2 * 8)
    if not res_rva:
        return []
    sections = []
    for i in range(nsec):
        s = opt + optsize + 40 * i
        vsize, va, rsize, raw = struct.unpack_from("<IIII", d, s + 8)
        sections.append((va, vsize, raw, rsize))
    base = rva_to_off(sections, res_rva)

    def entries(off):
        named, ids = struct.unpack_from("<HH", d, base + off + 12)
        for k in range(named + ids):
            name, to = struct.unpack_from("<II", d, base + off + 16 + 8 * k)
            yield name, to

    def leaves(to):
        if to & 0x80000000:
            for _, sub in entries(to & 0x7FFFFFFF):
                yield from leaves(sub)
        else:
            rva, size = struct.unpack_from("<II", d, base + to)
            o = rva_to_off(sections, rva)
            yield d[o:o + size]

    out = []
    for name, to in entries(0):
        if not name & 0x80000000 and name == RT_ICON:
            out.extend(leaves(to))
    return out


def blob_image(b):
    if b[:8] == b"\x89PNG\r\n\x1a\n":
        return Image.open(io.BytesIO(b)).convert("RGBA")
    w, h2 = struct.unpack_from("<ii", b, 4)                      # a DIB: wrap it as a one-image .ico for PIL
    w, h = w, h2 // 2
    ico = struct.pack("<HHH", 0, 1, 1) + struct.pack("<BBBBHHII", w & 255, h & 255, 0, 0, 1, 32, len(b), 22) + b
    return Image.open(io.BytesIO(ico)).convert("RGBA")


def main():
    exe, out = sys.argv[1], sys.argv[2]
    fallback = sys.argv[3] if len(sys.argv) > 3 else None
    src = None
    if os.path.isfile(exe):
        imgs = []
        for b in icon_blobs(exe):
            try:
                imgs.append(blob_image(b))
            except Exception:
                pass
        if imgs:
            src = max(imgs, key=lambda im: im.width * im.height)
    if src is None and fallback and os.path.isfile(fallback):
        src = Image.open(fallback).convert("RGBA")
    if src is None:
        print("icon: no game exe or fallback icon found; keeping the default")
        return
    os.makedirs(os.path.dirname(out), exist_ok=True)
    src.resize((48, 48), Image.LANCZOS).save(out)
    print("icon: %s (from %dx%d)" % (out, src.width, src.height))


if __name__ == "__main__":
    main()
