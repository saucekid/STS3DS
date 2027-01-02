package example.relics;
import basemod.abstracts.CustomRelic;
import com.badlogic.gdx.graphics.Texture;
import com.megacrit.cardcrawl.actions.common.*;
import com.megacrit.cardcrawl.actions.utility.UseCardAction;
import com.megacrit.cardcrawl.cards.AbstractCard;
import com.megacrit.cardcrawl.dungeons.AbstractDungeon;
import example.ExampleMod;
public class WarmStone extends CustomRelic {
    public static final String ID = ExampleMod.makeID("WarmStone");
    public WarmStone() { super(ID, new Texture(ExampleMod.relic("WarmStone.png")), new Texture(ExampleMod.relic("WarmStoneOutline.png")), RelicTier.COMMON, LandingSound.HEAVY); counter = 0; }
    @Override public void atBattleStart() { flash(); addToBot(new GainBlockAction(AbstractDungeon.player, AbstractDungeon.player, 4)); }
    @Override public void onUseCard(AbstractCard c, UseCardAction a) { if (++counter == 5) { counter = 0; flash(); addToBot(new DrawCardAction(AbstractDungeon.player, 1)); } }
    @Override public String getUpdatedDescription() { return DESCRIPTIONS[0] + 4 + DESCRIPTIONS[1]; }
}
