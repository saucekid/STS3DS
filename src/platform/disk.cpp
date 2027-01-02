#include "platform/disk.h"
#include <3ds.h>
#include <sys/stat.h>
#include <algorithm>
#include <cstdio>
#include <list>

namespace disk {
namespace {
struct Job { enum Kind { Write, Append, Remove } kind; std::string path, data; };
std::list<Job> g_jobs;                   // the front one is the thread's while `g_busy`
LightLock g_lock; LightEvent g_go, g_done;
Thread g_th = nullptr; bool g_init = false, g_run = false, g_busy = false;

bool slurp(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "rb"); if (!f) return false;
    std::fseek(f, 0, SEEK_END); const long n = std::ftell(f); std::rewind(f);
    bool ok = n >= 0 && n < (8 << 20);
    if (ok) { out.resize((size_t)n); ok = !n || std::fread(&out[0], 1, (size_t)n, f) == (size_t)n; }
    std::fclose(f);
    return ok;
}
bool put(const std::string& path, const std::string& data, const char* mode) {
    FILE* f = std::fopen(path.c_str(), mode); if (!f) return false;
    std::setvbuf(f, nullptr, _IONBF, 0);                  // in one piece, not 1 KB at a time
    const bool ok = data.empty() || std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return std::fclose(f) == 0 && ok;
}
bool there(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }
void run(const Job& j) {
    static bool made = false; if (!made) { made = true; mkdir("sdmc:/3ds", 0777); mkdir("sdmc:/3ds/sts3ds", 0777); }
    const std::string tmp = j.path + ".tmp", bak = j.path + ".bak";
    if (j.kind == Job::Append) { put(j.path, j.data, "ab"); return; }
    if (j.kind == Job::Remove) { for (const std::string* p : {&tmp, &bak, &j.path}) std::remove(p->c_str()); return; }
    if (!there(j.path) && there(bak)) std::rename(tmp.c_str(), j.path.c_str());   // cut off between the two renames below: the new copy is whole, so it takes its place before another is begun
    if (!put(tmp, j.data, "wb")) { std::remove(tmp.c_str()); return; }   // a full card: the old file stays
    std::remove(bak.c_str()); std::rename(j.path.c_str(), bak.c_str());
    std::rename(tmp.c_str(), j.path.c_str());
}
void main(void*) {
    while (true) {
        LightEvent_Wait(&g_go);
        while (true) {
            LightLock_Lock(&g_lock);
            const bool any = !g_jobs.empty(); g_busy = any;
            const Job* j = any ? &g_jobs.front() : nullptr;   // stays put while others come and go behind it
            LightLock_Unlock(&g_lock);
            if (!j) break;
            run(*j);
            LightLock_Lock(&g_lock); g_jobs.pop_front(); g_busy = false; LightLock_Unlock(&g_lock);
        }
        LightEvent_Signal(&g_done);
        if (!g_run) return;
    }
}
void start() {
    if (g_init) return;
    g_init = true; LightLock_Init(&g_lock); LightEvent_Init(&g_go, RESET_ONESHOT); LightEvent_Init(&g_done, RESET_ONESHOT);
    g_run = true;
    s32 prio = 0x30; svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    g_th = threadCreate(main, nullptr, 32 * 1024, std::min<s32>(prio + 1, 0x3F), -2, false);   // waiting for the card, it uses no processor time
    if (!g_th) g_run = false;                             // no thread: written on the spot
}
void add(Job j) {
    start();
    if (!g_th) { run(j); return; }
    LightLock_Lock(&g_lock);
    if (j.kind == Job::Write)                             // one not begun yet is out of date
        for (auto it = g_jobs.end(); it != g_jobs.begin();) {
            --it;
            if (it->path != j.path) continue;
            if (it->kind == Job::Write && !(g_busy && it == g_jobs.begin())) g_jobs.erase(it);
            break;
        }
    g_jobs.push_back(std::move(j));
    LightLock_Unlock(&g_lock);
    LightEvent_Signal(&g_go);
}
bool pending(const std::string& path, Job& out) {        // the last thing asked of it
    bool got = false;
    LightLock_Lock(&g_lock);
    for (auto& j : g_jobs) if (j.path == path) { out = j; got = true; }
    LightLock_Unlock(&g_lock);
    return got;
}
} // namespace

void write(const std::string& path, std::string data) { add({Job::Write, path, std::move(data)}); }
void append(const std::string& path, std::string data) { add({Job::Append, path, std::move(data)}); }
void remove(const std::string& path) { add({Job::Remove, path, {}}); }

bool read(const std::string& path, std::string& out, bool text) {
    start();
    Job j;
    if (pending(path, j)) {
        if (j.kind == Job::Write) { out = std::move(j.data); return true; }
        if (j.kind == Job::Remove) return false;
        flush();
    }
    // the file; gone between its two renames, the new copy; damaged (a crash leaves it empty, or zeros in it), the one before.
    // A new copy beside the file, or with none before it, may be half written: not used
    const bool cut = !there(path) && there(path + ".bak");
    for (const char* end : {"", cut ? ".tmp" : ".bak", ".bak"}) {
        if (slurp(path + end, out) && !out.empty() && (!text || out.find('\0') == std::string::npos)) return true;
    }
    out.clear();
    return false;
}
bool exists(const std::string& path) { std::string s; return read(path, s); }

void flush() {
    if (!g_th) return;
    while (true) {
        LightLock_Lock(&g_lock); const bool idle = g_jobs.empty(); LightLock_Unlock(&g_lock);
        if (idle) return;
        LightEvent_Signal(&g_go); LightEvent_WaitTimeout(&g_done, 20000000);
    }
}
void stop() {
    if (!g_th) return;
    flush(); g_run = false; LightEvent_Signal(&g_go);
    threadJoin(g_th, U64_MAX); threadFree(g_th); g_th = nullptr;
}
}
