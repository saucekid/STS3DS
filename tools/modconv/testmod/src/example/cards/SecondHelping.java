package example.cards;
import com.megacrit.cardcrawl.actions.AbstractGameAction;
import com.megacrit.cardcrawl.actions.common.*;
import com.megacrit.cardcrawl.cards.DamageInfo;
import com.megacrit.cardcrawl.characters.AbstractPlayer;
import com.megacrit.cardcrawl.dungeons.AbstractDungeon;
import com.megacrit.cardcrawl.monsters.AbstractMonster;
import com.megacrit.cardcrawl.powers.*;
public class SecondHelping extends ExampleCard {
    public SecondHelping() { super("SecondHelping", 1, CardType.SKILL, CardRarity.COMMON, CardTarget.SELF); baseBlock = 6; }
    @Override public void use(AbstractPlayer p, AbstractMonster m) {
        addToBot(new GainBlockAction(p, p, block));
        final int skills = (int) p.hand.group.stream().filter(c -> c != this && c.type == CardType.SKILL).count();
        addToBot(new AbstractGameAction() { public void update() { if (skills >= 2) addToTop(new DrawCardAction(p, upgraded ? 2 : 1)); isDone = true; } });
    }
    @Override public void upgrade() { if (!upgraded) { upgradeName(); upgradeBlock(2); upgradeText(); } }
}
