"""Convert the banner glTF to CGFX with pycgfx, adding the counter-turn to the HOME Menu's spin.

Run from pycgfx's own folder (its modules import from there):
    cd <pycgfx> && python <STS>/tools/banner_cgfx.py banner.gltf banner.cgfx

The HOME Menu spins every 3D banner one turn per 10 s about the vertical through the origin. Official banners hold
parts still against it with a bone turning the other way; here that bone would be a mesh-less parent, and a banner
with one (plus a billboard logo) crashed the HOME Menu on the console. So the CGFX is pycgfx's own, in the layout
that loaded (top-level mesh nodes, each with its own track), and only key values change: every bone's y rotation
gains +360 degrees over the 10 s animation (the logo's one node stays on that axis). glTF rotations reach pycgfx
as Euler angles through asin, which cannot hold a whole turn, so the turn is added here.
"""
import math
import os
import sys

sys.path.insert(0, os.getcwd())
import gltflib  # noqa: E402
import main as pycgfx  # noqa: E402

CGFX_LIMIT = 0x80000   # the HOME Menu's limit for a banner's CGFX


def main():
    src, dst = sys.argv[1], sys.argv[2]
    gltf = gltflib.GLTF.load(src, load_file_resources=True)
    cg = pycgfx.convert_gltf(gltf)
    model = cg.data.models["COMMON"]
    anim = cg.data.skeletal_animations["COMMON"]
    frames = float(anim.frame_size)
    if abs(frames - 600) > 0.5:
        raise SystemExit("banner_cgfx: the animation must be 10 s, one spin (frames %g)" % frames)
    for name in anim.member_animations_data:
        ry = anim.member_animations_data[name].rot_y
        if not hasattr(ry, "segments"):
            raise SystemExit("banner_cgfx: %s has no y rotation curve" % name)
        for seg in ry.segments:
            for k in seg.keys:
                k.value += 2 * math.pi * k.frame / frames

    raw = pycgfx.write(cg)
    if len(raw) > CGFX_LIMIT:
        raise SystemExit("banner_cgfx: %d bytes, over the HOME Menu's %d" % (len(raw), CGFX_LIMIT))
    with open(dst, "wb") as f:
        f.write(raw)
    print("banner_cgfx: meshes %s, tracks %s, counter-turn added, %d bytes" % (
        [m.name for m in model.meshes.data.contents], list(anim.member_animations_data), len(raw)))


if __name__ == "__main__":
    main()
