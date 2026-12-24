"""Phase 0 inventory of the user's extracted game (feeds docs/budget.md). Usage:
   python -I tools/inventory.py <sts-assets> <sts-decomp> <outdir>
Skeleton: counts files and sizes by kind, skeleton.json feature usage. Extend as the budget needs more."""
import json, os, sys, collections

def main(assets, decomp, out):
    os.makedirs(out, exist_ok=True)
    kinds = collections.defaultdict(lambda: [0, 0])
    for root, _, files in os.walk(assets):
        for f in files:
            ext = os.path.splitext(f)[1].lower() or "(none)"
            kinds[ext][0] += 1
            kinds[ext][1] += os.path.getsize(os.path.join(root, f))
    feats = collections.Counter(); skels = 0
    for root, _, files in os.walk(assets):
        if "skeleton.json" in files:
            skels += 1
            try:
                d = json.load(open(os.path.join(root, "skeleton.json"), encoding="utf8"))
            except Exception:
                continue
            for k in ("ik", "transform", "path", "events"):
                if d.get(k): feats[k] += 1
            for anim in d.get("animations", {}).values():
                for k in ("deform", "ik", "drawOrder", "events", "path", "transform"):
                    if anim.get(k): feats["anim." + k] += 1
            for skin in (d.get("skins") or []):
                atts = skin.get("attachments", {}) if isinstance(skin, dict) else {}
                for slot in atts.values():
                    for a in slot.values():
                        feats["att." + str(a.get("type", "region"))] += 1
    java = sum(1 for r, _, fs in os.walk(decomp) for f in fs if f.endswith(".java")) if os.path.isdir(decomp) else 0
    res = {"by_ext": {k: {"files": v[0], "bytes": v[1]} for k, v in sorted(kinds.items())},
           "skeletons": skels, "skeleton_features": dict(feats), "java_files": java}
    json.dump(res, open(os.path.join(out, "inventory.json"), "w"), indent=1)
    print(json.dumps(res, indent=1))

if __name__ == "__main__":
    if len(sys.argv) != 4: sys.exit(__doc__)
    main(*sys.argv[1:])
