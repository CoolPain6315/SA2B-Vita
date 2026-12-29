/* sa2v_gxm_fogskip.h: fog_skip (branch ce60-srgpu, 2026-12-05; run.cfg fog_skip=0|1|2, default 0, live A/B key fog_skip).
 * Portable C (no GXM): the backend (sa2v_gfx_gxm.c draw_core) calls it; runtime/tests/test_gxm_fogskip.c and tools/gpu2/fogskip_proof.py
 * (the same code through ctypes, over recorded D3D9 streams with the software renderer) prove it.
 *
 * What it does. The stage pixel programs 80f3b2c396aa / 0a3d6906a759 (land, objects) end with
 *     oC0.w = lerp(base_alpha, c51.w, fog)        fog = saturate(F(t)), t = (depth - c50.y) / (c50.z - c50.y)
 * F by c50.x: <= 2.5 linear t, <= 4.5 1 - 2^(-8t), else 1 - 2^(-8t^2); depth = the vertex program's o1.w (VS 5507882cdba5:
 * dot(world, c10), world = (x,y,z,1) . c0..c3: affine in the object position). The game draws them with ALPHATESTENABLE, ALPHAFUNC
 * GREATER(5)/GREATEREQUAL(7) 64 and blend off, and fog colour alpha c51.w = 0: land beyond the fog's ~75 % point is cut (discarded) by the
 * alpha test. Sky Rail while moving: 50-230 such draws per frame lose EVERY fragment (docs/SRGPU_20261205.md). fog_skip drops a draw
 * when a conservative bound proves that no fragment can pass the alpha test: it would write no colour and no depth (a discarded fragment
 * writes neither), so the picture and the depth buffer are the same without it.
 *
 * Why the bound holds (every fragment of the draw):
 *  - depth: the fragment's o1.w is a convex combination of the draw's vertex values (perspective-correct interpolation inside a triangle,
 *    clipping adds convex combinations), and o1.w is affine in the position, so it lies in [dmin, dmax] of the affine function over the
 *    axis-aligned box of the vertices the draw can read (a superset of those it does read). Computed in double; GPU float rounding of
 *    |depth| ~1e4 is ~1e-3 units, far inside the margin below.
 *  - fog: F is non-decreasing in t (modes 1, 2) or in |t| (mode 3): its minimum over [t0, t1] is at an end (or at 0 for mode 3 when the
 *    range spans 0). Only finite exp2 arguments are accepted (t in [-4, 64]): no inf - inf NaN in the program's select-by-lerp.
 *  - base alpha (any texture-combine mode c0.x): tex.a, v.a, tex.a * v.a or saturate(tex.a + v.a), with tex.a in [0, 1] (unorm textures)
 *    and v.a = the VS's o4.w = r4.w * r5.w, r4.w = vertex colour alpha (unorm, [0,1]) or c66.w, r5.w = 1.0 (VS literal) or saturate(..):
 *    so base alpha <= 1 whenever c66.w <= 1 (checked; else no skip).
 *  - alpha = base + fog * (c51.w - base) <= (1 - fog) + fog * c51.w for fog in [0, 1]: a linear function of fog, maximal at an end of
 *    [fmin, fmax]. The backend's discard is clip(alpha - (ref + 0.5) / 255) for GREATER and clip(alpha - (ref - 0.5) / 255) for
 *    GREATEREQUAL; a draw is skipped only when amax <= that threshold - SA2V_FOGSKIP_MARGIN.
 *  - any NaN / inf in the constants or the positions: no skip.
 * The caller guarantees: the pipeline's pixel program is (a variant of) 80f3 / 0a3d, the vertex program (a variant of) 5507, the alpha
 * test is applied with func 5 / 7 (the backend refuses a draw whose alpha-test program is missing: never drawn without it), not an
 * instanced (rv2i) draw. Blend state does not matter (a discarded fragment blends nothing) but the backend also requires blend off. */
#ifndef SA2V_GXM_FOGSKIP_H
#define SA2V_GXM_FOGSKIP_H
#include <stdint.h>
#include <string.h>
#include <math.h>

#ifndef SA2V_FOGSKIP_MARGIN
#define SA2V_FOGSKIP_MARGIN (2.0 / 255.0)
#endif

static inline int sa2v_fogskip_finite4(const float *v) { for (int i = 0; i < 4; i++) if (!isfinite(v[i])) return 0; return 1; }

/* AABB of the float3 at byte `posoff` of n vertices. 0 = some component is not finite (or n == 0). */
static inline int sa2v_fogskip_aabb(const uint8_t *v, uint32_t stride, uint32_t posoff, uint32_t n, float mn[3], float mx[3]) {
    if (!n) return 0;
    float a[3], b[3];
    memcpy(a, v + posoff, 12); memcpy(b, a, 12);
    int ok = isfinite(a[0]) && isfinite(a[1]) && isfinite(a[2]);
    for (uint32_t i = 1; i < n && ok; i++) {
        float p[3]; memcpy(p, v + (size_t)i * stride + posoff, 12);
        for (int k = 0; k < 3; k++) {
            if (!isfinite(p[k])) { ok = 0; break; }
            if (p[k] < a[k]) a[k] = p[k];
            if (p[k] > b[k]) b[k] = p[k];
        }
    }
    if (!ok) return 0;
    memcpy(mn, a, 12); memcpy(mx, b, 12);
    return 1;
}

static inline double sa2v_fogskip_F(double t, double mode) {
    double f = mode <= 2.5 ? t : mode <= 4.5 ? 1.0 - exp2(-8.0 * t) : 1.0 - exp2(-8.0 * t * t);
    return f < 0.0 ? 0.0 : f > 1.0 ? 1.0 : f;
}

/* vsf / psf: the D3D constant register files (float4 per register). func 5 GREATER / 7 GREATEREQUAL, ref 0..255.
 * Returns 1 = every fragment fails the alpha test (skip the draw), 0 = keep. */
static inline int sa2v_fogskip_fail(const float (*vsf)[4], const float (*psf)[4], uint32_t func, uint32_t ref, const float mn[3], const float mx[3]) {
    if (func != 5u && func != 7u) return 0;
    for (int r = 0; r < 4; r++) if (!sa2v_fogskip_finite4(vsf[r])) return 0;
    if (!sa2v_fogskip_finite4(vsf[10]) || !isfinite(vsf[66][3]) || !(vsf[66][3] <= 1.0f)) return 0;
    const float *c50 = psf[50]; const float fa = psf[51][3];
    /* c50.x < 0.5 means fog is DISABLED (e.g. Chao World, above-water Dry Lagoon, no-fog objects): never drop! */
    if (!isfinite(c50[0]) || !(c50[0] >= 0.5f) || !isfinite(c50[1]) || !isfinite(c50[2]) || !isfinite(fa)) return 0;
    /* depth = sum_j c10[j] * (c_j . (x,y,z,1)) = a . p + b */
    double a[3] = {0, 0, 0}, b = 0;
    for (int j = 0; j < 4; j++) {
        const double w = vsf[10][j];
        for (int k = 0; k < 3; k++) a[k] += w * vsf[j][k];
        b += w * vsf[j][3];
    }
    double dmin = b, dmax = b;
    for (int k = 0; k < 3; k++) {
        const double lo = a[k] * mn[k], hi = a[k] * mx[k];
        dmin += lo < hi ? lo : hi; dmax += lo < hi ? hi : lo;
    }
    const double span = (double)c50[2] - (double)c50[1];
    if (!(span > 1e-3 || span < -1e-3)) return 0;
    double t0 = (dmin - c50[1]) / span, t1 = (dmax - c50[1]) / span;
    if (t0 > t1) { const double q = t0; t0 = t1; t1 = q; }
    if (!(t0 >= -4.0 && t1 <= 64.0)) return 0;
    double f0 = sa2v_fogskip_F(t0, c50[0]), f1 = sa2v_fogskip_F(t1, c50[0]);
    double fmin = f0 < f1 ? f0 : f1, fmax = f0 < f1 ? f1 : f0;
    if (c50[0] > 4.5 && t0 < 0.0 && t1 > 0.0) fmin = 0.0;
    const double amax0 = (1.0 - fmin) + fmin * fa, amax1 = (1.0 - fmax) + fmax * fa;
    const double amax = amax0 > amax1 ? amax0 : amax1;
    const double thr = func == 5u ? ((double)ref + 0.5) / 255.0 : ((double)ref - 0.5) / 255.0;
    return amax <= thr - SA2V_FOGSKIP_MARGIN;
}

/* Per-vertex-buffer AABB cache (Wave 46: 4-way set-associative, 2048 sets x 4 ways = 8192 slots, 360 KB; eliminates birthday-paradox
 * thrashing on uncached static VBs when 350-680 draws are active per frame): entries are keyed by the buffer's generation serial, byte offset,
 * count, stride and position offset. */
#define SA2V_FOGSKIP_SETS 2048u
#define SA2V_FOGSKIP_WAYS 4u
#define SA2V_FOGSKIP_TAB  (SA2V_FOGSKIP_SETS * SA2V_FOGSKIP_WAYS)
typedef struct { uint32_t gen, off, n, stride_pos; float mn[3], mx[3]; uint8_t ok; } sa2v_fogskip_ent;
static inline uint32_t sa2v_fogskip_slot(uint32_t gen, uint32_t off, uint32_t n, uint32_t sp) {
    uint32_t h = gen * 2654435761u ^ off * 2246822519u ^ n * 3266489917u ^ sp * 668265263u;
    return ((h ^ (h >> 15)) & (SA2V_FOGSKIP_SETS - 1u)) * SA2V_FOGSKIP_WAYS;
}
static inline sa2v_fogskip_ent *sa2v_fogskip_lookup(sa2v_fogskip_ent *tab, uint32_t gen, uint32_t off, uint32_t n, uint32_t sp, sa2v_fogskip_ent **victim) {
    sa2v_fogskip_ent *base = &tab[sa2v_fogskip_slot(gen, off, n, sp)];
    sa2v_fogskip_ent *empty = NULL;
    for (uint32_t w = 0u; w < SA2V_FOGSKIP_WAYS; w++) {
        sa2v_fogskip_ent *e = &base[w];
        if (e->gen == gen && e->off == off && e->n == n && e->stride_pos == sp) return e;
        if (!empty && e->gen == 0u) empty = e;
    }
    static uint32_t rr;
    if (victim) *victim = empty ? empty : &base[(rr++) & (SA2V_FOGSKIP_WAYS - 1u)];
    return NULL;
}
#endif
