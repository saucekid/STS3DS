package example.cards;
import basemod.helpers.CardModifierManager;
import com.megacrit.cardcrawl.actions.AbstractGameAction;
import com.megacrit.cardcrawl.cards.AbstractCard;
import com.megacrit.cardcrawl.characters.AbstractPlayer;
import com.megacrit.cardcrawl.monsters.AbstractMonster;
import example.modifiers.HonedModifier;
public class Hone extends ExampleCard {
    public Hone() { super("Hone", 0, CardType.SKILL, CardRarity.UNCOMMON, CardTarget.SELF); baseMagicNumber = magicNumber = 3; }
    @Override public void use(AbstractPlayer p, AbstractMonster m) {
        final int n = magicNumber;
        addToBot(new AbstractGameAction() { public void update() { for (AbstractCard c : p.hand.group) CardModifierManager.addModifier(c, new HonedModifier(n)); isDone = true; } });
    }
    @Override public void upgrade() { if (!upgraded) { upgradeName(); upgradeMagicNumber(2); } }
}
