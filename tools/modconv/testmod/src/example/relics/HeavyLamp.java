package example.relics;
import basemod.abstracts.CustomRelic;
import com.badlogic.gdx.graphics.Texture;
import com.megacrit.cardcrawl.dungeons.AbstractDungeon;
import example.ExampleMod;
public class HeavyLamp extends CustomRelic {
    public static final String ID = ExampleMod.makeID("HeavyLamp");
    public HeavyLamp() { super(ID, new Texture(ExampleMod.relic("HeavyLamp.png")), new Texture(ExampleMod.relic("HeavyLampOutline.png")), RelicTier.BOSS, LandingSound.CLINK); }
    @Override public void onEquip() { AbstractDungeon.player.energy.energyMaster++; }
    @Override public void onUnequip() { AbstractDungeon.player.energy.energyMaster--; }
    @Override public String getUpdatedDescription() { return DESCRIPTIONS[0]; }
}
