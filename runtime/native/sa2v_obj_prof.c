/* Object-pass wrap profiler (diagnostic build only: cmake -DSA2V_OBJ_WRAP_PROFILE=ON; never in production). Generated
 * from sa2v_snd_prof.c (same method): times the listed object-pass functions on the MAIN thread (the first caller of
 * Sonic_Main 0x717840), inclusive and exclusive (wrapped children excluded), per game tick (ticks = Sonic_Main calls).
 * Shutdown OBJPROF lines. Purpose: rank native candidates by Vita cost (host sample shares misled obj_nat, 2026-10-28).
 * Original header of the sound version follows.
 *
 * Sound-thread profiler (diagnostic build only: cmake -DSA2V_SND_PROFILE=ON; never in production).
 * Wraps (ld --wrap) the CRI render path of the XAudio2 stream thread (0x784760 -> 0x7845C0 -> callback 0x77F260 ->
 * master render 0x833580, which holds the CriSrObjMaster locks A/B for its whole run) and the routines the Vita sampler
 * ranked under thread 8, and times each call on the sound thread only (the thread that first calls 0x77F260):
 * inclusive and exclusive (children excluded) microseconds, calls, max. The report (shutdown, SNDPROF lines) gives per
 * 512-frame block: render time (= lock-held time) and the share of wall time, and the ranked routines.
 * Timer: sa2v_plat_mono_us (1 us resolution, a syscall): small, frequent callees carry a timer cost of ~2 reads per call;
 * the report prints calls per block so it can be judged. */
#include <stdint.h>
#include <stdio.h>
#include "sa2v_plat.h"
#include <psp2/kernel/threadmgr.h>

typedef void *(*lifted_fn)(void *, uint32_t, void *);
#define SNDPROF_LIST(X) X(717840) X(54ff80) X(540b60) X(5405d0) X(53fcf0) X(56ef80) X(56ea30) X(56ed40) X(56df50) X(56ddd0) X(56e0b0) X(56d540) \
                        X(56d470) X(56e210) X(56e1e0) X(41b1f0) X(54ac70) X(550640) X(56ccf0) X(56f5c0) X(534e10) X(56f180) X(780280) \
                        X(42d340) X(42eb30) X(42d500) X(42b5a0) X(41c070) X(429710) X(429000) X(426e40)
enum {
#define E(va) SP_##va,
    SNDPROF_LIST(E)
#undef E
    SP_N };
static const uint32_t sp_va[SP_N] = {
#define V(va) 0x##va##u,
    SNDPROF_LIST(V)
#undef V
};
static struct { uint64_t incl, excl; uint32_t calls, max; } sp[SP_N];
static uint64_t cal_us_x1000;   /* timer read cost, ns (calibrated at the first call) */
static volatile int snd_tid;                 /* the main thread (first caller of 0x717840) */
static uint64_t t_first, t_last;
#define DEPTH 64
static uint64_t child_us[DEPTH]; static int depth;

static void *sp_call(lifted_fn real, int id, void *s, uint32_t pc, void *g) {
    if (id == SP_717840 && !snd_tid) snd_tid = sceKernelGetThreadId();
    if (!snd_tid || sceKernelGetThreadId() != snd_tid || depth >= DEPTH - 1) return real(s, pc, g);
    if (!cal_us_x1000) { const uint64_t c0 = sa2v_plat_mono_us(); for (int i = 0; i < 400; i++) (void)sa2v_plat_mono_us(); cal_us_x1000 = (sa2v_plat_mono_us() - c0) * 1000u / 401u + 1u; }
    const uint64_t cu = (cal_us_x1000 + 500u) / 1000u;   /* whole microseconds (the clock has 1 us resolution) */
    const uint64_t t0 = sa2v_plat_mono_us();
    if (!t_first) t_first = t0;
    child_us[++depth] = 0;
    void *r = real(s, pc, g);
    const uint64_t dtr = sa2v_plat_mono_us() - t0;
    const uint64_t dt = dtr > cu ? dtr - cu : 0;      /* minus one timer read (the interval holds the inner read) */
    const uint64_t ch = child_us[depth--];
    child_us[depth] += dtr + cu;                      /* the parent's interval holds this call's two reads */
    sp[id].incl += dt; sp[id].excl += dt > ch ? dt - ch : 0; sp[id].calls++;
    if (dt > sp[id].max) sp[id].max = (uint32_t)dt;
    t_last = t0 + dt;
    return r;
}
#define W(va) void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { return sp_call(__real_sub_##va, SP_##va, s, pc, g); }
SNDPROF_LIST(W)
#undef W

void sa2v_obj_prof_dump(void (*sink)(const char *)) {
    char line[400];
    const uint32_t blocks = sp[SP_717840].calls;   /* game ticks */
    const double wall = (double)(t_last - t_first), nb = blocks ? blocks : 1;
    snprintf(line, sizeof line, "OBJPROF ticks %u (Sonic_Main 0x717840 calls) over %.1f s; per tick: Sonic %.3f ms (inclusive); timer read %.2f us subtracted per call; rows: per 0x717840 call (tick) and per wall second", blocks, wall / 1e6, sp[SP_717840].incl / nb / 1000.0, cal_us_x1000 / 1000.0);
    sink(line);
    int order[SP_N]; for (int i = 0; i < SP_N; i++) order[i] = i;
    for (int i = 0; i < SP_N; i++) for (int j = i + 1; j < SP_N; j++) if (sp[order[j]].excl > sp[order[i]].excl) { int t = order[i]; order[i] = order[j]; order[j] = t; }
    for (int k = 0; k < SP_N; k++) {
        const int i = order[k];
        if (!sp[i].calls) continue;
        snprintf(line, sizeof line, "OBJPROF %#08x excl %7.3f ms/tick (%5.1f %% of Sonic) incl %7.3f ms/tick calls %7.2f/tick %6.1f us/call max %5u us | per second: excl %7.1f ms incl %7.1f ms calls %7.1f",
                 sp_va[i], sp[i].excl / nb / 1000.0, sp[SP_717840].incl ? 100.0 * sp[i].excl / sp[SP_717840].incl : 0.0,
                 sp[i].incl / nb / 1000.0, sp[i].calls / nb, sp[i].incl / (double)sp[i].calls, sp[i].max,
                 wall > 0 ? sp[i].excl / (wall / 1e6) / 1000.0 : 0.0, wall > 0 ? sp[i].incl / (wall / 1e6) / 1000.0 : 0.0, wall > 0 ? sp[i].calls / (wall / 1e6) : 0.0);
        sink(line);
    }
}
