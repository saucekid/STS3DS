package basemod;
import com.badlogic.gdx.graphics.Color;
import basemod.abstracts.*;
import basemod.interfaces.ISubscriber;
// Signatures only, for compiling the test mods without BaseMod itself. Never shipped.
public class BaseMod {
    public static int MAX_HAND_SIZE;
    public static void subscribe(ISubscriber o) {}
    public static void unsubscribe(ISubscriber o) {}
    public static void addCard(com.megacrit.cardcrawl.cards.AbstractCard c) {}
    public static void addRelic(com.megacrit.cardcrawl.relics.AbstractRelic r, basemod.helpers.RelicType t) {}
    public static void addDynamicVariable(DynamicVariable v) {}
    public static void addKeyword(String modID, String proper, String[] names, String description) {}
    public static void addPotion(Class<? extends com.megacrit.cardcrawl.potions.AbstractPotion> c, Color liquid, Color hybrid, Color spots, String id) {}
    public static <T> void addSaveField(String key, CustomSavableRaw o) {}
    public static void loadCustomStringsFile(Class<?> c, String path) {}
}
