#include "spine/json.h"
#include <cstdlib>
#include <cstring>

namespace spine {

const JsonValue* JsonValue::get(const char* key) const {
    if (type != Object) return nullptr;
    for (size_t k = 0; k < keys.size(); k++) if (keys[k] == key) return &items[k];
    return nullptr;
}
float JsonValue::f(const char* key, float def) const { const JsonValue* v = get(key); return v && v->type == Number ? (float)v->num : def; }
bool JsonValue::boolean(const char* key, bool def) const { const JsonValue* v = get(key); return v && v->type == Bool ? v->b : def; }
const char* JsonValue::s(const char* key, const char* def) const { const JsonValue* v = get(key); return v && v->type == String ? v->str.c_str() : def; }

namespace {
struct Parser {
    const char* p; const char* end;
    void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }
    bool lit(const char* w) { size_t n = std::strlen(w); if ((size_t)(end - p) < n || std::memcmp(p, w, n)) return false; p += n; return true; }
    bool string(std::string& s) {
        if (p >= end || *p != '"') return false;
        p++;
        while (p < end && *p != '"') {
            char ch = *p++;
            if (ch == '\\' && p < end) {
                char e = *p++;
                switch (e) {
                case 'n': ch = '\n'; break; case 't': ch = '\t'; break; case 'r': ch = '\r'; break;
                case 'b': ch = '\b'; break; case 'f': ch = '\f'; break;
                case 'u': {
                    if (end - p < 4) return false;
                    char h[5] = {p[0], p[1], p[2], p[3], 0}; p += 4;
                    long cp = std::strtol(h, nullptr, 16); ch = cp < 0x80 ? (char)cp : '?'; break;
                }
                default: ch = e;
                }
            }
            s.push_back(ch);
        }
        if (p >= end) return false;
        p++;
        return true;
    }
    bool value(JsonValue& v, int depth) {
        if (depth > 64) return false;
        ws();
        if (p >= end) return false;
        char ch = *p;
        if (ch == '{') {
            v.type = JsonValue::Object; p++; ws();
            if (p < end && *p == '}') { p++; return true; }
            for (;;) {
                ws(); v.keys.emplace_back();
                if (!string(v.keys.back())) return false;
                ws(); if (p >= end || *p != ':') return false; p++;
                v.items.emplace_back();
                if (!value(v.items.back(), depth + 1)) return false;
                ws(); if (p >= end) return false;
                if (*p == ',') { p++; continue; }
                if (*p == '}') { p++; return true; }
                return false;
            }
        }
        if (ch == '[') {
            v.type = JsonValue::Array; p++; ws();
            if (p < end && *p == ']') { p++; return true; }
            for (;;) {
                v.items.emplace_back();
                if (!value(v.items.back(), depth + 1)) return false;
                ws(); if (p >= end) return false;
                if (*p == ',') { p++; continue; }
                if (*p == ']') { p++; return true; }
                return false;
            }
        }
        if (ch == '"') { v.type = JsonValue::String; return string(v.str); }
        if (lit("true")) { v.type = JsonValue::Bool; v.b = true; return true; }
        if (lit("false")) { v.type = JsonValue::Bool; v.b = false; return true; }
        if (lit("null")) { v.type = JsonValue::Null; return true; }
        char* e = nullptr;
        v.num = std::strtod(p, &e);
        if (e == p) return false;
        v.type = JsonValue::Number; p = e;
        return true;
    }
};
} // namespace

bool parseJson(const char* text, size_t len, JsonValue& out) {
    Parser ps{text, text + len};
    out = JsonValue();
    if (!ps.value(out, 0)) return false;
    ps.ws();
    return ps.p == ps.end;
}

} // namespace spine
