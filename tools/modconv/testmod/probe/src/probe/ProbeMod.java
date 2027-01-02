package probe;
import basemod.BaseMod;
import basemod.abstracts.*;
import basemod.interfaces.*;
import com.evacipated.cardcrawl.modthespire.lib.SpireInitializer;
import com.megacrit.cardcrawl.cards.*;
import com.megacrit.cardcrawl.characters.AbstractPlayer;
import com.megacrit.cardcrawl.characters.AbstractPlayer.PlayerClass;
import com.megacrit.cardcrawl.core.AbstractCreature;
import com.megacrit.cardcrawl.dungeons.AbstractDungeon;
import com.megacrit.cardcrawl.monsters.AbstractMonster;
import com.megacrit.cardcrawl.potions.AbstractPotion;
import com.megacrit.cardcrawl.powers.AbstractPower;
import com.megacrit.cardcrawl.relics.AbstractRelic;
import com.megacrit.cardcrawl.rooms.AbstractRoom;
import java.util.ArrayList;
// For tests only: writes down every event BaseMod sends, in order
@SpireInitializer
public class ProbeMod implements EditCardsSubscriber, PostInitializeSubscriber, CustomSavable<ArrayList<String>>,
        OnStartBattleSubscriber, OnCardUseSubscriber, OnPlayerDamagedSubscriber, OnPlayerLoseBlockSubscriber, PostDrawSubscriber, PostExhaustSubscriber, PostEnergyRechargeSubscriber, OnPlayerTurnStartSubscriber, OnPlayerTurnStartPostDrawSubscriber, PreMonsterTurnSubscriber, PostPowerApplySubscriber, OnPowersModifiedSubscriber, PrePotionUseSubscriber, PostPotionUseSubscriber, PotionGetSubscriber, RelicGetSubscriber, MaxHPChangeSubscriber, PostBattleSubscriber, PostCreateStartingDeckSubscriber, PostCreateStartingRelicsSubscriber, StartActSubscriber, StartGameSubscriber, PreStartGameSubscriber, PostDungeonInitializeSubscriber, PostDeathSubscriber, PostCampfireSubscriber {
    public static String log = "log:";
    public static boolean asleep = false;
    public ProbeMod() { BaseMod.subscribe(this); }
    public static void initialize() { new ProbeMod(); }
    public void receiveEditCards() { BaseMod.addCard(new Worn()); BaseMod.addCard(new Nap()); }
    public void receivePostInitialize() { BaseMod.addSaveField("probe", this); }
    @Override public ArrayList<String> onSave() { ArrayList<String> l = new ArrayList<>(); l.add(log); l.add("a=b|c%;d"); return l; }
    @Override public void onLoad(ArrayList<String> l) { log = "log: loaded " + l.get(1) + " " + l.size(); }
    @Override public void receiveOnBattleStart(AbstractRoom r) { log += " OnStartBattle:" + ""; }
    @Override public void receiveCardUsed(AbstractCard c) { log += " OnCardUse:" + c.cardID; }
    @Override public int receiveOnPlayerDamaged(int n, DamageInfo i) { log += " OnPlayerDamaged:" + n + "," + i.output; return n - 1; }
    @Override public int receiveOnPlayerLoseBlock(int n) { log += " OnPlayerLoseBlock:" + n; return n; }
    @Override public void receivePostDraw(AbstractCard c) { log += " PostDraw:" + c.cardID; }
    @Override public void receivePostExhaust(AbstractCard c) { log += " PostExhaust:" + c.cardID; }
    @Override public void receivePostEnergyRecharge() { log += " PostEnergyRecharge:" + ""; }
    @Override public void receiveOnPlayerTurnStart() { log += " OnPlayerTurnStart:" + ""; }
    @Override public void receiveOnPlayerTurnStartPostDraw() { log += " OnPlayerTurnStartPostDraw:" + ""; }
    @Override public boolean receivePreMonsterTurn(AbstractMonster m) { log += " PreMonsterTurn:" + m.id; return !asleep; }
    @Override public void receivePostPowerApplySubscriber(AbstractPower p, AbstractCreature t, AbstractCreature s) { log += " PostPowerApply:" + p.ID + "," + t.isPlayer; }
    @Override public void receivePowersModified() { log += " OnPowersModified:" + ""; }
    @Override public void receivePrePotionUse(AbstractPotion p) { log += " PrePotionUse:" + p.ID + "," + p.getPotency(); }
    @Override public void receivePostPotionUse(AbstractPotion p) { log += " PostPotionUse:" + p.ID; }
    @Override public void receivePotionGet(AbstractPotion p) { log += " PotionGet:" + p.ID; }
    @Override public void receiveRelicGet(AbstractRelic r) { log += " RelicGet:" + r.relicId; }
    @Override public int receiveMaxHPChange(int n) { log += " MaxHPChange:" + n; return n * 2; }
    @Override public void receivePostBattle(AbstractRoom r) { log += " PostBattle:" + ""; }
    @Override public void receivePostCreateStartingDeck(AbstractPlayer.PlayerClass c, CardGroup g) { log += " PostCreateStartingDeck:" + ""; g.removeCard("Bash"); g.addToTop(new Worn()); g.group.add(new Worn()); }
    @Override public void receivePostCreateStartingRelics(AbstractPlayer.PlayerClass c, ArrayList<String> r) { log += " PostCreateStartingRelics:" + ""; r.add("Anchor"); }
    @Override public void receiveStartAct() { log += " StartAct:" + ""; }
    @Override public void receiveStartGame() { log += " StartGame:" + ""; AbstractDungeon.player.gold += 7; }
    @Override public void receivePreStartGame() { log += " PreStartGame:" + ""; }
    @Override public void receivePostDungeonInitialize() { log += " PostDungeonInitialize:" + ""; }
    @Override public void receivePostDeath() { log += " PostDeath:" + ""; }
    @Override public boolean receivePostCampfire() { log += " PostCampfire:" + ""; return false; }
}
