/* sa2v_fastnat.h: a faster exact form of 0x48C290's polygon pre-tests (native body_48c290, sa2v_native_ninja2.c; fastnat
 * helper 2026-10-31, PERFORMANCE.md "fastnat"). run.cfg fastnat= (main.c) / host env SA2V_FASTNAT: 0 = the generated
 * loop (unchanged), 1 = this scan, 2 = verify (the generated loop runs; the scan predicts where it stops and with what state;
 * FASTNAT line, "mism" = predictions that differ).
 *
 * Where the time goes (host label histogram, SH 8 standing, release keys): per call ~26 list nodes, then ~43 polygons, of
 * which 0.05 reach the plane / normal / angle part (0x48C40E). So the cost is the per-polygon pre-tests 0x48C2F7..0x48C408:
 * three squared-distance tests (|P - v0| per axis, against r = [0x905B90]) and three edge sign tests (2D cross products in
 * x/z), each operation rounded by R() (a 24-bit rounding with an exponent check per operation, two VFP->ARM transfers on
 * the Vita) and every intermediate stored to and reloaded from the guest stack.
 *
 * The scan does the same arithmetic in IEEE single precision, exact under these conditions (otherwise it hands the polygon
 * to the generated code, "hold"):
 *  - PC24 only (the PC53 body never takes it); r is a float (it is: fld dword), not NaN.
 *  - every input used (probe x/y/z at EDI, v0 x/y/z, v1 x/z, v2 x/z of the polygon) is +-0 or 2^-30 <= |v| < 2^30. Then each
 *    difference is 0 or a multiple of 2^-53 below 2^31, each product of differences 0 or in [2^-106, 2^62], each sum of
 *    squares below 2^64: all results are normal floats or zero, so R(a op b) on the x87 (the double result rounded to 24
 *    bits; double rounding is innocuous for + - * since 53 >= 2*24 + 2) equals the float operation, signed zeros included.
 *  - each cross product (a difference of two products) is 0 or >= 2^-100 in magnitude (cancellation below that: hold).
 *  - the three sign tests compare a PRODUCT of two stored cross products with +0 (0x48C3BD, 0x48C3F2, 0x48C401; reject when
 *    "less", i.e. C0 alone): the x87 product has the wide exponent (never underflows to 0), so the outcome is exactly the
 *    sign rule: reject iff both are nonzero with opposite signs (finite: no unordered case).
 *  - the probe does not overlap the frame slots and no polygon read overlaps them (else hold), so deferring the stack-slot
 *    stores to the end of the scan leaves the same memory: [ESP+0Ch] / [ESP+18h] = the last values the polygons stored,
 *    [ESP+10h] = the current polygon pointer, as after the generated loop.
 * Live state at the exits (the generated code's): at 0x48C40E (a polygon passed every test) EBX, ESI = EBX + 18h, EDX = EBX + 24h,
 * ECX = EBX + 30h, the x87 pair (0, r) is popped there; at 0x48C5CD (end of the list) EBX = 0 and ECX / EDX = the last values
 * set at 0x48C36E / 0x48C374 (or the entry values); EAX (FNSTSW images) is rewritten before any read at both exits
 * (0x48C410 lea, 0x48C5D1 mov), ESI is popped at the end, the flags are not read. */
#ifndef SA2V_FASTNAT_H
#define SA2V_FASTNAT_H
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "sa2v_meshpf.h"
#include "sa2v_sensorc.h"
#include "sa2v_tp.h"
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#if !defined(__arm__)
#include <pthread.h>
#endif
int sa2v_fastnat;   /* included once, by sa2v_native_ninja2.c */
static uint32_t fn_ent, fn_scan, fn_poly, fn_hold, fn_ver, fn_mism, fn_mfield;
typedef struct { uint32_t ebx, ecx, edx, s0c, s18, n; int kind; } fn290_res;   /* kind 0 end, 1 passed (0x48C40E), 2 hold */
static inline __attribute__((always_inline)) uint32_t sc_ror6(uint32_t x) { return (x >> 6) | (x << 26); }
/* +-0 or 2^-30 <= |v| < 2^30 (bits of a float) */
static inline __attribute__((always_inline)) uint32_t fn_ok(uint32_t b) { b &= 0x7fffffffu; return (b == 0) | (b - 0x30800000u < 0x1E000000u); }
static inline __attribute__((always_inline)) uint32_t fn_bits(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }
/* nonzero with |v| < 2^-100 */
static inline __attribute__((always_inline)) int fn_tiny(uint32_t b) { b &= 0x7fffffffu; return b != 0 && b < 0x0D800000u; }
/* the x87 test "a * b < +0" for finite a, b (bits) */
static inline __attribute__((always_inline)) int fn_opp(uint32_t a, uint32_t b) { return ((a ^ b) >> 31) && (a << 1) && (b << 1); }
#if defined(__ARM_NEON)
/* neon11: 4-wide NEON edge test on flat SoA v0/v1/v2 XZ. Returns bitmask of lanes needing exact scalar check (hit, tiny, or exact zero). */
static inline __attribute__((always_inline)) uint32_t fn290_neon_need4(
    uint32_t idx0, float32x4_t vp0, float32x4_t vp2,
    const float *xs, const float *zs, const float *b0s, const float *b2s, const float *c0s, const float *c2s, uint32x4_t vb) {
    const float32x4_t va0 = vld1q_f32(&xs[idx0]), va2 = vld1q_f32(&zs[idx0]);
    const float32x4_t vb0 = vld1q_f32(&b0s[idx0]), vb2 = vld1q_f32(&b2s[idx0]);
    const float32x4_t vc0 = vld1q_f32(&c0s[idx0]), vc2 = vld1q_f32(&c2s[idx0]);
    const float32x4_t vG = vsubq_f32(vmulq_f32(vsubq_f32(vb2, va2), vsubq_f32(vp0, va0)),
                                     vmulq_f32(vsubq_f32(vp2, va2), vsubq_f32(vb0, va0)));
    const float32x4_t vN = vsubq_f32(vmulq_f32(vsubq_f32(vp0, vb0), vsubq_f32(vc2, vb2)),
                                     vmulq_f32(vsubq_f32(vp2, vb2), vsubq_f32(vc0, vb0)));
    const float32x4_t vX = vsubq_f32(vmulq_f32(vsubq_f32(va2, vc2), vsubq_f32(vp0, vc0)),
                                     vmulq_f32(vsubq_f32(va0, vc0), vsubq_f32(vp2, vc2)));
    const uint32x4_t uG = vreinterpretq_u32_f32(vG), uN = vreinterpretq_u32_f32(vN), uX = vreinterpretq_u32_f32(vX);
    const uint32x4_t diff = vorrq_u32(veorq_u32(uG, uN), veorq_u32(uG, uX));
    const uint32x4_t same = vcgeq_s32(vreinterpretq_s32_u32(diff), vdupq_n_s32(0));
    const uint32x4_t am = vdupq_n_u32(0x7FFFFFFFu), thr = vdupq_n_u32(0x0D800000u);
    const uint32x4_t tiny = vorrq_u32(vcltq_u32(vandq_u32(uG, am), thr),
                            vorrq_u32(vcltq_u32(vandq_u32(uN, am), thr),
                                      vcltq_u32(vandq_u32(uX, am), thr)));
    const uint32x4_t b = vandq_u32(vorrq_u32(same, tiny), vb);
    const uint32x2_t r = vorr_u32(vget_low_u32(b), vget_high_u32(b));
    return vget_lane_u32(r, 0) | vget_lane_u32(r, 1);
}
static inline __attribute__((always_inline)) void fn290_materialize(
    uint32_t idx, float p0, float p2, const float *xs, const float *zs,
    const float *b0s, const float *b2s, const float *c0s, const float *c2s, const uint32_t *ad,
    uint32_t *ecx, uint32_t *edx, uint32_t *s0c, uint32_t *s18, uint32_t *last_edge_idx) {
    const uint32_t cur = ad[idx];
    const float a0 = xs[idx], a2 = zs[idx], b0 = b0s[idx], b2 = b2s[idx], c0 = c0s[idx], c2 = c2s[idx];
    const uint32_t G = fn_bits((b2 - a2) * (p0 - a0) - (p2 - a2) * (b0 - a0));
    const uint32_t N = fn_bits((p0 - b0) * (c2 - b2) - (p2 - b2) * (c0 - b0));
    *ecx = cur + 0x30u; *edx = cur + 0x24u; *s0c = N; *last_edge_idx = idx;
    if (fn_opp(N, G)) { *s18 = G; }
    else { *s18 = fn_bits((a2 - c2) * (p0 - c0) - (a0 - c0) * (p2 - c2)); }
}
#endif
/* neon13: O(1) exact direct-mapped memo cache for fn290_scan keyed on (head, sa2v_sc_gen, px/py/pz/r bits).
 * When dep_in == 0, every output register (ebx, ecx, edx, s0c, s18, n, kind) was computed inside the chain;
 * when dep_in == 1 (no polygon passed distance check), ecx/edx/s18 pass through from entry while s0c/n/kind/ebx come from cache. 100% bit-exact! */
#define FN290_MEMO_N 512u
typedef struct {
    uint32_t head, chain_head, gen, pb0, pb1, pb2, rb, dep_in;
    fn290_res res;
} fn290_memo_t;
static fn290_memo_t fn290_memo[FN290_MEMO_N];
static inline __attribute__((always_inline)) uint32_t fn290_memo_hash(uint32_t head, uint32_t pb0, uint32_t pb1, uint32_t pb2, uint32_t rb) {
    uint32_t h = (head >> 6) * 2654435761u ^ pb0 * 2246822519u ^ pb1 * 3266489917u ^ pb2 * 668265263u ^ rb;
    return (h ^ (h >> 16)) & (FN290_MEMO_N - 1u);
}
#define FN290_STORE_RET(DEP_) do { \
        me->head = ebx; me->chain_head = ch->head; me->gen = m_gen; me->pb0 = pb0; me->pb1 = pb1; me->pb2 = pb2; me->rb = rb; me->dep_in = (DEP_); \
        me->res = *o; \
        return; \
    } while (0)
/* The scan from polygon ebx (at 0x48C2F7, x87 = (+0, r)); reads guest memory only. */
static inline __attribute__((always_inline)) void fn290_scan(const u8 *g, uint32_t edi, uint32_t esp, double rd, uint32_t ebx,
                                                             uint32_t ecx, uint32_t edx, fn290_res *o, const int sc) {
    uint32_t s0c = rd32(g + esp + 0xc), s18 = rd32(g + esp + 0x18), n = 0; int kind = 2;
    mpf_t mp; mpr_t mr; int pf = 0;
    const float r = (float)rd;
    const uint32_t pb0 = rd32(g + edi), pb1 = rd32(g + edi + 4), pb2 = rd32(g + edi + 8);
    if (!((double)r == rd) || !(fn_ok(pb0) & fn_ok(pb1) & fn_ok(pb2)) || !(edi + 0xcu <= esp || edi >= esp + 0x30u)) { kind = 3; goto out; }
    {
    const float p0 = ldf(g + edi), p1 = ldf(g + edi + 4), p2 = ldf(g + edi + 8);
    /* neon9/11/13: O(1) exact memo + 3-axis AABB reject + 32-poly NEON AABB + 8-poly NEON distance & edge tests */
    const uint32_t rb = fn_bits(r);
    if (sc && rb < 0x7F800000u && (uint32_t)(esp - (SC_BASE - 0x40u)) >= (SCC_POOL_BYTES + 0x100u)) {
        /* Wave 17 + Wave 20 fix: O(1) memo check guarded by !sa2v_sc_depth && !sa2v_sc_dirty && scc_is_owner() */
        const uint32_t m_gen0 = sa2v_sc_gen;
        fn290_memo_t *me = &fn290_memo[fn290_memo_hash(ebx, pb0, pb1, pb2, rb)];
        if (__builtin_expect(!sa2v_sc_depth && !sa2v_sc_dirty && sa2v_scc_gen == m_gen0 &&
                             me->head == ebx && me->gen == m_gen0 &&
                             me->pb0 == pb0 && me->pb1 == pb1 && me->pb2 == pb2 && me->rb == rb && scc_is_owner(), 1)) {
            *o = me->res;
            if (me->dep_in) { o->ecx = ecx; o->edx = edx; o->s18 = s18; }
            return;
        }
        /* Wave 17: use sa2v_sc_chain_get_sub to reuse parent chain on mid-chain resumes (stops cache thrashing & bmask rebuilds!) */
        uint32_t start_idx = 0u;
        const sa2v_sc_chain *ch = sa2v_sc_chain_get_sub(g, ebx, &start_idx);
        if (ch && ch->ok_fn) {
            const uint32_t m_gen = ch->gen;
            const float *xs = &sa2v_scc_x[ch->off], *ys = &sa2v_scc_y[ch->off], *zs = &sa2v_scc_z[ch->off];
            const uint32_t *ad = &sa2v_scc_addr[ch->off];
            const uint32_t nn = ch->nn;
            int aabb_out = 0;
            if (p0 < ch->min_x) { const float d = p0 - ch->min_x; aabb_out = (d * d) > r; }
            else if (p0 > ch->max_x) { const float d = p0 - ch->max_x; aabb_out = (d * d) > r; }
            if (!aabb_out) {
                if (p2 < ch->min_z) { const float d = p2 - ch->min_z; aabb_out = (d * d) > r; }
                else if (p2 > ch->max_z) { const float d = p2 - ch->max_z; aabb_out = (d * d) > r; }
            }
            if (!aabb_out) {
                if (p1 < ch->min_y) { const float d = p1 - ch->min_y; aabb_out = (d * d) > r; }
                else if (p1 > ch->max_y) { const float d = p1 - ch->max_y; aabb_out = (d * d) > r; }
            }
            if (aabb_out) {
                const float dx = p0 - ch->last_x, sx = dx * dx; uint32_t t0c = fn_bits(sx);
                if (sx <= r) {
                    const float dz = p2 - ch->last_z, sxz = sx + dz * dz; t0c = fn_bits(sxz);
                    if (sxz <= r) { const float dy = p1 - ch->last_y, sxyz = sxz + dy * dy; t0c = fn_bits(sxyz); }
                }
                sa2v_scc_stat[2]++;
                o->ebx = 0; o->ecx = ecx; o->edx = edx; o->s0c = t0c; o->s18 = s18; o->n = nn - start_idx; o->kind = 0;
                FN290_STORE_RET(1u);
            }
            uint32_t i = start_idx;
            int s0c_stale = 0;
            uint32_t last_edge_idx = UINT32_MAX;
            const float *b0s = &sa2v_scc_b0[ch->off], *b2s = &sa2v_scc_b2[ch->off];
            const float *c0s = &sa2v_scc_c0[ch->off], *c2s = &sa2v_scc_c2[ch->off];
            static uint32_t fn_last_rb; static float fn_last_dr;
            float dr_f = 0.0f;
            if (r < 0x1p60f) {
                if (__builtin_expect(rb == fn_last_rb, 1)) dr_f = fn_last_dr;
                else { dr_f = sqrtf(r); fn_last_rb = rb; fn_last_dr = dr_f; }
            }
            /* Wave 20: 32x32 XZ 1D bitmask spatial query + provable vertical-wall filter (fastnat == 1).
             * 0x48C290 is a vertical XZ point-in-triangle ray; only triangles whose XZ AABB contains (p0, p2) (or XZ-degenerate)
             * can hit, and 0x48C429 unconditionally rejects ny_unit^2 < 9.9999997e-5 (m_wall < 8.5e-5). Cuts AM/Hunt 4-6x! */
            if (sa2v_fastnat == 1 && ch->bmask >= 0 && r < 0x1p60f) {
                const sa2v_sc_bmask *bm = &sa2v_scc_bmasks[ch->bmask];
                const uint32_t cx = scc_bm_bin_n(p0, bm->mn_x, bm->mx_x, bm->inv_x, SCC_BM_XZBINS);
                const uint32_t cz = scc_bm_bin_n(p2, bm->mn_z, bm->mx_z, bm->inv_z, SCC_BM_XZBINS);
                const uint32_t *bxp = bm->bx[cx], *bzp = bm->bz[cz], *mnxz = bm->m_not_xz, *mwall = bm->m_wall;
                const uint32_t w0 = start_idx >> 5, first_mask = ~((1u << (start_idx & 31u)) - 1u);
                const sa2v_scc_tri *tris = &sa2v_scc_tris[ch->off];
                const uint32_t nw = bm->nw;
                /* Wave 28/29: Y-bin pruning ONLY when narrow (<= 6 bins) or empty, avoiding 128B-strided L1D thrash on wide dr_f */
                const int use_y = bm->inv_y > 0.0f && (bm->mx_y - bm->mn_y) > 2.0f * dr_f;
                uint32_t cy0 = 0u, cy1 = SCC_BM_YBINS - 1u;
                int y_mode = 0; /* 0=off, 1=narrow loop (<=6 bins), 2=empty (outside chunk Y) */
                if (use_y) {
                    const float ypad = (fabsf(p1) + dr_f) * 1e-4f + 1.0f;
                    const float ylo = p1 - dr_f - ypad, yhi = p1 + dr_f + ypad;
                    if (yhi < bm->mn_y || ylo > bm->mx_y) { y_mode = 2; }
                    else {
                        const float f0 = (ylo - bm->mn_y) * bm->inv_y;
                        const float f1 = (yhi - bm->mn_y) * bm->inv_y;
                        cy0 = (f0 <= 0.0f) ? 0u : (f0 >= (float)(SCC_BM_YBINS - 1u) ? (SCC_BM_YBINS - 1u) : (uint32_t)f0);
                        cy1 = (f1 <= 0.0f) ? 0u : (f1 >= (float)(SCC_BM_YBINS - 1u) ? (SCC_BM_YBINS - 1u) : (uint32_t)f1);
                        if (cy0 <= cy1 && (cy1 - cy0) <= 5u) y_mode = 1;
                    }
                }
                for (uint32_t w = w0; w < nw; w++) {
                    uint32_t cand = ((bxp[w] & bzp[w]) | mnxz[w]) & ~mwall[w];
                    if (w == w0) cand &= first_mask;
                    if (y_mode && cand) {
                        if (y_mode == 2) {
                            cand &= (mnxz[w] | (bm->m_not_xy[w] & bm->m_not_yz[w] & bm->m_not_zx[w]));
                        } else if ((cand & (cand - 1u)) != 0u) {
                            uint32_t ym = mnxz[w] | (bm->m_not_xy[w] & bm->m_not_yz[w] & bm->m_not_zx[w]);
                            for (uint32_t cy = cy0; cy <= cy1; cy++) ym |= bm->by[cy][w];
                            cand &= ym;
                        }
                    }
                    while (cand) {
                        const uint32_t k = (uint32_t)__builtin_ctz(cand); cand &= cand - 1u;
                        const uint32_t idx = (w << 5) | k;
                        const sa2v_scc_tri *tr = &tris[idx];
                        const float dx = p0 - tr->v0x, sx = dx * dx;
                        if (sx > r) continue;
                        const float dz = p2 - tr->v0z, sxz = sx + dz * dz;
                        if (sxz > r) continue;
                        const float dy = p1 - tr->v0y, sxyz = sxz + dy * dy;
                        if (sxyz > r) continue;
                        const uint32_t cur = ad[idx];
                        if (!ch->ok_v12_fn) {
                            const u8 *v = g + cur;
                            if (!(fn_ok(rd32(v + 0x24)) & fn_ok(rd32(v + 0x2c)) & fn_ok(rd32(v + 0x30)) & fn_ok(rd32(v + 0x38)))) {
                                o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 2; return;
                            }
                        }
                        const float a0 = tr->v0x, a2 = tr->v0z, b0 = tr->v1x, b2 = tr->v1z, c0 = tr->v2x, c2 = tr->v2z;
                        const uint32_t G = fn_bits((b2 - a2) * (p0 - a0) - (p2 - a2) * (b0 - a0));
                        const uint32_t N = fn_bits((p0 - b0) * (c2 - b2) - (p2 - b2) * (c0 - b0));
                        const uint32_t X = fn_bits((a2 - c2) * (p0 - c0) - (a0 - c0) * (p2 - c2));
                        if (fn_tiny(G) | fn_tiny(N) | fn_tiny(X)) {
                            o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 2; return;
                        }
                        ecx = cur + 0x30u; edx = cur + 0x24u; s0c = N;
                        if (fn_opp(N, G)) { s18 = G; continue; }
                        s18 = X;
                        if (fn_opp(N, X) || fn_opp(G, X)) continue;
                        o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 1; FN290_STORE_RET(0u);
                    }
                }
                o->ebx = 0; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = nn - start_idx; o->kind = 0; FN290_STORE_RET(1u);
            }
            /* neon10 + Wave 13 + Wave 16: 16x16 XZ spatial grid with per-cell Y-bounds early reject & Y-first check for vertical stages */
            if (ch->grid >= 0 && r < 0x1p60f) {
                const sa2v_sc_grid *gr = &sa2v_scc_grids[ch->grid];
                const float padx = (fabsf(p0) + dr_f) * 1e-4f + 1e-3f;
                const float lo_x = p0 - dr_f - padx, hi_x = p0 + dr_f + padx;
                const float pady = (fabsf(p1) + dr_f) * 1e-4f + 1e-3f;
                const float lo_y = p1 - dr_f - pady, hi_y = p1 + dr_f + pady;
                const float padz = (fabsf(p2) + dr_f) * 1e-4f + 1e-3f;
                const float lo_z = p2 - dr_f - padz, hi_z = p2 + dr_f + padz;
                const uint32_t cx0 = scc_grid_cell(lo_x, gr->min_x, gr->inv_dx);
                const uint32_t cx1 = scc_grid_cell(hi_x, gr->min_x, gr->inv_dx);
                const uint32_t cz0 = scc_grid_cell(lo_z, gr->min_z, gr->inv_dz);
                const uint32_t cz1 = scc_grid_cell(hi_z, gr->min_z, gr->inv_dz);
                if ((cx1 - cx0 + 1u) * (cz1 - cz0 + 1u) <= 24u) {
                    const uint16_t *gidx = &sa2v_scc_gidx[gr->base];
                    uint16_t hits[64];
                    uint32_t nh = 0;
                    int ovf = 0;
                    for (uint32_t cz = cz0; cz <= cz1 && !ovf; cz++) {
                        for (uint32_t cx = cx0; cx <= cx1 && !ovf; cx++) {
                            const uint32_t ci = (cz << 4) | cx;
                            const uint32_t p0_ = gr->cell_off[ci], p1_ = gr->cell_off[ci + 1u];
                            if (p0_ == p1_ || gr->cell_maxy[ci] < lo_y || gr->cell_miny[ci] > hi_y) continue;
                            for (uint32_t p = p0_; p < p1_; p++) {
                                const uint32_t idx = gidx[p];
                                if (idx < start_idx) continue;
                                const float dy = p1 - ys[idx], sy = dy * dy;
                                if (sy > r) continue;
                                const float dx = p0 - xs[idx], sxy = sy + dx * dx;
                                if (sxy > r) continue;
                                const float dz = p2 - zs[idx], sxyz = sxy + dz * dz;
                                if (sxyz > r) continue;
                                if (__builtin_expect(nh == 64u, 0)) { ovf = 1; break; }
                                hits[nh++] = (uint16_t)idx;
                            }
                        }
                    }
                    if (!ovf) {
                        for (uint32_t a_ = 1u; a_ < nh; a_++) {
                            const uint16_t v = hits[a_]; uint32_t j = a_;
                            while (j > 0u && hits[j - 1u] > v) { hits[j] = hits[j - 1u]; j--; }
                            hits[j] = v;
                        }
                        for (uint32_t hi = 0; hi < nh; hi++) {
                            const uint32_t idx = hits[hi], cur = ad[idx];
                            if (!ch->ok_v12_fn) {
                                const u8 *v = g + cur;
                                if (!(fn_ok(rd32(v + 0x24)) & fn_ok(rd32(v + 0x2c)) & fn_ok(rd32(v + 0x30)) & fn_ok(rd32(v + 0x38)))) {
                                    if (idx > start_idx && last_edge_idx != idx - 1u) {
                                        const uint32_t pi = idx - 1u;
                                        const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                                        if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                                    }
                                    o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 2; return;
                                }
                            }
                            const float a0 = xs[idx], a2 = zs[idx], b0 = b0s[idx], b2 = b2s[idx], c0 = c0s[idx], c2 = c2s[idx];
                            const float gm = (b2 - a2) * (p0 - a0), gn = (p2 - a2) * (b0 - a0); const uint32_t G = fn_bits(gm - gn);
                            const float hm = (p0 - b0) * (c2 - b2), hn = (p2 - b2) * (c0 - b0); const uint32_t N = fn_bits(hm - hn);
                            const float qm = (a2 - c2) * (p0 - c0), qn = (a0 - c0) * (p2 - c2); const uint32_t X = fn_bits(qm - qn);
                            if (fn_tiny(G) | fn_tiny(N) | fn_tiny(X)) {
                                if (idx > start_idx && last_edge_idx != idx - 1u) {
                                    const uint32_t pi = idx - 1u;
                                    const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                                    if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                                }
                                o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 2; return;
                            }
                            ecx = cur + 0x30u; edx = cur + 0x24u; s0c = N; last_edge_idx = idx;
                            if (fn_opp(N, G)) { s18 = G; continue; }
                            s18 = X;
                            if (fn_opp(N, X) || fn_opp(G, X)) continue;
                            o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 1; FN290_STORE_RET(0u);
                        }
                        if (last_edge_idx != nn - 1u) {
                            const float dx = p0 - ch->last_x, sx = dx * dx; s0c = fn_bits(sx);
                            if (s0c <= rb) {
                                const float dz = p2 - ch->last_z, sxz = sx + dz * dz; s0c = fn_bits(sxz);
                                if (s0c <= rb) { const float dy = p1 - ch->last_y; s0c = fn_bits(sxz + dy * dy); }
                            }
                        }
                        o->ebx = 0; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = nn - start_idx; o->kind = 0; FN290_STORE_RET(last_edge_idx == UINT32_MAX);
                    }
                }
            }
#if defined(__ARM_NEON)
            uint32_t last_m3_idx = UINT32_MAX;
            if (nn - start_idx >= 8u) {
                /* Wave 18: peel unaligned prefix [start_idx, align_end) so NEON 32-poly AABB & 8-poly scan runs on mid-chain resumes too */
                const uint32_t align_end = (start_idx + 7u) & ~7u;
                for (; i < align_end; i++) {
                    const float a0 = xs[i], dx = p0 - a0, sx = dx * dx;
                    if (sx > r) { s0c_stale = 1; continue; }
                    const float a2 = zs[i], dz = p2 - a2, sxz = sx + dz * dz;
                    if (sxz > r) { s0c_stale = 1; continue; }
                    const float a1 = ys[i], dy = p1 - a1, sxyz = sxz + dy * dy;
                    if (sxyz > r) { s0c_stale = 1; continue; }
                    const uint32_t cur = ad[i]; const u8 *v = g + cur;
                    if (!(fn_ok(rd32(v + 0x24)) & fn_ok(rd32(v + 0x2c)) & fn_ok(rd32(v + 0x30)) & fn_ok(rd32(v + 0x38)))) {
                        if (s0c_stale && i > start_idx && last_edge_idx != i - 1u) {
                            const uint32_t pi = i - 1u;
                            const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                            if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                        }
                        o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = i - start_idx; o->kind = 2; return;
                    }
                    const float b0 = b0s[i], b2 = b2s[i], c0 = c0s[i], c2 = c2s[i];
                    const float gm = (b2 - a2) * (p0 - a0), gn = (p2 - a2) * (b0 - a0); const uint32_t G = fn_bits(gm - gn);
                    const float hm = (p0 - b0) * (c2 - b2), hn = (p2 - b2) * (c0 - b0); const uint32_t N = fn_bits(hm - hn);
                    const float qm = (a2 - c2) * (p0 - c0), qn = (a0 - c0) * (p2 - c2); const uint32_t X = fn_bits(qm - qn);
                    if (fn_tiny(G) | fn_tiny(N) | fn_tiny(X)) {
                        if (s0c_stale && i > start_idx && last_edge_idx != i - 1u) {
                            const uint32_t pi = i - 1u;
                            const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                            if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                        }
                        o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = i - start_idx; o->kind = 2; return;
                    }
                    ecx = cur + 0x30u; edx = cur + 0x24u; s0c = N; last_edge_idx = i; s0c_stale = 0;
                    if (fn_opp(N, G)) { s18 = G; continue; }
                    s18 = X;
                    if (fn_opp(N, X) || fn_opp(G, X)) continue;
                    o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = i - start_idx; o->kind = 1; FN290_STORE_RET(0u);
                }
                static const uint32_t b0_arr[4] = { 1u, 2u, 4u, 8u };
                static const uint32_t b1_arr[4] = { 16u, 32u, 64u, 128u };
                const uint32x4_t vb0 = vld1q_u32(b0_arr), vb1 = vld1q_u32(b1_arr);
                const float32x4_t vp0 = vdupq_n_f32(p0), vp1 = vdupq_n_f32(p1), vp2 = vdupq_n_f32(p2), vr = vdupq_n_f32(r);
                const uint32_t nb = nn >> 3;
                const uint32_t use_v12 = ch->ok_v12_fn;
                uint32_t bi = align_end >> 3;
                if (bi + 4u <= nb && r < 0x1p60f) {
                    const float padx = (fabsf(p0) + dr_f) * 1e-4f + 1e-3f;
                    const float lo_x = p0 - dr_f - padx, hi_x = p0 + dr_f + padx;
                    const float pady = (fabsf(p1) + dr_f) * 1e-4f + 1e-3f;
                    const float lo_y = p1 - dr_f - pady, hi_y = p1 + dr_f + pady;
                    const float padz = (fabsf(p2) + dr_f) * 1e-4f + 1e-3f;
                    const float lo_z = p2 - dr_f - padz, hi_z = p2 + dr_f + padz;
                    const float32x4_t vlo_x = vdupq_n_f32(lo_x), vhi_x = vdupq_n_f32(hi_x);
                    const float32x4_t vlo_y = vdupq_n_f32(lo_y), vhi_y = vdupq_n_f32(hi_y);
                    const float32x4_t vlo_z = vdupq_n_f32(lo_z), vhi_z = vdupq_n_f32(hi_z);
                    const float *bmnx = &sa2v_scc_bminx[ch->off >> 3], *bmxx = &sa2v_scc_bmaxx[ch->off >> 3];
                    const float *bmny = &sa2v_scc_bminy[ch->off >> 3], *bmxy = &sa2v_scc_bmaxy[ch->off >> 3];
                    const float *bmnz = &sa2v_scc_bminz[ch->off >> 3], *bmxz = &sa2v_scc_bmaxz[ch->off >> 3];
                    for (; bi + 4u <= nb; bi += 4u) {
                        const uint32x4_t ox = vandq_u32(scc_vcge_f32(vld1q_f32(&bmxx[bi]), vlo_x), scc_vcle_f32(vld1q_f32(&bmnx[bi]), vhi_x));
                        const uint32x4_t oy = vandq_u32(scc_vcge_f32(vld1q_f32(&bmxy[bi]), vlo_y), scc_vcle_f32(vld1q_f32(&bmny[bi]), vhi_y));
                        const uint32x4_t oz = vandq_u32(scc_vcge_f32(vld1q_f32(&bmxz[bi]), vlo_z), scc_vcle_f32(vld1q_f32(&bmnz[bi]), vhi_z));
                        const uint32x4_t ov = vandq_u32(vandq_u32(ox, oz), oy);
                        const uint32x2_t ovr = vorr_u32(vget_low_u32(ov), vget_high_u32(ov));
                        if (__builtin_expect((vget_lane_u32(ovr, 0) | vget_lane_u32(ovr, 1)) == 0u, 1)) { s0c_stale = 1; continue; }
                        for (uint32_t bj = bi; bj < bi + 4u; bj++) {
                            if (bmxx[bj] < lo_x || bmnx[bj] > hi_x || bmxy[bj] < lo_y || bmny[bj] > hi_y || bmxz[bj] < lo_z || bmnz[bj] > hi_z) { s0c_stale = 1; continue; }
                            const uint32_t i0 = bj << 3;
                            const float32x4_t dx0 = vsubq_f32(vp0, vld1q_f32(&xs[i0]));
                            const float32x4_t dx1 = vsubq_f32(vp0, vld1q_f32(&xs[i0 + 4u]));
                            const float32x4_t d1_0 = vmulq_f32(dx0, dx0), d1_1 = vmulq_f32(dx1, dx1);
                            const uint32_t m1 = scc_neon_mask8(scc_vcle_f32(d1_0, vr), scc_vcle_f32(d1_1, vr), vb0, vb1);
                            if (__builtin_expect(m1 == 0u, 1)) { s0c_stale = 1; continue; }
                            const float32x4_t dz0 = vsubq_f32(vp2, vld1q_f32(&zs[i0]));
                            const float32x4_t dz1 = vsubq_f32(vp2, vld1q_f32(&zs[i0 + 4u]));
                            const float32x4_t d2_0 = vaddq_f32(d1_0, vmulq_f32(dz0, dz0));
                            const float32x4_t d2_1 = vaddq_f32(d1_1, vmulq_f32(dz1, dz1));
                            const float32x4_t dy0 = vsubq_f32(vp1, vld1q_f32(&ys[i0]));
                            const float32x4_t dy1 = vsubq_f32(vp1, vld1q_f32(&ys[i0 + 4u]));
                            const float32x4_t d3_0 = vaddq_f32(d2_0, vmulq_f32(dy0, dy0));
                            const float32x4_t d3_1 = vaddq_f32(d2_1, vmulq_f32(dy1, dy1));
                            uint32_t m3 = scc_neon_mask8(scc_vcle_f32(d3_0, vr), scc_vcle_f32(d3_1, vr), vb0, vb1);
                            if (__builtin_expect(m3 == 0u, 1)) { s0c_stale = 1; continue; }
                            if (__builtin_expect(use_v12 != 0u, 1)) {
                                uint32_t nm = 0u;
                                if (m3 & 0x0Fu) nm |= fn290_neon_need4(i0, vp0, vp2, xs, zs, b0s, b2s, c0s, c2s, vb0);
                                if (m3 & 0xF0u) nm |= fn290_neon_need4(i0 + 4u, vp0, vp2, xs, zs, b0s, b2s, c0s, c2s, vb1);
                                uint32_t need = m3 & nm;
                                if (__builtin_expect(need == 0u, 1)) {
                                    last_m3_idx = i0 + (31u - (uint32_t)__builtin_clz(m3));
                                    s0c_stale = 1;
                                    continue;
                                }
                                uint32_t cur_bit = 0u;
                                while (need) {
                                    const uint32_t k = (uint32_t)__builtin_ctz(need); need &= need - 1u;
                                    const uint32_t prev_m3 = m3 & (((1u << k) - 1u) & ~((1u << cur_bit) - 1u));
                                    if (prev_m3) { last_m3_idx = i0 + (31u - (uint32_t)__builtin_clz(prev_m3)); s0c_stale = 1; }
                                    const uint32_t idx = i0 + k, cur = ad[idx];
                                    const float a0 = xs[idx], a2 = zs[idx], b0 = b0s[idx], b2 = b2s[idx], c0 = c0s[idx], c2 = c2s[idx];
                                    const float gm = (b2 - a2) * (p0 - a0), gn = (p2 - a2) * (b0 - a0); const uint32_t G = fn_bits(gm - gn);
                                    const float hm = (p0 - b0) * (c2 - b2), hn = (p2 - b2) * (c0 - b0); const uint32_t N = fn_bits(hm - hn);
                                    const float qm = (a2 - c2) * (p0 - c0), qn = (a0 - c0) * (p2 - c2); const uint32_t X = fn_bits(qm - qn);
                                    if (fn_tiny(G) | fn_tiny(N) | fn_tiny(X)) {
                                        if (last_m3_idx != UINT32_MAX) { fn290_materialize(last_m3_idx, p0, p2, xs, zs, b0s, b2s, c0s, c2s, ad, &ecx, &edx, &s0c, &s18, &last_edge_idx); last_m3_idx = UINT32_MAX; }
                                        if (s0c_stale && idx > start_idx && last_edge_idx != idx - 1u) {
                                            const uint32_t pi = idx - 1u;
                                            const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                                            if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                                        }
                                        o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 2; return;
                                    }
                                    ecx = cur + 0x30u; edx = cur + 0x24u; s0c = N; last_edge_idx = idx; last_m3_idx = UINT32_MAX; s0c_stale = (k < 7u);
                                    if (fn_opp(N, G)) { s18 = G; cur_bit = k + 1u; continue; }
                                    s18 = X;
                                    if (fn_opp(N, X) || fn_opp(G, X)) { cur_bit = k + 1u; continue; }
                                    o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 1; FN290_STORE_RET(0u);
                                }
                                const uint32_t tail_m3 = m3 & ~((1u << cur_bit) - 1u);
                                if (tail_m3) { last_m3_idx = i0 + (31u - (uint32_t)__builtin_clz(tail_m3)); s0c_stale = 1; }
                                continue;
                            }
                            while (m3) {
                                const uint32_t k = (uint32_t)__builtin_ctz(m3); m3 &= m3 - 1u;
                                const uint32_t idx = i0 + k, cur = ad[idx]; const u8 *v = g + cur;
                                if (!(fn_ok(rd32(v + 0x24)) & fn_ok(rd32(v + 0x2c)) & fn_ok(rd32(v + 0x30)) & fn_ok(rd32(v + 0x38)))) {
                                    if (s0c_stale && idx > 0u && last_edge_idx != idx - 1u) {
                                        const uint32_t pi = idx - 1u;
                                        const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                                        if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                                    }
                                    o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx; o->kind = 2; return;
                                }
                                const float a0 = xs[idx], a2 = zs[idx], b0 = b0s[idx], b2 = b2s[idx], c0 = c0s[idx], c2 = c2s[idx];
                                const float gm = (b2 - a2) * (p0 - a0), gn = (p2 - a2) * (b0 - a0); const uint32_t G = fn_bits(gm - gn);
                                const float hm = (p0 - b0) * (c2 - b2), hn = (p2 - b2) * (c0 - b0); const uint32_t N = fn_bits(hm - hn);
                                const float qm = (a2 - c2) * (p0 - c0), qn = (a0 - c0) * (p2 - c2); const uint32_t X = fn_bits(qm - qn);
                                if (fn_tiny(G) | fn_tiny(N) | fn_tiny(X)) {
                                    if (s0c_stale && idx > start_idx && last_edge_idx != idx - 1u) {
                                        const uint32_t pi = idx - 1u;
                                        const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                                        if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                                    }
                                    o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 2; return;
                                }
                                ecx = cur + 0x30u; edx = cur + 0x24u; s0c = N; last_edge_idx = idx; s0c_stale = (k < 7u);
                                if (fn_opp(N, G)) { s18 = G; continue; }
                                s18 = X;
                                if (fn_opp(N, X) || fn_opp(G, X)) continue;
                                o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 1; return;
                            }
                        }
                    }
                }
                for (; bi < nb; bi++) {
                    const uint32_t i0 = bi << 3;
                    const float32x4_t dx0 = vsubq_f32(vp0, vld1q_f32(&xs[i0]));
                    const float32x4_t dx1 = vsubq_f32(vp0, vld1q_f32(&xs[i0 + 4u]));
                    const float32x4_t d1_0 = vmulq_f32(dx0, dx0), d1_1 = vmulq_f32(dx1, dx1);
                    const uint32_t m1 = scc_neon_mask8(scc_vcle_f32(d1_0, vr), scc_vcle_f32(d1_1, vr), vb0, vb1);
                    if (__builtin_expect(m1 == 0u, 1)) { s0c_stale = 1; continue; }
                    const float32x4_t dz0 = vsubq_f32(vp2, vld1q_f32(&zs[i0]));
                    const float32x4_t dz1 = vsubq_f32(vp2, vld1q_f32(&zs[i0 + 4u]));
                    const float32x4_t d2_0 = vaddq_f32(d1_0, vmulq_f32(dz0, dz0));
                    const float32x4_t d2_1 = vaddq_f32(d1_1, vmulq_f32(dz1, dz1));
                    const float32x4_t dy0 = vsubq_f32(vp1, vld1q_f32(&ys[i0]));
                    const float32x4_t dy1 = vsubq_f32(vp1, vld1q_f32(&ys[i0 + 4u]));
                    const float32x4_t d3_0 = vaddq_f32(d2_0, vmulq_f32(dy0, dy0));
                    const float32x4_t d3_1 = vaddq_f32(d2_1, vmulq_f32(dy1, dy1));
                    uint32_t m3 = scc_neon_mask8(scc_vcle_f32(d3_0, vr), scc_vcle_f32(d3_1, vr), vb0, vb1);
                    if (__builtin_expect(m3 == 0u, 1)) { s0c_stale = 1; continue; }
                    if (__builtin_expect(use_v12 != 0u, 1)) {
                        uint32_t nm = 0u;
                        if (m3 & 0x0Fu) nm |= fn290_neon_need4(i0, vp0, vp2, xs, zs, b0s, b2s, c0s, c2s, vb0);
                        if (m3 & 0xF0u) nm |= fn290_neon_need4(i0 + 4u, vp0, vp2, xs, zs, b0s, b2s, c0s, c2s, vb1);
                        uint32_t need = m3 & nm;
                        if (__builtin_expect(need == 0u, 1)) {
                            last_m3_idx = i0 + (31u - (uint32_t)__builtin_clz(m3));
                            s0c_stale = 1;
                            continue;
                        }
                        uint32_t cur_bit = 0u;
                        while (need) {
                            const uint32_t k = (uint32_t)__builtin_ctz(need); need &= need - 1u;
                            const uint32_t prev_m3 = m3 & (((1u << k) - 1u) & ~((1u << cur_bit) - 1u));
                            if (prev_m3) { last_m3_idx = i0 + (31u - (uint32_t)__builtin_clz(prev_m3)); s0c_stale = 1; }
                            const uint32_t idx = i0 + k, cur = ad[idx];
                            const float a0 = xs[idx], a2 = zs[idx], b0 = b0s[idx], b2 = b2s[idx], c0 = c0s[idx], c2 = c2s[idx];
                            const float gm = (b2 - a2) * (p0 - a0), gn = (p2 - a2) * (b0 - a0); const uint32_t G = fn_bits(gm - gn);
                            const float hm = (p0 - b0) * (c2 - b2), hn = (p2 - b2) * (c0 - b0); const uint32_t N = fn_bits(hm - hn);
                            const float qm = (a2 - c2) * (p0 - c0), qn = (a0 - c0) * (p2 - c2); const uint32_t X = fn_bits(qm - qn);
                            if (fn_tiny(G) | fn_tiny(N) | fn_tiny(X)) {
                                if (last_m3_idx != UINT32_MAX) { fn290_materialize(last_m3_idx, p0, p2, xs, zs, b0s, b2s, c0s, c2s, ad, &ecx, &edx, &s0c, &s18, &last_edge_idx); last_m3_idx = UINT32_MAX; }
                                if (s0c_stale && idx > start_idx && last_edge_idx != idx - 1u) {
                                    const uint32_t pi = idx - 1u;
                                    const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                                    if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                                }
                                o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 2; return;
                            }
                            ecx = cur + 0x30u; edx = cur + 0x24u; s0c = N; last_edge_idx = idx; last_m3_idx = UINT32_MAX; s0c_stale = (k < 7u);
                            if (fn_opp(N, G)) { s18 = G; cur_bit = k + 1u; continue; }
                            s18 = X;
                            if (fn_opp(N, X) || fn_opp(G, X)) { cur_bit = k + 1u; continue; }
                            o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 1; FN290_STORE_RET(0u);
                        }
                        const uint32_t tail_m3 = m3 & ~((1u << cur_bit) - 1u);
                        if (tail_m3) { last_m3_idx = i0 + (31u - (uint32_t)__builtin_clz(tail_m3)); s0c_stale = 1; }
                        continue;
                    }
                    while (m3) {
                        const uint32_t k = (uint32_t)__builtin_ctz(m3); m3 &= m3 - 1u;
                        const uint32_t idx = i0 + k, cur = ad[idx]; const u8 *v = g + cur;
                        if (!(fn_ok(rd32(v + 0x24)) & fn_ok(rd32(v + 0x2c)) & fn_ok(rd32(v + 0x30)) & fn_ok(rd32(v + 0x38)))) {
                            if (s0c_stale && idx > start_idx && last_edge_idx != idx - 1u) {
                                const uint32_t pi = idx - 1u;
                                const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                                if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                            }
                            o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 2; return;
                        }
                        const float a0 = xs[idx], a2 = zs[idx], b0 = b0s[idx], b2 = b2s[idx], c0 = c0s[idx], c2 = c2s[idx];
                        const float gm = (b2 - a2) * (p0 - a0), gn = (p2 - a2) * (b0 - a0); const uint32_t G = fn_bits(gm - gn);
                        const float hm = (p0 - b0) * (c2 - b2), hn = (p2 - b2) * (c0 - b0); const uint32_t N = fn_bits(hm - hn);
                        const float qm = (a2 - c2) * (p0 - c0), qn = (a0 - c0) * (p2 - c2); const uint32_t X = fn_bits(qm - qn);
                        if (fn_tiny(G) | fn_tiny(N) | fn_tiny(X)) {
                            if (s0c_stale && idx > start_idx && last_edge_idx != idx - 1u) {
                                const uint32_t pi = idx - 1u;
                                const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                                if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                            }
                            o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 2; return;
                        }
                        ecx = cur + 0x30u; edx = cur + 0x24u; s0c = N; last_edge_idx = idx; s0c_stale = (k < 7u);
                        if (fn_opp(N, G)) { s18 = G; continue; }
                        s18 = X;
                        if (fn_opp(N, X) || fn_opp(G, X)) continue;
                        o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = idx - start_idx; o->kind = 1; return;
                    }
                }
                i = nb << 3;
                if (last_m3_idx != UINT32_MAX) {
                    fn290_materialize(last_m3_idx, p0, p2, xs, zs, b0s, b2s, c0s, c2s, ad, &ecx, &edx, &s0c, &s18, &last_edge_idx);
                    last_m3_idx = UINT32_MAX;
                }
            }
#endif
            for (; i < nn; i++) {
                const float a0 = xs[i], dx = p0 - a0, sx = dx * dx;
                if (sx > r) { s0c_stale = 1; continue; }
                const float a2 = zs[i], dz = p2 - a2, sxz = sx + dz * dz;
                if (sxz > r) { s0c_stale = 1; continue; }
                const float a1 = ys[i], dy = p1 - a1, sxyz = sxz + dy * dy;
                if (sxyz > r) { s0c_stale = 1; continue; }
                const uint32_t cur = ad[i]; const u8 *v = g + cur;
                if (!ch->ok_v12_fn && !(fn_ok(rd32(v + 0x24)) & fn_ok(rd32(v + 0x2c)) & fn_ok(rd32(v + 0x30)) & fn_ok(rd32(v + 0x38)))) {
                    if (s0c_stale && i > 0u && last_edge_idx != i - 1u) {
                        const uint32_t pi = i - 1u;
                        const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                        if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                    }
                    o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = i; o->kind = 2; return;
                }
                const float b0 = b0s[i], b2 = b2s[i], c0 = c0s[i], c2 = c2s[i];
                const float gm = (b2 - a2) * (p0 - a0), gn = (p2 - a2) * (b0 - a0); const uint32_t G = fn_bits(gm - gn);
                const float hm = (p0 - b0) * (c2 - b2), hn = (p2 - b2) * (c0 - b0); const uint32_t N = fn_bits(hm - hn);
                const float qm = (a2 - c2) * (p0 - c0), qn = (a0 - c0) * (p2 - c2); const uint32_t X = fn_bits(qm - qn);
                if (fn_tiny(G) | fn_tiny(N) | fn_tiny(X)) {
                    if (s0c_stale && i > 0u && last_edge_idx != i - 1u) {
                        const uint32_t pi = i - 1u;
                        const float px_ = p0 - xs[pi], s1 = px_ * px_; s0c = fn_bits(s1);
                        if (s0c <= rb) { const float pz_ = p2 - zs[pi], s2 = s1 + pz_ * pz_; s0c = fn_bits(s2); if (s0c <= rb) { const float py_ = p1 - ys[pi]; s0c = fn_bits(s2 + py_ * py_); } }
                    }
                    o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = i; o->kind = 2; return;
                }
                ecx = cur + 0x30u; edx = cur + 0x24u; s0c = N; last_edge_idx = i; s0c_stale = 0;
                if (fn_opp(N, G)) { s18 = G; continue; }
                s18 = X;
                if (fn_opp(N, X) || fn_opp(G, X)) continue;
                o->ebx = cur; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = i; o->kind = 1; FN290_STORE_RET(0u);
            }
            if (s0c_stale && last_edge_idx != nn - 1u) {
                const float dx = p0 - ch->last_x, sx = dx * dx; s0c = fn_bits(sx);
                if (s0c <= rb) {
                    const float dz = p2 - ch->last_z, sxz = sx + dz * dz; s0c = fn_bits(sxz);
                    if (s0c <= rb) { const float dy = p1 - ch->last_y; s0c = fn_bits(sxz + dy * dy); }
                }
            }
            o->ebx = 0; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = nn; o->kind = 0; FN290_STORE_RET(last_edge_idx == UINT32_MAX);
        }
    }
    pf = sa2v_mesh_pf; if (pf) { mpf_init(&mp, ebx); if (pf & 4) mpr_begin(&mr, ebx); }   /* mesh_pf (sa2v_meshpf.h): prefetch only */
    for (;;) {
        if (ebx - (esp - 0x38u) < 0x54u) goto out;   /* a polygon read [EBX, EBX + 38h) could overlap [ESP + 0Ch, ESP + 1Ch) */
        if (pf) {
            uint32_t cov;
            if ((pf & 4) && mpr_node(g, &mr, &mp, n, ebx)) cov = n != 0; else cov = mpf_node(g, &mp, ebx);
#if !defined(__arm__)
            if (sa2v_meshpf_mut == 1 && cov && n == 7) { ebx = 0; kind = 0; goto out; }   /* host proof mutant: the chain cut after 8 polygons */
#else
            (void)cov;
#endif
        }
        const u8 *v = g + ebx;
        uint32_t x18, x1c, x20, nx = 1u;   /* nx: the next pointer from the mirror (bit 0 set: read it from the node) */
        const uint32_t ri = sc_ror6(ebx - SC_BASE);   /* record number; >= 2^26 when not on a record boundary */
        if (sc && ri < SC_N) {   /* sensor_cache (sa2v_sensorc.h) */
            uint32_t *rr = sa2v_sc_rec[ri];
            uint32_t w0 = rr[0];
            if (__builtin_expect(!(w0 & 1u), 0)) {
                const uint32_t n0 = rd32(v);
                x18 = rd32(v + 0x18); x1c = rd32(v + 0x1c); x20 = rd32(v + 0x20);
                if (n0 & 3u) goto direct;
                rr[1] = x18; rr[2] = x1c; rr[3] = x20;
                w0 = n0 | 1u | ((fn_ok(x18) & fn_ok(x1c) & fn_ok(x20)) ? 0u : 2u); rr[0] = w0;
                if (ri >= sa2v_sc_hi) sa2v_sc_hi = ri + 1u;
                sa2v_sc_stat[2]++;
            }
#if !defined(__arm__)
            sa2v_sc_stat[1]++;
            if (sa2v_sc_mut == 2) rr[1] ^= (rr[1] & 0x7fffffffu) ? 0x80000000u : 0u;   /* host mutant: v0 x sign flipped (a one-ulp change was too weak for the A/B hashes) */
#endif
            if (w0 & 2u) goto out;
            x18 = rr[1]; x1c = rr[2]; x20 = rr[3]; nx = w0 & ~3u;
        } else {
        direct:
            x18 = rd32(v + 0x18); x1c = rd32(v + 0x1c); x20 = rd32(v + 0x20);
            if (!(fn_ok(x18) & fn_ok(x1c) & fn_ok(x20))) goto out;
        }
        float a0, a1, a2; memcpy(&a0, &x18, 4); memcpy(&a1, &x1c, 4); memcpy(&a2, &x20, 4);
        uint32_t t0c;
        {   /* 0x48C2F7..0x48C365: |P - v0|^2 by axis x, then + z, then + y; each partial sum stored, reject when > r */
            const float dx = p0 - a0; const float sx = dx * dx; t0c = fn_bits(sx);
            if (!(sx <= r)) goto rej;
            const float dz = p2 - a2; const float qz = dz * dz; const float sxz = sx + qz; t0c = fn_bits(sxz);
            if (!(sxz <= r)) goto rej;
            const float dy = p1 - a1; const float qy = dy * dy; const float sxyz = sxz + qy; t0c = fn_bits(sxyz);
            if (!(sxyz <= r)) goto rej;
        }
        {   /* 0x48C36B..0x48C408: the three edge cross products in x/z and their sign tests */
            if (!(fn_ok(rd32(v + 0x24)) & fn_ok(rd32(v + 0x2c)) & fn_ok(rd32(v + 0x30)) & fn_ok(rd32(v + 0x38)))) goto out;
            const float b0 = ldf(v + 0x24), b2 = ldf(v + 0x2c), c0 = ldf(v + 0x30), c2 = ldf(v + 0x38);
            const float g1 = b2 - a2, g2 = p0 - a0, g3 = p2 - a2, g4 = b0 - a0;
            const float gm = g1 * g2, gn = g3 * g4; const uint32_t G = fn_bits(gm - gn);
            const float h1 = p0 - b0, h2 = c2 - b2, h3 = p2 - b2, h4 = c0 - b0;
            const float hm = h1 * h2, hn = h3 * h4; const uint32_t N = fn_bits(hm - hn);
            const float q1 = a2 - c2, q2 = p0 - c0, q3 = a0 - c0, q4 = p2 - c2;
            const float qm = q1 * q2, qn = q3 * q4; const uint32_t X = fn_bits(qm - qn);
            if (fn_tiny(G) | fn_tiny(N) | fn_tiny(X)) goto out;   /* hold: nothing of this polygon committed */
            ecx = ebx + 0x30u; edx = ebx + 0x24u; s0c = N;
            if (fn_opp(N, G)) { s18 = G; goto next; }
            s18 = X;
            if (fn_opp(N, X) || fn_opp(G, X)) goto next;
            kind = 1; goto out;
        }
    rej:
        s0c = t0c;
    next:
        n++;
        ebx = (nx & 1u) ? rd32(v) : nx;
        if (!ebx) { kind = 0; goto out; }
    }
    }
out:
    if (pf & 4) mpr_end(&mr);
    o->ebx = ebx; o->ecx = ecx; o->edx = edx; o->s0c = s0c; o->s18 = s18; o->n = n; o->kind = kind;
}
/* fields of a verify mismatch: 1 EBX, 2 ECX, 4 EDX, 8 [ESP+0Ch], 10h [ESP+18h], 20h [ESP+10h], 40h the stop point */
static __attribute__((noinline)) void fn290_chk(const u8 *g, uint32_t esp, uint32_t ebx, uint32_t ecx, uint32_t edx, const fn290_res *p, int pos_ok) {
    uint32_t f = 0;
    if (!pos_ok) f |= 0x40;
    if (ebx != p->ebx) f |= 1;
    if (ecx != p->ecx) f |= 2;
    if (edx != p->edx) f |= 4;
    if (rd32(g + esp + 0xc) != p->s0c) f |= 8;
    if (rd32(g + esp + 0x18) != p->s18) f |= 0x10;
    if (rd32(g + esp + 0x10) != p->ebx) f |= 0x20;
    fn_ver++; fn_mfield |= f; fn_mism += f != 0;
#if !defined(__arm__)
    static int shown;
    if (f && shown++ < 8) { printf("FASTNAT FAIL fields 0x%x kind %d n %u ebx %08x/%08x\n", f, p->kind, p->n, ebx, p->ebx); fflush(stdout); }
#endif
}
#if !defined(__arm__)
static void fn_out(const char *l);
void sa2v_fastnat_dump(void (*out)(const char *));
#define FN_HOSTLINE() do { if ((fn_scan & 0xFFFu) == 0) sa2v_fastnat_dump(fn_out); } while (0)   /* host: every 4096 scans */
#else
#define FN_HOSTLINE() ((void)0)
#endif

#if !defined(__arm__)
/* host probe SA2V_FN_CHAIN=1 (branch shnext 2026-11-16): per scan, the node chain (start ebx, n + 1 nodes) vs the chain last
 * seen from the same start; per tick (fc word 0x174B03C) the distinct nodes and the visits. Prints FNCHAIN at exit. */
static int fnc_on = -1;
static uint32_t fnc_scans, fnc_same, fnc_nodes, fnc_pos_ok, fnc_ticks, fnc_dist_sum, fnc_vis_sum, fnc_fc, fnc_starts_sum, fnc_maxlen;
#define FNC_SLOTS 64
static uint32_t fnc_key[FNC_SLOTS], fnc_len[FNC_SLOTS], fnc_ad[FNC_SLOTS][256];
static uint32_t fnc_tset[4096], fnc_tn, fnc_sset[256], fnc_sn;
static void fnc_note(const u8 *g, uint32_t start, uint32_t n) {
    if (fnc_on < 0) { const char *e = getenv("SA2V_FN_CHAIN"); fnc_on = e && atoi(e); }
    if (!fnc_on) return;
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    if (fc != fnc_fc) { if (fnc_scans) { fnc_ticks++; fnc_dist_sum += fnc_tn; fnc_starts_sum += fnc_sn; } fnc_fc = fc; fnc_tn = 0; fnc_sn = 0; memset(fnc_tset, 0, sizeof fnc_tset); memset(fnc_sset, 0, sizeof fnc_sset); }
    uint32_t ad[256], k = 0, e = start;
    while (k < 256 && k <= n && e) { ad[k++] = e; e = rd32(g + e); }
    if (k > fnc_maxlen) fnc_maxlen = k;
    { static uint32_t dh[16], an[8], cnt; static int64_t dv[16];
      for (uint32_t i = 0; i + 1 < k; i++) { int64_t d = (int64_t)ad[i + 1] - ad[i]; int j; for (j = 0; j < 16 && dh[j] && dv[j] != d; j++); if (j < 16) { dv[j] = d; dh[j]++; } }
      for (uint32_t i = 0; i < k; i++) an[(ad[i] & 63) >> 3]++;
      if (++cnt % 20000 == 0) { printf("FNDELTA"); for (int j = 0; j < 16 && dh[j]; j++) printf(" %lld:%u", (long long)dv[j], dh[j]); printf(" | align64/8"); for (int j = 0; j < 8; j++) printf(" %u", an[j]); printf("\n"); } }
    fnc_scans++; fnc_nodes += k; fnc_vis_sum += k;
    for (uint32_t i = 0; i < k; i++) { uint32_t h = (ad[i] >> 2) * 2654435761u >> 20; while (fnc_tset[h] && fnc_tset[h] != ad[i]) h = (h + 1) & 4095; if (!fnc_tset[h]) { fnc_tset[h] = ad[i]; fnc_tn++; } }
    { uint32_t h = (start >> 2) * 2654435761u >> 24; while (fnc_sset[h] && fnc_sset[h] != start) h = (h + 1) & 255; if (!fnc_sset[h]) { fnc_sset[h] = start; fnc_sn++; } }
    const uint32_t sl = (start >> 2) * 2654435761u >> 26;
    if (fnc_key[sl] == start) {
        uint32_t ok = 0; for (uint32_t i = 0; i < k && i < fnc_len[sl]; i++) ok += fnc_ad[sl][i] == ad[i];
        fnc_pos_ok += ok; fnc_same += (ok == k && fnc_len[sl] == k);
    }
    fnc_key[sl] = start; fnc_len[sl] = k; memcpy(fnc_ad[sl], ad, k * 4);
    if ((fnc_scans & 0x3FFFu) == 0) { void fnc_dump_(void); fnc_dump_(); }
}
static void fnc_dump(void) {
    if (fnc_on > 0) printf("FNCHAIN scans %u nodes %u (%.1f/scan, max %u) same-chain-as-last-from-start %u (%.1f %%) nodes at a predicted address %.1f %% | ticks %u: distinct nodes %.1f/tick, visits %.1f/tick, distinct starts %.1f/tick\n",
                           fnc_scans, fnc_nodes, fnc_scans ? (double)fnc_nodes / fnc_scans : 0, fnc_maxlen, fnc_same, fnc_scans ? 100.0 * fnc_same / fnc_scans : 0,
                           fnc_nodes ? 100.0 * fnc_pos_ok / fnc_nodes : 0, fnc_ticks, fnc_ticks ? (double)fnc_dist_sum / fnc_ticks : 0,
                           fnc_ticks ? (double)fnc_vis_sum / fnc_ticks : 0, fnc_ticks ? (double)fnc_starts_sum / fnc_ticks : 0);
}
void fnc_dump_(void) { fnc_dump(); fflush(stdout); }
#define FNC_NOTE(g, st, n) fnc_note(g, st, n)
#else
#define FNC_NOTE(g, st, n) ((void)0)
#endif
#if !defined(__arm__)
/* host probe SA2V_SC_CENSUS=1 (branch sensor 2026-11-16): are the polygon nodes the scan reads written while they are in use?
 * Per visited node a 64-byte snapshot; on each later visit compare: changed within the same tick / across ticks. Prints SCCENSUS. */
static int scc_on = -1;
#define SCC_N 32768u
static uint32_t scc_key[SCC_N], scc_fc[SCC_N]; static uint8_t scc_snap[SCC_N][64];
static uint64_t scc_vis, scc_new, scc_same_tick, scc_chg_tick, scc_chg_cross, scc_cross, scc_lo = 0xffffffffu, scc_hi, scc_full;
static uint32_t scc_chgoff[16];
static void scc_dump(void) {
    if (scc_on <= 0) return;
    printf("SCCENSUS visits %llu new %llu | revisit same tick %llu changed %llu | later tick %llu changed %llu | range %08llx..%08llx full %llu | changed words",
           (unsigned long long)scc_vis, (unsigned long long)scc_new, (unsigned long long)scc_same_tick, (unsigned long long)scc_chg_tick,
           (unsigned long long)scc_cross, (unsigned long long)scc_chg_cross, (unsigned long long)scc_lo, (unsigned long long)scc_hi, (unsigned long long)scc_full);
    for (int i = 0; i < 16; i++) printf(" %u", scc_chgoff[i]);
    printf("\n"); fflush(stdout);
}
static void sct_arm(const u8 *g);
static void scc_note(const u8 *g, uint32_t start, uint32_t n) {
    if (scc_on < 0) { const char *e = getenv("SA2V_SC_CENSUS"); scc_on = e && atoi(e); }
    sct_arm(g);
    if (!scc_on) return;
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    uint32_t e = start;
    for (uint32_t k = 0; k <= n && e; k++, e = rd32(g + e)) {
        scc_vis++; if (e < scc_lo) scc_lo = e; if (e > scc_hi) scc_hi = e;
        uint32_t h = (e >> 6) * 2654435761u >> 17, t = 0;
        while (scc_key[h] && scc_key[h] != e && t < SCC_N) { h = (h + 1) & (SCC_N - 1); t++; }
        if (t >= SCC_N) { scc_full++; continue; }
        if (!scc_key[h]) { scc_key[h] = e; scc_fc[h] = fc; memcpy(scc_snap[h], g + e, 64); scc_new++; continue; }
        const int same = scc_fc[h] == fc; int chg = memcmp(scc_snap[h], g + e, 64) != 0;
        if (chg) for (int w = 0; w < 16; w++) if (memcmp(scc_snap[h] + 4 * w, g + e + 4 * w, 4)) scc_chgoff[w]++;
        if (same) { scc_same_tick++; scc_chg_tick += chg; } else { scc_cross++; scc_chg_cross += chg; }
        scc_fc[h] = fc; if (chg) memcpy(scc_snap[h], g + e, 64);
    }
}

/* host probe SA2V_SC_TRAP=1: from tick 200 the node pool pages (guest 0x194F000..0x1971000) are read-only; every write is
 * recorded by writer (host symbol via dladdr) and field (offset in the 64-byte record, records at 30h mod 40h). SCTRAP lines. */
#include <signal.h>
#include <sys/mman.h>
#include <dlfcn.h>
#include <sys/ucontext.h>
static const u8 *sct_g; static int sct_armed, sct_pg = -1;
static struct { const void *sym; uint64_t n, vis, vischg, ent, chg; uint32_t fmask, lastfc, ticks, lo, hi; } sct_w[32];
static uint32_t sct_old, sct_ga; static int sct_k = -1;
static int scc_has(uint32_t e);
#define SCT_LO 0x194F000u
#define SCT_HI 0x1990000u
static void sct_segv(int sig, siginfo_t *si, void *ucv) {
    ucontext_t *uc = (ucontext_t *)ucv; const u8 *a = (const u8 *)si->si_addr;
    if (sct_g && a >= sct_g + SCT_LO && a < sct_g + SCT_HI) {
        const uint32_t ga = (uint32_t)(a - sct_g);
        Dl_info di; const void *sym = (const void *)uc->uc_mcontext->__ss.__rip;
        if (dladdr(sym, &di) && di.dli_saddr) sym = di.dli_saddr;
        int k = 0; while (k < 31 && sct_w[k].n && sct_w[k].sym != sym) k++;
        sct_w[k].sym = sym; if (!sct_w[k].n || ga < sct_w[k].lo) sct_w[k].lo = ga; if (ga > sct_w[k].hi) sct_w[k].hi = ga; sct_w[k].n++; sct_w[k].fmask |= 1u << (((ga - 0x30u) & 0x3fu) >> 2);
        const uint32_t fc = rd32(sct_g + 0x0174B03Cu); if (fc != sct_w[k].lastfc) { sct_w[k].lastfc = fc; sct_w[k].ticks++; }
        { const uint32_t b = ga - ((ga - 0x30u) & 0x3fu); int ent = 0, nn = 0;
          for (uint32_t o = rd32(sct_g + 0x1a5a400u); o && nn < 4096; o = rd32(sct_g + o), nn++) if (o == b) { ent = 1; break; }
          sct_w[k].ent += ent; if (scc_has(b)) { sct_w[k].vis++; sct_k = k; } else sct_k = 100 + k; }
        sct_ga = ga & ~3u; sct_old = rd32(sct_g + sct_ga);
        sct_pg = (int)(ga >> 12);
        mprotect((void *)(sct_g + ((size_t)sct_pg << 12)), 4096, PROT_READ | PROT_WRITE);
        uc->uc_mcontext->__ss.__rflags |= 0x100; return;
    }
    signal(sig, SIG_DFL); raise(sig);
}
static void sct_trap(int sig, siginfo_t *si, void *ucv) {
    (void)sig; (void)si; ucontext_t *uc = (ucontext_t *)ucv; uc->uc_mcontext->__ss.__rflags &= ~0x100ull;
    if (sct_k >= 0) { const int vis = sct_k < 100, k = vis ? sct_k : sct_k - 100; const int chg = rd32(sct_g + sct_ga) != sct_old;
        sct_w[k].chg += chg; if (vis) sct_w[k].vischg += chg; sct_k = -1; }
    if (sct_pg >= 0) { mprotect((void *)(sct_g + ((size_t)sct_pg << 12)), 4096, PROT_READ); sct_pg = -1; }
}
static void sct_dump(void) {
    if (!sct_armed) return;
    for (int k = 0; k < 32 && sct_w[k].n; k++) {
        Dl_info di; const char *nm = dladdr(sct_w[k].sym, &di) && di.dli_sname ? di.dli_sname : "?";
        printf("SCTRAP writer %s writes %llu ticks %u fields(word mask) 0x%04x | value changed %llu | to scanned nodes %llu changed %llu | to list entries %llu | range %08x..%08x\n", nm, (unsigned long long)sct_w[k].n, sct_w[k].ticks, sct_w[k].fmask,
               (unsigned long long)sct_w[k].chg, (unsigned long long)sct_w[k].vis, (unsigned long long)sct_w[k].vischg, (unsigned long long)sct_w[k].ent, sct_w[k].lo, sct_w[k].hi);
    }
    fflush(stdout);
}
static void sct_arm(const u8 *g) {
    static int on = -1; if (on < 0) { const char *e = getenv("SA2V_SC_TRAP"); on = e && atoi(e); }
    if (!on || sct_armed || rd32(g + 0x0174B03Cu) < 200u) return;
    sct_g = g; sct_armed = 1;
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = sct_segv; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL);
    sa.sa_sigaction = sct_trap; sigaction(SIGTRAP, &sa, NULL);
    mprotect((void *)(g + SCT_LO), SCT_HI - SCT_LO, PROT_READ);
}
static int scc_has(uint32_t e) {
    uint32_t h = (e >> 6) * 2654435761u >> 17, t = 0;
    while (scc_key[h] && scc_key[h] != e && t < SCC_N) { h = (h + 1) & (SCC_N - 1); t++; }
    return scc_key[h] == e;
}
__attribute__((destructor)) static void scc_fin(void) { scc_dump(); }
#define SCC_NOTE(g, st, n) scc_note(g, st, n)

/* host model SA2V_SC_SIM=1 (branch sensor): line misses of the scan's node reads in a Cortex-A9-like L1 (32 KB, 4-way, 32-byte lines, LRU),
 * scan traffic only, for the direct layout (lines of +00h and +18h..+23h of each node) and the mirror (the 16-byte record), with the L1
 * emptied at each tick (policy T: everything else of the tick evicts it) or before each scan (policy S). SCSIM line. */
typedef struct { uint32_t tag[256][4]; uint8_t age[256][4]; uint64_t miss, acc; } scsim_c;
static scsim_c scs_c[2][2]; static int scs_on = -1; static uint32_t scs_fc, scs_ticks;
static void scs_flush(scsim_c *c) { memset(c->tag, 0xff, sizeof c->tag); memset(c->age, 0, sizeof c->age); }
static void scs_acc(scsim_c *c, uint32_t a) {
    const uint32_t ln = a >> 5, set = ln & 255u; c->acc++;
    int w = -1, old = 0;
    for (int i = 0; i < 4; i++) { if (c->tag[set][i] == ln) w = i; if (c->age[set][i] > c->age[set][old]) old = i; }
    if (w < 0) { c->miss++; w = old; c->tag[set][w] = ln; }
    for (int i = 0; i < 4; i++) if (c->age[set][i] < 255) c->age[set][i]++;
    c->age[set][w] = 0;
}
static void scs_dump(void) {
    if (scs_on <= 0) return;
    printf("SCSIM ticks %u | direct: per tick T %.1f misses (%.1f acc) S %.1f | mirror: T %.1f (%.1f acc) S %.1f\n", scs_ticks,
           scs_ticks ? (double)scs_c[0][0].miss / scs_ticks : 0, scs_ticks ? (double)scs_c[0][0].acc / scs_ticks : 0, scs_ticks ? (double)scs_c[0][1].miss / scs_ticks : 0,
           scs_ticks ? (double)scs_c[1][0].miss / scs_ticks : 0, scs_ticks ? (double)scs_c[1][0].acc / scs_ticks : 0, scs_ticks ? (double)scs_c[1][1].miss / scs_ticks : 0);
    fflush(stdout);
}
static void scs_note(const u8 *g, uint32_t start, uint32_t n) {
    if (scs_on < 0) { const char *e = getenv("SA2V_SC_SIM"); scs_on = e && atoi(e); if (scs_on) for (int i = 0; i < 4; i++) scs_flush(&scs_c[i >> 1][i & 1]); }
    if (!scs_on) return;
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    if (fc != scs_fc) { scs_fc = fc; scs_ticks++; scs_flush(&scs_c[0][0]); scs_flush(&scs_c[1][0]); }
    scs_flush(&scs_c[0][1]); scs_flush(&scs_c[1][1]);
    uint32_t e = start;
    for (uint32_t k = 0; k <= n && e; k++, e = rd32(g + e)) {
        for (int p = 0; p < 2; p++) { scs_acc(&scs_c[0][p], e); scs_acc(&scs_c[0][p], e + 0x18u); scs_acc(&scs_c[0][p], e + 0x20u); }
        const uint32_t ri = (e - SC_BASE) >> 6;
        const uint32_t ma = 0x10000000u + ri * 16u;   /* the mirror: a 32-byte aligned array */
        for (int p = 0; p < 2; p++) scs_acc(&scs_c[1][p], ma);
    }
}
#define SCS_NOTE(g, st, n) scs_note(g, st, n)
#else
#define SCC_NOTE(g, st, n) ((void)0)
#define SCS_NOTE(g, st, n) ((void)0)
#endif
/* sensor_cache entry (sa2v_sensorc.h): 1 = the mirror may be used by this scan (game thread, outside 0x48BE80, cleared if dirty) */
static inline __attribute__((always_inline)) int sc_begin(void) {
    if (sa2v_sc_depth) { sa2v_sc_stat[8]++; return 0; }
#if defined(__arm__)
    const uintptr_t tp = sa2v_self_tp();
#else
    const uintptr_t tp = (uintptr_t)pthread_self();
#endif
    if (__builtin_expect(sa2v_sc_owner != tp, 0)) { if (sa2v_sc_owner) { sa2v_sc_stat[7]++; return 0; } sa2v_sc_owner = tp; }
    if (__builtin_expect(sa2v_sc_dirty, 0)) {
#if !defined(__arm__)
        if (sa2v_sc_mut != 1)
#endif
        { memset(sa2v_sc_rec, 0, (size_t)sa2v_sc_hi * 16u); sa2v_sc_hi = 0; sa2v_sc_stat[3]++; }
        sa2v_sc_dirty = 0;
    }
    sa2v_sc_stat[0]++;
    return 1;
}
/* verify (sensor_cache=2): the mirror scan against the direct scan; and every mirrored record of the chain against memory */
static __attribute__((noinline)) void sc_verify(const u8 *g, uint32_t start, const fn290_res *c, const fn290_res *d) {
    const int bad = c->ebx != d->ebx || c->ecx != d->ecx || c->edx != d->edx || c->s0c != d->s0c || c->s18 != d->s18 || c->n != d->n || c->kind != d->kind;
    sa2v_sc_stat[bad ? 5 : 4]++;
    uint32_t e = start;
    for (uint32_t k = 0; k <= d->n && e; k++, e = rd32(g + e)) {
        if (e - SC_BASE >= SC_N * 0x40u || ((e - SC_BASE) & 0x3fu)) continue;
        const uint32_t *rr = sa2v_sc_rec[(e - SC_BASE) >> 6];
        if (!(rr[0] & 1u)) continue;
        sa2v_sc_stat[6] += ((rr[0] & ~3u) != rd32(g + e)) + (rr[1] != rd32(g + e + 0x18)) + (rr[2] != rd32(g + e + 0x1c)) + (rr[3] != rd32(g + e + 0x20));
    }
#if !defined(__arm__)
    static int shown;
    if (bad && shown++ < 8) { printf("SENSORC FAIL start %08x kind %d/%d n %u/%u ebx %08x/%08x\n", start, c->kind, d->kind, c->n, d->n, c->ebx, d->ebx); fflush(stdout); }
#endif
}
static inline __attribute__((always_inline)) void sc290_run(const u8 *g, uint32_t edi, uint32_t esp, double rd, uint32_t ebx,
                                                            uint32_t ecx, uint32_t edx, fn290_res *o) {
    const int m = sa2v_sensor_cache;
    if (__builtin_expect(m != 0, 1) && sc_begin()) {
        if (m == 1) { fn290_scan(g, edi, esp, rd, ebx, ecx, edx, o, 1); return; }
        fn290_res c; fn290_scan(g, edi, esp, rd, ebx, ecx, edx, &c, 1);
        fn290_scan(g, edi, esp, rd, ebx, ecx, edx, o, 0);
        sc_verify(g, ebx, &c, o);
        return;
    }
    fn290_scan(g, edi, esp, rd, ebx, ecx, edx, o, 0);
}
#if !defined(__arm__)
#include <x86intrin.h>
static uint64_t sc_tsc, sc_t0_;
#define SC_T0() (sc_t0_ = __rdtsc())
#define SC_T1() (sc_tsc += __rdtsc() - sc_t0_)
#else
#define SC_T0() ((void)0)
#define SC_T1() ((void)0)
#endif
/* body_48c290 locals (after X86C_PROLOGUE): the verify prediction, the polygon handed to the generated code */
#define FN290_DECL uint32_t FN_START_; (void)FN_START_; fn290_res fn_pr; int fn_pend = 0; uint32_t fn_c = 0, fn_holdp = 0; (void)fn_pr; (void)fn_pend; (void)fn_c; (void)fn_holdp;
/* at L_48c2f7 (each polygon's start); the x87 holds (+0, r) = (x[0], x[1]) */
#define FN290_HEAD() do { \
        if (p24 && sa2v_fastnat) { \
            if (fn_pend) { \
                ++fn_c; \
                if (fn_pr.kind == 2 && fn_c == fn_pr.n) { fn290_chk(g, esp, ebx, ecx, edx, &fn_pr, 1); fn_pend = 0; fn_holdp = ebx; } \
                else if (fn_c > fn_pr.n - (fn_pr.kind == 0)) { fn290_chk(g, esp, ebx, ecx, edx, &fn_pr, 0); fn_pend = 0; } \
            } \
            if (!fn_pend && fn_holdp != 0xFFFFFFFFu && ebx != fn_holdp) { \
                FN_START_ = ebx; SC_T0(); sc290_run(g, edi, esp, x[1], ebx, ecx, edx, &fn_pr); SC_T1(); fn_scan++; FNC_NOTE(g, FN_START_, fn_pr.n); SCC_NOTE(g, FN_START_, fn_pr.n); SCS_NOTE(g, FN_START_, fn_pr.n); fn_poly += fn_pr.n; FN_HOSTLINE(); \
                if (sa2v_fastnat == 1) { \
                    if (fn_pr.kind == 3) { fn_hold++; fn_holdp = 0xFFFFFFFFu; } else { \
                    ebx = fn_pr.ebx; ecx = fn_pr.ecx; edx = fn_pr.edx; \
                    wr32(gp(g, esp) + 0xc, fn_pr.s0c); wr32(gp(g, esp) + 0x18, fn_pr.s18); wr32(gp(g, esp) + 0x10, ebx); \
                    if (fn_pr.kind == 1) { esi = ebx + 0x18u; goto L_48c40e; } \
                    if (fn_pr.kind == 0) { fl_z = 1; fl_s = 0; goto L_48c5cd; } \
                    fn_hold++; fn_holdp = ebx; } \
                } else if (fn_pr.kind == 3) { fn_hold++; fn_holdp = 0xFFFFFFFFu; } \
                else if (fn_pr.kind == 2 && fn_pr.n == 0) { fn_hold++; fn_holdp = ebx; } \
                else { fn_pend = 1; fn_c = 0; if (fn_pr.kind == 2) fn_hold++; } \
            } \
        } \
    } while (0)
/* at L_48c40e (kind 1) and L_48c5cd (kind 0), reached only from the polygon loop */
#define FN290_AT(k) do { \
        if (fn_pend) { fn290_chk(g, esp, ebx, ecx, edx, &fn_pr, fn_pr.kind == (k) && fn_c == fn_pr.n - ((k) == 0)); fn_pend = 0; } \
    } while (0)
void sa2v_fastnat_dump(void (*out)(const char *)) {
    if (!sa2v_fastnat && !fn_ver) return;
    char b[240];
    snprintf(b, sizeof b, "FASTNAT mode %d scans %u polys %u hold %u verify %u mism %u fields 0x%x", sa2v_fastnat, (unsigned)fn_scan,
             (unsigned)fn_poly, (unsigned)fn_hold, (unsigned)fn_ver, (unsigned)fn_mism, (unsigned)fn_mfield);
    out(b);
#if !defined(__arm__)
    scc_dump(); sct_dump(); scs_dump(); sa2v_sensorc_dump(out); { extern void sa2v_scgen_dump(void (*)(const char *)) __attribute__((weak)); if (sa2v_scgen_dump) sa2v_scgen_dump(out); }   /* hunt-scgen: SCGEN line (host, same line: PGO) */
    { char t[96]; snprintf(t, sizeof t, "SCTIME scan tsc %llu per scan %.1f", (unsigned long long)sc_tsc, fn_scan ? (double)sc_tsc / fn_scan : 0.0); out(t); }
    sa2v_meshpf_dump(out);   /* host: with the FASTNAT line (the game calls it from main.c) */
#endif
}
#if !defined(__arm__)
static void fn_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void fastnat_env(void) {
    const char *e = getenv("SA2V_FASTNAT"); if (e) sa2v_fastnat = atoi(e);
    e = getenv("SA2V_MESH_PF"); if (e) sa2v_mesh_pf = atoi(e);
    e = getenv("SA2V_MESH_PF_D"); if (e) sa2v_mesh_pf_d = atoi(e);
    e = getenv("SA2V_MESHPF_MUT"); if (e) sa2v_meshpf_mut = atoi(e);
    e = getenv("SA2V_SENSOR_CACHE"); if (e) sa2v_sensor_cache = atoi(e);
    e = getenv("SA2V_SC_MUT"); if (e) sa2v_sc_mut = atoi(e);
}
__attribute__((destructor)) static void fastnat_stats(void) { sa2v_fastnat_dump(fn_out); }
#endif
#endif
