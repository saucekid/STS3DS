// Minimal JSON reader for Spine skeleton files: a DOM of values, read-only. Strings are not unescaped beyond \" \\ \/
// and \uXXXX below 0x80 (Spine names are plain ASCII). A value is 16 bytes and everything lies in a few blocks the document
// owns: a big skeleton has 38000 values, which as separate strings and vectors took the 3DS's heap up by four megabytes.
#pragma once
#include <cstddef>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace spine {

struct JsonStr {                                           // text the document owns
    const char* p = "";
    const char* c_str() const { return p; }
    operator std::string() const { return p; }
    friend bool operator==(const JsonStr& a, const char* b) { return !std::strcmp(a.p, b); }
    friend bool operator!=(const JsonStr& a, const char* b) { return std::strcmp(a.p, b) != 0; }
    friend bool operator==(const std::string& a, const JsonStr& b) { return a == b.p; }
};
template <class T> struct JsonSpan {
    const T* p; unsigned n;
    const T* begin() const { return p; }
    const T* end() const { return p + n; }
    size_t size() const { return n; }
    const T& operator[](size_t k) const { return p[k]; }
};

struct JsonValue {
    enum Type : unsigned char { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    unsigned n = 0;                                        // how many items
    union { float num; JsonStr str; const JsonValue* list; };
    const JsonStr* names = nullptr;                        // an Object's keys, parallel to its items
    JsonValue() : list(nullptr) {}

    JsonSpan<JsonValue> items() const { return {n ? list : nullptr, n}; }   // Array elements, or Object values (in file order)
    JsonSpan<JsonStr> keys() const { return {names, type == Object ? n : 0}; }
    const JsonValue* get(const char* key) const;           // nullptr if absent or not an object
    float f(const char* key, float def) const;
    int i(const char* key, int def) const { return (int)f(key, (float)def); }
    bool boolean(const char* key, bool def) const;
    const char* s(const char* key, const char* def) const;
    size_t size() const { return n; }
    const JsonValue& operator[](size_t k) const { return list[k]; }
    bool isNull() const { return type == Null; }
};

struct JsonDoc {
    JsonValue root;
    void* take(size_t bytes);                              // room in the blocks, aligned for a pointer
private:
    std::vector<std::unique_ptr<char[]>> blocks; char* at = nullptr; size_t left = 0;
};

// Parses text into out; false (and out undefined) on a syntax error.
bool parseJson(const char* text, size_t len, JsonDoc& out);

} // namespace spine
