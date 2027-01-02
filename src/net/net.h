#pragma once
// Files from GitHub, for the updater and the mod workshop: curl and mbedTLS, as the console's own web service can't talk to
// it any more. One job at a time, on a thread of its own. (From Sandtris 3DS, where the numbers below were measured.)
#include <atomic>
#include <cstdint>
#include <string>
#include "sha256.h"
namespace net {
enum Error { NONE, NO_WIFI, NO_ANSWER, BROKEN, DAMAGED, NO_SPACE, CARD, REFUSED, OLD };
bool wifi();
bool busy();                                                     // a job is on its way
bool run(void (*job)(void*), void* arg);                         // false: another one is, or there is no memory
void stop();                                                     // at the end of the program: gives up what can be given up
extern std::atomic<int> permille;                                // of the file being fetched
// for a job's own use
Error text(const char* url, std::string& out, size_t most);      // a signed list: without its last line, once that line is good
Error file(const char* url, const char* path, uint32_t size, const uint8_t (&sha)[32]);   // in `path` whole and checked, or not at all
bool stopping();
std::string address(const char* real, const char* name);         // dev builds may look on the PC instead
bool hex(const char* s, uint8_t* out, int bytes);
}
