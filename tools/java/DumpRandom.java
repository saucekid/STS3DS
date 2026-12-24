// Dumps golden RNG output from the ORIGINAL game classes (libGDX RandomXS128 + com.megacrit.cardcrawl.random.Random).
// Build/run: tools/gen_golden_random.sh   Output: tests/host/golden_random.txt (git-ignored: derived from the game).
import com.badlogic.gdx.math.RandomXS128;
import com.megacrit.cardcrawl.random.Random;

public class DumpRandom {
    static final long[] SEEDS = {0L, 1L, -1L, 42L, 1234567890123L, 9999999999L, Long.MAX_VALUE, Long.MIN_VALUE, 0x123456789ABCDEFL};
    static StringBuilder sb = new StringBuilder();
    static void line(long seed, String op, Object... v) {
        sb.append(seed).append(' ').append(op);
        for (Object o : v) sb.append(' ').append(o);
        sb.append('\n');
    }
    static String d(double x) { return Long.toHexString(Double.doubleToLongBits(x)); }
    static String f(float x) { return Integer.toHexString(Float.floatToIntBits(x)); }

    public static void main(String[] a) throws Exception {
        for (long s : SEEDS) {
            RandomXS128 x = new RandomXS128(s);
            for (int i = 0; i < 8; i++) sb.append(i == 0 ? s + " xs_long" : "").append(' ').append(x.nextLong()); sb.append('\n');
            x = new RandomXS128(s); sb.append(s).append(" xs_int100"); for (int i = 0; i < 16; i++) sb.append(' ').append(x.nextInt(100)); sb.append('\n');
            x = new RandomXS128(s); sb.append(s).append(" xs_int_big"); for (int i = 0; i < 8; i++) sb.append(' ').append(x.nextInt(1000000007)); sb.append('\n');
            x = new RandomXS128(s); sb.append(s).append(" xs_long_n"); for (int i = 0; i < 8; i++) sb.append(' ').append(x.nextLong(3000000000000L)); sb.append('\n');
            x = new RandomXS128(s); sb.append(s).append(" xs_double"); for (int i = 0; i < 6; i++) sb.append(' ').append(d(x.nextDouble())); sb.append('\n');
            x = new RandomXS128(s); sb.append(s).append(" xs_float"); for (int i = 0; i < 6; i++) sb.append(' ').append(f(x.nextFloat())); sb.append('\n');
            x = new RandomXS128(s); sb.append(s).append(" xs_bool"); for (int i = 0; i < 16; i++) sb.append(' ').append(x.nextBoolean() ? 1 : 0); sb.append('\n');

            Random r = new Random(s);
            sb.append(s).append(" sts_r99"); for (int i = 0; i < 16; i++) sb.append(' ').append(r.random(99)); sb.append(" counter ").append(r.counter).append('\n');
            r = new Random(s); sb.append(s).append(" sts_r5_9"); for (int i = 0; i < 12; i++) sb.append(' ').append(r.random(5, 9)); sb.append('\n');
            r = new Random(s); sb.append(s).append(" sts_rlong"); for (int i = 0; i < 6; i++) sb.append(' ').append(r.random(1000L)); sb.append('\n');
            r = new Random(s); sb.append(s).append(" sts_randomLong"); for (int i = 0; i < 4; i++) sb.append(' ').append(r.randomLong()); sb.append('\n');
            r = new Random(s); sb.append(s).append(" sts_bool03"); for (int i = 0; i < 16; i++) sb.append(' ').append(r.randomBoolean(0.3f) ? 1 : 0); sb.append('\n');
            r = new Random(s); sb.append(s).append(" sts_boolplain"); for (int i = 0; i < 16; i++) sb.append(' ').append(r.randomBoolean() ? 1 : 0); sb.append('\n');
            r = new Random(s); sb.append(s).append(" sts_float"); for (int i = 0; i < 6; i++) sb.append(' ').append(f(r.random())); sb.append('\n');
            r = new Random(s); sb.append(s).append(" sts_fr10"); for (int i = 0; i < 6; i++) sb.append(' ').append(f(r.random(10.0f))); sb.append('\n');
            r = new Random(s); sb.append(s).append(" sts_fr_range"); for (int i = 0; i < 6; i++) sb.append(' ').append(f(r.random(-2.5f, 7.25f))); sb.append('\n');
            r = new Random(s, 17); sb.append(s).append(" sts_ctor17 counter ").append(r.counter); for (int i = 0; i < 6; i++) sb.append(' ').append(r.random(99)); sb.append('\n');
            r = new Random(s); r.setCounter(10); sb.append(s).append(" sts_setcounter10 counter ").append(r.counter); for (int i = 0; i < 6; i++) sb.append(' ').append(r.random(99)); sb.append('\n');
        }
        // java.util.Random (48-bit LCG) and the game's CardGroup.shuffle: Collections.shuffle(list, new java.util.Random(rng.randomLong()))
        for (long s : SEEDS) {
            java.util.Random j = new java.util.Random(s);
            sb.append(s).append(" ju_int10"); for (int i = 0; i < 12; i++) sb.append(' ').append(j.nextInt(10)); sb.append('\n');
            j = new java.util.Random(s); sb.append(s).append(" ju_int16"); for (int i = 0; i < 8; i++) sb.append(' ').append(j.nextInt(16)); sb.append('\n');
            j = new java.util.Random(s); sb.append(s).append(" ju_int1000003"); for (int i = 0; i < 8; i++) sb.append(' ').append(j.nextInt(1000003)); sb.append('\n');
            j = new java.util.Random(s); sb.append(s).append(" ju_long"); for (int i = 0; i < 4; i++) sb.append(' ').append(j.nextLong()); sb.append('\n');
            j = new java.util.Random(s); sb.append(s).append(" ju_double"); for (int i = 0; i < 4; i++) sb.append(' ').append(d(j.nextDouble())); sb.append('\n');
            j = new java.util.Random(s); sb.append(s).append(" ju_float"); for (int i = 0; i < 4; i++) sb.append(' ').append(f(j.nextFloat())); sb.append('\n');
            j = new java.util.Random(s); sb.append(s).append(" ju_bool"); for (int i = 0; i < 12; i++) sb.append(' ').append(j.nextBoolean() ? 1 : 0); sb.append('\n');
            for (int n : new int[]{5, 10, 12, 30}) {
                Random r = new Random(s);
                java.util.ArrayList<Integer> list = new java.util.ArrayList<>();
                for (int i = 0; i < n; i++) list.add(i);
                java.util.Collections.shuffle(list, new java.util.Random(r.randomLong()));
                sb.append(s).append(" shuffle").append(n).append(" counter ").append(r.counter); for (int v : list) sb.append(' ').append(v); sb.append('\n');
            }
        }
        java.nio.file.Files.write(java.nio.file.Paths.get(a[0]), sb.toString().getBytes("UTF-8"));
        System.out.println("wrote " + a[0] + " (" + sb.length() + " bytes)");
    }
}
