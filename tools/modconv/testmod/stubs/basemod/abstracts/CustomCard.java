package basemod.abstracts;
public abstract class CustomCard extends com.megacrit.cardcrawl.cards.AbstractCard {
    public CustomCard(String id, String name, String img, int cost, String raw, CardType t, CardColor c, CardRarity r, CardTarget g) { super(id, name, "", cost, raw, t, c, r, g); }
    public com.megacrit.cardcrawl.cards.AbstractCard makeCopy() { return null; }
}
