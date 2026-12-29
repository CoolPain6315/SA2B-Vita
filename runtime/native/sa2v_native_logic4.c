/* STATUS 2026-10-24 06:30 (helper): in runtime/Makefile NATIVE and the Vita CMake RT_SRCS. x86c additions checked:
 *   all 46 existing listings (ninja2 regen, logic, logic2, logic3, math) translate byte-identically with the old and new
 *   x86c.py. logic4_native_diff.sh 300 cases/CW PASS (0 differ PC24/PC53; 1 runaway case aborted consistently, 1
 *   wrapped-pointer case = host-only basefold difference, both counted, not compared). make -C runtime test 0 failed;
 *   Vita compile (arm-vita-eabi-gcc -O2, CMake flags) clean. NOT yet: full Vita link, host/Vita per-call A/B timing.
 *   Rerun: SA2V_LIFT_DIR=<current-pass host objects> tools/timed focused-test "logic4 difftest" -- tools/x87sem/difftest/logic4_native_diff.sh 300 */
/* Native replacements, batch 4 (hot spot measured 2026-10-24 on the host with per-function rdtsc counters over
 * current-pass translated objects, City Escape: 0x5DEA20 ~2.7 % of the logic tick by own time, the largest remaining
 * translated function; PERFORMANCE.md "logic4"). Each function defines sub_X, so the link uses it instead of the
 * translated one. Checked bit-identical to the translated code at PC24 (CW 0x007F) and PC53 (CW 0x027F) by
 * tools/x87sem/difftest/logic4_native_diff.sh (registers, guest memory incl. the frame, a log of every call with
 * registers / stack, x87 control word and host rounding mode, label coverage).
 *
 * The bodies after the "generated" marker come from tools/x87sem/difftest/logic4_native_gen.sh (x86c, as in
 * sa2v_native_logic3.c: every memory access is the guest's, in the guest's order, at a 32-bit wrapped guest address).
 * New in this batch (x86c additions): FNSTCW/FLDCW on the state's control word (the host rounding mode follows its RC
 * before every rounding x87 operation, call and return: X86C_RCSYNC), FISTP m32 under the control word's RC, IDIV/DIV
 * (a divide error goes to __remill_error like the translated code), SBB/ADC.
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
#include "sa2v_native_trig.h"     /* njSin / njCos (the P4-C rotations below) */
#include "sa2v_leafdirect.h"      /* P4-C: the matrix leaves without the guest call (run.cfg leaf_inline=, default 0) */
#define CALL(fn, va, ret, d0, d1) do { \
        LFD_HOOK(va, ret)   /* P4-C, only with -DSA2V_LEAF_DIRECT_X86C (sa2v_leafdirect.h) */ \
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

/* direct callees (translated, or natives elsewhere: 0x8287C0 sa2v_native_misc.c, 0x426CC0 sa2v_native_ninja.c) */
gfn sub_7a89d8, sub_8287c0, sub_426cc0, sub_7acde0, sub_429710, sub_427470, sub_77fc30, sub_4275b0, sub_4273b0,
    sub_5de060, sub_427040, sub_7a597f, sub_5de0b0, sub_5de010, sub_437590, sub_429000, sub_427680, sub_4274e0,
    sub_6f0410, sub_6deec0, sub_5ec2b0, sub_5e1300, sub_5de950, sub_5de8a0, sub_5de3d0, sub_5de240, sub_5ddf00,
    sub_488c80, sub_486520, sub_47e750, sub_46c730, sub_46c020, sub_44d2d0, sub_8290a0;

uint32_t sa2v_native_logic4_calls[4];   /* per-function call counters (debugging) */

/* ==== generated by tools/x87sem/difftest/logic4_native_gen.sh (do not edit below; regenerate) ==== */
static inline __attribute__((always_inline)) void body_5dea20(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_5dea20: COVX(0x5dea20);
        /* 5dea20 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 5dea21 mov ebp, esp */
        ebp = esp;
        /* 5dea23 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 5dea26 sub esp, 0xa4 */
        const uint32_t t2 = (uint32_t)(esp - 0xa4u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 5dea2c mov eax, dword ptr [0x917300] */
        eax = rd32(g + (uint32_t)(0x917300u));
        /* 5dea31 xor eax, esp */
        const uint32_t t4 = (uint32_t)(eax ^ esp);
        eax = t4;
        /* 5dea33 mov dword ptr [esp + 0xa0], eax */
        wr32((gp(g, esp) + 0xa0), eax);
        /* 5dea3a push ebx */
        const uint32_t t5 = ebx;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 5dea3b fnstcw word ptr [esp + 0x30] */
        wr16((gp(g, esp) + 0x30), X86C_FNSTCW());
        /* 5dea3f movzx eax, word ptr [esp + 0x30] */
        eax = rd16z((gp(g, esp) + 0x30));
        /* 5dea44 push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 5dea45 or eax, 0xc00 */
        const uint32_t t7 = (uint32_t)(eax | 0xc00u);
        eax = t7;
        /* 5dea4a push edi */
        const uint32_t t8 = edi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 5dea4b mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 5dea4e mov ebx, dword ptr [edi + 0x34] */
        ebx = rd32((gp(g, edi) + 0x34));
        /* 5dea51 mov dword ptr [esp + 0x34], eax */
        wr32((gp(g, esp) + 0x34), eax);
        /* 5dea55 mov ecx, 0x1e */
        ecx = 0x1eu;
        /* 5dea5a fld dword ptr [ebx + 0x24] */
        const double t9 = (double)ldf((gp(g, ebx) + 0x24));
        /* 5dea5d mov dword ptr [esp + 0x58], edi */
        wr32((gp(g, esp) + 0x58), edi);
        /* 5dea61 fadd qword ptr [0x905030] */
        X86C_RCSYNC();
        const double t10 = R(t9 + ldd(g + (uint32_t)(0x905030u)));
        /* 5dea67 mov dword ptr [esp + 0x68], ebx */
        wr32((gp(g, esp) + 0x68), ebx);
        /* 5dea6b fldcw word ptr [esp + 0x34] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x34)));
        /* 5dea6f fistp dword ptr [esp + 0x34] */
        wr32((gp(g, esp) + 0x34), X86C_FIST32(t10));
        /* 5dea73 mov al, byte ptr [esp + 0x34] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0x34u)]) & 0xFFu) << 0);
        /* 5dea77 movzx eax, al */
        eax = ((eax >> 0) & 0xFFu);
        /* 5dea7a cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 5dea7b fldcw word ptr [esp + 0x38] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x38)));
        /* 5dea7f idiv ecx */
        const uint32_t t11 = ecx;
        const uint64_t t12 = ((uint64_t)edx << 32) | eax;
        if ((int32_t)t11 == 0 || ((int32_t)t11 == -1 && t12 == 0x8000000000000000ull) || (int64_t)t12 / (int32_t)t11 != (int32_t)((int64_t)t12 / (int32_t)t11)) { X86C_DIVERR(0x5dea81u); }
        eax = (uint32_t)(int32_t)((int64_t)t12 / (int32_t)t11); edx = (uint32_t)(int32_t)((int64_t)t12 % (int32_t)t11);
        /* 5dea81 lea esi, [edx + 4*edx] */
        esi = (uint32_t)(edx + 4*edx);
        /* 5dea84 shl esi, 0x4 */
        const uint32_t t13 = (uint32_t)(esi << 4);
        esi = t13;
        /* 5dea87 add esi, 0x10d9810 */
        const uint32_t t14 = (uint32_t)(esi + 0x10d9810u);
        esi = t14;
        /* 5dea8d test byte ptr [ebx + 0x1], 0x2 */
        const uint32_t t15 = ((uint32_t)g[(uint32_t)(ebx + 0x1u)] & 0x2u);
        /* 5dea91 mov dword ptr [esp + 0x84], esi */
        wr32((gp(g, esp) + 0x84), esi);
        /* 5dea98 jne 0x5deac2 */
        if (t15 != 0) {
        fl_z = t15 == 0; fl_s = ((int8_t)t15 < 0);
        goto L_5deac2;
        }
        fl_z = t15 == 0; fl_s = ((int8_t)t15 < 0);
        goto L_5dea9a;
        L_5deac2: COVX(0x5deac2);
        /* 5deac2 cmp byte ptr [0x174aff7], 0x0 */
        const uint32_t t16 = (uint32_t)g[(uint32_t)(0x174aff7u)];
        const uint32_t t17 = 0x0u;
        /* 5deac9 jne 0x5df1a0 */
        if ((uint8_t)t16 != (uint8_t)t17) {
        fl_z = (uint8_t)t16 == (uint8_t)t17; fl_s = ((int8_t)(uint8_t)(t16 - t17) < 0);
        goto L_5df1a0;
        }
        fl_z = (uint8_t)t16 == (uint8_t)t17; fl_s = ((int8_t)(uint8_t)(t16 - t17) < 0);
        goto L_5deacf;
        L_5dea9a: COVX(0x5dea9a);
        /* 5dea9a mov eax, dword ptr [edi + 0x30] */
        eax = rd32((gp(g, edi) + 0x30));
        /* 5dea9d push ecx */
        const uint32_t t18 = ecx;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 5dea9e mov edx, edi */
        edx = edi;
        /* 5deaa0 test eax, eax */
        const uint32_t t19 = (eax & eax);
        /* 5deaa2 je 0x5deaa9 */
        if (t19 == 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_5deaa9;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_5deaa4;
        L_5df1a0: COVX(0x5df1a0);
        /* 5df1a0 mov al, byte ptr [ebx + 0x3] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(ebx + 0x3u)]) & 0xFFu) << 0);
        /* 5df1a3 cmp al, 0x7d */
        const uint32_t t20 = ((eax >> 0) & 0xFFu);
        const uint32_t t21 = 0x7du;
        /* 5df1a5 jae 0x5df1ac */
        if ((uint8_t)t20 >= (uint8_t)t21) {
        fl_z = (uint8_t)t20 == (uint8_t)t21; fl_s = ((int8_t)(uint8_t)(t20 - t21) < 0);
        goto L_5df1ac;
        }
        fl_z = (uint8_t)t20 == (uint8_t)t21; fl_s = ((int8_t)(uint8_t)(t20 - t21) < 0);
        goto L_5df1a7;
        L_5deacf: COVX(0x5deacf);
        /* 5deacf mov al, byte ptr [ebx + 0x1] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(ebx + 0x1u)]) & 0xFFu) << 0);
        /* 5dead2 test al, 0x4 */
        const uint32_t t22 = (((eax >> 0) & 0xFFu) & 0x4u);
        /* 5dead4 jne 0x5df1a0 */
        if (t22 != 0) {
        fl_z = t22 == 0; fl_s = ((int8_t)t22 < 0);
        goto L_5df1a0;
        }
        fl_z = t22 == 0; fl_s = ((int8_t)t22 < 0);
        goto L_5deada;
        L_5deaa9: COVX(0x5deaa9);
        /* 5deaa9 fld dword ptr [0x905ba0] */
        const double t23 = (double)ldf(g + (uint32_t)(0x905ba0u));
        { const double n0_ = t23; x[0] = n0_; }
        goto L_5deaaf;
        L_5deaa4: COVX(0x5deaa4);
        /* 5deaa4 fld dword ptr [eax + 0xc] */
        const double t24 = (double)ldf((gp(g, eax) + 0xc));
        /* 5deaa7 jmp 0x5deaaf */
        { const double n0_ = t24; x[0] = n0_; }
        goto L_5deaaf;
        L_5df1ac: COVX(0x5df1ac);
        /* 5df1ac test byte ptr [ebx + 0x1], -0x80 */
        const uint32_t t25 = ((uint32_t)g[(uint32_t)(ebx + 0x1u)] & 0xffffff80u);
        /* 5df1b0 jne 0x5e02f1 */
        if (t25 != 0) {
        fl_z = t25 == 0; fl_s = ((int8_t)t25 < 0);
        goto L_5e02f1;
        }
        fl_z = t25 == 0; fl_s = ((int8_t)t25 < 0);
        goto L_5df1b6;
        L_5df1a7: COVX(0x5df1a7);
        /* 5df1a7 inc al */
        const uint32_t t26 = (uint32_t)(((eax >> 0) & 0xFFu) + 1u);
        eax = (eax & ~(0xFFu << 0)) | (((t26) & 0xFFu) << 0);
        /* 5df1a9 mov byte ptr [ebx + 0x3], al */
        g[(uint32_t)(ebx + 0x3u)] = (u8)(((eax >> 0) & 0xFFu));
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_5df1ac;
        L_5deada: COVX(0x5deada);
        /* 5deada test al, 0x2 */
        const uint32_t t27 = (((eax >> 0) & 0xFFu) & 0x2u);
        /* 5deadc je 0x5deaed */
        if (t27 == 0) {
        fl_z = t27 == 0; fl_s = ((int8_t)t27 < 0);
        goto L_5deaed;
        }
        fl_z = t27 == 0; fl_s = ((int8_t)t27 < 0);
        goto L_5deade;
        L_5deaaf: COVX(0x5deaaf);
        /* 5deaaf fstp dword ptr [esp] */
        X86C_RCSYNC();
        stf(gp(g, esp), (float)x[0]);
        /* 5deab2 call 0x488c80 */
        CALL(sub_488c80, 0x488c80u, 0x5deab7u, 0, 0);
        /* 5deab7 add esp, 0x4 */
        const uint32_t t28 = (uint32_t)(esp + 0x4u);
        esp = t28;
        /* 5deaba test eax, eax */
        const uint32_t t29 = (eax & eax);
        /* 5deabc jne 0x5e0327 */
        if (t29 != 0) {
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_5e0327;
        }
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_5deac2;
        L_5e02f1: COVX(0x5e02f1);
        /* 5e02f1 mov eax, dword ptr [ebx + 0x2c] */
        eax = rd32((gp(g, ebx) + 0x2c));
        /* 5e02f4 test eax, eax */
        const uint32_t t30 = (eax & eax);
        /* 5e02f6 je 0x5e0327 */
        if (t30 == 0) {
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_5e0327;
        }
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_5e02f8;
        L_5df1b6: COVX(0x5df1b6);
        /* 5df1b6 mov edx, dword ptr [edi + 0x38] */
        edx = rd32((gp(g, edi) + 0x38));
        /* 5df1b9 xor eax, eax */
        eax = 0u;
        /* 5df1bb cmp dword ptr [0x1dea6c4], eax */
        const uint32_t t31 = rd32(g + (uint32_t)(0x1dea6c4u));
        const uint32_t t32 = eax;
        /* 5df1c1 setne al */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)!((uint32_t)t31 == (uint32_t)t32)) & 0xFFu) << 0);
        /* 5df1c4 lea eax, [eax + eax + 0x1] */
        eax = (uint32_t)(eax + eax + 0x1u);
        /* 5df1c8 cmp dword ptr [edx + 0x70], eax */
        const uint32_t t33 = rd32((gp(g, edx) + 0x70));
        const uint32_t t34 = eax;
        /* 5df1cb je 0x5e02f1 */
        if (t33 == t34) {
        fl_z = (uint32_t)t33 == (uint32_t)t34; fl_s = ((int32_t)(uint32_t)(t33 - t34) < 0);
        goto L_5e02f1;
        }
        fl_z = (uint32_t)t33 == (uint32_t)t34; fl_s = ((int32_t)(uint32_t)(t33 - t34) < 0);
        goto L_5df1d1;
        L_5deaed: COVX(0x5deaed);
        /* 5deaed fld1  */
        /* 5deaef mov ecx, dword ptr [edi + 0x38] */
        ecx = rd32((gp(g, edi) + 0x38));
        /* 5deaf2 fcomp dword ptr [ecx + 0x54] */
        const unsigned t35 = cmpcc(1.0, (double)ldf((gp(g, ecx) + 0x54)));
        /* 5deaf5 fnstsw ax */
        ax_sw = swbase | t35 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5deaf7 test ah, 0x41 */
        /* 5deafa je 0x5deb2d */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_5deb2d;
        }
        goto L_5deafc;
        L_5deade: COVX(0x5deade);
        /* 5deade mov edx, dword ptr [edi + 0x8] */
        edx = rd32((gp(g, edi) + 0x8));
        /* 5deae1 mov eax, dword ptr [edx + 0x34] */
        eax = rd32((gp(g, edx) + 0x34));
        /* 5deae4 cmp byte ptr [eax], 0x0 */
        const uint32_t t36 = (uint32_t)g[(uint32_t)(eax)];
        const uint32_t t37 = 0x0u;
        /* 5deae7 jne 0x5df1a0 */
        if ((uint8_t)t36 != (uint8_t)t37) {
        fl_z = (uint8_t)t36 == (uint8_t)t37; fl_s = ((int8_t)(uint8_t)(t36 - t37) < 0);
        goto L_5df1a0;
        }
        fl_z = (uint8_t)t36 == (uint8_t)t37; fl_s = ((int8_t)(uint8_t)(t36 - t37) < 0);
        goto L_5deaed;
        L_5e0327: COVX(0x5e0327);
        /* 5e0327 mov ecx, dword ptr [esp + 0xac] */
        ecx = rd32((gp(g, esp) + 0xac));
        /* 5e032e pop edi */
        const uint32_t t38 = rd32(gp(g, esp));
        esp += 4;
        edi = t38;
        /* 5e032f pop esi */
        const uint32_t t39 = rd32(gp(g, esp));
        esp += 4;
        esi = t39;
        /* 5e0330 pop ebx */
        const uint32_t t40 = rd32(gp(g, esp));
        esp += 4;
        ebx = t40;
        /* 5e0331 xor ecx, esp */
        const uint32_t t41 = (uint32_t)(ecx ^ esp);
        ecx = t41;
        /* 5e0333 call 0x7a597f */
        X86C_RCSYNC();
        CALL(sub_7a597f, 0x7a597fu, 0x5e0338u, 0, 0);
        /* 5e0338 mov esp, ebp */
        esp = ebp;
        /* 5e033a pop ebp */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        ebp = t42;
        /* 5e033b ret  */
        esp += 4;
        goto out;
        L_5e02f8: COVX(0x5e02f8);
        /* 5e02f8 xor edx, edx */
        edx = 0u;
        /* 5e02fa xor ecx, ecx */
        ecx = 0u;
        /* 5e02fc cmp dx, word ptr [eax + 0x6] */
        const uint32_t t43 = (edx & 0xFFFFu);
        const uint32_t t44 = rd16z((gp(g, eax) + 0x6));
        /* 5e0300 jae 0x5e0320 */
        if ((uint16_t)t43 >= (uint16_t)t44) {
        fl_z = (uint16_t)t43 == (uint16_t)t44; fl_s = ((int16_t)(uint16_t)(t43 - t44) < 0);
        goto L_5e0320;
        }
        fl_z = (uint16_t)t43 == (uint16_t)t44; fl_s = ((int16_t)(uint16_t)(t43 - t44) < 0);
        goto L_5e0302;
        L_5df1d1: COVX(0x5df1d1);
        /* 5df1d1 mov eax, dword ptr [ebx + 0x2c] */
        eax = rd32((gp(g, ebx) + 0x2c));
        /* 5df1d4 test eax, eax */
        const uint32_t t45 = (eax & eax);
        /* 5df1d6 je 0x5df200 */
        if (t45 == 0) {
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_5df200;
        }
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_5df1d8;
        L_5deb2d: COVX(0x5deb2d);
        /* 5deb2d cmp byte ptr [ebx], 0x1 */
        const uint32_t t46 = (uint32_t)g[(uint32_t)(ebx)];
        const uint32_t t47 = 0x1u;
        /* 5deb30 fld dword ptr [ebx + 0x20] */
        const double t48 = (double)ldf((gp(g, ebx) + 0x20));
        /* 5deb33 jne 0x5deb37 */
        if ((uint8_t)t46 != (uint8_t)t47) {
        { const double n0_ = t48; x[0] = n0_; }
        fl_z = (uint8_t)t46 == (uint8_t)t47; fl_s = ((int8_t)(uint8_t)(t46 - t47) < 0);
        goto L_5deb37;
        }
        { const double n0_ = t48; x[0] = n0_; }
        fl_z = (uint8_t)t46 == (uint8_t)t47; fl_s = ((int8_t)(uint8_t)(t46 - t47) < 0);
        goto L_5deb35;
        L_5deafc: COVX(0x5deafc);
        /* 5deafc cmp dword ptr [edi + 0x4c], 0x0 */
        const uint32_t t49 = rd32((gp(g, edi) + 0x4c));
        const uint32_t t50 = 0x0u;
        /* 5deb00 jne 0x5deb12 */
        if (t49 != t50) {
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        goto L_5deb12;
        }
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        goto L_5deb02;
        L_5e0320: COVX(0x5e0320);
        /* 5e0320 mov esi, edi */
        esi = edi;
        goto L_5e0322;
        L_5e0302: COVX(0x5e0302);
        /* 5e0302 mov eax, dword ptr [ebx + 0x2c] */
        eax = rd32((gp(g, ebx) + 0x2c));
        /* 5e0305 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 5e0308 or dword ptr [eax + edx + 0x4], 0x10 */
        const uint32_t t51 = (uint32_t)(rd32(g + (uint32_t)(eax + edx + 0x4u)) | 0x10u);
        wr32(g + (uint32_t)(eax + edx + 0x4u), t51);
        /* 5e030d lea eax, [eax + edx + 0x4] */
        eax = (uint32_t)(eax + edx + 0x4u);
        /* 5e0311 mov eax, dword ptr [ebx + 0x2c] */
        eax = rd32((gp(g, ebx) + 0x2c));
        /* 5e0314 movzx eax, word ptr [eax + 0x6] */
        eax = rd16z((gp(g, eax) + 0x6));
        /* 5e0318 inc ecx */
        const uint32_t t52 = (uint32_t)(ecx + 1u);
        ecx = t52;
        /* 5e0319 add edx, 0x30 */
        const uint32_t t53 = (uint32_t)(edx + 0x30u);
        edx = t53;
        /* 5e031c cmp ecx, eax */
        const uint32_t t54 = ecx;
        const uint32_t t55 = eax;
        /* 5e031e jl 0x5e0302 */
        if ((int32_t)t54 < (int32_t)t55) {
        fl_z = (uint32_t)t54 == (uint32_t)t55; fl_s = ((int32_t)(uint32_t)(t54 - t55) < 0);
        goto L_5e0302;
        }
        fl_z = (uint32_t)t54 == (uint32_t)t55; fl_s = ((int32_t)(uint32_t)(t54 - t55) < 0);
        goto L_5e0320;
        L_5df200: COVX(0x5df200);
        /* 5df200 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df206 xor eax, eax */
        eax = 0u;
        /* 5df208 mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 5df20c mov dword ptr [esp + 0x80], eax */
        wr32((gp(g, esp) + 0x80), eax);
        /* 5df213 mov eax, dword ptr [esp + 0x84] */
        eax = rd32((gp(g, esp) + 0x84));
        /* 5df21a mov edx, dword ptr [eax + 0x34] */
        edx = rd32((gp(g, eax) + 0x34));
        /* 5df21d mov ecx, dword ptr [eax + 0x30] */
        ecx = rd32((gp(g, eax) + 0x30));
        /* 5df220 mov eax, dword ptr [eax + 0x38] */
        eax = rd32((gp(g, eax) + 0x38));
        /* 5df223 mov dword ptr [esp + 0x50], edx */
        wr32((gp(g, esp) + 0x50), edx);
        /* 5df227 fld dword ptr [esp + 0x50] */
        const double t56 = (double)ldf((gp(g, esp) + 0x50));
        /* 5df22b fadd qword ptr [0x904f48] */
        X86C_RCSYNC();
        const double t57 = R(t56 + ldd(g + (uint32_t)(0x904f48u)));
        /* 5df231 mov dword ptr [esp + 0x54], eax */
        wr32((gp(g, esp) + 0x54), eax);
        /* 5df235 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 5df238 mov dword ptr [esp + 0x4c], ecx */
        wr32((gp(g, esp) + 0x4c), ecx);
        /* 5df23c fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t57);
        /* 5df240 cmp eax, dword ptr [0x2670588] */
        const uint32_t t58 = eax;
        const uint32_t t59 = rd32(g + (uint32_t)(0x2670588u));
        /* 5df246 ja 0x5df25c */
        if (t58 > t59) {
        fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
        goto L_5df25c;
        }
        fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
        goto L_5df248;
        L_5df1d8: COVX(0x5df1d8);
        /* 5df1d8 xor edx, edx */
        edx = 0u;
        /* 5df1da xor ecx, ecx */
        ecx = 0u;
        /* 5df1dc cmp dx, word ptr [eax + 0x6] */
        const uint32_t t60 = (edx & 0xFFFFu);
        const uint32_t t61 = rd16z((gp(g, eax) + 0x6));
        /* 5df1e0 jae 0x5df200 */
        if ((uint16_t)t60 >= (uint16_t)t61) {
        fl_z = (uint16_t)t60 == (uint16_t)t61; fl_s = ((int16_t)(uint16_t)(t60 - t61) < 0);
        goto L_5df200;
        }
        fl_z = (uint16_t)t60 == (uint16_t)t61; fl_s = ((int16_t)(uint16_t)(t60 - t61) < 0);
        goto L_5df1e2;
        L_5deb37: COVX(0x5deb37);
        /* 5deb37 fstp dword ptr [esp + 0xc] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 5deb3b fld dword ptr [esp + 0xc] */
        const double t62 = (double)ldf((gp(g, esp) + 0xc));
        /* 5deb3f fsub dword ptr [ecx + 0x6c] */
        const double t63 = R(t62 - (double)ldf((gp(g, ecx) + 0x6c)));
        /* 5deb42 fmul qword ptr [0x906428] */
        const double t64 = R(t63 * ldd(g + (uint32_t)(0x906428u)));
        /* 5deb48 fadd dword ptr [ecx + 0x6c] */
        const double t65 = R(t64 + (double)ldf((gp(g, ecx) + 0x6c)));
        /* 5deb4b fstp dword ptr [ecx + 0x6c] */
        stf((gp(g, ecx) + 0x6c), (float)t65);
        /* 5deb4e mov dword ptr [edi + 0x4c], 0x0 */
        wr32((gp(g, edi) + 0x4c), 0x0u);
        goto L_5deb55;
        L_5deb35: COVX(0x5deb35);
        /* 5deb35 fchs  */
        const double t66 = -x[0];
        { const double n0_ = t66; x[0] = n0_; }
        goto L_5deb37;
        L_5deb12: COVX(0x5deb12);
        /* 5deb12 cmp byte ptr [ebx + 0x3], 0x2 */
        const uint32_t t67 = (uint32_t)g[(uint32_t)(ebx + 0x3u)];
        const uint32_t t68 = 0x2u;
        /* 5deb16 jbe 0x5deb2d */
        if ((uint8_t)t67 <= (uint8_t)t68) {
        fl_z = (uint8_t)t67 == (uint8_t)t68; fl_s = ((int8_t)(uint8_t)(t67 - t68) < 0);
        goto L_5deb2d;
        }
        fl_z = (uint8_t)t67 == (uint8_t)t68; fl_s = ((int8_t)(uint8_t)(t67 - t68) < 0);
        goto L_5deb18;
        L_5deb02: COVX(0x5deb02);
        /* 5deb02 fld dword ptr [0xc5f0a4] */
        const double t69 = (double)ldf(g + (uint32_t)(0xc5f0a4u));
        /* 5deb08 fcomp dword ptr [ecx + 0x54] */
        const unsigned t70 = cmpcc(t69, (double)ldf((gp(g, ecx) + 0x54)));
        /* 5deb0b fnstsw ax */
        ax_sw = swbase | t70 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5deb0d test ah, 0x41 */
        /* 5deb10 je 0x5deb2d */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_5deb2d;
        }
        goto L_5deb12;
        L_5e0322: COVX(0x5e0322);
        /* 5e0322 call 0x47e750 */
        X86C_RCSYNC();
        CALL(sub_47e750, 0x47e750u, 0x5e0327u, 0, 0);
        goto L_5e0327;
        L_5df25c: COVX(0x5df25c);
        /* 5df25c test esi, esi */
        const uint32_t t71 = (esi & esi);
        /* 5df25e je 0x5df277 */
        if (t71 == 0) {
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_5df277;
        }
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_5df260;
        L_5df248: COVX(0x5df248);
        /* 5df248 mov ecx, 0xc */
        ecx = 0xcu;
        /* 5df24d mov edi, eax */
        edi = eax;
        /* 5df24f rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5df251 mov edi, dword ptr [esp + 0x58] */
        edi = rd32((gp(g, esp) + 0x58));
        /* 5df255 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 5df25a mov esi, eax */
        esi = eax;
        goto L_5df25c;
        L_5df1e2: COVX(0x5df1e2);
        /* 5df1e2 mov eax, dword ptr [ebx + 0x2c] */
        eax = rd32((gp(g, ebx) + 0x2c));
        /* 5df1e5 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 5df1e8 and dword ptr [eax + edx + 0x4], -0x11 */
        const uint32_t t72 = (uint32_t)(rd32(g + (uint32_t)(eax + edx + 0x4u)) & 0xffffffefu);
        wr32(g + (uint32_t)(eax + edx + 0x4u), t72);
        /* 5df1ed lea eax, [eax + edx + 0x4] */
        eax = (uint32_t)(eax + edx + 0x4u);
        /* 5df1f1 mov eax, dword ptr [ebx + 0x2c] */
        eax = rd32((gp(g, ebx) + 0x2c));
        /* 5df1f4 movzx eax, word ptr [eax + 0x6] */
        eax = rd16z((gp(g, eax) + 0x6));
        /* 5df1f8 inc ecx */
        const uint32_t t73 = (uint32_t)(ecx + 1u);
        ecx = t73;
        /* 5df1f9 add edx, 0x30 */
        const uint32_t t74 = (uint32_t)(edx + 0x30u);
        edx = t74;
        /* 5df1fc cmp ecx, eax */
        const uint32_t t75 = ecx;
        const uint32_t t76 = eax;
        /* 5df1fe jl 0x5df1e2 */
        if ((int32_t)t75 < (int32_t)t76) {
        fl_z = (uint32_t)t75 == (uint32_t)t76; fl_s = ((int32_t)(uint32_t)(t75 - t76) < 0);
        goto L_5df1e2;
        }
        fl_z = (uint32_t)t75 == (uint32_t)t76; fl_s = ((int32_t)(uint32_t)(t75 - t76) < 0);
        goto L_5df200;
        L_5deb55: COVX(0x5deb55);
        /* 5deb55 mov edx, dword ptr [edi + 0x38] */
        edx = rd32((gp(g, edi) + 0x38));
        /* 5deb58 fld dword ptr [edx + 0x6c] */
        const double t77 = (double)ldf((gp(g, edx) + 0x6c));
        /* 5deb5b xor ecx, ecx */
        ecx = 0u;
        /* 5deb5d cmp dword ptr [0x1dea6c4], ecx */
        const uint32_t t78 = rd32(g + (uint32_t)(0x1dea6c4u));
        const uint32_t t79 = ecx;
        /* 5deb63 lea eax, [esp + 0x4c] */
        eax = (uint32_t)(esp + 0x4cu);
        /* 5deb67 setne cl */
        ecx = (ecx & ~(0xFFu << 0)) | ((((uint32_t)!((uint32_t)t78 == (uint32_t)t79)) & 0xFFu) << 0);
        /* 5deb6a push eax */
        const uint32_t t80 = eax;
        esp -= 4; wr32(gp(g, esp), t80);
        /* 5deb6b lea eax, [edx + 0x10] */
        eax = (uint32_t)(edx + 0x10u);
        /* 5deb6e lea ecx, [ecx + ecx + 0x1] */
        ecx = (uint32_t)(ecx + ecx + 0x1u);
        /* 5deb72 cmp dword ptr [edx + 0x70], ecx */
        const uint32_t t81 = rd32((gp(g, edx) + 0x70));
        const uint32_t t82 = ecx;
        /* 5deb75 lea ecx, [esp + 0x18] */
        ecx = (uint32_t)(esp + 0x18u);
        /* 5deb79 push ecx */
        const uint32_t t83 = ecx;
        esp -= 4; wr32(gp(g, esp), t83);
        /* 5deb7a push ecx */
        const uint32_t t84 = ecx;
        esp -= 4; wr32(gp(g, esp), t84);
        /* 5deb7b fstp dword ptr [esp] */
        X86C_RCSYNC();
        stf(gp(g, esp), (float)t77);
        /* 5deb7e lea ecx, [edx + 0xc] */
        ecx = (uint32_t)(edx + 0xcu);
        /* 5deb81 mov edx, dword ptr [edx + 0x40] */
        edx = rd32((gp(g, edx) + 0x40));
        /* 5deb84 push esi */
        const uint32_t t85 = esi;
        esp -= 4; wr32(gp(g, esp), t85);
        /* 5deb85 je 0x5deccc */
        if (t81 == t82) {
        fl_z = (uint32_t)t81 == (uint32_t)t82; fl_s = ((int32_t)(uint32_t)(t81 - t82) < 0);
        goto L_5deccc;
        }
        fl_z = (uint32_t)t81 == (uint32_t)t82; fl_s = ((int32_t)(uint32_t)(t81 - t82) < 0);
        goto L_5deb8b;
        L_5deb18: COVX(0x5deb18);
        /* 5deb18 fld dword ptr [ecx + 0x6c] */
        const double t86 = (double)ldf((gp(g, ecx) + 0x6c));
        /* 5deb1b fmul qword ptr [0x906828] */
        X86C_RCSYNC();
        const double t87 = R(t86 * ldd(g + (uint32_t)(0x906828u)));
        /* 5deb21 fstp dword ptr [ecx + 0x6c] */
        stf((gp(g, ecx) + 0x6c), (float)t87);
        /* 5deb24 mov dword ptr [edi + 0x4c], 0x1 */
        wr32((gp(g, edi) + 0x4c), 0x1u);
        /* 5deb2b jmp 0x5deb55 */
        goto L_5deb55;
        L_5df277: COVX(0x5df277);
        /* 5df277 fld dword ptr [ebx + 0x1c] */
        const double t88 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 5df27a lea eax, [ebx + 0x14] */
        eax = (uint32_t)(ebx + 0x14u);
        /* 5df27d sub esp, 0xc */
        const uint32_t t89 = (uint32_t)(esp - 0xcu);
        const uint32_t t90 = esp;
        esp = t89;
        /* 5df280 fstp dword ptr [esp + 0x8] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8), (float)t88);
        /* 5df284 mov dword ptr [esp + 0x78], eax */
        wr32((gp(g, esp) + 0x78), eax);
        /* 5df288 fld dword ptr [eax + 0x4] */
        const double t91 = (double)ldf((gp(g, eax) + 0x4));
        /* 5df28b fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t91);
        /* 5df28f fld dword ptr [eax] */
        const double t92 = (double)ldf(gp(g, eax));
        /* 5df291 mov eax, esi */
        eax = esi;
        /* 5df293 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t92);
        /* 5df296 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5df29bu, 0, 0);
        /* 5df29b mov ecx, dword ptr [ebx + 0x10] */
        ecx = rd32((gp(g, ebx) + 0x10));
        /* 5df29e mov eax, dword ptr [ebx + 0xc] */
        eax = rd32((gp(g, ebx) + 0xc));
        /* 5df2a1 mov dword ptr [esp + 0x48], ecx */
        wr32((gp(g, esp) + 0x48), ecx);
        /* 5df2a5 lea ecx, [ebx + 0x8] */
        ecx = (uint32_t)(ebx + 0x8u);
        /* 5df2a8 mov dword ptr [esp + 0x40], ecx */
        wr32((gp(g, esp) + 0x40), ecx);
        /* 5df2ac mov ecx, dword ptr [ecx] */
        ecx = rd32(gp(g, ecx));
        /* 5df2ae add esp, 0xc */
        const uint32_t t93 = (uint32_t)(esp + 0xcu);
        esp = t93;
        /* 5df2b1 mov dword ptr [esp + 0xc], ecx */
        wr32((gp(g, esp) + 0xc), ecx);
        /* 5df2b5 test eax, eax */
        const uint32_t t94 = (eax & eax);
        /* 5df2b7 je 0x5df2d0 */
        if (t94 == 0) {
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_5df2d0;
        }
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_5df2b9;
        L_5df260: COVX(0x5df260);
        /* 5df260 push 0x30 */
        const uint32_t t95 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t95);
        /* 5df262 push 0x0 */
        const uint32_t t96 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t96);
        /* 5df264 push esi */
        const uint32_t t97 = esi;
        esp -= 4; wr32(gp(g, esp), t97);
        /* 5df265 call 0x7acde0 */
        X86C_RCSYNC();
        CALL(sub_7acde0, 0x7acde0u, 0x5df26au, 0, 0);
        /* 5df26a fld1  */
        /* 5df26c fst dword ptr [esi] */
        stf(gp(g, esi), (float)1.0);
        /* 5df26e add esp, 0xc */
        const uint32_t t98 = (uint32_t)(esp + 0xcu);
        esp = t98;
        /* 5df271 fst dword ptr [esi + 0x14] */
        stf((gp(g, esi) + 0x14), (float)1.0);
        /* 5df274 fstp dword ptr [esi + 0x28] */
        stf((gp(g, esi) + 0x28), (float)1.0);
        fl_z = t98 == 0; fl_s = ((int32_t)t98 < 0);
        goto L_5df277;
        L_5deccc: COVX(0x5deccc);
        /* 5deccc call 0x5de0b0 */
        X86C_RCSYNC();
        CALL(sub_5de0b0, 0x5de0b0u, 0x5decd1u, 0, 0);
        /* 5decd1 add esp, 0x10 */
        const uint32_t t99 = (uint32_t)(esp + 0x10u);
        esp = t99;
        /* 5decd4 mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 5decd8 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x5decddu, 0, 0);
        /* 5decdd mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5dece3 test esi, esi */
        const uint32_t t100 = (esi & esi);
        /* 5dece5 je 0x5decfe */
        if (t100 == 0) {
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_5decfe;
        }
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_5dece7;
        L_5deb8b: COVX(0x5deb8b);
        /* 5deb8b call 0x5de0b0 */
        X86C_RCSYNC();
        CALL(sub_5de0b0, 0x5de0b0u, 0x5deb90u, 0, 0);
        /* 5deb90 add esp, 0x10 */
        const uint32_t t101 = (uint32_t)(esp + 0x10u);
        esp = t101;
        /* 5deb93 mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 5deb97 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x5deb9cu, 0, 0);
        /* 5deb9c mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5deba2 test esi, esi */
        const uint32_t t102 = (esi & esi);
        /* 5deba4 je 0x5debbd */
        if (t102 == 0) {
        fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
        goto L_5debbd;
        }
        fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
        goto L_5deba6;
        L_5df2d0: COVX(0x5df2d0);
        /* 5df2d0 test ecx, ecx */
        const uint32_t t103 = (ecx & ecx);
        /* 5df2d2 je 0x5df2e7 */
        if (t103 == 0) {
        fl_z = t103 == 0; fl_s = ((int32_t)t103 < 0);
        goto L_5df2e7;
        }
        fl_z = t103 == 0; fl_s = ((int32_t)t103 < 0);
        goto L_5df2d4;
        L_5df2b9: COVX(0x5df2b9);
        /* 5df2b9 push eax */
        const uint32_t t104 = eax;
        esp -= 4; wr32(gp(g, esp), t104);
        /* 5df2ba mov ebx, esi */
        ebx = esi;
        /* 5df2bc call 0x4275b0 */
        X86C_RCSYNC();
        CALL(sub_4275b0, 0x4275b0u, 0x5df2c1u, 0, 0);
        /* 5df2c1 mov edi, dword ptr [esp + 0x5c] */
        edi = rd32((gp(g, esp) + 0x5c));
        /* 5df2c5 mov ebx, dword ptr [esp + 0x6c] */
        ebx = rd32((gp(g, esp) + 0x6c));
        /* 5df2c9 mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 5df2cd add esp, 0x4 */
        const uint32_t t105 = (uint32_t)(esp + 0x4u);
        esp = t105;
        fl_z = t105 == 0; fl_s = ((int32_t)t105 < 0);
        goto L_5df2d0;
        L_5decfe: COVX(0x5decfe);
        /* 5decfe mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5ded01 fld dword ptr [eax + 0x2c] */
        const double t106 = (double)ldf((gp(g, eax) + 0x2c));
        /* 5ded04 add eax, 0x24 */
        const uint32_t t107 = (uint32_t)(eax + 0x24u);
        eax = t107;
        /* 5ded07 sub esp, 0xc */
        const uint32_t t108 = (uint32_t)(esp - 0xcu);
        const uint32_t t109 = esp;
        esp = t108;
        /* 5ded0a fstp dword ptr [esp + 0x8] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8), (float)t106);
        /* 5ded0e fld dword ptr [eax + 0x4] */
        const double t110 = (double)ldf((gp(g, eax) + 0x4));
        /* 5ded11 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t110);
        /* 5ded15 fld dword ptr [eax] */
        const double t111 = (double)ldf(gp(g, eax));
        /* 5ded17 mov eax, esi */
        eax = esi;
        /* 5ded19 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t111);
        /* 5ded1c call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5ded21u, 0, 0);
        /* 5ded21 mov edx, dword ptr [edi + 0x38] */
        edx = rd32((gp(g, edi) + 0x38));
        /* 5ded24 mov eax, dword ptr [edx + 0x30] */
        eax = rd32((gp(g, edx) + 0x30));
        /* 5ded27 add esp, 0xc */
        const uint32_t t112 = (uint32_t)(esp + 0xcu);
        esp = t112;
        /* 5ded2a test eax, eax */
        const uint32_t t113 = (eax & eax);
        /* 5ded2c je 0x5ded3d */
        if (t113 == 0) {
        fl_z = t113 == 0; fl_s = ((int32_t)t113 < 0);
        goto L_5ded3d;
        }
        fl_z = t113 == 0; fl_s = ((int32_t)t113 < 0);
        goto L_5ded2e;
        L_5dece7: COVX(0x5dece7);
        /* 5dece7 push 0x30 */
        const uint32_t t114 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t114);
        /* 5dece9 push 0x0 */
        const uint32_t t115 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t115);
        /* 5deceb push esi */
        const uint32_t t116 = esi;
        esp -= 4; wr32(gp(g, esp), t116);
        /* 5decec call 0x7acde0 */
        X86C_RCSYNC();
        CALL(sub_7acde0, 0x7acde0u, 0x5decf1u, 0, 0);
        /* 5decf1 fld1  */
        /* 5decf3 fst dword ptr [esi] */
        stf(gp(g, esi), (float)1.0);
        /* 5decf5 add esp, 0xc */
        const uint32_t t117 = (uint32_t)(esp + 0xcu);
        esp = t117;
        /* 5decf8 fst dword ptr [esi + 0x14] */
        stf((gp(g, esi) + 0x14), (float)1.0);
        /* 5decfb fstp dword ptr [esi + 0x28] */
        stf((gp(g, esi) + 0x28), (float)1.0);
        fl_z = t117 == 0; fl_s = ((int32_t)t117 < 0);
        goto L_5decfe;
        L_5debbd: COVX(0x5debbd);
        /* 5debbd mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5debc0 fld dword ptr [eax + 0x2c] */
        const double t118 = (double)ldf((gp(g, eax) + 0x2c));
        /* 5debc3 add eax, 0x24 */
        const uint32_t t119 = (uint32_t)(eax + 0x24u);
        eax = t119;
        /* 5debc6 sub esp, 0xc */
        const uint32_t t120 = (uint32_t)(esp - 0xcu);
        const uint32_t t121 = esp;
        esp = t120;
        /* 5debc9 fstp dword ptr [esp + 0x8] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8), (float)t118);
        /* 5debcd fld dword ptr [eax + 0x4] */
        const double t122 = (double)ldf((gp(g, eax) + 0x4));
        /* 5debd0 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t122);
        /* 5debd4 fld dword ptr [eax] */
        const double t123 = (double)ldf(gp(g, eax));
        /* 5debd6 mov eax, esi */
        eax = esi;
        /* 5debd8 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t123);
        /* 5debdb call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5debe0u, 0, 0);
        /* 5debe0 mov edx, dword ptr [edi + 0x38] */
        edx = rd32((gp(g, edi) + 0x38));
        /* 5debe3 mov eax, dword ptr [edx + 0x30] */
        eax = rd32((gp(g, edx) + 0x30));
        /* 5debe6 add esp, 0xc */
        const uint32_t t124 = (uint32_t)(esp + 0xcu);
        esp = t124;
        /* 5debe9 test eax, eax */
        const uint32_t t125 = (eax & eax);
        /* 5debeb je 0x5debfc */
        if (t125 == 0) {
        fl_z = t125 == 0; fl_s = ((int32_t)t125 < 0);
        goto L_5debfc;
        }
        fl_z = t125 == 0; fl_s = ((int32_t)t125 < 0);
        goto L_5debed;
        L_5deba6: COVX(0x5deba6);
        /* 5deba6 push 0x30 */
        const uint32_t t126 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t126);
        /* 5deba8 push 0x0 */
        const uint32_t t127 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t127);
        /* 5debaa push esi */
        const uint32_t t128 = esi;
        esp -= 4; wr32(gp(g, esp), t128);
        /* 5debab call 0x7acde0 */
        X86C_RCSYNC();
        CALL(sub_7acde0, 0x7acde0u, 0x5debb0u, 0, 0);
        /* 5debb0 fld1  */
        /* 5debb2 fst dword ptr [esi] */
        stf(gp(g, esi), (float)1.0);
        /* 5debb4 add esp, 0xc */
        const uint32_t t129 = (uint32_t)(esp + 0xcu);
        esp = t129;
        /* 5debb7 fst dword ptr [esi + 0x14] */
        stf((gp(g, esi) + 0x14), (float)1.0);
        /* 5debba fstp dword ptr [esi + 0x28] */
        stf((gp(g, esi) + 0x28), (float)1.0);
        fl_z = t129 == 0; fl_s = ((int32_t)t129 < 0);
        goto L_5debbd;
        L_5df2e7: COVX(0x5df2e7);
        /* 5df2e7 mov eax, dword ptr [esp + 0x3c] */
        eax = rd32((gp(g, esp) + 0x3c));
        /* 5df2eb test eax, eax */
        const uint32_t t130 = (eax & eax);
        /* 5df2ed je 0x5df302 */
        if (t130 == 0) {
        fl_z = t130 == 0; fl_s = ((int32_t)t130 < 0);
        goto L_5df302;
        }
        fl_z = t130 == 0; fl_s = ((int32_t)t130 < 0);
        goto L_5df2ef;
        L_5df2d4: COVX(0x5df2d4);
        /* 5df2d4 push ecx */
        const uint32_t t131 = ecx;
        esp -= 4; wr32(gp(g, esp), t131);
        /* 5df2d5 mov ebx, esi */
        ebx = esi;
        /* 5df2d7 call 0x4274e0 */
        X86C_RCSYNC();
        CALL(sub_4274e0, 0x4274e0u, 0x5df2dcu, 0, 0);
        /* 5df2dc mov edi, dword ptr [esp + 0x5c] */
        edi = rd32((gp(g, esp) + 0x5c));
        /* 5df2e0 mov ebx, dword ptr [esp + 0x6c] */
        ebx = rd32((gp(g, esp) + 0x6c));
        /* 5df2e4 add esp, 0x4 */
        const uint32_t t132 = (uint32_t)(esp + 0x4u);
        esp = t132;
        fl_z = t132 == 0; fl_s = ((int32_t)t132 < 0);
        goto L_5df2e7;
        L_5ded3d: COVX(0x5ded3d);
        /* 5ded3d mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5ded40 fld dword ptr [eax + 0x3c] */
        const double t133 = (double)ldf((gp(g, eax) + 0x3c));
        /* 5ded43 sub esp, 0xc */
        const uint32_t t134 = (uint32_t)(esp - 0xcu);
        const uint32_t t135 = esp;
        esp = t134;
        /* 5ded46 fchs  */
        const double t136 = -t133;
        /* 5ded48 fstp dword ptr [esp + 0x8] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8), (float)t136);
        /* 5ded4c fld dword ptr [eax + 0x38] */
        const double t137 = (double)ldf((gp(g, eax) + 0x38));
        /* 5ded4f fchs  */
        const double t138 = -t137;
        /* 5ded51 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t138);
        /* 5ded55 fld dword ptr [eax + 0x34] */
        const double t139 = (double)ldf((gp(g, eax) + 0x34));
        /* 5ded58 mov eax, esi */
        eax = esi;
        /* 5ded5a fchs  */
        const double t140 = -t139;
        /* 5ded5c fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t140);
        /* 5ded5f call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5ded64u, 0, 0);
        /* 5ded64 lea edx, [esp + 0x20] */
        edx = (uint32_t)(esp + 0x20u);
        /* 5ded68 add esp, 0xc */
        const uint32_t t141 = (uint32_t)(esp + 0xcu);
        esp = t141;
        /* 5ded6b push 0x0 */
        const uint32_t t142 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t142);
        /* 5ded6d mov ecx, edx */
        ecx = edx;
        /* 5ded6f call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x5ded74u, 0, 0);
        /* 5ded74 add esi, -0x30 */
        const uint32_t t143 = (uint32_t)(esi + 0xffffffd0u);
        esi = t143;
        /* 5ded77 add esp, 0x4 */
        const uint32_t t144 = (uint32_t)(esp + 0x4u);
        esp = t144;
        /* 5ded7a cmp esi, dword ptr [0x267053c] */
        const uint32_t t145 = esi;
        const uint32_t t146 = rd32(g + (uint32_t)(0x267053cu));
        /* 5ded80 jb 0x5ded88 */
        if (t145 < t146) {
        fl_z = (uint32_t)t145 == (uint32_t)t146; fl_s = ((int32_t)(uint32_t)(t145 - t146) < 0);
        goto L_5ded88;
        }
        fl_z = (uint32_t)t145 == (uint32_t)t146; fl_s = ((int32_t)(uint32_t)(t145 - t146) < 0);
        goto L_5ded82;
        L_5ded2e: COVX(0x5ded2e);
        /* 5ded2e push eax */
        const uint32_t t147 = eax;
        esp -= 4; wr32(gp(g, esp), t147);
        /* 5ded2f mov ebx, esi */
        ebx = esi;
        /* 5ded31 call 0x4275b0 */
        X86C_RCSYNC();
        CALL(sub_4275b0, 0x4275b0u, 0x5ded36u, 0, 0);
        /* 5ded36 mov ebx, dword ptr [esp + 0x6c] */
        ebx = rd32((gp(g, esp) + 0x6c));
        /* 5ded3a add esp, 0x4 */
        const uint32_t t148 = (uint32_t)(esp + 0x4u);
        esp = t148;
        fl_z = t148 == 0; fl_s = ((int32_t)t148 < 0);
        goto L_5ded3d;
        L_5debfc: COVX(0x5debfc);
        /* 5debfc mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5debff fld dword ptr [eax + 0x3c] */
        const double t149 = (double)ldf((gp(g, eax) + 0x3c));
        /* 5dec02 sub esp, 0xc */
        const uint32_t t150 = (uint32_t)(esp - 0xcu);
        const uint32_t t151 = esp;
        esp = t150;
        /* 5dec05 fchs  */
        const double t152 = -t149;
        /* 5dec07 fstp dword ptr [esp + 0x8] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8), (float)t152);
        /* 5dec0b fld dword ptr [eax + 0x38] */
        const double t153 = (double)ldf((gp(g, eax) + 0x38));
        /* 5dec0e fchs  */
        const double t154 = -t153;
        /* 5dec10 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t154);
        /* 5dec14 fld dword ptr [eax + 0x34] */
        const double t155 = (double)ldf((gp(g, eax) + 0x34));
        /* 5dec17 mov eax, esi */
        eax = esi;
        /* 5dec19 fchs  */
        const double t156 = -t155;
        /* 5dec1b fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t156);
        /* 5dec1e call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5dec23u, 0, 0);
        /* 5dec23 lea edx, [esp + 0x20] */
        edx = (uint32_t)(esp + 0x20u);
        /* 5dec27 add esp, 0xc */
        const uint32_t t157 = (uint32_t)(esp + 0xcu);
        esp = t157;
        /* 5dec2a push 0x0 */
        const uint32_t t158 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t158);
        /* 5dec2c mov ecx, edx */
        ecx = edx;
        /* 5dec2e call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x5dec33u, 0, 0);
        /* 5dec33 add esi, -0x30 */
        const uint32_t t159 = (uint32_t)(esi + 0xffffffd0u);
        esi = t159;
        /* 5dec36 add esp, 0x4 */
        const uint32_t t160 = (uint32_t)(esp + 0x4u);
        esp = t160;
        /* 5dec39 cmp esi, dword ptr [0x267053c] */
        const uint32_t t161 = esi;
        const uint32_t t162 = rd32(g + (uint32_t)(0x267053cu));
        /* 5dec3f jb 0x5dec47 */
        if (t161 < t162) {
        fl_z = (uint32_t)t161 == (uint32_t)t162; fl_s = ((int32_t)(uint32_t)(t161 - t162) < 0);
        goto L_5dec47;
        }
        fl_z = (uint32_t)t161 == (uint32_t)t162; fl_s = ((int32_t)(uint32_t)(t161 - t162) < 0);
        goto L_5dec41;
        L_5debed: COVX(0x5debed);
        /* 5debed push eax */
        const uint32_t t163 = eax;
        esp -= 4; wr32(gp(g, esp), t163);
        /* 5debee mov ebx, esi */
        ebx = esi;
        /* 5debf0 call 0x4275b0 */
        X86C_RCSYNC();
        CALL(sub_4275b0, 0x4275b0u, 0x5debf5u, 0, 0);
        /* 5debf5 mov ebx, dword ptr [esp + 0x6c] */
        ebx = rd32((gp(g, esp) + 0x6c));
        /* 5debf9 add esp, 0x4 */
        const uint32_t t164 = (uint32_t)(esp + 0x4u);
        esp = t164;
        fl_z = t164 == 0; fl_s = ((int32_t)t164 < 0);
        goto L_5debfc;
        L_5df302: COVX(0x5df302);
        /* 5df302 fld dword ptr [ebx + 0x24] */
        const double t165 = (double)ldf((gp(g, ebx) + 0x24));
        /* 5df305 mov ecx, 0x1e */
        ecx = 0x1eu;
        /* 5df30a fadd qword ptr [0x905030] */
        X86C_RCSYNC();
        const double t166 = R(t165 + ldd(g + (uint32_t)(0x905030u)));
        /* 5df310 fnstcw word ptr [esp + 0x38] */
        wr16((gp(g, esp) + 0x38), X86C_FNSTCW());
        /* 5df314 movzx eax, word ptr [esp + 0x38] */
        eax = rd16z((gp(g, esp) + 0x38));
        /* 5df319 or eax, 0xc00 */
        const uint32_t t167 = (uint32_t)(eax | 0xc00u);
        eax = t167;
        /* 5df31e mov dword ptr [esp + 0xc], eax */
        wr32((gp(g, esp) + 0xc), eax);
        /* 5df322 fldcw word ptr [esp + 0xc] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0xc)));
        /* 5df326 fistp dword ptr [esp + 0xc] */
        wr32((gp(g, esp) + 0xc), X86C_FIST32(t166));
        /* 5df32a mov dl, byte ptr [esp + 0xc] */
        edx = (edx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0xcu)]) & 0xFFu) << 0);
        /* 5df32e movzx eax, dl */
        eax = ((edx >> 0) & 0xFFu);
        /* 5df331 cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 5df332 fldcw word ptr [esp + 0x38] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x38)));
        /* 5df336 idiv ecx */
        const uint32_t t168 = ecx;
        const uint64_t t169 = ((uint64_t)edx << 32) | eax;
        if ((int32_t)t168 == 0 || ((int32_t)t168 == -1 && t169 == 0x8000000000000000ull) || (int64_t)t169 / (int32_t)t168 != (int32_t)((int64_t)t169 / (int32_t)t168)) { X86C_DIVERR(0x5df338u); }
        eax = (uint32_t)(int32_t)((int64_t)t169 / (int32_t)t168); edx = (uint32_t)(int32_t)((int64_t)t169 % (int32_t)t168);
        /* 5df338 lea edx, [edx + 4*edx] */
        edx = (uint32_t)(edx + 4*edx);
        /* 5df33b shl edx, 0x4 */
        const uint32_t t170 = (uint32_t)(edx << 4);
        edx = t170;
        /* 5df33e add edx, 0x10d9810 */
        const uint32_t t171 = (uint32_t)(edx + 0x10d9810u);
        edx = t171;
        /* 5df344 push edx */
        const uint32_t t172 = edx;
        esp -= 4; wr32(gp(g, esp), t172);
        /* 5df345 push 0x0 */
        const uint32_t t173 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t173);
        /* 5df347 push edi */
        const uint32_t t174 = edi;
        esp -= 4; wr32(gp(g, esp), t174);
        /* 5df348 call 0x5de3d0 */
        X86C_RCSYNC();
        CALL(sub_5de3d0, 0x5de3d0u, 0x5df34du, 0, 0);
        /* 5df34d mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df353 add esp, 0xc */
        const uint32_t t175 = (uint32_t)(esp + 0xcu);
        esp = t175;
        /* 5df356 push edi */
        const uint32_t t176 = edi;
        esp -= 4; wr32(gp(g, esp), t176);
        /* 5df357 mov ecx, edi */
        ecx = edi;
        /* 5df359 call 0x427040 */
        CALL(sub_427040, 0x427040u, 0x5df35eu, 0, 0);
        /* 5df35e fld dword ptr [0x8af004] */
        const double t177 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5df364 add esp, 0x4 */
        const uint32_t t178 = (uint32_t)(esp + 0x4u);
        esp = t178;
        /* 5df367 xor esi, esi */
        esi = 0u;
        { const double n0_ = t177; x[0] = n0_; }
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_5df369;
        L_5df2ef: COVX(0x5df2ef);
        /* 5df2ef push eax */
        const uint32_t t179 = eax;
        esp -= 4; wr32(gp(g, esp), t179);
        /* 5df2f0 mov ebx, esi */
        ebx = esi;
        /* 5df2f2 call 0x427680 */
        X86C_RCSYNC();
        CALL(sub_427680, 0x427680u, 0x5df2f7u, 0, 0);
        /* 5df2f7 mov edi, dword ptr [esp + 0x5c] */
        edi = rd32((gp(g, esp) + 0x5c));
        /* 5df2fb mov ebx, dword ptr [esp + 0x6c] */
        ebx = rd32((gp(g, esp) + 0x6c));
        /* 5df2ff add esp, 0x4 */
        const uint32_t t180 = (uint32_t)(esp + 0x4u);
        esp = t180;
        fl_z = t180 == 0; fl_s = ((int32_t)t180 < 0);
        goto L_5df302;
        L_5ded88: COVX(0x5ded88);
        /* 5ded88 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5ded8b mov ecx, dword ptr [eax + 0x30] */
        ecx = rd32((gp(g, eax) + 0x30));
        /* 5ded8e add dword ptr [esp + 0x50], ecx */
        const uint32_t t181 = (uint32_t)(rd32((gp(g, esp) + 0x50)) + ecx);
        wr32((gp(g, esp) + 0x50), t181);
        /* 5ded92 cmp byte ptr [ebx + 0x3], 0x2 */
        const uint32_t t182 = (uint32_t)g[(uint32_t)(ebx + 0x3u)];
        const uint32_t t183 = 0x2u;
        /* 5ded96 jbe 0x5dedd3 */
        if ((uint8_t)t182 <= (uint8_t)t183) {
        fl_z = (uint8_t)t182 == (uint8_t)t183; fl_s = ((int8_t)(uint8_t)(t182 - t183) < 0);
        goto L_5dedd3;
        }
        fl_z = (uint8_t)t182 == (uint8_t)t183; fl_s = ((int8_t)(uint8_t)(t182 - t183) < 0);
        goto L_5ded98;
        L_5ded82: COVX(0x5ded82);
        /* 5ded82 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_5ded88;
        L_5dec47: COVX(0x5dec47);
        /* 5dec47 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5dec4a mov edx, dword ptr [ebx + 0x14] */
        edx = rd32((gp(g, ebx) + 0x14));
        /* 5dec4d mov ecx, dword ptr [esp + 0x50] */
        ecx = rd32((gp(g, esp) + 0x50));
        /* 5dec51 add ecx, dword ptr [eax + 0x30] */
        const uint32_t t184 = (uint32_t)(ecx + rd32((gp(g, eax) + 0x30)));
        ecx = t184;
        /* 5dec54 mov dword ptr [eax + 0x5c], edx */
        wr32((gp(g, eax) + 0x5c), edx);
        /* 5dec57 mov edx, dword ptr [ebx + 0x18] */
        edx = rd32((gp(g, ebx) + 0x18));
        /* 5dec5a mov dword ptr [eax + 0x60], edx */
        wr32((gp(g, eax) + 0x60), edx);
        /* 5dec5d mov edx, dword ptr [ebx + 0x1c] */
        edx = rd32((gp(g, ebx) + 0x1c));
        /* 5dec60 mov dword ptr [eax + 0x64], edx */
        wr32((gp(g, eax) + 0x64), edx);
        /* 5dec63 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 5dec67 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 5dec6b lea esi, [ebx + 0x14] */
        esi = (uint32_t)(ebx + 0x14u);
        /* 5dec6e mov dword ptr [esi], eax */
        wr32(gp(g, esi), eax);
        /* 5dec70 mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 5dec74 mov dword ptr [esi + 0x4], edx */
        wr32((gp(g, esi) + 0x4), edx);
        /* 5dec77 mov edx, dword ptr [esp + 0x4c] */
        edx = rd32((gp(g, esp) + 0x4c));
        /* 5dec7b mov dword ptr [esi + 0x8], eax */
        wr32((gp(g, esi) + 0x8), eax);
        /* 5dec7e mov eax, dword ptr [esp + 0x54] */
        eax = rd32((gp(g, esp) + 0x54));
        /* 5dec82 mov dword ptr [ebx + 0x8], edx */
        wr32((gp(g, ebx) + 0x8), edx);
        /* 5dec85 mov dword ptr [ebx + 0xc], ecx */
        wr32((gp(g, ebx) + 0xc), ecx);
        /* 5dec88 mov dword ptr [ebx + 0x10], eax */
        wr32((gp(g, ebx) + 0x10), eax);
        /* 5dec8b fld dword ptr [0x8af004] */
        const double t185 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5dec91 mov ecx, dword ptr [edi + 0x38] */
        ecx = rd32((gp(g, edi) + 0x38));
        /* 5dec94 fstp dword ptr [ecx + 0x68] */
        X86C_RCSYNC();
        stf((gp(g, ecx) + 0x68), (float)t185);
        /* 5dec97 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5dec9a fld dword ptr [eax] */
        const double t186 = (double)ldf(gp(g, eax));
        /* 5dec9c fld qword ptr [0x905898] */
        const double t187 = ldd(g + (uint32_t)(0x905898u));
        /* 5deca2 fmul st(1), st */
        const double t188 = R(t186 * t187);
        /* 5deca4 fxch st(1) */
        /* 5deca6 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t188);
        /* 5deca8 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5decab fld dword ptr [eax + 0x4] */
        const double t189 = (double)ldf((gp(g, eax) + 0x4));
        /* 5decae fmul st, st(1) */
        const double t190 = R(t189 * t187);
        /* 5decb0 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t190);
        /* 5decb3 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5decb6 fld dword ptr [eax + 0x8] */
        const double t191 = (double)ldf((gp(g, eax) + 0x8));
        /* 5decb9 fmul st, st(1) */
        const double t192 = R(t191 * t187);
        /* 5decbb fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t192);
        /* 5decbe mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5decc1 fmul dword ptr [eax + 0x54] */
        const double t193 = R(t187 * (double)ldf((gp(g, eax) + 0x54)));
        /* 5decc4 fstp dword ptr [eax + 0x54] */
        stf((gp(g, eax) + 0x54), (float)t193);
        /* 5decc7 jmp 0x5df09c */
        fl_z = t184 == 0; fl_s = ((int32_t)t184 < 0);
        goto L_5df09c;
        L_5dec41: COVX(0x5dec41);
        /* 5dec41 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_5dec47;
        L_5df369: COVX(0x5df369);
        /* 5df369 mov eax, dword ptr [esi + 0x1dea6c0] */
        eax = rd32((gp(g, esi) + 0x1dea6c0));
        /* 5df36f test eax, eax */
        const uint32_t t194 = (eax & eax);
        /* 5df371 je 0x5df722 */
        if (t194 == 0) {
        fl_z = t194 == 0; fl_s = ((int32_t)t194 < 0);
        goto L_5df722;
        }
        fl_z = t194 == 0; fl_s = ((int32_t)t194 < 0);
        goto L_5df377;
        L_5dedd3: COVX(0x5dedd3);
        /* 5dedd3 mov dword ptr [esp + 0x54], 0x0 */
        wr32((gp(g, esp) + 0x54), 0x0u);
        goto L_5deddb;
        L_5ded98: COVX(0x5ded98);
        /* 5ded98 fld1  */
        /* 5ded9a lea ecx, [ebx + 0x8] */
        ecx = (uint32_t)(ebx + 0x8u);
        /* 5ded9d fcomp dword ptr [eax + 0x54] */
        const unsigned t195 = cmpcc(1.0, (double)ldf((gp(g, eax) + 0x54)));
        /* 5deda0 lea esi, [esp + 0x4c] */
        esi = (uint32_t)(esp + 0x4cu);
        /* 5deda4 fnstsw ax */
        ax_sw = swbase | t195 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5deda6 test ah, 0x5 */
        /* 5deda9 jp 0x5dedb2 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_5dedb2;
        }
        goto L_5dedab;
        L_5df09c: COVX(0x5df09c);
        /* 5df09c fld dword ptr [0x109e030] */
        const double t196 = (double)ldf(g + (uint32_t)(0x109e030u));
        /* 5df0a2 push ecx */
        const uint32_t t197 = ecx;
        esp -= 4; wr32(gp(g, esp), t197);
        /* 5df0a3 mov eax, esi */
        eax = esi;
        /* 5df0a5 fstp dword ptr [esp] */
        X86C_RCSYNC();
        stf(gp(g, esp), (float)t196);
        /* 5df0a8 call 0x46c730 */
        CALL(sub_46c730, 0x46c730u, 0x5df0adu, 0, 0);
        /* 5df0ad add esp, 0x4 */
        const uint32_t t198 = (uint32_t)(esp + 0x4u);
        esp = t198;
        /* 5df0b0 test eax, eax */
        const uint32_t t199 = (eax & eax);
        /* 5df0b2 je 0x5df0e5 */
        if (t199 == 0) {
        fl_z = t199 == 0; fl_s = ((int32_t)t199 < 0);
        goto L_5df0e5;
        }
        fl_z = t199 == 0; fl_s = ((int32_t)t199 < 0);
        goto L_5df0b4;
        L_5df722: COVX(0x5df722);
        /* 5df722 add esi, 0x4 */
        const uint32_t t200 = (uint32_t)(esi + 0x4u);
        esi = t200;
        /* 5df725 cmp esi, 0x8 */
        const uint32_t t201 = esi;
        const uint32_t t202 = 0x8u;
        /* 5df728 jl 0x5df369 */
        if ((int32_t)t201 < (int32_t)t202) {
        fl_z = (uint32_t)t201 == (uint32_t)t202; fl_s = ((int32_t)(uint32_t)(t201 - t202) < 0);
        goto L_5df369;
        }
        fl_z = (uint32_t)t201 == (uint32_t)t202; fl_s = ((int32_t)(uint32_t)(t201 - t202) < 0);
        goto L_5df72e;
        L_5df377: COVX(0x5df377);
        /* 5df377 mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 5df37a fstp st(0) */
        /* 5df37c mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 5df37f mov ecx, dword ptr [esi + 0x1dea6e0] */
        ecx = rd32((gp(g, esi) + 0x1dea6e0));
        /* 5df385 fld dword ptr [eax + 0x8] */
        const double t203 = (double)ldf((gp(g, eax) + 0x8));
        /* 5df388 mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 5df38b fadd dword ptr [ecx] */
        X86C_RCSYNC();
        const double t204 = R(t203 + (double)ldf(gp(g, ecx)));
        /* 5df38d add eax, 0x8 */
        const uint32_t t205 = (uint32_t)(eax + 0x8u);
        eax = t205;
        /* 5df390 add eax, 0x4 */
        const uint32_t t206 = (uint32_t)(eax + 0x4u);
        eax = t206;
        /* 5df393 add ecx, 0x4 */
        const uint32_t t207 = (uint32_t)(ecx + 0x4u);
        ecx = t207;
        /* 5df396 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t204);
        /* 5df39a lea edx, [esp + 0x14] */
        edx = (uint32_t)(esp + 0x14u);
        /* 5df39e fld dword ptr [eax] */
        const double t208 = (double)ldf(gp(g, eax));
        /* 5df3a0 push 0x0 */
        const uint32_t t209 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t209);
        /* 5df3a2 fadd dword ptr [ecx] */
        const double t210 = R(t208 + (double)ldf(gp(g, ecx)));
        /* 5df3a4 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t210);
        /* 5df3a8 fld dword ptr [ecx + 0x4] */
        const double t211 = (double)ldf((gp(g, ecx) + 0x4));
        /* 5df3ab mov ecx, edx */
        ecx = edx;
        /* 5df3ad fadd dword ptr [eax + 0x4] */
        const double t212 = R(t211 + (double)ldf((gp(g, eax) + 0x4)));
        /* 5df3b0 mov eax, edi */
        eax = edi;
        /* 5df3b2 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t212);
        /* 5df3b6 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x5df3bbu, 0, 0);
        /* 5df3bb fld dword ptr [esp + 0x18] */
        const double t213 = (double)ldf((gp(g, esp) + 0x18));
        /* 5df3bf add esp, 0x4 */
        const uint32_t t214 = (uint32_t)(esp + 0x4u);
        esp = t214;
        /* 5df3c2 fld st(0) */
        /* 5df3c4 fabs  */
        const double t215 = __builtin_fabs(t213);
        /* 5df3c6 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t215);
        /* 5df3ca fld dword ptr [esp + 0xc] */
        const double t216 = (double)ldf((gp(g, esp) + 0xc));
        /* 5df3ce fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t216);
        /* 5df3d2 fld dword ptr [esp + 0x1c] */
        const double t217 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5df3d6 fld st(0) */
        /* 5df3d8 fabs  */
        const double t218 = __builtin_fabs(t217);
        /* 5df3da fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t218);
        /* 5df3de fld dword ptr [esp + 0xc] */
        const double t219 = (double)ldf((gp(g, esp) + 0xc));
        /* 5df3e2 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t219);
        /* 5df3e6 fld dword ptr [esp + 0x3c] */
        const double t220 = (double)ldf((gp(g, esp) + 0x3c));
        /* 5df3ea fld dword ptr [esp + 0x4c] */
        const double t221 = (double)ldf((gp(g, esp) + 0x4c));
        /* 5df3ee fcom st(1) */
        const unsigned t222 = cmpcc(t221, t220);
        /* 5df3f0 fnstsw ax */
        ax_sw = swbase | t222 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df3f2 test ah, 0x41 */
        /* 5df3f5 jne 0x5df714 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t221; const double n1_ = t220; const double n2_ = t217; const double n3_ = t213; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5df714;
        }
        { const double n0_ = t221; const double n1_ = t220; const double n2_ = t217; const double n3_ = t213; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5df3fb;
        L_5deddb: COVX(0x5deddb);
        /* 5deddb fld dword ptr [esp + 0x14] */
        const double t223 = (double)ldf((gp(g, esp) + 0x14));
        /* 5deddf lea esi, [ebx + 0x14] */
        esi = (uint32_t)(ebx + 0x14u);
        /* 5dede2 mov eax, esi */
        eax = esi;
        /* 5dede4 fsub dword ptr [eax] */
        X86C_RCSYNC();
        const double t224 = R(t223 - (double)ldf(gp(g, eax)));
        /* 5dede6 add eax, 0x4 */
        const uint32_t t225 = (uint32_t)(eax + 0x4u);
        eax = t225;
        /* 5dede9 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t224);
        /* 5deded fld dword ptr [esp + 0x18] */
        const double t226 = (double)ldf((gp(g, esp) + 0x18));
        /* 5dedf1 fsub dword ptr [eax] */
        const double t227 = R(t226 - (double)ldf(gp(g, eax)));
        /* 5dedf3 fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t227);
        /* 5dedf7 fld dword ptr [esp + 0x1c] */
        const double t228 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5dedfb fsub dword ptr [eax + 0x4] */
        const double t229 = R(t228 - (double)ldf((gp(g, eax) + 0x4)));
        /* 5dedfe lea eax, [esp + 0x5c] */
        eax = (uint32_t)(esp + 0x5cu);
        /* 5dee02 fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t229);
        /* 5dee06 call 0x77fc30 */
        CALL(sub_77fc30, 0x77fc30u, 0x5dee0bu, 0, 1);
        /* 5dee0b mov ecx, dword ptr [esp + 0x84] */
        ecx = rd32((gp(g, esp) + 0x84));
        /* 5dee12 fnstcw word ptr [esp + 0x38] */
        wr16((gp(g, esp) + 0x38), X86C_FNSTCW());
        /* 5dee16 fimul dword ptr [ecx + 0x18] */
        const double t230 = R(x[0] * (double)(int32_t)rd32((gp(g, ecx) + 0x18)));
        /* 5dee19 movzx eax, word ptr [esp + 0x38] */
        eax = rd16z((gp(g, esp) + 0x38));
        /* 5dee1e or eax, 0xc00 */
        const uint32_t t231 = (uint32_t)(eax | 0xc00u);
        eax = t231;
        /* 5dee23 mov dword ptr [esp + 0x34], eax */
        wr32((gp(g, esp) + 0x34), eax);
        /* 5dee27 fmul qword ptr [0x905528] */
        const double t232 = R(t230 * ldd(g + (uint32_t)(0x905528u)));
        /* 5dee2d fldcw word ptr [esp + 0x34] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x34)));
        /* 5dee31 fistp dword ptr [esp + 0x34] */
        wr32((gp(g, esp) + 0x34), X86C_FIST32(t232));
        /* 5dee35 mov ax, word ptr [esp + 0x34] */
        eax = (eax & 0xFFFF0000u) | ((rd16z((gp(g, esp) + 0x34))) & 0xFFFFu);
        /* 5dee3a add word ptr [ebx + 0x6], ax */
        const uint32_t t233 = (uint32_t)(rd16z((gp(g, ebx) + 0x6)) + (eax & 0xFFFFu));
        wr16((gp(g, ebx) + 0x6), t233);
        /* 5dee3e mov edx, dword ptr [ecx + 0x30] */
        edx = rd32((gp(g, ecx) + 0x30));
        /* 5dee41 fldcw word ptr [esp + 0x38] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x38)));
        /* 5dee45 mov eax, dword ptr [ecx + 0x34] */
        eax = rd32((gp(g, ecx) + 0x34));
        /* 5dee48 mov ecx, dword ptr [ecx + 0x38] */
        ecx = rd32((gp(g, ecx) + 0x38));
        /* 5dee4b mov dword ptr [esp + 0x60], eax */
        wr32((gp(g, esp) + 0x60), eax);
        /* 5dee4f mov dword ptr [esp + 0x5c], edx */
        wr32((gp(g, esp) + 0x5c), edx);
        /* 5dee53 mov dword ptr [esp + 0x64], ecx */
        wr32((gp(g, esp) + 0x64), ecx);
        /* 5dee57 fld dword ptr [0x8af004] */
        const double t234 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5dee5d fstp dword ptr [esp + 0x60] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x60), (float)t234);
        /* 5dee61 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x5dee66u, 0, 0);
        /* 5dee66 cmp dword ptr [0x1a557fc], 0x0 */
        const uint32_t t235 = rd32(g + (uint32_t)(0x1a557fcu));
        const uint32_t t236 = 0x0u;
        /* 5dee6d je 0x5dee91 */
        if (t235 == t236) {
        fl_z = (uint32_t)t235 == (uint32_t)t236; fl_s = ((int32_t)(uint32_t)(t235 - t236) < 0);
        goto L_5dee91;
        }
        fl_z = (uint32_t)t235 == (uint32_t)t236; fl_s = ((int32_t)(uint32_t)(t235 - t236) < 0);
        goto L_5dee6f;
        L_5dedb2: COVX(0x5dedb2);
        /* 5dedb2 call 0x5de8a0 */
        X86C_RCSYNC();
        CALL(sub_5de8a0, 0x5de8a0u, 0x5dedb7u, 0, 0);
        goto L_5dedb7;
        L_5dedab: COVX(0x5dedab);
        /* 5dedab call 0x5de950 */
        X86C_RCSYNC();
        CALL(sub_5de950, 0x5de950u, 0x5dedb0u, 0, 0);
        /* 5dedb0 jmp 0x5dedb7 */
        goto L_5dedb7;
        L_5df0e5: COVX(0x5df0e5);
        /* 5df0e5 cmp dword ptr [esp + 0x20], 0x0 */
        const uint32_t t237 = rd32((gp(g, esp) + 0x20));
        const uint32_t t238 = 0x0u;
        /* 5df0ea je 0x5df18f */
        if (t237 == t238) {
        fl_z = (uint32_t)t237 == (uint32_t)t238; fl_s = ((int32_t)(uint32_t)(t237 - t238) < 0);
        goto L_5df18f;
        }
        fl_z = (uint32_t)t237 == (uint32_t)t238; fl_s = ((int32_t)(uint32_t)(t237 - t238) < 0);
        goto L_5df0f0;
        L_5df0b4: COVX(0x5df0b4);
        /* 5df0b4 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 5df0b6 cmp eax, 0xffc00000 */
        const uint32_t t239 = eax;
        const uint32_t t240 = 0xffc00000u;
        /* 5df0bb je 0x5df0e5 */
        if (t239 == t240) {
        fl_z = (uint32_t)t239 == (uint32_t)t240; fl_s = ((int32_t)(uint32_t)(t239 - t240) < 0);
        goto L_5df0e5;
        }
        fl_z = (uint32_t)t239 == (uint32_t)t240; fl_s = ((int32_t)(uint32_t)(t239 - t240) < 0);
        goto L_5df0bd;
        L_5df72e: COVX(0x5df72e);
        /* 5df72e lea eax, [edi - 0x30] */
        eax = (uint32_t)(edi + 0xffffffd0u);
        /* 5df731 cmp eax, dword ptr [0x267053c] */
        const uint32_t t241 = eax;
        const uint32_t t242 = rd32(g + (uint32_t)(0x267053cu));
        /* 5df737 jb 0x5df740 */
        if (t241 < t242) {
        fl_z = (uint32_t)t241 == (uint32_t)t242; fl_s = ((int32_t)(uint32_t)(t241 - t242) < 0);
        goto L_5df740;
        }
        fl_z = (uint32_t)t241 == (uint32_t)t242; fl_s = ((int32_t)(uint32_t)(t241 - t242) < 0);
        goto L_5df739;
        L_5df714: COVX(0x5df714);
        /* 5df714 fstp st(0) */
        /* 5df716 fstp st(0) */
        /* 5df718 fstp st(0) */
        /* 5df71a fstp st(0) */
        /* 5df71c fld dword ptr [0x8af004] */
        const double t243 = (double)ldf(g + (uint32_t)(0x8af004u));
        { const double n0_ = t243; x[0] = n0_; }
        goto L_5df722;
        L_5df3fb: COVX(0x5df3fb);
        /* 5df3fb fld dword ptr [esp + 0x18] */
        const double t244 = (double)ldf((gp(g, esp) + 0x18));
        /* 5df3ff fabs  */
        const double t245 = __builtin_fabs(t244);
        /* 5df401 fstp dword ptr [esp + 0xc] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0xc), (float)t245);
        /* 5df405 fld dword ptr [esp + 0xc] */
        const double t246 = (double)ldf((gp(g, esp) + 0xc));
        /* 5df409 fld dword ptr [esp + 0x50] */
        const double t247 = (double)ldf((gp(g, esp) + 0x50));
        /* 5df40d fcompp  */
        const unsigned t248 = cmpcc(t247, t246);
        /* 5df40f fnstsw ax */
        ax_sw = swbase | t248 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df411 test ah, 0x41 */
        /* 5df414 jne 0x5df714 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_5df714;
        }
        goto L_5df41a;
        L_5dee91: COVX(0x5dee91);
        /* 5dee91 mov eax, dword ptr [ebx + 0x10] */
        eax = rd32((gp(g, ebx) + 0x10));
        /* 5dee94 test eax, eax */
        const uint32_t t249 = (eax & eax);
        /* 5dee96 je 0x5deeaf */
        if (t249 == 0) {
        fl_z = t249 == 0; fl_s = ((int32_t)t249 < 0);
        goto L_5deeaf;
        }
        fl_z = t249 == 0; fl_s = ((int32_t)t249 < 0);
        goto L_5dee98;
        L_5dee6f: COVX(0x5dee6f);
        /* 5dee6f mov edx, dword ptr [0x1a557fc] */
        edx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5dee75 push 0x30 */
        const uint32_t t250 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t250);
        /* 5dee77 push 0x0 */
        const uint32_t t251 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t251);
        /* 5dee79 push edx */
        const uint32_t t252 = edx;
        esp -= 4; wr32(gp(g, esp), t252);
        /* 5dee7a call 0x7acde0 */
        X86C_RCSYNC();
        CALL(sub_7acde0, 0x7acde0u, 0x5dee7fu, 0, 0);
        /* 5dee7f fld1  */
        /* 5dee81 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5dee86 fst dword ptr [eax] */
        stf(gp(g, eax), (float)1.0);
        /* 5dee88 fst dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)1.0);
        /* 5dee8b add esp, 0xc */
        const uint32_t t253 = (uint32_t)(esp + 0xcu);
        esp = t253;
        /* 5dee8e fstp dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)1.0);
        fl_z = t253 == 0; fl_s = ((int32_t)t253 < 0);
        goto L_5dee91;
        L_5dedb7: COVX(0x5dedb7);
        /* 5dedb7 mov edx, dword ptr [esp + 0x50] */
        edx = rd32((gp(g, esp) + 0x50));
        /* 5dedbb sub edx, dword ptr [ebx + 0xc] */
        const uint32_t t254 = (uint32_t)(edx - rd32((gp(g, ebx) + 0xc)));
        const uint32_t t255 = edx;
        edx = t254;
        /* 5dedbe mov dword ptr [esp + 0x34], edx */
        wr32((gp(g, esp) + 0x34), edx);
        /* 5dedc2 fild dword ptr [esp + 0x34] */
        const double t256 = (double)(int32_t)rd32((gp(g, esp) + 0x34));
        /* 5dedc6 fadd st(0), st */
        X86C_RCSYNC();
        const double t257 = R(t256 + t256);
        /* 5dedc8 call 0x8287c0 */
        { const double n0_ = t257; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x5dedcdu, 1, 0);
        /* 5dedcd mov dword ptr [esp + 0x54], eax */
        wr32((gp(g, esp) + 0x54), eax);
        /* 5dedd1 jmp 0x5deddb */
        fl_z = t254 == 0; fl_s = ((int32_t)t254 < 0);
        goto L_5deddb;
        L_5df18f: COVX(0x5df18f);
        /* 5df18f mov ecx, dword ptr [edi + 0x38] */
        ecx = rd32((gp(g, edi) + 0x38));
        /* 5df192 cmp dword ptr [ecx + 0xc], 0x0 */
        const uint32_t t258 = rd32((gp(g, ecx) + 0xc));
        const uint32_t t259 = 0x0u;
        /* 5df196 jg 0x5df1a0 */
        if ((int32_t)t258 > (int32_t)t259) {
        fl_z = (uint32_t)t258 == (uint32_t)t259; fl_s = ((int32_t)(uint32_t)(t258 - t259) < 0);
        goto L_5df1a0;
        }
        fl_z = (uint32_t)t258 == (uint32_t)t259; fl_s = ((int32_t)(uint32_t)(t258 - t259) < 0);
        goto L_5df198;
        L_5df0f0: COVX(0x5df0f0);
        /* 5df0f0 mov al, byte ptr [ebx + 0x1] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(ebx + 0x1u)]) & 0xFFu) << 0);
        /* 5df0f3 mov byte ptr [ebx + 0x3], 0x0 */
        g[(uint32_t)(ebx + 0x3u)] = (u8)(0x0u);
        /* 5df0f7 test al, 0x2 */
        const uint32_t t260 = (((eax >> 0) & 0xFFu) & 0x2u);
        /* 5df0f9 je 0x5df100 */
        if (t260 == 0) {
        fl_z = t260 == 0; fl_s = ((int8_t)t260 < 0);
        goto L_5df100;
        }
        fl_z = t260 == 0; fl_s = ((int8_t)t260 < 0);
        goto L_5df0fb;
        L_5df0bd: COVX(0x5df0bd);
        /* 5df0bd cmp eax, 0x7fc00000 */
        const uint32_t t261 = eax;
        const uint32_t t262 = 0x7fc00000u;
        /* 5df0c2 je 0x5df0e5 */
        if (t261 == t262) {
        fl_z = (uint32_t)t261 == (uint32_t)t262; fl_s = ((int32_t)(uint32_t)(t261 - t262) < 0);
        goto L_5df0e5;
        }
        fl_z = (uint32_t)t261 == (uint32_t)t262; fl_s = ((int32_t)(uint32_t)(t261 - t262) < 0);
        goto L_5df0c4;
        L_5df740: COVX(0x5df740);
        /* 5df740 mov eax, dword ptr [0x1aedcf0] */
        eax = rd32(g + (uint32_t)(0x1aedcf0u));
        /* 5df745 test eax, eax */
        const uint32_t t263 = (eax & eax);
        /* 5df747 je 0x5df921 */
        if (t263 == 0) {
        fl_z = t263 == 0; fl_s = ((int32_t)t263 < 0);
        goto L_5df921;
        }
        fl_z = t263 == 0; fl_s = ((int32_t)t263 < 0);
        goto L_5df74d;
        L_5df739: COVX(0x5df739);
        /* 5df739 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 5df73e mov edi, eax */
        edi = eax;
        goto L_5df740;
        L_5df41a: COVX(0x5df41a);
        /* 5df41a fld dword ptr [esp + 0x38] */
        const double t264 = (double)ldf((gp(g, esp) + 0x38));
        /* 5df41e fld dword ptr [esp + 0x54] */
        const double t265 = (double)ldf((gp(g, esp) + 0x54));
        /* 5df422 fcom st(1) */
        const unsigned t266 = cmpcc(t265, t264);
        /* 5df424 fnstsw ax */
        ax_sw = swbase | t266 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df426 test ah, 0x41 */
        /* 5df429 jne 0x5df710 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t265; const double n1_ = t264; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_5df710;
        }
        { const double n0_ = t265; const double n1_ = t264; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_5df42f;
        L_5deeaf: COVX(0x5deeaf);
        /* 5deeaf mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5deeb5 lea edx, [esp + 0x5c] */
        edx = (uint32_t)(esp + 0x5cu);
        /* 5deeb9 mov eax, edx */
        eax = edx;
        /* 5deebb call 0x4273b0 */
        X86C_RCSYNC();
        CALL(sub_4273b0, 0x4273b0u, 0x5deec0u, 0, 0);
        /* 5deec0 fld dword ptr [esp + 0x60] */
        const double t267 = (double)ldf((gp(g, esp) + 0x60));
        /* 5deec4 fabs  */
        const double t268 = __builtin_fabs(t267);
        /* 5deec6 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t268);
        /* 5deeca fld dword ptr [esp + 0x34] */
        const double t269 = (double)ldf((gp(g, esp) + 0x34));
        /* 5deece fsub qword ptr [0x904dc0] */
        const double t270 = R(t269 - ldd(g + (uint32_t)(0x904dc0u)));
        /* 5deed4 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t270);
        /* 5deed8 fld dword ptr [0x8af004] */
        const double t271 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5deede fcom dword ptr [esp + 0x3c] */
        const unsigned t272 = cmpcc(t271, (double)ldf((gp(g, esp) + 0x3c)));
        /* 5deee2 fnstsw ax */
        ax_sw = swbase | t272 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5deee4 test ah, 0x41 */
        /* 5deee7 jne 0x5deeef */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t271; x[0] = n0_; }
        goto L_5deeef;
        }
        { const double n0_ = t271; x[0] = n0_; }
        goto L_5deee9;
        L_5dee98: COVX(0x5dee98);
        /* 5dee98 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5dee9e push eax */
        const uint32_t t273 = eax;
        esp -= 4; wr32(gp(g, esp), t273);
        /* 5dee9f call 0x427680 */
        X86C_RCSYNC();
        CALL(sub_427680, 0x427680u, 0x5deea4u, 0, 0);
        /* 5deea4 mov edi, dword ptr [esp + 0x5c] */
        edi = rd32((gp(g, esp) + 0x5c));
        /* 5deea8 mov ebx, dword ptr [esp + 0x6c] */
        ebx = rd32((gp(g, esp) + 0x6c));
        /* 5deeac add esp, 0x4 */
        const uint32_t t274 = (uint32_t)(esp + 0x4u);
        esp = t274;
        fl_z = t274 == 0; fl_s = ((int32_t)t274 < 0);
        goto L_5deeaf;
        L_5df198: COVX(0x5df198);
        /* 5df198 cmp byte ptr [ebx], 0x1 */
        const uint32_t t275 = (uint32_t)g[(uint32_t)(ebx)];
        const uint32_t t276 = 0x1u;
        /* 5df19b jne 0x5df1a0 */
        if ((uint8_t)t275 != (uint8_t)t276) {
        fl_z = (uint8_t)t275 == (uint8_t)t276; fl_s = ((int8_t)(uint8_t)(t275 - t276) < 0);
        goto L_5df1a0;
        }
        fl_z = (uint8_t)t275 == (uint8_t)t276; fl_s = ((int8_t)(uint8_t)(t275 - t276) < 0);
        goto L_5df19d;
        L_5df100: COVX(0x5df100);
        /* 5df100 mov ecx, dword ptr [esp + 0x84] */
        ecx = rd32((gp(g, esp) + 0x84));
        /* 5df107 test byte ptr [ecx + 0x44], 0x1 */
        const uint32_t t277 = ((uint32_t)g[(uint32_t)(ecx + 0x44u)] & 0x1u);
        /* 5df10b je 0x5df117 */
        if (t277 == 0) {
        fl_z = t277 == 0; fl_s = ((int8_t)t277 < 0);
        goto L_5df117;
        }
        fl_z = t277 == 0; fl_s = ((int8_t)t277 < 0);
        goto L_5df10d;
        L_5df0fb: COVX(0x5df0fb);
        /* 5df0fb and al, 0x7f */
        const uint32_t t278 = (uint32_t)(((eax >> 0) & 0xFFu) & 0x7fu);
        eax = (eax & ~(0xFFu << 0)) | (((t278) & 0xFFu) << 0);
        /* 5df0fd mov byte ptr [ebx + 0x1], al */
        g[(uint32_t)(ebx + 0x1u)] = (u8)(((eax >> 0) & 0xFFu));
        fl_z = t278 == 0; fl_s = ((int32_t)t278 < 0);
        goto L_5df100;
        L_5df0c4: COVX(0x5df0c4);
        /* 5df0c4 movzx eax, word ptr [0x10d9500] */
        eax = rd16z(g + (uint32_t)(0x10d9500u));
        /* 5df0cb push 0xa */
        const uint32_t t279 = 0xau;
        esp -= 4; wr32(gp(g, esp), t279);
        /* 5df0cd push eax */
        const uint32_t t280 = eax;
        esp -= 4; wr32(gp(g, esp), t280);
        /* 5df0ce push 0x1 */
        const uint32_t t281 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t281);
        /* 5df0d0 mov edi, 0x9 */
        edi = 0x9u;
        /* 5df0d5 call 0x437590 */
        X86C_RCSYNC();
        CALL(sub_437590, 0x437590u, 0x5df0dau, 0, 0);
        /* 5df0da mov ebx, dword ptr [esp + 0x74] */
        ebx = rd32((gp(g, esp) + 0x74));
        /* 5df0de mov edi, dword ptr [esp + 0x64] */
        edi = rd32((gp(g, esp) + 0x64));
        /* 5df0e2 add esp, 0xc */
        const uint32_t t282 = (uint32_t)(esp + 0xcu);
        esp = t282;
        fl_z = t282 == 0; fl_s = ((int32_t)t282 < 0);
        goto L_5df0e5;
        L_5df921: COVX(0x5df921);
        /* 5df921 fstp st(0) */
        goto L_5df923;
        L_5df74d: COVX(0x5df74d);
        /* 5df74d cmp dword ptr [eax + 0xc], 0x0 */
        const uint32_t t283 = rd32((gp(g, eax) + 0xc));
        const uint32_t t284 = 0x0u;
        /* 5df751 je 0x5df921 */
        if (t283 == t284) {
        fl_z = (uint32_t)t283 == (uint32_t)t284; fl_s = ((int32_t)(uint32_t)(t283 - t284) < 0);
        goto L_5df921;
        }
        fl_z = (uint32_t)t283 == (uint32_t)t284; fl_s = ((int32_t)(uint32_t)(t283 - t284) < 0);
        goto L_5df757;
        L_5df710: COVX(0x5df710);
        /* 5df710 fstp st(2) */
        /* 5df712 fstp st(2) */
        { const double n2_ = x[4]; const double n3_ = x[5]; x[2] = n2_; x[3] = n3_; }
        goto L_5df714;
        L_5df42f: COVX(0x5df42f);
        /* 5df42f mov cl, byte ptr [ebx + 0x1] */
        ecx = (ecx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(ebx + 0x1u)]) & 0xFFu) << 0);
        /* 5df432 fld dword ptr [0x8af004] */
        const double t285 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5df438 test cl, 0x4 */
        const uint32_t t286 = (((ecx >> 0) & 0xFFu) & 0x4u);
        /* 5df43b jne 0x5df44a */
        if (t286 != 0) {
        { const double n0_ = t285; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        fl_z = t286 == 0; fl_s = ((int8_t)t286 < 0);
        goto L_5df44a;
        }
        { const double n0_ = t285; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        fl_z = t286 == 0; fl_s = ((int8_t)t286 < 0);
        goto L_5df43d;
        L_5deeef: COVX(0x5deeef);
        /* 5deeef fstp st(0) */
        goto L_5deef1;
        L_5deee9: COVX(0x5deee9);
        /* 5deee9 fstp dword ptr [esp + 0x3c] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x3c), (float)x[0]);
        /* 5deeed jmp 0x5deef1 */
        goto L_5deef1;
        L_5df19d: COVX(0x5df19d);
        /* 5df19d mov byte ptr [ebx], 0x0 */
        g[(uint32_t)(ebx)] = (u8)(0x0u);
        goto L_5df1a0;
        L_5df117: COVX(0x5df117);
        /* 5df117 test byte ptr [ebx + 0x1], 0x20 */
        const uint32_t t287 = ((uint32_t)g[(uint32_t)(ebx + 0x1u)] & 0x20u);
        /* 5df11b je 0x5df12d */
        if (t287 == 0) {
        fl_z = t287 == 0; fl_s = ((int8_t)t287 < 0);
        goto L_5df12d;
        }
        fl_z = t287 == 0; fl_s = ((int8_t)t287 < 0);
        goto L_5df11d;
        L_5df10d: COVX(0x5df10d);
        /* 5df10d cmp byte ptr [ebx], 0x1 */
        const uint32_t t288 = (uint32_t)g[(uint32_t)(ebx)];
        const uint32_t t289 = 0x1u;
        /* 5df110 je 0x5df18f */
        if ((uint8_t)t288 == (uint8_t)t289) {
        fl_z = (uint8_t)t288 == (uint8_t)t289; fl_s = ((int8_t)(uint8_t)(t288 - t289) < 0);
        goto L_5df18f;
        }
        fl_z = (uint8_t)t288 == (uint8_t)t289; fl_s = ((int8_t)(uint8_t)(t288 - t289) < 0);
        goto L_5df112;
        L_5df923: COVX(0x5df923);
        /* 5df923 cmp byte ptr [ebx + 0x3], 0x14 */
        const uint32_t t290 = (uint32_t)g[(uint32_t)(ebx + 0x3u)];
        const uint32_t t291 = 0x14u;
        /* 5df927 jbe 0x5df950 */
        if ((uint8_t)t290 <= (uint8_t)t291) {
        fl_z = (uint8_t)t290 == (uint8_t)t291; fl_s = ((int8_t)(uint8_t)(t290 - t291) < 0);
        goto L_5df950;
        }
        fl_z = (uint8_t)t290 == (uint8_t)t291; fl_s = ((int8_t)(uint8_t)(t290 - t291) < 0);
        goto L_5df929;
        L_5df757: COVX(0x5df757);
        /* 5df757 mov ecx, dword ptr [eax + 0x3c] */
        ecx = rd32((gp(g, eax) + 0x3c));
        /* 5df75a mov dword ptr [esp + 0x3c], ecx */
        wr32((gp(g, esp) + 0x3c), ecx);
        /* 5df75e test ecx, ecx */
        const uint32_t t292 = (ecx & ecx);
        /* 5df760 je 0x5df921 */
        if (t292 == 0) {
        fl_z = t292 == 0; fl_s = ((int32_t)t292 < 0);
        goto L_5df921;
        }
        fl_z = t292 == 0; fl_s = ((int32_t)t292 < 0);
        goto L_5df766;
        L_5df44a: COVX(0x5df44a);
        /* 5df44a fld st(3) */
        /* 5df44c fsubrp st(5), st */
        X86C_RCSYNC();
        const double t293 = R(x[3] - x[4]);
        /* 5df44e fld st(1) */
        /* 5df450 fsubrp st(3), st */
        const double t294 = R(x[1] - x[2]);
        /* 5df452 fxch st(4) */
        /* 5df454 fcomp st(2) */
        const unsigned t295 = cmpcc(t293, t294);
        /* 5df456 fnstsw ax */
        ax_sw = swbase | t295 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df458 fstp st(1) */
        /* 5df45a test ah, 0x5 */
        /* 5df45d jnp 0x5df5a2 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[3]; const double n2_ = x[0]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5df5a2;
        }
        { const double n0_ = x[1]; const double n1_ = x[3]; const double n2_ = x[0]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5df463;
        L_5df43d: COVX(0x5df43d);
        /* 5df43d fcom st(5) */
        const unsigned t296 = cmpcc(x[0], x[5]);
        /* 5df43f fnstsw ax */
        ax_sw = swbase | t296 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df441 test ah, 0x5 */
        /* 5df444 jnp 0x5df59e */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_5df59e;
        }
        goto L_5df44a;
        L_5deef1: COVX(0x5deef1);
        /* 5deef1 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5deef4 fld dword ptr [esp + 0x3c] */
        const double t297 = (double)ldf((gp(g, esp) + 0x3c));
        /* 5deef8 fstp dword ptr [eax + 0x68] */
        X86C_RCSYNC();
        stf((gp(g, eax) + 0x68), (float)t297);
        /* 5deefb mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5def00 add eax, -0x30 */
        const uint32_t t298 = (uint32_t)(eax + 0xffffffd0u);
        eax = t298;
        /* 5def03 cmp eax, dword ptr [0x267053c] */
        const uint32_t t299 = eax;
        const uint32_t t300 = rd32(g + (uint32_t)(0x267053cu));
        /* 5def09 jb 0x5def10 */
        if (t299 < t300) {
        fl_z = (uint32_t)t299 == (uint32_t)t300; fl_s = ((int32_t)(uint32_t)(t299 - t300) < 0);
        goto L_5def10;
        }
        fl_z = (uint32_t)t299 == (uint32_t)t300; fl_s = ((int32_t)(uint32_t)(t299 - t300) < 0);
        goto L_5def0b;
        L_5df12d: COVX(0x5df12d);
        /* 5df12d test byte ptr [ebx + 0x1], 0x40 */
        const uint32_t t301 = ((uint32_t)g[(uint32_t)(ebx + 0x1u)] & 0x40u);
        /* 5df131 je 0x5df146 */
        if (t301 == 0) {
        fl_z = t301 == 0; fl_s = ((int8_t)t301 < 0);
        goto L_5df146;
        }
        fl_z = t301 == 0; fl_s = ((int8_t)t301 < 0);
        goto L_5df133;
        L_5df11d: COVX(0x5df11d);
        /* 5df11d call 0x5de010 */
        X86C_RCSYNC();
        CALL(sub_5de010, 0x5de010u, 0x5df122u, 0, 0);
        /* 5df122 mov dword ptr [esp + 0x34], eax */
        wr32((gp(g, esp) + 0x34), eax);
        /* 5df126 fild dword ptr [esp + 0x34] */
        const double t302 = (double)(int32_t)rd32((gp(g, esp) + 0x34));
        /* 5df12a fstp dword ptr [ebx + 0x24] */
        stf((gp(g, ebx) + 0x24), (float)t302);
        goto L_5df12d;
        L_5df112: COVX(0x5df112);
        /* 5df112 mov byte ptr [ebx], 0x1 */
        g[(uint32_t)(ebx)] = (u8)(0x1u);
        /* 5df115 jmp 0x5df18f */
        goto L_5df18f;
        L_5df950: COVX(0x5df950);
        /* 5df950 cmp dword ptr [esp + 0x80], 0x0 */
        const uint32_t t303 = rd32((gp(g, esp) + 0x80));
        const uint32_t t304 = 0x0u;
        /* 5df958 jne 0x5df971 */
        if (t303 != t304) {
        fl_z = (uint32_t)t303 == (uint32_t)t304; fl_s = ((int32_t)(uint32_t)(t303 - t304) < 0);
        goto L_5df971;
        }
        fl_z = (uint32_t)t303 == (uint32_t)t304; fl_s = ((int32_t)(uint32_t)(t303 - t304) < 0);
        goto L_5df95a;
        L_5df929: COVX(0x5df929);
        /* 5df929 mov edx, dword ptr [ebx + 0x2c] */
        edx = rd32((gp(g, ebx) + 0x2c));
        /* 5df92c test byte ptr [edx + 0x4], 0x1 */
        const uint32_t t305 = ((uint32_t)g[(uint32_t)(edx + 0x4u)] & 0x1u);
        /* 5df930 je 0x5df950 */
        if (t305 == 0) {
        fl_z = t305 == 0; fl_s = ((int8_t)t305 < 0);
        goto L_5df950;
        }
        fl_z = t305 == 0; fl_s = ((int8_t)t305 < 0);
        goto L_5df932;
        L_5df766: COVX(0x5df766);
        /* 5df766 fst dword ptr [esp + 0x40] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x40), (float)x[0]);
        /* 5df76a fld dword ptr [eax + 0x40] */
        const double t306 = (double)ldf((gp(g, eax) + 0x40));
        /* 5df76d lea eax, [edi + 0x30] */
        eax = (uint32_t)(edi + 0x30u);
        /* 5df770 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t306);
        /* 5df774 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)x[0]);
        /* 5df778 cmp eax, dword ptr [0x2670588] */
        const uint32_t t307 = eax;
        const uint32_t t308 = rd32(g + (uint32_t)(0x2670588u));
        /* 5df77e ja 0x5df792 */
        if (t307 > t308) {
        fl_z = (uint32_t)t307 == (uint32_t)t308; fl_s = ((int32_t)(uint32_t)(t307 - t308) < 0);
        goto L_5df792;
        }
        fl_z = (uint32_t)t307 == (uint32_t)t308; fl_s = ((int32_t)(uint32_t)(t307 - t308) < 0);
        goto L_5df780;
        L_5df5a2: COVX(0x5df5a2);
        /* 5df5a2 fstp st(0) */
        /* 5df5a4 fstp st(2) */
        /* 5df5a6 test cl, 0x1 */
        const uint32_t t309 = (((ecx >> 0) & 0xFFu) & 0x1u);
        /* 5df5a9 jne 0x5df6f4 */
        if (t309 != 0) {
        { const double n0_ = x[2]; const double n2_ = x[4]; x[0] = n0_; x[2] = n2_; }
        fl_z = t309 == 0; fl_s = ((int8_t)t309 < 0);
        goto L_5df6f4;
        }
        { const double n0_ = x[2]; const double n2_ = x[4]; x[0] = n0_; x[2] = n2_; }
        fl_z = t309 == 0; fl_s = ((int8_t)t309 < 0);
        goto L_5df5af;
        L_5df463: COVX(0x5df463);
        /* 5df463 fstp st(1) */
        /* 5df465 fstp st(3) */
        /* 5df467 test cl, 0x1 */
        const uint32_t t310 = (((ecx >> 0) & 0xFFu) & 0x1u);
        /* 5df46a jne 0x5df702 */
        if (t310 != 0) {
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t310 == 0; fl_s = ((int8_t)t310 < 0);
        goto L_5df702;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t310 == 0; fl_s = ((int8_t)t310 < 0);
        goto L_5df470;
        L_5df59e: COVX(0x5df59e);
        /* 5df59e fstp st(4) */
        /* 5df5a0 fstp st(0) */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[0]; const double n3_ = x[5]; const double n4_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5df5a2;
        L_5def10: COVX(0x5def10);
        /* 5def10 movzx ecx, word ptr [ebx + 0x6] */
        ecx = rd16z((gp(g, ebx) + 0x6));
        /* 5def14 mov eax, 0x88888889 */
        eax = 0x88888889u;
        /* 5def19 imul ecx */
        const int64_t t311 = (int64_t)(int32_t)eax * (int32_t)ecx;
        eax = (uint32_t)t311; edx = (uint32_t)((uint64_t)t311 >> 32);
        /* 5def1b add edx, ecx */
        const uint32_t t312 = (uint32_t)(edx + ecx);
        edx = t312;
        /* 5def1d sar edx, 0x5 */
        const uint32_t t313 = (uint32_t)((int32_t)edx >> 5);
        edx = t313;
        /* 5def20 mov eax, edx */
        eax = edx;
        /* 5def22 shr eax, 0x1f */
        const uint32_t t314 = (uint32_t)(eax >> 31);
        eax = t314;
        /* 5def25 add eax, edx */
        const uint32_t t315 = (uint32_t)(eax + edx);
        eax = t315;
        /* 5def27 mov ecx, 0x10da170 */
        ecx = 0x10da170u;
        /* 5def2c mov dword ptr [esp + 0xc], eax */
        wr32((gp(g, esp) + 0xc), eax);
        /* 5def30 call 0x5de060 */
        X86C_RCSYNC();
        CALL(sub_5de060, 0x5de060u, 0x5def35u, 0, 1);
        /* 5def35 fmul qword ptr [0x905528] */
        const double t316 = R(x[0] * ldd(g + (uint32_t)(0x905528u)));
        /* 5def3b call 0x8287c0 */
        { const double n0_ = t316; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x5def40u, 1, 0);
        /* 5def40 mov ecx, dword ptr [edi + 0x38] */
        ecx = rd32((gp(g, edi) + 0x38));
        /* 5def43 mov dword ptr [ecx + 0x44], eax */
        wr32((gp(g, ecx) + 0x44), eax);
        /* 5def46 mov eax, dword ptr [esp + 0xc] */
        eax = rd32((gp(g, esp) + 0xc));
        /* 5def4a mov ecx, 0x10da188 */
        ecx = 0x10da188u;
        /* 5def4f call 0x5de060 */
        CALL(sub_5de060, 0x5de060u, 0x5def54u, 0, 1);
        /* 5def54 fmul qword ptr [0x905528] */
        const double t317 = R(x[0] * ldd(g + (uint32_t)(0x905528u)));
        /* 5def5a call 0x8287c0 */
        { const double n0_ = t317; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x5def5fu, 1, 0);
        /* 5def5f mov edx, dword ptr [edi + 0x38] */
        edx = rd32((gp(g, edi) + 0x38));
        /* 5def62 mov dword ptr [edx + 0x48], eax */
        wr32((gp(g, edx) + 0x48), eax);
        /* 5def65 mov eax, dword ptr [esp + 0xc] */
        eax = rd32((gp(g, esp) + 0xc));
        /* 5def69 mov ecx, 0x10da1a0 */
        ecx = 0x10da1a0u;
        /* 5def6e call 0x5de060 */
        CALL(sub_5de060, 0x5de060u, 0x5def73u, 0, 1);
        /* 5def73 fmul qword ptr [0x905528] */
        const double t318 = R(x[0] * ldd(g + (uint32_t)(0x905528u)));
        /* 5def79 call 0x8287c0 */
        { const double n0_ = t318; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x5def7eu, 1, 0);
        /* 5def7e fld dword ptr [esp + 0x18] */
        const double t319 = (double)ldf((gp(g, esp) + 0x18));
        /* 5def82 mov ecx, dword ptr [edi + 0x38] */
        ecx = rd32((gp(g, edi) + 0x38));
        /* 5def85 mov dword ptr [ecx + 0x4c], eax */
        wr32((gp(g, ecx) + 0x4c), eax);
        /* 5def88 mov edx, dword ptr [edi + 0x38] */
        edx = rd32((gp(g, edi) + 0x38));
        /* 5def8b mov eax, esi */
        eax = esi;
        /* 5def8d fsub dword ptr [eax + 0x4] */
        const double t320 = R(t319 - (double)ldf((gp(g, eax) + 0x4)));
        /* 5def90 add eax, 0x4 */
        const uint32_t t321 = (uint32_t)(eax + 0x4u);
        eax = t321;
        /* 5def93 mov eax, esi */
        eax = esi;
        /* 5def95 add eax, 0x4 */
        const uint32_t t322 = (uint32_t)(eax + 0x4u);
        eax = t322;
        /* 5def98 fstp dword ptr [esp + 0xa4] */
        stf((gp(g, esp) + 0xa4), (float)t320);
        /* 5def9f lea ecx, [edx + 0x5c] */
        ecx = (uint32_t)(edx + 0x5cu);
        /* 5defa2 fld dword ptr [eax] */
        const double t323 = (double)ldf(gp(g, eax));
        /* 5defa4 add ecx, 0x4 */
        const uint32_t t324 = (uint32_t)(ecx + 0x4u);
        ecx = t324;
        /* 5defa7 fsub dword ptr [ecx] */
        const double t325 = R(t323 - (double)ldf(gp(g, ecx)));
        /* 5defa9 fstp dword ptr [esp + 0x98] */
        stf((gp(g, esp) + 0x98), (float)t325);
        /* 5defb0 fld dword ptr [esp + 0xa4] */
        const double t326 = (double)ldf((gp(g, esp) + 0xa4));
        /* 5defb7 fsub dword ptr [esp + 0x98] */
        const double t327 = R(t326 - (double)ldf((gp(g, esp) + 0x98)));
        /* 5defbe fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t327);
        /* 5defc2 fld dword ptr [0x8af004] */
        const double t328 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5defc8 fld dword ptr [esp + 0x34] */
        const double t329 = (double)ldf((gp(g, esp) + 0x34));
        /* 5defcc fcom st(1) */
        const unsigned t330 = cmpcc(t329, t328);
        /* 5defce fnstsw ax */
        ax_sw = swbase | t330 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5defd0 test ah, 0x5 */
        /* 5defd3 jp 0x5defe3 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t329; const double n1_ = t328; x[0] = n0_; x[1] = n1_; }
        goto L_5defe3;
        }
        { const double n0_ = t329; const double n1_ = t328; x[0] = n0_; x[1] = n1_; }
        goto L_5defd5;
        L_5def0b: COVX(0x5def0b);
        /* 5def0b mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_5def10;
        L_5df146: COVX(0x5df146);
        /* 5df146 test byte ptr [ebx + 0x1], 0x4 */
        const uint32_t t331 = ((uint32_t)g[(uint32_t)(ebx + 0x1u)] & 0x4u);
        /* 5df14a je 0x5df170 */
        if (t331 == 0) {
        fl_z = t331 == 0; fl_s = ((int8_t)t331 < 0);
        goto L_5df170;
        }
        fl_z = t331 == 0; fl_s = ((int8_t)t331 < 0);
        goto L_5df14c;
        L_5df133: COVX(0x5df133);
        /* 5df133 call 0x5de010 */
        X86C_RCSYNC();
        CALL(sub_5de010, 0x5de010u, 0x5df138u, 0, 0);
        /* 5df138 add eax, 0x6 */
        const uint32_t t332 = (uint32_t)(eax + 0x6u);
        eax = t332;
        /* 5df13b mov dword ptr [esp + 0x34], eax */
        wr32((gp(g, esp) + 0x34), eax);
        /* 5df13f fild dword ptr [esp + 0x34] */
        const double t333 = (double)(int32_t)rd32((gp(g, esp) + 0x34));
        /* 5df143 fstp dword ptr [ebx + 0x24] */
        stf((gp(g, ebx) + 0x24), (float)t333);
        fl_z = t332 == 0; fl_s = ((int32_t)t332 < 0);
        goto L_5df146;
        L_5df971: COVX(0x5df971);
        /* 5df971 mov dword ptr [esp + 0x3c], 0xffffffff */
        wr32((gp(g, esp) + 0x3c), 0xffffffffu);
        /* 5df979 mov dword ptr [esp + 0x38], 0x2 */
        wr32((gp(g, esp) + 0x38), 0x2u);
        /* 5df981 call 0x7a89d8 */
        X86C_RCSYNC();
        CALL(sub_7a89d8, 0x7a89d8u, 0x5df986u, 0, 0);
        /* 5df986 mov dword ptr [esp + 0xc], eax */
        wr32((gp(g, esp) + 0xc), eax);
        /* 5df98a fild dword ptr [esp + 0xc] */
        const double t334 = (double)(int32_t)rd32((gp(g, esp) + 0xc));
        /* 5df98e fmul qword ptr [0x904e90] */
        const double t335 = R(t334 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5df994 fcomp qword ptr [0x904e98] */
        const unsigned t336 = cmpcc(t335, ldd(g + (uint32_t)(0x904e98u)));
        /* 5df99a fnstsw ax */
        ax_sw = swbase | t336 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df99c test ah, 0x5 */
        /* 5df99f jp 0x5dfc6f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_5dfc6f;
        }
        goto L_5df9a5;
        L_5df95a: COVX(0x5df95a);
        /* 5df95a mov esi, dword ptr [esp + 0x58] */
        esi = rd32((gp(g, esp) + 0x58));
        /* 5df95e jmp 0x5e0322 */
        goto L_5e0322;
        L_5df932: COVX(0x5df932);
        /* 5df932 cmp dword ptr [esp + 0x20], 0x0 */
        const uint32_t t337 = rd32((gp(g, esp) + 0x20));
        const uint32_t t338 = 0x0u;
        /* 5df937 jne 0x5df963 */
        if (t337 != t338) {
        fl_z = (uint32_t)t337 == (uint32_t)t338; fl_s = ((int32_t)(uint32_t)(t337 - t338) < 0);
        goto L_5df963;
        }
        fl_z = (uint32_t)t337 == (uint32_t)t338; fl_s = ((int32_t)(uint32_t)(t337 - t338) < 0);
        goto L_5df939;
        L_5df792: COVX(0x5df792);
        /* 5df792 mov esi, dword ptr [esp + 0x3c] */
        esi = rd32((gp(g, esp) + 0x3c));
        /* 5df796 test esi, esi */
        const uint32_t t339 = (esi & esi);
        /* 5df798 jne 0x5df79c */
        if (t339 != 0) {
        fl_z = t339 == 0; fl_s = ((int32_t)t339 < 0);
        goto L_5df79c;
        }
        fl_z = t339 == 0; fl_s = ((int32_t)t339 < 0);
        goto L_5df79a;
        L_5df780: COVX(0x5df780);
        /* 5df780 mov esi, edi */
        esi = edi;
        /* 5df782 mov ecx, 0xc */
        ecx = 0xcu;
        /* 5df787 mov edi, eax */
        edi = eax;
        /* 5df789 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5df78b mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 5df790 mov edi, eax */
        edi = eax;
        goto L_5df792;
        L_5df6f4: COVX(0x5df6f4);
        /* 5df6f4 fstp st(1) */
        /* 5df6f6 mov dword ptr [esp + 0x20], 0x1 */
        wr32((gp(g, esp) + 0x20), 0x1u);
        /* 5df6fe fstp st(1) */
        /* 5df700 jmp 0x5df722 */
        goto L_5df722;
        L_5df5af: COVX(0x5df5af);
        /* 5df5af fcomp st(2) */
        const unsigned t340 = cmpcc(x[0], x[2]);
        /* 5df5b1 fnstsw ax */
        ax_sw = swbase | t340 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df5b3 fstp st(1) */
        /* 5df5b5 test ah, 0x5 */
        /* 5df5b8 jnp 0x5df5bc */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_5df5bc;
        }
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_5df5ba;
        L_5df702: COVX(0x5df702);
        /* 5df702 fstp st(2) */
        /* 5df704 mov dword ptr [esp + 0x20], 0x1 */
        wr32((gp(g, esp) + 0x20), 0x1u);
        /* 5df70c fstp st(0) */
        /* 5df70e jmp 0x5df722 */
        goto L_5df722;
        L_5df470: COVX(0x5df470);
        /* 5df470 fcompp  */
        const unsigned t341 = cmpcc(x[0], x[1]);
        /* 5df472 fnstsw ax */
        ax_sw = swbase | t341 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df474 test ah, 0x5 */
        /* 5df477 jnp 0x5df47b */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_5df47b;
        }
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_5df479;
        L_5defe3: COVX(0x5defe3);
        /* 5defe3 fstp st(0) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_5defe5;
        L_5defd5: COVX(0x5defd5);
        /* 5defd5 cmp byte ptr [ebx + 0x3], 0x2 */
        const uint32_t t342 = (uint32_t)g[(uint32_t)(ebx + 0x3u)];
        const uint32_t t343 = 0x2u;
        /* 5defd9 jbe 0x5defe3 */
        if ((uint8_t)t342 <= (uint8_t)t343) {
        fl_z = (uint8_t)t342 == (uint8_t)t343; fl_s = ((int8_t)(uint8_t)(t342 - t343) < 0);
        goto L_5defe3;
        }
        fl_z = (uint8_t)t342 == (uint8_t)t343; fl_s = ((int8_t)(uint8_t)(t342 - t343) < 0);
        goto L_5defdb;
        L_5df170: COVX(0x5df170);
        /* 5df170 mov edx, dword ptr [edi + 0x38] */
        edx = rd32((gp(g, edi) + 0x38));
        /* 5df173 fld dword ptr [0x109e000] */
        const double t344 = (double)ldf(g + (uint32_t)(0x109e000u));
        /* 5df179 mov dword ptr [edx + 0xc], 0x0 */
        wr32((gp(g, edx) + 0xc), 0x0u);
        /* 5df180 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5df183 push edi */
        const uint32_t t345 = edi;
        esp -= 4; wr32(gp(g, esp), t345);
        /* 5df184 fstp dword ptr [eax + 0x10] */
        X86C_RCSYNC();
        stf((gp(g, eax) + 0x10), (float)t344);
        /* 5df187 call 0x5de240 */
        CALL(sub_5de240, 0x5de240u, 0x5df18cu, 0, 0);
        /* 5df18c add esp, 0x4 */
        const uint32_t t346 = (uint32_t)(esp + 0x4u);
        esp = t346;
        fl_z = t346 == 0; fl_s = ((int32_t)t346 < 0);
        goto L_5df18f;
        L_5df14c: COVX(0x5df14c);
        /* 5df14c fld dword ptr [ebx + 0x24] */
        const double t347 = (double)ldf((gp(g, ebx) + 0x24));
        /* 5df14f fadd qword ptr [0x905030] */
        X86C_RCSYNC();
        const double t348 = R(t347 + ldd(g + (uint32_t)(0x905030u)));
        /* 5df155 call 0x8287c0 */
        { const double n0_ = t348; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x5df15au, 1, 0);
        /* 5df15a cmp eax, 0x2 */
        const uint32_t t349 = eax;
        const uint32_t t350 = 0x2u;
        /* 5df15d je 0x5df170 */
        if (t349 == t350) {
        fl_z = (uint32_t)t349 == (uint32_t)t350; fl_s = ((int32_t)(uint32_t)(t349 - t350) < 0);
        goto L_5df170;
        }
        fl_z = (uint32_t)t349 == (uint32_t)t350; fl_s = ((int32_t)(uint32_t)(t349 - t350) < 0);
        goto L_5df15f;
        L_5dfc6f: COVX(0x5dfc6f);
        /* 5dfc6f mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5dfc75 jmp 0x5dfcb1 */
        goto L_5dfcb1;
        L_5df9a5: COVX(0x5df9a5);
        /* 5df9a5 xor esi, esi */
        esi = 0u;
        /* 5df9a7 xor eax, eax */
        eax = 0u;
        /* 5df9a9 lea esp, [esp] */
        esp = (uint32_t)(esp);
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_5df9b0;
        L_5df963: COVX(0x5df963);
        /* 5df963 cmp dword ptr [esp + 0x80], 0x0 */
        const uint32_t t351 = rd32((gp(g, esp) + 0x80));
        const uint32_t t352 = 0x0u;
        /* 5df96b je 0x5dfc77 */
        if (t351 == t352) {
        fl_z = (uint32_t)t351 == (uint32_t)t352; fl_s = ((int32_t)(uint32_t)(t351 - t352) < 0);
        goto L_5dfc77;
        }
        fl_z = (uint32_t)t351 == (uint32_t)t352; fl_s = ((int32_t)(uint32_t)(t351 - t352) < 0);
        goto L_5df971;
        L_5df939: COVX(0x5df939);
        /* 5df939 mov eax, dword ptr [esp + 0x58] */
        eax = rd32((gp(g, esp) + 0x58));
        /* 5df93d push eax */
        const uint32_t t353 = eax;
        esp -= 4; wr32(gp(g, esp), t353);
        /* 5df93e call 0x486520 */
        X86C_RCSYNC();
        CALL(sub_486520, 0x486520u, 0x5df943u, 0, 0);
        /* 5df943 add esp, 0x4 */
        const uint32_t t354 = (uint32_t)(esp + 0x4u);
        esp = t354;
        /* 5df946 test eax, eax */
        const uint32_t t355 = (eax & eax);
        /* 5df948 je 0x5df963 */
        if (t355 == 0) {
        fl_z = t355 == 0; fl_s = ((int32_t)t355 < 0);
        goto L_5df963;
        }
        fl_z = t355 == 0; fl_s = ((int32_t)t355 < 0);
        goto L_5df94a;
        L_5df79c: COVX(0x5df79c);
        /* 5df79c mov ecx, 0xc */
        ecx = 0xcu;
        /* 5df7a1 lea edx, [esp + 0x40] */
        edx = (uint32_t)(esp + 0x40u);
        /* 5df7a5 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5df7a7 mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df7ad mov eax, edx */
        eax = edx;
        /* 5df7af call 0x4273b0 */
        X86C_RCSYNC();
        CALL(sub_4273b0, 0x4273b0u, 0x5df7b4u, 0, 0);
        /* 5df7b4 mov eax, dword ptr [esp + 0x3c] */
        eax = rd32((gp(g, esp) + 0x3c));
        /* 5df7b8 add eax, 0x30 */
        const uint32_t t356 = (uint32_t)(eax + 0x30u);
        eax = t356;
        /* 5df7bb jne 0x5df7bf */
        if (t356 != 0) {
        fl_z = t356 == 0; fl_s = ((int32_t)t356 < 0);
        goto L_5df7bf;
        }
        fl_z = t356 == 0; fl_s = ((int32_t)t356 < 0);
        goto L_5df7bd;
        L_5df79a: COVX(0x5df79a);
        /* 5df79a mov esi, edi */
        esi = edi;
        goto L_5df79c;
        L_5df5bc: COVX(0x5df5bc);
        /* 5df5bc fstp dword ptr [esp + 0x14] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 5df5c0 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x5df5c5u, 0, 0);
        /* 5df5c5 mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df5cb push edi */
        const uint32_t t357 = edi;
        esp -= 4; wr32(gp(g, esp), t357);
        /* 5df5cc mov ecx, edi */
        ecx = edi;
        /* 5df5ce call 0x427040 */
        CALL(sub_427040, 0x427040u, 0x5df5d3u, 0, 0);
        /* 5df5d3 add esp, 0x4 */
        const uint32_t t358 = (uint32_t)(esp + 0x4u);
        esp = t358;
        /* 5df5d6 push 0x0 */
        const uint32_t t359 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t359);
        /* 5df5d8 lea edx, [esp + 0x44] */
        edx = (uint32_t)(esp + 0x44u);
        /* 5df5dc lea ecx, [esp + 0x18] */
        ecx = (uint32_t)(esp + 0x18u);
        /* 5df5e0 mov eax, edi */
        eax = edi;
        /* 5df5e2 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x5df5e7u, 0, 0);
        /* 5df5e7 add esp, 0x4 */
        const uint32_t t360 = (uint32_t)(esp + 0x4u);
        esp = t360;
        /* 5df5ea call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x5df5efu, 0, 0);
        /* 5df5ef fld dword ptr [esp + 0x40] */
        const double t361 = (double)ldf((gp(g, esp) + 0x40));
        /* 5df5f3 mov ecx, dword ptr [esi + 0x1dea6c0] */
        ecx = rd32((gp(g, esi) + 0x1dea6c0));
        /* 5df5f9 mov edx, dword ptr [ecx + 0x2c] */
        edx = rd32((gp(g, ecx) + 0x2c));
        /* 5df5fc mov eax, dword ptr [edx + 0xc] */
        eax = rd32((gp(g, edx) + 0xc));
        /* 5df5ff fsub dword ptr [eax + 0x8] */
        const double t362 = R(t361 - (double)ldf((gp(g, eax) + 0x8)));
        /* 5df602 add eax, 0x8 */
        const uint32_t t363 = (uint32_t)(eax + 0x8u);
        eax = t363;
        /* 5df605 add eax, 0x4 */
        const uint32_t t364 = (uint32_t)(eax + 0x4u);
        eax = t364;
        /* 5df608 add ecx, 0x14 */
        const uint32_t t365 = (uint32_t)(ecx + 0x14u);
        ecx = t365;
        /* 5df60b fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t362);
        /* 5df60f fld dword ptr [esp + 0x44] */
        const double t366 = (double)ldf((gp(g, esp) + 0x44));
        /* 5df613 fsub dword ptr [eax] */
        const double t367 = R(t366 - (double)ldf(gp(g, eax)));
        /* 5df615 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t367);
        /* 5df619 fld dword ptr [esp + 0x48] */
        const double t368 = (double)ldf((gp(g, esp) + 0x48));
        /* 5df61d fsub dword ptr [eax + 0x4] */
        const double t369 = R(t368 - (double)ldf((gp(g, eax) + 0x4)));
        /* 5df620 mov eax, dword ptr [esi + 0x1dea6e0] */
        eax = rd32((gp(g, esi) + 0x1dea6e0));
        /* 5df626 mov eax, dword ptr [eax + 0x38] */
        eax = rd32((gp(g, eax) + 0x38));
        /* 5df629 add eax, 0x4 */
        const uint32_t t370 = (uint32_t)(eax + 0x4u);
        eax = t370;
        /* 5df62c fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t369);
        /* 5df630 fld dword ptr [esp + 0x40] */
        const double t371 = (double)ldf((gp(g, esp) + 0x40));
        /* 5df634 fsub dword ptr [eax - 0x4] */
        const double t372 = R(t371 - (double)ldf((gp(g, eax) - 0x4)));
        /* 5df637 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t372);
        /* 5df63b fld dword ptr [esp + 0x44] */
        const double t373 = (double)ldf((gp(g, esp) + 0x44));
        /* 5df63f fsub dword ptr [eax] */
        const double t374 = R(t373 - (double)ldf(gp(g, eax)));
        /* 5df641 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t374);
        /* 5df645 fld dword ptr [esp + 0x48] */
        const double t375 = (double)ldf((gp(g, esp) + 0x48));
        /* 5df649 fsub dword ptr [eax + 0x4] */
        const double t376 = R(t375 - (double)ldf((gp(g, eax) + 0x4)));
        /* 5df64c mov eax, ecx */
        eax = ecx;
        /* 5df64e add eax, 0x4 */
        const uint32_t t377 = (uint32_t)(eax + 0x4u);
        eax = t377;
        /* 5df651 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t376);
        /* 5df655 fld dword ptr [esp + 0x40] */
        const double t378 = (double)ldf((gp(g, esp) + 0x40));
        /* 5df659 fadd dword ptr [eax - 0x4] */
        const double t379 = R(t378 + (double)ldf((gp(g, eax) - 0x4)));
        /* 5df65c fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t379);
        /* 5df660 fld dword ptr [esp + 0x44] */
        const double t380 = (double)ldf((gp(g, esp) + 0x44));
        /* 5df664 fadd dword ptr [eax] */
        const double t381 = R(t380 + (double)ldf(gp(g, eax)));
        /* 5df666 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t381);
        /* 5df66a fld dword ptr [eax + 0x4] */
        const double t382 = (double)ldf((gp(g, eax) + 0x4));
        /* 5df66d mov eax, ecx */
        eax = ecx;
        /* 5df66f fadd dword ptr [esp + 0x48] */
        const double t383 = R(t382 + (double)ldf((gp(g, esp) + 0x48)));
        /* 5df673 add eax, 0x4 */
        const uint32_t t384 = (uint32_t)(eax + 0x4u);
        eax = t384;
        /* 5df676 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t383);
        /* 5df67a fld dword ptr [esp + 0x40] */
        const double t385 = (double)ldf((gp(g, esp) + 0x40));
        /* 5df67e fsub dword ptr [eax - 0x4] */
        const double t386 = R(t385 - (double)ldf((gp(g, eax) - 0x4)));
        /* 5df681 fstp dword ptr [esp + 0x88] */
        stf((gp(g, esp) + 0x88), (float)t386);
        /* 5df688 fld dword ptr [esp + 0x44] */
        const double t387 = (double)ldf((gp(g, esp) + 0x44));
        /* 5df68c fsub dword ptr [eax] */
        const double t388 = R(t387 - (double)ldf(gp(g, eax)));
        /* 5df68e fstp dword ptr [esp + 0x8c] */
        stf((gp(g, esp) + 0x8c), (float)t388);
        /* 5df695 fld dword ptr [esp + 0x48] */
        const double t389 = (double)ldf((gp(g, esp) + 0x48));
        /* 5df699 fsub dword ptr [eax + 0x4] */
        const double t390 = R(t389 - (double)ldf((gp(g, eax) + 0x4)));
        /* 5df69c fstp dword ptr [esp + 0x90] */
        stf((gp(g, esp) + 0x90), (float)t390);
        /* 5df6a3 fld dword ptr [0x8af004] */
        const double t391 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5df6a9 fcom dword ptr [esp + 0x8c] */
        const unsigned t392 = cmpcc(t391, (double)ldf((gp(g, esp) + 0x8c)));
        /* 5df6b0 fnstsw ax */
        ax_sw = swbase | t392 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df6b2 test ah, 0x41 */
        /* 5df6b5 jne 0x5df6be */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t391; x[0] = n0_; }
        goto L_5df6be;
        }
        { const double n0_ = t391; x[0] = n0_; }
        goto L_5df6b7;
        L_5df5ba: COVX(0x5df5ba);
        /* 5df5ba fchs  */
        const double t393 = -x[0];
        { const double n0_ = t393; x[0] = n0_; }
        goto L_5df5bc;
        L_5df47b: COVX(0x5df47b);
        /* 5df47b fstp dword ptr [esp + 0x1c] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 5df47f call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x5df484u, 0, 0);
        /* 5df484 mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df48a push edi */
        const uint32_t t394 = edi;
        esp -= 4; wr32(gp(g, esp), t394);
        /* 5df48b mov ecx, edi */
        ecx = edi;
        /* 5df48d call 0x427040 */
        CALL(sub_427040, 0x427040u, 0x5df492u, 0, 0);
        /* 5df492 add esp, 0x4 */
        const uint32_t t395 = (uint32_t)(esp + 0x4u);
        esp = t395;
        /* 5df495 push 0x0 */
        const uint32_t t396 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t396);
        /* 5df497 lea edx, [esp + 0x74] */
        edx = (uint32_t)(esp + 0x74u);
        /* 5df49b lea ecx, [esp + 0x18] */
        ecx = (uint32_t)(esp + 0x18u);
        /* 5df49f mov eax, edi */
        eax = edi;
        /* 5df4a1 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x5df4a6u, 0, 0);
        /* 5df4a6 add esp, 0x4 */
        const uint32_t t397 = (uint32_t)(esp + 0x4u);
        esp = t397;
        /* 5df4a9 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x5df4aeu, 0, 0);
        /* 5df4ae fld dword ptr [esp + 0x70] */
        const double t398 = (double)ldf((gp(g, esp) + 0x70));
        /* 5df4b2 mov ecx, dword ptr [esi + 0x1dea6c0] */
        ecx = rd32((gp(g, esi) + 0x1dea6c0));
        /* 5df4b8 mov edx, dword ptr [ecx + 0x2c] */
        edx = rd32((gp(g, ecx) + 0x2c));
        /* 5df4bb mov eax, dword ptr [edx + 0xc] */
        eax = rd32((gp(g, edx) + 0xc));
        /* 5df4be fsub dword ptr [eax + 0x8] */
        const double t399 = R(t398 - (double)ldf((gp(g, eax) + 0x8)));
        /* 5df4c1 add eax, 0x8 */
        const uint32_t t400 = (uint32_t)(eax + 0x8u);
        eax = t400;
        /* 5df4c4 add eax, 0x4 */
        const uint32_t t401 = (uint32_t)(eax + 0x4u);
        eax = t401;
        /* 5df4c7 add ecx, 0x14 */
        const uint32_t t402 = (uint32_t)(ecx + 0x14u);
        ecx = t402;
        /* 5df4ca fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t399);
        /* 5df4ce fld dword ptr [esp + 0x74] */
        const double t403 = (double)ldf((gp(g, esp) + 0x74));
        /* 5df4d2 fsub dword ptr [eax] */
        const double t404 = R(t403 - (double)ldf(gp(g, eax)));
        /* 5df4d4 fstp dword ptr [esp + 0x74] */
        stf((gp(g, esp) + 0x74), (float)t404);
        /* 5df4d8 fld dword ptr [esp + 0x78] */
        const double t405 = (double)ldf((gp(g, esp) + 0x78));
        /* 5df4dc fsub dword ptr [eax + 0x4] */
        const double t406 = R(t405 - (double)ldf((gp(g, eax) + 0x4)));
        /* 5df4df mov eax, dword ptr [esi + 0x1dea6e0] */
        eax = rd32((gp(g, esi) + 0x1dea6e0));
        /* 5df4e5 mov eax, dword ptr [eax + 0x38] */
        eax = rd32((gp(g, eax) + 0x38));
        /* 5df4e8 add eax, 0x4 */
        const uint32_t t407 = (uint32_t)(eax + 0x4u);
        eax = t407;
        /* 5df4eb fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t406);
        /* 5df4ef fld dword ptr [esp + 0x70] */
        const double t408 = (double)ldf((gp(g, esp) + 0x70));
        /* 5df4f3 fsub dword ptr [eax - 0x4] */
        const double t409 = R(t408 - (double)ldf((gp(g, eax) - 0x4)));
        /* 5df4f6 fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t409);
        /* 5df4fa fld dword ptr [esp + 0x74] */
        const double t410 = (double)ldf((gp(g, esp) + 0x74));
        /* 5df4fe fsub dword ptr [eax] */
        const double t411 = R(t410 - (double)ldf(gp(g, eax)));
        /* 5df500 fstp dword ptr [esp + 0x74] */
        stf((gp(g, esp) + 0x74), (float)t411);
        /* 5df504 fld dword ptr [esp + 0x78] */
        const double t412 = (double)ldf((gp(g, esp) + 0x78));
        /* 5df508 fsub dword ptr [eax + 0x4] */
        const double t413 = R(t412 - (double)ldf((gp(g, eax) + 0x4)));
        /* 5df50b mov eax, ecx */
        eax = ecx;
        /* 5df50d add eax, 0x4 */
        const uint32_t t414 = (uint32_t)(eax + 0x4u);
        eax = t414;
        /* 5df510 fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t413);
        /* 5df514 fld dword ptr [eax - 0x4] */
        const double t415 = (double)ldf((gp(g, eax) - 0x4));
        /* 5df517 fadd dword ptr [esp + 0x70] */
        const double t416 = R(t415 + (double)ldf((gp(g, esp) + 0x70)));
        /* 5df51b fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t416);
        /* 5df51f fld dword ptr [eax] */
        const double t417 = (double)ldf(gp(g, eax));
        /* 5df521 fadd dword ptr [esp + 0x74] */
        const double t418 = R(t417 + (double)ldf((gp(g, esp) + 0x74)));
        /* 5df525 fstp dword ptr [esp + 0x74] */
        stf((gp(g, esp) + 0x74), (float)t418);
        /* 5df529 fld dword ptr [eax + 0x4] */
        const double t419 = (double)ldf((gp(g, eax) + 0x4));
        /* 5df52c mov eax, ecx */
        eax = ecx;
        /* 5df52e fadd dword ptr [esp + 0x78] */
        const double t420 = R(t419 + (double)ldf((gp(g, esp) + 0x78)));
        /* 5df532 add eax, 0x4 */
        const uint32_t t421 = (uint32_t)(eax + 0x4u);
        eax = t421;
        /* 5df535 fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t420);
        /* 5df539 fld dword ptr [esp + 0x70] */
        const double t422 = (double)ldf((gp(g, esp) + 0x70));
        /* 5df53d fsub dword ptr [eax - 0x4] */
        const double t423 = R(t422 - (double)ldf((gp(g, eax) - 0x4)));
        /* 5df540 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t423);
        /* 5df544 fld dword ptr [esp + 0x74] */
        const double t424 = (double)ldf((gp(g, esp) + 0x74));
        /* 5df548 fsub dword ptr [eax] */
        const double t425 = R(t424 - (double)ldf(gp(g, eax)));
        /* 5df54a fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t425);
        /* 5df54e fld dword ptr [esp + 0x78] */
        const double t426 = (double)ldf((gp(g, esp) + 0x78));
        /* 5df552 fsub dword ptr [eax + 0x4] */
        const double t427 = R(t426 - (double)ldf((gp(g, eax) + 0x4)));
        /* 5df555 fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t427);
        /* 5df559 fld dword ptr [0x8af004] */
        const double t428 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5df55f fcom dword ptr [esp + 0x60] */
        const unsigned t429 = cmpcc(t428, (double)ldf((gp(g, esp) + 0x60)));
        /* 5df563 fnstsw ax */
        ax_sw = swbase | t429 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df565 test ah, 0x41 */
        /* 5df568 jne 0x5df56e */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t428; x[0] = n0_; }
        goto L_5df56e;
        }
        { const double n0_ = t428; x[0] = n0_; }
        goto L_5df56a;
        L_5df479: COVX(0x5df479);
        /* 5df479 fchs  */
        const double t430 = -x[0];
        { const double n0_ = t430; x[0] = n0_; }
        goto L_5df47b;
        L_5defe5: COVX(0x5defe5);
        /* 5defe5 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5defe8 fld dword ptr [eax + 0x4] */
        const double t431 = (double)ldf((gp(g, eax) + 0x4));
        /* 5defeb fsub qword ptr [0x9074d0] */
        X86C_RCSYNC();
        const double t432 = R(t431 - ldd(g + (uint32_t)(0x9074d0u)));
        /* 5deff1 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t432);
        /* 5deff4 mov ecx, dword ptr [edi + 0x38] */
        ecx = rd32((gp(g, edi) + 0x38));
        /* 5deff7 fcom dword ptr [ecx + 0x54] */
        const unsigned t433 = cmpcc(x[0], (double)ldf((gp(g, ecx) + 0x54)));
        /* 5deffa fnstsw ax */
        ax_sw = swbase | t433 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5deffc test ah, 0x41 */
        /* 5defff jne 0x5df012 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_5df012;
        }
        goto L_5df001;
        L_5defdb: COVX(0x5defdb);
        /* 5defdb fsubr dword ptr [edx + 0x4] */
        X86C_RCSYNC();
        const double t434 = R((double)ldf((gp(g, edx) + 0x4)) - x[0]);
        /* 5defde fstp dword ptr [edx + 0x4] */
        stf((gp(g, edx) + 0x4), (float)t434);
        /* 5defe1 jmp 0x5defe5 */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_5defe5;
        L_5df15f: COVX(0x5df15f);
        /* 5df15f cmp eax, 0x3 */
        const uint32_t t435 = eax;
        const uint32_t t436 = 0x3u;
        /* 5df162 je 0x5df170 */
        if (t435 == t436) {
        fl_z = (uint32_t)t435 == (uint32_t)t436; fl_s = ((int32_t)(uint32_t)(t435 - t436) < 0);
        goto L_5df170;
        }
        fl_z = (uint32_t)t435 == (uint32_t)t436; fl_s = ((int32_t)(uint32_t)(t435 - t436) < 0);
        goto L_5df164;
        L_5dfcb1: COVX(0x5dfcb1);
        /* 5dfcb1 mov esi, dword ptr [esp + 0x34] */
        esi = rd32((gp(g, esp) + 0x34));
        /* 5dfcb5 movsx ecx, word ptr [esi] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z(gp(g, esi));
        /* 5dfcb8 mov dword ptr [esp + 0x10], ecx */
        wr32((gp(g, esp) + 0x10), ecx);
        /* 5dfcbc fild dword ptr [esp + 0x10] */
        const double t437 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5dfcc0 fmul qword ptr [0x904e98] */
        X86C_RCSYNC();
        const double t438 = R(t437 * ldd(g + (uint32_t)(0x904e98u)));
        /* 5dfcc6 call 0x8287c0 */
        { const double n0_ = t438; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x5dfccbu, 1, 0);
        /* 5dfccb movsx edx, ax */
        edx = (uint32_t)(int32_t)(int16_t)(eax & 0xFFFFu);
        /* 5dfcce lea eax, [edi + 0x30] */
        eax = (uint32_t)(edi + 0x30u);
        /* 5dfcd1 mov dword ptr [esp + 0xc], edx */
        wr32((gp(g, esp) + 0xc), edx);
        /* 5dfcd5 cmp eax, dword ptr [0x2670588] */
        const uint32_t t439 = eax;
        const uint32_t t440 = rd32(g + (uint32_t)(0x2670588u));
        /* 5dfcdb ja 0x5dfcf3 */
        if (t439 > t440) {
        fl_z = (uint32_t)t439 == (uint32_t)t440; fl_s = ((int32_t)(uint32_t)(t439 - t440) < 0);
        goto L_5dfcf3;
        }
        fl_z = (uint32_t)t439 == (uint32_t)t440; fl_s = ((int32_t)(uint32_t)(t439 - t440) < 0);
        goto L_5dfcdd;
        L_5df9b0: COVX(0x5df9b0);
        /* 5df9b0 add esi, dword ptr [eax + 0x10a7eb0] */
        const uint32_t t441 = (uint32_t)(esi + rd32((gp(g, eax) + 0x10a7eb0)));
        esi = t441;
        /* 5df9b6 add eax, 0x8 */
        const uint32_t t442 = (uint32_t)(eax + 0x8u);
        eax = t442;
        /* 5df9b9 cmp eax, 0x18 */
        const uint32_t t443 = eax;
        const uint32_t t444 = 0x18u;
        /* 5df9bc jb 0x5df9b0 */
        if (t443 < t444) {
        fl_z = (uint32_t)t443 == (uint32_t)t444; fl_s = ((int32_t)(uint32_t)(t443 - t444) < 0);
        goto L_5df9b0;
        }
        fl_z = (uint32_t)t443 == (uint32_t)t444; fl_s = ((int32_t)(uint32_t)(t443 - t444) < 0);
        goto L_5df9be;
        L_5dfc77: COVX(0x5dfc77);
        /* 5dfc77 mov ebx, dword ptr [esp + 0x58] */
        ebx = rd32((gp(g, esp) + 0x58));
        /* 5dfc7b lea edx, [esp + 0x38] */
        edx = (uint32_t)(esp + 0x38u);
        /* 5dfc7f push edx */
        const uint32_t t445 = edx;
        esp -= 4; wr32(gp(g, esp), t445);
        /* 5dfc80 call 0x5ddf00 */
        X86C_RCSYNC();
        CALL(sub_5ddf00, 0x5ddf00u, 0x5dfc85u, 0, 0);
        /* 5dfc85 add esp, 0x4 */
        const uint32_t t446 = (uint32_t)(esp + 0x4u);
        esp = t446;
        /* 5dfc88 cmp dword ptr [esp + 0x38], 0x0 */
        const uint32_t t447 = rd32((gp(g, esp) + 0x38));
        const uint32_t t448 = 0x0u;
        /* 5dfc8d mov dword ptr [esp + 0x3c], eax */
        wr32((gp(g, esp) + 0x3c), eax);
        /* 5dfc91 jge 0x5dfcad */
        if ((int32_t)t447 >= (int32_t)t448) {
        fl_z = (uint32_t)t447 == (uint32_t)t448; fl_s = ((int32_t)(uint32_t)(t447 - t448) < 0);
        goto L_5dfcad;
        }
        fl_z = (uint32_t)t447 == (uint32_t)t448; fl_s = ((int32_t)(uint32_t)(t447 - t448) < 0);
        goto L_5dfc93;
        L_5df94a: COVX(0x5df94a);
        /* 5df94a cmp dword ptr [eax + 0x4], 0x0 */
        const uint32_t t449 = rd32((gp(g, eax) + 0x4));
        const uint32_t t450 = 0x0u;
        /* 5df94e je 0x5df963 */
        if (t449 == t450) {
        fl_z = (uint32_t)t449 == (uint32_t)t450; fl_s = ((int32_t)(uint32_t)(t449 - t450) < 0);
        goto L_5df963;
        }
        fl_z = (uint32_t)t449 == (uint32_t)t450; fl_s = ((int32_t)(uint32_t)(t449 - t450) < 0);
        goto L_5df950;
        L_5df7bf: COVX(0x5df7bf);
        /* 5df7bf mov esi, eax */
        esi = eax;
        /* 5df7c1 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df7c6 mov ecx, 0xc */
        ecx = 0xcu;
        /* 5df7cb mov edi, eax */
        edi = eax;
        /* 5df7cd rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5df7cf mov ecx, dword ptr [esp + 0x6c] */
        ecx = rd32((gp(g, esp) + 0x6c));
        /* 5df7d3 push 0x0 */
        const uint32_t t451 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t451);
        /* 5df7d5 lea edx, [esp + 0x60] */
        edx = (uint32_t)(esp + 0x60u);
        /* 5df7d9 call 0x426cc0 */
        X86C_RCSYNC();
        CALL(sub_426cc0, 0x426cc0u, 0x5df7deu, 0, 0);
        /* 5df7de add esp, 0x4 */
        const uint32_t t452 = (uint32_t)(esp + 0x4u);
        esp = t452;
        /* 5df7e1 fld dword ptr [esp + 0x5c] */
        const double t453 = (double)ldf((gp(g, esp) + 0x5c));
        /* 5df7e5 fabs  */
        const double t454 = __builtin_fabs(t453);
        /* 5df7e7 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t454);
        /* 5df7eb fld dword ptr [esp + 0xc] */
        const double t455 = (double)ldf((gp(g, esp) + 0xc));
        /* 5df7ef fld dword ptr [0x10d9520] */
        const double t456 = (double)ldf(g + (uint32_t)(0x10d9520u));
        /* 5df7f5 fcompp  */
        const unsigned t457 = cmpcc(t456, t455);
        /* 5df7f7 fnstsw ax */
        ax_sw = swbase | t457 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df7f9 test ah, 0x41 */
        /* 5df7fc jne 0x5df889 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_5df889;
        }
        goto L_5df802;
        L_5df7bd: COVX(0x5df7bd);
        /* 5df7bd mov eax, ecx */
        eax = ecx;
        goto L_5df7bf;
        L_5df6be: COVX(0x5df6be);
        /* 5df6be mov eax, dword ptr [esi + 0x1de9600] */
        eax = rd32((gp(g, esi) + 0x1de9600));
        /* 5df6c4 mov ecx, dword ptr [esp + 0x88] */
        ecx = rd32((gp(g, esp) + 0x88));
        /* 5df6cb mov edx, dword ptr [esp + 0x8c] */
        edx = rd32((gp(g, esp) + 0x8c));
        /* 5df6d2 mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df6d8 add eax, 0x4c */
        const uint32_t t458 = (uint32_t)(eax + 0x4cu);
        eax = t458;
        /* 5df6db mov dword ptr [eax], ecx */
        wr32(gp(g, eax), ecx);
        /* 5df6dd mov ecx, dword ptr [esp + 0x90] */
        ecx = rd32((gp(g, esp) + 0x90));
        /* 5df6e4 mov dword ptr [eax + 0x4], edx */
        wr32((gp(g, eax) + 0x4), edx);
        /* 5df6e7 mov dword ptr [eax + 0x8], ecx */
        wr32((gp(g, eax) + 0x8), ecx);
        /* 5df6ea mov dword ptr [esp + 0x20], 0x1 */
        wr32((gp(g, esp) + 0x20), 0x1u);
        /* 5df6f2 jmp 0x5df722 */
        fl_z = t458 == 0; fl_s = ((int32_t)t458 < 0);
        goto L_5df722;
        L_5df6b7: COVX(0x5df6b7);
        /* 5df6b7 fst dword ptr [esp + 0x8c] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8c), (float)x[0]);
        goto L_5df6be;
        L_5df56e: COVX(0x5df56e);
        /* 5df56e mov eax, dword ptr [esi + 0x1de9600] */
        eax = rd32((gp(g, esi) + 0x1de9600));
        /* 5df574 mov ecx, dword ptr [esp + 0x5c] */
        ecx = rd32((gp(g, esp) + 0x5c));
        /* 5df578 mov edx, dword ptr [esp + 0x60] */
        edx = rd32((gp(g, esp) + 0x60));
        /* 5df57c mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df582 add eax, 0x4c */
        const uint32_t t459 = (uint32_t)(eax + 0x4cu);
        eax = t459;
        /* 5df585 mov dword ptr [eax], ecx */
        wr32(gp(g, eax), ecx);
        /* 5df587 mov ecx, dword ptr [esp + 0x64] */
        ecx = rd32((gp(g, esp) + 0x64));
        /* 5df58b mov dword ptr [eax + 0x4], edx */
        wr32((gp(g, eax) + 0x4), edx);
        /* 5df58e mov dword ptr [eax + 0x8], ecx */
        wr32((gp(g, eax) + 0x8), ecx);
        /* 5df591 mov dword ptr [esp + 0x20], 0x1 */
        wr32((gp(g, esp) + 0x20), 0x1u);
        /* 5df599 jmp 0x5df722 */
        fl_z = t459 == 0; fl_s = ((int32_t)t459 < 0);
        goto L_5df722;
        L_5df56a: COVX(0x5df56a);
        /* 5df56a fst dword ptr [esp + 0x60] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x60), (float)x[0]);
        goto L_5df56e;
        L_5df012: COVX(0x5df012);
        /* 5df012 mov ecx, dword ptr [edi + 0x38] */
        ecx = rd32((gp(g, edi) + 0x38));
        /* 5df015 fld dword ptr [0x104ff64] */
        const double t460 = (double)ldf(g + (uint32_t)(0x104ff64u));
        /* 5df01b fcomp dword ptr [ecx + 0x54] */
        const unsigned t461 = cmpcc(t460, (double)ldf((gp(g, ecx) + 0x54)));
        /* 5df01e fnstsw ax */
        ax_sw = swbase | t461 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df020 test ah, 0x41 */
        /* 5df023 jne 0x5df03f */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_5df03f;
        }
        goto L_5df025;
        L_5df001: COVX(0x5df001);
        /* 5df001 fld dword ptr [ecx + 0x4] */
        const double t462 = (double)ldf((gp(g, ecx) + 0x4));
        /* 5df004 fld dword ptr [ecx + 0x54] */
        const double t463 = (double)ldf((gp(g, ecx) + 0x54));
        /* 5df007 fmul qword ptr [0x905b48] */
        X86C_RCSYNC();
        const double t464 = R(t463 * ldd(g + (uint32_t)(0x905b48u)));
        /* 5df00d fsubp st(1), st */
        const double t465 = R(t462 - t464);
        /* 5df00f fstp dword ptr [ecx + 0x4] */
        stf((gp(g, ecx) + 0x4), (float)t465);
        goto L_5df012;
        L_5df164: COVX(0x5df164);
        /* 5df164 fld dword ptr [ebx + 0x24] */
        const double t466 = (double)ldf((gp(g, ebx) + 0x24));
        /* 5df167 fadd qword ptr [0x9052d8] */
        X86C_RCSYNC();
        const double t467 = R(t466 + ldd(g + (uint32_t)(0x9052d8u)));
        /* 5df16d fstp dword ptr [ebx + 0x24] */
        stf((gp(g, ebx) + 0x24), (float)t467);
        goto L_5df170;
        L_5dfcf3: COVX(0x5dfcf3);
        /* 5dfcf3 test edi, edi */
        const uint32_t t468 = (edi & edi);
        /* 5dfcf5 je 0x5dfd0e */
        if (t468 == 0) {
        fl_z = t468 == 0; fl_s = ((int32_t)t468 < 0);
        goto L_5dfd0e;
        }
        fl_z = t468 == 0; fl_s = ((int32_t)t468 < 0);
        goto L_5dfcf7;
        L_5dfcdd: COVX(0x5dfcdd);
        /* 5dfcdd mov esi, edi */
        esi = edi;
        /* 5dfcdf mov ecx, 0xc */
        ecx = 0xcu;
        /* 5dfce4 mov edi, eax */
        edi = eax;
        /* 5dfce6 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5dfce8 mov esi, dword ptr [esp + 0x34] */
        esi = rd32((gp(g, esp) + 0x34));
        /* 5dfcec mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 5dfcf1 mov edi, eax */
        edi = eax;
        goto L_5dfcf3;
        L_5df9be: COVX(0x5df9be);
        /* 5df9be mov dword ptr [esp + 0x10], esi */
        wr32((gp(g, esp) + 0x10), esi);
        /* 5df9c2 mov dword ptr [esp + 0xc], 0x12c */
        wr32((gp(g, esp) + 0xc), 0x12cu);
        goto L_5df9ca;
        L_5dfcad: COVX(0x5dfcad);
        /* 5dfcad mov ebx, dword ptr [esp + 0x68] */
        ebx = rd32((gp(g, esp) + 0x68));
        goto L_5dfcb1;
        L_5dfc93: COVX(0x5dfc93);
        /* 5dfc93 test eax, eax */
        const uint32_t t469 = (eax & eax);
        /* 5dfc95 jl 0x5dfca5 */
        if (((int32_t)t469 < 0)) {
        fl_z = t469 == 0; fl_s = ((int32_t)t469 < 0);
        goto L_5dfca5;
        }
        fl_z = t469 == 0; fl_s = ((int32_t)t469 < 0);
        goto L_5dfc97;
        L_5df889: COVX(0x5df889);
        /* 5df889 mov esi, dword ptr [esp + 0x3c] */
        esi = rd32((gp(g, esp) + 0x3c));
        /* 5df88d test esi, esi */
        const uint32_t t470 = (esi & esi);
        /* 5df88f jne 0x5df897 */
        if (t470 != 0) {
        fl_z = t470 == 0; fl_s = ((int32_t)t470 < 0);
        goto L_5df897;
        }
        fl_z = t470 == 0; fl_s = ((int32_t)t470 < 0);
        goto L_5df891;
        L_5df802: COVX(0x5df802);
        /* 5df802 fld dword ptr [esp + 0x60] */
        const double t471 = (double)ldf((gp(g, esp) + 0x60));
        /* 5df806 fld st(0) */
        /* 5df808 fabs  */
        const double t472 = __builtin_fabs(t471);
        /* 5df80a fstp dword ptr [esp + 0xc] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0xc), (float)t472);
        /* 5df80e fld dword ptr [esp + 0xc] */
        const double t473 = (double)ldf((gp(g, esp) + 0xc));
        /* 5df812 fld dword ptr [0x10d9524] */
        const double t474 = (double)ldf(g + (uint32_t)(0x10d9524u));
        /* 5df818 fcom st(1) */
        const unsigned t475 = cmpcc(t474, t473);
        /* 5df81a fnstsw ax */
        ax_sw = swbase | t475 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df81c test ah, 0x41 */
        /* 5df81f jne 0x5df883 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t474; const double n1_ = t473; const double n2_ = t471; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_5df883;
        }
        { const double n0_ = t474; const double n1_ = t473; const double n2_ = t471; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_5df821;
        L_5df03f: COVX(0x5df03f);
        /* 5df03f fstp st(0) */
        goto L_5df041;
        L_5df025: COVX(0x5df025);
        /* 5df025 fcomp dword ptr [ecx + 0x4] */
        const unsigned t476 = cmpcc(x[0], (double)ldf((gp(g, ecx) + 0x4)));
        /* 5df028 fnstsw ax */
        ax_sw = swbase | t476 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df02a test ah, 0x41 */
        /* 5df02d jne 0x5df041 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_5df041;
        }
        goto L_5df02f;
        L_5dfd0e: COVX(0x5dfd0e);
        /* 5dfd0e mov eax, dword ptr [ebx + 0xc] */
        eax = rd32((gp(g, ebx) + 0xc));
        /* 5dfd11 test eax, eax */
        const uint32_t t477 = (eax & eax);
        /* 5dfd13 je 0x5dfd24 */
        if (t477 == 0) {
        fl_z = t477 == 0; fl_s = ((int32_t)t477 < 0);
        goto L_5dfd24;
        }
        fl_z = t477 == 0; fl_s = ((int32_t)t477 < 0);
        goto L_5dfd15;
        L_5dfcf7: COVX(0x5dfcf7);
        /* 5dfcf7 push 0x30 */
        const uint32_t t478 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t478);
        /* 5dfcf9 push 0x0 */
        const uint32_t t479 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t479);
        /* 5dfcfb push edi */
        const uint32_t t480 = edi;
        esp -= 4; wr32(gp(g, esp), t480);
        /* 5dfcfc call 0x7acde0 */
        X86C_RCSYNC();
        CALL(sub_7acde0, 0x7acde0u, 0x5dfd01u, 0, 0);
        /* 5dfd01 fld1  */
        /* 5dfd03 fst dword ptr [edi] */
        stf(gp(g, edi), (float)1.0);
        /* 5dfd05 add esp, 0xc */
        const uint32_t t481 = (uint32_t)(esp + 0xcu);
        esp = t481;
        /* 5dfd08 fst dword ptr [edi + 0x14] */
        stf((gp(g, edi) + 0x14), (float)1.0);
        /* 5dfd0b fstp dword ptr [edi + 0x28] */
        stf((gp(g, edi) + 0x28), (float)1.0);
        fl_z = t481 == 0; fl_s = ((int32_t)t481 < 0);
        goto L_5dfd0e;
        L_5df9ca: COVX(0x5df9ca);
        /* 5df9ca call 0x7a89d8 */
        X86C_RCSYNC();
        CALL(sub_7a89d8, 0x7a89d8u, 0x5df9cfu, 0, 0);
        /* 5df9cf mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 5df9d3 fild dword ptr [esp + 0x20] */
        const double t482 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
        /* 5df9d7 fmul qword ptr [0x904e90] */
        const double t483 = R(t482 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5df9dd fmul qword ptr [0x904e30] */
        const double t484 = R(t483 * ldd(g + (uint32_t)(0x904e30u)));
        /* 5df9e3 call 0x8287c0 */
        { const double n0_ = t484; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x5df9e8u, 1, 0);
        /* 5df9e8 cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 5df9e9 idiv esi */
        const uint32_t t485 = esi;
        const uint64_t t486 = ((uint64_t)edx << 32) | eax;
        if ((int32_t)t485 == 0 || ((int32_t)t485 == -1 && t486 == 0x8000000000000000ull) || (int64_t)t486 / (int32_t)t485 != (int32_t)((int64_t)t486 / (int32_t)t485)) { X86C_DIVERR(0x5df9ebu); }
        eax = (uint32_t)(int32_t)((int64_t)t486 / (int32_t)t485); edx = (uint32_t)(int32_t)((int64_t)t486 % (int32_t)t485);
        /* 5df9eb mov eax, 0x2 */
        eax = 0x2u;
        goto L_5df9f0;
        L_5dfca5: COVX(0x5dfca5);
        /* 5dfca5 mov dword ptr [esp + 0x38], 0x2 */
        wr32((gp(g, esp) + 0x38), 0x2u);
        goto L_5dfcad;
        L_5dfc97: COVX(0x5dfc97);
        /* 5dfc97 mov eax, dword ptr [esp + 0x68] */
        eax = rd32((gp(g, esp) + 0x68));
        /* 5dfc9b test byte ptr [eax + 0x1], 0x1 */
        const uint32_t t487 = ((uint32_t)g[(uint32_t)(eax + 0x1u)] & 0x1u);
        /* 5dfc9f je 0x5e02ed */
        if (t487 == 0) {
        fl_z = t487 == 0; fl_s = ((int8_t)t487 < 0);
        goto L_5e02ed;
        }
        fl_z = t487 == 0; fl_s = ((int8_t)t487 < 0);
        goto L_5dfca5;
        L_5df897: COVX(0x5df897);
        /* 5df897 cmp dword ptr [esp + 0x80], 0x0 */
        const uint32_t t488 = rd32((gp(g, esp) + 0x80));
        const uint32_t t489 = 0x0u;
        /* 5df89f mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df8a5 mov ecx, 0xc */
        ecx = 0xcu;
        /* 5df8aa rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5df8ac je 0x5df8c5 */
        if (t488 == t489) {
        fl_z = (uint32_t)t488 == (uint32_t)t489; fl_s = ((int32_t)(uint32_t)(t488 - t489) < 0);
        goto L_5df8c5;
        }
        fl_z = (uint32_t)t488 == (uint32_t)t489; fl_s = ((int32_t)(uint32_t)(t488 - t489) < 0);
        goto L_5df8ae;
        L_5df891: COVX(0x5df891);
        /* 5df891 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_5df897;
        L_5df883: COVX(0x5df883);
        /* 5df883 fstp st(1) */
        /* 5df885 fstp st(0) */
        /* 5df887 fstp st(0) */
        goto L_5df889;
        L_5df821: COVX(0x5df821);
        /* 5df821 fld dword ptr [esp + 0x64] */
        const double t490 = (double)ldf((gp(g, esp) + 0x64));
        /* 5df825 fabs  */
        const double t491 = __builtin_fabs(t490);
        /* 5df827 fstp dword ptr [esp + 0xc] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0xc), (float)t491);
        /* 5df82b fld dword ptr [esp + 0xc] */
        const double t492 = (double)ldf((gp(g, esp) + 0xc));
        /* 5df82f fld dword ptr [0x10d9528] */
        const double t493 = (double)ldf(g + (uint32_t)(0x10d9528u));
        /* 5df835 fcom st(1) */
        const unsigned t494 = cmpcc(t493, t492);
        /* 5df837 fnstsw ax */
        ax_sw = swbase | t494 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df839 test ah, 0x41 */
        /* 5df83c jne 0x5df87f */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t493; const double n1_ = t492; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5df87f;
        }
        { const double n0_ = t493; const double n1_ = t492; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5df83e;
        L_5df041: COVX(0x5df041);
        /* 5df041 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5df044 fld dword ptr [eax + 0x4] */
        const double t495 = (double)ldf((gp(g, eax) + 0x4));
        /* 5df047 fmul qword ptr [0x905050] */
        X86C_RCSYNC();
        const double t496 = R(t495 * ldd(g + (uint32_t)(0x905050u)));
        /* 5df04d fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t496);
        /* 5df050 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5df053 fld dword ptr [eax + 0x4] */
        const double t497 = (double)ldf((gp(g, eax) + 0x4));
        /* 5df056 fadd dword ptr [eax + 0x54] */
        const double t498 = R(t497 + (double)ldf((gp(g, eax) + 0x54)));
        /* 5df059 fstp dword ptr [eax + 0x54] */
        stf((gp(g, eax) + 0x54), (float)t498);
        /* 5df05c mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5df05f mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 5df061 mov dword ptr [eax + 0x5c], edx */
        wr32((gp(g, eax) + 0x5c), edx);
        /* 5df064 mov ecx, dword ptr [esi + 0x4] */
        ecx = rd32((gp(g, esi) + 0x4));
        /* 5df067 mov dword ptr [eax + 0x60], ecx */
        wr32((gp(g, eax) + 0x60), ecx);
        /* 5df06a mov edx, dword ptr [esi + 0x8] */
        edx = rd32((gp(g, esi) + 0x8));
        /* 5df06d mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 5df071 add eax, 0x5c */
        const uint32_t t499 = (uint32_t)(eax + 0x5cu);
        eax = t499;
        /* 5df074 mov dword ptr [eax + 0x8], edx */
        wr32((gp(g, eax) + 0x8), edx);
        /* 5df077 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 5df07b mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 5df07f mov dword ptr [esi], eax */
        wr32(gp(g, esi), eax);
        /* 5df081 mov eax, dword ptr [esp + 0x4c] */
        eax = rd32((gp(g, esp) + 0x4c));
        /* 5df085 mov dword ptr [esi + 0x4], ecx */
        wr32((gp(g, esi) + 0x4), ecx);
        /* 5df088 mov ecx, dword ptr [esp + 0x50] */
        ecx = rd32((gp(g, esp) + 0x50));
        /* 5df08c mov dword ptr [esi + 0x8], edx */
        wr32((gp(g, esi) + 0x8), edx);
        /* 5df08f mov edx, dword ptr [esp + 0x54] */
        edx = rd32((gp(g, esp) + 0x54));
        /* 5df093 mov dword ptr [ebx + 0x8], eax */
        wr32((gp(g, ebx) + 0x8), eax);
        /* 5df096 mov dword ptr [ebx + 0xc], ecx */
        wr32((gp(g, ebx) + 0xc), ecx);
        /* 5df099 mov dword ptr [ebx + 0x10], edx */
        wr32((gp(g, ebx) + 0x10), edx);
        fl_z = t499 == 0; fl_s = ((int32_t)t499 < 0);
        goto L_5df09c;
        L_5df02f: COVX(0x5df02f);
        /* 5df02f fld dword ptr [ecx + 0x4] */
        const double t500 = (double)ldf((gp(g, ecx) + 0x4));
        /* 5df032 fchs  */
        const double t501 = -t500;
        /* 5df034 fmul qword ptr [0x9050c8] */
        X86C_RCSYNC();
        const double t502 = R(t501 * ldd(g + (uint32_t)(0x9050c8u)));
        /* 5df03a fstp dword ptr [ecx + 0x4] */
        stf((gp(g, ecx) + 0x4), (float)t502);
        /* 5df03d jmp 0x5df041 */
        goto L_5df041;
        L_5dfd24: COVX(0x5dfd24);
        /* 5dfd24 cmp dword ptr [esp + 0xc], 0x0 */
        const uint32_t t503 = rd32((gp(g, esp) + 0xc));
        const uint32_t t504 = 0x0u;
        /* 5dfd29 je 0x5dfd3e */
        if (t503 == t504) {
        fl_z = (uint32_t)t503 == (uint32_t)t504; fl_s = ((int32_t)(uint32_t)(t503 - t504) < 0);
        goto L_5dfd3e;
        }
        fl_z = (uint32_t)t503 == (uint32_t)t504; fl_s = ((int32_t)(uint32_t)(t503 - t504) < 0);
        goto L_5dfd2b;
        L_5dfd15: COVX(0x5dfd15);
        /* 5dfd15 push eax */
        const uint32_t t505 = eax;
        esp -= 4; wr32(gp(g, esp), t505);
        /* 5dfd16 mov ebx, edi */
        ebx = edi;
        /* 5dfd18 call 0x4275b0 */
        X86C_RCSYNC();
        CALL(sub_4275b0, 0x4275b0u, 0x5dfd1du, 0, 0);
        /* 5dfd1d mov ebx, dword ptr [esp + 0x6c] */
        ebx = rd32((gp(g, esp) + 0x6c));
        /* 5dfd21 add esp, 0x4 */
        const uint32_t t506 = (uint32_t)(esp + 0x4u);
        esp = t506;
        fl_z = t506 == 0; fl_s = ((int32_t)t506 < 0);
        goto L_5dfd24;
        L_5df9f0: COVX(0x5df9f0);
        /* 5df9f0 mov ecx, dword ptr [8*eax + 0x10a7eb0] */
        ecx = rd32(g + (uint32_t)(8*eax + 0x10a7eb0u));
        /* 5df9f7 cmp edx, ecx */
        const uint32_t t507 = edx;
        const uint32_t t508 = ecx;
        /* 5df9f9 jl 0x5dfa08 */
        if ((int32_t)t507 < (int32_t)t508) {
        fl_z = (uint32_t)t507 == (uint32_t)t508; fl_s = ((int32_t)(uint32_t)(t507 - t508) < 0);
        goto L_5dfa08;
        }
        fl_z = (uint32_t)t507 == (uint32_t)t508; fl_s = ((int32_t)(uint32_t)(t507 - t508) < 0);
        goto L_5df9fb;
        L_5e02ed: COVX(0x5e02ed);
        /* 5e02ed mov esi, ebx */
        esi = ebx;
        /* 5e02ef jmp 0x5e0322 */
        goto L_5e0322;
        L_5df8c5: COVX(0x5df8c5);
        /* 5df8c5 fld dword ptr [0x8af004] */
        const double t509 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5df8cb fcomp dword ptr [esp + 0x5c] */
        const unsigned t510 = cmpcc(t509, (double)ldf((gp(g, esp) + 0x5c)));
        /* 5df8cf fnstsw ax */
        ax_sw = swbase | t510 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df8d1 call 0x7a89d8 */
        X86C_RCSYNC();
        CALL(sub_7a89d8, 0x7a89d8u, 0x5df8d6u, 0, 0);
        /* 5df8d6 fld1  */
        /* 5df8d8 mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df8de fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)1.0);
        /* 5df8e2 lea edx, [esp + 0x5c] */
        edx = (uint32_t)(esp + 0x5cu);
        /* 5df8e6 fld dword ptr [0x8af004] */
        const double t511 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5df8ec mov eax, edx */
        eax = edx;
        /* 5df8ee fst dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t511);
        /* 5df8f2 fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t511);
        /* 5df8f6 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x5df8fbu, 0, 0);
        /* 5df8fb lea edx, [esp + 0x88] */
        edx = (uint32_t)(esp + 0x88u);
        /* 5df902 mov eax, edx */
        eax = edx;
        /* 5df904 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x5df909u, 0, 0);
        /* 5df909 lea eax, [ecx - 0x30] */
        eax = (uint32_t)(ecx + 0xffffffd0u);
        /* 5df90c cmp eax, dword ptr [0x267053c] */
        const uint32_t t512 = eax;
        const uint32_t t513 = rd32(g + (uint32_t)(0x267053cu));
        /* 5df912 jb 0x5df919 */
        if (t512 < t513) {
        fl_z = (uint32_t)t512 == (uint32_t)t513; fl_s = ((int32_t)(uint32_t)(t512 - t513) < 0);
        goto L_5df919;
        }
        fl_z = (uint32_t)t512 == (uint32_t)t513; fl_s = ((int32_t)(uint32_t)(t512 - t513) < 0);
        goto L_5df914;
        L_5df8ae: COVX(0x5df8ae);
        /* 5df8ae mov edx, dword ptr [esp + 0x6c] */
        edx = rd32((gp(g, esp) + 0x6c));
        /* 5df8b2 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df8b7 push 0x0 */
        const uint32_t t514 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t514);
        /* 5df8b9 lea ecx, [esp + 0x60] */
        ecx = (uint32_t)(esp + 0x60u);
        /* 5df8bd call 0x426cc0 */
        X86C_RCSYNC();
        CALL(sub_426cc0, 0x426cc0u, 0x5df8c2u, 0, 0);
        /* 5df8c2 add esp, 0x4 */
        const uint32_t t515 = (uint32_t)(esp + 0x4u);
        esp = t515;
        fl_z = t515 == 0; fl_s = ((int32_t)t515 < 0);
        goto L_5df8c5;
        L_5df87f: COVX(0x5df87f);
        /* 5df87f fstp st(1) */
        /* 5df881 fstp st(0) */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_5df883;
        L_5df83e: COVX(0x5df83e);
        /* 5df83e fld st(2) */
        /* 5df840 mov dword ptr [esp + 0x80], 0x1 */
        wr32((gp(g, esp) + 0x80), 0x1u);
        /* 5df84b fsubrp st(4), st */
        X86C_RCSYNC();
        const double t516 = R(x[2] - x[3]);
        /* 5df84d fld st(0) */
        /* 5df84f fsubrp st(2), st */
        const double t517 = R(x[0] - x[1]);
        /* 5df851 fxch st(3) */
        /* 5df853 fcompp  */
        const unsigned t518 = cmpcc(t516, t517);
        /* 5df855 fnstsw ax */
        ax_sw = swbase | t518 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df857 test ah, 0x41 */
        /* 5df85a je 0x5df875 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = x[2]; const double n1_ = x[0]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_5df875;
        }
        { const double n0_ = x[2]; const double n1_ = x[0]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_5df85c;
        L_5dfd3e: COVX(0x5dfd3e);
        /* 5dfd3e fld dword ptr [edi + 0x4] */
        const double t519 = (double)ldf((gp(g, edi) + 0x4));
        /* 5dfd41 add edi, -0x30 */
        const uint32_t t520 = (uint32_t)(edi + 0xffffffd0u);
        edi = t520;
        /* 5dfd44 fld dword ptr [0x10da1bc] */
        const double t521 = (double)ldf(g + (uint32_t)(0x10da1bcu));
        /* 5dfd4a fld st(0) */
        /* 5dfd4c fmulp st(2), st */
        X86C_RCSYNC();
        const double t522 = R(t519 * t521);
        /* 5dfd4e fld dword ptr [edi + 0x30] */
        const double t523 = (double)ldf((gp(g, edi) + 0x30));
        /* 5dfd51 fld dword ptr [0x10da1b8] */
        const double t524 = (double)ldf(g + (uint32_t)(0x10da1b8u));
        /* 5dfd57 fld st(0) */
        /* 5dfd59 fmulp st(2), st */
        const double t525 = R(t523 * t524);
        /* 5dfd5b fxch st(3) */
        /* 5dfd5d faddp st(1), st */
        const double t526 = R(t525 + t522);
        /* 5dfd5f fld dword ptr [edi + 0x38] */
        const double t527 = (double)ldf((gp(g, edi) + 0x38));
        /* 5dfd62 fld dword ptr [0x10da1c0] */
        const double t528 = (double)ldf(g + (uint32_t)(0x10da1c0u));
        /* 5dfd68 fld st(0) */
        /* 5dfd6a fmulp st(2), st */
        const double t529 = R(t527 * t528);
        /* 5dfd6c fxch st(2) */
        /* 5dfd6e faddp st(1), st */
        const double t530 = R(t529 + t526);
        /* 5dfd70 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t530);
        /* 5dfd74 fld dword ptr [edi + 0x44] */
        const double t531 = (double)ldf((gp(g, edi) + 0x44));
        /* 5dfd77 fmul st, st(2) */
        const double t532 = R(t531 * t521);
        /* 5dfd79 fld dword ptr [edi + 0x40] */
        const double t533 = (double)ldf((gp(g, edi) + 0x40));
        /* 5dfd7c fmul st, st(4) */
        const double t534 = R(t533 * t524);
        /* 5dfd7e faddp st(1), st */
        const double t535 = R(t532 + t534);
        /* 5dfd80 fld dword ptr [edi + 0x48] */
        const double t536 = (double)ldf((gp(g, edi) + 0x48));
        /* 5dfd83 fmul st, st(2) */
        const double t537 = R(t536 * t528);
        /* 5dfd85 faddp st(1), st */
        const double t538 = R(t535 + t537);
        /* 5dfd87 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t538);
        /* 5dfd8b fld dword ptr [edi + 0x54] */
        const double t539 = (double)ldf((gp(g, edi) + 0x54));
        /* 5dfd8e fmulp st(2), st */
        const double t540 = R(t521 * t539);
        /* 5dfd90 fld dword ptr [edi + 0x50] */
        const double t541 = (double)ldf((gp(g, edi) + 0x50));
        /* 5dfd93 fmulp st(3), st */
        const double t542 = R(t524 * t541);
        /* 5dfd95 fxch st(1) */
        /* 5dfd97 faddp st(2), st */
        const double t543 = R(t542 + t540);
        /* 5dfd99 fmul dword ptr [edi + 0x58] */
        const double t544 = R(t528 * (double)ldf((gp(g, edi) + 0x58)));
        /* 5dfd9c faddp st(1), st */
        const double t545 = R(t543 + t544);
        /* 5dfd9e fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t545);
        /* 5dfda2 cmp edi, dword ptr [0x267053c] */
        const uint32_t t546 = edi;
        const uint32_t t547 = rd32(g + (uint32_t)(0x267053cu));
        /* 5dfda8 jb 0x5dfdb0 */
        if (t546 < t547) {
        fl_z = (uint32_t)t546 == (uint32_t)t547; fl_s = ((int32_t)(uint32_t)(t546 - t547) < 0);
        goto L_5dfdb0;
        }
        fl_z = (uint32_t)t546 == (uint32_t)t547; fl_s = ((int32_t)(uint32_t)(t546 - t547) < 0);
        goto L_5dfdaa;
        L_5dfd2b: COVX(0x5dfd2b);
        /* 5dfd2b mov eax, dword ptr [esp + 0xc] */
        eax = rd32((gp(g, esp) + 0xc));
        /* 5dfd2f push eax */
        const uint32_t t548 = eax;
        esp -= 4; wr32(gp(g, esp), t548);
        /* 5dfd30 mov ebx, edi */
        ebx = edi;
        /* 5dfd32 call 0x4274e0 */
        X86C_RCSYNC();
        CALL(sub_4274e0, 0x4274e0u, 0x5dfd37u, 0, 0);
        /* 5dfd37 mov ebx, dword ptr [esp + 0x6c] */
        ebx = rd32((gp(g, esp) + 0x6c));
        /* 5dfd3b add esp, 0x4 */
        const uint32_t t549 = (uint32_t)(esp + 0x4u);
        esp = t549;
        fl_z = t549 == 0; fl_s = ((int32_t)t549 < 0);
        goto L_5dfd3e;
        L_5dfa08: COVX(0x5dfa08);
        /* 5dfa08 fld dword ptr [esp + 0x40] */
        const double t550 = (double)ldf((gp(g, esp) + 0x40));
        /* 5dfa0c mov ecx, dword ptr [esp + 0x40] */
        ecx = rd32((gp(g, esp) + 0x40));
        /* 5dfa10 imul edx, edx, 0x2c */
        const uint32_t t551 = (uint32_t)(edx * 0x2cu);
        edx = t551;
        /* 5dfa13 fld qword ptr [0x905730] */
        const double t552 = ldd(g + (uint32_t)(0x905730u));
        /* 5dfa19 fmul st(1), st */
        X86C_RCSYNC();
        const double t553 = R(t550 * t552);
        /* 5dfa1b fxch st(1) */
        /* 5dfa1d add edx, dword ptr [8*eax + 0x10a7eac] */
        const uint32_t t554 = (uint32_t)(edx + rd32(g + (uint32_t)(8*eax + 0x10a7eacu)));
        edx = t554;
        /* 5dfa24 mov eax, dword ptr [esp + 0x48] */
        eax = rd32((gp(g, esp) + 0x48));
        /* 5dfa28 mov edi, dword ptr [edx + 0x4] */
        edi = rd32((gp(g, edx) + 0x4));
        /* 5dfa2b mov esi, dword ptr [edx + 0x8] */
        esi = rd32((gp(g, edx) + 0x8));
        /* 5dfa2e mov edx, dword ptr [esp + 0x44] */
        edx = rd32((gp(g, esp) + 0x44));
        /* 5dfa32 mov dword ptr [esp + 0x14], ecx */
        wr32((gp(g, esp) + 0x14), ecx);
        /* 5dfa36 mov ecx, dword ptr [esp + 0x6c] */
        ecx = rd32((gp(g, esp) + 0x6c));
        /* 5dfa3a fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t553);
        /* 5dfa3e mov dword ptr [esp + 0x18], edx */
        wr32((gp(g, esp) + 0x18), edx);
        /* 5dfa42 mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 5dfa46 fld dword ptr [esp + 0x18] */
        const double t555 = (double)ldf((gp(g, esp) + 0x18));
        /* 5dfa4a mov eax, dword ptr [0x1dd92b0] */
        eax = rd32(g + (uint32_t)(0x1dd92b0u));
        /* 5dfa4f fmul st, st(1) */
        const double t556 = R(t555 * t552);
        /* 5dfa51 add eax, 0x4 */
        const uint32_t t557 = (uint32_t)(eax + 0x4u);
        eax = t557;
        /* 5dfa54 add ecx, 0x4 */
        const uint32_t t558 = (uint32_t)(ecx + 0x4u);
        ecx = t558;
        /* 5dfa57 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t556);
        /* 5dfa5b fmul dword ptr [esp + 0x1c] */
        const double t559 = R(t552 * (double)ldf((gp(g, esp) + 0x1c)));
        /* 5dfa5f fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t559);
        /* 5dfa63 fld dword ptr [eax - 0x4] */
        const double t560 = (double)ldf((gp(g, eax) - 0x4));
        /* 5dfa66 fsub dword ptr [ecx - 0x4] */
        const double t561 = R(t560 - (double)ldf((gp(g, ecx) - 0x4)));
        /* 5dfa69 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t561);
        /* 5dfa6d fld dword ptr [eax] */
        const double t562 = (double)ldf(gp(g, eax));
        /* 5dfa6f fsub dword ptr [ecx] */
        const double t563 = R(t562 - (double)ldf(gp(g, ecx)));
        /* 5dfa71 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t563);
        /* 5dfa75 fld dword ptr [eax + 0x4] */
        const double t564 = (double)ldf((gp(g, eax) + 0x4));
        /* 5dfa78 fsub dword ptr [ecx + 0x4] */
        const double t565 = R(t564 - (double)ldf((gp(g, ecx) + 0x4)));
        /* 5dfa7b fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t565);
        /* 5dfa7f call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dfa84u, 0, 0);
        /* 5dfa84 mov ecx, dword ptr [0x1aedcf0] */
        ecx = rd32(g + (uint32_t)(0x1aedcf0u));
        /* 5dfa8a mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 5dfa8e fild dword ptr [esp + 0x20] */
        const double t566 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
        /* 5dfa92 lea eax, [esp + 0x4c] */
        eax = (uint32_t)(esp + 0x4cu);
        /* 5dfa96 fmul qword ptr [0x904e90] */
        const double t567 = R(t566 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dfa9c fld dword ptr [ecx + 0x40] */
        const double t568 = (double)ldf((gp(g, ecx) + 0x40));
        /* 5dfa9f fmul qword ptr [0x904e98] */
        const double t569 = R(t568 * ldd(g + (uint32_t)(0x904e98u)));
        /* 5dfaa5 fadd qword ptr [0x904dc0] */
        const double t570 = R(t569 + ldd(g + (uint32_t)(0x904dc0u)));
        /* 5dfaab fmulp st(1), st */
        const double t571 = R(t567 * t570);
        /* 5dfaad fstp qword ptr [esp + 0x20] */
        std_((gp(g, esp) + 0x20), t571);
        /* 5dfab1 call 0x77fc30 */
        CALL(sub_77fc30, 0x77fc30u, 0x5dfab6u, 0, 1);
        /* 5dfab6 fdivr qword ptr [esp + 0x20] */
        const double t572 = R(ldd((gp(g, esp) + 0x20)) / x[0]);
        /* 5dfaba mov edx, dword ptr [esp + 0x88] */
        edx = rd32((gp(g, esp) + 0x88));
        /* 5dfac1 mov eax, dword ptr [esp + 0x8c] */
        eax = rd32((gp(g, esp) + 0x8c));
        /* 5dfac8 mov ecx, dword ptr [esp + 0x90] */
        ecx = rd32((gp(g, esp) + 0x90));
        /* 5dfacf fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t572);
        /* 5dfad3 fld dword ptr [esp + 0x20] */
        const double t573 = (double)ldf((gp(g, esp) + 0x20));
        /* 5dfad7 fld st(0) */
        /* 5dfad9 fmul dword ptr [esp + 0x4c] */
        const double t574 = R(t573 * (double)ldf((gp(g, esp) + 0x4c)));
        /* 5dfadd fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t574);
        /* 5dfae1 fld st(0) */
        /* 5dfae3 fmul dword ptr [esp + 0x50] */
        const double t575 = R(t573 * (double)ldf((gp(g, esp) + 0x50)));
        /* 5dfae7 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t575);
        /* 5dfaeb fmul dword ptr [esp + 0x54] */
        const double t576 = R(t573 * (double)ldf((gp(g, esp) + 0x54)));
        /* 5dfaef fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t576);
        /* 5dfaf3 fld dword ptr [esp + 0x14] */
        const double t577 = (double)ldf((gp(g, esp) + 0x14));
        /* 5dfaf7 fadd dword ptr [esp + 0x4c] */
        const double t578 = R(t577 + (double)ldf((gp(g, esp) + 0x4c)));
        /* 5dfafb mov dword ptr [esp + 0x4c], edx */
        wr32((gp(g, esp) + 0x4c), edx);
        /* 5dfaff fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t578);
        /* 5dfb03 fld dword ptr [esp + 0x18] */
        const double t579 = (double)ldf((gp(g, esp) + 0x18));
        /* 5dfb07 fadd dword ptr [esp + 0x50] */
        const double t580 = R(t579 + (double)ldf((gp(g, esp) + 0x50)));
        /* 5dfb0b mov dword ptr [esp + 0x50], eax */
        wr32((gp(g, esp) + 0x50), eax);
        /* 5dfb0f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t580);
        /* 5dfb13 fld dword ptr [esp + 0x1c] */
        const double t581 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5dfb17 fadd dword ptr [esp + 0x54] */
        const double t582 = R(t581 + (double)ldf((gp(g, esp) + 0x54)));
        /* 5dfb1b mov dword ptr [esp + 0x54], ecx */
        wr32((gp(g, esp) + 0x54), ecx);
        /* 5dfb1f fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t582);
        /* 5dfb23 call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dfb28u, 0, 0);
        /* 5dfb28 mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 5dfb2c fild dword ptr [esp + 0x20] */
        const double t583 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
        /* 5dfb30 fmul qword ptr [0x904e90] */
        const double t584 = R(t583 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dfb36 fsub qword ptr [0x904e98] */
        const double t585 = R(t584 - ldd(g + (uint32_t)(0x904e98u)));
        /* 5dfb3c fmul qword ptr [0x905100] */
        const double t586 = R(t585 * ldd(g + (uint32_t)(0x905100u)));
        /* 5dfb42 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t586);
        /* 5dfb46 fld dword ptr [esp + 0x20] */
        const double t587 = (double)ldf((gp(g, esp) + 0x20));
        /* 5dfb4a fld st(0) */
        /* 5dfb4c fmul dword ptr [esp + 0x88] */
        const double t588 = R(t587 * (double)ldf((gp(g, esp) + 0x88)));
        /* 5dfb53 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t588);
        /* 5dfb57 fld st(0) */
        /* 5dfb59 fmul dword ptr [esp + 0x50] */
        const double t589 = R(t587 * (double)ldf((gp(g, esp) + 0x50)));
        /* 5dfb5d fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t589);
        /* 5dfb61 fmul dword ptr [esp + 0x54] */
        const double t590 = R(t587 * (double)ldf((gp(g, esp) + 0x54)));
        /* 5dfb65 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t590);
        /* 5dfb69 call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dfb6eu, 0, 0);
        /* 5dfb6e mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 5dfb72 fild dword ptr [esp + 0x20] */
        const double t591 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
        /* 5dfb76 fmul qword ptr [0x904e90] */
        const double t592 = R(t591 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dfb7c fsub qword ptr [0x904e98] */
        const double t593 = R(t592 - ldd(g + (uint32_t)(0x904e98u)));
        /* 5dfb82 fadd dword ptr [esp + 0x14] */
        const double t594 = R(t593 + (double)ldf((gp(g, esp) + 0x14)));
        /* 5dfb86 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t594);
        /* 5dfb8a call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dfb8fu, 0, 0);
        /* 5dfb8f mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 5dfb93 fild dword ptr [esp + 0x20] */
        const double t595 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
        /* 5dfb97 fmul qword ptr [0x904e90] */
        const double t596 = R(t595 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dfb9d fld qword ptr [0x904e98] */
        const double t597 = ldd(g + (uint32_t)(0x904e98u));
        /* 5dfba3 fsub st(1), st */
        const double t598 = R(t596 - t597);
        /* 5dfba5 faddp st(1), st */
        const double t599 = R(t598 + t597);
        /* 5dfba7 fstp qword ptr [esp + 0x70] */
        std_((gp(g, esp) + 0x70), t599);
        /* 5dfbab call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dfbb0u, 0, 0);
        /* 5dfbb0 mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 5dfbb4 fild dword ptr [esp + 0x20] */
        const double t600 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
        /* 5dfbb8 fmul qword ptr [0x904e90] */
        const double t601 = R(t600 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dfbbe fmul qword ptr [0x904dd8] */
        const double t602 = R(t601 * ldd(g + (uint32_t)(0x904dd8u)));
        /* 5dfbc4 fadd qword ptr [esp + 0x70] */
        const double t603 = R(t602 + ldd((gp(g, esp) + 0x70)));
        /* 5dfbc8 fadd dword ptr [esp + 0x18] */
        const double t604 = R(t603 + (double)ldf((gp(g, esp) + 0x18)));
        /* 5dfbcc fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t604);
        /* 5dfbd0 call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dfbd5u, 0, 0);
        /* 5dfbd5 mov edx, dword ptr [ebx + 0xc] */
        edx = rd32((gp(g, ebx) + 0xc));
        /* 5dfbd8 mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 5dfbdc fild dword ptr [esp + 0x20] */
        const double t605 = (double)(int32_t)rd32((gp(g, esp) + 0x20));
        /* 5dfbe0 xor eax, eax */
        eax = 0u;
        /* 5dfbe2 mov dword ptr [esp + 0x94], eax */
        wr32((gp(g, esp) + 0x94), eax);
        /* 5dfbe9 fmul qword ptr [0x904e90] */
        const double t606 = R(t605 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dfbef mov dword ptr [esp + 0x9c], eax */
        wr32((gp(g, esp) + 0x9c), eax);
        /* 5dfbf6 mov eax, dword ptr [esp + 0xc] */
        eax = rd32((gp(g, esp) + 0xc));
        /* 5dfbfa push eax */
        const uint32_t t607 = eax;
        esp -= 4; wr32(gp(g, esp), t607);
        /* 5dfbfb fsub qword ptr [0x904e98] */
        const double t608 = R(t606 - ldd(g + (uint32_t)(0x904e98u)));
        /* 5dfc01 mov eax, dword ptr [esp + 0x70] */
        eax = rd32((gp(g, esp) + 0x70));
        /* 5dfc05 lea ecx, [esp + 0x18] */
        ecx = (uint32_t)(esp + 0x18u);
        /* 5dfc09 push ecx */
        const uint32_t t609 = ecx;
        esp -= 4; wr32(gp(g, esp), t609);
        /* 5dfc0a fadd dword ptr [esp + 0x24] */
        const double t610 = R(t608 + (double)ldf((gp(g, esp) + 0x24)));
        /* 5dfc0e mov dword ptr [esp + 0xa0], edx */
        wr32((gp(g, esp) + 0xa0), edx);
        /* 5dfc15 lea edx, [esp + 0x9c] */
        edx = (uint32_t)(esp + 0x9cu);
        /* 5dfc1c push edx */
        const uint32_t t611 = edx;
        esp -= 4; wr32(gp(g, esp), t611);
        /* 5dfc1d fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t610);
        /* 5dfc21 push eax */
        const uint32_t t612 = eax;
        esp -= 4; wr32(gp(g, esp), t612);
        /* 5dfc22 fld dword ptr [0x8ae6c0] */
        const double t613 = (double)ldf(g + (uint32_t)(0x8ae6c0u));
        /* 5dfc28 lea ecx, [esp + 0xb0] */
        ecx = (uint32_t)(esp + 0xb0u);
        /* 5dfc2f fst dword ptr [esp + 0xb0] */
        stf((gp(g, esp) + 0xb0), (float)t613);
        /* 5dfc36 push ecx */
        const uint32_t t614 = ecx;
        esp -= 4; wr32(gp(g, esp), t614);
        /* 5dfc37 fld dword ptr [0x9b9994] */
        const double t615 = (double)ldf(g + (uint32_t)(0x9b9994u));
        /* 5dfc3d push esi */
        const uint32_t t616 = esi;
        esp -= 4; wr32(gp(g, esp), t616);
        /* 5dfc3e fstp dword ptr [esp + 0xbc] */
        stf((gp(g, esp) + 0xbc), (float)t615);
        /* 5dfc45 push edi */
        const uint32_t t617 = edi;
        esp -= 4; wr32(gp(g, esp), t617);
        /* 5dfc46 fstp dword ptr [esp + 0xc4] */
        stf((gp(g, esp) + 0xc4), (float)t613);
        /* 5dfc4d call 0x5ec2b0 */
        CALL(sub_5ec2b0, 0x5ec2b0u, 0x5dfc52u, 0, 0);
        /* 5dfc52 mov esi, dword ptr [esp + 0x2c] */
        esi = rd32((gp(g, esp) + 0x2c));
        /* 5dfc56 add esp, 0x1c */
        const uint32_t t618 = (uint32_t)(esp + 0x1cu);
        esp = t618;
        fl_z = t618 == 0; fl_s = ((int32_t)t618 < 0);
        goto L_5dfc59;
        L_5df9fb: COVX(0x5df9fb);
        /* 5df9fb inc eax */
        const uint32_t t619 = (uint32_t)(eax + 1u);
        eax = t619;
        /* 5df9fc sub edx, ecx */
        const uint32_t t620 = (uint32_t)(edx - ecx);
        const uint32_t t621 = edx;
        edx = t620;
        /* 5df9fe cmp eax, 0x3 */
        const uint32_t t622 = eax;
        const uint32_t t623 = 0x3u;
        /* 5dfa01 jb 0x5df9f0 */
        if (t622 < t623) {
        fl_z = (uint32_t)t622 == (uint32_t)t623; fl_s = ((int32_t)(uint32_t)(t622 - t623) < 0);
        goto L_5df9f0;
        }
        fl_z = (uint32_t)t622 == (uint32_t)t623; fl_s = ((int32_t)(uint32_t)(t622 - t623) < 0);
        goto L_5dfa03;
        L_5df919: COVX(0x5df919);
        /* 5df919 mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5df91f jmp 0x5df923 */
        goto L_5df923;
        L_5df914: COVX(0x5df914);
        /* 5df914 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_5df919;
        L_5df875: COVX(0x5df875);
        /* 5df875 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_5df877;
        L_5df85c: COVX(0x5df85c);
        /* 5df85c fld dword ptr [0x8af004] */
        const double t624 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5df862 fcomp st(3) */
        const unsigned t625 = cmpcc(t624, x[2]);
        /* 5df864 fnstsw ax */
        ax_sw = swbase | t625 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5df866 fstp st(2) */
        /* 5df868 test ah, 0x41 */
        /* 5df86b je 0x5df877 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_5df877;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_5df86d;
        L_5dfdb0: COVX(0x5dfdb0);
        /* 5dfdb0 cmp dword ptr [esp + 0x80], 0x0 */
        const uint32_t t626 = rd32((gp(g, esp) + 0x80));
        const uint32_t t627 = 0x0u;
        /* 5dfdb8 je 0x5e0014 */
        if (t626 == t627) {
        fl_z = (uint32_t)t626 == (uint32_t)t627; fl_s = ((int32_t)(uint32_t)(t626 - t627) < 0);
        goto L_5e0014;
        }
        fl_z = (uint32_t)t626 == (uint32_t)t627; fl_s = ((int32_t)(uint32_t)(t626 - t627) < 0);
        goto L_5dfdbe;
        L_5dfdaa: COVX(0x5dfdaa);
        /* 5dfdaa mov dword ptr [0x1a557fc], edi */
        wr32(g + (uint32_t)(0x1a557fcu), edi);
        goto L_5dfdb0;
        L_5dfc59: COVX(0x5dfc59);
        /* 5dfc59 mov eax, dword ptr [esp + 0xc] */
        eax = rd32((gp(g, esp) + 0xc));
        /* 5dfc5d add eax, 0x1e */
        const uint32_t t628 = (uint32_t)(eax + 0x1eu);
        eax = t628;
        /* 5dfc60 cmp eax, 0x168 */
        const uint32_t t629 = eax;
        const uint32_t t630 = 0x168u;
        /* 5dfc65 mov dword ptr [esp + 0xc], eax */
        wr32((gp(g, esp) + 0xc), eax);
        /* 5dfc69 jl 0x5df9ca */
        if ((int32_t)t629 < (int32_t)t630) {
        fl_z = (uint32_t)t629 == (uint32_t)t630; fl_s = ((int32_t)(uint32_t)(t629 - t630) < 0);
        goto L_5df9ca;
        }
        fl_z = (uint32_t)t629 == (uint32_t)t630; fl_s = ((int32_t)(uint32_t)(t629 - t630) < 0);
        goto L_5dfc6f;
        L_5dfa03: COVX(0x5dfa03);
        /* 5dfa03 jmp 0x5dfc59 */
        goto L_5dfc59;
        L_5df877: COVX(0x5df877);
        /* 5df877 fstp st(1) */
        /* 5df879 fstp dword ptr [esp + 0x64] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x64), (float)x[0]);
        /* 5df87d jmp 0x5df889 */
        goto L_5df889;
        L_5df86d: COVX(0x5df86d);
        /* 5df86d fstp st(0) */
        /* 5df86f fstp dword ptr [esp + 0x60] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x60), (float)x[1]);
        /* 5df873 jmp 0x5df889 */
        goto L_5df889;
        L_5e0014: COVX(0x5e0014);
        /* 5e0014 mov edx, dword ptr [ebx + 0x2c] */
        edx = rd32((gp(g, ebx) + 0x2c));
        /* 5e0017 mov eax, dword ptr [edx + 0x14] */
        eax = rd32((gp(g, edx) + 0x14));
        /* 5e001a test eax, eax */
        const uint32_t t631 = (eax & eax);
        /* 5e001c je 0x5e008d */
        if (t631 == 0) {
        fl_z = t631 == 0; fl_s = ((int32_t)t631 < 0);
        goto L_5e008d;
        }
        fl_z = t631 == 0; fl_s = ((int32_t)t631 < 0);
        goto L_5e001e;
        L_5dfdbe: COVX(0x5dfdbe);
        /* 5dfdbe call 0x7a89d8 */
        X86C_RCSYNC();
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dfdc3u, 0, 0);
        /* 5dfdc3 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 5dfdc7 fild dword ptr [esp + 0x10] */
        const double t632 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5dfdcb fmul qword ptr [0x904e90] */
        const double t633 = R(t632 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dfdd1 fcomp qword ptr [0x9050c8] */
        const unsigned t634 = cmpcc(t633, ldd(g + (uint32_t)(0x9050c8u)));
        /* 5dfdd7 fnstsw ax */
        ax_sw = swbase | t634 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5dfdd9 test ah, 0x5 */
        /* 5dfddc jp 0x5dfe94 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_5dfe94;
        }
        goto L_5dfde2;
        L_5e008d: COVX(0x5e008d);
        /* 5e008d fld dword ptr [esp + 0x24] */
        const double t635 = (double)ldf((gp(g, esp) + 0x24));
        /* 5e0091 fadd qword ptr [0x906e38] */
        X86C_RCSYNC();
        const double t636 = R(t635 + ldd(g + (uint32_t)(0x906e38u)));
        { const double n0_ = t636; x[0] = n0_; }
        goto L_5e0097;
        L_5e001e: COVX(0x5e001e);
        /* 5e001e mov eax, dword ptr [eax + 0x38] */
        eax = rd32((gp(g, eax) + 0x38));
        /* 5e0021 test eax, eax */
        const uint32_t t637 = (eax & eax);
        /* 5e0023 je 0x5e008d */
        if (t637 == 0) {
        fl_z = t637 == 0; fl_s = ((int32_t)t637 < 0);
        goto L_5e008d;
        }
        fl_z = t637 == 0; fl_s = ((int32_t)t637 < 0);
        goto L_5e0025;
        L_5dfe94: COVX(0x5dfe94);
        /* 5dfe94 call 0x7a89d8 */
        X86C_RCSYNC();
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dfe99u, 0, 0);
        /* 5dfe99 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 5dfe9d fild dword ptr [esp + 0x10] */
        const double t638 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5dfea1 fmul qword ptr [0x904e90] */
        const double t639 = R(t638 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dfea7 fcomp qword ptr [0x9050c8] */
        const unsigned t640 = cmpcc(t639, ldd(g + (uint32_t)(0x9050c8u)));
        /* 5dfead fnstsw ax */
        ax_sw = swbase | t640 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5dfeaf test ah, 0x5 */
        /* 5dfeb2 jp 0x5dfeed */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_5dfeed;
        }
        goto L_5dfeb4;
        L_5dfde2: COVX(0x5dfde2);
        /* 5dfde2 mov eax, dword ptr [0x1dd92b0] */
        eax = rd32(g + (uint32_t)(0x1dd92b0u));
        /* 5dfde7 fld dword ptr [eax] */
        const double t641 = (double)ldf(gp(g, eax));
        /* 5dfde9 mov ecx, dword ptr [esp + 0x6c] */
        ecx = rd32((gp(g, esp) + 0x6c));
        /* 5dfded fsub dword ptr [ecx] */
        X86C_RCSYNC();
        const double t642 = R(t641 - (double)ldf(gp(g, ecx)));
        /* 5dfdef add eax, 0x4 */
        const uint32_t t643 = (uint32_t)(eax + 0x4u);
        eax = t643;
        /* 5dfdf2 add ecx, 0x4 */
        const uint32_t t644 = (uint32_t)(ecx + 0x4u);
        ecx = t644;
        /* 5dfdf5 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t642);
        /* 5dfdf9 fld dword ptr [eax] */
        const double t645 = (double)ldf(gp(g, eax));
        /* 5dfdfb fsub dword ptr [ecx] */
        const double t646 = R(t645 - (double)ldf(gp(g, ecx)));
        /* 5dfdfd fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t646);
        /* 5dfe01 fld dword ptr [eax + 0x4] */
        const double t647 = (double)ldf((gp(g, eax) + 0x4));
        /* 5dfe04 fsub dword ptr [ecx + 0x4] */
        const double t648 = R(t647 - (double)ldf((gp(g, ecx) + 0x4)));
        /* 5dfe07 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t648);
        /* 5dfe0b call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dfe10u, 0, 0);
        /* 5dfe10 mov ecx, dword ptr [0x1aedcf0] */
        ecx = rd32(g + (uint32_t)(0x1aedcf0u));
        /* 5dfe16 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 5dfe1a fild dword ptr [esp + 0x10] */
        const double t649 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5dfe1e lea eax, [esp + 0x14] */
        eax = (uint32_t)(esp + 0x14u);
        /* 5dfe22 fmul qword ptr [0x904e90] */
        const double t650 = R(t649 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dfe28 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t650);
        /* 5dfe2c fld dword ptr [ecx + 0x40] */
        const double t651 = (double)ldf((gp(g, ecx) + 0x40));
        /* 5dfe2f fmul qword ptr [0x9050c8] */
        const double t652 = R(t651 * ldd(g + (uint32_t)(0x9050c8u)));
        /* 5dfe35 fadd qword ptr [0x904f78] */
        const double t653 = R(t652 + ldd(g + (uint32_t)(0x904f78u)));
        /* 5dfe3b fmul dword ptr [esp + 0xc] */
        const double t654 = R(t653 * (double)ldf((gp(g, esp) + 0xc)));
        /* 5dfe3f fstp qword ptr [esp + 0x70] */
        std_((gp(g, esp) + 0x70), t654);
        /* 5dfe43 call 0x77fc30 */
        CALL(sub_77fc30, 0x77fc30u, 0x5dfe48u, 0, 1);
        /* 5dfe48 fdivr qword ptr [esp + 0x70] */
        const double t655 = R(ldd((gp(g, esp) + 0x70)) / x[0]);
        /* 5dfe4c fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t655);
        /* 5dfe50 fld dword ptr [esp + 0xc] */
        const double t656 = (double)ldf((gp(g, esp) + 0xc));
        /* 5dfe54 fld st(0) */
        /* 5dfe56 fmul dword ptr [esp + 0x14] */
        const double t657 = R(t656 * (double)ldf((gp(g, esp) + 0x14)));
        /* 5dfe5a fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t657);
        /* 5dfe5e fld st(0) */
        /* 5dfe60 fmul dword ptr [esp + 0x18] */
        const double t658 = R(t656 * (double)ldf((gp(g, esp) + 0x18)));
        /* 5dfe64 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t658);
        /* 5dfe68 fmul dword ptr [esp + 0x1c] */
        const double t659 = R(t656 * (double)ldf((gp(g, esp) + 0x1c)));
        /* 5dfe6c fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t659);
        /* 5dfe70 fld dword ptr [esp + 0x20] */
        const double t660 = (double)ldf((gp(g, esp) + 0x20));
        /* 5dfe74 fadd dword ptr [esp + 0x14] */
        const double t661 = R(t660 + (double)ldf((gp(g, esp) + 0x14)));
        /* 5dfe78 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t661);
        /* 5dfe7c fld dword ptr [esp + 0x24] */
        const double t662 = (double)ldf((gp(g, esp) + 0x24));
        /* 5dfe80 fadd dword ptr [esp + 0x18] */
        const double t663 = R(t662 + (double)ldf((gp(g, esp) + 0x18)));
        /* 5dfe84 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t663);
        /* 5dfe88 fld dword ptr [esp + 0x1c] */
        const double t664 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5dfe8c fadd dword ptr [esp + 0x28] */
        const double t665 = R(t664 + (double)ldf((gp(g, esp) + 0x28)));
        /* 5dfe90 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t665);
        fl_z = t644 == 0; fl_s = ((int32_t)t644 < 0);
        goto L_5dfe94;
        L_5e0097: COVX(0x5e0097);
        /* 5e0097 cmp dword ptr [esp + 0x38], 0x0 */
        const uint32_t t666 = rd32((gp(g, esp) + 0x38));
        const uint32_t t667 = 0x0u;
        /* 5e009c fstp dword ptr [esp + 0x24] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x24), (float)x[0]);
        /* 5e00a0 jne 0x5e00b0 */
        if (t666 != t667) {
        fl_z = (uint32_t)t666 == (uint32_t)t667; fl_s = ((int32_t)(uint32_t)(t666 - t667) < 0);
        goto L_5e00b0;
        }
        fl_z = (uint32_t)t666 == (uint32_t)t667; fl_s = ((int32_t)(uint32_t)(t666 - t667) < 0);
        goto L_5e00a2;
        L_5e0025: COVX(0x5e0025);
        /* 5e0025 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 5e0027 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 5e002a mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 5e002d mov dword ptr [esp + 0x14], ecx */
        wr32((gp(g, esp) + 0x14), ecx);
        /* 5e0031 fld dword ptr [esp + 0x14] */
        const double t668 = (double)ldf((gp(g, esp) + 0x14));
        /* 5e0035 fld qword ptr [0x904e28] */
        const double t669 = ldd(g + (uint32_t)(0x904e28u));
        /* 5e003b mov dword ptr [esp + 0x18], edx */
        wr32((gp(g, esp) + 0x18), edx);
        /* 5e003f fmul st(1), st */
        X86C_RCSYNC();
        const double t670 = R(t668 * t669);
        /* 5e0041 mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 5e0045 fxch st(1) */
        /* 5e0047 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t670);
        /* 5e004b fld dword ptr [esp + 0x18] */
        const double t671 = (double)ldf((gp(g, esp) + 0x18));
        /* 5e004f fmul st, st(1) */
        const double t672 = R(t671 * t669);
        /* 5e0051 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t672);
        /* 5e0055 fmul dword ptr [esp + 0x1c] */
        const double t673 = R(t669 * (double)ldf((gp(g, esp) + 0x1c)));
        /* 5e0059 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t673);
        /* 5e005d fld dword ptr [esp + 0x14] */
        const double t674 = (double)ldf((gp(g, esp) + 0x14));
        /* 5e0061 fadd dword ptr [esp + 0x20] */
        const double t675 = R(t674 + (double)ldf((gp(g, esp) + 0x20)));
        /* 5e0065 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t675);
        /* 5e0069 fld dword ptr [esp + 0x18] */
        const double t676 = (double)ldf((gp(g, esp) + 0x18));
        /* 5e006d fadd dword ptr [esp + 0x24] */
        const double t677 = R(t676 + (double)ldf((gp(g, esp) + 0x24)));
        /* 5e0071 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t677);
        /* 5e0075 fld dword ptr [esp + 0x1c] */
        const double t678 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e0079 fadd dword ptr [esp + 0x28] */
        const double t679 = R(t678 + (double)ldf((gp(g, esp) + 0x28)));
        /* 5e007d fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t679);
        /* 5e0081 fld dword ptr [esp + 0x24] */
        const double t680 = (double)ldf((gp(g, esp) + 0x24));
        /* 5e0085 fadd qword ptr [0x905238] */
        const double t681 = R(t680 + ldd(g + (uint32_t)(0x905238u)));
        /* 5e008b jmp 0x5e0097 */
        { const double n0_ = t681; x[0] = n0_; }
        goto L_5e0097;
        L_5dfeed: COVX(0x5dfeed);
        /* 5dfeed fld dword ptr [esp + 0x40] */
        const double t682 = (double)ldf((gp(g, esp) + 0x40));
        /* 5dfef1 fld qword ptr [0x905bc8] */
        const double t683 = ldd(g + (uint32_t)(0x905bc8u));
        /* 5dfef7 fmul st(1), st */
        X86C_RCSYNC();
        const double t684 = R(t682 * t683);
        /* 5dfef9 fxch st(1) */
        /* 5dfefb fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t684);
        /* 5dfeff fld dword ptr [esp + 0x44] */
        const double t685 = (double)ldf((gp(g, esp) + 0x44));
        /* 5dff03 fmul st, st(1) */
        const double t686 = R(t685 * t683);
        { const double n0_ = t686; const double n1_ = t683; x[0] = n0_; x[1] = n1_; }
        goto L_5dff05;
        L_5dfeb4: COVX(0x5dfeb4);
        /* 5dfeb4 call 0x7a89d8 */
        X86C_RCSYNC();
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dfeb9u, 0, 0);
        /* 5dfeb9 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 5dfebd fild dword ptr [esp + 0x10] */
        const double t687 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5dfec1 fmul qword ptr [0x904e90] */
        const double t688 = R(t687 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dfec7 fmul qword ptr [0x904e98] */
        const double t689 = R(t688 * ldd(g + (uint32_t)(0x904e98u)));
        /* 5dfecd fadd qword ptr [0x904e28] */
        const double t690 = R(t689 + ldd(g + (uint32_t)(0x904e28u)));
        /* 5dfed3 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t690);
        /* 5dfed7 fld dword ptr [esp + 0x10] */
        const double t691 = (double)ldf((gp(g, esp) + 0x10));
        /* 5dfedb fld st(0) */
        /* 5dfedd fmul dword ptr [esp + 0x40] */
        const double t692 = R(t691 * (double)ldf((gp(g, esp) + 0x40)));
        /* 5dfee1 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t692);
        /* 5dfee5 fld st(0) */
        /* 5dfee7 fmul dword ptr [esp + 0x44] */
        const double t693 = R(t691 * (double)ldf((gp(g, esp) + 0x44)));
        /* 5dfeeb jmp 0x5dff05 */
        { const double n0_ = t693; const double n1_ = t691; x[0] = n0_; x[1] = n1_; }
        goto L_5dff05;
        L_5e00b0: COVX(0x5e00b0);
        /* 5e00b0 cmp dword ptr [esp + 0x3c], 0x0 */
        const uint32_t t694 = rd32((gp(g, esp) + 0x3c));
        const uint32_t t695 = 0x0u;
        /* 5e00b5 jl 0x5e01ea */
        if ((int32_t)t694 < (int32_t)t695) {
        fl_z = (uint32_t)t694 == (uint32_t)t695; fl_s = ((int32_t)(uint32_t)(t694 - t695) < 0);
        goto L_5e01ea;
        }
        fl_z = (uint32_t)t694 == (uint32_t)t695; fl_s = ((int32_t)(uint32_t)(t694 - t695) < 0);
        goto L_5e00bb;
        L_5e00a2: COVX(0x5e00a2);
        /* 5e00a2 fld dword ptr [esp + 0x24] */
        const double t696 = (double)ldf((gp(g, esp) + 0x24));
        /* 5e00a6 fmul qword ptr [0x9050c0] */
        X86C_RCSYNC();
        const double t697 = R(t696 * ldd(g + (uint32_t)(0x9050c0u)));
        /* 5e00ac fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t697);
        goto L_5e00b0;
        L_5dff05: COVX(0x5dff05);
        /* 5dff05 fstp dword ptr [esp + 0x44] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x44), (float)x[0]);
        /* 5dff09 fmul dword ptr [esp + 0x48] */
        const double t698 = R(x[1] * (double)ldf((gp(g, esp) + 0x48)));
        /* 5dff0d fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t698);
        /* 5dff11 fld dword ptr [esp + 0x20] */
        const double t699 = (double)ldf((gp(g, esp) + 0x20));
        /* 5dff15 fadd dword ptr [esp + 0x40] */
        const double t700 = R(t699 + (double)ldf((gp(g, esp) + 0x40)));
        /* 5dff19 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t700);
        /* 5dff1d fld dword ptr [esp + 0x24] */
        const double t701 = (double)ldf((gp(g, esp) + 0x24));
        /* 5dff21 fadd dword ptr [esp + 0x44] */
        const double t702 = R(t701 + (double)ldf((gp(g, esp) + 0x44)));
        /* 5dff25 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t702);
        /* 5dff29 fld dword ptr [esp + 0x28] */
        const double t703 = (double)ldf((gp(g, esp) + 0x28));
        /* 5dff2d fadd dword ptr [esp + 0x48] */
        const double t704 = R(t703 + (double)ldf((gp(g, esp) + 0x48)));
        /* 5dff31 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t704);
        /* 5dff35 call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dff3au, 0, 0);
        /* 5dff3a mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 5dff3e fild dword ptr [esp + 0x10] */
        const double t705 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5dff42 fmul qword ptr [0x904e90] */
        const double t706 = R(t705 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dff48 fcomp qword ptr [0x904e60] */
        const unsigned t707 = cmpcc(t706, ldd(g + (uint32_t)(0x904e60u)));
        /* 5dff4e fnstsw ax */
        ax_sw = swbase | t707 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5dff50 test ah, 0x5 */
        /* 5dff53 jp 0x5dff61 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_5dff61;
        }
        goto L_5dff55;
        L_5e01ea: COVX(0x5e01ea);
        /* 5e01ea mov eax, dword ptr [esp + 0x80] */
        eax = rd32((gp(g, esp) + 0x80));
        /* 5e01f1 mov ecx, dword ptr [esp + 0x38] */
        ecx = rd32((gp(g, esp) + 0x38));
        /* 5e01f5 neg eax */
        const uint32_t t708 = (uint32_t)(0u - eax);
        eax = t708;
        /* 5e01f7 sbb eax, eax */
        const uint32_t t709 = (uint32_t)(0u - (uint32_t)(t708 != 0u));
        eax = t709;
        /* 5e01f9 and eax, 0x64 */
        const uint32_t t710 = (uint32_t)(eax & 0x64u);
        eax = t710;
        /* 5e01fc push eax */
        const uint32_t t711 = eax;
        esp -= 4; wr32(gp(g, esp), t711);
        /* 5e01fd mov eax, dword ptr [esp + 0x70] */
        eax = rd32((gp(g, esp) + 0x70));
        /* 5e0201 push ecx */
        const uint32_t t712 = ecx;
        esp -= 4; wr32(gp(g, esp), t712);
        /* 5e0202 push esi */
        const uint32_t t713 = esi;
        esp -= 4; wr32(gp(g, esp), t713);
        /* 5e0203 push eax */
        const uint32_t t714 = eax;
        esp -= 4; wr32(gp(g, esp), t714);
        /* 5e0204 lea edx, [esp + 0x30] */
        edx = (uint32_t)(esp + 0x30u);
        /* 5e0208 push edx */
        const uint32_t t715 = edx;
        esp -= 4; wr32(gp(g, esp), t715);
        /* 5e0209 push esi */
        const uint32_t t716 = esi;
        esp -= 4; wr32(gp(g, esp), t716);
        /* 5e020a push eax */
        const uint32_t t717 = eax;
        esp -= 4; wr32(gp(g, esp), t717);
        /* 5e020b mov eax, dword ptr [esp + 0xa0] */
        eax = rd32((gp(g, esp) + 0xa0));
        /* 5e0212 push eax */
        const uint32_t t718 = eax;
        esp -= 4; wr32(gp(g, esp), t718);
        /* 5e0213 call 0x5e1300 */
        X86C_RCSYNC();
        CALL(sub_5e1300, 0x5e1300u, 0x5e0218u, 0, 0);
        /* 5e0218 add esp, 0x20 */
        const uint32_t t719 = (uint32_t)(esp + 0x20u);
        esp = t719;
        /* 5e021b call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5e0220u, 0, 0);
        /* 5e0220 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 5e0224 fild dword ptr [esp + 0x10] */
        const double t720 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5e0228 mov edi, 0x3 */
        edi = 0x3u;
        /* 5e022d fmul qword ptr [0x904e90] */
        const double t721 = R(t720 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5e0233 fcomp qword ptr [0x904e98] */
        const unsigned t722 = cmpcc(t721, ldd(g + (uint32_t)(0x904e98u)));
        /* 5e0239 fnstsw ax */
        ax_sw = swbase | t722 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e023b test ah, 0x41 */
        /* 5e023e je 0x5e0245 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_5e0245;
        }
        goto L_5e0240;
        L_5e00bb: COVX(0x5e00bb);
        /* 5e00bb mov eax, 0x14 */
        eax = 0x14u;
        /* 5e00c0 call 0x44d2d0 */
        X86C_RCSYNC();
        CALL(sub_44d2d0, 0x44d2d0u, 0x5e00c5u, 0, 0);
        /* 5e00c5 mov ebx, dword ptr [esp + 0x3c] */
        ebx = rd32((gp(g, esp) + 0x3c));
        /* 5e00c9 mov edi, dword ptr [4*ebx + 0x1dea6c0] */
        edi = rd32(g + (uint32_t)(4*ebx + 0x1dea6c0u));
        /* 5e00d0 mov ecx, dword ptr [edi + 0x2c] */
        ecx = rd32((gp(g, edi) + 0x2c));
        /* 5e00d3 mov edx, dword ptr [ecx + 0xc] */
        edx = rd32((gp(g, ecx) + 0xc));
        /* 5e00d6 mov eax, dword ptr [esp + 0x6c] */
        eax = rd32((gp(g, esp) + 0x6c));
        /* 5e00da fld dword ptr [eax] */
        const double t723 = (double)ldf(gp(g, eax));
        /* 5e00dc lea ecx, [edx + 0x8] */
        ecx = (uint32_t)(edx + 0x8u);
        /* 5e00df fsub dword ptr [ecx] */
        const double t724 = R(t723 - (double)ldf(gp(g, ecx)));
        /* 5e00e1 add eax, 0x4 */
        const uint32_t t725 = (uint32_t)(eax + 0x4u);
        eax = t725;
        /* 5e00e4 add ecx, 0x4 */
        const uint32_t t726 = (uint32_t)(ecx + 0x4u);
        ecx = t726;
        /* 5e00e7 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t724);
        /* 5e00eb fld dword ptr [eax] */
        const double t727 = (double)ldf(gp(g, eax));
        /* 5e00ed fsub dword ptr [ecx] */
        const double t728 = R(t727 - (double)ldf(gp(g, ecx)));
        /* 5e00ef fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t728);
        /* 5e00f3 fld dword ptr [eax + 0x4] */
        const double t729 = (double)ldf((gp(g, eax) + 0x4));
        /* 5e00f6 lea eax, [esp + 0x14] */
        eax = (uint32_t)(esp + 0x14u);
        /* 5e00fa fsub dword ptr [ecx + 0x4] */
        const double t730 = R(t729 - (double)ldf((gp(g, ecx) + 0x4)));
        /* 5e00fd fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t730);
        /* 5e0101 fld dword ptr [edx + 0x14] */
        const double t731 = (double)ldf((gp(g, edx) + 0x14));
        /* 5e0104 fadd qword ptr [0x905010] */
        const double t732 = R(t731 + ldd(g + (uint32_t)(0x905010u)));
        /* 5e010a fstp qword ptr [esp + 0x70] */
        std_((gp(g, esp) + 0x70), t732);
        /* 5e010e call 0x77fc30 */
        CALL(sub_77fc30, 0x77fc30u, 0x5e0113u, 0, 1);
        /* 5e0113 fdivr qword ptr [esp + 0x70] */
        const double t733 = R(ldd((gp(g, esp) + 0x70)) / x[0]);
        /* 5e0117 mov edx, dword ptr [edi + 0x2c] */
        edx = rd32((gp(g, edi) + 0x2c));
        /* 5e011a mov eax, dword ptr [edx + 0xc] */
        eax = rd32((gp(g, edx) + 0xc));
        /* 5e011d add eax, 0x8 */
        const uint32_t t734 = (uint32_t)(eax + 0x8u);
        eax = t734;
        /* 5e0120 add eax, 0x4 */
        const uint32_t t735 = (uint32_t)(eax + 0x4u);
        eax = t735;
        /* 5e0123 push 0x0 */
        const uint32_t t736 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t736);
        /* 5e0125 sub esp, 0x10 */
        const uint32_t t737 = (uint32_t)(esp - 0x10u);
        const uint32_t t738 = esp;
        esp = t737;
        /* 5e0128 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t733);
        /* 5e012c fld dword ptr [esp + 0x28] */
        const double t739 = (double)ldf((gp(g, esp) + 0x28));
        /* 5e0130 fld dword ptr [esp + 0x24] */
        const double t740 = (double)ldf((gp(g, esp) + 0x24));
        /* 5e0134 fld st(0) */
        /* 5e0136 fmulp st(2), st */
        const double t741 = R(t739 * t740);
        /* 5e0138 fxch st(1) */
        /* 5e013a fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t741);
        /* 5e013e fld dword ptr [esp + 0x2c] */
        const double t742 = (double)ldf((gp(g, esp) + 0x2c));
        /* 5e0142 fmul st, st(1) */
        const double t743 = R(t742 * t740);
        /* 5e0144 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t743);
        /* 5e0148 fmul dword ptr [esp + 0x30] */
        const double t744 = R(t740 * (double)ldf((gp(g, esp) + 0x30)));
        /* 5e014c fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t744);
        /* 5e0150 fld dword ptr [esp + 0x28] */
        const double t745 = (double)ldf((gp(g, esp) + 0x28));
        /* 5e0154 fadd dword ptr [eax - 0x4] */
        const double t746 = R(t745 + (double)ldf((gp(g, eax) - 0x4)));
        /* 5e0157 fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t746);
        /* 5e015b fld dword ptr [esp + 0x2c] */
        const double t747 = (double)ldf((gp(g, esp) + 0x2c));
        /* 5e015f fadd dword ptr [eax] */
        const double t748 = R(t747 + (double)ldf(gp(g, eax)));
        /* 5e0161 fstp dword ptr [esp + 0x74] */
        stf((gp(g, esp) + 0x74), (float)t748);
        /* 5e0165 fld dword ptr [eax + 0x4] */
        const double t749 = (double)ldf((gp(g, eax) + 0x4));
        /* 5e0168 fadd dword ptr [esp + 0x30] */
        const double t750 = R(t749 + (double)ldf((gp(g, esp) + 0x30)));
        /* 5e016c fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t750);
        /* 5e0170 fld dword ptr [0x8ac158] */
        const double t751 = (double)ldf(g + (uint32_t)(0x8ac158u));
        /* 5e0176 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t751);
        /* 5e017a fld dword ptr [esp + 0x78] */
        const double t752 = (double)ldf((gp(g, esp) + 0x78));
        /* 5e017e fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t752);
        /* 5e0182 fld dword ptr [esp + 0x74] */
        const double t753 = (double)ldf((gp(g, esp) + 0x74));
        /* 5e0186 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t753);
        /* 5e018a fld dword ptr [esp + 0x70] */
        const double t754 = (double)ldf((gp(g, esp) + 0x70));
        /* 5e018e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t754);
        /* 5e0191 call 0x6deec0 */
        CALL(sub_6deec0, 0x6deec0u, 0x5e0196u, 0, 0);
        /* 5e0196 mov eax, dword ptr [4*ebx + 0x1dea6e0] */
        eax = rd32(g + (uint32_t)(4*ebx + 0x1dea6e0u));
        /* 5e019d mov eax, dword ptr [eax + 0x38] */
        eax = rd32((gp(g, eax) + 0x38));
        /* 5e01a0 fld dword ptr [eax + 0x8] */
        const double t755 = (double)ldf((gp(g, eax) + 0x8));
        /* 5e01a3 add esp, 0x8 */
        const uint32_t t756 = (uint32_t)(esp + 0x8u);
        esp = t756;
        /* 5e01a6 fld qword ptr [0x905230] */
        const double t757 = ldd(g + (uint32_t)(0x905230u));
        /* 5e01ac fmul st(1), st */
        const double t758 = R(t755 * t757);
        /* 5e01ae fxch st(1) */
        /* 5e01b0 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t758);
        /* 5e01b4 fld dword ptr [esp + 0x1c] */
        const double t759 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e01b8 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t759);
        /* 5e01bc fld dword ptr [eax + 0x4] */
        const double t760 = (double)ldf((gp(g, eax) + 0x4));
        /* 5e01bf fmul st, st(1) */
        const double t761 = R(t760 * t757);
        /* 5e01c1 fadd qword ptr [0x905268] */
        const double t762 = R(t761 + ldd(g + (uint32_t)(0x905268u)));
        /* 5e01c7 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t762);
        /* 5e01cb fld dword ptr [esp + 0x1c] */
        const double t763 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e01cf fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t763);
        /* 5e01d3 fmul dword ptr [eax] */
        const double t764 = R(t757 * (double)ldf(gp(g, eax)));
        /* 5e01d5 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t764);
        /* 5e01d9 fld dword ptr [esp + 0x1c] */
        const double t765 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e01dd fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t765);
        /* 5e01e0 mov ecx, ebx */
        ecx = ebx;
        /* 5e01e2 call 0x46c020 */
        CALL(sub_46c020, 0x46c020u, 0x5e01e7u, 0, 0);
        /* 5e01e7 add esp, 0xc */
        const uint32_t t766 = (uint32_t)(esp + 0xcu);
        esp = t766;
        fl_z = t766 == 0; fl_s = ((int32_t)t766 < 0);
        goto L_5e01ea;
        L_5dff61: COVX(0x5dff61);
        /* 5dff61 call 0x7a89d8 */
        X86C_RCSYNC();
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dff66u, 0, 0);
        /* 5dff66 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 5dff6a fild dword ptr [esp + 0x10] */
        const double t767 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5dff6e fmul qword ptr [0x904e90] */
        const double t768 = R(t767 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dff74 fadd qword ptr [0x904e60] */
        const double t769 = R(t768 + ldd(g + (uint32_t)(0x904e60u)));
        /* 5dff7a fadd dword ptr [esp + 0x24] */
        const double t770 = R(t769 + (double)ldf((gp(g, esp) + 0x24)));
        { const double n0_ = t770; x[0] = n0_; }
        goto L_5dff7e;
        L_5dff55: COVX(0x5dff55);
        /* 5dff55 fld dword ptr [esp + 0x24] */
        const double t771 = (double)ldf((gp(g, esp) + 0x24));
        /* 5dff59 fadd qword ptr [0x9074c8] */
        X86C_RCSYNC();
        const double t772 = R(t771 + ldd(g + (uint32_t)(0x9074c8u)));
        /* 5dff5f jmp 0x5dff7e */
        { const double n0_ = t772; x[0] = n0_; }
        goto L_5dff7e;
        L_5e0245: COVX(0x5e0245);
        /* 5e0245 mov ecx, dword ptr [0x1aedcf4] */
        ecx = rd32(g + (uint32_t)(0x1aedcf4u));
        /* 5e024b mov esi, dword ptr [esp + 0x6c] */
        esi = rd32((gp(g, esp) + 0x6c));
        /* 5e024f mov eax, 0xaaaaaaab */
        eax = 0xaaaaaaabu;
        /* 5e0254 mul ecx */
        const uint64_t t773 = (uint64_t)eax * ecx;
        eax = (uint32_t)t773; edx = (uint32_t)((uint64_t)t773 >> 32);
        /* 5e0256 movzx eax, word ptr [0x10d9504] */
        eax = rd16z(g + (uint32_t)(0x10d9504u));
        /* 5e025d shr edx, 0x2 */
        const uint32_t t774 = (uint32_t)(edx >> 2);
        edx = t774;
        /* 5e0260 lea edx, [edx + 2*edx] */
        edx = (uint32_t)(edx + 2*edx);
        /* 5e0263 mov ebx, ecx */
        ebx = ecx;
        /* 5e0265 add edx, edx */
        const uint32_t t775 = (uint32_t)(edx + edx);
        edx = t775;
        /* 5e0267 push 0x50 */
        const uint32_t t776 = 0x50u;
        esp -= 4; wr32(gp(g, esp), t776);
        /* 5e0269 sub ebx, edx */
        const uint32_t t777 = (uint32_t)(ebx - edx);
        const uint32_t t778 = ebx;
        ebx = t777;
        /* 5e026b push eax */
        const uint32_t t779 = eax;
        esp -= 4; wr32(gp(g, esp), t779);
        /* 5e026c inc ecx */
        const uint32_t t780 = (uint32_t)(ecx + 1u);
        ecx = t780;
        /* 5e026d add ebx, 0x5dea20 */
        const uint32_t t781 = (uint32_t)(ebx + 0x5dea20u);
        ebx = t781;
        /* 5e0273 push 0x0 */
        const uint32_t t782 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t782);
        /* 5e0275 mov dword ptr [0x1aedcf4], ecx */
        wr32(g + (uint32_t)(0x1aedcf4u), ecx);
        /* 5e027b call 0x437590 */
        X86C_RCSYNC();
        CALL(sub_437590, 0x437590u, 0x5e0280u, 0, 0);
        /* 5e0280 mov eax, dword ptr [esp + 0x64] */
        eax = rd32((gp(g, esp) + 0x64));
        /* 5e0284 xor edx, edx */
        edx = 0u;
        /* 5e0286 add esp, 0xc */
        const uint32_t t783 = (uint32_t)(esp + 0xcu);
        esp = t783;
        /* 5e0289 mov dword ptr [eax + 0x14], edx */
        wr32((gp(g, eax) + 0x14), edx);
        /* 5e028c mov dword ptr [eax + 0x20], edx */
        wr32((gp(g, eax) + 0x20), edx);
        /* 5e028f cmp dword ptr [0x1aedcec], edx */
        const uint32_t t784 = rd32(g + (uint32_t)(0x1aedcecu));
        const uint32_t t785 = edx;
        /* 5e0295 jne 0x5e02af */
        if (t784 != t785) {
        fl_z = (uint32_t)t784 == (uint32_t)t785; fl_s = ((int32_t)(uint32_t)(t784 - t785) < 0);
        goto L_5e02af;
        }
        fl_z = (uint32_t)t784 == (uint32_t)t785; fl_s = ((int32_t)(uint32_t)(t784 - t785) < 0);
        goto L_5e0297;
        L_5e0240: COVX(0x5e0240);
        /* 5e0240 mov edi, 0x4 */
        edi = 0x4u;
        goto L_5e0245;
        L_5dff7e: COVX(0x5dff7e);
        /* 5dff7e fstp dword ptr [esp + 0x24] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x24), (float)x[0]);
        /* 5dff82 call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dff87u, 0, 0);
        /* 5dff87 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 5dff8b fild dword ptr [esp + 0x10] */
        const double t786 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5dff8f fmul qword ptr [0x904e90] */
        const double t787 = R(t786 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dff95 fsub qword ptr [0x904e98] */
        const double t788 = R(t787 - ldd(g + (uint32_t)(0x904e98u)));
        /* 5dff9b fadd st(0), st */
        const double t789 = R(t788 + t788);
        /* 5dff9d fadd dword ptr [esp + 0x20] */
        const double t790 = R(t789 + (double)ldf((gp(g, esp) + 0x20)));
        /* 5dffa1 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t790);
        /* 5dffa5 call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dffaau, 0, 0);
        /* 5dffaa mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 5dffae fild dword ptr [esp + 0x10] */
        const double t791 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5dffb2 fmul qword ptr [0x904e90] */
        const double t792 = R(t791 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dffb8 fsub qword ptr [0x904e98] */
        const double t793 = R(t792 - ldd(g + (uint32_t)(0x904e98u)));
        /* 5dffbe fadd st(0), st */
        const double t794 = R(t793 + t793);
        /* 5dffc0 fadd dword ptr [esp + 0x24] */
        const double t795 = R(t794 + (double)ldf((gp(g, esp) + 0x24)));
        /* 5dffc4 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t795);
        /* 5dffc8 call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x5dffcdu, 0, 0);
        /* 5dffcd mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 5dffd1 fild dword ptr [esp + 0x10] */
        const double t796 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5dffd5 fmul qword ptr [0x904e90] */
        const double t797 = R(t796 * ldd(g + (uint32_t)(0x904e90u)));
        /* 5dffdb fsub qword ptr [0x904e98] */
        const double t798 = R(t797 - ldd(g + (uint32_t)(0x904e98u)));
        /* 5dffe1 fadd st(0), st */
        const double t799 = R(t798 + t798);
        /* 5dffe3 fadd dword ptr [esp + 0x28] */
        const double t800 = R(t799 + (double)ldf((gp(g, esp) + 0x28)));
        /* 5dffe7 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t800);
        /* 5dffeb fld dword ptr [esp + 0x20] */
        const double t801 = (double)ldf((gp(g, esp) + 0x20));
        /* 5dffef fadd dword ptr [esp + 0x5c] */
        const double t802 = R(t801 + (double)ldf((gp(g, esp) + 0x5c)));
        /* 5dfff3 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t802);
        /* 5dfff7 fld dword ptr [esp + 0x24] */
        const double t803 = (double)ldf((gp(g, esp) + 0x24));
        /* 5dfffb fadd dword ptr [esp + 0x60] */
        const double t804 = R(t803 + (double)ldf((gp(g, esp) + 0x60)));
        /* 5dffff fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t804);
        /* 5e0003 fld dword ptr [esp + 0x28] */
        const double t805 = (double)ldf((gp(g, esp) + 0x28));
        /* 5e0007 fadd dword ptr [esp + 0x64] */
        const double t806 = R(t805 + (double)ldf((gp(g, esp) + 0x64)));
        /* 5e000b fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t806);
        /* 5e000f jmp 0x5e00b0 */
        goto L_5e00b0;
        L_5e02af: COVX(0x5e02af);
        /* 5e02af fld dword ptr [0x145d484] */
        const double t807 = (double)ldf(g + (uint32_t)(0x145d484u));
        /* 5e02b5 mov ebx, dword ptr [esp + 0x6c] */
        ebx = rd32((gp(g, esp) + 0x6c));
        /* 5e02b9 sub esp, 0x8 */
        const uint32_t t808 = (uint32_t)(esp - 0x8u);
        const uint32_t t809 = esp;
        esp = t808;
        /* 5e02bc fstp dword ptr [esp + 0x4] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x4), (float)t807);
        /* 5e02c0 mov dword ptr [eax + 0x10], 0x46f720 */
        wr32((gp(g, eax) + 0x10), 0x46f720u);
        /* 5e02c7 fld dword ptr [0x109e030] */
        const double t810 = (double)ldf(g + (uint32_t)(0x109e030u));
        /* 5e02cd fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t810);
        /* 5e02d0 call 0x6f0410 */
        CALL(sub_6f0410, 0x6f0410u, 0x5e02d5u, 0, 0);
        /* 5e02d5 add esp, 0x8 */
        const uint32_t t811 = (uint32_t)(esp + 0x8u);
        esp = t811;
        /* 5e02d8 pop edi */
        const uint32_t t812 = rd32(gp(g, esp));
        esp += 4;
        edi = t812;
        /* 5e02d9 pop esi */
        const uint32_t t813 = rd32(gp(g, esp));
        esp += 4;
        esi = t813;
        /* 5e02da pop ebx */
        const uint32_t t814 = rd32(gp(g, esp));
        esp += 4;
        ebx = t814;
        /* 5e02db mov ecx, dword ptr [esp + 0xa0] */
        ecx = rd32((gp(g, esp) + 0xa0));
        /* 5e02e2 xor ecx, esp */
        const uint32_t t815 = (uint32_t)(ecx ^ esp);
        ecx = t815;
        /* 5e02e4 call 0x7a597f */
        CALL(sub_7a597f, 0x7a597fu, 0x5e02e9u, 0, 0);
        /* 5e02e9 mov esp, ebp */
        esp = ebp;
        /* 5e02eb pop ebp */
        const uint32_t t816 = rd32(gp(g, esp));
        esp += 4;
        ebp = t816;
        /* 5e02ec ret  */
        esp += 4;
        goto out;
        L_5e0297: COVX(0x5e0297);
        /* 5e0297 mov ecx, dword ptr [eax + 0x30] */
        ecx = rd32((gp(g, eax) + 0x30));
        /* 5e029a cmp ecx, edx */
        const uint32_t t817 = ecx;
        const uint32_t t818 = edx;
        /* 5e029c je 0x5e02af */
        if (t817 == t818) {
        fl_z = (uint32_t)t817 == (uint32_t)t818; fl_s = ((int32_t)(uint32_t)(t817 - t818) < 0);
        goto L_5e02af;
        }
        fl_z = (uint32_t)t817 == (uint32_t)t818; fl_s = ((int32_t)(uint32_t)(t817 - t818) < 0);
        goto L_5e029e;
        L_5e029e: COVX(0x5e029e);
        /* 5e029e mov edx, 0x7fff */
        edx = 0x7fffu;
        /* 5e02a3 and word ptr [ecx + 0x2], dx */
        const uint32_t t819 = (uint32_t)(rd16z((gp(g, ecx) + 0x2)) & (edx & 0xFFFFu));
        wr16((gp(g, ecx) + 0x2), t819);
        /* 5e02a7 mov ecx, dword ptr [eax + 0x30] */
        ecx = rd32((gp(g, eax) + 0x30));
        /* 5e02aa and word ptr [ecx + 0x2], -0x2 */
        const uint32_t t820 = (uint32_t)(rd16z((gp(g, ecx) + 0x2)) & 0xfffffffeu);
        wr16((gp(g, ecx) + 0x2), t820);
        fl_z = t820 == 0; fl_s = ((int32_t)t820 < 0);
        goto L_5e02af;
    
out:
    X86C_EPILOGUE
}
#if !defined(__arm__)
#include <stdio.h>
#include <stdlib.h>
/* host research (SA2V_CARLOG=file): one C line per 0x5DEA20 call (task, Data1 pos after the call) and one T line per
 * new FrameCount (camera point 0x1DCFF0C, player Data1 pos); docs/CAR_STUTTER.md */
static FILE *carlog; static int carlog_init; static uint32_t carlog_fc = 0xffffffffu;
static void carlog_pre(u8 *g, uint32_t task, uint32_t *d1out, u8 *s) {
    if (!carlog_init) { carlog_init = 1; const char *f = getenv("SA2V_CARLOG"); if (f) carlog = fopen(f, "w"); }
    (void)s; (void)task; (void)d1out; (void)g;
}
#endif
static __attribute__((noinline, cold)) void body_5dea20_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_5dea20(s, g, SELF, 0); }
void *sub_5dea20(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5DEA20U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
#if !defined(__arm__)
    if (!carlog_init) carlog_pre(g, 0, 0, s);
    const uint32_t task = carlog ? rd32(g + rd32(s + N_ESP) + 4) : 0;
#endif
    if (__builtin_expect(pc24(s), 1)) body_5dea20(s, g, SELF, 1); else body_5dea20_pc53(s, g, SELF);
#if !defined(__arm__)
    if (carlog) {
        const uint32_t fc = rd32(g + 0x0174B03Cu);
        if (fc != carlog_fc) {
            carlog_fc = fc;
            const uint32_t mc = rd32(g + 0x01DEA6E0u), pd = mc ? rd32(g + mc + 0x34) : 0;
            float cam[3], pl[3] = {0, 0, 0}; memcpy(cam, g + 0x01DCFF0Cu, 12); if (pd) memcpy(pl, g + pd + 0x14, 12);
            fprintf(carlog, "T %u cam %.3f %.3f %.3f pl %.3f %.3f %.3f\n", fc, cam[0], cam[1], cam[2], pl[0], pl[1], pl[2]);
        }
        const uint32_t d1 = rd32(g + task + 0x34); float p[3] = {0, 0, 0}; if (d1) memcpy(p, g + d1 + 0x14, 12);
        fprintf(carlog, "C %u %x %.3f %.3f %.3f\n", fc, task, p[0], p[1], p[2]);
    }
#endif
    sa2v_native_logic4_calls[0]++;
    return memory;
}
