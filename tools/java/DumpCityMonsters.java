// Dumps golden act-2 fight orders using the ORIGINAL MonsterInfo (normalizeWeights, roll) and the game's Random.
// TheCity.generateWeakEnemies / generateStrongEnemies / generateElites / generateExclusions / initializeBoss (every
// boss seen) are repeated here around the real pieces, with DumpMonsters' populate methods. monsterRng starts from
// the seed, then from the seed advanced 37 draws (in a run it carries on from Act 1).
// Build/run: tools/gen_golden_monsters.sh   Output: tests/host/golden_city_monsters.txt (git-ignored, derived from the game).
import com.megacrit.cardcrawl.monsters.MonsterInfo;
import com.megacrit.cardcrawl.random.Random;
import java.io.PrintWriter;
import java.util.ArrayList;

public class DumpCityMonsters {
    static ArrayList<String> generateExclusions() {
        ArrayList<String> retVal = new ArrayList<>();
        switch (DumpMonsters.monsterList.get(DumpMonsters.monsterList.size() - 1)) {
            case "Spheric Guardian": retVal.add("Sentry and Sphere"); break;
            case "3 Byrds": retVal.add("Chosen and Byrds"); break;
            case "Chosen": retVal.add("Chosen and Byrds"); retVal.add("Cultist and Chosen");
        }
        return retVal;
    }
    static void weak(int count) {
        ArrayList<MonsterInfo> m = new ArrayList<>();
        m.add(new MonsterInfo("Spheric Guardian", 2.0F)); m.add(new MonsterInfo("Chosen", 2.0F));
        m.add(new MonsterInfo("Shell Parasite", 2.0F)); m.add(new MonsterInfo("3 Byrds", 2.0F)); m.add(new MonsterInfo("2 Thieves", 2.0F));
        MonsterInfo.normalizeWeights(m);
        DumpMonsters.populateMonsterList(m, count, false);
    }
    static void strong(int count) {
        ArrayList<MonsterInfo> m = new ArrayList<>();
        m.add(new MonsterInfo("Chosen and Byrds", 2.0F)); m.add(new MonsterInfo("Sentry and Sphere", 2.0F));
        m.add(new MonsterInfo("Snake Plant", 6.0F)); m.add(new MonsterInfo("Snecko", 4.0F));
        m.add(new MonsterInfo("Centurion and Healer", 6.0F)); m.add(new MonsterInfo("Cultist and Chosen", 3.0F));
        m.add(new MonsterInfo("3 Cultists", 3.0F)); m.add(new MonsterInfo("Shelled Parasite and Fungi", 3.0F));
        MonsterInfo.normalizeWeights(m);
        DumpMonsters.populateFirstStrongEnemy(m, generateExclusions());
        DumpMonsters.populateMonsterList(m, count, false);
    }
    static void elites(int count) {
        ArrayList<MonsterInfo> m = new ArrayList<>();
        m.add(new MonsterInfo("Gremlin Leader", 1.0F)); m.add(new MonsterInfo("Slavers", 1.0F)); m.add(new MonsterInfo("Book of Stabbing", 1.0F));
        MonsterInfo.normalizeWeights(m);
        DumpMonsters.populateMonsterList(m, count, true);
    }

    public static void main(String[] a) throws Exception {
        DumpMap.stubLanguagePack();
        long[] seeds = {0L, 1L, -1L, 42L, 123456789L, Long.MIN_VALUE, Long.MAX_VALUE};
        try (PrintWriter w = new PrintWriter(a[0], "UTF-8")) {
            ArrayList<Long> all = new ArrayList<>();
            for (long s : seeds) all.add(s);
            java.util.Random pick = new java.util.Random(11);
            for (int i = 0; i < 500; i++) all.add(pick.nextLong());
            for (long seed : all) for (int skip : new int[]{0, 37}) {
                DumpMonsters.monsterList = new ArrayList<>(); DumpMonsters.eliteMonsterList = new ArrayList<>();
                DumpMonsters.monsterRng = new Random(seed, skip);
                weak(2); strong(12); elites(10);
                ArrayList<String> bossList = new ArrayList<>();
                bossList.add("Automaton"); bossList.add("Collector"); bossList.add("Champ");
                java.util.Collections.shuffle(bossList, new java.util.Random(DumpMonsters.monsterRng.randomLong()));
                String bosses = String.join("|", bossList);
                strong(12); elites(10);
                w.println("SEED " + seed + " skip " + skip + " counter " + DumpMonsters.monsterRng.counter);
                w.println("M " + String.join("|", DumpMonsters.monsterList));
                w.println("E " + String.join("|", DumpMonsters.eliteMonsterList));
                w.println("B " + bosses);
            }
        }
    }
}
