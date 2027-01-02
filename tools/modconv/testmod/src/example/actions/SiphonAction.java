package example.actions;
import com.megacrit.cardcrawl.actions.AbstractGameAction;
import com.megacrit.cardcrawl.actions.common.*;
import com.megacrit.cardcrawl.cards.DamageInfo;
import com.megacrit.cardcrawl.core.*;
public class SiphonAction extends AbstractGameAction {
    public SiphonAction(AbstractCreature source, AbstractCreature target, int amount) { setValues(target, source, amount); actionType = ActionType.DAMAGE; duration = Settings.ACTION_DUR_FAST; }
    @Override public void update() {
        if (duration == Settings.ACTION_DUR_FAST && target != null) {
            int before = target.currentHealth;
            target.damage(new DamageInfo(source, amount, DamageInfo.DamageType.HP_LOSS));
            int lost = before - target.currentHealth;
            if (lost > 0) addToTop(new GainBlockAction(source, source, lost));
        }
        tickDuration();
    }
}
