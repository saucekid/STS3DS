"""Bakes the game's fonts (sts-assets/font) into bitmap fonts at the exact pixel sizes the 3DS screens draw them, so
text is never scaled on the GPU (scaled TrueType text loses its thin strokes at 3DS sizes).
   used by tools/pack_proto.py: bake(assets, build_dir, romfs_gfx_dir)
Per font: one image (build/proto/font_<name>.png) holding every glyph twice, its fill and a dilated outline, both
white (the 3DS tints them), and romfs/gfx/fonts.bin with the metrics. Order and names must match src/ui/font.h.
Output is derived from the game's fonts: git-ignored, never published."""
import os, struct
from PIL import Image, ImageDraw, ImageFont, ImageFilter

# (name, file, pixel size, outline px). Which face the game uses where: helpers/FontHelper (Kreon Regular for
# descriptions and most labels, Kreon Bold for titles, energy, block and damage numbers, 04b03 for power amounts,
# FeDPrm27C for banners).
FONTS = [
    ("tiny", "04b03.ttf", 8, 1),          # power amounts, small counters (the game's powerAmountFont face)
    ("small", "Kreon-Bold.ttf", 11, 1),   # HP numbers, card names in hand, labels
    ("body", "Kreon-Regular.ttf", 12, 1), # descriptions
    ("bold", "Kreon-Bold.ttf", 14, 1),    # titles, buttons, top bar
    ("big", "Kreon-Bold.ttf", 19, 2),     # energy, damage numbers, intents
    ("banner", "FeDPrm27C.otf", 28, 2),   # turn banners, victory
    ("card", "Kreon-Regular.ttf", 9, 0),  # hand card text (cardDescFont_N's face; no ring: the game uses a soft shadow)
    ("title9", "Kreon-Bold.ttf", 9, 1),   # long card names on hand-size cards, where 11 px would have to be squeezed
    ("quote", "ZillaSlab-RegularItalic.otf", 10, 1),  # flavour text (SRV_quoteFont's face): the relic popup
    ("reg", "Kreon-Regular.ttf", 15, 1),  # buttonLabelFont / topPanelAmountFont / damageNumberFont's face: menus, save slots (their borders: a faint ring)
    ("label", "Kreon-Regular.ttf", 18, 1),  # losePowerFont / charTitleFont's face at the menu's size: titles
    ("desc", "Kreon-Regular.ttf", 11, 1),   # charDescFont's face a size under the body: the Compendium panels' descriptions
]
FIRST, LAST = 32, 255
# The sheet's slots: ASCII, Latin-1 at 160-255, and in the unused 127-159 the other Latin letters the game's names
# use (the credits). Strings stay UTF-8; src/ui/font.cpp's slotOf maps code points here (keep its table in step).
EXTRA = {128 + i: c for i, c in enumerate("\u011f\u0131\u0142\u0141\u015f\u015e\u0130\u011e\u0161\u010d\u017e\u0107\u0144\u015b\u017c\u0105\u0119\u0160\u010c\u017d\u0158\u0159\u0151\u0171")}
def char_of(code):
    if code < 127 or code >= 160: return chr(code)
    return EXTRA.get(code)
EXT_FONTS = {"small", "body", "bold", "reg"}   # the text faces names are drawn in; the rest stay ASCII (sheet room)

def bake_one(path, size, outline, ext=True):
    ft = ImageFont.truetype(path, size)
    asc, desc = ft.getmetrics()
    pad = outline + 1
    glyphs = []
    for code in range(FIRST, LAST + 1):
        ch = char_of(code)
        if ch is not None and code > 126 and not ext: ch = None
        if ch is None: glyphs.append((None, None, 0, 0, 0)); continue
        adv = ft.getlength(ch)
        bb = ft.getbbox(ch)                   # relative to the pen at the line's top-left (anchor "la")
        if bb[2] <= bb[0] or bb[3] <= bb[1]:  # space and friends
            glyphs.append((None, None, 0, 0, adv)); continue
        w, h = bb[2] - bb[0] + 2 * pad, bb[3] - bb[1] + 2 * pad
        fill = Image.new("L", (w, h), 0)
        ImageDraw.Draw(fill).text((pad - bb[0], pad - bb[1]), ch, font=ft, fill=255)
        ring = fill
        for _ in range(outline): ring = ring.filter(ImageFilter.MaxFilter(3))
        glyphs.append((fill, ring, bb[0] - pad, bb[1] - pad, adv))
    # shelf-pack fill and outline cells side by side
    W = 256
    x = y = 1; row = 0; place = []
    for g in glyphs:
        if g[0] is None: place.append(None); continue
        w, h = g[0].size
        if x + 2 * w + 2 > W: x = 1; y += row + 1; row = 0
        place.append((x, y)); x += 2 * w + 2; row = max(row, h)
    H = y + row + 1
    img = Image.new("RGBA", (W, H), (255, 255, 255, 0))
    white = Image.new("RGBA", (64, 64), (255, 255, 255, 255))
    recs = []
    for g, p in zip(glyphs, place):
        fill, ring, xo, yo, adv = g
        if fill is None: recs.append((0, 0, 0, 0, 0, 0, 0, 0, round(adv * 64))); continue
        w, h = fill.size
        for k, m in enumerate((fill, ring)):
            img.paste(Image.new("RGBA", (w, h), (255, 255, 255, 255)), (p[0] + k * (w + 1), p[1]), m)
        recs.append((p[0], p[1], p[0] + w + 1, p[1], w, h, xo, yo, round(adv * 64)))
    return img, asc, desc, recs

def bake(assets, build, gfx_out):
    """returns the image names, in order, for the fonts sheet"""
    out = [b"STF1", struct.pack("<H", len(FONTS))]
    names = []
    for name, f, size, outline in FONTS:
        img, asc, desc, recs = bake_one(os.path.join(assets, "font", f), size, outline, name in EXT_FONTS)
        png = "font_%s" % name
        img.save(os.path.join(build, png + ".png")); names.append(png)
        out.append(struct.pack("<hhhhH", asc, desc, img.width, img.height, len(recs)))
        for r in recs: out.append(struct.pack("<hhhhhhhhh", *r))
    open(os.path.join(gfx_out, "fonts.bin"), "wb").write(b"".join(out))
    return names
