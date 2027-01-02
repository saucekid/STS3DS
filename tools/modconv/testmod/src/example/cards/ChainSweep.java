package example.cards;
import com.megacrit.cardcrawl.actions.AbstractGameAction;
import com.megacrit.cardcrawl.actions.common.*;
import com.megacrit.cardcrawl.cards.DamageInfo;
import com.megacrit.cardcrawl.characters.AbstractPlayer;
import com.megacrit.cardcrawl.dungeons.AbstractDungeon;
import com.megacrit.cardcrawl.monsters.AbstractMonster;
import com.megacrit.cardcrawl.powers.*;
public class ChainSweep extends ExampleCard {
    public ChainSweep() { super("ChainSweep", 2, CardType.ATTACK, CardRarity.UNCOMMON, CardTarget.ALL_ENEMY); baseDamage = 9; isMultiDamage = true; baseMagicNumber = magicNumber = 3; }
    @Override public void use(AbstractPlayer p, AbstractMonster m) {
        addToBot(new DamageAllEnemiesAction(p, multiDamage, damageTypeForTurn, AbstractGameAction.AttackEffect.SLASH_HORIZONTAL));
        int alive = 0;
        for (AbstractMonster mo : AbstractDungeon.getCurrRoom().monsters.monsters) if (!mo.isDeadOrEscaped()) alive++;
        if (alive > 0) addToBot(new GainBlockAction(p, p, alive * magicNumber));
    }
    @Override public void upgrade() { if (!upgraded) { upgradeName(); upgradeDamage(3); upgradeMagicNumber(1); } }
}
