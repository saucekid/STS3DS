#include "gfx/spine_render.h"
#include "gfx/pace.h"
#include <citro2d.h>
#include <tex3ds.h>
#include <malloc.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#include "spine_shbin.h"

namespace gfx {
namespace {

struct Vertex { float x, y, z, u, v; u32 color; };
constexpr int kMaxVerts = 12000, kMaxIndices = 24000;

DVLB_s* g_dvlb = nullptr;
shaderProgram_s g_prog;
int g_uProj = -1;
C3D_AttrInfo g_attr;
Vertex* g_verts[2] = {};
u16* g_idx[2] = {};
int g_buf = 0, g_vUsed = 0, g_iUsed = 0;
C3D_Mtx g_proj;
float g_depth = 0.5f;   // spineDepth
std::vector<std::unique_ptr<SpineAsset>> g_assets;

bool readFile(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END); long n = std::ftell(f); std::fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? (size_t)n : 0);
    bool ok = n <= 0 || std::fread(&out[0], 1, (size_t)n, f) == (size_t)n;
    std::fclose(f);
    return ok;
}

u32 rgba8(float r, float g, float b, float a) {
    auto c = [](float v) { int i = (int)(v * 255.0f + 0.5f); return (u32)(i < 0 ? 0 : i > 255 ? 255 : i); };
    return c(r) | (c(g) << 8) | (c(b) << 16) | (c(a) << 24);
}

} // namespace

bool spineInit() {
    g_dvlb = DVLB_ParseFile((u32*)spine_shbin, spine_shbin_size);
    if (!g_dvlb) return false;
    shaderProgramInit(&g_prog);
    shaderProgramSetVsh(&g_prog, &g_dvlb->DVLE[0]);
    g_uProj = shaderInstanceGetUniformLocation(g_prog.vertexShader, "projection");
    AttrInfo_Init(&g_attr);
    AttrInfo_AddLoader(&g_attr, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(&g_attr, 1, GPU_FLOAT, 2);
    AttrInfo_AddLoader(&g_attr, 2, GPU_UNSIGNED_BYTE, 4);
    for (int i = 0; i < 2; i++) {
        g_verts[i] = (Vertex*)linearAlloc(sizeof(Vertex) * kMaxVerts);
        g_idx[i] = (u16*)linearAlloc(sizeof(u16) * kMaxIndices);
        if (!g_verts[i] || !g_idx[i]) return false;
    }
    Mtx_OrthoTilt(&g_proj, 0.0f, 400.0f, 240.0f, 0.0f, 1.0f, -1.0f, true);
    return true;
}

void spineDepth(float z) { g_depth = z; }
void spineTarget(int width) { Mtx_OrthoTilt(&g_proj, 0.0f, (float)width, 240.0f, 0.0f, 1.0f, -1.0f, true); }

static Thread g_worker = nullptr; static LightEvent g_work; static std::atomic<bool> g_workRun{false};
static LightLock g_queueLock; static std::vector<SpineAsset*> g_queue;
void spineFini() {
    if (g_worker) { g_workRun = false; LightEvent_Signal(&g_work); threadJoin(g_worker, U64_MAX); threadFree(g_worker); g_worker = nullptr; g_queue.clear(); }
    for (auto& a : g_assets) if (a->ok && !a->out) C3D_TexDelete(&a->tex);
    g_assets.clear();
    for (int i = 0; i < 2; i++) { if (g_verts[i]) linearFree(g_verts[i]); if (g_idx[i]) linearFree(g_idx[i]); g_verts[i] = nullptr; g_idx[i] = nullptr; }
    if (g_dvlb) { shaderProgramFree(&g_prog); DVLB_Free(g_dvlb); g_dvlb = nullptr; }
}

static u32 g_frame = 0;
static bool readTex(const std::string& name, std::string& out) {   // small memory: its copy in romfs/low
    const std::string p = "romfs:/spine/" + name + ".t3x", low = pace::lowPath(p.c_str());
    return readFile(low.empty() ? p : low, out);
}
static bool upload(const SpineAsset& a, const std::string& t3x) {
    Tex3DS_Texture t = Tex3DS_TextureImport(t3x.data(), t3x.size(), &a.tex, nullptr, false);
    if (!t) return false;
    Tex3DS_TextureFree(t);
    pace::shrink(&a.tex);
    C3D_TexSetFilter(&a.tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&a.tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    a.out = false; a.drawn = g_frame;
    return true;
}
void spinePurge() { for (auto& a : g_assets) if (a->state == 3 && a->ok && !a->out) { C3D_TexDelete(&a->tex); a->out = true; } }
void spineForget(const std::function<bool(const std::string&)>& keep) {
    constexpr size_t kHeap = 4 * 1024 * 1024;            // of 12 MB: reading a big one takes some four more for a moment
    bool synced = false;
    while ((size_t)mallinfo().uordblks > kHeap) {
        size_t o = g_assets.size();
        for (size_t i = 0; i < g_assets.size(); i++)
            if (g_assets[i]->state == 3 && (o == g_assets.size() || g_assets[i]->drawn < g_assets[o]->drawn) && !keep(g_assets[i]->name)) o = i;
        if (o == g_assets.size()) return;
        if (!synced) { synced = true; C3D_FrameSync(); }   // the last frame may still be drawing one
        if (g_assets[o]->ok && !g_assets[o]->out) C3D_TexDelete(&g_assets[o]->tex);
        g_assets.erase(g_assets.begin() + o);
    }
}
void spineBeginFrame() {
    if (pace::dry) return;
    g_buf ^= 1; g_vUsed = g_iUsed = 0; g_frame++;
    // Past 3 MB of textures (a New 3DS: 20 MB, or the memory running low), the one drawn longest ago goes (not within two seconds: the GPU is done with it)
    size_t sum = 0; const SpineAsset* old = nullptr;
    for (auto& a : g_assets) if (a->state == 3 && a->ok && !a->out) {
        sum += a->tex.size;
        if (g_frame - a->drawn > 120 && (!old || a->drawn < old->drawn)) old = a.get();
    }
    if (old && (sum > (pace::small ? 3u : 20u) * 1024 * 1024 || pace::tight() || pace::low())) { C3D_TexDelete(&old->tex); old->out = true; }
}

const char* g_lastFail = nullptr;
const char* spineLastFail() { return g_lastFail; }
// The files and their parsing: no GPU, so any thread
static void readAsset(SpineAsset& a) {
    const std::string base = "romfs:/spine/" + a.name; std::string js, at;
    a.fail = !readFile(base + ".json", js) ? "json read" : !readFile(base + ".atlas", at) ? "atlas read" : !a.atlas.parse(at.data(), at.size()) ? "atlas parse"
           : !a.data.load(js.data(), js.size(), a.atlas) ? "json load" : !readTex(a.name, a.t3x) ? "tex" : nullptr;
    a.parsed = !a.fail;
}
// The texture (linear memory and the GPU's formats: the main thread's)
static void finishAsset(SpineAsset& a) {
    if (a.parsed) {
        a.fail = "tex";
        if (upload(a, a.t3x)) { a.ok = true; a.fail = nullptr; }
    }
    std::string().swap(a.t3x);
    a.state = 3; g_lastFail = a.fail;
}
// The worker: on the New 3DS's spare core under the music's decoder, else on the game's own in the time it leaves over
static bool claim(SpineAsset& a) { int waiting = 0; return a.state.compare_exchange_strong(waiting, 1); }
static void workerMain(void*) {
    while (g_workRun) {
        LightEvent_Wait(&g_work);
        while (g_workRun) {
            LightLock_Lock(&g_queueLock);
            SpineAsset* a = g_queue.empty() ? nullptr : g_queue.front(); if (a) g_queue.erase(g_queue.begin());
            LightLock_Unlock(&g_queueLock);
            if (!a) break;
            if (claim(*a)) { readAsset(*a); a->state = 2; }
        }
    }
}
static SpineAsset* findAsset(const char* name) { for (auto& a : g_assets) if (a->name == name) return a.get(); return nullptr; }
void spinePrefetch(const char* name) {
    if (findAsset(name)) return;
    if (!g_worker) {
        LightEvent_Init(&g_work, RESET_ONESHOT); LightLock_Init(&g_queueLock); g_workRun = true;
        s32 prio = 0x30; svcGetThreadPriority(&prio, CUR_THREAD_HANDLE); prio = std::min<s32>(prio + 1, 0x3F);
        bool isNew = false; APT_CheckNew3DS(&isNew);
        if (isNew) g_worker = threadCreate(workerMain, nullptr, 64 * 1024, prio, 2, false);
        if (!g_worker) g_worker = threadCreate(workerMain, nullptr, 64 * 1024, prio, -2, false);
        if (!g_worker) { g_workRun = false; return; }        // read at its use, as before
    }
    auto a = std::make_unique<SpineAsset>(); a->name = name;
    LightLock_Lock(&g_queueLock); g_queue.push_back(a.get()); LightLock_Unlock(&g_queueLock);
    g_assets.push_back(std::move(a));
    LightEvent_Signal(&g_work);
}
void spinePump() { for (auto& a : g_assets) if (a->state == 2) { finishAsset(*a); return; } }
bool spineReading() { for (auto& a : g_assets) if (a->state < 2) return true; return false; }
const SpineAsset* spineAsset(const char* name) {
    SpineAsset* a = findAsset(name);
    if (!a) { auto n = std::make_unique<SpineAsset>(); n->name = name; a = n.get(); g_assets.push_back(std::move(n)); }
    if (a->state != 3) {
        if (claim(*a)) readAsset(*a);
        else while (a->state == 1) svcSleepThread(500000);      // the worker is in it
        finishAsset(*a);
    }
    return a->ok ? a : nullptr;
}

static int g_epoch = 0;
int spineEpoch() { return g_epoch; }
void spineDraw(const spine::Skeleton& sk, const SpineAsset& asset, float x, float y, float scale, const SpineTint& tint) {
    if (!g_dvlb || pace::dry) return;
    asset.drawn = g_frame;
    if (asset.out) { std::string t; if (!readTex(asset.name, t) || !upload(asset, t)) return; }
    const auto& items = sk.drawList();
    Vertex* vb = g_verts[g_buf]; u16* ib = g_idx[g_buf];
    // Texture v: tex3ds puts the image's top row at v = 1 (and pads the page to a power of two: none, it is one).
    struct Run { int first, count; spine::Blend blend; };
    Run runs[64]; int nRuns = 0;
    int v0 = g_vUsed, i0 = g_iUsed;
    C3D_Mtx view; C2D_ViewSave(&view);                     // citro2d's view (the screen shake, a scrolled panel) moves these too
    const C3D_FVec vx = view.r[0], vy = view.r[1];
    for (const spine::DrawItem& it : items) {
        const spine::Attachment& a = *it.attachment;
        int nIdx = a.type == spine::AttachmentType::Region ? 6 : (int)a.triangles.size();
        if (g_vUsed + it.vertexCount > kMaxVerts || g_iUsed + nIdx > kMaxIndices) break;
        float al = it.color.a * tint.a;
        float r = it.color.r * tint.r, g = it.color.g * tint.g, b = it.color.b * tint.b;
        if (tint.flash > 0) { r += (tint.fr - r) * tint.flash; g += (tint.fg - g) * tint.flash; b += (tint.fb - b) * tint.flash; }
        u32 col = rgba8(r * al, g * al, b * al, al);           // premultiplied
        int base = g_vUsed - v0;
        for (int k = 0; k < it.vertexCount; k++) {
            Vertex& v = vb[g_vUsed++];
            const float px = x + sk.world[(it.firstVertex + k) * 2] * scale * tint.flipX, py = y - sk.world[(it.firstVertex + k) * 2 + 1] * scale;
            v.x = vx.x * px + vx.y * py + vx.w; v.y = vy.x * px + vy.y * py + vy.w;
            v.z = g_depth;
            v.u = a.uvs[k * 2]; v.v = 1.0f - a.uvs[k * 2 + 1];
            v.color = col;
        }
        int start = g_iUsed;
        if (a.type == spine::AttachmentType::Region) {
            static const u16 q[6] = {0, 1, 2, 0, 2, 3};
            for (int k = 0; k < 6; k++) ib[g_iUsed++] = (u16)(base + q[k]);
        } else for (u16 t : a.triangles) ib[g_iUsed++] = (u16)(base + t);
        if (nRuns && runs[nRuns - 1].blend == it.blend) runs[nRuns - 1].count += g_iUsed - start;
        else if (nRuns < 64) runs[nRuns++] = {start, g_iUsed - start, it.blend};
        else runs[nRuns - 1].count += g_iUsed - start;
    }
    if (g_iUsed == i0) return;
    // no cache flush here: C3D_FrameEnd writes the whole linear heap out before the GPU starts, as citro2d's vertices need

    g_epoch++;
    C2D_Flush();
    C3D_BindProgram(&g_prog);
    C3D_SetAttrInfo(&g_attr);
    static C3D_BufInfo bi;
    BufInfo_Init(&bi);
    BufInfo_Add(&bi, vb + v0, sizeof(Vertex), 3, 0x210);
    C3D_SetBufInfo(&bi);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, g_uProj, &g_proj);
    C3D_TexBind(1, const_cast<C3D_Tex*>(&asset.tex));     // unit 1: citro2d caches what it bound on unit 0
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE1, GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
    for (int k = 1; k < 6; k++) C3D_TexEnvInit(C3D_GetTexEnv(k));
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_CullFace(GPU_CULL_NONE);
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    for (int k = 0; k < nRuns; k++) {
        if (runs[k].blend == spine::Blend::Additive)
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE, GPU_ONE, GPU_ONE);
        else
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
        C3D_DrawElements(GPU_TRIANGLES, runs[k].count, C3D_UNSIGNED_SHORT, ib + runs[k].first);
    }
    C2D_Prepare();
    // C2D_Prepare does not reset blending: put back citro2d's straight-alpha blend (with ours left on, text, which is
    // vertex colour with the glyph's alpha, fills its whole quads).
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
    C3D_AlphaTest(true, GPU_GREATER, 1);   // as the UI keeps it: clear pixels write no depth (see proto.cpp, cutClear)
    C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);   // and equal depth paints in draw order
}

} // namespace gfx
