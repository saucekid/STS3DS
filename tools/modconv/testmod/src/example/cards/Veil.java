package example.cards;
import com.megacrit.cardcrawl.actions.AbstractGameAction;
import com.megacrit.cardcrawl.actions.common.*;
import com.megacrit.cardcrawl.actions.unique.*;
import com.megacrit.cardcrawl.cards.DamageInfo;
import com.megacrit.cardcrawl.characters.AbstractPlayer;
import com.megacrit.cardcrawl.monsters.AbstractMonster;
import com.megacrit.cardcrawl.powers.*;
public class Veil extends ExampleCard {
    public Veil() { super("Veil", 2, CardType.SKILL, CardRarity.RARE, CardTarget.SELF); exhaust = true; }
    @Override public void use(AbstractPlayer p, AbstractMonster m) { addToBot(new ApplyPowerAction(p, p, new IntangiblePlayerPower(p, 1), 1)); }
    @Override public void upgrade() { if (!upgraded) { upgradeName(); upgradeBaseCost(1); } }
}
