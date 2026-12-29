#include "anim_state.h"
#include <cmath>

namespace spine {

void AnimationStateData::setMix(const char* from, const char* to, float duration) {
    const Animation* a = skeleton.findAnimation(from); const Animation* b = skeleton.findAnimation(to);
    if (!a || !b) return;
    for (Mix& m : mixes) if (m.from == a && m.to == b) { m.duration = duration; return; }
    mixes.push_back({a, b, duration});
}

float AnimationStateData::getMix(const Animation* from, const Animation* to) const {
    for (const Mix& m : mixes) if (m.from == from && m.to == to) return m.duration;
    return defaultMix;
}

void AnimationState::setCurrent(std::shared_ptr<TrackEntry> e) {
    if (track) {
        std::shared_ptr<TrackEntry> prev = std::move(track->previous);
        track->previous = nullptr;
        e->mixDuration = data.getMix(track->animation, e->animation);
        if (e->mixDuration > 0) {
            e->mixTime = 0;
            // A crossfade still in its first half fades from the older animation.
            e->previous = prev && track->mixTime / track->mixDuration < 0.5f ? prev : track;
        }
    }
    track = std::move(e);
}

TrackEntry* AnimationState::setAnimation(const char* name, bool loop) {
    const Animation* a = data.skeleton.findAnimation(name);
    if (!a) return nullptr;
    if (track) track->next = nullptr;
    auto e = std::make_shared<TrackEntry>();
    e->animation = a; e->loop = loop; e->endTime = a->duration;
    setCurrent(e);
    return e.get();
}

TrackEntry* AnimationState::addAnimation(const char* name, bool loop, float delay) {
    const Animation* a = data.skeleton.findAnimation(name);
    if (!a) return nullptr;
    auto e = std::make_shared<TrackEntry>();
    e->animation = a; e->loop = loop; e->endTime = a->duration;
    TrackEntry* last = track.get();
    if (last) { while (last->next) last = last->next.get(); last->next = e; }
    else track = e;
    if (delay <= 0) delay = last ? delay + last->endTime - data.getMix(last->animation, a) : 0;
    e->delay = delay;
    return e.get();
}

void AnimationState::update(float delta) {
    if (!track) return;
    delta *= timeScale;
    auto advance = [delta](TrackEntry& e) {
        e.time += delta * e.timeScale;
        if (e.previous) { float d = delta * e.previous->timeScale; e.previous->time += d; e.mixTime += d; }
    };
    advance(*track);
    if (track->next) {
        // A queued entry starts at the last applied time minus its delay and then advances by this frame's delta, and
        // the entry it fades from advances again (twice this frame): observed in the game's runtime
        // (tests/host/test_spine.cpp, mix scenarios).
        std::shared_ptr<TrackEntry> next = track->next;
        next->time = track->lastTime - next->delay;
        if (next->time >= 0) {
            setCurrent(next);
            advance(*next);
        }
    } else if (!track->loop && track->lastTime >= track->endTime) {
        track = nullptr;   // the pose stays where the animation left it
    }
}

void AnimationState::apply(Skeleton& sk) {
    fired = 0;
    if (!track) return;
    TrackEntry& cur = *track;
    float time = cur.time;
    if (!cur.loop && time > cur.endTime) time = cur.endTime;
    if (!cur.previous) sk.mix(*cur.animation, time, cur.loop, cur.mix);
    else {
        TrackEntry& p = *cur.previous;
        float pt = p.time;
        if (!p.loop && pt > p.endTime) pt = p.endTime;
        sk.mix(*p.animation, pt, p.loop, 1);
        float alpha = cur.mixTime / cur.mixDuration * cur.mix;
        if (alpha >= 1) { alpha = 1; cur.previous = nullptr; }
        sk.mix(*cur.animation, time, cur.loop, alpha);
    }
    passEvents(cur, time);
}

bool AnimationState::pass() {
    if (track && (track->previous || track->next || (!track->loop && track->time >= track->endTime))) return false;
    fired = 0;
    if (track) passEvents(*track, track->time);
    return true;
}

void AnimationState::passEvents(TrackEntry& cur, float time) {
    if (const auto& ev = cur.animation->events; !ev.empty()) {   // EventTimeline: the keys in (last, now], round the loop's end
        float last = cur.lastTime, now = time;
        const float d = cur.animation->duration;
        if (cur.loop && d > 0) { now = std::fmod(now, d); if (last > 0) last = std::fmod(last, d); }
        for (float t : ev) if (last > now ? (t > last || t <= now) : (t > last && t <= now)) fired++;
    }
    cur.lastTime = cur.time;
}

} // namespace spine
