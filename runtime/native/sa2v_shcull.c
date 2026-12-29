/* sa2v_shcull.c: sh_cull (hunt-sh 2026-12-10, docs/HUNT_SH_LEVERS_20261210.md L2): an exact pre-reject of the culled items of Security
 * Hall's display list 0x6398E0.
 *
 * 0x6398E0 walks the list at [0x1AEE014] (next = item+0x48). Per item: material word [ctx+0x20] = item+0x30, the matrix top is the parent's
 * copy (pushed at entry, popped + pushed again after each item), translate by the item position (item+0..8, 0x427470), rotations
 * item+0x20 / +0x1C / +0x18 (0x427680 / 0x4275B0 / 0x4274E0), alpha path when 1.0 > item+0x44, translate by minus the model centre
 * (model = item+0x34, centre model+8..0x10), then 0x42E6C0(model) (or 0x42E660 for the 0x200 flag path, or nothing when item+0x38 != 0).
 * 0x42E6C0 culls with 0x42F640 on the model centre transformed by the item matrix and the radius model+0x14. The centre transformed by
 * T(pos) R T(-c) is the item position in exact arithmetic, so the view-space centre is the parent matrix applied to the position up to
 * float rounding: bounded here (|row| |c| 1e-4 + 1e-5 margins, the bfly_pre test of the six 0x42F640 planes, sa2v_bfly.c).
 * Vita hnpsh (ne_prof=2): one call of 0x6398E0 a frame, 461 us, drew nothing at SH 120,-658,380.
 *
 * Rejected items are taken out of the list for the call (the next pointers are restored right after it), so the stock code never sees
 * them. Exactness: an item's lasting writes (the matrix slot above the top, [ctx+0x20], x87 / registers) are written again by every
 * later item, and the LAST item is never rejected; [0x1A55844] is left 0 by every 0x42E6C0, so the last PLAIN item (
 * item+0x38 = 0: it may reach 0x42E6C0) is never rejected either; a rejected item has no alpha path (alpha >= 1: its 7 save / restore
 * words are not written and the 0x200 flag is not looked at), item+0x38 = 0; 0x421320 is a pure read under cu_key0 (as bfly_cull); the entry push must fit (else
 * the items would change the parent in place). Dead stack below ESP may differ (as bfly_cull=1).
 * run.cfg / ab_live sh_cull: 0 off (default), 1 on, 2 verify: one stock call per item (same item order, same matrix stack writes) and
 * the draw count of each compared with the prediction (SHCULL line: bad = predicted culled but it drew, must be 0). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_guestcall.h"

typedef uint8_t u8;
static inline uint32_t rd32(const u8 *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline void wr32(u8 *p, uint32_t v) { memcpy(p, &v, 4); }
static inline float ldf(const u8 *p) { float v; memcpy(&v, p, 4); return v; }

int sa2v_sh_cull;
uint32_t sa2v_d3d9_nce_draw_count(void) __attribute__((weak));
static uint32_t sc_r200, sc_r38, sc_ralpha, sc_rlast;
static uint32_t sc_calls, sc_items, sc_rej, sc_rejcalls, sc_vcalls, sc_vitems, sc_vpred, sc_vbad, sc_vnodraw_missed, sc_off_stack, sc_off_key;

#define A_LIST   0x01AEE014u
#define A_MSTOP  0x01A557FCu
#define A_MSLIM  0x02670588u
#define A_MSBASE 0x0267053Cu
#define NEXT     0x48u
#define MAXI     512

static inline int pr_fin(double v) { return v == v && v < 1e18 && v > -1e18; }
static inline void pr_mul(double a, double lo, double hi, double *o_lo, double *o_hi) { const double x = a * lo, y = a * hi; *o_lo = x < y ? x : y; *o_hi = x < y ? y : x; }
static inline int cu_key0(const u8 *g) { const uint32_t head = rd32(g + 0x01AF10FCu); if (!head) return 0; const uint32_t lm = rd32(g + head); return lm && lm != head && !g[lm + 0x11u] && rd32(g + lm + 0x0Cu) == 0u; }

/* 1 = 0x42F640 culls this item for certain (every value in the bounds fails one of the six plane tests, with margin) */
static int sc_pre(const u8 *g, uint32_t it, const u8 *basep) {
    const uint32_t model = rd32(g + it + 0x34);
    if (!model) return 0;
    const float rf = ldf(g + model + 0x14);
    if (!(rf > 0.0f) || !pr_fin(rf)) return 0;
    double P[3]; for (int k = 0; k < 3; k++) { P[k] = ldf(g + it + 4u * (uint32_t)k); if (!pr_fin(P[k])) return 0; }
    const double c0 = ldf(g + model + 8), c1 = ldf(g + model + 0x0C), c2 = ldf(g + model + 0x10);
    if (!pr_fin(c0) || !pr_fin(c1) || !pr_fin(c2)) return 0;
    const double cn = __builtin_sqrt(c0 * c0 + c1 * c1 + c2 * c2);
    double lo[3], hi[3];
    for (int i = 0; i < 3; i++) {
        const double b0 = ldf(basep + 16 * i), b1 = ldf(basep + 16 * i + 4), b2 = ldf(basep + 16 * i + 8), b3 = ldf(basep + 16 * i + 12);
        if (!pr_fin(b0) || !pr_fin(b1) || !pr_fin(b2) || !pr_fin(b3)) return 0;
        const double t = b0 * P[0] + b1 * P[1] + b2 * P[2] + b3;
        const double S = __builtin_fabs(b0 * P[0]) + __builtin_fabs(b1 * P[1]) + __builtin_fabs(b2 * P[2]) + __builtin_fabs(b3);
        const double rn = __builtin_sqrt(b0 * b0 + b1 * b1 + b2 * b2);
        const double B = rn * cn * 1e-4;                       /* R c - R c in floats (rounding only; 400x the PC24 bound) */
        const double m = 1e-5 * (S + rn * cn) + 1e-30;
        lo[i] = t - B - m; hi[i] = t + B + m;
    }
    const double R = rf;
    const double A560 = ldf(g + 0x02670560u), A564 = ldf(g + 0x02670564u), A568 = ldf(g + 0x02670568u), A56C = ldf(g + 0x0267056Cu);
    const double A570 = ldf(g + 0x02670570u), A574 = ldf(g + 0x02670574u), K0 = ldf(g + 0x02670300u), K4 = ldf(g + 0x02670304u);
    if (!pr_fin(A560) || !pr_fin(A564) || !pr_fin(A568) || !pr_fin(A56C) || !pr_fin(A570) || !pr_fin(A574) || !pr_fin(K0) || !pr_fin(K4)) return 0;
    const double md = 1e-5 * (R + __builtin_fabs(lo[2]) + __builtin_fabs(hi[2]));
    const double dl = R - hi[2] - md, dh = R - lo[2] + md;
    const double tl = -hi[2] - R - md;
#define PR_GT(a_lo, b_hi, ma, mb) ((a_lo) - (b_hi) > 1e-5 * ((ma) + (mb)) + 1e-30)
    if (PR_GT(A564, dh, __builtin_fabs(A564), __builtin_fabs(dh))) return 1;
    if (PR_GT(tl, A560, __builtin_fabs(tl), __builtin_fabs(A560))) return 1;
    double pl, ph, al, ah, ql, qh, bl, bh;
    pr_mul(K0, lo[0] - R, hi[0] - R, &pl, &ph); pr_mul(A568, dl, dh, &al, &ah);
    if (PR_GT(pl, ah, __builtin_fabs(pl), __builtin_fabs(ah))) return 1;
    pr_mul(K0, lo[0] + R, hi[0] + R, &ql, &qh); pr_mul(A56C, dl, dh, &bl, &bh);
    if (PR_GT(bl, qh, __builtin_fabs(bl), __builtin_fabs(qh))) return 1;
    double ul, uh, cl, ch, wl, wh, el, eh;
    pr_mul(K4, lo[1] + R, hi[1] + R, &ul, &uh); pr_mul(A570, dl, dh, &cl, &ch);
    if (PR_GT(ul, ch, __builtin_fabs(ul), __builtin_fabs(ch))) return 1;
    pr_mul(K4, lo[1] - R, hi[1] - R, &wl, &wh); pr_mul(A574, dl, dh, &el, &eh);
    if (PR_GT(el, wh, __builtin_fabs(el), __builtin_fabs(wh))) return 1;
#undef PR_GT
    (void)ph; (void)al; (void)ql; (void)bh; (void)uh; (void)cl; (void)wl; (void)eh;
    return 0;
}
/* item+0x38 = 0: it may reach 0x42E6C0 (alpha >= 1 always does, whatever the 0x200 flag: 0x639A1C-0x639A2C test the flag only for alpha < 1) */
static inline int sc_plain(const u8 *g, uint32_t it) { return rd32(g + it + 0x38) == 0; }

#if defined(__arm__)
void *__real_sub_6398e0(void *state, uint32_t pc, void *memory);
#define SC_REAL __real_sub_6398e0
#define SC_WRAP __wrap_sub_6398e0
#else
#include <stdlib.h>
void *tsx_6398e0(void *state, uint32_t pc, void *memory);
#define SC_REAL tsx_6398e0
#define SC_WRAP sub_6398e0
__attribute__((constructor)) static void sc_env(void) { const char *e = getenv("SA2V_SH_CULL"); if (e) sa2v_sh_cull = atoi(e); }
#endif

void *SC_WRAP(void *state, uint32_t pc, void *memory) {
    const int mode = sa2v_sh_cull;
    if (__builtin_expect(!mode, 1)) return SC_REAL(state, pc, memory);
    u8 *g = (u8 *)memory, *s = (u8 *)state;
    sc_calls++;
    const uint32_t head = rd32(g + A_LIST);
    if (!head) return SC_REAL(state, pc, memory);
    const uint32_t top = rd32(g + A_MSTOP);
    if (top + 0x30u > rd32(g + A_MSLIM) || top < rd32(g + A_MSBASE)) { sc_off_stack++; return SC_REAL(state, pc, memory); }
    uint32_t it[MAXI]; unsigned n = 0;
    for (uint32_t p = head; p && n < MAXI; p = rd32(g + p + NEXT)) it[n++] = p;
    if (n == MAXI) return SC_REAL(state, pc, memory);
    sc_items += n;
    const int keyok = cu_key0(g) && (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f;
    if (!keyok) sc_off_key++;
    int lastplain = -1; for (unsigned i = 0; i < n; i++) if (sc_plain(g, it[i])) lastplain = (int)i;
    uint8_t rej[MAXI]; unsigned nrej = 0;
    for (unsigned i = 0; i < n; i++) {
        rej[i] = 0;
        if (!keyok) continue;
        if (i + 1u == n || (int)i == lastplain) { sc_rlast++; continue; }
        if (rd32(g + it[i] + 0x38)) { sc_r38++; continue; }
        if (1.0f > ldf(g + it[i] + 0x44)) { sc_ralpha++; continue; }   /* alpha path: keep */
        if (sc_pre(g, it[i], g + top)) { rej[i] = 1; nrej++; }
    }
    if (mode == 2) {                                           /* verify: one stock call per item, in order */
        sc_vcalls++;
        const uint32_t esp0 = gc_rd32(s + GC_ESP);
        uint32_t nx[MAXI]; for (unsigned i = 0; i < n; i++) nx[i] = rd32(g + it[i] + NEXT);
        void *r = memory;
        for (unsigned i = 0; i < n; i++) {
            wr32(g + A_LIST, it[i]); wr32(g + it[i] + NEXT, 0);
            gc_wr32(s + GC_ESP, esp0);
            const uint32_t d0 = sa2v_d3d9_nce_draw_count ? sa2v_d3d9_nce_draw_count() : 0u;
            r = SC_REAL(state, pc, memory);
            const uint32_t d1 = sa2v_d3d9_nce_draw_count ? sa2v_d3d9_nce_draw_count() : 0u;
            wr32(g + it[i] + NEXT, nx[i]);
            sc_vitems++;
            if (rej[i]) { sc_vpred++; if (d1 != d0) sc_vbad++; }
            else if (d1 == d0 && keyok && i + 1u != n && (int)i != lastplain && sc_plain(g, it[i])) sc_vnodraw_missed++;
        }
        wr32(g + A_LIST, head);
        return r;
    }
    if (!nrej) return SC_REAL(state, pc, memory);
    sc_rej += nrej; sc_rejcalls++;
    /* unlink the rejected items for this call, put every pointer back after it */
    uint32_t sv_head = head, sv_at[MAXI], sv_v[MAXI]; unsigned nsv = 0;
    uint32_t prev = 0;
    for (unsigned i = 0; i < n; i++) {
        if (rej[i]) continue;
        if (!prev) wr32(g + A_LIST, it[i]);
        else { const uint32_t a = prev + NEXT; if (rd32(g + a) != it[i]) { sv_at[nsv] = a; sv_v[nsv] = rd32(g + a); nsv++; wr32(g + a, it[i]); } }
        prev = it[i];
    }
    void *r = SC_REAL(state, pc, memory);
    for (unsigned k = 0; k < nsv; k++) wr32(g + sv_at[k], sv_v[k]);
    wr32(g + A_LIST, sv_head);
    return r;
}

#if !defined(__arm__)
static void l6_sink(void (*sink)(const char *));
#endif
void sa2v_shcull_report(void (*sink)(const char *), double nf) {
    if (!sc_calls) return;
#if !defined(__arm__)
    l6_sink(sink);
#endif
    if (nf < 1) nf = 1;
    char b[400];
    snprintf(b, sizeof b, "SHCULL sh_cull %d | calls %u (%.2f/frame), items %u (%.1f/call), rejected %u (%.1f/frame) in %u calls | off: stack %u key %u, kept: last %u flag200 %u x38 %u alpha %u | "
             "verify: calls %u items %u predicted %u bad %u (must be 0), culled but not predicted %u",
             sa2v_sh_cull, sc_calls, sc_calls / nf, sc_items, sc_calls ? (double)sc_items / sc_calls : 0.0, sc_rej, sc_rej / nf, sc_rejcalls,
             sc_off_stack, sc_off_key, sc_rlast, sc_r200, sc_r38, sc_ralpha, sc_vcalls, sc_vitems, sc_vpred, sc_vbad, sc_vnodraw_missed);
    sink(b);
}

#if !defined(__arm__)
/* host-only L6 census (SA2V_SH_L6CEN=1, OW_TSX=638980): per display pass (= one 0x6398E0 call) the 0x638980 instances: drawn, distinct type
 * byte [data+8] (picks model 0xE73F1C[] and material 0xE735D4[]), runs of instances with no other draw between them (adjacent in the draw stream) */
void *tsx_638980(void *state, uint32_t pc, void *memory);
static int l6_on = -1; static uint32_t l6_pass, l6_cur_pass, l6_lastd = 0xFFFFFFFFu, l6_n, l6_drawn, l6_runs, l6_maxrun, l6_run, l6_types[256], l6_ntypes, l6_tpass, l6_nodraw, l6_draws;
static uint32_t l6_runmask, l6_inst_draws; static uint64_t l6_sum_inst;
static uint64_t l6_sum_drawn, l6_sum_types, l6_sum_runs, l6_passes, l6_sum_draws, l6_sum_nodraw, l6_sum_maxrun;
static void l6_flush(void) {
    if (!l6_n) return;
    l6_passes++; l6_sum_drawn += l6_drawn; l6_sum_types += l6_ntypes; l6_sum_runs += l6_runs; l6_sum_draws += l6_draws; l6_sum_nodraw += l6_nodraw; l6_sum_maxrun += l6_maxrun; l6_inst_draws += 3u * (uint32_t)__builtin_popcount(l6_runmask); l6_runmask = 0; l6_sum_inst += l6_inst_draws; l6_inst_draws = 0;
    l6_n = l6_drawn = l6_runs = l6_maxrun = l6_run = l6_ntypes = l6_nodraw = l6_draws = 0; l6_lastd = 0xFFFFFFFFu; l6_tpass++;
}
void *sub_638980(void *state, uint32_t pc, void *memory) {
    if (l6_on < 0) { const char *e = getenv("SA2V_SH_L6CEN"); l6_on = e && atoi(e); }
    if (!l6_on || !sa2v_d3d9_nce_draw_count) return tsx_638980(state, pc, memory);
    u8 *g = (u8 *)memory, *s = (u8 *)state;
    if (l6_cur_pass != sc_calls) { l6_flush(); l6_cur_pass = sc_calls; }
    const uint32_t task = rd32(g + gc_rd32(s + GC_ESP) + 4u), data = rd32(g + task + 0x34u), w8 = rd32(g + data + 8u), mi = ((w8 >> 4) & 15u) % 3u, ma = (mi + (w8 & 15u) % 3u) % 3u, ty = mi * 3u + ma;
    const uint32_t d0 = sa2v_d3d9_nce_draw_count();
    void *r = tsx_638980(state, pc, memory);
    const uint32_t d1 = sa2v_d3d9_nce_draw_count();
    l6_n++;
    if (d1 == d0) { l6_nodraw++; return r; }
    l6_drawn++; l6_draws += d1 - d0;
    if (l6_types[ty] != l6_tpass + 1u) { l6_types[ty] = l6_tpass + 1u; l6_ntypes++; }
    if (d0 == l6_lastd) l6_run++; else { l6_inst_draws += 3u * (uint32_t)__builtin_popcount(l6_runmask); l6_runmask = 0; l6_runs++; l6_run = 1; }
    l6_runmask |= 1u << ty;
    if (l6_run > l6_maxrun) l6_maxrun = l6_run;
    l6_lastd = d1;
    return r;
}
static void l6_sink(void (*sink)(const char *)) {
    l6_flush();
    if (!l6_passes) return;
    const double p = (double)l6_passes; char b[300];
    snprintf(b, sizeof b, "SHL6CEN 638980 passes %llu | per pass: drawn instances %.2f (culled %.2f), draws %.2f, distinct (model, material) %.2f, adjacent runs %.2f (longest %.2f), draws if each run drew one instanced draw per (model, material, mesh) %.2f",
            (unsigned long long)l6_passes, l6_sum_drawn / p, l6_sum_nodraw / p, l6_sum_draws / p, l6_sum_types / p, l6_sum_runs / p, l6_sum_maxrun / p, l6_sum_inst / p);
    sink(b);
}
#endif
