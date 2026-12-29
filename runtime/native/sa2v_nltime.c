/* sa2v_nltime.c: the land timer split (see sa2v_nltime.h). */
#include "sa2v_nltime.h"
#include <stdio.h>
#include <string.h>
#if defined(__arm__)
uint64_t sa2v_plat_mono_us(void);
uint64_t sa2v_nlt_now(void) { return sa2v_plat_mono_us() * 1000ull; }
#else
#include <time.h>
uint64_t sa2v_nlt_now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }
#endif
int sa2v_nl_time, sa2v_nlt_on;
uint64_t sa2v_nlt_sum[NLT_N], sa2v_nlt_cnt[NLT_N];
static uint32_t nlt_ctr, nlt_depth, nlt_fc = 0xFFFFFFFFu; static int nlt_frame_on; static uint64_t nlt_passes, nlt_frames, nlt_cal_ns = 0, nlt_cal_done;
void sa2v_nlt_pass_begin(uint32_t fc) {   /* fc = the game's frame counter [0x1A5578C]: all land passes of a sampled frame are timed (LandManager has two) */
    if (nlt_depth++ || sa2v_nl_time <= 0) return;
    if (fc != nlt_fc) { nlt_fc = fc; nlt_frame_on = ++nlt_ctr >= (uint32_t)sa2v_nl_time; if (nlt_frame_on) { nlt_ctr = 0; nlt_frames++; } }
    if (!nlt_frame_on) return;
    if (!nlt_cal_done) {   /* the cost of one begin/end pair as the hooks make it (two reads + an add) */
        uint64_t s = 0; enum { K = 64 };
        for (int i = 0; i < K; i++) { const uint64_t a = sa2v_nlt_now(); s += sa2v_nlt_now() - a; }
        nlt_cal_ns = s / K; nlt_cal_done = 1;
    }
    sa2v_nlt_on = 1; nlt_passes++;
}
void sa2v_nlt_pass_end(void) { if (nlt_depth && !--nlt_depth) sa2v_nlt_on = 0; }
int sa2v_nlt_line(char *b, int n) {
    if (!nlt_frames) return snprintf(b, (size_t)n, "NLT nl_time %d: no sampled land pass", sa2v_nl_time);
    double ms[NLT_N];   /* per sampled pass, timer cost removed (each section's own pairs; nested sections' pairs also inflate the outer ones) */
    const uint64_t sth = sa2v_nlt_cnt[NLT_ST8] + sa2v_nlt_cnt[NLT_ST10] + sa2v_nlt_cnt[NLT_ST259] + sa2v_nlt_cnt[NLT_STX];
    const uint64_t inner = sa2v_nlt_cnt[NLT_STATE] + sa2v_nlt_cnt[NLT_DRAW] + sa2v_nlt_cnt[NLT_FEDRAW] + sth;
    for (int k = 0; k < NLT_N; k++) {
        double t = (double)sa2v_nlt_sum[k] - (double)sa2v_nlt_cnt[k] * (double)nlt_cal_ns;
        if (k == NLT_PASS || k == NLT_MODEL) t -= (double)(inner + (k == NLT_PASS ? sa2v_nlt_cnt[NLT_MODEL] : 0)) * (double)nlt_cal_ns;
        if (k == NLT_DRAW) t -= (double)sa2v_nlt_cnt[NLT_FEDRAW] * (double)nlt_cal_ns;
        if (k == NLT_STATE) t -= (double)sth * (double)nlt_cal_ns;
        if (k == NLT_PASS) t -= (double)(sa2v_nlt_cnt[NLT_XFORM] + sa2v_nlt_cnt[NLT_LIGHT] + sa2v_nlt_cnt[NLT_CHAIN] + sa2v_nlt_cnt[NLT_FOG] + sa2v_nlt_cnt[NLT_CMATH] + sa2v_nlt_cnt[NLT_CCONST]) * (double)nlt_cal_ns;
        ms[k] = t / 1e6 / (double)nlt_frames;
    }
    const double np = (double)nlt_frames;
    int w = snprintf(b, (size_t)n, "NLT nl_time %d: sampled frames %llu (land passes %llu), timer pair %llu ns | ms per frame: land total %.3f = walk own %.3f (cull, per-entry guest code, "
                    "matrix chain) + model %.3f [state list %.3f, lookup %.3f, fe draw+record %.3f, model own %.3f] | per frame: models %.1f sets %.1f draws %.1f",
                    sa2v_nl_time, (unsigned long long)nlt_frames, (unsigned long long)nlt_passes, (unsigned long long)nlt_cal_ns, ms[NLT_PASS], ms[NLT_PASS] - ms[NLT_MODEL], ms[NLT_MODEL],
                    ms[NLT_STATE], ms[NLT_DRAW] - ms[NLT_FEDRAW], ms[NLT_FEDRAW], ms[NLT_MODEL] - ms[NLT_STATE] - ms[NLT_DRAW],
                    sa2v_nlt_cnt[NLT_MODEL] / np, sa2v_nlt_cnt[NLT_STATE] / np, sa2v_nlt_cnt[NLT_FEDRAW] / np);
    if (sth && w > 0 && w < n)
        w += snprintf(b + w, (size_t)(n - w), "\nNLT2 state list by type ms/frame: tex(8) %.3f matrices(10) %.3f lights/const(2,5,9) %.3f other %.3f (handlers %.1f/frame)",
                      ms[NLT_ST8], ms[NLT_ST10], ms[NLT_ST259], ms[NLT_STX], sth / np);
    if (sa2v_nlt_cnt[NLT_CHAIN] && w > 0 && w < n) {   /* the native walk's own split (nl_walk >= 1): the chain section contains MODEL */
        const double ch = (double)sa2v_nlt_sum[NLT_CHAIN] - (double)sa2v_nlt_cnt[NLT_CHAIN] * (double)nlt_cal_ns;
        const double cal = (double)nlt_cal_ns / 1e6 / np;
        /* old formula (eboot-nland3..5): did not remove the pairs of the state-handler timers nested in MODEL (sth) */
        const double own_old = (ch / 1e6 / np) - ms[NLT_MODEL] - (double)(sa2v_nlt_cnt[NLT_MODEL] + sa2v_nlt_cnt[NLT_STATE] + sa2v_nlt_cnt[NLT_DRAW] + sa2v_nlt_cnt[NLT_FEDRAW]) * cal;
        const double own = own_old - (double)(sth + sa2v_nlt_cnt[NLT_CMATH] + sa2v_nlt_cnt[NLT_CCONST]) * cal;
        w += snprintf(b + w, (size_t)(n - w), "\nNLT3 walk split ms/frame: xform %.3f lights %.3f matrix chain own %.3f fog %.3f (entries %.1f) [chain own by the old formula %.3f]",
                      ms[NLT_XFORM], ms[NLT_LIGHT], own, ms[NLT_FOG], sa2v_nlt_cnt[NLT_XFORM] / np, own_old);
        if (sa2v_nlt_cnt[NLT_CMATH] && w > 0 && w < n)
            w += snprintf(b + w, (size_t)(n - w), "\nNLT4 chain split ms/frame (nl_chain): math+memo %.3f consts %.3f rest (dispatch, prologue, cull, stores, 0x42BFF0) %.3f (chains %.1f/frame)",
                          ms[NLT_CMATH], ms[NLT_CCONST], own - ms[NLT_CMATH] - ms[NLT_CCONST], sa2v_nlt_cnt[NLT_CMATH] / np);
    }
    return w;
}
