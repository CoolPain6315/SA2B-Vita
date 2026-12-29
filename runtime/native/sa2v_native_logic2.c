/* Native replacements, batch 2 of the x86c-generated natives (host City Escape profile build/profile/ce7.table.md):
 * game-tick functions - the current-matrix vector transform 0x426D50, njCalcVector 0x4273B0, the ground collision
 * response 0x48C5E0, the range tests 0x4F0000 / 0x47EA90 - and the colour setter 0x42BA60 (display pass). Each function
 * defines sub_X, so the link uses it instead of the translated one. Proven bit-identical to the translated code at PC24
 * (CW 0x007F) and PC53 (CW 0x027F) by tools/x87sem/difftest/logic2_native_diff.sh (registers, guest memory, x87
 * TOP/ST0, a log of every faked call, full label coverage).
 *
 * The bodies after the "generated" marker come from tools/x87sem/difftest/logic2_native_gen.sh: the guest's code
 * translated instruction by instruction by tools/x87sem/x86c/x86c.py (see its README and sa2v_native_logic.c for the
 * model). Every memory access is the guest's, in the guest's order, at a 32-bit wrapped guest address.
 *
 * Not reproduced (dead after the return, as in the other natives): FOP/FIP, the tag word and the status flags. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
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
#  define N_EBP VITA_EBP
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#  define N_SW  VITA_FPU_SW
#  define N_ST0 VITA_ST0
#  define N_STS VITA_ST_STRIDE
#  define N_FSB (VITA_DSBASE - 16)   /* FS base (the TEB), as tools/x87sem/glue/sa2v_glue.c sets it */
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_EBP HOST_EBP
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#  define N_SW  HOST_FPU_SW
#  define N_ST0 HOST_ST0
#  define N_STS HOST_ST_STRIDE
#  define N_FSB (HOST_DSBASE - 16)
#endif

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-label"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wtype-limits"
#endif

typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
/* a guest address REG + c in the generated bodies: gp(g, REG) + c (tools/x87sem/difftest/basefold.py: one base pointer per
 * register value, constant offsets, so the compiler can tell the frame slots apart) */
static inline __attribute__((always_inline)) u8 *gp(u8 *g, uint32_t r) { return g + r; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
/* a float store from the x87: a register never holds a signalling NaN (FLD quiets it), so a stored NaN is quiet even
 * when the compiler folds a load-store copy (float)(double)f into a plain move */
static inline void stf(u8 *p, float v) {
    uint32_t u; memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(p, u);
}
static inline double ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }
static inline void std_(u8 *p, double v) { memcpy(p, &v, 8); }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }
/* parity of the low 8 bits (x86 PF after TEST AH, imm): 1 when the count of set bits is odd */
static inline int par8(uint32_t v) { v ^= v >> 4; return (int)((0x6996u >> (v & 0xFu)) & 1u); }
/* FCOM/FUCOM condition codes as FNSTSW leaves them in AX (C0 0100h, C2 0400h, C3 4000h) */
static inline unsigned cmpcc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500u;
    return a < b ? 0x0100u : a > b ? 0u : 0x4000u;
}
/* the Vita sampler's "current guest function" (defined in the glue): marked at entry and after each call returns */
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }

/* PC24 rounding of a double result exactly as the translated code does it (tools/vita_ir_cleanup.py __sa2v_pc24 and
 * tools/x87sem/runtime/sa2v_x87_rt.c __sa2v_round24_wide): inside float's normal range a float conversion; outside it,
 * 24-bit rounding with the x87's wide exponent (same as sa2v_native_ninja2.c). */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
/* |v| in [2^-125, 2^126) is the biased exponent field in [898, 1148]: one integer test on the double's bits instead of
 * the three double compares (each a VFP -> ARM flags transfer on the Vita); same predicate (NaN, infinities, zeros,
 * subnormals: r24_wide, which returns them unchanged), as in sa2v_native_misc.c / sa2v_native_snd.c */
static inline __attribute__((always_inline)) double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return r24_wide(v);
}
#include "sa2v_native_sqrt.h"   /* _CIsqrt's direct path (the CALL macros take it for `call 0x8290a0`) */
#include "sa2v_meshpf.h"        /* mesh_pf: prefetch for the mesh walks (f48_run, the coll_memo digest); no state */
#include "sa2v_sensorc.h"       /* neon5: unified static polygon chain cache (sa2v_sc_chain_get) for O(1) F48MEMO + flat f48_run */
#define R(x) (p24 ? r24(x) : (x))

#ifndef COVX
#define COVX(a)                 /* a coverage hook for the difftest (empty in the game) */
#endif
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (sw0 >> 11) & 7u; uint32_t swbase = sw0 & ~0x7D00u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase;
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); }
/* call fn (guest va) with d0 x87 values in ST0.. on the way in and d1 on the way out */
#define CALL(fn, va, ret, d0, d1) do { \
        if ((va) == 0x8290a0u && (d0) == 1 && (d1) == 1) {   /* _CIsqrt: its direct path without the guest call */ \
            double r_; uint16_t sw_ = (uint16_t)(swbase | (((top0 - 1u) & 7u) << 11)); \
            if (cis_direct(s, g, (uint32_t)(esp - 4), x[0], sw_, &r_, &eax, &ecx, &edx, &sw_, ebx, ebp, esi, edi)) { \
                wr32(g + (uint32_t)(esp - 4), (ret)); \
                memcpy(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), &r_, 8); memcpy(s + N_SW, &sw_, 2); \
                swbase = sw_ & ~0x7D00u; x[0] = r_; break; \
            } \
        } \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + esp - 4, (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        fn(s, (va), g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x7D00u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)

/* register-indirect calls: the runtime's dispatcher (lifted function table / COM and import thunks) on the target the
 * register holds, as the translated code's `call reg` does (the return address is already pushed by CALL) */
void *__remill_function_call(void *, uint32_t, void *);
#define ICALL_REG(n, off) \
    static void *sub_feed00##n##0(void *st, uint32_t pc, void *m) { (void)pc; return __remill_function_call(st, rd32((const u8 *)st + (off)), m); }
ICALL_REG(0, N_EAX) ICALL_REG(1, N_ECX) ICALL_REG(2, N_EDX) ICALL_REG(3, N_EBX)
ICALL_REG(5, N_EBP) ICALL_REG(6, N_ESI) ICALL_REG(7, N_EDI)

/* direct callees (translated, or natives elsewhere) */
gfn sub_47e960, sub_42da00, sub_41f4e0, sub_42db70, sub_48af70, sub_8290a0, sub_86bc80, sub_77f3a0, sub_8287c0, sub_859b6a;

uint32_t sa2v_native_logic2_calls[16];   /* per-function call counters (debugging; index = generator order) */

/* ---- 0x48C5E0 triangle skip (hand-written; the generator inserts F48_DECL / F48_HOOK into body_48c5e0) ----
 * Chao gardens (PERFORMANCE.md "0x48C5E0 triangle skip"): the loop at 0x48C687 visits every triangle of the probed object's
 * mesh (node: +0 next, +18h v0, +24h v1, +30h v2). Per triangle the exact code does three squared-distance tests on v0
 * (x, x+z, x+z+y against T = [0x905B90] = 48400, held in ST1; ST0 holds Z = 0.0) and, for a candidate, three projected
 * point-in-triangle tests (planes xy, yz, zx). A projection is rejected when one of its three edge-function pairs has
 * opposite signs (product < Z); a projection that passes takes the hit path (calls, result stores). In a host Neutral
 * garden 86 % of the triangles are candidates and 99.8 % of the candidates reject all three projections.
 * A triangle whose exact path ends in one of those rejections only writes the frame slots [esp+0Ch], [esp+18h] (all
 * stage rejects), [esp+1Ch], [esp+20h] (candidates), [esp+8] (loop), AX (fnstsw), EBX, EDX; ECX is 0 again and the x87
 * stack is [Z, T] again. f48_run classifies such triangles in float without writing anything; the exact code then
 * REPLAYS the run from the last triangle whose slot set covers every earlier one in the run (levels: 1 = stage-1 reject
 * {0Ch}, 2 = stage-2/3 reject {0Ch,18h}, 3 = candidate {0Ch,18h,1Ch,20h}), so every register, x87 value and frame slot
 * ends exactly as the original leaves it, and continues with the first triangle not classified (it runs exactly).
 * Exactness of the float classification (PC24, round to nearest, checked at the hook): every coordinate used is 0 or has
 * 2^-40 <= |c| < 2^62 (f48_ok). Then each difference is 0 or >= 2^-63 in magnitude and < 2^63, each product 0 or in
 * [2^-126, 2^126], each sum/difference of two products below 2^128: no x87 PC24 operation leaves float's normal range
 * except subtraction results below it, which are exact in both. So every float operation here equals the x87 operation
 * rounded to 24 bits, and the stores to float are exact. The sign tests: R(ca * cb) < 0 exactly when ca and cb are non-zero
 * with opposite signs (the x87 product of two floats cannot underflow to 0 with its wide exponent). Anything else (NaN,
 * inf, tiny or huge values, Z != 0, T not a float, PC53/PC64, other rounding, a node or the probe overlapping the frame
 * slots) runs the exact code. tools/x87sem/difftest/logic2_native_diff.sh and coll_replay.sh compare against the
 * translated function. */
#ifndef F48_STAT
#define F48_STAT(k)              /* a statistics hook for the difftests (empty in the game) */
#endif
static inline int f48_ok(uint32_t b) { const uint32_t m = b << 1; return m == 0 || m - (87u << 24) < (102u << 24); }
static inline float f48_f(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
static inline int f48_opp(float a, float b) { return (a < 0.0f && b > 0.0f) || (a > 0.0f && b < 0.0f); }
/* one projection with the edge functions (as the guest computes them, operand order kept); 1 = rejected */
#define F48_PROJ(c0e, c1e, c2e) do { \
        const float c0 = (c0e), c1 = (c1e); \
        if (!f48_opp(c1, c0)) { const float c2 = (c2e); if (!f48_opp(c1, c2) && !f48_opp(c0, c2)) return 0; } \
    } while (0)
/* the class of triangle t: 0 = run it exactly, 1 / 2 / 3 = skip level (above) */
static inline __attribute__((always_inline)) int f48_class(const u8 *g, uint32_t t, float px, float py, float pz, float T) {
    const u8 *n = g + t;
    const uint32_t b0x = rd32(n + 0x18), b0y = rd32(n + 0x1c), b0z = rd32(n + 0x20);
    if (!f48_ok(b0x)) return 0;
    const float v0x = f48_f(b0x);
    const float dx = px - v0x, d1 = dx * dx;
    if (d1 > T) return 1;
    if (!f48_ok(b0z)) return 0;
    const float v0z = f48_f(b0z);
    const float dz = pz - v0z, d2 = d1 + dz * dz;
    if (d2 > T) return 2;
    if (!f48_ok(b0y)) return 0;
    const float v0y = f48_f(b0y);
    const float dy = py - v0y, d3 = d2 + dy * dy;
    if (d3 > T) return 2;
    const uint32_t b1x = rd32(n + 0x24), b1y = rd32(n + 0x28), b1z = rd32(n + 0x2c);
    const uint32_t b2x = rd32(n + 0x30), b2y = rd32(n + 0x34), b2z = rd32(n + 0x38);
    if (!(f48_ok(b1x) & f48_ok(b1y) & f48_ok(b1z) & f48_ok(b2x) & f48_ok(b2y) & f48_ok(b2z))) return 0;
    const float v1x = f48_f(b1x), v1y = f48_f(b1y), v1z = f48_f(b1z), v2x = f48_f(b2x), v2y = f48_f(b2y), v2z = f48_f(b2z);
    /* 0x48C6FB: plane xy */
    F48_PROJ((v1x - v0x) * (py - v0y) - (v1y - v0y) * (px - v0x),
             (py - v1y) * (v2x - v1x) - (v2y - v1y) * (px - v1x),
             (py - v2y) * (v0x - v2x) - (px - v2x) * (v0y - v2y));
    /* 0x48C96B: plane yz */
    F48_PROJ((pz - v0z) * (v1y - v0y) - (v1z - v0z) * (py - v0y),
             (v2y - v1y) * (pz - v1z) - (py - v1y) * (v2z - v1z),
             (v0y - v2y) * (pz - v2z) - (py - v2y) * (v0z - v2z));
    /* 0x48CBD1: plane zx */
    F48_PROJ((v1z - v0z) * (px - v0x) - (v1x - v0x) * (pz - v0z),
             (px - v1x) * (v2z - v1z) - (pz - v1z) * (v2x - v1x),
             (px - v2x) * (v0z - v2z) - (v0x - v2x) * (pz - v2z));
    return 3;
}
static inline __attribute__((always_inline)) int f48_class_tail(const u8 *g, uint32_t t, float px, float py, float pz, float v0x, float v0y, float v0z) {
    const u8 *n = g + t;
    const uint32_t b1x = rd32(n + 0x24), b1y = rd32(n + 0x28), b1z = rd32(n + 0x2c);
    const uint32_t b2x = rd32(n + 0x30), b2y = rd32(n + 0x34), b2z = rd32(n + 0x38);
    if (!(f48_ok(b1x) & f48_ok(b1y) & f48_ok(b1z) & f48_ok(b2x) & f48_ok(b2y) & f48_ok(b2z))) return 0;
    const float v1x = f48_f(b1x), v1y = f48_f(b1y), v1z = f48_f(b1z), v2x = f48_f(b2x), v2y = f48_f(b2y), v2z = f48_f(b2z);
    F48_PROJ((v1x - v0x) * (py - v0y) - (v1y - v0y) * (px - v0x),
             (py - v1y) * (v2x - v1x) - (v2y - v1y) * (px - v1x),
             (py - v2y) * (v0x - v2x) - (px - v2x) * (v0y - v2y));
    F48_PROJ((pz - v0z) * (v1y - v0y) - (v1z - v0z) * (py - v0y),
             (v2y - v1y) * (pz - v1z) - (py - v1y) * (v2z - v1z),
             (v0y - v2y) * (pz - v2z) - (py - v2y) * (v0z - v2z));
    F48_PROJ((v1z - v0z) * (px - v0x) - (v1x - v0x) * (pz - v0z),
             (px - v1x) * (v2z - v1z) - (pz - v1z) * (v2x - v1x),
             (px - v2x) * (v0z - v2z) - (v0x - v2x) * (pz - v2z));
    return 3;
}
static inline __attribute__((always_inline)) int f48_class_tail_soa(float px, float py, float pz, float v0x, float v0y, float v0z, float v1x, float v1y, float v1z, float v2x, float v2y, float v2z) {
    F48_PROJ((v1x - v0x) * (py - v0y) - (v1y - v0y) * (px - v0x),
             (py - v1y) * (v2x - v1x) - (v2y - v1y) * (px - v1x),
             (py - v2y) * (v0x - v2x) - (px - v2x) * (v0y - v2y));
    F48_PROJ((pz - v0z) * (v1y - v0y) - (v1z - v0z) * (py - v0y),
             (v2y - v1y) * (pz - v1z) - (py - v1y) * (v2z - v1z),
             (v0y - v2y) * (pz - v2z) - (py - v2y) * (v0z - v2z));
    F48_PROJ((v1z - v0z) * (px - v0x) - (v1x - v0x) * (pz - v0z),
             (px - v1x) * (v2z - v1z) - (pz - v1z) * (v2x - v1x),
             (px - v2x) * (v0z - v2z) - (v0x - v2x) * (pz - v2z));
    return 3;
}
/* classify from t1 on; returns the triangle the exact code continues with (t1 when nothing was skipped) and in *stop the
 * first triangle not classified (0 = the end of the list) */
#include <math.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
static inline __attribute__((always_inline)) uint32x4_t f48_neon_plane_rej(float32x4_t c0, float32x4_t c1, float32x4_t c2, float32x4_t vz) {
    const uint32x4_t pos = vorrq_u32(scc_vcgt_f32(c0, vz), vorrq_u32(scc_vcgt_f32(c1, vz), scc_vcgt_f32(c2, vz)));
    const uint32x4_t neg = vorrq_u32(scc_vclt_f32(c0, vz), vorrq_u32(scc_vclt_f32(c1, vz), scc_vclt_f32(c2, vz)));
    return vandq_u32(pos, neg);
}
/* neon14: noinline 1-plane-at-a-time 4-wide NEON 3-plane projection (XY -> YZ -> ZX with early-out on !req; <=9 live Q-regs -> 0 stack spills!) */
static inline __attribute__((always_inline)) uint32_t f48_neon_mask4(uint32x4_t m, uint32x4_t vb) {
    const uint32x4_t b = vandq_u32(m, vb);
    const uint32x2_t r = vorr_u32(vget_low_u32(b), vget_high_u32(b));
    return vget_lane_u32(r, 0) | vget_lane_u32(r, 1);
}
static __attribute__((noinline)) uint32_t f48_neon_proj4(
    uint32_t idx0, uint32_t req, float px, float py, float pz,
    const float *xs, const float *ys, const float *zs,
    const float *b0s, const float *b1s, const float *b2s,
    const float *c0s, const float *c1s, const float *c2s) {
    static const uint32_t b0_arr[4] = { 1u, 2u, 4u, 8u };
    const uint32x4_t vb = vld1q_u32(b0_arr);
    const float32x4_t vz = vdupq_n_f32(0.0f);
    {   /* Plane 1: XY */
        const float32x4_t vpx = vdupq_n_f32(px), vpy = vdupq_n_f32(py);
        const float32x4_t v0x = vld1q_f32(&xs[idx0]), v0y = vld1q_f32(&ys[idx0]);
        const float32x4_t v1x = vld1q_f32(&b0s[idx0]), v1y = vld1q_f32(&b1s[idx0]);
        const float32x4_t v2x = vld1q_f32(&c0s[idx0]), v2y = vld1q_f32(&c1s[idx0]);
        const float32x4_t c0 = vsubq_f32(vmulq_f32(vsubq_f32(v1x, v0x), vsubq_f32(vpy, v0y)), vmulq_f32(vsubq_f32(v1y, v0y), vsubq_f32(vpx, v0x)));
        const float32x4_t c1 = vsubq_f32(vmulq_f32(vsubq_f32(vpy, v1y), vsubq_f32(v2x, v1x)), vmulq_f32(vsubq_f32(v2y, v1y), vsubq_f32(vpx, v1x)));
        const float32x4_t c2 = vsubq_f32(vmulq_f32(vsubq_f32(vpy, v2y), vsubq_f32(v0x, v2x)), vmulq_f32(vsubq_f32(vpx, v2x), vsubq_f32(v0y, v2y)));
        req &= f48_neon_mask4(f48_neon_plane_rej(c0, c1, c2, vz), vb);
        if (!req) return 0u;
    }
    {   /* Plane 2: YZ */
        const float32x4_t vpy = vdupq_n_f32(py), vpz = vdupq_n_f32(pz);
        const float32x4_t v0y = vld1q_f32(&ys[idx0]), v0z = vld1q_f32(&zs[idx0]);
        const float32x4_t v1y = vld1q_f32(&b1s[idx0]), v1z = vld1q_f32(&b2s[idx0]);
        const float32x4_t v2y = vld1q_f32(&c1s[idx0]), v2z = vld1q_f32(&c2s[idx0]);
        const float32x4_t c0 = vsubq_f32(vmulq_f32(vsubq_f32(vpz, v0z), vsubq_f32(v1y, v0y)), vmulq_f32(vsubq_f32(v1z, v0z), vsubq_f32(vpy, v0y)));
        const float32x4_t c1 = vsubq_f32(vmulq_f32(vsubq_f32(v2y, v1y), vsubq_f32(vpz, v1z)), vmulq_f32(vsubq_f32(vpy, v1y), vsubq_f32(v2z, v1z)));
        const float32x4_t c2 = vsubq_f32(vmulq_f32(vsubq_f32(v0y, v2y), vsubq_f32(vpz, v2z)), vmulq_f32(vsubq_f32(vpy, v2y), vsubq_f32(v0z, v2z)));
        req &= f48_neon_mask4(f48_neon_plane_rej(c0, c1, c2, vz), vb);
        if (!req) return 0u;
    }
    {   /* Plane 3: ZX */
        const float32x4_t vpz = vdupq_n_f32(pz), vpx = vdupq_n_f32(px);
        const float32x4_t v0z = vld1q_f32(&zs[idx0]), v0x = vld1q_f32(&xs[idx0]);
        const float32x4_t v1z = vld1q_f32(&b2s[idx0]), v1x = vld1q_f32(&b0s[idx0]);
        const float32x4_t v2z = vld1q_f32(&c2s[idx0]), v2x = vld1q_f32(&c0s[idx0]);
        const float32x4_t c0 = vsubq_f32(vmulq_f32(vsubq_f32(v1z, v0z), vsubq_f32(vpx, v0x)), vmulq_f32(vsubq_f32(v1x, v0x), vsubq_f32(vpz, v0z)));
        const float32x4_t c1 = vsubq_f32(vmulq_f32(vsubq_f32(vpx, v1x), vsubq_f32(v2z, v1z)), vmulq_f32(vsubq_f32(vpz, v1z), vsubq_f32(v2x, v1x)));
        const float32x4_t c2 = vsubq_f32(vmulq_f32(vsubq_f32(vpx, v2x), vsubq_f32(v0z, v2z)), vmulq_f32(vsubq_f32(v0x, v2x), vsubq_f32(vpz, v2z)));
        req &= f48_neon_mask4(f48_neon_plane_rej(c0, c1, c2, vz), vb);
    }
    return req;
}
static inline __attribute__((always_inline)) uint32_t f48_neon_safe4(
    uint32_t idx0, float32x4_t vpx, float32x4_t vpy, float32x4_t vpz,
    const float *tmnx, const float *tmxx, const float *tmny, const float *tmxy,
    const float *tmnz, const float *tmxz, const uint32_t *tmask, uint32x4_t vb) {
    const uint32x4_t ox = vorrq_u32(scc_vclt_f32(vpx, vld1q_f32(&tmnx[idx0])), scc_vcgt_f32(vpx, vld1q_f32(&tmxx[idx0])));
    const uint32x4_t oy = vorrq_u32(scc_vclt_f32(vpy, vld1q_f32(&tmny[idx0])), scc_vcgt_f32(vpy, vld1q_f32(&tmxy[idx0])));
    const uint32x4_t oz = vorrq_u32(scc_vclt_f32(vpz, vld1q_f32(&tmnz[idx0])), scc_vcgt_f32(vpz, vld1q_f32(&tmxz[idx0])));
    const uint32x4_t p0 = vandq_u32(vandq_u32(ox, oy), vdupq_n_u32(1u));
    const uint32x4_t p1 = vandq_u32(vandq_u32(oy, oz), vdupq_n_u32(2u));
    const uint32x4_t p2 = vandq_u32(vandq_u32(oz, ox), vdupq_n_u32(4u));
    const uint32x4_t pb = vorrq_u32(p0, vorrq_u32(p1, p2));
    const uint32x4_t ok = vtstq_u32(pb, vld1q_u32(&tmask[idx0]));
    const uint32x4_t b = vandq_u32(ok, vb);
    const uint32x2_t r = vorr_u32(vget_low_u32(b), vget_high_u32(b));
    return vget_lane_u32(r, 0) | vget_lane_u32(r, 1);
}
#endif
static inline __attribute__((always_inline)) int f48_scalar_safe(
    uint32_t idx, float px, float py, float pz,
    const float *tmnx, const float *tmxx, const float *tmny, const float *tmxy,
    const float *tmnz, const float *tmxz, const uint32_t *tmask) {
    const uint32_t tm = tmask[idx];
    if (!tm) return 0;
    const uint32_t ox = (px < tmnx[idx] || px > tmxx[idx]);
    const uint32_t oy = (py < tmny[idx] || py > tmxy[idx]);
    const uint32_t oz = (pz < tmnz[idx] || pz > tmxz[idx]);
    const uint32_t pb = ((ox & oy) ? 1u : 0u) | ((oy & oz) ? 2u : 0u) | ((oz & ox) ? 4u : 0u);
    return (pb & tm) != 0u;
}
/* neon23: single-cache-line 64B AoS candidate test (zero stack spills, 1 cache line instead of 15 SoA arrays) */
static __attribute__((noinline)) int f48_cand_check_aos(const sa2v_scc_tri *tr, float px, float py, float pz, uint32_t Tb) {
    const float v0x = tr->v0x, dx = px - v0x, d1 = dx * dx;
    uint32_t b1; memcpy(&b1, &d1, 4);
    if (b1 > Tb) return 1;
    const float v0z = tr->v0z, dz = pz - v0z, d2 = d1 + dz * dz;
    uint32_t b2; memcpy(&b2, &d2, 4);
    if (b2 > Tb) return 1;
    const float v0y = tr->v0y, dy = py - v0y, d3 = d2 + dy * dy;
    uint32_t b3; memcpy(&b3, &d3, 4);
    if (b3 > Tb) return 1;
    const uint32_t tm = tr->tmask;
    if (tm) {
        const uint32_t ox = (px < tr->tmnx || px > tr->tmxx);
        const uint32_t oy = (py < tr->tmny || py > tr->tmxy);
        const uint32_t oz = (pz < tr->tmnz || pz > tr->tmxz);
        const uint32_t pb = ((ox & oy) ? 1u : 0u) | ((oy & oz) ? 2u : 0u) | ((oz & ox) ? 4u : 0u);
        if (pb & tm) return 1;
    }
    return f48_class_tail_soa(px, py, pz, v0x, v0y, v0z, tr->v1x, tr->v1y, tr->v1z, tr->v2x, tr->v2y, tr->v2z);
}
extern int sa2v_f48_mode, sa2v_f48_memo;
static __attribute__((noinline)) uint32_t f48_run(const u8 *g, uint32_t t1, uint32_t edi, uint32_t esp, float T, uint32_t *stop) {
    const uint32_t bx = rd32(g + edi), by = rd32(g + edi + 4), bz = rd32(g + edi + 8);
    *stop = t1;
    if (!(f48_ok(bx) & f48_ok(by) & f48_ok(bz))) return t1;
    if (edi + 0xcu > esp + 8u && edi < esp + 0x24u) return t1;           /* the probe overlaps the frame slots */
    const float px = f48_f(bx), py = f48_f(by), pz = f48_f(bz);
    /* neon9/11: O(1) X-AABB reject + 32-poly NEON AABB + 2-stage 8-poly NEON bitmask + NEON 3D triangle AABB */
    uint32_t Tb; memcpy(&Tb, &T, 4);
    if (Tb < 0x7F800000u && (uint32_t)(esp - (SC_BASE - 0x40u)) >= (SCC_POOL_BYTES + 0x100u)) {
        uint32_t start_idx = 0u;
        const sa2v_sc_chain *ch = sa2v_sc_chain_get_sub(g, t1, &start_idx);
        if (ch && ch->ok_f48) {
            if (px < ch->min_x) { const float d = px - ch->min_x, d2 = d * d; uint32_t db; memcpy(&db, &d2, 4); if (db > Tb) { sa2v_scc_stat[2]++; *stop = 0; return ch->last_addr; } }
            else if (px > ch->max_x) { const float d = px - ch->max_x, d2 = d * d; uint32_t db; memcpy(&db, &d2, 4); if (db > Tb) { sa2v_scc_stat[2]++; *stop = 0; return ch->last_addr; } }
            const float *xs = &sa2v_scc_x[ch->off], *ys = &sa2v_scc_y[ch->off], *zs = &sa2v_scc_z[ch->off];
            const float *b0s = &sa2v_scc_b0[ch->off], *b1s = &sa2v_scc_b1[ch->off], *b2s = &sa2v_scc_b2[ch->off];
            const float *c0s = &sa2v_scc_c0[ch->off], *c1s = &sa2v_scc_c1[ch->off], *c2s = &sa2v_scc_c2[ch->off];
            const float *tmnx = &sa2v_scc_tmnx[ch->off], *tmxx = &sa2v_scc_tmxx[ch->off];
            const float *tmny = &sa2v_scc_tmny[ch->off], *tmxy = &sa2v_scc_tmxy[ch->off];
            const float *tmnz = &sa2v_scc_tmnz[ch->off], *tmxz = &sa2v_scc_tmxz[ch->off];
            const uint32_t *tmask = &sa2v_scc_tmask[ch->off];
            const uint32_t *ad = &sa2v_scc_addr[ch->off];
            const uint32_t nn = ch->nn;
            const uint32_t ok_v12 = ch->ok_v12_f48;
            /* neon15/16: O(nn/32) 32x64x32 3-axis 1D bitmask + O(1) sub-chain reuse + 8-poly AABB/NEON backwards rp scan (100% bit-exact!) */
            if (ch->bmask >= 0) {
                const sa2v_sc_bmask *bm = &sa2v_scc_bmasks[ch->bmask];
                const uint32_t cx = scc_bm_bin_n(px, bm->mn_x, bm->mx_x, bm->inv_x, SCC_BM_XZBINS);
                const uint32_t cy = scc_bm_bin_n(py, bm->mn_y, bm->mx_y, bm->inv_y, SCC_BM_YBINS);
                const uint32_t cz = scc_bm_bin_n(pz, bm->mn_z, bm->mx_z, bm->inv_z, SCC_BM_XZBINS);
                const uint32_t *bx = bm->bx[cx], *by = bm->by[cy], *bz = bm->bz[cz];
                const uint32_t *mxy = bm->m_not_xy, *myz = bm->m_not_yz, *mzx = bm->m_not_zx;
                const uint32_t nw = bm->nw;
                const uint32_t w0 = start_idx >> 5;
                const uint32_t first_mask = ~((1u << (start_idx & 31u)) - 1u);
                uint32_t stop_idx = nn;
                *stop = 0;
                const sa2v_scc_tri *tris = &sa2v_scc_tris[ch->off];
                for (uint32_t w = w0; w < nw; w++) {
                    const uint32_t ix = bx[w], iy = by[w], iz = bz[w];
                    uint32_t cand = (ix | iy | mxy[w]) & (iy | iz | myz[w]) & (iz | ix | mzx[w]);
                    if (w == w0) cand &= first_mask;
                    while (cand) {
                        const uint32_t k = (uint32_t)__builtin_ctz(cand); cand &= cand - 1u;
                        const uint32_t idx = (w << 5) | k;
                        if (cand) __builtin_prefetch(&tris[(w << 5) | (uint32_t)__builtin_ctz(cand)], 0, 0);
                        if (__builtin_expect(ok_v12, 1)) {
                            const sa2v_scc_tri *tr = &tris[idx];
                            const float v0x = tr->v0x, dx = px - v0x, d1 = dx * dx;
                            uint32_t b1; memcpy(&b1, &d1, 4);
                            if (b1 > Tb) continue;
                            const float v0z = tr->v0z, dz = pz - v0z, d2 = d1 + dz * dz;
                            uint32_t b2; memcpy(&b2, &d2, 4);
                            if (b2 > Tb) continue;
                            const float v0y = tr->v0y, dy = py - v0y, d3 = d2 + dy * dy;
                            uint32_t b3; memcpy(&b3, &d3, 4);
                            if (b3 > Tb) continue;
                            const uint32_t tm = tr->tmask;
                            if (tm) {
                                const uint32_t ox = (px < tr->tmnx || px > tr->tmxx);
                                const uint32_t oy = (py < tr->tmny || py > tr->tmxy);
                                const uint32_t oz = (pz < tr->tmnz || pz > tr->tmxz);
                                const uint32_t pb = ((ox & oy) ? 1u : 0u) | ((oy & oz) ? 2u : 0u) | ((oz & ox) ? 4u : 0u);
                                if (pb & tm) continue;
                            }
                            if (!f48_class_tail_soa(px, py, pz, v0x, v0y, v0z, tr->v1x, tr->v1y, tr->v1z, tr->v2x, tr->v2y, tr->v2z)) { stop_idx = idx; *stop = ad[idx]; goto f48_bm_done; }
                        } else {
                            const float v0x = xs[idx], dx = px - v0x, d1 = dx * dx;
                            uint32_t b1; memcpy(&b1, &d1, 4);
                            if (b1 > Tb) continue;
                            const float v0z = zs[idx], dz = pz - v0z, d2 = d1 + dz * dz;
                            uint32_t b2; memcpy(&b2, &d2, 4);
                            if (b2 > Tb) continue;
                            const float v0y = ys[idx], dy = py - v0y, d3 = d2 + dy * dy;
                            uint32_t b3; memcpy(&b3, &d3, 4);
                            if (b3 > Tb) continue;
                            if (f48_scalar_safe(idx, px, py, pz, tmnx, tmxx, tmny, tmxy, tmnz, tmxz, tmask)) continue;
                            if (!f48_class_tail(g, ad[idx], px, py, pz, v0x, v0y, v0z)) { stop_idx = idx; *stop = ad[idx]; goto f48_bm_done; }
                        }
                    }
                }
            f48_bm_done:
                if (stop_idx <= start_idx) return t1;
                if (__builtin_expect(sa2v_f48_mode != 2 && sa2v_f48_memo != 2, 1)) return t1;
                int32_t best2 = -1;
                uint32_t idx = stop_idx;
                while (idx > start_idx && (idx & 7u) != 0u) {
                    idx--;
                    const float dx = px - xs[idx], d1 = dx * dx;
                    uint32_t b1; memcpy(&b1, &d1, 4);
                    if (b1 > Tb) continue;
                    if (best2 < 0) best2 = (int32_t)idx;
                    const float dz = pz - zs[idx], d2 = d1 + dz * dz;
                    uint32_t b2; memcpy(&b2, &d2, 4);
                    if (b2 > Tb) continue;
                    const float dy = py - ys[idx], d3 = d2 + dy * dy;
                    uint32_t b3; memcpy(&b3, &d3, 4);
                    if (b3 <= Tb) return ad[idx];
                }
#if defined(__ARM_NEON)
                if (idx >= start_idx + 8u) {
                    const uint32_t boff = ch->off >> 3;
                    const float *bmnx = &sa2v_scc_bminx[boff], *bmxx = &sa2v_scc_bmaxx[boff];
                    const float32x4_t vpx = vdupq_n_f32(px), vpy = vdupq_n_f32(py), vpz = vdupq_n_f32(pz), vT = vdupq_n_f32(T);
                    static const uint32_t b0_a[4] = { 1u, 2u, 4u, 8u }, b1_a[4] = { 16u, 32u, 64u, 128u };
                    const uint32x4_t vb0 = vld1q_u32(b0_a), vb1 = vld1q_u32(b1_a);
                    while (idx >= start_idx + 8u) {
                        idx -= 8u;
                        const uint32_t bi = idx >> 3;
                        const float x0 = bmnx[bi], x1 = bmxx[bi];
                        if (px < x0) { const float d = px - x0, d2 = d * d; uint32_t db; memcpy(&db, &d2, 4); if (db > Tb) continue; }
                        else if (px > x1) { const float d = px - x1, d2 = d * d; uint32_t db; memcpy(&db, &d2, 4); if (db > Tb) continue; }
                        const float32x4_t dx0 = vsubq_f32(vpx, vld1q_f32(&xs[idx]));
                        const float32x4_t dx1 = vsubq_f32(vpx, vld1q_f32(&xs[idx + 4u]));
                        const float32x4_t d1_0 = vmulq_f32(dx0, dx0), d1_1 = vmulq_f32(dx1, dx1);
                        const uint32_t m1 = scc_neon_mask8(scc_vcle_f32(d1_0, vT), scc_vcle_f32(d1_1, vT), vb0, vb1);
                        if (!m1) continue;
                        if (best2 < 0) best2 = (int32_t)(idx + (31u - (uint32_t)__builtin_clz(m1)));
                        const float32x4_t dz0 = vsubq_f32(vpz, vld1q_f32(&zs[idx]));
                        const float32x4_t dz1 = vsubq_f32(vpz, vld1q_f32(&zs[idx + 4u]));
                        const float32x4_t d2_0 = vaddq_f32(d1_0, vmulq_f32(dz0, dz0));
                        const float32x4_t d2_1 = vaddq_f32(d1_1, vmulq_f32(dz1, dz1));
                        const float32x4_t dy0 = vsubq_f32(vpy, vld1q_f32(&ys[idx]));
                        const float32x4_t dy1 = vsubq_f32(vpy, vld1q_f32(&ys[idx + 4u]));
                        const float32x4_t d3_0 = vaddq_f32(d2_0, vmulq_f32(dy0, dy0));
                        const float32x4_t d3_1 = vaddq_f32(d2_1, vmulq_f32(dy1, dy1));
                        const uint32_t m3 = scc_neon_mask8(scc_vcle_f32(d3_0, vT), scc_vcle_f32(d3_1, vT), vb0, vb1);
                        if (m3) return ad[idx + (31u - (uint32_t)__builtin_clz(m3))];
                    }
                }
#endif
                while (idx > start_idx) {
                    idx--;
                    const float dx = px - xs[idx], d1 = dx * dx;
                    uint32_t b1; memcpy(&b1, &d1, 4);
                    if (b1 > Tb) continue;
                    if (best2 < 0) best2 = (int32_t)idx;
                    const float dz = pz - zs[idx], d2 = d1 + dz * dz;
                    uint32_t b2; memcpy(&b2, &d2, 4);
                    if (b2 > Tb) continue;
                    const float dy = py - ys[idx], d3 = d2 + dy * dy;
                    uint32_t b3; memcpy(&b3, &d3, 4);
                    if (b3 <= Tb) return ad[idx];
                }
                return best2 >= 0 ? ad[(uint32_t)best2] : ad[stop_idx - 1u];
            }
            /* neon10: 16x16 2D uniform spatial grid (O(cells in query box) instead of O(nn) linear scan; 100% bit-exact!) */
            if (start_idx == 0u && ch->grid >= 0 && T < 0x1p60f) {
                const sa2v_sc_grid *gr = &sa2v_scc_grids[ch->grid];
                const double dr = sqrt((double)T);
                const double padx = (fabs((double)px) + dr) * 1e-5 + 1e-5;
                const float lo_x = (float)((double)px - dr - padx), hi_x = (float)((double)px + dr + padx);
                const double padz = (fabs((double)pz) + dr) * 1e-5 + 1e-5;
                const float lo_z = (float)((double)pz - dr - padz), hi_z = (float)((double)pz + dr + padz);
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
                        const uint32_t c0 = (cz << 4) | cx0, c1 = (cz << 4) | cx1;
                        const uint32_t p0_ = gr->cell_off[c0], p1_ = gr->cell_off[c1 + 1u];
                        for (uint32_t p = p0_; p < p1_; p++) {
                            const uint32_t idx = gidx[p];
                            const float dx = px - xs[idx], d1 = dx * dx;
                            uint32_t b1; memcpy(&b1, &d1, 4);
                            if (b1 > Tb) continue;
                            const float dz = pz - zs[idx], d2 = d1 + dz * dz;
                            uint32_t b2; memcpy(&b2, &d2, 4);
                            if (b2 > Tb) continue;
                            const float dy = py - ys[idx], d3 = d2 + dy * dy;
                            uint32_t b3; memcpy(&b3, &d3, 4);
                            if (b3 > Tb) continue;
                            if (__builtin_expect(nh == 64u, 0)) { ovf = 1; break; }
                            hits[nh++] = (uint16_t)idx;
                        }
                    }
                    if (!ovf) {
                        for (uint32_t a_ = 1u; a_ < nh; a_++) {
                            const uint16_t v = hits[a_]; uint32_t j = a_;
                            while (j > 0u && hits[j - 1u] > v) { hits[j] = hits[j - 1u]; j--; }
                            hits[j] = v;
                        }
                        uint32_t rp = t1, stop_idx = nn;
                        int maxlev = 0;
                        *stop = 0;
                        for (uint32_t hi = 0; hi < nh; hi++) {
                            const uint32_t idx = hits[hi];
                            if (f48_scalar_safe(idx, px, py, pz, tmnx, tmxx, tmny, tmxy, tmnz, tmxz, tmask)) {
                                rp = ad[idx]; maxlev = 3; continue;
                            }
                            const int lev = ok_v12 ? f48_class_tail_soa(px, py, pz, xs[idx], ys[idx], zs[idx], b0s[idx], b1s[idx], b2s[idx], c0s[idx], c1s[idx], c2s[idx])
                                                   : f48_class_tail(g, ad[idx], px, py, pz, xs[idx], ys[idx], zs[idx]);
                            if (!lev) { stop_idx = idx; *stop = ad[idx]; break; }
                            rp = ad[idx]; maxlev = 3;
                        }
                        if (stop_idx == 0u) return t1;
                        if (maxlev == 3) return rp;
                        /* No level-3 polygon before stop_idx: find largest idx < stop_idx in X-columns [cx0..cx1] with d1 <= T */
                        const uint16_t *xidx = &sa2v_scc_xidx[gr->base];
                        int32_t best2 = -1;
                        for (uint32_t cx = cx0; cx <= cx1; cx++) {
                            uint32_t lo_ = gr->x_off[cx], hi_ = gr->x_off[cx + 1u];
                            while (hi_ > lo_) {
                                const uint32_t idx = xidx[--hi_];
                                if (idx >= stop_idx) continue;
                                if ((int32_t)idx <= best2) break;
                                const float dx = px - xs[idx], d1 = dx * dx;
                                uint32_t b1; memcpy(&b1, &d1, 4);
                                if (b1 <= Tb) { best2 = (int32_t)idx; break; }
                            }
                        }
                        return best2 >= 0 ? ad[(uint32_t)best2] : ad[stop_idx - 1u];
                    }
                }
            }
            uint32_t rp = t1; int maxlev = 0;
            uint32_t i = start_idx;
#if defined(__ARM_NEON)
            if (start_idx == 0u && ch->ok_fn && (scc_fn_ok(bx) & scc_fn_ok(by) & scc_fn_ok(bz)) && nn >= 8u) {
                static const uint32_t b0_arr[4] = { 1u, 2u, 4u, 8u };
                static const uint32_t b1_arr[4] = { 16u, 32u, 64u, 128u };
                const uint32x4_t vb0 = vld1q_u32(b0_arr), vb1 = vld1q_u32(b1_arr);
                const float32x4_t vpx = vdupq_n_f32(px), vpy = vdupq_n_f32(py), vpz = vdupq_n_f32(pz), vT = vdupq_n_f32(T);
                const uint32_t nb = nn >> 3;
                const int use_blk = (nb >= 4u && T < 0x1p60f);
                float lo_x = 0.0f, hi_x = 0.0f, lo_z = 0.0f, hi_z = 0.0f;
                const float *bmnx = NULL, *bmxx = NULL, *bmnz = NULL, *bmxz = NULL;
                if (use_blk) {
                    const double dr = sqrt((double)T);
                    const double padx = (fabs((double)px) + dr) * 1e-5 + 1e-5;
                    lo_x = (float)((double)px - dr - padx); hi_x = (float)((double)px + dr + padx);
                    const double padz = (fabs((double)pz) + dr) * 1e-5 + 1e-5;
                    lo_z = (float)((double)pz - dr - padz); hi_z = (float)((double)pz + dr + padz);
                    bmnx = &sa2v_scc_bminx[ch->off >> 3]; bmxx = &sa2v_scc_bmaxx[ch->off >> 3];
                    bmnz = &sa2v_scc_bminz[ch->off >> 3]; bmxz = &sa2v_scc_bmaxz[ch->off >> 3];
                }
                for (uint32_t bi = 0; bi < nb; ) {
                    if (use_blk && !(bi & 3u) && bi + 4u <= nb) {
                        uint32x4_t ov = vandq_u32(scc_vcge_f32(vld1q_f32(&bmxx[bi]), vdupq_n_f32(lo_x)), scc_vcle_f32(vld1q_f32(&bmnx[bi]), vdupq_n_f32(hi_x)));
                        if (maxlev == 3) ov = vandq_u32(ov, vandq_u32(scc_vcge_f32(vld1q_f32(&bmxz[bi]), vdupq_n_f32(lo_z)), scc_vcle_f32(vld1q_f32(&bmnz[bi]), vdupq_n_f32(hi_z))));
                        const uint32x2_t ovr = vorr_u32(vget_low_u32(ov), vget_high_u32(ov));
                        if (__builtin_expect((vget_lane_u32(ovr, 0) | vget_lane_u32(ovr, 1)) == 0u, 1)) {
                            if (1 >= maxlev) { rp = ad[((bi + 4u) << 3) - 1u]; maxlev = 1; }
                            bi += 4u; continue;
                        }
                    }
                    const uint32_t bj = bi++;
                    if (use_blk) {
                        if (bmxx[bj] < lo_x || bmnx[bj] > hi_x) { if (1 >= maxlev) { rp = ad[(bj << 3) + 7u]; maxlev = 1; } continue; }
                        if (maxlev == 3 && (bmxz[bj] < lo_z || bmnz[bj] > hi_z)) continue;
                    }
                    const uint32_t i0 = bj << 3;
                    const float32x4_t dx0 = vsubq_f32(vpx, vld1q_f32(&xs[i0]));
                    const float32x4_t dx1 = vsubq_f32(vpx, vld1q_f32(&xs[i0 + 4u]));
                    const float32x4_t d1_0 = vmulq_f32(dx0, dx0), d1_1 = vmulq_f32(dx1, dx1);
                    uint32_t m1 = 0u;
                    if (__builtin_expect(maxlev < 3, 0)) {
                        m1 = scc_neon_mask8(scc_vcle_f32(d1_0, vT), scc_vcle_f32(d1_1, vT), vb0, vb1);
                        if (__builtin_expect(m1 == 0u, 1)) { if (1 >= maxlev) { rp = ad[i0 + 7u]; maxlev = 1; } continue; }
                    }
                    const float32x4_t dz0 = vsubq_f32(vpz, vld1q_f32(&zs[i0]));
                    const float32x4_t dz1 = vsubq_f32(vpz, vld1q_f32(&zs[i0 + 4u]));
                    const float32x4_t d2_0 = vaddq_f32(d1_0, vmulq_f32(dz0, dz0));
                    const float32x4_t d2_1 = vaddq_f32(d1_1, vmulq_f32(dz1, dz1));
                    const float32x4_t dy0 = vsubq_f32(vpy, vld1q_f32(&ys[i0]));
                    const float32x4_t dy1 = vsubq_f32(vpy, vld1q_f32(&ys[i0 + 4u]));
                    const float32x4_t d3_0 = vaddq_f32(d2_0, vmulq_f32(dy0, dy0));
                    const float32x4_t d3_1 = vaddq_f32(d2_1, vmulq_f32(dy1, dy1));
                    const uint32_t m3 = scc_neon_mask8(scc_vcle_f32(d3_0, vT), scc_vcle_f32(d3_1, vT), vb0, vb1);
                    if (__builtin_expect(m3 == 0u, 1)) {
                        if (maxlev <= 2) { rp = ad[i0 + (31u - (uint32_t)__builtin_clz(m1))]; maxlev = 2; }
                        continue;
                    }
                    uint32_t sm = 0u;
                    if (m3 & 0x0Fu) sm |= f48_neon_safe4(i0, vpx, vpy, vpz, tmnx, tmxx, tmny, tmxy, tmnz, tmxz, tmask, vb0);
                    if (m3 & 0xF0u) sm |= f48_neon_safe4(i0 + 4u, vpx, vpy, vpz, tmnx, tmxx, tmny, tmxy, tmnz, tmxz, tmask, vb1);
                    uint32_t m3_safe = m3 & sm;
                    uint32_t m3_tail = m3 & ~m3_safe;
                    if (m3_tail && ok_v12) {
                        uint32_t pm = 0u;
                        if (m3_tail & 0x0Fu) pm |= f48_neon_proj4(i0, m3_tail & 0x0Fu, px, py, pz, xs, ys, zs, b0s, b1s, b2s, c0s, c1s, c2s);
                        if (m3_tail & 0xF0u) pm |= f48_neon_proj4(i0 + 4u, m3_tail >> 4, px, py, pz, xs, ys, zs, b0s, b1s, b2s, c0s, c1s, c2s) << 4;
                        m3_safe |= (m3_tail & pm);
                        m3_tail &= ~pm;
                    }
                    if (__builtin_expect(m3_tail == 0u, 1)) {
                        rp = ad[i0 + (31u - (uint32_t)__builtin_clz(m3_safe))]; maxlev = 3;
                        continue;
                    }
                    uint32_t last_tail3 = 0u;
                    while (m3_tail) {
                        const uint32_t k = (uint32_t)__builtin_ctz(m3_tail); m3_tail &= m3_tail - 1u;
                        const uint32_t idx = i0 + k;
                        const int lev = ok_v12 ? f48_class_tail_soa(px, py, pz, xs[idx], ys[idx], zs[idx], b0s[idx], b1s[idx], b2s[idx], c0s[idx], c1s[idx], c2s[idx])
                                               : f48_class_tail(g, ad[idx], px, py, pz, xs[idx], ys[idx], zs[idx]);
                        if (!lev) {
                            const uint32_t prev_s = m3_safe & ((1u << k) - 1u);
                            if (prev_s) {
                                const uint32_t ks = 31u - (uint32_t)__builtin_clz(prev_s);
                                if (!last_tail3 || ks >= last_tail3) { rp = ad[i0 + ks]; maxlev = 3; }
                            } else if (maxlev <= 2) {
                                const uint32_t prev2 = m1 & ((1u << k) - 1u);
                                if (prev2) { rp = ad[i0 + (31u - (uint32_t)__builtin_clz(prev2))]; maxlev = 2; }
                                else if (maxlev <= 1 && k > 0u) { rp = ad[idx - 1u]; maxlev = 1; }
                            }
                            *stop = ad[idx]; return ad[idx] == t1 ? t1 : rp;
                        }
                        rp = ad[idx]; maxlev = 3; last_tail3 = k + 1u;
                    }
                    if (m3_safe) {
                        const uint32_t ks = 31u - (uint32_t)__builtin_clz(m3_safe);
                        if (ks + 1u > last_tail3) { rp = ad[i0 + ks]; maxlev = 3; }
                    }
                }
                i = nb << 3;
            }
#endif
            for (; i < nn; i++) {
                const float v0x = xs[i], dx = px - v0x, d1 = dx * dx;
                uint32_t b1; memcpy(&b1, &d1, 4);
                if (b1 > Tb) { if (1 >= maxlev) { rp = ad[i]; maxlev = 1; } continue; }
                const float v0z = zs[i], dz = pz - v0z, d2 = d1 + dz * dz;
                uint32_t b2; memcpy(&b2, &d2, 4);
                if (b2 > Tb) { if (2 >= maxlev) { rp = ad[i]; maxlev = 2; } continue; }
                const float v0y = ys[i], dy = py - v0y, d3 = d2 + dy * dy;
                uint32_t b3; memcpy(&b3, &d3, 4);
                if (b3 > Tb) { if (2 >= maxlev) { rp = ad[i]; maxlev = 2; } continue; }
                if (f48_scalar_safe(i, px, py, pz, tmnx, tmxx, tmny, tmxy, tmnz, tmxz, tmask)) {
                    rp = ad[i]; maxlev = 3; continue;
                }
                const int lev = ok_v12 ? f48_class_tail_soa(px, py, pz, v0x, v0y, v0z, b0s[i], b1s[i], b2s[i], c0s[i], c1s[i], c2s[i])
                                       : f48_class_tail(g, ad[i], px, py, pz, v0x, v0y, v0z);
                if (!lev) { *stop = ad[i]; return ad[i] == t1 ? t1 : rp; }
                if (lev >= maxlev) { rp = ad[i]; maxlev = lev; }
            }
            *stop = 0; return rp;
        }
    }
    uint32_t t = t1, rp = t1; int maxlev = 0;
    mpf_t mp; mpr_t mr; uint32_t ni = 0; const int pf = sa2v_mesh_pf; if (pf) { mpf_init(&mp, t1); if (pf & 4) mpr_begin(&mr, t1); }
    while (t) {
        if (t + 0x3cu > esp + 8u && t < esp + 0x24u) break;               /* the node overlaps the frame slots */
        if (pf) { if (!((pf & 4) && mpr_node(g, &mr, &mp, ni, t))) (void)mpf_node(g, &mp, t); ni++; }
        const int lev = f48_class(g, t, px, py, pz, T);
        F48_STAT(lev);
        if (!lev) break;
        if (lev >= maxlev) { rp = t; maxlev = lev; }
        t = rd32(g + t);
    }
    *stop = t;
    if (pf & 4) mpr_end(&mr);
    F48_STAT(t == t1 ? 4 : rp == t1 ? 5 : 6);
    return t == t1 ? t1 : rp;
}
/* ---- integer sign tests (run.cfg coll_tri=4 / 5 / 6; chao-tick branch, 2026-11-06) ----
 * f48_class's float arithmetic is cheap on the Cortex-A9, its float COMPARES are not: every `a < 0.0f` / `d > T` is a VFP compare plus a transfer of
 * the status flags to the ARM core (~10-20 cycles of pipeline wait, ~9 per projection and 3 per triangle: most of the measured ~345 cycles per
 * triangle). f48_class_i does the same arithmetic in the same order and tests the results on their bit patterns in integer registers:
 * - d > T for a non-negative finite float T (checked once per run: else the scalar run) and d = a sum of squares (+0 or positive, finite since every
 *   coordinate passed f48_ok): both are non-negative floats, whose order is the unsigned order of their bits;
 * - opp(a, b) = (a < 0 && b > 0) || (a > 0 && b < 0) for finite a, b (every edge function is a difference of two finite products, see the exactness
 *   comment above): both non-zero (bits << 1 != 0) and the sign bits differ. -0.0 counts as zero in both forms.
 * A projection is rejected when any of its three pairs is opposite; the third edge function is always computed here (branchless, no unpredictable
 * branch on c0/c1; the arithmetic cannot trap or change state). Levels, stop and replay start are f48_run's. */
static inline int f48_nz(uint32_t b) { return (b << 1) != 0; }
static inline uint32_t f48_bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline int f48_opp_i(float a, float b) { const uint32_t x = f48_bits(a), y = f48_bits(b); return (int)(((x ^ y) >> 31) & (uint32_t)(f48_nz(x) & f48_nz(y))); }
#define F48_PROJ_I(c0e, c1e, c2e) do { \
        const float c0 = (c0e), c1 = (c1e), c2 = (c2e); \
        if (!(f48_opp_i(c1, c0) | f48_opp_i(c1, c2) | f48_opp_i(c0, c2))) return 0; \
    } while (0)
static inline __attribute__((always_inline)) int f48_class_i(const u8 *g, uint32_t t, float px, float py, float pz, uint32_t Tb) {
    const u8 *n = g + t;
    const uint32_t b0x = rd32(n + 0x18), b0y = rd32(n + 0x1c), b0z = rd32(n + 0x20);
    if (!f48_ok(b0x)) return 0;
    const float v0x = f48_f(b0x);
    const float dx = px - v0x, d1 = dx * dx;
    if (f48_bits(d1) > Tb) return 1;
    if (!f48_ok(b0z)) return 0;
    const float v0z = f48_f(b0z);
    const float dz = pz - v0z, d2 = d1 + dz * dz;
    if (f48_bits(d2) > Tb) return 2;
    if (!f48_ok(b0y)) return 0;
    const float v0y = f48_f(b0y);
    const float dy = py - v0y, d3 = d2 + dy * dy;
    if (f48_bits(d3) > Tb) return 2;
    const uint32_t b1x = rd32(n + 0x24), b1y = rd32(n + 0x28), b1z = rd32(n + 0x2c);
    const uint32_t b2x = rd32(n + 0x30), b2y = rd32(n + 0x34), b2z = rd32(n + 0x38);
    if (!(f48_ok(b1x) & f48_ok(b1y) & f48_ok(b1z) & f48_ok(b2x) & f48_ok(b2y) & f48_ok(b2z))) return 0;
    const float v1x = f48_f(b1x), v1y = f48_f(b1y), v1z = f48_f(b1z), v2x = f48_f(b2x), v2y = f48_f(b2y), v2z = f48_f(b2z);
    F48_PROJ_I((v1x - v0x) * (py - v0y) - (v1y - v0y) * (px - v0x),
               (py - v1y) * (v2x - v1x) - (v2y - v1y) * (px - v1x),
               (py - v2y) * (v0x - v2x) - (px - v2x) * (v0y - v2y));
    F48_PROJ_I((pz - v0z) * (v1y - v0y) - (v1z - v0z) * (py - v0y),
               (v2y - v1y) * (pz - v1z) - (py - v1y) * (v2z - v1z),
               (v0y - v2y) * (pz - v2z) - (py - v2y) * (v0z - v2z));
    F48_PROJ_I((v1z - v0z) * (px - v0x) - (v1x - v0x) * (pz - v0z),
               (px - v1x) * (v2z - v1z) - (pz - v1z) * (v2x - v1x),
               (px - v2x) * (v0z - v2z) - (v0x - v2x) * (pz - v2z));
    return 3;
}
static __attribute__((noinline)) uint32_t f48_run_i(const u8 *g, uint32_t t1, uint32_t edi, uint32_t esp, float T, uint32_t *stop) {
    const uint32_t Tb = f48_bits(T);
    if (Tb >= 0x7F800000u) return f48_run(g, t1, edi, esp, T, stop);   /* negative / NaN / infinite threshold: float compares */
    const uint32_t bx = rd32(g + edi), by = rd32(g + edi + 4), bz = rd32(g + edi + 8);
    *stop = t1;
    if (!(f48_ok(bx) & f48_ok(by) & f48_ok(bz))) return t1;
    if (edi + 0xcu > esp + 8u && edi < esp + 0x24u) return t1;
    const float px = f48_f(bx), py = f48_f(by), pz = f48_f(bz);
    uint32_t t = t1, rp = t1; int maxlev = 0;
    while (t) {
        if (t + 0x3cu > esp + 8u && t < esp + 0x24u) break;
        const int lev = f48_class_i(g, t, px, py, pz, Tb);
        F48_STAT(lev);
        if (!lev) break;
        if (lev >= maxlev) { rp = t; maxlev = lev; }
        t = rd32(g + t);
    }
    *stop = t;
    F48_STAT(t == t1 ? 4 : rp == t1 ? 5 : 6);
    return t == t1 ? t1 : rp;
}
/* ---- batched classification (run.cfg coll_tri=1 / 2; chao-tick branch, 2026-11-06) ----
 * Vita measurement (TICKPROF v2, evidence/chaotick2-1106-0156): 0x48C5E0 costs 1.0 ms per Neutral garden tick (13 calls, ~77 us each, ~99 triangles
 * per call = ~0.78 us = ~345 cycles per triangle: the scalar VFP chain of f48_class is latency bound). f48_run_b classifies FOUR triangles at a time
 * in 4-lane float vectors (NEON on the Vita, SSE2 on the host tests) with EXACTLY the operations, operand order and association of f48_class
 * (separate multiply and add/subtract, no fused multiply-add, round to nearest; every coordinate is 0 or in 2^-40..2^62 (f48_ok) so no operation
 * leaves float's normal range and NEON's flush-to-zero never matters; lanes whose coordinates fail f48_ok are masked out by the same priority
 * chain as the scalar early returns). The levels, the stop node and the replay start are the scalar function's, so the exact code is untouched.
 * Modes (sa2v_f48_mode): 0 = scalar f48_run (default, unchanged), 1 = batched, 2 = verify (both run on the same inputs, the scalar result is
 * used, mismatches counted and the first ones logged by F48 lines), 3 = scalar timed (A/B). */
#if defined(__ARM_NEON)
#include <arm_neon.h>
typedef float32x4_t v4f; typedef uint32x4_t v4u;
#define V4_OK 1
static inline v4f v_ldf(const uint32_t *p) { return vreinterpretq_f32_u32(vld1q_u32(p)); }
static inline v4u v_ldu(const uint32_t *p) { return vld1q_u32(p); }
static inline v4f v_set1f(float f) { return vdupq_n_f32(f); }
static inline v4f v_sub(v4f a, v4f b) { return vsubq_f32(a, b); }
static inline v4f v_add(v4f a, v4f b) { return vaddq_f32(a, b); }
static inline v4f v_mul(v4f a, v4f b) { return vmulq_f32(a, b); }
static inline v4u v_gt(v4f a, v4f b) { return scc_vcgt_f32(a, b); }
static inline v4u v_lt(v4f a, v4f b) { return scc_vclt_f32(a, b); }
static inline v4u v_and(v4u a, v4u b) { return vandq_u32(a, b); }
static inline v4u v_or(v4u a, v4u b) { return vorrq_u32(a, b); }
static inline v4u v_not(v4u a) { return vmvnq_u32(a); }
static inline v4u v_sel(v4u m, v4u a, v4u b) { return vbslq_u32(m, a, b); }
static inline v4u v_ok(v4u b) {   /* f48_ok: m = b << 1; m == 0 || m - 87<<24 < 102<<24 (unsigned) */
    const v4u m = vshlq_n_u32(b, 1);
    return v_or(vceqq_u32(m, vdupq_n_u32(0)), vcltq_u32(vsubq_u32(m, vdupq_n_u32(87u << 24)), vdupq_n_u32(102u << 24)));
}
static inline v4u v_c(uint32_t c) { return vdupq_n_u32(c); }
static inline void v_stu(uint32_t *p, v4u v) { vst1q_u32(p, v); }
#elif defined(__SSE2__)
#include <emmintrin.h>
typedef __m128 v4f; typedef __m128i v4u;
#define V4_OK 1
static inline v4f v_ldf(const uint32_t *p) { return _mm_loadu_ps((const float *)p); }
static inline v4u v_ldu(const uint32_t *p) { return _mm_loadu_si128((const __m128i *)p); }
static inline v4f v_set1f(float f) { return _mm_set1_ps(f); }
static inline v4f v_sub(v4f a, v4f b) { return _mm_sub_ps(a, b); }
static inline v4f v_add(v4f a, v4f b) { return _mm_add_ps(a, b); }
static inline v4f v_mul(v4f a, v4f b) { return _mm_mul_ps(a, b); }
static inline v4u v_gt(v4f a, v4f b) { return _mm_castps_si128(_mm_cmpgt_ps(a, b)); }
static inline v4u v_lt(v4f a, v4f b) { return _mm_castps_si128(_mm_cmplt_ps(a, b)); }
static inline v4u v_and(v4u a, v4u b) { return _mm_and_si128(a, b); }
static inline v4u v_or(v4u a, v4u b) { return _mm_or_si128(a, b); }
static inline v4u v_not(v4u a) { return _mm_xor_si128(a, _mm_set1_epi32(-1)); }
static inline v4u v_sel(v4u m, v4u a, v4u b) { return _mm_or_si128(_mm_and_si128(m, a), _mm_andnot_si128(m, b)); }
static inline v4u v_ok(v4u b) {
    const v4u m = _mm_slli_epi32(b, 1), bias = _mm_set1_epi32((int)0x80000000u);
    const v4u z = _mm_cmpeq_epi32(m, _mm_setzero_si128());
    const v4u d = _mm_sub_epi32(m, _mm_set1_epi32((int)(87u << 24)));
    const v4u lt = _mm_cmplt_epi32(_mm_xor_si128(d, bias), _mm_xor_si128(_mm_set1_epi32((int)(102u << 24)), bias));   /* unsigned d < 102<<24 */
    return _mm_or_si128(z, lt);
}
static inline v4u v_c(uint32_t c) { return _mm_set1_epi32((int)c); }
static inline void v_stu(uint32_t *p, v4u v) { _mm_storeu_si128((__m128i *)p, v); }
#endif
int sa2v_f48_mode;   /* run.cfg coll_tri: 0 scalar, 1 batched, 2 verify, 3 scalar timed, 4 integer sign tests, 5 verify int vs scalar, 6 int timed */
int sa2v_f48_memo;   /* run.cfg coll_memo: 0 off, 1 on, 2 verify (the call memo before sub_48c5e0 below) */
uint64_t sa2v_f48m_stat[9];   /* 8 verify mismatches in the status word only; 0 calls seen (memo on), 1 hits (replayed or verified), 2 stored on a miss, 3 uncacheable, 4 verify mismatches, 5 first mismatches logged, 6 mesh nodes digested, 7 loop nodes saved by hits */
static char f48m_msg[4][200];
#ifndef __arm__
static void f48m_sink(const char *l) { fprintf(stderr, "%s\n", l); }
void sa2v_f48_dump(void (*)(const char *));
static void f48m_atexit(void) { if (sa2v_f48_memo || sa2v_f48_mode) sa2v_f48_dump(f48m_sink); }
__attribute__((constructor)) static void f48m_env(void) { const char *e = getenv("SA2V_COLL_MEMO"); if (e) sa2v_f48_memo = atoi(e); e = getenv("SA2V_COLL_TRI"); if (e) sa2v_f48_mode = atoi(e); if (sa2v_f48_memo || sa2v_f48_mode) atexit(f48m_atexit); }   /* host tests */
#endif
#ifdef V4_OK
static inline v4u v_opp(v4f a, v4f b, v4f z) { return v_or(v_and(v_lt(a, z), v_gt(b, z)), v_and(v_gt(a, z), v_lt(b, z))); }
/* levels of up to 4 triangles (nodes at node[0..n-1]; lanes >= n are padding): same result as f48_class per lane */
static inline void f48_class4(const u8 *g, const uint32_t *node, unsigned n, float px, float py, float pz, float T, uint32_t *lev) {
    uint32_t w[9][4] __attribute__((aligned(16)));
    for (unsigned i = 0; i < 4; i++) {
        const u8 *nd = g + (i < n ? node[i] : node[0]);
        for (unsigned k = 0; k < 9; k++) w[k][i] = rd32(nd + 0x18 + 4 * k);
    }
    const v4f X = v_set1f(px), Y = v_set1f(py), Z = v_set1f(pz), TT = v_set1f(T), zero = v_set1f(0.0f);
    const v4u okx = v_ok(v_ldu(w[0])), okz = v_ok(v_ldu(w[2])), oky = v_ok(v_ldu(w[1]));
    const v4u okr = v_and(v_and(v_and(v_ok(v_ldu(w[3])), v_ok(v_ldu(w[4]))), v_and(v_ok(v_ldu(w[5])), v_ok(v_ldu(w[6])))), v_and(v_ok(v_ldu(w[7])), v_ok(v_ldu(w[8]))));
    const v4f v0x = v_ldf(w[0]), v0y = v_ldf(w[1]), v0z = v_ldf(w[2]), v1x = v_ldf(w[3]), v1y = v_ldf(w[4]), v1z = v_ldf(w[5]),
              v2x = v_ldf(w[6]), v2y = v_ldf(w[7]), v2z = v_ldf(w[8]);
    const v4f dx = v_sub(X, v0x), d1 = v_mul(dx, dx);
    const v4f dz = v_sub(Z, v0z), d2 = v_add(d1, v_mul(dz, dz));
    const v4f dy = v_sub(Y, v0y), d3 = v_add(d2, v_mul(dy, dy));
    const v4u g1 = v_gt(d1, TT), g2 = v_gt(d2, TT), g3 = v_gt(d3, TT);
    /* plane xy */
    const v4f a0 = v_sub(v_mul(v_sub(v1x, v0x), v_sub(Y, v0y)), v_mul(v_sub(v1y, v0y), v_sub(X, v0x)));
    const v4f a1 = v_sub(v_mul(v_sub(Y, v1y), v_sub(v2x, v1x)), v_mul(v_sub(v2y, v1y), v_sub(X, v1x)));
    const v4f a2 = v_sub(v_mul(v_sub(Y, v2y), v_sub(v0x, v2x)), v_mul(v_sub(X, v2x), v_sub(v0y, v2y)));
    /* plane yz */
    const v4f b0 = v_sub(v_mul(v_sub(Z, v0z), v_sub(v1y, v0y)), v_mul(v_sub(v1z, v0z), v_sub(Y, v0y)));
    const v4f b1 = v_sub(v_mul(v_sub(v2y, v1y), v_sub(Z, v1z)), v_mul(v_sub(Y, v1y), v_sub(v2z, v1z)));
    const v4f b2 = v_sub(v_mul(v_sub(v0y, v2y), v_sub(Z, v2z)), v_mul(v_sub(Y, v2y), v_sub(v0z, v2z)));
    /* plane zx */
    const v4f c0 = v_sub(v_mul(v_sub(v1z, v0z), v_sub(X, v0x)), v_mul(v_sub(v1x, v0x), v_sub(Z, v0z)));
    const v4f c1 = v_sub(v_mul(v_sub(X, v1x), v_sub(v2z, v1z)), v_mul(v_sub(Z, v1z), v_sub(v2x, v1x)));
    const v4f c2 = v_sub(v_mul(v_sub(X, v2x), v_sub(v0z, v2z)), v_mul(v_sub(v0x, v2x), v_sub(Z, v2z)));
    const v4u oppA = v_or(v_or(v_opp(a1, a0, zero), v_opp(a1, a2, zero)), v_opp(a0, a2, zero));
    const v4u oppB = v_or(v_or(v_opp(b1, b0, zero), v_opp(b1, b2, zero)), v_opp(b0, b2, zero));
    const v4u oppC = v_or(v_or(v_opp(c1, c0, zero), v_opp(c1, c2, zero)), v_opp(c0, c2, zero));
    const v4u all_reject = v_and(v_and(oppA, oppB), oppC);   /* a projection is rejected when one of its pairs is opposite */
    v4u L = v_sel(all_reject, v_c(3), v_c(0));
    L = v_sel(okr, L, v_c(0));
    L = v_sel(g3, v_c(2), L);
    L = v_sel(oky, L, v_c(0));
    L = v_sel(g2, v_c(2), L);
    L = v_sel(okz, L, v_c(0));
    L = v_sel(g1, v_c(1), L);
    L = v_sel(okx, L, v_c(0));
    uint32_t out[4] __attribute__((aligned(16)));
    v_stu(out, L);
    for (unsigned i = 0; i < 4; i++) lev[i] = out[i];
}
static __attribute__((noinline)) uint32_t f48_run_b(const u8 *g, uint32_t t1, uint32_t edi, uint32_t esp, float T, uint32_t *stop) {
    const uint32_t bx = rd32(g + edi), by = rd32(g + edi + 4), bz = rd32(g + edi + 8);
    *stop = t1;
    if (!(f48_ok(bx) & f48_ok(by) & f48_ok(bz))) return t1;
    if (edi + 0xcu > esp + 8u && edi < esp + 0x24u) return t1;
    const float px = f48_f(bx), py = f48_f(by), pz = f48_f(bz);
    uint32_t t = t1, rp = t1; int maxlev = 0;
    while (t) {
        uint32_t node[4], lev[4]; unsigned n = 0; uint32_t tt = t; int ovl = 0;
        while (n < 4 && tt) {
            if (tt + 0x3cu > esp + 8u && tt < esp + 0x24u) { ovl = 1; break; }   /* the node overlaps the frame slots */
            node[n++] = tt; tt = rd32(g + tt);
        }
        if (n) {
            f48_class4(g, node, n, px, py, pz, T, lev);
            for (unsigned i = 0; i < n; i++) {
                F48_STAT(lev[i]);
                if (!lev[i]) { *stop = node[i]; F48_STAT(node[i] == t1 ? 4 : rp == t1 ? 5 : 6); return node[i] == t1 ? t1 : rp; }
                if ((int)lev[i] >= maxlev) { rp = node[i]; maxlev = (int)lev[i]; }
            }
        }
        t = tt;
        if (ovl) break;
    }
    *stop = t;
    F48_STAT(t == t1 ? 4 : rp == t1 ? 5 : 6);
    return t == t1 ? t1 : rp;
}
#endif /* V4_OK */
/* counters / timers (F48 line at exit) */
uint64_t sa2v_f48_stat[8];   /* 0 calls (batched or verify), 1 verify mismatches, 2 triangles skipped by the batched path (stop - start chain not counted: calls with a run), 3 scalar ns, 4 batch ns, 5 timed scalar calls, 6 first-mismatch logged */
#if defined(__arm__)
extern uint64_t sa2v_plat_mono_us(void);
static inline uint64_t f48_ns(void) { return sa2v_plat_mono_us() * 1000u; }
#else
#include <time.h>
static inline uint64_t f48_ns(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec; }
#endif
static char f48_msg[8][160];
static inline uint32_t f48_sel(const u8 *g, uint32_t t1, uint32_t edi, uint32_t esp, float T, uint32_t *stop) {
    switch (sa2v_f48_mode) {
#ifdef V4_OK
    case 1: sa2v_f48_stat[0]++; return f48_run_b(g, t1, edi, esp, T, stop);
    case 2: {
        uint32_t stop_a = 0, stop_b = 0;
        const uint64_t a0 = f48_ns();
        const uint32_t ra = f48_run(g, t1, edi, esp, T, &stop_a);
        const uint64_t a1 = f48_ns();
        const uint32_t rb = f48_run_b(g, t1, edi, esp, T, &stop_b);
        const uint64_t a2 = f48_ns();
        sa2v_f48_stat[0]++; sa2v_f48_stat[3] += a1 - a0; sa2v_f48_stat[4] += a2 - a1; sa2v_f48_stat[5]++;
        if (ra != rb || stop_a != stop_b) {
            sa2v_f48_stat[1]++;
            if (sa2v_f48_stat[6] < 8) { snprintf(f48_msg[sa2v_f48_stat[6]], sizeof f48_msg[0], "F48 MISMATCH start %x scalar r %x stop %x batch r %x stop %x probe %x", t1, ra, stop_a, rb, stop_b, edi); sa2v_f48_stat[6]++; }
        }
        *stop = stop_a; return ra;
    }
#endif
    case 4: return f48_run_i(g, t1, edi, esp, T, stop);
    case 5: {   /* verify: integer-sign run vs the scalar run on the same inputs, scalar result used */
        uint32_t stop_a = 0, stop_b = 0;
        const uint64_t a0 = f48_ns();
        const uint32_t ra = f48_run(g, t1, edi, esp, T, &stop_a);
        const uint64_t a1 = f48_ns();
        const uint32_t rb = f48_run_i(g, t1, edi, esp, T, &stop_b);
        const uint64_t a2 = f48_ns();
        sa2v_f48_stat[0]++; sa2v_f48_stat[3] += a1 - a0; sa2v_f48_stat[4] += a2 - a1; sa2v_f48_stat[5]++;
        if (ra != rb || stop_a != stop_b) {
            sa2v_f48_stat[1]++;
            if (sa2v_f48_stat[6] < 8) { snprintf(f48_msg[sa2v_f48_stat[6]], sizeof f48_msg[0], "F48 MISMATCH(int) start %x scalar r %x stop %x int r %x stop %x probe %x", t1, ra, stop_a, rb, stop_b, edi); sa2v_f48_stat[6]++; }
        }
        *stop = stop_a; return ra;
    }
    case 6: {   /* integer-sign run, timed */
        const uint64_t a0 = f48_ns();
        const uint32_t r = f48_run_i(g, t1, edi, esp, T, stop);
        sa2v_f48_stat[4] += f48_ns() - a0; sa2v_f48_stat[5]++;
        return r;
    }
    case 3: {
        const uint64_t a0 = f48_ns();
        const uint32_t r = f48_run(g, t1, edi, esp, T, stop);
        sa2v_f48_stat[3] += f48_ns() - a0; sa2v_f48_stat[5]++;
        return r;
    }
    default: return f48_run(g, t1, edi, esp, T, stop);
    }
}
/* the F48 line (run.cfg coll_tri=1|2|3), printed at exit with the other native lines; nothing when the mode is 0 */
void sa2v_f48_dump(void (*sink)(const char *)) {
    if (sa2v_f48_memo && sink) {
        char b[360];
        snprintf(b, sizeof b, "F48MEMO coll_memo mode %d: calls %llu hits %llu stored %llu uncacheable %llu verify mismatches %llu (status-word-only %llu) | mesh nodes digested %llu, loop nodes saved by hits %llu",
                 sa2v_f48_memo, (unsigned long long)sa2v_f48m_stat[0], (unsigned long long)sa2v_f48m_stat[1], (unsigned long long)sa2v_f48m_stat[2], (unsigned long long)sa2v_f48m_stat[3],
                 (unsigned long long)sa2v_f48m_stat[4], (unsigned long long)sa2v_f48m_stat[8], (unsigned long long)sa2v_f48m_stat[6], (unsigned long long)sa2v_f48m_stat[7]);
        sink(b);
        for (unsigned i = 0; i < sa2v_f48m_stat[5] && i < 4; i++) sink(f48m_msg[i]);
    }
    if (!sa2v_f48_mode || !sink) return;
    char b[400];
    const uint64_t n = sa2v_f48_stat[5] ? sa2v_f48_stat[5] : 1;
    snprintf(b, sizeof b, "F48 coll_tri mode %d: calls %llu verify mismatches %llu | timed calls %llu: scalar run %.2f us/call, batched / integer run %.2f us/call (clock reads included)",
             sa2v_f48_mode, (unsigned long long)sa2v_f48_stat[0], (unsigned long long)sa2v_f48_stat[1], (unsigned long long)sa2v_f48_stat[5],
             (double)sa2v_f48_stat[3] / 1e3 / (double)n, (double)sa2v_f48_stat[4] / 1e3 / (double)n);
    sink(b);
    for (unsigned i = 0; i < sa2v_f48_stat[6] && i < 8; i++) sink(f48_msg[i]);
}
/* in body_48c5e0: the run state, and the hook at 0x48C687 (ESI = the triangle; x[0] = Z, x[1] = T) */
#define F48_DECL int f48_replay = 0; uint32_t f48_stop = 0;
#define F48_HOOK \
    if (f48_replay) { if (esi == f48_stop) f48_replay = 0; } \
    else if (p24 && x[0] == 0.0 && (double)(float)x[1] == x[1] && (rd16z(s + N_CW) & 0xC00u) == 0) { \
        const uint32_t r_ = f48_sel(g, esi, edi, esp, (float)x[1], &f48_stop); \
        if (f48_stop != esi) { \
            if (__builtin_expect(sa2v_f48_mode != 2 && sa2v_f48_memo != 2, 1)) { \
                esi = f48_stop; wr32((gp(g, esp) + 0x8), esi); \
                if (!esi) { fl_z = 1; fl_s = 0; goto L_48ce2d; } \
            } else { f48_replay = 1; esi = r_; wr32((gp(g, esp) + 0x8), esi); } \
        } \
    }

/* ==== generated by tools/x87sem/difftest/logic2_native_gen.sh (do not edit below; regenerate) ==== */
#include "sa2v_r24x.h"   /* r24x: fast exact PC24 rounding of the bodies below (tools/r24x/patch.py) */
static inline __attribute__((always_inline)) int body_426d50(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(, r24x_xd, , 0)
        L_426d50: COVX(0x426d50);
        /* 426d50 sub esp, 0xc */
        const uint32_t t0 = (uint32_t)(esp - 0xcu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 426d53 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 426d58 fld dword ptr [eax + 0x4] */
        const double t2 = (double)ldf((gp(g, eax) + 0x4));
        /* 426d5b fmul dword ptr [ecx + 0x4] */
        const double t3 = RX(t2 * (double)ldf((gp(g, ecx) + 0x4)));
        /* 426d5e fld dword ptr [eax] */
        const double t4 = (double)ldf(gp(g, eax));
        /* 426d60 fmul dword ptr [ecx] */
        const double t5 = RX(t4 * (double)ldf(gp(g, ecx)));
        /* 426d62 faddp st(1), st */
        const double t6 = RX(t3 + t5);
        /* 426d64 fld dword ptr [eax + 0x8] */
        const double t7 = (double)ldf((gp(g, eax) + 0x8));
        /* 426d67 fmul dword ptr [ecx + 0x8] */
        const double t8 = RX(t7 * (double)ldf((gp(g, ecx) + 0x8)));
        /* 426d6a faddp st(1), st */
        const double t9 = RX(t6 + t8);
        /* 426d6c fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t9);
        /* 426d6f fld dword ptr [eax + 0x10] */
        const double t10 = (double)ldf((gp(g, eax) + 0x10));
        /* 426d72 fmul dword ptr [ecx] */
        const double t11 = RX(t10 * (double)ldf(gp(g, ecx)));
        /* 426d74 fld dword ptr [eax + 0x14] */
        const double t12 = (double)ldf((gp(g, eax) + 0x14));
        /* 426d77 fmul dword ptr [ecx + 0x4] */
        const double t13 = RX(t12 * (double)ldf((gp(g, ecx) + 0x4)));
        /* 426d7a faddp st(1), st */
        const double t14 = RX(t11 + t13);
        /* 426d7c fld dword ptr [eax + 0x18] */
        const double t15 = (double)ldf((gp(g, eax) + 0x18));
        /* 426d7f fmul dword ptr [ecx + 0x8] */
        const double t16 = RX(t15 * (double)ldf((gp(g, ecx) + 0x8)));
        /* 426d82 faddp st(1), st */
        const double t17 = RX(t14 + t16);
        /* 426d84 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t17);
        /* 426d88 fld dword ptr [eax + 0x20] */
        const double t18 = (double)ldf((gp(g, eax) + 0x20));
        /* 426d8b fmul dword ptr [ecx] */
        const double t19 = RX(t18 * (double)ldf(gp(g, ecx)));
        /* 426d8d fld dword ptr [eax + 0x24] */
        const double t20 = (double)ldf((gp(g, eax) + 0x24));
        /* 426d90 fmul dword ptr [ecx + 0x4] */
        const double t21 = RX(t20 * (double)ldf((gp(g, ecx) + 0x4)));
        /* 426d93 faddp st(1), st */
        const double t22 = RX(t19 + t21);
        /* 426d95 fld dword ptr [eax + 0x28] */
        const double t23 = (double)ldf((gp(g, eax) + 0x28));
        /* 426d98 fmul dword ptr [ecx + 0x8] */
        const double t24 = RX(t23 * (double)ldf((gp(g, ecx) + 0x8)));
        /* 426d9b faddp st(1), st */
        const double t25 = RX(t22 + t24);
        /* 426d9d fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t25);
        /* 426da1 fld dword ptr [eax + 0xc] */
        const double t26 = (double)ldf((gp(g, eax) + 0xc));
        /* 426da4 fadd dword ptr [esp] */
        const double t27 = RX(t26 + (double)ldf(gp(g, esp)));
        /* 426da7 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t27);
        /* 426daa fld dword ptr [eax + 0x1c] */
        const double t28 = (double)ldf((gp(g, eax) + 0x1c));
        /* 426dad fadd dword ptr [esp + 0x4] */
        const double t29 = RX(t28 + (double)ldf((gp(g, esp) + 0x4)));
        /* 426db1 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t29);
        /* 426db5 fld dword ptr [eax + 0x2c] */
        const double t30 = (double)ldf((gp(g, eax) + 0x2c));
        /* 426db8 fadd dword ptr [esp + 0x8] */
        const double t31 = RX(t30 + (double)ldf((gp(g, esp) + 0x8)));
        /* 426dbc fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t31);
        /* 426dc0 fld dword ptr [esp] */
        const double t32 = (double)ldf(gp(g, esp));
        /* 426dc3 fstp dword ptr [edx] */
        XSTF(gp(g, edx), (float)t32);
        /* 426dc5 fld dword ptr [esp + 0x4] */
        const double t33 = (double)ldf((gp(g, esp) + 0x4));
        /* 426dc9 fstp dword ptr [edx + 0x4] */
        XSTF((gp(g, edx) + 0x4), (float)t33);
        /* 426dcc fld dword ptr [esp + 0x8] */
        const double t34 = (double)ldf((gp(g, esp) + 0x8));
        /* 426dd0 fstp dword ptr [edx + 0x8] */
        XSTF((gp(g, edx) + 0x8), (float)t34);
        /* 426dd3 add esp, 0xc */
        const uint32_t t35 = (uint32_t)(esp + 0xcu);
        esp = t35;
        /* 426dd6 ret  */
        esp += 4;
        goto out;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_426d50)
void *sub_426d50(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x426D50U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    R24X_WRAP(body_426d50);
    NCOUNT(sa2v_native_logic2_calls[0]);
    return memory;
}
static inline __attribute__((always_inline)) int body_48c5e0(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(case 1: goto R24X_L_1; case 2: goto R24X_L_2; case 3: goto R24X_L_3; case 4: goto R24X_L_4; case 5: goto R24X_L_5; case 6: goto R24X_L_6; case 7: goto R24X_L_7; case 8: goto R24X_L_8; case 9: goto R24X_L_9; case 10: goto R24X_L_10; case 11: goto R24X_L_11; case 12: goto R24X_L_12; case 13: goto R24X_L_13; case 14: goto R24X_L_14; case 15: goto R24X_L_15; case 16: goto R24X_L_16; case 17: goto R24X_L_17; case 18: goto R24X_L_18; case 19: goto R24X_L_19; case 20: goto R24X_L_20; case 21: goto R24X_L_21;, r24x_xd, , 0)
    F48_DECL
        L_48c5e0: COVX(0x48c5e0);
        /* 48c5e0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; XW32(gp(g, esp), t0);
        /* 48c5e1 mov ebp, esp */
        ebp = esp;
        /* 48c5e3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 48c5e6 sub esp, 0x40 */
        const uint32_t t2 = (uint32_t)(esp - 0x40u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 48c5e9 xor ecx, ecx */
        ecx = 0u;
        /* 48c5eb mov dword ptr [edi + 0xc], ecx */
        XW32((gp(g, edi) + 0xc), ecx);
        /* 48c5ee mov dword ptr [edi + 0x2c], ecx */
        XW32((gp(g, edi) + 0x2c), ecx);
        /* 48c5f1 mov dword ptr [edi + 0x4c], ecx */
        XW32((gp(g, edi) + 0x4c), ecx);
        /* 48c5f4 mov dword ptr [edi + 0x6c], ecx */
        XW32((gp(g, edi) + 0x6c), ecx);
        /* 48c5f7 mov dword ptr [edi + 0x8c], ecx */
        XW32((gp(g, edi) + 0x8c), ecx);
        /* 48c5fd mov dword ptr [edi + 0xac], ecx */
        XW32((gp(g, edi) + 0xac), ecx);
        /* 48c603 fld dword ptr [edi] */
        const double t4 = (double)ldf(gp(g, edi));
        /* 48c605 fld qword ptr [0x905b98] */
        const double t5 = ldd(g + (uint32_t)(0x905b98u));
        /* 48c60b push ebx */
        const uint32_t t6 = ebx;
        esp -= 4; XW32(gp(g, esp), t6);
        /* 48c60c fadd st(1), st */
        const double t7 = RX(t4 + t5);
        /* 48c60e push esi */
        const uint32_t t8 = esi;
        esp -= 4; XW32(gp(g, esp), t8);
        /* 48c60f fxch st(1) */
        /* 48c611 mov dword ptr [esp + 0x10], ecx */
        XW32((gp(g, esp) + 0x10), ecx);
        /* 48c615 fstp dword ptr [edi + 0x1c] */
        XSTF((gp(g, edi) + 0x1c), (float)t7);
        /* 48c618 fld dword ptr [edi] */
        const double t9 = (double)ldf(gp(g, edi));
        /* 48c61a fsub st, st(1) */
        const double t10 = RX(t9 - t5);
        /* 48c61c fstp dword ptr [edi + 0x3c] */
        XSTF((gp(g, edi) + 0x3c), (float)t10);
        /* 48c61f fld dword ptr [edi + 0x4] */
        const double t11 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c622 fadd st, st(1) */
        const double t12 = RX(t11 + t5);
        /* 48c624 fstp dword ptr [edi + 0x5c] */
        XSTF((gp(g, edi) + 0x5c), (float)t12);
        /* 48c627 fld dword ptr [edi + 0x4] */
        const double t13 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c62a fsub st, st(1) */
        const double t14 = RX(t13 - t5);
        /* 48c62c fstp dword ptr [edi + 0x7c] */
        XSTF((gp(g, edi) + 0x7c), (float)t14);
        /* 48c62f fld dword ptr [edi + 0x8] */
        const double t15 = (double)ldf((gp(g, edi) + 0x8));
        /* 48c632 fadd st, st(1) */
        const double t16 = RX(t15 + t5);
        /* 48c634 fstp dword ptr [edi + 0x9c] */
        XSTF((gp(g, edi) + 0x9c), (float)t16);
        /* 48c63a fsubr dword ptr [edi + 0x8] */
        const double t17 = RX((double)ldf((gp(g, edi) + 0x8)) - t5);
        /* 48c63d fstp dword ptr [edi + 0xbc] */
        XSTF((gp(g, edi) + 0xbc), (float)t17);
        /* 48c643 mov eax, dword ptr [0x1a5a400] */
        eax = rd32(g + (uint32_t)(0x1a5a400u));
        /* 48c648 cmp eax, ecx */
        const uint32_t t18 = eax;
        const uint32_t t19 = ecx;
        /* 48c64a je 0x48c65b */
        if (t18 == t19) {
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_48c65b;
        }
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_48c64c;
        L_48c65b: COVX(0x48c65b);
        /* 48c65b xor eax, eax */
        eax = 0u;
        /* 48c65d pop esi */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        esi = t20;
        /* 48c65e pop ebx */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        ebx = t21;
        /* 48c65f mov esp, ebp */
        esp = ebp;
        /* 48c661 pop ebp */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        ebp = t22;
        /* 48c662 ret  */
        esp += 4;
        goto out;
        L_48c64c: COVX(0x48c64c);
        /* 48c64c lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_48c650;
        L_48c650: COVX(0x48c650);
        /* 48c650 cmp dword ptr [eax + 0x8], edx */
        const uint32_t t23 = rd32((gp(g, eax) + 0x8));
        const uint32_t t24 = edx;
        /* 48c653 je 0x48c663 */
        if (t23 == t24) {
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_48c663;
        }
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_48c655;
        L_48c663: COVX(0x48c663);
        /* 48c663 mov esi, dword ptr [eax + 0x10] */
        esi = rd32((gp(g, eax) + 0x10));
        /* 48c666 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 48c669 mov dword ptr [esp + 0x8], esi */
        XW32((gp(g, esp) + 0x8), esi);
        /* 48c66d mov dword ptr [esp + 0x14], eax */
        XW32((gp(g, esp) + 0x14), eax);
        /* 48c671 cmp esi, ecx */
        const uint32_t t25 = esi;
        const uint32_t t26 = ecx;
        /* 48c673 je 0x48ce31 */
        if (t25 == t26) {
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_48ce31;
        }
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_48c679;
        L_48c655: COVX(0x48c655);
        /* 48c655 mov eax, dword ptr [eax] */
        eax = rd32(gp(g, eax));
        /* 48c657 cmp eax, ecx */
        const uint32_t t27 = eax;
        const uint32_t t28 = ecx;
        /* 48c659 jne 0x48c650 */
        if (t27 != t28) {
        fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
        R24X_LOOPCHK();
        goto L_48c650;
        }
        fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
        R24X_LOOPCHK();
        goto L_48c65b;
        L_48ce31: COVX(0x48ce31);
        /* 48ce31 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 48ce35 pop esi */
        const uint32_t t29 = rd32(gp(g, esp));
        esp += 4;
        esi = t29;
        /* 48ce36 pop ebx */
        const uint32_t t30 = rd32(gp(g, esp));
        esp += 4;
        ebx = t30;
        /* 48ce37 mov esp, ebp */
        esp = ebp;
        /* 48ce39 pop ebp */
        const uint32_t t31 = rd32(gp(g, esp));
        esp += 4;
        ebp = t31;
        /* 48ce3a ret  */
        esp += 4;
        goto out;
        L_48c679: COVX(0x48c679);
        /* 48c679 fld dword ptr [0x905b90] */
        const double t32 = (double)ldf(g + (uint32_t)(0x905b90u));
        /* 48c67f fldz  */
        /* 48c681 jmp 0x48c687 */
        { const double n0_ = 0.0; const double n1_ = t32; x[0] = n0_; x[1] = n1_; }
        goto L_48c687;
        L_48c687: COVX(0x48c687); F48_HOOK
        /* 48c687 fld dword ptr [edi] */
        const double t33 = (double)ldf(gp(g, edi));
        /* 48c689 lea ebx, [esi + 0x18] */
        ebx = (uint32_t)(esi + 0x18u);
        /* 48c68c fsub dword ptr [ebx] */
        const double t34 = RX(t33 - (double)ldf(gp(g, ebx)));
        /* 48c68e fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t34);
        /* 48c692 fld dword ptr [esp + 0xc] */
        const double t35 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c696 fmul st(0), st */
        const double t36 = RX(t35 * t35);
        /* 48c698 fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t36);
        /* 48c69c fld dword ptr [esp + 0xc] */
        const double t37 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c6a0 fcom st(2) */
        const unsigned t38 = cmpcc(t37, x[1]);
        /* 48c6a2 fnstsw ax */
        ax_sw = swbase | t38 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c6a4 test ah, 0x41 */
        /* 48c6a7 je 0x48ce3b */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t37; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ce3b;
        }
        { const double n0_ = t37; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c6ad;
        L_48ce3b: COVX(0x48ce3b);
        /* 48ce3b fstp st(0) */
        /* 48ce3d jmp 0x48ce1f */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_48ce1f;
        L_48c6ad: COVX(0x48c6ad);
        /* 48c6ad fld dword ptr [edi + 0x8] */
        const double t39 = (double)ldf((gp(g, edi) + 0x8));
        /* 48c6b0 fsub dword ptr [esi + 0x20] */
        const double t40 = RX(t39 - (double)ldf((gp(g, esi) + 0x20)));
        /* 48c6b3 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t40);
        /* 48c6b7 fld dword ptr [esp + 0x18] */
        const double t41 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c6bb fmul st(0), st */
        const double t42 = RX(t41 * t41);
        /* 48c6bd faddp st(1), st */
        const double t43 = RX(x[0] + t42);
        /* 48c6bf fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t43);
        /* 48c6c3 fld dword ptr [esp + 0xc] */
        const double t44 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c6c7 fcom st(2) */
        const unsigned t45 = cmpcc(t44, x[2]);
        /* 48c6c9 fnstsw ax */
        ax_sw = swbase | t45 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c6cb test ah, 0x41 */
        /* 48c6ce je 0x48ce3b */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t44; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_48ce3b;
        }
        { const double n0_ = t44; x[0] = n0_; }
        goto L_48c6d4;
        L_48ce1f: COVX(0x48ce1f);
        /* 48ce1f mov esi, dword ptr [esi] */
        esi = rd32(gp(g, esi));
        /* 48ce21 mov dword ptr [esp + 0x8], esi */
        XW32((gp(g, esp) + 0x8), esi);
        /* 48ce25 cmp esi, ecx */
        const uint32_t t46 = esi;
        const uint32_t t47 = ecx;
        /* 48ce27 jne 0x48c683 */
        if (t46 != t47) {
        fl_z = (uint32_t)t46 == (uint32_t)t47; fl_s = ((int32_t)(uint32_t)(t46 - t47) < 0);
        goto L_48c683;
        }
        fl_z = (uint32_t)t46 == (uint32_t)t47; fl_s = ((int32_t)(uint32_t)(t46 - t47) < 0);
        goto L_48ce2d;
        L_48c6d4: COVX(0x48c6d4);
        /* 48c6d4 fld dword ptr [edi + 0x4] */
        const double t48 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c6d7 fsub dword ptr [esi + 0x1c] */
        const double t49 = RX(t48 - (double)ldf((gp(g, esi) + 0x1c)));
        /* 48c6da fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t49);
        /* 48c6de fld dword ptr [esp + 0x18] */
        const double t50 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c6e2 fmul st(0), st */
        const double t51 = RX(t50 * t50);
        /* 48c6e4 faddp st(1), st */
        const double t52 = RX(x[0] + t51);
        /* 48c6e6 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t52);
        /* 48c6ea fld dword ptr [esp + 0x18] */
        const double t53 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c6ee fcomp st(2) */
        const unsigned t54 = cmpcc(t53, x[2]);
        /* 48c6f0 fnstsw ax */
        ax_sw = swbase | t54 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c6f2 test ah, 0x41 */
        /* 48c6f5 je 0x48ce1f */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_48ce1f;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_48c6fb;
        L_48c683: COVX(0x48c683);
        /* 48c683 mov esi, dword ptr [esp + 0x8] */
        esi = rd32((gp(g, esp) + 0x8));
        R24X_LOOPCHK();
        goto L_48c687;
        L_48ce2d: COVX(0x48ce2d);
        /* 48ce2d fstp st(0) */
        /* 48ce2f fstp st(0) */
        R24X_LOOPCHK();
        goto L_48ce31;
        L_48c6fb: COVX(0x48c6fb);
        /* 48c6fb fstp st(1) */
        /* 48c6fd lea edx, [esi + 0x24] */
        edx = (uint32_t)(esi + 0x24u);
        /* 48c700 fld dword ptr [edx] */
        const double t55 = (double)ldf(gp(g, edx));
        /* 48c702 lea ecx, [esi + 0x30] */
        ecx = (uint32_t)(esi + 0x30u);
        /* 48c705 fsub dword ptr [ebx] */
        const double t56 = RX(t55 - (double)ldf(gp(g, ebx)));
        /* 48c707 fld dword ptr [edi + 0x4] */
        const double t57 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c70a fsub dword ptr [ebx + 0x4] */
        const double t58 = RX(t57 - (double)ldf((gp(g, ebx) + 0x4)));
        /* 48c70d fmulp st(1), st */
        const double t59 = RX(t56 * t58);
        /* 48c70f fld dword ptr [edx + 0x4] */
        const double t60 = (double)ldf((gp(g, edx) + 0x4));
        /* 48c712 fsub dword ptr [ebx + 0x4] */
        const double t61 = RX(t60 - (double)ldf((gp(g, ebx) + 0x4)));
        /* 48c715 fld dword ptr [edi] */
        const double t62 = (double)ldf(gp(g, edi));
        /* 48c717 fsub dword ptr [ebx] */
        const double t63 = RX(t62 - (double)ldf(gp(g, ebx)));
        /* 48c719 fmulp st(1), st */
        const double t64 = RX(t61 * t63);
        /* 48c71b fsubp st(1), st */
        const double t65 = RX(t59 - t64);
        /* 48c71d fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t65);
        /* 48c721 fld dword ptr [edi + 0x4] */
        const double t66 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c724 fsub dword ptr [edx + 0x4] */
        const double t67 = RX(t66 - (double)ldf((gp(g, edx) + 0x4)));
        /* 48c727 fld dword ptr [ecx] */
        const double t68 = (double)ldf(gp(g, ecx));
        /* 48c729 fsub dword ptr [edx] */
        const double t69 = RX(t68 - (double)ldf(gp(g, edx)));
        /* 48c72b fmulp st(1), st */
        const double t70 = RX(t67 * t69);
        /* 48c72d fld dword ptr [ecx + 0x4] */
        const double t71 = (double)ldf((gp(g, ecx) + 0x4));
        /* 48c730 fsub dword ptr [edx + 0x4] */
        const double t72 = RX(t71 - (double)ldf((gp(g, edx) + 0x4)));
        /* 48c733 fld dword ptr [edi] */
        const double t73 = (double)ldf(gp(g, edi));
        /* 48c735 fsub dword ptr [edx] */
        const double t74 = RX(t73 - (double)ldf(gp(g, edx)));
        /* 48c737 fmulp st(1), st */
        const double t75 = RX(t72 * t74);
        /* 48c739 fsubp st(1), st */
        const double t76 = RX(t70 - t75);
        /* 48c73b fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t76);
        /* 48c73f fld dword ptr [esp + 0x18] */
        const double t77 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c743 fld st(0) */
        /* 48c745 fld dword ptr [esp + 0xc] */
        const double t78 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c749 fld st(0) */
        /* 48c74b fmulp st(2), st */
        const double t79 = RX(t77 * t78);
        /* 48c74d fxch st(1) */
        /* 48c74f fcomp st(3) */
        const unsigned t80 = cmpcc(t79, x[0]);
        /* 48c751 fnstsw ax */
        ax_sw = swbase | t80 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c753 test ah, 0x5 */
        /* 48c756 jnp 0x48c967 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t78; const double n1_ = t77; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c967;
        }
        { const double n0_ = t78; const double n1_ = t77; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c75c;
        L_48c967: COVX(0x48c967);
        /* 48c967 fstp st(1) */
        /* 48c969 fstp st(0) */
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48c96b;
        L_48c75c: COVX(0x48c75c);
        /* 48c75c fld dword ptr [edi + 0x4] */
        const double t81 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c75f fsub dword ptr [ecx + 0x4] */
        const double t82 = RX(t81 - (double)ldf((gp(g, ecx) + 0x4)));
        /* 48c762 fld dword ptr [ebx] */
        const double t83 = (double)ldf(gp(g, ebx));
        /* 48c764 fsub dword ptr [ecx] */
        const double t84 = RX(t83 - (double)ldf(gp(g, ecx)));
        /* 48c766 fmulp st(1), st */
        const double t85 = RX(t82 * t84);
        /* 48c768 fld dword ptr [edi] */
        const double t86 = (double)ldf(gp(g, edi));
        /* 48c76a fsub dword ptr [ecx] */
        const double t87 = RX(t86 - (double)ldf(gp(g, ecx)));
        /* 48c76c fld dword ptr [ebx + 0x4] */
        const double t88 = (double)ldf((gp(g, ebx) + 0x4));
        /* 48c76f fsub dword ptr [ecx + 0x4] */
        const double t89 = RX(t88 - (double)ldf((gp(g, ecx) + 0x4)));
        /* 48c772 fmulp st(1), st */
        const double t90 = RX(t87 * t89);
        /* 48c774 fsubp st(1), st */
        const double t91 = RX(t85 - t90);
        /* 48c776 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t91);
        /* 48c77a fld dword ptr [esp + 0x18] */
        const double t92 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c77e fld st(0) */
        /* 48c780 fmulp st(3), st */
        const double t93 = RX(x[1] * t92);
        /* 48c782 fxch st(2) */
        /* 48c784 fcomp st(3) */
        const unsigned t94 = cmpcc(t93, x[2]);
        /* 48c786 fnstsw ax */
        ax_sw = swbase | t94 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c788 test ah, 0x5 */
        /* 48c78b jnp 0x48c967 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n1_ = t92; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_48c967;
        }
        { const double n1_ = t92; x[1] = n1_; }
        goto L_48c791;
        L_48c96b: COVX(0x48c96b);
        /* 48c96b fld dword ptr [edi + 0x8] */
        const double t95 = (double)ldf((gp(g, edi) + 0x8));
        /* 48c96e lea edx, [esi + 0x24] */
        edx = (uint32_t)(esi + 0x24u);
        /* 48c971 fsub dword ptr [ebx + 0x8] */
        const double t96 = RX(t95 - (double)ldf((gp(g, ebx) + 0x8)));
        /* 48c974 lea ecx, [esi + 0x30] */
        ecx = (uint32_t)(esi + 0x30u);
        /* 48c977 fld dword ptr [edx + 0x4] */
        const double t97 = (double)ldf((gp(g, edx) + 0x4));
        /* 48c97a fsub dword ptr [ebx + 0x4] */
        const double t98 = RX(t97 - (double)ldf((gp(g, ebx) + 0x4)));
        /* 48c97d fmulp st(1), st */
        const double t99 = RX(t96 * t98);
        /* 48c97f fld dword ptr [edx + 0x8] */
        const double t100 = (double)ldf((gp(g, edx) + 0x8));
        /* 48c982 fsub dword ptr [ebx + 0x8] */
        const double t101 = RX(t100 - (double)ldf((gp(g, ebx) + 0x8)));
        /* 48c985 fld dword ptr [edi + 0x4] */
        const double t102 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c988 fsub dword ptr [ebx + 0x4] */
        const double t103 = RX(t102 - (double)ldf((gp(g, ebx) + 0x4)));
        /* 48c98b fmulp st(1), st */
        const double t104 = RX(t101 * t103);
        /* 48c98d fsubp st(1), st */
        const double t105 = RX(t99 - t104);
        /* 48c98f fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t105);
        /* 48c993 fld dword ptr [ecx + 0x4] */
        const double t106 = (double)ldf((gp(g, ecx) + 0x4));
        /* 48c996 fsub dword ptr [edx + 0x4] */
        const double t107 = RX(t106 - (double)ldf((gp(g, edx) + 0x4)));
        /* 48c999 fld dword ptr [edi + 0x8] */
        const double t108 = (double)ldf((gp(g, edi) + 0x8));
        /* 48c99c fsub dword ptr [edx + 0x8] */
        const double t109 = RX(t108 - (double)ldf((gp(g, edx) + 0x8)));
        /* 48c99f fmulp st(1), st */
        const double t110 = RX(t107 * t109);
        /* 48c9a1 fld dword ptr [edi + 0x4] */
        const double t111 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c9a4 fsub dword ptr [edx + 0x4] */
        const double t112 = RX(t111 - (double)ldf((gp(g, edx) + 0x4)));
        /* 48c9a7 fld dword ptr [ecx + 0x8] */
        const double t113 = (double)ldf((gp(g, ecx) + 0x8));
        /* 48c9aa fsub dword ptr [edx + 0x8] */
        const double t114 = RX(t113 - (double)ldf((gp(g, edx) + 0x8)));
        /* 48c9ad fmulp st(1), st */
        const double t115 = RX(t112 * t114);
        /* 48c9af fsubp st(1), st */
        const double t116 = RX(t110 - t115);
        /* 48c9b1 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t116);
        /* 48c9b5 fld dword ptr [esp + 0x20] */
        const double t117 = (double)ldf((gp(g, esp) + 0x20));
        /* 48c9b9 fld st(0) */
        /* 48c9bb fld dword ptr [esp + 0x1c] */
        const double t118 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48c9bf fld st(0) */
        /* 48c9c1 fmulp st(2), st */
        const double t119 = RX(t117 * t118);
        /* 48c9c3 fxch st(1) */
        /* 48c9c5 fcomp st(3) */
        const unsigned t120 = cmpcc(t119, x[0]);
        /* 48c9c7 fnstsw ax */
        ax_sw = swbase | t120 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c9c9 test ah, 0x5 */
        /* 48c9cc jnp 0x48cbcd */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t118; const double n1_ = t117; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48cbcd;
        }
        { const double n0_ = t118; const double n1_ = t117; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c9d2;
        L_48c791: COVX(0x48c791);
        /* 48c791 fmulp st(1), st */
        const double t121 = RX(x[1] * x[0]);
        /* 48c793 fcomp st(1) */
        const unsigned t122 = cmpcc(t121, x[2]);
        /* 48c795 fnstsw ax */
        ax_sw = swbase | t122 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c797 test ah, 0x5 */
        /* 48c79a jnp 0x48c96b */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_48c96b;
        }
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48c7a0;
        L_48cbcd: COVX(0x48cbcd);
        /* 48cbcd fstp st(1) */
        /* 48cbcf fstp st(0) */
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48cbd1;
        L_48c9d2: COVX(0x48c9d2);
        /* 48c9d2 fld dword ptr [ebx + 0x4] */
        const double t123 = (double)ldf((gp(g, ebx) + 0x4));
        /* 48c9d5 fsub dword ptr [ecx + 0x4] */
        const double t124 = RX(t123 - (double)ldf((gp(g, ecx) + 0x4)));
        /* 48c9d8 fld dword ptr [edi + 0x8] */
        const double t125 = (double)ldf((gp(g, edi) + 0x8));
        /* 48c9db fsub dword ptr [ecx + 0x8] */
        const double t126 = RX(t125 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 48c9de fmulp st(1), st */
        const double t127 = RX(t124 * t126);
        /* 48c9e0 fld dword ptr [edi + 0x4] */
        const double t128 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c9e3 fsub dword ptr [ecx + 0x4] */
        const double t129 = RX(t128 - (double)ldf((gp(g, ecx) + 0x4)));
        /* 48c9e6 fld dword ptr [ebx + 0x8] */
        const double t130 = (double)ldf((gp(g, ebx) + 0x8));
        /* 48c9e9 fsub dword ptr [ecx + 0x8] */
        const double t131 = RX(t130 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 48c9ec fmulp st(1), st */
        const double t132 = RX(t129 * t131);
        /* 48c9ee fsubp st(1), st */
        const double t133 = RX(t127 - t132);
        /* 48c9f0 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t133);
        /* 48c9f4 fld dword ptr [esp + 0x20] */
        const double t134 = (double)ldf((gp(g, esp) + 0x20));
        /* 48c9f8 fld st(0) */
        /* 48c9fa fmulp st(3), st */
        const double t135 = RX(x[1] * t134);
        /* 48c9fc fxch st(2) */
        /* 48c9fe fcomp st(3) */
        const unsigned t136 = cmpcc(t135, x[2]);
        /* 48ca00 fnstsw ax */
        ax_sw = swbase | t136 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ca02 test ah, 0x5 */
        /* 48ca05 jnp 0x48cbcd */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n1_ = t134; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_48cbcd;
        }
        { const double n1_ = t134; x[1] = n1_; }
        goto L_48ca0b;
        L_48c7a0: COVX(0x48c7a0);
        /* 48c7a0 lea eax, [esp + 0x24] */
        eax = (uint32_t)(esp + 0x24u);
        /* 48c7a4 fstp st(0) */
        /* 48c7a6 mov esi, ebx */
        esi = ebx;
        /* 48c7a8 call 0x48af70 */
        R24X_CHK(0);
        CALL(sub_48af70, 0x48af70u, 0x48c7adu, 0, 0);
        R24X_L_1: R24X_SEG(1, r24x_xd, 0);
        /* 48c7ad fld dword ptr [esp + 0x2c] */
        const double t137 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48c7b1 fld st(0) */
        /* 48c7b3 fmul st(0), st */
        const double t138 = RX(t137 * t137);
        /* 48c7b5 fld qword ptr [0x904ff8] */
        const double t139 = ldd(g + (uint32_t)(0x904ff8u));
        /* 48c7bb fcomp st(1) */
        const unsigned t140 = cmpcc(t139, t138);
        /* 48c7bd fnstsw ax */
        ax_sw = swbase | t140 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c7bf test ah, 0x41 */
        /* 48c7c2 je 0x48c835 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t138; const double n1_ = t137; x[0] = n0_; x[1] = n1_; }
        goto L_48c835;
        }
        { const double n0_ = t138; const double n1_ = t137; x[0] = n0_; x[1] = n1_; }
        goto L_48c7c4;
        L_48cbd1: COVX(0x48cbd1);
        /* 48cbd1 fld dword ptr [esi + 0x2c] */
        const double t141 = (double)ldf((gp(g, esi) + 0x2c));
        /* 48cbd4 lea edx, [esi + 0x24] */
        edx = (uint32_t)(esi + 0x24u);
        /* 48cbd7 fsub dword ptr [ebx + 0x8] */
        const double t142 = RX(t141 - (double)ldf((gp(g, ebx) + 0x8)));
        /* 48cbda lea ecx, [esi + 0x30] */
        ecx = (uint32_t)(esi + 0x30u);
        /* 48cbdd fld dword ptr [edi] */
        const double t143 = (double)ldf(gp(g, edi));
        /* 48cbdf fsub dword ptr [ebx] */
        const double t144 = RX(t143 - (double)ldf(gp(g, ebx)));
        /* 48cbe1 fmulp st(1), st */
        const double t145 = RX(t142 * t144);
        /* 48cbe3 fld dword ptr [edx] */
        const double t146 = (double)ldf(gp(g, edx));
        /* 48cbe5 fsub dword ptr [ebx] */
        const double t147 = RX(t146 - (double)ldf(gp(g, ebx)));
        /* 48cbe7 fld dword ptr [edi + 0x8] */
        const double t148 = (double)ldf((gp(g, edi) + 0x8));
        /* 48cbea fsub dword ptr [ebx + 0x8] */
        const double t149 = RX(t148 - (double)ldf((gp(g, ebx) + 0x8)));
        /* 48cbed fmulp st(1), st */
        const double t150 = RX(t147 * t149);
        /* 48cbef fsubp st(1), st */
        const double t151 = RX(t145 - t150);
        /* 48cbf1 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t151);
        /* 48cbf5 fld dword ptr [edi] */
        const double t152 = (double)ldf(gp(g, edi));
        /* 48cbf7 fsub dword ptr [edx] */
        const double t153 = RX(t152 - (double)ldf(gp(g, edx)));
        /* 48cbf9 fld dword ptr [ecx + 0x8] */
        const double t154 = (double)ldf((gp(g, ecx) + 0x8));
        /* 48cbfc fsub dword ptr [edx + 0x8] */
        const double t155 = RX(t154 - (double)ldf((gp(g, edx) + 0x8)));
        /* 48cbff fmulp st(1), st */
        const double t156 = RX(t153 * t155);
        /* 48cc01 fld dword ptr [edi + 0x8] */
        const double t157 = (double)ldf((gp(g, edi) + 0x8));
        /* 48cc04 fsub dword ptr [edx + 0x8] */
        const double t158 = RX(t157 - (double)ldf((gp(g, edx) + 0x8)));
        /* 48cc07 fld dword ptr [ecx] */
        const double t159 = (double)ldf(gp(g, ecx));
        /* 48cc09 fsub dword ptr [edx] */
        const double t160 = RX(t159 - (double)ldf(gp(g, edx)));
        /* 48cc0b fmulp st(1), st */
        const double t161 = RX(t158 * t160);
        /* 48cc0d fsubp st(1), st */
        const double t162 = RX(t156 - t161);
        /* 48cc0f fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t162);
        /* 48cc13 fld dword ptr [esp + 0x20] */
        const double t163 = (double)ldf((gp(g, esp) + 0x20));
        /* 48cc17 fld st(0) */
        /* 48cc19 fld dword ptr [esp + 0x1c] */
        const double t164 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48cc1d fld st(0) */
        /* 48cc1f fmulp st(2), st */
        const double t165 = RX(t163 * t164);
        /* 48cc21 fxch st(1) */
        /* 48cc23 fcomp st(3) */
        const unsigned t166 = cmpcc(t165, x[0]);
        /* 48cc25 fnstsw ax */
        ax_sw = swbase | t166 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48cc27 test ah, 0x5 */
        /* 48cc2a jnp 0x48ce11 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t164; const double n1_ = t163; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ce11;
        }
        { const double n0_ = t164; const double n1_ = t163; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48cc30;
        L_48ca0b: COVX(0x48ca0b);
        /* 48ca0b fmulp st(1), st */
        const double t167 = RX(x[1] * x[0]);
        /* 48ca0d fcomp st(1) */
        const unsigned t168 = cmpcc(t167, x[2]);
        /* 48ca0f fnstsw ax */
        ax_sw = swbase | t168 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ca11 test ah, 0x5 */
        /* 48ca14 jnp 0x48cbd1 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_48cbd1;
        }
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48ca1a;
        L_48c835: COVX(0x48c835);
        /* 48c835 mov esi, dword ptr [esp + 0x8] */
        esi = rd32((gp(g, esp) + 0x8));
        /* 48c839 fstp st(1) */
        /* 48c83b fstp st(0) */
        /* 48c83d fldz  */
        /* 48c83f jmp 0x48c96b */
        { const double n0_ = 0.0; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_48c96b;
        L_48c7c4: COVX(0x48c7c4);
        /* 48c7c4 fld dword ptr [ebx] */
        const double t169 = (double)ldf(gp(g, ebx));
        /* 48c7c6 fld dword ptr [esp + 0x24] */
        const double t170 = (double)ldf((gp(g, esp) + 0x24));
        /* 48c7ca fld st(0) */
        /* 48c7cc fmulp st(2), st */
        const double t171 = RX(t169 * t170);
        /* 48c7ce fld dword ptr [ebx + 0x4] */
        const double t172 = (double)ldf((gp(g, ebx) + 0x4));
        /* 48c7d1 fld dword ptr [esp + 0x28] */
        const double t173 = (double)ldf((gp(g, esp) + 0x28));
        /* 48c7d5 fld st(0) */
        /* 48c7d7 fmulp st(2), st */
        const double t174 = RX(t172 * t173);
        /* 48c7d9 fxch st(3) */
        /* 48c7db faddp st(1), st */
        const double t175 = RX(t174 + t171);
        /* 48c7dd fld dword ptr [ebx + 0x8] */
        const double t176 = (double)ldf((gp(g, ebx) + 0x8));
        /* 48c7e0 fmul st, st(5) */
        const double t177 = RX(t176 * x[1]);
        /* 48c7e2 faddp st(1), st */
        const double t178 = RX(t175 + t177);
        /* 48c7e4 fchs  */
        const double t179 = -t178;
        /* 48c7e6 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t179);
        /* 48c7ea fld dword ptr [esp + 0x18] */
        const double t180 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c7ee fld dword ptr [edi] */
        const double t181 = (double)ldf(gp(g, edi));
        /* 48c7f0 fmul st, st(2) */
        const double t182 = RX(t181 * t170);
        /* 48c7f2 fld st(3) */
        /* 48c7f4 fmul dword ptr [edi + 0x4] */
        const double t183 = RX(t173 * (double)ldf((gp(g, edi) + 0x4)));
        /* 48c7f7 faddp st(1), st */
        const double t184 = RX(t182 + t183);
        /* 48c7f9 faddp st(1), st */
        const double t185 = RX(t180 + t184);
        /* 48c7fb fdivrp st(4), st */
        const double t186 = RX(t185 / x[1]);
        /* 48c7fd fxch st(3) */
        /* 48c7ff fchs  */
        const double t187 = -t186;
        /* 48c801 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t187);
        /* 48c805 fld dword ptr [esp + 0x18] */
        const double t188 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c809 fld dword ptr [edi + 0x8] */
        const double t189 = (double)ldf((gp(g, edi) + 0x8));
        /* 48c80c fcomp st(1) */
        const unsigned t190 = cmpcc(t189, t188);
        /* 48c80e fnstsw ax */
        ax_sw = swbase | t190 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c810 test ah, 0x41 */
        /* 48c813 jne 0x48c84c */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t188; const double n1_ = t173; const double n2_ = x[0]; const double n3_ = t170; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48c84c;
        }
        { const double n0_ = t188; const double n1_ = t173; const double n2_ = x[0]; const double n3_ = t170; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48c815;
        L_48ce11: COVX(0x48ce11);
        /* 48ce11 fstp st(1) */
        /* 48ce13 fstp st(0) */
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48ce15;
        L_48cc30: COVX(0x48cc30);
        /* 48cc30 fld dword ptr [edi] */
        const double t191 = (double)ldf(gp(g, edi));
        /* 48cc32 fsub dword ptr [ecx] */
        const double t192 = RX(t191 - (double)ldf(gp(g, ecx)));
        /* 48cc34 fld dword ptr [ebx + 0x8] */
        const double t193 = (double)ldf((gp(g, ebx) + 0x8));
        /* 48cc37 fsub dword ptr [ecx + 0x8] */
        const double t194 = RX(t193 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 48cc3a fmulp st(1), st */
        const double t195 = RX(t192 * t194);
        /* 48cc3c fld dword ptr [ebx] */
        const double t196 = (double)ldf(gp(g, ebx));
        /* 48cc3e fsub dword ptr [ecx] */
        const double t197 = RX(t196 - (double)ldf(gp(g, ecx)));
        /* 48cc40 fld dword ptr [edi + 0x8] */
        const double t198 = (double)ldf((gp(g, edi) + 0x8));
        /* 48cc43 fsub dword ptr [ecx + 0x8] */
        const double t199 = RX(t198 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 48cc46 fmulp st(1), st */
        const double t200 = RX(t197 * t199);
        /* 48cc48 fsubp st(1), st */
        const double t201 = RX(t195 - t200);
        /* 48cc4a fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t201);
        /* 48cc4e fld dword ptr [esp + 0x20] */
        const double t202 = (double)ldf((gp(g, esp) + 0x20));
        /* 48cc52 fld st(0) */
        /* 48cc54 fmulp st(3), st */
        const double t203 = RX(x[1] * t202);
        /* 48cc56 fxch st(2) */
        /* 48cc58 fcomp st(3) */
        const unsigned t204 = cmpcc(t203, x[2]);
        /* 48cc5a fnstsw ax */
        ax_sw = swbase | t204 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48cc5c test ah, 0x5 */
        /* 48cc5f jnp 0x48ce11 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n1_ = t202; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_48ce11;
        }
        { const double n1_ = t202; x[1] = n1_; }
        goto L_48cc65;
        L_48ca1a: COVX(0x48ca1a);
        /* 48ca1a lea eax, [esp + 0x30] */
        eax = (uint32_t)(esp + 0x30u);
        /* 48ca1e fstp st(0) */
        /* 48ca20 mov esi, ebx */
        esi = ebx;
        /* 48ca22 call 0x48af70 */
        R24X_CHK(0);
        CALL(sub_48af70, 0x48af70u, 0x48ca27u, 0, 0);
        R24X_L_2: R24X_SEG(2, r24x_xd, 0);
        /* 48ca27 fld dword ptr [esp + 0x30] */
        const double t205 = (double)ldf((gp(g, esp) + 0x30));
        /* 48ca2b fld st(0) */
        /* 48ca2d fmul st(0), st */
        const double t206 = RX(t205 * t205);
        /* 48ca2f fld qword ptr [0x904ff8] */
        const double t207 = ldd(g + (uint32_t)(0x904ff8u));
        /* 48ca35 fcomp st(1) */
        const unsigned t208 = cmpcc(t207, t206);
        /* 48ca37 fnstsw ax */
        ax_sw = swbase | t208 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ca39 test ah, 0x41 */
        /* 48ca3c je 0x48caa6 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t206; const double n1_ = t205; x[0] = n0_; x[1] = n1_; }
        goto L_48caa6;
        }
        { const double n0_ = t206; const double n1_ = t205; x[0] = n0_; x[1] = n1_; }
        goto L_48ca3e;
        L_48c84c: COVX(0x48c84c);
        /* 48c84c cmp dword ptr [edi + 0xac], 0x0 */
        const uint32_t t209 = rd32((gp(g, edi) + 0xac));
        const uint32_t t210 = 0x0u;
        /* 48c853 lea ecx, [edi + 0xac] */
        ecx = (uint32_t)(edi + 0xacu);
        /* 48c859 je 0x48c86c */
        if (t209 == t210) {
        fl_z = (uint32_t)t209 == (uint32_t)t210; fl_s = ((int32_t)(uint32_t)(t209 - t210) < 0);
        goto L_48c86c;
        }
        fl_z = (uint32_t)t209 == (uint32_t)t210; fl_s = ((int32_t)(uint32_t)(t209 - t210) < 0);
        goto L_48c85b;
        L_48c815: COVX(0x48c815);
        /* 48c815 cmp dword ptr [edi + 0x8c], 0x0 */
        const uint32_t t211 = rd32((gp(g, edi) + 0x8c));
        const uint32_t t212 = 0x0u;
        /* 48c81c lea esi, [edi + 0x8c] */
        esi = (uint32_t)(edi + 0x8cu);
        /* 48c822 je 0x48c844 */
        if (t211 == t212) {
        fl_z = (uint32_t)t211 == (uint32_t)t212; fl_s = ((int32_t)(uint32_t)(t211 - t212) < 0);
        goto L_48c844;
        }
        fl_z = (uint32_t)t211 == (uint32_t)t212; fl_s = ((int32_t)(uint32_t)(t211 - t212) < 0);
        goto L_48c824;
        L_48ce15: COVX(0x48ce15);
        /* 48ce15 fld dword ptr [0x905b90] */
        const double t213 = (double)ldf(g + (uint32_t)(0x905b90u));
        /* 48ce1b xor ecx, ecx */
        ecx = 0u;
        /* 48ce1d fxch st(1) */
        { const double n1_ = t213; x[1] = n1_; }
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        R24X_LOOPCHK();
        goto L_48ce1f;
        L_48cc65: COVX(0x48cc65);
        /* 48cc65 fmulp st(1), st */
        const double t214 = RX(x[1] * x[0]);
        /* 48cc67 fcomp st(1) */
        const unsigned t215 = cmpcc(t214, x[2]);
        /* 48cc69 fnstsw ax */
        ax_sw = swbase | t215 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48cc6b test ah, 0x5 */
        /* 48cc6e jnp 0x48ce15 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_48ce15;
        }
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48cc74;
        L_48caa6: COVX(0x48caa6);
        /* 48caa6 mov esi, dword ptr [esp + 0x8] */
        esi = rd32((gp(g, esp) + 0x8));
        /* 48caaa fstp st(1) */
        /* 48caac fstp st(0) */
        /* 48caae fldz  */
        /* 48cab0 jmp 0x48cbd1 */
        { const double n0_ = 0.0; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_48cbd1;
        L_48ca3e: COVX(0x48ca3e);
        /* 48ca3e fld dword ptr [ebx + 0x4] */
        const double t216 = (double)ldf((gp(g, ebx) + 0x4));
        /* 48ca41 fld dword ptr [esp + 0x34] */
        const double t217 = (double)ldf((gp(g, esp) + 0x34));
        /* 48ca45 fld st(0) */
        /* 48ca47 fmulp st(2), st */
        const double t218 = RX(t216 * t217);
        /* 48ca49 fld dword ptr [ebx] */
        const double t219 = (double)ldf(gp(g, ebx));
        /* 48ca4b fmul st, st(4) */
        const double t220 = RX(t219 * x[1]);
        /* 48ca4d faddp st(2), st */
        const double t221 = RX(t218 + t220);
        /* 48ca4f fld dword ptr [ebx + 0x8] */
        const double t222 = (double)ldf((gp(g, ebx) + 0x8));
        /* 48ca52 fld dword ptr [esp + 0x38] */
        const double t223 = (double)ldf((gp(g, esp) + 0x38));
        /* 48ca56 fld st(0) */
        /* 48ca58 fmulp st(2), st */
        const double t224 = RX(t222 * t223);
        /* 48ca5a fxch st(3) */
        /* 48ca5c faddp st(1), st */
        const double t225 = RX(t224 + t221);
        /* 48ca5e fchs  */
        const double t226 = -t225;
        /* 48ca60 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t226);
        /* 48ca64 fld dword ptr [esp + 0x20] */
        const double t227 = (double)ldf((gp(g, esp) + 0x20));
        /* 48ca68 fld st(2) */
        /* 48ca6a fmul dword ptr [edi + 0x8] */
        const double t228 = RX(t223 * (double)ldf((gp(g, edi) + 0x8)));
        /* 48ca6d fld st(2) */
        /* 48ca6f fmul dword ptr [edi + 0x4] */
        const double t229 = RX(t217 * (double)ldf((gp(g, edi) + 0x4)));
        /* 48ca72 faddp st(1), st */
        const double t230 = RX(t228 + t229);
        /* 48ca74 faddp st(1), st */
        const double t231 = RX(t227 + t230);
        /* 48ca76 fdivrp st(4), st */
        const double t232 = RX(t231 / x[1]);
        /* 48ca78 fxch st(3) */
        /* 48ca7a fchs  */
        const double t233 = -t232;
        /* 48ca7c fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t233);
        /* 48ca80 fld dword ptr [esp + 0x18] */
        const double t234 = (double)ldf((gp(g, esp) + 0x18));
        /* 48ca84 fld dword ptr [edi] */
        const double t235 = (double)ldf(gp(g, edi));
        /* 48ca86 fcomp st(1) */
        const unsigned t236 = cmpcc(t235, t234);
        /* 48ca88 fnstsw ax */
        ax_sw = swbase | t236 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ca8a test ah, 0x41 */
        /* 48ca8d jne 0x48cabd */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t234; const double n1_ = t223; const double n2_ = x[0]; const double n3_ = t217; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48cabd;
        }
        { const double n0_ = t234; const double n1_ = t223; const double n2_ = x[0]; const double n3_ = t217; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48ca8f;
        L_48c86c: COVX(0x48c86c);
        /* 48c86c fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c86e;
        L_48c85b: COVX(0x48c85b);
        /* 48c85b fld dword ptr [edi + 0xbc] */
        const double t237 = (double)ldf((gp(g, edi) + 0xbc));
        /* 48c861 fcompp  */
        const unsigned t238 = cmpcc(t237, x[0]);
        /* 48c863 fnstsw ax */
        ax_sw = swbase | t238 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c865 test ah, 0x41 */
        /* 48c868 jne 0x48c833 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c833;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c86a;
        L_48c844: COVX(0x48c844);
        /* 48c844 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c846;
        L_48c824: COVX(0x48c824);
        /* 48c824 fld dword ptr [edi + 0x9c] */
        const double t239 = (double)ldf((gp(g, edi) + 0x9c));
        /* 48c82a fcompp  */
        const unsigned t240 = cmpcc(t239, x[0]);
        /* 48c82c fnstsw ax */
        ax_sw = swbase | t240 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c82e test ah, 0x5 */
        /* 48c831 jnp 0x48c846 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c846;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c833;
        L_48cc74: COVX(0x48cc74);
        /* 48cc74 lea eax, [esp + 0x3c] */
        eax = (uint32_t)(esp + 0x3cu);
        /* 48cc78 fstp st(0) */
        /* 48cc7a mov esi, ebx */
        esi = ebx;
        /* 48cc7c call 0x48af70 */
        R24X_CHK(0);
        CALL(sub_48af70, 0x48af70u, 0x48cc81u, 0, 0);
        R24X_L_3: R24X_SEG(3, r24x_xd, 0);
        /* 48cc81 fld dword ptr [esp + 0x40] */
        const double t241 = (double)ldf((gp(g, esp) + 0x40));
        /* 48cc85 fld st(0) */
        /* 48cc87 fmul st(0), st */
        const double t242 = RX(t241 * t241);
        /* 48cc89 fld qword ptr [0x904ff8] */
        const double t243 = ldd(g + (uint32_t)(0x904ff8u));
        /* 48cc8f fcomp st(1) */
        const unsigned t244 = cmpcc(t243, t242);
        /* 48cc91 fnstsw ax */
        ax_sw = swbase | t244 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48cc93 test ah, 0x41 */
        /* 48cc96 je 0x48cd02 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t242; const double n1_ = t241; x[0] = n0_; x[1] = n1_; }
        goto L_48cd02;
        }
        { const double n0_ = t242; const double n1_ = t241; x[0] = n0_; x[1] = n1_; }
        goto L_48cc98;
        L_48cabd: COVX(0x48cabd);
        /* 48cabd cmp dword ptr [edi + 0x2c], 0x0 */
        const uint32_t t245 = rd32((gp(g, edi) + 0x2c));
        const uint32_t t246 = 0x0u;
        /* 48cac1 lea ecx, [edi + 0x2c] */
        ecx = (uint32_t)(edi + 0x2cu);
        /* 48cac4 je 0x48cad4 */
        if (t245 == t246) {
        fl_z = (uint32_t)t245 == (uint32_t)t246; fl_s = ((int32_t)(uint32_t)(t245 - t246) < 0);
        goto L_48cad4;
        }
        fl_z = (uint32_t)t245 == (uint32_t)t246; fl_s = ((int32_t)(uint32_t)(t245 - t246) < 0);
        goto L_48cac6;
        L_48ca8f: COVX(0x48ca8f);
        /* 48ca8f cmp dword ptr [edi + 0xc], 0x0 */
        const uint32_t t247 = rd32((gp(g, edi) + 0xc));
        const uint32_t t248 = 0x0u;
        /* 48ca93 lea esi, [edi + 0xc] */
        esi = (uint32_t)(edi + 0xcu);
        /* 48ca96 je 0x48cab5 */
        if (t247 == t248) {
        fl_z = (uint32_t)t247 == (uint32_t)t248; fl_s = ((int32_t)(uint32_t)(t247 - t248) < 0);
        goto L_48cab5;
        }
        fl_z = (uint32_t)t247 == (uint32_t)t248; fl_s = ((int32_t)(uint32_t)(t247 - t248) < 0);
        goto L_48ca98;
        L_48c86e: COVX(0x48c86e);
        /* 48c86e mov dword ptr [esp + 0xc], ecx */
        XW32((gp(g, esp) + 0xc), ecx);
        /* 48c872 mov esi, ecx */
        esi = ecx;
        goto L_48c874;
        L_48c833: COVX(0x48c833);
        /* 48c833 fstp st(2) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_48c835;
        L_48c86a: COVX(0x48c86a);
        /* 48c86a jmp 0x48c86e */
        R24X_LOOPCHK();
        goto L_48c86e;
        L_48c846: COVX(0x48c846);
        /* 48c846 mov dword ptr [esp + 0xc], esi */
        XW32((gp(g, esp) + 0xc), esi);
        /* 48c84a jmp 0x48c874 */
        goto L_48c874;
        L_48cd02: COVX(0x48cd02);
        /* 48cd02 mov esi, dword ptr [esp + 0x8] */
        esi = rd32((gp(g, esp) + 0x8));
        /* 48cd06 fstp st(1) */
        /* 48cd08 fstp st(0) */
        /* 48cd0a fldz  */
        /* 48cd0c jmp 0x48ce15 */
        { const double n0_ = 0.0; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_48ce15;
        L_48cc98: COVX(0x48cc98);
        /* 48cc98 fld dword ptr [ebx + 0x4] */
        const double t249 = (double)ldf((gp(g, ebx) + 0x4));
        /* 48cc9b fmul st, st(2) */
        const double t250 = RX(t249 * x[1]);
        /* 48cc9d fld dword ptr [ebx] */
        const double t251 = (double)ldf(gp(g, ebx));
        /* 48cc9f fld dword ptr [esp + 0x3c] */
        const double t252 = (double)ldf((gp(g, esp) + 0x3c));
        /* 48cca3 fld st(0) */
        /* 48cca5 fmulp st(2), st */
        const double t253 = RX(t251 * t252);
        /* 48cca7 fxch st(2) */
        /* 48cca9 faddp st(1), st */
        const double t254 = RX(t253 + t250);
        /* 48ccab fld dword ptr [ebx + 0x8] */
        const double t255 = (double)ldf((gp(g, ebx) + 0x8));
        /* 48ccae fld dword ptr [esp + 0x44] */
        const double t256 = (double)ldf((gp(g, esp) + 0x44));
        /* 48ccb2 fld st(0) */
        /* 48ccb4 fmulp st(2), st */
        const double t257 = RX(t255 * t256);
        /* 48ccb6 fxch st(2) */
        /* 48ccb8 faddp st(1), st */
        const double t258 = RX(t257 + t254);
        /* 48ccba fchs  */
        const double t259 = -t258;
        /* 48ccbc fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t259);
        /* 48ccc0 fld dword ptr [esp + 0x20] */
        const double t260 = (double)ldf((gp(g, esp) + 0x20));
        /* 48ccc4 fld dword ptr [edi] */
        const double t261 = (double)ldf(gp(g, edi));
        /* 48ccc6 fmul st, st(3) */
        const double t262 = RX(t261 * t252);
        /* 48ccc8 fld st(2) */
        /* 48ccca fmul dword ptr [edi + 0x8] */
        const double t263 = RX(t256 * (double)ldf((gp(g, edi) + 0x8)));
        /* 48cccd faddp st(1), st */
        const double t264 = RX(t262 + t263);
        /* 48cccf faddp st(1), st */
        const double t265 = RX(t260 + t264);
        /* 48ccd1 fdivrp st(4), st */
        const double t266 = RX(t265 / x[1]);
        /* 48ccd3 fxch st(3) */
        /* 48ccd5 fchs  */
        const double t267 = -t266;
        /* 48ccd7 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t267);
        /* 48ccdb fld dword ptr [esp + 0x18] */
        const double t268 = (double)ldf((gp(g, esp) + 0x18));
        /* 48ccdf fld dword ptr [edi + 0x4] */
        const double t269 = (double)ldf((gp(g, edi) + 0x4));
        /* 48cce2 fcomp st(1) */
        const unsigned t270 = cmpcc(t269, t268);
        /* 48cce4 fnstsw ax */
        ax_sw = swbase | t270 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48cce6 test ah, 0x41 */
        /* 48cce9 jne 0x48cd11 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t268; const double n1_ = t252; const double n2_ = x[0]; const double n3_ = t256; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48cd11;
        }
        { const double n0_ = t268; const double n1_ = t252; const double n2_ = x[0]; const double n3_ = t256; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48cceb;
        L_48cad4: COVX(0x48cad4);
        /* 48cad4 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48cad6;
        L_48cac6: COVX(0x48cac6);
        /* 48cac6 fld dword ptr [edi + 0x3c] */
        const double t271 = (double)ldf((gp(g, edi) + 0x3c));
        /* 48cac9 fcompp  */
        const unsigned t272 = cmpcc(t271, x[0]);
        /* 48cacb fnstsw ax */
        ax_sw = swbase | t272 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48cacd test ah, 0x41 */
        /* 48cad0 jne 0x48caa4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48caa4;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48cad2;
        L_48cab5: COVX(0x48cab5);
        /* 48cab5 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48cab7;
        L_48ca98: COVX(0x48ca98);
        /* 48ca98 fld dword ptr [edi + 0x1c] */
        const double t273 = (double)ldf((gp(g, edi) + 0x1c));
        /* 48ca9b fcompp  */
        const unsigned t274 = cmpcc(t273, x[0]);
        /* 48ca9d fnstsw ax */
        ax_sw = swbase | t274 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ca9f test ah, 0x5 */
        /* 48caa2 jnp 0x48cab7 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48cab7;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48caa4;
        L_48c874: COVX(0x48c874);
        /* 48c874 test esi, esi */
        const uint32_t t275 = (esi & esi);
        /* 48c876 je 0x48c833 */
        if (t275 == 0) {
        fl_z = t275 == 0; fl_s = ((int32_t)t275 < 0);
        R24X_LOOPCHK();
        goto L_48c833;
        }
        fl_z = t275 == 0; fl_s = ((int32_t)t275 < 0);
        goto L_48c878;
        L_48cd11: COVX(0x48cd11);
        /* 48cd11 cmp dword ptr [edi + 0x6c], 0x0 */
        const uint32_t t276 = rd32((gp(g, edi) + 0x6c));
        const uint32_t t277 = 0x0u;
        /* 48cd15 lea ebx, [edi + 0x6c] */
        ebx = (uint32_t)(edi + 0x6cu);
        /* 48cd18 je 0x48cd28 */
        if (t276 == t277) {
        fl_z = (uint32_t)t276 == (uint32_t)t277; fl_s = ((int32_t)(uint32_t)(t276 - t277) < 0);
        goto L_48cd28;
        }
        fl_z = (uint32_t)t276 == (uint32_t)t277; fl_s = ((int32_t)(uint32_t)(t276 - t277) < 0);
        goto L_48cd1a;
        L_48cceb: COVX(0x48cceb);
        /* 48cceb cmp dword ptr [edi + 0x4c], 0x0 */
        const uint32_t t278 = rd32((gp(g, edi) + 0x4c));
        const uint32_t t279 = 0x0u;
        /* 48ccef lea ebx, [edi + 0x4c] */
        ebx = (uint32_t)(edi + 0x4cu);
        /* 48ccf2 je 0x48cd28 */
        if (t278 == t279) {
        fl_z = (uint32_t)t278 == (uint32_t)t279; fl_s = ((int32_t)(uint32_t)(t278 - t279) < 0);
        goto L_48cd28;
        }
        fl_z = (uint32_t)t278 == (uint32_t)t279; fl_s = ((int32_t)(uint32_t)(t278 - t279) < 0);
        goto L_48ccf4;
        L_48cad6: COVX(0x48cad6);
        /* 48cad6 mov dword ptr [esp + 0xc], ecx */
        XW32((gp(g, esp) + 0xc), ecx);
        /* 48cada mov esi, ecx */
        esi = ecx;
        goto L_48cadc;
        L_48caa4: COVX(0x48caa4);
        /* 48caa4 fstp st(2) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_48caa6;
        L_48cad2: COVX(0x48cad2);
        /* 48cad2 jmp 0x48cad6 */
        R24X_LOOPCHK();
        goto L_48cad6;
        L_48cab7: COVX(0x48cab7);
        /* 48cab7 mov dword ptr [esp + 0xc], esi */
        XW32((gp(g, esp) + 0xc), esi);
        /* 48cabb jmp 0x48cadc */
        goto L_48cadc;
        L_48c878: COVX(0x48c878);
        /* 48c878 fld st(2) */
        /* 48c87a fmulp st(3), st */
        const double t280 = RX(x[2] * x[2]);
        /* 48c87c fxch st(2) */
        /* 48c87e fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t280);
        /* 48c882 fld st(1) */
        /* 48c884 fmulp st(2), st */
        const double t281 = RX(x[0] * x[0]);
        /* 48c886 fxch st(1) */
        /* 48c888 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t281);
        /* 48c88c fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[1]);
        /* 48c890 fld dword ptr [esp + 0x10] */
        const double t282 = (double)ldf((gp(g, esp) + 0x10));
        /* 48c894 fadd dword ptr [esp + 0x1c] */
        const double t283 = RX(t282 + (double)ldf((gp(g, esp) + 0x1c)));
        /* 48c898 fadd dword ptr [esp + 0x20] */
        const double t284 = RX(t283 + (double)ldf((gp(g, esp) + 0x20)));
        /* 48c89c fldz  */
        /* 48c89e fcom st(1) */
        const unsigned t285 = cmpcc(0.0, t284);
        /* 48c8a0 fnstsw ax */
        ax_sw = swbase | t285 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c8a2 test ah, 0x5 */
        /* 48c8a5 jp 0x48c8ab */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t284; x[0] = n0_; x[1] = n1_; }
        goto L_48c8ab;
        }
        { const double n0_ = 0.0; const double n1_ = t284; x[0] = n0_; x[1] = n1_; }
        goto L_48c8a7;
        L_48cd28: COVX(0x48cd28);
        /* 48cd28 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48cd2a;
        L_48cd1a: COVX(0x48cd1a);
        /* 48cd1a fld dword ptr [edi + 0x7c] */
        const double t286 = (double)ldf((gp(g, edi) + 0x7c));
        /* 48cd1d fcompp  */
        const unsigned t287 = cmpcc(t286, x[0]);
        /* 48cd1f fnstsw ax */
        ax_sw = swbase | t287 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48cd21 test ah, 0x41 */
        /* 48cd24 jne 0x48cd00 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48cd00;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48cd26;
        L_48ccf4: COVX(0x48ccf4);
        /* 48ccf4 fld dword ptr [edi + 0x5c] */
        const double t288 = (double)ldf((gp(g, edi) + 0x5c));
        /* 48ccf7 fcompp  */
        const unsigned t289 = cmpcc(t288, x[0]);
        /* 48ccf9 fnstsw ax */
        ax_sw = swbase | t289 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ccfb test ah, 0x5 */
        /* 48ccfe jnp 0x48cd2a */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48cd2a;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48cd00;
        L_48cadc: COVX(0x48cadc);
        /* 48cadc test esi, esi */
        const uint32_t t290 = (esi & esi);
        /* 48cade je 0x48caa4 */
        if (t290 == 0) {
        fl_z = t290 == 0; fl_s = ((int32_t)t290 < 0);
        R24X_LOOPCHK();
        goto L_48caa4;
        }
        fl_z = t290 == 0; fl_s = ((int32_t)t290 < 0);
        goto L_48cae0;
        L_48c8ab: COVX(0x48c8ab);
        /* 48c8ab fstp st(1) */
        goto L_48c8ad;
        L_48c8a7: COVX(0x48c8a7);
        /* 48c8a7 fstp st(0) */
        /* 48c8a9 jmp 0x48c8ad */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_48c8ad;
        L_48cd2a: COVX(0x48cd2a);
        /* 48cd2a test ebx, ebx */
        const uint32_t t291 = (ebx & ebx);
        /* 48cd2c je 0x48cd00 */
        if (t291 == 0) {
        fl_z = t291 == 0; fl_s = ((int32_t)t291 < 0);
        goto L_48cd00;
        }
        fl_z = t291 == 0; fl_s = ((int32_t)t291 < 0);
        goto L_48cd2e;
        L_48cd00: COVX(0x48cd00);
        /* 48cd00 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_48cd02;
        L_48cd26: COVX(0x48cd26);
        /* 48cd26 jmp 0x48cd2a */
        R24X_LOOPCHK();
        goto L_48cd2a;
        L_48cae0: COVX(0x48cae0);
        /* 48cae0 fxch st(1) */
        /* 48cae2 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)x[1]);
        /* 48cae6 fld st(1) */
        /* 48cae8 fmulp st(2), st */
        const double t292 = RX(x[2] * x[2]);
        /* 48caea fxch st(1) */
        /* 48caec fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t292);
        /* 48caf0 fmul st(0), st */
        const double t293 = RX(x[0] * x[0]);
        /* 48caf2 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t293);
        /* 48caf6 fld dword ptr [esp + 0x20] */
        const double t294 = (double)ldf((gp(g, esp) + 0x20));
        /* 48cafa fadd dword ptr [esp + 0x1c] */
        const double t295 = RX(t294 + (double)ldf((gp(g, esp) + 0x1c)));
        /* 48cafe fadd dword ptr [esp + 0x10] */
        const double t296 = RX(t295 + (double)ldf((gp(g, esp) + 0x10)));
        /* 48cb02 fldz  */
        /* 48cb04 fcom st(1) */
        const unsigned t297 = cmpcc(0.0, t296);
        /* 48cb06 fnstsw ax */
        ax_sw = swbase | t297 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48cb08 test ah, 0x5 */
        /* 48cb0b jp 0x48cb11 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t296; x[0] = n0_; x[1] = n1_; }
        goto L_48cb11;
        }
        { const double n0_ = 0.0; const double n1_ = t296; x[0] = n0_; x[1] = n1_; }
        goto L_48cb0d;
        L_48c8ad: COVX(0x48c8ad);
        /* 48c8ad call 0x8290a0 */
        R24X_CHK(1);
        CALL(sub_8290a0, 0x8290a0u, 0x48c8b2u, 1, 1);
        R24X_L_4: R24X_SEG(4, r24x_xd, 0);
        /* 48c8b2 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[0]);
        /* 48c8b6 fld dword ptr [esp + 0x20] */
        const double t298 = (double)ldf((gp(g, esp) + 0x20));
        /* 48c8ba fld dword ptr [0x8af004] */
        const double t299 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48c8c0 fucom st(1) */
        const unsigned t300 = cmpcc(t299, t298);
        /* 48c8c2 fnstsw ax */
        ax_sw = swbase | t300 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c8c4 fstp st(1) */
        /* 48c8c6 test ah, 0x44 */
        /* 48c8c9 jp 0x48c8db */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t299; x[0] = n0_; }
        goto L_48c8db;
        }
        { const double n0_ = t299; x[0] = n0_; }
        goto L_48c8cb;
        L_48cd2e: COVX(0x48cd2e);
        /* 48cd2e fmul st(0), st */
        const double t301 = RX(x[0] * x[0]);
        /* 48cd30 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t301);
        /* 48cd34 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[1]);
        /* 48cd38 fmul st(0), st */
        const double t302 = RX(x[2] * x[2]);
        /* 48cd3a fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t302);
        /* 48cd3e fld dword ptr [esp + 0x20] */
        const double t303 = (double)ldf((gp(g, esp) + 0x20));
        /* 48cd42 fadd dword ptr [esp + 0x1c] */
        const double t304 = RX(t303 + (double)ldf((gp(g, esp) + 0x1c)));
        /* 48cd46 fadd dword ptr [esp + 0x10] */
        const double t305 = RX(t304 + (double)ldf((gp(g, esp) + 0x10)));
        /* 48cd4a fldz  */
        /* 48cd4c fcom st(1) */
        const unsigned t306 = cmpcc(0.0, t305);
        /* 48cd4e fnstsw ax */
        ax_sw = swbase | t306 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48cd50 test ah, 0x5 */
        /* 48cd53 jp 0x48cd59 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t305; x[0] = n0_; x[1] = n1_; }
        goto L_48cd59;
        }
        { const double n0_ = 0.0; const double n1_ = t305; x[0] = n0_; x[1] = n1_; }
        goto L_48cd55;
        L_48cb11: COVX(0x48cb11);
        /* 48cb11 fstp st(1) */
        goto L_48cb13;
        L_48cb0d: COVX(0x48cb0d);
        /* 48cb0d fstp st(0) */
        /* 48cb0f jmp 0x48cb13 */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_48cb13;
        L_48c8db: COVX(0x48c8db);
        /* 48c8db fstp st(0) */
        /* 48c8dd lea esi, [esp + 0x24] */
        esi = (uint32_t)(esp + 0x24u);
        /* 48c8e1 call 0x77f3a0 */
        R24X_CHK(0);
        CALL(sub_77f3a0, 0x77f3a0u, 0x48c8e6u, 0, 1);
        R24X_L_5: R24X_SEG(5, r24x_xd, 0);
        /* 48c8e6 fstp st(0) */
        /* 48c8e8 mov esi, dword ptr [esp + 0xc] */
        esi = rd32((gp(g, esp) + 0xc));
        goto L_48c8ec;
        L_48c8cb: COVX(0x48c8cb);
        /* 48c8cb fst dword ptr [esp + 0x24] */
        XSTF((gp(g, esp) + 0x24), (float)x[0]);
        /* 48c8cf fld1  */
        /* 48c8d1 fstp dword ptr [esp + 0x28] */
        XSTF((gp(g, esp) + 0x28), (float)1.0);
        /* 48c8d5 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)x[0]);
        /* 48c8d9 jmp 0x48c8ec */
        goto L_48c8ec;
        L_48cd59: COVX(0x48cd59);
        /* 48cd59 fstp st(1) */
        goto L_48cd5b;
        L_48cd55: COVX(0x48cd55);
        /* 48cd55 fstp st(0) */
        /* 48cd57 jmp 0x48cd5b */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_48cd5b;
        L_48cb13: COVX(0x48cb13);
        /* 48cb13 call 0x8290a0 */
        R24X_CHK(1);
        CALL(sub_8290a0, 0x8290a0u, 0x48cb18u, 1, 1);
        R24X_L_6: R24X_SEG(6, r24x_xd, 0);
        /* 48cb18 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[0]);
        /* 48cb1c fld dword ptr [esp + 0x20] */
        const double t307 = (double)ldf((gp(g, esp) + 0x20));
        /* 48cb20 fld dword ptr [0x8af004] */
        const double t308 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48cb26 fucom st(1) */
        const unsigned t309 = cmpcc(t308, t307);
        /* 48cb28 fnstsw ax */
        ax_sw = swbase | t309 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48cb2a fstp st(1) */
        /* 48cb2c test ah, 0x44 */
        /* 48cb2f jp 0x48cb41 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t308; x[0] = n0_; }
        goto L_48cb41;
        }
        { const double n0_ = t308; x[0] = n0_; }
        goto L_48cb31;
        L_48c8ec: COVX(0x48c8ec);
        /* 48c8ec mov ecx, dword ptr [esp + 0x14] */
        ecx = rd32((gp(g, esp) + 0x14));
        /* 48c8f0 fld dword ptr [esp + 0x18] */
        const double t310 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c8f4 mov edx, dword ptr [esp + 0x24] */
        edx = rd32((gp(g, esp) + 0x24));
        /* 48c8f8 fstp dword ptr [esi + 0x10] */
        XSTF((gp(g, esi) + 0x10), (float)t310);
        /* 48c8fb mov eax, dword ptr [esp + 0x28] */
        eax = rd32((gp(g, esp) + 0x28));
        /* 48c8ff fld dword ptr [esp + 0x24] */
        const double t311 = (double)ldf((gp(g, esp) + 0x24));
        /* 48c903 fld dword ptr [esp + 0x28] */
        const double t312 = (double)ldf((gp(g, esp) + 0x28));
        /* 48c907 mov dword ptr [esi + 0x4], ecx */
        XW32((gp(g, esi) + 0x4), ecx);
        /* 48c90a mov ecx, dword ptr [esp + 0x2c] */
        ecx = rd32((gp(g, esp) + 0x2c));
        /* 48c90e mov dword ptr [esi + 0x14], edx */
        XW32((gp(g, esi) + 0x14), edx);
        /* 48c911 mov dword ptr [esi + 0x18], eax */
        XW32((gp(g, esi) + 0x18), eax);
        /* 48c914 mov dword ptr [esp + 0x10], 0x1 */
        XW32((gp(g, esp) + 0x10), 0x1u);
        /* 48c91c mov dword ptr [esi], 0x1 */
        XW32(gp(g, esi), 0x1u);
        /* 48c922 mov dword ptr [esi + 0x1c], ecx */
        XW32((gp(g, esi) + 0x1c), ecx);
        /* 48c925 call 0x859b6a */
        { const double n0_ = t312; const double n1_ = t311; x[0] = n0_; x[1] = n1_; }
        R24X_CHK(2);
        CALL(sub_859b6a, 0x859b6au, 0x48c92au, 2, 1);
        R24X_L_7: R24X_SEG(7, r24x_xd, 0);
        /* 48c92a fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[0]);
        /* 48c92e fld dword ptr [esp + 0x20] */
        const double t313 = (double)ldf((gp(g, esp) + 0x20));
        /* 48c932 fmul qword ptr [0x905658] */
        const double t314 = RX(t313 * ldd(g + (uint32_t)(0x905658u)));
        /* 48c938 call 0x8287c0 */
        { const double n0_ = t314; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x48c93du, 1, 0);
        R24X_L_8: R24X_SEG(8, r24x_xd, 0);
        /* 48c93d fld dword ptr [esp + 0x2c] */
        const double t315 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48c941 mov dword ptr [esi + 0xc], eax */
        XW32((gp(g, esi) + 0xc), eax);
        /* 48c944 call 0x86bc80 */
        { const double n0_ = t315; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86bc80, 0x86bc80u, 0x48c949u, 1, 1);
        R24X_L_9: R24X_SEG(9, r24x_xd, 0);
        /* 48c949 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[0]);
        /* 48c94d fld dword ptr [esp + 0x20] */
        const double t316 = (double)ldf((gp(g, esp) + 0x20));
        /* 48c951 fmul qword ptr [0x904db8] */
        const double t317 = RX(t316 * ldd(g + (uint32_t)(0x904db8u)));
        /* 48c957 call 0x8287c0 */
        { const double n0_ = t317; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x48c95cu, 1, 0);
        R24X_L_10: R24X_SEG(10, r24x_xd, 0);
        /* 48c95c fldz  */
        /* 48c95e mov dword ptr [esi + 0x8], eax */
        XW32((gp(g, esi) + 0x8), eax);
        /* 48c961 mov esi, dword ptr [esp + 0x8] */
        esi = rd32((gp(g, esp) + 0x8));
        /* 48c965 jmp 0x48c96b */
        { const double n0_ = 0.0; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_48c96b;
        L_48cd5b: COVX(0x48cd5b);
        /* 48cd5b call 0x8290a0 */
        R24X_CHK(1);
        CALL(sub_8290a0, 0x8290a0u, 0x48cd60u, 1, 1);
        R24X_L_11: R24X_SEG(11, r24x_xd, 0);
        /* 48cd60 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[0]);
        /* 48cd64 fld dword ptr [esp + 0x20] */
        const double t318 = (double)ldf((gp(g, esp) + 0x20));
        /* 48cd68 fld dword ptr [0x8af004] */
        const double t319 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48cd6e fucom st(1) */
        const unsigned t320 = cmpcc(t319, t318);
        /* 48cd70 fnstsw ax */
        ax_sw = swbase | t320 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48cd72 fstp st(1) */
        /* 48cd74 test ah, 0x44 */
        /* 48cd77 jp 0x48cd89 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t319; x[0] = n0_; }
        goto L_48cd89;
        }
        { const double n0_ = t319; x[0] = n0_; }
        goto L_48cd79;
        L_48cb41: COVX(0x48cb41);
        /* 48cb41 fstp st(0) */
        /* 48cb43 lea esi, [esp + 0x30] */
        esi = (uint32_t)(esp + 0x30u);
        /* 48cb47 call 0x77f3a0 */
        R24X_CHK(0);
        CALL(sub_77f3a0, 0x77f3a0u, 0x48cb4cu, 0, 1);
        R24X_L_12: R24X_SEG(12, r24x_xd, 0);
        /* 48cb4c fstp st(0) */
        /* 48cb4e mov esi, dword ptr [esp + 0xc] */
        esi = rd32((gp(g, esp) + 0xc));
        goto L_48cb52;
        L_48cb31: COVX(0x48cb31);
        /* 48cb31 fst dword ptr [esp + 0x30] */
        XSTF((gp(g, esp) + 0x30), (float)x[0]);
        /* 48cb35 fld1  */
        /* 48cb37 fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)1.0);
        /* 48cb3b fstp dword ptr [esp + 0x38] */
        XSTF((gp(g, esp) + 0x38), (float)x[0]);
        /* 48cb3f jmp 0x48cb52 */
        goto L_48cb52;
        L_48cd89: COVX(0x48cd89);
        /* 48cd89 fstp st(0) */
        /* 48cd8b lea esi, [esp + 0x3c] */
        esi = (uint32_t)(esp + 0x3cu);
        /* 48cd8f call 0x77f3a0 */
        R24X_CHK(0);
        CALL(sub_77f3a0, 0x77f3a0u, 0x48cd94u, 0, 1);
        R24X_L_13: R24X_SEG(13, r24x_xd, 0);
        /* 48cd94 fstp st(0) */
        goto L_48cd96;
        L_48cd79: COVX(0x48cd79);
        /* 48cd79 fst dword ptr [esp + 0x3c] */
        XSTF((gp(g, esp) + 0x3c), (float)x[0]);
        /* 48cd7d fld1  */
        /* 48cd7f fstp dword ptr [esp + 0x40] */
        XSTF((gp(g, esp) + 0x40), (float)1.0);
        /* 48cd83 fstp dword ptr [esp + 0x44] */
        XSTF((gp(g, esp) + 0x44), (float)x[0]);
        /* 48cd87 jmp 0x48cd96 */
        goto L_48cd96;
        L_48cb52: COVX(0x48cb52);
        /* 48cb52 mov edx, dword ptr [esp + 0x14] */
        edx = rd32((gp(g, esp) + 0x14));
        /* 48cb56 fld dword ptr [esp + 0x18] */
        const double t321 = (double)ldf((gp(g, esp) + 0x18));
        /* 48cb5a mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 48cb5e fstp dword ptr [esi + 0x10] */
        XSTF((gp(g, esi) + 0x10), (float)t321);
        /* 48cb61 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 48cb65 fld dword ptr [esp + 0x30] */
        const double t322 = (double)ldf((gp(g, esp) + 0x30));
        /* 48cb69 fld dword ptr [esp + 0x34] */
        const double t323 = (double)ldf((gp(g, esp) + 0x34));
        /* 48cb6d mov dword ptr [esi + 0x4], edx */
        XW32((gp(g, esi) + 0x4), edx);
        /* 48cb70 mov edx, dword ptr [esp + 0x38] */
        edx = rd32((gp(g, esp) + 0x38));
        /* 48cb74 mov dword ptr [esi + 0x14], eax */
        XW32((gp(g, esi) + 0x14), eax);
        /* 48cb77 mov dword ptr [esi + 0x18], ecx */
        XW32((gp(g, esi) + 0x18), ecx);
        /* 48cb7a mov dword ptr [esp + 0x10], 0x1 */
        XW32((gp(g, esp) + 0x10), 0x1u);
        /* 48cb82 mov dword ptr [esi], 0x1 */
        XW32(gp(g, esi), 0x1u);
        /* 48cb88 mov dword ptr [esi + 0x1c], edx */
        XW32((gp(g, esi) + 0x1c), edx);
        /* 48cb8b call 0x859b6a */
        { const double n0_ = t323; const double n1_ = t322; x[0] = n0_; x[1] = n1_; }
        R24X_CHK(2);
        CALL(sub_859b6a, 0x859b6au, 0x48cb90u, 2, 1);
        R24X_L_14: R24X_SEG(14, r24x_xd, 0);
        /* 48cb90 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[0]);
        /* 48cb94 fld dword ptr [esp + 0x20] */
        const double t324 = (double)ldf((gp(g, esp) + 0x20));
        /* 48cb98 fmul qword ptr [0x905658] */
        const double t325 = RX(t324 * ldd(g + (uint32_t)(0x905658u)));
        /* 48cb9e call 0x8287c0 */
        { const double n0_ = t325; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x48cba3u, 1, 0);
        R24X_L_15: R24X_SEG(15, r24x_xd, 0);
        /* 48cba3 fld dword ptr [esp + 0x38] */
        const double t326 = (double)ldf((gp(g, esp) + 0x38));
        /* 48cba7 mov dword ptr [esi + 0xc], eax */
        XW32((gp(g, esi) + 0xc), eax);
        /* 48cbaa call 0x86bc80 */
        { const double n0_ = t326; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86bc80, 0x86bc80u, 0x48cbafu, 1, 1);
        R24X_L_16: R24X_SEG(16, r24x_xd, 0);
        /* 48cbaf fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[0]);
        /* 48cbb3 fld dword ptr [esp + 0x20] */
        const double t327 = (double)ldf((gp(g, esp) + 0x20));
        /* 48cbb7 fmul qword ptr [0x904db8] */
        const double t328 = RX(t327 * ldd(g + (uint32_t)(0x904db8u)));
        /* 48cbbd call 0x8287c0 */
        { const double n0_ = t328; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x48cbc2u, 1, 0);
        R24X_L_17: R24X_SEG(17, r24x_xd, 0);
        /* 48cbc2 fldz  */
        /* 48cbc4 mov dword ptr [esi + 0x8], eax */
        XW32((gp(g, esi) + 0x8), eax);
        /* 48cbc7 mov esi, dword ptr [esp + 0x8] */
        esi = rd32((gp(g, esp) + 0x8));
        /* 48cbcb jmp 0x48cbd1 */
        { const double n0_ = 0.0; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_48cbd1;
        L_48cd96: COVX(0x48cd96);
        /* 48cd96 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 48cd9a fld dword ptr [esp + 0x18] */
        const double t329 = (double)ldf((gp(g, esp) + 0x18));
        /* 48cd9e mov ecx, dword ptr [esp + 0x3c] */
        ecx = rd32((gp(g, esp) + 0x3c));
        /* 48cda2 fstp dword ptr [ebx + 0x10] */
        XSTF((gp(g, ebx) + 0x10), (float)t329);
        /* 48cda5 mov edx, dword ptr [esp + 0x40] */
        edx = rd32((gp(g, esp) + 0x40));
        /* 48cda9 fld dword ptr [esp + 0x3c] */
        const double t330 = (double)ldf((gp(g, esp) + 0x3c));
        /* 48cdad fld dword ptr [esp + 0x40] */
        const double t331 = (double)ldf((gp(g, esp) + 0x40));
        /* 48cdb1 mov dword ptr [ebx + 0x4], eax */
        XW32((gp(g, ebx) + 0x4), eax);
        /* 48cdb4 mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 48cdb8 mov dword ptr [ebx + 0x14], ecx */
        XW32((gp(g, ebx) + 0x14), ecx);
        /* 48cdbb mov dword ptr [ebx + 0x18], edx */
        XW32((gp(g, ebx) + 0x18), edx);
        /* 48cdbe mov dword ptr [esp + 0x10], 0x1 */
        XW32((gp(g, esp) + 0x10), 0x1u);
        /* 48cdc6 mov dword ptr [ebx], 0x1 */
        XW32(gp(g, ebx), 0x1u);
        /* 48cdcc mov dword ptr [ebx + 0x1c], eax */
        XW32((gp(g, ebx) + 0x1c), eax);
        /* 48cdcf call 0x859b6a */
        { const double n0_ = t331; const double n1_ = t330; x[0] = n0_; x[1] = n1_; }
        R24X_CHK(2);
        CALL(sub_859b6a, 0x859b6au, 0x48cdd4u, 2, 1);
        R24X_L_18: R24X_SEG(18, r24x_xd, 0);
        /* 48cdd4 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[0]);
        /* 48cdd8 fld dword ptr [esp + 0x20] */
        const double t332 = (double)ldf((gp(g, esp) + 0x20));
        /* 48cddc fmul qword ptr [0x905658] */
        const double t333 = RX(t332 * ldd(g + (uint32_t)(0x905658u)));
        /* 48cde2 call 0x8287c0 */
        { const double n0_ = t333; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x48cde7u, 1, 0);
        R24X_L_19: R24X_SEG(19, r24x_xd, 0);
        /* 48cde7 fld dword ptr [esp + 0x44] */
        const double t334 = (double)ldf((gp(g, esp) + 0x44));
        /* 48cdeb mov dword ptr [ebx + 0xc], eax */
        XW32((gp(g, ebx) + 0xc), eax);
        /* 48cdee call 0x86bc80 */
        { const double n0_ = t334; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86bc80, 0x86bc80u, 0x48cdf3u, 1, 1);
        R24X_L_20: R24X_SEG(20, r24x_xd, 0);
        /* 48cdf3 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[0]);
        /* 48cdf7 fld dword ptr [esp + 0x20] */
        const double t335 = (double)ldf((gp(g, esp) + 0x20));
        /* 48cdfb fmul qword ptr [0x904db8] */
        const double t336 = RX(t335 * ldd(g + (uint32_t)(0x904db8u)));
        /* 48ce01 call 0x8287c0 */
        { const double n0_ = t336; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x48ce06u, 1, 0);
        R24X_L_21: R24X_SEG(21, r24x_xd, 0);
        /* 48ce06 fldz  */
        /* 48ce08 mov esi, dword ptr [esp + 0x8] */
        esi = rd32((gp(g, esp) + 0x8));
        /* 48ce0c mov dword ptr [ebx + 0x8], eax */
        XW32((gp(g, ebx) + 0x8), eax);
        /* 48ce0f jmp 0x48ce15 */
        { const double n0_ = 0.0; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_48ce15;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_48c5e0)
/* ---- 0x48C5E0 call memo (run.cfg coll_memo=0|1|2; chao-tick branch, 2026-11-06; default 0 = off, code path unchanged) ----
 * 0x48C5E0 is a pure function of (a) the 12-byte probe position at EDI, (b) the key node of the list at [0x1A5A400] whose +8 equals EDX
 * (its +0Ch attribute and +10h mesh head), (c) every node of the mesh list (next at +0 and the nine vertex floats at +18h..+38h, which
 * are the only node words the code reads: see the host fuzz in tools/x87sem/difftest/collmemo_diff.c) and (d) the CRT flags the hit-path
 * math calls test ([0x1D19BA4] SSE2, [0x1D18A5C], [0x17517F8]); the constants it loads (0x905B90 ..) are read-only data. Its results are
 * the six 8-dword result blocks at EDI+0Ch + 20h*k (dword 0 = hit flag, zeroed first and set to 1 by a hit; dword 4 = the float bound,
 * stored on every call; dwords 1,2,3,5,6,7 written only by a hit), EAX, ECX, EDX, EDI (stored as a delta from the probe address) and the x87 status word (condition bits cleared);
 * ESI / EBX / EBP are restored and ESP ends at entry + 4. Everything else it writes is the callee's own frame below the entry ESP (dead
 * after the return, as in the other natives). A per-(Chao = EBX, EDX) 2-way slot remembers the last call: a call whose probe, key node, mesh
 * digest (two 32-bit lanes over the walked list) and flags are all equal replays the recorded results without the triangle loop. The list
 * walks and the digest are done on every call, so a mesh edited in place simply misses. Only PC24 + round-to-nearest, the probe and nodes clear of the
 * callee's frame, lists up to 2048 nodes; anything else runs the exact code. Mode 2 (verify) runs the exact code on
 * every call, builds what the memo would have produced from the pre-call state and compares it with the real post-call state (F48MEMO line).
 * Replay does not write the callee's dead frame, so those words differ from the exact path (documented, like chao_walker). */
typedef struct {
    uint32_t valid, ebx, edx, node, attr, mesh, nn, d0, d1, flags, pos[3];
    uint32_t out[6][8]; uint32_t eax, ecx, edx_o, edi_o, swforce, swc1;
} f48m_t;
#define F48M_SETS 256
#define F48M_WAYS 4
static f48m_t f48m[F48M_SETS][F48M_WAYS]; static uint32_t f48m_rr;
typedef struct { f48m_t k; f48m_t *hit; uint32_t set, edi, esp, ebx, esi, ebp; uint8_t pre[0xc0]; uint16_t sw; } f48m_ctx;
static inline uint32_t f48m_rotl(uint32_t v, int r) { return (v << r) | (v >> (32 - r)); }
/* the whole decision (1 = memo may be used, key filled in c->k) */
static inline __attribute__((always_inline)) int f48m_key(const u8 *s, const u8 *g, f48m_ctx *c) {
    const uint32_t edi = rd32(s + N_EDI), edx = rd32(s + N_EDX), esp = rd32(s + N_ESP);
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    if ((cw & 0xF00u) != 0 || edi - (esp - 0x18Cu) < 0x190u) return 0;           /* PC24 + nearest; the probe record clear of the callee's frame */
    uint32_t n = 0, k = rd32(g + 0x1A5A400u);
    while (k && rd32(g + k + 8) != edx) { if (++n > 4096 || (uint32_t)(k - (esp - 0xC0u)) < 0xC0u) return 0; k = rd32(g + k); }
    if (!k || (uint32_t)(k - (esp - 0xC0u)) < 0xC0u) return 0;
    const uint32_t mesh = rd32(g + k + 0x10);
    if (!mesh) return 0;
    uint32_t a, b, nn;
    const sa2v_sc_chain *ch = ((uint32_t)(esp - (SC_BASE - 0x40u)) >= (SCC_POOL_BYTES + 0x100u)) ? sa2v_sc_chain_get(g, mesh) : NULL;
    if (ch) {
        nn = ch->nn; a = ch->d0; b = ch->d1;
    } else {
        a = 0x811C9DC5u; b = 0x9E3779B9u; nn = 0; uint32_t t = mesh;
        mpf_t mp; mpr_t mr; const int pf = sa2v_mesh_pf; if (pf) { mpf_init(&mp, t); if (pf & 4) mpr_begin(&mr, t); }
        do {
            if (nn >= 2048u || (uint32_t)(t - (esp - 0xC0u)) < 0xC0u) { if (pf & 4) mpr_end(&mr); return 0; }
            if (pf && !((pf & 4) && mpr_node(g, &mr, &mp, nn, t))) (void)mpf_node(g, &mp, t);
            const u8 *p = g + t;
            const uint32_t w0 = rd32(p), w6 = rd32(p + 0x18), w7 = rd32(p + 0x1c), w8 = rd32(p + 0x20), w9 = rd32(p + 0x24), w10 = rd32(p + 0x28),
                           w11 = rd32(p + 0x2c), w12 = rd32(p + 0x30), w13 = rd32(p + 0x34), w14 = rd32(p + 0x38);
            a = (f48m_rotl(a, 5) ^ w0) * 0x01000193u; b = (f48m_rotl(b, 7) ^ w6) * 0x85EBCA6Bu;
            a = (f48m_rotl(a, 5) ^ w7) * 0x01000193u; b = (f48m_rotl(b, 7) ^ w8) * 0x85EBCA6Bu;
            a = (f48m_rotl(a, 5) ^ w9) * 0x01000193u; b = (f48m_rotl(b, 7) ^ w10) * 0x85EBCA6Bu;
            a = (f48m_rotl(a, 5) ^ w11) * 0x01000193u; b = (f48m_rotl(b, 7) ^ w12) * 0x85EBCA6Bu;
            a = (f48m_rotl(a, 5) ^ w13) * 0x01000193u; b = (f48m_rotl(b, 7) ^ w14) * 0x85EBCA6Bu;
            nn++; t = w0;
        } while (t);
        if (pf & 4) mpr_end(&mr);
        sa2v_f48m_stat[6] += nn;
    }
    f48m_t *e = &c->k;
    e->valid = 1; e->ebx = rd32(s + N_EBX); e->edx = edx; e->node = k; e->attr = rd32(g + k + 0xc); e->mesh = mesh; e->nn = nn; e->d0 = a; e->d1 = b;
    e->flags = rd32(g + 0x1D19BA4u) ^ f48m_rotl(rd32(g + 0x1D18A5Cu), 11) ^ f48m_rotl(rd32(g + 0x17517F8u), 22);
    e->pos[0] = rd32(g + edi); e->pos[1] = rd32(g + edi + 4); e->pos[2] = rd32(g + edi + 8);
    c->edi = edi; c->esp = esp; c->ebx = e->ebx;
    c->set = ((e->ebx >> 4) * 0x9E3779B1u ^ edx * 0x85EBCA6Bu) >> 24;
    return 1;
}
static inline int f48m_same(const f48m_t *a, const f48m_t *b) {
    return a->valid && a->ebx == b->ebx && a->edx == b->edx && a->node == b->node && a->attr == b->attr && a->mesh == b->mesh && a->nn == b->nn &&
           a->d0 == b->d0 && a->d1 == b->d1 && a->flags == b->flags && a->pos[0] == b->pos[0] && a->pos[1] == b->pos[1] && a->pos[2] == b->pos[2];
}
/* what the exact function leaves in the probe region, built on top of the pre-call bytes `blk` (0xc0 bytes at EDI+0Ch) */
static inline void f48m_build(uint8_t *blk, const f48m_t *e) {
    for (int k = 0; k < 6; k++) {
        const uint32_t *o = e->out[k]; uint8_t *b = blk + 0x20 * k;
        wr32(b, o[0]); wr32(b + 0x10, o[4]);
        if (o[0]) { wr32(b + 4, o[1]); wr32(b + 8, o[2]); wr32(b + 0xc, o[3]); wr32(b + 0x14, o[5]); wr32(b + 0x18, o[6]); wr32(b + 0x1c, o[7]); }
    }
}
/* the x87 status word the exact path leaves: C0, C2, C3 cleared by the epilogue, TOP and every other bit kept, except C1 (bit 9) after a hit: the translated
 * callees of a hit leave C1 at a value that depends on the path, not on the incoming word (host garden, sw0 -> sw1 with hits: 0000->0000, 0000->0200,
 * 0200->0000, 0200->0200; without a hit it is unchanged), so a record with a hit forces the C1 it saw (swforce = 1, swc1). Nothing in the guest reads C1
 * (its tests are ah & 0x41 / 0x05 / 0x44); verify mode counts a status-word-only difference separately (F48MEMO "status-word-only"). */
static inline uint16_t f48m_sw(uint16_t sw0, const f48m_t *e) { uint16_t v = (uint16_t)(sw0 & ~0x4500u); if (e->swforce) v = (uint16_t)((v & ~0x200u) | e->swc1); return v; }
static inline void f48m_apply(u8 *s, u8 *g, const f48m_t *e, uint32_t edi, uint32_t esp) {
    f48m_build(g + edi + 0xc, e);
    wr32(s + N_EAX, e->eax); wr32(s + N_ECX, e->ecx); wr32(s + N_EDX, e->edx_o); wr32(s + N_EDI, edi + e->edi_o); wr32(s + N_ESP, esp + 4u);
    uint16_t sw; memcpy(&sw, s + N_SW, 2); sw = f48m_sw(sw, e); memcpy(s + N_SW, &sw, 2);
}
#ifndef __arm__
#define F48_HOST_CENSUS 1
static void *f48_impl(void *state, uint32_t pc, void *memory);
/* host census (SA2V_F48_CENSUS=1, land-broadphase study): per caller of 0x48C5E0, calls / mesh nodes walked / ns (inclusive), printed every 2048 calls */
#include <time.h>
#include <dlfcn.h>
static unsigned sa2v_host_frames(void) { static unsigned (*f)(void); if (!f) f = (unsigned (*)(void))dlsym(RTLD_DEFAULT, "g_frames_presented"); return f ? f() : 0u; }
static struct { uint32_t ret; uint64_t calls, nodes, ns; } f48c[16]; static uint64_t f48c_n; static int f48c_on = -1;

static void f48c_dump(void) {
    printf("F48CENSUS frames %u calls %llu\n", sa2v_host_frames(), (unsigned long long)f48c_n);
    for (int i = 0; i < 16; i++) if (f48c[i].calls) printf("F48CENSUS caller %06x calls %llu nodes %llu ns %llu\n", f48c[i].ret, (unsigned long long)f48c[i].calls, (unsigned long long)f48c[i].nodes, (unsigned long long)f48c[i].ns);
    fflush(stdout);
}
void *sub_48c5e0(void *state, uint32_t pc, void *memory) {
    if (f48c_on < 0) f48c_on = getenv("SA2V_F48_CENSUS") != NULL;
    if (!f48c_on) return f48_impl(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t ret = rd32(g + rd32(s + N_ESP)), edx = rd32(s + N_EDX);
    uint32_t nn = 0; for (uint32_t o = rd32(g + 0x1a5a400u); o && nn < 4096; o = rd32(g + o)) if (rd32(g + o + 8) == edx) { for (uint32_t m = rd32(g + o + 0x10); m && nn < 100000; m = rd32(g + m)) nn++; break; }
    struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
    void *r = f48_impl(state, pc, memory);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    int k = 0; while (k < 15 && f48c[k].calls && f48c[k].ret != ret) k++;
    f48c[k].ret = ret; f48c[k].calls++; f48c[k].nodes += nn; f48c[k].ns += (uint64_t)(t1.tv_sec - t0.tv_sec) * 1000000000ull + (uint64_t)(t1.tv_nsec - t0.tv_nsec);
    if (++f48c_n % 2048 == 0) f48c_dump();
    return r;
}
static void *f48_impl(void *state, uint32_t pc, void *memory)
#else
void *sub_48c5e0(void *state, uint32_t pc, void *memory)
#endif
{
    (void)pc;
    const uint32_t SELF = 0x48C5E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    f48m_ctx c; int act = 0;
    if (__builtin_expect(sa2v_f48_memo != 0, 0)) {
        sa2v_f48m_stat[0]++;
#ifndef __arm__
        if (!(sa2v_f48m_stat[0] & 0x1FFFu)) { extern void sa2v_f48_dump(void (*)(const char *)); sa2v_f48_dump(f48m_sink); }   /* host: the process ends with _exit */
#endif
        if (f48m_key(s, g, &c)) {
            f48m_t *w = f48m[c.set]; c.hit = 0;
            for (int wi = 0; wi < F48M_WAYS; wi++) if (f48m_same(&w[wi], &c.k)) { c.hit = &w[wi]; break; }
            if (c.hit && sa2v_f48_memo == 1) { sa2v_f48m_stat[1]++; sa2v_f48m_stat[7] += c.k.nn; f48m_apply(s, g, c.hit, c.edi, c.esp); NCOUNT(sa2v_native_logic2_calls[1]); return memory; }
            memcpy(&c.sw, s + N_SW, 2);
            if (c.hit) { memcpy(c.pre, g + c.edi + 0xc, 0xc0); c.esi = rd32(s + N_ESI); c.ebp = rd32(s + N_EBP); act = 3; }
            else act = 2;
        } else sa2v_f48m_stat[3]++;
    }
    R24X_WRAP(body_48c5e0);
    if (__builtin_expect(act != 0, 0)) {
        f48m_t r = c.k;
        for (int k = 0; k < 6; k++) for (int i = 0; i < 8; i++) r.out[k][i] = rd32(g + c.edi + 0xc + 0x20 * k + 4 * i);
        r.eax = rd32(s + N_EAX); r.ecx = rd32(s + N_ECX); r.edx_o = rd32(s + N_EDX); r.edi_o = rd32(s + N_EDI) - c.edi;
        { uint16_t swn; memcpy(&swn, s + N_SW, 2); const uint16_t sw0 = c.sw; (void)sw0; r.swforce = 0; for (int k = 0; k < 6; k++) r.swforce |= r.out[k][0] != 0; r.swc1 = swn & 0x200u; }
        if (act == 3) {
            sa2v_f48m_stat[1]++; sa2v_f48m_stat[7] += c.k.nn;
            uint8_t exp[0xc0]; memcpy(exp, c.pre, 0xc0); f48m_build(exp, c.hit);
            uint16_t sw; memcpy(&sw, s + N_SW, 2);
            const uint16_t esw = f48m_sw(c.sw, c.hit);
            const int bad_sw = sw != esw;
            const int bad = memcmp(exp, g + c.edi + 0xc, 0xc0) || c.hit->eax != r.eax || c.hit->ecx != r.ecx || c.hit->edx_o != r.edx_o || c.hit->edi_o != r.edi_o ||
                            rd32(s + N_ESP) != c.esp + 4u || rd32(s + N_EBX) != c.ebx || rd32(s + N_ESI) != c.esi || rd32(s + N_EBP) != c.ebp;
            if (bad_sw && !bad) sa2v_f48m_stat[8]++;
            if (bad || bad_sw) {
                if (bad) sa2v_f48m_stat[4]++;
                if (sa2v_f48m_stat[5] < 4) {
                    uint32_t o = 0; while (o < 0xc0 && !memcmp(exp + o, g + c.edi + 0xc + o, 4)) o += 4;
                    snprintf(f48m_msg[sa2v_f48m_stat[5]], sizeof f48m_msg[0], "F48MEMO MISMATCH edx %x edi %x mesh %x nn %u first block diff +%x (memo %08x real %08x) eax %x/%x ecx %x/%x edx %x/%x edi %x/%x sw %04x/%04x",
                             c.k.edx, c.edi, c.k.mesh, c.k.nn, 0xc + o, o < 0xc0 ? rd32(exp + o) : 0, o < 0xc0 ? rd32(g + c.edi + 0xc + o) : 0, c.hit->eax, r.eax, c.hit->ecx, r.ecx, c.hit->edx_o, r.edx_o, c.hit->edi_o, r.edi_o, esw, sw);
                    sa2v_f48m_stat[5]++;
                }
            }
            *c.hit = r;
        } else {
            sa2v_f48m_stat[2]++;
            f48m[c.set][f48m_rr++ & (F48M_WAYS - 1u)] = r;
        }
    }
    NCOUNT(sa2v_native_logic2_calls[1]);
    return memory;
}
static inline __attribute__((always_inline)) int body_4f0000(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(, r24x_xd, , 0)
        L_4f0000: COVX(0x4f0000);
        /* 4f0000 sub esp, 0x10 */
        const uint32_t t0 = (uint32_t)(esp - 0x10u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 4f0003 mov ecx, dword ptr [edx + 0xc] */
        ecx = rd32((gp(g, edx) + 0xc));
        /* 4f0006 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 4f0008 push esi */
        const uint32_t t2 = esi;
        esp -= 4; XW32(gp(g, esp), t2);
        /* 4f0009 mov esi, dword ptr [ecx] */
        esi = rd32(gp(g, ecx));
        /* 4f000b mov dword ptr [esp + 0x8], esi */
        XW32((gp(g, esp) + 0x8), esi);
        /* 4f000f fld dword ptr [esp + 0x8] */
        const double t3 = (double)ldf((gp(g, esp) + 0x8));
        /* 4f0013 fsub dword ptr [eax] */
        const double t4 = RX(t3 - (double)ldf(gp(g, eax)));
        /* 4f0015 mov esi, dword ptr [ecx + 0x4] */
        esi = rd32((gp(g, ecx) + 0x4));
        /* 4f0018 mov ecx, dword ptr [ecx + 0x8] */
        ecx = rd32((gp(g, ecx) + 0x8));
        /* 4f001b mov dword ptr [esp + 0xc], esi */
        XW32((gp(g, esp) + 0xc), esi);
        /* 4f001f fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t4);
        /* 4f0023 mov dword ptr [esp + 0x10], ecx */
        XW32((gp(g, esp) + 0x10), ecx);
        /* 4f0027 fld dword ptr [esp + 0xc] */
        const double t5 = (double)ldf((gp(g, esp) + 0xc));
        /* 4f002b mov edx, dword ptr [edx + 0x4] */
        edx = rd32((gp(g, edx) + 0x4));
        /* 4f002e fsub dword ptr [eax + 0x4] */
        const double t6 = RX(t5 - (double)ldf((gp(g, eax) + 0x4)));
        /* 4f0031 pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        /* 4f0032 fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t6);
        /* 4f0036 fld dword ptr [esp + 0xc] */
        const double t8 = (double)ldf((gp(g, esp) + 0xc));
        /* 4f003a fsub dword ptr [eax + 0x8] */
        const double t9 = RX(t8 - (double)ldf((gp(g, eax) + 0x8)));
        /* 4f003d fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t9);
        /* 4f0041 fld dword ptr [esp + 0x4] */
        const double t10 = (double)ldf((gp(g, esp) + 0x4));
        /* 4f0045 fld dword ptr [esp + 0x8] */
        const double t11 = (double)ldf((gp(g, esp) + 0x8));
        /* 4f0049 fld dword ptr [esp + 0xc] */
        const double t12 = (double)ldf((gp(g, esp) + 0xc));
        /* 4f004d fld st(1) */
        /* 4f004f fmulp st(2), st */
        const double t13 = RX(t11 * t11);
        /* 4f0051 fxch st(1) */
        /* 4f0053 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t13);
        /* 4f0056 fld dword ptr [esp] */
        const double t14 = (double)ldf(gp(g, esp));
        /* 4f0059 fld st(2) */
        /* 4f005b fmulp st(3), st */
        const double t15 = RX(t10 * t10);
        /* 4f005d fxch st(2) */
        /* 4f005f fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t15);
        /* 4f0062 fld dword ptr [esp] */
        const double t16 = (double)ldf(gp(g, esp));
        /* 4f0065 faddp st(2), st */
        const double t17 = RX(t14 + t16);
        /* 4f0067 fmul st(0), st */
        const double t18 = RX(t12 * t12);
        /* 4f0069 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t18);
        /* 4f006c fadd dword ptr [esp] */
        const double t19 = RX(t17 + (double)ldf(gp(g, esp)));
        /* 4f006f fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t19);
        /* 4f0072 fld dword ptr [esp] */
        const double t20 = (double)ldf(gp(g, esp));
        /* 4f0075 fld dword ptr [edx + 0x8] */
        const double t21 = (double)ldf((gp(g, edx) + 0x8));
        /* 4f0078 fcompp  */
        const unsigned t22 = cmpcc(t21, t20);
        /* 4f007a fnstsw ax */
        ax_sw = swbase | t22 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4f007c test ah, 0x41 */
        /* 4f007f jne 0x4f008a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_4f008a;
        }
        goto L_4f0081;
        L_4f008a: COVX(0x4f008a);
        /* 4f008a xor eax, eax */
        eax = 0u;
        /* 4f008c add esp, 0x10 */
        const uint32_t t23 = (uint32_t)(esp + 0x10u);
        esp = t23;
        /* 4f008f ret  */
        esp += 4;
        goto out;
        L_4f0081: COVX(0x4f0081);
        /* 4f0081 mov eax, 0x1 */
        eax = 0x1u;
        /* 4f0086 add esp, 0x10 */
        const uint32_t t24 = (uint32_t)(esp + 0x10u);
        esp = t24;
        /* 4f0089 ret  */
        esp += 4;
        goto out;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_4f0000)
void *sub_4f0000(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4F0000U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    R24X_WRAP(body_4f0000);
    NCOUNT(sa2v_native_logic2_calls[2]);
    return memory;
}
static inline __attribute__((always_inline)) void body_47ea90(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_47ea90: COVX(0x47ea90);
        /* 47ea90 sub esp, 0x14 */
        const uint32_t t0 = (uint32_t)(esp - 0x14u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 47ea93 mov ecx, dword ptr [eax + 0x34] */
        ecx = rd32((gp(g, eax) + 0x34));
        /* 47ea96 mov edx, dword ptr [edx + 0x34] */
        edx = rd32((gp(g, edx) + 0x34));
        /* 47ea99 mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 47ea9c fld dword ptr [eax + 0x8] */
        const double t2 = (double)ldf((gp(g, eax) + 0x8));
        /* 47ea9f mov eax, dword ptr [edx + 0x2c] */
        eax = rd32((gp(g, edx) + 0x2c));
        /* 47eaa2 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t2);
        /* 47eaa6 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 47eaa7 fld dword ptr [eax + 0x8] */
        const double t4 = (double)ldf((gp(g, eax) + 0x8));
        /* 47eaaa xor esi, esi */
        esi = 0u;
        /* 47eaac fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t4);
        /* 47eab0 fld dword ptr [ecx + 0x14] */
        const double t5 = (double)ldf((gp(g, ecx) + 0x14));
        /* 47eab3 fsub dword ptr [edx + 0x14] */
        const double t6 = R(t5 - (double)ldf((gp(g, edx) + 0x14)));
        /* 47eab6 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t6);
        /* 47eaba fld dword ptr [ecx + 0x18] */
        const double t7 = (double)ldf((gp(g, ecx) + 0x18));
        /* 47eabd fsub dword ptr [edx + 0x18] */
        const double t8 = R(t7 - (double)ldf((gp(g, edx) + 0x18)));
        /* 47eac0 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t8);
        /* 47eac4 fld dword ptr [ecx + 0x1c] */
        const double t9 = (double)ldf((gp(g, ecx) + 0x1c));
        /* 47eac7 fsub dword ptr [edx + 0x1c] */
        const double t10 = R(t9 - (double)ldf((gp(g, edx) + 0x1c)));
        /* 47eaca fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t10);
        /* 47eace fld dword ptr [esp + 0x4] */
        const double t11 = (double)ldf((gp(g, esp) + 0x4));
        /* 47ead2 fld dword ptr [esp + 0x8] */
        const double t12 = (double)ldf((gp(g, esp) + 0x8));
        /* 47ead6 fld dword ptr [esp + 0xc] */
        const double t13 = (double)ldf((gp(g, esp) + 0xc));
        /* 47eada fld st(1) */
        /* 47eadc fmulp st(2), st */
        const double t14 = R(t12 * t12);
        /* 47eade fld st(2) */
        /* 47eae0 fmulp st(3), st */
        const double t15 = R(t11 * t11);
        /* 47eae2 fxch st(1) */
        /* 47eae4 faddp st(2), st */
        const double t16 = R(t15 + t14);
        /* 47eae6 fmul st(0), st */
        const double t17 = R(t13 * t13);
        /* 47eae8 faddp st(1), st */
        const double t18 = R(t16 + t17);
        /* 47eaea fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t18);
        /* 47eaee fld dword ptr [esp + 0x10] */
        const double t19 = (double)ldf((gp(g, esp) + 0x10));
        /* 47eaf2 fadd dword ptr [esp + 0x14] */
        const double t20 = R(t19 + (double)ldf((gp(g, esp) + 0x14)));
        /* 47eaf6 fld dword ptr [esp + 0xc] */
        const double t21 = (double)ldf((gp(g, esp) + 0xc));
        /* 47eafa fld st(1) */
        /* 47eafc fmulp st(2), st */
        const double t22 = R(t20 * t20);
        /* 47eafe fxch st(1) */
        /* 47eb00 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t22);
        /* 47eb04 fld dword ptr [esp + 0x14] */
        const double t23 = (double)ldf((gp(g, esp) + 0x14));
        /* 47eb08 fcomp st(1) */
        const unsigned t24 = cmpcc(t23, t21);
        /* 47eb0a fnstsw ax */
        ax_sw = swbase | t24 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47eb0c test ah, 0x41 */
        /* 47eb0f jne 0x47eb16 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t21; x[0] = n0_; }
        goto L_47eb16;
        }
        { const double n0_ = t21; x[0] = n0_; }
        goto L_47eb11;
        L_47eb16: COVX(0x47eb16);
        /* 47eb16 push ecx */
        const uint32_t t25 = ecx;
        esp -= 4; wr32(gp(g, esp), t25);
        /* 47eb17 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 47eb1a call 0x47e960 */
        CALL(sub_47e960, 0x47e960u, 0x47eb1fu, 0, 0);
        /* 47eb1f add esp, 0x4 */
        const uint32_t t26 = (uint32_t)(esp + 0x4u);
        esp = t26;
        /* 47eb22 mov eax, esi */
        eax = esi;
        /* 47eb24 pop esi */
        const uint32_t t27 = rd32(gp(g, esp));
        esp += 4;
        esi = t27;
        /* 47eb25 add esp, 0x14 */
        const uint32_t t28 = (uint32_t)(esp + 0x14u);
        esp = t28;
        /* 47eb28 ret  */
        esp += 4;
        goto out;
        L_47eb11: COVX(0x47eb11);
        /* 47eb11 mov esi, 0x1 */
        esi = 0x1u;
        goto L_47eb16;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47ea90_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47ea90(s, g, SELF, 0); }
void *sub_47ea90(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x47EA90U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_47ea90(s, g, SELF, 1); else body_47ea90_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic2_calls[3]);
    return memory;
}
static inline __attribute__((always_inline)) int body_4273b0(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(, r24x_xd, , 0)
        L_4273b0: COVX(0x4273b0);
        /* 4273b0 sub esp, 0x8 */
        const uint32_t t0 = (uint32_t)(esp - 0x8u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 4273b3 fld dword ptr [ecx + 0x10] */
        const double t2 = (double)ldf((gp(g, ecx) + 0x10));
        /* 4273b6 fmul dword ptr [eax] */
        const double t3 = RX(t2 * (double)ldf(gp(g, eax)));
        /* 4273b8 fld dword ptr [ecx + 0x14] */
        const double t4 = (double)ldf((gp(g, ecx) + 0x14));
        /* 4273bb fmul dword ptr [eax + 0x4] */
        const double t5 = RX(t4 * (double)ldf((gp(g, eax) + 0x4)));
        /* 4273be faddp st(1), st */
        const double t6 = RX(t3 + t5);
        /* 4273c0 fld dword ptr [ecx + 0x18] */
        const double t7 = (double)ldf((gp(g, ecx) + 0x18));
        /* 4273c3 fmul dword ptr [eax + 0x8] */
        const double t8 = RX(t7 * (double)ldf((gp(g, eax) + 0x8)));
        /* 4273c6 faddp st(1), st */
        const double t9 = RX(t6 + t8);
        /* 4273c8 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t9);
        /* 4273cb fld dword ptr [ecx + 0x20] */
        const double t10 = (double)ldf((gp(g, ecx) + 0x20));
        /* 4273ce fmul dword ptr [eax] */
        const double t11 = RX(t10 * (double)ldf(gp(g, eax)));
        /* 4273d0 fld dword ptr [ecx + 0x24] */
        const double t12 = (double)ldf((gp(g, ecx) + 0x24));
        /* 4273d3 fmul dword ptr [eax + 0x4] */
        const double t13 = RX(t12 * (double)ldf((gp(g, eax) + 0x4)));
        /* 4273d6 faddp st(1), st */
        const double t14 = RX(t11 + t13);
        /* 4273d8 fld dword ptr [ecx + 0x28] */
        const double t15 = (double)ldf((gp(g, ecx) + 0x28));
        /* 4273db fmul dword ptr [eax + 0x8] */
        const double t16 = RX(t15 * (double)ldf((gp(g, eax) + 0x8)));
        /* 4273de faddp st(1), st */
        const double t17 = RX(t14 + t16);
        /* 4273e0 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t17);
        /* 4273e4 fld dword ptr [ecx + 0x4] */
        const double t18 = (double)ldf((gp(g, ecx) + 0x4));
        /* 4273e7 fmul dword ptr [eax + 0x4] */
        const double t19 = RX(t18 * (double)ldf((gp(g, eax) + 0x4)));
        /* 4273ea fld dword ptr [ecx] */
        const double t20 = (double)ldf(gp(g, ecx));
        /* 4273ec fmul dword ptr [eax] */
        const double t21 = RX(t20 * (double)ldf(gp(g, eax)));
        /* 4273ee faddp st(1), st */
        const double t22 = RX(t19 + t21);
        /* 4273f0 fld dword ptr [ecx + 0x8] */
        const double t23 = (double)ldf((gp(g, ecx) + 0x8));
        /* 4273f3 fmul dword ptr [eax + 0x8] */
        const double t24 = RX(t23 * (double)ldf((gp(g, eax) + 0x8)));
        /* 4273f6 faddp st(1), st */
        const double t25 = RX(t22 + t24);
        /* 4273f8 fstp dword ptr [edx] */
        XSTF(gp(g, edx), (float)t25);
        /* 4273fa fld dword ptr [esp] */
        const double t26 = (double)ldf(gp(g, esp));
        /* 4273fd fstp dword ptr [edx + 0x4] */
        XSTF((gp(g, edx) + 0x4), (float)t26);
        /* 427400 fld dword ptr [esp + 0x4] */
        const double t27 = (double)ldf((gp(g, esp) + 0x4));
        /* 427404 fstp dword ptr [edx + 0x8] */
        XSTF((gp(g, edx) + 0x8), (float)t27);
        /* 427407 add esp, 0x8 */
        const uint32_t t28 = (uint32_t)(esp + 0x8u);
        esp = t28;
        /* 42740a ret  */
        esp += 4;
        goto out;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_4273b0)
R24X_LEAN_EXPORT(sa2v_cjn_lean_4273b0, body_4273b0, 0x4273B0U)
void *sub_4273b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4273B0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    R24X_WRAP(body_4273b0);
    NCOUNT(sa2v_native_logic2_calls[4]);
    return memory;
}
static inline __attribute__((always_inline)) void body_42ba60(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_42ba60: COVX(0x42ba60);
        /* 42ba60 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42ba61 mov ebp, esp */
        ebp = esp;
        /* 42ba63 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 42ba66 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 42ba69 mov ecx, eax */
        ecx = eax;
        /* 42ba6b shr ecx, 0x18 */
        const uint32_t t2 = (uint32_t)(ecx >> 24);
        ecx = t2;
        /* 42ba6e mov byte ptr [0x1934740], cl */
        g[(uint32_t)(0x1934740u)] = (u8)(((ecx >> 0) & 0xFFu));
        /* 42ba74 mov edx, eax */
        edx = eax;
        /* 42ba76 mov ecx, eax */
        ecx = eax;
        /* 42ba78 mov byte ptr [0x1934743], al */
        g[(uint32_t)(0x1934743u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 42ba7d mov al, byte ptr [0x25f02d8] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x25f02d8u)]) & 0xFFu) << 0);
        /* 42ba82 shr edx, 0x10 */
        const uint32_t t3 = (uint32_t)(edx >> 16);
        edx = t3;
        /* 42ba85 shr ecx, 0x8 */
        const uint32_t t4 = (uint32_t)(ecx >> 8);
        ecx = t4;
        /* 42ba88 sub esp, 0x18 */
        const uint32_t t5 = (uint32_t)(esp - 0x18u);
        const uint32_t t6 = esp;
        esp = t5;
        /* 42ba8b mov byte ptr [0x1934741], dl */
        g[(uint32_t)(0x1934741u)] = (u8)(((edx >> 0) & 0xFFu));
        /* 42ba91 mov byte ptr [0x1934742], cl */
        g[(uint32_t)(0x1934742u)] = (u8)(((ecx >> 0) & 0xFFu));
        /* 42ba97 test al, 0x10 */
        const uint32_t t7 = (((eax >> 0) & 0xFFu) & 0x10u);
        /* 42ba99 je 0x42babf */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int8_t)t7 < 0);
        goto L_42babf;
        }
        fl_z = t7 == 0; fl_s = ((int8_t)t7 < 0);
        goto L_42ba9b;
        L_42babf: COVX(0x42babf);
        /* 42babf test al, 0x20 */
        const uint32_t t8 = (((eax >> 0) & 0xFFu) & 0x20u);
        /* 42bac1 je 0x42bb2a */
        if (t8 == 0) {
        fl_z = t8 == 0; fl_s = ((int8_t)t8 < 0);
        goto L_42bb2a;
        }
        fl_z = t8 == 0; fl_s = ((int8_t)t8 < 0);
        goto L_42bac3;
        L_42ba9b: COVX(0x42ba9b);
        /* 42ba9b lea edx, [esp + 0x4] */
        edx = (uint32_t)(esp + 0x4u);
        /* 42ba9f mov ecx, 0x25effd0 */
        ecx = 0x25effd0u;
        /* 42baa4 call 0x42da00 */
        CALL(sub_42da00, 0x42da00u, 0x42baa9u, 0, 0);
        /* 42baa9 mov edx, dword ptr [esp + 0x4] */
        edx = rd32((gp(g, esp) + 0x4));
        /* 42baad push edx */
        const uint32_t t9 = edx;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 42baae mov eax, 0x4 */
        eax = 0x4u;
        /* 42bab3 call 0x41f4e0 */
        CALL(sub_41f4e0, 0x41f4e0u, 0x42bab8u, 0, 0);
        /* 42bab8 add esp, 0x4 */
        const uint32_t t10 = (uint32_t)(esp + 0x4u);
        esp = t10;
        /* 42babb mov esp, ebp */
        esp = ebp;
        /* 42babd pop ebp */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        ebp = t11;
        /* 42babe ret  */
        esp += 4;
        goto out;
        L_42bb2a: COVX(0x42bb2a);
        /* 42bb2a mov ecx, dword ptr [0x1934740] */
        ecx = rd32(g + (uint32_t)(0x1934740u));
        /* 42bb30 push ecx */
        const uint32_t t12 = ecx;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 42bb31 mov eax, 0x4 */
        eax = 0x4u;
        /* 42bb36 call 0x41f4e0 */
        CALL(sub_41f4e0, 0x41f4e0u, 0x42bb3bu, 0, 0);
        /* 42bb3b add esp, 0x4 */
        const uint32_t t13 = (uint32_t)(esp + 0x4u);
        esp = t13;
        /* 42bb3e mov esp, ebp */
        esp = ebp;
        /* 42bb40 pop ebp */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebp = t14;
        /* 42bb41 ret  */
        esp += 4;
        goto out;
        L_42bac3: COVX(0x42bac3);
        /* 42bac3 lea eax, [esp + 0x8] */
        eax = (uint32_t)(esp + 0x8u);
        /* 42bac7 mov ecx, 0x1934740 */
        ecx = 0x1934740u;
        /* 42bacc call 0x42db70 */
        CALL(sub_42db70, 0x42db70u, 0x42bad1u, 0, 0);
        /* 42bad1 fld dword ptr [0x25effd0] */
        const double t15 = (double)ldf(g + (uint32_t)(0x25effd0u));
        /* 42bad7 fadd dword ptr [esp + 0x8] */
        const double t16 = R(t15 + (double)ldf((gp(g, esp) + 0x8)));
        /* 42badb lea edx, [esp + 0x4] */
        edx = (uint32_t)(esp + 0x4u);
        /* 42badf mov ecx, eax */
        ecx = eax;
        /* 42bae1 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t16);
        /* 42bae5 fld dword ptr [0x25effd4] */
        const double t17 = (double)ldf(g + (uint32_t)(0x25effd4u));
        /* 42baeb fadd dword ptr [esp + 0xc] */
        const double t18 = R(t17 + (double)ldf((gp(g, esp) + 0xc)));
        /* 42baef fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t18);
        /* 42baf3 fld dword ptr [0x25effd8] */
        const double t19 = (double)ldf(g + (uint32_t)(0x25effd8u));
        /* 42baf9 fadd dword ptr [esp + 0x10] */
        const double t20 = R(t19 + (double)ldf((gp(g, esp) + 0x10)));
        /* 42bafd fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t20);
        /* 42bb01 fld dword ptr [0x25effdc] */
        const double t21 = (double)ldf(g + (uint32_t)(0x25effdcu));
        /* 42bb07 fadd dword ptr [esp + 0x14] */
        const double t22 = R(t21 + (double)ldf((gp(g, esp) + 0x14)));
        /* 42bb0b fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t22);
        /* 42bb0f call 0x42da00 */
        CALL(sub_42da00, 0x42da00u, 0x42bb14u, 0, 0);
        /* 42bb14 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 42bb18 push eax */
        const uint32_t t23 = eax;
        esp -= 4; wr32(gp(g, esp), t23);
        /* 42bb19 mov eax, 0x4 */
        eax = 0x4u;
        /* 42bb1e call 0x41f4e0 */
        CALL(sub_41f4e0, 0x41f4e0u, 0x42bb23u, 0, 0);
        /* 42bb23 add esp, 0x4 */
        const uint32_t t24 = (uint32_t)(esp + 0x4u);
        esp = t24;
        /* 42bb26 mov esp, ebp */
        esp = ebp;
        /* 42bb28 pop ebp */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        ebp = t25;
        /* 42bb29 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_42ba60_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_42ba60(s, g, SELF, 0); }
void *sub_42ba60(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42BA60U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_42ba60(s, g, SELF, 1); else body_42ba60_pc53(s, g, SELF);
    NCOUNT(sa2v_native_logic2_calls[5]);
    return memory;
}

/* ---- Wave 80: Fast single-axis (-Y floor) land probe for 0x6C1D20 bouncing dropped rings ----
 * Matches 0x495390 + 0x48C5E0 slot 2 (-Y floor below py) using the existing sa2v_sc_bmask ZX bitmask
 * (bx[cx] & bz[cz]), skipping XY/YZ wall tests, remill 0x495390 loop, sqrtf, and f48_memo churn. */
extern void *sub_47cd60(void *state, uint32_t pc, void *memory);
static inline void w80_test_tri_y(
    float px, float py, float pz,
    float v0x, float v0y, float v0z,
    float v1x, float v1y, float v1z,
    float v2x, float v2y, float v2z,
    int *hit, float *best_y, float *bnx, float *bny, float *bnz) {
    const float c0 = (v1z - v0z) * (px - v0x) - (v1x - v0x) * (pz - v0z);
    const float c1 = (px - v1x) * (v2z - v1z) - (pz - v1z) * (v2x - v1x);
    if (f48_opp(c1, c0)) return;
    const float c2 = (px - v2x) * (v0z - v2z) - (v0x - v2x) * (pz - v2z);
    if (f48_opp(c1, c2) || f48_opp(c0, c2)) return;
    const float ax = v1x - v0x, ay = v1y - v0y, az = v1z - v0z;
    const float bx = v0x - v2x, by = v0y - v2y, bz = v0z - v2z;
    /* SA2 0x48AF70 uses FSUBRP -> n = b x a (NOT a x b; inverted n flips flat floors to (0,-1,0) -> 180 deg bounce underground!) */
    const float nx = az * by - ay * bz;
    const float ny = ax * bz - az * bx;
    const float nz = ay * bx - ax * by;
    if (ny * ny < 9.999999747378752e-05f) return;
    const float d_plane = -(v0x * nx + v0y * ny + v0z * nz);
    const float hit_y = -(d_plane + px * nx + pz * nz) / ny;
    if (hit_y < py && (!*hit || hit_y > *best_y)) {
        *hit = 1; *best_y = hit_y; *bnx = nx; *bny = ny; *bnz = nz;
    }
}
int sa2v_probe_floor_y(void *state, u8 *g, uint32_t esp0, float px, float py, float pz,
                       float *out_y, int32_t *out_ax, int32_t *out_az) {
    u8 *s = (u8 *)state;
    const uint32_t e = esp0 - 20u;
    wr32(g + e, 0xFFFFFFF0u);
    stf(g + e + 4u, px); stf(g + e + 8u, py); stf(g + e + 12u, pz); stf(g + e + 16u, 1.0f);
    wr32(s + N_ESP, e);
    sub_47cd60(s, 0x0047CD60u, g);
    wr32(s + N_ESP, esp0);

    const int32_t cnt = (int32_t)(int16_t)rd16z(g + 0x01DE9484u);
    if (cnt <= 0) return 0;
    const uint32_t arr = rd32(g + 0x01A5A2DCu);
    const uint32_t list_head = rd32(g + 0x01A5A400u);
    if (!arr || !list_head) return 0;

    int hit = 0;
    float best_y = -1000000.0f, bnx = 0.0f, bny = 1.0f, bnz = 0.0f;
    const float T = 48400.0f;

    for (int32_t i = 0; i < cnt; i++) {
        const uint32_t ent = arr + (uint32_t)i * 12u;
        const uint32_t flags = rd32(g + ent);
        if (flags & 0x2002u) continue;
        const uint32_t obj = rd32(g + ent + 4u);
        if (!obj) continue;
        if (rd32(g + ent + 8u) != 0u) {
            const float dx = ldf(g + obj + 8u) - px;
            const float dy = ldf(g + obj + 12u) - py;
            const float dz = ldf(g + obj + 16u) - pz;
            float scl = ldf(g + obj + 0x20u);
            const float sy = ldf(g + obj + 0x24u), sz = ldf(g + obj + 0x28u);
            if (sy > scl) scl = sy;
            if (sz > scl) scl = sz;
            const uint32_t mdl = rd32(g + obj + 4u);
            if (!mdl) continue;
            const float rad = ldf(g + mdl + 0x24u) * scl;
            if (!(rad >= 0.0f) || (dx * dx + dy * dy + dz * dz) > rad * rad) continue;
        }
        uint32_t t1 = 0u;
        for (uint32_t o = list_head; o; o = rd32(g + o)) {
            if (rd32(g + o + 8u) == obj) { t1 = rd32(g + o + 0x10u); break; }
        }
        if (!t1) continue;

        uint32_t start_idx = 0u;
        const sa2v_sc_chain *ch = sa2v_sc_chain_get_sub(g, t1, &start_idx);
        if (ch && ch->ok_f48 && ch->bmask >= 0) {
            if (px < ch->min_x && (px - ch->min_x) * (px - ch->min_x) > T) continue;
            if (px > ch->max_x && (px - ch->max_x) * (px - ch->max_x) > T) continue;
            const sa2v_sc_bmask *bm = &sa2v_scc_bmasks[ch->bmask];
            const uint32_t cx = scc_bm_bin_n(px, bm->mn_x, bm->mx_x, bm->inv_x, SCC_BM_XZBINS);
            const uint32_t cz = scc_bm_bin_n(pz, bm->mn_z, bm->mx_z, bm->inv_z, SCC_BM_XZBINS);
            const uint32_t *bxp = bm->bx[cx], *bzp = bm->bz[cz], *mzx = bm->m_not_zx;
            const uint32_t nw = bm->nw, w0 = start_idx >> 5;
            const uint32_t first_mask = ~((1u << (start_idx & 31u)) - 1u);
            const sa2v_scc_tri *tris = &sa2v_scc_tris[ch->off];
            const uint32_t ok_v12 = ch->ok_v12_f48;
            const float *xs = &sa2v_scc_x[ch->off], *ys = &sa2v_scc_y[ch->off], *zs = &sa2v_scc_z[ch->off];
            const uint32_t *ad = &sa2v_scc_addr[ch->off];
            for (uint32_t w = w0; w < nw; w++) {
                uint32_t cand = (bxp[w] & bzp[w]) | mzx[w];
                if (w == w0) cand &= first_mask;
                while (cand) {
                    const uint32_t k = (uint32_t)__builtin_ctz(cand); cand &= cand - 1u;
                    const uint32_t idx = (w << 5) | k;
                    if (__builtin_expect(ok_v12, 1)) {
                        const sa2v_scc_tri *tr = &tris[idx];
                        const float dx = px - tr->v0x, d1 = dx * dx;
                        if (d1 > T) continue;
                        const float dz = pz - tr->v0z, d2 = d1 + dz * dz;
                        if (d2 > T) continue;
                        const float dy = py - tr->v0y, d3 = d2 + dy * dy;
                        if (d3 > T) continue;
                        if ((tr->tmask & 4u) && (px < tr->tmnx || px > tr->tmxx || pz < tr->tmnz || pz > tr->tmxz)) continue;
                        w80_test_tri_y(px, py, pz, tr->v0x, tr->v0y, tr->v0z,
                                       tr->v1x, tr->v1y, tr->v1z, tr->v2x, tr->v2y, tr->v2z,
                                       &hit, &best_y, &bnx, &bny, &bnz);
                    } else {
                        const float v0x = xs[idx], dx = px - v0x, d1 = dx * dx;
                        if (d1 > T) continue;
                        const float v0z = zs[idx], dz = pz - v0z, d2 = d1 + dz * dz;
                        if (d2 > T) continue;
                        const float v0y = ys[idx], dy = py - v0y, d3 = d2 + dy * dy;
                        if (d3 > T) continue;
                        const u8 *n = g + ad[idx];
                        w80_test_tri_y(px, py, pz, v0x, v0y, v0z,
                                       ldf(n + 0x24u), ldf(n + 0x28u), ldf(n + 0x2Cu),
                                       ldf(n + 0x30u), ldf(n + 0x34u), ldf(n + 0x38u),
                                       &hit, &best_y, &bnx, &bny, &bnz);
                    }
                }
            }
        } else {
            for (uint32_t t = t1; t; t = rd32(g + t)) {
                const u8 *n = g + t;
                const float v0x = ldf(n + 0x18u), dx = px - v0x, d1 = dx * dx;
                if (d1 > T) continue;
                const float v0z = ldf(n + 0x20u), dz = pz - v0z, d2 = d1 + dz * dz;
                if (d2 > T) continue;
                const float v0y = ldf(n + 0x1Cu), dy = py - v0y, d3 = d2 + dy * dy;
                if (d3 > T) continue;
                w80_test_tri_y(px, py, pz, v0x, v0y, v0z,
                               ldf(n + 0x24u), ldf(n + 0x28u), ldf(n + 0x2Cu),
                               ldf(n + 0x30u), ldf(n + 0x34u), ldf(n + 0x38u),
                               &hit, &best_y, &bnx, &bny, &bnz);
            }
        }
    }
    if (!hit) return 0;
    const float len2 = bnx * bnx + bny * bny + bnz * bnz;
    float nx = 0.0f, ny = 1.0f, nz = 0.0f;
    if (len2 > 0.0f) {
        const float inv = 1.0f / sqrtf(len2);
        nx = bnx * inv; ny = bny * inv; nz = bnz * inv;
    }
    if (nz > 1.0f) nz = 1.0f; else if (nz < -1.0f) nz = -1.0f;
    *out_y = best_y;
    *out_ax = (int32_t)((double)asinf(nz) * 10430.38043493439);
    *out_az = (int32_t)((double)atan2f(nx, ny) * (-10430.38043493439));
    return 1;
}
