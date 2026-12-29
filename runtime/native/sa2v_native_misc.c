/* Native replacements for hot guest library routines (see the per-function contracts below). Like
 * runtime/native/sa2v_native_ninja.c, each function defines the symbol sub_X, so the link uses it instead of the
 * translated function. Proven bit-identical (memory and registers) by tools/x87sem/difftest/misc_native_diff.sh. */
#include <stdint.h>
#include <string.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#include "sa2v_neon_cmp.h"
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
#  define N_EBX VITA_EBX
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_EBP VITA_EBP
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#  define N_SW  VITA_FPU_SW
#  define N_ST0 VITA_ST0
#  define N_STS VITA_ST_STRIDE
#  define N_DSB VITA_DSBASE
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_EBP HOST_EBP
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#  define N_SW  HOST_FPU_SW
#  define N_ST0 HOST_ST0
#  define N_STS HOST_ST_STRIDE
#  define N_DSB HOST_DSBASE
#endif

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
typedef float __attribute__((may_alias, aligned(4))) f32a;
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) { *(f32a *)p = v; }
static inline float u2f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
/* PC24 rounding exactly as the translated code does it (the __sa2v_pc24 marker of tools/vita_ir_cleanup.py): a
 * float conversion pair inside float's normal range (2^-125 <= |v| < 2^126), else the runtime's slow path, which
 * keeps the x87's wide exponent (tools/x87sem/runtime/sa2v_x87_rt.c). */
double __sa2v_round24_wide(double v);
static inline double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    const uint32_t e = (uint32_t)(b >> 52) & 2047u;
    return e - 898u < 251u ? (double)(float)v : __sa2v_round24_wide(v);
}
#include "sa2v_x87w.h"   /* x87-twins: X87W_R / the lean twin of the 0x783A30 blend (run.cfg x87w bit 4) */
extern int sa2v_r24x __attribute__((weak));

/* The x87 register stack as our semantics keep it (tools/x87sem/make_sa2v_x87.py step 8): TOP in status-word bits
 * 11-13, ST(i) in physical slot (TOP + i) & 7, each slot a double in its first 8 bytes. Used only to hand a value
 * to a translated callee in ST0 and take its result back. */
static inline void x87_push(u8 *s, double v) {
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    const unsigned top = ((sw >> 11) + 7u) & 7u;
    sw = (uint16_t)((sw & ~0x3800u) | (top << 11)); memcpy(s + N_SW, &sw, 2);
    memcpy(s + N_ST0 + N_STS * top, &v, 8);
}
static inline double x87_pop(u8 *s) {
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    const unsigned top = (sw >> 11) & 7u;
    double v; memcpy(&v, s + N_ST0 + N_STS * top, 8);
    sw = (uint16_t)((sw & ~0x3800u) | (((top + 1u) & 7u) << 11)); memcpy(s + N_SW, &sw, 2);
    return v;
}

uint32_t sa2v_native_misc_calls[22];

/* Profiling: the Vita function sampler reads sa2v_cur_fn, which translated code sets to its own address at entry
 * and after every call returns. Natives do the same, otherwise their time is charged to the translated caller
 * (that is why 0x5FB421, 0x783990, 0x42D650 and 0x42E660 looked hot: they call natives). */
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))

/* ECX/EDX left by the CRT's SSE2 block copy (guest 0x007AE5EC, _VEC_memcpy: cdecl (dst, src, n), reached from
 * memcpy only when n >= 256, [__sse2_available] != 0 and dst, src agree modulo 16). It copies forward in a way
 * whose result equals memmove for dst <= src. Remainders are C's truncating ones, as its cdq/xor/sub sequence. */
static void vec_regs(uint32_t d, uint32_t s, uint32_t n, uint32_t *ecx, uint32_t *edx) {
    const int32_t k = (int32_t)s % 16, j = (int32_t)d % 16;
    if ((k | j) == 0) {
        const uint32_t rem = n & 0x7F;
        *ecx = 0;
        *edx = rem ? s + n - rem : 0;
    } else if (k == j) {
        const uint32_t c = (uint32_t)(16 - k);
        vec_regs(d + c, s + c, n - c, ecx, edx);
    } else {
        *ecx = 0; *edx = n;
    }
}

/* guest 0x007AB860: the MSVC CRT memcpy (which is memmove: overlap-safe), cdecl (dst, src, n) on the stack, plain
 * `ret`. Writes exactly the n bytes at dst with memmove's result (the guest copies forward with dwords when
 * dst <= src or the ranges are disjoint, backward when src < dst < src + n; every path ends equal to memmove).
 * Out: EAX = dst; ECX/EDX = what the chosen path leaves (below); ESI/EDI/EBX/EBP restored; ESP = E + 4; DF 0.
 * XMM0-7 are clobbered by the SSE2 path (caller-saved, not modelled). The jump-table fragments 0x7AB990,
 * 0x7AB9E4... (lifted separately) are only reached from here, so their time goes away with this function. */
/* the body of sub_7ab860 without the register file: copies n bytes like the CRT memmove and returns the ECX/EDX the guest path
 * leaves (fps-char: also called directly by the strip natives, runtime/native/sa2v_native_ninja2.c / sa2v_shadownat.c) */
int sa2v_mm_fast;                 /* run.cfg mm_fast=0|1|2 (fps-char): 1 = small disjoint dword-multiple copies without the libc call, 2 = verify against libc */
unsigned sa2v_mm_fast_cnt[4];     /* fast copies, verify runs, verify mismatches */
/* disjoint copy of n (4..64, multiple of 4) bytes: inline word/pair moves without libc overhead or per-word asm barriers */
static inline void mm_small(u8 *d, const u8 *sp, uint32_t n) {
    uint32_t i = 0;
    for (; i + 16u <= n; i += 16u) {
        uint32_t v0, v1, v2, v3;
        __builtin_memcpy(&v0, sp + i, 4); __builtin_memcpy(&v1, sp + i + 4u, 4);
        __builtin_memcpy(&v2, sp + i + 8u, 4); __builtin_memcpy(&v3, sp + i + 12u, 4);
        __builtin_memcpy(d + i, &v0, 4); __builtin_memcpy(d + i + 4u, &v1, 4);
        __builtin_memcpy(d + i + 8u, &v2, 4); __builtin_memcpy(d + i + 12u, &v3, 4);
    }
    for (; i < n; i += 4u) {
        uint32_t v; __builtin_memcpy(&v, sp + i, 4); __builtin_memcpy(d + i, &v, 4);
    }
}
void sa2v_mm_core(u8 *g, uint32_t dst, uint32_t src, uint32_t n, uint32_t *pecx, uint32_t *pedx) {
    uint32_t ecx, edx;
    const int disjoint = (dst + n <= src) || (src + n <= dst);
    if (dst > src && dst < src + n) {                       /* backward copy */
        const uint32_t a = (dst + n - 4) & 3;
        if (a == 0) {
            const uint32_t q = n >> 2;
            edx = n & 3; ecx = q >= 8 ? 0 : (uint32_t)-q;
        } else if (n < 4) {
            ecx = n; edx = 3;
        } else {
            const uint32_t c = n - a, q = c >> 2;
            edx = c & 3; ecx = q >= 8 ? 0 : (uint32_t)-q;
        }
    } else if (n >= 0x100 && rd32(g + 0x01D19BA4u) != 0 && (dst & 15) == (src & 15)) {
        vec_regs(dst, src, n, &ecx, &edx);
    } else if ((dst & 3) == 0) {                            /* forward, dst aligned */
        const uint32_t q = n >> 2;
        edx = n & 3; ecx = q >= 8 ? 0 : q;
    } else if (n < 4) {
        ecx = n - 4; edx = 3;
    } else {
        const uint32_t c = n - 4 + (dst & 3), q = c >> 2;
        edx = c & 3; ecx = q >= 8 ? 0 : q;
    }
    if (sa2v_mm_fast && n && (n & 3u) == 0 && n <= 64 && disjoint) {
        if (sa2v_mm_fast == 1) { mm_small(g + dst, g + src, n); sa2v_mm_fast_cnt[0]++; }
        else {                                              /* verify: libc result vs the word copy on the same bytes */
            u8 keep[64], want[64];
            memcpy(keep, g + dst, n);
            memmove(g + dst, g + src, n); memcpy(want, g + dst, n);
            memcpy(g + dst, keep, n);
            mm_small(g + dst, g + src, n);
            sa2v_mm_fast_cnt[1]++;
            if (memcmp(want, g + dst, n)) sa2v_mm_fast_cnt[2]++;
        }
    } else if (n) {
        if (disjoint) memcpy(g + dst, g + src, n);
        else memmove(g + dst, g + src, n);
    }
    *pecx = ecx; *pedx = edx;
}

void *sub_7ab860(void *state, uint32_t pc, void *memory) {
    MARK(0x7ab860u);
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    const uint32_t dst = rd32(g + (uint32_t)(E + 4)), src = rd32(g + (uint32_t)(E + 8)), n = rd32(g + (uint32_t)(E + 12));
    uint32_t ecx, edx;
    sa2v_mm_core(g, dst, src, n, &ecx, &edx);
    wr32(s + N_EAX, dst); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_misc_calls[0]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00783A30: Ninja chunk-model shape morph (blends the vertex chunks of a model between two shape-motion
 * keys; the hot loop is the lifted fragment 0x783BA1, the jump-table case "chunk type 29h": position + normal).
 * Called from 0x783A21 only. In: EAX = source chunk list (type byte, header dword: size in dwords in bits 16-31,
 * count word at +6, then the vertices); cdecl args a1..a7 at [ESP+4..]: a1 position key array (0: positions are
 * copied), a2 its key count, a3 normal key array (0: normals copied), a4 its key count, a5 the frame (float),
 * a6 receives the output pointer [0x2670540], a7 nonzero = the key data is big-endian (each float byte-swapped).
 * Calls guest 0x42C2C0 (key search: EDI = key stride 8, ESI = keys; cdecl (count, frame, &key0, &key1, &rate))
 * once per nonzero key array, then for every chunk until type FFh: copies the header dword pair, and per vertex
 * position = A*(1-t) + B*t (t = rate1; A, B the two keys' float triples, consecutive across chunks), normal =
 * C*(1-t2) + D*t2, then an optional colour/UV dword copied (types 23h/2Ah one, 24h/2Bh/2Ch one, 25h-28h nothing;
 * vertex data advances 12/12/4 bytes per part present). The end marker dword is copied.
 * Out: the output stream at [0x2670540], [a6]; EAX = output pointer at the end marker; ECX = the end marker dword,
 * EDX = its address (or, if the first chunk is FFh: ECX = FFh, EDX = the marker dword); EBX/ESI/EDI/EBP restored;
 * ESP = E + 4 (plain ret); the x87 stack empty again (TOP unchanged; the freed slots are not modelled), no status
 * bits written by this function itself (the callee's are, by the callee). Arithmetic per the guest CW: PC24 rounds
 * every operation to 24 bits with the x87's wide exponent (r24, as the translated code), else double
 * intermediates rounded to float at each store. FLD/FSTP float copies quiet signalling NaNs (fcopy), as on x87.
 * Stale stack locals: with a1 == 0 or a3 == 0 the guest reads its uninitialised frame slots for the unused key
 * pointers and weights; the native reads the same guest addresses, so even that matches (the values only feed the
 * blend that is skipped then). Frame locals the guest leaves below ESP are not written (not observable). */
void *sub_42c2c0(void *state, uint32_t pc, void *memory);

/* FLD m32 + FSTP m32 of a float bit pattern. The x87 would quiet a signalling NaN; our semantics do not
 * (tools/x87sem/make_sa2v_x87.py, step 3), and since the jump-table re-lift of 2026-10-23 the translated code copies
 * the bits unchanged (an earlier lift quieted them as a side effect of the host's float -> double conversion). Set
 * SA2V_MISC_QUIET_SNAN to get the old behaviour. */
#ifdef SA2V_MISC_QUIET_SNAN
static inline uint32_t fcopy(uint32_t u) { return ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) ? u | 0x00400000u : u; }
#else
static inline uint32_t fcopy(uint32_t u) { return u; }
#endif
/* the same copy where the translated code keeps the value in an x87 slot across a block boundary (a store shared by
 * several paths): there the float -> double -> float conversions are not folded and a signalling NaN comes back quiet */
static inline uint32_t fquiet(uint32_t u) { return ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) ? u | 0x00400000u : u; }
static inline uint32_t bswap_f(const u8 *p) { return __builtin_bswap32(fcopy(rd32(p))); }

/* the vertex loop of one chunk (0x783BA1 and its cases); mode: 0 PC53 (double, rounded at each store), 1 PC24 exact (r24 per
 * operation, as the translated code), 2 PC24 lean twin (x87w bit 4; the plain float conversion: the redo in sub_783a30 makes it exact).
 * Moves out / src / pa / pb / esi / edi on as the guest does. */
static inline __attribute__((always_inline)) void morph_verts(u8 *g, const uint32_t cnt, const int P, const int N, const int C1, const int C2,
    const uint32_t a1, const uint32_t a3, const uint32_t a7, const float w1, const float t, const float w0, const float t2,
    uint32_t *pout, uint32_t *psrc, uint32_t *ppa, uint32_t *ppb, uint32_t *pesi, uint32_t *pedi, const int mode) {
    uint32_t out = *pout, src = *psrc, pa = *ppa, pb = *ppb, esi = *pesi, edi = *pedi;
#if defined(__ARM_NEON)
    if (mode == 2 && P && a1) {
        const uint32_t cbytes = (C1 ? 4u : 0u) + (C2 ? 4u : 0u);
        if (N && a3) {
            const uint32_t stride = 24u + cbytes;
            uint32_t v = 0;
            for (; v + 2u <= cnt; v += 2u) {
                float32x4_t pa0, pb0, e0, d0;
                float32x2_t pa1, pb1, e1, d1;
                if (a7) {
                    pa0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa)));
                    pa1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pa + 16)));
                    pb0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb)));
                    pb1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pb + 16)));
                    e0  = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + esi)));
                    e1  = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + esi + 16)));
                    d0  = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + edi)));
                    d1  = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + edi + 16)));
                } else {
                    pa0 = vld1q_f32((const float *)(const void *)(g + pa));
                    pa1 = vld1_f32((const float *)(const void *)(g + pa + 16));
                    pb0 = vld1q_f32((const float *)(const void *)(g + pb));
                    pb1 = vld1_f32((const float *)(const void *)(g + pb + 16));
                    e0  = vld1q_f32((const float *)(const void *)(g + esi));
                    e1  = vld1_f32((const float *)(const void *)(g + esi + 16));
                    d0  = vld1q_f32((const float *)(const void *)(g + edi));
                    d1  = vld1_f32((const float *)(const void *)(g + edi + 16));
                }
                const float32x4_t p0 = vmlaq_n_f32(vmulq_n_f32(pa0, w1), pb0, t);
                const float32x2_t p1 = vmla_n_f32(vmul_n_f32(pa1, w1), pb1, t);
                const float32x4_t n0 = vmlaq_n_f32(vmulq_n_f32(e0, w0), d0, t2);
                const float32x2_t n1 = vmla_n_f32(vmul_n_f32(e1, w0), d1, t2);
                float *o0 = (float *)(void *)(g + out);
                float *o1 = (float *)(void *)(g + out + stride);
                vst1_f32(o0, vget_low_f32(p0)); vst1q_lane_f32(o0 + 2, p0, 2);
                vst1_f32(o0 + 3, vget_low_f32(n0)); vst1q_lane_f32(o0 + 5, n0, 2);
                if (cbytes) memcpy(g + out + 24, g + src + 24, cbytes);
                vst1q_lane_f32(o1, p0, 3); vst1_f32(o1 + 1, p1);
                vst1q_lane_f32(o1 + 3, n0, 3); vst1_f32(o1 + 4, n1);
                if (cbytes) memcpy(g + out + stride + 24, g + src + stride + 24, cbytes);
                out += 2u * stride; src += 2u * stride; pa += 24; pb += 24; esi += 24; edi += 24;
            }
            for (; v < cnt; v++) {
                if (a7) {
                    for (int k = 0; k < 3; k++) stf(g + out + 4 * k, u2f(bswap_f(g + pa + 4 * k)) * w1 + u2f(bswap_f(g + pb + 4 * k)) * t);
                    for (int k = 0; k < 3; k++) stf(g + out + 12 + 4 * k, u2f(bswap_f(g + esi + 4 * k)) * w0 + u2f(bswap_f(g + edi + 4 * k)) * t2);
                } else {
                    for (int k = 0; k < 3; k++) stf(g + out + 4 * k, ldf(g + pa + 4 * k) * w1 + ldf(g + pb + 4 * k) * t);
                    for (int k = 0; k < 3; k++) stf(g + out + 12 + 4 * k, ldf(g + esi + 4 * k) * w0 + ldf(g + edi + 4 * k) * t2);
                }
                if (cbytes) memcpy(g + out + 24, g + src + 24, cbytes);
                out += stride; src += stride; pa += 12; pb += 12; esi += 12; edi += 12;
            }
            *pout = out; *psrc = src; *ppa = pa; *ppb = pb; *pesi = esi; *pedi = edi;
            return;
        } else if (N && !a3) {
            const uint32_t stride = 24u + cbytes;
            uint32_t v = 0;
            for (; v + 2u <= cnt; v += 2u) {
                float32x4_t pa0, pb0; float32x2_t pa1, pb1;
                if (a7) {
                    pa0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa)));
                    pa1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pa + 16)));
                    pb0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb)));
                    pb1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pb + 16)));
                } else {
                    pa0 = vld1q_f32((const float *)(const void *)(g + pa));
                    pa1 = vld1_f32((const float *)(const void *)(g + pa + 16));
                    pb0 = vld1q_f32((const float *)(const void *)(g + pb));
                    pb1 = vld1_f32((const float *)(const void *)(g + pb + 16));
                }
                const float32x4_t p0 = vmlaq_n_f32(vmulq_n_f32(pa0, w1), pb0, t);
                const float32x2_t p1 = vmla_n_f32(vmul_n_f32(pa1, w1), pb1, t);
                float *o0 = (float *)(void *)(g + out);
                float *o1 = (float *)(void *)(g + out + stride);
                vst1_f32(o0, vget_low_f32(p0)); vst1q_lane_f32(o0 + 2, p0, 2);
                memcpy(g + out + 12, g + src + 12, 12u + cbytes);
                vst1q_lane_f32(o1, p0, 3); vst1_f32(o1 + 1, p1);
                memcpy(g + out + stride + 12, g + src + stride + 12, 12u + cbytes);
                out += 2u * stride; src += 2u * stride; pa += 24; pb += 24;
            }
            for (; v < cnt; v++) {
                if (a7) for (int k = 0; k < 3; k++) stf(g + out + 4 * k, u2f(bswap_f(g + pa + 4 * k)) * w1 + u2f(bswap_f(g + pb + 4 * k)) * t);
                else for (int k = 0; k < 3; k++) stf(g + out + 4 * k, ldf(g + pa + 4 * k) * w1 + ldf(g + pb + 4 * k) * t);
                memcpy(g + out + 12, g + src + 12, 12u + cbytes);
                out += stride; src += stride; pa += 12; pb += 12;
            }
            *pout = out; *psrc = src; *ppa = pa; *ppb = pb; *pesi = esi; *pedi = edi;
            return;
        } else if (!N && !cbytes) {
            const uint32_t nf = cnt * 3u;
            uint32_t i = 0;
            for (; i + 4u <= nf; i += 4u) {
                float32x4_t a4, b4;
                if (a7) {
                    a4 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa + 4 * i)));
                    b4 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb + 4 * i)));
                } else {
                    a4 = vld1q_f32((const float *)(const void *)(g + pa + 4 * i));
                    b4 = vld1q_f32((const float *)(const void *)(g + pb + 4 * i));
                }
                vst1q_f32((float *)(void *)(g + out + 4 * i), vaddq_f32(vmulq_n_f32(a4, w1), vmulq_n_f32(b4, t)));
            }
            for (; i < nf; i++) {
                const float fa = a7 ? u2f(bswap_f(g + pa + 4 * i)) : ldf(g + pa + 4 * i);
                const float fb = a7 ? u2f(bswap_f(g + pb + 4 * i)) : ldf(g + pb + 4 * i);
                stf(g + out + 4 * i, fa * w1 + fb * t);
            }
            const uint32_t nb = nf * 4u;
            *pout = out + nb; *psrc = src + nb; *ppa = pa + nb; *ppb = pb + nb; *pesi = esi; *pedi = edi;
            return;
        }
    }
#endif
    for (uint32_t v = 0; v < cnt; v++) {
        if (P) {
            u8 *o = g + out;
            if (a1) {
                float A[3], B[3];
                if (a7) for (int k = 0; k < 3; k++) { A[k] = u2f(bswap_f(g + (uint32_t)(pa + 4 * k))); B[k] = u2f(bswap_f(g + (uint32_t)(pb + 4 * k))); }
                else for (int k = 0; k < 3; k++) { A[k] = ldf(g + (uint32_t)(pa + 4 * k)); B[k] = ldf(g + (uint32_t)(pb + 4 * k)); }
                for (int k = 0; k < 3; k++) stf(o + 4 * k, (float)X87W_R(mode, X87W_R(mode, (double)A[k] * w1) + X87W_R(mode, (double)B[k] * t)));
                pa += 12; pb += 12;
            } else {
                for (int k = 0; k < 3; k++) wr32(o + 4 * k, k == 2 ? fquiet(rd32(g + (uint32_t)(src + 4 * k))) : fcopy(rd32(g + (uint32_t)(src + 4 * k))));
            }
            out += 12; src += 12;
        }
        if (N) {
            u8 *o = g + out;
            if (a3) {
                float C[3], D[3];
                if (a7) for (int k = 0; k < 3; k++) { C[k] = u2f(bswap_f(g + (uint32_t)(esi + 4 * k))); D[k] = u2f(bswap_f(g + (uint32_t)(edi + 4 * k))); }
                else for (int k = 0; k < 3; k++) { C[k] = ldf(g + (uint32_t)(esi + 4 * k)); D[k] = ldf(g + (uint32_t)(edi + 4 * k)); }
                for (int k = 0; k < 3; k++) stf(o + 4 * k, (float)X87W_R(mode, X87W_R(mode, (double)C[k] * w0) + X87W_R(mode, (double)D[k] * t2)));
                esi += 12; edi += 12;
            } else {
                for (int k = 0; k < 3; k++) wr32(o + 4 * k, k == 2 ? fquiet(rd32(g + (uint32_t)(src + 4 * k))) : fcopy(rd32(g + (uint32_t)(src + 4 * k))));
            }
            out += 12; src += 12;
        }
        if (C1) { wr32(g + out, rd32(g + src)); out += 4; src += 4; }
        if (C2) { wr32(g + out, rd32(g + src)); out += 4; src += 4; }
    }
    *pout = out; *psrc = src; *ppa = pa; *ppb = pb; *pesi = esi; *pedi = edi;
}
/* [a, a + n) and [b, b + m) share a byte (64-bit: no wrap) */
static inline int morph_ovl(const uint32_t a, const uint64_t n, const uint32_t b, const uint64_t m) {
    return n && m && (uint64_t)a < (uint64_t)b + m && (uint64_t)b < (uint64_t)a + n;
}

/* Exact inline port of 0x42C2C0 key binary search (stride = 8 bytes) for sub_783a30 */
static inline float morph_keys8(const u8 *g, uint32_t keys, uint32_t n, float t, uint32_t *plo, uint32_t *phi, int p24) {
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
    double k = (double)(int32_t)key0;
    if ((int32_t)key0 < 0) k = p24 ? r24(k + (double)ldf(g + 0x00904DF8u)) : (k + (double)ldf(g + 0x00904DF8u));
    const double d = p24 ? r24((double)t - k) : ((double)t - k);
    if ((int32_t)span > 0) return (float)(p24 ? r24(d / (double)(int32_t)span) : (d / (double)(int32_t)span));
    return (float)d;
}

void *sub_783a30(void *state, uint32_t pc, void *memory) {
    MARK(0x783a30u);
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), F = E - 0x94;
    const uint32_t a1 = rd32(g + (uint32_t)(E + 4)), a2 = rd32(g + (uint32_t)(E + 8)), a3 = rd32(g + (uint32_t)(E + 12)), a4 = rd32(g + (uint32_t)(E + 16));
    const uint32_t a5 = rd32(g + (uint32_t)(E + 20)), a6 = rd32(g + (uint32_t)(E + 24)), a7 = rd32(g + (uint32_t)(E + 28));
    const uint32_t ebx0 = rd32(s + N_EBX), ebp0 = rd32(s + N_EBP), esi0 = rd32(s + N_ESI), edi0 = rd32(s + N_EDI);
    uint32_t chunk = rd32(s + N_EAX), ebp = ebp0, esi, edi;
    /* the guest's frame: saved registers (E-88h ebx, -8Ch ebp, -90h esi, -94h edi) */
    wr32(g + (uint32_t)(E - 0x88), ebx0); wr32(g + (uint32_t)(E - 0x8C), ebp0); wr32(g + (uint32_t)(E - 0x90), esi0); wr32(g + F, edi0);
    const int p24 = pc24(s);
    const float fa5 = u2f(fcopy(a5));
    if (a1) {                     /* 0x783A47: key search for the positions (inline 0x42C2C0) */
        uint32_t klo = 0, khi = 0;
        const float t = morph_keys8(g, a1, a2, fa5, &klo, &khi, p24);
        stf(g + (uint32_t)(F + 0x20), t);
        wr32(g + (uint32_t)(F + 0x2C), klo);
        const float w = (float)(p24 ? r24(1.0 - (double)t) : 1.0 - (double)t);
        ebp = rd32(g + (uint32_t)(klo + 4u));
        wr32(g + (uint32_t)(F + 0x28), ebp);
        stf(g + (uint32_t)(F + 0x14), w);
        wr32(g + (uint32_t)(F + 0x1C), rd32(g + (uint32_t)(khi + 4u)));
    } else {
        ebp = rd32(g + (uint32_t)(F + 0x28));
    }
    const int shd_skip_n = (rd32(g + 0x01A55798u) != 0);
    float t2;
    if (a3 && !shd_skip_n) {      /* 0x783AB3: key search for the normals (inline 0x42C2C0; skipped in shadow pass) */
        uint32_t klo = 0, khi = 0;
        t2 = morph_keys8(g, a3, a4, fa5, &klo, &khi, p24);
        wr32(g + (uint32_t)(F + 0x2C), klo);
        wr32(g + (uint32_t)(F + 0x18), khi);
        esi = rd32(g + (uint32_t)(klo + 4u));
        edi = rd32(g + (uint32_t)(khi + 4u));
        stf(g + (uint32_t)(F + 0x10), (float)(p24 ? r24(1.0 - (double)t2) : 1.0 - (double)t2));
    } else {
        t2 = ldf(g + (uint32_t)(F + 0x10));
        esi = edi = rd32(g + (uint32_t)(F + 0x30));
    }
    const float t = ldf(g + (uint32_t)(F + 0x20));          /* x87 stack from 0x783B29: w0, w1, t2, t */
    const float w1 = ldf(g + (uint32_t)(F + 0x14)), w0 = ldf(g + (uint32_t)(F + 0x10));
    uint32_t out = rd32(g + 0x02670540u);
    {
        extern void sa2v_vj_wr_range(uint32_t lo, uint32_t hi) __attribute__((weak));
        if (&sa2v_vj_wr_range && sa2v_vj_wr_range) {
            uint32_t sp = chunk, tot = 4u;
            for (unsigned ci = 0; ci < 32u && g[sp] != 0xFFu; ci++) {
                const uint32_t sz = rd32(g + sp) >> 16;
                tot += 4u + sz * 4u;
                sp += 4u + sz * 4u;
            }
            sa2v_vj_wr_range(out, out + (tot > 0x10000u ? 0x10000u : tot));
        }
    }
    wr32(g + a6, out);
    uint32_t pa = ebp, pb = rd32(g + (uint32_t)(F + 0x1C));   /* position keys A, B; normal keys C = esi, D = edi */
    uint32_t typ = g[chunk];
    if (typ == 0xFF) {
        const uint32_t m = rd32(g + chunk);
        wr32(g + out, m);
        wr32(s + N_EAX, out); wr32(s + N_ECX, 0xFF); wr32(s + N_EDX, m);
        goto done;
    }
    for (;;) {
        const uint32_t hdr = rd32(g + chunk), size = hdr >> 16, cnt = rd32(g + (uint32_t)(chunk + 4)) >> 16;
        int P = 0, N = 0, C1 = 0, C2 = 0;
        switch (typ) {
        case 0x22: P = 1; break;
        case 0x23: P = 1; C1 = 1; break;
        case 0x24: P = 1; C2 = 1; break;
        case 0x29: P = 1; N = 1; break;
        case 0x2A: P = 1; N = 1; C1 = 1; break;
        case 0x2B: case 0x2C: P = 1; N = 1; C2 = 1; break;
        default: break;
        }
        wr32(g + out, hdr); wr32(g + (uint32_t)(out + 4), rd32(g + (uint32_t)(chunk + 4)));
        out += 8;
        uint32_t src = chunk + 8;
        if (shd_skip_n && P && N && a1) {
            /* Shadow pass: only positions are read by 0x42E520/0x42EF90; skip dead normal morph & copy */
            const uint32_t cbytes = 4u * (uint32_t)C1 + 4u * (uint32_t)C2;
            const uint32_t stride = 24u + cbytes;
            uint32_t v = 0;
#if defined(__ARM_NEON)
            for (; v + 2u <= cnt; v += 2u) {
                float32x4_t pa0, pb0; float32x2_t pa1, pb1;
                if (a7) {
                    pa0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa)));
                    pa1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pa + 16)));
                    pb0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb)));
                    pb1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pb + 16)));
                } else {
                    pa0 = vld1q_f32((const float *)(const void *)(g + pa));
                    pa1 = vld1_f32((const float *)(const void *)(g + pa + 16));
                    pb0 = vld1q_f32((const float *)(const void *)(g + pb));
                    pb1 = vld1_f32((const float *)(const void *)(g + pb + 16));
                }
                float po[6];
                vst1q_f32(po, vaddq_f32(vmulq_n_f32(pa0, w1), vmulq_n_f32(pb0, t)));
                vst1_f32(po + 4, vadd_f32(vmul_n_f32(pa1, w1), vmul_n_f32(pb1, t)));
                memcpy(g + out, po, 12);
                if (cbytes) memcpy(g + out + 24, g + src + 24, cbytes);
                memcpy(g + out + stride, po + 3, 12);
                if (cbytes) memcpy(g + out + stride + 24, g + src + stride + 24, cbytes);
                out += 2u * stride; src += 2u * stride; pa += 24; pb += 24;
            }
#endif
            for (; v < cnt; v++) {
                if (a7) {
                    for (int k = 0; k < 3; k++) stf(g + out + 4 * k, u2f(bswap_f(g + pa + 4 * k)) * w1 + u2f(bswap_f(g + pb + 4 * k)) * t);
                } else {
                    for (int k = 0; k < 3; k++) stf(g + out + 4 * k, ldf(g + pa + 4 * k) * w1 + ldf(g + pb + 4 * k) * t);
                }
                if (cbytes) memcpy(g + out + 24, g + src + 24, cbytes);
                out += stride; src += stride; pa += 12; pb += 12;
            }
        } else if (__builtin_expect(&sa2v_r24x && sa2v_r24x >= 1 && cnt != 0u, 1)) {
            morph_verts(g, cnt, P, N, C1, C2, a1, a3, a7, w1, t, w0, t2, &out, &src, &pa, &pb, &esi, &edi, 2);
        } else if (!p24) morph_verts(g, cnt, P, N, C1, C2, a1, a3, a7, w1, t, w0, t2, &out, &src, &pa, &pb, &esi, &edi, 0);
        else if (!X87W_ON(X87W_MORPH) || !cnt) morph_verts(g, cnt, P, N, C1, C2, a1, a3, a7, w1, t, w0, t2, &out, &src, &pa, &pb, &esi, &edi, 1);
        else {
            /* x87-twins (run.cfg x87w bit 4, sa2v_x87w.h): the chunk's vertices through the lean twin, exact by redo. A redo reads the
             * chunk's inputs again, so the twin runs only when this chunk's output bytes overlap none of them (they never do in the
             * game: the output is the morph buffer [0x2670540]; counted as ovl if they did); the redo rewrites every output byte the twin
             * wrote (same addresses: they depend on the chunk's integers only). */
            const uint64_t vb = 12u * (uint32_t)P + 12u * (uint32_t)N + 4u * (uint32_t)C1 + 4u * (uint32_t)C2, nb = vb * cnt;
            const uint64_t kp = (P && a1) ? 12ull * cnt : 0, kn = (N && a3) ? 12ull * cnt : 0;
            uint32_t f0; X87W_CSR(f0);
            const int ovl = morph_ovl(out, nb, src, nb) || morph_ovl(out, nb, pa, kp) || morph_ovl(out, nb, pb, kp)
                         || morph_ovl(out, nb, esi, kn) || morph_ovl(out, nb, edi, kn);
            if (ovl || (f0 & X87W_GATE)) {
                X87W_CNT(2, ovl ? 5 : 1);
                morph_verts(g, cnt, P, N, C1, C2, a1, a3, a7, w1, t, w0, t2, &out, &src, &pa, &pb, &esi, &edi, 1);
            } else {
                const uint32_t o0 = out, s0 = src, pa0 = pa, pb0 = pb, e0 = esi, d0 = edi;
                morph_verts(g, cnt, P, N, C1, C2, a1, a3, a7, w1, t, w0, t2, &out, &src, &pa, &pb, &esi, &edi, 2);
                uint32_t f1; X87W_CSR(f1);   /* after every twin store (memory clobber) */
                const int trip = X87W_TRIP(f1);
                if (trip || X87W_ON(X87W_VERIFY)) {
                    u8 vbuf[2048]; const int ver = !trip && nb <= sizeof vbuf;   /* verify: the twin's output kept for the compare */
                    if (ver) memcpy(vbuf, g + o0, (size_t)nb);
                    if (trip) { X87W_SETCSR(f0); X87W_CNT(2, 2); }
                    out = o0; src = s0; pa = pa0; pb = pb0; esi = e0; edi = d0;
                    morph_verts(g, cnt, P, N, C1, C2, a1, a3, a7, w1, t, w0, t2, &out, &src, &pa, &pb, &esi, &edi, 1);
                    if (ver) { X87W_CNT(2, 3); if (memcmp(vbuf, g + o0, (size_t)nb)) X87W_CNT(2, 4); }
                } else X87W_CNT(2, 0);
            }
        }
        chunk = chunk + 4 * size + 4;
        typ = g[chunk];
        if (typ == 0xFF) break;
    }
    {
        const uint32_t m = rd32(g + chunk);
        wr32(g + out, m);
        wr32(s + N_EAX, out); wr32(s + N_ECX, m); wr32(s + N_EDX, chunk);
    }
done:
    wr32(s + N_EBX, ebx0); wr32(s + N_EBP, ebp0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_misc_calls[1]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00785820: Ninja dual-motion linked shape morph (njCnkShapeMotionLink vertex worker; sibling of 0x783A30).
 * Sole caller: 0x7856A0 (Rouge_Display / Rouge_2C via 0x784E00 -> 0x784E70; 7-9% of Core 0 on all Rouge stages). */
static inline __attribute__((always_inline)) void morph_link_verts(
    u8 *g, const uint32_t cnt, const int P, const int N, const int C1, const int C2,
    const uint32_t a1, const uint32_t a3, const uint32_t a6, const uint32_t a8, const uint32_t a14,
    const float wp1, const float tp1, const float wp2, const float tp2,
    const float wn1, const float tn1, const float wn2, const float tn2,
    const float wl1, const float rate,
    uint32_t *pout, uint32_t *psrc,
    uint32_t *ppa1, uint32_t *ppb1, uint32_t *ppa2, uint32_t *ppb2,
    uint32_t *pna1, uint32_t *pnb1, uint32_t *pna2, uint32_t *pnb2,
    const int mode)
{
    uint32_t out = *pout, src = *psrc;
    uint32_t pa1 = *ppa1, pb1 = *ppb1, pa2 = *ppa2, pb2 = *ppb2;
    uint32_t na1 = *pna1, nb1 = *pnb1, na2 = *pna2, nb2 = *pnb2;
#if defined(__ARM_NEON)
    if (mode == 2 && P && a1 && a6) {
        const uint32_t cbytes = (C1 ? 4u : 0u) + (C2 ? 4u : 0u);
        const float kpa1 = wp1 * wl1, kpb1 = tp1 * wl1, kpa2 = wp2 * rate, kpb2 = tp2 * rate;
        if (N && a3 && a8) {
            const float kna1 = wn1 * wl1, knb1 = tn1 * wl1, kna2 = wn2 * rate, knb2 = tn2 * rate;
            const uint32_t stride = 24u + cbytes;
            uint32_t v = 0;
            for (; v + 2u <= cnt; v += 2u) {
                float32x4_t p1a0, p1b0, p2a0, p2b0, n1a0, n1b0, n2a0, n2b0;
                float32x2_t p1a1, p1b1, p2a1, p2b1, n1a1, n1b1, n2a1, n2b1;
                if (a14) {
                    p1a0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa1)));
                    p1a1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pa1 + 16)));
                    p1b0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb1)));
                    p1b1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pb1 + 16)));
                    p2a0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa2)));
                    p2a1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pa2 + 16)));
                    p2b0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb2)));
                    p2b1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pb2 + 16)));
                    n1a0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + na1)));
                    n1a1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + na1 + 16)));
                    n1b0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + nb1)));
                    n1b1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + nb1 + 16)));
                    n2a0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + na2)));
                    n2a1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + na2 + 16)));
                    n2b0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + nb2)));
                    n2b1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + nb2 + 16)));
                } else {
                    p1a0 = vld1q_f32((const float *)(const void *)(g + pa1));
                    p1a1 = vld1_f32((const float *)(const void *)(g + pa1 + 16));
                    p1b0 = vld1q_f32((const float *)(const void *)(g + pb1));
                    p1b1 = vld1_f32((const float *)(const void *)(g + pb1 + 16));
                    p2a0 = vld1q_f32((const float *)(const void *)(g + pa2));
                    p2a1 = vld1_f32((const float *)(const void *)(g + pa2 + 16));
                    p2b0 = vld1q_f32((const float *)(const void *)(g + pb2));
                    p2b1 = vld1_f32((const float *)(const void *)(g + pb2 + 16));
                    n1a0 = vld1q_f32((const float *)(const void *)(g + na1));
                    n1a1 = vld1_f32((const float *)(const void *)(g + na1 + 16));
                    n1b0 = vld1q_f32((const float *)(const void *)(g + nb1));
                    n1b1 = vld1_f32((const float *)(const void *)(g + nb1 + 16));
                    n2a0 = vld1q_f32((const float *)(const void *)(g + na2));
                    n2a1 = vld1_f32((const float *)(const void *)(g + na2 + 16));
                    n2b0 = vld1q_f32((const float *)(const void *)(g + nb2));
                    n2b1 = vld1_f32((const float *)(const void *)(g + nb2 + 16));
                }
                const float32x4_t p0 = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(p1a0, kpa1), p1b0, kpb1), p2a0, kpa2), p2b0, kpb2);
                const float32x2_t p1 = vmla_n_f32(vmla_n_f32(vmla_n_f32(vmul_n_f32(p1a1, kpa1), p1b1, kpb1), p2a1, kpa2), p2b1, kpb2);
                const float32x4_t n0 = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(n1a0, kna1), n1b0, knb1), n2a0, kna2), n2b0, knb2);
                const float32x2_t n1 = vmla_n_f32(vmla_n_f32(vmla_n_f32(vmul_n_f32(n1a1, kna1), n1b1, knb1), n2a1, kna2), n2b1, knb2);
                float *o0 = (float *)(void *)(g + out);
                float *o1 = (float *)(void *)(g + out + stride);
                vst1_f32(o0, vget_low_f32(p0)); vst1q_lane_f32(o0 + 2, p0, 2);
                vst1_f32(o0 + 3, vget_low_f32(n0)); vst1q_lane_f32(o0 + 5, n0, 2);
                if (cbytes) memcpy(g + out + 24, g + src + 24, cbytes);
                vst1q_lane_f32(o1, p0, 3); vst1_f32(o1 + 1, p1);
                vst1q_lane_f32(o1 + 3, n0, 3); vst1_f32(o1 + 4, n1);
                if (cbytes) memcpy(g + out + stride + 24, g + src + stride + 24, cbytes);
                out += 2u * stride; src += 2u * stride;
                pa1 += 24; pb1 += 24; pa2 += 24; pb2 += 24;
                na1 += 24; nb1 += 24; na2 += 24; nb2 += 24;
            }
            for (; v < cnt; v++) {
                for (int k = 0; k < 3; k++) {
                    const float p1 = (a14 ? u2f(bswap_f(g + pa1 + 4 * k)) : ldf(g + pa1 + 4 * k)) * kpa1
                                   + (a14 ? u2f(bswap_f(g + pb1 + 4 * k)) : ldf(g + pb1 + 4 * k)) * kpb1;
                    const float p2 = (a14 ? u2f(bswap_f(g + pa2 + 4 * k)) : ldf(g + pa2 + 4 * k)) * kpa2
                                   + (a14 ? u2f(bswap_f(g + pb2 + 4 * k)) : ldf(g + pb2 + 4 * k)) * kpb2;
                    stf(g + out + 4 * k, p1 + p2);
                }
                for (int k = 0; k < 3; k++) {
                    const float n1 = (a14 ? u2f(bswap_f(g + na1 + 4 * k)) : ldf(g + na1 + 4 * k)) * kna1
                                   + (a14 ? u2f(bswap_f(g + nb1 + 4 * k)) : ldf(g + nb1 + 4 * k)) * knb1;
                    const float n2 = (a14 ? u2f(bswap_f(g + na2 + 4 * k)) : ldf(g + na2 + 4 * k)) * kna2
                                   + (a14 ? u2f(bswap_f(g + nb2 + 4 * k)) : ldf(g + nb2 + 4 * k)) * knb2;
                    stf(g + out + 12 + 4 * k, n1 + n2);
                }
                if (cbytes) memcpy(g + out + 24, g + src + 24, cbytes);
                out += stride; src += stride;
                pa1 += 12; pb1 += 12; pa2 += 12; pb2 += 12;
                na1 += 12; nb1 += 12; na2 += 12; nb2 += 12;
            }
            *pout = out; *psrc = src;
            *ppa1 = pa1; *ppb1 = pb1; *ppa2 = pa2; *ppb2 = pb2;
            *pna1 = na1; *pnb1 = nb1; *pna2 = na2; *pnb2 = nb2;
            return;
        } else if (N && !a3 && !a8) {
            const uint32_t stride = 24u + cbytes;
            uint32_t v = 0;
            for (; v + 2u <= cnt; v += 2u) {
                float32x4_t p1a0, p1b0, p2a0, p2b0; float32x2_t p1a1, p1b1, p2a1, p2b1;
                if (a14) {
                    p1a0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa1))); p1a1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pa1 + 16)));
                    p1b0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb1))); p1b1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pb1 + 16)));
                    p2a0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa2))); p2a1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pa2 + 16)));
                    p2b0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb2))); p2b1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pb2 + 16)));
                } else {
                    p1a0 = vld1q_f32((const float *)(const void *)(g + pa1)); p1a1 = vld1_f32((const float *)(const void *)(g + pa1 + 16));
                    p1b0 = vld1q_f32((const float *)(const void *)(g + pb1)); p1b1 = vld1_f32((const float *)(const void *)(g + pb1 + 16));
                    p2a0 = vld1q_f32((const float *)(const void *)(g + pa2)); p2a1 = vld1_f32((const float *)(const void *)(g + pa2 + 16));
                    p2b0 = vld1q_f32((const float *)(const void *)(g + pb2)); p2b1 = vld1_f32((const float *)(const void *)(g + pb2 + 16));
                }
                const float32x4_t p0 = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(p1a0, kpa1), p1b0, kpb1), p2a0, kpa2), p2b0, kpb2);
                const float32x2_t p1 = vmla_n_f32(vmla_n_f32(vmla_n_f32(vmul_n_f32(p1a1, kpa1), p1b1, kpb1), p2a1, kpa2), p2b1, kpb2);
                float *o0 = (float *)(void *)(g + out);
                float *o1 = (float *)(void *)(g + out + stride);
                vst1_f32(o0, vget_low_f32(p0)); vst1q_lane_f32(o0 + 2, p0, 2);
                memcpy(g + out + 12, g + src + 12, 12u + cbytes);
                vst1q_lane_f32(o1, p0, 3); vst1_f32(o1 + 1, p1);
                memcpy(g + out + stride + 12, g + src + stride + 12, 12u + cbytes);
                out += 2u * stride; src += 2u * stride; pa1 += 24; pb1 += 24; pa2 += 24; pb2 += 24;
            }
            for (; v < cnt; v++) {
                for (int k = 0; k < 3; k++) {
                    const float p1 = (a14 ? u2f(bswap_f(g + pa1 + 4 * k)) : ldf(g + pa1 + 4 * k)) * kpa1
                                   + (a14 ? u2f(bswap_f(g + pb1 + 4 * k)) : ldf(g + pb1 + 4 * k)) * kpb1;
                    const float p2 = (a14 ? u2f(bswap_f(g + pa2 + 4 * k)) : ldf(g + pa2 + 4 * k)) * kpa2
                                   + (a14 ? u2f(bswap_f(g + pb2 + 4 * k)) : ldf(g + pb2 + 4 * k)) * kpb2;
                    stf(g + out + 4 * k, p1 + p2);
                }
                memcpy(g + out + 12, g + src + 12, 12u + cbytes);
                out += stride; src += stride; pa1 += 12; pb1 += 12; pa2 += 12; pb2 += 12;
            }
            *pout = out; *psrc = src;
            *ppa1 = pa1; *ppb1 = pb1; *ppa2 = pa2; *ppb2 = pb2;
            *pna1 = na1; *pnb1 = nb1; *pna2 = na2; *pnb2 = nb2;
            return;
        } else if (!N && !cbytes) {
            const uint32_t nf = cnt * 3u;
            uint32_t i = 0;
            for (; i + 4u <= nf; i += 4u) {
                float32x4_t a1v, b1v, a2v, b2v;
                if (a14) {
                    a1v = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa1 + 4 * i)));
                    b1v = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb1 + 4 * i)));
                    a2v = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa2 + 4 * i)));
                    b2v = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb2 + 4 * i)));
                } else {
                    a1v = vld1q_f32((const float *)(const void *)(g + pa1 + 4 * i));
                    b1v = vld1q_f32((const float *)(const void *)(g + pb1 + 4 * i));
                    a2v = vld1q_f32((const float *)(const void *)(g + pa2 + 4 * i));
                    b2v = vld1q_f32((const float *)(const void *)(g + pb2 + 4 * i));
                }
                vst1q_f32((float *)(void *)(g + out + 4 * i),
                          vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(a1v, kpa1), b1v, kpb1), a2v, kpa2), b2v, kpb2));
            }
            for (; i < nf; i++) {
                const float p1 = (a14 ? u2f(bswap_f(g + pa1 + 4 * i)) : ldf(g + pa1 + 4 * i)) * kpa1
                               + (a14 ? u2f(bswap_f(g + pb1 + 4 * i)) : ldf(g + pb1 + 4 * i)) * kpb1;
                const float p2 = (a14 ? u2f(bswap_f(g + pa2 + 4 * i)) : ldf(g + pa2 + 4 * i)) * kpa2
                               + (a14 ? u2f(bswap_f(g + pb2 + 4 * i)) : ldf(g + pb2 + 4 * i)) * kpb2;
                stf(g + out + 4 * i, p1 + p2);
            }
            const uint32_t nb = nf * 4u;
            *pout = out + nb; *psrc = src + nb;
            *ppa1 = pa1 + nb; *ppb1 = pb1 + nb; *ppa2 = pa2 + nb; *ppb2 = pb2 + nb;
            return;
        }
    } else if (mode == 2 && P && (a1 ^ a6)) {
        /* Wave 17: single-sided NEON path when blending between a morphed motion and an unmorphed motion */
        const uint32_t cbytes = (C1 ? 4u : 0u) + (C2 ? 4u : 0u);
        const uint32_t stride = (N ? 24u : 12u) + cbytes;
        const float ka = a1 ? (wp1 * wl1) : (wp2 * rate);
        const float kb = a1 ? (tp1 * wl1) : (tp2 * rate);
        const float ks = a1 ? rate : wl1;
        uint32_t pa_ = a1 ? pa1 : pa2, pb_ = a1 ? pb1 : pb2;
        if (!N || (!a3 && !a8)) {
            const uint32_t tail_b = (N ? 12u : 0u) + cbytes;
            uint32_t v = 0;
            for (; v + 2u <= cnt; v += 2u) {
                float32x4_t ma0, mb0; float32x2_t ma1, mb1;
                if (a14) {
                    ma0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa_)));
                    ma1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pa_ + 16)));
                    mb0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb_)));
                    mb1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pb_ + 16)));
                } else {
                    ma0 = vld1q_f32((const float *)(const void *)(g + pa_));
                    ma1 = vld1_f32((const float *)(const void *)(g + pa_ + 16));
                    mb0 = vld1q_f32((const float *)(const void *)(g + pb_));
                    mb1 = vld1_f32((const float *)(const void *)(g + pb_ + 16));
                }
                float sbuf[6];
                memcpy(sbuf, g + src, 12);
                memcpy(sbuf + 3, g + src + stride, 12);
                const float32x4_t p0 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(ma0, ka), mb0, kb), vld1q_f32(sbuf), ks);
                const float32x2_t p1 = vmla_n_f32(vmla_n_f32(vmul_n_f32(ma1, ka), mb1, kb), vld1_f32(sbuf + 4), ks);
                float *o0 = (float *)(void *)(g + out);
                float *o1 = (float *)(void *)(g + out + stride);
                vst1_f32(o0, vget_low_f32(p0)); vst1q_lane_f32(o0 + 2, p0, 2);
                if (tail_b) memcpy(g + out + 12, g + src + 12, tail_b);
                vst1q_lane_f32(o1, p0, 3); vst1_f32(o1 + 1, p1);
                if (tail_b) memcpy(g + out + stride + 12, g + src + stride + 12, tail_b);
                out += 2u * stride; src += 2u * stride; pa_ += 24; pb_ += 24;
            }
            for (; v < cnt; v++) {
                for (int k = 0; k < 3; k++) {
                    const float fa = a14 ? u2f(bswap_f(g + pa_ + 4 * k)) : ldf(g + pa_ + 4 * k);
                    const float fb = a14 ? u2f(bswap_f(g + pb_ + 4 * k)) : ldf(g + pb_ + 4 * k);
                    stf(g + out + 4 * k, fa * ka + fb * kb + ldf(g + src + 4 * k) * ks);
                }
                if (tail_b) memcpy(g + out + 12, g + src + 12, tail_b);
                out += stride; src += stride; pa_ += 12; pb_ += 12;
            }
            *pout = out; *psrc = src;
            if (a1) { *ppa1 = pa_; *ppb1 = pb_; } else { *ppa2 = pa_; *ppb2 = pb_; }
            return;
        }
    }
#endif
    for (uint32_t v = 0; v < cnt; v++) {
        if (P) {
            float p1[3], p2[3];
            if (a1) {
                for (int k = 0; k < 3; k++) {
                    const float fa = a14 ? u2f(bswap_f(g + (uint32_t)(pa1 + 4 * k))) : ldf(g + (uint32_t)(pa1 + 4 * k));
                    const float fb = a14 ? u2f(bswap_f(g + (uint32_t)(pb1 + 4 * k))) : ldf(g + (uint32_t)(pb1 + 4 * k));
                    p1[k] = (float)X87W_R(mode, X87W_R(mode, (double)fa * wp1) + X87W_R(mode, (double)fb * tp1));
                }
                pa1 += 12; pb1 += 12;
            } else {
                for (int k = 0; k < 3; k++) p1[k] = u2f(k == 2 ? fquiet(rd32(g + (uint32_t)(src + 4 * k))) : fcopy(rd32(g + (uint32_t)(src + 4 * k))));
            }
            if (a6) {
                for (int k = 0; k < 3; k++) {
                    const float fa = a14 ? u2f(bswap_f(g + (uint32_t)(pa2 + 4 * k))) : ldf(g + (uint32_t)(pa2 + 4 * k));
                    const float fb = a14 ? u2f(bswap_f(g + (uint32_t)(pb2 + 4 * k))) : ldf(g + (uint32_t)(pb2 + 4 * k));
                    p2[k] = (float)X87W_R(mode, X87W_R(mode, (double)fa * wp2) + X87W_R(mode, (double)fb * tp2));
                }
                pa2 += 12; pb2 += 12;
            } else {
                for (int k = 0; k < 3; k++) p2[k] = u2f(k == 2 ? fquiet(rd32(g + (uint32_t)(src + 4 * k))) : fcopy(rd32(g + (uint32_t)(src + 4 * k))));
            }
            u8 *o = g + out;
            for (int k = 0; k < 3; k++)
                stf(o + 4 * k, (float)X87W_R(mode, X87W_R(mode, (double)p1[k] * wl1) + X87W_R(mode, (double)p2[k] * rate)));
            out += 12; src += 12;
        }
        if (N) {
            float n1[3], n2[3];
            if (a3) {
                for (int k = 0; k < 3; k++) {
                    const float fa = a14 ? u2f(bswap_f(g + (uint32_t)(na1 + 4 * k))) : ldf(g + (uint32_t)(na1 + 4 * k));
                    const float fb = a14 ? u2f(bswap_f(g + (uint32_t)(nb1 + 4 * k))) : ldf(g + (uint32_t)(nb1 + 4 * k));
                    n1[k] = (float)X87W_R(mode, X87W_R(mode, (double)fa * wn1) + X87W_R(mode, (double)fb * tn1));
                }
                na1 += 12; nb1 += 12;
            } else {
                for (int k = 0; k < 3; k++) n1[k] = u2f(k == 2 ? fquiet(rd32(g + (uint32_t)(src + 4 * k))) : fcopy(rd32(g + (uint32_t)(src + 4 * k))));
            }
            if (a8) {
                for (int k = 0; k < 3; k++) {
                    const float fa = a14 ? u2f(bswap_f(g + (uint32_t)(na2 + 4 * k))) : ldf(g + (uint32_t)(na2 + 4 * k));
                    const float fb = a14 ? u2f(bswap_f(g + (uint32_t)(nb2 + 4 * k))) : ldf(g + (uint32_t)(nb2 + 4 * k));
                    n2[k] = (float)X87W_R(mode, X87W_R(mode, (double)fa * wn2) + X87W_R(mode, (double)fb * tn2));
                }
                na2 += 12; nb2 += 12;
            } else {
                for (int k = 0; k < 3; k++) n2[k] = u2f(k == 2 ? fquiet(rd32(g + (uint32_t)(src + 4 * k))) : fcopy(rd32(g + (uint32_t)(src + 4 * k))));
            }
            u8 *o = g + out;
            for (int k = 0; k < 3; k++)
                stf(o + 4 * k, (float)X87W_R(mode, X87W_R(mode, (double)n1[k] * wl1) + X87W_R(mode, (double)n2[k] * rate)));
            out += 12; src += 12;
        }
        if (C1) { wr32(g + out, rd32(g + src)); out += 4; src += 4; }
        if (C2) { wr32(g + out, rd32(g + src)); out += 4; src += 4; }
    }
    *pout = out; *psrc = src;
    *ppa1 = pa1; *ppb1 = pb1; *ppa2 = pa2; *ppb2 = pb2;
    *pna1 = na1; *pnb1 = nb1; *pna2 = na2; *pnb2 = nb2;
}

void *sub_785820(void *state, uint32_t pc, void *memory) {
    MARK(0x785820u);
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    const uint32_t a1  = rd32(g + (uint32_t)(E + 0x04u)), a2  = rd32(g + (uint32_t)(E + 0x08u));
    const uint32_t a3  = rd32(g + (uint32_t)(E + 0x0Cu)), a4  = rd32(g + (uint32_t)(E + 0x10u));
    const uint32_t a5  = rd32(g + (uint32_t)(E + 0x14u)), a6  = rd32(g + (uint32_t)(E + 0x18u));
    const uint32_t a7  = rd32(g + (uint32_t)(E + 0x1Cu)), a8  = rd32(g + (uint32_t)(E + 0x20u));
    const uint32_t a9  = rd32(g + (uint32_t)(E + 0x24u)), a10 = rd32(g + (uint32_t)(E + 0x28u));
    const uint32_t a11 = rd32(g + (uint32_t)(E + 0x2Cu)), a12 = rd32(g + (uint32_t)(E + 0x30u));
    const uint32_t a13 = rd32(g + (uint32_t)(E + 0x34u)), a14 = rd32(g + (uint32_t)(E + 0x38u));
    const uint32_t ebx0 = rd32(s + N_EBX), ebp0 = rd32(s + N_EBP), esi0 = rd32(s + N_ESI), edi0 = rd32(s + N_EDI);
    const int p24 = pc24(s);
    const float fa5 = u2f(fcopy(a5)), fa10 = u2f(fcopy(a10)), rate = u2f(fcopy(a11));
    const float wl1 = (float)(p24 ? r24(1.0 - (double)rate) : (1.0 - (double)rate));

    float tp1 = 0.0f, wp1 = 0.0f, tn1 = 0.0f, wn1 = 0.0f;
    float tp2 = 0.0f, wp2 = 0.0f, tn2 = 0.0f, wn2 = 0.0f;
    uint32_t pa1 = 0, pb1 = 0, na1 = 0, nb1 = 0, pa2 = 0, pb2 = 0, na2 = 0, nb2 = 0;

    if (a1) {
        uint32_t k0 = 0, k1 = 0;
        tp1 = morph_keys8(g, a1, a2, fa5, &k0, &k1, p24);
        wp1 = (float)(p24 ? r24(1.0 - (double)tp1) : (1.0 - (double)tp1));
        pa1 = rd32(g + (uint32_t)(k0 + 4u)); pb1 = rd32(g + (uint32_t)(k1 + 4u));
    }
    const int shd_skip_n = (rd32(g + 0x01A55798u) != 0);
    if (a3 && !shd_skip_n) {
        uint32_t k0 = 0, k1 = 0;
        tn1 = morph_keys8(g, a3, a4, fa5, &k0, &k1, p24);
        wn1 = (float)(p24 ? r24(1.0 - (double)tn1) : (1.0 - (double)tn1));
        na1 = rd32(g + (uint32_t)(k0 + 4u)); nb1 = rd32(g + (uint32_t)(k1 + 4u));
    }
    if (a6) {
        uint32_t k0 = 0, k1 = 0;
        tp2 = morph_keys8(g, a6, a7, fa10, &k0, &k1, p24);
        wp2 = (float)(p24 ? r24(1.0 - (double)tp2) : (1.0 - (double)tp2));
        pa2 = rd32(g + (uint32_t)(k0 + 4u)); pb2 = rd32(g + (uint32_t)(k1 + 4u));
    }
    if (a8 && !shd_skip_n) {
        uint32_t k0 = 0, k1 = 0;
        tn2 = morph_keys8(g, a8, a9, fa10, &k0, &k1, p24);
        wn2 = (float)(p24 ? r24(1.0 - (double)tn2) : (1.0 - (double)tn2));
        na2 = rd32(g + (uint32_t)(k0 + 4u)); nb2 = rd32(g + (uint32_t)(k1 + 4u));
    }

    uint32_t out = rd32(g + 0x02670540u);
    {
        extern void sa2v_vj_wr_range(uint32_t lo, uint32_t hi) __attribute__((weak));
        if (&sa2v_vj_wr_range && sa2v_vj_wr_range) {
            uint32_t sp = a12, tot = 4u;
            for (unsigned ci = 0; ci < 32u && g[sp] != 0xFFu; ci++) {
                const uint32_t sz = rd32(g + sp) >> 16;
                tot += 4u + sz * 4u;
                sp += 4u + sz * 4u;
            }
            sa2v_vj_wr_range(out, out + (tot > 0x10000u ? 0x10000u : tot));
        }
    }
    wr32(g + a13, out);

    uint32_t chunk = a12;
    uint32_t typ = g[chunk];
    if (typ == 0xFFu) {
        const uint32_t m = rd32(g + chunk);
        wr32(g + out, m);
        wr32(s + N_EAX, 0xFFu); wr32(s + N_EDX, m);
        goto done;
    }
    for (;;) {
        const uint32_t hdr = rd32(g + chunk), size = hdr >> 16, cnt = rd32(g + (uint32_t)(chunk + 4u)) >> 16;
        int P = 0, N = 0, C1 = 0, C2 = 0;
        switch (typ) {
        case 0x22: P = 1; break;
        case 0x23: P = 1; C1 = 1; break;
        case 0x24: P = 1; C2 = 1; break;
        case 0x29: P = 1; N = 1; break;
        case 0x2A: P = 1; N = 1; C1 = 1; break;
        case 0x2B: case 0x2C: P = 1; N = 1; C2 = 1; break;
        default: break;
        }
        wr32(g + out, hdr); wr32(g + (uint32_t)(out + 4u), rd32(g + (uint32_t)(chunk + 4u)));
        out += 8;
        uint32_t src = chunk + 8;
        if (shd_skip_n && P && N && (a1 || a6)) {
            const uint32_t cbytes = 4u * (uint32_t)C1 + 4u * (uint32_t)C2;
            const uint32_t stride = 24u + cbytes;
            uint32_t v = 0;
#if defined(__ARM_NEON)
            if (a1 && a6) {
                const float kpa1 = wp1 * wl1, kpb1 = tp1 * wl1, kpa2 = wp2 * rate, kpb2 = tp2 * rate;
                for (; v + 2u <= cnt; v += 2u) {
                    float32x4_t p1a0, p1b0, p2a0, p2b0; float32x2_t p1a1, p1b1, p2a1, p2b1;
                    if (a14) {
                        p1a0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa1))); p1a1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pa1 + 16)));
                        p1b0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb1))); p1b1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pb1 + 16)));
                        p2a0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pa2))); p2a1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pa2 + 16)));
                        p2b0 = vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(g + pb2))); p2b1 = vreinterpret_f32_u8(vrev32_u8(vld1_u8(g + pb2 + 16)));
                    } else {
                        p1a0 = vld1q_f32((const float *)(const void *)(g + pa1)); p1a1 = vld1_f32((const float *)(const void *)(g + pa1 + 16));
                        p1b0 = vld1q_f32((const float *)(const void *)(g + pb1)); p1b1 = vld1_f32((const float *)(const void *)(g + pb1 + 16));
                        p2a0 = vld1q_f32((const float *)(const void *)(g + pa2)); p2a1 = vld1_f32((const float *)(const void *)(g + pa2 + 16));
                        p2b0 = vld1q_f32((const float *)(const void *)(g + pb2)); p2b1 = vld1_f32((const float *)(const void *)(g + pb2 + 16));
                    }
                    float po[6];
                    float32x4_t q0 = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(p1a0, kpa1), p1b0, kpb1), p2a0, kpa2), p2b0, kpb2);
                    float32x2_t q1 = vmla_n_f32(vmla_n_f32(vmla_n_f32(vmul_n_f32(p1a1, kpa1), p1b1, kpb1), p2a1, kpa2), p2b1, kpb2);
                    vst1q_f32(po, q0); vst1_f32(po + 4, q1);
                    memcpy(g + out, po, 12);
                    if (cbytes) memcpy(g + out + 24, g + src + 24, cbytes);
                    memcpy(g + out + stride, po + 3, 12);
                    if (cbytes) memcpy(g + out + stride + 24, g + src + stride + 24, cbytes);
                    out += 2u * stride; src += 2u * stride; pa1 += 24; pb1 += 24; pa2 += 24; pb2 += 24;
                }
            }
#endif
            for (; v < cnt; v++) {
                for (int k = 0; k < 3; k++) {
                    const float p1 = a1
                        ? ((a14 ? u2f(bswap_f(g + pa1 + 4 * k)) : ldf(g + pa1 + 4 * k)) * wp1
                         + (a14 ? u2f(bswap_f(g + pb1 + 4 * k)) : ldf(g + pb1 + 4 * k)) * tp1)
                        : ldf(g + src + 4 * k);
                    const float p2 = a6
                        ? ((a14 ? u2f(bswap_f(g + pa2 + 4 * k)) : ldf(g + pa2 + 4 * k)) * wp2
                         + (a14 ? u2f(bswap_f(g + pb2 + 4 * k)) : ldf(g + pb2 + 4 * k)) * tp2)
                        : ldf(g + src + 4 * k);
                    stf(g + out + 4 * k, p1 * wl1 + p2 * rate);
                }
                if (cbytes) memcpy(g + out + 24, g + src + 24, cbytes);
                out += stride; src += stride;
                if (a1) { pa1 += 12; pb1 += 12; }
                if (a6) { pa2 += 12; pb2 += 12; }
            }
        } else if (__builtin_expect(&sa2v_r24x && sa2v_r24x >= 1 && cnt != 0u, 1)) {
            morph_link_verts(g, cnt, P, N, C1, C2, a1, a3, a6, a8, a14, wp1, tp1, wp2, tp2, wn1, tn1, wn2, tn2, wl1, rate,
                             &out, &src, &pa1, &pb1, &pa2, &pb2, &na1, &nb1, &na2, &nb2, 2);
        } else if (!p24) {
            morph_link_verts(g, cnt, P, N, C1, C2, a1, a3, a6, a8, a14, wp1, tp1, wp2, tp2, wn1, tn1, wn2, tn2, wl1, rate,
                             &out, &src, &pa1, &pb1, &pa2, &pb2, &na1, &nb1, &na2, &nb2, 0);
        } else if (!cnt) {
            /* empty */
        } else {
            const uint64_t vb = 12u * (uint32_t)P + 12u * (uint32_t)N + 4u * (uint32_t)C1 + 4u * (uint32_t)C2, nb = vb * cnt;
            const uint64_t kp1 = (P && a1) ? 12ull * cnt : 0, kp2 = (P && a6) ? 12ull * cnt : 0;
            const uint64_t kn1 = (N && a3) ? 12ull * cnt : 0, kn2 = (N && a8) ? 12ull * cnt : 0;
            uint32_t f0; X87W_CSR(f0);
            const int ovl = morph_ovl(out, nb, src, nb)
                         || morph_ovl(out, nb, pa1, kp1) || morph_ovl(out, nb, pb1, kp1)
                         || morph_ovl(out, nb, pa2, kp2) || morph_ovl(out, nb, pb2, kp2)
                         || morph_ovl(out, nb, na1, kn1) || morph_ovl(out, nb, nb1, kn1)
                         || morph_ovl(out, nb, na2, kn2) || morph_ovl(out, nb, nb2, kn2);
            if (ovl || (f0 & X87W_GATE)) {
                X87W_CNT(2, ovl ? 5 : 1);
                morph_link_verts(g, cnt, P, N, C1, C2, a1, a3, a6, a8, a14, wp1, tp1, wp2, tp2, wn1, tn1, wn2, tn2, wl1, rate,
                                 &out, &src, &pa1, &pb1, &pa2, &pb2, &na1, &nb1, &na2, &nb2, 1);
            } else {
                const uint32_t o0 = out, s0 = src, pa10 = pa1, pb10 = pb1, pa20 = pa2, pb20 = pb2, na10 = na1, nb10 = nb1, na20 = na2, nb20 = nb2;
                morph_link_verts(g, cnt, P, N, C1, C2, a1, a3, a6, a8, a14, wp1, tp1, wp2, tp2, wn1, tn1, wn2, tn2, wl1, rate,
                                 &out, &src, &pa1, &pb1, &pa2, &pb2, &na1, &nb1, &na2, &nb2, 2);
                uint32_t f1; X87W_CSR(f1);
                const int trip = X87W_TRIP(f1);
                if (trip || X87W_ON(X87W_VERIFY)) {
                    u8 vbuf[2048]; const int ver = !trip && nb <= sizeof vbuf;
                    if (ver) memcpy(vbuf, g + o0, (size_t)nb);
                    if (trip) { X87W_SETCSR(f0); X87W_CNT(2, 2); }
                    out = o0; src = s0; pa1 = pa10; pb1 = pb10; pa2 = pa20; pb2 = pb20; na1 = na10; nb1 = nb10; na2 = na20; nb2 = nb20;
                    morph_link_verts(g, cnt, P, N, C1, C2, a1, a3, a6, a8, a14, wp1, tp1, wp2, tp2, wn1, tn1, wn2, tn2, wl1, rate,
                                     &out, &src, &pa1, &pb1, &pa2, &pb2, &na1, &nb1, &na2, &nb2, 1);
                    if (ver) { X87W_CNT(2, 3); if (memcmp(vbuf, g + o0, (size_t)nb)) X87W_CNT(2, 4); }
                } else X87W_CNT(2, 0);
            }
        }
        chunk = chunk + 4u * size + 4u;
        typ = g[chunk];
        if (typ == 0xFFu) break;
    }
    {
        const uint32_t m = rd32(g + chunk);
        wr32(g + out, m);
        wr32(s + N_EAX, chunk); wr32(s + N_ECX, m);
    }
done:
    wr32(s + N_EBX, ebx0); wr32(s + N_EBP, ebp0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0);
    wr32(s + N_ESP, E + 4u);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x004D6530: AquaticMine_MizugomiExec (floating underwater dust specks, 1,270 particles/tick; ~3.9% Core 0 on AM). */
void *sub_46f720(void *, uint32_t, void *);
void *sub_4d6370(void *, uint32_t, void *);
void *sub_4274e0(void *, uint32_t, void *);
void *sub_427680(void *, uint32_t, void *);
void *sub_4273b0(void *, uint32_t, void *);
void *sub_7a89d8(void *, uint32_t, void *);
void *sub_644760(void *, uint32_t, void *);

void *sub_4d6530(void *state, uint32_t pc, void *memory) {
    MARK(0x4d6530u);
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    const uint32_t obj = rd32(g + (uint32_t)(E + 4u));
    const uint32_t ebx0 = rd32(s + N_EBX), ebp0 = rd32(s + N_EBP), esi0 = rd32(s + N_ESI), edi0 = rd32(s + N_EDI);
    const uint32_t d1 = rd32(g + (uint32_t)(obj + 0x34u));
    const uint32_t pidx = g[d1 + 3u];
    const uint32_t F0 = E - 0x28u;

    if (rd32(g + 0x01DEA6C0u + 4u * pidx) == 0u) {
        wr32(g + (uint32_t)(F0 - 4u), obj);
        wr32(g + (uint32_t)(F0 - 8u), 0x004D6550u);
        wr32(s + N_ESP, F0 - 8u);
        sub_46f720(state, 0x46f720u, memory);
        MARK(0x4d6530u);
        goto done;
    }

    const int p24 = pc24(s);
    const uint32_t p0 = rd32(g + 0x01DEA6C0u);
    const uint32_t cam = rd32(g + 0x01DD92B0u);
    float nx0, ny0, nz0;
    if (cam) {
        double tx = (double)ldf(g + p0 + 0x14u) + (double)ldf(g + cam);
        double ty = (double)ldf(g + p0 + 0x18u) + (double)ldf(g + cam + 4u);
        double tz = (double)ldf(g + p0 + 0x1Cu) + (double)ldf(g + cam + 8u);
        if (p24) { tx = r24(tx); ty = r24(ty); tz = r24(tz); }
        tx *= 0.5; ty *= 0.5; tz *= 0.5;
        if (p24) { tx = r24(tx); ty = r24(ty); tz = r24(tz); }
        nx0 = (float)tx; ny0 = (float)ty; nz0 = (float)tz;
    } else {
        nx0 = ldf(g + p0 + 0x14u); ny0 = ldf(g + p0 + 0x18u); nz0 = ldf(g + p0 + 0x1Cu);
    }

    double dx0 = (double)ldf(g + d1 + 0x14u) - (double)nx0;
    double dy0 = (double)ldf(g + d1 + 0x18u) - (double)ny0;
    double dz0 = (double)ldf(g + d1 + 0x1Cu) - (double)nz0;
    if (p24) { dx0 = r24(dx0); dy0 = r24(dy0); dz0 = r24(dz0); }
    const float fdx0 = (float)dx0, fdy0 = (float)dy0, fdz0 = (float)dz0;
    stf(g + d1 + 0x14u, nx0); stf(g + d1 + 0x18u, ny0); stf(g + d1 + 0x1Cu, nz0);

    if (g[d1] != 0u) goto done;

    const uint32_t frame = rd32(g + 0x0174B03Cu);
    double fcnt = (double)(int32_t)frame;
    if ((int32_t)frame < 0) {
        fcnt += (double)ldf(g + 0x00904DF8u);
        if (p24) fcnt = r24(fcnt);
    }
    double ang_d = fcnt * 8.0;
    if (p24) ang_d = r24(ang_d);
    const int32_t ang = (ang_d > -2147483649.0 && ang_d < 2147483648.0) ? (int32_t)ang_d : (int32_t)0x80000000u;

    const uint32_t F1 = F0 - 8u;
    wr32(s + N_EAX, frame);
    wr32(g + (uint32_t)(F1 - 4u), 0x004D65DEu);
    wr32(s + N_ESP, F1 - 4u);
    sub_4d6370(state, 0x4d6370u, memory);
    MARK(0x4d6530u);
    const double wave = __builtin_fabs(x87_pop(s));

    const uint32_t vaddr = F1 + 0x24u;
    const uint32_t fzero = rd32(g + 0x008AF004u);
    wr32(g + vaddr, fzero);
    stf(g + vaddr + 4u, (float)wave);
    wr32(g + vaddr + 8u, fzero);

    uint32_t mptr = rd32(g + 0x01A557FCu);
    if (mptr + 0x30u <= rd32(g + 0x02670588u)) {
        memcpy(g + mptr + 0x30u, g + mptr, 0x30u);
        mptr += 0x30u;
        wr32(g + 0x01A557FCu, mptr);
    }
    if (mptr) {
        memset(g + mptr, 0, 0x30u);
        stf(g + mptr, 1.0f); stf(g + mptr + 0x14u, 1.0f); stf(g + mptr + 0x28u, 1.0f);
    }
    const uint32_t ang2 = (uint32_t)(ang + ang);
    if (ang2) {
        wr32(s + N_EBX, mptr);
        wr32(g + (uint32_t)(F1 - 4u), ang2);
        wr32(g + (uint32_t)(F1 - 8u), 0x004D6647u);
        wr32(s + N_ESP, F1 - 8u);
        sub_4274e0(state, 0x4274e0u, memory);
        MARK(0x4d6530u);
    }
    if (ang) {
        wr32(s + N_EBX, mptr);
        wr32(g + (uint32_t)(F1 - 4u), (uint32_t)ang);
        wr32(g + (uint32_t)(F1 - 8u), 0x004D6654u);
        wr32(s + N_ESP, F1 - 8u);
        sub_427680(state, 0x427680u, memory);
        MARK(0x4d6530u);
    }
    wr32(s + N_EAX, vaddr); wr32(s + N_EDX, vaddr); wr32(s + N_ECX, mptr);
    wr32(g + (uint32_t)(F1 - 4u), 0x004D6664u);
    wr32(s + N_ESP, F1 - 4u);
    sub_4273b0(state, 0x4273b0u, memory);
    MARK(0x4d6530u);
    if (mptr - 0x30u >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, mptr - 0x30u);

    double ddx = (double)ldf(g + vaddr) + (double)fdx0;
    double dvy = (double)ldf(g + vaddr + 4u) * 0.5;
    if (p24) { ddx = r24(ddx); dvy = r24(dvy); }
    double ddy = dvy + (double)fdy0;
    double ddz = (double)ldf(g + vaddr + 8u) + (double)fdz0;
    if (p24) { ddy = r24(ddy); ddz = r24(ddz); }
    const float dx = (float)ddx, dy = (float)ddy, dz = (float)ddz;

    const uint32_t d2ptr = rd32(g + (uint32_t)(obj + 0x38u));
    const int32_t cnt = (int32_t)rd32(g + (uint32_t)(d2ptr + 4u));
    uint32_t arr = rd32(g + d2ptr);
    if (cnt <= 0) goto done;

    const float lim = ldf(g + 0x00905664u);   /* 10000.0f */
    int32_t i = 0;

#if defined(__ARM_NEON)
    if (p24) {
        const float32x4_t vdx = vdupq_n_f32(dx), vdy = vdupq_n_f32(dy), vdz = vdupq_n_f32(dz);
        const float32x4_t vlim = vdupq_n_f32(lim);
        for (; i + 4 <= cnt; i += 4, arr += 48u) {
            float32x4x3_t v = vld3q_f32((const float *)(const void *)(g + arr));
            const float32x4_t nx = vaddq_f32(v.val[0], vdx);
            const float32x4_t ny = vaddq_f32(v.val[1], vdy);
            const float32x4_t nz = vaddq_f32(v.val[2], vdz);
            const float32x4_t d2 = vaddq_f32(vaddq_f32(vmulq_f32(nx, nx), vmulq_f32(ny, ny)), vmulq_f32(nz, nz));
            const uint32x4_t over = sa2v_vcgt_f32(d2, vlim);
            const uint32x2_t o2 = vorr_u32(vget_low_u32(over), vget_high_u32(over));
            if (__builtin_expect(vget_lane_u32(vpmax_u32(o2, o2), 0) == 0u, 1)) {
                v.val[0] = nx; v.val[1] = ny; v.val[2] = nz;
                vst3q_f32((float *)(void *)(g + arr), v);
                continue;
            }
            for (int k = 0; k < 4; k++) {
                const uint32_t pa = arr + 12u * (uint32_t)k;
                const float sx = ldf(g + pa) + dx;
                const float sy = ldf(g + pa + 4u) + dy;
                const float sz = ldf(g + pa + 8u) + dz;
                const float sd2 = (sx * sx + sy * sy) + sz * sz;
                if (sd2 > lim) {
                    wr32(g + (uint32_t)(F0 - 8u), 0x004D671Bu);
                    wr32(s + N_ESP, F0 - 8u);
                    sub_7a89d8(state, 0x7a89d8u, memory);
                    const int32_t rv = (int32_t)rd32(s + N_EAX);
                    const float rr = (float)(100.0 - (double)rv * (1.0 / 32768.0));
                    wr32(g + (uint32_t)(F0 - 4u), 1u);
                    stf(g + (uint32_t)(F0 - 8u), rr);
                    wr32(g + (uint32_t)(F0 - 12u), pa);
                    wr32(g + (uint32_t)(F0 - 16u), 0x004D6741u);
                    wr32(s + N_ESP, F0 - 16u);
                    sub_644760(state, 0x644760u, memory);
                    MARK(0x4d6530u);
                } else {
                    stf(g + pa, sx); stf(g + pa + 4u, sy); stf(g + pa + 8u, sz);
                }
            }
        }
    }
#endif
    for (; i < cnt; i++, arr += 12u) {
        double sx = (double)ldf(g + arr) + (double)dx;
        double sy = (double)ldf(g + arr + 4u) + (double)dy;
        double sz = (double)ldf(g + arr + 8u) + (double)dz;
        if (p24) { sx = r24(sx); sy = r24(sy); sz = r24(sz); }
        const float fx = (float)sx, fy = (float)sy, fz = (float)sz;
        double x2 = (double)fx * (double)fx, y2 = (double)fy * (double)fy, z2 = (double)fz * (double)fz;
        if (p24) { x2 = r24(x2); y2 = r24(y2); z2 = r24(z2); }
        double xy = x2 + y2;
        if (p24) xy = r24(xy);
        double d2d = xy + z2;
        if (p24) d2d = r24(d2d);
        if ((float)d2d > lim) {
            wr32(g + (uint32_t)(F0 - 8u), 0x004D671Bu);
            wr32(s + N_ESP, F0 - 8u);
            sub_7a89d8(state, 0x7a89d8u, memory);
            const int32_t rv = (int32_t)rd32(s + N_EAX);
            double prod = (double)rv * (1.0 / 32768.0);
            if (p24) prod = r24(prod);
            double rr = 100.0 - prod;
            if (p24) rr = r24(rr);
            wr32(g + (uint32_t)(F0 - 4u), 1u);
            stf(g + (uint32_t)(F0 - 8u), (float)rr);
            wr32(g + (uint32_t)(F0 - 12u), arr);
            wr32(g + (uint32_t)(F0 - 16u), 0x004D6741u);
            wr32(s + N_ESP, F0 - 16u);
            sub_644760(state, 0x644760u, memory);
            MARK(0x4d6530u);
        } else {
            stf(g + arr, fx); stf(g + arr + 4u, fy); stf(g + arr + 8u, fz);
        }
    }

done:
    wr32(s + N_EBX, ebx0); wr32(s + N_EBP, ebp0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0);
    wr32(s + N_ESP, E + 4u);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x005F8FD0: a camera visibility / collision classification for one object (cdecl, one argument: the object
 * P; plain `ret`; returns a class 0-9 in EAX). If P->[0] and P->[0Ch] are both 0: 0. If the camera mode
 * [0x1DB0FCC] is not 168h/169h: a pure flag decision on P->[4], P->[8], P->[24h]. Otherwise it samples the camera
 * motion (guest 0x7816B0: EDI = 0x1DB0E80, EAX -> four output pointers, args (motion, frame [0x1DB0FC4])), gets
 * the object's reference point (guest 0x6006C0 with ESI = P->[4], EBX = out, arg ftol(frame); else P->[18h..20h]),
 * builds a camera basis with two cross products (guest 0x5F8F10 inlined) and three square roots (_CIsqrt
 * 0x8290A0 inlined: the PC-rounded sqrt, as that CRT routine keeps the caller's precision; NaN inputs go to the
 * translated routine), then tests the point against it (dot products 0x5F8F70 / lengths 0x5F8FA0 inlined) and
 * falls through to the flag decision when it passes. Writes no guest memory itself except its own frame (below
 * ESP on return, not written here except what the callees read); the callees write theirs.
 * Out: EAX the class; ECX/EDX as the guest leaves them on the taken path (callee results, float bit patterns of
 * the basis, or what _CIsqrt leaves: ECX 0x922E60 when [0x17517F8] == 0, EDX its CW image, see cam_sqrt); EBX/ESI/EDI/EBP restored; ESP = E + 4; x87 TOP
 * unchanged. Not reproduced: the C0-C3 condition codes its last FCOM leaves in the status word (no MSVC caller
 * reads them). Arithmetic per the guest CW (PC24: r24 on every operation, as the translated code). */
void *sub_7816b0(void *state, uint32_t pc, void *memory);
void *sub_6006c0(void *state, uint32_t pc, void *memory);
/* the camera motion sampler 0x5F8FD0 calls (the native below in the game; the camera difftest substitutes a fake) */
#ifndef SA2V_MISC_CAM_MOTION
#define SA2V_MISC_CAM_MOTION sub_7816b0
#else
void *SA2V_MISC_CAM_MOTION(void *state, uint32_t pc, void *memory);
#endif
void *sub_8287c0(void *state, uint32_t pc, void *memory);
void *sub_8290a0(void *state, uint32_t pc, void *memory);

struct cam_ctx { u8 *s, *g; void *mem; int p24; uint32_t ecx, edx, ebx, esi, edi, ebp; };
#define R(c, v) ((c)->p24 ? r24(v) : (v))
static inline double ld(const u8 *g, uint32_t a) { return (double)ldf(g + a); }
static inline void cpf(u8 *g, uint32_t dst, uint32_t src) { wr32(g + dst, fcopy(rd32(g + src))); }

/* _CIsqrt (guest 0x8290A0) called with x in ST0 and ESP = esp (the return address goes at esp - 4) */
static double cam_sqrt(struct cam_ctx *c, double x, uint32_t esp, uint32_t ret) {
    if (x >= 0) {                                  /* +0, -0, positive, +inf: fsqrt at the caller's precision */
        double v = __builtin_sqrt(x);
        if (c->p24) v = r24(v);
        /* registers as the CRT leaves them: it saves EDX with a push, then FNSTCW overwrites the low half of that
         * slot (and, when the CW is not 27Fh, 0x82C215 the high half with the CW it loads), and pops it back */
        uint16_t cw; memcpy(&cw, c->s + N_CW, 2);
        c->edx = cw == 0x027F ? (c->edx & 0xFFFF0000u) | cw : ((uint32_t)((cw & 0x300u) | 0x7Fu) << 16) | cw;
        if (rd32(c->g + 0x017517F8u) == 0) c->ecx = 0x00922E60u;
        return v;
    }
    u8 *s = c->s;                                  /* NaN or negative: the CRT's error path, translated */
    wr32(c->g + (uint32_t)(esp - 4), ret);
    wr32(s + N_ECX, c->ecx); wr32(s + N_EDX, c->edx); wr32(s + N_EBX, c->ebx); wr32(s + N_ESI, c->esi);
    wr32(s + N_EDI, c->edi); wr32(s + N_EBP, c->ebp); wr32(s + N_ESP, esp - 4);
    x87_push(s, x);
    sub_8290a0(s, 0x8290a0, c->mem); MARK(0x5f8fd0u);
    c->ecx = rd32(s + N_ECX); c->edx = rd32(s + N_EDX);
    return x87_pop(s);
}
/* guest 0x5F8F10: out = tmp = u x v, u and v by value at [esp+4], [esp+10h]; leaves ECX = z bits, EDX = y bits */
static void cam_cross(struct cam_ctx *c, uint32_t u, uint32_t v, uint32_t tmp, uint32_t out) {
    u8 *g = c->g;
    const double ux = ld(g, u), uy = ld(g, u + 4), uz = ld(g, u + 8), vx = ld(g, v), vy = ld(g, v + 4), vz = ld(g, v + 8);
    const float x = (float)R(c, R(c, uy * vz) - R(c, uz * vy));
    const float y = (float)R(c, R(c, uz * vx) - R(c, ux * vz));
    const float z = (float)R(c, R(c, ux * vy) - R(c, uy * vx));
    stf(g + tmp, x); stf(g + (uint32_t)(tmp + 4), y); stf(g + (uint32_t)(tmp + 8), z);
    wr32(g + out, rd32(g + tmp)); wr32(g + (uint32_t)(out + 4), rd32(g + (uint32_t)(tmp + 4))); wr32(g + (uint32_t)(out + 8), rd32(g + (uint32_t)(tmp + 8)));
    c->edx = rd32(g + (uint32_t)(tmp + 4)); c->ecx = rd32(g + (uint32_t)(tmp + 8));
}
/* ((y*y + x*x) + z*z), the order of 0x5F8FA0 and of the inline copies at 0x5F90E6 / 0x5F9358 */
static inline double cam_len2(struct cam_ctx *c, double x, double y, double z) {
    return R(c, R(c, R(c, y * y) + R(c, x * x)) + R(c, z * z));
}

void *sub_5f8fd0(void *state, uint32_t pc, void *memory) {
    MARK(0x5f8fd0u);
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), F = E - 0x90, P = rd32(g + (uint32_t)(E + 4));
    struct cam_ctx C = { s, g, memory, pc24(s), rd32(s + N_ECX), rd32(s + N_EDX), rd32(s + N_EBX), rd32(s + N_ESI),
                         rd32(s + N_EDI), rd32(s + N_EBP) };
    struct cam_ctx *c = &C;
    const uint32_t ebx0 = C.ebx, ebp0 = C.ebp, esi0 = C.esi, edi0 = C.edi;
    uint32_t eax;
    wr32(g + (uint32_t)(E - 0x84), ebx0); wr32(g + (uint32_t)(E - 0x88), ebp0); wr32(g + (uint32_t)(E - 0x8C), esi0); wr32(g + F, edi0);
    C.ebp = P;
    if (rd32(g + P) == 0 && rd32(g + (uint32_t)(P + 0x0C)) == 0) { eax = 0; goto out; }
    {
        const uint32_t mode = rd32(g + 0x01DB0FCCu);
        if (mode != 0x168 && mode != 0x169) goto flags;
    }
    /* 0x5F9008: locals and the camera motion sample */
    const uint32_t k0 = fcopy(rd32(g + 0x008AF004u));
    wr32(g + (uint32_t)(F + 0x5C), k0); stf(g + (uint32_t)(F + 0x60), 1.0f); wr32(g + (uint32_t)(F + 0x64), k0);
    wr32(g + (uint32_t)(F + 0x40), F + 0x68); wr32(g + (uint32_t)(F + 0x44), F + 0x74); wr32(g + (uint32_t)(F + 0x48), F + 0x80); wr32(g + (uint32_t)(F + 0x4C), F + 0x84);
    {
        const uint32_t frame = fcopy(rd32(g + 0x01DB0FC4u));
        const uint32_t tab = rd32(g + (uint32_t)((rd32(g + 0x01DB0FC8u) << 5) + rd32(g + 0x01DB0FD4u) + 8));
        C.ecx = rd32(g + 0x01DB0EC4u);
        C.edx = rd32(g + (uint32_t)(tab + 4 * C.ecx));
        wr32(g + (uint32_t)(F - 4), frame); wr32(g + (uint32_t)(F - 8), C.edx); wr32(g + (uint32_t)(F - 12), 0x005F9077u);
        C.edi = 0x01DB0E80u;
        wr32(s + N_EAX, F + 0x40); wr32(s + N_ECX, C.ecx); wr32(s + N_EDX, C.edx); wr32(s + N_EBX, C.ebx);
        wr32(s + N_ESI, C.esi); wr32(s + N_EDI, C.edi); wr32(s + N_EBP, C.ebp); wr32(s + N_ESP, F - 12);
        SA2V_MISC_CAM_MOTION(state, 0x7816b0, memory); MARK(0x5f8fd0u);
        C.ecx = rd32(s + N_ECX); C.edx = rd32(s + N_EDX); C.ebx = rd32(s + N_EBX); C.esi = rd32(s + N_ESI);
        C.edi = rd32(s + N_EDI); C.ebp = rd32(s + N_EBP);
    }
    C.esi = rd32(g + (uint32_t)(C.ebp + 4));
    cpf(g, F + 0x28, F + 0x68); cpf(g, F + 0x2C, F + 0x6C); cpf(g, F + 0x30, F + 0x70);
    cpf(g, F + 0x34, F + 0x74); cpf(g, F + 0x38, F + 0x78); cpf(g, F + 0x3C, F + 0x7C);
    int have = 0;
    if (C.esi == 0) {
        if (g[C.ebp + 0x24] & 2) { eax = 4; goto out; }
    } else {
        /* ftol([0x1DB0FC4]) (guest 0x8287C0): the SSE2 path inline, the x87 path translated */
        const double fr = (double)ldf(g + 0x01DB0FC4u);
        uint32_t ft;
        if (rd32(g + 0x01D19BA4u) != 0) {
            ft = (fr > -2147483649.0 && fr < 2147483648.0) ? (uint32_t)(int32_t)fr : 0x80000000u;
        } else {
            wr32(g + (uint32_t)(F - 4), 0x005F90C0u);
            wr32(s + N_ECX, C.ecx); wr32(s + N_EDX, C.edx); wr32(s + N_EBX, C.ebx); wr32(s + N_ESI, C.esi);
            wr32(s + N_EDI, C.edi); wr32(s + N_EBP, C.ebp); wr32(s + N_ESP, F - 4);
            x87_push(s, fr);
            sub_8287c0(state, 0x8287c0, memory); MARK(0x5f8fd0u);
            ft = rd32(s + N_EAX); C.ecx = rd32(s + N_ECX); C.edx = rd32(s + N_EDX);
        }
        /* guest 0x6006C0 (ESI = P->[4], EBX = &L50, arg ft): the object's reference point, EAX = found */
        C.ebx = F + 0x50;
        wr32(g + (uint32_t)(F - 4), ft); wr32(g + (uint32_t)(F - 8), 0x005F90CAu);
        wr32(s + N_EAX, ft); wr32(s + N_ECX, C.ecx); wr32(s + N_EDX, C.edx); wr32(s + N_EBX, C.ebx);
        wr32(s + N_ESI, C.esi); wr32(s + N_EDI, C.edi); wr32(s + N_EBP, C.ebp); wr32(s + N_ESP, F - 8);
        sub_6006c0(state, 0x6006c0, memory); MARK(0x5f8fd0u);
        C.ecx = rd32(s + N_ECX); C.edx = rd32(s + N_EDX); C.ebx = rd32(s + N_EBX); C.esi = rd32(s + N_ESI);
        C.edi = rd32(s + N_EDI); C.ebp = rd32(s + N_EBP);
        have = rd32(s + N_EAX) != 0;
    }
    if (!have) {                                   /* 0x5F90D1 */
        C.edx = rd32(g + (uint32_t)(C.ebp + 0x20)); C.ecx = rd32(g + (uint32_t)(C.ebp + 0x1C));
        wr32(g + (uint32_t)(F + 0x58), C.edx); wr32(g + (uint32_t)(F + 0x54), C.ecx); wr32(g + (uint32_t)(F + 0x50), rd32(g + (uint32_t)(C.ebp + 0x18)));
    }
    /* 0x5F90E6: normalise the camera direction L34..L3C */
    {
        const double len = cam_sqrt(c, cam_len2(c, ld(g, F + 0x34), ld(g, F + 0x38), ld(g, F + 0x3C)), F, 0x005F9109u);
        stf(g + (uint32_t)(F + 0x14), (float)len);
        const double l = ld(g, F + 0x14);
        C.esi = rd32(g + (uint32_t)(F + 0x5C)); C.edi = rd32(g + (uint32_t)(F + 0x60)); C.ebx = rd32(g + (uint32_t)(F + 0x64));
        wr32(g + (uint32_t)(F - 12), C.esi); wr32(g + (uint32_t)(F - 8), C.edi); wr32(g + (uint32_t)(F - 4), C.ebx);
        stf(g + (uint32_t)(F + 0x34), (float)R(c, ld(g, F + 0x34) / l));
        wr32(g + (uint32_t)(F - 24), rd32(g + (uint32_t)(F + 0x34)));
        stf(g + (uint32_t)(F + 0x38), (float)R(c, ld(g, F + 0x38) / l));
        wr32(g + (uint32_t)(F - 20), rd32(g + (uint32_t)(F + 0x38)));
        stf(g + (uint32_t)(F + 0x3C), (float)R(c, ld(g, F + 0x3C) / l));
        wr32(g + (uint32_t)(F - 16), rd32(g + (uint32_t)(F + 0x3C)));
    }
    cam_cross(c, F - 24, F - 12, F + 0x5C, F + 0x40);            /* m = n x (0,1,0) -> L5C (and L40) */
    wr32(g + (uint32_t)(F - 12), rd32(g + (uint32_t)(F + 0x5C))); wr32(g + (uint32_t)(F - 8), rd32(g + (uint32_t)(F + 0x60))); wr32(g + (uint32_t)(F - 4), rd32(g + (uint32_t)(F + 0x64)));
    wr32(g + (uint32_t)(F - 24), C.esi); wr32(g + (uint32_t)(F - 20), C.edi); wr32(g + (uint32_t)(F - 16), C.ebx);
    cam_cross(c, F - 24, F - 12, F + 0x40, F + 0x18);            /* (0,1,0) x m -> L40 (and L18) */
    /* 0x5F91A3 */
    double cz;
    {
        const double c2y = ld(g, F + 0x44), c2x = ld(g, F + 0x40), c2z = ld(g, F + 0x48);
        memcpy(g + (uint32_t)(F + 0x18), &c2z, 8);
        const double s2 = R(c, R(c, R(c, c2x * c2x) + R(c, c2y * c2y)) + R(c, c2z * c2z));
        const double l2 = cam_sqrt(c, s2, F, 0x005F91CBu);
        stf(g + (uint32_t)(F + 0x14), (float)l2);
        stf(g + (uint32_t)(F + 0x48), (float)R(c, c2z / ld(g, F + 0x14)));
        cz = ld(g, F + 0x48);
        if (cz < ld(g, 0x008AF004u)) { stf(g + (uint32_t)(F + 0x48), (float)-cz); cz = ld(g, F + 0x48); }
    }
    /* 0x5F91FA: move the camera point back along n by D1 * cz */
    const double nx = ld(g, F + 0x34), ny = ld(g, F + 0x38), nz = ld(g, F + 0x3C);
    {
        double d1; memcpy(&d1, g + 0x00905120u, 8);
        stf(g + (uint32_t)(F + 0x28), (float)R(c, ld(g, F + 0x28) - R(c, R(c, nx * d1) * cz)));
        stf(g + (uint32_t)(F + 0x2C), (float)R(c, ld(g, F + 0x2C) - R(c, R(c, ny * d1) * cz)));
        stf(g + (uint32_t)(F + 0x30), (float)R(c, ld(g, F + 0x30) - R(c, cz * R(c, d1 * nz))));
    }
    const double q1 = ld(g, F + 0x50);
    stf(g + (uint32_t)(F + 0x40), (float)R(c, q1 - ld(g, F + 0x28)));
    stf(g + (uint32_t)(F + 0x44), (float)R(c, ld(g, F + 0x54) - ld(g, F + 0x2C)));
    stf(g + (uint32_t)(F + 0x48), (float)R(c, ld(g, F + 0x58) - ld(g, F + 0x30)));
    stf(g + (uint32_t)(F + 0x14), (float)R(c, R(c, R(c, ld(g, F + 0x44) * ny) + R(c, ld(g, F + 0x40) * nx)) + R(c, ld(g, F + 0x48) * nz)));
    if (ld(g, F + 0x14) < ld(g, 0x008AF004u)) { eax = 0; goto out; }   /* behind the camera */
    /* 0x5F92D2: move the point by D2 along n */
    {
        double d2; memcpy(&d2, g + 0x00905278u, 8);
        const double p1 = ld(g, F + 0x28);
        stf(g + (uint32_t)(F + 0x28), (float)R(c, p1 - R(c, nx * d2)));
        stf(g + (uint32_t)(F + 0x2C), (float)R(c, ld(g, F + 0x2C) - R(c, ny * d2)));
        stf(g + (uint32_t)(F + 0x30), (float)R(c, ld(g, F + 0x30) - R(c, d2 * nz)));
    }
    stf(g + (uint32_t)(F + 0x40), (float)R(c, q1 - ld(g, F + 0x28)));
    stf(g + (uint32_t)(F + 0x44), (float)R(c, ld(g, F + 0x54) - ld(g, F + 0x2C)));
    stf(g + (uint32_t)(F + 0x48), (float)R(c, ld(g, F + 0x58) - ld(g, F + 0x30)));
    const float k2 = ldf(g + 0x0090622Cu), k3 = ldf(g + 0x00906228u);
    {
        const double d2v = ld(g, F + 0x44), d1v = ld(g, F + 0x40), d3v = ld(g, F + 0x48);
        const double s2 = R(c, R(c, R(c, d1v * ld(g, F + 0x5C)) + R(c, d2v * ld(g, F + 0x60))) + R(c, d3v * ld(g, F + 0x64)));
        stf(g + (uint32_t)(F + 0x14), (float)s2);
        cpf(g, F + 0x18, F + 0x14);
        const double len = cam_sqrt(c, cam_len2(c, d1v, d2v, d3v), F, 0x005F936Bu);
        stf(g + (uint32_t)(F + 0x14), (float)len);
        stf(g + (uint32_t)(F + 0x14), (float)R(c, ld(g, F + 0x18) / ld(g, F + 0x14)));
        const double r = ld(g, F + 0x14);
        if (r > (double)k2 || r < (double)k3) { eax = 0; goto out; }
    }
    /* 0x5F93A5: from the point moved back by D3 along n: (d . (0,1,0)) / |d| inside the same cone */
    {
        double d3; memcpy(&d3, g + 0x00905938u, 8);
        const uint32_t up0 = C.esi, up1 = C.edi, up2 = C.ebx;
        wr32(g + (uint32_t)(F - 12), up0); wr32(g + (uint32_t)(F - 8), up1); wr32(g + (uint32_t)(F - 4), up2);
        stf(g + (uint32_t)(F + 0x28), (float)R(c, ld(g, F + 0x28) - R(c, nx * d3)));
        stf(g + (uint32_t)(F + 0x2C), (float)R(c, ld(g, F + 0x2C) - R(c, ny * d3)));
        stf(g + (uint32_t)(F + 0x30), (float)R(c, ld(g, F + 0x30) - R(c, d3 * nz)));
        stf(g + (uint32_t)(F + 0x40), (float)R(c, q1 - ld(g, F + 0x28)));
        C.ecx = rd32(g + (uint32_t)(F + 0x40)); wr32(g + (uint32_t)(F - 24), C.ecx);
        stf(g + (uint32_t)(F + 0x44), (float)R(c, ld(g, F + 0x54) - ld(g, F + 0x2C)));
        C.edx = rd32(g + (uint32_t)(F + 0x44)); wr32(g + (uint32_t)(F - 20), C.edx);
        stf(g + (uint32_t)(F + 0x48), (float)R(c, ld(g, F + 0x58) - ld(g, F + 0x30)));
        C.esi = rd32(g + (uint32_t)(F + 0x48)); wr32(g + (uint32_t)(F - 16), C.esi);
        /* guest 0x5F8F70: dot(u, (0,1,0)) stored into its v.x slot and reloaded */
        const double ux = ld(g, F + 0x40), uy = ld(g, F + 0x44), uz = ld(g, F + 0x48);
        const float dot = (float)R(c, R(c, R(c, (double)u2f(up1) * uy) + R(c, (double)u2f(up0) * ux)) + R(c, (double)u2f(up2) * uz));
        stf(g + (uint32_t)(F - 12), dot);
        stf(g + (uint32_t)(F + 0x18), dot);                    /* the caller's FSTP [ESP+30h] at ESP = F - 24 */
        wr32(g + (uint32_t)(F - 12), C.ecx); wr32(g + (uint32_t)(F - 8), C.edx); wr32(g + (uint32_t)(F - 4), C.esi);
        /* guest 0x5F8FA0: |u| (its sqrt called with ESP = F - 16), stored as float into its argument slot */
        const double len = cam_sqrt(c, cam_len2(c, ux, uy, uz), F - 16, 0x005F8FC1u);
        stf(g + (uint32_t)(F - 12), (float)len);
        stf(g + (uint32_t)(F + 0x14), (float)R(c, ld(g, F + 0x18) / ld(g, F - 12)));
        const double r = ld(g, F + 0x14);
        if (r > (double)k2 || r < (double)k3) { eax = 0; goto out; }
    }
flags:                                             /* 0x5F9473 */
    if (rd32(g + (uint32_t)(C.ebp + 4)) == 0) {
        eax = (g[C.ebp + 0x24] & 2) ? 4 : 1;
    } else {
        const uint32_t f = rd32(g + (uint32_t)(C.ebp + 0x24));
        if (f & 0x40) eax = 9;
        else if (rd32(g + (uint32_t)(C.ebp + 8)) != 0) eax = (f & 0x200) ? 3 : ((f & 0x3C) ? 7 : 3);
        else eax = (f & 0x200) ? 2 : ((f & 0x3C) ? 6 : 2);
    }
out:
    wr32(s + N_EAX, eax); wr32(s + N_ECX, C.ecx); wr32(s + N_EDX, C.edx);
    wr32(s + N_EBX, ebx0); wr32(s + N_EBP, ebp0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_misc_calls[2]);
    return memory;
}
#undef R

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00602200: the cutscene event scheduler (no arguments; ends with `jmp 0x602C60`, a tail call). Every
 * frame it scans eight event tables and fires the events whose time (an int, converted to float as the guest does
 * with FILD + FSTP m32) lies in (prev, now], prev = [0x1DB0FC0], now = [0x1DB0EC0]:
 *   1. [0x1DB0EC8]->(+4 list, +8 count) with times at 0x1FEFE20 (stride 8): 0x6B6E20(2, list[i].+4, t.+4, lang),
 *      then bumps a word in the returned object;   2. 0x1FF0620.. (512 x 48h): 0x437960 (ESI), 0x799360 + a
 *      float to [0x1A55660] in mode D2h, 0x602FF0(word), 0x442CF0/0x442D90 (EDI) or a flag, 0x443480 (EBX);
 *   3. 0x1FF9620.. (64 x 40h): six kinds (globals, or 0x604670(&event copy));   4. 0x1FFA620.. (2048 x 38h):
 *      0x603C60 (EAX = entry);   5. four blocks of 256 x 44h from 0x2016620: the first match per block is copied
 *      (40 bytes) to 0x1DB0EE0 + 28h*b, its kind to [0x1A291D0 + 4b], kind 2 -> 0x602D40(b) (EDI);
 *   6. 0x2027620.. (64 x 40h): up to six 16-byte records at 0x1DB0100 + 16*k;   7. 0x2028620.. (64 x 40h): two
 *      ftol(word * [0x905528]) and 0x604280(&event copy);   8. 0x2029620.. (64 x 40h): 0x5FAFB0 (after a strcmp
 *      with "op30..."), 0x5FADD0, or a virtual call +20h/+24h on 0x423C10()->+8.
 * then a flag update, 0x602B80 and the tail 0x602C60 (both byte ramps of four colour bytes; 0x602C60 is not a
 * separate translated function, it is done here as the guest does it).
 * The native scans the tables in C and runs the per-event code with the registers the guest has there (callees
 * are the translated functions, entered with the guest's exact registers, stack frame and x87 TOP). It writes the
 * guest's frame locals too (the callees get pointers into it). Registers on return: EAX/ECX/EDX as 0x602C60 leaves
 * them (its partial byte moves keep the upper bits the scan left in ECX/EDX, so those are tracked exactly), the
 * callee-saved ones restored, ESP = E + 4, x87 TOP unchanged.
 * FNSTSW images: the guest's AX after each compare is its status word; the native rebuilds it from the state's
 * status word (C1 and the exception bits as the last FNSTSW left them, TOP, and the compare's C0/C2/C3), and leaves
 * the last one in the state's status word. Remill's separate condition-code bytes (state.sw.c0..) are not updated
 * (nothing reads them before the next compare rewrites them). */
void *sub_6b6e20(void *, uint32_t, void *); void *sub_437960(void *, uint32_t, void *);
void *sub_799360(void *, uint32_t, void *); void *sub_602ff0(void *, uint32_t, void *);
void *sub_442cf0(void *, uint32_t, void *); void *sub_442d90(void *, uint32_t, void *);
void *sub_443480(void *, uint32_t, void *); void *sub_604670(void *, uint32_t, void *);
void *sub_603c60(void *, uint32_t, void *); void *sub_602d40(void *, uint32_t, void *);
void *sub_604280(void *, uint32_t, void *); void *sub_5fafb0(void *, uint32_t, void *);
void *sub_5fadd0(void *, uint32_t, void *); void *sub_423c10(void *, uint32_t, void *);
void *sub_602b80(void *, uint32_t, void *);
void *__remill_function_call(void *, uint32_t, void *);

struct ev_ctx {
    u8 *s, *g; void *mem; int p24;
    uint32_t eax, ecx, edx, ebx, esi, edi, ebp;
    uint16_t swbase;        /* status word bits other than C0/C2/C3 and TOP */
    unsigned top0;          /* x87 TOP on entry (the stack is empty there) */
    uint16_t swlast;        /* C0/C2/C3 of the last FNSTSW */
};
static inline uint16_t ev_cc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500;
    return a < b ? 0x0100 : a > b ? 0 : 0x4000;
}
/* FNSTSW AX after a compare, with `depth` values on the x87 stack */
static inline uint32_t ev_fnstsw(struct ev_ctx *c, uint16_t cc, unsigned depth) {
    c->swlast = cc;
    const uint16_t img = (uint16_t)(c->swbase | cc | (((c->top0 - depth) & 7u) << 11));
    c->eax = (c->eax & 0xFFFF0000u) | img;
    return img;
}
static inline void ev_put_sw(struct ev_ctx *c, unsigned depth) {
    const uint16_t sw = (uint16_t)(c->swbase | c->swlast | (((c->top0 - depth) & 7u) << 11));
    memcpy(c->s + N_SW, &sw, 2);
}
/* call a translated function with the tracked registers, ESP = esp (return address already at [esp]) */
static void ev_call(struct ev_ctx *c, void *(*fn)(void *, uint32_t, void *), uint32_t pc, uint32_t esp) {
    u8 *s = c->s;
    ev_put_sw(c, 0);
    wr32(s + N_EAX, c->eax); wr32(s + N_ECX, c->ecx); wr32(s + N_EDX, c->edx); wr32(s + N_EBX, c->ebx);
    wr32(s + N_ESI, c->esi); wr32(s + N_EDI, c->edi); wr32(s + N_EBP, c->ebp); wr32(s + N_ESP, esp);
    if (fn) fn(s, pc, c->mem); else __remill_function_call(s, pc, c->mem);
    MARK(0x602200u);
    c->eax = rd32(s + N_EAX); c->ecx = rd32(s + N_ECX); c->edx = rd32(s + N_EDX); c->ebx = rd32(s + N_EBX);
    c->esi = rd32(s + N_ESI); c->edi = rd32(s + N_EDI); c->ebp = rd32(s + N_EBP);
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    c->swbase = sw & (uint16_t)~0x7D00u; c->swlast = sw & 0x4500u;
}
/* the time test of tables 1-4 and 8 (FCOMP now,v / FCOMPP prev,v); returns 1 to fire */
static inline int ev_test_a(struct ev_ctx *c, double v, double now, double prev) {
    if (ev_fnstsw(c, ev_cc(now, v), 1) & 0x0100) return 0;
    return (ev_fnstsw(c, ev_cc(prev, v), 0) & 0x0500) == 0x0100;
}
/* the test of tables 5-7 (FCOM v,now with d1 values on the stack / FCOMP v,prev leaving d2) */
static inline int ev_test_b(struct ev_ctx *c, double v, double now, double prev, unsigned d1, unsigned d2) {
    const uint16_t a = ev_fnstsw(c, ev_cc(v, now), d1) & 0x4100;
    if (a == 0 || a == 0x4100) return 0;
    return (ev_fnstsw(c, ev_cc(v, prev), d2) & 0x4100) == 0;
}
static inline float ev_time(const u8 *p) { return (float)(int32_t)rd32(p); }   /* FILD m32 + FSTP m32 */
/* ftol (guest 0x8287C0) of x, with depth_after values (D at 0x905528) under it on the x87 stack */
static uint32_t ev_ftol(struct ev_ctx *c, double x, unsigned depth_after, uint32_t esp, uint32_t ret) {
    if (rd32(c->g + 0x01D19BA4u) != 0)
        return (x > -2147483649.0 && x < 2147483648.0) ? (uint32_t)(int32_t)x : 0x80000000u;
    u8 *s = c->s;
    double d; memcpy(&d, c->g + 0x00905528u, 8);
    ev_put_sw(c, 0);
    for (unsigned i = 0; i < depth_after; i++) x87_push(s, d);   /* the stack below the argument */
    x87_push(s, x);
    wr32(c->g + (uint32_t)(esp - 4), ret);
    {
        wr32(s + N_EAX, c->eax); wr32(s + N_ECX, c->ecx); wr32(s + N_EDX, c->edx); wr32(s + N_EBX, c->ebx);
        wr32(s + N_ESI, c->esi); wr32(s + N_EDI, c->edi); wr32(s + N_EBP, c->ebp); wr32(s + N_ESP, esp - 4);
        sub_8287c0(s, 0x8287c0, c->mem); MARK(0x602200u);
        c->ecx = rd32(s + N_ECX); c->edx = rd32(s + N_EDX);
    }
    for (unsigned i = 0; i < depth_after; i++) (void)x87_pop(s);
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    c->swbase = sw & (uint16_t)~0x7D00u; c->swlast = sw & 0x4500u;
    return rd32(s + N_EAX);
}
/* one step of the colour ramps 0x602B80 / 0x602C60: byte d moves toward c by at most 3 */
static inline void ev_ramp(struct ev_ctx *c, uint32_t cur, uint32_t tgt, int last) {
    u8 *g = c->g;
    const uint8_t d = g[cur], t = g[tgt];
    c->edx = (c->edx & ~0xFFu) | d;
    c->ecx = (c->ecx & ~0xFFu) | t;
    uint32_t eax = d;
    uint8_t store;
    if (d < t) {
        c->ecx = t; eax = d + 3u;
        store = (int32_t)eax <= (int32_t)c->ecx ? (uint8_t)eax : t;
        if (!last && (int32_t)eax > (int32_t)c->ecx) eax = c->ecx;
    } else if (d > t) {
        c->ecx = t; eax = d - 3u;
        store = (int32_t)eax >= (int32_t)c->ecx ? (uint8_t)eax : t;
        if (!last && (int32_t)eax < (int32_t)c->ecx) eax = c->ecx;
    } else {
        store = d;
    }
    g[cur] = store;
    c->eax = eax;
}

void *sub_602200(void *state, uint32_t pc, void *memory) {
    MARK(0x602200u);
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), F = E - 0xB4;
    struct ev_ctx C;
    struct ev_ctx *c = &C;
    C.s = s; C.g = g; C.mem = memory; C.p24 = pc24(s);
    C.eax = rd32(s + N_EAX); C.ecx = rd32(s + N_ECX); C.edx = rd32(s + N_EDX); C.ebx = rd32(s + N_EBX);
    C.esi = rd32(s + N_ESI); C.edi = rd32(s + N_EDI); C.ebp = rd32(s + N_EBP);
    {
        uint16_t sw; memcpy(&sw, s + N_SW, 2);
        C.top0 = (sw >> 11) & 7u; C.swbase = sw & (uint16_t)~0x7D00u; C.swlast = sw & 0x4500u;
    }
    const uint32_t ebx0 = C.ebx, ebp0 = C.ebp, esi0 = C.esi, edi0 = C.edi;
    wr32(g + (uint32_t)(E - 0xA8), ebx0); wr32(g + (uint32_t)(E - 0xAC), ebp0); wr32(g + (uint32_t)(E - 0xB0), esi0); wr32(g + F, edi0);
    C.edx = rd32(g + 0x01DB0EC8u);
    C.eax = rd32(g + 0x01DB0FCCu);
    C.ebx = 0;
    wr32(g + (uint32_t)(F + 0x1C), C.eax);
    double now = ldf(g + 0x01DB0EC0u), prev = ldf(g + 0x01DB0FC0u);
#define EV_TIMES() (now = ldf(g + 0x01DB0EC0u), prev = ldf(g + 0x01DB0FC0u))
    /* 1 */
    if (C.edx != 0) {
        C.esi = 0;
        if ((int32_t)rd32(g + (uint32_t)(C.edx + 8)) > 0) {
            C.edi = 0x1E;
            do {
                __builtin_prefetch(g + (uint32_t)(8 * C.esi + 0x01FEFE20u + 128));
                const float v = ev_time(g + (uint32_t)(8 * C.esi + 0x01FEFE20u));
                stf(g + (uint32_t)(F + 0x10), v);
                if (ev_test_a(c, v, now, prev)) {
                    C.eax = (uint32_t)(int32_t)(int8_t)g[0x0174AFD1u];
                    C.ecx = rd32(g + (uint32_t)(8 * C.esi + 0x01FEFE24u));
                    C.edx = rd32(g + (uint32_t)(rd32(g + (uint32_t)(C.edx + 4)) + 8 * C.esi + 4));
                    wr32(g + (uint32_t)(F - 4), C.eax); wr32(g + (uint32_t)(F - 8), C.ecx); wr32(g + (uint32_t)(F - 12), C.edx); wr32(g + (uint32_t)(F - 16), 2);
                    wr32(g + (uint32_t)(F - 20), 0x0060227Cu);
                    ev_call(c, sub_6b6e20, 0x6b6e20, F - 20);
                    EV_TIMES();
                    C.eax = rd32(g + (uint32_t)(C.eax + 0x38));
                    C.edx = rd32(g + 0x01DB0EC8u);
                    { uint16_t w; memcpy(&w, g + (uint32_t)(C.eax + 4), 2); w = (uint16_t)(w + (uint16_t)C.edi); memcpy(g + (uint32_t)(C.eax + 4), &w, 2); }
                    wr32(g + (uint32_t)(C.eax + 0x38), C.ebx);
                }
                C.esi++;
            } while ((int32_t)C.esi < (int32_t)rd32(g + (uint32_t)(C.edx + 8)));
        }
    }
    /* 2 */
    for (C.ebp = 0x01FF0624u; (int32_t)C.ebp < 0x01FF9624; C.ebp += 0x48) {
        __builtin_prefetch(g + (uint32_t)(C.ebp - 4 + 8 * 0x48));     /* the scans are memory-bound: fetch ahead */
        const float v = ev_time(g + (uint32_t)(C.ebp - 4));
        stf(g + (uint32_t)(F + 0x10), v);
        if (!ev_test_a(c, v, now, prev)) continue;
        C.eax = (C.eax & ~0xFFu) | g[C.ebp];
        if ((int8_t)g[C.ebp] >= 0) {
            C.esi = (uint32_t)(int32_t)(int8_t)g[C.ebp];
            wr32(g + (uint32_t)(F - 4), 0x006022E0u);
            ev_call(c, sub_437960, 0x437960, F - 4); EV_TIMES();
        }
        if ((int8_t)g[C.ebp + 1] >= 0 && rd32(g + (uint32_t)(F + 0x1C)) == 0xD2) {
            wr32(g + (uint32_t)(F - 4), 0x006022F5u);
            ev_call(c, sub_799360, 0x799360, F - 4); EV_TIMES();
            C.eax = (uint32_t)((int32_t)(int8_t)g[C.ebp + 1] * 0x258);
            wr32(g + (uint32_t)(F + 0x10), C.eax);
            double k; memcpy(&k, g + 0x00904DB0u, 8);
            const double q = k / (double)(int32_t)C.eax;
            stf(g + 0x01A55660u, (float)(C.p24 ? r24(q) : q));
        }
        { uint16_t w; memcpy(&w, g + (uint32_t)(C.ebp + 2), 2); C.eax = w;
          if ((int16_t)w >= 0) {
              C.ecx = (uint32_t)(int32_t)(int16_t)w;
              wr32(g + (uint32_t)(F - 4), C.ecx); wr32(g + (uint32_t)(F - 8), 0x00602325u);
              ev_call(c, sub_602ff0, 0x602ff0, F - 8); EV_TIMES();
          } }
        C.eax = (C.eax & ~0xFFu) | g[C.ebp + 4];
        C.edi = C.ebp + 4;
        { const uint8_t al = g[C.ebp + 4];
          if (al != 0 && al != 0x20) {
              if (al == 0x2D) {
                  C.eax = rd32(g + 0x01A55998u);
                  if (C.eax) wr32(g + (uint32_t)(C.eax + 4), 3);
              } else {
                  wr32(g + (uint32_t)(F - 4), 0x00602351u); ev_call(c, sub_442cf0, 0x442cf0, F - 4); EV_TIMES();
                  wr32(g + (uint32_t)(F - 4), 0x00602356u); ev_call(c, sub_442d90, 0x442d90, F - 4); EV_TIMES();
              }
          } }
        C.eax = (C.eax & ~0xFFu) | g[C.ebp + 0x14];
        C.ebx = C.ebp + 0x14;
        { const uint8_t al = g[C.ebp + 0x14];
          if (al != 0 && al != 0x20) { wr32(g + (uint32_t)(F - 4), 0x00602369u); ev_call(c, sub_443480, 0x443480, F - 4); EV_TIMES(); } }
    }
    /* 3 */
    for (C.esi = 0x01FF9620u; (int32_t)C.esi < 0x01FFA620; C.esi += 0x40) {
        __builtin_prefetch(g + (uint32_t)(C.esi + 8 * 0x40));
        C.ecx = rd32(g + C.esi);
        wr32(g + (uint32_t)(F + 0x10), C.ecx);
        const float v = (float)(int32_t)C.ecx;
        stf(g + (uint32_t)(F + 0x10), v);
        if (!ev_test_a(c, v, now, prev)) continue;
        C.eax = (uint32_t)((int32_t)(int8_t)g[C.esi + 4] - 1);
        if (C.eax > 5) continue;
        switch (C.eax) {
        case 0: C.edx = rd32(g + (uint32_t)(C.esi + 8)); wr32(g + 0x01DB0EBCu, C.edx); break;
        case 1: C.eax = rd32(g + (uint32_t)(C.esi + 8)); wr32(g + 0x01DB0EB8u, C.eax); wr32(g + 0x01DB0EBCu, C.eax); break;
        case 2:
            C.eax = (C.eax & ~0xFFu) | g[C.esi + 0x0C];
            C.edx = rd32(g + (uint32_t)(C.esi + 0x10));
            g[F + 0x25] = (uint8_t)C.eax;
            C.eax = rd32(g + (uint32_t)(C.esi + 0x14));
            wr32(g + (uint32_t)(F + 0x20), C.ecx);
            C.ecx = (C.ecx & 0xFFFF0000u) | (uint32_t)(g[C.esi + 0x0E] | g[C.esi + 0x0F] << 8);
            wr32(g + (uint32_t)(F + 0x2C), C.eax);
            g[F + 0x26] = (uint8_t)C.ecx; g[F + 0x27] = (uint8_t)(C.ecx >> 8);
            C.ecx = rd32(g + (uint32_t)(C.esi + 0x18));
            wr32(g + (uint32_t)(F + 0x28), C.edx);
            C.edx = rd32(g + (uint32_t)(C.esi + 0x1C));
            C.eax = F + 0x20;
            wr32(g + (uint32_t)(F - 4), C.eax);
            g[F + 0x24] = 1;
            wr32(g + (uint32_t)(F + 0x30), C.ecx); wr32(g + (uint32_t)(F + 0x34), C.edx);
            wr32(g + (uint32_t)(F - 8), 0x0060242Du);
            ev_call(c, sub_604670, 0x604670, F - 8); EV_TIMES();
            break;
        case 3:
            C.edx = (C.edx & 0xFFFF0000u) | (uint32_t)(g[C.esi + 0x0E] | g[C.esi + 0x0F] << 8);
            C.eax = rd32(g + (uint32_t)(C.esi + 0x10));
            wr32(g + (uint32_t)(F + 0x20), C.ecx);
            C.ecx = (C.ecx & ~0xFFu) | g[C.esi + 0x0C];
            g[F + 0x25] = (uint8_t)C.ecx;
            C.ecx = rd32(g + (uint32_t)(C.esi + 0x14));
            wr32(g + (uint32_t)(F + 0x2C), C.ecx);
            g[F + 0x26] = (uint8_t)C.edx; g[F + 0x27] = (uint8_t)(C.edx >> 8);
            C.edx = rd32(g + (uint32_t)(C.esi + 0x18));
            wr32(g + (uint32_t)(F + 0x28), C.eax);
            C.eax = rd32(g + (uint32_t)(C.esi + 0x1C));
            C.ecx = F + 0x20;
            wr32(g + (uint32_t)(F - 4), C.ecx);
            g[F + 0x24] = 0;
            wr32(g + (uint32_t)(F + 0x30), C.edx); wr32(g + (uint32_t)(F + 0x34), C.eax);
            wr32(g + (uint32_t)(F - 8), 0x00602471u);
            ev_call(c, sub_604670, 0x604670, F - 8); EV_TIMES();
            break;
        case 4: C.eax = rd32(g + (uint32_t)(C.esi + 8)); wr32(g + 0x01DB0F88u, C.eax); wr32(g + 0x01DB0F8Cu, C.eax); break;
        default: C.edx = rd32(g + (uint32_t)(C.esi + 8)); wr32(g + 0x01DB0F8Cu, C.edx); break;
        }
    }
    wr32(g + 0x0174B03Cu, 0);
    /* 4 */
    for (C.esi = 0x01FFA620u; (int32_t)C.esi < 0x02016620; C.esi += 0x38) {
        __builtin_prefetch(g + (uint32_t)(C.esi + 8 * 0x38));
        const float v = ev_time(g + C.esi);
        stf(g + (uint32_t)(F + 0x10), v);
        if (!ev_test_a(c, v, now, prev)) continue;
        C.eax = C.esi;
        wr32(g + (uint32_t)(F - 4), 0x006024DFu);
        ev_call(c, sub_603c60, 0x603c60, F - 4); EV_TIMES();
    }
    /* 5 */
    C.esi = 0; C.ebp = 0;
    wr32(g + (uint32_t)(F + 0x10), 0); wr32(g + (uint32_t)(F + 0x18), 0x01DB0EE0u);
    for (C.ebx = 0x02016620u; (int32_t)C.ebx < 0x02027620; C.ebx += 0x4400, C.ebp++) {
        const double pv = ldf(g + 0x01DB0FC0u), nw = ldf(g + 0x01DB0EC0u);
        C.ecx = 0; C.edx = C.ebx;
        for (;;) {
            __builtin_prefetch(g + (uint32_t)(C.edx + 8 * 0x44));
            const float v = ev_time(g + C.edx);
            stf(g + (uint32_t)(F + 0x14), v);
            if (ev_test_b(c, v, nw, pv, 3, 2)) {
                C.eax = rd32(g + (uint32_t)(F + 0x10));
                C.edi = rd32(g + (uint32_t)(F + 0x18));
                C.ecx += C.eax;
                C.eax = C.ecx * 0x44u;
                C.esi = C.eax + 0x02016628u;
                for (int k = 0; k < 10; k++) wr32(g + (uint32_t)(C.edi + 4 * k), rd32(g + (uint32_t)(C.esi + 4 * k)));
                C.edi += 40; C.esi += 40;
                C.ecx = rd32(g + (uint32_t)(C.eax + 0x02016624u));
                wr32(g + (uint32_t)(4 * C.ebp + 0x01A291D0u), C.ecx);
                C.esi = 0;
                break;
            }
            C.ecx++; C.edx += 0x44;
            if ((int32_t)C.ecx >= 0x100) break;
        }
        if (rd32(g + (uint32_t)(4 * C.ebp + 0x01A291D0u)) == 2) {
            C.edi = rd32(g + (uint32_t)(F + 0x18));
            wr32(g + (uint32_t)(F - 4), C.ebp); wr32(g + (uint32_t)(F - 8), 0x0060258Du);
            ev_call(c, sub_602d40, 0x602d40, F - 8);
        }
        wr32(g + (uint32_t)(F + 0x10), rd32(g + (uint32_t)(F + 0x10)) + 0x100);
        wr32(g + (uint32_t)(F + 0x18), rd32(g + (uint32_t)(F + 0x18)) + 0x28);
    }
    EV_TIMES();
    /* 6: [now, prev] stay on the x87 stack into table 7 */
    {
        const double pv = ldf(g + 0x01DB0FC0u), nw = ldf(g + 0x01DB0EC0u);
        for (C.ecx = 0x02027620u; (int32_t)C.ecx < 0x02028620; C.ecx += 0x40) {
            __builtin_prefetch(g + (uint32_t)(C.ecx + 8 * 0x40));
            const float v = ev_time(g + C.ecx);
            stf(g + (uint32_t)(F + 0x14), v);
            if (!ev_test_b(c, v, nw, pv, 3, 2)) continue;
            C.edx = 1;
            for (int k = 0; k < 6; k++) {
                C.eax = (uint32_t)(int32_t)(int8_t)g[C.ecx + 8 + k];
                if ((int32_t)C.eax < (int32_t)C.esi) {
                    if (k == 5) break;
                    continue;
                }
                C.eax <<= 4;
                if (k < 5) {
                    C.edi = rd32(g + (uint32_t)(C.ecx + 0x10));
                    wr32(g + (uint32_t)(C.eax + 0x01DB0100u), C.edx); wr32(g + (uint32_t)(C.eax + 0x01DB0104u), C.edi);
                    C.edi = rd32(g + (uint32_t)(C.ecx + 4));
                    wr32(g + (uint32_t)(C.eax + 0x01DB0108u), C.edi); wr32(g + (uint32_t)(C.eax + 0x01DB010Cu), C.esi);
                } else {
                    wr32(g + (uint32_t)(C.eax + 0x01DB0100u), C.edx);
                    C.edx = rd32(g + (uint32_t)(C.ecx + 0x10)); wr32(g + (uint32_t)(C.eax + 0x01DB0104u), C.edx);
                    C.edx = rd32(g + (uint32_t)(C.ecx + 4)); wr32(g + (uint32_t)(C.eax + 0x01DB0108u), C.edx);
                    wr32(g + (uint32_t)(C.eax + 0x01DB010Cu), C.esi);
                }
            }
        }
        /* 7: the stack is [D, now, prev] for the first entry's compare (FCOM ST(2) = now), then [D] + reloads */
        double d; memcpy(&d, g + 0x00905528u, 8);
        double nw7 = nw, pv7 = pv;
        for (C.esi = 0x02028640u; (int32_t)C.esi < 0x02029640; C.esi += 0x40) {
            if (C.esi != 0x02028640u) { nw7 = ldf(g + 0x01DB0EC0u); pv7 = ldf(g + 0x01DB0FC0u); }
            __builtin_prefetch(g + (uint32_t)(C.esi + 8 * 0x40));
            const float v = ev_time(g + C.esi);
            stf(g + (uint32_t)(F + 0x14), v);
            if (!ev_test_b(c, v, nw7, pv7, 4, 2)) continue;   /* FCOM ST(2); FSTP ST(2); FXCH; FCOMP ST(2) */
            C.eax = (uint32_t)(int32_t)(int16_t)(g[C.esi - 6] | g[C.esi - 5] << 8);
            wr32(g + (uint32_t)(F + 0x14), C.eax);
            const double x = C.p24 ? r24((double)(int32_t)C.eax * d) : (double)(int32_t)C.eax * d;
            C.eax = ev_ftol(c, x, 1, F, 0x00602762u);
            C.ecx = (uint32_t)(int32_t)(int16_t)(g[C.esi - 4] | g[C.esi - 3] << 8);
            wr32(g + (uint32_t)(F + 0x14), C.ecx);
            wr32(g + (uint32_t)(F + 0x4C), C.eax);
            const double y = C.p24 ? r24((double)(int32_t)C.ecx * d) : (double)(int32_t)C.ecx * d;
            C.eax = ev_ftol(c, y, 0, F, 0x00602779u);
            C.ecx = rd32(g + (uint32_t)(C.esi + 0x14));
            cpf(g, F + 0x54, C.esi - 0x20);
            C.edx = rd32(g + (uint32_t)(C.esi + 4));
            cpf(g, F + 0x58, C.esi - 0x1C);
            wr32(g + (uint32_t)(F + 0x48), C.eax);
            cpf(g, F + 0x5C, C.esi - 0x18);
            C.eax = rd32(g + (uint32_t)(C.esi + 0x10));
            wr32(g + (uint32_t)(F + 0x7C), C.ecx);
            cpf(g, F + 0x60, C.esi - 0x14);
            wr32(g + (uint32_t)(F + 0x6C), C.edx);
            C.edx = rd32(g + (uint32_t)(C.esi + 0x18));
            cpf(g, F + 0x64, C.esi - 0x10);
            wr32(g + (uint32_t)(F + 0x78), C.eax);
            C.eax = rd32(g + (uint32_t)(C.esi + 0x1C));
            cpf(g, F + 0x68, C.esi - 0x0C);
            C.ecx = F + 0x48;
            wr32(g + (uint32_t)(F - 4), C.ecx);
            wr32(g + (uint32_t)(F + 0x80), C.edx);
            cpf(g, F + 0x70, C.esi + 8);
            wr32(g + (uint32_t)(F + 0x84), C.eax);
            cpf(g, F + 0x74, C.esi + 0x0C);
            wr32(g + (uint32_t)(F - 8), 0x006027E8u);
            ev_call(c, sub_604280, 0x604280, F - 8);
            memcpy(&d, g + 0x00905528u, 8);
        }
    }
    EV_TIMES();
    /* 8 */
    C.esi = 0x02029620u;
    C.ebx = (C.ebx & ~0xFFu) | 0x73;
    for (; (int32_t)C.esi < 0x0202A620; C.esi += 0x40) {
        __builtin_prefetch(g + (uint32_t)(C.esi + 8 * 0x40));
        const float v = ev_time(g + C.esi);
        stf(g + (uint32_t)(F + 0x14), v);
        if (!ev_test_a(c, v, now, prev)) continue;
        C.eax = (uint32_t)((int32_t)(int8_t)g[C.esi + 0x0C] - 1);
        if (C.eax > 5) continue;
        if (C.eax == 0 || C.eax == 2 || C.eax == 3) {           /* 0x602854 */
            C.edx = rd32(g + (uint32_t)(C.esi + 4));
            const double f = ldf(g + (uint32_t)(C.esi + 8));
            wr32(g + 0x01A28E5Cu, C.edx);
            double r;
            const uint16_t img = ev_fnstsw(c, ev_cc(ldf(g + 0x008AF004u), f), 0);
            if (((img >> 8) & 0x44) == 0x40) r = 1.0;              /* equal */
            else { double m; memcpy(&m, g + 0x00904DD0u, 8); r = f * m; if (C.p24) r = r24(r); }
            stf(g + 0x01A28E60u, (float)r);
            C.eax = C.esi + 0x10;
            wr32(g + 0x01A28E58u, C.eax);
            if (g[0x0174AFD1u] == 1) {
                C.ecx = 0x008C72DCu;
                int res;
                for (;;) {
                    uint8_t dl = g[C.eax];
                    C.edx = (C.edx & ~0xFFu) | dl;
                    if (dl != g[C.ecx]) { res = dl < g[C.ecx] ? -1 : 1; break; }
                    if (dl == 0) { res = 0; break; }
                    dl = g[C.eax + 1];
                    C.edx = (C.edx & ~0xFFu) | dl;
                    if (dl != g[C.ecx + 1]) { res = dl < g[C.ecx + 1] ? -1 : 1; break; }
                    C.eax += 2; C.ecx += 2;
                    if (dl == 0) { res = 0; break; }
                }
                C.eax = (uint32_t)res;
                if (res == 0) {
                    g[C.esi + 0x15] = 0x75;
                    C.eax = rd32(g + 0x01A28E58u);
                    g[C.eax + 6] = (uint8_t)C.ebx;
                }
            }
            C.ecx = (uint32_t)(int32_t)(int8_t)g[C.esi + 0x0C];
            wr32(g + (uint32_t)(F - 4), 0x01A28E58u);
            wr32(g + 0x01A28E64u, C.ecx);
            wr32(g + (uint32_t)(F - 8), 0x006028DFu);
            ev_call(c, sub_5fafb0, 0x5fafb0, F - 8); EV_TIMES();
        } else if (C.eax == 1) {                                  /* 0x6028E4 */
            C.edx = (uint32_t)(int32_t)(int8_t)g[C.esi + 0x0D];
            wr32(g + (uint32_t)(F - 4), C.edx);
            C.eax = C.esi + 0x10;
            wr32(g + (uint32_t)(F - 8), C.eax); wr32(g + (uint32_t)(F - 12), 0x006028F2u);
            ev_call(c, sub_5fadd0, 0x5fadd0, F - 12); EV_TIMES();
        } else {                                                  /* 0x6028F7 / 0x60290C */
            const uint32_t slot = C.eax == 4 ? 0x20 : 0x24, ret = C.eax == 4 ? 0x0060290Au : 0x0060291Fu;
            wr32(g + (uint32_t)(F - 4), C.eax == 4 ? 0x006028FCu : 0x00602911u);
            ev_call(c, sub_423c10, 0x423c10, F - 4);
            C.ecx = rd32(g + (uint32_t)(C.eax + 8));
            if (C.ecx) {
                C.edx = rd32(g + C.ecx);
                C.eax = rd32(g + (uint32_t)(C.edx + slot));
                wr32(g + (uint32_t)(F - 4), ret);
                ev_call(c, 0, C.eax, F - 4);
            }
            EV_TIMES();
        }
    }
    /* 0x602932 */
    if ((int32_t)rd32(g + 0x01DB0FBCu) >= 0) {
        C.ecx = rd32(g + 0x01DB0FC8u); C.edx = rd32(g + 0x01DB0FD4u);
        C.ecx <<= 5;
        C.eax = rd32(g + (uint32_t)(C.ecx + C.edx + 0x18));
        if (rd32(g + (uint32_t)(C.eax + 8)) != 0) {
            C.eax = 1;
            if (rd32(g + 0x01DB0FD8u) != 1) {
                C.ecx = rd32(g + 0x01DEFB60u);
                if (g[C.ecx + 0x10] & 4) {
                    wr32(g + 0x01DB0FD8u, 1);
                    wr32(g + 0x01DB0F90u, fcopy(rd32(g + 0x008AF004u)));
                }
            }
        }
    }
    wr32(g + (uint32_t)(F - 4), 0x00602983u);
    ev_call(c, sub_602b80, 0x602b80, F - 4);
    /* epilogue, then the tail 0x602C60 with ESP = E */
    C.ebx = ebx0; C.ebp = ebp0; C.esi = esi0; C.edi = edi0;
    for (int k = 3; k >= 0; k--) ev_ramp(c, 0x01DB0F88u + (uint32_t)k, 0x01DB0F8Cu + (uint32_t)k, k == 0);
    ev_put_sw(c, 0);
    wr32(s + N_EAX, C.eax); wr32(s + N_ECX, C.ecx); wr32(s + N_EDX, C.edx);
    wr32(s + N_EBX, ebx0); wr32(s + N_EBP, ebp0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_misc_calls[3]);
    return memory;
#undef EV_TIMES
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x007827F0 / 0x00782840: one channel of the current motion sample (the context [0x25EFE54], set up by
 * 0x42C240): with idx = ctx->[1Ch], if the key list ctx->[0Ch][idx] is non-null, call the context's interpolator
 * ctx->[24h] (0x7827F0) / ctx->[2Ch] (0x782840) as cdecl (keys, ctx->[10h][idx], frame ctx->[14h] as float, out)
 * with EAX = ctx, ECX = the key count, EDX = the function, ESI = ctx->[10h]; then ++[0x25EFE54]->[1Ch] and EAX = 1.
 * Otherwise ++ctx->[1Ch], EAX = 0, ECX = the new index, EDX = 0. cdecl (out), plain `ret`; ESI restored; ECX/EDX
 * otherwise as the interpolator leaves them. The interpolator is called through __remill_function_call (as the
 * translated code does for this indirect call). */
static void *motion_channel(void *state, void *memory, uint32_t slot, uint32_t ret, uint32_t self) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), ctx = rd32(g + 0x025EFE54u);
    const uint32_t idx = rd32(g + (uint32_t)(ctx + 0x1C)), keys = rd32(g + (uint32_t)(rd32(g + (uint32_t)(ctx + 0x0C)) + 4 * idx));
    if (keys == 0) {
        wr32(g + (uint32_t)(ctx + 0x1C), idx + 1);
        wr32(s + N_EAX, 0); wr32(s + N_ECX, idx + 1); wr32(s + N_EDX, 0);
        wr32(s + N_ESP, E + 4);
        return memory;
    }
    const uint32_t esi0 = rd32(s + N_ESI), out = rd32(g + (uint32_t)(E + 4)), tab = rd32(g + (uint32_t)(ctx + 0x10)), fn = rd32(g + (uint32_t)(ctx + slot));
    const uint32_t cnt = rd32(g + (uint32_t)(tab + 4 * idx));
    wr32(g + (uint32_t)(E - 4), esi0); wr32(g + (uint32_t)(E - 8), out); wr32(g + (uint32_t)(E - 12), fcopy(rd32(g + (uint32_t)(ctx + 0x14))));
    wr32(g + (uint32_t)(E - 16), cnt); wr32(g + (uint32_t)(E - 20), keys); wr32(g + (uint32_t)(E - 24), ret);
    wr32(s + N_EAX, ctx); wr32(s + N_ECX, cnt); wr32(s + N_EDX, fn); wr32(s + N_ESI, tab); wr32(s + N_ESP, E - 24);
    __remill_function_call(state, fn, memory); MARK(self);
    const uint32_t c2 = rd32(g + 0x025EFE54u);
    wr32(g + (uint32_t)(c2 + 0x1C), rd32(g + (uint32_t)(c2 + 0x1C)) + 1);
    wr32(s + N_EAX, 1); wr32(s + N_ESI, esi0); wr32(s + N_ESP, E + 4);
    return memory;
}
void *sub_7827f0(void *state, uint32_t pc, void *memory) {
    (void)pc; MARK(0x7827f0u); NCOUNT(sa2v_native_misc_calls[4]);
    return motion_channel(state, memory, 0x24, 0x0078281Cu, 0x7827f0u);
}
void *sub_782840(void *state, uint32_t pc, void *memory) {
    (void)pc; MARK(0x782840u); NCOUNT(sa2v_native_misc_calls[5]);
    return motion_channel(state, memory, 0x2C, 0x0078286Cu, 0x782840u);
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x007816B0: sample a camera/object motion at a frame. In: EAX -> four output pointers {pos, target-ish
 * vector, roll (dword), angle (dword)}; EDI = the defaults (pos at +0, vector at +0Ch, dwords at +18h/+1Ch); cdecl
 * args (motion, frame float), plain `ret`. Sets up the sampling context 0x25EFE60 (guest 0x42C240, inlined here:
 * [0x25EFE54] = 0x25EFE60, fields from the motion header, interpolators from 0x174B294/0x174B2F8/0x174B304 by
 * the header's type bits), then by the flag word [0x25EFE80]: bit 0 -> pos via 0x7827F0 (else the default),
 * bits 1/2/4/5 skip a channel, bit 6 -> vector via 0x7827F0 then vector -= pos, else bit 3 -> vector via 0x7827F0,
 * else the default; bit 7 -> roll via 0x782840 (else default), bit 8 -> angle via 0x782840 (else default).
 * Out: the four outputs; EAX/ECX/EDX as the guest leaves them; EBX/ESI/EBP restored; ESP = E + 4; TOP unchanged.
 * Float copies quiet signalling NaNs (FLD/FSTP); the subtraction is rounded per the CW (r24 under PC24). */
void *sub_7816b0(void *state, uint32_t pc, void *memory) {
    MARK(0x7816b0u);
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), ptrs = rd32(s + N_EAX), edi = rd32(s + N_EDI);
    const uint32_t ebx0 = rd32(s + N_EBX), ebp0 = rd32(s + N_EBP), esi0 = rd32(s + N_ESI);
    const int p24 = pc24(s);
    const uint32_t p0 = rd32(g + ptrs), p1 = rd32(g + (uint32_t)(ptrs + 4)), p2 = rd32(g + (uint32_t)(ptrs + 8)), p3 = rd32(g + (uint32_t)(ptrs + 12));
    uint32_t motion = rd32(g + (uint32_t)(E + 4)), eax, ecx, edx, ebx = 0x025EFE60u;
    wr32(g + (uint32_t)(E - 0x10), ebx0); wr32(g + (uint32_t)(E - 0x14), ebp0); wr32(g + (uint32_t)(E - 0x18), esi0);
    wr32(g + (uint32_t)(E - 4), p2); wr32(g + (uint32_t)(E - 8), p3);
    wr32(g + (uint32_t)(E - 0x1C), fcopy(rd32(g + (uint32_t)(E + 8))));
    wr32(g + 0x025EFE54u, ebx);
    wr32(g + (uint32_t)(E - 0x20), 0x007816E5u);
    {   /* 0x42C240 */
        if (motion == 0) motion = 0x008AC7ECu;
        const uint32_t ctx = rd32(g + 0x025EFE54u);
        const uint32_t w = (uint32_t)(g[motion + 0x0A] | g[motion + 0x0B] << 8);
        wr32(g + (uint32_t)(E - 0x24), p1);                         /* its push esi */
        wr32(g + ctx, rd32(g + motion));
        wr32(g + (uint32_t)(ctx + 0x18), rd32(g + (uint32_t)(motion + 4)));
        wr32(g + (uint32_t)(ctx + 0x14), rd32(g + (uint32_t)(E - 0x1C)));       /* FLD/FSTP of the (already quieted) frame */
        wr32(g + (uint32_t)(ctx + 0x20), (uint32_t)(g[motion + 8] | g[motion + 9] << 8));
        const uint32_t sz = (w & 0xFFFFFF3Fu) * 4;
        wr32(g + (uint32_t)(ctx + 0x08), sz * 2);
        const uint32_t base = rd32(g + ctx);
        wr32(g + (uint32_t)(ctx + 0x0C), base);
        wr32(g + (uint32_t)(ctx + 0x10), base + sz);
        wr32(g + (uint32_t)(ctx + 0x04), sz);
        wr32(g + (uint32_t)(ctx + 0x1C), 0);
        const uint32_t k = (w >> 6) & 3;
        wr32(g + (uint32_t)(ctx + 0x24), rd32(g + (uint32_t)(4 * k + 0x0174B294u)));
        edx = rd32(g + (uint32_t)(4 * k + 0x0174B2F8u));
        wr32(g + (uint32_t)(ctx + 0x28), edx);
        ecx = rd32(g + 0x0174B304u);
        wr32(g + (uint32_t)(ctx + 0x2C), ecx);
    }
    const uint32_t flags = rd32(g + 0x025EFE80u);
    wr32(g + (uint32_t)(E - 0x0C), flags);
    wr32(s + N_EBX, ebx); wr32(s + N_EBP, p0); wr32(s + N_ESI, p1); wr32(s + N_EDI, edi);
#define MCALL(fn, arg, retaddr) (wr32(g + (uint32_t)(E - 0x1C), (arg)), wr32(g + (uint32_t)(E - 0x20), (retaddr)), wr32(s + N_EAX, eax), wr32(s + N_EBX, ebx), \
        wr32(s + N_ECX, ecx), wr32(s + N_EDX, edx), wr32(s + N_ESP, E - 0x20), fn(state, 0, memory), MARK(0x7816b0u), \
        ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), rd32(s + N_EAX))
    eax = flags;
    int have = 0;
    if (flags & 1) { have = MCALL(sub_7827f0, p0, 0x007816FBu) != 0; ebx = rd32(g + 0x025EFE54u); }
    eax = flags;
    if (!have) for (int k = 0; k < 3; k++) wr32(g + (uint32_t)(p0 + 4 * k), fcopy(rd32(g + (uint32_t)(edi + 4 * k))));
    if (flags & 2) wr32(g + (uint32_t)(ebx + 0x1C), rd32(g + (uint32_t)(ebx + 0x1C)) + 1);
    if (flags & 4) wr32(g + (uint32_t)(ebx + 0x1C), rd32(g + (uint32_t)(ebx + 0x1C)) + 1);
    int deflt = 1;
    if (flags & 0x40) {
        const uint32_t r = MCALL(sub_7827f0, p1, 0x00781735u);
        ebx = rd32(g + 0x025EFE54u); eax = flags;
        if (r) {
            deflt = 0;
            for (int k = 0; k < 3; k++) {
                const double d = (double)ldf(g + (uint32_t)(p1 + 4 * k)) - (double)ldf(g + (uint32_t)(p0 + 4 * k));
                stf(g + (uint32_t)(p1 + 4 * k), (float)(p24 ? r24(d) : d));
            }
        }
    } else if (flags & 8) {
        const uint32_t r = MCALL(sub_7827f0, p1, 0x00781768u);
        ebx = rd32(g + 0x025EFE54u); eax = flags;
        if (r) deflt = 0;
    }
    if (deflt) for (int k = 0; k < 3; k++) wr32(g + (uint32_t)(p1 + 4 * k), fcopy(rd32(g + (uint32_t)(edi + 0x0C + 4 * k))));
    if (flags & 0x10) wr32(g + (uint32_t)(ebx + 0x1C), rd32(g + (uint32_t)(ebx + 0x1C)) + 1);
    if (flags & 0x20) wr32(g + (uint32_t)(ebx + 0x1C), rd32(g + (uint32_t)(ebx + 0x1C)) + 1);
    wr32(s + N_EBX, ebx);
    if (flags & 0x80) {
        wr32(s + N_ESI, p2);
        if (MCALL(sub_782840, p2, 0x007817A6u) == 0) { eax = rd32(g + (uint32_t)(edi + 0x18)); wr32(g + p2, eax); }
        eax = flags;
    }
    if (flags & 0x100) {
        wr32(s + N_ESI, p3);
        eax = MCALL(sub_782840, p3, 0x007817C7u);
        if (eax == 0) { ecx = rd32(g + (uint32_t)(edi + 0x1C)); wr32(g + p3, ecx); }
    } else {
        edx = rd32(g + (uint32_t)(edi + 0x1C)); eax = p3; wr32(g + p3, edx);
    }
#undef MCALL
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_EBX, ebx0); wr32(s + N_EBP, ebp0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_misc_calls[6]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x008287C0: the CRT's _ftol2 (x in ST0, popped; plain `ret`). With [__sse2_available] (0x1D19BA4) set:
 * EAX = CVTTSD2SI(x) (0x80000000 for NaN / out of range), ECX/EDX unchanged. Otherwise the x87 path 0x8287F6:
 * FISTP m64 rounds x under the RC (r), then the result is corrected toward zero by the sign of the float
 * difference x - r, giving EDX:EAX = the 64-bit truncation (0x80000000:00000000 for out of range), ECX the
 * correction term (unchanged when r has a zero low half and a zero/sign-only high half). EBP restored, ESP = E + 4,
 * the x87 stack one shorter. FISTP rounding uses the runtime's sa2_df80_rint (the translated code's FIST helper). */
double sa2_df80_rint(double v);
void *sub_8287c0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x8287c0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), ebp = rd32(s + N_EBP);
    const double x = x87_pop(s);
    wr32(g + (uint32_t)(E - 4), ebp);
    if (rd32(g + 0x01D19BA4u) != 0) {
        const uint32_t a = (E - 0x0C) & ~7u;
        memcpy(g + a, &x, 8);
        wr32(s + N_EAX, (x > -2147483649.0 && x < 2147483648.0) ? (uint32_t)(int32_t)x : 0x80000000u);
        wr32(s + N_ESP, E + 4);
        NCOUNT(sa2v_native_misc_calls[7]);
        return memory;
    }
    const uint32_t A = (E - 4 - 0x20) & ~0xFu;
    const float f = (float)x;
    stf(g + (uint32_t)(A + 0x18), f);
    const double rr = sa2_df80_rint(x);
    const int64_t r = (rr >= -9223372036854775808.0 && rr < 9223372036854775808.0) ? (int64_t)rr : INT64_MIN;
    memcpy(g + (uint32_t)(A + 0x10), &r, 8);
    const double rd = (double)r;
    uint32_t eax = (uint32_t)r, edx, ecx = rd32(s + N_ECX);
    const uint32_t hi = (uint32_t)((uint64_t)r >> 32);
    { uint32_t fb; memcpy(&fb, &f, 4); edx = fb; }
    int done = 0;
    if (eax == 0) {
        edx = hi;
        if ((edx & 0x7FFFFFFFu) == 0) done = 1;          /* both values popped, EDX:EAX = r */
    }
    if (!done) {
        double diff = x - rd;
        if (pc24(s)) diff = r24(diff);
        const float d = (float)diff;
        stf(g + A, d);
        uint32_t db; memcpy(&db, &d, 4);
        if ((int32_t)edx < 0) {
            const uint32_t t = db ^ 0x80000000u;
            const uint32_t c1 = (uint32_t)(((uint64_t)t + 0x7FFFFFFFu) >> 32);
            ecx = t + 0x7FFFFFFFu;
            const uint64_t sum = (uint64_t)eax + c1;
            eax = (uint32_t)sum;
            edx = hi + (uint32_t)(sum >> 32);
        } else {
            const uint32_t c1 = (uint32_t)(((uint64_t)db + 0x7FFFFFFFu) >> 32);
            ecx = db + 0x7FFFFFFFu;
            const uint32_t b2 = eax < c1;
            eax -= c1;
            edx = hi - b2;
        }
    }
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_misc_calls[7]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00783990: the shape-morph driver (cdecl (model P, out**, flags); plain `ret`). [P] == 0: [out] = 0,
 * EAX = out. Else, from the motion context [0x1D19C5C]: by its flags (+20h) bit 4 the position key list and
 * count of channel ctx->[1Ch] (ctx->[0Ch], ctx->[10h]; the channel index advances), by bit 5 the normal ones;
 * with neither: [out] = [P], EAX = out, EDX = [P], ECX = 0. Otherwise 0x783A30 (native above) with EAX = [P] and
 * args (pos keys, pos count, normal keys, normal count, frame ctx->[14h], out, flags); EAX/ECX/EDX as it leaves
 * them. EBX/EBP/ESI/EDI restored, ESP = E + 4. */
void *sub_783990(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x783990u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), P = rd32(g + (uint32_t)(E + 4)), out = rd32(g + (uint32_t)(E + 8));
    const uint32_t ebx0 = rd32(s + N_EBX), ebp0 = rd32(s + N_EBP), esi0 = rd32(s + N_ESI), edi0 = rd32(s + N_EDI);
    wr32(g + (uint32_t)(E - 4), ebx0); wr32(g + (uint32_t)(E - 8), ebp0); wr32(g + (uint32_t)(E - 12), edi0);
    NCOUNT(sa2v_native_misc_calls[8]);
    if (rd32(g + P) == 0) {
        wr32(g + out, 0);
        wr32(s + N_EAX, out); wr32(s + N_ESP, E + 4);
        return memory;
    }
    const uint32_t ctx = rd32(g + 0x01D19C5Cu), fl = rd32(g + (uint32_t)(ctx + 0x20));
    uint32_t ebx = 0, edi = 0, esi = 0, ecx = 0;
    wr32(g + (uint32_t)(E - 16), esi0);
    if (fl & 0x10) {
        const uint32_t i = rd32(g + (uint32_t)(ctx + 0x1C));
        esi = rd32(g + (uint32_t)(rd32(g + (uint32_t)(ctx + 0x0C)) + 4 * i));
        if (esi) ebx = rd32(g + (uint32_t)(rd32(g + (uint32_t)(ctx + 0x10)) + 4 * i));
        wr32(g + (uint32_t)(ctx + 0x1C), i + 1);
    }
    if (fl & 0x20) {
        const uint32_t i = rd32(g + (uint32_t)(ctx + 0x1C));
        ecx = rd32(g + (uint32_t)(rd32(g + (uint32_t)(ctx + 0x0C)) + 4 * i));
        if (ecx) edi = rd32(g + (uint32_t)(rd32(g + (uint32_t)(ctx + 0x10)) + 4 * i));
        wr32(g + (uint32_t)(ctx + 0x1C), i + 1);
    }
    if (esi == 0 && ecx == 0) {
        const uint32_t v = rd32(g + P);
        wr32(g + out, v);
        wr32(s + N_EAX, out); wr32(s + N_ECX, 0); wr32(s + N_EDX, v); wr32(s + N_ESP, E + 4);
        return memory;
    }
    wr32(g + (uint32_t)(E - 0x14), rd32(g + (uint32_t)(E + 12))); wr32(g + (uint32_t)(E - 0x18), out);
    wr32(g + (uint32_t)(E - 0x1C), fcopy(rd32(g + (uint32_t)(ctx + 0x14)))); wr32(g + (uint32_t)(E - 0x20), edi); wr32(g + (uint32_t)(E - 0x24), ecx);
    wr32(g + (uint32_t)(E - 0x28), ebx); wr32(g + (uint32_t)(E - 0x2C), esi); wr32(g + (uint32_t)(E - 0x30), 0x00783A26u);
    wr32(s + N_EAX, rd32(g + P)); wr32(s + N_ECX, ecx); wr32(s + N_EDX, out); wr32(s + N_EBX, ebx);
    wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_EBP, P); wr32(s + N_ESP, E - 0x30);
    sub_783a30(state, 0x783a30, memory);
    MARK(0x783990u);
    wr32(s + N_EBX, ebx0); wr32(s + N_EBP, ebp0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0);
    wr32(s + N_ESP, E + 4);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x0042D650 / 0x0042E660: draw callbacks around guest 0x42D500 (cdecl (obj); plain `ret`). If
 * [0x25F02D8] & 100h and 0 < obj->[14h] (FLD 0 / FCOMP / FNSTSW AX), 0x42F640 (ESI = obj) is tried first: nonzero
 * -> return (0x42D650: EAX = -1; 0x42E660: EAX = 0). Otherwise 0x42E660 calls 0x42D340 first; both then call
 * 0x42D500(obj) and return EAX = 0. EAX's low half holds the FNSTSW image when the test runs (see ev_fnstsw);
 * 0x42E660 restores ECX (its push ecx / pop ecx), ESI restored; EDX as the callees leave it; ESP = E + 4. */
void *sub_42f640(void *, uint32_t, void *); void *sub_42d340(void *, uint32_t, void *);
void *sub_42d500(void *, uint32_t, void *);
static void *draw_cb(void *state, void *memory, uint32_t self, int prepare) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), ecx0 = rd32(s + N_ECX), esi0 = rd32(s + N_ESI);
    const uint32_t F = prepare ? E - 8 : E - 4;            /* ESP after the pushes */
    if (prepare) { wr32(g + (uint32_t)(E - 4), ecx0); wr32(g + (uint32_t)(E - 8), esi0); } else wr32(g + (uint32_t)(E - 4), esi0);
    const uint32_t obj = rd32(g + (uint32_t)(E + 4));
    uint32_t eax = rd32(s + N_EAX);
    if (rd32(g + 0x025F02D8u) & 0x100) {
        uint16_t sw; memcpy(&sw, s + N_SW, 2);
        const uint16_t cc = ev_cc(ldf(g + 0x008AF004u), ldf(g + (uint32_t)(obj + 0x14)));
        sw = (uint16_t)((sw & ~0x4500u) | cc);
        memcpy(s + N_SW, &sw, 2);
        eax = (eax & 0xFFFF0000u) | sw;
        if ((cc & 0x0500) == 0x0100) {                     /* 0 < obj->[14h] */
            wr32(g + (uint32_t)(F - 4), prepare ? 0x0042E687u : 0x0042D676u);
            wr32(s + N_EAX, eax); wr32(s + N_ESI, obj); wr32(s + N_ESP, F - 4);
            sub_42f640(state, 0x42f640, memory); MARK(self);
            if (rd32(s + N_EAX) != 0) {
                wr32(s + N_EAX, prepare ? 0 : 0xFFFFFFFFu);
                goto out;
            }
            eax = rd32(s + N_EAX);
        }
    }
    wr32(s + N_EAX, eax); wr32(s + N_ESI, obj);
    if (prepare) {
        wr32(g + (uint32_t)(F - 4), 0x0042E690u); wr32(s + N_ESP, F - 4);
        sub_42d340(state, 0x42d340, memory); MARK(self);
    }
    wr32(g + (uint32_t)(F - 4), obj); wr32(g + (uint32_t)(F - 8), prepare ? 0x0042E696u : 0x0042D685u); wr32(s + N_ESP, F - 8);
    sub_42d500(state, 0x42d500, memory); MARK(self);
    wr32(s + N_EAX, 0);
out:
    if (prepare) wr32(s + N_ECX, rd32(g + (uint32_t)(E - 4)));
    wr32(s + N_ESI, esi0); wr32(s + N_ESP, E + 4);
    return memory;
}
void *sub_42d650(void *state, uint32_t pc, void *memory) {
    (void)pc; MARK(0x42d650u); NCOUNT(sa2v_native_misc_calls[9]);
    return draw_cb(state, memory, 0x42d650u, 0);
}
void *sub_42e660(void *state, uint32_t pc, void *memory) {
    (void)pc; MARK(0x42e660u); NCOUNT(sa2v_native_misc_calls[10]);
    return draw_cb(state, memory, 0x42e660u, 1);
}

/* ===============================================================================================================
 * Sofdec (CRI movie) kernels: the intro movie's per-frame colour conversion (main thread) and IDCT (decoder thread).
 * =============================================================================================================== */
#if defined(SA2V_NEON_EMU)
#include "neon_emu.h"         /* host emulation of the NEON intrinsics used (generated by misc_native_diff.sh) */
#define SA2V_MISC_NEON 1
#elif defined(__ARM_NEON) && !defined(SA2V_MISC_NO_NEON)
#include <arm_neon.h>
#include "sa2v_neon_cmp.h"
#define SA2V_MISC_NEON 1
#endif

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00809420 "cft_sse_Ycc420plnToArgb8888UserTable" (the name it registers through 0x80A170, inlined here:
 * [0x922B08] = 0x87E1E4). cdecl (planes, dst, table, pitch, step), plain `ret`; called from 0x809EF9 with
 * pitch = dst->pitch and step = 2 * pitch. planes = {Y, U, V, Y pitch, U pitch, V pitch}; dst = {pixels, width,
 * height}; table = 3 x 256 entries of four int16 (Y at +0, U at +800h, V at +1000h). For each pair of rows and each
 * chroma sample j: C = Ut[U[j]] + Vt[V[j]] (word-wise, wrapping), then for the four luma samples of the 2x2 block
 * pixel = PACKUSWB((C + Yt[y]) >> 6 arithmetic) (four bytes, BGRA). Chroma width = width / 2 and row pairs =
 * height / 2 (C division); both loops are do-while (run at least once), exactly as the guest.
 * Memory: the pixels; the five argument slots [E+4..E+14h] are rewritten as the guest does (its locals), its frame
 * below ESP. Out: EAX = 0, ECX = the last chroma index + 8, EDX = 0FFh; EBX/ESI/EDI/EBP restored; ESP = E + 4.
 * MMX/x87 registers: EMMS leaves them undefined in our semantics (not modelled; MSVC callers cannot observe them).
 * Speed: on the Vita the four-word lanes run as NEON int16x4 (vadd_s16 = PADDW wrapping, vshr_n_s16 = PSRAW,
 * vqmovun_s16 = PACKUSWB); on the host the scalar path (w4_*) runs. The difftest checks both against the
 * translated code: the scalar path directly, and the NEON path compiled on the host with SA2V_NEON_EMU (a plain-C
 * model of exactly the intrinsics used, per the ARM definitions: wrapping add, arithmetic shift, signed->unsigned
 * saturating narrow). */
typedef struct { int16_t w[4]; } w4;
static inline w4 w4_ld(const u8 *p) { w4 r; memcpy(r.w, p, 8); return r; }
static inline w4 w4_add(w4 a, w4 b) { w4 r; for (int i = 0; i < 4; i++) r.w[i] = (int16_t)(uint16_t)((uint16_t)a.w[i] + (uint16_t)b.w[i]); return r; }
static inline uint32_t w4_px(w4 c, w4 y) {               /* PADDW, PSRAW 6, PACKUSWB, low dword */
    uint32_t px = 0;
    for (int i = 0; i < 4; i++) {
        const int16_t v = (int16_t)((int16_t)(uint16_t)((uint16_t)c.w[i] + (uint16_t)y.w[i]) >> 6);
        px |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << (8 * i);
    }
    return px;
}
#if defined(SA2V_MISC_NEON)
static inline uint32_t n_px(int16x4_t c, const u8 *ytab) {
    const int16x4_t v = vshr_n_s16(vadd_s16(c, vld1_s16((const int16_t *)ytab)), 6);
    return vget_lane_u32(vreinterpret_u32_u8(vqmovun_s16(vcombine_s16(v, v))), 0);
}
#endif
void *sub_809420(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x809420u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), B = E - 4;                 /* EBP */
    const uint32_t planes = rd32(g + (uint32_t)(E + 4)), dsts = rd32(g + (uint32_t)(E + 8)), tab = rd32(g + (uint32_t)(E + 12));
    const uint32_t pitch = rd32(g + (uint32_t)(E + 16)), step = rd32(g + (uint32_t)(E + 20));
    wr32(g + B, rd32(s + N_EBP));
    wr32(g + (uint32_t)(B - 0x28), rd32(s + N_EBX)); wr32(g + (uint32_t)(B - 0x2C), rd32(s + N_ESI)); wr32(g + (uint32_t)(B - 0x30), rd32(s + N_EDI));
    wr32(g + (uint32_t)(B - 0x34), 0x0087E1E4u); wr32(g + (uint32_t)(B - 0x38), 0x00809433u);
    wr32(g + 0x00922B08u, 0x0087E1E4u);                            /* 0x80A170 */
    const uint32_t ypitch = rd32(g + (uint32_t)(planes + 0x0C));
    uint32_t y0 = rd32(g + planes), y1 = y0 + ypitch, up = rd32(g + (uint32_t)(planes + 4)), vp = rd32(g + (uint32_t)(planes + 8));
    uint32_t d0 = rd32(g + dsts), d1 = d0 + pitch;
    const int32_t cw = (int32_t)rd32(g + (uint32_t)(dsts + 4)) / 2;
    uint32_t rows = (uint32_t)((int32_t)rd32(g + (uint32_t)(dsts + 8)) / 2);
    const uint32_t ustep = rd32(g + (uint32_t)(planes + 0x10)), vstep = rd32(g + (uint32_t)(planes + 0x14)), ystep = 2 * ypitch;
    wr32(g + (uint32_t)(B + 0x14), ystep); wr32(g + (uint32_t)(B + 0x0C), vstep); wr32(g + (uint32_t)(B + 0x08), ustep); wr32(g + (uint32_t)(B + 0x10), step);
    wr32(g + (uint32_t)(B - 0x24), tab); wr32(g + (uint32_t)(B - 0x20), (uint32_t)cw);
    const u8 *T = g + tab;
    uint32_t ecx;
    do {
        ecx = 0;
        do {
            u8 Y0[16], Y1[16], U[8], V[8];                          /* MOVQ loads at the top of the iteration */
            memcpy(Y0, g + (uint32_t)(y0 + 2 * ecx), 16); memcpy(Y1, g + (uint32_t)(y1 + 2 * ecx), 16);
            memcpy(U, g + (uint32_t)(up + ecx), 8); memcpy(V, g + (uint32_t)(vp + ecx), 8);
            u8 *o0 = g + (uint32_t)(d0 + 8 * ecx), *o1 = g + (uint32_t)(d1 + 8 * ecx);
            for (int k = 0; k < 8; k++) {
#if defined(SA2V_MISC_NEON)
                const int16x4_t c = vadd_s16(vld1_s16((const int16_t *)(T + 0x800 + 8 * U[k])), vld1_s16((const int16_t *)(T + 0x1000 + 8 * V[k])));
                wr32(o0 + 8 * k, n_px(c, T + 8 * Y0[2 * k]));
                wr32(o0 + 8 * k + 4, n_px(c, T + 8 * Y0[2 * k + 1]));
                wr32(o1 + 8 * k, n_px(c, T + 8 * Y1[2 * k]));
                wr32(o1 + 8 * k + 4, n_px(c, T + 8 * Y1[2 * k + 1]));
#else
                const w4 c = w4_add(w4_ld(T + 0x800 + 8 * U[k]), w4_ld(T + 0x1000 + 8 * V[k]));
                wr32(o0 + 8 * k, w4_px(c, w4_ld(T + 8 * Y0[2 * k])));
                wr32(o0 + 8 * k + 4, w4_px(c, w4_ld(T + 8 * Y0[2 * k + 1])));
                wr32(o1 + 8 * k, w4_px(c, w4_ld(T + 8 * Y1[2 * k])));
                wr32(o1 + 8 * k + 4, w4_px(c, w4_ld(T + 8 * Y1[2 * k + 1])));
#endif
            }
            ecx += 8;
        } while ((int32_t)ecx < cw);
        y0 += ystep; y1 += ystep; vp += vstep; up += ustep; d0 += step; d1 += step;
    } while (--rows != 0);
    wr32(g + (uint32_t)(B - 0x14), y0); wr32(g + (uint32_t)(B - 0x10), y1); wr32(g + (uint32_t)(B - 0x18), up); wr32(g + (uint32_t)(B - 0x0C), vp);
    wr32(g + (uint32_t)(B - 0x08), d0); wr32(g + (uint32_t)(B - 0x1C), d1); wr32(g + (uint32_t)(B - 0x04), 0);
    wr32(s + N_EAX, 0); wr32(s + N_ECX, ecx); wr32(s + N_EDX, 0xFF);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_misc_calls[11]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x0080D160: the movie decoder's float 8x8 IDCT (SSE, AAN; called from 0x80D4E0 per coded block). cdecl
 * (src, dst, tmp), plain `ret`. src: 64 floats in the decoder's blocked order (two 4-row halves, vector k of a half
 * at +10h*k); constants at [0x1908EB8] (+0, +10h, +30h, +40h, four floats each). Pass 1 writes tmp (8 rows of 8
 * floats, row-major), pass 2 rounds with CVTPS2PI (llvm.nearbyint under the current rounding mode; out of int32
 * range -> 80000000h, as the host translation gives) and PACKSSDW into dst (8x8 int16). Every arithmetic step is
 * the same single-precision IEEE operation as the SSE code, in the same order (bit-identical; on the Vita this is
 * VFP scalar code, like the translated code). Also writes its frame (stack cookie, a 16-byte temporary). Out: EAX
 * = [0x1908EB8], ECX = [0x917300] (the cookie, after __security_check_cookie 0x7A597F, inlined: it only compares),
 * EDX = tmp; EBX/ESI/EDI/EBP restored; ESP = E + 4. XMM0-7 (caller-saved) and the MMX registers (undefined after
 * EMMS) are not modelled. */
static inline void f_st(u8 *p, float f) { memcpy(p, &f, 4); }
typedef struct { float v[4]; } f4;
static inline f4 f4_ld(const u8 *p) { f4 r; memcpy(r.v, p, 16); return r; }
static inline f4 f4_add(f4 a, f4 b) { f4 r; for (int i = 0; i < 4; i++) r.v[i] = a.v[i] + b.v[i]; return r; }
static inline f4 f4_sub(f4 a, f4 b) { f4 r; for (int i = 0; i < 4; i++) r.v[i] = a.v[i] - b.v[i]; return r; }
static inline f4 f4_mul(f4 a, f4 b) { f4 r; for (int i = 0; i < 4; i++) r.v[i] = a.v[i] * b.v[i]; return r; }
/* the butterfly shared by both passes: x[k] are the eight input vectors, y[k] the outputs; t0 goes through the
 * 16-byte frame temporary at tmp16 */
static void idct_core(const f4 x[8], f4 y[8], const u8 *K, u8 *tmp16) {
    const f4 c0 = f4_ld(K), c1 = f4_ld(K + 0x10), c3 = f4_ld(K + 0x30), c4 = f4_ld(K + 0x40);
    f4 r0 = x[0], r2 = x[2], r4 = x[4], r6 = x[6], r1, r3, r5, r7, t;
    r1 = r2; r2 = f4_sub(r2, r6); r6 = f4_add(r6, r1);
    r2 = f4_mul(r2, c0);
    r1 = r0; r0 = f4_sub(r0, r4); r4 = f4_add(r4, r1);
    r2 = f4_sub(r2, r6);
    r1 = r4; r4 = f4_sub(r4, r6); r6 = f4_add(r6, r1);
    r1 = r0; r0 = f4_sub(r0, r2); r2 = f4_add(r2, r1);
    r1 = x[1]; r3 = x[3]; r5 = x[5]; r7 = x[7];
    memcpy(tmp16, r0.v, 16);
    t = r5; r5 = f4_sub(r5, r3); r3 = f4_add(r3, t);
    t = r1; r1 = f4_sub(r1, r7); r7 = f4_add(r7, t);
    t = r7; r7 = f4_sub(r7, r3); r3 = f4_add(r3, t);
    t = f4_sub(r5, r1);
    t = f4_mul(t, c4);
    r7 = f4_mul(r7, c0);
    r1 = f4_mul(r1, c3);
    r1 = f4_sub(r1, t);
    r1 = f4_sub(r1, r3);
    r7 = f4_sub(r7, r1);
    r5 = f4_mul(r5, c1);
    r5 = f4_sub(r5, t);
    r5 = f4_sub(r5, r7);
    t = r6; r6 = f4_sub(r6, r3); r3 = f4_add(r3, t);
    t = r2; r2 = f4_sub(r2, r1); r1 = f4_add(r1, t);
    t = r4; r4 = f4_sub(r4, r5); r5 = f4_add(r5, t);
    f4 t0; memcpy(t0.v, tmp16, 16);
    const f4 y5 = f4_sub(t0, r7);
    r7 = f4_add(r7, t0);
    y[0] = r3; y[1] = r1; y[2] = r7; y[3] = r5; y[4] = r4; y[5] = y5; y[6] = r2; y[7] = r6;
}
static inline int32_t cvtps2pi(float f) {
    const float r = __builtin_nearbyintf(f);
    return (r >= -2147483648.0f && r < 2147483648.0f) ? (int32_t)r : INT32_MIN;
}
static inline int16_t sat16(int32_t v) { return (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }
void *sub_80d160(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x80d160u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), B = E - 4;                 /* EBP */
    const uint32_t src = rd32(g + (uint32_t)(E + 4)), dst = rd32(g + (uint32_t)(E + 8)), tmp = rd32(g + (uint32_t)(E + 12));
    const uint32_t cookie = rd32(g + 0x00917300u), K = rd32(g + 0x01908EB8u), t16 = (B - 0x25) & ~15u;
    wr32(g + B, rd32(s + N_EBP));
    wr32(g + (uint32_t)(B - 4), cookie ^ B);
    wr32(g + (uint32_t)(B - 0x38), src); wr32(g + (uint32_t)(B - 0x44), dst); wr32(g + (uint32_t)(B - 0x48), tmp); wr32(g + (uint32_t)(B - 0x3C), t16); wr32(g + (uint32_t)(B - 0x40), K);
    wr32(g + (uint32_t)(B - 0x4C), rd32(s + N_EBX)); wr32(g + (uint32_t)(B - 0x50), rd32(s + N_ESI)); wr32(g + (uint32_t)(B - 0x54), rd32(s + N_EDI));
    f4 x[8], y[8];
    for (int h = 0; h < 2; h++) {                                  /* pass 1: tmp rows 4h..4h+3 */
        for (int k = 0; k < 8; k++) x[k] = f4_ld(g + (uint32_t)(src + 0x80 * h + 0x10 * k));
        idct_core(x, y, g + K, g + t16);
        u8 *o = g + (uint32_t)(tmp + 0x80 * h);
        for (int k = 0; k < 8; k++) for (int l = 0; l < 4; l++) f_st(o + 0x20 * l + 4 * k, y[k].v[l]);
    }
    for (int h = 0; h < 2; h++) {                                  /* pass 2: dst columns 4h..4h+3 */
        for (int k = 0; k < 8; k++) x[k] = f4_ld(g + (uint32_t)(tmp + 0x10 * h + 0x20 * k));
        idct_core(x, y, g + K, g + t16);
        u8 *o = g + (uint32_t)(dst + 8 * h);
        for (int k = 0; k < 8; k++) {
            int16_t w[4];
            for (int l = 0; l < 4; l++) w[l] = sat16(cvtps2pi(y[k].v[l]));
            memcpy(o + 0x10 * k, w, 8);
        }
    }
    wr32(g + (uint32_t)(B - 0x4C), 0x0080D4DAu);          /* __security_check_cookie is called after the pops (over saved EBX) */
    wr32(s + N_EAX, K); wr32(s + N_ECX, cookie); wr32(s + N_EDX, tmp);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_misc_calls[12]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x0044A220: a wave deformation of a vertex list (EAX = the wave object, ECX = output vertices; cdecl args
 * (input vertices, w float); plain `ret`). Phase: obj->[0Ch] += obj->[10h], ph = (obj->[8] + old [0Ch]) & FFFFh;
 * per vertex (stride 18h, count = (int16)obj->[2], a do-while on a 32-bit counter like the guest): x1 against 0
 * and against the wave's centre Y picks one of five cases; two of them take an angle by ftol(ratio * K5) (guest
 * 0x8287C0) and sample sin/cos with 0x42AAB0 / 0x42AC30 (results in ST0); out = {g*K7 + x0, h*K8, x2}.
 * Transcribed from the x86 by tracking the x87 stack by hand: no value stays on the x87 stack across a call (the
 * stack is empty at every sin/cos call and holds only the ftol argument there), so the native keeps them in C and
 * hands the callees an empty modelled stack with the guest's TOP. Every x87 operation is rounded per the CW (r24
 * under PC24), float stores round to float, FLD/FSTP copies quiet signalling NaNs; FCOM/FUCOM + FNSTSW put the
 * status-word image into AX as in 0x602200 (it reaches the callees and the final EAX).
 * Memory: the output vertices, obj->[0Ch], the input-pointer argument [E+4] (advanced by 18h per vertex, as the
 * guest does) and its frame. Out: EAX/ECX/EDX as the guest leaves them; EBX/ESI/EDI/EBP restored; ESP = E + 4;
 * TOP unchanged. Callees: 0x8287C0 (native), 0x42AAB0 (native in sa2v_native_ninja2.c), 0x42AC30 (translated). */
void *sub_42aab0(void *, uint32_t, void *); void *sub_42ac30(void *, uint32_t, void *);
#ifdef SA2V_MISC_COVERAGE
unsigned sa2v_misc_wave_cases[5];          /* difftest only: how often each of the five cases ran */
#define WV_CASE(k) (sa2v_misc_wave_cases[k]++)
#else
#define WV_CASE(k) ((void)0)
#endif
struct wv_ctx { u8 *s, *g; void *mem; int p24; uint32_t eax, ecx, edx, ebx, esi, edi, ebp, S; uint16_t swbase, swlast; unsigned top0; };
static inline double wv_r(const struct wv_ctx *c, double v) { return c->p24 ? r24(v) : v; }
static inline double wv_f(const u8 *g, uint32_t a) { return (double)ldf(g + a); }
static inline double wv_d(const u8 *g, uint32_t a) { double d; memcpy(&d, g + a, 8); return d; }
static inline void wv_st(u8 *g, uint32_t a, double v) { stf(g + a, (float)v); }
static inline void wv_fnstsw(struct wv_ctx *c, uint16_t cc, unsigned depth) {
    c->swlast = cc;
    c->eax = (c->eax & 0xFFFF0000u) | (uint16_t)(c->swbase | cc | (((c->top0 - depth) & 7u) << 11));
}
static void wv_sync(struct wv_ctx *c, uint32_t ret) {
    u8 *s = c->s;
    const uint16_t sw = (uint16_t)(c->swbase | c->swlast | ((c->top0 & 7u) << 11));
    memcpy(s + N_SW, &sw, 2);
    wr32(c->g + (uint32_t)(c->S - 4), ret);
    wr32(s + N_EAX, c->eax); wr32(s + N_ECX, c->ecx); wr32(s + N_EDX, c->edx); wr32(s + N_EBX, c->ebx);
    wr32(s + N_ESI, c->esi); wr32(s + N_EDI, c->edi); wr32(s + N_EBP, c->ebp); wr32(s + N_ESP, c->S - 4);
}
static void wv_back(struct wv_ctx *c) {
    u8 *s = c->s;
    c->eax = rd32(s + N_EAX); c->ecx = rd32(s + N_ECX); c->edx = rd32(s + N_EDX); c->ebx = rd32(s + N_EBX);
    c->esi = rd32(s + N_ESI); c->edi = rd32(s + N_EDI); c->ebp = rd32(s + N_EBP);
    MARK(0x44a220u);
}
/* a translated/native function returning in ST0, called with an empty x87 stack */
static double wv_st0(struct wv_ctx *c, void *(*fn)(void *, uint32_t, void *), uint32_t pc, uint32_t ret) {
    wv_sync(c, ret);
    fn(c->s, pc, c->mem);
    wv_back(c);
    const double v = x87_pop(c->s);
    uint16_t sw; memcpy(&sw, c->s + N_SW, 2);
    c->swbase = sw & (uint16_t)~0x7D00u; c->swlast = sw & 0x4500u;
    return v;
}
static uint32_t wv_ftol(struct wv_ctx *c, double x, uint32_t ret) {
    wv_sync(c, ret);
    x87_push(c->s, x);
    sub_8287c0(c->s, 0x8287c0, c->mem);
    wv_back(c);
    uint16_t sw; memcpy(&sw, c->s + N_SW, 2);
    c->swbase = sw & (uint16_t)~0x7D00u; c->swlast = sw & 0x4500u;
    return c->eax;
}
void *sub_44a220(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x44a220u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), B = E - 4, T = (B & ~7u) - 0x3C, S = T - 0x0C;
    struct wv_ctx C;
    struct wv_ctx *c = &C;
    C.s = s; C.g = g; C.mem = memory; C.p24 = pc24(s); C.S = S;
    C.eax = rd32(s + N_EAX); C.ecx = rd32(s + N_ECX); C.edx = rd32(s + N_EDX); C.ebx = rd32(s + N_EBX);
    C.esi = rd32(s + N_ESI); C.edi = rd32(s + N_EDI); C.ebp = B;
    { uint16_t sw; memcpy(&sw, s + N_SW, 2); C.top0 = (sw >> 11) & 7u; C.swbase = sw & (uint16_t)~0x7D00u; C.swlast = sw & 0x4500u; }
    const uint32_t ebx0 = C.ebx, esi0 = C.esi, edi0 = C.edi, ebp0 = rd32(s + N_EBP);
#define R(v) wv_r(c, (v))
    wr32(g + B, ebp0); wr32(g + (uint32_t)(T - 4), ebx0); wr32(g + (uint32_t)(T - 8), esi0); wr32(g + S, edi0);
    const uint32_t obj = C.eax;
    C.ebx = C.ecx;
    C.ecx = rd32(g + (uint32_t)(obj + 0x18));
    C.edx = rd32(g + (uint32_t)(C.ecx + 4));
    double a = R(wv_f(g, C.edx + 0x14) + wv_f(g, C.edx + 0x14));
    C.ecx = rd32(g + (uint32_t)(obj + 0x0C));
    C.edx = rd32(g + (uint32_t)(obj + 0x10));
    C.edi = rd32(g + (uint32_t)(obj + 0x08));
    wv_st(g, S + 0x34, a);
    C.edi = (C.edi + C.ecx) & 0xFFFF;
    C.edx += C.ecx;
    wr32(g + (uint32_t)(S + 0x38), C.edi);
    wr32(g + (uint32_t)(obj + 0x0C), C.edx);
    double ph;
    if ((int32_t)C.edi < 0x8000) ph = (double)(int32_t)C.edi;
    else { C.ecx = C.edi - 0x8000; wr32(g + (uint32_t)(S + 0x40), C.ecx); ph = (double)(int32_t)C.ecx; }
    a = wv_f(g, S + 0x34);
    C.eax = (uint32_t)(int32_t)(int16_t)(g[obj + 2] | g[obj + 3] << 8);
    wr32(g + (uint32_t)(S + 0x40), C.eax);
    wv_st(g, S + 0x18, R(R(ph * a) * wv_d(g, 0x00904E90u)));
    const double p0 = wv_f(g, S + 0x18);
    wv_st(g, S + 0x30, R(a - p0));
    const double w = wv_f(g, B + 0x0C), K2 = wv_d(g, 0x00905B28u), K3 = wv_d(g, 0x00904E98u);
    const double omw = R(1.0 - w);
    wv_st(g, S + 0x34, R(R(R(R(p0 * K2) * K3) * w) + R(p0 * omw)));     /* Y = p*K2*K3*w + p*(1-w) */
    {
        const double q = wv_f(g, S + 0x30);
        wv_st(g, S + 0x3C, R(R(w * R(R(q * K2) * K3)) + R(omw * q)));   /* V = q*K2*K3*w + q*(1-w) */
    }
    if (C.eax != 0) {
        double p = p0;
        const double K0 = wv_f(g, 0x008AF004u);
        for (;;) {
            const double Y = wv_f(g, S + 0x34), V = wv_f(g, S + 0x3C);
            C.eax = rd32(g + (uint32_t)(B + 8));
            wr32(g + (uint32_t)(S + 0x2C), fcopy(rd32(g + C.eax)));
            wr32(g + (uint32_t)(S + 0x20), fcopy(rd32(g + (uint32_t)(C.eax + 4))));
            C.eax += 0x18;
            wr32(g + (uint32_t)(B + 8), C.eax);
            wr32(g + (uint32_t)(S + 0x44), fcopy(rd32(g + (uint32_t)(C.eax - 0x10))));
            const double x1 = wv_f(g, S + 0x20), x0 = wv_f(g, S + 0x2C);
            wv_fnstsw(c, ev_cc(x1, K0), 6);                       /* FCOM ST(2): x1 vs the K0 constant */
            if ((C.eax & 0x0500) == 0x0100) {                     /* A: x1 < K0 */
                WV_CASE(0);
                wr32(g + (uint32_t)(S + 0x10), fcopy(rd32(g + 0x008AF004u)));         /* FST of the K0 on the stack */
                wv_st(g, S + 0x14, x1);
            } else {
                const double y0 = R(Y + 0.0);
                wv_fnstsw(c, ev_cc(y0, x1), 6);                   /* FCOMP: (Y + 0) vs x1 */
                if ((C.eax & 0x4100) == 0) {                      /* (Y + 0) > x1 */
                    wv_fnstsw(c, ev_cc(K0, Y), 4);                /* FUCOMP: K0 vs Y */
                    if ((C.eax & 0x4400) == 0x4000) {             /* C: K0 == Y */
                        WV_CASE(2);
                        wv_st(g, S + 0x14, x1);
                        wr32(g + (uint32_t)(S + 0x10), fcopy(rd32(g + 0x008AF004u)));
                    } else {                                      /* B */
                        WV_CASE(1);
                        const double r = R(R(x1 - 0.0) / Y);
                        const uint32_t e = wv_ftol(c, R(r * wv_d(g, 0x00905BF0u)), 0x0044A382u);
                        C.esi = e; C.ecx = C.esi;
                        const double s1 = wv_st0(c, sub_42aab0, 0x42aab0, 0x0044A38Bu);
                        C.ecx = C.esi;
                        wv_st(g, S + 0x10, R(R(R(s1 * w) * wv_f(g, S + 0x18)) * K3));
                        const double c1 = wv_st0(c, sub_42ac30, 0x42ac30, 0x0044A3A3u);
                        double t = R(c1 - wv_d(g, 0x00904DC0u));
                        C.esi = (uint32_t)((int32_t)(C.esi + 0x4000) >> 1);
                        C.ecx = C.esi;
                        t = R(R(t * wv_f(g, S + 0x18)) * K3);
                        wv_st(g, S + 0x14, R(0.0 - t));
                        const double s2 = wv_st0(c, sub_42aab0, 0x42aab0, 0x0044A3CAu);
                        C.ecx = C.esi;
                        wv_st(g, S + 0x20, s2);
                        const double c2 = wv_st0(c, sub_42ac30, 0x42ac30, 0x0044A3D5u);
                        wv_st(g, S + 0x1C, c2);
                        const double c2f = wv_f(g, S + 0x1C), x0f = wv_f(g, S + 0x2C);
                        const double X = R(R(c2f * x0f) + R(c2f * x0f));
                        double hn;
                        if ((int32_t)C.edi < 0x8000) {
                            hn = R(wv_f(g, S + 0x14) - R(wv_f(g, S + 0x20) * X));
                        } else {
                            wv_st(g, S + 0x10, -wv_f(g, S + 0x10));
                            hn = R(R(wv_f(g, S + 0x20) * X) + wv_f(g, S + 0x14));
                        }
                        wv_st(g, S + 0x14, hn);
                        wv_st(g, S + 0x10, R(wv_f(g, S + 0x10) - R(X * c2f)));
                    }
                } else {
                    wv_fnstsw(c, ev_cc(K0, V), 6);                /* FUCOMP: K0 vs V */
                    if ((C.eax & 0x4400) == 0x4000) {             /* E: K0 == V */
                        WV_CASE(4);
                        wv_st(g, S + 0x14, R(p + R(x1 - Y)));
                        wr32(g + (uint32_t)(S + 0x10), fcopy(rd32(g + 0x008AF004u)));
                    } else {                                      /* D */
                        WV_CASE(3);
                        const double r = R(R(R(x1 - Y) - 0.0) / V);
                        const uint32_t e = wv_ftol(c, R(r * wv_d(g, 0x00905BF0u)), 0x0044A4B5u);
                        C.esi = 0x10000u - e; C.ecx = C.esi;
                        const double s1 = wv_st0(c, sub_42aab0, 0x42aab0, 0x0044A4C3u);
                        C.ecx = C.esi;
                        wv_st(g, S + 0x10, R(R(R(s1 * w) * wv_f(g, S + 0x30)) * K3));
                        { const double pd = wv_f(g, S + 0x18); memcpy(g + (uint32_t)(S + 0x20), &pd, 8); }
                        const double c1 = wv_st0(c, sub_42ac30, 0x42ac30, 0x0044A4E3u);
                        double t = R(c1 - wv_d(g, 0x00904DC0u));
                        C.edi = (uint32_t)((int32_t)(0x4000u - C.esi) >> 1);
                        t = R(t * wv_f(g, S + 0x30));
                        C.ecx = C.edi;
                        t = R(t * K3);
                        wv_st(g, S + 0x14, R(R(wv_d(g, S + 0x20) - t) + wv_d(g, 0x00904E00u)));
                        const double s2 = wv_st0(c, sub_42aab0, 0x42aab0, 0x0044A511u);
                        C.ecx = C.edi;
                        wv_st(g, S + 0x20, s2);
                        const double c2 = wv_st0(c, sub_42ac30, 0x42ac30, 0x0044A51Cu);
                        wv_st(g, S + 0x1C, c2);
                        const double c2f = wv_f(g, S + 0x1C), x0f = wv_f(g, S + 0x2C);
                        const double X = R(R(c2f * x0f) + R(c2f * x0f));
                        double hn;
                        if ((int32_t)rd32(g + (uint32_t)(S + 0x38)) < 0x8000) {
                            hn = R(R(wv_f(g, S + 0x20) * X) + wv_f(g, S + 0x14));
                        } else {
                            wv_st(g, S + 0x10, -wv_f(g, S + 0x10));
                            hn = R(wv_f(g, S + 0x14) - R(wv_f(g, S + 0x20) * X));
                        }
                        C.edi = rd32(g + (uint32_t)(S + 0x38));
                        wv_st(g, S + 0x14, hn);
                        wv_st(g, S + 0x10, R(wv_f(g, S + 0x10) - R(X * c2f)));
                    }
                }
            }
            /* 0x44A43D */
            const uint32_t o = C.ebx + 0x18;
            C.ebx = o;
            const uint32_t n = rd32(g + (uint32_t)(S + 0x40)) - 1;
            wr32(g + (uint32_t)(S + 0x40), n);
            wv_st(g, o - 0x18, R(R(wv_f(g, S + 0x10) * wv_d(g, 0x00905230u)) + x0));
            wv_st(g, o - 0x14, R(wv_f(g, S + 0x14) * wv_d(g, 0x00905BE8u)));
            wr32(g + (uint32_t)(o - 0x10), fcopy(rd32(g + (uint32_t)(S + 0x44))));
            if (n == 0) break;
            p = wv_f(g, S + 0x18);
        }
    }
#undef R
    {
        const uint16_t sw = (uint16_t)(C.swbase | C.swlast | ((C.top0 & 7u) << 11));
        memcpy(s + N_SW, &sw, 2);
    }
    wr32(s + N_EAX, C.eax); wr32(s + N_ECX, C.ecx); wr32(s + N_EDX, C.edx);
    wr32(s + N_EBX, ebx0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0); wr32(s + N_EBP, ebp0);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_misc_calls[13]);
    return memory;
}

/* ===============================================================================================================
 * CRI sound renderer DSP (the sound thread). Precision as runtime/native/sa2v_native_cri.c: SA2V_CRI_EXACT gives the
 * x87's result bit for bit (the difftest builds it); the default may use plain float (and NEON) where noted. The
 * sound thread runs at PC53 (CW 27Fh); PC24 is handled too.
 * =============================================================================================================== */
static inline double sx_r(int p24, double v) { return p24 ? r24(v) : v; }

/* snd_fast (run.cfg snd_fast=1, host env SA2V_SND_FAST; default 0 = the code below unchanged, one load and a branch
 * per call): the CRI render's per-sample PC24 loops (resampler 0x8494D0, ADX decoder 0x853A30; the gain stage 0x84BDA0
 * in sa2v_native_snd.c) in plain single-precision arithmetic instead of r24() on doubles. For +, -, * of two float
 * values the float operation (rounded once, in the current rounding mode: the render runs at PC24 + chop, and the
 * host's mode follows the CW's RC) equals the translated code's 24-bit rounding of the exact double result unless the
 * float result overflows or underflows inexactly (the x87 keeps its wide exponent there): those raise the FP unit's
 * sticky flags, which are cleared before each loop and read after it; a raised flag re-runs that loop with the exact
 * r24 code from the unchanged inputs (the fast loop writes only the outputs, and is used only when they cannot overlap
 * anything the loop reads). Proven bit-identical at CW 0x27F / 0x7F / 0xC7F / 0xE7F (+ the other RCs) by
 * work/fps-helpers-20261028/voicefast/vf_diff.sh. Needs FZ = 0 (the Vita threads running lifted code clear FZ/DN). */
int sa2v_snd_fast;
#if defined(__arm__)
#define SF_FMASK 0x0Cu   /* FPSCR UFC (bit 3) / OFC (bit 2) */
static inline uint32_t sf_csr(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void sf_setcsr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
#else
#include <xmmintrin.h>
#define SF_FMASK 0x18u   /* MXCSR UE (bit 4) / OE (bit 3) */
static inline uint32_t sf_csr(void) { __asm__ volatile("" ::: "memory"); const uint32_t f = _mm_getcsr(); __asm__ volatile("" ::: "memory"); return f; }
static inline void sf_setcsr(uint32_t f) { __asm__ volatile("" ::: "memory"); _mm_setcsr(f); __asm__ volatile("" ::: "memory"); }
#endif
/* sf_begin: clear the two flags (returns the old CSR); sf_end: 1 if a flag was raised since, the old flags put back */
static inline uint32_t sf_begin(void) { const uint32_t c = sf_csr(); sf_setcsr(c & ~SF_FMASK); return c; }
static inline int sf_end(uint32_t c0) { const uint32_t c = sf_csr(); sf_setcsr(c | (c0 & SF_FMASK)); return (c & SF_FMASK) != 0; }
/* [a, a+na) and [b, b+nb) (guest addresses, no 32-bit wrap allowed) do not overlap */
static inline int sf_apart(uint32_t a, uint64_t na, uint32_t b, uint64_t nb) {
    return (uint64_t)a + na <= (uint64_t)b || (uint64_t)b + nb <= (uint64_t)a;
}
#ifndef SF_MUTANT_NOFALLBACK
#define SF_MUTANT_NOFALLBACK 0   /* difftest self-check only: 1 = ignore the flags (must fail on the tiny-value cases) */
#endif
uint32_t sa2v_snd_fast_stat[8];  /* host statistics: [0] resampler fast loops, [1] redone, [2] not eligible; [3..5] ADX */
#if !defined(__arm__)
#include <stdlib.h>
__attribute__((constructor)) static void sf_env(void) { const char *e = getenv("SA2V_SND_FAST"); if (e) sa2v_snd_fast = atoi(e); }
#endif

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x008418B0: mix-accumulate, cdecl (dst, src, n, gain), plain `ret`. n == 0: EAX = 0. Otherwise for each of
 * 8 * ceil(n / 8) elements, in order: dst[i] = (float)((double)(src[i] * gain) + dst[i]) (each step rounded per the
 * CW); EAX = dst + 32 * blocks, ECX = src + 32 * blocks, EDX = 0. The x87 slots it used are freed (not modelled).
 * Default build: float arithmetic (src*gain rounded to float, then the sum), NEON when dst and src are the same
 * buffer or disjoint (NEON flushes denormals; inaudible). SA2V_CRI_EXACT: bit-identical. */
void *sub_8418b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x8418b0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), n = rd32(g + (uint32_t)(E + 12));
    wr32(s + N_ESP, E + 4);
    if (n == 0) { wr32(s + N_EAX, 0); return memory; }
    const uint32_t dst = rd32(g + (uint32_t)(E + 4)), src = rd32(g + (uint32_t)(E + 8)), blocks = ((n - 1) >> 3) + 1, cnt = 8 * blocks;
    const float gain = ldf(g + (uint32_t)(E + 16));
    u8 *d = g + dst; const u8 *sp = g + src;
#ifdef SA2V_CRI_EXACT
    const int p24 = pc24(s);
    for (uint32_t i = 0; i < cnt; i++) {
        const double x = sx_r(p24, (double)ldf(sp + 4 * i) * (double)gain);
        stf(d + 4 * i, (float)sx_r(p24, x + (double)ldf(d + 4 * i)));
    }
#else
    uint32_t i = 0;
#if defined(SA2V_MISC_NEON) && !defined(SA2V_NEON_EMU)
    if (dst == src || dst + 4 * cnt <= src || src + 4 * cnt <= dst) {
        const float32x4_t gv = vdupq_n_f32(gain);
        for (; i + 4 <= cnt; i += 4)
            vst1q_f32((float *)(d + 4 * i), vaddq_f32(vmulq_f32(vld1q_f32((const float *)(sp + 4 * i)), gv), vld1q_f32((const float *)(d + 4 * i))));
    }
#endif
    for (; i < cnt; i++) stf(d + 4 * i, ldf(sp + 4 * i) * gain + ldf(d + 4 * i));
#endif
    wr32(s + N_EAX, dst + 32 * blocks); wr32(s + N_ECX, src + 32 * blocks); wr32(s + N_EDX, 0);
    NCOUNT(sa2v_native_misc_calls[14]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00832DA0: add, cdecl (dst, src, n), plain `ret`: for 8 * ceil(n / 8) elements in order dst[i] = dst[i] +
 * src[i]. The x87 sum of two floats rounded to float (via PC53/PC24) is the correctly rounded float sum, so plain
 * float addition is bit-identical (VFP; NEON only in the default build, same-or-disjoint buffers, flushes
 * denormals). Registers as 0x8418B0. */
void *sub_832da0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x832da0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), n = rd32(g + (uint32_t)(E + 12));
    wr32(s + N_ESP, E + 4);
    if (n == 0) { wr32(s + N_EAX, 0); return memory; }
    const uint32_t dst = rd32(g + (uint32_t)(E + 4)), src = rd32(g + (uint32_t)(E + 8)), blocks = ((n - 1) >> 3) + 1, cnt = 8 * blocks;
    u8 *d = g + dst; const u8 *sp = g + src;
    uint32_t i = 0;
#if defined(SA2V_MISC_NEON) && !defined(SA2V_NEON_EMU) && !defined(SA2V_CRI_EXACT)
    if (dst == src || dst + 4 * cnt <= src || src + 4 * cnt <= dst)
        for (; i + 4 <= cnt; i += 4)
            vst1q_f32((float *)(d + 4 * i), vaddq_f32(vld1q_f32((const float *)(d + 4 * i)), vld1q_f32((const float *)(sp + 4 * i))));
#endif
    for (; i < cnt; i++) stf(d + 4 * i, ldf(d + 4 * i) + ldf(sp + 4 * i));
    wr32(s + N_EAX, dst + 32 * blocks); wr32(s + N_ECX, src + 32 * blocks); wr32(s + N_EDX, 0);
    NCOUNT(sa2v_native_misc_calls[15]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00833E00: the reverb send loop (thiscall: ECX = the reverb unit r, arg = the channel-buffer set B; `ret 4`).
 * First the unit's input hook ([[r+8]] if non-null: its first virtual, thiscall (B)). Then, if r->[80Ch]: with the
 * buffers b0..b3 of B (0 where B->[40h] has fewer channels) and n = B->[48h] (0 with fewer than 4 channels), for
 * i < n: the reverb network 0x843460 (stdcall (r, in, &b0[i], &b1[i], &b2[i], &b3[i]), ECX = r) with in = b0[i], or
 * 0.0 when B->[50h] is 0 (silent input); then B->[50h..53h] = 1 and B->[44h] = 4. Out: EAX/ECX/EDX as the last call
 * leaves them (or as the loop set-up left them); EBX/EBP/ESI/EDI restored; ESP = E + 8. The network is called with
 * the guest's exact stack frame and registers (it is native too, sa2v_native_cri.c). */
void *sub_843460(void *, uint32_t, void *);
#ifndef SA2V_CRI_EXACT
void sa2v_cri_reverb_block(u8 *g, uint32_t r, uint32_t b0, uint32_t b1, uint32_t b2, uint32_t b3, uint32_t n, int silent,
                           float *last_w1, float *last_d);
#endif
void *sub_833e00(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x833e00u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), r = rd32(s + N_ECX), B = rd32(g + (uint32_t)(E + 4));
    const uint32_t ebx0 = rd32(s + N_EBX), edi0 = rd32(s + N_EDI), esi0 = rd32(s + N_ESI), ebp0 = rd32(s + N_EBP);
    int n_done_block = 0;
    (void)n_done_block;
    wr32(g + (uint32_t)(E - 0x0C), ebx0); wr32(g + (uint32_t)(E - 0x10), edi0);
    uint32_t eax = rd32(g + (uint32_t)(r + 8)), ecx = rd32(g + eax), edx = rd32(s + N_EDX);
    if (ecx) {
        wr32(g + (uint32_t)(E - 0x14), B); wr32(g + (uint32_t)(E - 0x18), 0x00833E1Bu);
        wr32(s + N_EAX, rd32(g + ecx)); wr32(s + N_ECX, ecx); wr32(s + N_EDX, rd32(g + (uint32_t)(rd32(g + ecx))));
        wr32(s + N_EBX, B); wr32(s + N_EDI, r); wr32(s + N_ESP, E - 0x18);
        __remill_function_call(state, rd32(g + (uint32_t)(rd32(g + ecx))), memory);
        MARK(0x833e00u);
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX);
    }
    const uint32_t F = rd32(s + N_ESP) - 0;     /* ESP after the hook: E - 10h (it is stdcall) */
    (void)F;
    if (rd32(g + (uint32_t)(r + 0x80C)) != 0) {
        const uint32_t nch = rd32(g + (uint32_t)(B + 0x40));
        uint32_t b0 = nch > 0 ? rd32(g + B) : 0, b1 = nch > 1 ? rd32(g + (uint32_t)(B + 4)) : 0, b2 = nch > 2 ? rd32(g + (uint32_t)(B + 8)) : 0;
        uint32_t b3 = 0, n = 0;
        if (nch > 3) { n = rd32(g + (uint32_t)(B + 0x48)); b3 = rd32(g + (uint32_t)(B + 0x0C)); }
        wr32(g + (uint32_t)(E - 0x14), ebp0); wr32(g + (uint32_t)(E - 0x18), esi0);
        eax = b0; edx = b1; ecx = n;
        if (n != 0) {
            const int silent = g[B + 0x50] == 0;
            const uint32_t ebx = b1 - b2, ebp = b3 - b2;
            wr32(g + (uint32_t)(E - 0x08), b0 - b2);
#ifndef SA2V_CRI_EXACT
            /* float default: the whole block at once (sa2v_native_cri.c), then the frame, registers and argument
             * temporaries the last 0x843460 call leaves (that function's float version gives the same memory) */
            {
                const uint32_t i = n - 1, esi = b2 + 4 * i;
                float w1, dl;
                sa2v_cri_reverb_block(g, r, b0, b1, b2, b3, n, silent, &w1, &dl);
                MARK(0x833e00u);
                wr32(g + (uint32_t)(E - 0x04), 1);
                wr32(g + (uint32_t)(E - 0x1C), esi + ebp); wr32(g + (uint32_t)(E - 0x20), esi); wr32(g + (uint32_t)(E - 0x24), ebx + esi);
                wr32(g + (uint32_t)(E - 0x28), b0 + 4 * i); wr32(g + (uint32_t)(E - 0x34), silent ? 0x00833E9Eu : 0x00833EDFu);
                stf(g + (uint32_t)(E - 0x30), w1); stf(g + (uint32_t)(E - 0x2C), dl);
                wr32(s + N_EAX, b3 + 4 * i); wr32(s + N_ECX, b1 + 4 * i); wr32(s + N_EDX, b2 + 4 * i);
                n_done_block = 1;
            }
            if (!n_done_block)
#endif
            for (uint32_t i = 0; i < n; i++) {
                const uint32_t esi = b2 + 4 * i;
                wr32(g + (uint32_t)(E - 0x04), n - i);
                const uint32_t in = silent ? 0 : fcopy(rd32(g + (uint32_t)(b0 + 4 * i)));
                wr32(g + (uint32_t)(E - 0x1C), esi + ebp); wr32(g + (uint32_t)(E - 0x20), esi); wr32(g + (uint32_t)(E - 0x24), ebx + esi);
                wr32(g + (uint32_t)(E - 0x28), b0 + 4 * i); wr32(g + (uint32_t)(E - 0x2C), in); wr32(g + (uint32_t)(E - 0x30), r);
                wr32(g + (uint32_t)(E - 0x34), silent ? 0x00833E9Eu : 0x00833EDFu);
                wr32(s + N_EAX, b0 + 4 * i); wr32(s + N_ECX, r); wr32(s + N_EDX, ebx + esi); wr32(s + N_EBX, ebx);
                wr32(s + N_ESI, esi); wr32(s + N_EDI, r); wr32(s + N_EBP, ebp); wr32(s + N_ESP, E - 0x34);
                sub_843460(state, 0x843460, memory);
                MARK(0x833e00u);
            }
            wr32(g + (uint32_t)(E - 0x04), 0);
            eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX);
        }
        g[B + 0x50] = 1; g[B + 0x51] = 1; g[B + 0x52] = 1; g[B + 0x53] = 1;
        wr32(g + (uint32_t)(B + 0x44), 4);
    }
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_EBX, ebx0); wr32(s + N_EDI, edi0); wr32(s + N_ESI, esi0); wr32(s + N_EBP, ebp0);
    wr32(s + N_ESP, E + 8);
    NCOUNT(sa2v_native_misc_calls[16]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00832970: a feedback delay (echo) on channel 0 (thiscall: ECX = the unit u, arg = the channel-buffer set
 * B; `ret 4`). The unit's input hook first (as 0x833E00). If u->[48h]: n = B->[48h], b = B->[0] (0 and 0 without
 * channels); per sample, in order: d = ring[(w - delay + 1) & mask] (ring u->[20h], delay [28h], w [2Ch], mask
 * [30h]); w = (w + 1) & mask, stored; ring[w] = (float)(d * u->[38h] + x) with x = b[i], or 0 when B->[44h] is 0
 * or B->[50h] is 0 (each step rounded per the CW); b[i] = d. Then B->[50h] = 1, B->[44h] = 1. Out: EAX/ECX/EDX
 * exactly as the guest's unrolled-by-4 loop and its tail leave them; EBX/EBP/ESI/EDI restored; ESP = E + 8. */
void *sub_832970(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x832970u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), u = rd32(s + N_ECX), B = rd32(g + (uint32_t)(E + 4));
    const uint32_t ebx0 = rd32(s + N_EBX), edi0 = rd32(s + N_EDI), esi0 = rd32(s + N_ESI), ebp0 = rd32(s + N_EBP);
    const int p24 = pc24(s);
    const uint32_t F = E - 0x10;                    /* after sub esp,10h; push esi; push edi: ESP = F - 8 */
    wr32(g + (uint32_t)(F - 4), esi0); wr32(g + (uint32_t)(F - 8), edi0);
    uint32_t eax = rd32(g + (uint32_t)(u + 8)), ecx = rd32(g + eax), edx = rd32(s + N_EDX);
    if (ecx) {
        wr32(g + (uint32_t)(F - 0x0C), B); wr32(g + (uint32_t)(F - 0x10), 0x0083298Bu);
        wr32(s + N_EAX, rd32(g + ecx)); wr32(s + N_ECX, ecx); wr32(s + N_EDX, rd32(g + (uint32_t)(rd32(g + ecx))));
        wr32(s + N_ESI, u); wr32(s + N_EDI, B); wr32(s + N_ESP, F - 0x10);
        __remill_function_call(state, rd32(g + (uint32_t)(rd32(g + ecx))), memory);
        MARK(0x832970u);
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX);
    }
    if (rd32(g + (uint32_t)(u + 0x48)) != 0) {
        const uint32_t S = F - 0x10;                /* ESP after push ebx, push ebp */
        wr32(g + (uint32_t)(F - 0x0C), ebx0); wr32(g + (uint32_t)(F - 0x10), ebp0);
        uint32_t n = 0, buf = 0;
        if (rd32(g + (uint32_t)(B + 0x40)) != 0) { n = rd32(g + (uint32_t)(B + 0x48)); buf = rd32(g + B); }
        wr32(g + (uint32_t)(S + 0x1C), buf); wr32(g + (uint32_t)(S + 0x18), n);
        edx = buf;
        const int live = rd32(g + (uint32_t)(B + 0x44)) != 0 && g[B + 0x50] != 0;
#define ECHO_STEP(xaddr) do {                                                                            \
            const uint32_t w = rd32(g + (uint32_t)(u + 0x2C)), mask = rd32(g + (uint32_t)(u + 0x30)), ring = rd32(g + (uint32_t)(u + 0x20));   \
            const uint32_t ri = (w - rd32(g + (uint32_t)(u + 0x28)) + 1) & mask, wi = (w + 1) & mask;                  \
            const uint32_t dbits = fcopy(rd32(g + (uint32_t)(ring + 4 * ri)));                                       \
            wr32(g + (uint32_t)(S + 0x10), dbits);                                                                   \
            const double dd = (double)u2f(dbits);                                                        \
            double y;                                                                                    \
            if (live) y = sx_r(p24, sx_r(p24, dd * (double)ldf(g + (uint32_t)(u + 0x38))) + (double)ldf(g + (uint32_t)((xaddr)))); \
            else y = sx_r(p24, sx_r(p24, (double)ldf(g + (uint32_t)(u + 0x38)) * dd) + 0.0);                          \
            wr32(g + (uint32_t)(u + 0x2C), wi);                                                                      \
            if (live) { stf(g + (uint32_t)(S + 0x10), (float)y); wr32(g + (uint32_t)(ring + 4 * wi), rd32(g + (uint32_t)(S + 0x10))); }        \
            else stf(g + (uint32_t)(ring + 4 * wi), (float)y);                                                       \
            wr32(g + (uint32_t)((xaddr)), dbits);                                                                    \
            last_w = wi; last_mask = mask; last_ring = ring; last_ri = ri;                               \
        } while (0)
        uint32_t last_w = 0, last_mask = 0, last_ring = 0, last_ri = 0;
        uint32_t i = 0;
        ecx = 0;
        if ((int32_t)n >= 4) {                      /* the loop unrolled by 4: EAX walks the buffer */
            const uint32_t blocks = ((n - 4) >> 2) + 1;
            wr32(g + (uint32_t)(S + 0x14), 4 * blocks);
            eax = buf + 8;
            for (uint32_t k = 0; k < blocks; k++) {
                for (int j = 0; j < 4; j++, i++) ECHO_STEP(buf + 4 * i);
                eax += 0x10;
            }
            ecx = 4 * blocks;                       /* reloaded from [esp+14h]; EDX = buf again */
        }
        while (ecx < n) {                           /* the tail: EAX = the new write index */
            ECHO_STEP(buf + 4 * ecx);
            eax = last_w;
            ecx++;
        }
        (void)last_mask; (void)last_ring; (void)last_ri;
#undef ECHO_STEP
        g[B + 0x50] = 1;
        wr32(g + (uint32_t)(B + 0x44), 1);
    }
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_EBX, ebx0); wr32(s + N_EDI, edi0); wr32(s + N_ESI, esi0); wr32(s + N_EBP, ebp0);
    wr32(s + N_ESP, E + 8);
    NCOUNT(sa2v_native_misc_calls[17]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00853A30: CRI ADX-style decoder (4-bit ADPCM with a scrambled scale; cdecl, plain `ret`). Arguments by
 * stack slot: [E+4] state S (byte nch; word key [2] advanced as an LCG: key = (key * [4] + [6]) & 7FFFh; int16
 * predictor coefficients [8], [0Ah] (times 2^-12); per-channel history at S+2Ch/S+30h, stride 8), [E+8] samples
 * wanted, [E+0Ch] input bytes, [E+10h] input size, [E+14h] -> bytes consumed, [E+18h] channel count expected,
 * [E+1Ch] the channels' output pointers, [E+20h] output capacity. frames = min(size / (18 nch), cap / 32,
 * (wanted + 31) / 32); per frame and channel an 18-byte block: big-endian header h (bit 15 set: end of stream,
 * stop), scale = (((key ^ h) & 1FFFh) + 1) * 2^-15, then 32 samples from the 16 data bytes, high nibble first:
 * y = (p1*c1 + p2*c2) + T[n]*scale (each step rounded per the CW, y rounded to float; T at 0x89A7D0), written to
 * the channel's output at +80h*frame; afterwards history = (y31 + K, y30 + K), K = [0x89A810] (anti-denormal).
 * Channel-count mismatch: the CRI error reporter 0x85210D, EAX = 0 (translated call). Out: [E+14h] = 18 nch
 * frames-done, EAX = 32 * frames-done, ECX = frames-done, EDX = 18 nch frames-done; the argument slots it reuses
 * ([E+4] frames, [E+18h] output offset) and its frame as the guest leaves them; EBX/ESI/EDI/EBP restored; TOP
 * unchanged. The arithmetic is the guest's in its order (bit-identical; sequential, so no NEON). */
void *sub_85210d(void *, uint32_t, void *);
void *sub_853a30(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x853a30u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), S = rd32(g + (uint32_t)(E + 4));
    const int p24 = pc24(s);
    const uint32_t edi0 = rd32(s + N_EDI), esi0 = rd32(s + N_ESI), ebx0 = rd32(s + N_EBX), ebp0 = rd32(s + N_EBP);
    wr32(g + (uint32_t)(E - 0x10), edi0);
    const uint32_t nch = g[S], want = rd32(g + (uint32_t)(E + 0x18));
    if (want != nch) {                                   /* 0x853A43: report, return 0 */
        wr32(g + (uint32_t)(E - 0x14), S); wr32(g + (uint32_t)(E - 0x18), nch); wr32(g + (uint32_t)(E - 0x1C), want);
        wr32(g + (uint32_t)(E - 0x20), 0x0089A818u); wr32(g + (uint32_t)(E - 0x24), 0); wr32(g + (uint32_t)(E - 0x28), 0x00853A52u);
        wr32(s + N_EAX, nch); wr32(s + N_ECX, want); wr32(s + N_EDI, S); wr32(s + N_ESP, E - 0x28);
        sub_85210d(state, 0x85210d, memory);
        MARK(0x853a30u);
        wr32(s + N_EAX, 0); wr32(s + N_EDI, edi0); wr32(s + N_ESP, E + 4);
        return memory;
    }
    uint32_t frames = rd32(g + (uint32_t)(E + 0x10)) / (18 * nch);   /* (a division by zero would trap in the guest too) */
    wr32(g + (uint32_t)(E + 4), frames);
    if (frames >= (rd32(g + (uint32_t)(E + 0x20)) >> 5)) { frames = rd32(g + (uint32_t)(E + 0x20)) >> 5; wr32(g + (uint32_t)(E + 4), frames); }
    if (frames >= ((rd32(g + (uint32_t)(E + 8)) + 0x1F) >> 5)) { frames = (rd32(g + (uint32_t)(E + 8)) + 0x1F) >> 5; wr32(g + (uint32_t)(E + 4), frames); }
    const int16_t k8 = (int16_t)(g[S + 8] | g[S + 9] << 8), k10 = (int16_t)(g[S + 10] | g[S + 11] << 8);
    wr32(g + (uint32_t)(E + 0x18), (uint32_t)(int32_t)k8);
    const double kc = wv_d(g, 0x00906280u);
    const float c1 = (float)sx_r(p24, (double)k8 * kc);
    stf(g + (uint32_t)(E - 8), c1);
    wr32(g + (uint32_t)(E + 0x18), (uint32_t)(int32_t)k10);
    const float c2 = (float)sx_r(p24, (double)k10 * kc);
    stf(g + (uint32_t)(E - 4), c2);
    wr32(g + (uint32_t)(E - 0x0C), 0);
    uint32_t done = 0;
    if (frames != 0) {
        const double K = wv_d(g, 0x0089A810u), ks = wv_d(g, 0x00904E90u);
        const u8 *T = g + 0x0089A7D0u;
        uint32_t in = rd32(g + (uint32_t)(E + 0x0C));
        wr32(g + (uint32_t)(E - 0x14), esi0); wr32(g + (uint32_t)(E - 0x18), ebx0); wr32(g + (uint32_t)(E - 0x1C), ebp0);
        wr32(g + (uint32_t)(E + 0x18), 0);
        int stop = 0;
        for (done = 0; done < frames; done++) {
            const uint32_t n = g[S];
            for (uint32_t ch = 0; ch < n; ch++) {
                const uint32_t hdr = (uint32_t)g[in] << 8 | g[in + 1];
                if (hdr & 0x8000) { stop = 1; break; }
                const uint32_t key = (uint32_t)(g[S + 2] | g[S + 3] << 8);
                const int32_t sc_i = (int16_t)(uint16_t)(((key ^ hdr) & 0x1FFF) + 1);
                wr32(g + (uint32_t)(E - 4), (uint32_t)sc_i);
                const float sc = (float)sx_r(p24, (double)sc_i * ks);
                stf(g + (uint32_t)(E - 8), sc);
                {
                    const uint16_t m = (uint16_t)(g[S + 4] | g[S + 5] << 8), a = (uint16_t)(g[S + 6] | g[S + 7] << 8);
                    const uint16_t nk = (uint16_t)(((uint16_t)(m * (uint16_t)key) + a) & 0x7FFF);
                    g[S + 2] = (uint8_t)nk; g[S + 3] = (uint8_t)(nk >> 8);
                }
                const uint32_t hist = S + 0x30 + 8 * ch;
                u8 *o = g + (uint32_t)(rd32(g + (uint32_t)(rd32(g + (uint32_t)(E + 0x1C)) + 4 * ch)) + rd32(g + (uint32_t)(E + 0x18)));
                wr32(g + (uint32_t)(E - 4), rd32(g + (uint32_t)(hist - 4)));          /* the prev1 copy through the temporary */
                float p1 = ldf(g + (uint32_t)(hist - 4)), p2 = ldf(g + hist);
                const u8 *d = g + (uint32_t)(in + 2);
                /* snd_fast: the 32 samples in float (the temporary [E-4] written once: its last value is y31), when
                 * the outputs cannot overlap the data bytes, the table T or [E-4] */
                const uint32_t oa = (uint32_t)(o - g);
                if (sa2v_snd_fast && p24 && (uint64_t)oa + 0x80 <= 0x100000000ull && sf_apart(oa, 0x80, in + 2, 16) &&
                    sf_apart(oa, 0x80, 0x0089A7D0u, 0x40) && sf_apart(oa, 0x80, E - 4, 4)) {
                    const uint32_t csr = sf_begin();
                    float a = ldf(g + (uint32_t)(hist - 4)), b = ldf(g + hist);
                    for (int k = 0; k < 32; k++) {
                        const uint8_t bb = d[k >> 1];
                        const uint32_t nib = (k & 1) ? (bb & 0xF) : (bb >> 4);
                        const float y = (a * c1 + b * c2) + ldf(T + 4 * nib) * sc;
                        stf(o + 4 * k, y);
                        b = a; a = y;
                    }
                    if (!sf_end(csr) || SF_MUTANT_NOFALLBACK) {
                        NCOUNT(sa2v_snd_fast_stat[3]);
                        stf(g + (uint32_t)(E - 4), a);
                        goto adx_fast_done;
                    }
                    NCOUNT(sa2v_snd_fast_stat[4]);   /* redo exactly (p1, p2 and the inputs are unchanged) */
                } else if (sa2v_snd_fast && p24) NCOUNT(sa2v_snd_fast_stat[5]);
                for (int k = 0; k < 32; k++) {
                    const uint8_t b = d[k >> 1];
                    const uint32_t nib = (k & 1) ? (b & 0xF) : (b >> 4);
                    const double sum = sx_r(p24, sx_r(p24, (double)p1 * c1) + sx_r(p24, (double)p2 * c2));
                    const float y = (float)sx_r(p24, sum + sx_r(p24, (double)ldf(T + 4 * nib) * sc));
                    stf(o + 4 * k, y);
                    if ((k & 7) != 7 || k == 31) stf(g + (uint32_t)(E - 4), y);   /* samples 7, 15, 23 go straight to the output */
                    p2 = p1; p1 = y;
                }
            adx_fast_done:
                stf(g + (uint32_t)(hist - 4), (float)sx_r(p24, (double)ldf(o + 0x7C) + K));
                stf(g + hist, (float)sx_r(p24, (double)ldf(o + 0x78) + K));
                in += 0x12;
            }
            if (stop) break;
            wr32(g + (uint32_t)(E + 0x18), rd32(g + (uint32_t)(E + 0x18)) + 0x80);
            wr32(g + (uint32_t)(E - 0x0C), done + 1);
        }
    }
    const uint32_t bytes = 18u * g[S] * done;
    wr32(g + (uint32_t)(rd32(g + (uint32_t)(E + 0x14))), bytes);
    wr32(s + N_EAX, done << 5); wr32(s + N_ECX, done); wr32(s + N_EDX, bytes);
    wr32(s + N_EBX, ebx0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0); wr32(s + N_EBP, ebp0);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_misc_calls[18]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x008494D0: the CRI sample-rate converter's process call (thiscall: ECX = the converter R; stdcall args
 * (B output channel set, rate a2 float, a3 input wanted, a4 output samples, a5 output start); `ret 14h`).
 * Frame: an SEH record (fs:[0] chain: prev, handler 0x86D8BB, try level) and a 10BCh-byte frame probed by
 * __chkstk (0x7BDEE0), two stack cookies (__security_cookie [0x917300] xor ESP), a local channel set L (8 buffers
 * of 81h floats) built by 0x831AA0 (inlined) and filled by R's input hook ([[R+8]]'s first virtual, thiscall (&L)).
 * If L has fewer than a3 samples: the output set is cleared (0x832D40) and EAX = 0. Otherwise per channel ch of L:
 *   input silent (L's flag): the history becomes 0, the first-call flag R[64h+ch] cleared, the output range
 *     [a5, a5+a4) zeroed if B's flag was set (memset 0x7ACDE0), and the phase advanced to
 *     frac((a4-1)*rate + R.phase) + rate (FISTP with the CW switched to truncation, as the guest);
 *   else: the output prefix [0, a5) zeroed when B's flag is clear, then a4 output samples by linear interpolation
 *     out = (1-ph)*s0 + ph*s1, ph += rate, consuming input while ph >= 1 (ph -= 1) and samples remain; the history
 *     (s0, s1) saved to R+24h/R+44h, B's flag set.
 * Then R.phase ([R+20h]) = ph, B->[44h] = channel count, L's buffer pointers cleared, fs:[0] restored.
 * Out: EAX = a4 (0 without channels or on the short-input path), ECX = the cookie, EDX as the guest leaves it;
 * EBX/ESI/EDI/EBP restored; ESP = E + 18h; TOP unchanged. Every x87 step rounded per the CW. The SEH record and
 * fs:[0] are set while the callees run exactly as the guest does, so an exception raised in a callee would see the
 * same chain (the native itself cannot be unwound mid-way: its C frame has no unwind handling; an exception that
 * the handler at 0x86D8BB catches would not resume inside the native - the translated code would not either). */
void *sub_7acde0(void *, uint32_t, void *); void *sub_832d40(void *, uint32_t, void *);
struct sr_ctx { u8 *s, *g; void *mem; uint32_t eax, ecx, edx, ebx, esi, edi, ebp; };
static void sr_call(struct sr_ctx *c, void *(*fn)(void *, uint32_t, void *), uint32_t pc, uint32_t esp) {
    u8 *s = c->s;
    wr32(s + N_EAX, c->eax); wr32(s + N_ECX, c->ecx); wr32(s + N_EDX, c->edx); wr32(s + N_EBX, c->ebx);
    wr32(s + N_ESI, c->esi); wr32(s + N_EDI, c->edi); wr32(s + N_EBP, c->ebp); wr32(s + N_ESP, esp);
    if (fn) fn(s, pc, c->mem); else __remill_function_call(s, pc, c->mem);
    MARK(0x8494d0u);
    c->eax = rd32(s + N_EAX); c->ecx = rd32(s + N_ECX); c->edx = rd32(s + N_EDX);
    c->ebx = rd32(s + N_EBX); c->esi = rd32(s + N_ESI); c->edi = rd32(s + N_EDI); c->ebp = rd32(s + N_EBP);
}
void *sub_8494d0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x8494d0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), Q = E - 0x10DC, L = Q + 0x4C;
    const int p24 = pc24(s);
#define R_(v) sx_r(p24, (v))
    struct sr_ctx C = { s, g, memory, rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX), rd32(s + N_EBX),
                        rd32(s + N_ESI), rd32(s + N_EDI), rd32(s + N_EBP) };
    struct sr_ctx *c = &C;
    const uint32_t ebx0 = C.ebx, esi0 = C.esi, edi0 = C.edi, ebp0 = C.ebp, Rr = C.ecx;
    const uint32_t fsb = rd32(s + N_DSB - 16);                 /* fs_base: two 8-byte fields before ds_base */
    const uint32_t cookie = rd32(g + 0x00917300u);
    /* SEH record, __chkstk (its return-address copy at the new ESP), cookies, saved registers */
    wr32(g + (uint32_t)(E - 4), 0xFFFFFFFFu); wr32(g + (uint32_t)(E - 8), 0x0086D8BBu);
    const uint32_t prev = rd32(g + fsb);
    wr32(g + (uint32_t)(E - 0x0C), prev);
    wr32(g + (uint32_t)(E - 0x10), 0x008494E8u);                           /* the call to __chkstk; then its push ecx */
    wr32(g + (uint32_t)(E - 0x14), C.ecx);
    wr32(g + (uint32_t)(E - 0x10CC), 0x008494E8u);
    wr32(g + (uint32_t)(E - 0x10), cookie ^ (E - 0x10C8));
    wr32(g + (uint32_t)(E - 0x10CC), ebx0); wr32(g + (uint32_t)(E - 0x10D0), ebp0); wr32(g + (uint32_t)(E - 0x10D4), esi0); wr32(g + (uint32_t)(E - 0x10D8), edi0);
    wr32(g + Q, cookie ^ (E - 0x10D8));
    wr32(g + fsb, E - 0x0C);
    const uint32_t B = rd32(g + (uint32_t)(E + 4)), a3 = rd32(g + (uint32_t)(E + 0x0C)), a4 = rd32(g + (uint32_t)(E + 0x10)), a5 = rd32(g + (uint32_t)(E + 0x14));
    C.esi = a3; C.ebx = B; C.edi = Rr;
    wr32(g + (uint32_t)(Q + 0x38), rd32(g + (uint32_t)(Rr + 0x1C)));                  /* rate */
    wr32(g + (uint32_t)(Q + 0x40), Rr);
    wr32(g + (uint32_t)(Q + 0x14), rd32(g + (uint32_t)(Rr + 0x20)));                  /* phase */
    wr32(g + (uint32_t)(Q + 0x2C), B);
    /* 0x831AA0 (thiscall L; args a3, rate a2), inlined */
    wr32(g + (uint32_t)(Q - 4), rd32(g + (uint32_t)(E + 8))); wr32(g + (uint32_t)(Q - 8), a3); wr32(g + (uint32_t)(Q - 0x0C), 0x0084954Au);
    wr32(g + (uint32_t)(L + 0x4C), rd32(g + (uint32_t)(E + 8))); wr32(g + (uint32_t)(L + 0x40), 8); wr32(g + (uint32_t)(L + 0x44), 0); wr32(g + (uint32_t)(L + 0x48), a3);
    wr32(g + (uint32_t)(L + 0x50), 0); wr32(g + (uint32_t)(L + 0x54), 0); wr32(g + (uint32_t)(L + 0x58), 0); wr32(g + (uint32_t)(L + 0x5C), 0);
    for (uint32_t i = 0; i < 8; i++) wr32(g + (uint32_t)(L + 4 * i), L + 0x60 + 0x204 * i);
    C.eax = L; C.ecx = 8; C.edx = L + 0x60 + 0x204 * 8;
    /* the input hook */
    C.eax = rd32(g + (uint32_t)(Rr + 8)); C.ecx = rd32(g + C.eax); C.ebp = 0;
    wr32(g + (uint32_t)(E - 4), 0);                                        /* try level 0 */
    if (C.ecx) {
        C.eax = rd32(g + (uint32_t)(rd32(g + C.ecx))); C.edx = L;
        wr32(g + (uint32_t)(Q - 4), L); wr32(g + (uint32_t)(Q - 8), 0x00849567u);
        sr_call(c, 0, C.eax, Q - 8);
    }
    uint32_t ret_eax;
    uint16_t lastcc = 0; int any_cc = 0;
    C.eax = rd32(g + (uint32_t)(L + 0x44)); C.ecx = C.eax; wr32(g + (uint32_t)(Q + 0x48), C.ecx);
    if (a3 < rd32(g + (uint32_t)(L + 0x48))) {                              /* too little input: clear the output set */
        C.ecx = C.ebx;
        wr32(g + (uint32_t)(Q - 4), 0x00849584u);
        sr_call(c, sub_832d40, 0x832d40, Q - 4);
        C.eax = 0;
        for (uint32_t i = 0; i < rd32(g + (uint32_t)(L + 0x40)); i++) { wr32(g + (uint32_t)(L + 4 * i), C.ebp); C.eax = i + 1; }
        ret_eax = 0;
    } else {
        const uint32_t nch = C.eax;
        C.ebx = 0;
        const double one = 1.0;
        if (nch != 0) {
            C.ebp = B;
            wr32(g + (uint32_t)(Q + 0x3C), B + 0x50); wr32(g + (uint32_t)(Q + 0x1C), B); wr32(g + (uint32_t)(Q + 0x30), Rr + 0x44); wr32(g + (uint32_t)(Q + 0x44), L - B);
            C.eax = Rr + 0x44; C.edx = B + 0x50; C.ecx = L - B;
            for (;;) {
                const uint32_t ch = C.ebx;
                const double rate = ldf(g + (uint32_t)(Q + 0x38));
                C.ebp = B; C.ecx = L - B;
                if (g[C.ecx + C.edx] == 0) {                          /* 0x84979C: silent input */
                    stf(g + (uint32_t)(C.eax - 0x20), 0.0f); stf(g + C.eax, 0.0f);
                    if (g[Rr + ch + 0x64]) g[Rr + ch + 0x64] = 0;
                    if (g[C.edx] == 1) {
                        C.eax = (ch < rd32(g + (uint32_t)(B + 0x40)) && ch < 16) ? rd32(g + (uint32_t)(rd32(g + (uint32_t)(Q + 0x1C)))) : 0;
                        C.ebp = a4; C.edx = a5; C.ecx = 4 * a4;
                        C.eax = C.eax + 4 * a5;
                        wr32(g + (uint32_t)(Q - 4), C.ecx); wr32(g + (uint32_t)(Q - 8), 0); wr32(g + (uint32_t)(Q - 0x0C), C.eax); wr32(g + (uint32_t)(Q - 0x10), 0x008497F5u);
                        sr_call(c, sub_7acde0, 0x7acde0, Q - 0x10);
                    } else {
                        C.ebp = a4;
                    }
                    /* 0x849808: the phase after a4 samples */
                    C.ecx = C.ebp - 1;
                    wr32(g + (uint32_t)(Q + 0x20), C.ecx);
                    double n1 = (double)(int32_t)C.ecx;
                    if ((int32_t)C.ecx < 0) n1 = R_(n1 + (double)ldf(g + 0x00904DF8u));
                    stf(g + (uint32_t)(Q + 0x14), (float)R_(R_(n1 * rate) + (double)ldf(g + (uint32_t)(Rr + 0x20))));
                    const double php = ldf(g + (uint32_t)(Q + 0x14));
                    uint16_t cw; memcpy(&cw, s + N_CW, 2);
                    memcpy(g + (uint32_t)(Q + 0x14), &cw, 2); wr32(g + (uint32_t)(Q + 0x20), (uint32_t)cw | 0xC00u);   /* FNSTCW (16 bits) */
                    const double tr = __builtin_trunc(php);
                    const int64_t i64 = (tr >= -9223372036854775808.0 && tr < 9223372036854775808.0) ? (int64_t)tr : INT64_MIN;
                    memcpy(g + (uint32_t)(Q + 0x20), &i64, 8);
                    C.edx = (uint32_t)i64;
                    double iv = (double)(int32_t)C.edx;
                    if ((int32_t)C.edx < 0) iv = R_(iv + (double)ldf(g + 0x00904DF8u));
                    stf(g + (uint32_t)(Q + 0x20), (float)R_(php - iv));
                    stf(g + (uint32_t)(Q + 0x14), (float)R_((double)ldf(g + (uint32_t)(Q + 0x20)) + rate));
                } else {
                    C.esi = a5;
                    if (C.esi != 0 && g[C.edx] == 0) {                 /* clear the output prefix */
                        if (ch < rd32(g + (uint32_t)(C.ebp + 0x40)) && ch < 16) { C.ecx = rd32(g + (uint32_t)(Q + 0x1C)); C.eax = rd32(g + C.ecx); }
                        else C.eax = 0;
                        C.edx = 4 * C.esi;
                        wr32(g + (uint32_t)(Q - 4), C.edx); wr32(g + (uint32_t)(Q - 8), 0); wr32(g + (uint32_t)(Q - 0x0C), C.eax); wr32(g + (uint32_t)(Q - 0x10), 0x0084962Fu);
                        sr_call(c, sub_7acde0, 0x7acde0, Q - 0x10);
                    }
                    C.eax = rd32(g + (uint32_t)(Q + 0x2C));
                    if (ch < rd32(g + (uint32_t)(C.eax + 0x40)) && ch < 16) { C.ecx = rd32(g + (uint32_t)(Q + 0x1C)); C.edx = rd32(g + C.ecx); wr32(g + (uint32_t)(Q + 0x34), C.edx); }
                    else wr32(g + (uint32_t)(Q + 0x34), 0);
                    if (ch < rd32(g + (uint32_t)(L + 0x40)) && ch < 16) {
                        C.eax = rd32(g + (uint32_t)(L + 0x48));
                        C.edx = rd32(g + (uint32_t)(Q + 0x1C));
                        C.ecx = rd32(g + (uint32_t)(rd32(g + (uint32_t)(Q + 0x44)) + C.edx));
                        wr32(g + (uint32_t)(Q + 0x20), C.eax);
                    } else { C.ecx = 0; wr32(g + (uint32_t)(Q + 0x20), 0); }
                    wr32(g + (uint32_t)(Q + 0x14), rd32(g + (uint32_t)(Rr + 0x20)));
                    C.edx = 0; C.ebp = 0;
                    if (g[Rr + ch + 0x64]) {
                        C.ecx += 4;
                        stf(g + (uint32_t)(Q + 0x28), 0.0f);
                        C.edx = 1;
                        wr32(g + (uint32_t)(Q + 0x18), rd32(g + (uint32_t)(C.ecx - 4)));
                        g[Rr + ch + 0x64] = 0;
                    } else {
                        C.eax = rd32(g + (uint32_t)(Q + 0x30));
                        wr32(g + (uint32_t)(Q + 0x28), rd32(g + (uint32_t)(C.eax - 0x20)));
                        wr32(g + (uint32_t)(Q + 0x18), rd32(g + C.eax));
                    }
                    C.eax = a4;
                    if (C.eax != 0) {
                        uint32_t o = rd32(g + (uint32_t)(Q + 0x34)) + 4 * C.esi, cnt = C.eax;
                        C.ebp = C.eax;
                        const uint32_t avail = rd32(g + (uint32_t)(Q + 0x20));
                        /* snd_fast: the same loop in float, the phase and history in registers (their stack slots
                         * written once at the end: nothing else runs in between), when the outputs cannot overlap
                         * the frame (E-10DCh..E+18h, which holds the slots and L's buffers) or the input samples */
                        if (sa2v_snd_fast && p24 && C.ecx >= 4 && (uint64_t)o + 4ull * cnt <= 0x100000000ull && sf_apart(o, 4ull * cnt, Q, 0x10F4) &&
                            sf_apart(o, 4ull * cnt, C.ecx - 4, 4ull * avail + 8)) {
                            const uint32_t ph0 = rd32(g + (uint32_t)(Q + 0x14)), hA0 = rd32(g + (uint32_t)(Q + 0x28)), hB0 = rd32(g + (uint32_t)(Q + 0x18));
                            const uint32_t ecx0 = C.ecx, edx0 = C.edx;
                            const float rt = (float)rate;
                            const uint32_t csr = sf_begin();
                            float ph = ldf(g + (uint32_t)(Q + 0x14)), phc;
                            uint32_t hA = hA0, hB = hB0, ecx = ecx0, edx = edx0;
                            u8 *op = g + o;
                            uint32_t k = cnt;
                            do {
                                while (ph >= 1.0f && edx < avail) {
                                    ecx += 4; edx++;
                                    ph = ph - 1.0f;
                                    hA = hB; hB = rd32(g + (uint32_t)(ecx - 4));
                                }
                                phc = ph;
                                stf(op, (1.0f - ph) * u2f(hA) + u2f(hB) * ph); op += 4;
                                ph = ph + rt;
                            } while (--k);
                            stf(g + (uint32_t)(Q + 0x14), ph); wr32(g + (uint32_t)(Q + 0x28), hA); wr32(g + (uint32_t)(Q + 0x18), hB);
                            if (!sf_end(csr) || SF_MUTANT_NOFALLBACK) {
                                NCOUNT(sa2v_snd_fast_stat[0]);
                                lastcc = ev_cc(phc, one); any_cc = 1;
                                C.ecx = ecx; C.edx = edx;
                                o += 4 * cnt;
                                goto sr_fast_done;
                            }
                            NCOUNT(sa2v_snd_fast_stat[1]);   /* redo exactly from the unchanged inputs */
                            wr32(g + (uint32_t)(Q + 0x14), ph0); wr32(g + (uint32_t)(Q + 0x28), hA0); wr32(g + (uint32_t)(Q + 0x18), hB0);
                            C.ecx = ecx0; C.edx = edx0;
                        } else if (sa2v_snd_fast && p24) NCOUNT(sa2v_snd_fast_stat[2]);
                        do {
                            double ph = ldf(g + (uint32_t)(Q + 0x14));
                            for (;;) {                                         /* FCOM ST(2) = 1.0; FNSTSW AX */
                                lastcc = ev_cc(ph, one); any_cc = 1;
                                if (!(ph >= one && C.edx < avail)) break;
                                C.ecx += 4; C.edx++;
                                stf(g + (uint32_t)(Q + 0x14), (float)R_(ph - one));
                                wr32(g + (uint32_t)(Q + 0x28), rd32(g + (uint32_t)(Q + 0x18)));
                                wr32(g + (uint32_t)(Q + 0x18), rd32(g + (uint32_t)(C.ecx - 4)));
                                ph = ldf(g + (uint32_t)(Q + 0x14));
                            }
                            o += 4; cnt--;
                            const double v = R_(R_(R_(one - ph) * (double)ldf(g + (uint32_t)(Q + 0x28))) + R_((double)ldf(g + (uint32_t)(Q + 0x18)) * ph));
                            stf(g + (uint32_t)(o - 4), (float)v);
                            stf(g + (uint32_t)(Q + 0x14), (float)R_(ph + rate));
                        } while (cnt != 0);
                    sr_fast_done:
                        C.esi = o; C.edi = 0;
                        C.esi = a5; C.edi = rd32(g + (uint32_t)(Q + 0x40)); C.eax = C.ebp;
                    }
                    {   /* 0x84974F */
                        const uint32_t hp = rd32(g + (uint32_t)(Q + 0x30));
                        wr32(g + (uint32_t)(hp - 0x20), rd32(g + (uint32_t)(Q + 0x28)));
                        wr32(g + hp, rd32(g + (uint32_t)(Q + 0x18)));
                        C.ecx = rd32(g + (uint32_t)(Q + 0x3C));
                        g[C.ecx] = 1;
                    }
                }
                /* 0x849870 */
                C.edx = rd32(g + (uint32_t)(Q + 0x3C)) + 1; C.eax = rd32(g + (uint32_t)(Q + 0x30)) + 4; C.ecx = rd32(g + (uint32_t)(Q + 0x48));
                wr32(g + (uint32_t)(Q + 0x1C), rd32(g + (uint32_t)(Q + 0x1C)) + 4);
                C.ebx++;
                wr32(g + (uint32_t)(Q + 0x3C), C.edx); wr32(g + (uint32_t)(Q + 0x30), C.eax);
                if (C.ebx >= C.ecx) break;
            }
        }
        /* 0x8498A2 */
        wr32(g + (uint32_t)(Rr + 0x20), rd32(g + (uint32_t)(Q + 0x14)));
        wr32(g + (uint32_t)(B + 0x44), nch == 0 ? 0 : C.ecx);
        C.ecx = 0; C.eax = 0;
        for (uint32_t i = 0; i < rd32(g + (uint32_t)(L + 0x40)); i++) { wr32(g + (uint32_t)(L + 4 * i), 0); C.eax = i + 1; }
        ret_eax = C.ebp;
    }
    if (any_cc) {                     /* the C-bits of the last FNSTSW (the hook's/callees' otherwise, as they left them) */
        uint16_t sw; memcpy(&sw, s + N_SW, 2);
        sw = (uint16_t)((sw & ~0x4500u) | lastcc); memcpy(s + N_SW, &sw, 2);
    }
    /* epilogue: fs:[0] restored, cookie check (0x7A597F, inlined: it only compares), ret 14h */
    wr32(g + fsb, rd32(g + (uint32_t)(E - 0x0C)));
    wr32(g + (uint32_t)(E - 0x10CC), 0x008498F3u);
    wr32(s + N_EAX, ret_eax); wr32(s + N_ECX, cookie); wr32(s + N_EDX, C.edx);
    wr32(s + N_EBX, ebx0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0); wr32(s + N_EBP, ebp0);
    wr32(s + N_ESP, E + 0x18);
    NCOUNT(sa2v_native_misc_calls[19]);
    return memory;
#undef R_
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x00831DE0: a CRI gain/route stage (thiscall: ECX = the unit U, arg B = output channel set; `ret 4`).
 * Same frame shape as 0x8494D0: SEH record (handler 0x86D44B), __chkstk (109Ch), two cookies, a local channel set
 * L (8 buffers of 80h floats, gain field = [0x897100]) filled by U's input hook ([[U+8]]'s first virtual, thiscall
 * (&L)); then U->[20h] = L's channel count and U's update 0x831C20 (translated). For each output channel ch of B:
 * with g = U[64h + 4ch] and its source idx = U[44h + 4ch]: if L's flag for idx is set and g > 0 (FCOM: not for 0,
 * negative or NaN), out[i] = src[i] * g for i < min(L's n, B->[48h]) (each product rounded per the CW) and the
 * rest of the n outputs zeroed (memset 0x7ACDE0), B's flag = 1; otherwise all n outputs zeroed, flag = 0.
 * Then B->[44h] = B's channel count, L's pointers cleared, fs:[0] restored. Out: EAX = L's buffer count (the
 * clearing loop's end), ECX = the cookie, EDX as the last callee left it; EBX/ESI/EDI/EBP restored; ESP = E + 8;
 * TOP unchanged; the status word's C-bits from the last FCOM. Callees: the hook (virtual), 0x831C20, 0x7ACDE0.
 * Default build: the products in float (the same as the x87 at the sound thread's PC53: a float product is exact
 * in double), NEON-able; SA2V_CRI_EXACT: rounded per the CW. */
void *sub_831c20(void *, uint32_t, void *);
void *sub_831de0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x831de0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), Q = E - 0x10BC, L = Q + 0x2C;
    const int p24 = pc24(s);
    (void)p24;
    struct sr_ctx C = { s, g, memory, rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX), rd32(s + N_EBX),
                        rd32(s + N_ESI), rd32(s + N_EDI), rd32(s + N_EBP) };
    struct sr_ctx *c = &C;
    const uint32_t ebx0 = C.ebx, esi0 = C.esi, edi0 = C.edi, ebp0 = C.ebp, U = C.ecx;
    const uint32_t fsb = rd32(s + N_DSB - 16), cookie = rd32(g + 0x00917300u);
    uint16_t lastcc = 0; int any_cc = 0;
    wr32(g + (uint32_t)(E - 4), 0xFFFFFFFFu); wr32(g + (uint32_t)(E - 8), 0x0086D44Bu);
    wr32(g + (uint32_t)(E - 0x0C), rd32(g + fsb));
    wr32(g + (uint32_t)(E - 0x10), 0x00831DF8u); wr32(g + (uint32_t)(E - 0x14), C.ecx); wr32(g + (uint32_t)(E - 0x10AC), 0x00831DF8u);
    wr32(g + (uint32_t)(E - 0x10), cookie ^ (E - 0x10A8));
    wr32(g + (uint32_t)(E - 0x10AC), ebx0); wr32(g + (uint32_t)(E - 0x10B0), ebp0); wr32(g + (uint32_t)(E - 0x10B4), esi0); wr32(g + (uint32_t)(E - 0x10B8), edi0);
    wr32(g + Q, cookie ^ (E - 0x10B8));
    wr32(g + fsb, E - 0x0C);
    const uint32_t B = rd32(g + (uint32_t)(E + 4));
    C.esi = B; C.ebp = U; C.ebx = 0;
    wr32(g + (uint32_t)(L + 0x4C), rd32(g + 0x00897100u));
    wr32(g + (uint32_t)(Q + 0x24), B);
    wr32(g + (uint32_t)(L + 0x40), 8); wr32(g + (uint32_t)(L + 0x44), 0); wr32(g + (uint32_t)(L + 0x48), 0x80);
    wr32(g + (uint32_t)(L + 0x50), 0); wr32(g + (uint32_t)(L + 0x54), 0); wr32(g + (uint32_t)(L + 0x58), 0); wr32(g + (uint32_t)(L + 0x5C), 0);
    for (uint32_t i = 0; i < 8; i++) wr32(g + (uint32_t)(L + 4 * i), L + 0x60 + 0x204 * i);
    C.eax = 8; C.ecx = L + 0x60 + 0x204 * 8;
    C.eax = rd32(g + (uint32_t)(U + 8)); C.ecx = rd32(g + C.eax);
    wr32(g + (uint32_t)(E - 4), 0);
    if (C.ecx) {
        C.eax = rd32(g + (uint32_t)(rd32(g + C.ecx))); C.edx = L;
        wr32(g + (uint32_t)(Q - 4), L); wr32(g + (uint32_t)(Q - 8), 0x00831EA1u);
        sr_call(c, 0, C.eax, Q - 8);
    }
    C.ecx = rd32(g + (uint32_t)(L + 0x44));
    wr32(g + (uint32_t)(U + 0x20), C.ecx);
    C.ecx = U;
    wr32(g + (uint32_t)(Q - 4), 0x00831EAFu);
    sr_call(c, sub_831c20, 0x831c20, Q - 4);
    MARK(0x831de0u);
    const uint32_t nch = rd32(g + (uint32_t)(B + 0x40));
    C.eax = nch; C.edi = 0;
    wr32(g + (uint32_t)(Q + 0x28), nch); wr32(g + (uint32_t)(Q + 0x1C), 0);
    if (nch != 0) {
        wr32(g + (uint32_t)(Q + 0x18), U + 0x44);
        for (uint32_t ch = 0; ch < rd32(g + (uint32_t)(Q + 0x28)); ch++) {
            C.eax = rd32(g + (uint32_t)(Q + 0x18));
            wr32(g + (uint32_t)(Q + 0x14), rd32(g + (uint32_t)(C.eax + 0x20)));
            uint32_t dst, n;
            if (ch < rd32(g + (uint32_t)(B + 0x40)) && ch < 16) { n = rd32(g + (uint32_t)(B + 0x48)); dst = rd32(g + (uint32_t)(B + 4 * ch)); }
            else { n = 0; dst = 0; }
            wr32(g + (uint32_t)(Q + 0x20), n);
            const uint32_t idx = rd32(g + C.eax);
            int scaled = 0;
            if (g[Q + idx + 0x7C] != 0) {
                const double gain = ldf(g + (uint32_t)(Q + 0x14));
                lastcc = ev_cc(gain, 0.0); any_cc = 1;
                if ((lastcc & 0x4100) == 0) {                         /* g > 0 */
                    uint32_t src = 0, m = 0;
                    if (idx < rd32(g + (uint32_t)(L + 0x40)) && idx < 16) { src = rd32(g + (uint32_t)(L + 4 * idx)); m = rd32(g + (uint32_t)(L + 0x48)); }
                    wr32(g + (uint32_t)(Q + 0x14), src);
                    if (m >= n) m = n;
                    u8 *d = g + dst; const u8 *sp = g + src;
#ifdef SA2V_CRI_EXACT
                    for (uint32_t i = 0; i < m; i++) stf(d + 4 * i, (float)sx_r(p24, (double)ldf(sp + 4 * i) * gain));
#else
                    const float gf = (float)gain;
                    for (uint32_t i = 0; i < m; i++) stf(d + 4 * i, ldf(sp + 4 * i) * gf);
#endif
                    /* the rest zeroed */
                    C.eax = dst + 4 * m; C.ecx = src; C.edx = dst + 4 * m; C.ebx = dst; C.esi = m; C.edi = m;
                    wr32(g + (uint32_t)(Q - 4), 4 * (n - m)); wr32(g + (uint32_t)(Q - 8), 0); wr32(g + (uint32_t)(Q - 0x0C), dst + 4 * m); wr32(g + (uint32_t)(Q - 0x10), 0x00831FC8u);
                    sr_call(c, sub_7acde0, 0x7acde0, Q - 0x10);
                    MARK(0x831de0u);
                    g[B + ch + 0x50] = 1;
                    scaled = 1;
                }
            }
            if (!scaled) {
                C.edx = 4 * n; C.ebx = dst; C.esi = B; C.edi = ch;
                wr32(g + (uint32_t)(Q - 4), 4 * n); wr32(g + (uint32_t)(Q - 8), 0); wr32(g + (uint32_t)(Q - 0x0C), dst); wr32(g + (uint32_t)(Q - 0x10), 0x00831FEDu);
                sr_call(c, sub_7acde0, 0x7acde0, Q - 0x10);
                MARK(0x831de0u);
                g[B + ch + 0x50] = 0;
            }
            wr32(g + (uint32_t)(Q + 0x18), rd32(g + (uint32_t)(Q + 0x18)) + 4);
            wr32(g + (uint32_t)(Q + 0x1C), ch + 1);
        }
        C.eax = rd32(g + (uint32_t)(Q + 0x28));
    }
    wr32(g + (uint32_t)(B + 0x44), C.eax);
    C.eax = 0;
    for (uint32_t i = 0; i < rd32(g + (uint32_t)(L + 0x40)); i++) { wr32(g + (uint32_t)(L + 4 * i), 0); C.eax = i + 1; }
    if (any_cc) {
        uint16_t sw; memcpy(&sw, s + N_SW, 2);
        sw = (uint16_t)((sw & ~0x4500u) | lastcc); memcpy(s + N_SW, &sw, 2);
    }
    wr32(g + fsb, rd32(g + (uint32_t)(E - 0x0C)));
    wr32(g + (uint32_t)(E - 0x10AC), 0x0083204Eu);
    wr32(s + N_EAX, C.eax); wr32(s + N_ECX, cookie); wr32(s + N_EDX, C.edx);
    wr32(s + N_EBX, ebx0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0); wr32(s + N_EBP, ebp0);
    wr32(s + N_ESP, E + 8);
    NCOUNT(sa2v_native_misc_calls[20]);
    return memory;
}

/* ---------------------------------------------------------------------------------------------------------------
 * guest 0x007C75D0: the stream thread's software mixer into a DirectSound buffer (cdecl (M); ECX = samples wanted
 * (a register argument); plain `ret`). n = min(ECX / 2, M->[14h] / 15) frames, nv = min(M->[618h], 32) voices,
 * nch = min(M->[1Ch], 6) channels. Locks M->[8] (IDirectSoundBuffer::Lock, vtable +2Ch, at write cursor M->[24h],
 * nch * 2n bytes; failure: EAX = -1) - if it got fewer bytes, n follows them; gets each voice's samples through the
 * voice's vtable +18h (cdecl (voice, 1, 2n, &lock[i])); volumes vol[i][c] = ftol(pan[i][c] * M[68h + 4i] *
 * M[E8h + 4c] * 1024.0) for c < 2 (guest 0x8287C0); then per frame s and channel c < 2: out = clamp16((sum over
 * unmuted voices (M[620h + 4i] == 0) of voice[i][s] * vol[i][c]) >> 10), channels 2..nch-1 = 0. Voices released
 * through vtable +20h, the buffer unlocked (+4Ch), M->[24h] advanced (wrapping at M->[20h]) and the 64-bit byte
 * count M->[38h] increased. Out: EAX = 0, ECX = the new write cursor, EDX = the byte count's sign; EBX/ESI/EDI/EBP
 * restored; ESP = E + 4; TOP unchanged. The COM calls go through __remill_function_call with the guest's frame and
 * EAX/ECX/EDX (the callee-saved registers they receive are not reproduced: C callees do not read them). */
void *sub_7c75d0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x7c75d0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), S = E - 0x2B8, M = rd32(g + (uint32_t)(E + 4));
    const uint32_t ebx0 = rd32(s + N_EBX), ebp0 = rd32(s + N_EBP), esi0 = rd32(s + N_ESI), edi0 = rd32(s + N_EDI);
    const int p24 = pc24(s);
    wr32(g + (uint32_t)(E - 0x2AC), ebx0); wr32(g + (uint32_t)(E - 0x2B0), ebp0); wr32(g + (uint32_t)(E - 0x2B4), esi0); wr32(g + S, edi0);
    struct sr_ctx C = { s, g, memory, 0, 0, 0, ebx0, esi0, edi0, ebp0 };
    struct sr_ctx *c = &C;
#define CALLV(fnaddr, esp) (sr_call(c, 0, (fnaddr), (esp)), MARK(0x7c75d0u))
    int32_t n = (int32_t)(rd32(s + N_ECX) >> 1);
    { const int32_t lim = (int32_t)rd32(g + (uint32_t)(M + 0x14)) / 15; if (n >= lim) n = lim; }
    wr32(g + (uint32_t)(S + 0x20), (uint32_t)n);
    int32_t nv = (int32_t)rd32(g + (uint32_t)(M + 0x618)); if (nv >= 0x20) nv = 0x20;
    wr32(g + (uint32_t)(S + 0x10), (uint32_t)nv);
    int32_t nch = (int32_t)rd32(g + (uint32_t)(M + 0x1C)); if (nch >= 6) nch = 6;
    wr32(g + (uint32_t)(S + 0x24), (uint32_t)nch);
    uint32_t bytes = (uint32_t)nch * (uint32_t)(2 * n);
    {   /* Lock */
        const uint32_t ds = rd32(g + (uint32_t)(M + 8)), vt = rd32(g + ds);
        wr32(g + (uint32_t)(S - 4), 0); wr32(g + (uint32_t)(S - 8), 0); wr32(g + (uint32_t)(S - 0x0C), 0); wr32(g + (uint32_t)(S - 0x10), S + 0x28); wr32(g + (uint32_t)(S - 0x14), S + 0x30);
        wr32(g + (uint32_t)(S - 0x18), bytes); wr32(g + (uint32_t)(S - 0x1C), rd32(g + (uint32_t)(M + 0x24))); wr32(g + (uint32_t)(S - 0x20), ds);
        wr32(g + (uint32_t)(S + 0x2C), bytes); wr32(g + (uint32_t)(S - 0x24), 0x007C7668u);
        C.eax = rd32(g + (uint32_t)(vt + 0x2C)); C.ecx = vt; C.edx = rd32(g + (uint32_t)(M + 0x24));
        CALLV(C.eax, S - 0x24);
        if ((int32_t)C.eax < 0) {
            wr32(s + N_EAX, 0xFFFFFFFFu); wr32(s + N_ECX, C.ecx); wr32(s + N_EDX, C.edx);
            wr32(s + N_EBX, ebx0); wr32(s + N_EBP, ebp0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0);
            wr32(s + N_ESP, E + 4);
            return memory;
        }
    }
    if (bytes != rd32(g + (uint32_t)(S + 0x28))) {
        n = (int32_t)((uint32_t)((int32_t)rd32(g + (uint32_t)(S + 0x28)) / nch) >> 1);    /* (a zero nch would trap, as the guest) */
        wr32(g + (uint32_t)(S + 0x20), (uint32_t)n);
        bytes = (uint32_t)nch * (uint32_t)(2 * n);
        wr32(g + (uint32_t)(S + 0x2C), bytes);
    }
    const uint32_t out0 = rd32(g + (uint32_t)(S + 0x30));
    wr32(g + (uint32_t)(S + 0x1C), out0);
    for (int32_t i = 0; i < nv; i++) {                        /* voice data */
        const uint32_t vo = rd32(g + (uint32_t)(M + 0x598 + 4 * i)), vt = rd32(g + vo), lk = S + 0x1B8 + 8 * i;
        wr32(g + (uint32_t)(S - 4), lk); wr32(g + (uint32_t)(S - 8), (uint32_t)(2 * n)); wr32(g + (uint32_t)(S - 0x0C), 1); wr32(g + (uint32_t)(S - 0x10), vo);
        wr32(g + (uint32_t)(S - 0x14), 0x007C76C5u);
        C.eax = vo; C.ecx = vt; C.edx = rd32(g + (uint32_t)(vt + 0x18));
        CALLV(C.edx, S - 0x14);
        wr32(g + (uint32_t)(S + 0x38 + 4 * i), rd32(g + lk));
    }
    {   /* volumes: ftol(pan * vol * master * 1024.0) */
        const double K = wv_d(g, 0x00906B00u);
        for (int ch = 0; ch < 2; ch++)
            for (int32_t i = 0; i < nv; i++) {
                double x = sx_r(p24, (double)ldf(g + (uint32_t)(M + 0x400 + 4 * ch + 8 * i)) * (double)ldf(g + (uint32_t)(M + 0x68 + 4 * i)));
                x = sx_r(p24, x * (double)ldf(g + (uint32_t)(M + 0xE8 + 4 * ch)));
                x = sx_r(p24, x * K);
                uint32_t v;
                if (rd32(g + 0x01D19BA4u) != 0) v = (x > -2147483649.0 && x < 2147483648.0) ? (uint32_t)(int32_t)x : 0x80000000u;
                else {
                    wr32(s + N_ECX, C.ecx); wr32(s + N_EDX, C.edx); wr32(s + N_ESP, S - 4);
                    wr32(g + (uint32_t)(S - 4), 0x007C7736u);
                    x87_push(s, K); x87_push(s, x);
                    sub_8287c0(s, 0x8287c0, memory); MARK(0x7c75d0u);
                    (void)x87_pop(s);
                    v = rd32(s + N_EAX); C.ecx = rd32(s + N_ECX); C.edx = rd32(s + N_EDX);
                }
                wr32(g + (uint32_t)(S + 0xB8 + 4 * ch + 8 * i), v);
            }
    }
    /* the mix */
    {
        uint32_t o = out0;
        for (int32_t sn = 0; sn < n; sn++)
            for (int32_t ch = 0; ch < nch; ch++, o += 2) {
                if (ch >= 2) { g[o] = 0; g[o + 1] = 0; continue; }
                uint32_t acc = 0;                                 /* 32-bit wrapping IMUL / ADD, as the guest */
                for (int32_t i = 0; i < nv; i++)
                    if (rd32(g + (uint32_t)(M + 0x620 + 4 * i)) == 0) {
                        const uint32_t vp = rd32(g + (uint32_t)(S + 0x38 + 4 * i));
                        const int16_t smp = (int16_t)(g[vp + 2 * sn] | g[vp + 2 * sn + 1] << 8);
                        acc += (uint32_t)(int32_t)smp * rd32(g + (uint32_t)(S + 0xB8 + 4 * ch + 8 * i));
                    }
                int32_t sum = (int32_t)acc >> 10;
                if (sum > 0x7FFF) sum = 0x7FFF; else if (sum < -0x8000) sum = -0x8000;
                g[o] = (uint8_t)sum; g[o + 1] = (uint8_t)(sum >> 8);
            }
        if (n > 0 && nch > 0) wr32(g + (uint32_t)(S + 0x1C), o);
    }
    for (int32_t i = 0; i < nv; i++) {                        /* voice release */
        const uint32_t vo = rd32(g + (uint32_t)(M + 0x598 + 4 * i)), vt = rd32(g + vo), lk = S + 0x1B8 + 8 * i;
        wr32(g + (uint32_t)(S - 4), lk); wr32(g + (uint32_t)(S - 8), 0); wr32(g + (uint32_t)(S - 0x0C), vo); wr32(g + (uint32_t)(S - 0x10), 0x007C784Du);
        C.eax = vo; C.ecx = vt; C.edx = rd32(g + (uint32_t)(vt + 0x20));
        CALLV(C.edx, S - 0x10);
    }
    {   /* Unlock */
        const uint32_t ds = rd32(g + (uint32_t)(M + 8)), vt = rd32(g + ds);
        wr32(g + (uint32_t)(S - 4), 0); wr32(g + (uint32_t)(S - 8), 0); wr32(g + (uint32_t)(S - 0x0C), rd32(g + (uint32_t)(S + 0x28))); wr32(g + (uint32_t)(S - 0x10), rd32(g + (uint32_t)(S + 0x30)));
        wr32(g + (uint32_t)(S - 0x14), ds); wr32(g + (uint32_t)(S - 0x18), 0x007C7874u);
        C.eax = rd32(g + (uint32_t)(vt + 0x4C)); C.ecx = vt; C.edx = rd32(g + (uint32_t)(S + 0x30));
        CALLV(C.eax, S - 0x18);
    }
#undef CALLV
    const uint32_t b = rd32(g + (uint32_t)(S + 0x2C));
    uint32_t cur = rd32(g + (uint32_t)(M + 0x24)) + b;
    wr32(g + (uint32_t)(M + 0x24), cur);
    {
        const uint64_t tot = ((uint64_t)rd32(g + (uint32_t)(M + 0x3C)) << 32 | rd32(g + (uint32_t)(M + 0x38))) + (uint64_t)(int64_t)(int32_t)b;
        wr32(g + (uint32_t)(M + 0x38), (uint32_t)tot); wr32(g + (uint32_t)(M + 0x3C), (uint32_t)(tot >> 32));
    }
    if ((int32_t)cur >= (int32_t)rd32(g + (uint32_t)(M + 0x20))) { cur -= rd32(g + (uint32_t)(M + 0x20)); wr32(g + (uint32_t)(M + 0x24), cur); }
    wr32(s + N_EAX, 0); wr32(s + N_ECX, cur); wr32(s + N_EDX, (int32_t)b < 0 ? 0xFFFFFFFFu : 0);
    wr32(s + N_EBX, ebx0); wr32(s + N_EBP, ebp0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_misc_calls[21]);
    return memory;
}

#if defined(__arm__)
/* Wave 16: pure C __wrap_sub_6bb280 (Dry Lagoon oasis water vertex color tint + copy into 0x1defe20, 0x6bb280..0x6bb387).
 * Fastcall/custom ABI: EAX = ARGB tint, EDX = src chunk vlist ptr. Copies header [0..7], tints `cnt` 16B verts, copies terminator. */
extern void *__real_sub_6bb280(void *, uint32_t, void *);
void *__wrap_sub_6bb280(void *state, uint32_t pc, void *memory) {
    if (pc != 0x006BB280u) return __real_sub_6bb280(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    const uint32_t tint = rd32(s + N_EAX);
    uint32_t src = rd32(s + N_EDX);
    if (src < 0x10000u) return __real_sub_6bb280(state, pc, memory);
    const uint32_t h0 = rd32(g + src), h1 = rd32(g + src + 4u);
    wr32(g + 0x01DEFE20u, h0);
    wr32(g + 0x01DEFE24u, h1);
    src += 8u;
    uint32_t dst = 0x01DEFE28u;
    const uint32_t cnt = (h1 >> 16) & 0xFFFFu;
    if (cnt) {
        const uint32_t t0 = tint & 0xFFu;
        const uint32_t t1 = (tint >> 8) & 0xFFu;
        const uint32_t t2 = (tint >> 16) & 0xFFu;
        const uint32_t t3 = (tint >> 24) & 0xFFu;
        uint32_t i = 0u;
#if defined(__ARM_NEON)
        const uint8x8_t vt = vreinterpret_u8_u32(vdup_n_u32(tint));
        for (; i + 4u <= cnt; i += 4u, src += 64u, dst += 64u) {
            uint32x4x4_t v = vld4q_u32((const uint32_t *)(g + src));
            const uint8x16_t cb = vreinterpretq_u8_u32(v.val[3]);
            const uint8x8_t lo = vshrn_n_u16(vmull_u8(vget_low_u8(cb), vt), 8);
            const uint8x8_t hi = vshrn_n_u16(vmull_u8(vget_high_u8(cb), vt), 8);
            v.val[3] = vreinterpretq_u32_u8(vcombine_u8(lo, hi));
            vst4q_u32((uint32_t *)(g + dst), v);
        }
#endif
        for (; i < cnt; i++, src += 16u, dst += 16u) {
            wr32(g + dst, rd32(g + src));
            wr32(g + dst + 4u, rd32(g + src + 4u));
            wr32(g + dst + 8u, rd32(g + src + 8u));
            const uint32_t c = rd32(g + src + 12u);
            const uint32_t r0 = ((c & 0xFFu) * t0) >> 8;
            const uint32_t r1 = (((c >> 8) & 0xFFu) * t1) & 0xFF00u;
            const uint32_t r2 = ((((c >> 16) & 0xFFu) * t2) & 0xFF00u) << 8;
            const uint32_t r3 = ((((c >> 24) & 0xFFu) * t3) & 0xFF00u) << 16;
            wr32(g + dst + 12u, r0 | r1 | r2 | r3);
        }
    }
    const uint32_t term = rd32(g + src);
    wr32(g + dst, term);
    wr32(s + N_EAX, 0x01DEFE20u);
    wr32(s + N_ECX, 0u);
    wr32(s + N_EDX, term);
    wr32(s + N_ESP, E + 4u);
    return memory;
}

/* Wave 16: pure C __wrap_sub_7a62f0 (guest CRT memcpy(dst, src, n), cdecl, returns dst in EAX). */
extern void *__real_sub_7a62f0(void *, uint32_t, void *);
void *__wrap_sub_7a62f0(void *state, uint32_t pc, void *memory) {
    if (pc != 0x007A62F0u) return __real_sub_7a62f0(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    const uint32_t dst = rd32(g + E + 4u), src = rd32(g + E + 8u), n = rd32(g + E + 12u);
    if (n && dst >= 0x10000u && src >= 0x10000u && dst + n >= dst && src + n >= src)
        memmove(g + dst, g + src, n);
    wr32(s + N_EAX, dst);
    wr32(s + N_ECX, 0u);
    wr32(s + N_ESP, E + 4u);
    return memory;
}

/* Wave 17: __wrap_sub_6bf610 (Omochao display, 381 us/f on Dry Lagoon).
 * Stock only checks -vz < -100 (no side/far frustum cull). Adding conservative R=20.0f frustum sphere cull
 * before calling __real_sub_6bf610 preserves exact stock culled exit path (d1[1] untouched, ESP += 4). */
extern void *__real_sub_6bf610(void *, uint32_t, void *);
void *__wrap_sub_6bf610(void *state, uint32_t pc, void *memory) {
    if (pc != 0x006BF610u) return __real_sub_6bf610(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    if (__builtin_expect((rd32(g + 0x025F02D8u) & 0x100u) != 0u, 1)) {
        const uint32_t tp = rd32(g + E + 4u);
        const uint32_t d1 = (tp >= 0x10000u) ? rd32(g + tp + 0x34u) : 0u;
        const uint32_t mp = rd32(g + 0x01A557FCu);
        if (d1 >= 0x10000u && mp >= 0x10000u) {
            const float fr_560 = ldf(g + 0x02670560u), fr_564 = ldf(g + 0x02670564u);
            if (fr_564 > 0.0f && fr_560 > fr_564) {
                const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
                const float vz = ldf(g + mp + 0x20u) * px + ldf(g + mp + 0x24u) * py + ldf(g + mp + 0x28u) * pz + ldf(g + mp + 0x2Cu);
                const float R = 20.0f, d = R - vz;
                if (fr_564 >= d || (-vz - R) > fr_560) { wr32(s + N_ESP, E + 4u); return memory; }
                const float vx = ldf(g + mp + 0x00u) * px + ldf(g + mp + 0x04u) * py + ldf(g + mp + 0x08u) * pz + ldf(g + mp + 0x0Cu);
                const float k0 = ldf(g + 0x02670300u);
                if ((vx - R) * k0 > ldf(g + 0x02670568u) * d || ldf(g + 0x0267056Cu) * d > k0 * (vx + R)) { wr32(s + N_ESP, E + 4u); return memory; }
                const float vy = ldf(g + mp + 0x10u) * px + ldf(g + mp + 0x14u) * py + ldf(g + mp + 0x18u) * pz + ldf(g + mp + 0x1Cu);
                const float k4 = ldf(g + 0x02670304u);
                if (ldf(g + 0x02670570u) * d < (vy + R) * k4 || (vy - R) * k4 < d * ldf(g + 0x02670574u)) { wr32(s + N_ESP, E + 4u); return memory; }
            }
        }
    }
    return __real_sub_6bf610(state, pc, memory);
}
#endif
