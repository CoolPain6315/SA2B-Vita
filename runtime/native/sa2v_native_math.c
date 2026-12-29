/* Native replacements for the hottest x87 helpers of City Escape's game tick and display pass (host profile
 * build/profile/ce7.table.md: njCos 0x42AC30 1.5 %, _CIsqrt 0x8290A0 + 0x8290BD 1.9 %, CheckDistance 0x77FBD0 1.1 %) and the
 * colour unpackers 0x41AE60 / 0x42DB70 (ARGB to four floats, 0.7 % + 0.6 %). Each function defines sub_X, so the link uses it
 * instead of the translated one. Proven bit-identical to the translated code at PC24 (CW 0x007F, main thread) and PC53
 * (CW 0x027F) by tools/x87sem/difftest/math_native_diff.sh.
 *
 * Everything after the "generated" marker comes from tools/x87sem/difftest/math_native_gen.sh (tools/x87sem/x86c, model
 * in its README). njCos and CheckDistance leave their result in ST0: x86c's X86C_DOUT; the generated code names the
 * depth-0 TOP `top0` (entry TOP + values taken), X86C_RET_ST(n) leaves n values in ST0.. and sets the TOP the epilogue
 * writes. _CIsqrt is written by hand below (FNSTCW/FLDCW/FSQRT/FNSTSW and flags handed between CRT helpers are outside
 * x86c); it replaces 0x8290BD too, whose only caller it is (one direct call in sonic2app.exe, no code pointer to it).
 *
 * Not reproduced (dead after the return, as in the other natives): FOP/FIP, the tag word, the x87 condition codes left
 * by the generated natives' compares, and the integer flags. */
#include <stdint.h>
#include "sa2v_wq.h"
#include <stdio.h>
#include <string.h>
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
#define CALL(fn, va, ret, d0, d1) do { \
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

/* direct callees (translated, or natives elsewhere) */
gfn sub_82c288, sub_8290bd, sub_8290a0;
#include "sa2v_native_sqrt.h"

/* sqrt_pe=2 (verify, Vita diagnostic): with the state's PE flag set, run the direct path (PE allowed) on the real memory,
 * keep its stack window and outputs, put the window back, run the guest's own path, compare. Counted in the SQRTPE line
 * (sa2v_sqrt_pe_line). Only the calling thread's stack below its ESP is written, so the two runs cannot disturb anyone. */
#define CISV_WIN 0x140u
uint32_t sa2v_sqrt_pe_vok, sa2v_sqrt_pe_vbad, sa2v_sqrt_pe_vskip, sa2v_sqrt_pe_vfirst;
static void *cis_pe_verify(u8 *s, u8 *g, const uint32_t e, const double v, const uint16_t sw0, u8 *slot) {
    static u8 pre[CISV_WIN], nat[CISV_WIN];   /* (main thread in practice; a racing second thread only blurs counts) */
    const uint32_t w0 = e - CISV_WIN;
    uint8_t f0[20]; memcpy(f0, s + N_SWF, 20);
    uint16_t cw0; memcpy(&cw0, s + N_CW, 2);
    const uint32_t ebx = rd32(s + N_EBX), ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI);
    uint32_t eax, ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX); uint16_t sw; double r;
    memcpy(pre, g + w0, CISV_WIN);
    const int took = cis_core(s, g, e, v, sw0, &r, &eax, &ecx, &edx, &sw, ebx, ebp, esi, edi, 1);
    if (took) memcpy(nat, g + w0, CISV_WIN);
    memcpy(g + w0, pre, CISV_WIN);
    /* the guest's own path (as the fallback below) */
    std_(g + (uint32_t)(e - 0xCu), v);
    wr32(g + (uint32_t)(e - 0x10u), 0x8290ABu); wr32(s + N_ESP, e - 0x10u);
    sub_82c288(s, 0x82C288u, g); MARK(0x8290A0u);
    const uint32_t e1 = rd32(s + N_ESP);
    wr32(g + (uint32_t)(e1 - 4u), 0x8290B0u); wr32(s + N_ESP, e1 - 4u);
    sub_8290bd(s, 0x8290BDu, g); MARK(0x8290A0u);
    wr32(s + N_ESP, rd32(s + N_ESP) + 0x10u);
    if (!took) { sa2v_sqrt_pe_vskip++; return g; }   /* not a direct-path case (NaN, negative, other CW) */
    uint16_t swg, cwg; memcpy(&swg, s + N_SW, 2); memcpy(&cwg, s + N_CW, 2);
    uint32_t bad = 0;
    if (memcmp(slot, &r, 8)) bad |= 1;
    if (rd32(s + N_EAX) != eax) bad |= 2;
    if (rd32(s + N_ECX) != ecx) bad |= 4;
    if (rd32(s + N_EDX) != edx) bad |= 8;
    if (swg != sw) bad |= 16;
    if (cwg != cw0) bad |= 32;
    if (rd32(s + N_ESP) != e + 4u) bad |= 64;
    if (rd32(s + N_EBX) != ebx || rd32(s + N_EBP) != ebp || rd32(s + N_ESI) != esi || rd32(s + N_EDI) != edi) bad |= 128;
    if (s[N_SWF + 3] != f0[3] || memcmp(s + N_SWF + 9, f0 + 9, 11)) bad |= 256;
    if (memcmp(g + w0, nat, CISV_WIN)) bad |= 512;
    if (bad) { if (!sa2v_sqrt_pe_vbad) sa2v_sqrt_pe_vfirst = bad; sa2v_sqrt_pe_vbad++; } else sa2v_sqrt_pe_vok++;
    return g;
}
int sa2v_sqrt_pe_line(char *buf, int cap) {
    return snprintf(buf, (size_t)cap, "SQRTPE mode %d direct-with-PE %u | verify ok %u bad %u (first mask %#x) skipped %u",
                    sa2v_sqrt_pe, sa2v_sqrt_pe_calls, sa2v_sqrt_pe_vok, sa2v_sqrt_pe_vbad, sa2v_sqrt_pe_vfirst, sa2v_sqrt_pe_vskip);
}

uint32_t sa2v_native_math_calls[16];   /* per-function call counters (debugging; index = generator order, 15 = _CIsqrt) */

/* _CIsqrt (guest 0x8290A0): x in ST0, sqrt(x) left in ST0 (the MSVC runtime's x87 helper). The guest: SUB ESP,0Ch;
 * FST QWORD [ESP]; CALL 0x82C288 (EAX = exponent bits, ZF = exponent all ones); CALL 0x8290BD: PUSH EDX; FNSTCW [ESP];
 * EAX = high dword of x; when CW != 027Fh CALL 0x82C215 (FLDCW (CW & 300h) | 7Fh: precision kept, nearest, exceptions
 * masked); x >= +0: FSQRT (rounded to the precision field, as the translated code does); x == -0: left as it is; then
 * [0x17517F8] != 0: restore the CW unless it was 027Fh; == 0: EDX = 5, ECX = 0x922E60, AX = CW (027Fh) or CW & 20h,
 * FLDCW CW when the precision exception is masked; POP EDX; ADD ESP,0Ch; RET.
 * Done here directly for a finite x >= +0 or x == -0 under a CW with round-to-nearest and the precision exception
 * masked (the game's 007Fh and 027Fh); everything else (NaN, infinities, negative x: the runtime's error path through
 * 0x82C1B7, or other control words) runs the guest's own two calls into the translated helpers, which hand ZF over
 * in the state. Every guest stack write (the double, return addresses, the saved EDX/CW images) is reproduced. The
 * direct path is cis_direct (sa2v_native_sqrt.h), which the natives calling _CIsqrt also use without the guest call. */
void *sub_8290a0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x8290A0u; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    uint16_t sw0; memcpy(&sw0, s + N_SW, 2);
    u8 *slot = s + N_ST0 + N_STS * ((sw0 >> 11) & 7u);
    double v; memcpy(&v, slot, 8);
    const uint32_t e = rd32(s + N_ESP);
    NCOUNT(sa2v_native_math_calls[15]);
    {
        extern int sa2v_r24x __attribute__((weak));
        if (__builtin_expect(&sa2v_r24x && sa2v_r24x >= 3 && sa2v_sqrt_pe != 2, 1)) {
            uint16_t cw; memcpy(&cw, s + N_CW, 2);
            uint64_t b; memcpy(&b, &v, 8);
            const uint32_t hi = (uint32_t)(b >> 32);
            if (__builtin_expect(cw == 0x007Fu && (hi & 0x7FF00000u) != 0x7FF00000u && !(hi >> 31) && !(s[N_SWF + 9] & 1u) && rd32(g + 0x017517F8u) == 0u, 1)) {
                const double r = (double)__builtin_sqrtf((float)v);
                memcpy(slot, &r, 8);
                wr32(s + N_EAX, hi & 0xFFFF0000u);
                wr32(s + N_ECX, 0x922E60u);
                wr32(s + N_EDX, 0x007F007Fu);
                wr32(s + N_ESP, e + 4u);
                return memory;
            }
        }
    }
    double r; uint32_t eax, ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX); uint16_t sw;
    const uint32_t ebx = rd32(s + N_EBX), ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI);
    if (__builtin_expect(sa2v_sqrt_pe == 2, 0) && (s[N_SWF + 9] & 1u)) return cis_pe_verify(s, g, e, v, sw0, slot);
    if (cis_direct(s, g, e, v, sw0, &r, &eax, &ecx, &edx, &sw, ebx, ebp, esi, edi)) {   /* the direct path (sa2v_native_sqrt.h) */
        memcpy(slot, &r, 8); memcpy(s + N_SW, &sw, 2);
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
        wr32(s + N_ESP, e + 4u);
        return memory;
    }
    std_(g + (uint32_t)(e - 0xCu), v);
    wr32(g + (uint32_t)(e - 0x10u), 0x8290ABu); wr32(s + N_ESP, e - 0x10u);
    sub_82c288(s, 0x82C288u, g); MARK(SELF);
    /* 0x8290BD's JE at 0x8290C6 tests the ZF 0x82C288 returns (exponent all ones: NaN/infinity -> 0x829119), as on
     * x86. (Until 2026-10-24 this forced ZF = 0 to match translated code that kept its flags local across the call;
     * objects built with the current passes take the ZF from the callee, as x86 does.) */
    const uint32_t e1 = rd32(s + N_ESP);
    wr32(g + (uint32_t)(e1 - 4u), 0x8290B0u); wr32(s + N_ESP, e1 - 4u);
    sub_8290bd(s, 0x8290BDu, g); MARK(SELF);
    wr32(s + N_ESP, rd32(s + N_ESP) + 0x10u);
    return memory;
}

/* ==== generated by tools/x87sem/difftest/math_native_gen.sh (do not edit below; regenerate) ==== */
static inline __attribute__((always_inline)) void body_41ae60(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_41ae60: COVX(0x41ae60);
        /* 41ae60 mov ecx, dword ptr [esp + 0x4] */
        ecx = rd32((gp(g, esp) + 0x4));
        /* 41ae64 movzx edx, cl */
        edx = ((ecx >> 0) & 0xFFu);
        /* 41ae67 mov dword ptr [esp + 0x4], edx */
        wr32((gp(g, esp) + 0x4), edx);
        /* 41ae6b mov edx, ecx */
        edx = ecx;
        /* 41ae6d fild dword ptr [esp + 0x4] */
        const double t0 = (double)(int32_t)rd32((gp(g, esp) + 0x4));
        /* 41ae71 shr edx, 0x8 */
        const uint32_t t1 = (uint32_t)(edx >> 8);
        edx = t1;
        /* 41ae74 fld qword ptr [0x905028] */
        const double t2 = ldd(g + (uint32_t)(0x905028u));
        /* 41ae7a movzx edx, dl */
        edx = ((edx >> 0) & 0xFFu);
        /* 41ae7d fdiv st(1), st */
        const double t3 = R(t0 / t2);
        /* 41ae7f mov dword ptr [esp + 0x4], edx */
        wr32((gp(g, esp) + 0x4), edx);
        /* 41ae83 mov edx, ecx */
        edx = ecx;
        /* 41ae85 shr edx, 0x10 */
        const uint32_t t4 = (uint32_t)(edx >> 16);
        edx = t4;
        /* 41ae88 movzx edx, dl */
        edx = ((edx >> 0) & 0xFFu);
        /* 41ae8b shr ecx, 0x18 */
        const uint32_t t5 = (uint32_t)(ecx >> 24);
        ecx = t5;
        /* 41ae8e fxch st(1) */
        /* 41ae90 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t3);
        /* 41ae92 fild dword ptr [esp + 0x4] */
        const double t6 = (double)(int32_t)rd32((gp(g, esp) + 0x4));
        /* 41ae96 mov dword ptr [esp + 0x4], edx */
        wr32((gp(g, esp) + 0x4), edx);
        /* 41ae9a fdiv st, st(1) */
        const double t7 = R(t6 / t2);
        /* 41ae9c fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t7);
        /* 41ae9f fild dword ptr [esp + 0x4] */
        const double t8 = (double)(int32_t)rd32((gp(g, esp) + 0x4));
        /* 41aea3 mov dword ptr [esp + 0x4], ecx */
        wr32((gp(g, esp) + 0x4), ecx);
        /* 41aea7 fdiv st, st(1) */
        const double t9 = R(t8 / t2);
        /* 41aea9 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t9);
        /* 41aeac fild dword ptr [esp + 0x4] */
        const double t10 = (double)(int32_t)rd32((gp(g, esp) + 0x4));
        /* 41aeb0 fdivrp st(1), st */
        const double t11 = R(t10 / t2);
        /* 41aeb2 fstp dword ptr [eax + 0xc] */
        stf((gp(g, eax) + 0xc), (float)t11);
        /* 41aeb5 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_41ae60_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_41ae60(s, g, SELF, 0); }
void *sub_41ae60(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x41AE60U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_41ae60(s, g, SELF, 1); else body_41ae60_pc53(s, g, SELF);
    NCOUNT(sa2v_native_math_calls[0]);
    return memory;
}
static inline __attribute__((always_inline)) void body_42db70(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_42db70: COVX(0x42db70);
        /* 42db70 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42db71 movzx edx, byte ptr [ecx + 0x3] */
        edx = (uint32_t)g[(uint32_t)(ecx + 0x3u)];
        /* 42db75 mov dword ptr [esp], edx */
        wr32(gp(g, esp), edx);
        /* 42db78 movzx edx, byte ptr [ecx] */
        edx = (uint32_t)g[(uint32_t)(ecx)];
        /* 42db7b fild dword ptr [esp] */
        const double t1 = (double)(int32_t)rd32(gp(g, esp));
        /* 42db7e fld qword ptr [0x905028] */
        const double t2 = ldd(g + (uint32_t)(0x905028u));
        /* 42db84 mov dword ptr [esp], edx */
        wr32(gp(g, esp), edx);
        /* 42db87 movzx edx, byte ptr [ecx + 0x1] */
        edx = (uint32_t)g[(uint32_t)(ecx + 0x1u)];
        /* 42db8b fdiv st(1), st */
        const double t3 = R(t1 / t2);
        /* 42db8d movzx ecx, byte ptr [ecx + 0x2] */
        ecx = (uint32_t)g[(uint32_t)(ecx + 0x2u)];
        /* 42db91 fxch st(1) */
        /* 42db93 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t3);
        /* 42db95 fild dword ptr [esp] */
        const double t4 = (double)(int32_t)rd32(gp(g, esp));
        /* 42db98 mov dword ptr [esp], edx */
        wr32(gp(g, esp), edx);
        /* 42db9b fdiv st, st(1) */
        const double t5 = R(t4 / t2);
        /* 42db9d fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t5);
        /* 42dba0 fild dword ptr [esp] */
        const double t6 = (double)(int32_t)rd32(gp(g, esp));
        /* 42dba3 mov dword ptr [esp], ecx */
        wr32(gp(g, esp), ecx);
        /* 42dba6 fdiv st, st(1) */
        const double t7 = R(t6 / t2);
        /* 42dba8 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t7);
        /* 42dbab fild dword ptr [esp] */
        const double t8 = (double)(int32_t)rd32(gp(g, esp));
        /* 42dbae fdivrp st(1), st */
        const double t9 = R(t8 / t2);
        /* 42dbb0 fstp dword ptr [eax + 0xc] */
        stf((gp(g, eax) + 0xc), (float)t9);
        /* 42dbb3 pop ecx */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        ecx = t10;
        /* 42dbb4 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_42db70_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_42db70(s, g, SELF, 0); }
void *sub_42db70(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42DB70U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_42db70(s, g, SELF, 1); else body_42db70_pc53(s, g, SELF);
    NCOUNT(sa2v_native_math_calls[1]);
    return memory;
}
static inline __attribute__((always_inline)) void body_42ac30(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_42ac30: COVX(0x42ac30);
        /* 42ac30 mov edx, ecx */
        edx = ecx;
        /* 42ac32 sar ecx, 0x4 */
        const uint32_t t0 = (uint32_t)((int32_t)ecx >> 4);
        ecx = t0;
        /* 42ac35 and ecx, 0xfff */
        const uint32_t t1 = (uint32_t)(ecx & 0xfffu);
        ecx = t1;
        /* 42ac3b mov eax, ecx */
        eax = ecx;
        /* 42ac3d and edx, 0xf */
        const uint32_t t2 = (uint32_t)(edx & 0xfu);
        edx = t2;
        /* 42ac40 sub esp, 0x8 */
        const uint32_t t3 = (uint32_t)(esp - 0x8u);
        const uint32_t t4 = esp;
        esp = t3;
        /* 42ac43 and eax, 0xc00 */
        const uint32_t t5 = (uint32_t)(eax & 0xc00u);
        eax = t5;
        /* 42ac48 test edx, edx */
        const uint32_t t6 = (edx & edx);
        /* 42ac4a jne 0x42acc9 */
        if (t6 != 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_42acc9;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_42ac4c;
        L_42acc9: COVX(0x42acc9);
        /* 42acc9 cmp eax, 0x800 */
        const uint32_t t7 = eax;
        const uint32_t t8 = 0x800u;
        /* 42acce push esi */
        const uint32_t t9 = esi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 42accf jg 0x42ad4a */
        if ((int32_t)t7 > (int32_t)t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_42ad4a;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_42acd1;
        L_42ac4c: COVX(0x42ac4c);
        /* 42ac4c cmp eax, 0x800 */
        const uint32_t t10 = eax;
        const uint32_t t11 = 0x800u;
        /* 42ac51 jg 0x42acad */
        if ((int32_t)t10 > (int32_t)t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_42acad;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_42ac53;
        L_42ad4a: COVX(0x42ad4a);
        /* 42ad4a cmp eax, 0xc00 */
        const uint32_t t12 = eax;
        const uint32_t t13 = 0xc00u;
        /* 42ad4f jne 0x42ad67 */
        if (t12 != t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_42ad67;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_42ad51;
        L_42acd1: COVX(0x42acd1);
        /* 42acd1 je 0x42ad20 */
        if (fl_z) {
        goto L_42ad20;
        }
        goto L_42acd3;
        L_42acad: COVX(0x42acad);
        /* 42acad cmp eax, 0xc00 */
        const uint32_t t14 = eax;
        const uint32_t t15 = 0xc00u;
        /* 42acb2 jne 0x42ada3 */
        if (t14 != t15) {
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_42ada3;
        }
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_42acb8;
        L_42ac53: COVX(0x42ac53);
        /* 42ac53 je 0x42ac91 */
        if (fl_z) {
        goto L_42ac91;
        }
        goto L_42ac55;
        L_42ad67: COVX(0x42ad67);
        /* 42ad67 fld dword ptr [esp + 0x8] */
        const double t16 = (double)ldf((gp(g, esp) + 0x8));
        /* 42ad6b fld dword ptr [esp + 0x4] */
        const double t17 = (double)ldf((gp(g, esp) + 0x4));
        /* 42ad6f fld st(0) */
        /* 42ad71 fsubp st(2), st */
        const double t18 = R(t16 - t17);
        /* 42ad73 fxch st(1) */
        /* 42ad75 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t18);
        /* 42ad79 fld dword ptr [esp + 0x8] */
        const double t19 = (double)ldf((gp(g, esp) + 0x8));
        /* 42ad7d mov dword ptr [esp + 0x8], edx */
        wr32((gp(g, esp) + 0x8), edx);
        /* 42ad81 fild dword ptr [esp + 0x8] */
        const double t20 = (double)(int32_t)rd32((gp(g, esp) + 0x8));
        /* 42ad85 test edx, edx */
        const uint32_t t21 = (edx & edx);
        /* 42ad87 jge 0x42ad8f */
        if (!((int32_t)t21 < 0)) {
        { const double n0_ = t20; const double n1_ = t19; const double n2_ = t17; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_42ad8f;
        }
        { const double n0_ = t20; const double n1_ = t19; const double n2_ = t17; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_42ad89;
        L_42ad51: COVX(0x42ad51);
        /* 42ad51 fld dword ptr [4*ecx + 0x8a9f88] */
        const double t22 = (double)ldf(g + (uint32_t)(4*ecx + 0x8a9f88u));
        /* 42ad58 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t22);
        /* 42ad5c fld dword ptr [4*ecx + 0x8a9f8c] */
        const double t23 = (double)ldf(g + (uint32_t)(4*ecx + 0x8a9f8cu));
        { const double n0_ = t23; x[0] = n0_; }
        goto L_42ad63;
        L_42ad20: COVX(0x42ad20);
        /* 42ad20 lea eax, [4*ecx] */
        eax = (uint32_t)(4*ecx);
        /* 42ad27 mov esi, 0x8aff88 */
        esi = 0x8aff88u;
        /* 42ad2c sub esi, eax */
        const uint32_t t24 = (uint32_t)(esi - eax);
        const uint32_t t25 = esi;
        esi = t24;
        /* 42ad2e fld dword ptr [esi] */
        const double t26 = (double)ldf(gp(g, esi));
        /* 42ad30 lea ecx, [4*ecx + 0x4] */
        ecx = (uint32_t)(4*ecx + 0x4u);
        /* 42ad37 fchs  */
        const double t27 = -t26;
        /* 42ad39 mov eax, 0x8aff88 */
        eax = 0x8aff88u;
        /* 42ad3e fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t27);
        /* 42ad42 sub eax, ecx */
        const uint32_t t28 = (uint32_t)(eax - ecx);
        const uint32_t t29 = eax;
        eax = t28;
        /* 42ad44 fld dword ptr [eax] */
        const double t30 = (double)ldf(gp(g, eax));
        /* 42ad46 fchs  */
        const double t31 = -t30;
        /* 42ad48 jmp 0x42ad63 */
        { const double n0_ = t31; x[0] = n0_; }
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_42ad63;
        L_42acd3: COVX(0x42acd3);
        /* 42acd3 test eax, eax */
        const uint32_t t32 = (eax & eax);
        /* 42acd5 je 0x42acfa */
        if (t32 == 0) {
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_42acfa;
        }
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_42acd7;
        L_42ada3: COVX(0x42ada3);
        /* 42ada3 fld dword ptr [esp] */
        const double t33 = (double)ldf(gp(g, esp));
        /* 42ada6 add esp, 0x8 */
        const uint32_t t34 = (uint32_t)(esp + 0x8u);
        esp = t34;
        /* 42ada9 ret  */
        { const double n0_ = t33; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_42acb8: COVX(0x42acb8);
        /* 42acb8 fld dword ptr [4*ecx + 0x8a9f88] */
        const double t35 = (double)ldf(g + (uint32_t)(4*ecx + 0x8a9f88u));
        /* 42acbf fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t35);
        /* 42acc2 fld dword ptr [esp] */
        const double t36 = (double)ldf(gp(g, esp));
        /* 42acc5 add esp, 0x8 */
        const uint32_t t37 = (uint32_t)(esp + 0x8u);
        esp = t37;
        /* 42acc8 ret  */
        { const double n0_ = t36; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_42ac91: COVX(0x42ac91);
        /* 42ac91 lea edx, [4*ecx] */
        edx = (uint32_t)(4*ecx);
        /* 42ac98 mov eax, 0x8aff88 */
        eax = 0x8aff88u;
        /* 42ac9d sub eax, edx */
        const uint32_t t38 = (uint32_t)(eax - edx);
        const uint32_t t39 = eax;
        eax = t38;
        /* 42ac9f fld dword ptr [eax] */
        const double t40 = (double)ldf(gp(g, eax));
        /* 42aca1 fchs  */
        const double t41 = -t40;
        /* 42aca3 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t41);
        /* 42aca6 fld dword ptr [esp] */
        const double t42 = (double)ldf(gp(g, esp));
        /* 42aca9 add esp, 0x8 */
        const uint32_t t43 = (uint32_t)(esp + 0x8u);
        esp = t43;
        /* 42acac ret  */
        { const double n0_ = t42; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_42ac55: COVX(0x42ac55);
        /* 42ac55 test eax, eax */
        const uint32_t t44 = (eax & eax);
        /* 42ac57 je 0x42ac77 */
        if (t44 == 0) {
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_42ac77;
        }
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_42ac59;
        L_42ad8f: COVX(0x42ad8f);
        /* 42ad8f fmul qword ptr [0x9057a8] */
        const double t45 = R(x[0] * ldd(g + (uint32_t)(0x9057a8u)));
        /* 42ad95 pop esi */
        const uint32_t t46 = rd32(gp(g, esp));
        esp += 4;
        esi = t46;
        /* 42ad96 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t45);
        /* 42ad9a fmul dword ptr [esp + 0x4] */
        const double t47 = R(x[1] * (double)ldf((gp(g, esp) + 0x4)));
        /* 42ad9e faddp st(1), st */
        const double t48 = R(x[2] + t47);
        /* 42ada0 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t48);
        goto L_42ada3;
        L_42ad89: COVX(0x42ad89);
        /* 42ad89 fadd dword ptr [0x904df8] */
        const double t49 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
        { const double n0_ = t49; x[0] = n0_; }
        goto L_42ad8f;
        L_42ad63: COVX(0x42ad63);
        /* 42ad63 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)x[0]);
        goto L_42ad67;
        L_42acfa: COVX(0x42acfa);
        /* 42acfa lea eax, [4*ecx] */
        eax = (uint32_t)(4*ecx);
        /* 42ad01 mov esi, 0x8adf88 */
        esi = 0x8adf88u;
        /* 42ad06 sub esi, eax */
        const uint32_t t50 = (uint32_t)(esi - eax);
        const uint32_t t51 = esi;
        esi = t50;
        /* 42ad08 fld dword ptr [esi] */
        const double t52 = (double)ldf(gp(g, esi));
        /* 42ad0a lea ecx, [4*ecx + 0x4] */
        ecx = (uint32_t)(4*ecx + 0x4u);
        /* 42ad11 mov eax, 0x8adf88 */
        eax = 0x8adf88u;
        /* 42ad16 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t52);
        /* 42ad1a sub eax, ecx */
        const uint32_t t53 = (uint32_t)(eax - ecx);
        const uint32_t t54 = eax;
        eax = t53;
        /* 42ad1c fld dword ptr [eax] */
        const double t55 = (double)ldf(gp(g, eax));
        /* 42ad1e jmp 0x42ad63 */
        { const double n0_ = t55; x[0] = n0_; }
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_42ad63;
        L_42acd7: COVX(0x42acd7);
        /* 42acd7 cmp eax, 0x400 */
        const uint32_t t56 = eax;
        const uint32_t t57 = 0x400u;
        /* 42acdc jne 0x42ad67 */
        if (t56 != t57) {
        fl_z = (uint32_t)t56 == (uint32_t)t57; fl_s = ((int32_t)(uint32_t)(t56 - t57) < 0);
        goto L_42ad67;
        }
        fl_z = (uint32_t)t56 == (uint32_t)t57; fl_s = ((int32_t)(uint32_t)(t56 - t57) < 0);
        goto L_42ace2;
        L_42ac77: COVX(0x42ac77);
        /* 42ac77 lea eax, [4*ecx] */
        eax = (uint32_t)(4*ecx);
        /* 42ac7e mov ecx, 0x8adf88 */
        ecx = 0x8adf88u;
        /* 42ac83 sub ecx, eax */
        const uint32_t t58 = (uint32_t)(ecx - eax);
        const uint32_t t59 = ecx;
        ecx = t58;
        /* 42ac85 fld dword ptr [ecx] */
        const double t60 = (double)ldf(gp(g, ecx));
        /* 42ac87 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t60);
        /* 42ac8a fld dword ptr [esp] */
        const double t61 = (double)ldf(gp(g, esp));
        /* 42ac8d add esp, 0x8 */
        const uint32_t t62 = (uint32_t)(esp + 0x8u);
        esp = t62;
        /* 42ac90 ret  */
        { const double n0_ = t61; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_42ac59: COVX(0x42ac59);
        /* 42ac59 cmp eax, 0x400 */
        const uint32_t t63 = eax;
        const uint32_t t64 = 0x400u;
        /* 42ac5e jne 0x42ada3 */
        if (t63 != t64) {
        fl_z = (uint32_t)t63 == (uint32_t)t64; fl_s = ((int32_t)(uint32_t)(t63 - t64) < 0);
        goto L_42ada3;
        }
        fl_z = (uint32_t)t63 == (uint32_t)t64; fl_s = ((int32_t)(uint32_t)(t63 - t64) < 0);
        goto L_42ac64;
        L_42ace2: COVX(0x42ace2);
        /* 42ace2 fld dword ptr [4*ecx + 0x8abf88] */
        const double t65 = (double)ldf(g + (uint32_t)(4*ecx + 0x8abf88u));
        /* 42ace9 fchs  */
        const double t66 = -t65;
        /* 42aceb fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t66);
        /* 42acef fld dword ptr [4*ecx + 0x8abf8c] */
        const double t67 = (double)ldf(g + (uint32_t)(4*ecx + 0x8abf8cu));
        /* 42acf6 fchs  */
        const double t68 = -t67;
        /* 42acf8 jmp 0x42ad63 */
        { const double n0_ = t68; x[0] = n0_; }
        goto L_42ad63;
        L_42ac64: COVX(0x42ac64);
        /* 42ac64 fld dword ptr [4*ecx + 0x8abf88] */
        const double t69 = (double)ldf(g + (uint32_t)(4*ecx + 0x8abf88u));
        /* 42ac6b fchs  */
        const double t70 = -t69;
        /* 42ac6d fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t70);
        /* 42ac70 fld dword ptr [esp] */
        const double t71 = (double)ldf(gp(g, esp));
        /* 42ac73 add esp, 0x8 */
        const uint32_t t72 = (uint32_t)(esp + 0x8u);
        esp = t72;
        /* 42ac76 ret  */
        { const double n0_ = t71; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_42ac30_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_42ac30(s, g, SELF, 0); }
void *sub_42ac30(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42AC30U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_42ac30(s, g, SELF, 1); else body_42ac30_pc53(s, g, SELF);
    NCOUNT(sa2v_native_math_calls[2]);
    return memory;
}
static inline __attribute__((always_inline)) void body_77fbd0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_77fbd0: COVX(0x77fbd0);
        /* 77fbd0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 77fbd1 mov ebp, esp */
        ebp = esp;
        /* 77fbd3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 77fbd6 sub esp, 0x8 */
        const uint32_t t2 = (uint32_t)(esp - 0x8u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 77fbd9 fld dword ptr [ecx + 0x4] */
        const double t4 = (double)ldf((gp(g, ecx) + 0x4));
        /* 77fbdc fsub dword ptr [eax + 0x4] */
        const double t5 = R(t4 - (double)ldf((gp(g, eax) + 0x4)));
        /* 77fbdf fld dword ptr [ecx] */
        const double t6 = (double)ldf(gp(g, ecx));
        /* 77fbe1 fsub dword ptr [eax] */
        const double t7 = R(t6 - (double)ldf(gp(g, eax)));
        /* 77fbe3 fld dword ptr [ecx + 0x8] */
        const double t8 = (double)ldf((gp(g, ecx) + 0x8));
        /* 77fbe6 fsub dword ptr [eax + 0x8] */
        const double t9 = R(t8 - (double)ldf((gp(g, eax) + 0x8)));
        /* 77fbe9 fld st(1) */
        /* 77fbeb fmulp st(2), st */
        const double t10 = R(t7 * t7);
        /* 77fbed fld st(2) */
        /* 77fbef fmulp st(3), st */
        const double t11 = R(t5 * t5);
        /* 77fbf1 fxch st(1) */
        /* 77fbf3 faddp st(2), st */
        const double t12 = R(t11 + t10);
        /* 77fbf5 fmul st(0), st */
        const double t13 = R(t9 * t9);
        /* 77fbf7 faddp st(1), st */
        const double t14 = R(t12 + t13);
        /* 77fbf9 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t14);
        /* 77fbfd fld dword ptr [esp + 0x4] */
        const double t15 = (double)ldf((gp(g, esp) + 0x4));
        /* 77fc01 fcom qword ptr [0x904de0] */
        const unsigned t16 = cmpcc(t15, ldd(g + (uint32_t)(0x904de0u)));
        /* 77fc07 fnstsw ax */
        ax_sw = X86C_FNSTSW(t16, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 77fc09 test ah, 0x5 */
        /* 77fc0c jp 0x77fc1a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t15; x[0] = n0_; }
        goto L_77fc1a;
        }
        { const double n0_ = t15; x[0] = n0_; }
        goto L_77fc0e;
        L_77fc1a: COVX(0x77fc1a);
        /* 77fc1a call 0x8290a0 */
        CALL(sub_8290a0, 0x8290a0u, 0x77fc1fu, 1, 1);
        /* 77fc1f fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[0]);
        /* 77fc23 fld dword ptr [esp + 0x4] */
        const double t17 = (double)ldf((gp(g, esp) + 0x4));
        /* 77fc27 mov esp, ebp */
        esp = ebp;
        /* 77fc29 pop ebp */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        ebp = t18;
        /* 77fc2a ret  */
        { const double n0_ = t17; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_77fc0e: COVX(0x77fc0e);
        /* 77fc0e fstp st(0) */
        /* 77fc10 fld dword ptr [0x8af004] */
        const double t19 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 77fc16 mov esp, ebp */
        esp = ebp;
        /* 77fc18 pop ebp */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        ebp = t20;
        /* 77fc19 ret  */
        { const double n0_ = t19; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_77fbd0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_77fbd0(s, g, SELF, 0); }
#define sub_77fbd0 wq_real_77fbd0   /* sa2v_wq.c defines sub_77fbd0: the lean path (run.cfg wq=) or this body */
void *sub_77fbd0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x77FBD0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_77fbd0(s, g, SELF, 1); else body_77fbd0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_math_calls[3]);
    return memory;
}
#undef sub_77fbd0
