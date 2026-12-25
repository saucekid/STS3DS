"""The README's logo (docs/sts3ds-logo.gif): "STS3DS" in the title logo's gold, thick letters turning one after the other,
the game's blue flame burning on the T (TitleScreen's LogoFlame wisps over it) and a gleam crossing once a loop, on a
transparent ground.

usage: python tools/make_readme_logo.py <game assets> <out.gif>
"""
import math
import os
import random
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import spine_pose as sp  # noqa: E402
from make_banner import run_on  # noqa: E402

WIDTH, FPS, LOOP = 560, 20, 3.0      # shown at 400 in the README
W, H, FOOT, TALL = 1640, 700, 620, 300   # the drawing, over twice the GIF's size; the letters' foot and height
DEPTH, TURN, INK = 44, 26, (44, 20, 6)


def letters(assets, logo):
    """Each letter as a picture in the title logo's own paint: the S is "Slay"'s, cut out whole. The logo has no capital T, 3
    or D: those are the game's font, filled with the paint of the logo's letters."""
    a = np.asarray(logo, "f4")
    hard = Image.fromarray((((a[..., 3] > 150) & (a[..., :3].max(axis=2) > 120)) * 255).astype("u1")).filter(ImageFilter.MedianFilter(5))
    warm = Image.fromarray(np.where(a[..., 0] >= a[..., 2], np.asarray(hard), 0).astype("u1"))
    paint = Image.fromarray(run_on(logo, warm).astype("u1"))
    font = ImageFont.truetype(os.path.join(assets, "font/Kreon-Bold.ttf"), 440)
    m = hard.copy()                                  # the S: the shape that holds the logo's leftmost point
    ys, xs = np.nonzero(np.asarray(m)[:, :S_BOX])
    at = int(xs.argmin())
    ImageDraw.floodfill(m, (int(xs[at]), int(ys[at])), 77)
    ess = m.point(lambda v: 255 if v == 77 else 0)
    sx0, sy0, sx1, sy1 = ess.getbbox()
    done = []
    for i, ch in enumerate("STS3DS"):
        if ch == "S":
            m, col = ess.crop((sx0, sy0, sx1, sy1)), paint.crop((sx0, sy0, sx1, sy1))
        else:
            m = Image.new("L", (600, 700))
            ImageDraw.Draw(m).text((60, 40), ch, font=font, fill=255)
            m = m.filter(ImageFilter.GaussianBlur(5)).point(lambda v: 255 if v > 118 else 0)    # its corners rounded
            m = m.crop(m.getbbox())
            col = paint.crop(PATCH[ch])
        tall = TALL * (1.06 if ch == "S" else .96)
        size = (round(m.width * tall / m.height), round(tall))
        m, col = m.resize(size, Image.LANCZOS), np.asarray(col.resize(size, Image.BICUBIC), "f4").copy()
        m = m.filter(ImageFilter.GaussianBlur(2.2)).point(lambda v: max(0, min(255, (v - 96) * 4)))
        if ch != "S":                                # the paler stroke the logo's letters have along their edges
            lit = ImageChops.subtract(m, ImageChops.offset(m.filter(ImageFilter.GaussianBlur(3)), 6, 7))
            col += (np.array([255, 246, 140]) - col) * np.asarray(lit, "f4")[..., None] / 255 * .6
        pic = Image.fromarray(col.astype("u1")).convert("RGBA")
        pic.putalpha(m)
        pad = Image.new("RGBA", (pic.width + 24, pic.height + 24))
        pad.paste(pic, (12, 12))
        done.append(pad.rotate([3, -2, -4, 4, -2, 4][i], Image.BICUBIC, expand=True))
    return done


S_BOX = 120
# where in the logo the others' paint is from: on "Slay"'s and "Spire"'s first letters
PATCH = {"T": (72, 62, 192, 202), "3": (165, 285, 285, 425), "D": (80, 62, 205, 205)}


def standing(face, yaw, inked):
    """A letter turned by yaw about its upright: its thickness as slices, dark at the back, its face last."""
    w = max(2, round(face.width * math.cos(yaw)))
    m = face.getchannel("A").resize((w, face.height), Image.BILINEAR)
    reach = DEPTH + 14
    out = Image.new("RGBA", (w + 2 * reach, face.height + 2 * reach))
    n = 16
    at = lambda k: (reach + round((k / n - .5) * DEPTH * -math.sin(yaw) * 2), reach + round((1 - k / n) * 9))
    if inked:
        ink, fat = Image.new("RGBA", m.size, INK + (255,)), Image.new("L", out.size)
        for k in (0, n // 2, n):
            fat.paste(255, at(k), m)
        fat = fat.filter(ImageFilter.MaxFilter(11)).filter(ImageFilter.GaussianBlur(1.5))
        out.paste(INK + (255,), (0, 0), fat)
        out.putalpha(fat)
    for k in range(n):
        t = k / n * (.75 + .25 * math.cos(yaw * 2))
        side = Image.new("RGBA", m.size, tuple(round(p + (q - p) * t) for p, q in zip((104, 42, 4), (214, 118, 14))) + (255,))
        side.putalpha(m)
        out.alpha_composite(side, at(k))
    out.alpha_composite(face.resize((w, face.height), Image.BICUBIC), at(n))
    return out, reach


def main():
    assets, out = sys.argv[1:3]
    logo = Image.open(os.path.join(assets, "images/ui/title_logo/eng.png")).convert("RGBA")
    px = np.asarray(logo, "f4")                      # the flame: the logo's one cold shape
    hard = (px[..., 3] > 150) & (px[..., :3].max(axis=2) > 120)
    ys, xs = np.nonzero(hard & ((px[..., 2] > px[..., 0]) | (px[..., :3].min(axis=2) > 200)))
    keep = (xs > 370) & (xs < 440) & (ys > 220) & (ys < 330)
    fl = logo.crop((xs[keep].min() - 3, ys[keep].min() - 3, xs[keep].max() + 4, ys[keep].max() + 4))
    fl = fl.resize((round(fl.width * 2.2), round(fl.height * 2.2)), Image.LANCZOS)
    flame = np.asarray(fl, "f4") / 255
    flame[..., 3] = np.clip((flame[..., 3] - .5) * 4, 0, 1)
    flame[..., :3] *= flame[..., 3:]
    faces = letters(assets, logo)
    gap = -14
    x = (W - sum(f.width + gap for f in faces) + gap) / 2
    mid = []
    for f in faces:
        mid.append(x + f.width / 2)
        x += f.width + gap
    slant = np.arange(W)[None, :] + .5 * np.arange(H)[:, None]

    def burning(turn):   # the flame about its foot: taller and shorter, its tips swaying most; whole turns, so it loops
        h, w = flame.shape[:2]
        up = 1 + .10 * np.sin(5 * turn) + .06 * np.sin(8 * turn + 1)
        res, X = np.zeros((h + 34, w + 40, 4), "f4"), np.arange(w + 40) - 20.0
        for y in range(h + 34):
            far = (h + 33 - y) / up                                      # from the foot
            row = h - 1 - far
            if row < 0:
                continue
            k = far / h
            src = X - (15 * k ** 2 * np.sin(4 * turn - 3 * k) + 6 * k * np.sin(7 * turn - 6 * k + 2))
            r0 = int(row)
            line = flame[r0] * (1 - (row - r0)) + flame[min(h - 1, r0 + 1)] * (row - r0)
            for c in range(4):
                res[y, :, c] = np.interp(src, np.arange(w), line[:, c], 0, 0)
        return res

    pages = sp.parse_atlas(os.path.join(assets, "vfx/vfx.atlas"))
    wisps = [sp.region_image(pages, os.path.join(assets, "vfx"), "buffVFX%d" % i)[0].convert("RGBA") for i in (1, 2, 3)]
    R, count = random.Random(7), int(LOOP * 14)
    parts = [(i / 14, R.randrange(3), R.uniform(-26, 26), R.uniform(-14, 14), R.uniform(50, 110), R.uniform(.8, 1.2), R.random())
             for i in range(count)]

    frames = []
    for f in range(int(LOOP * FPS)):
        turn = 2 * math.pi * f / (LOOP * FPS)
        im, face = Image.new("RGBA", (W, H)), Image.new("L", (W, H))
        stood = []
        for i, g in enumerate(faces):
            yaw, lift = math.radians(TURN) * math.sin(turn - i * .55), 7 * math.sin(turn - i * .55 + 1)
            stood.append((i, g, yaw, FOOT - g.height - round(lift)))
        for inked in (True, False):                  # every letter's dark edge lies behind every letter
            for i, g, yaw, y in stood:
                s, reach = standing(g, yaw, inked)
                im.alpha_composite(s, (round(mid[i] - s.width / 2), y - reach))
        rgb, al = np.asarray(im.convert("RGB"), "f4").copy(), np.asarray(im.getchannel("A"), "f4").copy() / 255
        warm = np.clip((rgb[..., 0] - 200) / 40, 0, 1)
        rgb *= al[..., None]                                             # premultiplied, for the additive wisps
        band = np.exp(-((slant - (-200 + 2300 * f / (LOOP * FPS))) / 46) ** 2) * warm * al
        rgb += (np.array([255, 252, 215]) - rgb) * (band * .75)[..., None]
        b = burning(turn)
        fx, fy = round(mid[1]), stood[1][3] + 24                         # the T's top
        cut = (slice(fy - b.shape[0], fy), slice(fx - b.shape[1] // 2, fx - b.shape[1] // 2 + b.shape[1]))
        rgb[cut] = rgb[cut] * (1 - b[..., 3:]) + b[..., :3] * 255
        al[cut] = al[cut] * (1 - b[..., 3]) + b[..., 3]
        for born, k, ox, vx, vy, d, red in parts:
            u = (f / FPS - born) % LOOP
            if u >= d:
                continue
            left = d - u
            alpha, z = (left, left * 2) if left < .5 else (u, 1) if u < .5 else (.5, 1)
            w = wisps[k]
            s = np.asarray(w.resize((max(1, int(w.width * z * 1.3)), max(1, int(w.height * z * 1.3))), Image.BILINEAR), "f4")
            h_, w_ = s.shape[:2]
            x0, y0 = int(fx + ox + vx * u - w_ / 2), int(fy - 40 - vy * u - h_ / 2)
            if y0 < 0 or x0 < 0:
                continue
            t = s[..., 3] / 255 * alpha
            rgb[y0:y0 + h_, x0:x0 + w_] += s[..., :3] * np.array([red, 1, 1]) * t[..., None]
            al[y0:y0 + h_, x0:x0 + w_] = 1 - (1 - al[y0:y0 + h_, x0:x0 + w_]) * (1 - t)
        frames.append(Image.fromarray(np.dstack([np.clip(rgb, 0, 255), al * 255]).astype("u1"), "RGBa").convert("RGBA"))
    boxes = np.array([im.getchannel("A").point(lambda v: 255 if v > 127 else 0).getbbox() for im in frames])
    box = (*(boxes[:, :2].min(axis=0) - 2), *(boxes[:, 2:].max(axis=0) + 2))
    size = (WIDTH, round((box[3] - box[1]) * WIDTH / (box[2] - box[0])))
    frames = [im.crop(box).resize(size, Image.LANCZOS) for im in frames]

    # one palette for every frame, so the letters don't shimmer; index 255 is clear
    sheet = Image.new("RGB", (size[0], size[1] * 4), INK)
    for i in range(4):
        sheet.paste(frames[i * len(frames) // 4], (0, i * size[1]), frames[i * len(frames) // 4])
    pal = sheet.quantize(255, Image.MEDIANCUT, dither=Image.NONE)
    done = []
    for im in frames:
        flat = Image.new("RGB", size, INK)
        flat.paste(im.convert("RGB"))
        q = flat.quantize(palette=pal, dither=Image.NONE)
        q.paste(255, mask=im.getchannel("A").point(lambda v: 255 if v < 128 else 0))
        done.append(q)
    done[0].save(out, save_all=True, append_images=done[1:], duration=round(1000 / FPS), loop=0, transparency=255, disposal=2,
                 optimize=False)
    print("%s: %d x %d, %d frames, %d KB" % (out, *size, len(done), os.path.getsize(out) // 1024))


if __name__ == "__main__":
    main()
