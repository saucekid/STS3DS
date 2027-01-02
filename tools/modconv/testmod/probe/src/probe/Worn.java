package probe;
import basemod.abstracts.*;
import basemod.helpers.CardModifierManager;
import com.megacrit.cardcrawl.actions.common.*;
import com.megacrit.cardcrawl.actions.utility.UseCardAction;
import com.megacrit.cardcrawl.cards.*;
import com.megacrit.cardcrawl.characters.AbstractPlayer;
import com.megacrit.cardcrawl.core.AbstractCreature;
import com.megacrit.cardcrawl.monsters.AbstractMonster;
// An Attack and Block card whose constructor puts two modifiers on it
public class Worn extends CustomCard {
    public Worn() {
        super("probe:Worn", "Worn", null, 1, "Deal !D! damage. Gain !B! Block. !M!", CardType.ATTACK, CardColor.RED, CardRarity.COMMON, CardTarget.ENEMY); baseDamage = 4; baseBlock = 5; baseMagicNumber = magicNumber = 1;
        CardModifierManager.addModifier(this, new Mark(2, 5)); CardModifierManager.addModifier(this, new Mark(1, 0));
    }
    @Override public void use(AbstractPlayer p, AbstractMonster m) { addToBot(new DamageAction(m, new DamageInfo(p, damage, damageTypeForTurn))); addToBot(new GainBlockAction(p, p, block)); }
    @Override public void upgrade() { if (!upgraded) { upgradeName(); upgradeDamage(2); } }
    public static class Mark extends AbstractCardModifier {
        int n;
        public Mark(int n, int priority) { this.n = n; this.priority = priority; }
        void say(String s, AbstractCard c) { ProbeMod.log += " " + s + n; }
        @Override public boolean isInherent(AbstractCard c) { return n < 3; }
        @Override public float modifyBaseDamage(float d, DamageInfo.DamageType t, AbstractCard c, AbstractMonster m) { return d + n; }
        @Override public float modifyDamage(float d, DamageInfo.DamageType t, AbstractCard c, AbstractMonster m) { return d * 2; }
        @Override public float modifyDamageFinal(float d, DamageInfo.DamageType t, AbstractCard c, AbstractMonster m) { return d + 0.5f; }
        @Override public float modifyBaseBlock(float b, AbstractCard c) { return b + n; }
        @Override public float modifyBlockFinal(float b, AbstractCard c) { return b + 1; }
        @Override public float modifyBaseMagic(float b, AbstractCard c) { return b + n; }
        @Override public String modifyName(String s, AbstractCard c) { return s + n; }
        @Override public void onUse(AbstractCard c, AbstractCreature t, UseCardAction a) { say("use", c); }
        @Override public void onDrawn(AbstractCard c) { say("drawn", c); }
        @Override public void onExhausted(AbstractCard c) { say("exhausted", c); }
        @Override public void onRetained(AbstractCard c) { say("retained", c); }
        @Override public void onRemove(AbstractCard c) { say("removed", c); }
        @Override public void onInitialApplication(AbstractCard c) { say("applied", c); }
        @Override public void atEndOfTurn(AbstractCard c, CardGroup g) { say("end", c); }
        @Override public void onOtherCardPlayed(AbstractCard c, AbstractCard o, CardGroup g) { say("other", c); }
        @Override public boolean onBattleStart(AbstractCard c) { say("battle", c); return false; }
        @Override public boolean canPlayCard(AbstractCard c) { return n != 9; }
        @Override public boolean removeAtEndOfTurn(AbstractCard c) { return n == 4; }
        @Override public boolean removeOnCardPlayed(AbstractCard c) { return n == 5; }
        @Override public String identifier(AbstractCard c) { return "mark" + n; }
        @Override public AbstractCardModifier makeCopy() { return new Mark(n, priority); }
    }
}
