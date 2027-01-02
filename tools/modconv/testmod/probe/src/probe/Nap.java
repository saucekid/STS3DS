package probe;
import basemod.abstracts.CustomCard;
import basemod.helpers.CardModifierManager;
import com.megacrit.cardcrawl.cards.AbstractCard;
import com.megacrit.cardcrawl.characters.AbstractPlayer;
import com.megacrit.cardcrawl.monsters.AbstractMonster;
// Puts a modifier of each kind on the first card in hand, by what its magic number says; 20: the monsters sleep
public class Nap extends CustomCard {
    public Nap() { super("probe:Nap", "Nap", null, 0, "!M!", CardType.SKILL, CardColor.RED, CardRarity.COMMON, CardTarget.SELF); baseMagicNumber = magicNumber = 20; }
    @Override public void use(AbstractPlayer p, AbstractMonster m) {
        if (magicNumber == 20) { ProbeMod.asleep = true; return; }
        AbstractCard c = p.hand.group.get(0);
        if (magicNumber == 21) { CardModifierManager.removeAllModifiers(c, false); return; }
        if (magicNumber == 22) { CardModifierManager.removeModifiersById(c, "mark1", true); return; }
        CardModifierManager.addModifier(c, new Worn.Mark(magicNumber, 1));
        ProbeMod.log += " has" + CardModifierManager.modifiers(c).size() + CardModifierManager.hasModifier(c, "mark" + magicNumber);
    }
    @Override public void upgrade() {}
}
