"""romfs/frames.bin: the game's card backs, frames, banners and cost orbs, each as a sheet of a card's two sizes. Mods from the
workshop hold only their own pictures; src/net/workshop.cpp lays them between these as it puts a mod on the SD card.
   python tools/frames.py <assets> <romfs> [tmp]
count, {name (28 bytes), offset, size}, the tex3ds files."""
import os, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pack_proto as pp
from PIL import Image

TYPES, TIERS = ("attack", "skill", "power"), ("common", "uncommon", "rare")
SHADES, ORBS = ("red", "green", "blue", "purple", "gray", "black"), ("red", "green", "blue", "purple", "colorless")
NAMES = ["bg_%s_%s" % (t, s) for t in TYPES for s in SHADES] + ["frame_%s_%s" % (t, r) for t in TYPES for r in TIERS] + ["banner_" + r for r in TIERS] + ["card_%s_orb" % c for c in ORBS]
SIZES = ((84, 109), (175, 227))

def layer(canvas):
    """a 512x512 canvas as compose_card crops it, at both sizes. The alpha is steepened (card_size) once all of them lie together."""
    im = canvas.crop((78, 20, 428, 474)); return [pp.bleed(im.resize(s, Image.LANCZOS)) for s in SIZES]
def sheet(ims, base):
    """writes <base>.t3x; the same sizes always get the same places in it"""
    fs = []
    for i, im in enumerate(ims): im.save("%s_%d.png" % (base, i)); fs.append("%s_%d.png" % (os.path.basename(base), i))
    with open(base + ".t3s", "w") as f: f.write("--atlas -f rgba -z auto\n" + "\n".join(fs) + "\n")
    return [pp.TEX3DS, "-i", os.path.abspath(base + ".t3s"), "-o", os.path.abspath(base + ".t3x")]

def write(assets, romfs, tmp=os.path.join("build", "frames")):
    os.makedirs(tmp, exist_ok=True); cu = os.path.join(assets, "cardui"); pages = pp.sp.parse_atlas(os.path.join(cu, "cardui.atlas")); run, files = [], []
    names = [n for n in NAMES if any("512/" + n in g["regions"] for g in pages)]      # curses are always skills: no black attack or power
    for n in names:
        run.append(subprocess.Popen(sheet(layer(pp.canvas_layer(pages, cu, "512/" + n)), os.path.join(tmp, n)), cwd=tmp, stdout=subprocess.PIPE, stderr=subprocess.STDOUT))
        if len(run) == 6 or n == names[-1]:
            for p in run:
                t = p.communicate()[0]
                if p.returncode: sys.exit("frames: tex3ds: " + t.decode("utf8", "replace"))
            run = []
    for n in names: files.append(open(os.path.join(tmp, n + ".t3x"), "rb").read())
    at = 4 + 36 * len(names); head = struct.pack("<I", len(names))
    for n, d in zip(names, files): head += struct.pack("<28sII", n.encode(), at, len(d)); at += len(d)
    with open(os.path.join(romfs, "frames.bin"), "wb") as f: f.write(head + b"".join(files))
    print("frames: %d pieces, %d KB" % (len(names), at >> 10))

if __name__ == "__main__":
    if len(sys.argv) < 3: sys.exit(__doc__)
    write(*sys.argv[1:])
