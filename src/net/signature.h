#pragma once
// Whether a text was signed by whoever has the private key: RSA with 2048 bits, the exponent 65537 and SHA-256 (PKCS #1 v1.5). Only the
// check is here. There is nothing secret in it, so it may take as long as it likes.
#include "sha256.h"

namespace net {
constexpr int KEY = 256;                          // bytes of the key, and of a signature; the highest first
namespace rsa {
constexpr int W = KEY / 4;
struct Num { uint32_t d[W]; };                    // the lowest first
inline Num of(const uint8_t* p) { Num n; for (int k = 0; k < W; k++) { const uint8_t* q = p + KEY - 4 - 4 * k; n.d[k] = (uint32_t)q[0] << 24 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 8 | q[3]; } return n; }
inline bool below(const Num& a, const Num& b) { for (int k = W - 1; k >= 0; k--) if (a.d[k] != b.d[k]) return a.d[k] < b.d[k]; return false; }
inline void minus(Num& a, const Num& b) { uint64_t c = 0; for (int k = 0; k < W; k++) { const uint64_t t = (uint64_t)a.d[k] - b.d[k] - c; a.d[k] = (uint32_t)t; c = t >> 63; } }
// a b / 2^2048 modulo n (Montgomery)
inline Num times(const Num& a, const Num& b, const Num& n, uint32_t odd) {
    uint32_t t[W + 2] = {};
    for (int i = 0; i < W; i++) {
        uint64_t c = 0;
        for (int j = 0; j < W; j++) { c += (uint64_t)a.d[j] * b.d[i] + t[j]; t[j] = (uint32_t)c; c >>= 32; }
        c += t[W]; t[W] = (uint32_t)c; t[W + 1] = (uint32_t)(c >> 32);
        const uint32_t m = t[0] * odd;
        c = ((uint64_t)m * n.d[0] + t[0]) >> 32;
        for (int j = 1; j < W; j++) { c += (uint64_t)m * n.d[j] + t[j]; t[j - 1] = (uint32_t)c; c >>= 32; }
        c += t[W]; t[W - 1] = (uint32_t)c; t[W] = t[W + 1] + (uint32_t)(c >> 32);
    }
    Num r;
    std::memcpy(r.d, t, sizeof r.d);
    if (t[W] || !below(r, n)) minus(r, n);
    return r;
}
}
inline bool signedBy(const uint8_t (&key)[KEY], const void* text, size_t size, const uint8_t (&sign)[KEY]) {
    using namespace rsa;
    const Num n = of(key), s = of(sign);
    if (!(n.d[0] & 1) || !(key[0] & 0x80) || !below(s, n)) return false;
    uint32_t odd = 1;
    for (int k = 0; k < 5; k++) odd *= 2 - n.d[0] * odd;
    odd = 0 - odd;                                // -1 / n modulo 2^32
    Num two = {};                                 // 2^4096 modulo n, by doubling
    two.d[0] = 1;
    for (int k = 0; k < 2 * 8 * KEY; k++) {
        const bool over = two.d[W - 1] >> 31;
        for (int j = W - 1; j > 0; j--) two.d[j] = two.d[j] << 1 | two.d[j - 1] >> 31;
        two.d[0] <<= 1;
        if (over || !below(two, n)) minus(two, n);
    }
    const Num m = times(s, two, n, odd);
    Num x = m;
    for (int k = 0; k < 16; k++) x = times(x, x, n, odd);
    x = times(x, m, n, odd);
    Num one = {}; one.d[0] = 1;
    x = times(x, one, n, odd);
    // what must come out, every byte of it: 00 01 ff..ff 00, that it is SHA-256, and the hash
    static constexpr uint8_t KIND[19] = {0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20};
    uint8_t want[KEY], hash[32];
    Sha256 h; h.add(text, size); h.end(hash);
    std::memset(want, 0xff, sizeof want);
    want[0] = 0; want[1] = 1; want[KEY - 52] = 0;
    std::memcpy(want + KEY - 51, KIND, 19); std::memcpy(want + KEY - 32, hash, 32);
    const Num w = of(want);
    return !std::memcmp(w.d, x.d, sizeof w.d);
}
}
