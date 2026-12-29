/* sa2v_nchao_kernel.h: the Chao spring-loop kernel of the native Chao pose engine (ne_chao, docs/NATIVE_CHAO.md).
 *
 * One vertex of the jiggle loop of 0x56F5C0 (the per-vertex spring of the Chao model's vertex-block nodes), in plain float, in the arithmetic order of
 * sa2v_chaowalk2.inc vtx_calc (so the result is the walker v2's result bit for bit wherever no denormal / NaN is involved):
 *     pt = top2 * p                 (3x4 matrix times the rest position, translation last)
 *     d  = clamp(w - pt, cB, cA)    v = (d * w3 + w) + c          q = v - p
 *     r  = w - w4 * q               out = r * w5                  t' = t + q
 *   writes:  Wa[i] = { out0, out1, out2, w3, w4, w5 }   Aa[i] = { cond ? v : c, t' }   (the w3..w5 words are rewritten with their own values)
 *   arrays (guest memory, float words, 4-byte aligned): Aa 24 B / vertex (c0..c2, then the output t'), Wa 24 B (w0..w5), Pa 12 B (p), Sa 12 B (t).
 *   optional: pt to the dead scratch array (12 B / vertex) when pts != NULL.
 * No FP exception flags are read, no denormal retry: the Vita runs with flush-to-zero, and the NEON path is always flush-to-zero.
 *
 * NEON path: 4 vertices per iteration in SoA form. vld3q_f32 de-interleaves the 12-byte arrays (Pa, Sa) directly, the 24-byte arrays (Aa, Wa) as two
 * vld3q of two vertices plus vuzpq; the outputs are re-interleaved with vzipq + vst3q. The host build (x86) uses a scalar shim of the ~12 intrinsics so the
 * lane logic is tested on the Mac (tools/nchao/test_kernel.c); the ARM instruction selection itself is only compile-checked on the host. */
#ifndef SA2V_NCHAO_KERNEL_H
#define SA2V_NCHAO_KERNEL_H
#include <stdint.h>
#include <string.h>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#  include <arm_neon.h>
#  define NCK_NEON 1
#else
#  define NCK_NEON 1
#  define NCK_SHIM 1
typedef struct { float v[2]; } float32x2_t;
typedef struct { float v[4]; } float32x4_t;
typedef struct { float32x4_t val[2]; } float32x4x2_t;
typedef struct { float32x4_t val[3]; } float32x4x3_t;
static inline float32x2_t vld1_f32(const float *p) { float32x2_t r = { { p[0], p[1] } }; return r; }
static inline float32x4_t vdupq_n_f32(float x) { float32x4_t r = { { x, x, x, x } }; return r; }
static inline float32x4_t vdupq_lane_f32(float32x2_t a, int l) { return vdupq_n_f32(a.v[l]); }
static inline float32x4_t vmulq_lane_f32(float32x4_t a, float32x2_t b, int l) { float32x4_t r; for (int i = 0; i < 4; i++) r.v[i] = a.v[i] * b.v[l]; return r; }
static inline float32x4_t vmlaq_lane_f32(float32x4_t a, float32x4_t b, float32x2_t c, int l) { float32x4_t r; for (int i = 0; i < 4; i++) { volatile float m = b.v[i] * c.v[l]; r.v[i] = a.v[i] + m; } return r; }
static inline float32x4x3_t vld3q_f32(const float *p) { float32x4x3_t r; for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) r.val[k].v[i] = p[3 * i + k]; return r; }
static inline void vst3q_f32(float *p, float32x4x3_t x) { for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) p[3 * i + k] = x.val[k].v[i]; }
static inline float32x4x2_t vuzpq_f32(float32x4_t a, float32x4_t b) { float32x4x2_t r; for (int i = 0; i < 2; i++) { r.val[0].v[i] = a.v[2 * i]; r.val[0].v[2 + i] = b.v[2 * i]; r.val[1].v[i] = a.v[2 * i + 1]; r.val[1].v[2 + i] = b.v[2 * i + 1]; } return r; }
static inline float32x4x2_t vzipq_f32(float32x4_t a, float32x4_t b) { float32x4x2_t r; r.val[0].v[0] = a.v[0]; r.val[0].v[1] = b.v[0]; r.val[0].v[2] = a.v[1]; r.val[0].v[3] = b.v[1]; r.val[1].v[0] = a.v[2]; r.val[1].v[1] = b.v[2]; r.val[1].v[2] = a.v[3]; r.val[1].v[3] = b.v[3]; return r; }
#define NCK_BIN(name, op) static inline float32x4_t name(float32x4_t a, float32x4_t b) { float32x4_t r; for (int i = 0; i < 4; i++) r.v[i] = a.v[i] op b.v[i]; return r; }
NCK_BIN(vaddq_f32, +) NCK_BIN(vsubq_f32, -) NCK_BIN(vmulq_f32, *)
static inline float32x4_t vmlaq_f32(float32x4_t a, float32x4_t b, float32x4_t c) { float32x4_t r; for (int i = 0; i < 4; i++) { volatile float m = b.v[i] * c.v[i]; r.v[i] = a.v[i] + m; } return r; }   /* non-fused, like the A9's VMLA */
static inline float32x4_t vmlsq_f32(float32x4_t a, float32x4_t b, float32x4_t c) { float32x4_t r; for (int i = 0; i < 4; i++) { volatile float m = b.v[i] * c.v[i]; r.v[i] = a.v[i] - m; } return r; }
static inline float32x4_t vminq_f32(float32x4_t a, float32x4_t b) { float32x4_t r; for (int i = 0; i < 4; i++) r.v[i] = a.v[i] < b.v[i] ? a.v[i] : b.v[i]; return r; }
static inline float32x4_t vmaxq_f32(float32x4_t a, float32x4_t b) { float32x4_t r; for (int i = 0; i < 4; i++) r.v[i] = a.v[i] > b.v[i] ? a.v[i] : b.v[i]; return r; }
#endif

typedef float __attribute__((may_alias, aligned(4))) nck_f32;
typedef struct { float A[12]; float cA, cB; int cond; } nck_t;   /* A = top2 (3x4, row-major as the walker's m_pt reads it), clamp bounds, the Aa[0..2] update condition */

/* one vertex, scalar (tail of the NEON loop, non-NEON builds, reference for the self-check); pts: dead-scratch pt or NULL */
static inline void nck_vertex(uint8_t *g, uint32_t Aa, uint32_t Wa, uint32_t Pa, uint32_t Sa, uint32_t i, const nck_t *k, uint8_t *pts) {
    nck_f32 *ca = (nck_f32 *)(g + Aa + 24u * i), *wa = (nck_f32 *)(g + Wa + 24u * i);
    const nck_f32 *pa = (const nck_f32 *)(g + Pa + 12u * i), *sa = (const nck_f32 *)(g + Sa + 12u * i);
    const float *A = k->A;
    const float p0 = pa[0], p1 = pa[1], p2 = pa[2];
    const float e0 = (A[1] * p1 + A[0] * p0) + A[2] * p2;
    const float e1 = (A[4] * p0 + A[5] * p1) + A[6] * p2;
    const float e2 = (A[8] * p0 + A[9] * p1) + A[10] * p2;
    const float pt0 = A[3] + e0, pt1 = A[7] + e1, pt2 = A[11] + e2;
    const float w0 = wa[0], w1 = wa[1], w2 = wa[2], w3 = wa[3], w4 = wa[4], w5 = wa[5];
    const float c0 = ca[0], c1 = ca[1], c2 = ca[2];
    float d0 = w0 - pt0, d1 = w1 - pt1, d2 = w2 - pt2;
    d0 = d0 > k->cA ? k->cA : (d0 < k->cB ? k->cB : d0);
    d1 = d1 > k->cA ? k->cA : (d1 < k->cB ? k->cB : d1);
    d2 = d2 > k->cA ? k->cA : (d2 < k->cB ? k->cB : d2);
    const float v0 = (d0 * w3 + w0) + c0, v1 = (d1 * w3 + w1) + c1, v2 = (w3 * d2 + w2) + c2;
    const float q0 = v0 - p0, q1 = v1 - p1, q2 = v2 - p2;
    const float r0 = w0 - w4 * q0, r1 = w1 - w4 * q1, r2 = w2 - w4 * q2;
    wa[0] = r0 * w5; wa[1] = r1 * w5; wa[2] = w5 * r2;
    if (k->cond) { ca[0] = v0; ca[1] = v1; ca[2] = v2; }
    ca[3] = sa[0] + q0; ca[4] = sa[1] + q1; ca[5] = q2 + sa[2];
    if (pts) { nck_f32 *o = (nck_f32 *)(pts + 12u * i); o[0] = pt0; o[1] = pt1; o[2] = pt2; }
}

/* n vertices; the scalar path alone when nneon = 0 (self-check reference) */
static inline void nck_run(uint8_t *g, uint32_t Aa, uint32_t Wa, uint32_t Pa, uint32_t Sa, uint32_t n, const nck_t *k, uint8_t *pts, int nneon) {
    uint32_t i = 0;
#if NCK_NEON
    if (nneon) {
        /* neon7: pack A[0..11] into 6 float32x2_t (3 Q-regs instead of 12) + vmulq_lane/vmlaq_lane -> eliminates ARMv7 NEON register spills */
        const float32x2_t r0lo = vld1_f32(&k->A[0]), r0hi = vld1_f32(&k->A[2]);
        const float32x2_t r1lo = vld1_f32(&k->A[4]), r1hi = vld1_f32(&k->A[6]);
        const float32x2_t r2lo = vld1_f32(&k->A[8]), r2hi = vld1_f32(&k->A[10]);
        const float32x4_t cA = vdupq_n_f32(k->cA), cB = vdupq_n_f32(k->cB);
        const int cond = k->cond;
        for (; i + 4u <= n; i += 4u) {
            if (i + 8u <= n) {
                __builtin_prefetch(g + Pa + 12u * (i + 4u), 0, 1);
                __builtin_prefetch(g + Sa + 12u * (i + 4u), 0, 1);
                __builtin_prefetch(g + Wa + 24u * (i + 4u), 1, 1);
                __builtin_prefetch(g + Wa + 24u * (i + 4u) + 64u, 1, 1);
                __builtin_prefetch(g + Aa + 24u * (i + 4u), 1, 1);
                __builtin_prefetch(g + Aa + 24u * (i + 4u) + 64u, 1, 1);
            }
            const float *pw = (const float *)(g + Wa + 24u * i), *pc = (const float *)(g + Aa + 24u * i);
            const float32x4x3_t P = vld3q_f32((const float *)(g + Pa + 12u * i)), T = vld3q_f32((const float *)(g + Sa + 12u * i));
            const float32x4x3_t W01 = vld3q_f32(pw), W23 = vld3q_f32(pw + 12), C01 = vld3q_f32(pc), C23 = vld3q_f32(pc + 12);
            const float32x4x2_t w0u = vuzpq_f32(W01.val[0], W23.val[0]), w1u = vuzpq_f32(W01.val[1], W23.val[1]), w2u = vuzpq_f32(W01.val[2], W23.val[2]);
            const float32x4_t w0 = w0u.val[0], w3 = w0u.val[1], w1 = w1u.val[0], w4 = w1u.val[1], w2 = w2u.val[0], w5 = w2u.val[1];
            const float32x4_t c0 = vuzpq_f32(C01.val[0], C23.val[0]).val[0], c1 = vuzpq_f32(C01.val[1], C23.val[1]).val[0], c2 = vuzpq_f32(C01.val[2], C23.val[2]).val[0];
            const float32x4_t p0 = P.val[0], p1 = P.val[1], p2 = P.val[2];
            /* pt = A * p + translation: ((A1 p1 + A0 p0) + A2 p2), then + A3 first-operand order as the scalar's A[3] + e */
            const float32x4_t e0 = vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(p1, r0lo, 1), p0, r0lo, 0), p2, r0hi, 0);
            const float32x4_t e1 = vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(p0, r1lo, 0), p1, r1lo, 1), p2, r1hi, 0);
            const float32x4_t e2 = vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(p0, r2lo, 0), p1, r2lo, 1), p2, r2hi, 0);
            const float32x4_t pt0 = vaddq_f32(vdupq_lane_f32(r0hi, 1), e0), pt1 = vaddq_f32(vdupq_lane_f32(r1hi, 1), e1), pt2 = vaddq_f32(vdupq_lane_f32(r2hi, 1), e2);
            const float32x4_t d0 = vminq_f32(vmaxq_f32(vsubq_f32(w0, pt0), cB), cA);
            const float32x4_t d1 = vminq_f32(vmaxq_f32(vsubq_f32(w1, pt1), cB), cA);
            const float32x4_t d2 = vminq_f32(vmaxq_f32(vsubq_f32(w2, pt2), cB), cA);
            const float32x4_t v0 = vaddq_f32(vmlaq_f32(w0, d0, w3), c0), v1 = vaddq_f32(vmlaq_f32(w1, d1, w3), c1), v2 = vaddq_f32(vmlaq_f32(w2, d2, w3), c2);
            const float32x4_t q0 = vsubq_f32(v0, p0), q1 = vsubq_f32(v1, p1), q2 = vsubq_f32(v2, p2);
            #ifdef NCK_MUT
            const float32x4_t w5m = NCK_MUT == 2 ? w4 : w5;
#else
            const float32x4_t w5m = w5;
#endif
            const float32x4_t o0 = vmulq_f32(vmlsq_f32(w0, w4, q0), w5m), o1 = vmulq_f32(vmlsq_f32(w1, w4, q1), w5), o2 = vmulq_f32(vmlsq_f32(w2, w4, q2), w5);
            const float32x4_t t0 = vaddq_f32(T.val[0], q0), t1 = vaddq_f32(T.val[1], q1), t2 = vaddq_f32(T.val[2], q2);
#ifdef NCK_MUT   /* host mutants (the verify mode must report BAD): 1 = cond ignored, 2 = Wa output 0 uses w4 instead of w5 */
            const float32x4_t u0 = NCK_MUT == 1 ? v0 : (cond ? v0 : c0), u1 = cond ? v1 : c1, u2 = cond ? v2 : c2;
#else
            const float32x4_t u0 = cond ? v0 : c0, u1 = cond ? v1 : c1, u2 = cond ? v2 : c2;
#endif
            /* Wa: { o0 o1 o2 w3 w4 w5 } per vertex; Aa: { u0 u1 u2 t0 t1 t2 } per vertex */
            const float32x4x2_t wz0 = vzipq_f32(o0, w3), wz1 = vzipq_f32(o1, w4), wz2 = vzipq_f32(o2, w5);
            const float32x4x2_t az0 = vzipq_f32(u0, t0), az1 = vzipq_f32(u1, t1), az2 = vzipq_f32(u2, t2);
            float32x4x3_t s;
            s.val[0] = wz0.val[0]; s.val[1] = wz1.val[0]; s.val[2] = wz2.val[0]; vst3q_f32((float *)(g + Wa + 24u * i), s);
            s.val[0] = wz0.val[1]; s.val[1] = wz1.val[1]; s.val[2] = wz2.val[1]; vst3q_f32((float *)(g + Wa + 24u * i) + 12, s);
            s.val[0] = az0.val[0]; s.val[1] = az1.val[0]; s.val[2] = az2.val[0]; vst3q_f32((float *)(g + Aa + 24u * i), s);
            s.val[0] = az0.val[1]; s.val[1] = az1.val[1]; s.val[2] = az2.val[1]; vst3q_f32((float *)(g + Aa + 24u * i) + 12, s);
            if (pts) { float32x4x3_t q; q.val[0] = pt0; q.val[1] = pt1; q.val[2] = pt2; vst3q_f32((float *)(pts + 12u * i), q); }
        }
    }
#else
    (void)nneon;
#endif
    for (; i < n; i++) nck_vertex(g, Aa, Wa, Pa, Sa, i, k, pts);
}
#endif
