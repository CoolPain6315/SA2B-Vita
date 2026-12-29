/* sa2v_nchao.inc: the native Chao pose engine (run.cfg ne_chao=, live ab_live=ne_chao=a/b; docs/NATIVE_CHAO.md). Included by sa2v_chaowalk.c after sa2v_chaowalk2.inc.
 *
 * Replaces the pose root 0x56FC20 (as chao_walker=5 does) but evaluates it as a native engine rather than an exact transliteration:
 *  - no per-node FP-exception / finite checks, no denormal-exact retry (the Vita runs flush-to-zero; the display-only jiggle state flushes to 0 instead of
 *    crawling through the denormal range, which is where walk2's retries - 30 us/call, growing late in a session - came from);
 *  - the per-vertex spring loop is the NEON SoA kernel of sa2v_nchao_kernel.h (4 vertices per iteration, direct stores into the guest vertex arrays; no staging
 *    buffers, no second copy pass);
 *  - optional: the dead scratch writes 0x1DBD920 / 0x1DBD960 (48 + 12 n bytes per vertex node; written and read only inside the same node, NG_CHAO.md) are skipped;
 *  - optional: the vertex (jiggle) stage runs once per drawn frame instead of once per tick: on every tick of a frame except the last the vertex-block nodes get
 *    their normal matrix / joint evaluation (AI-visible joint positions, motion cursors, D+0x5C0.. outputs unchanged) but skip the spring loop, the inverse and the
 *    C matrix update (the next full stage blends from the matrix of the last full stage, so the jiggle input is the whole frame's motion). Visual only; same
 *    rule and tick counters as relax_deform ([0x1DEB50C] ticks this frame, [0x1DEB510] tick index).
 * What stays in the game: the motion state machine (which motion plays, the cursors in D, the keyframe tables), the Chao AI, the display. What stays exact: the node
 * evaluation (node_fast2: keyframe sampling, blend, matrix build, joint outputs) - the same float arithmetic as chao_walker=5; any node the fast path declines (V1
 * nodes, huge keyframe counts, stack overrun, address overlaps) runs the original 0x56F5C0 for that node, as before.
 * Switches (sa2v_ne_chao bits): 1 engine, 2 vertex stage once per frame (approximate), 4 verify (engine first, memory restored, original runs and is kept, windows
 * compared as floats: max abs / rel error), 8 skip dead scratch writes, 16 scalar loop (no NEON), 32 NEON-vs-scalar self-check inside the engine.
 * Counters: NECHAO line (sa2v_nchao_line). */
#ifndef NCHAO_INC
#define NCHAO_INC
#include <math.h>
#include "sa2v_nchao_kernel.h"
#if defined(__arm__)
#include "sa2v_plat.h"
#else
#include <stdlib.h>
#endif

/* neon11/16: async Core 1 worker for full Chao jiggle stage (inv3x4 + 2x m_mul + nck_run, ~1.2 ms/frame offloaded off Core 0!).
 * Runs only on Vita (__arm__) when production ne_chao flags are active (flags & 8, no verify/self-check/scalar/timing).
 * Synced before any Chao draws (sub_53fcf0 / sub_540b60), before guest heap frees, or if the same Chao D repeats. */
volatile uint32_t sa2v_nchao_inflight;
#if defined(__arm__)
#define NCK_QSIZE 256u
typedef struct {
    u8 *g;
    uint32_t Aa, Wa, Pa, Sa, n, has_C, cond;
    float M[12], Cold[12], Kc[12];
} nck_job_t;
static nck_job_t nck_q[NCK_QSIZE];
static volatile uint32_t nck_head, nck_tail, nck_sleeping;
static int nck_up;
static sa2v_plat_sem nck_wsem, nck_rsem;
static uint32_t nck_seen_D[24];
static uint32_t nck_seen_n;
/* thread-safe 3x4 inverse (exact copy of inv3x4 without touching S2 counters) */
static void nck_inv3x4(const u8 *g, const float *m, float *out) {
    float a[16];
    a[0] = m[0]; a[4] = m[1]; a[8]  = m[2];  a[12] = m[3];
    a[1] = m[4]; a[5] = m[5]; a[9]  = m[6];  a[13] = m[7];
    a[2] = m[8]; a[6] = m[9]; a[10] = m[10]; a[14] = m[11];
    a[3] = 0.0f; a[7] = 0.0f; a[11] = 0.0f;  a[15] = 1.0f;
    float det, adj[12];
    const float one = 1.0f;
    INV4_GEN_BODY(a, one, det, adj);
    const uint32_t tb = fbits(det) & 0x7FFFFFFFu;
    if (tb > K2.epsb) {
        const float inv = one / det;
        for (int k = 0; k < 12; k++) out[k] = adj[k] * inv;
    } else {
        static const uint8_t ord[12] = { 0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14 };
        for (int k = 0; k < 12; k++) { const uint32_t u = cpf(R32(g, 0x1AF1A50u + 4u * (uint32_t)ord[k])); memcpy(out + k, &u, 4); }
    }
}
static void nck_worker(void *arg) {
    (void)arg;
    sa2v_plat_set_affinity(2u);   /* Core 1 (65% idle in Neutral Garden!) */
    sa2v_plat_set_prio(158);
    sa2v_plat_sem_post(&nck_rsem);
    for (;;) {
        uint32_t t = __atomic_load_n(&nck_tail, __ATOMIC_RELAXED);
        uint32_t h = __atomic_load_n(&nck_head, __ATOMIC_ACQUIRE);
        if (t == h) {
            /* neon20: spin briefly before sleeping so consecutive Chao jiggle nodes avoid ~80 sceKernelSignalSema syscalls/frame on Core 0 */
            int woke = 0;
            for (unsigned sp = 0; sp < 400u; sp++) {
                __asm__ volatile("yield" ::: "memory");
                if (__atomic_load_n(&nck_head, __ATOMIC_ACQUIRE) != t) { woke = 1; break; }
            }
            if (woke) continue;
            __atomic_store_n(&nck_sleeping, 1u, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&nck_head, __ATOMIC_SEQ_CST) != t) {
                __atomic_store_n(&nck_sleeping, 0u, __ATOMIC_RELAXED);
                continue;
            }
            sa2v_plat_sem_wait_us(&nck_wsem, 100000);
            __atomic_store_n(&nck_sleeping, 0u, __ATOMIC_RELAXED);
            continue;
        }
        while (t != h) {
            const nck_job_t *j = &nck_q[t & (NCK_QSIZE - 1u)];
            float Cz[12], inv[12], s1[12], T1[12];
            memcpy(Cz, j->Cold, 48);
            Cz[3] = 0.0f; Cz[7] = 0.0f; Cz[11] = 0.0f;
            if (j->has_C) {
                nck_inv3x4(j->g, Cz, inv);
                m_mul(j->Kc, inv, T1);
            } else {
                m_mul(j->Kc, j->Kc, T1);
            }
            for (int i = 0; i < 12; i++) s1[i] = j->M[i] - j->Cold[i];
            nck_t k;
            m_mul(T1, s1, k.A);
            k.cA = K2.cA; k.cB = K2.cB; k.cond = (int)j->cond;
            nck_run(j->g, j->Aa, j->Wa, j->Pa, j->Sa, j->n, &k, 0, 1);
            t++;
            __atomic_store_n(&nck_tail, t, __ATOMIC_RELEASE);
            h = __atomic_load_n(&nck_head, __ATOMIC_ACQUIRE);
        }
    }
}
static void nck_ensure(void) {
    if (__builtin_expect(nck_up != 0, 1)) return;
    if (sa2v_plat_sem_init(&nck_wsem) || sa2v_plat_sem_init(&nck_rsem)) { nck_up = -1; return; }
    if (sa2v_plat_thread_create(nck_worker, NULL, 32u << 10, "sa2v_nchao")) { nck_up = -1; return; }
    sa2v_plat_sem_wait(&nck_rsem);
    nck_up = 1;
}
void sa2v_nchao_sync(void) {
    if (!__atomic_load_n(&sa2v_nchao_inflight, __ATOMIC_RELAXED)) return;
    const uint32_t h = __atomic_load_n(&nck_head, __ATOMIC_RELAXED);
    if (__atomic_load_n(&nck_sleeping, __ATOMIC_RELAXED) && __atomic_exchange_n(&nck_sleeping, 0u, __ATOMIC_SEQ_CST))
        sa2v_plat_sem_post(&nck_wsem);
    while (__atomic_load_n(&nck_tail, __ATOMIC_ACQUIRE) != h) {
        __asm__ volatile("yield" ::: "memory");
    }
    nck_seen_n = 0;
    __atomic_store_n(&sa2v_nchao_inflight, 0u, __ATOMIC_RELEASE);
}
static int nck_enqueue_full(u8 *g, uint32_t Aa, uint32_t Wa, uint32_t Pa, uint32_t Sa, uint32_t n, uint32_t has_C, uint32_t cond,
                            const float M[12], const float Cold[12], const float Kc[12]) {
    nck_ensure();
    if (nck_up <= 0) return 0;
    const uint32_t h = __atomic_load_n(&nck_head, __ATOMIC_RELAXED);
    if (h - __atomic_load_n(&nck_tail, __ATOMIC_ACQUIRE) >= NCK_QSIZE - 1u) sa2v_nchao_sync();
    nck_job_t *j = &nck_q[h & (NCK_QSIZE - 1u)];
    j->g = g; j->Aa = Aa; j->Wa = Wa; j->Pa = Pa; j->Sa = Sa; j->n = n; j->has_C = has_C; j->cond = cond;
    memcpy(j->M, M, 48); memcpy(j->Cold, Cold, 48); memcpy(j->Kc, Kc, 48);
    __atomic_store_n(&sa2v_nchao_inflight, 1u, __ATOMIC_RELAXED);
    __atomic_store_n(&nck_head, h + 1u, __ATOMIC_RELEASE);
    if (__atomic_load_n(&nck_sleeping, __ATOMIC_SEQ_CST) && __atomic_exchange_n(&nck_sleeping, 0u, __ATOMIC_SEQ_CST))
        sa2v_plat_sem_post(&nck_wsem);
    return 1;
}
#else
void sa2v_nchao_sync(void) { }
#endif

int sa2v_ne_chao;
extern uint64_t sa2v_relax_nframes(void) __attribute__((weak));
static struct {
    uint64_t calls, native, declined, exact_nodes, nodes, vrun, vskip, verts, t_ns, last_tick_calls, tickn[8];
    uint64_t v_calls, v_bad, v_words, v_diff, v_tiny, sc_calls, sc_words, sc_bad, scratch_skipped;
    double maxabs, maxrel;
    /* flag 64 stage timers (us accumulated with the clock cost subtracted at print time): per call total, vertex prep, kernel, rest of the vertex commit; clock reads counted */
    uint64_t tm_calls, tm_total, tm_vprep, tm_kern, tm_vcommit, tm_vnodes, tm_reads;
    /* flag 128 far / off-view skip */
    uint64_t fs_seen, fs_off, fs_far, fs_skipped, fs_posed_far;
} NC;
int sa2v_ne_chao_n = 3;      /* run.cfg ne_chao_n: an off-view / far Chao is posed on the last tick of 1 frame in N (flag 128) */
int sa2v_ne_chao_far;        /* run.cfg ne_chao_far: units; 0 = no distance test (off-view only) */
static double nc_clk_ns;

typedef struct { uint32_t n, Aa, Wa, Pa, Sa, C, cond; float s1[12], top2[12], inv[12]; } NCV;

/* the vertex stage's matrix part (vertex_stage2 up to the loop), no guest write; 0 = decline (the node then runs the exact path) */
static int nc_vprep(WK *w, uint32_t node, const float *M, uint32_t slot, NCV *v) {
    const u8 *g = w->g;
    if (slot + 0x60u > w->hi) return 0;
    const uint32_t mdl = R32(g, node + 4), n = R32(g, mdl + 0x24), C = R32(g, node + 0xC4);
    if (n > VNMAX) return 0;
    const uint32_t Aa = R32(g, mdl + 0x28), Pa = R32(g, mdl + 0x2C), Sa = R32(g, mdl + 0x30), Wa = R32(g, mdl + 0x34);
    if (!vstruct_ok(w, node, slot, n, Aa, Wa, Pa, Sa, C)) return 0;
    v->n = n; v->Aa = Aa; v->Wa = Wa; v->Pa = Pa; v->Sa = Sa; v->C = C;
    float Cz[12], Cold[12], T1[12], Kc[12];
    if (C) for (int i = 0; i < 12; i++) Cold[i] = RF(g, C + 4u * (uint32_t)i);
    else memcpy(Cold, M, 48);
    memcpy(Cz, Cold, 48);
    Cz[3] = 0.0f; Cz[7] = 0.0f; Cz[11] = 0.0f;
    inv3x4(g, Cz, v->inv);
    for (int i = 0; i < 12; i++) Kc[i] = RF(g, 0x25F02A0u + 4u * (uint32_t)i);
    for (int i = 0; i < 12; i++) v->s1[i] = M[i] - Cold[i];
    if (C) m_mul(Kc, v->inv, T1); else m_mul(Kc, Kc, T1);
    m_mul(T1, v->s1, v->top2);
    const uint32_t idx = (uint32_t)((int32_t)(int16_t)w->ord - 0x12);
    v->cond = (idx > 4u || idx == 2u);
    return 1;
}

static u8 nc_sc_a[24u * VNMAX], nc_sc_w[24u * VNMAX], nc_sc_ra[24u * VNMAX], nc_sc_rw[24u * VNMAX];
static void nc_vcommit(WK *w, const NCV *v, const float *M, uint32_t slot, unsigned flags) {
    u8 *g = w->g;
    const int tm = (flags & 64u) != 0; const uint64_t tc0 = tm ? w_now() : 0;
    nck_t k; memcpy(k.A, v->top2, 48); k.cA = K2.cA; k.cB = K2.cB; k.cond = (int)v->cond;
    u8 *pts = 0;
    if (flags & 8u) NC.scratch_skipped++;
    else { memcpy(g + 0x1DBD920u, v->s1, 48); pts = g + 0x1DBD960u; }
    if (v->C) { memcpy(g + v->C, M, 48); memcpy(g + slot + 0x30u, M, 48); } else memcpy(g + slot + 0x30u, v->inv, 48);
    memcpy(g + slot + 0x60u, v->top2, 48);
    if (flags & 32u) {   /* NEON vs scalar self-check: scalar into the live arrays first (result kept aside), then restore and run the NEON path */
        const uint32_t nb = 24u * v->n;
        memcpy(nc_sc_a, g + v->Aa, nb); memcpy(nc_sc_w, g + v->Wa, nb);
        nck_run(g, v->Aa, v->Wa, v->Pa, v->Sa, v->n, &k, pts, 0);
        memcpy(nc_sc_ra, g + v->Aa, nb); memcpy(nc_sc_rw, g + v->Wa, nb);
        memcpy(g + v->Aa, nc_sc_a, nb); memcpy(g + v->Wa, nc_sc_w, nb);
        nck_run(g, v->Aa, v->Wa, v->Pa, v->Sa, v->n, &k, pts, 1);
        NC.sc_calls++;
        for (uint32_t i = 0; i < nb; i += 4) {
            uint32_t a, b; memcpy(&a, nc_sc_ra + i, 4); memcpy(&b, g + v->Aa + i, 4); NC.sc_words++;
            if (a != b) { float fa, fb; memcpy(&fa, &a, 4); memcpy(&fb, &b, 4); if (!((fa < 1e-30f && fa > -1e-30f) && (fb < 1e-30f && fb > -1e-30f))) NC.sc_bad++; }
            memcpy(&a, nc_sc_rw + i, 4); memcpy(&b, g + v->Wa + i, 4); NC.sc_words++;
            if (a != b) { float fa, fb; memcpy(&fa, &a, 4); memcpy(&fb, &b, 4); if (!((fa < 1e-30f && fa > -1e-30f) && (fb < 1e-30f && fb > -1e-30f))) NC.sc_bad++; }
        }
    } else if (tm) {
        const uint64_t t1 = w_now();
        nck_run(g, v->Aa, v->Wa, v->Pa, v->Sa, v->n, &k, pts, !(flags & 16u));
        const uint64_t t2 = w_now();
        NC.tm_kern += t2 - t1; NC.tm_vcommit += t1 - tc0; NC.tm_reads += 3;
    } else {
        nck_run(g, v->Aa, v->Wa, v->Pa, v->Sa, v->n, &k, pts, !(flags & 16u));
    }
    NC.vrun++; NC.verts += v->n;
}
#if defined(__arm__)
static int nc_vprep_async(WK *w, uint32_t node, const float *M, uint32_t slot, NCV *v) {
    const u8 *g = w->g;
    if (slot + 0x60u > w->hi) return 0;
    const uint32_t mdl = R32(g, node + 4), n = R32(g, mdl + 0x24), C = R32(g, node + 0xC4);
    if (n > VNMAX) return 0;
    const uint32_t Aa = R32(g, mdl + 0x28), Pa = R32(g, mdl + 0x2C), Sa = R32(g, mdl + 0x30), Wa = R32(g, mdl + 0x34);
    if (!vstruct_ok(w, node, slot, n, Aa, Wa, Pa, Sa, C)) return 0;
    v->n = n; v->Aa = Aa; v->Wa = Wa; v->Pa = Pa; v->Sa = Sa; v->C = C;
    if (C) memcpy(v->s1, g + C, 48); else memcpy(v->s1, M, 48);   /* Cold */
    memcpy(v->top2, g + 0x25F02A0u, 48);                          /* Kc */
    const uint32_t idx = (uint32_t)((int32_t)(int16_t)w->ord - 0x12);
    v->cond = (idx > 4u || idx == 2u);
    return 1;
}
#endif

static void walk_nc(WK *w, uint32_t node, const float *P, uint32_t pslot, unsigned flags, int gate) {
    u8 *g = w->g;
    float M[12], M2[12]; wrec wl[WL_MAX];
    while (node) {
        const uint32_t slot = pslot + 0x30u, sv_a = w->curA, sv_b = w->curB;
        uint32_t nwl = 0; int useM2 = 0, vtx = 0, st; float chk = 0.0f; int dovtx = 0;
        NCV vv;
        {   /* start the next node's struct and its motion-key lines coming (as walk2 does) */
            const uint32_t nx = R32(g, node + 0x2C), nn = nx ? nx : R32(g, node + 0x30);
            { const uint32_t ta = w->curA + 0x10u; __builtin_prefetch(g + R32(g, ta)); __builtin_prefetch(g + R32(g, ta + 4)); if (w->curB) { const uint32_t tb2 = w->curB + 0x10u; __builtin_prefetch(g + R32(g, tb2)); __builtin_prefetch(g + R32(g, tb2 + 4)); } }
            if (nn) { const u8 *q = g + nn; __builtin_prefetch(q); __builtin_prefetch(q + 0x20); __builtin_prefetch(q + 0x40); __builtin_prefetch(q + 0x80); __builtin_prefetch(q + 0xA0); __builtin_prefetch(q + 0xC0); }
        }
        if (slot + 0x30u > w->hi) st = ST_DECLINE;
        else {
            st = node_fast2(w, node, P, M, &nwl, wl, M2, &useM2, &chk, &vtx);
            if (st == ST_OK && vtx) {
                if (gate) NC.vskip++;
                else {
#if defined(__arm__)
                    if ((flags & 8u) && !(flags & (4u | 16u | 32u | 64u))) {
                        if (nc_vprep_async(w, node, M, slot, &vv)) dovtx = 2; else st = ST_DECLINE;
                    } else
#endif
                    {
                        const uint64_t tp0 = (flags & 64u) ? w_now() : 0;
                        if (nc_vprep(w, node, M, slot, &vv)) dovtx = 1; else st = ST_DECLINE;
                        if (flags & 64u) { NC.tm_vprep += w_now() - tp0; NC.tm_vnodes++; NC.tm_reads += 2; }
                    }
                }
            }
        }
        if (st == ST_OK) {
            if (!((flags & 8u) && !(flags & 4u))) {
                memcpy(g + slot, M, 48);
                if (useM2) memcpy(g + slot + 0x30u, M2, 48);
            }
            for (uint32_t i = 0; i < nwl; i++) W32(g, wl[i].a, wl[i].v);
#if defined(__arm__)
            if (dovtx == 2) {
                if (vv.C) memcpy(g + vv.C, M, 48);
                if (!nck_enqueue_full(g, vv.Aa, vv.Wa, vv.Pa, vv.Sa, vv.n, vv.C != 0u, vv.cond, M, vv.s1, vv.top2)) {
                    float Cz[12], inv[12], s1[12], T1[12];
                    memcpy(Cz, vv.s1, 48); Cz[3] = 0.0f; Cz[7] = 0.0f; Cz[11] = 0.0f;
                    if (vv.C) { nck_inv3x4(g, Cz, inv); m_mul(vv.top2, inv, T1); } else m_mul(vv.top2, vv.top2, T1);
                    for (int i = 0; i < 12; i++) s1[i] = M[i] - vv.s1[i];
                    nck_t k; m_mul(T1, s1, k.A); k.cA = K2.cA; k.cB = K2.cB; k.cond = (int)vv.cond;
                    nck_run(g, vv.Aa, vv.Wa, vv.Pa, vv.Sa, vv.n, &k, 0, 1);
                }
                NC.scratch_skipped++; NC.vrun++; NC.verts += vv.n;
            } else
#endif
            if (dovtx) nc_vcommit(w, &vv, M, slot, flags);
            w->ord++;
            NC.nodes++;
        } else {
#if defined(__arm__)
            if (sa2v_nchao_inflight) sa2v_nchao_sync();
#endif
            if ((flags & 8u) && !(flags & 4u)) memcpy(g + pslot, P, 48);
            w->curA = sv_a; w->curB = sv_b;
            exact_node(w, node, pslot);
            memcpy(M, g + slot, 48);
            NC.exact_nodes++;
        }
        const uint32_t ch = R32(g, node + 0x2C);
        if (ch) walk_nc(w, ch, M, slot, flags, gate);
        node = R32(g, node + 0x30);
    }
}

/* the engine proper (walker_run2's setup without the FP checks); 1 = handled (memory written, ESP popped), 0 = declined before any write */
static int nc_run(void *state, u8 *g, uint32_t esp0, uint32_t task, uint32_t D, uint32_t root, uint32_t msp, uint32_t hi, unsigned flags, int gate) {
#if defined(__arm__)
    if (!gate && (flags & 8u) && !(flags & (4u | 16u | 32u | 64u))) {
        if (sa2v_nchao_inflight) {
            int dup = (nck_seen_n >= 24u);
            for (uint32_t i = 0; i < nck_seen_n && !dup; i++) if (nck_seen_D[i] == D) dup = 1;
            if (dup) sa2v_nchao_sync();
        } else nck_seen_n = 0u;
        nck_seen_D[nck_seen_n++] = D;
    }
#endif
    u8 *s = (u8 *)state;
    float M0[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    m_translate(M0, RF(g, D + 0x14), RF(g, D + 0x18), RF(g, D + 0x1C));
    const int32_t rot = (int32_t)R32(g, D + 0xC);
    if (rot) m_roty(g, M0, rot);
    {
        const uint32_t tab = R32(g, D + 0xD8);
        W32(g, G_AC, cpf(R32(g, D + 0xC8)));
        W32(g, G_A8, R32(g, tab)); W32(g, G_B0, R32(g, tab + 4));
        const uint32_t e = D + 0xAC;
        if (g[e] & 2u) {
            const uint32_t t2 = R32(g, e + 0x44);
            W32(g, G_B8, cpf(R32(g, e + 0x34)));
            W32(g, G_B4, R32(g, t2)); W32(g, G_BC, R32(g, t2 + 4));
            W32(g, G_C0, cpf(R32(g, e + 0x14)));
        } else W32(g, G_B4, 0);
    }
    gc_wr16(g + G_ORD, 0);
    const uint32_t slot0 = msp + 0x30u;
    memcpy(g + slot0, M0, 48);
    WK w; w.g = g; w.state = state; w.esp0 = esp0; w.task = task; w.D = D; w.hi = hi; w.rec = 0; w.ord = 0; w.curA = R32(g, G_A8); w.curB = R32(g, G_B4);
    g_nc_relax = 1;
    walk_nc(&w, root, M0, slot0, flags, gate);
    g_nc_relax = 0;
    W32(g, G_A8, w.curA); W32(g, G_C4, w.curA); W32(g, G_B4, w.curB);
    gc_wr16(g + G_ORD, (uint16_t)w.ord);
    W32(g, G_MSP, msp);
    gc_wr32(s + GC_ESP, esp0 + 4u);
    fpc_clear();   /* the next native's own check starts clean */
    return 1;
}

/* verify: engine first on the pre-state, memory restored, the original runs and is kept; windows compared as floats */
static int nc_is_float_window(const char *nm) { return !strncmp(nm, "varr", 4) || !strcmp(nm, "matstack") || !strcmp(nm, "c4mat"); }
static void *nc_verify(void *state, uint32_t pc, void *memory, void *(*real)(void *, uint32_t, void *), unsigned flags) {
    sa2v_nchao_sync();
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = gc_rd32(s + GC_ESP);
    uint32_t task, D, root, msp, hi;
    if (!entry_ok(s, g, esp0, &task, &D, &root, &msp, &hi) || !k2_init(g)) { NC.declined++; return real(state, pc, memory); }
    collect_windows2(g, task, D, msp);
    static u8 stk_pre[0x800]; static const int rr[] = { GC_EAX, GC_ECX, GC_EDX, GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP };
    uint32_t regs0[8]; for (int i = 0; i < 8; i++) regs0[i] = gc_rd32(s + rr[i]);
    if (!snap_take(g, snap_pre)) { NC.declined++; return real(state, pc, memory); }
    memcpy(stk_pre, g + esp0 - 0x7F0u, 0x800);
    if (!nc_run(state, g, esp0, task, D, root, msp, hi, flags & ~2u, 0)) { NC.declined++; return real(state, pc, memory); }
    NC.native++;
    snap_take(g, snap_w);
    snap_put(g, snap_pre); memcpy(g + esp0 - 0x7F0u, stk_pre, 0x800);
    for (int i = 0; i < 8; i++) gc_wr32(s + rr[i], regs0[i]);
    void *r = real(state, pc, memory);
    snap_take(g, snap_x);
    int bad = 0; uint32_t o = 0;
    NC.v_calls++;
    for (unsigned i = 0; i < nwins; i++) {
        const int skip = (flags & 8u) && !strcmp(wins[i].nm, "scratch");
        if (!skip) {
            const int fw = nc_is_float_window(wins[i].nm);
            for (uint32_t k = 0; k + 4u <= wins[i].n; k += 4) {
                uint32_t a, b; memcpy(&a, snap_w + o + k, 4); memcpy(&b, snap_x + o + k, 4);
                NC.v_words++;
                if (a == b) continue;
                NC.v_diff++;
                float fa, fb; memcpy(&fa, &a, 4); memcpy(&fb, &b, 4);
                const int ea = (int)((a >> 23) & 255u), eb = (int)((b >> 23) & 255u);
                int ok = 0;
                if (ea == 255 || eb == 255) ok = 0;
                else if ((ea == 0 && eb < 0x20) || (eb == 0 && ea < 0x20) || (ea < 0x20 && eb < 0x20 && fw)) { NC.v_tiny++; ok = 1; if (!fw) { static unsigned sh; if (sh++ < 10) WLOG("NECHAOTINY window %s %08x+%x: engine %08x original %08x (an int differing in a mixed window would hide here: check)", wins[i].nm, wins[i].a, k, a, b); } }   /* flush-to-zero vs denormal / underflow: both ~0 */
                else if (ea != 0 && eb != 0) {
                    const double d = (double)fa - (double)fb, ad = d < 0 ? -d : d, m = (double)(fa < 0 ? -fa : fa) > (double)(fb < 0 ? -fb : fb) ? (double)(fa < 0 ? -fa : fa) : (double)(fb < 0 ? -fb : fb);
                    const double rel = m > 0 ? ad / m : 0.0;
                    if (ad > NC.maxabs) NC.maxabs = ad;
                    if (rel > NC.maxrel) NC.maxrel = rel;
                    ok = rel < 1e-3 || ad < 1e-5;
                }
                if (!ok) {
                    bad = 1;
                    static unsigned shown; if (shown++ < 30) { uint32_t vp; memcpy(&vp, snap_pre + o + k, 4); WLOG("NECHAOMIS #%u window %s %08x+%x: engine %08x original %08x (before %08x) task %08x", shown, wins[i].nm, wins[i].a, k, a, b, vp, task); }
                }
            }
        }
        o += wins[i].n;
    }
    int regbad = 0;
    for (int i = 3; i < 8; i++) if (regs0[i] != gc_rd32(s + rr[i]) && i != 7) regbad = 1;
    (void)regbad;
    if (bad) NC.v_bad++;
    return r;
}

/* flag 64: clock cost (back-to-back reads) and a hot micro benchmark of the spring kernel on a synthetic 351-vertex model (NEON against the scalar loop; the Vita main thread runs with FZ=0,
 * so the scalar VFP path pays for denormals in a decaying spring where NEON, always flush-to-zero, does not: the bench keeps the data in the normal range, the garden's does not) */
static void nc_calibrate_bench(void) {
    static int done;
    if (done) return;
    done = 1;
    { const uint64_t t0 = w_now(); for (int i = 0; i < 4096; i++) (void)w_now(); nc_clk_ns = (double)(w_now() - t0) / 4097.0; }
    enum { N = 351 };
    static u8 buf[(24 + 24 + 12 + 12) * N + 64];
    const uint32_t Aa = 0, Wa = 24u * N, Pa = 48u * N, Sa = 60u * N;
    nck_t k; for (int i = 0; i < 12; i++) k.A[i] = (i == 0 || i == 5 || i == 10) ? 1.0f : 0.01f * (float)i;
    k.cA = 0.25f; k.cB = -0.25f; k.cond = 1;
    double us[2] = { 0, 0 };
    for (int mode = 0; mode < 2; mode++) {
        uint32_t seed = 12345u;
        for (uint32_t i = 0; i < N; i++) {
            float *c = (float *)(buf + Aa + 24u * i), *w = (float *)(buf + Wa + 24u * i), *p = (float *)(buf + Pa + 12u * i), *t = (float *)(buf + Sa + 12u * i);
            for (int j = 0; j < 6; j++) { seed = seed * 1664525u + 1013904223u; c[j] = (float)(int32_t)(seed >> 8) / 16777216.0f * 0.1f; seed = seed * 1664525u + 1013904223u; w[j] = (float)(int32_t)(seed >> 8) / 16777216.0f * 0.1f; }
            w[3] = 0.2f; w[4] = 0.1f; w[5] = 0.95f;
            for (int j = 0; j < 3; j++) { seed = seed * 1664525u + 1013904223u; p[j] = (float)(int32_t)(seed >> 8) / 16777216.0f; t[j] = 0.0f; }
        }
        for (int i = 0; i < 20; i++) nck_run(buf, Aa, Wa, Pa, Sa, N, &k, 0, mode == 0);
        const uint64_t t0 = w_now();
        for (int i = 0; i < 200; i++) nck_run(buf, Aa, Wa, Pa, Sa, N, &k, 0, mode == 0);
        us[mode] = (double)(w_now() - t0) / 1e3 / 200.0;
    }
    WLOG("NCBENCH spring kernel, %d vertices, hot cache, normal-range data: NEON %.1f us, scalar VFP %.1f us per model (x%.2f); clock read %.2f us", N, us[0], us[1], us[0] > 0 ? us[1] / us[0] : 0.0, nc_clk_ns / 1e3);
}

/* flag 128: a Chao that is off-view (more than ~80 degrees from the camera direction; relax_chao_pose uses 70) or farther than ne_chao_far units is posed on the last tick of 1 frame in
 * ne_chao_n; its node matrices keep the last pose in between (the pose is an evaluation at the current motion time, so there is no accumulated lag: the first call after it comes back
 * into view poses it again at once). Returns 1 = skip this call. Camera point 0x1DCFF0C, target 0x1DCFF30; Chao work = task+0x34, position +0x14 (as relax_chao_skip). */
static struct { uint32_t task, fr, posed, lastk; } nc_fs[32];
static int nc_far_skip(const u8 *g, uint32_t task, uint32_t n, uint32_t k) {
    NC.fs_seen++;
    const uint32_t twp = R32(g, task + 0x34);
    if (twp < 0x10000u || twp > 0x0FFFFFFFu) return 0;
    const float px = RF(g, twp + 0x14) - RF(g, 0x1DCFF0Cu), py = RF(g, twp + 0x18) - RF(g, 0x1DCFF10u), pz = RF(g, twp + 0x1C) - RF(g, 0x1DCFF14u);
    const float fx = RF(g, 0x1DCFF30u) - RF(g, 0x1DCFF0Cu), fy = RF(g, 0x1DCFF34u) - RF(g, 0x1DCFF10u), fz = RF(g, 0x1DCFF38u) - RF(g, 0x1DCFF14u);
    const float pl2 = px * px + py * py + pz * pz, fl2 = fx * fx + fy * fy + fz * fz;
    if (!(pl2 < 1.0e12f) || !(fl2 > 1.0f)) return 0;
    unsigned i = 0; while (i < 32 && nc_fs[i].task && nc_fs[i].task != task) i++;
    if (i == 32) return 0;
    if (!nc_fs[i].task) { nc_fs[i].task = task; nc_fs[i].lastk = 0xFFFFFFFFu; }
    const int newframe = (n < 2u) || (nc_fs[i].lastk == 0xFFFFFFFFu) || (k <= nc_fs[i].lastk);
    nc_fs[i].lastk = k;
    if (newframe) nc_fs[i].fr++;
    const float dot = px * fx + py * fy + pz * fz;
    const int off = pl2 > 100.0f && dot < 0.17f * sqrtf(pl2 * fl2);
    const int far = sa2v_ne_chao_far > 0 && pl2 > (float)sa2v_ne_chao_far * (float)sa2v_ne_chao_far;
    if (!off && !far) { nc_fs[i].posed = nc_fs[i].fr; return 0; }
    if (off) NC.fs_off++;
    if (far) NC.fs_far++;
    const int last = (n < 2u) || (k + 1u >= n);
    const uint32_t N = (uint32_t)(sa2v_ne_chao_n < 2 ? 2 : sa2v_ne_chao_n);
    if (last && nc_fs[i].fr - nc_fs[i].posed >= N) { nc_fs[i].posed = nc_fs[i].fr; NC.fs_posed_far++; return 0; }
    NC.fs_skipped++;
    return 1;
}

/* the entry: returns memory when the engine handled the call, NULL when the caller should go on with chao_walker / the original */
void *sa2v_nchao_56fc20(void *state, uint32_t pc, void *memory, void *(*real)(void *, uint32_t, void *)) {
    const unsigned flags = (unsigned)sa2v_ne_chao;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!(flags & 5u)) return 0;   /* bit 4 alone also verifies */
    NC.calls++;
    if ((NC.calls & WALK_LINE_MASK) == 0u) { char b[1500]; extern int sa2v_nchao_line(char *, int); if (sa2v_nchao_line(b, sizeof b)) WLOG("%s", b); extern int sa2v_nchao_line2(char *, int); if (sa2v_nchao_line2(b, sizeof b)) WLOG("%s", b); }
    if (flags & 4u) return nc_verify(state, pc, memory, real, flags);
    const uint32_t esp0 = gc_rd32(s + GC_ESP);
    uint32_t task, D, root, msp, hi;
    if (!entry_ok(s, g, esp0, &task, &D, &root, &msp, &hi) || !k2_init(g)) { NC.declined++; return 0; }   /* entry_ok first: it runs k_init, which k2_init needs */
    int gate = 0;
    if (flags & 128u) {
        const uint32_t n = R32(g, 0x01DEB50Cu), k = R32(g, 0x01DEB510u);
        if (nc_far_skip(g, task, n, k)) { gc_wr32(s + GC_ESP, esp0 + 4u); return memory; }   /* ret: the pose root is cdecl, the task is [ESP+4] */
    }
    {
        const uint32_t n = R32(g, 0x01DEB50Cu), k = R32(g, 0x01DEB510u);
        if (n >= 2u && n <= 16u) { NC.tickn[n < 7u ? n : 7u]++; if (k + 1u >= n) NC.last_tick_calls++; }
        gate = (flags & 2u) && n >= 2u && n <= 16u && k + 1u < n;
    }
#if !defined(__arm__)
    {   /* host test aid (no frameskip on the host): SA2V_NC_GATE_TEST=N runs the vertex stage on every Nth call only, to exercise the skip path */
        static int gt = -1; static unsigned hc;
        if (gt < 0) { const char *e = getenv("SA2V_NC_GATE_TEST"); gt = e ? atoi(e) : 0; }
        if (gt > 1 && (flags & 2u)) gate = (hc++ % (unsigned)gt) != 0u;
    }
#endif
    if (flags & 64u) { nc_calibrate_bench(); NC.tm_calls++; NC.tm_reads += 2; }
    const uint64_t t0 = w_now();
    if (nc_run(state, g, esp0, task, D, root, msp, hi, flags, gate)) { const uint64_t dt = w_now() - t0; NC.native++; NC.t_ns += dt; if (flags & 64u) NC.tm_total += dt; return memory; }
    NC.declined++;
    return 0;
}

int sa2v_nchao_line2(char *b, int cap) {
    if (!NC.tm_calls && !NC.fs_seen) return 0;
    const double c = nc_clk_ns, tc = (double)(NC.tm_calls ? NC.tm_calls : 1);
    const double tot = ((double)NC.tm_total - 2.0 * (double)NC.tm_calls * c) / 1e3 / tc;   /* per call; two clock reads of the entry sit around the total */
    const double vp = ((double)NC.tm_vprep - 2.0 * (double)NC.tm_vnodes * c) / 1e3 / tc, kn = ((double)NC.tm_kern - 2.0 * (double)NC.tm_vnodes * c) / 1e3 / tc, vc = ((double)NC.tm_vcommit - 1.0 * (double)NC.tm_vnodes * c) / 1e3 / tc;
    const double clk_in = (double)(NC.tm_vnodes) * 5.0 * c / 1e3 / tc;   /* the vertex nodes' own reads (2 + 3) sit inside the total */
    return snprintf(b, (size_t)cap,
        "NCSTG us/call over %llu timed calls (clock %.2f us/read, %.1f vertex nodes/call): total %.1f (minus own clock reads %.1f) | vertex prep %.1f, kernel %.1f, commit before kernel %.1f | rest (nodes, joint writes, matrix stack) %.1f | "
        "far skip: seen %llu off-view %llu far %llu skipped %llu posed-on-schedule %llu",
        (unsigned long long)NC.tm_calls, c / 1e3, (double)NC.tm_vnodes / tc, tot, tot - clk_in, vp, kn, vc, tot - clk_in - vp - kn - vc,
        (unsigned long long)NC.fs_seen, (unsigned long long)NC.fs_off, (unsigned long long)NC.fs_far, (unsigned long long)NC.fs_skipped, (unsigned long long)NC.fs_posed_far);
}
int sa2v_nchao_line(char *b, int cap) {
    if (!NC.calls && !sa2v_ne_chao) return 0;
    const double fr = (&sa2v_relax_nframes && sa2v_relax_nframes()) ? (double)sa2v_relax_nframes() : 0.0;
    const double nat = (double)(NC.native ? NC.native : 1);
    return snprintf(b, (size_t)cap,
        "NECHAO flags %d | calls %llu native %llu (%.2f/frame) declined %llu | exact nodes %llu of %llu | vertex stages run %llu skipped %llu (once-per-frame gate), vertices %llu, scratch writes skipped %llu | "
        "engine %.2f us/call, %.1f us/frame (frames %.0f) | calls on last tick %llu, calls by ticks/frame n2 %llu n3 %llu n4 %llu n5 %llu n6 %llu n7+ %llu | "
        "verify calls %llu BAD %llu words %llu differing %llu (tiny/flush %llu) max abs err %.3g max rel err %.3g | NEON self-check calls %llu words %llu BAD %llu",
        sa2v_ne_chao, (unsigned long long)NC.calls, (unsigned long long)NC.native, fr > 0 ? (double)NC.native / fr : 0.0, (unsigned long long)NC.declined,
        (unsigned long long)NC.exact_nodes, (unsigned long long)(NC.nodes + NC.exact_nodes), (unsigned long long)NC.vrun, (unsigned long long)NC.vskip, (unsigned long long)NC.verts, (unsigned long long)NC.scratch_skipped,
        (double)NC.t_ns / 1e3 / nat, fr > 0 ? (double)NC.t_ns / 1e3 / fr : 0.0, fr,
        (unsigned long long)NC.last_tick_calls, (unsigned long long)NC.tickn[2], (unsigned long long)NC.tickn[3], (unsigned long long)NC.tickn[4], (unsigned long long)NC.tickn[5], (unsigned long long)NC.tickn[6], (unsigned long long)NC.tickn[7],
        (unsigned long long)NC.v_calls, (unsigned long long)NC.v_bad, (unsigned long long)NC.v_words, (unsigned long long)NC.v_diff, (unsigned long long)NC.v_tiny, NC.maxabs, NC.maxrel,
        (unsigned long long)NC.sc_calls, (unsigned long long)NC.sc_words, (unsigned long long)NC.sc_bad);
}
#endif
