"""The README's logo (docs/sts3ds-logo.gif): the game's title logo with a "3DS" painted to match and its blue flame
burning (TitleScreen's LogoFlame wisps, and the flame itself swaying), a gleam crossing the gold once a loop, on a
transparent ground.

usage: python tools/make_readme_logo.py <game assets> <out.gif>
"""
import os
import random
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import spine_pose as sp  # noqa: E402

WIDTH, FPS, LOOP = 480, 20, 3.0      # shown at 320 in the README


def three(assets):
    """"3DS" in the logo's yellow-orange, each letter a little off its line as the logo's are, and its dark edge."""
    s = 3
    big = ImageFont.truetype(os.path.join(assets, "font/Kreon-Bold.ttf"), 150 * s)
    m, x = Image.new("L", (330 * s, 170 * s)), 0
    for i, ch in enumerate("3DS"):
        g = Image.new("L", (150 * s, 190 * s))
        ImageDraw.Draw(g).text((20 * s, 10 * s), ch, font=big, fill=255)
        g = g.rotate([5, -2, -5][i], Image.BICUBIC, center=(60 * s, 90 * s))
        m.paste(255, (int(x - 8 * s), [-12, -20, -13][i] * s), g)
        x += big.getlength(ch) + 2 * s
    m = m.resize((330, 170), Image.LANCZOS)
    n = Image.fromarray((np.random.default_rng(4).random((14, 20)) * 255).astype("u1")).resize((330, 170), Image.BICUBIC)
    k = np.clip(.25 + .55 * np.linspace(0, 1, 170)[:, None] + (np.asarray(n, "f4") / 255 - .5) * .9, 0, 1)[..., None]
    col = np.array([255, 232, 40]) * (1 - k) + np.array([255, 158, 12]) * k
    lit = ImageChops.subtract(m, ImageChops.offset(m.filter(ImageFilter.GaussianBlur(1.5)), 3, 4))
    col += (np.array([255, 246, 150]) - col) * np.asarray(lit, "f4")[..., None] / 255 * .7
    face = Image.fromarray(col.astype("u1")).convert("RGBA")
    face.putalpha(m)
    edge = Image.new("RGBA", m.size, (28, 30, 36, 255))
    edge.putalpha(m.filter(ImageFilter.MaxFilter(9)).filter(ImageFilter.GaussianBlur(1)))
    return face, edge


def main():
    assets, out = sys.argv[1:3]
    logo = Image.open(os.path.join(assets, "images/ui/title_logo/eng.png")).convert("RGBA")
    base = Image.new("RGBA", (680, 660))
    # a GIF's pixels are clear or solid: the logo's soft shadow becomes the solid dark edge "3DS" has
    px = np.asarray(logo, "f4")
    hard = (px[..., 3] > 150) & (px[..., :3].max(axis=2) > 120)
    cold = hard & (px[..., 2] > px[..., 0])
    ys, xs = np.nonzero(cold | (hard & (px[..., :3].min(axis=2) > 200)))      # the flame, its white heart too
    keep = (xs > 370) & (xs < 440) & (ys > 220) & (ys < 330)
    fx0, fx1, fy0, fy1 = xs[keep].min() - 3, xs[keep].max() + 4, ys[keep].min() - 3, ys[keep].max() + 4
    flame = px[fy0:fy1, fx0:fx1] / 255
    flame[..., 3] = np.where(flame[..., 3] > .59, flame[..., 3], 0)
    flame[..., :3] *= flame[..., 3:]
    gold = hard.copy()
    gold[fy0:fy1, fx0:fx1] = False
    gold = Image.fromarray((gold * 255).astype("u1"))
    grown = gold.filter(ImageFilter.MaxFilter(9)).filter(ImageFilter.GaussianBlur(1))
    ink = Image.new("RGBA", logo.size, (28, 30, 36, 255))
    for d in ((2, 4), (4, 8)):
        ink.putalpha(grown)
        base.alpha_composite(ink, d)
    letters = logo.copy()
    letters.putalpha(ImageChops.multiply(logo.getchannel("A"), gold.filter(ImageFilter.MaxFilter(3))))
    base.alpha_composite(letters)
    face, edge = three(assets)
    for im, d in ((edge, (2, 6)), (edge, (5, 10)), (face, (0, 0))):
        base.alpha_composite(im, (301 + d[0], 450 + d[1]))

    shine = np.zeros((base.height, base.width), "f4")                    # where the gleam shows: the gold
    shine[:logo.height, :logo.width] = np.asarray(gold, "f4") / 255
    fa = np.asarray(face.getchannel("A"), "f4") / 255
    shine[450:450 + fa.shape[0], 301:301 + fa.shape[1]] = np.maximum(shine[450:450 + fa.shape[0], 301:301 + fa.shape[1]], fa)
    slant = np.arange(base.width)[None, :] + .5 * np.arange(base.height)[:, None]

    def burning(turn):   # the flame about its foot: taller and shorter, its tips swaying most; whole turns, so it loops
        h, w = flame.shape[:2]
        up = 1 + .10 * np.sin(5 * turn) + .06 * np.sin(8 * turn + 1)
        out, X = np.zeros((h + 24, w + 24, 4), "f4"), np.arange(w + 24) - 12.0
        for y in range(h + 24):
            far = (h + 23 - y) / up                                      # from the foot
            row = h - 1 - far
            if row < 0:
                continue
            k = far / h
            src = X - (9 * k ** 2 * np.sin(4 * turn - 3 * k) + 4 * k * np.sin(7 * turn - 6 * k + 2))
            r0 = int(row)
            line = flame[r0] * (1 - (row - r0)) + flame[min(h - 1, r0 + 1)] * (row - r0)
            for c in range(4):
                out[y, :, c] = np.interp(src, np.arange(w), line[:, c], 0, 0)
        return out

    pages = sp.parse_atlas(os.path.join(assets, "vfx/vfx.atlas"))
    wisps = [sp.region_image(pages, os.path.join(assets, "vfx"), "buffVFX%d" % i)[0].convert("RGBA") for i in (1, 2, 3)]
    R, count = random.Random(7), int(LOOP * 20)
    parts = [(i / 20, R.randrange(3), R.uniform(10, 30), R.uniform(230, 240), R.uniform(-10, 10), R.uniform(30, 70),
              R.uniform(1, 1.5), R.random()) for i in range(count)]

    frames, box = [], base.getbbox()
    size = (WIDTH, round((box[3] - box[1]) * WIDTH / (box[2] - box[0])))
    for f in range(int(LOOP * FPS)):
        rgb, al = np.asarray(base.convert("RGB"), "f4").copy(), np.asarray(base.getchannel("A"), "f4").copy() / 255
        rgb *= al[..., None]                                             # premultiplied, for the additive wisps
        turn = 2 * np.pi * f / (LOOP * FPS)
        band = np.exp(-((slant - (-250 + 1500 * f / (LOOP * FPS))) / 38) ** 2) * shine * al
        rgb += (np.array([255, 252, 215]) - rgb) * (band * .75)[..., None]
        fl = burning(turn)
        cut = (slice(fy1 - fl.shape[0], fy1), slice(fx0 - 12, fx0 - 12 + fl.shape[1]))
        rgb[cut] = rgb[cut] * (1 - fl[..., 3:]) + fl[..., :3] * 255
        al[cut] = al[cut] * (1 - fl[..., 3]) + fl[..., 3]
        for born, k, ox, oy, vx, vy, d, red in parts:
            u = (f / FPS - born) % LOOP
            if u >= d:
                continue
            left = d - u
            alpha, z = (left, left * 2) if left < .5 else (u, 1) if u < .5 else (.5, 1)
            im = wisps[k]
            w, h = max(1, int(im.width * z)), max(1, int(im.height * z))
            s = np.asarray(im.resize((w, h), Image.BILINEAR), "f4")
            x = int(340 + 30 + ox + vx * u + im.width / 2 - w / 2)
            y = int(275 + 14 + 260 - oy - vy * u - im.height / 2 - h / 2)
            t = s[..., 3] / 255 * alpha
            rgb[y:y + h, x:x + w] += s[..., :3] * np.array([red, 1, 1]) * t[..., None]
            al[y:y + h, x:x + w] = 1 - (1 - al[y:y + h, x:x + w]) * (1 - t)
        im = Image.fromarray(np.dstack([np.clip(rgb, 0, 255), al * 255]).astype("u1"), "RGBa").convert("RGBA")
        frames.append(im.crop(box).resize(size, Image.LANCZOS))

    # one palette for every frame, so the letters don't shimmer; index 255 is clear
    sheet = Image.new("RGB", (size[0], size[1] * 4), (28, 30, 36))
    for i in range(4):
        sheet.paste(frames[i * len(frames) // 4], (0, i * size[1]), frames[i * len(frames) // 4])
    pal = sheet.quantize(255, Image.MEDIANCUT, dither=Image.NONE)
    done = []
    for im in frames:
        flat = Image.new("RGB", size, (28, 30, 36))
        flat.paste(im.convert("RGB"))
        q = flat.quantize(palette=pal, dither=Image.NONE)
        q.paste(255, mask=im.getchannel("A").point(lambda v: 255 if v < 128 else 0))
        done.append(q)
    done[0].save(out, save_all=True, append_images=done[1:], duration=round(1000 / FPS), loop=0, transparency=255, disposal=2,
                 optimize=False)
    print("%s: %d x %d, %d frames, %d KB" % (out, *size, len(done), os.path.getsize(out) // 1024))


if __name__ == "__main__":
    main()
