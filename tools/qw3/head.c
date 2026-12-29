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
#if !defined(__arm__)
int q3_mut;   /* host only: SA2V_QW3_MUT=1 flips the lowest bit of every float store of the natives, 2 flips bit 0 of every dword store at an address = 8 mod 16 (mutation checks of the verify compare) */
#define Q3_MUT1 ((uint32_t)(q3_mut == 1))
#define Q3_MUT2(p) ((uint32_t)(q3_mut == 2 && ((uintptr_t)(p) & 15u) == 8u))
#else
#define Q3_MUT1 0u
#define Q3_MUT2(p) 0u
#endif
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v ^ Q3_MUT2(p); }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
/* a float store from the x87: a register never holds a signalling NaN (FLD quiets it), so a stored NaN is quiet even
 * when the compiler folds a load-store copy (float)(double)f into a plain move */
static inline void stf(u8 *p, float v) {
    uint32_t u; memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(p, u ^ Q3_MUT1);
}
static inline double ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }
static inline void std_(u8 *p, double v) { memcpy(p, &v, 8); }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline void wr8(u8 *p, uint32_t v) { *p = (u8)v; }
static inline void wr64(u8 *p, uint64_t v) { memcpy(p, &v, 8); }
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

/* FLDCW / FNSTCW / FISTP (x86c HAS_FLDCW listings, 0x77D0B0): the guest CW is kept in the state and in cw_; the host rounding mode follows its RC lazily
 * (X86C_RCSYNC before every rounding operation, call and ret after a FLDCW); a change of the precision control traps (never seen) */
int sa2_x87_fesetround(int x86);
static inline __attribute__((always_inline)) double rint_rc(double v, unsigned rc) {
    if (!(__builtin_fabs(v) < 4503599627370496.0)) return v;
    const double t = __builtin_trunc(v), frac = v - t;
    double r = t;
    if (frac != 0) {
        switch (rc) {
        case 0: { const double af = __builtin_fabs(frac); if (af > 0.5 || (af == 0.5 && ((int64_t)t & 1))) r = v < 0 ? t - 1 : t + 1; break; }
        case 1: if (frac < 0) r = t - 1; break;
        case 2: if (frac > 0) r = t + 1; break;
        default: break;
        }
    }
    return r == 0 ? __builtin_copysign(0.0, v) : r;
}
static inline __attribute__((always_inline)) uint32_t fist32(double v, uint32_t cw) {
    const double r = rint_rc(v, (cw >> 10) & 3u);
    return (r >= -2147483648.0 && r < 2147483648.0) ? (uint32_t)(int32_t)r : 0x80000000u;
}
static inline __attribute__((always_inline)) uint64_t fist64(double v, uint32_t cw) {
    const double r = rint_rc(v, (cw >> 10) & 3u);
    return (r >= -9223372036854775808.0 && r < 9223372036854775808.0) ? (uint64_t)(int64_t)r : UINT64_C(0x8000000000000000);
}
#define X86C_FNSTCW() (cw_)
#define X86C_FLDCW(v) do { cw_ = (uint32_t)(v); { const uint16_t c_ = (uint16_t)cw_; memcpy(s + N_CW, &c_, 2); } if (((cw_ >> 8) & 3u) != pc0_) __builtin_trap(); } while (0)
#define X86C_RCSYNC() do { if ((cw_ & 0xC00u) != rc_host) { rc_host = cw_ & 0xC00u; sa2_x87_fesetround((int)rc_host); } } while (0)
#define X86C_DIVERR(next) __builtin_trap()   /* qw3: the guest raises #DE here too (the game dies either way) */
#define X86C_FIST32(v) fist32((v), cw_)
#define X86C_FIST64(v) fist64((v), cw_)
#ifndef COVX
#define COVX(a)                 /* a coverage hook for the difftest (empty in the game) */
#endif
#define X86C_PROLOGUE_N(din) \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (((unsigned)sw0 >> 11) + (din)) & 7u; unsigned top_out = top0; \
    uint32_t swbase = sw0 & ~0x3800u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0, fl_c = 2, fl_o = 2; (void)fl_z; (void)fl_s; (void)fl_c; (void)fl_o; (void)p24; (void)SELF; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase; \
    uint32_t cw_; { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; } uint32_t rc_host = cw_ & 0xC00u; const uint32_t pc0_ = (cw_ >> 8) & 3u; (void)pc0_; (void)rc_host; (void)cw_;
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
#define X86C_FCC_ENTRY() ((unsigned)(s[N_SWF + 1] & 1u) << 8 | (unsigned)(s[N_SWF + 5] & 1u) << 10 | (unsigned)(s[N_SWF + 7] & 1u) << 14)
/* ST-in / ST-out conventions: x[0..n) from / to ST0.. (n values below the depth-0 TOP) */
#define X86C_LOAD_ST(n) \
    for (unsigned i_ = 0; i_ < (n); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (n) + i_) & 7u), 8)
#define X86C_RET_ST(n) do { \
        for (unsigned i_ = 0; i_ < (n); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (n) + i_) & 7u), &x[i_], 8); \
        top_out = (top0 - (n)) & 7u; \
    } while (0)
/* call fn (guest va) with d0 x87 values in ST0.. on the way in and d1 on the way out */
#define CALL(fn, va, ret, d0, d1) do { \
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
        { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; rc_host = cw_ & 0xC00u; } \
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

#include <stdlib.h>
#include <stdio.h>
__QW3_KEYS__
/* ---- verify (qw3 verify) ---- */
enum { Q3_SB = 4096, Q3_SLO = 0x4000, Q3_SHI = 0x40, Q3_SW = Q3_SLO + Q3_SHI, Q3_MLO = 0x60, Q3_MW = 0x660, 
#if defined(__arm__)
       Q3_LOG = 4096,
#else
       Q3_LOG = 1 << 18,   /* (host: the loaders store hundreds of thousands of times per entry; the Vita keeps 4096 and verify there falls back to the overflow rule) */
#endif

#if defined(__arm__)
       Q3_REC = 512, Q3_POOL = 1 << 17,
#else
       Q3_REC = 1 << 18, Q3_POOL = 1 << 28,   /* (host: 0x433580 makes 2 callee calls per loop turn, 100 k turns per entry) */
#endif
       Q3_NW = 3 };   /* (host maxima seen: 240 stores, 53 calls per entry) */
/* the verify copies q3t_* poll this in place of sa2v_preempt_flag (renamed in the copies: tools/hunter/build_tree.sh, CMake):
 * always 0, so phase 2 never yields the guest baton, as the native in phase 1 does not (another guest thread's stores
 * would land between the two runs) */
volatile uint8_t q3_nopreempt_flag;
#define Q3_MTOP 0x1A557FCu   /* the matrix-stack top pointer (the matrix natives push / pop 30h-byte matrices there) */
static uint32_t q3_la[Q3_LOG]; static uint8_t q3_ln[Q3_LOG], q3_lold[Q3_LOG][8], q3_lnew[Q3_LOG][8];
static unsigned q3_nlog; static int q3_lover; static uint32_t q3_lfn[Q3_LOG];
/* a recorded call leaving the set: callee, x87 in / out counts, the state block before it (the compared inputs), the
 * bytes of the state block and of the guest stack window it changed, its own frame below its ESP included (runs in q3_pool:
 * u16 offset, u16 length, bytes for the state; u32 offset from the window base, u32 length, bytes for the stack) */
typedef struct { uint32_t va, esp, d0, d1, sruns, snr, cruns, cnr, wruns[Q3_NW], wnr[Q3_NW]; uint8_t args[16]; uint32_t pre[9], post[8], wh[Q3_NW]; uint16_t cw1, sw1; uint8_t st[2][8], st1[2][8]; } q3_rec_t;
static q3_rec_t q3_rec[Q3_REC]; static unsigned q3_nrec, q3_rp, q3_pp; static int q3_phase;   /* 1 record, 2 replay */
static uint8_t q3_cpre[Q3_LOG][8];   /* (qw3) the guest bytes of every own store just before a callee runs */
static uint8_t q3_pool[Q3_POOL], q3_spre[Q3_SB], q3_wpre[Q3_NW][Q3_SW], q3_w0[Q3_NW][Q3_SW], q3_w1[Q3_NW][Q3_SW];
/* the windows a callee's changes are recorded / replayed in, restored before phase 2 and compared after it: 0 the guest
 * stack [entry ESP - 4000h, entry ESP + 40h), 1 the matrix stack [P - 60h, P + 600h) around the entry top P, 2 the top
 * pointer [0x1A557FC] */
static uint32_t q3_wlo, q3_wl[Q3_NW], q3_wn[Q3_NW];
static inline int q3_inwin(uint32_t a) { for (unsigned w = 0; w < Q3_NW; w++) if (a - q3_wl[w] < q3_wn[w]) return 1; return 0; }
/* a callee's memory inputs in the windows: a hash of each window before the call, checked again at the replay (FNV-1a over
 * words; the windows are whole multiples of 4 bytes) */
static uint32_t q3_hash(const u8 *p, unsigned n) { uint32_t h = 2166136261u; for (unsigned i = 0; i < n; i += 4) { h ^= rd32(p + i); h *= 16777619u; } return h; }
static void q3_logst(u8 *g, u8 *p, unsigned n) {
    if (q3_phase != 1) return;
    if (q3_nlog >= Q3_LOG) { q3_lover = 1; return; }
    q3_lfn[q3_nlog] = sa2v_cur_fn; q3_la[q3_nlog] = (uint32_t)(p - g); q3_ln[q3_nlog] = (uint8_t)n; memcpy(q3_lold[q3_nlog], p, n); q3_nlog++;
}
/* the verify bodies' guest stores (state writes use swr32) */
static inline void swr32(u8 *p, uint32_t v) { wr32(p, v); }
static inline void lwr32(u8 *g, u8 *p, uint32_t v) { q3_logst(g, p, 4); wr32(p, v); }
static inline void lwr16(u8 *g, u8 *p, uint32_t v) { q3_logst(g, p, 2); wr16(p, v); }
static inline void lwr8(u8 *g, u8 *p, uint32_t v) { q3_logst(g, p, 1); wr8(p, v); }
static inline void lwr64(u8 *g, u8 *p, uint64_t v) { q3_logst(g, p, 8); wr64(p, v); }
static inline void lstf(u8 *g, u8 *p, float v) { q3_logst(g, p, 4); stf(p, v); }
static inline void lstd(u8 *g, u8 *p, double v) { q3_logst(g, p, 8); std_(p, v); }
static const unsigned q3_regs[9] = { N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP, N_CW };
static unsigned q3_runs(const u8 *a, const u8 *b, unsigned n, int wide, unsigned *nr) {   /* changed-byte runs of b vs a into the pool */
    unsigned i = 0, start = q3_pp; *nr = 0;
    while (i < n) {
        if (a[i] == b[i]) { i++; continue; }
        unsigned j = i; while (j < n && a[j] != b[j]) j++;
        const unsigned h = wide ? 8u : 4u;
        if (q3_pp + h + (j - i) > Q3_POOL) { q3_over |= 1; return start; }
        if (wide) { const uint32_t o = i, l = j - i; memcpy(q3_pool + q3_pp, &o, 4); memcpy(q3_pool + q3_pp + 4, &l, 4); }
        else { const uint16_t o = (uint16_t)i, l = (uint16_t)(j - i); memcpy(q3_pool + q3_pp, &o, 2); memcpy(q3_pool + q3_pp + 2, &l, 2); }
        memcpy(q3_pool + q3_pp + h, b + i, j - i); q3_pp += h + (j - i); (*nr)++; i = j;
    }
    return start;
}
static void q3_apply(u8 *dst, unsigned p, unsigned nr, int wide, unsigned lim) {
    for (unsigned k = 0; k < nr; k++) {
        uint32_t o, l;
        if (wide) { memcpy(&o, q3_pool + p, 4); memcpy(&l, q3_pool + p + 4, 4); p += 8; }
        else { uint16_t o2, l2; memcpy(&o2, q3_pool + p, 2); memcpy(&l2, q3_pool + p + 2, 2); o = o2; l = l2; p += 4; }
        if (o + l <= lim) memcpy(dst + o, q3_pool + p, l);
        p += l;
    }
}
static inline unsigned q3_slot(const u8 *s, unsigned d, unsigned i) {   /* the state offset of x87 value i of d at the call */
    uint16_t sw; memcpy(&sw, s + N_SW, 2); return N_ST0 + N_STS * ((((unsigned)sw >> 11) + i) & 7u); (void)d;
}
/* phase 1: a call leaving the set, made for real and recorded (the CALL macro has written the registers, the x87 inputs
 * and the return address; s + N_ESP = the ESP at the callee's entry) */

#if !defined(__arm__)
#include "sa2v_rt.h"
/* (qw3, host only, SA2V_QW3_FULL=1) exact verify for functions whose callees write guest memory the function reads or leaves behind (loaders, readers):
 * a full-window snapshot at entry, per callee the full diff it made (replayed in phase 2 at that call), and a full compare of the final memory after phase 2 */
static int q3_full = -1; static u8 *q3_fs0, *q3_fs1, *q3_fp; static struct { u8 *buf; size_t n; } q3_gdiff[Q3_REC];
static int q3_full_on(void) { if (q3_full < 0) q3_full = getenv("SA2V_QW3_FULL") != NULL; return q3_full; }
static void q3_full_alloc(void) { if (!q3_fs0) { const size_t n = (size_t)SA2V_WINDOW_HI - 0x10000; q3_fs0 = malloc(n); q3_fs1 = malloc(n); q3_fp = malloc(n); } }
static void q3_full_diff(u8 *g, unsigned idx) {   /* runs of (offset, len, new bytes) where g differs from the pre-callee snapshot */
    const size_t n = (size_t)SA2V_WINDOW_HI - 0x10000; u8 *cur = g + 0x10000; size_t cap = 0, len = 0; u8 *buf = NULL;
    free(q3_gdiff[idx].buf); q3_gdiff[idx].buf = NULL; q3_gdiff[idx].n = 0;
    for (size_t k = 0; k < n;) {
        if (cur[k] == q3_fp[k]) { if (!(k & 7) && k + 8 <= n && !memcmp(cur + k, q3_fp + k, 8)) { k += 8; continue; } k++; continue; }
        size_t e = k + 1; while (e < n && (cur[e] != q3_fp[e] || (e + 1 < n && cur[e + 1] != q3_fp[e + 1]))) e++;
        const uint32_t o = (uint32_t)k + 0x10000, l = (uint32_t)(e - k);
        if (len + 8 + l > cap) { cap = (len + 8 + l) * 2; buf = realloc(buf, cap); }
        memcpy(buf + len, &o, 4); memcpy(buf + len + 4, &l, 4); memcpy(buf + len + 8, cur + k, l); len += 8 + l; k = e;
    }
    q3_gdiff[idx].buf = buf; q3_gdiff[idx].n = len;
}
static void q3_full_apply(u8 *g, unsigned idx) { const u8 *b = q3_gdiff[idx].buf; for (size_t p = 0; p < q3_gdiff[idx].n;) { uint32_t o, l; memcpy(&o, b + p, 4); memcpy(&l, b + p + 4, 4); memcpy(g + o, b + p + 8, l); p += 8 + l; } }
#endif
#if !defined(__arm__)
static uint32_t q3_watch_a(void);
#endif
static void q3_call_rec(gfn *fn, u8 *s, uint32_t va, u8 *g, unsigned d0, unsigned d1) {
    const uint32_t e = rd32(s + N_ESP);
    if (q3_nrec >= Q3_REC) q3_over |= 2;
#if !defined(__arm__)
    { static int dbgc = -1, shown; if (dbgc < 0) { const char *e = getenv("SA2V_QW3_DBG"); dbgc = e ? atoi(e) : 0; } if (dbgc >= 2 && shown++ < 300) printf("QW3 REC %u va %06x esp %08x eax %08x edx %08x ecx %08x\n", q3_nrec, va, e, rd32(s + N_EAX), rd32(s + N_EDX), rd32(s + N_ECX)); }
#endif
    q3_rec_t *R = q3_nrec < Q3_REC ? &q3_rec[q3_nrec] : NULL;
    memcpy(q3_spre, s, Q3_SB);
    for (unsigned w = 0; w < Q3_NW; w++) memcpy(q3_wpre[w], g + q3_wl[w], q3_wn[w]);
    if (!(e - q3_wlo < (uint32_t)Q3_SW)) q3_over |= 4;
    u8 a16_[16]; memcpy(a16_, g + e + 4, 16);   /* the argument bytes BEFORE the call (a callee may use its argument slots as scratch: 0x4926D0 does) */
    for (unsigned i = 0; i < q3_nlog; i++) memcpy(q3_cpre[i], g + q3_la[i], q3_ln[i]);
#if !defined(__arm__)
    if (q3_full_on() && q3_nrec < Q3_REC) memcpy(q3_fp, g + 0x10000, (size_t)SA2V_WINDOW_HI - 0x10000);
#endif
    fn(s, va, g);
#if !defined(__arm__)
    if (q3_full_on() && q3_nrec < Q3_REC) q3_full_diff(g, q3_nrec);
    if (q3_watch_a()) { printf("QW3 WATCH after-callee %06x: %08x eax %08x\n", va, rd32(g + q3_watch_a()), rd32(s + N_EAX)); }
#endif
    if (!R) return;
    /* (qw3) a callee that overwrote bytes the function had stored itself (a work struct it fills, a cursor it advances): the rollback restored the old
     * bytes there and the translated copy's own stores are made again, so the callee's later write must be replayed too, as (address, length, bytes) */
    R->cruns = q3_pp; R->cnr = 0;
    for (unsigned i = 0; i < q3_nlog; i++)
        if (memcmp(q3_cpre[i], g + q3_la[i], q3_ln[i])) {
            if (q3_pp + 8 + q3_ln[i] > Q3_POOL) { q3_over |= 1; break; }
            const uint32_t o = q3_la[i], l = q3_ln[i]; memcpy(q3_pool + q3_pp, &o, 4); memcpy(q3_pool + q3_pp + 4, &l, 4); memcpy(q3_pool + q3_pp + 8, g + o, l); q3_pp += 8 + l; R->cnr++;
        }
    R->va = va; R->esp = e; R->d0 = d0; R->d1 = d1;
    for (unsigned w = 0; w < Q3_NW; w++) R->wh[w] = q3_hash(q3_wpre[w], q3_wn[w]);
    for (unsigned i = 0; i < 9; i++) R->pre[i] = rd32(q3_spre + q3_regs[i]);
    memcpy(&R->pre[8], q3_spre + N_CW, 2); { uint16_t sw; memcpy(&sw, q3_spre + N_SW, 2); R->pre[8] = (R->pre[8] & 0xFFFFu) | (uint32_t)sw << 16; }
    for (unsigned i = 0; i < d0 && i < 2; i++) memcpy(R->st[i], q3_spre + q3_slot(q3_spre, d0, i), 8);
    memcpy(R->args, a16_, 16);
    R->sruns = q3_runs(q3_spre, s, Q3_SB, 0, &R->snr);
    for (unsigned i = 0; i < 8; i++) R->post[i] = rd32(s + q3_regs[i]);
    memcpy(&R->cw1, s + N_CW, 2); memcpy(&R->sw1, s + N_SW, 2);
    for (unsigned i = 0; i < d1 && i < 2; i++) memcpy(R->st1[i], s + q3_slot(s, d1, i), 8);
    for (unsigned w = 0; w < Q3_NW; w++) R->wruns[w] = q3_runs(q3_wpre[w], g + q3_wl[w], q3_wn[w], 1, &R->wnr[w]);
    q3_nrec++;
}
/* phase 2: the translated copy's call leaving the set (huc_X): checked against the record, its effect applied */
static void *q3_replay(void *state, uint32_t va, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if ((q3_phase != 2 && q3_phase != 3) || q3_rp >= q3_nrec) {
#if !defined(__arm__)
        if (getenv("SA2V_QW3_DBG")) { static int shown2; if (shown2++ < 40) printf("QW3 DESYNC extra call va %06x phase %d rp %u nrec %u\n", va, q3_phase, q3_rp, q3_nrec); }
#endif
        q3_desync++; q3_phase = 3; return memory; }
#if !defined(__arm__)
    { static int dbgc2 = -1, shown2; if (dbgc2 < 0) { const char *e = getenv("SA2V_QW3_DBG"); dbgc2 = e ? atoi(e) : 0; } if (dbgc2 >= 2 && shown2++ < 300) printf("QW3 REP %u va %06x esp %08x eax %08x edx %08x ecx %08x\n", q3_rp, va, rd32(s + N_ESP), rd32(s + N_EAX), rd32(s + N_EDX), rd32(s + N_ECX)); }
#endif
    q3_rec_t *R = &q3_rec[q3_rp++];
    const uint32_t e = rd32(s + N_ESP);
    int bad = R->va != va || e != R->esp;
    for (unsigned i = 0; i < 8; i++) bad |= rd32(s + q3_regs[i]) != R->pre[i];
    { uint16_t cw, sw; memcpy(&cw, s + N_CW, 2); memcpy(&sw, s + N_SW, 2); bad |= cw != (R->pre[8] & 0xFFFFu) || (sw & 0x3800u) != ((R->pre[8] >> 16) & 0x3800u); }
    for (unsigned i = 0; i < R->d0 && i < 2; i++) bad |= memcmp(s + q3_slot(s, R->d0, i), R->st[i], 8) != 0;
    bad |= memcmp(g + e + 4, R->args, 16) != 0;
    for (unsigned w = 0; w < Q3_NW; w++) bad |= q3_hash(g + q3_wl[w], q3_wn[w]) != R->wh[w];
#if !defined(__arm__)
    if (bad && getenv("SA2V_QW3_DBG")) { static int shown; if (shown++ < 40) { unsigned r_ = 0; for (unsigned i = 0; i < 8; i++) r_ |= (rd32(s + q3_regs[i]) != R->pre[i]) << i;
        printf("QW3 DESYNC call %u of %u: rec va %06x got %06x esp %08x/%08x regs-diff 0x%x args %d wins", q3_rp - 1, q3_nrec, R->va, va, R->esp, e, r_, memcmp(g + e + 4, R->args, 16) != 0);
        for (unsigned w = 0; w < Q3_NW; w++) printf(" %d", q3_hash(g + q3_wl[w], q3_wn[w]) != R->wh[w]);
        printf(" | regs rec"); for (unsigned i = 0; i < 8; i++) printf(" %08x", R->pre[i]); printf(" got"); for (unsigned i = 0; i < 8; i++) printf(" %08x", rd32(s + q3_regs[i])); printf(" | args rec"); for (unsigned i = 0; i < 16; i += 4) printf(" %08x", rd32(R->args + i)); printf(" got"); for (unsigned i = 0; i < 16; i += 4) printf(" %08x", rd32(g + e + 4 + i)); printf("\n"); } }
#endif
    if (bad) { q3_desync++; q3_phase = 3; }   /* (the recorded effect is still applied: the copy runs on as far as it can) */
    q3_apply(s, R->sruns, R->snr, 0, Q3_SB);
#if !defined(__arm__)
    if (q3_full_on()) q3_full_apply(g, q3_rp - 1);
#endif
    /* the outputs, also where the callee left a byte as the native's state already had it */
    for (unsigned i = 0; i < 8; i++) wr32(s + q3_regs[i], R->post[i]);
    memcpy(s + N_CW, &R->cw1, 2); memcpy(s + N_SW, &R->sw1, 2);
    for (unsigned i = 0; i < R->d1 && i < 2; i++) memcpy(s + q3_slot(s, R->d1, i), R->st1[i], 8);
    for (unsigned w = 0; w < Q3_NW; w++) if (R->wnr[w]) q3_apply(g + q3_wl[w], R->wruns[w], R->wnr[w], 1, q3_wn[w]);
    if (R->cnr) q3_apply(g, R->cruns, R->cnr, 1, 0xFFFFFFFFu);   /* (qw3) the callee's later writes over the function's own stores */
    return memory;
}
/* host only (SA2V_QW3_PAGES=1): phase 2 runs with the guest memory read-only; the first write to a page saves its content and
 * opens it; afterwards every changed byte outside the native's stores and the stack window is a store the native did not make */
#if !defined(__arm__)
#include <signal.h>
#include <sys/mman.h>
#include <pthread.h>
#include <unistd.h>
#include "sa2v_rt.h"
enum { Q3_PG = 4096, Q3_MAXPG = 512, Q3_GLO = 0x10000 };   /* [Q3_GLO, SA2V_WINDOW_HI): the harness's RW guest window */
#define Q3_GHI ((uint32_t)SA2V_WINDOW_HI)
static u8 *q3_g; static int q3_pages = -1, q3_pgon; static unsigned q3_npg; static uint32_t q3_pga[Q3_MAXPG];
static u8 q3_pgc[Q3_MAXPG][Q3_PG], q3_pgf[Q3_MAXPG]; static pthread_t q3_main; static uint32_t q3_foreign; static uint32_t q3_extra, q3_extra_first = 0xFFFFFFFFu; static struct sigaction q3_old_bus, q3_old_segv;
static void q3_fault(int sig, siginfo_t *si, void *uc) {
    u8 *a = (u8 *)si->si_addr;
    if (q3_pgon && a >= q3_g + Q3_GLO && a < q3_g + Q3_GHI && q3_npg < Q3_MAXPG) {
        const uint32_t pa = (uint32_t)((a - q3_g) & ~(uintptr_t)(Q3_PG - 1));
        memcpy(q3_pgc[q3_npg], q3_g + pa, Q3_PG); q3_pgf[q3_npg] = !pthread_equal(pthread_self(), q3_main); q3_pga[q3_npg++] = pa;
        mprotect(q3_g + pa, Q3_PG, PROT_READ | PROT_WRITE); return;
    }
    struct sigaction *o = sig == SIGBUS ? &q3_old_bus : &q3_old_segv;   /* not ours: the harness's handler */
    if (o->sa_flags & SA_SIGINFO) o->sa_sigaction(sig, si, uc); else { sigaction(sig, o, NULL); }
}
static void q3_pg_begin(u8 *g) {
    if (q3_pages < 0) {
        const char *e = getenv("SA2V_QW3_PAGES"); q3_pages = e && atoi(e);
        if (q3_pages) { struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = q3_fault; sa.sa_flags = SA_SIGINFO;
            sigaction(SIGBUS, &sa, &q3_old_bus); sigaction(SIGSEGV, &sa, &q3_old_segv); }
    }
    if (!q3_pages) return;
    q3_g = g; q3_npg = 0; q3_main = pthread_self(); q3_pgon = 1; mprotect(g + Q3_GLO, Q3_GHI - Q3_GLO, PROT_READ);
}
static int q3_logged(uint32_t a) { for (unsigned i = 0; i < q3_nlog; i++) if (a - q3_la[i] < q3_ln[i]) return 1; return 0; }
static unsigned q3_pg_end(u8 *g) {
    if (!q3_pages) return 0;
    q3_pgon = 0; mprotect(g + Q3_GLO, Q3_GHI - Q3_GLO, PROT_READ | PROT_WRITE);
    unsigned bad = 0;
    if (q3_npg >= Q3_MAXPG) q3_over |= 8;
    for (unsigned k = 0; k < q3_npg; k++)
        if (q3_pgf[k]) q3_foreign++;   /* first written by another thread (the host's job / audio threads): not compared */
        else for (unsigned b = 0; b < Q3_PG; b++) {
            const uint32_t a = q3_pga[k] + b;
            if (g[a] == q3_pgc[k][b] || q3_inwin(a) || q3_logged(a)) continue;
            bad = 1; q3_extra++; if (q3_extra_first == 0xFFFFFFFFu) q3_extra_first = a;
        }
    return bad;
}
#else
static void q3_pg_begin(u8 *g) { (void)g; }
static unsigned q3_pg_end(u8 *g) { (void)g; return 0; }
#endif
static uint32_t q3_dbg_a, q3_dbg_n, q3_dbg_t; static int q3_dbg_on = -1;
#if !defined(__arm__)
/* host debug only (qw3=0x40000000): full-memory lockstep of one entry: the translated function (real callees) on a copy of the guest
 * window, then the native on the original; the first differences are printed (HULOCK), the native's result is kept */
static void *q3_lock(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *tsx) {
    static u8 *A, *B, sa[Q3_SB], sb[Q3_SB]; static int busy, n, nbad, lim = -1; const uint32_t lo = 0x10000, hi = Q3_GHI;
    if (lim < 0) { const char *e = getenv("SA2V_QW3_LOCKN"); lim = e ? atoi(e) : 40; }
    if (busy || n >= lim) return nat(s, pc, g);
    busy = 1; n++;
    if (!A) { A = malloc(hi - lo); B = malloc(hi - lo); }
    memcpy(A, g + lo, hi - lo); memcpy(sa, s, Q3_SB);
    tsx(s, pc, g);
    memcpy(B, g + lo, hi - lo); memcpy(sb, s, Q3_SB);
    for (uint32_t k = 0; k < hi - lo; k += 8) if (memcmp(A + k, g + lo + k, 8)) memcpy(g + lo + k, A + k, 8);   /* revert only what the translated run changed (other threads' bytes stay) */
    memcpy(s, sa, Q3_SB);
    nat(s, pc, g);
    unsigned c = 0, rb = 0;
    for (unsigned i = 0; i < 8; i++) if (rd32(s + q3_regs[i]) != rd32(sb + q3_regs[i])) { rb++; if (nbad < 12) printf("HULOCK %06x #%d reg %u nat %08x tsx %08x\n", pc, n, i, rd32(s + q3_regs[i]), rd32(sb + q3_regs[i])); }
    { uint16_t cn, ct, wn, wt; memcpy(&cn, s + N_CW, 2); memcpy(&ct, sb + N_CW, 2); memcpy(&wn, s + N_SW, 2); memcpy(&wt, sb + N_SW, 2); if (cn != ct || wn != wt) { rb++; if (nbad < 12) printf("HULOCK %06x #%d cw/sw nat %04x/%04x tsx %04x/%04x\n", pc, n, cn, wn, ct, wt); } }
    if (memcmp(g + lo, B, hi - lo)) for (uint32_t k = 0; k < hi - lo; k += 4) if (memcmp(g + lo + k, B + k, 4)) { if (c++ < 6 && nbad < 12) printf("HULOCK %06x #%d mem %08x nat %08x tsx %08x (entry esp %08x)\n", pc, n, lo + k, rd32(g + lo + k), rd32(B + k), rd32(sa + N_ESP)); }
    if (c || rb) nbad++;
    if (n == lim || n % 100 == 0) printf("HULOCK summary %06x: %d lockstep entries, %d differ (mem words in last diff %u, regs %u)\n", pc, n, nbad, c, rb);
    fflush(stdout); busy = 0; return g;
}
#endif
#if !defined(__arm__)
static uint32_t q3_watch_a(void) { static int init; static uint32_t a; if (!init) { const char *e = getenv("SA2V_QW3_WATCH"); a = e ? (uint32_t)strtoul(e, NULL, 16) : 0; init = 1; } return a; }
#define Q3_WATCH(g, tag) do { if (q3_watch_a()) { printf("QW3 WATCH %s %08x = %08x\n", tag, q3_watch_a(), rd32((g) + q3_watch_a())); fflush(stdout); } } while (0)
#else
#define Q3_WATCH(g, tag) ((void)0)
#endif
static void *q3_verify(u8 *s, uint32_t pc, u8 *g, gfn *vnat, gfn *nat, gfn *tcopy, const unsigned fi, const unsigned dout) {
    static u8 sv[Q3_SB], sn[Q3_SB];
    static volatile int busy;
    /* try-lock: a nested entry (reached from a real callee in phase 1: part of that callee's effect) or another guest thread's entry runs the native only */
    if (!__sync_bool_compare_and_swap(&busy, 0, 1)) { q3_nested++; return nat(s, pc, g); }
    const uint32_t e = rd32(s + N_ESP); q3_wlo = e - Q3_SLO;
    q3_wl[0] = q3_wlo; q3_wn[0] = Q3_SW; { const uint32_t mt_ = rd32(g + Q3_MTOP); const int ok_ = mt_ >= Q3_MLO + 0x1000u; q3_wl[1] = ok_ ? mt_ - Q3_MLO : 0; q3_wn[1] = ok_ ? Q3_MW : 0; }   /* (qw3: the matrix stack does not exist yet in early boot code, 0x7AB448 runs there) */
    q3_wl[2] = Q3_MTOP; q3_wn[2] = 4;   /* the top pointer itself: the matrix natives' hidden input */
    memcpy(sv, s, Q3_SB);
    for (unsigned w = 0; w < Q3_NW; w++) memcpy(q3_w0[w], g + q3_wl[w], q3_wn[w]);
    q3_nlog = 0; q3_lover = 0; q3_nrec = 0; q3_rp = 0; q3_pp = 0; q3_phase = 1;
#if !defined(__arm__)
    if (q3_full_on()) { q3_full_alloc(); memcpy(q3_fs0, g + 0x10000, (size_t)SA2V_WINDOW_HI - 0x10000); }
#endif
    Q3_WATCH(g, "pre"); vnat(s, pc, g); Q3_WATCH(g, "post-native");
#if !defined(__arm__)
    if (q3_watch_a()) for (unsigned i = 0; i < q3_nlog; i++) if (q3_la[i] <= q3_watch_a() && q3_watch_a() < q3_la[i] + q3_ln[i]) printf("QW3 WATCH log %u of %u addr %08x n %u old %08x by %06x\n", i, q3_nlog, q3_la[i], q3_ln[i], rd32(q3_lold[i]), q3_lfn[i]);
#endif
    q3_phase = 0;
#if !defined(__arm__)
    for (unsigned i = 0; i < q3_nlog; i++) if (q3_la[i] > 0xF0000000u) { printf("Q3BADLOG entry %u of %u addr %08x n %u by %06x\n", i, q3_nlog, q3_la[i], q3_ln[i], q3_lfn[i]); fflush(stdout); }
#endif
    memcpy(sn, s, Q3_SB); for (unsigned w = 0; w < Q3_NW; w++) memcpy(q3_w1[w], g + q3_wl[w], q3_wn[w]);
    for (unsigned i = 0; i < q3_nlog; i++) memcpy(q3_lnew[i], g + q3_la[i], q3_ln[i]);
    for (unsigned i = q3_nlog; i-- > 0;) memcpy(g + q3_la[i], q3_lold[i], q3_ln[i]);
    memcpy(s, sv, Q3_SB); for (unsigned w = 0; w < Q3_NW; w++) memcpy(g + q3_wl[w], q3_w0[w], q3_wn[w]);
#if !defined(__arm__)
    if (q3_full_on()) { memcpy(q3_fs1, g + 0x10000, (size_t)SA2V_WINDOW_HI - 0x10000); memcpy(g + 0x10000, q3_fs0, (size_t)SA2V_WINDOW_HI - 0x10000); }
#endif
    Q3_WATCH(g, "rolled-back"); q3_pg_begin(g);
    q3_phase = 2;
    tcopy(s, pc, g);
    const int dsy = q3_phase == 3 || q3_rp != q3_nrec;
    q3_phase = 0;
    unsigned bad = q3_pg_end(g) ? 1u << 15 : 0;
#if !defined(__arm__)
    if (q3_full_on()) { const size_t n = (size_t)SA2V_WINDOW_HI - 0x10000; size_t nd = 0, first = 0; for (size_t k = 0; k < n; k++) if (g[0x10000 + k] != q3_fs1[k]) { if (!nd++) first = k; }
        if (nd) { bad |= 1u << 14; if (getenv("SA2V_QW3_DBG")) printf("QW3 FULL diff %zu bytes, first %08zx: tsx %02x nat %02x\n", nd, first + 0x10000, g[0x10000 + first], q3_fs1[first]); } }
#endif
    const struct { unsigned off, len; } F[] = {
        {N_EAX, 4}, {N_ECX, 4}, {N_EDX, 4}, {N_EBX, 4}, {N_EBP, 4}, {N_ESI, 4}, {N_EDI, 4}, {N_ESP, 4},
        {N_CW, 2}, {N_SW, 2}, {N_SWF + 3, 1}, {N_SWF + 9, 11}};   /* x87 flag bytes: C1 + the exception flags (as golemcoll) */
#define Q3_BAD(bit, a, b, n) do { if (memcmp((a), (b), (n))) { bad |= 1u << (bit); \
        if (q3_first == 0xFFFFFFFFu) { unsigned k_ = 0; while (k_ < (unsigned)(n) && ((const u8 *)(a))[k_] == ((const u8 *)(b))[k_]) k_++; \
            q3_first = (bit); q3_first_off = k_; } } } while (0)
    for (unsigned i = 0; i < sizeof F / sizeof F[0]; i++) Q3_BAD(i, s + F[i].off, sn + F[i].off, F[i].len);
    if (dout) { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); for (unsigned i = 0; i < dout; i++) { const unsigned o = N_ST0 + N_STS * ((((unsigned)sw_ >> 11) + i) & 7u); Q3_BAD(18 + i, s + o, sn + o, 8); } }   /* the returned x87 values */
    Q3_BAD(12, g + q3_wl[0], q3_w1[0], q3_wn[0]);
    Q3_BAD(16, g + q3_wl[1], q3_w1[1], q3_wn[1]);
    Q3_BAD(17, g + q3_wl[2], q3_w1[2], q3_wn[2]);
#if !defined(__arm__)
    if (q3_dbg_on < 0) q3_dbg_on = getenv("SA2V_QW3_DBG") != NULL;
    for (unsigned w = 0; q3_dbg_on && w < Q3_NW; w++) if (memcmp(g + q3_wl[w], q3_w1[w], q3_wn[w])) { unsigned k = 0, c = 0; for (; k < q3_wn[w]; k++) if (g[q3_wl[w] + k] != q3_w1[w][k] && c++ < 6)
        printf("HUDBG win %u %08x: tsx %02x nat %02x\n", w, q3_wl[w] + k, g[q3_wl[w] + k], q3_w1[w][k]); }
#endif
    for (unsigned i = 0; i < q3_nlog; i++) {   /* a byte the native stored: its final value (a later store of the same bytes wins) */
        int last = 1; for (unsigned j = i + 1; j < q3_nlog && last; j++) if (q3_la[j] == q3_la[i] && q3_ln[j] == q3_ln[i]) last = 0;
        if (last && !q3_inwin(q3_la[i])) { Q3_BAD(13, g + q3_la[i], q3_lnew[i], q3_ln[i]);
#if !defined(__arm__)
            if (q3_dbg_on && memcmp(g + q3_la[i], q3_lnew[i], q3_ln[i])) { uint32_t a_ = 0, b_ = 0; memcpy(&a_, g + q3_la[i], q3_ln[i] > 4 ? 4 : q3_ln[i]); memcpy(&b_, q3_lnew[i], q3_ln[i] > 4 ? 4 : q3_ln[i]);
                printf("HUDBG mem %08x n %u (store %u of %u by %06x): tsx %08x nat %08x old %08x\n", q3_la[i], q3_ln[i], i, q3_nlog, q3_lfn[i], a_, b_, *(uint32_t *)q3_lold[i]); }
#endif
        }
    }
#undef Q3_BAD
    if (dsy) bad |= 1u << 14;
    q3_ver++; q3_mfield |= bad; q3_mism += bad != 0; q3_over |= q3_lover ? 16 : 0;
    q3_fver[fi]++; q3_fmism[fi] += bad != 0; q3_fmask[fi] |= bad; q3_fdesync[fi] += dsy;
#if !defined(__arm__)
    static int shown;
    if (bad && shown++ < 8) { printf("QW3 VERIFY FAIL fn %06x fields 0x%x eax %08x/%08x log %u rec %u/%u\n", pc, bad, rd32(s + N_EAX), rd32(sn + N_EAX), q3_nlog, q3_rp, q3_nrec); fflush(stdout); }
#endif
    __sync_lock_release(&busy);
    return g;
}
/* the verify bodies' CALL: no direct paths; the state written with swr32, the return address push logged; a call leaving
 * the set recorded (VCALL), a call inside it direct (VCALLN, of the logging native) */
#define VCALL_(fn, va, ret, d0, d1, how) do { \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        lwr32(g, g + (uint32_t)(esp - 4), (ret)); \
        swr32(s + N_EAX, eax); swr32(s + N_ECX, ecx); swr32(s + N_EDX, edx); swr32(s + N_EBX, ebx); \
        swr32(s + N_EBP, ebp); swr32(s + N_ESI, esi); swr32(s + N_EDI, edi); swr32(s + N_ESP, esp - 4); \
        how; MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; rc_host = cw_ & 0xC00u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
#define VCALL(fn, va, ret, d0, d1) VCALL_(fn, va, ret, d0, d1, q3_call_rec(fn, s, (va), g, (d0), (d1)))
#define VCALLN(fn, va, ret, d0, d1) VCALL_(fn, va, ret, d0, d1, fn(s, (va), g))
#define VX86C_EPILOGUE \
    swr32(s + N_EAX, eax); swr32(s + N_ECX, ecx); swr32(s + N_EDX, edx); swr32(s + N_EBX, ebx); \
    swr32(s + N_EBP, ebp); swr32(s + N_ESI, esi); swr32(s + N_EDI, edi); swr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top_out << 11)); memcpy(s + N_SW, &sw_, 2); }

