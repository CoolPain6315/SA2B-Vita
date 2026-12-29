/* HUNTER variant (2026-11-13; ov26-tick1 2026-11-26: + DC_DECOMP_MAP s.6 parts 48c290 mesh sweep, 4951c0/494df0/48e8c0/461f10 sensors, 4479e0 deformer, 7358a0, 47e750 collision register;
 * tick3p: + camera call-outs 4f2070 4edae0 4ec520 4ec9a0 4efde0 4ef890 4eb550 4ee490 and the hunter children 463870 48baf0 47cd60;
 * 75c620 / 72da70 / 72db90 dropped: wrapped elsewhere in the build, generated from sa2v_obj_prof.c: tick = 0x728D70 calls; Knuckles / Rouge stages). Object-pass wrap profiler (diagnostic build only: cmake -DSA2V_OBJ_WRAP_PROFILE=ON; never in production). Generated
 * from sa2v_snd_prof.c (same method): times the listed object-pass functions on the MAIN thread (the first caller of
 * the hunter main 0x728D70), inclusive and exclusive (wrapped children excluded), per game tick (ticks = the hunter main calls).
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
#define SNDPROF_LIST(X) X(728d70) X(4eb8e0) X(469050) X(460860) X(4616e0) X(460260) X(45d770) X(45b610) X(461090) X(45fa70) X(45f9e0) X(45b330) X(45f4d0) X(438e70) X(474f80) X(45f130) X(7375c0) X(46d140) X(46d040) X(4613c0) X(45dc20) X(437590) X(72a520) X(732780) X(735120) X(737bc0) X(73bce0) X(7543c0) X(46e630) X(46dbf0) X(46dac0) X(46c970) X(466e30) X(472f70) X(474950) X(474990) X(474dd0) X(4f04b0) X(4f0bc0) X(4eef90) X(4edc60) X(48ce40) X(48c5e0) X(48c290) X(4951c0) X(494df0) X(48e8c0) X(461f10) X(4479e0) X(7358a0) X(47e750) X(4f2070) X(4edae0) X(4ec520) X(4ec9a0) X(4efde0) X(4ef890) X(4eb550) X(463870) X(48baf0) X(47cd60) X(4ee490)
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
static volatile int snd_tid;                 /* the main thread (first caller of 0x728D70) */
static uint64_t t_first, t_last;
#define DEPTH 64
static uint64_t child_us[DEPTH]; static int depth;

static void *sp_call(lifted_fn real, int id, void *s, uint32_t pc, void *g) {
    if (id == SP_728d70 && !snd_tid) snd_tid = sceKernelGetThreadId();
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
    const uint32_t blocks = sp[SP_728d70].calls;   /* game ticks */
    const double wall = (double)(t_last - t_first), nb = blocks ? blocks : 1;
    snprintf(line, sizeof line, "OBJPROF ticks %u (the hunter main 0x728D70 calls) over %.1f s; per tick: hunter %.3f ms (inclusive); timer read %.2f us subtracted per call; rows: per 0x728D70 call (tick) and per wall second", blocks, wall / 1e6, sp[SP_728d70].incl / nb / 1000.0, cal_us_x1000 / 1000.0);
    sink(line);
    int order[SP_N]; for (int i = 0; i < SP_N; i++) order[i] = i;
    for (int i = 0; i < SP_N; i++) for (int j = i + 1; j < SP_N; j++) if (sp[order[j]].excl > sp[order[i]].excl) { int t = order[i]; order[i] = order[j]; order[j] = t; }
    for (int k = 0; k < SP_N; k++) {
        const int i = order[k];
        if (!sp[i].calls) continue;
        snprintf(line, sizeof line, "OBJPROF %#08x excl %7.3f ms/tick (%5.1f %% of hunter) incl %7.3f ms/tick calls %7.2f/tick %6.1f us/call max %5u us | per second: excl %7.1f ms incl %7.1f ms calls %7.1f",
                 sp_va[i], sp[i].excl / nb / 1000.0, sp[SP_728d70].incl ? 100.0 * sp[i].excl / sp[SP_728d70].incl : 0.0,
                 sp[i].incl / nb / 1000.0, sp[i].calls / nb, sp[i].incl / (double)sp[i].calls, sp[i].max,
                 wall > 0 ? sp[i].excl / (wall / 1e6) / 1000.0 : 0.0, wall > 0 ? sp[i].incl / (wall / 1e6) / 1000.0 : 0.0, wall > 0 ? sp[i].calls / (wall / 1e6) : 0.0);
        sink(line);
    }
}
