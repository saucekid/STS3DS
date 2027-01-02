package basemod.helpers;
import basemod.abstracts.AbstractCardModifier;
import com.megacrit.cardcrawl.cards.AbstractCard;
public class CardModifierManager {
    public static java.util.ArrayList<AbstractCardModifier> modifiers(AbstractCard c) { return null; } public static void addModifier(AbstractCard c, AbstractCardModifier m) {} public static void removeSpecificModifier(AbstractCard c, AbstractCardModifier m, boolean inherent) {}
    public static void removeModifiersById(AbstractCard c, String id, boolean inherent) {} public static boolean hasModifier(AbstractCard c, String id) { return false; } public static java.util.ArrayList<AbstractCardModifier> getModifiers(AbstractCard c, String id) { return null; } public static void removeAllModifiers(AbstractCard c, boolean inherent) {}
}
