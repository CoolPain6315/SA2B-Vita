/* sa2v_vtxjob.c: deferred CPU vertex jobs for the native chunk-model draw 0x42D500 (design, rules V1-V6: sa2v_vtxjob.h).
 * vtx-jobs helper, 2026-10-28. Main thread = the single producer; one worker = the single consumer; the GXM submission
 * thread (and main, without it) wait for tickets. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include "sa2v_vtxjob.h"
#include "sa2v_nskin.h"   /* run.cfg ne_skin= (branch native-char2) */
#include "sa2v_chunkpkt.h"
#include "../d3d9/sa2v_gfx_fill.h"
#include "../platform/sa2v_plat.h"

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_EBX VITA_EBX
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#endif

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
gfn sub_42e440, sub_42ed60;                  /* the inline natives (sa2v_native_ninja.c / sa2v_native_ninja2.c) */
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))

typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) { *(f32a *)p = v; }
static inline uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }

/* ============================================================================ kernels (verbatim arithmetic, rule V5)
 * From sa2v_native_ninja2.c: r24_wide, mul24, calc_f / calc_d / norm_f / norm_d (0x42ED60). From sa2v_native_ninja.c:
 * the 0x42E440 loop body (its own calc_f / calc_d with the `point` flag). Same expressions in the same order; only the
 * matrix pointer is the op's snapshot instead of guest memory. */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
extern int sa2v_r24x __attribute__((weak));
static inline float mul24(float a, float b) {
    const double p = (double)a * b;
    const double m = p < 0 ? -p : p;
    return (m >= 0x1p-125 || m == 0) ? (float)p : (float)r24_wide(p);
}
static inline void calc_f(const u8 *m, const u8 *v, float out[3]) {
    float x = ldf(m + 0x04) * ldf(v + 4) + ldf(m + 0x00) * ldf(v + 0); x = x + ldf(m + 0x08) * ldf(v + 8);
    float y = ldf(m + 0x10) * ldf(v + 0) + ldf(m + 0x14) * ldf(v + 4); y = y + ldf(m + 0x18) * ldf(v + 8);
    float z = ldf(m + 0x20) * ldf(v + 0) + ldf(m + 0x24) * ldf(v + 4); z = z + ldf(m + 0x28) * ldf(v + 8);
    out[0] = ldf(m + 0x0C) + x; out[1] = ldf(m + 0x1C) + y; out[2] = ldf(m + 0x2C) + z;
}
static inline void calc_d(const u8 *m, const u8 *v, float out[3]) {
    double x = (double)ldf(m + 0x04) * ldf(v + 4) + (double)ldf(m + 0x00) * ldf(v + 0); x = x + (double)ldf(m + 0x08) * ldf(v + 8);
    double y = (double)ldf(m + 0x10) * ldf(v + 0) + (double)ldf(m + 0x14) * ldf(v + 4); y = y + (double)ldf(m + 0x18) * ldf(v + 8);
    double z = (double)ldf(m + 0x20) * ldf(v + 0) + (double)ldf(m + 0x24) * ldf(v + 4); z = z + (double)ldf(m + 0x28) * ldf(v + 8);
    const float fx = (float)x, fy = (float)y, fz = (float)z;     /* njCalcPoint stores each row to a float */
    out[0] = (float)((double)ldf(m + 0x0C) + fx); out[1] = (float)((double)ldf(m + 0x1C) + fy);
    out[2] = (float)((double)ldf(m + 0x2C) + fz);
}
static inline void norm_f(const u8 *m, const u8 *v, float out[3]) {
    const float n0 = ldf(v), n1 = ldf(v + 4), n2 = ldf(v + 8);
    float nx = ldf(m + 0x04) * n1 + ldf(m + 0x00) * n0; nx = nx + ldf(m + 0x08) * n2;
    float ny = ldf(m + 0x10) * n0 + ldf(m + 0x14) * n1; ny = ny + ldf(m + 0x18) * n2;
    float nz = ldf(m + 0x20) * n0 + ldf(m + 0x24) * n1; nz = nz + ldf(m + 0x28) * n2;
    out[0] = nx; out[1] = ny; out[2] = nz;
}
static inline void norm_d(const u8 *m, const u8 *v, float out[3]) {
    const double n0 = ldf(v), n1 = ldf(v + 4), n2 = ldf(v + 8);
    out[0] = (float)(((double)ldf(m + 0x04) * n1 + (double)ldf(m + 0x00) * n0) + (double)ldf(m + 0x08) * n2);
    out[1] = (float)(((double)ldf(m + 0x10) * n0 + (double)ldf(m + 0x14) * n1) + (double)ldf(m + 0x18) * n2);
    out[2] = (float)(((double)ldf(m + 0x20) * n0 + (double)ldf(m + 0x24) * n1) + (double)ldf(m + 0x28) * n2);
}
/* sa2v_native_ninja.c's njCalcPoint forms (0x42E440 calls them with point = 1) */
static inline void calc29_f(const u8 *m, const u8 *v, int point, float out[3]) {
    float x = ldf(m + 0x04) * ldf(v + 4) + ldf(m + 0x00) * ldf(v + 0); x = x + ldf(m + 0x08) * ldf(v + 8);
    float y = ldf(m + 0x10) * ldf(v + 0) + ldf(m + 0x14) * ldf(v + 4); y = y + ldf(m + 0x18) * ldf(v + 8);
    float z = ldf(m + 0x20) * ldf(v + 0) + ldf(m + 0x24) * ldf(v + 4); z = z + ldf(m + 0x28) * ldf(v + 8);
    if (point) { x = ldf(m + 0x0C) + x; y = ldf(m + 0x1C) + y; z = ldf(m + 0x2C) + z; }
    out[0] = x; out[1] = y; out[2] = z;
}
static inline void calc29_d(const u8 *m, const u8 *v, int point, float out[3]) {
    double x = (double)ldf(m + 0x04) * ldf(v + 4) + (double)ldf(m + 0x00) * ldf(v + 0); x = x + (double)ldf(m + 0x08) * ldf(v + 8);
    double y = (double)ldf(m + 0x10) * ldf(v + 0) + (double)ldf(m + 0x14) * ldf(v + 4); y = y + (double)ldf(m + 0x18) * ldf(v + 8);
    double z = (double)ldf(m + 0x20) * ldf(v + 0) + (double)ldf(m + 0x24) * ldf(v + 4); z = z + (double)ldf(m + 0x28) * ldf(v + 8);
    float fx = (float)x, fy = (float)y, fz = (float)z;
    if (point) { fx = (float)((double)ldf(m + 0x0C) + fx); fy = (float)((double)ldf(m + 0x1C) + fy); fz = (float)((double)ldf(m + 0x2C) + fz); }
    out[0] = fx; out[1] = fy; out[2] = fz;
}

/* 0x42E440, xform mode: n vertices src (stride 18h) -> dst (stride 20h, -1 at +18h) through m (matrix hoisted, bit-exact) */
static void k_xf29(const u8 *g, u8 *o, uint32_t src, int32_t n, int p24, const u8 *m) {
#if defined(__ARM_NEON)
    if (__builtin_expect(p24 && n > 0 && &sa2v_r24x && sa2v_r24x >= 1, 1)) {
        /* Wave 24: 4-column NEON AoS pos+normal transform (replaces scalar VFP loop; ~3-4x faster on high-poly stages/costumes) */
        const float32x4_t r0 = vld1q_f32((const float *)(const void *)(m + 0));
        const float32x4_t r1 = vld1q_f32((const float *)(const void *)(m + 16));
        const float32x4_t r2 = vld1q_f32((const float *)(const void *)(m + 32));
        const float32x4_t z0 = vdupq_n_f32(0.0f);
        const float32x4x2_t t0 = vtrnq_f32(r0, r1), t1 = vtrnq_f32(r2, z0);
        const float32x4_t c0 = vcombine_f32(vget_low_f32(t0.val[0]), vget_low_f32(t1.val[0]));
        const float32x4_t c1 = vcombine_f32(vget_low_f32(t0.val[1]), vget_low_f32(t1.val[1]));
        const float32x4_t c2 = vcombine_f32(vget_high_f32(t0.val[0]), vget_high_f32(t1.val[0]));
        const float32x4_t c3 = vcombine_f32(vget_high_f32(t0.val[1]), vget_high_f32(t1.val[1]));
        const u8 *v = g + src;
        for (int32_t i = 0; i < n; i++, o += 0x20, v += 0x18) {
            if (i + 4 < n) __builtin_prefetch(v + 0x60u, 0, 1);
            const float32x4_t v0 = vld1q_f32((const float *)(const void *)v);
            const float32x2_t v1 = vld1_f32((const float *)(const void *)(v + 16));
            const float32x2_t v0lo = vget_low_f32(v0), v0hi = vget_high_f32(v0);
            const float32x4_t P = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(c3, c0, v0lo, 0), c1, v0lo, 1), c2, v0hi, 0);
            const float32x4_t N = vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(c0, v0hi, 1), c1, v1, 0), c2, v1, 1);
            const float32x2_t p_hi = vtrn_f32(vget_high_f32(P), vget_low_f32(N)).val[0];
            const float32x4_t pn = vcombine_f32(vget_low_f32(P), p_hi);
            const float32x2_t nyz = vext_f32(vget_low_f32(N), vget_high_f32(N), 1);
            vst1q_f32((float *)(void *)o, pn);
            vst1_f32((float *)(void *)(o + 16), nyz);
            wr32(o + 0x18, 0xFFFFFFFFu);
        }
        return;
    }
#endif
    if (p24) {
        const float m00 = ldf(m + 0x00), m01 = ldf(m + 0x04), m02 = ldf(m + 0x08), m03 = ldf(m + 0x0C);
        const float m10 = ldf(m + 0x10), m11 = ldf(m + 0x14), m12 = ldf(m + 0x18), m13 = ldf(m + 0x1C);
        const float m20 = ldf(m + 0x20), m21 = ldf(m + 0x24), m22 = ldf(m + 0x28), m23 = ldf(m + 0x2C);
        for (int32_t i = 0; i < n; i++, o += 0x20, src += 0x18) {
            const u8 *v = g + src;
            const float v0 = ldf(v + 0), v1 = ldf(v + 4), v2 = ldf(v + 8);
            const float x = m03 + ((m01 * v1 + m00 * v0) + m02 * v2);
            const float y = m13 + ((m10 * v0 + m11 * v1) + m12 * v2);
            const float z = m23 + ((m20 * v0 + m21 * v1) + m22 * v2);
            stf(o, x); stf(o + 4, y); stf(o + 8, z);
            const float n0 = ldf(v + 0x0C), n1 = ldf(v + 0x10), n2 = ldf(v + 0x14);
            const float ny = (m10 * n0 + m11 * n1) + m12 * n2;
            const float nz = (m20 * n0 + m21 * n1) + m22 * n2;
            const float nx = (m01 * n1 + m00 * n0) + m02 * n2;
            stf(o + 0x0C, nx); stf(o + 0x10, ny); stf(o + 0x14, nz);
            wr32(o + 0x18, 0xFFFFFFFFu);
        }
    } else {
        const double m00 = ldf(m + 0x00), m01 = ldf(m + 0x04), m02 = ldf(m + 0x08), m03 = ldf(m + 0x0C);
        const double m10 = ldf(m + 0x10), m11 = ldf(m + 0x14), m12 = ldf(m + 0x18), m13 = ldf(m + 0x1C);
        const double m20 = ldf(m + 0x20), m21 = ldf(m + 0x24), m22 = ldf(m + 0x28), m23 = ldf(m + 0x2C);
        for (int32_t i = 0; i < n; i++, o += 0x20, src += 0x18) {
            const u8 *v = g + src;
            const double v0 = ldf(v + 0), v1 = ldf(v + 4), v2 = ldf(v + 8);
            const float fx = (float)((m01 * v1 + m00 * v0) + m02 * v2);
            const float fy = (float)((m10 * v0 + m11 * v1) + m12 * v2);
            const float fz = (float)((m20 * v0 + m21 * v1) + m22 * v2);
            stf(o, (float)(m03 + fx)); stf(o + 4, (float)(m13 + fy)); stf(o + 8, (float)(m23 + fz));
            const double n0 = ldf(v + 0x0C), n1 = ldf(v + 0x10), n2 = ldf(v + 0x14);
            const float ny = (float)((m10 * n0 + m11 * n1) + m12 * n2);
            const float nz = (float)((m20 * n0 + m21 * n1) + m22 * n2);
            const float nx = (float)((m01 * n1 + m00 * n0) + m02 * n2);
            stf(o + 0x0C, nx); stf(o + 0x10, ny); stf(o + 0x14, nz);
            wr32(o + 0x18, 0xFFFFFFFFu);
        }
    }
}
/* one 0x42ED60 entry in xform mode: the six scaled temporaries t[0..2] normal, t[3..5] position, the weight, the word */
static inline uint32_t e2c(const u8 *g, uint32_t src, int p24, const u8 *m, float t[6], float *wout) {
    const u8 *v = g + src;
    if (p24) { calc_f(m, v, t + 3); norm_f(m, v + 0x0C, t); }
    else { calc_d(m, v, t + 3); norm_d(m, v + 0x0C, t); }
    const uint32_t word = rd32(g + src + 0x18);
    const float w = (float)(word >> 16) * (1.0f / 255.0f);     /* as the native: one rounding to float */
    if (p24 && !(&sa2v_r24x && sa2v_r24x == 3)) for (int k = 0; k < 6; k++) t[k] = mul24(t[k], w);
    else for (int k = 0; k < 6; k++) t[k] = t[k] * w;
    *wout = w;
    return word;
}
/* 0x42ED60, xform mode: n entries (stride 1Ch) -> dstb + index * 20h; mode 0 store, 1 add, 2 add + -1 at +18h */
static void k_xf2c(const u8 *g, u8 *ob, uint32_t src, int32_t n, uint32_t mode, int p24, const u8 *m) {
    if (sa2v_nskin_any && sa2v_nskin_2c(g, ob, src, n, mode, m, NULL, NULL, NULL, NSKIN_PASS_JOB | (p24 ? 0 : 8))) return;   /* ne_skin (sa2v_nskin.h) */
    float t[6], w;
    for (int32_t i = 0; i < n; i++, src += 0x1C) {
        const uint32_t word = e2c(g, src, p24, m, t, &w);
        u8 *o = ob + ((word & 0xFFFFu) << 5);
        if (mode == 0) {
            stf(o, t[3]); stf(o + 4, t[4]); stf(o + 8, t[5]);
            stf(o + 0x0C, t[0]); stf(o + 0x10, t[1]); stf(o + 0x14, t[2]);
        } else if (mode == 1 || mode == 2) {
            stf(o, ldf(o) + t[3]); stf(o + 4, t[4] + ldf(o + 4)); stf(o + 8, ldf(o + 8) + t[5]);
            stf(o + 0x0C, t[0] + ldf(o + 0x0C)); stf(o + 0x10, ldf(o + 0x10) + t[1]);
            stf(o + 0x14, ldf(o + 0x14) + t[2]);
            if (mode == 2) wr32(o + 0x18, 0xFFFFFFFFu);
        }
    }
}
/* ---- vtx_clip (2026-10-30): the copy mode of the two loops, run by the [0x1A55844] clip/light-flag 0x42D500 variant
 * (0x42D190 gets flag = 0: no transform; the matrix goes to the device instead, 0x426BA0 / 0x426BF0 / 0x424350).
 * 0x42E440 copy mode (sa2v_native_ninja.c): the six source dwords, then -1 at +18h, per vertex. */
static void k_cp29(const u8 *sd, u8 *o, int32_t n) {
    for (int32_t i = 0; i < n; i++, o += 0x20, sd += 0x18) {
        for (int k = 0; k < 6; k++) wr32(o + 4 * k, rd32(sd + 4 * k));
        wr32(o + 0x18, 0xFFFFFFFFu);
    }
}
/* one 0x42ED60 copy-mode step on the temporaries (sa2v_native_ninja2.c): no transform, t keeps the previous entry's values
 * (the frame cells on the first entry) and is scaled again by this entry's weight. Shared by main (registers, frame cells)
 * and the worker (slots), so both compute the same bits. */
static inline uint32_t c2c_step(const u8 *e, int p24, float t[6], float *wout) {
    const uint32_t word = rd32(e + 0x18);
    const float w = (float)(word >> 16) * (1.0f / 255.0f);
    if (p24 && !(&sa2v_r24x && sa2v_r24x == 3)) for (int k = 0; k < 6; k++) t[k] = mul24(t[k], w);
    else for (int k = 0; k < 6; k++) t[k] = t[k] * w;
    *wout = w;
    return word;
}
#if !defined(__vita__) && !defined(__arm__)
static int cp_mutant = -1;   /* host only: SA2V_VTXCLIP_MUTANT=1 flips one bit in the copy kernels' output (verify must see it) */
#endif
/* 0x42ED60 copy mode: per entry the six source dwords to dstb (always slot 0 of the op), then the scaled temporaries to
 * dstb + index * 20h (mode 0 store, 1 add, 2 add + -1 at +18h), in the native's order */
static void k_cp2c(const u8 *sd, u8 *ob, int32_t n, uint32_t mode, int p24, const float t0[6]) {
    float t[6], w;
    for (int k = 0; k < 6; k++) t[k] = t0[k];
    for (int32_t i = 0; i < n; i++, sd += 0x1C) {
        for (int k = 0; k < 6; k++) wr32(ob + 4 * k, rd32(sd + 4 * k));
        const uint32_t word = c2c_step(sd, p24, t, &w);
        u8 *o = ob + ((word & 0xFFFFu) << 5);
        if (mode == 0) {
            stf(o, t[3]); stf(o + 4, t[4]); stf(o + 8, t[5]);
            stf(o + 0x0C, t[0]); stf(o + 0x10, t[1]); stf(o + 0x14, t[2]);
        } else if (mode == 1 || mode == 2) {
            stf(o, ldf(o) + t[3]); stf(o + 4, t[4] + ldf(o + 4)); stf(o + 8, ldf(o + 8) + t[5]);
            stf(o + 0x0C, t[0] + ldf(o + 0x0C)); stf(o + 0x10, ldf(o + 0x10) + t[1]);
            stf(o + 0x14, ldf(o + 0x14) + t[2]);
            if (mode == 2) wr32(o + 0x18, 0xFFFFFFFFu);
        }
    }
}
/* the 2c gather (sa2v_chunkpkt.c gather()): 24 slot bytes + the 2 cached UV floats per compact vertex */
static void k_gather(u8 *dst, const u8 *va, uint32_t nvtx, const uint16_t *slot, const float *uv) {
#if defined(__ARM_NEON)
    u8 *o = dst;
    for (uint32_t i = 0; i < nvtx; i++, o += 32u) {
        if (i + 8u < nvtx) __builtin_prefetch(va + ((uint32_t)slot[i + 8u] << 5), 0, 1);
        const u8 *sp = va + ((uint32_t)slot[i] << 5);
        vst1q_u32((uint32_t *)(void *)o, vld1q_u32((const uint32_t *)(const void *)sp));
        const uint32x4_t hi = vcombine_u32(vld1_u32((const uint32_t *)(const void *)(sp + 16)),
                                           vld1_u32((const uint32_t *)(const void *)(uv + 2u * i)));
        vst1q_u32((uint32_t *)(void *)(o + 16), hi);
    }
#else
    for (uint32_t i = 0; i < nvtx; i++) {
        uint8_t *o = dst + i * 32u;
        memcpy(o, va + ((uint32_t)slot[i] << 5), 24);
        memcpy(o + 24, uv + 2u * i, 8);
    }
#endif
}
/* neon34: 0x42EF90 shadow weighted skinning kernel (positions only) on the vertex worker */
static void k_ef90(const u8 *g, u8 *ob, uint32_t src, int32_t n, uint32_t mode, int p24, const u8 *m) {
    if (sa2v_nskin_any && sa2v_nskin_ef90(g, ob, src, n, mode, m, NULL, NULL, NULL, p24 ? 0 : 8)) return;
    float t[3], w;
    for (int32_t i = 0; i < n; i++, src += 0x1C) {
        const u8 *v = g + src;
        if (p24) calc_f(m, v, t); else calc_d(m, v, t);
        const uint32_t word = rd32(v + 0x18);
        w = (float)(word >> 16) * (1.0f / 255.0f);
        if (p24 && !(&sa2v_r24x && sa2v_r24x == 3)) for (int k = 0; k < 3; k++) t[k] = mul24(t[k], w);
        else for (int k = 0; k < 3; k++) t[k] = t[k] * w;
        u8 *o = ob + ((word & 0xFFFFu) << 5);
        if (mode == 0) { stf(o, t[0]); stf(o + 4, t[1]); stf(o + 8, t[2]); }
        else if (mode == 1 || mode == 2) { stf(o, ldf(o) + t[0]); stf(o + 4, ldf(o + 4) + t[1]); stf(o + 8, ldf(o + 8) + t[2]); }
    }
}
/* neon35: 0x42E520 shadow unweighted vertex loop (positions only) on the vertex worker (matrix hoisted, bit-exact) */
static void k_e520(const u8 *g, u8 *o, uint32_t src, int32_t n, int p24, const u8 *m) {
#if defined(__ARM_NEON)
    if (__builtin_expect(p24 && n > 0 && &sa2v_r24x && sa2v_r24x >= 1, 1)) {
        /* Wave 24: 4-column NEON AoS shadow position transform (replaces scalar VFP loop; ~4x faster) */
        const float32x4_t r0 = vld1q_f32((const float *)(const void *)(m + 0));
        const float32x4_t r1 = vld1q_f32((const float *)(const void *)(m + 16));
        const float32x4_t r2 = vld1q_f32((const float *)(const void *)(m + 32));
        const float32x4_t z0 = vdupq_n_f32(0.0f);
        const float32x4x2_t t0 = vtrnq_f32(r0, r1), t1 = vtrnq_f32(r2, z0);
        const float32x4_t c0 = vcombine_f32(vget_low_f32(t0.val[0]), vget_low_f32(t1.val[0]));
        const float32x4_t c1 = vcombine_f32(vget_low_f32(t0.val[1]), vget_low_f32(t1.val[1]));
        const float32x4_t c2 = vcombine_f32(vget_high_f32(t0.val[0]), vget_high_f32(t1.val[0]));
        const float32x4_t c3 = vcombine_f32(vget_high_f32(t0.val[1]), vget_high_f32(t1.val[1]));
        const u8 *v = g + src;
        for (int32_t i = 0; i < n; i++, v += 0x18u, o += 0x20u) {
            if (i + 4 < n) __builtin_prefetch(v + 0x60u, 0, 1);
            const float32x4_t v0 = vld1q_f32((const float *)(const void *)v);
            const float32x2_t v0lo = vget_low_f32(v0), v0hi = vget_high_f32(v0);
            const float32x4_t P = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(c3, c0, v0lo, 0), c1, v0lo, 1), c2, v0hi, 0);
            vst1_f32((float *)(void *)o, vget_low_f32(P));
            vst1q_lane_f32((float *)(void *)(o + 8), P, 2);
        }
        return;
    }
#endif
    if (p24) {
        const float m00 = ldf(m + 0x00), m01 = ldf(m + 0x04), m02 = ldf(m + 0x08), m03 = ldf(m + 0x0C);
        const float m10 = ldf(m + 0x10), m11 = ldf(m + 0x14), m12 = ldf(m + 0x18), m13 = ldf(m + 0x1C);
        const float m20 = ldf(m + 0x20), m21 = ldf(m + 0x24), m22 = ldf(m + 0x28), m23 = ldf(m + 0x2C);
        for (int32_t i = 0; i < n; i++, src += 0x18u, o += 0x20u) {
            const u8 *v = g + src;
            const float v0 = ldf(v + 0), v1 = ldf(v + 4), v2 = ldf(v + 8);
            stf(o, m03 + ((m01 * v1 + m00 * v0) + m02 * v2));
            stf(o + 4, m13 + ((m10 * v0 + m11 * v1) + m12 * v2));
            stf(o + 8, m23 + ((m20 * v0 + m21 * v1) + m22 * v2));
        }
    } else {
        const double m00 = ldf(m + 0x00), m01 = ldf(m + 0x04), m02 = ldf(m + 0x08), m03 = ldf(m + 0x0C);
        const double m10 = ldf(m + 0x10), m11 = ldf(m + 0x14), m12 = ldf(m + 0x18), m13 = ldf(m + 0x1C);
        const double m20 = ldf(m + 0x20), m21 = ldf(m + 0x24), m22 = ldf(m + 0x28), m23 = ldf(m + 0x2C);
        for (int32_t i = 0; i < n; i++, src += 0x18u, o += 0x20u) {
            const u8 *v = g + src;
            const double v0 = ldf(v + 0), v1 = ldf(v + 4), v2 = ldf(v + 8);
            const float fx = (float)((m01 * v1 + m00 * v0) + m02 * v2);
            const float fy = (float)((m10 * v0 + m11 * v1) + m12 * v2);
            const float fz = (float)((m20 * v0 + m21 * v1) + m22 * v2);
            stf(o, (float)(m03 + fx)); stf(o + 4, (float)(m13 + fy)); stf(o + 8, (float)(m23 + fz));
        }
    }
}
/* neon37: 24-byte slot gather (0x42F2B0 / 0x42F0B0 cpk_slot kinds 2 & 3) directly into the GXM UP ring */
static void k_gather24(u8 *dst, const u8 *va, uint32_t nvtx, const uint16_t *slot) {
#if defined(__ARM_NEON)
    u8 *o = dst;
    for (uint32_t i = 0; i < nvtx; i++, o += 24u) {
        if (i + 8u < nvtx) __builtin_prefetch(va + ((uint32_t)slot[i + 8u] << 5), 0, 1);
        const u8 *sp = va + ((uint32_t)slot[i] << 5);
        vst1q_u32((uint32_t *)o, vld1q_u32((const uint32_t *)sp));
        vst1_u32((uint32_t *)(o + 16), vld1_u32((const uint32_t *)(sp + 16)));
    }
#else
    for (uint32_t i = 0; i < nvtx; i++) memcpy(dst + i * 24u, va + ((uint32_t)slot[i] << 5), 24);
#endif
}
/* rv1214aa: 24-byte diffuse+UV slot gather (0x42E750 kind 1: pos.xyz NaN-quiet + color[+0x18] + uv) directly into GXM UP ring */
static inline uint32_t vj_x87q(uint32_t u) { return ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) ? (u | 0x00400000u) : u; }
static void k_gather24c(u8 *dst, const u8 *va, uint32_t nvtx, const uint16_t *slot, const float *uv) {
    u8 *o = dst;
#if defined(__ARM_NEON)
    const uint32x4_t vff = vdupq_n_u32(0xFF000000u), vq = vdupq_n_u32(0x00400000u);
    for (uint32_t i = 0; i < nvtx; i++, o += 24u) {
        if (i + 4u < nvtx) __builtin_prefetch(va + ((uint32_t)slot[i + 4u] << 5), 0, 1);
        const u8 *vs = va + ((uint32_t)slot[i] << 5);
        uint32x4_t v = vld1q_u32((const uint32_t *)vs);
        v = vorrq_u32(v, vandq_u32(vcgtq_u32(vshlq_n_u32(v, 1), vff), vq));
        uint32_t c; memcpy(&c, vs + 0x18, 4);
        v = vsetq_lane_u32(c, v, 3);
        vst1q_u32((uint32_t *)o, v);
        vst1_u32((uint32_t *)(o + 16), vld1_u32((const uint32_t *)(uv + 2u * i)));
    }
#else
    for (uint32_t i = 0; i < nvtx; i++, o += 24u) {
        const u8 *vs = va + ((uint32_t)slot[i] << 5);
        uint32_t x = vj_x87q(rd32(vs)), y = vj_x87q(rd32(vs + 4u)), z = vj_x87q(rd32(vs + 8u)), c = rd32(vs + 0x18u);
        wr32(o, x); wr32(o + 4u, y); wr32(o + 8u, z); wr32(o + 12u, c);
        memcpy(o + 16u, uv + 2u * i, 8u);
    }
#endif
}
/* neon34: shadow-pass 12-byte position gather directly into the GXM UP ring */
static void k_sgather(u8 *dst, const u8 *va, uint32_t nvtx, const uint16_t *slot) {
    uint32_t *d = (uint32_t *)(void *)dst;
#if defined(__ARM_NEON)
    for (uint32_t i = 0; i < nvtx; i++, d += 3) {
        if (i + 8u < nvtx) __builtin_prefetch(va + ((uint32_t)slot[i + 8u] << 5), 0, 1);
        const u8 *sp = va + ((uint32_t)slot[i] << 5);
        vst1_u32(d, vld1_u32((const uint32_t *)(const void *)sp));
        d[2] = rd32(sp + 8u);
    }
#else
    for (uint32_t i = 0; i < nvtx; i++) {
        if (i + 4u < nvtx) __builtin_prefetch(va + ((uint32_t)slot[i + 4u] << 5), 0, 1);
        const u8 *sp = va + ((uint32_t)slot[i] << 5);
        d[0] = rd32(sp); d[1] = rd32(sp + 4u); d[2] = rd32(sp + 8u);
        d += 3;
    }
#endif
}

/* Wave 20: 0x42ECD0 (type 0x23 NJD_CV_D8) async worker kernel (eliminates VJ_SYNC steals in AM 0x4d54f0/0x4d4f00) */
static void k_xf23(const u8 *src, u8 *dst, int32_t n, int xform, int p24, const u8 *m) {
#if defined(__ARM_NEON)
    if (__builtin_expect(xform && p24 && n > 0 && &sa2v_r24x && sa2v_r24x >= 1, 1)) {
        const float32x4_t r0 = vld1q_f32((const float *)(const void *)(m + 0));
        const float32x4_t r1 = vld1q_f32((const float *)(const void *)(m + 16));
        const float32x4_t r2 = vld1q_f32((const float *)(const void *)(m + 32));
        const float32x4_t z0 = vdupq_n_f32(0.0f);
        const float32x4x2_t t0 = vtrnq_f32(r0, r1), t1 = vtrnq_f32(r2, z0);
        const float32x4_t c0 = vcombine_f32(vget_low_f32(t0.val[0]), vget_low_f32(t1.val[0]));
        const float32x4_t c1 = vcombine_f32(vget_low_f32(t0.val[1]), vget_low_f32(t1.val[1]));
        const float32x4_t c2 = vcombine_f32(vget_high_f32(t0.val[0]), vget_high_f32(t1.val[0]));
        const float32x4_t c3 = vcombine_f32(vget_high_f32(t0.val[1]), vget_high_f32(t1.val[1]));
        for (int32_t i = 0; i < n; i++, src += 0x10, dst += 0x20) {
            const float32x4_t res = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(c3, c0, ldf(src)), c1, ldf(src + 4)), c2, ldf(src + 8));
            float p[4]; vst1q_f32(p, res);
            stf(dst, p[0]); stf(dst + 4, p[1]); stf(dst + 8, p[2]);
            wr32(dst + 0x18, rd32(src + 0x0C));
        }
        return;
    }
#endif
    for (int32_t i = 0; i < n; i++, src += 0x10, dst += 0x20) {
        if (xform) {
            float p[3];
            if (p24) calc_f(m, src, p); else calc_d(m, src, p);
            stf(dst, p[0]); stf(dst + 4, p[1]); stf(dst + 8, p[2]);
        } else {
            wr32(dst, rd32(src)); wr32(dst + 4, rd32(src + 4)); wr32(dst + 8, rd32(src + 8));
        }
        wr32(dst + 0x18, rd32(src + 0x0C));
    }
}

/* ============================================================================ the queue */
enum { OP_XF29 = 1, OP_XF2C, OP_GATHER, OP_AUX, OP_CP29, OP_CP2C, OP_EF90, OP_SGATHER, OP_E520, OP_GATHER24, OP_GATHER24C, OP_XF23, OP_MORPH_XF, OP_MORPH_LINK_XF };   /* OP_CP*: vtx_clip copy modes */   /* OP_AUX: another module's job (sa2v_vj_aux_post) */
typedef struct {
    uint32_t kind, n, dst, src, mode, p24, shadow, pad;
    uint32_t m[12];                       /* matrix snapshot (V4); OP_CP2C: the six initial temporaries (frame cells) */
    u8 *gdst; const uint16_t *slot; const float *uv; const u8 *sd; u8 *gm; uint32_t varr;   /* gm: guest memory base */
    uint8_t pad2[128 - 32 - 48 - 5 * sizeof(void *) - 4];
} vj_op;
_Static_assert(sizeof(vj_op) == 128, "one op per two cache lines");
#define NOPS 256u

#define LD(p)  __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define ST(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)
#define XCHG(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define FENCE() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define ADD(p, v) __atomic_fetch_add((p), (v), __ATOMIC_RELAXED)
static inline void relax(void) {
#if defined(__arm__) || defined(__aarch64__)
    __asm__ volatile("yield" ::: "memory");
#elif defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("pause" ::: "memory");
#endif
}

static vj_op q[NOPS] __attribute__((aligned(64)));
static struct {
    volatile uint32_t head;  uint8_t pad0[60];     /* ops posted (release, by main) */
    volatile uint32_t done;  uint8_t pad1[60];     /* ops finished (release, by the worker) */
    volatile uint32_t sleeping, quit, alive; uint8_t pad2[52];
} Q __attribute__((aligned(64)));
static sa2v_plat_sem q_wsem, q_started;
/* ---- worker pool (run.cfg vtx_pool=, 2026-11-15): see the comment above pool_loop */
static sa2v_plat_sem qb_wsem, qb_started;
static volatile uint32_t Qb_sleeping, Qb_alive, B_on;
static volatile int wb_core_ok;
static int b_up;                                   /* main only: the second worker was started and its exit has not been joined yet */
static int s_pool;                                 /* 0 = original single FIFO worker; >= 1 = dependency scheduler */
typedef struct { uint32_t wlo, whi, rlo, rhi; } vj_rg;   /* guest address ranges an op writes / reads (its snapshot and its own output buffer excluded) */
static vj_rg rg[NOPS];
static inline vj_rg rg_get(uint32_t k) { const vj_rg *r = &rg[k % NOPS];
    return (vj_rg){ __atomic_load_n(&r->wlo, __ATOMIC_RELAXED), __atomic_load_n(&r->whi, __ATOMIC_RELAXED), __atomic_load_n(&r->rlo, __ATOMIC_RELAXED), __atomic_load_n(&r->rhi, __ATOMIC_RELAXED) }; }
static inline void rg_put(uint32_t k, uint32_t a, uint32_t b, uint32_t c, uint32_t d) { vj_rg *r = &rg[k % NOPS];
    __atomic_store_n(&r->wlo, a, __ATOMIC_RELAXED); __atomic_store_n(&r->whi, b, __ATOMIC_RELAXED); __atomic_store_n(&r->rlo, c, __ATOMIC_RELAXED); __atomic_store_n(&r->rhi, d, __ATOMIC_RELAXED); }                             /* main writes slot k % NOPS before publishing op k; workers read after the head acquire */
static uint32_t fin[NOPS];                         /* fin[k % NOPS] == k + 1: op k is finished (out of order allowed; Q.done = the finished prefix) */
static struct __attribute__((aligned(64))) { volatile uint64_t jobs, busy_us, spin_us, blocked, sleeps; } PS[2];   /* one 64-byte block per worker: both bump their own entry every job (audit item 3: PS[1].jobs shared a cache line with PS[0]) */
#define NWAIT 4
static struct __attribute__((aligned(64))) { volatile uint32_t claim, on, want; sa2v_plat_sem sem; } W[NWAIT];   /* one line per waiter slot (main and helpers claim different slots) */
static uint32_t p_head;                            /* main's copy of head */
static u8 *G;                                      /* guest memory base (set at the first post) */
static sa2v_vj_cfg C;
static volatile uint64_t s_idle_slept_us;
void sa2v_vj_set_spin(uint32_t polls) { C.spin = polls; }   /* live: the worker reads it at every idle episode */
static int s_mode;                                 /* 0 off, 1 on, 2 verify (hooks installed) */
static volatile int w_core_ok;                     /* worker: 1 pinned and running on its core, -1 refused */
sa2v_vj_stats sa2v_vj_stats_g;
#define S sa2v_vj_stats_g

static inline int done_ge(uint32_t t) { return (int32_t)(LD(&Q.done) - t) >= 0; }

/* shadow vertex array (verify mode only): guest addresses [sh_base, sh_base + sh_size) map to sh */
#define SH_CAP (4u << 20)
static u8 *sh; static uint32_t sh_base, sh_size;
static inline u8 *arr(const vj_op *o, uint32_t a) { return o->shadow ? sh + (a - sh_base) : o->gm + a; }

#if !defined(__vita__) && !defined(__arm__)
#include <time.h>
uint64_t sa2v_vj_kind_ns[4];    /* host research: worker ns per op kind (SA2V_VTXJOB_KTIME=1) */
static int k_time = -1;
#endif
static void run_op(vj_op *o);
static void (*aux_fn[NOPS])(void *);              /* OP_AUX: the function of op slot i (its argument is o->sd) */
typedef struct {
    uint32_t pa, pb, na, nb;
    float w1, t, w0, t2;
} vj_morph;
static vj_morph morph_p[NOPS];
typedef struct {
    uint32_t pa1, pb1, pa2, pb2, na1, nb1, na2, nb2;
    float kpa1, kpb1, kpa2, kpb2, ksp;
    float kna1, knb1, kna2, knb2, ksn;
    uint8_t flags; /* bit0=a1, bit1=a6, bit2=na1, bit3=na2 */
} vj_morph_link;
static vj_morph_link morph_lp[NOPS];
static void run(vj_op *o) {
#if !defined(__vita__) && !defined(__arm__)
    if (__atomic_load_n(&k_time, __ATOMIC_RELAXED) < 0) { const char *e = getenv("SA2V_VTXJOB_KTIME"); __atomic_store_n(&k_time, e ? atoi(e) : 0, __ATOMIC_RELAXED); }
    if (__atomic_load_n(&k_time, __ATOMIC_RELAXED) == 1) { const uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW); run_op(o);
                  __atomic_fetch_add(&sa2v_vj_kind_ns[o->kind & 3u], clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0, __ATOMIC_RELAXED); return; }
#endif
    run_op(o);
}
#if !defined(__vita__) && !defined(__arm__)
static void mutate(vj_op *o) {          /* host mutant: one bit of the op's first written slot */
    if (__atomic_load_n(&cp_mutant, __ATOMIC_RELAXED) < 0) { const char *e = getenv("SA2V_VTXCLIP_MUTANT"); __atomic_store_n(&cp_mutant, e ? atoi(e) : 0, __ATOMIC_RELAXED); }   /* (two pool workers may race here: relaxed atomics) */
    if (__atomic_load_n(&cp_mutant, __ATOMIC_RELAXED) == 1 && (o->kind == OP_CP29 || o->kind == OP_CP2C) && o->n > 7u) { u8 *p = arr(o, o->dst) + 4; wr32(p, rd32(p) ^ 0x100u); }
}
#define MUTATE(o) mutate(o)
#else
#define MUTATE(o) ((void)0)
#endif
int sa2v_vtx_nocopy;   /* neon33: 0 off, 1 zero-copy o->sd = g + src for XF29/XF2C (HeapFree/ReadFile syncs), 2 verify (compare snap vs live g + src on worker) */
int sa2v_shd_job;      /* neon34: 1 = defer 0x42EF90 shadow skinning + NCX shadow gather to vtx_jobs worker */
static uint32_t s_nc_ops, s_nc_vok, s_nc_vbad, s_ef90_ops, s_sg_ops;
/* Wave 30A: fused Core 1 shape-morph + transform kernel (eliminates Core 0 0x783A30 + 21-23 MB VTXJOB snapshots on Rouge) */
static inline uint32_t vj_bswap32(uint32_t v) { return __builtin_bswap32(v); }
static inline float vj_ldf_be(const u8 *p, int be) {
    uint32_t u = rd32(p);
    if (be) u = vj_bswap32(u);
    float f; memcpy(&f, &u, 4); return f;
}
static inline float vj_morph_keys8(const u8 *g, uint32_t keys, uint32_t n, float t, uint32_t *plo, uint32_t *phi, int p24) {
    uint32_t lo = 0, hi = n;
    if (n > 1u) {
        uint32_t ti;
        if (t > -1.0f && t < 4294967296.0f) ti = t > 0.0f ? (uint32_t)t : 0u;
        else ti = (t >= -0x1p63f && t < 0x1p63f) ? (uint32_t)(uint64_t)(int64_t)t : 0u;
        do {
            const uint32_t mid = (hi + lo) >> 1;
            if (ti >= rd32(g + (uint32_t)(keys + mid * 8u))) lo = mid; else hi = mid;
        } while (hi - lo > 1u);
    }
    *plo = keys + lo * 8u;
    *phi = lo < n - 1u ? keys + (lo + 1u) * 8u : keys;
    const uint32_t key0 = rd32(g + *plo), span = rd32(g + *phi) - key0;
    if (__builtin_expect((int32_t)key0 >= 0 && (int32_t)span > 0 && key0 < 0x1000000u, 1))
        return span == 1u ? (t - (float)(int32_t)key0) : ((t - (float)(int32_t)key0) / (float)(int32_t)span);
    double k = (double)(int32_t)key0;
    if ((int32_t)key0 < 0) k = p24 ? (double)(float)(k + (double)ldf(g + 0x00904DF8u)) : (k + (double)ldf(g + 0x00904DF8u));
    const double d = p24 ? (double)(float)((double)t - k) : ((double)t - k);
    if ((int32_t)span > 0) return (float)(p24 ? (double)(float)(d / (double)(int32_t)span) : (d / (double)(int32_t)span));
    return (float)d;
}
static void k_morph_xf(const vj_op *o, const vj_morph *mp) {
    const u8 *g = o->gm, *m = (const u8 *)o->m;
    u8 *ob = arr(o, o->dst);
    const uint32_t m2c = o->mode & 3u;
    const int shd   = (o->mode >> 2) & 1;
    const int a7    = (o->mode >> 3) & 1;
    const int has_p = (o->mode >> 4) & 1;
    const int has_n = (o->mode >> 5) & 1;
    const int p24   = (int)o->p24;
    const int32_t n = (int32_t)o->n;
    const uint32_t sstride = (m2c == 3u) ? 0x18u : 0x1Cu;
    const float w1 = mp->w1, t = mp->t, w0 = mp->w0, t2 = mp->t2;
    const u8 *sv = g + o->src;
    const u8 *pa = g + mp->pa, *pb = g + mp->pb;
    const u8 *na = g + mp->na, *nb = g + mp->nb;
#if defined(__ARM_NEON)
    if (__builtin_expect(p24 && n > 0 && &sa2v_r24x && sa2v_r24x >= 1, 1)) {
        const float32x4_t r0 = vld1q_f32((const float *)(const void *)(m + 0));
        const float32x4_t r1 = vld1q_f32((const float *)(const void *)(m + 16));
        const float32x4_t r2 = vld1q_f32((const float *)(const void *)(m + 32));
        const float32x4_t z0 = vdupq_n_f32(0.0f);
        const float32x4x2_t t0 = vtrnq_f32(r0, r1), t1 = vtrnq_f32(r2, z0);
        const float32x4_t c0 = vcombine_f32(vget_low_f32(t0.val[0]), vget_low_f32(t1.val[0]));
        const float32x4_t c1 = vcombine_f32(vget_low_f32(t0.val[1]), vget_low_f32(t1.val[1]));
        const float32x4_t c2 = vcombine_f32(vget_high_f32(t0.val[0]), vget_high_f32(t1.val[0]));
        const float32x4_t c3 = vcombine_f32(vget_high_f32(t0.val[1]), vget_high_f32(t1.val[1]));
        for (int32_t i = 0; i < n; i++, sv += sstride, pa += 12, pb += 12, na += 12, nb += 12) {
            float px, py, pz;
            if (has_p) {
                px = vj_ldf_be(pa + 0, a7) * w1 + vj_ldf_be(pb + 0, a7) * t;
                py = vj_ldf_be(pa + 4, a7) * w1 + vj_ldf_be(pb + 4, a7) * t;
                pz = vj_ldf_be(pa + 8, a7) * w1 + vj_ldf_be(pb + 8, a7) * t;
            } else {
                px = ldf(sv + 0); py = ldf(sv + 4); pz = ldf(sv + 8);
            }
            float32x4_t P = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(c3, c0, px), c1, py), c2, pz);
            if (m2c == 3u) {
                u8 *dst = ob + ((uint32_t)i << 5);
                if (shd) {
                    vst1_f32((float *)(void *)dst, vget_low_f32(P));
                    vst1q_lane_f32((float *)(void *)(dst + 8), P, 2);
                } else {
                    float nx, ny, nz;
                    if (has_n) {
                        nx = vj_ldf_be(na + 0, a7) * w0 + vj_ldf_be(nb + 0, a7) * t2;
                        ny = vj_ldf_be(na + 4, a7) * w0 + vj_ldf_be(nb + 4, a7) * t2;
                        nz = vj_ldf_be(na + 8, a7) * w0 + vj_ldf_be(nb + 8, a7) * t2;
                    } else {
                        nx = ldf(sv + 12); ny = ldf(sv + 16); nz = ldf(sv + 20);
                    }
                    const float32x4_t N = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(c0, nx), c1, ny), c2, nz);
                    const float32x2_t p_hi = vtrn_f32(vget_high_f32(P), vget_low_f32(N)).val[0];
                    vst1q_f32((float *)(void *)dst, vcombine_f32(vget_low_f32(P), p_hi));
                    vst1_f32((float *)(void *)(dst + 16), vext_f32(vget_low_f32(N), vget_high_f32(N), 1));
                    wr32(dst + 0x18u, 0xFFFFFFFFu);
                }
            } else {
                const uint32_t word = rd32(sv + 0x18u);
                const float w = (float)(word >> 16) * (1.0f / 255.0f);
                u8 *dst = ob + ((word & 0xFFFFu) << 5);
                P = vmulq_n_f32(P, w);
                if (shd) {
                    float po[4]; vst1q_f32(po, P);
                    if (m2c == 0u) { stf(dst, po[0]); stf(dst + 4, po[1]); stf(dst + 8, po[2]); }
                    else           { stf(dst, ldf(dst) + po[0]); stf(dst + 4, ldf(dst + 4) + po[1]); stf(dst + 8, ldf(dst + 8) + po[2]); }
                } else {
                    float nx, ny, nz;
                    if (has_n) {
                        nx = vj_ldf_be(na + 0, a7) * w0 + vj_ldf_be(nb + 0, a7) * t2;
                        ny = vj_ldf_be(na + 4, a7) * w0 + vj_ldf_be(nb + 4, a7) * t2;
                        nz = vj_ldf_be(na + 8, a7) * w0 + vj_ldf_be(nb + 8, a7) * t2;
                    } else {
                        nx = ldf(sv + 12); ny = ldf(sv + 16); nz = ldf(sv + 20);
                    }
                    const float32x4_t N = vmulq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(c0, nx), c1, ny), c2, nz), w);
                    const float32x2_t p_hi = vtrn_f32(vget_high_f32(P), vget_low_f32(N)).val[0];
                    float32x4_t pn = vcombine_f32(vget_low_f32(P), p_hi);
                    float32x2_t nyz = vext_f32(vget_low_f32(N), vget_high_f32(N), 1);
                    if (m2c != 0u) {
                        pn  = vaddq_f32(vld1q_f32((const float *)(const void *)dst), pn);
                        nyz = vadd_f32(vld1_f32((const float *)(const void *)(dst + 16)), nyz);
                    }
                    vst1q_f32((float *)(void *)dst, pn);
                    vst1_f32((float *)(void *)(dst + 16), nyz);
                    if (m2c == 2u) wr32(dst + 0x18u, 0xFFFFFFFFu);
                }
            }
        }
        return;
    }
#endif
    for (int32_t i = 0; i < n; i++, sv += sstride, pa += 12, pb += 12, na += 12, nb += 12) {
        float vp[3], vn[3], tp[3], tn[3];
        if (has_p) { for (int k = 0; k < 3; k++) vp[k] = vj_ldf_be(pa + 4 * k, a7) * w1 + vj_ldf_be(pb + 4 * k, a7) * t; }
        else       { for (int k = 0; k < 3; k++) vp[k] = ldf(sv + 4 * k); }
        if (p24) calc_f(m, (const u8 *)vp, tp); else calc_d(m, (const u8 *)vp, tp);
        if (!shd) {
            if (has_n) { for (int k = 0; k < 3; k++) vn[k] = vj_ldf_be(na + 4 * k, a7) * w0 + vj_ldf_be(nb + 4 * k, a7) * t2; }
            else       { for (int k = 0; k < 3; k++) vn[k] = ldf(sv + 12 + 4 * k); }
            if (p24) norm_f(m, (const u8 *)vn, tn); else norm_d(m, (const u8 *)vn, tn);
        }
        if (m2c == 3u) {
            u8 *dst = ob + ((uint32_t)i << 5);
            stf(dst, tp[0]); stf(dst + 4, tp[1]); stf(dst + 8, tp[2]);
            if (!shd) { stf(dst + 0x0C, tn[0]); stf(dst + 0x10, tn[1]); stf(dst + 0x14, tn[2]); wr32(dst + 0x18, 0xFFFFFFFFu); }
        } else {
            const uint32_t word = rd32(sv + 0x18u);
            const float w = (float)(word >> 16) * (1.0f / 255.0f);
            for (int k = 0; k < 3; k++) tp[k] = (p24 && !(&sa2v_r24x && sa2v_r24x == 3)) ? mul24(tp[k], w) : (tp[k] * w);
            if (!shd) for (int k = 0; k < 3; k++) tn[k] = (p24 && !(&sa2v_r24x && sa2v_r24x == 3)) ? mul24(tn[k], w) : (tn[k] * w);
            u8 *dst = ob + ((word & 0xFFFFu) << 5);
            if (m2c == 0u) {
                stf(dst, tp[0]); stf(dst + 4, tp[1]); stf(dst + 8, tp[2]);
                if (!shd) { stf(dst + 0x0C, tn[0]); stf(dst + 0x10, tn[1]); stf(dst + 0x14, tn[2]); }
            } else {
                stf(dst, ldf(dst) + tp[0]); stf(dst + 4, ldf(dst + 4) + tp[1]); stf(dst + 8, ldf(dst + 8) + tp[2]);
                if (!shd) {
                    stf(dst + 0x0C, ldf(dst + 0x0C) + tn[0]); stf(dst + 0x10, ldf(dst + 0x10) + tn[1]); stf(dst + 0x14, ldf(dst + 0x14) + tn[2]);
                    if (m2c == 2u) wr32(dst + 0x18, 0xFFFFFFFFu);
                }
            }
        }
    }
}
/* Wave 34B: fused Core 1 shape-link 4-way morph blend + 3x4 transform (eliminates Core 0 sub_785820 + sa2v_vj_wr_range stalls) */
static void k_morph_link_xf(const vj_op *o, const vj_morph_link *mp) {
    const u8 *g = o->gm, *m = (const u8 *)o->m;
    u8 *ob = arr(o, o->dst);
    const uint32_t m2c = o->mode & 3u;
    const int shd   = (o->mode >> 2) & 1;
    const int bswap = (o->mode >> 3) & 1;
    const int has_p1 = mp->flags & 1u, has_p2 = (mp->flags >> 1) & 1u;
    const int has_n1 = (mp->flags >> 2) & 1u, has_n2 = (mp->flags >> 3) & 1u;
    const int p24   = (int)o->p24;
    const int32_t n = (int32_t)o->n;
    const uint32_t sstride = (m2c == 3u) ? 0x18u : 0x1Cu;
    const float kpa1 = mp->kpa1, kpb1 = mp->kpb1, kpa2 = mp->kpa2, kpb2 = mp->kpb2, ksp = mp->ksp;
    const float kna1 = mp->kna1, knb1 = mp->knb1, kna2 = mp->kna2, knb2 = mp->knb2, ksn = mp->ksn;
    const u8 *sv  = g + o->src;
    const u8 *pa1 = g + mp->pa1, *pb1 = g + mp->pb1, *pa2 = g + mp->pa2, *pb2 = g + mp->pb2;
    const u8 *na1 = g + mp->na1, *nb1 = g + mp->nb1, *na2 = g + mp->na2, *nb2 = g + mp->nb2;
#if defined(__ARM_NEON)
    if (__builtin_expect(p24 && n > 0 && &sa2v_r24x && sa2v_r24x >= 1, 1)) {
        const float32x4_t r0 = vld1q_f32((const float *)(const void *)(m + 0));
        const float32x4_t r1 = vld1q_f32((const float *)(const void *)(m + 16));
        const float32x4_t r2 = vld1q_f32((const float *)(const void *)(m + 32));
        const float32x4_t z0 = vdupq_n_f32(0.0f);
        const float32x4x2_t t0 = vtrnq_f32(r0, r1), t1 = vtrnq_f32(r2, z0);
        const float32x4_t c0 = vcombine_f32(vget_low_f32(t0.val[0]), vget_low_f32(t1.val[0]));
        const float32x4_t c1 = vcombine_f32(vget_low_f32(t0.val[1]), vget_low_f32(t1.val[1]));
        const float32x4_t c2 = vcombine_f32(vget_high_f32(t0.val[0]), vget_high_f32(t1.val[0]));
        const float32x4_t c3 = vcombine_f32(vget_high_f32(t0.val[1]), vget_high_f32(t1.val[1]));
        for (int32_t i = 0; i < n; i++, sv += sstride, pa1 += 12, pb1 += 12, pa2 += 12, pb2 += 12, na1 += 12, nb1 += 12, na2 += 12, nb2 += 12) {
            float px = 0.0f, py = 0.0f, pz = 0.0f;
            if (has_p1) {
                px += vj_ldf_be(pa1 + 0, bswap) * kpa1 + vj_ldf_be(pb1 + 0, bswap) * kpb1;
                py += vj_ldf_be(pa1 + 4, bswap) * kpa1 + vj_ldf_be(pb1 + 4, bswap) * kpb1;
                pz += vj_ldf_be(pa1 + 8, bswap) * kpa1 + vj_ldf_be(pb1 + 8, bswap) * kpb1;
            }
            if (has_p2) {
                px += vj_ldf_be(pa2 + 0, bswap) * kpa2 + vj_ldf_be(pb2 + 0, bswap) * kpb2;
                py += vj_ldf_be(pa2 + 4, bswap) * kpa2 + vj_ldf_be(pb2 + 4, bswap) * kpb2;
                pz += vj_ldf_be(pa2 + 8, bswap) * kpa2 + vj_ldf_be(pb2 + 8, bswap) * kpb2;
            }
            if (ksp != 0.0f) {
                px += ldf(sv + 0) * ksp; py += ldf(sv + 4) * ksp; pz += ldf(sv + 8) * ksp;
            }
            float32x4_t P = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(c3, c0, px), c1, py), c2, pz);
            if (m2c == 3u) {
                u8 *dst = ob + ((uint32_t)i << 5);
                if (shd) {
                    vst1_f32((float *)(void *)dst, vget_low_f32(P));
                    vst1q_lane_f32((float *)(void *)(dst + 8), P, 2);
                } else {
                    float nx = 0.0f, ny = 0.0f, nz = 0.0f;
                    if (has_n1) {
                        nx += vj_ldf_be(na1 + 0, bswap) * kna1 + vj_ldf_be(nb1 + 0, bswap) * knb1;
                        ny += vj_ldf_be(na1 + 4, bswap) * kna1 + vj_ldf_be(nb1 + 4, bswap) * knb1;
                        nz += vj_ldf_be(na1 + 8, bswap) * kna1 + vj_ldf_be(nb1 + 8, bswap) * knb1;
                    }
                    if (has_n2) {
                        nx += vj_ldf_be(na2 + 0, bswap) * kna2 + vj_ldf_be(nb2 + 0, bswap) * knb2;
                        ny += vj_ldf_be(na2 + 4, bswap) * kna2 + vj_ldf_be(nb2 + 4, bswap) * knb2;
                        nz += vj_ldf_be(na2 + 8, bswap) * kna2 + vj_ldf_be(nb2 + 8, bswap) * knb2;
                    }
                    if (ksn != 0.0f) {
                        nx += ldf(sv + 12) * ksn; ny += ldf(sv + 16) * ksn; nz += ldf(sv + 20) * ksn;
                    }
                    const float32x4_t N = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(c0, nx), c1, ny), c2, nz);
                    const float32x2_t p_hi = vtrn_f32(vget_high_f32(P), vget_low_f32(N)).val[0];
                    vst1q_f32((float *)(void *)dst, vcombine_f32(vget_low_f32(P), p_hi));
                    vst1_f32((float *)(void *)(dst + 16), vext_f32(vget_low_f32(N), vget_high_f32(N), 1));
                    wr32(dst + 0x18u, 0xFFFFFFFFu);
                }
            } else {
                const uint32_t word = rd32(sv + 0x18u);
                const float w = (float)(word >> 16) * (1.0f / 255.0f);
                u8 *dst = ob + ((word & 0xFFFFu) << 5);
                P = vmulq_n_f32(P, w);
                if (shd) {
                    float po[4]; vst1q_f32(po, P);
                    if (m2c == 0u) { stf(dst, po[0]); stf(dst + 4, po[1]); stf(dst + 8, po[2]); }
                    else           { stf(dst, ldf(dst) + po[0]); stf(dst + 4, ldf(dst + 4) + po[1]); stf(dst + 8, ldf(dst + 8) + po[2]); }
                } else {
                    float nx = 0.0f, ny = 0.0f, nz = 0.0f;
                    if (has_n1) {
                        nx += vj_ldf_be(na1 + 0, bswap) * kna1 + vj_ldf_be(nb1 + 0, bswap) * knb1;
                        ny += vj_ldf_be(na1 + 4, bswap) * kna1 + vj_ldf_be(nb1 + 4, bswap) * knb1;
                        nz += vj_ldf_be(na1 + 8, bswap) * kna1 + vj_ldf_be(nb1 + 8, bswap) * knb1;
                    }
                    if (has_n2) {
                        nx += vj_ldf_be(na2 + 0, bswap) * kna2 + vj_ldf_be(nb2 + 0, bswap) * knb2;
                        ny += vj_ldf_be(na2 + 4, bswap) * kna2 + vj_ldf_be(nb2 + 4, bswap) * knb2;
                        nz += vj_ldf_be(na2 + 8, bswap) * kna2 + vj_ldf_be(nb2 + 8, bswap) * knb2;
                    }
                    if (ksn != 0.0f) {
                        nx += ldf(sv + 12) * ksn; ny += ldf(sv + 16) * ksn; nz += ldf(sv + 20) * ksn;
                    }
                    const float32x4_t N = vmulq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(c0, nx), c1, ny), c2, nz), w);
                    const float32x2_t p_hi = vtrn_f32(vget_high_f32(P), vget_low_f32(N)).val[0];
                    float32x4_t pn = vcombine_f32(vget_low_f32(P), p_hi);
                    float32x2_t nyz = vext_f32(vget_low_f32(N), vget_high_f32(N), 1);
                    if (m2c != 0u) {
                        pn  = vaddq_f32(vld1q_f32((const float *)(const void *)dst), pn);
                        nyz = vadd_f32(vld1_f32((const float *)(const void *)(dst + 16)), nyz);
                    }
                    vst1q_f32((float *)(void *)dst, pn);
                    vst1_f32((float *)(void *)(dst + 16), nyz);
                    if (m2c == 2u) wr32(dst + 0x18u, 0xFFFFFFFFu);
                }
            }
        }
        return;
    }
#endif
    for (int32_t i = 0; i < n; i++, sv += sstride, pa1 += 12, pb1 += 12, pa2 += 12, pb2 += 12, na1 += 12, nb1 += 12, na2 += 12, nb2 += 12) {
        float vp[3] = {0.0f, 0.0f, 0.0f}, vn[3] = {0.0f, 0.0f, 0.0f}, tp[3], tn[3];
        for (int k = 0; k < 3; k++) {
            float v = 0.0f;
            if (has_p1) v += vj_ldf_be(pa1 + 4 * k, bswap) * kpa1 + vj_ldf_be(pb1 + 4 * k, bswap) * kpb1;
            if (has_p2) v += vj_ldf_be(pa2 + 4 * k, bswap) * kpa2 + vj_ldf_be(pb2 + 4 * k, bswap) * kpb2;
            if (ksp != 0.0f) v += ldf(sv + 4 * k) * ksp;
            vp[k] = v;
        }
        if (p24) calc_f(m, (const u8 *)vp, tp); else calc_d(m, (const u8 *)vp, tp);
        if (!shd) {
            for (int k = 0; k < 3; k++) {
                float v = 0.0f;
                if (has_n1) v += vj_ldf_be(na1 + 4 * k, bswap) * kna1 + vj_ldf_be(nb1 + 4 * k, bswap) * knb1;
                if (has_n2) v += vj_ldf_be(na2 + 4 * k, bswap) * kna2 + vj_ldf_be(nb2 + 4 * k, bswap) * knb2;
                if (ksn != 0.0f) v += ldf(sv + 12 + 4 * k) * ksn;
                vn[k] = v;
            }
            if (p24) norm_f(m, (const u8 *)vn, tn); else norm_d(m, (const u8 *)vn, tn);
        }
        if (m2c == 3u) {
            u8 *dst = ob + ((uint32_t)i << 5);
            stf(dst, tp[0]); stf(dst + 4, tp[1]); stf(dst + 8, tp[2]);
            if (!shd) { stf(dst + 0x0C, tn[0]); stf(dst + 0x10, tn[1]); stf(dst + 0x14, tn[2]); wr32(dst + 0x18, 0xFFFFFFFFu); }
        } else {
            const uint32_t word = rd32(sv + 0x18u);
            const float w = (float)(word >> 16) * (1.0f / 255.0f);
            for (int k = 0; k < 3; k++) tp[k] = (p24 && !(&sa2v_r24x && sa2v_r24x == 3)) ? mul24(tp[k], w) : (tp[k] * w);
            if (!shd) for (int k = 0; k < 3; k++) tn[k] = (p24 && !(&sa2v_r24x && sa2v_r24x == 3)) ? mul24(tn[k], w) : (tn[k] * w);
            u8 *dst = ob + ((word & 0xFFFFu) << 5);
            if (m2c == 0u) {
                stf(dst, tp[0]); stf(dst + 4, tp[1]); stf(dst + 8, tp[2]);
                if (!shd) { stf(dst + 0x0C, tn[0]); stf(dst + 0x10, tn[1]); stf(dst + 0x14, tn[2]); }
            } else {
                stf(dst, ldf(dst) + tp[0]); stf(dst + 4, ldf(dst + 4) + tp[1]); stf(dst + 8, ldf(dst + 8) + tp[2]);
                if (!shd) {
                    stf(dst + 0x0C, ldf(dst + 0x0C) + tn[0]); stf(dst + 0x10, ldf(dst + 0x10) + tn[1]); stf(dst + 0x14, ldf(dst + 0x14) + tn[2]);
                    if (m2c == 2u) wr32(dst + 0x18, 0xFFFFFFFFu);
                }
            }
        }
    }
}
static void run_op(vj_op *o) {
    const u8 *m = (const u8 *)o->m;
    if (__builtin_expect(sa2v_vtx_nocopy == 2, 0)) {
        if (o->kind == OP_XF29) {
            if (memcmp(o->sd, o->gm + o->src, o->n * 0x18u) == 0) ADD(&s_nc_vok, 1u); else ADD(&s_nc_vbad, 1u);
        } else if (o->kind == OP_XF2C) {
            if (memcmp(o->sd, o->gm + o->src, o->n * 0x1Cu) == 0) ADD(&s_nc_vok, 1u); else ADD(&s_nc_vbad, 1u);
        }
    }
    switch (o->kind) {
    case OP_XF29: k_xf29(o->sd, arr(o, o->dst), 0, (int32_t)o->n, (int)o->p24, m); break;   /* source: the snapshot */
    case OP_XF2C: k_xf2c(o->sd, arr(o, o->dst), 0, (int32_t)o->n, o->mode, (int)o->p24, m); break;
    case OP_GATHER: k_gather(o->gdst, arr(o, o->varr), o->n, o->slot, o->uv); break;
    case OP_AUX: aux_fn[(uint32_t)(o - q)]((void *)o->sd); break;
    case OP_CP29: k_cp29(o->sd, arr(o, o->dst), (int32_t)o->n); break;
    case OP_CP2C: k_cp2c(o->sd, arr(o, o->dst), (int32_t)o->n, o->mode, (int)o->p24, (const float *)o->m); break;
    case OP_EF90: k_ef90(o->sd, arr(o, o->dst), 0, (int32_t)o->n, o->mode, (int)o->p24, m); break;
    case OP_SGATHER: k_sgather(o->gdst, arr(o, o->varr), o->n, o->slot); break;
    case OP_E520: k_e520(o->sd, arr(o, o->dst), 0, (int32_t)o->n, (int)o->p24, m); break;
    case OP_XF23: k_xf23(o->sd, arr(o, o->dst), (int32_t)o->n, (int)o->mode, (int)o->p24, m); break;
    case OP_GATHER24: k_gather24(o->gdst, arr(o, o->varr), o->n, o->slot); break;
    case OP_GATHER24C: k_gather24c(o->gdst, arr(o, o->varr), o->n, o->slot, o->uv); break;
    case OP_MORPH_XF: k_morph_xf(o, &morph_p[(uint32_t)(o - q)]); break;
    case OP_MORPH_LINK_XF: k_morph_link_xf(o, &morph_lp[(uint32_t)(o - q)]); break;
    default: break;
    }
    MUTATE(o);
}
/* ---- vtx_steal (chunk-pipe 2026-11-06; run.cfg vtx_steal=0/1/2): main may run the HEAD op itself when it would otherwise block on it. Every op is claimed before
 * it runs: q_cl[k % NOPS] holds ticket + 1 of the last claimed op in that slot, a claim is one CAS; whoever claims the op at the head runs it and advances Q.done by
 * one with a CAS (only the claimer of op d moves done from d to d + 1). The worker that finds the head op claimed by main waits for done to move. FIFO order is
 * kept because only the op at done is ever run, so the vertex array sees the same sequence of writes. Only XF29 / XF2C / CP29 / CP2C ops are stolen (pure functions
 * of their snapshot, the matrix snapshot and the slots). */
int sa2v_vtx_steal;     /* 0 off, 1 on, 2 verify (a shadow run of the last op on scratch slots, compared with the worker's result), 3 = 1 + gathers, no vertex cap (sync_wait) */
static uint32_t q_cl[NOPS];
static inline int claim_op(uint32_t d) {
    uint32_t old = LD(&q_cl[d % NOPS]);
    if ((int32_t)(old - (d + 1u)) >= 0) return 0;      /* claimed by someone (or by a LATER op that reuses this slot: a stale d must never take the claim back) */
    return __atomic_compare_exchange_n(&q_cl[d % NOPS], &old, d + 1u, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
/* an op is finished when fin[] says so; Q.done is the longest finished prefix (every consumer waits on Q.done, so "done >= t" still means all ops below t are done,
 * as in the single-FIFO design). Whoever finishes an op advances done as far as the finished flags allow (seq_cst store, then load: the last finisher always sees the
 * flags of the others). With one worker and no pool, ops finish in order and this is the old CAS of done by one. */
static inline void finish_op(uint32_t d) {
    __atomic_store_n(&fin[d % NOPS], d + 1u, __ATOMIC_SEQ_CST);
    for (;;) {
        uint32_t e = __atomic_load_n(&Q.done, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&fin[e % NOPS], __ATOMIC_SEQ_CST) != e + 1u) return;
        __atomic_compare_exchange_n(&Q.done, &e, e + 1u, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    }
}
static void wake_waiters(void) {
    for (int i = 0; i < NWAIT; i++)
        if (__atomic_load_n(&W[i].on, __ATOMIC_SEQ_CST) && done_ge(__atomic_load_n(&W[i].want, __ATOMIC_RELAXED)) && XCHG(&W[i].on, 0u))
            sa2v_plat_sem_post(&W[i].sem);
}
static void pool_loop(int id);
/* native-pipe (docs/NATIVE_PIPE.md): run.cfg pipe_prio bit 1 (live, sa2v_colljob.c owns the key): this worker runs at sa2v_pipe_vj_prio
 * (default 159: above the guest threads at 160 that also land on core 1). Scheduling only. */
extern volatile int sa2v_pipe_prio __attribute__((weak));
int sa2v_pipe_vj_prio = 159; unsigned sa2v_pipe_vj_changes; volatile int sa2v_pipe_vj_rb;
__attribute__((weak)) volatile uint32_t sa2v_in_display_pass = 0;
static void worker(void *arg) {
    (void)arg;
    if (C.core >= 0) {
        const int r = sa2v_plat_set_affinity(1u << C.core);
        sa2v_plat_sleep_us(100);                   /* let the scheduler move us, then check where we run */
        const int cpu = sa2v_plat_cpu_id();
        w_core_ok = (r >= 0 && (cpu < 0 || cpu == C.core)) ? 1 : -1;
    } else w_core_ok = 1;
    if (C.prio > 0) sa2v_plat_set_prio(C.prio);
    sa2v_plat_fp_init();                           /* FZ / DN cleared as on the guest threads (denormals as x87) */
    sa2v_plat_sem_post(&q_started);
    if (w_core_ok < 0) return;
    if (s_pool) { pool_loop(0); __atomic_store_n(&Q.alive, 0u, __ATOMIC_SEQ_CST); sa2v_plat_sem_post(&q_started); return; }
    uint32_t done = 0; int curp = C.prio > 0 ? C.prio : sa2v_plat_get_prio();
    sa2v_pipe_vj_rb = sa2v_plat_get_prio();
    for (;;) {
        if (&sa2v_pipe_prio) {   /* pipe_prio bit 1 (live) */
            const int want = (sa2v_pipe_prio & 2) ? sa2v_pipe_vj_prio : (C.prio > 0 ? C.prio : curp);
            if (want != curp && want > 0) { sa2v_plat_set_prio(want); curp = want; sa2v_pipe_vj_changes++; sa2v_pipe_vj_rb = sa2v_plat_get_prio(); }
        }
        done = LD(&Q.done);
#if !defined(__vita__) && !defined(__arm__)
        { static int jit = -1; if (jit < 0) { const char *e = getenv("SA2V_VJ_JITTER"); jit = e ? atoi(e) : 0; } if (jit) sa2v_plat_sleep_us((uint32_t)(rand() % (jit + 1))); }   /* host stress: widen the window between the reads */
#endif
        uint32_t head = LD(&Q.head);
        if (head == done) {
            /* Wave 25/26: display-phase-scoped spin (~18 us) when C.spin==0 catches consecutive skeleton bone jobs while sleeping immediately outside display */
            extern volatile uint32_t sa2v_in_display_pass;
            const uint32_t sp = C.spin ? C.spin : (__atomic_load_n(&sa2v_in_display_pass, __ATOMIC_RELAXED) ? 3000u : 0u);
            for (uint32_t k = sp; k && head == done; k--) {
                relax();
                done = __atomic_load_n(&Q.done, __ATOMIC_RELAXED);
                head = __atomic_load_n(&Q.head, __ATOMIC_RELAXED);
            }
            if (head != done) __atomic_thread_fence(__ATOMIC_ACQUIRE);
            ADD(&PS[0].blocked, 1u);
            if (head == done) {
                if (LD(&Q.quit)) break;
                __atomic_store_n(&Q.sleeping, 1u, __ATOMIC_SEQ_CST);
                FENCE();
                done = LD(&Q.done); head = LD(&Q.head);
                if (head != done && XCHG(&Q.sleeping, 0u)) continue;
                ADD(&PS[0].sleeps, 1u);
                sa2v_plat_sem_wait_us(&q_wsem, 100000);   /* (a post may be on its way: the loop re-checks) */
                continue;
            }
        }
        /* done first, then head: head only grows, so done <= head here. (A head read BEFORE done is stale once main steals ops and publishes more: done could pass it,
         * the worker would claim a ticket nobody has posted, and the real op posted under that ticket later is never run: the vtx_steal deadlock of 2026-11-07.) */
        for (;;) {
            done = LD(&Q.done); head = LD(&Q.head);
            if (done == head) break;
            if (claim_op(done)) { run(&q[done % NOPS]); finish_op(done); }
            else while (LD(&Q.done) == done) relax();      /* main claimed it (vtx_steal) and is running it */
            FENCE();
            wake_waiters();
        }
    }
    __atomic_store_n(&Q.alive, 0u, __ATOMIC_SEQ_CST);
    sa2v_plat_sem_post(&q_started);
}


/* ---- worker pool (vtx_pool=1/2). Why a scheduler and not "two consumers of one FIFO": ops are NOT independent. Consecutive models reuse the same vertex-array slots
 * (stale slots, weighted adds, a gather reading what the transform wrote), so running op k+1 while op k runs changes the bytes. What is safe is exactly what the
 * ordering rules V1-V6 already imply: an op may start as soon as every EARLIER op that is not finished is independent of it, where
 *   independent = no write/write, write/read or read/write overlap of vertex-array byte ranges (rg[]: XF29/CP29 write [dst, dst + n*20h), XF2C/CP2C the slots
 *   their entries index (+ CP2C slot 0), a gather READS the slots it names and writes only its own output buffer),
 *   and OP_AUX (part_job, dl_job, deform_job: opaque) is a barrier in both directions (its range is the whole address space): it starts when everything before
 *   it is finished and nothing after it starts until it is. AUX jobs run on whichever worker claims them (they only need the FIFO position they always had;
 *   FIFO + barrier means at most one AUX job runs at any time, never next to a vertex op, so their static scratch is as safe as before).
 * Each op is claimed by one CAS (q_cl, shared with the vtx_steal main-thread path), results are published through fin[] / Q.done (finished prefix). What overlaps in
 * practice: the vertex lists of one model (disjoint slot ranges) and the strip gathers of one model after them (all read-only, independent of each other); the next
 * model's writes still wait for the previous model's gathers (WAR), exactly as the single worker made them. Bit-exactness: every op computes from its own
 * snapshot (V3/V4), so the order between independent ops cannot change a byte. */
#define POOLWIN 24u
static inline int rg_ovl(uint32_t alo, uint32_t ahi, uint32_t blo, uint32_t bhi) { return alo < bhi && blo < ahi; }
static inline int rg_conflict(const vj_rg *a, const vj_rg *b) {
    return rg_ovl(a->wlo, a->whi, b->wlo, b->whi) || rg_ovl(a->wlo, a->whi, b->rlo, b->rhi) || rg_ovl(a->rlo, a->rhi, b->wlo, b->whi);
}
static int64_t pool_find(uint32_t done, uint32_t head) {
    uint32_t n = head - done; if (n > POOLWIN) n = POOLWIN;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t k = done + i;
        if ((int32_t)(LD(&q_cl[k % NOPS]) - (k + 1u)) >= 0) continue;        /* claimed (running or finished; a stale k whose slot was reused counts as claimed too) */
        int blocked = 0;
        const vj_rg rk = rg_get(k);
        for (uint32_t j = done; j != k && !blocked; j++) {
            if ((int32_t)(__atomic_load_n(&fin[j % NOPS], __ATOMIC_SEQ_CST) - (j + 1u)) >= 0) continue;   /* finished */
            const vj_rg rj = rg_get(j);
            if (rg_conflict(&rj, &rk)) blocked = 1;
        }
        if (!blocked) return (int64_t)k;
    }
    return -1;
}
static void pool_loop(int id) {
    volatile uint32_t *slp = id ? &Qb_sleeping : &Q.sleeping;
    sa2v_plat_sem *sem = id ? &qb_wsem : &q_wsem;
    const uint32_t spinmax = id ? C.pool_spin : C.spin;
    uint32_t spins = 0; uint64_t spin0 = 0;
    for (;;) {
        if (id && !LD(&B_on)) { if (LD(&Q.quit)) break; sa2v_plat_sem_wait_us(sem, 20000); continue; }   /* parked (live switch) */
        const uint32_t done = LD(&Q.done), head = LD(&Q.head);
        const int64_t k = pool_find(done, head);
        if (k >= 0) {
            if (spins) { ADD(&PS[id].spin_us, sa2v_plat_mono_us() - spin0); spins = 0; }
            if (claim_op((uint32_t)k)) {
                const uint64_t t0 = sa2v_plat_mono_us();
                run(&q[(uint32_t)k % NOPS]); finish_op((uint32_t)k); FENCE(); wake_waiters();
                const uint64_t us = sa2v_plat_mono_us() - t0;
                ADD(&PS[id].jobs, 1u); ADD(&PS[id].busy_us, us); ADD(&S.worker_us, us);
            }
            continue;
        }
        if (!spins) spin0 = sa2v_plat_mono_us();
        if (done != head) {                                   /* pending ops are all claimed or blocked by unfinished ones: poll, then a short timed sleep */
            ADD(&PS[id].blocked, 1u);
            if (++spins < spinmax) { relax(); continue; }
            sa2v_plat_sem_wait_us(sem, 100); continue;
        }
        if (++spins <= spinmax) { relax(); continue; }        /* the queue is empty: spin, then sleep */
        if (LD(&Q.quit)) break;
        ADD(&PS[id].sleeps, 1u);
        __atomic_store_n(slp, 1u, __ATOMIC_SEQ_CST);
        FENCE();
        if (LD(&Q.head) != LD(&Q.done) && XCHG(slp, 0u)) { spins = 0; continue; }
        sa2v_plat_sem_wait_us(sem, id ? 2000 : 100000);
        spins = 1;
    }
    if (spins) ADD(&PS[id].spin_us, sa2v_plat_mono_us() - spin0);
}
static void worker_b(void *arg) {
    (void)arg;
    if (C.pool_core >= 0) {
        const int r = sa2v_plat_set_affinity(1u << C.pool_core);
        sa2v_plat_sleep_us(100);
        const int cpu = sa2v_plat_cpu_id();
        wb_core_ok = (r >= 0 && (cpu < 0 || cpu == C.pool_core)) ? 1 : -1;
    } else wb_core_ok = 1;
    { const int pr = C.pool_prio > 0 ? C.pool_prio : C.prio; if (pr > 0) sa2v_plat_set_prio(pr); }
    sa2v_plat_fp_init();
    sa2v_plat_sem_post(&qb_started);
    if (wb_core_ok < 0) return;
    pool_loop(1);
    __atomic_store_n(&Qb_alive, 0u, __ATOMIC_SEQ_CST);
    sa2v_plat_sem_post(&qb_started);
}

/* bounded wait for ticket t: a short poll, then the semaphore with a 2 ms timeout in a loop; returns microseconds waited */
#define POLL 64
static volatile uint32_t aux_yield;   /* S2 (sa2v_objd.c): bumped by every thread that really has to wait for a ticket; a cooperative OP_AUX job compares it with its value at job start and returns */
static uint64_t wait_ticket(uint32_t t) {
    if (done_ge(t)) return 0;
    __atomic_fetch_add(&aux_yield, 1u, __ATOMIC_RELAXED);
    for (int k = 0; k < POLL; k++) { relax(); if (done_ge(t)) return 0; }
    int i = 0;
    for (;; i = (i + 1) % NWAIT) if (!XCHG(&W[i].claim, 1u)) break;
    for (;;) {
        __atomic_store_n(&W[i].want, t, __ATOMIC_RELAXED);
        __atomic_store_n(&W[i].on, 1u, __ATOMIC_SEQ_CST);
        FENCE();
        if (done_ge(t)) { XCHG(&W[i].on, 0u); break; }
        sa2v_plat_sem_wait_us(&W[i].sem, 2000);
        if (done_ge(t)) { XCHG(&W[i].on, 0u); break; }
    }
    __atomic_store_n(&W[i].claim, 0u, __ATOMIC_RELEASE);
    return 0;
}

/* Publishing: transform ops are published once per vertex list (hook flush), gathers at once (the GXM thread will wait for
 * them), and always before main waits for anything. p_done: main's last read of Q.done (re-read only when it matters:
 * the worker's line is not pulled to this core on every post). */
static uint32_t p_pub, p_done;
static uint32_t nc_lo = 0xFFFFFFFFu, nc_hi;
static inline void nc_note(uint32_t src, uint32_t bytes) {
    if (p_head == p_done) { nc_lo = src; nc_hi = src + bytes; }
    else { if (src < nc_lo) nc_lo = src; if (src + bytes > nc_hi) nc_hi = src + bytes; }
}
/* rv1214z: snapshot morph scratch ([0x02670540]) instead of zero-copying it so 0x783A30 never stalls Core 0 */
static inline int nc_can_use(const u8 *g, uint32_t src, uint32_t bytes, int ovl) {
    if (sa2v_vtx_nocopy != 1 || ovl) return 0;
    const uint32_t mb = rd32(g + 0x02670540u);
    if (mb >= 0x00400000u && src < mb + 0x10000u && src + bytes > mb) return 0;
    return 1;
}
static void publish(void) {
    if (p_pub == p_head) return;
    p_pub = p_head;
    ST(&Q.head, p_head);
    FENCE();
    if (__atomic_load_n(&Q.sleeping, __ATOMIC_RELAXED) && XCHG(&Q.sleeping, 0u)) { sa2v_plat_sem_post(&q_wsem); S.wakes++; }
    /* the second worker is woken only when there is more than one op outstanding (a lone op is the first worker's) */
    if (s_pool && p_head - p_done >= 2u && __atomic_load_n(&Qb_sleeping, __ATOMIC_RELAXED) && XCHG(&Qb_sleeping, 0u)) sa2v_plat_sem_post(&qb_wsem);
}
static uint64_t main_wait(uint32_t t) { publish(); const uint64_t us = wait_ticket(t); p_done = LD(&Q.done); return us; }
static vj_op *post_begin(u8 *g) {
    if (G != g) G = g;                          /* (main only; the stats line reads it) */
    if (p_head - p_done >= NOPS) {
        p_done = LD(&Q.done);
        if (p_head - p_done >= NOPS) { S.space_waits++; S.space_wait_us += main_wait(p_head - NOPS + 1u); }
    }
    vj_op *o = &q[p_head % NOPS];
    o->gm = g;
    rg_put(p_head, 0u, 0xFFFFFFFFu, 0u, 0xFFFFFFFFu);   /* default: a barrier (AUX and anything that sets no range) */
    return o;
}
/* Source snapshots (rule V3): the vertex source bytes of a transform op are copied here by main when it posts the op, so
 * the job never reads guest memory that main may write later. A byte ring; op k's data ends at the cumulative position
 * d_end[k % NOPS] (main-side), so the bytes before the last finished op's end are free. */
#define DR (256u << 10)
static u8 dring[DR] __attribute__((aligned(16)));
static uint32_t d_pos, d_end[NOPS];
static uint32_t d_free(void) {                     /* (p_done > 0 whenever an op is outstanding) */
    return p_done == p_head ? d_pos : d_end[(p_done - 1u) % NOPS];
}
/* vtx_big (2026-11-16, run.cfg vtx_big=0/1, default 0): transform ops whose source is over the 32 KB per-op cap (Metal Rouge: ~1.3 k and ~3.3 k
 * weighted entries per list, 5 lists a frame, run inline on core 0 before) get their snapshot too. The ring then has TWO 128 KB segments: the static
 * one and a second one allocated when the first big op comes (128 KB, only then) and released after BIG_IDLE deferred calls without a big op, on
 * vtx_big=0, and at stop. A snapshot never straddles a segment (it is padded to the next one, exactly the old "pad to the ring end" rule: with one
 * segment the mapping is the old one). The ring only changes size with the queue EMPTY (drained first), so no in-flight snapshot is ever remapped.
 * Everything else (FIFO order V1, snapshots V3, matrix V4, registers, V5 kernels) is the same code as for small ops: a big op is just an op. */
int sa2v_vtx_big;
static u8 *dseg[2] = { dring, NULL };
static uint32_t dr_n = 1;                          /* segments in use (1 or 2) */
static uint32_t big_last, big_retry;               /* S.calls_def at the last big snapshot / before which a failed allocation is not retried */
#define BIG_IDLE 30000u
#if defined(__arm__)
#include <psp2/kernel/sysmem.h>
static SceUID big_uid = -1;
static u8 *big_alloc(void) {
    SceUID b = sceKernelAllocMemBlock("sa2v_vj_big", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, DR, NULL);
    void *q = NULL;
    if (b < 0) return NULL;
    if (sceKernelGetMemBlockBase(b, &q) < 0) { sceKernelFreeMemBlock(b); return NULL; }
    big_uid = b; return (u8 *)q;
}
static void big_free(u8 *p) { (void)p; if (big_uid >= 0) sceKernelFreeMemBlock(big_uid); big_uid = -1; }
#else
static u8 *big_alloc(void) { return (u8 *)aligned_alloc(16, DR); }
static void big_free(u8 *p) { free(p); }
#endif
static void vj_sync_site(unsigned line);
static uint64_t sync_wait(uint32_t t);
static int big_grow(void) {                        /* main thread; 1 = the second segment exists (the queue was drained to get here) */
    if (dr_n == 2) return 1;
    if ((int32_t)(S.calls_def - big_retry) < 0) return 0;
    vj_sync_site(__LINE__);
    p_done = LD(&Q.done);
    if (p_done != p_head) return 0;
    u8 *q = big_alloc();
    if (!q) { S.big_fail++; big_retry = S.calls_def + 5000u; return 0; }
    dseg[1] = q; dr_n = 2; S.big_grows++;
    return 1;
}
static void big_release(void) {                    /* main thread, between 0x42D500 calls */
    if (dr_n != 2) return;
    vj_sync_site(__LINE__);
    p_done = LD(&Q.done);
    if (p_done != p_head) return;
    dr_n = 1; big_free(dseg[1]); dseg[1] = NULL; S.big_frees++;
}
#if !defined(__vita__) && !defined(__arm__)
static int big_mutant = -1;   /* host mutants: 1 = flip a bit of every big snapshot, 2 = no wait for ring space for big ops */
#endif
static const u8 *snap(const u8 *src, uint32_t bytes) {   /* NULL: too big (the caller runs the native inline) */
    const uint32_t b = (bytes + 15u) & ~15u;
    int big = 0;
    if (b > DR / 4u) {
        if (!sa2v_vtx_big || b > DR) return NULL;
        if (!big_grow()) return NULL;
        big = 1; big_last = S.calls_def;
    }
    const uint32_t tot = dr_n * DR, so = d_pos % DR, pad = so + b > DR ? DR - so : 0u;
    if (d_pos + pad + b - d_free() > tot) p_done = LD(&Q.done);
#if !defined(__vita__) && !defined(__arm__)
    if (big_mutant < 0) { const char *e = getenv("SA2V_VTXBIG_MUTANT"); big_mutant = e ? atoi(e) : 0; }
    if (!(big && big_mutant == 2))
#endif
    /* vtx_big: main runs the head op itself while it waits for ring space (vtx_steal, if on) instead of sleeping on the worker */
    while (d_pos + pad + b - d_free() > tot) { S.space_waits++; S.space_wait_us += sa2v_vtx_big ? sync_wait(p_done + 1u) : main_wait(p_done + 1u); }
    const uint32_t v = d_pos + pad;
    u8 *p = dseg[(v / DR) % dr_n] + v % DR;
    memcpy(p, src, bytes);
#if !defined(__vita__) && !defined(__arm__)
    if (big && big_mutant == 1) p[0x14] ^= 0x01;
#endif
    d_pos += pad + b;
    if (big) { S.big_ops++; S.big_bytes += bytes; }
    return p;
}
static inline void rg_set(uint32_t wlo, uint32_t whi, uint32_t rlo, uint32_t rhi) { rg_put(p_head, wlo, whi, rlo, rhi); }
/* slot index range of a transform op's entries (stride 1Ch, index word at +18h): only computed when the pool schedules */
static void rg_idx(const u8 *sd, uint32_t n, uint32_t *mn, uint32_t *mx) {
    uint32_t a = 0xFFFFu, b = 0;
    for (uint32_t i = 0; i < n; i++) { const uint32_t ix = rd32(sd + i * 0x1Cu + 0x18u) & 0xFFFFu; if (ix < a) a = ix; if (ix > b) b = ix; }
    *mn = a; *mx = b;
}
static uint32_t post_commit(int now) {
    d_end[p_head % NOPS] = d_pos;
    p_head++;
    if (now) publish();
    return p_head;
}

/* ============================================================================ hooks (main thread) */
static void vj_sync(void);
static void vj_sync_site(unsigned line);
static uint64_t sync_wait(uint32_t t);
static int cur_def, cur_taint;                 /* the 0x42D500 call in progress is deferred / (verify) not comparable */
static uint32_t cur_last_xf;                   /* ticket of its last transform op */
static uint32_t cur_abase, cur_asize;          /* the vertex array [0x25EFE48], 64 * [0x25EFE4C] bytes */
/* a source range inside the vertex array would see queued writes: wait for them before the snapshot */
static void src_check(uint32_t src, uint32_t bytes) { if (src < cur_abase + cur_asize && src + bytes > cur_abase) { S.src_in_array++; vj_sync_site(__LINE__); } }
static struct { uint32_t lo, hi; } cur_rng[64]; static int cur_nrng;   /* verify: slot ranges the call's ops write */

/* chao-diag: per call-site accounting of the main thread's waits for the worker (site = source line of the internal call; 0 = the hook table / chunkpkt hook) */
static struct { unsigned line; uint32_t n, waited; uint64_t us; } sync_site[24];
static void vj_sync_site(unsigned line) {
    if (p_head == p_done || p_head == (p_done = LD(&Q.done))) return;
    S.syncs++;
    const uint64_t us = sync_wait(p_head);
    if (us) { S.sync_waits++; S.sync_wait_us += us; }
    for (unsigned i = 0; i < 24; i++) if (sync_site[i].line == line || !sync_site[i].n) { sync_site[i].line = line; sync_site[i].n++; if (us) { sync_site[i].waited++; sync_site[i].us += us; } break; }
}
static void vj_sync(void) { vj_sync_site(0); }
/* vtx_steal: ops that are pure functions of their snapshot / matrix / slots */
static inline int op_stealable(const vj_op *o) { return o->kind == OP_XF29 || o->kind == OP_XF2C || o->kind == OP_CP29 || o->kind == OP_CP2C || o->kind == OP_EF90 || o->kind == OP_E520 || o->kind == OP_XF23 || o->kind == OP_MORPH_XF || o->kind == OP_MORPH_LINK_XF; }
/* vtx_steal=2: after the whole queue is done and the last op is a store-mode op, run it again on two scratch copies of its slot range (filled 00 / FF): the bytes the
 * kernel writes are the bytes equal in both, and they must equal the slots the worker wrote */
static void steal_verify(const vj_op *o) {
    static u8 *sa, *sb; enum { CAP = 256u << 10 };
    const int store = (o->kind == OP_XF29 || o->kind == OP_CP29 || ((o->kind == OP_XF2C || o->kind == OP_CP2C) && o->mode == 0));
    if (!store || s_mode == 2) { S.sv_skip++; return; }
    uint32_t lo, hi;
    if (o->kind == OP_XF29 || o->kind == OP_CP29) { lo = o->dst; hi = o->dst + o->n * 0x20u; }
    else {
        uint32_t mn = 0xFFFFFFFFu, mx = 0;
        for (uint32_t i = 0; i < o->n; i++) { const uint32_t ix = rd32(o->sd + i * 0x1Cu + 0x18u) & 0xFFFFu; if (ix < mn) mn = ix; if (ix > mx) mx = ix; }
        lo = o->dst + (mn << 5); hi = o->dst + ((mx + 1u) << 5);
        if (o->kind == OP_CP2C) { if (o->dst < lo) lo = o->dst; if (o->dst + 0x20u > hi) hi = o->dst + 0x20u; }
    }
    if (!o->n || hi <= lo || hi - lo > CAP) { S.sv_skip++; return; }
    if (!sa && !((sa = (u8 *)malloc(CAP)) && (sb = (u8 *)malloc(CAP)))) { S.sv_skip++; return; }
    memset(sa, 0x00, hi - lo); memset(sb, 0xFF, hi - lo);
    vj_op ca = *o, cb = *o; ca.shadow = cb.shadow = 0; ca.gm = sa - lo; cb.gm = sb - lo;
    run_op(&ca); run_op(&cb);
    int bad = 0;
    for (uint32_t i = 0; i < hi - lo; i++) if (sa[i] == sb[i] && sa[i] != o->gm[lo + i]) { bad = 1; break; }
    S.sv_checked++; if (bad) S.sv_bad++;
}
/* the wait of every main-thread sync: vtx_steal=1 runs the head op inline instead of sleeping on the worker (the worker keeps whatever it already claimed; the
 * claim CAS decides who runs an op); a head op that the worker is running is polled for a few microseconds, anything else is waited for as before. The inline
 * work per wait is capped at 512 vertices (a few tens of microseconds: less than the wake latency it replaces). */
static uint64_t sync_wait(uint32_t t) {
    if (!sa2v_vtx_steal) return main_wait(t);
    if (sa2v_vtx_steal == 2) {
        const uint64_t us = main_wait(t);
        if (t == p_head && t > 0) steal_verify(&q[(t - 1u) % NOPS]); else S.sv_skip++;
        return us;
    }
    publish();
    if (sa2v_vtx_steal >= 3) {
        /* vtx_steal=3 (2026-11-12): main drains the queue head itself until its ticket is done: gathers too (a gather reads the vertex array as the ops
         * before it left it and writes only its own output buffer; FIFO is kept because only the op at Q.done is ever run), and without the 512-vertex cap.
         * Why: census 2026-11-12 (hp-h-*), ms per frame the main thread slept in sync waits vs the worker's whole work: Iron Gate 3.39 vs 1.59, Weapons Bed
         * 1.91 vs 1.25, Sand Ocean 2.40 vs 1.28, Prison Lane 2.22 vs 1.36: a wait costs the wake latency (0.5-0.9 ms each), far more than the ops it waits
         * for, and mode 1 falls back to the sleep whenever the head op is a gather or the cap is spent. An op the worker has claimed is polled for up to
         * ~300 us (it is running it); an AUX op (another module's job) or a longer stall is waited for on the semaphore as before. */
        for (;;) {
            const uint32_t d = LD(&Q.done);
            if ((int32_t)(d - t) >= 0) break;
            vj_op *o = &q[d % NOPS];
            if (o->kind != OP_AUX && claim_op(d)) {
                run(o); finish_op(d); FENCE(); wake_waiters();
                S.steals++; S.steal_verts += o->n;
                continue;
            }
            if (o->kind != OP_AUX) {                       /* the worker (or the other stealer) is running the head op */
                int moved = 0;
                for (int k = 0; k < 128 && !moved; k++) { relax(); moved = LD(&Q.done) != d; }
                if (!moved) {
                    const uint64_t p0 = sa2v_plat_mono_us();
                    while (!moved && sa2v_plat_mono_us() - p0 < 300u) { for (int k = 0; k < 64 && !moved; k++) { relax(); moved = LD(&Q.done) != d; } }
                }
                if (moved) continue;
            }
            wait_ticket(d + 1u);                           /* this one op, then look again */
        }
        p_done = LD(&Q.done);
        return 0;
    }
    uint32_t budget = 512; unsigned spin = 0;
    for (;;) {
        const uint32_t d = LD(&Q.done);
        if ((int32_t)(d - t) >= 0) break;
        vj_op *o = &q[d % NOPS];
        if (op_stealable(o) && o->n <= budget && claim_op(d)) {
            run(o); finish_op(d); FENCE(); wake_waiters();
            S.steals++; S.steal_verts += o->n;
            budget -= o->n; spin = 0;
            continue;
        }
        if (op_stealable(o) && ++spin < 4000u) { relax(); continue; }   /* the worker is running the head op: poll */
        wait_ticket(t);
        break;
    }
    p_done = LD(&Q.done);
    return 0;
}
/* chunk_fuse>=3: wait only for the pending ops that can write a vertex slot the caller is about to read (FIFO: the highest such ticket). Ops are
 * exact about what they write: XF29 / CP29 the slots [dst, dst + n * 20h); XF2C / CP2C the slots dst + 20h * (index word & FFFFh) of their source
 * snapshot entries (+ CP2C slot 0 of the op); GATHER writes only its output buffer (never the vertex array); every other kind (AUX) counts as a hit.
 * A pending op's snapshot is intact (the ring frees it only after the op is done and only main allocates). */
static int op_hits(const vj_op *o, uint32_t lo, uint32_t hi) {
    switch (o->kind) {
    case OP_XF29: case OP_CP29: case OP_E520: case OP_XF23: return o->dst < hi && o->dst + o->n * 0x20u > lo;
    case OP_XF2C: case OP_CP2C: case OP_EF90:
        if (o->dst >= hi) return 0;
        if (o->kind == OP_CP2C && o->dst < hi && o->dst + 0x20u > lo) return 1;
        for (uint32_t i = 0; i < o->n; i++) { const uint32_t a = o->dst + ((rd32(o->sd + i * 0x1Cu + 0x18u) & 0xFFFFu) << 5); if (a < hi && a + 0x20u > lo) return 1; }
        return 0;
    case OP_GATHER: case OP_SGATHER: case OP_GATHER24: case OP_GATHER24C: return 0;
    case OP_MORPH_XF:
    case OP_MORPH_LINK_XF:
        if ((o->mode & 3u) == 3u) return o->dst < hi && o->dst + o->n * 0x20u > lo;
        if (o->dst >= hi) return 0;
        for (uint32_t i = 0; i < o->n; i++) {
            const uint32_t a = o->dst + ((rd32(o->gm + o->src + i * 0x1Cu + 0x18u) & 0xFFFFu) << 5);
            if (a < hi && a + 0x20u > lo) return 1;
        }
        return 0;
    default: return 1;
    }
}
static void vj_sync_range(uint32_t lo, uint32_t hi) {
    if (p_head == p_done || p_head == (p_done = LD(&Q.done))) return;
    uint32_t t = 0;
    for (uint32_t k = p_done; k != p_head; k++) if (op_hits(&q[k % NOPS], lo, hi)) t = k + 1u;
    S.range_syncs++;
    if (!t) { S.range_free++; return; }
    if (done_ge(t)) { p_done = LD(&Q.done); S.range_free++; return; }
    if (t != p_head) S.range_partial++;
    const uint64_t us = sync_wait(t);
    if (us) { S.sync_waits++; S.sync_wait_us += us; }
    for (unsigned i = 0; i < 24; i++) if (sync_site[i].line == 9000u || !sync_site[i].n) { sync_site[i].line = 9000u; sync_site[i].n++; if (us) { sync_site[i].waited++; sync_site[i].us += us; } break; }
}
static void vj_flush(void) { publish(); }
static inline int cpk_on_exact(void) {
#if defined(__arm__) || defined(__vita__)
    extern int sa2v_chunkdraw_mode __attribute__((weak));
    int m = sa2v_chunkpkt_mode;
    if (&sa2v_chunkdraw_mode && (sa2v_chunkdraw_mode & (int)CDW_CHUNKPKT)) m |= CPK_ON;
    return m == CPK_ON;
#else
    return sa2v_chunkpkt_mode_now() == CPK_ON;
#endif
}
/* run.cfg vtx_clip= (2026-10-30, default 0): 1 = the [0x1A55844] clip/light-flag 0x42D500 calls go to jobs too (their vertex
 * list runs the loops' copy mode: OP_CP29 / OP_CP2C). Read once per 0x42D500 call (main thread); live-switchable at a frame
 * boundary (no call in progress). Verify: vtx_jobs=2 with vtx_clip=1 compares these calls like the others. */
int sa2v_vj_clip;
/* vtx_garden_inline=1 (2026-11-07): in the Chao World stage (level 90) areas 1-3 gardens, 6 Kindergarten, 7 lobby the worker only costs time (Vita: vtx_jobs=0
 * beat vtx_jobs=1 there), so every 0x42D500 call runs inline, exactly as vtx_jobs=0. The test is two guest reads per call, on the main thread, between calls:
 * the switch point is the call boundary. Calls from before a switch were published at their vj_end; the first inline call's vj_sync_site drains them
 * (stage load), so later calls see an empty queue and nothing is reordered. Live-switchable. */
int sa2v_vtx_garden_inline;
volatile int sa2v_in_sonic_disp;
static int garden_now(const u8 *g) {
    if ((int16_t)(rd32(g + 0x01934B70u) & 0xFFFFu) != 90) return 0;
    const uint32_t a = rd32(g + 0x0134046Cu);
    return a == 1 || a == 2 || a == 3 || a == 6 || a == 7;
}
static inline int vj_garden_block(const u8 *g) {
    if (__builtin_expect(!sa2v_vtx_garden_inline || cur_def, 1)) return 0;
    if (__builtin_expect((int16_t)(rd32(g + 0x01934B70u) & 0xFFFFu) != 90, 1)) return 0;
    const uint32_t a = rd32(g + 0x0134046Cu);
    if (a != 1u && a != 2u && a != 3u && a != 6u && a != 7u) return 0;
    return !(sa2v_vtx_garden_inline == 2 && sa2v_in_sonic_disp);
}
static int vj_begin(void *state, void *memory, int eligible) {
    (void)state;
    if (dr_n == 2 && !cur_def && (!sa2v_vtx_big || S.calls_def - big_last > BIG_IDLE)) big_release();
    if (eligible == 2 && !sa2v_vj_clip) eligible = 0;   /* 2 = eligible, flag path */
    if (!G) G = (u8 *)memory;
    if (sa2v_vtx_garden_inline && !cur_def && garden_now((const u8 *)memory) &&
        !(sa2v_vtx_garden_inline == 2 && sa2v_in_sonic_disp)) {
        vj_sync_site(__LINE__); S.calls_inline++; S.inl_garden++;
        return 0;
    }
    if (!eligible || !cpk_on_exact() || cur_def) {   /* (cur_def: a nested call runs inline) */
        vj_sync_site(__LINE__); S.calls_inline++;
        const u8 *g = (const u8 *)memory;
        if (cur_def) S.inl_nested++; else if (!eligible) { if (rd32(g + 0x01A55798u)) S.inl_dl++; else S.inl_flag++; } else S.inl_cpk++;
        return 0;
    }
    cur_def = 1; cur_taint = 0; cur_last_xf = 0; cur_nrng = 0;
    if (eligible == 2) S.calls_clip++;
    { const u8 *g = (const u8 *)memory; cur_abase = rd32(g + 0x025EFE48u); cur_asize = 64u * rd32(g + 0x025EFE4Cu); }
    S.calls_def++;
    if (s_mode == 2) {                         /* verify: the shadow starts equal to the guest array */
        vj_sync_site(__LINE__);
        const u8 *g = (const u8 *)memory;
        sh_base = rd32(g + 0x025EFE48u); sh_size = 64u * rd32(g + 0x025EFE4Cu);
        if (!sh || sh_size > SH_CAP || !sh_size) { cur_taint = 1; S.calls_tainted++; }
        else memcpy(sh, g + sh_base, sh_size);
    }
    return 1;
}
int sa2v_vj_defer_pub;
void sa2v_vj_flush_pub(void) { if (s_mode == 1) publish(); }
static void vj_end(void) {
    if (!cur_def) return;
    cur_def = 0;
    if (!(s_mode == 1 && sa2v_vj_defer_pub)) publish();
#if !defined(__vita__)
    if (S.calls_def % 4000u == 0) sa2v_vj_dump(NULL);   /* the host harness exits without atexit */
#endif
    if (s_mode == 1) return;                    /* (the ops read snapshots: nothing to wait for, rule V3) */
    vj_sync_site(__LINE__);
    if (cur_taint) return;
    for (int i = 0; i < cur_nrng; i++) {
        const uint32_t lo = cur_rng[i].lo, hi = cur_rng[i].hi;
        if (memcmp(sh + (lo - sh_base), G + lo, hi - lo)) S.v_mem_bad++; else S.v_mem_ok++;
    }
}
static void taint_now(void) { if (cur_def && !cur_taint) { cur_taint = 1; S.calls_tainted++; } }
static int shadow_range(uint32_t lo, uint32_t hi) {      /* verify: [lo, hi) inside the shadow; recorded for vj_end */
    if (lo < sh_base || hi > sh_base + sh_size || hi < lo) { S.v_oob++; taint_now(); return 0; }
    if (cur_nrng < 64) { cur_rng[cur_nrng].lo = lo; cur_rng[cur_nrng].hi = hi; cur_nrng++; }
    else taint_now();
    return 1;
}

/* vtx_clip: a source inside the vertex array is read by the native after the loop's own earlier writes; a snapshot would
 * not see them, so such a call runs inline (after the queue; counted "src in array") */
static int src_overlaps(uint32_t src, uint32_t bytes) { return src < cur_abase + cur_asize && src + bytes > cur_abase; }
/* deferred 0x42E440 copy mode (vtx_clip). Native outputs: the slots; EAX the last vertex's dword at +14h (count > 0, else
 * the {dst, src, count} pointer), ECX / EDX past the last source / destination vertex. */
static void *cp29(void *state, uint32_t pc, void *memory, uint32_t E, uint32_t st, uint32_t dst, uint32_t src, int32_t n) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x42E440U);
    uint32_t eax = st, ecx = src, edx = dst;
    if (n > 0) {
        const uint32_t bytes = (uint32_t)n * 0x18u;
        const int shadow = s_mode == 2;
        if (src_overlaps(src, bytes)) { S.src_in_array++; vj_sync_site(__LINE__); taint_now(); return sub_42e440(state, pc, memory); }
        ecx = src + bytes; edx = dst + (uint32_t)n * 0x20u;
        eax = rd32(g + src + bytes - 0x18u + 0x14u);
        if (!shadow || (!cur_taint && shadow_range(dst, dst + (uint32_t)n * 0x20u))) {
            vj_op *o = post_begin(g);
            const u8 *sd;
            if (nc_can_use(g, src, bytes, 0)) { sd = g + src; nc_note(src, bytes); s_nc_ops++; }
            else {
                sd = snap(g + src, bytes);
                if (!sd) { vj_sync_site(__LINE__); taint_now(); S.too_big++; return sub_42e440(state, pc, memory); }
            }
            o->kind = OP_CP29; o->n = (uint32_t)n; o->dst = dst; o->src = src; o->sd = sd; o->p24 = 0; o->shadow = (uint32_t)shadow;
            if (s_pool) rg_set(dst, dst + (uint32_t)n * 0x20u, 0u, 0u);
            cur_last_xf = post_commit(0);
            S.opscp29++; S.vertscp29 += (uint32_t)n;
        }
    }
    if (s_mode == 2) {
        void *r = sub_42e440(state, pc, memory);
        const int ok = rd32(s + N_EAX) == eax && rd32(s + N_ECX) == ecx && rd32(s + N_EDX) == edx && rd32(s + N_ESP) == E + 4;
        if (ok) S.v_regs_ok++; else S.v_regs_bad++;
        return r;
    }
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_ESP, E + 4);
    return memory;
}
/* deferred 0x42ED60 copy mode (vtx_clip). Native outputs (count > 0): the slots (job); the frame cells E-1Ch (last weight) and
 * E-18h..E-4 (the temporaries after the chain of scalings, computed here by main with the job's step function), EAX the last
 * destination, EDX the scaled n2 bits (mode 0) or the last weight word; always ECX past the last entry. */
static void *cp2c(void *state, uint32_t pc, void *memory, uint32_t E, uint32_t st, uint32_t src, int32_t n) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x42ED60U);
    const uint32_t bytes = (uint32_t)n * 0x1Cu, dstb = rd32(g + st), mode = rd32(s + N_EBX);
    const int p24 = pc24(s), shadow = s_mode == 2;
    if (src_overlaps(src, bytes)) { S.src_in_array++; vj_sync_site(__LINE__); taint_now(); return sub_42ed60(state, pc, memory); }
    float t0[6], t[6], w = 0;
    for (int k = 0; k < 6; k++) { t0[k] = ldf(g + E - 0x18 + 4 * k); t[k] = t0[k]; }
    uint32_t word = 0, lo = 0, hi = 0;
    for (int32_t i = 0; i < n; i++) {
        word = c2c_step(g + src + (uint32_t)i * 0x1Cu, p24, t, &w);
        const uint32_t ix = word & 0xFFFFu; if (ix > hi) hi = ix;
    }
    const uint32_t eax = dstb + ((word & 0xFFFFu) << 5), edx = mode == 0 ? fbits(t[2]) : word >> 16, ecx = src + bytes;
    if (!shadow || (!cur_taint && shadow_range(dstb + (lo << 5), dstb + ((hi + 1u) << 5)))) {
        vj_op *o = post_begin(g);
        const u8 *sd;
        if (nc_can_use(g, src, bytes, 0)) { sd = g + src; nc_note(src, bytes); s_nc_ops++; }
        else {
            sd = snap(g + src, bytes);
            if (!sd) { vj_sync_site(__LINE__); taint_now(); S.too_big++; return sub_42ed60(state, pc, memory); }
        }
        o->kind = OP_CP2C; o->n = (uint32_t)n; o->dst = dstb; o->src = src; o->sd = sd; o->mode = mode; o->p24 = (uint32_t)p24; o->shadow = (uint32_t)shadow;
        if (s_pool) { uint32_t a, b; rg_idx(sd, (uint32_t)n, &a, &b); uint32_t lo = dstb + (a << 5), hi = dstb + ((b + 1u) << 5);
                      if (dstb < lo) lo = dstb;
                      if (dstb + 0x20u > hi) hi = dstb + 0x20u;
                      rg_set(lo, hi, 0u, 0u); }
        memcpy(o->m, t0, sizeof t0);
        cur_last_xf = post_commit(0);
        S.opscp2c++; S.vertscp2c += (uint32_t)n;
    }
    if (s_mode == 2) {
        void *r = sub_42ed60(state, pc, memory);
        int ok = rd32(s + N_EAX) == eax && rd32(s + N_ECX) == ecx && rd32(s + N_EDX) == edx && rd32(s + N_ESP) == E + 4;
        ok &= rd32(g + E - 0x1C) == fbits(w);
        for (int k = 0; k < 6; k++) ok &= rd32(g + E - 0x18 + 4u * (uint32_t)k) == fbits(t[k]);
        if (ok) S.v_regs_ok++; else S.v_regs_bad++;
        return r;
    }
    stf(g + E - 0x1C, w);
    for (int k = 0; k < 6; k++) stf(g + E - 0x18 + 4 * k, t[k]);
    wr32(s + N_EAX, eax); wr32(s + N_EDX, edx); wr32(s + N_ECX, ecx);
    wr32(s + N_ESP, E + 4);
    return memory;
}

/* deferred 0x42E440 (eax -> {dst, src, count}; the flag at [E+4]; plain `ret`): registers as the native leaves them */
static void *vj_xf29(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), st = rd32(s + N_EAX);
    const uint32_t dst = rd32(g + st), src = rd32(g + st + 4);
    const int32_t n = (int32_t)rd32(g + st + 8);
    const int xform = rd32(g + E + 4) != 0;
    if (!xform && cur_def) return cp29(state, pc, memory, E, st, dst, src, n);
    if (!xform || !cur_def) { vj_sync_site(__LINE__); taint_now(); return sub_42e440(state, pc, memory); }
    MARK(0x42E440U);
    const uint32_t mat = rd32(g + 0x01A557FCu);
    uint32_t eax = st, ecx = src, edx = dst;
    int posted = 0;
    if (n > 0) {
        eax = mat; ecx = src + (uint32_t)n * 0x18u; edx = dst + (uint32_t)n * 0x20u;
        const int shadow = s_mode == 2;
        if (!shadow || (!cur_taint && shadow_range(dst, dst + (uint32_t)n * 0x20u))) {
            const uint32_t bytes29 = (uint32_t)n * 0x18u;
            src_check(src, bytes29);
            vj_op *o = post_begin(g);
            const u8 *sd;
            if (nc_can_use(g, src, bytes29, src_overlaps(src, bytes29))) { sd = g + src; nc_note(src, bytes29); s_nc_ops++; }
            else {
                sd = snap(g + src, bytes29);
                if (!sd) { vj_sync_site(__LINE__); taint_now(); S.too_big++; return sub_42e440(state, pc, memory); }
            }
            o->kind = OP_XF29; o->n = (uint32_t)n; o->dst = dst; o->src = src; o->sd = sd; o->p24 = (uint32_t)pc24(s); o->shadow = (uint32_t)shadow;
            if (s_pool) rg_set(dst, dst + (uint32_t)n * 0x20u, 0u, 0u);
            memcpy(o->m, g + mat, 48);
            cur_last_xf = post_commit(0); posted = 1;
            S.ops29++; S.verts29 += (uint32_t)n;
        }
    }
    if (s_mode == 2) {                          /* verify: the native runs; its registers must be the predicted ones */
        void *r = sub_42e440(state, pc, memory);
        const int ok = rd32(s + N_EAX) == eax && rd32(s + N_ECX) == ecx && rd32(s + N_EDX) == edx && rd32(s + N_ESP) == E + 4;
        if (ok) S.v_regs_ok++; else S.v_regs_bad++;
        (void)posted;
        return r;
    }
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_ESP, E + 4);
    return memory;
}

/* deferred 0x42ED60 (eax -> {dst base, src, count}; ebx the mode; the flag at [E+4]; plain `ret`). Outputs of the
 * native (sa2v_native_ninja2.c): count > 0: the slots (by the job), the frame temporaries E-1Ch (weight) and E-18h..E-4
 * (the last entry's scaled normal + position), EAX the last destination, EDX the scaled n2 bits (mode 0) or the last
 * weight word (other modes); always ECX past the last entry. In xform mode every entry recomputes all six temporaries,
 * so the last entry alone gives them. */
static void *vj_xf2c(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), st = rd32(s + N_EAX);
    const uint32_t src = rd32(g + st + 4);
    const int32_t n = (int32_t)rd32(g + st + 8);
    if (n > 0 && rd32(g + E + 4) == 0 && cur_def) return cp2c(state, pc, memory, E, st, src, n);
    if (n > 0 && (rd32(g + E + 4) == 0 || !cur_def)) { vj_sync_site(__LINE__); taint_now(); return sub_42ed60(state, pc, memory); }
    MARK(0x42ED60U);
    uint32_t eax = rd32(s + N_EAX), edx = rd32(s + N_EDX), tmp[7] = { 0 };
    const uint32_t ecx = src + (n > 0 ? (uint32_t)n * 0x1Cu : 0u);
    if (n > 0) {
        const uint32_t dstb = rd32(g + st), mode = rd32(s + N_EBX);
        const int p24 = pc24(s), shadow = s_mode == 2;
        const uint32_t mat = rd32(g + 0x01A557FCu);
        float t[6], w;
        const uint32_t word = e2c(g, src + (uint32_t)(n - 1) * 0x1Cu, p24, g + mat, t, &w);
        eax = dstb + ((word & 0xFFFFu) << 5);
        edx = mode == 0 ? fbits(t[2]) : word >> 16;
        tmp[0] = fbits(w); for (int k = 0; k < 6; k++) tmp[1 + k] = fbits(t[k]);
        /* verify mode: the slots this call writes, [dstb + min index * 20h, dstb + (max index + 1) * 20h), must lie in the shadow */
        uint32_t lo = 0xFFFFu, hi = 0;
        if (shadow) for (int32_t i = 0; i < n; i++) { const uint32_t ix = rd32(g + src + (uint32_t)i * 0x1Cu + 0x18u) & 0xFFFFu; if (ix < lo) lo = ix; if (ix > hi) hi = ix; }
        if (!shadow || (!cur_taint && shadow_range(dstb + (lo << 5), dstb + ((hi + 1u) << 5)))) {
            const uint32_t bytes2c = (uint32_t)n * 0x1Cu;
            src_check(src, bytes2c);
            vj_op *o = post_begin(g);
            const u8 *sd;
            if (nc_can_use(g, src, bytes2c, src_overlaps(src, bytes2c))) { sd = g + src; nc_note(src, bytes2c); s_nc_ops++; }
            else {
                sd = snap(g + src, bytes2c);
                if (!sd) { vj_sync_site(__LINE__); taint_now(); S.too_big++; return sub_42ed60(state, pc, memory); }
            }
            o->kind = OP_XF2C; o->n = (uint32_t)n; o->dst = dstb; o->src = src; o->sd = sd; o->mode = mode; o->p24 = (uint32_t)p24; o->shadow = (uint32_t)shadow;
            if (s_pool) { uint32_t a, b; rg_idx(sd, (uint32_t)n, &a, &b); rg_set(dstb + (a << 5), dstb + ((b + 1u) << 5), 0u, 0u); }
            memcpy(o->m, g + mat, 48);
            cur_last_xf = post_commit(0);
            S.ops2c++; S.verts2c += (uint32_t)n;
        }
    }
    if (s_mode == 2) {
        void *r = sub_42ed60(state, pc, memory);
        int ok = rd32(s + N_EAX) == eax && rd32(s + N_ECX) == ecx && rd32(s + N_EDX) == edx && rd32(s + N_ESP) == E + 4;
        if (n > 0) for (int k = 0; k < 7; k++) ok &= rd32(g + E - 0x1C + 4u * (uint32_t)k) == tmp[k];
        if (ok) S.v_regs_ok++; else S.v_regs_bad++;
        return r;
    }
    if (n > 0) {
        for (int k = 0; k < 7; k++) wr32(g + E - 0x1C + 4u * (uint32_t)k, tmp[k]);
        wr32(s + N_EAX, eax); wr32(s + N_EDX, edx);
    }
    wr32(s + N_ECX, ecx);
    wr32(s + N_ESP, E + 4);
    return memory;
}

#if !defined(__vita__) && !defined(__arm__)
uint64_t sa2v_vj_main_ns;   /* host research (SA2V_VTXJOB_KTIME=2): main-thread ns inside the hooks (posts, snapshots, waits) */
#define MT(fn, call) do { if (k_time == 2) { const uint64_t t0_ = __builtin_ia32_rdtsc(); call; \
                          sa2v_vj_main_ns += __builtin_ia32_rdtsc() - t0_; } else { call; } } while (0)   /* (TSC ticks) */
static int t_begin(void *s, void *m, int e) { int r; MT(0, r = vj_begin(s, m, e)); return r; }
static void t_flush(void) { MT(0, vj_flush()); }
static void t_end(void) { MT(0, vj_end()); }
static void t_sync(void) { MT(0, vj_sync()); }
static void t_sync_range(uint32_t lo, uint32_t hi) { MT(0, vj_sync_range(lo, hi)); }
static void *t_xf29(void *s, uint32_t pc, void *m) { void *r; MT(0, r = vj_xf29(s, pc, m)); return r; }
static void *t_xf2c(void *s, uint32_t pc, void *m) { void *r; MT(0, r = vj_xf2c(s, pc, m)); return r; }
static const sa2v_vj_hooks hooks_t = { t_begin, t_flush, t_end, t_sync, t_xf29, t_xf2c, t_sync_range };
#endif
static const sa2v_vj_hooks hooks = { vj_begin, vj_flush, vj_end, vj_sync, vj_xf29, vj_xf2c, vj_sync_range };

/* ---- 2c gather */
static struct { const u8 *g; uint32_t varr, nvtx; const uint16_t *slot; const float *uv; int shadow; } ga;
static uint32_t ga_post_(const sa2v_gfx_fill *f, void *dst);
static uint32_t ga_post(const sa2v_gfx_fill *f, void *dst) {
#if !defined(__vita__) && !defined(__arm__)
    uint32_t r; MT(0, r = ga_post_(f, dst)); return r;
#else
    return ga_post_(f, dst);
#endif
}
static uint32_t ga_post_(const sa2v_gfx_fill *f, void *dst) {
    (void)f;
    vj_op *o = post_begin((u8 *)ga.g);
    o->kind = OP_GATHER; o->n = ga.nvtx; o->varr = ga.varr; o->slot = ga.slot; o->uv = ga.uv; o->gdst = (u8 *)dst; o->shadow = (uint32_t)ga.shadow;
    if (s_pool) {                                  /* reads the slots it names (24 bytes of each), writes only its own buffer */
        uint32_t a = 0xFFFFu, b = 0;
        for (uint32_t i = 0; i < ga.nvtx; i++) { const uint32_t ix = ga.slot[i]; if (ix < a) a = ix; if (ix > b) b = ix; }
        if (ga.nvtx) rg_set(0u, 0u, ga.varr + (a << 5), ga.varr + ((b + 1u) << 5)); else rg_set(0u, 0u, 0u, 0u);
    }
    S.opsg++; S.vertsg += ga.nvtx;
    return post_commit(!(s_mode == 1 && sa2v_vj_defer_pub));
}
static void ga_wait(uint32_t t) {
    const uint64_t us = wait_ticket(t);
    if (us) { ADD(&S.fill_waits, 1u); ADD(&S.fill_wait_us, us); }
}
static const sa2v_gfx_fill ga_fill = { ga_post, ga_wait, &ga };
const sa2v_gfx_fill *sa2v_vj_gather_fill(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot, const float *uv) {
    ga.g = g; ga.varr = varr; ga.nvtx = nvtx; ga.slot = slot; ga.uv = uv; ga.shadow = 0;
    return &ga_fill;
}
/* neon34: shadow-pass deferred 0x42EF90 + 12-byte position gather directly into GXM UP ring */
static struct { const u8 *g; uint32_t varr, nvtx; const uint16_t *slot; } sga;
static uint32_t sga_post(const sa2v_gfx_fill *f, void *dst) {
    (void)f;
    vj_op *o = post_begin((u8 *)sga.g);
    o->kind = OP_SGATHER; o->n = sga.nvtx; o->varr = sga.varr; o->slot = sga.slot; o->uv = NULL; o->gdst = (u8 *)dst; o->shadow = 0;
    s_sg_ops++;
    return post_commit(!(s_mode == 1 && sa2v_vj_defer_pub));
}
static const sa2v_gfx_fill sga_fill = { sga_post, ga_wait, &sga };
const sa2v_gfx_fill *sa2v_vj_sgather_fill(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot) {
    sga.g = g; sga.varr = varr; sga.nvtx = nvtx; sga.slot = slot;
    return &sga_fill;
}
static struct { const u8 *g; uint32_t varr, nvtx; const uint16_t *slot; } ga24;
static uint32_t ga24_post(const sa2v_gfx_fill *f, void *dst) {
    (void)f;
    vj_op *o = post_begin((u8 *)ga24.g);
    o->kind = OP_GATHER24; o->n = ga24.nvtx; o->varr = ga24.varr; o->slot = ga24.slot; o->uv = NULL; o->gdst = (u8 *)dst; o->shadow = 0;
    S.opsg++; S.vertsg += ga24.nvtx;
    return post_commit(!(s_mode == 1 && sa2v_vj_defer_pub));
}
static const sa2v_gfx_fill ga24_fill = { ga24_post, ga_wait, &ga24 };
const sa2v_gfx_fill *sa2v_vj_gather24_fill(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot) {
    ga24.g = g; ga24.varr = varr; ga24.nvtx = nvtx; ga24.slot = slot;
    return &ga24_fill;
}
static struct { const u8 *g; uint32_t varr, nvtx; const uint16_t *slot; const float *uv; } ga24c;
static uint32_t ga24c_post(const sa2v_gfx_fill *f, void *dst) {
    (void)f;
    vj_op *o = post_begin((u8 *)ga24c.g);
    o->kind = OP_GATHER24C; o->n = ga24c.nvtx; o->varr = ga24c.varr; o->slot = ga24c.slot; o->uv = ga24c.uv; o->gdst = (u8 *)dst; o->shadow = 0;
    S.opsg++; S.vertsg += ga24c.nvtx;
    return post_commit(!(s_mode == 1 && sa2v_vj_defer_pub));
}
static const sa2v_gfx_fill ga24c_fill = { ga24c_post, ga_wait, &ga24c };
const sa2v_gfx_fill *sa2v_vj_gather24c_fill(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot, const float *uv) {
    ga24c.g = g; ga24c.varr = varr; ga24c.nvtx = nvtx; ga24c.slot = slot; ga24c.uv = uv;
    return &ga24c_fill;
}
int sa2v_vj_post_ef90(uint8_t *g, uint32_t dstb, uint32_t src, int32_t n, uint32_t mode, int p24, const uint8_t *m) {
    if (!sa2v_shd_job || !sa2v_vj_hooks_p || s_mode != 1 || n <= 0) return 0;
    const uint32_t abase = rd32(g + 0x025EFE48u), asize = 64u * rd32(g + 0x025EFE4Cu);
    const uint32_t bytes = (uint32_t)n * 0x1Cu;
    const int ovl = (src < abase + asize && src + bytes > abase);
    if (ovl) vj_sync_site(__LINE__);
    vj_op *o = post_begin(g);
    const u8 *sd;
    if (nc_can_use(g, src, bytes, ovl)) { sd = g + src; nc_note(src, bytes); s_nc_ops++; }
    else {
        sd = snap(g + src, bytes);
        if (!sd) { vj_sync_site(__LINE__); return 0; }
    }
    o->kind = OP_EF90; o->n = (uint32_t)n; o->dst = dstb; o->src = src; o->sd = sd; o->mode = mode; o->p24 = (uint32_t)p24; o->shadow = 0;
    memcpy(o->m, m, 48);
    post_commit(!sa2v_vj_defer_pub);
    s_ef90_ops++;
    return 1;
}
int sa2v_vj_post_e520(uint8_t *g, uint32_t dst, uint32_t src, int32_t n, int p24, const uint8_t *m) {
    if (!sa2v_shd_job || !sa2v_vj_hooks_p || s_mode != 1 || n <= 0) return 0;
    const uint32_t abase = rd32(g + 0x025EFE48u), asize = 64u * rd32(g + 0x025EFE4Cu);
    const uint32_t bytes = (uint32_t)n * 0x18u;
    const int ovl = (src < abase + asize && src + bytes > abase);
    if (ovl) vj_sync_site(__LINE__);
    vj_op *o = post_begin(g);
    const u8 *sd;
    if (nc_can_use(g, src, bytes, ovl)) { sd = g + src; nc_note(src, bytes); s_nc_ops++; }
    else {
        sd = snap(g + src, bytes);
        if (!sd) { vj_sync_site(__LINE__); return 0; }
    }
    o->kind = OP_E520; o->n = (uint32_t)n; o->dst = dst; o->src = src; o->sd = sd; o->p24 = (uint32_t)p24; o->shadow = 0;
    memcpy(o->m, m, 48);
    post_commit(!sa2v_vj_defer_pub);
    return 1;
}
/* Wave 28: direct main-pass vertex-list posts (0x29 -> OP_XF29, 0x2C -> OP_XF2C) skipping get_regs/put_regs, double gcall, and dead Core 0 e2c() */
int sa2v_vj_post_xf29(uint8_t *g, uint32_t dst, uint32_t src, int32_t n, int p24, const uint8_t *m) {
    if (__builtin_expect(!G, 0)) G = g;
    if (__builtin_expect(!sa2v_vj_hooks_p || s_mode != 1 || vj_garden_block(g) || !cpk_on_exact() || s_pool || n <= 0, 0)) return 0;
    const uint32_t abase = rd32(g + 0x025EFE48u), asize = 64u * rd32(g + 0x025EFE4Cu);
    const uint32_t bytes = (uint32_t)n * 0x18u;
    const int ovl = (src < abase + asize && src + bytes > abase);
    if (ovl) vj_sync_site(__LINE__);
    vj_op *o = post_begin(g);
    const u8 *sd;
    if (nc_can_use(g, src, bytes, ovl)) { sd = g + src; nc_note(src, bytes); s_nc_ops++; }
    else {
        sd = snap(g + src, bytes);
        if (!sd) { vj_sync_site(__LINE__); return 0; }
    }
    o->kind = OP_XF29; o->n = (uint32_t)n; o->dst = dst; o->src = src; o->sd = sd; o->p24 = (uint32_t)p24; o->shadow = 0;
    memcpy(o->m, m, 48);
    post_commit(!sa2v_vj_defer_pub);
    S.ops29++; S.verts29 += (uint32_t)n;
    return 1;
}
int sa2v_vj_post_xf2c(uint8_t *g, uint32_t dstb, uint32_t src, int32_t n, uint32_t mode, int p24, const uint8_t *m) {
    if (__builtin_expect(!G, 0)) G = g;
    if (__builtin_expect(!sa2v_vj_hooks_p || s_mode != 1 || vj_garden_block(g) || !cpk_on_exact() || s_pool || n <= 0, 0)) return 0;
    const uint32_t abase = rd32(g + 0x025EFE48u), asize = 64u * rd32(g + 0x025EFE4Cu);
    const uint32_t bytes = (uint32_t)n * 0x1Cu;
    const int ovl = (src < abase + asize && src + bytes > abase);
    if (ovl) vj_sync_site(__LINE__);
    vj_op *o = post_begin(g);
    const u8 *sd;
    if (nc_can_use(g, src, bytes, ovl)) { sd = g + src; nc_note(src, bytes); s_nc_ops++; }
    else {
        sd = snap(g + src, bytes);
        if (!sd) { vj_sync_site(__LINE__); return 0; }
    }
    o->kind = OP_XF2C; o->n = (uint32_t)n; o->dst = dstb; o->src = src; o->sd = sd; o->mode = mode; o->p24 = (uint32_t)p24; o->shadow = 0;
    memcpy(o->m, m, 48);
    post_commit(!sa2v_vj_defer_pub);
    S.ops2c++; S.verts2c += (uint32_t)n;
    return 1;
}
/* Wave 30A: post fused Core 1 shape-morph + transform for an entire vertex list (zero morph scratch, zero snap memcpy) */
static inline int vj_ovl(uint32_t a, uint32_t nb, uint32_t b, uint32_t mb) {
    return nb && mb && a < b + mb && b < a + nb;
}
int sa2v_vj_post_morph_vlist(uint8_t *g, uint32_t vl0, uint32_t varr,
                             uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4,
                             float frame, uint32_t a7, int shd_skip_n, int p24, const uint8_t *m) {
    if (!sa2v_vj_hooks_p || s_mode != 1 || s_pool || sa2v_vtx_nocopy != 1) return 0;
    if (shd_skip_n) { if (!sa2v_shd_job) return 0; }
    else            { if (sa2v_vj_mode() != 1 || !cpk_on_exact() || cur_def) return 0; }
    uint32_t p = vl0, tot_v = 0u;
    for (unsigned nc = 0u; ; nc++) {
        if (nc >= 32u) return 0;
        const uint32_t w = rd32(g + p), typ = w & 0xFFu;
        if (typ == 0xFFu) break;
        const uint32_t w2 = rd32(g + p + 4u), cnt = w2 >> 16, sz = w >> 16;
        if (cnt == 0u || cnt >= 4096u) return 0;
        if (typ == 0x29u) {
        } else if (typ == 0x2Cu) {
            if ((((w & 0x7FFFu) >> 8) & 0xFFu) > 2u) return 0;
        } else {
            return 0;
        }
        tot_v += cnt;
        p += 4u + 4u * sz;
    }
    if (!tot_v) return 0;
    const uint32_t vl_bytes = (p + 4u) - vl0, kbytes = tot_v * 12u;
    const uint32_t abase = rd32(g + 0x025EFE48u), asize = 64u * rd32(g + 0x025EFE4Cu);
    const uint32_t mb = rd32(g + 0x02670540u), msz = (mb >= 0x00400000u) ? 0x10000u : 0u;
    if (vj_ovl(vl0, vl_bytes, abase, asize) || vj_ovl(vl0, vl_bytes, mb, msz)) return 0;

    uint32_t pa = 0u, pb = 0u, na = 0u, nb = 0u;
    float t = 0.0f, w1 = 1.0f, t2 = 0.0f, w0 = 1.0f;
    if (a1) {
        uint32_t klo = 0u, khi = 0u;
        t = vj_morph_keys8(g, a1, a2, frame, &klo, &khi, p24);
        w1 = (float)(p24 ? (double)(float)(1.0 - (double)t) : (1.0 - (double)t));
        pa = rd32(g + klo + 4u); pb = rd32(g + khi + 4u);
        if (vj_ovl(pa, kbytes, abase, asize) || vj_ovl(pb, kbytes, abase, asize) ||
            vj_ovl(pa, kbytes, mb, msz) || vj_ovl(pb, kbytes, mb, msz)) return 0;
    }
    const int do_n = (a3 != 0u && !shd_skip_n);
    if (do_n) {
        uint32_t klo = 0u, khi = 0u;
        t2 = vj_morph_keys8(g, a3, a4, frame, &klo, &khi, p24);
        w0 = (float)(p24 ? (double)(float)(1.0 - (double)t2) : (1.0 - (double)t2));
        na = rd32(g + klo + 4u); nb = rd32(g + khi + 4u);
        if (vj_ovl(na, kbytes, abase, asize) || vj_ovl(nb, kbytes, abase, asize) ||
            vj_ovl(na, kbytes, mb, msz) || vj_ovl(nb, kbytes, mb, msz)) return 0;
    }

    p = vl0;
    for (;;) {
        const uint32_t w = rd32(g + p), typ = w & 0xFFu;
        if (typ == 0xFFu) break;
        const uint32_t w2 = rd32(g + p + 4u), cnt = w2 >> 16, sz = w >> 16;
        const uint32_t dst = varr + ((w2 & 0xFFFFu) << 5);
        const uint32_t src = p + 8u, ckb = cnt * 12u;
        if (shd_skip_n && !a1) {
            if (typ == 0x29u) sa2v_vj_post_e520(g, dst, src, (int32_t)cnt, p24, m);
            else              sa2v_vj_post_ef90(g, dst, src, (int32_t)cnt, ((w & 0x7FFFu) >> 8) & 0xFFu, p24, m);
        } else {
            vj_op *o = post_begin(g);
            const uint32_t m2c = (typ == 0x29u) ? 3u : (((w & 0x7FFFu) >> 8) & 0xFFu);
            o->kind = OP_MORPH_XF;
            o->n = cnt;
            o->dst = dst;
            o->src = src;
            o->sd = g + src;
            o->mode = m2c | ((uint32_t)(shd_skip_n != 0) << 2) | ((uint32_t)(a7 != 0u) << 3) |
                      ((uint32_t)(a1 != 0u) << 4) | ((uint32_t)(do_n != 0) << 5);
            o->p24 = (uint32_t)p24;
            o->shadow = 0u;
            memcpy(o->m, m, 48u);
            vj_morph *mp = &morph_p[p_head % NOPS];
            mp->pa = pa; mp->pb = pb; mp->na = na; mp->nb = nb;
            mp->w1 = w1; mp->t = t; mp->w0 = w0; mp->t2 = t2;
            nc_note(src, cnt * (typ == 0x29u ? 0x18u : 0x1Cu));
            if (a1) { nc_note(pa, ckb); nc_note(pb, ckb); }
            if (do_n) { nc_note(na, ckb); nc_note(nb, ckb); }
            post_commit(!sa2v_vj_defer_pub);
            s_nc_ops++;
            if (typ == 0x29u) { S.ops29++; S.verts29 += cnt; } else { S.ops2c++; S.verts2c += cnt; }
        }
        if (a1) { pa += ckb; pb += ckb; }
        if (do_n) { na += ckb; nb += ckb; }
        p += 4u + 4u * sz;
    }
    return 1;
}
/* Wave 34B: post fused Core 1 shape-link 4-way morph blend + transform (eliminates Core 0 sub_785820 + sa2v_vj_wr_range stalls) */
int sa2v_vj_post_morph_link_vlist(uint8_t *g, uint32_t vl0, uint32_t varr,
                                  uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, float f0,
                                  uint32_t a6, uint32_t a7, uint32_t a8, uint32_t a9, float f1,
                                  float rate, uint32_t bswap, int shd_skip_n, int p24, const uint8_t *m) {
    if (!sa2v_vj_hooks_p || s_mode != 1 || s_pool || sa2v_vtx_nocopy != 1) return 0;
    if (shd_skip_n) { if (!sa2v_shd_job) return 0; }
    else            { if (sa2v_vj_mode() != 1 || !cpk_on_exact() || cur_def) return 0; }
    uint32_t p = vl0, tot_v = 0u;
    for (unsigned nc = 0u; ; nc++) {
        if (nc >= 32u) return 0;
        const uint32_t w = rd32(g + p), typ = w & 0xFFu;
        if (typ == 0xFFu) break;
        const uint32_t w2 = rd32(g + p + 4u), cnt = w2 >> 16, sz = w >> 16;
        if (cnt == 0u || cnt >= 4096u) return 0;
        if (typ == 0x29u) {
        } else if (typ == 0x2Cu) {
            if ((((w & 0x7FFFu) >> 8) & 0xFFu) > 2u) return 0;
        } else {
            return 0;
        }
        tot_v += cnt;
        p += 4u + 4u * sz;
    }
    if (!tot_v) return 0;
    const uint32_t vl_bytes = (p + 4u) - vl0, kbytes = tot_v * 12u;
    const uint32_t abase = rd32(g + 0x025EFE48u), asize = 64u * rd32(g + 0x025EFE4Cu);
    const uint32_t mb = rd32(g + 0x02670540u), msz = (mb >= 0x00400000u) ? 0x10000u : 0u;
    if (vj_ovl(vl0, vl_bytes, abase, asize) || vj_ovl(vl0, vl_bytes, mb, msz)) return 0;

    const float wl1 = (float)(p24 ? (double)(float)(1.0 - (double)rate) : (1.0 - (double)rate));
    uint32_t pa1 = 0u, pb1 = 0u, pa2 = 0u, pb2 = 0u, na1 = 0u, nb1 = 0u, na2 = 0u, nb2 = 0u;
    float kpa1 = 0.0f, kpb1 = 0.0f, kpa2 = 0.0f, kpb2 = 0.0f;
    float kna1 = 0.0f, knb1 = 0.0f, kna2 = 0.0f, knb2 = 0.0f;
    if (a1) {
        uint32_t klo = 0u, khi = 0u;
        const float tp1 = vj_morph_keys8(g, a1, a2, f0, &klo, &khi, p24);
        const float wp1 = (float)(p24 ? (double)(float)(1.0 - (double)tp1) : (1.0 - (double)tp1));
        pa1 = rd32(g + klo + 4u); pb1 = rd32(g + khi + 4u);
        if (vj_ovl(pa1, kbytes, abase, asize) || vj_ovl(pb1, kbytes, abase, asize) ||
            vj_ovl(pa1, kbytes, mb, msz) || vj_ovl(pb1, kbytes, mb, msz)) return 0;
        kpa1 = wp1 * wl1; kpb1 = tp1 * wl1;
    }
    if (a6) {
        uint32_t klo = 0u, khi = 0u;
        const float tp2 = vj_morph_keys8(g, a6, a7, f1, &klo, &khi, p24);
        const float wp2 = (float)(p24 ? (double)(float)(1.0 - (double)tp2) : (1.0 - (double)tp2));
        pa2 = rd32(g + klo + 4u); pb2 = rd32(g + khi + 4u);
        if (vj_ovl(pa2, kbytes, abase, asize) || vj_ovl(pb2, kbytes, abase, asize) ||
            vj_ovl(pa2, kbytes, mb, msz) || vj_ovl(pb2, kbytes, mb, msz)) return 0;
        kpa2 = wp2 * rate; kpb2 = tp2 * rate;
    }
    const int do_n1 = (a3 != 0u && !shd_skip_n), do_n2 = (a8 != 0u && !shd_skip_n);
    if (do_n1) {
        uint32_t klo = 0u, khi = 0u;
        const float tn1 = vj_morph_keys8(g, a3, a4, f0, &klo, &khi, p24);
        const float wn1 = (float)(p24 ? (double)(float)(1.0 - (double)tn1) : (1.0 - (double)tn1));
        na1 = rd32(g + klo + 4u); nb1 = rd32(g + khi + 4u);
        if (vj_ovl(na1, kbytes, abase, asize) || vj_ovl(nb1, kbytes, abase, asize) ||
            vj_ovl(na1, kbytes, mb, msz) || vj_ovl(nb1, kbytes, mb, msz)) return 0;
        kna1 = wn1 * wl1; knb1 = tn1 * wl1;
    }
    if (do_n2) {
        uint32_t klo = 0u, khi = 0u;
        const float tn2 = vj_morph_keys8(g, a8, a9, f1, &klo, &khi, p24);
        const float wn2 = (float)(p24 ? (double)(float)(1.0 - (double)tn2) : (1.0 - (double)tn2));
        na2 = rd32(g + klo + 4u); nb2 = rd32(g + khi + 4u);
        if (vj_ovl(na2, kbytes, abase, asize) || vj_ovl(nb2, kbytes, abase, asize) ||
            vj_ovl(na2, kbytes, mb, msz) || vj_ovl(nb2, kbytes, mb, msz)) return 0;
        kna2 = wn2 * rate; knb2 = tn2 * rate;
    }
    const float ksp = (a1 ? 0.0f : wl1) + (a6 ? 0.0f : rate);
    const float ksn = (do_n1 ? 0.0f : wl1) + (do_n2 ? 0.0f : rate);
    const uint8_t mfl = (uint8_t)((a1 ? 1u : 0u) | (a6 ? 2u : 0u) | (do_n1 ? 4u : 0u) | (do_n2 ? 8u : 0u));

    p = vl0;
    for (;;) {
        const uint32_t w = rd32(g + p), typ = w & 0xFFu;
        if (typ == 0xFFu) break;
        const uint32_t w2 = rd32(g + p + 4u), cnt = w2 >> 16, sz = w >> 16;
        const uint32_t dst = varr + ((w2 & 0xFFFFu) << 5);
        const uint32_t src = p + 8u, ckb = cnt * 12u;
        if (shd_skip_n && !a1 && !a6) {
            if (typ == 0x29u) sa2v_vj_post_e520(g, dst, src, (int32_t)cnt, p24, m);
            else              sa2v_vj_post_ef90(g, dst, src, (int32_t)cnt, ((w & 0x7FFFu) >> 8) & 0xFFu, p24, m);
        } else {
            vj_op *o = post_begin(g);
            const uint32_t m2c = (typ == 0x29u) ? 3u : (((w & 0x7FFFu) >> 8) & 0xFFu);
            o->kind = OP_MORPH_LINK_XF;
            o->n = cnt;
            o->dst = dst;
            o->src = src;
            o->sd = g + src;
            o->mode = m2c | ((uint32_t)(shd_skip_n != 0) << 2) | ((uint32_t)(bswap != 0u) << 3);
            o->p24 = (uint32_t)p24;
            o->shadow = 0u;
            memcpy(o->m, m, 48u);
            vj_morph_link *mp = &morph_lp[p_head % NOPS];
            mp->pa1 = pa1; mp->pb1 = pb1; mp->pa2 = pa2; mp->pb2 = pb2;
            mp->na1 = na1; mp->nb1 = nb1; mp->na2 = na2; mp->nb2 = nb2;
            mp->kpa1 = kpa1; mp->kpb1 = kpb1; mp->kpa2 = kpa2; mp->kpb2 = kpb2; mp->ksp = ksp;
            mp->kna1 = kna1; mp->knb1 = knb1; mp->kna2 = kna2; mp->knb2 = knb2; mp->ksn = ksn;
            mp->flags = mfl;
            nc_note(src, cnt * (typ == 0x29u ? 0x18u : 0x1Cu));
            if (a1) { nc_note(pa1, ckb); nc_note(pb1, ckb); }
            if (a6) { nc_note(pa2, ckb); nc_note(pb2, ckb); }
            if (do_n1) { nc_note(na1, ckb); nc_note(nb1, ckb); }
            if (do_n2) { nc_note(na2, ckb); nc_note(nb2, ckb); }
            post_commit(!sa2v_vj_defer_pub);
            s_nc_ops++;
            if (typ == 0x29u) { S.ops29++; S.verts29 += cnt; } else { S.ops2c++; S.verts2c += cnt; }
        }
        if (a1) { pa1 += ckb; pb1 += ckb; }
        if (a6) { pa2 += ckb; pb2 += ckb; }
        if (do_n1) { na1 += ckb; nb1 += ckb; }
        if (do_n2) { na2 += ckb; nb2 += ckb; }
        p += 4u + 4u * sz;
    }
    return 1;
}
/* neon36: defer NCX st_mat (late materialisation of skipped rigid slots) to the vtx_jobs FIFO queue instead of syncing Core 0 */
int sa2v_vj_post_stmat(uint8_t *g, uint32_t dst, uint32_t src, int32_t n, int p24, int pos, int cp, const uint8_t *m) {
    if (__builtin_expect(!G, 0)) G = g;
    if (__builtin_expect(!sa2v_shd_job || !sa2v_vj_hooks_p || s_mode != 1 || (!pos && vj_garden_block(g)) || n <= 0, 0)) return 0;
    const uint32_t abase = rd32(g + 0x025EFE48u), asize = 64u * rd32(g + 0x025EFE4Cu);
    const uint32_t bytes = (uint32_t)n * 0x18u;
    const int ovl = (src < abase + asize && src + bytes > abase);
    if (ovl) vj_sync_site(__LINE__);
    vj_op *o = post_begin(g);
    const u8 *sd;
    if (nc_can_use(g, src, bytes, ovl)) { sd = g + src; nc_note(src, bytes); s_nc_ops++; }
    else {
        sd = snap(g + src, bytes);
        if (!sd) { vj_sync_site(__LINE__); return 0; }
    }
    o->kind = cp ? OP_CP29 : (pos ? OP_E520 : OP_XF29);
    o->n = (uint32_t)n; o->dst = dst; o->src = src; o->sd = sd; o->p24 = (uint32_t)p24; o->shadow = 0;
    if (!cp) memcpy(o->m, m, 48);
    post_commit(!sa2v_vj_defer_pub);
    return 1;
}
void sa2v_vj_wr_range(uint32_t lo, uint32_t hi) {
    if (sa2v_vtx_nocopy != 1 || p_head == p_done || hi <= nc_lo || lo >= nc_hi) return;
    p_done = LD(&Q.done);
    if (p_head == p_done) { nc_lo = 0xFFFFFFFFu; nc_hi = 0; return; }
    uint32_t t = 0;
    for (uint32_t k = p_done; k != p_head; k++) {
        const vj_op *o = &q[k % NOPS];
        if (o->kind == OP_MORPH_XF) {
            const uint32_t ssz = o->n * ((o->mode & 3u) == 3u ? 0x18u : 0x1Cu), ksz = o->n * 12u;
            const vj_morph *mp = &morph_p[k % NOPS];
            if ((o->src < hi && o->src + ssz > lo) ||
                ((o->mode & 16u) && ((mp->pa < hi && mp->pa + ksz > lo) || (mp->pb < hi && mp->pb + ksz > lo))) ||
                ((o->mode & 32u) && !(o->mode & 4u) && ((mp->na < hi && mp->na + ksz > lo) || (mp->nb < hi && mp->nb + ksz > lo))))
                t = k + 1u;
            continue;
        }
        if (o->kind == OP_MORPH_LINK_XF) {
            const uint32_t ssz = o->n * ((o->mode & 3u) == 3u ? 0x18u : 0x1Cu), ksz = o->n * 12u;
            const vj_morph_link *mp = &morph_lp[k % NOPS];
            if ((o->src < hi && o->src + ssz > lo) ||
                ((mp->flags & 1u) && ((mp->pa1 < hi && mp->pa1 + ksz > lo) || (mp->pb1 < hi && mp->pb1 + ksz > lo))) ||
                ((mp->flags & 2u) && ((mp->pa2 < hi && mp->pa2 + ksz > lo) || (mp->pb2 < hi && mp->pb2 + ksz > lo))) ||
                ((mp->flags & 4u) && ((mp->na1 < hi && mp->na1 + ksz > lo) || (mp->nb1 < hi && mp->nb1 + ksz > lo))) ||
                ((mp->flags & 8u) && ((mp->na2 < hi && mp->na2 + ksz > lo) || (mp->nb2 < hi && mp->nb2 + ksz > lo))))
                t = k + 1u;
            continue;
        }
        uint32_t nb = 0;
        if (o->kind == OP_XF29 || o->kind == OP_E520 || o->kind == OP_CP29) nb = o->n * 0x18u;
        else if (o->kind == OP_XF2C || o->kind == OP_EF90 || o->kind == OP_CP2C) nb = o->n * 0x1Cu;
        else continue;
        if (o->sd != o->gm + o->src) continue;   /* snapshotted, not zero-copy */
        if (o->src < hi && o->src + nb > lo) t = k + 1u;
    }
    if (!t) return;   /* no actual in-flight zero-copy overlap */
    if (!done_ge(t)) {
        const uint64_t us = sync_wait(t);
        if (us) { S.sync_waits++; S.sync_wait_us += us; }
        for (unsigned i = 0; i < 24; i++) if (sync_site[i].line == (unsigned)__LINE__ || !sync_site[i].n) { sync_site[i].line = (unsigned)__LINE__; sync_site[i].n++; if (us) { sync_site[i].waited++; sync_site[i].us += us; } break; }
    } else {
        p_done = LD(&Q.done);
    }
    if (p_head == p_done) { nc_lo = 0xFFFFFFFFu; nc_hi = 0; }
}
void sa2v_vj_gather_verify(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot, const float *uv, const uint8_t *inline_bytes) {
    static u8 *vbuf;                            /* (verify mode only: allocated with the shadow) */
    if (s_mode != 2 || !cur_def || cur_taint || nvtx > SA2V_CPK_MAXV) return;
    if (!vbuf && !(vbuf = (u8 *)malloc(SA2V_CPK_MAXV * 32u))) return;
    if (varr < sh_base) { S.v_oob++; return; }
    for (uint32_t i = 0; i < nvtx; i++) if (varr + ((uint32_t)slot[i] << 5) + 24u > sh_base + sh_size) { S.v_oob++; return; }
    ga.g = g; ga.varr = varr; ga.nvtx = nvtx; ga.slot = slot; ga.uv = uv; ga.shadow = 1;
    const uint32_t tk_v = ga_post(&ga_fill, vbuf);
    publish();
    ga_wait(tk_v);
    if (memcmp(vbuf, inline_bytes, nvtx * 32u)) S.v_gather_bad++; else S.v_gather_ok++;
}
/* vtx_garden_inline: in a garden the mode reads 0 between calls, so everything that asks (the strip hook's deferred gather, its pre-sync)
 * takes the exact vtx_jobs=0 path. Vita (evidence/chaoab1718, chaoab3): the call-level rule alone left 3.6 ms in the gardens because the strips
 * still deferred their gather to the worker (mode 1 && CPK_ON) although every 0x42D500 call ran inline. Inside a deferred call the mode stays. */
int sa2v_vj_mode(void) {
    if (!sa2v_vj_hooks_p) return 0;
    if (sa2v_vtx_garden_inline && !cur_def && G && garden_now(G) &&
        !(sa2v_vtx_garden_inline == 2 && sa2v_in_sonic_disp)) return 0;
    return s_mode;
}
int sa2v_vj_raw_fast; /* Wave 34B: inline-readable mirror of (sa2v_vj_hooks_p ? s_mode : 0) */
int sa2v_vj_raw_mode(void) { return sa2v_vj_hooks_p ? s_mode : 0; }
int sa2v_vj_post_xf23(uint8_t *g, uint32_t dst, uint32_t src, int32_t n, int xform, int p24, const uint8_t *m) {
    if (!sa2v_vj_hooks_p || s_mode != 1 || n <= 0) return 0;
    const uint32_t bytes = (uint32_t)n * 0x10u;
    if (src_overlaps(src, bytes)) { S.src_in_array++; return 0; }
    vj_op *o = post_begin(g);
    const u8 *sd = snap(g + src, bytes);
    if (!sd) { S.too_big++; return 0; }
    o->kind = OP_XF23; o->n = (uint32_t)n; o->dst = dst; o->src = src; o->sd = sd; o->mode = (uint32_t)(xform != 0); o->p24 = (uint32_t)p24; o->shadow = 0;
    if (xform) memcpy(o->m, m, 48);
    if (s_pool) rg_set(dst, dst + (uint32_t)n * 0x20u, 0u, 0u);
    cur_last_xf = post_commit(0);
    return 1;
}
uint32_t sa2v_vj_next_ticket(void) { return (s_mode == 1 && sa2v_vj_hooks_p) ? (p_head + 1u) : 0u; }
int sa2v_vj_done_ge(uint32_t t)    { return (s_mode != 1 || !sa2v_vj_hooks_p) ? 1 : done_ge(t); }
int sa2v_vj_has_pending(void) {
    if (!sa2v_vj_hooks_p || s_mode != 1) return 0;
    if (p_head == p_done) return 0;
    p_done = LD(&Q.done);
    return p_head != p_done;
}
int sa2v_vj_active(void) { return sa2v_vj_hooks_p != NULL; }

/* ============================================================================ lifecycle */
/* spin: ~0.5 ms of polls on the Vita (yield + load ~ 5 cycles): the worker stays awake across the gaps between the models
 * of one tree walk (Sonic: ~100 us), so a post rarely pays a semaphore signal; it sleeps between display passes */
void sa2v_vj_cfg_default(sa2v_vj_cfg *c) { memset(c, 0, sizeof *c); c->core = 3; c->prio = 180; c->spin = 50000; c->pool = 0; c->pool_core = 2; c->pool_prio = 0; c->pool_spin = 4000; }
static void cpk_sync(void) { vj_sync_site(__LINE__); }
#if defined(__arm__)
#include <psp2/kernel/sysmem.h>
static u8 *vj_shadow_alloc(uint32_t bytes) {   /* 2026-10-29: the 4 MB newlib heap cannot hold the 4 MB verify shadow */
    SceUID b = sceKernelAllocMemBlock("sa2v_vj_shadow", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, bytes, NULL);
    void *q = NULL;
    if (b < 0 || sceKernelGetMemBlockBase(b, &q) < 0) return NULL;
    return (u8 *)q;
}
#else
static u8 *vj_shadow_alloc(uint32_t bytes) { return (u8 *)malloc(bytes); }
#endif
/* the worker thread alone (no hooks): sa2v_vj_start, and sa2v_vj_worker_start for OP_AUX users when vtx_jobs is off */
static int vj_worker_up(const sa2v_vj_cfg *c) {
    if (Q.alive) return 0;
    C = *c;
    static int sems, bsem;
    if (!sems) {
        if (sa2v_plat_sem_init(&q_wsem) || sa2v_plat_sem_init(&q_started)) return -3;
        for (int i = 0; i < NWAIT; i++) if (sa2v_plat_sem_init(&W[i].sem)) return -3;
        sems = 1;
    }
    w_core_ok = 0; Q.quit = 0; Q.alive = 1;
    s_pool = c->pool > 0 && c->mode != 2;           /* (verify mode keeps the single FIFO: its shadow copy is per call) */
    if (!s_pool) C.pool = 0;
    if (sa2v_plat_thread_create(worker, NULL, 64u << 10, "sa2v_vtxjob")) { Q.alive = 0; return -4; }
    sa2v_plat_sem_wait(&q_started);
    if (w_core_ok < 0) { Q.alive = 0; return -5; }  /* the worker returned: core not usable, everything stays inline */
    if (C.pool >= 2 && C.mode == 1) {                /* the second worker: never on core 0 (main); if it cannot start the pool is the first worker alone */
        if (C.pool_core == 0) C.pool = 1;
        else {
            if (!bsem) { if (sa2v_plat_sem_init(&qb_wsem) || sa2v_plat_sem_init(&qb_started)) C.pool = 1; else bsem = 1; }
            if (C.pool >= 2) {
                wb_core_ok = 0; Qb_alive = 1; Qb_sleeping = 0; B_on = 1;
                if (sa2v_plat_thread_create(worker_b, NULL, 64u << 10, "sa2v_vtxjob_b")) { Qb_alive = 0; C.pool = 1; }
                else { sa2v_plat_sem_wait(&qb_started); if (wb_core_ok < 0) { Qb_alive = 0; C.pool = 1; } else b_up = 1; }
            }
        }
    }
    return 0;
}
int sa2v_vj_start(const sa2v_vj_cfg *c) {
#if !defined(__vita__) && !defined(__arm__)
    { const char *e = getenv("SA2V_VTX_STEAL"); if (e) sa2v_vtx_steal = atoi(e); }
    { const char *e = getenv("SA2V_VTX_GARDEN_INLINE"); if (e) sa2v_vtx_garden_inline = atoi(e); }   /* host harness: no run.cfg */
    { const char *e = getenv("SA2V_VTX_BIG"); if (e) sa2v_vtx_big = atoi(e); }
#endif
    if (sa2v_vj_hooks_p || Q.alive || !c || c->mode < 1 || c->mode > 2) return -1;
    if (c->mode == 2 && !sh && !(sh = vj_shadow_alloc(SH_CAP))) return -2;
    const int r = vj_worker_up(c);
    if (r) return r;
    s_mode = C.mode;
    sa2v_cpk_sync = cpk_sync;
#if !defined(__vita__) && !defined(__arm__)
    if (k_time < 0) { const char *e = getenv("SA2V_VTXJOB_KTIME"); k_time = e ? atoi(e) : 0; }
    if (k_time == 2) { __atomic_store_n(&sa2v_vj_hooks_p, &hooks_t, __ATOMIC_RELEASE); sa2v_vj_raw_fast = s_mode; return 0; }
#endif
    __atomic_store_n(&sa2v_vj_hooks_p, &hooks, __ATOMIC_RELEASE);
    sa2v_vj_raw_fast = s_mode;
    return 0;
}
int sa2v_vj_worker_start(const sa2v_vj_cfg *c) {
    if (!c) return -1;
    sa2v_vj_cfg w = *c; w.mode = 0;
    return vj_worker_up(&w);
}
int sa2v_vj_worker_alive(void) { return Q.alive && w_core_ok > 0; }
/* OP_AUX (main thread only, the queue's single producer): fn(arg) runs on the worker in FIFO order with the vertex ops */
uint32_t sa2v_vj_aux_post(void (*fn)(void *), void *arg) {
    if (!sa2v_vj_worker_alive() || p_head == 0xFFFFFFFFu) return 0;   /* (ticket 0 is reserved for "not posted") */
    vj_op *o = post_begin(G);
    o->kind = OP_AUX; o->sd = (const u8 *)arg; o->shadow = 0;
    aux_fn[p_head % NOPS] = fn;
    return post_commit(1);
}
int sa2v_vj_aux_done(uint32_t t) { return done_ge(t); }
/* For a cooperative OP_AUX job, called ON THE WORKER while it runs (S2 prep-ahead): the wait counter (changes when main or the GXM thread starts waiting for any ticket)
 * and whether ops are published behind the running op. Such a job returns at once when either says so: it never delays a vertex op by more than one of its items. */
uint32_t sa2v_vj_aux_yield_seq(void) { return __atomic_load_n(&aux_yield, __ATOMIC_RELAXED); }
int sa2v_vj_aux_behind(void) { return (uint32_t)(LD(&Q.head) - LD(&Q.done)) > 1u; }
uint64_t sa2v_vj_aux_wait(uint32_t t) { if (done_ge(t)) { p_done = LD(&Q.done); return 0; } return main_wait(t); }

void sa2v_vj_stop(void) {
    if (!sa2v_vj_hooks_p && !Q.alive) return;
    vj_sync_site(__LINE__);
    big_release();
    __atomic_store_n(&sa2v_vj_hooks_p, (const sa2v_vj_hooks *)NULL, __ATOMIC_RELEASE);
    sa2v_cpk_sync = NULL; s_mode = 0; sa2v_vj_raw_fast = 0;
    if (!Q.alive) return;
    __atomic_store_n(&Q.quit, 1u, __ATOMIC_SEQ_CST);
    sa2v_plat_sem_post(&q_wsem);
    if (b_up) { sa2v_plat_sem_post(&qb_wsem); sa2v_plat_sem_wait(&qb_started); b_up = 0; }   /* (not Qb_alive: the worker may have cleared it already) */
    sa2v_plat_sem_wait(&q_started);
    s_pool = 0;
}

/* live A/B (poc/sa2v-vita/src/ablive.c, run.cfg ab_live=vtx_jobs=0/1): pause = wait for the queue, uninstall the hooks;
 * the worker stays alive (it polls `spin` times, then sleeps on its semaphore: no core-3 time while paused). Call it only
 * at a frame boundary on the main thread (no 0x42D500 call in progress). Resume re-installs the hooks of the started mode.
 * Returns 0 done, 1 not now (a deferred call is open: try at the next boundary), < 0 refused (worker not started or verify
 * mode: its shadow copy is per call, but verify is a diagnostic and stays out of live switching). */
int sa2v_vj_pause(int paused) {
    if (!Q.alive || C.mode != 1) return -1;
    if (cur_def) return 1;
    if (paused) {
        if (!sa2v_vj_hooks_p) return 0;
        vj_sync_site(__LINE__);
        __atomic_store_n(&sa2v_vj_hooks_p, (const sa2v_vj_hooks *)NULL, __ATOMIC_RELEASE);
        sa2v_cpk_sync = NULL; s_mode = 0; sa2v_vj_raw_fast = 0;
    } else {
        if (sa2v_vj_hooks_p) return 0;
        s_mode = C.mode; sa2v_cpk_sync = cpk_sync;
        __atomic_store_n(&sa2v_vj_hooks_p, &hooks, __ATOMIC_RELEASE);
        sa2v_vj_raw_fast = s_mode;
    }
    return 0;
}

int sa2v_vj_pool_second(void) { return s_pool && b_up; }
int sa2v_vj_pool_now(void) { return !s_pool ? 0 : (b_up && LD(&B_on)) ? 2 : 1; }
int sa2v_vj_pool_set(int n) {
    if (!s_pool || !b_up || (n != 1 && n != 2)) return -1;
    if (n == 2) { __atomic_store_n(&B_on, 1u, __ATOMIC_SEQ_CST); sa2v_plat_sem_post(&qb_wsem); }
    else __atomic_store_n(&B_on, 0u, __ATOMIC_SEQ_CST);      /* the worker finishes the op it holds, then parks; the first worker keeps scheduling */
    return 0;
}
int sa2v_vj_pool_line(char *b, int cap) {
    if (!s_pool) return 0;
    const sa2v_vj_stats *t = &S;
    return snprintf(b, (size_t)cap,
        "VTXPOOL now %d (boot %d) | w0 core %d jobs %llu busy %.1f ms spin %.1f ms blocked-polls %llu sleeps %llu | w1 core %d jobs %llu busy %.1f ms spin %.1f ms blocked-polls %llu sleeps %llu | "
        "main waits: sync %.2f ms (%u), fill %.2f ms (%u), space %.2f ms; steals %u (%.2f ms)",
        sa2v_vj_pool_now(), C.pool, C.core, (unsigned long long)__atomic_load_n(&PS[0].jobs, __ATOMIC_RELAXED), (double)__atomic_load_n(&PS[0].busy_us, __ATOMIC_RELAXED) / 1000.0, (double)__atomic_load_n(&PS[0].spin_us, __ATOMIC_RELAXED) / 1000.0, (unsigned long long)__atomic_load_n(&PS[0].blocked, __ATOMIC_RELAXED), (unsigned long long)__atomic_load_n(&PS[0].sleeps, __ATOMIC_RELAXED),
        C.pool_core, (unsigned long long)__atomic_load_n(&PS[1].jobs, __ATOMIC_RELAXED), (double)__atomic_load_n(&PS[1].busy_us, __ATOMIC_RELAXED) / 1000.0, (double)__atomic_load_n(&PS[1].spin_us, __ATOMIC_RELAXED) / 1000.0, (unsigned long long)__atomic_load_n(&PS[1].blocked, __ATOMIC_RELAXED), (unsigned long long)__atomic_load_n(&PS[1].sleeps, __ATOMIC_RELAXED),
        (double)t->sync_wait_us / 1000.0, t->sync_waits, (double)__atomic_load_n(&t->fill_wait_us, __ATOMIC_RELAXED) / 1000.0, __atomic_load_n(&t->fill_waits, __ATOMIC_RELAXED),
        (double)t->space_wait_us / 1000.0, t->steals, (double)t->steal_us / 1000.0);
}
int sa2v_vj_line(char *b, int cap) {
    if (!S.calls_def && !S.calls_inline) return 0;
    const sa2v_vj_stats *t = &S;
    return snprintf(b, (size_t)cap,
        "CHUNKDRAW VTXJOB mode %d core %d prio %d frame %u | calls deferred %u inline %u (flag %u dl %u 2c-off %u nested %u) tainted %u | ops 29h %u (%u v) 2Ch %u (%u v) gather %u (%u v) | "
        "worker %.1f ms | snapshots %u KB, src in array %u, too big %u | waits: sync %u/%u %.2f ms, end %u %.2f ms, fill %u %.2f ms, space %u %.2f ms, wakes %u | "
        "verify regs %u/%u mem %u/%u gather %u/%u oob %u | clip %d deferred %u cp29 %u (%u v) cp2c %u (%u v)",
        s_mode, C.core, C.prio, G ? rd32(G + 0x01A5578Cu) : 0u, t->calls_def, t->calls_inline, t->inl_flag, t->inl_dl, t->inl_cpk, t->inl_nested, t->calls_tainted, t->ops29, t->verts29, t->ops2c, t->verts2c,
        t->opsg, t->vertsg, (double)__atomic_load_n(&t->worker_us, __ATOMIC_RELAXED) / 1000.0, (unsigned)(d_pos >> 10), t->src_in_array, t->too_big, t->sync_waits, t->syncs,
        (double)t->sync_wait_us / 1000.0, t->end_waits, (double)t->end_wait_us / 1000.0,
        __atomic_load_n(&t->fill_waits, __ATOMIC_RELAXED), (double)__atomic_load_n(&t->fill_wait_us, __ATOMIC_RELAXED) / 1000.0,
        t->space_waits, (double)t->space_wait_us / 1000.0, t->wakes,
        t->v_regs_ok, t->v_regs_bad, t->v_mem_ok, t->v_mem_bad, t->v_gather_ok, t->v_gather_bad, t->v_oob,
        sa2v_vj_clip, t->calls_clip, t->opscp29, t->vertscp29, t->opscp2c, t->vertscp2c);
}
int sa2v_vj_sync_line(char *b, int cap) {
    int l = snprintf(b, (size_t)cap, "VTXSYNC sites (source line: syncs with work pending / that waited, ms waited):");
    for (unsigned i = 0; i < 24 && sync_site[i].n && l < cap - 60; i++) l += snprintf(b + l, (size_t)(cap - l), " L%u: %u/%u %.1f ms;", sync_site[i].line, sync_site[i].n, sync_site[i].waited, (double)sync_site[i].us / 1000.0);
    if (S.range_syncs && l < cap - 80) l += snprintf(b + l, (size_t)(cap - l), " | L9000 = range syncs (chunk_fuse>=3): %u with work pending, %u needed no wait, %u waited for less than the whole queue", S.range_syncs, S.range_free, S.range_partial);
    if ((sa2v_vtx_garden_inline || S.inl_garden) && l < cap - 100) l += snprintf(b + l, (size_t)(cap - l), " | vtx_garden_inline %d: %u calls inline (Chao World areas 1-3/6/7)", sa2v_vtx_garden_inline, S.inl_garden);
    if ((sa2v_vtx_steal || S.steals) && l < cap - 120) l += snprintf(b + l, (size_t)(cap - l), " | vtx_steal %d: %u ops (%u v) run on main, %.2f ms inline; verify %u checked %u bad %u skipped", sa2v_vtx_steal, S.steals, S.steal_verts, (double)S.steal_us / 1000.0, S.sv_checked, S.sv_bad, S.sv_skip);
    if ((sa2v_vtx_big || S.big_ops || S.big_fail) && l < cap - 120) l += snprintf(b + l, (size_t)(cap - l), " | vtx_big %d: %u big ops (%u KB) with snapshots, ring segment allocated %u released %u failed %u, %s", sa2v_vtx_big, S.big_ops, (unsigned)(S.big_bytes >> 10), S.big_grows, S.big_frees, S.big_fail, dr_n == 2 ? "2 segments now" : "1 segment now");
    return l;
}
void sa2v_vj_dump(void (*sink)(const char *)) {
    char b[900];
    if (!sa2v_vj_line(b, sizeof b)) return;
#if !defined(__vita__) && !defined(__arm__)
    if (k_time > 0) { const size_t n = strlen(b); snprintf(b + n, sizeof b - n, " | kernel ns 29h %llu 2Ch %llu gather %llu | main hooks tsc %llu",
        (unsigned long long)sa2v_vj_kind_ns[1], (unsigned long long)sa2v_vj_kind_ns[2], (unsigned long long)sa2v_vj_kind_ns[3],
        (unsigned long long)sa2v_vj_main_ns); }
#endif
    if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    if (sa2v_vj_pool_line(b, sizeof b)) { if (sink) sink(b); else fprintf(stderr, "%s\n", b); }
    if (!s_pool) { snprintf(b, sizeof b, "VTXIDLE spin %u polls | idle episodes %llu, polled %.1f ms, went to sleep %llu times, slept %.1f ms | jobs %.1f ms | main: wakes %u, sync waits %u %.2f ms, steals %u",
        C.spin, (unsigned long long)__atomic_load_n(&PS[0].blocked, __ATOMIC_RELAXED), (double)__atomic_load_n(&PS[0].spin_us, __ATOMIC_RELAXED) / 1000.0, (unsigned long long)__atomic_load_n(&PS[0].sleeps, __ATOMIC_RELAXED),
        (double)__atomic_load_n(&s_idle_slept_us, __ATOMIC_RELAXED) / 1000.0, (double)__atomic_load_n(&S.worker_us, __ATOMIC_RELAXED) / 1000.0, S.wakes, S.sync_waits, (double)S.sync_wait_us / 1000.0, S.steals);
        if (sink) sink(b); else fprintf(stderr, "%s\n", b); }
    if (sa2v_vtx_nocopy || sa2v_shd_job) {
        snprintf(b, sizeof b, "VTXNOCOPY mode %d shd_job %d | zero-copy ops %u | ef90 %u sgather %u | verify ok %u bad %u",
            sa2v_vtx_nocopy, sa2v_shd_job, s_nc_ops, s_ef90_ops, s_sg_ops, __atomic_load_n(&s_nc_vok, __ATOMIC_RELAXED), __atomic_load_n(&s_nc_vbad, __ATOMIC_RELAXED));
        if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    }
}

#if !defined(__vita__)
/* host: SA2V_VTXJOB=N starts it before main (the harness has no run.cfg); the line is printed at exit */
#include <stdlib.h>
static void host_exit(void) { sa2v_vj_dump(NULL); }
__attribute__((constructor)) static void host_start(void) {
    const char *e = getenv("SA2V_VTXJOB");
    if (!e || atoi(e) <= 0) return;
    sa2v_vj_cfg c; sa2v_vj_cfg_default(&c); c.mode = atoi(e); c.core = -1; c.prio = 0;
    if (getenv("SA2V_VTXJOB_SPIN")) c.spin = (uint32_t)atoi(getenv("SA2V_VTXJOB_SPIN"));
    if (getenv("SA2V_VTX_POOL")) c.pool = atoi(getenv("SA2V_VTX_POOL")), c.pool_core = -1, c.pool_spin = 50;   /* host: vtx_pool */
    if (getenv("SA2V_VTXCLIP")) sa2v_vj_clip = atoi(getenv("SA2V_VTXCLIP"));   /* host: vtx_clip */
    const int r = sa2v_vj_start(&c);
    fprintf(stderr, "VTXJOB host start mode %d -> %d\n", c.mode, r);
    if (!r) atexit(host_exit);
}
#endif
