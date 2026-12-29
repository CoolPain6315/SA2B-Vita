/* sa2v_gxm_atoff.h: at_off (branch ce60-atoff, 2026-12-05; run.cfg at_off=0|1|2, default 0, live A/B key at_off).
 * Portable C (no GXM): the backend (sa2v_gfx_gxm.c draw_core / tex_update) calls it; runtime/tests/test_gxm_atoff.c and
 * tools/gpu2/atoff_proof.py (the same code through ctypes, over recorded D3D9 streams with the software renderer) prove it.
 *
 * What it does. Radical Highway draws ~530-1200 opaque land pieces per frame with ALPHATESTENABLE, ALPHAFUNC GREATER(5) 64, blend off,
 * through the stage pixel programs 04e3f495412a (land) and 98fa0c8c166e (land with the shadow maps), vertex program 5507882cdba5.
 * Their textures are opaque DXT1 and their vertex colour alpha is 255: no fragment ever fails the test, but the alpha-test program
 * (clip / discard) makes every such draw punch-through, so the SGX cannot defer them (no hidden-surface removal: every covered pixel
 * is shaded, docs/SRGPU_20261205.md). at_off draws a draw with the base program (no alpha test) when a conservative bound proves that
 * every fragment passes the test: the test would discard nothing, so colour and depth are the same.
 *
 * Why the bound holds (every fragment of the draw):
 *  - pixel alpha (both programs, read from the generated Cg): with T = the stage-0 texture's alpha and V = v0.w (the VS's o4.w),
 *        a2 = (6 - c0.x >= 0) ? V : saturate(T + V);  a1 = (-4 + c0.x >= 0) ? a2 : T;  alpha = (-1 + c0.x >= 0) ? a1 : T * V
 *    (the literal lanes c1.xyz of 04e3 / c2.xyz of 98fa = (-1, -4, 6)). c0.x picks one expression per draw; each is non-decreasing in
 *    T and in V for T, V >= 0, so alpha >= the same expression at (Tmin, Vmin) (sa2v_atoff_alpha_lo).
 *  - T: the texture is sampled by bilinear / trilinear filtering of texels of the levels GXM is told about (convex combinations), and
 *    the addressing modes never use a border colour (BORDER is mapped to CLAMP): T >= the minimum texel alpha over those levels.
 *    tex_update keeps a per-level minimum (sa2v_atoff_dxt_amin for DXT blocks: DXT1 alpha is 0 only for index 3 of a 3-colour block;
 *    DXT3 explicit 4-bit; DXT5 a conservative bound from the endpoints and code 6).
 *  - V = r4.w * r5.w (VS 5507, generated Cg lines `r4.w = lerp(v3.w, c66.w, f42)`, `r5.w = lerp(1.0, r3.w, f54)`):
 *    f42 = (0.5 < c42.x), f54 = (0.5 < c54.x) (the literal c4.z = 0.5). With f54 = 0, r5.w = 1 exactly; with f54 = 1 it is a saturated
 *    light sum that can be 0: no bound (keep the test). r4.w = c66.w (f42 = 1) or the vertex colour alpha v3.w (a D3DCOLOR byte / 255,
 *    f42 = 0; the caller passes the minimum over the vertices the draw can read, or -1 when there is no COLOR0). The fragment's V is a
 *    convex combination of the vertex values (interpolation, clipping), so V >= the vertex minimum.
 *  - the backend's discard is clip(alpha - (ref + 0.5) / 255) for GREATER and clip(alpha - (ref - 0.5) / 255) for GREATEREQUAL; the
 *    test is dropped only when the bound >= that threshold + SA2V_ATOFF_MARGIN (2/255: far above the float rounding of the lerps and
 *    the interpolation). Any NaN / inf in the constants: no drop.
 * The caller guarantees: the pixel program is (a variant of) 04e3 / 98fa, the vertex program (a variant of) 5507 (variants are exact
 * specialisations of the same function), the alpha test is ALPHAFUNC 5 / 7, blend off (blending would read the alpha too; with blend
 * off the written alpha is the same either way), not an instanced (rv2i) draw, a texture of the backend's own (not a render target). */
#ifndef SA2V_GXM_ATOFF_H
#define SA2V_GXM_ATOFF_H
#include <stdint.h>
#include <string.h>
#include <math.h>

#ifndef SA2V_ATOFF_MARGIN
#define SA2V_ATOFF_MARGIN (2.0 / 255.0)
#endif

/* minimum alpha (0..255) of one compressed block: bs 8 = DXT1, kind 3 / 5 = DXT3 / DXT5 (16-byte blocks). Conservative (<= every texel). */
static inline uint8_t sa2v_atoff_dxt_amin(const uint8_t *b, int kind) {
    if (kind == 1) {
        const uint16_t c0 = (uint16_t)(b[0] | b[1] << 8), c1 = (uint16_t)(b[2] | b[3] << 8);
        if (c0 > c1) return 255;                       /* 4-colour block: opaque */
        for (int i = 4; i < 8; i++) {                  /* 3-colour block: index 3 = transparent black */
            const uint8_t x = b[i];
            if ((x & 3) == 3 || (x >> 2 & 3) == 3 || (x >> 4 & 3) == 3 || (x >> 6 & 3) == 3) return 0;
        }
        return 255;
    }
    if (kind == 3) {
        uint8_t m = 15;
        for (int i = 0; i < 8; i++) { const uint8_t lo = b[i] & 15, hi = b[i] >> 4; if (lo < m) m = lo; if (hi < m) m = hi; }
        return (uint8_t)(m * 17);
    }
    /* DXT5: a0 > a1: 8 codes between a1 and a0; else 6 codes between them plus code 6 = 0 and code 7 = 255 */
    const uint8_t a0 = b[0], a1 = b[1];
    const uint8_t lo = a0 < a1 ? a0 : a1;
    if (a0 > a1) return lo;
    uint64_t idx = 0;
    for (int i = 0; i < 6; i++) idx |= (uint64_t)b[2 + i] << (8 * i);
    for (int i = 0; i < 16; i++) if ((idx >> (3 * i) & 7u) == 6u) return 0;
    return lo;
}

/* minimum over a rectangle of blocks [bx0,bx1) x [by0,by1) of block rows `pitch` bytes apart */
static inline uint8_t sa2v_atoff_dxt_rect_amin(const uint8_t *data, uint32_t pitch, uint32_t bs, int kind, uint32_t bx0, uint32_t bx1, uint32_t by0, uint32_t by1) {
    uint8_t m = 255;
    for (uint32_t by = by0; by < by1 && m; by++)
        for (uint32_t bx = bx0; bx < bx1; bx++) {
            const uint8_t a = sa2v_atoff_dxt_amin(data + (size_t)by * pitch + (size_t)bx * bs, kind);
            if (a < m) { m = a; if (!m) break; }
        }
    return m;
}

/* minimum alpha byte of w x h 4-byte texels (byte 3 = alpha: D3DFMT_A8R8G8B8 in memory B,G,R,A) */
static inline uint8_t sa2v_atoff_argb_amin(const uint8_t *data, uint32_t pitch, uint32_t x0, uint32_t x1, uint32_t y0, uint32_t y1) {
    uint8_t m = 255;
    for (uint32_t y = y0; y < y1 && m; y++) {
        const uint8_t *p = data + (size_t)y * pitch + (size_t)x0 * 4u + 3u;
        for (uint32_t x = x0; x < x1; x++, p += 4) if (*p < m) m = *p;
    }
    return m;
}
static inline uint8_t sa2v_atoff_a8_amin(const uint8_t *data, uint32_t pitch, uint32_t x0, uint32_t x1, uint32_t y0, uint32_t y1) {
    uint8_t m = 255;
    for (uint32_t y = y0; y < y1 && m; y++)
        for (uint32_t x = x0; x < x1; x++) if (data[(size_t)y * pitch + x] < m) m = data[(size_t)y * pitch + x];
    return m;
}

/* minimum alpha byte of the vertex colour (D3DCOLOR at byte `coff`, alpha = byte coff + 3) of n vertices */
static inline uint8_t sa2v_atoff_col_amin(const uint8_t *v, uint32_t stride, uint32_t coff, uint32_t n) {
    uint8_t m = 255;
    const uint8_t *p = v + coff + 3u;
    for (uint32_t i = 0; i < n && m; i++, p += stride) if (*p < m) m = *p;
    return m;
}

/* the pixel programs' alpha at (T, V) for the texture-combine mode c0.x (same comparisons as the program) */
static inline double sa2v_atoff_alpha_lo(float c0x, double t, double v) {
    const double s = t + v;
    const double a2 = (6.0f - c0x >= 0.0f) ? v : (s > 1.0 ? 1.0 : s < 0.0 ? 0.0 : s);
    const double a1 = (-4.0f + c0x >= 0.0f) ? a2 : t;
    return (-1.0f + c0x >= 0.0f) ? a1 : t * v;
}

/* vsf / psf: the D3D constant register files. func 5 GREATER / 7 GREATEREQUAL, ref 0..255. tamin: minimum texture alpha byte;
 * camin: minimum vertex colour alpha byte, -1 = no COLOR0 (or not scanned). Returns 1 = every fragment passes (draw without the test). */
static inline int sa2v_atoff_pass(const float (*vsf)[4], const float (*psf)[4], uint32_t func, uint32_t ref, int tamin, int camin) {
    if (func != 5u && func != 7u) return 0;
    if (tamin < 0 || tamin > 255) return 0;
    const float c0x = psf[0][0], f42 = vsf[42][0], f54 = vsf[54][0], c66w = vsf[66][3];
    if (!isfinite(c0x) || !isfinite(f42) || !isfinite(f54)) return 0;
    if (0.5f < f54) return 0;                          /* r5.w = saturated light sum: may be 0 */
    double v;
    if (0.5f < f42) { if (!isfinite(c66w) || !(c66w >= 0.0f) || !(c66w <= 1.0f)) return 0; v = c66w; }
    else { if (camin < 0 || camin > 255) return 0; v = camin / 255.0; }
    const double lo = sa2v_atoff_alpha_lo(c0x, tamin / 255.0, v);
    const double thr = func == 5u ? (ref + 0.5) / 255.0 : (ref - 0.5) / 255.0;
    return lo >= thr + SA2V_ATOFF_MARGIN;
}

/* fog_atoff (80f3b2c396aa / 0a3d6906a759): oC0.w = lerp(base_alpha, c51.w, fog).
 * Fast check: if base_lo >= thr + margin AND c51.w >= thr + margin, every fragment passes for all fog in [0,1] (no AABB needed).
 * Otherwise, using the draw's AABB [mn, mx] and fog bounds [fmin, fmax], prove min(lerp(base_lo, c51.w, f)) >= thr + margin. */
static inline int sa2v_fog_atoff_fast(const float (*vsf)[4], const float (*psf)[4], uint32_t func, uint32_t ref, int tamin, int camin, double *base_lo_out) {
    if (func != 5u && func != 7u) return 0;
    if (tamin < 0 || tamin > 255) return 0;
    const float c0x = psf[0][0], f42 = vsf[42][0], f54 = vsf[54][0], c66w = vsf[66][3], fa = psf[51][3];
    if (!isfinite(c0x) || !isfinite(f42) || !isfinite(f54) || !isfinite(fa)) return 0;
    if (0.5f < f54) return 0;
    double v;
    if (0.5f < f42) { if (!isfinite(c66w) || !(c66w >= 0.0f) || !(c66w <= 1.0f)) return 0; v = c66w; }
    else { if (camin < 0 || camin > 255) return 0; v = camin / 255.0; }
    const double lo = sa2v_atoff_alpha_lo(c0x, tamin / 255.0, v);
    const double thr = func == 5u ? (ref + 0.5) / 255.0 : (ref - 0.5) / 255.0;
    if (lo < thr + SA2V_ATOFF_MARGIN) return 0;
    *base_lo_out = lo;
    if ((double)fa >= thr + SA2V_ATOFF_MARGIN) return 2;   /* unconditionally passes for all fog in [0,1] */
    return 1;                                              /* needs AABB fog bound check */
}
static inline int sa2v_fog_atoff_box(const float (*vsf)[4], const float (*psf)[4], uint32_t func, uint32_t ref, double base_lo, const float mn[3], const float mx[3]) {
    for (int r = 0; r < 4; r++) for (int k = 0; k < 4; k++) if (!isfinite(vsf[r][k])) return 0;
    for (int k = 0; k < 4; k++) if (!isfinite(vsf[10][k])) return 0;
    const float *c50 = psf[50]; const float fa = psf[51][3];
    if (!isfinite(c50[0]) || !isfinite(c50[1]) || !isfinite(c50[2]) || !isfinite(fa)) return 0;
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
    const double md = c50[0];
    double f0 = md < 0.5 ? 0.0 : md <= 2.5 ? t0 : md <= 4.5 ? 1.0 - exp2(-8.0 * t0) : 1.0 - exp2(-8.0 * t0 * t0);
    double f1 = md < 0.5 ? 0.0 : md <= 2.5 ? t1 : md <= 4.5 ? 1.0 - exp2(-8.0 * t1) : 1.0 - exp2(-8.0 * t1 * t1);
    if (f0 < 0.0) f0 = 0.0; else if (f0 > 1.0) f0 = 1.0;
    if (f1 < 0.0) f1 = 0.0; else if (f1 > 1.0) f1 = 1.0;
    double fmin = f0 < f1 ? f0 : f1, fmax = f0 < f1 ? f1 : f0;
    if (md > 4.5 && t0 < 0.0 && t1 > 0.0) fmin = 0.0;
    const double amin0 = base_lo * (1.0 - fmin) + (double)fa * fmin;
    const double amin1 = base_lo * (1.0 - fmax) + (double)fa * fmax;
    const double amin = amin0 < amin1 ? amin0 : amin1;
    const double thr = func == 5u ? ((double)ref + 0.5) / 255.0 : ((double)ref - 0.5) / 255.0;
    return amin >= thr + SA2V_ATOFF_MARGIN;
}

/* vertex colour alpha cache (per vertex-buffer generation / range), as the fog_skip box cache */
typedef struct { uint32_t gen, off, n, sc; uint8_t amin, used; } sa2v_atoff_ent;
#define SA2V_ATOFF_TAB 4096
static inline uint32_t sa2v_atoff_slot(uint32_t gen, uint32_t off, uint32_t n, uint32_t sc) {
    uint32_t h = gen * 0x9E3779B1u ^ off * 0x85EBCA77u ^ n * 0xC2B2AE3Du ^ sc * 0x27D4EB2Fu;
    h ^= h >> 15;
    return h & (SA2V_ATOFF_TAB - 1);
}
#endif
