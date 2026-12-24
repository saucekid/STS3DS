// Dumps golden relic pools: AbstractDungeon.initializeRelicList for each class (Red, Green, Blue, Purple), with the REAL java.util.HashMap
// (RelicLibrary's maps), Collections.shuffle(pool, new java.util.Random(relicRng.randomLong())) and the game's Random,
// then 30 returnRandomRelicTier rolls (Exordium 50 / 33). Relic ids, tiers and maps come from build/gen/relics.txt
// (tools/gen_relics.py: RelicLibrary.initialize order and each class's super() tier), since building the real relics
// needs textures. Build/run: tools/gen_golden_relics.sh   Output: tests/host/golden_relics.txt (git-ignored).
import com.megacrit.cardcrawl.random.Random;
import java.io.PrintWriter;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.*;

public class DumpRelics {
    public static void main(String[] a) throws Exception {
        List<String> lines = Files.readAllLines(Paths.get(a[0]));
        String[] classes = {"Red", "Green", "Blue", "Purple"};
        String[] tiers = {"COMMON", "UNCOMMON", "RARE", "SHOP", "BOSS"};
        long[] seeds = {0L, 1L, -1L, 42L, 123456789L, Long.MIN_VALUE, Long.MAX_VALUE, 987654321987L, -55555L, 7L};
        try (PrintWriter out = new PrintWriter(a[1], "UTF-8")) {
          for (String cls : classes) {
            HashMap<String, String> shared = new HashMap<>(), red = new HashMap<>();   // red: the class's own map
            for (String line : lines) {
                String[] f = line.split("\\|");
                if (f[2].equals("Shared")) shared.put(f[0], f[1]);
                else if (f[2].equals(cls)) red.put(f[0], f[1]);
            }
            out.println("CLASS " + cls);
            for (long seed : seeds) {
                Random relicRng = new Random(seed);
                out.println("SEED " + seed);
                for (String t : tiers) {
                    ArrayList<String> pool = new ArrayList<>();
                    for (Map.Entry<String, String> e : shared.entrySet()) if (e.getValue().equals(t)) pool.add(e.getKey());
                    for (Map.Entry<String, String> e : red.entrySet()) if (e.getValue().equals(t)) pool.add(e.getKey());
                    Collections.shuffle(pool, new java.util.Random(relicRng.randomLong()));
                    out.println(t + " " + String.join("|", pool));
                }
                StringBuilder sb = new StringBuilder("TIERS");
                for (int i = 0; i < 30; i++) {
                    int roll = relicRng.random(0, 99);
                    sb.append(' ').append(roll < 50 ? "C" : roll < 83 ? "U" : "R");
                }
                out.println(sb);
                out.println("COUNTER " + relicRng.counter);
            }
          }
        }
    }
}
