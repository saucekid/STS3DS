#include "core/jrandom.h"

namespace sts {

uint64_t XS128::murmurHash3(uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return x;
}

void XS128::setSeed(int64_t seed) {
    uint64_t s = seed == 0 ? (uint64_t)INT64_MIN : (uint64_t)seed;
    seed0_ = murmurHash3(s);
    seed1_ = murmurHash3(seed0_);
}

int64_t XS128::nextLong() {
    uint64_t s1 = seed0_;
    const uint64_t s0 = seed1_;
    seed0_ = s0;
    s1 ^= s1 << 23;
    seed1_ = s1 ^ s0 ^ (s1 >> 17) ^ (s0 >> 26);
    return (int64_t)(seed1_ + s0);
}

int64_t XS128::nextLong(int64_t n) {
    // libGDX throws for n <= 0; we return 0 so a bad call cannot crash the console.
    if (n <= 0) return 0;
    for (;;) {
        int64_t bits = (int64_t)((uint64_t)nextLong() >> 1);
        int64_t value = bits % n;
        // Java: bits - value + (n - 1) >= 0 with 64-bit wraparound; do it unsigned to avoid UB.
        if ((int64_t)((uint64_t)bits - (uint64_t)value + (uint64_t)(n - 1)) >= 0) return value;
    }
}

double XS128::nextDouble() { return (double)((uint64_t)nextLong() >> 11) * (1.0 / (double)(1ULL << 53)); }
float XS128::nextFloat() { return (float)((uint64_t)nextLong() >> 40) * (1.0f / (float)(1ULL << 24)); }

int32_t JavaRandom::next(int bits) {
    seed_ = (seed_ * 0x5DEECE66DULL + 0xBULL) & MASK;
    return (int32_t)(int64_t)(seed_ >> (48 - bits));        // Java: (int)(seed >>> (48 - bits)); bits < 32 stays positive
}

int32_t JavaRandom::nextInt(int32_t bound) {
    if (bound <= 0) return 0;                               // Java throws; no exceptions on the 3DS
    int32_t r = next(31);
    int32_t m = bound - 1;
    if ((bound & m) == 0) return (int32_t)(((int64_t)bound * (int64_t)r) >> 31);
    for (int32_t u = r; (int32_t)((uint32_t)u - (uint32_t)(r = u % bound) + (uint32_t)m) < 0; u = next(31)) {}
    return r;
}

StsRandom::StsRandom(int64_t seed, int counter_) : rng_(seed) {
    // The original replays through random(999) (which also counts), so the counter ends up equal to `counter_`.
    for (int i = 0; i < counter_; i++) random((int32_t)999);
}

int32_t StsRandom::random(int32_t range) { counter++; return rng_.nextInt(range + 1); }
int32_t StsRandom::random(int32_t start, int32_t end) { counter++; return start + rng_.nextInt(end - start + 1); }
int64_t StsRandom::random(int64_t range) { counter++; return (int64_t)(rng_.nextDouble() * (double)range); }
int64_t StsRandom::randomLong() { counter++; return rng_.nextLong(); }
bool StsRandom::randomBoolean() { counter++; return rng_.nextBoolean(); }
bool StsRandom::randomBoolean(float chance) { counter++; return rng_.nextFloat() < chance; }
float StsRandom::random() { counter++; return rng_.nextFloat(); }
float StsRandom::randomF(float range) { counter++; return rng_.nextFloat() * range; }
float StsRandom::randomF(float start, float end) { counter++; return start + rng_.nextFloat() * (end - start); }

void StsRandom::setCounter(int target) {
    if (counter < target) {
        int n = target - counter;
        for (int i = 0; i < n; i++) randomBoolean();
    }
}

} // namespace sts
