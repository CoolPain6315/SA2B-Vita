/* Opt-in ARM PMU probe, see sa2v_pmu.h. Inert unless run.cfg pmu=1..3: every hook starts with `if (!sa2v_pmu) return`.
 * Cortex-A9: 6 event counters per thread (scePerfArmPmon*, user API). GetCounterValue is a syscall per counter, so the counters are
 * read only at three points per frame (display entry, display exit, Present entry): 18 syscalls. Counters are 32-bit; deltas are
 * unsigned differences accumulated in 64 bits (valid while a section is shorter than 2^32 events, i.e. always for one frame). */
#include "sa2v_pmu.h"
#include <stdint.h>
#include <stdio.h>

int sa2v_pmu;
unsigned sa2v_pmu_from_s;

#ifdef __vita__
#include <psp2/perf.h>
#include <psp2/kernel/threadmgr.h>

#define NC 6
static const uint8_t k_set[3][NC] = {
    { 0x11, 0x03, 0x61, 0x60, 0x83, 0x67 },   /* CYCLE, DCACHE_MISS, DCACHE_STALL, ICACHE_STALL, DATA_MAINTLB_STALL, ISSUE_EMPTY */
    { 0x11, 0x04, 0x10, 0x70, 0x81, 0x85 },   /* CYCLE, DCACHE_ACCESS, BRANCH_MISPREDICT, MAIN_PIPE, WRITE_STALL, DATA_UTLB_STALL */
    { 0x11, 0x01, 0x05, 0x02, 0x82, 0x86 },   /* CYCLE, ICACHE_MISS, DTLB_MISS, ITLB_MISS, INST_MAINTLB_STALL, DMB_STALL */
};
static const char *const k_name[3][NC] = {
    { "cyc", "dmiss", "dstall", "istall", "dmtlb", "isempty" },
    { "cyc", "dacc", "brmis", "mainpipe", "wstall", "dutlb" },
    { "cyc", "imiss", "dtlb", "itlb", "imtlb", "dmbst" },
};

static int g_state;                 /* 0 = not started, 1 = running, -1 = failed/disabled */
static SceUID g_thid;
static int g_depth;
static uint32_t g_last[NC];         /* counters at the last boundary */
static uint32_t g_disp0[NC];        /* counters at display entry */
static uint64_t g_disp_sum[NC], g_rest_sum[NC], g_frames;
static unsigned g_logged_s;

static int read_all(uint32_t *v) {
    for (int i = 0; i < NC; i++) if (scePerfArmPmonGetCounterValue(g_thid, (SceUInt32)i, (SceUInt32 *)&v[i]) < 0) return -1;
    return 0;
}
static char g_msg[48];             /* "PMU unavailable: 0x..." handed to the frame hook (logged once), then the probe stays off */
static void fail_log(int r) {
    snprintf(g_msg, sizeof g_msg, "PMU unavailable: 0x%08x", (unsigned)r);
    g_state = -1; sa2v_pmu = 0;
}
static int start(void) {
    const int set = sa2v_pmu < 1 ? 1 : sa2v_pmu > 3 ? 3 : sa2v_pmu;
    g_thid = sceKernelGetThreadId();
    int r = scePerfArmPmonReset(g_thid); if (r < 0) { fail_log(r); return -1; }
    for (int i = 0; i < NC; i++) { r = scePerfArmPmonSelectEvent(g_thid, (SceUInt32)i, k_set[set - 1][i]); if (r < 0) { fail_log(r); return -1; } }
    r = scePerfArmPmonStart(g_thid); if (r < 0) { fail_log(r); return -1; }
    for (int i = 0; i < NC; i++) if (scePerfArmPmonSetCounterValue(g_thid, (SceUInt32)i, 0) < 0) { fail_log(r); return -1; }
    if (read_all(g_last) < 0) { fail_log(-1); return -1; }
    g_state = 1;
    return 0;
}

int sa2v_pmu_pending(void) { return g_msg[0] != 0; }

void sa2v_pmu_disp(int leave) {
    if (!sa2v_pmu || g_state < 0) return;
    if (g_state == 0 && (leave || start() < 0)) return;
    if (sceKernelGetThreadId() != g_thid) return;
    uint32_t v[NC];
    if (!leave) {
        if (g_depth++ == 0) { if (read_all(v) < 0) { fail_log(-2); return; } for (int i = 0; i < NC; i++) { g_rest_sum[i] += (uint32_t)(v[i] - g_last[i]) ; g_disp0[i] = v[i]; } }
    } else if (g_depth > 0 && --g_depth == 0) {
        if (read_all(v) < 0) { fail_log(-2); return; }
        for (int i = 0; i < NC; i++) { g_disp_sum[i] += (uint32_t)(v[i] - g_disp0[i]); g_last[i] = v[i]; }
    }
}

int sa2v_pmu_frame(unsigned now_s, char *buf, size_t cap) {
    if (g_msg[0]) { const int n = snprintf(buf, cap, "%s", g_msg); g_msg[0] = 0; return n < (int)cap ? n : (int)cap - 1; }
    if (!sa2v_pmu || g_state != 1 || sceKernelGetThreadId() != g_thid) return 0;
    uint32_t v[NC];
    if (read_all(v) < 0) { fail_log(-2); return 0; }
    for (int i = 0; i < NC; i++) { g_rest_sum[i] += (uint32_t)(v[i] - g_last[i]); g_last[i] = 0; }
    /* 2026-11-15: two DL freezes ~16 s after start with free-running counters (32-bit cycle count wraps every 8.6 s):
     * HYPOTHESIS = overflow handling. Zero all counters every frame so none can wrap. */
    for (int i = 0; i < NC; i++) if (scePerfArmPmonSetCounterValue(g_thid, (SceUInt32)i, 0) < 0) { fail_log(-3); return 0; }
    if (now_s < sa2v_pmu_from_s) { for (int i = 0; i < NC; i++) g_disp_sum[i] = g_rest_sum[i] = 0; g_frames = 0; g_logged_s = now_s; return 0; }
    g_frames++;
    if (now_s < g_logged_s + 10u || !g_frames) return 0;
    g_logged_s = now_s;
    const int set = sa2v_pmu < 1 ? 1 : sa2v_pmu > 3 ? 3 : sa2v_pmu;
    int n = snprintf(buf, cap, "PMU set %d frames %llu disp:", set, (unsigned long long)g_frames);
    for (int i = 0; i < NC && n < (int)cap; i++) n += snprintf(buf + n, cap - (size_t)n, " %s %llu", k_name[set - 1][i], (unsigned long long)(g_disp_sum[i] / g_frames));
    if (n < (int)cap) n += snprintf(buf + n, cap - (size_t)n, " | rest:");
    for (int i = 0; i < NC && n < (int)cap; i++) n += snprintf(buf + n, cap - (size_t)n, " %s %llu", k_name[set - 1][i], (unsigned long long)(g_rest_sum[i] / g_frames));
    if (n < (int)cap) n += snprintf(buf + n, cap - (size_t)n, " (per-frame means since pmu_from, counts on thread %d)", (int)g_thid);
    for (int i = 0; i < NC; i++) g_disp_sum[i] = g_rest_sum[i] = 0;
    g_frames = 0;
    return n < (int)cap ? n : (int)cap - 1;
}
#else   /* host: the probe does nothing */
int sa2v_pmu_pending(void) { return 0; }
void sa2v_pmu_disp(int leave) { (void)leave; }
int sa2v_pmu_frame(unsigned now_s, char *buf, size_t cap) { (void)now_s; (void)buf; (void)cap; return 0; }
#endif
