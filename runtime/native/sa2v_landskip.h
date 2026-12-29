/* Certain-miss skipping in the land collision query 0x48CE40 (native body_48ce40, sa2v_native_ninja2.c), land-query FPS
 * helper 2026-10-28 (work/fps-helpers-20261028/landquery/RESULT.md). run.cfg land_skip= (main.c) / host env
 * SA2V_LAND_SKIP: bit 1 = skip polygons whose y test (plane distance) misses at every pass; bit 2 (with bit 1) = also
 * those whose in-plane triangle test misses where the y test could pass (lq_miss). Default 0: the unchanged body.
 *
 * Per polygon of the object's chain, 0x48CE40 first builds the polygon frame (normal 0x48AF70, _CIsqrt, 0x77F3A0,
 * acos/atan2 angles to Ninja units through _ftol, the matrix at the stack top cleared and rotated 0x4274E0/0x4275B0,
 * four 0x426D50 transforms) and only then tests the swept probe points P + t*D (t in [0, |D|], steps of r/2, then the
 * end point) with "r < |y'|" = miss, where y' = row1(M) . (point - v0). A polygon none of whose points passes that test
 * goes straight to the next one (0x48DBB0). Its only effects that outlive the call are then: [0x1DD9490] += 1 (every
 * polygon), [0x1DD948C] += 1 (once, when the end point pass starts), and globals/matrix/frame slots that every polygon
 * rewrites (0x194A20C..0x194A22C edge/normal data, the matrix stack top, the frame), so the polygon processed last
 * leaves them as they would be. Hence the rules: the LAST polygon of the list is never skipped; a skip adds the two
 * counters and advances the loop exactly as 0x48DBBC..0x48DBCE does (EAX = count - 1, EBX = list pointer + 4, flags of
 * TEST EAX, EAX); ECX/EDX/ESI are rewritten by the next polygon before any read, EDI is not touched on the miss path.
 *
 * The proof (double precision, conservative): with a = e1 - Q, b = Q - e2 (0x48AF70's inputs: e1/e2 = v1 - v0, v2 - v0,
 * Q = the vector at 0x194A20C) the normal is n = a x b; w = P - v0, d0 = n^.w, d1 = n^.(w + D). The rotation built from
 * the quantised angles maps n^ to +-e_y up to E: general case 2 truncated angle units (2 * 9.59e-5 rad) + the angle
 * arguments' float error (<= 1.1e-5 each, |ny| < 0.99996) + the sine table's interpolation (3e-7): E = 5e-4 (2x); the
 * near-axis / identity / flip cases (ny > 0.99996, |nx|,|nz| < 0.002, ny < -0.99996) leave the matrix at +-e_y, at most
 * 8.95e-3 from n^: E = 1.2e-2 there (used whenever |ny| > 0.9999 or |nx|, |nz| < 0.0025). Every swept point lies on the
 * segment (up to the accumulated float steps: <= 1000 passes * 6e-8 relative), and the plane distance is linear along
 * it, so |y'| >= min(|d0|, |d1|) - E*(|w| + |D|) - rounding at every pass. Skip only when d0, d1 have the same sign and
 * both exceed r + E*(|w|+|D|) + 1e-4*r + 1e-3, with r > 0, |n| >= 1e-2 |a||b| (no thin or degenerate polygon), at most
 * 2|D|/r <= 1000 passes (no infinite or absorbed step loop) and everything finite (a NaN fails every test). */
#ifndef SA2V_LANDSKIP_H
#define SA2V_LANDSKIP_H
#include <math.h>
#ifdef LQ_DEBUG
#include <stdio.h>
#endif
int sa2v_land_skip;   /* included once, by sa2v_native_ninja2.c */
#if !defined(__arm__)
uint64_t lq_skips;    /* host: polygons skipped (printed by the LANDTRACE line) */
#define LQ_COUNT_SKIP() (lq_skips++)
uint64_t lq_k_last, lq_k_limp, lq_k_unproven;   /* host census: polygons kept by rule (last polygon / before-limp rule) or because lq_miss could not prove the miss */
#define LQ_COUNT_KEEP(beforelimp, notlast) { if (!(notlast)) lq_k_last++; else if (!(beforelimp)) lq_k_limp++; else lq_k_unproven++; }
#else
#define LQ_COUNT_SKIP() ((void)0)
#define LQ_COUNT_KEEP(a, b)
#endif
static inline __attribute__((always_inline)) double lq_dot(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
/* 1 when every pass of the polygon at guest address poly is proven to miss for the probe at guest address probe.
 * ext (land_skip bit 2), only for flag = [EBP+0Ch] == 0 and Q == 0: also the polygons whose y test can pass. With that
 * flag a pass whose y test passes is a hit only when the point lies inside the triangle in the polygon frame's x/z
 * plane (0x48D585..0x48D644): with c_a, c_b, c_c the 2D edge cross products of the point for the edges Q->E1, E1->E2,
 * E2->Q, a hit needs c_a*c_b >= 0, c_b*c_c >= 0 and c_a*c_c >= 0 (NaN: miss). By Binet-Cauchy each c_i is
 * (Mx x Mz) . (u x v) = kappa * n^ . (u x v) + err, kappa = +-1 the same for all three edges, |err| <= (E + 1e-5)|u||v|
 * + float rounding; so two edges whose s_i = n^ . ((X - A) x (B - A)) have robust opposite signs over the part of the
 * swept segment where the y test can pass (|d| <= lim, a t interval) prove every such pass a miss. Robust: both ends of
 * that interval beyond M = (E + 2e-4) * S^2 + 1e-6, S = |w| + |D| + |e1| + |e2| (covers the frame's float rounding,
 * <= 6e-8 relative per operation on magnitudes <= S, and the swept points' accumulated step drift, <= 1e-4 * S). */
typedef struct {
    int ok;
    double r, r_pad, lD, P[3], D[3];
} lq_probe_t;
static lq_probe_t lq_pr;
static inline __attribute__((always_inline)) void lq_probe_init(const u8 *g, uint32_t probe) {
    const double r = ldf(g + probe);
    lq_pr.ok = 0;
    if (!(r > 0.0)) return;
    double D0 = ldf(g + probe + 0x10), D1 = ldf(g + probe + 0x14), D2 = ldf(g + probe + 0x18);
    const double DD = D0 * D0 + D1 * D1 + D2 * D2;
    if (!(4.0 * DD <= 1e6 * r * r)) return;
    lq_pr.r = r;
    lq_pr.r_pad = r + 1e-4 * r + 1e-3;
    lq_pr.lD = sqrt(DD);
    lq_pr.P[0] = ldf(g + probe + 4); lq_pr.P[1] = ldf(g + probe + 8); lq_pr.P[2] = ldf(g + probe + 0x0C);
    lq_pr.D[0] = D0; lq_pr.D[1] = D1; lq_pr.D[2] = D2;
    lq_pr.ok = 1;
}
static inline __attribute__((always_inline)) int lq_miss_fast(const u8 *g, uint32_t poly, int ext) {
    if (!lq_pr.ok) return 0;
    const uint32_t q0w = rd32(g + 0x194a20cu), q1w = rd32(g + 0x194a210u), q2w = rd32(g + 0x194a214u);
    const float q0 = ldf(g + 0x194a20cu), q1 = ldf(g + 0x194a210u), q2 = ldf(g + 0x194a214u);
    const float v0x = ldf(g + poly + 0x18), v0y = ldf(g + poly + 0x1C), v0z = ldf(g + poly + 0x20);
    const float a0 = (ldf(g + poly + 0x24) - v0x) - q0, a1 = (ldf(g + poly + 0x28) - v0y) - q1, a2 = (ldf(g + poly + 0x2C) - v0z) - q2;
    const float b0 = q0 - (ldf(g + poly + 0x30) - v0x), b1 = q1 - (ldf(g + poly + 0x34) - v0y), b2 = q2 - (ldf(g + poly + 0x38) - v0z);
    const float w0 = (float)lq_pr.P[0] - v0x, w1 = (float)lq_pr.P[1] - v0y, w2 = (float)lq_pr.P[2] - v0z;
    const float n0 = a1 * b2 - a2 * b1, n1 = a2 * b0 - a0 * b2, n2 = a0 * b1 - a1 * b0;
    const float nn = n0 * n0 + n1 * n1 + n2 * n2;
    const float aa = a0 * a0 + a1 * a1 + a2 * a2;
    const float bb = b0 * b0 + b1 * b1 + b2 * b2;
    if (!(nn >= 1e-4f * aa * bb) || !(nn > 0.0f)) return 0;
    const float u0 = w0 * n0 + w1 * n1 + w2 * n2;
    const float D0 = (float)lq_pr.D[0], D1 = (float)lq_pr.D[1], D2 = (float)lq_pr.D[2];
    const float u1 = u0 + (D0 * n0 + D1 * n1 + D2 * n2);
    const float lw_hi = fabsf(w0) + fabsf(w1) + fabsf(w2);
    const float lwD = lw_hi + (float)lq_pr.lD;
    const float r_pad = (float)lq_pr.r_pad;
    int is_ax = -1;
    if (u0 * u1 > 0.0f) {
        const float lim_hi = r_pad + 1.3e-2f * lwD;
        const float thr_hi = lim_hi * lim_hi * 1.001f * nn;
        if (u0 * u0 > thr_hi && u1 * u1 > thr_hi) return 1;
        is_ax = (n1 * n1 > 0.9998f * nn || (n0 * n0 < 6.26e-6f * nn && n2 * n2 < 6.26e-6f * nn));
        if (!is_ax) {
            const float lim_lo = r_pad + 6e-4f * lwD;
            const float thr_lo = lim_lo * lim_lo * 1.001f * nn;
            if (u0 * u0 > thr_lo && u1 * u1 > thr_lo) return 1;
        }
    }
    if (!ext || (q0w | q1w | q2w)) return 0;   /* Q == +0 */
    if (is_ax < 0) is_ax = (n1 * n1 > 0.9998f * nn || (n0 * n0 < 6.26e-6f * nn && n2 * n2 < 6.26e-6f * nn));
    const float E = is_ax ? 1.3e-2f : 6e-4f;
    const float lim = r_pad + E * lwD;
    const float inv = 1.0f / sqrtf(nn);
    const float d0 = u0 * inv, d1 = u1 * inv;
    float t0 = 0.0f, t1 = 1.0f; const float dd = d1 - d0;
    if (dd != 0.0f) {
        float ta = (-lim - d0) / dd, tb = (lim - d0) / dd;
        if (ta > tb) { const float x_ = ta; ta = tb; tb = x_; }
        if (ta > t0) t0 = ta;
        if (tb < t1) t1 = tb;
    }
    if (!(t0 <= t1)) return 0;
    const float X0[3] = { w0 + t0 * D0, w1 + t0 * D1, w2 + t0 * D2 };
    const float X1[3] = { w0 + t1 * D0, w1 + t1 * D1, w2 + t1 * D2 };
    const float e1[3] = { a0, a1, a2 }, e2[3] = { -b0, -b1, -b2 };
    if (ext == 2) {
        /* Wave 40: exact conservative miss test for flag==1 (0x48CE40 tests union of 3 vertex balls B(v_k, R), which extends to 2*R from centroid C) */
        const float cx = (e1[0] + e2[0]) * (1.0f / 3.0f), cy = (e1[1] + e2[1]) * (1.0f / 3.0f), cz = (e1[2] + e2[2]) * (1.0f / 3.0f);
        const float r0 = cx * cx + cy * cy + cz * cz;
        const float d1x = cx - e1[0], d1y = cy - e1[1], d1z = cz - e1[2], r1 = d1x * d1x + d1y * d1y + d1z * d1z;
        const float d2x = cx - e2[0], d2y = cy - e2[1], d2z = cz - e2[2], r2 = d2x * d2x + d2y * d2y + d2z * d2z;
        float R2 = r0 > r1 ? r0 : r1; if (r2 > R2) R2 = r2;
        const float R = sqrtf(R2);
        const float pad = (E + 1e-3f) * (lwD + R) + 1e-2f;
        const float clim2x = 2.0f * R + pad;
        const float DD = D0 * D0 + D1 * D1 + D2 * D2;
        const float invDD = (DD > 0.0f) ? (1.0f / DD) : 0.0f;
        {
            float ts = t0;
            if (DD > 0.0f) {
                ts = ((cx - w0) * D0 + (cy - w1) * D1 + (cz - w2) * D2) * invDD;
                if (ts < t0) ts = t0; else if (ts > t1) ts = t1;
            }
            const float px = (w0 + ts * D0) - cx, py = (w1 + ts * D1) - cy, pz = (w2 + ts * D2) - cz;
            if ((px * px + py * py + pz * pz) > (clim2x * clim2x)) return 1;
        }
        const float clim = R + pad;
        const float clim2 = clim * clim;
        const float vx[3] = { 0.0f, e1[0], e2[0] }, vy[3] = { 0.0f, e1[1], e2[1] }, vz[3] = { 0.0f, e1[2], e2[2] };
        for (int k = 0; k < 3; k++) {
            float ts = t0;
            if (DD > 0.0f) {
                ts = ((vx[k] - w0) * D0 + (vy[k] - w1) * D1 + (vz[k] - w2) * D2) * invDD;
                if (ts < t0) ts = t0; else if (ts > t1) ts = t1;
            }
            const float px = (w0 + ts * D0) - vx[k], py = (w1 + ts * D1) - vy[k], pz = (w2 + ts * D2) - vz[k];
            if (!(px * px + py * py + pz * pz > clim2)) return 0;
        }
        return 1;
    }
    const float S = lwD + (fabsf(a0) + fabsf(a1) + fabsf(a2)) + (fabsf(b0) + fabsf(b1) + fabsf(b2));
    const float M = (E + 3e-4f) * S * S + 1e-5f;
    const float *A_[3] = {0, e1, e2}, *B_[3] = {e1, e2, 0}; static const float z_[3] = {0, 0, 0};
    int sg[3];
    for (int k = 0; k < 3; k++) {
        const float *A = A_[k] ? A_[k] : z_, *B = B_[k] ? B_[k] : z_;
        const float v[3] = {B[0] - A[0], B[1] - A[1], B[2] - A[2]};
        const float m0 = (n1 * v[2] - n2 * v[1]), m1 = (n2 * v[0] - n0 * v[2]), m2 = (n0 * v[1] - n1 * v[0]);
        const float s0 = ((X0[0] - A[0]) * m0 + (X0[1] - A[1]) * m1 + (X0[2] - A[2]) * m2) * inv;
        const float s1 = ((X1[0] - A[0]) * m0 + (X1[1] - A[1]) * m1 + (X1[2] - A[2]) * m2) * inv;
        sg[k] = (s0 > M && s1 > M) ? 1 : (s0 < -M && s1 < -M) ? -1 : 0;
    }
    return sg[0] * sg[1] < 0 || sg[1] * sg[2] < 0 || sg[0] * sg[2] < 0;
}
static inline __attribute__((always_inline)) int lq_miss(const u8 *g, uint32_t probe, uint32_t poly, int ext) {
    lq_probe_init(g, probe);
    return lq_miss_fast(g, poly, ext);
}
/* 1 when the polygon certainly takes 0x48CE40's general angle path (acos 0x86BF10 + atan2 0x859B6A at 0x48D117..0x48D139:
 * ny <= 0.99996, ny >= -0.99996 and not |nx|, |nz| < [0x15F706C] (0.002)) for its float normal: |ny| <= 0.9999 and
 * max(|nx|, |nz|) >= 1.25 * eps for the double normal of a polygon that is not thin (the float normal is within 1e-5). */
static inline __attribute__((always_inline)) int lq_general(const u8 *g, uint32_t poly) {
    double a[3], b[3], n[3];
    for (int i = 0; i < 3; i++) {
        const double v0 = ldf(g + poly + 0x18 + 4 * i), q = ldf(g + 0x194a20cu + 4 * i);
        a[i] = (ldf(g + poly + 0x24 + 4 * i) - v0) - q;
        b[i] = q - (ldf(g + poly + 0x30 + 4 * i) - v0);
    }
    n[0] = a[1] * b[2] - a[2] * b[1]; n[1] = a[2] * b[0] - a[0] * b[2]; n[2] = a[0] * b[1] - a[1] * b[0];
    const double nn = lq_dot(n, n), eps = ldf(g + 0x15f706cu);
    if (!(nn >= 1e-4 * lq_dot(a, a) * lq_dot(b, b)) || !(nn > 0) || !(eps >= 0)) return 0;
    const double ny2 = n[1] * n[1], m2 = n[0] * n[0] > n[2] * n[2] ? n[0] * n[0] : n[2] * n[2], e2 = 1.5625 * eps * eps;
    return ny2 <= 0.9998 * nn && m2 >= e2 * nn;   /* 0.9998 < 0.9999^2 */
}
/* coll_ax (2026-12-12, branch coll): 1 when the polygon certainly takes one of 0x48CE40's AXIS frame paths, which call neither acos 0x86BF10
 * nor atan2 0x859B6A: float ny > 0.99996 ([0x905768], 0x48D07F -> 0x48D166) or ny < -0.99996 ([0x905760], 0x48D0D7 / 0x48D104 -> 0x48D157
 * flip; every path from 0x48D094 reaches one of those two compares or the |nx|, |nz| < eps exit 0x48D16C, none of them the trig at
 * 0x48D117). Bound as lq_general: for a polygon that is not thin the float normal is within 1e-5 of the double one, so |ny| / |n| >=
 * 0.99998 (ny^2 >= 0.99996 nn) proves |float ny| > 0.99997. Such a polygon never writes the x87 C1 bit (atan2 is the only callee of the
 * frame that does: RESULT.md / LQC1 probe), so a proven miss of it may be skipped at ANY slot, not only before lq_limp (the last polygon
 * that certainly calls atan2): C1 at every later point is what it would have been. The call-wide conditions of LQ_PRE (hit limit, matrix
 * stack clamp, constants) still gate it (bit 31 of lq_limp), the last polygon is still never skipped. */
int sa2v_coll_ax;         /* run.cfg coll_ax= (main.c) / host env SA2V_COLL_AX: 0 off (default), 1 on, 2 parity (skip_48ce40 runs both, COLLAX line) */
static int lq_ax_cur;     /* the rule the running body uses (main thread only: 0x48CE40 is reached from translated game logic only) */
#if !defined(__arm__)
static int lq_ax_mut;     /* host SA2V_COLL_AX_MUT: 1 = the axis test always true, 2 = an axis skip forgets the [0x1DD9490] counter */
__attribute__((constructor)) static void lq_ax_env(void) { const char *e = getenv("SA2V_COLL_AX_MUT"); if (e) lq_ax_mut = atoi(e); }
#define LQ_AX_MUT2(lp_) (lq_ax_mut == 2 && (lp_) >= (lq_limp & 0x7fffffffu))
#else
#define LQ_AX_MUT2(lp_) 0
#endif
static uint32_t lq_ax_n;  /* polygons only the axis rule skipped (COLLAX line) */
#define LQ_COUNT_AX(c) (lq_ax_n += (c))
static inline __attribute__((always_inline)) int lq_axis(const u8 *g, uint32_t poly) {
    double a[3], b[3], n[3];
    for (int i = 0; i < 3; i++) {
        const double v0 = ldf(g + poly + 0x18 + 4 * i), q = ldf(g + 0x194a20cu + 4 * i);
        a[i] = (ldf(g + poly + 0x24 + 4 * i) - v0) - q;
        b[i] = q - (ldf(g + poly + 0x30 + 4 * i) - v0);
    }
    n[0] = a[1] * b[2] - a[2] * b[1]; n[1] = a[2] * b[0] - a[0] * b[2]; n[2] = a[0] * b[1] - a[1] * b[0];
    const double nn = lq_dot(n, n);
    if (!(nn >= 1e-4 * lq_dot(a, a) * lq_dot(b, b)) || !(nn > 0)) return 0;
#if !defined(__arm__)
    if (lq_ax_mut == 1) return 1;   /* host mutant: every non-thin polygon counts as axis (general ones too: their atan2 C1 is lost) */
#endif
    return n[1] * n[1] >= 0.99996 * nn;
}
/* the slot rule: before the last certain-atan2 polygon (land_skip), or (coll_ax, call conditions held) a certain axis polygon; never the last */
#define LQ_RULE(lp_, ln_) ((int32_t)(ln_) > 1 && ((lp_) < (lq_limp & 0x7fffffffu) || \
    ((lq_limp >> 31) && lq_axis(g, rd32(g + (lp_))))))
/* at L_48ced4 (once per call, before the first polygon), when lsk: lq_limp = the list slot of the LAST polygon that
 * certainly calls atan2 0x859B6A. That call writes the x87 C1 bit (the only status word bit these callees change: host
 * probe, RESULT.md), which the bodies keep from their callees; a skipped polygon would have written C1 in its own atan2
 * call, so only polygons before that slot are skipped: its exact atan2 call rewrites C1 (and it is never skipped).
 * No skips either when the 0x80-hit limit could end the loop early (at most one hit per polygon), or when a hit's
 * matrix pop (0x48D762, floor [0x267053C]) / re-push (0x48D775, limit [0x2670588]) could clamp: then the stack top a
 * polygon clears and rotates could move during the loop, and a skipped polygon's slot could stay unwritten. */
/* the constants the proof assumes (.rdata / .data, read once per call): 0.0f at 0x8AF004 (initial step sum, zero-length
 * tests), the step factor 0.5 at 0x904E98, the angle scale -65536/2pi at 0x905658, the +-0.99996 axis thresholds at
 * 0x905768 / 0x905760, and 0 <= eps <= 0.002f at 0x15F706C; any other value: no skips */
static inline __attribute__((always_inline)) int lq_consts_ok(const u8 *g) {
    return rd32(g + 0x8af004u) == 0u && rd32(g + 0x904e98u) == 0u && rd32(g + 0x904e9cu) == 0x3FE00000u &&
           rd32(g + 0x905658u) == 0xB21788BBu && rd32(g + 0x90565cu) == 0xC0C45F30u &&
           rd32(g + 0x905768u) == 0x20000000u && rd32(g + 0x90576cu) == 0x3FEFFFACu &&
           rd32(g + 0x905760u) == 0x20000000u && rd32(g + 0x905764u) == 0xBFEFFFACu && rd32(g + 0x15f706cu) <= 0x3B03126Fu;
}
#define LQ_PRE_48CE40 \
    if (lsk) { \
        const uint32_t la_ = rd32(gp(g, esp) + 0x20), lc_ = rd32(gp(g, esp) + 0x4c); \
        lq_limp = la_; \
        const uint32_t lt_ = rd32(g + 0x1a557fcu); \
        if ((int32_t)lc_ > 1 && rd32(g + 0x19471b0u) + lc_ < 0x80u && lq_consts_ok(g) && \
            lt_ - 0x30u >= rd32(g + 0x267053cu) && lt_ <= rd32(g + 0x2670588u)) { \
            lq_probe_init(g, rd32(gp(g, ebp) + 0x8)); \
            for (uint32_t j_ = lc_; j_-- > 1;) if (lq_general(g, rd32(g + la_ + 4u * j_))) { lq_limp = la_ + 4u * j_; break; } \
            if (lq_ax_cur) lq_limp |= 0x80000000u;   /* coll_ax: the call's skip conditions hold (bit 31; guest addresses are < 2^31) */ \
        } else { \
            lq_pr.ok = 0; \
        } \
    }
/* at L_48ceea (each polygon's start) in body_48ce40, when lsk (bit 1 on): skip a proven miss that is not the last */
#define LQ_SKIP_48CE40 \
    if (lsk) { \
        const uint32_t lp_ = rd32(gp(g, esp) + 0x20), ln_ = rd32(gp(g, esp) + 0x4c); \
        if (LQ_RULE(lp_, ln_) && lq_miss_fast(g, rd32(g + lp_), (sa2v_land_skip & 2) ? (rd32(gp(g, ebp) + 0xc) == 0 ? 1 : 2) : 0)) { \
            if (!LQ_AX_MUT2(lp_)) wr32(g + 0x1dd9490u, rd32(g + 0x1dd9490u) + 1u); wr32(g + 0x1dd948cu, rd32(g + 0x1dd948cu) + 1u); \
            eax = ln_ - 1u; ebx = lp_ + 4u; wr32(gp(g, esp) + 0x4c, eax); wr32(gp(g, esp) + 0x20, ebx); \
            fl_z = 0; fl_s = 0; LQ_COUNT_SKIP(); if (lp_ >= (lq_limp & 0x7fffffffu)) LQ_COUNT_AX(1); goto L_48cee7; \
        } \
        LQ_COUNT_KEEP(lp_ < (lq_limp & 0x7fffffffu), ln_ > 1) \
    }

#if !defined(__arm__)
/* Host-only identity trace (SA2V_LAND_TRACE=1): after each call of 0x48CE40, whichever path ran, an FNV-1a hash of its
 * results is chained and printed every 256 calls ("LANDTRACE calls n hash h skips k"): the registers and status word,
 * the hit count 0x19471B0 and the hit records (0x194A274, 9Ch each; 0x1DDB660, 0x1DDA46C), the probe's +28h..+84h,
 * the counters 0x1DD9470/948C/9490, the globals 0x194A1D8..0x194A2D0 and the matrix stack top (+ the slot above). */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static uint64_t lq_ns;   /* host: time inside the traced calls (CLOCK_MONOTONIC), printed by LANDTRACE */
static inline uint64_t lq_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
static int lq_trace_on; static uint64_t lq_h = 1469598103934665603ull, lq_n;
static void lq_mixb(const void *p, size_t n) { const u8 *b = p; for (size_t i = 0; i < n; i++) lq_h = (lq_h ^ b[i]) * 1099511628211ull; }
/* pointer-free: the host heap layout differs between runs, so every dword in [0x00400000, 0x20000000) (guest image and
 * heap addresses; as a float only |v| < 1.1e-19) is hashed as one constant */
static void lq_mix(const void *p, size_t n) {
    const u8 *b = p;
    for (size_t i = 0; i + 4 <= n; i += 4) { uint32_t v = rd32(b + i); if (v - 0x00400000u < 0x1fc00000u) v = 0x00400000u; lq_mixb(&v, 4); }
}
static __attribute__((noinline)) void lq_rec(const u8 *s, const u8 *g, uint32_t probe) {
    static const int R[] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    static long d_lo = -1, d_hi = -1; static int d_init;
    if (!d_init) { d_init = 1; const char *e = getenv("SA2V_LAND_DUMP"); if (e) sscanf(e, "%ld:%ld", &d_lo, &d_hi); }
    const int dump = (long)lq_n >= d_lo && (long)lq_n <= d_hi;   /* host debug: per-part hashes of calls d_lo..d_hi */
    uint64_t prev = lq_h; char line[512]; int o = 0;
#define LQ_PART(nm, stmt) do { stmt; if (dump) o += snprintf(line + o, sizeof line - o, " %s=%04x", nm, (unsigned)((lq_h ^ prev) & 0xffff)); prev = lq_h; } while (0)
    LQ_PART("regs", for (int i = 0; i < 8; i++) lq_mix(s + R[i], 4));
    LQ_PART("sw", lq_mixb(s + N_SW, 2));
    uint32_t c = rd32(g + 0x19471b0u); if (c > 0x80) c = 0x80;
    LQ_PART("cnt", lq_mix(&c, 4)); LQ_PART("hits", lq_mix(g + 0x194a274u, 0x9cu * c)); LQ_PART("b660", lq_mix(g + 0x1ddb660u, 0x9cu * c));
    LQ_PART("a46c", lq_mix(g + 0x1dda46cu, 0x40u * c));
    LQ_PART("probe", lq_mix(g + probe + 0x28, 0x5c)); LQ_PART("ctr", lq_mix(g + 0x1dd9470u, 0x24)); LQ_PART("glob", lq_mix(g + 0x194a1d8u, 0xf8));
    const uint32_t m = rd32(g + 0x1a557fcu); LQ_PART("mtx", lq_mix(g + m, 0x60));
    if (dump) { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); printf("LANDDUMP %llu eax %x sw %04x skips %llu%s\n", (unsigned long long)lq_n, rd32(s + N_EAX), sw_, (unsigned long long)lq_skips, line); }
    if (++lq_n % 256 == 0) { printf("LANDTRACE calls %llu hash %016llx skips %llu ns %llu\n", (unsigned long long)lq_n, (unsigned long long)lq_h, (unsigned long long)lq_skips, (unsigned long long)lq_ns); fflush(stdout); }
}
static void lq_census_dump(void);
#include <dlfcn.h>
static unsigned sa2v_host_frames(void) { static unsigned (*f)(void); if (!f) f = (unsigned (*)(void))dlsym(RTLD_DEFAULT, "g_frames_presented"); return f ? f() : 0u; } static int lq_census_on;
__attribute__((constructor)) static void lq_env(void) {
    const char *e = getenv("SA2V_LAND_SKIP"); if (e) sa2v_land_skip = atoi(e);
    lq_trace_on = getenv("SA2V_LAND_TRACE") != NULL;
    if (getenv("SA2V_LAND_CENSUS")) { lq_census_on = 1; lq_trace_on = 1; atexit(lq_census_dump); }
}
/* Host census (SA2V_LAND_CENSUS=1, land-broadphase study 2026-11-14): per caller of 0x48CE40: calls, polygons of the object's
 * chain, polygons land_skip skipped, hits, host ns (inclusive), objects / polygons in the id list [0x1A5A400]; printed as
 * LANDCENSUS lines every 4096 calls and at exit. */
static uint64_t lq_cn_calls, lq_cn_poly, lq_cn_skip0, lq_cn_hits, lq_cn_listobj, lq_cn_listpoly, lq_cn_ns, lq_cn_nolist;
static struct { uint32_t ret; uint64_t calls, poly, skip, hits, ns, hist[8]; } lq_cc[24];
static void lq_census_dump(void) {
    if (!lq_census_on) return;
     printf("LANDCENSUS kept last %llu limp %llu unproven %llu\n", (unsigned long long)lq_k_last, (unsigned long long)lq_k_limp, (unsigned long long)lq_k_unproven); printf("LANDCENSUS total frames %u calls %llu poly %llu skipped %llu hits %llu list_obj %llu list_poly %llu notlisted %llu ns %llu\n", sa2v_host_frames(), (unsigned long long)lq_cn_calls, (unsigned long long)lq_cn_poly, (unsigned long long)lq_cn_skip0, (unsigned long long)lq_cn_hits, (unsigned long long)lq_cn_listobj, (unsigned long long)lq_cn_listpoly, (unsigned long long)lq_cn_nolist, (unsigned long long)lq_cn_ns);
    for (int i = 0; i < 24; i++) if (lq_cc[i].calls) printf("LANDCENSUS caller %06x calls %llu poly %llu skipped %llu hits %llu ns %llu hist(0,1,2-3,4-7,8-15,16-31,32-63,64+) %llu %llu %llu %llu %llu %llu %llu %llu\n", lq_cc[i].ret, (unsigned long long)lq_cc[i].calls, (unsigned long long)lq_cc[i].poly, (unsigned long long)lq_cc[i].skip, (unsigned long long)lq_cc[i].hits, (unsigned long long)lq_cc[i].ns, (unsigned long long)lq_cc[i].hist[0], (unsigned long long)lq_cc[i].hist[1], (unsigned long long)lq_cc[i].hist[2], (unsigned long long)lq_cc[i].hist[3], (unsigned long long)lq_cc[i].hist[4], (unsigned long long)lq_cc[i].hist[5], (unsigned long long)lq_cc[i].hist[6], (unsigned long long)lq_cc[i].hist[7]);
    fflush(stdout);
}
static __attribute__((noinline)) void lq_census(const u8 *s, const u8 *g, uint32_t id, uint32_t ret, uint64_t sk0, uint64_t ns) {
    uint32_t n = 0, lo = 0, lp = 0; int found = 0;
    for (uint32_t o = rd32(g + 0x1a5a400u); o && lo < 4096; o = rd32(g + o)) { lo++; lp += rd32(g + o + 0x24); if (!found && rd32(g + o + 8) == id) { found = 1; n = rd32(g + o + 0x24); } }
    int k = 0; while (k < 23 && lq_cc[k].calls && lq_cc[k].ret != ret) k++;
    lq_cc[k].ret = ret;
    const uint64_t sk = lq_skips - sk0, hits = rd32(g + 0x19471b0u);
    lq_cn_calls++; lq_cn_poly += n; lq_cn_skip0 += sk; lq_cn_hits += hits; lq_cn_listobj += lo; lq_cn_listpoly += lp; lq_cn_ns += ns; if (!found) lq_cn_nolist++;
    lq_cc[k].calls++; lq_cc[k].poly += n; lq_cc[k].skip += sk; lq_cc[k].hits += hits; lq_cc[k].ns += ns;
    lq_cc[k].hist[n == 0 ? 0 : n == 1 ? 1 : n < 4 ? 2 : n < 8 ? 3 : n < 16 ? 4 : n < 32 ? 5 : n < 64 ? 6 : 7]++;
    (void)s;
    if (lq_cn_calls % 1024 == 0) lq_census_dump();
}
/* Host census (SA2V_LQ_REPEAT=1, ce60-skelwalk 2026-12-05, docs/SKELWALK_20261205.md s.6 lever C): does the query from 0x46250F (the second
 * land loop of the physics 0x4616E0) repeat one from 0x4621D1 (the first loop) of the same tick? Input key = object id, the probe's 0x88
 * bytes, the globals 0x194A1D8..0x194A2D0, the matrix top (0x30), CW and the 20 x87 flag bytes; output = EAX, SW, the hit count and records.
 * LQREPEAT line: second-loop calls, an equal first-loop input this tick, of those equal output. */
static int lq_rep_on; static uint64_t lq_rep_n2, lq_rep_in, lq_rep_out, lq_rep_n1;
static struct { uint32_t fc, id; uint64_t hin, hout; } lq_rep_t[64]; static unsigned lq_rep_k;
static uint64_t lq_hash(uint64_t h, const u8 *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull; return h; }
static uint64_t lq_rep_hin(const u8 *s, const u8 *g, uint32_t id, uint32_t p) {
    uint64_t h = lq_hash(1469598103934665603ull, (const u8 *)&id, 4);
    h = lq_hash(h, g + p, 0x88); h = lq_hash(h, g + 0x194a1d8u, 0xf8);
    const uint32_t m = rd32(g + 0x1a557fcu); h = lq_hash(h, g + m, 0x30);
    h = lq_hash(h, s + N_CW, 2); h = lq_hash(h, s + N_CW - 32, 20);
    return h;
}
static uint64_t lq_rep_hout(const u8 *s, const u8 *g) {
    uint32_t c = rd32(g + 0x19471b0u); if (c > 0x80) c = 0x80;
    uint64_t h = lq_hash(1469598103934665603ull, s + N_EAX, 4); h = lq_hash(h, s + N_SW, 2); h = lq_hash(h, (const u8 *)&c, 4);
    return lq_hash(h, g + 0x194a274u, 0x9cu * c);
}
static void lq_rep_note(const u8 *s, const u8 *g, uint32_t id, uint32_t ret, uint64_t hin) {
    const uint32_t fc = rd32(g + 0x0174b03cu); const uint64_t hout = lq_rep_hout(s, g);
    if (ret == 0x4621d1u) { lq_rep_n1++; lq_rep_t[lq_rep_k++ & 63] = (typeof(lq_rep_t[0])){ fc, id, hin, hout }; }
    else if (ret == 0x46250fu) {
        lq_rep_n2++; int fin = 0, fout = 0;
        for (unsigned i = 0; i < 64; i++) if (lq_rep_t[i].fc == fc && lq_rep_t[i].id == id && lq_rep_t[i].hin == hin) { fin = 1; if (lq_rep_t[i].hout == hout) fout = 1; }
        lq_rep_in += fin; lq_rep_out += fout;
        if (lq_rep_n2 % 1024 == 0) { printf("LQREPEAT first-loop calls %llu second-loop calls %llu equal input same tick %llu (of those equal output %llu)\n",
            (unsigned long long)lq_rep_n1, (unsigned long long)lq_rep_n2, (unsigned long long)lq_rep_in, (unsigned long long)lq_rep_out); fflush(stdout); }
    }
}
__attribute__((constructor)) static void lq_rep_env(void) { if (getenv("SA2V_LQ_REPEAT")) { lq_rep_on = 1; lq_trace_on = 1; } }
#define LQ_WRAP(run) do { if (__builtin_expect(lq_trace_on, 0)) { const uint32_t p_ = rd32(g + rd32(s + N_ESP) + 4); \
        const uint32_t id_ = rd32(s + N_EAX), ret_ = rd32(g + rd32(s + N_ESP)); const uint64_t sk0_ = lq_skips; \
        const uint64_t hin_ = lq_rep_on ? lq_rep_hin(s, g, id_, p_) : 0; \
        const uint64_t t_ = lq_now(); run; const uint64_t d_ = lq_now() - t_; lq_ns += d_; if (lq_census_on) lq_census(s, g, id_, ret_, sk0_, d_); \
        if (lq_rep_on) lq_rep_note(s, g, id_, ret_, hin_); lq_rec(s, g, p_); NCOUNT(sa2v_native_ninja2_calls6[2]); return memory; } } while (0)
#else
#define LQ_WRAP(run) do { } while (0)
#endif

#ifdef SA2V_LQ_STATS
/* host statistics build only (compile ninja2 with -DSA2V_LQ_STATS '-DCOVX(a)=LQ_COV(a)'): label histograms of
 * 0x48C290 and 0x48CE40, polygons per call, how many reach the y test pass (0x48D361), the proof's predictions
 * (a predicted miss that reaches 0x48D361 is a VIOLATION) and the measured |y'| - |d| per (|w| + |D|) by case. */
static uint64_t lqs_h[2][0x1000], lqs_calls, lqs_poly, lqs_pass, lqs_pred, lqs_viol, lqs_predlast, lqs_cnthist[8];
static double lqs_err[2], lqs_d0, lqs_d1, lqs_L; static int lqs_ispy, lqs_reachhit; static uint64_t lqs_predy, lqs_qnz;
static int lqs_cur = -1, lqs_reached, lqs_case, lqs_seen1, lqs_seen0, lqs_isp;
static void lqs_end(void) { if (lqs_cur >= 0) { lqs_poly++; if (lqs_reached) lqs_pass++; if (lqs_isp) lqs_pred++; if (lqs_isp && lqs_reachhit) lqs_viol++; if (lqs_ispy) lqs_predy++; if (lqs_ispy && lqs_reached) lqs_viol++; } lqs_cur = -1; }
static void lqs_c1dump(void);
static void lqs_dump(void) {
    lqs_c1dump();
    printf("LQSTAT calls %llu polys %llu reach_ytest_pass %llu predicted_miss %llu VIOLATIONS %llu maxerr general %.3g axis %.3g\n",
        (unsigned long long)lqs_calls, (unsigned long long)lqs_poly, (unsigned long long)lqs_pass, (unsigned long long)lqs_pred,
        (unsigned long long)lqs_viol, lqs_err[0], lqs_err[1]);
    printf("LQSTAT y-only predicted %llu; polygons with Q != 0: %llu\n", (unsigned long long)lqs_predy, (unsigned long long)lqs_qnz);
    printf("LQSTAT predicted_miss_on_last_polygon %llu (not skipped) -> skippable %llu\n", (unsigned long long)lqs_predlast, (unsigned long long)(lqs_pred - lqs_predlast));
    printf("LQSTAT polys/call hist (0,1,2-3,4-7,8-15,16-31,32-63,64+):"); for (int i = 0; i < 8; i++) printf(" %llu", (unsigned long long)lqs_cnthist[i]); printf("\n");
    for (int k = 0; k < 2; k++) { printf("LQSTAT labels %s:", k ? "48ce40" : "48c290");
        for (int i = 0; i < 0x1000; i++) if (lqs_h[k][i]) printf(" %x=%llu", (k ? 0x48ce40 : 0x48c290) + i, (unsigned long long)lqs_h[k][i]); printf("\n"); }
    fflush(stdout);
}
__attribute__((constructor)) static void lqs_init(void) { atexit(lqs_dump); }
static __attribute__((noinline)) void lqs_cov(uint32_t a, const u8 *g, uint32_t esp, uint32_t esi, uint32_t ebp) {
    if (a >= 0x48c290u && a < 0x48c290u + 0x1000u) lqs_h[0][a - 0x48c290u]++;
    if (a >= 0x48ce40u && a < 0x48ce40u + 0x1000u) lqs_h[1][a - 0x48ce40u]++; else return;
    if (a == 0x48ce40u) { lqs_end(); lqs_calls++; if (lqs_calls % 4096 == 0) lqs_dump(); }
    else if (a == 0x48cecc) { const uint32_t c = rd32(g + esp + 0x4c); int b = c == 0 ? 0 : c == 1 ? 1 : c < 4 ? 2 : c < 8 ? 3 : c < 16 ? 4 : c < 32 ? 5 : c < 64 ? 6 : 7; lqs_cnthist[b]++; }
    else if (a == 0x48ceeau) {
        lqs_end();
        const uint32_t probe = rd32(g + ebp + 8), poly = rd32(g + rd32(g + esp + 0x20)), last = rd32(g + esp + 0x4c) <= 1;
        lqs_cur = 1; lqs_reached = 0; lqs_reachhit = 0; if (rd32(g + 0x194a20cu) | rd32(g + 0x194a210u) | rd32(g + 0x194a214u)) lqs_qnz++; lqs_seen1 = lqs_seen0 = 0; lqs_isp = lq_miss(g, probe, poly, rd32(g + ebp + 0xc) == 0); lqs_ispy = lq_miss(g, probe, poly, 0);
        if (lqs_isp && last) lqs_predlast++;
        double a_[3], b_[3], w[3], D[3], n[3];
        for (int i = 0; i < 3; i++) { const double v0 = ldf(g + poly + 0x18 + 4 * i), q = ldf(g + 0x194a20cu + 4 * i);
            a_[i] = (ldf(g + poly + 0x24 + 4 * i) - v0) - q; b_[i] = q - (ldf(g + poly + 0x30 + 4 * i) - v0);
            w[i] = ldf(g + probe + 4 + 4 * i) - v0; D[i] = ldf(g + probe + 0x10 + 4 * i); }
        n[0] = a_[1] * b_[2] - a_[2] * b_[1]; n[1] = a_[2] * b_[0] - a_[0] * b_[2]; n[2] = a_[0] * b_[1] - a_[1] * b_[0];
        const double nn = sqrt(lq_dot(n, n)); if (!(nn > 0)) { lqs_case = -1; return; }
        for (int i = 0; i < 3; i++) n[i] /= nn;
        lqs_case = (fabs(n[1]) > 0.9999 || (fabs(n[0]) < 0.0025 && fabs(n[2]) < 0.0025)) ? 1 : 0;
        if (nn < 1e-2 * sqrt(lq_dot(a_, a_) * lq_dot(b_, b_))) lqs_case = -1;
        lqs_d0 = lq_dot(n, w); lqs_d1 = lqs_d0 + lq_dot(n, D); lqs_L = sqrt(lq_dot(w, w)) + sqrt(lq_dot(D, D)) + 1e-30;
    }
    else if (a == 0x48d33du && lqs_cur >= 0 && lqs_case >= 0) {
        const double y = fabs((double)ldf(g + esp + 0x38));
        if (esi == 1 && !lqs_seen1) { lqs_seen1 = 1; const double e = fabs(y - fabs(lqs_d0)) / lqs_L; if (e > lqs_err[lqs_case]) lqs_err[lqs_case] = e; }
        if (esi == 0 && !lqs_seen0) { lqs_seen0 = 1; const double e = fabs(y - fabs(lqs_d1)) / lqs_L; if (e > lqs_err[lqs_case]) lqs_err[lqs_case] = e; }
    }
    else if (a == 0x48d361u) lqs_reached = 1;
    else if (a == 0x48d648u) lqs_reachhit = 1;
}
#define LQ_COV(a) lqs_cov((a), g, esp, esi, ebp)
/* stats build only, with the C1 probe copy of ninja2 (build_lq.sh LQ_STATS=1): which guest callees of 0x48CE40 change
 * the x87 C1 bit (SW 0x200), which the generated bodies keep from their callees */
static uint64_t lqs_c1n[16], lqs_c1chg[16], lqs_c1set[16], lqs_exchg[16]; static uint32_t lqs_c1va[16];
static void lqs_c1(uint32_t self, uint32_t va, uint16_t b, uint16_t a) {
    if (self != 0x48ce40u) return;
    int k = 0; while (k < 15 && lqs_c1va[k] && lqs_c1va[k] != va) k++;
    lqs_c1va[k] = va; lqs_c1n[k]++; if ((a ^ b) & 0x200) lqs_c1chg[k]++; if ((a ^ b) & 0x80FFu) lqs_exchg[k]++; if (a & 0x200) lqs_c1set[k]++;
}
/* atan2 C1 probe: before a real call of 0x859B6A from 0x48CE40, run it once with C1 flipped on a saved copy of the
 * state (and 0x1000 bytes of guest stack below ESP), then restore and let the real call run: if the two C1 results
 * differ, the call kept its input C1 (it does not write C1 for these inputs) */
static uint64_t lqs_at_n, lqs_at_keep; static double lqs_at_keep_x[4], lqs_at_keep_y[4];
static void lqs_atan2_probe(u8 *s, u8 *g, void *(*fn)(void *, uint32_t, void *), uint32_t va) {
    static u8 sv[2776], stk[0x1000]; uint16_t sw0, sw1, swr;
    const uint32_t E = rd32(s + N_ESP); memcpy(sv, s, sizeof sv); memcpy(stk, g + E - 0x1000, 0x1000);
    double y, x; memcpy(&sw0, s + N_SW, 2); { const unsigned t = (sw0 >> 11) & 7u; memcpy(&x, s + N_ST0 + N_STS * t, 8); memcpy(&y, s + N_ST0 + N_STS * ((t + 1) & 7u), 8); }
    sw1 = sw0 ^ 0x200; memcpy(s + N_SW, &sw1, 2);
    fn(s, va, g); memcpy(&swr, s + N_SW, 2);
    memcpy(s, sv, sizeof sv); memcpy(g + E - 0x1000, stk, 0x1000);
    fn(s, va, g); uint16_t swa; memcpy(&swa, s + N_SW, 2);
    lqs_at_n++; if ((swr ^ swa) & 0x200) { if (lqs_at_keep < 4) { lqs_at_keep_x[lqs_at_keep] = x; lqs_at_keep_y[lqs_at_keep] = y; } lqs_at_keep++; }
}
static void lqs_c1dump(void) {
    printf("LQATAN2 probed %llu kept_input_C1 %llu", (unsigned long long)lqs_at_n, (unsigned long long)lqs_at_keep);
    for (unsigned i = 0; i < 4 && i < lqs_at_keep; i++) printf(" (st0 %g st1 %g)", lqs_at_keep_x[i], lqs_at_keep_y[i]); printf("\n"); printf("LQC1"); for (int k = 0; k < 16 && lqs_c1va[k]; k++) printf(" %x:n%llu/chg%llu/set%llu/exc%llu", lqs_c1va[k], (unsigned long long)lqs_c1n[k], (unsigned long long)lqs_c1chg[k], (unsigned long long)lqs_c1set[k], (unsigned long long)lqs_exchg[k]); printf("\n"); fflush(stdout); }
__attribute__((constructor)) static void lqs_c1init(void) { atexit(lqs_c1dump); }
#endif
#endif
