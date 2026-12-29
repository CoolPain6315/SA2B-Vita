/* Sonic draw-path phase profiler (diagnostic build only: cmake -DSA2V_SONIC_PROFILE=ON; never in production).
 * Same method as sa2v_obj_prof.c / sa2v_snd_prof.c: ld --wrap of guest functions (every caller outside the defining
 * object, including the dispatch table that serves indirect calls, reaches __wrap_sub_X), timed with
 * sa2v_plat_mono_us. Question (evidence/ab-dispprof/2): what the 4.2 ms/frame of Sonic's display callback 0x720090
 * (38 draws) and the ~1.9 ms of his shadow/mask draw 0x71E520 are made of.
 *
 * Only calls made while one of the two roots runs, on the root's thread, are timed (anything else passes straight
 * through after one compare): the wrapped set is shared with other objects' draws, which must not leak in. The thread
 * test is a stack-address window (a local's address within SP_STACK bytes below the root's), so a child wrapper costs
 * no syscall besides its two timer reads. Per root: calls, inclusive (outermost activation only, so the recursive tree
 * walk 0x782420 is not counted once per depth) and exclusive (wrapped children excluded) time, max per call.
 *
 * Timer cost correction: sa2v_plat_mono_us is a syscall on the Vita (~0.3-1 us, 1 us resolution). The cost of one
 * read (T) is measured at the first root call (256 back-to-back reads). Every timed call's raw time contains ~1 T of
 * its own reads and ~2 T per wrapped descendant; both are subtracted (corrected = raw - T - 2T x descendants). The
 * report prints T, the wrapped calls per frame and the raw root time, so the correction can be judged.
 * Intra-object calls are NOT wrapped (ld --wrap only redirects undefined references): inside the native chunk draw
 * 0x42D500 (sa2v_native_ninja2.c) the vertex pass 0x42D190, the polygon pass 0x42CAD0 and the strip code
 * 0x42E1E0 / 0x42ED60 / 0x41BCF0 stay in 0x42D500's exclusive time; their out-of-file callees are wrapped.
 * Frames = calls of 0x720090 (once per frame while Sonic is shown; the super aura adds a second call). The first
 * SONICPROF_SKIP calls are not counted (level start). Shutdown SONICPROF lines through main.c's log sink. */
#include <stdint.h>
#include <stdio.h>
#include "sa2v_plat.h"
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#define SP_TID() sceKernelGetThreadId()
#else
#define SP_TID() 1
#endif
#ifndef SONICPROF_SKIP
#define SONICPROF_SKIP 300
#endif
#define SP_STACK (1u << 20)   /* a timed child's locals lie within 1 MB below its root's */

typedef void *(*lifted_fn)(void *, uint32_t, void *);
/* Roots first (0x720090, 0x71E520), then the walk / motion / per-node glue, then the chunk draw and its callees. */
#define SONICPROF_LIST(X) X(720090) X(71e520) \
    X(46f1e0) X(7847d0) X(780870) X(782420) X(784890) X(781a20) X(781b10) X(784b50) X(42df60) \
    X(71eaa0) X(427750) X(725c70) \
    X(42e6c0) X(42eb30) X(42d340) X(42d500) X(41c740) X(42e440) X(42c3f0) X(42c730) X(41c620) X(41c070) X(42f640)
enum {
#define E(va) SP_##va,
    SONICPROF_LIST(E)
#undef E
    SP_N };
static const uint32_t sp_va[SP_N] = {
#define V(va) 0x##va##u,
    SONICPROF_LIST(V)
#undef V
};
static const char *const sp_name[SP_N] = {
    "Sonic display (root)", "shadow/mask draw (root)",
    "display glue -> 780870/7847d0", "motion draw", "chunk tree walk entry", "per-node walk (recursive)",
    "motion node", "node matrix from motion", "key interpolation", "motion node helper", "no direct caller (indirect)",
    "Sonic per-node callback", "njMultiMatrix wrapper", "vector helper",
    "DrawChunkModel", "njCnkTransformObject", "chunk helper", "chunk model draw (native)", "chunk draw pre-test",
    "vertex calc (native)", "material decode", "material decode", "strip flush (GX)", "GX_End / DrawPrimitiveUP",
    "chunk helper" };   /* role labels: from the static call graph and PERFORMANCE.md, not from symbols */
_Static_assert(sizeof sp_name / sizeof sp_name[0] == SP_N, "one label per wrapped function");

static struct { double incl, excl; uint32_t calls, max; } st[2][SP_N];
static uint16_t active[SP_N];                 /* open activations per function (recursion: incl at the outermost) */
static int main_tid, root = -1, depth, skipped;
static uintptr_t root_sp;
static double t_read;                          /* one timer read, us */
static uint64_t raw_root[2], wcalls;           /* raw (uncorrected) root time; timed wrapped calls (excl. roots) */
static uint32_t root_max_raw[2];
#define DEPTH 96
static struct { double child; uint32_t desc; } fr[DEPTH];

static void calibrate(void) {
    uint64_t a = sa2v_plat_mono_us(), b = a;
    for (int i = 0; i < 256; i++) b = sa2v_plat_mono_us();
    t_read = (double)(b - a) / 256.0;
}

static void finish(int r, int id, uint64_t dt, int outer) {
    const uint32_t desc = fr[depth].desc;
    double c = (double)dt - t_read - 2.0 * t_read * desc;
    if (c < 0) c = 0;
    double ex = c - fr[depth].child;
    if (ex < 0) ex = 0;
    depth--;
    fr[depth].child += c; fr[depth].desc += desc + 1;
    if (outer) st[r][id].incl += c;
    st[r][id].excl += ex; st[r][id].calls++;
    if (dt > st[r][id].max) st[r][id].max = (uint32_t)dt;
}

static void *sp_root(lifted_fn real, int id, void *s, uint32_t pc, void *g) {
    const int r = id == SP_720090 ? 0 : 1;
    if (root >= 0) {                           /* a root inside the other root: time it as a child */
        volatile char here;
        if ((uintptr_t)&here > root_sp || root_sp - (uintptr_t)&here > SP_STACK || depth >= DEPTH - 1) return real(s, pc, g);
        const uint64_t t0 = sa2v_plat_mono_us();
        fr[++depth].child = 0; fr[depth].desc = 0;
        const int outer = !active[id]++;
        void *ret = real(s, pc, g);
        active[id]--;
        finish(root, id, sa2v_plat_mono_us() - t0, outer);
        return ret;
    }
    if (!main_tid) { main_tid = SP_TID(); calibrate(); }
    if (SP_TID() != main_tid) return real(s, pc, g);
    if (r == 0 && skipped < SONICPROF_SKIP) { skipped++; return real(s, pc, g); }
    if (skipped < SONICPROF_SKIP) return real(s, pc, g);
    volatile char here;
    root_sp = (uintptr_t)&here; root = r; depth = 0; fr[0].child = 0; fr[0].desc = 0;
    const uint64_t t0 = sa2v_plat_mono_us();
    fr[++depth].child = 0; fr[depth].desc = 0;
    active[id]++;
    void *ret = real(s, pc, g);
    active[id]--;
    const uint64_t dt = sa2v_plat_mono_us() - t0;
    finish(r, id, dt, 1);
    raw_root[r] += dt;
    if (dt > root_max_raw[r]) root_max_raw[r] = (uint32_t)dt;
    wcalls += fr[0].desc - 1;
    root = -1;
    return ret;
}

static void *sp_call(lifted_fn real, int id, void *s, uint32_t pc, void *g) {
    if (root < 0) return real(s, pc, g);
    volatile char here;
    if ((uintptr_t)&here > root_sp || root_sp - (uintptr_t)&here > SP_STACK || depth >= DEPTH - 1) return real(s, pc, g);
    const uint64_t t0 = sa2v_plat_mono_us();
    fr[++depth].child = 0; fr[depth].desc = 0;
    const int outer = !active[id]++;
    void *ret = real(s, pc, g);
    active[id]--;
    finish(root, id, sa2v_plat_mono_us() - t0, outer);
    return ret;
}

#define W(va) void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { \
        return (SP_##va <= SP_71e520 ? sp_root : sp_call)(__real_sub_##va, SP_##va, s, pc, g); }
SONICPROF_LIST(W)
#undef W

void sa2v_sonic_prof_dump(void (*sink)(const char *)) {
    char line[256];
    const double nf = st[0][SP_720090].calls ? st[0][SP_720090].calls : 1;
    snprintf(line, sizeof line, "SONICPROF frames %u (0x720090 calls after %d skipped), shadow 0x71E520 calls %u; timer %.3f us/read, "
             "%.1f wrapped calls/frame (correction %.3f ms/frame)", st[0][SP_720090].calls, SONICPROF_SKIP, st[1][SP_71e520].calls,
             t_read, wcalls / nf, (wcalls * 2.0 + st[0][SP_720090].calls + st[1][SP_71e520].calls) * t_read / nf / 1000.0);
    sink(line);
    for (int r = 0; r < 2; r++) {
        const int rid = r ? SP_71e520 : SP_720090;
        const double tot = st[r][rid].incl;
        snprintf(line, sizeof line, "SONICPROF root %#08x %s: %.3f ms/frame corrected (raw %.3f), %.2f calls/frame, max raw %u us",
                 sp_va[rid], sp_name[rid], tot / nf / 1000.0, raw_root[r] / nf / 1000.0, st[r][rid].calls / nf, root_max_raw[r]);
        sink(line);
        int order[SP_N]; for (int i = 0; i < SP_N; i++) order[i] = i;
        for (int i = 0; i < SP_N; i++) for (int j = i + 1; j < SP_N; j++)
            if (st[r][order[j]].excl > st[r][order[i]].excl) { int t = order[i]; order[i] = order[j]; order[j] = t; }
        for (int k = 0; k < SP_N; k++) {
            const int i = order[k];
            if (!st[r][i].calls) continue;
            snprintf(line, sizeof line, "SONICPROF %s %#08x excl %6.3f ms/f (%5.1f %%) incl %6.3f ms/f calls %7.2f/f %6.2f us/call max %5u us  %s",
                     r ? "shd" : "dsp", sp_va[i], st[r][i].excl / nf / 1000.0, tot > 0 ? 100.0 * st[r][i].excl / tot : 0.0,
                     st[r][i].incl / nf / 1000.0, st[r][i].calls / nf, st[r][i].calls ? st[r][i].incl / st[r][i].calls : 0.0,
                     st[r][i].max, sp_name[i]);
            sink(line);
        }
    }
}
