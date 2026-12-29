/* sa2v_wjfly.c: exact x86c native of 0x630550, the White Jungle firefly / particle-cloud update (its draw is 0x6308D0)
 * (wjfly helper, 2026-10-30, branch wjfly from rc26 4e3d8be; generator tools/wjfly/gen.sh).
 *
 * Why (host objprof /Users/jamal/sa2v-dl2/build/dl/logs/op-4.log, CPUOBJ line 98): on stage 4 (White Jungle, Shadow) the
 * translated 0x630550 is ~61 % of the object pass, one call per tick, ~915 us per call on the host. VERIFIED by
 * disassembly (PERFORMANCE.md 2026-10-30 wjfly entry): task(EDI = [ESP+4]) with data1 = [task+34h], cloud = [task+38h]
 * (points +0, count +4). If the player slot [0x1DEA6C0 + 4 * data1.byte[3]] is empty: 0x46F720 (delete the task) and
 * return. Else 0x5EDFA0 (the camera-target position into a stack vector), delta = old position data1+14h.. - new, the new
 * position stored to data1+14h..; unless data1.byte[0] != 0: |delta| (0x77FC30) compared with [0x904E30]; if smaller,
 * 5 layers (EBX 0..4) of `count` points, 12 bytes each, consecutive (ECX is never reset): per layer the offset
 * (dx, dy - layer * [0x904E98] unless [0x174AFF7], dz); per point q = p + offset (three float stores), |q|^2 (float
 * store) against the radius^2 [0x905940]: inside -> p = q, else p = offset - p (wrap-around). The loop body is unrolled
 * x4 (+ a remainder loop) and makes no guest call; the only guest calls are 0x46F720, 0x5EDFA0 and 0x77FC30 (-> _CIsqrt).
 *
 * What: 0x630550 translated by x86c (tools/x87sem/x86c, unchanged) from the game executable, X86C_FNSTSW_STATE=1, the
 * x87 semantics of sa2v_golemcoll.c (R() = the translated code's PC24 rounding, float stores rounded to float with quiet
 * NaN, FCOM + FNSTSW images). The three callees are guest CALLs through the state. No cache, no skipped work: the same
 * instructions, every guest store, in order. The state the translation leaves beyond that (x87 register slots above
 * TOP, integer flags, ...) is reproduced where the full-state difftest showed the translated code writes it (see
 * WF_TAIL below).
 *
 * Key: run.cfg wj_fly= (host env SA2V_WJ_FLY), default 0 = the translated 0x630550 (linked renamed tsx_630550): one load
 * and a branch per call. 1 = the native. 2 = verify (hardware and host): every call that does not take the delete path
 * runs the native, then (the whole 4 KB state block, the guest stack window, data1+14h..1Fh and the 5 * count points
 * restored) the translated function; the game continues with the translated result; WJFLY line: calls, verified,
 * deletes (translated only), mismatches, field mask, first field + byte, the first differing state offset, overflow
 * (a cloud larger than the save buffer: compared as far as saved). Live A/B (ab_live): wj_fly 0/1. */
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

/* fly_fast (ce60-objwj, run.cfg fly_fast= bit 1, sa2v_flyfast.h): at the head of the unrolled point loop (0x63064E, EDX = groups of 4
 * left, ECX = the point pointer; x[] = dyf, dx, r2, dz) all groups but the last go through the single-precision kernel, then the
 * generated loop runs its last group and the remainder exactly as before (the last point leaves the slots / temporaries / flags). */
#include "sa2v_flyfast.h"
int sa2v_wj_flyfast;
static uint32_t wf_ff_pts, wf_ff_slow;
#define COVX(a) do { if ((a) == 0x63064eu && sa2v_wj_flyfast && p24 && edx >= 2u) { \
        const float ox_ = (float)x[1], oy_ = (float)x[0], oz_ = (float)x[3]; \
        if (!(ff_bad(ox_) | ff_bad(oy_) | ff_bad(oz_))) { const uint32_t k_ = edx - 1u; \
            wf_ff_slow += ff_points(gp(g, ecx), 4u * k_, ox_, oy_, oz_, x[2]); wf_ff_pts += 4u * k_; ecx += 0x30u * k_; edx = 1u; } } } while (0)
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
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase; \
    double sl[8]; X86C_SL_LOAD();
/* the x87 register slots (tools/wjfly/x86c_slots.py, X86C_SLOTS=1): sl[r] = the state slot (top0 + r) & 7. Loaded at entry,
 * stored before each call and reloaded after it, stored at the end: the eight slots are left as the translated code leaves
 * them (the last value written to each; a pop does not clear a slot). */
#define X86C_SL_LOAD() for (unsigned i_ = 0; i_ < 8; i_++) memcpy(&sl[i_], s + N_ST0 + N_STS * ((top0 + i_) & 7u), 8)
#define X86C_SL_STORE() for (unsigned i_ = 0; i_ < 8; i_++) memcpy(s + N_ST0 + N_STS * ((top0 + i_) & 7u), &sl[i_], 8)
#define X86C_SL_CALL0() X86C_SL_STORE()
#define X86C_SL_CALL1() X86C_SL_LOAD()
/* the integer flags as the translated code leaves them (full-state difftest): both rets of 0x630550 follow `add esp, 24h`
 * (0x630575 / 0x6308BF) and nothing after it writes flags; ESP here is after the ret: r = ESP - 4, operands r - 24h, 24h.
 * Bytes of the state's ArithFlags (CF, PF, AF, ZF, SF, OF; DF untouched), N_ZF - 6 .. N_ZF + 6. */
#define WF_FLAGS_ADD24() do { const uint32_t r_ = esp - 4u, a_ = r_ - 0x24u; u8 *f_ = s + N_ZF; \
        f_[-6] = (u8)(r_ < a_); f_[-4] = (u8)!par8(r_ & 0xFFu); f_[-2] = (u8)(((a_ ^ 0x24u ^ r_) >> 4) & 1u); \
        f_[0] = (u8)(r_ == 0); f_[2] = (u8)(r_ >> 31); f_[6] = (u8)((((a_ ^ r_) & (0x24u ^ r_)) >> 31) & 1u); } while (0)
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top_out << 11)); memcpy(s + N_SW, &sw_, 2); } \
    X86C_SL_STORE(); WF_FLAGS_ADD24();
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

int sa2v_wj_fly;   /* run.cfg wj_fly= (main.c) / host env SA2V_WJ_FLY: 1 = native, 2 = verify */
static uint32_t wf_nonfin, wf_calls, wf_ver, wf_del, wf_mism, wf_mfield, wf_first = 0xFFFFFFFFu, wf_first_off, wf_over, wf_soff = 0xFFFFFFFFu;

/* verify (wj_fly=2), per call. Everything 0x630550 can write (VERIFIED by disassembly of it and its callees 0x5EDFA0 (writes
 * [EAX..EAX+0Ch), a stack vector), 0x77FC30 (its own frame) and _CIsqrt (its frame; the error path's CRT globals are
 * written with the same values on both runs)): the state block; the guest stack [ESP - 400h, ESP + 8) (frame 30h, the
 * argument slot [ESP+4] is reused as a temporary); data1 + 14h .. + 20h; the points [cloud] .. + 5 * count * 12. The delete
 * path (0x46F720 frees the task) is not run twice: such a call runs the translated function only (counted as deletes).
 * Compared after both runs: the WHOLE state block byte for byte (registers, CW, status word, TOP, all eight x87 register
 * slots, the x87 status-flag bytes, the integer flags, the FXSAVE area incl. the tag word, ...), the stack window, data1
 * and the points. Field bits (WJFLY fields / first): 0 state block, 1 stack, 2 data1, 3 points. The game continues with
 * the translated result. */
enum { WF_SB = 4096, WF_GLO = 0x400, WF_GW = 0x408, WF_PMAX = 0x60000 };
static u8 *wf_pt0, *wf_ptn;   /* point saves (allocated at the first verify call: 2 * 384 KB, verify runs only) */
/* Cloud pointer guard (perf-20261112; Big Foot dump evidence/user-bigfoot-crash-20261103-manual2: data abort in nh_630550 reading host
 * g + 0x3030307F, i.e. a cloud pointer holding ASCII text). The game reads the points only inside its loop (data1.byte[0] == 0 and
 * |delta| below the limit); the NaN gate and the verify copy read them before those tests, so a task whose cloud record is not (or no
 * longer) a cloud made the native fault where the game itself reads nothing. A cloud record or point block outside the guest window
 * [0x400000, 0x0A000000) now sends the call to the translated function (exact game behaviour), counted in wf_badptr. */
static uint32_t wf_badptr;
static inline int wf_gp_ok(uint32_t p, uint32_t n) { return n <= 0x09C00000u && p >= 0x00400000u && p <= 0x0A000000u - n; }
static inline int wf_cloud_ok(const u8 *g, uint32_t task) {
    const uint32_t cl = rd32(g + task + 0x38u);
    if (!wf_gp_ok(cl, 8u)) return 0;
    const uint32_t pts = rd32(g + cl), cnt = rd32(g + cl + 4u);
    if ((int32_t)cnt <= 0) return 1;
    return cnt <= 0x00100000u && wf_gp_ok(pts, 60u * cnt);
}
static void *wf_verify(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *tsx) {
    static u8 sv[WF_SB], sn[WF_SB], gw0[WF_GW], gwn[WF_GW], d0[0x20], dn[0x20];
    const uint32_t e = rd32(s + N_ESP), task = rd32(g + e + 4u), d1 = rd32(g + task + 0x34u);
    if (!rd32(g + 4u * g[d1 + 3u] + 0x1DEA6C0u)) { wf_del++; return tsx(s, pc, g); }   /* the delete path */
    if (!wf_pt0) { wf_pt0 = malloc(WF_PMAX); wf_ptn = malloc(WF_PMAX); if (!wf_pt0 || !wf_ptn) { wf_over++; return tsx(s, pc, g); } }
    if (!wf_cloud_ok(g, task)) { wf_badptr++; return tsx(s, pc, g); }   /* not a cloud record: nothing to compare, the game's own path */
    const uint32_t cl = rd32(g + task + 0x38u), pts = rd32(g + cl), cnt = rd32(g + cl + 4u);
    /* the points the loop can touch: 5 layers of cnt points when cnt >= 1 (a count < 1 runs no point; the remainder loop
     * starts only when ESI < EDI) */
    uint32_t np = (int32_t)cnt > 0 ? 60u * cnt : 0;
    int over = 0; if (np > WF_PMAX) { np = WF_PMAX; over = 1; }
    const uint32_t lo = e - WF_GLO;
    memcpy(sv, s, WF_SB); memcpy(gw0, g + lo, WF_GW); memcpy(d0, g + d1, 0x20); memcpy(wf_pt0, g + pts, np);
    nat(s, pc, g);
    memcpy(sn, s, WF_SB); memcpy(gwn, g + lo, WF_GW); memcpy(dn, g + d1, 0x20); memcpy(wf_ptn, g + pts, np);
    /* restore the inputs (the windows cannot overlap with live data the other copies hold: equal bytes if aliased) */
    memcpy(g + pts, wf_pt0, np); memcpy(g + d1, d0, 0x20); memcpy(g + lo, gw0, WF_GW); memcpy(s, sv, WF_SB);
    tsx(s, pc, g);
    unsigned bad = 0;
#define WF_BAD(bit, a, b, n) do { if (memcmp((a), (b), (n))) { bad |= 1u << (bit); \
        if (wf_first == 0xFFFFFFFFu) { unsigned k_ = 0; while (k_ < (unsigned)(n) && ((const u8 *)(a))[k_] == ((const u8 *)(b))[k_]) k_++; \
            wf_first = (bit); wf_first_off = k_; } } } while (0)
    if (memcmp(s, sn, WF_SB)) { unsigned k = 0; while (s[k] == sn[k]) k++; if (wf_soff == 0xFFFFFFFFu) wf_soff = k; }
    WF_BAD(0, s, sn, WF_SB);
    WF_BAD(1, g + lo, gwn, WF_GW);
    WF_BAD(2, g + d1, dn, 0x20);
    WF_BAD(3, g + pts, wf_ptn, np);
#undef WF_BAD
    wf_ver++; wf_mfield |= bad; wf_mism += bad != 0; wf_over += over;
#if !defined(__arm__)
    static int shown;
    if (bad && shown++ < 5) {
        printf("WFVERIFY FAIL fields 0x%x eax %08x/%08x", bad, rd32(s + N_EAX), rd32(sn + N_EAX));
        for (unsigned k = 0, m = 0; k < WF_SB && m < 12; k++) if (s[k] != sn[k]) { printf(" s+%u %02x/%02x", k, s[k], sn[k]); m++; }
        printf("\n"); fflush(stdout);
    }
#endif
    return g;
}
void sa2v_wjfly_dump(void (*out)(const char *)) {
    if (!sa2v_wj_fly && !wf_ver) return;
    char b[320];
    snprintf(b, sizeof b, "WJFLY mode %d calls %u nonfinite %u verify %u deletes %u mism %u fields 0x%x first %d+%u stateoff %d overflow %u badptr %u",
             sa2v_wj_fly, (unsigned)wf_calls, (unsigned)wf_nonfin, (unsigned)wf_ver, (unsigned)wf_del, (unsigned)wf_mism, (unsigned)wf_mfield,
             wf_first == 0xFFFFFFFFu ? -1 : (int)wf_first, (unsigned)wf_first_off, wf_soff == 0xFFFFFFFFu ? -1 : (int)wf_soff,
             (unsigned)wf_over, (unsigned)wf_badptr);
    if (sa2v_wj_flyfast) { const size_t l_ = strlen(b); snprintf(b + l_, sizeof b - l_, " fly_fast pts %u slow %u", (unsigned)wf_ff_pts, (unsigned)wf_ff_slow); }
    out(b);
}
#if !defined(__arm__)
static void wf_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void wjfly_env(void) { const char *e = getenv("SA2V_WJ_FLY"); if (e) sa2v_wj_fly = atoi(e); e = getenv("SA2V_FLY_FAST"); if (e) sa2v_wj_flyfast = atoi(e) & 1; }
__attribute__((destructor)) static void wjfly_stats(void) { sa2v_wjfly_dump(wf_out); }
/* the host harness ends with _exit (no destructors): a WJFLY line every 256 dispatcher calls there */
#define WF_COUNT() do { if (++wf_calls % 256u == 0) sa2v_wjfly_dump(wf_out); } while (0)
#else
#define WF_COUNT() (wf_calls++)
#endif

/* NaN gate (difftest 2026-10-30): with two NaN operands an x87 add / subtract returns one of them, and WHICH one the
 * translated code returns depends on how its compiler ordered the commutative operands (the native's choice changed
 * with its own -O level: -O0 41 / -O1 10 / -O3 1 of 3000 PC24 cases), so no C source can match it bit for bit. A NaN
 * operand pair needs a non-finite input: with the old position data1+14h.., the player position [P+14h..], the camera
 * vector (if any) and all 5 * count points finite, every value 0x630550 computes is finite or an infinity of one sign
 * (sums of squares, finite +- infinite; overflow at the float stores), never NaN. So a call with any non-finite input
 * (exponent all ones: NaN or infinity) runs the translated function instead (counted: WJFLY nonfinite). Read only;
 * the delete path (P = 0) has no float work and stays native. Game positions are finite: expected 0. */
static inline uint32_t wf_nf3(const u8 *p) {
    return ((rd32(p) & 0x7F800000u) == 0x7F800000u) | ((rd32(p + 4) & 0x7F800000u) == 0x7F800000u) |
           ((rd32(p + 8) & 0x7F800000u) == 0x7F800000u);
}
static __attribute__((noinline)) int wf_nonfinite(const u8 *s, const u8 *g) {
    const uint32_t task = rd32(g + rd32(s + N_ESP) + 4u), d1 = rd32(g + task + 0x34u), idx = g[d1 + 3u];
    const uint32_t P = rd32(g + 4u * idx + 0x1DEA6C0u);
    if (!P) return 0;
    uint32_t bad = wf_nf3(g + d1 + 0x14u) | wf_nf3(g + P + 0x14u);
    const uint32_t V = rd32(g + 4u * idx + 0x1DD92B0u);
    if (V) bad |= wf_nf3(g + V);
    if (g[d1]) return (int)bad;   /* data1.byte[0] != 0: no point is read */
    if (!wf_cloud_ok(g, task)) { wf_badptr++; return 1; }
    /* Wave 67E: in non-verify release mode (sa2v_wj_fly == 1 && sa2v_fly_fast >= 3), skip the 10,950-float scalar pre-scan;
     * ff_points NEON already guards every point's exponent and routes any non-finite/out-of-range point to ff_slow. */
    if (sa2v_wj_fly == 1 && sa2v_wj_flyfast) return (int)bad;
    const uint32_t cl = rd32(g + task + 0x38u), pts = rd32(g + cl), cnt = rd32(g + cl + 4u);
    if ((int32_t)cnt > 0) {
        const u8 *q = g + pts; uint32_t acc = 0;
        for (uint32_t i = 0, n = 15u * cnt; i < n; i++) acc |= (rd32(q + 4u * i) & 0x7F800000u) == 0x7F800000u;
        bad |= acc;
    }
    return (int)bad;
}

/* ==== generated by tools/wjfly/gen.sh (do not edit below; regenerate) ==== */

/* guest callees reached by CALL (translated, or natives elsewhere) */
gfn sub_46f720, sub_5edfa0, sub_77fc30;

/* guest 0x630550 (x86c) */
static inline __attribute__((always_inline)) void body_630550(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_630550: COVX(0x630550);
        /* 630550 sub esp, 0x24 */
        const uint32_t t0 = (uint32_t)(esp - 0x24u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 630553 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 630554 push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 630555 mov edi, dword ptr [esp + 0x30] */
        edi = rd32((gp(g, esp) + 0x30));
        /* 630559 mov esi, dword ptr [edi + 0x34] */
        esi = rd32((gp(g, edi) + 0x34));
        /* 63055c movzx ecx, byte ptr [esi + 0x3] */
        ecx = (uint32_t)g[(uint32_t)(esi + 0x3u)];
        /* 630560 cmp dword ptr [4*ecx + 0x1dea6c0], 0x0 */
        const uint32_t t4 = rd32(g + (uint32_t)(4*ecx + 0x1dea6c0u));
        const uint32_t t5 = 0x0u;
        /* 630568 jne 0x630579 */
        if (t4 != t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_630579;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_63056a;
        L_630579: COVX(0x630579);
        /* 630579 lea eax, [esp + 0x20] */
        eax = (uint32_t)(esp + 0x20u);
        /* 63057d call 0x5edfa0 */
        X86C_SL_CALL0();
        CALL(sub_5edfa0, 0x5edfa0u, 0x630582u, 0, 0);
        X86C_SL_CALL1();
        /* 630582 fld dword ptr [esi + 0x14] */
        const double t6 = (double)ldf((gp(g, esi) + 0x14));
        sl[7] = t6;
        /* 630585 cmp byte ptr [0x174aff7], 0x0 */
        const uint32_t t7 = (uint32_t)g[(uint32_t)(0x174aff7u)];
        const uint32_t t8 = 0x0u;
        /* 63058c fsub dword ptr [esp + 0x20] */
        const double t9 = R(t6 - (double)ldf((gp(g, esp) + 0x20)));
        sl[7] = t9;
        /* 630590 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t9);
        /* 630594 fld dword ptr [esi + 0x18] */
        const double t10 = (double)ldf((gp(g, esi) + 0x18));
        sl[7] = t10;
        /* 630597 fsub dword ptr [esp + 0x24] */
        const double t11 = R(t10 - (double)ldf((gp(g, esp) + 0x24)));
        sl[7] = t11;
        /* 63059b jne 0x6305a3 */
        if ((uint8_t)t7 != (uint8_t)t8) {
        { const double n0_ = t11; x[0] = n0_; }
        fl_z = (uint8_t)t7 == (uint8_t)t8; fl_s = ((int8_t)(uint8_t)(t7 - t8) < 0);
        goto L_6305a3;
        }
        { const double n0_ = t11; x[0] = n0_; }
        fl_z = (uint8_t)t7 == (uint8_t)t8; fl_s = ((int8_t)(uint8_t)(t7 - t8) < 0);
        goto L_63059d;
        L_63056a: COVX(0x63056a);
        /* 63056a push edi */
        const uint32_t t12 = edi;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 63056b call 0x46f720 */
        X86C_SL_CALL0();
        CALL(sub_46f720, 0x46f720u, 0x630570u, 0, 0);
        X86C_SL_CALL1();
        /* 630570 add esp, 0x4 */
        const uint32_t t13 = (uint32_t)(esp + 0x4u);
        esp = t13;
        /* 630573 pop edi */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        edi = t14;
        /* 630574 pop esi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        esi = t15;
        /* 630575 add esp, 0x24 */
        const uint32_t t16 = (uint32_t)(esp + 0x24u);
        esp = t16;
        /* 630578 ret  */
        esp += 4;
        goto out;
        L_6305a3: COVX(0x6305a3);
        /* 6305a3 mov eax, dword ptr [esp + 0x20] */
        eax = rd32((gp(g, esp) + 0x20));
        /* 6305a7 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 6305ab fld dword ptr [esi + 0x1c] */
        const double t17 = (double)ldf((gp(g, esi) + 0x1c));
        sl[7] = t17;
        /* 6305ae mov ecx, dword ptr [esp + 0x24] */
        ecx = rd32((gp(g, esp) + 0x24));
        /* 6305b2 mov edx, dword ptr [esp + 0x28] */
        edx = rd32((gp(g, esp) + 0x28));
        /* 6305b6 fsub dword ptr [esp + 0x28] */
        const double t18 = R(t17 - (double)ldf((gp(g, esp) + 0x28)));
        sl[7] = t18;
        /* 6305ba mov dword ptr [esi + 0x14], eax */
        wr32((gp(g, esi) + 0x14), eax);
        /* 6305bd mov dword ptr [esi + 0x18], ecx */
        wr32((gp(g, esi) + 0x18), ecx);
        /* 6305c0 mov dword ptr [esi + 0x1c], edx */
        wr32((gp(g, esi) + 0x1c), edx);
        /* 6305c3 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t18);
        /* 6305c7 mov eax, dword ptr [edi + 0x34] */
        eax = rd32((gp(g, edi) + 0x34));
        /* 6305ca cmp byte ptr [eax], 0x0 */
        const uint32_t t19 = (uint32_t)g[(uint32_t)(eax)];
        const uint32_t t20 = 0x0u;
        /* 6305cd jne 0x6308bd */
        if ((uint8_t)t19 != (uint8_t)t20) {
        fl_z = (uint8_t)t19 == (uint8_t)t20; fl_s = ((int8_t)(uint8_t)(t19 - t20) < 0);
        goto L_6308bd;
        }
        fl_z = (uint8_t)t19 == (uint8_t)t20; fl_s = ((int8_t)(uint8_t)(t19 - t20) < 0);
        goto L_6305d3;
        L_63059d: COVX(0x63059d);
        /* 63059d fsub qword ptr [0x904dd8] */
        const double t21 = R(x[0] - ldd(g + (uint32_t)(0x904dd8u)));
        sl[7] = t21;
        { const double n0_ = t21; x[0] = n0_; }
        goto L_6305a3;
        L_6308bd: COVX(0x6308bd);
        /* 6308bd pop edi */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        edi = t22;
        /* 6308be pop esi */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        esi = t23;
        /* 6308bf add esp, 0x24 */
        const uint32_t t24 = (uint32_t)(esp + 0x24u);
        esp = t24;
        /* 6308c2 ret  */
        esp += 4;
        goto out;
        L_6305d3: COVX(0x6305d3);
        /* 6305d3 lea eax, [esp + 0x14] */
        eax = (uint32_t)(esp + 0x14u);
        /* 6305d7 call 0x77fc30 */
        X86C_SL_CALL0();
        CALL(sub_77fc30, 0x77fc30u, 0x6305dcu, 0, 1);
        X86C_SL_CALL1();
        /* 6305dc fcomp qword ptr [0x904e30] */
        const unsigned t25 = cmpcc(x[0], ldd(g + (uint32_t)(0x904e30u)));
        /* 6305e2 fnstsw ax */
        ax_sw = X86C_FNSTSW(t25, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 6305e4 test ah, 0x41 */
        /* 6305e7 je 0x6308bd */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_6308bd;
        }
        goto L_6305ed;
        L_6305ed: COVX(0x6305ed);
        /* 6305ed mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 6305f0 fld dword ptr [esp + 0x1c] */
        const double t26 = (double)ldf((gp(g, esp) + 0x1c));
        sl[7] = t26;
        /* 6305f4 fld dword ptr [esp + 0x18] */
        const double t27 = (double)ldf((gp(g, esp) + 0x18));
        sl[6] = t27;
        /* 6305f8 mov edi, dword ptr [eax + 0x4] */
        edi = rd32((gp(g, eax) + 0x4));
        /* 6305fb fld dword ptr [esp + 0x14] */
        const double t28 = (double)ldf((gp(g, esp) + 0x14));
        sl[5] = t28;
        /* 6305ff mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 630601 fld dword ptr [0x905940] */
        const double t29 = (double)ldf(g + (uint32_t)(0x905940u));
        sl[4] = t29;
        /* 630607 push ebx */
        const uint32_t t30 = ebx;
        esp -= 4; wr32(gp(g, esp), t30);
        /* 630608 xor ebx, ebx */
        ebx = 0u;
        /* 63060a mov dword ptr [esp + 0x34], ebx */
        wr32((gp(g, esp) + 0x34), ebx);
        /* 63060e jmp 0x630616 */
        { const double n0_ = t29; const double n1_ = t28; const double n2_ = t27; const double n3_ = t26; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_630616;
        L_630616: COVX(0x630616);
        /* 630616 cmp byte ptr [0x174aff7], 0x0 */
        const uint32_t t31 = (uint32_t)g[(uint32_t)(0x174aff7u)];
        const uint32_t t32 = 0x0u;
        /* 63061d jne 0x63062b */
        if ((uint8_t)t31 != (uint8_t)t32) {
        fl_z = (uint8_t)t31 == (uint8_t)t32; fl_s = ((int8_t)(uint8_t)(t31 - t32) < 0);
        goto L_63062b;
        }
        fl_z = (uint8_t)t31 == (uint8_t)t32; fl_s = ((int8_t)(uint8_t)(t31 - t32) < 0);
        goto L_63061f;
        L_63062b: COVX(0x63062b);
        /* 63062b fxch st(2) */
        sl[4] = x[2];
        sl[6] = x[0];
        /* 63062d xor esi, esi */
        esi = 0u;
        /* 63062f cmp edi, 0x4 */
        const uint32_t t33 = edi;
        const uint32_t t34 = 0x4u;
        /* 630632 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)x[2]);
        /* 630636 fld dword ptr [esp + 0x34] */
        const double t35 = (double)ldf((gp(g, esp) + 0x34));
        sl[4] = t35;
        /* 63063a jl 0x630826 */
        if ((int32_t)t33 < (int32_t)t34) {
        { const double n0_ = t35; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        fl_z = (uint32_t)t33 == (uint32_t)t34; fl_s = ((int32_t)(uint32_t)(t33 - t34) < 0);
        goto L_630826;
        }
        { const double n0_ = t35; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        fl_z = (uint32_t)t33 == (uint32_t)t34; fl_s = ((int32_t)(uint32_t)(t33 - t34) < 0);
        goto L_630640;
        L_63061f: COVX(0x63061f);
        /* 63061f fild dword ptr [esp + 0x34] */
        const double t36 = (double)(int32_t)rd32((gp(g, esp) + 0x34));
        sl[3] = t36;
        /* 630623 fmul qword ptr [0x904e98] */
        const double t37 = R(t36 * ldd(g + (uint32_t)(0x904e98u)));
        sl[3] = t37;
        /* 630629 fsubp st(3), st */
        const double t38 = R(x[2] - t37);
        sl[6] = t38;
        { const double n2_ = t38; x[2] = n2_; }
        goto L_63062b;
        L_630826: COVX(0x630826);
        /* 630826 cmp esi, edi */
        const uint32_t t39 = esi;
        const uint32_t t40 = edi;
        /* 630828 jge 0x6308a6 */
        if ((int32_t)t39 >= (int32_t)t40) {
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_6308a6;
        }
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_63082a;
        L_630640: COVX(0x630640);
        /* 630640 lea edx, [edi - 0x4] */
        edx = (uint32_t)(edi + 0xfffffffcu);
        /* 630643 shr edx, 0x2 */
        const uint32_t t41 = (uint32_t)(edx >> 2);
        edx = t41;
        /* 630646 inc edx */
        const uint32_t t42 = (uint32_t)(edx + 1u);
        edx = t42;
        /* 630647 lea esi, [4*edx] */
        esi = (uint32_t)(4*edx);
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_63064e;
        L_6308a6: COVX(0x6308a6);
        /* 6308a6 inc ebx */
        const uint32_t t43 = (uint32_t)(ebx + 1u);
        ebx = t43;
        /* 6308a7 fstp st(0) */
        sl[4] = x[0];
        /* 6308a9 cmp ebx, 0x5 */
        const uint32_t t44 = ebx;
        const uint32_t t45 = 0x5u;
        /* 6308ac mov dword ptr [esp + 0x34], ebx */
        wr32((gp(g, esp) + 0x34), ebx);
        /* 6308b0 jl 0x630610 */
        if ((int32_t)t44 < (int32_t)t45) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = (uint32_t)t44 == (uint32_t)t45; fl_s = ((int32_t)(uint32_t)(t44 - t45) < 0);
        goto L_630610;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = (uint32_t)t44 == (uint32_t)t45; fl_s = ((int32_t)(uint32_t)(t44 - t45) < 0);
        goto L_6308b6;
        L_63082a: COVX(0x63082a);
        /* 63082a mov edx, edi */
        edx = edi;
        /* 63082c sub edx, esi */
        const uint32_t t46 = (uint32_t)(edx - esi);
        const uint32_t t47 = edx;
        edx = t46;
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_63082e;
        L_63064e: COVX(0x63064e);
        /* 63064e fld st(1) */
        sl[3] = x[1];
        /* 630650 fadd dword ptr [ecx] */
        const double t48 = R(x[1] + (double)ldf(gp(g, ecx)));
        sl[3] = t48;
        /* 630652 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t48);
        /* 630656 fld dword ptr [ecx + 0x4] */
        const double t49 = (double)ldf((gp(g, ecx) + 0x4));
        sl[3] = t49;
        /* 630659 fadd st, st(1) */
        const double t50 = R(t49 + x[0]);
        sl[3] = t50;
        /* 63065b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t50);
        /* 63065f fld dword ptr [ecx + 0x8] */
        const double t51 = (double)ldf((gp(g, ecx) + 0x8));
        sl[3] = t51;
        /* 630662 fadd st, st(4) */
        const double t52 = R(t51 + x[3]);
        sl[3] = t52;
        /* 630664 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t52);
        /* 630668 fld dword ptr [esp + 0xc] */
        const double t53 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t53;
        /* 63066c fld dword ptr [esp + 0x34] */
        const double t54 = (double)ldf((gp(g, esp) + 0x34));
        sl[2] = t54;
        /* 630670 fld dword ptr [esp + 0x10] */
        const double t55 = (double)ldf((gp(g, esp) + 0x10));
        sl[1] = t55;
        /* 630674 fld st(1) */
        sl[0] = t54;
        /* 630676 fmulp st(2), st */
        const double t56 = R(t54 * t54);
        sl[2] = t56;
        /* 630678 fld st(2) */
        sl[0] = t53;
        /* 63067a fmulp st(3), st */
        const double t57 = R(t53 * t53);
        sl[3] = t57;
        /* 63067c fxch st(1) */
        sl[1] = t56;
        sl[2] = t55;
        /* 63067e faddp st(2), st */
        const double t58 = R(t57 + t56);
        sl[3] = t58;
        /* 630680 fmul st(0), st */
        const double t59 = R(t55 * t55);
        sl[2] = t59;
        /* 630682 faddp st(1), st */
        const double t60 = R(t58 + t59);
        sl[3] = t60;
        /* 630684 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t60);
        /* 630688 fld dword ptr [esp + 0x14] */
        const double t61 = (double)ldf((gp(g, esp) + 0x14));
        sl[3] = t61;
        /* 63068c fcomp st(3) */
        const unsigned t62 = cmpcc(t61, x[2]);
        /* 63068e fnstsw ax */
        ax_sw = X86C_FNSTSW(t62, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 630690 test ah, 0x41 */
        /* 630693 jne 0x6306aa */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_6306aa;
        }
        goto L_630695;
        L_630610: COVX(0x630610);
        /* 630610 fld dword ptr [esp + 0x1c] */
        const double t63 = (double)ldf((gp(g, esp) + 0x1c));
        sl[4] = t63;
        /* 630614 fxch st(2) */
        sl[4] = x[1];
        sl[6] = t63;
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = t63; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_630616;
        L_6308b6: COVX(0x6308b6);
        /* 6308b6 fstp st(2) */
        sl[7] = x[0];
        /* 6308b8 pop ebx */
        const uint32_t t64 = rd32(gp(g, esp));
        esp += 4;
        ebx = t64;
        /* 6308b9 fstp st(1) */
        sl[7] = x[1];
        /* 6308bb fstp st(0) */
        sl[7] = x[1];
        goto L_6308bd;
        L_63082e: COVX(0x63082e);
        /* 63082e fld st(1) */
        sl[3] = x[1];
        /* 630830 fadd dword ptr [ecx] */
        const double t65 = R(x[1] + (double)ldf(gp(g, ecx)));
        sl[3] = t65;
        /* 630832 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t65);
        /* 630836 fld dword ptr [ecx + 0x4] */
        const double t66 = (double)ldf((gp(g, ecx) + 0x4));
        sl[3] = t66;
        /* 630839 fadd st, st(1) */
        const double t67 = R(t66 + x[0]);
        sl[3] = t67;
        /* 63083b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t67);
        /* 63083f fld dword ptr [ecx + 0x8] */
        const double t68 = (double)ldf((gp(g, ecx) + 0x8));
        sl[3] = t68;
        /* 630842 fadd st, st(4) */
        const double t69 = R(t68 + x[3]);
        sl[3] = t69;
        /* 630844 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t69);
        /* 630848 fld dword ptr [esp + 0xc] */
        const double t70 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t70;
        /* 63084c fld dword ptr [esp + 0x34] */
        const double t71 = (double)ldf((gp(g, esp) + 0x34));
        sl[2] = t71;
        /* 630850 fld dword ptr [esp + 0x10] */
        const double t72 = (double)ldf((gp(g, esp) + 0x10));
        sl[1] = t72;
        /* 630854 fld st(1) */
        sl[0] = t71;
        /* 630856 fmulp st(2), st */
        const double t73 = R(t71 * t71);
        sl[2] = t73;
        /* 630858 fld st(2) */
        sl[0] = t70;
        /* 63085a fmulp st(3), st */
        const double t74 = R(t70 * t70);
        sl[3] = t74;
        /* 63085c fxch st(1) */
        sl[1] = t73;
        sl[2] = t72;
        /* 63085e faddp st(2), st */
        const double t75 = R(t74 + t73);
        sl[3] = t75;
        /* 630860 fmul st(0), st */
        const double t76 = R(t72 * t72);
        sl[2] = t76;
        /* 630862 faddp st(1), st */
        const double t77 = R(t75 + t76);
        sl[3] = t77;
        /* 630864 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t77);
        /* 630868 fld dword ptr [esp + 0x14] */
        const double t78 = (double)ldf((gp(g, esp) + 0x14));
        sl[3] = t78;
        /* 63086c fcomp st(3) */
        const unsigned t79 = cmpcc(t78, x[2]);
        /* 63086e fnstsw ax */
        ax_sw = X86C_FNSTSW(t79, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 630870 test ah, 0x41 */
        /* 630873 jne 0x63088a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_63088a;
        }
        goto L_630875;
        L_6306aa: COVX(0x6306aa);
        /* 6306aa fld dword ptr [esp + 0x34] */
        const double t80 = (double)ldf((gp(g, esp) + 0x34));
        sl[3] = t80;
        /* 6306ae fstp dword ptr [ecx] */
        stf(gp(g, ecx), (float)t80);
        /* 6306b0 fld dword ptr [esp + 0xc] */
        const double t81 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t81;
        /* 6306b4 fstp dword ptr [ecx + 0x4] */
        stf((gp(g, ecx) + 0x4), (float)t81);
        /* 6306b7 fld dword ptr [esp + 0x10] */
        const double t82 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t82;
        { const double n0_ = t82; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_6306bb;
        L_630695: COVX(0x630695);
        /* 630695 fld st(1) */
        sl[3] = x[1];
        /* 630697 fsub dword ptr [ecx] */
        const double t83 = R(x[1] - (double)ldf(gp(g, ecx)));
        sl[3] = t83;
        /* 630699 fstp dword ptr [ecx] */
        stf(gp(g, ecx), (float)t83);
        /* 63069b fld st(0) */
        sl[3] = x[0];
        /* 63069d fsub dword ptr [ecx + 0x4] */
        const double t84 = R(x[0] - (double)ldf((gp(g, ecx) + 0x4)));
        sl[3] = t84;
        /* 6306a0 fstp dword ptr [ecx + 0x4] */
        stf((gp(g, ecx) + 0x4), (float)t84);
        /* 6306a3 fld st(3) */
        sl[3] = x[3];
        /* 6306a5 fsub dword ptr [ecx + 0x8] */
        const double t85 = R(x[3] - (double)ldf((gp(g, ecx) + 0x8)));
        sl[3] = t85;
        /* 6306a8 jmp 0x6306bb */
        { const double n0_ = t85; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_6306bb;
        L_63088a: COVX(0x63088a);
        /* 63088a fld dword ptr [esp + 0x34] */
        const double t86 = (double)ldf((gp(g, esp) + 0x34));
        sl[3] = t86;
        /* 63088e fstp dword ptr [ecx] */
        stf(gp(g, ecx), (float)t86);
        /* 630890 fld dword ptr [esp + 0xc] */
        const double t87 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t87;
        /* 630894 fstp dword ptr [ecx + 0x4] */
        stf((gp(g, ecx) + 0x4), (float)t87);
        /* 630897 fld dword ptr [esp + 0x10] */
        const double t88 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t88;
        { const double n0_ = t88; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_63089b;
        L_630875: COVX(0x630875);
        /* 630875 fld st(1) */
        sl[3] = x[1];
        /* 630877 fsub dword ptr [ecx] */
        const double t89 = R(x[1] - (double)ldf(gp(g, ecx)));
        sl[3] = t89;
        /* 630879 fstp dword ptr [ecx] */
        stf(gp(g, ecx), (float)t89);
        /* 63087b fld st(0) */
        sl[3] = x[0];
        /* 63087d fsub dword ptr [ecx + 0x4] */
        const double t90 = R(x[0] - (double)ldf((gp(g, ecx) + 0x4)));
        sl[3] = t90;
        /* 630880 fstp dword ptr [ecx + 0x4] */
        stf((gp(g, ecx) + 0x4), (float)t90);
        /* 630883 fld st(3) */
        sl[3] = x[3];
        /* 630885 fsub dword ptr [ecx + 0x8] */
        const double t91 = R(x[3] - (double)ldf((gp(g, ecx) + 0x8)));
        sl[3] = t91;
        /* 630888 jmp 0x63089b */
        { const double n0_ = t91; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_63089b;
        L_6306bb: COVX(0x6306bb);
        /* 6306bb fstp dword ptr [ecx + 0x8] */
        stf((gp(g, ecx) + 0x8), (float)x[0]);
        /* 6306be fld dword ptr [ecx + 0xc] */
        const double t92 = (double)ldf((gp(g, ecx) + 0xc));
        sl[3] = t92;
        /* 6306c1 fadd st, st(2) */
        const double t93 = R(t92 + x[2]);
        sl[3] = t93;
        /* 6306c3 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t93);
        /* 6306c7 fld dword ptr [ecx + 0x10] */
        const double t94 = (double)ldf((gp(g, ecx) + 0x10));
        sl[3] = t94;
        /* 6306ca fadd st, st(1) */
        const double t95 = R(t94 + x[1]);
        sl[3] = t95;
        /* 6306cc fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t95);
        /* 6306d0 fld dword ptr [ecx + 0x14] */
        const double t96 = (double)ldf((gp(g, ecx) + 0x14));
        sl[3] = t96;
        /* 6306d3 fadd st, st(4) */
        const double t97 = R(t96 + x[4]);
        sl[3] = t97;
        /* 6306d5 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t97);
        /* 6306d9 fld dword ptr [esp + 0xc] */
        const double t98 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t98;
        /* 6306dd fld dword ptr [esp + 0x34] */
        const double t99 = (double)ldf((gp(g, esp) + 0x34));
        sl[2] = t99;
        /* 6306e1 fld dword ptr [esp + 0x10] */
        const double t100 = (double)ldf((gp(g, esp) + 0x10));
        sl[1] = t100;
        /* 6306e5 fld st(1) */
        sl[0] = t99;
        /* 6306e7 fmulp st(2), st */
        const double t101 = R(t99 * t99);
        sl[2] = t101;
        /* 6306e9 fld st(2) */
        sl[0] = t98;
        /* 6306eb fmulp st(3), st */
        const double t102 = R(t98 * t98);
        sl[3] = t102;
        /* 6306ed fxch st(1) */
        sl[1] = t101;
        sl[2] = t100;
        /* 6306ef faddp st(2), st */
        const double t103 = R(t102 + t101);
        sl[3] = t103;
        /* 6306f1 fmul st(0), st */
        const double t104 = R(t100 * t100);
        sl[2] = t104;
        /* 6306f3 faddp st(1), st */
        const double t105 = R(t103 + t104);
        sl[3] = t105;
        /* 6306f5 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t105);
        /* 6306f9 fld dword ptr [esp + 0x14] */
        const double t106 = (double)ldf((gp(g, esp) + 0x14));
        sl[3] = t106;
        /* 6306fd fcomp st(3) */
        const unsigned t107 = cmpcc(t106, x[3]);
        /* 6306ff fnstsw ax */
        ax_sw = X86C_FNSTSW(t107, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 630701 test ah, 0x41 */
        /* 630704 jne 0x63071d */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_63071d;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_630706;
        L_63089b: COVX(0x63089b);
        /* 63089b fstp dword ptr [ecx + 0x8] */
        stf((gp(g, ecx) + 0x8), (float)x[0]);
        /* 63089e add ecx, 0xc */
        const uint32_t t108 = (uint32_t)(ecx + 0xcu);
        ecx = t108;
        /* 6308a1 sub edx, 0x1 */
        const uint32_t t109 = (uint32_t)(edx - 0x1u);
        const uint32_t t110 = edx;
        edx = t109;
        /* 6308a4 jne 0x63082e */
        if (t109 != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
        goto L_63082e;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
        goto L_6308a6;
        L_63071d: COVX(0x63071d);
        /* 63071d fld dword ptr [esp + 0x34] */
        const double t111 = (double)ldf((gp(g, esp) + 0x34));
        sl[3] = t111;
        /* 630721 fstp dword ptr [ecx + 0xc] */
        stf((gp(g, ecx) + 0xc), (float)t111);
        /* 630724 fld dword ptr [esp + 0xc] */
        const double t112 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t112;
        /* 630728 fstp dword ptr [ecx + 0x10] */
        stf((gp(g, ecx) + 0x10), (float)t112);
        /* 63072b fld dword ptr [esp + 0x10] */
        const double t113 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t113;
        { const double n0_ = t113; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_63072f;
        L_630706: COVX(0x630706);
        /* 630706 fld st(1) */
        sl[3] = x[1];
        /* 630708 fsub dword ptr [ecx + 0xc] */
        const double t114 = R(x[1] - (double)ldf((gp(g, ecx) + 0xc)));
        sl[3] = t114;
        /* 63070b fstp dword ptr [ecx + 0xc] */
        stf((gp(g, ecx) + 0xc), (float)t114);
        /* 63070e fld st(0) */
        sl[3] = x[0];
        /* 630710 fsub dword ptr [ecx + 0x10] */
        const double t115 = R(x[0] - (double)ldf((gp(g, ecx) + 0x10)));
        sl[3] = t115;
        /* 630713 fstp dword ptr [ecx + 0x10] */
        stf((gp(g, ecx) + 0x10), (float)t115);
        /* 630716 fld st(3) */
        sl[3] = x[3];
        /* 630718 fsub dword ptr [ecx + 0x14] */
        const double t116 = R(x[3] - (double)ldf((gp(g, ecx) + 0x14)));
        sl[3] = t116;
        /* 63071b jmp 0x63072f */
        { const double n0_ = t116; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_63072f;
        L_63072f: COVX(0x63072f);
        /* 63072f fstp dword ptr [ecx + 0x14] */
        stf((gp(g, ecx) + 0x14), (float)x[0]);
        /* 630732 fld dword ptr [ecx + 0x18] */
        const double t117 = (double)ldf((gp(g, ecx) + 0x18));
        sl[3] = t117;
        /* 630735 fadd st, st(2) */
        const double t118 = R(t117 + x[2]);
        sl[3] = t118;
        /* 630737 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t118);
        /* 63073b fld st(0) */
        sl[3] = x[1];
        /* 63073d fadd dword ptr [ecx + 0x1c] */
        const double t119 = R(x[1] + (double)ldf((gp(g, ecx) + 0x1c)));
        sl[3] = t119;
        /* 630740 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t119);
        /* 630744 fld dword ptr [ecx + 0x20] */
        const double t120 = (double)ldf((gp(g, ecx) + 0x20));
        sl[3] = t120;
        /* 630747 fadd st, st(4) */
        const double t121 = R(t120 + x[4]);
        sl[3] = t121;
        /* 630749 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t121);
        /* 63074d fld dword ptr [esp + 0xc] */
        const double t122 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t122;
        /* 630751 fld dword ptr [esp + 0x34] */
        const double t123 = (double)ldf((gp(g, esp) + 0x34));
        sl[2] = t123;
        /* 630755 fld dword ptr [esp + 0x10] */
        const double t124 = (double)ldf((gp(g, esp) + 0x10));
        sl[1] = t124;
        /* 630759 fld st(1) */
        sl[0] = t123;
        /* 63075b fmulp st(2), st */
        const double t125 = R(t123 * t123);
        sl[2] = t125;
        /* 63075d fld st(2) */
        sl[0] = t122;
        /* 63075f fmulp st(3), st */
        const double t126 = R(t122 * t122);
        sl[3] = t126;
        /* 630761 fxch st(1) */
        sl[1] = t125;
        sl[2] = t124;
        /* 630763 faddp st(2), st */
        const double t127 = R(t126 + t125);
        sl[3] = t127;
        /* 630765 fmul st(0), st */
        const double t128 = R(t124 * t124);
        sl[2] = t128;
        /* 630767 faddp st(1), st */
        const double t129 = R(t127 + t128);
        sl[3] = t129;
        /* 630769 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t129);
        /* 63076d fld dword ptr [esp + 0x14] */
        const double t130 = (double)ldf((gp(g, esp) + 0x14));
        sl[3] = t130;
        /* 630771 fcomp st(3) */
        const unsigned t131 = cmpcc(t130, x[3]);
        /* 630773 fnstsw ax */
        ax_sw = X86C_FNSTSW(t131, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 630775 test ah, 0x41 */
        /* 630778 jne 0x630791 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_630791;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_63077a;
        L_630791: COVX(0x630791);
        /* 630791 fld dword ptr [esp + 0x34] */
        const double t132 = (double)ldf((gp(g, esp) + 0x34));
        sl[3] = t132;
        /* 630795 fstp dword ptr [ecx + 0x18] */
        stf((gp(g, ecx) + 0x18), (float)t132);
        /* 630798 fld dword ptr [esp + 0xc] */
        const double t133 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t133;
        /* 63079c fstp dword ptr [ecx + 0x1c] */
        stf((gp(g, ecx) + 0x1c), (float)t133);
        /* 63079f fld dword ptr [esp + 0x10] */
        const double t134 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t134;
        { const double n0_ = t134; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_6307a3;
        L_63077a: COVX(0x63077a);
        /* 63077a fld st(1) */
        sl[3] = x[1];
        /* 63077c fsub dword ptr [ecx + 0x18] */
        const double t135 = R(x[1] - (double)ldf((gp(g, ecx) + 0x18)));
        sl[3] = t135;
        /* 63077f fstp dword ptr [ecx + 0x18] */
        stf((gp(g, ecx) + 0x18), (float)t135);
        /* 630782 fld st(0) */
        sl[3] = x[0];
        /* 630784 fsub dword ptr [ecx + 0x1c] */
        const double t136 = R(x[0] - (double)ldf((gp(g, ecx) + 0x1c)));
        sl[3] = t136;
        /* 630787 fstp dword ptr [ecx + 0x1c] */
        stf((gp(g, ecx) + 0x1c), (float)t136);
        /* 63078a fld st(3) */
        sl[3] = x[3];
        /* 63078c fsub dword ptr [ecx + 0x20] */
        const double t137 = R(x[3] - (double)ldf((gp(g, ecx) + 0x20)));
        sl[3] = t137;
        /* 63078f jmp 0x6307a3 */
        { const double n0_ = t137; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_6307a3;
        L_6307a3: COVX(0x6307a3);
        /* 6307a3 fstp dword ptr [ecx + 0x20] */
        stf((gp(g, ecx) + 0x20), (float)x[0]);
        /* 6307a6 fld dword ptr [ecx + 0x24] */
        const double t138 = (double)ldf((gp(g, ecx) + 0x24));
        sl[3] = t138;
        /* 6307a9 fadd st, st(2) */
        const double t139 = R(t138 + x[2]);
        sl[3] = t139;
        /* 6307ab fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t139);
        /* 6307af fld dword ptr [ecx + 0x28] */
        const double t140 = (double)ldf((gp(g, ecx) + 0x28));
        sl[3] = t140;
        /* 6307b2 fadd st, st(1) */
        const double t141 = R(t140 + x[1]);
        sl[3] = t141;
        /* 6307b4 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t141);
        /* 6307b8 fld dword ptr [ecx + 0x2c] */
        const double t142 = (double)ldf((gp(g, ecx) + 0x2c));
        sl[3] = t142;
        /* 6307bb fadd st, st(4) */
        const double t143 = R(t142 + x[4]);
        sl[3] = t143;
        /* 6307bd fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t143);
        /* 6307c1 fld dword ptr [esp + 0xc] */
        const double t144 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t144;
        /* 6307c5 fld dword ptr [esp + 0x34] */
        const double t145 = (double)ldf((gp(g, esp) + 0x34));
        sl[2] = t145;
        /* 6307c9 fld dword ptr [esp + 0x10] */
        const double t146 = (double)ldf((gp(g, esp) + 0x10));
        sl[1] = t146;
        /* 6307cd fld st(1) */
        sl[0] = t145;
        /* 6307cf fmulp st(2), st */
        const double t147 = R(t145 * t145);
        sl[2] = t147;
        /* 6307d1 fld st(2) */
        sl[0] = t144;
        /* 6307d3 fmulp st(3), st */
        const double t148 = R(t144 * t144);
        sl[3] = t148;
        /* 6307d5 fxch st(1) */
        sl[1] = t147;
        sl[2] = t146;
        /* 6307d7 faddp st(2), st */
        const double t149 = R(t148 + t147);
        sl[3] = t149;
        /* 6307d9 fmul st(0), st */
        const double t150 = R(t146 * t146);
        sl[2] = t150;
        /* 6307db faddp st(1), st */
        const double t151 = R(t149 + t150);
        sl[3] = t151;
        /* 6307dd fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t151);
        /* 6307e1 fld dword ptr [esp + 0x14] */
        const double t152 = (double)ldf((gp(g, esp) + 0x14));
        sl[3] = t152;
        /* 6307e5 fcomp st(3) */
        const unsigned t153 = cmpcc(t152, x[3]);
        /* 6307e7 fnstsw ax */
        ax_sw = X86C_FNSTSW(t153, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 6307e9 test ah, 0x41 */
        /* 6307ec jne 0x630805 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_630805;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_6307ee;
        L_630805: COVX(0x630805);
        /* 630805 fld dword ptr [esp + 0x34] */
        const double t154 = (double)ldf((gp(g, esp) + 0x34));
        sl[3] = t154;
        /* 630809 fstp dword ptr [ecx + 0x24] */
        stf((gp(g, ecx) + 0x24), (float)t154);
        /* 63080c fld dword ptr [esp + 0xc] */
        const double t155 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t155;
        /* 630810 fstp dword ptr [ecx + 0x28] */
        stf((gp(g, ecx) + 0x28), (float)t155);
        /* 630813 fld dword ptr [esp + 0x10] */
        const double t156 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t156;
        { const double n0_ = t156; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_630817;
        L_6307ee: COVX(0x6307ee);
        /* 6307ee fld st(1) */
        sl[3] = x[1];
        /* 6307f0 fsub dword ptr [ecx + 0x24] */
        const double t157 = R(x[1] - (double)ldf((gp(g, ecx) + 0x24)));
        sl[3] = t157;
        /* 6307f3 fstp dword ptr [ecx + 0x24] */
        stf((gp(g, ecx) + 0x24), (float)t157);
        /* 6307f6 fld st(0) */
        sl[3] = x[0];
        /* 6307f8 fsub dword ptr [ecx + 0x28] */
        const double t158 = R(x[0] - (double)ldf((gp(g, ecx) + 0x28)));
        sl[3] = t158;
        /* 6307fb fstp dword ptr [ecx + 0x28] */
        stf((gp(g, ecx) + 0x28), (float)t158);
        /* 6307fe fld st(3) */
        sl[3] = x[3];
        /* 630800 fsub dword ptr [ecx + 0x2c] */
        const double t159 = R(x[3] - (double)ldf((gp(g, ecx) + 0x2c)));
        sl[3] = t159;
        /* 630803 jmp 0x630817 */
        { const double n0_ = t159; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_630817;
        L_630817: COVX(0x630817);
        /* 630817 fstp dword ptr [ecx + 0x2c] */
        stf((gp(g, ecx) + 0x2c), (float)x[0]);
        /* 63081a add ecx, 0x30 */
        const uint32_t t160 = (uint32_t)(ecx + 0x30u);
        ecx = t160;
        /* 63081d sub edx, 0x1 */
        const uint32_t t161 = (uint32_t)(edx - 0x1u);
        const uint32_t t162 = edx;
        edx = t161;
        /* 630820 jne 0x63064e */
        if (t161 != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t161 == 0; fl_s = ((int32_t)t161 < 0);
        goto L_63064e;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t161 == 0; fl_s = ((int32_t)t161 < 0);
        goto L_630826;
    
out:
    X86C_EPILOGUE
}
gfn tsx_630550;   /* the translated function (renamed) */
/* precision control: PC24 and PC53 run the native (the translated code computes in host doubles there, rounded to 24 bits
 * at PC24: what R() reproduces); any other PC (PC64 0x300, reserved 0x100: never on the game thread, which runs PC24)
 * runs the translated function, as does a call with a non-finite input (wf_nonfinite); the PC64 path takes the x87 NaN-operand rules of its 80-bit helpers (difftest: 5 of
 * 2000 PC64 cases differed in a NaN payload otherwise) */
static __attribute__((noinline)) void *nh_630550(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x630550U;
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    if (wf_nonfinite(s, g)) { wf_nonfin++; return tsx_630550(state, pc, memory); }   /* (the NaN gate above) */
    if ((cw & 0x300u) == 0) { MARK(SELF); body_630550(s, g, SELF, 1); return memory; }
    if ((cw & 0x300u) == 0x200u) { MARK(SELF); body_630550(s, g, SELF, 0); return memory; }
    return tsx_630550(state, pc, memory);
}
void *sub_630550(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_wj_fly;
    if (!m_) return tsx_630550(state, pc, memory);   /* key off: one load, a test, a tail branch */
    WF_COUNT();
    if (m_ & 2) return wf_verify((u8 *)state, pc, (u8 *)memory, nh_630550, tsx_630550);
    return nh_630550(state, pc, memory);
}

