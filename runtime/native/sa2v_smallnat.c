/* sa2v_smallnat.c (branch ce60-skelwalk, 2026-12-05, docs/SKELWALK_20261205.md section 6): two small exact natives on the game's
 * own entries, behind run.cfg small_nat= (host env SA2V_SMALL_NAT, or the file named by SA2V_SMALLNAT_KEYFILE: "small_nat N"), default 0.
 *   bit 1  0x77F3A0 vector normalise (usercall ESI = float[3]; leaves |v| in ST0): the x86c body of sa2v_collresp2.c, copied unchanged
 *          (tools/collresp2/gen.sh, tools/x87sem/x86c; proven there by the collresp2 difftest), with that file's head (state offsets, R(),
 *          FNSTSW image, CALL with the _CIsqrt direct path). Every caller of 0x77F3A0 gets it, not only the collision handlers.
 *   bit 2  0x7ACDE0 CRT memset (cdecl dst, value byte, n): memset of the bytes; EAX = dst, ECX = dst (n < 4) or 0, EDX = 0, EDI kept,
 *          PUSH EDI written at [E-4] when n != 0, ESP = E + 4. The SSE2 path (value 0, n >= 100h, [0x1D19BA4] != 0) calls the game's code.
 *   bit 4  verify (with bit 1 / 2): run the native, keep its result, restore state block + guest windows, run the translated function,
 *          compare EAX..EDI, ESP, CW, SW, the x87 flag bytes, ST0 (normalise), the stack window [ESP-100h, ESP+40h) and the written bytes.
 *          SMALLNAT line: calls, verified, mismatches.
 * Why (host RPROF of the mech player MainSub 0x741530 on Prison Lane, build/mech/rp741_pl.log): 0x77F3A0 21.7 calls 10.5 us / tick,
 * 0x7ACDE0 34.7 calls 6.7 us / tick, both translated. Vita ESTIMATE together ~0.1 ms / frame on PL.
 * Link: Vita -Wl,--wrap=sub_77f3a0 -Wl,--wrap=sub_7acde0 (CMakeLists.txt; inert in the SND_PROFILE build, which wraps sub_7acde0);
 * host harness: the translated bodies renamed tsx_77f3a0 / tsx_7acde0 (OW_TSX). Host mutants: env SA2V_SMALLNAT_MUT = 1 (normalise: x
 * component 1 ulp off), 2 (memset: ECX 0 for n < 4), 3 (memset: one byte short). */
#include <stdint.h>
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
#include "sa2v_lean.h"   /* LEAN_R / LEAN_DISPATCH (fastr24, docs/LEAN_ROUND.md) */
#define R(x) LEAN_R(p24, x)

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
        CR2_NOTE(va); \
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


#define CR2_NOTE(va) ((void)0)
#if defined(SA2V_SMALLNAT_INERT)
#  define W77 sa2v_smallnat_unused77
#  define R77 sub_77f3a0
#  define WCD sa2v_smallnat_unusedcd
#  define RCD sub_7acde0
#elif defined(__arm__)
#  define W77 __wrap_sub_77f3a0
#  define R77 __real_sub_77f3a0
#  define WCD __wrap_sub_7acde0
#  define RCD __real_sub_7acde0
#else
#  define W77 sub_77f3a0
#  define R77 tsx_77f3a0
#  define WCD sub_7acde0
#  define RCD tsx_7acde0
#endif
void *R77(void *, uint32_t, void *);
void *RCD(void *, uint32_t, void *);

/* guest 0x77F3A0 (x86c) */
static inline __attribute__((always_inline)) void body_77f3a0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_77f3a0: COVX(0x77f3a0);
        /* 77f3a0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 77f3a1 mov ebp, esp */
        ebp = esp;
        /* 77f3a3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 77f3a6 fld dword ptr [esi + 0x4] */
        const double t2 = (double)ldf((gp(g, esi) + 0x4));
        /* 77f3a9 sub esp, 0x8 */
        const uint32_t t3 = (uint32_t)(esp - 0x8u);
        const uint32_t t4 = esp;
        esp = t3;
        /* 77f3ac fld dword ptr [esi] */
        const double t5 = (double)ldf(gp(g, esi));
        /* 77f3ae fld dword ptr [esi + 0x8] */
        const double t6 = (double)ldf((gp(g, esi) + 0x8));
        /* 77f3b1 fld st(1) */
        /* 77f3b3 fmulp st(2), st */
        const double t7 = R(t5 * t5);
        /* 77f3b5 fld st(2) */
        /* 77f3b7 fmulp st(3), st */
        const double t8 = R(t2 * t2);
        /* 77f3b9 fxch st(1) */
        /* 77f3bb faddp st(2), st */
        const double t9 = R(t8 + t7);
        /* 77f3bd fmul st(0), st */
        const double t10 = R(t6 * t6);
        /* 77f3bf faddp st(1), st */
        const double t11 = R(t9 + t10);
        /* 77f3c1 fldz  */
        /* 77f3c3 fcom st(1) */
        const unsigned t12 = cmpcc(0.0, t11);
        /* 77f3c5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t12, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 77f3c7 test ah, 0x5 */
        /* 77f3ca jp 0x77f3d0 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t11; x[0] = n0_; x[1] = n1_; }
        goto L_77f3d0;
        }
        { const double n0_ = 0.0; const double n1_ = t11; x[0] = n0_; x[1] = n1_; }
        goto L_77f3cc;
        L_77f3d0: COVX(0x77f3d0);
        /* 77f3d0 fstp st(1) */
        goto L_77f3d2;
        L_77f3cc: COVX(0x77f3cc);
        /* 77f3cc fstp st(0) */
        /* 77f3ce jmp 0x77f3d2 */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_77f3d2;
        L_77f3d2: COVX(0x77f3d2);
        /* 77f3d2 call 0x8290a0 */
        CALL(sub_8290a0, 0x8290a0u, 0x77f3d7u, 1, 1);
        /* 77f3d7 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[0]);
        /* 77f3db fld dword ptr [esp + 0x4] */
        const double t13 = (double)ldf((gp(g, esp) + 0x4));
        /* 77f3df fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t13);
        /* 77f3e3 fld dword ptr [esp + 0x4] */
        const double t14 = (double)ldf((gp(g, esp) + 0x4));
        /* 77f3e7 fcom qword ptr [0x904e00] */
        const unsigned t15 = cmpcc(t14, ldd(g + (uint32_t)(0x904e00u)));
        /* 77f3ed fnstsw ax */
        ax_sw = X86C_FNSTSW(t15, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 77f3ef test ah, 0x41 */
        /* 77f3f2 jne 0x77f41a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t14; x[0] = n0_; }
        goto L_77f41a;
        }
        { const double n0_ = t14; x[0] = n0_; }
        goto L_77f3f4;
        L_77f41a: COVX(0x77f41a);
        /* 77f41a mov esp, ebp */
        esp = ebp;
        /* 77f41c pop ebp */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ebp = t16;
        /* 77f41d ret  */
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_77f3f4: COVX(0x77f3f4);
        /* 77f3f4 fld st(0) */
        /* 77f3f6 fld1  */
        /* 77f3f8 fdivrp st(1), st */
        const double t17 = R(1.0 / x[0]);
        /* 77f3fa fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t17);
        /* 77f3fe fld dword ptr [esi] */
        const double t18 = (double)ldf(gp(g, esi));
        /* 77f400 fld dword ptr [esp + 0x4] */
        const double t19 = (double)ldf((gp(g, esp) + 0x4));
        /* 77f404 fld st(0) */
        /* 77f406 fmulp st(2), st */
        const double t20 = R(t18 * t19);
        /* 77f408 fxch st(1) */
        /* 77f40a fstp dword ptr [esi] */
        stf(gp(g, esi), (float)t20);
        /* 77f40c fld st(0) */
        /* 77f40e fmul dword ptr [esi + 0x4] */
        const double t21 = R(t19 * (double)ldf((gp(g, esi) + 0x4)));
        /* 77f411 fstp dword ptr [esi + 0x4] */
        stf((gp(g, esi) + 0x4), (float)t21);
        /* 77f414 fmul dword ptr [esi + 0x8] */
        const double t22 = R(t19 * (double)ldf((gp(g, esi) + 0x8)));
        /* 77f417 fstp dword ptr [esi + 0x8] */
        stf((gp(g, esi) + 0x8), (float)t22);
        goto L_77f41a;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_77f3a0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_77f3a0(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_77f3a0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x77F3A0U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_77f3a0(s, g, SELF, 2), body_77f3a0(s, g, SELF, 1)); } else body_77f3a0_pc53(s, g, SELF);
    return memory;
}

int sa2v_small_nat;   /* run.cfg small_nat= (main.c) */
static int sn_mut;
static uint32_t sn_n[2], sn_ver[2], sn_mism[2], sn_mfield[2], sn_fb;

/* 0x7ACDE0 */
static void *nh_7acde0(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x7ACDE0u);
    const uint32_t E = rd32(s + N_ESP), d = rd32(g + E + 4u), c = g[E + 8u], n = rd32(g + E + 12u);
    if ((c == 0 && n >= 0x100u && rd32(g + 0x01D19BA4u) != 0) || (n && ((uint64_t)d + n > 0x0C000000u || d < 0x10000u))) { sn_fb++; return RCD(state, pc, memory); }
    if (n) {
        wr32(g + E - 4u, rd32(s + N_EDI));
        memset(g + d, (int)c, n - (sn_mut == 3 ? 1u : 0u));
    }
    wr32(s + N_EAX, d);
    wr32(s + N_ECX, n < 4u ? (sn_mut == 2 && n ? 0u : d) : 0u);
    wr32(s + N_EDX, 0);
    wr32(s + N_ESP, E + 4u);
    return memory;
}
static void *nh77m(void *state, uint32_t pc, void *memory) {   /* the normalise native (+ host mutant 1) */
    nh_77f3a0(state, pc, memory);
    if (sn_mut == 1) { u8 *g = (u8 *)memory; const uint32_t esi = rd32((u8 *)state + N_ESI); wr32(g + esi, rd32(g + esi) ^ 1u); }
    return memory;
}

/* verify: windows as cr2_verify of sa2v_collresp2.c (state block, guest stack [ESP-100h, ESP+40h)), plus the normalised vector
 * (ESI, 12 bytes) or the memset destination (up to 256 bytes compared; larger ones only their first 256) */
enum { SN_SB = 4096, SN_GLO = 0x100, SN_GW = 0x140, SN_DW = 256 };
static void *sn_verify(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *tsx, int which) {
    static u8 sv[SN_SB], sn[SN_SB], gw0[SN_GW], gwn[SN_GW], dw0[SN_DW], dwn[SN_DW];
    static int busy;   /* memset is also called by the sound / worker threads: one verifier at a time, the others run the native */
    if (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) return nat(s, pc, g);
    const uint32_t e = rd32(s + N_ESP), lo = e - SN_GLO;
    uint32_t da, dl;
    if (which == 0) { da = rd32(s + N_ESI); dl = 12; }
    else { da = rd32(g + e + 4u); dl = rd32(g + e + 12u); if (dl > SN_DW) dl = SN_DW; }
    if (dl && (da < 0x10000u || (uint64_t)da + dl > 0x0C000000u)) dl = 0;
    memcpy(sv, s, SN_SB); memcpy(gw0, g + lo, SN_GW); if (dl) memcpy(dw0, g + da, dl);
    nat(s, pc, g);
    memcpy(sn, s, SN_SB); memcpy(gwn, g + lo, SN_GW); if (dl) memcpy(dwn, g + da, dl);
    memcpy(s, sv, SN_SB); memcpy(g + lo, gw0, SN_GW); if (dl) memcpy(g + da, dw0, dl);
    tsx(s, pc, g);
    uint16_t swt; memcpy(&swt, s + N_SW, 2); const unsigned tt = ((unsigned)swt >> 11) & 7u;
    const struct { unsigned off, len; } F[] = {
        {N_EAX, 4}, {N_ECX, 4}, {N_EDX, 4}, {N_EBX, 4}, {N_EBP, 4}, {N_ESI, 4}, {N_EDI, 4}, {N_ESP, 4},
        {N_CW, 2}, {N_SW, 2}, {N_SWF, 20}, {N_ST0 + N_STS * tt, 8}};
    unsigned bad = 0;
    for (unsigned i = 0; i < sizeof F / sizeof F[0]; i++) {
        if (which == 1 && i >= 10) break;   /* memset: no x87 state touched (the flags / ST0 are not its outputs) */
        if (memcmp(s + F[i].off, sn + F[i].off, F[i].len)) bad |= 1u << i;
    }
    if (memcmp(g + lo, gwn, SN_GW)) bad |= 1u << 12;
    if (dl && memcmp(g + da, dwn, dl)) bad |= 1u << 13;
    sn_ver[which]++; sn_mfield[which] |= bad; sn_mism[which] += bad != 0;
#if !defined(__arm__)
    static int shown;
    if (bad && shown++ < 8) { fprintf(stderr, "SMALLNAT verify FAIL %s fields 0x%x eax %08x/%08x ecx %08x/%08x\n", which ? "7acde0" : "77f3a0", bad,
                                      rd32(s + N_EAX), rd32(sn + N_EAX), rd32(s + N_ECX), rd32(sn + N_ECX)); }
#endif
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
    return g;
}
void sa2v_smallnat_dump(void (*out)(const char *)) {
    if (!sa2v_small_nat && !sn_ver[0] && !sn_ver[1]) return;
    char b[300];
    snprintf(b, sizeof b, "SMALLNAT small_nat %d | 77f3a0 native %u verify %u mism %u fields 0x%x | 7acde0 native %u verify %u mism %u fields 0x%x sse-fallback %u",
             sa2v_small_nat, (unsigned)sn_n[0], (unsigned)sn_ver[0], (unsigned)sn_mism[0], (unsigned)sn_mfield[0],
             (unsigned)sn_n[1], (unsigned)sn_ver[1], (unsigned)sn_mism[1], (unsigned)sn_mfield[1], (unsigned)sn_fb);
    out(b);
}
#if !defined(__arm__)
static void sn_out(const char *l) { fprintf(stderr, "%s\n", l); }
static void sn_tick(void) { static uint32_t t; if ((++t & 0xFFFFu) == 0) sa2v_smallnat_dump(sn_out); }   /* the harness ends with _exit: print periodically */
__attribute__((constructor)) static void sn_env(void) {
    const char *e = getenv("SA2V_SMALL_NAT"); if (e) sa2v_small_nat = atoi(e);
    e = getenv("SA2V_SMALLNAT_MUT"); if (e) sn_mut = atoi(e);
    e = getenv("SA2V_SMALLNAT_KEYFILE");
    if (e) { FILE *f = fopen(e, "r"); int v; if (f) { if (fscanf(f, "small_nat %d", &v) == 1) sa2v_small_nat = v; fclose(f); } }
    if (e || sa2v_small_nat || sn_mut) fprintf(stderr, "SMALLNAT boot small_nat %d mut %d\n", sa2v_small_nat, sn_mut);
}
#define SN_TICK() sn_tick()
#else
#define SN_TICK() ((void)0)
#endif

void *W77(void *state, uint32_t pc, void *memory) {
    const int k = sa2v_small_nat;
    if (__builtin_expect(!(k & 1), 1)) return R77(state, pc, memory);
    sn_n[0]++; SN_TICK();
    if (k & 4) return sn_verify((u8 *)state, pc, (u8 *)memory, nh77m, R77, 0);
    return nh77m(state, pc, memory);
}
void *WCD(void *state, uint32_t pc, void *memory) {
    const int k = sa2v_small_nat;
    if (__builtin_expect(!(k & 2), 1)) return RCD(state, pc, memory);
    sn_n[1]++; SN_TICK();
    if (k & 4) return sn_verify((u8 *)state, pc, (u8 *)memory, nh_7acde0, RCD, 1);
    return nh_7acde0(state, pc, memory);
}
