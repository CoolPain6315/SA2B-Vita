/* sa2v_native_disp4.c: bit-identical x86c natives (recursive true tail-append) for Neutral Garden, Actual Chao Race, Dry Lagoon, Security Hall, City Escape (neon52). */
#include <stdint.h>
#include <string.h>
#include <math.h>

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
static inline void wr64(u8 *p, uint64_t v) { memcpy(p, &v, 8); }
static inline uint64_t fist64_d4(double v, uint16_t cw) {
    if (v != v) return 0x8000000000000000ull;
    const unsigned rc = (cw >> 10) & 3u;
    double r = rc == 0u ? nearbyint(v) : rc == 1u ? floor(v) : rc == 2u ? ceil(v) : trunc(v);
    if (r >= 9223372036854775808.0 || r < -9223372036854775808.0) return 0x8000000000000000ull;
    return (uint64_t)(int64_t)r;
}
#define X86C_FIST64(v) fist64_d4((v), cw_)

gfn sub_41b1f0, sub_41e650, sub_41fde0, sub_426420, sub_426cc0, sub_426e40, sub_4273b0, sub_427470, sub_4274e0, sub_4275b0, sub_427680, sub_429000, sub_4292e0, sub_4293b0, sub_429710, sub_42a870, sub_42aab0, sub_42ac30, sub_42b530, sub_42b5a0, sub_42d340, sub_42e6c0, sub_42eb30, sub_42ed30, sub_437260, sub_437590, sub_44b770, sub_47e750, sub_486240, sub_487060, sub_488c80, sub_534670, sub_536ba0, sub_536be0, sub_53e020, sub_540b60, sub_54aac0, sub_54ff80, sub_5501a0, sub_550640, sub_55cc40, sub_55ccc0, sub_55d150, sub_55d230, sub_55d310, sub_57cd50, sub_57e060, sub_597570, sub_5980e0, sub_5dd5b0, sub_6368b0, sub_636b90, sub_6ba760, sub_6cb070, sub_6def70, sub_6e8970, sub_6edc30, sub_754ea0, sub_77d0b0, sub_77def0, sub_77f3a0, sub_77fb00, sub_77fba0, sub_77fbd0, sub_77fc30, sub_77fe10, sub_7802b0, sub_780720, sub_781370, sub_793f90, sub_7a597f, sub_7a62f0, sub_7a89d8, sub_8287c0, sub_859b6a, sub_86bf10;

static inline __attribute__((always_inline)) void body_57e060(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_57e060: COVX(0x57e060);
    /* 57e060 push ebp */
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    /* 57e061 mov ebp, esp */
    ebp = esp;
    /* 57e063 and esp, -0x8 */
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    /* 57e066 sub esp, 0x3c */
    const uint32_t t2 = (uint32_t)(esp - 0x3cu);
    const uint32_t t3 = esp;
    esp = t2;
    /* 57e069 mov eax, dword ptr [ebp + 0x8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 57e06c push ebx */
    const uint32_t t4 = ebx;
    esp -= 4; wr32(g + esp, t4);
    /* 57e06d mov ebx, dword ptr [eax + 0x34] */
    ebx = rd32(g + (uint32_t)(eax + 0x34u));
    /* 57e070 mov eax, dword ptr [eax + 0x40] */
    eax = rd32(g + (uint32_t)(eax + 0x40u));
    /* 57e073 mov ecx, dword ptr [eax + 0x1c] */
    ecx = rd32(g + (uint32_t)(eax + 0x1cu));
    /* 57e076 push esi */
    const uint32_t t5 = esi;
    esp -= 4; wr32(g + esp, t5);
    /* 57e077 push edi */
    const uint32_t t6 = edi;
    esp -= 4; wr32(g + esp, t6);
    /* 57e078 mov dword ptr [esp + 0x14], eax */
    wr32(g + (uint32_t)(esp + 0x14u), eax);
    /* 57e07c call 0x42aab0 */
    CALL(sub_42aab0, 0x42aab0u, 0x57e081u, 0, 1);
    /* 57e081 fmul qword ptr [0x9050d8] */
    const double t7 = R(x[0] * ldd(g + (uint32_t)(0x9050d8u)));
    /* 57e087 cmp dword ptr [0x134046c], 0x3 */
    const uint32_t t8 = rd32(g + (uint32_t)(0x134046cu));
    const uint32_t t9 = 0x3u;
    /* 57e08e mov eax, dword ptr [0x123f064] */
    eax = rd32(g + (uint32_t)(0x123f064u));
    /* 57e093 fadd qword ptr [0x904dc0] */
    const double t10 = R(t7 + ldd(g + (uint32_t)(0x904dc0u)));
    /* 57e099 mov ecx, dword ptr [0x2670544] */
    ecx = rd32(g + (uint32_t)(0x2670544u));
    /* 57e09f mov dword ptr [ecx + 0x20], eax */
    wr32(g + (uint32_t)(ecx + 0x20u), eax);
    /* 57e0a2 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t10);
    /* 57e0a6 fld dword ptr [esp + 0xc] */
    const double t11 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 57e0aa fsubr qword ptr [0x904f78] */
    const double t12 = R(ldd(g + (uint32_t)(0x904f78u)) - t11);
    /* 57e0b0 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t12);
    /* 57e0b4 je 0x57e0be */
    if (t8 == t9) {
    fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
    goto L_57e0be;
    }
    fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
    goto L_57e0b6;
    L_57e0be: COVX(0x57e0be);
    /* 57e0be fld dword ptr [0x905750] */
    const double t13 = (double)ldf(g + (uint32_t)(0x905750u));
    { const double n0_ = t13; x[0] = n0_; }
    goto L_57e0c4;
    L_57e0b6: COVX(0x57e0b6);
    /* 57e0b6 fld dword ptr [0x8af048] */
    const double t14 = (double)ldf(g + (uint32_t)(0x8af048u));
    /* 57e0bc jmp 0x57e0c4 */
    { const double n0_ = t14; x[0] = n0_; }
    goto L_57e0c4;
    L_57e0c4: COVX(0x57e0c4);
    /* 57e0c4 fst dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)x[0]);
    /* 57e0c8 mov ecx, 0x8 */
    ecx = 0x8u;
    /* 57e0cd fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)x[0]);
    /* 57e0d1 lea esi, [esp + 0x18] */
    esi = (uint32_t)(esp + 0x18u);
    /* 57e0d5 fld dword ptr [0x165dfd4] */
    const double t15 = (double)ldf(g + (uint32_t)(0x165dfd4u));
    /* 57e0db mov edi, 0x1de43c0 */
    edi = 0x1de43c0u;
    /* 57e0e0 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t15);
    /* 57e0e4 mov eax, 0xa */
    eax = 0xau;
    /* 57e0e9 fld dword ptr [0x8ae548] */
    const double t16 = (double)ldf(g + (uint32_t)(0x8ae548u));
    /* 57e0ef fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t16);
    /* 57e0f3 fld dword ptr [0xdf23f4] */
    const double t17 = (double)ldf(g + (uint32_t)(0xdf23f4u));
    /* 57e0f9 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t17);
    /* 57e0fd fld1  */
    /* 57e0ff fst dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)1.0);
    /* 57e103 fst dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)1.0);
    /* 57e107 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)1.0);
    /* 57e10b rep movsd dword ptr es:[edi], dword ptr [esi] */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 57e10d call 0x487060 */
    CALL(sub_487060, 0x487060u, 0x57e112u, 0, 0);
    /* 57e112 mov eax, dword ptr [0x134046c] */
    eax = rd32(g + (uint32_t)(0x134046cu));
    /* 57e117 or dword ptr [0x25f02d8], 0x2400 */
    const uint32_t t18 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x2400u);
    wr32(g + (uint32_t)(0x25f02d8u), t18);
    /* 57e121 fld dword ptr [0x8af004] */
    const double t19 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 57e127 sub eax, 0x1 */
    const uint32_t t20 = (uint32_t)(eax - 0x1u);
    const uint32_t t21 = eax;
    eax = t20;
    /* 57e12a je 0x57e199 */
    if (t20 == 0) {
    { const double n0_ = t19; x[0] = n0_; }
    fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
    goto L_57e199;
    }
    { const double n0_ = t19; x[0] = n0_; }
    fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
    goto L_57e12c;
    L_57e199: COVX(0x57e199);
    /* 57e199 fld dword ptr [ebx + 0x14] */
    const double t22 = (double)ldf(g + (uint32_t)(ebx + 0x14u));
    /* 57e19c xor eax, eax */
    eax = 0u;
    /* 57e19e fld qword ptr [0x9052d8] */
    const double t23 = ldd(g + (uint32_t)(0x9052d8u));
    /* 57e1a4 mov dword ptr [0x1dbd478], eax */
    wr32(g + (uint32_t)(0x1dbd478u), eax);
    /* 57e1a9 fadd st(1), st */
    const double t24 = R(t22 + t23);
    /* 57e1ab mov dword ptr [0x1dbd470], eax */
    wr32(g + (uint32_t)(0x1dbd470u), eax);
    /* 57e1b0 fxch st(1) */
    /* 57e1b2 fstp dword ptr [0x1dbd480] */
    stf(g + (uint32_t)(0x1dbd480u), (float)t24);
    /* 57e1b8 fld dword ptr [ebx + 0x18] */
    const double t25 = (double)ldf(g + (uint32_t)(ebx + 0x18u));
    /* 57e1bb fadd qword ptr [0x907ea8] */
    const double t26 = R(t25 + ldd(g + (uint32_t)(0x907ea8u)));
    /* 57e1c1 fstp dword ptr [0x1dbd484] */
    stf(g + (uint32_t)(0x1dbd484u), (float)t26);
    /* 57e1c7 fadd dword ptr [ebx + 0x1c] */
    const double t27 = R(t23 + (double)ldf(g + (uint32_t)(ebx + 0x1cu)));
    /* 57e1ca fstp dword ptr [0x1dbd488] */
    stf(g + (uint32_t)(0x1dbd488u), (float)t27);
    /* 57e1d0 fld dword ptr [0x907ea4] */
    const double t28 = (double)ldf(g + (uint32_t)(0x907ea4u));
    /* 57e1d6 fst dword ptr [0x1dbd498] */
    stf(g + (uint32_t)(0x1dbd498u), (float)t28);
    /* 57e1dc fst dword ptr [0x1dbd494] */
    stf(g + (uint32_t)(0x1dbd494u), (float)t28);
    /* 57e1e2 fstp dword ptr [0x1dbd490] */
    stf(g + (uint32_t)(0x1dbd490u), (float)t28);
    /* 57e1e8 fadd dword ptr [0x907e9c] */
    const double t29 = R(x[0] + (double)ldf(g + (uint32_t)(0x907e9cu)));
    /* 57e1ee call 0x8287c0 */
    { const double n0_ = t29; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x57e1f3u, 1, 0);
    /* 57e1f3 mov dword ptr [0x1dbd474], eax */
    wr32(g + (uint32_t)(0x1dbd474u), eax);
    /* 57e1f8 jmp 0x57e1fc */
    fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
    goto L_57e1fc;
    L_57e12c: COVX(0x57e12c);
    /* 57e12c sub eax, 0x1 */
    const uint32_t t30 = (uint32_t)(eax - 0x1u);
    const uint32_t t31 = eax;
    eax = t30;
    /* 57e12f je 0x57e199 */
    if (t30 == 0) {
    fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
    goto L_57e199;
    }
    fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
    goto L_57e131;
    L_57e1fc: COVX(0x57e1fc);
    /* 57e1fc mov edx, dword ptr [0x1aed320] */
    edx = rd32(g + (uint32_t)(0x1aed320u));
    /* 57e202 mov ecx, dword ptr [0x1dbd490] */
    ecx = rd32(g + (uint32_t)(0x1dbd490u));
    /* 57e208 push 0x1 */
    const uint32_t t32 = 0x1u;
    esp -= 4; wr32(g + esp, t32);
    /* 57e20a push edx */
    const uint32_t t33 = edx;
    esp -= 4; wr32(g + esp, t33);
    /* 57e20b mov edx, dword ptr [0x1dbd494] */
    edx = rd32(g + (uint32_t)(0x1dbd494u));
    /* 57e211 sub esp, 0xc */
    const uint32_t t34 = (uint32_t)(esp - 0xcu);
    const uint32_t t35 = esp;
    esp = t34;
    /* 57e214 mov eax, esp */
    eax = esp;
    /* 57e216 mov dword ptr [eax], ecx */
    wr32(g + (uint32_t)(eax), ecx);
    /* 57e218 mov ecx, dword ptr [0x1dbd498] */
    ecx = rd32(g + (uint32_t)(0x1dbd498u));
    /* 57e21e mov dword ptr [eax + 0x4], edx */
    wr32(g + (uint32_t)(eax + 0x4u), edx);
    /* 57e221 mov edx, dword ptr [0x1dbd470] */
    edx = rd32(g + (uint32_t)(0x1dbd470u));
    /* 57e227 mov dword ptr [eax + 0x8], ecx */
    wr32(g + (uint32_t)(eax + 0x8u), ecx);
    /* 57e22a mov ecx, dword ptr [0x1dbd474] */
    ecx = rd32(g + (uint32_t)(0x1dbd474u));
    /* 57e230 sub esp, 0xc */
    const uint32_t t36 = (uint32_t)(esp - 0xcu);
    const uint32_t t37 = esp;
    esp = t36;
    /* 57e233 mov eax, esp */
    eax = esp;
    /* 57e235 mov dword ptr [eax], edx */
    wr32(g + (uint32_t)(eax), edx);
    /* 57e237 mov edx, dword ptr [0x1dbd478] */
    edx = rd32(g + (uint32_t)(0x1dbd478u));
    /* 57e23d mov dword ptr [eax + 0x4], ecx */
    wr32(g + (uint32_t)(eax + 0x4u), ecx);
    /* 57e240 mov ecx, dword ptr [0x1dbd480] */
    ecx = rd32(g + (uint32_t)(0x1dbd480u));
    /* 57e246 mov dword ptr [eax + 0x8], edx */
    wr32(g + (uint32_t)(eax + 0x8u), edx);
    /* 57e249 mov edx, dword ptr [0x1dbd484] */
    edx = rd32(g + (uint32_t)(0x1dbd484u));
    /* 57e24f sub esp, 0xc */
    const uint32_t t38 = (uint32_t)(esp - 0xcu);
    const uint32_t t39 = esp;
    esp = t38;
    /* 57e252 mov eax, esp */
    eax = esp;
    /* 57e254 mov dword ptr [eax], ecx */
    wr32(g + (uint32_t)(eax), ecx);
    /* 57e256 mov ecx, dword ptr [0x1dbd488] */
    ecx = rd32(g + (uint32_t)(0x1dbd488u));
    /* 57e25c mov dword ptr [eax + 0x4], edx */
    wr32(g + (uint32_t)(eax + 0x4u), edx);
    /* 57e25f mov dword ptr [eax + 0x8], ecx */
    wr32(g + (uint32_t)(eax + 0x8u), ecx);
    /* 57e262 call 0x41e650 */
    CALL(sub_41e650, 0x41e650u, 0x57e267u, 0, 0);
    /* 57e267 mov esi, dword ptr [0x1a557fc] */
    esi = rd32(g + (uint32_t)(0x1a557fcu));
    /* 57e26d lea eax, [esi + 0x30] */
    eax = (uint32_t)(esi + 0x30u);
    /* 57e270 add esp, 0x2c */
    const uint32_t t40 = (uint32_t)(esp + 0x2cu);
    esp = t40;
    /* 57e273 cmp eax, dword ptr [0x2670588] */
    const uint32_t t41 = eax;
    const uint32_t t42 = rd32(g + (uint32_t)(0x2670588u));
    /* 57e279 ja 0x57e28c */
    if (t41 > t42) {
    fl_z = (uint32_t)t41 == (uint32_t)t42; fl_s = ((int32_t)(uint32_t)(t41 - t42) < 0);
    goto L_57e28c;
    }
    fl_z = (uint32_t)t41 == (uint32_t)t42; fl_s = ((int32_t)(uint32_t)(t41 - t42) < 0);
    goto L_57e27b;
    L_57e131: COVX(0x57e131);
    /* 57e131 sub eax, 0x1 */
    const uint32_t t43 = (uint32_t)(eax - 0x1u);
    const uint32_t t44 = eax;
    eax = t43;
    /* 57e134 jne 0x57e1fa */
    if (t43 != 0) {
    fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
    goto L_57e1fa;
    }
    fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
    goto L_57e13a;
    L_57e28c: COVX(0x57e28c);
    /* 57e28c fld dword ptr [ebx + 0x1c] */
    const double t45 = (double)ldf(g + (uint32_t)(ebx + 0x1cu));
    /* 57e28f sub esp, 0xc */
    const uint32_t t46 = (uint32_t)(esp - 0xcu);
    const uint32_t t47 = esp;
    esp = t46;
    /* 57e292 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t45);
    /* 57e296 mov eax, esi */
    eax = esi;
    /* 57e298 fld dword ptr [ebx + 0x18] */
    const double t48 = (double)ldf(g + (uint32_t)(ebx + 0x18u));
    /* 57e29b fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t48);
    /* 57e29f fld dword ptr [ebx + 0x14] */
    const double t49 = (double)ldf(g + (uint32_t)(ebx + 0x14u));
    /* 57e2a2 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t49);
    /* 57e2a5 call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x57e2aau, 0, 0);
    /* 57e2aa mov ebx, dword ptr [ebx + 0xc] */
    ebx = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 57e2ad add esp, 0xc */
    const uint32_t t50 = (uint32_t)(esp + 0xcu);
    esp = t50;
    /* 57e2b0 test ebx, ebx */
    const uint32_t t51 = (ebx & ebx);
    /* 57e2b2 je 0x57e2bf */
    if (t51 == 0) {
    fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
    goto L_57e2bf;
    }
    fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
    goto L_57e2b4;
    L_57e27b: COVX(0x57e27b);
    /* 57e27b mov ecx, 0xc */
    ecx = 0xcu;
    /* 57e280 mov edi, eax */
    edi = eax;
    /* 57e282 rep movsd dword ptr es:[edi], dword ptr [esi] */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 57e284 mov esi, eax */
    esi = eax;
    /* 57e286 mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    goto L_57e28c;
    L_57e1fa: COVX(0x57e1fa);
    /* 57e1fa fstp st(0) */
    goto L_57e1fc;
    L_57e13a: COVX(0x57e13a);
    /* 57e13a fld dword ptr [ebx + 0x14] */
    const double t52 = (double)ldf(g + (uint32_t)(ebx + 0x14u));
    /* 57e13d mov dword ptr [0x1dbd478], eax */
    wr32(g + (uint32_t)(0x1dbd478u), eax);
    /* 57e142 fld qword ptr [0x9052d8] */
    const double t53 = ldd(g + (uint32_t)(0x9052d8u));
    /* 57e148 mov dword ptr [0x1dbd470], eax */
    wr32(g + (uint32_t)(0x1dbd470u), eax);
    /* 57e14d fsub st(1), st */
    const double t54 = R(t52 - t53);
    /* 57e14f fxch st(1) */
    /* 57e151 fstp dword ptr [0x1dbd480] */
    stf(g + (uint32_t)(0x1dbd480u), (float)t54);
    /* 57e157 fld dword ptr [ebx + 0x18] */
    const double t55 = (double)ldf(g + (uint32_t)(ebx + 0x18u));
    /* 57e15a fadd qword ptr [0x907ea8] */
    const double t56 = R(t55 + ldd(g + (uint32_t)(0x907ea8u)));
    /* 57e160 fstp dword ptr [0x1dbd484] */
    stf(g + (uint32_t)(0x1dbd484u), (float)t56);
    /* 57e166 fsubr dword ptr [ebx + 0x1c] */
    const double t57 = R((double)ldf(g + (uint32_t)(ebx + 0x1cu)) - t53);
    /* 57e169 fstp dword ptr [0x1dbd488] */
    stf(g + (uint32_t)(0x1dbd488u), (float)t57);
    /* 57e16f fld dword ptr [0x907ea4] */
    const double t58 = (double)ldf(g + (uint32_t)(0x907ea4u));
    /* 57e175 fst dword ptr [0x1dbd498] */
    stf(g + (uint32_t)(0x1dbd498u), (float)t58);
    /* 57e17b fst dword ptr [0x1dbd494] */
    stf(g + (uint32_t)(0x1dbd494u), (float)t58);
    /* 57e181 fstp dword ptr [0x1dbd490] */
    stf(g + (uint32_t)(0x1dbd490u), (float)t58);
    /* 57e187 fadd dword ptr [0x907ea0] */
    const double t59 = R(x[0] + (double)ldf(g + (uint32_t)(0x907ea0u)));
    /* 57e18d call 0x8287c0 */
    { const double n0_ = t59; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x57e192u, 1, 0);
    /* 57e192 mov dword ptr [0x1dbd474], eax */
    wr32(g + (uint32_t)(0x1dbd474u), eax);
    /* 57e197 jmp 0x57e1fc */
    goto L_57e1fc;
    L_57e2bf: COVX(0x57e2bf);
    /* 57e2bf fld dword ptr [esp + 0xc] */
    const double t60 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 57e2c3 mov edx, esi */
    edx = esi;
    /* 57e2c5 fst dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t60);
    /* 57e2c9 lea ecx, [esp + 0x18] */
    ecx = (uint32_t)(esp + 0x18u);
    /* 57e2cd fld dword ptr [0x8af004] */
    const double t61 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 57e2d3 mov eax, esi */
    eax = esi;
    /* 57e2d5 fst dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t61);
    /* 57e2d9 fst dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t61);
    /* 57e2dd fst dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t61);
    /* 57e2e1 fst dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t61);
    /* 57e2e5 fld dword ptr [esp + 0x10] */
    const double t62 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 57e2e9 fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t62);
    /* 57e2ed fst dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t61);
    /* 57e2f1 fst dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t61);
    /* 57e2f5 fst dword ptr [esp + 0x38] */
    stf(g + (uint32_t)(esp + 0x38u), (float)t61);
    /* 57e2f9 fst dword ptr [esp + 0x3c] */
    stf(g + (uint32_t)(esp + 0x3cu), (float)t61);
    /* 57e2fd fstp dword ptr [esp + 0x44] */
    stf(g + (uint32_t)(esp + 0x44u), (float)t61);
    /* 57e301 fstp dword ptr [esp + 0x40] */
    stf(g + (uint32_t)(esp + 0x40u), (float)t60);
    /* 57e305 call 0x426e40 */
    CALL(sub_426e40, 0x426e40u, 0x57e30au, 0, 0);
    /* 57e30a mov esi, dword ptr [0x1240714] */
    esi = rd32(g + (uint32_t)(0x1240714u));
    /* 57e310 call 0x42d340 */
    CALL(sub_42d340, 0x42d340u, 0x57e315u, 0, 0);
    /* 57e315 push 0x42d650 */
    const uint32_t t63 = 0x42d650u;
    esp -= 4; wr32(g + esp, t63);
    /* 57e31a push esi */
    const uint32_t t64 = esi;
    esp -= 4; wr32(g + esp, t64);
    /* 57e31b call 0x42eb30 */
    CALL(sub_42eb30, 0x42eb30u, 0x57e320u, 0, 0);
    /* 57e320 mov eax, dword ptr [0x1a557fc] */
    eax = rd32(g + (uint32_t)(0x1a557fcu));
    /* 57e325 lea edx, [eax + 0x30] */
    edx = (uint32_t)(eax + 0x30u);
    /* 57e328 add esp, 0x8 */
    const uint32_t t65 = (uint32_t)(esp + 0x8u);
    esp = t65;
    /* 57e32b cmp edx, dword ptr [0x2670588] */
    const uint32_t t66 = edx;
    const uint32_t t67 = rd32(g + (uint32_t)(0x2670588u));
    /* 57e331 ja 0x57e345 */
    if (t66 > t67) {
    fl_z = (uint32_t)t66 == (uint32_t)t67; fl_s = ((int32_t)(uint32_t)(t66 - t67) < 0);
    goto L_57e345;
    }
    fl_z = (uint32_t)t66 == (uint32_t)t67; fl_s = ((int32_t)(uint32_t)(t66 - t67) < 0);
    goto L_57e333;
    L_57e2b4: COVX(0x57e2b4);
    /* 57e2b4 push ebx */
    const uint32_t t68 = ebx;
    esp -= 4; wr32(g + esp, t68);
    /* 57e2b5 mov ebx, esi */
    ebx = esi;
    /* 57e2b7 call 0x4275b0 */
    CALL(sub_4275b0, 0x4275b0u, 0x57e2bcu, 0, 0);
    /* 57e2bc add esp, 0x4 */
    const uint32_t t69 = (uint32_t)(esp + 0x4u);
    esp = t69;
    fl_z = t69 == 0; fl_s = ((int32_t)t69 < 0);
    goto L_57e2bf;
    L_57e345: COVX(0x57e345);
    /* 57e345 fld dword ptr [0x8af004] */
    const double t70 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 57e34b mov ebx, dword ptr [esp + 0x14] */
    ebx = rd32(g + (uint32_t)(esp + 0x14u));
    /* 57e34f sub esp, 0xc */
    const uint32_t t71 = (uint32_t)(esp - 0xcu);
    const uint32_t t72 = esp;
    esp = t71;
    /* 57e352 fst dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t70);
    /* 57e356 fld dword ptr [ebx + 0xc] */
    const double t73 = (double)ldf(g + (uint32_t)(ebx + 0xcu));
    /* 57e359 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t73);
    /* 57e35d fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t70);
    /* 57e360 call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x57e365u, 0, 0);
    /* 57e365 mov esi, dword ptr [0x1245444] */
    esi = rd32(g + (uint32_t)(0x1245444u));
    /* 57e36b add esp, 0xc */
    const uint32_t t74 = (uint32_t)(esp + 0xcu);
    esp = t74;
    /* 57e36e call 0x42d340 */
    CALL(sub_42d340, 0x42d340u, 0x57e373u, 0, 0);
    /* 57e373 push 0x42d650 */
    const uint32_t t75 = 0x42d650u;
    esp -= 4; wr32(g + esp, t75);
    /* 57e378 push esi */
    const uint32_t t76 = esi;
    esp -= 4; wr32(g + esp, t76);
    /* 57e379 call 0x42eb30 */
    CALL(sub_42eb30, 0x42eb30u, 0x57e37eu, 0, 0);
    /* 57e37e mov esi, dword ptr [0x1a557fc] */
    esi = rd32(g + (uint32_t)(0x1a557fcu));
    /* 57e384 lea eax, [esi - 0x30] */
    eax = (uint32_t)(esi + 0xffffffd0u);
    /* 57e387 add esp, 0x8 */
    const uint32_t t77 = (uint32_t)(esp + 0x8u);
    esp = t77;
    /* 57e38a cmp eax, dword ptr [0x267053c] */
    const uint32_t t78 = eax;
    const uint32_t t79 = rd32(g + (uint32_t)(0x267053cu));
    /* 57e390 jb 0x57e39a */
    if (t78 < t79) {
    fl_z = (uint32_t)t78 == (uint32_t)t79; fl_s = ((int32_t)(uint32_t)(t78 - t79) < 0);
    goto L_57e39a;
    }
    fl_z = (uint32_t)t78 == (uint32_t)t79; fl_s = ((int32_t)(uint32_t)(t78 - t79) < 0);
    goto L_57e392;
    L_57e333: COVX(0x57e333);
    /* 57e333 mov esi, eax */
    esi = eax;
    /* 57e335 mov ecx, 0xc */
    ecx = 0xcu;
    /* 57e33a mov edi, edx */
    edi = edx;
    /* 57e33c mov eax, edx */
    eax = edx;
    /* 57e33e rep movsd dword ptr es:[edi], dword ptr [esi] */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 57e340 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    goto L_57e345;
    L_57e39a: COVX(0x57e39a);
    /* 57e39a lea eax, [esi + 0x30] */
    eax = (uint32_t)(esi + 0x30u);
    /* 57e39d cmp eax, dword ptr [0x2670588] */
    const uint32_t t80 = eax;
    const uint32_t t81 = rd32(g + (uint32_t)(0x2670588u));
    /* 57e3a3 ja 0x57e3b6 */
    if (t80 > t81) {
    fl_z = (uint32_t)t80 == (uint32_t)t81; fl_s = ((int32_t)(uint32_t)(t80 - t81) < 0);
    goto L_57e3b6;
    }
    fl_z = (uint32_t)t80 == (uint32_t)t81; fl_s = ((int32_t)(uint32_t)(t80 - t81) < 0);
    goto L_57e3a5;
    L_57e392: COVX(0x57e392);
    /* 57e392 mov esi, eax */
    esi = eax;
    /* 57e394 mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    goto L_57e39a;
    L_57e3b6: COVX(0x57e3b6);
    /* 57e3b6 fld dword ptr [0x8af004] */
    const double t82 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 57e3bc sub esp, 0xc */
    const uint32_t t83 = (uint32_t)(esp - 0xcu);
    const uint32_t t84 = esp;
    esp = t83;
    /* 57e3bf fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t82);
    /* 57e3c3 mov eax, esi */
    eax = esi;
    /* 57e3c5 fld dword ptr [0x907e98] */
    const double t85 = (double)ldf(g + (uint32_t)(0x907e98u));
    /* 57e3cb fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t85);
    /* 57e3cf fld dword ptr [0x905d80] */
    const double t86 = (double)ldf(g + (uint32_t)(0x905d80u));
    /* 57e3d5 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t86);
    /* 57e3d8 call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x57e3ddu, 0, 0);
    /* 57e3dd fld dword ptr [ebx + 0x8] */
    const double t87 = (double)ldf(g + (uint32_t)(ebx + 0x8u));
    /* 57e3e0 add esp, 0xc */
    const uint32_t t88 = (uint32_t)(esp + 0xcu);
    esp = t88;
    /* 57e3e3 fmul qword ptr [0x907e90] */
    const double t89 = R(t87 * ldd(g + (uint32_t)(0x907e90u)));
    /* 57e3e9 fmul qword ptr [0x905528] */
    const double t90 = R(t89 * ldd(g + (uint32_t)(0x905528u)));
    /* 57e3ef call 0x8287c0 */
    { const double n0_ = t90; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x57e3f4u, 1, 0);
    /* 57e3f4 test eax, eax */
    const uint32_t t91 = (eax & eax);
    /* 57e3f6 je 0x57e403 */
    if (t91 == 0) {
    fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
    goto L_57e403;
    }
    fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
    goto L_57e3f8;
    L_57e3a5: COVX(0x57e3a5);
    /* 57e3a5 mov ecx, 0xc */
    ecx = 0xcu;
    /* 57e3aa mov edi, eax */
    edi = eax;
    /* 57e3ac rep movsd dword ptr es:[edi], dword ptr [esi] */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 57e3ae mov esi, eax */
    esi = eax;
    /* 57e3b0 mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    goto L_57e3b6;
    L_57e403: COVX(0x57e403);
    /* 57e403 mov edx, dword ptr [0x124b744] */
    edx = rd32(g + (uint32_t)(0x124b744u));
    /* 57e409 mov eax, dword ptr [edx + 0x4] */
    eax = rd32(g + (uint32_t)(edx + 0x4u));
    /* 57e40c call 0x42e6c0 */
    CALL(sub_42e6c0, 0x42e6c0u, 0x57e411u, 0, 0);
    /* 57e411 mov eax, dword ptr [0x1a557fc] */
    eax = rd32(g + (uint32_t)(0x1a557fcu));
    /* 57e416 mov edx, dword ptr [0x267053c] */
    edx = rd32(g + (uint32_t)(0x267053cu));
    /* 57e41c lea ecx, [eax - 0x30] */
    ecx = (uint32_t)(eax + 0xffffffd0u);
    /* 57e41f cmp ecx, edx */
    const uint32_t t92 = ecx;
    const uint32_t t93 = edx;
    /* 57e421 jb 0x57e42a */
    if (t92 < t93) {
    fl_z = (uint32_t)t92 == (uint32_t)t93; fl_s = ((int32_t)(uint32_t)(t92 - t93) < 0);
    goto L_57e42a;
    }
    fl_z = (uint32_t)t92 == (uint32_t)t93; fl_s = ((int32_t)(uint32_t)(t92 - t93) < 0);
    goto L_57e423;
    L_57e3f8: COVX(0x57e3f8);
    /* 57e3f8 push eax */
    const uint32_t t94 = eax;
    esp -= 4; wr32(g + esp, t94);
    /* 57e3f9 mov ebx, esi */
    ebx = esi;
    /* 57e3fb call 0x427680 */
    CALL(sub_427680, 0x427680u, 0x57e400u, 0, 0);
    /* 57e400 add esp, 0x4 */
    const uint32_t t95 = (uint32_t)(esp + 0x4u);
    esp = t95;
    fl_z = t95 == 0; fl_s = ((int32_t)t95 < 0);
    goto L_57e403;
    L_57e42a: COVX(0x57e42a);
    /* 57e42a add eax, -0x30 */
    const uint32_t t96 = (uint32_t)(eax + 0xffffffd0u);
    eax = t96;
    /* 57e42d cmp eax, edx */
    const uint32_t t97 = eax;
    const uint32_t t98 = edx;
    /* 57e42f jb 0x57e436 */
    if (t97 < t98) {
    fl_z = (uint32_t)t97 == (uint32_t)t98; fl_s = ((int32_t)(uint32_t)(t97 - t98) < 0);
    goto L_57e436;
    }
    fl_z = (uint32_t)t97 == (uint32_t)t98; fl_s = ((int32_t)(uint32_t)(t97 - t98) < 0);
    goto L_57e431;
    L_57e423: COVX(0x57e423);
    /* 57e423 mov eax, ecx */
    eax = ecx;
    /* 57e425 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    goto L_57e42a;
    L_57e436: COVX(0x57e436);
    /* 57e436 movsx eax, byte ptr [0x1de4400] */
    eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4400u)];
    /* 57e43d call 0x487060 */
    CALL(sub_487060, 0x487060u, 0x57e442u, 0, 0);
    /* 57e442 and dword ptr [0x25f02d8], 0xffffdbff */
    const uint32_t t99 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffffdbffu);
    wr32(g + (uint32_t)(0x25f02d8u), t99);
    /* 57e44c pop edi */
    const uint32_t t100 = rd32(g + esp);
    esp += 4;
    edi = t100;
    /* 57e44d pop esi */
    const uint32_t t101 = rd32(g + esp);
    esp += 4;
    esi = t101;
    /* 57e44e pop ebx */
    const uint32_t t102 = rd32(g + esp);
    esp += 4;
    ebx = t102;
    /* 57e44f mov esp, ebp */
    esp = ebp;
    /* 57e451 pop ebp */
    const uint32_t t103 = rd32(g + esp);
    esp += 4;
    ebp = t103;
    /* 57e452 ret  */
    esp += 4;
    goto out;
    L_57e431: COVX(0x57e431);
    /* 57e431 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    goto L_57e436;

out:
    X86C_EPILOGUE
}
void *sub_57e060(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x57E060U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_57e060(s, g, SELF, 1); else body_57e060(s, g, SELF, 0);
    return memory;
}

static inline __attribute__((always_inline)) void body_57cd50(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_57cd50: COVX(0x57cd50);
    /* 57cd50 push ebp */
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    /* 57cd51 mov ebp, esp */
    ebp = esp;
    /* 57cd53 and esp, -0x8 */
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    /* 57cd56 sub esp, 0x2c */
    const uint32_t t2 = (uint32_t)(esp - 0x2cu);
    const uint32_t t3 = esp;
    esp = t2;
    /* 57cd59 mov eax, dword ptr [ebp + 0x8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 57cd5c push ebx */
    const uint32_t t4 = ebx;
    esp -= 4; wr32(g + esp, t4);
    /* 57cd5d push esi */
    const uint32_t t5 = esi;
    esp -= 4; wr32(g + esp, t5);
    /* 57cd5e push edi */
    const uint32_t t6 = edi;
    esp -= 4; wr32(g + esp, t6);
    /* 57cd5f mov edi, dword ptr [eax + 0x34] */
    edi = rd32(g + (uint32_t)(eax + 0x34u));
    /* 57cd62 cmp byte ptr [edi], 0x0 */
    const uint32_t t7 = (uint32_t)g[(uint32_t)(edi)];
    const uint32_t t8 = 0x0u;
    /* 57cd65 mov eax, dword ptr [0x1dea6c0] */
    eax = rd32(g + (uint32_t)(0x1dea6c0u));
    /* 57cd6a movsx cx, byte ptr [eax] */
    ecx = (ecx & 0xFFFF0000u) | (((uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(eax)]) & 0xFFFFu);
    /* 57cd6e movzx edx, cx */
    edx = (ecx & 0xFFFFu);
    /* 57cd71 lea ebx, [eax + 0x14] */
    ebx = (uint32_t)(eax + 0x14u);
    /* 57cd74 mov dword ptr [esp + 0x10], ebx */
    wr32(g + (uint32_t)(esp + 0x10u), ebx);
    /* 57cd78 mov dword ptr [esp + 0x14], edx */
    wr32(g + (uint32_t)(esp + 0x14u), edx);
    /* 57cd7c jne 0x57cde4 */
    if ((uint8_t)t7 != (uint8_t)t8) {
    fl_z = (uint8_t)t7 == (uint8_t)t8; fl_s = ((int8_t)(uint8_t)(t7 - t8) < 0);
    goto L_57cde4;
    }
    fl_z = (uint8_t)t7 == (uint8_t)t8; fl_s = ((int8_t)(uint8_t)(t7 - t8) < 0);
    goto L_57cd7e;
    L_57cde4: COVX(0x57cde4);
    /* 57cde4 fld dword ptr [edi + 0x40] */
    const double t9 = (double)ldf(g + (uint32_t)(edi + 0x40u));
    /* 57cde7 lea esi, [esp + 0x18] */
    esi = (uint32_t)(esp + 0x18u);
    /* 57cdeb fsub dword ptr [ebx] */
    const double t10 = R(t9 - (double)ldf(g + (uint32_t)(ebx)));
    /* 57cded fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t10);
    /* 57cdf1 fld dword ptr [0x8af004] */
    const double t11 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 57cdf7 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t11);
    /* 57cdfb fld dword ptr [edi + 0x48] */
    const double t12 = (double)ldf(g + (uint32_t)(edi + 0x48u));
    /* 57cdfe fsub dword ptr [ebx + 0x8] */
    const double t13 = R(t12 - (double)ldf(g + (uint32_t)(ebx + 0x8u)));
    /* 57ce01 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t13);
    /* 57ce05 call 0x77f3a0 */
    CALL(sub_77f3a0, 0x77f3a0u, 0x57ce0au, 0, 1);
    /* 57ce0a test dword ptr [0x1defc08], 0x20000 */
    const uint32_t t14 = (rd32(g + (uint32_t)(0x1defc08u)) & 0x20000u);
    /* 57ce14 fstp st(0) */
    /* 57ce16 fld dword ptr [esp + 0x18] */
    const double t15 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 57ce1a mov esi, dword ptr [0x1a557fc] */
    esi = rd32(g + (uint32_t)(0x1a557fcu));
    /* 57ce20 fld qword ptr [0x904f70] */
    const double t16 = ldd(g + (uint32_t)(0x904f70u));
    /* 57ce26 fmul st(1), st */
    const double t17 = R(t15 * t16);
    /* 57ce28 fxch st(1) */
    /* 57ce2a fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t17);
    /* 57ce2e fmul dword ptr [esp + 0x20] */
    const double t18 = R(t16 * (double)ldf(g + (uint32_t)(esp + 0x20u)));
    /* 57ce32 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t18);
    /* 57ce36 je 0x57ce8e */
    if (t14 == 0) {
    fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
    goto L_57ce8e;
    }
    fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
    goto L_57ce38;
    L_57cd7e: COVX(0x57cd7e);
    /* 57cd7e fld dword ptr [ebx] */
    const double t19 = (double)ldf(g + (uint32_t)(ebx));
    /* 57cd80 mov ecx, 0x4000 */
    ecx = 0x4000u;
    /* 57cd85 sub ecx, dword ptr [eax + 0xc] */
    const uint32_t t20 = (uint32_t)(ecx - rd32(g + (uint32_t)(eax + 0xcu)));
    const uint32_t t21 = ecx;
    ecx = t20;
    /* 57cd88 fstp qword ptr [esp + 0x18] */
    std_(g + (uint32_t)(esp + 0x18u), t19);
    /* 57cd8c call 0x42aab0 */
    CALL(sub_42aab0, 0x42aab0u, 0x57cd91u, 0, 1);
    /* 57cd91 fmul qword ptr [0x904f48] */
    const double t22 = R(x[0] * ldd(g + (uint32_t)(0x904f48u)));
    /* 57cd97 mov ecx, 0x4000 */
    ecx = 0x4000u;
    /* 57cd9c fsubr qword ptr [esp + 0x18] */
    const double t23 = R(ldd(g + (uint32_t)(esp + 0x18u)) - t22);
    /* 57cda0 fstp dword ptr [edi + 0x14] */
    stf(g + (uint32_t)(edi + 0x14u), (float)t23);
    /* 57cda3 fld dword ptr [edi + 0x80] */
    const double t24 = (double)ldf(g + (uint32_t)(edi + 0x80u));
    /* 57cda9 fadd dword ptr [ebx + 0x4] */
    const double t25 = R(t24 + (double)ldf(g + (uint32_t)(ebx + 0x4u)));
    /* 57cdac fstp dword ptr [edi + 0x18] */
    stf(g + (uint32_t)(edi + 0x18u), (float)t25);
    /* 57cdaf mov eax, dword ptr [0x1dea6c0] */
    eax = rd32(g + (uint32_t)(0x1dea6c0u));
    /* 57cdb4 fld dword ptr [ebx + 0x8] */
    const double t26 = (double)ldf(g + (uint32_t)(ebx + 0x8u));
    /* 57cdb7 sub ecx, dword ptr [eax + 0xc] */
    const uint32_t t27 = (uint32_t)(ecx - rd32(g + (uint32_t)(eax + 0xcu)));
    const uint32_t t28 = ecx;
    ecx = t27;
    /* 57cdba fstp qword ptr [esp + 0x18] */
    std_(g + (uint32_t)(esp + 0x18u), t26);
    /* 57cdbe call 0x42ac30 */
    CALL(sub_42ac30, 0x42ac30u, 0x57cdc3u, 0, 1);
    /* 57cdc3 fmul qword ptr [0x904f48] */
    const double t29 = R(x[0] * ldd(g + (uint32_t)(0x904f48u)));
    /* 57cdc9 fsubr qword ptr [esp + 0x18] */
    const double t30 = R(ldd(g + (uint32_t)(esp + 0x18u)) - t29);
    /* 57cdcd fstp dword ptr [edi + 0x1c] */
    stf(g + (uint32_t)(edi + 0x1cu), (float)t30);
    /* 57cdd0 mov ecx, dword ptr [edi + 0x14] */
    ecx = rd32(g + (uint32_t)(edi + 0x14u));
    /* 57cdd3 mov dword ptr [edi + 0x40], ecx */
    wr32(g + (uint32_t)(edi + 0x40u), ecx);
    /* 57cdd6 mov edx, dword ptr [edi + 0x18] */
    edx = rd32(g + (uint32_t)(edi + 0x18u));
    /* 57cdd9 mov dword ptr [edi + 0x44], edx */
    wr32(g + (uint32_t)(edi + 0x44u), edx);
    /* 57cddc mov eax, dword ptr [edi + 0x1c] */
    eax = rd32(g + (uint32_t)(edi + 0x1cu));
    /* 57cddf mov dword ptr [edi + 0x48], eax */
    wr32(g + (uint32_t)(edi + 0x48u), eax);
    /* 57cde2 inc byte ptr [edi] */
    const uint32_t t31 = (uint32_t)((uint32_t)g[(uint32_t)(edi)] + 1u);
    g[(uint32_t)(edi)] = (u8)(t31);
    fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
    goto L_57cde4;
    L_57ce8e: COVX(0x57ce8e);
    /* 57ce8e test dword ptr [0x1defc08], 0x10000 */
    const uint32_t t32 = (rd32(g + (uint32_t)(0x1defc08u)) & 0x10000u);
    /* 57ce98 je 0x57ceed */
    if (t32 == 0) {
    fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
    goto L_57ceed;
    }
    fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
    goto L_57ce9a;
    L_57ce38: COVX(0x57ce38);
    /* 57ce38 lea ebx, [esi + 0x30] */
    ebx = (uint32_t)(esi + 0x30u);
    /* 57ce3b cmp ebx, dword ptr [0x2670588] */
    const uint32_t t33 = ebx;
    const uint32_t t34 = rd32(g + (uint32_t)(0x2670588u));
    /* 57ce41 ja 0x57ce5b */
    if (t33 > t34) {
    fl_z = (uint32_t)t33 == (uint32_t)t34; fl_s = ((int32_t)(uint32_t)(t33 - t34) < 0);
    goto L_57ce5b;
    }
    fl_z = (uint32_t)t33 == (uint32_t)t34; fl_s = ((int32_t)(uint32_t)(t33 - t34) < 0);
    goto L_57ce43;
    L_57ceed: COVX(0x57ceed);
    /* 57ceed mov eax, dword ptr [esp + 0x14] */
    eax = rd32(g + (uint32_t)(esp + 0x14u));
    /* 57cef1 mov edx, dword ptr [0x1aed310] */
    edx = rd32(g + (uint32_t)(0x1aed310u));
    /* 57cef7 mov ecx, dword ptr [0x1aed318] */
    ecx = rd32(g + (uint32_t)(0x1aed318u));
    /* 57cefd cmp ax, 0x17 */
    const uint32_t t35 = (eax & 0xFFFFu);
    const uint32_t t36 = 0x17u;
    /* 57cf01 je 0x57cfbc */
    if ((uint16_t)t35 == (uint16_t)t36) {
    fl_z = (uint16_t)t35 == (uint16_t)t36; fl_s = ((int16_t)(uint16_t)(t35 - t36) < 0);
    goto L_57cfbc;
    }
    fl_z = (uint16_t)t35 == (uint16_t)t36; fl_s = ((int16_t)(uint16_t)(t35 - t36) < 0);
    goto L_57cf07;
    L_57ce9a: COVX(0x57ce9a);
    /* 57ce9a lea ebx, [esi + 0x30] */
    ebx = (uint32_t)(esi + 0x30u);
    /* 57ce9d cmp ebx, dword ptr [0x2670588] */
    const uint32_t t37 = ebx;
    const uint32_t t38 = rd32(g + (uint32_t)(0x2670588u));
    /* 57cea3 ja 0x57cebd */
    if (t37 > t38) {
    fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
    goto L_57cebd;
    }
    fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
    goto L_57cea5;
    L_57ce5b: COVX(0x57ce5b);
    /* 57ce5b push 0xfffffe00 */
    const uint32_t t39 = 0xfffffe00u;
    esp -= 4; wr32(g + esp, t39);
    /* 57ce60 mov ebx, esi */
    ebx = esi;
    /* 57ce62 call 0x4275b0 */
    CALL(sub_4275b0, 0x4275b0u, 0x57ce67u, 0, 0);
    /* 57ce67 lea edx, [esp + 0x1c] */
    edx = (uint32_t)(esp + 0x1cu);
    /* 57ce6b add esp, 0x4 */
    const uint32_t t40 = (uint32_t)(esp + 0x4u);
    esp = t40;
    /* 57ce6e mov eax, edx */
    eax = edx;
    /* 57ce70 mov ecx, esi */
    ecx = esi;
    /* 57ce72 call 0x4273b0 */
    CALL(sub_4273b0, 0x4273b0u, 0x57ce77u, 0, 0);
    /* 57ce77 mov ebx, dword ptr [esp + 0x10] */
    ebx = rd32(g + (uint32_t)(esp + 0x10u));
    /* 57ce7b lea eax, [esi - 0x30] */
    eax = (uint32_t)(esi + 0xffffffd0u);
    /* 57ce7e cmp eax, dword ptr [0x267053c] */
    const uint32_t t41 = eax;
    const uint32_t t42 = rd32(g + (uint32_t)(0x267053cu));
    /* 57ce84 jb 0x57ce8e */
    if (t41 < t42) {
    fl_z = (uint32_t)t41 == (uint32_t)t42; fl_s = ((int32_t)(uint32_t)(t41 - t42) < 0);
    goto L_57ce8e;
    }
    fl_z = (uint32_t)t41 == (uint32_t)t42; fl_s = ((int32_t)(uint32_t)(t41 - t42) < 0);
    goto L_57ce86;
    L_57ce43: COVX(0x57ce43);
    /* 57ce43 push 0x30 */
    const uint32_t t43 = 0x30u;
    esp -= 4; wr32(g + esp, t43);
    /* 57ce45 push 0x25f02a0 */
    const uint32_t t44 = 0x25f02a0u;
    esp -= 4; wr32(g + esp, t44);
    /* 57ce4a push ebx */
    const uint32_t t45 = ebx;
    esp -= 4; wr32(g + esp, t45);
    /* 57ce4b call 0x7a62f0 */
    CALL(sub_7a62f0, 0x7a62f0u, 0x57ce50u, 0, 0);
    /* 57ce50 mov esi, ebx */
    esi = ebx;
    /* 57ce52 add esp, 0xc */
    const uint32_t t46 = (uint32_t)(esp + 0xcu);
    esp = t46;
    /* 57ce55 mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
    goto L_57ce5b;
    L_57cfbc: COVX(0x57cfbc);
    /* 57cfbc mov eax, dword ptr [0x1de9600] */
    eax = rd32(g + (uint32_t)(0x1de9600u));
    /* 57cfc1 mov eax, dword ptr [eax + 0x9c] */
    eax = rd32(g + (uint32_t)(eax + 0x9cu));
    /* 57cfc7 test eax, eax */
    const uint32_t t47 = (eax & eax);
    /* 57cfc9 je 0x57cfd3 */
    if (t47 == 0) {
    fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
    goto L_57cfd3;
    }
    fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
    goto L_57cfcb;
    L_57cf07: COVX(0x57cf07);
    /* 57cf07 cmp ax, 0x22 */
    const uint32_t t48 = (eax & 0xFFFFu);
    const uint32_t t49 = 0x22u;
    /* 57cf0b je 0x57cfbc */
    if ((uint16_t)t48 == (uint16_t)t49) {
    fl_z = (uint16_t)t48 == (uint16_t)t49; fl_s = ((int16_t)(uint16_t)(t48 - t49) < 0);
    goto L_57cfbc;
    }
    fl_z = (uint16_t)t48 == (uint16_t)t49; fl_s = ((int16_t)(uint16_t)(t48 - t49) < 0);
    goto L_57cf11;
    L_57cebd: COVX(0x57cebd);
    /* 57cebd push 0x200 */
    const uint32_t t50 = 0x200u;
    esp -= 4; wr32(g + esp, t50);
    /* 57cec2 mov ebx, esi */
    ebx = esi;
    /* 57cec4 call 0x4275b0 */
    CALL(sub_4275b0, 0x4275b0u, 0x57cec9u, 0, 0);
    /* 57cec9 lea edx, [esp + 0x1c] */
    edx = (uint32_t)(esp + 0x1cu);
    /* 57cecd add esp, 0x4 */
    const uint32_t t51 = (uint32_t)(esp + 0x4u);
    esp = t51;
    /* 57ced0 mov eax, edx */
    eax = edx;
    /* 57ced2 mov ecx, esi */
    ecx = esi;
    /* 57ced4 call 0x4273b0 */
    CALL(sub_4273b0, 0x4273b0u, 0x57ced9u, 0, 0);
    /* 57ced9 mov ebx, dword ptr [esp + 0x10] */
    ebx = rd32(g + (uint32_t)(esp + 0x10u));
    /* 57cedd lea eax, [esi - 0x30] */
    eax = (uint32_t)(esi + 0xffffffd0u);
    /* 57cee0 cmp eax, dword ptr [0x267053c] */
    const uint32_t t52 = eax;
    const uint32_t t53 = rd32(g + (uint32_t)(0x267053cu));
    /* 57cee6 jb 0x57ceed */
    if (t52 < t53) {
    fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
    goto L_57ceed;
    }
    fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
    goto L_57cee8;
    L_57cea5: COVX(0x57cea5);
    /* 57cea5 push 0x30 */
    const uint32_t t54 = 0x30u;
    esp -= 4; wr32(g + esp, t54);
    /* 57cea7 push 0x25f02a0 */
    const uint32_t t55 = 0x25f02a0u;
    esp -= 4; wr32(g + esp, t55);
    /* 57ceac push ebx */
    const uint32_t t56 = ebx;
    esp -= 4; wr32(g + esp, t56);
    /* 57cead call 0x7a62f0 */
    CALL(sub_7a62f0, 0x7a62f0u, 0x57ceb2u, 0, 0);
    /* 57ceb2 mov esi, ebx */
    esi = ebx;
    /* 57ceb4 add esp, 0xc */
    const uint32_t t57 = (uint32_t)(esp + 0xcu);
    esp = t57;
    /* 57ceb7 mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
    goto L_57cebd;
    L_57ce86: COVX(0x57ce86);
    /* 57ce86 mov esi, eax */
    esi = eax;
    /* 57ce88 mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    goto L_57ce8e;
    L_57cfd3: COVX(0x57cfd3);
    /* 57cfd3 mov eax, ebx */
    eax = ebx;
    goto L_57cfd5;
    L_57cfcb: COVX(0x57cfcb);
    /* 57cfcb mov eax, dword ptr [eax + 0x34] */
    eax = rd32(g + (uint32_t)(eax + 0x34u));
    /* 57cfce add eax, 0x14 */
    const uint32_t t58 = (uint32_t)(eax + 0x14u);
    eax = t58;
    /* 57cfd1 jmp 0x57cfd5 */
    fl_z = t58 == 0; fl_s = ((int32_t)t58 < 0);
    goto L_57cfd5;
    L_57cf11: COVX(0x57cf11);
    /* 57cf11 cmp dword ptr [0x1aed31c], 0x0 */
    const uint32_t t59 = rd32(g + (uint32_t)(0x1aed31cu));
    const uint32_t t60 = 0x0u;
    /* 57cf18 je 0x57cf8b */
    if (t59 == t60) {
    fl_z = (uint32_t)t59 == (uint32_t)t60; fl_s = ((int32_t)(uint32_t)(t59 - t60) < 0);
    goto L_57cf8b;
    }
    fl_z = (uint32_t)t59 == (uint32_t)t60; fl_s = ((int32_t)(uint32_t)(t59 - t60) < 0);
    goto L_57cf1a;
    L_57cee8: COVX(0x57cee8);
    /* 57cee8 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    goto L_57ceed;
    L_57cfd5: COVX(0x57cfd5);
    /* 57cfd5 fld dword ptr [eax] */
    const double t61 = (double)ldf(g + (uint32_t)(eax));
    /* 57cfd7 fsub dword ptr [edi + 0x58] */
    const double t62 = R(t61 - (double)ldf(g + (uint32_t)(edi + 0x58u)));
    /* 57cfda fld qword ptr [0x905548] */
    const double t63 = ldd(g + (uint32_t)(0x905548u));
    /* 57cfe0 fmul st(1), st */
    const double t64 = R(t62 * t63);
    /* 57cfe2 fld dword ptr [edi + 0x58] */
    const double t65 = (double)ldf(g + (uint32_t)(edi + 0x58u));
    /* 57cfe5 faddp st(2), st */
    const double t66 = R(t64 + t65);
    /* 57cfe7 fxch st(1) */
    /* 57cfe9 fstp dword ptr [edi + 0x58] */
    stf(g + (uint32_t)(edi + 0x58u), (float)t66);
    /* 57cfec fld dword ptr [eax + 0x4] */
    const double t67 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 57cfef fadd dword ptr [edi + 0x7c] */
    const double t68 = R(t67 + (double)ldf(g + (uint32_t)(edi + 0x7cu)));
    /* 57cff2 fsub dword ptr [edi + 0x5c] */
    const double t69 = R(t68 - (double)ldf(g + (uint32_t)(edi + 0x5cu)));
    /* 57cff5 fmul st, st(1) */
    const double t70 = R(t69 * t63);
    /* 57cff7 fadd dword ptr [edi + 0x5c] */
    const double t71 = R(t70 + (double)ldf(g + (uint32_t)(edi + 0x5cu)));
    /* 57cffa fstp dword ptr [edi + 0x5c] */
    stf(g + (uint32_t)(edi + 0x5cu), (float)t71);
    /* 57cffd fld dword ptr [eax + 0x8] */
    const double t72 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    { const double n0_ = t72; const double n1_ = t63; x[0] = n0_; x[1] = n1_; }
    goto L_57d000;
    L_57cf8b: COVX(0x57cf8b);
    /* 57cf8b fld dword ptr [ebx] */
    const double t73 = (double)ldf(g + (uint32_t)(ebx));
    /* 57cf8d fsub dword ptr [edi + 0x58] */
    const double t74 = R(t73 - (double)ldf(g + (uint32_t)(edi + 0x58u)));
    /* 57cf90 fld qword ptr [0x904eb0] */
    const double t75 = ldd(g + (uint32_t)(0x904eb0u));
    /* 57cf96 fmul st(1), st */
    const double t76 = R(t74 * t75);
    /* 57cf98 fld dword ptr [edi + 0x58] */
    const double t77 = (double)ldf(g + (uint32_t)(edi + 0x58u));
    /* 57cf9b faddp st(2), st */
    const double t78 = R(t76 + t77);
    /* 57cf9d fxch st(1) */
    /* 57cf9f fstp dword ptr [edi + 0x58] */
    stf(g + (uint32_t)(edi + 0x58u), (float)t78);
    /* 57cfa2 fld dword ptr [edi + 0x78] */
    const double t79 = (double)ldf(g + (uint32_t)(edi + 0x78u));
    /* 57cfa5 fadd dword ptr [ebx + 0x4] */
    const double t80 = R(t79 + (double)ldf(g + (uint32_t)(ebx + 0x4u)));
    /* 57cfa8 fsub dword ptr [edi + 0x5c] */
    const double t81 = R(t80 - (double)ldf(g + (uint32_t)(edi + 0x5cu)));
    /* 57cfab fmul qword ptr [0x904e60] */
    const double t82 = R(t81 * ldd(g + (uint32_t)(0x904e60u)));
    /* 57cfb1 fadd dword ptr [edi + 0x5c] */
    const double t83 = R(t82 + (double)ldf(g + (uint32_t)(edi + 0x5cu)));
    /* 57cfb4 fstp dword ptr [edi + 0x5c] */
    stf(g + (uint32_t)(edi + 0x5cu), (float)t83);
    /* 57cfb7 fld dword ptr [ebx + 0x8] */
    const double t84 = (double)ldf(g + (uint32_t)(ebx + 0x8u));
    /* 57cfba jmp 0x57d000 */
    { const double n0_ = t84; const double n1_ = t75; x[0] = n0_; x[1] = n1_; }
    goto L_57d000;
    L_57cf1a: COVX(0x57cf1a);
    /* 57cf1a test ecx, ecx */
    const uint32_t t85 = (ecx & ecx);
    /* 57cf1c je 0x57cf8b */
    if (t85 == 0) {
    fl_z = t85 == 0; fl_s = ((int32_t)t85 < 0);
    goto L_57cf8b;
    }
    fl_z = t85 == 0; fl_s = ((int32_t)t85 < 0);
    goto L_57cf1e;
    L_57d000: COVX(0x57d000);
    /* 57d000 fsub dword ptr [edi + 0x60] */
    const double t86 = R(x[0] - (double)ldf(g + (uint32_t)(edi + 0x60u)));
    /* 57d003 fmulp st(1), st */
    const double t87 = R(x[1] * t86);
    /* 57d005 fadd dword ptr [edi + 0x60] */
    const double t88 = R(t87 + (double)ldf(g + (uint32_t)(edi + 0x60u)));
    /* 57d008 fstp dword ptr [edi + 0x60] */
    stf(g + (uint32_t)(edi + 0x60u), (float)t88);
    goto L_57d00b;
    L_57cf1e: COVX(0x57cf1e);
    /* 57cf1e mov eax, dword ptr [ecx + 0x34] */
    eax = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 57cf21 fld dword ptr [eax + 0x14] */
    const double t89 = (double)ldf(g + (uint32_t)(eax + 0x14u));
    /* 57cf24 add eax, 0x14 */
    const uint32_t t90 = (uint32_t)(eax + 0x14u);
    eax = t90;
    /* 57cf27 fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t89);
    /* 57cf2b fld dword ptr [eax + 0x4] */
    const double t91 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 57cf2e fadd qword ptr [0x904f48] */
    const double t92 = R(t91 + ldd(g + (uint32_t)(0x904f48u)));
    /* 57cf34 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t92);
    /* 57cf38 fld dword ptr [eax + 0x8] */
    const double t93 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 57cf3b fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t93);
    /* 57cf3f test edx, edx */
    const uint32_t t94 = (edx & edx);
    /* 57cf41 je 0x57cf5d */
    if (t94 == 0) {
    fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
    goto L_57cf5d;
    }
    fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
    goto L_57cf43;
    L_57d00b: COVX(0x57d00b);
    /* 57d00b cmp dword ptr [0x1aed31c], 0x0 */
    const uint32_t t95 = rd32(g + (uint32_t)(0x1aed31cu));
    const uint32_t t96 = 0x0u;
    /* 57d012 je 0x57d0b3 */
    if (t95 == t96) {
    fl_z = (uint32_t)t95 == (uint32_t)t96; fl_s = ((int32_t)(uint32_t)(t95 - t96) < 0);
    goto L_57d0b3;
    }
    fl_z = (uint32_t)t95 == (uint32_t)t96; fl_s = ((int32_t)(uint32_t)(t95 - t96) < 0);
    goto L_57d018;
    L_57cf5d: COVX(0x57cf5d);
    /* 57cf5d fld dword ptr [esp + 0x2c] */
    const double t97 = (double)ldf(g + (uint32_t)(esp + 0x2cu));
    /* 57cf61 fsub dword ptr [edi + 0x58] */
    const double t98 = R(t97 - (double)ldf(g + (uint32_t)(edi + 0x58u)));
    /* 57cf64 fld qword ptr [0x905548] */
    const double t99 = ldd(g + (uint32_t)(0x905548u));
    /* 57cf6a fmul st(1), st */
    const double t100 = R(t98 * t99);
    /* 57cf6c fld dword ptr [edi + 0x58] */
    const double t101 = (double)ldf(g + (uint32_t)(edi + 0x58u));
    /* 57cf6f faddp st(2), st */
    const double t102 = R(t100 + t101);
    /* 57cf71 fxch st(1) */
    /* 57cf73 fstp dword ptr [edi + 0x58] */
    stf(g + (uint32_t)(edi + 0x58u), (float)t102);
    /* 57cf76 fld dword ptr [esp + 0x30] */
    const double t103 = (double)ldf(g + (uint32_t)(esp + 0x30u));
    /* 57cf7a fsub dword ptr [edi + 0x5c] */
    const double t104 = R(t103 - (double)ldf(g + (uint32_t)(edi + 0x5cu)));
    /* 57cf7d fmul st, st(1) */
    const double t105 = R(t104 * t99);
    /* 57cf7f fadd dword ptr [edi + 0x5c] */
    const double t106 = R(t105 + (double)ldf(g + (uint32_t)(edi + 0x5cu)));
    /* 57cf82 fstp dword ptr [edi + 0x5c] */
    stf(g + (uint32_t)(edi + 0x5cu), (float)t106);
    /* 57cf85 fld dword ptr [esp + 0x34] */
    const double t107 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 57cf89 jmp 0x57d000 */
    { const double n0_ = t107; const double n1_ = t99; x[0] = n0_; x[1] = n1_; }
    goto L_57d000;
    L_57cf43: COVX(0x57cf43);
    /* 57cf43 mov eax, dword ptr [esp + 0x2c] */
    eax = rd32(g + (uint32_t)(esp + 0x2cu));
    /* 57cf47 mov dword ptr [edi + 0x58], eax */
    wr32(g + (uint32_t)(edi + 0x58u), eax);
    /* 57cf4a mov eax, dword ptr [esp + 0x30] */
    eax = rd32(g + (uint32_t)(esp + 0x30u));
    /* 57cf4e mov dword ptr [edi + 0x5c], eax */
    wr32(g + (uint32_t)(edi + 0x5cu), eax);
    /* 57cf51 mov eax, dword ptr [esp + 0x34] */
    eax = rd32(g + (uint32_t)(esp + 0x34u));
    /* 57cf55 mov dword ptr [edi + 0x60], eax */
    wr32(g + (uint32_t)(edi + 0x60u), eax);
    /* 57cf58 jmp 0x57d00b */
    goto L_57d00b;
    L_57d0b3: COVX(0x57d0b3);
    /* 57d0b3 fld dword ptr [ebx] */
    const double t108 = (double)ldf(g + (uint32_t)(ebx));
    /* 57d0b5 fadd dword ptr [esp + 0x18] */
    const double t109 = R(t108 + (double)ldf(g + (uint32_t)(esp + 0x18u)));
    /* 57d0b9 fstp dword ptr [edi + 0x40] */
    stf(g + (uint32_t)(edi + 0x40u), (float)t109);
    /* 57d0bc fld dword ptr [edi + 0x80] */
    const double t110 = (double)ldf(g + (uint32_t)(edi + 0x80u));
    /* 57d0c2 fadd dword ptr [ebx + 0x4] */
    const double t111 = R(t110 + (double)ldf(g + (uint32_t)(ebx + 0x4u)));
    /* 57d0c5 fstp dword ptr [edi + 0x44] */
    stf(g + (uint32_t)(edi + 0x44u), (float)t111);
    /* 57d0c8 fld dword ptr [ebx + 0x8] */
    const double t112 = (double)ldf(g + (uint32_t)(ebx + 0x8u));
    /* 57d0cb fadd dword ptr [esp + 0x20] */
    const double t113 = R(t112 + (double)ldf(g + (uint32_t)(esp + 0x20u)));
    { const double n0_ = t113; x[0] = n0_; }
    goto L_57d0cf;
    L_57d018: COVX(0x57d018);
    /* 57d018 test ecx, ecx */
    const uint32_t t114 = (ecx & ecx);
    /* 57d01a je 0x57d0b3 */
    if (t114 == 0) {
    fl_z = t114 == 0; fl_s = ((int32_t)t114 < 0);
    goto L_57d0b3;
    }
    fl_z = t114 == 0; fl_s = ((int32_t)t114 < 0);
    goto L_57d020;
    L_57d0cf: COVX(0x57d0cf);
    /* 57d0cf fstp dword ptr [edi + 0x48] */
    stf(g + (uint32_t)(edi + 0x48u), (float)x[0]);
    goto L_57d0d2;
    L_57d020: COVX(0x57d020);
    /* 57d020 test edx, edx */
    const uint32_t t115 = (edx & edx);
    /* 57d022 je 0x57d076 */
    if (t115 == 0) {
    fl_z = t115 == 0; fl_s = ((int32_t)t115 < 0);
    goto L_57d076;
    }
    fl_z = t115 == 0; fl_s = ((int32_t)t115 < 0);
    goto L_57d024;
    L_57d0d2: COVX(0x57d0d2);
    /* 57d0d2 mov esi, dword ptr [ebp + 0x8] */
    esi = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 57d0d5 mov eax, dword ptr [esi + 0x38] */
    eax = rd32(g + (uint32_t)(esi + 0x38u));
    /* 57d0d8 fld dword ptr [eax + 0xdc] */
    const double t116 = (double)ldf(g + (uint32_t)(eax + 0xdcu));
    /* 57d0de fadd qword ptr [0x905b70] */
    const double t117 = R(t116 + ldd(g + (uint32_t)(0x905b70u)));
    /* 57d0e4 fld dword ptr [edi + 0x44] */
    const double t118 = (double)ldf(g + (uint32_t)(edi + 0x44u));
    /* 57d0e7 fcomp st(1) */
    const unsigned t119 = cmpcc(t118, t117);
    /* 57d0e9 fnstsw ax */
    ax_sw = swbase | t119 | (((top0 - 1u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 57d0eb test ah, 0x5 */
    /* 57d0ee jp 0x57d0f5 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t117; x[0] = n0_; }
    goto L_57d0f5;
    }
    { const double n0_ = t117; x[0] = n0_; }
    goto L_57d0f0;
    L_57d076: COVX(0x57d076);
    /* 57d076 mov ebx, dword ptr [ecx + 0x34] */
    ebx = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 57d079 mov esi, dword ptr [ebx + 0xc] */
    esi = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 57d07c add esi, 0x5800 */
    const uint32_t t120 = (uint32_t)(esi + 0x5800u);
    esi = t120;
    /* 57d082 mov ecx, esi */
    ecx = esi;
    /* 57d084 call 0x42aab0 */
    CALL(sub_42aab0, 0x42aab0u, 0x57d089u, 0, 1);
    /* 57d089 fmul qword ptr [0x906988] */
    const double t121 = R(x[0] * ldd(g + (uint32_t)(0x906988u)));
    /* 57d08f mov ecx, esi */
    ecx = esi;
    /* 57d091 fadd dword ptr [ebx + 0x14] */
    const double t122 = R(t121 + (double)ldf(g + (uint32_t)(ebx + 0x14u)));
    /* 57d094 fstp dword ptr [edi + 0x40] */
    stf(g + (uint32_t)(edi + 0x40u), (float)t122);
    /* 57d097 fld dword ptr [ebx + 0x18] */
    const double t123 = (double)ldf(g + (uint32_t)(ebx + 0x18u));
    /* 57d09a fadd qword ptr [0x9052d8] */
    const double t124 = R(t123 + ldd(g + (uint32_t)(0x9052d8u)));
    /* 57d0a0 fstp dword ptr [edi + 0x44] */
    stf(g + (uint32_t)(edi + 0x44u), (float)t124);
    /* 57d0a3 call 0x42ac30 */
    CALL(sub_42ac30, 0x42ac30u, 0x57d0a8u, 0, 1);
    /* 57d0a8 fmul qword ptr [0x906988] */
    const double t125 = R(x[0] * ldd(g + (uint32_t)(0x906988u)));
    /* 57d0ae fadd dword ptr [ebx + 0x1c] */
    const double t126 = R(t125 + (double)ldf(g + (uint32_t)(ebx + 0x1cu)));
    /* 57d0b1 jmp 0x57d0cf */
    { const double n0_ = t126; x[0] = n0_; }
    fl_z = t120 == 0; fl_s = ((int32_t)t120 < 0);
    goto L_57d0cf;
    L_57d024: COVX(0x57d024);
    /* 57d024 mov esi, dword ptr [ecx + 0x34] */
    esi = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 57d027 mov ebx, dword ptr [esi + 0xc] */
    ebx = rd32(g + (uint32_t)(esi + 0xcu));
    /* 57d02a add ebx, 0x5800 */
    const uint32_t t127 = (uint32_t)(ebx + 0x5800u);
    ebx = t127;
    /* 57d030 mov ecx, ebx */
    ecx = ebx;
    /* 57d032 call 0x42aab0 */
    CALL(sub_42aab0, 0x42aab0u, 0x57d037u, 0, 1);
    /* 57d037 fmul qword ptr [0x905e60] */
    const double t128 = R(x[0] * ldd(g + (uint32_t)(0x905e60u)));
    /* 57d03d mov ecx, ebx */
    ecx = ebx;
    /* 57d03f fadd dword ptr [esi + 0x14] */
    const double t129 = R(t128 + (double)ldf(g + (uint32_t)(esi + 0x14u)));
    /* 57d042 fstp dword ptr [edi + 0x40] */
    stf(g + (uint32_t)(edi + 0x40u), (float)t129);
    /* 57d045 fld dword ptr [esi + 0x18] */
    const double t130 = (double)ldf(g + (uint32_t)(esi + 0x18u));
    /* 57d048 fadd qword ptr [0x9052d0] */
    const double t131 = R(t130 + ldd(g + (uint32_t)(0x9052d0u)));
    /* 57d04e fstp dword ptr [edi + 0x44] */
    stf(g + (uint32_t)(edi + 0x44u), (float)t131);
    /* 57d051 call 0x42ac30 */
    CALL(sub_42ac30, 0x42ac30u, 0x57d056u, 0, 1);
    /* 57d056 fmul qword ptr [0x905e60] */
    const double t132 = R(x[0] * ldd(g + (uint32_t)(0x905e60u)));
    /* 57d05c fadd dword ptr [esi + 0x1c] */
    const double t133 = R(t132 + (double)ldf(g + (uint32_t)(esi + 0x1cu)));
    /* 57d05f fstp dword ptr [edi + 0x48] */
    stf(g + (uint32_t)(edi + 0x48u), (float)t133);
    /* 57d062 mov ecx, dword ptr [edi + 0x40] */
    ecx = rd32(g + (uint32_t)(edi + 0x40u));
    /* 57d065 mov dword ptr [edi + 0x14], ecx */
    wr32(g + (uint32_t)(edi + 0x14u), ecx);
    /* 57d068 mov edx, dword ptr [edi + 0x44] */
    edx = rd32(g + (uint32_t)(edi + 0x44u));
    /* 57d06b mov dword ptr [edi + 0x18], edx */
    wr32(g + (uint32_t)(edi + 0x18u), edx);
    /* 57d06e mov eax, dword ptr [edi + 0x48] */
    eax = rd32(g + (uint32_t)(edi + 0x48u));
    /* 57d071 mov dword ptr [edi + 0x1c], eax */
    wr32(g + (uint32_t)(edi + 0x1cu), eax);
    /* 57d074 jmp 0x57d0d2 */
    fl_z = t127 == 0; fl_s = ((int32_t)t127 < 0);
    goto L_57d0d2;
    L_57d0f5: COVX(0x57d0f5);
    /* 57d0f5 fstp st(0) */
    goto L_57d0f7;
    L_57d0f0: COVX(0x57d0f0);
    /* 57d0f0 fstp dword ptr [edi + 0x44] */
    stf(g + (uint32_t)(edi + 0x44u), (float)x[0]);
    /* 57d0f3 jmp 0x57d0f7 */
    goto L_57d0f7;
    L_57d0f7: COVX(0x57d0f7);
    /* 57d0f7 mov ebx, dword ptr [esi + 0x38] */
    ebx = rd32(g + (uint32_t)(esi + 0x38u));
    /* 57d0fa mov ecx, 0x800 */
    ecx = 0x800u;
    /* 57d0ff test word ptr [ebx + 0x40], cx */
    const uint32_t t134 = (rd16z(g + (uint32_t)(ebx + 0x40u)) & (ecx & 0xFFFFu));
    /* 57d103 je 0x57d113 */
    if (t134 == 0) {
    fl_z = t134 == 0; fl_s = ((int32_t)t134 < 0);
    goto L_57d113;
    }
    fl_z = t134 == 0; fl_s = ((int32_t)t134 < 0);
    goto L_57d105;
    L_57d113: COVX(0x57d113);
    /* 57d113 cmp dword ptr [0x1aed31c], 0x0 */
    const uint32_t t135 = rd32(g + (uint32_t)(0x1aed31cu));
    const uint32_t t136 = 0x0u;
    /* 57d11a je 0x57d12a */
    if (t135 == t136) {
    fl_z = (uint32_t)t135 == (uint32_t)t136; fl_s = ((int32_t)(uint32_t)(t135 - t136) < 0);
    goto L_57d12a;
    }
    fl_z = (uint32_t)t135 == (uint32_t)t136; fl_s = ((int32_t)(uint32_t)(t135 - t136) < 0);
    goto L_57d11c;
    L_57d105: COVX(0x57d105);
    /* 57d105 fld dword ptr [0x1293b34] */
    const double t137 = (double)ldf(g + (uint32_t)(0x1293b34u));
    /* 57d10b fstp dword ptr [edi + 0x84] */
    stf(g + (uint32_t)(edi + 0x84u), (float)t137);
    /* 57d111 jmp 0x57d15f */
    goto L_57d15f;
    L_57d12a: COVX(0x57d12a);
    /* 57d12a fld dword ptr [edi + 0x84] */
    const double t138 = (double)ldf(g + (uint32_t)(edi + 0x84u));
    /* 57d130 fadd qword ptr [0x9054b0] */
    const double t139 = R(t138 + ldd(g + (uint32_t)(0x9054b0u)));
    /* 57d136 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t139);
    /* 57d13a fld dword ptr [esp + 0x14] */
    const double t140 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 57d13e fst dword ptr [edi + 0x84] */
    stf(g + (uint32_t)(edi + 0x84u), (float)t140);
    /* 57d144 fld dword ptr [0x1255cdc] */
    const double t141 = (double)ldf(g + (uint32_t)(0x1255cdcu));
    /* 57d14a fcom st(1) */
    const unsigned t142 = cmpcc(t141, t140);
    /* 57d14c fnstsw ax */
    ax_sw = swbase | t142 | (((top0 - 2u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 57d14e fstp st(1) */
    /* 57d150 test ah, 0x5 */
    /* 57d153 jp 0x57d15d */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t141; x[0] = n0_; }
    goto L_57d15d;
    }
    { const double n0_ = t141; x[0] = n0_; }
    goto L_57d155;
    L_57d11c: COVX(0x57d11c);
    /* 57d11c fld dword ptr [0xb5d148] */
    const double t143 = (double)ldf(g + (uint32_t)(0xb5d148u));
    /* 57d122 fstp dword ptr [edi + 0x84] */
    stf(g + (uint32_t)(edi + 0x84u), (float)t143);
    /* 57d128 jmp 0x57d15f */
    goto L_57d15f;
    L_57d15f: COVX(0x57d15f);
    /* 57d15f fld dword ptr [edi + 0x40] */
    const double t144 = (double)ldf(g + (uint32_t)(edi + 0x40u));
    /* 57d162 mov edx, 0x400 */
    edx = 0x400u;
    /* 57d167 fsub dword ptr [edi + 0x14] */
    const double t145 = R(t144 - (double)ldf(g + (uint32_t)(edi + 0x14u)));
    /* 57d16a fmul dword ptr [edi + 0x84] */
    const double t146 = R(t145 * (double)ldf(g + (uint32_t)(edi + 0x84u)));
    /* 57d170 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t146);
    /* 57d174 test word ptr [ebx + 0x40], dx */
    const uint32_t t147 = (rd16z(g + (uint32_t)(ebx + 0x40u)) & (edx & 0xFFFFu));
    /* 57d178 je 0x57d19d */
    if (t147 == 0) {
    fl_z = t147 == 0; fl_s = ((int32_t)t147 < 0);
    goto L_57d19d;
    }
    fl_z = t147 == 0; fl_s = ((int32_t)t147 < 0);
    goto L_57d17a;
    L_57d15d: COVX(0x57d15d);
    /* 57d15d fstp st(0) */
    goto L_57d15f;
    L_57d155: COVX(0x57d155);
    /* 57d155 fstp dword ptr [edi + 0x84] */
    stf(g + (uint32_t)(edi + 0x84u), (float)x[0]);
    /* 57d15b jmp 0x57d15f */
    goto L_57d15f;
    L_57d19d: COVX(0x57d19d);
    /* 57d19d fld dword ptr [edi + 0x44] */
    const double t148 = (double)ldf(g + (uint32_t)(edi + 0x44u));
    /* 57d1a0 fsub dword ptr [edi + 0x18] */
    const double t149 = R(t148 - (double)ldf(g + (uint32_t)(edi + 0x18u)));
    /* 57d1a3 fmul qword ptr [0x905030] */
    const double t150 = R(t149 * ldd(g + (uint32_t)(0x905030u)));
    { const double n0_ = t150; x[0] = n0_; }
    goto L_57d1a9;
    L_57d17a: COVX(0x57d17a);
    /* 57d17a fld dword ptr [edi + 0x44] */
    const double t151 = (double)ldf(g + (uint32_t)(edi + 0x44u));
    /* 57d17d fsub dword ptr [edi + 0x18] */
    const double t152 = R(t151 - (double)ldf(g + (uint32_t)(edi + 0x18u)));
    /* 57d180 fld qword ptr [0x905090] */
    const double t153 = ldd(g + (uint32_t)(0x905090u));
    /* 57d186 fcomp st(1) */
    const unsigned t154 = cmpcc(t153, t152);
    /* 57d188 fnstsw ax */
    ax_sw = swbase | t154 | (((top0 - 1u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 57d18a test ah, 0x41 */
    /* 57d18d jne 0x57d19b */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t152; x[0] = n0_; }
    goto L_57d19b;
    }
    { const double n0_ = t152; x[0] = n0_; }
    goto L_57d18f;
    L_57d1a9: COVX(0x57d1a9);
    /* 57d1a9 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)x[0]);
    /* 57d1ad lea eax, [esp + 0x18] */
    eax = (uint32_t)(esp + 0x18u);
    /* 57d1b1 fld dword ptr [edi + 0x48] */
    const double t155 = (double)ldf(g + (uint32_t)(edi + 0x48u));
    /* 57d1b4 fsub dword ptr [edi + 0x1c] */
    const double t156 = R(t155 - (double)ldf(g + (uint32_t)(edi + 0x1cu)));
    /* 57d1b7 fmul dword ptr [edi + 0x84] */
    const double t157 = R(t156 * (double)ldf(g + (uint32_t)(edi + 0x84u)));
    /* 57d1bd fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t157);
    /* 57d1c1 call 0x77fc30 */
    CALL(sub_77fc30, 0x77fc30u, 0x57d1c6u, 0, 1);
    /* 57d1c6 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)x[0]);
    /* 57d1ca fld dword ptr [0x8af004] */
    const double t158 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 57d1d0 fld dword ptr [esp + 0x10] */
    const double t159 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 57d1d4 fcom st(1) */
    const unsigned t160 = cmpcc(t159, t158);
    /* 57d1d6 fnstsw ax */
    ax_sw = swbase | t160 | (((top0 - 2u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 57d1d8 fstp st(1) */
    /* 57d1da test ah, 0x41 */
    /* 57d1dd jne 0x57d22e */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t159; x[0] = n0_; }
    goto L_57d22e;
    }
    { const double n0_ = t159; x[0] = n0_; }
    goto L_57d1df;
    L_57d19b: COVX(0x57d19b);
    /* 57d19b fstp st(0) */
    goto L_57d19d;
    L_57d18f: COVX(0x57d18f);
    /* 57d18f fld qword ptr [0x905030] */
    const double t161 = ldd(g + (uint32_t)(0x905030u));
    /* 57d195 fmul st(1), st */
    const double t162 = R(x[0] * t161);
    /* 57d197 fmulp st(1), st */
    const double t163 = R(t162 * t161);
    /* 57d199 jmp 0x57d1a9 */
    { const double n0_ = t163; x[0] = n0_; }
    goto L_57d1a9;
    L_57d22e: COVX(0x57d22e);
    /* 57d22e fld dword ptr [edi + 0x14] */
    const double t164 = (double)ldf(g + (uint32_t)(edi + 0x14u));
    /* 57d231 fadd dword ptr [esp + 0x18] */
    const double t165 = R(t164 + (double)ldf(g + (uint32_t)(esp + 0x18u)));
    /* 57d235 fstp dword ptr [edi + 0x14] */
    stf(g + (uint32_t)(edi + 0x14u), (float)t165);
    /* 57d238 fld dword ptr [esp + 0x1c] */
    const double t166 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 57d23c fadd dword ptr [edi + 0x18] */
    const double t167 = R(t166 + (double)ldf(g + (uint32_t)(edi + 0x18u)));
    /* 57d23f fstp dword ptr [edi + 0x18] */
    stf(g + (uint32_t)(edi + 0x18u), (float)t167);
    /* 57d242 fld dword ptr [edi + 0x1c] */
    const double t168 = (double)ldf(g + (uint32_t)(edi + 0x1cu));
    /* 57d245 fadd dword ptr [esp + 0x20] */
    const double t169 = R(t168 + (double)ldf(g + (uint32_t)(esp + 0x20u)));
    /* 57d249 fstp dword ptr [edi + 0x1c] */
    stf(g + (uint32_t)(edi + 0x1cu), (float)t169);
    /* 57d24c cmp dword ptr [edi + 0x88], 0x0 */
    const uint32_t t170 = rd32(g + (uint32_t)(edi + 0x88u));
    const uint32_t t171 = 0x0u;
    /* 57d253 je 0x57d283 */
    if (t170 == t171) {
    fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
    goto L_57d283;
    }
    fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
    goto L_57d255;
    L_57d1df: COVX(0x57d1df);
    /* 57d1df fld dword ptr [0x1286dd4] */
    const double t172 = (double)ldf(g + (uint32_t)(0x1286dd4u));
    /* 57d1e5 fcom st(1) */
    const unsigned t173 = cmpcc(t172, x[0]);
    /* 57d1e7 fnstsw ax */
    ax_sw = swbase | t173 | (((top0 - 2u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 57d1e9 test ah, 0x5 */
    /* 57d1ec jp 0x57d22c */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t172; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    goto L_57d22c;
    }
    { const double n0_ = t172; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    goto L_57d1ee;
    L_57d283: COVX(0x57d283);
    /* 57d283 mov ecx, 0x800 */
    ecx = 0x800u;
    /* 57d288 test word ptr [ebx + 0x40], cx */
    const uint32_t t174 = (rd16z(g + (uint32_t)(ebx + 0x40u)) & (ecx & 0xFFFFu));
    /* 57d28c jne 0x57d2b9 */
    if (t174 != 0) {
    fl_z = t174 == 0; fl_s = ((int32_t)t174 < 0);
    goto L_57d2b9;
    }
    fl_z = t174 == 0; fl_s = ((int32_t)t174 < 0);
    goto L_57d28e;
    L_57d255: COVX(0x57d255);
    /* 57d255 fcomp dword ptr [0x109e000] */
    const unsigned t175 = cmpcc(x[0], (double)ldf(g + (uint32_t)(0x109e000u)));
    /* 57d25b fnstsw ax */
    ax_sw = swbase | t175 | (((top0 - 0u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 57d25d test ah, 0x41 */
    /* 57d260 je 0x57d26d */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    goto L_57d26d;
    }
    goto L_57d262;
    L_57d22c: COVX(0x57d22c);
    /* 57d22c fstp st(0) */
    { const double n0_ = x[1]; x[0] = n0_; }
    goto L_57d22e;
    L_57d1ee: COVX(0x57d1ee);
    /* 57d1ee fstp st(1) */
    /* 57d1f0 lea esi, [esp + 0x18] */
    esi = (uint32_t)(esp + 0x18u);
    /* 57d1f4 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)x[0]);
    /* 57d1f8 call 0x77f3a0 */
    CALL(sub_77f3a0, 0x77f3a0u, 0x57d1fdu, 0, 1);
    /* 57d1fd fstp st(0) */
    /* 57d1ff mov esi, dword ptr [ebp + 0x8] */
    esi = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 57d202 fld dword ptr [esp + 0x18] */
    const double t176 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 57d206 fld qword ptr [0x904dd8] */
    const double t177 = ldd(g + (uint32_t)(0x904dd8u));
    /* 57d20c fmul st(1), st */
    const double t178 = R(t176 * t177);
    /* 57d20e fxch st(1) */
    /* 57d210 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t178);
    /* 57d214 fld dword ptr [esp + 0x1c] */
    const double t179 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 57d218 fmul st, st(1) */
    const double t180 = R(t179 * t177);
    /* 57d21a fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t180);
    /* 57d21e fmul dword ptr [esp + 0x20] */
    const double t181 = R(t177 * (double)ldf(g + (uint32_t)(esp + 0x20u)));
    /* 57d222 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t181);
    /* 57d226 fld dword ptr [esp + 0x10] */
    const double t182 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 57d22a jmp 0x57d22e */
    { const double n0_ = t182; x[0] = n0_; }
    goto L_57d22e;
    L_57d2b9: COVX(0x57d2b9);
    /* 57d2b9 fstp st(0) */
    goto L_57d2bb;
    L_57d28e: COVX(0x57d28e);
    /* 57d28e fcomp dword ptr [0x165df94] */
    const unsigned t183 = cmpcc(x[0], (double)ldf(g + (uint32_t)(0x165df94u)));
    /* 57d294 fnstsw ax */
    ax_sw = swbase | t183 | (((top0 - 0u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 57d296 test ah, 0x5 */
    /* 57d299 jp 0x57d2bb */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_57d2bb;
    }
    goto L_57d29b;
    L_57d26d: COVX(0x57d26d);
    /* 57d26d mov dword ptr [edi + 0x88], 0x0 */
    wr32(g + (uint32_t)(edi + 0x88u), 0x0u);
    /* 57d277 call 0x47e750 */
    CALL(sub_47e750, 0x47e750u, 0x57d27cu, 0, 0);
    /* 57d27c pop edi */
    const uint32_t t184 = rd32(g + esp);
    esp += 4;
    edi = t184;
    /* 57d27d pop esi */
    const uint32_t t185 = rd32(g + esp);
    esp += 4;
    esi = t185;
    /* 57d27e pop ebx */
    const uint32_t t186 = rd32(g + esp);
    esp += 4;
    ebx = t186;
    /* 57d27f mov esp, ebp */
    esp = ebp;
    /* 57d281 pop ebp */
    const uint32_t t187 = rd32(g + esp);
    esp += 4;
    ebp = t187;
    /* 57d282 ret  */
    esp += 4;
    goto out;
    L_57d262: COVX(0x57d262);
    /* 57d262 mov eax, 0x800 */
    eax = 0x800u;
    /* 57d267 test word ptr [ebx + 0x40], ax */
    const uint32_t t188 = (rd16z(g + (uint32_t)(ebx + 0x40u)) & (eax & 0xFFFFu));
    /* 57d26b je 0x57d2c3 */
    if (t188 == 0) {
    fl_z = t188 == 0; fl_s = ((int32_t)t188 < 0);
    goto L_57d2c3;
    }
    fl_z = t188 == 0; fl_s = ((int32_t)t188 < 0);
    goto L_57d26d;
    L_57d2bb: COVX(0x57d2bb);
    /* 57d2bb call 0x53e020 */
    CALL(sub_53e020, 0x53e020u, 0x57d2c0u, 0, 0);
    /* 57d2c0 mov esi, dword ptr [ebp + 0x8] */
    esi = rd32(g + (uint32_t)(ebp + 0x8u));
    goto L_57d2c3;
    L_57d29b: COVX(0x57d29b);
    /* 57d29b mov dword ptr [edi + 0x88], 0x1 */
    wr32(g + (uint32_t)(edi + 0x88u), 0x1u);
    /* 57d2a5 call 0x53e020 */
    CALL(sub_53e020, 0x53e020u, 0x57d2aau, 0, 0);
    /* 57d2aa mov esi, dword ptr [ebp + 0x8] */
    esi = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 57d2ad call 0x47e750 */
    CALL(sub_47e750, 0x47e750u, 0x57d2b2u, 0, 0);
    /* 57d2b2 pop edi */
    const uint32_t t189 = rd32(g + esp);
    esp += 4;
    edi = t189;
    /* 57d2b3 pop esi */
    const uint32_t t190 = rd32(g + esp);
    esp += 4;
    esi = t190;
    /* 57d2b4 pop ebx */
    const uint32_t t191 = rd32(g + esp);
    esp += 4;
    ebx = t191;
    /* 57d2b5 mov esp, ebp */
    esp = ebp;
    /* 57d2b7 pop ebp */
    const uint32_t t192 = rd32(g + esp);
    esp += 4;
    ebp = t192;
    /* 57d2b8 ret  */
    esp += 4;
    goto out;
    L_57d2c3: COVX(0x57d2c3);
    /* 57d2c3 call 0x47e750 */
    CALL(sub_47e750, 0x47e750u, 0x57d2c8u, 0, 0);
    /* 57d2c8 pop edi */
    const uint32_t t193 = rd32(g + esp);
    esp += 4;
    edi = t193;
    /* 57d2c9 pop esi */
    const uint32_t t194 = rd32(g + esp);
    esp += 4;
    esi = t194;
    /* 57d2ca pop ebx */
    const uint32_t t195 = rd32(g + esp);
    esp += 4;
    ebx = t195;
    /* 57d2cb mov esp, ebp */
    esp = ebp;
    /* 57d2cd pop ebp */
    const uint32_t t196 = rd32(g + esp);
    esp += 4;
    ebp = t196;
    /* 57d2ce ret  */
    esp += 4;
    goto out;

out:
    X86C_EPILOGUE
}
void *sub_57cd50(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x57CD50U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_57cd50(s, g, SELF, 1); else body_57cd50(s, g, SELF, 0);
    return memory;
}

static inline __attribute__((always_inline)) void body_5501a0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_5501a0: COVX(0x5501a0);
    /* 5501a0 mov ecx, dword ptr [esp + 0x4] */
    ecx = rd32(g + (uint32_t)(esp + 0x4u));
    /* 5501a4 mov eax, dword ptr [ecx + 0x34] */
    eax = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 5501a7 mov edx, dword ptr [eax + 0x5c] */
    edx = rd32(g + (uint32_t)(eax + 0x5cu));
    /* 5501aa mov al, byte ptr [edx + 0xdd] */
    eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(edx + 0xddu)]) & 0xFFu) << 0);
    /* 5501b0 test al, al */
    const uint32_t t0 = (((eax >> 0) & 0xFFu) & ((eax >> 0) & 0xFFu));
    /* 5501b2 je 0x5501b8 */
    if (t0 == 0) {
    fl_z = t0 == 0; fl_s = ((int8_t)t0 < 0);
    goto L_5501b8;
    }
    fl_z = t0 == 0; fl_s = ((int8_t)t0 < 0);
    goto L_5501b4;
    L_5501b8: COVX(0x5501b8);
    /* 5501b8 mov dword ptr [esp + 0x4], ecx */
    wr32(g + (uint32_t)(esp + 0x4u), ecx);
    /* 5501bc jmp 0x53ceb0 */
    goto L_53ceb0;
    L_5501b4: COVX(0x5501b4);
    /* 5501b4 cmp al, 0x4 */
    const uint32_t t1 = ((eax >> 0) & 0xFFu);
    const uint32_t t2 = 0x4u;
    /* 5501b6 jne 0x5501c1 */
    if ((uint8_t)t1 != (uint8_t)t2) {
    fl_z = (uint8_t)t1 == (uint8_t)t2; fl_s = ((int8_t)(uint8_t)(t1 - t2) < 0);
    goto L_5501c1;
    }
    fl_z = (uint8_t)t1 == (uint8_t)t2; fl_s = ((int8_t)(uint8_t)(t1 - t2) < 0);
    goto L_5501b8;
    L_53ceb0: COVX(0x53ceb0);
    /* 53ceb0 push ebp */
    const uint32_t t3 = ebp;
    esp -= 4; wr32(g + esp, t3);
    /* 53ceb1 mov ebp, esp */
    ebp = esp;
    /* 53ceb3 and esp, -0x8 */
    const uint32_t t4 = (uint32_t)(esp & 0xfffffff8u);
    esp = t4;
    /* 53ceb6 sub esp, 0xc4 */
    const uint32_t t5 = (uint32_t)(esp - 0xc4u);
    const uint32_t t6 = esp;
    esp = t5;
    /* 53cebc mov eax, dword ptr [ebp + 0x8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 53cebf push ebx */
    const uint32_t t7 = ebx;
    esp -= 4; wr32(g + esp, t7);
    /* 53cec0 push esi */
    const uint32_t t8 = esi;
    esp -= 4; wr32(g + esp, t8);
    /* 53cec1 push edi */
    const uint32_t t9 = edi;
    esp -= 4; wr32(g + esp, t9);
    /* 53cec2 mov edi, dword ptr [eax + 0x34] */
    edi = rd32(g + (uint32_t)(eax + 0x34u));
    /* 53cec5 test dword ptr [edi + 0xa0], 0x100000 */
    const uint32_t t10 = (rd32(g + (uint32_t)(edi + 0xa0u)) & 0x100000u);
    /* 53cecf mov ecx, dword ptr [edi + 0x5c] */
    ecx = rd32(g + (uint32_t)(edi + 0x5cu));
    /* 53ced2 lea esi, [edi + 0x77c] */
    esi = (uint32_t)(edi + 0x77cu);
    /* 53ced8 mov dword ptr [esp + 0x2c], ecx */
    wr32(g + (uint32_t)(esp + 0x2cu), ecx);
    /* 53cedc je 0x53d654 */
    if (t10 == 0) {
    fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
    goto L_53d654;
    }
    fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
    goto L_53cee2;
    L_5501c1: COVX(0x5501c1);
    /* 5501c1 ret  */
    esp += 4;
    goto out;
    L_53d654: COVX(0x53d654);
    /* 53d654 pop edi */
    const uint32_t t11 = rd32(g + esp);
    esp += 4;
    edi = t11;
    /* 53d655 pop esi */
    const uint32_t t12 = rd32(g + esp);
    esp += 4;
    esi = t12;
    /* 53d656 pop ebx */
    const uint32_t t13 = rd32(g + esp);
    esp += 4;
    ebx = t13;
    /* 53d657 mov esp, ebp */
    esp = ebp;
    /* 53d659 pop ebp */
    const uint32_t t14 = rd32(g + esp);
    esp += 4;
    ebp = t14;
    /* 53d65a ret  */
    esp += 4;
    goto out;
    L_53cee2: COVX(0x53cee2);
    /* 53cee2 fld dword ptr [edi + 0x70c] */
    const double t15 = (double)ldf(g + (uint32_t)(edi + 0x70cu));
    /* 53cee8 lea eax, [edi + 0x70c] */
    eax = (uint32_t)(edi + 0x70cu);
    /* 53ceee fadd dword ptr [esi] */
    const double t16 = R(t15 + (double)ldf(g + (uint32_t)(esi)));
    /* 53cef0 lea ebx, [esp + 0x38] */
    ebx = (uint32_t)(esp + 0x38u);
    /* 53cef4 mov dword ptr [esp + 0x18], eax */
    wr32(g + (uint32_t)(esp + 0x18u), eax);
    /* 53cef8 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t16);
    /* 53cefc fld dword ptr [edi + 0x710] */
    const double t17 = (double)ldf(g + (uint32_t)(edi + 0x710u));
    /* 53cf02 fadd dword ptr [esi + 0x4] */
    const double t18 = R(t17 + (double)ldf(g + (uint32_t)(esi + 0x4u)));
    /* 53cf05 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t18);
    /* 53cf09 fld dword ptr [edi + 0x714] */
    const double t19 = (double)ldf(g + (uint32_t)(edi + 0x714u));
    /* 53cf0f fadd dword ptr [esi + 0x8] */
    const double t20 = R(t19 + (double)ldf(g + (uint32_t)(esi + 0x8u)));
    /* 53cf12 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t20);
    /* 53cf16 call 0x77fb00 */
    CALL(sub_77fb00, 0x77fb00u, 0x53cf1bu, 0, 0);
    /* 53cf1b lea ebx, [esp + 0x30] */
    ebx = (uint32_t)(esp + 0x30u);
    /* 53cf1f lea esi, [esp + 0x1c] */
    esi = (uint32_t)(esp + 0x1cu);
    /* 53cf23 call 0x77fb00 */
    CALL(sub_77fb00, 0x77fb00u, 0x53cf28u, 0, 0);
    /* 53cf28 fld dword ptr [0x907568] */
    const double t21 = (double)ldf(g + (uint32_t)(0x907568u));
    /* 53cf2e mov ecx, dword ptr [0x2670544] */
    ecx = rd32(g + (uint32_t)(0x2670544u));
    /* 53cf34 fst dword ptr [esp + 0x40] */
    stf(g + (uint32_t)(esp + 0x40u), (float)t21);
    /* 53cf38 mov edx, dword ptr [ecx + 0xc] */
    edx = rd32(g + (uint32_t)(ecx + 0xcu));
    /* 53cf3b mov eax, dword ptr [edi + 0x700] */
    eax = rd32(g + (uint32_t)(edi + 0x700u));
    /* 53cf41 and edx, 0x3ffffff */
    const uint32_t t22 = (uint32_t)(edx & 0x3ffffffu);
    edx = t22;
    /* 53cf47 or edx, 0x94000000 */
    const uint32_t t23 = (uint32_t)(edx | 0x94000000u);
    edx = t23;
    /* 53cf4d mov dword ptr [ecx + 0xc], edx */
    wr32(g + (uint32_t)(ecx + 0xcu), edx);
    /* 53cf50 fld dword ptr [0x8ab9c8] */
    const double t24 = (double)ldf(g + (uint32_t)(0x8ab9c8u));
    /* 53cf56 cmp word ptr [edi + 0x726], 0xa */
    const uint32_t t25 = rd16z(g + (uint32_t)(edi + 0x726u));
    const uint32_t t26 = 0xau;
    /* 53cf5e fst dword ptr [esp + 0x44] */
    stf(g + (uint32_t)(esp + 0x44u), (float)t24);
    /* 53cf62 fld dword ptr [0x145d484] */
    const double t27 = (double)ldf(g + (uint32_t)(0x145d484u));
    /* 53cf68 mov dword ptr [esp + 0x54], eax */
    wr32(g + (uint32_t)(esp + 0x54u), eax);
    /* 53cf6c fst dword ptr [esp + 0x48] */
    stf(g + (uint32_t)(esp + 0x48u), (float)t27);
    /* 53cf70 mov dword ptr [esp + 0x6c], eax */
    wr32(g + (uint32_t)(esp + 0x6cu), eax);
    /* 53cf74 fld dword ptr [0x8af004] */
    const double t28 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 53cf7a mov dword ptr [esp + 0x84], eax */
    wr32(g + (uint32_t)(esp + 0x84u), eax);
    /* 53cf81 fst dword ptr [esp + 0x4c] */
    stf(g + (uint32_t)(esp + 0x4cu), (float)t28);
    /* 53cf85 mov dword ptr [esp + 0x9c], eax */
    wr32(g + (uint32_t)(esp + 0x9cu), eax);
    /* 53cf8c fst dword ptr [esp + 0x50] */
    stf(g + (uint32_t)(esp + 0x50u), (float)t28);
    /* 53cf90 fxch st(3) */
    /* 53cf92 fst dword ptr [esp + 0x58] */
    stf(g + (uint32_t)(esp + 0x58u), (float)t21);
    /* 53cf96 fst dword ptr [esp + 0x5c] */
    stf(g + (uint32_t)(esp + 0x5cu), (float)t21);
    /* 53cf9a fxch st(1) */
    /* 53cf9c fst dword ptr [esp + 0x60] */
    stf(g + (uint32_t)(esp + 0x60u), (float)t27);
    /* 53cfa0 fxch st(3) */
    /* 53cfa2 fst dword ptr [esp + 0x64] */
    stf(g + (uint32_t)(esp + 0x64u), (float)t28);
    /* 53cfa6 fld1  */
    /* 53cfa8 fst dword ptr [esp + 0x68] */
    stf(g + (uint32_t)(esp + 0x68u), (float)1.0);
    /* 53cfac fxch st(3) */
    /* 53cfae fst dword ptr [esp + 0x70] */
    stf(g + (uint32_t)(esp + 0x70u), (float)t24);
    /* 53cfb2 fst dword ptr [esp + 0x74] */
    stf(g + (uint32_t)(esp + 0x74u), (float)t24);
    /* 53cfb6 fxch st(4) */
    /* 53cfb8 fst dword ptr [esp + 0x78] */
    stf(g + (uint32_t)(esp + 0x78u), (float)t27);
    /* 53cfbc fxch st(3) */
    /* 53cfbe fst dword ptr [esp + 0x7c] */
    stf(g + (uint32_t)(esp + 0x7cu), (float)1.0);
    /* 53cfc2 fxch st(1) */
    /* 53cfc4 fstp dword ptr [esp + 0x80] */
    stf(g + (uint32_t)(esp + 0x80u), (float)t28);
    /* 53cfcb fxch st(3) */
    /* 53cfcd fstp dword ptr [esp + 0x88] */
    stf(g + (uint32_t)(esp + 0x88u), (float)t24);
    /* 53cfd4 fstp dword ptr [esp + 0x8c] */
    stf(g + (uint32_t)(esp + 0x8cu), (float)t21);
    /* 53cfdb fstp dword ptr [esp + 0x90] */
    stf(g + (uint32_t)(esp + 0x90u), (float)t27);
    /* 53cfe2 fst dword ptr [esp + 0x94] */
    stf(g + (uint32_t)(esp + 0x94u), (float)1.0);
    /* 53cfe9 fstp dword ptr [esp + 0x98] */
    stf(g + (uint32_t)(esp + 0x98u), (float)1.0);
    /* 53cff0 je 0x53d1ba */
    if ((uint16_t)t25 == (uint16_t)t26) {
    fl_z = (uint16_t)t25 == (uint16_t)t26; fl_s = ((int16_t)(uint16_t)(t25 - t26) < 0);
    goto L_53d1ba;
    }
    fl_z = (uint16_t)t25 == (uint16_t)t26; fl_s = ((int16_t)(uint16_t)(t25 - t26) < 0);
    goto L_53cff6;
    L_53d1ba: COVX(0x53d1ba);
    /* 53d1ba mov ebx, dword ptr [0x1a557fc] */
    ebx = rd32(g + (uint32_t)(0x1a557fcu));
    goto L_53d1c0;
    L_53cff6: COVX(0x53cff6);
    /* 53cff6 mov eax, dword ptr [0x1a557fc] */
    eax = rd32(g + (uint32_t)(0x1a557fcu));
    /* 53cffb push 0x0 */
    const uint32_t t29 = 0x0u;
    esp -= 4; wr32(g + esp, t29);
    /* 53cffd lea ecx, [edi + 0x738] */
    ecx = (uint32_t)(edi + 0x738u);
    /* 53d003 lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 53d007 call 0x426cc0 */
    CALL(sub_426cc0, 0x426cc0u, 0x53d00cu, 0, 0);
    /* 53d00c fld dword ptr [esp + 0x24] */
    const double t30 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 53d010 mov eax, dword ptr [ebp + 0x8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 53d013 mov ecx, dword ptr [eax + 0x34] */
    ecx = rd32(g + (uint32_t)(eax + 0x34u));
    /* 53d016 mov edx, 0x8000 */
    edx = 0x8000u;
    /* 53d01b add esp, 0x4 */
    const uint32_t t31 = (uint32_t)(esp + 0x4u);
    esp = t31;
    /* 53d01e test word ptr [ecx + 0x4], dx */
    const uint32_t t32 = (rd16z(g + (uint32_t)(ecx + 0x4u)) & (edx & 0xFFFFu));
    /* 53d022 je 0x53d02c */
    if (t32 == 0) {
    { const double n0_ = t30; x[0] = n0_; }
    fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
    goto L_53d02c;
    }
    { const double n0_ = t30; x[0] = n0_; }
    fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
    goto L_53d024;
    L_53d1c0: COVX(0x53d1c0);
    /* 53d1c0 mov eax, dword ptr [esp + 0x2c] */
    eax = rd32(g + (uint32_t)(esp + 0x2cu));
    /* 53d1c4 mov al, byte ptr [eax + 0xd5] */
    eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(eax + 0xd5u)]) & 0xFFu) << 0);
    /* 53d1ca cmp al, 0xc */
    const uint32_t t33 = ((eax >> 0) & 0xFFu);
    const uint32_t t34 = 0xcu;
    /* 53d1cc jb 0x53d1d6 */
    if ((uint8_t)t33 < (uint8_t)t34) {
    fl_z = (uint8_t)t33 == (uint8_t)t34; fl_s = ((int8_t)(uint8_t)(t33 - t34) < 0);
    goto L_53d1d6;
    }
    fl_z = (uint8_t)t33 == (uint8_t)t34; fl_s = ((int8_t)(uint8_t)(t33 - t34) < 0);
    goto L_53d1ce;
    L_53d02c: COVX(0x53d02c);
    /* 53d02c fadd qword ptr [0x9050c8] */
    const double t35 = R(x[0] + ldd(g + (uint32_t)(0x9050c8u)));
    { const double n0_ = t35; x[0] = n0_; }
    goto L_53d032;
    L_53d024: COVX(0x53d024);
    /* 53d024 fsub qword ptr [0x9050c0] */
    const double t36 = R(x[0] - ldd(g + (uint32_t)(0x9050c0u)));
    /* 53d02a jmp 0x53d032 */
    { const double n0_ = t36; x[0] = n0_; }
    goto L_53d032;
    L_53d1d6: COVX(0x53d1d6);
    /* 53d1d6 lea ecx, [edi + 0x77c] */
    ecx = (uint32_t)(edi + 0x77cu);
    /* 53d1dc push 0x0 */
    const uint32_t t37 = 0x0u;
    esp -= 4; wr32(g + esp, t37);
    /* 53d1de lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 53d1e2 mov eax, ebx */
    eax = ebx;
    /* 53d1e4 mov dword ptr [esp + 0x30], ecx */
    wr32(g + (uint32_t)(esp + 0x30u), ecx);
    /* 53d1e8 call 0x426cc0 */
    CALL(sub_426cc0, 0x426cc0u, 0x53d1edu, 0, 0);
    /* 53d1ed fld dword ptr [esp + 0x24] */
    const double t38 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 53d1f1 mov ecx, dword ptr [ebp + 0x8] */
    ecx = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 53d1f4 mov edx, dword ptr [ecx + 0x34] */
    edx = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 53d1f7 mov eax, 0x8000 */
    eax = 0x8000u;
    /* 53d1fc add esp, 0x4 */
    const uint32_t t39 = (uint32_t)(esp + 0x4u);
    esp = t39;
    /* 53d1ff test word ptr [edx + 0x4], ax */
    const uint32_t t40 = (rd16z(g + (uint32_t)(edx + 0x4u)) & (eax & 0xFFFFu));
    /* 53d203 je 0x53d20d */
    if (t40 == 0) {
    { const double n0_ = t38; x[0] = n0_; }
    fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
    goto L_53d20d;
    }
    { const double n0_ = t38; x[0] = n0_; }
    fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
    goto L_53d205;
    L_53d1ce: COVX(0x53d1ce);
    /* 53d1ce cmp al, 0xe */
    const uint32_t t41 = ((eax >> 0) & 0xFFu);
    const uint32_t t42 = 0xeu;
    /* 53d1d0 jbe 0x53d63d */
    if ((uint8_t)t41 <= (uint8_t)t42) {
    fl_z = (uint8_t)t41 == (uint8_t)t42; fl_s = ((int8_t)(uint8_t)(t41 - t42) < 0);
    goto L_53d63d;
    }
    fl_z = (uint8_t)t41 == (uint8_t)t42; fl_s = ((int8_t)(uint8_t)(t41 - t42) < 0);
    goto L_53d1d6;
    L_53d032: COVX(0x53d032);
    /* 53d032 mov ecx, 0x25f02a0 */
    ecx = 0x25f02a0u;
    /* 53d037 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)x[0]);
    /* 53d03b call 0x77fe10 */
    CALL(sub_77fe10, 0x77fe10u, 0x53d040u, 0, 0);
    /* 53d040 mov ecx, dword ptr [edi + 0x6f8] */
    ecx = rd32(g + (uint32_t)(edi + 0x6f8u));
    /* 53d046 add ecx, 0x4000 */
    const uint32_t t43 = (uint32_t)(ecx + 0x4000u);
    ecx = t43;
    /* 53d04c call 0x42aab0 */
    CALL(sub_42aab0, 0x42aab0u, 0x53d051u, 0, 1);
    /* 53d051 fadd qword ptr [0x904dc0] */
    const double t44 = R(x[0] + ldd(g + (uint32_t)(0x904dc0u)));
    /* 53d057 mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 53d05c mov ebx, dword ptr [0x1a557fc] */
    ebx = rd32(g + (uint32_t)(0x1a557fcu));
    /* 53d062 fmul qword ptr [0x904f90] */
    const double t45 = R(t44 * ldd(g + (uint32_t)(0x904f90u)));
    /* 53d068 sub esp, 0xc */
    const uint32_t t46 = (uint32_t)(esp - 0xcu);
    const uint32_t t47 = esp;
    esp = t46;
    /* 53d06b fadd qword ptr [0x905bc8] */
    const double t48 = R(t45 + ldd(g + (uint32_t)(0x905bc8u)));
    /* 53d071 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t48);
    /* 53d075 fld dword ptr [esp + 0x1c] */
    const double t49 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 53d079 fld st(0) */
    /* 53d07b fsubr qword ptr [0x904f78] */
    const double t50 = R(ldd(g + (uint32_t)(0x904f78u)) - t49);
    /* 53d081 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t50);
    /* 53d085 fmul dword ptr [edi + 0x750] */
    const double t51 = R(t49 * (double)ldf(g + (uint32_t)(edi + 0x750u)));
    /* 53d08b fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t51);
    /* 53d08f fld dword ptr [edi + 0x754] */
    const double t52 = (double)ldf(g + (uint32_t)(edi + 0x754u));
    /* 53d095 fmul dword ptr [esp + 0x20] */
    const double t53 = R(t52 * (double)ldf(g + (uint32_t)(esp + 0x20u)));
    /* 53d099 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t53);
    /* 53d09d fld dword ptr [edi + 0x72c] */
    const double t54 = (double)ldf(g + (uint32_t)(edi + 0x72cu));
    /* 53d0a3 mov dword ptr [eax + 0x20], 0x1366acc */
    wr32(g + (uint32_t)(eax + 0x20u), 0x1366accu);
    /* 53d0aa movzx ecx, word ptr [edi + 0x726] */
    ecx = rd16z(g + (uint32_t)(edi + 0x726u));
    /* 53d0b1 fadd dword ptr [esp + 0x28] */
    const double t55 = R(t54 + (double)ldf(g + (uint32_t)(esp + 0x28u)));
    /* 53d0b5 mov esi, dword ptr [0x1366acc] */
    esi = rd32(g + (uint32_t)(0x1366accu));
    /* 53d0bb lea edx, [ecx + 2*ecx] */
    edx = (uint32_t)(ecx + 2*ecx);
    /* 53d0be mov edx, dword ptr [esi + 4*edx + 0x8] */
    edx = rd32(g + (uint32_t)(esi + 4*edx + 0x8u));
    /* 53d0c2 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t55);
    /* 53d0c6 mov esi, dword ptr [edx + 0xc] */
    esi = rd32(g + (uint32_t)(edx + 0xcu));
    /* 53d0c9 fld dword ptr [esp + 0x30] */
    const double t56 = (double)ldf(g + (uint32_t)(esp + 0x30u));
    /* 53d0cd mov dword ptr [eax + 0x28], ecx */
    wr32(g + (uint32_t)(eax + 0x28u), ecx);
    /* 53d0d0 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t56);
    /* 53d0d4 fld dword ptr [esp + 0x2c] */
    const double t57 = (double)ldf(g + (uint32_t)(esp + 0x2cu));
    /* 53d0d8 add esi, 0x4 */
    const uint32_t t58 = (uint32_t)(esi + 0x4u);
    esi = t58;
    /* 53d0db mov dword ptr [eax + 0x8], esi */
    wr32(g + (uint32_t)(eax + 0x8u), esi);
    /* 53d0de fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t57);
    /* 53d0e2 mov ecx, dword ptr [edx + 0xc] */
    ecx = rd32(g + (uint32_t)(edx + 0xcu));
    /* 53d0e5 fld dword ptr [esp + 0x28] */
    const double t59 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 53d0e9 mov edx, dword ptr [ecx] */
    edx = rd32(g + (uint32_t)(ecx));
    /* 53d0eb fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t59);
    /* 53d0ee mov dword ptr [eax + 0x14], edx */
    wr32(g + (uint32_t)(eax + 0x14u), edx);
    /* 53d0f1 mov eax, ebx */
    eax = ebx;
    /* 53d0f3 call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x53d0f8u, 0, 0);
    /* 53d0f8 add esp, 0xc */
    const uint32_t t60 = (uint32_t)(esp + 0xcu);
    esp = t60;
    /* 53d0fb fld dword ptr [esp + 0x10] */
    const double t61 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 53d0ff mov edx, ebx */
    edx = ebx;
    /* 53d101 fstp dword ptr [esp + 0xa0] */
    stf(g + (uint32_t)(esp + 0xa0u), (float)t61);
    /* 53d108 lea ecx, [esp + 0xa0] */
    ecx = (uint32_t)(esp + 0xa0u);
    /* 53d10f fld dword ptr [0x8af004] */
    const double t62 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 53d115 fst dword ptr [esp + 0xa4] */
    stf(g + (uint32_t)(esp + 0xa4u), (float)t62);
    /* 53d11c fst dword ptr [esp + 0xa8] */
    stf(g + (uint32_t)(esp + 0xa8u), (float)t62);
    /* 53d123 fst dword ptr [esp + 0xac] */
    stf(g + (uint32_t)(esp + 0xacu), (float)t62);
    /* 53d12a fst dword ptr [esp + 0xb0] */
    stf(g + (uint32_t)(esp + 0xb0u), (float)t62);
    /* 53d131 fld dword ptr [esp + 0x14] */
    const double t63 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 53d135 fstp dword ptr [esp + 0xb4] */
    stf(g + (uint32_t)(esp + 0xb4u), (float)t63);
    /* 53d13c fst dword ptr [esp + 0xb8] */
    stf(g + (uint32_t)(esp + 0xb8u), (float)t62);
    /* 53d143 fst dword ptr [esp + 0xbc] */
    stf(g + (uint32_t)(esp + 0xbcu), (float)t62);
    /* 53d14a fst dword ptr [esp + 0xc0] */
    stf(g + (uint32_t)(esp + 0xc0u), (float)t62);
    /* 53d151 fst dword ptr [esp + 0xc4] */
    stf(g + (uint32_t)(esp + 0xc4u), (float)t62);
    /* 53d158 fld dword ptr [0xb5d144] */
    const double t64 = (double)ldf(g + (uint32_t)(0xb5d144u));
    /* 53d15e fstp dword ptr [esp + 0xc8] */
    stf(g + (uint32_t)(esp + 0xc8u), (float)t64);
    /* 53d165 fstp dword ptr [esp + 0xcc] */
    stf(g + (uint32_t)(esp + 0xccu), (float)t62);
    /* 53d16c call 0x426e40 */
    CALL(sub_426e40, 0x426e40u, 0x53d171u, 0, 0);
    /* 53d171 push 0x0 */
    const uint32_t t65 = 0x0u;
    esp -= 4; wr32(g + esp, t65);
    /* 53d173 mov ecx, ebx */
    ecx = ebx;
    /* 53d175 call 0x41fde0 */
    CALL(sub_41fde0, 0x41fde0u, 0x53d17au, 0, 0);
    /* 53d17a add esp, 0x4 */
    const uint32_t t66 = (uint32_t)(esp + 0x4u);
    esp = t66;
    /* 53d17d mov eax, 0x1 */
    eax = 0x1u;
    /* 53d182 call 0x41b1f0 */
    CALL(sub_41b1f0, 0x41b1f0u, 0x53d187u, 0, 0);
    /* 53d187 call 0x4293b0 */
    CALL(sub_4293b0, 0x4293b0u, 0x53d18cu, 0, 0);
    /* 53d18c call 0x4292e0 */
    CALL(sub_4292e0, 0x4292e0u, 0x53d191u, 0, 0);
    /* 53d191 mov ecx, 0x4 */
    ecx = 0x4u;
    /* 53d196 lea eax, [esp + 0x40] */
    eax = (uint32_t)(esp + 0x40u);
    /* 53d19a call 0x781370 */
    CALL(sub_781370, 0x781370u, 0x53d19fu, 0, 0);
    /* 53d19f mov ebx, dword ptr [0x1a557fc] */
    ebx = rd32(g + (uint32_t)(0x1a557fcu));
    /* 53d1a5 lea eax, [ebx - 0x30] */
    eax = (uint32_t)(ebx + 0xffffffd0u);
    /* 53d1a8 cmp eax, dword ptr [0x267053c] */
    const uint32_t t67 = eax;
    const uint32_t t68 = rd32(g + (uint32_t)(0x267053cu));
    /* 53d1ae jb 0x53d1c0 */
    if (t67 < t68) {
    fl_z = (uint32_t)t67 == (uint32_t)t68; fl_s = ((int32_t)(uint32_t)(t67 - t68) < 0);
    goto L_53d1c0;
    }
    fl_z = (uint32_t)t67 == (uint32_t)t68; fl_s = ((int32_t)(uint32_t)(t67 - t68) < 0);
    goto L_53d1b0;
    L_53d20d: COVX(0x53d20d);
    /* 53d20d fadd qword ptr [0x9050c8] */
    const double t69 = R(x[0] + ldd(g + (uint32_t)(0x9050c8u)));
    { const double n0_ = t69; x[0] = n0_; }
    goto L_53d213;
    L_53d205: COVX(0x53d205);
    /* 53d205 fsub qword ptr [0x9050c0] */
    const double t70 = R(x[0] - ldd(g + (uint32_t)(0x9050c0u)));
    /* 53d20b jmp 0x53d213 */
    { const double n0_ = t70; x[0] = n0_; }
    goto L_53d213;
    L_53d63d: COVX(0x53d63d);
    /* 53d63d mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 53d642 mov ecx, dword ptr [eax + 0xc] */
    ecx = rd32(g + (uint32_t)(eax + 0xcu));
    /* 53d645 and ecx, 0x3ffffff */
    const uint32_t t71 = (uint32_t)(ecx & 0x3ffffffu);
    ecx = t71;
    /* 53d64b or ecx, 0x94000000 */
    const uint32_t t72 = (uint32_t)(ecx | 0x94000000u);
    ecx = t72;
    /* 53d651 mov dword ptr [eax + 0xc], ecx */
    wr32(g + (uint32_t)(eax + 0xcu), ecx);
    fl_z = t72 == 0; fl_s = ((int32_t)t72 < 0);
    goto L_53d654;
    L_53d1b0: COVX(0x53d1b0);
    /* 53d1b0 mov ebx, eax */
    ebx = eax;
    /* 53d1b2 mov dword ptr [0x1a557fc], ebx */
    wr32(g + (uint32_t)(0x1a557fcu), ebx);
    /* 53d1b8 jmp 0x53d1c0 */
    goto L_53d1c0;
    L_53d213: COVX(0x53d213);
    /* 53d213 lea esi, [ebx + 0x30] */
    esi = (uint32_t)(ebx + 0x30u);
    /* 53d216 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)x[0]);
    /* 53d21a cmp esi, dword ptr [0x2670588] */
    const uint32_t t73 = esi;
    const uint32_t t74 = rd32(g + (uint32_t)(0x2670588u));
    /* 53d220 ja 0x53d23a */
    if (t73 > t74) {
    fl_z = (uint32_t)t73 == (uint32_t)t74; fl_s = ((int32_t)(uint32_t)(t73 - t74) < 0);
    goto L_53d23a;
    }
    fl_z = (uint32_t)t73 == (uint32_t)t74; fl_s = ((int32_t)(uint32_t)(t73 - t74) < 0);
    goto L_53d222;
    L_53d23a: COVX(0x53d23a);
    /* 53d23a mov ecx, dword ptr [ebp + 0x8] */
    ecx = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 53d23d mov edx, dword ptr [ecx + 0x34] */
    edx = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 53d240 mov esi, dword ptr [edx + 0x5c] */
    esi = rd32(g + (uint32_t)(edx + 0x5cu));
    /* 53d243 mov ecx, dword ptr [edi + 0x6f8] */
    ecx = rd32(g + (uint32_t)(edi + 0x6f8u));
    /* 53d249 mov dword ptr [esp + 0x28], esi */
    wr32(g + (uint32_t)(esp + 0x28u), esi);
    /* 53d24d call 0x42aab0 */
    CALL(sub_42aab0, 0x42aab0u, 0x53d252u, 0, 1);
    /* 53d252 fadd qword ptr [0x904dc0] */
    const double t75 = R(x[0] + ldd(g + (uint32_t)(0x904dc0u)));
    /* 53d258 sub esp, 0xc */
    const uint32_t t76 = (uint32_t)(esp - 0xcu);
    const uint32_t t77 = esp;
    esp = t76;
    /* 53d25b mov eax, ebx */
    eax = ebx;
    /* 53d25d fmul qword ptr [0x904f90] */
    const double t78 = R(t75 * ldd(g + (uint32_t)(0x904f90u)));
    /* 53d263 fadd qword ptr [0x905bc8] */
    const double t79 = R(t78 + ldd(g + (uint32_t)(0x905bc8u)));
    /* 53d269 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t79);
    /* 53d26d fld dword ptr [esp + 0x1c] */
    const double t80 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 53d271 fld st(0) */
    /* 53d273 fsubr qword ptr [0x904f78] */
    const double t81 = R(ldd(g + (uint32_t)(0x904f78u)) - t80);
    /* 53d279 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t81);
    /* 53d27d fmul dword ptr [edi + 0x794] */
    const double t82 = R(t80 * (double)ldf(g + (uint32_t)(edi + 0x794u)));
    /* 53d283 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t82);
    /* 53d287 fld dword ptr [edi + 0x798] */
    const double t83 = (double)ldf(g + (uint32_t)(edi + 0x798u));
    /* 53d28d fmul dword ptr [esp + 0x20] */
    const double t84 = R(t83 * (double)ldf(g + (uint32_t)(esp + 0x20u)));
    /* 53d291 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t84);
    /* 53d295 fld dword ptr [esp + 0x30] */
    const double t85 = (double)ldf(g + (uint32_t)(esp + 0x30u));
    /* 53d299 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t85);
    /* 53d29d fld dword ptr [esp + 0x2c] */
    const double t86 = (double)ldf(g + (uint32_t)(esp + 0x2cu));
    /* 53d2a1 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t86);
    /* 53d2a5 fld dword ptr [esp + 0x28] */
    const double t87 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 53d2a9 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t87);
    /* 53d2ac call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x53d2b1u, 0, 0);
    /* 53d2b1 mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 53d2b6 mov dword ptr [eax + 0x20], 0x1366acc */
    wr32(g + (uint32_t)(eax + 0x20u), 0x1366accu);
    /* 53d2bd movzx eax, byte ptr [esi + 0xd3] */
    eax = (uint32_t)g[(uint32_t)(esi + 0xd3u)];
    /* 53d2c4 add esp, 0xc */
    const uint32_t t88 = (uint32_t)(esp + 0xcu);
    esp = t88;
    /* 53d2c7 sub eax, 0x0 */
    const uint32_t t89 = (uint32_t)(eax - 0x0u);
    const uint32_t t90 = eax;
    eax = t89;
    /* 53d2ca je 0x53d324 */
    if (t89 == 0) {
    fl_z = t89 == 0; fl_s = ((int32_t)t89 < 0);
    goto L_53d324;
    }
    fl_z = t89 == 0; fl_s = ((int32_t)t89 < 0);
    goto L_53d2cc;
    L_53d222: COVX(0x53d222);
    /* 53d222 push 0x30 */
    const uint32_t t91 = 0x30u;
    esp -= 4; wr32(g + esp, t91);
    /* 53d224 push 0x25f02a0 */
    const uint32_t t92 = 0x25f02a0u;
    esp -= 4; wr32(g + esp, t92);
    /* 53d229 push esi */
    const uint32_t t93 = esi;
    esp -= 4; wr32(g + esp, t93);
    /* 53d22a call 0x7a62f0 */
    CALL(sub_7a62f0, 0x7a62f0u, 0x53d22fu, 0, 0);
    /* 53d22f mov ebx, esi */
    ebx = esi;
    /* 53d231 add esp, 0xc */
    const uint32_t t94 = (uint32_t)(esp + 0xcu);
    esp = t94;
    /* 53d234 mov dword ptr [0x1a557fc], ebx */
    wr32(g + (uint32_t)(0x1a557fcu), ebx);
    fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
    goto L_53d23a;
    L_53d324: COVX(0x53d324);
    /* 53d324 mov cl, byte ptr [esi + 0x80] */
    ecx = (ecx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esi + 0x80u)]) & 0xFFu) << 0);
    /* 53d32a cmp cl, 0x17 */
    const uint32_t t95 = ((ecx >> 0) & 0xFFu);
    const uint32_t t96 = 0x17u;
    /* 53d32d jb 0x53d35a */
    if ((uint8_t)t95 < (uint8_t)t96) {
    fl_z = (uint8_t)t95 == (uint8_t)t96; fl_s = ((int8_t)(uint8_t)(t95 - t96) < 0);
    goto L_53d35a;
    }
    fl_z = (uint8_t)t95 == (uint8_t)t96; fl_s = ((int8_t)(uint8_t)(t95 - t96) < 0);
    goto L_53d32f;
    L_53d2cc: COVX(0x53d2cc);
    /* 53d2cc sub eax, 0x1 */
    const uint32_t t97 = (uint32_t)(eax - 0x1u);
    const uint32_t t98 = eax;
    eax = t97;
    /* 53d2cf jne 0x53d62c */
    if (t97 != 0) {
    fl_z = t97 == 0; fl_s = ((int32_t)t97 < 0);
    goto L_53d62c;
    }
    fl_z = t97 == 0; fl_s = ((int32_t)t97 < 0);
    goto L_53d2d5;
    L_53d35a: COVX(0x53d35a);
    /* 53d35a cmp cl, 0x6 */
    const uint32_t t99 = ((ecx >> 0) & 0xFFu);
    const uint32_t t100 = 0x6u;
    /* 53d35d jb 0x53d4ff */
    if ((uint8_t)t99 < (uint8_t)t100) {
    fl_z = (uint8_t)t99 == (uint8_t)t100; fl_s = ((int8_t)(uint8_t)(t99 - t100) < 0);
    goto L_53d4ff;
    }
    fl_z = (uint8_t)t99 == (uint8_t)t100; fl_s = ((int8_t)(uint8_t)(t99 - t100) < 0);
    goto L_53d363;
    L_53d32f: COVX(0x53d32f);
    /* 53d32f cmp cl, 0x19 */
    const uint32_t t101 = ((ecx >> 0) & 0xFFu);
    const uint32_t t102 = 0x19u;
    /* 53d332 ja 0x53d35a */
    if ((uint8_t)t101 > (uint8_t)t102) {
    fl_z = (uint8_t)t101 == (uint8_t)t102; fl_s = ((int8_t)(uint8_t)(t101 - t102) < 0);
    goto L_53d35a;
    }
    fl_z = (uint8_t)t101 == (uint8_t)t102; fl_s = ((int8_t)(uint8_t)(t101 - t102) < 0);
    goto L_53d334;
    L_53d62c: COVX(0x53d62c);
    /* 53d62c add ebx, -0x30 */
    const uint32_t t103 = (uint32_t)(ebx + 0xffffffd0u);
    ebx = t103;
    /* 53d62f cmp ebx, dword ptr [0x267053c] */
    const uint32_t t104 = ebx;
    const uint32_t t105 = rd32(g + (uint32_t)(0x267053cu));
    /* 53d635 jb 0x53d63d */
    if (t104 < t105) {
    fl_z = (uint32_t)t104 == (uint32_t)t105; fl_s = ((int32_t)(uint32_t)(t104 - t105) < 0);
    goto L_53d63d;
    }
    fl_z = (uint32_t)t104 == (uint32_t)t105; fl_s = ((int32_t)(uint32_t)(t104 - t105) < 0);
    goto L_53d637;
    L_53d2d5: COVX(0x53d2d5);
    /* 53d2d5 movzx ecx, word ptr [edi + 0x704] */
    ecx = rd16z(g + (uint32_t)(edi + 0x704u));
    /* 53d2dc movzx ecx, word ptr [2*ecx + 0x135384c] */
    ecx = rd16z(g + (uint32_t)(2*ecx + 0x135384cu));
    /* 53d2e4 call 0x42ed30 */
    CALL(sub_42ed30, 0x42ed30u, 0x53d2e9u, 0, 0);
    /* 53d2e9 sub esp, 0xc */
    const uint32_t t106 = (uint32_t)(esp - 0xcu);
    const uint32_t t107 = esp;
    esp = t106;
    /* 53d2ec fld1  */
    /* 53d2ee xor eax, eax */
    eax = 0u;
    /* 53d2f0 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)1.0);
    /* 53d2f4 fld dword ptr [esp + 0x20] */
    const double t108 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 53d2f8 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t108);
    /* 53d2fc fld dword ptr [esp + 0x1c] */
    const double t109 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 53d300 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t109);
    /* 53d303 call 0x7802b0 */
    CALL(sub_7802b0, 0x7802b0u, 0x53d308u, 0, 0);
    /* 53d308 mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 53d30d mov edx, dword ptr [eax + 0xc] */
    edx = rd32(g + (uint32_t)(eax + 0xcu));
    /* 53d310 and edx, 0x3ffffff */
    const uint32_t t110 = (uint32_t)(edx & 0x3ffffffu);
    edx = t110;
    /* 53d316 or edx, 0x84000000 */
    const uint32_t t111 = (uint32_t)(edx | 0x84000000u);
    edx = t111;
    /* 53d31c mov dword ptr [eax + 0xc], edx */
    wr32(g + (uint32_t)(eax + 0xcu), edx);
    /* 53d31f jmp 0x53d5f5 */
    fl_z = t111 == 0; fl_s = ((int32_t)t111 < 0);
    goto L_53d5f5;
    L_53d4ff: COVX(0x53d4ff);
    /* 53d4ff cmp cl, 0x7 */
    const uint32_t t112 = ((ecx >> 0) & 0xFFu);
    const uint32_t t113 = 0x7u;
    /* 53d502 jb 0x53d578 */
    if ((uint8_t)t112 < (uint8_t)t113) {
    fl_z = (uint8_t)t112 == (uint8_t)t113; fl_s = ((int8_t)(uint8_t)(t112 - t113) < 0);
    goto L_53d578;
    }
    fl_z = (uint8_t)t112 == (uint8_t)t113; fl_s = ((int8_t)(uint8_t)(t112 - t113) < 0);
    goto L_53d504;
    L_53d363: COVX(0x53d363);
    /* 53d363 movzx eax, cl */
    eax = ((ecx >> 0) & 0xFFu);
    /* 53d366 sub eax, 0x6 */
    const uint32_t t114 = (uint32_t)(eax - 0x6u);
    const uint32_t t115 = eax;
    eax = t114;
    /* 53d369 cdq  */
    edx = (uint32_t)((int32_t)eax >> 31);
    /* 53d36a mov esi, 0x3 */
    esi = 0x3u;
    /* 53d36f idiv esi */
    const uint32_t t116 = esi;
    const uint64_t t117 = ((uint64_t)edx << 32) | eax;
    if ((int32_t)t116 == 0 || ((int32_t)t116 == -1 && t117 == 0x8000000000000000ull) || (int64_t)t117 / (int32_t)t116 != (int32_t)((int64_t)t117 / (int32_t)t116)) { X86C_DIVERR(0x53d371u); }
    eax = (uint32_t)(int32_t)((int64_t)t117 / (int32_t)t116); edx = (uint32_t)(int32_t)((int64_t)t117 % (int32_t)t116);
    /* 53d371 test edx, edx */
    const uint32_t t118 = (edx & edx);
    /* 53d373 jne 0x53d4ff */
    if (t118 != 0) {
    fl_z = t118 == 0; fl_s = ((int32_t)t118 < 0);
    goto L_53d4ff;
    }
    fl_z = t118 == 0; fl_s = ((int32_t)t118 < 0);
    goto L_53d379;
    L_53d334: COVX(0x53d334);
    /* 53d334 movzx ecx, word ptr [edi + 0x76a] */
    ecx = rd16z(g + (uint32_t)(edi + 0x76au));
    goto L_53d33b;
    L_53d637: COVX(0x53d637);
    /* 53d637 mov dword ptr [0x1a557fc], ebx */
    wr32(g + (uint32_t)(0x1a557fcu), ebx);
    goto L_53d63d;
    L_53d5f5: COVX(0x53d5f5);
    /* 53d5f5 add esp, 0xc */
    const uint32_t t119 = (uint32_t)(esp + 0xcu);
    esp = t119;
    fl_z = t119 == 0; fl_s = ((int32_t)t119 < 0);
    goto L_53d5f8;
    L_53d578: COVX(0x53d578);
    /* 53d578 cmp cl, 0x14 */
    const uint32_t t120 = ((ecx >> 0) & 0xFFu);
    const uint32_t t121 = 0x14u;
    /* 53d57b jne 0x53d334 */
    if ((uint8_t)t120 != (uint8_t)t121) {
    fl_z = (uint8_t)t120 == (uint8_t)t121; fl_s = ((int8_t)(uint8_t)(t120 - t121) < 0);
    goto L_53d334;
    }
    fl_z = (uint8_t)t120 == (uint8_t)t121; fl_s = ((int8_t)(uint8_t)(t120 - t121) < 0);
    goto L_53d581;
    L_53d504: COVX(0x53d504);
    /* 53d504 movzx eax, cl */
    eax = ((ecx >> 0) & 0xFFu);
    /* 53d507 sub eax, 0x7 */
    const uint32_t t122 = (uint32_t)(eax - 0x7u);
    const uint32_t t123 = eax;
    eax = t122;
    /* 53d50a cdq  */
    edx = (uint32_t)((int32_t)eax >> 31);
    /* 53d50b mov esi, 0x3 */
    esi = 0x3u;
    /* 53d510 idiv esi */
    const uint32_t t124 = esi;
    const uint64_t t125 = ((uint64_t)edx << 32) | eax;
    if ((int32_t)t124 == 0 || ((int32_t)t124 == -1 && t125 == 0x8000000000000000ull) || (int64_t)t125 / (int32_t)t124 != (int32_t)((int64_t)t125 / (int32_t)t124)) { X86C_DIVERR(0x53d512u); }
    eax = (uint32_t)(int32_t)((int64_t)t125 / (int32_t)t124); edx = (uint32_t)(int32_t)((int64_t)t125 % (int32_t)t124);
    /* 53d512 test edx, edx */
    const uint32_t t126 = (edx & edx);
    /* 53d514 jne 0x53d578 */
    if (t126 != 0) {
    fl_z = t126 == 0; fl_s = ((int32_t)t126 < 0);
    goto L_53d578;
    }
    fl_z = t126 == 0; fl_s = ((int32_t)t126 < 0);
    goto L_53d516;
    L_53d379: COVX(0x53d379);
    /* 53d379 mov ecx, dword ptr [esp + 0x2c] */
    ecx = rd32(g + (uint32_t)(esp + 0x2cu));
    /* 53d37d mov eax, dword ptr [0x1dd92b0] */
    eax = rd32(g + (uint32_t)(0x1dd92b0u));
    /* 53d382 fld dword ptr [ecx] */
    const double t127 = (double)ldf(g + (uint32_t)(ecx));
    /* 53d384 fsub dword ptr [eax] */
    const double t128 = R(t127 - (double)ldf(g + (uint32_t)(eax)));
    /* 53d386 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t128);
    /* 53d38a fld dword ptr [ecx + 0x4] */
    const double t129 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 53d38d fsub dword ptr [eax + 0x4] */
    const double t130 = R(t129 - (double)ldf(g + (uint32_t)(eax + 0x4u)));
    /* 53d390 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t130);
    /* 53d394 fld dword ptr [ecx + 0x8] */
    const double t131 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 53d397 fsub dword ptr [eax + 0x8] */
    const double t132 = R(t131 - (double)ldf(g + (uint32_t)(eax + 0x8u)));
    /* 53d39a lea eax, [esp + 0x1c] */
    eax = (uint32_t)(esp + 0x1cu);
    /* 53d39e fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t132);
    /* 53d3a2 call 0x77fc30 */
    CALL(sub_77fc30, 0x77fc30u, 0x53d3a7u, 0, 1);
    /* 53d3a7 fcomp qword ptr [0x907560] */
    const unsigned t133 = cmpcc(x[0], ldd(g + (uint32_t)(0x907560u)));
    /* 53d3ad fnstsw ax */
    ax_sw = swbase | t133 | (((top0 - 0u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 53d3af test ah, 0x41 */
    /* 53d3b2 jne 0x53d3c1 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_53d3c1;
    }
    goto L_53d3b4;
    L_53d33b: COVX(0x53d33b);
    /* 53d33b call 0x42ed30 */
    CALL(sub_42ed30, 0x42ed30u, 0x53d340u, 0, 0);
    /* 53d340 fld1  */
    /* 53d342 sub esp, 0xc */
    const uint32_t t134 = (uint32_t)(esp - 0xcu);
    const uint32_t t135 = esp;
    esp = t134;
    /* 53d345 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)1.0);
    /* 53d349 fld dword ptr [esp + 0x20] */
    const double t136 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 53d34d fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t136);
    /* 53d351 fld dword ptr [esp + 0x1c] */
    const double t137 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 53d355 jmp 0x53d5eb */
    { const double n0_ = t137; x[0] = n0_; }
    fl_z = t134 == 0; fl_s = ((int32_t)t134 < 0);
    goto L_53d5eb;
    L_53d5f8: COVX(0x53d5f8);
    /* 53d5f8 push 0x0 */
    const uint32_t t138 = 0x0u;
    esp -= 4; wr32(g + esp, t138);
    /* 53d5fa mov ecx, ebx */
    ecx = ebx;
    /* 53d5fc call 0x41fde0 */
    CALL(sub_41fde0, 0x41fde0u, 0x53d601u, 0, 0);
    /* 53d601 add esp, 0x4 */
    const uint32_t t139 = (uint32_t)(esp + 0x4u);
    esp = t139;
    /* 53d604 mov eax, 0x1 */
    eax = 0x1u;
    /* 53d609 call 0x41b1f0 */
    CALL(sub_41b1f0, 0x41b1f0u, 0x53d60eu, 0, 0);
    /* 53d60e call 0x4293b0 */
    CALL(sub_4293b0, 0x4293b0u, 0x53d613u, 0, 0);
    /* 53d613 call 0x4292e0 */
    CALL(sub_4292e0, 0x4292e0u, 0x53d618u, 0, 0);
    /* 53d618 mov ecx, 0x4 */
    ecx = 0x4u;
    /* 53d61d lea eax, [esp + 0x40] */
    eax = (uint32_t)(esp + 0x40u);
    /* 53d621 call 0x781370 */
    CALL(sub_781370, 0x781370u, 0x53d626u, 0, 0);
    /* 53d626 mov ebx, dword ptr [0x1a557fc] */
    ebx = rd32(g + (uint32_t)(0x1a557fcu));
    fl_z = t139 == 0; fl_s = ((int32_t)t139 < 0);
    goto L_53d62c;
    L_53d581: COVX(0x53d581);
    /* 53d581 mov ecx, 0x6 */
    ecx = 0x6u;
    /* 53d586 call 0x42ed30 */
    CALL(sub_42ed30, 0x42ed30u, 0x53d58bu, 0, 0);
    /* 53d58b push 0x0 */
    const uint32_t t140 = 0x0u;
    esp -= 4; wr32(g + esp, t140);
    /* 53d58d mov eax, 0x8 */
    eax = 0x8u;
    /* 53d592 call 0x426420 */
    CALL(sub_426420, 0x426420u, 0x53d597u, 0, 0);
    /* 53d597 add esp, 0x4 */
    const uint32_t t141 = (uint32_t)(esp + 0x4u);
    esp = t141;
    /* 53d59a push 0x1 */
    const uint32_t t142 = 0x1u;
    esp -= 4; wr32(g + esp, t142);
    /* 53d59c mov eax, 0xa */
    eax = 0xau;
    /* 53d5a1 call 0x426420 */
    CALL(sub_426420, 0x426420u, 0x53d5a6u, 0, 0);
    /* 53d5a6 mov edi, dword ptr [edi + 0x708] */
    edi = rd32(g + (uint32_t)(edi + 0x708u));
    /* 53d5ac add esp, 0x4 */
    const uint32_t t143 = (uint32_t)(esp + 0x4u);
    esp = t143;
    /* 53d5af test edi, edi */
    const uint32_t t144 = (edi & edi);
    /* 53d5b1 je 0x53d5bc */
    if (t144 == 0) {
    fl_z = t144 == 0; fl_s = ((int32_t)t144 < 0);
    goto L_53d5bc;
    }
    fl_z = t144 == 0; fl_s = ((int32_t)t144 < 0);
    goto L_53d5b3;
    L_53d516: COVX(0x53d516);
    /* 53d516 fld dword ptr [esp + 0x10] */
    const double t145 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 53d51a fld qword ptr [0x905730] */
    const double t146 = ldd(g + (uint32_t)(0x905730u));
    /* 53d520 fmul st(1), st */
    const double t147 = R(t145 * t146);
    /* 53d522 fxch st(1) */
    /* 53d524 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t147);
    /* 53d528 fmul dword ptr [esp + 0x14] */
    const double t148 = R(t146 * (double)ldf(g + (uint32_t)(esp + 0x14u)));
    /* 53d52c fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t148);
    /* 53d530 cmp cl, 0x16 */
    const uint32_t t149 = ((ecx >> 0) & 0xFFu);
    const uint32_t t150 = 0x16u;
    /* 53d533 je 0x53d53d */
    if ((uint8_t)t149 == (uint8_t)t150) {
    fl_z = (uint8_t)t149 == (uint8_t)t150; fl_s = ((int8_t)(uint8_t)(t149 - t150) < 0);
    goto L_53d53d;
    }
    fl_z = (uint8_t)t149 == (uint8_t)t150; fl_s = ((int8_t)(uint8_t)(t149 - t150) < 0);
    goto L_53d535;
    L_53d3c1: COVX(0x53d3c1);
    /* 53d3c1 fld dword ptr [0x8af004] */
    const double t151 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 53d3c7 fst dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t151);
    /* 53d3cb fld1  */
    /* 53d3cd fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)1.0);
    /* 53d3d1 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t151);
    goto L_53d3d5;
    L_53d3b4: COVX(0x53d3b4);
    /* 53d3b4 lea esi, [esp + 0x1c] */
    esi = (uint32_t)(esp + 0x1cu);
    /* 53d3b8 call 0x77f3a0 */
    CALL(sub_77f3a0, 0x77f3a0u, 0x53d3bdu, 0, 1);
    /* 53d3bd fstp st(0) */
    /* 53d3bf jmp 0x53d3d5 */
    goto L_53d3d5;
    L_53d5eb: COVX(0x53d5eb);
    /* 53d5eb xor eax, eax */
    eax = 0u;
    /* 53d5ed fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)x[0]);
    /* 53d5f0 call 0x7802b0 */
    CALL(sub_7802b0, 0x7802b0u, 0x53d5f5u, 0, 0);
    fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
    goto L_53d5f5;
    L_53d5bc: COVX(0x53d5bc);
    /* 53d5bc fld1  */
    /* 53d5be sub esp, 0xc */
    const uint32_t t152 = (uint32_t)(esp - 0xcu);
    const uint32_t t153 = esp;
    esp = t152;
    /* 53d5c1 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)1.0);
    /* 53d5c5 fld dword ptr [esp + 0x20] */
    const double t154 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 53d5c9 fld qword ptr [0x905730] */
    const double t155 = ldd(g + (uint32_t)(0x905730u));
    /* 53d5cf fmul st(1), st */
    const double t156 = R(t154 * t155);
    /* 53d5d1 fxch st(1) */
    /* 53d5d3 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t156);
    /* 53d5d7 fld dword ptr [esp + 0x34] */
    const double t157 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 53d5db fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t157);
    /* 53d5df fmul dword ptr [esp + 0x1c] */
    const double t158 = R(t155 * (double)ldf(g + (uint32_t)(esp + 0x1cu)));
    /* 53d5e3 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t158);
    /* 53d5e7 fld dword ptr [esp + 0x34] */
    const double t159 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    { const double n0_ = t159; x[0] = n0_; }
    fl_z = t152 == 0; fl_s = ((int32_t)t152 < 0);
    goto L_53d5eb;
    L_53d5b3: COVX(0x53d5b3);
    /* 53d5b3 push edi */
    const uint32_t t160 = edi;
    esp -= 4; wr32(g + esp, t160);
    /* 53d5b4 call 0x427680 */
    CALL(sub_427680, 0x427680u, 0x53d5b9u, 0, 0);
    /* 53d5b9 add esp, 0x4 */
    const uint32_t t161 = (uint32_t)(esp + 0x4u);
    esp = t161;
    fl_z = t161 == 0; fl_s = ((int32_t)t161 < 0);
    goto L_53d5bc;
    L_53d53d: COVX(0x53d53d);
    /* 53d53d movzx edx, word ptr [edi + 0x704] */
    edx = rd16z(g + (uint32_t)(edi + 0x704u));
    /* 53d544 movzx ecx, word ptr [2*edx + 0x135384c] */
    ecx = rd16z(g + (uint32_t)(2*edx + 0x135384cu));
    /* 53d54c call 0x42ed30 */
    CALL(sub_42ed30, 0x42ed30u, 0x53d551u, 0, 0);
    /* 53d551 sub esp, 0xc */
    const uint32_t t162 = (uint32_t)(esp - 0xcu);
    const uint32_t t163 = esp;
    esp = t162;
    /* 53d554 fld1  */
    /* 53d556 xor eax, eax */
    eax = 0u;
    /* 53d558 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)1.0);
    /* 53d55c fld dword ptr [esp + 0x20] */
    const double t164 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 53d560 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t164);
    /* 53d564 fld dword ptr [esp + 0x1c] */
    const double t165 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 53d568 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t165);
    /* 53d56b call 0x7802b0 */
    CALL(sub_7802b0, 0x7802b0u, 0x53d570u, 0, 0);
    /* 53d570 add esp, 0xc */
    const uint32_t t166 = (uint32_t)(esp + 0xcu);
    esp = t166;
    /* 53d573 jmp 0x53d4dc */
    fl_z = t166 == 0; fl_s = ((int32_t)t166 < 0);
    goto L_53d4dc;
    L_53d535: COVX(0x53d535);
    /* 53d535 lea ecx, [esi + 0x2] */
    ecx = (uint32_t)(esi + 0x2u);
    /* 53d538 jmp 0x53d33b */
    goto L_53d33b;
    L_53d3d5: COVX(0x53d3d5);
    /* 53d3d5 fld dword ptr [esp + 0x10] */
    const double t167 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 53d3d9 mov eax, dword ptr [esp + 0x18] */
    eax = rd32(g + (uint32_t)(esp + 0x18u));
    /* 53d3dd fld qword ptr [0x904f78] */
    const double t168 = ldd(g + (uint32_t)(0x904f78u));
    /* 53d3e3 lea ecx, [esp + 0x1c] */
    ecx = (uint32_t)(esp + 0x1cu);
    /* 53d3e7 fmul st(1), st */
    const double t169 = R(t167 * t168);
    /* 53d3e9 fxch st(1) */
    /* 53d3eb fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t169);
    /* 53d3ef fmul dword ptr [esp + 0x14] */
    const double t170 = R(t168 * (double)ldf(g + (uint32_t)(esp + 0x14u)));
    /* 53d3f3 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t170);
    /* 53d3f7 call 0x77fba0 */
    CALL(sub_77fba0, 0x77fba0u, 0x53d3fcu, 0, 1);
    /* 53d3fc fchs  */
    const double t171 = -x[0];
    /* 53d3fe call 0x86bf10 */
    { const double n0_ = t171; x[0] = n0_; }
    CALL(sub_86bf10, 0x86bf10u, 0x53d403u, 1, 1);
    /* 53d403 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)x[0]);
    /* 53d407 fld dword ptr [esp + 0x18] */
    const double t172 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 53d40b fmul qword ptr [0x904db8] */
    const double t173 = R(t172 * ldd(g + (uint32_t)(0x904db8u)));
    /* 53d411 call 0x8287c0 */
    { const double n0_ = t173; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x53d416u, 1, 0);
    /* 53d416 and eax, 0xffff */
    const uint32_t t174 = (uint32_t)(eax & 0xffffu);
    eax = t174;
    /* 53d41b mov dword ptr [esp + 0x18], eax */
    wr32(g + (uint32_t)(esp + 0x18u), eax);
    /* 53d41f fild dword ptr [esp + 0x18] */
    const double t175 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x18u));
    /* 53d423 fmul qword ptr [0x905540] */
    const double t176 = R(t175 * ldd(g + (uint32_t)(0x905540u)));
    /* 53d429 fadd qword ptr [0x904e98] */
    const double t177 = R(t176 + ldd(g + (uint32_t)(0x904e98u)));
    /* 53d42f call 0x8287c0 */
    { const double n0_ = t177; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x53d434u, 1, 0);
    /* 53d434 mov ecx, eax */
    ecx = eax;
    /* 53d436 mov eax, 0x2d4279a3 */
    eax = 0x2d4279a3u;
    /* 53d43b imul ecx */
    const int64_t t178 = (int64_t)(int32_t)eax * (int32_t)ecx;
    eax = (uint32_t)t178; edx = (uint32_t)((uint64_t)t178 >> 32);
    /* 53d43d sar edx, 0x5 */
    const uint32_t t179 = (uint32_t)((int32_t)edx >> 5);
    edx = t179;
    /* 53d440 mov eax, edx */
    eax = edx;
    /* 53d442 shr eax, 0x1f */
    const uint32_t t180 = (uint32_t)(eax >> 31);
    eax = t180;
    /* 53d445 add eax, edx */
    const uint32_t t181 = (uint32_t)(eax + edx);
    eax = t181;
    /* 53d447 imul eax, eax, 0xb5 */
    const uint32_t t182 = (uint32_t)(eax * 0xb5u);
    eax = t182;
    /* 53d44d sub ecx, eax */
    const uint32_t t183 = (uint32_t)(ecx - eax);
    const uint32_t t184 = ecx;
    ecx = t183;
    /* 53d44f mov ecx, dword ptr [4*ecx + 0x1353400] */
    ecx = rd32(g + (uint32_t)(4*ecx + 0x1353400u));
    /* 53d456 add ecx, 0x6 */
    const uint32_t t185 = (uint32_t)(ecx + 0x6u);
    ecx = t185;
    /* 53d459 call 0x42ed30 */
    CALL(sub_42ed30, 0x42ed30u, 0x53d45eu, 0, 0);
    /* 53d45e fld dword ptr [esp + 0x30] */
    const double t186 = (double)ldf(g + (uint32_t)(esp + 0x30u));
    /* 53d462 fsub dword ptr [esp + 0x38] */
    const double t187 = R(t186 - (double)ldf(g + (uint32_t)(esp + 0x38u)));
    /* 53d466 fchs  */
    const double t188 = -t187;
    /* 53d468 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t188);
    /* 53d46c fld dword ptr [esp + 0x18] */
    const double t189 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 53d470 fchs  */
    const double t190 = -t189;
    /* 53d472 fld dword ptr [esp + 0x34] */
    const double t191 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 53d476 fsub dword ptr [esp + 0x3c] */
    const double t192 = R(t191 - (double)ldf(g + (uint32_t)(esp + 0x3cu)));
    /* 53d47a fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t192);
    /* 53d47e fld dword ptr [esp + 0x18] */
    const double t193 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 53d482 fchs  */
    const double t194 = -t193;
    /* 53d484 call 0x859b6a */
    { const double n0_ = t194; const double n1_ = t190; x[0] = n0_; x[1] = n1_; }
    CALL(sub_859b6a, 0x859b6au, 0x53d489u, 2, 1);
    /* 53d489 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)x[0]);
    /* 53d48d fld dword ptr [esp + 0x18] */
    const double t195 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 53d491 fmul qword ptr [0x905658] */
    const double t196 = R(t195 * ldd(g + (uint32_t)(0x905658u)));
    /* 53d497 call 0x8287c0 */
    { const double n0_ = t196; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x53d49cu, 1, 0);
    /* 53d49c test eax, eax */
    const uint32_t t197 = (eax & eax);
    /* 53d49e je 0x53d4a9 */
    if (t197 == 0) {
    fl_z = t197 == 0; fl_s = ((int32_t)t197 < 0);
    goto L_53d4a9;
    }
    fl_z = t197 == 0; fl_s = ((int32_t)t197 < 0);
    goto L_53d4a0;
    L_53d4dc: COVX(0x53d4dc);
    /* 53d4dc push 0x0 */
    const uint32_t t198 = 0x0u;
    esp -= 4; wr32(g + esp, t198);
    /* 53d4de mov eax, 0x8 */
    eax = 0x8u;
    /* 53d4e3 call 0x426420 */
    CALL(sub_426420, 0x426420u, 0x53d4e8u, 0, 0);
    /* 53d4e8 add esp, 0x4 */
    const uint32_t t199 = (uint32_t)(esp + 0x4u);
    esp = t199;
    /* 53d4eb push 0x1 */
    const uint32_t t200 = 0x1u;
    esp -= 4; wr32(g + esp, t200);
    /* 53d4ed mov eax, 0xa */
    eax = 0xau;
    /* 53d4f2 call 0x426420 */
    CALL(sub_426420, 0x426420u, 0x53d4f7u, 0, 0);
    /* 53d4f7 add esp, 0x4 */
    const uint32_t t201 = (uint32_t)(esp + 0x4u);
    esp = t201;
    /* 53d4fa jmp 0x53d5f8 */
    fl_z = t201 == 0; fl_s = ((int32_t)t201 < 0);
    goto L_53d5f8;
    L_53d4a9: COVX(0x53d4a9);
    /* 53d4a9 fld1  */
    /* 53d4ab sub esp, 0xc */
    const uint32_t t202 = (uint32_t)(esp - 0xcu);
    const uint32_t t203 = esp;
    esp = t202;
    /* 53d4ae fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)1.0);
    /* 53d4b2 xor eax, eax */
    eax = 0u;
    /* 53d4b4 fld dword ptr [esp + 0x20] */
    const double t204 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 53d4b8 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t204);
    /* 53d4bc fld dword ptr [esp + 0x1c] */
    const double t205 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 53d4c0 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t205);
    /* 53d4c3 call 0x7802b0 */
    CALL(sub_7802b0, 0x7802b0u, 0x53d4c8u, 0, 0);
    /* 53d4c8 mov ecx, dword ptr [esp + 0x34] */
    ecx = rd32(g + (uint32_t)(esp + 0x34u));
    /* 53d4cc add esp, 0xc */
    const uint32_t t206 = (uint32_t)(esp + 0xcu);
    esp = t206;
    /* 53d4cf cmp byte ptr [ecx + 0x80], 0x15 */
    const uint32_t t207 = (uint32_t)g[(uint32_t)(ecx + 0x80u)];
    const uint32_t t208 = 0x15u;
    /* 53d4d6 jne 0x53d5f8 */
    if ((uint8_t)t207 != (uint8_t)t208) {
    fl_z = (uint8_t)t207 == (uint8_t)t208; fl_s = ((int8_t)(uint8_t)(t207 - t208) < 0);
    goto L_53d5f8;
    }
    fl_z = (uint8_t)t207 == (uint8_t)t208; fl_s = ((int8_t)(uint8_t)(t207 - t208) < 0);
    goto L_53d4dc;
    L_53d4a0: COVX(0x53d4a0);
    /* 53d4a0 push eax */
    const uint32_t t209 = eax;
    esp -= 4; wr32(g + esp, t209);
    /* 53d4a1 call 0x427680 */
    CALL(sub_427680, 0x427680u, 0x53d4a6u, 0, 0);
    /* 53d4a6 add esp, 0x4 */
    const uint32_t t210 = (uint32_t)(esp + 0x4u);
    esp = t210;
    fl_z = t210 == 0; fl_s = ((int32_t)t210 < 0);
    goto L_53d4a9;

out:
    X86C_EPILOGUE
}
void *sub_5501a0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5501A0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_5501a0(s, g, SELF, 1); else body_5501a0(s, g, SELF, 0);
    return memory;
}

static inline __attribute__((always_inline)) void body_6edc30(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_6edc30: COVX(0x6edc30);
    /* 6edc30 push ebp */
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    /* 6edc31 mov ebp, esp */
    ebp = esp;
    /* 6edc33 and esp, -0x8 */
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    /* 6edc36 mov eax, dword ptr [ebp + 0x8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 6edc39 mov ecx, dword ptr [0x2670544] */
    ecx = rd32(g + (uint32_t)(0x2670544u));
    /* 6edc3f sub esp, 0x34 */
    const uint32_t t2 = (uint32_t)(esp - 0x34u);
    const uint32_t t3 = esp;
    esp = t2;
    /* 6edc42 push ebx */
    const uint32_t t4 = ebx;
    esp -= 4; wr32(g + esp, t4);
    /* 6edc43 mov ebx, dword ptr [eax + 0x34] */
    ebx = rd32(g + (uint32_t)(eax + 0x34u));
    /* 6edc46 mov eax, dword ptr [0x1a557fc] */
    eax = rd32(g + (uint32_t)(0x1a557fcu));
    /* 6edc4b lea edx, [eax + 0x30] */
    edx = (uint32_t)(eax + 0x30u);
    /* 6edc4e push esi */
    const uint32_t t5 = esi;
    esp -= 4; wr32(g + esp, t5);
    /* 6edc4f push edi */
    const uint32_t t6 = edi;
    esp -= 4; wr32(g + esp, t6);
    /* 6edc50 mov dword ptr [ecx + 0x20], 0xb0a54c */
    wr32(g + (uint32_t)(ecx + 0x20u), 0xb0a54cu);
    /* 6edc57 cmp edx, dword ptr [0x2670588] */
    const uint32_t t7 = edx;
    const uint32_t t8 = rd32(g + (uint32_t)(0x2670588u));
    /* 6edc5d ja 0x6edc71 */
    if (t7 > t8) {
    fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
    goto L_6edc71;
    }
    fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
    goto L_6edc5f;
    L_6edc71: COVX(0x6edc71);
    /* 6edc71 fld dword ptr [ebx + 0x1c] */
    const double t9 = (double)ldf(g + (uint32_t)(ebx + 0x1cu));
    /* 6edc74 sub esp, 0xc */
    const uint32_t t10 = (uint32_t)(esp - 0xcu);
    const uint32_t t11 = esp;
    esp = t10;
    /* 6edc77 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t9);
    /* 6edc7b fld dword ptr [ebx + 0x18] */
    const double t12 = (double)ldf(g + (uint32_t)(ebx + 0x18u));
    /* 6edc7e fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t12);
    /* 6edc82 fld dword ptr [ebx + 0x14] */
    const double t13 = (double)ldf(g + (uint32_t)(ebx + 0x14u));
    /* 6edc85 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t13);
    /* 6edc88 call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x6edc8du, 0, 0);
    /* 6edc8d movsx ecx, word ptr [0x1934b70] */
    ecx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x1934b70u));
    /* 6edc94 fld1  */
    /* 6edc96 add esp, 0xc */
    const uint32_t t14 = (uint32_t)(esp + 0xcu);
    esp = t14;
    /* 6edc99 sub ecx, 0x19 */
    const uint32_t t15 = (uint32_t)(ecx - 0x19u);
    const uint32_t t16 = ecx;
    ecx = t15;
    /* 6edc9c je 0x6edcb1 */
    if (t15 == 0) {
    { const double n0_ = 1.0; x[0] = n0_; }
    fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
    goto L_6edcb1;
    }
    { const double n0_ = 1.0; x[0] = n0_; }
    fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
    goto L_6edc9e;
    L_6edc5f: COVX(0x6edc5f);
    /* 6edc5f mov esi, eax */
    esi = eax;
    /* 6edc61 mov ecx, 0xc */
    ecx = 0xcu;
    /* 6edc66 mov edi, edx */
    edi = edx;
    /* 6edc68 mov eax, edx */
    eax = edx;
    /* 6edc6a rep movsd dword ptr es:[edi], dword ptr [esi] */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 6edc6c mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    goto L_6edc71;
    L_6edcb1: COVX(0x6edcb1);
    /* 6edcb1 fld dword ptr [0xdf23f4] */
    const double t17 = (double)ldf(g + (uint32_t)(0xdf23f4u));
    { const double n0_ = t17; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    goto L_6edcb7;
    L_6edc9e: COVX(0x6edc9e);
    /* 6edc9e sub ecx, 0x1 */
    const uint32_t t18 = (uint32_t)(ecx - 0x1u);
    const uint32_t t19 = ecx;
    ecx = t18;
    /* 6edca1 je 0x6edca9 */
    if (t18 == 0) {
    fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
    goto L_6edca9;
    }
    fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
    goto L_6edca3;
    L_6edcb7: COVX(0x6edcb7);
    /* 6edcb7 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    { const double n0_ = x[1]; x[0] = n0_; }
    goto L_6edcbb;
    L_6edca9: COVX(0x6edca9);
    /* 6edca9 fld dword ptr [0x145d484] */
    const double t20 = (double)ldf(g + (uint32_t)(0x145d484u));
    /* 6edcaf jmp 0x6edcb7 */
    { const double n0_ = t20; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    goto L_6edcb7;
    L_6edca3: COVX(0x6edca3);
    /* 6edca3 fst dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 6edca7 jmp 0x6edcbb */
    goto L_6edcbb;
    L_6edcbb: COVX(0x6edcbb);
    /* 6edcbb mov edx, dword ptr [ebp + 0x8] */
    edx = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 6edcbe fld dword ptr [edx + 0x40] */
    const double t21 = (double)ldf(g + (uint32_t)(edx + 0x40u));
    /* 6edcc1 mov edx, eax */
    edx = eax;
    /* 6edcc3 fsub qword ptr [0x904dc0] */
    const double t22 = R(t21 - ldd(g + (uint32_t)(0x904dc0u)));
    /* 6edcc9 lea ecx, [esp + 0x10] */
    ecx = (uint32_t)(esp + 0x10u);
    /* 6edccd fstp dword ptr [0x25effd0] */
    stf(g + (uint32_t)(0x25effd0u), (float)t22);
    /* 6edcd3 fld dword ptr [esp + 0xc] */
    const double t23 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 6edcd7 fst dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)t23);
    /* 6edcdd fst dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)t23);
    /* 6edce3 fstp dword ptr [0x25effdc] */
    stf(g + (uint32_t)(0x25effdcu), (float)t23);
    /* 6edce9 fld dword ptr [ebx + 0x20] */
    const double t24 = (double)ldf(g + (uint32_t)(ebx + 0x20u));
    /* 6edcec fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t24);
    /* 6edcf0 fld dword ptr [0x8af004] */
    const double t25 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 6edcf6 fst dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t25);
    /* 6edcfa fst dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t25);
    /* 6edcfe fst dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t25);
    /* 6edd02 fst dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t25);
    /* 6edd06 fst dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t25);
    /* 6edd0a fst dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t25);
    /* 6edd0e fst dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t25);
    /* 6edd12 fst dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t25);
    /* 6edd16 fxch st(1) */
    /* 6edd18 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)x[0]);
    /* 6edd1c fld dword ptr [ebx + 0x20] */
    const double t26 = (double)ldf(g + (uint32_t)(ebx + 0x20u));
    /* 6edd1f fstp dword ptr [esp + 0x38] */
    stf(g + (uint32_t)(esp + 0x38u), (float)t26);
    /* 6edd23 fstp dword ptr [esp + 0x3c] */
    stf(g + (uint32_t)(esp + 0x3cu), (float)t25);
    /* 6edd27 call 0x426e40 */
    CALL(sub_426e40, 0x426e40u, 0x6edd2cu, 0, 0);
    /* 6edd2c call 0x42d340 */
    CALL(sub_42d340, 0x42d340u, 0x6edd31u, 0, 0);
    /* 6edd31 push 0x42d650 */
    const uint32_t t27 = 0x42d650u;
    esp -= 4; wr32(g + esp, t27);
    /* 6edd36 push 0xb0abb4 */
    const uint32_t t28 = 0xb0abb4u;
    esp -= 4; wr32(g + esp, t28);
    /* 6edd3b call 0x42eb30 */
    CALL(sub_42eb30, 0x42eb30u, 0x6edd40u, 0, 0);
    /* 6edd40 mov eax, dword ptr [0x1a557fc] */
    eax = rd32(g + (uint32_t)(0x1a557fcu));
    /* 6edd45 add eax, -0x30 */
    const uint32_t t29 = (uint32_t)(eax + 0xffffffd0u);
    eax = t29;
    /* 6edd48 add esp, 0x8 */
    const uint32_t t30 = (uint32_t)(esp + 0x8u);
    esp = t30;
    /* 6edd4b cmp eax, dword ptr [0x267053c] */
    const uint32_t t31 = eax;
    const uint32_t t32 = rd32(g + (uint32_t)(0x267053cu));
    /* 6edd51 jb 0x6edd58 */
    if (t31 < t32) {
    fl_z = (uint32_t)t31 == (uint32_t)t32; fl_s = ((int32_t)(uint32_t)(t31 - t32) < 0);
    goto L_6edd58;
    }
    fl_z = (uint32_t)t31 == (uint32_t)t32; fl_s = ((int32_t)(uint32_t)(t31 - t32) < 0);
    goto L_6edd53;
    L_6edd58: COVX(0x6edd58);
    /* 6edd58 fld dword ptr [0x8af004] */
    const double t33 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 6edd5e pop edi */
    const uint32_t t34 = rd32(g + esp);
    esp += 4;
    edi = t34;
    /* 6edd5f fst dword ptr [0x25effd0] */
    stf(g + (uint32_t)(0x25effd0u), (float)t33);
    /* 6edd65 pop esi */
    const uint32_t t35 = rd32(g + esp);
    esp += 4;
    esi = t35;
    /* 6edd66 fst dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)t33);
    /* 6edd6c pop ebx */
    const uint32_t t36 = rd32(g + esp);
    esp += 4;
    ebx = t36;
    /* 6edd6d fst dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)t33);
    /* 6edd73 fstp dword ptr [0x25effdc] */
    stf(g + (uint32_t)(0x25effdcu), (float)t33);
    /* 6edd79 mov esp, ebp */
    esp = ebp;
    /* 6edd7b pop ebp */
    const uint32_t t37 = rd32(g + esp);
    esp += 4;
    ebp = t37;
    /* 6edd7c ret  */
    esp += 4;
    goto out;
    L_6edd53: COVX(0x6edd53);
    /* 6edd53 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    goto L_6edd58;

out:
    X86C_EPILOGUE
}
void *sub_6edc30(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x6EDC30U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_6edc30(s, g, SELF, 1); else body_6edc30(s, g, SELF, 0);
    return memory;
}

static inline __attribute__((always_inline)) void body_55d310(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_55d310: COVX(0x55d310);
    /* 55d310 push ebp */
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    /* 55d311 mov ebp, esp */
    ebp = esp;
    /* 55d313 and esp, -0x8 */
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    /* 55d316 push ecx */
    const uint32_t t2 = ecx;
    esp -= 4; wr32(g + esp, t2);
    /* 55d317 push ebx */
    const uint32_t t3 = ebx;
    esp -= 4; wr32(g + esp, t3);
    /* 55d318 mov ebx, dword ptr [ebp + 0x8] */
    ebx = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 55d31b push esi */
    const uint32_t t4 = esi;
    esp -= 4; wr32(g + esp, t4);
    /* 55d31c mov esi, dword ptr [ebx + 0x34] */
    esi = rd32(g + (uint32_t)(ebx + 0x34u));
    /* 55d31f push edi */
    const uint32_t t5 = edi;
    esp -= 4; wr32(g + esp, t5);
    /* 55d320 mov edi, dword ptr [ebx + 0x38] */
    edi = rd32(g + (uint32_t)(ebx + 0x38u));
    /* 55d323 or word ptr [edi + 0x40], 0x4 */
    const uint32_t t6 = (uint32_t)(rd16z(g + (uint32_t)(edi + 0x40u)) | 0x4u);
    wr16(g + (uint32_t)(edi + 0x40u), t6);
    /* 55d328 movsx eax, byte ptr [esi] */
    eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(esi)];
    /* 55d32b mov dword ptr [0x1dbe56c], 0x0 */
    wr32(g + (uint32_t)(0x1dbe56cu), 0x0u);
    /* 55d335 cmp eax, 0x3 */
    const uint32_t t7 = eax;
    const uint32_t t8 = 0x3u;
    /* 55d338 ja 0x55d361 */
    if (t7 > t8) {
    fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
    goto L_55d361;
    }
    fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
    goto L_55d33a;
    L_55d361: COVX(0x55d361);
    /* 55d361 cmp byte ptr [esi], 0x1 */
    const uint32_t t9 = (uint32_t)g[(uint32_t)(esi)];
    const uint32_t t10 = 0x1u;
    /* 55d364 jne 0x55d384 */
    if ((uint8_t)t9 != (uint8_t)t10) {
    fl_z = (uint8_t)t9 == (uint8_t)t10; fl_s = ((int8_t)(uint8_t)(t9 - t10) < 0);
    goto L_55d384;
    }
    fl_z = (uint8_t)t9 == (uint8_t)t10; fl_s = ((int8_t)(uint8_t)(t9 - t10) < 0);
    goto L_55d366;
    L_55d33a: COVX(0x55d33a);
    /* 55d33a jmp dword ptr [4*eax + 0x55d39c] */
    switch (eax) {
    case 0u:
    goto L_55d341;
    case 1u:
    goto L_55d34a;
    case 2u:
    goto L_55d353;
    case 3u:
    goto L_55d35a;
    default: __builtin_unreachable();
    }
    L_55d384: COVX(0x55d384);
    /* 55d384 mov dword ptr [0x1dbe574], 0x0 */
    wr32(g + (uint32_t)(0x1dbe574u), 0x0u);
    goto L_55d38e;
    L_55d366: COVX(0x55d366);
    /* 55d366 mov eax, edi */
    eax = edi;
    /* 55d368 call 0x77fc30 */
    CALL(sub_77fc30, 0x77fc30u, 0x55d36du, 0, 1);
    /* 55d36d fcomp qword ptr [0x904eb0] */
    const unsigned t11 = cmpcc(x[0], ldd(g + (uint32_t)(0x904eb0u)));
    /* 55d373 mov dword ptr [0x1dbe574], 0x1 */
    wr32(g + (uint32_t)(0x1dbe574u), 0x1u);
    /* 55d37d fnstsw ax */
    ax_sw = swbase | t11 | (((top0 - 0u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 55d37f test ah, 0x41 */
    /* 55d382 je 0x55d38e */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    goto L_55d38e;
    }
    goto L_55d384;
    L_55d341: COVX(0x55d341);
    /* 55d341 mov edx, ebx */
    edx = ebx;
    /* 55d343 call 0x55cc40 */
    CALL(sub_55cc40, 0x55cc40u, 0x55d348u, 0, 0);
    /* 55d348 jmp 0x55d361 */
    goto L_55d361;
    L_55d34a: COVX(0x55d34a);
    /* 55d34a mov eax, ebx */
    eax = ebx;
    /* 55d34c call 0x55ccc0 */
    CALL(sub_55ccc0, 0x55ccc0u, 0x55d351u, 0, 0);
    /* 55d351 jmp 0x55d361 */
    goto L_55d361;
    L_55d353: COVX(0x55d353);
    /* 55d353 call 0x55d150 */
    CALL(sub_55d150, 0x55d150u, 0x55d358u, 0, 0);
    /* 55d358 jmp 0x55d361 */
    goto L_55d361;
    L_55d35a: COVX(0x55d35a);
    /* 55d35a mov edx, ebx */
    edx = ebx;
    /* 55d35c call 0x55d230 */
    CALL(sub_55d230, 0x55d230u, 0x55d361u, 0, 0);
    goto L_55d361;
    L_55d38e: COVX(0x55d38e);
    /* 55d38e mov esi, ebx */
    esi = ebx;
    /* 55d390 call 0x47e750 */
    CALL(sub_47e750, 0x47e750u, 0x55d395u, 0, 0);
    /* 55d395 pop edi */
    const uint32_t t12 = rd32(g + esp);
    esp += 4;
    edi = t12;
    /* 55d396 pop esi */
    const uint32_t t13 = rd32(g + esp);
    esp += 4;
    esi = t13;
    /* 55d397 pop ebx */
    const uint32_t t14 = rd32(g + esp);
    esp += 4;
    ebx = t14;
    /* 55d398 mov esp, ebp */
    esp = ebp;
    /* 55d39a pop ebp */
    const uint32_t t15 = rd32(g + esp);
    esp += 4;
    ebp = t15;
    /* 55d39b ret  */
    esp += 4;
    goto out;

out:
    X86C_EPILOGUE
}
void *sub_55d310(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x55D310U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_55d310(s, g, SELF, 1); else body_55d310(s, g, SELF, 0);
    return memory;
}

static inline __attribute__((always_inline)) void body_5980e0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_5980e0: COVX(0x5980e0);
    /* 5980e0 push ebp */
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    /* 5980e1 mov ebp, esp */
    ebp = esp;
    /* 5980e3 and esp, -0x8 */
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    /* 5980e6 mov eax, dword ptr [0x1a5af18] */
    eax = rd32(g + (uint32_t)(0x1a5af18u));
    /* 5980eb mov ecx, dword ptr [eax + 0x40] */
    ecx = rd32(g + (uint32_t)(eax + 0x40u));
    /* 5980ee sub esp, 0x28 */
    const uint32_t t2 = (uint32_t)(esp - 0x28u);
    const uint32_t t3 = esp;
    esp = t2;
    /* 5980f1 cmp dword ptr [ecx], 0xc */
    const uint32_t t4 = rd32(g + (uint32_t)(ecx));
    const uint32_t t5 = 0xcu;
    /* 5980f4 push ebx */
    const uint32_t t6 = ebx;
    esp -= 4; wr32(g + esp, t6);
    /* 5980f5 push ebp */
    const uint32_t t7 = ebp;
    esp -= 4; wr32(g + esp, t7);
    /* 5980f6 push esi */
    const uint32_t t8 = esi;
    esp -= 4; wr32(g + esp, t8);
    /* 5980f7 push edi */
    const uint32_t t9 = edi;
    esp -= 4; wr32(g + esp, t9);
    /* 5980f8 je 0x598781 */
    if (t4 == t5) {
    fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
    goto L_598781;
    }
    fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
    goto L_5980fe;
    L_598781: COVX(0x598781);
    /* 598781 pop edi */
    const uint32_t t10 = rd32(g + esp);
    esp += 4;
    edi = t10;
    /* 598782 pop esi */
    const uint32_t t11 = rd32(g + esp);
    esp += 4;
    esi = t11;
    /* 598783 pop ebp */
    const uint32_t t12 = rd32(g + esp);
    esp += 4;
    ebp = t12;
    /* 598784 pop ebx */
    const uint32_t t13 = rd32(g + esp);
    esp += 4;
    ebx = t13;
    /* 598785 mov esp, ebp */
    esp = ebp;
    /* 598787 pop ebp */
    const uint32_t t14 = rd32(g + esp);
    esp += 4;
    ebp = t14;
    /* 598788 ret  */
    esp += 4;
    goto out;
    L_5980fe: COVX(0x5980fe);
    /* 5980fe fld dword ptr [0x8af004] */
    const double t15 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 598104 mov dword ptr [esp + 0x2c], 0x0 */
    wr32(g + (uint32_t)(esp + 0x2cu), 0x0u);
    /* 59810c fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t15);
    /* 598110 mov byte ptr [0x25effcc], 0x0 */
    g[(uint32_t)(0x25effccu)] = (u8)(0x0u);
    /* 598117 fld1  */
    /* 598119 fst dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)1.0);
    /* 59811d fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)1.0);
    /* 598121 call 0x42a870 */
    CALL(sub_42a870, 0x42a870u, 0x598126u, 0, 0);
    /* 598126 fld1  */
    /* 598128 mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 59812d mov edx, dword ptr [eax + 0xc] */
    edx = rd32(g + (uint32_t)(eax + 0xcu));
    /* 598130 and edx, 0x3ffffff */
    const uint32_t t16 = (uint32_t)(edx & 0x3ffffffu);
    edx = t16;
    /* 598136 or edx, 0x94000000 */
    const uint32_t t17 = (uint32_t)(edx | 0x94000000u);
    edx = t17;
    /* 59813c mov dword ptr [eax + 0xc], edx */
    wr32(g + (uint32_t)(eax + 0xcu), edx);
    /* 59813f fst dword ptr [0x25effd0] */
    stf(g + (uint32_t)(0x25effd0u), (float)1.0);
    /* 598145 mov eax, dword ptr [0x1a5af18] */
    eax = rd32(g + (uint32_t)(0x1a5af18u));
    /* 59814a fst dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)1.0);
    /* 598150 fst dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)1.0);
    /* 598156 mov dword ptr [esp + 0x30], 0x1361d00 */
    wr32(g + (uint32_t)(esp + 0x30u), 0x1361d00u);
    /* 59815e fst dword ptr [0x25effdc] */
    stf(g + (uint32_t)(0x25effdcu), (float)1.0);
    /* 598164 mov ecx, dword ptr [eax + 0x40] */
    ecx = rd32(g + (uint32_t)(eax + 0x40u));
    /* 598167 cmp dword ptr [ecx], 0x7 */
    const uint32_t t18 = rd32(g + (uint32_t)(ecx));
    const uint32_t t19 = 0x7u;
    /* 59816a fld dword ptr [0x11c9c0c] */
    const double t20 = (double)ldf(g + (uint32_t)(0x11c9c0cu));
    /* 598170 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t20);
    /* 598174 mov dword ptr [esp + 0x34], 0x8a5cd0 */
    wr32(g + (uint32_t)(esp + 0x34u), 0x8a5cd0u);
    /* 59817c fld dword ptr [0x11c9c10] */
    const double t21 = (double)ldf(g + (uint32_t)(0x11c9c10u));
    /* 598182 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t21);
    /* 598186 jl 0x598196 */
    if ((int32_t)t18 < (int32_t)t19) {
    { const double n0_ = 1.0; x[0] = n0_; }
    fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
    goto L_598196;
    }
    { const double n0_ = 1.0; x[0] = n0_; }
    fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
    goto L_598188;
    L_598196: COVX(0x598196);
    /* 598196 fst dword ptr [0x25effd0] */
    stf(g + (uint32_t)(0x25effd0u), (float)x[0]);
    /* 59819c push 0x22 */
    const uint32_t t22 = 0x22u;
    esp -= 4; wr32(g + esp, t22);
    /* 59819e fst dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)x[0]);
    /* 5981a4 push ecx */
    const uint32_t t23 = ecx;
    esp -= 4; wr32(g + esp, t23);
    /* 5981a5 fstp dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)x[0]);
    /* 5981ab lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 5981af fld dword ptr [0x8af004] */
    const double t24 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 5981b5 mov eax, 0x12 */
    eax = 0x12u;
    /* 5981ba fstp dword ptr [0x25effdc] */
    stf(g + (uint32_t)(0x25effdcu), (float)t24);
    /* 5981c0 fld dword ptr [esp + 0x1c] */
    const double t25 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 5981c4 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t25);
    /* 5981c8 fld dword ptr [esp + 0x18] */
    const double t26 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 5981cc fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t26);
    /* 5981d0 fld dword ptr [0x130c9c4] */
    const double t27 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 5981d6 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t27);
    /* 5981d9 push edx */
    const uint32_t t28 = edx;
    esp -= 4; wr32(g + esp, t28);
    /* 5981da call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x5981dfu, 0, 0);
    /* 5981df fld1  */
    /* 5981e1 fst dword ptr [0x25effd0] */
    stf(g + (uint32_t)(0x25effd0u), (float)1.0);
    /* 5981e7 add esp, 0xc */
    const uint32_t t29 = (uint32_t)(esp + 0xcu);
    esp = t29;
    /* 5981ea fst dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)1.0);
    /* 5981f0 push 0x22 */
    const uint32_t t30 = 0x22u;
    esp -= 4; wr32(g + esp, t30);
    /* 5981f2 fst dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)1.0);
    /* 5981f8 push ecx */
    const uint32_t t31 = ecx;
    esp -= 4; wr32(g + esp, t31);
    /* 5981f9 fstp dword ptr [0x25effdc] */
    stf(g + (uint32_t)(0x25effdcu), (float)1.0);
    /* 5981ff lea eax, [esp + 0x20] */
    eax = (uint32_t)(esp + 0x20u);
    /* 598203 fld dword ptr [esp + 0x1c] */
    const double t32 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 598207 fadd qword ptr [0x906ca8] */
    const double t33 = R(t32 + ldd(g + (uint32_t)(0x906ca8u)));
    /* 59820d fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t33);
    /* 598211 fld dword ptr [0x130c9c4] */
    const double t34 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 598217 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t34);
    /* 59821a push eax */
    const uint32_t t35 = eax;
    esp -= 4; wr32(g + esp, t35);
    /* 59821b mov eax, 0x1d */
    eax = 0x1du;
    /* 598220 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x598225u, 0, 0);
    /* 598225 fld dword ptr [esp + 0x20] */
    const double t36 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 598229 fadd qword ptr [0x906ff0] */
    const double t37 = R(t36 + ldd(g + (uint32_t)(0x906ff0u)));
    /* 59822f add esp, 0xc */
    const uint32_t t38 = (uint32_t)(esp + 0xcu);
    esp = t38;
    /* 598232 push 0x22 */
    const uint32_t t39 = 0x22u;
    esp -= 4; wr32(g + esp, t39);
    /* 598234 push ecx */
    const uint32_t t40 = ecx;
    esp -= 4; wr32(g + esp, t40);
    /* 598235 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t37);
    /* 598239 lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 59823d fld dword ptr [0x130c9c4] */
    const double t41 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 598243 mov eax, 0x1d */
    eax = 0x1du;
    /* 598248 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t41);
    /* 59824b push ecx */
    const uint32_t t42 = ecx;
    esp -= 4; wr32(g + esp, t42);
    /* 59824c call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x598251u, 0, 0);
    /* 598251 fld dword ptr [esp + 0x20] */
    const double t43 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 598255 movzx ecx, byte ptr [0x1a0fbd2] */
    ecx = (uint32_t)g[(uint32_t)(0x1a0fbd2u)];
    /* 59825c fadd qword ptr [0x906fe8] */
    const double t44 = R(t43 + ldd(g + (uint32_t)(0x906fe8u)));
    /* 598262 movzx ax, byte ptr [0x1a0fbd1] */
    eax = (eax & 0xFFFF0000u) | (((uint32_t)g[(uint32_t)(0x1a0fbd1u)]) & 0xFFFFu);
    /* 59826a imul ecx, ecx, 0x64 */
    const uint32_t t45 = (uint32_t)(ecx * 0x64u);
    ecx = t45;
    /* 59826d fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t44);
    /* 598271 fld dword ptr [esp + 0x1c] */
    const double t46 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 598275 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t46);
    /* 598279 fld dword ptr [0x130c9c4] */
    const double t47 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 59827f movzx dx, byte ptr [0x1a0fbd0] */
    edx = (edx & 0xFFFF0000u) | (((uint32_t)g[(uint32_t)(0x1a0fbd0u)]) & 0xFFFFu);
    /* 598287 movzx esi, dx */
    esi = (edx & 0xFFFFu);
    /* 59828a movzx ebp, ax */
    ebp = (eax & 0xFFFFu);
    /* 59828d mov eax, 0x88888889 */
    eax = 0x88888889u;
    /* 598292 imul ecx */
    const int64_t t48 = (int64_t)(int32_t)eax * (int32_t)ecx;
    eax = (uint32_t)t48; edx = (uint32_t)((uint64_t)t48 >> 32);
    /* 598294 add edx, ecx */
    const uint32_t t49 = (uint32_t)(edx + ecx);
    edx = t49;
    /* 598296 sar edx, 0x5 */
    const uint32_t t50 = (uint32_t)((int32_t)edx >> 5);
    edx = t50;
    /* 598299 mov ecx, edx */
    ecx = edx;
    /* 59829b movzx edi, si */
    edi = (esi & 0xFFFFu);
    /* 59829e shr ecx, 0x1f */
    const uint32_t t51 = (uint32_t)(ecx >> 31);
    ecx = t51;
    /* 5982a1 add ecx, edx */
    const uint32_t t52 = (uint32_t)(ecx + edx);
    ecx = t52;
    /* 5982a3 mov eax, 0x66666667 */
    eax = 0x66666667u;
    /* 5982a8 imul edi */
    const int64_t t53 = (int64_t)(int32_t)eax * (int32_t)edi;
    eax = (uint32_t)t53; edx = (uint32_t)((uint64_t)t53 >> 32);
    /* 5982aa sar edx, 0x2 */
    const uint32_t t54 = (uint32_t)((int32_t)edx >> 2);
    edx = t54;
    /* 5982ad mov esi, edx */
    esi = edx;
    /* 5982af add esp, 0xc */
    const uint32_t t55 = (uint32_t)(esp + 0xcu);
    esp = t55;
    /* 5982b2 shr esi, 0x1f */
    const uint32_t t56 = (uint32_t)(esi >> 31);
    esi = t56;
    /* 5982b5 add esi, edx */
    const uint32_t t57 = (uint32_t)(esi + edx);
    esi = t57;
    /* 5982b7 lea eax, [esi + 0x13] */
    eax = (uint32_t)(esi + 0x13u);
    /* 5982ba lea edx, [eax + 4*eax] */
    edx = (uint32_t)(eax + 4*eax);
    /* 5982bd movzx ebx, cx */
    ebx = (ecx & 0xFFFFu);
    /* 5982c0 movsx ecx, word ptr [4*edx + 0x8a5ce2] */
    ecx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*edx + 0x8a5ce2u));
    /* 5982c8 push ecx */
    const uint32_t t58 = ecx;
    esp -= 4; wr32(g + esp, t58);
    /* 5982c9 push ecx */
    const uint32_t t59 = ecx;
    esp -= 4; wr32(g + esp, t59);
    /* 5982ca lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 5982ce fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t47);
    /* 5982d1 push edx */
    const uint32_t t60 = edx;
    esp -= 4; wr32(g + esp, t60);
    /* 5982d2 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x5982d7u, 0, 0);
    /* 5982d7 fld dword ptr [esp + 0x24] */
    const double t61 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 5982db fadd qword ptr [0x904e80] */
    const double t62 = R(t61 + ldd(g + (uint32_t)(0x904e80u)));
    /* 5982e1 lea eax, [esi + 4*esi] */
    eax = (uint32_t)(esi + 4*esi);
    /* 5982e4 add eax, eax */
    const uint32_t t63 = (uint32_t)(eax + eax);
    eax = t63;
    /* 5982e6 sub edi, eax */
    const uint32_t t64 = (uint32_t)(edi - eax);
    const uint32_t t65 = edi;
    edi = t64;
    /* 5982e8 add edi, 0x13 */
    const uint32_t t66 = (uint32_t)(edi + 0x13u);
    edi = t66;
    /* 5982eb fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t62);
    /* 5982ef fld dword ptr [esp + 0x1c] */
    const double t67 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 5982f3 mov eax, edi */
    eax = edi;
    /* 5982f5 lea ecx, [eax + 4*eax] */
    ecx = (uint32_t)(eax + 4*eax);
    /* 5982f8 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t67);
    /* 5982fc movsx edx, word ptr [4*ecx + 0x8a5ce2] */
    edx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*ecx + 0x8a5ce2u));
    /* 598304 fld dword ptr [0x130c9c4] */
    const double t68 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 59830a add esp, 0xc */
    const uint32_t t69 = (uint32_t)(esp + 0xcu);
    esp = t69;
    /* 59830d push edx */
    const uint32_t t70 = edx;
    esp -= 4; wr32(g + esp, t70);
    /* 59830e push ecx */
    const uint32_t t71 = ecx;
    esp -= 4; wr32(g + esp, t71);
    /* 59830f lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 598313 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t68);
    /* 598316 push ecx */
    const uint32_t t72 = ecx;
    esp -= 4; wr32(g + esp, t72);
    /* 598317 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x59831cu, 0, 0);
    /* 59831c fld dword ptr [esp + 0x20] */
    const double t73 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 598320 movzx edi, bp */
    edi = (ebp & 0xFFFFu);
    /* 598323 fadd qword ptr [0x906fe0] */
    const double t74 = R(t73 + ldd(g + (uint32_t)(0x906fe0u)));
    /* 598329 mov eax, 0x66666667 */
    eax = 0x66666667u;
    /* 59832e imul edi */
    const int64_t t75 = (int64_t)(int32_t)eax * (int32_t)edi;
    eax = (uint32_t)t75; edx = (uint32_t)((uint64_t)t75 >> 32);
    /* 598330 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t74);
    /* 598334 fld dword ptr [esp + 0x1c] */
    const double t76 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 598338 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t76);
    /* 59833c fld dword ptr [0x130c9c4] */
    const double t77 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 598342 sar edx, 0x2 */
    const uint32_t t78 = (uint32_t)((int32_t)edx >> 2);
    edx = t78;
    /* 598345 mov esi, edx */
    esi = edx;
    /* 598347 shr esi, 0x1f */
    const uint32_t t79 = (uint32_t)(esi >> 31);
    esi = t79;
    /* 59834a add esi, edx */
    const uint32_t t80 = (uint32_t)(esi + edx);
    esi = t80;
    /* 59834c lea eax, [esi + 0x13] */
    eax = (uint32_t)(esi + 0x13u);
    /* 59834f lea edx, [eax + 4*eax] */
    edx = (uint32_t)(eax + 4*eax);
    /* 598352 movsx ecx, word ptr [4*edx + 0x8a5ce2] */
    ecx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*edx + 0x8a5ce2u));
    /* 59835a add esp, 0xc */
    const uint32_t t81 = (uint32_t)(esp + 0xcu);
    esp = t81;
    /* 59835d push ecx */
    const uint32_t t82 = ecx;
    esp -= 4; wr32(g + esp, t82);
    /* 59835e push ecx */
    const uint32_t t83 = ecx;
    esp -= 4; wr32(g + esp, t83);
    /* 59835f lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 598363 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t77);
    /* 598366 push edx */
    const uint32_t t84 = edx;
    esp -= 4; wr32(g + esp, t84);
    /* 598367 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x59836cu, 0, 0);
    /* 59836c fld dword ptr [esp + 0x24] */
    const double t85 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 598370 lea eax, [esi + 4*esi] */
    eax = (uint32_t)(esi + 4*esi);
    /* 598373 fadd qword ptr [0x904e80] */
    const double t86 = R(t85 + ldd(g + (uint32_t)(0x904e80u)));
    /* 598379 add eax, eax */
    const uint32_t t87 = (uint32_t)(eax + eax);
    eax = t87;
    /* 59837b sub edi, eax */
    const uint32_t t88 = (uint32_t)(edi - eax);
    const uint32_t t89 = edi;
    edi = t88;
    /* 59837d add edi, 0x13 */
    const uint32_t t90 = (uint32_t)(edi + 0x13u);
    edi = t90;
    /* 598380 mov eax, edi */
    eax = edi;
    /* 598382 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t86);
    /* 598386 fld dword ptr [esp + 0x1c] */
    const double t91 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 59838a lea ecx, [eax + 4*eax] */
    ecx = (uint32_t)(eax + 4*eax);
    /* 59838d movsx edx, word ptr [4*ecx + 0x8a5ce2] */
    edx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*ecx + 0x8a5ce2u));
    /* 598395 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t91);
    /* 598399 fld dword ptr [0x130c9c4] */
    const double t92 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 59839f add esp, 0xc */
    const uint32_t t93 = (uint32_t)(esp + 0xcu);
    esp = t93;
    /* 5983a2 push edx */
    const uint32_t t94 = edx;
    esp -= 4; wr32(g + esp, t94);
    /* 5983a3 push ecx */
    const uint32_t t95 = ecx;
    esp -= 4; wr32(g + esp, t95);
    /* 5983a4 lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 5983a8 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t92);
    /* 5983ab push ecx */
    const uint32_t t96 = ecx;
    esp -= 4; wr32(g + esp, t96);
    /* 5983ac call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x5983b1u, 0, 0);
    /* 5983b1 fld dword ptr [esp + 0x20] */
    const double t97 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 5983b5 movzx edi, bx */
    edi = (ebx & 0xFFFFu);
    /* 5983b8 fadd qword ptr [0x9052f8] */
    const double t98 = R(t97 + ldd(g + (uint32_t)(0x9052f8u)));
    /* 5983be mov eax, 0x66666667 */
    eax = 0x66666667u;
    /* 5983c3 imul edi */
    const int64_t t99 = (int64_t)(int32_t)eax * (int32_t)edi;
    eax = (uint32_t)t99; edx = (uint32_t)((uint64_t)t99 >> 32);
    /* 5983c5 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t98);
    /* 5983c9 fld dword ptr [esp + 0x1c] */
    const double t100 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 5983cd fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t100);
    /* 5983d1 sar edx, 0x2 */
    const uint32_t t101 = (uint32_t)((int32_t)edx >> 2);
    edx = t101;
    /* 5983d4 mov esi, edx */
    esi = edx;
    /* 5983d6 shr esi, 0x1f */
    const uint32_t t102 = (uint32_t)(esi >> 31);
    esi = t102;
    /* 5983d9 add esp, 0xc */
    const uint32_t t103 = (uint32_t)(esp + 0xcu);
    esp = t103;
    /* 5983dc add esi, edx */
    const uint32_t t104 = (uint32_t)(esi + edx);
    esi = t104;
    /* 5983de lea eax, [esi + 0x13] */
    eax = (uint32_t)(esi + 0x13u);
    /* 5983e1 lea edx, [eax + 4*eax] */
    edx = (uint32_t)(eax + 4*eax);
    /* 5983e4 movsx ecx, word ptr [4*edx + 0x8a5ce2] */
    ecx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*edx + 0x8a5ce2u));
    /* 5983ec fld dword ptr [0x130c9c4] */
    const double t105 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 5983f2 push ecx */
    const uint32_t t106 = ecx;
    esp -= 4; wr32(g + esp, t106);
    /* 5983f3 push ecx */
    const uint32_t t107 = ecx;
    esp -= 4; wr32(g + esp, t107);
    /* 5983f4 lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 5983f8 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t105);
    /* 5983fb push edx */
    const uint32_t t108 = edx;
    esp -= 4; wr32(g + esp, t108);
    /* 5983fc call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x598401u, 0, 0);
    /* 598401 fld dword ptr [esp + 0x24] */
    const double t109 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 598405 fadd qword ptr [0x904e80] */
    const double t110 = R(t109 + ldd(g + (uint32_t)(0x904e80u)));
    /* 59840b lea eax, [esi + 4*esi] */
    eax = (uint32_t)(esi + 4*esi);
    /* 59840e add eax, eax */
    const uint32_t t111 = (uint32_t)(eax + eax);
    eax = t111;
    /* 598410 sub edi, eax */
    const uint32_t t112 = (uint32_t)(edi - eax);
    const uint32_t t113 = edi;
    edi = t112;
    /* 598412 add edi, 0x13 */
    const uint32_t t114 = (uint32_t)(edi + 0x13u);
    edi = t114;
    /* 598415 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t110);
    /* 598419 fld dword ptr [esp + 0x1c] */
    const double t115 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 59841d mov eax, edi */
    eax = edi;
    /* 59841f lea ecx, [eax + 4*eax] */
    ecx = (uint32_t)(eax + 4*eax);
    /* 598422 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t115);
    /* 598426 movsx edx, word ptr [4*ecx + 0x8a5ce2] */
    edx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*ecx + 0x8a5ce2u));
    /* 59842e fld dword ptr [0x130c9c4] */
    const double t116 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 598434 add esp, 0xc */
    const uint32_t t117 = (uint32_t)(esp + 0xcu);
    esp = t117;
    /* 598437 push edx */
    const uint32_t t118 = edx;
    esp -= 4; wr32(g + esp, t118);
    /* 598438 push ecx */
    const uint32_t t119 = ecx;
    esp -= 4; wr32(g + esp, t119);
    /* 598439 lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 59843d fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t116);
    /* 598440 push ecx */
    const uint32_t t120 = ecx;
    esp -= 4; wr32(g + esp, t120);
    /* 598441 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x598446u, 0, 0);
    /* 598446 fld dword ptr [0x11c9c14] */
    const double t121 = (double)ldf(g + (uint32_t)(0x11c9c14u));
    /* 59844c mov edx, dword ptr [0x1a5af18] */
    edx = rd32(g + (uint32_t)(0x1a5af18u));
    /* 598452 mov eax, dword ptr [edx + 0x40] */
    eax = rd32(g + (uint32_t)(edx + 0x40u));
    /* 598455 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t121);
    /* 598459 fld dword ptr [0x11c9c18] */
    const double t122 = (double)ldf(g + (uint32_t)(0x11c9c18u));
    /* 59845f add esp, 0xc */
    const uint32_t t123 = (uint32_t)(esp + 0xcu);
    esp = t123;
    /* 598462 cmp dword ptr [eax], 0x7 */
    const uint32_t t124 = rd32(g + (uint32_t)(eax));
    const uint32_t t125 = 0x7u;
    /* 598465 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t122);
    /* 598469 jl 0x598479 */
    if ((int32_t)t124 < (int32_t)t125) {
    fl_z = (uint32_t)t124 == (uint32_t)t125; fl_s = ((int32_t)(uint32_t)(t124 - t125) < 0);
    goto L_598479;
    }
    fl_z = (uint32_t)t124 == (uint32_t)t125; fl_s = ((int32_t)(uint32_t)(t124 - t125) < 0);
    goto L_59846b;
    L_598188: COVX(0x598188);
    /* 598188 fld dword ptr [esp + 0x10] */
    const double t126 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 59818c fadd qword ptr [0x905b58] */
    const double t127 = R(t126 + ldd(g + (uint32_t)(0x905b58u)));
    /* 598192 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t127);
    goto L_598196;
    L_598479: COVX(0x598479);
    /* 598479 cmp dword ptr [0x1db10a4], 0x0 */
    const uint32_t t128 = rd32(g + (uint32_t)(0x1db10a4u));
    const uint32_t t129 = 0x0u;
    /* 598480 fld1  */
    /* 598482 fst dword ptr [0x25effd0] */
    stf(g + (uint32_t)(0x25effd0u), (float)1.0);
    /* 598488 fld dword ptr [0xdf23f4] */
    const double t130 = (double)ldf(g + (uint32_t)(0xdf23f4u));
    /* 59848e fst dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)t130);
    /* 598494 fstp dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)t130);
    /* 59849a fst dword ptr [0x25effdc] */
    stf(g + (uint32_t)(0x25effdcu), (float)1.0);
    /* 5984a0 fst dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)1.0);
    /* 5984a4 fst dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)1.0);
    /* 5984a8 je 0x59875d */
    if (t128 == t129) {
    { const double n0_ = 1.0; x[0] = n0_; }
    fl_z = (uint32_t)t128 == (uint32_t)t129; fl_s = ((int32_t)(uint32_t)(t128 - t129) < 0);
    goto L_59875d;
    }
    { const double n0_ = 1.0; x[0] = n0_; }
    fl_z = (uint32_t)t128 == (uint32_t)t129; fl_s = ((int32_t)(uint32_t)(t128 - t129) < 0);
    goto L_5984ae;
    L_59846b: COVX(0x59846b);
    /* 59846b fld dword ptr [esp + 0x10] */
    const double t131 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 59846f fadd qword ptr [0x905b58] */
    const double t132 = R(t131 + ldd(g + (uint32_t)(0x905b58u)));
    /* 598475 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t132);
    goto L_598479;
    L_59875d: COVX(0x59875d);
    /* 59875d fst dword ptr [0x25effd0] */
    stf(g + (uint32_t)(0x25effd0u), (float)x[0]);
    /* 598763 mov byte ptr [0x25effcc], 0x1 */
    g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
    /* 59876a fst dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)x[0]);
    /* 598770 fst dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)x[0]);
    /* 598776 fstp dword ptr [0x25effdc] */
    stf(g + (uint32_t)(0x25effdcu), (float)x[0]);
    /* 59877c call 0x42a870 */
    CALL(sub_42a870, 0x42a870u, 0x598781u, 0, 0);
    goto L_598781;
    L_5984ae: COVX(0x5984ae);
    /* 5984ae fstp st(0) */
    /* 5984b0 push 0x22 */
    const uint32_t t133 = 0x22u;
    esp -= 4; wr32(g + esp, t133);
    /* 5984b2 fld dword ptr [esp + 0x18] */
    const double t134 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 5984b6 push ecx */
    const uint32_t t135 = ecx;
    esp -= 4; wr32(g + esp, t135);
    /* 5984b7 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t134);
    /* 5984bb lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 5984bf fld dword ptr [esp + 0x18] */
    const double t136 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 5984c3 mov eax, 0x1e */
    eax = 0x1eu;
    /* 5984c8 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t136);
    /* 5984cc fld dword ptr [0x130c9c4] */
    const double t137 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 5984d2 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t137);
    /* 5984d5 push ecx */
    const uint32_t t138 = ecx;
    esp -= 4; wr32(g + esp, t138);
    /* 5984d6 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x5984dbu, 0, 0);
    /* 5984db fld1  */
    /* 5984dd movzx ecx, byte ptr [0x1db10a2] */
    ecx = (uint32_t)g[(uint32_t)(0x1db10a2u)];
    /* 5984e4 fstp dword ptr [0x25effd0] */
    stf(g + (uint32_t)(0x25effd0u), (float)1.0);
    /* 5984ea movzx ax, byte ptr [0x1db10a1] */
    eax = (eax & 0xFFFF0000u) | (((uint32_t)g[(uint32_t)(0x1db10a1u)]) & 0xFFFFu);
    /* 5984f2 fld dword ptr [0x8af048] */
    const double t139 = (double)ldf(g + (uint32_t)(0x8af048u));
    /* 5984f8 imul ecx, ecx, 0x64 */
    const uint32_t t140 = (uint32_t)(ecx * 0x64u);
    ecx = t140;
    /* 5984fb fst dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)t139);
    /* 598501 fst dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)t139);
    /* 598507 fstp dword ptr [0x25effdc] */
    stf(g + (uint32_t)(0x25effdcu), (float)t139);
    /* 59850d fld dword ptr [esp + 0x20] */
    const double t141 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 598511 fadd qword ptr [0x906ca8] */
    const double t142 = R(t141 + ldd(g + (uint32_t)(0x906ca8u)));
    /* 598517 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t142);
    /* 59851b fld dword ptr [esp + 0x1c] */
    const double t143 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 59851f fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t143);
    /* 598523 fld dword ptr [0x130c9c4] */
    const double t144 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 598529 movzx dx, byte ptr [0x1db10a0] */
    edx = (edx & 0xFFFF0000u) | (((uint32_t)g[(uint32_t)(0x1db10a0u)]) & 0xFFFFu);
    /* 598531 movzx ebx, ax */
    ebx = (eax & 0xFFFFu);
    /* 598534 movzx esi, dx */
    esi = (edx & 0xFFFFu);
    /* 598537 mov eax, 0x88888889 */
    eax = 0x88888889u;
    /* 59853c imul ecx */
    const int64_t t145 = (int64_t)(int32_t)eax * (int32_t)ecx;
    eax = (uint32_t)t145; edx = (uint32_t)((uint64_t)t145 >> 32);
    /* 59853e add edx, ecx */
    const uint32_t t146 = (uint32_t)(edx + ecx);
    edx = t146;
    /* 598540 sar edx, 0x5 */
    const uint32_t t147 = (uint32_t)((int32_t)edx >> 5);
    edx = t147;
    /* 598543 mov ecx, edx */
    ecx = edx;
    /* 598545 add esp, 0xc */
    const uint32_t t148 = (uint32_t)(esp + 0xcu);
    esp = t148;
    /* 598548 shr ecx, 0x1f */
    const uint32_t t149 = (uint32_t)(ecx >> 31);
    ecx = t149;
    /* 59854b add ecx, edx */
    const uint32_t t150 = (uint32_t)(ecx + edx);
    ecx = t150;
    /* 59854d push 0x22 */
    const uint32_t t151 = 0x22u;
    esp -= 4; wr32(g + esp, t151);
    /* 59854f push ecx */
    const uint32_t t152 = ecx;
    esp -= 4; wr32(g + esp, t152);
    /* 598550 lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 598554 mov eax, 0x29 */
    eax = 0x29u;
    /* 598559 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t144);
    /* 59855c push edx */
    const uint32_t t153 = edx;
    esp -= 4; wr32(g + esp, t153);
    /* 59855d movzx ebp, cx */
    ebp = (ecx & 0xFFFFu);
    /* 598560 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x598565u, 0, 0);
    /* 598565 add esp, 0xc */
    const uint32_t t154 = (uint32_t)(esp + 0xcu);
    esp = t154;
    /* 598568 fld dword ptr [esp + 0x14] */
    const double t155 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 59856c push 0x22 */
    const uint32_t t156 = 0x22u;
    esp -= 4; wr32(g + esp, t156);
    /* 59856e fadd qword ptr [0x906ff0] */
    const double t157 = R(t155 + ldd(g + (uint32_t)(0x906ff0u)));
    /* 598574 push ecx */
    const uint32_t t158 = ecx;
    esp -= 4; wr32(g + esp, t158);
    /* 598575 lea eax, [esp + 0x20] */
    eax = (uint32_t)(esp + 0x20u);
    /* 598579 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t157);
    /* 59857d fld dword ptr [esp + 0x18] */
    const double t159 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 598581 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t159);
    /* 598585 fld dword ptr [0x130c9c4] */
    const double t160 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 59858b fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t160);
    /* 59858e push eax */
    const uint32_t t161 = eax;
    esp -= 4; wr32(g + esp, t161);
    /* 59858f mov eax, 0x29 */
    eax = 0x29u;
    /* 598594 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x598599u, 0, 0);
    /* 598599 fld dword ptr [esp + 0x20] */
    const double t162 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 59859d fadd qword ptr [0x906fe8] */
    const double t163 = R(t162 + ldd(g + (uint32_t)(0x906fe8u)));
    /* 5985a3 movzx edi, si */
    edi = (esi & 0xFFFFu);
    /* 5985a6 mov eax, 0x66666667 */
    eax = 0x66666667u;
    /* 5985ab imul edi */
    const int64_t t164 = (int64_t)(int32_t)eax * (int32_t)edi;
    eax = (uint32_t)t164; edx = (uint32_t)((uint64_t)t164 >> 32);
    /* 5985ad fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t163);
    /* 5985b1 fld dword ptr [esp + 0x1c] */
    const double t165 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 5985b5 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t165);
    /* 5985b9 fld dword ptr [0x130c9c4] */
    const double t166 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 5985bf sar edx, 0x2 */
    const uint32_t t167 = (uint32_t)((int32_t)edx >> 2);
    edx = t167;
    /* 5985c2 mov esi, edx */
    esi = edx;
    /* 5985c4 add esp, 0xc */
    const uint32_t t168 = (uint32_t)(esp + 0xcu);
    esp = t168;
    /* 5985c7 shr esi, 0x1f */
    const uint32_t t169 = (uint32_t)(esi >> 31);
    esi = t169;
    /* 5985ca add esi, edx */
    const uint32_t t170 = (uint32_t)(esi + edx);
    esi = t170;
    /* 5985cc lea eax, [esi + 0x13] */
    eax = (uint32_t)(esi + 0x13u);
    /* 5985cf lea ecx, [eax + 4*eax] */
    ecx = (uint32_t)(eax + 4*eax);
    /* 5985d2 movsx edx, word ptr [4*ecx + 0x8a5ce2] */
    edx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*ecx + 0x8a5ce2u));
    /* 5985da push edx */
    const uint32_t t171 = edx;
    esp -= 4; wr32(g + esp, t171);
    /* 5985db push ecx */
    const uint32_t t172 = ecx;
    esp -= 4; wr32(g + esp, t172);
    /* 5985dc fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t166);
    /* 5985df lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 5985e3 push ecx */
    const uint32_t t173 = ecx;
    esp -= 4; wr32(g + esp, t173);
    /* 5985e4 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x5985e9u, 0, 0);
    /* 5985e9 fld dword ptr [esp + 0x24] */
    const double t174 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 5985ed fadd qword ptr [0x904e80] */
    const double t175 = R(t174 + ldd(g + (uint32_t)(0x904e80u)));
    /* 5985f3 lea edx, [esi + 4*esi] */
    edx = (uint32_t)(esi + 4*esi);
    /* 5985f6 add edx, edx */
    const uint32_t t176 = (uint32_t)(edx + edx);
    edx = t176;
    /* 5985f8 sub edi, edx */
    const uint32_t t177 = (uint32_t)(edi - edx);
    const uint32_t t178 = edi;
    edi = t177;
    /* 5985fa add edi, 0x13 */
    const uint32_t t179 = (uint32_t)(edi + 0x13u);
    edi = t179;
    /* 5985fd fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t175);
    /* 598601 fld dword ptr [esp + 0x1c] */
    const double t180 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 598605 mov eax, edi */
    eax = edi;
    /* 598607 lea ecx, [eax + 4*eax] */
    ecx = (uint32_t)(eax + 4*eax);
    /* 59860a fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t180);
    /* 59860e movsx edx, word ptr [4*ecx + 0x8a5ce2] */
    edx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*ecx + 0x8a5ce2u));
    /* 598616 fld dword ptr [0x130c9c4] */
    const double t181 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 59861c add esp, 0xc */
    const uint32_t t182 = (uint32_t)(esp + 0xcu);
    esp = t182;
    /* 59861f push edx */
    const uint32_t t183 = edx;
    esp -= 4; wr32(g + esp, t183);
    /* 598620 push ecx */
    const uint32_t t184 = ecx;
    esp -= 4; wr32(g + esp, t184);
    /* 598621 lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 598625 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t181);
    /* 598628 push ecx */
    const uint32_t t185 = ecx;
    esp -= 4; wr32(g + esp, t185);
    /* 598629 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x59862eu, 0, 0);
    /* 59862e fld dword ptr [esp + 0x20] */
    const double t186 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 598632 movzx edi, bx */
    edi = (ebx & 0xFFFFu);
    /* 598635 fadd qword ptr [0x906fe0] */
    const double t187 = R(t186 + ldd(g + (uint32_t)(0x906fe0u)));
    /* 59863b mov eax, 0x66666667 */
    eax = 0x66666667u;
    /* 598640 imul edi */
    const int64_t t188 = (int64_t)(int32_t)eax * (int32_t)edi;
    eax = (uint32_t)t188; edx = (uint32_t)((uint64_t)t188 >> 32);
    /* 598642 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t187);
    /* 598646 fld dword ptr [esp + 0x1c] */
    const double t189 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 59864a fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t189);
    /* 59864e fld dword ptr [0x130c9c4] */
    const double t190 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 598654 sar edx, 0x2 */
    const uint32_t t191 = (uint32_t)((int32_t)edx >> 2);
    edx = t191;
    /* 598657 mov esi, edx */
    esi = edx;
    /* 598659 shr esi, 0x1f */
    const uint32_t t192 = (uint32_t)(esi >> 31);
    esi = t192;
    /* 59865c add esi, edx */
    const uint32_t t193 = (uint32_t)(esi + edx);
    esi = t193;
    /* 59865e lea eax, [esi + 0x13] */
    eax = (uint32_t)(esi + 0x13u);
    /* 598661 lea edx, [eax + 4*eax] */
    edx = (uint32_t)(eax + 4*eax);
    /* 598664 movsx ecx, word ptr [4*edx + 0x8a5ce2] */
    ecx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*edx + 0x8a5ce2u));
    /* 59866c add esp, 0xc */
    const uint32_t t194 = (uint32_t)(esp + 0xcu);
    esp = t194;
    /* 59866f push ecx */
    const uint32_t t195 = ecx;
    esp -= 4; wr32(g + esp, t195);
    /* 598670 push ecx */
    const uint32_t t196 = ecx;
    esp -= 4; wr32(g + esp, t196);
    /* 598671 lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 598675 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t190);
    /* 598678 push edx */
    const uint32_t t197 = edx;
    esp -= 4; wr32(g + esp, t197);
    /* 598679 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x59867eu, 0, 0);
    /* 59867e fld dword ptr [esp + 0x24] */
    const double t198 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 598682 lea eax, [esi + 4*esi] */
    eax = (uint32_t)(esi + 4*esi);
    /* 598685 fadd qword ptr [0x904e80] */
    const double t199 = R(t198 + ldd(g + (uint32_t)(0x904e80u)));
    /* 59868b add eax, eax */
    const uint32_t t200 = (uint32_t)(eax + eax);
    eax = t200;
    /* 59868d sub edi, eax */
    const uint32_t t201 = (uint32_t)(edi - eax);
    const uint32_t t202 = edi;
    edi = t201;
    /* 59868f add edi, 0x13 */
    const uint32_t t203 = (uint32_t)(edi + 0x13u);
    edi = t203;
    /* 598692 mov eax, edi */
    eax = edi;
    /* 598694 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t199);
    /* 598698 fld dword ptr [esp + 0x1c] */
    const double t204 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 59869c lea ecx, [eax + 4*eax] */
    ecx = (uint32_t)(eax + 4*eax);
    /* 59869f movsx edx, word ptr [4*ecx + 0x8a5ce2] */
    edx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*ecx + 0x8a5ce2u));
    /* 5986a7 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t204);
    /* 5986ab fld dword ptr [0x130c9c4] */
    const double t205 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 5986b1 add esp, 0xc */
    const uint32_t t206 = (uint32_t)(esp + 0xcu);
    esp = t206;
    /* 5986b4 push edx */
    const uint32_t t207 = edx;
    esp -= 4; wr32(g + esp, t207);
    /* 5986b5 push ecx */
    const uint32_t t208 = ecx;
    esp -= 4; wr32(g + esp, t208);
    /* 5986b6 lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 5986ba fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t205);
    /* 5986bd push ecx */
    const uint32_t t209 = ecx;
    esp -= 4; wr32(g + esp, t209);
    /* 5986be call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x5986c3u, 0, 0);
    /* 5986c3 fld dword ptr [esp + 0x20] */
    const double t210 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 5986c7 movzx edi, bp */
    edi = (ebp & 0xFFFFu);
    /* 5986ca fadd qword ptr [0x9052f8] */
    const double t211 = R(t210 + ldd(g + (uint32_t)(0x9052f8u)));
    /* 5986d0 mov eax, 0x66666667 */
    eax = 0x66666667u;
    /* 5986d5 imul edi */
    const int64_t t212 = (int64_t)(int32_t)eax * (int32_t)edi;
    eax = (uint32_t)t212; edx = (uint32_t)((uint64_t)t212 >> 32);
    /* 5986d7 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t211);
    /* 5986db fld dword ptr [esp + 0x1c] */
    const double t213 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 5986df fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t213);
    /* 5986e3 sar edx, 0x2 */
    const uint32_t t214 = (uint32_t)((int32_t)edx >> 2);
    edx = t214;
    /* 5986e6 mov esi, edx */
    esi = edx;
    /* 5986e8 shr esi, 0x1f */
    const uint32_t t215 = (uint32_t)(esi >> 31);
    esi = t215;
    /* 5986eb add esp, 0xc */
    const uint32_t t216 = (uint32_t)(esp + 0xcu);
    esp = t216;
    /* 5986ee add esi, edx */
    const uint32_t t217 = (uint32_t)(esi + edx);
    esi = t217;
    /* 5986f0 lea eax, [esi + 0x13] */
    eax = (uint32_t)(esi + 0x13u);
    /* 5986f3 lea edx, [eax + 4*eax] */
    edx = (uint32_t)(eax + 4*eax);
    /* 5986f6 movsx ecx, word ptr [4*edx + 0x8a5ce2] */
    ecx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*edx + 0x8a5ce2u));
    /* 5986fe fld dword ptr [0x130c9c4] */
    const double t218 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 598704 push ecx */
    const uint32_t t219 = ecx;
    esp -= 4; wr32(g + esp, t219);
    /* 598705 push ecx */
    const uint32_t t220 = ecx;
    esp -= 4; wr32(g + esp, t220);
    /* 598706 lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 59870a fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t218);
    /* 59870d push edx */
    const uint32_t t221 = edx;
    esp -= 4; wr32(g + esp, t221);
    /* 59870e call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x598713u, 0, 0);
    /* 598713 fld dword ptr [esp + 0x24] */
    const double t222 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 598717 lea eax, [esi + 4*esi] */
    eax = (uint32_t)(esi + 4*esi);
    /* 59871a fadd qword ptr [0x904e80] */
    const double t223 = R(t222 + ldd(g + (uint32_t)(0x904e80u)));
    /* 598720 add eax, eax */
    const uint32_t t224 = (uint32_t)(eax + eax);
    eax = t224;
    /* 598722 sub edi, eax */
    const uint32_t t225 = (uint32_t)(edi - eax);
    const uint32_t t226 = edi;
    edi = t225;
    /* 598724 add edi, 0x13 */
    const uint32_t t227 = (uint32_t)(edi + 0x13u);
    edi = t227;
    /* 598727 mov eax, edi */
    eax = edi;
    /* 598729 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t223);
    /* 59872d fld dword ptr [esp + 0x1c] */
    const double t228 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 598731 lea ecx, [eax + 4*eax] */
    ecx = (uint32_t)(eax + 4*eax);
    /* 598734 movsx edx, word ptr [4*ecx + 0x8a5ce2] */
    edx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(4*ecx + 0x8a5ce2u));
    /* 59873c fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t228);
    /* 598740 fld dword ptr [0x130c9c4] */
    const double t229 = (double)ldf(g + (uint32_t)(0x130c9c4u));
    /* 598746 add esp, 0xc */
    const uint32_t t230 = (uint32_t)(esp + 0xcu);
    esp = t230;
    /* 598749 push edx */
    const uint32_t t231 = edx;
    esp -= 4; wr32(g + esp, t231);
    /* 59874a push ecx */
    const uint32_t t232 = ecx;
    esp -= 4; wr32(g + esp, t232);
    /* 59874b lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 59874f fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t229);
    /* 598752 push ecx */
    const uint32_t t233 = ecx;
    esp -= 4; wr32(g + esp, t233);
    /* 598753 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x598758u, 0, 0);
    /* 598758 fld1  */
    /* 59875a add esp, 0xc */
    const uint32_t t234 = (uint32_t)(esp + 0xcu);
    esp = t234;
    { const double n0_ = 1.0; x[0] = n0_; }
    fl_z = t234 == 0; fl_s = ((int32_t)t234 < 0);
    goto L_59875d;

out:
    X86C_EPILOGUE
}
void *sub_5980e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5980E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_5980e0(s, g, SELF, 1); else body_5980e0(s, g, SELF, 0);
    return memory;
}

static inline __attribute__((always_inline)) void body_597570(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_597570: COVX(0x597570);
    /* 597570 push ebp */
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    /* 597571 mov ebp, esp */
    ebp = esp;
    /* 597573 and esp, -0x8 */
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    /* 597576 sub esp, 0x3c */
    const uint32_t t2 = (uint32_t)(esp - 0x3cu);
    const uint32_t t3 = esp;
    esp = t2;
    /* 597579 mov eax, dword ptr [0x917300] */
    eax = rd32(g + (uint32_t)(0x917300u));
    /* 59757e xor eax, esp */
    const uint32_t t4 = (uint32_t)(eax ^ esp);
    eax = t4;
    /* 597580 mov dword ptr [esp + 0x38], eax */
    wr32(g + (uint32_t)(esp + 0x38u), eax);
    /* 597584 mov eax, dword ptr [ebp + 0x8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 597587 mov eax, dword ptr [eax + 0x34] */
    eax = rd32(g + (uint32_t)(eax + 0x34u));
    /* 59758a movzx eax, byte ptr [eax + 0x3] */
    eax = (uint32_t)g[(uint32_t)(eax + 0x3u)];
    /* 59758e mov edx, dword ptr [0x1a5af18] */
    edx = rd32(g + (uint32_t)(0x1a5af18u));
    /* 597594 lea ecx, [eax + 4*eax] */
    ecx = (uint32_t)(eax + 4*eax);
    /* 597597 mov eax, dword ptr [4*ecx + 0x1dcfaf0] */
    eax = rd32(g + (uint32_t)(4*ecx + 0x1dcfaf0u));
    /* 59759e mov ecx, dword ptr [edx + 0x40] */
    ecx = rd32(g + (uint32_t)(edx + 0x40u));
    /* 5975a1 cmp dword ptr [ecx], 0x3 */
    const uint32_t t5 = rd32(g + (uint32_t)(ecx));
    const uint32_t t6 = 0x3u;
    /* 5975a4 push ebx */
    const uint32_t t7 = ebx;
    esp -= 4; wr32(g + esp, t7);
    /* 5975a5 push esi */
    const uint32_t t8 = esi;
    esp -= 4; wr32(g + esp, t8);
    /* 5975a6 push edi */
    const uint32_t t9 = edi;
    esp -= 4; wr32(g + esp, t9);
    /* 5975a7 mov dword ptr [esp + 0x38], eax */
    wr32(g + (uint32_t)(esp + 0x38u), eax);
    /* 5975ab jne 0x597a47 */
    if (t5 != t6) {
    fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
    goto L_597a47;
    }
    fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
    goto L_5975b1;
    L_597a47: COVX(0x597a47);
    /* 597a47 mov ecx, dword ptr [esp + 0x44] */
    ecx = rd32(g + (uint32_t)(esp + 0x44u));
    /* 597a4b pop edi */
    const uint32_t t10 = rd32(g + esp);
    esp += 4;
    edi = t10;
    /* 597a4c pop esi */
    const uint32_t t11 = rd32(g + esp);
    esp += 4;
    esi = t11;
    /* 597a4d pop ebx */
    const uint32_t t12 = rd32(g + esp);
    esp += 4;
    ebx = t12;
    /* 597a4e xor ecx, esp */
    const uint32_t t13 = (uint32_t)(ecx ^ esp);
    ecx = t13;
    /* 597a50 call 0x7a597f */
    CALL(sub_7a597f, 0x7a597fu, 0x597a55u, 0, 0);
    /* 597a55 mov esp, ebp */
    esp = ebp;
    /* 597a57 pop ebp */
    const uint32_t t14 = rd32(g + esp);
    esp += 4;
    ebp = t14;
    /* 597a58 ret  */
    esp += 4;
    goto out;
    L_5975b1: COVX(0x5975b1);
    /* 5975b1 test eax, eax */
    const uint32_t t15 = (eax & eax);
    /* 5975b3 je 0x597a47 */
    if (t15 == 0) {
    fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
    goto L_597a47;
    }
    fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
    goto L_5975b9;
    L_5975b9: COVX(0x5975b9);
    /* 5975b9 mov ebx, dword ptr [eax + 0x34] */
    ebx = rd32(g + (uint32_t)(eax + 0x34u));
    /* 5975bc fld dword ptr [0x8af004] */
    const double t16 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 5975c2 mov eax, dword ptr [ebx + 0x88] */
    eax = rd32(g + (uint32_t)(ebx + 0x88u));
    /* 5975c8 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t16);
    /* 5975cc lea ecx, [eax + 4*eax] */
    ecx = (uint32_t)(eax + 4*eax);
    /* 5975cf shl ecx, 0x5 */
    const uint32_t t17 = (uint32_t)(ecx << 5);
    ecx = t17;
    /* 5975d2 mov eax, 0x68db8bad */
    eax = 0x68db8badu;
    /* 5975d7 imul ecx */
    const int64_t t18 = (int64_t)(int32_t)eax * (int32_t)ecx;
    eax = (uint32_t)t18; edx = (uint32_t)((uint64_t)t18 >> 32);
    /* 5975d9 sar edx, 0xd */
    const uint32_t t19 = (uint32_t)((int32_t)edx >> 13);
    edx = t19;
    /* 5975dc mov esi, edx */
    esi = edx;
    /* 5975de shr esi, 0x1f */
    const uint32_t t20 = (uint32_t)(esi >> 31);
    esi = t20;
    /* 5975e1 add esi, edx */
    const uint32_t t21 = (uint32_t)(esi + edx);
    esi = t21;
    /* 5975e3 mov eax, 0xcccccccd */
    eax = 0xcccccccdu;
    /* 5975e8 mul esi */
    const uint64_t t22 = (uint64_t)eax * esi;
    eax = (uint32_t)t22; edx = (uint32_t)((uint64_t)t22 >> 32);
    /* 5975ea mov edi, edx */
    edi = edx;
    /* 5975ec shr edi, 0x7 */
    const uint32_t t23 = (uint32_t)(edi >> 7);
    edi = t23;
    /* 5975ef lea edx, [edi + 4*edi] */
    edx = (uint32_t)(edi + 4*edi);
    /* 5975f2 shl edx, 0x5 */
    const uint32_t t24 = (uint32_t)(edx << 5);
    edx = t24;
    /* 5975f5 mov eax, esi */
    eax = esi;
    /* 5975f7 sub eax, edx */
    const uint32_t t25 = (uint32_t)(eax - edx);
    const uint32_t t26 = eax;
    eax = t25;
    /* 5975f9 mov dword ptr [esp + 0x10], eax */
    wr32(g + (uint32_t)(esp + 0x10u), eax);
    /* 5975fd mov eax, dword ptr [ebx + 0x8c] */
    eax = rd32(g + (uint32_t)(ebx + 0x8cu));
    /* 597603 lea ecx, [eax + 4*eax] */
    ecx = (uint32_t)(eax + 4*eax);
    /* 597606 shl ecx, 0x5 */
    const uint32_t t27 = (uint32_t)(ecx << 5);
    ecx = t27;
    /* 597609 mov eax, 0x68db8bad */
    eax = 0x68db8badu;
    /* 59760e imul ecx */
    const int64_t t28 = (int64_t)(int32_t)eax * (int32_t)ecx;
    eax = (uint32_t)t28; edx = (uint32_t)((uint64_t)t28 >> 32);
    /* 597610 sar edx, 0xd */
    const uint32_t t29 = (uint32_t)((int32_t)edx >> 13);
    edx = t29;
    /* 597613 mov eax, edx */
    eax = edx;
    /* 597615 shr eax, 0x1f */
    const uint32_t t30 = (uint32_t)(eax >> 31);
    eax = t30;
    /* 597618 add eax, edx */
    const uint32_t t31 = (uint32_t)(eax + edx);
    eax = t31;
    /* 59761a cdq  */
    edx = (uint32_t)((int32_t)eax >> 31);
    /* 59761b mov ecx, 0xa0 */
    ecx = 0xa0u;
    /* 597620 idiv ecx */
    const uint32_t t32 = ecx;
    const uint64_t t33 = ((uint64_t)edx << 32) | eax;
    if ((int32_t)t32 == 0 || ((int32_t)t32 == -1 && t33 == 0x8000000000000000ull) || (int64_t)t33 / (int32_t)t32 != (int32_t)((int64_t)t33 / (int32_t)t32)) { X86C_DIVERR(0x597622u); }
    eax = (uint32_t)(int32_t)((int64_t)t33 / (int32_t)t32); edx = (uint32_t)(int32_t)((int64_t)t33 % (int32_t)t32);
    /* 597622 mov dword ptr [esp + 0x2c], 0x0 */
    wr32(g + (uint32_t)(esp + 0x2cu), 0x0u);
    /* 59762a mov byte ptr [0x25effcc], 0x0 */
    g[(uint32_t)(0x25effccu)] = (u8)(0x0u);
    /* 597631 mov dword ptr [esp + 0x14], edx */
    wr32(g + (uint32_t)(esp + 0x14u), edx);
    /* 597635 call 0x42a870 */
    CALL(sub_42a870, 0x42a870u, 0x59763au, 0, 0);
    /* 59763a fld1  */
    /* 59763c mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 597641 mov edx, dword ptr [eax + 0xc] */
    edx = rd32(g + (uint32_t)(eax + 0xcu));
    /* 597644 and edx, 0x3ffffff */
    const uint32_t t34 = (uint32_t)(edx & 0x3ffffffu);
    edx = t34;
    /* 59764a or edx, 0x94000000 */
    const uint32_t t35 = (uint32_t)(edx | 0x94000000u);
    edx = t35;
    /* 597650 mov dword ptr [eax + 0xc], edx */
    wr32(g + (uint32_t)(eax + 0xcu), edx);
    /* 597653 fst dword ptr [0x25effd0] */
    stf(g + (uint32_t)(0x25effd0u), (float)1.0);
    /* 597659 fst dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)1.0);
    /* 59765f mov al, -0x1 */
    eax = (eax & ~(0xFFu << 0)) | (((0xffffffffu) & 0xFFu) << 0);
    /* 597661 fst dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)1.0);
    /* 597667 mov dword ptr [esp + 0x30], 0x1361d00 */
    wr32(g + (uint32_t)(esp + 0x30u), 0x1361d00u);
    /* 59766f fstp dword ptr [0x25effdc] */
    stf(g + (uint32_t)(0x25effdcu), (float)1.0);
    /* 597675 mov ebx, dword ptr [ebx + 0x5c] */
    ebx = rd32(g + (uint32_t)(ebx + 0x5cu));
    /* 597678 cmp byte ptr [ebx + 0x12], 0x0 */
    const uint32_t t36 = (uint32_t)g[(uint32_t)(ebx + 0x12u)];
    const uint32_t t37 = 0x0u;
    /* 59767c fld dword ptr [0x109e1a4] */
    const double t38 = (double)ldf(g + (uint32_t)(0x109e1a4u));
    /* 597682 lea ecx, [ebx + 0x12] */
    ecx = (uint32_t)(ebx + 0x12u);
    /* 597685 mov dword ptr [esp + 0x34], 0x8a5cd0 */
    wr32(g + (uint32_t)(esp + 0x34u), 0x8a5cd0u);
    /* 59768d mov byte ptr [esp + 0xc], al */
    g[(uint32_t)(esp + 0xcu)] = (u8)(((eax >> 0) & 0xFFu));
    /* 597691 mov byte ptr [esp + 0xd], al */
    g[(uint32_t)(esp + 0xdu)] = (u8)(((eax >> 0) & 0xFFu));
    /* 597695 mov byte ptr [esp + 0xe], 0x0 */
    g[(uint32_t)(esp + 0xeu)] = (u8)(0x0u);
    /* 59769a mov byte ptr [esp + 0xf], al */
    g[(uint32_t)(esp + 0xfu)] = (u8)(((eax >> 0) & 0xFFu));
    /* 59769e jne 0x5976ee */
    if ((uint8_t)t36 != (uint8_t)t37) {
    { const double n0_ = t38; x[0] = n0_; }
    fl_z = (uint8_t)t36 == (uint8_t)t37; fl_s = ((int8_t)(uint8_t)(t36 - t37) < 0);
    goto L_5976ee;
    }
    { const double n0_ = t38; x[0] = n0_; }
    fl_z = (uint8_t)t36 == (uint8_t)t37; fl_s = ((int8_t)(uint8_t)(t36 - t37) < 0);
    goto L_5976a0;
    L_5976ee: COVX(0x5976ee);
    /* 5976ee mov edx, dword ptr [esp + 0xc] */
    edx = rd32(g + (uint32_t)(esp + 0xcu));
    /* 5976f2 push edx */
    const uint32_t t39 = edx;
    esp -= 4; wr32(g + esp, t39);
    /* 5976f3 push -0x1 */
    const uint32_t t40 = 0xffffffffu;
    esp -= 4; wr32(g + esp, t40);
    /* 5976f5 sub esp, 0x10 */
    const uint32_t t41 = (uint32_t)(esp - 0x10u);
    const uint32_t t42 = esp;
    esp = t41;
    /* 5976f8 fst dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 5976fc fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)x[0]);
    /* 597700 fld dword ptr [0x907020] */
    const double t43 = (double)ldf(g + (uint32_t)(0x907020u));
    /* 597706 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t43);
    /* 59770a fld dword ptr [0x90701c] */
    const double t44 = (double)ldf(g + (uint32_t)(0x90701cu));
    /* 597710 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t44);
    /* 597713 call 0x536ba0 */
    CALL(sub_536ba0, 0x536ba0u, 0x597718u, 0, 0);
    /* 597718 add esp, 0x18 */
    const uint32_t t45 = (uint32_t)(esp + 0x18u);
    esp = t45;
    fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
    goto L_59771b;
    L_5976a0: COVX(0x5976a0);
    /* 5976a0 mov al, 0x1f */
    eax = (eax & ~(0xFFu << 0)) | (((0x1fu) & 0xFFu) << 0);
    /* 5976a2 mov byte ptr [esp + 0x3c], al */
    g[(uint32_t)(esp + 0x3cu)] = (u8)(((eax >> 0) & 0xFFu));
    /* 5976a6 mov byte ptr [esp + 0x3d], al */
    g[(uint32_t)(esp + 0x3du)] = (u8)(((eax >> 0) & 0xFFu));
    /* 5976aa mov byte ptr [esp + 0x3e], al */
    g[(uint32_t)(esp + 0x3eu)] = (u8)(((eax >> 0) & 0xFFu));
    /* 5976ae mov byte ptr [esp + 0x3f], al */
    g[(uint32_t)(esp + 0x3fu)] = (u8)(((eax >> 0) & 0xFFu));
    /* 5976b2 mov eax, dword ptr [esp + 0xc] */
    eax = rd32(g + (uint32_t)(esp + 0xcu));
    /* 5976b6 push 0x0 */
    const uint32_t t46 = 0x0u;
    esp -= 4; wr32(g + esp, t46);
    /* 5976b8 push eax */
    const uint32_t t47 = eax;
    esp -= 4; wr32(g + esp, t47);
    /* 5976b9 sub esp, 0x10 */
    const uint32_t t48 = (uint32_t)(esp - 0x10u);
    const uint32_t t49 = esp;
    esp = t48;
    /* 5976bc fst dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 5976c0 lea ecx, [esp + 0x54] */
    ecx = (uint32_t)(esp + 0x54u);
    /* 5976c4 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)x[0]);
    /* 5976c8 mov byte ptr [esp + 0x58], 0x0 */
    g[(uint32_t)(esp + 0x58u)] = (u8)(0x0u);
    /* 5976cd fld dword ptr [0x907020] */
    const double t50 = (double)ldf(g + (uint32_t)(0x907020u));
    /* 5976d3 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t50);
    /* 5976d7 fld dword ptr [0x90701c] */
    const double t51 = (double)ldf(g + (uint32_t)(0x90701cu));
    /* 5976dd fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t51);
    /* 5976e0 push ecx */
    const uint32_t t52 = ecx;
    esp -= 4; wr32(g + esp, t52);
    /* 5976e1 or ecx, -0x1 */
    const uint32_t t53 = (uint32_t)(ecx | 0xffffffffu);
    ecx = t53;
    /* 5976e4 call 0x536be0 */
    CALL(sub_536be0, 0x536be0u, 0x5976e9u, 0, 0);
    /* 5976e9 add esp, 0x1c */
    const uint32_t t54 = (uint32_t)(esp + 0x1cu);
    esp = t54;
    /* 5976ec jmp 0x59771b */
    fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
    goto L_59771b;
    L_59771b: COVX(0x59771b);
    /* 59771b fld dword ptr [0x907018] */
    const double t55 = (double)ldf(g + (uint32_t)(0x907018u));
    /* 597721 push 0x22 */
    const uint32_t t56 = 0x22u;
    esp -= 4; wr32(g + esp, t56);
    /* 597723 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t55);
    /* 597727 push ecx */
    const uint32_t t57 = ecx;
    esp -= 4; wr32(g + esp, t57);
    /* 597728 fld dword ptr [0x8ae594] */
    const double t58 = (double)ldf(g + (uint32_t)(0x8ae594u));
    /* 59772e lea eax, [esp + 0x20] */
    eax = (uint32_t)(esp + 0x20u);
    /* 597732 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t58);
    /* 597736 fld dword ptr [0x1283ddc] */
    const double t59 = (double)ldf(g + (uint32_t)(0x1283ddcu));
    /* 59773c fst dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t59);
    /* 597740 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t59);
    /* 597744 fld dword ptr [0x109dff4] */
    const double t60 = (double)ldf(g + (uint32_t)(0x109dff4u));
    /* 59774a fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t60);
    /* 59774d push eax */
    const uint32_t t61 = eax;
    esp -= 4; wr32(g + esp, t61);
    /* 59774e mov eax, 0x11 */
    eax = 0x11u;
    /* 597753 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x597758u, 0, 0);
    /* 597758 fld dword ptr [0x907018] */
    const double t62 = (double)ldf(g + (uint32_t)(0x907018u));
    /* 59775e fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t62);
    /* 597762 add esp, 0xc */
    const uint32_t t63 = (uint32_t)(esp + 0xcu);
    esp = t63;
    /* 597765 sub edi, 0x0 */
    const uint32_t t64 = (uint32_t)(edi - 0x0u);
    const uint32_t t65 = edi;
    edi = t64;
    /* 597768 fld dword ptr [0xc71f44] */
    const double t66 = (double)ldf(g + (uint32_t)(0xc71f44u));
    /* 59776e fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t66);
    /* 597772 fld1  */
    /* 597774 fst dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)1.0);
    /* 597778 fst dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)1.0);
    /* 59777c je 0x59784f */
    if (t64 == 0) {
    { const double n0_ = 1.0; x[0] = n0_; }
    fl_z = t64 == 0; fl_s = ((int32_t)t64 < 0);
    goto L_59784f;
    }
    { const double n0_ = 1.0; x[0] = n0_; }
    fl_z = t64 == 0; fl_s = ((int32_t)t64 < 0);
    goto L_597782;
    L_59784f: COVX(0x59784f);
    /* 59784f mov eax, dword ptr [esp + 0x10] */
    eax = rd32(g + (uint32_t)(esp + 0x10u));
    /* 597853 fstp st(0) */
    /* 597855 fld dword ptr [0x906ffc] */
    const double t67 = (double)ldf(g + (uint32_t)(0x906ffcu));
    /* 59785b push ecx */
    const uint32_t t68 = ecx;
    esp -= 4; wr32(g + esp, t68);
    /* 59785c fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t67);
    /* 59785f push 0x81 */
    const uint32_t t69 = 0x81u;
    esp -= 4; wr32(g + esp, t69);
    /* 597864 fild dword ptr [esp + 0x18] */
    const double t70 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x18u));
    /* 597868 test eax, eax */
    const uint32_t t71 = (eax & eax);
    /* 59786a jge 0x597872 */
    if (!((int32_t)t71 < 0)) {
    { const double n0_ = t70; x[0] = n0_; }
    fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
    goto L_597872;
    }
    { const double n0_ = t70; x[0] = n0_; }
    fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
    goto L_59786c;
    L_597782: COVX(0x597782);
    /* 597782 sub edi, 0x1 */
    const uint32_t t72 = (uint32_t)(edi - 0x1u);
    const uint32_t t73 = edi;
    edi = t72;
    /* 597785 je 0x5977f1 */
    if (t72 == 0) {
    fl_z = t72 == 0; fl_s = ((int32_t)t72 < 0);
    goto L_5977f1;
    }
    fl_z = t72 == 0; fl_s = ((int32_t)t72 < 0);
    goto L_597787;
    L_597872: COVX(0x597872);
    /* 597872 fadd qword ptr [0x907010] */
    const double t74 = R(x[0] + ldd(g + (uint32_t)(0x907010u)));
    /* 597878 call 0x8287c0 */
    { const double n0_ = t74; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x59787du, 1, 0);
    /* 59787d push eax */
    const uint32_t t75 = eax;
    esp -= 4; wr32(g + esp, t75);
    /* 59787e mov eax, 0xffff9f00 */
    eax = 0xffff9f00u;
    goto L_597883;
    L_59786c: COVX(0x59786c);
    /* 59786c fadd dword ptr [0x904df8] */
    const double t76 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t76; x[0] = n0_; }
    goto L_597872;
    L_5977f1: COVX(0x5977f1);
    /* 5977f1 push ecx */
    const uint32_t t77 = ecx;
    esp -= 4; wr32(g + esp, t77);
    /* 5977f2 fstp st(0) */
    /* 5977f4 fld dword ptr [0x907000] */
    const double t78 = (double)ldf(g + (uint32_t)(0x907000u));
    /* 5977fa mov eax, 0xffff9f00 */
    eax = 0xffff9f00u;
    /* 5977ff fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t78);
    /* 597802 push 0x81 */
    const uint32_t t79 = 0x81u;
    esp -= 4; wr32(g + esp, t79);
    /* 597807 push 0x22d */
    const uint32_t t80 = 0x22du;
    esp -= 4; wr32(g + esp, t80);
    /* 59780c push 0x76 */
    const uint32_t t81 = 0x76u;
    esp -= 4; wr32(g + esp, t81);
    /* 59780e push 0x18d */
    const uint32_t t82 = 0x18du;
    esp -= 4; wr32(g + esp, t82);
    /* 597813 call 0x54aac0 */
    CALL(sub_54aac0, 0x54aac0u, 0x597818u, 0, 0);
    /* 597818 fld dword ptr [0x906ffc] */
    const double t83 = (double)ldf(g + (uint32_t)(0x906ffcu));
    /* 59781e mov edx, dword ptr [esp + 0x24] */
    edx = rd32(g + (uint32_t)(esp + 0x24u));
    /* 597822 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t83);
    /* 597826 fild dword ptr [esp + 0x24] */
    const double t84 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x24u));
    /* 59782a add esp, 0x10 */
    const uint32_t t85 = (uint32_t)(esp + 0x10u);
    esp = t85;
    /* 59782d push 0x81 */
    const uint32_t t86 = 0x81u;
    esp -= 4; wr32(g + esp, t86);
    /* 597832 test edx, edx */
    const uint32_t t87 = (edx & edx);
    /* 597834 jge 0x59783c */
    if (!((int32_t)t87 < 0)) {
    { const double n0_ = t84; x[0] = n0_; }
    fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
    goto L_59783c;
    }
    { const double n0_ = t84; x[0] = n0_; }
    fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
    goto L_597836;
    L_597787: COVX(0x597787);
    /* 597787 sub edi, 0x1 */
    const uint32_t t88 = (uint32_t)(edi - 0x1u);
    const uint32_t t89 = edi;
    edi = t88;
    /* 59778a jne 0x597894 */
    if (t88 != 0) {
    fl_z = t88 == 0; fl_s = ((int32_t)t88 < 0);
    goto L_597894;
    }
    fl_z = t88 == 0; fl_s = ((int32_t)t88 < 0);
    goto L_597790;
    L_597883: COVX(0x597883);
    /* 597883 push 0x76 */
    const uint32_t t90 = 0x76u;
    esp -= 4; wr32(g + esp, t90);
    /* 597885 push 0x18d */
    const uint32_t t91 = 0x18du;
    esp -= 4; wr32(g + esp, t91);
    /* 59788a call 0x54aac0 */
    CALL(sub_54aac0, 0x54aac0u, 0x59788fu, 0, 0);
    /* 59788f fld1  */
    /* 597891 add esp, 0x14 */
    const uint32_t t92 = (uint32_t)(esp + 0x14u);
    esp = t92;
    { const double n0_ = 1.0; x[0] = n0_; }
    fl_z = t92 == 0; fl_s = ((int32_t)t92 < 0);
    goto L_597894;
    L_59783c: COVX(0x59783c);
    /* 59783c fadd qword ptr [0x907010] */
    const double t93 = R(x[0] + ldd(g + (uint32_t)(0x907010u)));
    /* 597842 call 0x8287c0 */
    { const double n0_ = t93; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x597847u, 1, 0);
    /* 597847 push eax */
    const uint32_t t94 = eax;
    esp -= 4; wr32(g + esp, t94);
    /* 597848 mov eax, 0xffffff00 */
    eax = 0xffffff00u;
    /* 59784d jmp 0x597883 */
    goto L_597883;
    L_597836: COVX(0x597836);
    /* 597836 fadd dword ptr [0x904df8] */
    const double t95 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t95; x[0] = n0_; }
    goto L_59783c;
    L_597894: COVX(0x597894);
    /* 597894 mov eax, dword ptr [esp + 0x10] */
    eax = rd32(g + (uint32_t)(esp + 0x10u));
    /* 597898 cmp dword ptr [esp + 0x14], eax */
    const uint32_t t96 = rd32(g + (uint32_t)(esp + 0x14u));
    const uint32_t t97 = eax;
    /* 59789c jbe 0x5978a6 */
    if (t96 <= t97) {
    fl_z = (uint32_t)t96 == (uint32_t)t97; fl_s = ((int32_t)(uint32_t)(t96 - t97) < 0);
    goto L_5978a6;
    }
    fl_z = (uint32_t)t96 == (uint32_t)t97; fl_s = ((int32_t)(uint32_t)(t96 - t97) < 0);
    goto L_59789e;
    L_597790: COVX(0x597790);
    /* 597790 push ecx */
    const uint32_t t98 = ecx;
    esp -= 4; wr32(g + esp, t98);
    /* 597791 fstp st(0) */
    /* 597793 fld dword ptr [0x907000] */
    const double t99 = (double)ldf(g + (uint32_t)(0x907000u));
    /* 597799 mov eax, 0xffffff00 */
    eax = 0xffffff00u;
    /* 59779e fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t99);
    /* 5977a1 push 0x81 */
    const uint32_t t100 = 0x81u;
    esp -= 4; wr32(g + esp, t100);
    /* 5977a6 push 0x22d */
    const uint32_t t101 = 0x22du;
    esp -= 4; wr32(g + esp, t101);
    /* 5977ab push 0x76 */
    const uint32_t t102 = 0x76u;
    esp -= 4; wr32(g + esp, t102);
    /* 5977ad push 0x18d */
    const uint32_t t103 = 0x18du;
    esp -= 4; wr32(g + esp, t103);
    /* 5977b2 call 0x54aac0 */
    CALL(sub_54aac0, 0x54aac0u, 0x5977b7u, 0, 0);
    /* 5977b7 fld dword ptr [0x906ffc] */
    const double t104 = (double)ldf(g + (uint32_t)(0x906ffcu));
    /* 5977bd mov ecx, dword ptr [esp + 0x24] */
    ecx = rd32(g + (uint32_t)(esp + 0x24u));
    /* 5977c1 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t104);
    /* 5977c5 fild dword ptr [esp + 0x24] */
    const double t105 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x24u));
    /* 5977c9 add esp, 0x10 */
    const uint32_t t106 = (uint32_t)(esp + 0x10u);
    esp = t106;
    /* 5977cc push 0x81 */
    const uint32_t t107 = 0x81u;
    esp -= 4; wr32(g + esp, t107);
    /* 5977d1 test ecx, ecx */
    const uint32_t t108 = (ecx & ecx);
    /* 5977d3 jge 0x5977db */
    if (!((int32_t)t108 < 0)) {
    { const double n0_ = t105; x[0] = n0_; }
    fl_z = t108 == 0; fl_s = ((int32_t)t108 < 0);
    goto L_5977db;
    }
    { const double n0_ = t105; x[0] = n0_; }
    fl_z = t108 == 0; fl_s = ((int32_t)t108 < 0);
    goto L_5977d5;
    L_5978a6: COVX(0x5978a6);
    /* 5978a6 test esi, esi */
    const uint32_t t109 = (esi & esi);
    /* 5978a8 je 0x597908 */
    if (t109 == 0) {
    fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
    goto L_597908;
    }
    fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
    goto L_5978aa;
    L_59789e: COVX(0x59789e);
    /* 59789e mov dword ptr [esp + 0x14], 0x0 */
    wr32(g + (uint32_t)(esp + 0x14u), 0x0u);
    goto L_5978a6;
    L_5977db: COVX(0x5977db);
    /* 5977db fadd qword ptr [0x907010] */
    const double t110 = R(x[0] + ldd(g + (uint32_t)(0x907010u)));
    /* 5977e1 call 0x8287c0 */
    { const double n0_ = t110; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x5977e6u, 1, 0);
    /* 5977e6 push eax */
    const uint32_t t111 = eax;
    esp -= 4; wr32(g + esp, t111);
    /* 5977e7 mov eax, 0xff00ff00 */
    eax = 0xff00ff00u;
    /* 5977ec jmp 0x597883 */
    goto L_597883;
    L_5977d5: COVX(0x5977d5);
    /* 5977d5 fadd dword ptr [0x904df8] */
    const double t112 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t112; x[0] = n0_; }
    goto L_5977db;
    L_597908: COVX(0x597908);
    /* 597908 mov edx, dword ptr [esp + 0x38] */
    edx = rd32(g + (uint32_t)(esp + 0x38u));
    /* 59790c mov eax, dword ptr [edx + 0x34] */
    eax = rd32(g + (uint32_t)(edx + 0x34u));
    /* 59790f test dword ptr [eax + 0xa0], 0x100 */
    const uint32_t t113 = (rd32(g + (uint32_t)(eax + 0xa0u)) & 0x100u);
    /* 597919 fst dword ptr [0x25effd0] */
    stf(g + (uint32_t)(0x25effd0u), (float)x[0]);
    /* 59791f jne 0x59793b */
    if (t113 != 0) {
    fl_z = t113 == 0; fl_s = ((int32_t)t113 < 0);
    goto L_59793b;
    }
    fl_z = t113 == 0; fl_s = ((int32_t)t113 < 0);
    goto L_597921;
    L_5978aa: COVX(0x5978aa);
    /* 5978aa fstp st(0) */
    /* 5978ac push ecx */
    const uint32_t t114 = ecx;
    esp -= 4; wr32(g + esp, t114);
    /* 5978ad fld dword ptr [0x906ff8] */
    const double t115 = (double)ldf(g + (uint32_t)(0x906ff8u));
    /* 5978b3 mov dword ptr [esp + 0x14], eax */
    wr32(g + (uint32_t)(esp + 0x14u), eax);
    /* 5978b7 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t115);
    /* 5978ba push 0x81 */
    const uint32_t t116 = 0x81u;
    esp -= 4; wr32(g + esp, t116);
    /* 5978bf fild dword ptr [esp + 0x18] */
    const double t117 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x18u));
    /* 5978c3 test eax, eax */
    const uint32_t t118 = (eax & eax);
    /* 5978c5 jge 0x5978cd */
    if (!((int32_t)t118 < 0)) {
    { const double n0_ = t117; x[0] = n0_; }
    fl_z = t118 == 0; fl_s = ((int32_t)t118 < 0);
    goto L_5978cd;
    }
    { const double n0_ = t117; x[0] = n0_; }
    fl_z = t118 == 0; fl_s = ((int32_t)t118 < 0);
    goto L_5978c7;
    L_59793b: COVX(0x59793b);
    /* 59793b fst dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)x[0]);
    /* 597941 fstp dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)x[0]);
    /* 597947 fld dword ptr [0x8af004] */
    const double t119 = (double)ldf(g + (uint32_t)(0x8af004u));
    { const double n0_ = t119; x[0] = n0_; }
    goto L_59794d;
    L_597921: COVX(0x597921);
    /* 597921 fld dword ptr [0x145d4d0] */
    const double t120 = (double)ldf(g + (uint32_t)(0x145d4d0u));
    /* 597927 fstp dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)t120);
    /* 59792d fld dword ptr [0x8af048] */
    const double t121 = (double)ldf(g + (uint32_t)(0x8af048u));
    /* 597933 fstp dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)t121);
    /* 597939 jmp 0x59794d */
    goto L_59794d;
    L_5978cd: COVX(0x5978cd);
    /* 5978cd fld qword ptr [0x907010] */
    const double t122 = ldd(g + (uint32_t)(0x907010u));
    /* 5978d3 fadd st(1), st */
    const double t123 = R(x[0] + t122);
    /* 5978d5 fxch st(1) */
    /* 5978d7 call 0x8287c0 */
    { const double n0_ = t123; const double n1_ = t122; x[0] = n0_; x[1] = n1_; }
    CALL(sub_8287c0, 0x8287c0u, 0x5978dcu, 2, 1);
    /* 5978dc fild dword ptr [esp + 0x1c] */
    const double t124 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x1cu));
    /* 5978e0 mov ecx, dword ptr [esp + 0x1c] */
    ecx = rd32(g + (uint32_t)(esp + 0x1cu));
    /* 5978e4 push eax */
    const uint32_t t125 = eax;
    esp -= 4; wr32(g + esp, t125);
    /* 5978e5 push 0x76 */
    const uint32_t t126 = 0x76u;
    esp -= 4; wr32(g + esp, t126);
    /* 5978e7 test ecx, ecx */
    const uint32_t t127 = (ecx & ecx);
    /* 5978e9 jge 0x5978f1 */
    if (!((int32_t)t127 < 0)) {
    { const double n0_ = t124; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    fl_z = t127 == 0; fl_s = ((int32_t)t127 < 0);
    goto L_5978f1;
    }
    { const double n0_ = t124; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    fl_z = t127 == 0; fl_s = ((int32_t)t127 < 0);
    goto L_5978eb;
    L_5978c7: COVX(0x5978c7);
    /* 5978c7 fadd dword ptr [0x904df8] */
    const double t128 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t128; x[0] = n0_; }
    goto L_5978cd;
    L_59794d: COVX(0x59794d);
    /* 59794d fstp dword ptr [0x25effdc] */
    stf(g + (uint32_t)(0x25effdcu), (float)x[0]);
    /* 597953 push 0x22 */
    const uint32_t t129 = 0x22u;
    esp -= 4; wr32(g + esp, t129);
    /* 597955 fld dword ptr [0x109dff4] */
    const double t130 = (double)ldf(g + (uint32_t)(0x109dff4u));
    /* 59795b push ecx */
    const uint32_t t131 = ecx;
    esp -= 4; wr32(g + esp, t131);
    /* 59795c lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 597960 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t130);
    /* 597963 push ecx */
    const uint32_t t132 = ecx;
    esp -= 4; wr32(g + esp, t132);
    /* 597964 mov eax, 0x2a */
    eax = 0x2au;
    /* 597969 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x59796eu, 0, 0);
    /* 59796e fld dword ptr [0x109dff4] */
    const double t133 = (double)ldf(g + (uint32_t)(0x109dff4u));
    /* 597974 add esp, 0xc */
    const uint32_t t134 = (uint32_t)(esp + 0xcu);
    esp = t134;
    /* 597977 push 0x22 */
    const uint32_t t135 = 0x22u;
    esp -= 4; wr32(g + esp, t135);
    /* 597979 push ecx */
    const uint32_t t136 = ecx;
    esp -= 4; wr32(g + esp, t136);
    /* 59797a lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 59797e fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t133);
    /* 597981 push edx */
    const uint32_t t137 = edx;
    esp -= 4; wr32(g + esp, t137);
    /* 597982 mov eax, 0x2b */
    eax = 0x2bu;
    /* 597987 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x59798cu, 0, 0);
    /* 59798c fld dword ptr [0x109dff4] */
    const double t138 = (double)ldf(g + (uint32_t)(0x109dff4u));
    /* 597992 add esp, 0xc */
    const uint32_t t139 = (uint32_t)(esp + 0xcu);
    esp = t139;
    /* 597995 push 0x22 */
    const uint32_t t140 = 0x22u;
    esp -= 4; wr32(g + esp, t140);
    /* 597997 push ecx */
    const uint32_t t141 = ecx;
    esp -= 4; wr32(g + esp, t141);
    /* 597998 lea eax, [esp + 0x20] */
    eax = (uint32_t)(esp + 0x20u);
    /* 59799c fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t138);
    /* 59799f push eax */
    const uint32_t t142 = eax;
    esp -= 4; wr32(g + esp, t142);
    /* 5979a0 mov eax, 0x2c */
    eax = 0x2cu;
    /* 5979a5 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x5979aau, 0, 0);
    /* 5979aa fld dword ptr [0x907008] */
    const double t143 = (double)ldf(g + (uint32_t)(0x907008u));
    /* 5979b0 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t143);
    /* 5979b4 add esp, 0xc */
    const uint32_t t144 = (uint32_t)(esp + 0xcu);
    esp = t144;
    /* 5979b7 fld dword ptr [0x907004] */
    const double t145 = (double)ldf(g + (uint32_t)(0x907004u));
    /* 5979bd push 0x22 */
    const uint32_t t146 = 0x22u;
    esp -= 4; wr32(g + esp, t146);
    /* 5979bf fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t145);
    /* 5979c3 push ecx */
    const uint32_t t147 = ecx;
    esp -= 4; wr32(g + esp, t147);
    /* 5979c4 fld1  */
    /* 5979c6 lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 5979ca fstp dword ptr [0x25effd0] */
    stf(g + (uint32_t)(0x25effd0u), (float)1.0);
    /* 5979d0 mov eax, 0x2a */
    eax = 0x2au;
    /* 5979d5 fld dword ptr [0x8af004] */
    const double t148 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 5979db fst dword ptr [0x25effd4] */
    stf(g + (uint32_t)(0x25effd4u), (float)t148);
    /* 5979e1 fst dword ptr [0x25effd8] */
    stf(g + (uint32_t)(0x25effd8u), (float)t148);
    /* 5979e7 fstp dword ptr [0x25effdc] */
    stf(g + (uint32_t)(0x25effdcu), (float)t148);
    /* 5979ed fld dword ptr [0x109dff4] */
    const double t149 = (double)ldf(g + (uint32_t)(0x109dff4u));
    /* 5979f3 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t149);
    /* 5979f6 push ecx */
    const uint32_t t150 = ecx;
    esp -= 4; wr32(g + esp, t150);
    /* 5979f7 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x5979fcu, 0, 0);
    /* 5979fc fld dword ptr [0x109dff4] */
    const double t151 = (double)ldf(g + (uint32_t)(0x109dff4u));
    /* 597a02 add esp, 0xc */
    const uint32_t t152 = (uint32_t)(esp + 0xcu);
    esp = t152;
    /* 597a05 push 0x22 */
    const uint32_t t153 = 0x22u;
    esp -= 4; wr32(g + esp, t153);
    /* 597a07 push ecx */
    const uint32_t t154 = ecx;
    esp -= 4; wr32(g + esp, t154);
    /* 597a08 lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 597a0c fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t151);
    /* 597a0f push edx */
    const uint32_t t155 = edx;
    esp -= 4; wr32(g + esp, t155);
    /* 597a10 mov eax, 0x2b */
    eax = 0x2bu;
    /* 597a15 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x597a1au, 0, 0);
    /* 597a1a fld dword ptr [0x109dff4] */
    const double t156 = (double)ldf(g + (uint32_t)(0x109dff4u));
    /* 597a20 add esp, 0xc */
    const uint32_t t157 = (uint32_t)(esp + 0xcu);
    esp = t157;
    /* 597a23 push 0x22 */
    const uint32_t t158 = 0x22u;
    esp -= 4; wr32(g + esp, t158);
    /* 597a25 push ecx */
    const uint32_t t159 = ecx;
    esp -= 4; wr32(g + esp, t159);
    /* 597a26 lea eax, [esp + 0x20] */
    eax = (uint32_t)(esp + 0x20u);
    /* 597a2a fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t156);
    /* 597a2d push eax */
    const uint32_t t160 = eax;
    esp -= 4; wr32(g + esp, t160);
    /* 597a2e mov eax, 0x2c */
    eax = 0x2cu;
    /* 597a33 call 0x77d0b0 */
    CALL(sub_77d0b0, 0x77d0b0u, 0x597a38u, 0, 0);
    /* 597a38 add esp, 0xc */
    const uint32_t t161 = (uint32_t)(esp + 0xcu);
    esp = t161;
    /* 597a3b mov byte ptr [0x25effcc], 0x1 */
    g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
    /* 597a42 call 0x42a870 */
    CALL(sub_42a870, 0x42a870u, 0x597a47u, 0, 0);
    fl_z = t161 == 0; fl_s = ((int32_t)t161 < 0);
    goto L_597a47;
    L_5978f1: COVX(0x5978f1);
    /* 5978f1 faddp st(1), st */
    const double t162 = R(x[1] + x[0]);
    /* 5978f3 call 0x8287c0 */
    { const double n0_ = t162; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x5978f8u, 1, 0);
    /* 5978f8 push eax */
    const uint32_t t163 = eax;
    esp -= 4; wr32(g + esp, t163);
    /* 5978f9 mov eax, 0xffff0000 */
    eax = 0xffff0000u;
    /* 5978fe call 0x54aac0 */
    CALL(sub_54aac0, 0x54aac0u, 0x597903u, 0, 0);
    /* 597903 fld1  */
    /* 597905 add esp, 0x14 */
    const uint32_t t164 = (uint32_t)(esp + 0x14u);
    esp = t164;
    { const double n0_ = 1.0; x[0] = n0_; }
    fl_z = t164 == 0; fl_s = ((int32_t)t164 < 0);
    goto L_597908;
    L_5978eb: COVX(0x5978eb);
    /* 5978eb fadd dword ptr [0x904df8] */
    const double t165 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t165; x[0] = n0_; }
    goto L_5978f1;

out:
    X86C_EPILOGUE
}
void *sub_597570(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x597570U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_597570(s, g, SELF, 1); else body_597570(s, g, SELF, 0);
    return memory;
}

static inline __attribute__((always_inline)) void body_54ff80(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_54ff80: COVX(0x54ff80);
    /* 54ff80 push ebp */
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    /* 54ff81 mov ebp, esp */
    ebp = esp;
    /* 54ff83 and esp, -0x8 */
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    /* 54ff86 push ecx */
    const uint32_t t2 = ecx;
    esp -= 4; wr32(g + esp, t2);
    /* 54ff87 mov eax, dword ptr [0x1a5579c] */
    eax = rd32(g + (uint32_t)(0x1a5579cu));
    /* 54ff8c push ebx */
    const uint32_t t3 = ebx;
    esp -= 4; wr32(g + esp, t3);
    /* 54ff8d mov ebx, dword ptr [ebp + 0x8] */
    ebx = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 54ff90 push esi */
    const uint32_t t4 = esi;
    esp -= 4; wr32(g + esp, t4);
    /* 54ff91 mov esi, dword ptr [ebx + 0x34] */
    esi = rd32(g + (uint32_t)(ebx + 0x34u));
    /* 54ff94 mov dword ptr [esp + 0x8], eax */
    wr32(g + (uint32_t)(esp + 0x8u), eax);
    /* 54ff98 push edi */
    const uint32_t t5 = edi;
    esp -= 4; wr32(g + esp, t5);
    /* 54ff99 mov edi, dword ptr [esi + 0x5c] */
    edi = rd32(g + (uint32_t)(esi + 0x5cu));
    /* 54ff9c mov eax, 0x1 */
    eax = 0x1u;
    /* 54ffa1 call 0x41b1f0 */
    CALL(sub_41b1f0, 0x41b1f0u, 0x54ffa6u, 0, 0);
    /* 54ffa6 movsx eax, byte ptr [0x1de4664] */
    eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4664u)];
    /* 54ffad call 0x487060 */
    CALL(sub_487060, 0x487060u, 0x54ffb2u, 0, 0);
    /* 54ffb2 mov ecx, dword ptr [ebx + 0x34] */
    ecx = rd32(g + (uint32_t)(ebx + 0x34u));
    /* 54ffb5 movzx edx, byte ptr [ecx + 0x3] */
    edx = (uint32_t)g[(uint32_t)(ecx + 0x3u)];
    /* 54ffb9 push edx */
    const uint32_t t6 = edx;
    esp -= 4; wr32(g + esp, t6);
    /* 54ffba mov eax, edi */
    eax = edi;
    /* 54ffbc mov ecx, ebx */
    ecx = ebx;
    /* 54ffbe call 0x534670 */
    CALL(sub_534670, 0x534670u, 0x54ffc3u, 0, 0);
    /* 54ffc3 movzx eax, byte ptr [edi + 0xdd] */
    eax = (uint32_t)g[(uint32_t)(edi + 0xddu)];
    /* 54ffca add esp, 0x4 */
    const uint32_t t7 = (uint32_t)(esp + 0x4u);
    esp = t7;
    /* 54ffcd cmp eax, 0x4 */
    const uint32_t t8 = eax;
    const uint32_t t9 = 0x4u;
    /* 54ffd0 ja 0x55016e */
    if (t8 > t9) {
    fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
    goto L_55016e;
    }
    fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
    goto L_54ffd6;
    L_55016e: COVX(0x55016e);
    /* 55016e movsx eax, byte ptr [0x1de4400] */
    eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4400u)];
    /* 550175 call 0x487060 */
    CALL(sub_487060, 0x487060u, 0x55017au, 0, 0);
    /* 55017a mov eax, dword ptr [esp + 0xc] */
    eax = rd32(g + (uint32_t)(esp + 0xcu));
    /* 55017e call 0x41b1f0 */
    CALL(sub_41b1f0, 0x41b1f0u, 0x550183u, 0, 0);
    /* 550183 pop edi */
    const uint32_t t10 = rd32(g + esp);
    esp += 4;
    edi = t10;
    /* 550184 pop esi */
    const uint32_t t11 = rd32(g + esp);
    esp += 4;
    esi = t11;
    /* 550185 pop ebx */
    const uint32_t t12 = rd32(g + esp);
    esp += 4;
    ebx = t12;
    /* 550186 mov esp, ebp */
    esp = ebp;
    /* 550188 pop ebp */
    const uint32_t t13 = rd32(g + esp);
    esp += 4;
    ebp = t13;
    /* 550189 ret  */
    esp += 4;
    goto out;
    L_54ffd6: COVX(0x54ffd6);
    /* 54ffd6 jmp dword ptr [4*eax + 0x55018c] */
    switch (eax) {
    case 0u:
    goto L_54ffdd;
    case 1u:
    goto L_54ffeb;
    case 2u:
    goto L_550074;
    case 3u:
    goto L_5500e7;
    case 4u:
    goto L_54ffdd;
    default: __builtin_unreachable();
    }
    L_54ffdd: COVX(0x54ffdd);
    /* 54ffdd push ebx */
    const uint32_t t14 = ebx;
    esp -= 4; wr32(g + esp, t14);
    /* 54ffde call 0x540b60 */
    CALL(sub_540b60, 0x540b60u, 0x54ffe3u, 0, 0);
    /* 54ffe3 add esp, 0x4 */
    const uint32_t t15 = (uint32_t)(esp + 0x4u);
    esp = t15;
    /* 54ffe6 jmp 0x55016e */
    fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
    goto L_55016e;
    L_54ffeb: COVX(0x54ffeb);
    /* 54ffeb call 0x429710 */
    CALL(sub_429710, 0x429710u, 0x54fff0u, 0, 0);
    /* 54fff0 fld dword ptr [esi + 0x1c] */
    const double t16 = (double)ldf(g + (uint32_t)(esi + 0x1cu));
    /* 54fff3 mov ebx, dword ptr [0x1a557fc] */
    ebx = rd32(g + (uint32_t)(0x1a557fcu));
    /* 54fff9 sub esp, 0xc */
    const uint32_t t17 = (uint32_t)(esp - 0xcu);
    const uint32_t t18 = esp;
    esp = t17;
    /* 54fffc fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t16);
    /* 550000 mov eax, ebx */
    eax = ebx;
    /* 550002 fld dword ptr [esi + 0x18] */
    const double t19 = (double)ldf(g + (uint32_t)(esi + 0x18u));
    /* 550005 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t19);
    /* 550009 fld dword ptr [esi + 0x14] */
    const double t20 = (double)ldf(g + (uint32_t)(esi + 0x14u));
    /* 55000c fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t20);
    /* 55000f call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x550014u, 0, 0);
    /* 550014 mov eax, dword ptr [esi + 0x10] */
    eax = rd32(g + (uint32_t)(esi + 0x10u));
    /* 550017 add esp, 0xc */
    const uint32_t t21 = (uint32_t)(esp + 0xcu);
    esp = t21;
    /* 55001a test eax, eax */
    const uint32_t t22 = (eax & eax);
    /* 55001c je 0x550027 */
    if (t22 == 0) {
    fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
    goto L_550027;
    }
    fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
    goto L_55001e;
    L_550074: COVX(0x550074);
    /* 550074 call 0x429710 */
    CALL(sub_429710, 0x429710u, 0x550079u, 0, 0);
    /* 550079 fld dword ptr [esi + 0x1c] */
    const double t23 = (double)ldf(g + (uint32_t)(esi + 0x1cu));
    /* 55007c mov ebx, dword ptr [0x1a557fc] */
    ebx = rd32(g + (uint32_t)(0x1a557fcu));
    /* 550082 sub esp, 0xc */
    const uint32_t t24 = (uint32_t)(esp - 0xcu);
    const uint32_t t25 = esp;
    esp = t24;
    /* 550085 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t23);
    /* 550089 mov eax, ebx */
    eax = ebx;
    /* 55008b fld dword ptr [esi + 0x18] */
    const double t26 = (double)ldf(g + (uint32_t)(esi + 0x18u));
    /* 55008e fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t26);
    /* 550092 fld dword ptr [esi + 0x14] */
    const double t27 = (double)ldf(g + (uint32_t)(esi + 0x14u));
    /* 550095 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t27);
    /* 550098 call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x55009du, 0, 0);
    /* 55009d mov eax, dword ptr [esi + 0x10] */
    eax = rd32(g + (uint32_t)(esi + 0x10u));
    /* 5500a0 add esp, 0xc */
    const uint32_t t28 = (uint32_t)(esp + 0xcu);
    esp = t28;
    /* 5500a3 test eax, eax */
    const uint32_t t29 = (eax & eax);
    /* 5500a5 je 0x5500b0 */
    if (t29 == 0) {
    fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
    goto L_5500b0;
    }
    fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
    goto L_5500a7;
    L_5500e7: COVX(0x5500e7);
    /* 5500e7 call 0x429710 */
    CALL(sub_429710, 0x429710u, 0x5500ecu, 0, 0);
    /* 5500ec fld dword ptr [esi + 0x1c] */
    const double t30 = (double)ldf(g + (uint32_t)(esi + 0x1cu));
    /* 5500ef mov ebx, dword ptr [0x1a557fc] */
    ebx = rd32(g + (uint32_t)(0x1a557fcu));
    /* 5500f5 sub esp, 0xc */
    const uint32_t t31 = (uint32_t)(esp - 0xcu);
    const uint32_t t32 = esp;
    esp = t31;
    /* 5500f8 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t30);
    /* 5500fc mov eax, ebx */
    eax = ebx;
    /* 5500fe fld dword ptr [esi + 0x18] */
    const double t33 = (double)ldf(g + (uint32_t)(esi + 0x18u));
    /* 550101 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t33);
    /* 550105 fld dword ptr [esi + 0x14] */
    const double t34 = (double)ldf(g + (uint32_t)(esi + 0x14u));
    /* 550108 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t34);
    /* 55010b call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x550110u, 0, 0);
    /* 550110 mov eax, dword ptr [esi + 0x10] */
    eax = rd32(g + (uint32_t)(esi + 0x10u));
    /* 550113 add esp, 0xc */
    const uint32_t t35 = (uint32_t)(esp + 0xcu);
    esp = t35;
    /* 550116 test eax, eax */
    const uint32_t t36 = (eax & eax);
    /* 550118 je 0x550123 */
    if (t36 == 0) {
    fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
    goto L_550123;
    }
    fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
    goto L_55011a;
    L_550027: COVX(0x550027);
    /* 550027 mov eax, dword ptr [esi + 0x8] */
    eax = rd32(g + (uint32_t)(esi + 0x8u));
    /* 55002a test eax, eax */
    const uint32_t t37 = (eax & eax);
    /* 55002c je 0x550037 */
    if (t37 == 0) {
    fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
    goto L_550037;
    }
    fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
    goto L_55002e;
    L_55001e: COVX(0x55001e);
    /* 55001e push eax */
    const uint32_t t38 = eax;
    esp -= 4; wr32(g + esp, t38);
    /* 55001f call 0x427680 */
    CALL(sub_427680, 0x427680u, 0x550024u, 0, 0);
    /* 550024 add esp, 0x4 */
    const uint32_t t39 = (uint32_t)(esp + 0x4u);
    esp = t39;
    fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
    goto L_550027;
    L_5500b0: COVX(0x5500b0);
    /* 5500b0 mov eax, dword ptr [esi + 0x8] */
    eax = rd32(g + (uint32_t)(esi + 0x8u));
    /* 5500b3 test eax, eax */
    const uint32_t t40 = (eax & eax);
    /* 5500b5 je 0x5500c0 */
    if (t40 == 0) {
    fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
    goto L_5500c0;
    }
    fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
    goto L_5500b7;
    L_5500a7: COVX(0x5500a7);
    /* 5500a7 push eax */
    const uint32_t t41 = eax;
    esp -= 4; wr32(g + esp, t41);
    /* 5500a8 call 0x427680 */
    CALL(sub_427680, 0x427680u, 0x5500adu, 0, 0);
    /* 5500ad add esp, 0x4 */
    const uint32_t t42 = (uint32_t)(esp + 0x4u);
    esp = t42;
    fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
    goto L_5500b0;
    L_550123: COVX(0x550123);
    /* 550123 mov eax, dword ptr [esi + 0x8] */
    eax = rd32(g + (uint32_t)(esi + 0x8u));
    /* 550126 test eax, eax */
    const uint32_t t43 = (eax & eax);
    /* 550128 je 0x550133 */
    if (t43 == 0) {
    fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
    goto L_550133;
    }
    fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
    goto L_55012a;
    L_55011a: COVX(0x55011a);
    /* 55011a push eax */
    const uint32_t t44 = eax;
    esp -= 4; wr32(g + esp, t44);
    /* 55011b call 0x427680 */
    CALL(sub_427680, 0x427680u, 0x550120u, 0, 0);
    /* 550120 add esp, 0x4 */
    const uint32_t t45 = (uint32_t)(esp + 0x4u);
    esp = t45;
    fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
    goto L_550123;
    L_550037: COVX(0x550037);
    /* 550037 mov eax, dword ptr [esi + 0xc] */
    eax = rd32(g + (uint32_t)(esi + 0xcu));
    /* 55003a test eax, eax */
    const uint32_t t46 = (eax & eax);
    /* 55003c je 0x550047 */
    if (t46 == 0) {
    fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
    goto L_550047;
    }
    fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
    goto L_55003e;
    L_55002e: COVX(0x55002e);
    /* 55002e push eax */
    const uint32_t t47 = eax;
    esp -= 4; wr32(g + esp, t47);
    /* 55002f call 0x4274e0 */
    CALL(sub_4274e0, 0x4274e0u, 0x550034u, 0, 0);
    /* 550034 add esp, 0x4 */
    const uint32_t t48 = (uint32_t)(esp + 0x4u);
    esp = t48;
    fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
    goto L_550037;
    L_5500c0: COVX(0x5500c0);
    /* 5500c0 mov eax, dword ptr [esi + 0xc] */
    eax = rd32(g + (uint32_t)(esi + 0xcu));
    /* 5500c3 test eax, eax */
    const uint32_t t49 = (eax & eax);
    /* 5500c5 je 0x5500d0 */
    if (t49 == 0) {
    fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
    goto L_5500d0;
    }
    fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
    goto L_5500c7;
    L_5500b7: COVX(0x5500b7);
    /* 5500b7 push eax */
    const uint32_t t50 = eax;
    esp -= 4; wr32(g + esp, t50);
    /* 5500b8 call 0x4274e0 */
    CALL(sub_4274e0, 0x4274e0u, 0x5500bdu, 0, 0);
    /* 5500bd add esp, 0x4 */
    const uint32_t t51 = (uint32_t)(esp + 0x4u);
    esp = t51;
    fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
    goto L_5500c0;
    L_550133: COVX(0x550133);
    /* 550133 mov eax, dword ptr [esi + 0xc] */
    eax = rd32(g + (uint32_t)(esi + 0xcu));
    /* 550136 test eax, eax */
    const uint32_t t52 = (eax & eax);
    /* 550138 je 0x550143 */
    if (t52 == 0) {
    fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
    goto L_550143;
    }
    fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
    goto L_55013a;
    L_55012a: COVX(0x55012a);
    /* 55012a push eax */
    const uint32_t t53 = eax;
    esp -= 4; wr32(g + esp, t53);
    /* 55012b call 0x4274e0 */
    CALL(sub_4274e0, 0x4274e0u, 0x550130u, 0, 0);
    /* 550130 add esp, 0x4 */
    const uint32_t t54 = (uint32_t)(esp + 0x4u);
    esp = t54;
    fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
    goto L_550133;
    L_550047: COVX(0x550047);
    /* 550047 mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 55004c mov dword ptr [eax + 0x20], 0x13669fc */
    wr32(g + (uint32_t)(eax + 0x20u), 0x13669fcu);
    /* 550053 push 0x12d6c34 */
    const uint32_t t55 = 0x12d6c34u;
    esp -= 4; wr32(g + esp, t55);
    goto L_550058;
    L_55003e: COVX(0x55003e);
    /* 55003e push eax */
    const uint32_t t56 = eax;
    esp -= 4; wr32(g + esp, t56);
    /* 55003f call 0x4275b0 */
    CALL(sub_4275b0, 0x4275b0u, 0x550044u, 0, 0);
    /* 550044 add esp, 0x4 */
    const uint32_t t57 = (uint32_t)(esp + 0x4u);
    esp = t57;
    fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
    goto L_550047;
    L_5500d0: COVX(0x5500d0);
    /* 5500d0 mov ecx, dword ptr [0x2670544] */
    ecx = rd32(g + (uint32_t)(0x2670544u));
    /* 5500d6 mov dword ptr [ecx + 0x20], 0x13669fc */
    wr32(g + (uint32_t)(ecx + 0x20u), 0x13669fcu);
    /* 5500dd push 0x13135d8 */
    const uint32_t t58 = 0x13135d8u;
    esp -= 4; wr32(g + esp, t58);
    /* 5500e2 jmp 0x550058 */
    goto L_550058;
    L_5500c7: COVX(0x5500c7);
    /* 5500c7 push eax */
    const uint32_t t59 = eax;
    esp -= 4; wr32(g + esp, t59);
    /* 5500c8 call 0x4275b0 */
    CALL(sub_4275b0, 0x4275b0u, 0x5500cdu, 0, 0);
    /* 5500cd add esp, 0x4 */
    const uint32_t t60 = (uint32_t)(esp + 0x4u);
    esp = t60;
    fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
    goto L_5500d0;
    L_550143: COVX(0x550143);
    /* 550143 mov edx, dword ptr [0x2670544] */
    edx = rd32(g + (uint32_t)(0x2670544u));
    /* 550149 mov dword ptr [edx + 0x20], 0x1366aec */
    wr32(g + (uint32_t)(edx + 0x20u), 0x1366aecu);
    /* 550150 movzx ecx, byte ptr [edi + 0xde] */
    ecx = (uint32_t)g[(uint32_t)(edi + 0xdeu)];
    /* 550157 mov ecx, dword ptr [4*ecx + 0x12966f0] */
    ecx = rd32(g + (uint32_t)(4*ecx + 0x12966f0u));
    /* 55015e lea eax, [esi + 0xf8] */
    eax = (uint32_t)(esi + 0xf8u);
    /* 550164 call 0x793f90 */
    CALL(sub_793f90, 0x793f90u, 0x550169u, 0, 0);
    goto L_550169;
    L_55013a: COVX(0x55013a);
    /* 55013a push eax */
    const uint32_t t61 = eax;
    esp -= 4; wr32(g + esp, t61);
    /* 55013b call 0x4275b0 */
    CALL(sub_4275b0, 0x4275b0u, 0x550140u, 0, 0);
    /* 550140 add esp, 0x4 */
    const uint32_t t62 = (uint32_t)(esp + 0x4u);
    esp = t62;
    fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
    goto L_550143;
    L_550058: COVX(0x550058);
    /* 550058 add esi, 0xac */
    const uint32_t t63 = (uint32_t)(esi + 0xacu);
    esi = t63;
    /* 55005e call 0x77def0 */
    CALL(sub_77def0, 0x77def0u, 0x550063u, 0, 0);
    /* 550063 mov ecx, eax */
    ecx = eax;
    /* 550065 add esp, 0x4 */
    const uint32_t t64 = (uint32_t)(esp + 0x4u);
    esp = t64;
    /* 550068 mov eax, esi */
    eax = esi;
    /* 55006a call 0x550640 */
    CALL(sub_550640, 0x550640u, 0x55006fu, 0, 0);
    /* 55006f jmp 0x550169 */
    fl_z = t64 == 0; fl_s = ((int32_t)t64 < 0);
    goto L_550169;
    L_550169: COVX(0x550169);
    /* 550169 call 0x429000 */
    CALL(sub_429000, 0x429000u, 0x55016eu, 0, 0);
    goto L_55016e;

out:
    X86C_EPILOGUE
}
void *sub_54ff80(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x54FF80U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_54ff80(s, g, SELF, 1); else body_54ff80(s, g, SELF, 0);
    return memory;
}

extern int sa2v_obj_world __attribute__((weak));
int sa2v_ow_sub_pre(const uint8_t *g, uint32_t id, uint32_t cb, uint32_t sig) __attribute__((weak));
void sa2v_ow_sub_post(const uint8_t *g) __attribute__((weak));
static inline __attribute__((always_inline)) void body_6e8970(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    int ow_sub = 0;
    L_6e8970: COVX(0x6e8970);
    /* 6e8970 sub esp, 0x14 */
    const uint32_t t0 = (uint32_t)(esp - 0x14u);
    const uint32_t t1 = esp;
    esp = t0;
    /* 6e8973 push ebx */
    const uint32_t t2 = ebx;
    esp -= 4; wr32(g + esp, t2);
    /* 6e8974 push ebp */
    const uint32_t t3 = ebp;
    esp -= 4; wr32(g + esp, t3);
    /* 6e8975 mov ebp, dword ptr [esp + 0x20] */
    ebp = rd32(g + (uint32_t)(esp + 0x20u));
    /* 6e8979 mov ebx, dword ptr [ebp + 0x34] */
    ebx = rd32(g + (uint32_t)(ebp + 0x34u));
    /* 6e897c cmp byte ptr [ebx + 0x1], 0x6 */
    const uint32_t t4 = (uint32_t)g[(uint32_t)(ebx + 0x1u)];
    const uint32_t t5 = 0x6u;
    /* 6e8980 jne 0x6e899e */
    if ((uint8_t)t4 != (uint8_t)t5) {
    fl_z = (uint8_t)t4 == (uint8_t)t5; fl_s = ((int8_t)(uint8_t)(t4 - t5) < 0);
    goto L_6e899e;
    }
    fl_z = (uint8_t)t4 == (uint8_t)t5; fl_s = ((int8_t)(uint8_t)(t4 - t5) < 0);
    goto L_6e8982;
    L_6e899e: COVX(0x6e899e);
    /* 6e899e push esi */
    const uint32_t t6 = esi;
    esp -= 4; wr32(g + esp, t6);
    /* 6e899f mov esi, dword ptr [0x1a557fc] */
    esi = rd32(g + (uint32_t)(0x1a557fcu));
    /* 6e89a5 lea ecx, [ebx + 0x14] */
    ecx = (uint32_t)(ebx + 0x14u);
    /* Wave 17: inline 0x426cc0 view-space point transform + tight R=16.0f frustum cull (exact bound 14.78; eliminates 12x/f guest CALL(sub_426cc0)) */
    {
        const float px = ldf(g + ecx), py = ldf(g + ecx + 4u), pz = ldf(g + ecx + 8u);
        const float vz = ldf(g + esi + 0x20u) * px + ldf(g + esi + 0x24u) * py + ldf(g + esi + 0x28u) * pz + ldf(g + esi + 0x2Cu);
        const float far_lim = ldf(g + 0x00AABEBCu);
        if (!(-vz < far_lim)) goto L_6e8b59;
        const float vx = ldf(g + esi + 0x00u) * px + ldf(g + esi + 0x04u) * py + ldf(g + esi + 0x08u) * pz + ldf(g + esi + 0x0Cu);
        const float vy = ldf(g + esi + 0x10u) * px + ldf(g + esi + 0x14u) * py + ldf(g + esi + 0x18u) * pz + ldf(g + esi + 0x1Cu);
        if ((rd32(g + 0x025F02D8u) & 0x100u) != 0u) {
            const float fr_560 = ldf(g + 0x02670560u), fr_564 = ldf(g + 0x02670564u);
            if (fr_564 > 0.0f && fr_560 > fr_564) {
                const float R = 16.0f, d = R - vz;
                if (fr_564 >= d || (-vz - R) > fr_560) goto L_6e8b59;
                const float k0 = ldf(g + 0x02670300u), k4 = ldf(g + 0x02670304u);
                if ((vx - R) * k0 > ldf(g + 0x02670568u) * d || ldf(g + 0x0267056Cu) * d > k0 * (vx + R) ||
                    ldf(g + 0x02670570u) * d < (vy + R) * k4 || (vy - R) * k4 < d * ldf(g + 0x02670574u)) goto L_6e8b59;
            }
        }
        wr32(g + (uint32_t)(esp + 0x24u), ecx);
        stf(g + (uint32_t)(esp + 0x0Cu), vx);
        stf(g + (uint32_t)(esp + 0x10u), vy);
        stf(g + (uint32_t)(esp + 0x14u), vz);
    }
    goto L_6e89d3;
    L_6e8982: COVX(0x6e8982);
    /* 6e8982 mov ecx, dword ptr [0x1dd92a0] */
    ecx = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 6e8988 mov eax, 0x1 */
    eax = 0x1u;
    /* 6e898d shl eax, cl */
    const uint32_t t12 = (uint32_t)(eax << (ecx & 31u));
    eax = t12;
    /* 6e898f movsx ecx, byte ptr [0x174aff8] */
    ecx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x174aff8u)];
    /* 6e8996 test ecx, eax */
    const uint32_t t13 = (ecx & eax);
    /* 6e8998 je 0x6e8b5a */
    if (t13 == 0) {
    fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
    goto L_6e8b5a;
    }
    fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
    goto L_6e899e;
    L_6e8b59: COVX(0x6e8b59);
    /* 6e8b59 pop esi */
    const uint32_t t14 = rd32(g + esp);
    esp += 4;
    esi = t14;
    goto L_6e8b5a;
    L_6e89d3: COVX(0x6e89d3);
    /* 6e89d3 mov eax, dword ptr [ebp + 0x38] */
    eax = rd32(g + (uint32_t)(ebp + 0x38u));
    /* 6e89d6 fld dword ptr [eax] */
    const double t15 = (double)ldf(g + (uint32_t)(eax));
    /* 6e89d8 mov edx, dword ptr [eax + 0x18] */
    edx = rd32(g + (uint32_t)(eax + 0x18u));
    /* 6e89db lea eax, [esi + 0x30] */
    eax = (uint32_t)(esi + 0x30u);
    /* 6e89de fstp dword ptr [esp + 0x18] */
    X86C_RCSYNC();
    stf(g + (uint32_t)(esp + 0x18u), (float)t15);
    /* 6e89e2 push edi */
    const uint32_t t16 = edi;
    esp -= 4; wr32(g + esp, t16);
    /* 6e89e3 mov dword ptr [esp + 0x20], edx */
    wr32(g + (uint32_t)(esp + 0x20u), edx);
    /* 6e89e7 cmp eax, dword ptr [0x2670588] */
    const uint32_t t17 = eax;
    const uint32_t t18 = rd32(g + (uint32_t)(0x2670588u));
    /* 6e89ed ja 0x6e8a04 */
    if (t17 > t18) {
    fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
    goto L_6e8a04;
    }
    fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
    goto L_6e89ef;
    L_6e8b5a: COVX(0x6e8b5a);
    /* 6e8b5a pop ebp */
    const uint32_t t19 = rd32(g + esp);
    esp += 4;
    ebp = t19;
    /* 6e8b5b pop ebx */
    const uint32_t t20 = rd32(g + esp);
    esp += 4;
    ebx = t20;
    /* 6e8b5c add esp, 0x14 */
    const uint32_t t21 = (uint32_t)(esp + 0x14u);
    esp = t21;
    /* 6e8b5f ret  */
    X86C_RCSYNC();
    esp += 4;
    goto out;
    L_6e8a04: COVX(0x6e8a04);
    /* 6e8a04 fld dword ptr [ebx + 0x1c] */
    const double t22 = (double)ldf(g + (uint32_t)(ebx + 0x1cu));
    /* 6e8a07 mov eax, dword ptr [ebp + 0x38] */
    eax = rd32(g + (uint32_t)(ebp + 0x38u));
    /* 6e8a0a sub esp, 0xc */
    const uint32_t t23 = (uint32_t)(esp - 0xcu);
    const uint32_t t24 = esp;
    esp = t23;
    /* 6e8a0d fstp dword ptr [esp + 0x8] */
    X86C_RCSYNC();
    stf(g + (uint32_t)(esp + 0x8u), (float)t22);
    /* 6e8a11 fld dword ptr [eax + 0x20] */
    const double t25 = (double)ldf(g + (uint32_t)(eax + 0x20u));
    /* 6e8a14 mov eax, esi */
    eax = esi;
    /* 6e8a16 fadd dword ptr [ebx + 0x18] */
    const double t26 = R(t25 + (double)ldf(g + (uint32_t)(ebx + 0x18u)));
    /* 6e8a19 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t26);
    /* 6e8a1d fld dword ptr [esp + 0x34] */
    const double t27 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 6e8a21 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t27);
    /* 6e8a25 fld dword ptr [ecx] */
    const double t28 = (double)ldf(g + (uint32_t)(ecx));
    /* 6e8a27 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t28);
    /* 6e8a2a call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x6e8a2fu, 0, 0);
    /* 6e8a2f mov ecx, dword ptr [ebp + 0x38] */
    ecx = rd32(g + (uint32_t)(ebp + 0x38u));
    /* 6e8a32 mov eax, dword ptr [ecx + 0x8] */
    eax = rd32(g + (uint32_t)(ecx + 0x8u));
    /* 6e8a35 add esp, 0xc */
    const uint32_t t29 = (uint32_t)(esp + 0xcu);
    esp = t29;
    /* 6e8a38 test eax, eax */
    const uint32_t t30 = (eax & eax);
    /* 6e8a3a je 0x6e8a47 */
    if (t30 == 0) {
    fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
    goto L_6e8a47;
    }
    fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
    goto L_6e8a3c;
    L_6e89ef: COVX(0x6e89ef);
    /* 6e89ef mov ecx, 0xc */
    ecx = 0xcu;
    /* 6e89f4 mov edi, eax */
    edi = eax;
    /* 6e89f6 rep movsd dword ptr es:[edi], dword ptr [esi] */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 6e89f8 mov ecx, dword ptr [esp + 0x28] */
    ecx = rd32(g + (uint32_t)(esp + 0x28u));
    /* 6e89fc mov esi, eax */
    esi = eax;
    /* 6e89fe mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    goto L_6e8a04;
    L_6e8a47: COVX(0x6e8a47);
    /* 6e8a47 mov edx, dword ptr [ebp + 0x38] */
    edx = rd32(g + (uint32_t)(ebp + 0x38u));
    /* 6e8a4a fnstcw word ptr [esp + 0x28] */
    wr16(g + (uint32_t)(esp + 0x28u), X86C_FNSTCW());
    /* 6e8a4e movzx eax, word ptr [esp + 0x28] */
    eax = rd16z(g + (uint32_t)(esp + 0x28u));
    /* 6e8a53 fld dword ptr [edx + 0x4] */
    const double t31 = (double)ldf(g + (uint32_t)(edx + 0x4u));
    /* 6e8a56 fmul qword ptr [0x905028] */
    X86C_RCSYNC();
    const double t32 = R(t31 * ldd(g + (uint32_t)(0x905028u)));
    /* 6e8a5c or eax, 0xc00 */
    const uint32_t t33 = (uint32_t)(eax | 0xc00u);
    eax = t33;
    /* 6e8a61 mov dword ptr [esp + 0x10], eax */
    wr32(g + (uint32_t)(esp + 0x10u), eax);
    /* 6e8a65 fldcw word ptr [esp + 0x10] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x10u)));
    /* 6e8a69 fistp qword ptr [esp + 0x10] */
    wr64(g + (uint32_t)(esp + 0x10u), X86C_FIST64(t32));
    /* 6e8a6d mov edx, dword ptr [esp + 0x10] */
    edx = rd32(g + (uint32_t)(esp + 0x10u));
    /* 6e8a71 fldcw word ptr [esp + 0x28] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x28u)));
    /* 6e8a75 cmp edx, 0xff */
    const uint32_t t34 = edx;
    const uint32_t t35 = 0xffu;
    /* 6e8a7b jbe 0x6e8a82 */
    if (t34 <= t35) {
    fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
    goto L_6e8a82;
    }
    fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
    goto L_6e8a7d;
    L_6e8a3c: COVX(0x6e8a3c);
    /* 6e8a3c push eax */
    const uint32_t t36 = eax;
    esp -= 4; wr32(g + esp, t36);
    /* 6e8a3d mov ebx, esi */
    ebx = esi;
    /* 6e8a3f call 0x4275b0 */
    X86C_RCSYNC();
    CALL(sub_4275b0, 0x4275b0u, 0x6e8a44u, 0, 0);
    /* 6e8a44 add esp, 0x4 */
    const uint32_t t37 = (uint32_t)(esp + 0x4u);
    esp = t37;
    fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
    goto L_6e8a47;
    L_6e8a82: COVX(0x6e8a82);
    /* 6e8a82 fld1  */
    /* 6e8a84 fcomp dword ptr [esp + 0x1c] */
    const unsigned t38 = cmpcc(1.0, (double)ldf(g + (uint32_t)(esp + 0x1cu)));
    /* 6e8a88 fnstsw ax */
    ax_sw = swbase | t38 | (((top0 - 0u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 6e8a8a test ah, 0x44 */
    /* 6e8a8d jp 0x6e8b48 */
    if (!par8(((ax_sw >> 8) & 0x44u))) {
    goto L_6e8b48;
    }
    goto L_6e8a93;
    L_6e8a7d: COVX(0x6e8a7d);
    /* 6e8a7d mov edx, 0xff */
    edx = 0xffu;
    goto L_6e8a82;
    L_6e8b48: COVX(0x6e8b48);
    /* 6e8b48 lea eax, [esi - 0x30] */
    eax = (uint32_t)(esi + 0xffffffd0u);
    /* 6e8b4b pop edi */
    const uint32_t t39 = rd32(g + esp);
    esp += 4;
    edi = t39;
    /* 6e8b4c cmp eax, dword ptr [0x267053c] */
    const uint32_t t40 = eax;
    const uint32_t t41 = rd32(g + (uint32_t)(0x267053cu));
    /* 6e8b52 jb 0x6e8b59 */
    if (t40 < t41) {
    fl_z = (uint32_t)t40 == (uint32_t)t41; fl_s = ((int32_t)(uint32_t)(t40 - t41) < 0);
    goto L_6e8b59;
    }
    fl_z = (uint32_t)t40 == (uint32_t)t41; fl_s = ((int32_t)(uint32_t)(t40 - t41) < 0);
    goto L_6e8b54;
    L_6e8a93: COVX(0x6e8a93);
    if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) {
        const uint32_t ow_d1 = rd32(g + (uint32_t)(ebp + 0x34u));
        const uint32_t ow_d2 = rd32(g + (uint32_t)(ebp + 0x38u));
        uint32_t ow_sig = edx;
        if (ow_d1) {
            ow_sig ^= rd32(g + ow_d1 + 0x14u) * 2654435761u;
            ow_sig ^= rd32(g + ow_d1 + 0x18u) * 2246822519u;
            ow_sig ^= rd32(g + ow_d1 + 0x1cu) * 3266489917u;
        }
        if (ow_d2) {
            ow_sig ^= rd32(g + ow_d2 + 0x08u) * 668265263u;
            ow_sig ^= rd32(g + ow_d2 + 0x20u) * 374761393u;
        }
        ow_sub = sa2v_ow_sub_pre(g, ebp, 0x6E8970u, ow_sig);
        if (ow_sub == 1) { esp -= 8u; edi = 0xb0b964u; goto L_6e8af7_sub; }
    }
    /* 6e8a93 mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 6e8a98 mov dword ptr [eax + 0x20], 0xb0b978 */
    wr32(g + (uint32_t)(eax + 0x20u), 0xb0b978u);
    /* 6e8a9f movzx eax, word ptr [0xb0cf6e] */
    eax = rd16z(g + (uint32_t)(0xb0cf6eu));
    /* 6e8aa6 mov ecx, 0xb0cf7c */
    ecx = 0xb0cf7cu;
    /* 6e8aab test eax, eax */
    const uint32_t t42 = (eax & eax);
    /* 6e8aad je 0x6e8aca */
    if (t42 == 0) {
    fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
    goto L_6e8aca;
    }
    fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
    goto L_6e8aaf;
    L_6e8b54: COVX(0x6e8b54);
    /* 6e8b54 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    goto L_6e8b59;
    L_6e8aca: COVX(0x6e8aca);
    /* 6e8aca call 0x42d340 */
    X86C_RCSYNC();
    CALL(sub_42d340, 0x42d340u, 0x6e8acfu, 0, 0);
    /* 6e8acf push 0x42d650 */
    const uint32_t t43 = 0x42d650u;
    esp -= 4; wr32(g + esp, t43);
    /* 6e8ad4 push 0xb0cfcc */
    const uint32_t t44 = 0xb0cfccu;
    esp -= 4; wr32(g + esp, t44);
    /* 6e8ad9 call 0x42eb30 */
    CALL(sub_42eb30, 0x42eb30u, 0x6e8adeu, 0, 0);
    /* 6e8ade mov ecx, dword ptr [0x2670544] */
    ecx = rd32(g + (uint32_t)(0x2670544u));
    /* 6e8ae4 mov edi, 0xb0b964 */
    edi = 0xb0b964u;
    /* 6e8ae9 mov dword ptr [ecx + 0x20], edi */
    wr32(g + (uint32_t)(ecx + 0x20u), edi);
    /* 6e8aec mov ebx, dword ptr [0xb0ea2c] */
    ebx = rd32(g + (uint32_t)(0xb0ea2cu));
    /* 6e8af2 call 0x42b5a0 */
    CALL(sub_42b5a0, 0x42b5a0u, 0x6e8af7u, 0, 0);
    if (__builtin_expect(ow_sub == 2, 0)) { sa2v_ow_sub_post(g); ow_sub = 0; }
    L_6e8af7_sub:
    /* 6e8af7 mov esi, dword ptr [0xb0ea54] */
    esi = rd32(g + (uint32_t)(0xb0ea54u));
    /* 6e8afd fld dword ptr [esi + 0x10] */
    const double t45 = (double)ldf(g + (uint32_t)(esi + 0x10u));
    /* 6e8b00 mov edx, dword ptr [0x2670544] */
    edx = rd32(g + (uint32_t)(0x2670544u));
    /* 6e8b06 mov eax, dword ptr [0x1a557fc] */
    eax = rd32(g + (uint32_t)(0x1a557fcu));
    /* 6e8b0b fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t45);
    /* 6e8b0f fld dword ptr [esi + 0xc] */
    const double t46 = (double)ldf(g + (uint32_t)(esi + 0xcu));
    /* 6e8b12 mov dword ptr [edx + 0x20], edi */
    wr32(g + (uint32_t)(edx + 0x20u), edi);
    /* 6e8b15 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t46);
    /* 6e8b18 push ecx */
    const uint32_t t47 = ecx;
    esp -= 4; wr32(g + esp, t47);
    /* 6e8b19 fld dword ptr [esi + 0x8] */
    const double t48 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 6e8b1c fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t48);
    /* 6e8b1f call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x6e8b24u, 0, 0);
    /* 6e8b24 mov ecx, dword ptr [esp + 0x2c] */
    ecx = rd32(g + (uint32_t)(esp + 0x2cu));
    /* 6e8b28 add esp, 0xc */
    const uint32_t t49 = (uint32_t)(esp + 0xcu);
    esp = t49;
    /* 6e8b2b test ecx, ecx */
    const uint32_t t50 = (ecx & ecx);
    /* 6e8b2d je 0x6e8b3a */
    if (t50 == 0) {
    fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
    goto L_6e8b3a;
    }
    fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
    goto L_6e8b2f;
    L_6e8aaf: COVX(0x6e8aaf);
    /* 6e8aaf imul edx, edx, 0x10101 */
    const uint32_t t51 = (uint32_t)(edx * 0x10101u);
    edx = t51;
    /* 6e8ab5 add edx, 0xff000000 */
    const uint32_t t52 = (uint32_t)(edx + 0xff000000u);
    edx = t52;
    /* 6e8abb jmp 0x6e8ac0 */
    fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
    goto L_6e8ac0;
    L_6e8b3a: COVX(0x6e8b3a);
    /* 6e8b3a mov ebx, dword ptr [esi + 0x4] */
    ebx = rd32(g + (uint32_t)(esi + 0x4u));
    /* 6e8b3d call 0x42b5a0 */
    X86C_RCSYNC();
    CALL(sub_42b5a0, 0x42b5a0u, 0x6e8b42u, 0, 0);
    /* 6e8b42 mov esi, dword ptr [0x1a557fc] */
    esi = rd32(g + (uint32_t)(0x1a557fcu));
    goto L_6e8b48;
    L_6e8b2f: COVX(0x6e8b2f);
    /* 6e8b2f push ecx */
    const uint32_t t53 = ecx;
    esp -= 4; wr32(g + esp, t53);
    /* 6e8b30 mov ebx, eax */
    ebx = eax;
    /* 6e8b32 call 0x4275b0 */
    X86C_RCSYNC();
    CALL(sub_4275b0, 0x4275b0u, 0x6e8b37u, 0, 0);
    /* 6e8b37 add esp, 0x4 */
    const uint32_t t54 = (uint32_t)(esp + 0x4u);
    esp = t54;
    fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
    goto L_6e8b3a;
    L_6e8ac0: COVX(0x6e8ac0);
    /* 6e8ac0 dec eax */
    const uint32_t t55 = (uint32_t)(eax - 1u);
    eax = t55;
    /* 6e8ac1 mov dword ptr [ecx], edx */
    wr32(g + (uint32_t)(ecx), edx);
    /* 6e8ac3 add ecx, 0x10 */
    const uint32_t t56 = (uint32_t)(ecx + 0x10u);
    ecx = t56;
    /* 6e8ac6 test eax, eax */
    const uint32_t t57 = (eax & eax);
    /* 6e8ac8 jne 0x6e8ac0 */
    if (t57 != 0) {
    fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
    goto L_6e8ac0;
    }
    fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
    goto L_6e8aca;

out:
    X86C_EPILOGUE
}
void *sub_6e8970(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x6E8970U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_6e8970(s, g, SELF, 1); else body_6e8970(s, g, SELF, 0);
    return memory;
}

/* Wave 35A: pure-C inline 0x6368B0 (Security Hall laser beam transform, zero matrix-stack/memset/guest calls) & 0x780720 (point-to-line distance) */
static inline void w35_bam_sc(const u8 *g, uint32_t ang, float *sn, float *cs) {
    const uint32_t i = ((ang + 8u) >> 4) & 0xFFFu;
    *sn = ldf(g + 0x019344E0u + 8u * i);
    *cs = ldf(g + 0x019344E4u + 8u * i);
}
static inline void w35_6368b0(u8 *g, uint32_t task) {
    const uint32_t d1 = rd32(g + task + 0x34u);
    const uint32_t d2 = rd32(g + task + 0x38u);
    const float amp = ldf(g + d1 + 0x24u);
    float osc = 0.0f;
    if (amp != 0.0f) {
        const int32_t step = (int32_t)((double)ldf(g + d1 + 0x28u) * ldd(g + 0x00905528u));
        const uint32_t ang = (uint32_t)(step * (int32_t)rd32(g + 0x0174B03Cu));
        float sn, cs; w35_bam_sc(g, ang, &sn, &cs);
        osc = sn * amp;
    }
    stf(g + task + 0x4Cu, osc);
    const float sx = (float)((double)ldf(g + d1 + 0x20u) + ldd(g + 0x00904DC0u));
    const float p0x = sx * ldf(g + 0x00E7D9C0u), p0y = ldf(g + 0x00E7D9C4u), p0z = ldf(g + 0x00E7D9C8u);
    const float p1x = sx * ldf(g + 0x00E7E4E0u), p1y = ldf(g + 0x00E7E4E4u), p1z = ldf(g + 0x00E7E4E8u);
    stf(g + d2 + 0x30u, p0x); stf(g + d2 + 0x34u, p0y); stf(g + d2 + 0x38u, p0z);
    stf(g + d2 + 0x3Cu, p1x); stf(g + d2 + 0x40u, p1y); stf(g + d2 + 0x44u, p1z);
    float m[12] = { 1.0f, 0.0f, 0.0f, ldf(g + d1 + 0x14u),
                    0.0f, 1.0f, 0.0f, ldf(g + d1 + 0x18u),
                    0.0f, 0.0f, 1.0f, ldf(g + d1 + 0x1Cu) };
    const uint32_t ay = rd32(g + d1 + 0x0Cu), az = rd32(g + d1 + 0x10u), ax = rd32(g + d1 + 0x08u);
    if (ay) {
        float s_, c_; w35_bam_sc(g, ay, &s_, &c_);
        for (int r = 0; r < 3; r++) {
            const float a = m[4*r+0], b = m[4*r+2];
            m[4*r+0] = a * c_ - b * s_; m[4*r+2] = a * s_ + b * c_;
        }
    }
    if (az) {
        float s_, c_; w35_bam_sc(g, az, &s_, &c_);
        for (int r = 0; r < 3; r++) {
            const float a = m[4*r+0], b = m[4*r+1];
            m[4*r+0] = a * c_ + b * s_; m[4*r+1] = -a * s_ + b * c_;
        }
    }
    stf(g + d2 + 0x54u, m[0]*p0x + m[1]*p0y + m[2]*p0z + m[3]);
    stf(g + d2 + 0x58u, m[4]*p0x + m[5]*p0y + m[6]*p0z + m[7]);
    stf(g + d2 + 0x5Cu, m[8]*p0x + m[9]*p0y + m[10]*p0z + m[11]);
    stf(g + d2 + 0x60u, m[0]*p1x + m[1]*p1y + m[2]*p1z + m[3]);
    stf(g + d2 + 0x64u, m[4]*p1x + m[5]*p1y + m[6]*p1z + m[7]);
    stf(g + d2 + 0x68u, m[8]*p1x + m[9]*p1y + m[10]*p1z + m[11]);
    if (ax) {
        float s_, c_; w35_bam_sc(g, ax, &s_, &c_);
        for (int r = 0; r < 3; r++) {
            const float a = m[4*r+1], b = m[4*r+2];
            m[4*r+1] = a * c_ + b * s_; m[4*r+2] = -a * s_ + b * c_;
        }
    }
    if (d2) memcpy(g + d2, m, 48);
    stf(g + d2 + 0x6Cu, m[2]*osc + m[3]);
    stf(g + d2 + 0x70u, m[6]*osc + m[7]);
    stf(g + d2 + 0x74u, m[10]*osc + m[11]);
}
static inline double w35_780720(u8 *g, uint32_t line_va, uint32_t pt_va, uint32_t out_va) {
    const float ax = ldf(g + line_va), ay = ldf(g + line_va + 4u), az = ldf(g + line_va + 8u);
    const float dx = ldf(g + line_va + 0x0Cu), dy = ldf(g + line_va + 0x10u), dz = ldf(g + line_va + 0x14u);
    const float px = ldf(g + pt_va), py = ldf(g + pt_va + 4u), pz = ldf(g + pt_va + 8u);
    const float num = (px - ax) * dx + (py - ay) * dy + (pz - az) * dz;
    const float den = dx * dx + dy * dy + dz * dz;
    const float t = num / den;
    const float qx = ax + t * dx, qy = ay + t * dy, qz = az + t * dz;
    if (out_va) { stf(g + out_va, qx); stf(g + out_va + 4u, qy); stf(g + out_va + 8u, qz); }
    const float rx = px - qx, ry = py - qy, rz = pz - qz;
    const float d2 = rx * rx + ry * ry + rz * rz;
    if ((double)d2 <= ldd(g + 0x00904DE0u)) return (double)ldf(g + 0x008AF004u);
    return (double)sqrtf(d2);
}

static inline __attribute__((always_inline)) void body_636b90(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_636b90: COVX(0x636b90);
    /* 636b90 push ebp */
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    /* 636b91 mov ebp, esp */
    ebp = esp;
    /* 636b93 and esp, -0x8 */
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    /* 636b96 sub esp, 0x4c */
    const uint32_t t2 = (uint32_t)(esp - 0x4cu);
    const uint32_t t3 = esp;
    esp = t2;
    /* 636b99 push ebx */
    const uint32_t t4 = ebx;
    esp -= 4; wr32(g + esp, t4);
    /* 636b9a mov ebx, dword ptr [ebp + 0x8] */
    ebx = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 636b9d mov eax, dword ptr [ebx + 0x30] */
    eax = rd32(g + (uint32_t)(ebx + 0x30u));
    /* 636ba0 push esi */
    const uint32_t t5 = esi;
    esp -= 4; wr32(g + esp, t5);
    /* 636ba1 mov esi, dword ptr [ebx + 0x34] */
    esi = rd32(g + (uint32_t)(ebx + 0x34u));
    /* 636ba4 push edi */
    const uint32_t t6 = edi;
    esp -= 4; wr32(g + esp, t6);
    /* 636ba5 mov dword ptr [esp + 0x10], esi */
    wr32(g + (uint32_t)(esp + 0x10u), esi);
    /* 636ba9 push ecx */
    const uint32_t t7 = ecx;
    esp -= 4; wr32(g + esp, t7);
    /* 636baa mov edx, ebx */
    edx = ebx;
    /* 636bac test eax, eax */
    const uint32_t t8 = (eax & eax);
    /* 636bae je 0x636bb5 */
    if (t8 == 0) {
    fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
    goto L_636bb5;
    }
    fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
    goto L_636bb0;
    L_636bb5: COVX(0x636bb5);
    /* 636bb5 fld dword ptr [0x905ba0] */
    const double t9 = (double)ldf(g + (uint32_t)(0x905ba0u));
    { const double n0_ = t9; x[0] = n0_; }
    goto L_636bbb;
    L_636bb0: COVX(0x636bb0);
    /* 636bb0 fld dword ptr [eax + 0xc] */
    const double t10 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 636bb3 jmp 0x636bbb */
    { const double n0_ = t10; x[0] = n0_; }
    goto L_636bbb;
    L_636bbb: COVX(0x636bbb);
    /* 636bbb fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)x[0]);
    /* 636bbe call 0x488c80 */
    CALL(sub_488c80, 0x488c80u, 0x636bc3u, 0, 0);
    /* 636bc3 add esp, 0x4 */
    const uint32_t t11 = (uint32_t)(esp + 0x4u);
    esp = t11;
    /* 636bc6 test eax, eax */
    const uint32_t t12 = (eax & eax);
    /* 636bc8 jne 0x636fb3 */
    if (t12 != 0) {
    fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
    goto L_636fb3;
    }
    fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
    goto L_636bce;
    L_636fb3: COVX(0x636fb3);
    /* 636fb3 pop edi */
    const uint32_t t13 = rd32(g + esp);
    esp += 4;
    edi = t13;
    /* 636fb4 pop esi */
    const uint32_t t14 = rd32(g + esp);
    esp += 4;
    esi = t14;
    /* 636fb5 pop ebx */
    const uint32_t t15 = rd32(g + esp);
    esp += 4;
    ebx = t15;
    /* 636fb6 mov esp, ebp */
    esp = ebp;
    /* 636fb8 pop ebp */
    const uint32_t t16 = rd32(g + esp);
    esp += 4;
    ebp = t16;
    /* 636fb9 ret  */
    esp += 4;
    goto out;
    L_636bce: COVX(0x636bce);
    /* 636bce inc word ptr [esi + 0x6] */
    const uint32_t t17 = (uint32_t)(rd16z(g + (uint32_t)(esi + 0x6u)) + 1u);
    wr16(g + (uint32_t)(esi + 0x6u), t17);
    /* 636bd2 push ebx */
    const uint32_t t18 = ebx;
    esp -= 4; wr32(g + esp, t18);
    /* 636bd3 call 0x6368b0 (Wave 35A inline pure-C) */
    w35_6368b0(g, ebx);
    /* 636bd8 mov eax, dword ptr [ebx + 0xc] */
    eax = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 636bdb add esp, 0x4 */
    const uint32_t t19 = (uint32_t)(esp + 0x4u);
    esp = t19;
    /* 636bde test eax, eax */
    const uint32_t t20 = (eax & eax);
    /* 636be0 je 0x636c78 */
    if (t20 == 0) {
    fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
    goto L_636c78;
    }
    fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
    goto L_636be6;
    L_636c78: COVX(0x636c78);
    /* 636c78 cmp byte ptr [esi + 0x3], 0x5 */
    const uint32_t t21 = (uint32_t)g[(uint32_t)(esi + 0x3u)];
    const uint32_t t22 = 0x5u;
    /* 636c7c jbe 0x636d39 */
    if ((uint8_t)t21 <= (uint8_t)t22) {
    fl_z = (uint8_t)t21 == (uint8_t)t22; fl_s = ((int8_t)(uint8_t)(t21 - t22) < 0);
    goto L_636d39;
    }
    fl_z = (uint8_t)t21 == (uint8_t)t22; fl_s = ((int8_t)(uint8_t)(t21 - t22) < 0);
    goto L_636c82;
    L_636be6: COVX(0x636be6);
    /* 636be6 mov eax, dword ptr [eax + 0x34] */
    eax = rd32(g + (uint32_t)(eax + 0x34u));
    /* 636be9 mov eax, dword ptr [eax + 0x2c] */
    eax = rd32(g + (uint32_t)(eax + 0x2cu));
    /* 636bec test byte ptr [eax + 0x4], 0x1 */
    const uint32_t t23 = ((uint32_t)g[(uint32_t)(eax + 0x4u)] & 0x1u);
    /* 636bf0 je 0x636c78 */
    if (t23 == 0) {
    fl_z = t23 == 0; fl_s = ((int8_t)t23 < 0);
    goto L_636c78;
    }
    fl_z = t23 == 0; fl_s = ((int8_t)t23 < 0);
    goto L_636bf6;
    L_636d39: COVX(0x636d39);
    /* 636d39 mov al, byte ptr [esi + 0x3] */
    eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esi + 0x3u)]) & 0xFFu) << 0);
    /* 636d3c test al, al */
    const uint32_t t24 = (((eax >> 0) & 0xFFu) & ((eax >> 0) & 0xFFu));
    /* 636d3e je 0x636d45 */
    if (t24 == 0) {
    fl_z = t24 == 0; fl_s = ((int8_t)t24 < 0);
    goto L_636d45;
    }
    fl_z = t24 == 0; fl_s = ((int8_t)t24 < 0);
    goto L_636d40;
    L_636c82: COVX(0x636c82);
    /* 636c82 call 0x7a89d8 */
    CALL(sub_7a89d8, 0x7a89d8u, 0x636c87u, 0, 0);
    /* 636c87 mov dword ptr [esp + 0x1c], eax */
    wr32(g + (uint32_t)(esp + 0x1cu), eax);
    /* 636c8b fild dword ptr [esp + 0x1c] */
    const double t25 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x1cu));
    /* 636c8f fmul qword ptr [0x904e90] */
    const double t26 = R(t25 * ldd(g + (uint32_t)(0x904e90u)));
    /* 636c95 fsub qword ptr [0x904e98] */
    const double t27 = R(t26 - ldd(g + (uint32_t)(0x904e98u)));
    /* 636c9b fmul qword ptr [0x905030] */
    const double t28 = R(t27 * ldd(g + (uint32_t)(0x905030u)));
    /* 636ca1 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t28);
    /* 636ca5 call 0x7a89d8 */
    CALL(sub_7a89d8, 0x7a89d8u, 0x636caau, 0, 0);
    /* 636caa mov dword ptr [esp + 0x1c], eax */
    wr32(g + (uint32_t)(esp + 0x1cu), eax);
    /* 636cae fild dword ptr [esp + 0x1c] */
    const double t29 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x1cu));
    /* 636cb2 fmul qword ptr [0x904e90] */
    const double t30 = R(t29 * ldd(g + (uint32_t)(0x904e90u)));
    /* 636cb8 fsub qword ptr [0x904e98] */
    const double t31 = R(t30 - ldd(g + (uint32_t)(0x904e98u)));
    /* 636cbe fmul qword ptr [0x905030] */
    const double t32 = R(t31 * ldd(g + (uint32_t)(0x905030u)));
    /* 636cc4 fadd qword ptr [0x9050c8] */
    const double t33 = R(t32 + ldd(g + (uint32_t)(0x9050c8u)));
    /* 636cca fstp dword ptr [esp + 0x38] */
    stf(g + (uint32_t)(esp + 0x38u), (float)t33);
    /* 636cce call 0x7a89d8 */
    CALL(sub_7a89d8, 0x7a89d8u, 0x636cd3u, 0, 0);
    /* 636cd3 mov dword ptr [esp + 0x1c], eax */
    wr32(g + (uint32_t)(esp + 0x1cu), eax);
    /* 636cd7 fild dword ptr [esp + 0x1c] */
    const double t34 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x1cu));
    /* 636cdb push ecx */
    const uint32_t t35 = ecx;
    esp -= 4; wr32(g + esp, t35);
    /* 636cdc fmul qword ptr [0x904e90] */
    const double t36 = R(t34 * ldd(g + (uint32_t)(0x904e90u)));
    /* 636ce2 fsub qword ptr [0x904e98] */
    const double t37 = R(t36 - ldd(g + (uint32_t)(0x904e98u)));
    /* 636ce8 fmul qword ptr [0x905030] */
    const double t38 = R(t37 * ldd(g + (uint32_t)(0x905030u)));
    /* 636cee fstp dword ptr [esp + 0x40] */
    stf(g + (uint32_t)(esp + 0x40u), (float)t38);
    /* 636cf2 fld dword ptr [0x8ae6c0] */
    const double t39 = (double)ldf(g + (uint32_t)(0x8ae6c0u));
    /* 636cf8 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t39);
    /* 636cfb call 0x7a89d8 */
    CALL(sub_7a89d8, 0x7a89d8u, 0x636d00u, 0, 0);
    /* 636d00 mov dword ptr [esp + 0x20], eax */
    wr32(g + (uint32_t)(esp + 0x20u), eax);
    /* 636d04 fild dword ptr [esp + 0x20] */
    const double t40 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x20u));
    /* 636d08 mov eax, dword ptr [ebx + 0x38] */
    eax = rd32(g + (uint32_t)(ebx + 0x38u));
    /* 636d0b push ecx */
    const uint32_t t41 = ecx;
    esp -= 4; wr32(g + esp, t41);
    /* 636d0c add eax, 0x48 */
    const uint32_t t42 = (uint32_t)(eax + 0x48u);
    eax = t42;
    /* 636d0f fmul qword ptr [0x904e90] */
    const double t43 = R(t40 * ldd(g + (uint32_t)(0x904e90u)));
    /* 636d15 lea edi, [esp + 0x3c] */
    edi = (uint32_t)(esp + 0x3cu);
    /* 636d19 fmul qword ptr [0x904e98] */
    const double t44 = R(t43 * ldd(g + (uint32_t)(0x904e98u)));
    /* 636d1f fadd qword ptr [0x905b80] */
    const double t45 = R(t44 + ldd(g + (uint32_t)(0x905b80u)));
    /* 636d25 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t45);
    /* 636d29 fld dword ptr [esp + 0x24] */
    const double t46 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 636d2d fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t46);
    /* 636d30 push eax */
    const uint32_t t47 = eax;
    esp -= 4; wr32(g + esp, t47);
    /* 636d31 call 0x6cb070 */
    CALL(sub_6cb070, 0x6cb070u, 0x636d36u, 0, 0);
    /* 636d36 add esp, 0xc */
    const uint32_t t48 = (uint32_t)(esp + 0xcu);
    esp = t48;
    fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
    goto L_636d39;
    L_636bf6: COVX(0x636bf6);
    /* 636bf6 cmp word ptr [eax + 0xa2], 0x2 */
    const uint32_t t49 = rd16z(g + (uint32_t)(eax + 0xa2u));
    const uint32_t t50 = 0x2u;
    /* 636bfe jne 0x636c78 */
    if ((uint16_t)t49 != (uint16_t)t50) {
    fl_z = (uint16_t)t49 == (uint16_t)t50; fl_s = ((int16_t)(uint16_t)(t49 - t50) < 0);
    goto L_636c78;
    }
    fl_z = (uint16_t)t49 == (uint16_t)t50; fl_s = ((int16_t)(uint16_t)(t49 - t50) < 0);
    goto L_636c00;
    L_636d45: COVX(0x636d45);
    /* 636d45 mov edi, dword ptr [0x1dea6c0] */
    edi = rd32(g + (uint32_t)(0x1dea6c0u));
    /* 636d4b test edi, edi */
    const uint32_t t51 = (edi & edi);
    /* 636d4d je 0x636fb3 */
    if (t51 == 0) {
    fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
    goto L_636fb3;
    }
    fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
    goto L_636d53;
    L_636d40: COVX(0x636d40);
    /* 636d40 dec al */
    const uint32_t t52 = (uint32_t)(((eax >> 0) & 0xFFu) - 1u);
    eax = (eax & ~(0xFFu << 0)) | (((t52) & 0xFFu) << 0);
    /* 636d42 mov byte ptr [esi + 0x3], al */
    g[(uint32_t)(esi + 0x3u)] = (u8)(((eax >> 0) & 0xFFu));
    fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
    goto L_636d45;
    L_636c00: COVX(0x636c00);
    /* 636c00 cmp byte ptr [esi + 0x3], 0x0 */
    const uint32_t t53 = (uint32_t)g[(uint32_t)(esi + 0x3u)];
    const uint32_t t54 = 0x0u;
    /* 636c04 jne 0x636c6f */
    if ((uint8_t)t53 != (uint8_t)t54) {
    fl_z = (uint8_t)t53 == (uint8_t)t54; fl_s = ((int8_t)(uint8_t)(t53 - t54) < 0);
    goto L_636c6f;
    }
    fl_z = (uint8_t)t53 == (uint8_t)t54; fl_s = ((int8_t)(uint8_t)(t53 - t54) < 0);
    goto L_636c06;
    L_636d53: COVX(0x636d53);
    /* 636d53 mov eax, dword ptr [ebx + 0x38] */
    eax = rd32(g + (uint32_t)(ebx + 0x38u));
    /* 636d56 fld dword ptr [eax + 0x54] */
    const double t55 = (double)ldf(g + (uint32_t)(eax + 0x54u));
    /* 636d59 lea ecx, [eax + 0x54] */
    ecx = (uint32_t)(eax + 0x54u);
    /* 636d5c fsub dword ptr [eax + 0x60] */
    const double t56 = R(t55 - (double)ldf(g + (uint32_t)(eax + 0x60u)));
    /* 636d5f lea edx, [eax + 0x60] */
    edx = (uint32_t)(eax + 0x60u);
    /* 636d62 add ecx, 0x4 */
    const uint32_t t57 = (uint32_t)(ecx + 0x4u);
    ecx = t57;
    /* 636d65 add edx, 0x4 */
    const uint32_t t58 = (uint32_t)(edx + 0x4u);
    edx = t58;
    /* 636d68 fstp dword ptr [esp + 0x4c] */
    stf(g + (uint32_t)(esp + 0x4cu), (float)t56);
    /* 636d6c fld dword ptr [ecx] */
    const double t59 = (double)ldf(g + (uint32_t)(ecx));
    /* 636d6e fsub dword ptr [edx] */
    const double t60 = R(t59 - (double)ldf(g + (uint32_t)(edx)));
    /* 636d70 fstp dword ptr [esp + 0x50] */
    stf(g + (uint32_t)(esp + 0x50u), (float)t60);
    /* 636d74 fld dword ptr [ecx + 0x4] */
    const double t61 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 636d77 lea ecx, [edi + 0x14] */
    ecx = (uint32_t)(edi + 0x14u);
    /* 636d7a fsub dword ptr [edx + 0x4] */
    const double t62 = R(t61 - (double)ldf(g + (uint32_t)(edx + 0x4u)));
    /* 636d7d lea edx, [esp + 0x34] */
    edx = (uint32_t)(esp + 0x34u);
    /* 636d81 fstp dword ptr [esp + 0x54] */
    stf(g + (uint32_t)(esp + 0x54u), (float)t62);
    /* 636d85 fld dword ptr [eax + 0x6c] */
    const double t63 = (double)ldf(g + (uint32_t)(eax + 0x6cu));
    /* 636d88 fstp dword ptr [esp + 0x40] */
    stf(g + (uint32_t)(esp + 0x40u), (float)t63);
    /* 636d8c fld dword ptr [eax + 0x70] */
    const double t64 = (double)ldf(g + (uint32_t)(eax + 0x70u));
    /* 636d8f fstp dword ptr [esp + 0x44] */
    stf(g + (uint32_t)(esp + 0x44u), (float)t64);
    /* 636d93 fld dword ptr [eax + 0x74] */
    const double t65 = (double)ldf(g + (uint32_t)(eax + 0x74u));
    /* 636d96 lea eax, [esp + 0x40] */
    eax = (uint32_t)(esp + 0x40u);
    /* 636d9a fstp dword ptr [esp + 0x48] */
    stf(g + (uint32_t)(esp + 0x48u), (float)t65);
    /* 636d9e call 0x780720 (Wave 35A inline pure-C) */
    x[0] = w35_780720(g, eax, ecx, edx);
    /* 636da3 mov eax, dword ptr [0x1dea6c4] */
    eax = rd32(g + (uint32_t)(0x1dea6c4u));
    /* 636da8 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)x[0]);
    /* 636dac test eax, eax */
    const uint32_t t66 = (eax & eax);
    /* 636dae je 0x636df7 */
    if (t66 == 0) {
    fl_z = t66 == 0; fl_s = ((int32_t)t66 < 0);
    goto L_636df7;
    }
    fl_z = t66 == 0; fl_s = ((int32_t)t66 < 0);
    goto L_636db0;
    L_636c6f: COVX(0x636c6f);
    /* 636c6f mov byte ptr [esi + 0x3], 0x26 */
    g[(uint32_t)(esi + 0x3u)] = (u8)(0x26u);
    /* 636c73 jmp 0x636d45 */
    goto L_636d45;
    L_636c06: COVX(0x636c06);
    /* 636c06 mov ecx, dword ptr [eax + 0x14] */
    ecx = rd32(g + (uint32_t)(eax + 0x14u));
    /* 636c09 mov eax, dword ptr [ecx + 0x34] */
    eax = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 636c0c mov ecx, dword ptr [ebx + 0x38] */
    ecx = rd32(g + (uint32_t)(ebx + 0x38u));
    /* 636c0f mov edx, dword ptr [eax + 0x14] */
    edx = rd32(g + (uint32_t)(eax + 0x14u));
    /* 636c12 add eax, 0x14 */
    const uint32_t t67 = (uint32_t)(eax + 0x14u);
    eax = t67;
    /* 636c15 mov dword ptr [ecx + 0x48], edx */
    wr32(g + (uint32_t)(ecx + 0x48u), edx);
    /* 636c18 mov edx, dword ptr [eax + 0x4] */
    edx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 636c1b add ecx, 0x48 */
    const uint32_t t68 = (uint32_t)(ecx + 0x48u);
    ecx = t68;
    /* 636c1e mov dword ptr [ecx + 0x4], edx */
    wr32(g + (uint32_t)(ecx + 0x4u), edx);
    /* 636c21 mov edx, dword ptr [eax + 0x8] */
    edx = rd32(g + (uint32_t)(eax + 0x8u));
    /* 636c24 mov dword ptr [ecx + 0x8], edx */
    wr32(g + (uint32_t)(ecx + 0x8u), edx);
    /* 636c27 fld dword ptr [0x8af738] */
    const double t69 = (double)ldf(g + (uint32_t)(0x8af738u));
    /* 636c2d push ecx */
    const uint32_t t70 = ecx;
    esp -= 4; wr32(g + esp, t70);
    /* 636c2e fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t69);
    /* 636c31 push 0x2 */
    const uint32_t t71 = 0x2u;
    esp -= 4; wr32(g + esp, t71);
    /* 636c33 fld dword ptr [0xc5f0a4] */
    const double t72 = (double)ldf(g + (uint32_t)(0xc5f0a4u));
    /* 636c39 sub esp, 0x10 */
    const uint32_t t73 = (uint32_t)(esp - 0x10u);
    const uint32_t t74 = esp;
    esp = t73;
    /* 636c3c fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t72);
    /* 636c40 fld dword ptr [eax + 0x8] */
    const double t75 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 636c43 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t75);
    /* 636c47 fld dword ptr [eax + 0x4] */
    const double t76 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 636c4a fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t76);
    /* 636c4e fld dword ptr [eax] */
    const double t77 = (double)ldf(g + (uint32_t)(eax));
    /* 636c50 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t77);
    /* 636c53 call 0x6def70 */
    CALL(sub_6def70, 0x6def70u, 0x636c58u, 0, 0);
    /* 636c58 push 0x0 */
    const uint32_t t78 = 0x0u;
    esp -= 4; wr32(g + esp, t78);
    /* 636c5a push 0x0 */
    const uint32_t t79 = 0x0u;
    esp -= 4; wr32(g + esp, t79);
    /* 636c5c push 0x0 */
    const uint32_t t80 = 0x0u;
    esp -= 4; wr32(g + esp, t80);
    /* 636c5e mov esi, 0x1 */
    esi = 0x1u;
    /* 636c63 call 0x437260 */
    CALL(sub_437260, 0x437260u, 0x636c68u, 0, 0);
    /* 636c68 mov esi, dword ptr [esp + 0x34] */
    esi = rd32(g + (uint32_t)(esp + 0x34u));
    /* 636c6c add esp, 0x24 */
    const uint32_t t81 = (uint32_t)(esp + 0x24u);
    esp = t81;
    fl_z = t81 == 0; fl_s = ((int32_t)t81 < 0);
    goto L_636c6f;
    L_636df7: COVX(0x636df7);
    /* 636df7 fld dword ptr [esp + 0x14] */
    const double t82 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 636dfb fcomp qword ptr [0x9051d8] */
    const unsigned t83 = cmpcc(t82, ldd(g + (uint32_t)(0x9051d8u)));
    /* 636e01 fnstsw ax */
    ax_sw = swbase | t83 | (((top0 - 0u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 636e03 test ah, 0x5 */
    /* 636e06 jp 0x636e8c */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_636e8c;
    }
    goto L_636e0c;
    L_636db0: COVX(0x636db0);
    /* 636db0 lea ecx, [eax + 0x14] */
    ecx = (uint32_t)(eax + 0x14u);
    /* 636db3 lea edx, [esp + 0x20] */
    edx = (uint32_t)(esp + 0x20u);
    /* 636db7 lea eax, [esp + 0x40] */
    eax = (uint32_t)(esp + 0x40u);
    /* 636dbb call 0x780720 (Wave 35A inline pure-C) */
    x[0] = w35_780720(g, eax, ecx, edx);
    /* 636dc0 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)x[0]);
    /* 636dc4 fld dword ptr [esp + 0x14] */
    const double t84 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 636dc8 fld dword ptr [esp + 0x1c] */
    const double t85 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 636dcc fcom st(1) */
    const unsigned t86 = cmpcc(t85, t84);
    /* 636dce fnstsw ax */
    ax_sw = swbase | t86 | (((top0 - 2u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 636dd0 fstp st(1) */
    /* 636dd2 test ah, 0x5 */
    /* 636dd5 jp 0x636df5 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t85; x[0] = n0_; }
    goto L_636df5;
    }
    { const double n0_ = t85; x[0] = n0_; }
    goto L_636dd7;
    L_636e8c: COVX(0x636e8c);
    /* 636e8c fld dword ptr [esp + 0x14] */
    const double t87 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 636e90 fcomp qword ptr [0x905048] */
    const unsigned t88 = cmpcc(t87, ldd(g + (uint32_t)(0x905048u)));
    /* 636e96 fnstsw ax */
    ax_sw = swbase | t88 | (((top0 - 0u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 636e98 test ah, 0x5 */
    /* 636e9b jp 0x636fa5 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_636fa5;
    }
    goto L_636ea1;
    L_636e0c: COVX(0x636e0c);
    /* 636e0c mov edi, dword ptr [ebx + 0x38] */
    edi = rd32(g + (uint32_t)(ebx + 0x38u));
    /* 636e0f lea esi, [edi + 0x54] */
    esi = (uint32_t)(edi + 0x54u);
    /* 636e12 lea eax, [esp + 0x34] */
    eax = (uint32_t)(esp + 0x34u);
    /* 636e16 mov ecx, esi */
    ecx = esi;
    /* 636e18 call 0x77fbd0 */
    CALL(sub_77fbd0, 0x77fbd0u, 0x636e1du, 0, 1);
    /* 636e1d fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)x[0]);
    /* 636e21 add edi, 0x60 */
    const uint32_t t89 = (uint32_t)(edi + 0x60u);
    edi = t89;
    /* 636e24 lea eax, [esp + 0x34] */
    eax = (uint32_t)(esp + 0x34u);
    /* 636e28 mov ecx, edi */
    ecx = edi;
    /* 636e2a call 0x77fbd0 */
    CALL(sub_77fbd0, 0x77fbd0u, 0x636e2fu, 0, 1);
    /* 636e2f fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)x[0]);
    /* 636e33 fld dword ptr [esp + 0x1c] */
    const double t90 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 636e37 mov ebx, dword ptr [ebx + 0x38] */
    ebx = rd32(g + (uint32_t)(ebx + 0x38u));
    /* 636e3a fadd dword ptr [esp + 0x18] */
    const double t91 = R(t90 + (double)ldf(g + (uint32_t)(esp + 0x18u)));
    /* 636e3e lea eax, [ebx + 0x60] */
    eax = (uint32_t)(ebx + 0x60u);
    /* 636e41 lea ecx, [ebx + 0x54] */
    ecx = (uint32_t)(ebx + 0x54u);
    /* 636e44 fstp qword ptr [esp + 0x20] */
    std_(g + (uint32_t)(esp + 0x20u), t91);
    /* 636e48 call 0x77fbd0 */
    CALL(sub_77fbd0, 0x77fbd0u, 0x636e4du, 0, 1);
    /* 636e4d fcomp qword ptr [esp + 0x20] */
    const unsigned t92 = cmpcc(x[0], ldd(g + (uint32_t)(esp + 0x20u)));
    /* 636e51 mov ebx, dword ptr [esp + 0x10] */
    ebx = rd32(g + (uint32_t)(esp + 0x10u));
    /* 636e55 push 0xa */
    const uint32_t t93 = 0xau;
    esp -= 4; wr32(g + esp, t93);
    /* 636e57 push 0x0 */
    const uint32_t t94 = 0x0u;
    esp -= 4; wr32(g + esp, t94);
    /* 636e59 push 0x1 */
    const uint32_t t95 = 0x1u;
    esp -= 4; wr32(g + esp, t95);
    /* 636e5b fnstsw ax */
    ax_sw = swbase | t92 | (((top0 - 0u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 636e5d test ah, 0x5 */
    /* 636e60 jp 0x636e77 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_636e77;
    }
    goto L_636e62;
    L_636df5: COVX(0x636df5);
    /* 636df5 fstp st(0) */
    goto L_636df7;
    L_636dd7: COVX(0x636dd7);
    /* 636dd7 mov ecx, dword ptr [esp + 0x20] */
    ecx = rd32(g + (uint32_t)(esp + 0x20u));
    /* 636ddb fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)x[0]);
    /* 636ddf mov edx, dword ptr [esp + 0x24] */
    edx = rd32(g + (uint32_t)(esp + 0x24u));
    /* 636de3 mov eax, dword ptr [esp + 0x28] */
    eax = rd32(g + (uint32_t)(esp + 0x28u));
    /* 636de7 mov dword ptr [esp + 0x34], ecx */
    wr32(g + (uint32_t)(esp + 0x34u), ecx);
    /* 636deb mov dword ptr [esp + 0x38], edx */
    wr32(g + (uint32_t)(esp + 0x38u), edx);
    /* 636def mov dword ptr [esp + 0x3c], eax */
    wr32(g + (uint32_t)(esp + 0x3cu), eax);
    /* 636df3 jmp 0x636df7 */
    goto L_636df7;
    L_636fa5: COVX(0x636fa5);
    /* 636fa5 mov ebx, dword ptr [ebx + 0xc] */
    ebx = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 636fa8 test ebx, ebx */
    const uint32_t t96 = (ebx & ebx);
    /* 636faa je 0x636fb3 */
    if (t96 == 0) {
    fl_z = t96 == 0; fl_s = ((int32_t)t96 < 0);
    goto L_636fb3;
    }
    fl_z = t96 == 0; fl_s = ((int32_t)t96 < 0);
    goto L_636fac;
    L_636ea1: COVX(0x636ea1);
    /* 636ea1 cmp dword ptr [ebx + 0xc], 0x0 */
    const uint32_t t97 = rd32(g + (uint32_t)(ebx + 0xcu));
    const uint32_t t98 = 0x0u;
    /* 636ea5 jne 0x636eba */
    if (t97 != t98) {
    fl_z = (uint32_t)t97 == (uint32_t)t98; fl_s = ((int32_t)(uint32_t)(t97 - t98) < 0);
    goto L_636eba;
    }
    fl_z = (uint32_t)t97 == (uint32_t)t98; fl_s = ((int32_t)(uint32_t)(t97 - t98) < 0);
    goto L_636ea7;
    L_636e77: COVX(0x636e77);
    /* 636e77 lea esi, [esp + 0x40] */
    esi = (uint32_t)(esp + 0x40u);
    goto L_636e7b;
    L_636e62: COVX(0x636e62);
    /* 636e62 fld dword ptr [esp + 0x24] */
    const double t99 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 636e66 fld dword ptr [esp + 0x28] */
    const double t100 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 636e6a fcompp  */
    const unsigned t101 = cmpcc(t100, t99);
    /* 636e6c fnstsw ax */
    ax_sw = swbase | t101 | (((top0 - 0u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 636e6e test ah, 0x5 */
    /* 636e71 jp 0x636e7b */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_636e7b;
    }
    goto L_636e73;
    L_636fac: COVX(0x636fac);
    /* 636fac mov dword ptr [ebx + 0x10], 0x46f720 */
    wr32(g + (uint32_t)(ebx + 0x10u), 0x46f720u);
    goto L_636fb3;
    L_636eba: COVX(0x636eba);
    /* 636eba mov eax, dword ptr [ebx + 0xc] */
    eax = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 636ebd test eax, eax */
    const uint32_t t102 = (eax & eax);
    /* 636ebf je 0x636fb3 */
    if (t102 == 0) {
    fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
    goto L_636fb3;
    }
    fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
    goto L_636ec5;
    L_636ea7: COVX(0x636ea7);
    /* 636ea7 push 0x1 */
    const uint32_t t103 = 0x1u;
    esp -= 4; wr32(g + esp, t103);
    /* 636ea9 push 0x3 */
    const uint32_t t104 = 0x3u;
    esp -= 4; wr32(g + esp, t104);
    /* 636eab push 0xe7e6d0 */
    const uint32_t t105 = 0xe7e6d0u;
    esp -= 4; wr32(g + esp, t105);
    /* 636eb0 mov eax, ebx */
    eax = ebx;
    /* 636eb2 call 0x6ba760 */
    CALL(sub_6ba760, 0x6ba760u, 0x636eb7u, 0, 0);
    /* 636eb7 add esp, 0xc */
    const uint32_t t106 = (uint32_t)(esp + 0xcu);
    esp = t106;
    fl_z = t106 == 0; fl_s = ((int32_t)t106 < 0);
    goto L_636eba;
    L_636e7b: COVX(0x636e7b);
    /* 636e7b xor edi, edi */
    edi = 0u;
    /* 636e7d call 0x437590 */
    CALL(sub_437590, 0x437590u, 0x636e82u, 0, 0);
    /* 636e82 mov ebx, dword ptr [ebp + 0x8] */
    ebx = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 636e85 mov esi, dword ptr [esp + 0x1c] */
    esi = rd32(g + (uint32_t)(esp + 0x1cu));
    /* 636e89 add esp, 0xc */
    const uint32_t t107 = (uint32_t)(esp + 0xcu);
    esp = t107;
    fl_z = t107 == 0; fl_s = ((int32_t)t107 < 0);
    goto L_636e8c;
    L_636e73: COVX(0x636e73);
    /* 636e73 mov esi, edi */
    esi = edi;
    /* 636e75 jmp 0x636e7b */
    goto L_636e7b;
    L_636ec5: COVX(0x636ec5);
    /* 636ec5 mov ecx, dword ptr [eax + 0x34] */
    ecx = rd32(g + (uint32_t)(eax + 0x34u));
    /* 636ec8 cmp dword ptr [ecx + 0x2c], 0x0 */
    const uint32_t t108 = rd32(g + (uint32_t)(ecx + 0x2cu));
    const uint32_t t109 = 0x0u;
    /* 636ecc je 0x636fb3 */
    if (t108 == t109) {
    fl_z = (uint32_t)t108 == (uint32_t)t109; fl_s = ((int32_t)(uint32_t)(t108 - t109) < 0);
    goto L_636fb3;
    }
    fl_z = (uint32_t)t108 == (uint32_t)t109; fl_s = ((int32_t)(uint32_t)(t108 - t109) < 0);
    goto L_636ed2;
    L_636ed2: COVX(0x636ed2);
    /* 636ed2 mov eax, dword ptr [ebx + 0x38] */
    eax = rd32(g + (uint32_t)(ebx + 0x38u));
    /* 636ed5 mov edx, dword ptr [eax + 0x6c] */
    edx = rd32(g + (uint32_t)(eax + 0x6cu));
    /* 636ed8 mov dword ptr [ecx + 0x14], edx */
    wr32(g + (uint32_t)(ecx + 0x14u), edx);
    /* 636edb mov edx, dword ptr [eax + 0x70] */
    edx = rd32(g + (uint32_t)(eax + 0x70u));
    /* 636ede mov dword ptr [ecx + 0x18], edx */
    wr32(g + (uint32_t)(ecx + 0x18u), edx);
    /* 636ee1 add ecx, 0x14 */
    const uint32_t t110 = (uint32_t)(ecx + 0x14u);
    ecx = t110;
    /* 636ee4 add eax, 0x6c */
    const uint32_t t111 = (uint32_t)(eax + 0x6cu);
    eax = t111;
    /* 636ee7 mov eax, dword ptr [eax + 0x8] */
    eax = rd32(g + (uint32_t)(eax + 0x8u));
    /* 636eea mov dword ptr [ecx + 0x8], eax */
    wr32(g + (uint32_t)(ecx + 0x8u), eax);
    /* 636eed mov ecx, dword ptr [ebx + 0xc] */
    ecx = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 636ef0 mov edx, dword ptr [ecx + 0x34] */
    edx = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 636ef3 mov eax, dword ptr [esi + 0xc] */
    eax = rd32(g + (uint32_t)(esi + 0xcu));
    /* 636ef6 mov dword ptr [edx + 0xc], eax */
    wr32(g + (uint32_t)(edx + 0xcu), eax);
    /* 636ef9 mov ecx, dword ptr [ebx + 0xc] */
    ecx = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 636efc mov edx, dword ptr [ecx + 0x34] */
    edx = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 636eff mov eax, dword ptr [esi + 0x10] */
    eax = rd32(g + (uint32_t)(esi + 0x10u));
    /* 636f02 mov dword ptr [edx + 0x10], eax */
    wr32(g + (uint32_t)(edx + 0x10u), eax);
    /* 636f05 mov ecx, dword ptr [ebx + 0xc] */
    ecx = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 636f08 mov edx, dword ptr [ecx + 0x34] */
    edx = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 636f0b mov dword ptr [edx + 0x8], 0x0 */
    wr32(g + (uint32_t)(edx + 0x8u), 0x0u);
    /* 636f12 mov ecx, dword ptr [ebx + 0xc] */
    ecx = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 636f15 mov edx, dword ptr [ecx + 0x34] */
    edx = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 636f18 mov ecx, dword ptr [edx + 0x2c] */
    ecx = rd32(g + (uint32_t)(edx + 0x2cu));
    /* 636f1b mov ecx, dword ptr [ecx + 0xc] */
    ecx = rd32(g + (uint32_t)(ecx + 0xcu));
    /* 636f1e mov eax, dword ptr [ebx + 0x38] */
    eax = rd32(g + (uint32_t)(ebx + 0x38u));
    /* 636f21 mov edx, dword ptr [eax + 0x30] */
    edx = rd32(g + (uint32_t)(eax + 0x30u));
    /* 636f24 mov dword ptr [ecx + 0x8], edx */
    wr32(g + (uint32_t)(ecx + 0x8u), edx);
    /* 636f27 mov edx, dword ptr [eax + 0x34] */
    edx = rd32(g + (uint32_t)(eax + 0x34u));
    /* 636f2a mov dword ptr [ecx + 0xc], edx */
    wr32(g + (uint32_t)(ecx + 0xcu), edx);
    /* 636f2d add eax, 0x30 */
    const uint32_t t112 = (uint32_t)(eax + 0x30u);
    eax = t112;
    /* 636f30 mov eax, dword ptr [eax + 0x8] */
    eax = rd32(g + (uint32_t)(eax + 0x8u));
    /* 636f33 add ecx, 0x8 */
    const uint32_t t113 = (uint32_t)(ecx + 0x8u);
    ecx = t113;
    /* 636f36 mov dword ptr [ecx + 0x8], eax */
    wr32(g + (uint32_t)(ecx + 0x8u), eax);
    /* 636f39 mov ecx, dword ptr [ebx + 0xc] */
    ecx = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 636f3c mov edx, dword ptr [ecx + 0x34] */
    edx = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 636f3f mov ecx, dword ptr [edx + 0x2c] */
    ecx = rd32(g + (uint32_t)(edx + 0x2cu));
    /* 636f42 mov ecx, dword ptr [ecx + 0xc] */
    ecx = rd32(g + (uint32_t)(ecx + 0xcu));
    /* 636f45 mov eax, dword ptr [ebx + 0x38] */
    eax = rd32(g + (uint32_t)(ebx + 0x38u));
    /* 636f48 mov edx, dword ptr [eax + 0x3c] */
    edx = rd32(g + (uint32_t)(eax + 0x3cu));
    /* 636f4b add eax, 0x3c */
    const uint32_t t114 = (uint32_t)(eax + 0x3cu);
    eax = t114;
    /* 636f4e add ecx, 0x38 */
    const uint32_t t115 = (uint32_t)(ecx + 0x38u);
    ecx = t115;
    /* 636f51 mov dword ptr [ecx], edx */
    wr32(g + (uint32_t)(ecx), edx);
    /* 636f53 mov edx, dword ptr [eax + 0x4] */
    edx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 636f56 mov dword ptr [ecx + 0x4], edx */
    wr32(g + (uint32_t)(ecx + 0x4u), edx);
    /* 636f59 mov eax, dword ptr [eax + 0x8] */
    eax = rd32(g + (uint32_t)(eax + 0x8u));
    /* 636f5c mov dword ptr [ecx + 0x8], eax */
    wr32(g + (uint32_t)(ecx + 0x8u), eax);
    /* 636f5f mov ecx, dword ptr [ebx + 0x38] */
    ecx = rd32(g + (uint32_t)(ebx + 0x38u));
    /* 636f62 lea eax, [ecx + 0x3c] */
    eax = (uint32_t)(ecx + 0x3cu);
    /* 636f65 add ecx, 0x30 */
    const uint32_t t116 = (uint32_t)(ecx + 0x30u);
    ecx = t116;
    /* 636f68 call 0x77fbd0 */
    CALL(sub_77fbd0, 0x77fbd0u, 0x636f6du, 0, 1);
    /* 636f6d fmul qword ptr [0x904e98] */
    const double t117 = R(x[0] * ldd(g + (uint32_t)(0x904e98u)));
    /* 636f73 mov ecx, dword ptr [ebx + 0xc] */
    ecx = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 636f76 mov edx, dword ptr [ecx + 0x34] */
    edx = rd32(g + (uint32_t)(ecx + 0x34u));
    /* 636f79 mov eax, dword ptr [edx + 0x2c] */
    eax = rd32(g + (uint32_t)(edx + 0x2cu));
    /* 636f7c fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t117);
    /* 636f80 mov ecx, dword ptr [eax + 0xc] */
    ecx = rd32(g + (uint32_t)(eax + 0xcu));
    /* 636f83 fld dword ptr [esp + 0x1c] */
    const double t118 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 636f87 fstp dword ptr [ecx + 0x78] */
    stf(g + (uint32_t)(ecx + 0x78u), (float)t118);
    /* 636f8a mov edx, dword ptr [ebx + 0xc] */
    edx = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 636f8d mov eax, dword ptr [edx + 0x34] */
    eax = rd32(g + (uint32_t)(edx + 0x34u));
    /* 636f90 mov ecx, dword ptr [eax + 0x2c] */
    ecx = rd32(g + (uint32_t)(eax + 0x2cu));
    /* 636f93 mov eax, dword ptr [ecx + 0x9c] */
    eax = rd32(g + (uint32_t)(ecx + 0x9cu));
    /* 636f99 call 0x486240 */
    CALL(sub_486240, 0x486240u, 0x636f9eu, 0, 0);
    /* 636f9e pop edi */
    const uint32_t t119 = rd32(g + esp);
    esp += 4;
    edi = t119;
    /* 636f9f pop esi */
    const uint32_t t120 = rd32(g + esp);
    esp += 4;
    esi = t120;
    /* 636fa0 pop ebx */
    const uint32_t t121 = rd32(g + esp);
    esp += 4;
    ebx = t121;
    /* 636fa1 mov esp, ebp */
    esp = ebp;
    /* 636fa3 pop ebp */
    const uint32_t t122 = rd32(g + esp);
    esp += 4;
    ebp = t122;
    /* 636fa4 ret  */
    esp += 4;
    goto out;

out:
    X86C_EPILOGUE
}
void *sub_636b90(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x636B90U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_636b90(s, g, SELF, 1); else body_636b90(s, g, SELF, 0);
    return memory;
}

static inline __attribute__((always_inline)) void body_5dd5b0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_5dd5b0: COVX(0x5dd5b0);
    /* 5dd5b0 push ebp */
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    /* 5dd5b1 mov ebp, esp */
    ebp = esp;
    /* 5dd5b3 and esp, -0x8 */
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    /* 5dd5b6 mov al, byte ptr [0x174affd] */
    eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
    /* 5dd5bb mov ecx, dword ptr [0x1dd92a0] */
    ecx = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 5dd5c1 sub esp, 0x18 */
    const uint32_t t2 = (uint32_t)(esp - 0x18u);
    const uint32_t t3 = esp;
    esp = t2;
    /* 5dd5c4 push ebx */
    const uint32_t t4 = ebx;
    esp -= 4; wr32(g + esp, t4);
    /* 5dd5c5 push ebp */
    const uint32_t t5 = ebp;
    esp -= 4; wr32(g + esp, t5);
    /* 5dd5c6 push esi */
    const uint32_t t6 = esi;
    esp -= 4; wr32(g + esp, t6);
    /* 5dd5c7 push edi */
    const uint32_t t7 = edi;
    esp -= 4; wr32(g + esp, t7);
    /* 5dd5c8 cmp al, 0x1 */
    const uint32_t t8 = ((eax >> 0) & 0xFFu);
    const uint32_t t9 = 0x1u;
    /* 5dd5ca jne 0x5dd5d0 */
    if ((uint8_t)t8 != (uint8_t)t9) {
    fl_z = (uint8_t)t8 == (uint8_t)t9; fl_s = ((int8_t)(uint8_t)(t8 - t9) < 0);
    goto L_5dd5d0;
    }
    fl_z = (uint8_t)t8 == (uint8_t)t9; fl_s = ((int8_t)(uint8_t)(t8 - t9) < 0);
    goto L_5dd5cc;
    L_5dd5d0: COVX(0x5dd5d0);
    /* 5dd5d0 cmp al, 0x2 */
    const uint32_t t10 = ((eax >> 0) & 0xFFu);
    const uint32_t t11 = 0x2u;
    /* 5dd5d2 jne 0x5dd5d9 */
    if ((uint8_t)t10 != (uint8_t)t11) {
    fl_z = (uint8_t)t10 == (uint8_t)t11; fl_s = ((int8_t)(uint8_t)(t10 - t11) < 0);
    goto L_5dd5d9;
    }
    fl_z = (uint8_t)t10 == (uint8_t)t11; fl_s = ((int8_t)(uint8_t)(t10 - t11) < 0);
    goto L_5dd5d4;
    L_5dd5cc: COVX(0x5dd5cc);
    /* 5dd5cc test ecx, ecx */
    const uint32_t t12 = (ecx & ecx);
    /* 5dd5ce jmp 0x5dd5db */
    fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
    goto L_5dd5db;
    L_5dd5d9: COVX(0x5dd5d9);
    /* 5dd5d9 cmp al, 0x3 */
    const uint32_t t13 = ((eax >> 0) & 0xFFu);
    const uint32_t t14 = 0x3u;
    fl_z = (uint8_t)t13 == (uint8_t)t14; fl_s = ((int8_t)(uint8_t)(t13 - t14) < 0);
    goto L_5dd5db;
    L_5dd5d4: COVX(0x5dd5d4);
    /* 5dd5d4 cmp ecx, 0x1 */
    const uint32_t t15 = ecx;
    const uint32_t t16 = 0x1u;
    /* 5dd5d7 jmp 0x5dd5db */
    fl_z = (uint32_t)t15 == (uint32_t)t16; fl_s = ((int32_t)(uint32_t)(t15 - t16) < 0);
    goto L_5dd5db;
    L_5dd5db: COVX(0x5dd5db);
    /* 5dd5db je 0x5dd839 */
    if (fl_z) {
    goto L_5dd839;
    }
    goto L_5dd5e1;
    L_5dd839: COVX(0x5dd839);
    /* 5dd839 pop edi */
    const uint32_t t17 = rd32(g + esp);
    esp += 4;
    edi = t17;
    /* 5dd83a pop esi */
    const uint32_t t18 = rd32(g + esp);
    esp += 4;
    esi = t18;
    /* 5dd83b pop ebp */
    const uint32_t t19 = rd32(g + esp);
    esp += 4;
    ebp = t19;
    /* 5dd83c pop ebx */
    const uint32_t t20 = rd32(g + esp);
    esp += 4;
    ebx = t20;
    /* 5dd83d mov esp, ebp */
    esp = ebp;
    /* 5dd83f pop ebp */
    const uint32_t t21 = rd32(g + esp);
    esp += 4;
    ebp = t21;
    /* 5dd840 ret  */
    esp += 4;
    goto out;
    L_5dd5e1: COVX(0x5dd5e1);
    /* 5dd5e1 mov eax, dword ptr [4*ecx + 0x1dd92b0] */
    eax = rd32(g + (uint32_t)(4*ecx + 0x1dd92b0u));
    /* 5dd5e8 fld dword ptr [eax] */
    const double t22 = (double)ldf(g + (uint32_t)(eax));
    /* 5dd5ea fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t22);
    /* 5dd5ee fld dword ptr [eax + 0x4] */
    const double t23 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 5dd5f1 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t23);
    /* 5dd5f5 fld dword ptr [eax + 0x8] */
    const double t24 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 5dd5f8 mov eax, dword ptr [0x1a557fc] */
    eax = rd32(g + (uint32_t)(0x1a557fcu));
    /* 5dd5fd lea edx, [eax + 0x30] */
    edx = (uint32_t)(eax + 0x30u);
    /* 5dd600 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t24);
    /* 5dd604 cmp edx, dword ptr [0x2670588] */
    const uint32_t t25 = edx;
    const uint32_t t26 = rd32(g + (uint32_t)(0x2670588u));
    /* 5dd60a ja 0x5dd61e */
    if (t25 > t26) {
    fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
    goto L_5dd61e;
    }
    fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
    goto L_5dd60c;
    L_5dd61e: COVX(0x5dd61e);
    /* 5dd61e fld dword ptr [esp + 0x24] */
    const double t27 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 5dd622 sub esp, 0xc */
    const uint32_t t28 = (uint32_t)(esp - 0xcu);
    const uint32_t t29 = esp;
    esp = t28;
    /* 5dd625 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t27);
    /* 5dd629 fld dword ptr [esp + 0x2c] */
    const double t30 = (double)ldf(g + (uint32_t)(esp + 0x2cu));
    /* 5dd62d fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t30);
    /* 5dd631 fld dword ptr [esp + 0x28] */
    const double t31 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 5dd635 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t31);
    /* 5dd638 call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x5dd63du, 0, 0);
    /* 5dd63d mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 5dd642 add esp, 0xc */
    const uint32_t t32 = (uint32_t)(esp + 0xcu);
    esp = t32;
    /* 5dd645 push 0x10dc390 */
    const uint32_t t33 = 0x10dc390u;
    esp -= 4; wr32(g + esp, t33);
    /* 5dd64a mov dword ptr [eax + 0x20], 0x10db394 */
    wr32(g + (uint32_t)(eax + 0x20u), 0x10db394u);
    /* 5dd651 call 0x42b530 */
    CALL(sub_42b530, 0x42b530u, 0x5dd656u, 0, 0);
    /* 5dd656 add esp, 0x4 */
    const uint32_t t34 = (uint32_t)(esp + 0x4u);
    esp = t34;
    /* 5dd659 mov byte ptr [0x25effcc], 0x1 */
    g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
    /* 5dd660 call 0x42a870 */
    CALL(sub_42a870, 0x42a870u, 0x5dd665u, 0, 0);
    /* 5dd665 mov esi, dword ptr [0x1a557fc] */
    esi = rd32(g + (uint32_t)(0x1a557fcu));
    /* 5dd66b mov ebx, dword ptr [0x267053c] */
    ebx = rd32(g + (uint32_t)(0x267053cu));
    /* 5dd671 lea eax, [esi - 0x30] */
    eax = (uint32_t)(esi + 0xffffffd0u);
    /* 5dd674 mov dword ptr [0x25efee0], 0x1 */
    wr32(g + (uint32_t)(0x25efee0u), 0x1u);
    /* 5dd67e cmp eax, ebx */
    const uint32_t t35 = eax;
    const uint32_t t36 = ebx;
    /* 5dd680 jb 0x5dd68a */
    if (t35 < t36) {
    fl_z = (uint32_t)t35 == (uint32_t)t36; fl_s = ((int32_t)(uint32_t)(t35 - t36) < 0);
    goto L_5dd68a;
    }
    fl_z = (uint32_t)t35 == (uint32_t)t36; fl_s = ((int32_t)(uint32_t)(t35 - t36) < 0);
    goto L_5dd682;
    L_5dd60c: COVX(0x5dd60c);
    /* 5dd60c mov esi, eax */
    esi = eax;
    /* 5dd60e mov ecx, 0xc */
    ecx = 0xcu;
    /* 5dd613 mov edi, edx */
    edi = edx;
    /* 5dd615 mov eax, edx */
    eax = edx;
    /* 5dd617 rep movsd dword ptr es:[edi], dword ptr [esi] */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 5dd619 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    goto L_5dd61e;
    L_5dd68a: COVX(0x5dd68a);
    /* 5dd68a lea eax, [esi + 0x30] */
    eax = (uint32_t)(esi + 0x30u);
    /* 5dd68d cmp eax, dword ptr [0x2670588] */
    const uint32_t t37 = eax;
    const uint32_t t38 = rd32(g + (uint32_t)(0x2670588u));
    /* 5dd693 ja 0x5dd6a6 */
    if (t37 > t38) {
    fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
    goto L_5dd6a6;
    }
    fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
    goto L_5dd695;
    L_5dd682: COVX(0x5dd682);
    /* 5dd682 mov esi, eax */
    esi = eax;
    /* 5dd684 mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    goto L_5dd68a;
    L_5dd6a6: COVX(0x5dd6a6);
    /* 5dd6a6 mov edi, 0x10df0d4 */
    edi = 0x10df0d4u;
    /* 5dd6ab mov ebp, 0x10df08c */
    ebp = 0x10df08cu;
    /* 5dd6b0 mov dword ptr [esp + 0x10], edi */
    wr32(g + (uint32_t)(esp + 0x10u), edi);
    /* 5dd6b4 mov dword ptr [esp + 0x14], 0x5 */
    wr32(g + (uint32_t)(esp + 0x14u), 0x5u);
    /* 5dd6bc lea esp, [esp] */
    esp = (uint32_t)(esp);
    goto L_5dd6c0;
    L_5dd695: COVX(0x5dd695);
    /* 5dd695 mov ecx, 0xc */
    ecx = 0xcu;
    /* 5dd69a mov edi, eax */
    edi = eax;
    /* 5dd69c rep movsd dword ptr es:[edi], dword ptr [esi] */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 5dd69e mov esi, eax */
    esi = eax;
    /* 5dd6a0 mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    goto L_5dd6a6;
    L_5dd6c0: COVX(0x5dd6c0);
    /* 5dd6c0 mov edx, dword ptr [ebp + 0x4] */
    edx = rd32(g + (uint32_t)(ebp + 0x4u));
    /* 5dd6c3 mov ecx, dword ptr [ebp] */
    ecx = rd32(g + (uint32_t)(ebp));
    /* 5dd6c6 mov eax, dword ptr [ebp + 0x8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 5dd6c9 mov dword ptr [esp + 0x20], edx */
    wr32(g + (uint32_t)(esp + 0x20u), edx);
    /* 5dd6cd lea edx, [esp + 0x1c] */
    edx = (uint32_t)(esp + 0x1cu);
    /* 5dd6d1 mov dword ptr [esp + 0x1c], ecx */
    wr32(g + (uint32_t)(esp + 0x1cu), ecx);
    /* 5dd6d5 mov dword ptr [esp + 0x24], eax */
    wr32(g + (uint32_t)(esp + 0x24u), eax);
    /* 5dd6d9 push 0x0 */
    const uint32_t t39 = 0x0u;
    esp -= 4; wr32(g + esp, t39);
    /* 5dd6db mov ecx, edx */
    ecx = edx;
    /* 5dd6dd mov eax, esi */
    eax = esi;
    /* 5dd6df call 0x426cc0 */
    CALL(sub_426cc0, 0x426cc0u, 0x5dd6e4u, 0, 0);
    /* 5dd6e4 fld dword ptr [esp + 0x28] */
    const double t40 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 5dd6e8 fchs  */
    const double t41 = -t40;
    /* 5dd6ea add esp, 0x4 */
    const uint32_t t42 = (uint32_t)(esp + 0x4u);
    esp = t42;
    /* 5dd6ed fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t41);
    /* 5dd6f1 fld dword ptr [0xc712c0] */
    const double t43 = (double)ldf(g + (uint32_t)(0xc712c0u));
    /* 5dd6f7 fld dword ptr [esp + 0x18] */
    const double t44 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 5dd6fb fcom st(1) */
    const unsigned t45 = cmpcc(t44, t43);
    /* 5dd6fd fnstsw ax */
    ax_sw = swbase | t45 | (((top0 - 2u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 5dd6ff fstp st(1) */
    /* 5dd701 test ah, 0x41 */
    /* 5dd704 jne 0x5dd80c */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t44; x[0] = n0_; }
    goto L_5dd80c;
    }
    { const double n0_ = t44; x[0] = n0_; }
    goto L_5dd70a;
    L_5dd80c: COVX(0x5dd80c);
    /* 5dd80c fstp st(0) */
    goto L_5dd80e;
    L_5dd70a: COVX(0x5dd70a);
    /* 5dd70a fcomp dword ptr [0x1650f3c] */
    const unsigned t46 = cmpcc(x[0], (double)ldf(g + (uint32_t)(0x1650f3cu)));
    /* 5dd710 fnstsw ax */
    ax_sw = swbase | t46 | (((top0 - 0u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 5dd712 test ah, 0x5 */
    /* 5dd715 jp 0x5dd80e */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_5dd80e;
    }
    goto L_5dd71b;
    L_5dd80e: COVX(0x5dd80e);
    /* 5dd80e add edi, 0x10 */
    const uint32_t t47 = (uint32_t)(edi + 0x10u);
    edi = t47;
    /* 5dd811 add ebp, 0xc */
    const uint32_t t48 = (uint32_t)(ebp + 0xcu);
    ebp = t48;
    /* 5dd814 sub dword ptr [esp + 0x14], 0x1 */
    const uint32_t t49 = (uint32_t)(rd32(g + (uint32_t)(esp + 0x14u)) - 0x1u);
    const uint32_t t50 = rd32(g + (uint32_t)(esp + 0x14u));
    wr32(g + (uint32_t)(esp + 0x14u), t49);
    /* 5dd819 mov dword ptr [esp + 0x10], edi */
    wr32(g + (uint32_t)(esp + 0x10u), edi);
    /* 5dd81d jne 0x5dd6c0 */
    if (t49 != 0) {
    fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
    goto L_5dd6c0;
    }
    fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
    goto L_5dd823;
    L_5dd71b: COVX(0x5dd71b);
    /* 5dd71b mov ecx, dword ptr [edi - 0xc] */
    ecx = rd32(g + (uint32_t)(edi + 0xfffffff4u));
    /* 5dd71e mov edx, dword ptr [0x2670544] */
    edx = rd32(g + (uint32_t)(0x2670544u));
    /* 5dd724 mov dword ptr [edx + 0x20], ecx */
    wr32(g + (uint32_t)(edx + 0x20u), ecx);
    /* 5dd727 fld dword ptr [ebp + 0x8] */
    const double t51 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 5dd72a sub esp, 0xc */
    const uint32_t t52 = (uint32_t)(esp - 0xcu);
    const uint32_t t53 = esp;
    esp = t52;
    /* 5dd72d fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t51);
    /* 5dd731 mov eax, esi */
    eax = esi;
    /* 5dd733 fld dword ptr [ebp + 0x4] */
    const double t54 = (double)ldf(g + (uint32_t)(ebp + 0x4u));
    /* 5dd736 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t54);
    /* 5dd73a fld dword ptr [ebp] */
    const double t55 = (double)ldf(g + (uint32_t)(ebp));
    /* 5dd73d fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t55);
    /* 5dd740 call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x5dd745u, 0, 0);
    /* 5dd745 fld dword ptr [0x8af004] */
    const double t56 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 5dd74b fst dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t56);
    /* 5dd74f fld1  */
    /* 5dd751 fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)1.0);
    /* 5dd755 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t56);
    /* 5dd758 call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x5dd75du, 0, 0);
    /* 5dd75d add esp, 0xc */
    const uint32_t t57 = (uint32_t)(esp + 0xcu);
    esp = t57;
    /* 5dd760 push 0xffffc000 */
    const uint32_t t58 = 0xffffc000u;
    esp -= 4; wr32(g + esp, t58);
    /* 5dd765 mov ebx, esi */
    ebx = esi;
    /* 5dd767 call 0x4275b0 */
    CALL(sub_4275b0, 0x4275b0u, 0x5dd76cu, 0, 0);
    /* 5dd76c mov eax, dword ptr [edi - 0x8] */
    eax = rd32(g + (uint32_t)(edi + 0xfffffff8u));
    /* 5dd76f mov ebx, dword ptr [eax + 0x4] */
    ebx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 5dd772 add esp, 0x4 */
    const uint32_t t59 = (uint32_t)(esp + 0x4u);
    esp = t59;
    /* 5dd775 call 0x42b5a0 */
    CALL(sub_42b5a0, 0x42b5a0u, 0x5dd77au, 0, 0);
    /* 5dd77a mov eax, dword ptr [edi] */
    eax = rd32(g + (uint32_t)(edi));
    /* 5dd77c fld dword ptr [eax + 0x10] */
    const double t60 = (double)ldf(g + (uint32_t)(eax + 0x10u));
    /* 5dd77f add eax, 0x8 */
    const uint32_t t61 = (uint32_t)(eax + 0x8u);
    eax = t61;
    /* 5dd782 sub esp, 0xc */
    const uint32_t t62 = (uint32_t)(esp - 0xcu);
    const uint32_t t63 = esp;
    esp = t62;
    /* 5dd785 fstp dword ptr [esp + 0x8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t60);
    /* 5dd789 fld dword ptr [eax + 0x4] */
    const double t64 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 5dd78c fstp dword ptr [esp + 0x4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t64);
    /* 5dd790 fld dword ptr [eax] */
    const double t65 = (double)ldf(g + (uint32_t)(eax));
    /* 5dd792 mov eax, dword ptr [0x1a557fc] */
    eax = rd32(g + (uint32_t)(0x1a557fcu));
    /* 5dd797 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t65);
    /* 5dd79a call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x5dd79fu, 0, 0);
    /* 5dd79f mov ecx, dword ptr [0x1dd92a0] */
    ecx = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 5dd7a5 mov edx, dword ptr [4*ecx + 0x1dd92b0] */
    edx = rd32(g + (uint32_t)(4*ecx + 0x1dd92b0u));
    /* 5dd7ac mov ecx, dword ptr [edx + 0x10] */
    ecx = rd32(g + (uint32_t)(edx + 0x10u));
    /* 5dd7af add esp, 0xc */
    const uint32_t t66 = (uint32_t)(esp + 0xcu);
    esp = t66;
    /* 5dd7b2 add ecx, 0x4000 */
    const uint32_t t67 = (uint32_t)(ecx + 0x4000u);
    ecx = t67;
    /* 5dd7b8 je 0x5dd7c5 */
    if (t67 == 0) {
    fl_z = t67 == 0; fl_s = ((int32_t)t67 < 0);
    goto L_5dd7c5;
    }
    fl_z = t67 == 0; fl_s = ((int32_t)t67 < 0);
    goto L_5dd7ba;
    L_5dd823: COVX(0x5dd823);
    /* 5dd823 lea eax, [esi - 0x30] */
    eax = (uint32_t)(esi + 0xffffffd0u);
    /* 5dd826 mov dword ptr [0x25efee0], 0x3 */
    wr32(g + (uint32_t)(0x25efee0u), 0x3u);
    /* 5dd830 cmp eax, ebx */
    const uint32_t t68 = eax;
    const uint32_t t69 = ebx;
    /* 5dd832 jb 0x5dd839 */
    if (t68 < t69) {
    fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
    goto L_5dd839;
    }
    fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
    goto L_5dd834;
    L_5dd7c5: COVX(0x5dd7c5);
    /* 5dd7c5 mov eax, dword ptr [edi] */
    eax = rd32(g + (uint32_t)(edi));
    /* 5dd7c7 mov ebx, dword ptr [eax + 0x4] */
    ebx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 5dd7ca call 0x42b5a0 */
    CALL(sub_42b5a0, 0x42b5a0u, 0x5dd7cfu, 0, 0);
    /* 5dd7cf mov esi, dword ptr [0x1a557fc] */
    esi = rd32(g + (uint32_t)(0x1a557fcu));
    /* 5dd7d5 mov ebx, dword ptr [0x267053c] */
    ebx = rd32(g + (uint32_t)(0x267053cu));
    /* 5dd7db lea eax, [esi - 0x30] */
    eax = (uint32_t)(esi + 0xffffffd0u);
    /* 5dd7de cmp eax, ebx */
    const uint32_t t70 = eax;
    const uint32_t t71 = ebx;
    /* 5dd7e0 jb 0x5dd7ea */
    if (t70 < t71) {
    fl_z = (uint32_t)t70 == (uint32_t)t71; fl_s = ((int32_t)(uint32_t)(t70 - t71) < 0);
    goto L_5dd7ea;
    }
    fl_z = (uint32_t)t70 == (uint32_t)t71; fl_s = ((int32_t)(uint32_t)(t70 - t71) < 0);
    goto L_5dd7e2;
    L_5dd7ba: COVX(0x5dd7ba);
    /* 5dd7ba push ecx */
    const uint32_t t72 = ecx;
    esp -= 4; wr32(g + esp, t72);
    /* 5dd7bb mov ebx, eax */
    ebx = eax;
    /* 5dd7bd call 0x4275b0 */
    CALL(sub_4275b0, 0x4275b0u, 0x5dd7c2u, 0, 0);
    /* 5dd7c2 add esp, 0x4 */
    const uint32_t t73 = (uint32_t)(esp + 0x4u);
    esp = t73;
    fl_z = t73 == 0; fl_s = ((int32_t)t73 < 0);
    goto L_5dd7c5;
    L_5dd834: COVX(0x5dd834);
    /* 5dd834 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    goto L_5dd839;
    L_5dd7ea: COVX(0x5dd7ea);
    /* 5dd7ea lea eax, [esi + 0x30] */
    eax = (uint32_t)(esi + 0x30u);
    /* 5dd7ed cmp eax, dword ptr [0x2670588] */
    const uint32_t t74 = eax;
    const uint32_t t75 = rd32(g + (uint32_t)(0x2670588u));
    /* 5dd7f3 ja 0x5dd80e */
    if (t74 > t75) {
    fl_z = (uint32_t)t74 == (uint32_t)t75; fl_s = ((int32_t)(uint32_t)(t74 - t75) < 0);
    goto L_5dd80e;
    }
    fl_z = (uint32_t)t74 == (uint32_t)t75; fl_s = ((int32_t)(uint32_t)(t74 - t75) < 0);
    goto L_5dd7f5;
    L_5dd7e2: COVX(0x5dd7e2);
    /* 5dd7e2 mov esi, eax */
    esi = eax;
    /* 5dd7e4 mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    goto L_5dd7ea;
    L_5dd7f5: COVX(0x5dd7f5);
    /* 5dd7f5 mov ecx, 0xc */
    ecx = 0xcu;
    /* 5dd7fa mov edi, eax */
    edi = eax;
    /* 5dd7fc rep movsd dword ptr es:[edi], dword ptr [esi] */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 5dd7fe mov edi, dword ptr [esp + 0x10] */
    edi = rd32(g + (uint32_t)(esp + 0x10u));
    /* 5dd802 mov esi, eax */
    esi = eax;
    /* 5dd804 mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    /* 5dd80a jmp 0x5dd80e */
    goto L_5dd80e;

out:
    X86C_EPILOGUE
}
void *sub_5dd5b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5DD5B0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_5dd5b0(s, g, SELF, 1); else body_5dd5b0(s, g, SELF, 0);
    return memory;
}

static inline __attribute__((always_inline)) void body_754ea0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    L_754ea0: COVX(0x754ea0);
    /* 754ea0 mov eax, dword ptr [esp + 0x4] */
    eax = rd32(g + (uint32_t)(esp + 0x4u));
    /* 754ea4 mov eax, dword ptr [eax + 0x40] */
    eax = rd32(g + (uint32_t)(eax + 0x40u));
    /* 754ea7 lea ecx, [eax + 0x4] */
    ecx = (uint32_t)(eax + 0x4u);
    /* 754eaa push 0x3 */
    const uint32_t t0 = 0x3u;
    esp -= 4; wr32(g + esp, t0);
    /* 754eac push ecx */
    const uint32_t t1 = ecx;
    esp -= 4; wr32(g + esp, t1);
    /* 754ead add eax, 0x8 */
    const uint32_t t2 = (uint32_t)(eax + 0x8u);
    eax = t2;
    /* 754eb0 push eax */
    const uint32_t t3 = eax;
    esp -= 4; wr32(g + esp, t3);
    /* 754eb1 call 0x44b770 */
    CALL(sub_44b770, 0x44b770u, 0x754eb6u, 0, 0);
    /* 754eb6 add esp, 0xc */
    const uint32_t t4 = (uint32_t)(esp + 0xcu);
    esp = t4;
    /* 754eb9 ret  */
    esp += 4;
    goto out;

out:
    X86C_EPILOGUE
}
void *sub_754ea0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x754EA0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_754ea0(s, g, SELF, 1); else body_754ea0(s, g, SELF, 0);
    return memory;
}

