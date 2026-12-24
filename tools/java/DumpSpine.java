// Black-box reference for src/spine: runs the game's own Spine runtime (from the user's desktop-1.0.jar, never shipped)
// headless and prints the world vertices of every drawn attachment while an animation loops, the way
// AbstractCreature.render drives it (state.update, state.apply, skeleton.updateWorldTransform).
//   java -cp desktop-1.0.jar;build/java DumpSpine <out> <skeleton dir> <animation> [<skeleton dir> <animation> ...]
// An "animation" containing a comma is a script run at 60 fps through AnimationState (crossfades, queues):
//   mix A B d | set A loop|once | add A loop|once delay | ets x (last entry's time scale) | @N (from frame N) | end N
// separated by commas; '+' stands for a space in an animation name. Every 3rd frame is dumped ("M" header).
import com.badlogic.gdx.files.FileHandle;
import com.badlogic.gdx.graphics.g2d.TextureAtlas.TextureAtlasData;
import com.badlogic.gdx.graphics.g2d.TextureAtlas;
import com.badlogic.gdx.graphics.g2d.TextureRegion;
import com.esotericsoftware.spine.*;
import com.esotericsoftware.spine.attachments.*;
import java.io.*;
import java.util.*;

public class DumpSpine {
    static class Loader implements AttachmentLoader {
        final Map<String, TextureAtlasData.Region> regions = new HashMap<>();
        Loader(File atlas, File dir) {
            TextureAtlasData d = new TextureAtlasData(new FileHandle(atlas), new FileHandle(dir), false);
            for (TextureAtlasData.Region r : d.getRegions()) regions.put(r.name, r);
        }
        public RegionAttachment newRegionAttachment(Skin skin, String name, String path) {
            TextureAtlasData.Region r = regions.get(path);
            if (r == null) return null;
            RegionAttachment a = new RegionAttachment(name);
            a.setRegion(region(r));
            return a;
        }
        public MeshAttachment newMeshAttachment(Skin skin, String name, String path) {
            TextureAtlasData.Region r = regions.get(path);
            if (r == null) return null;
            MeshAttachment a = new MeshAttachment(name);
            a.setRegion(region(r));
            return a;
        }
        // An AtlasRegion without a texture (no GL here): only the packing fields the attachments read are set.
        static TextureAtlas.AtlasRegion region(TextureAtlasData.Region r) {
            try {
                java.lang.reflect.Field f = Class.forName("sun.misc.Unsafe").getDeclaredField("theUnsafe");
                f.setAccessible(true);
                Object unsafe = f.get(null);
                TextureAtlas.AtlasRegion a = (TextureAtlas.AtlasRegion)unsafe.getClass().getMethod("allocateInstance", Class.class)
                    .invoke(unsafe, TextureAtlas.AtlasRegion.class);
                a.name = r.name; a.offsetX = r.offsetX; a.offsetY = r.offsetY;
                // As TextureAtlas.load: new AtlasRegion(texture, left, top, rotate ? height : width, rotate ? width : height)
                // sets packedWidth/Height to the stored (rotated) rectangle; RegionAttachment.updateOffset swaps them back.
                int w = r.rotate ? r.height : r.width, h = r.rotate ? r.width : r.height;
                a.packedWidth = w; a.packedHeight = h;
                a.originalWidth = r.originalWidth; a.originalHeight = r.originalHeight; a.rotate = r.rotate;
                set(a, "u", r.left / r.page.width); set(a, "v", r.top / r.page.height);
                set(a, "u2", (r.left + w) / r.page.width); set(a, "v2", (r.top + h) / r.page.height);
                set(a, "regionWidth", w); set(a, "regionHeight", h);
                return a;
            } catch (Exception e) { throw new RuntimeException(e); }
        }
        static void set(Object o, String name, Object v) throws Exception {
            java.lang.reflect.Field f = TextureRegion.class.getDeclaredField(name);
            f.setAccessible(true);
            f.set(o, v);
        }
        public BoundingBoxAttachment newBoundingBoxAttachment(Skin skin, String name) { return new BoundingBoxAttachment(name); }
        public PathAttachment newPathAttachment(Skin skin, String name) { return new PathAttachment(name); }
    }

    static String f(float v) { return String.format(Locale.ROOT, "%.3f", v); }

    public static void main(String[] args) throws Exception {
        try (PrintWriter out = new PrintWriter(new BufferedWriter(new FileWriter(args[0])))) {
            for (int k = 1; k + 1 < args.length; k += 2) {
                File dir = new File(args[k]);
                SkeletonJson json = new SkeletonJson(new Loader(new File(dir, "skeleton.atlas"), dir));
                json.setScale(1.0f);
                SkeletonData data = json.readSkeletonData(new FileHandle(new File(dir, "skeleton.json")));
                Skeleton sk = new Skeleton(data);
                AnimationState state = new AnimationState(new AnimationStateData(data));
                if (args[k + 1].contains(",")) { script(out, sk, data, args[k], args[k + 1]); continue; }
                Animation anim = data.findAnimation(args[k + 1]);
                state.setAnimation(0, anim, true);
                float dt = 1 / 30f, dur = anim.getDuration();
                int warm = (int)Math.ceil(dur / dt), samples = 0;
                out.println("K " + args[k] + " " + args[k + 1] + " " + f(dur));
                float time = 0;
                for (int frame = 0; samples < 48; frame++) {
                    state.update(dt); time += dt;
                    state.apply(sk);
                    sk.updateWorldTransform();
                    if (frame < warm || frame % 5 != 0) continue;
                    samples++;
                    out.println("T " + time);
                    dump(out, sk);
                }
            }
        }
    }

    static void script(PrintWriter out, Skeleton sk, SkeletonData data, String dir, String script) {
        AnimationStateData sd = new AnimationStateData(data);
        AnimationState state = new AnimationState(sd);
        String[] cmds = script.split(",");
        int at = 0, end = 0, ci = 0;
        for (String c : cmds) { String[] t = c.trim().split(" "); if (t[0].equals("end")) end = Integer.parseInt(t[1]); }
        out.println("M " + dir + " " + script);
        AnimationState.TrackEntry last = null;
        for (int frame = 0; frame < end; frame++) {
            while (ci < cmds.length) {
                String[] t = cmds[ci].trim().split(" ");
                if (t[0].startsWith("@")) { if (Integer.parseInt(t[0].substring(1)) > frame) break; ci++; continue; }
                ci++;
                String a = t.length > 1 ? t[1].replace('+', ' ') : null;
                switch (t[0]) {
                    case "mix": sd.setMix(a, t[2].replace('+', ' '), Float.parseFloat(t[3])); break;
                    case "set": last = state.setAnimation(0, a, t[2].equals("loop")); break;
                    case "add": last = state.addAnimation(0, a, t[2].equals("loop"), Float.parseFloat(t[3])); break;
                    case "ets": last.setTimeScale(Float.parseFloat(t[1])); break;
                    default: break;
                }
            }
            state.update(1 / 60f);
            state.apply(sk);
            sk.updateWorldTransform();
            if (frame % 3 != 0) continue;
            out.println("T " + frame);
            out.println("D " + entry(state.getCurrent(0)));
            dump(out, sk);
        }
    }

    // Track state, for diagnosing a mismatch (package-private fields, read only).
    static String entry(AnimationState.TrackEntry e) {
        if (e == null) return "-";
        try {
            java.lang.reflect.Field p = AnimationState.TrackEntry.class.getDeclaredField("previous"), mt = AnimationState.TrackEntry.class.getDeclaredField("mixTime"),
                md = AnimationState.TrackEntry.class.getDeclaredField("mixDuration");
            p.setAccessible(true); mt.setAccessible(true); md.setAccessible(true);
            AnimationState.TrackEntry pv = (AnimationState.TrackEntry)p.get(e);
            return e.getAnimation().getName().replace(' ', '+') + " " + f(e.getTime()) + " " + f(e.getLastTime()) + " " + f(mt.getFloat(e)) + " " + f(md.getFloat(e))
                + (pv == null ? " -" : " " + pv.getAnimation().getName().replace(' ', '+') + " " + f(pv.getTime()));
        } catch (Exception x) { throw new RuntimeException(x); }
    }

    static void dump(PrintWriter out, Skeleton sk) {
                    for (Slot s : sk.getDrawOrder()) {
                        Attachment a = s.getAttachment();
                        float[] v; int stride = 5;
                        if (a instanceof RegionAttachment) v = ((RegionAttachment)a).updateWorldVertices(s, true);
                        else if (a instanceof MeshAttachment) v = ((MeshAttachment)a).updateWorldVertices(s, true);
                        else continue;
                        StringBuilder b = new StringBuilder();
                        b.append("S ").append(s.getData().getName()).append(' ').append(a.getName()).append(' ')
                         .append(f(s.getColor().r)).append(' ').append(f(s.getColor().g)).append(' ').append(f(s.getColor().b)).append(' ').append(f(s.getColor().a));
                        out.println(b);
                        b.setLength(0); b.append("V");
                        for (int i = 0; i + 1 < v.length; i += stride) b.append(' ').append(f(v[i])).append(' ').append(f(v[i + 1]));
                        out.println(b);
                        b.setLength(0); b.append("U");
                        for (int i = 3; i + 1 < v.length; i += stride) b.append(' ').append(String.format(Locale.ROOT, "%.5f", v[i])).append(' ').append(String.format(Locale.ROOT, "%.5f", v[i + 1]));
                        out.println(b);
                    }
    }
}
