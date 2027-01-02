// src/spine against the game's own Spine runtime: local/golden/spine.txt (tools/gen_golden_spine.sh, from the user's jar)
// holds world vertices of every drawn attachment at sampled times of each creature's idle loop. Skipped when the golden
// file or sts-assets are missing (both are game-derived and git-ignored).
//   build\host\test_spine.exe [golden] [--verbose]
#include "spine/spine.h"
#include "spine/anim_state.h"
#include "spine/ragdoll.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// A scenario of tools/java/DumpSpine.java (see there), replayed through spine::AnimationState at 60 fps.
struct Script {
    std::vector<std::vector<std::string>> cmds;
    size_t ci = 0; int frame = 0;
    std::unique_ptr<spine::AnimationStateData> sd;
    std::unique_ptr<spine::AnimationState> st;
    spine::TrackEntry* last = nullptr;
    bool half = false; int fired = 0, passed = 0;   // half: every other step passed over, as a step that is not drawn (pace.h)
    void parse(const std::string& text) {
        std::stringstream ss(text); std::string c;
        while (std::getline(ss, c, ',')) {
            std::istringstream in(c); std::vector<std::string> t; std::string w;
            while (in >> w) { for (char& ch : w) if (ch == '+') ch = ' '; t.push_back(w); }
            if (!t.empty()) cmds.push_back(t);
        }
    }
    // Runs frames up to and including `upto`.
    void run(spine::Skeleton& sk, int upto) {
        for (; frame <= upto; frame++) {
            while (ci < cmds.size()) {
                const auto& t = cmds[ci];
                if (t[0][0] == '@') { if (std::atoi(t[0].c_str() + 1) > frame) break; ci++; continue; }
                ci++;
                if (t[0] == "mix") sd->setMix(t[1].c_str(), t[2].c_str(), std::stof(t[3]));
                else if (t[0] == "set") last = st->setAnimation(t[1].c_str(), t[2] == "loop");
                else if (t[0] == "add") last = st->addAnimation(t[1].c_str(), t[2] == "loop", std::stof(t[3]));
                else if (t[0] == "ets" && last) last->timeScale = std::stof(t[1]);
            }
            st->update(1 / 60.0f);
            if (half && (frame & 1) && frame != upto && st->pass()) passed++;
            else { st->apply(sk); sk.finish(); }
            fired += st->fired;
        }
    }
};

static bool readFile(const std::string& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::stringstream ss; ss << f.rdbuf(); out = ss.str(); return true;
}

int main(int argc, char** argv) {
    const char* goldenPath = argc > 1 && argv[1][0] != '-' ? argv[1] : "local/golden/spine.txt";
    bool verbose = false;
    for (int i = 1; i < argc; i++) if (!std::strcmp(argv[i], "--verbose")) verbose = true;
    std::ifstream g(goldenPath);
    if (!g) { std::printf("spine: %s missing (tools/gen_golden_spine.sh), skipped\n", goldenPath); return 0; }
    struct Loaded { spine::Atlas atlas; spine::SkeletonData data; std::unique_ptr<spine::Skeleton> sk; };
    std::map<std::string, std::unique_ptr<Loaded>> cache;
    Loaded* cur = nullptr; const spine::Animation* anim = nullptr; std::string curName, animName;
    std::string line;
    int samples = 0, attachments = 0, vertices = 0, bad = 0, failures = 0, uvBad = 0;
    float uvErr = 0;
    float worst = 0; std::string worstWhere;
    std::map<std::string, float> worstPer, badSlots;
    size_t di = 0; float t = 0;
    std::unique_ptr<Script> script, twin; std::unique_ptr<spine::Skeleton> twinSk; int scripts = 0, passed = 0; float twinWorst = 0;
    while (std::getline(g, line)) {
        if (line.empty()) continue;
        std::istringstream in(line.substr(2));
        char tag = line[0];
        if (tag == 'K' || tag == 'M') {
            std::string dir; float dur = 0; in >> dir;
            if (tag == 'K') in >> animName >> dur;
            else { std::getline(in, animName); animName = "script#" + std::to_string(++scripts); }
            std::string scriptText = line.substr(2 + dir.size() + 1);
            curName = dir;
            auto& slot = cache[dir];
            if (!slot) {
                slot = std::make_unique<Loaded>();
                std::string js, at;
                if (!readFile(dir + "/skeleton.json", js) || !readFile(dir + "/skeleton.atlas", at)) { std::printf("spine: %s missing, skipped\n", dir.c_str()); return 0; }
                std::string err;
                if (!slot->atlas.parse(at.data(), at.size()) || !slot->data.load(js.data(), js.size(), slot->atlas, &err)) {
                    std::printf("FAIL load %s: %s\n", dir.c_str(), err.c_str()); return 1;
                }
                slot->sk = std::make_unique<spine::Skeleton>(slot->data);
            }
            cur = slot.get();
            script.reset();
            if (tag == 'M') {
                script = std::make_unique<Script>();
                script->parse(scriptText);
                script->sd = std::make_unique<spine::AnimationStateData>(cur->data);
                script->st = std::make_unique<spine::AnimationState>(*script->sd);
                cur->sk = std::make_unique<spine::Skeleton>(cur->data);   // fresh, stateful
                cur->sk->setToSetupPose();
                twin = std::make_unique<Script>(); twin->half = true; twin->parse(scriptText);
                twin->sd = std::make_unique<spine::AnimationStateData>(cur->data); twin->st = std::make_unique<spine::AnimationState>(*twin->sd);
                twinSk = std::make_unique<spine::Skeleton>(cur->data); twinSk->setToSetupPose();
                anim = nullptr;
                continue;
            }
            anim = cur->data.findAnimation(animName.c_str());
            if (!anim) { std::printf("FAIL %s: no animation %s\n", dir.c_str(), animName.c_str()); return 1; }
            if (std::fabs(anim->duration - dur) > 0.002f) { std::printf("FAIL %s %s duration %.3f vs %.3f\n", dir.c_str(), animName.c_str(), anim->duration, dur); failures++; }
        } else if (tag == 'T') {
            in >> t;
            if (script) {
                script->run(*cur->sk, (int)t);
                passed -= twin->passed; twin->run(*twinSk, (int)t); passed += twin->passed;
                const auto &a = cur->sk->world, &b = twinSk->world;
                if (a.size() != b.size() || script->fired != twin->fired) { std::printf("FAIL %s t=%.0f: passing over steps: %zu vs %zu vertices, %d vs %d events\n", animName.c_str(), t, a.size() / 2, b.size() / 2, script->fired, twin->fired); failures++; }
                else for (size_t i = 0; i < a.size(); i++) twinWorst = std::fmax(twinWorst, std::fabs(a[i] - b[i]));
            }
            else cur->sk->pose(anim, t);
            di = 0; samples++;
        } else if (tag == 'D' && script && verbose) {
            const spine::TrackEntry* e = script->st->current();
            char mine[200] = "-";
            if (e) std::snprintf(mine, sizeof mine, "%s %.3f %.3f %.3f %.3f %s %.3f", e->animation->name.c_str(), e->time, e->lastTime, e->mixTime, e->mixDuration,
                                 e->previous ? e->previous->animation->name.c_str() : "-", e->previous ? e->previous->time : 0.0f);
            std::printf("  D %s f%d game: %s | mine: %s\n", animName.c_str(), (int)t, line.c_str() + 2, mine);
        } else if (tag == 'S') {
            std::string slot, att; in >> slot >> att;
            const auto& items = cur->sk->drawList();
            std::string key = curName.substr(curName.rfind('/') + 1) + " " + animName;
            if (di >= items.size() || items[di].attachment->name != att) {
                if (failures++ < 12) std::printf("FAIL %s t=%.3f draw %zu: expected %s/%s, got %s\n", key.c_str(), t, di, slot.c_str(), att.c_str(),
                                                 di < items.size() ? items[di].attachment->name.c_str() : "(end)");
                std::getline(g, line); std::getline(g, line); di++; continue;
            }
            float r, gg, b, a; in >> r >> gg >> b >> a;
            std::getline(g, line);
            std::istringstream vs(line.substr(1));
            std::string uline; std::getline(g, uline);
            std::vector<float> guv; { std::istringstream us(uline.substr(1)); float q; while (us >> q) guv.push_back(q); }
            const spine::DrawItem& it = items[di];
            float err = 0; int n = 0; float x, y;
            // Region corners come out in an order that depends on the atlas rotation in the game's runtime: compare
            // them as a set. Mesh vertices keep the file order.
            bool region = it.attachment->type == spine::AttachmentType::Region;
            while (vs >> x >> y) {
                if (n < it.vertexCount) {
                    float best = 3e38f; int bm = n;
                    for (int m = region ? 0 : n; m < (region ? it.vertexCount : n + 1); m++) {
                        float ex = cur->sk->world[(it.firstVertex + m) * 2] - x, ey = cur->sk->world[(it.firstVertex + m) * 2 + 1] - y;
                        float e = std::sqrt(ex * ex + ey * ey);
                        if (e < best) { best = e; bm = m; }
                    }
                    err = std::fmax(err, best);
                    if ((size_t)n * 2 + 1 < guv.size()) {
                        float du = std::fabs(it.attachment->uvs[bm * 2] - guv[n * 2]), dv = std::fabs(it.attachment->uvs[bm * 2 + 1] - guv[n * 2 + 1]);
                        uvErr = std::fmax(uvErr, std::fmax(du, dv));
                        if (std::fmax(du, dv) > 0.002f && uvBad++ < 6) std::printf("FAIL %s %s uv %d: %.4f %.4f vs %.4f %.4f\n", key.c_str(), att.c_str(), n,
                            it.attachment->uvs[bm * 2], it.attachment->uvs[bm * 2 + 1], guv[n * 2], guv[n * 2 + 1]);
                    }
                }
                n++;
            }
            float cerr = std::fmax(std::fmax(std::fabs(it.color.r / it.attachment->color.r - r), std::fabs(it.color.g / it.attachment->color.g - gg)),
                                   std::fmax(std::fabs(it.color.b / it.attachment->color.b - b), std::fabs(it.color.a / it.attachment->color.a - a)));
            if (n != it.vertexCount) { if (failures++ < 12) std::printf("FAIL %s %s vertex count %d vs %d\n", key.c_str(), att.c_str(), it.vertexCount, n); }
            if (cerr > 0.01f) { if (failures++ < 12) std::printf("FAIL %s t=%.3f %s colour off by %.3f\n", key.c_str(), t, att.c_str(), cerr); }
            attachments++; vertices += n;
            worstPer[key] = std::fmax(worstPer[key], err);
            if (err > worst) { worst = err; char w[256]; std::snprintf(w, sizeof w, "%s t=%.3f %s/%s", key.c_str(), t, slot.c_str(), att.c_str()); worstWhere = w; }
            // 1.5 units (0.4 px at the 3DS scale): the game's player is stateful, and before a timeline's first key it
            // keeps whatever the last frame before the loop wrapped landed on (thiefGremlin's right ankle: ~1.3 units).
            // pose() uses the last key there, the frame-rate-independent value.
            if (err > 1.5f && verbose) std::printf("  over t=%.4f (loop %.4f) %s %s %.3f\n", t, anim ? std::fmod(t, anim->duration) : 0.0f, key.c_str(), slot.c_str(), err);
            if (err > 1.5f) { bad++; if (verbose) badSlots[key + " " + slot] = std::fmax(badSlots[key + " " + slot], err); }
            di++;
        }
    }
    if (verbose) for (auto& [k, v] : badSlots) std::printf("  bad %-50s %.3f\n", k.c_str(), v);
    if (verbose) for (auto& [k, v] : worstPer) std::printf("  %-28s worst %.3f\n", k.c_str(), v);
    std::printf("spine: %d samples, %d attachments, %d vertices vs the game's runtime; worst %.3f units (%s), %d over 1.5; uv worst %.5f\n",
                samples, attachments, vertices, worst, worstWhere.c_str(), bad, uvErr);
    std::printf("spine: %d steps passed over, worst %.3f units from every step posed\n", passed, twinWorst);
    if (twinWorst > 1.5f || !passed) failures++;
    // Ragdoll Physics (ragdoll.h): every creature thrown many times, by small and huge hits; it must come down, stay in the room and keep all its pieces
    {
        static const std::pair<const char*, const char*> kIds[] = {{"guardian", "TheGuardian"}, {"defect", "Defect"}, {"ironclad", "Ironclad"}, {"champ", "Champ"}, {"cultist", "Cultist"}, {"thiefGremlin", "GremlinThief"}, {"reptile", "Snecko"}, {"orbWalker", "Orb Walker"},
            {"mage_dagger", "Dagger"}, {"snakePlant", "SnakePlant"}, {"bear", "BanditBear"}, {"automaton", "BronzeAutomaton"}, {"louseRed", "FuzzyLouseNormal"}, {"slimeBoss", "SlimeBoss"}};
        int looked = 0, dolls = 0, loose = 0, wrong = 0; float longest = 0, jump = 0; std::string jumpWho;
        for (auto& [dir, l] : cache) for (int n = 0; n < 24; n++) {
            std::string id = dir.substr(dir.find_last_of('/') + 1); for (auto& k : kIds) if (("/" + dir + "/").find(std::string("/") + k.first + "/") != std::string::npos) id = k.second;   // the Guardian's is guardian/idle
            spine::Skeleton sk(l->data); sk.pose(l->data.animations.empty() ? nullptr : &l->data.animations[0], n * 0.1f);
            const size_t pieces = sk.drawList().size(); const std::vector<float> was = sk.world; std::vector<spine::DrawItem> wasI = sk.drawList();
            ragdoll::Options o; o.on = true; o.shatter = n % 6 == 5; o.zero = n % 12 == 7;
            ragdoll::Doll d; const float unit = 1.25f, flip = n % 2 ? -1.0f : 1.0f; d.make(&sk, id, 1400, 0, 20, unit, flip, n * 50 / 23.0f, n % 3 == 0, 350, o); dolls++; loose += (int)d.parts.size();
            float x, y; d.pose(sk, x, y);                       // as it dies it looks as it stood, but for the first swing
            for (auto& it : sk.drawList()) for (auto& w : wasI) if (w.attachment == it.attachment && w.slot == it.slot) for (const auto& p : d.parts) if (p.a == it.attachment && p.slot == it.slot)
                { looked++; const float e = std::fabs(x + flip * sk.world[2 * it.firstVertex] * unit - (1400 + flip * was[2 * w.firstVertex] * unit)); if (e > jump) { jump = e; jumpWho = id + " " + it.attachment->name; } }
            float end = 0; bool ok = sk.drawList().size() == pieces;
            for (int f = 0; f < 60 * 12; f++) {
                d.step(); if (f % 30 == 0) { d.pose(sk, x, y); for (float v : sk.world) if (!std::isfinite(v) || std::fabs(v) > 20000) ok = false; }
                if (!end && d.settled()) end = d.age;
                if (d.m.x < 50 - 30 || d.m.x > 1850 + 30 || d.m.y > 1100 + 1 || (!o.zero && d.m.y < 20 - 1 && d.m.vy <= 0)) ok = false;
            }
            if (!o.zero) { longest = std::max(longest, end ? end : 99); if (!end) ok = false; }
            if (!ok && wrong++ < 8) std::printf("FAIL ragdoll %s, throw %d: %d pieces of %d, still at %.1f, at %.0f %.0f\n", id.c_str(), n, (int)sk.drawList().size(), (int)pieces, end, d.m.x, d.m.y);
        }
        std::printf("ragdoll: %d thrown, %d loose parts, the longest lies still after %.1f s; %d loose parts checked, starting %.5f px off at most (%s)\n", dolls, loose, longest, looked, jump, jumpWho.c_str());
        failures += wrong; if (jump > 0.1f || looked < loose) failures++;
    }
    if (failures || bad || uvBad) { std::printf("spine: FAILED\n"); return 1; }
    return 0;
}
