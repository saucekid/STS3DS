package basemod.abstracts;
import com.megacrit.cardcrawl.actions.AbstractGameAction;
import com.megacrit.cardcrawl.actions.utility.UseCardAction;
import com.megacrit.cardcrawl.cards.*;
import com.megacrit.cardcrawl.core.AbstractCreature;
import com.megacrit.cardcrawl.monsters.AbstractMonster;
public abstract class AbstractCardModifier implements Comparable<AbstractCardModifier> {
    public int priority;
    public boolean removeOnCardPlayed(AbstractCard c) { return false; } public boolean removeAtEndOfTurn(AbstractCard c) { return false; } public boolean isInherent(AbstractCard c) { return false; }
    public float modifyBaseDamage(float d, DamageInfo.DamageType t, AbstractCard c, AbstractMonster m) { return d; } public float modifyDamage(float d, DamageInfo.DamageType t, AbstractCard c, AbstractMonster m) { return d; } public float modifyDamageFinal(float d, DamageInfo.DamageType t, AbstractCard c, AbstractMonster m) { return d; }
    public float modifyBaseBlock(float b, AbstractCard c) { return b; } public float modifyBlock(float b, AbstractCard c) { return b; } public float modifyBlockFinal(float b, AbstractCard c) { return b; } public float modifyBaseMagic(float n, AbstractCard c) { return n; }
    public String modifyDescription(String s, AbstractCard c) { return s; } public String modifyName(String s, AbstractCard c) { return s; }
    public void onUse(AbstractCard c, AbstractCreature t, UseCardAction a) {} public void onDrawn(AbstractCard c) {} public void onExhausted(AbstractCard c) {} public void onInitialApplication(AbstractCard c) {} public void onRemove(AbstractCard c) {}
    public void onApplyPowers(AbstractCard c) {} public void onCalculateCardDamage(AbstractCard c, AbstractMonster m) {} public void atEndOfTurn(AbstractCard c, CardGroup g) {} public void onOtherCardPlayed(AbstractCard c, AbstractCard o, CardGroup g) {} public void onRetained(AbstractCard c) {} public void onCardModified(AbstractCard c) {}
    public boolean canPlayCard(AbstractCard c) { return true; } public boolean shouldApply(AbstractCard c) { return true; } public boolean onBattleStart(AbstractCard c) { return false; } public String identifier(AbstractCard c) { return ""; }
    public abstract AbstractCardModifier makeCopy(); public int compareTo(AbstractCardModifier o) { return priority - o.priority; } public void addToBot(AbstractGameAction a) {} public void addToTop(AbstractGameAction a) {}
}
