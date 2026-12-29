/* Native replacements for the hottest Ninja vertex code (the game transforms chunk-model vertices on the CPU and
 * draws them with DrawPrimitiveUP). In the intro on the Vita, njCalcPoint alone was ~8 % of all CPU samples and the
 * vertex loops calling it several more (evidence/sa2v-vita-03/crifloat2). Like runtime/native/sa2v_native_cri.c,
 * each function here defines the symbol sub_X, so the link uses it instead of the translated function.
 *
 * Precision: x87 arithmetic depends on the guest thread's precision control. Under PC24 (the main thread after
 * D3D9 CreateDevice) every x87 result is rounded to a 24-bit significand, which is float arithmetic as long as no
 * intermediate leaves float's exponent range (matrices and vertices do not); under PC53/PC64 the x87 keeps double
 * (or wider) intermediates and rounds to float only at a float store. Both paths are here and pick the guest's mode,
 * so the results match the translated code bit for bit (tools/x87sem/difftest/ninja_native_diff.sh). */
#include <stdint.h>
#include <string.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
/* per-native call counters (host profiling tools read them; nobody on the Vita): compiled out there unless
 * SA2V_NATIVE_COUNTERS is defined (a load, add and store per call saved) */
#ifndef NCOUNT
#if defined(__arm__) && !defined(SA2V_NATIVE_COUNTERS)
#define NCOUNT(c) ((void)0)
#else
#define NCOUNT(c) ((c)++)
#endif
#endif

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#endif

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) { *(f32a *)p = v; }
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }

/* M (3x4, rows of 4 floats: m[0..2] rotation, m[3] translation) times v, as the guest orders the operations */
static inline void calc_f(const u8 *m, const u8 *v, int point, float out[3]) {
    float x = ldf(m + 0x04) * ldf(v + 4) + ldf(m + 0x00) * ldf(v + 0); x = x + ldf(m + 0x08) * ldf(v + 8);
    float y = ldf(m + 0x10) * ldf(v + 0) + ldf(m + 0x14) * ldf(v + 4); y = y + ldf(m + 0x18) * ldf(v + 8);
    float z = ldf(m + 0x20) * ldf(v + 0) + ldf(m + 0x24) * ldf(v + 4); z = z + ldf(m + 0x28) * ldf(v + 8);
    if (point) { x = ldf(m + 0x0C) + x; y = ldf(m + 0x1C) + y; z = ldf(m + 0x2C) + z; }
    out[0] = x; out[1] = y; out[2] = z;
}
static inline void calc_d(const u8 *m, const u8 *v, int point, float out[3]) {
    double x = (double)ldf(m + 0x04) * ldf(v + 4) + (double)ldf(m + 0x00) * ldf(v + 0); x = x + (double)ldf(m + 0x08) * ldf(v + 8);
    double y = (double)ldf(m + 0x10) * ldf(v + 0) + (double)ldf(m + 0x14) * ldf(v + 4); y = y + (double)ldf(m + 0x18) * ldf(v + 8);
    double z = (double)ldf(m + 0x20) * ldf(v + 0) + (double)ldf(m + 0x24) * ldf(v + 4); z = z + (double)ldf(m + 0x28) * ldf(v + 8);
    float fx = (float)x, fy = (float)y, fz = (float)z;     /* the guest stores each row to a float temporary */
    if (point) { fx = (float)((double)ldf(m + 0x0C) + fx); fy = (float)((double)ldf(m + 0x1C) + fy); fz = (float)((double)ldf(m + 0x2C) + fz); }
    out[0] = fx; out[1] = fy; out[2] = fz;
}

/* the Vita sampler's "current guest function" (defined in the glue; weak default in runtime/com/sa2v_com.c) */
__attribute__((weak)) volatile uint32_t sa2v_cur_fn;   /* weak: the glue (or sa2v_com.c) provides it; also lets ninja_native_diff link */

uint32_t sa2v_native_ninja_calls[2];

/* guest 0x00426CC0, njCalcPoint (eax the matrix, ecx the input vector, edx the output, a byte on the stack: 0 = a
 * point, translation added; nonzero = a direction). Plain `ret`, the caller pops the byte's slot. All three rows
 * are computed before any is stored (in-place calls work). Registers other than ESP are unchanged. */
void *sub_426cc0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    sa2v_cur_fn = 0x426CC0U;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    const int point = g[E + 4] == 0;
    float r[3];
    if (pc24(s)) calc_f(g + rd32(s + N_EAX), g + rd32(s + N_ECX), point, r);
    else calc_d(g + rd32(s + N_EAX), g + rd32(s + N_ECX), point, r);
    u8 *o = g + rd32(s + N_EDX);
    stf(o, r[0]); stf(o + 4, r[1]); stf(o + 8, r[2]);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja_calls[0]);
    return memory;
}

/* NCX piece 2 (sa2v_ncx.c): the transform branch of 0x42E440 below for n vertices, with the matrix given as its 48 bytes (m) and the precision flag as a value:
 * the same operations in the same order (calc_f / calc_d, the normal's three rows, -1 at +18h), so a slot range the engine skipped can be written later exactly
 * as the stock vertex pass would have (verified against the stock bytes by ncx_vskip=2). o = the first destination slot, v = the first source vertex (18h each). */
#if defined(__ARM_NEON)
/* neon14: 2-vertex (4x 3-vector) NEON vld3q_f32/vst3_f32 transform for PC24 type-29h vertices; -0.0f in normal lanes is the IEEE-754 identity! */
static void n29_xform_neon(u8 *o, const u8 *m, const u8 *v, int32_t n) {
    const float32x4_t vm00 = vdupq_n_f32(ldf(m + 0x00)), vm01 = vdupq_n_f32(ldf(m + 0x04)), vm02 = vdupq_n_f32(ldf(m + 0x08));
    const float32x4_t vm10 = vdupq_n_f32(ldf(m + 0x10)), vm11 = vdupq_n_f32(ldf(m + 0x14)), vm12 = vdupq_n_f32(ldf(m + 0x18));
    const float32x4_t vm20 = vdupq_n_f32(ldf(m + 0x20)), vm21 = vdupq_n_f32(ldf(m + 0x24)), vm22 = vdupq_n_f32(ldf(m + 0x28));
    const float tx_arr[4] = { ldf(m + 0x0C), -0.0f, ldf(m + 0x0C), -0.0f };
    const float ty_arr[4] = { ldf(m + 0x1C), -0.0f, ldf(m + 0x1C), -0.0f };
    const float tz_arr[4] = { ldf(m + 0x2C), -0.0f, ldf(m + 0x2C), -0.0f };
    const float32x4_t vtx = vld1q_f32(tx_arr), vty = vld1q_f32(ty_arr), vtz = vld1q_f32(tz_arr);
    int32_t i = 0;
    for (; i + 2 <= n; i += 2, o += 0x40, v += 0x30) {
        if (i + 4 <= n) __builtin_prefetch(v + 0x60, 0, 1);
        const float32x4x3_t in = vld3q_f32((const float *)v);
        const float32x4_t rx = vaddq_f32(vtx, vaddq_f32(vaddq_f32(vmulq_f32(vm01, in.val[1]), vmulq_f32(vm00, in.val[0])), vmulq_f32(vm02, in.val[2])));
        const float32x4_t ry = vaddq_f32(vty, vaddq_f32(vaddq_f32(vmulq_f32(vm10, in.val[0]), vmulq_f32(vm11, in.val[1])), vmulq_f32(vm12, in.val[2])));
        const float32x4_t rz = vaddq_f32(vtz, vaddq_f32(vaddq_f32(vmulq_f32(vm20, in.val[0]), vmulq_f32(vm21, in.val[1])), vmulq_f32(vm22, in.val[2])));
        const float32x2x3_t o0 = {{ vget_low_f32(rx),  vget_low_f32(ry),  vget_low_f32(rz)  }};
        const float32x2x3_t o1 = {{ vget_high_f32(rx), vget_high_f32(ry), vget_high_f32(rz) }};
        vst3_f32((float *)o, o0);
        wr32(o + 0x18, 0xFFFFFFFFu);
        vst3_f32((float *)(o + 0x20), o1);
        wr32(o + 0x38, 0xFFFFFFFFu);
    }
    for (; i < n; i++, o += 0x20, v += 0x18) {
        float p[3];
        calc_f(m, v, 1, p);
        stf(o, p[0]); stf(o + 4, p[1]); stf(o + 8, p[2]);
        const float n0 = ldf(v + 0x0C), n1 = ldf(v + 0x10), n2 = ldf(v + 0x14);
        const float ny = (ldf(m + 0x10) * n0 + ldf(m + 0x14) * n1) + ldf(m + 0x18) * n2;
        const float nz = (ldf(m + 0x20) * n0 + ldf(m + 0x24) * n1) + ldf(m + 0x28) * n2;
        const float nx = (ldf(m + 0x04) * n1 + ldf(m + 0x00) * n0) + ldf(m + 0x08) * n2;
        stf(o + 0x0C, nx); stf(o + 0x10, ny); stf(o + 0x14, nz);
        wr32(o + 0x18, 0xFFFFFFFFu);
    }
}
#endif
void sa2v_n29_xform(u8 *o, const u8 *m, const u8 *v, int32_t n, int p24) {
#if defined(__ARM_NEON)
    if (p24 && n >= 2 && !(o < v + (size_t)n * 0x18u && v < o + (size_t)n * 0x20u)) {
        n29_xform_neon(o, m, v, n);
        return;
    }
#endif
    for (int32_t i = 0; i < n; i++, o += 0x20, v += 0x18) {
        float p[3], nx, ny, nz;
        if (p24) {
            calc_f(m, v, 1, p);
            stf(o, p[0]); stf(o + 4, p[1]); stf(o + 8, p[2]);
            const float n0 = ldf(v + 0x0C), n1 = ldf(v + 0x10), n2 = ldf(v + 0x14);
            ny = ldf(m + 0x10) * n0 + ldf(m + 0x14) * n1; ny = ny + ldf(m + 0x18) * n2;
            nz = ldf(m + 0x20) * n0 + ldf(m + 0x24) * n1; nz = nz + ldf(m + 0x28) * n2;
            nx = ldf(m + 0x04) * n1 + ldf(m + 0x00) * n0; nx = nx + ldf(m + 0x08) * n2;
        } else {
            calc_d(m, v, 1, p);
            stf(o, p[0]); stf(o + 4, p[1]); stf(o + 8, p[2]);
            const double n0 = ldf(v + 0x0C), n1 = ldf(v + 0x10), n2 = ldf(v + 0x14);
            ny = (float)(((double)ldf(m + 0x10) * n0 + (double)ldf(m + 0x14) * n1) + (double)ldf(m + 0x18) * n2);
            nz = (float)(((double)ldf(m + 0x20) * n0 + (double)ldf(m + 0x24) * n1) + (double)ldf(m + 0x28) * n2);
            nx = (float)(((double)ldf(m + 0x04) * n1 + (double)ldf(m + 0x00) * n0) + (double)ldf(m + 0x08) * n2);
        }
        stf(o + 0x0C, nx); stf(o + 0x10, ny); stf(o + 0x14, nz);
        wr32(o + 0x18, 0xFFFFFFFFu);
    }
}
int sa2v_n29_pc24(const void *state) { return pc24((const u8 *)state); }
/* the position-only sibling (the shadow branch's 0x42E520: sa2v_shadownat.c e520_nat): 3 floats per slot, nothing else */
void sa2v_n29_xform_pos(u8 *o, const u8 *m, const u8 *v, int32_t n, int p24) {
    for (int32_t i = 0; i < n; i++, o += 0x20, v += 0x18) {
        float p[3];
        if (p24) calc_f(m, v, 1, p); else calc_d(m, v, 1, p);
        stf(o, p[0]); stf(o + 4, p[1]); stf(o + 8, p[2]);
    }
}
/* guest 0x0042E440 (eax -> {dst, src, count}; a dword flag on the stack; plain `ret`): for each of `count` vertices
 * (source stride 18h: position, normal; destination stride 20h: position, normal, then -1 at +18h): with the flag,
 * the position through njCalcPoint with the current matrix [0x01A557FC] and the normal through its 3x3 part;
 * without it, a plain copy of the six floats. Registers as the guest leaves them: ECX/EDX past the last vertex,
 * EAX the matrix (flag) or the last copied dword (no flag), unchanged when count <= 0. */
void *sub_42e440(void *state, uint32_t pc, void *memory) {
    (void)pc;
    sa2v_cur_fn = 0x42E440U;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), st = rd32(s + N_EAX);
    uint32_t dst = rd32(g + st), src = rd32(g + st + 4), eax = st;
    const int32_t n = (int32_t)rd32(g + st + 8);
    const int xform = rd32(g + E + 4) != 0, p24 = pc24(s);
    const uint32_t mat = rd32(g + 0x01A557FCu);
    const u8 *m = g + mat;
#if defined(__ARM_NEON)
    if (xform && p24 && n >= 2 && !(dst < src + (uint32_t)n * 0x18u && src < dst + (uint32_t)n * 0x20u)) {
        n29_xform_neon(g + dst, m, g + src, n);
        eax = mat;
        src += (uint32_t)n * 0x18u;
        dst += (uint32_t)n * 0x20u;
    } else
#endif
    for (int32_t i = 0; i < n; i++, dst += 0x20) {
        u8 *o = g + dst; const u8 *v = g + src;
        if (xform) {
            float p[3], nx, ny, nz;
            if (p24) {
                calc_f(m, v, 1, p);
                stf(o, p[0]); stf(o + 4, p[1]); stf(o + 8, p[2]);
                const float n0 = ldf(v + 0x0C), n1 = ldf(v + 0x10), n2 = ldf(v + 0x14);
                ny = ldf(m + 0x10) * n0 + ldf(m + 0x14) * n1; ny = ny + ldf(m + 0x18) * n2;
                nz = ldf(m + 0x20) * n0 + ldf(m + 0x24) * n1; nz = nz + ldf(m + 0x28) * n2;
                nx = ldf(m + 0x04) * n1 + ldf(m + 0x00) * n0; nx = nx + ldf(m + 0x08) * n2;
            } else {
                calc_d(m, v, 1, p);
                stf(o, p[0]); stf(o + 4, p[1]); stf(o + 8, p[2]);
                const double n0 = ldf(v + 0x0C), n1 = ldf(v + 0x10), n2 = ldf(v + 0x14);
                ny = (float)(((double)ldf(m + 0x10) * n0 + (double)ldf(m + 0x14) * n1) + (double)ldf(m + 0x18) * n2);
                nz = (float)(((double)ldf(m + 0x20) * n0 + (double)ldf(m + 0x24) * n1) + (double)ldf(m + 0x28) * n2);
                nx = (float)(((double)ldf(m + 0x04) * n1 + (double)ldf(m + 0x00) * n0) + (double)ldf(m + 0x08) * n2);
            }
            stf(o + 0x0C, nx); stf(o + 0x10, ny); stf(o + 0x14, nz);
            eax = mat;
        } else {
            for (int k = 0; k < 6; k++) wr32(o + 4 * k, rd32(v + 4 * k));
            eax = rd32(v + 0x14);
        }
        wr32(o + 0x18, 0xFFFFFFFFu);
        src += 0x18;
    }
    wr32(s + N_EAX, eax); wr32(s + N_ECX, src); wr32(s + N_EDX, dst);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja_calls[1]);
    return memory;
}
