#pragma once
#include <string>

// gfx.threads(on) / gfx3d.threads(on): the CPU's other cores share the big
// pixel loops. One pool behind both modules -- either call turns it on for
// the program -- of a worker per core besides the program's own thread,
// started the first time it is turned on and asleep whenever it is off.
//
// What it shares out is rows: a loop over rows y = a .. b-1 that writes only
// its own rows hands __nexa_par_rows(a, b, work, body) the loop's body, and
// the rows are cut into eight chunks per thread that the workers and the
// caller claim between them until none are left. The caller returns once
// every chunk is done, so to the program a draw is still one call that has
// finished when it returns. `work` is about how many pixels the loop writes:
// below ~32K handing it out costs more than it saves, and it runs where it
// stands, as do all of them while the pool is off.
//
// Threads are the OS's own calls (CreateThread, pthread_create) and the
// sleeping is an SRW lock and condition variable / pthread mutex and condition,
// as std/thread does it, so nothing of std::thread's exception runtime comes
// in. A worker that has just finished spins a little before it sleeps, since
// a frame's draws come one after another and waking a sleeper costs more
// than the smaller of them. The browser has one thread: there it is off.
//
// A program that never calls either carries none of it: the pool is emitted
// and the loops patched (gfxApplyThreads, gfx3dApplyThreads) only for one
// that does.
inline std::string parRowsCpp() {
    return R"NEXA_PAR(
#include <atomic>
#include <cstring>
// One pixel's four bytes in the framebuffer's order, as one word, and a run
// of n of them from p: written through a pointer of the run's own, so the
// compiler stores whole words at a time instead of reloading the framebuffer
// pointer after every byte.
static inline unsigned __nexa_par_px(unsigned char R, unsigned char G, unsigned char B, unsigned char A) {
#if defined(_WIN32)
    const unsigned char b[4] = {B, G, R, A};
#else
    const unsigned char b[4] = {R, G, B, A};
#endif
    unsigned v;
    std::memcpy(&v, b, 4);
    return v;
}
static inline void __nexa_par_run_px(unsigned char* p, size_t n, unsigned px) {
    for (size_t i = 0; i < n; i++) std::memcpy(p + i * 4, &px, 4);
}
#if defined(__EMSCRIPTEN__)
static int __nexa_par_threads(int on) { (void)on; return 1; }
template <class F>
static void __nexa_par_rows(long long a, long long b, long long work, const F& f) {
    (void)work;
    if (a < b) f(a, b);
}
#else
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <pthread.h>
#include <unistd.h>
#include <cstdio>
#endif

static int __nexa_par_n = 1;     // threads at work on a job, the caller's included
static int __nexa_par_live = 0;  // workers started
static void (*__nexa_par_fn)(const void*, long long, long long) = nullptr;
static const void* __nexa_par_ctx = nullptr;
static long long __nexa_par_a = 0, __nexa_par_b = 0;
// The job's ticket: its number (12 bits), how many chunks it is cut into
// (10) and the next chunk to claim (10), in one word, so a worker that reads
// it knows in one load whether the job is still the one it woke for and has
// work left; claiming a chunk is moving the word on by one. 32 bits, so every
// target has it lock-free.
static std::atomic<unsigned> __nexa_par_tk(0u);
static std::atomic<int> __nexa_par_left(0);
#if defined(_WIN32)
static SRWLOCK __nexa_par_mu = SRWLOCK_INIT;
static CONDITION_VARIABLE __nexa_par_cv = CONDITION_VARIABLE_INIT;
#else
static pthread_mutex_t __nexa_par_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t __nexa_par_cv = PTHREAD_COND_INITIALIZER;
#endif

static inline void __nexa_par_pause() {
#if defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    __asm__ __volatile__("yield");
#endif
}

// Claims and runs chunks of job `gen` until it has none left to claim.
static void __nexa_par_work(unsigned gen) {
    for (;;) {
        unsigned t = __nexa_par_tk.load(std::memory_order_acquire);
        if ((t >> 20) != gen) return;
        const unsigned chunks = (t >> 10) & 1023u, i = t & 1023u;
        if (i >= chunks) return;
        if (!__nexa_par_tk.compare_exchange_weak(t, t + 1u, std::memory_order_acq_rel)) continue;
        // The job cannot change under a claimed chunk: its caller is waiting
        // for this one to finish.
        const long long a = __nexa_par_a, span = __nexa_par_b - __nexa_par_a;
        __nexa_par_fn(__nexa_par_ctx, a + span * i / chunks, a + span * (i + 1) / chunks);
        __nexa_par_left.fetch_sub(1, std::memory_order_release);
    }
}

#if defined(_WIN32)
static DWORD WINAPI __nexa_par_main(LPVOID) {
#else
static void* __nexa_par_main(void*) {
#endif
    unsigned seen = __nexa_par_tk.load(std::memory_order_acquire) >> 20;
    for (;;) {
        unsigned gen;
        int spins = 0;
        while ((gen = __nexa_par_tk.load(std::memory_order_acquire) >> 20) == seen) {
            if (++spins < 16384) { __nexa_par_pause(); continue; }
#if defined(_WIN32)
            AcquireSRWLockExclusive(&__nexa_par_mu);
            while ((__nexa_par_tk.load(std::memory_order_acquire) >> 20) == seen)
                SleepConditionVariableSRW(&__nexa_par_cv, &__nexa_par_mu, INFINITE, 0);
            ReleaseSRWLockExclusive(&__nexa_par_mu);
#else
            pthread_mutex_lock(&__nexa_par_mu);
            while ((__nexa_par_tk.load(std::memory_order_acquire) >> 20) == seen)
                pthread_cond_wait(&__nexa_par_cv, &__nexa_par_mu);
            pthread_mutex_unlock(&__nexa_par_mu);
#endif
            spins = 0;
        }
        seen = gen;
        __nexa_par_work(gen);
    }
#if !defined(_WIN32)
    return nullptr;
#endif
}

// The machine's cores: physical ones, where the OS says, else its logical
// processors. A core's second hyperthread adds little to these loops (they
// wait on memory, not arithmetic) and is the first thing any other program
// running takes, and a worker the OS takes off its core in the middle of a
// chunk holds the whole draw until it comes back.
static int __nexa_par_cores(int* logical) {
    int lg = 1, phys = 0;
#if defined(_WIN32)
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    lg = (int)si.dwNumberOfProcessors;
    DWORD len = 0;
    GetLogicalProcessorInformation(nullptr, &len);
    SYSTEM_LOGICAL_PROCESSOR_INFORMATION* info = len ? (SYSTEM_LOGICAL_PROCESSOR_INFORMATION*)HeapAlloc(GetProcessHeap(), 0, len) : nullptr;
    if (info && GetLogicalProcessorInformation(info, &len)) {
        for (DWORD i = 0; i < len / sizeof(*info); i++)
            if (info[i].Relationship == RelationProcessorCore) phys++;
    }
    if (info) HeapFree(GetProcessHeap(), 0, info);
#else
    const long c = sysconf(_SC_NPROCESSORS_ONLN);
    if (c > 0) lg = (int)c;
#if defined(__linux__)
    // A core is counted at its first logical processor: the one that heads
    // its own list of siblings.
    for (int i = 0; i < lg && i < 1024; i++) {
        char path[80] = "/sys/devices/system/cpu/cpu";
        char num[8];
        int k = 0, v = i;
        do { num[k++] = (char)('0' + v % 10); v /= 10; } while (v);
        size_t at = std::strlen(path);
        while (k) path[at++] = num[--k];
        std::memcpy(path + at, "/topology/thread_siblings_list", 31);
        FILE* f = std::fopen(path, "r");
        if (!f) { phys = 0; break; }
        int first = -1;
        if (std::fscanf(f, "%d", &first) != 1) first = -1;
        std::fclose(f);
        if (first == i) phys++;
    }
#endif
#endif
    *logical = lg;
    return phys > 0 && phys <= lg ? phys : lg;
}

// gfx.threads / gfx3d.threads: on (anything but 0) starts a worker for every
// core, the first time -- the program's own thread makes one more, where the
// cores have a second hyperthread to give it -- and 0 stops handing work to
// them. Answers how many threads draw now, 1 when it is off; -1 only asks.
static int __nexa_par_threads(int on) {
    if (on < 0) return __nexa_par_n;
    if (on == 0) { __nexa_par_n = 1; return 1; }
    int logical = 1;
    int want = __nexa_par_cores(&logical) + 1;
    if (want > logical) want = logical;
    if (want > 64) want = 64;
    while (__nexa_par_live < want - 1) {
#if defined(_WIN32)
        HANDLE h = CreateThread(nullptr, 0, __nexa_par_main, nullptr, 0, nullptr);
        if (!h) break;
        CloseHandle(h);
#else
        pthread_t t;
        if (pthread_create(&t, nullptr, __nexa_par_main, nullptr) != 0) break;
        pthread_detach(t);
#endif
        __nexa_par_live++;
    }
    __nexa_par_n = __nexa_par_live + 1;
    return __nexa_par_n;
}

template <class F>
static void __nexa_par_call(const void* f, long long a, long long b) { (*(const F*)f)(a, b); }

template <class F>
static void __nexa_par_rows(long long a, long long b, long long work, const F& f) {
    const long long rows = b - a;
    if (rows <= 0) return;
    if (__nexa_par_n < 2 || work < 32768 || rows < 2) { f(a, b); return; }
    long long chunks = (long long)__nexa_par_n * 8;
    if (chunks > rows) chunks = rows;
    if (chunks > 1023) chunks = 1023;
    __nexa_par_fn = __nexa_par_call<F>;
    __nexa_par_ctx = &f;
    __nexa_par_a = a;
    __nexa_par_b = b;
    __nexa_par_left.store((int)chunks, std::memory_order_relaxed);
    const unsigned gen = ((__nexa_par_tk.load(std::memory_order_relaxed) >> 20) + 1u) & 4095u;
#if defined(_WIN32)
    AcquireSRWLockExclusive(&__nexa_par_mu);
    __nexa_par_tk.store((gen << 20) | ((unsigned)chunks << 10), std::memory_order_release);
    ReleaseSRWLockExclusive(&__nexa_par_mu);
    WakeAllConditionVariable(&__nexa_par_cv);
#else
    pthread_mutex_lock(&__nexa_par_mu);
    __nexa_par_tk.store((gen << 20) | ((unsigned)chunks << 10), std::memory_order_release);
    pthread_mutex_unlock(&__nexa_par_mu);
    pthread_cond_broadcast(&__nexa_par_cv);
#endif
    __nexa_par_work(gen);
    while (__nexa_par_left.load(std::memory_order_acquire) > 0) __nexa_par_pause();
}
#endif
)NEXA_PAR";
}

// Replaces `from` with `to`, looking from the start of the function whose
// opening line is `fn`: the loops patched here have twins elsewhere in the
// runtime, and only the one in that function is meant. A missing anchor
// leaves the loop as it was (Tests/gfx_threads_cases.sh checks each landed).
inline void parPutIn(std::string& s, const std::string& fn, const std::string& from, const std::string& to) {
    const size_t f = s.find(fn);
    if (f == std::string::npos) return;
    const size_t at = s.find(from, f);
    if (at == std::string::npos) return;
    s.replace(at, from.size(), to);
}

// std/gfx's rasterizers: a clear, a filled rectangle, ellipse and polygon,
// and both blits, each a loop over rows that writes only its own rows.
inline void gfxApplyThreads(std::string& s) {
    parPutIn(s, "static void __nexa_gfx_clear(int r, int g, int b) {",
        "    int n = __nexa_g.w * __nexa_g.h;\n"
        "    for (int i = 0; i < n; i++) __nexa_gfx_put4(i * 4, R, G, B, A);\n",
        "    const int W = __nexa_g.w;\n"
        "    const unsigned px = __nexa_par_px(R, G, B, A);\n"
        "    unsigned char* const fb = __nexa_g.fb;\n"
        "    __nexa_par_rows(0, __nexa_g.h, (long long)W * __nexa_g.h, [fb, px, W](long long ya, long long yb) {\n"
        "        __nexa_par_run_px(fb + (size_t)ya * W * 4, (size_t)(yb - ya) * W, px);\n"
        "    });\n");

    parPutIn(s, "static void __nexa_gfx_fill(int x, int y, int w, int h, int r, int g, int b) {",
        "    for (int yy = y0; yy < y1; yy++) {\n"
        "        int row = yy * __nexa_g.w;\n"
        "        for (int xx = x0; xx < x1; xx++) {\n"
        "            __nexa_gfx_draw((row + xx) * 4, R, G, B);\n"
        "        }\n"
        "    }\n",
        "    const unsigned px = __nexa_par_px(R, G, B, 255);\n"
        "    const int solid = __nexa_gfx_alpha_v == 255;\n"
        "    __nexa_par_rows(y0, y1, (long long)(x1 - x0) * (y1 - y0), [&](long long ya, long long yb) {\n"
        "    for (int yy = (int)ya; yy < (int)yb; yy++) {\n"
        "        int row = yy * __nexa_g.w;\n"
        "        if (solid) { __nexa_par_run_px(__nexa_g.fb + ((size_t)row + x0) * 4, (size_t)(x1 - x0), px); continue; }\n"
        "        for (int xx = x0; xx < x1; xx++) {\n"
        "            __nexa_gfx_draw((row + xx) * 4, R, G, B);\n"
        "        }\n"
        "    }\n"
        "    });\n");

    parPutIn(s, "static void __nexa_gfx_fill_ellipse(int cx, int cy, int rx, int ry, int r, int g, int b) {",
        "    for (long long y = first; y <= last; y++) {\n"
        "        long long hw = __nexa_gfx_ellipse_halfwidth(y - (long long)cy, RX, RY);\n"
        "        if (hw < 0) continue;\n"
        "        __nexa_gfx_span(y, (long long)cx - hw, (long long)cx + hw, R, G, B);\n"
        "    }\n",
        "    const long long across = RX * 2 + 1 < (long long)__nexa_g.w ? RX * 2 + 1 : (long long)__nexa_g.w;\n"
        "    __nexa_par_rows(first, last + 1, (last - first + 1) * across, [&](long long ya, long long yb) {\n"
        "    for (long long y = ya; y < yb; y++) {\n"
        "        long long hw = __nexa_gfx_ellipse_halfwidth(y - (long long)cy, RX, RY);\n"
        "        if (hw < 0) continue;\n"
        "        __nexa_gfx_span(y, (long long)cx - hw, (long long)cx + hw, R, G, B);\n"
        "    }\n"
        "    });\n");

    const std::string poly = "static void __nexa_gfx_fill_poly_pts(const int* xs, const int* ys, int n,";
    parPutIn(s, poly,
        "    std::vector<double> hits;\n"
        "    for (long long y = first; y <= last; y++) {\n",
        "    long long xmin = xs[0], xmax = xs[0];\n"
        "    for (int i = 1; i < n; i++) {\n"
        "        if ((long long)xs[i] < xmin) xmin = xs[i];\n"
        "        if ((long long)xs[i] > xmax) xmax = xs[i];\n"
        "    }\n"
        "    const long long across = xmax - xmin + 1 < (long long)__nexa_g.w ? xmax - xmin + 1 : (long long)__nexa_g.w;\n"
        "    __nexa_par_rows(first, last + 1, (last - first + 1) * across, [&](long long ya, long long yb) {\n"
        "    std::vector<double> hits;\n"
        "    for (long long y = ya; y < yb; y++) {\n");
    parPutIn(s, poly,
        "            __nexa_gfx_span(y, xa, xb, R, G, B);\n"
        "        }\n"
        "    }\n"
        "}\n",
        "            __nexa_gfx_span(y, xa, xb, R, G, B);\n"
        "        }\n"
        "    }\n"
        "    });\n"
        "}\n");

    // A blit draws on every row of the box it walks, which is never empty,
    // so it answers 1 without the rows having to say so.
    const std::string blit = "static int __nexa_gfx_blit(int x, int y, int id, int dw, int dh, int sx, int sy, int sw, int sh) {";
    parPutIn(s, blit,
        "    int ga = __nexa_gfx_alpha_get();\n"
        "    int drew = 0;\n",
        "    int ga = __nexa_gfx_alpha_get();\n");
    parPutIn(s, blit,
        "        const int run = (int)(xx1 - xx0);\n"
        "        for (long long yy = yy0; yy < yy1; yy++) {\n",
        "        const int run = (int)(xx1 - xx0);\n"
        "        __nexa_par_rows(yy0, yy1, (yy1 - yy0) * run, [&](long long ya, long long yb) {\n"
        "        for (long long yy = ya; yy < yb; yy++) {\n");
    parPutIn(s, blit,
        "            drew = 1;\n"
        "        }\n"
        "        return drew;\n"
        "    }\n",
        "        }\n"
        "        });\n"
        "        return 1;\n"
        "    }\n");
    parPutIn(s, blit,
        "    for (long long yy = yy0; yy < yy1; yy++) {\n"
        "        int py = (int)(Y + yy);\n",
        "    __nexa_par_rows(yy0, yy1, (yy1 - yy0) * (xx1 - xx0), [&](long long ya, long long yb) {\n"
        "    for (long long yy = ya; yy < yb; yy++) {\n"
        "        int py = (int)(Y + yy);\n");
    parPutIn(s, blit,
        "            drew = 1;\n"
        "        }\n"
        "    }\n"
        "    return drew;\n"
        "}\n",
        "        }\n"
        "    }\n"
        "    });\n"
        "    return 1;\n"
        "}\n");

    // A turned blit may land nothing in the box it walks: each chunk says
    // whether it drew.
    const std::string rot = "static int __nexa_gfx_blit_rot(int x, int y, int id, double angle, int dw, int dh) {";
    parPutIn(s, rot,
        "    int drew = 0;\n"
        "    for (long long py = py0; py <= py1; py++) {\n",
        "    std::atomic<int> drew(0);\n"
        "    __nexa_par_rows(py0, py1 + 1, (py1 - py0 + 1) * (px1 - px0 + 1), [&](long long ya, long long yb) {\n"
        "    int hit = 0;\n"
        "    for (long long py = ya; py < yb; py++) {\n");
    parPutIn(s, rot,
        "            drew = 1;\n"
        "        }\n"
        "    }\n"
        "    return drew;\n"
        "}\n",
        "            hit = 1;\n"
        "        }\n"
        "    }\n"
        "    if (hit) drew.store(1, std::memory_order_relaxed);\n"
        "    });\n"
        "    return drew.load(std::memory_order_relaxed);\n"
        "}\n");
}

// std/gfx3d draws on the GPU, so what the CPU still does per frame is little:
// the one loop that grows with the scene is lighting a mesh's corners, done
// again whenever its colour, the light or its turn changes -- every frame,
// for a model that spins. That is shared out, as is building a texture's
// mipmaps when it is loaded.
inline void gfx3dApplyThreads(std::string& s) {
    const std::string lit = "static __nexa_G3Mesh::Lit& __nexa_g3_mesh_colors(";
    parPutIn(s, lit,
        "    for (size_t i = 0; i < n; i++) {\n"
        "        float nx = m.nrm[i * 3], ny = m.nrm[i * 3 + 1], nz = m.nrm[i * 3 + 2];\n",
        "    __nexa_par_rows(0, (long long)n, (long long)n * 8, [&](long long ia, long long ib) {\n"
        "    for (size_t i = (size_t)ia; i < (size_t)ib; i++) {\n"
        "        float nx = m.nrm[i * 3], ny = m.nrm[i * 3 + 1], nz = m.nrm[i * 3 + 2];\n");
    parPutIn(s, lit,
        "    }\n"
        "    __nexa_g3_two_sided = saved;\n",
        "    }\n"
        "    });\n"
        "    __nexa_g3_two_sided = saved;\n");

    const std::string mips = "static void __nexa_g3_tex_levels(const __nexa_G3Tex& t, Put put) {";
    parPutIn(s, mips,
        "        for (int y = 0; y < nh; y++) {\n",
        "        __nexa_par_rows(0, nh, (long long)nw * nh * 4, [&](long long ya, long long yb) {\n"
        "        for (int y = (int)ya; y < (int)yb; y++) {\n");
    parPutIn(s, mips,
        "            }\n"
        "        }\n"
        "        cur.swap(next);\n",
        "            }\n"
        "        }\n"
        "        });\n"
        "        cur.swap(next);\n");
}
