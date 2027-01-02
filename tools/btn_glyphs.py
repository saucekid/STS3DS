# The button prompts' icons, drawn as one set at the size they are shown (14 px; SELECT / START's capsule 32 x 14): the
# New 3DS's buttons with its colours, the shapes supersampled, the letters set on the pixel grid with 2 px stems. Every
# icon has the same dark rim, a lit upper edge, a shaded lower one, and white letters over a dark drop.
from PIL import Image, ImageChops, ImageDraw

S = 16                                                     # samples a pixel
RIM, WHITE = (18, 20, 26), (255, 255, 255, 255)
RED, YELLOW, BLUE, GREEN, GREY, DARK, LIT = (212, 44, 52), (226, 156, 8), (38, 108, 214), (30, 150, 72), (112, 118, 128), (74, 79, 88), (244, 240, 226)
L6 = {"A": (".####.", "##..##", "##..##", "######", "##..##", "##..##", "##..##"),
      "B": ("#####.", "##..##", "##..##", "#####.", "##..##", "##..##", "#####."),
      "X": ("##..##", "##..##", ".####.", "..##..", ".####.", "##..##", "##..##"),
      "Y": ("##..##", "##..##", "##..##", ".####.", "..##..", "..##..", "..##.."),
      "L": ("##....", "##....", "##....", "##....", "##....", "##....", "######"),
      "R": ("#####.", "##..##", "##..##", "#####.", "####..", "##.##.", "##..##"),
      "SE": ("###.###", "#...#..", "###.##.", "..#.#..", "###.###")}

def mix(a, b, t): return tuple(round(x + (y - x) * t) for x, y in zip(a, b))

def mask(w, h, draw):                                      # draw(d, s) on a w x h canvas s samples a pixel
    m = Image.new("L", (w * S, h * S), 0); draw(ImageDraw.Draw(m)); return m

def body(w, h, shape, col):
    """shape(d, inset): the outline, inset by so many pixels. The rim, then the cap with its lit and shaded edges."""
    im = Image.new("RGBA", (w * S, h * S), RIM + (0,))
    im.paste(RIM + (255,), (0, 0), mask(w, h, lambda d: shape(d, 0)))
    cap = mask(w, h, lambda d: shape(d, 1))
    fill = Image.new("RGBA", im.size); fd = ImageDraw.Draw(fill)
    for y in range(h * S): fd.line((0, y, w * S, y), fill=mix(mix(col, (255, 255, 255), 0.14), mix(col, (0, 0, 0), 0.16), y / (h * S)) + (255,))
    im.paste(fill, (0, 0), cap)
    up, dn = ImageChops.offset(cap, 0, S), ImageChops.offset(cap, 0, -S)      # the edge pixels: cap less itself moved
    im.paste(mix(col, (255, 255, 255), 0.42) + (255,), (0, 0), ImageChops.subtract(cap, up))
    im.paste(mix(col, (0, 0, 0), 0.38) + (255,), (0, 0), ImageChops.subtract(cap, dn))
    return shrink(im, w, h)

def shrink(im, w, h):                                      # by area, the colour weighted by its alpha (no dark or light fringe)
    r, g, b, a = im.split(); out = [ImageChops.multiply(c, a).resize((w, h), Image.BOX) for c in (r, g, b)]; a = a.resize((w, h), Image.BOX)
    res = Image.new("RGBA", (w, h)); p = res.load(); ap = a.load(); cp = [c.load() for c in out]
    for y in range(h):
        for x in range(w):
            k = ap[x, y]; p[x, y] = tuple(min(255, round(c[x, y] * 255 / k)) for c in cp) + (k,) if k else (0, 0, 0, 0)
    return res

def letters(im, key, x0, y0, col):
    px = im.load(); dark = mix(col, (0, 0, 0), 0.62) + (255,); rows = L6[key]
    for c, dy in ((dark, 1), (WHITE, 0)):
        for j, r in enumerate(rows):
            for i, ch in enumerate(r):
                if ch == "#": px[x0 + i, y0 + j + dy] = c
    return im

def disc(d, i): d.ellipse((i * S, i * S, (14 - i) * S - 1, (14 - i) * S - 1), fill=255)
def pill(d, i): d.rounded_rectangle((i * S, i * S, (32 - i) * S - 1, (14 - i) * S - 1), (7 - i) * S, fill=255)

def shoulder(left):                                        # the shell's corner: its outer top corner round, the rest nearly square
    def f(d, i):
        box = (i * S, (1 + i) * S, (14 - i) * S - 1, (13 - i) * S - 1)
        d.rounded_rectangle(box, max(1, 2 - i) * S, fill=255)
        r = (7 - i) * S; x0, y0, x1, y1 = box
        cx = x0 if left else x1 - r
        d.rectangle((cx, y0, cx + r, y0 + r), fill=0)
        d.pieslice((x0, y0, x0 + 2 * r, y0 + 2 * r) if left else (x1 - 2 * r, y0, x1, y0 + 2 * r), 180 if left else 270, 270 if left else 360, fill=255)
    return f

def dpad(lit):
    def f(d, i):
        for b in ((4, 0, 10, 14), (0, 4, 14, 10)): d.rounded_rectangle(((b[0] + i) * S, (b[1] + i) * S, (b[2] - i) * S - 1, (b[3] - i) * S - 1), (1.5 - i) * S if i < 1 else S // 2, fill=255)
    im = body(14, 14, f, DARK); px = im.load()
    arms = {"u": (5, 1, 9, 5), "d": (5, 9, 9, 13), "l": (1, 5, 5, 9), "r": (9, 5, 13, 9)}
    for k in lit:
        x0, y0, x1, y1 = arms[k]
        for y in range(y0, y1):
            for x in range(x0, x1): px[x, y] = (LIT if y < y1 - 1 else mix(LIT, (0, 0, 0), 0.24)) + (px[x, y][3],)
    return im

def build():
    out = {}
    for k, col in (("A", RED), ("B", YELLOW), ("X", BLUE), ("Y", GREEN)): out["btn_" + k.lower()] = letters(body(14, 14, disc, col), k, 4, 3, col)
    out["btn_lb"] = letters(body(14, 14, shoulder(True), GREY), "L", 4, 3, GREY)
    out["btn_rb"] = letters(body(14, 14, shoulder(False), GREY), "R", 4, 3, GREY)
    out["btn_lr"], out["btn_ud"] = dpad("lr"), dpad("ud")
    out["btn_select"] = body(32, 14, pill, GREY)            # the word is drawn on it in the game
    out["btn_selsmall"] = letters(body(14, 14, disc, GREY), "SE", 3, 4, GREY)   # SELECT where a round button's icon stands
    return out

def big(font):
    """The same buttons at twice the size (28 px; the capsule 48 x 20) for Input Settings' top screen, their letters in `font`."""
    global S
    from PIL import ImageFont
    def word(im, t, size, col, dx=0):
        k = 8; w, h = im.size; m = Image.new("L", (w * k, h * k), 0)
        ImageDraw.Draw(m).text((w * k / 2 + dx * k, h * k / 2), t, font=ImageFont.truetype(font, size * k), fill=255, anchor="mm"); m = m.resize((w, h), Image.BOX)
        b = m.getbbox(); m = ImageChops.offset(m, 0, round((h - b[1] - b[3]) / 2))            # its ink in the middle
        im.alpha_composite(Image.merge("RGBA", [Image.new("L", (w, h), c) for c in mix(col, (0, 0, 0), 0.62)] + [ImageChops.offset(m, 0, 1)]))
        im.alpha_composite(Image.merge("RGBA", [Image.new("L", (w, h), 255)] * 3 + [m])); return im
    def twice(w, h, shape, col):
        global shrink
        one = shrink; shrink = lambda im, w, h: one(im, w * 2, h * 2)
        try: return body(w, h, shape, col)
        finally: shrink = one
    out = {}
    for k, col in (("A", RED), ("B", YELLOW), ("X", BLUE), ("Y", GREEN)): out["big_" + k.lower()] = word(twice(14, 14, disc, col), k, 20, col)
    for k, left in (("L", True), ("R", False), ("ZL", True), ("ZR", False)): out["big_" + k.lower()] = word(twice(14, 14, shoulder(left), GREY), k, 18 if len(k) == 1 else 15, GREY)
    def cap(d, i): d.rounded_rectangle((i * S, i * S, (24 - i) * S - 1, (10 - i) * S - 1), (5 - i) * S, fill=255)
    for k in ("SELECT", "START"): out["big_" + k.lower()] = word(twice(24, 10, cap, GREY), k, 11, GREY)
    def pad(d, i):
        for b in ((4, 0, 10, 14), (0, 4, 14, 10)): d.rounded_rectangle(((b[0] + i) * S, (b[1] + i) * S, (b[2] - i) * S - 1, (b[3] - i) * S - 1), 1.2 * S, fill=255)
    out["big_pad"] = twice(14, 14, pad, DARK)
    return out

if __name__ == "__main__":                                 # a look at the set: python tools/btn_glyphs.py out.png
    import sys
    o = Image.new("RGB", (1500, 300), (34, 46, 54)); x = 8
    for im in build().values():
        q = im.resize((im.width * 8, im.height * 8), 0); o.paste(q, (x, 8), q); o.paste(im, (x, 200), im); x += q.width + 12
    o.save(sys.argv[1])
