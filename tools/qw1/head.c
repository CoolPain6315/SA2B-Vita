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
int qv_mut;   /* host only: SA2V_QW1_MUT=1 flips the lowest bit of every float store of the natives, 2 flips bit 0 of every dword store at an address = 8 mod 16 (mutation checks of the verify compare) */
#define QV_MUT1 ((uint32_t)(qv_mut == 1))
#define QV_MUT2(p) ((uint32_t)(qv_mut == 2 && ((uintptr_t)(p) & 15u) == 8u))
#else
#define QV_MUT1 0u
#define QV_MUT2(p) 0u
#endif
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v ^ QV_MUT2(p); }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
/* a float store from the x87: a register never holds a signalling NaN (FLD quiets it), so a stored NaN is quiet even
 * when the compiler folds a load-store copy (float)(double)f into a plain move */
static inline void stf(u8 *p, float v) {
    uint32_t u; memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(p, u ^ QV_MUT1);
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

#include <stdlib.h>
#include <stdio.h>
__QW1_KEYS__
/* ---- verify (qw1 verify) ---- */
enum { QV_SB = 4096, QV_SLO = 0x4000, QV_SHI = 0x40, QV_SW = QV_SLO + QV_SHI, QV_MLO = 0x60, QV_MW = 0x660, QV_LOG = 4096,
       QV_REC = 512, QV_POOL = 1 << 17, QV_NW = 3 };   /* (host maxima seen: 240 stores, 53 calls per entry) */
/* the verify copies qwt_* poll this in place of sa2v_preempt_flag (renamed in the copies: tools/hunter/build_tree.sh, CMake):
 * always 0, so phase 2 never yields the guest baton, as the native in phase 1 does not (another guest thread's stores
 * would land between the two runs) */
volatile uint8_t qv_nopreempt_flag;
#define QV_MTOP 0x1A557FCu   /* the matrix-stack top pointer (the matrix natives push / pop 30h-byte matrices there) */
static uint32_t qv_la[QV_LOG]; static uint8_t qv_ln[QV_LOG], qv_lold[QV_LOG][8], qv_lnew[QV_LOG][8];
static unsigned qv_nlog; static int qv_lover; static uint32_t qv_lfn[QV_LOG];
/* a recorded call leaving the set: callee, x87 in / out counts, the state block before it (the compared inputs), the
 * bytes of the state block and of the guest stack window it changed, its own frame below its ESP included (runs in qv_pool:
 * u16 offset, u16 length, bytes for the state; u32 offset from the window base, u32 length, bytes for the stack) */
typedef struct { uint32_t va, esp, d0, d1, sruns, snr, wruns[QV_NW], wnr[QV_NW]; uint8_t args[16]; uint32_t pre[9], post[8], wh[QV_NW]; uint16_t cw1, sw1; uint8_t st[2][8], st1[2][8]; } qv_rec_t;
static qv_rec_t qv_rec[QV_REC]; static unsigned qv_nrec, qv_rp, qv_pp; static int qv_phase;   /* 1 record, 2 replay */
static uint8_t qv_pool[QV_POOL], qv_spre[QV_SB], qv_wpre[QV_NW][QV_SW], qv_w0[QV_NW][QV_SW], qv_w1[QV_NW][QV_SW];
/* the windows a callee's changes are recorded / replayed in, restored before phase 2 and compared after it: 0 the guest
 * stack [entry ESP - 4000h, entry ESP + 40h), 1 the matrix stack [P - 60h, P + 600h) around the entry top P, 2 the top
 * pointer [0x1A557FC] */
static uint32_t qv_wlo, qv_wl[QV_NW], qv_wn[QV_NW];
static inline int qv_inwin(uint32_t a) { for (unsigned w = 0; w < QV_NW; w++) if (a - qv_wl[w] < qv_wn[w]) return 1; return 0; }
/* a callee's memory inputs in the windows: a hash of each window before the call, checked again at the replay (FNV-1a over
 * words; the windows are whole multiples of 4 bytes) */
static uint32_t qv_hash(const u8 *p, unsigned n) { uint32_t h = 2166136261u; for (unsigned i = 0; i < n; i += 4) { h ^= rd32(p + i); h *= 16777619u; } return h; }
static void qv_logst(u8 *g, u8 *p, unsigned n) {
    if (qv_phase != 1) return;
    if (qv_nlog >= QV_LOG) { qv_lover = 1; return; }
    qv_lfn[qv_nlog] = sa2v_cur_fn; qv_la[qv_nlog] = (uint32_t)(p - g); qv_ln[qv_nlog] = (uint8_t)n; memcpy(qv_lold[qv_nlog], p, n); qv_nlog++;
}
/* the verify bodies' guest stores (state writes use swr32) */
static inline void swr32(u8 *p, uint32_t v) { wr32(p, v); }
static inline void lwr32(u8 *g, u8 *p, uint32_t v) { qv_logst(g, p, 4); wr32(p, v); }
static inline void lwr16(u8 *g, u8 *p, uint32_t v) { qv_logst(g, p, 2); wr16(p, v); }
static inline void lstf(u8 *g, u8 *p, float v) { qv_logst(g, p, 4); stf(p, v); }
static inline void lstd(u8 *g, u8 *p, double v) { qv_logst(g, p, 8); std_(p, v); }
static const unsigned qv_regs[9] = { N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP, N_CW };
static unsigned qv_runs(const u8 *a, const u8 *b, unsigned n, int wide, unsigned *nr) {   /* changed-byte runs of b vs a into the pool */
    unsigned i = 0, start = qv_pp; *nr = 0;
    while (i < n) {
        if (a[i] == b[i]) { i++; continue; }
        unsigned j = i; while (j < n && a[j] != b[j]) j++;
        const unsigned h = wide ? 8u : 4u;
        if (qv_pp + h + (j - i) > QV_POOL) { qv_over |= 1; return start; }
        if (wide) { const uint32_t o = i, l = j - i; memcpy(qv_pool + qv_pp, &o, 4); memcpy(qv_pool + qv_pp + 4, &l, 4); }
        else { const uint16_t o = (uint16_t)i, l = (uint16_t)(j - i); memcpy(qv_pool + qv_pp, &o, 2); memcpy(qv_pool + qv_pp + 2, &l, 2); }
        memcpy(qv_pool + qv_pp + h, b + i, j - i); qv_pp += h + (j - i); (*nr)++; i = j;
    }
    return start;
}
static void qv_apply(u8 *dst, unsigned p, unsigned nr, int wide, unsigned lim) {
    for (unsigned k = 0; k < nr; k++) {
        uint32_t o, l;
        if (wide) { memcpy(&o, qv_pool + p, 4); memcpy(&l, qv_pool + p + 4, 4); p += 8; }
        else { uint16_t o2, l2; memcpy(&o2, qv_pool + p, 2); memcpy(&l2, qv_pool + p + 2, 2); o = o2; l = l2; p += 4; }
        if (o + l <= lim) memcpy(dst + o, qv_pool + p, l);
        p += l;
    }
}
static inline unsigned qv_slot(const u8 *s, unsigned d, unsigned i) {   /* the state offset of x87 value i of d at the call */
    uint16_t sw; memcpy(&sw, s + N_SW, 2); return N_ST0 + N_STS * ((((unsigned)sw >> 11) + i) & 7u); (void)d;
}
/* phase 1: a call leaving the set, made for real and recorded (the CALL macro has written the registers, the x87 inputs
 * and the return address; s + N_ESP = the ESP at the callee's entry) */
static void qv_call_rec(gfn *fn, u8 *s, uint32_t va, u8 *g, unsigned d0, unsigned d1) {
    const uint32_t e = rd32(s + N_ESP);
    if (qv_nrec >= QV_REC) qv_over |= 2;
#if !defined(__arm__)
    { static int dbgc = -1, shown; if (dbgc < 0) { const char *e = getenv("SA2V_QW1_DBG"); dbgc = e ? atoi(e) : 0; } if (dbgc >= 2 && shown++ < 300) printf("QW1 REC %u va %06x esp %08x eax %08x edx %08x ecx %08x\n", qv_nrec, va, e, rd32(s + N_EAX), rd32(s + N_EDX), rd32(s + N_ECX)); }
#endif
    qv_rec_t *R = qv_nrec < QV_REC ? &qv_rec[qv_nrec] : NULL;
    memcpy(qv_spre, s, QV_SB);
    for (unsigned w = 0; w < QV_NW; w++) memcpy(qv_wpre[w], g + qv_wl[w], qv_wn[w]);
    if (!(e - qv_wlo < (uint32_t)QV_SW)) qv_over |= 4;
    u8 a16_[16]; memcpy(a16_, g + e + 4, 16);   /* the argument bytes BEFORE the call (a callee may use its argument slots as scratch: 0x4926D0 does) */
    fn(s, va, g);
    if (!R) return;
    R->va = va; R->esp = e; R->d0 = d0; R->d1 = d1;
    for (unsigned w = 0; w < QV_NW; w++) R->wh[w] = qv_hash(qv_wpre[w], qv_wn[w]);
    for (unsigned i = 0; i < 9; i++) R->pre[i] = rd32(qv_spre + qv_regs[i]);
    memcpy(&R->pre[8], qv_spre + N_CW, 2); { uint16_t sw; memcpy(&sw, qv_spre + N_SW, 2); R->pre[8] = (R->pre[8] & 0xFFFFu) | (uint32_t)sw << 16; }
    for (unsigned i = 0; i < d0 && i < 2; i++) memcpy(R->st[i], qv_spre + qv_slot(qv_spre, d0, i), 8);
    memcpy(R->args, a16_, 16);
    R->sruns = qv_runs(qv_spre, s, QV_SB, 0, &R->snr);
    for (unsigned i = 0; i < 8; i++) R->post[i] = rd32(s + qv_regs[i]);
    memcpy(&R->cw1, s + N_CW, 2); memcpy(&R->sw1, s + N_SW, 2);
    for (unsigned i = 0; i < d1 && i < 2; i++) memcpy(R->st1[i], s + qv_slot(s, d1, i), 8);
    for (unsigned w = 0; w < QV_NW; w++) R->wruns[w] = qv_runs(qv_wpre[w], g + qv_wl[w], qv_wn[w], 1, &R->wnr[w]);
    qv_nrec++;
}
/* phase 2: the translated copy's call leaving the set (huc_X): checked against the record, its effect applied */
static void *qv_replay(void *state, uint32_t va, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if ((qv_phase != 2 && qv_phase != 3) || qv_rp >= qv_nrec) {
#if !defined(__arm__)
        if (getenv("SA2V_QW1_DBG")) { static int shown2; if (shown2++ < 40) printf("QW1 DESYNC extra call va %06x phase %d rp %u nrec %u\n", va, qv_phase, qv_rp, qv_nrec); }
#endif
        qv_desync++; qv_phase = 3; return memory; }
#if !defined(__arm__)
    { static int dbgc2 = -1, shown2; if (dbgc2 < 0) { const char *e = getenv("SA2V_QW1_DBG"); dbgc2 = e ? atoi(e) : 0; } if (dbgc2 >= 2 && shown2++ < 300) printf("QW1 REP %u va %06x esp %08x eax %08x edx %08x ecx %08x\n", qv_rp, va, rd32(s + N_ESP), rd32(s + N_EAX), rd32(s + N_EDX), rd32(s + N_ECX)); }
#endif
    qv_rec_t *R = &qv_rec[qv_rp++];
    const uint32_t e = rd32(s + N_ESP);
    int bad = R->va != va || e != R->esp;
    for (unsigned i = 0; i < 8; i++) bad |= rd32(s + qv_regs[i]) != R->pre[i];
    { uint16_t cw, sw; memcpy(&cw, s + N_CW, 2); memcpy(&sw, s + N_SW, 2); bad |= cw != (R->pre[8] & 0xFFFFu) || (sw & 0x3800u) != ((R->pre[8] >> 16) & 0x3800u); }
    for (unsigned i = 0; i < R->d0 && i < 2; i++) bad |= memcmp(s + qv_slot(s, R->d0, i), R->st[i], 8) != 0;
    bad |= memcmp(g + e + 4, R->args, 16) != 0;
    for (unsigned w = 0; w < QV_NW; w++) bad |= qv_hash(g + qv_wl[w], qv_wn[w]) != R->wh[w];
#if !defined(__arm__)
    if (bad && getenv("SA2V_QW1_DBG")) { static int shown; if (shown++ < 40) { unsigned r_ = 0; for (unsigned i = 0; i < 8; i++) r_ |= (rd32(s + qv_regs[i]) != R->pre[i]) << i;
        printf("QW1 DESYNC call %u of %u: rec va %06x got %06x esp %08x/%08x regs-diff 0x%x args %d wins", qv_rp - 1, qv_nrec, R->va, va, R->esp, e, r_, memcmp(g + e + 4, R->args, 16) != 0);
        for (unsigned w = 0; w < QV_NW; w++) printf(" %d", qv_hash(g + qv_wl[w], qv_wn[w]) != R->wh[w]);
        printf(" | args rec"); for (unsigned i = 0; i < 16; i += 4) printf(" %08x", rd32(R->args + i)); printf(" got"); for (unsigned i = 0; i < 16; i += 4) printf(" %08x", rd32(g + e + 4 + i)); printf("\n"); } }
#endif
    if (bad) { qv_desync++; qv_phase = 3; }   /* (the recorded effect is still applied: the copy runs on as far as it can) */
    qv_apply(s, R->sruns, R->snr, 0, QV_SB);
    /* the outputs, also where the callee left a byte as the native's state already had it */
    for (unsigned i = 0; i < 8; i++) wr32(s + qv_regs[i], R->post[i]);
    memcpy(s + N_CW, &R->cw1, 2); memcpy(s + N_SW, &R->sw1, 2);
    for (unsigned i = 0; i < R->d1 && i < 2; i++) memcpy(s + qv_slot(s, R->d1, i), R->st1[i], 8);
    for (unsigned w = 0; w < QV_NW; w++) if (R->wnr[w]) qv_apply(g + qv_wl[w], R->wruns[w], R->wnr[w], 1, qv_wn[w]);
    return memory;
}
/* host only (SA2V_QW1_PAGES=1): phase 2 runs with the guest memory read-only; the first write to a page saves its content and
 * opens it; afterwards every changed byte outside the native's stores and the stack window is a store the native did not make */
#if !defined(__arm__)
#include <signal.h>
#include <sys/mman.h>
#include <pthread.h>
#include <unistd.h>
#include "sa2v_rt.h"
enum { QV_PG = 4096, QV_MAXPG = 512, QV_GLO = 0x10000 };   /* [QV_GLO, SA2V_WINDOW_HI): the harness's RW guest window */
#define QV_GHI ((uint32_t)SA2V_WINDOW_HI)
static u8 *qv_g; static int qv_pages = -1, qv_pgon; static unsigned qv_npg; static uint32_t qv_pga[QV_MAXPG];
static u8 qv_pgc[QV_MAXPG][QV_PG], qv_pgf[QV_MAXPG]; static pthread_t qv_main; static uint32_t qv_foreign; static uint32_t qv_extra, qv_extra_first = 0xFFFFFFFFu; static struct sigaction qv_old_bus, qv_old_segv;
static void qv_fault(int sig, siginfo_t *si, void *uc) {
    u8 *a = (u8 *)si->si_addr;
    if (qv_pgon && a >= qv_g + QV_GLO && a < qv_g + QV_GHI && qv_npg < QV_MAXPG) {
        const uint32_t pa = (uint32_t)((a - qv_g) & ~(uintptr_t)(QV_PG - 1));
        memcpy(qv_pgc[qv_npg], qv_g + pa, QV_PG); qv_pgf[qv_npg] = !pthread_equal(pthread_self(), qv_main); qv_pga[qv_npg++] = pa;
        mprotect(qv_g + pa, QV_PG, PROT_READ | PROT_WRITE); return;
    }
    struct sigaction *o = sig == SIGBUS ? &qv_old_bus : &qv_old_segv;   /* not ours: the harness's handler */
    if (o->sa_flags & SA_SIGINFO) o->sa_sigaction(sig, si, uc); else { sigaction(sig, o, NULL); }
}
static void qv_pg_begin(u8 *g) {
    if (qv_pages < 0) {
        const char *e = getenv("SA2V_QW1_PAGES"); qv_pages = e && atoi(e);
        if (qv_pages) { struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = qv_fault; sa.sa_flags = SA_SIGINFO;
            sigaction(SIGBUS, &sa, &qv_old_bus); sigaction(SIGSEGV, &sa, &qv_old_segv); }
    }
    if (!qv_pages) return;
    qv_g = g; qv_npg = 0; qv_main = pthread_self(); qv_pgon = 1; mprotect(g + QV_GLO, QV_GHI - QV_GLO, PROT_READ);
}
static int qv_logged(uint32_t a) { for (unsigned i = 0; i < qv_nlog; i++) if (a - qv_la[i] < qv_ln[i]) return 1; return 0; }
static unsigned qv_pg_end(u8 *g) {
    if (!qv_pages) return 0;
    qv_pgon = 0; mprotect(g + QV_GLO, QV_GHI - QV_GLO, PROT_READ | PROT_WRITE);
    unsigned bad = 0;
    if (qv_npg >= QV_MAXPG) qv_over |= 8;
    for (unsigned k = 0; k < qv_npg; k++)
        if (qv_pgf[k]) qv_foreign++;   /* first written by another thread (the host's job / audio threads): not compared */
        else for (unsigned b = 0; b < QV_PG; b++) {
            const uint32_t a = qv_pga[k] + b;
            if (g[a] == qv_pgc[k][b] || qv_inwin(a) || qv_logged(a)) continue;
            bad = 1; qv_extra++; if (qv_extra_first == 0xFFFFFFFFu) qv_extra_first = a;
        }
    return bad;
}
#else
static void qv_pg_begin(u8 *g) { (void)g; }
static unsigned qv_pg_end(u8 *g) { (void)g; return 0; }
#endif
static uint32_t qv_dbg_a, qv_dbg_n, qv_dbg_t; static int qv_dbg_on = -1;
#if !defined(__arm__)
/* host debug only (qw1=0x40000000): full-memory lockstep of one entry: the translated function (real callees) on a copy of the guest
 * window, then the native on the original; the first differences are printed (HULOCK), the native's result is kept */
static void *qv_lock(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *tsx) {
    static u8 *A, *B, sa[QV_SB], sb[QV_SB]; static int busy, n; const uint32_t lo = 0x10000, hi = QV_GHI;
    if (busy || n >= 40) return nat(s, pc, g);
    busy = 1; n++;
    if (!A) { A = malloc(hi - lo); B = malloc(hi - lo); }
    memcpy(A, g + lo, hi - lo); memcpy(sa, s, QV_SB);
    tsx(s, pc, g);
    memcpy(B, g + lo, hi - lo); memcpy(sb, s, QV_SB);
    memcpy(g + lo, A, hi - lo); memcpy(s, sa, QV_SB);
    nat(s, pc, g);
    unsigned c = 0;
    for (unsigned i = 0; i < 8; i++) if (rd32(s + qv_regs[i]) != rd32(sb + qv_regs[i])) printf("HULOCK %06x #%d reg %u nat %08x tsx %08x\n", pc, n, i, rd32(s + qv_regs[i]), rd32(sb + qv_regs[i]));
    for (uint32_t k = 0; k < hi - lo && c < 12; k += 4) if (memcmp(g + lo + k, B + k, 4)) { c++;
        printf("HULOCK %06x #%d mem %08x nat %08x tsx %08x (entry esp %08x)\n", pc, n, lo + k, rd32(g + lo + k), rd32(B + k), rd32(sa + N_ESP)); }
    if (!c) printf("HULOCK %06x #%d same\n", pc, n);
    fflush(stdout); busy = 0; return g;
}
#endif
static void *qv_verify(u8 *s, uint32_t pc, u8 *g, gfn *vnat, gfn *nat, gfn *tcopy, const unsigned fi, const unsigned dout) {
    static u8 sv[QV_SB], sn[QV_SB];
    static volatile int busy;
    /* try-lock: a nested entry (reached from a real callee in phase 1: part of that callee's effect) or another guest thread's entry runs the native only */
    if (!__sync_bool_compare_and_swap(&busy, 0, 1)) { qv_nested++; return nat(s, pc, g); }
    const uint32_t e = rd32(s + N_ESP); qv_wlo = e - QV_SLO;
    qv_wl[0] = qv_wlo; qv_wn[0] = QV_SW; qv_wl[1] = rd32(g + QV_MTOP) - QV_MLO; qv_wn[1] = QV_MW;
    qv_wl[2] = QV_MTOP; qv_wn[2] = 4;   /* the top pointer itself: the matrix natives' hidden input */
    memcpy(sv, s, QV_SB);
    for (unsigned w = 0; w < QV_NW; w++) memcpy(qv_w0[w], g + qv_wl[w], qv_wn[w]);
    qv_nlog = 0; qv_lover = 0; qv_nrec = 0; qv_rp = 0; qv_pp = 0; qv_phase = 1;
    vnat(s, pc, g);
    qv_phase = 0;
    memcpy(sn, s, QV_SB); for (unsigned w = 0; w < QV_NW; w++) memcpy(qv_w1[w], g + qv_wl[w], qv_wn[w]);
    for (unsigned i = 0; i < qv_nlog; i++) memcpy(qv_lnew[i], g + qv_la[i], qv_ln[i]);
    for (unsigned i = qv_nlog; i-- > 0;) memcpy(g + qv_la[i], qv_lold[i], qv_ln[i]);
    memcpy(s, sv, QV_SB); for (unsigned w = 0; w < QV_NW; w++) memcpy(g + qv_wl[w], qv_w0[w], qv_wn[w]);
    qv_pg_begin(g);
    qv_phase = 2;
    tcopy(s, pc, g);
    const int dsy = qv_phase == 3 || qv_rp != qv_nrec;
    qv_phase = 0;
    unsigned bad = qv_pg_end(g) ? 1u << 15 : 0;
    const struct { unsigned off, len; } F[] = {
        {N_EAX, 4}, {N_ECX, 4}, {N_EDX, 4}, {N_EBX, 4}, {N_EBP, 4}, {N_ESI, 4}, {N_EDI, 4}, {N_ESP, 4},
        {N_CW, 2}, {N_SW, 2}, {N_SWF + 3, 1}, {N_SWF + 9, 11}};   /* x87 flag bytes: C1 + the exception flags (as golemcoll) */
#define QV_BAD(bit, a, b, n) do { if (memcmp((a), (b), (n))) { bad |= 1u << (bit); \
        if (qv_first == 0xFFFFFFFFu) { unsigned k_ = 0; while (k_ < (unsigned)(n) && ((const u8 *)(a))[k_] == ((const u8 *)(b))[k_]) k_++; \
            qv_first = (bit); qv_first_off = k_; } } } while (0)
    for (unsigned i = 0; i < sizeof F / sizeof F[0]; i++) QV_BAD(i, s + F[i].off, sn + F[i].off, F[i].len);
    if (dout) { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); for (unsigned i = 0; i < dout; i++) { const unsigned o = N_ST0 + N_STS * ((((unsigned)sw_ >> 11) + i) & 7u); QV_BAD(18 + i, s + o, sn + o, 8); } }   /* the returned x87 values */
    QV_BAD(12, g + qv_wl[0], qv_w1[0], qv_wn[0]);
    QV_BAD(16, g + qv_wl[1], qv_w1[1], qv_wn[1]);
    QV_BAD(17, g + qv_wl[2], qv_w1[2], qv_wn[2]);
#if !defined(__arm__)
    if (qv_dbg_on < 0) qv_dbg_on = getenv("SA2V_QW1_DBG") != NULL;
    for (unsigned w = 0; qv_dbg_on && w < QV_NW; w++) if (memcmp(g + qv_wl[w], qv_w1[w], qv_wn[w])) { unsigned k = 0, c = 0; for (; k < qv_wn[w]; k++) if (g[qv_wl[w] + k] != qv_w1[w][k] && c++ < 6)
        printf("HUDBG win %u %08x: tsx %02x nat %02x\n", w, qv_wl[w] + k, g[qv_wl[w] + k], qv_w1[w][k]); }
#endif
    for (unsigned i = 0; i < qv_nlog; i++) {   /* a byte the native stored: its final value (a later store of the same bytes wins) */
        int last = 1; for (unsigned j = i + 1; j < qv_nlog && last; j++) if (qv_la[j] == qv_la[i] && qv_ln[j] == qv_ln[i]) last = 0;
        if (last && !qv_inwin(qv_la[i])) { QV_BAD(13, g + qv_la[i], qv_lnew[i], qv_ln[i]);
#if !defined(__arm__)
            if (qv_dbg_on && memcmp(g + qv_la[i], qv_lnew[i], qv_ln[i])) { uint32_t a_ = 0, b_ = 0; memcpy(&a_, g + qv_la[i], qv_ln[i] > 4 ? 4 : qv_ln[i]); memcpy(&b_, qv_lnew[i], qv_ln[i] > 4 ? 4 : qv_ln[i]);
                printf("HUDBG mem %08x n %u (store %u of %u by %06x): tsx %08x nat %08x old %08x\n", qv_la[i], qv_ln[i], i, qv_nlog, qv_lfn[i], a_, b_, *(uint32_t *)qv_lold[i]); }
#endif
        }
    }
#undef QV_BAD
    if (dsy) bad |= 1u << 14;
    qv_ver++; qv_mfield |= bad; qv_mism += bad != 0; qv_over |= qv_lover ? 16 : 0;
    qv_fver[fi]++; qv_fmism[fi] += bad != 0; qv_fmask[fi] |= bad; qv_fdesync[fi] += dsy;
#if !defined(__arm__)
    static int shown;
    if (bad && shown++ < 8) { printf("QW1 VERIFY FAIL fn %06x fields 0x%x eax %08x/%08x log %u rec %u/%u\n", pc, bad, rd32(s + N_EAX), rd32(sn + N_EAX), qv_nlog, qv_rp, qv_nrec); fflush(stdout); }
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
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
#define VCALL(fn, va, ret, d0, d1) VCALL_(fn, va, ret, d0, d1, qv_call_rec(fn, s, (va), g, (d0), (d1)))
#define VCALLN(fn, va, ret, d0, d1) VCALL_(fn, va, ret, d0, d1, fn(s, (va), g))
#define VX86C_EPILOGUE \
    swr32(s + N_EAX, eax); swr32(s + N_ECX, ecx); swr32(s + N_EDX, edx); swr32(s + N_EBX, ebx); \
    swr32(s + N_EBP, ebp); swr32(s + N_ESI, esi); swr32(s + N_EDI, edi); swr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top_out << 11)); memcpy(s + N_SW, &sw_, 2); }

