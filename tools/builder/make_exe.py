"""Packs the builder into dist: one STS3DS-Builder.exe that needs nothing installed.
   python tools/builder/make_exe.py <sts3ds.elf built with make dev=0>
Needs `pip install -r tools/builder/requirements.txt`, devkitPro's tools, makerom, bannertool and pycgfx (the same ones
the Makefile uses). The elf must come from the same generated files that are in this folder (src/content/*.gen.cpp and
src/ui/sprites.gen.h). The exe holds the port's own code and free tools only: template.py takes the game's words out."""
import glob, os, shutil, subprocess, sys
import imageio_ffmpeg
HERE = os.path.dirname(os.path.abspath(__file__)); REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE); import template
LOCAL = os.path.join(os.environ["LOCALAPPDATA"], "Programs"); DKP = os.environ.get("DEVKITPRO_WIN", "C:/devkitPro")
PYCGFX = os.environ.get("PYCGFX", os.path.join(REPO, "..", "HM", "local", "pycgfx"))
TOOLS = ["pack_proto.py", "bake_fonts.py", "lang_text.py", "lang/labels.json", "btn_glyphs.py", "spine_pose.py", "make_icon.py", "make_banner.py", "banner_cgfx.py", "gen_cards.py", "gen_relics.py", "words.py", "frames.py", "builder/jar_tables.py", "builder/template.py"]

NOTICE = """STS3DS Builder bundles these programs, unchanged:
tex3ds, 3dsxtool, smdhtool   devkitPro   GPL-3.0          https://github.com/devkitPro/tex3ds  https://github.com/devkitPro/3dstools
makerom                      3DSGuy      MIT              https://github.com/3DSGuy/Project_CTR
bannertool                   carstene1ns MIT              https://github.com/carstene1ns/3ds-bannertool
ffmpeg                       FFmpeg      GPL-3.0          https://ffmpeg.org  (build from https://github.com/imageio/imageio-binaries)
pycgfx                       Floogle     MIT              licence in the pycgfx folder
Python, NumPy, Pillow, gltflib, PyInstaller: their own licences.
It holds no files from Slay the Spire, which is (c) Mega Crit.
"""

def icon(path):
    """a gold spire on the window's dark ground"""
    from PIL import Image, ImageDraw
    im = Image.new("RGBA", (1024, 1024)); d = ImageDraw.Draw(im); gold, ink = (239, 200, 81), (29, 26, 34)
    d.rounded_rectangle((16, 16, 1008, 1008), 210, fill=ink)
    d.polygon([(512, 110), (640, 560), (700, 880), (324, 880), (384, 560)], fill=gold)
    d.polygon([(250, 470), (318, 700), (340, 880), (170, 880), (196, 700)], fill=gold); d.polygon([(774, 470), (828, 700), (854, 880), (684, 880), (706, 700)], fill=gold)
    d.polygon([(512, 640), (570, 740), (570, 880), (454, 880), (454, 740)], fill=ink)
    im.resize((256, 256), Image.LANCZOS).save(path, sizes=[(n, n) for n in (16, 24, 32, 48, 64, 128, 256)])

def main(elf):
    kit, out = os.path.join(REPO, "build", "kit"), os.path.join(REPO, "build", "dist")
    shutil.rmtree(kit, ignore_errors=True); os.makedirs(os.path.join(kit, "bin")); [os.makedirs(os.path.join(kit, "tools", d)) for d in ("builder", "lang")]
    for f in [DKP + "/tools/bin/%s.exe" % t for t in ("tex3ds", "3dsxtool", "smdhtool")] + [LOCAL + "/makerom/makerom.exe", LOCAL + "/bannertool/bannertool.exe"]: shutil.copy(f, os.path.join(kit, "bin"))
    shutil.copy(imageio_ffmpeg.get_ffmpeg_exe(), os.path.join(kit, "bin", "ffmpeg.exe"))
    for t in TOOLS: shutil.copy(os.path.join(REPO, "tools", t), os.path.join(kit, "tools", t))
    sys.path.insert(0, os.path.join(REPO, "tools")); import words
    open(os.path.join(kit, "tools", "version.txt"), "w").write(words.version())       # the builder has no Makefile to read it from
    shutil.copytree(PYCGFX, os.path.join(kit, "pycgfx"), ignore=shutil.ignore_patterns("__pycache__", "Pipfile*", ".git*"))
    shutil.copy(os.path.join(REPO, "meta", "sts3ds.rsf"), kit); open(os.path.join(kit, "NOTICE.txt"), "w").write(NOTICE)
    slim = os.path.join(REPO, "build", "slim.elf")                       # without the debug information
    subprocess.check_call([DKP + "/devkitARM/bin/arm-none-eabi-strip.exe", "-g", "-o", slim, elf])
    template.make(slim, REPO, os.path.join(kit, "sts3ds.template"))
    icon(os.path.join(kit, "builder.ico"))
    # what the bundled scripts import: PyInstaller can't see it, as they travel as files
    hidden = ["PIL.Image", "PIL.ImageFilter", "PIL.ImageDraw", "PIL.ImageFont", "PIL.ImageChops", "PIL.ImageOps", "PIL.ImageEnhance", "numpy", "gltflib", "runpy", "wave", "html", "colorsys", "fractions",
              "struct", "base64", "random", "itertools", "argparse", "concurrent.futures", "collections", "json", "hashlib", "zlib", "io", "math", "abc", "enum", "typing", "dataclasses"]
    args = [sys.executable, "-m", "PyInstaller", "--noconfirm", "--onefile", "--windowed", "--icon", os.path.join(kit, "builder.ico"), "--name", "STS3DS-Builder", "--distpath", out, "--workpath", os.path.join(REPO, "build", "pyi"), "--specpath", os.path.join(REPO, "build", "pyi")]
    for h in hidden: args += ["--hidden-import", h]
    for e in sorted(os.listdir(kit)): args += ["--add-data", "%s;%s" % (os.path.join(kit, e), e if os.path.isdir(os.path.join(kit, e)) else ".")]
    subprocess.check_call(args + [os.path.join(HERE, "builder.py")])
    exe = os.path.join(out, "STS3DS-Builder.exe"); print("%s  %.1f MB" % (exe, os.path.getsize(exe) / 1e6))

if __name__ == "__main__":
    if len(sys.argv) != 2: sys.exit(__doc__)
    main(sys.argv[1])
