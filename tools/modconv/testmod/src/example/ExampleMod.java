package example;
import basemod.BaseMod;
import basemod.helpers.RelicType;
import basemod.interfaces.*;
import com.badlogic.gdx.graphics.Color;
import com.evacipated.cardcrawl.modthespire.lib.SpireInitializer;
import com.megacrit.cardcrawl.localization.*;
import example.cards.*;
import example.potions.*;
import example.relics.*;
@SpireInitializer
public class ExampleMod implements EditCardsSubscriber, EditRelicsSubscriber, EditStringsSubscriber, EditKeywordsSubscriber, PostInitializeSubscriber {
    public static final String ID = "example";
    public static String makeID(String s) { return ID + ":" + s; }
    public static String card(String f) { return ID + "Resources/images/cards/" + f; }
    public static String power(String f) { return ID + "Resources/images/powers/" + f; }
    public static String relic(String f) { return ID + "Resources/images/relics/" + f; }
    public ExampleMod() { BaseMod.subscribe(this); }
    public static void initialize() { new ExampleMod(); }
    public void receiveEditStrings() {
        for (String k : new String[]{"Card", "Power", "Relic", "Potion"}) {
            Class<?> c = k.equals("Card") ? CardStrings.class : k.equals("Power") ? PowerStrings.class : k.equals("Relic") ? RelicStrings.class : PotionStrings.class;
            BaseMod.loadCustomStringsFile(c, ID + "Resources/localization/eng/" + k + "Strings.json");
        }
    }
    public void receiveEditCards() {
        BaseMod.addCard(new SparkStrike()); BaseMod.addCard(new ChainSweep()); BaseMod.addCard(new Siphon());
        BaseMod.addCard(new Kindle()); BaseMod.addCard(new SecondHelping());
        BaseMod.addCard(new Whet()); BaseMod.addCard(new Veil()); BaseMod.addCard(new Bide());
        BaseMod.addCard(new Hone()); BaseMod.addCard(new Tally()); BaseMod.addDynamicVariable(new Tally.Number());
    }
    public void receiveEditRelics() { BaseMod.addRelic(new WarmStone(), RelicType.SHARED); BaseMod.addRelic(new HeavyLamp(), RelicType.SHARED); BaseMod.addRelic(new Ledger(), RelicType.SHARED); }
    public void receiveEditKeywords() { BaseMod.addKeyword(ID, "Honed", new String[]{"honed"}, "A Honed Attack deals that much more damage, the next time it is played."); }
    public void receivePostInitialize() { BaseMod.addPotion(KindlingFlask.class, Color.ORANGE, Color.SCARLET, null, KindlingFlask.ID); }
}
