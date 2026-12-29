/* sa2v_partnat.c: exact natives of the sprite-particle task 0x491BE0 (helper particle-native, branch particle-native,
 * 2026-10-30; L1b of the worst-stage plan, PERFORMANCE.md 07:50).
 *
 * Why (host profile build/partnat/prof7.report, Aquatic Mine stage 7 Knuckles standing, HOST-MEASURED main-thread shares;
 * Vita census reports/census/6e53d5c6-20261030-192_168_0_11.csv: 84.1 ms/frame, display 56.4 ms, objects 19.2 ms):
 *   draw  0x491BF0 (-> 0x492390, the group / particle walk): 22.2 % of the main thread; 90 % of it in the per-particle
 *         setup 0x491160 (identity matrix 0x41FDE0 -> 0x424350, texture / blend 0x4293B0 or 0x429170 -> 0x4292E0, then
 *         the tail jump 0x41B1F0): translated 30 % of the walk, FE natives 28 %, COM/D3D9 24 %, import glue 18 %;
 *         the x87 quad builder 0x4911E0 is 2.7 % of the walk.
 *   main  0x491BE0 (-> 0x492190, the group walk running each group's update callback): 8.2 % of the main thread, 93 % of
 *         it in ONE translated callback, 0x6C9F90 (38 instructions, 87.6 % self: the lifted call protocol per particle).
 * Translated code in the task (ESTIMATE from these shares x the Vita census ms): ~6 ms in the draw walk, ~6-8 ms in the
 * main; the FE / import side of the per-particle setup is the larger half of the draw and is not touched here (L1a and
 * a state-dedupe lever belong to the FE side).
 *
 * What runs natively (x86c bodies, tools/partnat/gen.sh, the translator tools/x87sem/x86c/x86c.py with three additions:
 * NOT / CWDE / FISTP m64 and X86C_TAIL tail jumps):
 *   sub_491be0  the task main: the thunk 0x491BE0 (jmp 0x492190) and 0x492190. Each group's callback is an indirect call
 *               (CALLI through the runtime dispatcher, as the translated code); when the target is 0x6C9F90 its x86c body
 *               is inlined at the call site (return address pushed, same frame writes, FNSTCW / FLDCW / FISTP m64 and the
 *               two _ftol calls as the guest), so the hot callback runs without the lifted call protocol.
 *   sub_491bf0  the draw: the thunk 0x491BF0 (jmp 0x492390) and 0x492390: the walk with its guest calls (0x420510,
 *               0x42A870, _ftol, 0x491E70, 0x491160, 0x4911E0) unchanged.
 *   sub_491160  the per-particle setup: guest calls (memset 0x7ACDE0, 0x41FDE0, 0x424350, 0x4293B0 / 0x429170 / 0x4292E0)
 *               unchanged, the tail jump to 0x41B1F0 as TAILJMP.
 *   sub_4911e0  the quad builder: the matrix leaves 0x426CC0 (x5), 0x427470, 0x427680 through sa2v_leafdirect.h's direct
 *               functions (proven bit-identical to the translated leaves incl. their frame writes by leaf_direct_diff.sh),
 *               memset 0x7ACDE0 as a guest call, the tail jump to 0x41C070 (the DrawPrimitiveUP) as TAILJMP.
 * Every device call still goes through the same guest FE entry points (0x41FDE0 / 0x424350 / 0x4293B0 / ... / 0x41B1F0 /
 * 0x41C070), in the same order, so the FE-side draw merging (L1a) stacks on top.
 *
 * Key: run.cfg particle_nat= (host env SA2V_PARTICLE_NAT), default 0 = the translated functions, unchanged.
 * Sub-key: run.cfg part_ftol= (host env SA2V_PART_FTOL), default 0, read once per task-main call (so a live A/B switch is
 *   safe at any frame boundary): 1 = the inlined callback's two _ftol calls (0x6CA03A, 0x6CA05A -> 0x8287C0) are done in place by
 *   PN_FTOL (below) instead of through the CALL protocol (x87 hand-over to the state block, the native sub_8287c0, reload).
 *   Only particle_nat 1 / 2 use it; mode 2 verifies it (the translated callback calls the real _ftol). Exact by construction;
 *   proof: tools/partnat/ftol_diff.sh (the callback vs the lifted 0x6C9F90 + lifted 0x8287C0) and particle_nat=2 part_ftol=1.
 *   1  the four natives.
 *   2  verify: the natives run, and the two pure pieces are compared with the translated code on EVERY call:
 *      - the inlined callback: the state, the particle (40h bytes), the group (40h) and the stack window are snapshotted,
 *        the native inline body runs, its results are recorded, everything is restored and the translated 0x6C9F90 runs
 *        through the dispatcher (its result is kept); registers, CW/SW, windows compared;
 *      - the quad builder: state + windows (stack [ESP-100h, ESP+8), the quad [vb + [1933F0Ch], +A8h), the write-pointer
 *        words [1933EF8h, +20h), the matrix stack [[1A557FCh]-30h, +90h) and its pointer) snapshotted; the native runs with
 *        its tail call captured by the sub_41c070 wrapper (registers, SW, the windows; no device call), everything is
 *        restored, the translated 0x4911E0 runs with its tail captured and FORWARDED (the real draw, result kept); captures
 *        compared. The early-out path (no draw) is compared at the return instead.
 *      The walk and the setup natives are mechanical x86c bodies whose work is guest calls with FE side effects: they are
 *      not double-run; their proof is the host stream comparison (backend resolved-state hash per draw, FE hash, render-
 *      state memhash: tools/partnat/verify.sh) of a mode-2 (and mode-1) run against mode 0, which also catches a walk
 *      or setup error (mutant 3 below). PARTNAT line at stop (the dump below). 0/1 switch at any frame boundary (identical
 *      state either way): live A/B "particle_nat".
 * Host mutation checks (SA2V_PART_MUT, host only): 1 = the inlined callback's [esi+10h] result flipped (mode 2 must count it),
 * 2 = the first quad vertex flipped before the tail (mode 2 must count it), 3 = the walk's 0x400 blend flag flipped
 * (only the stream comparison can see it).
 * Not reproduced (dead after the return, as in the other x86c natives): FOP/FIP, the tag word, the integer flags and the
 * translated code's preemption checks at loop back edges. */
#include <stdint.h>
#include "sa2v_relax.h"
#include "sa2v_perdraw.h"   /* run.cfg perdraw= (SA2V_PD_CALL) */
#include <stdio.h>
#include <stdlib.h>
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
#  define N_FSB (VITA_DSBASE - 16)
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
static inline __attribute__((always_inline)) u8 *gp(u8 *g, uint32_t r) { return g + r; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline void wr64(u8 *p, uint64_t v) { memcpy(p, &v, 8); }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) {   /* as the x87 stores it: a NaN comes out quiet */
    uint32_t u; memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(p, u);
}
static inline double ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }
static inline void std_(u8 *p, double v) { memcpy(p, &v, 8); }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }
static inline int par8(uint32_t v) { v ^= v >> 4; return (int)((0x6996u >> (v & 0xFu)) & 1u); }
static inline unsigned cmpcc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500u;
    return a < b ? 0x0100u : a > b ? 0u : 0x4000u;
}
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }

/* PC24 rounding as the translated code does it (sa2v_camnat.c / sa2v_native_logic4.c) */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static inline __attribute__((always_inline)) double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return r24_wide(v);
}
#include "sa2v_lean.h"   /* LEAN_R / LEAN_DISPATCH (fastr24, docs/LEAN_ROUND.md) */
#define R(x) LEAN_R(p24, x)

/* x87 control word / FISTP as sa2v_native_logic4.c does them (the inlined 0x6C9F90: FNSTCW, OR 0C00h, FLDCW, FISTP m64,
 * FLDCW back; the host rounding mode follows the CW lazily, X86C_RCSYNC before the next rounding operation / call / ret) */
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
#define X86C_FLDCW(v) do { \
        cw_ = (uint32_t)(v); { const uint16_t c_ = (uint16_t)cw_; memcpy(s + N_CW, &c_, 2); } \
        if (((cw_ >> 8) & 3u) != pc0_) __builtin_trap(); \
    } while (0)
#define X86C_RCSYNC() do { if ((cw_ & 0xC00u) != rc_host) { rc_host = cw_ & 0xC00u; sa2_x87_fesetround((int)rc_host); } } while (0)
#define X86C_FIST32(v) fist32((v), cw_)
#define X86C_FIST64(v) fist64((v), cw_)

#ifndef COVX
#define COVX(a)
#endif
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = ((unsigned)sw0 >> 11) & 7u; unsigned top_out = top0; \
    uint32_t swbase = sw0 & ~0x3800u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; (void)SELF; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase; \
    uint32_t cw_; { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; } uint32_t rc_host = cw_ & 0xC00u; \
    const uint32_t pc0_ = (cw_ >> 8) & 3u; (void)pc0_; (void)rc_host;
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top_out << 11)); memcpy(s + N_SW, &sw_, 2); }
#define N_SWF (N_CW - 32)
_Static_assert(N_SWF == (N_ST0 & ~15) + 256, "x87 status flags follow the x87 stack and MMX");
#define X86C_FNSTSW(fcc, d) ({ \
        u8 *f_ = s + N_SWF; const unsigned c_ = (fcc); \
        f_[1] = (u8)((c_ >> 8) & 1u); f_[5] = (u8)((c_ >> 10) & 1u); f_[7] = (u8)((c_ >> 14) & 1u); \
        const uint32_t i_ = (swbase & 0x80C0u) | c_ | (f_[3] & 1u) << 9 | (f_[9] & 1u) << 5 | (f_[11] & 1u) << 4 | \
            (f_[13] & 1u) << 3 | (f_[15] & 1u) << 2 | (f_[17] & 1u) << 1 | (f_[19] & 1u); \
        swbase = i_; i_ | (((top0 - (d)) & 7u) << 11); })
/* registers to / from the state around a guest call (shared by CALL / CALLI / TAILJMP) */
#define PN_REGS_OUT(esp_) do { \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, (esp_)); } while (0)
#define PN_REGS_IN() do { \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; rc_host = cw_ & 0xC00u; } } while (0)
/* call fn (guest va) with d0 x87 values in ST0.. on the way in and d1 on the way out */
#define CALL(fn, va, ret, d0, d1) do { \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        PN_REGS_OUT(esp - 4); \
        fn(s, (va), g); MARK(SELF); \
        PN_REGS_IN(); \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
/* indirect call: through the runtime dispatcher, as the translated code's `call reg` / `call [mem]` */
void *__remill_function_call(void *, uint32_t, void *);
#define CALLI(tv, ret, d0, d1) do { \
        const uint32_t tgt_ = (tv); \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        PN_REGS_OUT(esp - 4); \
        SA2V_PD_CALL(s, tgt_, g); MARK(SELF); \
        PN_REGS_IN(); \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
/* tail jump into fn: the callee returns to our caller through the return address at ESP (no push); the x87 stack is
 * empty here (x86c checks); afterwards the registers and TOP are whatever the callee left, handed to the epilogue */
#define TAILJMP(fn, va) do { \
        { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); } \
        PN_REGS_OUT(esp); \
        fn(s, (va), g); \
        PN_REGS_IN(); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); top_out = ((unsigned)sw_ >> 11) & 7u; } \
    } while (0)

/* part_ftol: the guest CRT _ftol2 0x8287C0 (sa2v_native_misc.c sub_8287c0, which tools/x87sem/difftest/misc_native_diff.sh proves
 * against the translated code) done in place for the callback's two call sites, ST0 = x on the way in (x[0] here), popped.
 * Guest code with [__sse2_available] (0x1D19BA4) != 0:  push ebp / mov ebp,esp / sub esp,8 / and esp,-8 / fstp qword [esp] /
 * cvttsd2si eax,[esp] / leave / ret.  Effects reproduced, in the guest's order: the return address [E] (E = ESP - 4, as CALL
 * writes it), EBP saved at [E-4], the double x at (E-0Ch)&~7 (8 bytes), EAX = CVTTSD2SI (0x80000000 for NaN / out of range:
 * the native's exact expression), ECX / EDX / EBP / ESP unchanged after the leave / ret, the x87 stack one shorter (static in
 * x86c: delta -1 as before), the integer flags dead (the callers overwrite them), SW flags untouched (the native only moves
 * TOP), CW untouched. The x87 path ([0x1D19BA4] == 0, never seen on hardware) stays the CALL protocol, so it is the same
 * as part_ftol=0. ft = the switch read at the task-main entry. */
#define PN_HOSTCNT(c) ((void)0)
#if !defined(__arm__)
#undef PN_HOSTCNT
#define PN_HOSTCNT(c) ((c)++)
static uint32_t pn_ftol_in, pn_ftol_x87;   /* host only: inlined calls / calls left to the x87 path */
#define PN_MUT_SKIP(n, stmt) do { if (pn_mut != (n)) { stmt; } } while (0)
#else
#define PN_MUT_SKIP(n, stmt) do { stmt; } while (0)
#endif
#define PN_FTOL(ft, ret) do { \
        if ((ft) && __builtin_expect(rd32(g + 0x01D19BA4u) != 0, 1)) { \
            const uint32_t e_ = esp - 4u; const double v_ = x[0]; \
            wr32(g + e_, (ret)); \
            PN_MUT_SKIP(5, wr32(g + (uint32_t)(e_ - 4u), ebp)); \
            PN_MUT_SKIP(6, std_(g + ((e_ - 0x0Cu) & ~7u), v_)); \
            eax = (v_ > -2147483649.0 && v_ < 2147483648.0) ? (uint32_t)(int32_t)v_ : 0x80000000u; \
            PN_MUT_HOOK(4, eax = (v_ > -2147483649.0 && v_ < 2147483648.0) ? (uint32_t)(int32_t)__builtin_rint(v_) : 0x80000000u); \
            PN_MUT_HOOK(7, esp -= 4u); \
            PN_MUT_HOOK(8, top_out = (top_out + 1u) & 7u); \
            PN_MUT_HOOK(9, ecx += 1u); \
            PN_HOSTCNT(pn_ftol_in); \
        } else { if (ft) PN_HOSTCNT(pn_ftol_x87); CALL(sub_8287c0, 0x8287c0u, (ret), 1, 0); } \
    } while (0)

/* the matrix leaves as plain C on the register variables (0x426CC0, 0x427470, 0x427680; sa2v_leafdirect.h, proven
 * against the translated leaves by tools/x87sem/difftest/leaf_direct_diff.sh); the return address is written as the
 * CALL macro writes it (E = ESP - 4 = the leaf's entry ESP) */
#define LFD_COUNT(i) ((void)0)
#include "sa2v_native_trig.h"
#include "sa2v_leafdirect.h"
#define LEAF_426CC0(ret) do { wr32(g + (uint32_t)(esp - 4), (ret)); lfd_426cc0(g, (uint32_t)(esp - 4), p24, eax, ecx, edx); } while (0)
/* 0x427470 / 0x427680 are x86c natives (sa2v_native_logic.c) whose epilogue writes the status word with C0 / C2 / C3 cleared
 * (its swbase = SW & ~7D00h; the hand native 0x426CC0 leaves the word alone): the direct calls do the same to the local
 * swbase, so the state's SW at the tail is the one the guest-call path leaves (host verify 2026-10-30: 0100h vs 0000h) */
#define LEAF_427470(ret) do { wr32(g + (uint32_t)(esp - 4), (ret)); lfd_427470(g, (uint32_t)(esp - 4), p24, eax); swbase &= ~0x4500u; } while (0)
#define LEAF_427680(ret) do { wr32(g + (uint32_t)(esp - 4), (ret)); lfd_rot(g, (uint32_t)(esp - 4), p24, 2, ebx, ebp, esi, edi, &eax, &ecx, &edx); swbase &= ~0x4500u; } while (0)

/* direct callees (translated, or natives elsewhere) */
gfn sub_7acde0, sub_41fde0, sub_424350, sub_4293b0, sub_4292e0, sub_429170, sub_420510, sub_42a870, sub_8287c0, sub_491e70;
gfn tsx_491be0, tsx_491bf0, tsx_491160, tsx_4911e0, tsx_41c070, tsx_41b1f0;   /* the translated bodies, renamed */
gfn sub_491160, sub_4911e0;   /* this file's wrappers (the walk calls them as guest functions) */

int sa2v_particle_nat;   /* run.cfg particle_nat= (main.c) / host env SA2V_PARTICLE_NAT: 0 off, 1 natives, 2 verify */
/* part_fast (2026-11-12, Aquatic Mine: 952 of these callbacks per game tick, nat_491be0 9.5 % of the main thread, about 800 cycles
 * per particle for the instruction-by-instruction body): the inlined 0x6C9F90 done as plain single-precision arithmetic when that is
 * provably the same thing, else the generated body runs as before (nothing has been written when the fast path gives up).
 * Conditions (all checked per call): PC24 with round-to-nearest in force (cw RC = 0, the host mode in step); part_ftol's inline _ftol
 * usable ([1D19BA4h] != 0); the particle, the group and the callback's stack frame do not overlap; every float read is finite; every
 * result is finite; no result is denormal and no product underflows to zero (a float product / sum of two floats computed in double
 * and rounded to 24 bits equals the single-precision operation: 53 >= 2 * 24 + 2); |[P+38h]| < 2^31 (the FISTP m64 under RC =
 * truncate is then the int32 truncation, sign extended); and the callback leaves through its "alive" exit 0x6CA083 (EAX = 1). The
 * other exit and every refused case run the generated body. What is written is what that body writes: the particle fields, [P+1Ch],
 * the frame (saved registers, the two CW words, the int64, the second _ftol's return address / EBP / double), EAX / ECX / EDX, the
 * compare flags and x[0].
 * Proof: tools/partnat/ftol_diff.sh with SA2V_PART_FAST=1 (against the translated 0x6C9F90 + 0x8287C0) and particle_nat=2 on the Vita
 * (every call compared with the translated callback: registers, CW / SW, particle, group, stack window). run.cfg part_fast=1. */
#if !defined(__arm__)
static int pn_mut;        /* (tentative: the host mutation selector defined with the other hooks below) */
#define PN_FMUT(n, stmt) do { if (pn_mut == (n)) { stmt; } } while (0)
#else
#define PN_FMUT(n, stmt) do { } while (0)
#endif
int sa2v_part_fast;       /* run.cfg part_fast= (main.c) / host env SA2V_PART_FAST: 0 off, 1 on (needs part_ftol=1 and particle_nat 1 / 2) */
static uint32_t pn_fast_hit, pn_fast_miss;
typedef struct { uint32_t ecx, edx; int fl_s; double x0; } pn_fast_out;
static inline uint32_t pn_fbits(float v) { uint32_t u; memcpy(&u, &v, 4); return u; }
#define PN_FIN(u) ((((u) >> 23) & 0xFFu) != 0xFFu)
#define PN_NRM(u) ((((u) >> 23) & 0xFFu) != 0u || ((u) & 0x7FFFFFFFu) == 0u)          /* normal or a zero: not denormal */
#define PN_ZERO(u) (((u) & 0x7FFFFFFFu) == 0u)
static inline __attribute__((always_inline)) double r24(double v);
/* S = the address of the callback's return slot (group at [S+4], particle at [S+8]); the saved registers are the caller's */
static inline __attribute__((always_inline)) int pn_fast_cb(u8 *g, uint32_t S, uint32_t ebx, uint32_t ebp, uint32_t esi, uint32_t edi,
                                                           uint32_t cw16, uint32_t ecx_in, pn_fast_out *o) {
    const uint32_t Gp = rd32(g + S + 4u), P = rd32(g + S + 8u);
    if ((uint32_t)(P - Gp + 0x3Fu) < 0x7Fu) return 0;                       /* particle and group overlap */
    if ((uint32_t)(P - (S - 0x80u)) < 0x100u || (uint32_t)(Gp - (S - 0x80u)) < 0x100u) return 0;   /* either one near the frame */
    if (rd32(g + 0x01D19BA4u) == 0) return 0;
    u8 *p = g + P; const u8 *q = g + Gp;
    const float P4 = ldf(p + 4), P8 = ldf(p + 8), Pc = ldf(p + 0xc), P10 = ldf(p + 0x10), P18 = ldf(p + 0x18), P20 = ldf(p + 0x20),
                P24 = ldf(p + 0x24), P28 = ldf(p + 0x28), P38 = ldf(p + 0x38);
    const float G10 = ldf(q + 0x10), G14 = ldf(q + 0x14), G18 = ldf(q + 0x18), G1c = ldf(q + 0x1c);
    if (!PN_FIN(pn_fbits(P4)) || !PN_FIN(pn_fbits(P8)) || !PN_FIN(pn_fbits(Pc)) || !PN_FIN(pn_fbits(P10)) || !PN_FIN(pn_fbits(P18)) ||
        !PN_FIN(pn_fbits(P20)) || !PN_FIN(pn_fbits(P24)) || !PN_FIN(pn_fbits(P28)) || !PN_FIN(pn_fbits(P38)) || !PN_FIN(pn_fbits(G10)) ||
        !PN_FIN(pn_fbits(G14)) || !PN_FIN(pn_fbits(G18)) || !PN_FIN(pn_fbits(G1c))) return 0;
    const float f4 = G1c + P4, f8 = P20 + P8, fc = P24 + Pc, f10 = P28 + P10;
    const float f20 = G14 * P20;
    const float m24 = P24 * G14;
    const float f24 = m24 + G18;
    const float f28 = G14 * P28;
    const float f18 = G10 + P18;
    const uint32_t u4 = pn_fbits(f4), u8_ = pn_fbits(f8), uc = pn_fbits(fc), u10 = pn_fbits(f10), u20 = pn_fbits(f20), um = pn_fbits(m24),
                   u24 = pn_fbits(f24), u28 = pn_fbits(f28), u18 = pn_fbits(f18);
    if (!PN_FIN(u4) || !PN_FIN(u8_) || !PN_FIN(uc) || !PN_FIN(u10) || !PN_FIN(u20) || !PN_FIN(um) || !PN_FIN(u24) || !PN_FIN(u28) || !PN_FIN(u18)) return 0;
    if (!PN_NRM(u4) || !PN_NRM(u8_) || !PN_NRM(uc) || !PN_NRM(u10) || !PN_NRM(u24) || !PN_NRM(u18)) return 0;   /* denormal sums: generated body */
    if (!PN_NRM(u20) || !PN_NRM(um) || !PN_NRM(u28)) return 0;               /* denormal products */
    if (PN_ZERO(u20) && !PN_ZERO(pn_fbits(G14)) && !PN_ZERO(pn_fbits(P20))) return 0;   /* products that underflowed to zero */
    if (PN_ZERO(um) && !PN_ZERO(pn_fbits(G14)) && !PN_ZERO(pn_fbits(P24))) return 0;
    if (PN_ZERO(u28) && !PN_ZERO(pn_fbits(G14)) && !PN_ZERO(pn_fbits(P28))) return 0;
    if (!(P38 > -2147483648.0f && P38 < 2147483648.0f)) return 0;
    const int32_t tr = (int32_t)P38;                                         /* FISTP m64, RC = truncate */
    uint32_t v = (uint32_t)tr & 0x1Fu, ecx = ecx_in;
    if (v >= 0x10u) { ecx = 0x20u - v; v = ecx; }
    v += 0xFFFFFFF8u;
    const double t31 = r24((double)(int32_t)v * ldd(g + 0x9058A0u));
    const uint32_t a1 = (t31 > -2147483649.0 && t31 < 2147483648.0) ? (uint32_t)(int32_t)t31 : 0x80000000u;
    const double t33 = r24((double)P38 + ldd(g + 0x9058B8u));
    const float f38 = (float)t33; const uint32_t u38 = pn_fbits(f38);
    if (!PN_FIN(u38) || !PN_NRM(u38)) return 0;
    const uint32_t cnt = rd32(q + 0xc);
    const double t36 = (double)f18;
    const uint32_t a2 = (t36 > -2147483649.0 && t36 < 2147483648.0) ? (uint32_t)(int32_t)t36 : 0x80000000u;
    const uint32_t a2s = (uint32_t)(int32_t)(int16_t)(a2 & 0xFFFFu);
    if (!(a2s < cnt)) return 0;                                              /* the other exit (0x6CA064) */
    /* commit: the particle (host mutants 20 / 21 / 22 for tools/partnat/ftol_diff.sh: one result bit, the int64, ECX) */
    uint32_t u24c = u24; int64_t trc = (int64_t)tr; PN_FMUT(20, u24c ^= 1u); PN_FMUT(21, trc += 1); PN_FMUT(22, ecx = ecx_in);
    wr32(p, rd32(p) + rd32(p + 0x2c));
    wr32(p + 4, u4); wr32(p + 8, u8_); wr32(p + 0xc, uc); wr32(p + 0x10, u10); wr32(p + 0x20, u20); wr32(p + 0x24, u24c); wr32(p + 0x28, u28);
    wr32(p + 0x18, u18); wr32(p + 0x1c, 0x4000u - a1); wr32(p + 0x38, u38);
    /* the frame, as the generated body leaves it */
    wr32(g + (uint32_t)(S - 12u), ebx); wr32(g + (uint32_t)(S - 16u), ebp); wr32(g + (uint32_t)(S - 20u), esi); wr32(g + (uint32_t)(S - 24u), edi);
    wr32(g + (uint32_t)(S + 4u), (cw16 & 0xFFFFu) | 0xC00u);
    wr64(g + (uint32_t)(S - 8u), (uint64_t)trc);
    wr32(g + (uint32_t)(S + 8u), v);
    wr32(g + (uint32_t)(S - 28u), 0x6CA05Fu); wr32(g + (uint32_t)(S - 32u), P + 0x38u);
    std_(g + (((uint32_t)(S - 28u) - 0x0Cu) & ~7u), t36);
    o->ecx = ecx; o->edx = 0x4000u - a1; o->fl_s = ((int32_t)(uint32_t)(a2s - cnt) < 0); o->x0 = t36;
    return 1;
}
/* at the inline site, right after the return address was pushed (ESP = its slot); `done` = the site's exit label */
#define PN_FAST_TRY(done) do { \
        if (sa2v_part_fast && ft_ && p24 && (cw_ & 0xC00u) == 0u && rc_host == 0u) { \
            pn_fast_out fo_; \
            if (pn_fast_cb(g, esp, ebx, ebp, esi, edi, cw_, ecx, &fo_)) { \
                pn_fast_hit++; eax = 1u; ecx = fo_.ecx; edx = fo_.edx; fl_z = 0; fl_s = fo_.fl_s; x[0] = fo_.x0; esp += 4; goto done; \
            } \
            pn_fast_miss++; \
        } \
    } while (0)
/* quad_fast (2026-11-12, Aquatic Mine: ~950 sprite quads per drawn frame, the quad builder 0x4911E0 about 3 ms of the particle draw
 * root): sa2v_quadfast.inc, included by body_4911e0 right after its prologue (tools/partnat/gen.sh), builds the quad as plain C
 * and leaves EXACTLY the guest state the generated body leaves: the frame cells, the four vertices and the write-pointer words,
 * the matrix stack, EAX..ESP, the status word and the tail jump to 0x41C070. It takes a call only when PC24 with round-to-nearest
 * is in force, every float it computes with is finite and not denormal, every float result is a normal number (or an exact zero
 * from cancelling operands; single precision equals the generated body's double arithmetic + 24-bit rounding: 53 >= 2 * 24 + 2),
 * and none of the buffers it writes overlaps the stack frame, the matrix, the vector or each other; otherwise the generated body
 * runs unchanged (nothing it depends on has been changed: only cells the body rewrites with the same values). Covered: the
 * unrotated quad (low 16 bits of the angle zero) and the near-plane early-out; a rotated quad runs the generated body.
 * Proof: tools/partnat/quad_diff.sh (against the lifted 0x4911E0) and particle_nat=2 (every call vs the translated builder).
 * run.cfg quad_fast= (default 0); host env SA2V_QUAD_FAST. */
int sa2v_quad_fast;
static uint32_t pn_qf_hit, pn_qf_rotskip, pn_qf_early, pn_qf_miss;
static inline void stfin(u8 *p, float v) { wr32(p, pn_fbits(v)); }   /* a store of a float known not to be a NaN (no quieting) */
static inline int qf_fin(float f) { const uint32_t u = pn_fbits(f), e = (u >> 23) & 0xFFu; return e != 0xFFu && (e != 0u || (u & 0x7FFFFFu) == 0u); }   /* finite, not denormal */
static inline int qf_res(float r, int cancel) { return (((pn_fbits(r) >> 23) & 0xFFu) - 1u < 0xFEu) || (r == 0.0f && cancel); }   /* normal, or an exact zero */
int sa2v_part_ftol;       /* run.cfg part_ftol= (main.c) / host env SA2V_PART_FTOL: 0 the callback's _ftol calls as the guest, 1 inline (PN_FTOL) */
static uint32_t pn_ftol_main;   /* task-main calls that ran with part_ftol on */
static struct { uint32_t main, cb_inline, cb_other, draw, setup, quad, quad_early;
                uint32_t v_cb, v_cb_bad, v_quad, v_quad_bad, fields; int first_field; unsigned first_off; uint32_t sw_n, sw_t, early_n; } pn_cnt = { 0,0,0,0,0,0,0, 0,0,0,0,0, -1, 0, 0, 0, 0 };
#if !defined(__arm__)
static int pn_mut;        /* SA2V_PART_MUT (host): 1 callback result, 2 first quad vertex, 3 the walk's blend flag; part_ftol: 4 round-to-nearest, 5 no EBP frame write, 6 no double frame write, 7 ESP off by 4, 8 TOP off by one, 9 ECX + 1 per call */
static int pn_vsel = 3;   /* SA2V_PART_VSEL (host): which mode-2 compares run: bit 1 the callback, bit 2 the quad (default both) */
#define PN_MUT_HOOK(n, stmt) do { if (pn_mut == (n)) { stmt; } } while (0)
#else
#define PN_MUT_HOOK(n, stmt) do { } while (0)
static const int pn_vsel = 3;
#endif

/* ---- verify mode (particle_nat=2) ---------------------------------------------------------------------------- */
#define PN_SBYTES 4096                     /* the glue's state block (SA2V_GLUE_STATE_BYTES) */
#define PN_STK_LO 0x100u                   /* stack window [ESP-100h, ESP+8) */
#define PN_STK_N  (PN_STK_LO + 8u)
#define PN_VTX_N  0xA8u                    /* the quad: 4 vertices x 26h bytes (98h) + a margin */
#define PN_GLB_N  0x20u                    /* [1933EF8h, +20h): buffer base, stride, ..., write pointer */
#define PN_MTX_N  0x90u                    /* [[1A557FCh]-30h, +90h): the matrix stack around its top */
typedef struct {
    uint32_t r[8]; uint32_t sw, cw, mptr; int early, nowin;
    u8 stk[PN_STK_N]; u8 vtx[PN_VTX_N]; u8 glb[PN_GLB_N]; u8 mtx[PN_MTX_N];
} pn_rec;
static struct {
    int mode;              /* 0 off, 1 record at the tail and return (no device call), 2 record and forward */
    uint32_t va, esp0, vb, f0c0, m0; int hit;
    pn_rec rec;
} pn_cap;
static void pn_win_copy(u8 *dst_stk, u8 *dst_vtx, u8 *dst_glb, u8 *dst_mtx, u8 *g, int to_guest) {
    u8 *stk = g + (uint32_t)(pn_cap.esp0 - PN_STK_LO), *vtx = g + (uint32_t)(pn_cap.vb + pn_cap.f0c0), *glb = g + 0x1933EF8u, *mtx = g + (uint32_t)(pn_cap.m0 - 0x30u);
    if (to_guest) { memcpy(stk, dst_stk, PN_STK_N); if (pn_cap.vb) memcpy(vtx, dst_vtx, PN_VTX_N); memcpy(glb, dst_glb, PN_GLB_N); if (pn_cap.m0) memcpy(mtx, dst_mtx, PN_MTX_N); }
    else { memcpy(dst_stk, stk, PN_STK_N); if (pn_cap.vb) memcpy(dst_vtx, vtx, PN_VTX_N); memcpy(dst_glb, glb, PN_GLB_N); if (pn_cap.m0) memcpy(dst_mtx, mtx, PN_MTX_N); }
}
static void pn_record(pn_rec *r, const u8 *s, u8 *g) {
    static const unsigned F[] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    for (unsigned i = 0; i < 8; i++) r->r[i] = rd32(s + F[i]);
    r->sw = rd16z(s + N_SW); r->cw = rd16z(s + N_CW); r->mptr = rd32(g + 0x1A557FCu);
    r->nowin = !pn_cap.vb || !pn_cap.m0;
    pn_win_copy(r->stk, r->vtx, r->glb, r->mtx, g, 0);
}
static void pn_note(int field, unsigned off) { pn_cnt.fields |= 1u << field; if (pn_cnt.first_field < 0) { pn_cnt.first_field = field; pn_cnt.first_off = off; } }
static int pn_cmp_rec(const pn_rec *a, const pn_rec *b) {
    int bad = 0;
    for (unsigned i = 0; i < 8; i++) if (a->r[i] != b->r[i]) { bad = 1; pn_note((int)i, 0); }
    if (a->sw != b->sw) { bad = 1; pn_note(8, 0); if (!pn_cnt.sw_n && !pn_cnt.sw_t) { pn_cnt.sw_n = a->sw; pn_cnt.sw_t = b->sw; pn_cnt.early_n = (uint32_t)a->early; } }
    if (a->cw != b->cw) { bad = 1; pn_note(9, 0); }
    if (a->early != b->early) { bad = 1; pn_note(10, 0); }
    if (a->mptr != b->mptr) { bad = 1; pn_note(11, 0); }
#define PN_CMPW(fld, n, k) do { unsigned o_ = 0; while (o_ < (n) && a->fld[o_] == b->fld[o_]) o_++; if (o_ < (n)) { bad = 1; pn_note(k, o_); } } while (0)
    PN_CMPW(stk, PN_STK_N, 12);
    if (!a->nowin && !b->nowin) { PN_CMPW(vtx, PN_VTX_N, 13); PN_CMPW(glb, PN_GLB_N, 14); PN_CMPW(mtx, PN_MTX_N, 15); }
#undef PN_CMPW
    return bad;
}
/* the tail-call wrappers: 0x41C070 (the DrawPrimitiveUP the quad builder jumps to) and 0x41B1F0 (the setup's tail); in
 * verify mode the call made at the captured function's own entry ESP (a tail jump: ESP == entry ESP) is recorded */
static inline __attribute__((always_inline)) int pn_tail_capture(u8 *s, u8 *g, uint32_t va) {
    if (__builtin_expect(pn_cap.mode == 0, 1)) return 0;
    if (pn_cap.va != va || rd32(s + N_ESP) != pn_cap.esp0 || pn_cap.hit) return 0;
    pn_record(&pn_cap.rec, s, g); pn_cap.rec.early = 0; pn_cap.hit = 1;
    if (pn_cap.mode == 1) { wr32(s + N_ESP, pn_cap.esp0 + 4u); return 1; }   /* no device call: `ret` to the captured function's caller */
    return 0;
}
#include "sa2v_stripprof.h"
#include "sa2v_envpart.h"   /* env_part: the Green Forest / White Jungle quad builders (verify capture below) */
#include "sa2v_efxnat.h"    /* efx_nat: 0x41E650, the garden effect vertex-vector draw (chao-disp; verify reuses the ep_* capture) */
static int ne_env_scope; static int ne_env_take(u8 *s, u8 *g);
void *sa2v_dw_41c070(void *, uint32_t, void *);   /* sa2v_drawwrap.c: run.cfg draw_wrap= (0 = tsx_41c070) */
void *sub_41c070(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(ne_env_scope != 0, 0) && ne_env_take((u8 *)state, (u8 *)memory)) return memory;   /* ne_env: recorded for the builder's stitched draw */
    if (ep_capture((u8 *)state, (u8 *)memory)) return memory;   /* env_part=2 verify: suppressed draw */
    if (pn_tail_capture((u8 *)state, (u8 *)memory, 0x41C070u)) return memory;
#ifdef SA2V_STRIPPROF
    { const uint64_t t0_ = SPR_NOW(); void *r_ = sa2v_dw_41c070(state, pc, memory); const uint64_t t1_ = SPR_NOW();
      SPR_ADD(rd32((u8 *)memory + 0x01A55798u) != 0 ? 32 : 31, t1_ - t0_); return r_; }
#else
    return sa2v_dw_41c070(state, pc, memory);
#endif
}
void *sa2v_od_41b1f0(void *, uint32_t, void *);   /* sa2v_objdraw.c: run.cfg obj_draw= (0 = tsx_41b1f0) */
void *sub_41b1f0(void *state, uint32_t pc, void *memory) {
    if (pn_tail_capture((u8 *)state, (u8 *)memory, 0x41B1F0u)) return memory;
    return sa2v_od_41b1f0(state, pc, memory);
}
static void *nat_4911e0(void *state, uint32_t pc, void *memory);
/* the quad builder in verify mode: native with the tail captured (no draw), restore, translated with the tail captured
 * and forwarded (the draw), compare */
static void pn_verify_quad(u8 *s, uint32_t pc, u8 *g) {
    static u8 s0[PN_SBYTES]; static pn_rec w0, rn, rt;
    pn_cap.va = 0x41C070u; pn_cap.esp0 = rd32(s + N_ESP); pn_cap.vb = rd32(g + 0x1933EF8u); pn_cap.f0c0 = rd32(g + 0x1933F0Cu); pn_cap.m0 = rd32(g + 0x1A557FCu);
    memcpy(s0, s, PN_SBYTES); pn_record(&w0, s, g);
    pn_cap.mode = 1; pn_cap.hit = 0;
    nat_4911e0(s, pc, g);
    if (pn_cap.hit) rn = pn_cap.rec; else { pn_record(&rn, s, g); rn.early = 1; }
    memcpy(s, s0, PN_SBYTES); pn_win_copy(w0.stk, w0.vtx, w0.glb, w0.mtx, g, 1); wr32(g + 0x1A557FCu, w0.mptr);
    pn_cap.mode = 2; pn_cap.hit = 0;
    tsx_4911e0(s, pc, g);
    if (pn_cap.hit) rt = pn_cap.rec; else { pn_record(&rt, s, g); rt.early = 1; }
    pn_cap.mode = 0;
    pn_cnt.v_quad++; pn_cnt.v_quad_bad += (uint32_t)pn_cmp_rec(&rn, &rt);
}
/* the inlined callback in verify mode: around the inline body (macros on the x86c register variables) */
#define PN_CB_LO 0x60u
#define PN_CB_N (PN_CB_LO + 8u)
typedef struct { uint32_t r[8], sw, cw, p, grp; int fz, fs; u8 stk[PN_CB_N], part[0x40], group[0x40]; } pn_cbrec;
/* p / grp: the particle and group pointers as the call site pushed them (0 = read them from [esp_call+4] / [esp_call] now: only
 * before the call, since the callback uses its argument slot [esp+20h] as scratch and clobbers the particle pointer) */
static void pn_cb_take(pn_cbrec *r, const u8 *g, uint32_t eax, uint32_t ecx, uint32_t edx, uint32_t ebx, uint32_t ebp, uint32_t esi, uint32_t edi, uint32_t esp, uint32_t sw, uint32_t cw, int fz, int fs, uint32_t esp_call, uint32_t p, uint32_t grp) {
    r->r[0] = eax; r->r[1] = ecx; r->r[2] = edx; r->r[3] = ebx; r->r[4] = ebp; r->r[5] = esi; r->r[6] = edi; r->r[7] = esp;
    r->sw = sw; r->cw = cw; r->fz = fz; r->fs = fs; r->grp = grp ? grp : rd32(g + esp_call); r->p = p ? p : rd32(g + (uint32_t)(esp_call + 4u));
    memcpy(r->stk, g + (uint32_t)(esp_call - PN_CB_LO), PN_CB_N); memcpy(r->part, g + r->p, 0x40); memcpy(r->group, g + r->grp, 0x40);
}
static void pn_cb_put(const pn_cbrec *r, u8 *g, uint32_t esp_call) {
    memcpy(g + (uint32_t)(esp_call - PN_CB_LO), r->stk, PN_CB_N); memcpy(g + r->p, r->part, 0x40); memcpy(g + r->grp, r->group, 0x40);
}
static int pn_cb_cmp(const pn_cbrec *a, const pn_cbrec *b) {
    int bad = 0;
    for (unsigned i = 0; i < 8; i++) if (a->r[i] != b->r[i]) { bad = 1; pn_note((int)i, 0); }
    if (a->sw != b->sw) { bad = 1; pn_note(8, 0); }
    if (a->cw != b->cw) { bad = 1; pn_note(9, 0); }
#define PN_CMPW(fld, n, k) do { unsigned o_ = 0; while (o_ < (n) && a->fld[o_] == b->fld[o_]) o_++; if (o_ < (n)) { bad = 1; pn_note(k, o_); } } while (0)
    PN_CMPW(stk, PN_CB_N, 16); PN_CMPW(part, 0x40, 17); PN_CMPW(group, 0x40, 18);
#undef PN_CMPW
    return bad;
}
#if !defined(__arm__)
static int pn_dbg;
#define PN_CB_DBG(tv, ret, ec) do { if (pn_dbg && pn_cnt.v_cb < 4) { printf("PARTNAT dbg cb tv %08x ret %08x ec %08x [ec+1c] %08x p %08x grp %08x esp %08x\n", (unsigned)(tv), (unsigned)(ret), (unsigned)(ec), (unsigned)rd32(g + (uint32_t)((ec) + 0x1cu)), (unsigned)pn_cb_w0.p, (unsigned)pn_cb_w0.grp, (unsigned)esp); fflush(stdout); } } while (0)
#else
#define PN_CB_DBG(tv, ret, ec) do { } while (0)
#endif
static u8 pn_cb_s0[PN_SBYTES]; static pn_cbrec pn_cb_w0, pn_cb_rn, pn_cb_rt;
/* before the inline body (mode 2 only): snapshot the state, the registers and the windows */
#define PN_CB_BEGIN(m) do { if (((m) & 2) && (pn_vsel & 1)) { PN_REGS_OUT(esp); memcpy(pn_cb_s0, s, PN_SBYTES); \
        pn_cb_take(&pn_cb_w0, g, eax, ecx, edx, ebx, ebp, esi, edi, esp, swbase | (top0 << 11), cw_, fl_z, fl_s, esp, 0, 0); } } while (0)
/* after it: record the native result, restore everything, run the translated callback through the dispatcher, compare.
 * TOP: the native side's is the body's own (top_out, static in x86c), the translated side's is read from the state after the call (part_ftol
 * 2026-11-12: both were the constant top0 before, so a wrong x87 pop could not show); the flag bits stay the local swbase on both sides */
#define PN_CB_END(m, tv, ret) do { if (((m) & 2) && (pn_vsel & 1)) { \
        const uint32_t ec_ = pn_cb_w0.r[7]; \
        pn_cb_take(&pn_cb_rn, g, eax, ecx, edx, ebx, ebp, esi, edi, esp, swbase | (top_out << 11), cw_, fl_z, fl_s, ec_, pn_cb_w0.p, pn_cb_w0.grp); \
        memcpy(s, pn_cb_s0, PN_SBYTES); pn_cb_put(&pn_cb_w0, g, ec_); \
        eax = pn_cb_w0.r[0]; ecx = pn_cb_w0.r[1]; edx = pn_cb_w0.r[2]; ebx = pn_cb_w0.r[3]; ebp = pn_cb_w0.r[4]; esi = pn_cb_w0.r[5]; edi = pn_cb_w0.r[6]; esp = ec_; \
        swbase = pn_cb_w0.sw & ~0x3800u; cw_ = pn_cb_w0.cw; rc_host = cw_ & 0xC00u; sa2_x87_fesetround((int)rc_host); fl_z = pn_cb_w0.fz; fl_s = pn_cb_w0.fs; \
        PN_CB_DBG((tv), (ret), ec_); \
        CALLI((tv), (ret), 0, 0); \
        pn_cb_take(&pn_cb_rt, g, eax, ecx, edx, ebx, ebp, esi, edi, esp, swbase | (rd16z(s + N_SW) & 0x3800u), cw_, fl_z, fl_s, ec_, pn_cb_w0.p, pn_cb_w0.grp); \
        pn_cnt.v_cb++; pn_cnt.v_cb_bad += (uint32_t)pn_cb_cmp(&pn_cb_rn, &pn_cb_rt); } } while (0)

static void pj_dump(void (*out)(const char *));
static void pd_dump(void (*out)(const char *));
static void ne_dump(void (*out)(const char *));
static void nee_dump(void (*out)(const char *));
static void ef_dump(void (*out)(const char *));
void sa2v_partnat_dump(void (*out)(const char *)) {
    sa2v_envpart_dump(out);
    sa2v_efxnat_dump(out);
    pj_dump(out);
    pd_dump(out);
    ne_dump(out);
    nee_dump(out);
    ef_dump(out);
    if (!sa2v_particle_nat && !pn_cnt.main && !pn_cnt.quad) return;
    char b[600];
    snprintf(b, sizeof b, "PARTNAT mode %d main %u (cb 6C9F90 inline %u, other cb %u) draw %u setup %u quad %u (early %u) verify cb %u mism %u, quad %u mism %u, fields 0x%x first %d+%u (sw nat %04x trn %04x early %u) part_ftol %d (main calls %u) part_fast %d (fast %u, generated body %u) quad_fast %d (fast %u of which early-out %u, generated body %u of which rotated %u)",
             sa2v_particle_nat, (unsigned)pn_cnt.main, (unsigned)pn_cnt.cb_inline, (unsigned)pn_cnt.cb_other, (unsigned)pn_cnt.draw, (unsigned)pn_cnt.setup,
             (unsigned)pn_cnt.quad, (unsigned)pn_cnt.quad_early, (unsigned)pn_cnt.v_cb, (unsigned)pn_cnt.v_cb_bad, (unsigned)pn_cnt.v_quad, (unsigned)pn_cnt.v_quad_bad,
             (unsigned)pn_cnt.fields, pn_cnt.first_field, pn_cnt.first_off, (unsigned)pn_cnt.sw_n, (unsigned)pn_cnt.sw_t, (unsigned)pn_cnt.early_n, sa2v_part_ftol, (unsigned)pn_ftol_main, sa2v_part_fast, (unsigned)pn_fast_hit, (unsigned)pn_fast_miss,
             sa2v_quad_fast, (unsigned)pn_qf_hit, (unsigned)pn_qf_early, (unsigned)pn_qf_miss, (unsigned)pn_qf_rotskip);
    out(b);
}
#if !defined(__arm__)
static void pn_host_line(const char *l) { printf("%s\n", l); fflush(stdout); }
void sa2v_partbatch_dump(void (*)(const char *));
#define PN_HOST_TICK() do { if ((pn_cnt.main & 255u) == 0) { sa2v_partnat_dump(pn_host_line); sa2v_partbatch_dump(pn_host_line); } } while (0)   /* the host harness ends with _exit */
static void pn_host_dump(void) { sa2v_partnat_dump(pn_host_line); sa2v_partbatch_dump(pn_host_line); }
__attribute__((constructor)) static void partnat_env(void) {
    const char *e = getenv("SA2V_PARTICLE_NAT"); if (e) sa2v_particle_nat = atoi(e);
    e = getenv("SA2V_ENV_PART"); if (e) sa2v_env_part = atoi(e);
    e = getenv("SA2V_PART_FTOL"); if (e) sa2v_part_ftol = atoi(e);
    e = getenv("SA2V_PART_FAST"); if (e) sa2v_part_fast = atoi(e);
    { extern int sa2v_part_job; e = getenv("SA2V_PART_JOB"); if (e) sa2v_part_job = atoi(e); }
    { extern int sa2v_pj_early; e = getenv("SA2V_PJ_EARLY"); if (e) sa2v_pj_early = atoi(e); }
    { extern int pj_mut_set(int); e = getenv("SA2V_PJ_MUT"); if (e) pj_mut_set(atoi(e)); }
    { extern int pj_cap_set(int); e = getenv("SA2V_PJ_CAP"); if (e) pj_cap_set(atoi(e)); }
    e = getenv("SA2V_QUAD_FAST"); if (e) sa2v_quad_fast = atoi(e);
    { extern int sa2v_ne_ptcl_merge; e = getenv("SA2V_NE_PTCL_MERGE"); if (e) sa2v_ne_ptcl_merge = atoi(e); }
    { extern int sa2v_mt_ptcl, sa2v_mt_ptcl_core; e = getenv("SA2V_MT_PTCL"); if (e) sa2v_mt_ptcl = atoi(e); e = getenv("SA2V_MT_PTCL_CORE"); if (e) sa2v_mt_ptcl_core = atoi(e); }   /* mt_ptcl (sa2v_neptcl.inc) */
    { extern int sa2v_ne_env; e = getenv("SA2V_NE_ENV"); if (e) sa2v_ne_env = atoi(e); }
    { extern int sa2v_ne_ptcl, sa2v_ne_ptcl_maxv, sa2v_ne_ptcl_sort; e = getenv("SA2V_NE_PTCL_SORT"); if (e) sa2v_ne_ptcl_sort = atoi(e); e = getenv("SA2V_NE_PTCL"); if (e) sa2v_ne_ptcl = atoi(e); e = getenv("SA2V_NE_PTCL_MAXV"); if (e) sa2v_ne_ptcl_maxv = atoi(e); }
    { extern int sa2v_pdraw_job; e = getenv("SA2V_PDRAW_JOB"); if (e) sa2v_pdraw_job = atoi(e); }
    { extern int pd_mut_set(int); e = getenv("SA2V_PD_MUT"); if (e) pd_mut_set(atoi(e)); }
    { extern int sa2v_pd_early; e = getenv("SA2V_PD_EARLY"); if (e) sa2v_pd_early = atoi(e); }
    e = getenv("SA2V_PART_MUT"); if (e) pn_mut = atoi(e);
    e = getenv("SA2V_PART_VSEL"); if (e) pn_vsel = atoi(e);
    { extern int sa2v_part_batch; e = getenv("SA2V_PART_BATCH"); if (e) sa2v_part_batch = atoi(e); }
    { extern int pb_mut_set(int); e = getenv("SA2V_PB_MUT"); if (e) pb_mut_set(atoi(e)); }
    { extern int pb_k_force(int); e = getenv("SA2V_PB_K"); if (e) pb_k_force(atoi(e)); }
    { extern int pb_seqw; e = getenv("SA2V_PB_SEQ"); if (e) pb_seqw = atoi(e); }
    pn_dbg = getenv("SA2V_PART_DBG") != NULL;
    atexit(pn_host_dump);
}
#else
#define PN_HOST_TICK() do { } while (0)
#endif

static __attribute__((noinline)) void *nat_491160(void *state, uint32_t pc, void *memory);

/* ---- part_batch: skip the per-particle setup 0x491160 when it would be redundant (helper partbatch, 2026-10-30) -----------
 * Why: on Aquatic Mine ~928 particles/frame each run the whole setup chain (0x41FDE0 -> 0x424350: 3 x 4 constant registers,
 * 0x4293B0 / 0x429170: blend states + texture + 0x4292E0 -> 0x429330 / 0x429420 / 0x4291B0 (lights, c155, c0xA0.., sampler
 * block), 0x41B1F0 -> 0x424050 (shader pair)): ~20 COM calls per particle, 90 % redundant (the D3D9 front end's
 * compare-and-set absorbs them, but the guest -> COM path costs ~17-30 ns each on the host; lead's set_skip census
 * 2026-10-30: 18.8k of 22.0k redundant whole calls/frame are the particle sites 0x429318 / 0x429445).
 * Rule: within ONE draw walk (0x492390) the only guest code between two particles' setups is the walk itself, the pure
 * colour unpack 0x491E70, _ftol, the quad builder 0x4911E0 and its draw (0x41C070 -> 0x867D60: decl / DrawPrimitiveUP /
 * SetStreamSource(0, NULL)). The chain reads, per particle, only: its argument ([ESP+4], the group's textured flag),
 * [0x1AEFC38], the record [0x2670544] words +8 (texlist), +0Ch (flags), +18h, and the texlist words +0 / +18h / +1Ch
 * (every reader of 0x2670544 in the executable was listed: in the chain only 0x4293B0 / 0x429170 / 0x4291B0). Everything
 * else it reads is a global the walk never writes, or its own earlier write. Every guest write in the chain is a value
 * computed from those inputs (matrix slot 0 / renderer +328h / lights +258h.. / +5E8h / +3E8h.. / 0x19341A0.. / 0x174F7E8 /
 * 0x1A5579C / device-wrapper caches +300h.. with their force bytes cleared / [0x25EFE50] / the shader cache [[w+5Ch]] /
 * [0x1AF1960] bit 4) or a one-shot flag it clears (+644h shader-table rebuild, +35Ch.. force bytes): a run with the same
 * inputs and a steady-state post-state writes the same values and takes the cached paths, and every COM call it makes
 * carries a value the front end already holds (every setter is compare-and-set: a redundant call changes nothing but
 * stats.sets / sets_redundant). So for particle k > 1 of a run with equal inputs (and the front end's res_gen / texture
 * creation count unchanged: a texture destroyed + recreated at the same guest address would resolve differently), the
 * setup is a no-op on guest memory above its stack frame (VERIFIED host mode 2, 2026-10-30: the FIRST setup of a walk is
 * not: it uploads c160-163 from the renderer's +3E8h slot before its own tail (0x41FC30 -> 0x424480) refills that slot, and
 * its shader select goes once through 0x41FA60's bit-4 transition; the SECOND run with the same inputs reaches the steady
 * state. So a setup is skipped only when the two previous setups of the run were real ones with the same key: pb.same >= 2), on the front-end shadow and on the GPU: it is skipped, and the
 * registers it would return (EAX / ECX / EDX / status word: dead in the walk, which overwrites them before any read, but
 * replayed anyway) are the ones the run's first, real, setup returned. Not reproduced: the chain's stack frame below ESP
 * (dead; the quad builder's frame overwrites it), the front end's statistics (diagnostic). A run breaks at the walk's
 * group-level calls 0x420510 / 0x42A870 (they set constants) and at the walk's entry / exit.
 * Key: run.cfg part_batch= (host env SA2V_PART_BATCH), default 0; 1 = skip; 2 = verify: nothing is skipped; for every
 * particle the rule WOULD skip, the real setup runs with the front-end state (sa2v_gfx_state incl. dirty masks, res_gen)
 * and the guest ranges the chain writes (renderer object +700h, device wrapper +400h, its shader cache, 0x19341A0..,
 * 0x1934600.., 0x174F500.., 0x1A55700.., 0x25EFE00.., 0x1933EF0.., 0x1AF1100.., 0x174B300.., the record) snapshotted
 * before and compared after (must be unchanged), and its returned registers compared with the replay values. PARTBATCH
 * line at stop. Needs particle_nat 1|2 (the break hooks live in the native walk): inert otherwise. Live A/B "part_batch"
 * 0/1 (switch at a frame boundary: no run is open there). Host mutants SA2V_PB_MUT: 1 = the texlist word left out of the
 * key (wrong skips), 2 = no breaks at the group calls, 3 = EAX replayed + 1 (dead register: verify must see it), 4 = key and breaks ignored (every
 * setup after the first is skipped: must be caught by the stream compares and by verify). */
#include "sa2v_rt.h"
#include "sa2v_d3d9.h"
sa2v_d3d9 *sa2v_d3d9_of(sa2v_rt *rt);
extern sa2v_rt *g_rtp __attribute__((weak));   /* host harness only */
int sa2v_part_batch;    /* run.cfg part_batch= / host env SA2V_PART_BATCH: 0 off, 1 skip, 2 verify */
typedef struct { uint32_t arg, m38, rec, r8, rc, r18, t0, t18, t1c, gen, cre; } pb_key;
static struct {
    int open; pb_key key; uint32_t same; uint32_t eax, ecx, edx; uint16_t sw;   /* same: consecutive REAL setups with this key */
    uint32_t setups, skipped, runs, breaks, nodev, verified, v_state, v_guest, v_reg, v_gen; int first_r; unsigned first_off;
} pb = { 0, {0,0,0,0,0,0,0,0,0,0,0}, 0, 0, 0, 0, 0, 0,0,0,0,0,0,0,0,0,0, -1, 0 };
#if !defined(__arm__)
static int pb_mut;
#else
static const int pb_mut = 0;
#endif
/* Only the native draw walk (0x492390) may batch (fix 2026-11-13, Radical Highway "moving texture", branch rh-texture). The rule
 * above holds INSIDE one walk only. 0x491160 is also called from object displays through the one-sprite draw 0x491C90 (Radical
 * Highway / Mission Street RLIGHT 0x5B2B50, GLIGHT 0x5B3F00, the barricade lamps 0x5B26BE, ...): between two such calls any guest
 * code runs (models, the light module 0x6BC450), and before this fix no break came until the next walk, so the third same-key
 * lamp setup was skipped: the sprite was drawn with the previous object's model matrix (VS c0-3), blend and texture = a large
 * stretched quad that follows that object. Now a setup outside the walk is always the real one and closes any open run.
 * pb_walk = nesting depth of sub_491bf0's native walk. Host mutant SA2V_PB_MUT=8 = the old behaviour (out-of-walk setups batched). */
static int pb_walk;
static uint32_t pb_outwalk;   /* setups made outside the walk (always real); PARTBATCH line "outwalk" */
static inline sa2v_d3d9 *pb_dev(void) { sa2v_rt *rt = sa2v_rt_current(); if (!rt && &g_rtp) rt = g_rtp; return rt ? sa2v_d3d9_of(rt) : NULL; }
static void pb3_break(void);
static void pb_break(void) { if (pb.open) { pb.open = 0; pb.same = 0; pb.breaks++; } pb3_break(); }
#define PB_BREAK() do { if (pb_mut != 2 && pb_mut != 4) pb_break(); } while (0)
static void pb_take_key(pb_key *k, const u8 *s, const u8 *g, const sa2v_d3d9 *d) {
    const uint32_t esp = rd32(s + N_ESP), rec = rd32(g + 0x2670544u);
    k->arg = rd32(g + (uint32_t)(esp + 4u)); k->m38 = rd32(g + 0x1AEFC38u); k->rec = rec;
    k->r8 = rd32(g + (uint32_t)(rec + 8u)); k->rc = rd32(g + (uint32_t)(rec + 0xCu)); k->r18 = rd32(g + (uint32_t)(rec + 0x18u));
    const uint32_t tl = k->r8;
    k->t0 = tl ? rd32(g + tl) : 0; k->t18 = tl ? rd32(g + (uint32_t)(tl + 0x18u)) : 0; k->t1c = tl ? rd32(g + (uint32_t)(tl + 0x1Cu)) : 0;
    if (pb_mut == 1) k->r8 = 0;
    k->gen = d->res_gen; k->cre = d->stats.created[SA2V_T_TEXTURE];
}
/* verify: the guest ranges the chain writes (base, length), resolved at the time of the compare */
#define PB_NR 12
static void pb_ranges(const u8 *g, uint32_t r[PB_NR][2]) {
    const uint32_t rs = rd32(g + 0x1A557BCu), dev = rd32(g + 0x1A557C0u), cache = dev ? rd32(g + (uint32_t)(dev + 0x5Cu)) : 0, rec = rd32(g + 0x2670544u);
    const uint32_t t[PB_NR][2] = {{rs, 0x700u}, {dev, 0x400u}, {cache, 8u}, {0x19341A0u, 0x20u}, {0x1934600u, 0x200u}, {0x174F500u, 0x400u},
        {0x1A55700u, 0x200u}, {0x25EFE00u, 0x600u}, {0x1933EF0u, 0x50u}, {0x1AF1100u, 0x980u}, {0x174B300u, 0x140u}, {rec, 0x40u}};
    memcpy(r, t, sizeof t);
}
#define PB_GBYTES 0x2478u   /* the sum of the range lengths above (checked below) */
static u8 pb_st0[sizeof(sa2v_gfx_state)], pb_g0[PB_GBYTES];
static void pb_verify(u8 *s, uint32_t pc, u8 *g, sa2v_d3d9 *d) {
    uint32_t r[PB_NR][2]; pb_ranges(g, r); unsigned o = 0;
    { unsigned t = 0; for (unsigned i = 0; i < PB_NR; i++) t += r[i][1]; if (t > PB_GBYTES) { pb.nodev++; nat_491160(s, pc, g); return; } }   /* never overrun pb_g0 */
    for (unsigned i = 0; i < PB_NR; i++) { if (r[i][0]) memcpy(pb_g0 + o, g + r[i][0], r[i][1]); o += r[i][1]; }
    SA2V_DLO_FLUSH(__LINE__);   /* dl_obj: the snapshot must hold the uploads the stock already made */
    memcpy(pb_st0, &d->st, sizeof d->st); const uint32_t gen0 = d->res_gen;
    nat_491160(s, pc, g);
    pb.verified++;
    if (memcmp(pb_st0, &d->st, sizeof d->st) != 0) {
        pb.v_state++;
#if !defined(__arm__)
        if (pb.v_state <= 3 && getenv("SA2V_PB_DBG")) { const u8 *a = pb_st0, *b = (const u8 *)&d->st; unsigned j = 0; while (j < sizeof d->st && a[j] == b[j]) j++;
            const sa2v_gfx_state *st = &d->st; const char *fld = "?"; unsigned base = 0;
#define PBF(f) if (j >= (unsigned)((const u8 *)&st->f - (const u8 *)st) && j < (unsigned)((const u8 *)&st->f - (const u8 *)st) + sizeof st->f) { fld = #f; base = (unsigned)((const u8 *)&st->f - (const u8 *)st); }
            PBF(rs) PBF(rs_dirty) PBF(ss) PBF(ss_dirty) PBF(tex) PBF(tex_dirty) PBF(stream) PBF(stream_dirty) PBF(vsf) PBF(vsf_dirty) PBF(psf) PBF(psf_dirty) PBF(dirty) PBF(vs) PBF(ps) PBF(decl)
            printf("PARTBATCH dbg state_bad #%u walk %u at byte %u: field %s +%u, before %02x%02x%02x%02x after %02x%02x%02x%02x (key arg %x m38 %x r8 %x rc %x r18 %x t0 %x t18 %x t1c %x) setups %u\n", (unsigned)pb.v_state, (unsigned)pn_cnt.draw, j, fld, j - base,
                   a[j&~3u], a[(j&~3u)+1], a[(j&~3u)+2], a[(j&~3u)+3], b[j&~3u], b[(j&~3u)+1], b[(j&~3u)+2], b[(j&~3u)+3], pb.key.arg, pb.key.m38, pb.key.r8, pb.key.rc, pb.key.r18, pb.key.t0, pb.key.t18, pb.key.t1c, (unsigned)pb.setups); fflush(stdout); }
#endif
    }
    if (d->res_gen != gen0) pb.v_gen++;
    o = 0; int bad = 0;
    for (unsigned i = 0; i < PB_NR; i++) {
        if (r[i][0] && !bad) { unsigned j = 0; while (j < r[i][1] && pb_g0[o + j] == g[r[i][0] + j]) j++;
            if (j < r[i][1]) { bad = 1; if (pb.first_r < 0) { pb.first_r = (int)i; pb.first_off = j; }
#if !defined(__arm__)
                if (pb.v_guest < 3 && getenv("SA2V_PB_DBG")) { printf("PARTBATCH dbg guest_bad #%u walk %u range %u base %08x +%x: before %08x after %08x setups %u\n", (unsigned)pb.v_guest + 1, (unsigned)pn_cnt.draw, i, r[i][0], j & ~3u, rd32(pb_g0 + o + (j & ~3u)), rd32(g + r[i][0] + (j & ~3u)), (unsigned)pb.setups); fflush(stdout); }
#endif
            } }
        o += r[i][1];
    }
    pb.v_guest += (uint32_t)bad;
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    if (rd32(s + N_EAX) != pb.eax || rd32(s + N_ECX) != pb.ecx || rd32(s + N_EDX) != pb.edx || sw != pb.sw) {
        pb.v_reg++;
#if !defined(__arm__)
        if (pb.v_reg <= 3 && getenv("SA2V_PB_DBG")) { printf("PARTBATCH dbg reg_bad #%u walk %u: replay eax %08x ecx %08x edx %08x sw %04x, real eax %08x ecx %08x edx %08x sw %04x setups %u\n", (unsigned)pb.v_reg, (unsigned)pn_cnt.draw, pb.eax, pb.ecx, pb.edx, pb.sw, rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX), sw, (unsigned)pb.setups); fflush(stdout); }
#endif
    }
}
/* ---- part_batch 3 / 4: replay the setup chain at a key TRANSITION from a per-run memo (helper partbatch2, 2026-10-31) ------
 * Why (host key dump build/partbatch2/seq7.log, Aquatic Mine stage 7, walks 200-202): the ~930 particles of a walk use 9 keys that
 * differ ONLY in the texlist pointer r8 (and its texture t1c): the 8 animation frames of one sprite. ~290 of the setups per walk are
 * key transitions (runs of length 1-2), so mode 1 still runs ~430 real setups per frame (Vita CPUDISP 2026-10-30 23:28: the task is
 * 24.8 ms, ~72 % of it the setup chain on the host tree build/partbatch2/prof7pb1.bin). Only 15 distinct ordered (prev, key) pairs
 * occur per walk.
 * Rule (mode 3), per run (the runs of mode 1: walk entry / exit and the group calls 0x420510 / 0x42A870 break them), once the run is
 * STEADY (>= 2 real setups since it opened: the first setup of a walk is not idempotent, see the mode 1 note; the second is kept real
 * as before):
 *   same key as the previous setup (real, skipped or replayed)   -> skip (mode 1's rule; the replay / skip left the post-state of a real setup)
 *   memo entry for (previous key, key) in this run                -> REPLAY: its EFFECTIVE device calls (below) are made through the same
 *                                                                   front-end methods, the recorded guest dwords are stored, the registers
 *                                                                   replayed
 *   otherwise                                                     -> real setup, RECORDED as the entry for (previous key, key)
 * Recording: the `after` hook of the COM dispatcher (sa2v_com.h; chained to the backend's own, e.g. the host recorder) is installed on
 * the D3D9 types for the duration of the real setup, so every device call it makes is seen (on the Vita the hook makes the calls take
 * the locked dispatcher, as the recorder does on the host). A call is EFFECTIVE when the front end's own counters say it changed
 * something (stats.sets / sets_redundant, COUNT_SET in sa2v_d3d9.c: every setter is compare-and-set; a redundant call changes no
 * front-end state, dirty mask or pmerge batch, only those counters and resolve caches). Effective calls must be plain-argument setters
 * (SetRenderState 57, SetTexture 65, SetSamplerState 69, SetVertexDeclaration 87, SetVertexShader 92, SetStreamSource 100,
 * SetIndices 104, SetPixelShader 107: values and object addresses, nothing read through a pointer); an effective constant upload
 * (94 / 109: data behind a guest pointer, e.g. a stack buffer the chain rebuilt) or any other call makes the entry NOT replayable
 * (the real setup runs at every such transition, as in mode 1). Guest memory: the mode 2 ranges (pb_ranges) are snapshotted before
 * and after; the dwords that changed are the entry's diff (<= PB_MAXD, else not replayable).
 * Exactness (argument; proof = mode 4 on hardware + the host stream compares): the chain is deterministic in its inputs: the key,
 * its own guest caches inside the ranges (which hold the previous setup's post-state f(prev) when the run is steady: every setup
 * writes the same cache fields, mode 2's listing) and globals the walk never writes. So with the same (prev, key) in the same run it
 * makes the same device calls with the same arguments, writes the same values and returns the same registers as when the entry was
 * recorded; the front end's redundant calls have no effect, the effective ones are repeated through the same functions on the same
 * front-end pre-state (f(prev) for every field the chain sets; the draw path between setups touches other fields only), so the
 * front-end post-state, dirty masks and pmerge batch closes are the same; the ranges' pre-state equals the recorded pre-state in every
 * dword the chain writes, so storing the recorded post values gives the recorded post-state. The memo is cleared at every run break
 * (the group calls change constants the chain re-sets), so nothing recorded under other globals is ever replayed.
 * Mode 4 (verify, host and hardware): every setup runs the real chain; where mode 3 would skip, mode 2's check runs (state / guest /
 * registers unchanged); where it would replay, the real chain is captured and compared with the entry: the effective-call list
 * (type, slot, object, arguments, result), the set of changed dwords with their values, the registers; where it would record, it
 * records. Counters in the PARTBATCH line: rep (replayed) rec (recorded) fb (fallback: no replayable entry) | verify rep N
 * rep_calls_bad rep_guest_bad rep_reg_bad; fallback split: nomemo (first sighting at K 1), norep (entry not replayable), call (replay
 * check failed), wait (sighting below K or K 0: counted in the PARTBATCH memo line). Live A/B "part_batch" 0/1/3 (frame boundary: no run open). Host mutants SA2V_PB_MUT:
 * 5 = the entry's effective calls dropped at replay (verify: rep_calls_bad; stream: differs), 6 = the diff's first value + 1
 * (rep_guest_bad), 7 = the previous key ignored in the lookup (an experiment: entry by key only). */
#define PB_MAXE 64      /* memo entries per run */
#define PB_MAXC 12      /* effective calls per entry */
#define PB_MAXD 48      /* changed dwords per entry */
#define PB_CAPC 40      /* calls captured per setup */
#define PB_MAXA 8       /* argument dwords kept per call */
typedef struct { uint8_t type, slot, argc, eff; uint32_t self, ret, caller, args[PB_MAXA]; } pb_call;
typedef struct { pb_key prev, cur; uint32_t h; uint16_t seen, hits; uint8_t rec, ncalls, ndiff, ok; uint32_t eax, ecx, edx; uint16_t sw; pb_call c[PB_MAXC]; uint16_t dr[PB_MAXD]; uint16_t doff[PB_MAXD]; uint32_t dval[PB_MAXD]; } pb_entry;
static pb_entry pb_tab[PB_MAXE]; static unsigned pb_ntab;
static struct { pb_call c[PB_CAPC]; unsigned n, over, unknown; uint32_t sets0, red0; int on; void (*old[SA2V_T_COUNT])(sa2v_com *, sa2v_com_obj *, unsigned, const sa2v_com_method *, const uint32_t *, uint32_t); sa2v_d3d9 *d; } pb_cap;
static struct { uint32_t nreal; uint32_t rep, rec, fb, fb_nomemo, fb_norep, fb_call, v_rep, v_calls, v_guest, v_reg, v_unk, tabfull, ent, fb_wait, hist[10], dh[10]; unsigned k, kchg; int kforce; } pb3 = { .k = 1u, .kforce = -1 };
static void pb_cap_hook(sa2v_com *com, sa2v_com_obj *o, unsigned slot, const sa2v_com_method *m, const uint32_t *args, uint32_t r) {
    sa2v_d3d9 *d = pb_cap.d;
    for (unsigned k = 0; k < SA2V_T_COUNT; k++) if (d->ty[k] == (int)o->type) { if (pb_cap.old[k]) pb_cap.old[k](com, o, slot, m, args, r); break; }   /* the backend's hook (host recorder) first */
    const uint32_t ds = d->stats.sets - pb_cap.sets0, dr = d->stats.sets_redundant - pb_cap.red0;
    pb_cap.sets0 = d->stats.sets; pb_cap.red0 = d->stats.sets_redundant;
    if (pb_cap.n >= PB_CAPC) { pb_cap.over++; return; }
    pb_call *c = &pb_cap.c[pb_cap.n++];
    c->type = (uint8_t)o->type; c->slot = (uint8_t)slot; c->argc = (uint8_t)(m->argc > PB_MAXA ? PB_MAXA : m->argc); c->self = o->addr; c->ret = r; c->caller = d->rt->cur_caller;
    for (unsigned i = 0; i < PB_MAXA; i++) c->args[i] = i < m->argc ? args[i] : 0;
    if (m->argc > PB_MAXA) pb_cap.over++;
    c->eff = ds == 0 ? 2 : (dr < ds ? 1 : 0);   /* 2 = not a counted setter (unknown effect) */
}
static void pb_cap_begin(sa2v_d3d9 *d) {
    pb_cap.d = d; pb_cap.n = 0; pb_cap.over = 0; pb_cap.sets0 = d->stats.sets; pb_cap.red0 = d->stats.sets_redundant; pb_cap.on = 1;
    for (unsigned k = 0; k < SA2V_T_COUNT; k++) if (d->ty[k] >= 0) { pb_cap.old[k] = d->com->after[d->ty[k]]; d->com->after[d->ty[k]] = pb_cap_hook; }
}
static void pb_cap_end(sa2v_d3d9 *d) {
    for (unsigned k = 0; k < SA2V_T_COUNT; k++) if (d->ty[k] >= 0) d->com->after[d->ty[k]] = pb_cap.old[k];
    pb_cap.on = 0;
}
static int pb_slot_plain(unsigned type, unsigned slot, const sa2v_d3d9 *d) {
    if ((int)type != d->ty[SA2V_T_DEVICE]) return 0;
    return slot == 57u || slot == 65u || slot == 69u || slot == 87u || slot == 92u || slot == 100u || slot == 104u || slot == 107u;
}
/* the captured calls -> the entry's effective list; 0 when the entry cannot be replayed */
static int pb_cap_fold(pb_entry *e, const sa2v_d3d9 *d) {
    e->ncalls = 0; if (pb_cap.over) return 0;
    for (unsigned i = 0; i < pb_cap.n; i++) {
        const pb_call *c = &pb_cap.c[i];
        if (c->eff == 0) continue;
        if (c->eff == 2 || !pb_slot_plain(c->type, c->slot, d) || c->ret != 0) return 0;
        if (e->ncalls >= PB_MAXC) return 0;
        e->c[e->ncalls++] = *c;
    }
    return 1;
}
/* the ranges' changed dwords (pre in pb_g0) -> e->dr/doff/dval; 0 when more than PB_MAXD */
extern int sa2v_pdraw_job;
static int pb_diff_fold(pb_entry *e, const u8 *g, uint32_t r[PB_NR][2]) {
    unsigned o = 0; e->ndiff = 0;
    const int blk = sa2v_pdraw_job != 0;
    for (unsigned i = 0; i < PB_NR; i++) {
        if (r[i][0]) for (unsigned j = 0; j < r[i][1];) {
            /* pdraw_job (sa2v_pdrawjob.inc) also turns on the blockwise scan: an aligned 32-byte block with no changed dword is skipped
             * with one test (OR of the XORs); a block with a change, and the tail, go dword by dword: the same list in the same order */
            if (blk && j + 32u <= r[i][1]) {
                const u8 *pa = pb_g0 + o + j, *pg = g + r[i][0] + j;
                const uint32_t x = (rd32(pa) ^ rd32(pg)) | (rd32(pa + 4) ^ rd32(pg + 4)) | (rd32(pa + 8) ^ rd32(pg + 8)) | (rd32(pa + 12) ^ rd32(pg + 12)) |
                                   (rd32(pa + 16) ^ rd32(pg + 16)) | (rd32(pa + 20) ^ rd32(pg + 20)) | (rd32(pa + 24) ^ rd32(pg + 24)) | (rd32(pa + 28) ^ rd32(pg + 28));
                if (!x) { j += 32u; continue; }
            }
            const unsigned je = (blk && j + 32u <= r[i][1]) ? j + 32u : r[i][1];
            for (; j < je; j += 4) {
                const uint32_t a = rd32(pb_g0 + o + j), b = rd32(g + r[i][0] + j);
                if (a != b) { if (e->ndiff >= PB_MAXD) return 0; e->dr[e->ndiff] = (uint16_t)i; e->doff[e->ndiff] = (uint16_t)j; e->dval[e->ndiff] = b; e->ndiff++; }
            }
        }
        o += r[i][1];
    }
    return 1;
}
/* (prev, cur) -> a 32-bit hash compared before the keys (the memo is scanned at every transition: on Final Chase ~50 per run) */
static uint32_t pb_hash(const pb_key *prev, const pb_key *cur) {
    const uint32_t *a = (const uint32_t *)prev, *b = (const uint32_t *)cur; uint32_t h = 0x9E3779B9u;
    for (unsigned i = 0; i < sizeof *cur / 4u; i++) { h = (h ^ a[i]) * 0x01000193u; h = (h ^ b[i]) * 0x01000193u; }
    return h;
}
static pb_entry *pb_find(const pb_key *prev, const pb_key *cur, uint32_t h) {
    for (unsigned i = 0; i < pb_ntab; i++) {
        pb_entry *e = &pb_tab[i];
        if (pb_mut == 7) { if (memcmp(&e->cur, cur, sizeof *cur) == 0) return e; continue; }
        if (e->h == h && memcmp(&e->cur, cur, sizeof *cur) == 0 && memcmp(&e->prev, prev, sizeof *prev) == 0) return e;
    }
    return NULL;
}
/* Recording gate (partbatch3, 2026-10-31; the Vita stage 40 regression: job 21055, CPU +0.85 ms with 16 recordings per frame and
 * 1.3 replays per entry). A recording costs R ~ 3-3.5 real setups on the Vita (the `after` hook sends the chain's ~20 device calls
 * through the LOCKED dispatcher, plus the 9.3 KB range snapshot + diff); a replay saves one real setup S minus ~0.1 S. It pays only
 * when the entry is replayed >= 4 times in its run: on Aquatic Mine every entry is (8+ replays), on Final Chase 1 % are (host
 * histogram build/partbatch3/base_timing.txt: sightings per (prev, key) pair per run 1: 39 %, 2: 37 %, 3: 18 %, 4: 5 %, 5+: 1 %).
 * So every transition gets a table entry that COUNTS its sightings in the run (no capture: a plain real setup), and the chain is
 * captured at the K-th sighting only, K chosen at every run break from the decayed sightings histogram of the previous runs (x15/16
 * per run) by the modelled gain g(K) = 0.9 * sum_{n>K} (n-K) h[n] - 3.5 * sum_{n>=K} h[n] over K in 1..3; K = 0 (never record) when
 * no K gains. K = 1 until the first histogram exists, so a scene like Aquatic Mine keeps all its replays except the warm-up. Final
 * Chase settles at K = 0 within ~2 runs: mode 3 there = mode 1 + the steady-run skip rule (verified by mode 4 as before), no
 * recording cost. Exactness is unchanged: an entry is replayable only after its capture, the K-th sighting runs the real chain
 * exactly as the first did; sightings are a heuristic for WHEN to capture, never for what to replay. Host env SA2V_PB_K=n forces
 * K (n = 0 never, 1..3), used to exercise mode 4 on entries captured at the 2nd / 3rd sighting. */
static void pb3_pick_k(void) {
    uint32_t tot = 0; for (unsigned n = 1; n < 10; n++) tot += pb3.dh[n];
    if (pb3.kforce >= 0) { pb3.k = (unsigned)pb3.kforce; return; }
    if (!tot) { pb3.k = 1u; return; }
    unsigned best = 0; int64_t bg = 0;
    for (unsigned K = 1; K <= 3; K++) {
        int64_t g = 0;
        for (unsigned n = 1; n < 10; n++) { const unsigned nn = n == 9 ? 12u : n; if (nn >= K) g -= 35 * (int64_t)pb3.dh[n]; if (nn > K) g += 9 * (int64_t)(nn - K) * (int64_t)pb3.dh[n]; }
        if (g > bg) { bg = g; best = K; }
    }
    if (best != pb3.k) pb3.kchg++;
    pb3.k = best;
}
static void pb3_break(void) {
    for (unsigned n = 1; n < 10; n++) pb3.dh[n] -= pb3.dh[n] >> 4;
    for (unsigned i = 0; i < pb_ntab; i++) { const unsigned n = pb_tab[i].seen > 9u ? 9u : pb_tab[i].seen; pb3.hist[n]++; pb3.dh[n] += 16u; }   /* sightings per entry per run */
    pb3.ent += pb_ntab; pb_ntab = 0; pb3.nreal = 0;
    pb3_pick_k();
}
/* one replayed device call (as sa2v_chunkdraw.c's com_direct: own-core mode only unlocked methods without the lock; else the locked
 * dispatcher's bookkeeping and `after` hook). Returns 0 when the call cannot be made this way (the caller falls back to the real chain). */
extern uint64_t (*sa2v_glue_clock)(void);
extern volatile uint32_t sa2v_cur_fn;
static int pb_call_check(sa2v_rt *rt, sa2v_com *c, const u8 *g, const pb_call *k) {
    if (k->type >= SA2V_COM_TYPES || k->slot >= SA2V_COM_SLOTS) return 0;
    const struct sa2v_com_fast *f = &c->fast[k->type][k->slot];
    if (!f->fn || f->argoff != 8u || f->argc != k->argc || f->ret64) return 0;
    const int own = rt->hooks.rt_enter != NULL;
    if (own && (!f->unlocked || sa2v_com_unlocked_off || c->after[k->type])) return 0;
    sa2v_com_obj *o = sa2v_com_lookup_inline(c, k->self);
    if (!o || o->type != k->type || rd32(g + k->self + 4u) != SA2V_COM_TAG) return 0;
    return 1;
}
static uint32_t pb_call_do(sa2v_rt *rt, sa2v_com *c, u8 *s, u8 *g, const pb_call *k) {
    struct sa2v_com_fast *f = &c->fast[k->type][k->slot];
    sa2v_com_obj *o = sa2v_com_lookup_inline(c, k->self);
    const uint32_t target = sa2v_com_thunk_addr(k->type, k->slot);
    const int own = rt->hooks.rt_enter != NULL;
    uint32_t res;
    sa2v_cur_fn = target;
    if (own) { res = f->fn(rt, o, k->args); }
    else {
        rt->mem = g; rt->cur_slot = target;
        void *saved = rt->state; rt->state = s; rt->cur_caller = k->caller;
        c->calls++; f->n++; c->ret_hi = 0;
        res = f->fn(rt, o, k->args);
        if (c->after[k->type] && !rt->trapped) c->after[k->type](c, o, k->slot, c->mcache[k->type][k->slot], k->args, res);
        rt->state = saved;
    }
    return res;
}
static sa2v_rt *pb_rt(void) { sa2v_rt *rt = sa2v_rt_current(); if (!rt && &g_rtp) rt = g_rtp; return rt; }
/* mode 3: replay entry e (all checks passed). Registers as the skip path. */
static void pb_replay(pb_entry *e, u8 *s, u8 *g, sa2v_d3d9 *d, sa2v_rt *rt, sa2v_com *c) {
    uint32_t r[PB_NR][2]; pb_ranges(g, r);
    if (pb_mut != 5) for (unsigned i = 0; i < e->ncalls; i++) { pb_call_do(rt, c, s, g, &e->c[i]); if (rt->trapped) return; }
    for (unsigned i = 0; i < e->ndiff; i++) { const uint32_t base = r[e->dr[i]][0]; if (base) wr32(g + base + e->doff[i], e->dval[i] + (pb_mut == 6 && i == 0 ? 1u : 0u)); }
    const uint32_t esp = rd32(s + N_ESP);
    wr32(s + N_EAX, e->eax); wr32(s + N_ECX, e->ecx); wr32(s + N_EDX, e->edx); memcpy(s + N_SW, &e->sw, 2); wr32(s + N_ESP, esp + 4u);
    (void)d;
}
/* mode 4: the real chain captured; compared with entry e */
static void pb_verify_rep(pb_entry *e, u8 *s, uint32_t pc, u8 *g, sa2v_d3d9 *d) {
    uint32_t r[PB_NR][2]; pb_ranges(g, r); unsigned o = 0;
    { unsigned t = 0; for (unsigned i = 0; i < PB_NR; i++) t += r[i][1]; if (t > PB_GBYTES) { pb.nodev++; nat_491160(s, pc, g); return; } }
    for (unsigned i = 0; i < PB_NR; i++) { if (r[i][0]) memcpy(pb_g0 + o, g + r[i][0], r[i][1]); o += r[i][1]; }
    pb_cap_begin(d); nat_491160(s, pc, g); pb_cap_end(d);
    pb3.v_rep++;
    static pb_entry t; memset(&t, 0, sizeof t);
    int bad = 0;
    if (!pb_cap_fold(&t, d)) bad = 1;
    else if (t.ncalls != e->ncalls || (pb_mut == 5 && e->ncalls)) bad = 1;
    else for (unsigned i = 0; i < e->ncalls; i++) {
        const pb_call *a = &e->c[i], *b = &t.c[i];
        if (a->type != b->type || a->slot != b->slot || a->argc != b->argc || a->self != b->self || a->ret != b->ret || memcmp(a->args, b->args, sizeof a->args) != 0) { bad = 1; break; }
    }
    if (bad) {
        pb3.v_calls++;
#if !defined(__arm__)
        if (pb3.v_calls <= 3 && getenv("SA2V_PB_DBG")) { printf("PARTBATCH dbg rep_calls_bad #%u walk %u: entry %u calls, real %u (cap n %u over %u)", (unsigned)pb3.v_calls, (unsigned)pn_cnt.draw, e->ncalls, t.ncalls, pb_cap.n, pb_cap.over);
            for (unsigned i = 0; i < pb_cap.n; i++) printf(" [%u:%u eff %u a0 %x a1 %x]", pb_cap.c[i].type, pb_cap.c[i].slot, pb_cap.c[i].eff, pb_cap.c[i].args[0], pb_cap.c[i].args[1]);
            printf("\n"); fflush(stdout); }
#endif
    }
    int gbad = 0;
    if (!pb_diff_fold(&t, g, r)) gbad = 1;
    else if (t.ndiff != e->ndiff) gbad = 1;
    else for (unsigned i = 0; i < e->ndiff; i++) if (t.dr[i] != e->dr[i] || t.doff[i] != e->doff[i] || t.dval[i] != e->dval[i] + (pb_mut == 6 && i == 0 ? 1u : 0u)) { gbad = 1; break; }
    if (gbad) {
        pb3.v_guest++;
#if !defined(__arm__)
        if (pb3.v_guest <= 3 && getenv("SA2V_PB_DBG")) { printf("PARTBATCH dbg rep_guest_bad #%u walk %u: entry %u dwords, real %u:", (unsigned)pb3.v_guest, (unsigned)pn_cnt.draw, e->ndiff, t.ndiff);
            for (unsigned i = 0; i < e->ndiff && i < 8; i++) printf(" e[r%u+%x=%08x]", e->dr[i], e->doff[i], e->dval[i]);
            for (unsigned i = 0; i < t.ndiff && i < 8; i++) printf(" t[r%u+%x=%08x]", t.dr[i], t.doff[i], t.dval[i]);
            printf("\n"); fflush(stdout); }
#endif
    }
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    if (rd32(s + N_EAX) != e->eax || rd32(s + N_ECX) != e->ecx || rd32(s + N_EDX) != e->edx || sw != e->sw) pb3.v_reg++;
}
/* the per-particle setup entry under part_batch (sub_491160's wrapper calls it when the native walk is on) */
static void *pb_setup3(void *state, uint32_t pc, void *memory, sa2v_d3d9 *d, const pb_key *k, int same) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const int verify = sa2v_part_batch == 4, steady = pb.open && pb3.nreal >= 2u;
    if (steady && same) {
        if (verify) { pb_verify(s, pc, g, d); return memory; }
        const uint32_t esp = rd32(s + N_ESP);
        wr32(s + N_EAX, pb.eax); wr32(s + N_ECX, pb.ecx); wr32(s + N_EDX, pb.edx);
        memcpy(s + N_SW, &pb.sw, 2); wr32(s + N_ESP, esp + 4u);
        pb.skipped++;
        return memory;
    }
    sa2v_rt *rt = pb_rt(); sa2v_com *c = rt ? (sa2v_com *)rt->com : NULL;
    if (steady && c) {
        const uint32_t h = pb_hash(&pb.key, k);
        pb_entry *e = pb_find(&pb.key, k, h);
        if (e) e->seen++;
        else if (pb_ntab < PB_MAXE) { e = &pb_tab[pb_ntab++]; memset(e, 0, sizeof *e); e->prev = pb.key; e->cur = *k; e->h = h; e->seen = 1u; }
        else pb3.tabfull++;
        if (e && e->ok) {
            int ok = !rt->trapped && !rt->trace && !sa2v_glue_clock;
            for (unsigned i = 0; ok && i < e->ncalls; i++) ok = pb_call_check(rt, c, g, &e->c[i]);
            if (ok) {
                if (verify) { pb_verify_rep(e, s, pc, g, d); }
                else { pb_replay(e, s, g, d, rt, c); pb3.rep++; }
                e->hits++;
                pb.key = *k; pb.eax = e->eax; pb.ecx = e->ecx; pb.edx = e->edx; pb.sw = e->sw;
                return memory;
            }
            pb3.fb_call++;
        } else if (e && e->rec) pb3.fb_norep++; else if (e && (!pb3.k || e->seen < pb3.k)) pb3.fb_wait++; else pb3.fb_nomemo++;
        pb3.fb++;
        /* real setup, captured as the entry for (pb.key, k) at its K-th sighting (gate above) */
        if (e && !e->rec && pb3.k && e->seen >= pb3.k) {
            uint32_t r[PB_NR][2]; pb_ranges(g, r); unsigned o = 0, t = 0;
            for (unsigned i = 0; i < PB_NR; i++) t += r[i][1];
            if (t <= PB_GBYTES) {
                for (unsigned i = 0; i < PB_NR; i++) { if (r[i][0]) memcpy(pb_g0 + o, g + r[i][0], r[i][1]); o += r[i][1]; }
                pb_entry *n = e; n->rec = 1u;
                pb_cap_begin(d); nat_491160(s, pc, g); pb_cap_end(d);
                n->ok = pb_cap_fold(n, d) && pb_diff_fold(n, g, r) && !rt->trapped;
                n->eax = rd32(s + N_EAX); n->ecx = rd32(s + N_ECX); n->edx = rd32(s + N_EDX); memcpy(&n->sw, s + N_SW, 2);
                pb3.rec++;
#if !defined(__arm__)
                {   /* host census for the native setup tail (native-mt J, docs/NATIVE_MT.md s.13.3; env SA2V_PB_DUMP=n entries): what a recorded transition really does */
                    static int dmp = -1; static unsigned ndmp; if (dmp < 0) dmp = getenv("SA2V_PB_DUMP") ? atoi(getenv("SA2V_PB_DUMP")) : 0;
                    if (dmp > 0 && ndmp < (unsigned)dmp) { ndmp++;
                        printf("PBDUMP w %u ok %u prev r8 %08x t0 %08x t18 %08x t1c %08x rc %08x r18 %08x arg %u | cur r8 %08x t0 %08x t18 %08x t1c %08x rc %08x r18 %08x arg %u | captured %u calls %u:", (unsigned)pn_cnt.draw, n->ok,
                               n->prev.r8, n->prev.t0, n->prev.t18, n->prev.t1c, n->prev.rc, n->prev.r18, n->prev.arg, n->cur.r8, n->cur.t0, n->cur.t18, n->cur.t1c, n->cur.rc, n->cur.r18, n->cur.arg, pb_cap.n, n->ncalls);
                        for (unsigned i = 0; i < pb_cap.n; i++) { const pb_call *c_ = &pb_cap.c[i]; printf(" %s%u(%x,%x,%x)@%x", c_->eff == 1 ? "E" : c_->eff == 2 ? "U" : "r", c_->slot, c_->args[0], c_->args[1], c_->args[2], c_->caller); }
                        printf(" | diffs %u:", n->ndiff);
                        for (unsigned i = 0; i < n->ndiff; i++) printf(" r%u[%08x]+%x=%08x", n->dr[i], r[n->dr[i]][0], n->doff[i], n->dval[i]);
                        printf("\n"); }
                }
#endif
                goto done_real;
            }
        }
    }
    nat_491160(s, pc, g);
done_real:
    pb3.nreal++;
    pb.same = same ? pb.same + 1u : 1u;
    pb.key = *k; pb.eax = rd32(s + N_EAX); pb.ecx = rd32(s + N_ECX); pb.edx = rd32(s + N_EDX); memcpy(&pb.sw, s + N_SW, 2);
    if (!pb.open) { pb.open = 1; pb.runs++; }
    pb.setups++;
    return memory;
}
static void *pb_setup(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory; sa2v_d3d9 *d = pb_dev();
    if (!d) { pb.nodev++; pb.open = 0; return nat_491160(state, pc, memory); }
    pb_key k; pb_take_key(&k, s, g, d);
    const int same = pb.open && memcmp(&k, &pb.key, sizeof k) == 0;
#if !defined(__arm__)
    { extern int ne_trace; if (ne_trace) fprintf(stderr, "NETR%s w %u arg %u r8 %08x rc %08x same %d nreal %u skip %d\n", "P", (unsigned)pn_cnt.draw, k.arg, k.r8, k.rc, same, pb3.nreal, (int)(same && pb.open && pb3.nreal >= 2u)); }
    { extern int pb_seqw; const int seqw = pb_seqw;
      if (seqw >= 0 && (int)pn_cnt.draw >= seqw && (int)pn_cnt.draw < seqw + 3)
          printf("PBSEQ walk %u arg %x m38 %x rec %x r8 %x rc %x r18 %x t0 %x t18 %x t1c %x same %d\n", (unsigned)pn_cnt.draw, k.arg, k.m38, k.rec, k.r8, k.rc, k.r18, k.t0, k.t18, k.t1c, same), fflush(stdout); }
#endif
    if (sa2v_part_batch >= 3) return pb_setup3(state, pc, memory, d, &k, same);
    if ((same && pb.same >= 2u) || (pb_mut == 4 && pb.setups)) {
        if (sa2v_part_batch == 2) { pb_verify(s, pc, g, d); return memory; }
        const uint32_t esp = rd32(s + N_ESP);
        wr32(s + N_EAX, pb.eax + (pb_mut == 3 ? 1u : 0u)); wr32(s + N_ECX, pb.ecx); wr32(s + N_EDX, pb.edx);
        memcpy(s + N_SW, &pb.sw, 2); wr32(s + N_ESP, esp + 4u);   /* as the chain's final `ret` leaves it */
        pb.skipped++;
        return memory;
    }
    nat_491160(state, pc, memory);
    pb.same = same ? pb.same + 1u : 1u;
    pb.key = k; pb.eax = rd32(s + N_EAX); pb.ecx = rd32(s + N_ECX); pb.edx = rd32(s + N_EDX); memcpy(&pb.sw, s + N_SW, 2);
    if (!pb.open) { pb.open = 1; pb.runs++; }
    pb.setups++;
    return memory;
}
void sa2v_partbatch_dump(void (*out)(const char *)) {
    if (!sa2v_part_batch && !pb.setups && !pb.skipped && !pb_outwalk) return;
    char b[420];
    snprintf(b, sizeof b, "PARTBATCH mode %d (particle_nat %d): setups %u skipped %u runs %u breaks %u nodev %u | verify %u state_bad %u guest_bad %u (first r%d+%u) reg_bad %u gen_bad %u | rep %u rec %u fb %u (nomemo %u norep %u call %u full %u) verify rep %u rep_calls_bad %u rep_guest_bad %u rep_reg_bad %u outwalk %u",
             sa2v_part_batch, sa2v_particle_nat, (unsigned)pb.setups, (unsigned)pb.skipped, (unsigned)pb.runs, (unsigned)pb.breaks, (unsigned)pb.nodev,
             (unsigned)pb.verified, (unsigned)pb.v_state, (unsigned)pb.v_guest, pb.first_r, pb.first_off, (unsigned)pb.v_reg, (unsigned)pb.v_gen,
             (unsigned)pb3.rep, (unsigned)pb3.rec, (unsigned)pb3.fb, (unsigned)pb3.fb_nomemo, (unsigned)pb3.fb_norep, (unsigned)pb3.fb_call, (unsigned)pb3.tabfull,
             (unsigned)pb3.v_rep, (unsigned)pb3.v_calls, (unsigned)pb3.v_guest, (unsigned)pb3.v_reg, (unsigned)pb_outwalk);
    out(b);
    if (sa2v_part_batch >= 3) {
        snprintf(b, sizeof b, "PARTBATCH memo: entries %u wait %u K %u (changes %u) sightings-per-entry-per-run 1:%u 2:%u 3:%u 4:%u 5:%u 6:%u 7:%u 8:%u 9+:%u",
                 (unsigned)pb3.ent, (unsigned)pb3.fb_wait, pb3.k, pb3.kchg, (unsigned)pb3.hist[1], (unsigned)pb3.hist[2], (unsigned)pb3.hist[3], (unsigned)pb3.hist[4],
                 (unsigned)pb3.hist[5], (unsigned)pb3.hist[6], (unsigned)pb3.hist[7], (unsigned)pb3.hist[8], (unsigned)pb3.hist[9]);
        out(b);
    }
}
#if !defined(__arm__)
int pb_mut_set(int v) { pb_mut = v; return v; }
int pb_k_force(int v) { pb3.kforce = v; pb3.k = v < 0 ? 1u : (unsigned)v; return v; }
int pb_seqw = -1;
#endif
#include "sa2v_partjob.inc"    /* part_job: the task main as a worker job (run.cfg part_job=) */
#include "sa2v_pdrawjob.inc"   /* pdraw_job: the draw walk's quad builder computed ahead on the worker (run.cfg pdraw_job=) */
#include "sa2v_neenv.inc"   /* ne_env: draw coalescing in the env quad builders (run.cfg ne_env=) */
#include "sa2v_neptcl.inc"   /* ne_ptcl: the native sprite-particle draw pass (run.cfg ne_ptcl=) */
#include "sa2v_envpart_gen.h"   /* env_part natives 0x491600 / 0x491830 (tools/partnat/gen_env.sh) */
#include "sa2v_efxnat_gen.h"    /* efx_nat native 0x41E650 (tools/partnat/gen_efx.sh) */

/* ==== generated by tools/partnat/gen.sh (x86c bodies + wrappers); everything below this line is regenerated ==== */
static inline __attribute__((always_inline)) void body_491be0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    const int m_ = sa2v_particle_nat;
    const int ft_ = sa2v_part_ftol; pn_ftol_main += (uint32_t)(ft_ != 0);   /* part_ftol: read once per task-main call */
    L_491be0: COVX(0x491be0);
    /* 491be0 jmp 0x492190 */
    goto L_492190;
    L_492190: COVX(0x492190);
    /* 492190 sub esp, 0x8 */
    const uint32_t t0 = (uint32_t)(esp - 0x8u);
    const uint32_t t1 = esp;
    esp = t0;
    /* 492193 cmp byte ptr [0x174aff7], 0x0 */
    const uint32_t t2 = (uint32_t)g[(uint32_t)(0x174aff7u)];
    const uint32_t t3 = 0x0u;
    /* 49219a mov eax, dword ptr [0x1a5a3b4] */
    eax = rd32(g + (uint32_t)(0x1a5a3b4u));
    /* 49219f push ebx */
    const uint32_t t4 = ebx;
    esp -= 4; wr32(gp(g, esp), t4);
    /* 4921a0 push ebp */
    const uint32_t t5 = ebp;
    esp -= 4; wr32(gp(g, esp), t5);
    /* 4921a1 push esi */
    const uint32_t t6 = esi;
    esp -= 4; wr32(gp(g, esp), t6);
    /* 4921a2 push edi */
    const uint32_t t7 = edi;
    esp -= 4; wr32(gp(g, esp), t7);
    /* 4921a3 mov ebp, eax */
    ebp = eax;
    /* 4921a5 mov dword ptr [esp + 0x10], 0x0 */
    wr32((gp(g, esp) + 0x10), 0x0u);
    /* 4921ad je 0x49229b */
    if ((uint8_t)t2 == (uint8_t)t3) {
    fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
    goto L_49229b;
    }
    fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
    goto L_4921b3;
    L_49229b: COVX(0x49229b);
    /* 49229b test eax, eax */
    const uint32_t t8 = (eax & eax);
    /* 49229d je 0x492380 */
    if (t8 == 0) {
    fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
    goto L_492380;
    }
    fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
    goto L_4922a3;
    L_4921b3: COVX(0x4921b3);
    /* 4921b3 test eax, eax */
    const uint32_t t9 = (eax & eax);
    /* 4921b5 je 0x492380 */
    if (t9 == 0) {
    fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
    goto L_492380;
    }
    fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
    goto L_4921bb;
    L_492380: COVX(0x492380);
    /* 492380 pop edi */
    const uint32_t t10 = rd32(gp(g, esp));
    esp += 4;
    edi = t10;
    /* 492381 pop esi */
    const uint32_t t11 = rd32(gp(g, esp));
    esp += 4;
    esi = t11;
    /* 492382 pop ebp */
    const uint32_t t12 = rd32(gp(g, esp));
    esp += 4;
    ebp = t12;
    /* 492383 pop ebx */
    const uint32_t t13 = rd32(gp(g, esp));
    esp += 4;
    ebx = t13;
    /* 492384 add esp, 0x8 */
    const uint32_t t14 = (uint32_t)(esp + 0x8u);
    esp = t14;
    /* 492387 ret  */
    esp += 4;
    goto out;
    L_4922a3: COVX(0x4922a3);
    /* 4922a3 mov esi, dword ptr [ebp + 0x30] */
    esi = rd32((gp(g, ebp) + 0x30));
    /* 4922a6 mov eax, dword ptr [ebp + 0x20] */
    eax = rd32((gp(g, ebp) + 0x20));
    /* 4922a9 xor ebx, ebx */
    ebx = 0u;
    /* 4922ab mov dword ptr [esp + 0x14], eax */
    wr32((gp(g, esp) + 0x14), eax);
    /* 4922af test esi, esi */
    const uint32_t t15 = (esi & esi);
    /* 4922b1 je 0x492350 */
    if (t15 == 0) {
    fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
    goto L_492350;
    }
    fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
    goto L_4922b7;
    L_4921bb: COVX(0x4921bb);
    /* 4921bb jmp 0x4921c0 */
    goto L_4921c0;
    L_492350: COVX(0x492350);
    /* 492350 cmp dword ptr [ebp + 0x30], 0x0 */
    const uint32_t t16 = rd32((gp(g, ebp) + 0x30));
    const uint32_t t17 = 0x0u;
    /* 492354 je 0x49235c */
    if (t16 == t17) {
    fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
    goto L_49235c;
    }
    fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
    goto L_492356;
    L_4922b7: COVX(0x4922b7);
    /* 4922b7 jmp 0x4922c0 */
    goto L_4922c0;
    L_4921c0: COVX(0x4921c0);
    /* 4921c0 mov esi, dword ptr [ebp + 0x30] */
    esi = rd32((gp(g, ebp) + 0x30));
    /* 4921c3 mov eax, dword ptr [ebp + 0x20] */
    eax = rd32((gp(g, ebp) + 0x20));
    /* 4921c6 xor ebx, ebx */
    ebx = 0u;
    /* 4921c8 mov dword ptr [esp + 0x14], eax */
    wr32((gp(g, esp) + 0x14), eax);
    /* 4921cc test esi, esi */
    const uint32_t t18 = (esi & esi);
    /* 4921ce je 0x492263 */
    if (t18 == 0) {
    fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
    goto L_492263;
    }
    fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
    goto L_4921d4;
    L_49235c: COVX(0x49235c);
    /* 49235c mov eax, dword ptr [esp + 0x10] */
    eax = rd32((gp(g, esp) + 0x10));
    /* 492360 test eax, eax */
    const uint32_t t19 = (eax & eax);
    /* 492362 je 0x49236c */
    if (t19 == 0) {
    fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
    goto L_49236c;
    }
    fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
    goto L_492364;
    L_492356: COVX(0x492356);
    /* 492356 mov dword ptr [esp + 0x10], ebp */
    wr32((gp(g, esp) + 0x10), ebp);
    /* 49235a jmp 0x492375 */
    goto L_492375;
    L_4922c0: COVX(0x4922c0);
    /* 4922c0 fld dword ptr [0x8af004] */
    const double t20 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 4922c6 fcomp dword ptr [esi + 0x18] */
    const unsigned t21 = cmpcc(t20, (double)ldf((gp(g, esi) + 0x18)));
    /* 4922c9 fnstsw ax */
    ax_sw = X86C_FNSTSW(t21, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4922cb test ah, 0x41 */
    /* 4922ce je 0x4922e4 */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    goto L_4922e4;
    }
    goto L_4922d0;
    L_492263: COVX(0x492263);
    /* 492263 cmp dword ptr [ebp + 0x30], 0x0 */
    const uint32_t t22 = rd32((gp(g, ebp) + 0x30));
    const uint32_t t23 = 0x0u;
    /* 492267 je 0x49226f */
    if (t22 == t23) {
    fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
    goto L_49226f;
    }
    fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
    goto L_492269;
    L_4921d4: COVX(0x4921d4);
    /* 4921d4 fld dword ptr [0x8af004] */
    const double t24 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 4921da fcomp dword ptr [esi + 0x18] */
    const unsigned t25 = cmpcc(t24, (double)ldf((gp(g, esi) + 0x18)));
    /* 4921dd fnstsw ax */
    ax_sw = X86C_FNSTSW(t25, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4921df test ah, 0x41 */
    /* 4921e2 je 0x4921fe */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    goto L_4921fe;
    }
    goto L_4921e4;
    L_49236c: COVX(0x49236c);
    /* 49236c mov edx, dword ptr [ebp + 0x34] */
    edx = rd32((gp(g, ebp) + 0x34));
    /* 49236f mov dword ptr [0x1a5a3b4], edx */
    wr32(g + (uint32_t)(0x1a5a3b4u), edx);
    goto L_492375;
    L_492364: COVX(0x492364);
    /* 492364 mov ecx, dword ptr [ebp + 0x34] */
    ecx = rd32((gp(g, ebp) + 0x34));
    /* 492367 mov dword ptr [eax + 0x34], ecx */
    wr32((gp(g, eax) + 0x34), ecx);
    /* 49236a jmp 0x492375 */
    goto L_492375;
    L_492375: COVX(0x492375);
    /* 492375 mov ebp, dword ptr [ebp + 0x34] */
    ebp = rd32((gp(g, ebp) + 0x34));
    /* 492378 test ebp, ebp */
    const uint32_t t26 = (ebp & ebp);
    /* 49237a jne 0x4922a3 */
    if (t26 != 0) {
    fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
    goto L_4922a3;
    }
    fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
    goto L_492380;
    L_4922e4: COVX(0x4922e4);
    /* 4922e4 mov edi, dword ptr [esi + 0x30] */
    edi = rd32((gp(g, esi) + 0x30));
    /* 4922e7 test ebx, ebx */
    const uint32_t t27 = (ebx & ebx);
    /* 4922e9 jne 0x4922f0 */
    if (t27 != 0) {
    fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
    goto L_4922f0;
    }
    fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
    goto L_4922eb;
    L_4922d0: COVX(0x4922d0);
    /* 4922d0 push esi */
    const uint32_t t28 = esi;
    esp -= 4; wr32(gp(g, esp), t28);
    /* 4922d1 push ebp */
    const uint32_t t29 = ebp;
    esp -= 4; wr32(gp(g, esp), t29);
    /* 4922d2 call dword ptr [esp + 0x1c] */
    const uint32_t t30 = rd32((gp(g, esp) + 0x1c));
    const uint32_t cbti1_ = t30;
    if (cbti1_ == 0x6c9f90u) {   /* the hot callback, its x86c body inlined (return address pushed as the call would) */
        pn_cnt.cb_inline++; PN_CB_BEGIN(m_);
        esp -= 4; wr32(gp(g, esp), 0x4922d6u);
        PN_FAST_TRY(L_i1_done);
    L_i1_6c9f90: COVX(0x6c9f90);
    /* 6c9f90 sub esp, 0x8 */
    const uint32_t t0 = (uint32_t)(esp - 0x8u);
    const uint32_t t1 = esp;
    esp = t0;
    /* 6c9f93 push ebx */
    const uint32_t t2 = ebx;
    esp -= 4; wr32(gp(g, esp), t2);
    /* 6c9f94 push ebp */
    const uint32_t t3 = ebp;
    esp -= 4; wr32(gp(g, esp), t3);
    /* 6c9f95 push esi */
    const uint32_t t4 = esi;
    esp -= 4; wr32(gp(g, esp), t4);
    /* 6c9f96 mov esi, dword ptr [esp + 0x1c] */
    esi = rd32((gp(g, esp) + 0x1c));
    /* 6c9f9a fnstcw word ptr [esp + 0x1c] */
    wr16((gp(g, esp) + 0x1c), X86C_FNSTCW());
    /* 6c9f9e mov eax, dword ptr [esi + 0x2c] */
    eax = rd32((gp(g, esi) + 0x2c));
    /* 6c9fa1 add dword ptr [esi], eax */
    const uint32_t t5 = (uint32_t)(rd32(gp(g, esi)) + eax);
    wr32(gp(g, esi), t5);
    /* 6c9fa3 push edi */
    const uint32_t t6 = edi;
    esp -= 4; wr32(gp(g, esp), t6);
    /* 6c9fa4 mov edi, dword ptr [esp + 0x1c] */
    edi = rd32((gp(g, esp) + 0x1c));
    /* 6c9fa8 fld dword ptr [edi + 0x1c] */
    const double t7 = (double)ldf((gp(g, edi) + 0x1c));
    /* 6c9fab movzx eax, word ptr [esp + 0x20] */
    eax = rd16z((gp(g, esp) + 0x20));
    /* 6c9fb0 fadd dword ptr [esi + 0x4] */
    X86C_RCSYNC();
    const double t8 = R(t7 + (double)ldf((gp(g, esi) + 0x4)));
    /* 6c9fb3 lea ebx, [esi + 0x18] */
    ebx = (uint32_t)(esi + 0x18u);
    /* 6c9fb6 or eax, 0xc00 */
    const uint32_t t9 = (uint32_t)(eax | 0xc00u);
    eax = t9;
    /* 6c9fbb mov dword ptr [esp + 0x1c], eax */
    wr32((gp(g, esp) + 0x1c), eax);
    /* 6c9fbf fstp dword ptr [esi + 0x4] */
    stf((gp(g, esi) + 0x4), (float)t8);
    /* 6c9fc2 lea ebp, [esi + 0x38] */
    ebp = (uint32_t)(esi + 0x38u);
    /* 6c9fc5 fld dword ptr [esi + 0x20] */
    const double t10 = (double)ldf((gp(g, esi) + 0x20));
    /* 6c9fc8 fadd dword ptr [esi + 0x8] */
    const double t11 = R(t10 + (double)ldf((gp(g, esi) + 0x8)));
    /* 6c9fcb fstp dword ptr [esi + 0x8] */
    stf((gp(g, esi) + 0x8), (float)t11);
    /* 6c9fce fld dword ptr [esi + 0x24] */
    const double t12 = (double)ldf((gp(g, esi) + 0x24));
    /* 6c9fd1 fadd dword ptr [esi + 0xc] */
    const double t13 = R(t12 + (double)ldf((gp(g, esi) + 0xc)));
    /* 6c9fd4 fstp dword ptr [esi + 0xc] */
    stf((gp(g, esi) + 0xc), (float)t13);
    /* 6c9fd7 fld dword ptr [esi + 0x28] */
    const double t14 = (double)ldf((gp(g, esi) + 0x28));
    /* 6c9fda fadd dword ptr [esi + 0x10] */
    const double t15 = R(t14 + (double)ldf((gp(g, esi) + 0x10)));
    /* 6c9fdd fstp dword ptr [esi + 0x10] */
    stf((gp(g, esi) + 0x10), (float)t15); PN_MUT_HOOK(1, g[(uint32_t)(esi + 0x10u)] ^= 1u);
    /* 6c9fe0 fld dword ptr [edi + 0x14] */
    const double t16 = (double)ldf((gp(g, edi) + 0x14));
    /* 6c9fe3 fmul dword ptr [esi + 0x20] */
    const double t17 = R(t16 * (double)ldf((gp(g, esi) + 0x20)));
    /* 6c9fe6 fstp dword ptr [esi + 0x20] */
    stf((gp(g, esi) + 0x20), (float)t17);
    /* 6c9fe9 fld dword ptr [esi + 0x24] */
    const double t18 = (double)ldf((gp(g, esi) + 0x24));
    /* 6c9fec fmul dword ptr [edi + 0x14] */
    const double t19 = R(t18 * (double)ldf((gp(g, edi) + 0x14)));
    /* 6c9fef fadd dword ptr [edi + 0x18] */
    const double t20 = R(t19 + (double)ldf((gp(g, edi) + 0x18)));
    /* 6c9ff2 fstp dword ptr [esi + 0x24] */
    stf((gp(g, esi) + 0x24), (float)t20);
    /* 6c9ff5 fld dword ptr [edi + 0x14] */
    const double t21 = (double)ldf((gp(g, edi) + 0x14));
    /* 6c9ff8 fmul dword ptr [esi + 0x28] */
    const double t22 = R(t21 * (double)ldf((gp(g, esi) + 0x28)));
    /* 6c9ffb fstp dword ptr [esi + 0x28] */
    stf((gp(g, esi) + 0x28), (float)t22);
    /* 6c9ffe fld dword ptr [edi + 0x10] */
    const double t23 = (double)ldf((gp(g, edi) + 0x10));
    /* 6ca001 fadd dword ptr [ebx] */
    const double t24 = R(t23 + (double)ldf(gp(g, ebx)));
    /* 6ca003 fstp dword ptr [ebx] */
    stf(gp(g, ebx), (float)t24);
    /* 6ca005 fld dword ptr [ebp] */
    const double t25 = (double)ldf(gp(g, ebp));
    /* 6ca008 fldcw word ptr [esp + 0x1c] */
    X86C_FLDCW(rd16z((gp(g, esp) + 0x1c)));
    /* 6ca00c fistp qword ptr [esp + 0x10] */
    wr64((gp(g, esp) + 0x10), X86C_FIST64(t25));
    /* 6ca010 mov eax, dword ptr [esp + 0x10] */
    eax = rd32((gp(g, esp) + 0x10));
    /* 6ca014 and eax, 0x1f */
    const uint32_t t26 = (uint32_t)(eax & 0x1fu);
    eax = t26;
    /* 6ca017 fldcw word ptr [esp + 0x20] */
    X86C_FLDCW(rd16z((gp(g, esp) + 0x20)));
    /* 6ca01b cmp eax, 0x10 */
    const uint32_t t27 = eax;
    const uint32_t t28 = 0x10u;
    /* 6ca01e jb 0x6ca029 */
    if (t27 < t28) {
    fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
    goto L_i1_6ca029;
    }
    fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
    goto L_i1_6ca020;
    L_i1_6ca029: COVX(0x6ca029);
    /* 6ca029 add eax, -0x8 */
    const uint32_t t29 = (uint32_t)(eax + 0xfffffff8u);
    eax = t29;
    /* 6ca02c mov dword ptr [esp + 0x20], eax */
    wr32((gp(g, esp) + 0x20), eax);
    /* 6ca030 fild dword ptr [esp + 0x20] */
    const double t30 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
    /* 6ca034 fmul qword ptr [0x9058a0] */
    X86C_RCSYNC();
    const double t31 = R(t30 * ldd(g + (uint32_t)(0x9058a0u)));
    /* 6ca03a call 0x8287c0 */
    { const double n0_ = t31; x[0] = n0_; }
    PN_FTOL(ft_, 0x6ca03fu);
    /* 6ca03f fld dword ptr [ebp] */
    const double t32 = (double)ldf(gp(g, ebp));
    /* 6ca042 fadd qword ptr [0x9058b8] */
    const double t33 = R(t32 + ldd(g + (uint32_t)(0x9058b8u)));
    /* 6ca048 mov edx, 0x4000 */
    edx = 0x4000u;
    /* 6ca04d sub edx, eax */
    const uint32_t t34 = (uint32_t)(edx - eax);
    const uint32_t t35 = edx;
    edx = t34;
    /* 6ca04f mov dword ptr [esi + 0x1c], edx */
    wr32((gp(g, esi) + 0x1c), edx);
    /* 6ca052 fstp dword ptr [ebp] */
    stf(gp(g, ebp), (float)t33);
    /* 6ca055 mov edi, dword ptr [edi + 0xc] */
    edi = rd32((gp(g, edi) + 0xc));
    /* 6ca058 fld dword ptr [ebx] */
    const double t36 = (double)ldf(gp(g, ebx));
    /* 6ca05a call 0x8287c0 */
    { const double n0_ = t36; x[0] = n0_; }
    PN_FTOL(ft_, 0x6ca05fu);
    /* 6ca05f cwde  */
    eax = (uint32_t)(int32_t)(int16_t)(eax & 0xFFFFu);
    /* 6ca060 cmp eax, edi */
    const uint32_t t37 = eax;
    const uint32_t t38 = edi;
    /* 6ca062 jb 0x6ca083 */
    if (t37 < t38) {
    fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
    goto L_i1_6ca083;
    }
    fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
    goto L_i1_6ca064;
    L_i1_6ca020: COVX(0x6ca020);
    /* 6ca020 mov ecx, 0x20 */
    ecx = 0x20u;
    /* 6ca025 sub ecx, eax */
    const uint32_t t39 = (uint32_t)(ecx - eax);
    const uint32_t t40 = ecx;
    ecx = t39;
    /* 6ca027 mov eax, ecx */
    eax = ecx;
    fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
    goto L_i1_6ca029;
    L_i1_6ca083: COVX(0x6ca083);
    /* 6ca083 pop edi */
    const uint32_t t41 = rd32(gp(g, esp));
    esp += 4;
    edi = t41;
    /* 6ca084 pop esi */
    const uint32_t t42 = rd32(gp(g, esp));
    esp += 4;
    esi = t42;
    /* 6ca085 pop ebp */
    const uint32_t t43 = rd32(gp(g, esp));
    esp += 4;
    ebp = t43;
    /* 6ca086 mov eax, 0x1 */
    eax = 0x1u;
    /* 6ca08b pop ebx */
    const uint32_t t44 = rd32(gp(g, esp));
    esp += 4;
    ebx = t44;
    /* 6ca08c add esp, 0x8 */
    const uint32_t t45 = (uint32_t)(esp + 0x8u);
    esp = t45;
    /* 6ca08f ret  */
    X86C_RCSYNC();
    esp += 4;
    goto L_i1_done;
    L_i1_6ca064: COVX(0x6ca064);
    /* 6ca064 dec edi */
    const uint32_t t46 = (uint32_t)(edi - 1u);
    edi = t46;
    /* 6ca065 mov dword ptr [esp + 0x20], edi */
    wr32((gp(g, esp) + 0x20), edi);
    /* 6ca069 fild dword ptr [esp + 0x20] */
    const double t47 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
    /* 6ca06d test edi, edi */
    const uint32_t t48 = (edi & edi);
    /* 6ca06f jge 0x6ca077 */
    if (!((int32_t)t48 < 0)) {
    { const double n0_ = t47; x[0] = n0_; }
    fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
    goto L_i1_6ca077;
    }
    { const double n0_ = t47; x[0] = n0_; }
    fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
    goto L_i1_6ca071;
    L_i1_6ca077: COVX(0x6ca077);
    /* 6ca077 pop edi */
    const uint32_t t49 = rd32(gp(g, esp));
    esp += 4;
    edi = t49;
    /* 6ca078 fstp dword ptr [ebx] */
    X86C_RCSYNC();
    stf(gp(g, ebx), (float)x[0]);
    /* 6ca07a pop esi */
    const uint32_t t50 = rd32(gp(g, esp));
    esp += 4;
    esi = t50;
    /* 6ca07b pop ebp */
    const uint32_t t51 = rd32(gp(g, esp));
    esp += 4;
    ebp = t51;
    /* 6ca07c xor eax, eax */
    eax = 0u;
    /* 6ca07e pop ebx */
    const uint32_t t52 = rd32(gp(g, esp));
    esp += 4;
    ebx = t52;
    /* 6ca07f add esp, 0x8 */
    const uint32_t t53 = (uint32_t)(esp + 0x8u);
    esp = t53;
    /* 6ca082 ret  */
    esp += 4;
    goto L_i1_done;
    L_i1_6ca071: COVX(0x6ca071);
    /* 6ca071 fadd dword ptr [0x904df8] */
    X86C_RCSYNC();
    const double t54 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t54; x[0] = n0_; }
    goto L_i1_6ca077;

        L_i1_done: ;
        PN_CB_END(m_, cbti1_, 0x4922d6u);
    } else { pn_cnt.cb_other++; CALLI(cbti1_, 0x4922d6u, 0, 0); }
    /* 4922d6 add esp, 0x8 */
    const uint32_t t31 = (uint32_t)(esp + 0x8u);
    esp = t31;
    /* 4922d9 test eax, eax */
    const uint32_t t32 = (eax & eax);
    /* 4922db je 0x4922e4 */
    if (t32 == 0) {
    fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
    goto L_4922e4;
    }
    fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
    goto L_4922dd;
    L_49226f: COVX(0x49226f);
    /* 49226f mov eax, dword ptr [esp + 0x10] */
    eax = rd32((gp(g, esp) + 0x10));
    /* 492273 test eax, eax */
    const uint32_t t33 = (eax & eax);
    /* 492275 je 0x49227f */
    if (t33 == 0) {
    fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
    goto L_49227f;
    }
    fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
    goto L_492277;
    L_492269: COVX(0x492269);
    /* 492269 mov dword ptr [esp + 0x10], ebp */
    wr32((gp(g, esp) + 0x10), ebp);
    /* 49226d jmp 0x492288 */
    goto L_492288;
    L_4921fe: COVX(0x4921fe);
    /* 4921fe mov edi, dword ptr [esi + 0x30] */
    edi = rd32((gp(g, esi) + 0x30));
    /* 492201 test ebx, ebx */
    const uint32_t t34 = (ebx & ebx);
    /* 492203 jne 0x49220a */
    if (t34 != 0) {
    fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
    goto L_49220a;
    }
    fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
    goto L_492205;
    L_4921e4: COVX(0x4921e4);
    /* 4921e4 test byte ptr [esi + 0x34], 0x1 */
    const uint32_t t35 = ((uint32_t)g[(uint32_t)(esi + 0x34u)] & 0x1u);
    /* 4921e8 je 0x4921f7 */
    if (t35 == 0) {
    fl_z = t35 == 0; fl_s = ((int8_t)t35 < 0);
    goto L_4921f7;
    }
    fl_z = t35 == 0; fl_s = ((int8_t)t35 < 0);
    goto L_4921ea;
    L_4922f0: COVX(0x4922f0);
    /* 4922f0 mov dword ptr [ebx + 0x30], edi */
    wr32((gp(g, ebx) + 0x30), edi);
    goto L_4922f3;
    L_4922eb: COVX(0x4922eb);
    /* 4922eb mov dword ptr [ebp + 0x30], edi */
    wr32((gp(g, ebp) + 0x30), edi);
    /* 4922ee jmp 0x4922f3 */
    goto L_4922f3;
    L_4922dd: COVX(0x4922dd);
    /* 4922dd mov ebx, esi */
    ebx = esi;
    /* 4922df mov esi, dword ptr [esi + 0x30] */
    esi = rd32((gp(g, esi) + 0x30));
    /* 4922e2 jmp 0x492348 */
    goto L_492348;
    L_49227f: COVX(0x49227f);
    /* 49227f mov edx, dword ptr [ebp + 0x34] */
    edx = rd32((gp(g, ebp) + 0x34));
    /* 492282 mov dword ptr [0x1a5a3b4], edx */
    wr32(g + (uint32_t)(0x1a5a3b4u), edx);
    goto L_492288;
    L_492277: COVX(0x492277);
    /* 492277 mov ecx, dword ptr [ebp + 0x34] */
    ecx = rd32((gp(g, ebp) + 0x34));
    /* 49227a mov dword ptr [eax + 0x34], ecx */
    wr32((gp(g, eax) + 0x34), ecx);
    /* 49227d jmp 0x492288 */
    goto L_492288;
    L_492288: COVX(0x492288);
    /* 492288 mov ebp, dword ptr [ebp + 0x34] */
    ebp = rd32((gp(g, ebp) + 0x34));
    /* 49228b test ebp, ebp */
    const uint32_t t36 = (ebp & ebp);
    /* 49228d jne 0x4921c0 */
    if (t36 != 0) {
    fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
    goto L_4921c0;
    }
    fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
    goto L_492293;
    L_49220a: COVX(0x49220a);
    /* 49220a mov dword ptr [ebx + 0x30], edi */
    wr32((gp(g, ebx) + 0x30), edi);
    goto L_49220d;
    L_492205: COVX(0x492205);
    /* 492205 mov dword ptr [ebp + 0x30], edi */
    wr32((gp(g, ebp) + 0x30), edi);
    /* 492208 jmp 0x49220d */
    goto L_49220d;
    L_4921f7: COVX(0x4921f7);
    /* 4921f7 mov ebx, esi */
    ebx = esi;
    /* 4921f9 mov esi, dword ptr [esi + 0x30] */
    esi = rd32((gp(g, esi) + 0x30));
    /* 4921fc jmp 0x49225b */
    goto L_49225b;
    L_4921ea: COVX(0x4921ea);
    /* 4921ea push esi */
    const uint32_t t37 = esi;
    esp -= 4; wr32(gp(g, esp), t37);
    /* 4921eb push ebp */
    const uint32_t t38 = ebp;
    esp -= 4; wr32(gp(g, esp), t38);
    /* 4921ec call dword ptr [esp + 0x1c] */
    const uint32_t t39 = rd32((gp(g, esp) + 0x1c));
    const uint32_t cbti2_ = t39;
    if (cbti2_ == 0x6c9f90u) {   /* the hot callback, its x86c body inlined (return address pushed as the call would) */
        pn_cnt.cb_inline++; PN_CB_BEGIN(m_);
        esp -= 4; wr32(gp(g, esp), 0x4921f0u);
        PN_FAST_TRY(L_i2_done);
    L_i2_6c9f90: COVX(0x6c9f90);
    /* 6c9f90 sub esp, 0x8 */
    const uint32_t t0 = (uint32_t)(esp - 0x8u);
    const uint32_t t1 = esp;
    esp = t0;
    /* 6c9f93 push ebx */
    const uint32_t t2 = ebx;
    esp -= 4; wr32(gp(g, esp), t2);
    /* 6c9f94 push ebp */
    const uint32_t t3 = ebp;
    esp -= 4; wr32(gp(g, esp), t3);
    /* 6c9f95 push esi */
    const uint32_t t4 = esi;
    esp -= 4; wr32(gp(g, esp), t4);
    /* 6c9f96 mov esi, dword ptr [esp + 0x1c] */
    esi = rd32((gp(g, esp) + 0x1c));
    /* 6c9f9a fnstcw word ptr [esp + 0x1c] */
    wr16((gp(g, esp) + 0x1c), X86C_FNSTCW());
    /* 6c9f9e mov eax, dword ptr [esi + 0x2c] */
    eax = rd32((gp(g, esi) + 0x2c));
    /* 6c9fa1 add dword ptr [esi], eax */
    const uint32_t t5 = (uint32_t)(rd32(gp(g, esi)) + eax);
    wr32(gp(g, esi), t5);
    /* 6c9fa3 push edi */
    const uint32_t t6 = edi;
    esp -= 4; wr32(gp(g, esp), t6);
    /* 6c9fa4 mov edi, dword ptr [esp + 0x1c] */
    edi = rd32((gp(g, esp) + 0x1c));
    /* 6c9fa8 fld dword ptr [edi + 0x1c] */
    const double t7 = (double)ldf((gp(g, edi) + 0x1c));
    /* 6c9fab movzx eax, word ptr [esp + 0x20] */
    eax = rd16z((gp(g, esp) + 0x20));
    /* 6c9fb0 fadd dword ptr [esi + 0x4] */
    X86C_RCSYNC();
    const double t8 = R(t7 + (double)ldf((gp(g, esi) + 0x4)));
    /* 6c9fb3 lea ebx, [esi + 0x18] */
    ebx = (uint32_t)(esi + 0x18u);
    /* 6c9fb6 or eax, 0xc00 */
    const uint32_t t9 = (uint32_t)(eax | 0xc00u);
    eax = t9;
    /* 6c9fbb mov dword ptr [esp + 0x1c], eax */
    wr32((gp(g, esp) + 0x1c), eax);
    /* 6c9fbf fstp dword ptr [esi + 0x4] */
    stf((gp(g, esi) + 0x4), (float)t8);
    /* 6c9fc2 lea ebp, [esi + 0x38] */
    ebp = (uint32_t)(esi + 0x38u);
    /* 6c9fc5 fld dword ptr [esi + 0x20] */
    const double t10 = (double)ldf((gp(g, esi) + 0x20));
    /* 6c9fc8 fadd dword ptr [esi + 0x8] */
    const double t11 = R(t10 + (double)ldf((gp(g, esi) + 0x8)));
    /* 6c9fcb fstp dword ptr [esi + 0x8] */
    stf((gp(g, esi) + 0x8), (float)t11);
    /* 6c9fce fld dword ptr [esi + 0x24] */
    const double t12 = (double)ldf((gp(g, esi) + 0x24));
    /* 6c9fd1 fadd dword ptr [esi + 0xc] */
    const double t13 = R(t12 + (double)ldf((gp(g, esi) + 0xc)));
    /* 6c9fd4 fstp dword ptr [esi + 0xc] */
    stf((gp(g, esi) + 0xc), (float)t13);
    /* 6c9fd7 fld dword ptr [esi + 0x28] */
    const double t14 = (double)ldf((gp(g, esi) + 0x28));
    /* 6c9fda fadd dword ptr [esi + 0x10] */
    const double t15 = R(t14 + (double)ldf((gp(g, esi) + 0x10)));
    /* 6c9fdd fstp dword ptr [esi + 0x10] */
    stf((gp(g, esi) + 0x10), (float)t15); PN_MUT_HOOK(1, g[(uint32_t)(esi + 0x10u)] ^= 1u);
    /* 6c9fe0 fld dword ptr [edi + 0x14] */
    const double t16 = (double)ldf((gp(g, edi) + 0x14));
    /* 6c9fe3 fmul dword ptr [esi + 0x20] */
    const double t17 = R(t16 * (double)ldf((gp(g, esi) + 0x20)));
    /* 6c9fe6 fstp dword ptr [esi + 0x20] */
    stf((gp(g, esi) + 0x20), (float)t17);
    /* 6c9fe9 fld dword ptr [esi + 0x24] */
    const double t18 = (double)ldf((gp(g, esi) + 0x24));
    /* 6c9fec fmul dword ptr [edi + 0x14] */
    const double t19 = R(t18 * (double)ldf((gp(g, edi) + 0x14)));
    /* 6c9fef fadd dword ptr [edi + 0x18] */
    const double t20 = R(t19 + (double)ldf((gp(g, edi) + 0x18)));
    /* 6c9ff2 fstp dword ptr [esi + 0x24] */
    stf((gp(g, esi) + 0x24), (float)t20);
    /* 6c9ff5 fld dword ptr [edi + 0x14] */
    const double t21 = (double)ldf((gp(g, edi) + 0x14));
    /* 6c9ff8 fmul dword ptr [esi + 0x28] */
    const double t22 = R(t21 * (double)ldf((gp(g, esi) + 0x28)));
    /* 6c9ffb fstp dword ptr [esi + 0x28] */
    stf((gp(g, esi) + 0x28), (float)t22);
    /* 6c9ffe fld dword ptr [edi + 0x10] */
    const double t23 = (double)ldf((gp(g, edi) + 0x10));
    /* 6ca001 fadd dword ptr [ebx] */
    const double t24 = R(t23 + (double)ldf(gp(g, ebx)));
    /* 6ca003 fstp dword ptr [ebx] */
    stf(gp(g, ebx), (float)t24);
    /* 6ca005 fld dword ptr [ebp] */
    const double t25 = (double)ldf(gp(g, ebp));
    /* 6ca008 fldcw word ptr [esp + 0x1c] */
    X86C_FLDCW(rd16z((gp(g, esp) + 0x1c)));
    /* 6ca00c fistp qword ptr [esp + 0x10] */
    wr64((gp(g, esp) + 0x10), X86C_FIST64(t25));
    /* 6ca010 mov eax, dword ptr [esp + 0x10] */
    eax = rd32((gp(g, esp) + 0x10));
    /* 6ca014 and eax, 0x1f */
    const uint32_t t26 = (uint32_t)(eax & 0x1fu);
    eax = t26;
    /* 6ca017 fldcw word ptr [esp + 0x20] */
    X86C_FLDCW(rd16z((gp(g, esp) + 0x20)));
    /* 6ca01b cmp eax, 0x10 */
    const uint32_t t27 = eax;
    const uint32_t t28 = 0x10u;
    /* 6ca01e jb 0x6ca029 */
    if (t27 < t28) {
    fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
    goto L_i2_6ca029;
    }
    fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
    goto L_i2_6ca020;
    L_i2_6ca029: COVX(0x6ca029);
    /* 6ca029 add eax, -0x8 */
    const uint32_t t29 = (uint32_t)(eax + 0xfffffff8u);
    eax = t29;
    /* 6ca02c mov dword ptr [esp + 0x20], eax */
    wr32((gp(g, esp) + 0x20), eax);
    /* 6ca030 fild dword ptr [esp + 0x20] */
    const double t30 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
    /* 6ca034 fmul qword ptr [0x9058a0] */
    X86C_RCSYNC();
    const double t31 = R(t30 * ldd(g + (uint32_t)(0x9058a0u)));
    /* 6ca03a call 0x8287c0 */
    { const double n0_ = t31; x[0] = n0_; }
    PN_FTOL(ft_, 0x6ca03fu);
    /* 6ca03f fld dword ptr [ebp] */
    const double t32 = (double)ldf(gp(g, ebp));
    /* 6ca042 fadd qword ptr [0x9058b8] */
    const double t33 = R(t32 + ldd(g + (uint32_t)(0x9058b8u)));
    /* 6ca048 mov edx, 0x4000 */
    edx = 0x4000u;
    /* 6ca04d sub edx, eax */
    const uint32_t t34 = (uint32_t)(edx - eax);
    const uint32_t t35 = edx;
    edx = t34;
    /* 6ca04f mov dword ptr [esi + 0x1c], edx */
    wr32((gp(g, esi) + 0x1c), edx);
    /* 6ca052 fstp dword ptr [ebp] */
    stf(gp(g, ebp), (float)t33);
    /* 6ca055 mov edi, dword ptr [edi + 0xc] */
    edi = rd32((gp(g, edi) + 0xc));
    /* 6ca058 fld dword ptr [ebx] */
    const double t36 = (double)ldf(gp(g, ebx));
    /* 6ca05a call 0x8287c0 */
    { const double n0_ = t36; x[0] = n0_; }
    PN_FTOL(ft_, 0x6ca05fu);
    /* 6ca05f cwde  */
    eax = (uint32_t)(int32_t)(int16_t)(eax & 0xFFFFu);
    /* 6ca060 cmp eax, edi */
    const uint32_t t37 = eax;
    const uint32_t t38 = edi;
    /* 6ca062 jb 0x6ca083 */
    if (t37 < t38) {
    fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
    goto L_i2_6ca083;
    }
    fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
    goto L_i2_6ca064;
    L_i2_6ca020: COVX(0x6ca020);
    /* 6ca020 mov ecx, 0x20 */
    ecx = 0x20u;
    /* 6ca025 sub ecx, eax */
    const uint32_t t39 = (uint32_t)(ecx - eax);
    const uint32_t t40 = ecx;
    ecx = t39;
    /* 6ca027 mov eax, ecx */
    eax = ecx;
    fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
    goto L_i2_6ca029;
    L_i2_6ca083: COVX(0x6ca083);
    /* 6ca083 pop edi */
    const uint32_t t41 = rd32(gp(g, esp));
    esp += 4;
    edi = t41;
    /* 6ca084 pop esi */
    const uint32_t t42 = rd32(gp(g, esp));
    esp += 4;
    esi = t42;
    /* 6ca085 pop ebp */
    const uint32_t t43 = rd32(gp(g, esp));
    esp += 4;
    ebp = t43;
    /* 6ca086 mov eax, 0x1 */
    eax = 0x1u;
    /* 6ca08b pop ebx */
    const uint32_t t44 = rd32(gp(g, esp));
    esp += 4;
    ebx = t44;
    /* 6ca08c add esp, 0x8 */
    const uint32_t t45 = (uint32_t)(esp + 0x8u);
    esp = t45;
    /* 6ca08f ret  */
    X86C_RCSYNC();
    esp += 4;
    goto L_i2_done;
    L_i2_6ca064: COVX(0x6ca064);
    /* 6ca064 dec edi */
    const uint32_t t46 = (uint32_t)(edi - 1u);
    edi = t46;
    /* 6ca065 mov dword ptr [esp + 0x20], edi */
    wr32((gp(g, esp) + 0x20), edi);
    /* 6ca069 fild dword ptr [esp + 0x20] */
    const double t47 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
    /* 6ca06d test edi, edi */
    const uint32_t t48 = (edi & edi);
    /* 6ca06f jge 0x6ca077 */
    if (!((int32_t)t48 < 0)) {
    { const double n0_ = t47; x[0] = n0_; }
    fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
    goto L_i2_6ca077;
    }
    { const double n0_ = t47; x[0] = n0_; }
    fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
    goto L_i2_6ca071;
    L_i2_6ca077: COVX(0x6ca077);
    /* 6ca077 pop edi */
    const uint32_t t49 = rd32(gp(g, esp));
    esp += 4;
    edi = t49;
    /* 6ca078 fstp dword ptr [ebx] */
    X86C_RCSYNC();
    stf(gp(g, ebx), (float)x[0]);
    /* 6ca07a pop esi */
    const uint32_t t50 = rd32(gp(g, esp));
    esp += 4;
    esi = t50;
    /* 6ca07b pop ebp */
    const uint32_t t51 = rd32(gp(g, esp));
    esp += 4;
    ebp = t51;
    /* 6ca07c xor eax, eax */
    eax = 0u;
    /* 6ca07e pop ebx */
    const uint32_t t52 = rd32(gp(g, esp));
    esp += 4;
    ebx = t52;
    /* 6ca07f add esp, 0x8 */
    const uint32_t t53 = (uint32_t)(esp + 0x8u);
    esp = t53;
    /* 6ca082 ret  */
    esp += 4;
    goto L_i2_done;
    L_i2_6ca071: COVX(0x6ca071);
    /* 6ca071 fadd dword ptr [0x904df8] */
    X86C_RCSYNC();
    const double t54 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t54; x[0] = n0_; }
    goto L_i2_6ca077;

        L_i2_done: ;
        PN_CB_END(m_, cbti2_, 0x4921f0u);
    } else { pn_cnt.cb_other++; CALLI(cbti2_, 0x4921f0u, 0, 0); }
    /* 4921f0 add esp, 0x8 */
    const uint32_t t40 = (uint32_t)(esp + 0x8u);
    esp = t40;
    /* 4921f3 test eax, eax */
    const uint32_t t41 = (eax & eax);
    /* 4921f5 je 0x4921fe */
    if (t41 == 0) {
    fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
    goto L_4921fe;
    }
    fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
    goto L_4921f7;
    L_4922f3: COVX(0x4922f3);
    /* 4922f3 mov eax, dword ptr [0x1a5a3bc] */
    eax = rd32(g + (uint32_t)(0x1a5a3bcu));
    /* 4922f8 cmp esi, eax */
    const uint32_t t42 = esi;
    const uint32_t t43 = eax;
    /* 4922fa jb 0x492316 */
    if (t42 < t43) {
    fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
    goto L_492316;
    }
    fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
    goto L_4922fc;
    L_492348: COVX(0x492348);
    /* 492348 test esi, esi */
    const uint32_t t44 = (esi & esi);
    /* 49234a jne 0x4922c0 */
    if (t44 != 0) {
    fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
    goto L_4922c0;
    }
    fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
    goto L_492350;
    L_492293: COVX(0x492293);
    /* 492293 pop edi */
    const uint32_t t45 = rd32(gp(g, esp));
    esp += 4;
    edi = t45;
    /* 492294 pop esi */
    const uint32_t t46 = rd32(gp(g, esp));
    esp += 4;
    esi = t46;
    /* 492295 pop ebp */
    const uint32_t t47 = rd32(gp(g, esp));
    esp += 4;
    ebp = t47;
    /* 492296 pop ebx */
    const uint32_t t48 = rd32(gp(g, esp));
    esp += 4;
    ebx = t48;
    /* 492297 add esp, 0x8 */
    const uint32_t t49 = (uint32_t)(esp + 0x8u);
    esp = t49;
    /* 49229a ret  */
    esp += 4;
    goto out;
    L_49220d: COVX(0x49220d);
    /* 49220d mov eax, dword ptr [0x1a5a3bc] */
    eax = rd32(g + (uint32_t)(0x1a5a3bcu));
    /* 492212 cmp esi, eax */
    const uint32_t t50 = esi;
    const uint32_t t51 = eax;
    /* 492214 jb 0x492230 */
    if (t50 < t51) {
    fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
    goto L_492230;
    }
    fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
    goto L_492216;
    L_49225b: COVX(0x49225b);
    /* 49225b test esi, esi */
    const uint32_t t52 = (esi & esi);
    /* 49225d jne 0x4921d4 */
    if (t52 != 0) {
    fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
    goto L_4921d4;
    }
    fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
    goto L_492263;
    L_492316: COVX(0x492316);
    /* 492316 mov eax, dword ptr [esi + 0x3c] */
    eax = rd32((gp(g, esi) + 0x3c));
    /* 492319 lea esp, [esp] */
    esp = (uint32_t)(esp);
    goto L_492320;
    L_4922fc: COVX(0x4922fc);
    /* 4922fc add eax, 0x8000 */
    const uint32_t t53 = (uint32_t)(eax + 0x8000u);
    eax = t53;
    /* 492301 cmp esi, eax */
    const uint32_t t54 = esi;
    const uint32_t t55 = eax;
    /* 492303 jae 0x492316 */
    if (t54 >= t55) {
    fl_z = (uint32_t)t54 == (uint32_t)t55; fl_s = ((int32_t)(uint32_t)(t54 - t55) < 0);
    goto L_492316;
    }
    fl_z = (uint32_t)t54 == (uint32_t)t55; fl_s = ((int32_t)(uint32_t)(t54 - t55) < 0);
    goto L_492305;
    L_492230: COVX(0x492230);
    /* 492230 mov eax, dword ptr [esi + 0x3c] */
    eax = rd32((gp(g, esi) + 0x3c));
    goto L_492233;
    L_492216: COVX(0x492216);
    /* 492216 add eax, 0x8000 */
    const uint32_t t56 = (uint32_t)(eax + 0x8000u);
    eax = t56;
    /* 49221b cmp esi, eax */
    const uint32_t t57 = esi;
    const uint32_t t58 = eax;
    /* 49221d jae 0x492230 */
    if (t57 >= t58) {
    fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
    goto L_492230;
    }
    fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
    goto L_49221f;
    L_492320: COVX(0x492320);
    /* 492320 test eax, eax */
    const uint32_t t59 = (eax & eax);
    /* 492322 jne 0x492320 */
    if (t59 != 0) {
    fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
    goto L_492320;
    }
    fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
    goto L_492324;
    L_492305: COVX(0x492305);
    /* 492305 mov ecx, dword ptr [0x1a5a3c0] */
    ecx = rd32(g + (uint32_t)(0x1a5a3c0u));
    /* 49230b mov dword ptr [esi + 0x3c], ecx */
    wr32((gp(g, esi) + 0x3c), ecx);
    /* 49230e mov dword ptr [0x1a5a3c0], esi */
    wr32(g + (uint32_t)(0x1a5a3c0u), esi);
    /* 492314 jmp 0x492346 */
    goto L_492346;
    L_492233: COVX(0x492233);
    /* 492233 test eax, eax */
    const uint32_t t60 = (eax & eax);
    /* 492235 jne 0x492233 */
    if (t60 != 0) {
    fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
    goto L_492233;
    }
    fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
    goto L_492237;
    L_49221f: COVX(0x49221f);
    /* 49221f mov ecx, dword ptr [0x1a5a3c0] */
    ecx = rd32(g + (uint32_t)(0x1a5a3c0u));
    /* 492225 mov dword ptr [esi + 0x3c], ecx */
    wr32((gp(g, esi) + 0x3c), ecx);
    /* 492228 mov dword ptr [0x1a5a3c0], esi */
    wr32(g + (uint32_t)(0x1a5a3c0u), esi);
    /* 49222e jmp 0x492259 */
    goto L_492259;
    L_492324: COVX(0x492324);
    /* 492324 mov edx, dword ptr [0x1d19cac] */
    edx = rd32(g + (uint32_t)(0x1d19cacu));
    /* 49232a push 0x360 */
    const uint32_t t61 = 0x360u;
    esp -= 4; wr32(gp(g, esp), t61);
    /* 49232f lea eax, [esi - 0x4] */
    eax = (uint32_t)(esi + 0xfffffffcu);
    /* 492332 push 0x8ba644 */
    const uint32_t t62 = 0x8ba644u;
    esp -= 4; wr32(gp(g, esp), t62);
    /* 492337 mov dword ptr [eax], 0x89abcdef */
    wr32(gp(g, eax), 0x89abcdefu);
    /* 49233d push eax */
    const uint32_t t63 = eax;
    esp -= 4; wr32(gp(g, esp), t63);
    /* 49233e mov eax, dword ptr [edx + 0x4] */
    eax = rd32((gp(g, edx) + 0x4));
    /* 492341 call eax */
    const uint32_t t64 = eax;
    CALLI(t64, 0x492343u, 0, 0);
    /* 492343 add esp, 0xc */
    const uint32_t t65 = (uint32_t)(esp + 0xcu);
    esp = t65;
    fl_z = t65 == 0; fl_s = ((int32_t)t65 < 0);
    goto L_492346;
    L_492346: COVX(0x492346);
    /* 492346 mov esi, edi */
    esi = edi;
    goto L_492348;
    L_492237: COVX(0x492237);
    /* 492237 mov edx, dword ptr [0x1d19cac] */
    edx = rd32(g + (uint32_t)(0x1d19cacu));
    /* 49223d push 0x360 */
    const uint32_t t66 = 0x360u;
    esp -= 4; wr32(gp(g, esp), t66);
    /* 492242 lea eax, [esi - 0x4] */
    eax = (uint32_t)(esi + 0xfffffffcu);
    /* 492245 push 0x8ba644 */
    const uint32_t t67 = 0x8ba644u;
    esp -= 4; wr32(gp(g, esp), t67);
    /* 49224a mov dword ptr [eax], 0x89abcdef */
    wr32(gp(g, eax), 0x89abcdefu);
    /* 492250 push eax */
    const uint32_t t68 = eax;
    esp -= 4; wr32(gp(g, esp), t68);
    /* 492251 mov eax, dword ptr [edx + 0x4] */
    eax = rd32((gp(g, edx) + 0x4));
    /* 492254 call eax */
    const uint32_t t69 = eax;
    CALLI(t69, 0x492256u, 0, 0);
    /* 492256 add esp, 0xc */
    const uint32_t t70 = (uint32_t)(esp + 0xcu);
    esp = t70;
    fl_z = t70 == 0; fl_s = ((int32_t)t70 < 0);
    goto L_492259;
    L_492259: COVX(0x492259);
    /* 492259 mov esi, edi */
    esi = edi;
    goto L_49225b;

out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_491be0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_491be0(s, g, SELF, 0); }
static __attribute__((noinline)) void *nat_491be0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x491BE0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_PART, body_491be0(s, g, SELF, 2), body_491be0(s, g, SELF, 1)); } else body_491be0_pc53(s, g, SELF);
    return memory;
}
static inline __attribute__((always_inline)) void body_491bf0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_491bf0: COVX(0x491bf0);
    /* 491bf0 jmp 0x492390 */
    goto L_492390;
    L_492390: COVX(0x492390);
    /* 492390 sub esp, 0x10 */
    const uint32_t t0 = (uint32_t)(esp - 0x10u);
    const uint32_t t1 = esp;
    esp = t0;
    /* 492393 cmp dword ptr [0x1a55808], 0x0 */
    const uint32_t t2 = rd32(g + (uint32_t)(0x1a55808u));
    const uint32_t t3 = 0x0u;
    /* 49239a push esi */
    const uint32_t t4 = esi;
    esp -= 4; wr32(gp(g, esp), t4);
    /* 49239b push edi */
    const uint32_t t5 = edi;
    esp -= 4; wr32(gp(g, esp), t5);
    /* 49239c mov edi, dword ptr [0x1a5a3b4] */
    edi = rd32(g + (uint32_t)(0x1a5a3b4u));
    /* 4923a2 mov dword ptr [esp + 0x8], edi */
    wr32((gp(g, esp) + 0x8), edi);
    /* 4923a6 mov byte ptr [0x25effcc], 0x0 */
    g[(uint32_t)(0x25effccu)] = (u8)(0x0u);
    /* 4923ad jne 0x4923d5 */
    if (t2 != t3) {
    fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
    goto L_4923d5;
    }
    fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
    goto L_4923af;
    L_4923d5: COVX(0x4923d5);
    /* 4923d5 mov esi, dword ptr [0x2670544] */
    esi = rd32(g + (uint32_t)(0x2670544u));
    /* 4923db test edi, edi */
    const uint32_t t6 = (edi & edi);
    /* 4923dd je 0x49255a */
    if (t6 == 0) {
    fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
    goto L_49255a;
    }
    fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
    goto L_4923e3;
    L_4923af: COVX(0x4923af);
    /* 4923af mov eax, dword ptr [0x19341c0] */
    eax = rd32(g + (uint32_t)(0x19341c0u));
    /* 4923b4 fld dword ptr [0x19341c8] */
    const double t7 = (double)ldf(g + (uint32_t)(0x19341c8u));
    /* 4923ba push eax */
    const uint32_t t8 = eax;
    esp -= 4; wr32(gp(g, esp), t8);
    /* 4923bb sub esp, 0x8 */
    const uint32_t t9 = (uint32_t)(esp - 0x8u);
    const uint32_t t10 = esp;
    esp = t9;
    /* 4923be fstp dword ptr [esp + 0x4] */
    stf((gp(g, esp) + 0x4), (float)t7);
    /* 4923c2 fld dword ptr [0x19341c4] */
    const double t11 = (double)ldf(g + (uint32_t)(0x19341c4u));
    /* 4923c8 fstp dword ptr [esp] */
    stf(gp(g, esp), (float)t11);
    /* 4923cb push 0x0 */
    const uint32_t t12 = 0x0u;
    esp -= 4; wr32(gp(g, esp), t12);
    /* 4923cd call 0x420510 */
    PB_BREAK(); CALL(sub_420510, 0x420510u, 0x4923d2u, 0, 0);
    /* 4923d2 add esp, 0x10 */
    const uint32_t t13 = (uint32_t)(esp + 0x10u);
    esp = t13;
    fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
    goto L_4923d5;
    L_49255a: COVX(0x49255a);
    /* 49255a mov edx, dword ptr [esi + 0xc] */
    edx = rd32((gp(g, esi) + 0xc));
    /* 49255d and edx, 0x3ffffff */
    const uint32_t t14 = (uint32_t)(edx & 0x3ffffffu);
    edx = t14;
    /* 492563 or edx, 0x94000000 */
    const uint32_t t15 = (uint32_t)(edx | 0x94000000u);
    edx = t15;
    /* 492569 cmp dword ptr [0x1a55808], 0x0 */
    const uint32_t t16 = rd32(g + (uint32_t)(0x1a55808u));
    const uint32_t t17 = 0x0u;
    /* 492570 pop edi */
    const uint32_t t18 = rd32(gp(g, esp));
    esp += 4;
    edi = t18;
    /* 492571 mov dword ptr [esi + 0xc], edx */
    wr32((gp(g, esi) + 0xc), edx);
    /* 492574 mov byte ptr [0x25effcc], 0x1 */
    g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
    /* 49257b pop esi */
    const uint32_t t19 = rd32(gp(g, esp));
    esp += 4;
    esi = t19;
    /* 49257c jne 0x4925a9 */
    if (t16 != t17) {
    fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
    goto L_4925a9;
    }
    fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
    goto L_49257e;
    L_4923e3: COVX(0x4923e3);
    /* 4923e3 push ebx */
    const uint32_t t20 = ebx;
    esp -= 4; wr32(gp(g, esp), t20);
    /* 4923e4 push ebp */
    const uint32_t t21 = ebp;
    esp -= 4; wr32(gp(g, esp), t21);
    /* 4923e5 jmp 0x4923eb */
    goto L_4923eb;
    L_4925a9: COVX(0x4925a9);
    /* 4925a9 add esp, 0x10 */
    const uint32_t t22 = (uint32_t)(esp + 0x10u);
    esp = t22;
    /* 4925ac ret  */
    esp += 4;
    goto out;
    L_49257e: COVX(0x49257e);
    /* 49257e mov eax, dword ptr [0x19341c0] */
    eax = rd32(g + (uint32_t)(0x19341c0u));
    /* 492583 fld dword ptr [0x19341c8] */
    const double t23 = (double)ldf(g + (uint32_t)(0x19341c8u));
    /* 492589 mov ecx, dword ptr [0x193411c] */
    ecx = rd32(g + (uint32_t)(0x193411cu));
    /* 49258f push eax */
    const uint32_t t24 = eax;
    esp -= 4; wr32(gp(g, esp), t24);
    /* 492590 sub esp, 0x8 */
    const uint32_t t25 = (uint32_t)(esp - 0x8u);
    const uint32_t t26 = esp;
    esp = t25;
    /* 492593 fstp dword ptr [esp + 0x4] */
    stf((gp(g, esp) + 0x4), (float)t23);
    /* 492597 fld dword ptr [0x19341c4] */
    const double t27 = (double)ldf(g + (uint32_t)(0x19341c4u));
    /* 49259d fstp dword ptr [esp] */
    stf(gp(g, esp), (float)t27);
    /* 4925a0 push ecx */
    const uint32_t t28 = ecx;
    esp -= 4; wr32(gp(g, esp), t28);
    /* 4925a1 call 0x420510 */
    PB_BREAK(); CALL(sub_420510, 0x420510u, 0x4925a6u, 0, 0);
    /* 4925a6 add esp, 0x10 */
    const uint32_t t29 = (uint32_t)(esp + 0x10u);
    esp = t29;
    fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
    goto L_4925a9;
    L_4923eb: COVX(0x4923eb);
    /* 4923eb mov ebp, dword ptr [edi + 0x30] */
    ebp = rd32((gp(g, edi) + 0x30));
    /* 4923ee test ebp, ebp */
    const uint32_t t30 = (ebp & ebp);
    /* 4923f0 je 0x492549 */
    if (t30 == 0) {
    fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
    goto L_492549;
    }
    fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
    goto L_4923f6;
    L_492549: COVX(0x492549);
    /* 492549 mov edi, dword ptr [edi + 0x34] */
    edi = rd32((gp(g, edi) + 0x34));
    /* 49254c mov dword ptr [esp + 0x10], edi */
    wr32((gp(g, esp) + 0x10), edi);
    /* 492550 test edi, edi */
    const uint32_t t31 = (edi & edi);
    /* 492552 jne 0x4923e7 */
    if (t31 != 0) {
    fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
    goto L_4923e7;
    }
    fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
    goto L_492558;
    L_4923f6: COVX(0x4923f6);
    /* 4923f6 fld dword ptr [0x8af004] */
    const double t32 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 4923fc mov ebx, dword ptr [edi] */
    ebx = rd32(gp(g, edi));
    /* 4923fe fcomp dword ptr [edi + 0x24] */
    const unsigned t33 = cmpcc(t32, (double)ldf((gp(g, edi) + 0x24)));
    /* 492401 fnstsw ax */
    ax_sw = X86C_FNSTSW(t33, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 492403 test ah, 0x1 */
    /* 492406 jne 0x49240e */
    if (((ax_sw >> 8) & 0x1u) != 0) {
    goto L_49240e;
    }
    goto L_492408;
    L_4923e7: COVX(0x4923e7);
    /* 4923e7 mov edi, dword ptr [esp + 0x10] */
    edi = rd32((gp(g, esp) + 0x10));
    goto L_4923eb;
    L_492558: COVX(0x492558);
    /* 492558 pop ebp */
    const uint32_t t34 = rd32(gp(g, esp));
    esp += 4;
    ebp = t34;
    /* 492559 pop ebx */
    const uint32_t t35 = rd32(gp(g, esp));
    esp += 4;
    ebx = t35;
    goto L_49255a;
    L_49240e: COVX(0x49240e);
    /* 49240e mov eax, ebx */
    eax = ebx;
    /* 492410 and eax, 0x3 */
    const uint32_t t36 = (uint32_t)(eax & 0x3u);
    eax = t36;
    /* 492413 sub eax, 0x1 */
    const uint32_t t37 = (uint32_t)(eax - 0x1u);
    const uint32_t t38 = eax;
    eax = t37;
    /* 492416 je 0x492438 */
    if (t37 == 0) {
    fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
    goto L_492438;
    }
    fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
    goto L_492418;
    L_492408: COVX(0x492408);
    /* 492408 or ebx, 0x400 */
    const uint32_t t39 = (uint32_t)(ebx | 0x400u);
    ebx = t39; PN_MUT_HOOK(3, ebx ^= 0x400u);
    fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
    goto L_49240e;
    L_492438: COVX(0x492438);
    /* 492438 mov edx, dword ptr [esi + 0xc] */
    edx = rd32((gp(g, esi) + 0xc));
    /* 49243b and edx, 0x3ffffff */
    const uint32_t t40 = (uint32_t)(edx & 0x3ffffffu);
    edx = t40;
    /* 492441 or edx, 0x84000000 */
    const uint32_t t41 = (uint32_t)(edx | 0x84000000u);
    edx = t41;
    /* 492447 mov dword ptr [esi + 0xc], edx */
    wr32((gp(g, esi) + 0xc), edx);
    fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
    goto L_49244a;
    L_492418: COVX(0x492418);
    /* 492418 sub eax, 0x1 */
    const uint32_t t42 = (uint32_t)(eax - 0x1u);
    const uint32_t t43 = eax;
    eax = t42;
    /* 49241b jne 0x49244a */
    if (t42 != 0) {
    fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
    goto L_49244a;
    }
    fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
    goto L_49241d;
    L_49244a: COVX(0x49244a);
    /* 49244a mov byte ptr [0x25effcc], 0x0 */
    g[(uint32_t)(0x25effccu)] = (u8)(0x0u);
    goto L_492451;
    L_49241d: COVX(0x49241d);
    /* 49241d mov ecx, dword ptr [esi + 0xc] */
    ecx = rd32((gp(g, esi) + 0xc));
    /* 492420 and ecx, 0x3ffffff */
    const uint32_t t44 = (uint32_t)(ecx & 0x3ffffffu);
    ecx = t44;
    /* 492426 or ecx, 0x94000000 */
    const uint32_t t45 = (uint32_t)(ecx | 0x94000000u);
    ecx = t45;
    /* 49242c mov dword ptr [esi + 0xc], ecx */
    wr32((gp(g, esi) + 0xc), ecx);
    /* 49242f mov byte ptr [0x25effcc], 0x1 */
    g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
    /* 492436 jmp 0x492451 */
    fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
    goto L_492451;
    L_492451: COVX(0x492451);
    /* 492451 call 0x42a870 */
    PB_BREAK(); CALL(sub_42a870, 0x42a870u, 0x492456u, 0, 0);
    /* 492456 mov eax, dword ptr [edi + 0x4] */
    eax = rd32((gp(g, edi) + 0x4));
    /* 492459 mov esi, dword ptr [0x2670544] */
    esi = rd32(g + (uint32_t)(0x2670544u));
    /* 49245f mov dword ptr [esi + 0x20], eax */
    wr32((gp(g, esi) + 0x20), eax);
    goto L_492462;
    L_492462: COVX(0x492462);
    /* 492462 mov ecx, dword ptr [ebp + 0x14] */
    ecx = rd32((gp(g, ebp) + 0x14));
    /* 492465 fld dword ptr [ebp + 0x18] */
    const double t46 = (double)ldf((gp(g, ebp) + 0x18));
    /* 492468 mov dword ptr [esp + 0x14], ecx */
    wr32((gp(g, esp) + 0x14), ecx);
    /* 49246c call 0x8287c0 */
    { const double n0_ = t46; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x492471u, 1, 0);
    /* 492471 mov edi, eax */
    edi = eax;
    if (__builtin_expect(sa2v_relax_ptcl > 1, 0) && sa2v_relax_ptcl_skip(ebp)) goto L_49253a;   /* relax_ptcl: this particle is not drawn (the game's own "not drawn" exit, ftol < 0) */
    /* 492473 test edi, edi */
    const uint32_t t47 = (edi & edi);
    /* 492475 jl 0x49253a */
    if (((int32_t)t47 < 0)) {
    fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
    goto L_49253a;
    }
    fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
    goto L_49247b;
    L_49253a: COVX(0x49253a);
    /* 49253a mov ebp, dword ptr [ebp + 0x30] */
    ebp = rd32((gp(g, ebp) + 0x30));
    /* 49253d test ebp, ebp */
    const uint32_t t48 = (ebp & ebp);
    /* 49253f jne 0x492462 */
    if (t48 != 0) {
    fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
    goto L_492462;
    }
    fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
    goto L_492545;
    L_49247b: COVX(0x49247b);
    /* 49247b test bl, bl */
    const uint32_t t49 = (((ebx >> 0) & 0xFFu) & ((ebx >> 0) & 0xFFu));
    /* 49247d jns 0x49248f */
    if (!((int8_t)t49 < 0)) {
    fl_z = t49 == 0; fl_s = ((int8_t)t49 < 0);
    goto L_49248f;
    }
    fl_z = t49 == 0; fl_s = ((int8_t)t49 < 0);
    goto L_49247f;
    L_492545: COVX(0x492545);
    /* 492545 mov edi, dword ptr [esp + 0x10] */
    edi = rd32((gp(g, esp) + 0x10));
    goto L_492549;
    L_49248f: COVX(0x49248f);
    /* 49248f mov edx, dword ptr [esp + 0x10] */
    edx = rd32((gp(g, esp) + 0x10));
    /* 492493 mov eax, dword ptr [edx + 0x4] */
    eax = rd32((gp(g, edx) + 0x4));
    /* 492496 mov ecx, dword ptr [eax] */
    ecx = rd32(gp(g, eax));
    /* 492498 cmp dword ptr [ecx + 0x8], 0x0 */
    const uint32_t t50 = rd32((gp(g, ecx) + 0x8));
    const uint32_t t51 = 0x0u;
    /* 49249c je 0x49253a */
    if (t50 == t51) {
    fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
    goto L_49253a;
    }
    fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
    goto L_4924a2;
    L_49247f: COVX(0x49247f);
    /* 49247f mov ecx, dword ptr [esp + 0x14] */
    ecx = rd32((gp(g, esp) + 0x14));
    /* 492483 or eax, -0x1 */
    const uint32_t t52 = (uint32_t)(eax | 0xffffffffu);
    eax = t52;
    /* 492486 call 0x491e70 */
    CALL(sub_491e70, 0x491e70u, 0x49248bu, 0, 0);
    /* 49248b mov dword ptr [esp + 0x14], eax */
    wr32((gp(g, esp) + 0x14), eax);
    fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
    goto L_49248f;
    L_4924a2: COVX(0x4924a2);
    /* 4924a2 mov edx, dword ptr [esi + 0x20] */
    edx = rd32((gp(g, esi) + 0x20));
    /* 4924a5 mov ecx, dword ptr [edx] */
    ecx = rd32(gp(g, edx));
    /* 4924a7 lea eax, [edi + 2*edi] */
    eax = (uint32_t)(edi + 2*edi);
    /* 4924aa mov eax, dword ptr [ecx + 4*eax + 0x8] */
    eax = rd32(g + (uint32_t)(ecx + 4*eax + 0x8u));
    /* 4924ae mov edx, dword ptr [eax + 0xc] */
    edx = rd32((gp(g, eax) + 0xc));
    /* 4924b1 add edx, 0x4 */
    const uint32_t t53 = (uint32_t)(edx + 0x4u);
    edx = t53;
    /* 4924b4 mov dword ptr [esi + 0x8], edx */
    wr32((gp(g, esi) + 0x8), edx);
    /* 4924b7 mov edx, ebx */
    edx = ebx;
    /* 4924b9 shr edx, 0x3 */
    const uint32_t t54 = (uint32_t)(edx >> 3);
    edx = t54;
    /* 4924bc mov dword ptr [esi + 0x28], edi */
    wr32((gp(g, esi) + 0x28), edi);
    /* 4924bf mov eax, dword ptr [eax + 0xc] */
    eax = rd32((gp(g, eax) + 0xc));
    /* 4924c2 mov ecx, dword ptr [eax] */
    ecx = rd32(gp(g, eax));
    /* 4924c4 not edx */
    const uint32_t t55 = ~edx;
    edx = t55;
    /* 4924c6 and edx, 0x1 */
    const uint32_t t56 = (uint32_t)(edx & 0x1u);
    edx = t56;
    /* 4924c9 push edx */
    const uint32_t t57 = edx;
    esp -= 4; wr32(gp(g, esp), t57);
    /* 4924ca mov dword ptr [esi + 0x14], ecx */
    wr32((gp(g, esi) + 0x14), ecx);
    /* 4924cd call 0x491160 */
    CALL(sub_491160, 0x491160u, 0x4924d2u, 0, 0);
    /* 4924d2 add esp, 0x4 */
    const uint32_t t58 = (uint32_t)(esp + 0x4u);
    esp = t58;
    /* 4924d5 test ebx, 0x100 */
    const uint32_t t59 = (ebx & 0x100u);
    /* 4924db je 0x4924f2 */
    if (t59 == 0) {
    fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
    goto L_4924f2;
    }
    fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
    goto L_4924dd;
    L_4924f2: COVX(0x4924f2);
    /* 4924f2 fld dword ptr [0x8af004] */
    const double t60 = (double)ldf(g + (uint32_t)(0x8af004u));
    { const double n0_ = t60; x[0] = n0_; }
    goto L_4924f8;
    L_4924dd: COVX(0x4924dd);
    /* 4924dd fld dword ptr [0x8af004] */
    const double t61 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 4924e3 fcomp dword ptr [ebp + 0x38] */
    const unsigned t62 = cmpcc(t61, (double)ldf((gp(g, ebp) + 0x38)));
    /* 4924e6 fnstsw ax */
    ax_sw = X86C_FNSTSW(t62, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4924e8 test ah, 0x44 */
    /* 4924eb jnp 0x4924f2 */
    if (par8(((ax_sw >> 8) & 0x44u))) {
    goto L_4924f2;
    }
    goto L_4924ed;
    L_4924f8: COVX(0x4924f8);
    /* 4924f8 mov eax, dword ptr [esp + 0x14] */
    eax = rd32((gp(g, esp) + 0x14));
    /* 4924fc fstp dword ptr [esp + 0x18] */
    stf((gp(g, esp) + 0x18), (float)x[0]);
    /* 492500 fld dword ptr [ebp + 0x4] */
    const double t63 = (double)ldf((gp(g, ebp) + 0x4));
    /* 492503 mov ecx, dword ptr [ebp] */
    ecx = rd32(gp(g, ebp));
    /* 492506 fmul qword ptr [0x904e98] */
    const double t64 = R(t63 * ldd(g + (uint32_t)(0x904e98u)));
    /* 49250c push ebx */
    const uint32_t t65 = ebx;
    esp -= 4; wr32(gp(g, esp), t65);
    /* 49250d push eax */
    const uint32_t t66 = eax;
    esp -= 4; wr32(gp(g, esp), t66);
    /* 49250e push ecx */
    const uint32_t t67 = ecx;
    esp -= 4; wr32(gp(g, esp), t67);
    /* 49250f fstp dword ptr [esp + 0x28] */
    stf((gp(g, esp) + 0x28), (float)t64);
    /* 492513 sub esp, 0xc */
    const uint32_t t68 = (uint32_t)(esp - 0xcu);
    const uint32_t t69 = esp;
    esp = t68;
    /* 492516 fld dword ptr [esp + 0x34] */
    const double t70 = (double)ldf((gp(g, esp) + 0x34));
    /* 49251a lea ecx, [ebp + 0x8] */
    ecx = (uint32_t)(ebp + 0x8u);
    /* 49251d fst dword ptr [esp + 0x8] */
    stf((gp(g, esp) + 0x8), (float)t70);
    /* 492521 fstp dword ptr [esp + 0x4] */
    stf((gp(g, esp) + 0x4), (float)t70);
    /* 492525 fld dword ptr [esp + 0x30] */
    const double t71 = (double)ldf((gp(g, esp) + 0x30));
    /* 492529 fstp dword ptr [esp] */
    stf(gp(g, esp), (float)t71);
    /* 49252c call 0x4911e0 */
    CALL(sub_4911e0, 0x4911e0u, 0x492531u, 0, 0);
    /* 492531 mov esi, dword ptr [0x2670544] */
    esi = rd32(g + (uint32_t)(0x2670544u));
    /* 492537 add esp, 0x18 */
    const uint32_t t72 = (uint32_t)(esp + 0x18u);
    esp = t72;
    fl_z = t72 == 0; fl_s = ((int32_t)t72 < 0);
    goto L_49253a;
    L_4924ed: COVX(0x4924ed);
    /* 4924ed fld dword ptr [ebp + 0x38] */
    const double t73 = (double)ldf((gp(g, ebp) + 0x38));
    /* 4924f0 jmp 0x4924f8 */
    { const double n0_ = t73; x[0] = n0_; }
    goto L_4924f8;

out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_491bf0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_491bf0(s, g, SELF, 0); }
static __attribute__((noinline)) void *nat_491bf0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x491BF0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_PART, body_491bf0(s, g, SELF, 2), body_491bf0(s, g, SELF, 1)); } else body_491bf0_pc53(s, g, SELF);
    return memory;
}
static inline __attribute__((always_inline)) void body_491160(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_491160: COVX(0x491160);
    /* 491160 sub esp, 0x30 */
    const uint32_t t0 = (uint32_t)(esp - 0x30u);
    const uint32_t t1 = esp;
    esp = t0;
    /* 491163 push 0x30 */
    const uint32_t t2 = 0x30u;
    esp -= 4; wr32(gp(g, esp), t2);
    /* 491165 lea eax, [esp + 0x4] */
    eax = (uint32_t)(esp + 0x4u);
    /* 491169 push 0x0 */
    const uint32_t t3 = 0x0u;
    esp -= 4; wr32(gp(g, esp), t3);
    /* 49116b push eax */
    const uint32_t t4 = eax;
    esp -= 4; wr32(gp(g, esp), t4);
    /* 49116c call 0x7acde0 */
    CALL(sub_7acde0, 0x7acde0u, 0x491171u, 0, 0);
    /* 491171 fld1  */
    /* 491173 fst dword ptr [esp + 0xc] */
    stf((gp(g, esp) + 0xc), (float)1.0);
    /* 491177 add esp, 0xc */
    const uint32_t t5 = (uint32_t)(esp + 0xcu);
    esp = t5;
    /* 49117a fst dword ptr [esp + 0x14] */
    stf((gp(g, esp) + 0x14), (float)1.0);
    /* 49117e push 0x0 */
    const uint32_t t6 = 0x0u;
    esp -= 4; wr32(gp(g, esp), t6);
    /* 491180 lea ecx, [esp + 0x4] */
    ecx = (uint32_t)(esp + 0x4u);
    /* 491184 fstp dword ptr [esp + 0x2c] */
    stf((gp(g, esp) + 0x2c), (float)1.0);
    /* 491188 call 0x41fde0 */
    CALL(sub_41fde0, 0x41fde0u, 0x49118du, 0, 0);
    /* 49118d mov ecx, dword ptr [0x1a557bc] */
    ecx = rd32(g + (uint32_t)(0x1a557bcu));
    /* 491193 add esp, 0x4 */
    const uint32_t t7 = (uint32_t)(esp + 0x4u);
    esp = t7;
    /* 491196 push ecx */
    const uint32_t t8 = ecx;
    esp -= 4; wr32(gp(g, esp), t8);
    /* 491197 mov eax, 0x1af1160 */
    eax = 0x1af1160u;
    /* 49119c call 0x424350 */
    CALL(sub_424350, 0x424350u, 0x4911a1u, 0, 0);
    /* 4911a1 cmp dword ptr [esp + 0x34], 0x0 */
    const uint32_t t9 = rd32((gp(g, esp) + 0x34));
    const uint32_t t10 = 0x0u;
    /* 4911a6 je 0x4911b4 */
    if (t9 == t10) {
    fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
    goto L_4911b4;
    }
    fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
    goto L_4911a8;
    L_4911b4: COVX(0x4911b4);
    /* 4911b4 call 0x429170 */
    CALL(sub_429170, 0x429170u, 0x4911b9u, 0, 0);
    goto L_4911b9;
    L_4911a8: COVX(0x4911a8);
    /* 4911a8 call 0x4293b0 */
    CALL(sub_4293b0, 0x4293b0u, 0x4911adu, 0, 0);
    /* 4911ad call 0x4292e0 */
    CALL(sub_4292e0, 0x4292e0u, 0x4911b2u, 0, 0);
    /* 4911b2 jmp 0x4911b9 */
    goto L_4911b9;
    L_4911b9: COVX(0x4911b9);
    /* 4911b9 cmp dword ptr [0x1aefc38], 0x0 */
    const uint32_t t11 = rd32(g + (uint32_t)(0x1aefc38u));
    const uint32_t t12 = 0x0u;
    /* 4911c0 je 0x4911cf */
    if (t11 == t12) {
    fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
    goto L_4911cf;
    }
    fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
    goto L_4911c2;
    L_4911cf: COVX(0x4911cf);
    /* 4911cf mov eax, 0x2 */
    eax = 0x2u;
    /* 4911d4 add esp, 0x30 */
    const uint32_t t13 = (uint32_t)(esp + 0x30u);
    esp = t13;
    /* 4911d7 jmp 0x41b1f0 */
    TAILJMP(sub_41b1f0, 0x41b1f0u);
    goto out;
    L_4911c2: COVX(0x4911c2);
    /* 4911c2 mov eax, 0x3 */
    eax = 0x3u;
    /* 4911c7 add esp, 0x30 */
    const uint32_t t14 = (uint32_t)(esp + 0x30u);
    esp = t14;
    /* 4911ca jmp 0x41b1f0 */
    TAILJMP(sub_41b1f0, 0x41b1f0u);
    goto out;

out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_491160_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_491160(s, g, SELF, 0); }
static __attribute__((noinline)) void *nat_491160(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x491160U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_PART, body_491160(s, g, SELF, 2), body_491160(s, g, SELF, 1)); } else body_491160_pc53(s, g, SELF);
    return memory;
}
static inline __attribute__((always_inline)) void body_4911e0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
#include "sa2v_quadfast.inc"   /* quad_fast (tools/partnat/gen.sh inserts this line) */
    L_4911e0: COVX(0x4911e0);
    /* 4911e0 sub esp, 0x5c */
    const uint32_t t0 = (uint32_t)(esp - 0x5cu);
    const uint32_t t1 = esp;
    esp = t0;
    /* 4911e3 push ebx */
    const uint32_t t2 = ebx;
    esp -= 4; wr32(gp(g, esp), t2);
    /* 4911e4 push ebp */
    const uint32_t t3 = ebp;
    esp -= 4; wr32(gp(g, esp), t3);
    /* 4911e5 mov ebp, dword ptr [esp + 0x78] */
    ebp = rd32((gp(g, esp) + 0x78));
    /* 4911e9 push esi */
    const uint32_t t4 = esi;
    esp -= 4; wr32(gp(g, esp), t4);
    /* 4911ea mov esi, dword ptr [0x1a557fc] */
    esi = rd32(g + (uint32_t)(0x1a557fcu));
    /* 4911f0 xor ebx, ebx */
    ebx = 0u;
    /* 4911f2 push ebx */
    const uint32_t t5 = ebx;
    esp -= 4; wr32(gp(g, esp), t5);
    /* 4911f3 lea edx, [esp + 0x10] */
    edx = (uint32_t)(esp + 0x10u);
    /* 4911f7 mov eax, esi */
    eax = esi;
    /* 4911f9 call 0x426cc0 */
    LEAF_426CC0(0x4911feu);
    /* 4911fe fld dword ptr [0x8af004] */
    const double t6 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 491204 fld dword ptr [esp + 0x18] */
    const double t7 = (double)ldf((gp(g, esp) + 0x18));
    /* 491208 add esp, 0x4 */
    const uint32_t t8 = (uint32_t)(esp + 0x4u);
    esp = t8;
    /* 49120b fcom st(1) */
    const unsigned t9 = cmpcc(t7, t6);
    /* 49120d fnstsw ax */
    ax_sw = X86C_FNSTSW(t9, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 49120f test ah, 0x41 */
    /* 491212 je 0x4915ee */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    { const double n0_ = t7; const double n1_ = t6; x[0] = n0_; x[1] = n1_; }
    goto L_4915ee;
    }
    { const double n0_ = t7; const double n1_ = t6; x[0] = n0_; x[1] = n1_; }
    goto L_491218;
    L_4915ee: COVX(0x4915ee); pn_cnt.quad_early++;
    /* 4915ee pop esi */
    const uint32_t t10 = rd32(gp(g, esp));
    esp += 4;
    esi = t10;
    /* 4915ef fstp st(1) */
    /* 4915f1 pop ebp */
    const uint32_t t11 = rd32(gp(g, esp));
    esp += 4;
    ebp = t11;
    /* 4915f2 fstp st(0) */
    /* 4915f4 pop ebx */
    const uint32_t t12 = rd32(gp(g, esp));
    esp += 4;
    ebx = t12;
    /* 4915f5 add esp, 0x5c */
    const uint32_t t13 = (uint32_t)(esp + 0x5cu);
    esp = t13;
    /* 4915f8 ret  */
    esp += 4;
    goto out;
    L_491218: COVX(0x491218);
    /* 491218 mov al, byte ptr [esp + 0x80] */
    eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0x80u)]) & 0xFFu) << 0);
    /* 49121f test al, 0x10 */
    const uint32_t t14 = (((eax >> 0) & 0xFFu) & 0x10u);
    /* 491221 je 0x491239 */
    if (t14 == 0) {
    fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
    goto L_491239;
    }
    fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
    goto L_491223;
    L_491239: COVX(0x491239);
    /* 491239 fxch st(1) */
    /* 49123b fst dword ptr [esp + 0x18] */
    stf((gp(g, esp) + 0x18), (float)x[1]);
    /* 49123f fst dword ptr [esp + 0x1c] */
    stf((gp(g, esp) + 0x1c), (float)x[1]);
    /* 491243 fld1  */
    /* 491245 fst dword ptr [esp + 0x20] */
    stf((gp(g, esp) + 0x20), (float)1.0);
    /* 491249 fst dword ptr [esp + 0x24] */
    stf((gp(g, esp) + 0x24), (float)1.0);
    /* 49124d fxch st(2) */
    /* 49124f fxch st(1) */
    { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = 1.0; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    goto L_491251;
    L_491223: COVX(0x491223);
    /* 491223 fld1  */
    /* 491225 fst dword ptr [esp + 0x18] */
    stf((gp(g, esp) + 0x18), (float)1.0);
    /* 491229 fst dword ptr [esp + 0x1c] */
    stf((gp(g, esp) + 0x1c), (float)1.0);
    /* 49122d fxch st(2) */
    /* 49122f fst dword ptr [esp + 0x20] */
    stf((gp(g, esp) + 0x20), (float)x[1]);
    /* 491233 fst dword ptr [esp + 0x24] */
    stf((gp(g, esp) + 0x24), (float)x[1]);
    /* 491237 jmp 0x491251 */
    { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = 1.0; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    goto L_491251;
    L_491251: COVX(0x491251);
    /* 491251 test al, 0x20 */
    const uint32_t t15 = (((eax >> 0) & 0xFFu) & 0x20u);
    /* 491253 jne 0x491257 */
    if (t15 != 0) {
    fl_z = t15 == 0; fl_s = ((int8_t)t15 < 0);
    goto L_491257;
    }
    fl_z = t15 == 0; fl_s = ((int8_t)t15 < 0);
    goto L_491255;
    L_491257: COVX(0x491257);
    /* 491257 mov edx, dword ptr [esp + 0x78] */
    edx = rd32((gp(g, esp) + 0x78));
    /* 49125b fst dword ptr [esp + 0x28] */
    stf((gp(g, esp) + 0x28), (float)x[0]);
    /* 49125f fstp dword ptr [esp + 0x30] */
    stf((gp(g, esp) + 0x30), (float)x[0]);
    /* 491263 fxch st(1) */
    /* 491265 fst dword ptr [esp + 0x2c] */
    stf((gp(g, esp) + 0x2c), (float)x[2]);
    /* 491269 fstp dword ptr [esp + 0x34] */
    stf((gp(g, esp) + 0x34), (float)x[2]);
    /* 49126d test edx, 0xffff */
    const uint32_t t16 = (edx & 0xffffu);
    /* 491273 je 0x491376 */
    if (t16 == 0) {
    { const double n0_ = x[1]; x[0] = n0_; }
    fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
    goto L_491376;
    }
    { const double n0_ = x[1]; x[0] = n0_; }
    fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
    goto L_491279;
    L_491255: COVX(0x491255);
    /* 491255 fxch st(2) */
    { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
    goto L_491257;
    L_491376: COVX(0x491376);
    /* 491376 fld dword ptr [esp + 0xc] */
    const double t17 = (double)ldf((gp(g, esp) + 0xc));
    /* 49137a fld st(0) */
    /* 49137c fld dword ptr [esp + 0x70] */
    const double t18 = (double)ldf((gp(g, esp) + 0x70));
    /* 491380 fld st(0) */
    /* 491382 fsubp st(2), st */
    const double t19 = R(t17 - t18);
    /* 491384 fxch st(1) */
    /* 491386 fstp dword ptr [esp + 0x44] */
    stf((gp(g, esp) + 0x44), (float)t19);
    /* 49138a fld dword ptr [esp + 0x44] */
    const double t20 = (double)ldf((gp(g, esp) + 0x44));
    /* 49138e fstp dword ptr [esp + 0x38] */
    stf((gp(g, esp) + 0x38), (float)t20);
    /* 491392 faddp st(1), st */
    const double t21 = R(t17 + t18);
    /* 491394 fstp dword ptr [esp + 0x5c] */
    stf((gp(g, esp) + 0x5c), (float)t21);
    /* 491398 fld dword ptr [esp + 0x5c] */
    const double t22 = (double)ldf((gp(g, esp) + 0x5c));
    /* 49139c fstp dword ptr [esp + 0x50] */
    stf((gp(g, esp) + 0x50), (float)t22);
    /* 4913a0 fadd dword ptr [esp + 0x6c] */
    const double t23 = R(x[0] + (double)ldf((gp(g, esp) + 0x6c)));
    /* 4913a4 fstp dword ptr [esp + 0x64] */
    stf((gp(g, esp) + 0x64), (float)t23);
    /* 4913a8 fld dword ptr [esp + 0x64] */
    const double t24 = (double)ldf((gp(g, esp) + 0x64));
    /* 4913ac fst dword ptr [esp + 0x58] */
    stf((gp(g, esp) + 0x58), (float)t24);
    /* 4913b0 fst dword ptr [esp + 0x4c] */
    stf((gp(g, esp) + 0x4c), (float)t24);
    /* 4913b4 fst dword ptr [esp + 0x40] */
    stf((gp(g, esp) + 0x40), (float)t24);
    /* 4913b8 test al, 0x40 */
    const uint32_t t25 = (((eax >> 0) & 0xFFu) & 0x40u);
    /* 4913ba je 0x4913e2 */
    if (t25 == 0) {
    { const double n0_ = t24; x[0] = n0_; }
    fl_z = t25 == 0; fl_s = ((int8_t)t25 < 0);
    goto L_4913e2;
    }
    { const double n0_ = t24; x[0] = n0_; }
    fl_z = t25 == 0; fl_s = ((int8_t)t25 < 0);
    goto L_4913bc;
    L_491279: COVX(0x491279);
    /* 491279 fld dword ptr [esp + 0x70] */
    const double t26 = (double)ldf((gp(g, esp) + 0x70));
    /* 49127d lea eax, [esi + 0x30] */
    eax = (uint32_t)(esi + 0x30u);
    /* 491280 fld st(0) */
    /* 491282 push edi */
    const uint32_t t27 = edi;
    esp -= 4; wr32(gp(g, esp), t27);
    /* 491283 fchs  */
    const double t28 = -t26;
    /* 491285 fstp dword ptr [esp + 0x48] */
    stf((gp(g, esp) + 0x48), (float)t28);
    /* 491289 fld dword ptr [esp + 0x48] */
    const double t29 = (double)ldf((gp(g, esp) + 0x48));
    /* 49128d fstp dword ptr [esp + 0x3c] */
    stf((gp(g, esp) + 0x3c), (float)t29);
    /* 491291 fst dword ptr [esp + 0x60] */
    stf((gp(g, esp) + 0x60), (float)t26);
    /* 491295 fstp dword ptr [esp + 0x54] */
    stf((gp(g, esp) + 0x54), (float)t26);
    /* 491299 fld dword ptr [esp + 0x78] */
    const double t30 = (double)ldf((gp(g, esp) + 0x78));
    /* 49129d fld st(0) */
    /* 49129f fchs  */
    const double t31 = -t30;
    /* 4912a1 fstp dword ptr [esp + 0x58] */
    stf((gp(g, esp) + 0x58), (float)t31);
    /* 4912a5 fld dword ptr [esp + 0x58] */
    const double t32 = (double)ldf((gp(g, esp) + 0x58));
    /* 4912a9 fstp dword ptr [esp + 0x40] */
    stf((gp(g, esp) + 0x40), (float)t32);
    /* 4912ad fst dword ptr [esp + 0x64] */
    stf((gp(g, esp) + 0x64), (float)t30);
    /* 4912b1 fstp dword ptr [esp + 0x4c] */
    stf((gp(g, esp) + 0x4c), (float)t30);
    /* 4912b5 fld dword ptr [esp + 0x70] */
    const double t33 = (double)ldf((gp(g, esp) + 0x70));
    /* 4912b9 fst dword ptr [esp + 0x68] */
    stf((gp(g, esp) + 0x68), (float)t33);
    /* 4912bd fst dword ptr [esp + 0x5c] */
    stf((gp(g, esp) + 0x5c), (float)t33);
    /* 4912c1 fst dword ptr [esp + 0x50] */
    stf((gp(g, esp) + 0x50), (float)t33);
    /* 4912c5 fstp dword ptr [esp + 0x44] */
    stf((gp(g, esp) + 0x44), (float)t33);
    /* 4912c9 cmp eax, dword ptr [0x2670588] */
    const uint32_t t34 = eax;
    const uint32_t t35 = rd32(g + (uint32_t)(0x2670588u));
    /* 4912cf ja 0x4912e2 */
    if (t34 > t35) {
    fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
    goto L_4912e2;
    }
    fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
    goto L_4912d1;
    L_4913e2: COVX(0x4913e2);
    /* 4913e2 fld dword ptr [esp + 0x10] */
    const double t36 = (double)ldf((gp(g, esp) + 0x10));
    /* 4913e6 fld st(0) */
    /* 4913e8 fld dword ptr [esp + 0x74] */
    const double t37 = (double)ldf((gp(g, esp) + 0x74));
    /* 4913ec fld st(0) */
    /* 4913ee fsubp st(2), st */
    const double t38 = R(t36 - t37);
    /* 4913f0 fxch st(1) */
    /* 4913f2 fstp dword ptr [esp + 0x54] */
    stf((gp(g, esp) + 0x54), (float)t38);
    /* 4913f6 fld dword ptr [esp + 0x54] */
    const double t39 = (double)ldf((gp(g, esp) + 0x54));
    /* 4913fa fstp dword ptr [esp + 0x3c] */
    stf((gp(g, esp) + 0x3c), (float)t39);
    /* 4913fe faddp st(1), st */
    const double t40 = R(t36 + t37);
    /* 491400 fstp dword ptr [esp + 0x60] */
    stf((gp(g, esp) + 0x60), (float)t40);
    /* 491404 fld dword ptr [esp + 0x60] */
    const double t41 = (double)ldf((gp(g, esp) + 0x60));
    /* 491408 fstp dword ptr [esp + 0x48] */
    stf((gp(g, esp) + 0x48), (float)t41);
    goto L_49140c;
    L_4913bc: COVX(0x4913bc);
    /* 4913bc fld dword ptr [esp + 0x74] */
    const double t42 = (double)ldf((gp(g, esp) + 0x74));
    /* 4913c0 fadd st(0), st */
    const double t43 = R(t42 + t42);
    /* 4913c2 fld dword ptr [esp + 0x10] */
    const double t44 = (double)ldf((gp(g, esp) + 0x10));
    /* 4913c6 fld st(0) */
    /* 4913c8 faddp st(2), st */
    const double t45 = R(t43 + t44);
    /* 4913ca fxch st(1) */
    /* 4913cc fstp dword ptr [esp + 0x60] */
    stf((gp(g, esp) + 0x60), (float)t45);
    /* 4913d0 fld dword ptr [esp + 0x60] */
    const double t46 = (double)ldf((gp(g, esp) + 0x60));
    /* 4913d4 fstp dword ptr [esp + 0x48] */
    stf((gp(g, esp) + 0x48), (float)t46);
    /* 4913d8 fst dword ptr [esp + 0x54] */
    stf((gp(g, esp) + 0x54), (float)t44);
    /* 4913dc fstp dword ptr [esp + 0x3c] */
    stf((gp(g, esp) + 0x3c), (float)t44);
    /* 4913e0 jmp 0x49140c */
    goto L_49140c;
    L_4912e2: COVX(0x4912e2);
    /* 4912e2 cmp esi, ebx */
    const uint32_t t47 = esi;
    const uint32_t t48 = ebx;
    /* 4912e4 je 0x491309 */
    if (t47 == t48) {
    fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
    goto L_491309;
    }
    fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
    goto L_4912e6;
    L_4912d1: COVX(0x4912d1);
    /* 4912d1 mov ecx, 0xc */
    ecx = 0xcu;
    /* 4912d6 mov edi, eax */
    edi = eax;
    /* 4912d8 rep movsd dword ptr es:[edi], dword ptr [esi] */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 4912da mov esi, eax */
    esi = eax;
    /* 4912dc mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    goto L_4912e2;
    L_49140c: COVX(0x49140c);
    /* 49140c mov eax, dword ptr [0x1933f0c] */
    eax = rd32(g + (uint32_t)(0x1933f0cu));
    /* 491411 fld dword ptr [esp + 0x38] */
    const double t49 = (double)ldf((gp(g, esp) + 0x38));
    /* 491415 mov ecx, dword ptr [0x1933ef8] */
    ecx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 49141b mov dword ptr [0x1933f08], eax */
    wr32(g + (uint32_t)(0x1933f08u), eax);
    /* 491420 add eax, ecx */
    const uint32_t t50 = (uint32_t)(eax + ecx);
    eax = t50;
    /* 491422 mov dword ptr [0x1933efc], 0x98 */
    wr32(g + (uint32_t)(0x1933efcu), 0x98u);
    /* 49142c mov dword ptr [0x1933f00], ebx */
    wr32(g + (uint32_t)(0x1933f00u), ebx);
    /* 491432 mov dword ptr [0x1933f04], 0x4 */
    wr32(g + (uint32_t)(0x1933f04u), 0x4u);
    /* 49143c mov dword ptr [0x1933f10], ebx */
    wr32(g + (uint32_t)(0x1933f10u), ebx);
    /* 491442 mov dword ptr [0x1933f14], ebx */
    wr32(g + (uint32_t)(0x1933f14u), ebx);
    /* 491448 fstp dword ptr [eax] */
    stf(gp(g, eax), (float)t49);
    /* 49144a fld dword ptr [esp + 0x3c] */
    const double t51 = (double)ldf((gp(g, esp) + 0x3c));
    /* 49144e add eax, 0x4 */
    const uint32_t t52 = (uint32_t)(eax + 0x4u);
    eax = t52;
    /* 491451 fstp dword ptr [eax] */
    stf(gp(g, eax), (float)t51);
    /* 491453 fld dword ptr [esp + 0x40] */
    const double t53 = (double)ldf((gp(g, esp) + 0x40));
    /* 491457 fstp dword ptr [eax + 0x4] */
    stf((gp(g, eax) + 0x4), (float)t53);
    /* 49145a mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 491460 mov edx, dword ptr [0x1933ef8] */
    edx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 491466 fld dword ptr [esp + 0x18] */
    const double t54 = (double)ldf((gp(g, esp) + 0x18));
    /* 49146a add ecx, 0xc */
    const uint32_t t55 = (uint32_t)(ecx + 0xcu);
    ecx = t55;
    /* 49146d mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 491473 rol ebp, 0x8 */
    const uint32_t t56 = (uint32_t)(((ebp << 8) | (ebp >> 24)) & 0xffffffffu);
    ebp = t56;
    /* 491476 ror ebp, 0x8 */
    const uint32_t t57 = (uint32_t)(((ebp << 24) | (ebp >> 8)) & 0xffffffffu);
    ebp = t57;
    /* 491479 mov eax, ebp */
    eax = ebp;
    /* 49147b mov dword ptr [edx + ecx], eax */
    wr32(g + (uint32_t)(edx + ecx), eax);
    /* 49147e mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 491484 mov edx, dword ptr [0x1933ef8] */
    edx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 49148a add ecx, 0x4 */
    const uint32_t t58 = (uint32_t)(ecx + 0x4u);
    ecx = t58;
    /* 49148d mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 491493 fstp dword ptr [ecx + edx] */
    stf(g + (uint32_t)(ecx + edx), (float)t54);
    /* 491496 fld dword ptr [esp + 0x28] */
    const double t59 = (double)ldf((gp(g, esp) + 0x28));
    /* 49149a add ecx, edx */
    const uint32_t t60 = (uint32_t)(ecx + edx);
    ecx = t60;
    /* 49149c fstp dword ptr [ecx + 0x4] */
    stf((gp(g, ecx) + 0x4), (float)t59);
    /* 49149f mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 4914a5 mov edx, dword ptr [0x1933ef8] */
    edx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 4914ab fld dword ptr [esp + 0x44] */
    const double t61 = (double)ldf((gp(g, esp) + 0x44));
    /* 4914af add ecx, 0x8 */
    const uint32_t t62 = (uint32_t)(ecx + 0x8u);
    ecx = t62;
    /* 4914b2 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 4914b8 fstp dword ptr [ecx + edx] */
    stf(g + (uint32_t)(ecx + edx), (float)t61);
    /* 4914bb fld dword ptr [esp + 0x48] */
    const double t63 = (double)ldf((gp(g, esp) + 0x48));
    /* 4914bf add ecx, edx */
    const uint32_t t64 = (uint32_t)(ecx + edx);
    ecx = t64;
    /* 4914c1 fstp dword ptr [ecx + 0x4] */
    stf((gp(g, ecx) + 0x4), (float)t63);
    /* 4914c4 add ecx, 0x4 */
    const uint32_t t65 = (uint32_t)(ecx + 0x4u);
    ecx = t65;
    /* 4914c7 fld dword ptr [esp + 0x4c] */
    const double t66 = (double)ldf((gp(g, esp) + 0x4c));
    /* 4914cb fstp dword ptr [ecx + 0x4] */
    stf((gp(g, ecx) + 0x4), (float)t66);
    /* 4914ce mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 4914d4 mov edx, dword ptr [0x1933ef8] */
    edx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 4914da fld dword ptr [esp + 0x1c] */
    const double t67 = (double)ldf((gp(g, esp) + 0x1c));
    /* 4914de add ecx, 0xc */
    const uint32_t t68 = (uint32_t)(ecx + 0xcu);
    ecx = t68;
    /* 4914e1 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 4914e7 mov dword ptr [edx + ecx], eax */
    wr32(g + (uint32_t)(edx + ecx), eax);
    /* 4914ea mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 4914f0 mov edx, dword ptr [0x1933ef8] */
    edx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 4914f6 add ecx, 0x4 */
    const uint32_t t69 = (uint32_t)(ecx + 0x4u);
    ecx = t69;
    /* 4914f9 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 4914ff fstp dword ptr [ecx + edx] */
    stf(g + (uint32_t)(ecx + edx), (float)t67);
    /* 491502 fld dword ptr [esp + 0x2c] */
    const double t70 = (double)ldf((gp(g, esp) + 0x2c));
    /* 491506 add ecx, edx */
    const uint32_t t71 = (uint32_t)(ecx + edx);
    ecx = t71;
    /* 491508 fstp dword ptr [ecx + 0x4] */
    stf((gp(g, ecx) + 0x4), (float)t70);
    /* 49150b mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 491511 mov edx, dword ptr [0x1933ef8] */
    edx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 491517 fld dword ptr [esp + 0x50] */
    const double t72 = (double)ldf((gp(g, esp) + 0x50));
    /* 49151b add ecx, 0x8 */
    const uint32_t t73 = (uint32_t)(ecx + 0x8u);
    ecx = t73;
    /* 49151e mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 491524 fstp dword ptr [ecx + edx] */
    stf(g + (uint32_t)(ecx + edx), (float)t72);
    /* 491527 fld dword ptr [esp + 0x54] */
    const double t74 = (double)ldf((gp(g, esp) + 0x54));
    /* 49152b add ecx, edx */
    const uint32_t t75 = (uint32_t)(ecx + edx);
    ecx = t75;
    /* 49152d fstp dword ptr [ecx + 0x4] */
    stf((gp(g, ecx) + 0x4), (float)t74);
    /* 491530 add ecx, 0x4 */
    const uint32_t t76 = (uint32_t)(ecx + 0x4u);
    ecx = t76;
    /* 491533 fld dword ptr [esp + 0x58] */
    const double t77 = (double)ldf((gp(g, esp) + 0x58));
    /* 491537 fstp dword ptr [ecx + 0x4] */
    stf((gp(g, ecx) + 0x4), (float)t77);
    /* 49153a mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 491540 mov edx, dword ptr [0x1933ef8] */
    edx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 491546 add ecx, 0xc */
    const uint32_t t78 = (uint32_t)(ecx + 0xcu);
    ecx = t78;
    /* 491549 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 49154f mov dword ptr [edx + ecx], eax */
    wr32(g + (uint32_t)(edx + ecx), eax);
    /* 491552 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 491558 mov edx, dword ptr [0x1933ef8] */
    edx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 49155e add ecx, 0x4 */
    const uint32_t t79 = (uint32_t)(ecx + 0x4u);
    ecx = t79;
    /* 491561 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 491567 add ecx, edx */
    const uint32_t t80 = (uint32_t)(ecx + edx);
    ecx = t80;
    /* 491569 fld dword ptr [esp + 0x20] */
    const double t81 = (double)ldf((gp(g, esp) + 0x20));
    /* 49156d pop esi */
    const uint32_t t82 = rd32(gp(g, esp));
    esp += 4;
    esi = t82;
    /* 49156e fstp dword ptr [ecx] */
    stf(gp(g, ecx), (float)t81);
    /* 491570 pop ebp */
    const uint32_t t83 = rd32(gp(g, esp));
    esp += 4;
    ebp = t83;
    /* 491571 fld dword ptr [esp + 0x28] */
    const double t84 = (double)ldf((gp(g, esp) + 0x28));
    /* 491575 pop ebx */
    const uint32_t t85 = rd32(gp(g, esp));
    esp += 4;
    ebx = t85;
    /* 491576 fstp dword ptr [ecx + 0x4] */
    stf((gp(g, ecx) + 0x4), (float)t84);
    /* 491579 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 49157f mov edx, dword ptr [0x1933ef8] */
    edx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 491585 fld dword ptr [esp + 0x50] */
    const double t86 = (double)ldf((gp(g, esp) + 0x50));
    /* 491589 add ecx, 0x8 */
    const uint32_t t87 = (uint32_t)(ecx + 0x8u);
    ecx = t87;
    /* 49158c mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 491592 fstp dword ptr [ecx + edx] */
    stf(g + (uint32_t)(ecx + edx), (float)t86);
    /* 491595 fld dword ptr [esp + 0x54] */
    const double t88 = (double)ldf((gp(g, esp) + 0x54));
    /* 491599 add ecx, edx */
    const uint32_t t89 = (uint32_t)(ecx + edx);
    ecx = t89;
    /* 49159b fstp dword ptr [ecx + 0x4] */
    stf((gp(g, ecx) + 0x4), (float)t88);
    /* 49159e add ecx, 0x4 */
    const uint32_t t90 = (uint32_t)(ecx + 0x4u);
    ecx = t90;
    /* 4915a1 fstp dword ptr [ecx + 0x4] */
    stf((gp(g, ecx) + 0x4), (float)x[0]);
    /* 4915a4 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 4915aa mov edx, dword ptr [0x1933ef8] */
    edx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 4915b0 fld dword ptr [esp + 0x18] */
    const double t91 = (double)ldf((gp(g, esp) + 0x18));
    /* 4915b4 add ecx, 0xc */
    const uint32_t t92 = (uint32_t)(ecx + 0xcu);
    ecx = t92;
    /* 4915b7 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 4915bd mov dword ptr [edx + ecx], eax */
    wr32(g + (uint32_t)(edx + ecx), eax);
    /* 4915c0 mov eax, dword ptr [0x1933f0c] */
    eax = rd32(g + (uint32_t)(0x1933f0cu));
    /* 4915c5 mov ecx, dword ptr [0x1933ef8] */
    ecx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 4915cb add eax, 0x4 */
    const uint32_t t93 = (uint32_t)(eax + 0x4u);
    eax = t93;
    /* 4915ce mov dword ptr [0x1933f0c], eax */
    wr32(g + (uint32_t)(0x1933f0cu), eax);
    /* 4915d3 fstp dword ptr [eax + ecx] */
    stf(g + (uint32_t)(eax + ecx), (float)t91);
    /* 4915d6 fld dword ptr [esp + 0x28] */
    const double t94 = (double)ldf((gp(g, esp) + 0x28));
    /* 4915da add eax, ecx */
    const uint32_t t95 = (uint32_t)(eax + ecx);
    eax = t95;
    /* 4915dc fstp dword ptr [eax + 0x4] */
    stf((gp(g, eax) + 0x4), (float)t94);
    /* 4915df add dword ptr [0x1933f0c], 0x8 */
    const uint32_t t96 = (uint32_t)(rd32(g + (uint32_t)(0x1933f0cu)) + 0x8u);
    wr32(g + (uint32_t)(0x1933f0cu), t96);
    /* 4915e6 add esp, 0x5c */
    const uint32_t t97 = (uint32_t)(esp + 0x5cu);
    esp = t97;
    /* 4915e9 jmp 0x41c070 */
    PN_MUT_HOOK(2, g[(uint32_t)(rd32(g + 0x1933EF8u) + rd32(g + 0x1933F08u))] ^= 1u);
    TAILJMP(sub_41c070, 0x41c070u);
    goto out;
    L_491309: COVX(0x491309);
    /* 491309 sub esp, 0xc */
    const uint32_t t98 = (uint32_t)(esp - 0xcu);
    const uint32_t t99 = esp;
    esp = t98;
    /* 49130c fstp dword ptr [esp + 0x8] */
    stf((gp(g, esp) + 0x8), (float)x[0]);
    /* 491310 mov eax, esi */
    eax = esi;
    /* 491312 fld dword ptr [esp + 0x20] */
    const double t100 = (double)ldf((gp(g, esp) + 0x20));
    /* 491316 fstp dword ptr [esp + 0x4] */
    stf((gp(g, esp) + 0x4), (float)t100);
    /* 49131a fld dword ptr [esp + 0x1c] */
    const double t101 = (double)ldf((gp(g, esp) + 0x1c));
    /* 49131e fstp dword ptr [esp] */
    stf(gp(g, esp), (float)t101);
    /* 491321 call 0x427470 */
    LEAF_427470(0x491326u);
    /* 491326 add esp, 0xc */
    const uint32_t t102 = (uint32_t)(esp + 0xcu);
    esp = t102;
    /* 491329 cmp edx, ebx */
    const uint32_t t103 = edx;
    const uint32_t t104 = ebx;
    /* 49132b je 0x49133a */
    if (t103 == t104) {
    fl_z = (uint32_t)t103 == (uint32_t)t104; fl_s = ((int32_t)(uint32_t)(t103 - t104) < 0);
    goto L_49133a;
    }
    fl_z = (uint32_t)t103 == (uint32_t)t104; fl_s = ((int32_t)(uint32_t)(t103 - t104) < 0);
    goto L_49132d;
    L_4912e6: COVX(0x4912e6);
    /* 4912e6 push 0x30 */
    const uint32_t t105 = 0x30u;
    esp -= 4; wr32(gp(g, esp), t105);
    /* 4912e8 fstp st(0) */
    /* 4912ea push ebx */
    const uint32_t t106 = ebx;
    esp -= 4; wr32(gp(g, esp), t106);
    /* 4912eb push esi */
    const uint32_t t107 = esi;
    esp -= 4; wr32(gp(g, esp), t107);
    /* 4912ec call 0x7acde0 */
    CALL(sub_7acde0, 0x7acde0u, 0x4912f1u, 0, 0);
    /* 4912f1 fld1  */
    /* 4912f3 mov edx, dword ptr [esp + 0x88] */
    edx = rd32((gp(g, esp) + 0x88));
    /* 4912fa fst dword ptr [esi] */
    stf(gp(g, esi), (float)1.0);
    /* 4912fc fst dword ptr [esi + 0x14] */
    stf((gp(g, esi) + 0x14), (float)1.0);
    /* 4912ff add esp, 0xc */
    const uint32_t t108 = (uint32_t)(esp + 0xcu);
    esp = t108;
    /* 491302 fstp dword ptr [esi + 0x28] */
    stf((gp(g, esi) + 0x28), (float)1.0);
    /* 491305 fld dword ptr [esp + 0x18] */
    const double t109 = (double)ldf((gp(g, esp) + 0x18));
    { const double n0_ = t109; x[0] = n0_; }
    fl_z = t108 == 0; fl_s = ((int32_t)t108 < 0);
    goto L_491309;
    L_49133a: COVX(0x49133a);
    /* 49133a lea ecx, [esp + 0x3c] */
    ecx = (uint32_t)(esp + 0x3cu);
    /* 49133e mov edi, 0x4 */
    edi = 0x4u;
    goto L_491343;
    L_49132d: COVX(0x49132d);
    /* 49132d push edx */
    const uint32_t t110 = edx;
    esp -= 4; wr32(gp(g, esp), t110);
    /* 49132e mov ebx, esi */
    ebx = esi;
    /* 491330 call 0x427680 */
    LEAF_427680(0x491335u);
    /* 491335 add esp, 0x4 */
    const uint32_t t111 = (uint32_t)(esp + 0x4u);
    esp = t111;
    /* 491338 xor ebx, ebx */
    ebx = 0u;
    fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
    goto L_49133a;
    L_491343: COVX(0x491343);
    /* 491343 push ebx */
    const uint32_t t112 = ebx;
    esp -= 4; wr32(gp(g, esp), t112);
    /* 491344 mov edx, ecx */
    edx = ecx;
    /* 491346 mov eax, esi */
    eax = esi;
    /* 491348 call 0x426cc0 */
    LEAF_426CC0(0x49134du);
    /* 49134d add esp, 0x4 */
    const uint32_t t113 = (uint32_t)(esp + 0x4u);
    esp = t113;
    /* 491350 add ecx, 0xc */
    const uint32_t t114 = (uint32_t)(ecx + 0xcu);
    ecx = t114;
    /* 491353 sub edi, 0x1 */
    const uint32_t t115 = (uint32_t)(edi - 0x1u);
    const uint32_t t116 = edi;
    edi = t115;
    /* 491356 jne 0x491343 */
    if (t115 != 0) {
    fl_z = t115 == 0; fl_s = ((int32_t)t115 < 0);
    goto L_491343;
    }
    fl_z = t115 == 0; fl_s = ((int32_t)t115 < 0);
    goto L_491358;
    L_491358: COVX(0x491358);
    /* 491358 fld dword ptr [esp + 0x68] */
    const double t117 = (double)ldf((gp(g, esp) + 0x68));
    /* 49135c lea eax, [esi - 0x30] */
    eax = (uint32_t)(esi + 0xffffffd0u);
    /* 49135f pop edi */
    const uint32_t t118 = rd32(gp(g, esp));
    esp += 4;
    edi = t118;
    /* 491360 cmp eax, dword ptr [0x267053c] */
    const uint32_t t119 = eax;
    const uint32_t t120 = rd32(g + (uint32_t)(0x267053cu));
    /* 491366 jb 0x49140c */
    if (t119 < t120) {
    { const double n0_ = t117; x[0] = n0_; }
    fl_z = (uint32_t)t119 == (uint32_t)t120; fl_s = ((int32_t)(uint32_t)(t119 - t120) < 0);
    goto L_49140c;
    }
    { const double n0_ = t117; x[0] = n0_; }
    fl_z = (uint32_t)t119 == (uint32_t)t120; fl_s = ((int32_t)(uint32_t)(t119 - t120) < 0);
    goto L_49136c;
    L_49136c: COVX(0x49136c);
    /* 49136c mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    /* 491371 jmp 0x49140c */
    goto L_49140c;

out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_4911e0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_4911e0(s, g, SELF, 0); }
static __attribute__((noinline)) void *nat_4911e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4911E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_PART, body_4911e0(s, g, SELF, 2), body_4911e0(s, g, SELF, 1)); } else body_4911e0_pc53(s, g, SELF);
    return memory;
}
void *sub_491be0(void *state, uint32_t pc, void *memory) {   /* the task main (0x492190) */
    const int m = sa2v_particle_nat;
    if (__builtin_expect(sa2v_part_job | (int)sa2v_pj_ticket, 0)) { void *r_; if (pj_task(state, pc, memory, &r_)) { pn_cnt.main++; PN_HOST_TICK(); return r_; } }   /* part_job (sa2v_partjob.inc) */
    if (!(m & 3)) return tsx_491be0(state, pc, memory);
    pn_cnt.main++; PN_HOST_TICK();
    return nat_491be0(state, pc, memory);
}
void *sub_491bf0(void *state, uint32_t pc, void *memory) {   /* the task draw (0x492390) */
    const int m = sa2v_particle_nat;
    if (__builtin_expect(sa2v_pj_ticket != 0, 0)) sa2v_pj_join(state, memory, PJ_J_TASK);   /* part_job: the walk reads the particles */
    if (!(m & 3)) return tsx_491bf0(state, pc, memory);
    pn_cnt.draw++;
    if (__builtin_expect(sa2v_ne_ptcl != 0, 0) && m == 1) {   /* ne_ptcl (sa2v_neptcl.inc): the whole walk native; 0 = fall back to the generated walk */
        pb_break(); pb_walk++; const int h_ = neptcl_try(state, memory); pb_walk--; pb_break();
        if (h_) return memory;
    }
    const int pd_ = sa2v_pdraw_job && m == 1;   /* pdraw_job (sa2v_pdrawjob.inc): post the quad predictions for this walk */
    if (pd_) pd_walk_begin((u8 *)state, (u8 *)memory);
#if !defined(__arm__)
    else { PDS.walks++; pd_t_walk = sa2v_plat_mono_us(); }   /* host: the walk's time with pdraw_job off too (the A/B) */
#endif
    pb_break(); pb_walk++; void *r_ = nat_491bf0(state, pc, memory); pb_walk--; pb_break();   /* part_batch: no run spans two walks; pb_walk: the rh-texture fix */
    if (pd_) pd_walk_end();
#if !defined(__arm__)
    else PDS.walk_us += sa2v_plat_mono_us() - pd_t_walk;
#endif
    return r_;
}
void *sub_491160(void *state, uint32_t pc, void *memory) {   /* per-particle setup */
    const int m = sa2v_particle_nat;
    if (!(m & 3)) return tsx_491160(state, pc, memory);
    pn_cnt.setup++;
    if (sa2v_part_batch) {
        if (pb_walk > 0 || pb_mut == 8) return pb_setup(state, pc, memory);   /* part_batch (the block above the generated section) */
        pb_break(); pb_outwalk++;   /* outside the walk: never skipped or replayed (pb_walk note) */
    }
    return nat_491160(state, pc, memory);
}
void *sub_4911e0(void *state, uint32_t pc, void *memory) {   /* the quad builder */
    const int m = sa2v_particle_nat;
    if (!(m & 3)) return tsx_4911e0(state, pc, memory);
    pn_cnt.quad++;
    if (m & 2) { pn_verify_quad((u8 *)state, pc, (u8 *)memory); return memory; }
    if (__builtin_expect(pd_live, 0) && pd_quad_main((u8 *)state, pc, (u8 *)memory)) return memory;   /* pdraw_job */
    return nat_4911e0(state, pc, memory);
}
