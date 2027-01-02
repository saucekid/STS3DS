#include "spine/json.h"
#include <cstdint>
#include <cstdlib>

namespace spine {

const JsonValue* JsonValue::get(const char* key) const {
    if (type != Object) return nullptr;
    for (unsigned k = 0; k < n; k++) if (names[k] == key) return &list[k];
    return nullptr;
}
float JsonValue::f(const char* key, float def) const { const JsonValue* v = get(key); return v && v->type == Number ? v->num : def; }
bool JsonValue::boolean(const char* key, bool def) const { const JsonValue* v = get(key); return v && v->type == Bool ? v->b : def; }
const char* JsonValue::s(const char* key, const char* def) const { const JsonValue* v = get(key); return v && v->type == String ? v->str.c_str() : def; }

void* JsonDoc::take(size_t bytes) {
    constexpr size_t kBlock = 32 * 1024, kAlign = alignof(void*);
    bytes = (bytes + kAlign - 1) & ~(kAlign - 1);
    if (bytes > kBlock / 4) { blocks.emplace_back(new char[bytes]); return blocks.back().get(); }   // one of its own
    if (bytes > left) { blocks.emplace_back(new char[kBlock]); at = blocks.back().get(); left = kBlock; }
    void* r = at; at += bytes; left -= bytes;
    return r;
}

namespace {
struct Parser {
    const char* p; const char* end; JsonDoc& doc;
    std::vector<JsonValue> vals; std::vector<JsonStr> keys; std::string tmp;      // the open lists' items so far, the innermost last
    void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }
    bool lit(const char* w) { size_t n = std::strlen(w); if ((size_t)(end - p) < n || std::memcmp(p, w, n)) return false; p += n; return true; }
    bool string(JsonStr& s) {
        if (p >= end || *p != '"') return false;
        p++; tmp.clear();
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
            tmp.push_back(ch);
        }
        if (p >= end) return false;
        p++;
        char* t = (char*)doc.take(tmp.size() + 1); std::memcpy(t, tmp.c_str(), tmp.size() + 1); s.p = t;
        return true;
    }
    // Up to 15 digits and a power of ten a double holds exactly: one division, rounded as strtod rounds. Anything longer is its
    bool number(float& out) {
        static const double kTen[] = {1, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15};
        const char* q = p; const bool neg = q < end && *q == '-'; if (neg) q++;
        uint64_t m = 0; int digits = 0, frac = 0; bool dot = false;
        for (; q < end; q++) {
            if (*q >= '0' && *q <= '9') { m = m * 10 + (uint64_t)(*q - '0'); if (++digits > 15) break; if (dot) frac++; }
            else if (*q == '.' && !dot) dot = true;
            else break;
        }
        if (digits && digits <= 15 && !(q < end && (*q == 'e' || *q == 'E'))) {
            const double d = (double)m / kTen[frac]; out = (float)(neg ? -d : d); p = q; return true;
        }
        char* e = nullptr; out = (float)std::strtod(p, &e);
        if (e == p) return false;
        p = e; return true;
    }
    bool close(JsonValue& v, size_t v0, size_t k0) {       // the list is read: into the document in one piece
        v.n = (unsigned)(vals.size() - v0);
        auto* l = (JsonValue*)doc.take(v.n * sizeof(JsonValue)); for (unsigned k = 0; k < v.n; k++) new (l + k) JsonValue(vals[v0 + k]);
        v.list = l; vals.resize(v0);
        if (v.type == JsonValue::Object) {
            auto* ks = (JsonStr*)doc.take(v.n * sizeof(JsonStr)); for (unsigned k = 0; k < v.n; k++) new (ks + k) JsonStr(keys[k0 + k]);
            v.names = ks; keys.resize(k0);
        }
        return true;
    }
    bool value(JsonValue& v, int depth) {
        if (depth > 64) return false;
        ws();
        if (p >= end) return false;
        const char ch = *p;
        if (ch == '{' || ch == '[') {
            const bool obj = ch == '{'; const char stop = obj ? '}' : ']'; const size_t v0 = vals.size(), k0 = keys.size();
            v.type = obj ? JsonValue::Object : JsonValue::Array; p++; ws();
            if (p < end && *p == stop) { p++; return true; }
            for (;;) {
                if (obj) {
                    JsonStr k; ws(); if (!string(k)) return false;
                    keys.push_back(k);
                    ws(); if (p >= end || *p != ':') return false; p++;
                }
                JsonValue x; if (!value(x, depth + 1)) return false;
                vals.push_back(x);
                ws(); if (p >= end) return false;
                if (*p == ',') { p++; continue; }
                if (*p == stop) { p++; return close(v, v0, k0); }
                return false;
            }
        }
        if (ch == '"') { v.type = JsonValue::String; v.str = JsonStr(); return string(v.str); }
        if (lit("true")) { v.type = JsonValue::Bool; v.b = true; return true; }
        if (lit("false")) { v.type = JsonValue::Bool; v.b = false; return true; }
        if (lit("null")) { v.type = JsonValue::Null; return true; }
        v.type = JsonValue::Number;
        return number(v.num);
    }
};
} // namespace

bool parseJson(const char* text, size_t len, JsonDoc& out) {
    Parser ps{text, text + len, out, {}, {}, {}};
    out.root = JsonValue();
    if (!ps.value(out.root, 0)) return false;
    ps.ws();
    return ps.p == ps.end;
}

} // namespace spine
