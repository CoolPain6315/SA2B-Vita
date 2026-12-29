/* sa2v_collnat.c: native of the collision pair pass 0x486190 (collision FPS helper 2026-10-28;
 * work/fps-helpers-20261028/collision/RESULT.md).
 *
 * Why (VERIFIED on the Vita, evidence/ab-dispprof/2 CPUSECT lines 660 -> 788): 0x486190 costs 0.644 ms per game tick
 * inclusive. It resets the per-tick pair lists, then seven loops 0x485920 / 0x485B20 / 0x485C70 / 0x485E10 / 0x485EF0 /
 * 0x485F50 pair the tasks of ten collision lists (word counts + task pointer arrays, e.g. [0x1946AB8] / 0x1946660) and
 * call the pair test 0x485850 (native, sa2v_native_logic3.c) for every pair; 0x485FD0 clears the counts.
 * 0x485850 calls 0x47EA90 (native): the bounding-sphere test of the two tasks (hit iff fl((rA + rB)^2) > D, D = the
 * float squared distance of the two positions at +14h of [task + 34h]), which always calls 0x47E960 (native) with D:
 * for D < 10000 ([0x905664]) and a player / flagged pair it appends to the near lists 0x1DE8C40 / 0x1DE6FA0 / ...
 * Only a sphere hit pairs the items and calls the response 0x485620.
 *
 * Key: run.cfg coll_nat= (host env SA2V_COLL_NAT), default 0 = the translated 0x486190 (linked renamed tsx_486190),
 * unchanged: one load and a branch per call.
 *   bit 1: x86c bodies of 0x486190 and its seven loops (exact: the same instructions, every guest store kept).
 *   bit 2 (needs 1): skip the certain misses. Before each call of 0x485850 a double-precision test with a wide margin
 *          (relative 1e-5; float rounding of D and S^2 is < 1e-6) proves that the sphere test misses AND that 0x47E960
 *          does nothing (D >= 10000 for sure, or the pair is not a player / flagged pair). The call is then not made
 *          and the miss path's register results are set (EAX = 0, ECX = [A + 34h], EDX = [B + 34h]). Exact:
 *          - a skipped call writes only guest stack below ESP (frames of 0x485850 / 0x47EA90 / 0x47E960), the x87
 *            status word and the x87 flag bytes; every path of 0x485850 writes a superset of those stack slots at the
 *            same ESP (all calls of one loop function run at the same ESP), so any later real call in the same loop
 *            function overwrites them all with its own values, as on x86;
 *          - the LAST skipped call of each loop function, if no real call followed it, is made for real at the end of
 *            that function ("flush", with its saved EBX / ESI / EDI / EBP / ESP / arguments / return address): its
 *            inputs are unchanged since (only skipped calls in between, which store nothing but stack below ESP), so
 *            the stack, status word and flags end exactly as on x86;
 *          - the decision of each pair is made in order, reading the task data live (after every earlier real call).
 *          Host: only ~5.5 of ~28.5 pair tests per tick are skipped (most pairs are near or player pairs), so this bit
 *          alone saves little.
 *   bit 4 (needs 1): the pair test as a copy of the production native 0x485850 with a certain-miss skip of the item
 *          response 0x485620 -> 0x483170 (+ 2 x 0x47F020), where the host time goes (see "bit 4" below). 7 = all.
 *
 * Not reproduced (dead after the return, as in the other x86c natives): FOP/FIP, the tag word, the integer flags and
 * the translated code's preemption checks at loop back edges. */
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
gfn sub_82c288, sub_8290bd, sub_8290a0;   /* the CALL macro's _CIsqrt path (unused here) */
#include "sa2v_native_sqrt.h"
#include "sa2v_hoc.h"   /* hunt-obj host census hooks (empty on the Vita) */
#include <stdlib.h>

gfn sub_485850;    /* the pair test (native, sa2v_native_logic3.c) */
gfn tsx_486190;    /* the translated body (renamed) */

int sa2v_coll_nat;   /* run.cfg coll_nat= (main.c) / host env SA2V_COLL_NAT: bit 1 = native 0x486190, 2 = + pair skips, 4 = + response skips */
uint64_t cp_skips, cp_pairs, cp_flushes;   /* host statistics (NCOUNT: compiled out on the Vita) */

/* the pending (last) skipped pair test of one loop function */
typedef struct { int on, c4, pend; uint32_t esp, ret, a, b, ebx, esi, edi, ebp; } cp_t;
static inline __attribute__((always_inline)) int cp_fin(double v) { return v - v == 0; }
/* 1 when the call 0x485850(A, B) certainly takes the sphere-miss path with 0x47E960 doing nothing; *ca / *cb get
 * [A + 34h] / [B + 34h] */
static inline __attribute__((always_inline)) int cp_miss(const u8 *g, uint32_t a, uint32_t b, uint32_t *ca, uint32_t *cb) {
    const uint32_t pa = rd32(g + a + 0x34u), pb = rd32(g + b + 0x34u);
    *ca = pa; *cb = pb;
    const uint32_t ra = rd32(g + pa + 0x2Cu), rb = rd32(g + pb + 0x2Cu);
    const double dx = (double)ldf(g + pa + 0x14u) - ldf(g + pb + 0x14u);
    const double dy = (double)ldf(g + pa + 0x18u) - ldf(g + pb + 0x18u);
    const double dz = (double)ldf(g + pa + 0x1Cu) - ldf(g + pb + 0x1Cu);
    const double d = dx * dx + dy * dy + dz * dz;
    const double sr = (double)ldf(g + ra + 8u) + ldf(g + rb + 8u), s2 = sr * sr;
    /* the sphere test misses for sure: fl(S^2) <= D with D, S^2 finite floats (no overflow), D far from 0 */
    if (!(cp_fin(d) && cp_fin(s2) && d < 1e37 && d > 1e-30 && s2 * 1.00001 < d * 0.99999)) return 0;
    /* 0x47E960 returns at once: D >= T for sure (T = [0x905664], 10000), or A's record type != 0, or B's record flag
     * 40h clear (its first three tests) */
    const double t = ldf(g + 0x905664u);
    if (cp_fin(t) && d * 0.99999 > t + (t < 0 ? -t : t) * 1e-5) return 1;
    return rd16z(g + ra) != 0 || !(g[rd32(g + pb + 0x2Cu) + 4u] & 0x40u);
}
/* before each call of 0x485850 (ESP = the two arguments: [ESP] = A, [ESP + 4] = B) */
#define PAIR(r) do { \
        NCOUNT(cp_pairs); \
        if (cp->on) { \
            const uint32_t a_ = rd32(g + esp), b_ = rd32(g + esp + 4u); uint32_t ca_, cb_; \
            if (cp_miss(g, a_, b_, &ca_, &cb_)) { \
                NCOUNT(cp_skips); HOC_PAIRSKIP(g, a_, b_); \
                cp->pend = 1; cp->esp = esp; cp->ret = (r); cp->a = a_; cp->b = b_; \
                cp->ebx = ebx; cp->esi = esi; cp->edi = edi; cp->ebp = ebp; \
                eax = 0; ecx = ca_; edx = cb_; \
                CP_VERIFY(esp, (r), ca_, cb_); break; \
            } \
            cp->pend = 0; \
        } \
        if (cp->c4) CALL(c4_485850, 0x485850u, (r), 0, 0); else CALL(sub_485850, 0x485850u, (r), 0, 0); \
    } while (0)
#if !defined(__arm__)
/* Host-only check of every skip decision on real game data (SA2V_COLL_VERIFY=1; not compiled for the Vita): the skipped
 * call is made anyway (the game goes on with the real results) and must have taken the predicted path: EAX = 0,
 * ECX / EDX as set, the four near-list counts unchanged, and in 0x47EA90's frame the guest's own S^2 <= D, with
 * D >= [0x905664] or A's record type != 0 or B's record flag 40h clear. Failures are counted and the first ones printed. */
#include <stdio.h>
static int cv_on; uint64_t cv_checked, cv_fail;
static __attribute__((noinline)) int cv_check(u8 *s, u8 *g, uint32_t esp, uint32_t ret, uint32_t ca, uint32_t cb, uint32_t ebx, uint32_t ebp, uint32_t esi, uint32_t edi) {
    static const uint32_t cnt[4] = {0x1de8c28, 0x1de46b8, 0x1de9448, 0x1de50e0};
    uint32_t c0[4]; for (int i = 0; i < 4; i++) c0[i] = rd16z(g + cnt[i]);
    wr32(g + esp - 4u, ret);
    wr32(s + N_EBX, ebx); wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4u);
    sub_485850(s, 0x485850u, g);
    int ok = rd32(s + N_EAX) == 0 && rd32(s + N_ECX) == ca && rd32(s + N_EDX) == cb && rd32(s + N_ESP) == esp &&
             rd32(s + N_EBX) == ebx && rd32(s + N_EBP) == ebp && rd32(s + N_ESI) == esi && rd32(s + N_EDI) == edi;
    for (int i = 0; i < 4; i++) ok = ok && rd16z(g + cnt[i]) == c0[i];
    /* 0x47EA90's frame F: 0x485850 entry ESP e = esp - 4; EBP' = e - 4; ESP' = (EBP' & ~7) - 0Ch - 12; F = ESP' - 4 - 14h */
    const uint32_t F = (((esp - 8u) & ~7u) - 0xCu - 12u) - 4u - 0x14u;
    const float D = ldf(g + F + 8u), S2 = ldf(g + F + 0x10u), T = ldf(g + 0x905664u);
    const uint32_t ra = rd32(g + ca + 0x2Cu), rb = rd32(g + cb + 0x2Cu);
    ok = ok && !(S2 > D) && (D >= T || rd16z(g + ra) != 0 || !(g[rb + 4u] & 0x40u));
    cv_checked++;
    if (!ok && cv_fail++ < 20) { printf("COLLVERIFY FAIL at ret %08x: eax %08x D %a S2 %a T %a\n", ret, rd32(s + N_EAX), D, S2, T); fflush(stdout); }
    if (cv_checked % 4096 == 0) { printf("COLLVERIFY checked %llu skip decisions, %llu failed\n", (unsigned long long)cv_checked, (unsigned long long)cv_fail); fflush(stdout); }
    return 1;
}
/* in PAIR, after a skip decision: the real call, then the registers and status word from it */
#define CP_VERIFY(esp_, r_, ca_, cb_) do { if (__builtin_expect(cv_on, 0)) CP_VERIFY_CALL(esp_, r_, ca_, cb_); } while (0)
#define CP_VERIFY_CALL(esp_, r_, ca_, cb_) do { \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); \
        { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); } \
        cv_check(s, g, (esp_), (r_), (ca_), (cb_), ebx, ebp, esi, edi); MARK(SELF); cp->pend = 0; \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
    } while (0)
#else
#define CP_VERIFY(esp_, r_, ca_, cb_) do { } while (0)
#endif
/* at the end of a loop function (after its epilogue): the last skipped test, if no real one followed, made for real */
static __attribute__((noinline)) void cp_flush(u8 *s, u8 *g, const cp_t *cp) {
    NCOUNT(cp_flushes);
    static const unsigned o[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    uint32_t sv[8];
    for (int i = 0; i < 8; i++) sv[i] = rd32(s + o[i]);
    wr32(g + cp->esp, cp->a); wr32(g + cp->esp + 4u, cp->b); wr32(g + cp->esp - 4u, cp->ret);
    wr32(s + N_EBX, cp->ebx); wr32(s + N_EBP, cp->ebp); wr32(s + N_ESI, cp->esi); wr32(s + N_EDI, cp->edi);
    wr32(s + N_ESP, cp->esp - 4u);
    sub_485850(s, 0x485850u, g);
    for (int i = 0; i < 8; i++) wr32(s + o[i], sv[i]);
}

/* ---- bit 4 (needs 1): the pair test 0x485850 as a copy of the production native (sa2v_native_logic3.c, line for line;
 * `diff -w` shows only the bit-4 lines, the host counters and the dropped COVX / L3C / call-counter hooks: see
 * work/fps-helpers-20261028/collision/prod_485850.c and c4_485850.c), used by the loops above instead of the guest call, with a certain-miss
 * skip of the item response 0x485620. Host evidence (City Escape, 1200 frames): ~19 responses per tick, 99.4 % of them
 * A item type 7 against B item type 0 = 0x483170 (translated), which calls 0x47F020 (translated) for both item centres
 * (flag 20h: the centre is the item's own vector at +8) and leaves at once in 99.8 % of the calls: |cA - cB|^2 >= (rA + rB)^2
 * (radii at item + 14h). These calls are ~85 % of 0x486190's host time. When both items have flag 20h, the type pair
 * is (7, 0) and a double test with a 1e-5 margin proves that early exit, the response is not called: its miss path
 * writes only guest stack below ESP, the x87 registers below TOP / status word / flag bytes, EAX (an FNSTSW image,
 * reloaded by the loop right after the call), ECX (restored to the B item, which it already is) and EDX (0x483170's
 * frame address ESP - 38h, set here). ESI / EDI / EBX / EBP are preserved. The last skipped response is made for real
 * ("flushed", with its saved registers) before any real response and at the end of 0x485850, so the stack, x87
 * registers and status word end as on x86. */
gfn sub_47ea90, sub_485620;
#define GA(a) (g + (uint32_t)(a))
#define CALL0(fn, va, ret) do { \
        wr32(GA(esp - 4u), (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4u); \
        fn(s, (va), g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
    } while (0)
#define TYPEMASK(w) rd32(GA(0x0171CA7Cu + 4u * (w)))
uint64_t c4_skips, c4_resp, c4_flushes;   /* host statistics (NCOUNT) */
#if !defined(__arm__)
/* Host-only check of every response skip on real game data (SA2V_COLL_VERIFY=1, as cv_check): the skipped response is
 * made anyway (the game goes on with its real results) and must have left 0x483170 by its early exit: in its frame
 * (ESP - 68h) !(D < S^2), and ECX = the B item, EDX = ESP - 38h, EBX / EBP / ESI / EDI / ESP preserved. */
#include <stdio.h>
static int c4v_on; uint64_t c4v_checked, c4v_fail;
#define C4_VERIFY() do { if (__builtin_expect(c4v_on, 0)) { \
        const uint32_t xb_ = ebx, xp_ = ebp, xs_ = esi, xd_ = edi, xe_ = esp, xc_ = ecx; \
        if (c4.pend) { wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
            wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); } \
        c4.pend = 0; edx = rd32(GA(ebp + 0xCu)); \
        CALL0(sub_485620, 0x485620u, 0x4858FAu); \
        const float D_ = ldf(g + xe_ - 0x68u + 0x50u); double S_; memcpy(&S_, g + xe_ - 0x68u + 0x20u, 8); \
        const int ok_ = !(D_ < S_ * S_) && ecx == xc_ && edx == xe_ - 0x38u && ebx == xb_ && ebp == xp_ && esi == xs_ && edi == xd_ && esp == xe_; \
        c4v_checked++; \
        if (!ok_ && c4v_fail++ < 20) { printf("C4VERIFY FAIL: D %a S %a ecx %08x/%08x edx %08x/%08x\n", D_, S_, ecx, xc_, edx, xe_ - 0x38u); fflush(stdout); } \
        if (c4v_checked % 4096 == 0) { printf("C4VERIFY checked %llu response skips, %llu failed\n", (unsigned long long)c4v_checked, (unsigned long long)c4v_fail); fflush(stdout); } \
    } } while (0)
#else
#define C4_VERIFY() do { } while (0)
#endif
extern int sa2v_r24x __attribute__((weak));
/* 1 when 0x485620(A item, B item) certainly calls 0x483170 and takes its early exit */
static inline __attribute__((always_inline)) int c4_miss(const u8 *g, uint32_t ia, uint32_t ib) {
    const uint8_t ta = g[ia + 1u];
    if ((ta != 7u && ta != 0u) || g[ib + 1u] != 0u || !(g[ia + 4u] & 0x20u) || !(g[ib + 4u] & 0x20u)) return 0;
    if (__builtin_expect(&sa2v_r24x && sa2v_r24x == 3, 1)) {
        const float dx = ldf(g + ia + 8u) - ldf(g + ib + 8u);
        const float dy = ldf(g + ia + 0xCu) - ldf(g + ib + 0xCu);
        const float dz = ldf(g + ia + 0x10u) - ldf(g + ib + 0x10u);
        const float d = dx * dx + dy * dy + dz * dz;
        const float sr = ldf(g + ib + 0x14u) + ldf(g + ia + 0x14u), s2 = sr * sr;
        return (d == d) && (s2 == s2) && d < 1e37f && d > 1e-30f && s2 * 1.00001f < d * 0.99999f;
    }
    const double dx = (double)ldf(g + ia + 8u) - ldf(g + ib + 8u);
    const double dy = (double)ldf(g + ia + 0xCu) - ldf(g + ib + 0xCu);
    const double dz = (double)ldf(g + ia + 0x10u) - ldf(g + ib + 0x10u);
    const double d = dx * dx + dy * dy + dz * dz;
    const double sr = (double)ldf(g + ib + 0x14u) + ldf(g + ia + 0x14u), s2 = sr * sr;
    return cp_fin(d) && cp_fin(s2) && d < 1e37 && d > 1e-30 && s2 * 1.00001 < d * 0.99999;
}
/* the pending skipped response: registers at its call (EAX = A item, ECX = B item, EDX = task B, EDI = task A) */
typedef struct { int pend; uint32_t eax, ecx, edx, ebx, ebp, esi, edi, esp; } c4_t;
static __attribute__((noinline)) void c4_flush(u8 *s, u8 *g, c4_t *p) {
    NCOUNT(c4_flushes);
    static const unsigned o[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    uint32_t sv[8];
    for (int i = 0; i < 8; i++) sv[i] = rd32(s + o[i]);
    wr32(g + p->esp - 4u, 0x4858FAu);
    wr32(s + N_EAX, p->eax); wr32(s + N_ECX, p->ecx); wr32(s + N_EDX, p->edx); wr32(s + N_EBX, p->ebx);
    wr32(s + N_EBP, p->ebp); wr32(s + N_ESI, p->esi); wr32(s + N_EDI, p->edi); wr32(s + N_ESP, p->esp - 4u);
    sub_485620(s, 0x485620u, g);
    for (int i = 0; i < 8; i++) wr32(s + o[i], sv[i]);
    p->pend = 0;
}
static __attribute__((noinline)) void *c4_485850(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x485850U; MARK(SELF); HOC_C4(state, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    uint32_t eax, ecx, edx, ebx = rd32(s + N_EBX), ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI);
    uint32_t esp = rd32(s + N_ESP);
    c4_t c4 = {0, 0, 0, 0, 0, 0, 0, 0, 0};   /* bit 4 */
    esp -= 4; wr32(GA(esp), ebp);                       /* push ebp; mov ebp, esp; and esp, -8; sub esp, 0Ch */
    ebp = esp; esp = (esp & 0xFFFFFFF8u) - 0xCu;
    eax = rd32(GA(ebp + 8u));
    ecx = rd32(GA(eax + 0x34u));
    edx = rd32(GA(ebp + 0xCu));
    esp -= 4; wr32(GA(esp), ebx);
    esp -= 4; wr32(GA(esp), esi);
    const uint32_t d1A = ecx;
    esi = rd32(GA(d1A + 0x2Cu));
    const uint32_t d1B = rd32(GA(edx + 0x34u));
    ecx = d1B;
    esp -= 4; wr32(GA(esp), edi);
    edi = rd32(GA(d1B + 0x2Cu));
    wr32(GA(esp + 0x14u), edi);
    /* Wave 14: inline 0x47EA90 + 0x47E960 fast early-out under r24x==3 && pc24 (eliminates 2x x86c calls + 16 reg spills/pair!) */
    int ea90_done = 0;
    if (__builtin_expect(&sa2v_r24x && sa2v_r24x == 3 && pc24(s), 1)) {
        const float dx = ldf(GA(d1A + 0x14u)) - ldf(GA(d1B + 0x14u));
        const float dy = ldf(GA(d1A + 0x18u)) - ldf(GA(d1B + 0x18u));
        const float dz = ldf(GA(d1A + 0x1Cu)) - ldf(GA(d1B + 0x1Cu));
        const float d = (dy * dy + dx * dx) + dz * dz;
        const float lim = ldf(g + 0x00905664u);
        if ((d == d) && (!(d < lim) || rd16z(GA(esi)) != 0u || !(g[edi + 4u] & 0x40u))) {
            const float sr = ldf(GA(esi + 8u)) + ldf(GA(edi + 8u));
            const float s2 = sr * sr;
            if (s2 == s2) {
                eax = (s2 > d) ? 1u : 0u;
                ea90_done = 1;
            }
        }
    }
    if (!ea90_done) { CALL0(sub_47ea90, 0x47EA90u, 0x485877u); }
    HOC_PAIR(eax);
    if (eax != 0) {
        ecx = rd16z(GA(esi + 6u));
        eax = rd32(GA(esi + 0xCu));
        ecx = ecx * 0x30u + eax;
        wr32(GA(esp + 0x10u), ecx);
        wr32(GA(esp + 0xCu), eax);
        while (eax < ecx) {                             /* 0x4858A0: one A item */
            ebx = rd16z(GA(edi + 6u));
            esi = rd32(GA(edi + 0xCu));
            ebx = ebx * 0x30u + esi;
            if (esi < ebx) {
                /* cached loads, valid until the next call: mA = mask[typeA]; B side (mB, A item flags) on first use */
                uint32_t mA = 0, mB = 0, fA = 0;
                int haveA = 0, haveB = 0;
                do {                                    /* 0x4858B3: one B item */
                    if (!haveA) {
                        mA = TYPEMASK(rd16z(GA(rd32(GA(rd32(GA(rd32(GA(ebp + 8u)) + 0x34u)) + 0x2Cu)))));
                        haveA = 1;
                    }
                    edx = rd32(GA(esi + 4u));
                    if ((mA & edx) == 0) {
                        if (!haveB) {
                            mB = TYPEMASK(rd16z(GA(rd32(GA(rd32(GA(rd32(GA(ebp + 0xCu)) + 0x34u)) + 0x2Cu)))));
                            fA = rd32(GA(eax + 4u));
                            haveB = 1;
                        }
                        if ((mB & fA) == 0 && (fA & 0x10u) == 0 && (edx & 0x10u) == 0) {
                            edx = rd32(GA(ebp + 0xCu));
                            edi = rd32(GA(ebp + 8u));
                            ecx = esi;
                            NCOUNT(c4_resp); HOC_RESP(g, eax, ecx);
                            if (c4_miss(g, eax, ecx)) {   /* bit 4: the response's certain early exit, not called */
                                NCOUNT(c4_skips);
                                c4.pend = 1; c4.eax = eax; c4.ecx = ecx; c4.edx = edx; c4.ebx = ebx; c4.ebp = ebp;
                                c4.esi = esi; c4.edi = edi; c4.esp = esp;
                                edx = esp - 0x38u;   /* bit 4: 0x483170's LEA EDX, [ESP + 30h] (its frame), kept by the miss path */
                                C4_VERIFY();
                            } else {   /* bit 4 */
                                if (c4.pend) {   /* bit 4: the skipped one first, for real */
                                    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx);
                                    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp);
                                    c4_flush(s, g, &c4); MARK(SELF);
                                }
                                HOC_RT(0); CALL0(sub_485620, 0x485620u, 0x4858FAu); HOC_RT(1);
                            }   /* bit 4 */
                            eax = rd32(GA(esp + 0xCu));
                            haveA = haveB = 0;
                        }
                    }
                    esi += 0x30u;
                } while (esi < ebx);
                ecx = rd32(GA(esp + 0x10u));
                edi = rd32(GA(esp + 0x14u));
            }
            eax += 0x30u;                               /* 0x48590D */
            wr32(GA(esp + 0xCu), eax);
        }
    }
    edi = rd32(GA(esp)); esi = rd32(GA(esp + 4u)); ebx = rd32(GA(esp + 8u));
    esp = ebp; ebp = rd32(GA(esp)); esp += 8u;          /* pop edi, esi, ebx; mov esp, ebp; pop ebp; ret */
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx);
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp);
    if (c4.pend) { c4_flush(s, g, &c4); MARK(SELF); }   /* bit 4: the last skipped response, for real */
    return memory;
}

#if !defined(__arm__)
/* Host-only identity trace (SA2V_COLL_TRACE=1; not compiled for the Vita): after each 0x486190 call, whichever path ran,
 * an FNV-1a hash chained over: EAX/ECX/EDX (0 on return), the status word, the four near
 * lists (counts + each entry's D) and, for every task of the ten lists at entry, its collision block
 * ([task + 34h], 40h bytes), its record header and items (up to 16 x 30h bytes), with every dword inside the address span
 * of the tasks and blocks (+- 16 MB) hashed as 0 (pointers: the guest heap is not at the same place in every run); printed
 * every 256 calls. */
#include <stdio.h>
static int ct_on; static uint64_t ct_h = 1469598103934665603ull, ct_n, ct_ns;   /* ct_ns: host time inside 0x486190 (traced calls) */
static void ct_mix(const void *p, size_t n) { const u8 *b = p; for (size_t i = 0; i < n; i++) ct_h = (ct_h ^ b[i]) * 1099511628211ull; }
static const uint32_t ct_lists[10][2] = {{0x1946ab8, 0x1946660}, {0x1de8c2a, 0x1de4ee0}, {0x1de944c, 0x1de6da0},
    {0x194665c, 0x1945e18}, {0x1946ac0, 0x19468b8}, {0x19468b0, 0x1946ac8}, {0x1945e10, 0x1946cc8}, {0x1946658, 0x1945a08},
    {0x1946abc, 0x1946618}, {0x1945e0c, 0x19466a0}};
static uint32_t ct_task[4096]; static unsigned ct_nt;
static void ct_pre(const u8 *g) {
    ct_nt = 0;
    for (int l = 0; l < 10; l++) { const uint32_t n = rd16z(g + ct_lists[l][0]); for (uint32_t i = 0; i < n && ct_nt < 4096; i++) ct_task[ct_nt++] = rd32(g + ct_lists[l][1] + 4 * i); }
}
static uint32_t ct_lo, ct_hi;   /* the address span of the tasks and their blocks (+- 16 MB): such dwords are hashed as 0 */
static void ct_mixc(const u8 *g, uint32_t a, uint32_t n) {
    for (uint32_t o = 0; o + 4 <= n; o += 4) { uint32_t v = rd32(g + a + o); if (v - ct_lo < ct_hi - ct_lo) v = 0; ct_mix(&v, 4); }
}
static void ct_post(const u8 *s, const u8 *g) {
    ct_lo = 0xFFFFFFFFu; ct_hi = 0;
    for (unsigned i = 0; i < ct_nt; i++) {
        const uint32_t t = ct_task[i], c = rd32(g + t + 0x34u);
        ct_lo = t < ct_lo ? t : ct_lo; ct_lo = c < ct_lo ? c : ct_lo; ct_hi = t > ct_hi ? t : ct_hi; ct_hi = c > ct_hi ? c : ct_hi;
    }
    if (ct_nt) { ct_lo = ct_lo > 0x1000000u ? ct_lo - 0x1000000u : 0; ct_hi += 0x1000000u; }
    ct_mix(s + N_EAX, 4); ct_mix(s + N_ECX, 4); ct_mix(s + N_EDX, 4); ct_mix(s + N_SW, 2);
    static const uint32_t nl[4][2] = {{0x1de8c28, 0x1de8c40}, {0x1de46b8, 0x1de6fa0}, {0x1de9448, 0x1de46c0}, {0x1de50e0, 0x1de5100}};
    for (int l = 0; l < 4; l++) { const uint32_t n = rd16z(g + nl[l][0]); ct_mix(&n, 4); for (uint32_t i = 0; i < n && i < 0x390; i++) ct_mix(g + nl[l][1] + 8 * i + 4, 4); }
    ct_mix(&ct_nt, 4);
    for (unsigned i = 0; i < ct_nt; i++) {
        const uint32_t c = rd32(g + ct_task[i] + 0x34u); ct_mixc(g, c, 0x40);
        const uint32_t r = rd32(g + c + 0x2Cu), ni = rd16z(g + r + 6u), it = rd32(g + r + 0xCu);
        ct_mixc(g, r, 0xC); ct_mixc(g, it, 0x30 * (ni < 16 ? ni : 16));
    }
    if (++ct_n % 256 == 0) {
        extern uint64_t c4_skips, c4_resp, c4_flushes;
        printf("COLLTRACE calls %llu hash %016llx pairs %llu skips %llu flushes %llu responses %llu skips %llu flushes %llu host_us_per_call %.2f\n",
               (unsigned long long)ct_n, (unsigned long long)ct_h, (unsigned long long)cp_pairs, (unsigned long long)cp_skips, (unsigned long long)cp_flushes,
               (unsigned long long)c4_resp, (unsigned long long)c4_skips, (unsigned long long)c4_flushes, ct_ns / 1e3 / ct_n); fflush(stdout);
    }
}
__attribute__((constructor)) static void collnat_env(void) {
    const char *e = getenv("SA2V_COLL_NAT"); if (e) sa2v_coll_nat = atoi(e);
    ct_on = getenv("SA2V_COLL_TRACE") != NULL; cv_on = getenv("SA2V_COLL_VERIFY") != NULL; c4v_on = cv_on;
}
#include <time.h>

static inline uint64_t ct_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
#define CT_WRAP(run) do { if (__builtin_expect(ct_on, 0)) { ct_pre((u8 *)memory); const uint64_t t0_ = ct_now(); void *r_ = run(state, pc, memory); \
        ct_ns += ct_now() - t0_; ct_post((u8 *)state, (u8 *)memory); return r_; } } while (0)
#else
#define CT_WRAP(run) do { } while (0)
#endif

/* ==== generated by work/fps-helpers-20261028/collision/gen.sh (do not edit below; regenerate) ==== */
static inline __attribute__((always_inline)) void body_485920(u8 *s, u8 *g, const uint32_t SELF, const int p24, cp_t *cp) {
    X86C_PROLOGUE_N(0)
        L_485920: COVX(0x485920);
        /* 485920 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 485921 mov ax, word ptr [0x1946ab8] */
        eax = (eax & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1946ab8u))) & 0xFFFFu);
        /* 485927 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 485928 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 485929 movzx ecx, ax */
        ecx = (eax & 0xFFFFu);
        /* 48592c push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 48592d push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 48592e lea ecx, [4*ecx + 0x194665c] */
        ecx = (uint32_t)(4*ecx + 0x194665cu);
        /* 485935 mov edi, 0x1946660 */
        edi = 0x1946660u;
        /* 48593a mov dword ptr [esp + 0x10], ecx */
        wr32((gp(g, esp) + 0x10), ecx);
        /* 48593e cmp ecx, edi */
        const uint32_t t5 = ecx;
        const uint32_t t6 = edi;
        /* 485940 jbe 0x48597a */
        if (t5 <= t6) {
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_48597a;
        }
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_485942;
        L_48597a: COVX(0x48597a);
        /* 48597a movzx ebp, ax */
        ebp = (eax & 0xFFFFu);
        /* 48597d lea ebp, [4*ebp + 0x1946660] */
        ebp = (uint32_t)(4*ebp + 0x1946660u);
        /* 485984 mov edi, 0x1946660 */
        edi = 0x1946660u;
        /* 485989 cmp ebp, edi */
        const uint32_t t7 = ebp;
        const uint32_t t8 = edi;
        /* 48598b jbe 0x485b10 */
        if (t7 <= t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_485b10;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_485991;
        L_485942: COVX(0x485942);
        /* 485942 movzx ebx, ax */
        ebx = (eax & 0xFFFFu);
        /* 485945 lea ebp, [edi + 0x4] */
        ebp = (uint32_t)(edi + 0x4u);
        /* 485948 lea ebx, [4*ebx + 0x1946660] */
        ebx = (uint32_t)(4*ebx + 0x1946660u);
        /* 48594f mov esi, ebp */
        esi = ebp;
        /* 485951 cmp ebp, ebx */
        const uint32_t t9 = ebp;
        const uint32_t t10 = ebx;
        /* 485953 jae 0x485974 */
        if (t9 >= t10) {
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_485974;
        }
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_485955;
        L_485b10: COVX(0x485b10);
        /* 485b10 pop edi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        edi = t11;
        /* 485b11 pop esi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        esi = t12;
        /* 485b12 pop ebp */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebp = t13;
        /* 485b13 pop ebx */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebx = t14;
        /* 485b14 pop ecx */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        ecx = t15;
        /* 485b15 ret  */
        esp += 4;
        goto out;
        L_485991: COVX(0x485991);
        /* 485991 movzx ebx, word ptr [0x1de8c2a] */
        ebx = rd16z(g + (uint32_t)(0x1de8c2au));
        /* 485998 lea ebx, [4*ebx + 0x1de4ee0] */
        ebx = (uint32_t)(4*ebx + 0x1de4ee0u);
        /* 48599f mov esi, 0x1de4ee0 */
        esi = 0x1de4ee0u;
        /* 4859a4 cmp ebx, esi */
        const uint32_t t16 = ebx;
        const uint32_t t17 = esi;
        /* 4859a6 jbe 0x4859bd */
        if (t16 <= t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_4859bd;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_4859a8;
        L_485974: COVX(0x485974);
        /* 485974 mov edi, ebp */
        edi = ebp;
        /* 485976 cmp edi, ecx */
        const uint32_t t18 = edi;
        const uint32_t t19 = ecx;
        /* 485978 jb 0x485942 */
        if (t18 < t19) {
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_485942;
        }
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_48597a;
        L_485955: COVX(0x485955);
        /* 485955 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 485957 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 485959 push eax */
        const uint32_t t20 = eax;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 48595a push ecx */
        const uint32_t t21 = ecx;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 48595b call 0x485850 */
        PAIR(0x485960u);
        /* 485960 add esi, 0x4 */
        const uint32_t t22 = (uint32_t)(esi + 0x4u);
        esi = t22;
        /* 485963 add esp, 0x8 */
        const uint32_t t23 = (uint32_t)(esp + 0x8u);
        esp = t23;
        /* 485966 cmp esi, ebx */
        const uint32_t t24 = esi;
        const uint32_t t25 = ebx;
        /* 485968 jb 0x485955 */
        if (t24 < t25) {
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_485955;
        }
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_48596a;
        L_4859bd: COVX(0x4859bd);
        /* 4859bd movzx ebx, word ptr [0x1de944c] */
        ebx = rd16z(g + (uint32_t)(0x1de944cu));
        /* 4859c4 lea ebx, [4*ebx + 0x1de6da0] */
        ebx = (uint32_t)(4*ebx + 0x1de6da0u);
        /* 4859cb mov esi, 0x1de6da0 */
        esi = 0x1de6da0u;
        /* 4859d0 cmp ebx, esi */
        const uint32_t t26 = ebx;
        const uint32_t t27 = esi;
        /* 4859d2 jbe 0x4859e9 */
        if (t26 <= t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_4859e9;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_4859d4;
        L_4859a8: COVX(0x4859a8);
        /* 4859a8 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 4859aa mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 4859ac push edx */
        const uint32_t t28 = edx;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 4859ad push eax */
        const uint32_t t29 = eax;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 4859ae call 0x485850 */
        PAIR(0x4859b3u);
        /* 4859b3 add esi, 0x4 */
        const uint32_t t30 = (uint32_t)(esi + 0x4u);
        esi = t30;
        /* 4859b6 add esp, 0x8 */
        const uint32_t t31 = (uint32_t)(esp + 0x8u);
        esp = t31;
        /* 4859b9 cmp esi, ebx */
        const uint32_t t32 = esi;
        const uint32_t t33 = ebx;
        /* 4859bb jb 0x4859a8 */
        if (t32 < t33) {
        fl_z = (uint32_t)t32 == (uint32_t)t33; fl_s = ((int32_t)(uint32_t)(t32 - t33) < 0);
        goto L_4859a8;
        }
        fl_z = (uint32_t)t32 == (uint32_t)t33; fl_s = ((int32_t)(uint32_t)(t32 - t33) < 0);
        goto L_4859bd;
        L_48596a: COVX(0x48596a);
        /* 48596a mov ax, word ptr [0x1946ab8] */
        eax = (eax & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1946ab8u))) & 0xFFFFu);
        /* 485970 mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        goto L_485974;
        L_4859e9: COVX(0x4859e9);
        /* 4859e9 movzx ebx, word ptr [0x194665c] */
        ebx = rd16z(g + (uint32_t)(0x194665cu));
        /* 4859f0 lea ebx, [4*ebx + 0x1945e18] */
        ebx = (uint32_t)(4*ebx + 0x1945e18u);
        /* 4859f7 mov esi, 0x1945e18 */
        esi = 0x1945e18u;
        /* 4859fc cmp ebx, esi */
        const uint32_t t34 = ebx;
        const uint32_t t35 = esi;
        /* 4859fe jbe 0x485a15 */
        if (t34 <= t35) {
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_485a15;
        }
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_485a00;
        L_4859d4: COVX(0x4859d4);
        /* 4859d4 mov ecx, dword ptr [esi] */
        ecx = rd32(gp(g, esi));
        /* 4859d6 mov edx, dword ptr [edi] */
        edx = rd32(gp(g, edi));
        /* 4859d8 push ecx */
        const uint32_t t36 = ecx;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 4859d9 push edx */
        const uint32_t t37 = edx;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 4859da call 0x485850 */
        PAIR(0x4859dfu);
        /* 4859df add esi, 0x4 */
        const uint32_t t38 = (uint32_t)(esi + 0x4u);
        esi = t38;
        /* 4859e2 add esp, 0x8 */
        const uint32_t t39 = (uint32_t)(esp + 0x8u);
        esp = t39;
        /* 4859e5 cmp esi, ebx */
        const uint32_t t40 = esi;
        const uint32_t t41 = ebx;
        /* 4859e7 jb 0x4859d4 */
        if (t40 < t41) {
        fl_z = (uint32_t)t40 == (uint32_t)t41; fl_s = ((int32_t)(uint32_t)(t40 - t41) < 0);
        goto L_4859d4;
        }
        fl_z = (uint32_t)t40 == (uint32_t)t41; fl_s = ((int32_t)(uint32_t)(t40 - t41) < 0);
        goto L_4859e9;
        L_485a15: COVX(0x485a15);
        /* 485a15 movzx ebx, word ptr [0x1946ac0] */
        ebx = rd16z(g + (uint32_t)(0x1946ac0u));
        /* 485a1c lea ebx, [4*ebx + 0x19468b8] */
        ebx = (uint32_t)(4*ebx + 0x19468b8u);
        /* 485a23 mov esi, 0x19468b8 */
        esi = 0x19468b8u;
        /* 485a28 cmp ebx, esi */
        const uint32_t t42 = ebx;
        const uint32_t t43 = esi;
        /* 485a2a jbe 0x485a45 */
        if (t42 <= t43) {
        fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
        goto L_485a45;
        }
        fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
        goto L_485a2c;
        L_485a00: COVX(0x485a00);
        /* 485a00 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 485a02 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 485a04 push eax */
        const uint32_t t44 = eax;
        esp -= 4; wr32(gp(g, esp), t44);
        /* 485a05 push ecx */
        const uint32_t t45 = ecx;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 485a06 call 0x485850 */
        PAIR(0x485a0bu);
        /* 485a0b add esi, 0x4 */
        const uint32_t t46 = (uint32_t)(esi + 0x4u);
        esi = t46;
        /* 485a0e add esp, 0x8 */
        const uint32_t t47 = (uint32_t)(esp + 0x8u);
        esp = t47;
        /* 485a11 cmp esi, ebx */
        const uint32_t t48 = esi;
        const uint32_t t49 = ebx;
        /* 485a13 jb 0x485a00 */
        if (t48 < t49) {
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_485a00;
        }
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_485a15;
        L_485a45: COVX(0x485a45);
        /* 485a45 movzx ebx, word ptr [0x19468b0] */
        ebx = rd16z(g + (uint32_t)(0x19468b0u));
        /* 485a4c lea ebx, [4*ebx + 0x1946ac8] */
        ebx = (uint32_t)(4*ebx + 0x1946ac8u);
        /* 485a53 mov esi, 0x1946ac8 */
        esi = 0x1946ac8u;
        /* 485a58 cmp ebx, esi */
        const uint32_t t50 = ebx;
        const uint32_t t51 = esi;
        /* 485a5a jbe 0x485a75 */
        if (t50 <= t51) {
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_485a75;
        }
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_485a5c;
        L_485a2c: COVX(0x485a2c);
        /* 485a2c lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_485a30;
        L_485a75: COVX(0x485a75);
        /* 485a75 movzx ebx, word ptr [0x1945e10] */
        ebx = rd16z(g + (uint32_t)(0x1945e10u));
        /* 485a7c lea ebx, [4*ebx + 0x1946cc8] */
        ebx = (uint32_t)(4*ebx + 0x1946cc8u);
        /* 485a83 mov esi, 0x1946cc8 */
        esi = 0x1946cc8u;
        /* 485a88 cmp ebx, esi */
        const uint32_t t52 = ebx;
        const uint32_t t53 = esi;
        /* 485a8a jbe 0x485aa5 */
        if (t52 <= t53) {
        fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
        goto L_485aa5;
        }
        fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
        goto L_485a8c;
        L_485a5c: COVX(0x485a5c);
        /* 485a5c lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_485a60;
        L_485a30: COVX(0x485a30);
        /* 485a30 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 485a32 mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 485a34 push edx */
        const uint32_t t54 = edx;
        esp -= 4; wr32(gp(g, esp), t54);
        /* 485a35 push eax */
        const uint32_t t55 = eax;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 485a36 call 0x485850 */
        PAIR(0x485a3bu);
        /* 485a3b add esi, 0x4 */
        const uint32_t t56 = (uint32_t)(esi + 0x4u);
        esi = t56;
        /* 485a3e add esp, 0x8 */
        const uint32_t t57 = (uint32_t)(esp + 0x8u);
        esp = t57;
        /* 485a41 cmp esi, ebx */
        const uint32_t t58 = esi;
        const uint32_t t59 = ebx;
        /* 485a43 jb 0x485a30 */
        if (t58 < t59) {
        fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
        goto L_485a30;
        }
        fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
        goto L_485a45;
        L_485aa5: COVX(0x485aa5);
        /* 485aa5 movzx ebx, word ptr [0x1946658] */
        ebx = rd16z(g + (uint32_t)(0x1946658u));
        /* 485aac lea ebx, [4*ebx + 0x1945a08] */
        ebx = (uint32_t)(4*ebx + 0x1945a08u);
        /* 485ab3 mov esi, 0x1945a08 */
        esi = 0x1945a08u;
        /* 485ab8 cmp ebx, esi */
        const uint32_t t60 = ebx;
        const uint32_t t61 = esi;
        /* 485aba jbe 0x485ad5 */
        if (t60 <= t61) {
        fl_z = (uint32_t)t60 == (uint32_t)t61; fl_s = ((int32_t)(uint32_t)(t60 - t61) < 0);
        goto L_485ad5;
        }
        fl_z = (uint32_t)t60 == (uint32_t)t61; fl_s = ((int32_t)(uint32_t)(t60 - t61) < 0);
        goto L_485abc;
        L_485a8c: COVX(0x485a8c);
        /* 485a8c lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_485a90;
        L_485a60: COVX(0x485a60);
        /* 485a60 mov ecx, dword ptr [esi] */
        ecx = rd32(gp(g, esi));
        /* 485a62 mov edx, dword ptr [edi] */
        edx = rd32(gp(g, edi));
        /* 485a64 push ecx */
        const uint32_t t62 = ecx;
        esp -= 4; wr32(gp(g, esp), t62);
        /* 485a65 push edx */
        const uint32_t t63 = edx;
        esp -= 4; wr32(gp(g, esp), t63);
        /* 485a66 call 0x485850 */
        PAIR(0x485a6bu);
        /* 485a6b add esi, 0x4 */
        const uint32_t t64 = (uint32_t)(esi + 0x4u);
        esi = t64;
        /* 485a6e add esp, 0x8 */
        const uint32_t t65 = (uint32_t)(esp + 0x8u);
        esp = t65;
        /* 485a71 cmp esi, ebx */
        const uint32_t t66 = esi;
        const uint32_t t67 = ebx;
        /* 485a73 jb 0x485a60 */
        if (t66 < t67) {
        fl_z = (uint32_t)t66 == (uint32_t)t67; fl_s = ((int32_t)(uint32_t)(t66 - t67) < 0);
        goto L_485a60;
        }
        fl_z = (uint32_t)t66 == (uint32_t)t67; fl_s = ((int32_t)(uint32_t)(t66 - t67) < 0);
        goto L_485a75;
        L_485ad5: COVX(0x485ad5);
        /* 485ad5 movzx ebx, word ptr [0x1946abc] */
        ebx = rd16z(g + (uint32_t)(0x1946abcu));
        /* 485adc lea ebx, [4*ebx + 0x1946618] */
        ebx = (uint32_t)(4*ebx + 0x1946618u);
        /* 485ae3 mov esi, 0x1946618 */
        esi = 0x1946618u;
        /* 485ae8 cmp ebx, esi */
        const uint32_t t68 = ebx;
        const uint32_t t69 = esi;
        /* 485aea jbe 0x485b05 */
        if (t68 <= t69) {
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_485b05;
        }
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_485aec;
        L_485abc: COVX(0x485abc);
        /* 485abc lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_485ac0;
        L_485a90: COVX(0x485a90);
        /* 485a90 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 485a92 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 485a94 push eax */
        const uint32_t t70 = eax;
        esp -= 4; wr32(gp(g, esp), t70);
        /* 485a95 push ecx */
        const uint32_t t71 = ecx;
        esp -= 4; wr32(gp(g, esp), t71);
        /* 485a96 call 0x485850 */
        PAIR(0x485a9bu);
        /* 485a9b add esi, 0x4 */
        const uint32_t t72 = (uint32_t)(esi + 0x4u);
        esi = t72;
        /* 485a9e add esp, 0x8 */
        const uint32_t t73 = (uint32_t)(esp + 0x8u);
        esp = t73;
        /* 485aa1 cmp esi, ebx */
        const uint32_t t74 = esi;
        const uint32_t t75 = ebx;
        /* 485aa3 jb 0x485a90 */
        if (t74 < t75) {
        fl_z = (uint32_t)t74 == (uint32_t)t75; fl_s = ((int32_t)(uint32_t)(t74 - t75) < 0);
        goto L_485a90;
        }
        fl_z = (uint32_t)t74 == (uint32_t)t75; fl_s = ((int32_t)(uint32_t)(t74 - t75) < 0);
        goto L_485aa5;
        L_485b05: COVX(0x485b05);
        /* 485b05 add edi, 0x4 */
        const uint32_t t76 = (uint32_t)(edi + 0x4u);
        edi = t76;
        /* 485b08 cmp edi, ebp */
        const uint32_t t77 = edi;
        const uint32_t t78 = ebp;
        /* 485b0a jb 0x485991 */
        if (t77 < t78) {
        fl_z = (uint32_t)t77 == (uint32_t)t78; fl_s = ((int32_t)(uint32_t)(t77 - t78) < 0);
        goto L_485991;
        }
        fl_z = (uint32_t)t77 == (uint32_t)t78; fl_s = ((int32_t)(uint32_t)(t77 - t78) < 0);
        goto L_485b10;
        L_485aec: COVX(0x485aec);
        /* 485aec lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_485af0;
        L_485ac0: COVX(0x485ac0);
        /* 485ac0 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 485ac2 mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 485ac4 push edx */
        const uint32_t t79 = edx;
        esp -= 4; wr32(gp(g, esp), t79);
        /* 485ac5 push eax */
        const uint32_t t80 = eax;
        esp -= 4; wr32(gp(g, esp), t80);
        /* 485ac6 call 0x485850 */
        PAIR(0x485acbu);
        /* 485acb add esi, 0x4 */
        const uint32_t t81 = (uint32_t)(esi + 0x4u);
        esi = t81;
        /* 485ace add esp, 0x8 */
        const uint32_t t82 = (uint32_t)(esp + 0x8u);
        esp = t82;
        /* 485ad1 cmp esi, ebx */
        const uint32_t t83 = esi;
        const uint32_t t84 = ebx;
        /* 485ad3 jb 0x485ac0 */
        if (t83 < t84) {
        fl_z = (uint32_t)t83 == (uint32_t)t84; fl_s = ((int32_t)(uint32_t)(t83 - t84) < 0);
        goto L_485ac0;
        }
        fl_z = (uint32_t)t83 == (uint32_t)t84; fl_s = ((int32_t)(uint32_t)(t83 - t84) < 0);
        goto L_485ad5;
        L_485af0: COVX(0x485af0);
        /* 485af0 mov ecx, dword ptr [esi] */
        ecx = rd32(gp(g, esi));
        /* 485af2 mov edx, dword ptr [edi] */
        edx = rd32(gp(g, edi));
        /* 485af4 push ecx */
        const uint32_t t85 = ecx;
        esp -= 4; wr32(gp(g, esp), t85);
        /* 485af5 push edx */
        const uint32_t t86 = edx;
        esp -= 4; wr32(gp(g, esp), t86);
        /* 485af6 call 0x485850 */
        PAIR(0x485afbu);
        /* 485afb add esi, 0x4 */
        const uint32_t t87 = (uint32_t)(esi + 0x4u);
        esi = t87;
        /* 485afe add esp, 0x8 */
        const uint32_t t88 = (uint32_t)(esp + 0x8u);
        esp = t88;
        /* 485b01 cmp esi, ebx */
        const uint32_t t89 = esi;
        const uint32_t t90 = ebx;
        /* 485b03 jb 0x485af0 */
        if (t89 < t90) {
        fl_z = (uint32_t)t89 == (uint32_t)t90; fl_s = ((int32_t)(uint32_t)(t89 - t90) < 0);
        goto L_485af0;
        }
        fl_z = (uint32_t)t89 == (uint32_t)t90; fl_s = ((int32_t)(uint32_t)(t89 - t90) < 0);
        goto L_485b05;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline)) void *nat_485920(void *state, uint32_t pc, void *memory) {   /* 9 pair-test call sites */
    (void)pc;
    const uint32_t SELF = 0x485920U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    cp_t cp = {(sa2v_coll_nat & 2) != 0, (sa2v_coll_nat & 4) != 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    body_485920(s, g, SELF, 0, &cp);   /* no x87 arithmetic in these bodies (integer code): one copy */
    if (cp.pend) { cp_flush(s, g, &cp); MARK(SELF); }
    return memory;
}
static inline __attribute__((always_inline)) void body_485b20(u8 *s, u8 *g, const uint32_t SELF, const int p24, cp_t *cp) {
    X86C_PROLOGUE_N(0)
        L_485b20: COVX(0x485b20);
        /* 485b20 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 485b21 push ebp */
        const uint32_t t1 = ebp;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 485b22 movzx ebp, word ptr [0x1945e0c] */
        ebp = rd16z(g + (uint32_t)(0x1945e0cu));
        /* 485b29 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 485b2a push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 485b2b lea ebp, [4*ebp + 0x19466a0] */
        ebp = (uint32_t)(4*ebp + 0x19466a0u);
        /* 485b32 mov edi, 0x19466a0 */
        edi = 0x19466a0u;
        /* 485b37 cmp ebp, edi */
        const uint32_t t4 = ebp;
        const uint32_t t5 = edi;
        /* 485b39 jbe 0x485c60 */
        if (t4 <= t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_485c60;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_485b40;
        L_485c60: COVX(0x485c60);
        /* 485c60 pop edi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        edi = t6;
        /* 485c61 pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        /* 485c62 pop ebp */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        ebp = t8;
        /* 485c63 pop ebx */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        ebx = t9;
        /* 485c64 ret  */
        esp += 4;
        goto out;
        L_485b40: COVX(0x485b40);
        /* 485b40 movzx ebx, word ptr [0x1946ab8] */
        ebx = rd16z(g + (uint32_t)(0x1946ab8u));
        /* 485b47 lea ebx, [4*ebx + 0x1946660] */
        ebx = (uint32_t)(4*ebx + 0x1946660u);
        /* 485b4e mov esi, 0x1946660 */
        esi = 0x1946660u;
        /* 485b53 cmp ebx, esi */
        const uint32_t t10 = ebx;
        const uint32_t t11 = esi;
        /* 485b55 jbe 0x485b6c */
        if (t10 <= t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_485b6c;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_485b57;
        L_485b6c: COVX(0x485b6c);
        /* 485b6c movzx ebx, word ptr [0x1de8c2a] */
        ebx = rd16z(g + (uint32_t)(0x1de8c2au));
        /* 485b73 lea ebx, [4*ebx + 0x1de4ee0] */
        ebx = (uint32_t)(4*ebx + 0x1de4ee0u);
        /* 485b7a mov esi, 0x1de4ee0 */
        esi = 0x1de4ee0u;
        /* 485b7f cmp ebx, esi */
        const uint32_t t12 = ebx;
        const uint32_t t13 = esi;
        /* 485b81 jbe 0x485b98 */
        if (t12 <= t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_485b98;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_485b83;
        L_485b57: COVX(0x485b57);
        /* 485b57 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 485b59 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 485b5b push eax */
        const uint32_t t14 = eax;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 485b5c push ecx */
        const uint32_t t15 = ecx;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 485b5d call 0x485850 */
        PAIR(0x485b62u);
        /* 485b62 add esi, 0x4 */
        const uint32_t t16 = (uint32_t)(esi + 0x4u);
        esi = t16;
        /* 485b65 add esp, 0x8 */
        const uint32_t t17 = (uint32_t)(esp + 0x8u);
        esp = t17;
        /* 485b68 cmp esi, ebx */
        const uint32_t t18 = esi;
        const uint32_t t19 = ebx;
        /* 485b6a jb 0x485b57 */
        if (t18 < t19) {
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_485b57;
        }
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_485b6c;
        L_485b98: COVX(0x485b98);
        /* 485b98 movzx ebx, word ptr [0x1de944c] */
        ebx = rd16z(g + (uint32_t)(0x1de944cu));
        /* 485b9f lea ebx, [4*ebx + 0x1de6da0] */
        ebx = (uint32_t)(4*ebx + 0x1de6da0u);
        /* 485ba6 mov esi, 0x1de6da0 */
        esi = 0x1de6da0u;
        /* 485bab cmp ebx, esi */
        const uint32_t t20 = ebx;
        const uint32_t t21 = esi;
        /* 485bad jbe 0x485bc5 */
        if (t20 <= t21) {
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_485bc5;
        }
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_485bb0;
        L_485b83: COVX(0x485b83);
        /* 485b83 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 485b85 mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 485b87 push edx */
        const uint32_t t22 = edx;
        esp -= 4; wr32(gp(g, esp), t22);
        /* 485b88 push eax */
        const uint32_t t23 = eax;
        esp -= 4; wr32(gp(g, esp), t23);
        /* 485b89 call 0x485850 */
        PAIR(0x485b8eu);
        /* 485b8e add esi, 0x4 */
        const uint32_t t24 = (uint32_t)(esi + 0x4u);
        esi = t24;
        /* 485b91 add esp, 0x8 */
        const uint32_t t25 = (uint32_t)(esp + 0x8u);
        esp = t25;
        /* 485b94 cmp esi, ebx */
        const uint32_t t26 = esi;
        const uint32_t t27 = ebx;
        /* 485b96 jb 0x485b83 */
        if (t26 < t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_485b83;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_485b98;
        L_485bc5: COVX(0x485bc5);
        /* 485bc5 movzx ebx, word ptr [0x194665c] */
        ebx = rd16z(g + (uint32_t)(0x194665cu));
        /* 485bcc lea ebx, [4*ebx + 0x1945e18] */
        ebx = (uint32_t)(4*ebx + 0x1945e18u);
        /* 485bd3 mov esi, 0x1945e18 */
        esi = 0x1945e18u;
        /* 485bd8 cmp ebx, esi */
        const uint32_t t28 = ebx;
        const uint32_t t29 = esi;
        /* 485bda jbe 0x485bf5 */
        if (t28 <= t29) {
        fl_z = (uint32_t)t28 == (uint32_t)t29; fl_s = ((int32_t)(uint32_t)(t28 - t29) < 0);
        goto L_485bf5;
        }
        fl_z = (uint32_t)t28 == (uint32_t)t29; fl_s = ((int32_t)(uint32_t)(t28 - t29) < 0);
        goto L_485bdc;
        L_485bb0: COVX(0x485bb0);
        /* 485bb0 mov ecx, dword ptr [esi] */
        ecx = rd32(gp(g, esi));
        /* 485bb2 mov edx, dword ptr [edi] */
        edx = rd32(gp(g, edi));
        /* 485bb4 push ecx */
        const uint32_t t30 = ecx;
        esp -= 4; wr32(gp(g, esp), t30);
        /* 485bb5 push edx */
        const uint32_t t31 = edx;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 485bb6 call 0x485850 */
        PAIR(0x485bbbu);
        /* 485bbb add esi, 0x4 */
        const uint32_t t32 = (uint32_t)(esi + 0x4u);
        esi = t32;
        /* 485bbe add esp, 0x8 */
        const uint32_t t33 = (uint32_t)(esp + 0x8u);
        esp = t33;
        /* 485bc1 cmp esi, ebx */
        const uint32_t t34 = esi;
        const uint32_t t35 = ebx;
        /* 485bc3 jb 0x485bb0 */
        if (t34 < t35) {
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_485bb0;
        }
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_485bc5;
        L_485bf5: COVX(0x485bf5);
        /* 485bf5 movzx ebx, word ptr [0x1946ac0] */
        ebx = rd16z(g + (uint32_t)(0x1946ac0u));
        /* 485bfc lea ebx, [4*ebx + 0x19468b8] */
        ebx = (uint32_t)(4*ebx + 0x19468b8u);
        /* 485c03 mov esi, 0x19468b8 */
        esi = 0x19468b8u;
        /* 485c08 cmp ebx, esi */
        const uint32_t t36 = ebx;
        const uint32_t t37 = esi;
        /* 485c0a jbe 0x485c25 */
        if (t36 <= t37) {
        fl_z = (uint32_t)t36 == (uint32_t)t37; fl_s = ((int32_t)(uint32_t)(t36 - t37) < 0);
        goto L_485c25;
        }
        fl_z = (uint32_t)t36 == (uint32_t)t37; fl_s = ((int32_t)(uint32_t)(t36 - t37) < 0);
        goto L_485c0c;
        L_485bdc: COVX(0x485bdc);
        /* 485bdc lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_485be0;
        L_485c25: COVX(0x485c25);
        /* 485c25 movzx ebx, word ptr [0x1946abc] */
        ebx = rd16z(g + (uint32_t)(0x1946abcu));
        /* 485c2c lea ebx, [4*ebx + 0x1946618] */
        ebx = (uint32_t)(4*ebx + 0x1946618u);
        /* 485c33 mov esi, 0x1946618 */
        esi = 0x1946618u;
        /* 485c38 cmp ebx, esi */
        const uint32_t t38 = ebx;
        const uint32_t t39 = esi;
        /* 485c3a jbe 0x485c55 */
        if (t38 <= t39) {
        fl_z = (uint32_t)t38 == (uint32_t)t39; fl_s = ((int32_t)(uint32_t)(t38 - t39) < 0);
        goto L_485c55;
        }
        fl_z = (uint32_t)t38 == (uint32_t)t39; fl_s = ((int32_t)(uint32_t)(t38 - t39) < 0);
        goto L_485c3c;
        L_485c0c: COVX(0x485c0c);
        /* 485c0c lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_485c10;
        L_485be0: COVX(0x485be0);
        /* 485be0 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 485be2 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 485be4 push eax */
        const uint32_t t40 = eax;
        esp -= 4; wr32(gp(g, esp), t40);
        /* 485be5 push ecx */
        const uint32_t t41 = ecx;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 485be6 call 0x485850 */
        PAIR(0x485bebu);
        /* 485beb add esi, 0x4 */
        const uint32_t t42 = (uint32_t)(esi + 0x4u);
        esi = t42;
        /* 485bee add esp, 0x8 */
        const uint32_t t43 = (uint32_t)(esp + 0x8u);
        esp = t43;
        /* 485bf1 cmp esi, ebx */
        const uint32_t t44 = esi;
        const uint32_t t45 = ebx;
        /* 485bf3 jb 0x485be0 */
        if (t44 < t45) {
        fl_z = (uint32_t)t44 == (uint32_t)t45; fl_s = ((int32_t)(uint32_t)(t44 - t45) < 0);
        goto L_485be0;
        }
        fl_z = (uint32_t)t44 == (uint32_t)t45; fl_s = ((int32_t)(uint32_t)(t44 - t45) < 0);
        goto L_485bf5;
        L_485c55: COVX(0x485c55);
        /* 485c55 add edi, 0x4 */
        const uint32_t t46 = (uint32_t)(edi + 0x4u);
        edi = t46;
        /* 485c58 cmp edi, ebp */
        const uint32_t t47 = edi;
        const uint32_t t48 = ebp;
        /* 485c5a jb 0x485b40 */
        if (t47 < t48) {
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_485b40;
        }
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_485c60;
        L_485c3c: COVX(0x485c3c);
        /* 485c3c lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_485c40;
        L_485c10: COVX(0x485c10);
        /* 485c10 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 485c12 mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 485c14 push edx */
        const uint32_t t49 = edx;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 485c15 push eax */
        const uint32_t t50 = eax;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 485c16 call 0x485850 */
        PAIR(0x485c1bu);
        /* 485c1b add esi, 0x4 */
        const uint32_t t51 = (uint32_t)(esi + 0x4u);
        esi = t51;
        /* 485c1e add esp, 0x8 */
        const uint32_t t52 = (uint32_t)(esp + 0x8u);
        esp = t52;
        /* 485c21 cmp esi, ebx */
        const uint32_t t53 = esi;
        const uint32_t t54 = ebx;
        /* 485c23 jb 0x485c10 */
        if (t53 < t54) {
        fl_z = (uint32_t)t53 == (uint32_t)t54; fl_s = ((int32_t)(uint32_t)(t53 - t54) < 0);
        goto L_485c10;
        }
        fl_z = (uint32_t)t53 == (uint32_t)t54; fl_s = ((int32_t)(uint32_t)(t53 - t54) < 0);
        goto L_485c25;
        L_485c40: COVX(0x485c40);
        /* 485c40 mov ecx, dword ptr [esi] */
        ecx = rd32(gp(g, esi));
        /* 485c42 mov edx, dword ptr [edi] */
        edx = rd32(gp(g, edi));
        /* 485c44 push ecx */
        const uint32_t t55 = ecx;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 485c45 push edx */
        const uint32_t t56 = edx;
        esp -= 4; wr32(gp(g, esp), t56);
        /* 485c46 call 0x485850 */
        PAIR(0x485c4bu);
        /* 485c4b add esi, 0x4 */
        const uint32_t t57 = (uint32_t)(esi + 0x4u);
        esi = t57;
        /* 485c4e add esp, 0x8 */
        const uint32_t t58 = (uint32_t)(esp + 0x8u);
        esp = t58;
        /* 485c51 cmp esi, ebx */
        const uint32_t t59 = esi;
        const uint32_t t60 = ebx;
        /* 485c53 jb 0x485c40 */
        if (t59 < t60) {
        fl_z = (uint32_t)t59 == (uint32_t)t60; fl_s = ((int32_t)(uint32_t)(t59 - t60) < 0);
        goto L_485c40;
        }
        fl_z = (uint32_t)t59 == (uint32_t)t60; fl_s = ((int32_t)(uint32_t)(t59 - t60) < 0);
        goto L_485c55;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline)) void *nat_485b20(void *state, uint32_t pc, void *memory) {   /* 6 pair-test call sites */
    (void)pc;
    const uint32_t SELF = 0x485B20U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    cp_t cp = {(sa2v_coll_nat & 2) != 0, (sa2v_coll_nat & 4) != 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    body_485b20(s, g, SELF, 0, &cp);   /* no x87 arithmetic in these bodies (integer code): one copy */
    if (cp.pend) { cp_flush(s, g, &cp); MARK(SELF); }
    return memory;
}
static inline __attribute__((always_inline)) void body_485c70(u8 *s, u8 *g, const uint32_t SELF, const int p24, cp_t *cp) {
    X86C_PROLOGUE_N(0)
        L_485c70: COVX(0x485c70);
        /* 485c70 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 485c71 mov ax, word ptr [0x1946abc] */
        eax = (eax & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1946abcu))) & 0xFFFFu);
        /* 485c77 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 485c78 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 485c79 movzx ecx, ax */
        ecx = (eax & 0xFFFFu);
        /* 485c7c push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 485c7d push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 485c7e lea ecx, [4*ecx + 0x1946614] */
        ecx = (uint32_t)(4*ecx + 0x1946614u);
        /* 485c85 mov edi, 0x1946618 */
        edi = 0x1946618u;
        /* 485c8a mov dword ptr [esp + 0x10], ecx */
        wr32((gp(g, esp) + 0x10), ecx);
        /* 485c8e cmp ecx, edi */
        const uint32_t t5 = ecx;
        const uint32_t t6 = edi;
        /* 485c90 jbe 0x485cca */
        if (t5 <= t6) {
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_485cca;
        }
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_485c92;
        L_485cca: COVX(0x485cca);
        /* 485cca movzx ebp, ax */
        ebp = (eax & 0xFFFFu);
        /* 485ccd lea ebp, [4*ebp + 0x1946618] */
        ebp = (uint32_t)(4*ebp + 0x1946618u);
        /* 485cd4 mov edi, 0x1946618 */
        edi = 0x1946618u;
        /* 485cd9 cmp ebp, edi */
        const uint32_t t7 = ebp;
        const uint32_t t8 = edi;
        /* 485cdb jbe 0x485e00 */
        if (t7 <= t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_485e00;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_485ce1;
        L_485c92: COVX(0x485c92);
        /* 485c92 movzx ebx, ax */
        ebx = (eax & 0xFFFFu);
        /* 485c95 lea ebp, [edi + 0x4] */
        ebp = (uint32_t)(edi + 0x4u);
        /* 485c98 lea ebx, [4*ebx + 0x1946618] */
        ebx = (uint32_t)(4*ebx + 0x1946618u);
        /* 485c9f mov esi, ebp */
        esi = ebp;
        /* 485ca1 cmp ebp, ebx */
        const uint32_t t9 = ebp;
        const uint32_t t10 = ebx;
        /* 485ca3 jae 0x485cc4 */
        if (t9 >= t10) {
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_485cc4;
        }
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_485ca5;
        L_485e00: COVX(0x485e00);
        /* 485e00 pop edi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        edi = t11;
        /* 485e01 pop esi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        esi = t12;
        /* 485e02 pop ebp */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebp = t13;
        /* 485e03 pop ebx */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebx = t14;
        /* 485e04 pop ecx */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        ecx = t15;
        /* 485e05 ret  */
        esp += 4;
        goto out;
        L_485ce1: COVX(0x485ce1);
        /* 485ce1 movzx ebx, word ptr [0x1de8c2a] */
        ebx = rd16z(g + (uint32_t)(0x1de8c2au));
        /* 485ce8 lea ebx, [4*ebx + 0x1de4ee0] */
        ebx = (uint32_t)(4*ebx + 0x1de4ee0u);
        /* 485cef mov esi, 0x1de4ee0 */
        esi = 0x1de4ee0u;
        /* 485cf4 cmp ebx, esi */
        const uint32_t t16 = ebx;
        const uint32_t t17 = esi;
        /* 485cf6 jbe 0x485d0d */
        if (t16 <= t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_485d0d;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_485cf8;
        L_485cc4: COVX(0x485cc4);
        /* 485cc4 mov edi, ebp */
        edi = ebp;
        /* 485cc6 cmp edi, ecx */
        const uint32_t t18 = edi;
        const uint32_t t19 = ecx;
        /* 485cc8 jb 0x485c92 */
        if (t18 < t19) {
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_485c92;
        }
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_485cca;
        L_485ca5: COVX(0x485ca5);
        /* 485ca5 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 485ca7 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 485ca9 push eax */
        const uint32_t t20 = eax;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 485caa push ecx */
        const uint32_t t21 = ecx;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 485cab call 0x485850 */
        PAIR(0x485cb0u);
        /* 485cb0 add esi, 0x4 */
        const uint32_t t22 = (uint32_t)(esi + 0x4u);
        esi = t22;
        /* 485cb3 add esp, 0x8 */
        const uint32_t t23 = (uint32_t)(esp + 0x8u);
        esp = t23;
        /* 485cb6 cmp esi, ebx */
        const uint32_t t24 = esi;
        const uint32_t t25 = ebx;
        /* 485cb8 jb 0x485ca5 */
        if (t24 < t25) {
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_485ca5;
        }
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_485cba;
        L_485d0d: COVX(0x485d0d);
        /* 485d0d movzx ebx, word ptr [0x1de944c] */
        ebx = rd16z(g + (uint32_t)(0x1de944cu));
        /* 485d14 lea ebx, [4*ebx + 0x1de6da0] */
        ebx = (uint32_t)(4*ebx + 0x1de6da0u);
        /* 485d1b mov esi, 0x1de6da0 */
        esi = 0x1de6da0u;
        /* 485d20 cmp ebx, esi */
        const uint32_t t26 = ebx;
        const uint32_t t27 = esi;
        /* 485d22 jbe 0x485d39 */
        if (t26 <= t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_485d39;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_485d24;
        L_485cf8: COVX(0x485cf8);
        /* 485cf8 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 485cfa mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 485cfc push edx */
        const uint32_t t28 = edx;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 485cfd push eax */
        const uint32_t t29 = eax;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 485cfe call 0x485850 */
        PAIR(0x485d03u);
        /* 485d03 add esi, 0x4 */
        const uint32_t t30 = (uint32_t)(esi + 0x4u);
        esi = t30;
        /* 485d06 add esp, 0x8 */
        const uint32_t t31 = (uint32_t)(esp + 0x8u);
        esp = t31;
        /* 485d09 cmp esi, ebx */
        const uint32_t t32 = esi;
        const uint32_t t33 = ebx;
        /* 485d0b jb 0x485cf8 */
        if (t32 < t33) {
        fl_z = (uint32_t)t32 == (uint32_t)t33; fl_s = ((int32_t)(uint32_t)(t32 - t33) < 0);
        goto L_485cf8;
        }
        fl_z = (uint32_t)t32 == (uint32_t)t33; fl_s = ((int32_t)(uint32_t)(t32 - t33) < 0);
        goto L_485d0d;
        L_485cba: COVX(0x485cba);
        /* 485cba mov ax, word ptr [0x1946abc] */
        eax = (eax & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1946abcu))) & 0xFFFFu);
        /* 485cc0 mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        goto L_485cc4;
        L_485d39: COVX(0x485d39);
        /* 485d39 movzx ebx, word ptr [0x194665c] */
        ebx = rd16z(g + (uint32_t)(0x194665cu));
        /* 485d40 lea ebx, [4*ebx + 0x1945e18] */
        ebx = (uint32_t)(4*ebx + 0x1945e18u);
        /* 485d47 mov esi, 0x1945e18 */
        esi = 0x1945e18u;
        /* 485d4c cmp ebx, esi */
        const uint32_t t34 = ebx;
        const uint32_t t35 = esi;
        /* 485d4e jbe 0x485d65 */
        if (t34 <= t35) {
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_485d65;
        }
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_485d50;
        L_485d24: COVX(0x485d24);
        /* 485d24 mov ecx, dword ptr [esi] */
        ecx = rd32(gp(g, esi));
        /* 485d26 mov edx, dword ptr [edi] */
        edx = rd32(gp(g, edi));
        /* 485d28 push ecx */
        const uint32_t t36 = ecx;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 485d29 push edx */
        const uint32_t t37 = edx;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 485d2a call 0x485850 */
        PAIR(0x485d2fu);
        /* 485d2f add esi, 0x4 */
        const uint32_t t38 = (uint32_t)(esi + 0x4u);
        esi = t38;
        /* 485d32 add esp, 0x8 */
        const uint32_t t39 = (uint32_t)(esp + 0x8u);
        esp = t39;
        /* 485d35 cmp esi, ebx */
        const uint32_t t40 = esi;
        const uint32_t t41 = ebx;
        /* 485d37 jb 0x485d24 */
        if (t40 < t41) {
        fl_z = (uint32_t)t40 == (uint32_t)t41; fl_s = ((int32_t)(uint32_t)(t40 - t41) < 0);
        goto L_485d24;
        }
        fl_z = (uint32_t)t40 == (uint32_t)t41; fl_s = ((int32_t)(uint32_t)(t40 - t41) < 0);
        goto L_485d39;
        L_485d65: COVX(0x485d65);
        /* 485d65 movzx ebx, word ptr [0x1946ac0] */
        ebx = rd16z(g + (uint32_t)(0x1946ac0u));
        /* 485d6c lea ebx, [4*ebx + 0x19468b8] */
        ebx = (uint32_t)(4*ebx + 0x19468b8u);
        /* 485d73 mov esi, 0x19468b8 */
        esi = 0x19468b8u;
        /* 485d78 cmp ebx, esi */
        const uint32_t t42 = ebx;
        const uint32_t t43 = esi;
        /* 485d7a jbe 0x485d95 */
        if (t42 <= t43) {
        fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
        goto L_485d95;
        }
        fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
        goto L_485d7c;
        L_485d50: COVX(0x485d50);
        /* 485d50 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 485d52 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 485d54 push eax */
        const uint32_t t44 = eax;
        esp -= 4; wr32(gp(g, esp), t44);
        /* 485d55 push ecx */
        const uint32_t t45 = ecx;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 485d56 call 0x485850 */
        PAIR(0x485d5bu);
        /* 485d5b add esi, 0x4 */
        const uint32_t t46 = (uint32_t)(esi + 0x4u);
        esi = t46;
        /* 485d5e add esp, 0x8 */
        const uint32_t t47 = (uint32_t)(esp + 0x8u);
        esp = t47;
        /* 485d61 cmp esi, ebx */
        const uint32_t t48 = esi;
        const uint32_t t49 = ebx;
        /* 485d63 jb 0x485d50 */
        if (t48 < t49) {
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_485d50;
        }
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_485d65;
        L_485d95: COVX(0x485d95);
        /* 485d95 movzx ebx, word ptr [0x19468b0] */
        ebx = rd16z(g + (uint32_t)(0x19468b0u));
        /* 485d9c lea ebx, [4*ebx + 0x1946ac8] */
        ebx = (uint32_t)(4*ebx + 0x1946ac8u);
        /* 485da3 mov esi, 0x1946ac8 */
        esi = 0x1946ac8u;
        /* 485da8 cmp ebx, esi */
        const uint32_t t50 = ebx;
        const uint32_t t51 = esi;
        /* 485daa jbe 0x485dc5 */
        if (t50 <= t51) {
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_485dc5;
        }
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_485dac;
        L_485d7c: COVX(0x485d7c);
        /* 485d7c lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_485d80;
        L_485dc5: COVX(0x485dc5);
        /* 485dc5 movzx ebx, word ptr [0x1945e10] */
        ebx = rd16z(g + (uint32_t)(0x1945e10u));
        /* 485dcc lea ebx, [4*ebx + 0x1946cc8] */
        ebx = (uint32_t)(4*ebx + 0x1946cc8u);
        /* 485dd3 mov esi, 0x1946cc8 */
        esi = 0x1946cc8u;
        /* 485dd8 cmp ebx, esi */
        const uint32_t t52 = ebx;
        const uint32_t t53 = esi;
        /* 485dda jbe 0x485df5 */
        if (t52 <= t53) {
        fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
        goto L_485df5;
        }
        fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
        goto L_485ddc;
        L_485dac: COVX(0x485dac);
        /* 485dac lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_485db0;
        L_485d80: COVX(0x485d80);
        /* 485d80 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 485d82 mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 485d84 push edx */
        const uint32_t t54 = edx;
        esp -= 4; wr32(gp(g, esp), t54);
        /* 485d85 push eax */
        const uint32_t t55 = eax;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 485d86 call 0x485850 */
        PAIR(0x485d8bu);
        /* 485d8b add esi, 0x4 */
        const uint32_t t56 = (uint32_t)(esi + 0x4u);
        esi = t56;
        /* 485d8e add esp, 0x8 */
        const uint32_t t57 = (uint32_t)(esp + 0x8u);
        esp = t57;
        /* 485d91 cmp esi, ebx */
        const uint32_t t58 = esi;
        const uint32_t t59 = ebx;
        /* 485d93 jb 0x485d80 */
        if (t58 < t59) {
        fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
        goto L_485d80;
        }
        fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
        goto L_485d95;
        L_485df5: COVX(0x485df5);
        /* 485df5 add edi, 0x4 */
        const uint32_t t60 = (uint32_t)(edi + 0x4u);
        edi = t60;
        /* 485df8 cmp edi, ebp */
        const uint32_t t61 = edi;
        const uint32_t t62 = ebp;
        /* 485dfa jb 0x485ce1 */
        if (t61 < t62) {
        fl_z = (uint32_t)t61 == (uint32_t)t62; fl_s = ((int32_t)(uint32_t)(t61 - t62) < 0);
        goto L_485ce1;
        }
        fl_z = (uint32_t)t61 == (uint32_t)t62; fl_s = ((int32_t)(uint32_t)(t61 - t62) < 0);
        goto L_485e00;
        L_485ddc: COVX(0x485ddc);
        /* 485ddc lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_485de0;
        L_485db0: COVX(0x485db0);
        /* 485db0 mov ecx, dword ptr [esi] */
        ecx = rd32(gp(g, esi));
        /* 485db2 mov edx, dword ptr [edi] */
        edx = rd32(gp(g, edi));
        /* 485db4 push ecx */
        const uint32_t t63 = ecx;
        esp -= 4; wr32(gp(g, esp), t63);
        /* 485db5 push edx */
        const uint32_t t64 = edx;
        esp -= 4; wr32(gp(g, esp), t64);
        /* 485db6 call 0x485850 */
        PAIR(0x485dbbu);
        /* 485dbb add esi, 0x4 */
        const uint32_t t65 = (uint32_t)(esi + 0x4u);
        esi = t65;
        /* 485dbe add esp, 0x8 */
        const uint32_t t66 = (uint32_t)(esp + 0x8u);
        esp = t66;
        /* 485dc1 cmp esi, ebx */
        const uint32_t t67 = esi;
        const uint32_t t68 = ebx;
        /* 485dc3 jb 0x485db0 */
        if (t67 < t68) {
        fl_z = (uint32_t)t67 == (uint32_t)t68; fl_s = ((int32_t)(uint32_t)(t67 - t68) < 0);
        goto L_485db0;
        }
        fl_z = (uint32_t)t67 == (uint32_t)t68; fl_s = ((int32_t)(uint32_t)(t67 - t68) < 0);
        goto L_485dc5;
        L_485de0: COVX(0x485de0);
        /* 485de0 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 485de2 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 485de4 push eax */
        const uint32_t t69 = eax;
        esp -= 4; wr32(gp(g, esp), t69);
        /* 485de5 push ecx */
        const uint32_t t70 = ecx;
        esp -= 4; wr32(gp(g, esp), t70);
        /* 485de6 call 0x485850 */
        PAIR(0x485debu);
        /* 485deb add esi, 0x4 */
        const uint32_t t71 = (uint32_t)(esi + 0x4u);
        esi = t71;
        /* 485dee add esp, 0x8 */
        const uint32_t t72 = (uint32_t)(esp + 0x8u);
        esp = t72;
        /* 485df1 cmp esi, ebx */
        const uint32_t t73 = esi;
        const uint32_t t74 = ebx;
        /* 485df3 jb 0x485de0 */
        if (t73 < t74) {
        fl_z = (uint32_t)t73 == (uint32_t)t74; fl_s = ((int32_t)(uint32_t)(t73 - t74) < 0);
        goto L_485de0;
        }
        fl_z = (uint32_t)t73 == (uint32_t)t74; fl_s = ((int32_t)(uint32_t)(t73 - t74) < 0);
        goto L_485df5;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline)) void *nat_485c70(void *state, uint32_t pc, void *memory) {   /* 7 pair-test call sites */
    (void)pc;
    const uint32_t SELF = 0x485C70U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    cp_t cp = {(sa2v_coll_nat & 2) != 0, (sa2v_coll_nat & 4) != 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    body_485c70(s, g, SELF, 0, &cp);   /* no x87 arithmetic in these bodies (integer code): one copy */
    if (cp.pend) { cp_flush(s, g, &cp); MARK(SELF); }
    return memory;
}
static inline __attribute__((always_inline)) void body_485e10(u8 *s, u8 *g, const uint32_t SELF, const int p24, cp_t *cp) {
    X86C_PROLOGUE_N(0)
        L_485e10: COVX(0x485e10);
        /* 485e10 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 485e11 mov ax, word ptr [0x1de944c] */
        eax = (eax & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de944cu))) & 0xFFFFu);
        /* 485e17 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 485e18 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 485e19 movzx ecx, ax */
        ecx = (eax & 0xFFFFu);
        /* 485e1c push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 485e1d push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 485e1e lea ecx, [4*ecx + 0x1de6d9c] */
        ecx = (uint32_t)(4*ecx + 0x1de6d9cu);
        /* 485e25 mov edi, 0x1de6da0 */
        edi = 0x1de6da0u;
        /* 485e2a mov dword ptr [esp + 0x10], ecx */
        wr32((gp(g, esp) + 0x10), ecx);
        /* 485e2e cmp ecx, edi */
        const uint32_t t5 = ecx;
        const uint32_t t6 = edi;
        /* 485e30 jbe 0x485e6a */
        if (t5 <= t6) {
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_485e6a;
        }
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_485e32;
        L_485e6a: COVX(0x485e6a);
        /* 485e6a movzx ebp, ax */
        ebp = (eax & 0xFFFFu);
        /* 485e6d lea ebp, [4*ebp + 0x1de6da0] */
        ebp = (uint32_t)(4*ebp + 0x1de6da0u);
        /* 485e74 mov edi, 0x1de6da0 */
        edi = 0x1de6da0u;
        /* 485e79 cmp ebp, edi */
        const uint32_t t7 = ebp;
        const uint32_t t8 = edi;
        /* 485e7b jbe 0x485edf */
        if (t7 <= t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_485edf;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_485e7d;
        L_485e32: COVX(0x485e32);
        /* 485e32 movzx ebx, ax */
        ebx = (eax & 0xFFFFu);
        /* 485e35 lea ebp, [edi + 0x4] */
        ebp = (uint32_t)(edi + 0x4u);
        /* 485e38 lea ebx, [4*ebx + 0x1de6da0] */
        ebx = (uint32_t)(4*ebx + 0x1de6da0u);
        /* 485e3f mov esi, ebp */
        esi = ebp;
        /* 485e41 cmp ebp, ebx */
        const uint32_t t9 = ebp;
        const uint32_t t10 = ebx;
        /* 485e43 jae 0x485e64 */
        if (t9 >= t10) {
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_485e64;
        }
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_485e45;
        L_485edf: COVX(0x485edf);
        /* 485edf pop edi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        edi = t11;
        /* 485ee0 pop esi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        esi = t12;
        /* 485ee1 pop ebp */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebp = t13;
        /* 485ee2 pop ebx */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebx = t14;
        /* 485ee3 pop ecx */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        ecx = t15;
        /* 485ee4 ret  */
        esp += 4;
        goto out;
        L_485e7d: COVX(0x485e7d);
        /* 485e7d lea ecx, [ecx] */
        ecx = (uint32_t)(ecx);
        goto L_485e80;
        L_485e64: COVX(0x485e64);
        /* 485e64 mov edi, ebp */
        edi = ebp;
        /* 485e66 cmp edi, ecx */
        const uint32_t t16 = edi;
        const uint32_t t17 = ecx;
        /* 485e68 jb 0x485e32 */
        if (t16 < t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_485e32;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_485e6a;
        L_485e45: COVX(0x485e45);
        /* 485e45 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 485e47 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 485e49 push eax */
        const uint32_t t18 = eax;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 485e4a push ecx */
        const uint32_t t19 = ecx;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 485e4b call 0x485850 */
        PAIR(0x485e50u);
        /* 485e50 add esi, 0x4 */
        const uint32_t t20 = (uint32_t)(esi + 0x4u);
        esi = t20;
        /* 485e53 add esp, 0x8 */
        const uint32_t t21 = (uint32_t)(esp + 0x8u);
        esp = t21;
        /* 485e56 cmp esi, ebx */
        const uint32_t t22 = esi;
        const uint32_t t23 = ebx;
        /* 485e58 jb 0x485e45 */
        if (t22 < t23) {
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        goto L_485e45;
        }
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        goto L_485e5a;
        L_485e80: COVX(0x485e80);
        /* 485e80 movzx ebx, word ptr [0x194665c] */
        ebx = rd16z(g + (uint32_t)(0x194665cu));
        /* 485e87 lea ebx, [4*ebx + 0x1945e18] */
        ebx = (uint32_t)(4*ebx + 0x1945e18u);
        /* 485e8e mov esi, 0x1945e18 */
        esi = 0x1945e18u;
        /* 485e93 cmp ebx, esi */
        const uint32_t t24 = ebx;
        const uint32_t t25 = esi;
        /* 485e95 jbe 0x485eac */
        if (t24 <= t25) {
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_485eac;
        }
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_485e97;
        L_485e5a: COVX(0x485e5a);
        /* 485e5a mov ax, word ptr [0x1de944c] */
        eax = (eax & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de944cu))) & 0xFFFFu);
        /* 485e60 mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        goto L_485e64;
        L_485eac: COVX(0x485eac);
        /* 485eac movzx ebx, word ptr [0x1946ac0] */
        ebx = rd16z(g + (uint32_t)(0x1946ac0u));
        /* 485eb3 lea ebx, [4*ebx + 0x19468b8] */
        ebx = (uint32_t)(4*ebx + 0x19468b8u);
        /* 485eba mov esi, 0x19468b8 */
        esi = 0x19468b8u;
        /* 485ebf cmp ebx, esi */
        const uint32_t t26 = ebx;
        const uint32_t t27 = esi;
        /* 485ec1 jbe 0x485ed8 */
        if (t26 <= t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_485ed8;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_485ec3;
        L_485e97: COVX(0x485e97);
        /* 485e97 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 485e99 mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 485e9b push edx */
        const uint32_t t28 = edx;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 485e9c push eax */
        const uint32_t t29 = eax;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 485e9d call 0x485850 */
        PAIR(0x485ea2u);
        /* 485ea2 add esi, 0x4 */
        const uint32_t t30 = (uint32_t)(esi + 0x4u);
        esi = t30;
        /* 485ea5 add esp, 0x8 */
        const uint32_t t31 = (uint32_t)(esp + 0x8u);
        esp = t31;
        /* 485ea8 cmp esi, ebx */
        const uint32_t t32 = esi;
        const uint32_t t33 = ebx;
        /* 485eaa jb 0x485e97 */
        if (t32 < t33) {
        fl_z = (uint32_t)t32 == (uint32_t)t33; fl_s = ((int32_t)(uint32_t)(t32 - t33) < 0);
        goto L_485e97;
        }
        fl_z = (uint32_t)t32 == (uint32_t)t33; fl_s = ((int32_t)(uint32_t)(t32 - t33) < 0);
        goto L_485eac;
        L_485ed8: COVX(0x485ed8);
        /* 485ed8 add edi, 0x4 */
        const uint32_t t34 = (uint32_t)(edi + 0x4u);
        edi = t34;
        /* 485edb cmp edi, ebp */
        const uint32_t t35 = edi;
        const uint32_t t36 = ebp;
        /* 485edd jb 0x485e80 */
        if (t35 < t36) {
        fl_z = (uint32_t)t35 == (uint32_t)t36; fl_s = ((int32_t)(uint32_t)(t35 - t36) < 0);
        goto L_485e80;
        }
        fl_z = (uint32_t)t35 == (uint32_t)t36; fl_s = ((int32_t)(uint32_t)(t35 - t36) < 0);
        goto L_485edf;
        L_485ec3: COVX(0x485ec3);
        /* 485ec3 mov ecx, dword ptr [esi] */
        ecx = rd32(gp(g, esi));
        /* 485ec5 mov edx, dword ptr [edi] */
        edx = rd32(gp(g, edi));
        /* 485ec7 push ecx */
        const uint32_t t37 = ecx;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 485ec8 push edx */
        const uint32_t t38 = edx;
        esp -= 4; wr32(gp(g, esp), t38);
        /* 485ec9 call 0x485850 */
        PAIR(0x485eceu);
        /* 485ece add esi, 0x4 */
        const uint32_t t39 = (uint32_t)(esi + 0x4u);
        esi = t39;
        /* 485ed1 add esp, 0x8 */
        const uint32_t t40 = (uint32_t)(esp + 0x8u);
        esp = t40;
        /* 485ed4 cmp esi, ebx */
        const uint32_t t41 = esi;
        const uint32_t t42 = ebx;
        /* 485ed6 jb 0x485ec3 */
        if (t41 < t42) {
        fl_z = (uint32_t)t41 == (uint32_t)t42; fl_s = ((int32_t)(uint32_t)(t41 - t42) < 0);
        goto L_485ec3;
        }
        fl_z = (uint32_t)t41 == (uint32_t)t42; fl_s = ((int32_t)(uint32_t)(t41 - t42) < 0);
        goto L_485ed8;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline)) void *nat_485e10(void *state, uint32_t pc, void *memory) {   /* 3 pair-test call sites */
    (void)pc;
    const uint32_t SELF = 0x485E10U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    cp_t cp = {(sa2v_coll_nat & 2) != 0, (sa2v_coll_nat & 4) != 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    body_485e10(s, g, SELF, 0, &cp);   /* no x87 arithmetic in these bodies (integer code): one copy */
    if (cp.pend) { cp_flush(s, g, &cp); MARK(SELF); }
    return memory;
}
static inline __attribute__((always_inline)) void body_485ef0(u8 *s, u8 *g, const uint32_t SELF, const int p24, cp_t *cp) {
    X86C_PROLOGUE_N(0)
        L_485ef0: COVX(0x485ef0);
        /* 485ef0 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 485ef1 push ebp */
        const uint32_t t1 = ebp;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 485ef2 movzx ebp, word ptr [0x194665c] */
        ebp = rd16z(g + (uint32_t)(0x194665cu));
        /* 485ef9 lea ebp, [4*ebp + 0x1945e18] */
        ebp = (uint32_t)(4*ebp + 0x1945e18u);
        /* 485f00 mov ebx, 0x1945e18 */
        ebx = 0x1945e18u;
        /* 485f05 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 485f06 push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 485f07 cmp ebp, ebx */
        const uint32_t t4 = ebp;
        const uint32_t t5 = ebx;
        /* 485f09 jbe 0x485f43 */
        if (t4 <= t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_485f43;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_485f0b;
        L_485f43: COVX(0x485f43);
        /* 485f43 pop edi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        edi = t6;
        /* 485f44 pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        /* 485f45 pop ebp */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        ebp = t8;
        /* 485f46 pop ebx */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        ebx = t9;
        /* 485f47 ret  */
        esp += 4;
        goto out;
        L_485f0b: COVX(0x485f0b);
        /* 485f0b jmp 0x485f10 */
        goto L_485f10;
        L_485f10: COVX(0x485f10);
        /* 485f10 movzx edi, word ptr [0x1946ac0] */
        edi = rd16z(g + (uint32_t)(0x1946ac0u));
        /* 485f17 lea edi, [4*edi + 0x19468b8] */
        edi = (uint32_t)(4*edi + 0x19468b8u);
        /* 485f1e mov esi, 0x19468b8 */
        esi = 0x19468b8u;
        /* 485f23 cmp edi, esi */
        const uint32_t t10 = edi;
        const uint32_t t11 = esi;
        /* 485f25 jbe 0x485f3c */
        if (t10 <= t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_485f3c;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_485f27;
        L_485f3c: COVX(0x485f3c);
        /* 485f3c add ebx, 0x4 */
        const uint32_t t12 = (uint32_t)(ebx + 0x4u);
        ebx = t12;
        /* 485f3f cmp ebx, ebp */
        const uint32_t t13 = ebx;
        const uint32_t t14 = ebp;
        /* 485f41 jb 0x485f10 */
        if (t13 < t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_485f10;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_485f43;
        L_485f27: COVX(0x485f27);
        /* 485f27 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 485f29 mov ecx, dword ptr [ebx] */
        ecx = rd32(gp(g, ebx));
        /* 485f2b push eax */
        const uint32_t t15 = eax;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 485f2c push ecx */
        const uint32_t t16 = ecx;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 485f2d call 0x485850 */
        PAIR(0x485f32u);
        /* 485f32 add esi, 0x4 */
        const uint32_t t17 = (uint32_t)(esi + 0x4u);
        esi = t17;
        /* 485f35 add esp, 0x8 */
        const uint32_t t18 = (uint32_t)(esp + 0x8u);
        esp = t18;
        /* 485f38 cmp esi, edi */
        const uint32_t t19 = esi;
        const uint32_t t20 = edi;
        /* 485f3a jb 0x485f27 */
        if (t19 < t20) {
        fl_z = (uint32_t)t19 == (uint32_t)t20; fl_s = ((int32_t)(uint32_t)(t19 - t20) < 0);
        goto L_485f27;
        }
        fl_z = (uint32_t)t19 == (uint32_t)t20; fl_s = ((int32_t)(uint32_t)(t19 - t20) < 0);
        goto L_485f3c;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline)) void *nat_485ef0(void *state, uint32_t pc, void *memory) {   /* 1 pair-test call sites */
    (void)pc;
    const uint32_t SELF = 0x485EF0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    cp_t cp = {(sa2v_coll_nat & 2) != 0, (sa2v_coll_nat & 4) != 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    body_485ef0(s, g, SELF, 0, &cp);   /* no x87 arithmetic in these bodies (integer code): one copy */
    if (cp.pend) { cp_flush(s, g, &cp); MARK(SELF); }
    return memory;
}
static inline __attribute__((always_inline)) void body_485f50(u8 *s, u8 *g, const uint32_t SELF, const int p24, cp_t *cp) {
    X86C_PROLOGUE_N(0)
        L_485f50: COVX(0x485f50);
        /* 485f50 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 485f51 movzx eax, word ptr [0x1946ac0] */
        eax = rd16z(g + (uint32_t)(0x1946ac0u));
        /* 485f58 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 485f59 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 485f5a push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 485f5b push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 485f5c lea eax, [4*eax + 0x19468b4] */
        eax = (uint32_t)(4*eax + 0x19468b4u);
        /* 485f63 mov edi, 0x19468b8 */
        edi = 0x19468b8u;
        /* 485f68 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 485f6c cmp eax, edi */
        const uint32_t t5 = eax;
        const uint32_t t6 = edi;
        /* 485f6e jbe 0x485fa6 */
        if (t5 <= t6) {
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_485fa6;
        }
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_485f70;
        L_485fa6: COVX(0x485fa6);
        /* 485fa6 pop edi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        edi = t7;
        /* 485fa7 pop esi */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        esi = t8;
        /* 485fa8 pop ebp */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        ebp = t9;
        /* 485fa9 pop ebx */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        ebx = t10;
        /* 485faa pop ecx */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        ecx = t11;
        /* 485fab ret  */
        esp += 4;
        goto out;
        L_485f70: COVX(0x485f70);
        /* 485f70 movzx ebx, word ptr [0x1946ac0] */
        ebx = rd16z(g + (uint32_t)(0x1946ac0u));
        /* 485f77 lea ebp, [edi + 0x4] */
        ebp = (uint32_t)(edi + 0x4u);
        /* 485f7a lea ebx, [4*ebx + 0x19468b8] */
        ebx = (uint32_t)(4*ebx + 0x19468b8u);
        /* 485f81 mov esi, ebp */
        esi = ebp;
        /* 485f83 cmp ebp, ebx */
        const uint32_t t12 = ebp;
        const uint32_t t13 = ebx;
        /* 485f85 jae 0x485fa0 */
        if (t12 >= t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_485fa0;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_485f87;
        L_485fa0: COVX(0x485fa0);
        /* 485fa0 mov edi, ebp */
        edi = ebp;
        /* 485fa2 cmp edi, eax */
        const uint32_t t14 = edi;
        const uint32_t t15 = eax;
        /* 485fa4 jb 0x485f70 */
        if (t14 < t15) {
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_485f70;
        }
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_485fa6;
        L_485f87: COVX(0x485f87);
        /* 485f87 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 485f89 mov ecx, dword ptr [edi] */
        ecx = rd32(gp(g, edi));
        /* 485f8b push eax */
        const uint32_t t16 = eax;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 485f8c push ecx */
        const uint32_t t17 = ecx;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 485f8d call 0x485850 */
        PAIR(0x485f92u);
        /* 485f92 add esi, 0x4 */
        const uint32_t t18 = (uint32_t)(esi + 0x4u);
        esi = t18;
        /* 485f95 add esp, 0x8 */
        const uint32_t t19 = (uint32_t)(esp + 0x8u);
        esp = t19;
        /* 485f98 cmp esi, ebx */
        const uint32_t t20 = esi;
        const uint32_t t21 = ebx;
        /* 485f9a jb 0x485f87 */
        if (t20 < t21) {
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_485f87;
        }
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_485f9c;
        L_485f9c: COVX(0x485f9c);
        /* 485f9c mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        goto L_485fa0;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline)) void *nat_485f50(void *state, uint32_t pc, void *memory) {   /* 1 pair-test call sites */
    (void)pc;
    const uint32_t SELF = 0x485F50U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    cp_t cp = {(sa2v_coll_nat & 2) != 0, (sa2v_coll_nat & 4) != 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    body_485f50(s, g, SELF, 0, &cp);   /* no x87 arithmetic in these bodies (integer code): one copy */
    if (cp.pend) { cp_flush(s, g, &cp); MARK(SELF); }
    return memory;
}
static inline __attribute__((always_inline)) void body_485fd0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_485fd0: COVX(0x485fd0);
        /* 485fd0 mov dx, word ptr [0x1de8c2a] */
        edx = (edx & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de8c2au))) & 0xFFFFu);
        /* 485fd7 xor eax, eax */
        eax = 0u;
        /* 485fd9 mov word ptr [0x1946ab8], ax */
        wr16(g + (uint32_t)(0x1946ab8u), (eax & 0xFFFFu));
        /* 485fdf mov ax, word ptr [0x1de944c] */
        eax = (eax & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de944cu))) & 0xFFFFu);
        /* 485fe5 xor ecx, ecx */
        ecx = 0u;
        /* 485fe7 mov word ptr [0x1de4ec8], dx */
        wr16(g + (uint32_t)(0x1de4ec8u), (edx & 0xFFFFu));
        /* 485fee xor edx, edx */
        edx = 0u;
        /* 485ff0 mov word ptr [0x1de944a], ax */
        wr16(g + (uint32_t)(0x1de944au), (eax & 0xFFFFu));
        /* 485ff6 xor eax, eax */
        eax = 0u;
        /* 485ff8 mov word ptr [0x1945e0c], cx */
        wr16(g + (uint32_t)(0x1945e0cu), (ecx & 0xFFFFu));
        /* 485fff mov word ptr [0x1de8c2a], cx */
        wr16(g + (uint32_t)(0x1de8c2au), (ecx & 0xFFFFu));
        /* 486006 mov word ptr [0x1de944c], dx */
        wr16(g + (uint32_t)(0x1de944cu), (edx & 0xFFFFu));
        /* 48600d mov word ptr [0x194665c], ax */
        wr16(g + (uint32_t)(0x194665cu), (eax & 0xFFFFu));
        /* 486013 mov word ptr [0x1946ac0], cx */
        wr16(g + (uint32_t)(0x1946ac0u), (ecx & 0xFFFFu));
        /* 48601a mov word ptr [0x19468b0], dx */
        wr16(g + (uint32_t)(0x19468b0u), (edx & 0xFFFFu));
        /* 486021 mov word ptr [0x1945e10], ax */
        wr16(g + (uint32_t)(0x1945e10u), (eax & 0xFFFFu));
        /* 486027 mov word ptr [0x1946658], cx */
        wr16(g + (uint32_t)(0x1946658u), (ecx & 0xFFFFu));
        /* 48602e mov word ptr [0x1946abc], dx */
        wr16(g + (uint32_t)(0x1946abcu), (edx & 0xFFFFu));
        /* 486035 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline)) void *nat_485fd0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x485FD0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_485fd0(s, g, SELF, 0);   /* integer code only: one copy */
    return memory;
}
static inline __attribute__((always_inline)) void body_486190(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int job, const uint32_t pw) {
    /* coll_job (sa2v_colljob.c): job = 1 runs on the worker with the matrix stack words [0x1A557FC] / [0x267053C] / [0x2670588] at the
     * worker's private copies pw / pw + 4 / pw + 8 (its private matrix storage), so the push / pop below is the guest's own, privately */
    const uint32_t MSP_ = job ? pw : 0x1a557fcu, MLO_ = job ? pw + 4u : 0x267053cu, MHI_ = job ? pw + 8u : 0x2670588u;
    X86C_PROLOGUE_N(0)
        L_486190: COVX(0x486190);
        /* 486190 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 486191 xor eax, eax */
        eax = 0u;
        /* 486193 or ecx, -0x1 */
        const uint32_t t1 = (uint32_t)(ecx | 0xffffffffu);
        ecx = t1;
        /* 486196 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 486197 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + MSP_);
        /* 48619d mov dword ptr [0x19468a0], eax */
        wr32(g + (uint32_t)(0x19468a0u), eax);
        /* 4861a2 mov dword ptr [0x19468a4], eax */
        wr32(g + (uint32_t)(0x19468a4u), eax);
        /* 4861a7 xor edx, edx */
        edx = 0u;
        /* 4861a9 mov dword ptr [0x1de6fa0], eax */
        wr32(g + (uint32_t)(0x1de6fa0u), eax);
        /* 4861ae mov dword ptr [0x1de8c40], eax */
        wr32(g + (uint32_t)(0x1de8c40u), eax);
        /* 4861b3 mov dword ptr [0x1de5100], eax */
        wr32(g + (uint32_t)(0x1de5100u), eax);
        /* 4861b8 mov dword ptr [0x1de46c0], eax */
        wr32(g + (uint32_t)(0x1de46c0u), eax);
        /* 4861bd mov dword ptr [0x19468a8], ecx */
        wr32(g + (uint32_t)(0x19468a8u), ecx);
        /* 4861c3 mov dword ptr [0x19468ac], ecx */
        wr32(g + (uint32_t)(0x19468acu), ecx);
        /* 4861c9 xor ecx, ecx */
        ecx = 0u;
        /* 4861cb lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 4861ce push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 4861cf mov word ptr [0x1de46b8], cx */
        wr16(g + (uint32_t)(0x1de46b8u), (ecx & 0xFFFFu));
        /* 4861d6 mov word ptr [0x1de8c28], dx */
        wr16(g + (uint32_t)(0x1de8c28u), (edx & 0xFFFFu));
        /* 4861dd mov word ptr [0x1de50e0], cx */
        wr16(g + (uint32_t)(0x1de50e0u), (ecx & 0xFFFFu));
        /* 4861e4 mov word ptr [0x1de9448], dx */
        wr16(g + (uint32_t)(0x1de9448u), (edx & 0xFFFFu));
        /* 4861eb cmp eax, dword ptr [0x2670588] */
        const uint32_t t4 = eax;
        const uint32_t t5 = rd32(g + MHI_);
        /* 4861f1 ja 0x486201 */
        if (t4 > t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_486201;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_4861f3;
        L_486201: COVX(0x486201);
        /* 486201 call 0x485920 */
        CALL(nat_485920, 0x485920u, 0x486206u, 0, 0);
        /* 486206 call 0x485b20 */
        CALL(nat_485b20, 0x485b20u, 0x48620bu, 0, 0);
        /* 48620b call 0x485c70 */
        CALL(nat_485c70, 0x485c70u, 0x486210u, 0, 0);
        /* 486210 call 0x485e10 */
        CALL(nat_485e10, 0x485e10u, 0x486215u, 0, 0);
        /* 486215 call 0x485ef0 */
        CALL(nat_485ef0, 0x485ef0u, 0x48621au, 0, 0);
        /* 48621a call 0x485f50 */
        CALL(nat_485f50, 0x485f50u, 0x48621fu, 0, 0);
        /* 48621f mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + MSP_);
        /* 486224 add eax, -0x30 */
        const uint32_t t6 = (uint32_t)(eax + 0xffffffd0u);
        eax = t6;
        /* 486227 cmp eax, dword ptr [0x267053c] */
        const uint32_t t7 = eax;
        const uint32_t t8 = rd32(g + MLO_);
        /* 48622d jb 0x486234 */
        if (t7 < t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_486234;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_48622f;
        L_4861f3: COVX(0x4861f3);
        /* 4861f3 mov ecx, 0xc */
        ecx = 0xcu;
        /* 4861f8 mov edi, eax */
        edi = eax;
        /* 4861fa rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 4861fc mov dword ptr [0x1a557fc], eax */
        wr32(g + MSP_, eax);
        goto L_486201;
        L_486234: COVX(0x486234);
        /* 486234 call 0x485fd0 */
        CALL(nat_485fd0, 0x485fd0u, 0x486239u, 0, 0);
        /* 486239 pop edi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        edi = t9;
        /* 48623a pop esi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        esi = t10;
        /* 48623b pop ecx */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        ecx = t11;
        /* 48623c ret  */
        esp += 4;
        goto out;
        L_48622f: COVX(0x48622f);
        /* 48622f mov dword ptr [0x1a557fc], eax */
        wr32(g + MSP_, eax);
        goto L_486234;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline)) void *nat_486190(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x486190U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_486190(s, g, SELF, 0, 0, 0);   /* integer code only: one copy */
    return memory;
}
/* coll_job (sa2v_colljob.c): the same body on the worker's private state and guest stack; pw = the private copies of the three matrix
 * stack words (sa2v_colljob.c sets them up at the post). Responses on the worker: sa2v_collresp.c cj_resp_worker. */
__attribute__((noinline)) void sa2v_cj_body(void *state, void *memory, uint32_t pw) {
    body_486190((u8 *)state, (u8 *)memory, 0x486190U, 0, 1, pw);
}
static inline __attribute__((always_inline)) void *run_486190(void *state, uint32_t pc, void *memory) {
    if (!(sa2v_coll_nat & 1)) return tsx_486190(state, pc, memory);
    return nat_486190(state, pc, memory);
}
/* coll_job (sa2v_colljob.c, linked with this file): main hands every call to sa2v_cj_call, which posts the job (1), or runs the
 * inline original through cj_inline (2 / fallbacks), or returns 0 (the original runs here). */
int sa2v_coll_job = 1;   /* default on (Vita 2026-11-15, join 1: AM +6.9 %, SH +5.7 %, DC +8.5 %, verify 0 bad); run.cfg coll_job=0 turns it off */
int sa2v_cj_call(void *state, uint32_t pc, void *memory, void *(*inl)(void *, uint32_t, void *), void **ret) __attribute__((weak));   /* builds without sa2v_colljob.c link as before */
static __attribute__((noinline)) void *cj_inline(void *state, uint32_t pc, void *memory) { return run_486190(state, pc, memory); }
void *sub_486190(void *state, uint32_t pc, void *memory) {
    HOC_TICK(state, memory); CT_WRAP(run_486190);   /* host-only trace (empty on the Vita); HOC_TICK: hunt-obj census (empty on the Vita) */
    if (__builtin_expect(sa2v_coll_job != 0, 0) && sa2v_cj_call && (sa2v_coll_nat & 1)) { void *r; if (sa2v_cj_call(state, pc, memory, cj_inline, &r)) return r; }
    return run_486190(state, pc, memory);
}
