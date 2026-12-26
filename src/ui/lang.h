// The languages: which one is on, and words in any of them (tools/lang_text.py packs them).
#pragma once
#include <string>
#include <vector>

namespace lang {

struct Language { const char* code; int name; const char* fonts; const char* shop; };   // name: in spr::kLanguageText; fonts: romfs/gfx/fonts<this>; shop: its own signs
extern const Language kAll[];
constexpr int kCount = 11;
extern int now;                    // in kAll; 0 English
inline bool english() { return now == 0; }

int find(const char* code);        // -1 for none
int ofConsole();                   // the console's own language when the game has it, else English
bool use(int i);                   // swaps every text and the fonts (between frames)
const char* moved(const char* s);  // one of the last language's texts in this one; anything else as it is

std::string lower(const std::string& s);        // small letters, Turkish's two i's as one: how tools/lang_text.py keys words
size_t wordEnd(const std::string& s);           // where the punctuation after a word starts
void cutTo(std::string& s, size_t n);           // to n bytes at most, no letter split

} // namespace lang
