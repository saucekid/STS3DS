// Ragdoll Physics in a fight (src/spine/ragdoll.h; on with the converted mod): who is thrown, for how long, and where it is drawn. Included inside Screen.
void dollMake(const Creature* cr) {
    Anim& a = animOf(cr); const auto& o = modui::g_rag; const bool orb = cr->id == "BronzeOrb";   // a picture, not a skeleton
    if (!o.on || a.doll || (cr->isPlayer && !o.player) || (orb ? !o.image : !a.sk)) return;
    const float x = baseX(cr) / kFieldScale, y = (180 - baseFloor(cr)) / kFieldScale;              // up from the player's feet
    a.doll = std::make_shared<ragdoll::Doll>(); a.doll->top = 184 / kFieldScale;
    static const char* const kWho[] = {"Ironclad", "TheSilent", "Defect", "Watcher"};
    a.doll->make(orb ? nullptr : a.sk.get(), cr->isPlayer ? kWho[(int)c->cls] : cr->id, x, orb ? y + img(g_ftue, spr::ftue::orb).subtex->height / 2.0f / kFieldScale : y, cr->id == "TheGuardian" ? y + 100 : cr->id == "Cultist" ? y + 20 : 20, kSpineScale * a.k / kFieldScale,
                 cr->isPlayer && c->playerFlip ? -1 : 1, (float)cr->overHit, cr->isPlayer, baseX(&c->player) / kFieldScale, o);
    if (!cr->isPlayer) { a.deathT = 2.5f; a.deathA = 1; }
}
void dollTick(const Creature* cr, Anim& a) {
    auto& d = *a.doll; d.step(); if (cr->isPlayer) return;
    if (cr->id == "Exploder" && !d.burst && (d.age >= 2.5f || a.deathT < 1.2f)) { d.burst = true; explodeAt(d.m.x * kFieldScale, 180 - d.m.y * kFieldScale); a.deathT = std::min(a.deathT, 0.3f); }
    const bool still = d.settled(); if (still && modui::g_rag.quick) a.deathT = std::min(a.deathT, 0.5f);
    if (still || d.age >= 6) a.deathT -= 1.0f / 60;
    if (a.deathT < 1.2f) a.deathA += (0 - a.deathA) * (3.0f / 60);
    if (a.deathT <= 0) a.doll.reset();
}
// Saved by a Fairy in a Bottle or the Lizard Tail: the fight waits until the player lies still, then they stand again
bool dollWait() {
    Anim& a = animOf(&c->player); if (!a.doll || c->player.isDead) return false;
    if (a.doll->age < 5 && (a.doll->age < 0.1f || !a.doll->settled())) return true;
    a.doll.reset(); if (a.sk) a.sk->setToSetupPose();
    return false;
}
void dollOrb(const ragdoll::Doll& d, float alpha, float z) {
    C2D_ImageTint t; C2D_AlphaImageTint(&t, alpha); C2D_DrawImageAtRotated(img(g_ftue, spr::ftue::orb), d.m.x * kFieldScale, 180 - d.m.y * kFieldScale, z, -d.m.rot * ragdoll::kRad, &t, 1, 1);
}
