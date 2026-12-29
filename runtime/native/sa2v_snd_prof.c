/* Sound-thread profiler (diagnostic build only: cmake -DSA2V_SND_PROFILE=ON; never in production).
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
#define SNDPROF_LIST(X) X(77f260) X(833580) X(8494d0) X(833e00) X(853a30) X(8418b0) X(8290a0) X(849910) X(8287c0) \
                        X(7acde0) X(7ab860) X(841d90) X(84bda0) X(841970) X(832da0) X(8417e0) X(8431d0)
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
static volatile int snd_tid;                 /* the sound thread (first caller of 0x77F260) */
static uint64_t t_first, t_last;
#define DEPTH 32
static uint64_t child_us[DEPTH]; static int depth;

/* lock-held render 0x833580: wall vs the sound thread's own CPU time (SceKernelThreadInfo.runClocks, us) and its
 * preemption counters, per call: tells CPU-bound hold time from time lost while descheduled inside the locks */
static uint64_t h_wall, h_cpu, h_lost_max; static uint32_t h_n, h_preempted, h_ipre, h_tpre, h_hist[8];
int sa2v_sched_own_waits(uint32_t start, uint64_t *rl_us, uint64_t w_us[8]) __attribute__((weak));
int sa2v_sched_own_wait_counts(uint32_t start, uint32_t n[8], uint64_t *run_us) __attribute__((weak));
static uint64_t hw_rl, hw_k[8];               /* the sound thread's scheduler waits inside 0x833580 (runtime lock, by kind) */
static void tinfo(SceKernelThreadInfo *t) { t->size = sizeof *t; sceKernelGetThreadInfo(0, t); }
/* calibration: does runClocks advance while the thread runs, or only at context switches? 8 x 2 ms busy spins on the
 * sound thread (first render): wall vs runClocks delta, and the delta read again after a 1 ms sleep (forces a switch) */
static uint32_t cal_wall[8], cal_cpu[8], cal_cpu_after_sleep[8]; static int cal_done;
static void calibrate(void) {
    for (int i = 0; i < 8; i++) {
        SceKernelThreadInfo a, b, c; tinfo(&a);
        const uint64_t t0 = sa2v_plat_mono_us(); volatile uint32_t x = 0;
        while (sa2v_plat_mono_us() - t0 < 2000) x++;
        const uint64_t t1 = sa2v_plat_mono_us(); tinfo(&b);
        sceKernelDelayThread(1000); tinfo(&c);
        cal_wall[i] = (uint32_t)(t1 - t0); cal_cpu[i] = (uint32_t)(b.runClocks - a.runClocks); cal_cpu_after_sleep[i] = (uint32_t)(c.runClocks - a.runClocks);
    }
    cal_done = 1;
}
static void *sp_call(lifted_fn real, int id, void *s, uint32_t pc, void *g) {
    if (id == SP_77f260 && !snd_tid) { snd_tid = sceKernelGetThreadId(); calibrate(); }
    if (!snd_tid || sceKernelGetThreadId() != snd_tid || depth >= DEPTH - 1) return real(s, pc, g);
    const uint64_t t0 = sa2v_plat_mono_us();
    if (!t_first) t_first = t0;
    child_us[++depth] = 0;
    SceKernelThreadInfo a, b; uint64_t rl0 = 0, k0[8] = {0}; int wv = 0;
    if (id == SP_833580) { tinfo(&a); wv = sa2v_sched_own_waits && sa2v_sched_own_waits(0x784760u, &rl0, k0); }
    void *r = real(s, pc, g);
    if (id == SP_833580) {
        tinfo(&b);
        if (wv) { uint64_t rl1, k1[8]; if (sa2v_sched_own_waits(0x784760u, &rl1, k1)) { hw_rl += rl1 - rl0; for (int k = 0; k < 8; k++) hw_k[k] += k1[k] - k0[k]; } }
        const uint64_t w = sa2v_plat_mono_us() - t0, c = (uint64_t)(b.runClocks - a.runClocks), lost = w > c ? w - c : 0;
        const uint32_t ip = b.intrPreemptCount - a.intrPreemptCount, tp = b.threadPreemptCount - a.threadPreemptCount;
        h_wall += w; h_cpu += c; h_n++; h_ipre += ip; h_tpre += tp; if (ip + tp) h_preempted++;
        if (lost > h_lost_max) h_lost_max = lost;
        h_hist[lost < 100 ? 0 : lost < 500 ? 1 : lost < 1000 ? 2 : lost < 2000 ? 3 : lost < 4000 ? 4 : lost < 8000 ? 5 : lost < 16000 ? 6 : 7]++;
    }
    const uint64_t dt = sa2v_plat_mono_us() - t0;
    const uint64_t ch = child_us[depth--];
    child_us[depth] += dt;
    sp[id].incl += dt; sp[id].excl += dt > ch ? dt - ch : 0; sp[id].calls++;
    if (dt > sp[id].max) sp[id].max = (uint32_t)dt;
    t_last = t0 + dt;
    return r;
}
#define W(va) void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { return sp_call(__real_sub_##va, SP_##va, s, pc, g); }
SNDPROF_LIST(W)
#undef W

void sa2v_snd_prof_dump(void (*sink)(const char *)) {
    char line[256];
    const uint32_t blocks = sp[SP_77f260].calls;
    const double wall = (double)(t_last - t_first), nb = blocks ? blocks : 1;
    snprintf(line, sizeof line, "SNDPROF blocks %u (callback 0x77F260 calls) over %.1f s: render %.3f ms/block (max %.1f ms), "
             "master 0x833580 %.3f ms/call x %.2f/block (max %.1f ms) = lock-held share %.1f %% of wall",
             blocks, wall / 1e6, sp[SP_77f260].incl / nb / 1000.0, sp[SP_77f260].max / 1000.0,
             sp[SP_833580].calls ? sp[SP_833580].incl / (double)sp[SP_833580].calls / 1000.0 : 0.0, sp[SP_833580].calls / nb,
             sp[SP_833580].max / 1000.0, wall > 0 ? 100.0 * sp[SP_833580].incl / wall : 0.0);
    sink(line);
    snprintf(line, sizeof line, "SNDPROF hold 0x833580: %u calls, wall %.3f ms/call, sound-thread CPU %.3f ms/call, lost (descheduled) %.3f ms/call (max %.1f ms); "
             "%u calls preempted (%.1f %%), preemptions intr %u thread %u",
             h_n, h_n ? h_wall / 1000.0 / h_n : 0.0, h_n ? h_cpu / 1000.0 / h_n : 0.0, h_n ? (h_wall > h_cpu ? h_wall - h_cpu : 0) / 1000.0 / h_n : 0.0,
             h_lost_max / 1000.0, h_preempted, h_n ? 100.0 * h_preempted / h_n : 0.0, h_ipre, h_tpre);
    sink(line);
    snprintf(line, sizeof line, "SNDPROF hold: sound thread blocked inside, ms/call: runtime lock %.3f, yield %.3f, event %.3f, CS %.3f, thread %.3f, sleep %.3f, timer %.3f, multi %.3f, native %.3f",
             h_n ? hw_rl / 1000.0 / h_n : 0.0, h_n ? hw_k[0] / 1000.0 / h_n : 0.0, h_n ? hw_k[1] / 1000.0 / h_n : 0.0, h_n ? hw_k[2] / 1000.0 / h_n : 0.0,
             h_n ? hw_k[3] / 1000.0 / h_n : 0.0, h_n ? hw_k[4] / 1000.0 / h_n : 0.0, h_n ? hw_k[5] / 1000.0 / h_n : 0.0, h_n ? hw_k[6] / 1000.0 / h_n : 0.0,
             h_n ? hw_k[7] / 1000.0 / h_n : 0.0);
    sink(line);
    {   /* the sound thread's whole-run waits by kind (Sleep(10) between refills is kind 4): average sleep vs the 10 ms asked */
        uint64_t rl = 0, w[8] = {0}, run = 0; uint32_t c[8] = {0};
        const int f1 = sa2v_sched_own_waits ? sa2v_sched_own_waits(0x784760u, &rl, w) : -1;
        const int f2 = sa2v_sched_own_wait_counts ? sa2v_sched_own_wait_counts(0x784760u, c, &run) : -1;
        snprintf(line, sizeof line, "SNDPROF sound thread waits (found %d/%d, run %.1f s, rl %.1f ms): sleep %u x %.2f ms, CS %u x %.2f ms, event %u x %.2f ms, yield %u x %.2f ms, multi %u x %.2f ms",
                 f1, f2, run / 1e6, rl / 1000.0, c[4], c[4] ? w[4] / 1000.0 / c[4] : 0.0, c[2], c[2] ? w[2] / 1000.0 / c[2] : 0.0,
                 c[1], c[1] ? w[1] / 1000.0 / c[1] : 0.0, c[0], c[0] ? w[0] / 1000.0 / c[0] : 0.0, c[6], c[6] ? w[6] / 1000.0 / c[6] : 0.0);
        sink(line);
    }
    if (cal_done) {
        int n = 0; n += snprintf(line + n, sizeof line - n, "SNDPROF runClocks calibration (2 ms spins: wall/cpu/cpu-after-1ms-sleep us):");
        for (int i = 0; i < 8 && n < (int)sizeof line - 24; i++) n += snprintf(line + n, sizeof line - n, " %u/%u/%u", cal_wall[i], cal_cpu[i], cal_cpu_after_sleep[i]);
        sink(line);
    }
    snprintf(line, sizeof line, "SNDPROF hold lost-time histogram (us) <100 %u <500 %u <1000 %u <2000 %u <4000 %u <8000 %u <16000 %u >=16000 %u",
             h_hist[0], h_hist[1], h_hist[2], h_hist[3], h_hist[4], h_hist[5], h_hist[6], h_hist[7]);
    sink(line);
    {   /* scheduling setup: the sound thread vs this (main, the dump caller) thread */
        SceKernelThreadInfo t; t.size = sizeof t;
        if (snd_tid && sceKernelGetThreadInfo(snd_tid, &t) == 0) {
            snprintf(line, sizeof line, "SNDPROF sound thread %#x prio init %d cur %d affinity init %#x cur %#x cpu %d last %d run %.1f s preempt intr %u thread %u",
                     snd_tid, t.initPriority, t.currentPriority, t.initCpuAffinityMask, t.currentCpuAffinityMask, t.currentCpuId, t.lastExecutedCpuId,
                     (double)t.runClocks / 1e6, t.intrPreemptCount, t.threadPreemptCount);
            sink(line);
        }
        t.size = sizeof t;
        if (sceKernelGetThreadInfo(0, &t) == 0) {
            snprintf(line, sizeof line, "SNDPROF main thread prio init %d cur %d affinity init %#x cur %#x cpu %d run %.1f s preempt intr %u thread %u",
                     t.initPriority, t.currentPriority, t.initCpuAffinityMask, t.currentCpuAffinityMask, t.currentCpuId,
                     (double)t.runClocks / 1e6, t.intrPreemptCount, t.threadPreemptCount);
            sink(line);
        }
    }
    int order[SP_N]; for (int i = 0; i < SP_N; i++) order[i] = i;
    for (int i = 0; i < SP_N; i++) for (int j = i + 1; j < SP_N; j++) if (sp[order[j]].excl > sp[order[i]].excl) { int t = order[i]; order[i] = order[j]; order[j] = t; }
    for (int k = 0; k < SP_N; k++) {
        const int i = order[k];
        if (!sp[i].calls) continue;
        snprintf(line, sizeof line, "SNDPROF %#08x excl %7.3f ms/block (%5.1f %% of render) incl %7.3f ms/block calls %7.2f/block %6.1f us/call max %5u us",
                 sp_va[i], sp[i].excl / nb / 1000.0, sp[SP_77f260].incl ? 100.0 * sp[i].excl / sp[SP_77f260].incl : 0.0,
                 sp[i].incl / nb / 1000.0, sp[i].calls / nb, sp[i].incl / (double)sp[i].calls, sp[i].max);
        sink(line);
    }
}
