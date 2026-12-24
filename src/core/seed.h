// SeedHelper: a run's seed as the player sees and types it. Base 35 over 0-9 and A-Z without O (an O typed is a 0),
// the long read as unsigned; typing wraps like Java's long arithmetic. No 3DS headers: tested on the PC (make test).
#pragma once
#include <cstdint>
#include <string>

namespace sts {
constexpr int kSeedMaxLength = 13;                 // SEED_DEFAULT_LENGTH: getString(Long.MIN_VALUE).length()
std::string seedToString(int64_t seed);            // getString ("" for 0)
int64_t seedFromString(const std::string& s);      // getLong (case-insensitive, O as 0)
char seedValidChar(char c);                        // getValidCharacter: the character to type, or 0 if none
} // namespace sts
