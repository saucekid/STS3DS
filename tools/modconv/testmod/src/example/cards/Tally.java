package example.cards;
import basemod.abstracts.DynamicVariable;
import com.megacrit.cardcrawl.actions.common.GainBlockAction;
import com.megacrit.cardcrawl.cards.AbstractCard;
import com.megacrit.cardcrawl.characters.AbstractPlayer;
import com.megacrit.cardcrawl.dungeons.AbstractDungeon;
import com.megacrit.cardcrawl.monsters.AbstractMonster;
public class Tally extends ExampleCard {
    public Tally() { super("Tally", 1, CardType.SKILL, CardRarity.COMMON, CardTarget.SELF); baseMagicNumber = magicNumber = 2; }
    static int count(AbstractCard c) { return c.magicNumber * AbstractDungeon.player.hand.size(); }
    @Override public void use(AbstractPlayer p, AbstractMonster m) { addToBot(new GainBlockAction(p, p, count(this))); }
    @Override public void upgrade() { if (!upgraded) { upgradeName(); upgradeMagicNumber(1); } }
    /** What the card shows: 2 Block for every card in hand, itself too. */
    public static class Number extends DynamicVariable {
        @Override public String key() { return "example:Tally"; }
        @Override public boolean isModified(AbstractCard c) { return AbstractDungeon.player != null && AbstractDungeon.player.hand.contains(c); }
        @Override public int value(AbstractCard c) { return count(c); }
        @Override public int baseValue(AbstractCard c) { return c.baseMagicNumber; }
        @Override public boolean upgraded(AbstractCard c) { return c.upgradedMagicNumber; }
    }
}
