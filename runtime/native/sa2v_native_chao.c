/* Native replacement, Chao World batch (Vita profile evidence/chao-prof-20261027/log.txt, prof_from=1, 1 ms samples;
 * PERFORMANCE.md "Chao gardens"): the gardens run 5 logic ticks per drawn frame (frameskip auto, max 5) at 13.6-23.6 ms
 * per tick, and the hottest still-translated function in the Hero and Dark gardens is
 *   0x56F5C0 (Chao_Main -> 0x56CCF0 -> 0x56FC20 -> 0x56F5C0, recursive over the Chao model's node tree: per node the
 *            matrix push, motion 0x56EF80 / 0x56F180, the node spring and, for nodes with a vertex block, the per-vertex
 *            spring loop 0x56F940-0x56FB39 (x87, jump table for five special nodes)). With the sampler's entry-only
 *            marks the vertex loop is charged to 0x42F770 (njGetMatrix, the call right before it): 0x42F770 + 0x56F5C0
 *            were >= 12.2 % of all samples in the Dark garden, >= 7.6 % in Hero, >= 4.0 % in Neutral (per-second top 3).
 * It defines sub_56f5c0, so the link uses it instead of the translated one. Checked bit-identical to the translated
 * code at PC24 (CW 0x007F) and PC53 (CW 0x027F) by tools/x87sem/difftest/chao_native_diff.sh.
 * The body after the "generated" marker comes from tools/x87sem/difftest/chao_native_gen.sh (x86c, as in
 * sa2v_native_logic5.c: every memory access is the guest's, in the guest's order, at a 32-bit wrapped guest address).
 * Everything above the marker is sa2v_native_logic5.c's x86c support code, unchanged.
 *
 * Not reproduced (dead after the return, as in the other natives): FOP/FIP, the tag word and the status flags. */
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
static inline __attribute__((always_inline)) uint64_t fist64(double v, uint32_t cw) {
    const double r = rint_rc(v, (cw >> 10) & 3u);
    return (r >= -9223372036854775808.0 && r < 9223372036854775808.0) ? (uint64_t)(int64_t)r : UINT64_C(0x8000000000000000);
}
static inline void wr64(u8 *p, uint64_t v) { memcpy(p, &v, 8); }
#define X86C_FIST64(v) fist64((v), cw_)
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
/* ---- chao_prof (run.cfg chao_prof=N): sampled section timing inside the native 0x56F5C0 (one node in N): the whole node, each guest callee, the vertex
 * loop (fast or exact), the recursion. One timer pair costs ~0.5 us on the Vita and is subtracted (calibrated); the summary goes through NATLOG every
 * 4096 sampled nodes: average us per sampled node and the calls per node. A diagnostic: off (0) = one branch per node. ---- */
#if defined(__arm__)
extern uint64_t sa2v_plat_mono_us(void);
static inline uint64_t cp_now(void) { return sa2v_plat_mono_us(); }
#else
#include <time.h>
static inline uint64_t cp_now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u; }
#endif
int sa2v_chao_prof;
enum { CP_NV = 14 };
static const uint32_t cp_va[CP_NV] = {0x56ef80, 0x56f180, 0x429710, 0x429000, 0x42f770, 0x782700, 0x782760, 0x7806f0, 0x77fe10, 0x780280, 0x426e40, 0x426cc0, 0x56f5c0, 0x427470};
static struct { uint64_t node_us, vloop_us, verts, vloops, nodes, call_us[CP_NV], call_n[CP_NV]; uint32_t pick, cal; } cp;
static inline int cp_pick(void) { const int n = sa2v_chao_prof; if (n <= 0) return 0; if (++cp.pick < (uint32_t)n) return 0; cp.pick = 0; return 1; }
static inline uint32_t cp_cal(void) {
    if (!cp.cal) { const uint64_t c0 = cp_now(); for (int i = 0; i < 200; i++) (void)cp_now(); cp.cal = (uint32_t)((cp_now() - c0) * 1000u / 201u) + 1u; }
    return cp.cal;   /* ns per timer read */
}
static inline void cp_call(uint32_t va, uint64_t dt) {
    for (int i = 0; i < CP_NV; i++) if (cp_va[i] == va) { cp.call_us[i] += dt; cp.call_n[i]++; return; }
}
void sa2v_chao_prof_dump(void);
static inline void cp_node_done(uint64_t t0) {   /* a sampled node ended: t0 = its start */
    cp.node_us += cp_now() - t0; cp.nodes++;
    if (!(cp.nodes & 4095u)) sa2v_chao_prof_dump();
}
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (sw0 >> 11) & 7u; uint32_t swbase = sw0 & ~0x7D00u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase; \
    uint32_t cw_; { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; } \
    const uint32_t pc0_ = (cw_ >> 8) & 3u; uint32_t rc_host = cw_ & 0xC00u; (void)pc0_; (void)rc_host; \
    int prof_on = 0; uint64_t cp_t0 = 0, cp_v0 = 0; (void)prof_on; (void)cp_t0; (void)cp_v0;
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
        { const uint64_t cpc_ = prof_on ? cp_now() : 0; fn(s, (va), g); MARK(SELF); if (prof_on) cp_call((va), cp_now() - cpc_); } \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x7D00u; } \
        { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; rc_host = cw_ & 0xC00u; }   /* the callee's CW and host mode */ \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)

/* direct callees (translated, or natives elsewhere: 0x426E40 / 0x426CC0 sa2v_native_ninja*.c); 0x56F5C0 recurses */
gfn sub_42aab0, sub_4273b0, sub_427470, tsx_56ea30, tsx_56f180, sub_56ef80, sub_56f180, sub_56f5c0, sub_426cc0, sub_426e40, sub_429000, sub_429710, sub_42f770, sub_77fe10,
    sub_780280, sub_7806f0, sub_782700, sub_782760;

uint32_t sa2v_native_chao_calls[4];   /* per-function call counters (debugging) */

/* ---- 0x56F5C0 vertex spring loop 0x56F940-0x56FB39: float fast path (hand-written; chao_native_gen.sh inserts F56_DECL after
 * the prologue of body_56f5c0, F56_HOOK at the loop head 0x56F940 and F56_EXIT at the loop exit 0x56FB3F) ----
 * run.cfg chao_nat= (sa2v_chao_nat): 0 = off (default: the exact generated code only), 1 = on, 2 = verify (the fast path runs
 * first and its result is kept aside, then the exact code runs the whole loop and the two are compared at the loop exit;
 * mismatches and a summary are logged to stderr as "CHAONAT ...").
 * What it does: per vertex the loop does ~70 x87 operations (PC24: every result rounded to 24 bits, extended exponent range).
 * In PC24 + round-to-nearest a float operation gives the same result as the x87 one whenever the result is a normal
 * float (no overflow, no underflow), and a zero result is only right when it is an exact zero. So each iteration is computed
 * in float with NO writes; every loaded value must be finite (zero, or a normal float) and every result must be a normal
 * float, or a zero that is exact (sub: a == b, add: a == -b, mul: an operand is zero); otherwise the fast path stops at that
 * iteration and the exact code continues from there (registers and memory as after the earlier iterations). The five
 * arrays (ecx and edx written, edi/[esp+24h]/esi read, the two constants, the frame slots) must not overlap, so the order of
 * the guest's loads and stores cannot matter; otherwise the exact code runs. The frame scratch slots end as the last
 * iteration leaves them. NaN, infinities, subnormals, PC53, other rounding modes: exact code. */
#include <stdio.h>

#if defined(__arm__)
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));   /* Vita log.txt; stderr on the host */
#define NATLOG(...) do { char nl_[640]; snprintf(nl_, sizeof nl_, __VA_ARGS__); if (sa2v_d3d9_diag_log) sa2v_d3d9_diag_log(nl_); } while (0)
#else
#define NATLOG(...) do { fprintf(stderr, __VA_ARGS__); fputc(10, stderr); } while (0)
#endif
int sa2v_chao_nat;
extern int sa2v_chao_nat3;
uint32_t sa2v_chao_nat_st[8];   /* 0 loops seen, 1 fast complete, 2 fast partial, 3 declined at the first vertex, 4 verify ok, 5 verify MISMATCH, 6 vertices done fast, 7 verify skipped */
typedef struct { float s1c, s20, s18, s0c, s10, s14, s28, s2c; } f56_sl;
static inline uint32_t f56_u(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline int f56_nzu(uint32_t u) { return ((u & 0x7F800000u) - 0x00800000u) < 0x7F000000u; }   /* finite, normal, nonzero */
static inline int f56_inu(uint32_t u) { return f56_nzu(u) || !(u << 1); }                            /* an input: normal or +-0 */
static inline float f56_f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
/* r = a OP b is usable: a normal float, or a zero the x87 would give too (z = the exact-zero condition, evaluated only then) */
#define F56_OK(r, z) (f56_nzu(f56_u(r)) || (!(f56_u(r) << 1) && (z)))
#define F56_SUB(r, a, b) const float r = (a) - (b); if (!F56_OK(r, (a) == (b))) return 0;
#define F56_ADD(r, a, b) const float r = (a) + (b); if (!F56_OK(r, (a) == -(b))) return 0;
#define F56_MUL(r, a, b) const float r = (a) * (b); if (!F56_OK(r, !(f56_u(a) << 1) || !(f56_u(b) << 1))) return 0;
/* one vertex; 1 = done (memory written), 0 = not classified (nothing written) */
static inline __attribute__((always_inline)) int f56_iter(u8 *g, uint32_t ecx, uint32_t edx, uint32_t esi, uint32_t edi, uint32_t P, uint32_t idx, f56_sl *o) {
    const uint32_t uA = rd32(g + 0x8AF048u), uB = rd32(g + 0x905750u);
    const uint32_t uc0 = rd32(g + ecx), uc1 = rd32(g + ecx + 4), uc2 = rd32(g + ecx + 8);
    const uint32_t uw0 = rd32(g + edx), uw1 = rd32(g + edx + 4), uw2 = rd32(g + edx + 8), uw3 = rd32(g + edx + 12), uw4 = rd32(g + edx + 16), uw5 = rd32(g + edx + 20);
    const uint32_t ue0 = rd32(g + edi - 8), ue1 = rd32(g + edi - 4), ue2 = rd32(g + edi);
    const uint32_t up0 = rd32(g + P), up1 = rd32(g + P + 4), up2 = rd32(g + P + 8);
    const uint32_t us0 = rd32(g + esi), us1 = rd32(g + esi + 4), us2 = rd32(g + esi + 8);
    if (!(f56_inu(uA) & f56_inu(uB) & f56_inu(uc0) & f56_inu(uc1) & f56_inu(uc2) & f56_inu(uw0) & f56_inu(uw1) & f56_inu(uw2) &
          f56_inu(uw3) & f56_inu(uw4) & f56_inu(uw5) & f56_inu(ue0) & f56_inu(ue1) & f56_inu(ue2) & f56_inu(up0) & f56_inu(up1) &
          f56_inu(up2) & f56_inu(us0) & f56_inu(us1) & f56_inu(us2))) return 0;
    const float A = f56_f(uA), B = f56_f(uB), c0 = f56_f(uc0), c1 = f56_f(uc1), c2 = f56_f(uc2);
    const float w0 = f56_f(uw0), w1 = f56_f(uw1), w2 = f56_f(uw2), w3 = f56_f(uw3), w4 = f56_f(uw4), w5 = f56_f(uw5);
    const float e0 = f56_f(ue0), e1 = f56_f(ue1), e2 = f56_f(ue2), p0 = f56_f(up0), p1 = f56_f(up1), p2 = f56_f(up2);
    const float t0_ = f56_f(us0), t1_ = f56_f(us1), t2_ = f56_f(us2);
    F56_SUB(d0r, w0, e0) F56_SUB(d1r, w1, e1) F56_SUB(d2r, w2, e2)
    const float d0 = d0r > A ? A : d0r < B ? B : d0r, d1 = d1r > A ? A : d1r < B ? B : d1r, d2 = d2r > A ? A : d2r < B ? B : d2r;
    F56_MUL(m0, d0, w3) F56_ADD(u0, m0, w0) F56_ADD(v0, u0, c0)
    F56_MUL(m1, d1, w3) F56_ADD(u1, m1, w1) F56_ADD(v1, u1, c1)
    F56_MUL(m2, w3, d2) F56_ADD(u2, m2, w2) F56_ADD(v2, u2, c2)
    F56_SUB(q0, v0, p0) F56_SUB(q1, v1, p1) F56_SUB(q2, v2, p2)
    F56_MUL(n0, w4, q0) F56_SUB(r0, w0, n0) F56_MUL(x0, r0, w5)
    F56_MUL(n1, w4, q1) F56_SUB(r1, w1, n1) F56_MUL(x1, r1, w5)
    F56_MUL(n2, w4, q2) F56_SUB(r2, w2, n2) F56_MUL(x2, w5, r2)
    F56_ADD(y0, t0_, q0) F56_ADD(y1, t1_, q1) F56_ADD(y2, q2, t2_)
    /* all checks passed: the stores, in the guest's order */
    memcpy(g + edx, &x0, 4); memcpy(g + edx + 4, &x1, 4); memcpy(g + edx + 8, &x2, 4);
    if (idx > 4u || idx == 2u) { memcpy(g + ecx, &v0, 4); memcpy(g + ecx + 4, &v1, 4); memcpy(g + ecx + 8, &v2, 4); }
    memcpy(g + ecx + 12, &y0, 4); memcpy(g + ecx + 16, &y1, 4); memcpy(g + ecx + 20, &y2, 4);
    o->s1c = v0; o->s20 = v1; o->s18 = v2; o->s0c = q0; o->s10 = q1; o->s14 = q2; o->s28 = w5; o->s2c = r2;
    return 1;
}
static inline int f56_ovl(uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1) { return a0 < b1 && b0 < a1; }
#define F56_MAXN 1024u
static uint8_t f56_pre[2 * 24 * F56_MAXN + 0x40], f56_post[2 * 24 * F56_MAXN + 0x40];
static struct { uint32_t ecx, edx, esi, edi, eax, esp, n; } f56_exp;
/* 0 = nothing done (exact code runs everything), 1 = the whole loop done (state as at the loop exit), 2 = the first k vertices
 * done (state as after them; the exact code continues), 3 = verify: the result is kept aside, memory restored, exact code runs */
static uint32_t f56_run(u8 *g, uint32_t esp, uint32_t *pecx, uint32_t *pedx, uint32_t *pesi, uint32_t *pedi, uint32_t *peax, int verify) {
    sa2v_chao_nat_st[0]++;
    const uint32_t ecx0 = *pecx, edx0 = *pedx, esi0 = *pesi, edi0 = *pedi;
    const uint32_t P0 = rd32(g + (uint32_t)(esp + 0x24u)), idx = rd32(g + (uint32_t)(esp + 0x30u)), lim = rd32(g + (uint32_t)(esp + 0x34u));
    if (lim <= ecx0 || edi0 < 8u) { sa2v_chao_nat_st[3]++; return 0; }
    const uint64_t N = ((uint64_t)(lim - ecx0) + 23u) / 24u;
    if (N > (verify ? F56_MAXN : 4096u)) { sa2v_chao_nat_st[3]++; return 0; }
    const uint64_t w1l = ecx0, w1h = ecx0 + 24u * N, w2l = edx0, w2h = edx0 + 24u * N, fl = (uint64_t)esp + 0x0Cu, fh = (uint64_t)esp + 0x38u;
    const uint64_t r1l = edi0 - 8u, r1h = r1l + 12u * N, r2l = P0, r2h = P0 + 12u * N, r3l = esi0, r3h = esi0 + 12u * N;
    if (w1h > 0x100000000ull || w2h > 0x100000000ull || fh > 0x100000000ull || r1h > 0x100000000ull || r2h > 0x100000000ull ||
        r3h > 0x100000000ull || f56_ovl(w1l, w1h, w2l, w2h) || f56_ovl(w1l, w1h, fl, fh) || f56_ovl(w2l, w2h, fl, fh) ||
        f56_ovl(w1l, w1h, r1l, r1h) || f56_ovl(w1l, w1h, r2l, r2h) || f56_ovl(w1l, w1h, r3l, r3h) ||
        f56_ovl(w2l, w2h, r1l, r1h) || f56_ovl(w2l, w2h, r2l, r2h) || f56_ovl(w2l, w2h, r3l, r3h) ||
        f56_ovl(fl, fh, r1l, r1h) || f56_ovl(fl, fh, r2l, r2h) || f56_ovl(fl, fh, r3l, r3h) ||
        f56_ovl(w1l, w1h, 0x8AF048u, 0x8AF04Cu) || f56_ovl(w1l, w1h, 0x905750u, 0x905754u) ||
        f56_ovl(w2l, w2h, 0x8AF048u, 0x8AF04Cu) || f56_ovl(w2l, w2h, 0x905750u, 0x905754u) ||
        f56_ovl(fl, fh, 0x8AF048u, 0x8AF04Cu) || f56_ovl(fl, fh, 0x905750u, 0x905754u)) { sa2v_chao_nat_st[3]++; return 0; }
    const uint32_t n24 = (uint32_t)(24u * N);
    if (verify) { memcpy(f56_pre, g + ecx0, n24); memcpy(f56_pre + n24, g + edx0, n24); memcpy(f56_pre + 2u * n24, g + (uint32_t)(esp + 0x0Cu), 0x2C); }
    uint32_t k = 0; f56_sl sl;
    const int pf = (sa2v_chao_nat3 & 8) != 0;   /* chao_nat3 bit 8: software prefetch of the five streams (a hint: no effect on the result) */
    for (; k < N; k++) {
        if (pf) { __builtin_prefetch(g + (uint32_t)(ecx0 + 24u * (k + 4u))); __builtin_prefetch(g + (uint32_t)(edx0 + 24u * (k + 4u))); __builtin_prefetch(g + (uint32_t)(esi0 + 12u * (k + 8u)));
                  __builtin_prefetch(g + (uint32_t)(edi0 + 12u * (k + 8u))); __builtin_prefetch(g + (uint32_t)(P0 + 12u * (k + 8u))); }
        if (!f56_iter(g, ecx0 + 24u * k, edx0 + 24u * k, esi0 + 12u * k, edi0 + 12u * k, P0 + 12u * k, idx, &sl)) break;
    }
    sa2v_chao_nat_st[6] += k;
    if (!k) { sa2v_chao_nat_st[3]++; return 0; }
    const uint32_t esp24 = (uint32_t)(esp + 0x24u);
    { const uint32_t pn = P0 + 12u * k; wr32(g + esp24, pn); }
    memcpy(g + esp + 0x1C, &sl.s1c, 4); memcpy(g + esp + 0x20, &sl.s20, 4); memcpy(g + esp + 0x18, &sl.s18, 4); memcpy(g + esp + 0x0C, &sl.s0c, 4);
    memcpy(g + esp + 0x10, &sl.s10, 4); memcpy(g + esp + 0x14, &sl.s14, 4); memcpy(g + esp + 0x28, &sl.s28, 4); memcpy(g + esp + 0x2C, &sl.s2c, 4);
    *pecx = ecx0 + 24u * k; *pedx = edx0 + 24u * k; *pesi = esi0 + 12u * k; *pedi = edi0 + 12u * k; *peax = idx;
    if (k < N) {
        sa2v_chao_nat_st[2]++;
        if (verify) {   /* a partial run cannot be compared at the loop exit: undo it */
            memcpy(g + ecx0, f56_pre, n24); memcpy(g + edx0, f56_pre + n24, n24); memcpy(g + (uint32_t)(esp + 0x0Cu), f56_pre + 2u * n24, 0x2C);
            *pecx = ecx0; *pedx = edx0; *pesi = esi0; *pedi = edi0; sa2v_chao_nat_st[7]++; return 0;
        }
        return 2;
    }
    sa2v_chao_nat_st[1]++;
    if (!verify) return 1;
    memcpy(f56_post, g + ecx0, n24); memcpy(f56_post + n24, g + edx0, n24); memcpy(f56_post + 2u * n24, g + (uint32_t)(esp + 0x0Cu), 0x2C);
    f56_exp.ecx = *pecx; f56_exp.edx = *pedx; f56_exp.esi = *pesi; f56_exp.edi = *pedi; f56_exp.eax = idx; f56_exp.esp = esp; f56_exp.n = (uint32_t)N;
    memcpy(g + ecx0, f56_pre, n24); memcpy(g + edx0, f56_pre + n24, n24); memcpy(g + (uint32_t)(esp + 0x0Cu), f56_pre + 2u * n24, 0x2C);
    *pecx = ecx0; *pedx = edx0; *pesi = esi0; *pedi = edi0;
    return 3;
}
/* verify: at the exact loop exit compare the kept-aside fast result */
static void f56_check(u8 *g, uint32_t esp, uint32_t ecx, uint32_t edx, uint32_t esi, uint32_t edi, uint32_t eax) {
    const uint32_t n24 = 24u * f56_exp.n, ecx0 = f56_exp.ecx - n24, edx0 = f56_exp.edx - n24;
    int bad = ecx != f56_exp.ecx || edx != f56_exp.edx || esi != f56_exp.esi || edi != f56_exp.edi || eax != f56_exp.eax || esp != f56_exp.esp;
    const char *what = bad ? "regs" : "";
    if (!bad && memcmp(g + ecx0, f56_post, n24)) { bad = 1; what = "vertex array"; }
    if (!bad && memcmp(g + edx0, f56_post + n24, n24)) { bad = 1; what = "spring array"; }
    if (!bad && memcmp(g + (uint32_t)(esp + 0x0Cu), f56_post + 2u * n24, 0x2C)) { bad = 1; what = "frame slots"; }
    if (bad) {
        sa2v_chao_nat_st[5]++;
        if (sa2v_chao_nat_st[5] <= 20) NATLOG("CHAONAT MISMATCH #%u (%s) n=%u ecx %08x/%08x edx %08x/%08x eax %08x/%08x", sa2v_chao_nat_st[5], what, f56_exp.n,
                                               ecx, f56_exp.ecx, edx, f56_exp.edx, eax, f56_exp.eax);
    } else sa2v_chao_nat_st[4]++;
    if (((sa2v_chao_nat_st[4] + sa2v_chao_nat_st[5]) & 1023u) == 1u)
        NATLOG("CHAONAT loops %u fast-complete %u partial %u declined %u verify-ok %u MISMATCH %u verts-fast %u skipped %u", sa2v_chao_nat_st[0], sa2v_chao_nat_st[1],
                sa2v_chao_nat_st[2], sa2v_chao_nat_st[3], sa2v_chao_nat_st[4], sa2v_chao_nat_st[5], sa2v_chao_nat_st[6], sa2v_chao_nat_st[7]);
}
#define F56_DECL int f56_off = 0, f56_ver = 0;
#define F56_HOOK \
    if (!f56_off) { \
        f56_off = 1; \
        if (prof_on) { cp_v0 = cp_now(); cp.verts += (uint64_t)((rd32(g + (uint32_t)(esp + 0x34u)) - ecx) / 24u); cp.vloops++; } \
        if (p24 && sa2v_chao_nat && (cw_ & 0xC00u) == 0 && rc_host == 0) { \
            const uint32_t r_ = f56_run(g, esp, &ecx, &edx, &esi, &edi, &eax, sa2v_chao_nat == 2); \
            if (r_ == 1) { const uint32_t l_ = rd32(g + (uint32_t)(esp + 0x34u)); fl_z = ecx == l_; fl_s = ((int32_t)(ecx - l_) < 0); goto L_56fb3f; } \
            if (r_ == 3) f56_ver = 1; \
        } \
    }
#define F56_EXIT if (cp_v0) { cp.vloop_us += cp_now() - cp_v0; cp_v0 = 0; } if (f56_ver) { f56_ver = 0; f56_check(g, esp, ecx, edx, esi, edi, eax); }
/* per node (the sibling loop head 0x56F5D5): close the previous sampled node, maybe start one; chao_nat3 bit 8 also prefetches the child and sibling nodes */
#define F56_NODE { if (cp_t0) { cp_node_done(cp_t0); cp_t0 = 0; } prof_on = cp_pick(); if (prof_on) { (void)cp_cal(); cp_t0 = cp_now(); } \
        if (sa2v_chao_nat3 & 8) { const uint32_t c_ = rd32(g + (uint32_t)(ebx + 0x2cu)), sb_ = rd32(g + (uint32_t)(ebx + 0x30u)); \
            __builtin_prefetch(g + c_); __builtin_prefetch(g + c_ + 64u); __builtin_prefetch(g + c_ + 128u); __builtin_prefetch(g + sb_); __builtin_prefetch(g + sb_ + 64u); __builtin_prefetch(g + sb_ + 128u); } }
#define CP_OUT if (cp_t0) { cp_node_done(cp_t0); cp_t0 = 0; }

/* ---- gated x86c natives (chao_native_gen.sh GATED list): 0x56EA30 (Chao motion keyframe interpolation, called per node by 0x56EF80 in the
 * tick and in the display pass; ~1 % of the Neutral samples). run.cfg chao_nat2= (sa2v_chao_nat2): 0 = the translated function (default, linked
 * renamed tsx_56ea30, CMake sa2v_tsx_gen), 1 = native, 2 = verify: the native runs first, its registers and the memory it may touch (the stack
 * window [ESP-100h, ESP+10h) and the matrix at [0x1A557FC] + 30h) are kept aside, everything is restored, the translated function runs for real and
 * the two are compared ("CHAONAT2" lines through NATLOG). ---- */
int sa2v_chao_nat2;
typedef void *n2_fn(void *, uint32_t, void *);
void sa2v_chao_prof_dump(void) {
    const double c = cp.cal / 1000.0, nn = cp.nodes ? (double)cp.nodes : 1.0;
    uint64_t ncalls = 0; for (int i = 0; i < CP_NV; i++) ncalls += cp.call_n[i];
    const double rec = (double)cp.call_us[12] - (double)cp.call_n[12] * c, node = (double)cp.node_us - 2.0 * c * (double)ncalls - rec;   /* this node's own time (recursion out) */
    double sum = 0; char b[330]; int l = 0;
    for (int i = 0; i < CP_NV; i++) {
        if (i == 12 || !cp.call_n[i]) continue;
        const double u = (double)cp.call_us[i] - (double)cp.call_n[i] * c; sum += u;
        l += snprintf(b + l, sizeof b - (size_t)l, " %x %.2f(x%.2f)", cp_va[i], u / nn, (double)cp.call_n[i] / nn);
    }
    NATLOG("CHAOPROF %u sampled nodes (1 in %d), per node us: own %.2f = callees %.2f + vertex loop %.2f (%.1f vertices, %.2f loops) + rest %.2f | recursion %.2f%s",
           (unsigned)cp.nodes, sa2v_chao_prof, node / nn, sum / nn, (double)cp.vloop_us / nn, (double)cp.verts / nn, (double)cp.vloops / nn, (node - sum - (double)cp.vloop_us) / nn, rec / nn, b);
}
static uint32_t n2_calls, n2_bad;
/* word compare that accepts two different NaN payloads (a stored NaN's quiet bit differs between the x87 copy and a float copy; the difftests do the same) */
static int n2_diff(const u8 *x, const u8 *y, uint32_t n) {
    if (!memcmp(x, y, n)) return 0;
    for (uint32_t i = 0; i + 4 <= n; i += 4) {
        const uint32_t a = rd32(x + i), b = rd32(y + i);
        if (a != b && !(((a & 0x7F800000u) == 0x7F800000u && (a & 0x7FFFFFu)) && ((b & 0x7F800000u) == 0x7F800000u && (b & 0x7FFFFFu)))) return 1;
    }
    return 0;
}
typedef struct { uint32_t a[2], n[2]; } n2_win;
typedef void n2_winfn(const u8 *s, const u8 *g, n2_win *w);
static void n2_win_none(const u8 *s, const u8 *g, n2_win *w) { (void)s; (void)g; w->n[0] = w->n[1] = 0; }
/* 0x56F180: the Chao data block D = [node + 34h]: words written at D+100h.. and D+5C0h..D+800h */
static void n2_win_56f180(const u8 *s, const u8 *g, n2_win *w) {
    const uint32_t D = rd32(g + (uint32_t)(rd32(s + N_EAX) + 0x34u));
    w->a[0] = D + 0x100u; w->n[0] = 0x10; w->a[1] = D + 0x5C0u; w->n[1] = 0x240;
}
static __attribute__((noinline)) void *gated_verify(void *state, uint32_t pc, void *memory, n2_fn nat, n2_fn tsx, const char *name, n2_winfn *winfn) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    static const unsigned ro[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    uint32_t r0[8], r1[8]; uint16_t cw0, sw0, cw1, sw1;
    for (int i = 0; i < 8; i++) r0[i] = rd32(s + ro[i]);
    memcpy(&cw0, s + N_CW, 2); memcpy(&sw0, s + N_SW, 2);
    const uint32_t E = r0[7], M = rd32(g + 0x1A557FCu);
    n2_win w; winfn(s, g, &w);
    enum { SW = 0x110, MW = 0xC0, XW = 0x260 };
    u8 a[SW + MW + 4 + XW], b[SW + MW + 4 + XW];
    uint32_t xo[2] = {SW + MW + 4, SW + MW + 4 + w.n[0]};
    memcpy(a, g + (uint32_t)(E - 0x100u), SW); memcpy(a + SW, g + M, MW); memcpy(a + SW + MW, g + 0x1A557FCu, 4);
    for (int k = 0; k < 2; k++) if (w.n[k]) memcpy(a + xo[k], g + w.a[k], w.n[k]);
    nat(state, pc, memory);
    for (int i = 0; i < 8; i++) r1[i] = rd32(s + ro[i]);
    memcpy(&cw1, s + N_CW, 2); memcpy(&sw1, s + N_SW, 2);
    memcpy(b, g + (uint32_t)(E - 0x100u), SW); memcpy(b + SW, g + M, MW); memcpy(b + SW + MW, g + 0x1A557FCu, 4);
    for (int k = 0; k < 2; k++) if (w.n[k]) memcpy(b + xo[k], g + w.a[k], w.n[k]);
    for (int i = 0; i < 8; i++) wr32(s + ro[i], r0[i]);
    memcpy(s + N_CW, &cw0, 2); memcpy(s + N_SW, &sw0, 2);
    memcpy(g + (uint32_t)(E - 0x100u), a, SW); memcpy(g + M, a + SW, MW); memcpy(g + 0x1A557FCu, a + SW + MW, 4);
    for (int k = 0; k < 2; k++) if (w.n[k]) memcpy(g + w.a[k], a + xo[k], w.n[k]);
    tsx(state, pc, memory);
    int bad = 0; const char *what = "";
    int ri = -1; uint32_t rv = 0;
    for (int i = 0; i < 8 && !bad; i++) if (rd32(s + ro[i]) != r1[i]) { bad = 1; what = "regs"; ri = i; rv = rd32(s + ro[i]); }
    { uint16_t c, wd; memcpy(&c, s + N_CW, 2); memcpy(&wd, s + N_SW, 2); if (!bad && (c != cw1 || ((wd ^ sw1) & 0x3800))) { bad = 1; what = "cw/top"; } }
    if (!bad && n2_diff(g + (uint32_t)(E - 0x100u), b, SW)) { bad = 1; what = "stack window"; }
    if (!bad && n2_diff(g + M, b + SW, MW)) { bad = 1; what = "matrix"; }
    if (!bad && n2_diff(g + 0x1A557FCu, b + SW + MW, 4)) { bad = 1; what = "matrix pointer"; }
    for (int k = 0; k < 2 && !bad; k++) if (w.n[k] && n2_diff(g + w.a[k], b + xo[k], w.n[k])) { bad = 1; what = "data block"; }
    n2_calls++;
    if (bad) { n2_bad++; if (n2_bad <= 10) NATLOG("CHAONAT2 %s MISMATCH #%u (%s) calls %u reg %d native %08x translated %08x", name, n2_bad, what, n2_calls, ri, ri >= 0 ? r1[ri] : 0u, rv); }
    if ((n2_calls & 0x3FFFu) == 1u) NATLOG("CHAONAT2 %s calls %u mismatches %u", name, n2_calls, n2_bad);
    return memory;
}
static inline __attribute__((always_inline)) void *gated_run(void *state, uint32_t pc, void *memory, n2_fn nat, n2_fn tsx, const char *name, int m, n2_winfn *winfn) {
    if (m == 0) return tsx(state, pc, memory);
    if (m == 1) return nat(state, pc, memory);
    return gated_verify(state, pc, memory, nat, tsx, name, winfn);
}
extern int sa2v_chao_nat3;
#define N3MODE(bit) ((sa2v_chao_nat3 & (bit)) ? ((sa2v_chao_nat3 & 4) ? 2 : 1) : 0)
#define GATED_MODE_56ea30 (sa2v_chao_nat2)
#define GATED_WIN_56ea30 n2_win_none
#define GATED_MODE_56f180 N3MODE(2)
#define GATED_WIN_56f180 n2_win_56f180
#define GATED_WRAPPER(va) void *sub_##va(void *state, uint32_t pc, void *memory) { return gated_run(state, pc, memory, nat_##va, tsx_##va, #va, GATED_MODE_##va, GATED_WIN_##va); }

/* ---- guest 0x00780280: the Chao vertex transform loop (EAX = n, ECX = source vertices (12 bytes each), EDX = destination, cdecl-less; 17 instructions:
 * for each vertex a guest call of njCalcPoint 0x426CC0 (EAX = the current matrix [0x1A557FC], point flag 0)). OBJPROF + sizes: the loop was
 * translated code making a guest call into the native 0x426CC0 per vertex (~2300 vertices per tick in the gardens, 0x56F5C0's unwrapped
 * remainder). Native: the same arithmetic as sa2v_native_ninja.c's sub_426cc0 (calc_f / calc_d: PC24 float products, PC53 double), sequentially
 * per vertex (aliasing of source and destination behaves as the guest's), no state round trip.
 * Out (n > 0): EAX = M, ECX = ECX + 12n, EDX = EDX + 12(n-1), ESI/EDI restored, ESP = E + 4 (plain ret); (n == 0): registers unchanged.
 * The stack words the guest leaves below ESP are written identically: [E-4] = EDI, [E-8] = ESI, [E-0Ch] = 0 (the pushed flag), [E-10h] = 0x78029B.
 * Key: run.cfg chao_nat3= (sa2v_chao_nat3): bit 1 (1) = this native, bit 2 (2) = 0x56F180 native, bit 4 (4) = verify mode for the enabled ones. ---- */
int sa2v_chao_nat3;
void *tsx_780280(void *, uint32_t, void *);
static inline void n780_calc(const u8 *m, const u8 *v, u8 *o, int p24) {
    float r0, r1, r2;
    if (p24) {
        float x = ldf(m + 0x04) * ldf(v + 4) + ldf(m + 0x00) * ldf(v + 0); x = x + ldf(m + 0x08) * ldf(v + 8);
        float y = ldf(m + 0x10) * ldf(v + 0) + ldf(m + 0x14) * ldf(v + 4); y = y + ldf(m + 0x18) * ldf(v + 8);
        float z = ldf(m + 0x20) * ldf(v + 0) + ldf(m + 0x24) * ldf(v + 4); z = z + ldf(m + 0x28) * ldf(v + 8);
        x = ldf(m + 0x0C) + x; y = ldf(m + 0x1C) + y; z = ldf(m + 0x2C) + z;
        r0 = x; r1 = y; r2 = z;
    } else {
        double x = (double)ldf(m + 0x04) * ldf(v + 4) + (double)ldf(m + 0x00) * ldf(v + 0); x = x + (double)ldf(m + 0x08) * ldf(v + 8);
        double y = (double)ldf(m + 0x10) * ldf(v + 0) + (double)ldf(m + 0x14) * ldf(v + 4); y = y + (double)ldf(m + 0x18) * ldf(v + 8);
        double z = (double)ldf(m + 0x20) * ldf(v + 0) + (double)ldf(m + 0x24) * ldf(v + 4); z = z + (double)ldf(m + 0x28) * ldf(v + 8);
        float fx = (float)x, fy = (float)y, fz = (float)z;
        r0 = (float)((double)ldf(m + 0x0C) + fx); r1 = (float)((double)ldf(m + 0x1C) + fy); r2 = (float)((double)ldf(m + 0x2C) + fz);
    }
    memcpy(o, &r0, 4); memcpy(o + 4, &r1, 4); memcpy(o + 8, &r2, 4);
}
static void n780_run(u8 *s, u8 *g) {
    const uint32_t E = rd32(s + N_ESP), n = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX);
    wr32(g + (uint32_t)(E - 4u), rd32(s + N_EDI));
    if (n) {
        const uint32_t M = rd32(g + 0x1A557FCu);
        const int p24 = pc24(s);
        wr32(g + (uint32_t)(E - 8u), rd32(s + N_ESI)); wr32(g + (uint32_t)(E - 12u), 0u); wr32(g + (uint32_t)(E - 16u), 0x78029Bu);
        const u8 *m = g + M;
        const int pf = (sa2v_chao_nat3 & 8) != 0;
        for (uint32_t i = 0; i < n; i++) {
            if (pf) { __builtin_prefetch(g + (uint32_t)(ecx + 12u * (i + 8u))); __builtin_prefetch(g + (uint32_t)(edx + 12u * (i + 8u))); }
            n780_calc(m, g + (uint32_t)(ecx + 12u * i), g + (uint32_t)(edx + 12u * i), p24);
        }
        wr32(s + N_EAX, M); wr32(s + N_ECX, ecx + 12u * n); wr32(s + N_EDX, edx + 12u * (n - 1u));
    }
    wr32(s + N_ESP, E + 4u);
}
static uint32_t n780_calls, n780_bad;
static uint8_t n780_pre[2 * 12 * 1024 + 0x40], n780_post[2 * 12 * 1024 + 0x40];
void *sub_780280(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const int mode = (sa2v_chao_nat3 & 1) ? ((sa2v_chao_nat3 & 4) ? 2 : 1) : 0;
    if (mode == 0) return tsx_780280(state, pc, memory);
    MARK(0x780280u);
    if (mode == 1) { n780_run(s, g); return memory; }
    /* verify: native first (destination + stack words + registers kept aside), restore, translated for real, compare */
    const uint32_t E = rd32(s + N_ESP), n = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX);
    if (n > 1024u) return tsx_780280(state, pc, memory);
    static const unsigned ro[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    uint32_t r0[8], r1[8];
    for (int i = 0; i < 8; i++) r0[i] = rd32(s + ro[i]);
    const uint32_t dn = 12u * n;
    memcpy(n780_pre, g + edx, dn); memcpy(n780_pre + dn, g + (uint32_t)(E - 0x20u), 0x24);
    n780_run(s, g);
    for (int i = 0; i < 8; i++) r1[i] = rd32(s + ro[i]);
    memcpy(n780_post, g + edx, dn); memcpy(n780_post + dn, g + (uint32_t)(E - 0x20u), 0x24);
    for (int i = 0; i < 8; i++) wr32(s + ro[i], r0[i]);
    memcpy(g + edx, n780_pre, dn); memcpy(g + (uint32_t)(E - 0x20u), n780_pre + dn, 0x24);
    (void)ecx;
    tsx_780280(state, pc, memory);
    int bad = 0; const char *what = "";
    for (int i = 0; i < 8 && !bad; i++) if (rd32(s + ro[i]) != r1[i]) { bad = 1; what = "regs"; }
    if (!bad && n2_diff(g + edx, n780_post, dn)) { bad = 1; what = "vertices"; }
    if (!bad && n2_diff(g + (uint32_t)(E - 0x20u), n780_post + dn, 0x24)) { bad = 1; what = "stack words"; }
    n780_calls++;
    if (bad) { n780_bad++; if (n780_bad <= 10) NATLOG("CHAONAT3 0x780280 MISMATCH #%u (%s) n=%u calls %u", n780_bad, what, n, n780_calls); }
    if ((n780_calls & 0x3FFFu) == 1u) NATLOG("CHAONAT3 0x780280 calls %u mismatches %u", n780_calls, n780_bad);
    return memory;
}

/* ==== generated by tools/x87sem/difftest/chao_native_gen.sh (do not edit below; regenerate) ==== */
static inline __attribute__((always_inline)) void body_56f5c0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    F56_DECL
        L_56f5c0: COVX(0x56f5c0);
        /* 56f5c0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 56f5c1 mov ebp, esp */
        ebp = esp;
        /* 56f5c3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 56f5c6 sub esp, 0x44 */
        const uint32_t t2 = (uint32_t)(esp - 0x44u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 56f5c9 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 56f5ca mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 56f5cd push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 56f5ce mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f5d4 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_56f5d5;
        L_56f5d5: COVX(0x56f5d5); F56_NODE
        /* 56f5d5 mov eax, dword ptr [ebx + 0x4] */
        eax = rd32((gp(g, ebx) + 0x4));
        /* 56f5d8 mov dword ptr [esp + 0x24], eax */
        wr32((gp(g, esp) + 0x24), eax);
        /* 56f5dc lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 56f5df cmp eax, dword ptr [0x2670588] */
        const uint32_t t7 = eax;
        const uint32_t t8 = rd32(g + (uint32_t)(0x2670588u));
        /* 56f5e5 ja 0x56f5f5 */
        if (t7 > t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_56f5f5;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_56f5e7;
        L_56f5f5: COVX(0x56f5f5);
        /* 56f5f5 mov eax, ebx */
        eax = ebx;
        /* 56f5f7 call 0x56ef80 */
        CALL(sub_56ef80, 0x56ef80u, 0x56f5fcu, 0, 0);
        /* 56f5fc mov esi, dword ptr [ebp + 0x8] */
        esi = rd32((gp(g, ebp) + 0x8));
        /* 56f5ff mov eax, esi */
        eax = esi;
        /* 56f601 call 0x56f180 */
        CALL(sub_56f180, 0x56f180u, 0x56f606u, 0, 0);
        /* 56f606 cmp dword ptr [ebx + 0x94], 0x0 */
        const uint32_t t9 = rd32((gp(g, ebx) + 0x94));
        const uint32_t t10 = 0x0u;
        /* 56f60d jne 0x56fb41 */
        if (t9 != t10) {
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_56fb41;
        }
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_56f613;
        L_56f5e7: COVX(0x56f5e7);
        /* 56f5e7 mov ecx, 0xc */
        ecx = 0xcu;
        /* 56f5ec mov edi, eax */
        edi = eax;
        /* 56f5ee rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 56f5f0 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_56f5f5;
        L_56fb41: COVX(0x56fb41);
        /* 56fb41 cmp dword ptr [ebx + 0x98], 0x0 */
        const uint32_t t11 = rd32((gp(g, ebx) + 0x98));
        const uint32_t t12 = 0x0u;
        /* 56fb48 je 0x56fbbb */
        if (t11 == t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_56fbbb;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_56fb4a;
        L_56f613: COVX(0x56f613);
        /* 56f613 cmp dword ptr [ebx + 0x98], 0x0 */
        const uint32_t t13 = rd32((gp(g, ebx) + 0x98));
        const uint32_t t14 = 0x0u;
        /* 56f61a jne 0x56fb4a */
        if (t13 != t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_56fb4a;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_56f620;
        L_56fbbb: COVX(0x56fbbb);
        /* 56fbbb mov eax, dword ptr [ebx + 0x2c] */
        eax = rd32((gp(g, ebx) + 0x2c));
        /* 56fbbe inc word ptr [0x1aed2d4] */
        const uint32_t t15 = (uint32_t)(rd16z(g + (uint32_t)(0x1aed2d4u)) + 1u);
        wr16(g + (uint32_t)(0x1aed2d4u), t15);
        /* 56fbc5 test eax, eax */
        const uint32_t t16 = (eax & eax);
        /* 56fbc7 je 0x56fbd6 */
        if (t16 == 0) {
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_56fbd6;
        }
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_56fbc9;
        L_56fb4a: COVX(0x56fb4a);
        /* 56fb4a cmp dword ptr [ebx + 0xa4], 0x0 */
        const uint32_t t17 = rd32((gp(g, ebx) + 0xa4));
        const uint32_t t18 = 0x0u;
        /* 56fb51 fld dword ptr [ebx + 0xa0] */
        const double t19 = (double)ldf((gp(g, ebx) + 0xa0));
        /* 56fb57 je 0x56fb82 */
        if (t17 == t18) {
        { const double n0_ = t19; x[0] = n0_; }
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_56fb82;
        }
        { const double n0_ = t19; x[0] = n0_; }
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_56fb59;
        L_56f620: COVX(0x56f620);
        /* 56f620 mov ecx, dword ptr [esi + 0x34] */
        ecx = rd32((gp(g, esi) + 0x34));
        /* 56f623 mov eax, dword ptr [ecx + 0xa0] */
        eax = rd32((gp(g, ecx) + 0xa0));
        /* 56f629 test al, 0x20 */
        const uint32_t t20 = (((eax >> 0) & 0xFFu) & 0x20u);
        /* 56f62b je 0x56fbbb */
        if (t20 == 0) {
        fl_z = t20 == 0; fl_s = ((int8_t)t20 < 0);
        goto L_56fbbb;
        }
        fl_z = t20 == 0; fl_s = ((int8_t)t20 < 0);
        goto L_56f631;
        L_56fbd6: COVX(0x56fbd6);
        /* 56fbd6 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56fbdc lea eax, [esi - 0x30] */
        eax = (uint32_t)(esi + 0xffffffd0u);
        /* 56fbdf cmp eax, dword ptr [0x267053c] */
        const uint32_t t21 = eax;
        const uint32_t t22 = rd32(g + (uint32_t)(0x267053cu));
        /* 56fbe5 jb 0x56fbef */
        if (t21 < t22) {
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_56fbef;
        }
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_56fbe7;
        L_56fbc9: COVX(0x56fbc9);
        /* 56fbc9 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 56fbcc push eax */
        const uint32_t t23 = eax;
        esp -= 4; wr32(gp(g, esp), t23);
        /* 56fbcd push ecx */
        const uint32_t t24 = ecx;
        esp -= 4; wr32(gp(g, esp), t24);
        /* 56fbce call 0x56f5c0 */
        CALL(sub_56f5c0, 0x56f5c0u, 0x56fbd3u, 0, 0);
        /* 56fbd3 add esp, 0x8 */
        const uint32_t t25 = (uint32_t)(esp + 0x8u);
        esp = t25;
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_56fbd6;
        L_56fb82: COVX(0x56fb82);
        /* 56fb82 fsub qword ptr [0x905030] */
        const double t26 = R(x[0] - ldd(g + (uint32_t)(0x905030u)));
        /* 56fb88 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t26);
        /* 56fb8c fld dword ptr [esp + 0x34] */
        const double t27 = (double)ldf((gp(g, esp) + 0x34));
        /* 56fb90 fst dword ptr [ebx + 0xa0] */
        stf((gp(g, ebx) + 0xa0), (float)t27);
        /* 56fb96 fld dword ptr [0x8af004] */
        const double t28 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 56fb9c fcom st(1) */
        const unsigned t29 = cmpcc(t28, t27);
        /* 56fb9e fnstsw ax */
        ax_sw = swbase | t29 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56fba0 fstp st(1) */
        /* 56fba2 test ah, 0x41 */
        /* 56fba5 jne 0x56fbb9 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t28; x[0] = n0_; }
        goto L_56fbb9;
        }
        { const double n0_ = t28; x[0] = n0_; }
        goto L_56fba7;
        L_56fb59: COVX(0x56fb59);
        /* 56fb59 fadd qword ptr [0x905030] */
        const double t30 = R(x[0] + ldd(g + (uint32_t)(0x905030u)));
        /* 56fb5f fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t30);
        /* 56fb63 fld dword ptr [esp + 0x34] */
        const double t31 = (double)ldf((gp(g, esp) + 0x34));
        /* 56fb67 fst dword ptr [ebx + 0xa0] */
        stf((gp(g, ebx) + 0xa0), (float)t31);
        /* 56fb6d fld1  */
        /* 56fb6f fcom st(1) */
        const unsigned t32 = cmpcc(1.0, t31);
        /* 56fb71 fnstsw ax */
        ax_sw = swbase | t32 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56fb73 fstp st(1) */
        /* 56fb75 test ah, 0x5 */
        /* 56fb78 jp 0x56fbb9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 1.0; x[0] = n0_; }
        goto L_56fbb9;
        }
        { const double n0_ = 1.0; x[0] = n0_; }
        goto L_56fb7a;
        L_56f631: COVX(0x56f631);
        /* 56f631 mov edi, dword ptr [esp + 0x24] */
        edi = rd32((gp(g, esp) + 0x24));
        /* 56f635 test edi, edi */
        const uint32_t t33 = (edi & edi);
        /* 56f637 je 0x56fbbb */
        if (t33 == 0) {
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_56fbbb;
        }
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_56f63d;
        L_56fbef: COVX(0x56fbef);
        /* 56fbef mov ebx, dword ptr [ebx + 0x30] */
        ebx = rd32((gp(g, ebx) + 0x30));
        /* 56fbf2 test ebx, ebx */
        const uint32_t t34 = (ebx & ebx);
        /* 56fbf4 jne 0x56f5d5 */
        if (t34 != 0) {
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_56f5d5;
        }
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_56fbfa;
        L_56fbe7: COVX(0x56fbe7);
        /* 56fbe7 mov esi, eax */
        esi = eax;
        /* 56fbe9 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_56fbef;
        L_56fbb9: COVX(0x56fbb9);
        /* 56fbb9 fstp st(0) */
        goto L_56fbbb;
        L_56fba7: COVX(0x56fba7);
        /* 56fba7 fstp dword ptr [ebx + 0xa0] */
        stf((gp(g, ebx) + 0xa0), (float)x[0]);
        /* 56fbad mov dword ptr [ebx + 0x98], 0x0 */
        wr32((gp(g, ebx) + 0x98), 0x0u);
        /* 56fbb7 jmp 0x56fbbb */
        goto L_56fbbb;
        L_56fb7a: COVX(0x56fb7a);
        /* 56fb7a fstp dword ptr [ebx + 0xa0] */
        stf((gp(g, ebx) + 0xa0), (float)x[0]);
        /* 56fb80 jmp 0x56fbbb */
        goto L_56fbbb;
        L_56f63d: COVX(0x56f63d);
        /* 56f63d test eax, 0x1000 */
        const uint32_t t35 = (eax & 0x1000u);
        /* 56f642 je 0x56fbbb */
        if (t35 == 0) {
        fl_z = t35 == 0; fl_s = ((int32_t)t35 < 0);
        goto L_56fbbb;
        }
        fl_z = t35 == 0; fl_s = ((int32_t)t35 < 0);
        goto L_56f648;
        L_56fbfa: COVX(0x56fbfa);
        /* 56fbfa pop edi */
        const uint32_t t36 = rd32(gp(g, esp));
        esp += 4;
        edi = t36;
        /* 56fbfb pop esi */
        const uint32_t t37 = rd32(gp(g, esp));
        esp += 4;
        esi = t37;
        /* 56fbfc pop ebx */
        const uint32_t t38 = rd32(gp(g, esp));
        esp += 4;
        ebx = t38;
        /* 56fbfd mov esp, ebp */
        esp = ebp;
        /* 56fbff pop ebp */
        const uint32_t t39 = rd32(gp(g, esp));
        esp += 4;
        ebp = t39;
        /* 56fc00 ret  */
        esp += 4;
        goto out;
        L_56f648: COVX(0x56f648);
        /* 56f648 cmp dword ptr [ebx + 0x90], 0x0 */
        const uint32_t t40 = rd32((gp(g, ebx) + 0x90));
        const uint32_t t41 = 0x0u;
        /* 56f64f je 0x56f869 */
        if (t40 == t41) {
        fl_z = (uint32_t)t40 == (uint32_t)t41; fl_s = ((int32_t)(uint32_t)(t40 - t41) < 0);
        goto L_56f869;
        }
        fl_z = (uint32_t)t40 == (uint32_t)t41; fl_s = ((int32_t)(uint32_t)(t40 - t41) < 0);
        goto L_56f655;
        L_56f869: COVX(0x56f869);
        /* 56f869 cmp dword ptr [ebx + 0x8c], 0x0 */
        const uint32_t t42 = rd32((gp(g, ebx) + 0x8c));
        const uint32_t t43 = 0x0u;
        /* 56f870 jne 0x56fbbb */
        if (t42 != t43) {
        fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
        goto L_56fbbb;
        }
        fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
        goto L_56f876;
        L_56f655: COVX(0x56f655);
        /* 56f655 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x56f65au, 0, 0);
        /* 56f65a mov eax, 0x1dbd920 */
        eax = 0x1dbd920u;
        /* 56f65f call 0x42f770 */
        CALL(sub_42f770, 0x42f770u, 0x56f664u, 0, 0);
        /* 56f664 mov eax, dword ptr [ebx + 0xc4] */
        eax = rd32((gp(g, ebx) + 0xc4));
        /* 56f66a call 0x782700 */
        CALL(sub_782700, 0x782700u, 0x56f66fu, 0, 0);
        /* 56f66f mov eax, dword ptr [ebx + 0xc4] */
        eax = rd32((gp(g, ebx) + 0xc4));
        /* 56f675 call 0x782760 */
        CALL(sub_782760, 0x782760u, 0x56f67au, 0, 0);
        /* 56f67a mov ecx, dword ptr [ebx + 0xc4] */
        ecx = rd32((gp(g, ebx) + 0xc4));
        /* 56f680 call 0x7806f0 */
        CALL(sub_7806f0, 0x7806f0u, 0x56f685u, 0, 0);
        /* 56f685 mov ecx, 0x25f02a0 */
        ecx = 0x25f02a0u;
        /* 56f68a call 0x77fe10 */
        CALL(sub_77fe10, 0x77fe10u, 0x56f68fu, 0, 0);
        /* 56f68f mov eax, dword ptr [ebx + 0xc4] */
        eax = rd32((gp(g, ebx) + 0xc4));
        /* 56f695 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f69b test eax, eax */
        const uint32_t t44 = (eax & eax);
        /* 56f69d jne 0x56f6a1 */
        if (t44 != 0) {
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_56f6a1;
        }
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_56f69f;
        L_56f876: COVX(0x56f876);
        /* 56f876 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x56f87bu, 0, 0);
        /* 56f87b mov eax, 0x1dbd920 */
        eax = 0x1dbd920u;
        /* 56f880 call 0x42f770 */
        CALL(sub_42f770, 0x42f770u, 0x56f885u, 0, 0);
        /* 56f885 mov eax, dword ptr [ebx + 0xc4] */
        eax = rd32((gp(g, ebx) + 0xc4));
        /* 56f88b call 0x782700 */
        CALL(sub_782700, 0x782700u, 0x56f890u, 0, 0);
        /* 56f890 mov eax, dword ptr [ebx + 0xc4] */
        eax = rd32((gp(g, ebx) + 0xc4));
        /* 56f896 call 0x782760 */
        CALL(sub_782760, 0x782760u, 0x56f89bu, 0, 0);
        /* 56f89b mov ecx, dword ptr [ebx + 0xc4] */
        ecx = rd32((gp(g, ebx) + 0xc4));
        /* 56f8a1 call 0x7806f0 */
        CALL(sub_7806f0, 0x7806f0u, 0x56f8a6u, 0, 0);
        /* 56f8a6 mov ecx, 0x25f02a0 */
        ecx = 0x25f02a0u;
        /* 56f8ab call 0x77fe10 */
        CALL(sub_77fe10, 0x77fe10u, 0x56f8b0u, 0, 0);
        /* 56f8b0 mov ecx, dword ptr [ebx + 0xc4] */
        ecx = rd32((gp(g, ebx) + 0xc4));
        /* 56f8b6 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f8bc test ecx, ecx */
        const uint32_t t45 = (ecx & ecx);
        /* 56f8be jne 0x56f8c2 */
        if (t45 != 0) {
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_56f8c2;
        }
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_56f8c0;
        L_56f6a1: COVX(0x56f6a1);
        /* 56f6a1 mov ecx, eax */
        ecx = eax;
        /* 56f6a3 mov edx, esi */
        edx = esi;
        /* 56f6a5 mov eax, esi */
        eax = esi;
        /* 56f6a7 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x56f6acu, 0, 0);
        /* 56f6ac mov edx, esi */
        edx = esi;
        /* 56f6ae mov ecx, 0x1dbd920 */
        ecx = 0x1dbd920u;
        /* 56f6b3 mov eax, esi */
        eax = esi;
        /* 56f6b5 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x56f6bau, 0, 0);
        /* 56f6ba lea ecx, [ebx + 0x50] */
        ecx = (uint32_t)(ebx + 0x50u);
        /* 56f6bd push 0x0 */
        const uint32_t t46 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t46);
        /* 56f6bf lea edx, [esp + 0x48] */
        edx = (uint32_t)(esp + 0x48u);
        /* 56f6c3 mov eax, esi */
        eax = esi;
        /* 56f6c5 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x56f6cau, 0, 0);
        /* 56f6ca add esp, 0x4 */
        const uint32_t t47 = (uint32_t)(esp + 0x4u);
        esp = t47;
        /* 56f6cd call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x56f6d2u, 0, 0);
        /* 56f6d2 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x56f6d7u, 0, 0);
        /* 56f6d7 mov eax, dword ptr [ebx + 0xc4] */
        eax = rd32((gp(g, ebx) + 0xc4));
        /* 56f6dd call 0x42f770 */
        CALL(sub_42f770, 0x42f770u, 0x56f6e2u, 0, 0);
        /* 56f6e2 fld dword ptr [ebx + 0x5c] */
        const double t48 = (double)ldf((gp(g, ebx) + 0x5c));
        /* 56f6e5 fsub dword ptr [esp + 0x44] */
        const double t49 = R(t48 - (double)ldf((gp(g, esp) + 0x44)));
        /* 56f6e9 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t49);
        /* 56f6ed fld dword ptr [ebx + 0x60] */
        const double t50 = (double)ldf((gp(g, ebx) + 0x60));
        /* 56f6f0 fsub dword ptr [esp + 0x48] */
        const double t51 = R(t50 - (double)ldf((gp(g, esp) + 0x48)));
        /* 56f6f4 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t51);
        /* 56f6f8 fld dword ptr [ebx + 0x64] */
        const double t52 = (double)ldf((gp(g, ebx) + 0x64));
        /* 56f6fb fsub dword ptr [esp + 0x4c] */
        const double t53 = R(t52 - (double)ldf((gp(g, esp) + 0x4c)));
        /* 56f6ff fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t53);
        /* 56f703 fld dword ptr [0x8af048] */
        const double t54 = (double)ldf(g + (uint32_t)(0x8af048u));
        /* 56f709 fld dword ptr [esp + 0x38] */
        const double t55 = (double)ldf((gp(g, esp) + 0x38));
        /* 56f70d fcom st(1) */
        const unsigned t56 = cmpcc(t55, t54);
        /* 56f70f fnstsw ax */
        ax_sw = swbase | t56 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56f711 test ah, 0x41 */
        /* 56f714 jne 0x56f724 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t55; const double n1_ = t54; x[0] = n0_; x[1] = n1_; }
        goto L_56f724;
        }
        { const double n0_ = t55; const double n1_ = t54; x[0] = n0_; x[1] = n1_; }
        goto L_56f716;
        L_56f69f: COVX(0x56f69f);
        /* 56f69f mov eax, esi */
        eax = esi;
        goto L_56f6a1;
        L_56f8c2: COVX(0x56f8c2);
        /* 56f8c2 mov edx, esi */
        edx = esi;
        /* 56f8c4 mov eax, esi */
        eax = esi;
        /* 56f8c6 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x56f8cbu, 0, 0);
        /* 56f8cb mov edx, esi */
        edx = esi;
        /* 56f8cd mov ecx, 0x1dbd920 */
        ecx = 0x1dbd920u;
        /* 56f8d2 mov eax, esi */
        eax = esi;
        /* 56f8d4 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x56f8d9u, 0, 0);
        /* 56f8d9 mov eax, dword ptr [edi + 0x24] */
        eax = rd32((gp(g, edi) + 0x24));
        /* 56f8dc mov ecx, dword ptr [edi + 0x2c] */
        ecx = rd32((gp(g, edi) + 0x2c));
        /* 56f8df mov edx, 0x1dbd960 */
        edx = 0x1dbd960u;
        /* 56f8e4 call 0x780280 */
        CALL(sub_780280, 0x780280u, 0x56f8e9u, 0, 0);
        /* 56f8e9 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x56f8eeu, 0, 0);
        /* 56f8ee call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x56f8f3u, 0, 0);
        /* 56f8f3 mov eax, dword ptr [ebx + 0xc4] */
        eax = rd32((gp(g, ebx) + 0xc4));
        /* 56f8f9 call 0x42f770 */
        CALL(sub_42f770, 0x42f770u, 0x56f8feu, 0, 0);
        /* 56f8fe mov ecx, dword ptr [edi + 0x28] */
        ecx = rd32((gp(g, edi) + 0x28));
        /* 56f901 mov eax, dword ptr [edi + 0x2c] */
        eax = rd32((gp(g, edi) + 0x2c));
        /* 56f904 mov edx, dword ptr [edi + 0x34] */
        edx = rd32((gp(g, edi) + 0x34));
        /* 56f907 mov esi, dword ptr [edi + 0x30] */
        esi = rd32((gp(g, edi) + 0x30));
        /* 56f90a mov edi, dword ptr [edi + 0x24] */
        edi = rd32((gp(g, edi) + 0x24));
        /* 56f90d mov dword ptr [esp + 0x24], eax */
        wr32((gp(g, esp) + 0x24), eax);
        /* 56f911 lea eax, [edi + 2*edi] */
        eax = (uint32_t)(edi + 2*edi);
        /* 56f914 lea eax, [ecx + 8*eax] */
        eax = (uint32_t)(ecx + 8*eax);
        /* 56f917 mov dword ptr [esp + 0x34], eax */
        wr32((gp(g, esp) + 0x34), eax);
        /* 56f91b cmp ecx, eax */
        const uint32_t t57 = ecx;
        const uint32_t t58 = eax;
        /* 56f91d jae 0x56fbbb */
        if (t57 >= t58) {
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_56fbbb;
        }
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_56f923;
        L_56f8c0: COVX(0x56f8c0);
        /* 56f8c0 mov ecx, esi */
        ecx = esi;
        goto L_56f8c2;
        L_56f724: COVX(0x56f724);
        /* 56f724 fld dword ptr [0x905750] */
        const double t59 = (double)ldf(g + (uint32_t)(0x905750u));
        /* 56f72a fcom st(1) */
        const unsigned t60 = cmpcc(t59, x[0]);
        /* 56f72c fnstsw ax */
        ax_sw = swbase | t60 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56f72e fstp st(1) */
        /* 56f730 test ah, 0x41 */
        /* 56f733 jne 0x56f739 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t59; x[0] = n0_; }
        goto L_56f739;
        }
        { const double n0_ = t59; x[0] = n0_; }
        goto L_56f735;
        L_56f716: COVX(0x56f716);
        /* 56f716 fstp st(0) */
        /* 56f718 fst dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)x[1]);
        /* 56f71c fld dword ptr [0x905750] */
        const double t61 = (double)ldf(g + (uint32_t)(0x905750u));
        /* 56f722 jmp 0x56f739 */
        { const double n0_ = t61; x[0] = n0_; }
        goto L_56f739;
        L_56f923: COVX(0x56f923);
        /* 56f923 movsx eax, word ptr [0x1aed2d4] */
        eax = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x1aed2d4u));
        /* 56f92a add eax, -0x12 */
        const uint32_t t62 = (uint32_t)(eax + 0xffffffeeu);
        eax = t62;
        /* 56f92d mov dword ptr [esp + 0x30], eax */
        wr32((gp(g, esp) + 0x30), eax);
        /* 56f931 mov edi, 0x1dbd968 */
        edi = 0x1dbd968u;
        /* 56f936 jmp 0x56f940 */
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_56f940;
        L_56f739: COVX(0x56f739);
        /* 56f739 fld dword ptr [esp + 0x3c] */
        const double t63 = (double)ldf((gp(g, esp) + 0x3c));
        /* 56f73d fcom st(2) */
        const unsigned t64 = cmpcc(t63, x[1]);
        /* 56f73f fnstsw ax */
        ax_sw = swbase | t64 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56f741 test ah, 0x41 */
        /* 56f744 jne 0x56f750 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t63; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_56f750;
        }
        { const double n0_ = t63; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_56f746;
        L_56f735: COVX(0x56f735);
        /* 56f735 fst dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)x[0]);
        goto L_56f739;
        L_56f940: COVX(0x56f940); F56_HOOK
        /* 56f940 fld dword ptr [0x905750] */
        const double t65 = (double)ldf(g + (uint32_t)(0x905750u));
        /* 56f946 fld dword ptr [0x8af048] */
        const double t66 = (double)ldf(g + (uint32_t)(0x8af048u));
        /* 56f94c fld dword ptr [ecx] */
        const double t67 = (double)ldf(gp(g, ecx));
        /* 56f94e fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t67);
        /* 56f952 fld dword ptr [ecx + 0x4] */
        const double t68 = (double)ldf((gp(g, ecx) + 0x4));
        /* 56f955 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t68);
        /* 56f959 fld dword ptr [ecx + 0x8] */
        const double t69 = (double)ldf((gp(g, ecx) + 0x8));
        /* 56f95c fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t69);
        /* 56f960 fld dword ptr [edx] */
        const double t70 = (double)ldf(gp(g, edx));
        /* 56f962 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t70);
        /* 56f966 fld dword ptr [edx + 0x4] */
        const double t71 = (double)ldf((gp(g, edx) + 0x4));
        /* 56f969 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t71);
        /* 56f96d fld dword ptr [edx + 0x8] */
        const double t72 = (double)ldf((gp(g, edx) + 0x8));
        /* 56f970 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t72);
        /* 56f974 fld dword ptr [edx + 0xc] */
        const double t73 = (double)ldf((gp(g, edx) + 0xc));
        /* 56f977 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t73);
        /* 56f97b fld dword ptr [esp + 0x14] */
        const double t74 = (double)ldf((gp(g, esp) + 0x14));
        /* 56f97f fld st(0) */
        /* 56f981 fsub dword ptr [edi - 0x8] */
        const double t75 = R(t74 - (double)ldf((gp(g, edi) - 0x8)));
        /* 56f984 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t75);
        /* 56f988 fld dword ptr [esp + 0x10] */
        const double t76 = (double)ldf((gp(g, esp) + 0x10));
        /* 56f98c fld st(0) */
        /* 56f98e fsub dword ptr [edi - 0x4] */
        const double t77 = R(t76 - (double)ldf((gp(g, edi) - 0x4)));
        /* 56f991 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t77);
        /* 56f995 fld dword ptr [esp + 0x28] */
        const double t78 = (double)ldf((gp(g, esp) + 0x28));
        /* 56f999 fld st(0) */
        /* 56f99b fsub dword ptr [edi] */
        const double t79 = R(t78 - (double)ldf(gp(g, edi)));
        /* 56f99d fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t79);
        /* 56f9a1 fld dword ptr [esp + 0xc] */
        const double t80 = (double)ldf((gp(g, esp) + 0xc));
        /* 56f9a5 fcom st(4) */
        const unsigned t81 = cmpcc(t80, t66);
        /* 56f9a7 fnstsw ax */
        ax_sw = swbase | t81 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56f9a9 test ah, 0x41 */
        /* 56f9ac jne 0x56f9b8 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t80; const double n1_ = t78; const double n2_ = t76; const double n3_ = t74; const double n4_ = t66; const double n5_ = t65; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_56f9b8;
        }
        { const double n0_ = t80; const double n1_ = t78; const double n2_ = t76; const double n3_ = t74; const double n4_ = t66; const double n5_ = t65; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_56f9ae;
        L_56f750: COVX(0x56f750);
        /* 56f750 fcomp st(1) */
        const unsigned t82 = cmpcc(x[0], x[1]);
        /* 56f752 fnstsw ax */
        ax_sw = swbase | t82 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56f754 test ah, 0x5 */
        /* 56f757 jp 0x56f75d */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_56f75d;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_56f759;
        L_56f746: COVX(0x56f746);
        /* 56f746 fstp st(0) */
        /* 56f748 fxch st(1) */
        /* 56f74a fst dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)x[2]);
        /* 56f74e jmp 0x56f75f */
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_56f75f;
        L_56f9b8: COVX(0x56f9b8);
        /* 56f9b8 fcomp st(5) */
        const unsigned t83 = cmpcc(x[0], x[5]);
        /* 56f9ba fnstsw ax */
        ax_sw = swbase | t83 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56f9bc test ah, 0x5 */
        /* 56f9bf jp 0x56f9c9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_56f9c9;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_56f9c1;
        L_56f9ae: COVX(0x56f9ae);
        /* 56f9ae fstp st(0) */
        /* 56f9b0 fxch st(3) */
        /* 56f9b2 fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[4]);
        /* 56f9b6 jmp 0x56f9cb */
        { const double n0_ = x[4]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[1]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_56f9cb;
        L_56f75d: COVX(0x56f75d);
        /* 56f75d fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_56f75f;
        L_56f759: COVX(0x56f759);
        /* 56f759 fst dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)x[0]);
        goto L_56f75d;
        L_56f75f: COVX(0x56f75f);
        /* 56f75f fld dword ptr [esp + 0x40] */
        const double t84 = (double)ldf((gp(g, esp) + 0x40));
        /* 56f763 fcom st(1) */
        const unsigned t85 = cmpcc(t84, x[0]);
        /* 56f765 fnstsw ax */
        ax_sw = swbase | t85 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56f767 test ah, 0x41 */
        /* 56f76a jne 0x56f776 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t84; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_56f776;
        }
        { const double n0_ = t84; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_56f76c;
        L_56f9c9: COVX(0x56f9c9);
        /* 56f9c9 fxch st(3) */
        { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_56f9cb;
        L_56f9c1: COVX(0x56f9c1);
        /* 56f9c1 fxch st(4) */
        /* 56f9c3 fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[4]);
        /* 56f9c7 fxch st(4) */
        goto L_56f9c9;
        L_56f9cb: COVX(0x56f9cb);
        /* 56f9cb fld dword ptr [esp + 0x10] */
        const double t86 = (double)ldf((gp(g, esp) + 0x10));
        /* 56f9cf fcom st(1) */
        const unsigned t87 = cmpcc(t86, x[0]);
        /* 56f9d1 fnstsw ax */
        ax_sw = swbase | t87 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56f9d3 test ah, 0x41 */
        /* 56f9d6 jne 0x56f9e0 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t86; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_56f9e0;
        }
        { const double n0_ = t86; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_56f9d8;
        L_56f776: COVX(0x56f776);
        /* 56f776 fstp st(1) */
        /* 56f778 fcomp st(1) */
        const unsigned t88 = cmpcc(x[0], x[2]);
        /* 56f77a fnstsw ax */
        ax_sw = swbase | t88 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56f77c test ah, 0x5 */
        /* 56f77f jp 0x56f787 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_56f787;
        }
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_56f781;
        L_56f76c: COVX(0x56f76c);
        /* 56f76c fstp st(2) */
        /* 56f76e fstp st(1) */
        /* 56f770 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)x[1]);
        /* 56f774 jmp 0x56f789 */
        goto L_56f789;
        L_56f9e0: COVX(0x56f9e0);
        /* 56f9e0 fcomp st(5) */
        const unsigned t89 = cmpcc(x[0], x[5]);
        /* 56f9e2 fnstsw ax */
        ax_sw = swbase | t89 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56f9e4 test ah, 0x5 */
        /* 56f9e7 jp 0x56f9f1 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_56f9f1;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_56f9e9;
        L_56f9d8: COVX(0x56f9d8);
        /* 56f9d8 fstp st(0) */
        /* 56f9da fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[1]);
        /* 56f9de jmp 0x56f9f1 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_56f9f1;
        L_56f787: COVX(0x56f787);
        /* 56f787 fstp st(0) */
        goto L_56f789;
        L_56f781: COVX(0x56f781);
        /* 56f781 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)x[0]);
        /* 56f785 jmp 0x56f789 */
        goto L_56f789;
        L_56f789: COVX(0x56f789);
        /* 56f789 fld dword ptr [ebx + 0x80] */
        const double t90 = (double)ldf((gp(g, ebx) + 0x80));
        /* 56f78f fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t90);
        /* 56f793 fld dword ptr [esp + 0x24] */
        const double t91 = (double)ldf((gp(g, esp) + 0x24));
        /* 56f797 fld st(0) */
        /* 56f799 fmul dword ptr [esp + 0x38] */
        const double t92 = R(t91 * (double)ldf((gp(g, esp) + 0x38)));
        /* 56f79d fadd dword ptr [ebx + 0x5c] */
        const double t93 = R(t92 + (double)ldf((gp(g, ebx) + 0x5c)));
        /* 56f7a0 fadd dword ptr [ebx + 0x8] */
        const double t94 = R(t93 + (double)ldf((gp(g, ebx) + 0x8)));
        /* 56f7a3 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t94);
        /* 56f7a7 fld dword ptr [esp + 0x24] */
        const double t95 = (double)ldf((gp(g, esp) + 0x24));
        /* 56f7ab fst dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)t95);
        /* 56f7ae fld st(1) */
        /* 56f7b0 fmul dword ptr [esp + 0x3c] */
        const double t96 = R(t91 * (double)ldf((gp(g, esp) + 0x3c)));
        /* 56f7b4 fadd dword ptr [ebx + 0x60] */
        const double t97 = R(t96 + (double)ldf((gp(g, ebx) + 0x60)));
        /* 56f7b7 fadd dword ptr [ebx + 0xc] */
        const double t98 = R(t97 + (double)ldf((gp(g, ebx) + 0xc)));
        /* 56f7ba fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t98);
        /* 56f7be fld dword ptr [esp + 0x24] */
        const double t99 = (double)ldf((gp(g, esp) + 0x24));
        /* 56f7c2 fst dword ptr [ebx + 0xc] */
        stf((gp(g, ebx) + 0xc), (float)t99);
        /* 56f7c5 fld dword ptr [esp + 0x40] */
        const double t100 = (double)ldf((gp(g, esp) + 0x40));
        /* 56f7c9 fmulp st(3), st */
        const double t101 = R(t91 * t100);
        /* 56f7cb fld dword ptr [ebx + 0x64] */
        const double t102 = (double)ldf((gp(g, ebx) + 0x64));
        /* 56f7ce faddp st(3), st */
        const double t103 = R(t101 + t102);
        /* 56f7d0 fld dword ptr [ebx + 0x10] */
        const double t104 = (double)ldf((gp(g, ebx) + 0x10));
        /* 56f7d3 faddp st(3), st */
        const double t105 = R(t103 + t104);
        /* 56f7d5 fxch st(2) */
        /* 56f7d7 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t105);
        /* 56f7db fld dword ptr [esp + 0x24] */
        const double t106 = (double)ldf((gp(g, esp) + 0x24));
        /* 56f7df fst dword ptr [ebx + 0x10] */
        stf((gp(g, ebx) + 0x10), (float)t106);
        /* 56f7e2 fld dword ptr [ebx + 0x84] */
        const double t107 = (double)ldf((gp(g, ebx) + 0x84));
        /* 56f7e8 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t107);
        /* 56f7ec fld dword ptr [ebx + 0x50] */
        const double t108 = (double)ldf((gp(g, ebx) + 0x50));
        /* 56f7ef fsubp st(2), st */
        const double t109 = R(t95 - t108);
        /* 56f7f1 fxch st(1) */
        /* 56f7f3 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t109);
        /* 56f7f7 fld dword ptr [ebx + 0x54] */
        const double t110 = (double)ldf((gp(g, ebx) + 0x54));
        /* 56f7fa fsubp st(2), st */
        const double t111 = R(t99 - t110);
        /* 56f7fc fxch st(1) */
        /* 56f7fe fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t111);
        /* 56f802 fsub dword ptr [ebx + 0x58] */
        const double t112 = R(t106 - (double)ldf((gp(g, ebx) + 0x58)));
        /* 56f805 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t112);
        /* 56f809 fld dword ptr [ebx + 0x88] */
        const double t113 = (double)ldf((gp(g, ebx) + 0x88));
        /* 56f80f fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t113);
        /* 56f813 fld dword ptr [ebx + 0x5c] */
        const double t114 = (double)ldf((gp(g, ebx) + 0x5c));
        /* 56f816 fld dword ptr [esp + 0x24] */
        const double t115 = (double)ldf((gp(g, esp) + 0x24));
        /* 56f81a fld st(0) */
        /* 56f81c fmul dword ptr [esp + 0x38] */
        const double t116 = R(t115 * (double)ldf((gp(g, esp) + 0x38)));
        /* 56f820 fsubp st(2), st */
        const double t117 = R(t114 - t116);
        /* 56f822 fxch st(1) */
        /* 56f824 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t117);
        /* 56f828 fld dword ptr [esp + 0x24] */
        const double t118 = (double)ldf((gp(g, esp) + 0x24));
        /* 56f82c fld dword ptr [esp + 0x20] */
        const double t119 = (double)ldf((gp(g, esp) + 0x20));
        /* 56f830 fld st(0) */
        /* 56f832 fmulp st(2), st */
        const double t120 = R(t118 * t119);
        /* 56f834 fxch st(1) */
        /* 56f836 fstp dword ptr [ebx + 0x5c] */
        stf((gp(g, ebx) + 0x5c), (float)t120);
        /* 56f839 fld dword ptr [ebx + 0x60] */
        const double t121 = (double)ldf((gp(g, ebx) + 0x60));
        /* 56f83c fld st(2) */
        /* 56f83e fmul dword ptr [esp + 0x3c] */
        const double t122 = R(t115 * (double)ldf((gp(g, esp) + 0x3c)));
        /* 56f842 fsubp st(1), st */
        const double t123 = R(t121 - t122);
        /* 56f844 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t123);
        /* 56f848 fld dword ptr [esp + 0x24] */
        const double t124 = (double)ldf((gp(g, esp) + 0x24));
        /* 56f84c fmul st, st(1) */
        const double t125 = R(t124 * t119);
        /* 56f84e fstp dword ptr [ebx + 0x60] */
        stf((gp(g, ebx) + 0x60), (float)t125);
        /* 56f851 fld dword ptr [ebx + 0x64] */
        const double t126 = (double)ldf((gp(g, ebx) + 0x64));
        /* 56f854 fld dword ptr [esp + 0x40] */
        const double t127 = (double)ldf((gp(g, esp) + 0x40));
        /* 56f858 fmulp st(3), st */
        const double t128 = R(t115 * t127);
        /* 56f85a fsubrp st(2), st */
        const double t129 = R(t126 - t128);
        /* 56f85c fxch st(1) */
        /* 56f85e fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t129);
        /* 56f862 fmul dword ptr [esp + 0x24] */
        const double t130 = R(t119 * (double)ldf((gp(g, esp) + 0x24)));
        /* 56f866 fstp dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)t130);
        goto L_56f869;
        L_56f9f1: COVX(0x56f9f1);
        /* 56f9f1 fld dword ptr [esp + 0x14] */
        const double t131 = (double)ldf((gp(g, esp) + 0x14));
        /* 56f9f5 fcom st(1) */
        const unsigned t132 = cmpcc(t131, x[0]);
        /* 56f9f7 fnstsw ax */
        ax_sw = swbase | t132 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56f9f9 test ah, 0x41 */
        /* 56f9fc jne 0x56fa0a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t131; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_56fa0a;
        }
        { const double n0_ = t131; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_56f9fe;
        L_56f9e9: COVX(0x56f9e9);
        /* 56f9e9 fxch st(4) */
        /* 56f9eb fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[4]);
        /* 56f9ef fxch st(4) */
        goto L_56f9f1;
        L_56fa0a: COVX(0x56fa0a);
        /* 56fa0a fstp st(1) */
        /* 56fa0c fcomp st(4) */
        const unsigned t133 = cmpcc(x[0], x[5]);
        /* 56fa0e fnstsw ax */
        ax_sw = swbase | t133 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56fa10 test ah, 0x5 */
        /* 56fa13 jp 0x56fa1d */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_56fa1d;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_56fa15;
        L_56f9fe: COVX(0x56f9fe);
        /* 56f9fe fstp st(5) */
        /* 56fa00 fstp st(4) */
        /* 56fa02 fxch st(3) */
        /* 56fa04 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[1]);
        /* 56fa08 jmp 0x56fa1f */
        { const double n0_ = x[3]; const double n1_ = x[4]; x[0] = n0_; x[1] = n1_; }
        goto L_56fa1f;
        L_56fa1d: COVX(0x56fa1d);
        /* 56fa1d fstp st(3) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_56fa1f;
        L_56fa15: COVX(0x56fa15);
        /* 56fa15 fxch st(3) */
        /* 56fa17 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[3]);
        /* 56fa1b jmp 0x56fa1f */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_56fa1f;
        L_56fa1f: COVX(0x56fa1f);
        /* 56fa1f fld dword ptr [esp + 0xc] */
        const double t134 = (double)ldf((gp(g, esp) + 0xc));
        /* 56fa23 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 56fa27 fld dword ptr [esp + 0x2c] */
        const double t135 = (double)ldf((gp(g, esp) + 0x2c));
        /* 56fa2b fld st(0) */
        /* 56fa2d fmulp st(2), st */
        const double t136 = R(t134 * t135);
        /* 56fa2f fld st(2) */
        /* 56fa31 faddp st(2), st */
        const double t137 = R(t136 + x[0]);
        /* 56fa33 fld dword ptr [esp + 0x1c] */
        const double t138 = (double)ldf((gp(g, esp) + 0x1c));
        /* 56fa37 faddp st(2), st */
        const double t139 = R(t137 + t138);
        /* 56fa39 fxch st(1) */
        /* 56fa3b fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t139);
        /* 56fa3f fld dword ptr [esp + 0x10] */
        const double t140 = (double)ldf((gp(g, esp) + 0x10));
        /* 56fa43 fmul st, st(1) */
        const double t141 = R(t140 * t135);
        /* 56fa45 fadd st, st(4) */
        const double t142 = R(t141 + x[2]);
        /* 56fa47 fadd dword ptr [esp + 0x20] */
        const double t143 = R(t142 + (double)ldf((gp(g, esp) + 0x20)));
        /* 56fa4b fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t143);
        /* 56fa4f fmul dword ptr [esp + 0x14] */
        const double t144 = R(t135 * (double)ldf((gp(g, esp) + 0x14)));
        /* 56fa53 fadd st, st(2) */
        const double t145 = R(t144 + x[1]);
        /* 56fa55 fadd dword ptr [esp + 0x18] */
        const double t146 = R(t145 + (double)ldf((gp(g, esp) + 0x18)));
        /* 56fa59 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t146);
        /* 56fa5d fld dword ptr [edx + 0x10] */
        const double t147 = (double)ldf((gp(g, edx) + 0x10));
        /* 56fa60 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t147);
        /* 56fa64 fld dword ptr [esp + 0x1c] */
        const double t148 = (double)ldf((gp(g, esp) + 0x1c));
        /* 56fa68 fld st(0) */
        /* 56fa6a fsub dword ptr [eax] */
        const double t149 = R(t148 - (double)ldf(gp(g, eax)));
        /* 56fa6c fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t149);
        /* 56fa70 fld dword ptr [esp + 0x20] */
        const double t150 = (double)ldf((gp(g, esp) + 0x20));
        /* 56fa74 fld st(0) */
        /* 56fa76 fsub dword ptr [eax + 0x4] */
        const double t151 = R(t150 - (double)ldf((gp(g, eax) + 0x4)));
        /* 56fa79 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t151);
        /* 56fa7d fld dword ptr [esp + 0x18] */
        const double t152 = (double)ldf((gp(g, esp) + 0x18));
        /* 56fa81 fsub dword ptr [eax + 0x8] */
        const double t153 = R(t152 - (double)ldf((gp(g, eax) + 0x8)));
        /* 56fa84 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 56fa88 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t153);
        /* 56fa8c fld dword ptr [edx + 0x14] */
        const double t154 = (double)ldf((gp(g, edx) + 0x14));
        /* 56fa8f fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t154);
        /* 56fa93 fld dword ptr [esp + 0x2c] */
        const double t155 = (double)ldf((gp(g, esp) + 0x2c));
        /* 56fa97 fld st(0) */
        /* 56fa99 fmul dword ptr [esp + 0xc] */
        const double t156 = R(t155 * (double)ldf((gp(g, esp) + 0xc)));
        /* 56fa9d fsubp st(4), st */
        const double t157 = R(x[0] - t156);
        /* 56fa9f fxch st(3) */
        /* 56faa1 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t157);
        /* 56faa5 fld dword ptr [esp + 0x2c] */
        const double t158 = (double)ldf((gp(g, esp) + 0x2c));
        /* 56faa9 fld dword ptr [esp + 0x28] */
        const double t159 = (double)ldf((gp(g, esp) + 0x28));
        /* 56faad fld st(0) */
        /* 56faaf fmulp st(2), st */
        const double t160 = R(t158 * t159);
        /* 56fab1 fxch st(1) */
        /* 56fab3 fstp dword ptr [edx] */
        stf(gp(g, edx), (float)t160);
        /* 56fab5 fld st(3) */
        /* 56fab7 fmul dword ptr [esp + 0x10] */
        const double t161 = R(t155 * (double)ldf((gp(g, esp) + 0x10)));
        /* 56fabb fsubp st(6), st */
        const double t162 = R(x[2] - t161);
        /* 56fabd fxch st(5) */
        /* 56fabf fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t162);
        /* 56fac3 fld dword ptr [esp + 0x2c] */
        const double t163 = (double)ldf((gp(g, esp) + 0x2c));
        /* 56fac7 fmul st, st(5) */
        const double t164 = R(t163 * t159);
        /* 56fac9 fstp dword ptr [edx + 0x4] */
        stf((gp(g, edx) + 0x4), (float)t164);
        /* 56facc fld dword ptr [esp + 0x14] */
        const double t165 = (double)ldf((gp(g, esp) + 0x14));
        /* 56fad0 fld st(0) */
        /* 56fad2 fmulp st(4), st */
        const double t166 = R(t155 * t165);
        /* 56fad4 fxch st(4) */
        /* 56fad6 fsubrp st(3), st */
        const double t167 = R(x[1] - t166);
        /* 56fad8 fxch st(2) */
        /* 56fada fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t167);
        /* 56fade fld dword ptr [esp + 0x2c] */
        const double t168 = (double)ldf((gp(g, esp) + 0x2c));
        /* 56fae2 fmulp st(4), st */
        const double t169 = R(t159 * t168);
        /* 56fae4 fxch st(3) */
        /* 56fae6 fstp dword ptr [edx + 0x8] */
        stf((gp(g, edx) + 0x8), (float)t169);
        /* 56fae9 cmp eax, 0x4 */
        const uint32_t t170 = eax;
        const uint32_t t171 = 0x4u;
        /* 56faec ja 0x56faf5 */
        if (t170 > t171) {
        { const double n0_ = t150; const double n1_ = t165; const double n2_ = t148; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
        goto L_56faf5;
        }
        { const double n0_ = t150; const double n1_ = t165; const double n2_ = t148; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
        goto L_56faee;
        L_56faf5: COVX(0x56faf5);
        /* 56faf5 fxch st(2) */
        /* 56faf7 fstp dword ptr [ecx] */
        stf(gp(g, ecx), (float)x[2]);
        /* 56faf9 fxch st(1) */
        /* 56fafb fstp dword ptr [ecx + 0x4] */
        stf((gp(g, ecx) + 0x4), (float)x[0]);
        /* 56fafe fld dword ptr [esp + 0x18] */
        const double t172 = (double)ldf((gp(g, esp) + 0x18));
        /* 56fb02 fstp dword ptr [ecx + 0x8] */
        stf((gp(g, ecx) + 0x8), (float)t172);
        /* 56fb05 jmp 0x56fb0b */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_56fb0b;
        L_56faee: COVX(0x56faee);
        /* 56faee jmp dword ptr [4*eax + 0x56fc04] */
        switch (eax) {
        case 0u:
        goto L_56fb07;
        case 1u:
        goto L_56fb07;
        case 2u:
        goto L_56faf5;
        case 3u:
        goto L_56fb07;
        case 4u:
        goto L_56fb07;
        default: __builtin_unreachable();
        }
        L_56fb0b: COVX(0x56fb0b);
        /* 56fb0b fld dword ptr [esi] */
        const double t173 = (double)ldf(gp(g, esi));
        /* 56fb0d add dword ptr [esp + 0x24], 0xc */
        const uint32_t t174 = (uint32_t)(rd32((gp(g, esp) + 0x24)) + 0xcu);
        wr32((gp(g, esp) + 0x24), t174);
        /* 56fb12 fadd dword ptr [esp + 0xc] */
        const double t175 = R(t173 + (double)ldf((gp(g, esp) + 0xc)));
        /* 56fb16 add ecx, 0x18 */
        const uint32_t t176 = (uint32_t)(ecx + 0x18u);
        ecx = t176;
        /* 56fb19 add edx, 0x18 */
        const uint32_t t177 = (uint32_t)(edx + 0x18u);
        edx = t177;
        /* 56fb1c add edi, 0xc */
        const uint32_t t178 = (uint32_t)(edi + 0xcu);
        edi = t178;
        /* 56fb1f fstp dword ptr [ecx - 0xc] */
        stf((gp(g, ecx) - 0xc), (float)t175);
        /* 56fb22 add esi, 0xc */
        const uint32_t t179 = (uint32_t)(esi + 0xcu);
        esi = t179;
        /* 56fb25 fld dword ptr [esi - 0x8] */
        const double t180 = (double)ldf((gp(g, esi) - 0x8));
        /* 56fb28 fadd dword ptr [esp + 0x10] */
        const double t181 = R(t180 + (double)ldf((gp(g, esp) + 0x10)));
        /* 56fb2c fstp dword ptr [ecx - 0x8] */
        stf((gp(g, ecx) - 0x8), (float)t181);
        /* 56fb2f fadd dword ptr [esi - 0x4] */
        const double t182 = R(x[0] + (double)ldf((gp(g, esi) - 0x4)));
        /* 56fb32 fstp dword ptr [ecx - 0x4] */
        stf((gp(g, ecx) - 0x4), (float)t182);
        /* 56fb35 cmp ecx, dword ptr [esp + 0x34] */
        const uint32_t t183 = ecx;
        const uint32_t t184 = rd32((gp(g, esp) + 0x34));
        /* 56fb39 jb 0x56f940 */
        if (t183 < t184) {
        fl_z = (uint32_t)t183 == (uint32_t)t184; fl_s = ((int32_t)(uint32_t)(t183 - t184) < 0);
        goto L_56f940;
        }
        fl_z = (uint32_t)t183 == (uint32_t)t184; fl_s = ((int32_t)(uint32_t)(t183 - t184) < 0);
        goto L_56fb3f;
        L_56fb07: COVX(0x56fb07);
        /* 56fb07 fstp st(2) */
        /* 56fb09 fstp st(1) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_56fb0b;
        L_56fb3f: COVX(0x56fb3f); F56_EXIT
        /* 56fb3f jmp 0x56fbbb */
        goto L_56fbbb;
    
out:
    CP_OUT
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_56f5c0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_56f5c0(s, g, SELF, 0); }
void *sub_56f5c0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x56F5C0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_56f5c0(s, g, SELF, 1); else body_56f5c0_pc53(s, g, SELF);
    sa2v_native_chao_calls[0]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_56ea30(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_56ea30: COVX(0x56ea30);
        /* 56ea30 mov eax, dword ptr [0x1a276a8] */
        eax = rd32(g + (uint32_t)(0x1a276a8u));
        /* 56ea35 sub esp, 0x30 */
        const uint32_t t0 = (uint32_t)(esp - 0x30u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 56ea38 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 56ea39 push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 56ea3a mov edi, dword ptr [eax] */
        edi = rd32(gp(g, eax));
        /* 56ea3c test edi, edi */
        const uint32_t t4 = (edi & edi);
        /* 56ea3e jne 0x56ea56 */
        if (t4 != 0) {
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_56ea56;
        }
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_56ea40;
        L_56ea56: COVX(0x56ea56);
        /* 56ea56 fld dword ptr [0x1a276ac] */
        const double t5 = (double)ldf(g + (uint32_t)(0x1a276acu));
        /* 56ea5c fnstcw word ptr [esp + 0x8] */
        wr16((gp(g, esp) + 0x8), X86C_FNSTCW());
        /* 56ea60 movzx eax, word ptr [esp + 0x8] */
        eax = rd16z((gp(g, esp) + 0x8));
        /* 56ea65 fld st(0) */
        /* 56ea67 or eax, 0xc00 */
        const uint32_t t6 = (uint32_t)(eax | 0xc00u);
        eax = t6;
        /* 56ea6c mov dword ptr [esp + 0xc], eax */
        wr32((gp(g, esp) + 0xc), eax);
        /* 56ea70 mov eax, edi */
        eax = edi;
        /* 56ea72 lea ecx, [eax + 0x10] */
        ecx = (uint32_t)(eax + 0x10u);
        /* 56ea75 fldcw word ptr [esp + 0xc] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0xc)));
        /* 56ea79 fistp qword ptr [esp + 0x14] */
        wr64((gp(g, esp) + 0x14), X86C_FIST64(t5));
        /* 56ea7d mov edx, dword ptr [esp + 0x14] */
        edx = rd32((gp(g, esp) + 0x14));
        /* 56ea81 fldcw word ptr [esp + 0x8] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x8)));
        /* 56ea85 cmp edx, dword ptr [eax] */
        const uint32_t t7 = edx;
        const uint32_t t8 = rd32(gp(g, eax));
        /* 56ea87 jbe 0x56ea97 */
        if (t7 <= t8) {
        { const double n0_ = t5; x[0] = n0_; }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_56ea97;
        }
        { const double n0_ = t5; x[0] = n0_; }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_56ea89;
        L_56ea40: COVX(0x56ea40);
        /* 56ea40 fld dword ptr [esi + 0x8] */
        const double t9 = (double)ldf((gp(g, esi) + 0x8));
        /* 56ea43 fstp dword ptr [esp + 0x20] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x20), (float)t9);
        /* 56ea47 fld dword ptr [esi + 0xc] */
        const double t10 = (double)ldf((gp(g, esi) + 0xc));
        /* 56ea4a fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t10);
        /* 56ea4e fld dword ptr [esi + 0x10] */
        const double t11 = (double)ldf((gp(g, esi) + 0x10));
        /* 56ea51 jmp 0x56eb6e */
        { const double n0_ = t11; x[0] = n0_; }
        goto L_56eb6e;
        L_56ea97: COVX(0x56ea97);
        /* 56ea97 mov ebx, dword ptr [0x1a276b0] */
        ebx = rd32(g + (uint32_t)(0x1a276b0u));
        /* 56ea9d mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 56ea9f dec ebx */
        const uint32_t t12 = (uint32_t)(ebx - 1u);
        ebx = t12;
        /* 56eaa0 cmp edx, ebx */
        const uint32_t t13 = edx;
        const uint32_t t14 = ebx;
        /* 56eaa2 jne 0x56eabc */
        if (t13 != t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_56eabc;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_56eaa4;
        L_56ea89: COVX(0x56ea89);
        /* 56ea89 cmp edx, dword ptr [ecx] */
        const uint32_t t15 = edx;
        const uint32_t t16 = rd32(gp(g, ecx));
        /* 56ea8b jb 0x56ea97 */
        if (t15 < t16) {
        fl_z = (uint32_t)t15 == (uint32_t)t16; fl_s = ((int32_t)(uint32_t)(t15 - t16) < 0);
        goto L_56ea97;
        }
        fl_z = (uint32_t)t15 == (uint32_t)t16; fl_s = ((int32_t)(uint32_t)(t15 - t16) < 0);
        goto L_56ea8d;
        L_56eb6e: COVX(0x56eb6e);
        /* 56eb6e mov eax, dword ptr [0x1a276b4] */
        eax = rd32(g + (uint32_t)(0x1a276b4u));
        /* 56eb73 fstp dword ptr [esp + 0x28] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x28), (float)x[0]);
        /* 56eb77 test eax, eax */
        const uint32_t t17 = (eax & eax);
        /* 56eb79 je 0x56ed10 */
        if (t17 == 0) {
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_56ed10;
        }
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_56eb7f;
        L_56eabc: COVX(0x56eabc);
        /* 56eabc mov edi, edx */
        edi = edx;
        /* 56eabe mov dword ptr [esp + 0x14], edi */
        wr32((gp(g, esp) + 0x14), edi);
        /* 56eac2 fild dword ptr [esp + 0x14] */
        const double t18 = (double)(int32_t)rd32((gp(g, esp) + 0x14));
        /* 56eac6 test edi, edi */
        const uint32_t t19 = (edi & edi);
        /* 56eac8 jge 0x56ead0 */
        if (!((int32_t)t19 < 0)) {
        { const double n0_ = t18; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_56ead0;
        }
        { const double n0_ = t18; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_56eaca;
        L_56eaa4: COVX(0x56eaa4);
        /* 56eaa4 mov dword ptr [esp + 0x14], edx */
        wr32((gp(g, esp) + 0x14), edx);
        /* 56eaa8 fild dword ptr [esp + 0x14] */
        const double t20 = (double)(int32_t)rd32((gp(g, esp) + 0x14));
        /* 56eaac mov ecx, edi */
        ecx = edi;
        /* 56eaae test edx, edx */
        const uint32_t t21 = (edx & edx);
        /* 56eab0 jge 0x56eab8 */
        if (!((int32_t)t21 < 0)) {
        { const double n0_ = t20; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_56eab8;
        }
        { const double n0_ = t20; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_56eab2;
        L_56ea8d: COVX(0x56ea8d);
        /* 56ea8d add eax, 0x10 */
        const uint32_t t22 = (uint32_t)(eax + 0x10u);
        eax = t22;
        /* 56ea90 add ecx, 0x10 */
        const uint32_t t23 = (uint32_t)(ecx + 0x10u);
        ecx = t23;
        /* 56ea93 cmp edx, dword ptr [eax] */
        const uint32_t t24 = edx;
        const uint32_t t25 = rd32(gp(g, eax));
        /* 56ea95 ja 0x56ea89 */
        if (t24 > t25) {
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_56ea89;
        }
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_56ea97;
        L_56ed10: COVX(0x56ed10);
        /* 56ed10 fld dword ptr [esp + 0x28] */
        const double t26 = (double)ldf((gp(g, esp) + 0x28));
        /* 56ed14 sub esp, 0xc */
        const uint32_t t27 = (uint32_t)(esp - 0xcu);
        const uint32_t t28 = esp;
        esp = t27;
        /* 56ed17 fstp dword ptr [esp + 0x8] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8), (float)t26);
        /* 56ed1b fld dword ptr [esp + 0x30] */
        const double t29 = (double)ldf((gp(g, esp) + 0x30));
        /* 56ed1f fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t29);
        /* 56ed23 fld dword ptr [esp + 0x2c] */
        const double t30 = (double)ldf((gp(g, esp) + 0x2c));
        { const double n0_ = t30; x[0] = n0_; }
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_56ed27;
        L_56eb7f: COVX(0x56eb7f);
        /* 56eb7f mov edi, dword ptr [eax] */
        edi = rd32(gp(g, eax));
        /* 56eb81 test edi, edi */
        const uint32_t t31 = (edi & edi);
        /* 56eb83 jne 0x56eb9b */
        if (t31 != 0) {
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_56eb9b;
        }
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_56eb85;
        L_56ead0: COVX(0x56ead0);
        /* 56ead0 mov edi, dword ptr [ecx] */
        edi = rd32(gp(g, ecx));
        /* 56ead2 fsubp st(1), st */
        X86C_RCSYNC();
        const double t32 = R(x[1] - x[0]);
        /* 56ead4 sub edi, edx */
        const uint32_t t33 = (uint32_t)(edi - edx);
        const uint32_t t34 = edi;
        edi = t33;
        /* 56ead6 mov dword ptr [esp + 0x14], edi */
        wr32((gp(g, esp) + 0x14), edi);
        /* 56eada fild dword ptr [esp + 0x14] */
        const double t35 = (double)(int32_t)rd32((gp(g, esp) + 0x14));
        /* 56eade test edi, edi */
        const uint32_t t36 = (edi & edi);
        /* 56eae0 jge 0x56eae8 */
        if (!((int32_t)t36 < 0)) {
        { const double n0_ = t35; const double n1_ = t32; x[0] = n0_; x[1] = n1_; }
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_56eae8;
        }
        { const double n0_ = t35; const double n1_ = t32; x[0] = n0_; x[1] = n1_; }
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_56eae2;
        L_56eaca: COVX(0x56eaca);
        /* 56eaca fadd dword ptr [0x904df8] */
        X86C_RCSYNC();
        const double t37 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
        { const double n0_ = t37; x[0] = n0_; }
        goto L_56ead0;
        L_56eab8: COVX(0x56eab8);
        /* 56eab8 fsubp st(1), st */
        X86C_RCSYNC();
        const double t38 = R(x[1] - x[0]);
        /* 56eaba jmp 0x56eaea */
        { const double n0_ = t38; x[0] = n0_; }
        goto L_56eaea;
        L_56eab2: COVX(0x56eab2);
        /* 56eab2 fadd dword ptr [0x904df8] */
        X86C_RCSYNC();
        const double t39 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
        { const double n0_ = t39; x[0] = n0_; }
        goto L_56eab8;
        L_56ed27: COVX(0x56ed27);
        /* 56ed27 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56ed2c fstp dword ptr [esp] */
        X86C_RCSYNC();
        stf(gp(g, esp), (float)x[0]);
        /* 56ed2f call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x56ed34u, 0, 0);
        /* 56ed34 add esp, 0xc */
        const uint32_t t40 = (uint32_t)(esp + 0xcu);
        esp = t40;
        /* 56ed37 pop edi */
        const uint32_t t41 = rd32(gp(g, esp));
        esp += 4;
        edi = t41;
        /* 56ed38 pop ebx */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        ebx = t42;
        /* 56ed39 add esp, 0x30 */
        const uint32_t t43 = (uint32_t)(esp + 0x30u);
        esp = t43;
        /* 56ed3c ret  */
        esp += 4;
        goto out;
        L_56eb9b: COVX(0x56eb9b);
        /* 56eb9b fld dword ptr [0x1a276b8] */
        const double t44 = (double)ldf(g + (uint32_t)(0x1a276b8u));
        /* 56eba1 fnstcw word ptr [esp + 0x8] */
        wr16((gp(g, esp) + 0x8), X86C_FNSTCW());
        /* 56eba5 movzx eax, word ptr [esp + 0x8] */
        eax = rd16z((gp(g, esp) + 0x8));
        /* 56ebaa fld st(0) */
        /* 56ebac or eax, 0xc00 */
        const uint32_t t45 = (uint32_t)(eax | 0xc00u);
        eax = t45;
        /* 56ebb1 mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 56ebb5 mov eax, edi */
        eax = edi;
        /* 56ebb7 lea ecx, [eax + 0x10] */
        ecx = (uint32_t)(eax + 0x10u);
        /* 56ebba fldcw word ptr [esp + 0x14] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x14)));
        /* 56ebbe fistp qword ptr [esp + 0x14] */
        wr64((gp(g, esp) + 0x14), X86C_FIST64(t44));
        /* 56ebc2 mov edx, dword ptr [esp + 0x14] */
        edx = rd32((gp(g, esp) + 0x14));
        /* 56ebc6 fldcw word ptr [esp + 0x8] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x8)));
        /* 56ebca cmp edx, dword ptr [eax] */
        const uint32_t t46 = edx;
        const uint32_t t47 = rd32(gp(g, eax));
        /* 56ebcc jbe 0x56ebdc */
        if (t46 <= t47) {
        { const double n0_ = t44; x[0] = n0_; }
        fl_z = (uint32_t)t46 == (uint32_t)t47; fl_s = ((int32_t)(uint32_t)(t46 - t47) < 0);
        goto L_56ebdc;
        }
        { const double n0_ = t44; x[0] = n0_; }
        fl_z = (uint32_t)t46 == (uint32_t)t47; fl_s = ((int32_t)(uint32_t)(t46 - t47) < 0);
        goto L_56ebce;
        L_56eb85: COVX(0x56eb85);
        /* 56eb85 fld dword ptr [esi + 0x8] */
        const double t48 = (double)ldf((gp(g, esi) + 0x8));
        /* 56eb88 fstp dword ptr [esp + 0x14] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x14), (float)t48);
        /* 56eb8c fld dword ptr [esi + 0xc] */
        const double t49 = (double)ldf((gp(g, esi) + 0xc));
        /* 56eb8f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t49);
        /* 56eb93 fld dword ptr [esi + 0x10] */
        const double t50 = (double)ldf((gp(g, esi) + 0x10));
        /* 56eb96 jmp 0x56ecb3 */
        { const double n0_ = t50; x[0] = n0_; }
        goto L_56ecb3;
        L_56eae8: COVX(0x56eae8);
        /* 56eae8 fdivp st(1), st */
        X86C_RCSYNC();
        const double t51 = R(x[1] / x[0]);
        { const double n0_ = t51; x[0] = n0_; }
        goto L_56eaea;
        L_56eae2: COVX(0x56eae2);
        /* 56eae2 fadd dword ptr [0x904df8] */
        X86C_RCSYNC();
        const double t52 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
        { const double n0_ = t52; x[0] = n0_; }
        goto L_56eae8;
        L_56eaea: COVX(0x56eaea);
        /* 56eaea fstp dword ptr [esp + 0x8] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8), (float)x[0]);
        /* 56eaee add eax, 0x4 */
        const uint32_t t53 = (uint32_t)(eax + 0x4u);
        eax = t53;
        /* 56eaf1 fld dword ptr [eax] */
        const double t54 = (double)ldf(gp(g, eax));
        /* 56eaf3 add eax, 0x4 */
        const uint32_t t55 = (uint32_t)(eax + 0x4u);
        eax = t55;
        /* 56eaf6 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t54);
        /* 56eafa add ecx, 0x4 */
        const uint32_t t56 = (uint32_t)(ecx + 0x4u);
        ecx = t56;
        /* 56eafd fld dword ptr [eax] */
        const double t57 = (double)ldf(gp(g, eax));
        /* 56eaff add ecx, 0x4 */
        const uint32_t t58 = (uint32_t)(ecx + 0x4u);
        ecx = t58;
        /* 56eb02 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t57);
        /* 56eb06 fld dword ptr [eax + 0x4] */
        const double t59 = (double)ldf((gp(g, eax) + 0x4));
        /* 56eb09 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t59);
        /* 56eb0d fld dword ptr [ecx - 0x4] */
        const double t60 = (double)ldf((gp(g, ecx) - 0x4));
        /* 56eb10 fld dword ptr [esp + 0xc] */
        const double t61 = (double)ldf((gp(g, esp) + 0xc));
        /* 56eb14 fld st(0) */
        /* 56eb16 fsubp st(2), st */
        const double t62 = R(t60 - t61);
        /* 56eb18 fld dword ptr [esp + 0x8] */
        const double t63 = (double)ldf((gp(g, esp) + 0x8));
        /* 56eb1c fld st(0) */
        /* 56eb1e fmulp st(3), st */
        const double t64 = R(t62 * t63);
        /* 56eb20 fxch st(2) */
        /* 56eb22 faddp st(1), st */
        const double t65 = R(t61 + t64);
        /* 56eb24 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t65);
        /* 56eb28 fld dword ptr [ecx] */
        const double t66 = (double)ldf(gp(g, ecx));
        /* 56eb2a fld dword ptr [esp + 0x10] */
        const double t67 = (double)ldf((gp(g, esp) + 0x10));
        /* 56eb2e fld st(0) */
        /* 56eb30 fsubp st(2), st */
        const double t68 = R(t66 - t67);
        /* 56eb32 fld st(2) */
        /* 56eb34 fmulp st(2), st */
        const double t69 = R(t68 * t63);
        /* 56eb36 faddp st(1), st */
        const double t70 = R(t69 + t67);
        /* 56eb38 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t70);
        /* 56eb3c fld dword ptr [ecx + 0x4] */
        const double t71 = (double)ldf((gp(g, ecx) + 0x4));
        /* 56eb3f fld dword ptr [esp + 0x14] */
        const double t72 = (double)ldf((gp(g, esp) + 0x14));
        /* 56eb43 fld st(0) */
        /* 56eb45 fsubp st(2), st */
        const double t73 = R(t71 - t72);
        /* 56eb47 fxch st(1) */
        /* 56eb49 fmulp st(2), st */
        const double t74 = R(t63 * t73);
        /* 56eb4b faddp st(1), st */
        const double t75 = R(t74 + t72);
        /* 56eb4d fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t75);
        /* 56eb51 fld dword ptr [esi + 0x38] */
        const double t76 = (double)ldf((gp(g, esi) + 0x38));
        /* 56eb54 fadd dword ptr [esp + 0xc] */
        const double t77 = R(t76 + (double)ldf((gp(g, esp) + 0xc)));
        /* 56eb58 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t77);
        /* 56eb5c fld dword ptr [esi + 0x3c] */
        const double t78 = (double)ldf((gp(g, esi) + 0x3c));
        /* 56eb5f fadd dword ptr [esp + 0x24] */
        const double t79 = R(t78 + (double)ldf((gp(g, esp) + 0x24)));
        /* 56eb63 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t79);
        /* 56eb67 fld dword ptr [esi + 0x40] */
        const double t80 = (double)ldf((gp(g, esi) + 0x40));
        /* 56eb6a fadd dword ptr [esp + 0x28] */
        const double t81 = R(t80 + (double)ldf((gp(g, esp) + 0x28)));
        { const double n0_ = t81; x[0] = n0_; }
        fl_z = t58 == 0; fl_s = ((int32_t)t58 < 0);
        goto L_56eb6e;
        L_56ebdc: COVX(0x56ebdc);
        /* 56ebdc mov ebx, dword ptr [0x1a276bc] */
        ebx = rd32(g + (uint32_t)(0x1a276bcu));
        /* 56ebe2 mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 56ebe4 dec ebx */
        const uint32_t t82 = (uint32_t)(ebx - 1u);
        ebx = t82;
        /* 56ebe5 cmp edx, ebx */
        const uint32_t t83 = edx;
        const uint32_t t84 = ebx;
        /* 56ebe7 jne 0x56ec01 */
        if (t83 != t84) {
        fl_z = (uint32_t)t83 == (uint32_t)t84; fl_s = ((int32_t)(uint32_t)(t83 - t84) < 0);
        goto L_56ec01;
        }
        fl_z = (uint32_t)t83 == (uint32_t)t84; fl_s = ((int32_t)(uint32_t)(t83 - t84) < 0);
        goto L_56ebe9;
        L_56ebce: COVX(0x56ebce);
        /* 56ebce cmp edx, dword ptr [ecx] */
        const uint32_t t85 = edx;
        const uint32_t t86 = rd32(gp(g, ecx));
        /* 56ebd0 jb 0x56ebdc */
        if (t85 < t86) {
        fl_z = (uint32_t)t85 == (uint32_t)t86; fl_s = ((int32_t)(uint32_t)(t85 - t86) < 0);
        goto L_56ebdc;
        }
        fl_z = (uint32_t)t85 == (uint32_t)t86; fl_s = ((int32_t)(uint32_t)(t85 - t86) < 0);
        goto L_56ebd2;
        L_56ecb3: COVX(0x56ecb3);
        /* 56ecb3 fstp dword ptr [esp + 0x1c] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 56ecb7 sub esp, 0xc */
        const uint32_t t87 = (uint32_t)(esp - 0xcu);
        const uint32_t t88 = esp;
        esp = t87;
        /* 56ecba fld dword ptr [0x1a276c0] */
        const double t89 = (double)ldf(g + (uint32_t)(0x1a276c0u));
        /* 56ecc0 fld st(0) */
        /* 56ecc2 fld1  */
        /* 56ecc4 fsubrp st(1), st */
        const double t90 = R(1.0 - t89);
        /* 56ecc6 fld st(1) */
        /* 56ecc8 fmul dword ptr [esp + 0x20] */
        const double t91 = R(t89 * (double)ldf((gp(g, esp) + 0x20)));
        /* 56eccc fld dword ptr [esp + 0x2c] */
        const double t92 = (double)ldf((gp(g, esp) + 0x2c));
        /* 56ecd0 fmul st, st(2) */
        const double t93 = R(t92 * t90);
        /* 56ecd2 faddp st(1), st */
        const double t94 = R(t91 + t93);
        /* 56ecd4 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t94);
        /* 56ecd8 fld st(1) */
        /* 56ecda fmul dword ptr [esp + 0x24] */
        const double t95 = R(t89 * (double)ldf((gp(g, esp) + 0x24)));
        /* 56ecde fld dword ptr [esp + 0x30] */
        const double t96 = (double)ldf((gp(g, esp) + 0x30));
        /* 56ece2 fmul st, st(2) */
        const double t97 = R(t96 * t90);
        /* 56ece4 faddp st(1), st */
        const double t98 = R(t95 + t97);
        /* 56ece6 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t98);
        /* 56ecea fld dword ptr [esp + 0x28] */
        const double t99 = (double)ldf((gp(g, esp) + 0x28));
        /* 56ecee fmulp st(2), st */
        const double t100 = R(t89 * t99);
        /* 56ecf0 fmul dword ptr [esp + 0x34] */
        const double t101 = R(t90 * (double)ldf((gp(g, esp) + 0x34)));
        /* 56ecf4 faddp st(1), st */
        const double t102 = R(t100 + t101);
        /* 56ecf6 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t102);
        /* 56ecfa fld dword ptr [esp + 0x40] */
        const double t103 = (double)ldf((gp(g, esp) + 0x40));
        /* 56ecfe fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t103);
        /* 56ed02 fld dword ptr [esp + 0x3c] */
        const double t104 = (double)ldf((gp(g, esp) + 0x3c));
        /* 56ed06 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t104);
        /* 56ed0a fld dword ptr [esp + 0x38] */
        const double t105 = (double)ldf((gp(g, esp) + 0x38));
        /* 56ed0e jmp 0x56ed27 */
        { const double n0_ = t105; x[0] = n0_; }
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_56ed27;
        L_56ec01: COVX(0x56ec01);
        /* 56ec01 mov edi, edx */
        edi = edx;
        /* 56ec03 mov dword ptr [esp + 0x14], edi */
        wr32((gp(g, esp) + 0x14), edi);
        /* 56ec07 fild dword ptr [esp + 0x14] */
        const double t106 = (double)(int32_t)rd32((gp(g, esp) + 0x14));
        /* 56ec0b test edi, edi */
        const uint32_t t107 = (edi & edi);
        /* 56ec0d jge 0x56ec15 */
        if (!((int32_t)t107 < 0)) {
        { const double n0_ = t106; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        fl_z = t107 == 0; fl_s = ((int32_t)t107 < 0);
        goto L_56ec15;
        }
        { const double n0_ = t106; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        fl_z = t107 == 0; fl_s = ((int32_t)t107 < 0);
        goto L_56ec0f;
        L_56ebe9: COVX(0x56ebe9);
        /* 56ebe9 mov dword ptr [esp + 0x14], edx */
        wr32((gp(g, esp) + 0x14), edx);
        /* 56ebed fild dword ptr [esp + 0x14] */
        const double t108 = (double)(int32_t)rd32((gp(g, esp) + 0x14));
        /* 56ebf1 mov ecx, edi */
        ecx = edi;
        /* 56ebf3 test edx, edx */
        const uint32_t t109 = (edx & edx);
        /* 56ebf5 jge 0x56ebfd */
        if (!((int32_t)t109 < 0)) {
        { const double n0_ = t108; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
        goto L_56ebfd;
        }
        { const double n0_ = t108; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
        goto L_56ebf7;
        L_56ebd2: COVX(0x56ebd2);
        /* 56ebd2 add eax, 0x10 */
        const uint32_t t110 = (uint32_t)(eax + 0x10u);
        eax = t110;
        /* 56ebd5 add ecx, 0x10 */
        const uint32_t t111 = (uint32_t)(ecx + 0x10u);
        ecx = t111;
        /* 56ebd8 cmp edx, dword ptr [eax] */
        const uint32_t t112 = edx;
        const uint32_t t113 = rd32(gp(g, eax));
        /* 56ebda ja 0x56ebce */
        if (t112 > t113) {
        fl_z = (uint32_t)t112 == (uint32_t)t113; fl_s = ((int32_t)(uint32_t)(t112 - t113) < 0);
        goto L_56ebce;
        }
        fl_z = (uint32_t)t112 == (uint32_t)t113; fl_s = ((int32_t)(uint32_t)(t112 - t113) < 0);
        goto L_56ebdc;
        L_56ec15: COVX(0x56ec15);
        /* 56ec15 mov edi, dword ptr [ecx] */
        edi = rd32(gp(g, ecx));
        /* 56ec17 fsubp st(1), st */
        X86C_RCSYNC();
        const double t114 = R(x[1] - x[0]);
        /* 56ec19 sub edi, edx */
        const uint32_t t115 = (uint32_t)(edi - edx);
        const uint32_t t116 = edi;
        edi = t115;
        /* 56ec1b mov dword ptr [esp + 0x14], edi */
        wr32((gp(g, esp) + 0x14), edi);
        /* 56ec1f fild dword ptr [esp + 0x14] */
        const double t117 = (double)(int32_t)rd32((gp(g, esp) + 0x14));
        /* 56ec23 test edi, edi */
        const uint32_t t118 = (edi & edi);
        /* 56ec25 jge 0x56ec2d */
        if (!((int32_t)t118 < 0)) {
        { const double n0_ = t117; const double n1_ = t114; x[0] = n0_; x[1] = n1_; }
        fl_z = t118 == 0; fl_s = ((int32_t)t118 < 0);
        goto L_56ec2d;
        }
        { const double n0_ = t117; const double n1_ = t114; x[0] = n0_; x[1] = n1_; }
        fl_z = t118 == 0; fl_s = ((int32_t)t118 < 0);
        goto L_56ec27;
        L_56ec0f: COVX(0x56ec0f);
        /* 56ec0f fadd dword ptr [0x904df8] */
        X86C_RCSYNC();
        const double t119 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
        { const double n0_ = t119; x[0] = n0_; }
        goto L_56ec15;
        L_56ebfd: COVX(0x56ebfd);
        /* 56ebfd fsubp st(1), st */
        X86C_RCSYNC();
        const double t120 = R(x[1] - x[0]);
        /* 56ebff jmp 0x56ec2f */
        { const double n0_ = t120; x[0] = n0_; }
        goto L_56ec2f;
        L_56ebf7: COVX(0x56ebf7);
        /* 56ebf7 fadd dword ptr [0x904df8] */
        X86C_RCSYNC();
        const double t121 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
        { const double n0_ = t121; x[0] = n0_; }
        goto L_56ebfd;
        L_56ec2d: COVX(0x56ec2d);
        /* 56ec2d fdivp st(1), st */
        X86C_RCSYNC();
        const double t122 = R(x[1] / x[0]);
        { const double n0_ = t122; x[0] = n0_; }
        goto L_56ec2f;
        L_56ec27: COVX(0x56ec27);
        /* 56ec27 fadd dword ptr [0x904df8] */
        X86C_RCSYNC();
        const double t123 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
        { const double n0_ = t123; x[0] = n0_; }
        goto L_56ec2d;
        L_56ec2f: COVX(0x56ec2f);
        /* 56ec2f fstp dword ptr [esp + 0x8] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8), (float)x[0]);
        /* 56ec33 add eax, 0x4 */
        const uint32_t t124 = (uint32_t)(eax + 0x4u);
        eax = t124;
        /* 56ec36 fld dword ptr [eax] */
        const double t125 = (double)ldf(gp(g, eax));
        /* 56ec38 add eax, 0x4 */
        const uint32_t t126 = (uint32_t)(eax + 0x4u);
        eax = t126;
        /* 56ec3b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t125);
        /* 56ec3f add ecx, 0x4 */
        const uint32_t t127 = (uint32_t)(ecx + 0x4u);
        ecx = t127;
        /* 56ec42 fld dword ptr [eax] */
        const double t128 = (double)ldf(gp(g, eax));
        /* 56ec44 add ecx, 0x4 */
        const uint32_t t129 = (uint32_t)(ecx + 0x4u);
        ecx = t129;
        /* 56ec47 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t128);
        /* 56ec4b fld dword ptr [eax + 0x4] */
        const double t130 = (double)ldf((gp(g, eax) + 0x4));
        /* 56ec4e fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t130);
        /* 56ec52 fld dword ptr [ecx - 0x4] */
        const double t131 = (double)ldf((gp(g, ecx) - 0x4));
        /* 56ec55 fld dword ptr [esp + 0xc] */
        const double t132 = (double)ldf((gp(g, esp) + 0xc));
        /* 56ec59 fld st(0) */
        /* 56ec5b fsubp st(2), st */
        const double t133 = R(t131 - t132);
        /* 56ec5d fld dword ptr [esp + 0x8] */
        const double t134 = (double)ldf((gp(g, esp) + 0x8));
        /* 56ec61 fld st(0) */
        /* 56ec63 fmulp st(3), st */
        const double t135 = R(t133 * t134);
        /* 56ec65 fxch st(2) */
        /* 56ec67 faddp st(1), st */
        const double t136 = R(t132 + t135);
        /* 56ec69 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t136);
        /* 56ec6d fld dword ptr [ecx] */
        const double t137 = (double)ldf(gp(g, ecx));
        /* 56ec6f fld dword ptr [esp + 0x14] */
        const double t138 = (double)ldf((gp(g, esp) + 0x14));
        /* 56ec73 fld st(0) */
        /* 56ec75 fsubp st(2), st */
        const double t139 = R(t137 - t138);
        /* 56ec77 fld st(2) */
        /* 56ec79 fmulp st(2), st */
        const double t140 = R(t139 * t134);
        /* 56ec7b faddp st(1), st */
        const double t141 = R(t140 + t138);
        /* 56ec7d fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t141);
        /* 56ec81 fld dword ptr [ecx + 0x4] */
        const double t142 = (double)ldf((gp(g, ecx) + 0x4));
        /* 56ec84 fld dword ptr [esp + 0x10] */
        const double t143 = (double)ldf((gp(g, esp) + 0x10));
        /* 56ec88 fld st(0) */
        /* 56ec8a fsubp st(2), st */
        const double t144 = R(t142 - t143);
        /* 56ec8c fxch st(1) */
        /* 56ec8e fmulp st(2), st */
        const double t145 = R(t134 * t144);
        /* 56ec90 faddp st(1), st */
        const double t146 = R(t145 + t143);
        /* 56ec92 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t146);
        /* 56ec96 fld dword ptr [esi + 0x38] */
        const double t147 = (double)ldf((gp(g, esi) + 0x38));
        /* 56ec99 fadd dword ptr [esp + 0xc] */
        const double t148 = R(t147 + (double)ldf((gp(g, esp) + 0xc)));
        /* 56ec9d fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t148);
        /* 56eca1 fld dword ptr [esi + 0x3c] */
        const double t149 = (double)ldf((gp(g, esi) + 0x3c));
        /* 56eca4 fadd dword ptr [esp + 0x18] */
        const double t150 = R(t149 + (double)ldf((gp(g, esp) + 0x18)));
        /* 56eca8 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t150);
        /* 56ecac fld dword ptr [esi + 0x40] */
        const double t151 = (double)ldf((gp(g, esi) + 0x40));
        /* 56ecaf fadd dword ptr [esp + 0x1c] */
        const double t152 = R(t151 + (double)ldf((gp(g, esp) + 0x1c)));
        { const double n0_ = t152; x[0] = n0_; }
        fl_z = t129 == 0; fl_s = ((int32_t)t129 < 0);
        goto L_56ecb3;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_56ea30_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_56ea30(s, g, SELF, 0); }
static void *nat_56ea30(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x56EA30U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_56ea30(s, g, SELF, 1); else body_56ea30_pc53(s, g, SELF);
    return memory;
}
GATED_WRAPPER(56ea30)
static inline __attribute__((always_inline)) void body_56f180(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_56f180: COVX(0x56f180);
        /* 56f180 movsx ecx, word ptr [0x1aed2d4] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x1aed2d4u));
        /* 56f187 sub esp, 0xc */
        const uint32_t t0 = (uint32_t)(esp - 0xcu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 56f18a dec ecx */
        const uint32_t t2 = (uint32_t)(ecx - 1u);
        ecx = t2;
        /* 56f18b push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 56f18c mov esi, dword ptr [eax + 0x34] */
        esi = rd32((gp(g, eax) + 0x34));
        /* 56f18f cmp ecx, 0x20 */
        const uint32_t t4 = ecx;
        const uint32_t t5 = 0x20u;
        /* 56f192 ja 0x56f564 */
        if (t4 > t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_56f564;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_56f198;
        L_56f564: COVX(0x56f564);
        /* 56f564 pop esi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        esi = t6;
        /* 56f565 add esp, 0xc */
        const uint32_t t7 = (uint32_t)(esp + 0xcu);
        esp = t7;
        /* 56f568 ret  */
        esp += 4;
        goto out;
        L_56f198: COVX(0x56f198);
        /* 56f198 movzx ecx, byte ptr [ecx + 0x56f598] */
        ecx = (uint32_t)g[(uint32_t)(ecx + 0x56f598u)];
        /* 56f19f push edi */
        const uint32_t t8 = edi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 56f1a0 jmp dword ptr [4*ecx + 0x56f56c] */
        switch (ecx) {
        case 0u:
        goto L_56f3cb;
        case 1u:
        goto L_56f40d;
        case 2u:
        goto L_56f459;
        case 3u:
        goto L_56f433;
        case 4u:
        goto L_56f4e1;
        case 5u:
        goto L_56f1ef;
        case 6u:
        goto L_56f303;
        case 7u:
        goto L_56f365;
        case 8u:
        goto L_56f29b;
        case 9u:
        goto L_56f1a7;
        case 10u:
        goto L_56f563;
        default: __builtin_unreachable();
        }
        L_56f3cb: COVX(0x56f3cb);
        /* 56f3cb mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f3d0 fld dword ptr [eax + 0xc] */
        const double t9 = (double)ldf((gp(g, eax) + 0xc));
        /* 56f3d3 fstp dword ptr [esi + 0x5c0] */
        stf((gp(g, esi) + 0x5c0), (float)t9);
        /* 56f3d9 fld dword ptr [eax + 0x1c] */
        const double t10 = (double)ldf((gp(g, eax) + 0x1c));
        /* 56f3dc fstp dword ptr [esi + 0x5c4] */
        stf((gp(g, esi) + 0x5c4), (float)t10);
        /* 56f3e2 fld dword ptr [eax + 0x2c] */
        const double t11 = (double)ldf((gp(g, eax) + 0x2c));
        /* 56f3e5 fstp dword ptr [esi + 0x5c8] */
        stf((gp(g, esi) + 0x5c8), (float)t11);
        /* 56f3eb test byte ptr [esi + 0x674], 0x8 */
        const uint32_t t12 = ((uint32_t)g[(uint32_t)(esi + 0x674u)] & 0x8u);
        /* 56f3f2 je 0x56f563 */
        if (t12 == 0) {
        fl_z = t12 == 0; fl_s = ((int8_t)t12 < 0);
        goto L_56f563;
        }
        fl_z = t12 == 0; fl_s = ((int8_t)t12 < 0);
        goto L_56f3f8;
        L_56f40d: COVX(0x56f40d);
        /* 56f40d mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f412 fld dword ptr [eax + 0xc] */
        const double t13 = (double)ldf((gp(g, eax) + 0xc));
        /* 56f415 pop edi */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        edi = t14;
        /* 56f416 fstp dword ptr [esi + 0x5d8] */
        stf((gp(g, esi) + 0x5d8), (float)t13);
        /* 56f41c fld dword ptr [eax + 0x1c] */
        const double t15 = (double)ldf((gp(g, eax) + 0x1c));
        /* 56f41f fstp dword ptr [esi + 0x5dc] */
        stf((gp(g, esi) + 0x5dc), (float)t15);
        /* 56f425 fld dword ptr [eax + 0x2c] */
        const double t16 = (double)ldf((gp(g, eax) + 0x2c));
        /* 56f428 fstp dword ptr [esi + 0x5e0] */
        stf((gp(g, esi) + 0x5e0), (float)t16);
        /* 56f42e pop esi */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        esi = t17;
        /* 56f42f add esp, 0xc */
        const uint32_t t18 = (uint32_t)(esp + 0xcu);
        esp = t18;
        /* 56f432 ret  */
        esp += 4;
        goto out;
        L_56f459: COVX(0x56f459);
        /* 56f459 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x56f45eu, 0, 0);
        /* 56f45e fld dword ptr [0x165dfd4] */
        const double t19 = (double)ldf(g + (uint32_t)(0x165dfd4u));
        /* 56f464 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f469 sub esp, 0xc */
        const uint32_t t20 = (uint32_t)(esp - 0xcu);
        const uint32_t t21 = esp;
        esp = t20;
        /* 56f46c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t19);
        /* 56f470 fld dword ptr [0x906288] */
        const double t22 = (double)ldf(g + (uint32_t)(0x906288u));
        /* 56f476 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t22);
        /* 56f47a fld dword ptr [0xb5d144] */
        const double t23 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 56f480 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t23);
        /* 56f483 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x56f488u, 0, 0);
        /* 56f488 fld dword ptr [eax + 0xc] */
        const double t24 = (double)ldf((gp(g, eax) + 0xc));
        /* 56f48b add esp, 0xc */
        const uint32_t t25 = (uint32_t)(esp + 0xcu);
        esp = t25;
        /* 56f48e fstp dword ptr [esi + 0x5f0] */
        stf((gp(g, esi) + 0x5f0), (float)t24);
        /* 56f494 fld dword ptr [eax + 0x1c] */
        const double t26 = (double)ldf((gp(g, eax) + 0x1c));
        /* 56f497 fstp dword ptr [esi + 0x5f4] */
        stf((gp(g, esi) + 0x5f4), (float)t26);
        /* 56f49d fld dword ptr [eax + 0x2c] */
        const double t27 = (double)ldf((gp(g, eax) + 0x2c));
        /* 56f4a0 fstp dword ptr [esi + 0x5f8] */
        stf((gp(g, esi) + 0x5f8), (float)t27);
        /* 56f4a6 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x56f4abu, 0, 0);
        /* 56f4ab test byte ptr [esi + 0x674], 0x8 */
        const uint32_t t28 = ((uint32_t)g[(uint32_t)(esi + 0x674u)] & 0x8u);
        /* 56f4b2 je 0x56f4c9 */
        if (t28 == 0) {
        fl_z = t28 == 0; fl_s = ((int8_t)t28 < 0);
        goto L_56f4c9;
        }
        fl_z = t28 == 0; fl_s = ((int8_t)t28 < 0);
        goto L_56f4b4;
        L_56f433: COVX(0x56f433);
        /* 56f433 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f438 fld dword ptr [eax + 0xc] */
        const double t29 = (double)ldf((gp(g, eax) + 0xc));
        /* 56f43b pop edi */
        const uint32_t t30 = rd32(gp(g, esp));
        esp += 4;
        edi = t30;
        /* 56f43c fstp dword ptr [esi + 0x5e4] */
        stf((gp(g, esi) + 0x5e4), (float)t29);
        /* 56f442 fld dword ptr [eax + 0x1c] */
        const double t31 = (double)ldf((gp(g, eax) + 0x1c));
        /* 56f445 fstp dword ptr [esi + 0x5e8] */
        stf((gp(g, esi) + 0x5e8), (float)t31);
        /* 56f44b fld dword ptr [eax + 0x2c] */
        const double t32 = (double)ldf((gp(g, eax) + 0x2c));
        /* 56f44e fstp dword ptr [esi + 0x5ec] */
        stf((gp(g, esi) + 0x5ec), (float)t32);
        /* 56f454 pop esi */
        const uint32_t t33 = rd32(gp(g, esp));
        esp += 4;
        esi = t33;
        /* 56f455 add esp, 0xc */
        const uint32_t t34 = (uint32_t)(esp + 0xcu);
        esp = t34;
        /* 56f458 ret  */
        esp += 4;
        goto out;
        L_56f4e1: COVX(0x56f4e1);
        /* 56f4e1 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x56f4e6u, 0, 0);
        /* 56f4e6 fld dword ptr [0xe9923c] */
        const double t35 = (double)ldf(g + (uint32_t)(0xe9923cu));
        /* 56f4ec mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f4f1 sub esp, 0xc */
        const uint32_t t36 = (uint32_t)(esp - 0xcu);
        const uint32_t t37 = esp;
        esp = t36;
        /* 56f4f4 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t35);
        /* 56f4f8 fld dword ptr [0x906288] */
        const double t38 = (double)ldf(g + (uint32_t)(0x906288u));
        /* 56f4fe fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t38);
        /* 56f502 fld dword ptr [0xb5d144] */
        const double t39 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 56f508 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t39);
        /* 56f50b call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x56f510u, 0, 0);
        /* 56f510 fld dword ptr [eax + 0xc] */
        const double t40 = (double)ldf((gp(g, eax) + 0xc));
        /* 56f513 add esp, 0xc */
        const uint32_t t41 = (uint32_t)(esp + 0xcu);
        esp = t41;
        /* 56f516 fstp dword ptr [esi + 0x5fc] */
        stf((gp(g, esi) + 0x5fc), (float)t40);
        /* 56f51c fld dword ptr [eax + 0x1c] */
        const double t42 = (double)ldf((gp(g, eax) + 0x1c));
        /* 56f51f fstp dword ptr [esi + 0x600] */
        stf((gp(g, esi) + 0x600), (float)t42);
        /* 56f525 fld dword ptr [eax + 0x2c] */
        const double t43 = (double)ldf((gp(g, eax) + 0x2c));
        /* 56f528 fstp dword ptr [esi + 0x604] */
        stf((gp(g, esi) + 0x604), (float)t43);
        /* 56f52e call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x56f533u, 0, 0);
        /* 56f533 test byte ptr [esi + 0x674], 0x8 */
        const uint32_t t44 = ((uint32_t)g[(uint32_t)(esi + 0x674u)] & 0x8u);
        /* 56f53a je 0x56f551 */
        if (t44 == 0) {
        fl_z = t44 == 0; fl_s = ((int8_t)t44 < 0);
        goto L_56f551;
        }
        fl_z = t44 == 0; fl_s = ((int8_t)t44 < 0);
        goto L_56f53c;
        L_56f1ef: COVX(0x56f1ef);
        /* 56f1ef fld dword ptr [0x8af004] */
        const double t45 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 56f1f5 mov edi, esi */
        edi = esi;
        /* 56f1f7 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t45);
        /* 56f1fb fld1  */
        /* 56f1fd fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)1.0);
        /* 56f201 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t45);
        /* 56f205 call 0x429710 */
        { const double n0_ = t45; x[0] = n0_; }
        CALL(sub_429710, 0x429710u, 0x56f20au, 1, 1);
        /* 56f20a mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f210 fst dword ptr [ecx + 0xc] */
        stf((gp(g, ecx) + 0xc), (float)x[0]);
        /* 56f213 lea edx, [edi + 0x70c] */
        edx = (uint32_t)(edi + 0x70cu);
        /* 56f219 fst dword ptr [ecx + 0x1c] */
        stf((gp(g, ecx) + 0x1c), (float)x[0]);
        /* 56f21c lea eax, [esp + 0x8] */
        eax = (uint32_t)(esp + 0x8u);
        /* 56f220 fstp dword ptr [ecx + 0x2c] */
        stf((gp(g, ecx) + 0x2c), (float)x[0]);
        /* 56f223 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x56f228u, 0, 0);
        /* 56f228 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x56f22du, 0, 0);
        /* 56f22d call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x56f232u, 0, 0);
        /* 56f232 fld dword ptr [0x8af004] */
        const double t46 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 56f238 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f23d sub esp, 0xc */
        const uint32_t t47 = (uint32_t)(esp - 0xcu);
        const uint32_t t48 = esp;
        esp = t47;
        /* 56f240 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t46);
        /* 56f244 fld dword ptr [0x12848d4] */
        const double t49 = (double)ldf(g + (uint32_t)(0x12848d4u));
        /* 56f24a fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t49);
        /* 56f24e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t46);
        /* 56f251 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x56f256u, 0, 0);
        /* 56f256 fld dword ptr [eax + 0xc] */
        const double t50 = (double)ldf((gp(g, eax) + 0xc));
        /* 56f259 add esp, 0xc */
        const uint32_t t51 = (uint32_t)(esp + 0xcu);
        esp = t51;
        /* 56f25c fstp dword ptr [edi + 0x5cc] */
        stf((gp(g, edi) + 0x5cc), (float)t50);
        /* 56f262 fld dword ptr [eax + 0x1c] */
        const double t52 = (double)ldf((gp(g, eax) + 0x1c));
        /* 56f265 fstp dword ptr [edi + 0x5d0] */
        stf((gp(g, edi) + 0x5d0), (float)t52);
        /* 56f26b fld dword ptr [eax + 0x2c] */
        const double t53 = (double)ldf((gp(g, eax) + 0x2c));
        /* 56f26e fstp dword ptr [edi + 0x5d4] */
        stf((gp(g, edi) + 0x5d4), (float)t53);
        /* 56f274 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x56f279u, 0, 0);
        /* 56f279 test byte ptr [edi + 0x674], 0x8 */
        const uint32_t t54 = ((uint32_t)g[(uint32_t)(edi + 0x674u)] & 0x8u);
        /* 56f280 je 0x56f563 */
        if (t54 == 0) {
        fl_z = t54 == 0; fl_s = ((int8_t)t54 < 0);
        goto L_56f563;
        }
        fl_z = t54 == 0; fl_s = ((int8_t)t54 < 0);
        goto L_56f286;
        L_56f303: COVX(0x56f303);
        /* 56f303 fld1  */
        /* 56f305 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)1.0);
        /* 56f309 fld dword ptr [0x8af004] */
        const double t55 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 56f30f fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t55);
        /* 56f313 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t55);
        /* 56f317 call 0x429710 */
        { const double n0_ = t55; x[0] = n0_; }
        CALL(sub_429710, 0x429710u, 0x56f31cu, 1, 1);
        /* 56f31c mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f322 fst dword ptr [ecx + 0xc] */
        stf((gp(g, ecx) + 0xc), (float)x[0]);
        /* 56f325 lea edx, [esi + 0x62c] */
        edx = (uint32_t)(esi + 0x62cu);
        /* 56f32b fst dword ptr [ecx + 0x1c] */
        stf((gp(g, ecx) + 0x1c), (float)x[0]);
        /* 56f32e lea eax, [esp + 0x8] */
        eax = (uint32_t)(esp + 0x8u);
        /* 56f332 fstp dword ptr [ecx + 0x2c] */
        stf((gp(g, ecx) + 0x2c), (float)x[0]);
        /* 56f335 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x56f33au, 0, 0);
        /* 56f33a call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x56f33fu, 0, 0);
        /* 56f33f mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f344 fld dword ptr [eax + 0xc] */
        const double t56 = (double)ldf((gp(g, eax) + 0xc));
        /* 56f347 pop edi */
        const uint32_t t57 = rd32(gp(g, esp));
        esp += 4;
        edi = t57;
        /* 56f348 fstp dword ptr [esi + 0x620] */
        stf((gp(g, esi) + 0x620), (float)t56);
        /* 56f34e fld dword ptr [eax + 0x1c] */
        const double t58 = (double)ldf((gp(g, eax) + 0x1c));
        /* 56f351 fstp dword ptr [esi + 0x624] */
        stf((gp(g, esi) + 0x624), (float)t58);
        /* 56f357 fld dword ptr [eax + 0x2c] */
        const double t59 = (double)ldf((gp(g, eax) + 0x2c));
        /* 56f35a fstp dword ptr [esi + 0x628] */
        stf((gp(g, esi) + 0x628), (float)t59);
        /* 56f360 pop esi */
        const uint32_t t60 = rd32(gp(g, esp));
        esp += 4;
        esi = t60;
        /* 56f361 add esp, 0xc */
        const uint32_t t61 = (uint32_t)(esp + 0xcu);
        esp = t61;
        /* 56f364 ret  */
        esp += 4;
        goto out;
        L_56f365: COVX(0x56f365);
        /* 56f365 fld dword ptr [0xb087cc] */
        const double t62 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 56f36b fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t62);
        /* 56f36f fld dword ptr [0x8af004] */
        const double t63 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 56f375 fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t63);
        /* 56f379 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t63);
        /* 56f37d call 0x429710 */
        { const double n0_ = t63; x[0] = n0_; }
        CALL(sub_429710, 0x429710u, 0x56f382u, 1, 1);
        /* 56f382 mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f388 fst dword ptr [ecx + 0xc] */
        stf((gp(g, ecx) + 0xc), (float)x[0]);
        /* 56f38b lea edx, [esi + 0x644] */
        edx = (uint32_t)(esi + 0x644u);
        /* 56f391 fst dword ptr [ecx + 0x1c] */
        stf((gp(g, ecx) + 0x1c), (float)x[0]);
        /* 56f394 lea eax, [esp + 0x8] */
        eax = (uint32_t)(esp + 0x8u);
        /* 56f398 fstp dword ptr [ecx + 0x2c] */
        stf((gp(g, ecx) + 0x2c), (float)x[0]);
        /* 56f39b call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x56f3a0u, 0, 0);
        /* 56f3a0 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x56f3a5u, 0, 0);
        /* 56f3a5 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f3aa fld dword ptr [eax + 0xc] */
        const double t64 = (double)ldf((gp(g, eax) + 0xc));
        /* 56f3ad pop edi */
        const uint32_t t65 = rd32(gp(g, esp));
        esp += 4;
        edi = t65;
        /* 56f3ae fstp dword ptr [esi + 0x638] */
        stf((gp(g, esi) + 0x638), (float)t64);
        /* 56f3b4 fld dword ptr [eax + 0x1c] */
        const double t66 = (double)ldf((gp(g, eax) + 0x1c));
        /* 56f3b7 fstp dword ptr [esi + 0x63c] */
        stf((gp(g, esi) + 0x63c), (float)t66);
        /* 56f3bd fld dword ptr [eax + 0x2c] */
        const double t67 = (double)ldf((gp(g, eax) + 0x2c));
        /* 56f3c0 fstp dword ptr [esi + 0x640] */
        stf((gp(g, esi) + 0x640), (float)t67);
        /* 56f3c6 pop esi */
        const uint32_t t68 = rd32(gp(g, esp));
        esp += 4;
        esi = t68;
        /* 56f3c7 add esp, 0xc */
        const uint32_t t69 = (uint32_t)(esp + 0xcu);
        esp = t69;
        /* 56f3ca ret  */
        esp += 4;
        goto out;
        L_56f29b: COVX(0x56f29b);
        /* 56f29b fld dword ptr [0x8af004] */
        const double t70 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 56f2a1 add esi, 0x510 */
        const uint32_t t71 = (uint32_t)(esi + 0x510u);
        esi = t71;
        /* 56f2a7 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t70);
        /* 56f2ab fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t70);
        /* 56f2af fld1  */
        /* 56f2b1 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)1.0);
        /* 56f2b5 call 0x429710 */
        { const double n0_ = t70; x[0] = n0_; }
        CALL(sub_429710, 0x429710u, 0x56f2bau, 1, 1);
        /* 56f2ba mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f2c0 fst dword ptr [ecx + 0xc] */
        stf((gp(g, ecx) + 0xc), (float)x[0]);
        /* 56f2c3 lea edx, [esi + 0x104] */
        edx = (uint32_t)(esi + 0x104u);
        /* 56f2c9 fst dword ptr [ecx + 0x1c] */
        stf((gp(g, ecx) + 0x1c), (float)x[0]);
        /* 56f2cc lea eax, [esp + 0x8] */
        eax = (uint32_t)(esp + 0x8u);
        /* 56f2d0 fstp dword ptr [ecx + 0x2c] */
        stf((gp(g, ecx) + 0x2c), (float)x[0]);
        /* 56f2d3 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x56f2d8u, 0, 0);
        /* 56f2d8 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x56f2ddu, 0, 0);
        /* 56f2dd mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f2e2 fld dword ptr [eax + 0xc] */
        const double t72 = (double)ldf((gp(g, eax) + 0xc));
        /* 56f2e5 pop edi */
        const uint32_t t73 = rd32(gp(g, esp));
        esp += 4;
        edi = t73;
        /* 56f2e6 fstp dword ptr [esi + 0xf8] */
        stf((gp(g, esi) + 0xf8), (float)t72);
        /* 56f2ec fld dword ptr [eax + 0x1c] */
        const double t74 = (double)ldf((gp(g, eax) + 0x1c));
        /* 56f2ef fstp dword ptr [esi + 0xfc] */
        stf((gp(g, esi) + 0xfc), (float)t74);
        /* 56f2f5 fld dword ptr [eax + 0x2c] */
        const double t75 = (double)ldf((gp(g, eax) + 0x2c));
        /* 56f2f8 fstp dword ptr [esi + 0x100] */
        stf((gp(g, esi) + 0x100), (float)t75);
        /* 56f2fe pop esi */
        const uint32_t t76 = rd32(gp(g, esp));
        esp += 4;
        esi = t76;
        /* 56f2ff add esp, 0xc */
        const uint32_t t77 = (uint32_t)(esp + 0xcu);
        esp = t77;
        /* 56f302 ret  */
        esp += 4;
        goto out;
        L_56f1a7: COVX(0x56f1a7);
        /* 56f1a7 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56f1ac fld dword ptr [eax + 0xc] */
        const double t78 = (double)ldf((gp(g, eax) + 0xc));
        /* 56f1af add esi, 0x6ec */
        const uint32_t t79 = (uint32_t)(esi + 0x6ecu);
        esi = t79;
        /* 56f1b5 fstp dword ptr [esi + 0x2c] */
        stf((gp(g, esi) + 0x2c), (float)t78);
        /* 56f1b8 fld dword ptr [eax + 0x1c] */
        const double t80 = (double)ldf((gp(g, eax) + 0x1c));
        /* 56f1bb fstp dword ptr [esi + 0x30] */
        stf((gp(g, esi) + 0x30), (float)t80);
        /* 56f1be fld dword ptr [eax + 0x2c] */
        const double t81 = (double)ldf((gp(g, eax) + 0x2c));
        /* 56f1c1 fstp dword ptr [esi + 0x34] */
        stf((gp(g, esi) + 0x34), (float)t81);
        /* 56f1c4 mov edi, dword ptr [esi + 0x10] */
        edi = rd32((gp(g, esi) + 0x10));
        /* 56f1c7 mov ecx, edi */
        ecx = edi;
        /* 56f1c9 call 0x42aab0 */
        CALL(sub_42aab0, 0x42aab0u, 0x56f1ceu, 0, 1);
        /* 56f1ce fmul qword ptr [0x9059a8] */
        const double t82 = R(x[0] * ldd(g + (uint32_t)(0x9059a8u)));
        /* 56f1d4 add edi, 0x470 */
        const uint32_t t83 = (uint32_t)(edi + 0x470u);
        edi = t83;
        /* 56f1da mov dword ptr [esi + 0x10], edi */
        wr32((gp(g, esi) + 0x10), edi);
        /* 56f1dd fadd dword ptr [esi + 0x30] */
        const double t84 = R(t82 + (double)ldf((gp(g, esi) + 0x30)));
        /* 56f1e0 xor edx, edx */
        edx = 0u;
        /* 56f1e2 pop edi */
        const uint32_t t85 = rd32(gp(g, esp));
        esp += 4;
        edi = t85;
        /* 56f1e3 mov word ptr [esi + 0x12], dx */
        wr16((gp(g, esi) + 0x12), (edx & 0xFFFFu));
        /* 56f1e7 fstp dword ptr [esi + 0x30] */
        stf((gp(g, esi) + 0x30), (float)t84);
        /* 56f1ea pop esi */
        const uint32_t t86 = rd32(gp(g, esp));
        esp += 4;
        esi = t86;
        /* 56f1eb add esp, 0xc */
        const uint32_t t87 = (uint32_t)(esp + 0xcu);
        esp = t87;
        /* 56f1ee ret  */
        esp += 4;
        goto out;
        L_56f563: COVX(0x56f563);
        /* 56f563 pop edi */
        const uint32_t t88 = rd32(gp(g, esp));
        esp += 4;
        edi = t88;
        goto L_56f564;
        L_56f3f8: COVX(0x56f3f8);
        /* 56f3f8 fld dword ptr [esi + 0x18] */
        const double t89 = (double)ldf((gp(g, esi) + 0x18));
        /* 56f3fb pop edi */
        const uint32_t t90 = rd32(gp(g, esp));
        esp += 4;
        edi = t90;
        /* 56f3fc fadd qword ptr [0x9054b0] */
        const double t91 = R(t89 + ldd(g + (uint32_t)(0x9054b0u)));
        /* 56f402 fstp dword ptr [esi + 0x5c4] */
        stf((gp(g, esi) + 0x5c4), (float)t91);
        /* 56f408 pop esi */
        const uint32_t t92 = rd32(gp(g, esp));
        esp += 4;
        esi = t92;
        /* 56f409 add esp, 0xc */
        const uint32_t t93 = (uint32_t)(esp + 0xcu);
        esp = t93;
        /* 56f40c ret  */
        esp += 4;
        goto out;
        L_56f4c9: COVX(0x56f4c9);
        /* 56f4c9 fld dword ptr [esi + 0x5f4] */
        const double t94 = (double)ldf((gp(g, esi) + 0x5f4));
        /* 56f4cf pop edi */
        const uint32_t t95 = rd32(gp(g, esp));
        esp += 4;
        edi = t95;
        /* 56f4d0 fadd qword ptr [0x904eb0] */
        const double t96 = R(t94 + ldd(g + (uint32_t)(0x904eb0u)));
        /* 56f4d6 fstp dword ptr [esi + 0x5f4] */
        stf((gp(g, esi) + 0x5f4), (float)t96);
        /* 56f4dc pop esi */
        const uint32_t t97 = rd32(gp(g, esp));
        esp += 4;
        esi = t97;
        /* 56f4dd add esp, 0xc */
        const uint32_t t98 = (uint32_t)(esp + 0xcu);
        esp = t98;
        /* 56f4e0 ret  */
        esp += 4;
        goto out;
        L_56f4b4: COVX(0x56f4b4);
        /* 56f4b4 fld dword ptr [esi + 0x18] */
        const double t99 = (double)ldf((gp(g, esi) + 0x18));
        /* 56f4b7 pop edi */
        const uint32_t t100 = rd32(gp(g, esp));
        esp += 4;
        edi = t100;
        /* 56f4b8 fadd qword ptr [0x9054b0] */
        const double t101 = R(t99 + ldd(g + (uint32_t)(0x9054b0u)));
        /* 56f4be fstp dword ptr [esi + 0x5f4] */
        stf((gp(g, esi) + 0x5f4), (float)t101);
        /* 56f4c4 pop esi */
        const uint32_t t102 = rd32(gp(g, esp));
        esp += 4;
        esi = t102;
        /* 56f4c5 add esp, 0xc */
        const uint32_t t103 = (uint32_t)(esp + 0xcu);
        esp = t103;
        /* 56f4c8 ret  */
        esp += 4;
        goto out;
        L_56f551: COVX(0x56f551);
        /* 56f551 fld dword ptr [esi + 0x600] */
        const double t104 = (double)ldf((gp(g, esi) + 0x600));
        /* 56f557 fadd qword ptr [0x904eb0] */
        const double t105 = R(t104 + ldd(g + (uint32_t)(0x904eb0u)));
        /* 56f55d fstp dword ptr [esi + 0x600] */
        stf((gp(g, esi) + 0x600), (float)t105);
        goto L_56f563;
        L_56f53c: COVX(0x56f53c);
        /* 56f53c fld dword ptr [esi + 0x18] */
        const double t106 = (double)ldf((gp(g, esi) + 0x18));
        /* 56f53f pop edi */
        const uint32_t t107 = rd32(gp(g, esp));
        esp += 4;
        edi = t107;
        /* 56f540 fadd qword ptr [0x9054b0] */
        const double t108 = R(t106 + ldd(g + (uint32_t)(0x9054b0u)));
        /* 56f546 fstp dword ptr [esi + 0x600] */
        stf((gp(g, esi) + 0x600), (float)t108);
        /* 56f54c pop esi */
        const uint32_t t109 = rd32(gp(g, esp));
        esp += 4;
        esi = t109;
        /* 56f54d add esp, 0xc */
        const uint32_t t110 = (uint32_t)(esp + 0xcu);
        esp = t110;
        /* 56f550 ret  */
        esp += 4;
        goto out;
        L_56f286: COVX(0x56f286);
        /* 56f286 fld dword ptr [esi + 0x18] */
        const double t111 = (double)ldf((gp(g, esi) + 0x18));
        /* 56f289 fadd qword ptr [0x9054b0] */
        const double t112 = R(t111 + ldd(g + (uint32_t)(0x9054b0u)));
        /* 56f28f fstp dword ptr [edi + 0x5d0] */
        stf((gp(g, edi) + 0x5d0), (float)t112);
        /* 56f295 pop edi */
        const uint32_t t113 = rd32(gp(g, esp));
        esp += 4;
        edi = t113;
        /* 56f296 pop esi */
        const uint32_t t114 = rd32(gp(g, esp));
        esp += 4;
        esi = t114;
        /* 56f297 add esp, 0xc */
        const uint32_t t115 = (uint32_t)(esp + 0xcu);
        esp = t115;
        /* 56f29a ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_56f180_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_56f180(s, g, SELF, 0); }
static void *nat_56f180(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x56F180U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_56f180(s, g, SELF, 1); else body_56f180_pc53(s, g, SELF);
    return memory;
}
GATED_WRAPPER(56f180)
