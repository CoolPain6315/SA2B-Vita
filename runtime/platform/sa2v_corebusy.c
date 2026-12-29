/* sa2v_corebusy.c: per-core busy-time diagnostic, see sa2v_corebusy.h (corebusy helper 2026-10-28). */
#include "sa2v_corebusy.h"
#include <stdio.h>
#include <string.h>

/* ---------------------------------------------------------------------- portable parts */
int sa2v_cb_core_of(uint32_t mask, int last_cpu, int *exact) {
    const uint32_t u = (mask >> 16) & 0xFu;
    *exact = 0;
    if (u && !(u & (u - 1u))) { *exact = 1; return __builtin_ctz(u); }
    return last_cpu >= 0 && last_cpu < SA2V_CB_CORES ? last_cpu : -1;
}

static uint64_t delta_of(const sa2v_cb_sample *a, const sa2v_cb_thr *t, uint64_t wall) {
    for (int i = 0; i < a->n; i++)
        if (a->t[i].uid == t->uid) return t->run_us >= a->t[i].run_us ? t->run_us - a->t[i].run_us : t->run_us;
    return t->run_us < wall ? t->run_us : wall;           /* created during the window */
}

int sa2v_cb_line(const sa2v_cb_sample *a, const sa2v_cb_sample *b, int ncores, int top, char *out, unsigned cap) {
    if (!cap) return 0;
    out[0] = 0;
    if (b->t_us <= a->t_us) return 0;
    const uint64_t wall = b->t_us - a->t_us;
    const uint32_t df = b->frames - a->frames;
    /* per drawn frame; with no frame in the window (loads) the ms are per second instead */
    const double div = df ? (double)df : (double)wall / 1e6, frame_ms = df ? (double)wall / 1000.0 / df : 1000.0;
    uint64_t d[SA2V_CB_MAXT]; int core[SA2V_CB_MAXT], exact[SA2V_CB_MAXT];
    uint64_t sum[SA2V_CB_CORES + 1] = { 0 };                   /* [SA2V_CB_CORES] = core unknown */
    for (int i = 0; i < b->n; i++) {
        d[i] = delta_of(a, &b->t[i], wall);
        core[i] = sa2v_cb_core_of(b->t[i].mask, b->t[i].cpu, &exact[i]);
        sum[core[i] < 0 ? SA2V_CB_CORES : core[i]] += d[i];
        if (core[i] == 3 && ncores < 4) ncores = 4;
    }
    unsigned n = 0;
#define PUT(...) do { if (n < cap) { const int r = snprintf(out + n, cap - n, __VA_ARGS__); if (r > 0) n += (unsigned)r; if (n >= cap) n = cap - 1; } } while (0)
    PUT("COREBUSY win %.1f s, frames %u (%.1f fps, %.2f ms/f%s), threads %d |", wall / 1e6, (unsigned)df,
        df ? df * 1e6 / wall : 0.0, frame_ms, df ? "" : "; no frame: ms per second", b->n);
    for (int c = 0; c <= ncores; c++) {
        const int cc = c == ncores ? SA2V_CB_CORES : c;
        if (cc == SA2V_CB_CORES && !sum[cc]) break;
        if (cc == SA2V_CB_CORES) PUT(" c? %.2fms", sum[cc] / 1000.0 / div);
        else PUT(" c%d %.2fms %u%%", c, sum[cc] / 1000.0 / div, (unsigned)(sum[cc] * 100u / wall));
        int used[SA2V_CB_MAXT] = { 0 };
        for (int k = 0; k < top; k++) {                         /* top threads on this core by run time */
            int best = -1;
            for (int i = 0; i < b->n; i++)
                if (!used[i] && (core[i] < 0 ? SA2V_CB_CORES : core[i]) == cc && d[i] && (best < 0 || d[i] > d[best])) best = i;
            if (best < 0 || d[best] * 20u < wall / 1000u) break;   /* skip threads under 0.005 % */
            used[best] = 1;
            PUT("%s %.15s/%d %.2f%s", k ? "," : "", b->t[best].name, b->t[best].prio, d[best] / 1000.0 / div, exact[best] ? "" : "~");
        }
        PUT(" |");
    }
#undef PUT
    return (int)n;
}

#if defined(__vita__)
/* ---------------------------------------------------------------------- the Vita side */
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/cpu.h>

int sa2v_plat_thread_ids(int *ids, const char **names, int max);   /* sa2v_plat_vita.c registry */
int sa2v_audio_vita_thread(void) __attribute__((weak));           /* the sceAudioOut mixer thread (started late) */

static unsigned P_s; static const volatile uint32_t *P_frames; static void (*P_log)(const char *);
static struct { int uid; const char *name; } X[16]; static int nx;
static sa2v_cb_sample S[2]; static int s_cur, s_have; static int s_ncores = 3;
void sa2v_corebusy_add_thread(int uid, const char *name) { if (nx < 16 && uid > 0) { X[nx].uid = uid; X[nx].name = name; nx++; } }

static void take(sa2v_cb_sample *s) {
    int ids[SA2V_CB_MAXT]; const char *nm[SA2V_CB_MAXT];
    int n = sa2v_plat_thread_ids(ids, nm, SA2V_CB_MAXT - 17);
    for (int i = 0; i < nx && n < SA2V_CB_MAXT - 1; i++) { ids[n] = X[i].uid; nm[n] = X[i].name; n++; }
    if (sa2v_audio_vita_thread && sa2v_audio_vita_thread() > 0 && n < SA2V_CB_MAXT) { ids[n] = sa2v_audio_vita_thread(); nm[n] = "sa2v_audio"; n++; }
    s->t_us = sceKernelGetProcessTimeWide(); s->frames = *P_frames; s->n = 0;
    for (int i = 0; i < n; i++) {
        int dup = 0; for (int k = 0; k < s->n; k++) if (s->t[k].uid == ids[i]) dup = 1;
        if (dup) continue;
        SceKernelThreadInfo ti; memset(&ti, 0, sizeof ti); ti.size = sizeof ti;
        if (sceKernelGetThreadInfo(ids[i], &ti) < 0 || ti.status == SCE_THREAD_DORMANT) continue;   /* exited / not started */
        sa2v_cb_thr *t = &s->t[s->n++];
        t->uid = ids[i]; snprintf(t->name, sizeof t->name, "%s", ti.name[0] ? ti.name : (nm[i] ? nm[i] : "?"));
        t->prio = ti.currentPriority; t->mask = (uint32_t)ti.currentCpuAffinityMask; t->cpu = ti.lastExecutedCpuId;
        t->run_us = (uint64_t)ti.runClocks;
    }
}
void sa2v_corebusy_tick(void) {
    if (!P_s) return;
    const uint64_t now = sceKernelGetProcessTimeWide();
    if (s_have && now - S[s_cur].t_us + 250000u < (uint64_t)P_s * 1000000u) return;   /* the watchdog ticks every 0.5 s */
    s_cur ^= 1; take(&S[s_cur]);
    if (s_have) {
        static char line[560];
        if (sa2v_cb_line(&S[s_cur ^ 1], &S[s_cur], s_ncores, 3, line, sizeof line)) P_log(line);
    }
    s_have = 1;
}

/* the core-3 probe: spins 10 ms of wall time, records its CPU id and its own runClocks over the spin */
static volatile int pr_cpu0 = -1, pr_cpu1 = -1; static volatile uint64_t pr_wall, pr_run;
static int probe_thread(SceSize a, void *p) {
    (void)a; (void)p;
    SceKernelThreadInfo ti; ti.size = sizeof ti;
    pr_cpu0 = sceKernelGetCpuId();
    const uint64_t r0 = sceKernelGetThreadInfo(sceKernelGetThreadId(), &ti) >= 0 ? ti.runClocks : 0, w0 = sceKernelGetProcessTimeWide();
    while (sceKernelGetProcessTimeWide() - w0 < 10000u) { }
    const uint64_t w1 = sceKernelGetProcessTimeWide();
    ti.size = sizeof ti;
    pr_run = sceKernelGetThreadInfo(sceKernelGetThreadId(), &ti) >= 0 ? ti.runClocks - r0 : 0;
    pr_wall = w1 - w0; pr_cpu1 = sceKernelGetCpuId();
    return 0;
}
static void probe_core3(void) {
    char b[240];
    const SceUID id = sceKernelCreateThread("sa2v_core3probe", probe_thread, 0x40, 0x2000, 0, (int)SA2V_CB_MASK_USER_3, NULL);
    if (id < 0) { snprintf(b, sizeof b, "COREBUSY core3 probe: create with mask %#x -> %#x (core 3 NOT available)", SA2V_CB_MASK_USER_3, (unsigned)id); P_log(b); return; }
    const int st = sceKernelStartThread(id, 0, NULL);
    int ex = 0; SceUInt to = 500000; const int w = st < 0 ? st : sceKernelWaitThreadEnd(id, &ex, &to);
    SceKernelThreadInfo ti; memset(&ti, 0, sizeof ti); ti.size = sizeof ti; sceKernelGetThreadInfo(id, &ti);
    if (st >= 0 && w >= 0) {
        s_ncores = pr_cpu0 == 3 ? 4 : s_ncores;
        snprintf(b, sizeof b, "COREBUSY core3 probe: created %#x, ran on cpu %d..%d, mask %#x, spin %.2f ms wall, runClocks %.2f ms -> core 3 %s",
                 (unsigned)id, pr_cpu0, pr_cpu1, (unsigned)ti.currentCpuAffinityMask, pr_wall / 1000.0, pr_run / 1000.0, pr_cpu0 == 3 ? "AVAILABLE" : "not used (ran elsewhere)");
        sceKernelDeleteThread(id);
    } else {   /* created but did not finish in 500 ms: left alone (it only spins 10 ms once it ever runs) */
        snprintf(b, sizeof b, "COREBUSY core3 probe: created %#x, start %#x, wait %#x, status %u: did NOT run within 500 ms (core 3 NOT usable)",
                 (unsigned)id, (unsigned)st, (unsigned)w, (unsigned)ti.status);
    }
    P_log(b);
}
int sa2v_corebusy_start(unsigned period_s, const volatile uint32_t *frames, void (*log)(const char *line)) {
    if (!period_s || !frames || !log) return -1;
    P_frames = frames; P_log = log;
    probe_core3();
    { char b[256]; snprintf(b, sizeof b, "COREBUSY on: one line every %u s; per core busy ms per drawn frame and %% of the window, top threads name/prio ms "
                                         "('~' = not pinned, booked on its last core); our threads only (busy is a lower bound)", period_s); log(b); }
    P_s = period_s;                                           /* the watchdog's tick starts sampling from here */
    return 0;
}
#else
/* host builds: nothing to sample (the portable parts above are what runtime/tests/test_corebusy.c checks) */
int sa2v_corebusy_start(unsigned period_s, const volatile uint32_t *frames, void (*log)(const char *line)) { (void)period_s; (void)frames; (void)log; return -1; }
void sa2v_corebusy_add_thread(int uid, const char *name) { (void)uid; (void)name; }
void sa2v_corebusy_tick(void) { }
#endif
