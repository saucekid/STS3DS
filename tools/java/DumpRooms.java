// Dumps golden room rolls with the game's Random and Java's own float arithmetic:
//  - EventHelper.roll (its body, read from the decompile; the real one needs AbstractDungeon.player): 60 `?` rooms in a
//    row per seed, the previous result being the room left (a shop sets shopSize 0), from the reset chances;
//  - AbstractDungeon.getRandomChest (Exordium 50 / 33) + AbstractChest.randomizeReward + open()'s gold, 40 chests.
// Build/run: tools/gen_golden_rooms.sh   Output: tests/host/golden_rooms.txt (git-ignored, derived from the game).
import com.megacrit.cardcrawl.random.Random;
import java.io.PrintWriter;
import java.util.Arrays;

public class DumpRooms {
    static float ELITE_CHANCE, MONSTER_CHANCE, SHOP_CHANCE, TREASURE_CHANCE;
    enum R { EVENT, ELITE, TREASURE, SHOP, MONSTER }

    static R roll(Random eventRng, boolean inShop) {
        float roll = eventRng.random();
        int monsterSize = (int)(MONSTER_CHANCE * 100.0F);
        int shopSize = (int)(SHOP_CHANCE * 100.0F);
        if (inShop) shopSize = 0;
        int treasureSize = (int)(TREASURE_CHANCE * 100.0F);
        int fillIndex = 0;
        R[] possible = new R[100];
        Arrays.fill(possible, R.EVENT);
        Arrays.fill(possible, Math.min(99, fillIndex), Math.min(100, fillIndex + monsterSize), R.MONSTER);
        fillIndex += monsterSize;
        Arrays.fill(possible, Math.min(99, fillIndex), Math.min(100, fillIndex + shopSize), R.SHOP);
        fillIndex += shopSize;
        Arrays.fill(possible, Math.min(99, fillIndex), Math.min(100, fillIndex + treasureSize), R.TREASURE);
        R choice = possible[(int)(roll * 100.0F)];
        if (choice == R.ELITE) ELITE_CHANCE = 0.0F; else ELITE_CHANCE += 0.1F;
        if (choice == R.MONSTER) MONSTER_CHANCE = 0.1F; else MONSTER_CHANCE += 0.1F;
        if (choice == R.SHOP) SHOP_CHANCE = 0.03F; else SHOP_CHANCE += 0.03F;
        if (choice == R.TREASURE) TREASURE_CHANCE = 0.02F; else TREASURE_CHANCE += 0.02F;
        return choice;
    }

    public static void main(String[] a) throws Exception {
        long[] seeds = {0L, 1L, -1L, 42L, 123456789L, Long.MIN_VALUE, Long.MAX_VALUE, 987654321987L, -55555L, 7L, 31337L, 2026L};
        int[][] chest = {{75, 25, 50, 25}, {35, 50, 35, 50}, {0, 75, 50, 75}};   // common, uncommon, gold chance, gold amount
        try (PrintWriter out = new PrintWriter(a[0], "UTF-8")) {
            for (long seed : seeds) {
                out.println("SEED " + seed);
                ELITE_CHANCE = 0.0F; MONSTER_CHANCE = 0.1F; SHOP_CHANCE = 0.03F; TREASURE_CHANCE = 0.02F;
                Random eventRng = new Random(seed);
                StringBuilder sb = new StringBuilder("EVENTS");
                R prev = R.EVENT;
                for (int i = 0; i < 60; i++) {
                    prev = roll(eventRng, prev == R.SHOP);
                    sb.append(' ').append(prev.name().charAt(0));
                }
                out.println(sb + " " + eventRng.counter);
                Random treasureRng = new Random(seed);
                sb = new StringBuilder("CHESTS");
                for (int i = 0; i < 40; i++) {
                    int r = treasureRng.random(0, 99);
                    int size = r < 50 ? 0 : r < 83 ? 1 : 2;
                    int[] c = chest[size];
                    int roll = treasureRng.random(0, 99);
                    boolean gold = roll < c[2];
                    String tier = roll < c[0] ? "C" : roll < c[1] + c[0] ? "U" : "R";
                    int amt = gold ? Math.round(treasureRng.random(c[3] * 0.9F, c[3] * 1.1F)) : 0;
                    sb.append(' ').append("SML".charAt(size)).append(tier).append(amt);
                }
                out.println(sb + " " + treasureRng.counter);
            }
        }
    }
}
