package example.modifiers;
import basemod.abstracts.AbstractCardModifier;
import com.megacrit.cardcrawl.cards.*;
import com.megacrit.cardcrawl.monsters.AbstractMonster;
public class HonedModifier extends AbstractCardModifier {
    public static final String ID = "example:Honed";
    private final int amount;
    public HonedModifier(int amount) { this.amount = amount; }
    @Override public float modifyBaseDamage(float d, DamageInfo.DamageType t, AbstractCard c, AbstractMonster m) { return d + amount; }
    @Override public String modifyDescription(String s, AbstractCard c) { return "example:Honed " + amount + ". NL " + s; }
    @Override public boolean shouldApply(AbstractCard c) { return c.type == AbstractCard.CardType.ATTACK; }
    @Override public boolean removeOnCardPlayed(AbstractCard c) { return true; }
    @Override public String identifier(AbstractCard c) { return ID; }
    @Override public AbstractCardModifier makeCopy() { return new HonedModifier(amount); }
}
