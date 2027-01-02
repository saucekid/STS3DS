#include "spine/spine.h"
#include "spine/json.h"
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>

#if defined(__3DS__)
#pragma GCC optimize("O3,no-math-errno,no-trapping-math")   // the busiest code of a frame; none of these change a result
#endif
namespace spine {

// ---- libGDX MathUtils (Apache 2.0) behaviour: the game's runtime uses its table sine and approximate atan2 ----------
namespace gdx {
constexpr float PI = 3.1415927f, PI2 = PI * 2, degRad = PI / 180, radDeg = 180 / PI;
constexpr int SIN_BITS = 14, SIN_MASK = ~(-1 << SIN_BITS), SIN_COUNT = SIN_MASK + 1;
const float radFull = PI * 2, degFull = 360, radToIndex = SIN_COUNT / radFull, degToIndex = SIN_COUNT / degFull;
struct Table {
    float v[SIN_COUNT];
    Table() {
        for (int i = 0; i < SIN_COUNT; i++) v[i] = (float)std::sin((double)(((float)i + 0.5f) / (float)SIN_COUNT * radFull));
        for (int i = 0; i < 360; i += 90) v[(int)((float)i * degToIndex) & SIN_MASK] = (float)std::sin((double)((float)i * degRad));
    }
};
const Table g_table;                      // filled before main: no first-use check on each of the many reads
inline const Table& table() { return g_table; }
inline float sinDeg(float d) { return table().v[(int)(d * degToIndex) & SIN_MASK]; }
inline float cosDeg(float d) { return table().v[(int)((d + 90) * degToIndex) & SIN_MASK]; }
inline float sin(float r) { return table().v[(int)(r * radToIndex) & SIN_MASK]; }
inline float cos(float r) { return table().v[(int)((r + PI / 2) * radToIndex) & SIN_MASK]; }
inline float atan2(float y, float x) {
    if (x == 0.0f) { if (y > 0.0f) return PI / 2; if (y == 0.0f) return 0.0f; return -PI / 2; }
    float z = y / x;
    if (std::fabs(z) < 1.0f) {
        float a = z / (1.0f + 0.28f * z * z);
        if (x < 0.0f) return a + (y < 0.0f ? -PI : PI);
        return a;
    }
    float a = PI / 2 - z / (z * z + 0.28f);
    return y < 0.0f ? a - PI : a;
}
inline float signum(float v) { return v > 0 ? 1.0f : v < 0 ? -1.0f : 0.0f; }
} // namespace gdx
using namespace gdx;

// ---- atlas ---------------------------------------------------------------------------------------------------------
const AtlasRegion* Atlas::find(const std::string& name) const {
    for (const AtlasRegion& r : regions) if (r.name == name) return &r;
    return nullptr;
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
static void two(const std::string& v, int& a, int& b) { a = std::atoi(v.c_str()); size_t c = v.find(','); b = c == std::string::npos ? 0 : std::atoi(v.c_str() + c + 1); }

bool Atlas::parse(const char* text, size_t len) {
    std::string all(text, len);
    size_t pos = 0;
    bool inPage = false;
    AtlasRegion* reg = nullptr;
    while (pos <= all.size()) {
        size_t nl = all.find('\n', pos);
        if (nl == std::string::npos) nl = all.size();
        std::string line = trim(all.substr(pos, nl - pos));
        pos = nl + 1;
        if (line.empty()) { inPage = false; reg = nullptr; if (nl >= all.size()) break; continue; }
        size_t colon = line.find(':');
        if (!inPage) { pages.push_back(line); pageW.push_back(0); pageH.push_back(0); inPage = true; reg = nullptr; continue; }
        if (colon == std::string::npos) {
            regions.emplace_back(); reg = &regions.back(); reg->name = line; reg->page = (int)pages.size() - 1; continue;
        }
        std::string k = trim(line.substr(0, colon)), v = trim(line.substr(colon + 1));
        if (!reg) { if (k == "size") two(v, pageW.back(), pageH.back()); continue; }
        if (k == "rotate") reg->rotate = v == "true";
        else if (k == "xy") two(v, reg->x, reg->y);
        else if (k == "size") two(v, reg->w, reg->h);
        else if (k == "orig") two(v, reg->origW, reg->origH);
        else if (k == "offset") { int a, b; two(v, a, b); reg->offX = (float)a; reg->offY = (float)b; }
        else if (k == "tex") std::sscanf(v.c_str(), "%d , %d , %d , %d", &reg->texX, &reg->texY, &reg->texW, &reg->texH);
    }
    for (AtlasRegion& r : regions) if (!r.origW) { r.origW = r.w; r.origH = r.h; }
    return !pages.empty();
}

void AtlasRegion::uv(const Atlas& a, float& u, float& v, float& u2, float& v2) const {
    float pw = (float)(a.pageW[page] ? a.pageW[page] : 1), ph = (float)(a.pageH[page] ? a.pageH[page] : 1);
    int x0 = x, y0 = y, w0 = rotate ? h : w, h0 = rotate ? w : h;
    if (texX >= 0) { x0 = texX; y0 = texY; w0 = texW; h0 = texH; }
    u = x0 / pw; v = y0 / ph; u2 = (x0 + w0) / pw; v2 = (y0 + h0) / ph;
}

// ---- data ----------------------------------------------------------------------------------------------------------
const Attachment* SkeletonData::attachment(int slot, const std::string& name) const {
    if (slot < 0 || slot >= (int)skin.size()) return nullptr;
    for (auto& e : skin[slot]) if (e.first == name) return e.second.get();
    return nullptr;
}
const Animation* SkeletonData::findAnimation(const char* name) const {
    for (const Animation& a : animations) if (a.name == name) return &a;
    return nullptr;
}
int SkeletonData::findBone(const std::string& n) const { for (size_t i = 0; i < bones.size(); i++) if (bones[i].name == n) return (int)i; return -1; }
int SkeletonData::findSlot(const std::string& n) const { for (size_t i = 0; i < slots.size(); i++) if (slots[i].name == n) return (int)i; return -1; }

static Color hexColor(const char* s) {
    Color c;
    if (!s) return c;
    auto h = [&](int i) { char b[3] = {s[i], s[i + 1], 0}; return (float)std::strtol(b, nullptr, 16) / 255.0f; };
    size_t n = std::strlen(s);
    if (n >= 6) { c.r = h(0); c.g = h(2); c.b = h(4); }
    if (n >= 8) c.a = h(6);
    return c;
}

// Spine's vertex block: unweighted x, y pairs, or per vertex [count, (bone, x, y, weight) x count].
static void readVertices(const JsonValue& arr, int worldLength, Attachment& a) {
    a.worldVerticesLength = worldLength;
    a.vertices.clear(); a.bones.clear();
    if ((int)arr.size() == worldLength) {
        for (size_t i = 0; i < arr.size(); i++) a.vertices.push_back((float)arr[i].num);
        return;
    }
    for (size_t i = 0; i < arr.size();) {
        int n = (int)arr[i++].num;
        a.bones.push_back(n);
        for (int k = 0; k < n; k++, i += 4) {
            a.bones.push_back((int)arr[i].num);
            a.vertices.push_back((float)arr[i + 1].num); a.vertices.push_back((float)arr[i + 2].num); a.vertices.push_back((float)arr[i + 3].num);
        }
    }
}

static void readCurve(const JsonValue& key, Timeline& t, int frame) {
    float* c = &t.curves[(size_t)frame * 19];
    const JsonValue* cv = key.get("curve");
    if (!cv) { c[0] = 0; return; }
    if (cv->type == JsonValue::String) { c[0] = std::strcmp(cv->str.c_str(), "stepped") == 0 ? 1.0f : 0.0f; return; }
    if (cv->type != JsonValue::Array || cv->size() < 4) { c[0] = 0; return; }
    float cx1 = (float)(*cv)[0].num, cy1 = (float)(*cv)[1].num, cx2 = (float)(*cv)[2].num, cy2 = (float)(*cv)[3].num;
    // Forward differencing over ten segments, as the 3.4 runtime does (nine stored samples).
    float tmpx = (-cx1 * 2 + cx2) * 0.03f, tmpy = (-cy1 * 2 + cy2) * 0.03f;
    float dddfx = ((cx1 - cx2) * 3 + 1) * 0.006f, dddfy = ((cy1 - cy2) * 3 + 1) * 0.006f;
    float ddfx = tmpx * 2 + dddfx, ddfy = tmpy * 2 + dddfy;
    float dfx = cx1 * 0.3f + tmpx + dddfx * 0.16666667f, dfy = cy1 * 0.3f + tmpy + dddfy * 0.16666667f;
    c[0] = 2;
    float x = dfx, y = dfy;
    for (int i = 1; i < 19; i += 2) {
        c[i] = x; c[i + 1] = y;
        dfx += ddfx; dfy += ddfy; ddfx += dddfx; ddfy += dddfy;
        x += dfx; y += dfy;
    }
}

float Timeline::curvePercent(int frame, float percent) const {
    percent = percent < 0 ? 0 : percent > 1 ? 1 : percent;
    const float* c = &curves[(size_t)frame * 19];
    if (c[0] == 0) return percent;
    if (c[0] == 1) return 0;
    float x = 0;
    int i = 1;
    for (; i < 19; i += 2) {
        x = c[i];
        if (x >= percent) {
            float px = i == 1 ? 0 : c[i - 2], py = i == 1 ? 0 : c[i - 1];
            return py + (c[i + 1] - py) * (percent - px) / (x - px);
        }
    }
    float y = c[i - 1];
    return y + (1 - y) * (percent - x) / (1 - x);
}

bool SkeletonData::load(const char* text, size_t len, const Atlas& atlas, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    JsonDoc doc; const JsonValue& root = doc.root;
    if (!parseJson(text, len, doc)) return fail("bad json");
    if (const JsonValue* bs = root.get("bones")) {
        for (const JsonValue& b : bs->items()) {
            BoneData d;
            d.name = b.s("name", "");
            if (const char* p = b.s("parent", nullptr)) { d.parent = findBone(p); if (d.parent < 0) return fail("bone parent"); }
            d.length = b.f("length", 0); d.x = b.f("x", 0); d.y = b.f("y", 0); d.rotation = b.f("rotation", 0);
            d.scaleX = b.f("scaleX", 1); d.scaleY = b.f("scaleY", 1); d.shearX = b.f("shearX", 0); d.shearY = b.f("shearY", 0);
            d.inheritRotation = b.boolean("inheritRotation", true); d.inheritScale = b.boolean("inheritScale", true);
            bones.push_back(d);
        }
    }
    if (const JsonValue* ss = root.get("slots")) {
        for (const JsonValue& s : ss->items()) {
            SlotData d;
            d.name = s.s("name", "");
            d.bone = findBone(s.s("bone", ""));
            if (d.bone < 0) return fail("slot bone");
            d.color = hexColor(s.s("color", nullptr));
            d.attachment = s.s("attachment", "");
            std::string bl = s.s("blend", "normal");
            d.blend = bl == "additive" ? Blend::Additive : bl == "multiply" ? Blend::Multiply : bl == "screen" ? Blend::Screen : Blend::Normal;
            slots.push_back(d);
        }
    }
    auto boneList = [&](const JsonValue* arr, std::vector<int>& out) {
        if (arr) for (const JsonValue& v : arr->items()) out.push_back(findBone(v.str));
        for (int b : out) if (b < 0) return false;
        return true;
    };
    if (const JsonValue* is = root.get("ik")) {
        for (const JsonValue& k : is->items()) {
            IkData d; d.name = k.s("name", "");
            if (!boneList(k.get("bones"), d.bones) || d.bones.empty() || d.bones.size() > 2) return fail("ik bones");
            d.target = findBone(k.s("target", "")); if (d.target < 0) return fail("ik target");
            d.mix = k.f("mix", 1); d.bendDirection = k.boolean("bendPositive", true) ? 1 : -1;
            iks.push_back(d);
        }
    }
    if (const JsonValue* ts = root.get("transform")) {
        for (const JsonValue& k : ts->items()) {
            TransformData d; d.name = k.s("name", "");
            if (!boneList(k.get("bones"), d.bones)) return fail("transform bones");
            d.target = findBone(k.s("target", "")); if (d.target < 0) return fail("transform target");
            d.offsetRotation = k.f("rotation", 0); d.offsetX = k.f("x", 0); d.offsetY = k.f("y", 0);
            d.offsetScaleX = k.f("scaleX", 0); d.offsetScaleY = k.f("scaleY", 0); d.offsetShearY = k.f("shearY", 0);
            d.rotateMix = k.f("rotateMix", 1); d.translateMix = k.f("translateMix", 1); d.scaleMix = k.f("scaleMix", 1); d.shearMix = k.f("shearMix", 1);
            transforms.push_back(d);
        }
    }
    if (const JsonValue* ps = root.get("path")) {
        for (const JsonValue& k : ps->items()) {
            PathData d; d.name = k.s("name", "");
            if (!boneList(k.get("bones"), d.bones)) return fail("path bones");
            d.target = findSlot(k.s("target", "")); if (d.target < 0) return fail("path target");
            std::string pm = k.s("positionMode", "percent"), sm = k.s("spacingMode", "length"), rm = k.s("rotateMode", "tangent");
            d.positionMode = pm == "fixed" ? PositionMode::Fixed : PositionMode::Percent;
            d.spacingMode = sm == "fixed" ? SpacingMode::Fixed : sm == "percent" ? SpacingMode::Percent : SpacingMode::Length;
            d.rotateMode = rm == "chain" ? RotateMode::Chain : rm == "chainScale" ? RotateMode::ChainScale : RotateMode::Tangent;
            d.offsetRotation = k.f("rotation", 0); d.position = k.f("position", 0); d.spacing = k.f("spacing", 0);
            d.rotateMix = k.f("rotateMix", 1); d.translateMix = k.f("translateMix", 1);
            paths.push_back(d);
        }
    }
    // Default skin only (the creatures have no other).
    skin.resize(slots.size());
    if (const JsonValue* skins = root.get("skins")) {
        const JsonValue* def = skins->get("default");
        if (def) for (size_t si = 0; si < def->keys().size(); si++) {
            int slot = findSlot(def->keys()[si]);
            if (slot < 0) continue;
            const JsonValue& atts = def->items()[si];
            for (size_t ai = 0; ai < atts.keys().size(); ai++) {
                const JsonValue& m = atts.items()[ai];
                auto a = std::make_unique<Attachment>();
                a->name = atts.keys()[ai];
                a->path = m.s("path", a->name.c_str());
                a->color = hexColor(m.s("color", nullptr));
                std::string type = m.s("type", "region");
                if (type == "region") {
                    a->type = AttachmentType::Region;
                    const AtlasRegion* r = atlas.find(a->path);
                    if (!r) continue;
                    float w = m.f("width", 32), h = m.f("height", 32), sx = m.f("scaleX", 1), sy = m.f("scaleY", 1);
                    float rsx = w / r->origW * sx, rsy = h / r->origH * sy;
                    float lx = -w / 2 * sx + r->offX * rsx, ly = -h / 2 * sy + r->offY * rsy;
                    // A rotated region keeps its unrotated size: TextureAtlas.load stores packedWidth/Height rotated
                    // and RegionAttachment.updateOffset reads them swapped back (packedHeight across).
                    float pw0 = (float)r->w, ph0 = (float)r->h;
                    float lx2 = lx + pw0 * rsx, ly2 = ly + ph0 * rsy;
                    float rad = m.f("rotation", 0) * degRad, cs = std::cos(rad), sn = std::sin(rad);
                    float x = m.f("x", 0), y = m.f("y", 0);
                    float lxc = lx * cs + x, lxs = lx * sn, lyc = ly * cs + y, lys = ly * sn;
                    float lx2c = lx2 * cs + x, lx2s = lx2 * sn, ly2c = ly2 * cs + y, ly2s = ly2 * sn;
                    float* o = a->offset;
                    o[0] = lxc - lys;  o[1] = lyc + lxs;     // BL
                    o[2] = lxc - ly2s; o[3] = ly2c + lxs;    // UL
                    o[4] = lx2c - ly2s; o[5] = ly2c + lx2s;  // UR
                    o[6] = lx2c - lys; o[7] = lyc + lx2s;    // BR
                    float u, v, u2, v2; r->uv(atlas, u, v, u2, v2);
                    if (r->rotate) a->uvs = {u2, v2, u, v2, u, v, u2, v};
                    else a->uvs = {u, v2, u, v, u2, v, u2, v2};
                    a->page = r->page;
                } else if (type == "mesh" || type == "skinnedmesh" || type == "weightedmesh") {
                    a->type = AttachmentType::Mesh;
                    const AtlasRegion* r = atlas.find(a->path);
                    const JsonValue* uvs = m.get("uvs"); const JsonValue* tris = m.get("triangles"); const JsonValue* vs = m.get("vertices");
                    if (!r || !uvs || !tris || !vs) continue;
                    readVertices(*vs, (int)uvs->size(), *a);
                    for (const JsonValue& t : tris->items()) a->triangles.push_back((uint16_t)t.num);
                    float u, v, u2, v2; r->uv(atlas, u, v, u2, v2);
                    float W = u2 - u, H = v2 - v;
                    for (size_t i = 0; i + 1 < uvs->size(); i += 2) {
                        float s = (float)(*uvs)[i].num, t = (float)(*uvs)[i + 1].num;
                        if (r->rotate) { a->uvs.push_back(u + t * W); a->uvs.push_back(v + H - s * H); }
                        else { a->uvs.push_back(u + s * W); a->uvs.push_back(v + t * H); }
                    }
                    a->page = r->page;
                } else if (type == "path") {
                    a->type = AttachmentType::Path;
                    a->closed = m.boolean("closed", false); a->constantSpeed = m.boolean("constantSpeed", true);
                    int vc = m.i("vertexCount", 0);
                    if (const JsonValue* vs = m.get("vertices")) readVertices(*vs, vc * 2, *a);
                    if (const JsonValue* ls = m.get("lengths")) for (const JsonValue& l : ls->items()) a->lengths.push_back((float)l.num);
                } else if (type == "boundingbox") {
                    a->type = AttachmentType::BoundingBox;
                    int vc = m.i("vertexCount", 0);
                    if (const JsonValue* vs = m.get("vertices")) readVertices(*vs, vc * 2, *a);
                } else continue;   // linkedmesh: unused by the creatures
                skin[slot].emplace_back(a->name, std::move(a));
            }
        }
    }
    // Animations
    if (const JsonValue* anims = root.get("animations")) {
        for (size_t ai = 0; ai < anims->keys().size(); ai++) {
            Animation an; an.name = anims->keys()[ai];
            const JsonValue& am = anims->items()[ai];
            float dur = 0;
            auto keyed = [&](Timeline& t, const JsonValue& keys, int stride, auto&& fill) {
                t.stride = stride;
                int n = (int)keys.size();
                t.frames.assign((size_t)n * stride, 0.0f);
                t.curves.assign((size_t)(n > 1 ? n - 1 : 0) * 19, 0.0f);
                for (int k = 0; k < n; k++) {
                    const JsonValue& key = keys[k];
                    t.frames[(size_t)k * stride] = key.f("time", 0);
                    fill(key, &t.frames[(size_t)k * stride + 1], k);
                    if (k < n - 1) readCurve(key, t, k);
                }
                if (n) dur = std::fmax(dur, t.frames[(size_t)(n - 1) * stride]);
            };
            if (const JsonValue* bs = am.get("bones")) for (size_t bi = 0; bi < bs->keys().size(); bi++) {
                int bone = findBone(bs->keys()[bi]); if (bone < 0) continue;
                const JsonValue& tls = bs->items()[bi];
                for (size_t ti = 0; ti < tls.keys().size(); ti++) {
                    const std::string& tn = tls.keys()[ti]; const JsonValue& keys = tls.items()[ti];
                    Timeline t; t.index = bone;
                    if (tn == "rotate") { t.kind = Timeline::Rotate; keyed(t, keys, 2, [](const JsonValue& k, float* f, int) { f[0] = k.f("angle", 0); }); }
                    else if (tn == "translate" || tn == "scale" || tn == "shear") {
                        t.kind = tn == "translate" ? Timeline::Translate : tn == "scale" ? Timeline::Scale : Timeline::Shear;
                        float def = tn == "scale" ? 1.0f : 0.0f;
                        keyed(t, keys, 3, [def](const JsonValue& k, float* f, int) { f[0] = k.f("x", def); f[1] = k.f("y", def); });
                    } else continue;
                    an.timelines.push_back(std::move(t));
                }
            }
            if (const JsonValue* ss = am.get("slots")) for (size_t si = 0; si < ss->keys().size(); si++) {
                int slot = findSlot(ss->keys()[si]); if (slot < 0) continue;
                const JsonValue& tls = ss->items()[si];
                for (size_t ti = 0; ti < tls.keys().size(); ti++) {
                    const std::string& tn = tls.keys()[ti]; const JsonValue& keys = tls.items()[ti];
                    Timeline t; t.index = slot;
                    if (tn == "attachment") {
                        t.kind = Timeline::Attachment;
                        keyed(t, keys, 1, [&t](const JsonValue& k, float*, int) { const JsonValue* nm = k.get("name"); t.names.push_back(nm && nm->type == JsonValue::String ? nm->str : std::string()); });
                        std::fill(t.curves.begin(), t.curves.end(), 0.0f);
                    } else if (tn == "color") {
                        t.kind = Timeline::Color;
                        keyed(t, keys, 5, [](const JsonValue& k, float* f, int) { Color c = hexColor(k.s("color", "ffffffff")); f[0] = c.r; f[1] = c.g; f[2] = c.b; f[3] = c.a; });
                    } else continue;
                    an.timelines.push_back(std::move(t));
                }
            }
            if (const JsonValue* is = am.get("ik")) for (size_t k = 0; k < is->keys().size(); k++) {
                int idx = -1; for (size_t j = 0; j < iks.size(); j++) if (iks[j].name == is->keys()[k]) idx = (int)j;
                if (idx < 0) continue;
                Timeline t; t.kind = Timeline::Ik; t.index = idx;
                keyed(t, is->items()[k], 3, [](const JsonValue& v, float* f, int) { f[0] = v.f("mix", 1); f[1] = v.boolean("bendPositive", true) ? 1.0f : -1.0f; });
                an.timelines.push_back(std::move(t));
            }
            if (const JsonValue* ts = am.get("transform")) for (size_t k = 0; k < ts->keys().size(); k++) {
                int idx = -1; for (size_t j = 0; j < transforms.size(); j++) if (transforms[j].name == ts->keys()[k]) idx = (int)j;
                if (idx < 0) continue;
                Timeline t; t.kind = Timeline::Transform; t.index = idx;
                keyed(t, ts->items()[k], 5, [](const JsonValue& v, float* f, int) { f[0] = v.f("rotateMix", 1); f[1] = v.f("translateMix", 1); f[2] = v.f("scaleMix", 1); f[3] = v.f("shearMix", 1); });
                an.timelines.push_back(std::move(t));
            }
            if (const JsonValue* ps = am.get("paths")) for (size_t k = 0; k < ps->keys().size(); k++) {
                int idx = -1; for (size_t j = 0; j < paths.size(); j++) if (paths[j].name == ps->keys()[k]) idx = (int)j;
                if (idx < 0) continue;
                const JsonValue& tls = ps->items()[k];
                for (size_t ti = 0; ti < tls.keys().size(); ti++) {
                    const std::string& tn = tls.keys()[ti];
                    Timeline t; t.index = idx;
                    if (tn == "position" || tn == "spacing") {
                        t.kind = tn == "position" ? Timeline::PathPosition : Timeline::PathSpacing;
                        std::string key = tn;
                        keyed(t, tls.items()[ti], 2, [key](const JsonValue& v, float* f, int) { f[0] = v.f(key.c_str(), 0); });
                    } else if (tn == "mix") {
                        t.kind = Timeline::PathMix;
                        keyed(t, tls.items()[ti], 3, [](const JsonValue& v, float* f, int) { f[0] = v.f("rotateMix", 1); f[1] = v.f("translateMix", 1); });
                    } else continue;
                    an.timelines.push_back(std::move(t));
                }
            }
            const JsonValue* deform = am.get("deform"); if (!deform) deform = am.get("ffd");
            if (deform) for (size_t sk = 0; sk < deform->keys().size(); sk++) {
                if (deform->keys()[sk] != "default") continue;
                const JsonValue& slotsMap = deform->items()[sk];
                for (size_t si = 0; si < slotsMap.keys().size(); si++) {
                    int slot = findSlot(slotsMap.keys()[si]); if (slot < 0) continue;
                    const JsonValue& attMap = slotsMap.items()[si];
                    for (size_t ai2 = 0; ai2 < attMap.keys().size(); ai2++) {
                        const Attachment* att = attachment(slot, attMap.keys()[ai2]);
                        if (!att || (att->type != AttachmentType::Mesh && att->type != AttachmentType::Path)) continue;
                        bool weighted = !att->bones.empty();
                        size_t dl = weighted ? att->vertices.size() / 3 * 2 : att->vertices.size();
                        Timeline t; t.kind = Timeline::Deform; t.index = slot; t.attachment = att;
                        keyed(t, attMap.items()[ai2], 1, [&](const JsonValue& v, float*, int) {
                            std::vector<float> d;
                            const JsonValue* vv = v.get("vertices");
                            if (!vv) d = weighted ? std::vector<float>(dl, 0.0f) : att->vertices;
                            else {
                                d.assign(dl, 0.0f);
                                int start = v.i("offset", 0);
                                for (size_t i = 0; i < vv->size() && start + i < dl; i++) d[start + i] = (float)(*vv)[i].num;
                                if (!weighted) for (size_t i = 0; i < dl; i++) d[i] += att->vertices[i];
                            }
                            t.verts.push_back(std::move(d));
                        });
                        an.timelines.push_back(std::move(t));
                    }
                }
            }
            const JsonValue* dro = am.get("drawOrder"); if (!dro) dro = am.get("draworder");
            if (dro) {
                Timeline t; t.kind = Timeline::DrawOrder;
                int sc = (int)slots.size();
                keyed(t, *dro, 1, [&](const JsonValue& v, float*, int) {
                    std::vector<int> order;
                    const JsonValue* offs = v.get("offsets");
                    if (offs) {
                        order.assign(sc, -1);
                        std::vector<int> unchanged(sc - offs->size());
                        int orig = 0, un = 0;
                        for (const JsonValue& o : offs->items()) {
                            int si = findSlot(o.s("slot", ""));
                            while (orig != si) unchanged[un++] = orig++;
                            order[orig + o.i("offset", 0)] = orig; orig++;
                        }
                        while (orig < sc) unchanged[un++] = orig++;
                        for (int i = sc - 1; i >= 0; i--) if (order[i] == -1) order[i] = unchanged[--un];
                    }
                    t.orders.push_back(std::move(order));
                });
                std::fill(t.curves.begin(), t.curves.end(), 0.0f);
                an.timelines.push_back(std::move(t));
            }
            if (const JsonValue* ev = am.get("events")) for (const JsonValue& e : ev->items()) { an.events.push_back(e.f("time", 0)); dur = std::fmax(dur, an.events.back()); }
            an.duration = dur;
            animations.push_back(std::move(an));
        }
    }
    return true;
}

// ---- skeleton ------------------------------------------------------------------------------------------------------
Skeleton::Skeleton(const SkeletonData& d) : data(d) {
    bones.resize(d.bones.size());
    children.resize(d.bones.size());
    for (size_t i = 0; i < d.bones.size(); i++) if (d.bones[i].parent >= 0) children[d.bones[i].parent].push_back((int)i);
    slots.resize(d.slots.size());
    iks.resize(d.iks.size()); tfs.resize(d.transforms.size()); pcs.resize(d.paths.size());
    setupPose();
    buildCache();
}

void Skeleton::sortBone(int b) {
    if (bones[b].sorted) return;
    if (data.bones[b].parent >= 0) sortBone(data.bones[b].parent);
    bones[b].sorted = true;
    cache.push_back({Up::Bone, b});
}
void Skeleton::sortReset(const std::vector<int>& bs) {
    for (int b : bs) { if (bones[b].sorted) sortReset(children[b]); bones[b].sorted = false; }
}
void Skeleton::sortPathAttachment(const Attachment* a, int slotBone) {
    if (!a || a->type != AttachmentType::Path) return;
    if (a->bones.empty()) { sortBone(slotBone); return; }
    for (size_t i = 0; i < a->bones.size();) {
        int n = a->bones[i++];
        for (int k = 0; k < n; k++) sortBone(a->bones[i++]);
    }
}

// Update order: IK constraints (shallowest first), then path, then transform constraints, each after the bones it reads,
// and the bones it moves' children after it; then the remaining bones.
void Skeleton::buildCache() {
    cache.clear();
    for (Bone& b : bones) b.sorted = false;
    std::vector<int> ikOrder(data.iks.size()), level(data.iks.size());
    for (size_t i = 0; i < data.iks.size(); i++) {
        int lv = 0; for (int p = data.bones[data.iks[i].bones[0]].parent; p >= 0; p = data.bones[p].parent) lv++;
        level[i] = lv; ikOrder[i] = (int)i;
    }
    for (size_t i = 1; i < ikOrder.size(); i++) {            // stable insertion sort by level
        int ik = ikOrder[i]; size_t j = i;
        while (j > 0 && level[ikOrder[j - 1]] >= level[ik]) { ikOrder[j] = ikOrder[j - 1]; j--; }
        ikOrder[j] = ik;
    }
    for (int k : ikOrder) {
        const IkData& c = data.iks[k];
        sortBone(c.target);
        int parent = c.bones.front();
        sortBone(parent);
        cache.push_back({Up::Ik, k});
        sortReset(children[parent]);
        bones[c.bones.back()].sorted = true;
    }
    for (size_t k = 0; k < data.paths.size(); k++) {
        const PathData& c = data.paths[k];
        int slotBone = data.slots[c.target].bone;
        for (auto& e : data.skin[c.target]) sortPathAttachment(e.second.get(), slotBone);
        for (int b : c.bones) sortBone(b);
        cache.push_back({Up::Path, (int)k});
        for (int b : c.bones) sortReset(children[b]);
        for (int b : c.bones) bones[b].sorted = true;
    }
    for (size_t k = 0; k < data.transforms.size(); k++) {
        const TransformData& c = data.transforms[k];
        sortBone(c.target);
        for (int b : c.bones) sortBone(b);
        cache.push_back({Up::Transform, (int)k});
        for (int b : c.bones) sortReset(children[b]);
        for (int b : c.bones) bones[b].sorted = true;
    }
    for (size_t b = 0; b < bones.size(); b++) sortBone((int)b);
}

void Skeleton::setupPose() {
    for (size_t i = 0; i < bones.size(); i++) {
        const BoneData& d = data.bones[i]; Bone& b = bones[i];
        b.x = d.x; b.y = d.y; b.rotation = d.rotation; b.scaleX = d.scaleX; b.scaleY = d.scaleY; b.shearX = d.shearX; b.shearY = d.shearY;
    }
    for (size_t i = 0; i < slots.size(); i++) {
        slots[i].color = data.slots[i].color;
        slots[i].attachment = data.slots[i].attachment.empty() ? nullptr : data.attachment((int)i, data.slots[i].attachment);
        slots[i].deform.clear();
    }
    drawOrder.resize(slots.size());
    for (size_t i = 0; i < slots.size(); i++) drawOrder[i] = (int)i;
    for (size_t i = 0; i < iks.size(); i++) iks[i] = {data.iks[i].mix, data.iks[i].bendDirection};
    for (size_t i = 0; i < tfs.size(); i++) { auto& d = data.transforms[i]; tfs[i] = {d.rotateMix, d.translateMix, d.scaleMix, d.shearMix}; }
    for (size_t i = 0; i < pcs.size(); i++) { auto& d = data.paths[i]; pcs[i] = {d.position, d.spacing, d.rotateMix, d.translateMix}; }
}

// For a timeline at time t: the key index whose value applies (k, with percent = 0) or the pair (k - 1, k) to blend.
// Returns -1 when t is before the first key: a stateless pose (hold) then uses the last key, the game's stateful
// player leaves the value as the previous frame set it.
static int keyAt(const Timeline& tl, float t, bool hold, int& k, float& percent) {
    int n = tl.frameCount();
    const float* f = tl.frames.data();
    int s = tl.stride;
    if (t < f[0] && !hold) return -1;
    if (t < f[0] || t >= f[(n - 1) * s]) { k = n - 1; percent = -1; return 0; }
    int hi = 1; for (int lo = n; hi < lo;) { const int m = (hi + lo) / 2; if (f[m * s] <= t) hi = m + 1; else lo = m; }   // the first key after t
    float ft = f[hi * s], pt = f[(hi - 1) * s];
    percent = tl.curvePercent(hi - 1, 1 - (t - ft) / (pt - ft));
    k = hi;
    return 1;
}
static float wrap180(float a) { while (a > 180) a -= 360; while (a < -180) a += 360; return a; }

void Skeleton::apply(const Animation& anim, float t, float alpha, bool hold) {
    for (const Timeline& tl : anim.timelines) {
        int n = tl.frameCount();
        if (!n) continue;
        int k; float pc;
        int r = keyAt(tl, t, hold, k, pc);
        if (r < 0) continue;
        bool blend = r == 1;
        const float* f = tl.frames.data(); int s = tl.stride;
        auto val = [&](int j) { return blend ? f[(k - 1) * s + 1 + j] + (f[k * s + 1 + j] - f[(k - 1) * s + 1 + j]) * pc : f[k * s + 1 + j]; };
        auto mixTo = [&](float& v, float target) { v = alpha >= 1 ? target : v + (target - v) * alpha; };
        switch (tl.kind) {
        case Timeline::Rotate: {
            Bone& b = bones[tl.index]; float r0 = data.bones[tl.index].rotation, target;
            if (!blend) target = r0 + f[k * s + 1];
            else { float prev = f[(k - 1) * s + 1]; target = r0 + prev + wrap180(f[k * s + 1] - prev) * pc; }
            if (alpha >= 1) b.rotation = target;
            else b.rotation += wrap180(target - b.rotation) * alpha;   // the short way round
            break;
        }
        case Timeline::Translate: { Bone& b = bones[tl.index]; mixTo(b.x, data.bones[tl.index].x + val(0)); mixTo(b.y, data.bones[tl.index].y + val(1)); break; }
        case Timeline::Scale: { Bone& b = bones[tl.index]; mixTo(b.scaleX, data.bones[tl.index].scaleX * val(0)); mixTo(b.scaleY, data.bones[tl.index].scaleY * val(1)); break; }
        case Timeline::Shear: { Bone& b = bones[tl.index]; mixTo(b.shearX, data.bones[tl.index].shearX + val(0)); mixTo(b.shearY, data.bones[tl.index].shearY + val(1)); break; }
        case Timeline::Color: { Color& c = slots[tl.index].color; mixTo(c.r, val(0)); mixTo(c.g, val(1)); mixTo(c.b, val(2)); mixTo(c.a, val(3)); break; }
        case Timeline::Attachment: {   // not mixed
            int key = blend ? k - 1 : k;
            if (tl.found.empty()) for (auto& nm : tl.names) tl.found.push_back(nm.empty() ? nullptr : data.attachment(tl.index, nm));
            const Attachment* a = tl.found[key];
            if (slots[tl.index].attachment != a) { slots[tl.index].attachment = a; slots[tl.index].deform.clear(); }
            break;
        }
        case Timeline::Deform: {
            Slot& sl = slots[tl.index];
            if (sl.attachment != tl.attachment) break;
            const std::vector<float>& a = tl.verts[blend ? k - 1 : k];
            float w = sl.deform.size() == a.size() ? alpha : 1;   // nothing to mix from yet
            sl.deform.resize(a.size());
            for (size_t i = 0; i < a.size(); i++) {
                float v = blend ? a[i] + (tl.verts[k][i] - a[i]) * pc : a[i];
                sl.deform[i] = w >= 1 ? v : sl.deform[i] + (v - sl.deform[i]) * w;
            }
            break;
        }
        case Timeline::DrawOrder: {   // not mixed
            const std::vector<int>& o = tl.orders[blend ? k - 1 : k];
            if (o.empty()) for (size_t i = 0; i < drawOrder.size(); i++) drawOrder[i] = (int)i;
            else drawOrder = o;
            break;
        }
        case Timeline::Ik: mixTo(iks[tl.index].mix, val(0)); iks[tl.index].bend = (int)f[(blend ? k - 1 : k) * s + 2]; break;
        case Timeline::Transform: { Tf& x = tfs[tl.index]; mixTo(x.rotateMix, val(0)); mixTo(x.translateMix, val(1)); mixTo(x.scaleMix, val(2)); mixTo(x.shearMix, val(3)); break; }
        case Timeline::PathPosition: mixTo(pcs[tl.index].position, val(0)); break;
        case Timeline::PathSpacing: mixTo(pcs[tl.index].spacing, val(0)); break;
        case Timeline::PathMix: mixTo(pcs[tl.index].rotateMix, val(0)); mixTo(pcs[tl.index].translateMix, val(1)); break;
        }
    }
}

void Skeleton::mix(const Animation& anim, float time, bool loop, float alpha) {
    if (loop && anim.duration > 0) time = std::fmod(time, anim.duration);
    apply(anim, time, alpha, false);
}

void Skeleton::boneUpdate(int i, float x, float y, float rotation, float sx, float sy, float shx, float shy) {
    Bone& bn = bones[i]; const BoneData& bd = data.bones[i];
    bn.appliedRotation = rotation;
    float rotationY = rotation + 90 + shy;
    float la = cosDeg(rotation + shx) * sx, lb = cosDeg(rotationY) * sy;
    float lc = sinDeg(rotation + shx) * sx, ld = sinDeg(rotationY) * sy;
    if (bd.parent < 0) {
        bn.a = la; bn.b = lb; bn.c = lc; bn.d = ld; bn.worldX = x; bn.worldY = y;
        bn.worldSignX = signum(sx); bn.worldSignY = signum(sy);
        return;
    }
    const Bone& p = bones[bd.parent];
    float pa = p.a, pb = p.b, pc = p.c, pd = p.d;
    bn.worldX = pa * x + pb * y + p.worldX;
    bn.worldY = pc * x + pd * y + p.worldY;
    bn.worldSignX = p.worldSignX * signum(sx);
    bn.worldSignY = p.worldSignY * signum(sy);
    if (bd.inheritRotation && bd.inheritScale) {
        bn.a = pa * la + pb * lc; bn.b = pa * lb + pb * ld; bn.c = pc * la + pd * lc; bn.d = pc * lb + pd * ld;
        return;
    }
    if (bd.inheritRotation) {                                   // rotation only: the ancestors' rotations, no scale
        pa = 1; pb = 0; pc = 0; pd = 1;
        int q = bd.parent;
        do {
            float cs = cosDeg(bones[q].appliedRotation), sn = sinDeg(bones[q].appliedRotation);
            float t = pa * cs + pb * sn; pb = pb * cs - pa * sn; pa = t;
            t = pc * cs + pd * sn; pd = pd * cs - pc * sn; pc = t;
            if (!data.bones[q].inheritRotation) break;
            q = data.bones[q].parent;
        } while (q >= 0);
    } else if (bd.inheritScale) {                               // scale only
        pa = 1; pb = 0; pc = 0; pd = 1;
        int q = bd.parent;
        do {
            float cs = cosDeg(bones[q].appliedRotation), sn = sinDeg(bones[q].appliedRotation);
            float psx = bones[q].scaleX, psy = bones[q].scaleY;
            float za = cs * psx, zb = sn * psy, zc = sn * psx, zd = cs * psy;
            float t = pa * za + pb * zc; pb = pb * zd - pa * zb; pa = t;
            t = pc * za + pd * zc; pd = pd * zd - pc * zb; pc = t;
            if (psx >= 0) sn = -sn;
            t = pa * cs + pb * sn; pb = pb * cs - pa * sn; pa = t;
            t = pc * cs + pd * sn; pd = pd * cs - pc * sn; pc = t;
            if (!data.bones[q].inheritScale) break;
            q = data.bones[q].parent;
        } while (q >= 0);
    } else { pa = 1; pb = 0; pc = 0; pd = 1; }
    bn.a = pa * la + pb * lc; bn.b = pa * lb + pb * ld; bn.c = pc * la + pd * lc; bn.d = pc * lb + pd * ld;
}

void Skeleton::ik1(int bi, float targetX, float targetY, float alpha) {
    Bone& bone = bones[bi];
    int ppi = data.bones[bi].parent;
    float pa = 1, pb = 0, pc = 0, pd = 1, pwx = 0, pwy = 0;
    if (ppi >= 0) { const Bone& pp = bones[ppi]; pa = pp.a; pb = pp.b; pc = pp.c; pd = pp.d; pwx = pp.worldX; pwy = pp.worldY; }
    float id = 1 / (pa * pd - pb * pc);
    float x = targetX - pwx, y = targetY - pwy;
    float tx = (x * pd - y * pb) * id - bone.x, ty = (y * pa - x * pc) * id - bone.y;
    float rotationIK = atan2(ty, tx) * radDeg - bone.shearX - bone.rotation;
    if (bone.scaleX < 0) rotationIK += 180;
    if (rotationIK > 180) rotationIK -= 360; else if (rotationIK < -180) rotationIK += 360;
    boneUpdate(bi, bone.x, bone.y, bone.rotation + rotationIK * alpha, bone.scaleX, bone.scaleY, bone.shearX, bone.shearY);
}

void Skeleton::ik2(int pi, int ci, float targetX, float targetY, int bendDir, float alpha) {
    Bone& parent = bones[pi]; Bone& child = bones[ci];
    if (alpha == 0) { boneUpdate(ci, child.x, child.y, child.rotation, child.scaleX, child.scaleY, child.shearX, child.shearY); return; }
    float px = parent.x, py = parent.y, psx = parent.scaleX, psy = parent.scaleY, csx = child.scaleX;
    int os1, os2, s2;
    if (psx < 0) { psx = -psx; os1 = 180; s2 = -1; } else { os1 = 0; s2 = 1; }
    if (psy < 0) { psy = -psy; s2 = -s2; }
    if (csx < 0) { csx = -csx; os2 = 180; } else os2 = 0;
    float cx = child.x, cy, cwx, cwy, a = parent.a, b = parent.b, c = parent.c, d = parent.d;
    bool u = std::fabs(psx - psy) <= 0.0001f;
    if (!u) { cy = 0; cwx = a * cx + parent.worldX; cwy = c * cx + parent.worldY; }
    else { cy = child.y; cwx = a * cx + b * cy + parent.worldX; cwy = c * cx + d * cy + parent.worldY; }
    int ppi = data.bones[pi].parent;
    float pwx = 0, pwy = 0;
    if (ppi >= 0) { const Bone& pp = bones[ppi]; a = pp.a; b = pp.b; c = pp.c; d = pp.d; pwx = pp.worldX; pwy = pp.worldY; }
    else { a = 1; b = 0; c = 0; d = 1; }
    float id = 1 / (a * d - b * c), x = targetX - pwx, y = targetY - pwy;
    float tx = (x * d - y * b) * id - px, ty = (y * a - x * c) * id - py;
    x = cwx - pwx; y = cwy - pwy;
    float dx = (x * d - y * b) * id - px, dy = (y * a - x * c) * id - py;
    float l1 = std::sqrt(dx * dx + dy * dy), l2 = data.bones[ci].length * csx, a1, a2;
    if (u) {
        l2 *= psx;
        float cs = (tx * tx + ty * ty - l1 * l1 - l2 * l2) / (2 * l1 * l2);
        if (cs < -1) cs = -1; else if (cs > 1) cs = 1;
        a2 = std::acos(cs) * bendDir;
        a = l1 + l2 * cs; b = l2 * std::sin(a2);
        a1 = atan2(ty * a - tx * b, tx * a + ty * b);
    } else {
        a = psx * l2; b = psy * l2;
        float aa = a * a, bb = b * b, dd = tx * tx + ty * ty, ta = atan2(ty, tx);
        c = bb * l1 * l1 + aa * dd - aa * bb;
        float c1 = -2 * bb * l1, c2 = bb - aa;
        d = c1 * c1 - 4 * c2 * c;
        bool done = false;
        if (d >= 0) {
            float q = std::sqrt(d);
            if (c1 < 0) q = -q;
            q = -(c1 + q) / 2;
            float r0 = q / c2, r1 = c / q;
            float r = std::fabs(r0) < std::fabs(r1) ? r0 : r1;
            if (r * r <= dd) {
                y = std::sqrt(dd - r * r) * bendDir;
                a1 = ta - atan2(y, r);
                a2 = atan2(y / psy, (r - l1) / psx);
                done = true;
            }
        }
        if (!done) {
            float minAngle = 0, minDist = 3.4e38f, minX = 0, minY = 0;
            float maxAngle = 0, maxDist = 0, maxX = 0, maxY = 0;
            x = l1 + a; d = x * x;
            if (d > maxDist) { maxAngle = 0; maxDist = d; maxX = x; }
            x = l1 - a; d = x * x;
            if (d < minDist) { minAngle = PI; minDist = d; minX = x; }
            float angle = std::acos(-a * l1 / (aa - bb));
            x = a * std::cos(angle) + l1; y = b * std::sin(angle); d = x * x + y * y;
            if (d < minDist) { minAngle = angle; minDist = d; minX = x; minY = y; }
            if (d > maxDist) { maxAngle = angle; maxDist = d; maxX = x; maxY = y; }
            if (dd <= (minDist + maxDist) / 2) { a1 = ta - atan2(minY * bendDir, minX); a2 = minAngle * bendDir; }
            else { a1 = ta - atan2(maxY * bendDir, maxX); a2 = maxAngle * bendDir; }
        }
    }
    float os = atan2(cy, cx) * s2;
    float rotation = parent.rotation;
    a1 = (a1 - os) * radDeg + os1 - rotation;
    if (a1 > 180) a1 -= 360; else if (a1 < -180) a1 += 360;
    boneUpdate(pi, px, py, rotation + a1 * alpha, parent.scaleX, parent.scaleY, 0, 0);
    rotation = child.rotation;
    a2 = ((a2 + os) * radDeg - child.shearX) * s2 + os2 - rotation;
    if (a2 > 180) a2 -= 360; else if (a2 < -180) a2 += 360;
    boneUpdate(ci, cx, cy, rotation + a2 * alpha, child.scaleX, child.scaleY, child.shearX, child.shearY);
}

void Skeleton::transform(int k) {
    const TransformData& dt = data.transforms[k]; const Tf& m = tfs[k];
    const Bone& tg = bones[dt.target];
    float ta = tg.a, tb = tg.b, tc = tg.c, td = tg.d;
    for (int bi : dt.bones) {
        Bone& bone = bones[bi];
        if (m.rotateMix > 0) {
            float a = bone.a, b = bone.b, c = bone.c, d = bone.d;
            float r = atan2(tc, ta) - atan2(c, a) + dt.offsetRotation * degRad;
            if (r > PI) r -= PI2; else if (r < -PI) r += PI2;
            r *= m.rotateMix;
            float cs = cos(r), sn = sin(r);
            bone.a = cs * a - sn * c; bone.b = cs * b - sn * d; bone.c = sn * a + cs * c; bone.d = sn * b + cs * d;
        }
        if (m.translateMix > 0) {
            float wx = dt.offsetX * tg.a + dt.offsetY * tg.b + tg.worldX, wy = dt.offsetX * tg.c + dt.offsetY * tg.d + tg.worldY;
            bone.worldX += (wx - bone.worldX) * m.translateMix;
            bone.worldY += (wy - bone.worldY) * m.translateMix;
        }
        if (m.scaleMix > 0) {
            float bs = std::sqrt(bone.a * bone.a + bone.c * bone.c), ts = std::sqrt(ta * ta + tc * tc);
            float s = bs > 0.00001f ? (bs + (ts - bs + dt.offsetScaleX) * m.scaleMix) / bs : 0;
            bone.a *= s; bone.c *= s;
            bs = std::sqrt(bone.b * bone.b + bone.d * bone.d); ts = std::sqrt(tb * tb + td * td);
            s = bs > 0.00001f ? (bs + (ts - bs + dt.offsetScaleY) * m.scaleMix) / bs : 0;
            bone.b *= s; bone.d *= s;
        }
        if (m.shearMix > 0) {
            float b = bone.b, d = bone.d, by = atan2(d, b);
            float r = atan2(td, tb) - atan2(tc, ta) - (by - atan2(bone.c, bone.a));
            if (r > PI) r -= PI2; else if (r < -PI) r += PI2;
            r = by + (r + dt.offsetShearY * degRad) * m.shearMix;
            float s = std::sqrt(b * b + d * d);
            bone.b = cos(r) * s; bone.d = sin(r) * s;
        }
    }
}

// World positions of a vertex attachment's vertices [start, start + count) (in floats) into out.
void Skeleton::computeWorldVertices(int si, const Attachment& a, int start, int count, float* out) const {
    const Slot& sl = slots[si];
    const float* verts = a.vertices.data();
    if (a.bones.empty()) {
        if (!sl.deform.empty() && sl.attachment == &a) verts = sl.deform.data();
        const Bone& bn = bones[data.slots[si].bone];
        for (int v = start, w = 0; w < count; v += 2, w += 2) {
            float vx = verts[v], vy = verts[v + 1];
            out[w] = vx * bn.a + vy * bn.b + bn.worldX;
            out[w + 1] = vx * bn.c + vy * bn.d + bn.worldY;
        }
        return;
    }
    int v = 0, skip = 0;
    for (int i = 0; i < start; i += 2) { int n = a.bones[v]; v += n + 1; skip += n; }
    const float* deform = (!sl.deform.empty() && sl.attachment == &a) ? sl.deform.data() : nullptr;
    for (int w = 0, b = skip * 3, f = skip * 2; w < count; w += 2) {
        float wx = 0, wy = 0;
        int n = a.bones[v++]; n += v;
        for (; v < n; v++, b += 3, f += 2) {
            const Bone& bn = bones[a.bones[v]];
            float vx = verts[b], vy = verts[b + 1], wt = verts[b + 2];
            if (deform) { vx += deform[f]; vy += deform[f + 1]; }
            wx += (vx * bn.a + vy * bn.b + bn.worldX) * wt;
            wy += (vx * bn.c + vy * bn.d + bn.worldY) * wt;
        }
        out[w] = wx; out[w + 1] = wy;
    }
}

static void addBefore(float p, const float* t, float* out) {
    float x1 = t[0], y1 = t[1], dx = t[2] - x1, dy = t[3] - y1, r = atan2(dy, dx);
    out[0] = x1 + p * cos(r); out[1] = y1 + p * sin(r); out[2] = r;
}
static void addAfter(float p, const float* t, float* out) {
    float x1 = t[2], y1 = t[3], dx = x1 - t[0], dy = y1 - t[1], r = atan2(dy, dx);
    out[0] = x1 + p * cos(r); out[1] = y1 + p * sin(r); out[2] = r;
}
static void addCurve(float p, float x1, float y1, float cx1, float cy1, float cx2, float cy2, float x2, float y2, float* out, bool tangents) {
    if (p == 0) p = 0.0001f;
    float tt = p * p, ttt = tt * p, u = 1 - p, uu = u * u, uuu = uu * u;
    float ut = u * p, ut3 = ut * 3, uut3 = u * ut3, utt3 = ut3 * p;
    float x = x1 * uuu + cx1 * uut3 + cx2 * utt3 + x2 * ttt, y = y1 * uuu + cy1 * uut3 + cy2 * utt3 + y2 * ttt;
    out[0] = x; out[1] = y;
    if (tangents) out[2] = atan2(y - (y1 * uu + cy1 * ut * 2 + cy2 * tt), x - (x1 * uu + cx1 * ut * 2 + cx2 * tt));
}

const float* Skeleton::pathPositions(int si, const Attachment& path, int spacesCount, bool tangents, bool percentPosition, bool percentSpacing, float position) {
    positions.assign((size_t)spacesCount * 3 + 2, 0.0f);
    float* out = positions.data();
    float* sp = spaces.data();
    bool closed = path.closed;
    int verticesLength = path.worldVerticesLength, curveCount = verticesLength / 6, prevCurve = -1;
    const int BEFORE = -2, AFTER = -3;
    if (!path.constantSpeed) {
        const float* lengths = path.lengths.data();
        curveCount -= closed ? 1 : 2;
        float pathLength = lengths[curveCount];
        if (percentPosition) position *= pathLength;
        if (percentSpacing) for (int i = 0; i < spacesCount; i++) sp[i] *= pathLength;
        float world[8];
        for (int i = 0, o = 0, curve = 0; i < spacesCount; i++, o += 3) {
            float space = sp[i];
            position += space;
            float p = position;
            if (closed) { p = std::fmod(p, pathLength); if (p < 0) p += pathLength; curve = 0; }
            else if (p < 0) {
                if (prevCurve != BEFORE) { prevCurve = BEFORE; computeWorldVertices(si, path, 2, 4, world); }
                addBefore(p, world, out + o); continue;
            } else if (p > pathLength) {
                if (prevCurve != AFTER) { prevCurve = AFTER; computeWorldVertices(si, path, verticesLength - 6, 4, world); }
                addAfter(p - pathLength, world, out + o); continue;
            }
            for (;; curve++) {
                float length = lengths[curve];
                if (p > length) continue;
                if (curve == 0) p /= length;
                else { float prev = lengths[curve - 1]; p = (p - prev) / (length - prev); }
                break;
            }
            if (curve != prevCurve) {
                prevCurve = curve;
                if (closed && curve == curveCount) { computeWorldVertices(si, path, verticesLength - 4, 4, world); computeWorldVertices(si, path, 0, 4, world + 4); }
                else computeWorldVertices(si, path, curve * 6 + 2, 8, world);
            }
            addCurve(p, world[0], world[1], world[2], world[3], world[4], world[5], world[6], world[7], out + o, tangents || (i > 0 && space == 0));
        }
        return out;
    }
    std::vector<float>& wv = scratch;
    if (closed) {
        verticesLength += 2;
        wv.assign(verticesLength, 0.0f);
        computeWorldVertices(si, path, 2, verticesLength - 4, wv.data());
        computeWorldVertices(si, path, 0, 2, wv.data() + verticesLength - 4);
        wv[verticesLength - 2] = wv[0]; wv[verticesLength - 1] = wv[1];
    } else {
        curveCount--;
        verticesLength -= 4;
        wv.assign(verticesLength, 0.0f);
        computeWorldVertices(si, path, 2, verticesLength, wv.data());
    }
    const float* world = wv.data();
    curvesTmp.assign(curveCount, 0.0f);
    float pathLength = 0;
    float x1 = world[0], y1 = world[1], cx1 = 0, cy1 = 0, cx2 = 0, cy2 = 0, x2 = 0, y2 = 0;
    float tmpx, tmpy, dddfx, dddfy, ddfx, ddfy, dfx, dfy;
    for (int i = 0, w = 2; i < curveCount; i++, w += 6) {
        cx1 = world[w]; cy1 = world[w + 1]; cx2 = world[w + 2]; cy2 = world[w + 3]; x2 = world[w + 4]; y2 = world[w + 5];
        tmpx = (x1 - cx1 * 2 + cx2) * 0.1875f; tmpy = (y1 - cy1 * 2 + cy2) * 0.1875f;
        dddfx = ((cx1 - cx2) * 3 - x1 + x2) * 0.09375f; dddfy = ((cy1 - cy2) * 3 - y1 + y2) * 0.09375f;
        ddfx = tmpx * 2 + dddfx; ddfy = tmpy * 2 + dddfy;
        dfx = (cx1 - x1) * 0.75f + tmpx + dddfx * 0.16666667f; dfy = (cy1 - y1) * 0.75f + tmpy + dddfy * 0.16666667f;
        pathLength += std::sqrt(dfx * dfx + dfy * dfy);
        dfx += ddfx; dfy += ddfy; ddfx += dddfx; ddfy += dddfy;
        pathLength += std::sqrt(dfx * dfx + dfy * dfy);
        dfx += ddfx; dfy += ddfy;
        pathLength += std::sqrt(dfx * dfx + dfy * dfy);
        dfx += ddfx + dddfx; dfy += ddfy + dddfy;
        pathLength += std::sqrt(dfx * dfx + dfy * dfy);
        curvesTmp[i] = pathLength;
        x1 = x2; y1 = y2;
    }
    if (percentPosition) position *= pathLength;
    if (percentSpacing) for (int i = 0; i < spacesCount; i++) sp[i] *= pathLength;
    float segments[10];
    float curveLength = 0;
    for (int i = 0, o = 0, curve = 0, segment = 0; i < spacesCount; i++, o += 3) {
        float space = sp[i];
        position += space;
        float p = position;
        if (closed) { p = std::fmod(p, pathLength); if (p < 0) p += pathLength; curve = 0; }
        else if (p < 0) { addBefore(p, world, out + o); continue; }
        else if (p > pathLength) { addAfter(p - pathLength, world + verticesLength - 4, out + o); continue; }
        for (;; curve++) {
            float length = curvesTmp[curve];
            if (p > length) continue;
            if (curve == 0) p /= length;
            else { float prev = curvesTmp[curve - 1]; p = (p - prev) / (length - prev); }
            break;
        }
        if (curve != prevCurve) {
            prevCurve = curve;
            int ii = curve * 6;
            x1 = world[ii]; y1 = world[ii + 1]; cx1 = world[ii + 2]; cy1 = world[ii + 3];
            cx2 = world[ii + 4]; cy2 = world[ii + 5]; x2 = world[ii + 6]; y2 = world[ii + 7];
            tmpx = (x1 - cx1 * 2 + cx2) * 0.03f; tmpy = (y1 - cy1 * 2 + cy2) * 0.03f;
            dddfx = ((cx1 - cx2) * 3 - x1 + x2) * 0.006f; dddfy = ((cy1 - cy2) * 3 - y1 + y2) * 0.006f;
            ddfx = tmpx * 2 + dddfx; ddfy = tmpy * 2 + dddfy;
            dfx = (cx1 - x1) * 0.3f + tmpx + dddfx * 0.16666667f; dfy = (cy1 - y1) * 0.3f + tmpy + dddfy * 0.16666667f;
            curveLength = std::sqrt(dfx * dfx + dfy * dfy);
            segments[0] = curveLength;
            for (ii = 1; ii < 8; ii++) {
                dfx += ddfx; dfy += ddfy; ddfx += dddfx; ddfy += dddfy;
                curveLength += std::sqrt(dfx * dfx + dfy * dfy);
                segments[ii] = curveLength;
            }
            dfx += ddfx; dfy += ddfy;
            curveLength += std::sqrt(dfx * dfx + dfy * dfy);
            segments[8] = curveLength;
            dfx += ddfx + dddfx; dfy += ddfy + dddfy;
            curveLength += std::sqrt(dfx * dfx + dfy * dfy);
            segments[9] = curveLength;
            segment = 0;
        }
        p *= curveLength;
        for (;; segment++) {
            float length = segments[segment];
            if (p > length) continue;
            if (segment == 0) p /= length;
            else { float prev = segments[segment - 1]; p = segment + (p - prev) / (length - prev); }
            break;
        }
        addCurve(p * 0.1f, x1, y1, cx1, cy1, cx2, cy2, x2, y2, out + o, tangents || (i > 0 && space == 0));
    }
    return out;
}

void Skeleton::path(int k) {
    const PathData& dt = data.paths[k]; const Pc& m = pcs[k];
    const Attachment* att = slots[dt.target].attachment;
    if (!att || att->type != AttachmentType::Path) return;
    float rotateMix = m.rotateMix, translateMix = m.translateMix;
    bool translate = translateMix > 0, rotate = rotateMix > 0;
    if (!translate && !rotate) return;
    bool lengthSpacing = dt.spacingMode == SpacingMode::Length;
    bool tangents = dt.rotateMode == RotateMode::Tangent, scale = dt.rotateMode == RotateMode::ChainScale;
    int boneCount = (int)dt.bones.size(), spacesCount = tangents ? boneCount : boneCount + 1;
    spaces.assign(spacesCount, 0.0f);
    float spacing = m.spacing;
    if (scale || lengthSpacing) {
        if (scale) lengthsTmp.assign(boneCount, 0.0f);
        for (int i = 0, n = spacesCount - 1; i < n;) {
            const Bone& bone = bones[dt.bones[i]];
            float length = data.bones[dt.bones[i]].length, x = length * bone.a, y = length * bone.c;
            length = std::sqrt(x * x + y * y);
            if (scale) lengthsTmp[i] = length;
            spaces[++i] = lengthSpacing ? std::fmax(0.0f, length + spacing) : spacing;
        }
    } else {
        for (int i = 1; i < spacesCount; i++) spaces[i] = spacing;
    }
    const float* positionsP = pathPositions(dt.target, *att, spacesCount, tangents, dt.positionMode == PositionMode::Percent,
                                            dt.spacingMode == SpacingMode::Percent, m.position);
    float boneX = positionsP[0], boneY = positionsP[1], offsetRotation = dt.offsetRotation;
    bool tip = dt.rotateMode == RotateMode::Chain && offsetRotation == 0;
    for (int i = 0, p = 3; i < boneCount; i++, p += 3) {
        Bone& bone = bones[dt.bones[i]];
        bone.worldX += (boneX - bone.worldX) * translateMix;
        bone.worldY += (boneY - bone.worldY) * translateMix;
        float x = positionsP[p], y = positionsP[p + 1], dx = x - boneX, dy = y - boneY;
        if (scale) {
            float length = lengthsTmp[i];
            if (length != 0) {
                float s = (std::sqrt(dx * dx + dy * dy) / length - 1) * rotateMix + 1;
                bone.a *= s; bone.c *= s;
            }
        }
        boneX = x; boneY = y;
        if (rotate) {
            float a = bone.a, b = bone.b, c = bone.c, d = bone.d, r, cs, sn;
            if (tangents) r = positionsP[p - 1];
            else if (spaces[i + 1] == 0) r = positionsP[p + 2];
            else r = atan2(dy, dx);
            r -= atan2(c, a) - offsetRotation * degRad;
            if (tip) {
                cs = cos(r); sn = sin(r);
                float length = data.bones[dt.bones[i]].length;
                boneX += (length * (cs * a - sn * c) - dx) * rotateMix;
                boneY += (length * (sn * a + cs * c) - dy) * rotateMix;
            }
            if (r > PI) r -= PI2; else if (r < -PI) r += PI2;
            r *= rotateMix;
            cs = cos(r); sn = sin(r);
            bone.a = cs * a - sn * c; bone.b = cs * b - sn * d; bone.c = sn * a + cs * c; bone.d = sn * b + cs * d;
        }
    }
}

void Skeleton::updateWorldTransform() {
    for (auto& [kind, k] : cache) {
        switch (kind) {
        case Up::Bone: { Bone& b = bones[k]; boneUpdate(k, b.x, b.y, b.rotation, b.scaleX, b.scaleY, b.shearX, b.shearY); break; }
        case Up::Ik: {
            const IkData& c = data.iks[k]; const Bone& tg = bones[c.target];
            if (c.bones.size() == 1) ik1(c.bones[0], tg.worldX, tg.worldY, iks[k].mix);
            else ik2(c.bones[0], c.bones[1], tg.worldX, tg.worldY, iks[k].bend, iks[k].mix);
            break;
        }
        case Up::Transform: transform(k); break;
        case Up::Path: path(k); break;
        }
    }
}

void Skeleton::pose(const Animation* anim, float t) {
    setupPose();
    if (anim) {
        if (anim->duration > 0) { t = std::fmod(t, anim->duration); if (t < 0) t += anim->duration; }
        apply(*anim, t, 1, true);
    }
    finish();
}

void Skeleton::finish() {
    updateWorldTransform();
    items.clear(); world.clear();
    for (int si : drawOrder) {
        const Slot& sl = slots[si];
        const Attachment* a = sl.attachment;
        if (!a || (a->type != AttachmentType::Region && a->type != AttachmentType::Mesh)) continue;
        DrawItem it;
        it.attachment = a; it.slot = si; it.page = a->page; it.blend = data.slots[si].blend;
        it.color = {sl.color.r * a->color.r, sl.color.g * a->color.g, sl.color.b * a->color.b, sl.color.a * a->color.a};
        it.firstVertex = (int)world.size() / 2;
        if (a->type == AttachmentType::Region) {
            const Bone& bn = bones[data.slots[si].bone];
            for (int i = 0; i < 8; i += 2) {
                float ox = a->offset[i], oy = a->offset[i + 1];
                world.push_back(ox * bn.a + oy * bn.b + bn.worldX);
                world.push_back(ox * bn.c + oy * bn.d + bn.worldY);
            }
            it.vertexCount = 4;
        } else {
            size_t base = world.size();
            world.resize(base + a->worldVerticesLength);
            computeWorldVertices(si, *a, 0, a->worldVerticesLength, world.data() + base);
            it.vertexCount = a->worldVerticesLength / 2;
        }
        items.push_back(it);
    }
    float x0 = 3.4e38f, y0 = 3.4e38f, x1 = -3.4e38f, y1 = -3.4e38f;
    for (size_t i = 0; i + 1 < world.size(); i += 2) {
        const float x = world[i], y = world[i + 1];
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    box[0] = x0; box[1] = y0; box[2] = x1; box[3] = y1;
}

} // namespace spine
