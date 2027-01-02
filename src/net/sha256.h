#pragma once
// SHA-256 (FIPS 180-4), a piece at a time.
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace net {
class Sha256 {
public:
    void add(const void* data, size_t n) {
        const uint8_t* p = (const uint8_t*)data;
        total += n;
        while (n) {
            if (!had && n >= 64) { block(p); p += 64; n -= 64; continue; }
            const size_t k = n < 64 - had ? n : 64 - had;
            std::memcpy(rest + had, p, k);
            had += k; p += k; n -= k;
            if (had == 64) block(rest), had = 0;
        }
    }
    void end(uint8_t (&out)[32]) {
        const uint64_t bits = total * 8;
        const uint8_t one = 0x80, none = 0;
        add(&one, 1);
        while (had != 56) add(&none, 1);
        uint8_t l[8];
        for (int k = 0; k < 8; k++) l[k] = (uint8_t)(bits >> (56 - 8 * k));
        add(l, 8);
        for (int k = 0; k < 32; k++) out[k] = (uint8_t)(h[k / 4] >> (24 - 8 * (k & 3)));
    }
private:
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t rest[64] = {};
    size_t had = 0;
    uint64_t total = 0;
    static uint32_t turn(uint32_t x, int n) { return x >> n | x << (32 - n); }
    void block(const uint8_t* p) {
        static constexpr uint32_t K[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[16];
        for (int k = 0; k < 16; k++) w[k] = (uint32_t)p[4 * k] << 24 | (uint32_t)p[4 * k + 1] << 16 | (uint32_t)p[4 * k + 2] << 8 | p[4 * k + 3];
        uint32_t s0 = h[0], s1 = h[1], s2 = h[2], s3 = h[3], s4 = h[4], s5 = h[5], s6 = h[6], s7 = h[7];
        auto go = [](uint32_t a, uint32_t b, uint32_t c, uint32_t& d, uint32_t e, uint32_t f, uint32_t g, uint32_t& i, uint32_t kw) {
            i += (turn(e, 6) ^ turn(e, 11) ^ turn(e, 25)) + (g ^ (e & (f ^ g))) + kw;
            d += i;
            i += (turn(a, 2) ^ turn(a, 13) ^ turn(a, 22)) + ((a & b) | (c & (a | b)));
        };
        for (int k = 0; k < 64; k += 8) {         // eight at a time, so that nothing has to be moved along
            if (k >= 16) for (int j = k; j < k + 8; j++) { const uint32_t x = w[(j - 15) & 15], y = w[(j - 2) & 15]; w[j & 15] += (turn(x, 7) ^ turn(x, 18) ^ x >> 3) + w[(j - 7) & 15] + (turn(y, 17) ^ turn(y, 19) ^ y >> 10); }
            const uint32_t *q = K + k, *v = w + (k & 15);
            go(s0, s1, s2, s3, s4, s5, s6, s7, q[0] + v[0]); go(s7, s0, s1, s2, s3, s4, s5, s6, q[1] + v[1]);
            go(s6, s7, s0, s1, s2, s3, s4, s5, q[2] + v[2]); go(s5, s6, s7, s0, s1, s2, s3, s4, q[3] + v[3]);
            go(s4, s5, s6, s7, s0, s1, s2, s3, q[4] + v[4]); go(s3, s4, s5, s6, s7, s0, s1, s2, q[5] + v[5]);
            go(s2, s3, s4, s5, s6, s7, s0, s1, q[6] + v[6]); go(s1, s2, s3, s4, s5, s6, s7, s0, q[7] + v[7]);
        }
        const uint32_t s[8] = {s0, s1, s2, s3, s4, s5, s6, s7};
        for (int k = 0; k < 8; k++) h[k] += s[k];
    }
};
}
