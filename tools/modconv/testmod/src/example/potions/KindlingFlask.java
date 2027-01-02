package example.potions;
import basemod.abstracts.CustomPotion;
import com.megacrit.cardcrawl.actions.common.ApplyPowerAction;
import com.megacrit.cardcrawl.core.*;
import com.megacrit.cardcrawl.dungeons.AbstractDungeon;
import com.megacrit.cardcrawl.helpers.PowerTip;
import com.megacrit.cardcrawl.localization.PotionStrings;
import example.ExampleMod;
import example.powers.KindlePower;
public class KindlingFlask extends CustomPotion {
    public static final String ID = ExampleMod.makeID("KindlingFlask");
    private static final PotionStrings strings = CardCrawlGame.languagePack.getPotionString(ID);
    public KindlingFlask() { super(strings.NAME, ID, PotionRarity.COMMON, PotionSize.BOLT, PotionColor.FIRE); isThrown = false; targetRequired = false; initializeData(); }
    @Override public void initializeData() { potency = getPotency(); description = strings.DESCRIPTIONS[0] + potency + strings.DESCRIPTIONS[1]; tips.clear(); tips.add(new PowerTip(name, description)); }
    @Override public void use(AbstractCreature target) { AbstractCreature p = AbstractDungeon.player; addToBot(new ApplyPowerAction(p, p, new KindlePower(p, potency), potency)); }
    @Override public int getPotency(int ascension) { return 2; }
    @Override public com.megacrit.cardcrawl.potions.AbstractPotion makeCopy() { return new KindlingFlask(); }
}
