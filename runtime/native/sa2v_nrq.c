/* sa2v_nrq.c: switches, counters and the report of the native render queue programme (sa2v_nrq.h, docs/NATIVE_RQ.md). */
#include <stdio.h>
#include <string.h>
#include "sa2v_nrq.h"
extern uint32_t sa2v_rq_up_n[16] __attribute__((weak));
extern volatile int sa2v_gt_rq_up __attribute__((weak));
extern uint32_t sa2v_rq_t[32] __attribute__((weak));
extern volatile int sa2v_rq_time __attribute__((weak));   /* sa2v_gfx_thread.c */

int sa2v_rq_const, sa2v_rq_up, sa2v_rq_stat;
uint32_t sa2v_rq_epoch = 1;
uint32_t sa2v_rq_n[RQN_COUNT];
#define NSITE 96
static sa2v_rq_site S[NSITE];
static uint32_t nsite;
static uint32_t last_dumped_epoch;

sa2v_rq_site *sa2v_rq_site_at(uint32_t key, uint32_t kind) {
    for (uint32_t i = 0; i < nsite; i++) if (S[i].key == key && S[i].kind == kind) return &S[i];
    if (nsite >= NSITE) return NULL;
    S[nsite].key = key; S[nsite].kind = kind;
    return &S[nsite++];
}
#if !defined(__arm__) && !defined(__vita__)
#include <stdlib.h>
__attribute__((constructor)) static void nrq_env(void) { const char *e = getenv("SA2V_RQ_CONST"); if (e) sa2v_rq_const = atoi(e); }   /* host: run.cfg rq_const= (the Vita build's default is 3) */
#endif
void sa2v_nrq_set(int const_bits, int up_bits) {
    if (const_bits != sa2v_rq_const || up_bits != sa2v_rq_up) sa2v_rq_epoch++;
    sa2v_rq_const = const_bits; sa2v_rq_up = up_bits;
}
void sa2v_nrq_dump(void (*out)(const char *)) {
    if (!sa2v_rq_const && !sa2v_rq_up && !sa2v_rq_stat) return;
    char b[640]; const uint32_t *n = sa2v_rq_n;
    snprintf(b, sizeof b, "RQ mode const %d up %d stat %d epoch %u | const_same calls %u same %u | memo 4241E0 hit %u miss %u bad %u, 41F4E0 hit %u miss %u bad %u, dlo flushes %u matrix-cache hit %u miss %u, uploads skipped %u bad %u | dlo (stat) all-12-regs-unchanged %u same-matrix-as-last %u | up draws %u once %u copy2 %u bytes %u/%u bad %u",
             sa2v_rq_const, sa2v_rq_up, sa2v_rq_stat, sa2v_rq_epoch, n[RQN_CS_CALLS], n[RQN_CS_SAME], n[RQN_M4_HIT], n[RQN_M4_MISS], n[RQN_M4_BAD],
             n[RQN_MA_HIT], n[RQN_MA_MISS], n[RQN_MA_BAD], n[RQN_DL_CALLS], n[RQN_DL_HIT], n[RQN_DL_MISS], n[RQN_DL_SKIP], n[RQN_DL_BAD], n[RQN_DL_NOOP], n[RQN_DL_SAMEM],
             n[RQN_UP_CALLS], n[RQN_UP_ONCE], n[RQN_UP_COPY2], n[RQN_UP_BYTES], n[RQN_UP_BYTES2], n[RQN_UP_BAD]);
    out(b);
    if (&sa2v_rq_up_n) {
        const uint32_t *u = sa2v_rq_up_n;
        snprintf(b, sizeof b, "RQUP totals: inline UP draws %u (producer copied %u KB into the command ring) | deferred-fill draws %u (job wrote %u KB vertices, producer copied %u KB indices) | GXM backend UP draws %u, copied %u KB into the UP ring (scanned %u index elements), %u placed draws %u KB",
                 (unsigned)u[0], (unsigned)(u[1] >> 10), (unsigned)u[2], (unsigned)(u[3] >> 10), (unsigned)(u[4] >> 10), (unsigned)u[5], (unsigned)(u[6] >> 10), (unsigned)u[7], (unsigned)u[8], (unsigned)(u[9] >> 10));
        out(b);
        if (sa2v_rq_up || u[8] || u[15])
            snprintf(b, sizeof b, "RQUP placed: mode %d boot %d | producer placed %u KB (fills %u) | refused-not-in-slice %u | fallbacks: region full %u, lifetime guard %u | verify mismatches %u",
                     (&sa2v_gt_rq_up) ? (int)sa2v_gt_rq_up : -1, sa2v_rq_up, (unsigned)(u[15] >> 10), (unsigned)u[14], (unsigned)u[10], (unsigned)u[11], (unsigned)u[12], (unsigned)u[13]),
            out(b);
    }
    if (!sa2v_rq_stat) return;
    /* the busiest sites first (selection by calls, 12 lines at most): key = guest return address of the upload, kind 0 VS / 1 PS */
    uint8_t done[NSITE]; memset(done, 0, sizeof done);
    for (int k = 0; k < 14; k++) {
        int bi = -1; uint32_t bc = 0;
        for (uint32_t i = 0; i < nsite; i++) if (!done[i] && S[i].calls > bc) { bc = S[i].calls; bi = (int)i; }
        if (bi < 0) break;
        done[bi] = 1; const sa2v_rq_site *s = &S[bi];
        snprintf(b, sizeof b, "RQCONST site %06x %s calls %u regs %u skipped %u (%.1f%%) passed %u of them repeat %u (%.1f%% of passed)",
                 (unsigned)s->key, s->kind ? "PS" : "VS", (unsigned)s->calls, (unsigned)s->regs, (unsigned)s->skip,
                 s->calls ? 100.0 * s->skip / s->calls : 0.0, (unsigned)s->pass, (unsigned)s->repeat, s->pass ? 100.0 * s->repeat / s->pass : 0.0);
        out(b);
    }
    (void)last_dumped_epoch;
}

/* RQTIME line (rq_time=1): cumulative per-core microsecond sums, printed at every rq_up / rq_const switch (mode = the mode that was active since the previous line)
 * and at exit; tools/rq/rqtime_report.py differences consecutive lines per mode and normalises per Present. Field meaning: sa2v_gfx_thread.c (sa2v_rq_t). */
void sa2v_nrq_dump_time(void (*out)(const char *)) {
    if (!&sa2v_rq_t || !&sa2v_rq_time || !sa2v_rq_time) return;
    const uint32_t *t = sa2v_rq_t; char b[640];
    snprintf(b, sizeof b, "RQTIME mode up %d const %d pres %u clk %u | pIC %u %u %u pIP %u %u %u pFC %u %u pFP %u %u | wUP %u %u wUF %u %u %u wUO %u %u %u wPR %u %u wOT %u idle %u %u | gCP %u %u gPL %u %u",
             (&sa2v_gt_rq_up) ? (int)sa2v_gt_rq_up : -1, sa2v_rq_const, t[27], t[28], t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8], t[9], t[10], t[11], t[12], t[13], t[14],
             t[15], t[16], t[17], t[18], t[19], t[20], t[21], t[22], t[23], t[24], t[25], t[26]);
    out(b);
}
