// Minimal JSON reader for Spine skeleton files: a DOM of values, read-only. Strings are not unescaped beyond \" \\ \/
// and \uXXXX below 0x80 (Spine names are plain ASCII).
#pragma once
#include <string>
#include <vector>
#include <utility>

namespace spine {

struct JsonValue {
    enum Type : unsigned char { Null, Bool, Number, String, Array, Object } type = Null;
    double num = 0;
    bool b = false;
    std::string str;
    std::vector<JsonValue> items;                          // Array elements, or Object values (in file order)
    std::vector<std::string> keys;                         // Object keys, parallel to items

    const JsonValue* get(const char* key) const;           // nullptr if absent or not an object
    float f(const char* key, float def) const;
    int i(const char* key, int def) const { return (int)f(key, (float)def); }
    bool boolean(const char* key, bool def) const;
    const char* s(const char* key, const char* def) const;
    size_t size() const { return items.size(); }
    const JsonValue& operator[](size_t k) const { return items[k]; }
    bool isNull() const { return type == Null; }
};

// Parses text into out; false (and out undefined) on a syntax error.
bool parseJson(const char* text, size_t len, JsonValue& out);

} // namespace spine
