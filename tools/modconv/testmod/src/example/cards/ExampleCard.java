package example.cards;
import basemod.abstracts.CustomCard;
import com.megacrit.cardcrawl.core.CardCrawlGame;
import com.megacrit.cardcrawl.localization.CardStrings;
import example.ExampleMod;
public abstract class ExampleCard extends CustomCard {
    protected final CardStrings strings;
    public ExampleCard(String name, int cost, CardType t, CardRarity r, CardTarget g) {
        super(ExampleMod.makeID(name), CardCrawlGame.languagePack.getCardStrings(ExampleMod.makeID(name)).NAME, ExampleMod.card(name + ".png"), cost,
              CardCrawlGame.languagePack.getCardStrings(ExampleMod.makeID(name)).DESCRIPTION, t, CardColor.RED, r, g);
        strings = CardCrawlGame.languagePack.getCardStrings(cardID);
    }
    protected void upgradeText() { if (strings.UPGRADE_DESCRIPTION != null) { rawDescription = strings.UPGRADE_DESCRIPTION; initializeDescription(); } }
}
