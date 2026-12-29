// Track player for src/spine: what the game's AnimationState does on track 0 (set / queue animations, crossfade
// between them with per-pair mix durations), written from the observable behaviour of the game's runtime and checked
// against it (tests/host/test_spine.cpp, "mix" scenarios). Not the official runtime.
#pragma once
#include "spine.h"
#include <memory>
#include <string>
#include <vector>

namespace spine {

struct AnimationStateData {
    const SkeletonData& skeleton;
    float defaultMix = 0;
    explicit AnimationStateData(const SkeletonData& d) : skeleton(d) {}
    void setMix(const char* from, const char* to, float duration);
    float getMix(const Animation* from, const Animation* to) const;
private:
    struct Mix { const Animation* from; const Animation* to; float duration; };
    std::vector<Mix> mixes;
};

struct TrackEntry {
    const Animation* animation = nullptr;
    bool loop = false;
    float time = 0, lastTime = -1, endTime = 0, timeScale = 1, delay = 0;
    float mixTime = 0, mixDuration = 0, mix = 1;
    std::shared_ptr<TrackEntry> previous, next;
};

class AnimationState {
public:
    explicit AnimationState(const AnimationStateData& d) : data(d) {}
    const AnimationStateData& data;
    float timeScale = 1;
    int fired = 0;               // the events the last apply() passed (AnimationStateListener.event, once each)

    // null when the animation is not in the skeleton
    TrackEntry* setAnimation(const char* name, bool loop);
    TrackEntry* addAnimation(const char* name, bool loop, float delay);
    void update(float delta);
    void apply(Skeleton& sk);
    // For a step that is not drawn: the clock and the events as apply() has them, the skeleton left as it is. False (and
    // nothing done) while a crossfade, a queued or an ending animation needs the pose itself.
    bool pass();
    const TrackEntry* current() const { return track.get(); }

private:
    std::shared_ptr<TrackEntry> track;
    void setCurrent(std::shared_ptr<TrackEntry> e);
    void passEvents(TrackEntry& cur, float time);
};

} // namespace spine
