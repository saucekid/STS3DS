package example.powers;
import com.badlogic.gdx.graphics.Texture;
import com.megacrit.cardcrawl.actions.common.*;
import com.megacrit.cardcrawl.actions.utility.UseCardAction;
import com.megacrit.cardcrawl.cards.*;
import com.megacrit.cardcrawl.core.*;
import com.megacrit.cardcrawl.localization.PowerStrings;
import com.megacrit.cardcrawl.powers.*;
import example.ExampleMod;
public class KindlePower extends AbstractPower {
    public static final String POWER_ID = ExampleMod.makeID("Kindle");
    private static final PowerStrings strings = CardCrawlGame.languagePack.getPowerStrings(POWER_ID);
    private int attacks = 0;
    public KindlePower(AbstractCreature owner, int amount) {
        name = strings.NAME; ID = POWER_ID; this.owner = owner; this.amount = amount; type = PowerType.BUFF; img = new Texture(ExampleMod.power("Kindle.png")); updateDescription();
    }
    @Override public void atStartOfTurn() { attacks = 0; }
    @Override public void onUseCard(AbstractCard card, UseCardAction action) {
        if (card.type == AbstractCard.CardType.ATTACK && ++attacks % 2 == 0) { flash(); addToBot(new ApplyPowerAction(owner, owner, new StrengthPower(owner, amount), amount)); }
    }
    @Override public void updateDescription() { description = strings.DESCRIPTIONS[0] + amount + strings.DESCRIPTIONS[1]; }
}
