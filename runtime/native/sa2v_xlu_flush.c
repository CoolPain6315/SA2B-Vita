/* sa2v_xlu_flush.c: Phase 2 Stage 2b (helper H-F, 2026-10-28): native of guest 0x493A90, the depth-sorted draw-queue
 * flush (the queued translucent model parts: cars' windows / lights, land-table glass; ~30 entries and ~48-64 draws per
 * frame in City Escape). What it does, the switch (run.cfg xlu_flush bit 1, default 0 = the translated body, linked
 * renamed tsx_493a90) and how 2b packets keep the draw order: sa2v_xlu_flush.h.
 *
 * The body after the marker is x86c output (tools/x87sem/difftest/hf_native_gen.sh; the listing's single `nop` at
 * 0x493AEF is dropped before translation: no jump lands on it). Every memory access is the guest's, in the guest's
 * order: the cocktail sort's pointer swaps, the matrix-stack pushes / pops (rep movsd), the per-entry globals, the frame
 * (locals at E-58h..E-4 of the aligned frame, the pushed arguments); every callee (0x487060, 0x420510, 0x42B5A0,
 * 0x494890, 0x494980, 0x426E40, 0x495EB0, 0x496270, 0x493A50, 0x41B1F0, the queued functions through the runtime's
 * dispatcher) is called with the guest's frame, registers and x87 state, in the guest's order. Everything above the
 * marker is sa2v_native_logic5.c's x86c support code, unchanged, plus snd2's generic CALLI. Exactness: bit-identical
 * to the translated code at PC24 (CW 0x007F) and PC53 (CW 0x027F), tools/x87sem/difftest/xlu_flush_native_diff.sh
 * (callee call sequence with registers / stack arguments, the queue array, the globals, the frame; mutants must
 * fail). Not reproduced (dead after the return): FOP/FIP, the tag word, status flags other than C0-C3 / TOP. */
#include "sa2v_xlu_flush.h"
#include <stdint.h>
#include <string.h>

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
#define R(x) (p24 ? r24(x) : (x))
/* ---- x87 control word (FNSTCW / FLDCW) and FISTP, as the translated code does them -------------------------------
 * The translated FLDCW writes the state's CW and sets the host rounding mode from its RC (sa2_x87_fesetround); FNSTCW
 * returns the stored word; FISTP m32 rounds by the host mode (sa2_df80_rint) and gives 80000000h out of range. Here the
 * CW lives in cw_ (and the state, written at every FLDCW, so callees see it); the host mode is set lazily
 * (X86C_RCSYNC, emitted by x86c before every rounding x87 operation, call and return after a FLDCW): rc_host is the
 * mode last set, the entry CW's RC at entry (the game keeps the host mode equal to the CW's RC). FISTP uses cw_'s RC
 * directly (the same rounding as sa2_df80_rint under that mode: d_rint_rc of tools/x87sem/runtime/sa2v_fenv_shims.c).
 * A FLDCW that changes the precision field would need the other body (p24 is fixed at entry): it never happens here
 * (the game's code only ORs 0C00h into the stored word and restores it) and traps if it ever does. */
int sa2_x87_fesetround(int x86);
void *__remill_error(void *, uint32_t, void *);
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
#define X86C_FNSTCW() (cw_)
#define X86C_FLDCW(v) do { \
        cw_ = (uint32_t)(v); { const uint16_t c_ = (uint16_t)cw_; memcpy(s + N_CW, &c_, 2); } \
        if (((cw_ >> 8) & 3u) != pc0_) __builtin_trap(); \
    } while (0)
#define X86C_RCSYNC() do { if ((cw_ & 0xC00u) != rc_host) { rc_host = cw_ & 0xC00u; sa2_x87_fesetround((int)rc_host); } } while (0)
#define X86C_FIST32(v) fist32((v), cw_)
/* divide error (#DE): the translated code's StopFailure, __remill_error(state, next pc, memory) with the registers in
 * the state (x86c only emits it with an empty x87 stack) */
#define X86C_DIVERR(next) do { \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
        __remill_error(s, (next), g); goto out; \
    } while (0)

#ifndef COVX
#define COVX(a)                 /* a coverage hook for the difftest (empty in the game) */
#endif
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (sw0 >> 11) & 7u; uint32_t swbase = sw0 & ~0x7D00u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase; \
    uint32_t cw_; { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; } \
    const uint32_t pc0_ = (cw_ >> 8) & 3u; uint32_t rc_host = cw_ & 0xC00u; (void)pc0_; (void)rc_host;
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
        { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; rc_host = cw_ & 0xC00u; }   /* the callee's CW and host mode */ \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
/* indirect call (register or memory operand): as CALL, through the runtime's dispatcher (target in the state's PC
 * argument), exactly what the translated code does for `call reg` (sa2v_native_snd2.c's generic CALLI) */
#if defined(__has_include)
#  if __has_include("sa2v_glue.h")
#    include "sa2v_glue.h"
#    define XLU_CALLI_DISPATCH(s, tgt, g) SA2V_CALLI_DM((s), (tgt), (g))
#  endif
#endif
#ifndef XLU_CALLI_DISPATCH
void *__remill_function_call(void *, uint32_t, void *);
#  define XLU_CALLI_DISPATCH(s, tgt, g) __remill_function_call((s), (tgt), (g))
#endif
#define CALLI(tv, ret, d0, d1) do { \
        const uint32_t tgt_ = (tv); \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + esp - 4, (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        XLU_CALLI_DISPATCH(s, tgt_, g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x7D00u; } \
        { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; rc_host = cw_ & 0xC00u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)

/* direct callees (translated, or natives elsewhere: 0x42B5A0 / 0x426E40 sa2v_native_logic.c / _ninja2.c) and the
 * translated body (renamed) */
gfn sub_487060, sub_420510, sub_493a50, sub_42b5a0, sub_494890, sub_494980, sub_426e40, sub_495eb0, sub_496270,
    sub_41b1f0, tsx_493a90;

int sa2v_xlu_flush;                    /* run.cfg xlu_flush= (main.c) / host env SA2V_XLU_FLUSH: bit 1 = native 0x493A90 */
volatile int sa2v_xlu_in_flush;
uint32_t sa2v_xlu_flush_calls[2];
#if !defined(__arm__)
#include <stdlib.h>
#include <stdio.h>
__attribute__((constructor)) static void xlu_env(void) { const char *e = getenv("SA2V_XLU_FLUSH"); if (e) sa2v_xlu_flush = atoi(e); }
/* host evidence that a run took the native (research harness, env SA2V_HF_STATS=1; the harness ends with _exit, so a
 * line every 100 flushes; the prefix passes tools/chunkdraw/run_prof.sh's output filter) */
static int xlu_stats_on = -1;
static void xlu_stats(void) {
    if (xlu_stats_on < 0) xlu_stats_on = getenv("SA2V_HF_STATS") != NULL;
    const uint32_t n = sa2v_xlu_flush_calls[0] + sa2v_xlu_flush_calls[1];
    if (xlu_stats_on && n % 100u == 0)
        fprintf(stderr, "CHUNKDRAW HF xlu_flush=%d: native flushes %u, translated flushes %u\n", sa2v_xlu_flush, sa2v_xlu_flush_calls[0], sa2v_xlu_flush_calls[1]);
}
#define XLU_STATS() xlu_stats()
/* host diagnostic (CE60 landfix): SA2V_XLU_TRACE=1 prints every 0x494890 call (the queued translucent model draw, the 0x42B5A0 at 0x494938): queue item, model, microseconds */
#include <time.h>
static int xlu_tr_on = -1; static uint64_t xlu_tr_t0;
static uint64_t xlu_now_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u; }
#define XLU_TR_PRE() do { if (xlu_tr_on < 0) xlu_tr_on = getenv("SA2V_XLU_TRACE") != NULL; if (xlu_tr_on) xlu_tr_t0 = xlu_now_us(); } while (0)
#define XLU_TR_POST(g, item) do { if (xlu_tr_on) { uint32_t mdl = rd32((g) + (item) + 4u), a8 = rd32((g) + (item) + 8u), tick = rd32((g) + 0x0174B03Cu); \
    fprintf(stderr, "XLUT tick %u item %08x model %08x arg8 %08x flags6c %04x us %u\n", tick, (uint32_t)(item), mdl, a8, (unsigned)(rd16z((g) + (item) + 0x6c)), (unsigned)(xlu_now_us() - xlu_tr_t0)); } } while (0)
#else
#define XLU_TR_PRE() ((void)0)
#define XLU_TR_POST(g, item) ((void)0)
#endif
#ifdef __arm__
#define XLU_STATS() ((void)0)
#endif

static void *nat_493a90(void *, uint32_t, void *);   /* generated below */
extern int sa2v_ne_shadow;
extern void sa2v_ne_shadow_draw(void *state, uint8_t *g) __attribute__((weak));
extern int sa2v_obj_world __attribute__((weak));
extern uint8_t sa2v_ow_p3_pend __attribute__((weak));
int sa2v_ow_pre(const uint8_t *g, uint32_t task, uint32_t tgt) __attribute__((weak));
void sa2v_ow_post(const uint8_t *g) __attribute__((weak));
void sa2v_ow_flush_mid(const uint8_t *g) __attribute__((weak));
void *sub_493a90(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_ne_shadow, 0) && &sa2v_ne_shadow_draw) sa2v_ne_shadow_draw(state, (uint8_t *)memory);   /* ne_shadow: the decals, before the translucent queue (runtime/native/sa2v_nshadow.c) */
    sa2v_xlu_in_flush = 1;
    if (sa2v_xlu_flush & SA2V_XLU_NATIVE) { sa2v_xlu_flush_calls[0]++; memory = nat_493a90(state, pc, memory); }
    else { sa2v_xlu_flush_calls[1]++; memory = tsx_493a90(state, pc, memory); }
    sa2v_xlu_in_flush = 0;
    XLU_STATS();
    return memory;
}

static __attribute__((noinline, hot)) int xlu_fast_sort(u8 *g, int32_t n) {
    if (n <= 1) return 1;
    if (n > 512) return 0;
    const uint32_t ptab = rd32(g + 0x01A5A3C8u);
    if (ptab < 0x10000u) return 0;
    float k[512], tk[512];
    uint32_t p[512], tp[512];
    int sorted = 1;
    for (int32_t i = 0; i < n; i++) {
        const uint32_t ptr = rd32(g + ptab + 4u * (uint32_t)i);
        const float v = ldf(g + ptr);
        if (__builtin_expect(v != v, 0)) return 0; /* NaN: exact cocktail-sort fallback */
        p[i] = ptr; k[i] = v;
        if (i && v < k[i - 1]) sorted = 0;
    }
    if (sorted) return 1;
    if (n <= 24) {
        for (int32_t i = 1; i < n; i++) {
            const float kv = k[i]; const uint32_t pv = p[i];
            int32_t j = i - 1;
            while (j >= 0 && k[j] > kv) { k[j + 1] = k[j]; p[j + 1] = p[j]; j--; }
            k[j + 1] = kv; p[j + 1] = pv;
        }
    } else {
        float *sk = k, *dk = tk;
        uint32_t *sp = p, *dp = tp;
        for (int32_t w = 1; w < n; w <<= 1) {
            for (int32_t lo = 0; lo < n; lo += (w << 1)) {
                const int32_t mid = (lo + w < n) ? (lo + w) : n;
                const int32_t hi  = (lo + (w << 1) < n) ? (lo + (w << 1)) : n;
                int32_t a = lo, b = mid, o = lo;
                while (a < mid && b < hi) {
                    if (sk[a] <= sk[b]) { dk[o] = sk[a]; dp[o] = sp[a]; a++; }
                    else                { dk[o] = sk[b]; dp[o] = sp[b]; b++; }
                    o++;
                }
                while (a < mid) { dk[o] = sk[a]; dp[o] = sp[a]; a++; o++; }
                while (b < hi)  { dk[o] = sk[b]; dp[o] = sp[b]; b++; o++; }
            }
            float *fk = sk; sk = dk; dk = fk;
            uint32_t *fp = sp; sp = dp; dp = fp;
        }
        if (sp != p) memcpy(p, sp, (size_t)n * 4u);
    }
    memcpy(g + ptab, p, (size_t)n * 4u);
    return 1;
}

/* ==== generated by tools/x87sem/difftest/hf_native_gen.sh (do not edit below; regenerate) ==== */
static inline __attribute__((always_inline)) void body_493a90(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_493a90: COVX(0x493a90);
        /* 493a90 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 493a91 mov ebp, esp */
        ebp = esp;
        /* 493a93 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 493a96 sub esp, 0x48 */
        const uint32_t t2 = (uint32_t)(esp - 0x48u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 493a99 mov eax, dword ptr [0x1a5a3cc] */
        eax = rd32(g + (uint32_t)(0x1a5a3ccu));
        /* 493a9e push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 493a9f push ebp */
        const uint32_t t5 = ebp;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 493aa0 dec eax */
        const uint32_t t6 = (uint32_t)(eax - 1u);
        eax = t6;
        /* 493aa1 push esi */
        const uint32_t t7 = esi;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 493aa2 xor ebp, ebp */
        ebp = 0u;
        /* 493aa4 xor ebx, ebx */
        ebx = 0u;
        /* 493aa6 push edi */
        const uint32_t t8 = edi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 493aa7 mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 493aab test eax, eax */
        const uint32_t t9 = (eax & eax);
        /* 493aad jle 0x493b1a */
        if ((int32_t)t9 <= 0) {
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_493b1a;
        }
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_493aaf;
        L_493b1a: COVX(0x493b1a);
        /* 493b1a mov eax, 0x2 */
        eax = 0x2u;
        /* 493b1f call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x493b24u, 0, 0);
        /* 493b24 xor ebx, ebx */
        ebx = 0u;
        /* 493b26 cmp dword ptr [0x1a5a3cc], ebx */
        const uint32_t t10 = rd32(g + (uint32_t)(0x1a5a3ccu));
        const uint32_t t11 = ebx;
        /* 493b2c mov dword ptr [esp + 0x14], ebx */
        wr32((gp(g, esp) + 0x14), ebx);
        /* 493b30 jle 0x493c61 */
        if ((int32_t)t10 <= (int32_t)t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_493c61;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_493b36;
        L_493aaf: COVX(0x493aaf);
        if (__builtin_expect(xlu_fast_sort(g, (int32_t)(eax + 1u)), 1)) goto L_493b1a;
        /* 493aaf mov edx, dword ptr [0x1a5a3c8] */
        edx = rd32(g + (uint32_t)(0x1a5a3c8u));
        /* 493ab5 jmp 0x493abb */
        goto L_493abb;
        L_493c61: COVX(0x493c61);
        /* 493c61 xor esi, esi */
        esi = 0u;
        /* 493c63 mov byte ptr [0x25effcc], 0x1 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
        /* 493c6a cmp dword ptr [0x1a55808], esi */
        const uint32_t t12 = rd32(g + (uint32_t)(0x1a55808u));
        const uint32_t t13 = esi;
        /* 493c70 jne 0x493c9d */
        if (t12 != t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_493c9d;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_493c72;
        L_493b36: COVX(0x493b36);
        /* 493b36 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_493b3b;
        L_493abb: COVX(0x493abb);
        /* 493abb cmp ebx, eax */
        const uint32_t t14 = ebx;
        const uint32_t t15 = eax;
        /* 493abd mov ecx, ebx */
        ecx = ebx;
        /* 493abf jge 0x493ae5 */
        if ((int32_t)t14 >= (int32_t)t15) {
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_493ae5;
        }
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_493ac1;
        L_493c9d: COVX(0x493c9d);
        /* 493c9d pop edi */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        edi = t16;
        /* 493c9e mov dword ptr [0x1a5a3cc], esi */
        wr32(g + (uint32_t)(0x1a5a3ccu), esi);
        /* 493ca4 pop esi */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        esi = t17;
        /* 493ca5 pop ebp */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        ebp = t18;
        /* 493ca6 pop ebx */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        ebx = t19;
        /* 493ca7 mov esp, ebp */
        esp = ebp;
        /* 493ca9 pop ebp */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        ebp = t20;
        /* 493caa ret  */
        esp += 4;
        goto out;
        L_493c72: COVX(0x493c72);
        /* 493c72 mov edx, dword ptr [0x19341c0] */
        edx = rd32(g + (uint32_t)(0x19341c0u));
        /* 493c78 fld dword ptr [0x19341c8] */
        const double t21 = (double)ldf(g + (uint32_t)(0x19341c8u));
        /* 493c7e mov eax, dword ptr [0x193411c] */
        eax = rd32(g + (uint32_t)(0x193411cu));
        /* 493c83 push edx */
        const uint32_t t22 = edx;
        esp -= 4; wr32(gp(g, esp), t22);
        /* 493c84 sub esp, 0x8 */
        const uint32_t t23 = (uint32_t)(esp - 0x8u);
        const uint32_t t24 = esp;
        esp = t23;
        /* 493c87 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t21);
        /* 493c8b fld dword ptr [0x19341c4] */
        const double t25 = (double)ldf(g + (uint32_t)(0x19341c4u));
        /* 493c91 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t25);
        /* 493c94 push eax */
        const uint32_t t26 = eax;
        esp -= 4; wr32(gp(g, esp), t26);
        /* 493c95 call 0x420510 */
        CALL(sub_420510, 0x420510u, 0x493c9au, 0, 0);
        /* 493c9a add esp, 0x10 */
        const uint32_t t27 = (uint32_t)(esp + 0x10u);
        esp = t27;
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_493c9d;
        L_493b3b: COVX(0x493b3b);
        /* 493b3b mov ecx, dword ptr [0x1a5a3c8] */
        ecx = rd32(g + (uint32_t)(0x1a5a3c8u));
        /* 493b41 mov ebp, dword ptr [ecx + 4*ebx] */
        ebp = rd32(g + (uint32_t)(ecx + 4*ebx));
        /* 493b44 mov edx, dword ptr [ebp + 0x5c] */
        edx = rd32((gp(g, ebp) + 0x5c));
        /* 493b47 mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 493b4d mov dword ptr [ecx + 0x20], edx */
        wr32((gp(g, ecx) + 0x20), edx);
        /* 493b50 test byte ptr [ebp + 0x70], 0x1 */
        const uint32_t t28 = ((uint32_t)g[(uint32_t)(ebp + 0x70u)] & 0x1u);
        /* 493b54 je 0x493b90 */
        if (t28 == 0) {
        fl_z = t28 == 0; fl_s = ((int8_t)t28 < 0);
        goto L_493b90;
        }
        fl_z = t28 == 0; fl_s = ((int8_t)t28 < 0);
        goto L_493b56;
        L_493ae5: COVX(0x493ae5);
        /* 493ae5 cmp ebp, ebx */
        const uint32_t t29 = ebp;
        const uint32_t t30 = ebx;
        /* 493ae7 mov dword ptr [esp + 0x14], ebp */
        wr32((gp(g, esp) + 0x14), ebp);
        /* 493aeb mov ecx, ebp */
        ecx = ebp;
        /* 493aed jle 0x493b12 */
        if ((int32_t)t29 <= (int32_t)t30) {
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_493b12;
        }
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_493af0;
        L_493ac1: COVX(0x493ac1);
        /* 493ac1 mov esi, dword ptr [edx + 4*ecx] */
        esi = rd32(g + (uint32_t)(edx + 4*ecx));
        /* 493ac4 mov edi, dword ptr [edx + 4*ecx + 0x4] */
        edi = rd32(g + (uint32_t)(edx + 4*ecx + 0x4u));
        /* 493ac8 fld dword ptr [esi] */
        const double t31 = (double)ldf(gp(g, esi));
        /* 493aca fld dword ptr [edi] */
        const double t32 = (double)ldf(gp(g, edi));
        /* 493acc fcompp  */
        const unsigned t33 = cmpcc(t32, t31);
        /* 493ace fnstsw ax */
        ax_sw = swbase | t33 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 493ad0 test ah, 0x5 */
        /* 493ad3 jp 0x493ade */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_493ade;
        }
        goto L_493ad5;
        L_493b90: COVX(0x493b90);
        /* 493b90 cmp byte ptr [0x25effcc], 0x0 */
        const uint32_t t34 = (uint32_t)g[(uint32_t)(0x25effccu)];
        const uint32_t t35 = 0x0u;
        /* 493b97 jne 0x493bd9 */
        if ((uint8_t)t34 != (uint8_t)t35) {
        fl_z = (uint8_t)t34 == (uint8_t)t35; fl_s = ((int8_t)(uint8_t)(t34 - t35) < 0);
        goto L_493bd9;
        }
        fl_z = (uint8_t)t34 == (uint8_t)t35; fl_s = ((int8_t)(uint8_t)(t34 - t35) < 0);
        goto L_493b99;
        L_493b56: COVX(0x493b56);
        /* 493b56 cmp byte ptr [0x25effcc], 0x0 */
        const uint32_t t36 = (uint32_t)g[(uint32_t)(0x25effccu)];
        const uint32_t t37 = 0x0u;
        /* 493b5d je 0x493bd9 */
        if ((uint8_t)t36 == (uint8_t)t37) {
        fl_z = (uint8_t)t36 == (uint8_t)t37; fl_s = ((int8_t)(uint8_t)(t36 - t37) < 0);
        goto L_493bd9;
        }
        fl_z = (uint8_t)t36 == (uint8_t)t37; fl_s = ((int8_t)(uint8_t)(t36 - t37) < 0);
        goto L_493b5f;
        L_493b12: COVX(0x493b12);
        /* 493b12 cmp ebp, dword ptr [esp + 0x14] */
        const uint32_t t38 = ebp;
        const uint32_t t39 = rd32((gp(g, esp) + 0x14));
        /* 493b16 mov ebx, ebp */
        ebx = ebp;
        /* 493b18 jl 0x493ab7 */
        if ((int32_t)t38 < (int32_t)t39) {
        fl_z = (uint32_t)t38 == (uint32_t)t39; fl_s = ((int32_t)(uint32_t)(t38 - t39) < 0);
        goto L_493ab7;
        }
        fl_z = (uint32_t)t38 == (uint32_t)t39; fl_s = ((int32_t)(uint32_t)(t38 - t39) < 0);
        goto L_493b1a;
        L_493af0: COVX(0x493af0);
        /* 493af0 mov esi, dword ptr [edx + 4*ecx] */
        esi = rd32(g + (uint32_t)(edx + 4*ecx));
        /* 493af3 mov edi, dword ptr [edx + 4*ecx - 0x4] */
        edi = rd32(g + (uint32_t)(edx + 4*ecx + 0xfffffffcu));
        /* 493af7 fld dword ptr [esi] */
        const double t40 = (double)ldf(gp(g, esi));
        /* 493af9 fld dword ptr [edi] */
        const double t41 = (double)ldf(gp(g, edi));
        /* 493afb fcompp  */
        const unsigned t42 = cmpcc(t41, t40);
        /* 493afd fnstsw ax */
        ax_sw = swbase | t42 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 493aff test ah, 0x41 */
        /* 493b02 jne 0x493b0d */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_493b0d;
        }
        goto L_493b04;
        L_493ade: COVX(0x493ade);
        /* 493ade inc ecx */
        const uint32_t t43 = (uint32_t)(ecx + 1u);
        ecx = t43;
        /* 493adf cmp ecx, dword ptr [esp + 0x14] */
        const uint32_t t44 = ecx;
        const uint32_t t45 = rd32((gp(g, esp) + 0x14));
        /* 493ae3 jl 0x493ac1 */
        if ((int32_t)t44 < (int32_t)t45) {
        fl_z = (uint32_t)t44 == (uint32_t)t45; fl_s = ((int32_t)(uint32_t)(t44 - t45) < 0);
        goto L_493ac1;
        }
        fl_z = (uint32_t)t44 == (uint32_t)t45; fl_s = ((int32_t)(uint32_t)(t44 - t45) < 0);
        goto L_493ae5;
        L_493ad5: COVX(0x493ad5);
        /* 493ad5 mov dword ptr [edx + 4*ecx], edi */
        wr32(g + (uint32_t)(edx + 4*ecx), edi);
        /* 493ad8 mov dword ptr [edx + 4*ecx + 0x4], esi */
        wr32(g + (uint32_t)(edx + 4*ecx + 0x4u), esi);
        /* 493adc mov ebp, ecx */
        ebp = ecx;
        goto L_493ade;
        L_493bd9: COVX(0x493bd9);
        /* 493bd9 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 493bdc test ecx, ecx */
        const uint32_t t46 = (ecx & ecx);
        /* 493bde je 0x493cc7 */
        if (t46 == 0) {
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_493cc7;
        }
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_493be4;
        L_493b99: COVX(0x493b99);
        /* 493b99 cmp dword ptr [0x1a55808], 0x0 */
        const uint32_t t47 = rd32(g + (uint32_t)(0x1a55808u));
        const uint32_t t48 = 0x0u;
        /* 493ba0 mov byte ptr [0x25effcc], 0x1 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
        /* 493ba7 jne 0x493bd9 */
        if (t47 != t48) {
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_493bd9;
        }
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_493ba9;
        L_493b5f: COVX(0x493b5f);
        /* 493b5f cmp dword ptr [0x1a55808], 0x0 */
        const uint32_t t49 = rd32(g + (uint32_t)(0x1a55808u));
        const uint32_t t50 = 0x0u;
        /* 493b66 mov byte ptr [0x25effcc], 0x0 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x0u);
        /* 493b6d jne 0x493bd9 */
        if (t49 != t50) {
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        goto L_493bd9;
        }
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        goto L_493b6f;
        L_493ab7: COVX(0x493ab7);
        /* 493ab7 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        goto L_493abb;
        L_493b0d: COVX(0x493b0d);
        /* 493b0d dec ecx */
        const uint32_t t51 = (uint32_t)(ecx - 1u);
        ecx = t51;
        /* 493b0e cmp ecx, ebx */
        const uint32_t t52 = ecx;
        const uint32_t t53 = ebx;
        /* 493b10 jg 0x493af0 */
        if ((int32_t)t52 > (int32_t)t53) {
        fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
        goto L_493af0;
        }
        fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
        goto L_493b12;
        L_493b04: COVX(0x493b04);
        /* 493b04 mov dword ptr [edx + 4*ecx], edi */
        wr32(g + (uint32_t)(edx + 4*ecx), edi);
        /* 493b07 mov dword ptr [edx + 4*ecx - 0x4], esi */
        wr32(g + (uint32_t)(edx + 4*ecx + 0xfffffffcu), esi);
        /* 493b0b mov ebp, ecx */
        ebp = ecx;
        goto L_493b0d;
        L_493cc7: COVX(0x493cc7);
        /* 493cc7 lea edx, [eax + 0x30] */
        edx = (uint32_t)(eax + 0x30u);
        /* 493cca cmp edx, dword ptr [0x2670588] */
        const uint32_t t54 = edx;
        const uint32_t t55 = rd32(g + (uint32_t)(0x2670588u));
        /* 493cd0 ja 0x493ce4 */
        if (t54 > t55) {
        fl_z = (uint32_t)t54 == (uint32_t)t55; fl_s = ((int32_t)(uint32_t)(t54 - t55) < 0);
        goto L_493ce4;
        }
        fl_z = (uint32_t)t54 == (uint32_t)t55; fl_s = ((int32_t)(uint32_t)(t54 - t55) < 0);
        goto L_493cd2;
        L_493be4: COVX(0x493be4);
        /* 493be4 cmp dword ptr [ebp + 0x68], 0x0 */
        const uint32_t t56 = rd32((gp(g, ebp) + 0x68));
        const uint32_t t57 = 0x0u;
        /* 493be8 je 0x493c3e */
        if (t56 == t57) {
        fl_z = (uint32_t)t56 == (uint32_t)t57; fl_s = ((int32_t)(uint32_t)(t56 - t57) < 0);
        goto L_493c3e;
        }
        fl_z = (uint32_t)t56 == (uint32_t)t57; fl_s = ((int32_t)(uint32_t)(t56 - t57) < 0);
        goto L_493bea;
        L_493ba9: COVX(0x493ba9);
        /* 493ba9 mov eax, dword ptr [0x19341c0] */
        eax = rd32(g + (uint32_t)(0x19341c0u));
        /* 493bae fld dword ptr [0x19341c8] */
        const double t58 = (double)ldf(g + (uint32_t)(0x19341c8u));
        /* 493bb4 mov ecx, dword ptr [0x193411c] */
        ecx = rd32(g + (uint32_t)(0x193411cu));
        /* 493bba push eax */
        const uint32_t t59 = eax;
        esp -= 4; wr32(gp(g, esp), t59);
        /* 493bbb sub esp, 0x8 */
        const uint32_t t60 = (uint32_t)(esp - 0x8u);
        const uint32_t t61 = esp;
        esp = t60;
        /* 493bbe fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t58);
        /* 493bc2 fld dword ptr [0x19341c4] */
        const double t62 = (double)ldf(g + (uint32_t)(0x19341c4u));
        /* 493bc8 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t62);
        /* 493bcb push ecx */
        const uint32_t t63 = ecx;
        esp -= 4; wr32(gp(g, esp), t63);
        fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
        goto L_493bcc;
        L_493b6f: COVX(0x493b6f);
        /* 493b6f mov edx, dword ptr [0x19341c0] */
        edx = rd32(g + (uint32_t)(0x19341c0u));
        /* 493b75 fld dword ptr [0x19341c8] */
        const double t64 = (double)ldf(g + (uint32_t)(0x19341c8u));
        /* 493b7b push edx */
        const uint32_t t65 = edx;
        esp -= 4; wr32(gp(g, esp), t65);
        /* 493b7c sub esp, 0x8 */
        const uint32_t t66 = (uint32_t)(esp - 0x8u);
        const uint32_t t67 = esp;
        esp = t66;
        /* 493b7f fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t64);
        /* 493b83 fld dword ptr [0x19341c4] */
        const double t68 = (double)ldf(g + (uint32_t)(0x19341c4u));
        /* 493b89 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t68);
        /* 493b8c push 0x0 */
        const uint32_t t69 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t69);
        /* 493b8e jmp 0x493bcc */
        fl_z = t66 == 0; fl_s = ((int32_t)t66 < 0);
        goto L_493bcc;
        L_493ce4: COVX(0x493ce4);
        /* 493ce4 lea esi, [ebp + 0xc] */
        esi = (uint32_t)(ebp + 0xcu);
        /* 493ce7 test esi, esi */
        const uint32_t t70 = (esi & esi);
        /* 493ce9 jne 0x493ced */
        if (t70 != 0) {
        fl_z = t70 == 0; fl_s = ((int32_t)t70 < 0);
        goto L_493ced;
        }
        fl_z = t70 == 0; fl_s = ((int32_t)t70 < 0);
        goto L_493ceb;
        L_493cd2: COVX(0x493cd2);
        /* 493cd2 mov esi, eax */
        esi = eax;
        /* 493cd4 mov ecx, 0xc */
        ecx = 0xcu;
        /* 493cd9 mov edi, edx */
        edi = edx;
        /* 493cdb mov eax, edx */
        eax = edx;
        /* 493cdd rep movsd dword ptr es:[edi], dword ptr [esi] */
        memcpy(g + edi, g + esi, 48u); esi += 48u; edi += 48u; ecx = 0u;
        /* 493cdf mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_493ce4;
        L_493c3e: COVX(0x493c3e);
        /* 493c3e mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 493c41 test eax, eax */
        const uint32_t t71 = (eax & eax);
        /* 493c43 je 0x493cab */
        if (t71 == 0) {
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_493cab;
        }
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_493c45;
        L_493bea: COVX(0x493bea);
        /* 493bea lea edx, [eax + 0x30] */
        edx = (uint32_t)(eax + 0x30u);
        /* 493bed cmp edx, dword ptr [0x2670588] */
        const uint32_t t72 = edx;
        const uint32_t t73 = rd32(g + (uint32_t)(0x2670588u));
        /* 493bf3 ja 0x493c07 */
        if (t72 > t73) {
        fl_z = (uint32_t)t72 == (uint32_t)t73; fl_s = ((int32_t)(uint32_t)(t72 - t73) < 0);
        goto L_493c07;
        }
        fl_z = (uint32_t)t72 == (uint32_t)t73; fl_s = ((int32_t)(uint32_t)(t72 - t73) < 0);
        goto L_493bf5;
        L_493bcc: COVX(0x493bcc);
        /* 493bcc call 0x420510 */
        CALL(sub_420510, 0x420510u, 0x493bd1u, 0, 0);
        /* 493bd1 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 493bd6 add esp, 0x10 */
        const uint32_t t74 = (uint32_t)(esp + 0x10u);
        esp = t74;
        fl_z = t74 == 0; fl_s = ((int32_t)t74 < 0);
        goto L_493bd9;
        L_493ced: COVX(0x493ced);
        if (__builtin_expect(&sa2v_ow_p3_pend != NULL && sa2v_ow_p3_pend != 0u, 0)) sa2v_ow_flush_mid(g);
        /* 493ced mov ecx, 0xc */
        ecx = 0xcu;
        /* 493cf2 mov edi, eax */
        edi = eax;
        /* 493cf4 rep movsd dword ptr es:[edi], dword ptr [esi] */
        memcpy(g + edi, g + esi, 48u); esi += 48u; edi += 48u; ecx = 0u;
        /* 493cf6 test byte ptr [ebp + 0x70], 0x2 */
        const uint32_t t75 = ((uint32_t)g[(uint32_t)(ebp + 0x70u)] & 0x2u);
        /* 493cfa je 0x493db9 */
        if (t75 == 0) {
        fl_z = t75 == 0; fl_s = ((int8_t)t75 < 0);
        goto L_493db9;
        }
        fl_z = t75 == 0; fl_s = ((int8_t)t75 < 0);
        goto L_493d00;
        L_493ceb: COVX(0x493ceb);
        /* 493ceb mov esi, eax */
        esi = eax;
        goto L_493ced;
        L_493cab: COVX(0x493cab);
        /* 493cab mov eax, ecx */
        eax = ecx;
        /* 493cad mov ecx, dword ptr [eax + 0x20] */
        ecx = rd32((gp(g, eax) + 0x20));
        /* 493cb0 push eax */
        const uint32_t t76 = eax;
        esp -= 4; wr32(gp(g, esp), t76);
        /* 493cb1 call ecx */
        const uint32_t t77 = ecx;
        {
            int owr_ = 0;
            if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0))
                owr_ = sa2v_ow_pre(g, t76, t77);
            if (owr_ != 1) {
                extern int sa2v_sh_pre __attribute__((weak));
                extern int sa2v_shpre_try(uint8_t *g, uint32_t target, uint32_t task) __attribute__((weak));
                if (owr_ == 0 && __builtin_expect(&sa2v_sh_pre != NULL && sa2v_sh_pre == 1 && &sa2v_shpre_try != NULL, 0) &&
                    (uint32_t)(t77 - 0x48A390u) <= (0x6E7340u - 0x48A390u) &&
                    ((0x675BAE73u >> ((t77 >> 4) & 31u)) & 1u) && sa2v_shpre_try(g, t77, t76)) {
                    /* exact culled by shpre; lasting writes replayed */
                } else {
                    CALLI(t77, 0x493cb3u, 0, 0);
                    if (owr_ == 2) sa2v_ow_post(g);
                }
            }
        }
        /* 493cb3 mov ebp, dword ptr [ebp + 0x8] */
        ebp = rd32((gp(g, ebp) + 0x8));
        /* 493cb6 add esp, 0x4 */
        const uint32_t t78 = (uint32_t)(esp + 0x4u);
        esp = t78;
        /* 493cb9 cmp dword ptr [ebp + 0xc], 0x0 */
        const uint32_t t79 = rd32((gp(g, ebp) + 0xc));
        const uint32_t t80 = 0x0u;
        /* 493cbd je 0x493c4b */
        if (t79 == t80) {
        fl_z = (uint32_t)t79 == (uint32_t)t80; fl_s = ((int32_t)(uint32_t)(t79 - t80) < 0);
        goto L_493c4b;
        }
        fl_z = (uint32_t)t79 == (uint32_t)t80; fl_s = ((int32_t)(uint32_t)(t79 - t80) < 0);
        goto L_493cbf;
        L_493c45: COVX(0x493c45);
        if (__builtin_expect(&sa2v_ow_p3_pend != NULL && sa2v_ow_p3_pend != 0u, 0)) sa2v_ow_flush_mid(g);
        /* 493c45 push ecx */
        const uint32_t t81 = ecx;
        esp -= 4; wr32(gp(g, esp), t81);
        /* 493c46 call eax */
        const uint32_t t82 = eax;
        CALLI(t82, 0x493c48u, 0, 0);
        goto L_493c48;
        L_493c07: COVX(0x493c07);
        /* 493c07 lea esi, [ebp + 0xc] */
        esi = (uint32_t)(ebp + 0xcu);
        /* 493c0a test esi, esi */
        const uint32_t t83 = (esi & esi);
        /* 493c0c jne 0x493c10 */
        if (t83 != 0) {
        fl_z = t83 == 0; fl_s = ((int32_t)t83 < 0);
        goto L_493c10;
        }
        fl_z = t83 == 0; fl_s = ((int32_t)t83 < 0);
        goto L_493c0e;
        L_493bf5: COVX(0x493bf5);
        /* 493bf5 mov esi, eax */
        esi = eax;
        /* 493bf7 mov ecx, 0xc */
        ecx = 0xcu;
        /* 493bfc mov edi, edx */
        edi = edx;
        /* 493bfe mov eax, edx */
        eax = edx;
        /* 493c00 rep movsd dword ptr es:[edi], dword ptr [esi] */
        memcpy(g + edi, g + esi, 48u); esi += 48u; edi += 48u; ecx = 0u;
        /* 493c02 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_493c07;
        L_493db9: COVX(0x493db9);
        /* 493db9 mov eax, dword ptr [ebp + 0x68] */
        eax = rd32((gp(g, ebp) + 0x68));
        /* 493dbc cmp eax, -0x1 */
        const uint32_t t84 = eax;
        const uint32_t t85 = 0xffffffffu;
        /* 493dbf je 0x493dd0 */
        if (t84 == t85) {
        fl_z = (uint32_t)t84 == (uint32_t)t85; fl_s = ((int32_t)(uint32_t)(t84 - t85) < 0);
        goto L_493dd0;
        }
        fl_z = (uint32_t)t84 == (uint32_t)t85; fl_s = ((int32_t)(uint32_t)(t84 - t85) < 0);
        goto L_493dc1;
        L_493d00: COVX(0x493d00);
        /* 493d00 mov ecx, 0xc */
        ecx = 0xcu;
        /* 493d05 mov esi, 0x1dda380 */
        esi = 0x1dda380u;
        /* 493d0a lea edi, [esp + 0x28] */
        edi = (uint32_t)(esp + 0x28u);
        /* 493d0e rep movsd dword ptr es:[edi], dword ptr [esi] */
        memcpy(g + edi, g + esi, 48u); esi += 48u; edi += 48u; ecx = 0u;
        /* 493d10 lea edx, [esp + 0x28] */
        edx = (uint32_t)(esp + 0x28u);
        /* 493d14 mov ecx, eax */
        ecx = eax;
        /* 493d16 mov eax, edx */
        eax = edx;
        /* 493d18 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x493d1du, 0, 0);
        /* 493d1d mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 493d20 push ecx */
        const uint32_t t86 = ecx;
        esp -= 4; wr32(gp(g, esp), t86);
        /* 493d21 fld dword ptr [eax + 0x18] */
        const double t87 = (double)ldf((gp(g, eax) + 0x18));
        /* 493d24 lea edx, [esp + 0x20] */
        edx = (uint32_t)(esp + 0x20u);
        /* 493d28 fmul dword ptr [esp + 0x30] */
        const double t88 = R(t87 * (double)ldf((gp(g, esp) + 0x30)));
        /* 493d2c fld dword ptr [eax + 0x14] */
        const double t89 = (double)ldf((gp(g, eax) + 0x14));
        /* 493d2f fmul dword ptr [esp + 0x2c] */
        const double t90 = R(t89 * (double)ldf((gp(g, esp) + 0x2c)));
        /* 493d33 faddp st(1), st */
        const double t91 = R(t88 + t90);
        /* 493d35 fld dword ptr [eax + 0x1c] */
        const double t92 = (double)ldf((gp(g, eax) + 0x1c));
        /* 493d38 fmul dword ptr [esp + 0x34] */
        const double t93 = R(t92 * (double)ldf((gp(g, esp) + 0x34)));
        /* 493d3c faddp st(1), st */
        const double t94 = R(t91 + t93);
        /* 493d3e fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t94);
        /* 493d42 fld dword ptr [esp + 0x1c] */
        const double t95 = (double)ldf((gp(g, esp) + 0x1c));
        /* 493d46 fadd dword ptr [esp + 0x38] */
        const double t96 = R(t95 + (double)ldf((gp(g, esp) + 0x38)));
        /* 493d4a fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t96);
        /* 493d4e fld dword ptr [eax + 0x18] */
        const double t97 = (double)ldf((gp(g, eax) + 0x18));
        /* 493d51 fmul dword ptr [esp + 0x40] */
        const double t98 = R(t97 * (double)ldf((gp(g, esp) + 0x40)));
        /* 493d55 fld dword ptr [eax + 0x14] */
        const double t99 = (double)ldf((gp(g, eax) + 0x14));
        /* 493d58 fmul dword ptr [esp + 0x3c] */
        const double t100 = R(t99 * (double)ldf((gp(g, esp) + 0x3c)));
        /* 493d5c faddp st(1), st */
        const double t101 = R(t98 + t100);
        /* 493d5e fld dword ptr [eax + 0x1c] */
        const double t102 = (double)ldf((gp(g, eax) + 0x1c));
        /* 493d61 fmul dword ptr [esp + 0x44] */
        const double t103 = R(t102 * (double)ldf((gp(g, esp) + 0x44)));
        /* 493d65 faddp st(1), st */
        const double t104 = R(t101 + t103);
        /* 493d67 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t104);
        /* 493d6b fld dword ptr [esp + 0x1c] */
        const double t105 = (double)ldf((gp(g, esp) + 0x1c));
        /* 493d6f fadd dword ptr [esp + 0x48] */
        const double t106 = R(t105 + (double)ldf((gp(g, esp) + 0x48)));
        /* 493d73 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t106);
        /* 493d77 fld dword ptr [eax + 0x18] */
        const double t107 = (double)ldf((gp(g, eax) + 0x18));
        /* 493d7a fmul dword ptr [esp + 0x50] */
        const double t108 = R(t107 * (double)ldf((gp(g, esp) + 0x50)));
        /* 493d7e fld dword ptr [eax + 0x14] */
        const double t109 = (double)ldf((gp(g, eax) + 0x14));
        /* 493d81 fmul dword ptr [esp + 0x4c] */
        const double t110 = R(t109 * (double)ldf((gp(g, esp) + 0x4c)));
        /* 493d85 faddp st(1), st */
        const double t111 = R(t108 + t110);
        /* 493d87 fld dword ptr [eax + 0x1c] */
        const double t112 = (double)ldf((gp(g, eax) + 0x1c));
        /* 493d8a fmul dword ptr [esp + 0x54] */
        const double t113 = R(t112 * (double)ldf((gp(g, esp) + 0x54)));
        /* 493d8e faddp st(1), st */
        const double t114 = R(t111 + t113);
        /* 493d90 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t114);
        /* 493d94 fld dword ptr [esp + 0x1c] */
        const double t115 = (double)ldf((gp(g, esp) + 0x1c));
        /* 493d98 fadd dword ptr [esp + 0x58] */
        const double t116 = R(t115 + (double)ldf((gp(g, esp) + 0x58)));
        /* 493d9c fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t116);
        /* 493da0 fld dword ptr [eax + 0x20] */
        const double t117 = (double)ldf((gp(g, eax) + 0x20));
        /* 493da3 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t117);
        /* 493da6 push edx */
        const uint32_t t118 = edx;
        esp -= 4; wr32(gp(g, esp), t118);
        /* 493da7 call 0x495eb0 */
        CALL(sub_495eb0, 0x495eb0u, 0x493dacu, 0, 0);
        /* 493dac lea eax, [esp + 0x30] */
        eax = (uint32_t)(esp + 0x30u);
        /* 493db0 push eax */
        const uint32_t t119 = eax;
        esp -= 4; wr32(gp(g, esp), t119);
        /* 493db1 call 0x496270 */
        CALL(sub_496270, 0x496270u, 0x493db6u, 0, 0);
        /* 493db6 add esp, 0xc */
        const uint32_t t120 = (uint32_t)(esp + 0xcu);
        esp = t120;
        fl_z = t120 == 0; fl_s = ((int32_t)t120 < 0);
        goto L_493db9;
        L_493c4b: COVX(0x493c4b);
        /* 493c4b mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_493c50;
        L_493cbf: COVX(0x493cbf);
        /* 493cbf push ebp */
        const uint32_t t121 = ebp;
        esp -= 4; wr32(gp(g, esp), t121);
        /* 493cc0 call 0x493a50 */
        CALL(sub_493a50, 0x493a50u, 0x493cc5u, 0, 0);
        /* 493cc5 jmp 0x493c48 */
        goto L_493c48;
        L_493c48: COVX(0x493c48);
        /* 493c48 add esp, 0x4 */
        const uint32_t t122 = (uint32_t)(esp + 0x4u);
        esp = t122;
        fl_z = t122 == 0; fl_s = ((int32_t)t122 < 0);
        goto L_493c4b;
        L_493c10: COVX(0x493c10);
        /* 493c10 mov edi, eax */
        edi = eax;
        /* 493c12 mov ecx, 0xc */
        ecx = 0xcu;
        /* 493c17 rep movsd dword ptr es:[edi], dword ptr [esi] */
        memcpy(g + edi, g + esi, 48u); esi += 48u; edi += 48u; ecx = 0u;
        /* 493c19 mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 493c1c mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 493c1f push edx */
        const uint32_t t123 = edx;
        esp -= 4; wr32(gp(g, esp), t123);
        /* 493c20 call eax */
        const uint32_t t124 = eax;
        CALLI(t124, 0x493c22u, 0, 0);
        /* 493c22 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 493c27 lea ecx, [eax - 0x30] */
        ecx = (uint32_t)(eax + 0xffffffd0u);
        /* 493c2a add esp, 0x4 */
        const uint32_t t125 = (uint32_t)(esp + 0x4u);
        esp = t125;
        /* 493c2d cmp ecx, dword ptr [0x267053c] */
        const uint32_t t126 = ecx;
        const uint32_t t127 = rd32(g + (uint32_t)(0x267053cu));
        /* 493c33 jb 0x493c50 */
        if (t126 < t127) {
        fl_z = (uint32_t)t126 == (uint32_t)t127; fl_s = ((int32_t)(uint32_t)(t126 - t127) < 0);
        goto L_493c50;
        }
        fl_z = (uint32_t)t126 == (uint32_t)t127; fl_s = ((int32_t)(uint32_t)(t126 - t127) < 0);
        goto L_493c35;
        L_493c0e: COVX(0x493c0e);
        /* 493c0e mov esi, eax */
        esi = eax;
        goto L_493c10;
        L_493dd0: COVX(0x493dd0);
        /* 493dd0 movzx eax, word ptr [ebp + 0x6c] */
        eax = rd16z((gp(g, ebp) + 0x6c));
        /* 493dd4 test ax, ax */
        const uint32_t t128 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 493dd7 jne 0x493ded */
        if (t128 != 0) {
        fl_z = t128 == 0; fl_s = ((int16_t)t128 < 0);
        goto L_493ded;
        }
        fl_z = t128 == 0; fl_s = ((int16_t)t128 < 0);
        goto L_493dd9;
        L_493dc1: COVX(0x493dc1);
        /* 493dc1 mov ecx, dword ptr [ebp + 0x4] */
        ecx = rd32((gp(g, ebp) + 0x4));
        /* 493dc4 push eax */
        const uint32_t t129 = eax;
        esp -= 4; wr32(gp(g, esp), t129);
        /* 493dc5 push ecx */
        const uint32_t t130 = ecx;
        esp -= 4; wr32(gp(g, esp), t130);
        /* 493dc6 call 0x494890 */
        XLU_TR_PRE(); CALL(sub_494890, 0x494890u, 0x493dcbu, 0, 0); XLU_TR_POST(g, ebp);
        /* 493dcb add esp, 0x8 */
        const uint32_t t131 = (uint32_t)(esp + 0x8u);
        esp = t131;
        /* 493dce jmp 0x493dff */
        fl_z = t131 == 0; fl_s = ((int32_t)t131 < 0);
        goto L_493dff;
        L_493c50: COVX(0x493c50);
        /* 493c50 inc ebx */
        const uint32_t t132 = (uint32_t)(ebx + 1u);
        ebx = t132;
        /* 493c51 cmp ebx, dword ptr [0x1a5a3cc] */
        const uint32_t t133 = ebx;
        const uint32_t t134 = rd32(g + (uint32_t)(0x1a5a3ccu));
        /* 493c57 mov dword ptr [esp + 0x14], ebx */
        wr32((gp(g, esp) + 0x14), ebx);
        /* 493c5b jl 0x493b3b */
        if ((int32_t)t133 < (int32_t)t134) {
        fl_z = (uint32_t)t133 == (uint32_t)t134; fl_s = ((int32_t)(uint32_t)(t133 - t134) < 0);
        goto L_493b3b;
        }
        fl_z = (uint32_t)t133 == (uint32_t)t134; fl_s = ((int32_t)(uint32_t)(t133 - t134) < 0);
        goto L_493c61;
        L_493c35: COVX(0x493c35);
        /* 493c35 mov eax, ecx */
        eax = ecx;
        /* 493c37 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 493c3c jmp 0x493c50 */
        goto L_493c50;
        L_493ded: COVX(0x493ded);
        /* 493ded movzx edx, word ptr [ebp + 0x6e] */
        edx = rd16z((gp(g, ebp) + 0x6e));
        /* 493df1 push edx */
        const uint32_t t135 = edx;
        esp -= 4; wr32(gp(g, esp), t135);
        /* 493df2 push eax */
        const uint32_t t136 = eax;
        esp -= 4; wr32(gp(g, esp), t136);
        /* 493df3 mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 493df6 push eax */
        const uint32_t t137 = eax;
        esp -= 4; wr32(gp(g, esp), t137);
        /* 493df7 call 0x494980 */
        CALL(sub_494980, 0x494980u, 0x493dfcu, 0, 0);
        /* 493dfc add esp, 0xc */
        const uint32_t t138 = (uint32_t)(esp + 0xcu);
        esp = t138;
        fl_z = t138 == 0; fl_s = ((int32_t)t138 < 0);
        goto L_493dff;
        L_493dd9: COVX(0x493dd9);
        /* 493dd9 cmp word ptr [ebp + 0x6e], ax */
        const uint32_t t139 = rd16z((gp(g, ebp) + 0x6e));
        const uint32_t t140 = (eax & 0xFFFFu);
        /* 493ddd jne 0x493ded */
        if ((uint16_t)t139 != (uint16_t)t140) {
        fl_z = (uint16_t)t139 == (uint16_t)t140; fl_s = ((int16_t)(uint16_t)(t139 - t140) < 0);
        goto L_493ded;
        }
        fl_z = (uint16_t)t139 == (uint16_t)t140; fl_s = ((int16_t)(uint16_t)(t139 - t140) < 0);
        goto L_493ddf;
        L_493dff: COVX(0x493dff);
        /* 493dff test byte ptr [ebp + 0x70], 0x2 */
        const uint32_t t141 = ((uint32_t)g[(uint32_t)(ebp + 0x70u)] & 0x2u);
        /* 493e03 je 0x493e56 */
        if (t141 == 0) {
        fl_z = t141 == 0; fl_s = ((int8_t)t141 < 0);
        goto L_493e56;
        }
        fl_z = t141 == 0; fl_s = ((int8_t)t141 < 0);
        goto L_493e05;
        L_493ddf: COVX(0x493ddf);
        /* 493ddf mov ebx, dword ptr [ebp + 0x4] */
        ebx = rd32((gp(g, ebp) + 0x4));
        /* 493de2 call 0x42b5a0 */
        CALL(sub_42b5a0, 0x42b5a0u, 0x493de7u, 0, 0);
        /* 493de7 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 493deb jmp 0x493dff */
        goto L_493dff;
        L_493e56: COVX(0x493e56);
        /* 493e56 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 493e5b lea ecx, [eax - 0x30] */
        ecx = (uint32_t)(eax + 0xffffffd0u);
        /* 493e5e cmp ecx, dword ptr [0x267053c] */
        const uint32_t t142 = ecx;
        const uint32_t t143 = rd32(g + (uint32_t)(0x267053cu));
        /* 493e64 jb 0x493c50 */
        if (t142 < t143) {
        fl_z = (uint32_t)t142 == (uint32_t)t143; fl_s = ((int32_t)(uint32_t)(t142 - t143) < 0);
        goto L_493c50;
        }
        fl_z = (uint32_t)t142 == (uint32_t)t143; fl_s = ((int32_t)(uint32_t)(t142 - t143) < 0);
        goto L_493e6a;
        L_493e05: COVX(0x493e05);
        /* 493e05 xor eax, eax */
        eax = 0u;
        /* 493e07 cmp word ptr [0x1a5a3f0], ax */
        const uint32_t t144 = rd16z(g + (uint32_t)(0x1a5a3f0u));
        const uint32_t t145 = (eax & 0xFFFFu);
        /* 493e0e jle 0x493e56 */
        if ((int16_t)(uint16_t)t144 <= (int16_t)(uint16_t)t145) {
        fl_z = (uint16_t)t144 == (uint16_t)t145; fl_s = ((int16_t)(uint16_t)(t144 - t145) < 0);
        goto L_493e56;
        }
        fl_z = (uint16_t)t144 == (uint16_t)t145; fl_s = ((int16_t)(uint16_t)(t144 - t145) < 0);
        goto L_493e10;
        L_493e6a: COVX(0x493e6a);
        /* 493e6a mov eax, ecx */
        eax = ecx;
        /* 493e6c mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 493e71 jmp 0x493c50 */
        goto L_493c50;
        L_493e10: COVX(0x493e10);
        /* 493e10 and dword ptr [0x25f02d8], 0xfff7ffff */
        const uint32_t t146 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xfff7ffffu);
        wr32(g + (uint32_t)(0x25f02d8u), t146);
        /* 493e1a xor ecx, ecx */
        ecx = 0u;
        /* 493e1c mov dword ptr [0x1a5582c], eax */
        wr32(g + (uint32_t)(0x1a5582cu), eax);
        /* 493e21 mov dword ptr [0x1a55828], eax */
        wr32(g + (uint32_t)(0x1a55828u), eax);
        /* 493e26 mov eax, dword ptr [0x1af1960] */
        eax = rd32(g + (uint32_t)(0x1af1960u));
        /* 493e2b mov word ptr [0x1a5a3f0], cx */
        wr16(g + (uint32_t)(0x1a5a3f0u), (ecx & 0xFFFFu));
        /* 493e32 mov byte ptr [0x1934758], cl */
        g[(uint32_t)(0x1934758u)] = (u8)(((ecx >> 0) & 0xFFu));
        /* 493e38 mov byte ptr [0x1934757], cl */
        g[(uint32_t)(0x1934757u)] = (u8)(((ecx >> 0) & 0xFFu));
        /* 493e3e mov ecx, eax */
        ecx = eax;
        /* 493e40 and eax, -0x2 */
        const uint32_t t147 = (uint32_t)(eax & 0xfffffffeu);
        eax = t147;
        /* 493e43 mov dword ptr [0x1af1960], eax */
        wr32(g + (uint32_t)(0x1af1960u), eax);
        /* 493e48 cmp ecx, eax */
        const uint32_t t148 = ecx;
        const uint32_t t149 = eax;
        /* 493e4a je 0x493e56 */
        if (t148 == t149) {
        fl_z = (uint32_t)t148 == (uint32_t)t149; fl_s = ((int32_t)(uint32_t)(t148 - t149) < 0);
        goto L_493e56;
        }
        fl_z = (uint32_t)t148 == (uint32_t)t149; fl_s = ((int32_t)(uint32_t)(t148 - t149) < 0);
        goto L_493e4c;
        L_493e4c: COVX(0x493e4c);
        /* 493e4c mov eax, 0x1 */
        eax = 0x1u;
        /* 493e51 call 0x41b1f0 */
        CALL(sub_41b1f0, 0x41b1f0u, 0x493e56u, 0, 0);
        goto L_493e56;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_493a90_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_493a90(s, g, SELF, 0); }
static void *nat_493a90(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x493A90U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_493a90(s, g, SELF, 1); else body_493a90_pc53(s, g, SELF);
    return memory;
}
