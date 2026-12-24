// Dumps golden act maps from the ORIGINAL game classes (MapGenerator, RoomTypeAssigner, the room classes).
// AbstractDungeon.generateMap/generateRoomTypes are private/protected and drag in the whole engine, so their short
// orchestration (read from the decompile, dungeons/AbstractDungeon.java:508-600) is repeated here around the real pieces.
// Build/run: tools/gen_golden_map.sh   Output: tests/host/golden_map.txt (git-ignored, derived from the game).
import com.megacrit.cardcrawl.map.*;
import com.megacrit.cardcrawl.random.Random;
import com.megacrit.cardcrawl.rooms.*;
import java.util.ArrayList;

public class DumpMap {
    // Many game classes read localised strings in static initialisers. Headless stub: a LocalizedStrings made without its
    // constructor (which loads the game's JSON through libGDX), whose every string map answers any key with a blank
    // record (all String fields "", all String[] fields 64 blanks, maps empty).
    static class AutoMap extends java.util.HashMap<Object, Object> {
        final Class<?> elem; AutoMap(Class<?> e) { elem = e; }
        @Override public boolean containsKey(Object k) { return true; }
        @Override public Object get(Object k) { return computeIfAbsent(k, kk -> blank(elem)); }
    }
    static Object blank(Class<?> c) {
        try {
            Object o = c.getDeclaredConstructor().newInstance();
            for (java.lang.reflect.Field f : c.getFields()) {
                if (java.lang.reflect.Modifier.isStatic(f.getModifiers())) continue;
                if (f.getType() == String.class) f.set(o, "");
                else if (f.getType() == String[].class) { String[] a = new String[64]; java.util.Arrays.fill(a, ""); f.set(o, a); }
                else if (java.util.Map.class.isAssignableFrom(f.getType())) f.set(o, new java.util.HashMap<String, String>());
            }
            return o;
        } catch (Exception e) { throw new RuntimeException(e); }
    }
    static sun.misc.Unsafe unsafe() throws Exception {
        java.lang.reflect.Field uf = sun.misc.Unsafe.class.getDeclaredField("theUnsafe"); uf.setAccessible(true);
        return (sun.misc.Unsafe) uf.get(null);
    }
    // A Gdx.files that answers every FileHandle request with a handle to a path that does not exist.
    static void stubGdx() {
        com.badlogic.gdx.Gdx.files = (com.badlogic.gdx.Files) java.lang.reflect.Proxy.newProxyInstance(DumpMap.class.getClassLoader(),
            new Class<?>[]{com.badlogic.gdx.Files.class}, (proxy, m, args) -> {
                if (m.getReturnType() == com.badlogic.gdx.files.FileHandle.class) return new com.badlogic.gdx.files.FileHandle("C:/__stub_missing__/x");
                if (m.getReturnType() == boolean.class) return false;
                return null;
            });
    }
    static void stubLanguagePack() throws Exception {
        com.megacrit.cardcrawl.localization.LocalizedStrings ls =
            (com.megacrit.cardcrawl.localization.LocalizedStrings) unsafe().allocateInstance(com.megacrit.cardcrawl.localization.LocalizedStrings.class);
        for (java.lang.reflect.Field f : ls.getClass().getDeclaredFields()) {
            if (!java.util.Map.class.isAssignableFrom(f.getType())) continue;
            java.lang.reflect.Type gt = f.getGenericType();
            if (!(gt instanceof java.lang.reflect.ParameterizedType)) continue;
            java.lang.reflect.Type[] ta = ((java.lang.reflect.ParameterizedType) gt).getActualTypeArguments();
            if (ta.length != 2 || !(ta[1] instanceof Class)) continue;
            f.setAccessible(true);
            Object m = new AutoMap((Class<?>) ta[1]);
            if (java.lang.reflect.Modifier.isStatic(f.getModifiers())) f.set(null, m); else f.set(ls, m);
        }
        com.megacrit.cardcrawl.core.CardCrawlGame.languagePack = ls;
        stubGdx();
    }

    static final float SHOP = 0.05F, REST = 0.12F, TREASURE = 0.0F, EVENT = 0.22F, ELITE = 0.08F;

    static String sym(AbstractRoom r) {
        if (r == null) return ".";
        if (r instanceof MonsterRoomElite) return "E";
        if (r instanceof MonsterRoom) return "M";
        if (r instanceof RestRoom) return "R";
        if (r instanceof ShopRoom) return "$";
        if (r instanceof TreasureRoom) return "T";
        if (r instanceof EventRoom) return "?";
        return "X";
    }

    static void gen(StringBuilder sb, long seed, int act, int asc, boolean emerald) {
        long mapSeed = act == 1 ? seed + 1 : act == 2 ? seed + 2 * 100 : seed + 3 * 200;
        Random mapRng = new Random(mapSeed);
        ArrayList<AbstractRoom> roomList = new ArrayList<>();
        ArrayList<ArrayList<MapRoomNode>> map = MapGenerator.generateDungeon(15, 7, 6, mapRng);
        int count = 0;
        for (ArrayList<MapRoomNode> a : map) for (MapRoomNode n : a) if (n.hasEdges() && n.y != map.size() - 2) count++;
        int shop = Math.round(count * SHOP), rest = Math.round(count * REST), treasure = Math.round(count * TREASURE);
        int elite = asc >= 1 ? Math.round(count * ELITE * 1.6F) : Math.round(count * ELITE);
        int event = Math.round(count * EVENT);
        for (int i = 0; i < shop; i++) roomList.add(new ShopRoom());
        for (int i = 0; i < rest; i++) roomList.add(new RestRoom());
        for (int i = 0; i < elite; i++) roomList.add(new MonsterRoomElite());
        for (int i = 0; i < event; i++) roomList.add(new EventRoom());
        RoomTypeAssigner.assignRowAsRoomType(map.get(map.size() - 1), RestRoom.class);
        RoomTypeAssigner.assignRowAsRoomType(map.get(0), MonsterRoom.class);
        RoomTypeAssigner.assignRowAsRoomType(map.get(8), TreasureRoom.class);
        map = RoomTypeAssigner.distributeRoomsAcrossMap(mapRng, map, roomList);
        int emx = -1, emy = -1;
        if (emerald) {
            ArrayList<MapRoomNode> el = new ArrayList<>();
            for (int i = 0; i < map.size(); i++) for (int j = 0; j < map.get(i).size(); j++)
                if (map.get(i).get(j).room instanceof MonsterRoomElite) el.add(map.get(i).get(j));
            MapRoomNode c = el.get(mapRng.random(0, el.size() - 1));
            emx = c.x; emy = c.y;
        }
        sb.append("MAP ").append(seed).append(' ').append(act).append(' ').append(asc).append(' ').append(emerald ? 1 : 0)
          .append(" count ").append(count).append(" emerald ").append(emx).append(' ').append(emy)
          .append(" counter ").append(mapRng.counter).append(" next ").append(mapRng.random(999)).append('\n');
        for (ArrayList<MapRoomNode> row : map) for (MapRoomNode n : row) {
            if (!n.hasEdges() && n.getRoom() == null) continue;
            sb.append(n.y).append(' ').append(n.x).append(' ').append(sym(n.getRoom())).append(" >");
            for (MapEdge e : n.getEdges()) sb.append(' ').append(e.dstX).append(',').append(e.dstY);
            sb.append(" <").append(n.getParents().size()).append('\n');
        }
    }

    public static void main(String[] a) throws Exception {
        long[] seeds = {0L, 1L, 42L, -7L, 1234567890123L, 9999999999L, 0x123456789ABCDEFL, 31337L, 8675309L, 262144L};
        stubLanguagePack();
        StringBuilder sb = new StringBuilder();
        // plus 190 pseudo-random seeds (fixed LCG, so the golden file is reproducible), which exercise rare path cases
        long[] all = new long[seeds.length + 190]; System.arraycopy(seeds, 0, all, 0, seeds.length);
        long st = 88172645463325252L;
        for (int i = seeds.length; i < all.length; i++) { st = st * 6364136223846793005L + 1442695040888963407L; all[i] = (i % 3 == 0) ? (st >> 40) : st; }
        seeds = all;
        for (long s : seeds) for (int act = 1; act <= 3; act++) {
            gen(sb, s, act, 0, false);
            gen(sb, s, act, 5, act == 3);   // ascension >= 1 scales elites; final act uses the emerald-key elite pick
        }
        java.nio.file.Files.write(java.nio.file.Paths.get(a[0]), sb.toString().getBytes("UTF-8"));
        System.out.println("wrote " + a[0] + " (" + sb.length() + " bytes)");
    }
}
