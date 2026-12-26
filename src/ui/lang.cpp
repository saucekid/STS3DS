#include "lang.h"
#include "font.h"
#include "gfx/pace.h"
#include "core/lang.h"
#include "sprites.gen.h"
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>

namespace lang {

const Language kAll[kCount] = {
    {"eng", 3, "", ""}, {"fra", 4, "_lat", "fra"}, {"deu", 5, "_lat", "deu"}, {"ita", 6, "_lat", "ita"}, {"spa", 11, "_lat", ""}, {"ptb", 0, "_lat", ""},
    {"pol", 9, "_cyr", ""}, {"tur", 13, "_lat", ""}, {"rus", 10, "_cyr", "rus"}, {"ukr", 18, "_cyr", "ukr"}, {"gre", 23, "_gre", ""}};
int now = 0;

int find(const char* code) {
    for (int i = 0; i < kCount; i++) if (!std::strcmp(kAll[i].code, code)) return i;
    return -1;
}

int ofConsole() {
    u8 l = CFG_LANGUAGE_EN;
    if (R_FAILED(cfguInit())) return 0;
    CFGU_GetSystemLanguage(&l); cfguExit();
    const char* c = l == CFG_LANGUAGE_FR ? "fra" : l == CFG_LANGUAGE_DE ? "deu" : l == CFG_LANGUAGE_IT ? "ita" : l == CFG_LANGUAGE_ES ? "spa"
                  : l == CFG_LANGUAGE_PT ? "ptb" : l == CFG_LANGUAGE_RU ? "rus" : "eng";
    return find(c);
}

static std::unique_ptr<char[]> g_text[kCount];     // the texts point into them; each stays once read, for whatever still shows it (0.2 MB)
static long g_size[kCount] = {};
static std::vector<const char*> g_was;             // the texts before the last change
static std::vector<const char*> g_english;         // the header's own

bool use(int i) {
    if (i < 0 || i >= kCount) return false;
    if (i == now) return true;
    if (g_english.empty()) spr::eachText([](const char*& p) { g_english.push_back(p); });
    std::unique_ptr<char[]> read; std::vector<const char*> at; unsigned nText = 0, nLabel = 0;
    if (i) {
        if (!g_text[i]) {
            char path[40]; std::snprintf(path, sizeof path, "romfs:/lang/%s.bin", kAll[i].code);
            FILE* f = std::fopen(path, "rb"); if (!f) return false;
            std::fseek(f, 0, SEEK_END); const long n = g_size[i] = std::ftell(f); std::fseek(f, 0, SEEK_SET);
            if (n > 8) { read.reset(new char[n + 1]); read[n] = 0; if (std::fread(read.get(), 1, n, f) != (size_t)n) read.reset(); }
            std::fclose(f);
            if (!read || std::memcmp(read.get(), "STL1", 4)) return false;
        }
        const char* buf = read ? read.get() : g_text[i].get();
        const unsigned char* h = (const unsigned char*)buf; nText = h[4] | h[5] << 8; nLabel = h[6] | h[7] << 8;
        for (const char *p = buf + 8, *e = buf + g_size[i]; p < e; p += std::strlen(p) + 1) at.push_back(p);
        if (nText != g_english.size() || at.size() != nText + 2 * nLabel) return false;   // another build's
    }
    if (std::strcmp(kAll[i].fonts, kAll[now].fonts) && !ui::fontsLoad(kAll[i].fonts)) { ui::fontsLoad(kAll[now].fonts); return false; }
    g_was.clear(); spr::eachText([](const char*& p) { g_was.push_back(p); });
    size_t k = 0;
    spr::eachText([&](const char*& p) { const char* en = g_english[k]; p = en && i ? at[k] : en; k++; });
    sts::g_labels.clear();
    for (unsigned j = 0; j < nLabel; j++) sts::g_labels[at[nText + 2 * j]] = at[nText + 2 * j + 1];
    if (read) g_text[i] = std::move(read);
    now = i;
    return true;
}
const char* moved(const char* s) {
    if (!s || !*s) return s;
    const char* to = nullptr; size_t k = 0;
    spr::eachText([&](const char*& p) { const char* w = k < g_was.size() ? g_was[k] : nullptr; k++; if (!to && w && !std::strcmp(w, s)) to = p; });
    return to ? to : s;
}

static unsigned small(unsigned c) {
    if (c < 0x80) return std::tolower(c);
    if (c == 0x130 || c == 0x131) return 'i';
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3AB) || (c >= 0x410 && c <= 0x42F)) return c + 32;
    if (c == 0x178) return 0xFF;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return c + (c & 1);
    if ((c >= 0x100 && c <= 0x177) || (c >= 0x460 && c <= 0x4FF)) return c | 1;
    if (c == 0x386) return 0x3AC;
    if (c >= 0x388 && c <= 0x38A) return c + 37;
    if (c == 0x38C) return 0x3CC;
    if (c == 0x38E || c == 0x38F) return c + 63;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    return c;
}
std::string lower(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        const unsigned char a = (unsigned char)s[i];
        if (a >= 0xC2 && a <= 0xDF && i + 1 < s.size()) {
            const unsigned c = small((a & 31) << 6 | (s[++i] & 63));
            if (c < 0x80) out += (char)c; else { out += (char)(0xC0 | c >> 6); out += (char)(0x80 | (c & 63)); }
        } else out += a < 0x80 ? (char)small(a) : (char)a;
    }
    return out;
}
size_t wordEnd(const std::string& s) {
    size_t e = s.size();
    while (e) {
        const unsigned char c = (unsigned char)s[e - 1];
        if (c < 0x80) { if (std::isalnum(c)) break; e--; }
        else if (e >= 3 && (unsigned char)s[e - 3] == 0xE2 && (unsigned char)s[e - 2] == 0x80) e -= 3;     // dashes, quotes, the ellipsis
        else if (e >= 2 && (unsigned char)s[e - 2] == 0xC2 && (c == 0xAB || c == 0xBB || c == 0xA0)) e -= 2;   // guillemets
        else break;
    }
    return e;
}
void cutTo(std::string& s, size_t n) {
    if (s.size() <= n) return;
    while (n && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    s.resize(n);
}

} // namespace lang
