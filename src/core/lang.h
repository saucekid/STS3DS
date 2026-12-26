// The port's own labels in the language picked: tr("Pick") is the English text itself until src/ui/lang.cpp fills the
// dictionary from romfs/lang/<code>.bin (tools/lang/labels.json). The game's texts are swapped where they stand.
#pragma once
#include <string_view>
#include <unordered_map>

namespace sts {

inline std::unordered_map<std::string_view, const char*> g_labels;
inline const char* tr(const char* en) {
    if (g_labels.empty()) return en;
    auto it = g_labels.find(en);
    return it == g_labels.end() ? en : it->second;
}

} // namespace sts
