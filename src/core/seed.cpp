#include "core/seed.h"

namespace sts {
static const char kSeedChars[] = "0123456789ABCDEFGHIJKLMNPQRSTUVWXYZ";   // 35: no O

std::string seedToString(int64_t seed) {
    uint64_t left = (uint64_t)seed; std::string s;
    while (left) { s.insert(s.begin(), kSeedChars[left % 35]); left /= 35; }
    return s;
}
char seedValidChar(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c == 'O') c = '0';
    for (const char* p = kSeedChars; *p; p++) if (*p == c) return c;
    return 0;
}
int64_t seedFromString(const std::string& str) {
    uint64_t total = 0;                                  // Java's long: wrapping
    for (char ch : str) {
        char c = seedValidChar(ch); int r = -1;
        for (int i = 0; kSeedChars[i]; i++) if (kSeedChars[i] == c) { r = i; break; }
        total = total * 35 + (uint64_t)(int64_t)r;       // an invalid one adds -1, as indexOf's -1 does
    }
    return (int64_t)total;
}
} // namespace sts
