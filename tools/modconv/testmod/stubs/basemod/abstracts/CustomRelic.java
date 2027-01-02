package basemod.abstracts;
public abstract class CustomRelic extends com.megacrit.cardcrawl.relics.AbstractRelic {
    public CustomRelic(String id, com.badlogic.gdx.graphics.Texture t, com.badlogic.gdx.graphics.Texture o, RelicTier tier, LandingSound s) { super(id, "", tier, s); }
    public com.megacrit.cardcrawl.relics.AbstractRelic makeCopy() { return null; }
}
