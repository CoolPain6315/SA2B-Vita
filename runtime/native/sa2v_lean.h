/* Lean PC24 rounding for the generated / hand-written natives (branch lean-round, 2026-11-21; docs/LEAN_ROUND.md).
 *
 * The exact helper r24() of every native (a copy per file) tests the double's exponent field on the integer side:
 * `vmov r, s; ubfx; sub; cmp; bhi` per x87 operation. On the in-order Cortex-A9 the `vmov r, s` waits for the VFP result of
 * the operation before it and blocks the integer pipe (no VFP / integer overlap): about 1 in 4 samples of the hot natives'
 * rounding windows (docs/LEAN_ROUND.md section 1). The lean form is the plain conversion pair `(double)(float)(x)`, which GCC
 * narrows to ONE float operation (vadd/vsub/vmul/vdiv.f32 or vmla.f32; -ffp-contract=off keeps it unfused), with no integer-side test.
 *
 * Exactness (docs/LEAN_ROUND.md section 2, host proof in runtime/tests/test_lean_round.c): the plain conversion equals the
 * helper bit for bit for every |v| in [2^-126, 2^128 - 2^103) and for +-0 / +-inf; below 2^-126 it is equal when the float
 * conversion is exact; everywhere else it raises the VFP's cumulative OFC (overflow) or UFC (underflow, inexact) flag. The
 * only value class outside the flag rule is a NaN input with payload bits below float's resolution. So "no OFC / UFC raised
 * during a call" proves that the call's roundings were the helper's.
 *
 * Switch: run.cfg `fastr24=` (live: ab_live=fastr24=0/1). 0 = the exact helper (default; the code path is the unchanged one),
 * bit 1 = every opted-in group, bits 2.. = single groups (LEAN_G_*), bit 16 (LEAN_CHK) = per-call flag check with counters
 * (diagnostic: clears and restores the call-level OFC/UFC, costs two FPSCR accesses per native call). Host: env SA2V_FASTR24.
 * Opted-in natives take p24 = 2 for "PC24, lean" (0 = PC53 / no rounding, 1 = PC24 exact helper); every use of p24 as a
 * boolean (`p24 ? ...`) stays right, R() selects on the value. */
#ifndef SA2V_LEAN_H
#define SA2V_LEAN_H
#include <stdint.h>
#include <stdlib.h>

enum {
    LEAN_ALL = 1, LEAN_G_SET = 2, LEAN_G_OBJ = 4, LEAN_G_LAND = 8, LEAN_G_CAM = 16, LEAN_G_HUNT = 32, LEAN_G_SHADOW = 64,
    LEAN_G_PART = 128, LEAN_G_COLL2 = 256, LEAN_G_DLJOB = 512, LEAN_G_STAGE = 1024, LEAN_G_N = 11,
    LEAN_CHK = 0x10000
};
/* weak definitions: the Vita build has the strong ones in sa2v_lean.c, the host difftests link the natives alone */
__attribute__((weak)) int sa2v_fastr24 = 0;
__attribute__((weak)) volatile uint32_t sa2v_lean_calls[LEAN_G_N] = {0};    /* LEAN_CHK: lean calls per group (log2 of the group bit) */
__attribute__((weak)) volatile uint32_t sa2v_lean_trips[LEAN_G_N] = {0};    /* LEAN_CHK: calls that raised OFC / UFC */
__attribute__((weak)) volatile uint32_t sa2v_lean_redo[LEAN_G_N] = {0};     /* groups with an exact redo (pure natives): redone calls */
#define LEAN_ON(g) ((sa2v_fastr24 & ((g) | LEAN_ALL)) != 0)
#define LEAN_GI(g) (__builtin_ctz((unsigned)(g)) - 1)   /* LEAN_G_SET = 2 -> 0 */

/* rounding of one x87 result: 0 = PC53 (kept double), 1 = PC24 exact helper r24(x) of the including file, 2 = PC24 lean.
 * Host difftests only: SA2V_LEAN_MUT=1 flips the last mantissa bit of every lean result (a mutant the difftests must catch, which
 * also proves the lean path is the one running), and sa2v_lean_hostcalls counts lean roundings. */
#ifndef __arm__
#include <string.h>
__attribute__((weak)) int sa2v_lean_mut = 0;
__attribute__((weak)) uint64_t sa2v_lean_hostcalls = 0;
static inline double lean_round_host(double v) {
    float f = (float)v; sa2v_lean_hostcalls++;
    if (__builtin_expect(sa2v_lean_mut, 0)) { uint32_t u; memcpy(&u, &f, 4); if ((u & 0x7F800000u) != 0x7F800000u && (u << 1)) { u ^= 1; memcpy(&f, &u, 4); } }
    return (double)f;
}
#define LEAN_R(p24, x) ((p24) == 2 ? lean_round_host(x) : (p24) ? r24(x) : (x))
#else
#define LEAN_R(p24, x) ((p24) == 2 ? (double)(float)(x) : (p24) ? r24(x) : (x))
#endif

/* the VFP's cumulative overflow / underflow flags (host: MXCSR OE / UE) */
#if defined(__arm__)
#define LEAN_FM 0x0Cu
static inline uint32_t lean_csr(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void lean_setcsr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
#else
#include <xmmintrin.h>
#define LEAN_FM 0x18u
static inline uint32_t lean_csr(void) { __asm__ volatile("" ::: "memory"); const uint32_t f = _mm_getcsr(); __asm__ volatile("" ::: "memory"); return f; }
static inline void lean_setcsr(uint32_t f) { __asm__ volatile("" ::: "memory"); _mm_setcsr(f); __asm__ volatile("" ::: "memory"); }
#endif

/* per-call check (LEAN_CHK): clear the call-level flags, run, test, merge the caller's flags back */
#define LEAN_ENTER(g) \
    const int lean_chk_ = (sa2v_fastr24 & LEAN_CHK) != 0; uint32_t lean_c0_ = 0; \
    if (__builtin_expect(lean_chk_, 0)) { lean_c0_ = lean_csr(); lean_setcsr(lean_c0_ & ~LEAN_FM); }
#define LEAN_LEAVE(g) \
    if (__builtin_expect(lean_chk_, 0)) { const uint32_t f_ = lean_csr(); sa2v_lean_calls[LEAN_GI(g)]++; \
        if (f_ & LEAN_FM) sa2v_lean_trips[LEAN_GI(g)]++; lean_setcsr(f_ | (lean_c0_ & LEAN_FM)); }
/* native entry: lean body (p24 = 2) when the group is on, else the unchanged exact body (p24 = 1) */
#define LEAN_DISPATCH(g, lean_call, exact_call) do { \
    if (__builtin_expect(LEAN_ON(g), 0)) { LEAN_ENTER(g); lean_call; LEAN_LEAVE(g); } else { exact_call; } } while (0)

/* host test hook: SA2V_FASTR24 from the environment (the Vita reads run.cfg in main.c) */
#ifndef __arm__
#include <stdio.h>
__attribute__((weak)) int sa2v_lean_reported = 0;
static void sa2v_lean_report_(void) {   /* SA2V_LEAN_REPORT=1: totals at exit (a difftest's lean calls, flag trips, exact redos) */
    if (sa2v_lean_reported++) return;
    uint64_t c = 0, t = 0, r = 0; for (int i = 0; i < LEAN_G_N; i++) { c += sa2v_lean_calls[i]; t += sa2v_lean_trips[i]; r += sa2v_lean_redo[i]; }
    fprintf(stderr, "LEANREPORT fastr24 %d lean_roundings %llu checked_calls %llu trips %llu redo %llu\n", sa2v_fastr24, (unsigned long long)sa2v_lean_hostcalls,
            (unsigned long long)c, (unsigned long long)t, (unsigned long long)r);
}
__attribute__((constructor)) static void sa2v_lean_env_(void) {
    const char *e = getenv("SA2V_FASTR24"); if (e) sa2v_fastr24 = atoi(e);
    e = getenv("SA2V_LEAN_MUT"); if (e) sa2v_lean_mut = atoi(e);
    if (getenv("SA2V_LEAN_REPORT")) atexit(sa2v_lean_report_);
}
#endif
#endif
