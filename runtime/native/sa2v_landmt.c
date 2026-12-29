/* sa2v_landmt.c: see sa2v_landmt.h (CE60 step 5, day 2 prototype). Core-0 side: the per-table serve cache, the per-entry decision
 * (sa2v_lmt_entry), the record. GXM-thread side: lmt_gxm (classify with the snapshot twin, gather, sort, hand out rv2n runs).
 * Threads: everything is core 0 (the game thread) except lmt_gxm and what it calls, which run on the GXM submission thread. The worker reads
 * the record (by value in the ring), tab[i].ent / d0 / nd of entries named by the record's bitmaps and the bake's draw array; those are
 * written only when an entry becomes BAKED (before any record can name it) or after lmt_fence() has waited for the worker. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#include "sa2v_neon_cmp.h"
#endif
#include "sa2v_d3d9.h"
#include "sa2v_landmt.h"

int sa2v_land_mt;
extern int sa2v_rv2n;                                   /* sa2v_landbake.c */
extern int sa2v_land_bake;
int sa2v_d3d9_v2_land_ok(void);                         /* sa2v_d3d9.c */
int sa2v_d3d9_v2_land(sa2v_v2_land_fn fn, const void *rec, uint32_t bytes);
void sa2v_lbk_log(const char *l);
uint64_t sa2v_plat_mono_us(void) __attribute__((weak));
static inline uint64_t lmt_now(void) { return sa2v_plat_mono_us ? sa2v_plat_mono_us() : 0; }
static inline uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline float rdf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }

enum { ST_BAKED = 1, ST_SERVE = 2, ST_BIG = 4, ST_SERVE_BL = 8 };
typedef struct {
    sa2v_lc_entry ent;
    uint32_t raw[7];
    uint32_t mode[2], mode_p2[2];
    uint16_t d0[2], d0_p2[2];
    uint8_t  nd[2], nd_p2[2], st_m[2], st_p2[2], st, cull_ok, cls;
    uint32_t obj_pos_raw[3];
    float    obj_pos[3], mdl_cn, mdl_r;
    uint16_t mdl_nop, mdl_ntr;
} lmt_ent;
#define NW (SA2V_LMT_MAX / 32u)
#define NDIRTY 64u
static lmt_ent *tab; static uint32_t tab_cap;
static inline int lht_mt(const uint8_t *g, uint32_t centre);
static struct {
    uint32_t table, base, first, step, count;
    uint8_t kind, valid, full, mut_seen;
    uint32_t dirty[NDIRTY]; unsigned nd;
    uint32_t serve_bits[2][NW];
    uint32_t serve_mode[2];
    uint8_t  serve_mode_set[2];
    uint8_t  nd_hot[2][SA2V_LMT_MAX];
    uint32_t audit_pos;
} TB;
static struct {
    int on, mode;                       /* on: while the walk runs; mode: the pass's (kept until the next begin) */
    sa2v_lc_snap snap;
    uint32_t first, count, nwords, left, left_nd, mode_val; uint8_t kind;
    int cast;                           /* 0 no active caster, 1 the box below, 2 every entry takes the exact test */
    int ncas;                           /* compacted active casters (cx, cy, cz, r + 1.0f) when cast != 0 and ncas <= 64 */
    float cas[64][4];
    float cas_x[64], cas_y[64], cas_z[64], cas_r[64];   /* SoA for NEON 4-wide caster test */
    uint8_t sh_c2, n_shc, sh_both_m, sh_stg[5];
    sa2v_lmt_shc shc[SA2V_LMT_MAXSHC];
    uint32_t last_bp, last_i;           /* cached kind-1 cursor (avoids __aeabi_uidiv) */
    float lo[3], hi[3];
    uint32_t L[NW], X[NW];
} P;
static struct {   /* core 0 */
    uint64_t passes, served, records, left, left_nd, extras, fb[SA2V_LMT_FB_N], nl_chg, nl_model, nl_mode, nl_shadow, box_pass, fences, rebuilds, refreshed, late_ents, cast_drift;
    uint32_t pushed; int said;
} S;
static struct {   /* GXM thread (read by the log) */
    uint64_t records, ents, visible, draws, runs, us_cls, us_all, ver_rec, ver_draws, ver_bad_rec, ver_bad_draws, ver_skip;
    uint32_t bad_seq, bad_n0, bad_n1, bad_at; int have_bad;
    volatile uint32_t done;
} W;

/* ---- the serve cache ---- */
static void raw_get(uint32_t *raw, const uint8_t *g, uint32_t addr, int kind) {
    if (kind) memcpy(raw, g + addr - 0x10u, 28); else { memcpy(raw, g + addr, 20); memcpy(raw + 5, g + addr + 0x18u, 8); }
}
#if defined(__arm__) && !defined(SA2V_NATIVE_COUNTERS)
#  define LMT_CNT(x) ((void)0)
#else
#  define LMT_CNT(x) ((void)(x))
#endif
static inline __attribute__((optimize("no-tree-vectorize"))) int raw_changed(const lmt_ent *t, const uint8_t *g, uint32_t addr, int kind) {
    const uint32_t *r = t->raw;
    if (kind) {
        const uint8_t *p = g + addr - 0x10u;
        return ((rd32(p) ^ r[0]) | (rd32(p + 4) ^ r[1]) | (rd32(p + 8) ^ r[2]) | (rd32(p + 12) ^ r[3]) |
                (rd32(p + 16) ^ r[4]) | (rd32(p + 20) ^ r[5]) | (rd32(p + 24) ^ r[6])) != 0u;
    }
    const uint8_t *p = g + addr;
    return ((rd32(p) ^ r[0]) | (rd32(p + 4) ^ r[1]) | (rd32(p + 8) ^ r[2]) | (rd32(p + 12) ^ r[3]) |
            (rd32(p + 16) ^ r[4]) | (rd32(p + 0x18u) ^ r[5]) | (rd32(p + 0x1Cu) ^ r[6])) != 0u;
}
static void lmt_fence(void) {
    if (S.pushed == __atomic_load_n(&W.done, __ATOMIC_ACQUIRE)) return;
    sa2v_d3d9_v2_land(NULL, NULL, 0); S.fences++;
}
static void refresh(uint32_t i) {
    lmt_ent *t = &tab[i];
    for (uint32_t m = 0u; m < 2u; m++) {
        sa2v_lmt_serve q;
        if (!sa2v_lbk_mt_query(t->ent.addr | (m << 1), &q) || !q.baked) continue;   /* (BAKED is left only by a reset: the table is rebuilt then) */
        const int base_ok = (q.obj == t->ent.obj && q.model == t->ent.model && !(t->st & ST_BIG) && q.nd && !(q.geo & 1u));
        uint8_t stm = ST_BAKED;
        if (TB.kind == 2u) {
            if (base_ok) stm |= q.all_opaque ? ST_SERVE : ST_SERVE_BL;
        } else {
            if (base_ok && q.all_opaque && t->ent.bake_shape) stm |= ST_SERVE;
        }
        if (t->d0[m] != q.d0 || t->nd[m] != q.nd || t->mode[m] != q.mode || t->st_m[m] != stm) {
            t->d0[m] = q.d0; t->nd[m] = q.nd; t->mode[m] = q.mode; t->st_m[m] = stm; S.refreshed++;
        }
        if ((t->st_m[m] & ST_SERVE) && i < SA2V_LMT_MAX) {
            if (!TB.serve_mode_set[m]) { TB.serve_mode[m] = t->mode[m]; TB.serve_mode_set[m] = 1u; }
            if (t->mode[m] == TB.serve_mode[m]) {
                TB.serve_bits[m][i >> 5] |= 1u << (i & 31u);
                TB.nd_hot[m][i] = t->nd[m];
            } else {
                TB.serve_bits[m][i >> 5] &= ~(1u << (i & 31u));
            }
        } else if (i < SA2V_LMT_MAX) {
            TB.serve_bits[m][i >> 5] &= ~(1u << (i & 31u));
        }
    }
    if (TB.kind == 2u) {
        for (uint32_t m = 0; m < 2u; m++) {
            sa2v_lmt_serve q2;
            if (!sa2v_lbk_mt_query(t->ent.addr | 1u | (m << 1), &q2) || !q2.baked) continue;
            const uint8_t st2 = (uint8_t)(ST_BAKED |
                ((q2.obj == t->ent.obj && q2.model == t->ent.model && !(t->st & ST_BIG) && q2.nd && !(q2.geo & 1u)) ? ST_SERVE : 0));
            if (t->d0_p2[m] != q2.d0 || t->nd_p2[m] != q2.nd || t->mode_p2[m] != q2.mode || t->st_p2[m] != st2) {
                t->d0_p2[m] = q2.d0; t->nd_p2[m] = q2.nd; t->mode_p2[m] = q2.mode; t->st_p2[m] = st2; S.refreshed++;
            }
        }
    }
    t->st = (uint8_t)((t->st & ST_BIG) | t->st_m[0] | t->st_m[1]);
}
static int rebuild(const uint8_t *g, const sa2v_lc_snap *s) {
    lmt_fence();
    const uint32_t n = (uint32_t)s->count;
    if (n > tab_cap) { lmt_ent *nt = (lmt_ent *)realloc(tab, (n + 64u) * sizeof *tab); if (!nt) { TB.valid = 0; return 0; } tab = nt; tab_cap = n + 64u; }
    memset(tab, 0, n * sizeof *tab);
    TB.table = s->table; TB.base = s->base; TB.kind = s->kind; TB.count = n; TB.first = s->kind ? s->base + 0x40u : s->base; TB.step = s->kind ? 0x54u : 0x20u;
    memset(TB.serve_bits, 0, sizeof TB.serve_bits);
    TB.serve_mode[0] = TB.serve_mode[1] = 0u;
    TB.serve_mode_set[0] = TB.serve_mode_set[1] = 0u;
    TB.audit_pos = 0u; TB.mut_seen = 0u;
    for (uint32_t i = 0; i < n; i++) {
        lmt_ent *t = &tab[i];
        sa2v_lc_entry_get(&t->ent, g, s, i); raw_get(t->raw, g, t->ent.addr, s->kind);
        int big = 0; for (int a = 0; a < 3; a++) big |= !(t->ent.c[a] > -1e6f && t->ent.c[a] < 1e6f);
        big |= !(t->ent.r > -1e6f && t->ent.r < 1e6f);
        t->st = big ? ST_BIG : 0;
        refresh(i);
    }
    TB.valid = 1; TB.full = 0; TB.nd = 0; S.rebuilds++;
    return 1;
}
static inline uint32_t idx_of(uint32_t col) {
    const uint32_t off = col - TB.first, i = (TB.kind == 1u) ? off / 0x54u : off >> 5;
    return (col >= TB.first && i < TB.count && TB.first + i * TB.step == col) ? i : 0xFFFFFFFFu;
}
void sa2v_lmt_note(uint32_t col) {
    if (!sa2v_land_mt) return;
    if (TB.nd < NDIRTY) TB.dirty[TB.nd++] = col; else TB.full = 1;
}
void sa2v_lmt_count(int reason) { if ((unsigned)reason < SA2V_LMT_FB_N) S.fb[reason]++; }

/* ---- a pass ---- */
#if !defined(__arm__)
static unsigned host_every;
#endif
void sa2v_lmt_begin(const uint8_t *g, uint32_t table, int p24, int bake_reset) {
    P.on = 0; P.mode = 0; P.left = 0; P.left_nd = 0;
    if (!sa2v_land_mt) return;
    S.passes++;
#if !defined(__arm__)
    if (host_every && S.passes % host_every == 0) { char b[1200]; sa2v_lmt_line(b, sizeof b); fprintf(stderr, "%s\n", b); }
#endif
    if (bake_reset) { lmt_fence(); TB.valid = 0; S.fb[SA2V_LMT_FB_RESET]++; return; }   /* (before the first bake after the wipe can overwrite draws a record still names) */
    if (!sa2v_rv2n) { S.fb[SA2V_LMT_FB_RV2N]++; if (!S.said) { S.said = 1; sa2v_lbk_log("LANDMT refused: land_mt needs rv2n=1 (the baked land must go out as v2 runs); the normal path runs"); } return; }
    if (!sa2v_d3d9_v2_land_ok()) { S.fb[SA2V_LMT_FB_BACKEND]++; return; }
    sa2v_lc_snapshot(&P.snap, g, table, p24);
    if (!P.snap.active || P.snap.count <= 0) { S.fb[SA2V_LMT_FB_INACTIVE]++; return; }
    if ((uint32_t)P.snap.count > SA2V_LMT_MAX) { S.fb[SA2V_LMT_FB_SIZE]++; return; }
    if (!TB.valid || TB.full || TB.table != P.snap.table || TB.base != P.snap.base || TB.kind != P.snap.kind || TB.count != (uint32_t)P.snap.count) {
        if (!rebuild(g, &P.snap)) { S.fb[SA2V_LMT_FB_SIZE]++; return; }
    } else {
        for (unsigned k = 0; k < TB.nd; k++) { const uint32_t i = idx_of(TB.dirty[k]); if (i != 0xFFFFFFFFu) refresh(i); }
        TB.nd = 0;
    }
    /* the bake's defer writes 0 to the selection count [0x1A5A3F0] when casters exist; skipping that write is exact only while the word is 0
     * anyway: it is 0 at every entry boundary when it is 0 here (0x495EB0 / 0x495FF0 set it, 0x496310 clears it, both inside one stock entry) */
    uint16_t nc16, sel16; memcpy(&nc16, g + 0x01A5A3ECu, 2); memcpy(&sel16, g + 0x01A5A3F0u, 2);
    const int ncast = (int16_t)nc16;
    if (ncast > 0 && sel16) { S.fb[SA2V_LMT_FB_SEL]++; return; }
    P.cast = 0; P.ncas = 0; P.sh_c2 = 0; P.n_shc = 0; P.sh_both_m = 0;
    uint8_t cas_k[SA2V_LMT_MAXSHC];
    if (ncast > 0) {   /* a box around every active caster's reach (radius + 2: the test's own + 1 and the rounding of this arithmetic) */
        int any = 0, wild = 0, nc = 0; float lo[3] = { 0, 0, 0 }, hi[3] = { 0, 0, 0 };
        for (int i = 0; i < ncast && i < 256; i++) {
            const uint8_t *c = g + 0x019ED3F8u + 0x20u * (uint32_t)i;
            if (!c[0]) continue;
            const float p[3] = { rdf(c + 4), rdf(c + 8), rdf(c + 12) }, rr = rdf(c + 16), e = (rr < 0 ? -rr : rr) + 2.0f;
            if (nc < 64) {
                P.cas[nc][0] = p[0]; P.cas[nc][1] = p[1]; P.cas[nc][2] = p[2]; P.cas[nc][3] = rr + 1.0f;
                P.cas_x[nc] = p[0]; P.cas_y[nc] = p[1]; P.cas_z[nc] = p[2]; P.cas_r[nc] = rr + 1.0f;
            }
            if (nc < (int)SA2V_LMT_MAXSHC) cas_k[nc] = (uint8_t)i;
            nc++;
            if (!(e < 1e6f) || !(p[0] > -1e6f && p[0] < 1e6f) || !(p[1] > -1e6f && p[1] < 1e6f) || !(p[2] > -1e6f && p[2] < 1e6f)) { wild = 1; continue; }
            for (int a = 0; a < 3; a++) { const float l = p[a] - e, h = p[a] + e; if (!any || l < lo[a]) lo[a] = l; if (!any || h > hi[a]) hi[a] = h; }
            any = 1;
        }
        P.ncas = nc;
        P.cast = wild ? 2 : any ? 1 : 0;
        memcpy(P.lo, lo, sizeof lo); memcpy(P.hi, hi, sizeof hi);
    }
    P.first = TB.first; P.count = TB.count; P.kind = TB.kind; P.nwords = (TB.count + 31u) >> 5; P.mode_val = sa2v_lbk_mt_mode(g);
    P.last_bp = TB.first; P.last_i = 0u;
    memset(P.L, 0, P.nwords * 4u); memset(P.X, 0, P.nwords * 4u);
    P.mode = sa2v_land_mt == 2 ? 2 : 1; P.on = P.mode;
    /* Wave 69E: 64-entry rotating audit verifies COL/obj->model immutability; if any entry mutates, fall back to exact per-entry checks. */
    if (P.mode == 1 && !TB.mut_seen && TB.count > 0u && TB.kind <= 1u) {
        uint32_t pos = TB.audit_pos;
        const uint32_t lim = TB.count < 64u ? TB.count : 64u;
        for (uint32_t k = 0u; k < lim; k++) {
            if (pos >= TB.count) pos = 0u;
            const lmt_ent *t = &tab[pos];
            if (t->st & ST_SERVE) {
                const uint32_t addr = TB.first + pos * TB.step;
                if (raw_changed(t, g, addr, TB.kind) || rd32(g + t->ent.obj + 4u) != t->ent.model) {
                    TB.mut_seen = 1u;
                    break;
                }
            }
            pos++;
        }
        TB.audit_pos = pos;
    }
    if (P.mode == 1 && P.cast == 1 && P.ncas > 0 && P.ncas <= (int)SA2V_LMT_MAXSHC) {
        if (sa2v_lbk_mt_sh_prep(g, P.mode_val, (uint32_t)P.ncas, cas_k, P.shc, P.sh_stg, &P.sh_both_m)) {
            P.sh_c2 = 1; P.n_shc = (uint8_t)P.ncas;
        }
    }
}

int sa2v_lmt_entry(uint8_t *g, uint32_t addr, uint32_t flags) {
    if (!P.on) return 0;
    const uint32_t off = addr - P.first, i = P.kind ? off / 0x54u : off >> 5;
    if (i >= P.count) return 0;
    const lmt_ent *t = &tab[i];
    if (i + 2u < P.count) { __builtin_prefetch(&tab[i + 2u], 0, 1); __builtin_prefetch(g + addr + (P.kind ? 0xA8u : 64u), 0, 1); }
    const uint32_t eff_mode = (flags & 0x400000u) ? (P.mode_val & ~2u) : P.mode_val;
    const uint32_t m = (eff_mode >> 1) & 1u;
    if (!(t->st_m[m] & ST_SERVE)) { if (t->st & ST_SERVE) S.nl_mode++; return 0; }
    if (raw_changed(t, g, addr, P.kind)) { S.nl_chg++; return 0; }                          /* the table entry is not what the cache (and the worker) holds */
    if (rd32(g + t->ent.obj + 4u) != t->ent.model) { S.nl_model++; return 0; }
    if (t->mode[m] != eff_mode) { S.nl_mode++; return 0; }                          /* the bake's defer refuses it: the normal path counts and draws it */
    if (P.cast && !(P.sh_c2 && (P.sh_both_m || eff_mode == P.mode_val))) {
        const float R = t->ent.r < 0 ? -t->ent.r : t->ent.r; const float *c = t->ent.c;
        const int out = P.cast == 1 && (c[0] - R > P.hi[0] || c[0] + R < P.lo[0] || c[1] - R > P.hi[1] || c[1] + R < P.lo[1] || c[2] - R > P.hi[2] || c[2] + R < P.lo[2]);
        if (!out) {
            S.box_pass++;
            if (!(flags & 0x8000u)) {
                int hit = 0;
                if (P.ncas <= 64) {
                    const float cx = c[0], cy = c[1], cz = c[2], rr = t->ent.r;
                    for (int k = 0; k < P.ncas; k++) {
                        const float dx = P.cas[k][0] - cx, dy = P.cas[k][1] - cy, dz = P.cas[k][2] - cz, s = P.cas[k][3] + rr;
                        if (!(dx * dx + dy * dy + dz * dz > s * s)) { hit = 1; break; }
                    }
                } else {
                    hit = P.kind ? sa2v_lbk_mt_shadowed(g, flags, addr - 0xCu, addr) : sa2v_lbk_mt_shadowed(g, flags, addr, addr + 0xCu);
                }
                if (hit) { S.nl_shadow++; return 0; }
            }
        }
    }
    P.L[i >> 5] |= 1u << (i & 31u); P.left++; P.left_nd += t->nd[m];
    return P.on == 1;
}
/* neon38: pure-C kind-0 LandTable skip loop (avoids x86c per-entry loop + call overhead for ~98% of COL entries).
 * Returns -1 if not active/kind0/serve, 0 if all remaining entries skipped, 1 if entry at *pebx needs Core 0 (*pebp decremented, *pedi = flags). */
static inline int lmt_cas_hit(float cx, float cy, float cz, float rr, int ncas);
__attribute__((hot))
int sa2v_lmt_skip_kind0(uint8_t *g, uint32_t *pebx, uint32_t *pebp, uint32_t mask, uint32_t *pedi) {
    if (P.on != 1 || P.kind != 0) return -1;
    uint32_t bx = *pebx, rem = *pebp;
    const uint32_t first = P.first, cnt = P.count, mode_val = P.mode_val;
    const int cast = P.cast, ncas = P.ncas;
    const int check_sh = cast && !(P.sh_c2 && P.sh_both_m);
    while (rem) {
        while (rem >= 4u) {
            __builtin_prefetch(g + bx + 0x1Cu + 0x20u * 12u, 0, 0);
            __builtin_prefetch(g + bx + 0x1Cu + 0x20u * 14u, 0, 0);
            if (!((rd32(g + bx + 0x1Cu) | rd32(g + bx + 0x3Cu) | rd32(g + bx + 0x5Cu) | rd32(g + bx + 0x7Cu)) & 0x80000000u)) {
                bx += 0x80u; rem -= 4u;
                continue;
            }
            break;
        }
        if (!rem) break;
        const uint32_t flags = rd32(g + bx + 0x1Cu); __builtin_prefetch(g + bx + 0x1Cu + 0x20u * 12u, 0, 0);
        rem--;
        if ((int32_t)flags < 0) {
            const uint32_t blk = rd32(g + bx + 0x18u);
            if (!blk || (blk & mask)) {
                if (__builtin_expect(lht_mt(g, bx), 0)) { bx += 0x20u; continue; }   /* land_hide_test=1: culled */
                const uint32_t i = (bx - first) >> 5;
                if (i < cnt) {
                    const uint32_t eff_mode = (flags & 0x400000u) ? (mode_val & ~2u) : mode_val;
                    const uint32_t m = (eff_mode >> 1) & 1u;
                    /* Wave 69E: L1-resident serve_bits fast path skips 140B tab[i] cache misses, 28B raw_changed, and random obj->model chase. */
                    if (__builtin_expect(!TB.mut_seen && TB.serve_mode_set[m] && eff_mode == TB.serve_mode[m] &&
                                         ((TB.serve_bits[m][i >> 5] >> (i & 31u)) & 1u) &&
                                         (!check_sh || (flags & 0x8000u) || (P.sh_c2 && eff_mode == mode_val)), 1)) {
                        P.L[i >> 5] |= 1u << (i & 31u); P.left++; P.left_nd += TB.nd_hot[m][i];
                        bx += 0x20u;
                        continue;
                    }
                    const lmt_ent *t = &tab[i];
                    if ((t->st_m[m] & ST_SERVE) && t->mode[m] == eff_mode && !raw_changed(t, g, bx, 0) && rd32(g + t->ent.obj + 4u) == t->ent.model) {
                        int hit = 0;
                        if (check_sh && !(flags & 0x8000u) && !(P.sh_c2 && eff_mode == mode_val)) {
                            const float R = t->ent.r < 0 ? -t->ent.r : t->ent.r; const float *c = t->ent.c;
                            const int out = cast == 1 && (c[0] - R > P.hi[0] || c[0] + R < P.lo[0] || c[1] - R > P.hi[1] || c[1] + R < P.lo[1] || c[2] - R > P.hi[2] || c[2] + R < P.lo[2]);
                            if (!out) {
                                LMT_CNT(S.box_pass++);
                                if (ncas <= 64) hit = lmt_cas_hit(c[0], c[1], c[2], t->ent.r, ncas);
                                else hit = sa2v_lbk_mt_shadowed(g, flags, bx, bx + 0xCu);
                                if (hit) LMT_CNT(S.nl_shadow++);
                            }
                        }
                        if (!hit) {
                            P.L[i >> 5] |= 1u << (i & 31u); P.left++; P.left_nd += t->nd[m];
                            bx += 0x20u;
                            continue;
                        }
                    } else {
                        if (t->st & ST_SERVE) {
                            if (raw_changed(t, g, bx, 0)) LMT_CNT(S.nl_chg++);
                            else if (rd32(g + t->ent.obj + 4u) != t->ent.model) LMT_CNT(S.nl_model++);
                            else if (!(t->st_m[m] & ST_SERVE) || t->mode[m] != eff_mode) LMT_CNT(S.nl_mode++);
                        }
                    }
                }
                *pebx = bx; *pebp = rem; *pedi = flags;
                return 1;
            }
        }
        bx += 0x20u;
    }
    *pebx = bx; *pebp = 0;
    return 0;
}
/* neon39: pure-C kind-1 LandTable skip loop (City Escape / SA2B 0x54-byte COL entries: eliminates 696 __aeabi_uidiv + x86c loop iterations/frame). */
int sa2v_lmt_pfm;
static inline uint32_t lmt_div84(uint32_t d) {
    /* exact for d < 0x1000000u (covers >190,000 entries); multiply-shift eliminates __aeabi_uidiv */
    return (uint32_t)(((uint64_t)d * 0x030C30C4ull) >> 32);
}
static inline int lmt_cas_hit(float cx, float cy, float cz, float rr, int ncas) {
#if defined(__ARM_NEON)
    int k = 0;
    if (ncas >= 4) {
        const float32x4_t vcx = vdupq_n_f32(cx), vcy = vdupq_n_f32(cy), vcz = vdupq_n_f32(cz), vrr = vdupq_n_f32(rr);
        for (; k + 4 <= ncas; k += 4) {
            const float32x4_t dx = vsubq_f32(vld1q_f32(&P.cas_x[k]), vcx);
            const float32x4_t dy = vsubq_f32(vld1q_f32(&P.cas_y[k]), vcy);
            const float32x4_t dz = vsubq_f32(vld1q_f32(&P.cas_z[k]), vcz);
            const float32x4_t s  = vaddq_f32(vld1q_f32(&P.cas_r[k]), vrr);
            const float32x4_t d2 = vmlaq_f32(vmlaq_f32(vmulq_f32(dx, dx), dy, dy), dz, dz);
            const uint32x4_t gt  = sa2v_vcgt_f32(d2, vmulq_f32(s, s));
            const uint32x2_t a   = vand_u32(vget_low_u32(gt), vget_high_u32(gt));
            if ((vget_lane_u32(a, 0) & vget_lane_u32(a, 1)) != 0xFFFFFFFFu) return 1;
        }
    }
    for (; k < ncas; k++) {
        const float dx = P.cas_x[k] - cx, dy = P.cas_y[k] - cy, dz = P.cas_z[k] - cz, s = P.cas_r[k] + rr;
        if (!(dx * dx + dy * dy + dz * dz > s * s)) return 1;
    }
    return 0;
#else
    for (int k = 0; k < ncas; k++) {
        const float dx = P.cas_x[k] - cx, dy = P.cas_y[k] - cy, dz = P.cas_z[k] - cz, s = P.cas_r[k] + rr;
        if (!(dx * dx + dy * dy + dz * dz > s * s)) return 1;
    }
    return 0;
#endif
}
__attribute__((hot))
int sa2v_lmt_skip_kind1(uint8_t *g, uint32_t *pebp, uint32_t *pebx, uint32_t mask, uint32_t *pedi) {
    if (P.on != 1 || P.kind != 1) return -1;
    uint32_t bp = *pebp, rem = *pebx;
    const uint32_t first = P.first, cnt = P.count, mode_val = P.mode_val;
    const int cast = P.cast, ncas = P.ncas;
    const int check_sh = cast && !(P.sh_c2 && P.sh_both_m);
    uint32_t i;
    if (__builtin_expect(bp == P.last_bp, 1)) i = P.last_i;
    else if (__builtin_expect(bp == P.last_bp + 0x54u, 1)) i = P.last_i + 1u;
    else i = (bp >= first) ? lmt_div84(bp - first) : cnt;
    while (rem) {
        while (rem >= 4u) {
            __builtin_prefetch(g + bp + 0x8u + 0x54u * 12u, 0, 0);
            __builtin_prefetch(g + bp + 0x8u + 0x54u * 13u, 0, 0);
            __builtin_prefetch(g + bp + 0x8u + 0x54u * 14u, 0, 0);
            __builtin_prefetch(g + bp + 0x8u + 0x54u * 15u, 0, 0);
            if (!((rd32(g + bp + 0x8u) | rd32(g + bp + 0x5Cu) | rd32(g + bp + 0xB0u) | rd32(g + bp + 0x104u)) & 0x80000000u)) {
                bp += 0x54u * 4u; i += 4u; rem -= 4u;
                continue;
            }
            break;
        }
        if (!rem) break;
        const uint32_t flags = rd32(g + bp + 0x8u); __builtin_prefetch(g + bp + 0x8u + 0x54u * 8u, 0, 0);   /* ce60-pf 12-09: as kind 0 (0x54-byte entries, 8 ahead) */
        rem--;
        if ((int32_t)flags < 0) {
            const uint32_t blk = rd32(g + bp + 0x4u);
            if (!blk || (blk & mask)) {
                if (__builtin_expect(lht_mt(g, bp - 0xCu), 0)) { bp += 0x54u; i++; continue; }   /* land_hide_test=1: culled */
                if (i < cnt) {
                    const uint32_t eff_mode = (flags & 0x400000u) ? (mode_val & ~2u) : mode_val;
                    const uint32_t m = (eff_mode >> 1) & 1u;
                    /* Wave 69E: L1-resident serve_bits fast path skips 140B tab[i] cache misses, 28B raw_changed, and random obj->model chase. */
                    if (__builtin_expect(!TB.mut_seen && TB.serve_mode_set[m] && eff_mode == TB.serve_mode[m] &&
                                         ((TB.serve_bits[m][i >> 5] >> (i & 31u)) & 1u) &&
                                         (!check_sh || (flags & 0x8000u) || (P.sh_c2 && eff_mode == mode_val)), 1)) {
                        P.L[i >> 5] |= 1u << (i & 31u); P.left++; P.left_nd += TB.nd_hot[m][i];
                        bp += 0x54u; i++;
                        continue;
                    }
                    const lmt_ent *t = &tab[i];
                    if ((t->st_m[m] & ST_SERVE) && t->mode[m] == eff_mode && !raw_changed(t, g, bp, 1) && rd32(g + t->ent.obj + 4u) == t->ent.model) {
                        int hit = 0;
                        if (check_sh && !(flags & 0x8000u) && !(P.sh_c2 && eff_mode == mode_val)) {
                            const float R = t->ent.r < 0 ? -t->ent.r : t->ent.r; const float *c = t->ent.c;
                            const int out = cast == 1 && (c[0] - R > P.hi[0] || c[0] + R < P.lo[0] || c[1] - R > P.hi[1] || c[1] + R < P.lo[1] || c[2] - R > P.hi[2] || c[2] + R < P.lo[2]);
                            if (!out) {
                                LMT_CNT(S.box_pass++);
                                if (ncas <= 64) hit = lmt_cas_hit(c[0], c[1], c[2], t->ent.r, ncas);
                                else hit = sa2v_lbk_mt_shadowed(g, flags, bp - 0xCu, bp);
                                if (hit) LMT_CNT(S.nl_shadow++);
                            }
                        }
                        if (!hit) {
                            P.L[i >> 5] |= 1u << (i & 31u); P.left++; P.left_nd += t->nd[m];
                            bp += 0x54u; i++;
                            continue;
                        }
                    } else {
                        if (t->st & ST_SERVE) {
                            if (raw_changed(t, g, bp, 1)) LMT_CNT(S.nl_chg++);
                            else if (rd32(g + t->ent.obj + 4u) != t->ent.model) LMT_CNT(S.nl_model++);
                            else if (!(t->st_m[m] & ST_SERVE) || t->mode[m] != eff_mode) LMT_CNT(S.nl_mode++);
                        }
                    }
                }
                P.last_bp = bp; P.last_i = i;
                *pebp = bp; *pebx = rem; *pedi = flags;
                return 1;
            }
        }
        bp += 0x54u; i++;
    }
    P.last_bp = bp; P.last_i = i;
    *pebp = bp; *pebx = 0;
    return 0;
}
int sa2v_lmt_end(void) { P.on = 0; return P.mode; }
uint32_t sa2v_lmt_left(void) { return P.left; }
uint32_t sa2v_lmt_left_draws(void) { return P.left_nd; }
int sa2v_lmt_kind(void) { return P.kind; }
int sa2v_lmt_extra(uint32_t col, uint32_t d0, uint32_t nd) {
    const uint32_t i = idx_of(col);
    if (i == 0xFFFFFFFFu || i >= P.count) return 0;
    const lmt_ent *t = &tab[i];
    const uint32_t m = (t->ent.flags & 0x400000u) ? 0u : ((P.mode_val >> 1) & 1u);
    if (!(t->st_m[m] & ST_BAKED) || t->d0[m] != d0 || t->nd[m] != nd) return 0;
    if (P.L[i >> 5] >> (i & 31u) & 1u) return 1;
    P.X[i >> 5] |= 1u << (i & 31u); S.extras++;
    return 1;
}

/* ---- the list: entries named by the bitmaps, in walk order; a left entry only when the twin finds it visible ---- */
static uint32_t gather(const sa2v_lc_snap *s, const uint32_t *L, const uint32_t *X, uint32_t nwords, sa2v_lmt_ord *out, uint32_t cap, uint32_t *ents, uint32_t *vis, uint32_t *cols, uint32_t ccap) {
    uint32_t n = 0, ne = 0, nv = 0;
    const uint32_t sm = (s->mode >> 1) & 1u;
    for (uint32_t w = 0; w < nwords; w++) {
        uint32_t bits = L[w] | X[w];
        while (bits) {
            const uint32_t b = (uint32_t)__builtin_ctz(bits); bits &= bits - 1u;
            const lmt_ent *t = &tab[(w << 5) | b];
            ne++;
            if (!(X[w] >> b & 1u)) { if (sa2v_lc_classify(s, &t->ent) != SA2V_LC_VISIBLE) continue; if (cols && nv < ccap) cols[nv] = t->ent.addr; nv++; }
            if (!out) continue;
            const uint32_t m = (t->ent.flags & 0x400000u) ? 0u : sm;
            for (uint32_t k = 0; k < t->nd[m] && n < cap; k++) { const uint32_t di = (uint32_t)t->d0[m] + k; out[n].key = sa2v_lbk_mt_key(di); out[n].didx = (uint16_t)di; n++; }
        }
    }
    if (ents) *ents = ne;
    if (vis) *vis = nv;
    return n;
}
uint32_t sa2v_lmt_gather_late(uint32_t *cols, uint32_t cap) {
    static const uint32_t zero[NW];
    uint32_t nv = 0; gather(&P.snap, P.L, zero, P.nwords, NULL, 0, NULL, &nv, cols, cap);
    S.late_ents += nv;
    return nv;
}
/* the bake's lb_sort_ord order: a stable sort by key (insertion sort for short lists, else LSD radix; any stable sort gives the same list) */
static void lmt_sort(sa2v_lmt_ord *a, sa2v_lmt_ord *tmp, uint32_t n) {
    if (n <= 1u) return;
    if (n <= 24u) { for (uint32_t i = 1; i < n; i++) { const sa2v_lmt_ord v = a[i]; uint32_t j = i; while (j > 0u && a[j - 1u].key > v.key) { a[j] = a[j - 1u]; j--; } a[j] = v; } return; }
    uint16_t cnt[256]; sa2v_lmt_ord *src = a, *dst = tmp;
    for (unsigned sh = 0; sh < 32u; sh += 8u) {
        memset(cnt, 0, sizeof cnt);
        for (uint32_t i = 0; i < n; i++) cnt[(src[i].key >> sh) & 0xFFu]++;
        if (cnt[(src[0].key >> sh) & 0xFFu] == n) continue;
        unsigned sum = 0; for (unsigned b = 0; b < 256u; b++) { const unsigned c = cnt[b]; cnt[b] = (uint16_t)sum; sum += c; }
        for (uint32_t i = 0; i < n; i++) dst[cnt[(src[i].key >> sh) & 0xFFu]++] = src[i];
        sa2v_lmt_ord *t = src; src = dst; dst = t;
    }
    if (src != a) memcpy(a, src, n * sizeof a[0]);
}

/* ---- GXM thread: one record ---- */
#if !defined(__arm__)
static int host_mut;   /* SA2V_LMT_MUT=1: the worker's copy of the snapshot gets m[11] one ulp up, 2: the draw distance 5 % shorter (the verify mode must report both) */
static int host_fail;  /* SA2V_LMT_FAIL=1: every push fails (the late fallback runs every pass) */
#endif
/* land_merge (CE static batching step A, docs/CE_STATIC_BATCHING_PLAN.md): after the key sort, items of one key are ordered by (vb, start)
 * and neighbours that continue each other in the same pool VB (triangle lists only) become one draw. Opaque baked land only (all_opaque),
 * world-space vertices, same constants / states / textures: the picture is the same, the GPU gets fewer draws. */
int sa2v_land_merge; uint64_t sa2v_lmt_mg_in, sa2v_lmt_mg_out;
static sa2v_v2_item lmt_mi[SA2V_LMT_MAXD];
static int lmt_same(const sa2v_v2_item *a, const sa2v_v2_item *b) {
    return a->vb == b->vb && a->prim == b->prim && a->decl == b->decl && a->cb == b->cb && a->rsb == b->rsb && a->ssb == b->ssb &&
           a->texm == b->texm && a->stride == b->stride && !memcmp(a->tex, b->tex, sizeof a->tex);
}
static uint32_t lmt_merge(const sa2v_lmt_ord *o, uint32_t n, const uint32_t *dtex, uint32_t n_dtex) {
    sa2v_lbk_mt_items_ex(o, n, lmt_mi, 0, dtex, n_dtex);
    for (uint32_t i = 0; i < n; ) {                     /* one key group: insertion sort by (vb, start) */
        uint32_t j = i + 1u; while (j < n && o[j].key == o[i].key) j++;
        for (uint32_t a = i + 1u; a < j; a++) { sa2v_v2_item t = lmt_mi[a]; uint32_t b = a;
            while (b > i && (lmt_mi[b - 1u].vb > t.vb || (lmt_mi[b - 1u].vb == t.vb && lmt_mi[b - 1u].start > t.start))) { lmt_mi[b] = lmt_mi[b - 1u]; b--; }
            lmt_mi[b] = t; }
        i = j;
    }
    uint32_t w = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (w && lmt_mi[i].prim == 4u && lmt_same(&lmt_mi[w - 1u], &lmt_mi[i]) && lmt_mi[w - 1u].start + 3u * lmt_mi[w - 1u].count == lmt_mi[i].start) { lmt_mi[w - 1u].count += lmt_mi[i].count; continue; }
        lmt_mi[w++] = lmt_mi[i];
    }
    sa2v_lmt_mg_in += n; sa2v_lmt_mg_out += w;
    return w;
}
#define LMT_SH_MAXG 16u
#define LMT_SH_MAXD 1024u
static sa2v_v2_item lmt_sh_mi[LMT_SH_MAXD];
static sa2v_v2_sh   lmt_sh_cfg[LMT_SH_MAXG];
static uint16_t     lmt_sh_off[LMT_SH_MAXG], lmt_sh_cnt[LMT_SH_MAXG];
static uint32_t     lmt_sh_ng;

static uint32_t lmt_merge_into(const sa2v_lmt_ord *o, uint32_t n, sa2v_v2_item *dst, int is_sh, const uint32_t *dtex, uint32_t n_dtex) {
    sa2v_lbk_mt_items_ex(o, n, dst, is_sh, dtex, n_dtex);
    for (uint32_t i = 0; i < n; ) {
        uint32_t j = i + 1u; while (j < n && o[j].key == o[i].key) j++;
        for (uint32_t a = i + 1u; a < j; a++) {
            sa2v_v2_item t = dst[a]; uint32_t b = a;
            while (b > i && (dst[b - 1u].vb > t.vb || (dst[b - 1u].vb == t.vb && dst[b - 1u].start > t.start))) { dst[b] = dst[b - 1u]; b--; }
            dst[b] = t;
        }
        i = j;
    }
    uint32_t w = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (w && dst[i].prim == 4u && lmt_same(&dst[w - 1u], &dst[i]) && dst[w - 1u].start + 3u * dst[w - 1u].count == dst[i].start) { dst[w - 1u].count += dst[i].count; continue; }
        dst[w++] = dst[i];
    }
    sa2v_lmt_mg_in += n; sa2v_lmt_mg_out += w;
    return w;
}
static inline uint64_t lmt_c2_sig(const sa2v_lmt_shc *shc, uint32_t nshc, const lmt_ent *t) {
    const float cx = t->ent.c[0], cy = t->ent.c[1], cz = t->ent.c[2], ro = t->ent.r;
    uint64_t sig = 0; unsigned nsel = 0;
    for (uint32_t k = 0; k < nshc; k++) {
        const float dx = shc[k].x - cx, dy = shc[k].y - cy, dz = shc[k].z - cz;
        const float sum = shc[k].r + ro;
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (sum > 0.0f && d2 < sum * sum) {
            sig = (sig << 8) | (uint64_t)(k + 1u);
            if (++nsel >= 5u) break;
        }
    }
    return sig | ((uint64_t)nsel << 48);
}
static int lmt_gxm(const void *recp, uint32_t bytes, sa2v_v2_hdr *h, sa2v_v2_item *it, uint32_t *cur) {
    static sa2v_lmt_ord ord[SA2V_LMT_MAXD], tmp[SA2V_LMT_MAXD];
    static sa2v_lmt_ord sh_ord[LMT_SH_MAXD];
    static uint8_t sh_grp_of[LMT_SH_MAXD];
    static uint64_t sh_sigs[LMT_SH_MAXG];
    static uint32_t n; static uint64_t t0;
    const sa2v_lmt_rec *r = (const sa2v_lmt_rec *)recp;
    const uint32_t sh_bytes = (uint32_t)r->n_shc * (uint32_t)sizeof(sa2v_lmt_shc);
    const uint32_t dt_bytes = (uint32_t)r->n_dtex * 4u;
    const uint32_t *dtex = (r->n_dtex && bytes >= sizeof *r + 8u * r->nwords + sh_bytes + dt_bytes)
                         ? (const uint32_t *)(const void *)((const uint8_t *)(r + 1) + 8u * r->nwords + sh_bytes) : NULL;
    if (*cur == 0) {
        n = 0; lmt_sh_ng = 0; t0 = lmt_now();
        if (bytes < sizeof *r || r->nwords > NW || r->n_shc > SA2V_LMT_MAXSHC || r->n_dtex > SA2V_LMT_MAXDTEX ||
            bytes < sizeof *r + 8u * r->nwords + sh_bytes + dt_bytes + 2u * r->nver) {
            __atomic_store_n(&W.done, r->seq, __ATOMIC_RELEASE); return 0;
        }
        const uint32_t *L = (const uint32_t *)(r + 1), *X = L + r->nwords;
        uint32_t ents = 0, vis = 0;
        const sa2v_lc_snap *sp = &r->snap;
#if !defined(__arm__)
        sa2v_lc_snap ms; if (host_mut) { ms = r->snap; if (host_mut == 2) ms.dist *= 0.95f; else { uint32_t u; memcpy(&u, &ms.m[11], 4); u++; memcpy(&ms.m[11], &u, 4); } sp = &ms; }
#endif
        if (r->n_shc == 0u || r->mode == 2u) {
            n = gather(sp, L, X, r->nwords, ord, SA2V_LMT_MAXD, &ents, &vis, NULL, 0);
        } else {
            const sa2v_lmt_shc *shc = (const sa2v_lmt_shc *)(const void *)(X + r->nwords);
            const uint32_t sm = (sp->mode >> 1) & 1u;
            uint32_t sh_tot = 0, ng = 0;
            for (uint32_t w = 0; w < r->nwords; w++) {
                uint32_t bits = L[w] | X[w];
                while (bits) {
                    const uint32_t b = (uint32_t)__builtin_ctz(bits); bits &= bits - 1u;
                    const lmt_ent *t = &tab[(w << 5) | b];
                    ents++;
                    const int is_x = (X[w] >> b) & 1u;
                    if (!is_x) { if (sa2v_lc_classify(sp, &t->ent) != SA2V_LC_VISIBLE) continue; vis++; }
                    const uint32_t m = (t->ent.flags & 0x400000u) ? 0u : sm;
                    uint64_t sig = 0;
                    if (!is_x && !(t->ent.flags & 0x8000u) && (r->sh_both_m || !(t->ent.flags & 0x400000u)))
                        sig = lmt_c2_sig(shc, r->n_shc, t);
                    if (!sig) {
                        for (uint32_t k = 0; k < t->nd[m] && n < SA2V_LMT_MAXD; k++) {
                            const uint32_t di = (uint32_t)t->d0[m] + k;
                            ord[n].key = sa2v_lbk_mt_key(di); ord[n].didx = (uint16_t)di; n++;
                        }
                    } else {
                        uint32_t gi = 0;
                        while (gi < ng && sh_sigs[gi] != sig) gi++;
                        if (gi == ng) {
                            if (ng < LMT_SH_MAXG) {
                                sh_sigs[ng] = sig;
                                sa2v_v2_sh *cfg = &lmt_sh_cfg[ng];
                                memset(cfg, 0, sizeof *cfg);
                                const unsigned nsel = (unsigned)(sig >> 48);
                                cfg->nsel = (uint8_t)nsel;
                                for (unsigned sl = 0; sl < nsel; sl++) {
                                    const uint32_t ci = (uint32_t)((sig >> (8u * (nsel - 1u - sl))) & 0xFFu) - 1u;
                                    const uint8_t stg = r->sh_stg[sl];
                                    cfg->stage[sl] = stg;
                                    cfg->tex_mask |= (uint16_t)(1u << (unsigned)stg);
                                    if (shc[ci].ss_valid) {
                                        cfg->tex[sl] = shc[ci].tex;
                                        memcpy(cfg->ss[sl], shc[ci].ss, sizeof cfg->ss[sl]);
                                        cfg->ss_valid |= (uint8_t)(1u << sl);
                                    }
                                    if (shc[ci].cm_valid) {
                                        memcpy(cfg->proj[sl], shc[ci].proj, 48u);
                                        cfg->cm_valid |= (uint8_t)(1u << sl);
                                    }
                                }
                                ng++;
                            } else gi = LMT_SH_MAXG;
                        }
                        if (gi < ng && sh_tot + t->nd[m] <= LMT_SH_MAXD) {
                            for (uint32_t k = 0; k < t->nd[m]; k++) {
                                const uint32_t di = (uint32_t)t->d0[m] + k;
                                sh_ord[sh_tot].key = sa2v_lbk_mt_key(di);
                                sh_ord[sh_tot].didx = (uint16_t)di;
                                sh_grp_of[sh_tot] = (uint8_t)gi;
                                sh_tot++;
                            }
                        } else {
                            for (uint32_t k = 0; k < t->nd[m] && n < SA2V_LMT_MAXD; k++) {
                                const uint32_t di = (uint32_t)t->d0[m] + k;
                                ord[n].key = sa2v_lbk_mt_key(di); ord[n].didx = (uint16_t)di; n++;
                            }
                        }
                    }
                }
            }
            if (ng && sh_tot) {
                static sa2v_lmt_ord sh_tmp[LMT_SH_MAXD];
                uint32_t out_off = 0;
                for (uint32_t gi = 0; gi < ng; gi++) {
                    uint32_t gn = 0;
                    for (uint32_t j = 0; j < sh_tot; j++) if (sh_grp_of[j] == gi) tmp[gn++] = sh_ord[j];
                    lmt_sh_off[gi] = (uint16_t)out_off;
                    if (!gn) { lmt_sh_cnt[gi] = 0; continue; }
                    lmt_sort(tmp, sh_tmp, gn);
                    const uint32_t wn = sa2v_land_merge ? lmt_merge_into(tmp, gn, lmt_sh_mi + out_off, 1, dtex, r->n_dtex)
                                                        : (sa2v_lbk_mt_items_ex(tmp, gn, lmt_sh_mi + out_off, 1, dtex, r->n_dtex), gn);
                    lmt_sh_cnt[gi] = (uint16_t)wn;
                    out_off += wn;
                }
            }
            lmt_sh_ng = ng;
        }
        lmt_sort(ord, tmp, n);
        W.ents += ents; W.visible += vis;
        if (r->mode == 2) {   /* verify: compare with core 0's list, draw nothing */
            if (!r->ver_ok) W.ver_skip++;
            else {
                const uint8_t *v = (const uint8_t *)(r + 1) + 8u * r->nwords + sh_bytes + dt_bytes; uint32_t bad = n != r->nver, at = 0xFFFFFFFFu;
                for (uint32_t i = 0; i < n && i < r->nver; i++) { uint16_t d; memcpy(&d, v + 2u * i, 2); if (d != ord[i].didx) { bad++; if (at == 0xFFFFFFFFu) at = i; } }
                W.ver_rec++; W.ver_draws += r->nver;
                if (bad) { W.ver_bad_rec++; W.ver_bad_draws += bad; if (!W.have_bad) { W.have_bad = 1; W.bad_seq = r->seq; W.bad_n0 = r->nver; W.bad_n1 = n; W.bad_at = at; } }
            }
            n = 0; lmt_sh_ng = 0;
        }
        W.us_cls += lmt_now() - t0;
        if (sa2v_land_merge && n) { n = lmt_merge(ord, n, dtex, r->n_dtex); }
    }
    uint32_t phase = (*cur) >> 24, gi = ((*cur) >> 16) & 0xFFu, pos = (*cur) & 0xFFFFu;
    if (phase == 0u) {
        if (pos < n) {
            const uint32_t k = (n - pos < SA2V_V2_RUN) ? (n - pos) : SA2V_V2_RUN;
            memset(h, 0, sizeof *h);
            memcpy(h->cam, r->cam, sizeof h->cam); h->n = k;
            if (sa2v_land_merge) memcpy(it, lmt_mi + pos, k * sizeof *it);
            else sa2v_lbk_mt_items_ex(ord + pos, k, it, 0, dtex, r->n_dtex);
            pos += k;
            if (pos >= n) { phase = 1u; gi = 0u; pos = 0u; }
            *cur = (phase << 24) | (gi << 16) | pos;
            W.draws += k; W.runs++;
            return 1;
        }
        phase = 1u; gi = 0u; pos = 0u;
    }
    while (gi < lmt_sh_ng && pos >= lmt_sh_cnt[gi]) { gi++; pos = 0u; }
    if (gi < lmt_sh_ng) {
        const uint32_t rem = (uint32_t)lmt_sh_cnt[gi] - pos;
        const uint32_t k = (rem < SA2V_V2_RUN) ? rem : SA2V_V2_RUN;
        memset(h, 0, sizeof *h);
        memcpy(h->cam, r->cam, sizeof h->cam); h->n = k;
        const sa2v_v2_sh *sh_ptr = &lmt_sh_cfg[gi];
        memcpy(&h->pad[0], &sh_ptr, sizeof sh_ptr);
        h->pad[2] = SA2V_V2H_SH;
        memcpy(it, lmt_sh_mi + lmt_sh_off[gi] + pos, k * sizeof *it);
        pos += k;
        if (pos >= lmt_sh_cnt[gi]) { gi++; pos = 0u; }
        *cur = (1u << 24) | (gi << 16) | pos;
        W.draws += k; W.runs++;
        return 1;
    }
    W.records++; W.us_all += lmt_now() - t0; __atomic_store_n(&W.done, r->seq, __ATOMIC_RELEASE); return 0;
}

int sa2v_lmt_push(const float cam[16][4], const sa2v_lmt_ord *ver, uint32_t nver) {
    static union { sa2v_lmt_rec r; uint8_t b[sizeof(sa2v_lmt_rec) + 8u * NW + SA2V_LMT_MAXSHC * sizeof(sa2v_lmt_shc) + SA2V_LMT_MAXDTEX * 4u + 2u * SA2V_LMT_VER]; } u;
    uint32_t dt_buf[SA2V_LMT_MAXDTEX];
    const uint32_t ndt = sa2v_lbk_mt_dtex_copy(dt_buf);
    if (ndt == 0xFFFFFFFFu) return 0;
    sa2v_lmt_rec *r = &u.r;
    r->snap = P.snap; memcpy(r->cam, cam, sizeof r->cam);
    r->seq = S.pushed + 1u; r->mode = (uint32_t)P.mode; r->nwords = P.nwords; r->ver_ok = 0; r->nver = 0;
    r->n_shc = (P.mode == 1 && P.sh_c2) ? P.n_shc : 0u;
    r->sh_both_m = P.sh_both_m;
    memcpy(r->sh_stg, P.sh_stg, 5);
    r->n_dtex = (uint8_t)ndt;
    uint8_t *p = (uint8_t *)(r + 1);
    memcpy(p, P.L, 4u * P.nwords); p += 4u * P.nwords; memcpy(p, P.X, 4u * P.nwords); p += 4u * P.nwords;
    if (r->n_shc) {
        const size_t shb = (size_t)r->n_shc * sizeof(sa2v_lmt_shc);
        memcpy(p, P.shc, shb); p += shb;
    }
    if (ndt) {
        memcpy(p, dt_buf, ndt * 4u); p += ndt * 4u;
    }
    if (P.mode == 2 && nver <= SA2V_LMT_VER) { r->ver_ok = 1; r->nver = nver; for (uint32_t i = 0; i < nver; i++) memcpy(p + 2u * i, &ver[i].didx, 2); p += 2u * nver; }
#if !defined(__arm__)
    if (host_fail) return 0;
#endif
    if (!sa2v_d3d9_v2_land(lmt_gxm, r, (uint32_t)(p - u.b))) return 0;
    S.pushed = r->seq; S.records++; S.left += P.left; S.left_nd += P.left_nd;
    if (P.mode == 1) S.served++;
    return 1;
}

/* ============================================================================
 * Wave 27: Core 2 LANDMT offload for PC/DC LandManager (0x47C2E0 / 0x47C270)
 * Eliminates Core 0 lb_pass/lb_batch/lb_find(655KB)/lb_entry_culled overhead
 * AND adds exact Core 2 6-plane 0x42B400 frustum culling for baked PC/DC land!
 * ============================================================================ */
#define LM_MAXBL 256u
#define LM_MAXP2 512u
typedef struct {
    float cam[16][4];
    float camV[12], rn[3], fp[8];
    uint32_t seq, nwords, n_bl;
    uint8_t mbit, n_shc, sh_both_m, sh_stg[5], cull_ok, pad[3];
} lmt_lm_rec;
typedef struct {
    float cam[16][4];
    float camV[12], rn[3], fp[8];
    uint32_t seq, n_ent;
    uint8_t cull_ok, n_shc, sh_both_m, sh_stg[5], mbit, pad[3];
} lmt_lm_p2_rec;

static inline int lmt_finf(float v) { return v == v && v < 1e15f && v > -1e15f; }
static inline void lmt_pmulf(float a, float lo, float hi, float *o_lo, float *o_hi) {
    const float x = a * lo, y = a * hi;
    *o_lo = x < y ? x : y; *o_hi = x < y ? y : x;
}
static inline int lmt_42b400_culled(const float camV[12], const float rn[3], const float fp[8], const lmt_ent *t) {
    if (!t->cull_ok) return 0;
    const float P0 = t->obj_pos[0], P1 = t->obj_pos[1], P2 = t->obj_pos[2], cn = t->mdl_cn, rf = t->mdl_r;
#define LMT_PR_GT(a_lo, b_hi, ma, mb) ((a_lo) - (b_hi) > 1e-4f * ((ma) + (mb)) + 1e-20f)
    const float z0 = camV[8] * P0, z1 = camV[9] * P1, z2 = camV[10] * P2, z3 = camV[11];
    const float zt = z0 + z1 + z2 + z3, zB = rn[2] * cn;
    const float zm = 1e-4f * (__builtin_fabsf(z0) + __builtin_fabsf(z1) + __builtin_fabsf(z2) + __builtin_fabsf(z3) + zB) + 1e-20f;
    const float zlo = zt - zB - zm, zhi = zt + zB + zm;
    const float md = 1e-4f * (rf + __builtin_fabsf(zlo) + __builtin_fabsf(zhi));
    const float dl = rf - zhi - md, dh = rf - zlo + md, tl = -zhi - rf - md;
    if (LMT_PR_GT(fp[1], dh, __builtin_fabsf(fp[1]), __builtin_fabsf(dh))) return 1;
    if (LMT_PR_GT(tl, fp[0], __builtin_fabsf(tl), __builtin_fabsf(fp[0]))) return 1;
    const float x0 = camV[0] * P0, x1 = camV[1] * P1, x2 = camV[2] * P2, x3 = camV[3];
    const float xt = x0 + x1 + x2 + x3, xB = rn[0] * cn;
    const float xm = 1e-4f * (__builtin_fabsf(x0) + __builtin_fabsf(x1) + __builtin_fabsf(x2) + __builtin_fabsf(x3) + xB) + 1e-20f;
    const float xlo = xt - xB - xm, xhi = xt + xB + xm;
    float pl, ph, al, ah, ql, qh, bl, bh;
    lmt_pmulf(fp[6], xlo - rf, xhi - rf, &pl, &ph); lmt_pmulf(fp[2], dl, dh, &al, &ah);
    if (LMT_PR_GT(pl, ah, __builtin_fabsf(pl), __builtin_fabsf(ah))) return 1;
    lmt_pmulf(fp[6], xlo + rf, xhi + rf, &ql, &qh); lmt_pmulf(fp[3], dl, dh, &bl, &bh);
    if (LMT_PR_GT(bl, qh, __builtin_fabsf(bl), __builtin_fabsf(qh))) return 1;
    const float y0 = camV[4] * P0, y1 = camV[5] * P1, y2 = camV[6] * P2, y3 = camV[7];
    const float yt = y0 + y1 + y2 + y3, yB = rn[1] * cn;
    const float ym = 1e-4f * (__builtin_fabsf(y0) + __builtin_fabsf(y1) + __builtin_fabsf(y2) + __builtin_fabsf(y3) + yB) + 1e-20f;
    const float ylo = yt - yB - ym, yhi = yt + yB + ym;
    float ul, uh, cl, ch, wl, wh, el, eh;
    lmt_pmulf(fp[7], ylo + rf, yhi + rf, &ul, &uh); lmt_pmulf(fp[4], dl, dh, &cl, &ch);
    if (LMT_PR_GT(ul, ch, __builtin_fabsf(ul), __builtin_fabsf(ch))) return 1;
    lmt_pmulf(fp[7], ylo - rf, yhi - rf, &wl, &wh); lmt_pmulf(fp[5], dl, dh, &el, &eh);
    if (LMT_PR_GT(el, wh, __builtin_fabsf(el), __builtin_fabsf(wh))) return 1;
#undef LMT_PR_GT
    (void)ph; (void)al; (void)ql; (void)bh; (void)uh; (void)cl; (void)wl; (void)eh;
    return 0;
}
static inline uint8_t lmt_fill_cull_hdr(const uint8_t *g, const float camV[12], float rn[3], float fp[8]) {
    if (!(rd32(g + 0x025F02D8u) & 0x100u) || rdf(g + 0x008AF004u) != 0.0f) return 0u;
    for (int i = 0; i < 3; i++) {
        const float b0 = camV[4 * i], b1 = camV[4 * i + 1], b2 = camV[4 * i + 2], b3 = camV[4 * i + 3];
        if (!lmt_finf(b0) || !lmt_finf(b1) || !lmt_finf(b2) || !lmt_finf(b3)) return 0u;
        rn[i] = sqrtf(b0 * b0 + b1 * b1 + b2 * b2) * 1.0005f;
    }
    fp[0] = rdf(g + 0x02670560u); fp[1] = rdf(g + 0x02670564u);
    fp[2] = rdf(g + 0x02670568u); fp[3] = rdf(g + 0x0267056Cu);
    fp[4] = rdf(g + 0x02670570u); fp[5] = rdf(g + 0x02670574u);
    fp[6] = rdf(g + 0x02670300u); fp[7] = rdf(g + 0x02670304u);
    for (int i = 0; i < 8; i++) if (!lmt_finf(fp[i])) return 0u;
    return 1u;
}
static uint32_t lm_gen_seen;
static int rebuild_lm(const uint8_t *g, uint32_t tbl, uint32_t base, uint32_t count) {
    lmt_fence();
    if (count > SA2V_LMT_MAX) { TB.valid = 0; return 0; }
    if (count > tab_cap) {
        lmt_ent *nt = (lmt_ent *)realloc(tab, (count + 64u) * sizeof *tab);
        if (!nt) { TB.valid = 0; return 0; }
        tab = nt; tab_cap = count + 64u;
    }
    memset(tab, 0, count * sizeof *tab);
    TB.table = tbl; TB.base = base; TB.kind = 2u; TB.count = count; TB.first = base; TB.step = 0x20u;
    for (uint32_t i = 0; i < count; i++) {
        lmt_ent *t = &tab[i];
        const uint32_t col = base + 0x20u * i;
        t->ent.addr = col;
        t->ent.c[0] = rdf(g + col); t->ent.c[1] = rdf(g + col + 4u); t->ent.c[2] = rdf(g + col + 8u);
        t->ent.r = rdf(g + col + 0x0Cu);
        const uint32_t obj = rd32(g + col + 0x10u);
        const uint32_t fl  = rd32(g + col + 0x1Cu);
        t->ent.obj = obj; t->ent.flags = fl;
        t->cls = (uint8_t)(((fl >> 15) & 1u) | ((fl >> 21) & 2u));
        const uint32_t mdl = (obj >= 0x10000u && obj < 0x0BF00000u) ? rd32(g + obj + 4u) : 0u;
        t->ent.model = mdl;
        raw_get(t->raw, g, col, 0);
        int big = 0;
        for (int a = 0; a < 3; a++) big |= !(t->ent.c[a] > -1e6f && t->ent.c[a] < 1e6f);
        big |= !(t->ent.r > -1e6f && t->ent.r < 1e6f);
        t->st = big ? ST_BIG : 0;
        if (obj >= 0x10000u && obj < 0x0BF00000u && mdl >= 0x10000u && mdl < 0x0BF00000u) {
            memcpy(t->obj_pos_raw, g + obj + 8u, 12);
            t->obj_pos[0] = rdf(g + obj + 8u); t->obj_pos[1] = rdf(g + obj + 0x0Cu); t->obj_pos[2] = rdf(g + obj + 0x10u);
            uint16_t nop, ntr;
            memcpy(&nop, g + mdl + 0x10u, 2); memcpy(&ntr, g + mdl + 0x12u, 2);
            t->mdl_nop = nop; t->mdl_ntr = ntr;
            const float c0 = rdf(g + mdl + 0x14u), c1 = rdf(g + mdl + 0x18u), c2 = rdf(g + mdl + 0x1Cu), rf = rdf(g + mdl + 0x20u);
            if (rf > 0.0f && lmt_finf(rf) && lmt_finf(t->obj_pos[0]) && lmt_finf(t->obj_pos[1]) && lmt_finf(t->obj_pos[2]) &&
                lmt_finf(c0) && lmt_finf(c1) && lmt_finf(c2)) {
                t->mdl_cn = sqrtf(c0 * c0 + c1 * c1 + c2 * c2);
                t->mdl_r = rf;
                t->cull_ok = 1u;
            }
        }
        refresh(i);
    }
    TB.valid = 1; TB.full = 0; TB.nd = 0; S.rebuilds++;
    return 1;
}
static int lm_ensure_table(const uint8_t *g) {
    const uint32_t gnow = sa2v_lbk_mt_v2gen();
    if (gnow != lm_gen_seen) { lmt_fence(); TB.valid = 0; lm_gen_seen = gnow; }
    const uint32_t tbl = rd32(g + 0x019459DCu);
    if (tbl < 0x10000u || tbl >= 0x0BF00000u) return 0;
    int16_t c0, c2;
    memcpy(&c0, g + tbl, 2); memcpy(&c2, g + tbl + 2u, 2);
    const int32_t cnt = (c2 < 0) ? (int32_t)c0 : (int32_t)c2;
    const uint32_t base = rd32(g + tbl + 0x10u);
    if (cnt <= 0 || (uint32_t)cnt > SA2V_LMT_MAX || base < 0x10000u || base >= 0x0BF00000u) return 0;
    if (!TB.valid || TB.kind != 2u || TB.table != tbl || TB.base != base || TB.count != (uint32_t)cnt)
        return rebuild_lm(g, tbl, base, (uint32_t)cnt);
    if (TB.full) { for (uint32_t i = 0; i < TB.count; i++) refresh(i); TB.full = 0; TB.nd = 0; }
    else if (TB.nd) { for (unsigned k = 0; k < TB.nd; k++) { const uint32_t i = idx_of(TB.dirty[k]); if (i != 0xFFFFFFFFu) refresh(i); } TB.nd = 0; }
    return 1;
}
static int lmt_lm_gxm(const void *recp, uint32_t bytes, sa2v_v2_hdr *h, sa2v_v2_item *it, uint32_t *cur) {
    static sa2v_lmt_ord ord[SA2V_LMT_MAXD], tmp[SA2V_LMT_MAXD], bl_ord[SA2V_LMT_MAXD];
    static sa2v_lmt_ord sh_ord[LMT_SH_MAXD];
    static uint8_t sh_grp_of[LMT_SH_MAXD];
    static uint64_t sh_sigs[LMT_SH_MAXG];
    static uint32_t n, nbl; static uint64_t t0;
    const lmt_lm_rec *r = (const lmt_lm_rec *)recp;
    if (*cur == 0) {
        n = 0; nbl = 0; lmt_sh_ng = 0; t0 = lmt_now();
        const uint32_t sh_bytes = (uint32_t)r->n_shc * (uint32_t)sizeof(sa2v_lmt_shc);
        if (bytes < sizeof *r || r->nwords > NW || r->n_bl > LM_MAXBL || r->n_shc > SA2V_LMT_MAXSHC ||
            bytes < sizeof *r + 4u * r->nwords + 2u * r->n_bl + sh_bytes) {
            __atomic_store_n(&W.done, r->seq, __ATOMIC_RELEASE); return 0;
        }
        const uint32_t *L = (const uint32_t *)(r + 1);
        const sa2v_lmt_shc *shc = (const sa2v_lmt_shc *)(const void *)(L + r->nwords);
        const uint16_t *bl = (const uint16_t *)(const void *)((const uint8_t *)shc + sh_bytes);
        const uint32_t m = r->mbit & 1u;
        uint32_t ents = 0, vis = 0, sh_tot = 0, ng = 0;
        for (uint32_t w = 0; w < r->nwords; w++) {
            uint32_t bits = L[w];
            while (bits) {
                const uint32_t b = (uint32_t)__builtin_ctz(bits); bits &= bits - 1u;
                const lmt_ent *t = &tab[(w << 5) | b];
                ents++;
                if (r->cull_ok && lmt_42b400_culled(r->camV, r->rn, r->fp, t)) continue;
                vis++;
                uint64_t sig = 0;
                if (r->n_shc && !(t->ent.flags & 0x8000u)) sig = lmt_c2_sig(shc, r->n_shc, t);
                if (!sig) {
                    for (uint32_t k = 0; k < t->nd[m] && n < SA2V_LMT_MAXD; k++) {
                        const uint32_t di = (uint32_t)t->d0[m] + k;
                        ord[n].key = sa2v_lbk_mt_key(di); ord[n].didx = (uint16_t)di; n++;
                    }
                } else {
                    uint32_t gi = 0;
                    while (gi < ng && sh_sigs[gi] != sig) gi++;
                    if (gi == ng) {
                        if (ng < LMT_SH_MAXG) {
                            sh_sigs[ng] = sig;
                            sa2v_v2_sh *cfg = &lmt_sh_cfg[ng];
                            memset(cfg, 0, sizeof *cfg);
                            const unsigned nsel = (unsigned)(sig >> 48);
                            cfg->nsel = (uint8_t)nsel;
                            for (unsigned sl = 0; sl < nsel; sl++) {
                                const uint32_t ci = (uint32_t)((sig >> (8u * (nsel - 1u - sl))) & 0xFFu) - 1u;
                                const uint8_t stg = r->sh_stg[sl];
                                cfg->stage[sl] = stg;
                                cfg->tex_mask |= (uint16_t)(1u << (unsigned)stg);
                                if (shc[ci].ss_valid) {
                                    cfg->tex[sl] = shc[ci].tex;
                                    memcpy(cfg->ss[sl], shc[ci].ss, sizeof cfg->ss[sl]);
                                    cfg->ss_valid |= (uint8_t)(1u << sl);
                                }
                                if (shc[ci].cm_valid) {
                                    memcpy(cfg->proj[sl], shc[ci].proj, 48u);
                                    cfg->cm_valid |= (uint8_t)(1u << sl);
                                }
                            }
                            ng++;
                        } else gi = LMT_SH_MAXG;
                    }
                    if (gi < ng && sh_tot + t->nd[m] <= LMT_SH_MAXD) {
                        for (uint32_t k = 0; k < t->nd[m]; k++) {
                            const uint32_t di = (uint32_t)t->d0[m] + k;
                            sh_ord[sh_tot].key = sa2v_lbk_mt_key(di); sh_ord[sh_tot].didx = (uint16_t)di;
                            sh_grp_of[sh_tot] = (uint8_t)gi; sh_tot++;
                        }
                    } else {
                        for (uint32_t k = 0; k < t->nd[m] && n < SA2V_LMT_MAXD; k++) {
                            const uint32_t di = (uint32_t)t->d0[m] + k;
                            ord[n].key = sa2v_lbk_mt_key(di); ord[n].didx = (uint16_t)di; n++;
                        }
                    }
                }
            }
        }
        for (uint32_t bi = 0; bi < r->n_bl; bi++) {
            const lmt_ent *t = &tab[bl[bi]];
            ents++;
            if (r->cull_ok && lmt_42b400_culled(r->camV, r->rn, r->fp, t)) continue;
            vis++;
            for (uint32_t k = 0; k < t->nd[m] && nbl < SA2V_LMT_MAXD; k++) {
                const uint32_t di = (uint32_t)t->d0[m] + k;
                bl_ord[nbl].key = 0; bl_ord[nbl].didx = (uint16_t)di; nbl++;
            }
        }
        if (ng && sh_tot) {
            static sa2v_lmt_ord sh_tmp[LMT_SH_MAXD];
            uint32_t out_off = 0;
            for (uint32_t gi = 0; gi < ng; gi++) {
                uint32_t gn = 0;
                for (uint32_t j = 0; j < sh_tot; j++) if (sh_grp_of[j] == gi) tmp[gn++] = sh_ord[j];
                lmt_sh_off[gi] = (uint16_t)out_off;
                if (!gn) { lmt_sh_cnt[gi] = 0; continue; }
                lmt_sort(tmp, sh_tmp, gn);
                const uint32_t wn = sa2v_land_merge ? lmt_merge_into(tmp, gn, lmt_sh_mi + out_off, 1, NULL, 0u)
                                                    : (sa2v_lbk_mt_items_sh(tmp, gn, lmt_sh_mi + out_off), gn);
                lmt_sh_cnt[gi] = (uint16_t)wn;
                out_off += wn;
            }
        }
        lmt_sh_ng = ng;
        lmt_sort(ord, tmp, n);
        W.ents += ents; W.visible += vis; W.us_cls += lmt_now() - t0;
        if (sa2v_land_merge && n) n = lmt_merge(ord, n, NULL, 0u);
    }
    uint32_t phase = (*cur) >> 24, gi = ((*cur) >> 16) & 0xFFu, pos = (*cur) & 0xFFFFu;
    if (phase == 0u) {
        if (pos < n) {
            const uint32_t k = (n - pos < SA2V_V2_RUN) ? (n - pos) : SA2V_V2_RUN;
            memset(h, 0, sizeof *h); memcpy(h->cam, r->cam, sizeof h->cam); h->n = k;
            if (sa2v_land_merge) memcpy(it, lmt_mi + pos, k * sizeof *it);
            else sa2v_lbk_mt_items(ord + pos, k, it);
            pos += k; if (pos >= n) { phase = 1u; gi = 0u; pos = 0u; }
            *cur = (phase << 24) | (gi << 16) | pos;
            W.draws += k; W.runs++; return 1;
        }
        phase = 1u; gi = 0u; pos = 0u;
    }
    if (phase == 1u) {
        while (gi < lmt_sh_ng && pos >= lmt_sh_cnt[gi]) { gi++; pos = 0u; }
        if (gi < lmt_sh_ng) {
            const uint32_t rem = (uint32_t)lmt_sh_cnt[gi] - pos;
            const uint32_t k = (rem < SA2V_V2_RUN) ? rem : SA2V_V2_RUN;
            memset(h, 0, sizeof *h); memcpy(h->cam, r->cam, sizeof h->cam); h->n = k;
            const sa2v_v2_sh *sh_ptr = &lmt_sh_cfg[gi];
            memcpy(&h->pad[0], &sh_ptr, sizeof sh_ptr); h->pad[2] = SA2V_V2H_SH;
            memcpy(it, lmt_sh_mi + lmt_sh_off[gi] + pos, k * sizeof *it);
            pos += k; if (pos >= lmt_sh_cnt[gi]) { gi++; pos = 0u; }
            *cur = (1u << 24) | (gi << 16) | pos;
            W.draws += k; W.runs++; return 1;
        }
        phase = 2u; pos = 0u;
    }
    if (phase == 2u && pos < nbl) {
        const uint32_t k = (nbl - pos < SA2V_V2_RUN) ? (nbl - pos) : SA2V_V2_RUN;
        memset(h, 0, sizeof *h); memcpy(h->cam, r->cam, sizeof h->cam); h->n = k;
        sa2v_lbk_mt_items(bl_ord + pos, k, it);
        pos += k;
        *cur = (2u << 24) | pos;
        W.draws += k; W.runs++; return 1;
    }
    W.records++; W.us_all += lmt_now() - t0; __atomic_store_n(&W.done, r->seq, __ATOMIC_RELEASE); return 0;
}
static int lmt_lm_p2_gxm(const void *recp, uint32_t bytes, sa2v_v2_hdr *h, sa2v_v2_item *it, uint32_t *cur) {
    static sa2v_lmt_ord p2_ord[SA2V_LMT_MAXD];
    static uint8_t p2_gi[SA2V_LMT_MAXD];   /* 0xFF = unshadowed, else index into p2_sh_cfg[] */
    static sa2v_v2_sh p2_sh_cfg[LMT_SH_MAXG];
    static uint64_t p2_sh_sigs[LMT_SH_MAXG];
    static uint32_t np2; static uint64_t t0;
    const lmt_lm_p2_rec *r = (const lmt_lm_p2_rec *)recp;
    if (*cur == 0) {
        np2 = 0; t0 = lmt_now();
        const uint32_t sh_bytes = (uint32_t)r->n_shc * (uint32_t)sizeof(sa2v_lmt_shc);
        if (bytes < sizeof *r || r->n_ent > LM_MAXP2 || r->n_shc > SA2V_LMT_MAXSHC ||
            bytes < sizeof *r + sh_bytes + 2u * r->n_ent) {
            __atomic_store_n(&W.done, r->seq, __ATOMIC_RELEASE); return 0;
        }
        const sa2v_lmt_shc *shc = (const sa2v_lmt_shc *)(const void *)(r + 1);
        const uint16_t *idx = (const uint16_t *)(const void *)((const uint8_t *)shc + sh_bytes);
        uint32_t vis = 0, ng = 0;
        for (uint32_t i = 0; i < r->n_ent; i++) {
            const lmt_ent *t = &tab[idx[i]];
            if (r->cull_ok && lmt_42b400_culled(r->camV, r->rn, r->fp, t)) continue;
            vis++;
            uint8_t gi_val = 0xFFu;
            if (r->n_shc && !(t->ent.flags & 0x8000u)) {
                const uint64_t sig = lmt_c2_sig(shc, r->n_shc, t);
                if (sig) {
                    uint32_t gi = 0;
                    while (gi < ng && p2_sh_sigs[gi] != sig) gi++;
                    if (gi == ng && ng < LMT_SH_MAXG) {
                        p2_sh_sigs[ng] = sig;
                        sa2v_v2_sh *cfg = &p2_sh_cfg[ng];
                        memset(cfg, 0, sizeof *cfg);
                        const unsigned nsel = (unsigned)(sig >> 48);
                        cfg->nsel = (uint8_t)nsel;
                        for (unsigned sl = 0; sl < nsel; sl++) {
                            const uint32_t ci = (uint32_t)((sig >> (8u * (nsel - 1u - sl))) & 0xFFu) - 1u;
                            const uint8_t stg = r->sh_stg[sl];
                            cfg->stage[sl] = stg;
                            cfg->tex_mask |= (uint16_t)(1u << (unsigned)stg);
                            if (shc[ci].ss_valid) {
                                cfg->tex[sl] = shc[ci].tex;
                                memcpy(cfg->ss[sl], shc[ci].ss, sizeof cfg->ss[sl]);
                                cfg->ss_valid |= (uint8_t)(1u << sl);
                            }
                            if (shc[ci].cm_valid) {
                                memcpy(cfg->proj[sl], shc[ci].proj, 48u);
                                cfg->cm_valid |= (uint8_t)(1u << sl);
                            }
                        }
                        ng++;
                    }
                    if (gi < ng) gi_val = (uint8_t)gi;
                }
            }
            const uint32_t m2 = r->mbit & 1u;
            for (uint32_t k = 0; k < t->nd_p2[m2] && np2 < SA2V_LMT_MAXD; k++) {
                p2_ord[np2].key = 0; p2_ord[np2].didx = (uint16_t)((uint32_t)t->d0_p2[m2] + k);
                p2_gi[np2] = gi_val;
                np2++;
            }
        }
        W.ents += r->n_ent; W.visible += vis; W.us_cls += lmt_now() - t0;
    }
    const uint32_t pos = *cur;
    if (pos < np2) {
        const uint8_t g0 = p2_gi[pos];
        uint32_t k = 1u;
        while (pos + k < np2 && k < SA2V_V2_RUN && p2_gi[pos + k] == g0) k++;
        memset(h, 0, sizeof *h); memcpy(h->cam, r->cam, sizeof h->cam); h->n = k;
        if (g0 == 0xFFu) {
            sa2v_lbk_mt_items(p2_ord + pos, k, it);
        } else {
            const sa2v_v2_sh *sh_ptr = &p2_sh_cfg[g0];
            memcpy(&h->pad[0], &sh_ptr, sizeof sh_ptr); h->pad[2] = SA2V_V2H_SH;
            sa2v_lbk_mt_items_sh(p2_ord + pos, k, it);
        }
        *cur = pos + k;
        W.draws += k; W.runs++; return 1;
    }
    W.records++; W.us_all += lmt_now() - t0; __atomic_store_n(&W.done, r->seq, __ATOMIC_RELEASE); return 0;
}
int sa2v_lmt_lm_pass1(void *s, uint8_t *g, uint32_t list, int32_t n, uint16_t *stock_i, int32_t stock_cap) {
    if (sa2v_land_mt != 1 || sa2v_land_bake != 1 || !sa2v_rv2n || !sa2v_d3d9_v2_land_ok()) return -1;
    if (n <= 0 || n > 1024 || !rd32(g + 0x01A5A2D8u)) return -1;
    int16_t cn = 0, sel = 0;
    memcpy(&cn, g + 0x01A5A3ECu, 2); memcpy(&sel, g + 0x01A5A3F0u, 2);
    uint8_t cas_k[SA2V_LMT_MAXSHC]; uint32_t ncas = 0; int cas_over = 0;
    for (int32_t k = 0; k < (int32_t)cn && k < 256; k++) {
        if (!g[0x019ED3F8u + 0x20u * (uint32_t)k]) continue;
        if (ncas < SA2V_LMT_MAXSHC) cas_k[ncas++] = (uint8_t)k; else { cas_over = 1; break; }
    }
    if (cas_over || (ncas > 0u && sel != 0)) return -1;
    static union { lmt_lm_rec r; uint8_t b[sizeof(lmt_lm_rec) + 4u * NW + SA2V_LMT_MAXSHC * sizeof(sa2v_lmt_shc) + 2u * LM_MAXBL]; } u;
    lmt_lm_rec *r = &u.r;
    uint32_t mode_val = 0;
    if (!sa2v_lbk_mt_lm_prep(s, g, 1, n, r->cam, r->camV, &mode_val)) return -1;
    if (!lm_ensure_table(g)) return -1;
    sa2v_lmt_shc shc[SA2V_LMT_MAXSHC]; uint8_t sh_stg[5] = {0}, sh_both = 0;
    const int sh_c2 = (ncas == 0u) ? 1 : sa2v_lbk_mt_sh_prep(g, mode_val, ncas, cas_k, shc, sh_stg, &sh_both);
    const uint32_t nwords = (TB.count + 31u) >> 5;
    static uint32_t L[NW];
    memset(L, 0, 4u * nwords);
    uint16_t bl_rev[LM_MAXBL], stock_rev[1024];
    uint32_t n_bl = 0, served = 0, dr_served = 0;
    int32_t n_stock = 0, last[4] = { -1, -1, -1, -1 };
    uint32_t seen_cls = 0;
    const uint32_t m = (mode_val >> 1) & 1u;
    for (int32_t i = n - 1; i >= 0; i--) {
        const uint32_t col = rd32(g + list + 4u * (uint32_t)i);
        const uint32_t off = col - TB.first;
        const int in_tb = (col >= TB.first && !(off & 0x1Fu) && (off >> 5) < TB.count);
        const lmt_ent *t = in_tb ? &tab[off >> 5] : NULL;
        const int unchanged = in_tb && !raw_changed(t, g, col, 0);
        const uint32_t fl = unchanged ? t->ent.flags : rd32(g + col + 0x1Cu);
        const uint32_t cls = unchanged ? t->cls : (((fl >> 15) & 1u) | ((fl >> 21) & 2u));
        if (!(seen_cls & (1u << cls))) { seen_cls |= (1u << cls); last[cls] = i; }
        /* Wave 33: drop is_tail stock walk for already-baked Pass 1 entries (matrix/flags/sel all restored by caller) */
        if (unchanged && !(fl & 0x400000u) && t->ent.model &&
            rd32(g + t->ent.obj + 4u) == t->ent.model &&
            (((rd32(g + t->ent.obj + 8u) ^ t->obj_pos_raw[0]) | (rd32(g + t->ent.obj + 0x0Cu) ^ t->obj_pos_raw[1]) | (rd32(g + t->ent.obj + 0x10u) ^ t->obj_pos_raw[2])) == 0u)) {
            if ((t->st_m[m] & ST_SERVE) && t->mode[m] == mode_val && (ncas == 0u || (fl & 0x8000u) || sh_c2)) {
                const uint32_t idx = off >> 5;
                L[idx >> 5] |= 1u << (idx & 31u);
                served++; dr_served += t->nd[m];
                continue;
            }
            if ((t->st_m[m] & ST_SERVE_BL) && t->mode[m] == mode_val && n_bl < LM_MAXBL && (ncas == 0u || (fl & 0x8000u))) {
                bl_rev[n_bl++] = (uint16_t)(off >> 5);
                served++; dr_served += t->nd[m];
                continue;
            }
            if (t->mdl_nop == 0u) continue;
        }
        if (n_stock < stock_cap) stock_rev[n_stock++] = (uint16_t)i;
    }
    sa2v_lbk_mt_lm_set_last(last);
    S.passes++;
    if (served > 0u) {
        r->cull_ok = lmt_fill_cull_hdr(g, r->camV, r->rn, r->fp);
        r->seq = S.pushed + 1u; r->nwords = nwords; r->n_bl = n_bl;
        r->mbit = (uint8_t)m; r->n_shc = (sh_c2 && ncas > 0u) ? (uint8_t)ncas : 0u;
        r->sh_both_m = sh_both; memcpy(r->sh_stg, sh_stg, 5);
        uint8_t *p = (uint8_t *)(r + 1);
        memcpy(p, L, 4u * nwords); p += 4u * nwords;
        if (r->n_shc) { memcpy(p, shc, (size_t)r->n_shc * sizeof(sa2v_lmt_shc)); p += (size_t)r->n_shc * sizeof(sa2v_lmt_shc); }
        for (uint32_t k = 0; k < n_bl; k++) { const uint16_t v = bl_rev[n_bl - 1u - k]; memcpy(p + 2u * k, &v, 2); }
        p += 2u * n_bl;
        if (!sa2v_d3d9_v2_land(lmt_lm_gxm, r, (uint32_t)(p - u.b))) return -1;
        S.pushed = r->seq; S.records++; S.served++; S.left += served; S.left_nd += dr_served;
        sa2v_lbk_mt_lm_note(served, dr_served, 0);
        if (ncas > 0u) { uint16_t z = 0; memcpy(g + 0x01A5A3F0u, &z, 2); }
    }
    for (int32_t k = 0; k < n_stock; k++) stock_i[k] = stock_rev[n_stock - 1 - k];
    return n_stock;
}
static struct {
    int on, ncas, sh_c2;
    uint32_t mode_val;
    int32_t last[4];
    float cas[64][4];
    sa2v_lmt_shc shc[SA2V_LMT_MAXSHC];
    lmt_lm_p2_rec hdr;
    uint16_t idx[LM_MAXP2];
    uint32_t cnt, dr_cnt;
} LM2;
static void lm_p2_flush(void) {
    if (!LM2.cnt) return;
    static union { lmt_lm_p2_rec r; uint8_t b[sizeof(lmt_lm_p2_rec) + SA2V_LMT_MAXSHC * sizeof(sa2v_lmt_shc) + 2u * LM_MAXP2]; } u;
    u.r = LM2.hdr;
    u.r.seq = S.pushed + 1u;
    u.r.n_ent = LM2.cnt;
    uint8_t *p = (uint8_t *)(&u.r + 1);
    if (u.r.n_shc) { memcpy(p, LM2.shc, (size_t)u.r.n_shc * sizeof(sa2v_lmt_shc)); p += (size_t)u.r.n_shc * sizeof(sa2v_lmt_shc); }
    memcpy(p, LM2.idx, 2u * LM2.cnt); p += 2u * LM2.cnt;
    if (sa2v_d3d9_v2_land(lmt_lm_p2_gxm, &u.r, (uint32_t)(p - u.b))) {
        S.pushed = u.r.seq; S.records++; S.left += LM2.cnt; S.left_nd += LM2.dr_cnt;
        sa2v_lbk_mt_lm_note(LM2.cnt, LM2.dr_cnt, 1);
    }
    LM2.cnt = 0; LM2.dr_cnt = 0;
}
int sa2v_lmt_lm_p2_begin(void *s, uint8_t *g, uint32_t list, int32_t n) {
    LM2.on = 0; LM2.cnt = 0; LM2.dr_cnt = 0; LM2.sh_c2 = 0;
    if (sa2v_land_mt != 1 || sa2v_land_bake != 1 || !sa2v_rv2n || !sa2v_d3d9_v2_land_ok()) return 0;
    if (n <= 1 || n > 1024 || !rd32(g + 0x01A5A2D8u)) return 0;
    if (!sa2v_lbk_mt_lm_prep(s, g, 2, n, LM2.hdr.cam, LM2.hdr.camV, &LM2.mode_val)) return 0;
    if (!lm_ensure_table(g)) return 0;
    LM2.hdr.cull_ok = lmt_fill_cull_hdr(g, LM2.hdr.camV, LM2.hdr.rn, LM2.hdr.fp);
    LM2.hdr.n_shc = 0u; LM2.hdr.sh_both_m = 0u; memset(LM2.hdr.sh_stg, 0, 5);
    LM2.hdr.mbit = (uint8_t)((LM2.mode_val >> 1) & 1u);
    for (int k = 0; k < 4; k++) LM2.last[k] = -1;
    uint32_t seen = 0;
    for (int32_t i = n - 1; i >= 0 && seen != 0xFu; i--) {
        const uint32_t col = rd32(g + list + 4u * (uint32_t)i);
        const uint32_t fl = rd32(g + col + 0x1Cu);
        const uint32_t cls = ((fl >> 15) & 1u) | ((fl >> 21) & 2u);
        if (!(seen & (1u << cls))) { seen |= 1u << cls; LM2.last[cls] = i; }
    }
    sa2v_lbk_mt_lm_set_last(LM2.last);
    LM2.ncas = 0;
    int16_t cn = 0, sel = 0; memcpy(&cn, g + 0x01A5A3ECu, 2); memcpy(&sel, g + 0x01A5A3F0u, 2);
    uint8_t cas_k[SA2V_LMT_MAXSHC]; uint32_t ncas_c2 = 0; int cas_over = 0;
    for (int32_t k = 0; k < (int32_t)cn && k < 256 && LM2.ncas < 64; k++) {
        const uint8_t *c = g + 0x019ED3F8u + 0x20u * (uint32_t)k;
        if (!c[0]) continue;
        LM2.cas[LM2.ncas][0] = rdf(c + 4); LM2.cas[LM2.ncas][1] = rdf(c + 8);
        LM2.cas[LM2.ncas][2] = rdf(c + 12); LM2.cas[LM2.ncas][3] = rdf(c + 16) + 1.0f;
        LM2.ncas++;
        if (ncas_c2 < SA2V_LMT_MAXSHC) cas_k[ncas_c2++] = (uint8_t)k; else cas_over = 1;
    }
    if (LM2.ncas == 0) {
        LM2.sh_c2 = 1;
    } else if (!cas_over && sel == 0) {
        LM2.sh_c2 = sa2v_lbk_mt_sh_prep(g, LM2.mode_val, ncas_c2, cas_k, LM2.shc, LM2.hdr.sh_stg, &LM2.hdr.sh_both_m);
        if (LM2.sh_c2) LM2.hdr.n_shc = (uint8_t)ncas_c2;
    }
    LM2.on = 1;
    return 1;
}
int sa2v_lmt_lm_p2_entry(uint8_t *g, uint32_t col, int32_t i, int32_t n) {
    (void)i; (void)n;
    if (!LM2.on) return 0;
    const uint32_t off = col - TB.first;
    if (col >= TB.first && !(off & 0x1Fu) && (off >> 5) < TB.count) {
        const uint32_t idx = off >> 5;
        const lmt_ent *t = &tab[idx];
        if (!raw_changed(t, g, col, 0) && t->ent.model && rd32(g + t->ent.obj + 4u) == t->ent.model) {
            /* Wave 33/39: skip opaque-only entries immediately; key Pass 2 on fog-mode bit m2 */
            if (t->mdl_ntr == 0u) return 1;
            const uint32_t m2 = LM2.hdr.mbit & 1u;
            if (!(t->ent.flags & 0x400000u) && (t->st_p2[m2] & ST_SERVE) && t->mode_p2[m2] == LM2.mode_val &&
                (((rd32(g + t->ent.obj + 8u) ^ t->obj_pos_raw[0]) | (rd32(g + t->ent.obj + 0x0Cu) ^ t->obj_pos_raw[1]) | (rd32(g + t->ent.obj + 0x10u) ^ t->obj_pos_raw[2])) == 0u)) {
                int sh = 0;
                if (!(t->ent.flags & 0x8000u) && LM2.ncas > 0 && !LM2.sh_c2) {
                    if (LM2.ncas >= 64) sh = 1;
                    else {
                        const float cx = t->ent.c[0], cy = t->ent.c[1], cz = t->ent.c[2], R = t->ent.r;
                        for (int k = 0; k < LM2.ncas; k++) {
                            const float dx = LM2.cas[k][0] - cx, dy = LM2.cas[k][1] - cy, dz = LM2.cas[k][2] - cz, ss = LM2.cas[k][3] + R;
                            if (!(dx * dx + dy * dy + dz * dz > ss * ss)) { sh = 1; break; }
                        }
                    }
                }
                if (!sh) {
                    if (LM2.cnt >= LM_MAXP2) lm_p2_flush();
                    LM2.idx[LM2.cnt++] = (uint16_t)idx;
                    LM2.dr_cnt += t->nd_p2[m2];
                    if (LM2.ncas > 0) { uint16_t z = 0; memcpy(g + 0x01A5A3F0u, &z, 2); }
                    return 1;
                }
            }
        }
    }
    lm_p2_flush();
    return 0;
}
void sa2v_lmt_lm_p2_end(void) {
    if (!LM2.on) return;
    lm_p2_flush();
    LM2.on = 0;
}

/* ---- land_hide_test (mech-drawjob section 8, 2026-12-10): TEST ONLY, run.cfg land_hide_test=0 (default: nothing changes) / 1 ----
 * 1: the LandTable display 0x492970 treats the entries in a hard-coded list as culled (the game's own "not visible" exit), on every path:
 *    core 0 (body_492970 before the land_mt / frustum / bake tests) and the land_mt skip walks (not left to the GXM thread). The list is the IG
 *    spot's entries (opaque-only models) whose every draw pixcov (tools/gpu2/pixcov.py) found fully hidden behind depth at the census frame
 *    (docs/MECH_DRAWJOB_20261210.md section 8). Only for a GPUTIMER A/B at that spot: elsewhere the hidden pieces CAN be visible (holes).
 *    Key = the entry's centre (3 float bit patterns) + radius, so it matches the same stage data on the host and the Vita whatever the heap does.
 * 9 (host only): log "LHT f=<present> d=<draw counter> e=<entry> ..." for every entry core 0 visits in presents [SA2V_LHT_FROM, SA2V_LHT_TO],
 *    plus "LHT end" at each loop end: the census joins it with a recorded stream's draws (tools/mechdraw/lht_join.py). */
int sa2v_land_hide_test;
static const uint32_t lht_list[][4] = {
#include "sa2v_landhide_ig.inc"
    { 0u, 0u, 0u, 0u }
};
static const uint32_t lht_list_sh[][4] = {   /* hunt-sh 12-11: Security Hall spot 4 list (zone 1 below), same format */
#include "sa2v_landhide_sh.inc"
    { 0u, 0u, 0u, 0u }
};
/* zones (hunt-sh 12-11 generalisation of the IG gate; zone 0 is mech-drawjob's IG zone unchanged): level, player-1 centre, radius, list */
static const struct { int16_t lvl; float x, y, z, r; const uint32_t (*list)[4]; unsigned n; } lht_zone[] = {
    { 11, 95.0f, -219.0f, 0.0f, 300.0f, lht_list, (unsigned)(sizeof lht_list / sizeof lht_list[0]) - 1u },
    { 8, 120.0f, -655.77f, 380.0f, 50.0f, lht_list_sh, (unsigned)(sizeof lht_list_sh / sizeof lht_list_sh[0]) - 1u },
};
#define LHT_NZ (sizeof lht_zone / sizeof lht_zone[0])
#define LHT_H 2048u
static uint16_t lht_hz[LHT_NZ][LHT_H]; static int lht_built; static int lht_cur = -1;   /* the zone the player is in this frame, -1 none */
static unsigned long long lht_n_core0, lht_n_mt;
static inline uint32_t lht_hash(uint32_t a, uint32_t b, uint32_t c) { uint32_t x = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ c * 0xC2B2AE3Du; return (x ^ (x >> 15)) & (LHT_H - 1u); }
static void lht_build(void) {
    for (unsigned z = 0; z < LHT_NZ; z++) {
        const uint32_t (*L)[4] = lht_zone[z].list; uint16_t *H = lht_hz[z];
        for (unsigned k = 0; k < lht_zone[z].n && k < LHT_H / 2u; k++) { uint32_t h = lht_hash(L[k][0], L[k][1], L[k][2]); while (H[h]) h = (h + 1u) & (LHT_H - 1u); H[h] = (uint16_t)(k + 1u); }
    }
    lht_built = 1;
}
/* centre = guest address of the entry's centre (x y z floats, radius right after) */
/* the list is the IG spot's: only in level 11 with player 1 within 300 units of 95,-219,0 (checked once per presented frame) */
static unsigned long long lht_frames_on;
static int lht_gate(const uint8_t *g) {
    extern uint32_t sa2v_d3d9_nce_present_count(void);
    static uint32_t lastf = 0xFFFFFFFFu; static int on;
    const uint32_t f = sa2v_d3d9_nce_present_count();
    if (f == lastf) return on;
    lastf = f; on = 0; lht_cur = -1;
    int16_t lvl; memcpy(&lvl, g + 0x01934B70u, 2);                     /* CurrentLevel */
    const uint32_t co1 = rd32(g + 0x01DEA6C0u);                          /* MainCharObj1[0] (EntityData1), position +14h */
    for (unsigned z = 0; z < LHT_NZ && !on; z++)
        if (lvl == lht_zone[z].lvl && lht_zone[z].n && co1 - 0x1000u < 0x0C000000u) {
            const float dx = rdf(g + co1 + 0x14u) - lht_zone[z].x, dy = rdf(g + co1 + 0x18u) - lht_zone[z].y, dz = rdf(g + co1 + 0x1Cu) - lht_zone[z].z;
            if (dx * dx + dy * dy + dz * dz < lht_zone[z].r * lht_zone[z].r) { on = 1; lht_cur = (int)z; }
        }
    if (on) lht_frames_on++;
#if !defined(__arm__)
    if (on && lht_frames_on % 100u == 0u) fprintf(stderr, "LHT host: zone frames %llu, skipped core-0 %llu land_mt %llu\n", lht_frames_on, lht_n_core0, lht_n_mt);
#endif
    return on;
}
static int lht_hidden_at(const uint8_t *g, uint32_t centre) {
    if (!lht_gate(g)) return 0;
    if (!lht_built) lht_build();
    const uint32_t a = rd32(g + centre), b = rd32(g + centre + 4u), c = rd32(g + centre + 8u), r = rd32(g + centre + 12u);
    const uint16_t *H = lht_hz[lht_cur]; const uint32_t (*L)[4] = lht_zone[lht_cur].list;
    for (uint32_t h = lht_hash(a, b, c); H[h]; h = (h + 1u) & (LHT_H - 1u)) {
        const uint32_t *e = L[H[h] - 1u];
        if (e[0] == a && e[1] == b && e[2] == c && e[3] == r) {
#if !defined(__arm__)
            static long only = -2; if (only == -2) { const char *o = getenv("SA2V_LHT_ONLY_Y"); only = o ? (long)strtoul(o, NULL, 16) : -1; }   /* host bisect: hide only list entries with this centre y */
            if (only >= 0 && (uint32_t)only != b) return 0;
#endif
            return 1;
        }
    }
    return 0;
}
#if !defined(__arm__)
extern uint32_t sa2v_rec_next_seq __attribute__((weak));
static uint32_t lht_q(void) { extern void sa2v_d3d9_lbk_begin(void); sa2v_d3d9_lbk_begin(); return &sa2v_rec_next_seq ? sa2v_rec_next_seq : 0u; }   /* flush the deferred draw list first: records then follow call order */
#endif
int sa2v_lht_core0(uint8_t *g, uint32_t centre, uint32_t flags, int kind) {   /* body_492970: 1 = take the culled exit */
#if !defined(__arm__)
    if (sa2v_land_hide_test == 9) {
        static int from = -1, to; if (from < 0) { const char *e = getenv("SA2V_LHT_FROM"); from = e ? atoi(e) : 0; e = getenv("SA2V_LHT_TO"); to = e ? atoi(e) : 0x7FFFFFFF; }
        extern uint32_t sa2v_d3d9_nce_present_count(void); const uint32_t f = sa2v_d3d9_nce_present_count();
        if ((int)f >= from && (int)f <= to) {
            const uint32_t ent = centre, obj = rd32(g + (kind ? centre - 4u : centre + 0x10u)), mdl = obj - 0x1000u < 0x0C000000u ? rd32(g + obj + 4u) : 0u;   /* object: kind 0 entry +10h, kind 1 centre -4 */
            const int mok = mdl - 0x1000u < 0x0C000000u;
            fprintf(stderr, "LHT f=%u d=%u q=%u k=%d e=%08X c=%08X,%08X,%08X r=%08X fl=%08X mdl=%08X op=%u tr=%u\n", f, sa2v_d3d9_nce_draw_count(), lht_q(), kind, ent, rd32(g + centre), rd32(g + centre + 4u),
                    rd32(g + centre + 8u), rd32(g + centre + 12u), flags, mdl, mok ? (rd32(g + mdl + 8u) != 0) : 0u, mok ? (rd32(g + mdl + 0xCu) != 0) : 0u);
        }
        return 0;
    }
#endif
#if !defined(__arm__)
    if (sa2v_land_hide_test == 8) {   /* host sweep: from present SA2V_LHT_SWEEP on, present F0+k culls only the k-th entry core 0 visits (tools/mechdraw/lht_sweep.py) */
        static int f0 = -1; static uint32_t lastf = 0xFFFFFFFFu, k;
        if (f0 < 0) { const char *e = getenv("SA2V_LHT_SWEEP"); f0 = e ? atoi(e) : 0x7FFFFFFF; }
        extern uint32_t sa2v_d3d9_nce_present_count(void); const uint32_t f = sa2v_d3d9_nce_present_count();
        if (f != lastf) { lastf = f; k = 0; }
        const int hit = (int)f >= f0 && (int)k == (int)f - f0; k++;
        if (!hit) return 0;
        const uint32_t obj = rd32(g + (kind ? centre - 4u : centre + 0x10u)), mdl = obj - 0x1000u < 0x0C000000u ? rd32(g + obj + 4u) : 0u; const int mok = mdl - 0x1000u < 0x0C000000u;
        fprintf(stderr, "LHTS f=%u k=%u e=%08X c=%08X,%08X,%08X r=%08X fl=%08X op=%u tr=%u\n", f, k - 1u, centre, rd32(g + centre), rd32(g + centre + 4u), rd32(g + centre + 8u), rd32(g + centre + 12u), flags,
                mok ? (rd32(g + mdl + 8u) != 0) : 0u, mok ? (rd32(g + mdl + 0xCu) != 0) : 0u);
        return 1;
    }
#endif
    if (sa2v_land_hide_test != 1 || !lht_hidden_at(g, centre)) return 0;
    lht_n_core0++; return 1;
}
void sa2v_lht_end(void) {
#if !defined(__arm__)
    if (sa2v_land_hide_test == 9) { extern uint32_t sa2v_d3d9_nce_present_count(void); static int from = -1, to; if (from < 0) { const char *e = getenv("SA2V_LHT_FROM"); from = e ? atoi(e) : 0; e = getenv("SA2V_LHT_TO"); to = e ? atoi(e) : 0x7FFFFFFF; }
        const int f = (int)sa2v_d3d9_nce_present_count(); if (f >= from && f <= to) fprintf(stderr, "LHT end f=%u d=%u q=%u\n", sa2v_d3d9_nce_present_count(), sa2v_d3d9_nce_draw_count(), lht_q()); }
#endif
}
static inline int lht_mt(const uint8_t *g, uint32_t centre) { if (__builtin_expect(sa2v_land_hide_test != 1, 1) || !lht_hidden_at(g, centre)) return 0; lht_n_mt++; return 1; }

int sa2v_lmt_line(char *b, int n) {
    const double wr = W.records ? (double)W.records : 1.0;
    int o = snprintf(b, (size_t)n, "LANDMT land_mt %d (rv2n %d land_bake %d): passes %llu served %llu records %llu (worker done %llu) | entries left %llu (%llu draws) worker visible %llu draws %llu runs %llu, core-0 extras %llu"
                     " | not left: table changed %llu model %llu mode %llu shadow %llu (box passed %llu) | fallbacks: rv2n %llu backend %llu size %llu selection %llu reset %llu inactive %llu late %llu (entries %llu, over %llu) verify-skip %llu"
                     " | fences %llu rebuilds %llu refreshed %llu",
                     sa2v_land_mt, sa2v_rv2n, sa2v_land_bake, (unsigned long long)S.passes, (unsigned long long)S.served, (unsigned long long)S.records, (unsigned long long)W.records,
                     (unsigned long long)S.left, (unsigned long long)S.left_nd, (unsigned long long)W.visible, (unsigned long long)W.draws, (unsigned long long)W.runs, (unsigned long long)S.extras,
                     (unsigned long long)S.nl_chg, (unsigned long long)S.nl_model, (unsigned long long)S.nl_mode, (unsigned long long)S.nl_shadow, (unsigned long long)S.box_pass,
                     (unsigned long long)S.fb[SA2V_LMT_FB_RV2N], (unsigned long long)S.fb[SA2V_LMT_FB_BACKEND], (unsigned long long)S.fb[SA2V_LMT_FB_SIZE], (unsigned long long)S.fb[SA2V_LMT_FB_SEL],
                     (unsigned long long)S.fb[SA2V_LMT_FB_RESET], (unsigned long long)S.fb[SA2V_LMT_FB_INACTIVE], (unsigned long long)S.fb[SA2V_LMT_FB_LATE], (unsigned long long)S.late_ents,
                     (unsigned long long)S.fb[SA2V_LMT_FB_LATE_OVER], (unsigned long long)S.fb[SA2V_LMT_FB_VER_SKIP],
                     (unsigned long long)S.fences, (unsigned long long)S.rebuilds, (unsigned long long)S.refreshed);
    if (o < n) o += snprintf(b + o, (size_t)(n - o), " | verify: records %llu draws compared %llu, MISMATCH records %llu draws %llu, not compared %llu",
                             (unsigned long long)W.ver_rec, (unsigned long long)W.ver_draws, (unsigned long long)W.ver_bad_rec, (unsigned long long)W.ver_bad_draws, (unsigned long long)W.ver_skip);
    if (W.have_bad && o < n) o += snprintf(b + o, (size_t)(n - o), " (first: record %u core-0 %u draws, worker %u, first difference at %d)", W.bad_seq, W.bad_n0, W.bad_n1, (int)W.bad_at);
    if (o < n && sa2v_land_merge) { extern uint32_t sa2v_lbk_pg_n, sa2v_lbk_pg_fail; o += snprintf(b + o, (size_t)(n - o), " | MERGE land_merge %d: draws in %llu out %llu pages %u fail %u", sa2v_land_merge, (unsigned long long)sa2v_lmt_mg_in, (unsigned long long)sa2v_lmt_mg_out, sa2v_lbk_pg_n, sa2v_lbk_pg_fail); }
    if (o < n) o += snprintf(b + o, (size_t)(n - o), " | worker us per record: classify + sort %.1f, with the draws %.1f", (double)W.us_cls / wr, (double)W.us_all / wr);
    if (o < n && sa2v_land_hide_test) o += snprintf(b + o, (size_t)(n - o), " | LHT land_hide_test %d list %u (SH %u) frames in a zone %llu, entries skipped core-0 %llu land_mt %llu (%.1f per zone frame)", sa2v_land_hide_test,
                                                    lht_zone[0].n, lht_zone[1].n, lht_frames_on, lht_n_core0, lht_n_mt,
                                                    lht_frames_on ? (double)(lht_n_core0 + lht_n_mt) / (double)lht_frames_on : 0.0);
    return o;
}
#if !defined(__arm__)
__attribute__((constructor)) static void lmt_env(void) {
    { const char *h = getenv("SA2V_LAND_HIDE_TEST"); if (h) sa2v_land_hide_test = atoi(h); }
    const char *e = getenv("SA2V_LAND_MT"); if (e) sa2v_land_mt = atoi(e);
    if ((e = getenv("SA2V_RV2N"))) sa2v_rv2n = atoi(e);
    if ((e = getenv("SA2V_RV2N_MIN"))) { extern int sa2v_rv2n_min; sa2v_rv2n_min = atoi(e); }
    if ((e = getenv("SA2V_LMT_EVERY"))) host_every = (unsigned)atoi(e);
    if ((e = getenv("SA2V_LMT_MUT"))) host_mut = atoi(e);
    if ((e = getenv("SA2V_LMT_FAIL"))) host_fail = atoi(e);
}
#endif
