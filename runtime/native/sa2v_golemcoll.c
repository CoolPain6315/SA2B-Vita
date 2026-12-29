/* sa2v_golemcoll.c: exact x86c natives of the dynamic-collision rebuild walk 0x48B9F0 and its per-node polygon builder
 * (golemcoll helper, 2026-10-30, branch golemcoll from rc25 da88f96; generator tools/golemcoll/gen.sh).
 *
 * Why (Vita census, evidence/ab-census-20261030-1103-boss-f5ec2895-192_168_0_11-{05-s64-c0,06-s67-c7}/1/log.txt, CPUSECT
 * col48be80): both Egg Golem fights (stages 64 / 67) pay ~4.8 ms per call of the candidate gathering 0x48BE80 (two calls
 * per frame) against 0.19 ms in Hot Shot. VERIFIED by disassembly (PERFORMANCE.md 2026-10-30 golemcoll entry): 0x48BE80,
 * after the native 0x47D160 scan, refreshes the dynamic polygon list [0x1A5A400]; a near-list entry whose flags have
 * 08000000h set (a moving collision object) is ALWAYS taken out of the list and rebuilt: 1 KB memset of the bucket table
 * 0x19EDC00, matrix set-up, then 0x48B9F0(object, flags, entry). 0x48B9F0 walks the object tree (matrix push, translate
 * 0x427470, rotate 0x427680 / 0x4275B0 / 0x4274E0, scale 0x427750, children first, then 0x48B610 on the node, return the
 * sibling); 0x48B610 is the x87-heavy part: per mesh set, per strip 0x48B510 transforms the vertices (njCalcPoint 0x426CC0
 * per vertex, guest stack), then per triangle centre, bucket 0x4974F0 (_ftol 0x8287C0, a record popped from the pool
 * [0x1A5A3F8] into the bucket by height), the three corners, the centre-relative extents, the largest extent into
 * [0x1DDE260], the bounding radius (two FCOM max steps) and the material attribute. All four were translated (remill);
 * nothing of it was native.
 *
 * What: 0x48B9F0, 0x48B610, 0x48B510 and 0x4974F0 translated by x86c (tools/x87sem/x86c, unchanged; listing nops that
 * are no branch target dropped) from the game executable, X86C_FNSTSW_STATE=1, the x87 semantics of sa2v_collresp2.c
 * (R() = the translated code's PC24 rounding, float stores rounded to float with quiet NaN, FCOM + FNSTSW images).
 * The helpers are nh_* natives called only from these natives (0x48B9F0's own recursion included); the matrix natives,
 * njCalcPoint, _chkstk 0x7BDEE0 and _ftol are guest CALLs through the state. No cache, no skipped work: the same
 * instructions, every guest store, in order. Not reproduced (dead after the return, as in the other x86c natives):
 * FOP/FIP, the tag word, the integer flags, x87 register slots above TOP.
 *
 * Key: run.cfg golem_coll= (host env SA2V_GOLEM_COLL), default 0 = the translated 0x48B9F0 (linked renamed tsx_48b9f0):
 * one load and a branch per call. 1 = the natives. 2 = verify (hardware and host): every top-level call runs the native,
 * then (state block, guest stack window, matrix-stack window, the pool records the native popped, the bucket table and the
 * globals restored) the translated walk; the game continues with the translated result; GOLEMCOLL line: calls, nodes,
 * polygons, verified, mismatches (field mask, first field + byte), overflow (a window too small: compared as far as saved).
 * Live A/B (ab_live): golem_coll 0/1. */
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
#define R(x) (p24 ? r24(x) : (x))

#ifndef COVX
#define COVX(a)                 /* a coverage hook for the difftest (empty in the game) */
#endif
#define X86C_PROLOGUE_N(din) \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (((unsigned)sw0 >> 11) + (din)) & 7u; unsigned top_out = top0; \
    uint32_t swbase = sw0 & ~0x3800u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; (void)SELF; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase;
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top_out << 11)); memcpy(s + N_SW, &sw_, 2); }
/* Remill state outside offsets_*.h (same layout on both targets; checked by the static assertion): the x87 status
 * flags FCOM sets and FNSTSW copies (FPUStatusFlags, bytes c0 1, c1 3, c2 5, c3 7, pe 9, ue 11, oe 13, ze 15, de 17,
 * ie 19, 32 bytes before the FXSAVE area) and the integer ZF (ArithFlags byte 7, 145 bytes before EAX). */
#define N_SWF (N_CW - 32)
#define N_ZF  (N_EAX - 145)
_Static_assert(N_SWF == (N_ST0 & ~15) + 256, "x87 status flags follow the x87 stack and MMX");
/* FCOM/FUCOM (condition codes fcc as cmpcc gives them) + FNSTSW as the translated code does them: C0/C2/C3 into the
 * state's flags, the image = B/ES/SF of the status word, the flags (C1 and the exception flags as the state holds them),
 * TOP; the image is also the new status word (swbase keeps everything but TOP) */
#define X86C_FNSTSW(fcc, d) ({ \
        u8 *f_ = s + N_SWF; const unsigned c_ = (fcc); \
        f_[1] = (u8)((c_ >> 8) & 1u); f_[5] = (u8)((c_ >> 10) & 1u); f_[7] = (u8)((c_ >> 14) & 1u); \
        const uint32_t i_ = (swbase & 0x80C0u) | c_ | (f_[3] & 1u) << 9 | (f_[9] & 1u) << 5 | (f_[11] & 1u) << 4 | \
            (f_[13] & 1u) << 3 | (f_[15] & 1u) << 2 | (f_[17] & 1u) << 1 | (f_[19] & 1u); \
        swbase = i_; i_ | (((top0 - (d)) & 7u) << 11); })
/* ST-in / ST-out conventions: x[0..n) from / to ST0.. (n values below the depth-0 TOP) */
#define X86C_LOAD_ST(n) \
    for (unsigned i_ = 0; i_ < (n); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (n) + i_) & 7u), 8)
#define X86C_RET_ST(n) do { \
        for (unsigned i_ = 0; i_ < (n); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (n) + i_) & 7u), &x[i_], 8); \
        top_out = (top0 - (n)) & 7u; \
    } while (0)
/* call fn (guest va) with d0 x87 values in ST0.. on the way in and d1 on the way out */
extern int sa2v_golem_coll;
static inline int ftol_direct(double v, uint32_t *eax) {
    if (v >= -2147483648.0 && v < 2147483648.0) { *eax = (uint32_t)(int32_t)v; return 1; }
    return 0;
}
static inline void calcpt_direct(u8 *g, uint32_t m_va, uint32_t v_va, uint32_t d_va, int vec_only, int p24) {
    const u8 *m = g + m_va, *v = g + v_va;
    const float vx = ldf(v), vy = ldf(v + 4), vz = ldf(v + 8);
    float ox, oy, oz;
    if (p24) {
        ox = (ldf(m + 4) * vy + ldf(m + 0) * vx) + ldf(m + 8) * vz;
        oy = (ldf(m + 16) * vx + ldf(m + 20) * vy) + ldf(m + 24) * vz;
        oz = (ldf(m + 32) * vx + ldf(m + 36) * vy) + ldf(m + 40) * vz;
        if (!vec_only) { ox += ldf(m + 12); oy += ldf(m + 28); oz += ldf(m + 44); }
    } else {
        ox = (float)(((double)ldf(m + 4) * vy + (double)ldf(m + 0) * vx) + (double)ldf(m + 8) * vz);
        oy = (float)(((double)ldf(m + 16) * vx + (double)ldf(m + 20) * vy) + (double)ldf(m + 24) * vz);
        oz = (float)(((double)ldf(m + 32) * vx + (double)ldf(m + 36) * vy) + (double)ldf(m + 40) * vz);
        if (!vec_only) { ox = (float)((double)ldf(m + 12) + ox); oy = (float)((double)ldf(m + 28) + oy); oz = (float)((double)ldf(m + 44) + oz); }
    }
    stf(g + d_va, ox); stf(g + d_va + 4, oy); stf(g + d_va + 8, oz);
}
static inline int bkt_4974f0_direct(u8 *g, float y, uint32_t *out_eax, uint32_t *out_ecx, uint32_t *out_edx) {
    uint32_t yi;
    if (!ftol_direct((double)y, &yi)) return 0;
    int32_t c = ((int32_t)yi >> 4) + 0x40;
    if (c < 0) c = 0; else if (c > 0x7f) c = 0x7f;
    const uint32_t uc = (uint32_t)c;
    const uint32_t a = rd32(g + 0x1a5a3f8u);
    const uint32_t nxt = rd32(g + a);
    if (!nxt) { *out_eax = 0u; *out_ecx = uc; *out_edx = 0u; return 1; }
    wr32(g + 0x1a5a3f8u, nxt);
    const uint32_t h = rd32(g + (uc * 8u + 0x19edc00u));
    wr32(g + a, h);
    if (!h) wr32(g + (uc * 8u + 0x19edc04u), a);
    else wr32(g + h + 4u, a);
    wr32(g + (uc * 8u + 0x19edc00u), a);
    wr32(g + a + 4u, 0u);
    *out_eax = a; *out_ecx = uc; *out_edx = h;
    return 1;
}
static inline void b510_direct(u8 *g, uint32_t esi, int p24, uint32_t *out_eax, uint32_t *out_edx) {
    const uint32_t ty = rd32(g + esi);
    uint32_t ret = 0u, ptr = 0u;
    int32_t cnt = 0;
    if (ty == 0x8000u || ty == 0xC000u) {
        ptr = rd32(g + esi + 8u);
        const int16_t w0 = (int16_t)rd16z(g + ptr);
        cnt = (int32_t)(w0 & 0x7FFF);
        if (w0 < 0) ret = 1u;
        if (cnt > 0x400) cnt = 0x400;
        wr32(g + esi + 4u, (uint32_t)cnt);
        ptr += 2u;
        wr32(g + esi + 8u, ptr);
    } else if (ty == 0u || ty == 0x4000u) {
        cnt = (int32_t)rd32(g + esi + 4u);
        ptr = rd32(g + esi + 8u);
    } else {
        *out_eax = 0u;
        return;
    }
    uint32_t dst = esi + 0x10u;
    if (cnt > 0) {
        const u8 *m = g + rd32(g + 0x1A557FCu);
        const float m0 = ldf(m + 0), m1 = ldf(m + 4), m2 = ldf(m + 8), m3 = ldf(m + 12);
        const float m4 = ldf(m + 16), m5 = ldf(m + 20), m6 = ldf(m + 24), m7 = ldf(m + 28);
        const float m8 = ldf(m + 32), m9 = ldf(m + 36), m10 = ldf(m + 40), m11 = ldf(m + 44);
        const uint32_t vbase = rd32(g + rd32(g + esi + 0x0Cu));
        for (int32_t k = 0; k < cnt; k++, ptr += 2u, dst += 12u) {
            const int32_t idx = (int32_t)(int16_t)rd16z(g + ptr);
            const u8 *vp = g + (uint32_t)(vbase + (uint32_t)(idx * 12));
            const float vx = ldf(vp), vy = ldf(vp + 4), vz = ldf(vp + 8);
            float ox, oy, oz;
            if (p24) {
                ox = ((m1 * vy + m0 * vx) + m2 * vz) + m3;
                oy = ((m4 * vx + m5 * vy) + m6 * vz) + m7;
                oz = ((m8 * vx + m9 * vy) + m10 * vz) + m11;
            } else {
                ox = (float)((double)m3 + (((double)m1 * vy + (double)m0 * vx) + (double)m2 * vz));
                oy = (float)((double)m7 + (((double)m4 * vx + (double)m5 * vy) + (double)m6 * vz));
                oz = (float)((double)m11 + (((double)m8 * vx + (double)m9 * vy) + (double)m10 * vz));
            }
            stf(g + dst, ox); stf(g + dst + 4u, oy); stf(g + dst + 8u, oz);
        }
        wr32(g + esi + 8u, ptr);
    }
    *out_eax = ret;
    *out_edx = dst;
}
static uint32_t b610_direct(u8 *g, uint32_t node, int p24);
#define CALL(fn, va, ret, d0, d1) do { \
        if (sa2v_golem_coll == 1) { \
            if ((va) == 0x48b610u && (d0) == 0) { eax = b610_direct(g, rd32(g + esp), p24); break; } \
            if ((va) == 0x426cc0u && (d0) == 0) { calcpt_direct(g, eax, ecx, edx, g[esp] != 0, p24); break; } \
            if ((va) == 0x8287c0u && (d0) == 1 && (d1) == 0 && ftol_direct(x[0], &eax)) break; \
            if ((va) == 0x4974f0u && (d0) == 0 && bkt_4974f0_direct(g, ldf(g + esp), &eax, &ecx, &edx)) break; \
            if ((va) == 0x48b510u && (d0) == 0) { b510_direct(g, esi, p24, &eax, &edx); break; } \
        } \
        if ((va) == 0x7a62f0u && (d0) == 0 && mcpy_direct(g, esp, (ret), &eax, &ecx, &edx, ebp, esi, edi)) break;   /* memcpy */ \
        if ((va) == 0x7acde0u && (d0) == 0 && mset_direct(g, esp, (ret), &eax, &ecx, &edx, edi)) break;            /* memset */ \
        if ((va) == 0x8290a0u && (d0) == 1 && (d1) == 1) {   /* _CIsqrt: its direct path without the guest call */ \
            double r_; uint16_t sw_ = (uint16_t)(swbase | (((top0 - 1u) & 7u) << 11)); \
            if (cis_direct(s, g, (uint32_t)(esp - 4), x[0], sw_, &r_, &eax, &ecx, &edx, &sw_, ebx, ebp, esi, edi)) { \
                wr32(g + (uint32_t)(esp - 4), (ret)); \
                memcpy(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), &r_, 8); memcpy(s + N_SW, &sw_, 2); \
                swbase = sw_ & ~0x3800u; x[0] = r_; break; \
            } \
        } \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        fn(s, (va), g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)

/* CRT memcpy 0x7A62F0 / memset 0x7ACDE0 without the guest call (the matrix-stack pushes: 30h bytes, dword aligned), for
 * `call` with no x87 value in or out. A = ESP at the call (the arguments: dst, src / value byte, n). Only the paths these
 * calls take; anything else returns 0 untouched and the CALL is made. Every guest write is made, in the guest's order:
 *  memcpy: n % 4 == 0, 32 <= n < 100h (no SSE path: [0x1D19BA4] is read only for n >= 100h), dst % 4 == 0, no overlap
 *   (the forward path: CMP EDI, ESI / JBE, or EDI >= src + n): PUSH EBP / EDI / ESI (with the return address: [A-4..A-16]),
 *   REP MOVSD, the jump table's n % 4 == 0 exit 0x7A6474: EAX = dst, ECX = 0 (REP count), EDX = n & 3 = 0, the rest restored;
 *  memset: n % 4 == 0, n >= 4, dst % 4 == 0, not (value 0 and n >= 100h) (the SSE path): PUSH EDI ([A-8]), REP STOSD of the
 *   byte times 01010101h, EAX = [ESP + 8] = dst, ECX = 0, EDX = n & 3 = 0.
 * The integer flags are not produced (dead: the call sites test none before writing them). */
static inline int mcpy_direct(u8 *g, uint32_t a, uint32_t ret, uint32_t *eax, uint32_t *ecx, uint32_t *edx,
                              uint32_t ebp, uint32_t esi, uint32_t edi) {
    const uint32_t d = rd32(g + a), sr = rd32(g + a + 4u), n = rd32(g + a + 8u);
    if ((n & 3u) || n < 32u || n >= 0x100u || (d & 3u)) return 0;
    if (!((uint64_t)d + n <= sr || (uint64_t)sr + n <= d)) return 0;
    wr32(g + a - 4u, ret); wr32(g + a - 8u, ebp); wr32(g + a - 12u, edi); wr32(g + a - 16u, esi);
    memmove(g + d, g + sr, n);
    *eax = d; *ecx = 0; *edx = 0;
    return 1;
}
static inline int mset_direct(u8 *g, uint32_t a, uint32_t ret, uint32_t *eax, uint32_t *ecx, uint32_t *edx, uint32_t edi) {
    const uint32_t d = rd32(g + a), c = g[a + 4u], n = rd32(g + a + 8u);
    if (n < 4u || (n & 3u) || (d & 3u) || (c == 0 && n >= 0x100u)) return 0;
    wr32(g + a - 4u, ret); wr32(g + a - 8u, edi);
    memset(g + d, (int)c, n);
    *eax = d; *ecx = 0; *edx = 0;
    return 1;
}
/* direct callees (translated, or natives elsewhere) */
gfn sub_82c288, sub_8290bd, sub_8290a0;   /* the CALL macro's _CIsqrt path (unused here) */
#include "sa2v_native_sqrt.h"
#include <stdlib.h>
#include <stdio.h>

int sa2v_golem_coll;   /* run.cfg golem_coll= (main.c) / host env SA2V_GOLEM_COLL: 1 = natives, 2 = verify */
/* counters (one add each, cheap next to the work they count): dispatcher calls; native nodes (0x48B9F0), node polygon
 * builds (0x48B610), strips (0x48B510), polygons bucketed (0x4974F0) */
static uint32_t gc_calls, gc_fn[4], gc_ver, gc_mism, gc_mfield, gc_first = 0xFFFFFFFFu, gc_first_off, gc_over;
/* verify only: the deepest guest ESP and the highest matrix-stack top seen at a native node's entry */
static uint32_t gc_minesp, gc_maxp;
#define GC_FN(i) (gc_fn[i]++)
#define GC_NODE(s, g) do { const uint32_t e_ = rd32((s) + N_ESP), p_ = rd32((g) + 0x1A557FCu); \
        if (e_ < gc_minesp) { gc_minesp = e_; } \
        if (p_ > gc_maxp) { gc_maxp = p_; } } while (0)

static inline uint32_t bkt_4974f0_inline(u8 *g, float z_rel, int sse2_ftol) {
    int32_t yi;
    if (z_rel >= -2147483648.0f && z_rel < 2147483648.0f) yi = (int32_t)z_rel;
    else yi = sse2_ftol ? (int32_t)0x80000000u : 0;
    int32_t c = (yi >> 4) + 0x40;
    if (c < 0) c = 0;
    else if (c > 0x7f) c = 0x7f;
    const uint32_t uc = (uint32_t)c;
    const uint32_t a = rd32(g + 0x1a5a3f8u);
    const uint32_t nxt = rd32(g + a);
    if (!nxt) return 0u;
    __builtin_prefetch(g + nxt, 1, 1);
    wr32(g + 0x1a5a3f8u, nxt);
    const uint32_t bkt = uc * 8u + 0x19edc00u;
    const uint32_t h = rd32(g + bkt);
    wr32(g + a, h);
    if (!h) wr32(g + bkt + 4u, a);
    else wr32(g + h + 4u, a);
    wr32(g + bkt, a);
    wr32(g + a + 4u, 0u);
    return a;
}

static __attribute__((noinline)) uint32_t b610_direct(u8 *g, uint32_t node, int p24) {
    GC_FN(1);
    const uint32_t model = rd32(g + node + 4u);
    if (!model) return 1u;
    const int32_t nb_ms = (int32_t)rd16z(g + model + 0x14u);
    if (nb_ms <= 0) return 1u;

    const u8 *const m = g + rd32(g + 0x1A557FCu);
    const float m0 = ldf(m + 0),  m1 = ldf(m + 4),  m2 = ldf(m + 8),  m3 = ldf(m + 12);
    const float m4 = ldf(m + 16), m5 = ldf(m + 20), m6 = ldf(m + 24), m7 = ldf(m + 28);
    const float m8 = ldf(m + 32), m9 = ldf(m + 36), m10 = ldf(m + 40), m11 = ldf(m + 44);
    const uint32_t vbase = rd32(g + model);
    const uint32_t mats = rd32(g + model + 0x10u);
    const double k_third_d = ldd(g + 0x906498u);
    const float k_third_f = (float)k_third_d;
    const float z_off = ldf(g + 0x1DDE264u);
    const int sse2_ftol = rd32(g + 0x1D19BA4u) != 0u;
    float max_ext = ldf(g + 0x1DDE260u);
    int max_ext_dirty = 0;
    uint32_t pfree = rd32(g + 0x1A5A3F8u);
    u8 *const bkt_base = g + 0x19EDC00u;

    static float vx_t[0x404] __attribute__((aligned(16)));
    static float vy_t[0x404] __attribute__((aligned(16)));
    static float vz_t[0x404] __attribute__((aligned(16)));
#if defined(__ARM_NEON)
    const float32x4_t vm0  = vdupq_n_f32(m0),  vm1  = vdupq_n_f32(m1),  vm2  = vdupq_n_f32(m2),  vm3  = vdupq_n_f32(m3);
    const float32x4_t vm4  = vdupq_n_f32(m4),  vm5  = vdupq_n_f32(m5),  vm6  = vdupq_n_f32(m6),  vm7  = vdupq_n_f32(m7);
    const float32x4_t vm8  = vdupq_n_f32(m8),  vm9  = vdupq_n_f32(m9),  vm10 = vdupq_n_f32(m10), vm11 = vdupq_n_f32(m11);
    const float32x4_t vk3  = vdupq_n_f32(k_third_f), vzoff = vdupq_n_f32(z_off), vlim = vdupq_n_f32(2147483520.0f);
    const int32x4_t v64 = vdupq_n_s32(0x40), v0i = vdupq_n_s32(0), v127i = vdupq_n_s32(0x7f);
#endif
    uint32_t meshset = rd32(g + model + 0x0Cu);

    for (int32_t mi = 0; mi < nb_ms; mi++, meshset += 0x18u) {
        const uint32_t w_hdr = rd16z(g + meshset);
        const uint32_t m_type = w_hdr & 0xC000u;
        int32_t cnt_init = 0;
        if (m_type == 0u) cnt_init = 3;
        else if (m_type == 0x4000u) cnt_init = 4;
        else if (m_type != 0x8000u && m_type != 0xC000u) continue;

        const int32_t nb_poly = (int32_t)rd16z(g + meshset + 2u);
        if (nb_poly <= 0) continue;
        gc_fn[2] += (uint32_t)nb_poly;

        uint32_t poly_ptr = rd32(g + meshset + 4u);
        const uint32_t mat_attr = mats ? rd32(g + mats + (w_hdr & 0x3FFFu) * 20u + 0x10u) : 0u;

        for (int32_t pi = 0; pi < nb_poly; pi++) {
            int32_t cnt;
            uint32_t flip = 0u;
            if (m_type == 0x8000u || m_type == 0xC000u) {
                const int16_t w0 = (int16_t)rd16z(g + poly_ptr);
                cnt = (int32_t)(w0 & 0x7FFF);
                if (w0 < 0) flip = 1u;
                if (cnt > 0x400) cnt = 0x400;
                poly_ptr += 2u;
            } else {
                cnt = cnt_init;
            }

            if (cnt > 0) {
                if (p24) {
                    int32_t k = 0;
#if defined(__ARM_NEON)
                    for (; k + 4 <= cnt; k += 4, poly_ptr += 8u) {
                        float gx[4], gy[4], gz[4];
                        const u8 *vp0 = g + (uint32_t)(vbase + (uint32_t)((int32_t)(int16_t)rd16z(g + poly_ptr) * 12));
                        const u8 *vp1 = g + (uint32_t)(vbase + (uint32_t)((int32_t)(int16_t)rd16z(g + poly_ptr + 2u) * 12));
                        const u8 *vp2 = g + (uint32_t)(vbase + (uint32_t)((int32_t)(int16_t)rd16z(g + poly_ptr + 4u) * 12));
                        const u8 *vp3 = g + (uint32_t)(vbase + (uint32_t)((int32_t)(int16_t)rd16z(g + poly_ptr + 6u) * 12));
                        gx[0] = ldf(vp0); gy[0] = ldf(vp0 + 4); gz[0] = ldf(vp0 + 8);
                        gx[1] = ldf(vp1); gy[1] = ldf(vp1 + 4); gz[1] = ldf(vp1 + 8);
                        gx[2] = ldf(vp2); gy[2] = ldf(vp2 + 4); gz[2] = ldf(vp2 + 8);
                        gx[3] = ldf(vp3); gy[3] = ldf(vp3 + 4); gz[3] = ldf(vp3 + 8);
                        const float32x4_t vx = vld1q_f32(gx), vy = vld1q_f32(gy), vz = vld1q_f32(gz);
                        vst1q_f32(&vx_t[k], vaddq_f32(vaddq_f32(vaddq_f32(vmulq_f32(vm1, vy), vmulq_f32(vm0, vx)), vmulq_f32(vm2, vz)), vm3));
                        vst1q_f32(&vy_t[k], vaddq_f32(vaddq_f32(vaddq_f32(vmulq_f32(vm4, vx), vmulq_f32(vm5, vy)), vmulq_f32(vm6, vz)), vm7));
                        vst1q_f32(&vz_t[k], vaddq_f32(vaddq_f32(vaddq_f32(vmulq_f32(vm8, vx), vmulq_f32(vm9, vy)), vmulq_f32(vm10, vz)), vm11));
                    }
#endif
                    for (; k < cnt; k++, poly_ptr += 2u) {
                        const u8 *vp = g + (uint32_t)(vbase + (uint32_t)((int32_t)(int16_t)rd16z(g + poly_ptr) * 12));
                        const float vx = ldf(vp), vy = ldf(vp + 4), vz = ldf(vp + 8);
                        vx_t[k] = ((m1 * vy + m0 * vx) + m2 * vz) + m3;
                        vy_t[k] = ((m4 * vx + m5 * vy) + m6 * vz) + m7;
                        vz_t[k] = ((m8 * vx + m9 * vy) + m10 * vz) + m11;
                    }
                } else {
                    for (int32_t k = 0; k < cnt; k++, poly_ptr += 2u) {
                        const u8 *vp = g + (uint32_t)(vbase + (uint32_t)((int32_t)(int16_t)rd16z(g + poly_ptr) * 12));
                        const float vx = ldf(vp), vy = ldf(vp + 4), vz = ldf(vp + 8);
                        vx_t[k] = (float)((double)m3  + (((double)m1 * vy + (double)m0 * vx) + (double)m2 * vz));
                        vy_t[k] = (float)((double)m7  + (((double)m4 * vx + (double)m5 * vy) + (double)m6 * vz));
                        vz_t[k] = (float)((double)m11 + (((double)m8 * vx + (double)m9 * vy) + (double)m10 * vz));
                    }
                }
            }

            const int32_t ntri = cnt - 2;
            int32_t ti = 0;
#if defined(__ARM_NEON)
            if (p24) {
                for (; ti + 4 <= ntri; ti += 4) {
                    const float32x4_t v0x = vld1q_f32(&vx_t[ti]),     v0y = vld1q_f32(&vy_t[ti]),     v0z = vld1q_f32(&vz_t[ti]);
                    const float32x4_t v1x = vld1q_f32(&vx_t[ti + 1]), v1y = vld1q_f32(&vy_t[ti + 1]), v1z = vld1q_f32(&vz_t[ti + 1]);
                    const float32x4_t v2x = vld1q_f32(&vx_t[ti + 2]), v2y = vld1q_f32(&vy_t[ti + 2]), v2z = vld1q_f32(&vz_t[ti + 2]);

                    const float32x4_t cx = vmulq_f32(vaddq_f32(vaddq_f32(v1x, v0x), v2x), vk3);
                    const float32x4_t cy = vmulq_f32(vaddq_f32(vaddq_f32(v1y, v0y), v2y), vk3);
                    const float32x4_t cz = vmulq_f32(vaddq_f32(vaddq_f32(v1z, v0z), v2z), vk3);
                    const float32x4_t zr = vsubq_f32(cz, vzoff);

                    const float32x4_t d0x = vsubq_f32(v0x, cx), d0y = vsubq_f32(v0y, cy), d0z = vsubq_f32(v0z, cz);
                    const float32x4_t d1x = vsubq_f32(v1x, cx), d1y = vsubq_f32(v1y, cy), d1z = vsubq_f32(v1z, cz);
                    const float32x4_t d2x = vsubq_f32(v2x, cx), d2y = vsubq_f32(v2y, cy), d2z = vsubq_f32(v2z, cz);
                    const float32x4_t r0 = vaddq_f32(vmulq_f32(d0z, d0z), vaddq_f32(vmulq_f32(d0x, d0x), vmulq_f32(d0y, d0y)));
                    const float32x4_t r1 = vaddq_f32(vmulq_f32(d1z, d1z), vaddq_f32(vmulq_f32(d1x, d1x), vmulq_f32(d1y, d1y)));
                    const float32x4_t r2 = vaddq_f32(vmulq_f32(d2z, d2z), vaddq_f32(vmulq_f32(d2x, d2x), vmulq_f32(d2y, d2y)));
                    const float32x4_t rm = vmaxq_f32(vmaxq_f32(r0, r1), r2);
                    const float32x4_t dz = vmaxq_f32(vmaxq_f32(vabsq_f32(vsubq_f32(v1z, v0z)), vabsq_f32(vsubq_f32(v2z, v1z))), vabsq_f32(vsubq_f32(v0z, v2z)));

                    const uint32x4_t okz = sa2v_vclt_f32(vabsq_f32(zr), vlim);
                    const int32x4_t bkt = vminq_s32(vmaxq_s32(vaddq_s32(vshrq_n_s32(vcvtq_s32_f32(zr), 4), v64), v0i), v127i);

                    float cx4[4], cy4[4], cz4[4], rm4[4], dz4[4], zr4[4];
                    int32_t bk4[4]; uint32_t ok4[4];
                    vst1q_f32(cx4, cx); vst1q_f32(cy4, cy); vst1q_f32(cz4, cz);
                    vst1q_f32(rm4, rm); vst1q_f32(dz4, dz); vst1q_f32(zr4, zr);
                    vst1q_s32(bk4, bkt); vst1q_u32(ok4, okz);

                    for (int32_t j = 0; j < 4; j++) {
                        const uint32_t nxt = rd32(g + pfree);
                        if (!nxt) {
                            gc_fn[3] += (uint32_t)(j + 1);
                            wr32(g + 0x1A5A3F8u, pfree);
                            if (max_ext_dirty) stf(g + 0x1DDE260u, max_ext);
                            return 0u;
                        }
                        const uint32_t rec = pfree;
                        pfree = nxt;
                        __builtin_prefetch(g + pfree, 1, 1);
                        uint32_t uc;
                        if (__builtin_expect(ok4[j] != 0u, 1)) uc = (uint32_t)bk4[j];
                        else {
                            int32_t yi = (zr4[j] >= -2147483648.0f && zr4[j] < 2147483648.0f) ? (int32_t)zr4[j] : (sse2_ftol ? (int32_t)0x80000000u : 0);
                            int32_t c = (yi >> 4) + 0x40;
                            if (c < 0) c = 0; else if (c > 0x7f) c = 0x7f;
                            uc = (uint32_t)c;
                        }
                        u8 *const bp = bkt_base + uc * 8u;
                        const uint32_t h = rd32(bp);
                        u8 *const rp = g + rec;
                        wr32(rp, h);
                        if (!h) wr32(bp + 4u, rec); else wr32(g + h + 4u, rec);
                        wr32(bp, rec); wr32(rp + 4u, 0u);
                        const int32_t k = ti + j;
                        *(f32a *)(rp + 0x08u) = cx4[j]; *(f32a *)(rp + 0x0Cu) = cy4[j];
                        *(f32a *)(rp + 0x10u) = cz4[j]; *(f32a *)(rp + 0x14u) = rm4[j];
                        *(f32a *)(rp + 0x18u) = vx_t[k]; *(f32a *)(rp + 0x1Cu) = vy_t[k]; *(f32a *)(rp + 0x20u) = vz_t[k];
                        if (((uint32_t)k + flip) & 1u) {
                            *(f32a *)(rp + 0x24u) = vx_t[k + 2]; *(f32a *)(rp + 0x28u) = vy_t[k + 2]; *(f32a *)(rp + 0x2Cu) = vz_t[k + 2];
                            *(f32a *)(rp + 0x30u) = vx_t[k + 1]; *(f32a *)(rp + 0x34u) = vy_t[k + 1]; *(f32a *)(rp + 0x38u) = vz_t[k + 1];
                        } else {
                            *(f32a *)(rp + 0x24u) = vx_t[k + 1]; *(f32a *)(rp + 0x28u) = vy_t[k + 1]; *(f32a *)(rp + 0x2Cu) = vz_t[k + 1];
                            *(f32a *)(rp + 0x30u) = vx_t[k + 2]; *(f32a *)(rp + 0x34u) = vy_t[k + 2]; *(f32a *)(rp + 0x38u) = vz_t[k + 2];
                        }
                        wr32(rp + 0x3Cu, mat_attr);
                        if (max_ext < dz4[j]) { max_ext = dz4[j]; max_ext_dirty = 1; }
                    }
                    gc_fn[3] += 4u;
                }
            }
#endif
            for (; ti < ntri; ti++) {
                const float v0x = vx_t[ti],     v0y = vy_t[ti],     v0z = vz_t[ti];
                const float v1x = vx_t[ti + 1], v1y = vy_t[ti + 1], v1z = vz_t[ti + 1];
                const float v2x = vx_t[ti + 2], v2y = vy_t[ti + 2], v2z = vz_t[ti + 2];

                float cx, cy, cz, z_rel;
                if (p24) {
                    cx = ((v1x + v0x) + v2x) * k_third_f;
                    cy = ((v1y + v0y) + v2y) * k_third_f;
                    cz = ((v1z + v0z) + v2z) * k_third_f;
                    z_rel = cz - z_off;
                } else {
                    cx = (float)((((double)v1x + (double)v0x) + (double)v2x) * k_third_d);
                    cy = (float)((((double)v1y + (double)v0y) + (double)v2y) * k_third_d);
                    cz = (float)((((double)v1z + (double)v0z) + (double)v2z) * k_third_d);
                    z_rel = (float)((double)cz - (double)z_off);
                }

                GC_FN(3);
                const uint32_t nxt = rd32(g + pfree);
                if (!nxt) {
                    wr32(g + 0x1A5A3F8u, pfree);
                    if (max_ext_dirty) stf(g + 0x1DDE260u, max_ext);
                    return 0u;
                }
                const uint32_t rec = pfree;
                pfree = nxt;
                int32_t yi = (z_rel >= -2147483648.0f && z_rel < 2147483648.0f) ? (int32_t)z_rel : (sse2_ftol ? (int32_t)0x80000000u : 0);
                int32_t c = (yi >> 4) + 0x40;
                if (c < 0) c = 0; else if (c > 0x7f) c = 0x7f;
                u8 *const bp = bkt_base + (uint32_t)c * 8u;
                const uint32_t h = rd32(bp);
                u8 *const rp = g + rec;
                wr32(rp, h);
                if (!h) wr32(bp + 4u, rec); else wr32(g + h + 4u, rec);
                wr32(bp, rec); wr32(rp + 4u, 0u);

                *(f32a *)(rp + 0x18u) = v0x; *(f32a *)(rp + 0x1Cu) = v0y; *(f32a *)(rp + 0x20u) = v0z;
                if (((uint32_t)ti + flip) & 1u) {
                    *(f32a *)(rp + 0x24u) = v2x; *(f32a *)(rp + 0x28u) = v2y; *(f32a *)(rp + 0x2Cu) = v2z;
                    *(f32a *)(rp + 0x30u) = v1x; *(f32a *)(rp + 0x34u) = v1y; *(f32a *)(rp + 0x38u) = v1z;
                } else {
                    *(f32a *)(rp + 0x24u) = v1x; *(f32a *)(rp + 0x28u) = v1y; *(f32a *)(rp + 0x2Cu) = v1z;
                    *(f32a *)(rp + 0x30u) = v2x; *(f32a *)(rp + 0x34u) = v2y; *(f32a *)(rp + 0x38u) = v2z;
                }

                float dz0, dz1, dz2;
                float d0x, d0y, d0z, d1x, d1y, d1z, d2x, d2y, d2z;
                float r0, r1, r2;
                if (p24) {
                    dz0 = __builtin_fabsf(v1z - v0z);
                    dz1 = __builtin_fabsf(v2z - v1z);
                    dz2 = __builtin_fabsf(v0z - v2z);
                    d0x = v0x - cx; d0y = v0y - cy; d0z = v0z - cz;
                    d1x = v1x - cx; d1y = v1y - cy; d1z = v1z - cz;
                    d2x = v2x - cx; d2y = v2y - cy; d2z = v2z - cz;
                    r0 = (d0z * d0z) + ((d0x * d0x) + (d0y * d0y));
                    r1 = (d1z * d1z) + ((d1x * d1x) + (d1y * d1y));
                    r2 = (d2z * d2z) + ((d2x * d2x) + (d2y * d2y));
                } else {
                    dz0 = (float)__builtin_fabs((double)v1z - (double)v0z);
                    dz1 = (float)__builtin_fabs((double)v2z - (double)v1z);
                    dz2 = (float)__builtin_fabs((double)v0z - (double)v2z);
                    d0x = (float)((double)v0x - (double)cx); d0y = (float)((double)v0y - (double)cy); d0z = (float)((double)v0z - (double)cz);
                    d1x = (float)((double)v1x - (double)cx); d1y = (float)((double)v1y - (double)cy); d1z = (float)((double)v1z - (double)cz);
                    d2x = (float)((double)v2x - (double)cx); d2y = (float)((double)v2y - (double)cy); d2z = (float)((double)v2z - (double)cz);
                    r0 = (float)((double)d0z * d0z + ((double)d0x * d0x + (double)d0y * d0y));
                    r1 = (float)((double)d1z * d1z + ((double)d1x * d1x + (double)d1y * d1y));
                    r2 = (float)((double)d2z * d2z + ((double)d2x * d2x + (double)d2y * d2y));
                }

                if (dz0 < dz1) dz0 = dz1;
                if (dz0 < dz2) dz0 = dz2;
                if (max_ext < dz0) { max_ext = dz0; max_ext_dirty = 1; }

                *(f32a *)(rp + 0x08u) = cx; *(f32a *)(rp + 0x0Cu) = cy; *(f32a *)(rp + 0x10u) = cz;
                float rmax = r0;
                if (r1 > rmax) rmax = r1;
                if (r2 > rmax) rmax = r2;
                *(f32a *)(rp + 0x14u) = rmax;
                wr32(rp + 0x3Cu, mat_attr);
            }
        }
    }
    wr32(g + 0x1A5A3F8u, pfree);
    if (max_ext_dirty) stf(g + 0x1DDE260u, max_ext);
    return 1u;
}

/* verify (golem_coll=2), per top-level call. Everything the walk can write (VERIFIED by disassembly of the four functions
 * and the callees' contracts: matrix natives write the matrix-stack top, njCalcPoint / _chkstk / _ftol the guest stack and
 * _ftol the CW it restores): the state block; the guest stack [ESP - 6000h, ESP + 40h) (0x48B610's 3050h frame plus ~30h
 * per tree level: ~250 levels; the deepest ESP is checked); the matrix stack [P - 60h, P + D20h - 60h) around the entry top
 * P (one 30h push per level: 68 levels; the deepest top is checked) and P itself; the pool records on the free list
 * [0x1A5A3F8] (up to 4096, 40h bytes each: 0x4974F0 pops them, 0x48B610 fills them); the bucket table 0x19EDC00 (400h)
 * and the first 8 bytes of each bucket's head at entry (0x4974F0 links the new record in front of it); [0x1A5A3F8],
 * [0x1DDE260]. Compared after both runs: EAX..EDI / ESP, CW, the status word, the x87 flag bytes C1 + exception flags,
 * every window above. Field bits (GOLEMCOLL fields / first): 0-7 EAX..ESP, 8 CW, 9 SW, 10 C1, 11 exception flags, 12 stack,
 * 13 matrix stack / top, 14 bucket table, 15 pool records, 16 bucket heads, 17 [0x1A5A3F8], 18 [0x1DDE260].
 * A run that went deeper than a window, or popped more records than were saved, counts as overflow (compared as far as
 * saved). The game continues with the translated result. */
enum { GC_SB = 4096, GC_GLO = 0x6000, GC_GW = 0x6040, GC_MLO = 0x60, GC_MW = 0xD20, GC_PMAX = 1024, GC_REC = 0x40,
       GC_BT = 0x19EDC00u, GC_FREE = 0x1A5A3F8u, GC_EXT = 0x1DDE260u, GC_MTOP = 0x1A557FCu };
static void *gc_verify(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *tsx) {
    /* pt5-native memory: the ~190 KB of snapshot buffers are allocated on the first verify call (golem_coll verify modes only), not in .bss */
    static struct { u8 sv[GC_SB], sn[GC_SB], gw0[GC_GW], gwn[GC_GW], mw0[GC_MW], mwn[GC_MW], bt0[0x400], btn[0x400];
                    uint32_t pa[GC_PMAX], bh[128]; u8 pr0[GC_PMAX][GC_REC], prn[GC_PMAX][GC_REC], bh0[128][8], bhn[128][8]; } *gv;
    static volatile int busy;
    if (busy) return tsx(s, pc, g);   /* (the translated walk's own recursion, if it comes back through sub_48b9f0) */
    if (!gv && !(gv = calloc(1, sizeof *gv))) return tsx(s, pc, g);
    busy = 1;
#define sv gv->sv
#define sn gv->sn
#define gw0 gv->gw0
#define gwn gv->gwn
#define mw0 gv->mw0
#define mwn gv->mwn
#define bt0 gv->bt0
#define btn gv->btn
#define pa gv->pa
#define bh gv->bh
#define pr0 gv->pr0
#define prn gv->prn
#define bh0 gv->bh0
#define bhn gv->bhn
    const uint32_t e = rd32(s + N_ESP), lo = e - GC_GLO, p0 = rd32(g + GC_MTOP), mlo = p0 - GC_MLO;
    const uint32_t fl0 = rd32(g + GC_FREE), x0 = rd32(g + GC_EXT);
    memcpy(sv, s, GC_SB); memcpy(gw0, g + lo, GC_GW); memcpy(mw0, g + mlo, GC_MW); memcpy(bt0, g + GC_BT, 0x400);
    unsigned np = 0, nb = 0;
    for (uint32_t r = fl0; r && np < GC_PMAX; r = rd32(g + r)) { pa[np] = r; memcpy(pr0[np], g + r, GC_REC); np++; }
    for (unsigned i = 0; i < 128; i++) { const uint32_t h = rd32(bt0 + 8 * i); if (h) { bh[nb] = h; memcpy(bh0[nb], g + h, 8); nb++; } }
    gc_minesp = e; gc_maxp = p0;
    nat(s, pc, g);
    const uint32_t fln = rd32(g + GC_FREE), xn = rd32(g + GC_EXT), pn = rd32(g + GC_MTOP);
    int over = gc_minesp - 0x3200u < lo || gc_maxp + 0x60u > mlo + GC_MW;
    { unsigned k = 0; while (k < np && pa[k] != fln) k++; if (k == np && fln) over = 1; }
    memcpy(sn, s, GC_SB); memcpy(gwn, g + lo, GC_GW); memcpy(mwn, g + mlo, GC_MW); memcpy(btn, g + GC_BT, 0x400);
    for (unsigned i = 0; i < np; i++) memcpy(prn[i], g + pa[i], GC_REC);
    for (unsigned i = 0; i < nb; i++) memcpy(bhn[i], g + bh[i], 8);
    /* restore the inputs (equal bytes at aliased addresses: every copy was taken from the same memory) */
    memcpy(s, sv, GC_SB); memcpy(g + lo, gw0, GC_GW); memcpy(g + mlo, mw0, GC_MW); memcpy(g + GC_BT, bt0, 0x400);
    for (unsigned i = 0; i < nb; i++) memcpy(g + bh[i], bh0[i], 8);
    for (unsigned i = 0; i < np; i++) memcpy(g + pa[i], pr0[i], GC_REC);
    wr32(g + GC_FREE, fl0); wr32(g + GC_EXT, x0); wr32(g + GC_MTOP, p0);
    tsx(s, pc, g);
    const struct { unsigned off, len; } F[] = {
        {N_EAX, 4}, {N_ECX, 4}, {N_EDX, 4}, {N_EBX, 4}, {N_EBP, 4}, {N_ESI, 4}, {N_EDI, 4}, {N_ESP, 4},
        {N_CW, 2}, {N_SW, 2}, {N_SWF + 3, 1}, {N_SWF + 9, 11}};   /* x87 flag bytes: C1 + the exception flags (C0 / C2 / C3 are
        undefined after FADD / FMUL in the translated code's semantics: the difftest's rule; every FNSTSW image is in EAX / SW) */
    unsigned bad = 0;
#define GC_BAD(bit, a, b, n) do { if (memcmp((a), (b), (n))) { bad |= 1u << (bit); \
        if (gc_first == 0xFFFFFFFFu) { unsigned k_ = 0; while (k_ < (unsigned)(n) && ((const u8 *)(a))[k_] == ((const u8 *)(b))[k_]) k_++; \
            gc_first = (bit); gc_first_off = k_; } } } while (0)
    for (unsigned i = 0; i < sizeof F / sizeof F[0]; i++) GC_BAD(i, s + F[i].off, sn + F[i].off, F[i].len);
    GC_BAD(12, g + lo, gwn, GC_GW);
    GC_BAD(13, g + mlo, mwn, GC_MW);
    if (rd32(g + GC_MTOP) != pn) GC_BAD(13, g + GC_MTOP, &pn, 4);
    GC_BAD(14, g + GC_BT, btn, 0x400);
    for (unsigned i = 0; i < np; i++) GC_BAD(15, g + pa[i], prn[i], GC_REC);
    for (unsigned i = 0; i < nb; i++) GC_BAD(16, g + bh[i], bhn[i], 8);
    if (rd32(g + GC_FREE) != fln) GC_BAD(17, g + GC_FREE, &fln, 4);
    if (rd32(g + GC_EXT) != xn) GC_BAD(18, g + GC_EXT, &xn, 4);
#undef GC_BAD
    gc_ver++; gc_mfield |= bad; gc_mism += bad != 0; gc_over += over;
#if !defined(__arm__)
    static int shown;
    if (bad && shown++ < 5) { printf("GCVERIFY FAIL fields 0x%x eax %08x/%08x\n", bad, rd32(s + N_EAX), rd32(sn + N_EAX)); fflush(stdout); }
#endif
    busy = 0;
    return g;
}
#undef sv
#undef sn
#undef gw0
#undef gwn
#undef mw0
#undef mwn
#undef bt0
#undef btn
#undef pa
#undef bh
#undef pr0
#undef prn
#undef bh0
#undef bhn
int sa2v_golem_dirty = 1;
static uint32_t gc_d_ticks, gc_d_hits, gc_d_miss;
void sa2v_golemcoll_dump(void (*out)(const char *)) {
    if (!sa2v_golem_coll && !gc_ver) return;
    char b[384];
    snprintf(b, sizeof b, "GOLEMCOLL mode %d dirty %d calls %u nodes %u builds %u strips %u polys %u | 48be80 ticks %u hits %u miss %u | verify %u mism %u fields 0x%x first %d+%u overflow %u",
             sa2v_golem_coll, sa2v_golem_dirty, (unsigned)gc_calls, (unsigned)gc_fn[0], (unsigned)gc_fn[1], (unsigned)gc_fn[2], (unsigned)gc_fn[3],
             (unsigned)gc_d_ticks, (unsigned)gc_d_hits, (unsigned)gc_d_miss,
             (unsigned)gc_ver, (unsigned)gc_mism, (unsigned)gc_mfield, gc_first == 0xFFFFFFFFu ? -1 : (int)gc_first,
             (unsigned)gc_first_off, (unsigned)gc_over);
    out(b);
}
#if !defined(__arm__)
static void gc_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void golemcoll_env(void) { const char *e = getenv("SA2V_GOLEM_COLL"); if (e) sa2v_golem_coll = atoi(e); }
__attribute__((destructor)) static void golemcoll_stats(void) { sa2v_golemcoll_dump(gc_out); }
/* the host harness ends with _exit (no destructors): a GOLEMCOLL line every 4096 dispatcher calls there */
#define GC_COUNT() do { if (++gc_calls % 4096u == 0) sa2v_golemcoll_dump(gc_out); } while (0)
#else
#define GC_COUNT() (gc_calls++)
#endif

/* ==== generated by tools/golemcoll/gen.sh (do not edit below; regenerate) ==== */

/* guest callees reached by CALL (translated, or natives elsewhere) */
gfn sub_426cc0, sub_427470, sub_4274e0, sub_4275b0, sub_427680, sub_427750, sub_7bdee0, sub_8287c0;
static void *nh_4974f0(void *, uint32_t, void *);
static void *nh_48b510(void *, uint32_t, void *);
static void *nh_48b610(void *, uint32_t, void *);
static void *nh_48b9f0(void *, uint32_t, void *);

/* guest 0x4974F0 (x86c) */
#include "sa2v_r24x.h"   /* r24x: fast exact PC24 rounding of the bodies below (tools/r24x/patch.py) */
static inline __attribute__((always_inline)) void body_4974f0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_4974f0: COVX(0x4974f0);
        /* 4974f0 fld dword ptr [esp + 0x4] */
        const double t0 = (double)ldf((gp(g, esp) + 0x4));
        /* 4974f4 call 0x8287c0 */
        { const double n0_ = t0; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x4974f9u, 1, 0);
        /* 4974f9 mov ecx, eax */
        ecx = eax;
        /* 4974fb sar ecx, 0x4 */
        const uint32_t t1 = (uint32_t)((int32_t)ecx >> 4);
        ecx = t1;
        /* 4974fe add ecx, 0x40 */
        const uint32_t t2 = (uint32_t)(ecx + 0x40u);
        ecx = t2;
        /* 497501 jns 0x497507 */
        if (!((int32_t)t2 < 0)) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_497507;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_497503;
        L_497507: COVX(0x497507);
        /* 497507 cmp ecx, 0x7f */
        const uint32_t t3 = ecx;
        const uint32_t t4 = 0x7fu;
        /* 49750a jle 0x497511 */
        if ((int32_t)t3 <= (int32_t)t4) {
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_497511;
        }
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_49750c;
        L_497503: COVX(0x497503);
        /* 497503 xor ecx, ecx */
        ecx = 0u;
        /* 497505 jmp 0x497511 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_497511;
        L_497511: COVX(0x497511);
        /* 497511 mov eax, dword ptr [0x1a5a3f8] */
        eax = rd32(g + (uint32_t)(0x1a5a3f8u));
        /* 497516 mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 497518 test edx, edx */
        const uint32_t t5 = (edx & edx);
        /* 49751a jne 0x49751f */
        if (t5 != 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_49751f;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_49751c;
        L_49750c: COVX(0x49750c);
        /* 49750c mov ecx, 0x7f */
        ecx = 0x7fu;
        goto L_497511;
        L_49751f: COVX(0x49751f);
        /* 49751f mov dword ptr [0x1a5a3f8], edx */
        wr32(g + (uint32_t)(0x1a5a3f8u), edx);
        /* 497525 mov edx, dword ptr [8*ecx + 0x19edc00] */
        edx = rd32(g + (uint32_t)(8*ecx + 0x19edc00u));
        /* 49752c mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 49752e test edx, edx */
        const uint32_t t6 = (edx & edx);
        /* 497530 je 0x497544 */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_497544;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_497532;
        L_49751c: COVX(0x49751c);
        /* 49751c xor eax, eax */
        eax = 0u;
        /* 49751e ret  */
        esp += 4;
        goto out;
        L_497544: COVX(0x497544);
        /* 497544 mov dword ptr [8*ecx + 0x19edc04], eax */
        wr32(g + (uint32_t)(8*ecx + 0x19edc04u), eax);
        /* 49754b mov dword ptr [8*ecx + 0x19edc00], eax */
        wr32(g + (uint32_t)(8*ecx + 0x19edc00u), eax);
        /* 497552 mov dword ptr [eax + 0x4], 0x0 */
        wr32((gp(g, eax) + 0x4), 0x0u);
        /* 497559 ret  */
        esp += 4;
        goto out;
        L_497532: COVX(0x497532);
        /* 497532 mov dword ptr [edx + 0x4], eax */
        wr32((gp(g, edx) + 0x4), eax);
        /* 497535 mov dword ptr [8*ecx + 0x19edc00], eax */
        wr32(g + (uint32_t)(8*ecx + 0x19edc00u), eax);
        /* 49753c mov dword ptr [eax + 0x4], 0x0 */
        wr32((gp(g, eax) + 0x4), 0x0u);
        /* 497543 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_4974f0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_4974f0(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_4974f0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x4974F0U; MARK(SELF); GC_FN(3); 
    if (__builtin_expect(pc24(s), 1)) body_4974f0(s, g, SELF, 1); else body_4974f0_pc53(s, g, SELF);
    return memory;
}
/* guest 0x48B510 (x86c) */
static inline __attribute__((always_inline)) void body_48b510(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_48b510: COVX(0x48b510);
        /* 48b510 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 48b511 mov ecx, dword ptr [esi] */
        ecx = rd32(gp(g, esi));
        /* 48b513 xor eax, eax */
        eax = 0u;
        /* 48b515 cmp ecx, 0x8000 */
        const uint32_t t1 = ecx;
        const uint32_t t2 = 0x8000u;
        /* 48b51b push ebp */
        const uint32_t t3 = ebp;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 48b51c push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 48b51d mov dword ptr [esp + 0x8], eax */
        wr32((gp(g, esp) + 0x8), eax);
        /* 48b521 jg 0x48b581 */
        if ((int32_t)t1 > (int32_t)t2) {
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_48b581;
        }
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_48b523;
        L_48b581: COVX(0x48b581);
        /* 48b581 cmp ecx, 0xc000 */
        const uint32_t t5 = ecx;
        const uint32_t t6 = 0xc000u;
        /* 48b587 jne 0x48b5fd */
        if (t5 != t6) {
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_48b5fd;
        }
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_48b589;
        L_48b523: COVX(0x48b523);
        /* 48b523 je 0x48b589 */
        if (fl_z) {
        goto L_48b589;
        }
        goto L_48b525;
        L_48b5fd: COVX(0x48b5fd);
        /* 48b5fd pop edi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        edi = t7;
        /* 48b5fe pop ebp */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        ebp = t8;
        /* 48b5ff pop ecx */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        ecx = t9;
        /* 48b600 ret  */
        esp += 4;
        goto out;
        L_48b589: COVX(0x48b589);
        /* 48b589 mov ecx, dword ptr [esi + 0x8] */
        ecx = rd32((gp(g, esi) + 0x8));
        /* 48b58c movsx edx, word ptr [ecx] */
        edx = (uint32_t)(int32_t)(int16_t)rd16z(gp(g, ecx));
        /* 48b58f and edx, 0x7fff */
        const uint32_t t10 = (uint32_t)(edx & 0x7fffu);
        edx = t10;
        /* 48b595 mov edi, 0x8000 */
        edi = 0x8000u;
        /* 48b59a mov dword ptr [esi + 0x4], edx */
        wr32((gp(g, esi) + 0x4), edx);
        /* 48b59d test word ptr [ecx], di */
        const uint32_t t11 = (rd16z(gp(g, ecx)) & (edi & 0xFFFFu));
        /* 48b5a0 je 0x48b5ab */
        if (t11 == 0) {
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_48b5ab;
        }
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_48b5a2;
        L_48b525: COVX(0x48b525);
        /* 48b525 test ecx, ecx */
        const uint32_t t12 = (ecx & ecx);
        /* 48b527 je 0x48b535 */
        if (t12 == 0) {
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_48b535;
        }
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_48b529;
        L_48b5ab: COVX(0x48b5ab);
        /* 48b5ab cmp edx, 0x400 */
        const uint32_t t13 = edx;
        const uint32_t t14 = 0x400u;
        /* 48b5b1 jle 0x48b5ba */
        if ((int32_t)t13 <= (int32_t)t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_48b5ba;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_48b5b3;
        L_48b5a2: COVX(0x48b5a2);
        /* 48b5a2 mov eax, 0x1 */
        eax = 0x1u;
        /* 48b5a7 mov dword ptr [esp + 0x8], eax */
        wr32((gp(g, esp) + 0x8), eax);
        goto L_48b5ab;
        L_48b535: COVX(0x48b535);
        /* 48b535 mov edi, dword ptr [esi + 0x4] */
        edi = rd32((gp(g, esi) + 0x4));
        /* 48b538 lea edx, [esi + 0x10] */
        edx = (uint32_t)(esi + 0x10u);
        /* 48b53b test edi, edi */
        const uint32_t t15 = (edi & edi);
        /* 48b53d jle 0x48b5fd */
        if ((int32_t)t15 <= 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_48b5fd;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_48b543;
        L_48b529: COVX(0x48b529);
        /* 48b529 cmp ecx, 0x4000 */
        const uint32_t t16 = ecx;
        const uint32_t t17 = 0x4000u;
        /* 48b52f jne 0x48b5fd */
        if (t16 != t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_48b5fd;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_48b535;
        L_48b5ba: COVX(0x48b5ba);
        /* 48b5ba mov edi, dword ptr [esi + 0x4] */
        edi = rd32((gp(g, esi) + 0x4));
        /* 48b5bd add ecx, 0x2 */
        const uint32_t t18 = (uint32_t)(ecx + 0x2u);
        ecx = t18;
        /* 48b5c0 mov dword ptr [esi + 0x8], ecx */
        wr32((gp(g, esi) + 0x8), ecx);
        /* 48b5c3 lea edx, [esi + 0x10] */
        edx = (uint32_t)(esi + 0x10u);
        /* 48b5c6 test edi, edi */
        const uint32_t t19 = (edi & edi);
        /* 48b5c8 jle 0x48b5fd */
        if ((int32_t)t19 <= 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_48b5fd;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_48b5ca;
        L_48b5b3: COVX(0x48b5b3);
        /* 48b5b3 mov dword ptr [esi + 0x4], 0x400 */
        wr32((gp(g, esi) + 0x4), 0x400u);
        goto L_48b5ba;
        L_48b543: COVX(0x48b543);
        /* 48b543 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 48b548 jmp 0x48b550 */
        goto L_48b550;
        L_48b5ca: COVX(0x48b5ca);
        /* 48b5ca mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_48b5d0;
        L_48b550: COVX(0x48b550);
        /* 48b550 mov ecx, dword ptr [esi + 0x8] */
        ecx = rd32((gp(g, esi) + 0x8));
        /* 48b553 movsx ecx, word ptr [ecx] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z(gp(g, ecx));
        /* 48b556 mov ebp, dword ptr [esi + 0xc] */
        ebp = rd32((gp(g, esi) + 0xc));
        /* 48b559 mov ebp, dword ptr [ebp] */
        ebp = rd32(gp(g, ebp));
        /* 48b55c lea ecx, [ecx + 2*ecx] */
        ecx = (uint32_t)(ecx + 2*ecx);
        /* 48b55f push 0x0 */
        const uint32_t t20 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 48b561 lea ecx, [ebp + 4*ecx] */
        ecx = (uint32_t)(ebp + 4*ecx);
        /* 48b565 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x48b56au, 0, 0);
        /* 48b56a add dword ptr [esi + 0x8], 0x2 */
        const uint32_t t21 = (uint32_t)(rd32((gp(g, esi) + 0x8)) + 0x2u);
        wr32((gp(g, esi) + 0x8), t21);
        /* 48b56e dec edi */
        const uint32_t t22 = (uint32_t)(edi - 1u);
        edi = t22;
        /* 48b56f add esp, 0x4 */
        const uint32_t t23 = (uint32_t)(esp + 0x4u);
        esp = t23;
        /* 48b572 add edx, 0xc */
        const uint32_t t24 = (uint32_t)(edx + 0xcu);
        edx = t24;
        /* 48b575 test edi, edi */
        const uint32_t t25 = (edi & edi);
        /* 48b577 jg 0x48b550 */
        if ((int32_t)t25 > 0) {
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_48b550;
        }
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_48b579;
        L_48b5d0: COVX(0x48b5d0);
        /* 48b5d0 movsx ecx, word ptr [ecx] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z(gp(g, ecx));
        /* 48b5d3 mov ebp, dword ptr [esi + 0xc] */
        ebp = rd32((gp(g, esi) + 0xc));
        /* 48b5d6 mov ebp, dword ptr [ebp] */
        ebp = rd32(gp(g, ebp));
        /* 48b5d9 lea ecx, [ecx + 2*ecx] */
        ecx = (uint32_t)(ecx + 2*ecx);
        /* 48b5dc push 0x0 */
        const uint32_t t26 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t26);
        /* 48b5de lea ecx, [ebp + 4*ecx] */
        ecx = (uint32_t)(ebp + 4*ecx);
        /* 48b5e2 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x48b5e7u, 0, 0);
        /* 48b5e7 add dword ptr [esi + 0x8], 0x2 */
        const uint32_t t27 = (uint32_t)(rd32((gp(g, esi) + 0x8)) + 0x2u);
        wr32((gp(g, esi) + 0x8), t27);
        /* 48b5eb mov ecx, dword ptr [esi + 0x8] */
        ecx = rd32((gp(g, esi) + 0x8));
        /* 48b5ee dec edi */
        const uint32_t t28 = (uint32_t)(edi - 1u);
        edi = t28;
        /* 48b5ef add esp, 0x4 */
        const uint32_t t29 = (uint32_t)(esp + 0x4u);
        esp = t29;
        /* 48b5f2 add edx, 0xc */
        const uint32_t t30 = (uint32_t)(edx + 0xcu);
        edx = t30;
        /* 48b5f5 test edi, edi */
        const uint32_t t31 = (edi & edi);
        /* 48b5f7 jg 0x48b5d0 */
        if ((int32_t)t31 > 0) {
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_48b5d0;
        }
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_48b5f9;
        L_48b579: COVX(0x48b579);
        /* 48b579 mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 48b57d pop edi */
        const uint32_t t32 = rd32(gp(g, esp));
        esp += 4;
        edi = t32;
        /* 48b57e pop ebp */
        const uint32_t t33 = rd32(gp(g, esp));
        esp += 4;
        ebp = t33;
        /* 48b57f pop ecx */
        const uint32_t t34 = rd32(gp(g, esp));
        esp += 4;
        ecx = t34;
        /* 48b580 ret  */
        esp += 4;
        goto out;
        L_48b5f9: COVX(0x48b5f9);
        /* 48b5f9 mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        goto L_48b5fd;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_48b510_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_48b510(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_48b510(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x48B510U; MARK(SELF); GC_FN(2); 
    if (__builtin_expect(pc24(s), 1)) body_48b510(s, g, SELF, 1); else body_48b510_pc53(s, g, SELF);
    return memory;
}
/* guest 0x48B610 (x86c) */
static inline __attribute__((always_inline)) int body_48b610(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE_N(0)
    R24X_ENTER(case 1: goto R24X_L_1; case 2: goto R24X_L_2; case 3: goto R24X_L_3;, r24x_xd, top_out = top0;, 1)
        L_48b610: COVX(0x48b610);
        /* 48b610 mov eax, 0x3050 */
        eax = 0x3050u;
        /* 48b615 call 0x7bdee0 */
        R24X_CHK(0);
        CALL(sub_7bdee0, 0x7bdee0u, 0x48b61au, 0, 0);
        R24X_L_1: R24X_SEG(1, r24x_xd, 1);
        /* 48b61a mov eax, dword ptr [esp + 0x3054] */
        eax = rd32((gp(g, esp) + 0x3054));
        /* 48b621 mov eax, dword ptr [eax + 0x4] */
        eax = rd32((gp(g, eax) + 0x4));
        /* 48b624 movzx ecx, word ptr [eax + 0x14] */
        ecx = rd16z((gp(g, eax) + 0x14));
        /* 48b628 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; XW32(gp(g, esp), t0);
        /* 48b629 push ebp */
        const uint32_t t1 = ebp;
        esp -= 4; XW32(gp(g, esp), t1);
        /* 48b62a mov ebp, dword ptr [eax + 0xc] */
        ebp = rd32((gp(g, eax) + 0xc));
        /* 48b62d push esi */
        const uint32_t t2 = esi;
        esp -= 4; XW32(gp(g, esp), t2);
        /* 48b62e push edi */
        const uint32_t t3 = edi;
        esp -= 4; XW32(gp(g, esp), t3);
        /* 48b62f mov dword ptr [esp + 0x5c], eax */
        XW32((gp(g, esp) + 0x5c), eax);
        /* 48b633 mov dword ptr [esp + 0x3c], ecx */
        XW32((gp(g, esp) + 0x3c), ecx);
        /* 48b637 test ecx, ecx */
        const uint32_t t4 = (ecx & ecx);
        /* 48b639 jle 0x48b9ce */
        if ((int32_t)t4 <= 0) {
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_48b9ce;
        }
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_48b640;
        L_48b9ce: COVX(0x48b9ce);
        /* 48b9ce mov eax, 0x1 */
        eax = 0x1u;
        /* 48b9d3 pop edi */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        edi = t5;
        /* 48b9d4 pop esi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        esi = t6;
        /* 48b9d5 pop ebp */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        ebp = t7;
        /* 48b9d6 pop ebx */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        ebx = t8;
        /* 48b9d7 add esp, 0x3050 */
        const uint32_t t9 = (uint32_t)(esp + 0x3050u);
        esp = t9;
        /* 48b9dd ret  */
        esp += 4;
        goto out;
        L_48b640: COVX(0x48b640);
        /* 48b640 movzx eax, word ptr [ebp] */
        eax = rd16z(gp(g, ebp));
        /* 48b644 and eax, 0xc000 */
        const uint32_t t10 = (uint32_t)(eax & 0xc000u);
        eax = t10;
        /* 48b649 cmp eax, 0x8000 */
        const uint32_t t11 = eax;
        const uint32_t t12 = 0x8000u;
        /* 48b64e mov dword ptr [esp + 0x50], eax */
        XW32((gp(g, esp) + 0x50), eax);
        /* 48b652 jg 0x48b679 */
        if ((int32_t)t11 > (int32_t)t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_48b679;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_48b654;
        L_48b679: COVX(0x48b679);
        /* 48b679 cmp eax, 0xc000 */
        const uint32_t t13 = eax;
        const uint32_t t14 = 0xc000u;
        /* 48b67e jne 0x48b9be */
        if (t13 != t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_48b9be;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_48b684;
        L_48b654: COVX(0x48b654);
        /* 48b654 je 0x48b684 */
        if (fl_z) {
        goto L_48b684;
        }
        goto L_48b656;
        L_48b9be: COVX(0x48b9be);
        /* 48b9be dec ecx */
        const uint32_t t15 = (uint32_t)(ecx - 1u);
        ecx = t15;
        /* 48b9bf add ebp, 0x18 */
        const uint32_t t16 = (uint32_t)(ebp + 0x18u);
        ebp = t16;
        /* 48b9c2 mov dword ptr [esp + 0x3c], ecx */
        XW32((gp(g, esp) + 0x3c), ecx);
        /* 48b9c6 test ecx, ecx */
        const uint32_t t17 = (ecx & ecx);
        /* 48b9c8 jg 0x48b640 */
        if ((int32_t)t17 > 0) {
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        R24X_LOOPCHK();
        goto L_48b640;
        }
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        R24X_LOOPCHK();
        goto L_48b9ce;
        L_48b684: COVX(0x48b684);
        /* 48b684 movzx eax, word ptr [ebp + 0x2] */
        eax = rd16z((gp(g, ebp) + 0x2));
        /* 48b688 mov edx, dword ptr [ebp + 0x4] */
        edx = rd32((gp(g, ebp) + 0x4));
        /* 48b68b mov dword ptr [esp + 0x38], eax */
        XW32((gp(g, esp) + 0x38), eax);
        /* 48b68f mov dword ptr [esp + 0x58], edx */
        XW32((gp(g, esp) + 0x58), edx);
        /* 48b693 test eax, eax */
        const uint32_t t18 = (eax & eax);
        /* 48b695 jle 0x48b9be */
        if ((int32_t)t18 <= 0) {
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        R24X_LOOPCHK();
        goto L_48b9be;
        }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_48b69b;
        L_48b656: COVX(0x48b656);
        /* 48b656 test eax, eax */
        const uint32_t t19 = (eax & eax);
        /* 48b658 je 0x48b66f */
        if (t19 == 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_48b66f;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_48b65a;
        L_48b69b: COVX(0x48b69b);
        /* 48b69b lea esi, [esp + 0x50] */
        esi = (uint32_t)(esp + 0x50u);
        /* 48b69f call 0x48b510 */
        R24X_CHK(0);
        CALL(nh_48b510, 0x48b510u, 0x48b6a4u, 0, 0);
        R24X_L_2: R24X_SEG(2, r24x_xd, 1);
        /* 48b6a4 mov ebx, dword ptr [esp + 0x54] */
        ebx = rd32((gp(g, esp) + 0x54));
        /* 48b6a8 add ebx, -0x2 */
        const uint32_t t20 = (uint32_t)(ebx + 0xfffffffeu);
        ebx = t20;
        /* 48b6ab xor edi, edi */
        edi = 0u;
        /* 48b6ad mov dword ptr [esp + 0x44], eax */
        XW32((gp(g, esp) + 0x44), eax);
        /* 48b6b1 test ebx, ebx */
        const uint32_t t21 = (ebx & ebx);
        /* 48b6b3 jle 0x48b9a9 */
        if ((int32_t)t21 <= 0) {
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_48b9a9;
        }
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_48b6b9;
        L_48b66f: COVX(0x48b66f);
        /* 48b66f mov dword ptr [esp + 0x54], 0x3 */
        XW32((gp(g, esp) + 0x54), 0x3u);
        /* 48b677 jmp 0x48b684 */
        R24X_LOOPCHK();
        goto L_48b684;
        L_48b65a: COVX(0x48b65a);
        /* 48b65a cmp eax, 0x4000 */
        const uint32_t t22 = eax;
        const uint32_t t23 = 0x4000u;
        /* 48b65f jne 0x48b9be */
        if (t22 != t23) {
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        R24X_LOOPCHK();
        goto L_48b9be;
        }
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        goto L_48b665;
        L_48b9a9: COVX(0x48b9a9);
        /* 48b9a9 mov eax, dword ptr [esp + 0x38] */
        eax = rd32((gp(g, esp) + 0x38));
        /* 48b9ad dec eax */
        const uint32_t t24 = (uint32_t)(eax - 1u);
        eax = t24;
        /* 48b9ae mov dword ptr [esp + 0x38], eax */
        XW32((gp(g, esp) + 0x38), eax);
        /* 48b9b2 test eax, eax */
        const uint32_t t25 = (eax & eax);
        /* 48b9b4 jg 0x48b69b */
        if ((int32_t)t25 > 0) {
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        R24X_LOOPCHK();
        goto L_48b69b;
        }
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_48b9ba;
        L_48b6b9: COVX(0x48b6b9);
        /* 48b6b9 lea esi, [esp + 0x78] */
        esi = (uint32_t)(esp + 0x78u);
        /* 48b6bd lea ecx, [ecx] */
        ecx = (uint32_t)(ecx);
        goto L_48b6c0;
        L_48b665: COVX(0x48b665);
        /* 48b665 mov dword ptr [esp + 0x54], 0x4 */
        XW32((gp(g, esp) + 0x54), 0x4u);
        /* 48b66d jmp 0x48b684 */
        R24X_LOOPCHK();
        goto L_48b684;
        L_48b9ba: COVX(0x48b9ba);
        /* 48b9ba mov ecx, dword ptr [esp + 0x3c] */
        ecx = rd32((gp(g, esp) + 0x3c));
        R24X_LOOPCHK();
        goto L_48b9be;
        L_48b6c0: COVX(0x48b6c0);
        /* 48b6c0 fld dword ptr [esi - 0x18] */
        const double t26 = (double)ldf((gp(g, esi) - 0x18));
        /* 48b6c3 push ecx */
        const uint32_t t27 = ecx;
        esp -= 4; XW32(gp(g, esp), t27);
        /* 48b6c4 fstp dword ptr [esp + 0x38] */
        XSTF((gp(g, esp) + 0x38), (float)t26);
        /* 48b6c8 fld dword ptr [esi - 0xc] */
        const double t28 = (double)ldf((gp(g, esi) - 0xc));
        /* 48b6cb fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)t28);
        /* 48b6cf fld dword ptr [esi] */
        const double t29 = (double)ldf(gp(g, esi));
        /* 48b6d1 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)t29);
        /* 48b6d5 fld dword ptr [esi - 0x14] */
        const double t30 = (double)ldf((gp(g, esi) - 0x14));
        /* 48b6d8 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t30);
        /* 48b6dc fld dword ptr [esi - 0x8] */
        const double t31 = (double)ldf((gp(g, esi) - 0x8));
        /* 48b6df fstp dword ptr [esp + 0x28] */
        XSTF((gp(g, esp) + 0x28), (float)t31);
        /* 48b6e3 fld dword ptr [esi + 0x4] */
        const double t32 = (double)ldf((gp(g, esi) + 0x4));
        /* 48b6e6 fstp dword ptr [esp + 0x30] */
        XSTF((gp(g, esp) + 0x30), (float)t32);
        /* 48b6ea fld dword ptr [esi - 0x10] */
        const double t33 = (double)ldf((gp(g, esi) - 0x10));
        /* 48b6ed fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t33);
        /* 48b6f1 fld dword ptr [esi - 0x4] */
        const double t34 = (double)ldf((gp(g, esi) - 0x4));
        /* 48b6f4 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t34);
        /* 48b6f8 fld dword ptr [esi + 0x8] */
        const double t35 = (double)ldf((gp(g, esi) + 0x8));
        /* 48b6fb fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t35);
        /* 48b6ff fld dword ptr [esp + 0x34] */
        const double t36 = (double)ldf((gp(g, esp) + 0x34));
        /* 48b703 fadd dword ptr [esp + 0x38] */
        const double t37 = RX(t36 + (double)ldf((gp(g, esp) + 0x38)));
        /* 48b707 fadd dword ptr [esp + 0x2c] */
        const double t38 = RX(t37 + (double)ldf((gp(g, esp) + 0x2c)));
        /* 48b70b fld qword ptr [0x906498] */
        const double t39 = ldd(g + (uint32_t)(0x906498u));
        /* 48b711 fmul st(1), st */
        const double t40 = RX(t38 * t39);
        /* 48b713 fxch st(1) */
        /* 48b715 fstp dword ptr [esp + 0x50] */
        XSTF((gp(g, esp) + 0x50), (float)t40);
        /* 48b719 fld dword ptr [esp + 0x28] */
        const double t41 = (double)ldf((gp(g, esp) + 0x28));
        /* 48b71d fadd dword ptr [esp + 0x18] */
        const double t42 = RX(t41 + (double)ldf((gp(g, esp) + 0x18)));
        /* 48b721 fadd dword ptr [esp + 0x30] */
        const double t43 = RX(t42 + (double)ldf((gp(g, esp) + 0x30)));
        /* 48b725 fmul st, st(1) */
        const double t44 = RX(t43 * t39);
        /* 48b727 fstp dword ptr [esp + 0x4c] */
        XSTF((gp(g, esp) + 0x4c), (float)t44);
        /* 48b72b fld dword ptr [esp + 0x14] */
        const double t45 = (double)ldf((gp(g, esp) + 0x14));
        /* 48b72f fadd dword ptr [esp + 0x1c] */
        const double t46 = RX(t45 + (double)ldf((gp(g, esp) + 0x1c)));
        /* 48b733 fadd dword ptr [esp + 0x20] */
        const double t47 = RX(t46 + (double)ldf((gp(g, esp) + 0x20)));
        /* 48b737 fmulp st(1), st */
        const double t48 = RX(t39 * t47);
        /* 48b739 fstp dword ptr [esp + 0x44] */
        XSTF((gp(g, esp) + 0x44), (float)t48);
        /* 48b73d fld dword ptr [esp + 0x44] */
        const double t49 = (double)ldf((gp(g, esp) + 0x44));
        /* 48b741 fsub dword ptr [0x1dde264] */
        const double t50 = RX(t49 - (double)ldf(g + (uint32_t)(0x1dde264u)));
        /* 48b747 fstp dword ptr [esp + 0x24] */
        XSTF((gp(g, esp) + 0x24), (float)t50);
        /* 48b74b fld dword ptr [esp + 0x24] */
        const double t51 = (double)ldf((gp(g, esp) + 0x24));
        /* 48b74f fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t51);
        /* 48b752 call 0x4974f0 */
        R24X_CHK(0);
        CALL(nh_4974f0, 0x4974f0u, 0x48b757u, 0, 0);
        R24X_L_3: R24X_SEG(3, r24x_xd, 1);
        /* 48b757 mov ecx, eax */
        ecx = eax;
        /* 48b759 add esp, 0x4 */
        const uint32_t t52 = (uint32_t)(esp + 0x4u);
        esp = t52;
        /* 48b75c test ecx, ecx */
        const uint32_t t53 = (ecx & ecx);
        /* 48b75e je 0x48b9de */
        if (t53 == 0) {
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_48b9de;
        }
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_48b764;
        L_48b9de: COVX(0x48b9de);
        /* 48b9de pop edi */
        const uint32_t t54 = rd32(gp(g, esp));
        esp += 4;
        edi = t54;
        /* 48b9df pop esi */
        const uint32_t t55 = rd32(gp(g, esp));
        esp += 4;
        esi = t55;
        /* 48b9e0 pop ebp */
        const uint32_t t56 = rd32(gp(g, esp));
        esp += 4;
        ebp = t56;
        /* 48b9e1 xor eax, eax */
        eax = 0u;
        /* 48b9e3 pop ebx */
        const uint32_t t57 = rd32(gp(g, esp));
        esp += 4;
        ebx = t57;
        /* 48b9e4 add esp, 0x3050 */
        const uint32_t t58 = (uint32_t)(esp + 0x3050u);
        esp = t58;
        /* 48b9ea ret  */
        esp += 4;
        goto out;
        L_48b764: COVX(0x48b764);
        /* 48b764 fld dword ptr [esp + 0x34] */
        const double t59 = (double)ldf((gp(g, esp) + 0x34));
        /* 48b768 mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 48b76c fst dword ptr [ecx + 0x18] */
        XSTF((gp(g, ecx) + 0x18), (float)t59);
        /* 48b76f lea edx, [edi + eax] */
        edx = (uint32_t)(edi + eax);
        /* 48b772 fld dword ptr [esp + 0x14] */
        const double t60 = (double)ldf((gp(g, esp) + 0x14));
        /* 48b776 fst dword ptr [ecx + 0x1c] */
        XSTF((gp(g, ecx) + 0x1c), (float)t60);
        /* 48b779 fld dword ptr [esp + 0x18] */
        const double t61 = (double)ldf((gp(g, esp) + 0x18));
        /* 48b77d fst dword ptr [ecx + 0x20] */
        XSTF((gp(g, ecx) + 0x20), (float)t61);
        /* 48b780 test dl, 0x1 */
        const uint32_t t62 = (((edx >> 0) & 0xFFu) & 0x1u);
        /* 48b783 jne 0x48b7b1 */
        if (t62 != 0) {
        { const double n0_ = t61; const double n1_ = t60; const double n2_ = t59; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t62 == 0; fl_s = ((int8_t)t62 < 0);
        goto L_48b7b1;
        }
        { const double n0_ = t61; const double n1_ = t60; const double n2_ = t59; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t62 == 0; fl_s = ((int8_t)t62 < 0);
        goto L_48b785;
        L_48b7b1: COVX(0x48b7b1);
        /* 48b7b1 fld dword ptr [esp + 0x28] */
        const double t63 = (double)ldf((gp(g, esp) + 0x28));
        /* 48b7b5 fstp dword ptr [ecx + 0x24] */
        XSTF((gp(g, ecx) + 0x24), (float)t63);
        /* 48b7b8 fld dword ptr [esp + 0x2c] */
        const double t64 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48b7bc fstp dword ptr [ecx + 0x28] */
        XSTF((gp(g, ecx) + 0x28), (float)t64);
        /* 48b7bf fld dword ptr [esp + 0x1c] */
        const double t65 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48b7c3 fst dword ptr [ecx + 0x2c] */
        XSTF((gp(g, ecx) + 0x2c), (float)t65);
        /* 48b7c6 fld dword ptr [esp + 0x30] */
        const double t66 = (double)ldf((gp(g, esp) + 0x30));
        /* 48b7ca fst dword ptr [ecx + 0x30] */
        XSTF((gp(g, ecx) + 0x30), (float)t66);
        /* 48b7cd fld dword ptr [esp + 0x24] */
        const double t67 = (double)ldf((gp(g, esp) + 0x24));
        /* 48b7d1 fstp dword ptr [ecx + 0x34] */
        XSTF((gp(g, ecx) + 0x34), (float)t67);
        /* 48b7d4 fld dword ptr [esp + 0x10] */
        const double t68 = (double)ldf((gp(g, esp) + 0x10));
        /* 48b7d8 fst dword ptr [ecx + 0x38] */
        XSTF((gp(g, ecx) + 0x38), (float)t68);
        /* 48b7db fxch st(1) */
        /* 48b7dd fxch st(2) */
        { const double n0_ = t65; const double n1_ = t68; const double n2_ = t66; const double n3_ = x[0]; const double n4_ = x[1]; const double n5_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48b7df;
        L_48b785: COVX(0x48b785);
        /* 48b785 fld dword ptr [esp + 0x30] */
        const double t69 = (double)ldf((gp(g, esp) + 0x30));
        /* 48b789 fst dword ptr [ecx + 0x24] */
        XSTF((gp(g, ecx) + 0x24), (float)t69);
        /* 48b78c fld dword ptr [esp + 0x24] */
        const double t70 = (double)ldf((gp(g, esp) + 0x24));
        /* 48b790 fstp dword ptr [ecx + 0x28] */
        XSTF((gp(g, ecx) + 0x28), (float)t70);
        /* 48b793 fld dword ptr [esp + 0x10] */
        const double t71 = (double)ldf((gp(g, esp) + 0x10));
        /* 48b797 fst dword ptr [ecx + 0x2c] */
        XSTF((gp(g, ecx) + 0x2c), (float)t71);
        /* 48b79a fld dword ptr [esp + 0x28] */
        const double t72 = (double)ldf((gp(g, esp) + 0x28));
        /* 48b79e fstp dword ptr [ecx + 0x30] */
        XSTF((gp(g, ecx) + 0x30), (float)t72);
        /* 48b7a1 fld dword ptr [esp + 0x2c] */
        const double t73 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48b7a5 fstp dword ptr [ecx + 0x34] */
        XSTF((gp(g, ecx) + 0x34), (float)t73);
        /* 48b7a8 fld dword ptr [esp + 0x1c] */
        const double t74 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48b7ac fst dword ptr [ecx + 0x38] */
        XSTF((gp(g, ecx) + 0x38), (float)t74);
        /* 48b7af jmp 0x48b7df */
        { const double n0_ = t74; const double n1_ = t71; const double n2_ = t69; const double n3_ = x[0]; const double n4_ = x[1]; const double n5_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48b7df;
        L_48b7df: COVX(0x48b7df);
        /* 48b7df fld st(1) */
        /* 48b7e1 fsub st, st(4) */
        const double t75 = RX(x[1] - x[3]);
        /* 48b7e3 fabs  */
        const double t76 = __builtin_fabs(t75);
        /* 48b7e5 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t76);
        /* 48b7e9 fld dword ptr [esp + 0x20] */
        const double t77 = (double)ldf((gp(g, esp) + 0x20));
        /* 48b7ed fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t77);
        /* 48b7f1 fld st(0) */
        /* 48b7f3 fsub st, st(2) */
        const double t78 = RX(x[0] - x[1]);
        /* 48b7f5 fabs  */
        const double t79 = __builtin_fabs(t78);
        /* 48b7f7 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t79);
        /* 48b7fb fld dword ptr [esp + 0x20] */
        const double t80 = (double)ldf((gp(g, esp) + 0x20));
        /* 48b7ff fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t80);
        /* 48b803 fld st(3) */
        /* 48b805 fsub st, st(1) */
        const double t81 = RX(x[3] - x[0]);
        /* 48b807 fabs  */
        const double t82 = __builtin_fabs(t81);
        /* 48b809 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t82);
        /* 48b80d fld dword ptr [esp + 0x20] */
        const double t83 = (double)ldf((gp(g, esp) + 0x20));
        /* 48b811 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t83);
        /* 48b815 fld dword ptr [esp + 0x1c] */
        const double t84 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48b819 fld dword ptr [esp + 0x14] */
        const double t85 = (double)ldf((gp(g, esp) + 0x14));
        /* 48b81d fcompp  */
        const unsigned t86 = cmpcc(t85, t84);
        /* 48b81f fnstsw ax */
        ax_sw = X86C_FNSTSW(t86, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48b821 test ah, 0x5 */
        /* 48b824 jp 0x48b82e */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_48b82e;
        }
        goto L_48b826;
        L_48b82e: COVX(0x48b82e);
        /* 48b82e fld dword ptr [esp + 0x10] */
        const double t87 = (double)ldf((gp(g, esp) + 0x10));
        /* 48b832 fld dword ptr [esp + 0x14] */
        const double t88 = (double)ldf((gp(g, esp) + 0x14));
        /* 48b836 fcompp  */
        const unsigned t89 = cmpcc(t88, t87);
        /* 48b838 fnstsw ax */
        ax_sw = X86C_FNSTSW(t89, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48b83a test ah, 0x5 */
        /* 48b83d jp 0x48b847 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_48b847;
        }
        goto L_48b83f;
        L_48b826: COVX(0x48b826);
        /* 48b826 fld dword ptr [esp + 0x1c] */
        const double t90 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48b82a fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t90);
        R24X_LOOPCHK();
        goto L_48b82e;
        L_48b847: COVX(0x48b847);
        /* 48b847 fld dword ptr [esp + 0x14] */
        const double t91 = (double)ldf((gp(g, esp) + 0x14));
        /* 48b84b fld dword ptr [0x1dde260] */
        const double t92 = (double)ldf(g + (uint32_t)(0x1dde260u));
        /* 48b851 fcompp  */
        const unsigned t93 = cmpcc(t92, t91);
        /* 48b853 fnstsw ax */
        ax_sw = X86C_FNSTSW(t93, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48b855 test ah, 0x5 */
        /* 48b858 jp 0x48b864 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_48b864;
        }
        goto L_48b85a;
        L_48b83f: COVX(0x48b83f);
        /* 48b83f fld dword ptr [esp + 0x10] */
        const double t94 = (double)ldf((gp(g, esp) + 0x10));
        /* 48b843 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t94);
        R24X_LOOPCHK();
        goto L_48b847;
        L_48b864: COVX(0x48b864);
        /* 48b864 fld dword ptr [esp + 0x4c] */
        const double t95 = (double)ldf((gp(g, esp) + 0x4c));
        /* 48b868 fld st(0) */
        /* 48b86a fsubp st(7), st */
        const double t96 = RX(x[5] - t95);
        /* 48b86c fxch st(6) */
        /* 48b86e fstp dword ptr [esp + 0x34] */
        XSTF((gp(g, esp) + 0x34), (float)t96);
        /* 48b872 fld dword ptr [esp + 0x48] */
        const double t97 = (double)ldf((gp(g, esp) + 0x48));
        /* 48b876 fld st(0) */
        /* 48b878 fsubp st(6), st */
        const double t98 = RX(x[4] - t97);
        /* 48b87a fxch st(5) */
        /* 48b87c fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t98);
        /* 48b880 fld dword ptr [esp + 0x40] */
        const double t99 = (double)ldf((gp(g, esp) + 0x40));
        /* 48b884 fld st(0) */
        /* 48b886 fsubp st(5), st */
        const double t100 = RX(x[3] - t99);
        /* 48b888 fxch st(4) */
        /* 48b88a fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t100);
        /* 48b88e fld st(5) */
        /* 48b890 fsubp st(3), st */
        const double t101 = RX(x[2] - t95);
        /* 48b892 fxch st(2) */
        /* 48b894 fstp dword ptr [esp + 0x30] */
        XSTF((gp(g, esp) + 0x30), (float)t101);
        /* 48b898 fld dword ptr [esp + 0x24] */
        const double t102 = (double)ldf((gp(g, esp) + 0x24));
        /* 48b89c fsub st, st(4) */
        const double t103 = RX(t102 - t97);
        /* 48b89e fstp dword ptr [esp + 0x24] */
        XSTF((gp(g, esp) + 0x24), (float)t103);
        /* 48b8a2 fsub st, st(2) */
        const double t104 = RX(x[1] - t99);
        /* 48b8a4 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t104);
        /* 48b8a8 fld dword ptr [esp + 0x28] */
        const double t105 = (double)ldf((gp(g, esp) + 0x28));
        /* 48b8ac fsub st, st(4) */
        const double t106 = RX(t105 - t95);
        /* 48b8ae fstp dword ptr [esp + 0x28] */
        XSTF((gp(g, esp) + 0x28), (float)t106);
        /* 48b8b2 fld dword ptr [esp + 0x2c] */
        const double t107 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48b8b6 fsub st, st(3) */
        const double t108 = RX(t107 - t97);
        /* 48b8b8 fstp dword ptr [esp + 0x2c] */
        XSTF((gp(g, esp) + 0x2c), (float)t108);
        /* 48b8bc fsub st, st(1) */
        const double t109 = RX(x[0] - t99);
        /* 48b8be fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t109);
        /* 48b8c2 fxch st(2) */
        /* 48b8c4 fstp dword ptr [ecx + 0x8] */
        XSTF((gp(g, ecx) + 0x8), (float)t95);
        /* 48b8c7 fstp dword ptr [ecx + 0xc] */
        XSTF((gp(g, ecx) + 0xc), (float)t97);
        /* 48b8ca fstp dword ptr [ecx + 0x10] */
        XSTF((gp(g, ecx) + 0x10), (float)t99);
        /* 48b8cd fld dword ptr [esp + 0x14] */
        const double t110 = (double)ldf((gp(g, esp) + 0x14));
        /* 48b8d1 fld dword ptr [esp + 0x34] */
        const double t111 = (double)ldf((gp(g, esp) + 0x34));
        /* 48b8d5 fld dword ptr [esp + 0x18] */
        const double t112 = (double)ldf((gp(g, esp) + 0x18));
        /* 48b8d9 fld st(2) */
        /* 48b8db fmulp st(3), st */
        const double t113 = RX(t110 * t110);
        /* 48b8dd fld st(1) */
        /* 48b8df fmulp st(2), st */
        const double t114 = RX(t111 * t111);
        /* 48b8e1 fxch st(2) */
        /* 48b8e3 faddp st(1), st */
        const double t115 = RX(t114 + t113);
        /* 48b8e5 fld st(1) */
        /* 48b8e7 fmulp st(2), st */
        const double t116 = RX(t112 * t112);
        /* 48b8e9 faddp st(1), st */
        const double t117 = RX(t116 + t115);
        /* 48b8eb fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t117);
        /* 48b8ef fld dword ptr [esp + 0x24] */
        const double t118 = (double)ldf((gp(g, esp) + 0x24));
        /* 48b8f3 fld dword ptr [esp + 0x30] */
        const double t119 = (double)ldf((gp(g, esp) + 0x30));
        /* 48b8f7 fld dword ptr [esp + 0x10] */
        const double t120 = (double)ldf((gp(g, esp) + 0x10));
        /* 48b8fb fld st(2) */
        /* 48b8fd fmulp st(3), st */
        const double t121 = RX(t118 * t118);
        /* 48b8ff fld st(1) */
        /* 48b901 fmulp st(2), st */
        const double t122 = RX(t119 * t119);
        /* 48b903 fxch st(2) */
        /* 48b905 faddp st(1), st */
        const double t123 = RX(t122 + t121);
        /* 48b907 fld st(1) */
        /* 48b909 fmulp st(2), st */
        const double t124 = RX(t120 * t120);
        /* 48b90b faddp st(1), st */
        const double t125 = RX(t124 + t123);
        /* 48b90d fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t125);
        /* 48b911 fld dword ptr [esp + 0x18] */
        const double t126 = (double)ldf((gp(g, esp) + 0x18));
        /* 48b915 fld dword ptr [esp + 0x10] */
        const double t127 = (double)ldf((gp(g, esp) + 0x10));
        /* 48b919 fcom st(1) */
        const unsigned t128 = cmpcc(t127, t126);
        /* 48b91b fnstsw ax */
        ax_sw = X86C_FNSTSW(t128, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48b91d fstp st(1) */
        /* 48b91f test ah, 0x41 */
        /* 48b922 jne 0x48b92a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t127; x[0] = n0_; }
        goto L_48b92a;
        }
        { const double n0_ = t127; x[0] = n0_; }
        goto L_48b924;
        L_48b85a: COVX(0x48b85a);
        /* 48b85a fld dword ptr [esp + 0x14] */
        const double t129 = (double)ldf((gp(g, esp) + 0x14));
        /* 48b85e fstp dword ptr [0x1dde260] */
        XSTF(g + (uint32_t)(0x1dde260u), (float)t129);
        R24X_LOOPCHK();
        goto L_48b864;
        L_48b92a: COVX(0x48b92a);
        /* 48b92a fstp st(0) */
        goto L_48b92c;
        L_48b924: COVX(0x48b924);
        /* 48b924 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)x[0]);
        /* 48b928 jmp 0x48b92c */
        goto L_48b92c;
        L_48b92c: COVX(0x48b92c);
        /* 48b92c fld dword ptr [esp + 0x2c] */
        const double t130 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48b930 fld dword ptr [esp + 0x28] */
        const double t131 = (double)ldf((gp(g, esp) + 0x28));
        /* 48b934 fld dword ptr [esp + 0x1c] */
        const double t132 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48b938 fld st(2) */
        /* 48b93a fmulp st(3), st */
        const double t133 = RX(t130 * t130);
        /* 48b93c fld st(1) */
        /* 48b93e fmulp st(2), st */
        const double t134 = RX(t131 * t131);
        /* 48b940 fxch st(2) */
        /* 48b942 faddp st(1), st */
        const double t135 = RX(t134 + t133);
        /* 48b944 fld st(1) */
        /* 48b946 fmulp st(2), st */
        const double t136 = RX(t132 * t132);
        /* 48b948 faddp st(1), st */
        const double t137 = RX(t136 + t135);
        /* 48b94a fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t137);
        /* 48b94e fld dword ptr [esp + 0x18] */
        const double t138 = (double)ldf((gp(g, esp) + 0x18));
        /* 48b952 fld dword ptr [esp + 0x10] */
        const double t139 = (double)ldf((gp(g, esp) + 0x10));
        /* 48b956 fcom st(1) */
        const unsigned t140 = cmpcc(t139, t138);
        /* 48b958 fnstsw ax */
        ax_sw = X86C_FNSTSW(t140, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48b95a fstp st(1) */
        /* 48b95c test ah, 0x41 */
        /* 48b95f jne 0x48b967 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t139; x[0] = n0_; }
        goto L_48b967;
        }
        { const double n0_ = t139; x[0] = n0_; }
        goto L_48b961;
        L_48b967: COVX(0x48b967);
        /* 48b967 fstp st(0) */
        goto L_48b969;
        L_48b961: COVX(0x48b961);
        /* 48b961 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)x[0]);
        /* 48b965 jmp 0x48b969 */
        goto L_48b969;
        L_48b969: COVX(0x48b969);
        /* 48b969 fld dword ptr [esp + 0x18] */
        const double t141 = (double)ldf((gp(g, esp) + 0x18));
        /* 48b96d mov eax, dword ptr [esp + 0x3064] */
        eax = rd32((gp(g, esp) + 0x3064));
        /* 48b974 fstp dword ptr [ecx + 0x14] */
        XSTF((gp(g, ecx) + 0x14), (float)t141);
        /* 48b977 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 48b97a mov edx, dword ptr [edx + 0x10] */
        edx = rd32((gp(g, edx) + 0x10));
        /* 48b97d test edx, edx */
        const uint32_t t142 = (edx & edx);
        /* 48b97f je 0x48b996 */
        if (t142 == 0) {
        fl_z = t142 == 0; fl_s = ((int32_t)t142 < 0);
        goto L_48b996;
        }
        fl_z = t142 == 0; fl_s = ((int32_t)t142 < 0);
        goto L_48b981;
        L_48b996: COVX(0x48b996);
        /* 48b996 mov dword ptr [ecx + 0x3c], 0x0 */
        XW32((gp(g, ecx) + 0x3c), 0x0u);
        goto L_48b99d;
        L_48b981: COVX(0x48b981);
        /* 48b981 movzx eax, word ptr [ebp] */
        eax = rd16z(gp(g, ebp));
        /* 48b985 and eax, 0xffff3fff */
        const uint32_t t143 = (uint32_t)(eax & 0xffff3fffu);
        eax = t143;
        /* 48b98a lea eax, [eax + 4*eax] */
        eax = (uint32_t)(eax + 4*eax);
        /* 48b98d mov edx, dword ptr [edx + 4*eax + 0x10] */
        edx = rd32(g + (uint32_t)(edx + 4*eax + 0x10u));
        /* 48b991 mov dword ptr [ecx + 0x3c], edx */
        XW32((gp(g, ecx) + 0x3c), edx);
        /* 48b994 jmp 0x48b99d */
        fl_z = t143 == 0; fl_s = ((int32_t)t143 < 0);
        goto L_48b99d;
        L_48b99d: COVX(0x48b99d);
        /* 48b99d inc edi */
        const uint32_t t144 = (uint32_t)(edi + 1u);
        edi = t144;
        /* 48b99e add esi, 0xc */
        const uint32_t t145 = (uint32_t)(esi + 0xcu);
        esi = t145;
        /* 48b9a1 cmp edi, ebx */
        const uint32_t t146 = edi;
        const uint32_t t147 = ebx;
        /* 48b9a3 jl 0x48b6c0 */
        if ((int32_t)t146 < (int32_t)t147) {
        fl_z = (uint32_t)t146 == (uint32_t)t147; fl_s = ((int32_t)(uint32_t)(t146 - t147) < 0);
        R24X_LOOPCHK();
        goto L_48b6c0;
        }
        fl_z = (uint32_t)t146 == (uint32_t)t147; fl_s = ((int32_t)(uint32_t)(t146 - t147) < 0);
        R24X_LOOPCHK();
        goto L_48b9a9;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_48b610)
static __attribute__((noinline)) void *nh_48b610(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x48B610U; MARK(SELF); GC_FN(1); 
    R24X_WRAP(body_48b610);
    return memory;
}
/* guest 0x48B9F0 (x86c) */
static inline __attribute__((always_inline)) void body_48b9f0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_48b9f0: COVX(0x48b9f0);
        /* 48b9f0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 48b9f1 mov ebp, esp */
        ebp = esp;
        /* 48b9f3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 48b9f6 push ecx */
        const uint32_t t2 = ecx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 48b9f7 push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 48b9f8 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 48b9fe lea eax, [ebx + 0x30] */
        eax = (uint32_t)(ebx + 0x30u);
        /* 48ba01 push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 48ba02 push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 48ba03 cmp eax, dword ptr [0x2670588] */
        const uint32_t t6 = eax;
        const uint32_t t7 = rd32(g + (uint32_t)(0x2670588u));
        /* 48ba09 ja 0x48ba1e */
        if (t6 > t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_48ba1e;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_48ba0b;
        L_48ba1e: COVX(0x48ba1e);
        /* 48ba1e mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 48ba21 fld dword ptr [edi + 0x10] */
        const double t8 = (double)ldf((gp(g, edi) + 0x10));
        /* 48ba24 sub esp, 0xc */
        const uint32_t t9 = (uint32_t)(esp - 0xcu);
        const uint32_t t10 = esp;
        esp = t9;
        /* 48ba27 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t8);
        /* 48ba2b mov eax, ebx */
        eax = ebx;
        /* 48ba2d fld dword ptr [edi + 0xc] */
        const double t11 = (double)ldf((gp(g, edi) + 0xc));
        /* 48ba30 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t11);
        /* 48ba34 fld dword ptr [edi + 0x8] */
        const double t12 = (double)ldf((gp(g, edi) + 0x8));
        /* 48ba37 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t12);
        /* 48ba3a call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x48ba3fu, 0, 0);
        /* 48ba3f mov eax, dword ptr [edi + 0x1c] */
        eax = rd32((gp(g, edi) + 0x1c));
        /* 48ba42 add esp, 0xc */
        const uint32_t t13 = (uint32_t)(esp + 0xcu);
        esp = t13;
        /* 48ba45 push eax */
        const uint32_t t14 = eax;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 48ba46 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x48ba4bu, 0, 0);
        /* 48ba4b mov ecx, dword ptr [edi + 0x18] */
        ecx = rd32((gp(g, edi) + 0x18));
        /* 48ba4e add esp, 0x4 */
        const uint32_t t15 = (uint32_t)(esp + 0x4u);
        esp = t15;
        /* 48ba51 push ecx */
        const uint32_t t16 = ecx;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 48ba52 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x48ba57u, 0, 0);
        /* 48ba57 mov edx, dword ptr [edi + 0x14] */
        edx = rd32((gp(g, edi) + 0x14));
        /* 48ba5a add esp, 0x4 */
        const uint32_t t17 = (uint32_t)(esp + 0x4u);
        esp = t17;
        /* 48ba5d push edx */
        const uint32_t t18 = edx;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 48ba5e call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x48ba63u, 0, 0);
        /* 48ba63 fld dword ptr [edi + 0x28] */
        const double t19 = (double)ldf((gp(g, edi) + 0x28));
        /* 48ba66 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t19);
        /* 48ba69 sub esp, 0x8 */
        const uint32_t t20 = (uint32_t)(esp - 0x8u);
        const uint32_t t21 = esp;
        esp = t20;
        /* 48ba6c fld dword ptr [edi + 0x24] */
        const double t22 = (double)ldf((gp(g, edi) + 0x24));
        /* 48ba6f fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t22);
        /* 48ba73 fld dword ptr [edi + 0x20] */
        const double t23 = (double)ldf((gp(g, edi) + 0x20));
        /* 48ba76 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t23);
        /* 48ba79 call 0x427750 */
        CALL(sub_427750, 0x427750u, 0x48ba7eu, 0, 0);
        /* 48ba7e mov eax, dword ptr [edi + 0x2c] */
        eax = rd32((gp(g, edi) + 0x2c));
        /* 48ba81 add esp, 0xc */
        const uint32_t t24 = (uint32_t)(esp + 0xcu);
        esp = t24;
        /* 48ba84 test eax, eax */
        const uint32_t t25 = (eax & eax);
        /* 48ba86 je 0x48baa5 */
        if (t25 == 0) {
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_48baa5;
        }
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_48ba88;
        L_48ba0b: COVX(0x48ba0b);
        /* 48ba0b mov esi, ebx */
        esi = ebx;
        /* 48ba0d mov ecx, 0xc */
        ecx = 0xcu;
        /* 48ba12 mov edi, eax */
        edi = eax;
        /* 48ba14 mov ebx, eax */
        ebx = eax;
        /* 48ba16 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 48ba18 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_48ba1e;
        L_48baa5: COVX(0x48baa5);
        /* 48baa5 push edi */
        const uint32_t t26 = edi;
        esp -= 4; wr32(gp(g, esp), t26);
        /* 48baa6 call 0x48b610 */
        CALL(nh_48b610, 0x48b610u, 0x48baabu, 0, 0);
        /* 48baab add esp, 0x4 */
        const uint32_t t27 = (uint32_t)(esp + 0x4u);
        esp = t27;
        /* 48baae test eax, eax */
        const uint32_t t28 = (eax & eax);
        /* 48bab0 lea eax, [ebx - 0x30] */
        eax = (uint32_t)(ebx + 0xffffffd0u);
        /* 48bab3 jne 0x48bacb */
        if (t28 != 0) {
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_48bacb;
        }
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_48bab5;
        L_48ba88: COVX(0x48ba88);
        /* 48ba88 mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        /* 48ba8b mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 48ba8e mov edi, edi */
        goto L_48ba90;
        L_48bacb: COVX(0x48bacb);
        /* 48bacb cmp eax, dword ptr [0x267053c] */
        const uint32_t t29 = eax;
        const uint32_t t30 = rd32(g + (uint32_t)(0x267053cu));
        /* 48bad1 jb 0x48bad8 */
        if (t29 < t30) {
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_48bad8;
        }
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_48bad3;
        L_48bab5: COVX(0x48bab5);
        /* 48bab5 cmp eax, dword ptr [0x267053c] */
        const uint32_t t31 = eax;
        const uint32_t t32 = rd32(g + (uint32_t)(0x267053cu));
        /* 48babb jb 0x48bac2 */
        if (t31 < t32) {
        fl_z = (uint32_t)t31 == (uint32_t)t32; fl_s = ((int32_t)(uint32_t)(t31 - t32) < 0);
        goto L_48bac2;
        }
        fl_z = (uint32_t)t31 == (uint32_t)t32; fl_s = ((int32_t)(uint32_t)(t31 - t32) < 0);
        goto L_48babd;
        L_48ba90: COVX(0x48ba90);
        /* 48ba90 push esi */
        const uint32_t t33 = esi;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 48ba91 push ebx */
        const uint32_t t34 = ebx;
        esp -= 4; wr32(gp(g, esp), t34);
        /* 48ba92 push eax */
        const uint32_t t35 = eax;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 48ba93 call 0x48b9f0 */
        CALL(nh_48b9f0, 0x48b9f0u, 0x48ba98u, 0, 0);
        /* 48ba98 add esp, 0xc */
        const uint32_t t36 = (uint32_t)(esp + 0xcu);
        esp = t36;
        /* 48ba9b test eax, eax */
        const uint32_t t37 = (eax & eax);
        /* 48ba9d jne 0x48ba90 */
        if (t37 != 0) {
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_48ba90;
        }
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_48ba9f;
        L_48bad8: COVX(0x48bad8);
        /* 48bad8 mov eax, dword ptr [edi + 0x30] */
        eax = rd32((gp(g, edi) + 0x30));
        /* 48badb pop edi */
        const uint32_t t38 = rd32(gp(g, esp));
        esp += 4;
        edi = t38;
        /* 48badc pop esi */
        const uint32_t t39 = rd32(gp(g, esp));
        esp += 4;
        esi = t39;
        /* 48badd pop ebx */
        const uint32_t t40 = rd32(gp(g, esp));
        esp += 4;
        ebx = t40;
        /* 48bade mov esp, ebp */
        esp = ebp;
        /* 48bae0 pop ebp */
        const uint32_t t41 = rd32(gp(g, esp));
        esp += 4;
        ebp = t41;
        /* 48bae1 ret  */
        esp += 4;
        goto out;
        L_48bad3: COVX(0x48bad3);
        /* 48bad3 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_48bad8;
        L_48bac2: COVX(0x48bac2);
        /* 48bac2 xor eax, eax */
        eax = 0u;
        /* 48bac4 pop edi */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        edi = t42;
        /* 48bac5 pop esi */
        const uint32_t t43 = rd32(gp(g, esp));
        esp += 4;
        esi = t43;
        /* 48bac6 pop ebx */
        const uint32_t t44 = rd32(gp(g, esp));
        esp += 4;
        ebx = t44;
        /* 48bac7 mov esp, ebp */
        esp = ebp;
        /* 48bac9 pop ebp */
        const uint32_t t45 = rd32(gp(g, esp));
        esp += 4;
        ebp = t45;
        /* 48baca ret  */
        esp += 4;
        goto out;
        L_48babd: COVX(0x48babd);
        /* 48babd mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_48bac2;
        L_48ba9f: COVX(0x48ba9f);
        /* 48ba9f mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_48baa5;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_48b9f0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_48b9f0(s, g, SELF, 0); }

/* Wave 27: direct-C single-precision matrix helpers (exact match to sub_427470/680/5b0/4e0/750) for 0x48B9F0 & 0x48BE80 */
static inline void gc_sincos24(const u8 *g, uint32_t ang, float *so, float *co) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu;
    const uint32_t q = idx & 0xC00u, fr = ang & 0xFu;
    float sa, ca;
    if (fr == 0u) {
        switch (q) {
        case 0x000: sa =  ldf(g + 0x008ACF88u + 4u * idx); ca =  ldf(g + 0x008ADF88u - 4u * idx); break;
        case 0x400: sa =  ldf(g + 0x008AEF88u - 4u * idx); ca = -ldf(g + 0x008ABF88u + 4u * idx); break;
        case 0x800: sa = -ldf(g + 0x008AAF88u + 4u * idx); ca = -ldf(g + 0x008AFF88u - 4u * idx); break;
        default:    sa = -ldf(g + 0x008B0F88u - 4u * idx); ca =  ldf(g + 0x008A9F88u + 4u * idx); break;
        }
        *so = sa; *co = ca;
        return;
    }
    float sb, cb;
    switch (q) {
    case 0x000: sa =  ldf(g + 0x008ACF88u + 4u * idx); sb =  ldf(g + 0x008ACF8Cu + 4u * idx);
                ca =  ldf(g + 0x008ADF88u - 4u * idx); cb =  ldf(g + 0x008ADF84u - 4u * idx); break;
    case 0x400: sa =  ldf(g + 0x008AEF88u - 4u * idx); sb =  ldf(g + 0x008AEF84u - 4u * idx);
                ca = -ldf(g + 0x008ABF88u + 4u * idx); cb = -ldf(g + 0x008ABF8Cu + 4u * idx); break;
    case 0x800: sa = -ldf(g + 0x008AAF88u + 4u * idx); sb = -ldf(g + 0x008AAF8Cu + 4u * idx);
                ca = -ldf(g + 0x008AFF88u - 4u * idx); cb = -ldf(g + 0x008AFF84u - 4u * idx); break;
    default:    sa = -ldf(g + 0x008B0F88u - 4u * idx); sb = -ldf(g + 0x008B0F84u - 4u * idx);
                ca =  ldf(g + 0x008A9F88u + 4u * idx); cb =  ldf(g + 0x008A9F8Cu + 4u * idx); break;
    }
    const float w = (float)fr * 0.0625f;
    *so = sa + (sb - sa) * w;
    *co = ca + (cb - ca) * w;
}
static inline void gc_mtx_trans(float M[12], float x, float y, float z) {
    M[3]  += M[0] * x + M[1] * y + M[2]  * z;
    M[7]  += M[4] * x + M[5] * y + M[6]  * z;
    M[11] += M[8] * x + M[9] * y + M[10] * z;
}
static inline void gc_mtx_rotx(const u8 *g, float M[12], uint32_t ang) {
    if (!ang) return;
    float sn, cs; gc_sincos24(g, ang, &sn, &cs); const float ns = -sn;
    const float m1 = M[2]*sn + M[1]*cs, m2 = M[2]*cs + M[1]*ns;
    const float m5 = M[6]*sn + M[5]*cs, m6 = M[6]*cs + M[5]*ns;
    const float m9 = M[10]*sn + M[9]*cs, m10 = M[10]*cs + M[9]*ns;
    M[1] = m1; M[2] = m2; M[5] = m5; M[6] = m6; M[9] = m9; M[10] = m10;
}
static inline void gc_mtx_roty(const u8 *g, float M[12], uint32_t ang) {
    if (!ang) return;
    float sn, cs; gc_sincos24(g, ang, &sn, &cs); const float ns = -sn;
    const float m0 = M[0]*cs + ns*M[2],  m2  = M[2]*cs  + M[0]*sn;
    const float m4 = ns*M[6] + M[4]*cs,  m6  = M[4]*sn  + M[6]*cs;
    const float m8 = ns*M[10] + M[8]*cs, m10 = sn*M[8]  + cs*M[10];
    M[0] = m0; M[2] = m2; M[4] = m4; M[6] = m6; M[8] = m8; M[10] = m10;
}
static inline void gc_mtx_rotz(const u8 *g, float M[12], uint32_t ang) {
    if (!ang) return;
    float sn, cs; gc_sincos24(g, ang, &sn, &cs); const float ns = -sn;
    const float m0 = M[1]*sn + M[0]*cs, m1 = M[1]*cs + M[0]*ns;
    const float m4 = M[5]*sn + M[4]*cs, m5 = M[5]*cs + M[4]*ns;
    const float m8 = M[9]*sn + M[8]*cs, m9 = M[9]*cs + M[8]*ns;
    M[0] = m0; M[1] = m1; M[4] = m4; M[5] = m5; M[8] = m8; M[9] = m9;
}
static inline void gc_mtx_scale(float M[12], float sx, float sy, float sz) {
    M[0] *= sx; M[4] *= sx; M[8]  *= sx;
    M[1] *= sy; M[5] *= sy; M[9]  *= sy;
    M[2] *= sz; M[6] *= sz; M[10] *= sz;
}
static uint32_t gc_48b9f0_fast(u8 *g, uint32_t node) {
    GC_FN(0);
    uint32_t m = rd32(g + 0x1A557FCu);
    const uint32_t m1 = m + 0x30u;
    if (m1 <= rd32(g + 0x2670588u)) { memcpy(g + m1, g + m, 48); m = m1; wr32(g + 0x1A557FCu, m); }
    float M[12]; memcpy(M, g + m, 48);
    gc_mtx_trans(M, ldf(g + node + 8u), ldf(g + node + 0x0Cu), ldf(g + node + 0x10u));
    gc_mtx_rotz(g, M, rd32(g + node + 0x1Cu));
    gc_mtx_roty(g, M, rd32(g + node + 0x18u));
    gc_mtx_rotx(g, M, rd32(g + node + 0x14u));
    gc_mtx_scale(M, ldf(g + node + 0x20u), ldf(g + node + 0x24u), ldf(g + node + 0x28u));
    memcpy(g + m, M, 48);
    uint32_t ch = rd32(g + node + 0x2Cu);
    while (ch) ch = gc_48b9f0_fast(g, ch);
    const uint32_t ok = b610_direct(g, node, 1);
    const uint32_t m_pop = rd32(g + 0x1A557FCu) - 0x30u;
    if (m_pop >= rd32(g + 0x267053Cu)) wr32(g + 0x1A557FCu, m_pop);
    return ok ? rd32(g + node + 0x30u) : 0u;
}
static __attribute__((noinline)) void *nh_48b9f0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x48B9F0U; MARK(SELF);
    if (__builtin_expect(sa2v_golem_coll == 1 && pc24(s), 1)) {
        const uint32_t esp0 = rd32(s + N_ESP), node = rd32(g + esp0 + 4u);
        const uint32_t rv = gc_48b9f0_fast(g, node);
        wr32(s + N_EAX, rv);
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    GC_FN(0); GC_NODE(s, g);
    if (__builtin_expect(pc24(s), 1)) body_48b9f0(s, g, SELF, 1); else body_48b9f0_pc53(s, g, SELF);
    return memory;
}
gfn tsx_48b9f0;   /* the translated walk (renamed) */
#include "sa2v_sensorc.h"
static void *gc_48b9f0_(void *state, uint32_t pc, void *memory);
void *sub_48b9f0(void *state, uint32_t pc, void *memory) {   /* sensor_cache (sa2v_sensorc.h): this walk fills pool records (0x48B610 / 0x4974F0 natives below) */
    sa2v_sc_touch(); void *r = gc_48b9f0_(state, pc, memory); sa2v_sc_touch(); return r;
}
static void *gc_48b9f0_(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_golem_coll;
    if (!m_) return tsx_48b9f0(state, pc, memory);   /* key off: one load, a test, a tail branch */
    GC_COUNT();
    if (m_ & 2) return gc_verify((u8 *)state, pc, (u8 *)memory, nh_48b9f0, tsx_48b9f0);
    return nh_48b9f0(state, pc, memory);
}
void sa2v_native_497560(void *state, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t edi = rd32(s + N_EDI);
    const u8 *bkt = g + 0x19EDC00u;
    uint32_t i = 0u, head = 0u;
    for (; i < 128u; i++) {
        head = rd32(bkt + 8u * i);
        if (head) break;
    }
    if (i == 128u) {
        wr32(g + edi + 0x14u, 0u);
        wr32(s + N_EAX, 0u);
    } else {
        wr32(g + edi + 0x10u, head);
        uint32_t tail = rd32(bkt + 8u * i + 4u);
        uint32_t last_h = head;
        for (i++; i < 128u; i++) {
            last_h = rd32(bkt + 8u * i);
            if (last_h) {
                wr32(g + tail, last_h);
                wr32(g + last_h + 4u, tail);
                tail = rd32(bkt + 8u * i + 4u);
            }
        }
        wr32(g + edi + 0x14u, tail);
        wr32(s + N_EAX, last_h);
    }
    wr32(s + N_ECX, 0x19EE000u);
    wr32(s + N_EDX, 0u);
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
}

/* ---- Wave 27: Native 0x48BE80 + Per-Entry Transform Dirty-Cache (eliminates stationary pillar rebuilds & SCGEN thrash on Egg Golem / moving platforms) ---- */
gfn sub_47d160;
#if defined(__arm__)
extern void *__wrap_sub_48b9f0(void *, uint32_t, void *) __attribute__((weak));
#define GC_CALL_48B9F0(st, pc, mem) ((&__wrap_sub_48b9f0) ? __wrap_sub_48b9f0((st), (pc), (mem)) : sub_48b9f0((st), (pc), (mem)))
#else
#define GC_CALL_48B9F0(st, pc, mem) sub_48b9f0((st), (pc), (mem))
#endif
static const float gc_id12[12] = { 1,0,0,0, 0,1,0,0, 0,0,1,0 };
enum { GC_SNAP_N = 64, GC_SNAP_MAXNODES = 16 };
typedef struct {
    uint32_t obj, ent_va, flg;
    uint32_t base_m[12];
    uint8_t  valid, n_nodes, miss_streak, cool;
    uint32_t node_va[GC_SNAP_MAXNODES];
    uint32_t node_w[GC_SNAP_MAXNODES][13];
    uint32_t mdl_w[GC_SNAP_MAXNODES][10];
    uint32_t vtx_h[GC_SNAP_MAXNODES];
} gc_snap_t;
static gc_snap_t gc_snaps[GC_SNAP_N];
static uint32_t gc_snap_level;

static inline uint32_t gc_vtx_hash(const u8 *g, uint32_t vbase, int32_t nb_v, int *ok) {
    if (vbase >= 0x008A0000u && vbase < 0x01700000u) { *ok = 1; return 0u; }   /* static ROM/rdata */
    if (nb_v <= 0 || nb_v > 512 || vbase < 0x00400000u || vbase + (uint32_t)nb_v * 12u >= 0x0C000000u) { *ok = 0; return 0u; }
    uint32_t h = 2166136261u;
    const u8 *p = g + vbase;
    const uint32_t nw = (uint32_t)nb_v * 3u;
    for (uint32_t i = 0; i < nw; i++) h = (h ^ rd32(p + 4u * i)) * 16777619u;
    *ok = 1;
    return h | 1u;
}
static int gc_snap_walk(const u8 *g, uint32_t node, int is_root, gc_snap_t *out, int check_only) {
    if (node < 0x00400000u || node >= 0x0BF00000u) return 0;
    const unsigned idx = out->n_nodes;
    if (idx >= GC_SNAP_MAXNODES) return 0;
    const u8 *np = g + node;
    const uint32_t mdl = rd32(np + 4u);
    if (mdl < 0x00400000u || mdl >= 0x0BF00000u) return 0;
    const u8 *mp = g + mdl;
    const uint32_t vbase = rd32(mp);
    const int32_t nb_v = (int32_t)rd32(mp + 8u);
    int vok = 0;
    const uint32_t vh = gc_vtx_hash(g, vbase, nb_v, &vok);
    if (!vok) return 0;
    if (check_only) {
        if (out->node_va[idx] != node || out->vtx_h[idx] != vh) return 0;
        const unsigned nw = is_root ? 12u : 13u;
        uint32_t d = 0u;
        for (unsigned k = 0; k < nw; k++) d |= (rd32(np + 4u * k) ^ out->node_w[idx][k]);
        for (unsigned k = 0; k < 10u; k++) d |= (rd32(mp + 4u * k) ^ out->mdl_w[idx][k]);
        if (d != 0u) return 0;
    } else {
        out->node_va[idx] = node;
        out->vtx_h[idx] = vh;
        for (unsigned k = 0; k < 13u; k++) out->node_w[idx][k] = rd32(np + 4u * k);
        for (unsigned k = 0; k < 10u; k++) out->mdl_w[idx][k] = rd32(mp + 4u * k);
    }
    out->n_nodes = (uint8_t)(idx + 1u);
    uint32_t ch = rd32(np + 0x2Cu);
    while (ch) {
        if (!gc_snap_walk(g, ch, 0, out, check_only)) return 0;
        ch = rd32(g + ch + 0x30u);
    }
    return 1;
}
static inline uint32_t gc_snap_slot(uint32_t obj) { return ((obj >> 4) * 2654435761u) >> 26; }
static int gc_snap_try_hit(const u8 *g, uint32_t obj, uint32_t flg, uint32_t *ent_out) {
    gc_snap_t *sn = &gc_snaps[gc_snap_slot(obj)];
    if (sn->obj == obj && sn->cool > 0u) { sn->cool--; return 0; }
    if (!sn->valid || sn->obj != obj || sn->flg != flg) return 0;
    const uint32_t ent = sn->ent_va;
    if (ent < 0x00400000u || ent >= 0x0BF00000u) { sn->valid = 0; return 0; }
    if (rd32(g + ent + 8u) != obj || rd32(g + ent + 0x0Cu) != flg) { sn->valid = 0; return 0; }
    uint32_t dm = 0u;
    for (unsigned k = 0; k < 12u; k++) dm |= (rd32(g + 0x025F02A0u + 4u * k) ^ sn->base_m[k]);
    if (dm != 0u) { sn->miss_streak++; return 0; }
    const uint8_t expect_n = sn->n_nodes;
    sn->n_nodes = 0;
    const int ok = gc_snap_walk(g, obj, 1, sn, 1) && sn->n_nodes == expect_n;
    sn->n_nodes = expect_n;
    if (!ok) {
        if (sn->miss_streak < 255u) sn->miss_streak++;
        if (sn->miss_streak >= 3u) { sn->valid = 0; sn->cool = 30u; }
        return 0;
    }
    sn->miss_streak = 0u;
    *ent_out = ent;
    return 1;
}
static void gc_snap_save(const u8 *g, uint32_t obj, uint32_t flg, uint32_t ent) {
    gc_snap_t *sn = &gc_snaps[gc_snap_slot(obj)];
    if (sn->obj == obj && sn->cool > 0u) return;
    const uint8_t ms = (sn->obj == obj) ? sn->miss_streak : 0u;
    sn->valid = 0;
    sn->obj = obj; sn->ent_va = ent; sn->flg = flg; sn->n_nodes = 0; sn->miss_streak = ms; sn->cool = 0u;
    for (unsigned k = 0; k < 12u; k++) sn->base_m[k] = rd32(g + 0x025F02A0u + 4u * k);
    if (gc_snap_walk(g, obj, 1, sn, 0) && sn->n_nodes > 0) sn->valid = 1;
}
static inline void gc_drain_497560(u8 *g, uint32_t ent) {
    const u8 *bkt = g + 0x19EDC00u;
    uint32_t i = 0u, head = 0u;
    for (; i < 128u; i++) { head = rd32(bkt + 8u * i); if (head) break; }
    if (i == 128u) { wr32(g + ent + 0x14u, 0u); return; }
    wr32(g + ent + 0x10u, head);
    uint32_t tail = rd32(bkt + 8u * i + 4u);
    for (i++; i < 128u; i++) {
        const uint32_t h = rd32(bkt + 8u * i);
        if (h) { wr32(g + tail, h); wr32(g + h + 4u, tail); tail = rd32(bkt + 8u * i + 4u); }
    }
    wr32(g + ent + 0x14u, tail);
}
int sa2v_native_48be80_try(void *state, uint32_t pc, void *memory) {
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (sa2v_golem_coll != 1 || !sa2v_golem_dirty || !pc24(s) || g[0x0174AFC3u] == 1u) return 0;
    const uint32_t cur_lv = rd16z(g + 0x01934B70u);
    if (__builtin_expect(cur_lv != gc_snap_level, 0)) { memset(gc_snaps, 0, sizeof gc_snaps); gc_snap_level = cur_lv; }
    gc_d_ticks++;
    const uint32_t esp0 = rd32(s + N_ESP);
    /* Call 0x47D160 to refresh near list [0x1A5A2DC] & [0x1DE9484] */
    wr32(g + esp0 - 4u, 0x0048BE85u);
    wr32(s + N_ESP, esp0 - 4u);
    sub_47d160(state, 0x0047D160u, memory);
    const int32_t n_raw = (int16_t)rd16z(g + 0x01DE9484u);
    const int32_t n = n_raw > 0xC0 ? 0xC0 : n_raw;
    const uint32_t near_base = rd32(g + 0x01A5A2DCu);
    const uint32_t force_obj = rd32(g + 0x0194A208u);
    uint32_t todo_obj[0xC0], todo_flg[0xC0];
    int32_t todo_n = 0;
    uint32_t kept_bm[6] = { 0, 0, 0, 0, 0, 0 };
    uint32_t kept_extra[16]; uint32_t kept_en = 0;
    uint32_t near = near_base;
    for (int32_t i = 0; i < n; i++, near += 0x0Cu) {
        const uint32_t flg = rd32(g + near), obj = rd32(g + near + 4u);
        if (flg & 0x08000000u) {
            uint32_t kent = 0;
            if (obj != force_obj && gc_snap_try_hit(g, obj, flg, &kent)) {
                gc_d_hits++;
                if (kent >= 0x019471E0u && kent < 0x019471E0u + 0xC0u * 0x40u) {
                    const uint32_t pi = (kent - 0x019471E0u) >> 6;
                    kept_bm[pi >> 5] |= 1u << (pi & 31u);
                } else if (kept_en < 16u) kept_extra[kept_en++] = kent;
                continue;
            }
            gc_d_miss++;
            if (obj == force_obj) wr32(g + 0x0194A208u, 0u);
            todo_obj[todo_n] = obj; todo_flg[todo_n++] = flg;
            if (todo_n == 0xC0) break;
        } else if (force_obj && force_obj == obj) {
            todo_obj[todo_n] = obj; todo_flg[todo_n++] = flg;
            wr32(g + 0x0194A208u, 0u);
            if (todo_n == 0xC0) break;
        } else {
            uint32_t e = rd32(g + 0x01A5A400u);
            while (e && rd32(g + e + 8u) != obj) e = rd32(g + e);
            if (!e) {
                todo_obj[todo_n] = obj; todo_flg[todo_n++] = flg;
                if (todo_n == 0xC0) break;
            }
        }
    }
    /* Phase 2: evict stale / moving / force_obj entries */
    if (todo_n != 0xC0) {
        uint32_t e = rd32(g + 0x01A5A400u);
        if (e) {
            uint32_t pfree = rd32(g + 0x01A5A3F8u);
            const uint32_t fobj2 = rd32(g + 0x0194A208u);
            do {
                const uint32_t next_e = rd32(g + e);
                int keep = 0;
                if (e >= 0x019471E0u && e < 0x019471E0u + 0xC0u * 0x40u) {
                    const uint32_t pi = (e - 0x019471E0u) >> 6;
                    if ((kept_bm[pi >> 5] >> (pi & 31u)) & 1u) keep = 1;
                } else {
                    for (uint32_t k = 0; k < kept_en; k++) if (kept_extra[k] == e) { keep = 1; break; }
                }
                if (!keep) {
                    const uint32_t eobj = rd32(g + e + 8u);
                    uint32_t np = near_base;
                    for (int32_t k = 0; k < n_raw; k++, np += 0x0Cu) {
                        if (eobj == rd32(g + np + 4u)) {
                            if (!(rd32(g + np) & 0x08000000u) && fobj2 != eobj) keep = 1;
                            break;
                        }
                    }
                    if (!keep) {
                        gc_snap_t *sn = &gc_snaps[gc_snap_slot(eobj)];
                        if (sn->valid && sn->obj == eobj) sn->valid = 0;
                        const uint32_t ph = rd32(g + e + 0x10u), pt = rd32(g + e + 0x14u);
                        if (ph && pt) { wr32(g + pt, pfree); pfree = ph; }
                        const uint32_t pv = rd32(g + e + 4u);
                        wr32(g + e + 8u, 0u);
                        if (next_e) wr32(g + next_e + 4u, pv);
                        wr32(g + pv, next_e);
                        wr32(g + e, rd32(g + 0x01A5A3FCu));
                        wr32(g + 0x01A5A3FCu, e);
                    }
                }
                e = next_e;
            } while (e);
            wr32(g + 0x01A5A3F8u, pfree);
        }
    }
    /* Phase 3: rebuild queued entries (skipped completely when todo_n == 0!) */
    if (todo_n > 0) {
        uint32_t m = rd32(g + 0x01A557FCu);
        if (m + 0x30u <= rd32(g + 0x02670588u)) {
            m += 0x30u; memcpy(g + m, g + 0x025F02A0u, 48); wr32(g + 0x01A557FCu, m);
        }
        stf(g + 0x01DDA440u, 0.0f);
        float baseM[12]; memcpy(baseM, g + 0x025F02A0u, 48);
        for (int32_t i = 0; i < todo_n; i++) {
            uint32_t ent = rd32(g + 0x01A5A3FCu), nxt = rd32(g + ent);
            if (!nxt) break;
            wr32(g + 0x01A5A3FCu, nxt);
            const uint32_t old_hd = rd32(g + 0x01A5A400u);
            wr32(g + ent, old_hd);
            if (old_hd) wr32(g + old_hd + 4u, ent);
            wr32(g + 0x01A5A400u, ent);
            wr32(g + ent + 4u, 0x01A5A400u);
            memset(g + 0x019EDC00u, 0, 0x400u);
            const uint32_t obj = todo_obj[i], flg = todo_flg[i];
            float M[12]; memcpy(M, (i == 0) ? baseM : gc_id12, 48);
            gc_mtx_trans(M, ldf(g + obj + 8u), ldf(g + obj + 0x0Cu), ldf(g + obj + 0x10u));
            gc_mtx_rotz(g, M, rd32(g + obj + 0x1Cu));
            gc_mtx_roty(g, M, rd32(g + obj + 0x18u));
            gc_mtx_rotx(g, M, rd32(g + obj + 0x14u));
            gc_mtx_scale(M, ldf(g + obj + 0x20u), ldf(g + obj + 0x24u), ldf(g + obj + 0x28u));
            const uint32_t mdl = rd32(g + obj + 4u);
            const float cx0 = mdl ? ldf(g + mdl + 0x18u) : 0.0f;
            const float cy0 = mdl ? ldf(g + mdl + 0x1Cu) : 0.0f;
            const float cz0 = mdl ? ldf(g + mdl + 0x20u) : 0.0f;
            const float cx = M[0] * cx0 + M[1] * cy0 + M[2]  * cz0 + M[3];
            const float cy = M[4] * cx0 + M[5] * cy0 + M[6]  * cz0 + M[7];
            const float cz = M[8] * cx0 + M[9] * cy0 + M[10] * cz0 + M[11];
            stf(g + 0x01DDE264u, cz);
            stf(g + ent + 0x30u, cx); stf(g + ent + 0x34u, cy); stf(g + ent + 0x38u, cz);
            stf(g + 0x01DDE260u, 0.0f);
            wr32(g + ent + 0x08u, obj); wr32(g + ent + 0x0Cu, flg);
            wr32(g + ent + 0x10u, 0u);  wr32(g + ent + 0x18u, 0u);
            wr32(g + ent + 0x1Cu, 0u);  wr32(g + ent + 0x24u, 0u);
            m = rd32(g + 0x01A557FCu);
            if (m) { memset(g + m, 0, 48); stf(g + m, 1.0f); stf(g + m + 0x14u, 1.0f); stf(g + m + 0x28u, 1.0f); }
            /* Call sub_48b9f0 via __wrap_sub_48b9f0 so SCGEN tracks every rebuilt poly node with 0 TRACKMISS! */
            const uint32_t sp_call = esp0 - 16u;
            wr32(g + sp_call + 12u, ent); wr32(g + sp_call + 8u, flg); wr32(g + sp_call + 4u, obj);
            wr32(g + sp_call, 0x0048C20Cu);
            wr32(s + N_ESP, sp_call);
            GC_CALL_48B9F0(state, 0x0048B9F0u, memory);
            gc_drain_497560(g, ent);
            stf(g + ent + 0x28u, ldf(g + 0x01DDE260u));
            stf(g + ent + 0x2Cu, 0.0f);
            if (flg & 0x08000000u) gc_snap_save(g, obj, flg, ent);
        }
        m = rd32(g + 0x01A557FCu);
        if (m - 0x30u >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, m - 0x30u);
    }
    wr32(s + N_EAX, 1u);
    wr32(s + N_ESP, esp0 + 4u);
    return 1;
}
