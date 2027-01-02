package example.relics;
import basemod.abstracts.*;
import com.badlogic.gdx.graphics.Texture;
import com.megacrit.cardcrawl.actions.common.GainBlockAction;
import com.megacrit.cardcrawl.dungeons.AbstractDungeon;
import example.ExampleMod;
public class Ledger extends CustomRelic implements CustomSavable<Integer> {
    public static final String ID = ExampleMod.makeID("Ledger");
    private int won = 0;
    public Ledger() { super(ID, new Texture(ExampleMod.relic("Ledger.png")), new Texture(ExampleMod.relic("LedgerOutline.png")), RelicTier.UNCOMMON, LandingSound.FLAT); }
    @Override public void onVictory() { won++; }
    @Override public void atBattleStart() { if (won > 0) { flash(); addToBot(new GainBlockAction(AbstractDungeon.player, AbstractDungeon.player, won)); } }
    @Override public Integer onSave() { return won; }
    @Override public void onLoad(Integer n) { won = n; }
    @Override public String getUpdatedDescription() { return DESCRIPTIONS[0]; }
}
