// Dumps golden act-1 fight orders using the ORIGINAL MonsterInfo (normalizeWeights, roll) and the game's Random.
// AbstractDungeon.populateMonsterList / populateFirstStrongEnemy and Exordium.generateWeakEnemies /
// generateStrongEnemies / generateElites / generateExclusions are instance methods of a dungeon that drags in the
// whole engine, so their bodies (read from the decompile) are repeated here around the real pieces.
// Build/run: tools/gen_golden_monsters.sh   Output: tests/host/golden_monsters.txt (git-ignored, derived from the game).
import com.megacrit.cardcrawl.monsters.MonsterInfo;
import com.megacrit.cardcrawl.random.Random;
import java.io.PrintWriter;
import java.util.ArrayList;

public class DumpMonsters {
    static ArrayList<String> monsterList, eliteMonsterList;
    static Random monsterRng;

    static void populateFirstStrongEnemy(ArrayList<MonsterInfo> monsters, ArrayList<String> exclusions) {
        String m;
        do { m = MonsterInfo.roll(monsters, monsterRng.random()); } while (exclusions.contains(m));
        monsterList.add(m);
    }
    static void populateMonsterList(ArrayList<MonsterInfo> monsters, int numMonsters, boolean elites) {
        if (elites) {
            for (int i = 0; i < numMonsters; i++) {
                if (eliteMonsterList.isEmpty()) eliteMonsterList.add(MonsterInfo.roll(monsters, monsterRng.random()));
                else {
                    String toAdd = MonsterInfo.roll(monsters, monsterRng.random());
                    if (!toAdd.equals(eliteMonsterList.get(eliteMonsterList.size() - 1))) eliteMonsterList.add(toAdd); else i--;
                }
            }
        } else {
            for (int i = 0; i < numMonsters; i++) {
                if (monsterList.isEmpty()) monsterList.add(MonsterInfo.roll(monsters, monsterRng.random()));
                else {
                    String toAdd = MonsterInfo.roll(monsters, monsterRng.random());
                    if (!toAdd.equals(monsterList.get(monsterList.size() - 1))) {
                        if (monsterList.size() > 1 && toAdd.equals(monsterList.get(monsterList.size() - 2))) i--;
                        else monsterList.add(toAdd);
                    } else i--;
                }
            }
        }
    }
    static ArrayList<String> generateExclusions() {
        ArrayList<String> retVal = new ArrayList<>();
        switch (monsterList.get(monsterList.size() - 1)) {
            case "Looter": retVal.add("Exordium Thugs");
            case "Jaw Worm": case "Cultist": default: break;
            case "Blue Slaver": retVal.add("Red Slaver"); retVal.add("Exordium Thugs"); break;
            case "2 Louse": retVal.add("3 Louse"); break;
            case "Small Slimes": retVal.add("Large Slime"); retVal.add("Lots of Slimes");
        }
        return retVal;
    }
    static void weak(int count) {
        ArrayList<MonsterInfo> m = new ArrayList<>();
        m.add(new MonsterInfo("Cultist", 2.0F)); m.add(new MonsterInfo("Jaw Worm", 2.0F));
        m.add(new MonsterInfo("2 Louse", 2.0F)); m.add(new MonsterInfo("Small Slimes", 2.0F));
        MonsterInfo.normalizeWeights(m);
        populateMonsterList(m, count, false);
    }
    static void strong(int count) {
        ArrayList<MonsterInfo> m = new ArrayList<>();
        m.add(new MonsterInfo("Blue Slaver", 2.0F)); m.add(new MonsterInfo("Gremlin Gang", 1.0F));
        m.add(new MonsterInfo("Looter", 2.0F)); m.add(new MonsterInfo("Large Slime", 2.0F));
        m.add(new MonsterInfo("Lots of Slimes", 1.0F)); m.add(new MonsterInfo("Exordium Thugs", 1.5F));
        m.add(new MonsterInfo("Exordium Wildlife", 1.5F)); m.add(new MonsterInfo("Red Slaver", 1.0F));
        m.add(new MonsterInfo("3 Louse", 2.0F)); m.add(new MonsterInfo("2 Fungi Beasts", 2.0F));
        MonsterInfo.normalizeWeights(m);
        populateFirstStrongEnemy(m, generateExclusions());
        populateMonsterList(m, count, false);
    }
    static void elites(int count) {
        ArrayList<MonsterInfo> m = new ArrayList<>();
        m.add(new MonsterInfo("Gremlin Nob", 1.0F)); m.add(new MonsterInfo("Lagavulin", 1.0F)); m.add(new MonsterInfo("3 Sentries", 1.0F));
        MonsterInfo.normalizeWeights(m);
        populateMonsterList(m, count, true);
    }

    public static void main(String[] a) throws Exception {
        DumpMap.stubLanguagePack();
        long[] seeds = {0L, 1L, -1L, 42L, 123456789L, Long.MIN_VALUE, Long.MAX_VALUE};
        try (PrintWriter w = new PrintWriter(a[0], "UTF-8")) {
            ArrayList<Long> all = new ArrayList<>();
            for (long s : seeds) all.add(s);
            java.util.Random pick = new java.util.Random(7);
            for (int i = 0; i < 500; i++) all.add(pick.nextLong());
            for (long seed : all) {
                monsterList = new ArrayList<>(); eliteMonsterList = new ArrayList<>();
                monsterRng = new Random(seed);
                weak(3); strong(12); elites(10);
                // Exordium.initializeBoss with every boss seen: the three, Collections.shuffle(new java.util.Random(monsterRng.randomLong()))
                ArrayList<String> bossList = new ArrayList<>();
                bossList.add("The Guardian"); bossList.add("Hexaghost"); bossList.add("Slime Boss");
                java.util.Collections.shuffle(bossList, new java.util.Random(monsterRng.randomLong()));
                String bosses = String.join("|", bossList);
                // then the refills a long act would ask for (nextRoomTransition: strong 12 / elites 10 again)
                strong(12); elites(10);
                w.println("SEED " + seed + " counter " + monsterRng.counter);
                w.println("M " + String.join("|", monsterList));
                w.println("E " + String.join("|", eliteMonsterList));
                w.println("B " + bosses);
            }
        }
    }
}
