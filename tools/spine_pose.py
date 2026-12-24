"""Host rasteriser for poses computed by src/spine (through build/host/spine_dump.exe), plus atlas helpers.
   python -I tools/spine_pose.py <skeleton dir> <out.png> [scale] [animation] [time]
The pose itself (bones, IK / transform / path constraints, timelines) is src/spine's; this only draws its triangles
(premultiplied alpha, additive slots) so previews show what the 3DS will draw."""
import json, math, os, re, sys
import numpy as np
from PIL import Image

def parse_atlas(path):
    pages, cur, region = [], None, None
    for raw in open(path, encoding="utf8").read().splitlines():
        line = raw.strip()
        if not line:
            cur = None; continue
        if cur is None:
            cur = {"file": line, "regions": {}}; region = None; pages.append(cur); continue
        if ":" not in line:
            region = {"name": line}; cur["regions"][line] = region; continue
        k, v = [s.strip() for s in line.split(":", 1)]
        if region is None:
            cur[k] = v; continue
        if k in ("xy", "size", "orig", "offset"): region[k] = tuple(int(x) for x in v.split(","))
        elif k == "rotate": region[k] = v == "true"
    return pages

def region_image(pages, base, name):
    for p in pages:
        r = p["regions"].get(name)
        if r:
            img = Image.open(os.path.join(base, p["file"])).convert("RGBA")
            x, y = r["xy"]; w, h = r["size"]
            if r.get("rotate"):
                # libGDX stores a rotated region turned 90 degrees counter-clockwise (the mesh UV mapping src/spine
                # checks against the game's runtime): turn it back clockwise.
                crop = img.crop((x, y, x + h, y + w)).transpose(Image.ROTATE_270)
            else:
                crop = img.crop((x, y, x + w, y + h))
            return crop, r
    raise KeyError(name)

def draw_tri_pma(canvas, tex, P, UV, tint, ox, oy, sc, additive=False):
    """premultiplied-alpha triangle: tex and canvas are premultiplied; tint is straight (r, g, b, a)"""
    (x0, y0), (x1, y1), (x2, y2) = [((p[0] - ox) * sc, (oy - p[1]) * sc) for p in P]
    minx, maxx = int(max(0, math.floor(min(x0, x1, x2)))), int(min(canvas.shape[1] - 1, math.ceil(max(x0, x1, x2))))
    miny, maxy = int(max(0, math.floor(min(y0, y1, y2)))), int(min(canvas.shape[0] - 1, math.ceil(max(y0, y1, y2))))
    if maxx < minx or maxy < miny: return
    den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
    if abs(den) < 1e-9: return
    xs, ys = np.meshgrid(np.arange(minx, maxx + 1) + 0.5, np.arange(miny, maxy + 1) + 0.5)
    l0 = ((y1 - y2) * (xs - x2) + (x2 - x1) * (ys - y2)) / den
    l1 = ((y2 - y0) * (xs - x2) + (x0 - x2) * (ys - y2)) / den
    l2 = 1 - l0 - l1
    inside = (l0 >= -1e-4) & (l1 >= -1e-4) & (l2 >= -1e-4)
    if not inside.any(): return
    th, tw = tex.shape[:2]
    u = (l0 * UV[0][0] + l1 * UV[1][0] + l2 * UV[2][0]) * tw - 0.5
    v = (l0 * UV[0][1] + l1 * UV[1][1] + l2 * UV[2][1]) * th - 0.5
    ui = np.clip(np.floor(u).astype(int), 0, tw - 2); vi = np.clip(np.floor(v).astype(int), 0, th - 2)
    fu = np.clip(u - ui, 0, 1)[..., None]; fv = np.clip(v - vi, 0, 1)[..., None]
    s = (tex[vi, ui] * (1 - fu) * (1 - fv) + tex[vi, ui + 1] * fu * (1 - fv) + tex[vi + 1, ui] * (1 - fu) * fv + tex[vi + 1, ui + 1] * fu * fv)
    r, g, b, a = tint
    s = s * np.array([r * a, g * a, b * a, a])[None, None, :] * inside[..., None]
    sub = canvas[miny:maxy + 1, minx:maxx + 1]
    if additive: sub += s
    else: sub *= (1 - s[..., 3:4]); sub += s
    np.clip(sub, 0, 1, out=sub)

DUMP = os.environ.get("SPINE_DUMP", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "host", "spine_dump.exe"))

def pose(skel_dir, anim, times):
    """runs src/spine (tools/spine_dump) and returns (pages, duration, frames); a frame is a list of
    (page, blend, rgba, verts [(x, y, u, v)], indices)"""
    import subprocess
    out = subprocess.check_output([DUMP, skel_dir, anim or "-"] + ["%.4f" % t for t in times], text=True)
    pages, dur, frames, cur = [], 0.0, [], None
    lines = out.splitlines(); i = 0
    while i < len(lines):
        ln = lines[i]; i += 1
        if ln.startswith("P"): pages = ln.split()[1:]
        elif ln.startswith("A"): dur = float(ln.split()[1])
        elif ln.startswith("F"): cur = []; frames.append(cur)
        elif ln.startswith("D"):
            f = ln.split(); n = int(f[7])
            verts = [tuple(float(x) for x in lines[i + k].split()) for k in range(n)]; i += n
            idx = [int(x) for x in lines[i].split()[1:]]; i += 1
            cur.append((int(f[1]), int(f[2]), tuple(float(x) for x in f[3:7]), verts, idx))
    return pages, dur, frames

def frame_bounds(frame):
    xs = [v[0] for it in frame for v in it[3]]; ys = [v[1] for it in frame for v in it[3]]
    return min(xs), min(ys), max(xs), max(ys)

def rasterise(skel_dir, pages, frame, scale, box, pad=2):
    """box = (minx, miny, maxx, maxy) in skeleton units; returns (premultiplied RGBA image, origin x, origin y in it)"""
    minx, miny, maxx, maxy = box
    W = int(math.ceil((maxx - minx) * scale)) + 2 * pad; H = int(math.ceil((maxy - miny) * scale)) + 2 * pad
    canvas = np.zeros((H, W, 4), dtype=np.float32)
    ox, oy = minx - pad / scale, maxy + pad / scale
    texs = [np.asarray(Image.open(os.path.join(skel_dir, p)).convert("RGBA"), dtype=np.float32) / 255.0 for p in pages]
    for page, blend, rgba, verts, idx in frame:
        if page < 0: continue
        for t in range(0, len(idx), 3):
            P = [(verts[idx[t + k]][0], verts[idx[t + k]][1]) for k in range(3)]
            UV = [(verts[idx[t + k]][2], verts[idx[t + k]][3]) for k in range(3)]
            draw_tri_pma(canvas, texs[page], P, UV, rgba, ox, oy, scale, additive=(blend == 1))
    img = Image.fromarray((np.clip(canvas, 0, 1) * 255).astype(np.uint8), "RGBA")
    return img, (0.0 - ox) * scale, (oy - 0.0) * scale

def render(skel_dir, out, scale=1.0, pad=8, anim=None, t=0.0):
    """one posed frame (setup pose when anim is None) to a straight-alpha PNG; returns (W, H, origin x)"""
    pages, _, frames = pose(skel_dir, anim, [t])
    img, ax, _ = rasterise(skel_dir, pages, frames[0], scale, frame_bounds(frames[0]), pad)
    a = np.asarray(img).astype(np.float32); al = a[..., 3:4] / 255.0
    rgb = np.where(al > 0, a[..., :3] / np.maximum(al, 1e-6), 0)
    Image.fromarray(np.concatenate([np.clip(rgb, 0, 255), a[..., 3:4]], -1).astype(np.uint8), "RGBA").save(out)
    return img.width, img.height, int(round(ax))

if __name__ == "__main__":
    if len(sys.argv) < 3: sys.exit(__doc__)
    print(render(sys.argv[1], sys.argv[2], float(sys.argv[3]) if len(sys.argv) > 3 else 1.0, 8,
                 sys.argv[4] if len(sys.argv) > 4 else None, float(sys.argv[5]) if len(sys.argv) > 5 else 0.0))
