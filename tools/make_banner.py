"""HOME Menu banner from the user's own copy of the game, built locally (never committed, never shipped).

  <out>/logo.png      the logo: the game's title logo, cropped
  <out>/banner.gltf   the 3D banner (for pycgfx -> CGFX): the logo's letters cut out and extruded, swaying on a 5 s
                      loop, and its blue flame as the logo's own flame, burning, and the title screen's wisps rising from it
  <out>/banner.png    a flat 256 x 128 fallback, for bannertool without pycgfx
  <out>/banner.wav    3 s of the title music

Framed for the HOME Menu banner camera (pycgfx banner-camera.gltf: eye at y 1, z 44.8, 30 degree vertical FOV).
Kept to the layout known to load on the console (see BR3DS): one opaque material with one 256 x 256 texture, rigid
meshes on top-level nodes, each with its own track, no skinning, no mesh-less nodes, under 512 KB as CGFX.

usage: python tools/make_banner.py <game assets> <out dir>
"""
import base64
import glob
import io
import json
import math
import os
import shutil
import subprocess
import sys
import wave

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import spine_pose as sp  # noqa: E402

HEIGHT, CENTRE_Y = 14.0, 0.5     # the logo's height and middle: the HOME Menu's bars leave lines 40 to 212 of 240
DEPTH = 2.2                      # thickness of the letters
SWAY, BOB, PERIOD, LENGTH = 24, 0.25, 5.0, 10.0
TEX = 256


def load_logo(assets):   # with a little room round it
    logo = Image.open(os.path.join(assets, "images/ui/title_logo/eng.png")).convert("RGBA")
    out = Image.new("RGBA", (logo.width + 40, logo.height + 40))
    out.alpha_composite(logo, (20, 20))
    return out


def load_wisps(assets):   # LogoFlame's three
    pages = sp.parse_atlas(os.path.join(assets, "vfx/vfx.atlas"))
    return [sp.region_image(pages, os.path.join(assets, "vfx"), "buffVFX%d" % i)[0].convert("RGBA") for i in (1, 2, 3)]


# ---- outlines of a mask, as polygons
def contours(f):
    """Marching squares at 0.5 on f (rows down): closed loops of (x, y), the inside on one constant side."""
    f = np.pad(f, 1)
    nxt = {}
    H, W = f.shape
    lerp = lambda a, b: (0.5 - a) / (b - a)
    on = f > 0.5
    busy = np.argwhere((on[:-1, :-1].astype(int) + on[1:, :-1] + on[:-1, 1:] + on[1:, 1:]) % 4 != 0)
    # segments by corner bits tl 1, tr 2, br 4, bl 8: (from edge, to edge), inside on the right
    SEG = {1: ["TL"], 2: ["RT"], 3: ["RL"], 4: ["BR"], 5: ["TR", "BL"], 6: ["BT"], 7: ["BL"], 8: ["LB"], 9: ["TB"],
           10: ["RB", "LT"], 11: ["RB"], 12: ["LR"], 13: ["TR"], 14: ["LT"]}
    for y, x in busy:
        a, b, c, d = f[y, x], f[y, x + 1], f[y + 1, x + 1], f[y + 1, x]
        pt = {"T": lambda: (x + lerp(a, b), y), "B": lambda: (x + lerp(d, c), y + 1), "L": lambda: (x, y + lerp(a, d)),
              "R": lambda: (x + 1, y + lerp(b, c))}
        key = {"T": (x, y, 0), "B": (x, y + 1, 0), "L": (x, y, 1), "R": (x + 1, y, 1)}
        for e0, e1 in SEG[(a > .5) | (b > .5) << 1 | (c > .5) << 2 | (d > .5) << 3]:
            nxt[key[e0]] = (key[e1], pt[e0]())
    loops = []
    while nxt:
        k0 = k = next(iter(nxt))
        loop = []
        while k in nxt:
            k2, p = nxt.pop(k)
            loop.append((p[0] - 1, p[1] - 1))
            k = k2
        if k == k0 and len(loop) > 3:
            loops.append(np.array(loop, float))
    return loops


def simplify(p, eps):   # Douglas-Peucker on a closed loop
    def dp(a, b):
        if b - a < 2:
            return []
        s, e = p[a], p[b % len(p)]
        q, d = p[a + 1:b], e - s
        n = math.hypot(*d)
        dist = np.abs(d[0] * (q[:, 1] - s[1]) - d[1] * (q[:, 0] - s[0])) / n if n > 1e-9 else np.hypot(*(q - s).T)
        i = int(dist.argmax())
        if dist[i] <= eps:
            return []
        i += a + 1
        return dp(a, i) + [i] + dp(i, b)
    far = int(np.hypot(*(p - p[0]).T).argmax())
    return p[[0] + dp(0, far) + [far] + dp(far, len(p))]


def area(p):
    q = np.roll(p, -1, 0)
    return float((p[:, 0] * q[:, 1] - q[:, 0] * p[:, 1]).sum() / 2)


def inside(pt, p):
    a, b = p, np.roll(p, -1, 0)
    c = (a[:, 1] > pt[1]) != (b[:, 1] > pt[1])
    a, b = a[c], b[c]
    return bool((pt[0] < (b[:, 0] - a[:, 0]) * (pt[1] - a[:, 1]) / (b[:, 1] - a[:, 1]) + a[:, 0]).sum() % 2)


def crosses(p, q, A, B):   # segment p-q against segments A-B (proper crossings)
    s = lambda o, d, r: d[0] * (r[..., 1] - o[1]) - d[1] * (r[..., 0] - o[0])
    d = q - p
    a, b = s(p, d, A), s(p, d, B)
    e = B - A
    c1 = e[:, 0] * (p[1] - A[:, 1]) - e[:, 1] * (p[0] - A[:, 0])
    c2 = e[:, 0] * (q[1] - A[:, 1]) - e[:, 1] * (q[0] - A[:, 0])
    return bool(((a * b < -1e-12) & (c1 * c2 < -1e-12)).any())


def triangulate(outer, holes):
    """Ear clipping, each hole joined to the outline by a bridge. Returns the points and the triangles (outline's turn)."""
    pts = [tuple(q) for q in outer]
    order = list(range(len(pts)))
    for h in sorted(holes, key=lambda h: -h[:, 0].max()):
        base = len(pts)
        pts += [tuple(q) for q in h]
        P = np.array(pts)
        cur = P[order]
        A = np.vstack([cur, h] + holes)
        B = np.vstack([np.roll(cur, -1, 0), np.roll(h, -1, 0)] + [np.roll(o, -1, 0) for o in holes])
        i = int(h[:, 0].argmax())
        for j in np.hypot(*(cur - h[i]).T).argsort():
            if not crosses(h[i], cur[j], A, B):
                break
        ring = [base + (i + n) % len(h) for n in range(len(h))]
        order = order[:j + 1] + ring + [ring[0], order[j]] + order[j + 1:]
    P = np.array(pts)
    sign = 1 if area(outer) > 0 else -1
    turn = lambda a, b, c: sign * ((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]))
    tris, i, stuck = [], 0, 0
    while len(order) > 3:
        n = len(order)
        ia, ib, ic = order[i % n], order[(i + 1) % n], order[(i + 2) % n]
        a, b, c = P[ia], P[ib], P[ic]
        ok = turn(a, b, c) > 1e-9
        if ok:
            q = P[order]
            side = lambda u, v: sign * ((v[0] - u[0]) * (q[:, 1] - u[1]) - (v[1] - u[1]) * (q[:, 0] - u[0]))
            hit = (side(a, b) >= -1e-9) & (side(b, c) >= -1e-9) & (side(c, a) >= -1e-9)
            same = lambda u: (np.abs(q - u) < 1e-9).all(axis=1)
            ok = not (hit & ~same(a) & ~same(b) & ~same(c)).any()
        if ok or stuck > 2 * n:   # a flat or doubled corner left over: dropped
            if ok:
                tris.append((ia, ib, ic))
            order.pop((i + 1) % n)
            stuck = 0
        else:
            i += 1
            stuck += 1
        i %= len(order)
    tris.append(tuple(order))
    return P, tris


def shapes(mask, step, eps, smallest):
    """The mask's parts as (outline, holes), in the mask's pixels, sampled every `step` pixels."""
    w, h = mask.width // step, mask.height // step
    f = np.asarray(mask.filter(ImageFilter.GaussianBlur(step * .6)).resize((w, h), Image.BOX), "f4") / 255
    loops = [(q + .5) * step for q in contours(f)]
    loops = [q for q in (simplify(q, eps) for q in loops) if len(q) > 2 and abs(area(q)) > smallest]
    lead = max(loops, key=lambda q: abs(area(q)))
    s = math.copysign(1, area(lead))
    outer = [q for q in loops if area(q) * s > 0]
    out = [(q, []) for q in outer]
    for q in loops:
        if area(q) * s < 0:
            own = [o for o in out if inside(q[0], o[0])]
            if own:
                min(own, key=lambda o: abs(area(o[0])))[1].append(q)
    return out


def run_on(logo, face):
    """The logo's colours, run on past the edges of `face` (its letters) by up to some 30 pixels."""
    rgb = np.asarray(logo, "f4")[..., :3]
    known = (np.asarray(face.filter(ImageFilter.MinFilter(5))) > 0) & (rgb.max(axis=2) > 185)      # (not its dark flecks)
    im = Image.fromarray(np.where(known[..., None], rgb, 0).astype("u1"))
    w = Image.fromarray((known * 255).astype("u1"))
    acc = np.where(known[..., None], rgb, 0)
    for r in (1, 2, 4, 8, 16):
        bw = np.asarray(w.filter(ImageFilter.GaussianBlur(r)), "f4")[..., None] / 255
        fill = np.asarray(im.filter(ImageFilter.GaussianBlur(r)), "f4") / np.maximum(bw, 1e-3)
        new = ~known & (bw[..., 0] > (.12 if r < 16 else .04))
        acc[new] = np.clip(fill[new], 0, 255)
        known |= new
    return acc


# ---- the model
def build(logo, wisps):
    """The meshes as (name, where its node stands, positions, normals, uvs, triangles), and the texture."""
    a = np.asarray(logo, "f4")
    lum = a[..., :3].max(axis=2)
    face = Image.fromarray((((a[..., 3] > 150) & (lum > 120)) * 255).astype("u1"))
    face = face.filter(ImageFilter.MedianFilter(5))
    letters = shapes(face, 2, 0.7, 60)

    def cold(outer):   # the blue flame is the one cold shape (and its sparks)
        m = Image.new("L", logo.size)
        ImageDraw.Draw(m).polygon([tuple(q) for q in outer], fill=1)
        c = a[..., :3][(np.asarray(m) > 0) & (a[..., 3] > 150)].mean(axis=0)
        return c[2] > c[0]

    flame = [s for s in letters if cold(s[0])]
    letters = [s for s in letters if not cold(s[0])]
    box = face.getbbox()
    size = max(box[2] - box[0], box[3] - box[1])
    scale = HEIGHT / (box[3] - box[1])
    cx, cy = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2

    # the texture: the logo's colours, run on past the letters' edges, with the side colours in an empty corner
    acc = run_on(logo, face)
    tex = Image.new("RGB", (size, size))
    tex.paste(Image.fromarray(acc.astype("u1")).crop((box[0], box[1], box[0] + size, box[1] + size)), (0, 0))
    tex = tex.resize((TEX, TEX), Image.LANCZOS)
    blobs = []                                       # the wisps in its free corner, each cut out along its blue
    for n, im in enumerate(wisps):
        c = np.asarray(im, "f4")
        blue = Image.fromarray((((c[..., 3] > 150) & (c[..., :3].max(axis=2) > 120)) * 255).astype("u1"))
        spot = (142 + n * 36, TEX - 34)
        ground = Image.new("RGBA", (im.width + 4, im.height + 4), (72, 160, 204, 255))
        solid = im.copy()
        solid.putalpha(blue)
        ground.alpha_composite(solid, (2, 2))
        tex.paste(ground.convert("RGB"), (spot[0] - 2, spot[1] - 2))
        big = Image.new("L", (im.width * 8 + 32, im.height * 8 + 32))
        big.paste(blue.resize((im.width * 8, im.height * 8), Image.BICUBIC), (16, 16))
        outer = max(shapes(big, 4, 2.0, 60), key=lambda s: abs(area(s[0])))[0] / 8 - 2
        blobs.append((outer, spot, im.width, im.height))
    d = ImageDraw.Draw(tex)
    ramps = {"gold": ((92, 38, 4), (236, 150, 20)), "flame": ((6, 74, 110), (90, 226, 240))}
    at = {}
    for n, (name, (lo, hi)) in enumerate(ramps.items()):   # each a strip from shaded to lit
        y = TEX - 10 - n * 12
        at[name] = y + 3
        for x in range(66):
            t = min(1, max(0, (x - 1) / 63))
            d.line((x, y - 1, x, y + 8), fill=tuple(round(p + (q - p) * t) for p, q in zip(lo, hi)))
    uv_of = lambda name, t: ((1.5 + 62 * min(1, max(0, t))) / TEX, (at[name] + .5) / TEX)

    P, N, U, I, at0 = [], [], [], [], [cx, cy]
    put = lambda q, z: ((q[0] - at0[0]) * scale, (at0[1] - q[1]) * scale, z)

    def add(p, n, uv):
        P.append(p), N.append(n), U.append(uv)
        return len(P) - 1

    def extrude(parts, z1, z0, name, front, closed):   # front: a point's place in the texture
        for outer, holes in parts:
            pts, tris = triangulate(outer, holes)
            faces = [(z1, 1)] + ([(z0, -1)] if closed else [])
            for z, nz in faces:
                ids = [add(put(q, z), (0, 0, nz), front(q) if nz > 0 else uv_of(name, .15)) for q in pts]
                for t in tris:
                    e = np.array([P[ids[k]][:2] for k in t])
                    I.extend(ids[k] for k in (t if (area(e) > 0) == (nz > 0) else t[::-1]))
            for loop in [outer] + holes:
                nx = np.roll(loop, -1, 0) - loop
                out = np.stack([nx[:, 1], -nx[:, 0]], 1) * math.copysign(1, area(outer))   # away from the solid
                out /= np.maximum(1e-9, np.hypot(*out.T))[:, None]
                near = out + np.roll(out, 1, 0)
                near /= np.maximum(1e-9, np.hypot(*near.T))[:, None]
                ids = []
                for q, m in zip(loop, near):
                    n3, uv = (m[0], -m[1], 0), uv_of(name, .5 - .5 * m[1] - .15 * m[0])   # lit from above
                    ids.append((add(put(q, z1), n3, uv), add(put(q, z0), n3, uv)))
                for k in range(len(ids)):
                    (a1, a0), (b1, b0) = ids[k], ids[(k + 1) % len(ids)]
                    pa, pb, pc = (np.array(P[v]) for v in (a1, a0, b1))
                    good = np.dot(np.cross(pb - pa, pc - pa), [out[k][0], -out[k][1], 0]) > 0
                    I.extend((a1, a0, b1, b1, a0, b0) if good else (a1, b1, a0, b1, b0, a0))

    meshes = []

    def done(name, where):
        meshes.append((name, where, np.array(P, "f4"), np.array(N, "f4"), np.array(U, "f4"), np.array(I)))
        for v in (P, N, U, I):
            v.clear()

    extrude(letters, DEPTH / 2, -DEPTH / 2, "gold", lambda q: ((q[0] - box[0]) / size, (q[1] - box[1]) / size), True)
    done("logo", (0, CENTRE_Y))
    # The flame, where the logo's stands, each part about its foot (FLAMES says how it burns) and its own thin slab, no two
    # at one depth: the logo's own flame, more of it rising out behind, and the title screen's wisps (LogoFlame)
    pts = np.vstack([s[0] for s in flame])
    foot = np.array([float(pts[:, 0].min() + pts[:, 0].max()) / 2, float(pts[:, 1].max())])
    at0[:] = foot
    where = ((at0[0] - cx) * scale, CENTRE_Y - (at0[1] - cy) * scale)
    for k, (name, art, *_) in enumerate(FLAMES):
        if art < 0:
            flip = -1 if name.endswith("1") else 1
            back = lambda q, f=flip: ((foot[0] + f * (q[0] - foot[0]) - box[0]) / size, (q[1] - box[1]) / size)
            parts = [(np.stack([foot[0] + flip * (o[:, 0] - foot[0]), o[:, 1]], 1), []) for o, _ in flame]
        else:
            outer, spot, w, h = blobs[art]
            back = lambda q, s=spot, w=w, h=h: ((s[0] + q[0] - foot[0] + w / 2) / TEX, (s[1] + q[1] - foot[1] + h) / TEX)
            parts = [(outer - [w / 2, h] + foot, [])]
        z = -.5 + 1.1 * k / len(FLAMES)
        extrude(parts, z + .3, z - .05, "flame", back, True)
        done(name, where)
    return meshes, tex


# the flame's parts, back to front: name, art (-1 the logo's flame, else a wisp), size, turns of its life in a loop, where in
# it it starts, how far it rises (in flame heights), its sway
FLAMES = [("wisp%d" % i, i % 3, 1.15, 5 + i % 2, i / 5, 1.25, .30) for i in range(5)] + \
         [("rise%d" % i, -1, 1.12, 8, i / 3, .5, .16) for i in range(3)] + [("flame", -1, 1.2, 0, 0, 0, 0)]


def burn(part, T, high):   # one part's (across, up, x, y) over the loop
    name, _, size, turns, start, rise, sway = part
    if not turns:          # the flame itself stays: tall and thin against low and wide, in whole turns so the loop closes
        wave_ = lambda n, p: np.sin(2 * math.pi * n * T / LENGTH + p)
        e = .10 * wave_(9, 0) + .07 * wave_(16, 1)
        return size * (1 - .7 * e), size * (1 + e), .03 * high * wave_(7, 0), 0 * T
    u = (T / LENGTH * turns + start) % 1
    lean = sway * high * u * np.sin(2 * math.pi * (u + start * 2))
    if name.startswith("wisp"):                                           # out of the flame, up, and away to nothing
        k = np.clip(np.minimum(u / .15, (1 - u) / .5), 0, 1)
        return .02 + size * k, .02 + size * k, lean, high * (.35 + rise * u)
    k = np.sin(np.pi * np.minimum(1, u ** .62)) ** .8                     # full at a third of its life
    return .02 + size * k * (1 - .4 * u), .02 + size * k * (.85 + .4 * u), lean, high * rise * u ** 1.4


def write_gltf(path, meshes, tex):
    buf, views, accs = bytearray(), [], []

    def acc(arr, kind, ctype=5126, target=None, minmax=False):
        while len(buf) % 4:
            buf.append(0)
        v = {"buffer": 0, "byteOffset": len(buf), "byteLength": arr.nbytes}
        if target:
            v["target"] = target
        buf.extend(arr.tobytes())
        views.append(v)
        c = {"bufferView": len(views) - 1, "componentType": ctype, "count": len(arr), "type": kind}
        if minmax:
            c["min"], c["max"] = np.atleast_1d(arr.min(axis=0)).tolist(), np.atleast_1d(arr.max(axis=0)).tolist()
        accs.append(c)
        return len(accs) - 1

    T = np.round(np.arange(0, LENGTH + .001, .05), 4).astype("f4")
    ph, turn = 2 * math.pi * T / PERIOD, 2 * math.pi * T / LENGTH
    sway = np.radians(SWAY) * np.sin(ph)
    zero, one = np.zeros_like(sway), np.ones_like(sway)
    ti = acc(T, "SCALAR", minmax=True)
    rot = acc(np.stack([zero, np.sin(sway / 2), zero, np.cos(sway / 2)], 1).astype("f4"), "VEC4")
    tall = {p[0]: p for p in FLAMES}
    high = max(float(np.ptp(m[2][:, 1])) for m in meshes if m[0] == "flame")
    nodes, gl, samplers, channels = [], [], [], []
    for k, (name, (x, y), P, N, U, I) in enumerate(meshes):
        assert len(P) < 65536
        gl.append({"name": name, "primitives": [{
            "attributes": {"POSITION": acc(P, "VEC3", target=34962, minmax=True), "NORMAL": acc(N, "VEC3", target=34962),
                           "TEXCOORD_0": acc(U, "VEC2", target=34962)},
            "indices": acc(I.astype("u2"), "SCALAR", 5123, target=34963), "material": 0}]})
        nodes.append({"mesh": k, "name": name, "translation": [x, y, 0]})
        if name in tall:
            sx, sy, dx, dy = burn(tall[name], T, high)
            nodes[-1]["scale"] = [1.02, 0.98, 1]             # not 1: pycgfx would flag the bone's scale as fixed
            grow, x, y = np.stack([sx, sy, one], 1), x + dx, y + dy
        else:
            grow = np.stack([one, one, one], 1)
        # The HOME Menu spins every banner one turn in 10 s about the vertical through the origin: the places are turned
        # back here with the sway, the meshes' own y angles by banner_cgfx.py
        a = sway + turn
        move = np.stack([x * np.cos(a), y + BOB * np.sin(2 * ph), -x * np.sin(a)], 1).astype("f4")
        for path_, out in (("translation", acc(move, "VEC3")), ("rotation", rot), ("scale", acc(grow.astype("f4"), "VEC3"))):
            if path_ == "scale" and name not in tall:
                continue
            samplers.append({"input": ti, "output": out, "interpolation": "LINEAR"})
            channels.append({"sampler": len(samplers) - 1, "target": {"node": k, "path": path_}})
    png = io.BytesIO()
    tex.save(png, "PNG", optimize=True)
    b64 = lambda b: base64.b64encode(bytes(b)).decode()
    anim = {"name": "Sway", "samplers": samplers, "channels": channels}
    doc = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": list(range(len(nodes)))}], "nodes": nodes, "meshes": gl,
           "materials": [{"name": "logo", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0,
                                                                   "roughnessFactor": 1}, "doubleSided": False}],
           "textures": [{"source": 0}], "images": [{"name": "logo", "uri": "data:image/png;base64," + b64(png.getvalue())}],
           "samplers": [], "accessors": accs, "bufferViews": views, "animations": [anim],
           "buffers": [{"byteLength": len(buf), "uri": "data:application/octet-stream;base64," + b64(buf)}]}
    with open(path, "w") as f:
        json.dump(doc, f)


# ---- the sound: the title music's fullest 3 s, faded
def find_ffmpeg():
    exe = os.environ.get("FFMPEG") or shutil.which("ffmpeg")
    if exe:
        return exe
    user = os.environ.get("USERNAME") or os.path.basename(os.environ.get("HOME", "").rstrip("/"))   # devkitPro's shell
    hits = glob.glob(os.path.join("C:/Users", user, "AppData/Local/Microsoft/WinGet/Packages/*FFmpeg*/*/bin/ffmpeg.exe"))
    return sorted(hits)[-1] if hits else None


def make_sound(music, wav):
    exe, rate, pcm = find_ffmpeg(), 32000, None
    if exe and os.path.isfile(music):
        r = subprocess.run([exe, "-v", "error", "-i", music, "-f", "s16le", "-ac", "2", "-ar", str(rate), "-"], capture_output=True)
        pcm = np.frombuffer(r.stdout, "<i2").reshape(-1, 2).astype("f4") if r.returncode == 0 else None
    if pcm is None or len(pcm) < 3 * rate:
        print("banner: WARNING no sound (ffmpeg or the title music not found; set FFMPEG)")
        pcm = np.zeros((rate // 2, 2), "f4")
    else:
        e = np.add.reduceat((pcm ** 2).sum(axis=1), np.arange(0, len(pcm), rate // 4))
        at = int(np.convolve(e, np.ones(12), "valid").argmax()) * (rate // 4)
        pcm = pcm[at:at + 3 * rate].copy()
        k = np.arange(len(pcm)) / rate
        pcm *= (np.minimum(1, k / .15) * np.minimum(1, (len(pcm) / rate - k) / .7))[:, None]
        pcm *= min(12, 29000 / max(1, np.abs(pcm).max()))
    with wave.open(wav, "wb") as w:
        w.setnchannels(2), w.setsampwidth(2), w.setframerate(rate)
        w.writeframes(pcm.astype("<i2").tobytes())


def main():
    assets, out = sys.argv[1:3]
    os.makedirs(out, exist_ok=True)
    logo = load_logo(assets)
    logo.crop(logo.getbbox()).save(os.path.join(out, "logo.png"))
    flat = Image.new("RGBA", (256, 128), (24, 34, 42, 255))
    small = logo.crop(logo.getbbox())
    small.thumbnail((240, 122), Image.LANCZOS)
    flat.alpha_composite(small, ((256 - small.width) // 2, (128 - small.height) // 2))
    flat.convert("RGB").save(os.path.join(out, "banner.png"))
    meshes, tex = build(logo, load_wisps(assets))
    tex.save(os.path.join(out, "banner-texture.png"))
    write_gltf(os.path.join(out, "banner.gltf"), meshes, tex)
    make_sound(os.path.join(assets, "audio/music/STS_MenuTheme_NewMix_v1.ogg"), os.path.join(out, "banner.wav"))
    print("banner: " + ", ".join("%s %d triangles" % (m[0], len(m[5]) // 3) for m in meshes))


if __name__ == "__main__":
    main()
