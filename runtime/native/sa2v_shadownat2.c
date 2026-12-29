/* sa2v_shadownat2.c: Phase 2 Stage 2e (helper H-F, 2026-10-28): native of guest 0x42F640, the bounding-sphere frustum
 * test of the Ninja chunk draw callbacks 0x42D650 / 0x42E660 (natives, sa2v_native_misc.c), i.e. of every chunk model
 * those callbacks draw (the player's model in the main pass and in his shadow-mask pass 0x71E520; host sampler: 5.5 %
 * of the shadow pass after shadow_nat=3, work/fps-helpers-20261028/display/RESULT.md round 2). The other two shadow
 * leaves, 0x42EF90 / 0x42E370, are sa2v_shadownat.c (shadow_nat bits 1 / 2).
 *
 * What it does (VERIFIED, disassembly 0x42F640-0x42F76D): ESI = the object; the sphere centre obj+8 goes through
 * njCalcPoint 0x426CC0 with the current matrix [0x1A557FC] (a point: the pushed 0) into the frame (E-0Ch..E-4), the
 * radius r = obj+14h is copied to E-14h; then six plane tests on the view-space centre (x, y, z) with the clip globals
 * [0x2670560..0x2670574] and [0x2670300] / [0x2670304]: near / far on z, then the four side planes through float
 * temporaries in the frame (E-14h, E-10h), each an x87 compare + FNSTSW + TEST AH; EAX = 1 (outside: culled) or 0.
 * Plain `ret`; ECX = obj + 8 and EDX = E - 0Ch at return (the call's arguments), the other registers unchanged.
 *
 * Key: run.cfg shadow_nat bit 4 (host env SA2V_SHADOW_NAT, shared with sa2v_shadownat.c: 7 = all three natives),
 * default 0 = the translated body, linked renamed tsx_42f640 (Vita: arm-vita-eabi-objcopy --redefine-sym
 * sub_42f640=tsx_42f640, as tsx_42ef90; work/phase2/hf/RESULT.md) and called straight through.
 * The body after the marker is x86c output (tools/x87sem/difftest/hf_native_gen.sh, as sa2v_native_logic5.c: every
 * memory access is the guest's, in the guest's order; PC24 and PC53 bodies); everything above the marker is
 * sa2v_native_logic5.c's x86c support code, unchanged, plus snd2's generic CALLI. Exactness: bit-identical to the
 * translated code at PC24 (CW 0x007F) and PC53 (CW 0x027F), tools/x87sem/difftest/shadow_native_diff.sh (with
 * mutants that must fail). Not reproduced (dead after the return, as in the other natives): FOP/FIP, the tag word,
 * the status flags other than C0-C3 / TOP. */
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
#include "sa2v_lean.h"   /* LEAN_R / LEAN_DISPATCH (fastr24, docs/LEAN_ROUND.md) */
#define R(x) LEAN_R(p24, x)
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
#include "sa2v_mtxdirect.h"   /* run.cfg mtx_direct= bit 2: 0x426CC0 at 0x42F656 as a direct call */
#define CALL(fn, va, ret, d0, d1) do { \
        MTXD_HOOK(2, va, ret, d0, d1, 1) \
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
        MTXD_POST(2) \
    } while (0)
/* indirect call (register or memory operand): as CALL, through the runtime's dispatcher (target in the state's PC
 * argument), exactly what the translated code does for `call reg` (sa2v_native_snd2.c's generic CALLI) */
void *__remill_function_call(void *, uint32_t, void *);
#define CALLI(tv, ret, d0, d1) do { \
        const uint32_t tgt_ = (tv); \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + esp - 4, (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        __remill_function_call(s, tgt_, g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x7D00u; } \
        { uint16_t c_; memcpy(&c_, s + N_CW, 2); cw_ = c_; rc_host = cw_ & 0xC00u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)

/* direct callees (natives elsewhere: 0x426CC0 njCalcPoint sa2v_native_ninja.c) and the translated body (renamed) */
gfn sub_426cc0, tsx_42f640;
extern int sa2v_shadow_nat;            /* sa2v_shadownat.c: bit 4 = 0x42F640 */
uint32_t sa2v_shadownat2_calls[1];     /* native calls (diagnostics) */
#if !defined(__arm__)
#include <stdio.h>
#include <stdlib.h>
/* host evidence that a run took the native (research harness, env SA2V_HF_STATS=1; a line every 2000 calls) */
static int shn2_stats_on = -1;
static void shn2_stats(void) {
    if (shn2_stats_on < 0) shn2_stats_on = getenv("SA2V_HF_STATS") != NULL;
    if (shn2_stats_on && sa2v_shadownat2_calls[0] % 2000u == 0) fprintf(stderr, "CHUNKDRAW HF shadow_nat=%d: native 0x42F640 calls %u\n", sa2v_shadow_nat, sa2v_shadownat2_calls[0]);
}
#define SHN2_STATS() shn2_stats()
#else
#define SHN2_STATS() ((void)0)
#endif

static void *nat_42f640(void *, uint32_t, void *);   /* generated below */
void *sub_42f640(void *state, uint32_t pc, void *memory) {
    if (!(sa2v_shadow_nat & 4)) return tsx_42f640(state, pc, memory);
    sa2v_shadownat2_calls[0]++;
    SHN2_STATS();
    return nat_42f640(state, pc, memory);
}

/* ==== generated by tools/x87sem/difftest/hf_native_gen.sh (do not edit below; regenerate) ==== */
#include "sa2v_r24x.h"   /* r24x: fast exact PC24 rounding of the bodies below (tools/r24x/patch.py) */
static inline __attribute__((always_inline)) int body_42f640(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(case 1: goto R24X_L_1;, r24x_xd, , 0)
        L_42f640: COVX(0x42f640);
        /* 42f640 sub esp, 0x14 */
        const uint32_t t0 = (uint32_t)(esp - 0x14u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 42f643 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42f648 push 0x0 */
        const uint32_t t2 = 0x0u;
        esp -= 4; XW32(gp(g, esp), t2);
        /* 42f64a lea ecx, [esi + 0x8] */
        ecx = (uint32_t)(esi + 0x8u);
        /* 42f64d lea edx, [esp + 0xc] */
        edx = (uint32_t)(esp + 0xcu);
        /* 42f651 call 0x426cc0 */
        R24X_CHK(0);
        CALL(sub_426cc0, 0x426cc0u, 0x42f656u, 0, 0);
        R24X_L_1: R24X_SEG(1, r24x_xd, 0);
        /* 42f656 fld dword ptr [esi + 0x14] */
        const double t3 = (double)ldf((gp(g, esi) + 0x14));
        /* 42f659 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t3);
        /* 42f65d add esp, 0x4 */
        const uint32_t t4 = (uint32_t)(esp + 0x4u);
        esp = t4;
        /* 42f660 fld dword ptr [esp] */
        const double t5 = (double)ldf(gp(g, esp));
        /* 42f663 fld st(0) */
        /* 42f665 fld dword ptr [esp + 0x10] */
        const double t6 = (double)ldf((gp(g, esp) + 0x10));
        /* 42f669 fld st(0) */
        /* 42f66b fsubp st(2), st */
        const double t7 = RX(t5 - t6);
        /* 42f66d fld dword ptr [0x2670564] */
        const double t8 = (double)ldf(g + (uint32_t)(0x2670564u));
        /* 42f673 fcomp st(2) */
        const unsigned t9 = cmpcc(t8, t7);
        /* 42f675 fnstsw ax */
        ax_sw = swbase | t9 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 42f677 test ah, 0x1 */
        /* 42f67a je 0x42f6d5 */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        { const double n0_ = t6; const double n1_ = t7; const double n2_ = t5; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_42f6d5;
        }
        { const double n0_ = t6; const double n1_ = t7; const double n2_ = t5; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_42f67c;
        L_42f6d5: COVX(0x42f6d5);
        /* 42f6d5 fstp st(2) */
        /* 42f6d7 mov eax, 0x1 */
        eax = 0x1u;
        /* 42f6dc fstp st(0) */
        /* 42f6de fstp st(0) */
        /* 42f6e0 add esp, 0x14 */
        const uint32_t t10 = (uint32_t)(esp + 0x14u);
        esp = t10;
        /* 42f6e3 ret  */
        esp += 4;
        goto out;
        L_42f67c: COVX(0x42f67c);
        /* 42f67c fchs  */
        const double t11 = -x[0];
        /* 42f67e fsub st, st(2) */
        const double t12 = RX(t11 - x[2]);
        /* 42f680 fld dword ptr [0x2670560] */
        const double t13 = (double)ldf(g + (uint32_t)(0x2670560u));
        /* 42f686 fcompp  */
        const unsigned t14 = cmpcc(t13, t12);
        /* 42f688 fnstsw ax */
        ax_sw = swbase | t14 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 42f68a test ah, 0x5 */
        /* 42f68d jp 0x42f69c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_42f69c;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_42f68f;
        L_42f69c: COVX(0x42f69c);
        /* 42f69c fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)x[0]);
        /* 42f6a0 fld dword ptr [esp + 0x8] */
        const double t15 = (double)ldf((gp(g, esp) + 0x8));
        /* 42f6a4 fld st(0) */
        /* 42f6a6 fsub st, st(2) */
        const double t16 = RX(t15 - x[1]);
        /* 42f6a8 fld dword ptr [0x2670300] */
        const double t17 = (double)ldf(g + (uint32_t)(0x2670300u));
        /* 42f6ae fld st(0) */
        /* 42f6b0 fmulp st(2), st */
        const double t18 = RX(t16 * t17);
        /* 42f6b2 fxch st(1) */
        /* 42f6b4 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t18);
        /* 42f6b7 fld dword ptr [esp] */
        const double t19 = (double)ldf(gp(g, esp));
        /* 42f6ba fld dword ptr [0x2670568] */
        const double t20 = (double)ldf(g + (uint32_t)(0x2670568u));
        /* 42f6c0 fld dword ptr [esp + 0x4] */
        const double t21 = (double)ldf((gp(g, esp) + 0x4));
        /* 42f6c4 fld st(0) */
        /* 42f6c6 fmulp st(2), st */
        const double t22 = RX(t20 * t21);
        /* 42f6c8 fxch st(2) */
        /* 42f6ca fcompp  */
        const unsigned t23 = cmpcc(t19, t22);
        /* 42f6cc fnstsw ax */
        ax_sw = swbase | t23 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 42f6ce test ah, 0x41 */
        /* 42f6d1 jne 0x42f6e4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t21; const double n1_ = t17; const double n2_ = t15; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_42f6e4;
        }
        { const double n0_ = t21; const double n1_ = t17; const double n2_ = t15; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_42f6d3;
        L_42f68f: COVX(0x42f68f);
        /* 42f68f fstp st(1) */
        /* 42f691 fstp st(0) */
        goto L_42f693;
        L_42f6e4: COVX(0x42f6e4);
        /* 42f6e4 fld st(3) */
        /* 42f6e6 faddp st(3), st */
        const double t24 = RX(x[2] + x[3]);
        /* 42f6e8 fxch st(2) */
        /* 42f6ea fmulp st(1), st */
        const double t25 = RX(x[1] * t24);
        /* 42f6ec fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t25);
        /* 42f6f0 fld dword ptr [esp + 0x4] */
        const double t26 = (double)ldf((gp(g, esp) + 0x4));
        /* 42f6f4 fld dword ptr [0x267056c] */
        const double t27 = (double)ldf(g + (uint32_t)(0x267056cu));
        /* 42f6fa fmul st, st(2) */
        const double t28 = RX(t27 * x[0]);
        /* 42f6fc fcompp  */
        const unsigned t29 = cmpcc(t28, t26);
        /* 42f6fe fnstsw ax */
        ax_sw = swbase | t29 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 42f700 test ah, 0x41 */
        /* 42f703 je 0x42f68f */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n1_ = x[3]; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_42f68f;
        }
        { const double n1_ = x[3]; x[1] = n1_; }
        goto L_42f705;
        L_42f6d3: COVX(0x42f6d3);
        /* 42f6d3 fstp st(3) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_42f6d5;
        L_42f693: COVX(0x42f693);
        /* 42f693 mov eax, 0x1 */
        eax = 0x1u;
        /* 42f698 add esp, 0x14 */
        const uint32_t t30 = (uint32_t)(esp + 0x14u);
        esp = t30;
        /* 42f69b ret  */
        esp += 4;
        goto out;
        L_42f705: COVX(0x42f705);
        /* 42f705 fld dword ptr [esp + 0xc] */
        const double t31 = (double)ldf((gp(g, esp) + 0xc));
        /* 42f709 fld st(0) */
        /* 42f70b fadd st, st(3) */
        const double t32 = RX(t31 + x[1]);
        /* 42f70d fld dword ptr [0x2670304] */
        const double t33 = (double)ldf(g + (uint32_t)(0x2670304u));
        /* 42f713 fld st(0) */
        /* 42f715 fmulp st(2), st */
        const double t34 = RX(t32 * t33);
        /* 42f717 fxch st(1) */
        /* 42f719 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t34);
        /* 42f71d fld dword ptr [esp + 0x4] */
        const double t35 = (double)ldf((gp(g, esp) + 0x4));
        /* 42f721 fld dword ptr [0x2670570] */
        const double t36 = (double)ldf(g + (uint32_t)(0x2670570u));
        /* 42f727 fmul st, st(4) */
        const double t37 = RX(t36 * x[0]);
        /* 42f729 fcompp  */
        const unsigned t38 = cmpcc(t37, t35);
        /* 42f72b fnstsw ax */
        ax_sw = swbase | t38 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 42f72d test ah, 0x5 */
        /* 42f730 jp 0x42f743 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t33; const double n1_ = t31; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_42f743;
        }
        { const double n0_ = t33; const double n1_ = t31; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_42f732;
        L_42f743: COVX(0x42f743);
        /* 42f743 fxch st(1) */
        /* 42f745 fsubrp st(3), st */
        const double t39 = RX(x[1] - x[3]);
        /* 42f747 fmulp st(2), st */
        const double t40 = RX(t39 * x[0]);
        /* 42f749 fxch st(1) */
        /* 42f74b fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t40);
        /* 42f74f fld dword ptr [esp + 0x4] */
        const double t41 = (double)ldf((gp(g, esp) + 0x4));
        /* 42f753 fld dword ptr [0x2670574] */
        const double t42 = (double)ldf(g + (uint32_t)(0x2670574u));
        /* 42f759 fmulp st(2), st */
        const double t43 = RX(x[2] * t42);
        /* 42f75b fcompp  */
        const unsigned t44 = cmpcc(t41, t43);
        /* 42f75d fnstsw ax */
        ax_sw = swbase | t44 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 42f75f test ah, 0x5 */
        /* 42f762 jnp 0x42f693 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_42f693;
        }
        goto L_42f768;
        L_42f732: COVX(0x42f732);
        /* 42f732 fstp st(3) */
        /* 42f734 mov eax, 0x1 */
        eax = 0x1u;
        /* 42f739 fstp st(1) */
        /* 42f73b fstp st(0) */
        /* 42f73d fstp st(0) */
        /* 42f73f add esp, 0x14 */
        const uint32_t t45 = (uint32_t)(esp + 0x14u);
        esp = t45;
        /* 42f742 ret  */
        esp += 4;
        goto out;
        L_42f768: COVX(0x42f768);
        /* 42f768 xor eax, eax */
        eax = 0u;
        /* 42f76a add esp, 0x14 */
        const uint32_t t46 = (uint32_t)(esp + 0x14u);
        esp = t46;
        /* 42f76d ret  */
        esp += 4;
        goto out;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_42f640)
static void *nat_42f640(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42F640U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    R24X_WRAP(body_42f640);
    return memory;
}
