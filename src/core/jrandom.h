// RNG used by the game, reimplemented bit-for-bit so a seed gives the same run as the original.
//  - XS128: libGDX com.badlogic.gdx.math.RandomXS128 (xorshift128+, seed scrambled with MurmurHash3).
//  - StsRandom: com.megacrit.cardcrawl.random.Random (the game's wrapper: counts every draw).
// No 3DS or rendering headers here: src/core builds on the PC for tests (make test).
// STATUS: verified bit-for-bit against the original classes (1,521 values, 9 seeds incl. 0, -1, Long.MIN/MAX;
// tests/host/test_core.cpp vs tools/gen_golden_random.sh). Covered: every XS128 draw and every StsRandom method
// the decompile defines, the counter-replay constructor and setCounter. Not covered: copy(), MathUtils.random.
#pragma once
#include <cstdint>

namespace sts {

class XS128 {
public:
    explicit XS128(int64_t seed = 0) { setSeed(seed); }
    XS128(uint64_t s0, uint64_t s1) : seed0_(s0), seed1_(s1) {}

    void setSeed(int64_t seed);
    uint64_t state0() const { return seed0_; }
    uint64_t state1() const { return seed1_; }

    int64_t nextLong();                 // xorshift128+ step
    int32_t nextInt() { return (int32_t)nextLong(); }
    int32_t nextInt(int32_t n) { return (int32_t)nextLong((int64_t)n); }   // [0, n)
    int64_t nextLong(int64_t n);        // [0, n), rejection sampled
    double  nextDouble();               // [0, 1)
    float   nextFloat();                // [0, 1)
    bool    nextBoolean() { return (nextLong() & 1) != 0; }

private:
    static uint64_t murmurHash3(uint64_t x);
    uint64_t seed0_ = 0, seed1_ = 0;
};

// java.util.Random: the 48-bit LCG. CardGroup.shuffle seeds one of these from the game's Random for every shuffle:
// Collections.shuffle(group, new java.util.Random(rng.randomLong())).
class JavaRandom {
public:
    explicit JavaRandom(int64_t seed) { setSeed(seed); }
    void setSeed(int64_t seed) { seed_ = ((uint64_t)seed ^ 0x5DEECE66DULL) & MASK; }
    int32_t next(int bits);                    // the protected next(bits) of java.util.Random
    int32_t nextInt() { return next(32); }
    int32_t nextInt(int32_t bound);            // bound > 0: [0, bound)
    int64_t nextLong() { return ((int64_t)next(32) << 32) + next(32); }
    bool    nextBoolean() { return next(1) != 0; }
    float   nextFloat() { return (float)next(24) / (float)(1 << 24); }
    double  nextDouble() { return (double)(((int64_t)next(26) << 27) + next(27)) * (1.0 / (double)(1LL << 53)); }
private:
    static constexpr uint64_t MASK = (1ULL << 48) - 1;
    uint64_t seed_ = 0;
};

// The game's Random: every call increments `counter`, and save files store (seed, counter).
class StsRandom {
public:
    StsRandom() : rng_(0) {}
    explicit StsRandom(int64_t seed) : rng_(seed) {}
    StsRandom(int64_t seed, int counter);       // replays `counter` draws like the original's constructor

    int counter = 0;

    int32_t random(int32_t range);              // inclusive [0, range]
    int32_t random(int32_t start, int32_t end); // inclusive [start, end]
    int64_t random(int64_t range);
    int64_t randomLong();
    bool    randomBoolean();
    bool    randomBoolean(float chance);
    float   random();                           // [0, 1)
    float   randomF(float range);               // original: random(float)
    float   randomF(float start, float end);    // original: random(float, float)
    void    setCounter(int target);             // burns randomBoolean() draws up to `target`
    XS128&  raw() { return rng_; }

    // Collections.shuffle(list, new java.util.Random(randomLong())): what CardGroup.shuffle(rng) does. Costs one draw.
    template <class T> void shuffleLikeCardGroup(T* items, int n) {
        JavaRandom j(randomLong());
        for (int i = n; i > 1; i--) { int k = j.nextInt(i); T t = items[i - 1]; items[i - 1] = items[k]; items[k] = t; }
    }

private:
    XS128 rng_;
};

} // namespace sts
