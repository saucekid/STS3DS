package basemod.abstracts;
import com.megacrit.cardcrawl.cards.AbstractCard;
public abstract class DynamicVariable {
    public abstract String key(); public abstract boolean isModified(AbstractCard c); public abstract int value(AbstractCard c); public abstract int baseValue(AbstractCard c); public abstract boolean upgraded(AbstractCard c);
}
