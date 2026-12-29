/* sa2v_native_disp3.c: bit-identical x86c natives (recursive true tail-append) for SetLight, Camera, Actual Chao Races, City Escape cars, Dry Lagoon, Security Hall (neon48). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
extern int sa2v_d3d9_set_light_4240d0(uint8_t *g, uint32_t slot, uint32_t src_va) __attribute__((weak));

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
/* an indirect call (register or memory target): through the dispatcher, as the translated code does it */
void *__remill_function_call(void *, uint32_t, void *);
#define CALLI(tv, ret, d0, d1) do { \
        const uint32_t tgt_ = (tv); \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        __remill_function_call(s, tgt_, g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)

#include "sa2v_native_sqrt.h"   /* cis_direct: _CIsqrt without the guest call (the CALL macro's 0x8290A0 path) */

gfn sub_41b1f0, sub_41c070, sub_41f4e0, sub_41f5c0, sub_41fde0, sub_420510, sub_424170, sub_424350, sub_426bf0, sub_426cc0, sub_426e40, sub_427040, sub_4273b0, sub_427470, sub_4274e0, sub_4275b0, sub_427680, sub_428a30, sub_429000, sub_429170, sub_4291b0, sub_4292e0, sub_4293b0, sub_429710, sub_42a870, sub_42a8b0, sub_42a950, sub_42aa60, sub_42b530, sub_42b5a0, sub_42d340, sub_42e6c0, sub_42e730, sub_42eb30, sub_42f770, sub_4799e0, sub_47e6c0, sub_47e750, sub_486e50, sub_487060, sub_488c80, sub_4932c0, sub_4934b0, sub_493860, sub_495eb0, sub_496160, sub_496310, sub_4eb550, sub_4eb8a0, sub_4ee360, sub_4fda30, sub_4ff840, sub_53a3e0, sub_53a9b0, sub_53abb0, sub_53cb70, sub_53d890, sub_53d9b0, sub_53df00, sub_53ef70, sub_53f1a0, sub_53faf0, sub_53fc10, sub_54ac70, sub_55ea00, sub_5698a0, sub_569a10, sub_569a50, sub_569b80, sub_569dc0, sub_56a9b0, sub_56b290, sub_56ccf0, sub_580f90, sub_5e0340, sub_5e0430, sub_5e25d0, sub_5e3660, sub_5ebbc0, sub_5ebce0, sub_634eb0, sub_6377e0, sub_637e40, sub_642060, sub_648580, sub_648630, sub_6bc520, sub_6c2c70, sub_6c7550, sub_6c7600, sub_6c7ae0, sub_753980, sub_77e0c0, sub_780870, sub_7808b0, sub_781370, sub_782320, sub_7938d0, sub_793f90, sub_795d60, sub_796780, sub_7983f0, sub_7a62f0, sub_7a89d8, sub_8287c0;

extern int sa2v_d3d9_ptcl_draw_up(uint32_t decl_addr, int set_decl, uint32_t count,
                                  uint32_t guest_ptr, uint32_t stride, const void *alias, const void *src) __attribute__((weak));
static inline int w36_ptcl24_draw(u8 *g, uint32_t nv, uint32_t guest_ptr, const void *src) {
    if (!&sa2v_d3d9_ptcl_draw_up || nv < 3u) return 0;
    const uint32_t w = rd32(g + 0x01A557C0u), fmt = rd32(g + 0x0174F7E8u);
    if (w < 0x10000u || fmt < 0x10000u || rd32(g + fmt + 0x24u) != 24u) return 0;
    const uint32_t decl = rd32(g + fmt + 0x1Cu);
    if (!decl) return 0;
    const int cached = g[w + 0x374u] && rd32(g + w + 0x60u) == decl;
    if (!sa2v_d3d9_ptcl_draw_up(decl, !cached, nv - 2u, guest_ptr, 24u, NULL, src)) return 0;
    wr32(g + w + 0x60u, decl); wr32(g + w + 0x64u, 0u);
    return 1;
}

/* ==== generated by x86c ==== */
static inline __attribute__((always_inline)) void body_487060(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_487060: COVX(0x487060);
        /* 487060 sub esp, 0x1c */
        const uint32_t t0 = (uint32_t)(esp - 0x1cu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 487063 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 487064 push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 487065 lea edi, [eax + 2*eax] */
        edi = (uint32_t)(eax + 2*eax);
        /* 487068 mov esi, eax */
        esi = eax;
        /* 48706a shl edi, 0x4 */
        const uint32_t t4 = (uint32_t)(edi << 4);
        edi = t4;
        /* 48706d shl esi, 0x5 */
        const uint32_t t5 = (uint32_t)(esi << 5);
        esi = t5;
        /* 487070 add edi, 0x1de4420 */
        const uint32_t t6 = (uint32_t)(edi + 0x1de4420u);
        edi = t6;
        /* 487076 add esi, 0x1de4280 */
        const uint32_t t7 = (uint32_t)(esi + 0x1de4280u);
        esi = t7;
        /* 48707c sub esp, 0xc */
        const uint32_t t8 = (uint32_t)(esp - 0xcu);
        const uint32_t t9 = esp;
        esp = t8;
        /* 48707f test byte ptr [edi + 0x24], 0x1 */
        const uint32_t t10 = ((uint32_t)g[(uint32_t)(edi + 0x24u)] & 0x1u);
        /* 487083 je 0x4870c8 */
        if (t10 == 0) {
        fl_z = t10 == 0; fl_s = ((int8_t)t10 < 0);
        goto L_4870c8;
        }
        fl_z = t10 == 0; fl_s = ((int8_t)t10 < 0);
        goto L_487085;
        L_4870c8: COVX(0x4870c8);
        /* 4870c8 fld dword ptr [esi] */
        const double t11 = (double)ldf(gp(g, esi));
        /* 4870ca fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t11);
        /* 4870ce fld dword ptr [esi + 0x4] */
        const double t12 = (double)ldf((gp(g, esi) + 0x4));
        /* 4870d1 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t12);
        /* 4870d5 fld dword ptr [esi + 0x8] */
        const double t13 = (double)ldf((gp(g, esi) + 0x8));
        /* 4870d8 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t13);
        /* 4870dc fld dword ptr [esi + 0x1c] */
        const double t14 = (double)ldf((gp(g, esi) + 0x1c));
        /* 4870df fmul dword ptr [esi + 0x10] */
        const double t15 = R(t14 * (double)ldf((gp(g, esi) + 0x10)));
        /* 4870e2 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t15);
        /* 4870e6 fld dword ptr [esp + 0x14] */
        const double t16 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870ea fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t16);
        /* 4870ee fld dword ptr [esi + 0x10] */
        const double t17 = (double)ldf((gp(g, esi) + 0x10));
        /* 4870f1 fmul dword ptr [esi + 0x18] */
        const double t18 = R(t17 * (double)ldf((gp(g, esi) + 0x18)));
        /* 4870f4 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t18);
        /* 4870f8 fld dword ptr [esp + 0x14] */
        const double t19 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870fc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t19);
        /* 487100 fld dword ptr [esi + 0x14] */
        const double t20 = (double)ldf((gp(g, esi) + 0x14));
        /* 487103 fmul dword ptr [esi + 0x10] */
        const double t21 = R(t20 * (double)ldf((gp(g, esi) + 0x10)));
        /* 487106 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t21);
        /* 48710a fld dword ptr [esp + 0x14] */
        const double t22 = (double)ldf((gp(g, esp) + 0x14));
        /* 48710e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t22);
        /* 487111 call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x487116u, 0, 0);
        /* 487116 fld dword ptr [esi + 0x1c] */
        const double t23 = (double)ldf((gp(g, esi) + 0x1c));
        /* 487119 fmul dword ptr [esi + 0xc] */
        const double t24 = R(t23 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48711c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t24);
        /* 487120 fld dword ptr [esp + 0x14] */
        const double t25 = (double)ldf((gp(g, esp) + 0x14));
        /* 487124 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t25);
        /* 487128 fld dword ptr [esi + 0x18] */
        const double t26 = (double)ldf((gp(g, esi) + 0x18));
        /* 48712b fmul dword ptr [esi + 0xc] */
        const double t27 = R(t26 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48712e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t27);
        /* 487132 fld dword ptr [esp + 0x14] */
        const double t28 = (double)ldf((gp(g, esp) + 0x14));
        /* 487136 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t28);
        /* 48713a fld dword ptr [esi + 0x14] */
        const double t29 = (double)ldf((gp(g, esi) + 0x14));
        /* 48713d fmul dword ptr [esi + 0xc] */
        const double t30 = R(t29 * (double)ldf((gp(g, esi) + 0xc)));
        /* 487140 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t30);
        /* 487144 fld dword ptr [esp + 0x14] */
        const double t31 = (double)ldf((gp(g, esp) + 0x14));
        { const double n0_ = t31; x[0] = n0_; }
        goto L_487148;
        L_487085: COVX(0x487085);
        /* 487085 fld dword ptr [edi] */
        const double t32 = (double)ldf(gp(g, edi));
        /* 487087 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t32);
        /* 48708b fld dword ptr [edi + 0x4] */
        const double t33 = (double)ldf((gp(g, edi) + 0x4));
        /* 48708e fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t33);
        /* 487092 fld dword ptr [edi + 0x8] */
        const double t34 = (double)ldf((gp(g, edi) + 0x8));
        /* 487095 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t34);
        /* 487099 fld dword ptr [edi + 0x20] */
        const double t35 = (double)ldf((gp(g, edi) + 0x20));
        /* 48709c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t35);
        /* 4870a0 fld dword ptr [edi + 0x1c] */
        const double t36 = (double)ldf((gp(g, edi) + 0x1c));
        /* 4870a3 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t36);
        /* 4870a7 fld dword ptr [edi + 0x18] */
        const double t37 = (double)ldf((gp(g, edi) + 0x18));
        /* 4870aa fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t37);
        /* 4870ad call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x4870b2u, 0, 0);
        /* 4870b2 fld dword ptr [edi + 0x14] */
        const double t38 = (double)ldf((gp(g, edi) + 0x14));
        /* 4870b5 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t38);
        /* 4870b9 fld dword ptr [edi + 0x10] */
        const double t39 = (double)ldf((gp(g, edi) + 0x10));
        /* 4870bc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t39);
        /* 4870c0 fld dword ptr [edi + 0xc] */
        const double t40 = (double)ldf((gp(g, edi) + 0xc));
        /* 4870c3 jmp 0x487148 */
        { const double n0_ = t40; x[0] = n0_; }
        goto L_487148;
        L_487148: COVX(0x487148);
        /* 487148 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 48714b push 0x0 */
        const uint32_t t41 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 48714d call 0x42a950 */
        CALL(sub_42a950, 0x42a950u, 0x487152u, 0, 0);
        /* 487152 fld dword ptr [0x8af004] */
        const double t42 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 487158 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48715d fst dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)t42);
        /* 487160 add esp, 0x10 */
        const uint32_t t43 = (uint32_t)(esp + 0x10u);
        esp = t43;
        /* 487163 fst dword ptr [eax + 0x2c] */
        stf((gp(g, eax) + 0x2c), (float)t42);
        /* 487166 fld1  */
        /* 487168 fstp dword ptr [eax + 0x30] */
        stf((gp(g, eax) + 0x30), (float)1.0);
        /* 48716b fld dword ptr [0x104dd30] */
        const double t44 = (double)ldf(g + (uint32_t)(0x104dd30u));
        /* 487171 fstp dword ptr [eax + 0x38] */
        stf((gp(g, eax) + 0x38), (float)t44);
        /* 487174 fstp dword ptr [eax + 0x3c] */
        stf((gp(g, eax) + 0x3c), (float)t42);
        /* 487177 fld dword ptr [0xc64b44] */
        const double t45 = (double)ldf(g + (uint32_t)(0xc64b44u));
        /* 48717d fstp dword ptr [eax + 0x40] */
        stf((gp(g, eax) + 0x40), (float)t45);
        /* 487180 fld dword ptr [0x1196584] */
        const double t46 = (double)ldf(g + (uint32_t)(0x1196584u));
        /* 487186 fstp dword ptr [eax + 0x34] */
        stf((gp(g, eax) + 0x34), (float)t46);
        /* 487189 mov al, -0x1 */
        eax = (eax & ~(0xFFu << 0)) | (((0xffffffffu) & 0xFFu) << 0);
        /* 48718b mov byte ptr [esp + 0x8], al */
        g[(uint32_t)(esp + 0x8u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48718f mov byte ptr [esp + 0x9], al */
        g[(uint32_t)(esp + 0x9u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487193 mov byte ptr [esp + 0xa], al */
        g[(uint32_t)(esp + 0xau)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487197 mov byte ptr [esp + 0xb], al */
        g[(uint32_t)(esp + 0xbu)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48719b mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 48719f push eax */
        const uint32_t t47 = eax;
        esp -= 4; wr32(gp(g, esp), t47);
        /* 4871a0 mov eax, 0x1 */
        eax = 0x1u;
        /* 4871a5 call 0x41f4e0 */
        CALL(sub_41f4e0, 0x41f4e0u, 0x4871aau, 0, 0);
        /* 4871aa mov ecx, dword ptr [0x174b468] */
        ecx = rd32(g + (uint32_t)(0x174b468u));
        /* 4871b0 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4871b6 or dword ptr [0x26702e0], ecx */
        const uint32_t t48 = (uint32_t)(rd32(g + (uint32_t)(0x26702e0u)) | ecx);
        wr32(g + (uint32_t)(0x26702e0u), t48);
        /* 4871bc add esp, 0x4 */
        const uint32_t t49 = (uint32_t)(esp + 0x4u);
        esp = t49;
        /* 4871bf lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 4871c3 lea eax, [esp + 0xc] */
        eax = (uint32_t)(esp + 0xcu);
        /* 4871c7 mov ecx, esi */
        ecx = esi;
        /* 4871c9 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x4871ceu, 0, 0);
        /* 4871ce fld dword ptr [0x2670534] */
        const double t50 = (double)ldf(g + (uint32_t)(0x2670534u));
        /* 4871d4 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 4871d9 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t50);
        /* 4871dd fld dword ptr [esp + 0x18] */
        const double t51 = (double)ldf((gp(g, esp) + 0x18));
        /* 4871e1 lea edx, [esp + 0xc] */
        edx = (uint32_t)(esp + 0xcu);
        /* 4871e5 fchs  */
        const double t52 = -t51;
        /* 4871e7 push 0x0 */
        const uint32_t t53 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t53);
        /* 4871e9 fld dword ptr [esp + 0xc] */
        const double t54 = (double)ldf((gp(g, esp) + 0xc));
        /* 4871ed mov ecx, edx */
        ecx = edx;
        /* 4871ef fld st(0) */
        /* 4871f1 fmulp st(2), st */
        const double t55 = R(t52 * t54);
        /* 4871f3 fxch st(1) */
        /* 4871f5 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t55);
        /* 4871f7 fld dword ptr [esp + 0x20] */
        const double t56 = (double)ldf((gp(g, esp) + 0x20));
        /* 4871fb fchs  */
        const double t57 = -t56;
        /* 4871fd fmul st, st(1) */
        const double t58 = R(t57 * t54);
        /* 4871ff fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t58);
        /* 487202 fld dword ptr [esp + 0x24] */
        const double t59 = (double)ldf((gp(g, esp) + 0x24));
        /* 487206 fchs  */
        const double t60 = -t59;
        /* 487208 fmulp st(1), st */
        const double t61 = R(t54 * t60);
        /* 48720a fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t61);
        /* 48720d mov eax, esi */
        eax = esi;
        /* 48720f fld dword ptr [esp + 0x10] */
        const double t62 = (double)ldf((gp(g, esp) + 0x10));
        /* 487213 fld qword ptr [0x9063f0] */
        const double t63 = ldd(g + (uint32_t)(0x9063f0u));
        /* 487219 fmul st(1), st */
        const double t64 = R(t62 * t63);
        /* 48721b fxch st(1) */
        /* 48721d fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t64);
        /* 487221 fld dword ptr [esp + 0x14] */
        const double t65 = (double)ldf((gp(g, esp) + 0x14));
        /* 487225 fmul st, st(1) */
        const double t66 = R(t65 * t63);
        /* 487227 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t66);
        /* 48722b fmul dword ptr [esp + 0x18] */
        const double t67 = R(t63 * (double)ldf((gp(g, esp) + 0x18)));
        /* 48722f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t67);
        /* 487233 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x487238u, 0, 0);
        /* 487238 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48723d fld dword ptr [esp + 0x10] */
        const double t68 = (double)ldf((gp(g, esp) + 0x10));
        /* 487241 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t68);
        /* 487243 add esp, 0x4 */
        const uint32_t t69 = (uint32_t)(esp + 0x4u);
        esp = t69;
        /* 487246 fld dword ptr [esp + 0x10] */
        const double t70 = (double)ldf((gp(g, esp) + 0x10));
        /* 48724a fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t70);
        /* 48724d fld dword ptr [esp + 0x14] */
        const double t71 = (double)ldf((gp(g, esp) + 0x14));
        /* 487251 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t71);
        /* 487254 xor eax, eax */
        eax = 0u;
        /* 487256 pop edi */
        const uint32_t t72 = rd32(gp(g, esp));
        esp += 4;
        edi = t72;
        /* 487257 pop esi */
        const uint32_t t73 = rd32(gp(g, esp));
        esp += 4;
        esi = t73;
        /* 487258 add esp, 0x1c */
        const uint32_t t74 = (uint32_t)(esp + 0x1cu);
        esp = t74;
        /* 48725b jmp 0x42aa60 */
        fl_z = t74 == 0; fl_s = ((int32_t)t74 < 0);
        goto L_42aa60;
        L_42aa60: COVX(0x42aa60);
        /* 42aa60 mov edx, dword ptr [4*eax + 0x174b468] */
        edx = rd32(g + (uint32_t)(4*eax + 0x174b468u));
        /* 42aa67 shl eax, 0x6 */
        const uint32_t t75 = (uint32_t)(eax << 6);
        eax = t75;
        /* 42aa6a mov eax, dword ptr [eax + 0x25f0120] */
        eax = rd32((gp(g, eax) + 0x25f0120));
        /* 42aa70 or ecx, -0x1 */
        const uint32_t t76 = (uint32_t)(ecx | 0xffffffffu);
        ecx = t76;
        /* 42aa73 cmp edx, 0x1 */
        const uint32_t t77 = edx;
        const uint32_t t78 = 0x1u;
        /* 42aa76 jne 0x42aa7f */
        if (t77 != t78) {
        fl_z = (uint32_t)t77 == (uint32_t)t78; fl_s = ((int32_t)(uint32_t)(t77 - t78) < 0);
        goto L_42aa7f;
        }
        fl_z = (uint32_t)t77 == (uint32_t)t78; fl_s = ((int32_t)(uint32_t)(t77 - t78) < 0);
        goto L_42aa78;
        L_42aa7f: COVX(0x42aa7f);
        /* 42aa7f cmp edx, 0x2 */
        const uint32_t t79 = edx;
        const uint32_t t80 = 0x2u;
        /* 42aa82 jne 0x42aa8c */
        if (t79 != t80) {
        fl_z = (uint32_t)t79 == (uint32_t)t80; fl_s = ((int32_t)(uint32_t)(t79 - t80) < 0);
        goto L_42aa8c;
        }
        fl_z = (uint32_t)t79 == (uint32_t)t80; fl_s = ((int32_t)(uint32_t)(t79 - t80) < 0);
        goto L_42aa84;
        L_42aa78: COVX(0x42aa78);
        /* 42aa78 xor ecx, ecx */
        ecx = 0u;
        /* 42aa7a jmp 0x4240d0 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4240d0;
        L_42aa8c: COVX(0x42aa8c);
        /* 42aa8c cmp edx, 0x4 */
        const uint32_t t81 = edx;
        const uint32_t t82 = 0x4u;
        /* 42aa8f jne 0x42aa99 */
        if (t81 != t82) {
        fl_z = (uint32_t)t81 == (uint32_t)t82; fl_s = ((int32_t)(uint32_t)(t81 - t82) < 0);
        goto L_42aa99;
        }
        fl_z = (uint32_t)t81 == (uint32_t)t82; fl_s = ((int32_t)(uint32_t)(t81 - t82) < 0);
        goto L_42aa91;
        L_42aa84: COVX(0x42aa84);
        /* 42aa84 lea ecx, [edx - 0x1] */
        ecx = (uint32_t)(edx + 0xffffffffu);
        /* 42aa87 jmp 0x4240d0 */
        goto L_4240d0;
        L_4240d0: COVX(0x4240d0);
        if (&sa2v_d3d9_set_light_4240d0 && __builtin_expect(sa2v_d3d9_set_light_4240d0(g, ecx, eax), 1)) { eax = 0u; esp += 4; goto out; }
        /* 4240d0 push esi */
        const uint32_t t83 = esi;
        esp -= 4; wr32(gp(g, esp), t83);
        /* 4240d1 mov esi, ecx */
        esi = ecx;
        /* 4240d3 mov ecx, dword ptr [0x1a557bc] */
        ecx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 4240d9 push edi */
        const uint32_t t84 = edi;
        esp -= 4; wr32(gp(g, esp), t84);
        /* 4240da mov edi, eax */
        edi = eax;
        /* 4240dc mov eax, esi */
        eax = esi;
        /* 4240de shl eax, 0x4 */
        const uint32_t t85 = (uint32_t)(eax << 4);
        eax = t85;
        /* 4240e1 add eax, esi */
        const uint32_t t86 = (uint32_t)(eax + esi);
        eax = t86;
        /* 4240e3 lea eax, [ecx + 4*eax + 0x38] */
        eax = (uint32_t)(ecx + 4*eax + 0x38u);
        /* 4240e7 mov ecx, edi */
        ecx = edi;
        /* 4240e9 call 0x424170 */
        CALL(sub_424170, 0x424170u, 0x4240eeu, 0, 0);
        /* 4240ee mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4240f4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4240f6 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 4240fc push edi */
        const uint32_t t87 = edi;
        esp -= 4; wr32(gp(g, esp), t87);
        /* 4240fd lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 424100 push eax */
        const uint32_t t88 = eax;
        esp -= 4; wr32(gp(g, esp), t88);
        /* 424101 push 0x0 */
        const uint32_t t89 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t89);
        /* 424103 call edx */
        const uint32_t t90 = edx;
        CALLI(t90, 0x424105u, 0, 0);
        /* 424105 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42410b mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 42410d mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424113 lea edx, [edi + 0xc] */
        edx = (uint32_t)(edi + 0xcu);
        /* 424116 push edx */
        const uint32_t t91 = edx;
        esp -= 4; wr32(gp(g, esp), t91);
        /* 424117 lea edx, [esi + 0x18] */
        edx = (uint32_t)(esi + 0x18u);
        /* 42411a push edx */
        const uint32_t t92 = edx;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 42411b push 0x0 */
        const uint32_t t93 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t93);
        /* 42411d call eax */
        const uint32_t t94 = eax;
        CALLI(t94, 0x42411fu, 0, 0);
        /* 42411f mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424125 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 424127 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 42412d lea eax, [edi + 0x18] */
        eax = (uint32_t)(edi + 0x18u);
        /* 424130 push eax */
        const uint32_t t95 = eax;
        esp -= 4; wr32(gp(g, esp), t95);
        /* 424131 lea eax, [esi + 0x1c] */
        eax = (uint32_t)(esi + 0x1cu);
        /* 424134 push eax */
        const uint32_t t96 = eax;
        esp -= 4; wr32(gp(g, esp), t96);
        /* 424135 push 0x0 */
        const uint32_t t97 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t97);
        /* 424137 call edx */
        const uint32_t t98 = edx;
        CALLI(t98, 0x424139u, 0, 0);
        /* 424139 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42413f mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 424141 mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424147 lea edx, [edi + 0x28] */
        edx = (uint32_t)(edi + 0x28u);
        /* 42414a push edx */
        const uint32_t t99 = edx;
        esp -= 4; wr32(gp(g, esp), t99);
        /* 42414b lea edx, [esi + 0x20] */
        edx = (uint32_t)(esi + 0x20u);
        /* 42414e push edx */
        const uint32_t t100 = edx;
        esp -= 4; wr32(gp(g, esp), t100);
        /* 42414f push 0x0 */
        const uint32_t t101 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 424151 call eax */
        const uint32_t t102 = eax;
        CALLI(t102, 0x424153u, 0, 0);
        /* 424153 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424159 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 42415b mov eax, dword ptr [edx + 0xf4] */
        eax = rd32((gp(g, edx) + 0xf4));
        /* 424161 add edi, 0x38 */
        const uint32_t t103 = (uint32_t)(edi + 0x38u);
        edi = t103;
        /* 424164 push edi */
        const uint32_t t104 = edi;
        esp -= 4; wr32(gp(g, esp), t104);
        /* 424165 add esi, 0x24 */
        const uint32_t t105 = (uint32_t)(esi + 0x24u);
        esi = t105;
        /* 424168 push esi */
        const uint32_t t106 = esi;
        esp -= 4; wr32(gp(g, esp), t106);
        /* 424169 push 0x0 */
        const uint32_t t107 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t107);
        /* 42416b call eax */
        const uint32_t t108 = eax;
        CALLI(t108, 0x42416du, 0, 0);
        /* 42416d pop edi */
        const uint32_t t109 = rd32(gp(g, esp));
        esp += 4;
        edi = t109;
        /* 42416e pop esi */
        const uint32_t t110 = rd32(gp(g, esp));
        esp += 4;
        esi = t110;
        /* 42416f ret  */
        esp += 4;
        goto out;
        L_42aa99: COVX(0x42aa99);
        /* 42aa99 cmp edx, 0x8 */
        const uint32_t t111 = edx;
        const uint32_t t112 = 0x8u;
        /* 42aa9c jne 0x42aaa1 */
        if (t111 != t112) {
        fl_z = (uint32_t)t111 == (uint32_t)t112; fl_s = ((int32_t)(uint32_t)(t111 - t112) < 0);
        goto L_42aaa1;
        }
        fl_z = (uint32_t)t111 == (uint32_t)t112; fl_s = ((int32_t)(uint32_t)(t111 - t112) < 0);
        goto L_42aa9e;
        L_42aa91: COVX(0x42aa91);
        /* 42aa91 lea ecx, [edx - 0x2] */
        ecx = (uint32_t)(edx + 0xfffffffeu);
        /* 42aa94 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aaa1: COVX(0x42aaa1);
        /* 42aaa1 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aa9e: COVX(0x42aa9e);
        /* 42aa9e lea ecx, [edx - 0x5] */
        ecx = (uint32_t)(edx + 0xfffffffbu);
        goto L_42aaa1;
    
out:
    X86C_EPILOGUE
}
static uint32_t disp3_u8_f255[256];
static int disp3_u8_ok;
static void disp3_u8_init(void) {
    for (unsigned i = 0; i < 256u; i++) { const float f = (float)((double)i / 255.0); memcpy(&disp3_u8_f255[i], &f, 4); }
    disp3_u8_ok = 1;
}
extern int sa2v_d3d9_chao_vsf1(uint32_t reg, uint32_t n0, uint32_t n1, uint32_t n2, uint32_t n3) __attribute__((weak));
static int fast_487060(u8 *s, u8 *g) {
    if (!&sa2v_d3d9_chao_vsf1 || !&sa2v_d3d9_set_light_4240d0) return 0;
    const uint32_t self = rd32(g + 0x01A557C0u), A = rd32(g + 0x01A557BCu);
    const uint32_t L = rd32(g + 0x025F0120u), M = rd32(g + 0x01A557FCu);
    if (self < 0x10000u || A < 0x10000u || L < 0x10000u || M < 0x10000u) return 0;
    if (rd32(g + rd32(g + self) + 0xF4u) != 0x00866E30u) return 0;
    if (__builtin_expect(!disp3_u8_ok, 0)) disp3_u8_init();
    const uint32_t idx = rd32(s + N_EAX);
    const uint32_t edi = 0x01DE4420u + idx * 0x30u;
    const uint32_t esi = 0x01DE4280u + idx * 0x20u;
    float dx, dy, dz, ar, ag, ab, dr, dg, db;
    if (g[edi + 0x24u] & 1u) {
        dx = ldf(g + edi); dy = ldf(g + edi + 4u); dz = ldf(g + edi + 8u);
        ar = ldf(g + edi + 0x18u); ag = ldf(g + edi + 0x1Cu); ab = ldf(g + edi + 0x20u);
        dr = ldf(g + edi + 0x0Cu); dg = ldf(g + edi + 0x10u); db = ldf(g + edi + 0x14u);
    } else {
        dx = ldf(g + esi); dy = ldf(g + esi + 4u); dz = ldf(g + esi + 8u);
        const float as = ldf(g + esi + 0x10u), ds = ldf(g + esi + 0x0Cu);
        const float cr = ldf(g + esi + 0x14u), cg = ldf(g + esi + 0x18u), cb = ldf(g + esi + 0x1Cu);
        ar = cr * as; ag = cg * as; ab = cb * as;
        dr = cr * ds; dg = cg * ds; db = cb * ds;
    }
    const uint32_t a0 = disp3_u8_f255[(uint8_t)(int32_t)((double)ar * 255.0)];
    const uint32_t a1 = disp3_u8_f255[(uint8_t)(int32_t)((double)ag * 255.0)];
    const uint32_t a2 = disp3_u8_f255[(uint8_t)(int32_t)((double)ab * 255.0)];
    const uint32_t a3 = 0x3F800000u;
    wr32(g + A + 0x2E8u, a0); wr32(g + A + 0x2ECu, a1); wr32(g + A + 0x2F0u, a2); wr32(g + A + 0x2F4u, a3);
    if (!sa2v_d3d9_chao_vsf1(0x44u, a0, a1, a2, a3)) return 0;
    const uint32_t d0 = disp3_u8_f255[(uint8_t)(int32_t)((double)dr * 255.0)];
    const uint32_t d1 = disp3_u8_f255[(uint8_t)(int32_t)((double)dg * 255.0)];
    const uint32_t d2 = disp3_u8_f255[(uint8_t)(int32_t)((double)db * 255.0)];
    wr32(g + L + 0x18u, d0); wr32(g + L + 0x1Cu, d1); wr32(g + L + 0x20u, d2); wr32(g + L + 0x24u, 0x3F800000u);
    const float z0 = ldf(g + 0x008AF004u);
    stf(g + L + 0x28u, z0); stf(g + L + 0x2Cu, z0); stf(g + L + 0x30u, 1.0f);
    stf(g + L + 0x34u, ldf(g + 0x01196584u)); stf(g + L + 0x38u, ldf(g + 0x0104DD30u));
    stf(g + L + 0x3Cu, z0); stf(g + L + 0x40u, ldf(g + 0x00C64B44u));
    const uint32_t old3 = rd32(g + A + 0x324u);
    wr32(g + A + 0x318u, 0x3F800000u); wr32(g + A + 0x31Cu, 0x3F800000u); wr32(g + A + 0x320u, 0x3F800000u); wr32(g + A + 0x324u, old3);
    if (!sa2v_d3d9_chao_vsf1(0x43u, 0x3F800000u, 0x3F800000u, 0x3F800000u, old3)) return 0;
    const uint32_t lb = rd32(g + 0x0174B468u);
    wr32(g + 0x026702E0u, rd32(g + 0x026702E0u) | lb);
    const double s_neg = ldd(g + 0x009063F0u);
    const float px = (float)((double)dx * s_neg), py = (float)((double)dy * s_neg), pz = (float)((double)dz * s_neg);
    const u8 *m = g + M;
    const float lx = (ldf(m + 0x00u) * px + ldf(m + 0x04u) * py) + ldf(m + 0x08u) * pz + ldf(m + 0x0Cu);
    const float ly = (ldf(m + 0x10u) * px + ldf(m + 0x14u) * py) + ldf(m + 0x18u) * pz + ldf(m + 0x1Cu);
    const float lz = (ldf(m + 0x20u) * px + ldf(m + 0x24u) * py) + ldf(m + 0x28u) * pz + ldf(m + 0x2Cu);
    stf(g + L + 0x00u, lx); stf(g + L + 0x04u, ly); stf(g + L + 0x08u, lz);
    const uint32_t slot = (lb == 1u) ? 0u : (lb == 2u) ? 1u : (lb == 4u) ? 2u : (lb == 8u) ? 3u : 0xFFFFFFFFu;
    if (!sa2v_d3d9_set_light_4240d0(g, slot, L)) return 0;
    wr32(s + N_EAX, 0u);
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
    return 1;
}
void *sub_487060(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x487060U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) {
        if (__builtin_expect(fast_487060(s, g), 1)) return memory;
        body_487060(s, g, SELF, 1);
    } else body_487060(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_42a8b0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_42a8b0: COVX(0x42a8b0);
        /* 42a8b0 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42a8b1 fld dword ptr [esp + 0x8] */
        const double t1 = (double)ldf((gp(g, esp) + 0x8));
        /* 42a8b5 fld qword ptr [0x905028] */
        const double t2 = ldd(g + (uint32_t)(0x905028u));
        /* 42a8bb fnstcw word ptr [esp + 0x8] */
        wr16((gp(g, esp) + 0x8), X86C_FNSTCW());
        /* 42a8bf movzx eax, word ptr [esp + 0x8] */
        eax = rd16z((gp(g, esp) + 0x8));
        /* 42a8c4 fmul st(1), st */
        X86C_RCSYNC();
        const double t3 = R(t1 * t2);
        /* 42a8c6 or eax, 0xc00 */
        const uint32_t t4 = (uint32_t)(eax | 0xc00u);
        eax = t4;
        /* 42a8cb fxch st(1) */
        /* 42a8cd mov dword ptr [esp], eax */
        wr32(gp(g, esp), eax);
        /* 42a8d0 fldcw word ptr [esp] */
        X86C_FLDCW(rd16z(gp(g, esp)));
        /* 42a8d3 fistp dword ptr [esp] */
        wr32(gp(g, esp), X86C_FIST32(t3));
        /* 42a8d6 mov al, byte ptr [esp] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp)]) & 0xFFu) << 0);
        /* 42a8d9 mov byte ptr [esp], al */
        g[(uint32_t)(esp)] = (u8)(((eax >> 0) & 0xFFu));
        /* 42a8dc mov byte ptr [esp + 0x3], -0x1 */
        g[(uint32_t)(esp + 0x3u)] = (u8)(0xffffffffu);
        /* 42a8e1 fldcw word ptr [esp + 0x8] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x8)));
        /* 42a8e5 fld dword ptr [esp + 0xc] */
        const double t5 = (double)ldf((gp(g, esp) + 0xc));
        /* 42a8e9 fnstcw word ptr [esp + 0x8] */
        wr16((gp(g, esp) + 0x8), X86C_FNSTCW());
        /* 42a8ed fmul st, st(1) */
        X86C_RCSYNC();
        const double t6 = R(t5 * t2);
        /* 42a8ef movzx eax, word ptr [esp + 0x8] */
        eax = rd16z((gp(g, esp) + 0x8));
        /* 42a8f4 or eax, 0xc00 */
        const uint32_t t7 = (uint32_t)(eax | 0xc00u);
        eax = t7;
        /* 42a8f9 mov dword ptr [esp + 0xc], eax */
        wr32((gp(g, esp) + 0xc), eax);
        /* 42a8fd fldcw word ptr [esp + 0xc] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0xc)));
        /* 42a901 fistp dword ptr [esp + 0xc] */
        wr32((gp(g, esp) + 0xc), X86C_FIST32(t6));
        /* 42a905 mov cl, byte ptr [esp + 0xc] */
        ecx = (ecx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0xcu)]) & 0xFFu) << 0);
        /* 42a909 mov byte ptr [esp + 0x1], cl */
        g[(uint32_t)(esp + 0x1u)] = (u8)(((ecx >> 0) & 0xFFu));
        /* 42a90d fldcw word ptr [esp + 0x8] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x8)));
        /* 42a911 fmul dword ptr [esp + 0x10] */
        X86C_RCSYNC();
        const double t8 = R(t2 * (double)ldf((gp(g, esp) + 0x10)));
        /* 42a915 fnstcw word ptr [esp + 0x8] */
        wr16((gp(g, esp) + 0x8), X86C_FNSTCW());
        /* 42a919 movzx eax, word ptr [esp + 0x8] */
        eax = rd16z((gp(g, esp) + 0x8));
        /* 42a91e or eax, 0xc00 */
        const uint32_t t9 = (uint32_t)(eax | 0xc00u);
        eax = t9;
        /* 42a923 mov dword ptr [esp + 0xc], eax */
        wr32((gp(g, esp) + 0xc), eax);
        /* 42a927 fldcw word ptr [esp + 0xc] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0xc)));
        /* 42a92b fistp dword ptr [esp + 0xc] */
        wr32((gp(g, esp) + 0xc), X86C_FIST32(t8));
        /* 42a92f mov dl, byte ptr [esp + 0xc] */
        edx = (edx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0xcu)]) & 0xFFu) << 0);
        /* 42a933 mov byte ptr [esp + 0x2], dl */
        g[(uint32_t)(esp + 0x2u)] = (u8)(((edx >> 0) & 0xFFu));
        /* 42a937 mov eax, dword ptr [esp] */
        eax = rd32(gp(g, esp));
        /* 42a93a fldcw word ptr [esp + 0x8] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x8)));
        /* 42a93e push eax */
        const uint32_t t10 = eax;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 42a93f call 0x41f5c0 */
        X86C_RCSYNC();
        CALL(sub_41f5c0, 0x41f5c0u, 0x42a944u, 0, 0);
        /* 42a944 add esp, 0x8 */
        const uint32_t t11 = (uint32_t)(esp + 0x8u);
        esp = t11;
        /* 42a947 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_42a8b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42A8B0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_42a8b0(s, g, SELF, 1); else body_42a8b0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_42aa60(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_42aa60: COVX(0x42aa60);
        /* 42aa60 mov edx, dword ptr [4*eax + 0x174b468] */
        edx = rd32(g + (uint32_t)(4*eax + 0x174b468u));
        /* 42aa67 shl eax, 0x6 */
        const uint32_t t0 = (uint32_t)(eax << 6);
        eax = t0;
        /* 42aa6a mov eax, dword ptr [eax + 0x25f0120] */
        eax = rd32((gp(g, eax) + 0x25f0120));
        /* 42aa70 or ecx, -0x1 */
        const uint32_t t1 = (uint32_t)(ecx | 0xffffffffu);
        ecx = t1;
        /* 42aa73 cmp edx, 0x1 */
        const uint32_t t2 = edx;
        const uint32_t t3 = 0x1u;
        /* 42aa76 jne 0x42aa7f */
        if (t2 != t3) {
        fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
        goto L_42aa7f;
        }
        fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
        goto L_42aa78;
        L_42aa7f: COVX(0x42aa7f);
        /* 42aa7f cmp edx, 0x2 */
        const uint32_t t4 = edx;
        const uint32_t t5 = 0x2u;
        /* 42aa82 jne 0x42aa8c */
        if (t4 != t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_42aa8c;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_42aa84;
        L_42aa78: COVX(0x42aa78);
        /* 42aa78 xor ecx, ecx */
        ecx = 0u;
        /* 42aa7a jmp 0x4240d0 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4240d0;
        L_42aa8c: COVX(0x42aa8c);
        /* 42aa8c cmp edx, 0x4 */
        const uint32_t t6 = edx;
        const uint32_t t7 = 0x4u;
        /* 42aa8f jne 0x42aa99 */
        if (t6 != t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_42aa99;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_42aa91;
        L_42aa84: COVX(0x42aa84);
        /* 42aa84 lea ecx, [edx - 0x1] */
        ecx = (uint32_t)(edx + 0xffffffffu);
        /* 42aa87 jmp 0x4240d0 */
        goto L_4240d0;
        L_4240d0: COVX(0x4240d0);
        if (&sa2v_d3d9_set_light_4240d0 && __builtin_expect(sa2v_d3d9_set_light_4240d0(g, ecx, eax), 1)) { eax = 0u; esp += 4; goto out; }
        /* 4240d0 push esi */
        const uint32_t t8 = esi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 4240d1 mov esi, ecx */
        esi = ecx;
        /* 4240d3 mov ecx, dword ptr [0x1a557bc] */
        ecx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 4240d9 push edi */
        const uint32_t t9 = edi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 4240da mov edi, eax */
        edi = eax;
        /* 4240dc mov eax, esi */
        eax = esi;
        /* 4240de shl eax, 0x4 */
        const uint32_t t10 = (uint32_t)(eax << 4);
        eax = t10;
        /* 4240e1 add eax, esi */
        const uint32_t t11 = (uint32_t)(eax + esi);
        eax = t11;
        /* 4240e3 lea eax, [ecx + 4*eax + 0x38] */
        eax = (uint32_t)(ecx + 4*eax + 0x38u);
        /* 4240e7 mov ecx, edi */
        ecx = edi;
        /* 4240e9 call 0x424170 */
        CALL(sub_424170, 0x424170u, 0x4240eeu, 0, 0);
        /* 4240ee mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4240f4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4240f6 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 4240fc push edi */
        const uint32_t t12 = edi;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 4240fd lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 424100 push eax */
        const uint32_t t13 = eax;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 424101 push 0x0 */
        const uint32_t t14 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 424103 call edx */
        const uint32_t t15 = edx;
        CALLI(t15, 0x424105u, 0, 0);
        /* 424105 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42410b mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 42410d mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424113 lea edx, [edi + 0xc] */
        edx = (uint32_t)(edi + 0xcu);
        /* 424116 push edx */
        const uint32_t t16 = edx;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 424117 lea edx, [esi + 0x18] */
        edx = (uint32_t)(esi + 0x18u);
        /* 42411a push edx */
        const uint32_t t17 = edx;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 42411b push 0x0 */
        const uint32_t t18 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 42411d call eax */
        const uint32_t t19 = eax;
        CALLI(t19, 0x42411fu, 0, 0);
        /* 42411f mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424125 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 424127 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 42412d lea eax, [edi + 0x18] */
        eax = (uint32_t)(edi + 0x18u);
        /* 424130 push eax */
        const uint32_t t20 = eax;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 424131 lea eax, [esi + 0x1c] */
        eax = (uint32_t)(esi + 0x1cu);
        /* 424134 push eax */
        const uint32_t t21 = eax;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 424135 push 0x0 */
        const uint32_t t22 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t22);
        /* 424137 call edx */
        const uint32_t t23 = edx;
        CALLI(t23, 0x424139u, 0, 0);
        /* 424139 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42413f mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 424141 mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424147 lea edx, [edi + 0x28] */
        edx = (uint32_t)(edi + 0x28u);
        /* 42414a push edx */
        const uint32_t t24 = edx;
        esp -= 4; wr32(gp(g, esp), t24);
        /* 42414b lea edx, [esi + 0x20] */
        edx = (uint32_t)(esi + 0x20u);
        /* 42414e push edx */
        const uint32_t t25 = edx;
        esp -= 4; wr32(gp(g, esp), t25);
        /* 42414f push 0x0 */
        const uint32_t t26 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t26);
        /* 424151 call eax */
        const uint32_t t27 = eax;
        CALLI(t27, 0x424153u, 0, 0);
        /* 424153 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424159 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 42415b mov eax, dword ptr [edx + 0xf4] */
        eax = rd32((gp(g, edx) + 0xf4));
        /* 424161 add edi, 0x38 */
        const uint32_t t28 = (uint32_t)(edi + 0x38u);
        edi = t28;
        /* 424164 push edi */
        const uint32_t t29 = edi;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 424165 add esi, 0x24 */
        const uint32_t t30 = (uint32_t)(esi + 0x24u);
        esi = t30;
        /* 424168 push esi */
        const uint32_t t31 = esi;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 424169 push 0x0 */
        const uint32_t t32 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t32);
        /* 42416b call eax */
        const uint32_t t33 = eax;
        CALLI(t33, 0x42416du, 0, 0);
        /* 42416d pop edi */
        const uint32_t t34 = rd32(gp(g, esp));
        esp += 4;
        edi = t34;
        /* 42416e pop esi */
        const uint32_t t35 = rd32(gp(g, esp));
        esp += 4;
        esi = t35;
        /* 42416f ret  */
        esp += 4;
        goto out;
        L_42aa99: COVX(0x42aa99);
        /* 42aa99 cmp edx, 0x8 */
        const uint32_t t36 = edx;
        const uint32_t t37 = 0x8u;
        /* 42aa9c jne 0x42aaa1 */
        if (t36 != t37) {
        fl_z = (uint32_t)t36 == (uint32_t)t37; fl_s = ((int32_t)(uint32_t)(t36 - t37) < 0);
        goto L_42aaa1;
        }
        fl_z = (uint32_t)t36 == (uint32_t)t37; fl_s = ((int32_t)(uint32_t)(t36 - t37) < 0);
        goto L_42aa9e;
        L_42aa91: COVX(0x42aa91);
        /* 42aa91 lea ecx, [edx - 0x2] */
        ecx = (uint32_t)(edx + 0xfffffffeu);
        /* 42aa94 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aaa1: COVX(0x42aaa1);
        /* 42aaa1 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aa9e: COVX(0x42aa9e);
        /* 42aa9e lea ecx, [edx - 0x5] */
        ecx = (uint32_t)(edx + 0xfffffffbu);
        goto L_42aaa1;
    
out:
    X86C_EPILOGUE
}
void *sub_42aa60(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42AA60U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_42aa60(s, g, SELF, 1); else body_42aa60(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_486e50(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_486e50: COVX(0x486e50);
        /* 486e50 sub esp, 0x1c */
        const uint32_t t0 = (uint32_t)(esp - 0x1cu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 486e53 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 486e54 and eax, 0x1 */
        const uint32_t t3 = (uint32_t)(eax & 0x1u);
        eax = t3;
        /* 486e57 movsx eax, byte ptr [eax + 0x1de4664] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(eax + 0x1de4664u)];
        /* 486e5e push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 486e5f lea edi, [eax + 2*eax] */
        edi = (uint32_t)(eax + 2*eax);
        /* 486e62 mov esi, eax */
        esi = eax;
        /* 486e64 shl edi, 0x4 */
        const uint32_t t5 = (uint32_t)(edi << 4);
        edi = t5;
        /* 486e67 shl esi, 0x5 */
        const uint32_t t6 = (uint32_t)(esi << 5);
        esi = t6;
        /* 486e6a add edi, 0x1de4420 */
        const uint32_t t7 = (uint32_t)(edi + 0x1de4420u);
        edi = t7;
        /* 486e70 add esi, 0x1de4280 */
        const uint32_t t8 = (uint32_t)(esi + 0x1de4280u);
        esi = t8;
        /* 486e76 sub esp, 0xc */
        const uint32_t t9 = (uint32_t)(esp - 0xcu);
        const uint32_t t10 = esp;
        esp = t9;
        /* 486e79 test byte ptr [edi + 0x24], 0x1 */
        const uint32_t t11 = ((uint32_t)g[(uint32_t)(edi + 0x24u)] & 0x1u);
        /* 486e7d je 0x486ec2 */
        if (t11 == 0) {
        fl_z = t11 == 0; fl_s = ((int8_t)t11 < 0);
        goto L_486ec2;
        }
        fl_z = t11 == 0; fl_s = ((int8_t)t11 < 0);
        goto L_486e7f;
        L_486ec2: COVX(0x486ec2);
        /* 486ec2 fld dword ptr [esi] */
        const double t12 = (double)ldf(gp(g, esi));
        /* 486ec4 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t12);
        /* 486ec8 fld dword ptr [esi + 0x4] */
        const double t13 = (double)ldf((gp(g, esi) + 0x4));
        /* 486ecb fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t13);
        /* 486ecf fld dword ptr [esi + 0x8] */
        const double t14 = (double)ldf((gp(g, esi) + 0x8));
        /* 486ed2 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t14);
        /* 486ed6 fld dword ptr [esi + 0x1c] */
        const double t15 = (double)ldf((gp(g, esi) + 0x1c));
        /* 486ed9 fmul dword ptr [esi + 0x10] */
        const double t16 = R(t15 * (double)ldf((gp(g, esi) + 0x10)));
        /* 486edc fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t16);
        /* 486ee0 fld dword ptr [esp + 0x14] */
        const double t17 = (double)ldf((gp(g, esp) + 0x14));
        /* 486ee4 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t17);
        /* 486ee8 fld dword ptr [esi + 0x18] */
        const double t18 = (double)ldf((gp(g, esi) + 0x18));
        /* 486eeb fmul dword ptr [esi + 0x10] */
        const double t19 = R(t18 * (double)ldf((gp(g, esi) + 0x10)));
        /* 486eee fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t19);
        /* 486ef2 fld dword ptr [esp + 0x14] */
        const double t20 = (double)ldf((gp(g, esp) + 0x14));
        /* 486ef6 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t20);
        /* 486efa fld dword ptr [esi + 0x14] */
        const double t21 = (double)ldf((gp(g, esi) + 0x14));
        /* 486efd fmul dword ptr [esi + 0x10] */
        const double t22 = R(t21 * (double)ldf((gp(g, esi) + 0x10)));
        /* 486f00 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t22);
        /* 486f04 fld dword ptr [esp + 0x14] */
        const double t23 = (double)ldf((gp(g, esp) + 0x14));
        /* 486f08 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t23);
        /* 486f0b call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x486f10u, 0, 0);
        /* 486f10 fld dword ptr [esi + 0xc] */
        const double t24 = (double)ldf((gp(g, esi) + 0xc));
        /* 486f13 fmul dword ptr [esi + 0x1c] */
        const double t25 = R(t24 * (double)ldf((gp(g, esi) + 0x1c)));
        /* 486f16 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t25);
        /* 486f1a fld dword ptr [esp + 0x14] */
        const double t26 = (double)ldf((gp(g, esp) + 0x14));
        /* 486f1e fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t26);
        /* 486f22 fld dword ptr [esi + 0x18] */
        const double t27 = (double)ldf((gp(g, esi) + 0x18));
        /* 486f25 fmul dword ptr [esi + 0xc] */
        const double t28 = R(t27 * (double)ldf((gp(g, esi) + 0xc)));
        /* 486f28 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t28);
        /* 486f2c fld dword ptr [esp + 0x14] */
        const double t29 = (double)ldf((gp(g, esp) + 0x14));
        /* 486f30 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t29);
        /* 486f34 fld dword ptr [esi + 0xc] */
        const double t30 = (double)ldf((gp(g, esi) + 0xc));
        /* 486f37 fmul dword ptr [esi + 0x14] */
        const double t31 = R(t30 * (double)ldf((gp(g, esi) + 0x14)));
        /* 486f3a fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t31);
        /* 486f3e fld dword ptr [esp + 0x14] */
        const double t32 = (double)ldf((gp(g, esp) + 0x14));
        { const double n0_ = t32; x[0] = n0_; }
        goto L_486f42;
        L_486e7f: COVX(0x486e7f);
        /* 486e7f fld dword ptr [edi] */
        const double t33 = (double)ldf(gp(g, edi));
        /* 486e81 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t33);
        /* 486e85 fld dword ptr [edi + 0x4] */
        const double t34 = (double)ldf((gp(g, edi) + 0x4));
        /* 486e88 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t34);
        /* 486e8c fld dword ptr [edi + 0x8] */
        const double t35 = (double)ldf((gp(g, edi) + 0x8));
        /* 486e8f fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t35);
        /* 486e93 fld dword ptr [edi + 0x20] */
        const double t36 = (double)ldf((gp(g, edi) + 0x20));
        /* 486e96 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t36);
        /* 486e9a fld dword ptr [edi + 0x1c] */
        const double t37 = (double)ldf((gp(g, edi) + 0x1c));
        /* 486e9d fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t37);
        /* 486ea1 fld dword ptr [edi + 0x18] */
        const double t38 = (double)ldf((gp(g, edi) + 0x18));
        /* 486ea4 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t38);
        /* 486ea7 call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x486eacu, 0, 0);
        /* 486eac fld dword ptr [edi + 0x14] */
        const double t39 = (double)ldf((gp(g, edi) + 0x14));
        /* 486eaf fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t39);
        /* 486eb3 fld dword ptr [edi + 0x10] */
        const double t40 = (double)ldf((gp(g, edi) + 0x10));
        /* 486eb6 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t40);
        /* 486eba fld dword ptr [edi + 0xc] */
        const double t41 = (double)ldf((gp(g, edi) + 0xc));
        /* 486ebd jmp 0x486f42 */
        { const double n0_ = t41; x[0] = n0_; }
        goto L_486f42;
        L_486f42: COVX(0x486f42);
        /* 486f42 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 486f45 push 0x0 */
        const uint32_t t42 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 486f47 call 0x42a950 */
        CALL(sub_42a950, 0x42a950u, 0x486f4cu, 0, 0);
        /* 486f4c fld dword ptr [0x8af004] */
        const double t43 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 486f52 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 486f57 fst dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)t43);
        /* 486f5a add esp, 0x10 */
        const uint32_t t44 = (uint32_t)(esp + 0x10u);
        esp = t44;
        /* 486f5d fst dword ptr [eax + 0x2c] */
        stf((gp(g, eax) + 0x2c), (float)t43);
        /* 486f60 fld1  */
        /* 486f62 fstp dword ptr [eax + 0x30] */
        stf((gp(g, eax) + 0x30), (float)1.0);
        /* 486f65 fld dword ptr [0x104dd30] */
        const double t45 = (double)ldf(g + (uint32_t)(0x104dd30u));
        /* 486f6b fstp dword ptr [eax + 0x38] */
        stf((gp(g, eax) + 0x38), (float)t45);
        /* 486f6e fstp dword ptr [eax + 0x3c] */
        stf((gp(g, eax) + 0x3c), (float)t43);
        /* 486f71 fld dword ptr [0xc64b44] */
        const double t46 = (double)ldf(g + (uint32_t)(0xc64b44u));
        /* 486f77 fstp dword ptr [eax + 0x40] */
        stf((gp(g, eax) + 0x40), (float)t46);
        /* 486f7a fld dword ptr [0x1196584] */
        const double t47 = (double)ldf(g + (uint32_t)(0x1196584u));
        /* 486f80 fstp dword ptr [eax + 0x34] */
        stf((gp(g, eax) + 0x34), (float)t47);
        /* 486f83 mov al, -0x1 */
        eax = (eax & ~(0xFFu << 0)) | (((0xffffffffu) & 0xFFu) << 0);
        /* 486f85 mov byte ptr [esp + 0x8], al */
        g[(uint32_t)(esp + 0x8u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 486f89 mov byte ptr [esp + 0x9], al */
        g[(uint32_t)(esp + 0x9u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 486f8d mov byte ptr [esp + 0xa], al */
        g[(uint32_t)(esp + 0xau)] = (u8)(((eax >> 0) & 0xFFu));
        /* 486f91 mov byte ptr [esp + 0xb], al */
        g[(uint32_t)(esp + 0xbu)] = (u8)(((eax >> 0) & 0xFFu));
        /* 486f95 mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 486f99 push eax */
        const uint32_t t48 = eax;
        esp -= 4; wr32(gp(g, esp), t48);
        /* 486f9a mov eax, 0x1 */
        eax = 0x1u;
        /* 486f9f call 0x41f4e0 */
        CALL(sub_41f4e0, 0x41f4e0u, 0x486fa4u, 0, 0);
        /* 486fa4 mov ecx, dword ptr [0x174b468] */
        ecx = rd32(g + (uint32_t)(0x174b468u));
        /* 486faa mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 486fb0 or dword ptr [0x26702e0], ecx */
        const uint32_t t49 = (uint32_t)(rd32(g + (uint32_t)(0x26702e0u)) | ecx);
        wr32(g + (uint32_t)(0x26702e0u), t49);
        /* 486fb6 add esp, 0x4 */
        const uint32_t t50 = (uint32_t)(esp + 0x4u);
        esp = t50;
        /* 486fb9 lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 486fbd lea eax, [esp + 0xc] */
        eax = (uint32_t)(esp + 0xcu);
        /* 486fc1 mov ecx, esi */
        ecx = esi;
        /* 486fc3 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x486fc8u, 0, 0);
        /* 486fc8 fld dword ptr [0x2670534] */
        const double t51 = (double)ldf(g + (uint32_t)(0x2670534u));
        /* 486fce mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 486fd3 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t51);
        /* 486fd7 fld dword ptr [esp + 0x18] */
        const double t52 = (double)ldf((gp(g, esp) + 0x18));
        /* 486fdb lea edx, [esp + 0xc] */
        edx = (uint32_t)(esp + 0xcu);
        /* 486fdf fchs  */
        const double t53 = -t52;
        /* 486fe1 push 0x0 */
        const uint32_t t54 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t54);
        /* 486fe3 fld dword ptr [esp + 0xc] */
        const double t55 = (double)ldf((gp(g, esp) + 0xc));
        /* 486fe7 mov ecx, edx */
        ecx = edx;
        /* 486fe9 fld st(0) */
        /* 486feb fmulp st(2), st */
        const double t56 = R(t53 * t55);
        /* 486fed fxch st(1) */
        /* 486fef fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t56);
        /* 486ff1 fld dword ptr [esp + 0x20] */
        const double t57 = (double)ldf((gp(g, esp) + 0x20));
        /* 486ff5 fchs  */
        const double t58 = -t57;
        /* 486ff7 fmul st, st(1) */
        const double t59 = R(t58 * t55);
        /* 486ff9 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t59);
        /* 486ffc fld dword ptr [esp + 0x24] */
        const double t60 = (double)ldf((gp(g, esp) + 0x24));
        /* 487000 fchs  */
        const double t61 = -t60;
        /* 487002 fmulp st(1), st */
        const double t62 = R(t55 * t61);
        /* 487004 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t62);
        /* 487007 mov eax, esi */
        eax = esi;
        /* 487009 fld dword ptr [esp + 0x10] */
        const double t63 = (double)ldf((gp(g, esp) + 0x10));
        /* 48700d fld qword ptr [0x9063f0] */
        const double t64 = ldd(g + (uint32_t)(0x9063f0u));
        /* 487013 fmul st(1), st */
        const double t65 = R(t63 * t64);
        /* 487015 fxch st(1) */
        /* 487017 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t65);
        /* 48701b fld dword ptr [esp + 0x14] */
        const double t66 = (double)ldf((gp(g, esp) + 0x14));
        /* 48701f fmul st, st(1) */
        const double t67 = R(t66 * t64);
        /* 487021 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t67);
        /* 487025 fmul dword ptr [esp + 0x18] */
        const double t68 = R(t64 * (double)ldf((gp(g, esp) + 0x18)));
        /* 487029 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t68);
        /* 48702d call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x487032u, 0, 0);
        /* 487032 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 487037 fld dword ptr [esp + 0x10] */
        const double t69 = (double)ldf((gp(g, esp) + 0x10));
        /* 48703b fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t69);
        /* 48703d add esp, 0x4 */
        const uint32_t t70 = (uint32_t)(esp + 0x4u);
        esp = t70;
        /* 487040 fld dword ptr [esp + 0x10] */
        const double t71 = (double)ldf((gp(g, esp) + 0x10));
        /* 487044 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t71);
        /* 487047 fld dword ptr [esp + 0x14] */
        const double t72 = (double)ldf((gp(g, esp) + 0x14));
        /* 48704b fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t72);
        /* 48704e xor eax, eax */
        eax = 0u;
        /* 487050 pop edi */
        const uint32_t t73 = rd32(gp(g, esp));
        esp += 4;
        edi = t73;
        /* 487051 pop esi */
        const uint32_t t74 = rd32(gp(g, esp));
        esp += 4;
        esi = t74;
        /* 487052 add esp, 0x1c */
        const uint32_t t75 = (uint32_t)(esp + 0x1cu);
        esp = t75;
        /* 487055 jmp 0x42aa60 */
        fl_z = t75 == 0; fl_s = ((int32_t)t75 < 0);
        goto L_42aa60;
        L_42aa60: COVX(0x42aa60);
        /* 42aa60 mov edx, dword ptr [4*eax + 0x174b468] */
        edx = rd32(g + (uint32_t)(4*eax + 0x174b468u));
        /* 42aa67 shl eax, 0x6 */
        const uint32_t t76 = (uint32_t)(eax << 6);
        eax = t76;
        /* 42aa6a mov eax, dword ptr [eax + 0x25f0120] */
        eax = rd32((gp(g, eax) + 0x25f0120));
        /* 42aa70 or ecx, -0x1 */
        const uint32_t t77 = (uint32_t)(ecx | 0xffffffffu);
        ecx = t77;
        /* 42aa73 cmp edx, 0x1 */
        const uint32_t t78 = edx;
        const uint32_t t79 = 0x1u;
        /* 42aa76 jne 0x42aa7f */
        if (t78 != t79) {
        fl_z = (uint32_t)t78 == (uint32_t)t79; fl_s = ((int32_t)(uint32_t)(t78 - t79) < 0);
        goto L_42aa7f;
        }
        fl_z = (uint32_t)t78 == (uint32_t)t79; fl_s = ((int32_t)(uint32_t)(t78 - t79) < 0);
        goto L_42aa78;
        L_42aa7f: COVX(0x42aa7f);
        /* 42aa7f cmp edx, 0x2 */
        const uint32_t t80 = edx;
        const uint32_t t81 = 0x2u;
        /* 42aa82 jne 0x42aa8c */
        if (t80 != t81) {
        fl_z = (uint32_t)t80 == (uint32_t)t81; fl_s = ((int32_t)(uint32_t)(t80 - t81) < 0);
        goto L_42aa8c;
        }
        fl_z = (uint32_t)t80 == (uint32_t)t81; fl_s = ((int32_t)(uint32_t)(t80 - t81) < 0);
        goto L_42aa84;
        L_42aa78: COVX(0x42aa78);
        /* 42aa78 xor ecx, ecx */
        ecx = 0u;
        /* 42aa7a jmp 0x4240d0 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4240d0;
        L_42aa8c: COVX(0x42aa8c);
        /* 42aa8c cmp edx, 0x4 */
        const uint32_t t82 = edx;
        const uint32_t t83 = 0x4u;
        /* 42aa8f jne 0x42aa99 */
        if (t82 != t83) {
        fl_z = (uint32_t)t82 == (uint32_t)t83; fl_s = ((int32_t)(uint32_t)(t82 - t83) < 0);
        goto L_42aa99;
        }
        fl_z = (uint32_t)t82 == (uint32_t)t83; fl_s = ((int32_t)(uint32_t)(t82 - t83) < 0);
        goto L_42aa91;
        L_42aa84: COVX(0x42aa84);
        /* 42aa84 lea ecx, [edx - 0x1] */
        ecx = (uint32_t)(edx + 0xffffffffu);
        /* 42aa87 jmp 0x4240d0 */
        goto L_4240d0;
        L_4240d0: COVX(0x4240d0);
        if (&sa2v_d3d9_set_light_4240d0 && __builtin_expect(sa2v_d3d9_set_light_4240d0(g, ecx, eax), 1)) { eax = 0u; esp += 4; goto out; }
        /* 4240d0 push esi */
        const uint32_t t84 = esi;
        esp -= 4; wr32(gp(g, esp), t84);
        /* 4240d1 mov esi, ecx */
        esi = ecx;
        /* 4240d3 mov ecx, dword ptr [0x1a557bc] */
        ecx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 4240d9 push edi */
        const uint32_t t85 = edi;
        esp -= 4; wr32(gp(g, esp), t85);
        /* 4240da mov edi, eax */
        edi = eax;
        /* 4240dc mov eax, esi */
        eax = esi;
        /* 4240de shl eax, 0x4 */
        const uint32_t t86 = (uint32_t)(eax << 4);
        eax = t86;
        /* 4240e1 add eax, esi */
        const uint32_t t87 = (uint32_t)(eax + esi);
        eax = t87;
        /* 4240e3 lea eax, [ecx + 4*eax + 0x38] */
        eax = (uint32_t)(ecx + 4*eax + 0x38u);
        /* 4240e7 mov ecx, edi */
        ecx = edi;
        /* 4240e9 call 0x424170 */
        CALL(sub_424170, 0x424170u, 0x4240eeu, 0, 0);
        /* 4240ee mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4240f4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4240f6 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 4240fc push edi */
        const uint32_t t88 = edi;
        esp -= 4; wr32(gp(g, esp), t88);
        /* 4240fd lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 424100 push eax */
        const uint32_t t89 = eax;
        esp -= 4; wr32(gp(g, esp), t89);
        /* 424101 push 0x0 */
        const uint32_t t90 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t90);
        /* 424103 call edx */
        const uint32_t t91 = edx;
        CALLI(t91, 0x424105u, 0, 0);
        /* 424105 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42410b mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 42410d mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424113 lea edx, [edi + 0xc] */
        edx = (uint32_t)(edi + 0xcu);
        /* 424116 push edx */
        const uint32_t t92 = edx;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 424117 lea edx, [esi + 0x18] */
        edx = (uint32_t)(esi + 0x18u);
        /* 42411a push edx */
        const uint32_t t93 = edx;
        esp -= 4; wr32(gp(g, esp), t93);
        /* 42411b push 0x0 */
        const uint32_t t94 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t94);
        /* 42411d call eax */
        const uint32_t t95 = eax;
        CALLI(t95, 0x42411fu, 0, 0);
        /* 42411f mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424125 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 424127 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 42412d lea eax, [edi + 0x18] */
        eax = (uint32_t)(edi + 0x18u);
        /* 424130 push eax */
        const uint32_t t96 = eax;
        esp -= 4; wr32(gp(g, esp), t96);
        /* 424131 lea eax, [esi + 0x1c] */
        eax = (uint32_t)(esi + 0x1cu);
        /* 424134 push eax */
        const uint32_t t97 = eax;
        esp -= 4; wr32(gp(g, esp), t97);
        /* 424135 push 0x0 */
        const uint32_t t98 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t98);
        /* 424137 call edx */
        const uint32_t t99 = edx;
        CALLI(t99, 0x424139u, 0, 0);
        /* 424139 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42413f mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 424141 mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424147 lea edx, [edi + 0x28] */
        edx = (uint32_t)(edi + 0x28u);
        /* 42414a push edx */
        const uint32_t t100 = edx;
        esp -= 4; wr32(gp(g, esp), t100);
        /* 42414b lea edx, [esi + 0x20] */
        edx = (uint32_t)(esi + 0x20u);
        /* 42414e push edx */
        const uint32_t t101 = edx;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 42414f push 0x0 */
        const uint32_t t102 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t102);
        /* 424151 call eax */
        const uint32_t t103 = eax;
        CALLI(t103, 0x424153u, 0, 0);
        /* 424153 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424159 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 42415b mov eax, dword ptr [edx + 0xf4] */
        eax = rd32((gp(g, edx) + 0xf4));
        /* 424161 add edi, 0x38 */
        const uint32_t t104 = (uint32_t)(edi + 0x38u);
        edi = t104;
        /* 424164 push edi */
        const uint32_t t105 = edi;
        esp -= 4; wr32(gp(g, esp), t105);
        /* 424165 add esi, 0x24 */
        const uint32_t t106 = (uint32_t)(esi + 0x24u);
        esi = t106;
        /* 424168 push esi */
        const uint32_t t107 = esi;
        esp -= 4; wr32(gp(g, esp), t107);
        /* 424169 push 0x0 */
        const uint32_t t108 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t108);
        /* 42416b call eax */
        const uint32_t t109 = eax;
        CALLI(t109, 0x42416du, 0, 0);
        /* 42416d pop edi */
        const uint32_t t110 = rd32(gp(g, esp));
        esp += 4;
        edi = t110;
        /* 42416e pop esi */
        const uint32_t t111 = rd32(gp(g, esp));
        esp += 4;
        esi = t111;
        /* 42416f ret  */
        esp += 4;
        goto out;
        L_42aa99: COVX(0x42aa99);
        /* 42aa99 cmp edx, 0x8 */
        const uint32_t t112 = edx;
        const uint32_t t113 = 0x8u;
        /* 42aa9c jne 0x42aaa1 */
        if (t112 != t113) {
        fl_z = (uint32_t)t112 == (uint32_t)t113; fl_s = ((int32_t)(uint32_t)(t112 - t113) < 0);
        goto L_42aaa1;
        }
        fl_z = (uint32_t)t112 == (uint32_t)t113; fl_s = ((int32_t)(uint32_t)(t112 - t113) < 0);
        goto L_42aa9e;
        L_42aa91: COVX(0x42aa91);
        /* 42aa91 lea ecx, [edx - 0x2] */
        ecx = (uint32_t)(edx + 0xfffffffeu);
        /* 42aa94 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aaa1: COVX(0x42aaa1);
        /* 42aaa1 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aa9e: COVX(0x42aa9e);
        /* 42aa9e lea ecx, [edx - 0x5] */
        ecx = (uint32_t)(edx + 0xfffffffbu);
        goto L_42aaa1;
    
out:
    X86C_EPILOGUE
}
void *sub_486e50(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x486E50U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_486e50(s, g, SELF, 1); else body_486e50(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_4eb550(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_4eb550: COVX(0x4eb550);
        /* 4eb550 sub esp, 0x8 */
        const uint32_t t0 = (uint32_t)(esp - 0x8u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 4eb553 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 4eb554 mov eax, esi */
        eax = esi;
        /* 4eb556 call 0x4ee360 */
        CALL(sub_4ee360, 0x4ee360u, 0x4eb55bu, 0, 0);
        /* 4eb55b mov ecx, esi */
        ecx = esi;
        /* 4eb55d imul ecx, ecx, 0x24d8 */
        const uint32_t t3 = (uint32_t)(ecx * 0x24d8u);
        ecx = t3;
        /* 4eb563 lea ebx, [ecx + 0x1dd00ac] */
        ebx = (uint32_t)(ecx + 0x1dd00acu);
        /* 4eb569 fld dword ptr [ecx + 0x1dd0094] */
        const double t4 = (double)ldf((gp(g, ecx) + 0x1dd0094));
        /* 4eb56f fadd dword ptr [ecx + 0x1dd00d4] */
        const double t5 = R(t4 + (double)ldf((gp(g, ecx) + 0x1dd00d4)));
        /* 4eb575 fstp dword ptr [ebx] */
        stf(gp(g, ebx), (float)t5);
        /* 4eb577 fld dword ptr [ecx + 0x1dd0098] */
        const double t6 = (double)ldf((gp(g, ecx) + 0x1dd0098));
        /* 4eb57d fadd dword ptr [ecx + 0x1dd00d8] */
        const double t7 = R(t6 + (double)ldf((gp(g, ecx) + 0x1dd00d8)));
        /* 4eb583 fstp dword ptr [ecx + 0x1dd00b0] */
        stf((gp(g, ecx) + 0x1dd00b0), (float)t7);
        /* 4eb589 fld dword ptr [ecx + 0x1dd009c] */
        const double t8 = (double)ldf((gp(g, ecx) + 0x1dd009c));
        /* 4eb58f fadd dword ptr [ecx + 0x1dd00dc] */
        const double t9 = R(t8 + (double)ldf((gp(g, ecx) + 0x1dd00dc)));
        /* 4eb595 fstp dword ptr [ecx + 0x1dd00b4] */
        stf((gp(g, ecx) + 0x1dd00b4), (float)t9);
        /* 4eb59b fld dword ptr [ecx + 0x1dd00ec] */
        const double t10 = (double)ldf((gp(g, ecx) + 0x1dd00ec));
        /* 4eb5a1 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t10);
        /* 4eb5a5 fld dword ptr [esp + 0x8] */
        const double t11 = (double)ldf((gp(g, esp) + 0x8));
        /* 4eb5a9 fst dword ptr [ecx + 0x1dd00b8] */
        stf((gp(g, ecx) + 0x1dd00b8), (float)t11);
        /* 4eb5af fld dword ptr [ecx + 0x1dd00f0] */
        const double t12 = (double)ldf((gp(g, ecx) + 0x1dd00f0));
        /* 4eb5b5 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t12);
        /* 4eb5b9 fld dword ptr [esp + 0x8] */
        const double t13 = (double)ldf((gp(g, esp) + 0x8));
        /* 4eb5bd fst dword ptr [ecx + 0x1dd00bc] */
        stf((gp(g, ecx) + 0x1dd00bc), (float)t13);
        /* 4eb5c3 fld dword ptr [ecx + 0x1dd00f4] */
        const double t14 = (double)ldf((gp(g, ecx) + 0x1dd00f4));
        /* 4eb5c9 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t14);
        /* 4eb5cd fld dword ptr [esp + 0x8] */
        const double t15 = (double)ldf((gp(g, esp) + 0x8));
        /* 4eb5d1 fst dword ptr [ecx + 0x1dd00c0] */
        stf((gp(g, ecx) + 0x1dd00c0), (float)t15);
        /* 4eb5d7 fld dword ptr [0x8af004] */
        const double t16 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4eb5dd fld st(0) */
        /* 4eb5df fucomp st(4) */
        const unsigned t17 = cmpcc(t16, t11);
        /* 4eb5e1 fnstsw ax */
        ax_sw = X86C_FNSTSW(t17, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4eb5e3 fstp st(3) */
        /* 4eb5e5 test ah, 0x44 */
        /* 4eb5e8 jp 0x4eb60e */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t15; const double n1_ = t13; const double n2_ = t16; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_4eb60e;
        }
        { const double n0_ = t15; const double n1_ = t13; const double n2_ = t16; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_4eb5ea;
        L_4eb60e: COVX(0x4eb60e);
        /* 4eb60e fstp st(2) */
        /* 4eb610 fstp st(0) */
        /* 4eb612 jmp 0x4eb616 */
        goto L_4eb616;
        L_4eb5ea: COVX(0x4eb5ea);
        /* 4eb5ea fld st(2) */
        /* 4eb5ec fucomp st(2) */
        const unsigned t18 = cmpcc(x[2], x[1]);
        /* 4eb5ee fnstsw ax */
        ax_sw = X86C_FNSTSW(t18, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4eb5f0 fstp st(1) */
        /* 4eb5f2 test ah, 0x44 */
        /* 4eb5f5 jp 0x4eb614 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n1_ = x[2]; x[1] = n1_; }
        goto L_4eb614;
        }
        { const double n1_ = x[2]; x[1] = n1_; }
        goto L_4eb5f7;
        L_4eb616: COVX(0x4eb616);
        /* 4eb616 fstp st(0) */
        goto L_4eb618;
        L_4eb614: COVX(0x4eb614);
        /* 4eb614 fstp st(1) */
        goto L_4eb616;
        L_4eb5f7: COVX(0x4eb5f7);
        /* 4eb5f7 fucompp  */
        const unsigned t19 = cmpcc(x[0], x[1]);
        /* 4eb5f9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t19, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4eb5fb test ah, 0x44 */
        /* 4eb5fe jp 0x4eb618 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        goto L_4eb618;
        }
        goto L_4eb600;
        L_4eb618: COVX(0x4eb618);
        /* 4eb618 mov eax, dword ptr [ecx + 0x1dd00e8] */
        eax = rd32((gp(g, ecx) + 0x1dd00e8));
        /* 4eb61e mov edx, dword ptr [ecx + 0x1dcff40] */
        edx = rd32((gp(g, ecx) + 0x1dcff40));
        /* 4eb624 mov dword ptr [ecx + 0x1dd00c4], eax */
        wr32((gp(g, ecx) + 0x1dd00c4), eax);
        /* 4eb62a mov dword ptr [ecx + 0x1dd00c8], edx */
        wr32((gp(g, ecx) + 0x1dd00c8), edx);
        /* 4eb630 call 0x77e0c0 */
        CALL(sub_77e0c0, 0x77e0c0u, 0x4eb635u, 0, 0);
        /* 4eb635 movsx eax, byte ptr [0x1de4660] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4660u)];
        /* 4eb63c pop ebx */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        ebx = t20;
        /* 4eb63d add esp, 0x8 */
        const uint32_t t21 = (uint32_t)(esp + 0x8u);
        esp = t21;
        /* 4eb640 jmp 0x487060 */
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_487060;
        L_4eb600: COVX(0x4eb600);
        /* 4eb600 fld dword ptr [0x109e000] */
        const double t22 = (double)ldf(g + (uint32_t)(0x109e000u));
        /* 4eb606 fstp dword ptr [ecx + 0x1dd00b8] */
        stf((gp(g, ecx) + 0x1dd00b8), (float)t22);
        /* 4eb60c jmp 0x4eb618 */
        goto L_4eb618;
        L_487060: COVX(0x487060);
        /* 487060 sub esp, 0x1c */
        const uint32_t t23 = (uint32_t)(esp - 0x1cu);
        const uint32_t t24 = esp;
        esp = t23;
        /* 487063 push esi */
        const uint32_t t25 = esi;
        esp -= 4; wr32(gp(g, esp), t25);
        /* 487064 push edi */
        const uint32_t t26 = edi;
        esp -= 4; wr32(gp(g, esp), t26);
        /* 487065 lea edi, [eax + 2*eax] */
        edi = (uint32_t)(eax + 2*eax);
        /* 487068 mov esi, eax */
        esi = eax;
        /* 48706a shl edi, 0x4 */
        const uint32_t t27 = (uint32_t)(edi << 4);
        edi = t27;
        /* 48706d shl esi, 0x5 */
        const uint32_t t28 = (uint32_t)(esi << 5);
        esi = t28;
        /* 487070 add edi, 0x1de4420 */
        const uint32_t t29 = (uint32_t)(edi + 0x1de4420u);
        edi = t29;
        /* 487076 add esi, 0x1de4280 */
        const uint32_t t30 = (uint32_t)(esi + 0x1de4280u);
        esi = t30;
        /* 48707c sub esp, 0xc */
        const uint32_t t31 = (uint32_t)(esp - 0xcu);
        const uint32_t t32 = esp;
        esp = t31;
        /* 48707f test byte ptr [edi + 0x24], 0x1 */
        const uint32_t t33 = ((uint32_t)g[(uint32_t)(edi + 0x24u)] & 0x1u);
        /* 487083 je 0x4870c8 */
        if (t33 == 0) {
        fl_z = t33 == 0; fl_s = ((int8_t)t33 < 0);
        goto L_4870c8;
        }
        fl_z = t33 == 0; fl_s = ((int8_t)t33 < 0);
        goto L_487085;
        L_4870c8: COVX(0x4870c8);
        /* 4870c8 fld dword ptr [esi] */
        const double t34 = (double)ldf(gp(g, esi));
        /* 4870ca fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t34);
        /* 4870ce fld dword ptr [esi + 0x4] */
        const double t35 = (double)ldf((gp(g, esi) + 0x4));
        /* 4870d1 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t35);
        /* 4870d5 fld dword ptr [esi + 0x8] */
        const double t36 = (double)ldf((gp(g, esi) + 0x8));
        /* 4870d8 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t36);
        /* 4870dc fld dword ptr [esi + 0x1c] */
        const double t37 = (double)ldf((gp(g, esi) + 0x1c));
        /* 4870df fmul dword ptr [esi + 0x10] */
        const double t38 = R(t37 * (double)ldf((gp(g, esi) + 0x10)));
        /* 4870e2 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t38);
        /* 4870e6 fld dword ptr [esp + 0x14] */
        const double t39 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870ea fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t39);
        /* 4870ee fld dword ptr [esi + 0x10] */
        const double t40 = (double)ldf((gp(g, esi) + 0x10));
        /* 4870f1 fmul dword ptr [esi + 0x18] */
        const double t41 = R(t40 * (double)ldf((gp(g, esi) + 0x18)));
        /* 4870f4 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t41);
        /* 4870f8 fld dword ptr [esp + 0x14] */
        const double t42 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870fc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t42);
        /* 487100 fld dword ptr [esi + 0x14] */
        const double t43 = (double)ldf((gp(g, esi) + 0x14));
        /* 487103 fmul dword ptr [esi + 0x10] */
        const double t44 = R(t43 * (double)ldf((gp(g, esi) + 0x10)));
        /* 487106 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t44);
        /* 48710a fld dword ptr [esp + 0x14] */
        const double t45 = (double)ldf((gp(g, esp) + 0x14));
        /* 48710e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t45);
        /* 487111 call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x487116u, 0, 0);
        /* 487116 fld dword ptr [esi + 0x1c] */
        const double t46 = (double)ldf((gp(g, esi) + 0x1c));
        /* 487119 fmul dword ptr [esi + 0xc] */
        const double t47 = R(t46 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48711c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t47);
        /* 487120 fld dword ptr [esp + 0x14] */
        const double t48 = (double)ldf((gp(g, esp) + 0x14));
        /* 487124 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t48);
        /* 487128 fld dword ptr [esi + 0x18] */
        const double t49 = (double)ldf((gp(g, esi) + 0x18));
        /* 48712b fmul dword ptr [esi + 0xc] */
        const double t50 = R(t49 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48712e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t50);
        /* 487132 fld dword ptr [esp + 0x14] */
        const double t51 = (double)ldf((gp(g, esp) + 0x14));
        /* 487136 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t51);
        /* 48713a fld dword ptr [esi + 0x14] */
        const double t52 = (double)ldf((gp(g, esi) + 0x14));
        /* 48713d fmul dword ptr [esi + 0xc] */
        const double t53 = R(t52 * (double)ldf((gp(g, esi) + 0xc)));
        /* 487140 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t53);
        /* 487144 fld dword ptr [esp + 0x14] */
        const double t54 = (double)ldf((gp(g, esp) + 0x14));
        { const double n0_ = t54; x[0] = n0_; }
        goto L_487148;
        L_487085: COVX(0x487085);
        /* 487085 fld dword ptr [edi] */
        const double t55 = (double)ldf(gp(g, edi));
        /* 487087 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t55);
        /* 48708b fld dword ptr [edi + 0x4] */
        const double t56 = (double)ldf((gp(g, edi) + 0x4));
        /* 48708e fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t56);
        /* 487092 fld dword ptr [edi + 0x8] */
        const double t57 = (double)ldf((gp(g, edi) + 0x8));
        /* 487095 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t57);
        /* 487099 fld dword ptr [edi + 0x20] */
        const double t58 = (double)ldf((gp(g, edi) + 0x20));
        /* 48709c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t58);
        /* 4870a0 fld dword ptr [edi + 0x1c] */
        const double t59 = (double)ldf((gp(g, edi) + 0x1c));
        /* 4870a3 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t59);
        /* 4870a7 fld dword ptr [edi + 0x18] */
        const double t60 = (double)ldf((gp(g, edi) + 0x18));
        /* 4870aa fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t60);
        /* 4870ad call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x4870b2u, 0, 0);
        /* 4870b2 fld dword ptr [edi + 0x14] */
        const double t61 = (double)ldf((gp(g, edi) + 0x14));
        /* 4870b5 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t61);
        /* 4870b9 fld dword ptr [edi + 0x10] */
        const double t62 = (double)ldf((gp(g, edi) + 0x10));
        /* 4870bc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t62);
        /* 4870c0 fld dword ptr [edi + 0xc] */
        const double t63 = (double)ldf((gp(g, edi) + 0xc));
        /* 4870c3 jmp 0x487148 */
        { const double n0_ = t63; x[0] = n0_; }
        goto L_487148;
        L_487148: COVX(0x487148);
        /* 487148 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 48714b push 0x0 */
        const uint32_t t64 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t64);
        /* 48714d call 0x42a950 */
        CALL(sub_42a950, 0x42a950u, 0x487152u, 0, 0);
        /* 487152 fld dword ptr [0x8af004] */
        const double t65 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 487158 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48715d fst dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)t65);
        /* 487160 add esp, 0x10 */
        const uint32_t t66 = (uint32_t)(esp + 0x10u);
        esp = t66;
        /* 487163 fst dword ptr [eax + 0x2c] */
        stf((gp(g, eax) + 0x2c), (float)t65);
        /* 487166 fld1  */
        /* 487168 fstp dword ptr [eax + 0x30] */
        stf((gp(g, eax) + 0x30), (float)1.0);
        /* 48716b fld dword ptr [0x104dd30] */
        const double t67 = (double)ldf(g + (uint32_t)(0x104dd30u));
        /* 487171 fstp dword ptr [eax + 0x38] */
        stf((gp(g, eax) + 0x38), (float)t67);
        /* 487174 fstp dword ptr [eax + 0x3c] */
        stf((gp(g, eax) + 0x3c), (float)t65);
        /* 487177 fld dword ptr [0xc64b44] */
        const double t68 = (double)ldf(g + (uint32_t)(0xc64b44u));
        /* 48717d fstp dword ptr [eax + 0x40] */
        stf((gp(g, eax) + 0x40), (float)t68);
        /* 487180 fld dword ptr [0x1196584] */
        const double t69 = (double)ldf(g + (uint32_t)(0x1196584u));
        /* 487186 fstp dword ptr [eax + 0x34] */
        stf((gp(g, eax) + 0x34), (float)t69);
        /* 487189 mov al, -0x1 */
        eax = (eax & ~(0xFFu << 0)) | (((0xffffffffu) & 0xFFu) << 0);
        /* 48718b mov byte ptr [esp + 0x8], al */
        g[(uint32_t)(esp + 0x8u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48718f mov byte ptr [esp + 0x9], al */
        g[(uint32_t)(esp + 0x9u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487193 mov byte ptr [esp + 0xa], al */
        g[(uint32_t)(esp + 0xau)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487197 mov byte ptr [esp + 0xb], al */
        g[(uint32_t)(esp + 0xbu)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48719b mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 48719f push eax */
        const uint32_t t70 = eax;
        esp -= 4; wr32(gp(g, esp), t70);
        /* 4871a0 mov eax, 0x1 */
        eax = 0x1u;
        /* 4871a5 call 0x41f4e0 */
        CALL(sub_41f4e0, 0x41f4e0u, 0x4871aau, 0, 0);
        /* 4871aa mov ecx, dword ptr [0x174b468] */
        ecx = rd32(g + (uint32_t)(0x174b468u));
        /* 4871b0 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4871b6 or dword ptr [0x26702e0], ecx */
        const uint32_t t71 = (uint32_t)(rd32(g + (uint32_t)(0x26702e0u)) | ecx);
        wr32(g + (uint32_t)(0x26702e0u), t71);
        /* 4871bc add esp, 0x4 */
        const uint32_t t72 = (uint32_t)(esp + 0x4u);
        esp = t72;
        /* 4871bf lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 4871c3 lea eax, [esp + 0xc] */
        eax = (uint32_t)(esp + 0xcu);
        /* 4871c7 mov ecx, esi */
        ecx = esi;
        /* 4871c9 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x4871ceu, 0, 0);
        /* 4871ce fld dword ptr [0x2670534] */
        const double t73 = (double)ldf(g + (uint32_t)(0x2670534u));
        /* 4871d4 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 4871d9 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t73);
        /* 4871dd fld dword ptr [esp + 0x18] */
        const double t74 = (double)ldf((gp(g, esp) + 0x18));
        /* 4871e1 lea edx, [esp + 0xc] */
        edx = (uint32_t)(esp + 0xcu);
        /* 4871e5 fchs  */
        const double t75 = -t74;
        /* 4871e7 push 0x0 */
        const uint32_t t76 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t76);
        /* 4871e9 fld dword ptr [esp + 0xc] */
        const double t77 = (double)ldf((gp(g, esp) + 0xc));
        /* 4871ed mov ecx, edx */
        ecx = edx;
        /* 4871ef fld st(0) */
        /* 4871f1 fmulp st(2), st */
        const double t78 = R(t75 * t77);
        /* 4871f3 fxch st(1) */
        /* 4871f5 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t78);
        /* 4871f7 fld dword ptr [esp + 0x20] */
        const double t79 = (double)ldf((gp(g, esp) + 0x20));
        /* 4871fb fchs  */
        const double t80 = -t79;
        /* 4871fd fmul st, st(1) */
        const double t81 = R(t80 * t77);
        /* 4871ff fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t81);
        /* 487202 fld dword ptr [esp + 0x24] */
        const double t82 = (double)ldf((gp(g, esp) + 0x24));
        /* 487206 fchs  */
        const double t83 = -t82;
        /* 487208 fmulp st(1), st */
        const double t84 = R(t77 * t83);
        /* 48720a fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t84);
        /* 48720d mov eax, esi */
        eax = esi;
        /* 48720f fld dword ptr [esp + 0x10] */
        const double t85 = (double)ldf((gp(g, esp) + 0x10));
        /* 487213 fld qword ptr [0x9063f0] */
        const double t86 = ldd(g + (uint32_t)(0x9063f0u));
        /* 487219 fmul st(1), st */
        const double t87 = R(t85 * t86);
        /* 48721b fxch st(1) */
        /* 48721d fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t87);
        /* 487221 fld dword ptr [esp + 0x14] */
        const double t88 = (double)ldf((gp(g, esp) + 0x14));
        /* 487225 fmul st, st(1) */
        const double t89 = R(t88 * t86);
        /* 487227 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t89);
        /* 48722b fmul dword ptr [esp + 0x18] */
        const double t90 = R(t86 * (double)ldf((gp(g, esp) + 0x18)));
        /* 48722f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t90);
        /* 487233 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x487238u, 0, 0);
        /* 487238 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48723d fld dword ptr [esp + 0x10] */
        const double t91 = (double)ldf((gp(g, esp) + 0x10));
        /* 487241 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t91);
        /* 487243 add esp, 0x4 */
        const uint32_t t92 = (uint32_t)(esp + 0x4u);
        esp = t92;
        /* 487246 fld dword ptr [esp + 0x10] */
        const double t93 = (double)ldf((gp(g, esp) + 0x10));
        /* 48724a fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t93);
        /* 48724d fld dword ptr [esp + 0x14] */
        const double t94 = (double)ldf((gp(g, esp) + 0x14));
        /* 487251 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t94);
        /* 487254 xor eax, eax */
        eax = 0u;
        /* 487256 pop edi */
        const uint32_t t95 = rd32(gp(g, esp));
        esp += 4;
        edi = t95;
        /* 487257 pop esi */
        const uint32_t t96 = rd32(gp(g, esp));
        esp += 4;
        esi = t96;
        /* 487258 add esp, 0x1c */
        const uint32_t t97 = (uint32_t)(esp + 0x1cu);
        esp = t97;
        /* 48725b jmp 0x42aa60 */
        fl_z = t97 == 0; fl_s = ((int32_t)t97 < 0);
        goto L_42aa60;
        L_42aa60: COVX(0x42aa60);
        /* 42aa60 mov edx, dword ptr [4*eax + 0x174b468] */
        edx = rd32(g + (uint32_t)(4*eax + 0x174b468u));
        /* 42aa67 shl eax, 0x6 */
        const uint32_t t98 = (uint32_t)(eax << 6);
        eax = t98;
        /* 42aa6a mov eax, dword ptr [eax + 0x25f0120] */
        eax = rd32((gp(g, eax) + 0x25f0120));
        /* 42aa70 or ecx, -0x1 */
        const uint32_t t99 = (uint32_t)(ecx | 0xffffffffu);
        ecx = t99;
        /* 42aa73 cmp edx, 0x1 */
        const uint32_t t100 = edx;
        const uint32_t t101 = 0x1u;
        /* 42aa76 jne 0x42aa7f */
        if (t100 != t101) {
        fl_z = (uint32_t)t100 == (uint32_t)t101; fl_s = ((int32_t)(uint32_t)(t100 - t101) < 0);
        goto L_42aa7f;
        }
        fl_z = (uint32_t)t100 == (uint32_t)t101; fl_s = ((int32_t)(uint32_t)(t100 - t101) < 0);
        goto L_42aa78;
        L_42aa7f: COVX(0x42aa7f);
        /* 42aa7f cmp edx, 0x2 */
        const uint32_t t102 = edx;
        const uint32_t t103 = 0x2u;
        /* 42aa82 jne 0x42aa8c */
        if (t102 != t103) {
        fl_z = (uint32_t)t102 == (uint32_t)t103; fl_s = ((int32_t)(uint32_t)(t102 - t103) < 0);
        goto L_42aa8c;
        }
        fl_z = (uint32_t)t102 == (uint32_t)t103; fl_s = ((int32_t)(uint32_t)(t102 - t103) < 0);
        goto L_42aa84;
        L_42aa78: COVX(0x42aa78);
        /* 42aa78 xor ecx, ecx */
        ecx = 0u;
        /* 42aa7a jmp 0x4240d0 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4240d0;
        L_42aa8c: COVX(0x42aa8c);
        /* 42aa8c cmp edx, 0x4 */
        const uint32_t t104 = edx;
        const uint32_t t105 = 0x4u;
        /* 42aa8f jne 0x42aa99 */
        if (t104 != t105) {
        fl_z = (uint32_t)t104 == (uint32_t)t105; fl_s = ((int32_t)(uint32_t)(t104 - t105) < 0);
        goto L_42aa99;
        }
        fl_z = (uint32_t)t104 == (uint32_t)t105; fl_s = ((int32_t)(uint32_t)(t104 - t105) < 0);
        goto L_42aa91;
        L_42aa84: COVX(0x42aa84);
        /* 42aa84 lea ecx, [edx - 0x1] */
        ecx = (uint32_t)(edx + 0xffffffffu);
        /* 42aa87 jmp 0x4240d0 */
        goto L_4240d0;
        L_4240d0: COVX(0x4240d0);
        if (&sa2v_d3d9_set_light_4240d0 && __builtin_expect(sa2v_d3d9_set_light_4240d0(g, ecx, eax), 1)) { eax = 0u; esp += 4; goto out; }
        /* 4240d0 push esi */
        const uint32_t t106 = esi;
        esp -= 4; wr32(gp(g, esp), t106);
        /* 4240d1 mov esi, ecx */
        esi = ecx;
        /* 4240d3 mov ecx, dword ptr [0x1a557bc] */
        ecx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 4240d9 push edi */
        const uint32_t t107 = edi;
        esp -= 4; wr32(gp(g, esp), t107);
        /* 4240da mov edi, eax */
        edi = eax;
        /* 4240dc mov eax, esi */
        eax = esi;
        /* 4240de shl eax, 0x4 */
        const uint32_t t108 = (uint32_t)(eax << 4);
        eax = t108;
        /* 4240e1 add eax, esi */
        const uint32_t t109 = (uint32_t)(eax + esi);
        eax = t109;
        /* 4240e3 lea eax, [ecx + 4*eax + 0x38] */
        eax = (uint32_t)(ecx + 4*eax + 0x38u);
        /* 4240e7 mov ecx, edi */
        ecx = edi;
        /* 4240e9 call 0x424170 */
        CALL(sub_424170, 0x424170u, 0x4240eeu, 0, 0);
        /* 4240ee mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4240f4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4240f6 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 4240fc push edi */
        const uint32_t t110 = edi;
        esp -= 4; wr32(gp(g, esp), t110);
        /* 4240fd lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 424100 push eax */
        const uint32_t t111 = eax;
        esp -= 4; wr32(gp(g, esp), t111);
        /* 424101 push 0x0 */
        const uint32_t t112 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t112);
        /* 424103 call edx */
        const uint32_t t113 = edx;
        CALLI(t113, 0x424105u, 0, 0);
        /* 424105 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42410b mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 42410d mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424113 lea edx, [edi + 0xc] */
        edx = (uint32_t)(edi + 0xcu);
        /* 424116 push edx */
        const uint32_t t114 = edx;
        esp -= 4; wr32(gp(g, esp), t114);
        /* 424117 lea edx, [esi + 0x18] */
        edx = (uint32_t)(esi + 0x18u);
        /* 42411a push edx */
        const uint32_t t115 = edx;
        esp -= 4; wr32(gp(g, esp), t115);
        /* 42411b push 0x0 */
        const uint32_t t116 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t116);
        /* 42411d call eax */
        const uint32_t t117 = eax;
        CALLI(t117, 0x42411fu, 0, 0);
        /* 42411f mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424125 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 424127 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 42412d lea eax, [edi + 0x18] */
        eax = (uint32_t)(edi + 0x18u);
        /* 424130 push eax */
        const uint32_t t118 = eax;
        esp -= 4; wr32(gp(g, esp), t118);
        /* 424131 lea eax, [esi + 0x1c] */
        eax = (uint32_t)(esi + 0x1cu);
        /* 424134 push eax */
        const uint32_t t119 = eax;
        esp -= 4; wr32(gp(g, esp), t119);
        /* 424135 push 0x0 */
        const uint32_t t120 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t120);
        /* 424137 call edx */
        const uint32_t t121 = edx;
        CALLI(t121, 0x424139u, 0, 0);
        /* 424139 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42413f mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 424141 mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424147 lea edx, [edi + 0x28] */
        edx = (uint32_t)(edi + 0x28u);
        /* 42414a push edx */
        const uint32_t t122 = edx;
        esp -= 4; wr32(gp(g, esp), t122);
        /* 42414b lea edx, [esi + 0x20] */
        edx = (uint32_t)(esi + 0x20u);
        /* 42414e push edx */
        const uint32_t t123 = edx;
        esp -= 4; wr32(gp(g, esp), t123);
        /* 42414f push 0x0 */
        const uint32_t t124 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t124);
        /* 424151 call eax */
        const uint32_t t125 = eax;
        CALLI(t125, 0x424153u, 0, 0);
        /* 424153 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424159 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 42415b mov eax, dword ptr [edx + 0xf4] */
        eax = rd32((gp(g, edx) + 0xf4));
        /* 424161 add edi, 0x38 */
        const uint32_t t126 = (uint32_t)(edi + 0x38u);
        edi = t126;
        /* 424164 push edi */
        const uint32_t t127 = edi;
        esp -= 4; wr32(gp(g, esp), t127);
        /* 424165 add esi, 0x24 */
        const uint32_t t128 = (uint32_t)(esi + 0x24u);
        esi = t128;
        /* 424168 push esi */
        const uint32_t t129 = esi;
        esp -= 4; wr32(gp(g, esp), t129);
        /* 424169 push 0x0 */
        const uint32_t t130 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t130);
        /* 42416b call eax */
        const uint32_t t131 = eax;
        CALLI(t131, 0x42416du, 0, 0);
        /* 42416d pop edi */
        const uint32_t t132 = rd32(gp(g, esp));
        esp += 4;
        edi = t132;
        /* 42416e pop esi */
        const uint32_t t133 = rd32(gp(g, esp));
        esp += 4;
        esi = t133;
        /* 42416f ret  */
        esp += 4;
        goto out;
        L_42aa99: COVX(0x42aa99);
        /* 42aa99 cmp edx, 0x8 */
        const uint32_t t134 = edx;
        const uint32_t t135 = 0x8u;
        /* 42aa9c jne 0x42aaa1 */
        if (t134 != t135) {
        fl_z = (uint32_t)t134 == (uint32_t)t135; fl_s = ((int32_t)(uint32_t)(t134 - t135) < 0);
        goto L_42aaa1;
        }
        fl_z = (uint32_t)t134 == (uint32_t)t135; fl_s = ((int32_t)(uint32_t)(t134 - t135) < 0);
        goto L_42aa9e;
        L_42aa91: COVX(0x42aa91);
        /* 42aa91 lea ecx, [edx - 0x2] */
        ecx = (uint32_t)(edx + 0xfffffffeu);
        /* 42aa94 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aaa1: COVX(0x42aaa1);
        /* 42aaa1 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aa9e: COVX(0x42aa9e);
        /* 42aa9e lea ecx, [edx - 0x5] */
        ecx = (uint32_t)(edx + 0xfffffffbu);
        goto L_42aaa1;
    
out:
    X86C_EPILOGUE
}
/* Wave 29A: direct native 0x4EB550 (camera view + viewport + memoised projection + tail fast_487060; skips redundant 0x487060 #1 & 0x42B230 #1, zero CALLI) */
extern int sa2v_d3d9_cam_apply_vp_proj(uint32_t vp_x, uint32_t vp_y, uint32_t vp_w, uint32_t vp_h,
                                       int32_t sc_l, int32_t sc_t, int32_t sc_r, int32_t sc_b,
                                       const float proj16[16]) __attribute__((weak));

static struct {
    int32_t  fov;
    uint32_t sw_b, sh_b, scrw_b, scrh_b, h_px;
    int32_t  vfov_bams;
    uint32_t vp_w, vp_h;
    int32_t  sc_w, sc_h;
    float    proj[16], proj_rh[16];
    float    v50, v54, aspect, v31c, v324, dist, v300, v304, v310, v314, ar;
    uint8_t  valid;
} s_cam_proj_m;

static int fast_4eb550(u8 *s, u8 *g) {
    if (!&sa2v_d3d9_cam_apply_vp_proj || !&sa2v_d3d9_chao_vsf1 || !&sa2v_d3d9_set_light_4240d0) return 0;
    if (!g[0x0174AFE2u] && rd32(g + 0x01DD946Cu) != 1u) return 0;
    const uint32_t cam_idx = rd32(s + N_ESI);
    if (cam_idx >= 4u) return 0;
    const uint32_t self = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
    const uint32_t L = rd32(g + 0x025F0120u), M_old = rd32(g + 0x01A557FCu);
    const uint32_t M_base = rd32(g + 0x0267053Cu), scr = rd32(g + 0x025EFFC0u);
    if (self < 0x10000u || rs < 0x10000u || L < 0x10000u ||
        M_old < 0x10000u || M_base < 0x10000u || scr < 0x10000u) return 0;
    const uint32_t vt = rd32(g + self);
    if (vt < 0x10000u ||
        rd32(g + vt + 0x6Cu) != 0x00868A50u || rd32(g + vt + 0x74u) != 0x00868970u ||
        rd32(g + vt + 0xF0u) != 0x00866DE0u || rd32(g + vt + 0xF4u) != 0x00866E30u) return 0;
    const uint32_t lb = rd32(g + 0x0174B468u);
    if (lb != 1u && lb != 2u && lb != 4u && lb != 8u) return 0;

    const float cx = ldf(g + 0x00C773A0u), cy = ldf(g + 0x00C773A4u);
    const float sw = ldf(g + 0x00905914u), sh = ldf(g + 0x00905928u);
    const float scrw = ldf(g + 0x0174BA64u), scrh = ldf(g + 0x0174BA68u);
    if (!(sw > 0.0f && sh > 0.0f && scrw > 0.0f && scrh > 0.0f)) return 0;

    const uint32_t cbase = cam_idx * 0x24D8u;
    const int32_t fov = (int32_t)rd32(g + cbase + 0x01DCFF40u);
    const uint32_t h_px = rd16z(g + scr + 8u);
    const uint32_t sw_b = rd32(g + 0x00905914u), sh_b = rd32(g + 0x00905928u);
    const uint32_t scrw_b = rd32(g + 0x0174BA64u), scrh_b = rd32(g + 0x0174BA68u);

    if (__builtin_expect(!s_cam_proj_m.valid || s_cam_proj_m.fov != fov ||
        s_cam_proj_m.sw_b != sw_b || s_cam_proj_m.sh_b != sh_b ||
        s_cam_proj_m.scrw_b != scrw_b || s_cam_proj_m.scrh_b != scrh_b ||
        s_cam_proj_m.h_px != h_px, 0)) {
        const float near_z = 1.0f, far_z = ldf(g + 0x00905060u);
        const float sx = (float)((double)scrw / 640.0), sy = (float)((double)scrh / 480.0);
        const float ar = sx / sy;
        const float aspect = sw / sh;
        const float eff_aspect = ar * aspect;
        const float half_fov_rad = (float)((double)(fov / 2) * 9.587378008291125e-5);
        const float tv = __builtin_tanf(half_fov_rad);
        const float v_rad = __builtin_atanf(tv * (sh / sw));
        const int32_t vfov_bams = (int32_t)((double)v_rad * 10430.38043493439) * 2;
        const float vfov_rad = (float)((double)vfov_bams * 9.587378008291125e-5);
        const float t = __builtin_tanf((float)((double)vfov_rad * 0.5));
        const float yscale = 1.0f / t;
        const float xscale = 1.0f / (t * eff_aspect);
        const float qz = (-far_z) / (far_z - near_z);
        const float qzn = ((-far_z) * near_z) / (far_z - near_z);
        memset(s_cam_proj_m.proj, 0, sizeof s_cam_proj_m.proj);
        s_cam_proj_m.proj[0] = xscale; s_cam_proj_m.proj[5] = yscale;
        s_cam_proj_m.proj[10] = qz;    s_cam_proj_m.proj[11] = qzn;
        s_cam_proj_m.proj[14] = -1.0f;
        const float asp_back = eff_aspect * (sy / sx);
        memset(s_cam_proj_m.proj_rh, 0, sizeof s_cam_proj_m.proj_rh);
        s_cam_proj_m.proj_rh[0] = yscale / asp_back; s_cam_proj_m.proj_rh[5] = yscale;
        s_cam_proj_m.proj_rh[10] = far_z / (near_z - far_z); s_cam_proj_m.proj_rh[11] = -1.0f;
        s_cam_proj_m.proj_rh[14] = (near_z * far_z) / (near_z - far_z);
        const float v50 = (float)((double)h_px * (double)yscale * 0.5);
        const float v31c = aspect / (sw / sh);
        const float dist = (float)(((double)sw / (double)v31c) / (double)(tv + tv));
        s_cam_proj_m.fov = fov; s_cam_proj_m.sw_b = sw_b; s_cam_proj_m.sh_b = sh_b;
        s_cam_proj_m.scrw_b = scrw_b; s_cam_proj_m.scrh_b = scrh_b; s_cam_proj_m.h_px = h_px;
        s_cam_proj_m.vfov_bams = vfov_bams;
        s_cam_proj_m.vp_w = (uint32_t)(int32_t)((double)sw * (double)sx + 0.10000000149011612);
        s_cam_proj_m.vp_h = (uint32_t)(int32_t)((double)sh * (double)sy + 0.10000000149011612);
        s_cam_proj_m.sc_w = (int32_t)(sw * sx);
        s_cam_proj_m.sc_h = (int32_t)(sh * sy);
        s_cam_proj_m.v50 = v50; s_cam_proj_m.v54 = 1.0f / v50;
        s_cam_proj_m.aspect = aspect; s_cam_proj_m.v31c = v31c; s_cam_proj_m.v324 = 1.0f / aspect;
        s_cam_proj_m.dist = dist; s_cam_proj_m.v300 = dist * v31c; s_cam_proj_m.v304 = -dist;
        s_cam_proj_m.v310 = 1.0f / s_cam_proj_m.v300; s_cam_proj_m.v314 = 1.0f / s_cam_proj_m.v304;
        s_cam_proj_m.ar = ar; s_cam_proj_m.valid = 1;
    }

    const float hw = sw * 0.5f, hh = sh * 0.5f;
    const float vpx_f = cx - hw, vpy_f = cy - hh;
    const float sx = (float)((double)scrw / 640.0), sy = (float)((double)scrh / 480.0);
    const uint32_t vp_x = (uint32_t)(int32_t)((double)vpx_f * (double)sx + 0.10000000149011612);
    const uint32_t vp_y = (uint32_t)(int32_t)((double)vpy_f * (double)sy + 0.10000000149011612);
    const int32_t sc_l = (int32_t)(vpx_f * sx), sc_t = (int32_t)(vpy_f * sy);

    if (!sa2v_d3d9_cam_apply_vp_proj(vp_x, vp_y, s_cam_proj_m.vp_w, s_cam_proj_m.vp_h,
                                     sc_l, sc_t, sc_l + s_cam_proj_m.sc_w, sc_t + s_cam_proj_m.sc_h,
                                     s_cam_proj_m.proj)) return 0;

    const float f0 = ldf(g + 0x0173A128u), f1 = ldf(g + 0x0173A12Cu);
    const float f2 = ldf(g + 0x0173A130u), f3 = ldf(g + 0x0173A134u);
    stf(g + 0x01945830u, f2 - f0); stf(g + 0x01945834u, f3 - f1);
    stf(g + 0x01945838u, ldf(g + 0x0173A138u)); stf(g + 0x0194583Cu, ldf(g + 0x0173A13Cu));
    stf(g + 0x01945840u, ldf(g + 0x0173A140u)); stf(g + 0x01945844u, ldf(g + 0x0173A144u));
    stf(g + 0x01945848u, (float)((double)f0 * 0.03125));
    stf(g + 0x0194584Cu, (float)((double)f1 * 0.03125));
    stf(g + 0x01945850u, (float)((double)(f2 - 1.0f) * 0.03125));
    stf(g + 0x01945854u, (float)((double)(f3 - 1.0f) * 0.03125));

    const float v578 = vpx_f, v57c = vpy_f, v580 = (cx + hw) - 1.0f, v584 = (cy + hh) - 1.0f;
    stf(g + 0x02670300u, s_cam_proj_m.v300); stf(g + 0x02670304u, s_cam_proj_m.v304);
    stf(g + 0x02670308u, cx);                stf(g + 0x0267030Cu, cy);
    stf(g + 0x02670310u, s_cam_proj_m.v310); stf(g + 0x02670314u, s_cam_proj_m.v314);
    stf(g + 0x02670318u, s_cam_proj_m.dist); stf(g + 0x0267031Cu, s_cam_proj_m.v31c);
    stf(g + 0x02670320u, 1.0f);              stf(g + 0x02670324u, s_cam_proj_m.v324);
    stf(g + 0x02670328u, sw);                stf(g + 0x0267032Cu, sh);
    stf(g + 0x02670560u, ldf(g + 0x00905060u)); stf(g + 0x02670564u, 1.0f);
    stf(g + 0x02670568u, (v580 - cx) * s_cam_proj_m.ar);
    stf(g + 0x0267056Cu, (v578 - cx) * s_cam_proj_m.ar);
    stf(g + 0x02670570u, v584 - cy);         stf(g + 0x02670574u, v57c - cy);
    stf(g + 0x02670578u, v578);              stf(g + 0x0267057Cu, v57c);
    stf(g + 0x02670580u, v580);              stf(g + 0x02670584u, v584);
    wr32(g + 0x025EFEE8u, (uint32_t)fov);
    wr32(g + 0x025EFEE4u, (uint32_t)s_cam_proj_m.vfov_bams);
    memcpy(g + 0x025EFF00u, s_cam_proj_m.proj, 64);
    memcpy(g + 0x01AF18C0u, s_cam_proj_m.proj_rh, 64);
    memcpy(g + rs + 0x368u, s_cam_proj_m.proj, 64);
    wr32(g + 0x025EFF40u, 0u);
    stf(g + 0x025EFF44u, 1.0f); stf(g + 0x025EFF48u, ldf(g + 0x00905060u));
    stf(g + 0x025EFF4Cu, s_cam_proj_m.aspect);
    stf(g + 0x025EFF50u, s_cam_proj_m.v50); stf(g + 0x025EFF54u, s_cam_proj_m.v54);

    const float ex = ldf(g + cbase + 0x01DD0094u) + ldf(g + cbase + 0x01DD00D4u);
    const float ey = ldf(g + cbase + 0x01DD0098u) + ldf(g + cbase + 0x01DD00D8u);
    const float ez = ldf(g + cbase + 0x01DD009Cu) + ldf(g + cbase + 0x01DD00DCu);
    float dx = ldf(g + cbase + 0x01DD00ECu), dy = ldf(g + cbase + 0x01DD00F0u), dz = ldf(g + cbase + 0x01DD00F4u);
    stf(g + cbase + 0x01DD00ACu, ex); stf(g + cbase + 0x01DD00B0u, ey); stf(g + cbase + 0x01DD00B4u, ez);
    stf(g + cbase + 0x01DD00B8u, dx); stf(g + cbase + 0x01DD00BCu, dy); stf(g + cbase + 0x01DD00C0u, dz);
    if (dx == 0.0f && dy == 0.0f && dz == 0.0f) { dx = ldf(g + 0x0109E000u); stf(g + cbase + 0x01DD00B8u, dx); }
    const int32_t roll_raw = (int32_t)rd32(g + cbase + 0x01DD00E8u);
    wr32(g + cbase + 0x01DD00C4u, (uint32_t)roll_raw);
    wr32(g + cbase + 0x01DD00C8u, (uint32_t)fov);

    const float ux = (dx == 0.0f && dz == 0.0f) ? 1.1920928955078125e-7f : 0.0f;
    float zx = ex - (ex + dx), zy = ey - (ey + dy), zz = ez - (ez + dz);
    float zl = __builtin_sqrtf(zx * zx + zy * zy + zz * zz);
    if (zl > 1.1920928955078125e-7f) { const float iz = 1.0f / zl; zx *= iz; zy *= iz; zz *= iz; }
    else { zx = zy = zz = 0.0f; }
    float xx = zz, xy = -ux * zz, xz = ux * zy - zx;
    float xl = __builtin_sqrtf(xx * xx + xy * xy + xz * xz);
    if (xl > 1.1920928955078125e-7f) { const float ix = 1.0f / xl; xx *= ix; xy *= ix; xz *= ix; }
    else { xx = xy = xz = 0.0f; }
    const float yx = zy * xz - zz * xy, yy = zz * xx - zx * xz, yz = zx * xy - zy * xx;
    float r0[4] = { xx, xy, xz, -(xx * ex + xy * ey + xz * ez) };
    float r1[4] = { yx, yy, yz, -(yx * ex + yy * ey + yz * ez) };
    const float r2[4] = { zx, zy, zz, -(zx * ex + zy * ey + zz * ez) };
    if (roll_raw != 0) {
        const uint32_t neg_roll = (uint32_t)(-roll_raw);
        uint32_t ta, tc, td;
        const float sr = trig_sin(g, rd32(s + N_ESP), 0u, neg_roll, 1, &ta, &tc, &td);
        const float cr = trig_cos(g, rd32(s + N_ESP), 0u, neg_roll, 1, &ta, &tc, &td);
        for (int j = 0; j < 4; j++) {
            const float a = r0[j], b = r1[j];
            r0[j] = cr * a - sr * b;
            r1[j] = sr * a + cr * b;
        }
    }
    u8 *mo = g + M_old;
    for (int j = 0; j < 4; j++) {
        stf(mo + 4 * j, r0[j]); stf(mo + 16 + 4 * j, r1[j]); stf(mo + 32 + 4 * j, r2[j]);
    }
    wr32(g + 0x01A557FCu, M_base);

    wr32(s + N_EAX, (uint32_t)(int32_t)(int8_t)g[0x01DE4660u]);
    return fast_487060(s, g);
}
void *sub_4eb550(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4EB550U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) {
        if (__builtin_expect(fast_4eb550(s, g), 1)) return memory;
        body_4eb550(s, g, SELF, 1);
    } else {
        body_4eb550(s, g, SELF, 0);
    }
    return memory;
}
static inline __attribute__((always_inline)) void body_4eb8a0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_4eb8a0: COVX(0x4eb8a0);
        /* 4eb8a0 mov eax, dword ptr [0x174b038] */
        eax = rd32(g + (uint32_t)(0x174b038u));
        /* 4eb8a5 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 4eb8a6 cmp dword ptr [0x1a5a788], eax */
        const uint32_t t1 = rd32(g + (uint32_t)(0x1a5a788u));
        const uint32_t t2 = eax;
        /* 4eb8ac je 0x4eb8b2 */
        if (t1 == t2) {
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_4eb8b2;
        }
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_4eb8ae;
        L_4eb8b2: COVX(0x4eb8b2);
        /* 4eb8b2 mov esi, dword ptr [0x1a5a78c] */
        esi = rd32(g + (uint32_t)(0x1a5a78cu));
        /* 4eb8b8 inc esi */
        const uint32_t t3 = (uint32_t)(esi + 1u);
        esi = t3;
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_4eb8b9;
        L_4eb8ae: COVX(0x4eb8ae);
        /* 4eb8ae xor esi, esi */
        esi = 0u;
        /* 4eb8b0 jmp 0x4eb8b9 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4eb8b9;
        L_4eb8b9: COVX(0x4eb8b9);
        /* 4eb8b9 mov dword ptr [0x1a5a78c], esi */
        wr32(g + (uint32_t)(0x1a5a78cu), esi);
        /* 4eb8bf mov dword ptr [0x1a5a788], eax */
        wr32(g + (uint32_t)(0x1a5a788u), eax);
        /* 4eb8c4 mov dword ptr [0x1dd92a0], esi */
        wr32(g + (uint32_t)(0x1dd92a0u), esi);
        /* 4eb8ca call 0x4eb550 */
        CALL(sub_4eb550, 0x4eb550u, 0x4eb8cfu, 0, 0);
        /* 4eb8cf mov dword ptr [0x1a5a798], 0x0 */
        wr32(g + (uint32_t)(0x1a5a798u), 0x0u);
        /* 4eb8d9 pop esi */
        const uint32_t t4 = rd32(gp(g, esp));
        esp += 4;
        esi = t4;
        /* 4eb8da ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_4eb8a0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4EB8A0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_4eb8a0(s, g, SELF, 1); else body_4eb8a0(s, g, SELF, 0);
    return memory;
}
static inline int sa2v_chao_cone_cull(u8 *g, uint32_t task, float rx, float y_off, int write_dist) {
    /* Fast scale-invariant 126.5-deg front-cone frustum cull for Chao Race audience/props (0x569dc0 / 0x569b80 / 0x56a9b0).
     * Returns 1 if definitely outside view (safe to skip), 0 if inside cone or close to camera. */
    if (!task) return 0;
    const uint32_t cidx = rd32(g + 0x1dd92a0u);
    if (cidx > 3u) return 0;
    const uint32_t cam = rd32(g + 0x1dd92b0u + 4u * cidx);
    const uint32_t ent = rd32(g + task + 0x34u);
    if (!cam || !ent) return 0;
    const float dx = ldf(g + ent + 0x14u) - ldf(g + cam + 0x0u);
    const float dy = (ldf(g + ent + 0x18u) + y_off) - ldf(g + cam + 0x4u);
    const float dz = ldf(g + ent + 0x1cu) - ldf(g + cam + 0x8u);
    const float d2 = dx * dx + dy * dy + dz * dz;
    if (write_dist) {
        const uint32_t co2 = rd32(g + task + 0x3cu);
        if (co2) stf(g + co2 + 0x30u, sqrtf(d2));
    }
    const float rkeep = rx + 8.0f;
    if (d2 <= rkeep * rkeep) return 0;
    const float farz = ldf(g + 0x02670560u);
    if (farz > 50.0f) {
        const float fm = farz + rkeep;
        if (d2 > fm * fm) return 1;
    }
    const float fx = ldf(g + cam + 0x18u), fy = ldf(g + cam + 0x1cu), fz = ldf(g + cam + 0x20u);
    const float f2 = fx * fx + fy * fy + fz * fz;
    if (f2 < 0.0001f) return 0;
    const float dot = fx * dx + fy * dy + fz * dz;
    if (dot <= 0.0f) return 1;
    /* Wave 8: 84-deg full cone (cos(42 deg)^2 = 0.55) — 5+ deg wider than 16:9 corners, zero clipping */
    if (d2 > 400.0f && (dot * dot) < (0.55f * f2 * d2)) return 1;
    return 0;
}

static inline __attribute__((always_inline)) void body_569dc0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_569dc0: COVX(0x569dc0);
        if (sa2v_chao_cone_cull(g, rd32(gp(g, esp) + 4u), 20.0f, 0.0f, 0)) {
            esp += 4;
            goto out;
        }
        /* 569dc0 sub esp, 0x30 */
        const uint32_t t0 = (uint32_t)(esp - 0x30u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 569dc3 mov eax, dword ptr [esp + 0x34] */
        eax = rd32((gp(g, esp) + 0x34));
        /* 569dc7 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 569dc8 mov ebx, dword ptr [eax + 0x34] */
        ebx = rd32((gp(g, eax) + 0x34));
        /* 569dcb fld dword ptr [ebx + 0x20] */
        const double t3 = (double)ldf((gp(g, ebx) + 0x20));
        /* 569dce movsx eax, byte ptr [0x1de4664] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4664u)];
        /* 569dd5 fadd qword ptr [0x904dc0] */
        const double t4 = R(t3 + ldd(g + (uint32_t)(0x904dc0u)));
        /* 569ddb push ebp */
        const uint32_t t5 = ebp;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 569ddc push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 569ddd push edi */
        const uint32_t t7 = edi;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 569dde fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t4);
        /* 569de2 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x569de7u, 0, 0);
        /* 569de7 call 0x53a9b0 */
        CALL(sub_53a9b0, 0x53a9b0u, 0x569decu, 0, 0);
        /* 569dec mov eax, dword ptr [eax + 0x4] */
        eax = rd32((gp(g, eax) + 0x4));
        /* 569def sub eax, 0x0 */
        const uint32_t t8 = (uint32_t)(eax - 0x0u);
        const uint32_t t9 = eax;
        eax = t8;
        /* 569df2 je 0x569fc4 */
        if (t8 == 0) {
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_569fc4;
        }
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_569df8;
        L_569fc4: COVX(0x569fc4);
        /* 569fc4 mov eax, dword ptr [ebx + 0x8] */
        eax = rd32((gp(g, ebx) + 0x8));
        /* 569fc7 cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 569fc8 mov ecx, 0xe */
        ecx = 0xeu;
        /* 569fcd idiv ecx */
        const uint32_t t10 = ecx;
        const uint64_t t11 = ((uint64_t)edx << 32) | eax;
        if ((int32_t)t10 == 0 || ((int32_t)t10 == -1 && t11 == 0x8000000000000000ull) || (int64_t)t11 / (int32_t)t10 != (int32_t)((int64_t)t11 / (int32_t)t10)) { X86C_DIVERR(0x569fcfu); }
        eax = (uint32_t)(int32_t)((int64_t)t11 / (int32_t)t10); edx = (uint32_t)(int32_t)((int64_t)t11 % (int32_t)t10);
        /* 569fcf mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 569fd5 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 569fd8 mov ebp, edx */
        ebp = edx;
        /* 569fda mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 569fe0 mov dword ptr [edx + 0x20], 0x1361d10 */
        wr32((gp(g, edx) + 0x20), 0x1361d10u);
        /* 569fe7 cmp eax, dword ptr [0x2670588] */
        const uint32_t t12 = eax;
        const uint32_t t13 = rd32(g + (uint32_t)(0x2670588u));
        /* 569fed ja 0x56a000 */
        if (t12 > t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_56a000;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_569fef;
        L_569df8: COVX(0x569df8);
        /* 569df8 sub eax, 0x1 */
        const uint32_t t14 = (uint32_t)(eax - 0x1u);
        const uint32_t t15 = eax;
        eax = t14;
        /* 569dfb je 0x569eea */
        if (t14 == 0) {
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_569eea;
        }
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_569e01;
        L_56a000: COVX(0x56a000);
        /* 56a000 fld dword ptr [ebx + 0x1c] */
        const double t16 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 56a003 sub esp, 0xc */
        const uint32_t t17 = (uint32_t)(esp - 0xcu);
        const uint32_t t18 = esp;
        esp = t17;
        /* 56a006 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t16);
        /* 56a00a mov eax, esi */
        eax = esi;
        /* 56a00c fld dword ptr [ebx + 0x18] */
        const double t19 = (double)ldf((gp(g, ebx) + 0x18));
        /* 56a00f fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t19);
        /* 56a013 fld dword ptr [ebx + 0x14] */
        const double t20 = (double)ldf((gp(g, ebx) + 0x14));
        /* 56a016 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t20);
        /* 56a019 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x56a01eu, 0, 0);
        /* 56a01e mov ebx, dword ptr [ebx + 0xc] */
        ebx = rd32((gp(g, ebx) + 0xc));
        /* 56a021 add esp, 0xc */
        const uint32_t t21 = (uint32_t)(esp + 0xcu);
        esp = t21;
        /* 56a024 test ebx, ebx */
        const uint32_t t22 = (ebx & ebx);
        /* 56a026 je 0x56a033 */
        if (t22 == 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_56a033;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_56a028;
        L_569fef: COVX(0x569fef);
        /* 569fef mov ecx, 0xc */
        ecx = 0xcu;
        /* 569ff4 mov edi, eax */
        edi = eax;
        /* 569ff6 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 569ff8 mov esi, eax */
        esi = eax;
        /* 569ffa mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_56a000;
        L_569eea: COVX(0x569eea);
        /* 569eea mov eax, dword ptr [ebx + 0x8] */
        eax = rd32((gp(g, ebx) + 0x8));
        /* 569eed cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 569eee mov ecx, 0xb */
        ecx = 0xbu;
        /* 569ef3 idiv ecx */
        const uint32_t t23 = ecx;
        const uint64_t t24 = ((uint64_t)edx << 32) | eax;
        if ((int32_t)t23 == 0 || ((int32_t)t23 == -1 && t24 == 0x8000000000000000ull) || (int64_t)t24 / (int32_t)t23 != (int32_t)((int64_t)t24 / (int32_t)t23)) { X86C_DIVERR(0x569ef5u); }
        eax = (uint32_t)(int32_t)((int64_t)t24 / (int32_t)t23); edx = (uint32_t)(int32_t)((int64_t)t24 % (int32_t)t23);
        /* 569ef5 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 569efb lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 569efe mov ebp, edx */
        ebp = edx;
        /* 569f00 mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 569f06 mov dword ptr [edx + 0x20], 0x1361d18 */
        wr32((gp(g, edx) + 0x20), 0x1361d18u);
        /* 569f0d cmp eax, dword ptr [0x2670588] */
        const uint32_t t25 = eax;
        const uint32_t t26 = rd32(g + (uint32_t)(0x2670588u));
        /* 569f13 ja 0x569f26 */
        if (t25 > t26) {
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_569f26;
        }
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_569f15;
        L_569e01: COVX(0x569e01);
        /* 569e01 sub eax, 0x1 */
        const uint32_t t27 = (uint32_t)(eax - 0x1u);
        const uint32_t t28 = eax;
        eax = t27;
        /* 569e04 jne 0x56a0be */
        if (t27 != 0) {
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_56a0be;
        }
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_569e0a;
        L_56a033: COVX(0x56a033);
        /* 56a033 fld dword ptr [esp + 0x44] */
        const double t29 = (double)ldf((gp(g, esp) + 0x44));
        /* 56a037 mov edx, esi */
        edx = esi;
        /* 56a039 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t29);
        /* 56a03d lea ecx, [esp + 0x10] */
        ecx = (uint32_t)(esp + 0x10u);
        /* 56a041 fld dword ptr [0x8af004] */
        const double t30 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 56a047 mov eax, esi */
        eax = esi;
        /* 56a049 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t30);
        /* 56a04d fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t30);
        /* 56a051 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t30);
        /* 56a055 fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t30);
        /* 56a059 fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t30);
        /* 56a05d fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t30);
        /* 56a061 fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t30);
        /* 56a065 fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t30);
        /* 56a069 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t30);
        /* 56a06d fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t29);
        /* 56a071 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t29);
        /* 56a075 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x56a07au, 0, 0);
        /* 56a07a mov eax, 0x92492493 */
        eax = 0x92492493u;
        /* 56a07f imul ebp */
        const int64_t t31 = (int64_t)(int32_t)eax * (int32_t)ebp;
        eax = (uint32_t)t31; edx = (uint32_t)((uint64_t)t31 >> 32);
        /* 56a081 add edx, ebp */
        const uint32_t t32 = (uint32_t)(edx + ebp);
        edx = t32;
        /* 56a083 sar edx, 0x3 */
        const uint32_t t33 = (uint32_t)((int32_t)edx >> 3);
        edx = t33;
        /* 56a086 mov eax, edx */
        eax = edx;
        /* 56a088 shr eax, 0x1f */
        const uint32_t t34 = (uint32_t)(eax >> 31);
        eax = t34;
        /* 56a08b add eax, edx */
        const uint32_t t35 = (uint32_t)(eax + edx);
        eax = t35;
        /* 56a08d lea ecx, [8*eax] */
        ecx = (uint32_t)(8*eax);
        /* 56a094 sub ecx, eax */
        const uint32_t t36 = (uint32_t)(ecx - eax);
        const uint32_t t37 = ecx;
        ecx = t36;
        /* 56a096 add ecx, ecx */
        const uint32_t t38 = (uint32_t)(ecx + ecx);
        ecx = t38;
        /* 56a098 sub ebp, ecx */
        const uint32_t t39 = (uint32_t)(ebp - ecx);
        const uint32_t t40 = ebp;
        ebp = t39;
        /* 56a09a mov edx, dword ptr [4*ebp + 0x12ed93c] */
        edx = rd32(g + (uint32_t)(4*ebp + 0x12ed93cu));
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_56a0a1;
        L_56a028: COVX(0x56a028);
        /* 56a028 push ebx */
        const uint32_t t41 = ebx;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 56a029 mov ebx, esi */
        ebx = esi;
        /* 56a02b call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x56a030u, 0, 0);
        /* 56a030 add esp, 0x4 */
        const uint32_t t42 = (uint32_t)(esp + 0x4u);
        esp = t42;
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_56a033;
        L_569f26: COVX(0x569f26);
        /* 569f26 fld dword ptr [ebx + 0x1c] */
        const double t43 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 569f29 sub esp, 0xc */
        const uint32_t t44 = (uint32_t)(esp - 0xcu);
        const uint32_t t45 = esp;
        esp = t44;
        /* 569f2c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t43);
        /* 569f30 mov eax, esi */
        eax = esi;
        /* 569f32 fld dword ptr [ebx + 0x18] */
        const double t46 = (double)ldf((gp(g, ebx) + 0x18));
        /* 569f35 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t46);
        /* 569f39 fld dword ptr [ebx + 0x14] */
        const double t47 = (double)ldf((gp(g, ebx) + 0x14));
        /* 569f3c fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t47);
        /* 569f3f call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x569f44u, 0, 0);
        /* 569f44 mov ebx, dword ptr [ebx + 0xc] */
        ebx = rd32((gp(g, ebx) + 0xc));
        /* 569f47 add esp, 0xc */
        const uint32_t t48 = (uint32_t)(esp + 0xcu);
        esp = t48;
        /* 569f4a test ebx, ebx */
        const uint32_t t49 = (ebx & ebx);
        /* 569f4c je 0x569f59 */
        if (t49 == 0) {
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_569f59;
        }
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_569f4e;
        L_569f15: COVX(0x569f15);
        /* 569f15 mov ecx, 0xc */
        ecx = 0xcu;
        /* 569f1a mov edi, eax */
        edi = eax;
        /* 569f1c rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 569f1e mov esi, eax */
        esi = eax;
        /* 569f20 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_569f26;
        L_56a0be: COVX(0x56a0be);
        /* 56a0be movsx eax, byte ptr [0x1de4400] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4400u)];
        /* 56a0c5 pop edi */
        const uint32_t t50 = rd32(gp(g, esp));
        esp += 4;
        edi = t50;
        /* 56a0c6 pop esi */
        const uint32_t t51 = rd32(gp(g, esp));
        esp += 4;
        esi = t51;
        /* 56a0c7 pop ebp */
        const uint32_t t52 = rd32(gp(g, esp));
        esp += 4;
        ebp = t52;
        /* 56a0c8 pop ebx */
        const uint32_t t53 = rd32(gp(g, esp));
        esp += 4;
        ebx = t53;
        /* 56a0c9 add esp, 0x30 */
        const uint32_t t54 = (uint32_t)(esp + 0x30u);
        esp = t54;
        /* 56a0cc jmp 0x487060 */
        fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
        goto L_487060;
        L_569e0a: COVX(0x569e0a);
        /* 569e0a mov eax, dword ptr [ebx + 0x8] */
        eax = rd32((gp(g, ebx) + 0x8));
        /* 569e0d cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 569e0e mov ecx, 0x7 */
        ecx = 0x7u;
        /* 569e13 idiv ecx */
        const uint32_t t55 = ecx;
        const uint64_t t56 = ((uint64_t)edx << 32) | eax;
        if ((int32_t)t55 == 0 || ((int32_t)t55 == -1 && t56 == 0x8000000000000000ull) || (int64_t)t56 / (int32_t)t55 != (int32_t)((int64_t)t56 / (int32_t)t55)) { X86C_DIVERR(0x569e15u); }
        eax = (uint32_t)(int32_t)((int64_t)t56 / (int32_t)t55); edx = (uint32_t)(int32_t)((int64_t)t56 % (int32_t)t55);
        /* 569e15 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 569e1b lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 569e1e mov ebp, edx */
        ebp = edx;
        /* 569e20 mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 569e26 mov dword ptr [edx + 0x20], 0x1361d20 */
        wr32((gp(g, edx) + 0x20), 0x1361d20u);
        /* 569e2d cmp eax, dword ptr [0x2670588] */
        const uint32_t t57 = eax;
        const uint32_t t58 = rd32(g + (uint32_t)(0x2670588u));
        /* 569e33 ja 0x569e46 */
        if (t57 > t58) {
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_569e46;
        }
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_569e35;
        L_56a0a1: COVX(0x56a0a1);
        /* 56a0a1 mov eax, dword ptr [edx + 0x4] */
        eax = rd32((gp(g, edx) + 0x4));
        goto L_56a0a4;
        L_569f59: COVX(0x569f59);
        /* 569f59 fld dword ptr [esp + 0x44] */
        const double t59 = (double)ldf((gp(g, esp) + 0x44));
        /* 569f5d mov edx, esi */
        edx = esi;
        /* 569f5f fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t59);
        /* 569f63 lea ecx, [esp + 0x10] */
        ecx = (uint32_t)(esp + 0x10u);
        /* 569f67 fld dword ptr [0x8af004] */
        const double t60 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 569f6d mov eax, esi */
        eax = esi;
        /* 569f6f fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t60);
        /* 569f73 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t60);
        /* 569f77 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t60);
        /* 569f7b fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t60);
        /* 569f7f fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t60);
        /* 569f83 fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t60);
        /* 569f87 fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t60);
        /* 569f8b fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t60);
        /* 569f8f fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t60);
        /* 569f93 fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t59);
        /* 569f97 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t59);
        /* 569f9b call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x569fa0u, 0, 0);
        /* 569fa0 mov eax, 0x2e8ba2e9 */
        eax = 0x2e8ba2e9u;
        /* 569fa5 imul ebp */
        const int64_t t61 = (int64_t)(int32_t)eax * (int32_t)ebp;
        eax = (uint32_t)t61; edx = (uint32_t)((uint64_t)t61 >> 32);
        /* 569fa7 sar edx */
        const uint32_t t62 = (uint32_t)((int32_t)edx >> 1);
        edx = t62;
        /* 569fa9 mov eax, edx */
        eax = edx;
        /* 569fab shr eax, 0x1f */
        const uint32_t t63 = (uint32_t)(eax >> 31);
        eax = t63;
        /* 569fae add eax, edx */
        const uint32_t t64 = (uint32_t)(eax + edx);
        eax = t64;
        /* 569fb0 imul eax, eax, 0xb */
        const uint32_t t65 = (uint32_t)(eax * 0xbu);
        eax = t65;
        /* 569fb3 sub ebp, eax */
        const uint32_t t66 = (uint32_t)(ebp - eax);
        const uint32_t t67 = ebp;
        ebp = t66;
        /* 569fb5 mov ecx, dword ptr [4*ebp + 0x12bc174] */
        ecx = rd32(g + (uint32_t)(4*ebp + 0x12bc174u));
        /* 569fbc mov eax, dword ptr [ecx + 0x4] */
        eax = rd32((gp(g, ecx) + 0x4));
        /* 569fbf jmp 0x56a0a4 */
        fl_z = t66 == 0; fl_s = ((int32_t)t66 < 0);
        goto L_56a0a4;
        L_569f4e: COVX(0x569f4e);
        /* 569f4e push ebx */
        const uint32_t t68 = ebx;
        esp -= 4; wr32(gp(g, esp), t68);
        /* 569f4f mov ebx, esi */
        ebx = esi;
        /* 569f51 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x569f56u, 0, 0);
        /* 569f56 add esp, 0x4 */
        const uint32_t t69 = (uint32_t)(esp + 0x4u);
        esp = t69;
        fl_z = t69 == 0; fl_s = ((int32_t)t69 < 0);
        goto L_569f59;
        L_487060: COVX(0x487060);
        /* 487060 sub esp, 0x1c */
        const uint32_t t70 = (uint32_t)(esp - 0x1cu);
        const uint32_t t71 = esp;
        esp = t70;
        /* 487063 push esi */
        const uint32_t t72 = esi;
        esp -= 4; wr32(gp(g, esp), t72);
        /* 487064 push edi */
        const uint32_t t73 = edi;
        esp -= 4; wr32(gp(g, esp), t73);
        /* 487065 lea edi, [eax + 2*eax] */
        edi = (uint32_t)(eax + 2*eax);
        /* 487068 mov esi, eax */
        esi = eax;
        /* 48706a shl edi, 0x4 */
        const uint32_t t74 = (uint32_t)(edi << 4);
        edi = t74;
        /* 48706d shl esi, 0x5 */
        const uint32_t t75 = (uint32_t)(esi << 5);
        esi = t75;
        /* 487070 add edi, 0x1de4420 */
        const uint32_t t76 = (uint32_t)(edi + 0x1de4420u);
        edi = t76;
        /* 487076 add esi, 0x1de4280 */
        const uint32_t t77 = (uint32_t)(esi + 0x1de4280u);
        esi = t77;
        /* 48707c sub esp, 0xc */
        const uint32_t t78 = (uint32_t)(esp - 0xcu);
        const uint32_t t79 = esp;
        esp = t78;
        /* 48707f test byte ptr [edi + 0x24], 0x1 */
        const uint32_t t80 = ((uint32_t)g[(uint32_t)(edi + 0x24u)] & 0x1u);
        /* 487083 je 0x4870c8 */
        if (t80 == 0) {
        fl_z = t80 == 0; fl_s = ((int8_t)t80 < 0);
        goto L_4870c8;
        }
        fl_z = t80 == 0; fl_s = ((int8_t)t80 < 0);
        goto L_487085;
        L_569e46: COVX(0x569e46);
        /* 569e46 fld dword ptr [ebx + 0x1c] */
        const double t81 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 569e49 sub esp, 0xc */
        const uint32_t t82 = (uint32_t)(esp - 0xcu);
        const uint32_t t83 = esp;
        esp = t82;
        /* 569e4c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t81);
        /* 569e50 mov eax, esi */
        eax = esi;
        /* 569e52 fld dword ptr [ebx + 0x18] */
        const double t84 = (double)ldf((gp(g, ebx) + 0x18));
        /* 569e55 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t84);
        /* 569e59 fld dword ptr [ebx + 0x14] */
        const double t85 = (double)ldf((gp(g, ebx) + 0x14));
        /* 569e5c fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t85);
        /* 569e5f call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x569e64u, 0, 0);
        /* 569e64 mov ebx, dword ptr [ebx + 0xc] */
        ebx = rd32((gp(g, ebx) + 0xc));
        /* 569e67 add esp, 0xc */
        const uint32_t t86 = (uint32_t)(esp + 0xcu);
        esp = t86;
        /* 569e6a test ebx, ebx */
        const uint32_t t87 = (ebx & ebx);
        /* 569e6c je 0x569e79 */
        if (t87 == 0) {
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_569e79;
        }
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_569e6e;
        L_569e35: COVX(0x569e35);
        /* 569e35 mov ecx, 0xc */
        ecx = 0xcu;
        /* 569e3a mov edi, eax */
        edi = eax;
        /* 569e3c rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 569e3e mov esi, eax */
        esi = eax;
        /* 569e40 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_569e46;
        L_56a0a4: COVX(0x56a0a4);
        /* 56a0a4 call 0x42e6c0 */
        CALL(sub_42e6c0, 0x42e6c0u, 0x56a0a9u, 0, 0);
        /* 56a0a9 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56a0ae add eax, -0x30 */
        const uint32_t t88 = (uint32_t)(eax + 0xffffffd0u);
        eax = t88;
        /* 56a0b1 cmp eax, dword ptr [0x267053c] */
        const uint32_t t89 = eax;
        const uint32_t t90 = rd32(g + (uint32_t)(0x267053cu));
        /* 56a0b7 jb 0x56a0be */
        if (t89 < t90) {
        fl_z = (uint32_t)t89 == (uint32_t)t90; fl_s = ((int32_t)(uint32_t)(t89 - t90) < 0);
        goto L_56a0be;
        }
        fl_z = (uint32_t)t89 == (uint32_t)t90; fl_s = ((int32_t)(uint32_t)(t89 - t90) < 0);
        goto L_56a0b9;
        L_4870c8: COVX(0x4870c8);
        /* 4870c8 fld dword ptr [esi] */
        const double t91 = (double)ldf(gp(g, esi));
        /* 4870ca fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t91);
        /* 4870ce fld dword ptr [esi + 0x4] */
        const double t92 = (double)ldf((gp(g, esi) + 0x4));
        /* 4870d1 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t92);
        /* 4870d5 fld dword ptr [esi + 0x8] */
        const double t93 = (double)ldf((gp(g, esi) + 0x8));
        /* 4870d8 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t93);
        /* 4870dc fld dword ptr [esi + 0x1c] */
        const double t94 = (double)ldf((gp(g, esi) + 0x1c));
        /* 4870df fmul dword ptr [esi + 0x10] */
        const double t95 = R(t94 * (double)ldf((gp(g, esi) + 0x10)));
        /* 4870e2 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t95);
        /* 4870e6 fld dword ptr [esp + 0x14] */
        const double t96 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870ea fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t96);
        /* 4870ee fld dword ptr [esi + 0x10] */
        const double t97 = (double)ldf((gp(g, esi) + 0x10));
        /* 4870f1 fmul dword ptr [esi + 0x18] */
        const double t98 = R(t97 * (double)ldf((gp(g, esi) + 0x18)));
        /* 4870f4 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t98);
        /* 4870f8 fld dword ptr [esp + 0x14] */
        const double t99 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870fc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t99);
        /* 487100 fld dword ptr [esi + 0x14] */
        const double t100 = (double)ldf((gp(g, esi) + 0x14));
        /* 487103 fmul dword ptr [esi + 0x10] */
        const double t101 = R(t100 * (double)ldf((gp(g, esi) + 0x10)));
        /* 487106 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t101);
        /* 48710a fld dword ptr [esp + 0x14] */
        const double t102 = (double)ldf((gp(g, esp) + 0x14));
        /* 48710e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t102);
        /* 487111 call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x487116u, 0, 0);
        /* 487116 fld dword ptr [esi + 0x1c] */
        const double t103 = (double)ldf((gp(g, esi) + 0x1c));
        /* 487119 fmul dword ptr [esi + 0xc] */
        const double t104 = R(t103 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48711c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t104);
        /* 487120 fld dword ptr [esp + 0x14] */
        const double t105 = (double)ldf((gp(g, esp) + 0x14));
        /* 487124 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t105);
        /* 487128 fld dword ptr [esi + 0x18] */
        const double t106 = (double)ldf((gp(g, esi) + 0x18));
        /* 48712b fmul dword ptr [esi + 0xc] */
        const double t107 = R(t106 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48712e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t107);
        /* 487132 fld dword ptr [esp + 0x14] */
        const double t108 = (double)ldf((gp(g, esp) + 0x14));
        /* 487136 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t108);
        /* 48713a fld dword ptr [esi + 0x14] */
        const double t109 = (double)ldf((gp(g, esi) + 0x14));
        /* 48713d fmul dword ptr [esi + 0xc] */
        const double t110 = R(t109 * (double)ldf((gp(g, esi) + 0xc)));
        /* 487140 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t110);
        /* 487144 fld dword ptr [esp + 0x14] */
        const double t111 = (double)ldf((gp(g, esp) + 0x14));
        { const double n0_ = t111; x[0] = n0_; }
        goto L_487148;
        L_487085: COVX(0x487085);
        /* 487085 fld dword ptr [edi] */
        const double t112 = (double)ldf(gp(g, edi));
        /* 487087 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t112);
        /* 48708b fld dword ptr [edi + 0x4] */
        const double t113 = (double)ldf((gp(g, edi) + 0x4));
        /* 48708e fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t113);
        /* 487092 fld dword ptr [edi + 0x8] */
        const double t114 = (double)ldf((gp(g, edi) + 0x8));
        /* 487095 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t114);
        /* 487099 fld dword ptr [edi + 0x20] */
        const double t115 = (double)ldf((gp(g, edi) + 0x20));
        /* 48709c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t115);
        /* 4870a0 fld dword ptr [edi + 0x1c] */
        const double t116 = (double)ldf((gp(g, edi) + 0x1c));
        /* 4870a3 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t116);
        /* 4870a7 fld dword ptr [edi + 0x18] */
        const double t117 = (double)ldf((gp(g, edi) + 0x18));
        /* 4870aa fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t117);
        /* 4870ad call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x4870b2u, 0, 0);
        /* 4870b2 fld dword ptr [edi + 0x14] */
        const double t118 = (double)ldf((gp(g, edi) + 0x14));
        /* 4870b5 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t118);
        /* 4870b9 fld dword ptr [edi + 0x10] */
        const double t119 = (double)ldf((gp(g, edi) + 0x10));
        /* 4870bc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t119);
        /* 4870c0 fld dword ptr [edi + 0xc] */
        const double t120 = (double)ldf((gp(g, edi) + 0xc));
        /* 4870c3 jmp 0x487148 */
        { const double n0_ = t120; x[0] = n0_; }
        goto L_487148;
        L_569e79: COVX(0x569e79);
        /* 569e79 fld dword ptr [esp + 0x44] */
        const double t121 = (double)ldf((gp(g, esp) + 0x44));
        /* 569e7d mov edx, esi */
        edx = esi;
        /* 569e7f fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t121);
        /* 569e83 lea ecx, [esp + 0x10] */
        ecx = (uint32_t)(esp + 0x10u);
        /* 569e87 fld dword ptr [0x8af004] */
        const double t122 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 569e8d mov eax, esi */
        eax = esi;
        /* 569e8f fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t122);
        /* 569e93 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t122);
        /* 569e97 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t122);
        /* 569e9b fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t122);
        /* 569e9f fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t122);
        /* 569ea3 fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t122);
        /* 569ea7 fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t122);
        /* 569eab fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t122);
        /* 569eaf fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t122);
        /* 569eb3 fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t121);
        /* 569eb7 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t121);
        /* 569ebb call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x569ec0u, 0, 0);
        /* 569ec0 mov eax, 0x92492493 */
        eax = 0x92492493u;
        /* 569ec5 imul ebp */
        const int64_t t123 = (int64_t)(int32_t)eax * (int32_t)ebp;
        eax = (uint32_t)t123; edx = (uint32_t)((uint64_t)t123 >> 32);
        /* 569ec7 add edx, ebp */
        const uint32_t t124 = (uint32_t)(edx + ebp);
        edx = t124;
        /* 569ec9 sar edx, 0x2 */
        const uint32_t t125 = (uint32_t)((int32_t)edx >> 2);
        edx = t125;
        /* 569ecc mov eax, edx */
        eax = edx;
        /* 569ece shr eax, 0x1f */
        const uint32_t t126 = (uint32_t)(eax >> 31);
        eax = t126;
        /* 569ed1 add eax, edx */
        const uint32_t t127 = (uint32_t)(eax + edx);
        eax = t127;
        /* 569ed3 lea ecx, [8*eax] */
        ecx = (uint32_t)(8*eax);
        /* 569eda sub ecx, eax */
        const uint32_t t128 = (uint32_t)(ecx - eax);
        const uint32_t t129 = ecx;
        ecx = t128;
        /* 569edc sub ebp, ecx */
        const uint32_t t130 = (uint32_t)(ebp - ecx);
        const uint32_t t131 = ebp;
        ebp = t130;
        /* 569ede mov edx, dword ptr [4*ebp + 0x12bc56c] */
        edx = rd32(g + (uint32_t)(4*ebp + 0x12bc56cu));
        /* 569ee5 jmp 0x56a0a1 */
        fl_z = t130 == 0; fl_s = ((int32_t)t130 < 0);
        goto L_56a0a1;
        L_569e6e: COVX(0x569e6e);
        /* 569e6e push ebx */
        const uint32_t t132 = ebx;
        esp -= 4; wr32(gp(g, esp), t132);
        /* 569e6f mov ebx, esi */
        ebx = esi;
        /* 569e71 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x569e76u, 0, 0);
        /* 569e76 add esp, 0x4 */
        const uint32_t t133 = (uint32_t)(esp + 0x4u);
        esp = t133;
        fl_z = t133 == 0; fl_s = ((int32_t)t133 < 0);
        goto L_569e79;
        L_56a0b9: COVX(0x56a0b9);
        /* 56a0b9 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_56a0be;
        L_487148: COVX(0x487148);
        /* 487148 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 48714b push 0x0 */
        const uint32_t t134 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t134);
        /* 48714d call 0x42a950 */
        CALL(sub_42a950, 0x42a950u, 0x487152u, 0, 0);
        /* 487152 fld dword ptr [0x8af004] */
        const double t135 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 487158 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48715d fst dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)t135);
        /* 487160 add esp, 0x10 */
        const uint32_t t136 = (uint32_t)(esp + 0x10u);
        esp = t136;
        /* 487163 fst dword ptr [eax + 0x2c] */
        stf((gp(g, eax) + 0x2c), (float)t135);
        /* 487166 fld1  */
        /* 487168 fstp dword ptr [eax + 0x30] */
        stf((gp(g, eax) + 0x30), (float)1.0);
        /* 48716b fld dword ptr [0x104dd30] */
        const double t137 = (double)ldf(g + (uint32_t)(0x104dd30u));
        /* 487171 fstp dword ptr [eax + 0x38] */
        stf((gp(g, eax) + 0x38), (float)t137);
        /* 487174 fstp dword ptr [eax + 0x3c] */
        stf((gp(g, eax) + 0x3c), (float)t135);
        /* 487177 fld dword ptr [0xc64b44] */
        const double t138 = (double)ldf(g + (uint32_t)(0xc64b44u));
        /* 48717d fstp dword ptr [eax + 0x40] */
        stf((gp(g, eax) + 0x40), (float)t138);
        /* 487180 fld dword ptr [0x1196584] */
        const double t139 = (double)ldf(g + (uint32_t)(0x1196584u));
        /* 487186 fstp dword ptr [eax + 0x34] */
        stf((gp(g, eax) + 0x34), (float)t139);
        /* 487189 mov al, -0x1 */
        eax = (eax & ~(0xFFu << 0)) | (((0xffffffffu) & 0xFFu) << 0);
        /* 48718b mov byte ptr [esp + 0x8], al */
        g[(uint32_t)(esp + 0x8u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48718f mov byte ptr [esp + 0x9], al */
        g[(uint32_t)(esp + 0x9u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487193 mov byte ptr [esp + 0xa], al */
        g[(uint32_t)(esp + 0xau)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487197 mov byte ptr [esp + 0xb], al */
        g[(uint32_t)(esp + 0xbu)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48719b mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 48719f push eax */
        const uint32_t t140 = eax;
        esp -= 4; wr32(gp(g, esp), t140);
        /* 4871a0 mov eax, 0x1 */
        eax = 0x1u;
        /* 4871a5 call 0x41f4e0 */
        CALL(sub_41f4e0, 0x41f4e0u, 0x4871aau, 0, 0);
        /* 4871aa mov ecx, dword ptr [0x174b468] */
        ecx = rd32(g + (uint32_t)(0x174b468u));
        /* 4871b0 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4871b6 or dword ptr [0x26702e0], ecx */
        const uint32_t t141 = (uint32_t)(rd32(g + (uint32_t)(0x26702e0u)) | ecx);
        wr32(g + (uint32_t)(0x26702e0u), t141);
        /* 4871bc add esp, 0x4 */
        const uint32_t t142 = (uint32_t)(esp + 0x4u);
        esp = t142;
        /* 4871bf lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 4871c3 lea eax, [esp + 0xc] */
        eax = (uint32_t)(esp + 0xcu);
        /* 4871c7 mov ecx, esi */
        ecx = esi;
        /* 4871c9 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x4871ceu, 0, 0);
        /* 4871ce fld dword ptr [0x2670534] */
        const double t143 = (double)ldf(g + (uint32_t)(0x2670534u));
        /* 4871d4 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 4871d9 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t143);
        /* 4871dd fld dword ptr [esp + 0x18] */
        const double t144 = (double)ldf((gp(g, esp) + 0x18));
        /* 4871e1 lea edx, [esp + 0xc] */
        edx = (uint32_t)(esp + 0xcu);
        /* 4871e5 fchs  */
        const double t145 = -t144;
        /* 4871e7 push 0x0 */
        const uint32_t t146 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t146);
        /* 4871e9 fld dword ptr [esp + 0xc] */
        const double t147 = (double)ldf((gp(g, esp) + 0xc));
        /* 4871ed mov ecx, edx */
        ecx = edx;
        /* 4871ef fld st(0) */
        /* 4871f1 fmulp st(2), st */
        const double t148 = R(t145 * t147);
        /* 4871f3 fxch st(1) */
        /* 4871f5 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t148);
        /* 4871f7 fld dword ptr [esp + 0x20] */
        const double t149 = (double)ldf((gp(g, esp) + 0x20));
        /* 4871fb fchs  */
        const double t150 = -t149;
        /* 4871fd fmul st, st(1) */
        const double t151 = R(t150 * t147);
        /* 4871ff fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t151);
        /* 487202 fld dword ptr [esp + 0x24] */
        const double t152 = (double)ldf((gp(g, esp) + 0x24));
        /* 487206 fchs  */
        const double t153 = -t152;
        /* 487208 fmulp st(1), st */
        const double t154 = R(t147 * t153);
        /* 48720a fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t154);
        /* 48720d mov eax, esi */
        eax = esi;
        /* 48720f fld dword ptr [esp + 0x10] */
        const double t155 = (double)ldf((gp(g, esp) + 0x10));
        /* 487213 fld qword ptr [0x9063f0] */
        const double t156 = ldd(g + (uint32_t)(0x9063f0u));
        /* 487219 fmul st(1), st */
        const double t157 = R(t155 * t156);
        /* 48721b fxch st(1) */
        /* 48721d fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t157);
        /* 487221 fld dword ptr [esp + 0x14] */
        const double t158 = (double)ldf((gp(g, esp) + 0x14));
        /* 487225 fmul st, st(1) */
        const double t159 = R(t158 * t156);
        /* 487227 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t159);
        /* 48722b fmul dword ptr [esp + 0x18] */
        const double t160 = R(t156 * (double)ldf((gp(g, esp) + 0x18)));
        /* 48722f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t160);
        /* 487233 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x487238u, 0, 0);
        /* 487238 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48723d fld dword ptr [esp + 0x10] */
        const double t161 = (double)ldf((gp(g, esp) + 0x10));
        /* 487241 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t161);
        /* 487243 add esp, 0x4 */
        const uint32_t t162 = (uint32_t)(esp + 0x4u);
        esp = t162;
        /* 487246 fld dword ptr [esp + 0x10] */
        const double t163 = (double)ldf((gp(g, esp) + 0x10));
        /* 48724a fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t163);
        /* 48724d fld dword ptr [esp + 0x14] */
        const double t164 = (double)ldf((gp(g, esp) + 0x14));
        /* 487251 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t164);
        /* 487254 xor eax, eax */
        eax = 0u;
        /* 487256 pop edi */
        const uint32_t t165 = rd32(gp(g, esp));
        esp += 4;
        edi = t165;
        /* 487257 pop esi */
        const uint32_t t166 = rd32(gp(g, esp));
        esp += 4;
        esi = t166;
        /* 487258 add esp, 0x1c */
        const uint32_t t167 = (uint32_t)(esp + 0x1cu);
        esp = t167;
        /* 48725b jmp 0x42aa60 */
        fl_z = t167 == 0; fl_s = ((int32_t)t167 < 0);
        goto L_42aa60;
        L_42aa60: COVX(0x42aa60);
        /* 42aa60 mov edx, dword ptr [4*eax + 0x174b468] */
        edx = rd32(g + (uint32_t)(4*eax + 0x174b468u));
        /* 42aa67 shl eax, 0x6 */
        const uint32_t t168 = (uint32_t)(eax << 6);
        eax = t168;
        /* 42aa6a mov eax, dword ptr [eax + 0x25f0120] */
        eax = rd32((gp(g, eax) + 0x25f0120));
        /* 42aa70 or ecx, -0x1 */
        const uint32_t t169 = (uint32_t)(ecx | 0xffffffffu);
        ecx = t169;
        /* 42aa73 cmp edx, 0x1 */
        const uint32_t t170 = edx;
        const uint32_t t171 = 0x1u;
        /* 42aa76 jne 0x42aa7f */
        if (t170 != t171) {
        fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
        goto L_42aa7f;
        }
        fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
        goto L_42aa78;
        L_42aa7f: COVX(0x42aa7f);
        /* 42aa7f cmp edx, 0x2 */
        const uint32_t t172 = edx;
        const uint32_t t173 = 0x2u;
        /* 42aa82 jne 0x42aa8c */
        if (t172 != t173) {
        fl_z = (uint32_t)t172 == (uint32_t)t173; fl_s = ((int32_t)(uint32_t)(t172 - t173) < 0);
        goto L_42aa8c;
        }
        fl_z = (uint32_t)t172 == (uint32_t)t173; fl_s = ((int32_t)(uint32_t)(t172 - t173) < 0);
        goto L_42aa84;
        L_42aa78: COVX(0x42aa78);
        /* 42aa78 xor ecx, ecx */
        ecx = 0u;
        /* 42aa7a jmp 0x4240d0 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4240d0;
        L_42aa8c: COVX(0x42aa8c);
        /* 42aa8c cmp edx, 0x4 */
        const uint32_t t174 = edx;
        const uint32_t t175 = 0x4u;
        /* 42aa8f jne 0x42aa99 */
        if (t174 != t175) {
        fl_z = (uint32_t)t174 == (uint32_t)t175; fl_s = ((int32_t)(uint32_t)(t174 - t175) < 0);
        goto L_42aa99;
        }
        fl_z = (uint32_t)t174 == (uint32_t)t175; fl_s = ((int32_t)(uint32_t)(t174 - t175) < 0);
        goto L_42aa91;
        L_42aa84: COVX(0x42aa84);
        /* 42aa84 lea ecx, [edx - 0x1] */
        ecx = (uint32_t)(edx + 0xffffffffu);
        /* 42aa87 jmp 0x4240d0 */
        goto L_4240d0;
        L_4240d0: COVX(0x4240d0);
        if (&sa2v_d3d9_set_light_4240d0 && __builtin_expect(sa2v_d3d9_set_light_4240d0(g, ecx, eax), 1)) { eax = 0u; esp += 4; goto out; }
        /* 4240d0 push esi */
        const uint32_t t176 = esi;
        esp -= 4; wr32(gp(g, esp), t176);
        /* 4240d1 mov esi, ecx */
        esi = ecx;
        /* 4240d3 mov ecx, dword ptr [0x1a557bc] */
        ecx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 4240d9 push edi */
        const uint32_t t177 = edi;
        esp -= 4; wr32(gp(g, esp), t177);
        /* 4240da mov edi, eax */
        edi = eax;
        /* 4240dc mov eax, esi */
        eax = esi;
        /* 4240de shl eax, 0x4 */
        const uint32_t t178 = (uint32_t)(eax << 4);
        eax = t178;
        /* 4240e1 add eax, esi */
        const uint32_t t179 = (uint32_t)(eax + esi);
        eax = t179;
        /* 4240e3 lea eax, [ecx + 4*eax + 0x38] */
        eax = (uint32_t)(ecx + 4*eax + 0x38u);
        /* 4240e7 mov ecx, edi */
        ecx = edi;
        /* 4240e9 call 0x424170 */
        CALL(sub_424170, 0x424170u, 0x4240eeu, 0, 0);
        /* 4240ee mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4240f4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4240f6 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 4240fc push edi */
        const uint32_t t180 = edi;
        esp -= 4; wr32(gp(g, esp), t180);
        /* 4240fd lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 424100 push eax */
        const uint32_t t181 = eax;
        esp -= 4; wr32(gp(g, esp), t181);
        /* 424101 push 0x0 */
        const uint32_t t182 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t182);
        /* 424103 call edx */
        const uint32_t t183 = edx;
        CALLI(t183, 0x424105u, 0, 0);
        /* 424105 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42410b mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 42410d mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424113 lea edx, [edi + 0xc] */
        edx = (uint32_t)(edi + 0xcu);
        /* 424116 push edx */
        const uint32_t t184 = edx;
        esp -= 4; wr32(gp(g, esp), t184);
        /* 424117 lea edx, [esi + 0x18] */
        edx = (uint32_t)(esi + 0x18u);
        /* 42411a push edx */
        const uint32_t t185 = edx;
        esp -= 4; wr32(gp(g, esp), t185);
        /* 42411b push 0x0 */
        const uint32_t t186 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t186);
        /* 42411d call eax */
        const uint32_t t187 = eax;
        CALLI(t187, 0x42411fu, 0, 0);
        /* 42411f mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424125 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 424127 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 42412d lea eax, [edi + 0x18] */
        eax = (uint32_t)(edi + 0x18u);
        /* 424130 push eax */
        const uint32_t t188 = eax;
        esp -= 4; wr32(gp(g, esp), t188);
        /* 424131 lea eax, [esi + 0x1c] */
        eax = (uint32_t)(esi + 0x1cu);
        /* 424134 push eax */
        const uint32_t t189 = eax;
        esp -= 4; wr32(gp(g, esp), t189);
        /* 424135 push 0x0 */
        const uint32_t t190 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t190);
        /* 424137 call edx */
        const uint32_t t191 = edx;
        CALLI(t191, 0x424139u, 0, 0);
        /* 424139 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42413f mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 424141 mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424147 lea edx, [edi + 0x28] */
        edx = (uint32_t)(edi + 0x28u);
        /* 42414a push edx */
        const uint32_t t192 = edx;
        esp -= 4; wr32(gp(g, esp), t192);
        /* 42414b lea edx, [esi + 0x20] */
        edx = (uint32_t)(esi + 0x20u);
        /* 42414e push edx */
        const uint32_t t193 = edx;
        esp -= 4; wr32(gp(g, esp), t193);
        /* 42414f push 0x0 */
        const uint32_t t194 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t194);
        /* 424151 call eax */
        const uint32_t t195 = eax;
        CALLI(t195, 0x424153u, 0, 0);
        /* 424153 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424159 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 42415b mov eax, dword ptr [edx + 0xf4] */
        eax = rd32((gp(g, edx) + 0xf4));
        /* 424161 add edi, 0x38 */
        const uint32_t t196 = (uint32_t)(edi + 0x38u);
        edi = t196;
        /* 424164 push edi */
        const uint32_t t197 = edi;
        esp -= 4; wr32(gp(g, esp), t197);
        /* 424165 add esi, 0x24 */
        const uint32_t t198 = (uint32_t)(esi + 0x24u);
        esi = t198;
        /* 424168 push esi */
        const uint32_t t199 = esi;
        esp -= 4; wr32(gp(g, esp), t199);
        /* 424169 push 0x0 */
        const uint32_t t200 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t200);
        /* 42416b call eax */
        const uint32_t t201 = eax;
        CALLI(t201, 0x42416du, 0, 0);
        /* 42416d pop edi */
        const uint32_t t202 = rd32(gp(g, esp));
        esp += 4;
        edi = t202;
        /* 42416e pop esi */
        const uint32_t t203 = rd32(gp(g, esp));
        esp += 4;
        esi = t203;
        /* 42416f ret  */
        esp += 4;
        goto out;
        L_42aa99: COVX(0x42aa99);
        /* 42aa99 cmp edx, 0x8 */
        const uint32_t t204 = edx;
        const uint32_t t205 = 0x8u;
        /* 42aa9c jne 0x42aaa1 */
        if (t204 != t205) {
        fl_z = (uint32_t)t204 == (uint32_t)t205; fl_s = ((int32_t)(uint32_t)(t204 - t205) < 0);
        goto L_42aaa1;
        }
        fl_z = (uint32_t)t204 == (uint32_t)t205; fl_s = ((int32_t)(uint32_t)(t204 - t205) < 0);
        goto L_42aa9e;
        L_42aa91: COVX(0x42aa91);
        /* 42aa91 lea ecx, [edx - 0x2] */
        ecx = (uint32_t)(edx + 0xfffffffeu);
        /* 42aa94 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aaa1: COVX(0x42aaa1);
        /* 42aaa1 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aa9e: COVX(0x42aa9e);
        /* 42aa9e lea ecx, [edx - 0x5] */
        ecx = (uint32_t)(edx + 0xfffffffbu);
        goto L_42aaa1;
    
out:
    X86C_EPILOGUE
}
void *sub_569dc0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x569DC0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_569dc0(s, g, SELF, 1); else body_569dc0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_569b80(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_569b80: COVX(0x569b80);
        /* 569b80 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 569b81 mov ebp, esp */
        ebp = esp;
        /* 569b83 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 569b86 sub esp, 0x34 */
        const uint32_t t2 = (uint32_t)(esp - 0x34u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 569b89 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 569b8c push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 569b8d push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 569b8e mov esi, dword ptr [eax + 0x34] */
        esi = rd32((gp(g, eax) + 0x34));
        /* 569b91 fld dword ptr [esi + 0x20] */
        const double t6 = (double)ldf((gp(g, esi) + 0x20));
        /* 569b94 push edi */
        const uint32_t t7 = edi;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 569b95 fadd qword ptr [0x904dc0] */
        const double t8 = R(t6 + ldd(g + (uint32_t)(0x904dc0u)));
        /* 569b9b sub esp, 0xc */
        const uint32_t t9 = (uint32_t)(esp - 0xcu);
        const uint32_t t10 = esp;
        esp = t9;
        /* 569b9e fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t8);
        /* 569ba2 fld dword ptr [0x8af004] */
        const double t11 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 569ba8 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t11);
        /* 569bac fld dword ptr [0x8ae6c0] */
        const double t12 = (double)ldf(g + (uint32_t)(0x8ae6c0u));
        /* 569bb2 fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t12);
        /* 569bb6 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t12);
        /* 569bb9 call 0x54ac70 (neon49: fast cone pre-cull skips ~85% of off-screen calls) */
        if (sa2v_chao_cone_cull(g, eax, ldf(gp(g, esp)), ldf(gp(g, esp) + 8u), 1)) {
            eax = 0u;
        } else {
            CALL(sub_54ac70, 0x54ac70u, 0x569bbeu, 0, 0);
        }
        /* 569bbe add esp, 0xc */
        const uint32_t t13 = (uint32_t)(esp + 0xcu);
        esp = t13;
        /* 569bc1 test eax, eax */
        const uint32_t t14 = (eax & eax);
        /* 569bc3 je 0x569dac */
        if (t14 == 0) {
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_569dac;
        }
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_569bc9;
        L_569dac: COVX(0x569dac);
        /* 569dac pop edi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        edi = t15;
        /* 569dad pop esi */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        esi = t16;
        /* 569dae pop ebx */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        ebx = t17;
        /* 569daf mov esp, ebp */
        esp = ebp;
        /* 569db1 pop ebp */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        ebp = t18;
        /* 569db2 ret  */
        esp += 4;
        goto out;
        L_569bc9: COVX(0x569bc9);
        /* 569bc9 movsx eax, byte ptr [0x1de4664] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4664u)];
        /* 569bd0 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x569bd5u, 0, 0);
        /* 569bd5 call 0x53a9b0 */
        CALL(sub_53a9b0, 0x53a9b0u, 0x569bdau, 0, 0);
        /* 569bda mov eax, dword ptr [eax + 0x4] */
        eax = rd32((gp(g, eax) + 0x4));
        /* 569bdd sub eax, 0x0 */
        const uint32_t t19 = (uint32_t)(eax - 0x0u);
        const uint32_t t20 = eax;
        eax = t19;
        /* 569be0 je 0x569cc3 */
        if (t19 == 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_569cc3;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_569be6;
        L_569cc3: COVX(0x569cc3);
        /* 569cc3 mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 569cc6 cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 569cc7 mov ecx, 0xe */
        ecx = 0xeu;
        /* 569ccc idiv ecx */
        const uint32_t t21 = ecx;
        const uint64_t t22 = ((uint64_t)edx << 32) | eax;
        if ((int32_t)t21 == 0 || ((int32_t)t21 == -1 && t22 == 0x8000000000000000ull) || (int64_t)t22 / (int32_t)t21 != (int32_t)((int64_t)t22 / (int32_t)t21)) { X86C_DIVERR(0x569cceu); }
        eax = (uint32_t)(int32_t)((int64_t)t22 / (int32_t)t21); edx = (uint32_t)(int32_t)((int64_t)t22 % (int32_t)t21);
        /* 569cce mov edi, edx */
        edi = edx;
        /* 569cd0 mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 569cd6 mov dword ptr [edx + 0x20], 0x1361d10 */
        wr32((gp(g, edx) + 0x20), 0x1361d10u);
        /* rv1215c: when edi != 0 (93% of trees), push/translate/rot/scale/pop does zero draws — skip straight to 569da0 */
        if (edi != 0u) { fl_z = 0; fl_s = ((int32_t)edi < 0); goto L_569da0; }
        /* 569cdd call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x569ce2u, 0, 0);
        /* 569ce2 fld dword ptr [esi + 0x1c] */
        const double t23 = (double)ldf((gp(g, esi) + 0x1c));
        /* 569ce5 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 569ceb sub esp, 0xc */
        const uint32_t t24 = (uint32_t)(esp - 0xcu);
        const uint32_t t25 = esp;
        esp = t24;
        /* 569cee fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t23);
        /* 569cf2 mov eax, ebx */
        eax = ebx;
        /* 569cf4 fld dword ptr [esi + 0x18] */
        const double t26 = (double)ldf((gp(g, esi) + 0x18));
        /* 569cf7 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t26);
        /* 569cfb fld dword ptr [esi + 0x14] */
        const double t27 = (double)ldf((gp(g, esi) + 0x14));
        /* 569cfe fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t27);
        /* 569d01 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x569d06u, 0, 0);
        /* 569d06 mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 569d09 add esp, 0xc */
        const uint32_t t28 = (uint32_t)(esp + 0xcu);
        esp = t28;
        /* 569d0c test eax, eax */
        const uint32_t t29 = (eax & eax);
        /* 569d0e je 0x569d19 */
        if (t29 == 0) {
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_569d19;
        }
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_569d10;
        L_569be6: COVX(0x569be6);
        /* 569be6 sub eax, 0x1 */
        const uint32_t t30 = (uint32_t)(eax - 0x1u);
        const uint32_t t31 = eax;
        eax = t30;
        /* 569be9 jne 0x569da0 */
        if (t30 != 0) {
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_569da0;
        }
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_569bef;
        L_569d19: COVX(0x569d19);
        /* 569d19 fld dword ptr [esp + 0xc] */
        const double t32 = (double)ldf((gp(g, esp) + 0xc));
        /* 569d1d mov edx, ebx */
        edx = ebx;
        /* 569d1f fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t32);
        /* 569d23 lea ecx, [esp + 0x10] */
        ecx = (uint32_t)(esp + 0x10u);
        /* 569d27 fld dword ptr [0x8af004] */
        const double t33 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 569d2d mov eax, ebx */
        eax = ebx;
        /* 569d2f fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t33);
        /* 569d33 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t33);
        /* 569d37 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t33);
        /* 569d3b fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t33);
        /* 569d3f fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t33);
        /* 569d43 fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t33);
        /* 569d47 fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t33);
        /* 569d4b fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t33);
        /* 569d4f fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t33);
        /* 569d53 fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t32);
        /* 569d57 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t32);
        /* 569d5b call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x569d60u, 0, 0);
        /* 569d60 test edi, edi */
        const uint32_t t34 = (edi & edi);
        /* 569d62 jne 0x569d90 */
        if (t34 != 0) {
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_569d90;
        }
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_569d64;
        L_569d10: COVX(0x569d10);
        /* 569d10 push eax */
        const uint32_t t35 = eax;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 569d11 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x569d16u, 0, 0);
        /* 569d16 add esp, 0x4 */
        const uint32_t t36 = (uint32_t)(esp + 0x4u);
        esp = t36;
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_569d19;
        L_569da0: COVX(0x569da0);
        /* 569da0 movsx eax, byte ptr [0x1de4400] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4400u)];
        /* 569da7 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x569dacu, 0, 0);
        goto L_569dac;
        L_569bef: COVX(0x569bef);
        /* 569bef mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 569bf2 cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 569bf3 mov ecx, 0xb */
        ecx = 0xbu;
        /* 569bf8 idiv ecx */
        const uint32_t t37 = ecx;
        const uint64_t t38 = ((uint64_t)edx << 32) | eax;
        if ((int32_t)t37 == 0 || ((int32_t)t37 == -1 && t38 == 0x8000000000000000ull) || (int64_t)t38 / (int32_t)t37 != (int32_t)((int64_t)t38 / (int32_t)t37)) { X86C_DIVERR(0x569bfau); }
        eax = (uint32_t)(int32_t)((int64_t)t38 / (int32_t)t37); edx = (uint32_t)(int32_t)((int64_t)t38 % (int32_t)t37);
        /* 569bfa mov edi, edx */
        edi = edx;
        /* 569bfc mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 569c02 mov dword ptr [edx + 0x20], 0x1361d18 */
        wr32((gp(g, edx) + 0x20), 0x1361d18u);
        /* rv1215c: when edi != 0 (91% of trees), push/translate/rot/scale/pop does zero draws — skip straight to 569da0 */
        if (edi != 0u) { fl_z = 0; fl_s = ((int32_t)edi < 0); goto L_569da0; }
        /* 569c09 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x569c0eu, 0, 0);
        /* 569c0e fld dword ptr [esi + 0x1c] */
        const double t39 = (double)ldf((gp(g, esi) + 0x1c));
        /* 569c11 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 569c17 sub esp, 0xc */
        const uint32_t t40 = (uint32_t)(esp - 0xcu);
        const uint32_t t41 = esp;
        esp = t40;
        /* 569c1a fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t39);
        /* 569c1e mov eax, ebx */
        eax = ebx;
        /* 569c20 fld dword ptr [esi + 0x18] */
        const double t42 = (double)ldf((gp(g, esi) + 0x18));
        /* 569c23 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t42);
        /* 569c27 fld dword ptr [esi + 0x14] */
        const double t43 = (double)ldf((gp(g, esi) + 0x14));
        /* 569c2a fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t43);
        /* 569c2d call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x569c32u, 0, 0);
        /* 569c32 mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 569c35 add esp, 0xc */
        const uint32_t t44 = (uint32_t)(esp + 0xcu);
        esp = t44;
        /* 569c38 test eax, eax */
        const uint32_t t45 = (eax & eax);
        /* 569c3a je 0x569c45 */
        if (t45 == 0) {
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_569c45;
        }
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_569c3c;
        L_569d90: COVX(0x569d90);
        /* 569d90 lea eax, [ebx - 0x30] */
        eax = (uint32_t)(ebx + 0xffffffd0u);
        /* 569d93 cmp eax, dword ptr [0x267053c] */
        const uint32_t t46 = eax;
        const uint32_t t47 = rd32(g + (uint32_t)(0x267053cu));
        /* 569d99 jb 0x569da0 */
        if (t46 < t47) {
        fl_z = (uint32_t)t46 == (uint32_t)t47; fl_s = ((int32_t)(uint32_t)(t46 - t47) < 0);
        goto L_569da0;
        }
        fl_z = (uint32_t)t46 == (uint32_t)t47; fl_s = ((int32_t)(uint32_t)(t46 - t47) < 0);
        goto L_569d9b;
        L_569d64: COVX(0x569d64);
        /* 569d64 mov eax, dword ptr [0x12ed93c] */
        eax = rd32(g + (uint32_t)(0x12ed93cu));
        /* 569d69 mov edi, dword ptr [eax + 0x2c] */
        edi = rd32((gp(g, eax) + 0x2c));
        /* 569d6c test edi, edi */
        const uint32_t t48 = (edi & edi);
        /* 569d6e je 0x569d90 */
        if (t48 == 0) {
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_569d90;
        }
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_569d70;
        L_569c45: COVX(0x569c45);
        /* 569c45 fld dword ptr [esp + 0xc] */
        const double t49 = (double)ldf((gp(g, esp) + 0xc));
        /* 569c49 mov edx, ebx */
        edx = ebx;
        /* 569c4b fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t49);
        /* 569c4f lea ecx, [esp + 0x10] */
        ecx = (uint32_t)(esp + 0x10u);
        /* 569c53 fld dword ptr [0x8af004] */
        const double t50 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 569c59 mov eax, ebx */
        eax = ebx;
        /* 569c5b fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t50);
        /* 569c5f fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t50);
        /* 569c63 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t50);
        /* 569c67 fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t50);
        /* 569c6b fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t50);
        /* 569c6f fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t50);
        /* 569c73 fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t50);
        /* 569c77 fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t50);
        /* 569c7b fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t50);
        /* 569c7f fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t49);
        /* 569c83 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t49);
        /* 569c87 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x569c8cu, 0, 0);
        /* 569c8c test edi, edi */
        const uint32_t t51 = (edi & edi);
        /* 569c8e jne 0x569d90 */
        if (t51 != 0) {
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_569d90;
        }
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_569c94;
        L_569c3c: COVX(0x569c3c);
        /* 569c3c push eax */
        const uint32_t t52 = eax;
        esp -= 4; wr32(gp(g, esp), t52);
        /* 569c3d call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x569c42u, 0, 0);
        /* 569c42 add esp, 0x4 */
        const uint32_t t53 = (uint32_t)(esp + 0x4u);
        esp = t53;
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_569c45;
        L_569d9b: COVX(0x569d9b);
        /* 569d9b mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_569da0;
        L_569d70: COVX(0x569d70);
        /* 569d70 push 0x0 */
        const uint32_t t54 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t54);
        /* 569d72 push 0x1361d10 */
        const uint32_t t55 = 0x1361d10u;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 569d77 mov ebx, edi */
        ebx = edi;
        /* 569d79 mov eax, esi */
        eax = esi;
        /* 569d7b call 0x569a50 */
        CALL(sub_569a50, 0x569a50u, 0x569d80u, 0, 0);
        /* 569d80 mov edi, dword ptr [edi + 0x30] */
        edi = rd32((gp(g, edi) + 0x30));
        /* 569d83 add esp, 0x8 */
        const uint32_t t56 = (uint32_t)(esp + 0x8u);
        esp = t56;
        /* 569d86 test edi, edi */
        const uint32_t t57 = (edi & edi);
        /* 569d88 jne 0x569d70 */
        if (t57 != 0) {
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_569d70;
        }
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_569d8a;
        L_569c94: COVX(0x569c94);
        /* 569c94 mov eax, dword ptr [0x12bc174] */
        eax = rd32(g + (uint32_t)(0x12bc174u));
        /* 569c99 mov edi, dword ptr [eax + 0x2c] */
        edi = rd32((gp(g, eax) + 0x2c));
        /* 569c9c test edi, edi */
        const uint32_t t58 = (edi & edi);
        /* 569c9e je 0x569d90 */
        if (t58 == 0) {
        fl_z = t58 == 0; fl_s = ((int32_t)t58 < 0);
        goto L_569d90;
        }
        fl_z = t58 == 0; fl_s = ((int32_t)t58 < 0);
        goto L_569ca4;
        L_569d8a: COVX(0x569d8a);
        /* 569d8a mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_569d90;
        L_569ca4: COVX(0x569ca4);
        /* 569ca4 push 0x1 */
        const uint32_t t59 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t59);
        /* 569ca6 push 0x1361d18 */
        const uint32_t t60 = 0x1361d18u;
        esp -= 4; wr32(gp(g, esp), t60);
        /* 569cab mov ebx, edi */
        ebx = edi;
        /* 569cad mov eax, esi */
        eax = esi;
        /* 569caf call 0x569a50 */
        CALL(sub_569a50, 0x569a50u, 0x569cb4u, 0, 0);
        /* 569cb4 mov edi, dword ptr [edi + 0x30] */
        edi = rd32((gp(g, edi) + 0x30));
        /* 569cb7 add esp, 0x8 */
        const uint32_t t61 = (uint32_t)(esp + 0x8u);
        esp = t61;
        /* 569cba test edi, edi */
        const uint32_t t62 = (edi & edi);
        /* 569cbc jne 0x569ca4 */
        if (t62 != 0) {
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_569ca4;
        }
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_569cbe;
        L_569cbe: COVX(0x569cbe);
        /* 569cbe jmp 0x569d8a */
        goto L_569d8a;
    
out:
    X86C_EPILOGUE
}
void *sub_569b80(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x569B80U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_569b80(s, g, SELF, 1); else body_569b80(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_53fc10(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_53fc10: COVX(0x53fc10);
        /* 53fc10 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 53fc11 push edi */
        const uint32_t t1 = edi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 53fc12 mov edi, dword ptr [esp + 0xc] */
        edi = rd32((gp(g, esp) + 0xc));
        /* 53fc16 mov ebp, dword ptr [edi + 0x34] */
        ebp = rd32((gp(g, edi) + 0x34));
        /* 53fc19 cmp byte ptr [ebp], 0x0 */
        const uint32_t t2 = (uint32_t)g[(uint32_t)(ebp)];
        const uint32_t t3 = 0x0u;
        /* 53fc1d jne 0x53fc35 */
        if ((uint8_t)t2 != (uint8_t)t3) {
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_53fc35;
        }
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_53fc1f;
        L_53fc35: COVX(0x53fc35);
        /* 53fc35 cmp dword ptr [0x1dbe634], 0x0 */
        const uint32_t t4 = rd32(g + (uint32_t)(0x1dbe634u));
        const uint32_t t5 = 0x0u;
        /* 53fc3c je 0x53fcb4 */
        if (t4 == t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_53fcb4;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_53fc3e;
        L_53fc1f: COVX(0x53fc1f);
        /* 53fc1f push -0x1 */
        const uint32_t t6 = 0xffffffffu;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 53fc21 push 0x538be0 */
        const uint32_t t7 = 0x538be0u;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 53fc26 mov eax, edi */
        eax = edi;
        /* 53fc28 call 0x53d890 */
        CALL(sub_53d890, 0x53d890u, 0x53fc2du, 0, 0);
        /* 53fc2d mov eax, dword ptr [edi + 0x34] */
        eax = rd32((gp(g, edi) + 0x34));
        /* 53fc30 add esp, 0x8 */
        const uint32_t t8 = (uint32_t)(esp + 0x8u);
        esp = t8;
        /* 53fc33 inc byte ptr [eax] */
        const uint32_t t9 = (uint32_t)((uint32_t)g[(uint32_t)(eax)] + 1u);
        g[(uint32_t)(eax)] = (u8)(t9);
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_53fc35;
        L_53fcb4: COVX(0x53fcb4);
        /* 53fcb4 pop edi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        edi = t10;
        /* 53fcb5 pop ebp */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        ebp = t11;
        /* 53fcb6 ret  */
        esp += 4;
        goto out;
        L_53fc3e: COVX(0x53fc3e);
        /* 53fc3e push esi */
        const uint32_t t12 = esi;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 53fc3f call 0x53faf0 */
        CALL(sub_53faf0, 0x53faf0u, 0x53fc44u, 0, 0);
        /* 53fc44 mov eax, dword ptr [edi + 0x34] */
        eax = rd32((gp(g, edi) + 0x34));
        /* 53fc47 test byte ptr [eax + 0xa0], 0x4 */
        const uint32_t t13 = ((uint32_t)g[(uint32_t)(eax + 0xa0u)] & 0x4u);
        /* 53fc4e je 0x53fc5b */
        if (t13 == 0) {
        fl_z = t13 == 0; fl_s = ((int8_t)t13 < 0);
        goto L_53fc5b;
        }
        fl_z = t13 == 0; fl_s = ((int8_t)t13 < 0);
        goto L_53fc50;
        L_53fc5b: COVX(0x53fc5b);
        /* 53fc5b push ebx */
        const uint32_t t14 = ebx;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 53fc5c mov eax, edi */
        eax = edi;
        /* 53fc5e call 0x53cb70 */
        CALL(sub_53cb70, 0x53cb70u, 0x53fc63u, 0, 0);
        /* 53fc63 mov eax, edi */
        eax = edi;
        /* 53fc65 call 0x53a3e0 */
        CALL(sub_53a3e0, 0x53a3e0u, 0x53fc6au, 0, 0);
        /* 53fc6a mov ebx, edi */
        ebx = edi;
        /* 53fc6c call 0x56ccf0 */
        CALL(sub_56ccf0, 0x56ccf0u, 0x53fc71u, 0, 0);
        /* 53fc71 mov eax, edi */
        eax = edi;
        /* 53fc73 call 0x796780 */
        CALL(sub_796780, 0x796780u, 0x53fc78u, 0, 0);
        /* 53fc78 mov eax, edi */
        eax = edi;
        /* 53fc7a call 0x53df00 */
        CALL(sub_53df00, 0x53df00u, 0x53fc7fu, 0, 0);
        /* 53fc7f inc dword ptr [ebp + 0x30] */
        const uint32_t t15 = (uint32_t)(rd32((gp(g, ebp) + 0x30)) + 1u);
        wr32((gp(g, ebp) + 0x30), t15);
        /* 53fc82 test byte ptr [ebp + 0xa0], 0x8 */
        const uint32_t t16 = ((uint32_t)g[(uint32_t)(ebp + 0xa0u)] & 0x8u);
        /* 53fc89 pop ebx */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        ebx = t17;
        /* 53fc8a je 0x53fc95 */
        if (t16 == 0) {
        fl_z = t16 == 0; fl_s = ((int8_t)t16 < 0);
        goto L_53fc95;
        }
        fl_z = t16 == 0; fl_s = ((int8_t)t16 < 0);
        goto L_53fc8c;
        L_53fc50: COVX(0x53fc50);
        /* 53fc50 lea esi, [eax + 0xac] */
        esi = (uint32_t)(eax + 0xacu);
        /* 53fc56 call 0x7938d0 */
        CALL(sub_7938d0, 0x7938d0u, 0x53fc5bu, 0, 0);
        goto L_53fc5b;
        L_53fc95: COVX(0x53fc95);
        /* 53fc95 mov eax, edi */
        eax = edi;
        /* 53fc97 call 0x47e6c0 */
        CALL(sub_47e6c0, 0x47e6c0u, 0x53fc9cu, 0, 0);
        goto L_53fc9c;
        L_53fc8c: COVX(0x53fc8c);
        /* 53fc8c mov esi, edi */
        esi = edi;
        /* 53fc8e call 0x47e750 */
        CALL(sub_47e750, 0x47e750u, 0x53fc93u, 0, 0);
        /* 53fc93 jmp 0x53fc9c */
        goto L_53fc9c;
        L_53fc9c: COVX(0x53fc9c);
        /* 53fc9c mov eax, dword ptr [ebp + 0x5c] */
        eax = rd32((gp(g, ebp) + 0x5c));
        /* 53fc9f cmp byte ptr [eax + 0xdd], 0x3 */
        const uint32_t t18 = (uint32_t)g[(uint32_t)(eax + 0xddu)];
        const uint32_t t19 = 0x3u;
        /* 53fca6 jne 0x53fcb3 */
        if ((uint8_t)t18 != (uint8_t)t19) {
        fl_z = (uint8_t)t18 == (uint8_t)t19; fl_s = ((int8_t)(uint8_t)(t18 - t19) < 0);
        goto L_53fcb3;
        }
        fl_z = (uint8_t)t18 == (uint8_t)t19; fl_s = ((int8_t)(uint8_t)(t18 - t19) < 0);
        goto L_53fca8;
        L_53fcb3: COVX(0x53fcb3);
        /* 53fcb3 pop esi */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        esi = t20;
        goto L_53fcb4;
        L_53fca8: COVX(0x53fca8);
        /* 53fca8 lea esi, [ebp + 0xf8] */
        esi = (uint32_t)(ebp + 0xf8u);
        /* 53fcae call 0x7938d0 */
        CALL(sub_7938d0, 0x7938d0u, 0x53fcb3u, 0, 0);
        goto L_53fcb3;
    
out:
    X86C_EPILOGUE
}
void *sub_53fc10(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x53FC10U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_53fc10(s, g, SELF, 1); else body_53fc10(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_5698a0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_5698a0: COVX(0x5698a0);
        if (sa2v_chao_cone_cull(g, rd32(gp(g, esp) + 4u), 20.0f, 0.0f, 0)) {
            esp += 4;
            goto out;
        }
        /* 5698a0 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 5698a4 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 5698a5 push ebp */
        const uint32_t t1 = ebp;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 5698a6 mov ebp, dword ptr [eax + 0x34] */
        ebp = rd32((gp(g, eax) + 0x34));
        /* 5698a9 mov eax, dword ptr [eax + 0x38] */
        eax = rd32((gp(g, eax) + 0x38));
        /* 5698ac mov dword ptr [esp + 0xc], eax */
        wr32((gp(g, esp) + 0xc), eax);
        /* 5698b0 movsx eax, byte ptr [0x1de4664] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4664u)];
        /* 5698b7 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x5698bcu, 0, 0);
        /* 5698bc mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5698c2 mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 5698c8 lea eax, [ebx + 0x30] */
        eax = (uint32_t)(ebx + 0x30u);
        /* 5698cb mov dword ptr [ecx + 0x20], 0x1361d08 */
        wr32((gp(g, ecx) + 0x20), 0x1361d08u);
        /* 5698d2 cmp eax, dword ptr [0x2670588] */
        const uint32_t t2 = eax;
        const uint32_t t3 = rd32(g + (uint32_t)(0x2670588u));
        /* 5698d8 ja 0x5698f1 */
        if (t2 > t3) {
        fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
        goto L_5698f1;
        }
        fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
        goto L_5698da;
        L_5698f1: COVX(0x5698f1);
        /* 5698f1 fld dword ptr [ebp + 0x1c] */
        const double t4 = (double)ldf((gp(g, ebp) + 0x1c));
        /* 5698f4 sub esp, 0xc */
        const uint32_t t5 = (uint32_t)(esp - 0xcu);
        const uint32_t t6 = esp;
        esp = t5;
        /* 5698f7 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t4);
        /* 5698fb mov eax, ebx */
        eax = ebx;
        /* 5698fd fld dword ptr [ebp + 0x18] */
        const double t7 = (double)ldf((gp(g, ebp) + 0x18));
        /* 569900 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t7);
        /* 569904 fld dword ptr [ebp + 0x14] */
        const double t8 = (double)ldf((gp(g, ebp) + 0x14));
        /* 569907 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t8);
        /* 56990a call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x56990fu, 0, 0);
        /* 56990f mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 569912 add esp, 0xc */
        const uint32_t t9 = (uint32_t)(esp + 0xcu);
        esp = t9;
        /* 569915 test eax, eax */
        const uint32_t t10 = (eax & eax);
        /* 569917 je 0x569922 */
        if (t10 == 0) {
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_569922;
        }
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_569919;
        L_5698da: COVX(0x5698da);
        /* 5698da push esi */
        const uint32_t t11 = esi;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 5698db push edi */
        const uint32_t t12 = edi;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 5698dc mov esi, ebx */
        esi = ebx;
        /* 5698de mov ecx, 0xc */
        ecx = 0xcu;
        /* 5698e3 mov edi, eax */
        edi = eax;
        /* 5698e5 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5698e7 mov ebx, eax */
        ebx = eax;
        /* 5698e9 pop edi */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        edi = t13;
        /* 5698ea mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        /* 5698f0 pop esi */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        esi = t14;
        goto L_5698f1;
        L_569922: COVX(0x569922);
        /* 569922 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 569925 test eax, eax */
        const uint32_t t15 = (eax & eax);
        /* 569927 je 0x569932 */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_569932;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_569929;
        L_569919: COVX(0x569919);
        /* 569919 push eax */
        const uint32_t t16 = eax;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 56991a call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x56991fu, 0, 0);
        /* 56991f add esp, 0x4 */
        const uint32_t t17 = (uint32_t)(esp + 0x4u);
        esp = t17;
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_569922;
        L_569932: COVX(0x569932);
        /* 569932 fld dword ptr [0x8af004] */
        const double t18 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 569938 sub esp, 0xc */
        const uint32_t t19 = (uint32_t)(esp - 0xcu);
        const uint32_t t20 = esp;
        esp = t19;
        /* 56993b fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t18);
        /* 56993f mov eax, ebx */
        eax = ebx;
        /* 569941 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t18);
        /* 569945 fld dword ptr [ebp + 0x28] */
        const double t21 = (double)ldf((gp(g, ebp) + 0x28));
        /* 569948 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t21);
        /* 56994b call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x569950u, 0, 0);
        /* 569950 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 569954 add esp, 0xc */
        const uint32_t t22 = (uint32_t)(esp + 0xcu);
        esp = t22;
        /* 569957 mov ecx, 0x13083a4 */
        ecx = 0x13083a4u;
        /* 56995c call 0x793f90 */
        CALL(sub_793f90, 0x793f90u, 0x569961u, 0, 0);
        /* 569961 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 569966 add eax, -0x30 */
        const uint32_t t23 = (uint32_t)(eax + 0xffffffd0u);
        eax = t23;
        /* 569969 pop ebp */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        ebp = t24;
        /* 56996a pop ebx */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        ebx = t25;
        /* 56996b cmp eax, dword ptr [0x267053c] */
        const uint32_t t26 = eax;
        const uint32_t t27 = rd32(g + (uint32_t)(0x267053cu));
        /* 569971 jb 0x569978 */
        if (t26 < t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_569978;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_569973;
        L_569929: COVX(0x569929);
        /* 569929 push eax */
        const uint32_t t28 = eax;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 56992a call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x56992fu, 0, 0);
        /* 56992f add esp, 0x4 */
        const uint32_t t29 = (uint32_t)(esp + 0x4u);
        esp = t29;
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_569932;
        L_569978: COVX(0x569978);
        /* 569978 movsx eax, byte ptr [0x1de4400] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4400u)];
        /* 56997f jmp 0x487060 */
        goto L_487060;
        L_569973: COVX(0x569973);
        /* 569973 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_569978;
        L_487060: COVX(0x487060);
        /* 487060 sub esp, 0x1c */
        const uint32_t t30 = (uint32_t)(esp - 0x1cu);
        const uint32_t t31 = esp;
        esp = t30;
        /* 487063 push esi */
        const uint32_t t32 = esi;
        esp -= 4; wr32(gp(g, esp), t32);
        /* 487064 push edi */
        const uint32_t t33 = edi;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 487065 lea edi, [eax + 2*eax] */
        edi = (uint32_t)(eax + 2*eax);
        /* 487068 mov esi, eax */
        esi = eax;
        /* 48706a shl edi, 0x4 */
        const uint32_t t34 = (uint32_t)(edi << 4);
        edi = t34;
        /* 48706d shl esi, 0x5 */
        const uint32_t t35 = (uint32_t)(esi << 5);
        esi = t35;
        /* 487070 add edi, 0x1de4420 */
        const uint32_t t36 = (uint32_t)(edi + 0x1de4420u);
        edi = t36;
        /* 487076 add esi, 0x1de4280 */
        const uint32_t t37 = (uint32_t)(esi + 0x1de4280u);
        esi = t37;
        /* 48707c sub esp, 0xc */
        const uint32_t t38 = (uint32_t)(esp - 0xcu);
        const uint32_t t39 = esp;
        esp = t38;
        /* 48707f test byte ptr [edi + 0x24], 0x1 */
        const uint32_t t40 = ((uint32_t)g[(uint32_t)(edi + 0x24u)] & 0x1u);
        /* 487083 je 0x4870c8 */
        if (t40 == 0) {
        fl_z = t40 == 0; fl_s = ((int8_t)t40 < 0);
        goto L_4870c8;
        }
        fl_z = t40 == 0; fl_s = ((int8_t)t40 < 0);
        goto L_487085;
        L_4870c8: COVX(0x4870c8);
        /* 4870c8 fld dword ptr [esi] */
        const double t41 = (double)ldf(gp(g, esi));
        /* 4870ca fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t41);
        /* 4870ce fld dword ptr [esi + 0x4] */
        const double t42 = (double)ldf((gp(g, esi) + 0x4));
        /* 4870d1 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t42);
        /* 4870d5 fld dword ptr [esi + 0x8] */
        const double t43 = (double)ldf((gp(g, esi) + 0x8));
        /* 4870d8 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t43);
        /* 4870dc fld dword ptr [esi + 0x1c] */
        const double t44 = (double)ldf((gp(g, esi) + 0x1c));
        /* 4870df fmul dword ptr [esi + 0x10] */
        const double t45 = R(t44 * (double)ldf((gp(g, esi) + 0x10)));
        /* 4870e2 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t45);
        /* 4870e6 fld dword ptr [esp + 0x14] */
        const double t46 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870ea fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t46);
        /* 4870ee fld dword ptr [esi + 0x10] */
        const double t47 = (double)ldf((gp(g, esi) + 0x10));
        /* 4870f1 fmul dword ptr [esi + 0x18] */
        const double t48 = R(t47 * (double)ldf((gp(g, esi) + 0x18)));
        /* 4870f4 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t48);
        /* 4870f8 fld dword ptr [esp + 0x14] */
        const double t49 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870fc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t49);
        /* 487100 fld dword ptr [esi + 0x14] */
        const double t50 = (double)ldf((gp(g, esi) + 0x14));
        /* 487103 fmul dword ptr [esi + 0x10] */
        const double t51 = R(t50 * (double)ldf((gp(g, esi) + 0x10)));
        /* 487106 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t51);
        /* 48710a fld dword ptr [esp + 0x14] */
        const double t52 = (double)ldf((gp(g, esp) + 0x14));
        /* 48710e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t52);
        /* 487111 call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x487116u, 0, 0);
        /* 487116 fld dword ptr [esi + 0x1c] */
        const double t53 = (double)ldf((gp(g, esi) + 0x1c));
        /* 487119 fmul dword ptr [esi + 0xc] */
        const double t54 = R(t53 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48711c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t54);
        /* 487120 fld dword ptr [esp + 0x14] */
        const double t55 = (double)ldf((gp(g, esp) + 0x14));
        /* 487124 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t55);
        /* 487128 fld dword ptr [esi + 0x18] */
        const double t56 = (double)ldf((gp(g, esi) + 0x18));
        /* 48712b fmul dword ptr [esi + 0xc] */
        const double t57 = R(t56 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48712e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t57);
        /* 487132 fld dword ptr [esp + 0x14] */
        const double t58 = (double)ldf((gp(g, esp) + 0x14));
        /* 487136 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t58);
        /* 48713a fld dword ptr [esi + 0x14] */
        const double t59 = (double)ldf((gp(g, esi) + 0x14));
        /* 48713d fmul dword ptr [esi + 0xc] */
        const double t60 = R(t59 * (double)ldf((gp(g, esi) + 0xc)));
        /* 487140 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t60);
        /* 487144 fld dword ptr [esp + 0x14] */
        const double t61 = (double)ldf((gp(g, esp) + 0x14));
        { const double n0_ = t61; x[0] = n0_; }
        goto L_487148;
        L_487085: COVX(0x487085);
        /* 487085 fld dword ptr [edi] */
        const double t62 = (double)ldf(gp(g, edi));
        /* 487087 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t62);
        /* 48708b fld dword ptr [edi + 0x4] */
        const double t63 = (double)ldf((gp(g, edi) + 0x4));
        /* 48708e fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t63);
        /* 487092 fld dword ptr [edi + 0x8] */
        const double t64 = (double)ldf((gp(g, edi) + 0x8));
        /* 487095 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t64);
        /* 487099 fld dword ptr [edi + 0x20] */
        const double t65 = (double)ldf((gp(g, edi) + 0x20));
        /* 48709c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t65);
        /* 4870a0 fld dword ptr [edi + 0x1c] */
        const double t66 = (double)ldf((gp(g, edi) + 0x1c));
        /* 4870a3 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t66);
        /* 4870a7 fld dword ptr [edi + 0x18] */
        const double t67 = (double)ldf((gp(g, edi) + 0x18));
        /* 4870aa fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t67);
        /* 4870ad call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x4870b2u, 0, 0);
        /* 4870b2 fld dword ptr [edi + 0x14] */
        const double t68 = (double)ldf((gp(g, edi) + 0x14));
        /* 4870b5 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t68);
        /* 4870b9 fld dword ptr [edi + 0x10] */
        const double t69 = (double)ldf((gp(g, edi) + 0x10));
        /* 4870bc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t69);
        /* 4870c0 fld dword ptr [edi + 0xc] */
        const double t70 = (double)ldf((gp(g, edi) + 0xc));
        /* 4870c3 jmp 0x487148 */
        { const double n0_ = t70; x[0] = n0_; }
        goto L_487148;
        L_487148: COVX(0x487148);
        /* 487148 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 48714b push 0x0 */
        const uint32_t t71 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t71);
        /* 48714d call 0x42a950 */
        CALL(sub_42a950, 0x42a950u, 0x487152u, 0, 0);
        /* 487152 fld dword ptr [0x8af004] */
        const double t72 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 487158 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48715d fst dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)t72);
        /* 487160 add esp, 0x10 */
        const uint32_t t73 = (uint32_t)(esp + 0x10u);
        esp = t73;
        /* 487163 fst dword ptr [eax + 0x2c] */
        stf((gp(g, eax) + 0x2c), (float)t72);
        /* 487166 fld1  */
        /* 487168 fstp dword ptr [eax + 0x30] */
        stf((gp(g, eax) + 0x30), (float)1.0);
        /* 48716b fld dword ptr [0x104dd30] */
        const double t74 = (double)ldf(g + (uint32_t)(0x104dd30u));
        /* 487171 fstp dword ptr [eax + 0x38] */
        stf((gp(g, eax) + 0x38), (float)t74);
        /* 487174 fstp dword ptr [eax + 0x3c] */
        stf((gp(g, eax) + 0x3c), (float)t72);
        /* 487177 fld dword ptr [0xc64b44] */
        const double t75 = (double)ldf(g + (uint32_t)(0xc64b44u));
        /* 48717d fstp dword ptr [eax + 0x40] */
        stf((gp(g, eax) + 0x40), (float)t75);
        /* 487180 fld dword ptr [0x1196584] */
        const double t76 = (double)ldf(g + (uint32_t)(0x1196584u));
        /* 487186 fstp dword ptr [eax + 0x34] */
        stf((gp(g, eax) + 0x34), (float)t76);
        /* 487189 mov al, -0x1 */
        eax = (eax & ~(0xFFu << 0)) | (((0xffffffffu) & 0xFFu) << 0);
        /* 48718b mov byte ptr [esp + 0x8], al */
        g[(uint32_t)(esp + 0x8u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48718f mov byte ptr [esp + 0x9], al */
        g[(uint32_t)(esp + 0x9u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487193 mov byte ptr [esp + 0xa], al */
        g[(uint32_t)(esp + 0xau)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487197 mov byte ptr [esp + 0xb], al */
        g[(uint32_t)(esp + 0xbu)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48719b mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 48719f push eax */
        const uint32_t t77 = eax;
        esp -= 4; wr32(gp(g, esp), t77);
        /* 4871a0 mov eax, 0x1 */
        eax = 0x1u;
        /* 4871a5 call 0x41f4e0 */
        CALL(sub_41f4e0, 0x41f4e0u, 0x4871aau, 0, 0);
        /* 4871aa mov ecx, dword ptr [0x174b468] */
        ecx = rd32(g + (uint32_t)(0x174b468u));
        /* 4871b0 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4871b6 or dword ptr [0x26702e0], ecx */
        const uint32_t t78 = (uint32_t)(rd32(g + (uint32_t)(0x26702e0u)) | ecx);
        wr32(g + (uint32_t)(0x26702e0u), t78);
        /* 4871bc add esp, 0x4 */
        const uint32_t t79 = (uint32_t)(esp + 0x4u);
        esp = t79;
        /* 4871bf lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 4871c3 lea eax, [esp + 0xc] */
        eax = (uint32_t)(esp + 0xcu);
        /* 4871c7 mov ecx, esi */
        ecx = esi;
        /* 4871c9 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x4871ceu, 0, 0);
        /* 4871ce fld dword ptr [0x2670534] */
        const double t80 = (double)ldf(g + (uint32_t)(0x2670534u));
        /* 4871d4 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 4871d9 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t80);
        /* 4871dd fld dword ptr [esp + 0x18] */
        const double t81 = (double)ldf((gp(g, esp) + 0x18));
        /* 4871e1 lea edx, [esp + 0xc] */
        edx = (uint32_t)(esp + 0xcu);
        /* 4871e5 fchs  */
        const double t82 = -t81;
        /* 4871e7 push 0x0 */
        const uint32_t t83 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t83);
        /* 4871e9 fld dword ptr [esp + 0xc] */
        const double t84 = (double)ldf((gp(g, esp) + 0xc));
        /* 4871ed mov ecx, edx */
        ecx = edx;
        /* 4871ef fld st(0) */
        /* 4871f1 fmulp st(2), st */
        const double t85 = R(t82 * t84);
        /* 4871f3 fxch st(1) */
        /* 4871f5 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t85);
        /* 4871f7 fld dword ptr [esp + 0x20] */
        const double t86 = (double)ldf((gp(g, esp) + 0x20));
        /* 4871fb fchs  */
        const double t87 = -t86;
        /* 4871fd fmul st, st(1) */
        const double t88 = R(t87 * t84);
        /* 4871ff fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t88);
        /* 487202 fld dword ptr [esp + 0x24] */
        const double t89 = (double)ldf((gp(g, esp) + 0x24));
        /* 487206 fchs  */
        const double t90 = -t89;
        /* 487208 fmulp st(1), st */
        const double t91 = R(t84 * t90);
        /* 48720a fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t91);
        /* 48720d mov eax, esi */
        eax = esi;
        /* 48720f fld dword ptr [esp + 0x10] */
        const double t92 = (double)ldf((gp(g, esp) + 0x10));
        /* 487213 fld qword ptr [0x9063f0] */
        const double t93 = ldd(g + (uint32_t)(0x9063f0u));
        /* 487219 fmul st(1), st */
        const double t94 = R(t92 * t93);
        /* 48721b fxch st(1) */
        /* 48721d fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t94);
        /* 487221 fld dword ptr [esp + 0x14] */
        const double t95 = (double)ldf((gp(g, esp) + 0x14));
        /* 487225 fmul st, st(1) */
        const double t96 = R(t95 * t93);
        /* 487227 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t96);
        /* 48722b fmul dword ptr [esp + 0x18] */
        const double t97 = R(t93 * (double)ldf((gp(g, esp) + 0x18)));
        /* 48722f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t97);
        /* 487233 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x487238u, 0, 0);
        /* 487238 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48723d fld dword ptr [esp + 0x10] */
        const double t98 = (double)ldf((gp(g, esp) + 0x10));
        /* 487241 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t98);
        /* 487243 add esp, 0x4 */
        const uint32_t t99 = (uint32_t)(esp + 0x4u);
        esp = t99;
        /* 487246 fld dword ptr [esp + 0x10] */
        const double t100 = (double)ldf((gp(g, esp) + 0x10));
        /* 48724a fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t100);
        /* 48724d fld dword ptr [esp + 0x14] */
        const double t101 = (double)ldf((gp(g, esp) + 0x14));
        /* 487251 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t101);
        /* 487254 xor eax, eax */
        eax = 0u;
        /* 487256 pop edi */
        const uint32_t t102 = rd32(gp(g, esp));
        esp += 4;
        edi = t102;
        /* 487257 pop esi */
        const uint32_t t103 = rd32(gp(g, esp));
        esp += 4;
        esi = t103;
        /* 487258 add esp, 0x1c */
        const uint32_t t104 = (uint32_t)(esp + 0x1cu);
        esp = t104;
        /* 48725b jmp 0x42aa60 */
        fl_z = t104 == 0; fl_s = ((int32_t)t104 < 0);
        goto L_42aa60;
        L_42aa60: COVX(0x42aa60);
        /* 42aa60 mov edx, dword ptr [4*eax + 0x174b468] */
        edx = rd32(g + (uint32_t)(4*eax + 0x174b468u));
        /* 42aa67 shl eax, 0x6 */
        const uint32_t t105 = (uint32_t)(eax << 6);
        eax = t105;
        /* 42aa6a mov eax, dword ptr [eax + 0x25f0120] */
        eax = rd32((gp(g, eax) + 0x25f0120));
        /* 42aa70 or ecx, -0x1 */
        const uint32_t t106 = (uint32_t)(ecx | 0xffffffffu);
        ecx = t106;
        /* 42aa73 cmp edx, 0x1 */
        const uint32_t t107 = edx;
        const uint32_t t108 = 0x1u;
        /* 42aa76 jne 0x42aa7f */
        if (t107 != t108) {
        fl_z = (uint32_t)t107 == (uint32_t)t108; fl_s = ((int32_t)(uint32_t)(t107 - t108) < 0);
        goto L_42aa7f;
        }
        fl_z = (uint32_t)t107 == (uint32_t)t108; fl_s = ((int32_t)(uint32_t)(t107 - t108) < 0);
        goto L_42aa78;
        L_42aa7f: COVX(0x42aa7f);
        /* 42aa7f cmp edx, 0x2 */
        const uint32_t t109 = edx;
        const uint32_t t110 = 0x2u;
        /* 42aa82 jne 0x42aa8c */
        if (t109 != t110) {
        fl_z = (uint32_t)t109 == (uint32_t)t110; fl_s = ((int32_t)(uint32_t)(t109 - t110) < 0);
        goto L_42aa8c;
        }
        fl_z = (uint32_t)t109 == (uint32_t)t110; fl_s = ((int32_t)(uint32_t)(t109 - t110) < 0);
        goto L_42aa84;
        L_42aa78: COVX(0x42aa78);
        /* 42aa78 xor ecx, ecx */
        ecx = 0u;
        /* 42aa7a jmp 0x4240d0 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4240d0;
        L_42aa8c: COVX(0x42aa8c);
        /* 42aa8c cmp edx, 0x4 */
        const uint32_t t111 = edx;
        const uint32_t t112 = 0x4u;
        /* 42aa8f jne 0x42aa99 */
        if (t111 != t112) {
        fl_z = (uint32_t)t111 == (uint32_t)t112; fl_s = ((int32_t)(uint32_t)(t111 - t112) < 0);
        goto L_42aa99;
        }
        fl_z = (uint32_t)t111 == (uint32_t)t112; fl_s = ((int32_t)(uint32_t)(t111 - t112) < 0);
        goto L_42aa91;
        L_42aa84: COVX(0x42aa84);
        /* 42aa84 lea ecx, [edx - 0x1] */
        ecx = (uint32_t)(edx + 0xffffffffu);
        /* 42aa87 jmp 0x4240d0 */
        goto L_4240d0;
        L_4240d0: COVX(0x4240d0);
        if (&sa2v_d3d9_set_light_4240d0 && __builtin_expect(sa2v_d3d9_set_light_4240d0(g, ecx, eax), 1)) { eax = 0u; esp += 4; goto out; }
        /* 4240d0 push esi */
        const uint32_t t113 = esi;
        esp -= 4; wr32(gp(g, esp), t113);
        /* 4240d1 mov esi, ecx */
        esi = ecx;
        /* 4240d3 mov ecx, dword ptr [0x1a557bc] */
        ecx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 4240d9 push edi */
        const uint32_t t114 = edi;
        esp -= 4; wr32(gp(g, esp), t114);
        /* 4240da mov edi, eax */
        edi = eax;
        /* 4240dc mov eax, esi */
        eax = esi;
        /* 4240de shl eax, 0x4 */
        const uint32_t t115 = (uint32_t)(eax << 4);
        eax = t115;
        /* 4240e1 add eax, esi */
        const uint32_t t116 = (uint32_t)(eax + esi);
        eax = t116;
        /* 4240e3 lea eax, [ecx + 4*eax + 0x38] */
        eax = (uint32_t)(ecx + 4*eax + 0x38u);
        /* 4240e7 mov ecx, edi */
        ecx = edi;
        /* 4240e9 call 0x424170 */
        CALL(sub_424170, 0x424170u, 0x4240eeu, 0, 0);
        /* 4240ee mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4240f4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4240f6 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 4240fc push edi */
        const uint32_t t117 = edi;
        esp -= 4; wr32(gp(g, esp), t117);
        /* 4240fd lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 424100 push eax */
        const uint32_t t118 = eax;
        esp -= 4; wr32(gp(g, esp), t118);
        /* 424101 push 0x0 */
        const uint32_t t119 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t119);
        /* 424103 call edx */
        const uint32_t t120 = edx;
        CALLI(t120, 0x424105u, 0, 0);
        /* 424105 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42410b mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 42410d mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424113 lea edx, [edi + 0xc] */
        edx = (uint32_t)(edi + 0xcu);
        /* 424116 push edx */
        const uint32_t t121 = edx;
        esp -= 4; wr32(gp(g, esp), t121);
        /* 424117 lea edx, [esi + 0x18] */
        edx = (uint32_t)(esi + 0x18u);
        /* 42411a push edx */
        const uint32_t t122 = edx;
        esp -= 4; wr32(gp(g, esp), t122);
        /* 42411b push 0x0 */
        const uint32_t t123 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t123);
        /* 42411d call eax */
        const uint32_t t124 = eax;
        CALLI(t124, 0x42411fu, 0, 0);
        /* 42411f mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424125 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 424127 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 42412d lea eax, [edi + 0x18] */
        eax = (uint32_t)(edi + 0x18u);
        /* 424130 push eax */
        const uint32_t t125 = eax;
        esp -= 4; wr32(gp(g, esp), t125);
        /* 424131 lea eax, [esi + 0x1c] */
        eax = (uint32_t)(esi + 0x1cu);
        /* 424134 push eax */
        const uint32_t t126 = eax;
        esp -= 4; wr32(gp(g, esp), t126);
        /* 424135 push 0x0 */
        const uint32_t t127 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t127);
        /* 424137 call edx */
        const uint32_t t128 = edx;
        CALLI(t128, 0x424139u, 0, 0);
        /* 424139 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42413f mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 424141 mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424147 lea edx, [edi + 0x28] */
        edx = (uint32_t)(edi + 0x28u);
        /* 42414a push edx */
        const uint32_t t129 = edx;
        esp -= 4; wr32(gp(g, esp), t129);
        /* 42414b lea edx, [esi + 0x20] */
        edx = (uint32_t)(esi + 0x20u);
        /* 42414e push edx */
        const uint32_t t130 = edx;
        esp -= 4; wr32(gp(g, esp), t130);
        /* 42414f push 0x0 */
        const uint32_t t131 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t131);
        /* 424151 call eax */
        const uint32_t t132 = eax;
        CALLI(t132, 0x424153u, 0, 0);
        /* 424153 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424159 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 42415b mov eax, dword ptr [edx + 0xf4] */
        eax = rd32((gp(g, edx) + 0xf4));
        /* 424161 add edi, 0x38 */
        const uint32_t t133 = (uint32_t)(edi + 0x38u);
        edi = t133;
        /* 424164 push edi */
        const uint32_t t134 = edi;
        esp -= 4; wr32(gp(g, esp), t134);
        /* 424165 add esi, 0x24 */
        const uint32_t t135 = (uint32_t)(esi + 0x24u);
        esi = t135;
        /* 424168 push esi */
        const uint32_t t136 = esi;
        esp -= 4; wr32(gp(g, esp), t136);
        /* 424169 push 0x0 */
        const uint32_t t137 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t137);
        /* 42416b call eax */
        const uint32_t t138 = eax;
        CALLI(t138, 0x42416du, 0, 0);
        /* 42416d pop edi */
        const uint32_t t139 = rd32(gp(g, esp));
        esp += 4;
        edi = t139;
        /* 42416e pop esi */
        const uint32_t t140 = rd32(gp(g, esp));
        esp += 4;
        esi = t140;
        /* 42416f ret  */
        esp += 4;
        goto out;
        L_42aa99: COVX(0x42aa99);
        /* 42aa99 cmp edx, 0x8 */
        const uint32_t t141 = edx;
        const uint32_t t142 = 0x8u;
        /* 42aa9c jne 0x42aaa1 */
        if (t141 != t142) {
        fl_z = (uint32_t)t141 == (uint32_t)t142; fl_s = ((int32_t)(uint32_t)(t141 - t142) < 0);
        goto L_42aaa1;
        }
        fl_z = (uint32_t)t141 == (uint32_t)t142; fl_s = ((int32_t)(uint32_t)(t141 - t142) < 0);
        goto L_42aa9e;
        L_42aa91: COVX(0x42aa91);
        /* 42aa91 lea ecx, [edx - 0x2] */
        ecx = (uint32_t)(edx + 0xfffffffeu);
        /* 42aa94 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aaa1: COVX(0x42aaa1);
        /* 42aaa1 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aa9e: COVX(0x42aa9e);
        /* 42aa9e lea ecx, [edx - 0x5] */
        ecx = (uint32_t)(edx + 0xfffffffbu);
        goto L_42aaa1;
    
out:
    X86C_EPILOGUE
}
void *sub_5698a0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5698A0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_5698a0(s, g, SELF, 1); else body_5698a0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_56a9b0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_56a9b0: COVX(0x56a9b0);
        /* 56a9b0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 56a9b1 mov ebp, esp */
        ebp = esp;
        /* 56a9b3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 56a9b6 sub esp, 0x34 */
        const uint32_t t2 = (uint32_t)(esp - 0x34u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 56a9b9 fld dword ptr [0xb5d210] */
        const double t4 = (double)ldf(g + (uint32_t)(0xb5d210u));
        /* 56a9bf push ebx */
        const uint32_t t5 = ebx;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 56a9c0 push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 56a9c1 push edi */
        const uint32_t t7 = edi;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 56a9c2 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 56a9c5 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 56a9c8 mov ebx, dword ptr [edi + 0x34] */
        ebx = rd32((gp(g, edi) + 0x34));
        /* 56a9cb sub esp, 0xc */
        const uint32_t t8 = (uint32_t)(esp - 0xcu);
        const uint32_t t9 = esp;
        esp = t8;
        /* 56a9ce fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t4);
        /* 56a9d2 mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 56a9d6 fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t4);
        /* 56a9da mov eax, edi */
        eax = edi;
        /* 56a9dc fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t4);
        /* 56a9df call 0x54ac70 (neon49: fast cone pre-cull) */
        if (sa2v_chao_cone_cull(g, eax, ldf(gp(g, esp)), ldf(gp(g, esp) + 8u), 1)) {
            eax = 0u;
        } else {
            CALL(sub_54ac70, 0x54ac70u, 0x56a9e4u, 0, 0);
        }
        /* 56a9e4 add esp, 0xc */
        const uint32_t t10 = (uint32_t)(esp + 0xcu);
        esp = t10;
        /* 56a9e7 test eax, eax */
        const uint32_t t11 = (eax & eax);
        /* 56a9e9 je 0x56aad9 */
        if (t11 == 0) {
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_56aad9;
        }
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_56a9ef;
        L_56aad9: COVX(0x56aad9);
        /* 56aad9 pop edi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        edi = t12;
        /* 56aada pop esi */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        esi = t13;
        /* 56aadb pop ebx */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebx = t14;
        /* 56aadc mov esp, ebp */
        esp = ebp;
        /* 56aade pop ebp */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        ebp = t15;
        /* 56aadf ret  */
        esp += 4;
        goto out;
        L_56a9ef: COVX(0x56a9ef);
        /* 56a9ef movsx eax, byte ptr [0x1de4664] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4664u)];
        /* 56a9f6 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x56a9fbu, 0, 0);
        /* 56a9fb mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56aa01 mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 56aa07 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 56aa0a mov dword ptr [ecx + 0x20], 0x13669fc */
        wr32((gp(g, ecx) + 0x20), 0x13669fcu);
        /* 56aa11 cmp eax, dword ptr [0x2670588] */
        const uint32_t t16 = eax;
        const uint32_t t17 = rd32(g + (uint32_t)(0x2670588u));
        /* 56aa17 ja 0x56aa2d */
        if (t16 > t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_56aa2d;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_56aa19;
        L_56aa2d: COVX(0x56aa2d);
        /* 56aa2d fld dword ptr [ebx + 0x1c] */
        const double t18 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 56aa30 sub esp, 0xc */
        const uint32_t t19 = (uint32_t)(esp - 0xcu);
        const uint32_t t20 = esp;
        esp = t19;
        /* 56aa33 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t18);
        /* 56aa37 mov eax, esi */
        eax = esi;
        /* 56aa39 fld dword ptr [ebx + 0x18] */
        const double t21 = (double)ldf((gp(g, ebx) + 0x18));
        /* 56aa3c fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t21);
        /* 56aa40 fld dword ptr [ebx + 0x14] */
        const double t22 = (double)ldf((gp(g, ebx) + 0x14));
        /* 56aa43 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t22);
        /* 56aa46 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x56aa4bu, 0, 0);
        /* 56aa4b mov ebx, dword ptr [ebx + 0xc] */
        ebx = rd32((gp(g, ebx) + 0xc));
        /* 56aa4e add esp, 0xc */
        const uint32_t t23 = (uint32_t)(esp + 0xcu);
        esp = t23;
        /* 56aa51 test ebx, ebx */
        const uint32_t t24 = (ebx & ebx);
        /* 56aa53 je 0x56aa63 */
        if (t24 == 0) {
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_56aa63;
        }
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_56aa55;
        L_56aa19: COVX(0x56aa19);
        /* 56aa19 mov ecx, 0xc */
        ecx = 0xcu;
        /* 56aa1e mov edi, eax */
        edi = eax;
        /* 56aa20 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 56aa22 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 56aa25 mov esi, eax */
        esi = eax;
        /* 56aa27 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_56aa2d;
        L_56aa63: COVX(0x56aa63);
        /* 56aa63 fld dword ptr [0x907a48] */
        const double t25 = (double)ldf(g + (uint32_t)(0x907a48u));
        /* 56aa69 mov edx, esi */
        edx = esi;
        /* 56aa6b fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t25);
        /* 56aa6f lea ecx, [esp + 0x10] */
        ecx = (uint32_t)(esp + 0x10u);
        /* 56aa73 fld dword ptr [0x8af004] */
        const double t26 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 56aa79 mov eax, esi */
        eax = esi;
        /* 56aa7b fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t26);
        /* 56aa7f fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t26);
        /* 56aa83 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t26);
        /* 56aa87 fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t26);
        /* 56aa8b fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t26);
        /* 56aa8f fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t26);
        /* 56aa93 fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t26);
        /* 56aa97 fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t26);
        /* 56aa9b fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t26);
        /* 56aa9f fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t25);
        /* 56aaa3 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t25);
        /* 56aaa7 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x56aaacu, 0, 0);
        /* 56aaac mov eax, dword ptr [esp + 0xc] */
        eax = rd32((gp(g, esp) + 0xc));
        /* 56aab0 mov ecx, dword ptr [edi + 0x40] */
        ecx = rd32((gp(g, edi) + 0x40));
        /* 56aab3 call 0x793f90 */
        CALL(sub_793f90, 0x793f90u, 0x56aab8u, 0, 0);
        /* 56aab8 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 56aabd add eax, -0x30 */
        const uint32_t t27 = (uint32_t)(eax + 0xffffffd0u);
        eax = t27;
        /* 56aac0 cmp eax, dword ptr [0x267053c] */
        const uint32_t t28 = eax;
        const uint32_t t29 = rd32(g + (uint32_t)(0x267053cu));
        /* 56aac6 jb 0x56aacd */
        if (t28 < t29) {
        fl_z = (uint32_t)t28 == (uint32_t)t29; fl_s = ((int32_t)(uint32_t)(t28 - t29) < 0);
        goto L_56aacd;
        }
        fl_z = (uint32_t)t28 == (uint32_t)t29; fl_s = ((int32_t)(uint32_t)(t28 - t29) < 0);
        goto L_56aac8;
        L_56aa55: COVX(0x56aa55);
        /* 56aa55 push ebx */
        const uint32_t t30 = ebx;
        esp -= 4; wr32(gp(g, esp), t30);
        /* 56aa56 mov ebx, esi */
        ebx = esi;
        /* 56aa58 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x56aa5du, 0, 0);
        /* 56aa5d mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 56aa60 add esp, 0x4 */
        const uint32_t t31 = (uint32_t)(esp + 0x4u);
        esp = t31;
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_56aa63;
        L_56aacd: COVX(0x56aacd);
        /* 56aacd movsx eax, byte ptr [0x1de4400] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4400u)];
        /* 56aad4 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x56aad9u, 0, 0);
        goto L_56aad9;
        L_56aac8: COVX(0x56aac8);
        /* 56aac8 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_56aacd;
    
out:
    X86C_EPILOGUE
}
void *sub_56a9b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x56A9B0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_56a9b0(s, g, SELF, 1); else body_56a9b0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_580f90(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_580f90: COVX(0x580f90);
        /* 580f90 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 580f94 mov edx, dword ptr [eax + 0x34] */
        edx = rd32((gp(g, eax) + 0x34));
        /* 580f97 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 580f9c mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 580fa2 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 580fa3 lea ebx, [eax + 0x30] */
        ebx = (uint32_t)(eax + 0x30u);
        /* 580fa6 mov dword ptr [ecx + 0x20], 0x1219d98 */
        wr32((gp(g, ecx) + 0x20), 0x1219d98u);
        /* 580fad cmp ebx, dword ptr [0x2670588] */
        const uint32_t t1 = ebx;
        const uint32_t t2 = rd32(g + (uint32_t)(0x2670588u));
        /* 580fb3 ja 0x580fcb */
        if (t1 > t2) {
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_580fcb;
        }
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_580fb5;
        L_580fcb: COVX(0x580fcb);
        /* 580fcb fld dword ptr [edx + 0x1c] */
        const double t3 = (double)ldf((gp(g, edx) + 0x1c));
        /* 580fce sub esp, 0xc */
        const uint32_t t4 = (uint32_t)(esp - 0xcu);
        const uint32_t t5 = esp;
        esp = t4;
        /* 580fd1 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t3);
        /* 580fd5 fld dword ptr [edx + 0x18] */
        const double t6 = (double)ldf((gp(g, edx) + 0x18));
        /* 580fd8 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t6);
        /* 580fdc fld dword ptr [edx + 0x14] */
        const double t7 = (double)ldf((gp(g, edx) + 0x14));
        /* 580fdf fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t7);
        /* 580fe2 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x580fe7u, 0, 0);
        /* 580fe7 call 0x42d340 */
        CALL(sub_42d340, 0x42d340u, 0x580fecu, 0, 0);
        /* 580fec push 0x42d650 */
        const uint32_t t8 = 0x42d650u;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 580ff1 push 0x11cbf3c */
        const uint32_t t9 = 0x11cbf3cu;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 580ff6 call 0x42eb30 */
        CALL(sub_42eb30, 0x42eb30u, 0x580ffbu, 0, 0);
        /* 580ffb mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 581000 add esp, 0x14 */
        const uint32_t t10 = (uint32_t)(esp + 0x14u);
        esp = t10;
        /* 581003 add eax, -0x30 */
        const uint32_t t11 = (uint32_t)(eax + 0xffffffd0u);
        eax = t11;
        /* 581006 pop ebx */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        ebx = t12;
        /* 581007 cmp eax, dword ptr [0x267053c] */
        const uint32_t t13 = eax;
        const uint32_t t14 = rd32(g + (uint32_t)(0x267053cu));
        /* 58100d jb 0x581014 */
        if (t13 < t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_581014;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_58100f;
        L_580fb5: COVX(0x580fb5);
        /* 580fb5 push esi */
        const uint32_t t15 = esi;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 580fb6 push edi */
        const uint32_t t16 = edi;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 580fb7 mov esi, eax */
        esi = eax;
        /* 580fb9 mov ecx, 0xc */
        ecx = 0xcu;
        /* 580fbe mov edi, ebx */
        edi = ebx;
        /* 580fc0 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 580fc2 mov eax, ebx */
        eax = ebx;
        /* 580fc4 pop edi */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        edi = t17;
        /* 580fc5 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 580fca pop esi */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        esi = t18;
        goto L_580fcb;
        L_581014: COVX(0x581014);
        /* 581014 ret  */
        esp += 4;
        goto out;
        L_58100f: COVX(0x58100f);
        /* 58100f mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_581014;
    
out:
    X86C_EPILOGUE
}
void *sub_580f90(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x580F90U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_580f90(s, g, SELF, 1); else body_580f90(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_56b290(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_56b290: COVX(0x56b290);
        /* 56b290 mov ecx, dword ptr [esp + 0x4] */
        ecx = rd32((gp(g, esp) + 0x4));
        /* 56b294 mov eax, dword ptr [ecx + 0x38] */
        eax = rd32((gp(g, ecx) + 0x38));
        /* 56b297 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 56b29a push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 56b29b mov esi, dword ptr [0x2670544] */
        esi = rd32(g + (uint32_t)(0x2670544u));
        /* 56b2a1 mov dword ptr [esi + 0x20], edx */
        wr32((gp(g, esi) + 0x20), edx);
        /* 56b2a4 mov ecx, dword ptr [ecx + 0x40] */
        ecx = rd32((gp(g, ecx) + 0x40));
        /* 56b2a7 test ecx, ecx */
        const uint32_t t1 = (ecx & ecx);
        /* 56b2a9 jne 0x56b2af */
        if (t1 != 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_56b2af;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_56b2ab;
        L_56b2af: COVX(0x56b2af);
        /* 56b2af mov esi, dword ptr [ecx + 0x4] */
        esi = rd32((gp(g, ecx) + 0x4));
        goto L_56b2b2;
        L_56b2ab: COVX(0x56b2ab);
        /* 56b2ab mov esi, dword ptr [eax] */
        esi = rd32(gp(g, eax));
        /* 56b2ad jmp 0x56b2b2 */
        goto L_56b2b2;
        L_56b2b2: COVX(0x56b2b2);
        /* 56b2b2 call 0x42d340 */
        CALL(sub_42d340, 0x42d340u, 0x56b2b7u, 0, 0);
        /* 56b2b7 push 0x42d650 */
        const uint32_t t2 = 0x42d650u;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 56b2bc push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 56b2bd call 0x42eb30 */
        CALL(sub_42eb30, 0x42eb30u, 0x56b2c2u, 0, 0);
        /* 56b2c2 add esp, 0x8 */
        const uint32_t t4 = (uint32_t)(esp + 0x8u);
        esp = t4;
        /* 56b2c5 pop esi */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        esi = t5;
        /* 56b2c6 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_56b290(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x56B290U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_56b290(s, g, SELF, 1); else body_56b290(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_569a10(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_569a10: COVX(0x569a10);
        /* 569a10 mov edx, dword ptr [esp + 0x4] */
        edx = rd32((gp(g, esp) + 0x4));
        /* 569a14 mov eax, dword ptr [edx + 0x30] */
        eax = rd32((gp(g, edx) + 0x30));
        /* 569a17 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 569a18 mov esi, dword ptr [edx + 0x34] */
        esi = rd32((gp(g, edx) + 0x34));
        /* 569a1b push ecx */
        const uint32_t t1 = ecx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 569a1c test eax, eax */
        const uint32_t t2 = (eax & eax);
        /* 569a1e je 0x569a25 */
        if (t2 == 0) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_569a25;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_569a20;
        L_569a25: COVX(0x569a25);
        /* 569a25 fld dword ptr [0x905ba0] */
        const double t3 = (double)ldf(g + (uint32_t)(0x905ba0u));
        { const double n0_ = t3; x[0] = n0_; }
        goto L_569a2b;
        L_569a20: COVX(0x569a20);
        /* 569a20 fld dword ptr [eax + 0xc] */
        const double t4 = (double)ldf((gp(g, eax) + 0xc));
        /* 569a23 jmp 0x569a2b */
        { const double n0_ = t4; x[0] = n0_; }
        goto L_569a2b;
        L_569a2b: COVX(0x569a2b);
        /* 569a2b fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 569a2e call 0x488c80 */
        CALL(sub_488c80, 0x488c80u, 0x569a33u, 0, 0);
        /* 569a33 add esp, 0x4 */
        const uint32_t t5 = (uint32_t)(esp + 0x4u);
        esp = t5;
        /* 569a36 test eax, eax */
        const uint32_t t6 = (eax & eax);
        /* 569a38 jne 0x569a41 */
        if (t6 != 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_569a41;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_569a3a;
        L_569a41: COVX(0x569a41);
        /* 569a41 pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        /* 569a42 ret  */
        esp += 4;
        goto out;
        L_569a3a: COVX(0x569a3a);
        /* 569a3a add dword ptr [esi + 0x10], 0x2000 */
        const uint32_t t8 = (uint32_t)(rd32((gp(g, esi) + 0x10)) + 0x2000u);
        wr32((gp(g, esi) + 0x10), t8);
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_569a41;
    
out:
    X86C_EPILOGUE
}
void *sub_569a10(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x569A10U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_569a10(s, g, SELF, 1); else body_569a10(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_53abb0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_53abb0: COVX(0x53abb0);
        /* 53abb0 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 53abb4 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 53abb5 mov esi, dword ptr [eax + 0x34] */
        esi = rd32((gp(g, eax) + 0x34));
        /* 53abb8 cmp byte ptr [esi], 0x1 */
        const uint32_t t1 = (uint32_t)g[(uint32_t)(esi)];
        const uint32_t t2 = 0x1u;
        /* 53abbb ja 0x53ac11 */
        if ((uint8_t)t1 > (uint8_t)t2) {
        fl_z = (uint8_t)t1 == (uint8_t)t2; fl_s = ((int8_t)(uint8_t)(t1 - t2) < 0);
        goto L_53ac11;
        }
        fl_z = (uint8_t)t1 == (uint8_t)t2; fl_s = ((int8_t)(uint8_t)(t1 - t2) < 0);
        goto L_53abbd;
        L_53ac11: COVX(0x53ac11);
        /* 53ac11 pop esi */
        const uint32_t t3 = rd32(gp(g, esp));
        esp += 4;
        esi = t3;
        /* 53ac12 ret  */
        esp += 4;
        goto out;
        L_53abbd: COVX(0x53abbd);
        /* 53abbd mov eax, dword ptr [0x1af0220] */
        eax = rd32(g + (uint32_t)(0x1af0220u));
        /* 53abc2 test eax, eax */
        const uint32_t t4 = (eax & eax);
        /* 53abc4 je 0x53abde */
        if (t4 == 0) {
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_53abde;
        }
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_53abc6;
        L_53abde: COVX(0x53abde);
        /* 53abde xor eax, eax */
        eax = 0u;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_53abe0;
        L_53abc6: COVX(0x53abc6);
        /* 53abc6 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 53abc8 mov ecx, dword ptr [ecx] */
        ecx = rd32(gp(g, ecx));
        /* 53abca xor eax, eax */
        eax = 0u;
        /* 53abcc test ecx, ecx */
        const uint32_t t5 = (ecx & ecx);
        /* 53abce je 0x53abe0 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_53abe0;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_53abd0;
        L_53abe0: COVX(0x53abe0);
        /* 53abe0 mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 53abe6 or dword ptr [0x25f02d8], 0x2400 */
        const uint32_t t6 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x2400u);
        wr32(g + (uint32_t)(0x25f02d8u), t6);
        /* 53abf0 mov dword ptr [ecx + 0x20], eax */
        wr32((gp(g, ecx) + 0x20), eax);
        /* 53abf3 movzx edx, byte ptr [esi + 0x3] */
        edx = (uint32_t)g[(uint32_t)(esi + 0x3u)];
        /* 53abf7 mov eax, dword ptr [4*edx + 0x1354760] */
        eax = rd32(g + (uint32_t)(4*edx + 0x1354760u));
        /* 53abfe push eax */
        const uint32_t t7 = eax;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 53abff call 0x42b530 */
        CALL(sub_42b530, 0x42b530u, 0x53ac04u, 0, 0);
        /* 53ac04 add esp, 0x4 */
        const uint32_t t8 = (uint32_t)(esp + 0x4u);
        esp = t8;
        /* 53ac07 and dword ptr [0x25f02d8], 0xffffdbff */
        const uint32_t t9 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffffdbffu);
        wr32(g + (uint32_t)(0x25f02d8u), t9);
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_53ac11;
        L_53abd0: COVX(0x53abd0);
        /* 53abd0 push 0x1354780 */
        const uint32_t t10 = 0x1354780u;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 53abd5 push ecx */
        const uint32_t t11 = ecx;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 53abd6 call dword ptr [0x8730d4] */
        const uint32_t t12 = rd32(g + (uint32_t)(0x8730d4u));
        CALLI(t12, 0x53abdcu, 0, 0);
        /* 53abdc jmp 0x53abe0 */
        goto L_53abe0;
    
out:
    X86C_EPILOGUE
}
void *sub_53abb0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x53ABB0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_53abb0(s, g, SELF, 1); else body_53abb0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_53a9b0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_53a9b0: COVX(0x53a9b0);
        /* 53a9b0 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 53a9b1 movsx eax, byte ptr [0x1a0fbd3] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1a0fbd3u)];
        /* 53a9b8 cmp eax, 0x5 */
        const uint32_t t1 = eax;
        const uint32_t t2 = 0x5u;
        /* 53a9bb ja 0x53aa6b */
        if (t1 > t2) {
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_53aa6b;
        }
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_53a9c1;
        L_53aa6b: COVX(0x53aa6b);
        /* 53aa6b mov eax, dword ptr [esp] */
        eax = rd32(gp(g, esp));
        /* 53aa6e pop ecx */
        const uint32_t t3 = rd32(gp(g, esp));
        esp += 4;
        ecx = t3;
        /* 53aa6f ret  */
        esp += 4;
        goto out;
        L_53a9c1: COVX(0x53a9c1);
        /* 53a9c1 jmp dword ptr [4*eax + 0x53aa70] */
        switch (eax) {
        case 0u:
        goto L_53a9c8;
        case 1u:
        goto L_53a9e7;
        case 2u:
        goto L_53aa09;
        case 3u:
        goto L_53aa1c;
        case 4u:
        goto L_53aa2f;
        case 5u:
        goto L_53aa42;
        default: __builtin_unreachable();
        }
        L_53a9c8: COVX(0x53a9c8);
        /* 53a9c8 movsx eax, byte ptr [0x1a0fbd4] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1a0fbd4u)];
        /* 53a9cf movsx ecx, byte ptr [0x1a0fbd5] */
        ecx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1a0fbd5u)];
        /* 53a9d6 lea eax, [eax + 2*eax] */
        eax = (uint32_t)(eax + 2*eax);
        /* 53a9d9 add eax, ecx */
        const uint32_t t4 = (uint32_t)(eax + ecx);
        eax = t4;
        /* 53a9db lea eax, [eax + 4*eax] */
        eax = (uint32_t)(eax + 4*eax);
        /* 53a9de lea eax, [4*eax + 0x1354828] */
        eax = (uint32_t)(4*eax + 0x1354828u);
        /* 53a9e5 pop ecx */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        ecx = t5;
        /* 53a9e6 ret  */
        esp += 4;
        goto out;
        L_53a9e7: COVX(0x53a9e7);
        /* 53a9e7 movsx eax, byte ptr [0x1a0fbd4] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1a0fbd4u)];
        /* 53a9ee movsx edx, byte ptr [0x1a0fbd5] */
        edx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1a0fbd5u)];
        /* 53a9f5 sub eax, 0x4 */
        const uint32_t t6 = (uint32_t)(eax - 0x4u);
        const uint32_t t7 = eax;
        eax = t6;
        /* 53a9f8 lea eax, [eax + 4*eax] */
        eax = (uint32_t)(eax + 4*eax);
        /* 53a9fb add eax, edx */
        const uint32_t t8 = (uint32_t)(eax + edx);
        eax = t8;
        /* 53a9fd lea eax, [eax + 4*eax] */
        eax = (uint32_t)(eax + 4*eax);
        /* 53aa00 lea eax, [4*eax + 0x1354918] */
        eax = (uint32_t)(4*eax + 0x1354918u);
        /* 53aa07 pop ecx */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        ecx = t9;
        /* 53aa08 ret  */
        esp += 4;
        goto out;
        L_53aa09: COVX(0x53aa09);
        /* 53aa09 movsx eax, byte ptr [0x1a0fbd5] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1a0fbd5u)];
        /* 53aa10 lea eax, [eax + 4*eax] */
        eax = (uint32_t)(eax + 4*eax);
        /* 53aa13 lea eax, [4*eax + 0x1354b70] */
        eax = (uint32_t)(4*eax + 0x1354b70u);
        /* 53aa1a pop ecx */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        ecx = t10;
        /* 53aa1b ret  */
        esp += 4;
        goto out;
        L_53aa1c: COVX(0x53aa1c);
        /* 53aa1c movsx eax, byte ptr [0x1a0fbd5] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1a0fbd5u)];
        /* 53aa23 lea eax, [eax + 4*eax] */
        eax = (uint32_t)(eax + 4*eax);
        /* 53aa26 lea eax, [4*eax + 0x1354c60] */
        eax = (uint32_t)(4*eax + 0x1354c60u);
        /* 53aa2d pop ecx */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        ecx = t11;
        /* 53aa2e ret  */
        esp += 4;
        goto out;
        L_53aa2f: COVX(0x53aa2f);
        /* 53aa2f movsx eax, byte ptr [0x1a0fbd5] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1a0fbd5u)];
        /* 53aa36 lea eax, [eax + 4*eax] */
        eax = (uint32_t)(eax + 4*eax);
        /* 53aa39 lea eax, [4*eax + 0x1354cb0] */
        eax = (uint32_t)(4*eax + 0x1354cb0u);
        /* 53aa40 pop ecx */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        ecx = t12;
        /* 53aa41 ret  */
        esp += 4;
        goto out;
        L_53aa42: COVX(0x53aa42);
        /* 53aa42 mov al, byte ptr [0x1a0fbd4] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x1a0fbd4u)]) & 0xFFu) << 0);
        /* 53aa47 cmp al, 0x4 */
        const uint32_t t13 = ((eax >> 0) & 0xFFu);
        const uint32_t t14 = 0x4u;
        /* 53aa49 movsx eax, al */
        eax = (uint32_t)(int32_t)(int8_t)((eax >> 0) & 0xFFu);
        /* 53aa4c jge 0x53aa5e */
        if ((int8_t)(uint8_t)t13 >= (int8_t)(uint8_t)t14) {
        fl_z = (uint8_t)t13 == (uint8_t)t14; fl_s = ((int8_t)(uint8_t)(t13 - t14) < 0);
        goto L_53aa5e;
        }
        fl_z = (uint8_t)t13 == (uint8_t)t14; fl_s = ((int8_t)(uint8_t)(t13 - t14) < 0);
        goto L_53aa4e;
        L_53aa5e: COVX(0x53aa5e);
        /* 53aa5e sub eax, 0x4 */
        const uint32_t t15 = (uint32_t)(eax - 0x4u);
        const uint32_t t16 = eax;
        eax = t15;
        /* 53aa61 imul eax, eax, 0x64 */
        const uint32_t t17 = (uint32_t)(eax * 0x64u);
        eax = t17;
        /* 53aa64 add eax, 0x1354918 */
        const uint32_t t18 = (uint32_t)(eax + 0x1354918u);
        eax = t18;
        /* 53aa69 pop ecx */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        ecx = t19;
        /* 53aa6a ret  */
        esp += 4;
        goto out;
        L_53aa4e: COVX(0x53aa4e);
        /* 53aa4e mov ecx, eax */
        ecx = eax;
        /* 53aa50 shl ecx, 0x4 */
        const uint32_t t20 = (uint32_t)(ecx << 4);
        ecx = t20;
        /* 53aa53 sub ecx, eax */
        const uint32_t t21 = (uint32_t)(ecx - eax);
        const uint32_t t22 = ecx;
        ecx = t21;
        /* 53aa55 lea eax, [4*ecx + 0x1354828] */
        eax = (uint32_t)(4*ecx + 0x1354828u);
        /* 53aa5c pop ecx */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        ecx = t23;
        /* 53aa5d ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_53a9b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x53A9B0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_53a9b0(s, g, SELF, 1); else body_53a9b0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_53faf0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_53faf0: COVX(0x53faf0);
        /* 53faf0 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 53faf1 push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 53faf2 mov esi, dword ptr [edi + 0x34] */
        esi = rd32((gp(g, edi) + 0x34));
        /* 53faf5 test byte ptr [esi + 0xa0], 0x10 */
        const uint32_t t2 = ((uint32_t)g[(uint32_t)(esi + 0xa0u)] & 0x10u);
        /* 53fafc je 0x53fc0d */
        if (t2 == 0) {
        fl_z = t2 == 0; fl_s = ((int8_t)t2 < 0);
        goto L_53fc0d;
        }
        fl_z = t2 == 0; fl_s = ((int8_t)t2 < 0);
        goto L_53fb02;
        L_53fc0d: COVX(0x53fc0d);
        /* 53fc0d pop esi */
        const uint32_t t3 = rd32(gp(g, esp));
        esp += 4;
        esi = t3;
        /* 53fc0e pop ecx */
        const uint32_t t4 = rd32(gp(g, esp));
        esp += 4;
        ecx = t4;
        /* 53fc0f ret  */
        esp += 4;
        goto out;
        L_53fb02: COVX(0x53fb02);
        /* 53fb02 mov eax, edi */
        eax = edi;
        /* 53fb04 call 0x53f1a0 */
        CALL(sub_53f1a0, 0x53f1a0u, 0x53fb09u, 0, 0);
        /* 53fb09 mov eax, dword ptr [0x1a5af18] */
        eax = rd32(g + (uint32_t)(0x1a5af18u));
        /* 53fb0e mov ecx, dword ptr [eax + 0x40] */
        ecx = rd32((gp(g, eax) + 0x40));
        /* 53fb11 cmp dword ptr [ecx], 0x6 */
        const uint32_t t5 = rd32(gp(g, ecx));
        const uint32_t t6 = 0x6u;
        /* 53fb14 jge 0x53fb1f */
        if ((int32_t)t5 >= (int32_t)t6) {
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_53fb1f;
        }
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_53fb16;
        L_53fb1f: COVX(0x53fb1f);
        /* 53fb1f mov eax, dword ptr [edi + 0x34] */
        eax = rd32((gp(g, edi) + 0x34));
        /* 53fb22 test dword ptr [eax + 0xa0], 0x10000 */
        const uint32_t t7 = (rd32((gp(g, eax) + 0xa0)) & 0x10000u);
        /* 53fb2c jne 0x53fb96 */
        if (t7 != 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_53fb96;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_53fb2e;
        L_53fb16: COVX(0x53fb16);
        /* 53fb16 push edi */
        const uint32_t t8 = edi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 53fb17 call 0x53ef70 */
        CALL(sub_53ef70, 0x53ef70u, 0x53fb1cu, 0, 0);
        /* 53fb1c add esp, 0x4 */
        const uint32_t t9 = (uint32_t)(esp + 0x4u);
        esp = t9;
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_53fb1f;
        L_53fb96: COVX(0x53fb96);
        /* 53fb96 mov edx, dword ptr [esi + 0x438] */
        edx = rd32((gp(g, esi) + 0x438));
        /* 53fb9c cmp dword ptr [esi + 4*edx + 0x43c], 0x0 */
        const uint32_t t10 = rd32(g + (uint32_t)(esi + 4*edx + 0x43cu));
        const uint32_t t11 = 0x0u;
        /* 53fba4 lea eax, [esi + 4*edx + 0x43c] */
        eax = (uint32_t)(esi + 4*edx + 0x43cu);
        /* 53fbab je 0x53fbb7 */
        if (t10 == t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_53fbb7;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_53fbad;
        L_53fb2e: COVX(0x53fb2e);
        /* 53fb2e mov edx, dword ptr [eax + 0x438] */
        edx = rd32((gp(g, eax) + 0x438));
        /* 53fb34 cmp dword ptr [eax + 4*edx + 0x43c], 0x5392a0 */
        const uint32_t t12 = rd32(g + (uint32_t)(eax + 4*edx + 0x43cu));
        const uint32_t t13 = 0x5392a0u;
        /* 53fb3f je 0x53fb96 */
        if (t12 == t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_53fb96;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_53fb41;
        L_53fbb7: COVX(0x53fbb7);
        /* 53fbb7 mov eax, 0x1 */
        eax = 0x1u;
        goto L_53fbbc;
        L_53fbad: COVX(0x53fbad);
        /* 53fbad mov eax, dword ptr [eax] */
        eax = rd32(gp(g, eax));
        /* 53fbaf push edi */
        const uint32_t t14 = edi;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 53fbb0 call eax */
        const uint32_t t15 = eax;
        CALLI(t15, 0x53fbb2u, 0, 0);
        /* 53fbb2 add esp, 0x4 */
        const uint32_t t16 = (uint32_t)(esp + 0x4u);
        esp = t16;
        /* 53fbb5 jmp 0x53fbbc */
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_53fbbc;
        L_53fb41: COVX(0x53fb41);
        /* 53fb41 mov eax, dword ptr [esi + 0x30] */
        eax = rd32((gp(g, esi) + 0x30));
        /* 53fb44 xor edx, edx */
        edx = 0u;
        /* 53fb46 mov ecx, 0xc8 */
        ecx = 0xc8u;
        /* 53fb4b div ecx */
        const uint32_t t17 = ecx;
        const uint64_t t18 = ((uint64_t)edx << 32) | eax;
        if (t17 == 0 || t18 / t17 > 0xFFFFFFFFull) { X86C_DIVERR(0x53fb4du); }
        eax = (uint32_t)(t18 / t17); edx = (uint32_t)(t18 % t17);
        /* 53fb4d test edx, edx */
        const uint32_t t19 = (edx & edx);
        /* 53fb4f jne 0x53fb96 */
        if (t19 != 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_53fb96;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_53fb51;
        L_53fbbc: COVX(0x53fbbc);
        /* 53fbbc mov ecx, dword ptr [esi + 0x438] */
        ecx = rd32((gp(g, esi) + 0x438));
        /* 53fbc2 cmp dword ptr [esi + 4*ecx + 0x47c], 0x0 */
        const uint32_t t20 = rd32(g + (uint32_t)(esi + 4*ecx + 0x47cu));
        const uint32_t t21 = 0x0u;
        /* 53fbca jle 0x53fbec */
        if ((int32_t)t20 <= (int32_t)t21) {
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_53fbec;
        }
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_53fbcc;
        L_53fb51: COVX(0x53fb51);
        /* 53fb51 call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x53fb56u, 0, 0);
        /* 53fb56 mov dword ptr [esp + 0x4], eax */
        wr32((gp(g, esp) + 0x4), eax);
        /* 53fb5a fild dword ptr [esp + 0x4] */
        const double t22 = (double)(int32_t)rd32((gp(g, esp) + 0x4));
        /* 53fb5e fmul qword ptr [0x904e90] */
        const double t23 = R(t22 * ldd(g + (uint32_t)(0x904e90u)));
        /* 53fb64 fcomp qword ptr [0x9050c8] */
        const unsigned t24 = cmpcc(t23, ldd(g + (uint32_t)(0x9050c8u)));
        /* 53fb6a fnstsw ax */
        ax_sw = X86C_FNSTSW(t24, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 53fb6c test ah, 0x5 */
        /* 53fb6f jp 0x53fb96 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_53fb96;
        }
        goto L_53fb71;
        L_53fbec: COVX(0x53fbec);
        /* 53fbec cmp eax, 0x1 */
        const uint32_t t25 = eax;
        const uint32_t t26 = 0x1u;
        /* 53fbef jne 0x53fc0d */
        if (t25 != t26) {
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_53fc0d;
        }
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_53fbf1;
        L_53fbcc: COVX(0x53fbcc);
        /* 53fbcc mov edx, ecx */
        edx = ecx;
        /* 53fbce dec dword ptr [esi + 4*edx + 0x47c] */
        const uint32_t t27 = (uint32_t)(rd32(g + (uint32_t)(esi + 4*edx + 0x47cu)) - 1u);
        wr32(g + (uint32_t)(esi + 4*edx + 0x47cu), t27);
        /* 53fbd5 lea ecx, [esi + 4*edx + 0x47c] */
        ecx = (uint32_t)(esi + 4*edx + 0x47cu);
        /* 53fbdc mov ecx, dword ptr [esi + 0x438] */
        ecx = rd32((gp(g, esi) + 0x438));
        /* 53fbe2 cmp dword ptr [esi + 4*ecx + 0x47c], 0x0 */
        const uint32_t t28 = rd32(g + (uint32_t)(esi + 4*ecx + 0x47cu));
        const uint32_t t29 = 0x0u;
        /* 53fbea je 0x53fbf1 */
        if (t28 == t29) {
        fl_z = (uint32_t)t28 == (uint32_t)t29; fl_s = ((int32_t)(uint32_t)(t28 - t29) < 0);
        goto L_53fbf1;
        }
        fl_z = (uint32_t)t28 == (uint32_t)t29; fl_s = ((int32_t)(uint32_t)(t28 - t29) < 0);
        goto L_53fbec;
        L_53fb71: COVX(0x53fb71);
        /* 53fb71 call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x53fb76u, 0, 0);
        /* 53fb76 mov dword ptr [esp + 0x4], eax */
        wr32((gp(g, esp) + 0x4), eax);
        /* 53fb7a fild dword ptr [esp + 0x4] */
        const double t30 = (double)(int32_t)rd32((gp(g, esp) + 0x4));
        /* 53fb7e fmul qword ptr [0x904e90] */
        const double t31 = R(t30 * ldd(g + (uint32_t)(0x904e90u)));
        /* 53fb84 fmul qword ptr [0x905230] */
        const double t32 = R(t31 * ldd(g + (uint32_t)(0x905230u)));
        /* 53fb8a fadd qword ptr [0x905030] */
        const double t33 = R(t32 + ldd(g + (uint32_t)(0x905030u)));
        /* 53fb90 fstp dword ptr [esi + 0x7b0] */
        stf((gp(g, esi) + 0x7b0), (float)t33);
        goto L_53fb96;
        L_53fbf1: COVX(0x53fbf1);
        /* 53fbf1 mov eax, edi */
        eax = edi;
        /* 53fbf3 call 0x53d9b0 */
        CALL(sub_53d9b0, 0x53d9b0u, 0x53fbf8u, 0, 0);
        /* 53fbf8 test eax, eax */
        const uint32_t t34 = (eax & eax);
        /* 53fbfa jne 0x53fc0d */
        if (t34 != 0) {
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_53fc0d;
        }
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_53fbfc;
        L_53fbfc: COVX(0x53fbfc);
        /* 53fbfc push -0x1 */
        const uint32_t t35 = 0xffffffffu;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 53fbfe push 0x538ee0 */
        const uint32_t t36 = 0x538ee0u;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 53fc03 mov eax, edi */
        eax = edi;
        /* 53fc05 call 0x53d890 */
        CALL(sub_53d890, 0x53d890u, 0x53fc0au, 0, 0);
        /* 53fc0a add esp, 0x8 */
        const uint32_t t37 = (uint32_t)(esp + 0x8u);
        esp = t37;
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_53fc0d;
    
out:
    X86C_EPILOGUE
}
void *sub_53faf0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x53FAF0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_53faf0(s, g, SELF, 1); else body_53faf0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_55ea00(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_55ea00: COVX(0x55ea00);
        /* 55ea00 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 55ea01 xor esi, esi */
        esi = 0u;
        /* 55ea03 test ecx, ecx */
        const uint32_t t1 = (ecx & ecx);
        /* 55ea05 je 0x55ead1 */
        if (t1 == 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_55ead1;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_55ea0b;
        L_55ead1: COVX(0x55ead1);
        /* 55ead1 pop esi */
        const uint32_t t2 = rd32(gp(g, esp));
        esp += 4;
        esi = t2;
        /* 55ead2 ret  */
        esp += 4;
        goto out;
        L_55ea0b: COVX(0x55ea0b);
        /* 55ea0b mov eax, dword ptr [ecx + 0x4] */
        eax = rd32((gp(g, ecx) + 0x4));
        /* 55ea0e test eax, eax */
        const uint32_t t3 = (eax & eax);
        /* 55ea10 je 0x55ead1 */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_55ead1;
        }
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_55ea16;
        L_55ea16: COVX(0x55ea16);
        /* 55ea16 lea edx, [ecx + 0x18] */
        edx = (uint32_t)(ecx + 0x18u);
        /* 55ea19 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 55ea1a lea ebx, [ebx] */
        ebx = (uint32_t)(ebx);
        goto L_55ea20;
        L_55ea20: COVX(0x55ea20);
        /* 55ea20 mov cl, byte ptr [eax] */
        ecx = (ecx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(eax)]) & 0xFFu) << 0);
        /* 55ea22 cmp cl, 0x1 */
        const uint32_t t5 = ((ecx >> 0) & 0xFFu);
        const uint32_t t6 = 0x1u;
        /* 55ea25 jae 0x55ea2c */
        if ((uint8_t)t5 >= (uint8_t)t6) {
        fl_z = (uint8_t)t5 == (uint8_t)t6; fl_s = ((int8_t)(uint8_t)(t5 - t6) < 0);
        goto L_55ea2c;
        }
        fl_z = (uint8_t)t5 == (uint8_t)t6; fl_s = ((int8_t)(uint8_t)(t5 - t6) < 0);
        goto L_55ea27;
        L_55ea2c: COVX(0x55ea2c);
        /* 55ea2c cmp cl, 0x8 */
        const uint32_t t7 = ((ecx >> 0) & 0xFFu);
        const uint32_t t8 = 0x8u;
        /* 55ea2f jae 0x55ea36 */
        if ((uint8_t)t7 >= (uint8_t)t8) {
        fl_z = (uint8_t)t7 == (uint8_t)t8; fl_s = ((int8_t)(uint8_t)(t7 - t8) < 0);
        goto L_55ea36;
        }
        fl_z = (uint8_t)t7 == (uint8_t)t8; fl_s = ((int8_t)(uint8_t)(t7 - t8) < 0);
        goto L_55ea31;
        L_55ea27: COVX(0x55ea27);
        /* 55ea27 add eax, 0x2 */
        const uint32_t t9 = (uint32_t)(eax + 0x2u);
        eax = t9;
        /* 55ea2a jmp 0x55ea20 */
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_55ea20;
        L_55ea36: COVX(0x55ea36);
        /* 55ea36 cmp cl, 0x10 */
        const uint32_t t10 = ((ecx >> 0) & 0xFFu);
        const uint32_t t11 = 0x10u;
        /* 55ea39 jae 0x55ea79 */
        if ((uint8_t)t10 >= (uint8_t)t11) {
        fl_z = (uint8_t)t10 == (uint8_t)t11; fl_s = ((int8_t)(uint8_t)(t10 - t11) < 0);
        goto L_55ea79;
        }
        fl_z = (uint8_t)t10 == (uint8_t)t11; fl_s = ((int8_t)(uint8_t)(t10 - t11) < 0);
        goto L_55ea3b;
        L_55ea31: COVX(0x55ea31);
        /* 55ea31 add eax, 0x2 */
        const uint32_t t12 = (uint32_t)(eax + 0x2u);
        eax = t12;
        /* 55ea34 jmp 0x55ea20 */
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_55ea20;
        L_55ea79: COVX(0x55ea79);
        /* 55ea79 cmp cl, 0x20 */
        const uint32_t t13 = ((ecx >> 0) & 0xFFu);
        const uint32_t t14 = 0x20u;
        /* 55ea7c jae 0x55eaa5 */
        if ((uint8_t)t13 >= (uint8_t)t14) {
        fl_z = (uint8_t)t13 == (uint8_t)t14; fl_s = ((int8_t)(uint8_t)(t13 - t14) < 0);
        goto L_55eaa5;
        }
        fl_z = (uint8_t)t13 == (uint8_t)t14; fl_s = ((int8_t)(uint8_t)(t13 - t14) < 0);
        goto L_55ea7e;
        L_55ea3b: COVX(0x55ea3b);
        /* 55ea3b cmp cl, 0x8 */
        const uint32_t t15 = ((ecx >> 0) & 0xFFu);
        const uint32_t t16 = 0x8u;
        /* 55ea3e jne 0x55ea93 */
        if ((uint8_t)t15 != (uint8_t)t16) {
        fl_z = (uint8_t)t15 == (uint8_t)t16; fl_s = ((int8_t)(uint8_t)(t15 - t16) < 0);
        goto L_55ea93;
        }
        fl_z = (uint8_t)t15 == (uint8_t)t16; fl_s = ((int8_t)(uint8_t)(t15 - t16) < 0);
        goto L_55ea40;
        L_55eaa5: COVX(0x55eaa5);
        /* 55eaa5 cmp cl, 0x38 */
        const uint32_t t17 = ((ecx >> 0) & 0xFFu);
        const uint32_t t18 = 0x38u;
        /* 55eaa8 jb 0x55ea20 */
        if ((uint8_t)t17 < (uint8_t)t18) {
        fl_z = (uint8_t)t17 == (uint8_t)t18; fl_s = ((int8_t)(uint8_t)(t17 - t18) < 0);
        goto L_55ea20;
        }
        fl_z = (uint8_t)t17 == (uint8_t)t18; fl_s = ((int8_t)(uint8_t)(t17 - t18) < 0);
        goto L_55eaae;
        L_55ea7e: COVX(0x55ea7e);
        /* 55ea7e movzx ecx, cl */
        ecx = ((ecx >> 0) & 0xFFu);
        /* 55ea81 add ecx, -0x11 */
        const uint32_t t19 = (uint32_t)(ecx + 0xffffffefu);
        ecx = t19;
        /* 55ea84 add eax, 0x4 */
        const uint32_t t20 = (uint32_t)(eax + 0x4u);
        eax = t20;
        /* 55ea87 cmp ecx, 0x6 */
        const uint32_t t21 = ecx;
        const uint32_t t22 = 0x6u;
        /* 55ea8a ja 0x55ea20 */
        if (t21 > t22) {
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_55ea20;
        }
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_55ea8c;
        L_55ea93: COVX(0x55ea93);
        /* 55ea93 add eax, 0x4 */
        const uint32_t t23 = (uint32_t)(eax + 0x4u);
        eax = t23;
        /* 55ea96 jmp 0x55ea20 */
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_55ea20;
        L_55ea40: COVX(0x55ea40);
        /* 55ea40 movzx ecx, word ptr [eax + 0x2] */
        ecx = rd16z((gp(g, eax) + 0x2));
        /* 55ea44 add eax, 0x2 */
        const uint32_t t24 = (uint32_t)(eax + 0x2u);
        eax = t24;
        /* 55ea47 cmp esi, 0x4 */
        const uint32_t t25 = esi;
        const uint32_t t26 = 0x4u;
        /* 55ea4a jge 0x55ea61 */
        if ((int32_t)t25 >= (int32_t)t26) {
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_55ea61;
        }
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_55ea4c;
        L_55eaae: COVX(0x55eaae);
        /* 55eaae cmp cl, 0x40 */
        const uint32_t t27 = ((ecx >> 0) & 0xFFu);
        const uint32_t t28 = 0x40u;
        /* 55eab1 jb 0x55ea20 */
        if ((uint8_t)t27 < (uint8_t)t28) {
        fl_z = (uint8_t)t27 == (uint8_t)t28; fl_s = ((int8_t)(uint8_t)(t27 - t28) < 0);
        goto L_55ea20;
        }
        fl_z = (uint8_t)t27 == (uint8_t)t28; fl_s = ((int8_t)(uint8_t)(t27 - t28) < 0);
        goto L_55eab7;
        L_55ea8c: COVX(0x55ea8c);
        /* 55ea8c jmp dword ptr [4*ecx + 0x55ead4] */
        switch (ecx) {
        case 0u:
        goto L_55ea93;
        case 1u:
        goto L_55ea93;
        case 2u:
        goto L_55ea98;
        case 3u:
        goto L_55ea93;
        case 4u:
        goto L_55ea98;
        case 5u:
        goto L_55ea98;
        case 6u:
        goto L_55ea9d;
        default: __builtin_unreachable();
        }
        L_55ea61: COVX(0x55ea61);
        /* 55ea61 mov ebx, edi */
        ebx = edi;
        /* 55ea63 and ecx, 0xffffc000 */
        const uint32_t t29 = (uint32_t)(ecx & 0xffffc000u);
        ecx = t29;
        /* 55ea69 and ebx, 0x1fff */
        const uint32_t t30 = (uint32_t)(ebx & 0x1fffu);
        ebx = t30;
        /* 55ea6f or ecx, ebx */
        const uint32_t t31 = (uint32_t)(ecx | ebx);
        ecx = t31;
        /* 55ea71 mov word ptr [eax], cx */
        wr16(gp(g, eax), (ecx & 0xFFFFu));
        /* 55ea74 add eax, 0x2 */
        const uint32_t t32 = (uint32_t)(eax + 0x2u);
        eax = t32;
        /* 55ea77 jmp 0x55ea20 */
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_55ea20;
        L_55ea4c: COVX(0x55ea4c);
        /* 55ea4c cmp word ptr [edx], 0x0 */
        const uint32_t t33 = rd16z(gp(g, edx));
        const uint32_t t34 = 0x0u;
        /* 55ea50 jge 0x55ea61 */
        if ((int16_t)(uint16_t)t33 >= (int16_t)(uint16_t)t34) {
        fl_z = (uint16_t)t33 == (uint16_t)t34; fl_s = ((int16_t)(uint16_t)(t33 - t34) < 0);
        goto L_55ea61;
        }
        fl_z = (uint16_t)t33 == (uint16_t)t34; fl_s = ((int16_t)(uint16_t)(t33 - t34) < 0);
        goto L_55ea52;
        L_55eab7: COVX(0x55eab7);
        /* 55eab7 cmp cl, -0x1 */
        const uint32_t t35 = ((ecx >> 0) & 0xFFu);
        const uint32_t t36 = 0xffffffffu;
        /* 55eaba jae 0x55ead0 */
        if ((uint8_t)t35 >= (uint8_t)t36) {
        fl_z = (uint8_t)t35 == (uint8_t)t36; fl_s = ((int8_t)(uint8_t)(t35 - t36) < 0);
        goto L_55ead0;
        }
        fl_z = (uint8_t)t35 == (uint8_t)t36; fl_s = ((int8_t)(uint8_t)(t35 - t36) < 0);
        goto L_55eabc;
        L_55ea98: COVX(0x55ea98);
        /* 55ea98 add eax, 0x8 */
        const uint32_t t37 = (uint32_t)(eax + 0x8u);
        eax = t37;
        /* 55ea9b jmp 0x55ea20 */
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_55ea20;
        L_55ea9d: COVX(0x55ea9d);
        /* 55ea9d add eax, 0xc */
        const uint32_t t38 = (uint32_t)(eax + 0xcu);
        eax = t38;
        /* 55eaa0 jmp 0x55ea20 */
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_55ea20;
        L_55ea52: COVX(0x55ea52);
        /* 55ea52 mov ebx, ecx */
        ebx = ecx;
        /* 55ea54 and ebx, 0x1fff */
        const uint32_t t39 = (uint32_t)(ebx & 0x1fffu);
        ebx = t39;
        /* 55ea5a mov word ptr [edx], bx */
        wr16(gp(g, edx), (ebx & 0xFFFFu));
        /* 55ea5d inc esi */
        const uint32_t t40 = (uint32_t)(esi + 1u);
        esi = t40;
        /* 55ea5e add edx, 0x2 */
        const uint32_t t41 = (uint32_t)(edx + 0x2u);
        edx = t41;
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_55ea61;
        L_55ead0: COVX(0x55ead0);
        /* 55ead0 pop ebx */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        ebx = t42;
        goto L_55ead1;
        L_55eabc: COVX(0x55eabc);
        /* 55eabc mov cx, word ptr [eax + 0x2] */
        ecx = (ecx & 0xFFFF0000u) | ((rd16z((gp(g, eax) + 0x2))) & 0xFFFFu);
        /* 55eac0 add eax, 0x2 */
        const uint32_t t43 = (uint32_t)(eax + 0x2u);
        eax = t43;
        /* 55eac3 inc cx */
        const uint32_t t44 = (uint32_t)((ecx & 0xFFFFu) + 1u);
        ecx = (ecx & 0xFFFF0000u) | ((t44) & 0xFFFFu);
        /* 55eac5 movzx ecx, cx */
        ecx = (ecx & 0xFFFFu);
        /* 55eac8 lea eax, [eax + 2*ecx] */
        eax = (uint32_t)(eax + 2*ecx);
        /* 55eacb jmp 0x55ea20 */
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_55ea20;
    
out:
    X86C_EPILOGUE
}
void *sub_55ea00(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x55EA00U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_55ea00(s, g, SELF, 1); else body_55ea00(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_5e0430(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_5e0430: COVX(0x5e0430);
        /* 5e0430 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 5e0431 mov ebp, esp */
        ebp = esp;
        /* 5e0433 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 5e0436 sub esp, 0x24 */
        const uint32_t t2 = (uint32_t)(esp - 0x24u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 5e0439 fnstcw word ptr [esp + 0x4] */
        wr16((gp(g, esp) + 0x4), X86C_FNSTCW());
        /* 5e043d movzx eax, word ptr [esp + 0x4] */
        eax = rd16z((gp(g, esp) + 0x4));
        /* 5e0442 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 5e0443 mov ebx, dword ptr [ebp + 0x8] */
        ebx = rd32((gp(g, ebp) + 0x8));
        /* 5e0446 or eax, 0xc00 */
        const uint32_t t5 = (uint32_t)(eax | 0xc00u);
        eax = t5;
        /* 5e044b push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 5e044c mov esi, dword ptr [ebx + 0x34] */
        esi = rd32((gp(g, ebx) + 0x34));
        /* 5e044f mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 5e0453 mov ecx, 0x1e */
        ecx = 0x1eu;
        /* 5e0458 fld dword ptr [esi + 0x24] */
        const double t7 = (double)ldf((gp(g, esi) + 0x24));
        /* 5e045b push edi */
        const uint32_t t8 = edi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 5e045c fadd qword ptr [0x905030] */
        X86C_RCSYNC();
        const double t9 = R(t7 + ldd(g + (uint32_t)(0x905030u)));
        /* 5e0462 fldcw word ptr [esp + 0x20] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x20)));
        /* 5e0466 fistp dword ptr [esp + 0x20] */
        wr32((gp(g, esp) + 0x20), X86C_FIST32(t9));
        /* 5e046a mov al, byte ptr [esp + 0x20] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0x20u)]) & 0xFFu) << 0);
        /* 5e046e movzx eax, al */
        eax = ((eax >> 0) & 0xFFu);
        /* 5e0471 cdq  */
        edx = (uint32_t)((int32_t)eax >> 31);
        /* 5e0472 fldcw word ptr [esp + 0x10] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x10)));
        /* 5e0476 idiv ecx */
        const uint32_t t10 = ecx;
        const uint64_t t11 = ((uint64_t)edx << 32) | eax;
        if ((int32_t)t10 == 0 || ((int32_t)t10 == -1 && t11 == 0x8000000000000000ull) || (int64_t)t11 / (int32_t)t10 != (int32_t)((int64_t)t11 / (int32_t)t10)) { X86C_DIVERR(0x5e0478u); }
        eax = (uint32_t)(int32_t)((int64_t)t11 / (int32_t)t10); edx = (uint32_t)(int32_t)((int64_t)t11 % (int32_t)t10);
        /* 5e0478 lea edi, [edx + 4*edx] */
        edi = (uint32_t)(edx + 4*edx);
        /* 5e047b shl edi, 0x4 */
        const uint32_t t12 = (uint32_t)(edi << 4);
        edi = t12;
        /* 5e047e add edi, 0x10d9810 */
        const uint32_t t13 = (uint32_t)(edi + 0x10d9810u);
        edi = t13;
        /* 5e0484 cmp dword ptr [0x1aedcec], 0x0 */
        const uint32_t t14 = rd32(g + (uint32_t)(0x1aedcecu));
        const uint32_t t15 = 0x0u;
        /* 5e048b je 0x5e04a9 */
        if (t14 == t15) {
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_5e04a9;
        }
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_5e048d;
        L_5e04a9: COVX(0x5e04a9);
        /* 5e04a9 test byte ptr [esi + 0x1], -0x80 */
        const uint32_t t16 = ((uint32_t)g[(uint32_t)(esi + 0x1u)] & 0xffffff80u);
        /* 5e04ad jne 0x5e0772 */
        if (t16 != 0) {
        fl_z = t16 == 0; fl_s = ((int8_t)t16 < 0);
        goto L_5e0772;
        }
        fl_z = t16 == 0; fl_s = ((int8_t)t16 < 0);
        goto L_5e04b3;
        L_5e048d: COVX(0x5e048d);
        /* 5e048d mov al, byte ptr [esi + 0x3] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esi + 0x3u)]) & 0xFFu) << 0);
        /* 5e0490 cmp al, 0xa */
        const uint32_t t17 = ((eax >> 0) & 0xFFu);
        const uint32_t t18 = 0xau;
        /* 5e0492 jb 0x5e0772 */
        if ((uint8_t)t17 < (uint8_t)t18) {
        fl_z = (uint8_t)t17 == (uint8_t)t18; fl_s = ((int8_t)(uint8_t)(t17 - t18) < 0);
        goto L_5e0772;
        }
        fl_z = (uint8_t)t17 == (uint8_t)t18; fl_s = ((int8_t)(uint8_t)(t17 - t18) < 0);
        goto L_5e0498;
        L_5e0772: COVX(0x5e0772);
        /* 5e0772 pop edi */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        edi = t19;
        /* 5e0773 pop esi */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        esi = t20;
        /* 5e0774 pop ebx */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        ebx = t21;
        /* 5e0775 mov esp, ebp */
        esp = ebp;
        /* 5e0777 pop ebp */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        ebp = t22;
        /* 5e0778 ret  */
        X86C_RCSYNC();
        esp += 4;
        goto out;
        L_5e04b3: COVX(0x5e04b3);
        /* 5e04b3 test edi, edi */
        const uint32_t t23 = (edi & edi);
        /* 5e04b5 je 0x5e0772 */
        if (t23 == 0) {
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_5e0772;
        }
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_5e04bb;
        L_5e0498: COVX(0x5e0498);
        /* 5e0498 cmp al, 0x14 */
        const uint32_t t24 = ((eax >> 0) & 0xFFu);
        const uint32_t t25 = 0x14u;
        /* 5e049a jae 0x5e04a9 */
        if ((uint8_t)t24 >= (uint8_t)t25) {
        fl_z = (uint8_t)t24 == (uint8_t)t25; fl_s = ((int8_t)(uint8_t)(t24 - t25) < 0);
        goto L_5e04a9;
        }
        fl_z = (uint8_t)t24 == (uint8_t)t25; fl_s = ((int8_t)(uint8_t)(t24 - t25) < 0);
        goto L_5e049c;
        L_5e04bb: COVX(0x5e04bb);
        /* 5e04bb mov edx, dword ptr [edi + 0xc] */
        edx = rd32((gp(g, edi) + 0xc));
        /* 5e04be mov eax, dword ptr [edx + 0x4] */
        eax = rd32((gp(g, edx) + 0x4));
        /* 5e04c1 fld dword ptr [eax + 0x20] */
        const double t26 = (double)ldf((gp(g, eax) + 0x20));
        /* 5e04c4 lea edx, [esp + 0x10] */
        edx = (uint32_t)(esp + 0x10u);
        /* 5e04c8 fstp dword ptr [esp + 0x14] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x14), (float)t26);
        /* 5e04cc lea ecx, [esi + 0x14] */
        ecx = (uint32_t)(esi + 0x14u);
        /* 5e04cf fld dword ptr [esp + 0x14] */
        const double t27 = (double)ldf((gp(g, esp) + 0x14));
        /* 5e04d3 push edx */
        const uint32_t t28 = edx;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 5e04d4 fadd qword ptr [0x905090] */
        const double t29 = R(t27 + ldd(g + (uint32_t)(0x905090u)));
        /* 5e04da push ecx */
        const uint32_t t30 = ecx;
        esp -= 4; wr32(gp(g, esp), t30);
        /* 5e04db fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t29);
        /* 5e04df fld dword ptr [esp + 0x28] */
        const double t31 = (double)ldf((gp(g, esp) + 0x28));
        /* 5e04e3 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t31);
        /* 5e04e6 call 0x6bc520 */
        CALL(sub_6bc520, 0x6bc520u, 0x5e04ebu, 0, 0);
        /* 5e04eb add esp, 0x8 */
        const uint32_t t32 = (uint32_t)(esp + 0x8u);
        esp = t32;
        /* 5e04ee test eax, eax */
        const uint32_t t33 = (eax & eax);
        /* 5e04f0 je 0x5e075f */
        if (t33 == 0) {
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_5e075f;
        }
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_5e04f6;
        L_5e049c: COVX(0x5e049c);
        /* 5e049c test byte ptr [0x174b03c], 0x1 */
        const uint32_t t34 = ((uint32_t)g[(uint32_t)(0x174b03cu)] & 0x1u);
        /* 5e04a3 jne 0x5e0772 */
        if (t34 != 0) {
        fl_z = t34 == 0; fl_s = ((int8_t)t34 < 0);
        goto L_5e0772;
        }
        fl_z = t34 == 0; fl_s = ((int8_t)t34 < 0);
        goto L_5e04a9;
        L_5e075f: COVX(0x5e075f);
        /* 5e075f mov ecx, dword ptr [0x1dd92a0] */
        ecx = rd32(g + (uint32_t)(0x1dd92a0u));
        /* 5e0765 mov ebx, dword ptr [ebx + 0x38] */
        ebx = rd32((gp(g, ebx) + 0x38));
        /* 5e0768 mov eax, 0x1 */
        eax = 0x1u;
        /* 5e076d shl eax, cl */
        const uint32_t t35 = (uint32_t)(eax << (ecx & 31u));
        eax = t35;
        /* 5e076f or dword ptr [ebx + 0x70], eax */
        const uint32_t t36 = (uint32_t)(rd32((gp(g, ebx) + 0x70)) | eax);
        wr32((gp(g, ebx) + 0x70), t36);
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_5e0772;
        L_5e04f6: COVX(0x5e04f6);
        /* 5e04f6 fld dword ptr [0x12d3864] */
        const double t37 = (double)ldf(g + (uint32_t)(0x12d3864u));
        /* 5e04fc fld dword ptr [esp + 0x10] */
        const double t38 = (double)ldf((gp(g, esp) + 0x10));
        /* 5e0500 fcom st(1) */
        const unsigned t39 = cmpcc(t38, t37);
        /* 5e0502 fnstsw ax */
        ax_sw = X86C_FNSTSW(t39, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e0504 fstp st(1) */
        /* 5e0506 test ah, 0x41 */
        /* 5e0509 je 0x5e075d */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t38; x[0] = n0_; }
        goto L_5e075d;
        }
        { const double n0_ = t38; x[0] = n0_; }
        goto L_5e050f;
        L_5e075d: COVX(0x5e075d);
        /* 5e075d fstp st(0) */
        goto L_5e075f;
        L_5e050f: COVX(0x5e050f);
        /* 5e050f mov ecx, dword ptr [0x1dd92a0] */
        ecx = rd32(g + (uint32_t)(0x1dd92a0u));
        /* 5e0515 mov eax, dword ptr [ebx + 0x38] */
        eax = rd32((gp(g, ebx) + 0x38));
        /* 5e0518 mov edx, 0x1 */
        edx = 0x1u;
        /* 5e051d shl edx, cl */
        const uint32_t t40 = (uint32_t)(edx << (ecx & 31u));
        edx = t40;
        /* 5e051f not edx */
        const uint32_t t41 = ~edx;
        edx = t41;
        /* 5e0521 and dword ptr [eax + 0x70], edx */
        const uint32_t t42 = (uint32_t)(rd32((gp(g, eax) + 0x70)) & edx);
        wr32((gp(g, eax) + 0x70), t42);
        /* 5e0524 call 0x429710 */
        X86C_RCSYNC();
        CALL(sub_429710, 0x429710u, 0x5e0529u, 1, 1);
        /* 5e0529 mov eax, dword ptr [ebx + 0x38] */
        eax = rd32((gp(g, ebx) + 0x38));
        /* 5e052c fld dword ptr [eax + 0x54] */
        const double t43 = (double)ldf((gp(g, eax) + 0x54));
        /* 5e052f fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t43);
        /* 5e0533 fld dword ptr [edi + 0x4] */
        const double t44 = (double)ldf((gp(g, edi) + 0x4));
        /* 5e0536 fcompp  */
        const unsigned t45 = cmpcc(t44, x[0]);
        /* 5e0538 fnstsw ax */
        ax_sw = X86C_FNSTSW(t45, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e053a test ah, 0x41 */
        /* 5e053d jne 0x5e0640 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_5e0640;
        }
        goto L_5e0543;
        L_5e0640: COVX(0x5e0640);
        /* 5e0640 fld dword ptr [esi + 0x1c] */
        const double t46 = (double)ldf((gp(g, esi) + 0x1c));
        /* 5e0643 mov eax, dword ptr [ebx + 0x38] */
        eax = rd32((gp(g, ebx) + 0x38));
        /* 5e0646 mov edx, dword ptr [eax + 0x44] */
        edx = rd32((gp(g, eax) + 0x44));
        /* 5e0649 mov ebx, dword ptr [eax + 0x4c] */
        ebx = rd32((gp(g, eax) + 0x4c));
        /* 5e064c add edx, dword ptr [esi + 0x8] */
        const uint32_t t47 = (uint32_t)(edx + rd32((gp(g, esi) + 0x8)));
        edx = t47;
        /* 5e064f mov ecx, dword ptr [eax + 0x48] */
        ecx = rd32((gp(g, eax) + 0x48));
        /* 5e0652 add ebx, dword ptr [esi + 0x10] */
        const uint32_t t48 = (uint32_t)(ebx + rd32((gp(g, esi) + 0x10)));
        ebx = t48;
        /* 5e0655 add ecx, dword ptr [esi + 0xc] */
        const uint32_t t49 = (uint32_t)(ecx + rd32((gp(g, esi) + 0xc)));
        ecx = t49;
        /* 5e0658 sub esp, 0xc */
        const uint32_t t50 = (uint32_t)(esp - 0xcu);
        const uint32_t t51 = esp;
        esp = t50;
        /* 5e065b fstp dword ptr [esp + 0x8] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8), (float)t46);
        /* 5e065f mov dword ptr [esp + 0x30], edx */
        wr32((gp(g, esp) + 0x30), edx);
        /* 5e0663 fld dword ptr [esi + 0x18] */
        const double t52 = (double)ldf((gp(g, esi) + 0x18));
        /* 5e0666 mov dword ptr [esp + 0x38], ebx */
        wr32((gp(g, esp) + 0x38), ebx);
        /* 5e066a fadd dword ptr [esp + 0x2c] */
        const double t53 = R(t52 + (double)ldf((gp(g, esp) + 0x2c)));
        /* 5e066e fadd qword ptr [0x904dc0] */
        const double t54 = R(t53 + ldd(g + (uint32_t)(0x904dc0u)));
        /* 5e0674 fadd dword ptr [eax + 0x68] */
        const double t55 = R(t54 + (double)ldf((gp(g, eax) + 0x68)));
        /* 5e0677 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5e067c fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t55);
        /* 5e0680 fld dword ptr [esp + 0x2c] */
        const double t56 = (double)ldf((gp(g, esp) + 0x2c));
        /* 5e0684 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t56);
        /* 5e0688 fld dword ptr [esi + 0x14] */
        const double t57 = (double)ldf((gp(g, esi) + 0x14));
        /* 5e068b fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t57);
        /* 5e068e call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5e0693u, 0, 0);
        /* 5e0693 add esp, 0xc */
        const uint32_t t58 = (uint32_t)(esp + 0xcu);
        esp = t58;
        /* 5e0696 test ecx, ecx */
        const uint32_t t59 = (ecx & ecx);
        /* 5e0698 je 0x5e06ad */
        if (t59 == 0) {
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_5e06ad;
        }
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_5e069a;
        L_5e0543: COVX(0x5e0543);
        /* 5e0543 cmp dword ptr [edi + 0x14], 0x0 */
        const uint32_t t60 = rd32((gp(g, edi) + 0x14));
        const uint32_t t61 = 0x0u;
        /* 5e0547 je 0x5e0640 */
        if (t60 == t61) {
        fl_z = (uint32_t)t60 == (uint32_t)t61; fl_s = ((int32_t)(uint32_t)(t60 - t61) < 0);
        goto L_5e0640;
        }
        fl_z = (uint32_t)t60 == (uint32_t)t61; fl_s = ((int32_t)(uint32_t)(t60 - t61) < 0);
        goto L_5e054d;
        L_5e06ad: COVX(0x5e06ad);
        /* 5e06ad test edx, edx */
        const uint32_t t62 = (edx & edx);
        /* 5e06af je 0x5e06c4 */
        if (t62 == 0) {
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_5e06c4;
        }
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_5e06b1;
        L_5e069a: COVX(0x5e069a);
        /* 5e069a push ecx */
        const uint32_t t63 = ecx;
        esp -= 4; wr32(gp(g, esp), t63);
        /* 5e069b mov ebx, eax */
        ebx = eax;
        /* 5e069d call 0x4275b0 */
        X86C_RCSYNC();
        CALL(sub_4275b0, 0x4275b0u, 0x5e06a2u, 0, 0);
        /* 5e06a2 mov ebx, dword ptr [esp + 0x30] */
        ebx = rd32((gp(g, esp) + 0x30));
        /* 5e06a6 mov edx, dword ptr [esp + 0x28] */
        edx = rd32((gp(g, esp) + 0x28));
        /* 5e06aa add esp, 0x4 */
        const uint32_t t64 = (uint32_t)(esp + 0x4u);
        esp = t64;
        fl_z = t64 == 0; fl_s = ((int32_t)t64 < 0);
        goto L_5e06ad;
        L_5e054d: COVX(0x5e054d);
        /* 5e054d test byte ptr [esi + 0x1], 0x4 */
        const uint32_t t65 = ((uint32_t)g[(uint32_t)(esi + 0x1u)] & 0x4u);
        /* 5e0551 jne 0x5e0640 */
        if (t65 != 0) {
        fl_z = t65 == 0; fl_s = ((int8_t)t65 < 0);
        goto L_5e0640;
        }
        fl_z = t65 == 0; fl_s = ((int8_t)t65 < 0);
        goto L_5e0557;
        L_5e06c4: COVX(0x5e06c4);
        /* 5e06c4 test ebx, ebx */
        const uint32_t t66 = (ebx & ebx);
        /* 5e06c6 je 0x5e06d7 */
        if (t66 == 0) {
        fl_z = t66 == 0; fl_s = ((int32_t)t66 < 0);
        goto L_5e06d7;
        }
        fl_z = t66 == 0; fl_s = ((int32_t)t66 < 0);
        goto L_5e06c8;
        L_5e06b1: COVX(0x5e06b1);
        /* 5e06b1 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5e06b7 push edx */
        const uint32_t t67 = edx;
        esp -= 4; wr32(gp(g, esp), t67);
        /* 5e06b8 call 0x4274e0 */
        X86C_RCSYNC();
        CALL(sub_4274e0, 0x4274e0u, 0x5e06bdu, 0, 0);
        /* 5e06bd mov ebx, dword ptr [esp + 0x30] */
        ebx = rd32((gp(g, esp) + 0x30));
        /* 5e06c1 add esp, 0x4 */
        const uint32_t t68 = (uint32_t)(esp + 0x4u);
        esp = t68;
        fl_z = t68 == 0; fl_s = ((int32_t)t68 < 0);
        goto L_5e06c4;
        L_5e0557: COVX(0x5e0557);
        /* 5e0557 mov ecx, dword ptr [edi + 0x8] */
        ecx = rd32((gp(g, edi) + 0x8));
        /* 5e055a mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 5e0560 mov dword ptr [edx + 0x20], ecx */
        wr32((gp(g, edx) + 0x20), ecx);
        /* 5e0563 mov eax, dword ptr [edi + 0xc] */
        eax = rd32((gp(g, edi) + 0xc));
        /* 5e0566 mov ecx, dword ptr [edi + 0x48] */
        ecx = rd32((gp(g, edi) + 0x48));
        /* 5e0569 mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 5e056d mov dword ptr [esp + 0x1c], ecx */
        wr32((gp(g, esp) + 0x1c), ecx);
        /* 5e0571 test eax, eax */
        const uint32_t t69 = (eax & eax);
        /* 5e0573 je 0x5e0751 */
        if (t69 == 0) {
        fl_z = t69 == 0; fl_s = ((int32_t)t69 < 0);
        goto L_5e0751;
        }
        fl_z = t69 == 0; fl_s = ((int32_t)t69 < 0);
        goto L_5e0579;
        L_5e06d7: COVX(0x5e06d7);
        /* 5e06d7 fld dword ptr [esp + 0x10] */
        const double t70 = (double)ldf((gp(g, esp) + 0x10));
        /* 5e06db fld dword ptr [esp + 0x14] */
        const double t71 = (double)ldf((gp(g, esp) + 0x14));
        /* 5e06df fcompp  */
        const unsigned t72 = cmpcc(t71, t70);
        /* 5e06e1 fnstsw ax */
        ax_sw = X86C_FNSTSW(t72, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e06e3 test ah, 0x41 */
        /* 5e06e6 jne 0x5e0739 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_5e0739;
        }
        goto L_5e06e8;
        L_5e06c8: COVX(0x5e06c8);
        /* 5e06c8 push ebx */
        const uint32_t t73 = ebx;
        esp -= 4; wr32(gp(g, esp), t73);
        /* 5e06c9 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5e06cf call 0x427680 */
        X86C_RCSYNC();
        CALL(sub_427680, 0x427680u, 0x5e06d4u, 0, 0);
        /* 5e06d4 add esp, 0x4 */
        const uint32_t t74 = (uint32_t)(esp + 0x4u);
        esp = t74;
        fl_z = t74 == 0; fl_s = ((int32_t)t74 < 0);
        goto L_5e06d7;
        L_5e0751: COVX(0x5e0751);
        /* 5e0751 call 0x429000 */
        X86C_RCSYNC();
        CALL(sub_429000, 0x429000u, 0x5e0756u, 0, 0);
        /* 5e0756 pop edi */
        const uint32_t t75 = rd32(gp(g, esp));
        esp += 4;
        edi = t75;
        /* 5e0757 pop esi */
        const uint32_t t76 = rd32(gp(g, esp));
        esp += 4;
        esi = t76;
        /* 5e0758 pop ebx */
        const uint32_t t77 = rd32(gp(g, esp));
        esp += 4;
        ebx = t77;
        /* 5e0759 mov esp, ebp */
        esp = ebp;
        /* 5e075b pop ebp */
        const uint32_t t78 = rd32(gp(g, esp));
        esp += 4;
        ebp = t78;
        /* 5e075c ret  */
        esp += 4;
        goto out;
        L_5e0579: COVX(0x5e0579);
        /* 5e0579 fld dword ptr [esi + 0x1c] */
        const double t79 = (double)ldf((gp(g, esi) + 0x1c));
        /* 5e057c mov eax, dword ptr [ebx + 0x38] */
        eax = rd32((gp(g, ebx) + 0x38));
        /* 5e057f mov edx, dword ptr [eax + 0x4c] */
        edx = rd32((gp(g, eax) + 0x4c));
        /* 5e0582 mov edi, dword ptr [eax + 0x44] */
        edi = rd32((gp(g, eax) + 0x44));
        /* 5e0585 mov ecx, dword ptr [eax + 0x48] */
        ecx = rd32((gp(g, eax) + 0x48));
        /* 5e0588 add edx, dword ptr [esi + 0x10] */
        const uint32_t t80 = (uint32_t)(edx + rd32((gp(g, esi) + 0x10)));
        edx = t80;
        /* 5e058b mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5e0591 add edi, dword ptr [esi + 0x8] */
        const uint32_t t81 = (uint32_t)(edi + rd32((gp(g, esi) + 0x8)));
        edi = t81;
        /* 5e0594 add ecx, dword ptr [esi + 0xc] */
        const uint32_t t82 = (uint32_t)(ecx + rd32((gp(g, esi) + 0xc)));
        ecx = t82;
        /* 5e0597 sub esp, 0xc */
        const uint32_t t83 = (uint32_t)(esp - 0xcu);
        const uint32_t t84 = esp;
        esp = t83;
        /* 5e059a fstp dword ptr [esp + 0x8] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8), (float)t79);
        /* 5e059e mov dword ptr [esp + 0x38], edx */
        wr32((gp(g, esp) + 0x38), edx);
        /* 5e05a2 fld dword ptr [esi + 0x18] */
        const double t85 = (double)ldf((gp(g, esi) + 0x18));
        /* 5e05a5 fadd dword ptr [esp + 0x2c] */
        const double t86 = R(t85 + (double)ldf((gp(g, esp) + 0x2c)));
        /* 5e05a9 fadd qword ptr [0x904dc0] */
        const double t87 = R(t86 + ldd(g + (uint32_t)(0x904dc0u)));
        /* 5e05af fadd dword ptr [eax + 0x68] */
        const double t88 = R(t87 + (double)ldf((gp(g, eax) + 0x68)));
        /* 5e05b2 mov eax, ebx */
        eax = ebx;
        /* 5e05b4 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t88);
        /* 5e05b8 fld dword ptr [esp + 0x2c] */
        const double t89 = (double)ldf((gp(g, esp) + 0x2c));
        /* 5e05bc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t89);
        /* 5e05c0 fld dword ptr [esi + 0x14] */
        const double t90 = (double)ldf((gp(g, esi) + 0x14));
        /* 5e05c3 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t90);
        /* 5e05c6 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5e05cbu, 0, 0);
        /* 5e05cb add esp, 0xc */
        const uint32_t t91 = (uint32_t)(esp + 0xcu);
        esp = t91;
        /* 5e05ce test ecx, ecx */
        const uint32_t t92 = (ecx & ecx);
        /* 5e05d0 je 0x5e05df */
        if (t92 == 0) {
        fl_z = t92 == 0; fl_s = ((int32_t)t92 < 0);
        goto L_5e05df;
        }
        fl_z = t92 == 0; fl_s = ((int32_t)t92 < 0);
        goto L_5e05d2;
        L_5e0739: COVX(0x5e0739);
        /* 5e0739 mov eax, dword ptr [edi + 0x10] */
        eax = rd32((gp(g, edi) + 0x10));
        /* 5e073c mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 5e0742 mov dword ptr [ecx + 0x20], eax */
        wr32((gp(g, ecx) + 0x20), eax);
        /* 5e0745 mov edx, dword ptr [edi + 0x14] */
        edx = rd32((gp(g, edi) + 0x14));
        /* 5e0748 push edx */
        const uint32_t t93 = edx;
        esp -= 4; wr32(gp(g, esp), t93);
        /* 5e0749 call 0x4934b0 */
        X86C_RCSYNC();
        CALL(sub_4934b0, 0x4934b0u, 0x5e074eu, 0, 0);
        /* 5e074e add esp, 0x4 */
        const uint32_t t94 = (uint32_t)(esp + 0x4u);
        esp = t94;
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_5e0751;
        L_5e06e8: COVX(0x5e06e8);
        /* 5e06e8 test byte ptr [esi + 0x1], 0x4 */
        const uint32_t t95 = ((uint32_t)g[(uint32_t)(esi + 0x1u)] & 0x4u);
        /* 5e06ec jne 0x5e0739 */
        if (t95 != 0) {
        fl_z = t95 == 0; fl_s = ((int8_t)t95 < 0);
        goto L_5e0739;
        }
        fl_z = t95 == 0; fl_s = ((int8_t)t95 < 0);
        goto L_5e06ee;
        L_5e05df: COVX(0x5e05df);
        /* 5e05df test edi, edi */
        const uint32_t t96 = (edi & edi);
        /* 5e05e1 je 0x5e05f0 */
        if (t96 == 0) {
        fl_z = t96 == 0; fl_s = ((int32_t)t96 < 0);
        goto L_5e05f0;
        }
        fl_z = t96 == 0; fl_s = ((int32_t)t96 < 0);
        goto L_5e05e3;
        L_5e05d2: COVX(0x5e05d2);
        /* 5e05d2 push ecx */
        const uint32_t t97 = ecx;
        esp -= 4; wr32(gp(g, esp), t97);
        /* 5e05d3 call 0x4275b0 */
        X86C_RCSYNC();
        CALL(sub_4275b0, 0x4275b0u, 0x5e05d8u, 0, 0);
        /* 5e05d8 mov edx, dword ptr [esp + 0x30] */
        edx = rd32((gp(g, esp) + 0x30));
        /* 5e05dc add esp, 0x4 */
        const uint32_t t98 = (uint32_t)(esp + 0x4u);
        esp = t98;
        fl_z = t98 == 0; fl_s = ((int32_t)t98 < 0);
        goto L_5e05df;
        L_5e06ee: COVX(0x5e06ee);
        /* 5e06ee mov eax, dword ptr [edi + 0x8] */
        eax = rd32((gp(g, edi) + 0x8));
        /* 5e06f1 mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 5e06f7 mov dword ptr [ecx + 0x20], eax */
        wr32((gp(g, ecx) + 0x20), eax);
        /* 5e06fa mov eax, dword ptr [edi + 0x48] */
        eax = rd32((gp(g, edi) + 0x48));
        /* 5e06fd mov edx, dword ptr [edi + 0xc] */
        edx = rd32((gp(g, edi) + 0xc));
        /* 5e0700 mov ebx, dword ptr [eax + 0x4] */
        ebx = rd32((gp(g, eax) + 0x4));
        /* 5e0703 push 0x80ffffff */
        const uint32_t t99 = 0x80ffffffu;
        esp -= 4; wr32(gp(g, esp), t99);
        /* 5e0708 mov dword ptr [esp + 0x1c], edx */
        wr32((gp(g, esp) + 0x1c), edx);
        /* 5e070c call 0x493860 */
        X86C_RCSYNC();
        CALL(sub_493860, 0x493860u, 0x5e0711u, 0, 0);
        /* 5e0711 mov ecx, dword ptr [esp + 0x1c] */
        ecx = rd32((gp(g, esp) + 0x1c));
        /* 5e0715 add esp, 0x4 */
        const uint32_t t100 = (uint32_t)(esp + 0x4u);
        esp = t100;
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_5e0718;
        L_5e05f0: COVX(0x5e05f0);
        /* 5e05f0 test edx, edx */
        const uint32_t t101 = (edx & edx);
        /* 5e05f2 je 0x5e05fd */
        if (t101 == 0) {
        fl_z = t101 == 0; fl_s = ((int32_t)t101 < 0);
        goto L_5e05fd;
        }
        fl_z = t101 == 0; fl_s = ((int32_t)t101 < 0);
        goto L_5e05f4;
        L_5e05e3: COVX(0x5e05e3);
        /* 5e05e3 push edi */
        const uint32_t t102 = edi;
        esp -= 4; wr32(gp(g, esp), t102);
        /* 5e05e4 call 0x4274e0 */
        X86C_RCSYNC();
        CALL(sub_4274e0, 0x4274e0u, 0x5e05e9u, 0, 0);
        /* 5e05e9 mov edx, dword ptr [esp + 0x30] */
        edx = rd32((gp(g, esp) + 0x30));
        /* 5e05ed add esp, 0x4 */
        const uint32_t t103 = (uint32_t)(esp + 0x4u);
        esp = t103;
        fl_z = t103 == 0; fl_s = ((int32_t)t103 < 0);
        goto L_5e05f0;
        L_5e0718: COVX(0x5e0718);
        /* 5e0718 mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 5e071b test eax, eax */
        const uint32_t t104 = (eax & eax);
        /* 5e071d je 0x5e0751 */
        if (t104 == 0) {
        fl_z = t104 == 0; fl_s = ((int32_t)t104 < 0);
        goto L_5e0751;
        }
        fl_z = t104 == 0; fl_s = ((int32_t)t104 < 0);
        goto L_5e071f;
        L_5e05fd: COVX(0x5e05fd);
        /* 5e05fd fld dword ptr [esp + 0x10] */
        const double t105 = (double)ldf((gp(g, esp) + 0x10));
        /* 5e0601 fld dword ptr [esp + 0x14] */
        const double t106 = (double)ldf((gp(g, esp) + 0x14));
        /* 5e0605 fcompp  */
        const unsigned t107 = cmpcc(t106, t105);
        /* 5e0607 fnstsw ax */
        ax_sw = X86C_FNSTSW(t107, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e0609 test ah, 0x41 */
        /* 5e060c jne 0x5e062b */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_5e062b;
        }
        goto L_5e060e;
        L_5e05f4: COVX(0x5e05f4);
        /* 5e05f4 push edx */
        const uint32_t t108 = edx;
        esp -= 4; wr32(gp(g, esp), t108);
        /* 5e05f5 call 0x427680 */
        X86C_RCSYNC();
        CALL(sub_427680, 0x427680u, 0x5e05fau, 0, 0);
        /* 5e05fa add esp, 0x4 */
        const uint32_t t109 = (uint32_t)(esp + 0x4u);
        esp = t109;
        fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
        goto L_5e05fd;
        L_5e071f: COVX(0x5e071f);
        /* 5e071f movzx edx, word ptr [esi + 0x6] */
        edx = rd16z((gp(g, esi) + 0x6));
        /* 5e0723 push edx */
        const uint32_t t110 = edx;
        esp -= 4; wr32(gp(g, esp), t110);
        /* 5e0724 push eax */
        const uint32_t t111 = eax;
        esp -= 4; wr32(gp(g, esp), t111);
        /* 5e0725 call 0x5e0340 */
        X86C_RCSYNC();
        CALL(sub_5e0340, 0x5e0340u, 0x5e072au, 0, 0);
        /* 5e072a add esp, 0x8 */
        const uint32_t t112 = (uint32_t)(esp + 0x8u);
        esp = t112;
        /* 5e072d call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x5e0732u, 0, 0);
        /* 5e0732 pop edi */
        const uint32_t t113 = rd32(gp(g, esp));
        esp += 4;
        edi = t113;
        /* 5e0733 pop esi */
        const uint32_t t114 = rd32(gp(g, esp));
        esp += 4;
        esi = t114;
        /* 5e0734 pop ebx */
        const uint32_t t115 = rd32(gp(g, esp));
        esp += 4;
        ebx = t115;
        /* 5e0735 mov esp, ebp */
        esp = ebp;
        /* 5e0737 pop ebp */
        const uint32_t t116 = rd32(gp(g, esp));
        esp += 4;
        ebp = t116;
        /* 5e0738 ret  */
        esp += 4;
        goto out;
        L_5e062b: COVX(0x5e062b);
        /* 5e062b mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 5e062f mov eax, dword ptr [eax + 0x4] */
        eax = rd32((gp(g, eax) + 0x4));
        /* 5e0632 call 0x4932c0 */
        X86C_RCSYNC();
        CALL(sub_4932c0, 0x4932c0u, 0x5e0637u, 0, 0);
        /* 5e0637 mov ecx, dword ptr [esp + 0x1c] */
        ecx = rd32((gp(g, esp) + 0x1c));
        /* 5e063b jmp 0x5e0718 */
        goto L_5e0718;
        L_5e060e: COVX(0x5e060e);
        /* 5e060e mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 5e0612 mov ebx, dword ptr [edx + 0x4] */
        ebx = rd32((gp(g, edx) + 0x4));
        /* 5e0615 push 0x80ffffff */
        const uint32_t t117 = 0x80ffffffu;
        esp -= 4; wr32(gp(g, esp), t117);
        /* 5e061a call 0x493860 */
        X86C_RCSYNC();
        CALL(sub_493860, 0x493860u, 0x5e061fu, 0, 0);
        /* 5e061f mov ecx, dword ptr [esp + 0x20] */
        ecx = rd32((gp(g, esp) + 0x20));
        /* 5e0623 add esp, 0x4 */
        const uint32_t t118 = (uint32_t)(esp + 0x4u);
        esp = t118;
        /* 5e0626 jmp 0x5e0718 */
        fl_z = t118 == 0; fl_s = ((int32_t)t118 < 0);
        goto L_5e0718;
    
out:
    X86C_EPILOGUE
}
void *sub_5e0430(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5E0430U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_5e0430(s, g, SELF, 1); else body_5e0430(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_5e3660(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_5e3660: COVX(0x5e3660);
        /* 5e3660 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 5e3661 mov ebx, dword ptr [esp + 0x8] */
        ebx = rd32((gp(g, esp) + 0x8));
        /* 5e3665 mov edx, dword ptr [ebx + 0x34] */
        edx = rd32((gp(g, ebx) + 0x34));
        /* 5e3668 mov eax, dword ptr [ebx + 0x38] */
        eax = rd32((gp(g, ebx) + 0x38));
        /* 5e366b push ebp */
        const uint32_t t1 = ebp;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 5e366c mov ebp, dword ptr [edx + 0x8] */
        ebp = rd32((gp(g, edx) + 0x8));
        /* 5e366f imul ebp, ebp, 0x2c */
        const uint32_t t2 = (uint32_t)(ebp * 0x2cu);
        ebp = t2;
        /* 5e3672 add ebp, dword ptr [eax] */
        const uint32_t t3 = (uint32_t)(ebp + rd32(gp(g, eax)));
        ebp = t3;
        /* 5e3674 push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 5e3675 mov ecx, dword ptr [ebp] */
        ecx = rd32(gp(g, ebp));
        /* 5e3678 mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 5e367b mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5e3681 mov dword ptr [esp + 0x10], ecx */
        wr32((gp(g, esp) + 0x10), ecx);
        /* 5e3685 mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 5e368b mov dword ptr [ecx + 0x20], eax */
        wr32((gp(g, ecx) + 0x20), eax);
        /* 5e368e lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 5e3691 push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 5e3692 cmp eax, dword ptr [0x2670588] */
        const uint32_t t6 = eax;
        const uint32_t t7 = rd32(g + (uint32_t)(0x2670588u));
        /* 5e3698 ja 0x5e36ab */
        if (t6 > t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_5e36ab;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_5e369a;
        L_5e36ab: COVX(0x5e36ab);
        /* 5e36ab mov ebx, dword ptr [ebx + 0x4c] */
        ebx = rd32((gp(g, ebx) + 0x4c));
        /* 5e36ae mov eax, esi */
        eax = esi;
        /* 5e36b0 test ebx, ebx */
        const uint32_t t8 = (ebx & ebx);
        /* 5e36b2 je 0x5e36bf */
        if (t8 == 0) {
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_5e36bf;
        }
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_5e36b4;
        L_5e369a: COVX(0x5e369a);
        /* 5e369a mov ecx, 0xc */
        ecx = 0xcu;
        /* 5e369f mov edi, eax */
        edi = eax;
        /* 5e36a1 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5e36a3 mov esi, eax */
        esi = eax;
        /* 5e36a5 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_5e36ab;
        L_5e36bf: COVX(0x5e36bf);
        /* 5e36bf fld dword ptr [edx + 0x1c] */
        const double t9 = (double)ldf((gp(g, edx) + 0x1c));
        /* 5e36c2 sub esp, 0xc */
        const uint32_t t10 = (uint32_t)(esp - 0xcu);
        const uint32_t t11 = esp;
        esp = t10;
        /* 5e36c5 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t9);
        /* 5e36c9 fld dword ptr [edx + 0x18] */
        const double t12 = (double)ldf((gp(g, edx) + 0x18));
        /* 5e36cc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t12);
        /* 5e36d0 fld dword ptr [edx + 0x14] */
        const double t13 = (double)ldf((gp(g, edx) + 0x14));
        /* 5e36d3 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t13);
        /* 5e36d6 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5e36dbu, 0, 0);
        /* 5e36db mov edx, dword ptr [edx + 0xc] */
        edx = rd32((gp(g, edx) + 0xc));
        /* 5e36de add esp, 0xc */
        const uint32_t t14 = (uint32_t)(esp + 0xcu);
        esp = t14;
        /* 5e36e1 test edx, edx */
        const uint32_t t15 = (edx & edx);
        /* 5e36e3 je 0x5e36f0 */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_5e36f0;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_5e36e5;
        L_5e36b4: COVX(0x5e36b4);
        /* 5e36b4 mov edx, esi */
        edx = esi;
        /* 5e36b6 mov ecx, ebx */
        ecx = ebx;
        /* 5e36b8 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x5e36bdu, 0, 0);
        /* 5e36bd jmp 0x5e36f0 */
        goto L_5e36f0;
        L_5e36f0: COVX(0x5e36f0);
        /* 5e36f0 mov edi, dword ptr [esp + 0x14] */
        edi = rd32((gp(g, esp) + 0x14));
        /* 5e36f4 and edi, 0x20 */
        const uint32_t t16 = (uint32_t)(edi & 0x20u);
        edi = t16;
        /* 5e36f7 je 0x5e3703 */
        if (t16 == 0) {
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_5e3703;
        }
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_5e36f9;
        L_5e36e5: COVX(0x5e36e5);
        /* 5e36e5 push edx */
        const uint32_t t17 = edx;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 5e36e6 mov ebx, esi */
        ebx = esi;
        /* 5e36e8 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x5e36edu, 0, 0);
        /* 5e36ed add esp, 0x4 */
        const uint32_t t18 = (uint32_t)(esp + 0x4u);
        esp = t18;
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_5e36f0;
        L_5e3703: COVX(0x5e3703);
        /* 5e3703 test dword ptr [esp + 0x14], 0x8000 */
        const uint32_t t19 = (rd32((gp(g, esp) + 0x14)) & 0x8000u);
        /* 5e370b jne 0x5e371f */
        if (t19 != 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_5e371f;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_5e370d;
        L_5e36f9: COVX(0x5e36f9);
        /* 5e36f9 or dword ptr [0x25f02d8], 0x2400 */
        const uint32_t t20 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x2400u);
        wr32(g + (uint32_t)(0x25f02d8u), t20);
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_5e3703;
        L_5e371f: COVX(0x5e371f);
        /* 5e371f test edi, edi */
        const uint32_t t21 = (edi & edi);
        /* 5e3721 je 0x5e372d */
        if (t21 == 0) {
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_5e372d;
        }
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_5e3723;
        L_5e370d: COVX(0x5e370d);
        /* 5e370d mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 5e3710 push edx */
        const uint32_t t22 = edx;
        esp -= 4; wr32(gp(g, esp), t22);
        /* 5e3711 call 0x4934b0 */
        CALL(sub_4934b0, 0x4934b0u, 0x5e3716u, 0, 0);
        /* 5e3716 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5e371c add esp, 0x4 */
        const uint32_t t23 = (uint32_t)(esp + 0x4u);
        esp = t23;
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_5e371f;
        L_5e372d: COVX(0x5e372d);
        /* 5e372d pop edi */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        edi = t24;
        /* 5e372e lea eax, [esi - 0x30] */
        eax = (uint32_t)(esi + 0xffffffd0u);
        /* 5e3731 pop esi */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        esi = t25;
        /* 5e3732 pop ebp */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        ebp = t26;
        /* 5e3733 pop ebx */
        const uint32_t t27 = rd32(gp(g, esp));
        esp += 4;
        ebx = t27;
        /* 5e3734 cmp eax, dword ptr [0x267053c] */
        const uint32_t t28 = eax;
        const uint32_t t29 = rd32(g + (uint32_t)(0x267053cu));
        /* 5e373a jb 0x5e3741 */
        if (t28 < t29) {
        fl_z = (uint32_t)t28 == (uint32_t)t29; fl_s = ((int32_t)(uint32_t)(t28 - t29) < 0);
        goto L_5e3741;
        }
        fl_z = (uint32_t)t28 == (uint32_t)t29; fl_s = ((int32_t)(uint32_t)(t28 - t29) < 0);
        goto L_5e373c;
        L_5e3723: COVX(0x5e3723);
        /* 5e3723 and dword ptr [0x25f02d8], 0xffffdbff */
        const uint32_t t30 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffffdbffu);
        wr32(g + (uint32_t)(0x25f02d8u), t30);
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_5e372d;
        L_5e3741: COVX(0x5e3741);
        /* 5e3741 ret  */
        esp += 4;
        goto out;
        L_5e373c: COVX(0x5e373c);
        /* 5e373c mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_5e3741;
    
out:
    X86C_EPILOGUE
}
void *sub_5e3660(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5E3660U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_5e3660(s, g, SELF, 1); else body_5e3660(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_6c7ae0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_6c7ae0: COVX(0x6c7ae0);
        /* 6c7ae0 mov ecx, dword ptr [esp + 0x4] */
        ecx = rd32((gp(g, esp) + 0x4));
        /* 6c7ae4 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 6c7ae5 mov esi, dword ptr [ecx + 0x34] */
        esi = rd32((gp(g, ecx) + 0x34));
        /* 6c7ae8 test byte ptr [esi + 0x8], 0x1 */
        const uint32_t t1 = ((uint32_t)g[(uint32_t)(esi + 0x8u)] & 0x1u);
        /* 6c7aec je 0x6c7af7 */
        if (t1 == 0) {
        fl_z = t1 == 0; fl_s = ((int8_t)t1 < 0);
        goto L_6c7af7;
        }
        fl_z = t1 == 0; fl_s = ((int8_t)t1 < 0);
        goto L_6c7aee;
        L_6c7af7: COVX(0x6c7af7);
        /* 6c7af7 add esi, 0x14 */
        const uint32_t t2 = (uint32_t)(esi + 0x14u);
        esi = t2;
        /* 6c7afa push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 6c7afb call 0x6c7600 */
        CALL(sub_6c7600, 0x6c7600u, 0x6c7b00u, 0, 0);
        /* 6c7b00 add esp, 0x4 */
        const uint32_t t4 = (uint32_t)(esp + 0x4u);
        esp = t4;
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_6c7b03;
        L_6c7aee: COVX(0x6c7aee);
        /* 6c7aee call 0x6c7550 */
        CALL(sub_6c7550, 0x6c7550u, 0x6c7af3u, 0, 0);
        /* 6c7af3 test eax, eax */
        const uint32_t t5 = (eax & eax);
        /* 6c7af5 je 0x6c7b03 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_6c7b03;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_6c7af7;
        L_6c7b03: COVX(0x6c7b03);
        /* 6c7b03 pop esi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        esi = t6;
        /* 6c7b04 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_6c7ae0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x6C7AE0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_6c7ae0(s, g, SELF, 1); else body_6c7ae0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_5ebce0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_5ebce0: COVX(0x5ebce0);
        /* 5ebce0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 5ebce1 mov ebp, esp */
        ebp = esp;
        /* 5ebce3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 5ebce6 sub esp, 0x2c */
        const uint32_t t2 = (uint32_t)(esp - 0x2cu);
        const uint32_t t3 = esp;
        esp = t2;
        /* 5ebce9 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 5ebcec push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 5ebced mov ebx, dword ptr [eax + 0x34] */
        ebx = rd32((gp(g, eax) + 0x34));
        /* 5ebcf0 mov eax, dword ptr [eax + 0x38] */
        eax = rd32((gp(g, eax) + 0x38));
        /* 5ebcf3 mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 5ebcf7 movsx eax, byte ptr [ebx + 0x1] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(ebx + 0x1u)];
        /* 5ebcfb add eax, eax */
        const uint32_t t5 = (uint32_t)(eax + eax);
        eax = t5;
        /* 5ebcfd add eax, eax */
        const uint32_t t6 = (uint32_t)(eax + eax);
        eax = t6;
        /* 5ebcff cmp dword ptr [eax + 0x1dea6c0], 0x0 */
        const uint32_t t7 = rd32((gp(g, eax) + 0x1dea6c0));
        const uint32_t t8 = 0x0u;
        /* 5ebd06 push esi */
        const uint32_t t9 = esi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 5ebd07 mov esi, dword ptr [eax + 0x1de9600] */
        esi = rd32((gp(g, eax) + 0x1de9600));
        /* 5ebd0d push edi */
        const uint32_t t10 = edi;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 5ebd0e mov dword ptr [esp + 0x10], ebx */
        wr32((gp(g, esp) + 0x10), ebx);
        /* 5ebd12 mov dword ptr [esp + 0x20], esi */
        wr32((gp(g, esp) + 0x20), esi);
        /* 5ebd16 je 0x5ebfac */
        if (t7 == t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_5ebfac;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_5ebd1c;
        L_5ebfac: COVX(0x5ebfac);
        /* 5ebfac pop edi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        edi = t11;
        /* 5ebfad pop esi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        esi = t12;
        /* 5ebfae pop ebx */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebx = t13;
        /* 5ebfaf mov esp, ebp */
        esp = ebp;
        /* 5ebfb1 pop ebp */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebp = t14;
        /* 5ebfb2 ret  */
        esp += 4;
        goto out;
        L_5ebd1c: COVX(0x5ebd1c);
        /* 5ebd1c movsx ecx, byte ptr [ebx + 0x1] */
        ecx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(ebx + 0x1u)];
        /* 5ebd20 push ecx */
        const uint32_t t15 = ecx;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 5ebd21 lea eax, [esp + 0x28] */
        eax = (uint32_t)(esp + 0x28u);
        /* 5ebd25 lea ecx, [esp + 0x18] */
        ecx = (uint32_t)(esp + 0x18u);
        /* 5ebd29 lea edx, [esp + 0x1c] */
        edx = (uint32_t)(esp + 0x1cu);
        /* 5ebd2d call 0x5ebbc0 */
        CALL(sub_5ebbc0, 0x5ebbc0u, 0x5ebd32u, 0, 0);
        /* 5ebd32 mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 5ebd36 mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 5ebd3c movsx edx, word ptr [esi + 0x178] */
        edx = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, esi) + 0x178));
        /* 5ebd43 mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5ebd49 mov dword ptr [ecx + 0x20], eax */
        wr32((gp(g, ecx) + 0x20), eax);
        /* 5ebd4c lea eax, [edi + 0x30] */
        eax = (uint32_t)(edi + 0x30u);
        /* 5ebd4f add esp, 0x4 */
        const uint32_t t16 = (uint32_t)(esp + 0x4u);
        esp = t16;
        /* 5ebd52 mov dword ptr [0x1a55834], 0x5ebcc0 */
        wr32(g + (uint32_t)(0x1a55834u), 0x5ebcc0u);
        /* 5ebd5c cmp eax, dword ptr [0x2670588] */
        const uint32_t t17 = eax;
        const uint32_t t18 = rd32(g + (uint32_t)(0x2670588u));
        /* 5ebd62 ja 0x5ebd76 */
        if (t17 > t18) {
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_5ebd76;
        }
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_5ebd64;
        L_5ebd76: COVX(0x5ebd76);
        /* 5ebd76 cmp byte ptr [ebx], 0x1 */
        const uint32_t t19 = (uint32_t)g[(uint32_t)(ebx)];
        const uint32_t t20 = 0x1u;
        /* 5ebd79 je 0x5ebe3e */
        if ((uint8_t)t19 == (uint8_t)t20) {
        fl_z = (uint8_t)t19 == (uint8_t)t20; fl_s = ((int8_t)(uint8_t)(t19 - t20) < 0);
        goto L_5ebe3e;
        }
        fl_z = (uint8_t)t19 == (uint8_t)t20; fl_s = ((int8_t)(uint8_t)(t19 - t20) < 0);
        goto L_5ebd7f;
        L_5ebd64: COVX(0x5ebd64);
        /* 5ebd64 mov esi, edi */
        esi = edi;
        /* 5ebd66 mov ecx, 0xc */
        ecx = 0xcu;
        /* 5ebd6b mov edi, eax */
        edi = eax;
        /* 5ebd6d rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5ebd6f mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 5ebd74 mov edi, eax */
        edi = eax;
        goto L_5ebd76;
        L_5ebe3e: COVX(0x5ebe3e);
        /* 5ebe3e mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 5ebe42 mov esi, dword ptr [eax + 0x18] */
        esi = rd32((gp(g, eax) + 0x18));
        /* 5ebe45 mov edx, dword ptr [8*edx + 0x1dea7c4] */
        edx = rd32(g + (uint32_t)(8*edx + 0x1dea7c4u));
        /* 5ebe4c add esi, 0x18 */
        const uint32_t t21 = (uint32_t)(esi + 0x18u);
        esi = t21;
        /* 5ebe4f mov dword ptr [esp + 0x18], edx */
        wr32((gp(g, esp) + 0x18), edx);
        /* 5ebe53 test edx, edx */
        const uint32_t t22 = (edx & edx);
        /* 5ebe55 je 0x5ebf77 */
        if (t22 == 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_5ebf77;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_5ebe5b;
        L_5ebd7f: COVX(0x5ebd7f);
        /* 5ebd7f fld dword ptr [ebx + 0x1c] */
        const double t23 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 5ebd82 sub esp, 0xc */
        const uint32_t t24 = (uint32_t)(esp - 0xcu);
        const uint32_t t25 = esp;
        esp = t24;
        /* 5ebd85 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t23);
        /* 5ebd89 mov eax, edi */
        eax = edi;
        /* 5ebd8b fld dword ptr [ebx + 0x18] */
        const double t26 = (double)ldf((gp(g, ebx) + 0x18));
        /* 5ebd8e fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t26);
        /* 5ebd92 fld dword ptr [ebx + 0x14] */
        const double t27 = (double)ldf((gp(g, ebx) + 0x14));
        /* 5ebd95 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t27);
        /* 5ebd98 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5ebd9du, 0, 0);
        /* 5ebd9d mov eax, dword ptr [ebx + 0x10] */
        eax = rd32((gp(g, ebx) + 0x10));
        /* 5ebda0 add esp, 0xc */
        const uint32_t t28 = (uint32_t)(esp + 0xcu);
        esp = t28;
        /* 5ebda3 test eax, eax */
        const uint32_t t29 = (eax & eax);
        /* 5ebda5 je 0x5ebdb6 */
        if (t29 == 0) {
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_5ebdb6;
        }
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_5ebda7;
        L_5ebf77: COVX(0x5ebf77);
        /* 5ebf77 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5ebf7c and dword ptr [0x25f02d8], 0xffffdbff */
        const uint32_t t30 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffffdbffu);
        wr32(g + (uint32_t)(0x25f02d8u), t30);
        /* 5ebf86 add eax, -0x30 */
        const uint32_t t31 = (uint32_t)(eax + 0xffffffd0u);
        eax = t31;
        /* 5ebf89 mov ecx, 0xc */
        ecx = 0xcu;
        /* 5ebf8e mov esi, 0x1a282f8 */
        esi = 0x1a282f8u;
        /* 5ebf93 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5ebf95 cmp eax, dword ptr [0x267053c] */
        const uint32_t t32 = eax;
        const uint32_t t33 = rd32(g + (uint32_t)(0x267053cu));
        /* 5ebf9b jb 0x5ebfa2 */
        if (t32 < t33) {
        fl_z = (uint32_t)t32 == (uint32_t)t33; fl_s = ((int32_t)(uint32_t)(t32 - t33) < 0);
        goto L_5ebfa2;
        }
        fl_z = (uint32_t)t32 == (uint32_t)t33; fl_s = ((int32_t)(uint32_t)(t32 - t33) < 0);
        goto L_5ebf9d;
        L_5ebe5b: COVX(0x5ebe5b);
        /* 5ebe5b lea eax, [ebx + 0x14] */
        eax = (uint32_t)(ebx + 0x14u);
        /* 5ebe5e call 0x428a30 */
        CALL(sub_428a30, 0x428a30u, 0x5ebe63u, 0, 0);
        /* 5ebe63 mov eax, dword ptr [ebx + 0x10] */
        eax = rd32((gp(g, ebx) + 0x10));
        /* 5ebe66 test eax, eax */
        const uint32_t t34 = (eax & eax);
        /* 5ebe68 je 0x5ebe79 */
        if (t34 == 0) {
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_5ebe79;
        }
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_5ebe6a;
        L_5ebdb6: COVX(0x5ebdb6);
        /* 5ebdb6 mov eax, dword ptr [ebx + 0x8] */
        eax = rd32((gp(g, ebx) + 0x8));
        /* 5ebdb9 test eax, eax */
        const uint32_t t35 = (eax & eax);
        /* 5ebdbb je 0x5ebdcc */
        if (t35 == 0) {
        fl_z = t35 == 0; fl_s = ((int32_t)t35 < 0);
        goto L_5ebdcc;
        }
        fl_z = t35 == 0; fl_s = ((int32_t)t35 < 0);
        goto L_5ebdbd;
        L_5ebda7: COVX(0x5ebda7);
        /* 5ebda7 push eax */
        const uint32_t t36 = eax;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 5ebda8 mov ebx, edi */
        ebx = edi;
        /* 5ebdaa call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x5ebdafu, 0, 0);
        /* 5ebdaf mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 5ebdb3 add esp, 0x4 */
        const uint32_t t37 = (uint32_t)(esp + 0x4u);
        esp = t37;
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_5ebdb6;
        L_5ebfa2: COVX(0x5ebfa2);
        /* 5ebfa2 mov dword ptr [0x1a55834], 0x0 */
        wr32(g + (uint32_t)(0x1a55834u), 0x0u);
        goto L_5ebfac;
        L_5ebf9d: COVX(0x5ebf9d);
        /* 5ebf9d mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_5ebfa2;
        L_5ebe79: COVX(0x5ebe79);
        /* 5ebe79 mov eax, dword ptr [ebx + 0x8] */
        eax = rd32((gp(g, ebx) + 0x8));
        /* 5ebe7c test eax, eax */
        const uint32_t t38 = (eax & eax);
        /* 5ebe7e je 0x5ebe8f */
        if (t38 == 0) {
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_5ebe8f;
        }
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_5ebe80;
        L_5ebe6a: COVX(0x5ebe6a);
        /* 5ebe6a push eax */
        const uint32_t t39 = eax;
        esp -= 4; wr32(gp(g, esp), t39);
        /* 5ebe6b mov ebx, edi */
        ebx = edi;
        /* 5ebe6d call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x5ebe72u, 0, 0);
        /* 5ebe72 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 5ebe76 add esp, 0x4 */
        const uint32_t t40 = (uint32_t)(esp + 0x4u);
        esp = t40;
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_5ebe79;
        L_5ebdcc: COVX(0x5ebdcc);
        /* 5ebdcc mov ebx, dword ptr [ebx + 0xc] */
        ebx = rd32((gp(g, ebx) + 0xc));
        /* 5ebdcf test ebx, ebx */
        const uint32_t t41 = (ebx & ebx);
        /* 5ebdd1 je 0x5ebdde */
        if (t41 == 0) {
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_5ebdde;
        }
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_5ebdd3;
        L_5ebdbd: COVX(0x5ebdbd);
        /* 5ebdbd push eax */
        const uint32_t t42 = eax;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 5ebdbe mov ebx, edi */
        ebx = edi;
        /* 5ebdc0 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x5ebdc5u, 0, 0);
        /* 5ebdc5 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 5ebdc9 add esp, 0x4 */
        const uint32_t t43 = (uint32_t)(esp + 0x4u);
        esp = t43;
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_5ebdcc;
        L_5ebe8f: COVX(0x5ebe8f);
        /* 5ebe8f mov ebx, dword ptr [ebx + 0xc] */
        ebx = rd32((gp(g, ebx) + 0xc));
        /* 5ebe92 test ebx, ebx */
        const uint32_t t44 = (ebx & ebx);
        /* 5ebe94 je 0x5ebea1 */
        if (t44 == 0) {
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_5ebea1;
        }
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_5ebe96;
        L_5ebe80: COVX(0x5ebe80);
        /* 5ebe80 push eax */
        const uint32_t t45 = eax;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 5ebe81 mov ebx, edi */
        ebx = edi;
        /* 5ebe83 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x5ebe88u, 0, 0);
        /* 5ebe88 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 5ebe8c add esp, 0x4 */
        const uint32_t t46 = (uint32_t)(esp + 0x4u);
        esp = t46;
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_5ebe8f;
        L_5ebdde: COVX(0x5ebdde);
        /* 5ebdde call 0x42d340 */
        CALL(sub_42d340, 0x42d340u, 0x5ebde3u, 0, 0);
        /* 5ebde3 mov edi, dword ptr [esp + 0x14] */
        edi = rd32((gp(g, esp) + 0x14));
        /* 5ebde7 push 0x42d650 */
        const uint32_t t47 = 0x42d650u;
        esp -= 4; wr32(gp(g, esp), t47);
        /* 5ebdec push edi */
        const uint32_t t48 = edi;
        esp -= 4; wr32(gp(g, esp), t48);
        /* 5ebded call 0x42eb30 */
        CALL(sub_42eb30, 0x42eb30u, 0x5ebdf2u, 0, 0);
        /* 5ebdf2 mov eax, dword ptr [edi + 0x1c] */
        eax = rd32((gp(g, edi) + 0x1c));
        /* 5ebdf5 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5ebdfb add esp, 0x8 */
        const uint32_t t49 = (uint32_t)(esp + 0x8u);
        esp = t49;
        /* 5ebdfe test eax, eax */
        const uint32_t t50 = (eax & eax);
        /* 5ebe00 je 0x5ebe0b */
        if (t50 == 0) {
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_5ebe0b;
        }
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_5ebe02;
        L_5ebdd3: COVX(0x5ebdd3);
        /* 5ebdd3 push ebx */
        const uint32_t t51 = ebx;
        esp -= 4; wr32(gp(g, esp), t51);
        /* 5ebdd4 mov ebx, edi */
        ebx = edi;
        /* 5ebdd6 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x5ebddbu, 0, 0);
        /* 5ebddb add esp, 0x4 */
        const uint32_t t52 = (uint32_t)(esp + 0x4u);
        esp = t52;
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_5ebdde;
        L_5ebea1: COVX(0x5ebea1);
        /* 5ebea1 mov eax, dword ptr [esp + 0x20] */
        eax = rd32((gp(g, esp) + 0x20));
        /* 5ebea5 cmp word ptr [eax + 0x174], 0x2 */
        const uint32_t t53 = rd16z((gp(g, eax) + 0x174));
        const uint32_t t54 = 0x2u;
        /* 5ebead je 0x5ebecf */
        if ((uint16_t)t53 == (uint16_t)t54) {
        fl_z = (uint16_t)t53 == (uint16_t)t54; fl_s = ((int16_t)(uint16_t)(t53 - t54) < 0);
        goto L_5ebecf;
        }
        fl_z = (uint16_t)t53 == (uint16_t)t54; fl_s = ((int16_t)(uint16_t)(t53 - t54) < 0);
        goto L_5ebeaf;
        L_5ebe96: COVX(0x5ebe96);
        /* 5ebe96 push ebx */
        const uint32_t t55 = ebx;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 5ebe97 mov ebx, edi */
        ebx = edi;
        /* 5ebe99 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x5ebe9eu, 0, 0);
        /* 5ebe9e add esp, 0x4 */
        const uint32_t t56 = (uint32_t)(esp + 0x4u);
        esp = t56;
        fl_z = t56 == 0; fl_s = ((int32_t)t56 < 0);
        goto L_5ebea1;
        L_5ebe0b: COVX(0x5ebe0b);
        /* 5ebe0b mov eax, dword ptr [edi + 0x18] */
        eax = rd32((gp(g, edi) + 0x18));
        /* 5ebe0e test eax, eax */
        const uint32_t t57 = (eax & eax);
        /* 5ebe10 je 0x5ebe1b */
        if (t57 == 0) {
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_5ebe1b;
        }
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_5ebe12;
        L_5ebe02: COVX(0x5ebe02);
        /* 5ebe02 push eax */
        const uint32_t t58 = eax;
        esp -= 4; wr32(gp(g, esp), t58);
        /* 5ebe03 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x5ebe08u, 0, 0);
        /* 5ebe08 add esp, 0x4 */
        const uint32_t t59 = (uint32_t)(esp + 0x4u);
        esp = t59;
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_5ebe0b;
        L_5ebecf: COVX(0x5ebecf);
        /* 5ebecf lea edx, [esi - 0x91] */
        edx = (uint32_t)(esi + 0xffffff6fu);
        /* 5ebed5 cmp edx, 0x17 */
        const uint32_t t60 = edx;
        const uint32_t t61 = 0x17u;
        /* 5ebed8 ja 0x5ebf24 */
        if (t60 > t61) {
        fl_z = (uint32_t)t60 == (uint32_t)t61; fl_s = ((int32_t)(uint32_t)(t60 - t61) < 0);
        goto L_5ebf24;
        }
        fl_z = (uint32_t)t60 == (uint32_t)t61; fl_s = ((int32_t)(uint32_t)(t60 - t61) < 0);
        goto L_5ebeda;
        L_5ebeaf: COVX(0x5ebeaf);
        /* 5ebeaf fld dword ptr [eax + 0x184] */
        const double t62 = (double)ldf((gp(g, eax) + 0x184));
        /* 5ebeb5 push ecx */
        const uint32_t t63 = ecx;
        esp -= 4; wr32(gp(g, esp), t63);
        /* 5ebeb6 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 5ebeba fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t62);
        /* 5ebebd push ecx */
        const uint32_t t64 = ecx;
        esp -= 4; wr32(gp(g, esp), t64);
        /* 5ebebe mov ecx, dword ptr [esp + 0x20] */
        ecx = rd32((gp(g, esp) + 0x20));
        /* 5ebec2 call 0x780870 */
        CALL(sub_780870, 0x780870u, 0x5ebec7u, 0, 0);
        /* 5ebec7 add esp, 0x8 */
        const uint32_t t65 = (uint32_t)(esp + 0x8u);
        esp = t65;
        /* 5ebeca jmp 0x5ebf71 */
        fl_z = t65 == 0; fl_s = ((int32_t)t65 < 0);
        goto L_5ebf71;
        L_5ebe1b: COVX(0x5ebe1b);
        /* 5ebe1b mov edi, dword ptr [edi + 0x14] */
        edi = rd32((gp(g, edi) + 0x14));
        /* 5ebe1e test edi, edi */
        const uint32_t t66 = (edi & edi);
        /* 5ebe20 je 0x5ebe2b */
        if (t66 == 0) {
        fl_z = t66 == 0; fl_s = ((int32_t)t66 < 0);
        goto L_5ebe2b;
        }
        fl_z = t66 == 0; fl_s = ((int32_t)t66 < 0);
        goto L_5ebe22;
        L_5ebe12: COVX(0x5ebe12);
        /* 5ebe12 push eax */
        const uint32_t t67 = eax;
        esp -= 4; wr32(gp(g, esp), t67);
        /* 5ebe13 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x5ebe18u, 0, 0);
        /* 5ebe18 add esp, 0x4 */
        const uint32_t t68 = (uint32_t)(esp + 0x4u);
        esp = t68;
        fl_z = t68 == 0; fl_s = ((int32_t)t68 < 0);
        goto L_5ebe1b;
        L_5ebf24: COVX(0x5ebf24);
        /* 5ebf24 mov esi, dword ptr [esp + 0x14] */
        esi = rd32((gp(g, esp) + 0x14));
        /* 5ebf28 push esi */
        const uint32_t t69 = esi;
        esp -= 4; wr32(gp(g, esp), t69);
        /* 5ebf29 call 0x42e730 */
        CALL(sub_42e730, 0x42e730u, 0x5ebf2eu, 0, 0);
        /* 5ebf2e mov eax, dword ptr [esi + 0x1c] */
        eax = rd32((gp(g, esi) + 0x1c));
        /* 5ebf31 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5ebf37 add esp, 0x4 */
        const uint32_t t70 = (uint32_t)(esp + 0x4u);
        esp = t70;
        /* 5ebf3a test eax, eax */
        const uint32_t t71 = (eax & eax);
        /* 5ebf3c je 0x5ebf47 */
        if (t71 == 0) {
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_5ebf47;
        }
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_5ebf3e;
        L_5ebeda: COVX(0x5ebeda);
        /* 5ebeda mov ecx, dword ptr [8*esi + 0x1dea704] */
        ecx = rd32(g + (uint32_t)(8*esi + 0x1dea704u));
        /* 5ebee1 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 5ebee5 mov dword ptr [esp + 0x28], ecx */
        wr32((gp(g, esp) + 0x28), ecx);
        /* 5ebee9 mov ecx, dword ptr [esp + 0x1c] */
        ecx = rd32((gp(g, esp) + 0x1c));
        /* 5ebeed fld dword ptr [ecx + 0x1c] */
        const double t72 = (double)ldf((gp(g, ecx) + 0x1c));
        /* 5ebef0 push 0x42e660 */
        const uint32_t t73 = 0x42e660u;
        esp -= 4; wr32(gp(g, esp), t73);
        /* 5ebef5 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t72);
        /* 5ebef9 push ecx */
        const uint32_t t74 = ecx;
        esp -= 4; wr32(gp(g, esp), t74);
        /* 5ebefa fld dword ptr [0x8af004] */
        const double t75 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5ebf00 mov dword ptr [esp + 0x34], edx */
        wr32((gp(g, esp) + 0x34), edx);
        /* 5ebf04 mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 5ebf08 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t75);
        /* 5ebf0c fld dword ptr [eax + 0x184] */
        const double t76 = (double)ldf((gp(g, eax) + 0x184));
        /* 5ebf12 lea esi, [esp + 0x30] */
        esi = (uint32_t)(esp + 0x30u);
        /* 5ebf16 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t76);
        /* 5ebf19 push edx */
        const uint32_t t77 = edx;
        esp -= 4; wr32(gp(g, esp), t77);
        /* 5ebf1a call 0x782320 */
        CALL(sub_782320, 0x782320u, 0x5ebf1fu, 0, 0);
        /* 5ebf1f add esp, 0xc */
        const uint32_t t78 = (uint32_t)(esp + 0xcu);
        esp = t78;
        /* 5ebf22 jmp 0x5ebf71 */
        fl_z = t78 == 0; fl_s = ((int32_t)t78 < 0);
        goto L_5ebf71;
        L_5ebf71: COVX(0x5ebf71);
        /* 5ebf71 mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_5ebf77;
        L_5ebe2b: COVX(0x5ebe2b);
        /* 5ebe2b mov ecx, 0xc */
        ecx = 0xcu;
        /* 5ebe30 mov esi, ebx */
        esi = ebx;
        /* 5ebe32 mov edi, 0x1a282f8 */
        edi = 0x1a282f8u;
        /* 5ebe37 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5ebe39 jmp 0x5ebf71 */
        goto L_5ebf71;
        L_5ebe22: COVX(0x5ebe22);
        /* 5ebe22 push edi */
        const uint32_t t79 = edi;
        esp -= 4; wr32(gp(g, esp), t79);
        /* 5ebe23 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x5ebe28u, 0, 0);
        /* 5ebe28 add esp, 0x4 */
        const uint32_t t80 = (uint32_t)(esp + 0x4u);
        esp = t80;
        fl_z = t80 == 0; fl_s = ((int32_t)t80 < 0);
        goto L_5ebe2b;
        L_5ebf47: COVX(0x5ebf47);
        /* 5ebf47 mov eax, dword ptr [esi + 0x18] */
        eax = rd32((gp(g, esi) + 0x18));
        /* 5ebf4a test eax, eax */
        const uint32_t t81 = (eax & eax);
        /* 5ebf4c je 0x5ebf57 */
        if (t81 == 0) {
        fl_z = t81 == 0; fl_s = ((int32_t)t81 < 0);
        goto L_5ebf57;
        }
        fl_z = t81 == 0; fl_s = ((int32_t)t81 < 0);
        goto L_5ebf4e;
        L_5ebf3e: COVX(0x5ebf3e);
        /* 5ebf3e push eax */
        const uint32_t t82 = eax;
        esp -= 4; wr32(gp(g, esp), t82);
        /* 5ebf3f call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x5ebf44u, 0, 0);
        /* 5ebf44 add esp, 0x4 */
        const uint32_t t83 = (uint32_t)(esp + 0x4u);
        esp = t83;
        fl_z = t83 == 0; fl_s = ((int32_t)t83 < 0);
        goto L_5ebf47;
        L_5ebf57: COVX(0x5ebf57);
        /* 5ebf57 mov esi, dword ptr [esi + 0x14] */
        esi = rd32((gp(g, esi) + 0x14));
        /* 5ebf5a test esi, esi */
        const uint32_t t84 = (esi & esi);
        /* 5ebf5c je 0x5ebf67 */
        if (t84 == 0) {
        fl_z = t84 == 0; fl_s = ((int32_t)t84 < 0);
        goto L_5ebf67;
        }
        fl_z = t84 == 0; fl_s = ((int32_t)t84 < 0);
        goto L_5ebf5e;
        L_5ebf4e: COVX(0x5ebf4e);
        /* 5ebf4e push eax */
        const uint32_t t85 = eax;
        esp -= 4; wr32(gp(g, esp), t85);
        /* 5ebf4f call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x5ebf54u, 0, 0);
        /* 5ebf54 add esp, 0x4 */
        const uint32_t t86 = (uint32_t)(esp + 0x4u);
        esp = t86;
        fl_z = t86 == 0; fl_s = ((int32_t)t86 < 0);
        goto L_5ebf57;
        L_5ebf67: COVX(0x5ebf67);
        /* 5ebf67 mov eax, 0x1a282f8 */
        eax = 0x1a282f8u;
        /* 5ebf6c call 0x42f770 */
        CALL(sub_42f770, 0x42f770u, 0x5ebf71u, 0, 0);
        goto L_5ebf71;
        L_5ebf5e: COVX(0x5ebf5e);
        /* 5ebf5e push esi */
        const uint32_t t87 = esi;
        esp -= 4; wr32(gp(g, esp), t87);
        /* 5ebf5f call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x5ebf64u, 0, 0);
        /* 5ebf64 add esp, 0x4 */
        const uint32_t t88 = (uint32_t)(esp + 0x4u);
        esp = t88;
        fl_z = t88 == 0; fl_s = ((int32_t)t88 < 0);
        goto L_5ebf67;
    
out:
    X86C_EPILOGUE
}
void *sub_5ebce0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5EBCE0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_5ebce0(s, g, SELF, 1); else body_5ebce0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_5e25d0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_5e25d0: COVX(0x5e25d0);
        /* 5e25d0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 5e25d1 mov ebp, esp */
        ebp = esp;
        /* 5e25d3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 5e25d6 sub esp, 0x14 */
        const uint32_t t2 = (uint32_t)(esp - 0x14u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 5e25d9 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 5e25da mov ebx, dword ptr [ebp + 0x8] */
        ebx = rd32((gp(g, ebp) + 0x8));
        /* 5e25dd mov eax, dword ptr [ebx + 0x40] */
        eax = rd32((gp(g, ebx) + 0x40));
        /* 5e25e0 push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 5e25e1 mov esi, dword ptr [ebx + 0x34] */
        esi = rd32((gp(g, ebx) + 0x34));
        /* 5e25e4 cmp byte ptr [esi + 0x1], 0x37 */
        const uint32_t t6 = (uint32_t)g[(uint32_t)(esi + 0x1u)];
        const uint32_t t7 = 0x37u;
        /* 5e25e8 push edi */
        const uint32_t t8 = edi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 5e25e9 mov edi, dword ptr [eax + 0xc] */
        edi = rd32((gp(g, eax) + 0xc));
        /* 5e25ec mov eax, dword ptr [eax + 0x48] */
        eax = rd32((gp(g, eax) + 0x48));
        /* 5e25ef mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 5e25f3 mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 5e25f6 fld dword ptr [eax + 0x20] */
        const double t9 = (double)ldf((gp(g, eax) + 0x20));
        /* 5e25f9 lea edx, [esp + 0x10] */
        edx = (uint32_t)(esp + 0x10u);
        /* 5e25fd fadd qword ptr [0x905090] */
        const double t10 = R(t9 + ldd(g + (uint32_t)(0x905090u)));
        /* 5e2603 lea ecx, [esi + 0x14] */
        ecx = (uint32_t)(esi + 0x14u);
        /* 5e2606 push edx */
        const uint32_t t11 = edx;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 5e2607 push ecx */
        const uint32_t t12 = ecx;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 5e2608 jne 0x5e2642 */
        if ((uint8_t)t6 != (uint8_t)t7) {
        { const double n0_ = t10; x[0] = n0_; }
        fl_z = (uint8_t)t6 == (uint8_t)t7; fl_s = ((int8_t)(uint8_t)(t6 - t7) < 0);
        goto L_5e2642;
        }
        { const double n0_ = t10; x[0] = n0_; }
        fl_z = (uint8_t)t6 == (uint8_t)t7; fl_s = ((int8_t)(uint8_t)(t6 - t7) < 0);
        goto L_5e260a;
        L_5e2642: COVX(0x5e2642);
        /* 5e2642 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 5e2646 fld dword ptr [esp + 0x20] */
        const double t13 = (double)ldf((gp(g, esp) + 0x20));
        /* 5e264a fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t13);
        /* 5e264d call 0x6bc520 */
        CALL(sub_6bc520, 0x6bc520u, 0x5e2652u, 0, 0);
        /* 5e2652 add esp, 0x8 */
        const uint32_t t14 = (uint32_t)(esp + 0x8u);
        esp = t14;
        /* 5e2655 test eax, eax */
        const uint32_t t15 = (eax & eax);
        /* 5e2657 je 0x5e2909 */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_5e2909;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_5e265d;
        L_5e260a: COVX(0x5e260a);
        /* 5e260a fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 5e260e fld dword ptr [esp + 0x20] */
        const double t16 = (double)ldf((gp(g, esp) + 0x20));
        /* 5e2612 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t16);
        /* 5e2615 call 0x6bc520 */
        CALL(sub_6bc520, 0x6bc520u, 0x5e261au, 0, 0);
        /* 5e261a add esp, 0x8 */
        const uint32_t t17 = (uint32_t)(esp + 0x8u);
        esp = t17;
        /* 5e261d test eax, eax */
        const uint32_t t18 = (eax & eax);
        /* 5e261f je 0x5e2632 */
        if (t18 == 0) {
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_5e2632;
        }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_5e2621;
        L_5e2909: COVX(0x5e2909);
        /* 5e2909 mov ebx, dword ptr [ebx + 0x38] */
        ebx = rd32((gp(g, ebx) + 0x38));
        /* 5e290c inc dword ptr [ebx + 0x100] */
        const uint32_t t19 = (uint32_t)(rd32((gp(g, ebx) + 0x100)) + 1u);
        wr32((gp(g, ebx) + 0x100), t19);
        /* 5e2912 pop edi */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        edi = t20;
        /* 5e2913 pop esi */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        esi = t21;
        /* 5e2914 pop ebx */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        ebx = t22;
        /* 5e2915 mov esp, ebp */
        esp = ebp;
        /* 5e2917 pop ebp */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        ebp = t23;
        /* 5e2918 ret  */
        esp += 4;
        goto out;
        L_5e265d: COVX(0x5e265d);
        /* 5e265d fld dword ptr [0x12d3864] */
        const double t24 = (double)ldf(g + (uint32_t)(0x12d3864u));
        /* 5e2663 fld dword ptr [esp + 0x10] */
        const double t25 = (double)ldf((gp(g, esp) + 0x10));
        /* 5e2667 fcom st(1) */
        const unsigned t26 = cmpcc(t25, t24);
        /* 5e2669 fnstsw ax */
        ax_sw = X86C_FNSTSW(t26, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e266b fstp st(1) */
        /* 5e266d test ah, 0x41 */
        /* 5e2670 je 0x5e2907 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t25; x[0] = n0_; }
        goto L_5e2907;
        }
        { const double n0_ = t25; x[0] = n0_; }
        goto L_5e2676;
        L_5e2632: COVX(0x5e2632);
        /* 5e2632 mov ebx, dword ptr [ebx + 0x38] */
        ebx = rd32((gp(g, ebx) + 0x38));
        /* 5e2635 inc dword ptr [ebx + 0x100] */
        const uint32_t t27 = (uint32_t)(rd32((gp(g, ebx) + 0x100)) + 1u);
        wr32((gp(g, ebx) + 0x100), t27);
        /* 5e263b pop edi */
        const uint32_t t28 = rd32(gp(g, esp));
        esp += 4;
        edi = t28;
        /* 5e263c pop esi */
        const uint32_t t29 = rd32(gp(g, esp));
        esp += 4;
        esi = t29;
        /* 5e263d pop ebx */
        const uint32_t t30 = rd32(gp(g, esp));
        esp += 4;
        ebx = t30;
        /* 5e263e mov esp, ebp */
        esp = ebp;
        /* 5e2640 pop ebp */
        const uint32_t t31 = rd32(gp(g, esp));
        esp += 4;
        ebp = t31;
        /* 5e2641 ret  */
        esp += 4;
        goto out;
        L_5e2621: COVX(0x5e2621);
        /* 5e2621 fld dword ptr [esp + 0x10] */
        const double t32 = (double)ldf((gp(g, esp) + 0x10));
        /* 5e2625 fcomp qword ptr [0x904f40] */
        const unsigned t33 = cmpcc(t32, ldd(g + (uint32_t)(0x904f40u)));
        /* 5e262b fnstsw ax */
        ax_sw = X86C_FNSTSW(t33, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e262d test ah, 0x41 */
        /* 5e2630 jne 0x5e268e */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_5e268e;
        }
        goto L_5e2632;
        L_5e2907: COVX(0x5e2907);
        /* 5e2907 fstp st(0) */
        goto L_5e2909;
        L_5e2676: COVX(0x5e2676);
        /* 5e2676 fcomp qword ptr [0x904e70] */
        const unsigned t34 = cmpcc(x[0], ldd(g + (uint32_t)(0x904e70u)));
        /* 5e267c fnstsw ax */
        ax_sw = X86C_FNSTSW(t34, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e267e test ah, 0x5 */
        /* 5e2681 jp 0x5e268e */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_5e268e;
        }
        goto L_5e2683;
        L_5e268e: COVX(0x5e268e);
        /* 5e268e mov ecx, dword ptr [ebx + 0x38] */
        ecx = rd32((gp(g, ebx) + 0x38));
        /* 5e2691 mov dword ptr [ecx + 0x100], 0x0 */
        wr32((gp(g, ecx) + 0x100), 0x0u);
        /* 5e269b movzx eax, word ptr [esi + 0x6] */
        eax = rd16z((gp(g, esi) + 0x6));
        /* 5e269f mov edx, dword ptr [ebx + 0x40] */
        edx = rd32((gp(g, ebx) + 0x40));
        /* 5e26a2 mov dword ptr [esp + 0x18], edx */
        wr32((gp(g, esp) + 0x18), edx);
        /* 5e26a6 test ax, ax */
        const uint32_t t35 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 5e26a9 je 0x5e2866 */
        if (t35 == 0) {
        fl_z = t35 == 0; fl_s = ((int16_t)t35 < 0);
        goto L_5e2866;
        }
        fl_z = t35 == 0; fl_s = ((int16_t)t35 < 0);
        goto L_5e26af;
        L_5e2683: COVX(0x5e2683);
        /* 5e2683 cmp word ptr [esi + 0x6], 0x0 */
        const uint32_t t36 = rd16z((gp(g, esi) + 0x6));
        const uint32_t t37 = 0x0u;
        /* 5e2688 jne 0x5e2909 */
        if ((uint16_t)t36 != (uint16_t)t37) {
        fl_z = (uint16_t)t36 == (uint16_t)t37; fl_s = ((int16_t)(uint16_t)(t36 - t37) < 0);
        goto L_5e2909;
        }
        fl_z = (uint16_t)t36 == (uint16_t)t37; fl_s = ((int16_t)(uint16_t)(t36 - t37) < 0);
        goto L_5e268e;
        L_5e2866: COVX(0x5e2866);
        /* 5e2866 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x5e286bu, 0, 0);
        /* 5e286b lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 5e286e call 0x428a30 */
        CALL(sub_428a30, 0x428a30u, 0x5e2873u, 0, 0);
        /* 5e2873 mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 5e2876 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5e287c test eax, eax */
        const uint32_t t38 = (eax & eax);
        /* 5e287e je 0x5e2889 */
        if (t38 == 0) {
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_5e2889;
        }
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_5e2880;
        L_5e26af: COVX(0x5e26af);
        /* 5e26af movzx ecx, ax */
        ecx = (eax & 0xFFFFu);
        /* 5e26b2 mov al, byte ptr [esi + 0x1] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esi + 0x1u)]) & 0xFFu) << 0);
        /* 5e26b5 movsx edx, al */
        edx = (uint32_t)(int32_t)(int8_t)((eax >> 0) & 0xFFu);
        /* 5e26b8 cmp ecx, edx */
        const uint32_t t39 = ecx;
        const uint32_t t40 = edx;
        /* 5e26ba mov dword ptr [esp + 0x10], ecx */
        wr32((gp(g, esp) + 0x10), ecx);
        /* 5e26be mov dword ptr [esp + 0x14], edx */
        wr32((gp(g, esp) + 0x14), edx);
        /* 5e26c2 jge 0x5e26e8 */
        if ((int32_t)t39 >= (int32_t)t40) {
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_5e26e8;
        }
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_5e26c4;
        L_5e2889: COVX(0x5e2889);
        /* 5e2889 mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 5e288c test eax, eax */
        const uint32_t t41 = (eax & eax);
        /* 5e288e je 0x5e2899 */
        if (t41 == 0) {
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_5e2899;
        }
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_5e2890;
        L_5e2880: COVX(0x5e2880);
        /* 5e2880 push eax */
        const uint32_t t42 = eax;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 5e2881 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x5e2886u, 0, 0);
        /* 5e2886 add esp, 0x4 */
        const uint32_t t43 = (uint32_t)(esp + 0x4u);
        esp = t43;
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_5e2889;
        L_5e26e8: COVX(0x5e26e8);
        /* 5e26e8 fld dword ptr [0x8af004] */
        const double t44 = (double)ldf(g + (uint32_t)(0x8af004u));
        { const double n0_ = t44; x[0] = n0_; }
        goto L_5e26ee;
        L_5e26c4: COVX(0x5e26c4);
        /* 5e26c4 fild dword ptr [esp + 0x10] */
        const double t45 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 5e26c8 fidiv dword ptr [esp + 0x14] */
        const double t46 = R(t45 / (double)(int32_t)rd32((gp(g, esp) + 0x14)));
        /* 5e26cc cmp al, 0x37 */
        const uint32_t t47 = ((eax >> 0) & 0xFFu);
        const uint32_t t48 = 0x37u;
        /* 5e26ce jne 0x5e26dc */
        if ((uint8_t)t47 != (uint8_t)t48) {
        { const double n0_ = t46; x[0] = n0_; }
        fl_z = (uint8_t)t47 == (uint8_t)t48; fl_s = ((int8_t)(uint8_t)(t47 - t48) < 0);
        goto L_5e26dc;
        }
        { const double n0_ = t46; x[0] = n0_; }
        fl_z = (uint8_t)t47 == (uint8_t)t48; fl_s = ((int8_t)(uint8_t)(t47 - t48) < 0);
        goto L_5e26d0;
        L_5e2899: COVX(0x5e2899);
        /* 5e2899 mov esi, dword ptr [esi + 0x10] */
        esi = rd32((gp(g, esi) + 0x10));
        /* 5e289c test esi, esi */
        const uint32_t t49 = (esi & esi);
        /* 5e289e je 0x5e28a9 */
        if (t49 == 0) {
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_5e28a9;
        }
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_5e28a0;
        L_5e2890: COVX(0x5e2890);
        /* 5e2890 push eax */
        const uint32_t t50 = eax;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 5e2891 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x5e2896u, 0, 0);
        /* 5e2896 add esp, 0x4 */
        const uint32_t t51 = (uint32_t)(esp + 0x4u);
        esp = t51;
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_5e2899;
        L_5e26ee: COVX(0x5e26ee);
        /* 5e26ee fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 5e26f2 fld dword ptr [esp + 0x10] */
        const double t52 = (double)ldf((gp(g, esp) + 0x10));
        /* 5e26f6 fcom qword ptr [0x9050d8] */
        const unsigned t53 = cmpcc(t52, ldd(g + (uint32_t)(0x9050d8u)));
        /* 5e26fc fnstsw ax */
        ax_sw = X86C_FNSTSW(t53, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e26fe test ah, 0x41 */
        /* 5e2701 jnp 0x5e2919 */
        if (par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = t52; x[0] = n0_; }
        goto L_5e2919;
        }
        { const double n0_ = t52; x[0] = n0_; }
        goto L_5e2707;
        L_5e26dc: COVX(0x5e26dc);
        /* 5e26dc fmul qword ptr [0x904e28] */
        const double t54 = R(x[0] * ldd(g + (uint32_t)(0x904e28u)));
        /* 5e26e2 fld1  */
        /* 5e26e4 fsubrp st(1), st */
        const double t55 = R(1.0 - t54);
        /* 5e26e6 jmp 0x5e26ee */
        { const double n0_ = t55; x[0] = n0_; }
        goto L_5e26ee;
        L_5e26d0: COVX(0x5e26d0);
        /* 5e26d0 fmul qword ptr [0x905bc8] */
        const double t56 = R(x[0] * ldd(g + (uint32_t)(0x905bc8u)));
        /* 5e26d6 fld1  */
        /* 5e26d8 fsubrp st(1), st */
        const double t57 = R(1.0 - t56);
        /* 5e26da jmp 0x5e26ee */
        { const double n0_ = t57; x[0] = n0_; }
        goto L_5e26ee;
        L_5e28a9: COVX(0x5e28a9);
        /* 5e28a9 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 5e28ad mov eax, dword ptr [edx + 0x8] */
        eax = rd32((gp(g, edx) + 0x8));
        /* 5e28b0 mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 5e28b6 mov dword ptr [ecx + 0x20], eax */
        wr32((gp(g, ecx) + 0x20), eax);
        /* 5e28b9 mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 5e28bc fld dword ptr [eax + 0x1c] */
        const double t58 = (double)ldf((gp(g, eax) + 0x1c));
        /* 5e28bf sub esp, 0xc */
        const uint32_t t59 = (uint32_t)(esp - 0xcu);
        const uint32_t t60 = esp;
        esp = t59;
        /* 5e28c2 fchs  */
        const double t61 = -t58;
        /* 5e28c4 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t61);
        /* 5e28c8 fld dword ptr [eax + 0x18] */
        const double t62 = (double)ldf((gp(g, eax) + 0x18));
        /* 5e28cb fchs  */
        const double t63 = -t62;
        /* 5e28cd fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t63);
        /* 5e28d1 fld dword ptr [eax + 0x14] */
        const double t64 = (double)ldf((gp(g, eax) + 0x14));
        /* 5e28d4 mov eax, ebx */
        eax = ebx;
        /* 5e28d6 fchs  */
        const double t65 = -t64;
        /* 5e28d8 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t65);
        /* 5e28db call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5e28e0u, 0, 0);
        /* 5e28e0 mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 5e28e3 add esp, 0xc */
        const uint32_t t66 = (uint32_t)(esp + 0xcu);
        esp = t66;
        /* 5e28e6 call 0x4932c0 */
        CALL(sub_4932c0, 0x4932c0u, 0x5e28ebu, 0, 0);
        /* 5e28eb mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5e28f0 add eax, -0x30 */
        const uint32_t t67 = (uint32_t)(eax + 0xffffffd0u);
        eax = t67;
        /* 5e28f3 cmp eax, dword ptr [0x267053c] */
        const uint32_t t68 = eax;
        const uint32_t t69 = rd32(g + (uint32_t)(0x267053cu));
        /* 5e28f9 jb 0x5e291b */
        if (t68 < t69) {
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_5e291b;
        }
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_5e28fb;
        L_5e28a0: COVX(0x5e28a0);
        /* 5e28a0 push esi */
        const uint32_t t70 = esi;
        esp -= 4; wr32(gp(g, esp), t70);
        /* 5e28a1 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x5e28a6u, 0, 0);
        /* 5e28a6 add esp, 0x4 */
        const uint32_t t71 = (uint32_t)(esp + 0x4u);
        esp = t71;
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_5e28a9;
        L_5e2919: COVX(0x5e2919);
        /* 5e2919 fstp st(0) */
        goto L_5e291b;
        L_5e2707: COVX(0x5e2707);
        /* 5e2707 fmul qword ptr [0x905028] */
        const double t72 = R(x[0] * ldd(g + (uint32_t)(0x905028u)));
        /* 5e270d call 0x8287c0 */
        { const double n0_ = t72; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x5e2712u, 1, 0);
        /* 5e2712 cmp eax, 0xff */
        const uint32_t t73 = eax;
        const uint32_t t74 = 0xffu;
        /* 5e2717 jle 0x5e2720 */
        if ((int32_t)t73 <= (int32_t)t74) {
        fl_z = (uint32_t)t73 == (uint32_t)t74; fl_s = ((int32_t)(uint32_t)(t73 - t74) < 0);
        goto L_5e2720;
        }
        fl_z = (uint32_t)t73 == (uint32_t)t74; fl_s = ((int32_t)(uint32_t)(t73 - t74) < 0);
        goto L_5e2719;
        L_5e291b: COVX(0x5e291b);
        /* 5e291b pop edi */
        const uint32_t t75 = rd32(gp(g, esp));
        esp += 4;
        edi = t75;
        /* 5e291c pop esi */
        const uint32_t t76 = rd32(gp(g, esp));
        esp += 4;
        esi = t76;
        /* 5e291d pop ebx */
        const uint32_t t77 = rd32(gp(g, esp));
        esp += 4;
        ebx = t77;
        /* 5e291e mov esp, ebp */
        esp = ebp;
        /* 5e2920 pop ebp */
        const uint32_t t78 = rd32(gp(g, esp));
        esp += 4;
        ebp = t78;
        /* 5e2921 ret  */
        esp += 4;
        goto out;
        L_5e28fb: COVX(0x5e28fb);
        /* 5e28fb mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 5e2900 pop edi */
        const uint32_t t79 = rd32(gp(g, esp));
        esp += 4;
        edi = t79;
        /* 5e2901 pop esi */
        const uint32_t t80 = rd32(gp(g, esp));
        esp += 4;
        esi = t80;
        /* 5e2902 pop ebx */
        const uint32_t t81 = rd32(gp(g, esp));
        esp += 4;
        ebx = t81;
        /* 5e2903 mov esp, ebp */
        esp = ebp;
        /* 5e2905 pop ebp */
        const uint32_t t82 = rd32(gp(g, esp));
        esp += 4;
        ebp = t82;
        /* 5e2906 ret  */
        esp += 4;
        goto out;
        L_5e2720: COVX(0x5e2720);
        /* 5e2720 test eax, eax */
        const uint32_t t83 = (eax & eax);
        /* 5e2722 jge 0x5e2726 */
        if (!((int32_t)t83 < 0)) {
        fl_z = t83 == 0; fl_s = ((int32_t)t83 < 0);
        goto L_5e2726;
        }
        fl_z = t83 == 0; fl_s = ((int32_t)t83 < 0);
        goto L_5e2724;
        L_5e2719: COVX(0x5e2719);
        /* 5e2719 mov eax, 0xff */
        eax = 0xffu;
        /* 5e271e jmp 0x5e2726 */
        goto L_5e2726;
        L_5e2726: COVX(0x5e2726);
        /* 5e2726 mov ecx, eax */
        ecx = eax;
        /* 5e2728 sar ecx */
        const uint32_t t84 = (uint32_t)((int32_t)ecx >> 1);
        ecx = t84;
        /* 5e272a sub ecx, -0x80 */
        const uint32_t t85 = (uint32_t)(ecx - 0xffffff80u);
        const uint32_t t86 = ecx;
        ecx = t85;
        /* 5e272d cmp ecx, 0xff */
        const uint32_t t87 = ecx;
        const uint32_t t88 = 0xffu;
        /* 5e2733 jle 0x5e273c */
        if ((int32_t)t87 <= (int32_t)t88) {
        fl_z = (uint32_t)t87 == (uint32_t)t88; fl_s = ((int32_t)(uint32_t)(t87 - t88) < 0);
        goto L_5e273c;
        }
        fl_z = (uint32_t)t87 == (uint32_t)t88; fl_s = ((int32_t)(uint32_t)(t87 - t88) < 0);
        goto L_5e2735;
        L_5e2724: COVX(0x5e2724);
        /* 5e2724 xor eax, eax */
        eax = 0u;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_5e2726;
        L_5e273c: COVX(0x5e273c);
        /* 5e273c test ecx, ecx */
        const uint32_t t89 = (ecx & ecx);
        /* 5e273e jge 0x5e2742 */
        if (!((int32_t)t89 < 0)) {
        fl_z = t89 == 0; fl_s = ((int32_t)t89 < 0);
        goto L_5e2742;
        }
        fl_z = t89 == 0; fl_s = ((int32_t)t89 < 0);
        goto L_5e2740;
        L_5e2735: COVX(0x5e2735);
        /* 5e2735 mov ecx, 0xff */
        ecx = 0xffu;
        /* 5e273a jmp 0x5e2742 */
        goto L_5e2742;
        L_5e2742: COVX(0x5e2742);
        /* 5e2742 imul eax, eax, 0x1000101 */
        const uint32_t t90 = (uint32_t)(eax * 0x1000101u);
        eax = t90;
        /* 5e2748 shl ecx, 0x10 */
        const uint32_t t91 = (uint32_t)(ecx << 16);
        ecx = t91;
        /* 5e274b add ecx, eax */
        const uint32_t t92 = (uint32_t)(ecx + eax);
        ecx = t92;
        /* 5e274d mov edi, ecx */
        edi = ecx;
        /* 5e274f mov dword ptr [esp + 0x14], edi */
        wr32((gp(g, esp) + 0x14), edi);
        /* 5e2753 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x5e2758u, 0, 0);
        /* 5e2758 lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 5e275b call 0x428a30 */
        CALL(sub_428a30, 0x428a30u, 0x5e2760u, 0, 0);
        /* 5e2760 mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 5e2763 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5e2769 test eax, eax */
        const uint32_t t93 = (eax & eax);
        /* 5e276b je 0x5e2776 */
        if (t93 == 0) {
        fl_z = t93 == 0; fl_s = ((int32_t)t93 < 0);
        goto L_5e2776;
        }
        fl_z = t93 == 0; fl_s = ((int32_t)t93 < 0);
        goto L_5e276d;
        L_5e2740: COVX(0x5e2740);
        /* 5e2740 xor ecx, ecx */
        ecx = 0u;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_5e2742;
        L_5e2776: COVX(0x5e2776);
        /* 5e2776 mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 5e2779 test eax, eax */
        const uint32_t t94 = (eax & eax);
        /* 5e277b je 0x5e2786 */
        if (t94 == 0) {
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_5e2786;
        }
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_5e277d;
        L_5e276d: COVX(0x5e276d);
        /* 5e276d push eax */
        const uint32_t t95 = eax;
        esp -= 4; wr32(gp(g, esp), t95);
        /* 5e276e call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x5e2773u, 0, 0);
        /* 5e2773 add esp, 0x4 */
        const uint32_t t96 = (uint32_t)(esp + 0x4u);
        esp = t96;
        fl_z = t96 == 0; fl_s = ((int32_t)t96 < 0);
        goto L_5e2776;
        L_5e2786: COVX(0x5e2786);
        /* 5e2786 mov esi, dword ptr [esi + 0x10] */
        esi = rd32((gp(g, esi) + 0x10));
        /* 5e2789 test esi, esi */
        const uint32_t t97 = (esi & esi);
        /* 5e278b je 0x5e2796 */
        if (t97 == 0) {
        fl_z = t97 == 0; fl_s = ((int32_t)t97 < 0);
        goto L_5e2796;
        }
        fl_z = t97 == 0; fl_s = ((int32_t)t97 < 0);
        goto L_5e278d;
        L_5e277d: COVX(0x5e277d);
        /* 5e277d push eax */
        const uint32_t t98 = eax;
        esp -= 4; wr32(gp(g, esp), t98);
        /* 5e277e call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x5e2783u, 0, 0);
        /* 5e2783 add esp, 0x4 */
        const uint32_t t99 = (uint32_t)(esp + 0x4u);
        esp = t99;
        fl_z = t99 == 0; fl_s = ((int32_t)t99 < 0);
        goto L_5e2786;
        L_5e2796: COVX(0x5e2796);
        /* 5e2796 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 5e279a mov ecx, dword ptr [eax + 0x8] */
        ecx = rd32((gp(g, eax) + 0x8));
        /* 5e279d mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 5e27a3 mov esi, dword ptr [esp + 0x1c] */
        esi = rd32((gp(g, esp) + 0x1c));
        /* 5e27a7 mov dword ptr [edx + 0x20], ecx */
        wr32((gp(g, edx) + 0x20), ecx);
        /* 5e27aa mov eax, dword ptr [esi + 0x4] */
        eax = rd32((gp(g, esi) + 0x4));
        /* 5e27ad fld dword ptr [eax + 0x1c] */
        const double t100 = (double)ldf((gp(g, eax) + 0x1c));
        /* 5e27b0 sub esp, 0xc */
        const uint32_t t101 = (uint32_t)(esp - 0xcu);
        const uint32_t t102 = esp;
        esp = t101;
        /* 5e27b3 fchs  */
        const double t103 = -t100;
        /* 5e27b5 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t103);
        /* 5e27b9 fld dword ptr [eax + 0x18] */
        const double t104 = (double)ldf((gp(g, eax) + 0x18));
        /* 5e27bc fchs  */
        const double t105 = -t104;
        /* 5e27be fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t105);
        /* 5e27c2 fld dword ptr [eax + 0x14] */
        const double t106 = (double)ldf((gp(g, eax) + 0x14));
        /* 5e27c5 mov eax, ebx */
        eax = ebx;
        /* 5e27c7 fchs  */
        const double t107 = -t106;
        /* 5e27c9 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t107);
        /* 5e27cc call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5e27d1u, 0, 0);
        /* 5e27d1 mov ebx, dword ptr [esi + 0x4] */
        ebx = rd32((gp(g, esi) + 0x4));
        /* 5e27d4 push edi */
        const uint32_t t108 = edi;
        esp -= 4; wr32(gp(g, esp), t108);
        /* 5e27d5 call 0x493860 */
        CALL(sub_493860, 0x493860u, 0x5e27dau, 0, 0);
        /* 5e27da mov esi, dword ptr [esi + 0x2c] */
        esi = rd32((gp(g, esi) + 0x2c));
        /* 5e27dd add esp, 0x10 */
        const uint32_t t109 = (uint32_t)(esp + 0x10u);
        esp = t109;
        /* 5e27e0 test esi, esi */
        const uint32_t t110 = (esi & esi);
        /* 5e27e2 je 0x5e285a */
        if (t110 == 0) {
        fl_z = t110 == 0; fl_s = ((int32_t)t110 < 0);
        goto L_5e285a;
        }
        fl_z = t110 == 0; fl_s = ((int32_t)t110 < 0);
        goto L_5e27e4;
        L_5e278d: COVX(0x5e278d);
        /* 5e278d push esi */
        const uint32_t t111 = esi;
        esp -= 4; wr32(gp(g, esp), t111);
        /* 5e278e call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x5e2793u, 0, 0);
        /* 5e2793 add esp, 0x4 */
        const uint32_t t112 = (uint32_t)(esp + 0x4u);
        esp = t112;
        fl_z = t112 == 0; fl_s = ((int32_t)t112 < 0);
        goto L_5e2796;
        L_5e285a: COVX(0x5e285a);
        /* 5e285a call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x5e285fu, 0, 0);
        /* 5e285f pop edi */
        const uint32_t t113 = rd32(gp(g, esp));
        esp += 4;
        edi = t113;
        /* 5e2860 pop esi */
        const uint32_t t114 = rd32(gp(g, esp));
        esp += 4;
        esi = t114;
        /* 5e2861 pop ebx */
        const uint32_t t115 = rd32(gp(g, esp));
        esp += 4;
        ebx = t115;
        /* 5e2862 mov esp, ebp */
        esp = ebp;
        /* 5e2864 pop ebp */
        const uint32_t t116 = rd32(gp(g, esp));
        esp += 4;
        ebp = t116;
        /* 5e2865 ret  */
        esp += 4;
        goto out;
        L_5e27e4: COVX(0x5e27e4);
        /* 5e27e4 mov edi, dword ptr [0x174b03c] */
        edi = rd32(g + (uint32_t)(0x174b03cu));
        /* 5e27ea imul edi, edi, 0xf0 */
        const uint32_t t117 = (uint32_t)(edi * 0xf0u);
        edi = t117;
        /* 5e27f0 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x5e27f5u, 0, 0);
        /* 5e27f5 lea eax, [esi + 0x8] */
        eax = (uint32_t)(esi + 0x8u);
        /* 5e27f8 call 0x428a30 */
        CALL(sub_428a30, 0x428a30u, 0x5e27fdu, 0, 0);
        /* 5e27fd test edi, edi */
        const uint32_t t118 = (edi & edi);
        /* 5e27ff je 0x5e2810 */
        if (t118 == 0) {
        fl_z = t118 == 0; fl_s = ((int32_t)t118 < 0);
        goto L_5e2810;
        }
        fl_z = t118 == 0; fl_s = ((int32_t)t118 < 0);
        goto L_5e2801;
        L_5e2810: COVX(0x5e2810);
        /* 5e2810 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 5e2814 mov ebx, dword ptr [esi + 0x4] */
        ebx = rd32((gp(g, esi) + 0x4));
        /* 5e2817 push eax */
        const uint32_t t119 = eax;
        esp -= 4; wr32(gp(g, esp), t119);
        /* 5e2818 call 0x493860 */
        CALL(sub_493860, 0x493860u, 0x5e281du, 0, 0);
        /* 5e281d add esp, 0x4 */
        const uint32_t t120 = (uint32_t)(esp + 0x4u);
        esp = t120;
        /* 5e2820 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x5e2825u, 0, 0);
        /* 5e2825 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x5e282au, 0, 0);
        /* 5e282a lea eax, [esi + 0x8] */
        eax = (uint32_t)(esi + 0x8u);
        /* 5e282d call 0x428a30 */
        CALL(sub_428a30, 0x428a30u, 0x5e2832u, 0, 0);
        /* 5e2832 test edi, edi */
        const uint32_t t121 = (edi & edi);
        /* 5e2834 je 0x5e2845 */
        if (t121 == 0) {
        fl_z = t121 == 0; fl_s = ((int32_t)t121 < 0);
        goto L_5e2845;
        }
        fl_z = t121 == 0; fl_s = ((int32_t)t121 < 0);
        goto L_5e2836;
        L_5e2801: COVX(0x5e2801);
        /* 5e2801 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5e2807 push edi */
        const uint32_t t122 = edi;
        esp -= 4; wr32(gp(g, esp), t122);
        /* 5e2808 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x5e280du, 0, 0);
        /* 5e280d add esp, 0x4 */
        const uint32_t t123 = (uint32_t)(esp + 0x4u);
        esp = t123;
        fl_z = t123 == 0; fl_s = ((int32_t)t123 < 0);
        goto L_5e2810;
        L_5e2845: COVX(0x5e2845);
        /* 5e2845 mov ecx, dword ptr [esp + 0x14] */
        ecx = rd32((gp(g, esp) + 0x14));
        /* 5e2849 mov ebx, dword ptr [esi + 0x4] */
        ebx = rd32((gp(g, esi) + 0x4));
        /* 5e284c push ecx */
        const uint32_t t124 = ecx;
        esp -= 4; wr32(gp(g, esp), t124);
        /* 5e284d call 0x493860 */
        CALL(sub_493860, 0x493860u, 0x5e2852u, 0, 0);
        /* 5e2852 add esp, 0x4 */
        const uint32_t t125 = (uint32_t)(esp + 0x4u);
        esp = t125;
        /* 5e2855 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x5e285au, 0, 0);
        fl_z = t125 == 0; fl_s = ((int32_t)t125 < 0);
        goto L_5e285a;
        L_5e2836: COVX(0x5e2836);
        /* 5e2836 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5e283c push edi */
        const uint32_t t126 = edi;
        esp -= 4; wr32(gp(g, esp), t126);
        /* 5e283d call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x5e2842u, 0, 0);
        /* 5e2842 add esp, 0x4 */
        const uint32_t t127 = (uint32_t)(esp + 0x4u);
        esp = t127;
        fl_z = t127 == 0; fl_s = ((int32_t)t127 < 0);
        goto L_5e2845;
    
out:
    X86C_EPILOGUE
}
void *sub_5e25d0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5E25D0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_5e25d0(s, g, SELF, 1); else body_5e25d0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_4ff840(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_4ff840: COVX(0x4ff840);
        /* 4ff840 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* Wave 17: exact early frustum sphere cull for E_AI GUN enemy (R=60 covers full 14-node tree <=54; gated on !(d1[4]&0x2000) so firing muzzle pos ebp+0x88 is 100% preserved) */
        if (__builtin_expect((rd32(g + 0x025F02D8u) & 0x100u) != 0u, 1)) {
            const uint32_t d1_ = rd32(gp(g, eax) + 0x34u);
            if (d1_ >= 0x10000u && g[d1_] != 6u && !(rd16z(g + d1_ + 4u) & 0x2000u)) {
                const float fr_560 = ldf(g + 0x02670560u), fr_564 = ldf(g + 0x02670564u);
                const uint32_t mp_ = rd32(g + 0x01A557FCu);
                if (fr_564 > 0.0f && fr_560 > fr_564 && mp_ >= 0x10000u) {
                    const float px = ldf(g + d1_ + 0x14u), py = ldf(g + d1_ + 0x18u), pz = ldf(g + d1_ + 0x1Cu);
                    const float vz = ldf(g + mp_ + 0x20u) * px + ldf(g + mp_ + 0x24u) * py + ldf(g + mp_ + 0x28u) * pz + ldf(g + mp_ + 0x2Cu);
                    const float R_ = 60.0f, d_ = R_ - vz;
                    if (fr_564 >= d_ || (-vz - R_) > fr_560) { esp += 4; goto out; }
                    const float vx = ldf(g + mp_ + 0x00u) * px + ldf(g + mp_ + 0x04u) * py + ldf(g + mp_ + 0x08u) * pz + ldf(g + mp_ + 0x0Cu);
                    const float k0 = ldf(g + 0x02670300u);
                    if ((vx - R_) * k0 > ldf(g + 0x02670568u) * d_ || ldf(g + 0x0267056Cu) * d_ > k0 * (vx + R_)) { esp += 4; goto out; }
                    const float vy = ldf(g + mp_ + 0x10u) * px + ldf(g + mp_ + 0x14u) * py + ldf(g + mp_ + 0x18u) * pz + ldf(g + mp_ + 0x1Cu);
                    const float k4 = ldf(g + 0x02670304u);
                    if (ldf(g + 0x02670570u) * d_ < (vy + R_) * k4 || (vy - R_) * k4 < d_ * ldf(g + 0x02670574u)) { esp += 4; goto out; }
                }
            }
        }
        /* 4ff844 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 4ff845 push ebp */
        const uint32_t t1 = ebp;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 4ff846 mov ebp, dword ptr [eax + 0x38] */
        ebp = rd32((gp(g, eax) + 0x38));
        /* 4ff849 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 4ff84a mov esi, dword ptr [eax + 0x34] */
        esi = rd32((gp(g, eax) + 0x34));
        /* 4ff84d push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 4ff84e mov eax, 0x8 */
        eax = 0x8u;
        /* 4ff853 mov dword ptr [esp + 0x14], esi */
        wr32((gp(g, esp) + 0x14), esi);
        /* 4ff857 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x4ff85cu, 0, 0);
        /* 4ff85c cmp byte ptr [esi], 0x6 */
        const uint32_t t4 = (uint32_t)g[(uint32_t)(esi)];
        const uint32_t t5 = 0x6u;
        /* 4ff85f je 0x4ff97a */
        if ((uint8_t)t4 == (uint8_t)t5) {
        fl_z = (uint8_t)t4 == (uint8_t)t5; fl_s = ((int8_t)(uint8_t)(t4 - t5) < 0);
        goto L_4ff97a;
        }
        fl_z = (uint8_t)t4 == (uint8_t)t5; fl_s = ((int8_t)(uint8_t)(t4 - t5) < 0);
        goto L_4ff865;
        L_4ff97a: COVX(0x4ff97a);
        /* 4ff97a movsx eax, byte ptr [0x1de4400] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4400u)];
        /* 4ff981 pop edi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        edi = t6;
        /* 4ff982 pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        /* 4ff983 pop ebp */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        ebp = t8;
        /* 4ff984 pop ebx */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        ebx = t9;
        /* 4ff985 jmp 0x487060 */
        goto L_487060;
        L_4ff865: COVX(0x4ff865);
        /* 4ff865 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4ff86b mov ecx, 0xc */
        ecx = 0xcu;
        /* 4ff870 mov esi, ebx */
        esi = ebx;
        /* 4ff872 mov edi, 0x19f3da0 */
        edi = 0x19f3da0u;
        /* 4ff877 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 4ff879 push 0x19f3da0 */
        const uint32_t t10 = 0x19f3da0u;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 4ff87e mov ecx, 0x19f3da0 */
        ecx = 0x19f3da0u;
        /* 4ff883 mov dword ptr [0x19f3cac], ebp */
        wr32(g + (uint32_t)(0x19f3cacu), ebp);
        /* 4ff889 mov dword ptr [0x1a55834], 0x4ff7d0 */
        wr32(g + (uint32_t)(0x1a55834u), 0x4ff7d0u);
        /* 4ff893 call 0x427040 */
        CALL(sub_427040, 0x427040u, 0x4ff898u, 0, 0);
        /* 4ff898 lea eax, [ebx + 0x30] */
        eax = (uint32_t)(ebx + 0x30u);
        /* 4ff89b add esp, 0x4 */
        const uint32_t t11 = (uint32_t)(esp + 0x4u);
        esp = t11;
        /* 4ff89e cmp eax, dword ptr [0x2670588] */
        const uint32_t t12 = eax;
        const uint32_t t13 = rd32(g + (uint32_t)(0x2670588u));
        /* 4ff8a4 ja 0x4ff8b9 */
        if (t12 > t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_4ff8b9;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_4ff8a6;
        L_487060: COVX(0x487060);
        /* 487060 sub esp, 0x1c */
        const uint32_t t14 = (uint32_t)(esp - 0x1cu);
        const uint32_t t15 = esp;
        esp = t14;
        /* 487063 push esi */
        const uint32_t t16 = esi;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 487064 push edi */
        const uint32_t t17 = edi;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 487065 lea edi, [eax + 2*eax] */
        edi = (uint32_t)(eax + 2*eax);
        /* 487068 mov esi, eax */
        esi = eax;
        /* 48706a shl edi, 0x4 */
        const uint32_t t18 = (uint32_t)(edi << 4);
        edi = t18;
        /* 48706d shl esi, 0x5 */
        const uint32_t t19 = (uint32_t)(esi << 5);
        esi = t19;
        /* 487070 add edi, 0x1de4420 */
        const uint32_t t20 = (uint32_t)(edi + 0x1de4420u);
        edi = t20;
        /* 487076 add esi, 0x1de4280 */
        const uint32_t t21 = (uint32_t)(esi + 0x1de4280u);
        esi = t21;
        /* 48707c sub esp, 0xc */
        const uint32_t t22 = (uint32_t)(esp - 0xcu);
        const uint32_t t23 = esp;
        esp = t22;
        /* 48707f test byte ptr [edi + 0x24], 0x1 */
        const uint32_t t24 = ((uint32_t)g[(uint32_t)(edi + 0x24u)] & 0x1u);
        /* 487083 je 0x4870c8 */
        if (t24 == 0) {
        fl_z = t24 == 0; fl_s = ((int8_t)t24 < 0);
        goto L_4870c8;
        }
        fl_z = t24 == 0; fl_s = ((int8_t)t24 < 0);
        goto L_487085;
        L_4ff8b9: COVX(0x4ff8b9);
        /* 4ff8b9 mov edi, dword ptr [esp + 0x14] */
        edi = rd32((gp(g, esp) + 0x14));
        /* 4ff8bd fld dword ptr [edi + 0x1c] */
        const double t25 = (double)ldf((gp(g, edi) + 0x1c));
        /* 4ff8c0 sub esp, 0xc */
        const uint32_t t26 = (uint32_t)(esp - 0xcu);
        const uint32_t t27 = esp;
        esp = t26;
        /* 4ff8c3 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t25);
        /* 4ff8c7 mov eax, ebx */
        eax = ebx;
        /* 4ff8c9 fld dword ptr [edi + 0x18] */
        const double t28 = (double)ldf((gp(g, edi) + 0x18));
        /* 4ff8cc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t28);
        /* 4ff8d0 fld dword ptr [edi + 0x14] */
        const double t29 = (double)ldf((gp(g, edi) + 0x14));
        /* 4ff8d3 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t29);
        /* 4ff8d6 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x4ff8dbu, 0, 0);
        /* 4ff8db mov eax, dword ptr [edi + 0xc] */
        eax = rd32((gp(g, edi) + 0xc));
        /* 4ff8de add esp, 0xc */
        const uint32_t t30 = (uint32_t)(esp + 0xcu);
        esp = t30;
        /* 4ff8e1 add eax, 0x4000 */
        const uint32_t t31 = (uint32_t)(eax + 0x4000u);
        eax = t31;
        /* 4ff8e6 je 0x4ff8f1 */
        if (t31 == 0) {
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_4ff8f1;
        }
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_4ff8e8;
        L_4ff8a6: COVX(0x4ff8a6);
        /* 4ff8a6 mov esi, ebx */
        esi = ebx;
        /* 4ff8a8 mov ecx, 0xc */
        ecx = 0xcu;
        /* 4ff8ad mov edi, eax */
        edi = eax;
        /* 4ff8af mov ebx, eax */
        ebx = eax;
        /* 4ff8b1 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 4ff8b3 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_4ff8b9;
        L_4870c8: COVX(0x4870c8);
        /* 4870c8 fld dword ptr [esi] */
        const double t32 = (double)ldf(gp(g, esi));
        /* 4870ca fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t32);
        /* 4870ce fld dword ptr [esi + 0x4] */
        const double t33 = (double)ldf((gp(g, esi) + 0x4));
        /* 4870d1 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t33);
        /* 4870d5 fld dword ptr [esi + 0x8] */
        const double t34 = (double)ldf((gp(g, esi) + 0x8));
        /* 4870d8 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t34);
        /* 4870dc fld dword ptr [esi + 0x1c] */
        const double t35 = (double)ldf((gp(g, esi) + 0x1c));
        /* 4870df fmul dword ptr [esi + 0x10] */
        const double t36 = R(t35 * (double)ldf((gp(g, esi) + 0x10)));
        /* 4870e2 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t36);
        /* 4870e6 fld dword ptr [esp + 0x14] */
        const double t37 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870ea fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t37);
        /* 4870ee fld dword ptr [esi + 0x10] */
        const double t38 = (double)ldf((gp(g, esi) + 0x10));
        /* 4870f1 fmul dword ptr [esi + 0x18] */
        const double t39 = R(t38 * (double)ldf((gp(g, esi) + 0x18)));
        /* 4870f4 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t39);
        /* 4870f8 fld dword ptr [esp + 0x14] */
        const double t40 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870fc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t40);
        /* 487100 fld dword ptr [esi + 0x14] */
        const double t41 = (double)ldf((gp(g, esi) + 0x14));
        /* 487103 fmul dword ptr [esi + 0x10] */
        const double t42 = R(t41 * (double)ldf((gp(g, esi) + 0x10)));
        /* 487106 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t42);
        /* 48710a fld dword ptr [esp + 0x14] */
        const double t43 = (double)ldf((gp(g, esp) + 0x14));
        /* 48710e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t43);
        /* 487111 call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x487116u, 0, 0);
        /* 487116 fld dword ptr [esi + 0x1c] */
        const double t44 = (double)ldf((gp(g, esi) + 0x1c));
        /* 487119 fmul dword ptr [esi + 0xc] */
        const double t45 = R(t44 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48711c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t45);
        /* 487120 fld dword ptr [esp + 0x14] */
        const double t46 = (double)ldf((gp(g, esp) + 0x14));
        /* 487124 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t46);
        /* 487128 fld dword ptr [esi + 0x18] */
        const double t47 = (double)ldf((gp(g, esi) + 0x18));
        /* 48712b fmul dword ptr [esi + 0xc] */
        const double t48 = R(t47 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48712e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t48);
        /* 487132 fld dword ptr [esp + 0x14] */
        const double t49 = (double)ldf((gp(g, esp) + 0x14));
        /* 487136 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t49);
        /* 48713a fld dword ptr [esi + 0x14] */
        const double t50 = (double)ldf((gp(g, esi) + 0x14));
        /* 48713d fmul dword ptr [esi + 0xc] */
        const double t51 = R(t50 * (double)ldf((gp(g, esi) + 0xc)));
        /* 487140 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t51);
        /* 487144 fld dword ptr [esp + 0x14] */
        const double t52 = (double)ldf((gp(g, esp) + 0x14));
        { const double n0_ = t52; x[0] = n0_; }
        goto L_487148;
        L_487085: COVX(0x487085);
        /* 487085 fld dword ptr [edi] */
        const double t53 = (double)ldf(gp(g, edi));
        /* 487087 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t53);
        /* 48708b fld dword ptr [edi + 0x4] */
        const double t54 = (double)ldf((gp(g, edi) + 0x4));
        /* 48708e fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t54);
        /* 487092 fld dword ptr [edi + 0x8] */
        const double t55 = (double)ldf((gp(g, edi) + 0x8));
        /* 487095 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t55);
        /* 487099 fld dword ptr [edi + 0x20] */
        const double t56 = (double)ldf((gp(g, edi) + 0x20));
        /* 48709c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t56);
        /* 4870a0 fld dword ptr [edi + 0x1c] */
        const double t57 = (double)ldf((gp(g, edi) + 0x1c));
        /* 4870a3 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t57);
        /* 4870a7 fld dword ptr [edi + 0x18] */
        const double t58 = (double)ldf((gp(g, edi) + 0x18));
        /* 4870aa fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t58);
        /* 4870ad call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x4870b2u, 0, 0);
        /* 4870b2 fld dword ptr [edi + 0x14] */
        const double t59 = (double)ldf((gp(g, edi) + 0x14));
        /* 4870b5 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t59);
        /* 4870b9 fld dword ptr [edi + 0x10] */
        const double t60 = (double)ldf((gp(g, edi) + 0x10));
        /* 4870bc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t60);
        /* 4870c0 fld dword ptr [edi + 0xc] */
        const double t61 = (double)ldf((gp(g, edi) + 0xc));
        /* 4870c3 jmp 0x487148 */
        { const double n0_ = t61; x[0] = n0_; }
        goto L_487148;
        L_4ff8f1: COVX(0x4ff8f1);
        /* 4ff8f1 mov eax, dword ptr [0x2670544] */
        eax = rd32(g + (uint32_t)(0x2670544u));
        /* 4ff8f6 mov dword ptr [eax + 0x20], 0x14b3160 */
        wr32((gp(g, eax) + 0x20), 0x14b3160u);
        /* 4ff8fd fld dword ptr [ebp + 0x1e0] */
        const double t62 = (double)ldf((gp(g, ebp) + 0x1e0));
        /* 4ff903 cmp byte ptr [ebp + 0x1f0], 0x2 */
        const uint32_t t63 = (uint32_t)g[(uint32_t)(ebp + 0x1f0u)];
        const uint32_t t64 = 0x2u;
        /* 4ff90a je 0x4ff934 */
        if ((uint8_t)t63 == (uint8_t)t64) {
        { const double n0_ = t62; x[0] = n0_; }
        fl_z = (uint8_t)t63 == (uint8_t)t64; fl_s = ((int8_t)(uint8_t)(t63 - t64) < 0);
        goto L_4ff934;
        }
        { const double n0_ = t62; x[0] = n0_; }
        fl_z = (uint8_t)t63 == (uint8_t)t64; fl_s = ((int8_t)(uint8_t)(t63 - t64) < 0);
        goto L_4ff90c;
        L_4ff8e8: COVX(0x4ff8e8);
        /* 4ff8e8 push eax */
        const uint32_t t65 = eax;
        esp -= 4; wr32(gp(g, esp), t65);
        /* 4ff8e9 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x4ff8eeu, 0, 0);
        /* 4ff8ee add esp, 0x4 */
        const uint32_t t66 = (uint32_t)(esp + 0x4u);
        esp = t66;
        fl_z = t66 == 0; fl_s = ((int32_t)t66 < 0);
        goto L_4ff8f1;
        L_487148: COVX(0x487148);
        /* 487148 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 48714b push 0x0 */
        const uint32_t t67 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t67);
        /* 48714d call 0x42a950 */
        CALL(sub_42a950, 0x42a950u, 0x487152u, 0, 0);
        /* 487152 fld dword ptr [0x8af004] */
        const double t68 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 487158 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48715d fst dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)t68);
        /* 487160 add esp, 0x10 */
        const uint32_t t69 = (uint32_t)(esp + 0x10u);
        esp = t69;
        /* 487163 fst dword ptr [eax + 0x2c] */
        stf((gp(g, eax) + 0x2c), (float)t68);
        /* 487166 fld1  */
        /* 487168 fstp dword ptr [eax + 0x30] */
        stf((gp(g, eax) + 0x30), (float)1.0);
        /* 48716b fld dword ptr [0x104dd30] */
        const double t70 = (double)ldf(g + (uint32_t)(0x104dd30u));
        /* 487171 fstp dword ptr [eax + 0x38] */
        stf((gp(g, eax) + 0x38), (float)t70);
        /* 487174 fstp dword ptr [eax + 0x3c] */
        stf((gp(g, eax) + 0x3c), (float)t68);
        /* 487177 fld dword ptr [0xc64b44] */
        const double t71 = (double)ldf(g + (uint32_t)(0xc64b44u));
        /* 48717d fstp dword ptr [eax + 0x40] */
        stf((gp(g, eax) + 0x40), (float)t71);
        /* 487180 fld dword ptr [0x1196584] */
        const double t72 = (double)ldf(g + (uint32_t)(0x1196584u));
        /* 487186 fstp dword ptr [eax + 0x34] */
        stf((gp(g, eax) + 0x34), (float)t72);
        /* 487189 mov al, -0x1 */
        eax = (eax & ~(0xFFu << 0)) | (((0xffffffffu) & 0xFFu) << 0);
        /* 48718b mov byte ptr [esp + 0x8], al */
        g[(uint32_t)(esp + 0x8u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48718f mov byte ptr [esp + 0x9], al */
        g[(uint32_t)(esp + 0x9u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487193 mov byte ptr [esp + 0xa], al */
        g[(uint32_t)(esp + 0xau)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487197 mov byte ptr [esp + 0xb], al */
        g[(uint32_t)(esp + 0xbu)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48719b mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 48719f push eax */
        const uint32_t t73 = eax;
        esp -= 4; wr32(gp(g, esp), t73);
        /* 4871a0 mov eax, 0x1 */
        eax = 0x1u;
        /* 4871a5 call 0x41f4e0 */
        CALL(sub_41f4e0, 0x41f4e0u, 0x4871aau, 0, 0);
        /* 4871aa mov ecx, dword ptr [0x174b468] */
        ecx = rd32(g + (uint32_t)(0x174b468u));
        /* 4871b0 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4871b6 or dword ptr [0x26702e0], ecx */
        const uint32_t t74 = (uint32_t)(rd32(g + (uint32_t)(0x26702e0u)) | ecx);
        wr32(g + (uint32_t)(0x26702e0u), t74);
        /* 4871bc add esp, 0x4 */
        const uint32_t t75 = (uint32_t)(esp + 0x4u);
        esp = t75;
        /* 4871bf lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 4871c3 lea eax, [esp + 0xc] */
        eax = (uint32_t)(esp + 0xcu);
        /* 4871c7 mov ecx, esi */
        ecx = esi;
        /* 4871c9 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x4871ceu, 0, 0);
        /* 4871ce fld dword ptr [0x2670534] */
        const double t76 = (double)ldf(g + (uint32_t)(0x2670534u));
        /* 4871d4 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 4871d9 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t76);
        /* 4871dd fld dword ptr [esp + 0x18] */
        const double t77 = (double)ldf((gp(g, esp) + 0x18));
        /* 4871e1 lea edx, [esp + 0xc] */
        edx = (uint32_t)(esp + 0xcu);
        /* 4871e5 fchs  */
        const double t78 = -t77;
        /* 4871e7 push 0x0 */
        const uint32_t t79 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t79);
        /* 4871e9 fld dword ptr [esp + 0xc] */
        const double t80 = (double)ldf((gp(g, esp) + 0xc));
        /* 4871ed mov ecx, edx */
        ecx = edx;
        /* 4871ef fld st(0) */
        /* 4871f1 fmulp st(2), st */
        const double t81 = R(t78 * t80);
        /* 4871f3 fxch st(1) */
        /* 4871f5 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t81);
        /* 4871f7 fld dword ptr [esp + 0x20] */
        const double t82 = (double)ldf((gp(g, esp) + 0x20));
        /* 4871fb fchs  */
        const double t83 = -t82;
        /* 4871fd fmul st, st(1) */
        const double t84 = R(t83 * t80);
        /* 4871ff fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t84);
        /* 487202 fld dword ptr [esp + 0x24] */
        const double t85 = (double)ldf((gp(g, esp) + 0x24));
        /* 487206 fchs  */
        const double t86 = -t85;
        /* 487208 fmulp st(1), st */
        const double t87 = R(t80 * t86);
        /* 48720a fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t87);
        /* 48720d mov eax, esi */
        eax = esi;
        /* 48720f fld dword ptr [esp + 0x10] */
        const double t88 = (double)ldf((gp(g, esp) + 0x10));
        /* 487213 fld qword ptr [0x9063f0] */
        const double t89 = ldd(g + (uint32_t)(0x9063f0u));
        /* 487219 fmul st(1), st */
        const double t90 = R(t88 * t89);
        /* 48721b fxch st(1) */
        /* 48721d fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t90);
        /* 487221 fld dword ptr [esp + 0x14] */
        const double t91 = (double)ldf((gp(g, esp) + 0x14));
        /* 487225 fmul st, st(1) */
        const double t92 = R(t91 * t89);
        /* 487227 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t92);
        /* 48722b fmul dword ptr [esp + 0x18] */
        const double t93 = R(t89 * (double)ldf((gp(g, esp) + 0x18)));
        /* 48722f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t93);
        /* 487233 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x487238u, 0, 0);
        /* 487238 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48723d fld dword ptr [esp + 0x10] */
        const double t94 = (double)ldf((gp(g, esp) + 0x10));
        /* 487241 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t94);
        /* 487243 add esp, 0x4 */
        const uint32_t t95 = (uint32_t)(esp + 0x4u);
        esp = t95;
        /* 487246 fld dword ptr [esp + 0x10] */
        const double t96 = (double)ldf((gp(g, esp) + 0x10));
        /* 48724a fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t96);
        /* 48724d fld dword ptr [esp + 0x14] */
        const double t97 = (double)ldf((gp(g, esp) + 0x14));
        /* 487251 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t97);
        /* 487254 xor eax, eax */
        eax = 0u;
        /* 487256 pop edi */
        const uint32_t t98 = rd32(gp(g, esp));
        esp += 4;
        edi = t98;
        /* 487257 pop esi */
        const uint32_t t99 = rd32(gp(g, esp));
        esp += 4;
        esi = t99;
        /* 487258 add esp, 0x1c */
        const uint32_t t100 = (uint32_t)(esp + 0x1cu);
        esp = t100;
        /* 48725b jmp 0x42aa60 */
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_42aa60;
        L_4ff934: COVX(0x4ff934);
        /* 4ff934 push 0x42e660 */
        const uint32_t t101 = 0x42e660u;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 4ff939 push ecx */
        const uint32_t t102 = ecx;
        esp -= 4; wr32(gp(g, esp), t102);
        /* 4ff93a mov ecx, dword ptr [ebp + 0x1fc] */
        ecx = rd32((gp(g, ebp) + 0x1fc));
        /* 4ff940 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 4ff943 lea esi, [ebp + 0x200] */
        esi = (uint32_t)(ebp + 0x200u);
        /* 4ff949 push ecx */
        const uint32_t t103 = ecx;
        esp -= 4; wr32(gp(g, esp), t103);
        /* 4ff94a call 0x782320 */
        CALL(sub_782320, 0x782320u, 0x4ff94fu, 0, 0);
        /* 4ff94f add esp, 0xc */
        const uint32_t t104 = (uint32_t)(esp + 0xcu);
        esp = t104;
        fl_z = t104 == 0; fl_s = ((int32_t)t104 < 0);
        goto L_4ff952;
        L_4ff90c: COVX(0x4ff90c);
        /* 4ff90c mov edx, dword ptr [ebp + 0x1f8] */
        edx = rd32((gp(g, ebp) + 0x1f8));
        /* 4ff912 mov eax, dword ptr [ebp + 0x1fc] */
        eax = rd32((gp(g, ebp) + 0x1fc));
        /* 4ff918 push ecx */
        const uint32_t t105 = ecx;
        esp -= 4; wr32(gp(g, esp), t105);
        /* 4ff919 movsx ecx, byte ptr [ebp + 0x1f2] */
        ecx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(ebp + 0x1f2u)];
        /* 4ff920 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 4ff923 shl ecx, 0x4 */
        const uint32_t t106 = (uint32_t)(ecx << 4);
        ecx = t106;
        /* 4ff926 mov ecx, dword ptr [ecx + edx] */
        ecx = rd32(g + (uint32_t)(ecx + edx));
        /* 4ff929 push eax */
        const uint32_t t107 = eax;
        esp -= 4; wr32(gp(g, esp), t107);
        /* 4ff92a call 0x780870 */
        CALL(sub_780870, 0x780870u, 0x4ff92fu, 0, 0);
        /* 4ff92f add esp, 0x8 */
        const uint32_t t108 = (uint32_t)(esp + 0x8u);
        esp = t108;
        /* 4ff932 jmp 0x4ff952 */
        fl_z = t108 == 0; fl_s = ((int32_t)t108 < 0);
        goto L_4ff952;
        L_42aa60: COVX(0x42aa60);
        /* 42aa60 mov edx, dword ptr [4*eax + 0x174b468] */
        edx = rd32(g + (uint32_t)(4*eax + 0x174b468u));
        /* 42aa67 shl eax, 0x6 */
        const uint32_t t109 = (uint32_t)(eax << 6);
        eax = t109;
        /* 42aa6a mov eax, dword ptr [eax + 0x25f0120] */
        eax = rd32((gp(g, eax) + 0x25f0120));
        /* 42aa70 or ecx, -0x1 */
        const uint32_t t110 = (uint32_t)(ecx | 0xffffffffu);
        ecx = t110;
        /* 42aa73 cmp edx, 0x1 */
        const uint32_t t111 = edx;
        const uint32_t t112 = 0x1u;
        /* 42aa76 jne 0x42aa7f */
        if (t111 != t112) {
        fl_z = (uint32_t)t111 == (uint32_t)t112; fl_s = ((int32_t)(uint32_t)(t111 - t112) < 0);
        goto L_42aa7f;
        }
        fl_z = (uint32_t)t111 == (uint32_t)t112; fl_s = ((int32_t)(uint32_t)(t111 - t112) < 0);
        goto L_42aa78;
        L_4ff952: COVX(0x4ff952);
        /* 4ff952 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4ff957 add eax, -0x30 */
        const uint32_t t113 = (uint32_t)(eax + 0xffffffd0u);
        eax = t113;
        /* 4ff95a cmp eax, dword ptr [0x267053c] */
        const uint32_t t114 = eax;
        const uint32_t t115 = rd32(g + (uint32_t)(0x267053cu));
        /* 4ff960 jb 0x4ff967 */
        if (t114 < t115) {
        fl_z = (uint32_t)t114 == (uint32_t)t115; fl_s = ((int32_t)(uint32_t)(t114 - t115) < 0);
        goto L_4ff967;
        }
        fl_z = (uint32_t)t114 == (uint32_t)t115; fl_s = ((int32_t)(uint32_t)(t114 - t115) < 0);
        goto L_4ff962;
        L_42aa7f: COVX(0x42aa7f);
        /* 42aa7f cmp edx, 0x2 */
        const uint32_t t116 = edx;
        const uint32_t t117 = 0x2u;
        /* 42aa82 jne 0x42aa8c */
        if (t116 != t117) {
        fl_z = (uint32_t)t116 == (uint32_t)t117; fl_s = ((int32_t)(uint32_t)(t116 - t117) < 0);
        goto L_42aa8c;
        }
        fl_z = (uint32_t)t116 == (uint32_t)t117; fl_s = ((int32_t)(uint32_t)(t116 - t117) < 0);
        goto L_42aa84;
        L_42aa78: COVX(0x42aa78);
        /* 42aa78 xor ecx, ecx */
        ecx = 0u;
        /* 42aa7a jmp 0x4240d0 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4240d0;
        L_4ff967: COVX(0x4ff967);
        /* 4ff967 mov eax, ebp */
        eax = ebp;
        /* 4ff969 mov edx, edi */
        edx = edi;
        /* 4ff96b mov dword ptr [0x1a55834], 0x0 */
        wr32(g + (uint32_t)(0x1a55834u), 0x0u);
        /* Wave 17: 0x4799e0 is a pure dead shadow stub (pushes/scales/pops matrix, draws nothing) */
        goto L_4ff97a;
        L_4ff962: COVX(0x4ff962);
        /* 4ff962 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_4ff967;
        L_42aa8c: COVX(0x42aa8c);
        /* 42aa8c cmp edx, 0x4 */
        const uint32_t t118 = edx;
        const uint32_t t119 = 0x4u;
        /* 42aa8f jne 0x42aa99 */
        if (t118 != t119) {
        fl_z = (uint32_t)t118 == (uint32_t)t119; fl_s = ((int32_t)(uint32_t)(t118 - t119) < 0);
        goto L_42aa99;
        }
        fl_z = (uint32_t)t118 == (uint32_t)t119; fl_s = ((int32_t)(uint32_t)(t118 - t119) < 0);
        goto L_42aa91;
        L_42aa84: COVX(0x42aa84);
        /* 42aa84 lea ecx, [edx - 0x1] */
        ecx = (uint32_t)(edx + 0xffffffffu);
        /* 42aa87 jmp 0x4240d0 */
        goto L_4240d0;
        L_4240d0: COVX(0x4240d0);
        if (&sa2v_d3d9_set_light_4240d0 && __builtin_expect(sa2v_d3d9_set_light_4240d0(g, ecx, eax), 1)) { eax = 0u; esp += 4; goto out; }
        /* 4240d0 push esi */
        const uint32_t t120 = esi;
        esp -= 4; wr32(gp(g, esp), t120);
        /* 4240d1 mov esi, ecx */
        esi = ecx;
        /* 4240d3 mov ecx, dword ptr [0x1a557bc] */
        ecx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 4240d9 push edi */
        const uint32_t t121 = edi;
        esp -= 4; wr32(gp(g, esp), t121);
        /* 4240da mov edi, eax */
        edi = eax;
        /* 4240dc mov eax, esi */
        eax = esi;
        /* 4240de shl eax, 0x4 */
        const uint32_t t122 = (uint32_t)(eax << 4);
        eax = t122;
        /* 4240e1 add eax, esi */
        const uint32_t t123 = (uint32_t)(eax + esi);
        eax = t123;
        /* 4240e3 lea eax, [ecx + 4*eax + 0x38] */
        eax = (uint32_t)(ecx + 4*eax + 0x38u);
        /* 4240e7 mov ecx, edi */
        ecx = edi;
        /* 4240e9 call 0x424170 */
        CALL(sub_424170, 0x424170u, 0x4240eeu, 0, 0);
        /* 4240ee mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4240f4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4240f6 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 4240fc push edi */
        const uint32_t t124 = edi;
        esp -= 4; wr32(gp(g, esp), t124);
        /* 4240fd lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 424100 push eax */
        const uint32_t t125 = eax;
        esp -= 4; wr32(gp(g, esp), t125);
        /* 424101 push 0x0 */
        const uint32_t t126 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t126);
        /* 424103 call edx */
        const uint32_t t127 = edx;
        CALLI(t127, 0x424105u, 0, 0);
        /* 424105 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42410b mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 42410d mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424113 lea edx, [edi + 0xc] */
        edx = (uint32_t)(edi + 0xcu);
        /* 424116 push edx */
        const uint32_t t128 = edx;
        esp -= 4; wr32(gp(g, esp), t128);
        /* 424117 lea edx, [esi + 0x18] */
        edx = (uint32_t)(esi + 0x18u);
        /* 42411a push edx */
        const uint32_t t129 = edx;
        esp -= 4; wr32(gp(g, esp), t129);
        /* 42411b push 0x0 */
        const uint32_t t130 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t130);
        /* 42411d call eax */
        const uint32_t t131 = eax;
        CALLI(t131, 0x42411fu, 0, 0);
        /* 42411f mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424125 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 424127 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 42412d lea eax, [edi + 0x18] */
        eax = (uint32_t)(edi + 0x18u);
        /* 424130 push eax */
        const uint32_t t132 = eax;
        esp -= 4; wr32(gp(g, esp), t132);
        /* 424131 lea eax, [esi + 0x1c] */
        eax = (uint32_t)(esi + 0x1cu);
        /* 424134 push eax */
        const uint32_t t133 = eax;
        esp -= 4; wr32(gp(g, esp), t133);
        /* 424135 push 0x0 */
        const uint32_t t134 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t134);
        /* 424137 call edx */
        const uint32_t t135 = edx;
        CALLI(t135, 0x424139u, 0, 0);
        /* 424139 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42413f mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 424141 mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424147 lea edx, [edi + 0x28] */
        edx = (uint32_t)(edi + 0x28u);
        /* 42414a push edx */
        const uint32_t t136 = edx;
        esp -= 4; wr32(gp(g, esp), t136);
        /* 42414b lea edx, [esi + 0x20] */
        edx = (uint32_t)(esi + 0x20u);
        /* 42414e push edx */
        const uint32_t t137 = edx;
        esp -= 4; wr32(gp(g, esp), t137);
        /* 42414f push 0x0 */
        const uint32_t t138 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t138);
        /* 424151 call eax */
        const uint32_t t139 = eax;
        CALLI(t139, 0x424153u, 0, 0);
        /* 424153 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424159 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 42415b mov eax, dword ptr [edx + 0xf4] */
        eax = rd32((gp(g, edx) + 0xf4));
        /* 424161 add edi, 0x38 */
        const uint32_t t140 = (uint32_t)(edi + 0x38u);
        edi = t140;
        /* 424164 push edi */
        const uint32_t t141 = edi;
        esp -= 4; wr32(gp(g, esp), t141);
        /* 424165 add esi, 0x24 */
        const uint32_t t142 = (uint32_t)(esi + 0x24u);
        esi = t142;
        /* 424168 push esi */
        const uint32_t t143 = esi;
        esp -= 4; wr32(gp(g, esp), t143);
        /* 424169 push 0x0 */
        const uint32_t t144 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t144);
        /* 42416b call eax */
        const uint32_t t145 = eax;
        CALLI(t145, 0x42416du, 0, 0);
        /* 42416d pop edi */
        const uint32_t t146 = rd32(gp(g, esp));
        esp += 4;
        edi = t146;
        /* 42416e pop esi */
        const uint32_t t147 = rd32(gp(g, esp));
        esp += 4;
        esi = t147;
        /* 42416f ret  */
        esp += 4;
        goto out;
        L_42aa99: COVX(0x42aa99);
        /* 42aa99 cmp edx, 0x8 */
        const uint32_t t148 = edx;
        const uint32_t t149 = 0x8u;
        /* 42aa9c jne 0x42aaa1 */
        if (t148 != t149) {
        fl_z = (uint32_t)t148 == (uint32_t)t149; fl_s = ((int32_t)(uint32_t)(t148 - t149) < 0);
        goto L_42aaa1;
        }
        fl_z = (uint32_t)t148 == (uint32_t)t149; fl_s = ((int32_t)(uint32_t)(t148 - t149) < 0);
        goto L_42aa9e;
        L_42aa91: COVX(0x42aa91);
        /* 42aa91 lea ecx, [edx - 0x2] */
        ecx = (uint32_t)(edx + 0xfffffffeu);
        /* 42aa94 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aaa1: COVX(0x42aaa1);
        /* 42aaa1 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aa9e: COVX(0x42aa9e);
        /* 42aa9e lea ecx, [edx - 0x5] */
        ecx = (uint32_t)(edx + 0xfffffffbu);
        goto L_42aaa1;
    
out:
    X86C_EPILOGUE
}
void *sub_4ff840(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4FF840U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_4ff840(s, g, SELF, 1); else body_4ff840(s, g, SELF, 0);
    return memory;
}
/* ---- sh_spr (hunt-sh 2026-12-10, docs/HUNT_SH_LEVERS_20261210.md L1): Security Hall's sprite batch 0x634EB0 -> 0x635390 runs, for
 * every active record of the 120 at 0x1A37480, the same setup: 0x426BF0 (the current matrix [0x1A557FC] transposed into the frame),
 * its copy to 0x1AF1160, 0x424350([0x1A557BC]) (two matrix ops + three device constant sets + a copy to arg+0x328), 0x41B1F0(1),
 * 0x429170 (blend / texture / format states); then 0x781370 writes the record's quad and 0x41C070 draws it (an UP draw that writes
 * only 0x1933EFC..0x1933F14, the quad buffer and its own stack, and goes to the front end, where particle_merge already merges it).
 * When the inputs this setup reads from the loop are unchanged since the previous record of the SAME call (matrix pointer + its 12
 * words, [0x1A557BC], the material context pointer and the four words the loop writes into it, [0x1A55709], [0x1AF1960], ESP), the
 * setup writes the values that are already there (front end: identical setter values = no dirty bit, no batch close), so it is
 * skipped and the registers it leaves for 0x781370 (EDX, ESI, EDI, x87 status) are put back as the previous record left them.
 * The LAST active record of a call always runs it (the frame's dead stack and the x87 slots end as in stock).
 * run.cfg / ab_live sh_spr: 0 off (default), 1 skip, 2 verify (setup always runs; the guest words it writes, the registers it
 * leaves and the front end signature sa2v_d3d9_fe_sig are compared with the skip's prediction: SHSPR bad must be 0). */
int sa2v_sh_spr;
uint32_t sa2v_d3d9_fe_sig(void);
uint32_t sa2v_d3d9_nce_state_digest(void);
extern int sa2v_dlo_pend;
static struct {
    uint32_t valid, P, A, C, esp, w20, w08, w14, w28, f709, f960, m[12];   /* inputs of the last full setup */
    uint32_t edx, esi, edi, swb;                                            /* what it left */
    uint32_t calls, recs, skip, vcmp, vbad, vbad_mask, last, vsig, vsig_pend;
} spr;
static inline __attribute__((always_inline)) int spr_same(const u8 *g, uint32_t P, uint32_t esp, uint32_t C) {
    if (!spr.valid || P != spr.P || esp != spr.esp || C != spr.C || rd32(g + 0x1a557bcu) != spr.A) return 0;
    if (rd32(g + C + 0x20) != spr.w20 || rd32(g + C + 0x8) != spr.w08 || rd32(g + C + 0x14) != spr.w14 || rd32(g + C + 0x28) != spr.w28) return 0;
    if (g[0x1a55709u] != spr.f709 || rd32(g + 0x1af1960u) != spr.f960) return 0;
    for (int i = 0; i < 12; i++) if (rd32(g + P + 4u * (uint32_t)i) != spr.m[i]) return 0;
    return 1;
}
static inline __attribute__((always_inline)) void spr_note(const u8 *g, uint32_t P, uint32_t esp, uint32_t C) {
    spr.P = P; spr.esp = esp; spr.C = C; spr.A = rd32(g + 0x1a557bcu);
    spr.w20 = rd32(g + C + 0x20); spr.w08 = rd32(g + C + 0x8); spr.w14 = rd32(g + C + 0x14); spr.w28 = rd32(g + C + 0x28);
    spr.f709 = g[0x1a55709u]; spr.f960 = rd32(g + 0x1af1960u);
    for (int i = 0; i < 12; i++) spr.m[i] = rd32(g + P + 4u * (uint32_t)i);
}
/* the guest words the setup writes outside its own frame (0x1AF1160 x16, [A+0x328] x16, 0x1A5579C, 0x174F7E8, 0x25EFE50) */
static uint32_t spr_out_hash(const u8 *g) {
    uint32_t h = 2166136261u; const uint32_t A = rd32(g + 0x1a557bcu);
    for (uint32_t i = 0; i < 16; i++) { h = (h ^ rd32(g + 0x1af1160u + 4u * i)) * 16777619u; h = (h ^ rd32(g + A + 0x328u + 4u * i)) * 16777619u; }
    h = (h ^ rd32(g + 0x1a5579cu)) * 16777619u; h = (h ^ rd32(g + 0x174f7e8u)) * 16777619u; h = (h ^ rd32(g + 0x25efe50u)) * 16777619u;
    return h;
}
/* the last active record address of this call (0 = none), from the record words the loop tests (nothing in the loop writes them) */
static uint32_t spr_last(const u8 *g) {
    uint32_t last = 0;
    for (uint32_t r = 0x1a37480u; r < 0x1a3a540u; r += 0x68u) if (rd32(g + r)) last = r;
    return last;
}
void sa2v_shspr_report(void (*sink)(const char *), double nf) {
    if (!spr.calls) return;
    if (nf < 1) nf = 1;
    char b[400];
    snprintf(b, sizeof b, "SHSPR sh_spr %d | calls %u (%.2f/frame), active records %u (%.1f/frame), setups skipped %u (%.1f/frame, %.1f %%) | verify: compared %u bad %u (mask %x) | bookkeeping-only %u (fe sig differs, device state values equal) pend-skipped %u",
             sa2v_sh_spr, spr.calls, spr.calls / nf, spr.recs, spr.recs / nf, spr.skip, spr.skip / nf, spr.recs ? 100.0 * spr.skip / spr.recs : 0.0,
             spr.vcmp, spr.vbad, spr.vbad_mask, spr.vsig, spr.vsig_pend);
    sink(b);
}
#ifndef __arm__
#include <stdlib.h>
__attribute__((constructor)) static void spr_env(void) { const char *e = getenv("SA2V_SH_SPR"); if (e) sa2v_sh_spr = atoi(e); }
#endif
static inline __attribute__((always_inline)) void body_634eb0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_634eb0: COVX(0x634eb0);
        /* 634eb0 mov eax, dword ptr [0x1dd92b0] */
        eax = rd32(g + (uint32_t)(0x1dd92b0u));
        /* 634eb5 fld dword ptr [eax + 0x4] */
        const double t0 = (double)ldf((gp(g, eax) + 0x4));
        /* 634eb8 fcomp qword ptr [0x905eb0] */
        const unsigned t1 = cmpcc(t0, ldd(g + (uint32_t)(0x905eb0u)));
        /* 634ebe fnstsw ax */
        ax_sw = X86C_FNSTSW(t1, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 634ec0 test ah, 0x41 */
        /* 634ec3 jp 0x634eca */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        goto L_634eca;
        }
        goto L_634ec5;
        L_634eca: COVX(0x634eca);
        /* 634eca ret  */
        esp += 4;
        goto out;
        L_634ec5: COVX(0x634ec5);
        /* 634ec5 jmp 0x635390 */
        goto L_635390;
        L_635390: COVX(0x635390);
        /* 635390 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 635391 mov ebp, esp */
        ebp = esp;
        /* 635393 and esp, -0x8 */
        const uint32_t t3 = (uint32_t)(esp & 0xfffffff8u);
        esp = t3;
        /* 635396 sub esp, 0x44 */
        const uint32_t t4 = (uint32_t)(esp - 0x44u);
        const uint32_t t5 = esp;
        esp = t4;
        /* 635399 cmp dword ptr [0x1a5a324], 0x0 */
        const uint32_t t6 = rd32(g + (uint32_t)(0x1a5a324u));
        const uint32_t t7 = 0x0u;
        /* 6353a0 push ebx */
        const uint32_t t8 = ebx;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 6353a1 push esi */
        const uint32_t t9 = esi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 6353a2 push edi */
        const uint32_t t10 = edi;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 6353a3 je 0x635439 */
        if (t6 == t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_635439;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_6353a9;
        L_635439: COVX(0x635439);
        /* 635439 pop edi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        edi = t11;
        /* 63543a pop esi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        esi = t12;
        /* 63543b pop ebx */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebx = t13;
        /* 63543c mov esp, ebp */
        esp = ebp;
        /* 63543e pop ebp */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebp = t14;
        /* 63543f ret  */
        esp += 4;
        goto out;
        L_6353a9: COVX(0x6353a9);
        const int spr_on = sa2v_sh_spr; if (spr_on) { spr.valid = 0; spr.calls++; spr.last = spr_last(g); }
        /* Wave 35A: sh_spr == 1 fast hoisted + frustum-culled + run-stitched path for Security Hall billboards (0x635390) */
        if (spr_on == 1) {
            extern int sa2v_d3d9_ptcl_draw_up(uint32_t decl_addr, int set_decl, uint32_t count, uint32_t guest_ptr, uint32_t stride, const void *alias, const void *src) __attribute__((weak));
            const uint32_t last_r = spr.last;
            if (last_r && &sa2v_d3d9_ptcl_draw_up) {
                const uint32_t C_ = rd32(g + 0x2670544u);
                const uint32_t mptr = rd32(g + 0x1a557fcu);
                /* Hoist invariant matrix/light setup ONCE per 0x635390 call */
                ecx = mptr; eax = (uint32_t)(esp + 0x10u);
                CALL(sub_426bf0, 0x426bf0u, 0x6353f1u, 0, 0);
                esi = eax;
                eax = rd32(g + 0x1a557bcu);
                esp -= 4; wr32(gp(g, esp), eax);
                memcpy(g + 0x1af1160u, g + esi, 64);
                edi = 0x1af11a0u; esi += 64u; ecx = 0u;
                eax = (uint32_t)(esp + 0x14u);
                CALL(sub_424350, 0x424350u, 0x63540eu, 0, 0);
                eax = 0x1u;
                CALL(sub_41b1f0, 0x41b1f0u, 0x635418u, 0, 0);
                float MV[12]; memcpy(MV, g + mptr, 48);
                const int do_cull = (rd32(g + 0x025F02D8u) & 0x100u) != 0u;
                const float f564 = ldf(g + 0x02670564u), f560 = ldf(g + 0x02670560u);
                const float f568 = ldf(g + 0x02670568u), f56C = ldf(g + 0x0267056Cu);
                const float f570 = ldf(g + 0x02670570u), f574 = ldf(g + 0x02670574u);
                const float fk0  = ldf(g + 0x02670300u), fk4  = ldf(g + 0x02670304u);
                const int cull_ok = do_cull && f564 > 0.0f && f560 > f564;
                typedef struct { float x, y, z; uint32_t col; float u, v; } sh_qv;
                static sh_qv qbuf[64 * 6];
                uint32_t nv = 0u, cur_tid = 0u, bound_tid = 0u;
                int did_429170 = 0, did_draw = 0;
                for (uint32_t r = 0x1a37480u; r < 0x1a3a540u; r += 0x68u) {
                    const uint32_t tid = rd32(g + r);
                    if (!tid) continue;
                    spr.recs++;
                    const u8 *vp = g + r + 4u;
                    if (cull_ok) {
                        unsigned m_all = 0x1Fu; /* bit0:far bit1:right bit2:left bit3:top bit4:bot */
                        int any_behind = 0;
                        for (unsigned j = 0; j < 4u; j++, vp += 0x18u) {
                            const float px = ldf(vp), py = ldf(vp + 4u), pz = ldf(vp + 8u);
                            const float vz = MV[8]*px + MV[9]*py + MV[10]*pz + MV[11];
                            if (vz >= -f564) { any_behind = 1; m_all &= 1u; }
                            if (-vz <= f560) m_all &= ~1u;
                            if (!any_behind && (m_all & 0x1Eu)) {
                                const float d = -vz;
                                const float vx = MV[0]*px + MV[1]*py + MV[2]*pz + MV[3];
                                const float vy = MV[4]*px + MV[5]*py + MV[6]*pz + MV[7];
                                const float eps = 1e-3f * d + 1e-4f;
                                if (fk0 * vx <= f568 * d + eps) m_all &= ~2u;
                                if (fk0 * vx >= f56C * d - eps) m_all &= ~4u;
                                if (fk4 * vy <= f570 * d + eps) m_all &= ~8u;
                                if (fk4 * vy >= f574 * d - eps) m_all &= ~16u;
                            }
                        }
                        if (m_all && (!any_behind || (m_all & 1u))) { spr.skip++; continue; }
                    }
                    if (nv > 0u && (tid != cur_tid || nv + 6u > 384u)) {
                        if (cur_tid != bound_tid) {
                            const uint32_t tl = rd32(g + 4u * cur_tid + 0xe89c38u);
                            const uint32_t t0 = rd32(g + rd32(g + tl) + 8u);
                            const uint32_t th = rd32(g + t0 + 0x0Cu);
                            wr32(g + C_ + 0x20u, tl); wr32(g + C_ + 0x08u, th + 4u); wr32(g + C_ + 0x28u, 0u); wr32(g + C_ + 0x14u, rd32(g + th));
                            if (!did_429170) { CALL(sub_429170, 0x429170u, 0x63541du, 0, 0); did_429170 = 1; }
                            else             { CALL(sub_4291b0, 0x4291b0u, 0x429479u, 0, 0); }
                            bound_tid = cur_tid;
                        }
                        if (!w36_ptcl24_draw(g, nv, rd32(g + 0x01933EF8u), qbuf)) {
                            const uint32_t base_ = rd32(g + 0x01933EF8u), off_ = rd32(g + 0x01933F0Cu);
                            memcpy(g + base_ + off_, qbuf, nv * 24u);
                            wr32(g + 0x01933F0Cu, off_ + nv * 24u);
                            wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, nv);
                            wr32(g + 0x01933F08u, off_);  wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
                            CALL(sub_41c070, 0x41c070u, 0x63541du, 0, 0);
                        }
                        did_draw = 1;
                        nv = 0u;
                    }
                    cur_tid = tid;
                    sh_qv q[4];
                    const u8 *sp = g + r + 4u;
                    for (unsigned j = 0; j < 4u; j++, sp += 0x18u) {
                        q[j].x = ldf(sp); q[j].y = ldf(sp + 4u); q[j].z = ldf(sp + 8u);
                        q[j].col = rd32(sp + 0x14u); q[j].u = ldf(sp + 0x0Cu); q[j].v = ldf(sp + 0x10u);
                    }
                    if (nv > 0u) { qbuf[nv] = qbuf[nv - 1u]; qbuf[nv + 1u] = q[0]; nv += 2u; spr.skip++; }
                    memcpy(&qbuf[nv], q, sizeof q); nv += 4u;
                }
                if (nv > 0u) {
                    if (cur_tid != bound_tid) {
                        const uint32_t tl = rd32(g + 4u * cur_tid + 0xe89c38u);
                        const uint32_t t0 = rd32(g + rd32(g + tl) + 8u);
                        const uint32_t th = rd32(g + t0 + 0x0Cu);
                        wr32(g + C_ + 0x20u, tl); wr32(g + C_ + 0x08u, th + 4u); wr32(g + C_ + 0x28u, 0u); wr32(g + C_ + 0x14u, rd32(g + th));
                        if (!did_429170) { CALL(sub_429170, 0x429170u, 0x63541du, 0, 0); did_429170 = 1; }
                        else             { CALL(sub_4291b0, 0x4291b0u, 0x429479u, 0, 0); }
                        bound_tid = cur_tid;
                    }
                    if (!w36_ptcl24_draw(g, nv, rd32(g + 0x01933EF8u), qbuf)) {
                        const uint32_t base_ = rd32(g + 0x01933EF8u), off_ = rd32(g + 0x01933F0Cu);
                        memcpy(g + base_ + off_, qbuf, nv * 24u);
                        wr32(g + 0x01933F0Cu, off_ + nv * 24u);
                        wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, nv);
                        wr32(g + 0x01933F08u, off_);  wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
                        CALL(sub_41c070, 0x41c070u, 0x63541du, 0, 0);
                    }
                    did_draw = 1;
                }
                const uint32_t ltid = rd32(g + last_r);
                if (ltid && ltid != bound_tid) {
                    const uint32_t tl = rd32(g + 4u * ltid + 0xe89c38u);
                    const uint32_t t0 = rd32(g + rd32(g + tl) + 8u);
                    const uint32_t th = rd32(g + t0 + 0x0Cu);
                    wr32(g + C_ + 0x20u, tl); wr32(g + C_ + 0x08u, th + 4u); wr32(g + C_ + 0x28u, 0u); wr32(g + C_ + 0x14u, rd32(g + th));
                    if (!did_429170) { CALL(sub_429170, 0x429170u, 0x63541du, 0, 0); did_429170 = 1; }
                    else             { CALL(sub_4291b0, 0x4291b0u, 0x429479u, 0, 0); }
                }
                goto L_635439;
            }
        }
        /* 6353a9 mov ebx, 0x1a37480 */
        ebx = 0x1a37480u;
        /* 6353ae mov edi, edi */
        goto L_6353b0;
        L_6353b0: COVX(0x6353b0);
        /* 6353b0 mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 6353b2 test eax, eax */
        const uint32_t t15 = (eax & eax);
        /* 6353b4 je 0x63542a */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_63542a;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_6353b6;
        L_63542a: COVX(0x63542a);
        /* 63542a add ebx, 0x68 */
        const uint32_t t16 = (uint32_t)(ebx + 0x68u);
        ebx = t16;
        /* 63542d cmp ebx, 0x1a3a540 */
        const uint32_t t17 = ebx;
        const uint32_t t18 = 0x1a3a540u;
        /* 635433 jl 0x6353b0 */
        if ((int32_t)t17 < (int32_t)t18) {
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_6353b0;
        }
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_635439;
        L_6353b6: COVX(0x6353b6);
        /* 6353b6 mov ecx, dword ptr [4*eax + 0xe89c38] */
        ecx = rd32(g + (uint32_t)(4*eax + 0xe89c38u));
        /* 6353bd mov eax, dword ptr [0x2670544] */
        eax = rd32(g + (uint32_t)(0x2670544u));
        /* 6353c2 mov dword ptr [eax + 0x20], ecx */
        wr32((gp(g, eax) + 0x20), ecx);
        /* 6353c5 mov ecx, dword ptr [ecx] */
        ecx = rd32(gp(g, ecx));
        /* 6353c7 mov ecx, dword ptr [ecx + 0x8] */
        ecx = rd32((gp(g, ecx) + 0x8));
        /* 6353ca mov edx, dword ptr [ecx + 0xc] */
        edx = rd32((gp(g, ecx) + 0xc));
        /* 6353cd add edx, 0x4 */
        const uint32_t t19 = (uint32_t)(edx + 0x4u);
        edx = t19;
        /* 6353d0 mov dword ptr [eax + 0x8], edx */
        wr32((gp(g, eax) + 0x8), edx);
        /* 6353d3 mov dword ptr [eax + 0x28], 0x0 */
        wr32((gp(g, eax) + 0x28), 0x0u);
        /* 6353da mov ecx, dword ptr [ecx + 0xc] */
        ecx = rd32((gp(g, ecx) + 0xc));
        /* 6353dd mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 6353df mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 6353e5 mov dword ptr [eax + 0x14], edx */
        wr32((gp(g, eax) + 0x14), edx);
        int spr_sk = 0, spr_v = 0, spr_p0 = 0; uint32_t spr_h0 = 0, spr_f0 = 0, spr_d0 = 0;
        if (spr_on) {
            spr.recs++;
            const uint32_t C_ = rd32(g + 0x2670544u);
            if (ebx != spr.last && spr_same(g, ecx, esp, C_)) {
                if (spr_on == 1) spr_sk = 1; else { spr_v = 1; spr_h0 = spr_out_hash(g); spr_f0 = sa2v_d3d9_fe_sig(); spr_p0 = sa2v_dlo_pend; spr_d0 = sa2v_d3d9_nce_state_digest(); }
            }
            if (!spr_sk) spr_note(g, ecx, esp, C_);
        }
        if (spr_sk) { spr.skip++; edx = spr.edx; esi = spr.esi; edi = spr.edi; swbase = spr.swb; }
        else {
        /* 6353e8 lea eax, [esp + 0x10] */
        eax = (uint32_t)(esp + 0x10u);
        /* 6353ec call 0x426bf0 */
        CALL(sub_426bf0, 0x426bf0u, 0x6353f1u, 0, 0);
        /* 6353f1 mov esi, eax */
        esi = eax;
        /* 6353f3 mov eax, dword ptr [0x1a557bc] */
        eax = rd32(g + (uint32_t)(0x1a557bcu));
        /* 6353f8 push eax */
        const uint32_t t20 = eax;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 6353f9 mov ecx, 0x10 */
        ecx = 0x10u;
        /* 6353fe mov edi, 0x1af1160 */
        edi = 0x1af1160u;
        /* 635403 lea eax, [esp + 0x14] */
        eax = (uint32_t)(esp + 0x14u);
        /* 635407 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 635409 call 0x424350 */
        CALL(sub_424350, 0x424350u, 0x63540eu, 0, 0);
        /* 63540e mov eax, 0x1 */
        eax = 0x1u;
        /* 635413 call 0x41b1f0 */
        CALL(sub_41b1f0, 0x41b1f0u, 0x635418u, 0, 0);
        /* 635418 call 0x429170 */
        CALL(sub_429170, 0x429170u, 0x63541du, 0, 0);
        if (spr_on) {
            if (spr_v) {
                unsigned bad = 0;
                if (spr_out_hash(g) != spr_h0) bad |= 1u;
                /* front end: BAD (2) = the device state VALUES differ after the setup (what a draw would use). The bookkeeping in fe_sig (draw counter, batch close counts, dirty
                 * masks) can also move for reasons the skip does not change (an earlier record's deferred dl_obj upload that this setup's first COM call resolves, which the skip
                 * resolves at the draw's first call instead): a difference in it alone is counted apart (hcombo1210a Vita: 503 of 115,118, mask 2, host 0 of 111,615) */
                if (sa2v_d3d9_fe_sig() != spr_f0) {
                    if (spr_p0) spr.vsig_pend++;
                    else if (sa2v_d3d9_nce_state_digest() != spr_d0) bad |= 2u;
                    else spr.vsig++;
                }
                if (edx != spr.edx || esi != spr.esi || edi != spr.edi) bad |= 4u;
                if (swbase != spr.swb) bad |= 8u;
                spr.vcmp++; if (bad) { spr.vbad++; spr.vbad_mask |= bad; }
            }
            spr.edx = edx; spr.esi = esi; spr.edi = edi; spr.swb = swbase; spr.valid = 1;
        }
        }
        /* 63541d lea eax, [ebx + 0x4] */
        eax = (uint32_t)(ebx + 0x4u);
        /* 635420 mov ecx, 0x4 */
        ecx = 0x4u;
        /* 635425 call 0x781370 */
        CALL(sub_781370, 0x781370u, 0x63542au, 0, 0);
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_63542a;
    
out:
    X86C_EPILOGUE
}
void *sub_634eb0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x634EB0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_634eb0(s, g, SELF, 1); else body_634eb0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_6377e0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_6377e0: COVX(0x6377e0);
        /* 6377e0 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 6377e1 push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 6377e2 mov esi, dword ptr [esp + 0xc] */
        esi = rd32((gp(g, esp) + 0xc));
        /* 6377e6 mov ebx, dword ptr [esi + 0x34] */
        ebx = rd32((gp(g, esi) + 0x34));
        /* 6377e9 cmp byte ptr [ebx + 0x3], 0x0 */
        const uint32_t t2 = (uint32_t)g[(uint32_t)(ebx + 0x3u)];
        const uint32_t t3 = 0x0u;
        /* 6377ed je 0x63789c */
        if ((uint8_t)t2 == (uint8_t)t3) {
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_63789c;
        }
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_6377f3;
        L_63789c: COVX(0x63789c);
        /* 63789c pop esi */
        const uint32_t t4 = rd32(gp(g, esp));
        esp += 4;
        esi = t4;
        /* 63789d pop ebx */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        ebx = t5;
        /* 63789e ret  */
        esp += 4;
        goto out;
        L_6377f3: COVX(0x6377f3);
        /* 6377f3 fld dword ptr [ebx + 0x20] */
        const double t6 = (double)ldf((gp(g, ebx) + 0x20));
        /* 6377f6 push ebp */
        const uint32_t t7 = ebp;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 6377f7 call 0x8287c0 */
        { const double n0_ = t6; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x6377fcu, 1, 0);
        /* 6377fc mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 637802 mov ebp, eax */
        ebp = eax;
        /* 637804 mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 637807 imul ebp, ebp, 0x2c */
        const uint32_t t8 = (uint32_t)(ebp * 0x2cu);
        ebp = t8;
        /* 63780a add ebp, dword ptr [eax] */
        const uint32_t t9 = (uint32_t)(ebp + rd32(gp(g, eax)));
        ebp = t9;
        /* 63780c mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 637811 mov ecx, dword ptr [ebp + 0x4] */
        ecx = rd32((gp(g, ebp) + 0x4));
        /* 637814 mov dword ptr [edx + 0x20], ecx */
        wr32((gp(g, edx) + 0x20), ecx);
        /* 637817 lea edx, [eax + 0x30] */
        edx = (uint32_t)(eax + 0x30u);
        /* 63781a cmp edx, dword ptr [0x2670588] */
        const uint32_t t10 = edx;
        const uint32_t t11 = rd32(g + (uint32_t)(0x2670588u));
        /* 637820 ja 0x637836 */
        if (t10 > t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_637836;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_637822;
        L_637836: COVX(0x637836);
        /* 637836 fld dword ptr [ebx + 0x1c] */
        const double t12 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 637839 sub esp, 0xc */
        const uint32_t t13 = (uint32_t)(esp - 0xcu);
        const uint32_t t14 = esp;
        esp = t13;
        /* 63783c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t12);
        /* 637840 fld dword ptr [ebx + 0x18] */
        const double t15 = (double)ldf((gp(g, ebx) + 0x18));
        /* 637843 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t15);
        /* 637847 fld dword ptr [ebx + 0x14] */
        const double t16 = (double)ldf((gp(g, ebx) + 0x14));
        /* 63784a fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t16);
        /* 63784d call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x637852u, 0, 0);
        /* 637852 mov ebx, dword ptr [ebx + 0xc] */
        ebx = rd32((gp(g, ebx) + 0xc));
        /* 637855 add esp, 0xc */
        const uint32_t t17 = (uint32_t)(esp + 0xcu);
        esp = t17;
        /* 637858 test ebx, ebx */
        const uint32_t t18 = (ebx & ebx);
        /* 63785a je 0x637867 */
        if (t18 == 0) {
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_637867;
        }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_63785c;
        L_637822: COVX(0x637822);
        /* 637822 push edi */
        const uint32_t t19 = edi;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 637823 mov esi, eax */
        esi = eax;
        /* 637825 mov ecx, 0xc */
        ecx = 0xcu;
        /* 63782a mov edi, edx */
        edi = edx;
        /* 63782c mov eax, edx */
        eax = edx;
        /* 63782e rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 637830 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 637835 pop edi */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        edi = t20;
        goto L_637836;
        L_637867: COVX(0x637867);
        /* 637867 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 63786a mov eax, dword ptr [eax + 0x4] */
        eax = rd32((gp(g, eax) + 0x4));
        /* 63786d or dword ptr [0x25f02d8], 0x2400 */
        const uint32_t t21 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x2400u);
        wr32(g + (uint32_t)(0x25f02d8u), t21);
        /* 637877 call 0x4932c0 */
        CALL(sub_4932c0, 0x4932c0u, 0x63787cu, 0, 0);
        /* 63787c mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 637881 and dword ptr [0x25f02d8], 0xffffdbff */
        const uint32_t t22 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffffdbffu);
        wr32(g + (uint32_t)(0x25f02d8u), t22);
        /* 63788b add eax, -0x30 */
        const uint32_t t23 = (uint32_t)(eax + 0xffffffd0u);
        eax = t23;
        /* 63788e pop ebp */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        ebp = t24;
        /* 63788f cmp eax, dword ptr [0x267053c] */
        const uint32_t t25 = eax;
        const uint32_t t26 = rd32(g + (uint32_t)(0x267053cu));
        /* 637895 jb 0x63789c */
        if (t25 < t26) {
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_63789c;
        }
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_637897;
        L_63785c: COVX(0x63785c);
        /* 63785c push ebx */
        const uint32_t t27 = ebx;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 63785d mov ebx, eax */
        ebx = eax;
        /* 63785f call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x637864u, 0, 0);
        /* 637864 add esp, 0x4 */
        const uint32_t t28 = (uint32_t)(esp + 0x4u);
        esp = t28;
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_637867;
        L_637897: COVX(0x637897);
        /* 637897 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_63789c;
    
out:
    X86C_EPILOGUE
}
void *sub_6377e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x6377E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_6377e0(s, g, SELF, 1); else body_6377e0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_4fda30(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_4fda30: COVX(0x4fda30);
        /* 4fda30 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 4fda34 fld dword ptr [0x89e4dc] */
        const double t0 = (double)ldf(g + (uint32_t)(0x89e4dcu));
        /* 4fda3a push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 4fda3b push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 4fda3c mov ebp, dword ptr [eax + 0x34] */
        ebp = rd32((gp(g, eax) + 0x34));
        /* 4fda3f push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 4fda40 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 4fda41 mov edi, dword ptr [eax + 0x38] */
        edi = rd32((gp(g, eax) + 0x38));
        /* 4fda44 push ecx */
        const uint32_t t5 = ecx;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 4fda45 lea ebx, [ebp + 0x14] */
        ebx = (uint32_t)(ebp + 0x14u);
        /* 4fda48 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t0);
        /* 4fda4b push ebx */
        const uint32_t t6 = ebx;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 4fda4c mov dword ptr [esp + 0x1c], edi */
        wr32((gp(g, esp) + 0x1c), edi);
        /* 4fda50 call 0x7983f0 */
        CALL(sub_7983f0, 0x7983f0u, 0x4fda55u, 0, 0);
        /* 4fda55 add esp, 0x8 */
        const uint32_t t7 = (uint32_t)(esp + 0x8u);
        esp = t7;
        /* 4fda58 cmp eax, 0x1 */
        const uint32_t t8 = eax;
        const uint32_t t9 = 0x1u;
        /* 4fda5b je 0x4fdc04 */
        if (t8 == t9) {
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_4fdc04;
        }
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_4fda61;
        L_4fdc04: COVX(0x4fdc04);
        /* 4fdc04 pop edi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        edi = t10;
        /* 4fdc05 pop esi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        esi = t11;
        /* 4fdc06 pop ebp */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        ebp = t12;
        /* 4fdc07 pop ebx */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebx = t13;
        /* 4fdc08 ret  */
        esp += 4;
        goto out;
        L_4fda61: COVX(0x4fda61);
        /* 4fda61 mov eax, 0x8 */
        eax = 0x8u;
        /* 4fda66 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x4fda6bu, 0, 0);
        /* 4fda6b cmp byte ptr [ebp + 0x1], 0x1 */
        const uint32_t t14 = (uint32_t)g[(uint32_t)(ebp + 0x1u)];
        const uint32_t t15 = 0x1u;
        /* 4fda6f jne 0x4fda7f */
        if ((uint8_t)t14 != (uint8_t)t15) {
        fl_z = (uint8_t)t14 == (uint8_t)t15; fl_s = ((int8_t)(uint8_t)(t14 - t15) < 0);
        goto L_4fda7f;
        }
        fl_z = (uint8_t)t14 == (uint8_t)t15; fl_s = ((int8_t)(uint8_t)(t14 - t15) < 0);
        goto L_4fda71;
        L_4fda7f: COVX(0x4fda7f);
        /* 4fda7f mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 4fda85 mov dword ptr [ecx + 0x20], 0x14c2fbc */
        wr32((gp(g, ecx) + 0x20), 0x14c2fbcu);
        goto L_4fda8c;
        L_4fda71: COVX(0x4fda71);
        /* 4fda71 mov eax, dword ptr [0x2670544] */
        eax = rd32(g + (uint32_t)(0x2670544u));
        /* 4fda76 mov dword ptr [eax + 0x20], 0x14c8330 */
        wr32((gp(g, eax) + 0x20), 0x14c8330u);
        /* 4fda7d jmp 0x4fda8c */
        goto L_4fda8c;
        L_4fda8c: COVX(0x4fda8c);
        /* 4fda8c mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4fda92 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 4fda95 cmp eax, dword ptr [0x2670588] */
        const uint32_t t16 = eax;
        const uint32_t t17 = rd32(g + (uint32_t)(0x2670588u));
        /* 4fda9b ja 0x4fdab2 */
        if (t16 > t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_4fdab2;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_4fda9d;
        L_4fdab2: COVX(0x4fdab2);
        /* 4fdab2 fld dword ptr [ebx + 0x8] */
        const double t18 = (double)ldf((gp(g, ebx) + 0x8));
        /* 4fdab5 sub esp, 0xc */
        const uint32_t t19 = (uint32_t)(esp - 0xcu);
        const uint32_t t20 = esp;
        esp = t19;
        /* 4fdab8 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t18);
        /* 4fdabc mov eax, esi */
        eax = esi;
        /* 4fdabe fld dword ptr [ebx + 0x4] */
        const double t21 = (double)ldf((gp(g, ebx) + 0x4));
        /* 4fdac1 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t21);
        /* 4fdac5 fld dword ptr [ebx] */
        const double t22 = (double)ldf(gp(g, ebx));
        /* 4fdac7 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t22);
        /* 4fdaca call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x4fdacfu, 0, 0);
        /* 4fdacf mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 4fdad2 add esp, 0xc */
        const uint32_t t23 = (uint32_t)(esp + 0xcu);
        esp = t23;
        /* 4fdad5 test eax, eax */
        const uint32_t t24 = (eax & eax);
        /* 4fdad7 je 0x4fdae4 */
        if (t24 == 0) {
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_4fdae4;
        }
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_4fdad9;
        L_4fda9d: COVX(0x4fda9d);
        /* 4fda9d mov ecx, 0xc */
        ecx = 0xcu;
        /* 4fdaa2 mov edi, eax */
        edi = eax;
        /* 4fdaa4 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 4fdaa6 mov edi, dword ptr [esp + 0x14] */
        edi = rd32((gp(g, esp) + 0x14));
        /* 4fdaaa mov esi, eax */
        esi = eax;
        /* 4fdaac mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_4fdab2;
        L_4fdae4: COVX(0x4fdae4);
        /* 4fdae4 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 4fdae7 test eax, eax */
        const uint32_t t25 = (eax & eax);
        /* 4fdae9 je 0x4fdaf6 */
        if (t25 == 0) {
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_4fdaf6;
        }
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_4fdaeb;
        L_4fdad9: COVX(0x4fdad9);
        /* 4fdad9 push eax */
        const uint32_t t26 = eax;
        esp -= 4; wr32(gp(g, esp), t26);
        /* 4fdada mov ebx, esi */
        ebx = esi;
        /* 4fdadc call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x4fdae1u, 0, 0);
        /* 4fdae1 add esp, 0x4 */
        const uint32_t t27 = (uint32_t)(esp + 0x4u);
        esp = t27;
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_4fdae4;
        L_4fdaf6: COVX(0x4fdaf6);
        /* 4fdaf6 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 4fdaf9 add eax, 0x4000 */
        const uint32_t t28 = (uint32_t)(eax + 0x4000u);
        eax = t28;
        /* 4fdafe je 0x4fdb0b */
        if (t28 == 0) {
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_4fdb0b;
        }
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_4fdb00;
        L_4fdaeb: COVX(0x4fdaeb);
        /* 4fdaeb push eax */
        const uint32_t t29 = eax;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 4fdaec mov ebx, esi */
        ebx = esi;
        /* 4fdaee call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x4fdaf3u, 0, 0);
        /* 4fdaf3 add esp, 0x4 */
        const uint32_t t30 = (uint32_t)(esp + 0x4u);
        esp = t30;
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_4fdaf6;
        L_4fdb0b: COVX(0x4fdb0b);
        /* 4fdb0b mov al, byte ptr [ebp + 0x1] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(ebp + 0x1u)]) & 0xFFu) << 0);
        /* 4fdb0e cmp al, 0x1 */
        const uint32_t t31 = ((eax >> 0) & 0xFFu);
        const uint32_t t32 = 0x1u;
        /* 4fdb10 jne 0x4fdb25 */
        if ((uint8_t)t31 != (uint8_t)t32) {
        fl_z = (uint8_t)t31 == (uint8_t)t32; fl_s = ((int8_t)(uint8_t)(t31 - t32) < 0);
        goto L_4fdb25;
        }
        fl_z = (uint8_t)t31 == (uint8_t)t32; fl_s = ((int8_t)(uint8_t)(t31 - t32) < 0);
        goto L_4fdb12;
        L_4fdb00: COVX(0x4fdb00);
        /* 4fdb00 push eax */
        const uint32_t t33 = eax;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 4fdb01 mov ebx, esi */
        ebx = esi;
        /* 4fdb03 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x4fdb08u, 0, 0);
        /* 4fdb08 add esp, 0x4 */
        const uint32_t t34 = (uint32_t)(esp + 0x4u);
        esp = t34;
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_4fdb0b;
        L_4fdb25: COVX(0x4fdb25);
        /* 4fdb25 cmp al, 0x3 */
        const uint32_t t35 = ((eax >> 0) & 0xFFu);
        const uint32_t t36 = 0x3u;
        /* 4fdb27 jne 0x4fdb3c */
        if ((uint8_t)t35 != (uint8_t)t36) {
        fl_z = (uint8_t)t35 == (uint8_t)t36; fl_s = ((int8_t)(uint8_t)(t35 - t36) < 0);
        goto L_4fdb3c;
        }
        fl_z = (uint8_t)t35 == (uint8_t)t36; fl_s = ((int8_t)(uint8_t)(t35 - t36) < 0);
        goto L_4fdb29;
        L_4fdb12: COVX(0x4fdb12);
        /* 4fdb12 movzx edx, word ptr [edi + 0x50] */
        edx = rd16z((gp(g, edi) + 0x50));
        /* 4fdb16 push edx */
        const uint32_t t37 = edx;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 4fdb17 push 0x0 */
        const uint32_t t38 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t38);
        /* 4fdb19 push 0x14c9d7c */
        const uint32_t t39 = 0x14c9d7cu;
        esp -= 4; wr32(gp(g, esp), t39);
        /* 4fdb1e mov eax, 0x148ffcc */
        eax = 0x148ffccu;
        /* 4fdb23 jmp 0x4fdb64 */
        goto L_4fdb64;
        L_4fdb3c: COVX(0x4fdb3c);
        /* 4fdb3c cmp al, 0x4 */
        const uint32_t t40 = ((eax >> 0) & 0xFFu);
        const uint32_t t41 = 0x4u;
        /* 4fdb3e jne 0x4fdb53 */
        if ((uint8_t)t40 != (uint8_t)t41) {
        fl_z = (uint8_t)t40 == (uint8_t)t41; fl_s = ((int8_t)(uint8_t)(t40 - t41) < 0);
        goto L_4fdb53;
        }
        fl_z = (uint8_t)t40 == (uint8_t)t41; fl_s = ((int8_t)(uint8_t)(t40 - t41) < 0);
        goto L_4fdb40;
        L_4fdb29: COVX(0x4fdb29);
        /* 4fdb29 movzx eax, word ptr [edi + 0x50] */
        eax = rd16z((gp(g, edi) + 0x50));
        /* 4fdb2d push eax */
        const uint32_t t42 = eax;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 4fdb2e push 0x0 */
        const uint32_t t43 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 4fdb30 push 0x14c656c */
        const uint32_t t44 = 0x14c656cu;
        esp -= 4; wr32(gp(g, esp), t44);
        /* 4fdb35 mov eax, 0x148b5c4 */
        eax = 0x148b5c4u;
        /* 4fdb3a jmp 0x4fdb64 */
        goto L_4fdb64;
        L_4fdb64: COVX(0x4fdb64);
        /* 4fdb64 call 0x795d60 */
        CALL(sub_795d60, 0x795d60u, 0x4fdb69u, 0, 0);
        /* 4fdb69 fld dword ptr [edi + 0x1e0] */
        const double t45 = (double)ldf((gp(g, edi) + 0x1e0));
        /* 4fdb6f add esp, 0xc */
        const uint32_t t46 = (uint32_t)(esp + 0xcu);
        esp = t46;
        /* 4fdb72 cmp byte ptr [edi + 0x1f0], 0x2 */
        const uint32_t t47 = (uint32_t)g[(uint32_t)(edi + 0x1f0u)];
        const uint32_t t48 = 0x2u;
        /* 4fdb79 je 0x4fdba3 */
        if ((uint8_t)t47 == (uint8_t)t48) {
        { const double n0_ = t45; x[0] = n0_; }
        fl_z = (uint8_t)t47 == (uint8_t)t48; fl_s = ((int8_t)(uint8_t)(t47 - t48) < 0);
        goto L_4fdba3;
        }
        { const double n0_ = t45; x[0] = n0_; }
        fl_z = (uint8_t)t47 == (uint8_t)t48; fl_s = ((int8_t)(uint8_t)(t47 - t48) < 0);
        goto L_4fdb7b;
        L_4fdb53: COVX(0x4fdb53);
        /* 4fdb53 movzx edx, word ptr [edi + 0x50] */
        edx = rd16z((gp(g, edi) + 0x50));
        /* 4fdb57 push edx */
        const uint32_t t49 = edx;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 4fdb58 push 0x0 */
        const uint32_t t50 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 4fdb5a push 0x14c4794 */
        const uint32_t t51 = 0x14c4794u;
        esp -= 4; wr32(gp(g, esp), t51);
        /* 4fdb5f mov eax, 0x1489e84 */
        eax = 0x1489e84u;
        goto L_4fdb64;
        L_4fdb40: COVX(0x4fdb40);
        /* 4fdb40 movzx ecx, word ptr [edi + 0x50] */
        ecx = rd16z((gp(g, edi) + 0x50));
        /* 4fdb44 push ecx */
        const uint32_t t52 = ecx;
        esp -= 4; wr32(gp(g, esp), t52);
        /* 4fdb45 push 0x0 */
        const uint32_t t53 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t53);
        /* 4fdb47 push 0x14c817c */
        const uint32_t t54 = 0x14c817cu;
        esp -= 4; wr32(gp(g, esp), t54);
        /* 4fdb4c mov eax, 0x148be64 */
        eax = 0x148be64u;
        /* 4fdb51 jmp 0x4fdb64 */
        goto L_4fdb64;
        L_4fdba3: COVX(0x4fdba3);
        /* 4fdba3 mov eax, dword ptr [edi + 0x1fc] */
        eax = rd32((gp(g, edi) + 0x1fc));
        /* 4fdba9 push 0x42e660 */
        const uint32_t t55 = 0x42e660u;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 4fdbae push ecx */
        const uint32_t t56 = ecx;
        esp -= 4; wr32(gp(g, esp), t56);
        /* 4fdbaf fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 4fdbb2 lea esi, [edi + 0x200] */
        esi = (uint32_t)(edi + 0x200u);
        /* 4fdbb8 push eax */
        const uint32_t t57 = eax;
        esp -= 4; wr32(gp(g, esp), t57);
        /* 4fdbb9 call 0x782320 */
        CALL(sub_782320, 0x782320u, 0x4fdbbeu, 0, 0);
        /* 4fdbbe add esp, 0xc */
        const uint32_t t58 = (uint32_t)(esp + 0xcu);
        esp = t58;
        fl_z = t58 == 0; fl_s = ((int32_t)t58 < 0);
        goto L_4fdbc1;
        L_4fdb7b: COVX(0x4fdb7b);
        /* 4fdb7b movsx eax, byte ptr [edi + 0x1f2] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(edi + 0x1f2u)];
        /* 4fdb82 mov edx, dword ptr [edi + 0x1fc] */
        edx = rd32((gp(g, edi) + 0x1fc));
        /* 4fdb88 push ecx */
        const uint32_t t59 = ecx;
        esp -= 4; wr32(gp(g, esp), t59);
        /* 4fdb89 mov ecx, dword ptr [edi + 0x1f8] */
        ecx = rd32((gp(g, edi) + 0x1f8));
        /* 4fdb8f shl eax, 0x4 */
        const uint32_t t60 = (uint32_t)(eax << 4);
        eax = t60;
        /* 4fdb92 mov ecx, dword ptr [eax + ecx] */
        ecx = rd32(g + (uint32_t)(eax + ecx));
        /* 4fdb95 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 4fdb98 push edx */
        const uint32_t t61 = edx;
        esp -= 4; wr32(gp(g, esp), t61);
        /* 4fdb99 call 0x780870 */
        CALL(sub_780870, 0x780870u, 0x4fdb9eu, 0, 0);
        /* 4fdb9e add esp, 0x8 */
        const uint32_t t62 = (uint32_t)(esp + 0x8u);
        esp = t62;
        /* 4fdba1 jmp 0x4fdbc1 */
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_4fdbc1;
        L_4fdbc1: COVX(0x4fdbc1);
        /* 4fdbc1 fld dword ptr [0x8af004] */
        const double t63 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4fdbc7 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4fdbcc fst dword ptr [0x25effd0] */
        stf(g + (uint32_t)(0x25effd0u), (float)t63);
        /* 4fdbd2 add eax, -0x30 */
        const uint32_t t64 = (uint32_t)(eax + 0xffffffd0u);
        eax = t64;
        /* 4fdbd5 fst dword ptr [0x25effd4] */
        stf(g + (uint32_t)(0x25effd4u), (float)t63);
        /* 4fdbdb fst dword ptr [0x25effd8] */
        stf(g + (uint32_t)(0x25effd8u), (float)t63);
        /* 4fdbe1 fstp dword ptr [0x25effdc] */
        stf(g + (uint32_t)(0x25effdcu), (float)t63);
        /* 4fdbe7 cmp eax, dword ptr [0x267053c] */
        const uint32_t t65 = eax;
        const uint32_t t66 = rd32(g + (uint32_t)(0x267053cu));
        /* 4fdbed jb 0x4fdbf4 */
        if (t65 < t66) {
        fl_z = (uint32_t)t65 == (uint32_t)t66; fl_s = ((int32_t)(uint32_t)(t65 - t66) < 0);
        goto L_4fdbf4;
        }
        fl_z = (uint32_t)t65 == (uint32_t)t66; fl_s = ((int32_t)(uint32_t)(t65 - t66) < 0);
        goto L_4fdbef;
        L_4fdbf4: COVX(0x4fdbf4);
        /* 4fdbf4 movsx eax, byte ptr [0x1de4400] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4400u)];
        /* 4fdbfb pop edi */
        const uint32_t t67 = rd32(gp(g, esp));
        esp += 4;
        edi = t67;
        /* 4fdbfc pop esi */
        const uint32_t t68 = rd32(gp(g, esp));
        esp += 4;
        esi = t68;
        /* 4fdbfd pop ebp */
        const uint32_t t69 = rd32(gp(g, esp));
        esp += 4;
        ebp = t69;
        /* 4fdbfe pop ebx */
        const uint32_t t70 = rd32(gp(g, esp));
        esp += 4;
        ebx = t70;
        /* 4fdbff jmp 0x487060 */
        goto L_487060;
        L_4fdbef: COVX(0x4fdbef);
        /* 4fdbef mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_4fdbf4;
        L_487060: COVX(0x487060);
        /* 487060 sub esp, 0x1c */
        const uint32_t t71 = (uint32_t)(esp - 0x1cu);
        const uint32_t t72 = esp;
        esp = t71;
        /* 487063 push esi */
        const uint32_t t73 = esi;
        esp -= 4; wr32(gp(g, esp), t73);
        /* 487064 push edi */
        const uint32_t t74 = edi;
        esp -= 4; wr32(gp(g, esp), t74);
        /* 487065 lea edi, [eax + 2*eax] */
        edi = (uint32_t)(eax + 2*eax);
        /* 487068 mov esi, eax */
        esi = eax;
        /* 48706a shl edi, 0x4 */
        const uint32_t t75 = (uint32_t)(edi << 4);
        edi = t75;
        /* 48706d shl esi, 0x5 */
        const uint32_t t76 = (uint32_t)(esi << 5);
        esi = t76;
        /* 487070 add edi, 0x1de4420 */
        const uint32_t t77 = (uint32_t)(edi + 0x1de4420u);
        edi = t77;
        /* 487076 add esi, 0x1de4280 */
        const uint32_t t78 = (uint32_t)(esi + 0x1de4280u);
        esi = t78;
        /* 48707c sub esp, 0xc */
        const uint32_t t79 = (uint32_t)(esp - 0xcu);
        const uint32_t t80 = esp;
        esp = t79;
        /* 48707f test byte ptr [edi + 0x24], 0x1 */
        const uint32_t t81 = ((uint32_t)g[(uint32_t)(edi + 0x24u)] & 0x1u);
        /* 487083 je 0x4870c8 */
        if (t81 == 0) {
        fl_z = t81 == 0; fl_s = ((int8_t)t81 < 0);
        goto L_4870c8;
        }
        fl_z = t81 == 0; fl_s = ((int8_t)t81 < 0);
        goto L_487085;
        L_4870c8: COVX(0x4870c8);
        /* 4870c8 fld dword ptr [esi] */
        const double t82 = (double)ldf(gp(g, esi));
        /* 4870ca fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t82);
        /* 4870ce fld dword ptr [esi + 0x4] */
        const double t83 = (double)ldf((gp(g, esi) + 0x4));
        /* 4870d1 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t83);
        /* 4870d5 fld dword ptr [esi + 0x8] */
        const double t84 = (double)ldf((gp(g, esi) + 0x8));
        /* 4870d8 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t84);
        /* 4870dc fld dword ptr [esi + 0x1c] */
        const double t85 = (double)ldf((gp(g, esi) + 0x1c));
        /* 4870df fmul dword ptr [esi + 0x10] */
        const double t86 = R(t85 * (double)ldf((gp(g, esi) + 0x10)));
        /* 4870e2 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t86);
        /* 4870e6 fld dword ptr [esp + 0x14] */
        const double t87 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870ea fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t87);
        /* 4870ee fld dword ptr [esi + 0x10] */
        const double t88 = (double)ldf((gp(g, esi) + 0x10));
        /* 4870f1 fmul dword ptr [esi + 0x18] */
        const double t89 = R(t88 * (double)ldf((gp(g, esi) + 0x18)));
        /* 4870f4 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t89);
        /* 4870f8 fld dword ptr [esp + 0x14] */
        const double t90 = (double)ldf((gp(g, esp) + 0x14));
        /* 4870fc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t90);
        /* 487100 fld dword ptr [esi + 0x14] */
        const double t91 = (double)ldf((gp(g, esi) + 0x14));
        /* 487103 fmul dword ptr [esi + 0x10] */
        const double t92 = R(t91 * (double)ldf((gp(g, esi) + 0x10)));
        /* 487106 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t92);
        /* 48710a fld dword ptr [esp + 0x14] */
        const double t93 = (double)ldf((gp(g, esp) + 0x14));
        /* 48710e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t93);
        /* 487111 call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x487116u, 0, 0);
        /* 487116 fld dword ptr [esi + 0x1c] */
        const double t94 = (double)ldf((gp(g, esi) + 0x1c));
        /* 487119 fmul dword ptr [esi + 0xc] */
        const double t95 = R(t94 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48711c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t95);
        /* 487120 fld dword ptr [esp + 0x14] */
        const double t96 = (double)ldf((gp(g, esp) + 0x14));
        /* 487124 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t96);
        /* 487128 fld dword ptr [esi + 0x18] */
        const double t97 = (double)ldf((gp(g, esi) + 0x18));
        /* 48712b fmul dword ptr [esi + 0xc] */
        const double t98 = R(t97 * (double)ldf((gp(g, esi) + 0xc)));
        /* 48712e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t98);
        /* 487132 fld dword ptr [esp + 0x14] */
        const double t99 = (double)ldf((gp(g, esp) + 0x14));
        /* 487136 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t99);
        /* 48713a fld dword ptr [esi + 0x14] */
        const double t100 = (double)ldf((gp(g, esi) + 0x14));
        /* 48713d fmul dword ptr [esi + 0xc] */
        const double t101 = R(t100 * (double)ldf((gp(g, esi) + 0xc)));
        /* 487140 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t101);
        /* 487144 fld dword ptr [esp + 0x14] */
        const double t102 = (double)ldf((gp(g, esp) + 0x14));
        { const double n0_ = t102; x[0] = n0_; }
        goto L_487148;
        L_487085: COVX(0x487085);
        /* 487085 fld dword ptr [edi] */
        const double t103 = (double)ldf(gp(g, edi));
        /* 487087 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t103);
        /* 48708b fld dword ptr [edi + 0x4] */
        const double t104 = (double)ldf((gp(g, edi) + 0x4));
        /* 48708e fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t104);
        /* 487092 fld dword ptr [edi + 0x8] */
        const double t105 = (double)ldf((gp(g, edi) + 0x8));
        /* 487095 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t105);
        /* 487099 fld dword ptr [edi + 0x20] */
        const double t106 = (double)ldf((gp(g, edi) + 0x20));
        /* 48709c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t106);
        /* 4870a0 fld dword ptr [edi + 0x1c] */
        const double t107 = (double)ldf((gp(g, edi) + 0x1c));
        /* 4870a3 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t107);
        /* 4870a7 fld dword ptr [edi + 0x18] */
        const double t108 = (double)ldf((gp(g, edi) + 0x18));
        /* 4870aa fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t108);
        /* 4870ad call 0x42a8b0 */
        CALL(sub_42a8b0, 0x42a8b0u, 0x4870b2u, 0, 0);
        /* 4870b2 fld dword ptr [edi + 0x14] */
        const double t109 = (double)ldf((gp(g, edi) + 0x14));
        /* 4870b5 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t109);
        /* 4870b9 fld dword ptr [edi + 0x10] */
        const double t110 = (double)ldf((gp(g, edi) + 0x10));
        /* 4870bc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t110);
        /* 4870c0 fld dword ptr [edi + 0xc] */
        const double t111 = (double)ldf((gp(g, edi) + 0xc));
        /* 4870c3 jmp 0x487148 */
        { const double n0_ = t111; x[0] = n0_; }
        goto L_487148;
        L_487148: COVX(0x487148);
        /* 487148 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 48714b push 0x0 */
        const uint32_t t112 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t112);
        /* 48714d call 0x42a950 */
        CALL(sub_42a950, 0x42a950u, 0x487152u, 0, 0);
        /* 487152 fld dword ptr [0x8af004] */
        const double t113 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 487158 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48715d fst dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)t113);
        /* 487160 add esp, 0x10 */
        const uint32_t t114 = (uint32_t)(esp + 0x10u);
        esp = t114;
        /* 487163 fst dword ptr [eax + 0x2c] */
        stf((gp(g, eax) + 0x2c), (float)t113);
        /* 487166 fld1  */
        /* 487168 fstp dword ptr [eax + 0x30] */
        stf((gp(g, eax) + 0x30), (float)1.0);
        /* 48716b fld dword ptr [0x104dd30] */
        const double t115 = (double)ldf(g + (uint32_t)(0x104dd30u));
        /* 487171 fstp dword ptr [eax + 0x38] */
        stf((gp(g, eax) + 0x38), (float)t115);
        /* 487174 fstp dword ptr [eax + 0x3c] */
        stf((gp(g, eax) + 0x3c), (float)t113);
        /* 487177 fld dword ptr [0xc64b44] */
        const double t116 = (double)ldf(g + (uint32_t)(0xc64b44u));
        /* 48717d fstp dword ptr [eax + 0x40] */
        stf((gp(g, eax) + 0x40), (float)t116);
        /* 487180 fld dword ptr [0x1196584] */
        const double t117 = (double)ldf(g + (uint32_t)(0x1196584u));
        /* 487186 fstp dword ptr [eax + 0x34] */
        stf((gp(g, eax) + 0x34), (float)t117);
        /* 487189 mov al, -0x1 */
        eax = (eax & ~(0xFFu << 0)) | (((0xffffffffu) & 0xFFu) << 0);
        /* 48718b mov byte ptr [esp + 0x8], al */
        g[(uint32_t)(esp + 0x8u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48718f mov byte ptr [esp + 0x9], al */
        g[(uint32_t)(esp + 0x9u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487193 mov byte ptr [esp + 0xa], al */
        g[(uint32_t)(esp + 0xau)] = (u8)(((eax >> 0) & 0xFFu));
        /* 487197 mov byte ptr [esp + 0xb], al */
        g[(uint32_t)(esp + 0xbu)] = (u8)(((eax >> 0) & 0xFFu));
        /* 48719b mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 48719f push eax */
        const uint32_t t118 = eax;
        esp -= 4; wr32(gp(g, esp), t118);
        /* 4871a0 mov eax, 0x1 */
        eax = 0x1u;
        /* 4871a5 call 0x41f4e0 */
        CALL(sub_41f4e0, 0x41f4e0u, 0x4871aau, 0, 0);
        /* 4871aa mov ecx, dword ptr [0x174b468] */
        ecx = rd32(g + (uint32_t)(0x174b468u));
        /* 4871b0 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4871b6 or dword ptr [0x26702e0], ecx */
        const uint32_t t119 = (uint32_t)(rd32(g + (uint32_t)(0x26702e0u)) | ecx);
        wr32(g + (uint32_t)(0x26702e0u), t119);
        /* 4871bc add esp, 0x4 */
        const uint32_t t120 = (uint32_t)(esp + 0x4u);
        esp = t120;
        /* 4871bf lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 4871c3 lea eax, [esp + 0xc] */
        eax = (uint32_t)(esp + 0xcu);
        /* 4871c7 mov ecx, esi */
        ecx = esi;
        /* 4871c9 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x4871ceu, 0, 0);
        /* 4871ce fld dword ptr [0x2670534] */
        const double t121 = (double)ldf(g + (uint32_t)(0x2670534u));
        /* 4871d4 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 4871d9 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t121);
        /* 4871dd fld dword ptr [esp + 0x18] */
        const double t122 = (double)ldf((gp(g, esp) + 0x18));
        /* 4871e1 lea edx, [esp + 0xc] */
        edx = (uint32_t)(esp + 0xcu);
        /* 4871e5 fchs  */
        const double t123 = -t122;
        /* 4871e7 push 0x0 */
        const uint32_t t124 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t124);
        /* 4871e9 fld dword ptr [esp + 0xc] */
        const double t125 = (double)ldf((gp(g, esp) + 0xc));
        /* 4871ed mov ecx, edx */
        ecx = edx;
        /* 4871ef fld st(0) */
        /* 4871f1 fmulp st(2), st */
        const double t126 = R(t123 * t125);
        /* 4871f3 fxch st(1) */
        /* 4871f5 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t126);
        /* 4871f7 fld dword ptr [esp + 0x20] */
        const double t127 = (double)ldf((gp(g, esp) + 0x20));
        /* 4871fb fchs  */
        const double t128 = -t127;
        /* 4871fd fmul st, st(1) */
        const double t129 = R(t128 * t125);
        /* 4871ff fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t129);
        /* 487202 fld dword ptr [esp + 0x24] */
        const double t130 = (double)ldf((gp(g, esp) + 0x24));
        /* 487206 fchs  */
        const double t131 = -t130;
        /* 487208 fmulp st(1), st */
        const double t132 = R(t125 * t131);
        /* 48720a fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t132);
        /* 48720d mov eax, esi */
        eax = esi;
        /* 48720f fld dword ptr [esp + 0x10] */
        const double t133 = (double)ldf((gp(g, esp) + 0x10));
        /* 487213 fld qword ptr [0x9063f0] */
        const double t134 = ldd(g + (uint32_t)(0x9063f0u));
        /* 487219 fmul st(1), st */
        const double t135 = R(t133 * t134);
        /* 48721b fxch st(1) */
        /* 48721d fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t135);
        /* 487221 fld dword ptr [esp + 0x14] */
        const double t136 = (double)ldf((gp(g, esp) + 0x14));
        /* 487225 fmul st, st(1) */
        const double t137 = R(t136 * t134);
        /* 487227 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t137);
        /* 48722b fmul dword ptr [esp + 0x18] */
        const double t138 = R(t134 * (double)ldf((gp(g, esp) + 0x18)));
        /* 48722f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t138);
        /* 487233 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x487238u, 0, 0);
        /* 487238 mov eax, dword ptr [0x25f0120] */
        eax = rd32(g + (uint32_t)(0x25f0120u));
        /* 48723d fld dword ptr [esp + 0x10] */
        const double t139 = (double)ldf((gp(g, esp) + 0x10));
        /* 487241 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t139);
        /* 487243 add esp, 0x4 */
        const uint32_t t140 = (uint32_t)(esp + 0x4u);
        esp = t140;
        /* 487246 fld dword ptr [esp + 0x10] */
        const double t141 = (double)ldf((gp(g, esp) + 0x10));
        /* 48724a fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t141);
        /* 48724d fld dword ptr [esp + 0x14] */
        const double t142 = (double)ldf((gp(g, esp) + 0x14));
        /* 487251 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t142);
        /* 487254 xor eax, eax */
        eax = 0u;
        /* 487256 pop edi */
        const uint32_t t143 = rd32(gp(g, esp));
        esp += 4;
        edi = t143;
        /* 487257 pop esi */
        const uint32_t t144 = rd32(gp(g, esp));
        esp += 4;
        esi = t144;
        /* 487258 add esp, 0x1c */
        const uint32_t t145 = (uint32_t)(esp + 0x1cu);
        esp = t145;
        /* 48725b jmp 0x42aa60 */
        fl_z = t145 == 0; fl_s = ((int32_t)t145 < 0);
        goto L_42aa60;
        L_42aa60: COVX(0x42aa60);
        /* 42aa60 mov edx, dword ptr [4*eax + 0x174b468] */
        edx = rd32(g + (uint32_t)(4*eax + 0x174b468u));
        /* 42aa67 shl eax, 0x6 */
        const uint32_t t146 = (uint32_t)(eax << 6);
        eax = t146;
        /* 42aa6a mov eax, dword ptr [eax + 0x25f0120] */
        eax = rd32((gp(g, eax) + 0x25f0120));
        /* 42aa70 or ecx, -0x1 */
        const uint32_t t147 = (uint32_t)(ecx | 0xffffffffu);
        ecx = t147;
        /* 42aa73 cmp edx, 0x1 */
        const uint32_t t148 = edx;
        const uint32_t t149 = 0x1u;
        /* 42aa76 jne 0x42aa7f */
        if (t148 != t149) {
        fl_z = (uint32_t)t148 == (uint32_t)t149; fl_s = ((int32_t)(uint32_t)(t148 - t149) < 0);
        goto L_42aa7f;
        }
        fl_z = (uint32_t)t148 == (uint32_t)t149; fl_s = ((int32_t)(uint32_t)(t148 - t149) < 0);
        goto L_42aa78;
        L_42aa7f: COVX(0x42aa7f);
        /* 42aa7f cmp edx, 0x2 */
        const uint32_t t150 = edx;
        const uint32_t t151 = 0x2u;
        /* 42aa82 jne 0x42aa8c */
        if (t150 != t151) {
        fl_z = (uint32_t)t150 == (uint32_t)t151; fl_s = ((int32_t)(uint32_t)(t150 - t151) < 0);
        goto L_42aa8c;
        }
        fl_z = (uint32_t)t150 == (uint32_t)t151; fl_s = ((int32_t)(uint32_t)(t150 - t151) < 0);
        goto L_42aa84;
        L_42aa78: COVX(0x42aa78);
        /* 42aa78 xor ecx, ecx */
        ecx = 0u;
        /* 42aa7a jmp 0x4240d0 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4240d0;
        L_42aa8c: COVX(0x42aa8c);
        /* 42aa8c cmp edx, 0x4 */
        const uint32_t t152 = edx;
        const uint32_t t153 = 0x4u;
        /* 42aa8f jne 0x42aa99 */
        if (t152 != t153) {
        fl_z = (uint32_t)t152 == (uint32_t)t153; fl_s = ((int32_t)(uint32_t)(t152 - t153) < 0);
        goto L_42aa99;
        }
        fl_z = (uint32_t)t152 == (uint32_t)t153; fl_s = ((int32_t)(uint32_t)(t152 - t153) < 0);
        goto L_42aa91;
        L_42aa84: COVX(0x42aa84);
        /* 42aa84 lea ecx, [edx - 0x1] */
        ecx = (uint32_t)(edx + 0xffffffffu);
        /* 42aa87 jmp 0x4240d0 */
        goto L_4240d0;
        L_4240d0: COVX(0x4240d0);
        if (&sa2v_d3d9_set_light_4240d0 && __builtin_expect(sa2v_d3d9_set_light_4240d0(g, ecx, eax), 1)) { eax = 0u; esp += 4; goto out; }
        /* 4240d0 push esi */
        const uint32_t t154 = esi;
        esp -= 4; wr32(gp(g, esp), t154);
        /* 4240d1 mov esi, ecx */
        esi = ecx;
        /* 4240d3 mov ecx, dword ptr [0x1a557bc] */
        ecx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 4240d9 push edi */
        const uint32_t t155 = edi;
        esp -= 4; wr32(gp(g, esp), t155);
        /* 4240da mov edi, eax */
        edi = eax;
        /* 4240dc mov eax, esi */
        eax = esi;
        /* 4240de shl eax, 0x4 */
        const uint32_t t156 = (uint32_t)(eax << 4);
        eax = t156;
        /* 4240e1 add eax, esi */
        const uint32_t t157 = (uint32_t)(eax + esi);
        eax = t157;
        /* 4240e3 lea eax, [ecx + 4*eax + 0x38] */
        eax = (uint32_t)(ecx + 4*eax + 0x38u);
        /* 4240e7 mov ecx, edi */
        ecx = edi;
        /* 4240e9 call 0x424170 */
        CALL(sub_424170, 0x424170u, 0x4240eeu, 0, 0);
        /* 4240ee mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 4240f4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4240f6 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 4240fc push edi */
        const uint32_t t158 = edi;
        esp -= 4; wr32(gp(g, esp), t158);
        /* 4240fd lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 424100 push eax */
        const uint32_t t159 = eax;
        esp -= 4; wr32(gp(g, esp), t159);
        /* 424101 push 0x0 */
        const uint32_t t160 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t160);
        /* 424103 call edx */
        const uint32_t t161 = edx;
        CALLI(t161, 0x424105u, 0, 0);
        /* 424105 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42410b mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 42410d mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424113 lea edx, [edi + 0xc] */
        edx = (uint32_t)(edi + 0xcu);
        /* 424116 push edx */
        const uint32_t t162 = edx;
        esp -= 4; wr32(gp(g, esp), t162);
        /* 424117 lea edx, [esi + 0x18] */
        edx = (uint32_t)(esi + 0x18u);
        /* 42411a push edx */
        const uint32_t t163 = edx;
        esp -= 4; wr32(gp(g, esp), t163);
        /* 42411b push 0x0 */
        const uint32_t t164 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t164);
        /* 42411d call eax */
        const uint32_t t165 = eax;
        CALLI(t165, 0x42411fu, 0, 0);
        /* 42411f mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424125 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 424127 mov edx, dword ptr [edx + 0xf4] */
        edx = rd32((gp(g, edx) + 0xf4));
        /* 42412d lea eax, [edi + 0x18] */
        eax = (uint32_t)(edi + 0x18u);
        /* 424130 push eax */
        const uint32_t t166 = eax;
        esp -= 4; wr32(gp(g, esp), t166);
        /* 424131 lea eax, [esi + 0x1c] */
        eax = (uint32_t)(esi + 0x1cu);
        /* 424134 push eax */
        const uint32_t t167 = eax;
        esp -= 4; wr32(gp(g, esp), t167);
        /* 424135 push 0x0 */
        const uint32_t t168 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t168);
        /* 424137 call edx */
        const uint32_t t169 = edx;
        CALLI(t169, 0x424139u, 0, 0);
        /* 424139 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 42413f mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 424141 mov eax, dword ptr [eax + 0xf4] */
        eax = rd32((gp(g, eax) + 0xf4));
        /* 424147 lea edx, [edi + 0x28] */
        edx = (uint32_t)(edi + 0x28u);
        /* 42414a push edx */
        const uint32_t t170 = edx;
        esp -= 4; wr32(gp(g, esp), t170);
        /* 42414b lea edx, [esi + 0x20] */
        edx = (uint32_t)(esi + 0x20u);
        /* 42414e push edx */
        const uint32_t t171 = edx;
        esp -= 4; wr32(gp(g, esp), t171);
        /* 42414f push 0x0 */
        const uint32_t t172 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t172);
        /* 424151 call eax */
        const uint32_t t173 = eax;
        CALLI(t173, 0x424153u, 0, 0);
        /* 424153 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 424159 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 42415b mov eax, dword ptr [edx + 0xf4] */
        eax = rd32((gp(g, edx) + 0xf4));
        /* 424161 add edi, 0x38 */
        const uint32_t t174 = (uint32_t)(edi + 0x38u);
        edi = t174;
        /* 424164 push edi */
        const uint32_t t175 = edi;
        esp -= 4; wr32(gp(g, esp), t175);
        /* 424165 add esi, 0x24 */
        const uint32_t t176 = (uint32_t)(esi + 0x24u);
        esi = t176;
        /* 424168 push esi */
        const uint32_t t177 = esi;
        esp -= 4; wr32(gp(g, esp), t177);
        /* 424169 push 0x0 */
        const uint32_t t178 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t178);
        /* 42416b call eax */
        const uint32_t t179 = eax;
        CALLI(t179, 0x42416du, 0, 0);
        /* 42416d pop edi */
        const uint32_t t180 = rd32(gp(g, esp));
        esp += 4;
        edi = t180;
        /* 42416e pop esi */
        const uint32_t t181 = rd32(gp(g, esp));
        esp += 4;
        esi = t181;
        /* 42416f ret  */
        esp += 4;
        goto out;
        L_42aa99: COVX(0x42aa99);
        /* 42aa99 cmp edx, 0x8 */
        const uint32_t t182 = edx;
        const uint32_t t183 = 0x8u;
        /* 42aa9c jne 0x42aaa1 */
        if (t182 != t183) {
        fl_z = (uint32_t)t182 == (uint32_t)t183; fl_s = ((int32_t)(uint32_t)(t182 - t183) < 0);
        goto L_42aaa1;
        }
        fl_z = (uint32_t)t182 == (uint32_t)t183; fl_s = ((int32_t)(uint32_t)(t182 - t183) < 0);
        goto L_42aa9e;
        L_42aa91: COVX(0x42aa91);
        /* 42aa91 lea ecx, [edx - 0x2] */
        ecx = (uint32_t)(edx + 0xfffffffeu);
        /* 42aa94 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aaa1: COVX(0x42aaa1);
        /* 42aaa1 jmp 0x4240d0 */
        goto L_4240d0;
        L_42aa9e: COVX(0x42aa9e);
        /* 42aa9e lea ecx, [edx - 0x5] */
        ecx = (uint32_t)(edx + 0xfffffffbu);
        goto L_42aaa1;
    
out:
    X86C_EPILOGUE
}
void *sub_4fda30(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4FDA30U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_4fda30(s, g, SELF, 1); else body_4fda30(s, g, SELF, 0);
    return memory;
}
int sa2v_ow_sub_pre(const uint8_t *g, uint32_t id, uint32_t cb, uint32_t sig) __attribute__((weak));
void sa2v_ow_sub_post(const uint8_t *g) __attribute__((weak));
static inline __attribute__((always_inline)) void body_637e40(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    int ow_sub_637 = 0;
        L_637e40: COVX(0x637e40);
        /* 637e40 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 637e41 mov ebp, esp */
        ebp = esp;
        /* 637e43 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 637e46 sub esp, 0xc */
        const uint32_t t2 = (uint32_t)(esp - 0xcu);
        const uint32_t t3 = esp;
        esp = t2;
        /* 637e49 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 637e4a push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 637e4b push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 637e4c mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 637e4f mov esi, dword ptr [edi + 0x34] */
        esi = rd32((gp(g, edi) + 0x34));
        /* 637e52 mov eax, dword ptr [esi + 0x28] */
        eax = rd32((gp(g, esi) + 0x28));
        /* 637e55 mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 637e59 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 637e5e lea ebx, [eax + 0x30] */
        ebx = (uint32_t)(eax + 0x30u);
        /* 637e61 cmp ebx, dword ptr [0x2670588] */
        const uint32_t t7 = ebx;
        const uint32_t t8 = rd32(g + (uint32_t)(0x2670588u));
        /* 637e67 ja 0x637e7c */
        if (t7 > t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_637e7c;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_637e69;
        L_637e7c: COVX(0x637e7c);
        /* 637e7c fld dword ptr [esi + 0x1c] */
        const double t9 = (double)ldf((gp(g, esi) + 0x1c));
        /* 637e7f sub esp, 0xc */
        const uint32_t t10 = (uint32_t)(esp - 0xcu);
        const uint32_t t11 = esp;
        esp = t10;
        /* 637e82 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t9);
        /* 637e86 fld dword ptr [esi + 0x18] */
        const double t12 = (double)ldf((gp(g, esi) + 0x18));
        /* 637e89 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t12);
        /* 637e8d fld dword ptr [esi + 0x14] */
        const double t13 = (double)ldf((gp(g, esi) + 0x14));
        /* 637e90 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t13);
        /* 637e93 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x637e98u, 0, 0);
        /* 637e98 mov esi, dword ptr [esi + 0xc] */
        esi = rd32((gp(g, esi) + 0xc));
        /* 637e9b add esp, 0xc */
        const uint32_t t14 = (uint32_t)(esp + 0xcu);
        esp = t14;
        /* 637e9e test esi, esi */
        const uint32_t t15 = (esi & esi);
        /* 637ea0 je 0x637ead */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_637ead;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_637ea2;
        L_637e69: COVX(0x637e69);
        /* 637e69 push 0x30 */
        const uint32_t t16 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 637e6b push eax */
        const uint32_t t17 = eax;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 637e6c push ebx */
        const uint32_t t18 = ebx;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 637e6d call 0x7a62f0 */
        CALL(sub_7a62f0, 0x7a62f0u, 0x637e72u, 0, 0);
        /* 637e72 mov eax, ebx */
        eax = ebx;
        /* 637e74 add esp, 0xc */
        const uint32_t t19 = (uint32_t)(esp + 0xcu);
        esp = t19;
        /* 637e77 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_637e7c;
        L_637ead: COVX(0x637ead);
        /* 637ead mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 637eb3 mov dword ptr [ecx + 0x20], 0xe76a60 */
        wr32((gp(g, ecx) + 0x20), 0xe76a60u);
        ow_sub_637 = 0;
        if (sa2v_ow_sub_pre) {
            const uint32_t ow_d1 = rd32(gp(g, edi) + 0x34);
            uint32_t ow_sig = rd32(g + 0xe77994u);
            if (ow_d1) {
                ow_sig ^= rd32(gp(g, ow_d1) + 0x0cu) * 2654435761u;
                ow_sig ^= rd32(gp(g, ow_d1) + 0x14u) * 2246822519u;
                ow_sig ^= rd32(gp(g, ow_d1) + 0x18u) * 3266489917u;
                ow_sig ^= rd32(gp(g, ow_d1) + 0x1cu) * 668265263u;
            }
            ow_sub_637 = sa2v_ow_sub_pre(g, edi, 0x637E40u, ow_sig);
        }
        if (ow_sub_637 != 1) {
        /* 637eba mov eax, dword ptr [0xe77994] */
        eax = rd32(g + (uint32_t)(0xe77994u));
        /* 637ebf call 0x4932c0 */
        CALL(sub_4932c0, 0x4932c0u, 0x637ec4u, 0, 0);
        if (__builtin_expect(ow_sub_637 == 2, 0)) sa2v_ow_sub_post(g);
        }
        /* 637ec4 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 637ec7 mov edx, eax */
        edx = eax;
        /* 637ec9 fld dword ptr [edx + 0x14] */
        const double t20 = (double)ldf((gp(g, edx) + 0x14));
        /* 637ecc sub esp, 0xc */
        const uint32_t t21 = (uint32_t)(esp - 0xcu);
        const uint32_t t22 = esp;
        esp = t21;
        /* 637ecf fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t20);
        /* 637ed3 fld dword ptr [eax + 0x10] */
        const double t23 = (double)ldf((gp(g, eax) + 0x10));
        /* 637ed6 fabs  */
        const double t24 = __builtin_fabs(t23);
        /* 637ed8 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t24);
        /* 637edc fld dword ptr [esp + 0x1c] */
        const double t25 = (double)ldf((gp(g, esp) + 0x1c));
        /* 637ee0 fchs  */
        const double t26 = -t25;
        /* 637ee2 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t26);
        /* 637ee6 fld dword ptr [eax + 0xc] */
        const double t27 = (double)ldf((gp(g, eax) + 0xc));
        /* 637ee9 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 637eee fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t27);
        /* 637ef1 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x637ef6u, 0, 0);
        /* 637ef6 mov eax, dword ptr [esp + 0x20] */
        eax = rd32((gp(g, esp) + 0x20));
        /* 637efa mov ecx, dword ptr [0xe779bc] */
        ecx = rd32(g + (uint32_t)(0xe779bcu));
        /* 637f00 mov ebx, dword ptr [ecx + 0x4] */
        ebx = rd32((gp(g, ecx) + 0x4));
        /* 637f03 push eax (Wave 35A: OBJWORLD sub-call offload for Part 2 when pure opaque) */
        const uint32_t t28 = eax;
        esp -= 4; wr32(gp(g, esp), t28);
        int ow_sub_637b = 0;
        if (sa2v_ow_sub_pre && ebx && rd32(g + ebx + 0x0Cu) == 0u) {
            const uint32_t ow_d1 = rd32(gp(g, edi) + 0x34);
            const uint32_t ow_d2 = rd32(gp(g, edi) + 0x38);
            uint32_t ow_sig2 = ebx ^ (t28 * 2654435761u);
            if (ow_d1) {
                ow_sig2 ^= rd32(gp(g, ow_d1) + 0x0cu) * 2654435761u;
                ow_sig2 ^= rd32(gp(g, ow_d1) + 0x14u) * 2246822519u;
                ow_sig2 ^= rd32(gp(g, ow_d1) + 0x18u) * 3266489917u;
                ow_sig2 ^= rd32(gp(g, ow_d1) + 0x1cu) * 668265263u;
            }
            if (ow_d2) {
                ow_sig2 ^= rd32(gp(g, ow_d2) + 0x0cu) * 374761393u;
                ow_sig2 ^= rd32(gp(g, ow_d2) + 0x10u) * 668265263u;
                ow_sig2 ^= rd32(gp(g, ow_d2) + 0x14u) * 2246822519u;
            }
            ow_sub_637b = sa2v_ow_sub_pre(g, edi | 1u, 0x637E40u, ow_sig2);
        }
        if (ow_sub_637b != 1) {
        /* 637f04 call 0x493860 */
        CALL(sub_493860, 0x493860u, 0x637f09u, 0, 0);
        if (__builtin_expect(ow_sub_637b == 2, 0)) sa2v_ow_sub_post(g);
        }
        /* 637f09 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 637f0e add eax, -0x30 */
        const uint32_t t29 = (uint32_t)(eax + 0xffffffd0u);
        eax = t29;
        /* 637f11 add esp, 0x10 */
        const uint32_t t30 = (uint32_t)(esp + 0x10u);
        esp = t30;
        /* 637f14 cmp eax, dword ptr [0x267053c] */
        const uint32_t t31 = eax;
        const uint32_t t32 = rd32(g + (uint32_t)(0x267053cu));
        /* 637f1a jb 0x637f21 */
        if (t31 < t32) {
        fl_z = (uint32_t)t31 == (uint32_t)t32; fl_s = ((int32_t)(uint32_t)(t31 - t32) < 0);
        goto L_637f21;
        }
        fl_z = (uint32_t)t31 == (uint32_t)t32; fl_s = ((int32_t)(uint32_t)(t31 - t32) < 0);
        goto L_637f1c;
        L_637ea2: COVX(0x637ea2);
        /* 637ea2 push esi */
        const uint32_t t33 = esi;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 637ea3 mov ebx, eax */
        ebx = eax;
        /* 637ea5 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x637eaau, 0, 0);
        /* 637eaa add esp, 0x4 */
        const uint32_t t34 = (uint32_t)(esp + 0x4u);
        esp = t34;
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_637ead;
        L_637f21: COVX(0x637f21);
        /* 637f21 pop edi */
        const uint32_t t35 = rd32(gp(g, esp));
        esp += 4;
        edi = t35;
        /* 637f22 pop esi */
        const uint32_t t36 = rd32(gp(g, esp));
        esp += 4;
        esi = t36;
        /* 637f23 pop ebx */
        const uint32_t t37 = rd32(gp(g, esp));
        esp += 4;
        ebx = t37;
        /* 637f24 mov esp, ebp */
        esp = ebp;
        /* 637f26 pop ebp */
        const uint32_t t38 = rd32(gp(g, esp));
        esp += 4;
        ebp = t38;
        /* 637f27 ret  */
        esp += 4;
        goto out;
        L_637f1c: COVX(0x637f1c);
        /* 637f1c mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_637f21;
    
out:
    X86C_EPILOGUE
}
void *sub_637e40(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x637E40U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_637e40(s, g, SELF, 1); else body_637e40(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_648630(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_648630: COVX(0x648630);
        /* 648630 test dword ptr [0x174b060], 0x700000 */
        const uint32_t t0 = (rd32(g + (uint32_t)(0x174b060u)) & 0x700000u);
        /* 64863a jne 0x648660 */
        if (t0 != 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_648660;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_64863c;
        L_648660: COVX(0x648660);
        /* 648660 ret  */
        esp += 4;
        goto out;
        L_64863c: COVX(0x64863c);
        /* 64863c mov ecx, dword ptr [esp + 0x4] */
        ecx = rd32((gp(g, esp) + 0x4));
        /* 648640 push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 648641 mov esi, dword ptr [ecx + 0x34] */
        esi = rd32((gp(g, ecx) + 0x34));
        /* 648644 test byte ptr [esi + 0x8], 0x1 */
        const uint32_t t2 = ((uint32_t)g[(uint32_t)(esi + 0x8u)] & 0x1u);
        /* 648648 je 0x648653 */
        if (t2 == 0) {
        fl_z = t2 == 0; fl_s = ((int8_t)t2 < 0);
        goto L_648653;
        }
        fl_z = t2 == 0; fl_s = ((int8_t)t2 < 0);
        goto L_64864a;
        L_648653: COVX(0x648653);
        /* 648653 add esi, 0x14 */
        const uint32_t t3 = (uint32_t)(esi + 0x14u);
        esi = t3;
        /* 648656 push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 648657 call 0x6c7600 */
        CALL(sub_6c7600, 0x6c7600u, 0x64865cu, 0, 0);
        /* 64865c add esp, 0x4 */
        const uint32_t t5 = (uint32_t)(esp + 0x4u);
        esp = t5;
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_64865f;
        L_64864a: COVX(0x64864a);
        /* 64864a call 0x648580 */
        CALL(sub_648580, 0x648580u, 0x64864fu, 0, 0);
        /* 64864f test eax, eax */
        const uint32_t t6 = (eax & eax);
        /* 648651 je 0x64865f */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_64865f;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_648653;
        L_64865f: COVX(0x64865f);
        /* 64865f pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        goto L_648660;
    
out:
    X86C_EPILOGUE
}
void *sub_648630(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x648630U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_648630(s, g, SELF, 1); else body_648630(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_6c2c70(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    int ow_sub_6c2 = 0;
        L_6c2c70: COVX(0x6c2c70);
        /* 6c2c70 sub esp, 0x30 */
        const uint32_t t0 = (uint32_t)(esp - 0x30u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 6c2c73 cmp byte ptr [0x174affd], 0x0 */
        const uint32_t t2 = (uint32_t)g[(uint32_t)(0x174affdu)];
        const uint32_t t3 = 0x0u;
        /* 6c2c7a jne 0x6c2e45 */
        if ((uint8_t)t2 != (uint8_t)t3) {
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_6c2e45;
        }
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_6c2c80;
        L_6c2e45: COVX(0x6c2e45);
        /* 6c2e45 add esp, 0x30 */
        const uint32_t t4 = (uint32_t)(esp + 0x30u);
        esp = t4;
        /* 6c2e48 ret  */
        esp += 4;
        goto out;
        L_6c2c80: COVX(0x6c2c80);
        /* 6c2c80 cmp dword ptr [0x1aefe64], 0x0 */
        const uint32_t t5 = rd32(g + (uint32_t)(0x1aefe64u));
        const uint32_t t6 = 0x0u;
        /* 6c2c87 je 0x6c2c95 */
        if (t5 == t6) {
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_6c2c95;
        }
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_6c2c89;
        L_6c2c95: COVX(0x6c2c95);
        /* 6c2c95 mov eax, dword ptr [0x2670544] */
        eax = rd32(g + (uint32_t)(0x2670544u));
        /* 6c2c9a push ebx */
        const uint32_t t7 = ebx;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 6c2c9b mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 6c2ca1 push ebp */
        const uint32_t t8 = ebp;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 6c2ca2 mov ebp, dword ptr [0x1aefd80] */
        ebp = rd32(g + (uint32_t)(0x1aefd80u));
        /* 6c2ca8 mov dword ptr [eax + 0x20], 0xb56374 */
        wr32((gp(g, eax) + 0x20), 0xb56374u);
        /* 6c2caf lea eax, [ebx + 0x30] */
        eax = (uint32_t)(ebx + 0x30u);
        /* 6c2cb2 push esi */
        const uint32_t t9 = esi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 6c2cb3 push edi */
        const uint32_t t10 = edi;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 6c2cb4 cmp eax, dword ptr [0x2670588] */
        const uint32_t t11 = eax;
        const uint32_t t12 = rd32(g + (uint32_t)(0x2670588u));
        /* 6c2cba ja 0x6c2ccf */
        if (t11 > t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_6c2ccf;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_6c2cbc;
        L_6c2c89: COVX(0x6c2c89);
        /* 6c2c89 mov byte ptr [0x25effcc], 0x0 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x0u);
        /* 6c2c90 call 0x42a870 */
        CALL(sub_42a870, 0x42a870u, 0x6c2c95u, 0, 0);
        goto L_6c2c95;
        L_6c2ccf: COVX(0x6c2ccf);
        /* 6c2ccf test ebp, ebp */
        const uint32_t t13 = (ebp & ebp);
        /* 6c2cd1 je 0x6c2e18 */
        if (t13 == 0) {
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_6c2e18;
        }
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_6c2cd7;
        L_6c2cbc: COVX(0x6c2cbc);
        /* 6c2cbc mov esi, ebx */
        esi = ebx;
        /* 6c2cbe mov ecx, 0xc */
        ecx = 0xcu;
        /* 6c2cc3 mov edi, eax */
        edi = eax;
        /* 6c2cc5 mov ebx, eax */
        ebx = eax;
        /* 6c2cc7 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 6c2cc9 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_6c2ccf;
        L_6c2e18: COVX(0x6c2e18);
        /* 6c2e18 add ebx, -0x30 */
        const uint32_t t14 = (uint32_t)(ebx + 0xffffffd0u);
        ebx = t14;
        /* 6c2e1b cmp ebx, dword ptr [0x267053c] */
        const uint32_t t15 = ebx;
        const uint32_t t16 = rd32(g + (uint32_t)(0x267053cu));
        /* 6c2e21 jb 0x6c2e29 */
        if (t15 < t16) {
        fl_z = (uint32_t)t15 == (uint32_t)t16; fl_s = ((int32_t)(uint32_t)(t15 - t16) < 0);
        goto L_6c2e29;
        }
        fl_z = (uint32_t)t15 == (uint32_t)t16; fl_s = ((int32_t)(uint32_t)(t15 - t16) < 0);
        goto L_6c2e23;
        L_6c2cd7: COVX(0x6c2cd7);
        /* 6c2cd7 jmp 0x6c2ce0 */
        goto L_6c2ce0;
        L_6c2e29: COVX(0x6c2e29);
        /* 6c2e29 cmp dword ptr [0x1aefe64], 0x0 */
        const uint32_t t17 = rd32(g + (uint32_t)(0x1aefe64u));
        const uint32_t t18 = 0x0u;
        /* 6c2e30 pop edi */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        edi = t19;
        /* 6c2e31 pop esi */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        esi = t20;
        /* 6c2e32 pop ebp */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        ebp = t21;
        /* 6c2e33 pop ebx */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        ebx = t22;
        /* 6c2e34 je 0x6c2e45 */
        if (t17 == t18) {
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_6c2e45;
        }
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_6c2e36;
        L_6c2e23: COVX(0x6c2e23);
        /* 6c2e23 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_6c2e29;
        L_6c2ce0: COVX(0x6c2ce0);
        /* 6c2ce0 fld dword ptr [ebp + 0x44] */
        const double t23 = (double)ldf((gp(g, ebp) + 0x44));
        /* 6c2ce3 fcomp qword ptr [0x906480] */
        const unsigned t24 = cmpcc(t23, ldd(g + (uint32_t)(0x906480u)));
        /* 6c2ce9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t24, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 6c2ceb test ah, 0x44 */
        /* 6c2cee jnp 0x6c2e0d */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_6c2e0d;
        }
        goto L_6c2cf4;
        L_6c2e36: COVX(0x6c2e36);
        /* 6c2e36 mov byte ptr [0x25effcc], 0x1 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
        /* 6c2e3d add esp, 0x30 */
        const uint32_t t25 = (uint32_t)(esp + 0x30u);
        esp = t25;
        /* 6c2e40 jmp 0x42a870 */
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_42a870;
        L_6c2e0d: COVX(0x6c2e0d);
        /* 6c2e0d mov ebp, dword ptr [ebp + 0x30] */
        ebp = rd32((gp(g, ebp) + 0x30));
        /* 6c2e10 test ebp, ebp */
        const uint32_t t26 = (ebp & ebp);
        /* 6c2e12 jne 0x6c2ce0 */
        if (t26 != 0) {
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_6c2ce0;
        }
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_6c2e18;
        L_6c2cf4: COVX(0x6c2cf4);
        /* 6c2cf4 fld dword ptr [ebp + 0x44] */
        const double t27 = (double)ldf((gp(g, ebp) + 0x44));
        /* 6c2cf7 fcomp qword ptr [0x905878] */
        const unsigned t28 = cmpcc(t27, ldd(g + (uint32_t)(0x905878u)));
        /* 6c2cfd fnstsw ax */
        ax_sw = X86C_FNSTSW(t28, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 6c2cff test ah, 0x44 */
        /* 6c2d02 jnp 0x6c2e0d */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_6c2e0d;
        }
        goto L_6c2d08;
        L_42a870: COVX(0x42a870);
        /* 42a870 cmp dword ptr [0x1a55808], 0x0 */
        const uint32_t t29 = rd32(g + (uint32_t)(0x1a55808u));
        const uint32_t t30 = 0x0u;
        /* 42a877 jne 0x42a8af */
        if (t29 != t30) {
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_42a8af;
        }
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_42a879;
        L_6c2d08: COVX(0x6c2d08);
        /* Wave 18: conservative 6-plane frustum cull for dynamic shadow blob (model 0xB58288, exact rad 7.071) */
        if (rd32(g + 0x025F02D8u) & 0x100u) {
            const float px_ = ldf(gp(g, ebp) + 0x08u);
            const float py_ = ldf(gp(g, ebp) + 0x44u) + ldf(g + 0x0165DFD4u);
            const float pz_ = ldf(gp(g, ebp) + 0x10u);
            const u8 *bm_ = g + ebx;
            const float vz_ = ldf(bm_ + 32) * px_ + ldf(bm_ + 36) * py_ + ldf(bm_ + 40) * pz_ + ldf(bm_ + 44);
            const float r_sh = 16.0f; /* conservative bound >= 7.071 * max shadow scale + offset */
            const float f564 = ldf(g + 0x02670564u), f560 = ldf(g + 0x02670560u);
            if (f564 > 0.0f && f560 > f564) {
                if (r_sh - vz_ < f564 || -vz_ - r_sh > f560) goto L_6c2e0d;
                const float vx_ = ldf(bm_ + 0) * px_ + ldf(bm_ + 4) * py_ + ldf(bm_ + 8) * pz_ + ldf(bm_ + 12);
                const float fk0 = ldf(g + 0x02670300u);
                const float d_ = r_sh - vz_;
                if (fk0 * (vx_ - r_sh) > ldf(g + 0x02670568u) * d_ ||
                    fk0 * (vx_ + r_sh) < ldf(g + 0x0267056Cu) * d_) goto L_6c2e0d;
                const float vy_ = ldf(bm_ + 16) * px_ + ldf(bm_ + 20) * py_ + ldf(bm_ + 24) * pz_ + ldf(bm_ + 28);
                const float fk4 = ldf(g + 0x02670304u);
                if (fk4 * (vy_ + r_sh) > ldf(g + 0x02670570u) * d_ ||
                    fk4 * (vy_ - r_sh) < ldf(g + 0x02670574u) * d_) goto L_6c2e0d;
            }
        }
        ow_sub_6c2 = 0;
        if (sa2v_ow_sub_pre) {
            uint32_t ow_sig = rd32(g + 0x1aefe64u);
            ow_sig ^= rd32(gp(g, ebp) + 0x08u) * 2654435761u;
            ow_sig ^= rd32(gp(g, ebp) + 0x10u) * 2246822519u;
            ow_sig ^= rd32(gp(g, ebp) + 0x38u) * 3266489917u;
            ow_sig ^= rd32(gp(g, ebp) + 0x3cu) * 668265263u;
            ow_sig ^= rd32(gp(g, ebp) + 0x40u) * 374761393u;
            ow_sig ^= rd32(gp(g, ebp) + 0x44u) * 2654435761u;
            ow_sub_6c2 = sa2v_ow_sub_pre(g, ebp, 0x6C2C70u, ow_sig);
            if (ow_sub_6c2 == 1) goto L_6c2e0d;
        }
        /* 6c2d08 fld dword ptr [ebp + 0x10] */
        const double t31 = (double)ldf((gp(g, ebp) + 0x10));
        /* 6c2d0b sub esp, 0xc */
        const uint32_t t32 = (uint32_t)(esp - 0xcu);
        const uint32_t t33 = esp;
        esp = t32;
        /* 6c2d0e fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t31);
        /* 6c2d12 mov eax, ebx */
        eax = ebx;
        /* 6c2d14 fld dword ptr [ebp + 0x44] */
        const double t34 = (double)ldf((gp(g, ebp) + 0x44));
        /* 6c2d17 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t34);
        /* 6c2d1b fld dword ptr [ebp + 0x8] */
        const double t35 = (double)ldf((gp(g, ebp) + 0x8));
        /* 6c2d1e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t35);
        /* 6c2d21 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x6c2d26u, 0, 0);
        /* 6c2d26 mov eax, dword ptr [ebp + 0x40] */
        eax = rd32((gp(g, ebp) + 0x40));
        /* 6c2d29 add esp, 0xc */
        const uint32_t t36 = (uint32_t)(esp + 0xcu);
        esp = t36;
        /* 6c2d2c test eax, eax */
        const uint32_t t37 = (eax & eax);
        /* 6c2d2e je 0x6c2d39 */
        if (t37 == 0) {
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_6c2d39;
        }
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_6c2d30;
        L_42a8af: COVX(0x42a8af);
        /* 42a8af ret  */
        esp += 4;
        goto out;
        L_42a879: COVX(0x42a879);
        /* 42a879 mov eax, dword ptr [0x19341c0] */
        eax = rd32(g + (uint32_t)(0x19341c0u));
        /* 42a87e fld dword ptr [0x19341c8] */
        const double t38 = (double)ldf(g + (uint32_t)(0x19341c8u));
        /* 42a884 movsx ecx, byte ptr [0x25effcc] */
        ecx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x25effccu)];
        /* 42a88b push eax */
        const uint32_t t39 = eax;
        esp -= 4; wr32(gp(g, esp), t39);
        /* 42a88c sub esp, 0x8 */
        const uint32_t t40 = (uint32_t)(esp - 0x8u);
        const uint32_t t41 = esp;
        esp = t40;
        /* 42a88f neg ecx */
        const uint32_t t42 = (uint32_t)(0u - ecx);
        ecx = t42;
        /* 42a891 sbb ecx, ecx */
        const uint32_t t43 = (uint32_t)(0u - (uint32_t)(t42 != 0u));
        ecx = t43;
        /* 42a893 and ecx, dword ptr [0x193411c] */
        const uint32_t t44 = (uint32_t)(ecx & rd32(g + (uint32_t)(0x193411cu)));
        ecx = t44;
        /* 42a899 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t38);
        /* 42a89d fld dword ptr [0x19341c4] */
        const double t45 = (double)ldf(g + (uint32_t)(0x19341c4u));
        /* 42a8a3 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t45);
        /* 42a8a6 push ecx */
        const uint32_t t46 = ecx;
        esp -= 4; wr32(gp(g, esp), t46);
        /* 42a8a7 call 0x420510 */
        CALL(sub_420510, 0x420510u, 0x42a8acu, 0, 0);
        /* 42a8ac add esp, 0x10 */
        const uint32_t t47 = (uint32_t)(esp + 0x10u);
        esp = t47;
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_42a8af;
        L_6c2d39: COVX(0x6c2d39);
        /* 6c2d39 mov eax, dword ptr [ebp + 0x38] */
        eax = rd32((gp(g, ebp) + 0x38));
        /* 6c2d3c test eax, eax */
        const uint32_t t48 = (eax & eax);
        /* 6c2d3e je 0x6c2d49 */
        if (t48 == 0) {
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_6c2d49;
        }
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_6c2d40;
        L_6c2d30: COVX(0x6c2d30);
        /* 6c2d30 push eax */
        const uint32_t t49 = eax;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 6c2d31 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x6c2d36u, 0, 0);
        /* 6c2d36 add esp, 0x4 */
        const uint32_t t50 = (uint32_t)(esp + 0x4u);
        esp = t50;
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_6c2d39;
        L_6c2d49: COVX(0x6c2d49);
        /* 6c2d49 mov eax, dword ptr [ebp + 0x3c] */
        eax = rd32((gp(g, ebp) + 0x3c));
        /* 6c2d4c test eax, eax */
        const uint32_t t51 = (eax & eax);
        /* 6c2d4e je 0x6c2d59 */
        if (t51 == 0) {
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_6c2d59;
        }
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_6c2d50;
        L_6c2d40: COVX(0x6c2d40);
        /* 6c2d40 push eax */
        const uint32_t t52 = eax;
        esp -= 4; wr32(gp(g, esp), t52);
        /* 6c2d41 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x6c2d46u, 0, 0);
        /* 6c2d46 add esp, 0x4 */
        const uint32_t t53 = (uint32_t)(esp + 0x4u);
        esp = t53;
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_6c2d49;
        L_6c2d59: COVX(0x6c2d59);
        /* 6c2d59 fld dword ptr [0x8af004] */
        const double t54 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 6c2d5f sub esp, 0xc */
        const uint32_t t55 = (uint32_t)(esp - 0xcu);
        const uint32_t t56 = esp;
        esp = t55;
        /* 6c2d62 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t54);
        /* 6c2d66 mov eax, ebx */
        eax = ebx;
        /* 6c2d68 fld dword ptr [0x165dfd4] */
        const double t57 = (double)ldf(g + (uint32_t)(0x165dfd4u));
        /* 6c2d6e fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t57);
        /* 6c2d72 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t54);
        /* 6c2d75 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x6c2d7au, 0, 0);
        /* 6c2d7a fld dword ptr [0xdf21b4] */
        const double t58 = (double)ldf(g + (uint32_t)(0xdf21b4u));
        /* 6c2d80 add esp, 0xc */
        const uint32_t t59 = (uint32_t)(esp + 0xcu);
        esp = t59;
        /* 6c2d83 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t58);
        /* 6c2d87 mov edx, ebx */
        edx = ebx;
        /* 6c2d89 fld dword ptr [0x8af004] */
        const double t60 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 6c2d8f lea ecx, [esp + 0x10] */
        ecx = (uint32_t)(esp + 0x10u);
        /* 6c2d93 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t60);
        /* 6c2d97 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t60);
        /* 6c2d9b fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t60);
        /* 6c2d9f fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t60);
        /* 6c2da3 fld1  */
        /* 6c2da5 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)1.0);
        /* 6c2da9 fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t60);
        /* 6c2dad fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t60);
        /* 6c2db1 fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t60);
        /* 6c2db5 fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t60);
        /* 6c2db9 fld dword ptr [0xdf23f4] */
        const double t61 = (double)ldf(g + (uint32_t)(0xdf23f4u));
        /* 6c2dbf fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t61);
        /* 6c2dc3 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t60);
        /* 6c2dc7 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x6c2dccu, 0, 0);
        /* 6c2dcc mov ebx, 0xb58288 */
        ebx = 0xb58288u;
        /* 6c2dd1 call 0x42b5a0 */
        CALL(sub_42b5a0, 0x42b5a0u, 0x6c2dd6u, 0, 0);
        if (__builtin_expect(ow_sub_6c2 == 2, 0)) { sa2v_ow_sub_post(g); ow_sub_6c2 = 0; }
        /* 6c2dd6 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 6c2ddc lea eax, [ebx - 0x30] */
        eax = (uint32_t)(ebx + 0xffffffd0u);
        /* 6c2ddf cmp eax, dword ptr [0x267053c] */
        const uint32_t t62 = eax;
        const uint32_t t63 = rd32(g + (uint32_t)(0x267053cu));
        /* 6c2de5 jb 0x6c2def */
        if (t62 < t63) {
        fl_z = (uint32_t)t62 == (uint32_t)t63; fl_s = ((int32_t)(uint32_t)(t62 - t63) < 0);
        goto L_6c2def;
        }
        fl_z = (uint32_t)t62 == (uint32_t)t63; fl_s = ((int32_t)(uint32_t)(t62 - t63) < 0);
        goto L_6c2de7;
        L_6c2d50: COVX(0x6c2d50);
        /* 6c2d50 push eax */
        const uint32_t t64 = eax;
        esp -= 4; wr32(gp(g, esp), t64);
        /* 6c2d51 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x6c2d56u, 0, 0);
        /* 6c2d56 add esp, 0x4 */
        const uint32_t t65 = (uint32_t)(esp + 0x4u);
        esp = t65;
        fl_z = t65 == 0; fl_s = ((int32_t)t65 < 0);
        goto L_6c2d59;
        L_6c2def: COVX(0x6c2def);
        /* 6c2def lea eax, [ebx + 0x30] */
        eax = (uint32_t)(ebx + 0x30u);
        /* 6c2df2 cmp eax, dword ptr [0x2670588] */
        const uint32_t t66 = eax;
        const uint32_t t67 = rd32(g + (uint32_t)(0x2670588u));
        /* 6c2df8 ja 0x6c2e0d */
        if (t66 > t67) {
        fl_z = (uint32_t)t66 == (uint32_t)t67; fl_s = ((int32_t)(uint32_t)(t66 - t67) < 0);
        goto L_6c2e0d;
        }
        fl_z = (uint32_t)t66 == (uint32_t)t67; fl_s = ((int32_t)(uint32_t)(t66 - t67) < 0);
        goto L_6c2dfa;
        L_6c2de7: COVX(0x6c2de7);
        /* 6c2de7 mov ebx, eax */
        ebx = eax;
        /* 6c2de9 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_6c2def;
        L_6c2dfa: COVX(0x6c2dfa);
        /* 6c2dfa mov esi, ebx */
        esi = ebx;
        /* 6c2dfc mov ecx, 0xc */
        ecx = 0xcu;
        /* 6c2e01 mov edi, eax */
        edi = eax;
        /* 6c2e03 mov ebx, eax */
        ebx = eax;
        /* 6c2e05 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 6c2e07 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_6c2e0d;
    
out:
    X86C_EPILOGUE
}
static void w23_6c2c70_fast(u8 *s, u8 *g);
void *sub_6c2c70(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x6C2C70U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) { w23_6c2c70_fast(s, g); return memory; }
    body_6c2c70(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_642060(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_642060: COVX(0x642060);
        /* 642060 sub esp, 0xc */
        const uint32_t t0 = (uint32_t)(esp - 0xcu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 642063 mov ecx, dword ptr [0x1dea6c0] */
        ecx = rd32(g + (uint32_t)(0x1dea6c0u));
        /* 642069 mov edx, dword ptr [ecx + 0x14] */
        edx = rd32((gp(g, ecx) + 0x14));
        /* 64206c push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 64206d mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 642071 mov eax, dword ptr [ebx + 0x34] */
        eax = rd32((gp(g, ebx) + 0x34));
        /* 642074 mov dword ptr [esp + 0x4], edx */
        wr32((gp(g, esp) + 0x4), edx);
        /* 642078 mov edx, dword ptr [ecx + 0x18] */
        edx = rd32((gp(g, ecx) + 0x18));
        /* 64207b mov ecx, dword ptr [ecx + 0x1c] */
        ecx = rd32((gp(g, ecx) + 0x1c));
        /* 64207e mov dword ptr [esp + 0x8], edx */
        wr32((gp(g, esp) + 0x8), edx);
        /* 642082 fld dword ptr [esp + 0x8] */
        const double t3 = (double)ldf((gp(g, esp) + 0x8));
        /* 642086 fsub dword ptr [eax + 0x18] */
        const double t4 = R(t3 - (double)ldf((gp(g, eax) + 0x18)));
        /* 642089 mov dword ptr [esp + 0xc], ecx */
        wr32((gp(g, esp) + 0xc), ecx);
        /* 64208d fld dword ptr [esp + 0x4] */
        const double t5 = (double)ldf((gp(g, esp) + 0x4));
        /* 642091 push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 642092 fsub dword ptr [eax + 0x14] */
        const double t7 = R(t5 - (double)ldf((gp(g, eax) + 0x14)));
        /* 642095 push edi */
        const uint32_t t8 = edi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 642096 fld dword ptr [esp + 0x14] */
        const double t9 = (double)ldf((gp(g, esp) + 0x14));
        /* 64209a fsub dword ptr [eax + 0x1c] */
        const double t10 = R(t9 - (double)ldf((gp(g, eax) + 0x1c)));
        /* 64209d fld st(1) */
        /* 64209f fmulp st(2), st */
        const double t11 = R(t7 * t7);
        /* 6420a1 fld st(2) */
        /* 6420a3 fmulp st(3), st */
        const double t12 = R(t4 * t4);
        /* 6420a5 fxch st(1) */
        /* 6420a7 faddp st(2), st */
        const double t13 = R(t12 + t11);
        /* 6420a9 fmul st(0), st */
        const double t14 = R(t10 * t10);
        /* 6420ab faddp st(1), st */
        const double t15 = R(t13 + t14);
        /* 6420ad fcomp qword ptr [0x906470] */
        const unsigned t16 = cmpcc(t15, ldd(g + (uint32_t)(0x906470u)));
        /* 6420b3 fnstsw ax */
        ax_sw = X86C_FNSTSW(t16, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 6420b5 test ah, 0x41 */
        /* 6420b8 je 0x6421b2 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_6421b2;
        }
        goto L_6420be;
        L_6421b2: COVX(0x6421b2);
        /* 6421b2 pop edi */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        edi = t17;
        /* 6421b3 pop esi */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        esi = t18;
        /* 6421b4 pop ebx */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        ebx = t19;
        /* 6421b5 add esp, 0xc */
        const uint32_t t20 = (uint32_t)(esp + 0xcu);
        esp = t20;
        /* 6421b8 ret  */
        esp += 4;
        goto out;
        L_6420be: COVX(0x6420be);
        /* 6420be mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* Wave 17: exact frustum sphere cull for Dry Lagoon giant turtle (R=60 covers full 6-node GC model ~25.5 + margin; pure display, zero gameplay writes) */
        if (__builtin_expect((rd32(g + 0x025F02D8u) & 0x100u) != 0u && eax >= 0x10000u, 1)) {
            const float fr_560 = ldf(g + 0x02670560u), fr_564 = ldf(g + 0x02670564u);
            const uint32_t td1 = rd32(gp(g, ebx) + 0x34u);
            if (fr_564 > 0.0f && fr_560 > fr_564 && td1 >= 0x10000u) {
                const float px = ldf(g + td1 + 0x14u), py = ldf(g + td1 + 0x18u), pz = ldf(g + td1 + 0x1Cu);
                const float vz = ldf(g + eax + 0x20u) * px + ldf(g + eax + 0x24u) * py + ldf(g + eax + 0x28u) * pz + ldf(g + eax + 0x2Cu);
                const float R_ = 60.0f, d_ = R_ - vz;
                if (fr_564 >= d_ || (-vz - R_) > fr_560) goto L_6421b2;
                const float vx = ldf(g + eax + 0x00u) * px + ldf(g + eax + 0x04u) * py + ldf(g + eax + 0x08u) * pz + ldf(g + eax + 0x0Cu);
                const float k0 = ldf(g + 0x02670300u);
                if ((vx - R_) * k0 > ldf(g + 0x02670568u) * d_ || ldf(g + 0x0267056Cu) * d_ > k0 * (vx + R_)) goto L_6421b2;
                const float vy = ldf(g + eax + 0x10u) * px + ldf(g + eax + 0x14u) * py + ldf(g + eax + 0x18u) * pz + ldf(g + eax + 0x1Cu);
                const float k4 = ldf(g + 0x02670304u);
                if (ldf(g + 0x02670570u) * d_ < (vy + R_) * k4 || (vy - R_) * k4 < d_ * ldf(g + 0x02670574u)) goto L_6421b2;
            }
        }
        /* 6420c3 or dword ptr [0x25f02d8], 0x2400 */
        const uint32_t t21 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x2400u);
        wr32(g + (uint32_t)(0x25f02d8u), t21);
        /* 6420cd lea edx, [eax + 0x30] */
        edx = (uint32_t)(eax + 0x30u);
        /* 6420d0 cmp edx, dword ptr [0x2670588] */
        const uint32_t t22 = edx;
        const uint32_t t23 = rd32(g + (uint32_t)(0x2670588u));
        /* 6420d6 ja 0x6420ea */
        if (t22 > t23) {
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        goto L_6420ea;
        }
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        goto L_6420d8;
        L_6420ea: COVX(0x6420ea);
        /* 6420ea mov edx, dword ptr [ebx + 0x40] */
        edx = rd32((gp(g, ebx) + 0x40));
        /* 6420ed mov edi, dword ptr [edx + 0xf0] */
        edi = rd32((gp(g, edx) + 0xf0));
        /* 6420f3 or dword ptr [0xe071d0], 0x8 (Wave 33: clear 0x10 BREAK from prior Pass 2 so Pass 1 draws limbs, Pass 2 draws shell only!) */
        const uint32_t t24 = (uint32_t)((rd32(g + (uint32_t)(0xe071d0u)) & ~0x10u) | 0x8u);
        wr32(g + (uint32_t)(0xe071d0u), t24);
        /* 6420fa mov ecx, dword ptr [ebx + 0x40] */
        ecx = rd32((gp(g, ebx) + 0x40));
        /* 6420fd mov ecx, dword ptr [ecx + 0x9c] */
        ecx = rd32((gp(g, ecx) + 0x9c));
        /* 642103 test ecx, ecx */
        const uint32_t t25 = (ecx & ecx);
        /* 642105 jne 0x642109 */
        if (t25 != 0) {
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_642109;
        }
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_642107;
        L_6420d8: COVX(0x6420d8);
        /* 6420d8 mov esi, eax */
        esi = eax;
        /* 6420da mov ecx, 0xc */
        ecx = 0xcu;
        /* 6420df mov edi, edx */
        edi = edx;
        /* 6420e1 mov eax, edx */
        eax = edx;
        /* 6420e3 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 6420e5 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_6420ea;
        L_642109: COVX(0x642109);
        /* 642109 mov edx, eax */
        edx = eax;
        /* 64210b call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x642110u, 0, 0);
        /* 642110 mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 642116 mov dword ptr [edx + 0x20], 0xe0488c */
        wr32((gp(g, edx) + 0x20), 0xe0488cu);
        /* Wave 33B: KAME single-pass when no shadow caster overlaps turtle (~95% of calls -> cuts 0x7808b0 in half!) */
        {
            const uint32_t sh_ecx = rd32(g + 0x00E074CCu);
            const float sh_r = ldf(gp(g, sh_ecx) + 0x24u);
            const uint32_t sh_esi = (uint32_t)(edi + 0x8u);
            const uint32_t sv_eax = eax, sv_ecx = ecx, sv_edx = edx, sv_esi = esi;
            esp -= 4u; stf(gp(g, esp), sh_r);
            esp -= 4u; wr32(gp(g, esp), sh_esi);
            CALL(sub_495eb0, 0x495eb0u, 0x642162u, 0, 0);
            esp += 8u;
            if (__builtin_expect((int16_t)rd16z(g + 0x01A5A3F0u) == 0, 1)) {
                /* No shadow caster hits turtle: draw shell + all 5 limbs in ONE 0x7808b0 pass! */
                const uint32_t f0 = rd32(g + 0x00E071D0u);
                wr32(g + 0x00E071D0u, f0 & ~0x18u);
                eax = rd32(gp(g, ebx) + 0x40u);
                const float f_fr = (float)(int32_t)rd32(gp(g, eax) + 0x94u);
                ecx = rd32(gp(g, eax) + 0xA8u);
                esp -= 4u; stf(gp(g, esp), f_fr);
                esp -= 4u; wr32(gp(g, esp), 0x00E071D0u);
                CALL(sub_7808b0, 0x7808b0u, 0x64218bu, 0, 0);
                esp += 8u;
                wr32(g + 0x00E071D0u, (f0 & ~0x8u) | 0x10u);
                CALL(sub_496310, 0x496310u, 0x642193u, 0, 0);
                eax = rd32(g + 0x01A557FCu);
                const uint32_t t41_ = (uint32_t)(eax + 0xFFFFFFD0u);
                eax = t41_;
                if (eax >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, eax);
                goto L_6421a8;
            }
            eax = sv_eax; ecx = sv_ecx; edx = sv_edx; esi = sv_esi;
        }
        /* 64211d mov eax, dword ptr [ebx + 0x40] */
        eax = rd32((gp(g, ebx) + 0x40));
        /* 642120 fild dword ptr [eax + 0x94] */
        const double t26 = (double)(int32_t)rd32((gp(g, eax) + 0x94));
        /* 642126 push ecx */
        const uint32_t t27 = ecx;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 642127 mov ecx, dword ptr [eax + 0xa8] */
        ecx = rd32((gp(g, eax) + 0xa8));
        /* 64212d fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t26);
        /* 642130 push 0xe071d0 */
        const uint32_t t28 = 0xe071d0u;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 642135 call 0x7808b0 */
        CALL(sub_7808b0, 0x7808b0u, 0x64213au, 0, 0);
        /* 64213a mov eax, dword ptr [0xe071d0] */
        eax = rd32(g + (uint32_t)(0xe071d0u));
        /* 64213f mov ecx, dword ptr [0xe074cc] */
        ecx = rd32(g + (uint32_t)(0xe074ccu));
        /* 642145 and eax, -0x9 */
        const uint32_t t29 = (uint32_t)(eax & 0xfffffff7u);
        eax = t29;
        /* 642148 or eax, 0x10 */
        const uint32_t t30 = (uint32_t)(eax | 0x10u);
        eax = t30;
        /* 64214b mov dword ptr [0xe071d0], eax */
        wr32(g + (uint32_t)(0xe071d0u), eax);
        /* 642150 fld dword ptr [ecx + 0x24] */
        const double t31 = (double)ldf((gp(g, ecx) + 0x24));
        /* 642153 add esp, 0x4 */
        const uint32_t t32 = (uint32_t)(esp + 0x4u);
        esp = t32;
        /* 642156 lea esi, [edi + 0x8] */
        esi = (uint32_t)(edi + 0x8u);
        /* 642159 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t31);
        /* 64215c push esi */
        const uint32_t t33 = esi;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 64215d call 0x495eb0 */
        CALL(sub_495eb0, 0x495eb0u, 0x642162u, 0, 0);
        /* 642162 add edi, 0x14 */
        const uint32_t t34 = (uint32_t)(edi + 0x14u);
        edi = t34;
        /* 642165 push edi */
        const uint32_t t35 = edi;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 642166 push esi */
        const uint32_t t36 = esi;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 642167 call 0x496160 */
        CALL(sub_496160, 0x496160u, 0x64216cu, 0, 0);
        /* 64216c mov eax, dword ptr [ebx + 0x40] */
        eax = rd32((gp(g, ebx) + 0x40));
        /* 64216f fild dword ptr [eax + 0x94] */
        const double t37 = (double)(int32_t)rd32((gp(g, eax) + 0x94));
        /* 642175 mov ecx, dword ptr [eax + 0xa8] */
        ecx = rd32((gp(g, eax) + 0xa8));
        /* 64217b add esp, 0xc */
        const uint32_t t38 = (uint32_t)(esp + 0xcu);
        esp = t38;
        /* 64217e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t37);
        /* 642181 push 0xe071d0 */
        const uint32_t t39 = 0xe071d0u;
        esp -= 4; wr32(gp(g, esp), t39);
        /* 642186 call 0x7808b0 */
        CALL(sub_7808b0, 0x7808b0u, 0x64218bu, 0, 0);
        /* 64218b add esp, 0x8 */
        const uint32_t t40 = (uint32_t)(esp + 0x8u);
        esp = t40;
        /* 64218e call 0x496310 */
        CALL(sub_496310, 0x496310u, 0x642193u, 0, 0);
        /* 642193 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 642198 add eax, -0x30 */
        const uint32_t t41 = (uint32_t)(eax + 0xffffffd0u);
        eax = t41;
        /* 64219b cmp eax, dword ptr [0x267053c] */
        const uint32_t t42 = eax;
        const uint32_t t43 = rd32(g + (uint32_t)(0x267053cu));
        /* 6421a1 jb 0x6421a8 */
        if (t42 < t43) {
        fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
        goto L_6421a8;
        }
        fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
        goto L_6421a3;
        L_642107: COVX(0x642107);
        /* 642107 mov ecx, eax */
        ecx = eax;
        goto L_642109;
        L_6421a8: COVX(0x6421a8);
        /* 6421a8 and dword ptr [0x25f02d8], 0xffffdbff */
        const uint32_t t44 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffffdbffu);
        wr32(g + (uint32_t)(0x25f02d8u), t44);
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_6421b2;
        L_6421a3: COVX(0x6421a3);
        /* 6421a3 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_6421a8;
    
out:
    X86C_EPILOGUE
}
void *sub_642060(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x642060U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_642060(s, g, SELF, 1); else body_642060(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_753980(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_753980: COVX(0x753980);
        /* 753980 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 753981 mov ebp, esp */
        ebp = esp;
        /* 753983 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 753986 sub esp, 0xc */
        const uint32_t t2 = (uint32_t)(esp - 0xcu);
        const uint32_t t3 = esp;
        esp = t2;
        /* 753989 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 75398a push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 75398b push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 75398c mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 75398f mov eax, dword ptr [edi + 0x8] */
        eax = rd32((gp(g, edi) + 0x8));
        /* 753992 mov ebx, dword ptr [edi + 0x34] */
        ebx = rd32((gp(g, edi) + 0x34));
        /* 753995 mov dword ptr [esp + 0xc], ebx */
        wr32((gp(g, esp) + 0xc), ebx);
        /* 753999 test eax, eax */
        const uint32_t t7 = (eax & eax);
        /* 75399b je 0x7539ae */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_7539ae;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_75399d;
        L_7539ae: COVX(0x7539ae);
        /* 7539ae mov byte ptr [0x25effcc], 0x0 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x0u);
        /* 7539b5 call 0x42a870 */
        X86C_RCSYNC();
        CALL(sub_42a870, 0x42a870u, 0x7539bau, 0, 0);
        /* 7539ba mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 7539c0 mov ecx, dword ptr [edx + 0xc] */
        ecx = rd32((gp(g, edx) + 0xc));
        /* 7539c3 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 7539c9 and ecx, 0x3ffffff */
        const uint32_t t8 = (uint32_t)(ecx & 0x3ffffffu);
        ecx = t8;
        /* 7539cf or ecx, 0x84000000 */
        const uint32_t t9 = (uint32_t)(ecx | 0x84000000u);
        ecx = t9;
        /* 7539d5 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 7539d8 mov dword ptr [edx + 0xc], ecx */
        wr32((gp(g, edx) + 0xc), ecx);
        /* 7539db cmp eax, dword ptr [0x2670588] */
        const uint32_t t10 = eax;
        const uint32_t t11 = rd32(g + (uint32_t)(0x2670588u));
        /* 7539e1 ja 0x7539f7 */
        if (t10 > t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_7539f7;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_7539e3;
        L_75399d: COVX(0x75399d);
        /* 75399d cmp dword ptr [eax + 0xc], edi */
        const uint32_t t12 = rd32((gp(g, eax) + 0xc));
        const uint32_t t13 = edi;
        /* 7539a0 je 0x7539ae */
        if (t12 == t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_7539ae;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_7539a2;
        L_7539f7: COVX(0x7539f7);
        /* 7539f7 mov dword ptr [edx + 0x20], 0x171a90c */
        wr32((gp(g, edx) + 0x20), 0x171a90cu);
        /* 7539fe jmp 0x753a0c */
        goto L_753a0c;
        L_7539e3: COVX(0x7539e3);
        /* 7539e3 mov ecx, 0xc */
        ecx = 0xcu;
        /* 7539e8 mov edi, eax */
        edi = eax;
        /* 7539ea rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 7539ec mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 7539ef mov esi, eax */
        esi = eax;
        /* 7539f1 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_7539f7;
        L_7539a2: COVX(0x7539a2);
        /* 7539a2 mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 7539a5 cmp dword ptr [eax + 0x1c], 0x753980 */
        const uint32_t t14 = rd32((gp(g, eax) + 0x1c));
        const uint32_t t15 = 0x753980u;
        /* 7539ac je 0x753a00 */
        if (t14 == t15) {
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_753a00;
        }
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_7539ae;
        L_753a0c: COVX(0x753a0c);
        /* 753a0c fld dword ptr [ebx + 0x1c] */
        const double t16 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 753a0f sub esp, 0xc */
        const uint32_t t17 = (uint32_t)(esp - 0xcu);
        const uint32_t t18 = esp;
        esp = t17;
        /* 753a12 fstp dword ptr [esp + 0x8] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x8), (float)t16);
        /* 753a16 mov eax, esi */
        eax = esi;
        /* 753a18 fld dword ptr [ebx + 0x18] */
        const double t19 = (double)ldf((gp(g, ebx) + 0x18));
        /* 753a1b fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t19);
        /* 753a1f fld dword ptr [ebx + 0x14] */
        const double t20 = (double)ldf((gp(g, ebx) + 0x14));
        /* 753a22 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t20);
        /* 753a25 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x753a2au, 0, 0);
        /* 753a2a mov eax, dword ptr [ebx + 0xc] */
        eax = rd32((gp(g, ebx) + 0xc));
        /* 753a2d add esp, 0xc */
        const uint32_t t21 = (uint32_t)(esp + 0xcu);
        esp = t21;
        /* 753a30 test eax, eax */
        const uint32_t t22 = (eax & eax);
        /* 753a32 je 0x753a4c */
        if (t22 == 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_753a4c;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_753a34;
        L_753a00: COVX(0x753a00);
        /* 753a00 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 753a06 mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        goto L_753a0c;
        L_753a4c: COVX(0x753a4c);
        /* 753a4c mov eax, dword ptr [ebx + 0x8] */
        eax = rd32((gp(g, ebx) + 0x8));
        /* 753a4f test eax, eax */
        const uint32_t t23 = (eax & eax);
        /* 753a51 je 0x753a6b */
        if (t23 == 0) {
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_753a6b;
        }
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_753a53;
        L_753a34: COVX(0x753a34);
        /* 753a34 push eax */
        const uint32_t t24 = eax;
        esp -= 4; wr32(gp(g, esp), t24);
        /* 753a35 mov ebx, esi */
        ebx = esi;
        /* 753a37 call 0x4275b0 */
        X86C_RCSYNC();
        CALL(sub_4275b0, 0x4275b0u, 0x753a3cu, 0, 0);
        /* 753a3c mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 753a42 mov ebx, dword ptr [esp + 0x10] */
        ebx = rd32((gp(g, esp) + 0x10));
        /* 753a46 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 753a49 add esp, 0x4 */
        const uint32_t t25 = (uint32_t)(esp + 0x4u);
        esp = t25;
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_753a4c;
        L_753a6b: COVX(0x753a6b);
        /* 753a6b test byte ptr [ebx + 0x6], 0x1 */
        const uint32_t t26 = ((uint32_t)g[(uint32_t)(ebx + 0x6u)] & 0x1u);
        /* 753a6f je 0x753a79 */
        if (t26 == 0) {
        fl_z = t26 == 0; fl_s = ((int8_t)t26 < 0);
        goto L_753a79;
        }
        fl_z = t26 == 0; fl_s = ((int8_t)t26 < 0);
        goto L_753a71;
        L_753a53: COVX(0x753a53);
        /* 753a53 push eax */
        const uint32_t t27 = eax;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 753a54 mov ebx, esi */
        ebx = esi;
        /* 753a56 call 0x4274e0 */
        X86C_RCSYNC();
        CALL(sub_4274e0, 0x4274e0u, 0x753a5bu, 0, 0);
        /* 753a5b mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 753a61 mov ebx, dword ptr [esp + 0x10] */
        ebx = rd32((gp(g, esp) + 0x10));
        /* 753a65 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 753a68 add esp, 0x4 */
        const uint32_t t28 = (uint32_t)(esp + 0x4u);
        esp = t28;
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_753a6b;
        L_753a79: COVX(0x753a79);
        /* 753a79 fld dword ptr [0x8af004] */
        const double t29 = (double)ldf(g + (uint32_t)(0x8af004u));
        { const double n0_ = t29; x[0] = n0_; }
        goto L_753a7f;
        L_753a71: COVX(0x753a71);
        /* 753a71 fld dword ptr [0x165dfd4] */
        const double t30 = (double)ldf(g + (uint32_t)(0x165dfd4u));
        /* 753a77 jmp 0x753a7f */
        { const double n0_ = t30; x[0] = n0_; }
        goto L_753a7f;
        L_753a7f: COVX(0x753a7f);
        /* 753a7f fstp dword ptr [esp + 0x10] */
        X86C_RCSYNC();
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 753a83 fld dword ptr [ebx + 0x28] */
        const double t31 = (double)ldf((gp(g, ebx) + 0x28));
        /* 753a86 fmul qword ptr [0x905028] */
        const double t32 = R(t31 * ldd(g + (uint32_t)(0x905028u)));
        /* 753a8c fnstcw word ptr [esp + 0xc] */
        wr16((gp(g, esp) + 0xc), X86C_FNSTCW());
        /* 753a90 movzx eax, word ptr [esp + 0xc] */
        eax = rd16z((gp(g, esp) + 0xc));
        /* 753a95 or eax, 0xc00 */
        const uint32_t t33 = (uint32_t)(eax | 0xc00u);
        eax = t33;
        /* 753a9a mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 753a9e fldcw word ptr [esp + 0x14] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0x14)));
        /* 753aa2 fistp dword ptr [esp + 0x14] */
        wr32((gp(g, esp) + 0x14), X86C_FIST32(t32));
        /* 753aa6 movzx ecx, byte ptr [esp + 0x14] */
        ecx = (uint32_t)g[(uint32_t)(esp + 0x14u)];
        /* 753aab mov eax, ecx */
        eax = ecx;
        /* 753aad or eax, 0xffffff00 */
        const uint32_t t34 = (uint32_t)(eax | 0xffffff00u);
        eax = t34;
        /* 753ab2 fldcw word ptr [esp + 0xc] */
        X86C_FLDCW(rd16z((gp(g, esp) + 0xc)));
        /* 753ab6 shl eax, 0x8 */
        const uint32_t t35 = (uint32_t)(eax << 8);
        eax = t35;
        /* 753ab9 or eax, ecx */
        const uint32_t t36 = (uint32_t)(eax | ecx);
        eax = t36;
        /* 753abb shl eax, 0x8 */
        const uint32_t t37 = (uint32_t)(eax << 8);
        eax = t37;
        /* 753abe or eax, ecx */
        const uint32_t t38 = (uint32_t)(eax | ecx);
        eax = t38;
        /* 753ac0 mov dword ptr [0xa0d55c], eax */
        wr32(g + (uint32_t)(0xa0d55cu), eax);
        /* 753ac5 mov dword ptr [0xa0d574], eax */
        wr32(g + (uint32_t)(0xa0d574u), eax);
        /* 753aca mov dword ptr [0xa0d58c], eax */
        wr32(g + (uint32_t)(0xa0d58cu), eax);
        /* 753acf fld dword ptr [esp + 0x10] */
        const double t39 = (double)ldf((gp(g, esp) + 0x10));
        /* 753ad3 mov dword ptr [0xa0d5a4], eax */
        wr32(g + (uint32_t)(0xa0d5a4u), eax);
        /* 753ad8 fld qword ptr [0x904e00] */
        const double t40 = ldd(g + (uint32_t)(0x904e00u));
        /* 753ade fadd st, st(1) */
        X86C_RCSYNC();
        const double t41 = R(t40 + t39);
        /* 753ae0 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t41);
        /* 753ae4 fld dword ptr [esp + 0x14] */
        const double t42 = (double)ldf((gp(g, esp) + 0x14));
        /* 753ae8 fst dword ptr [0xa0d554] */
        stf(g + (uint32_t)(0xa0d554u), (float)t42);
        /* 753aee fxch st(1) */
        /* 753af0 fadd qword ptr [0x904e98] */
        const double t43 = R(t39 + ldd(g + (uint32_t)(0x904e98u)));
        /* 753af6 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t43);
        /* 753afa fld dword ptr [esp + 0x14] */
        const double t44 = (double)ldf((gp(g, esp) + 0x14));
        /* 753afe fst dword ptr [0xa0d56c] */
        stf(g + (uint32_t)(0xa0d56cu), (float)t44);
        /* 753b04 fxch st(1) */
        /* 753b06 fstp dword ptr [0xa0d584] */
        stf(g + (uint32_t)(0xa0d584u), (float)t42);
        /* 753b0c fstp dword ptr [0xa0d59c] */
        stf(g + (uint32_t)(0xa0d59cu), (float)t44);
        /* 753b12 movzx eax, word ptr [ebx + 0x6] */
        eax = rd16z((gp(g, ebx) + 0x6));
        /* 753b16 shr eax */
        const uint32_t t45 = (uint32_t)(eax >> 1);
        eax = t45;
        /* 753b18 cmp eax, 0x7 */
        const uint32_t t46 = eax;
        const uint32_t t47 = 0x7u;
        /* 753b1b jle 0x753b22 */
        if ((int32_t)t46 <= (int32_t)t47) {
        fl_z = (uint32_t)t46 == (uint32_t)t47; fl_s = ((int32_t)(uint32_t)(t46 - t47) < 0);
        goto L_753b22;
        }
        fl_z = (uint32_t)t46 == (uint32_t)t47; fl_s = ((int32_t)(uint32_t)(t46 - t47) < 0);
        goto L_753b1d;
        L_753b22: COVX(0x753b22);
        /* 753b22 mov ecx, dword ptr [edx + 0x20] */
        ecx = rd32((gp(g, edx) + 0x20));
        /* 753b25 mov ecx, dword ptr [ecx] */
        ecx = rd32(gp(g, ecx));
        /* 753b27 add eax, 0x8 */
        const uint32_t t48 = (uint32_t)(eax + 0x8u);
        eax = t48;
        /* 753b2a lea ebx, [eax + 2*eax] */
        ebx = (uint32_t)(eax + 2*eax);
        /* 753b2d mov ecx, dword ptr [ecx + 4*ebx + 0x8] */
        ecx = rd32(g + (uint32_t)(ecx + 4*ebx + 0x8u));
        /* 753b31 mov ebx, dword ptr [ecx + 0xc] */
        ebx = rd32((gp(g, ecx) + 0xc));
        /* 753b34 add ebx, 0x4 */
        const uint32_t t49 = (uint32_t)(ebx + 0x4u);
        ebx = t49;
        /* 753b37 mov dword ptr [edx + 0x8], ebx */
        wr32((gp(g, edx) + 0x8), ebx);
        /* 753b3a mov dword ptr [edx + 0x28], eax */
        wr32((gp(g, edx) + 0x28), eax);
        /* 753b3d mov eax, dword ptr [ecx + 0xc] */
        eax = rd32((gp(g, ecx) + 0xc));
        /* 753b40 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 753b42 mov dword ptr [edx + 0x14], ecx */
        wr32((gp(g, edx) + 0x14), ecx);
        /* 753b45 push 0x0 */
        const uint32_t t50 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 753b47 mov ecx, esi */
        ecx = esi;
        /* 753b49 call 0x41fde0 */
        X86C_RCSYNC();
        CALL(sub_41fde0, 0x41fde0u, 0x753b4eu, 0, 0);
        /* 753b4e add esp, 0x4 */
        const uint32_t t51 = (uint32_t)(esp + 0x4u);
        esp = t51;
        /* 753b51 mov eax, 0x1 */
        eax = 0x1u;
        /* 753b56 call 0x41b1f0 */
        CALL(sub_41b1f0, 0x41b1f0u, 0x753b5bu, 0, 0);
        /* 753b5b call 0x4293b0 */
        CALL(sub_4293b0, 0x4293b0u, 0x753b60u, 0, 0);
        /* 753b60 call 0x4292e0 */
        CALL(sub_4292e0, 0x4292e0u, 0x753b65u, 0, 0);
        /* 753b65 mov ecx, 0x4 */
        ecx = 0x4u;
        /* 753b6a mov eax, 0xa0d548 */
        eax = 0xa0d548u;
        /* 753b6f call 0x781370 */
        CALL(sub_781370, 0x781370u, 0x753b74u, 0, 0);
        /* 753b74 mov eax, dword ptr [edi + 0x8] */
        eax = rd32((gp(g, edi) + 0x8));
        /* 753b77 test eax, eax */
        const uint32_t t52 = (eax & eax);
        /* 753b79 je 0x753baf */
        if (t52 == 0) {
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_753baf;
        }
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_753b7b;
        L_753b1d: COVX(0x753b1d);
        /* 753b1d mov eax, 0x7 */
        eax = 0x7u;
        goto L_753b22;
        L_753baf: COVX(0x753baf);
        /* 753baf mov eax, dword ptr [0x2670544] */
        eax = rd32(g + (uint32_t)(0x2670544u));
        /* 753bb4 mov ecx, dword ptr [eax + 0xc] */
        ecx = rd32((gp(g, eax) + 0xc));
        /* 753bb7 or dword ptr [0x1a5583c], 0x8 */
        const uint32_t t53 = (uint32_t)(rd32(g + (uint32_t)(0x1a5583cu)) | 0x8u);
        wr32(g + (uint32_t)(0x1a5583cu), t53);
        /* 753bbe and ecx, 0x3ffffff */
        const uint32_t t54 = (uint32_t)(ecx & 0x3ffffffu);
        ecx = t54;
        /* 753bc4 or ecx, 0x94000000 */
        const uint32_t t55 = (uint32_t)(ecx | 0x94000000u);
        ecx = t55;
        /* 753bca mov dword ptr [eax + 0xc], ecx */
        wr32((gp(g, eax) + 0xc), ecx);
        /* 753bcd mov dword ptr [0x25f0264], 0x2500 */
        wr32(g + (uint32_t)(0x25f0264u), 0x2500u);
        /* 753bd7 mov byte ptr [0x25effcc], 0x1 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
        /* 753bde call 0x42a870 */
        X86C_RCSYNC();
        CALL(sub_42a870, 0x42a870u, 0x753be3u, 0, 0);
        /* 753be3 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 753be8 add eax, -0x30 */
        const uint32_t t56 = (uint32_t)(eax + 0xffffffd0u);
        eax = t56;
        /* 753beb cmp eax, dword ptr [0x267053c] */
        const uint32_t t57 = eax;
        const uint32_t t58 = rd32(g + (uint32_t)(0x267053cu));
        /* 753bf1 jb 0x753bf8 */
        if (t57 < t58) {
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_753bf8;
        }
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_753bf3;
        L_753b7b: COVX(0x753b7b);
        /* 753b7b mov edx, dword ptr [eax + 0xc] */
        edx = rd32((gp(g, eax) + 0xc));
        /* 753b7e cmp dword ptr [edx + 0x4], edi */
        const uint32_t t59 = rd32((gp(g, edx) + 0x4));
        const uint32_t t60 = edi;
        /* 753b81 je 0x753baf */
        if (t59 == t60) {
        fl_z = (uint32_t)t59 == (uint32_t)t60; fl_s = ((int32_t)(uint32_t)(t59 - t60) < 0);
        goto L_753baf;
        }
        fl_z = (uint32_t)t59 == (uint32_t)t60; fl_s = ((int32_t)(uint32_t)(t59 - t60) < 0);
        goto L_753b83;
        L_753bf8: COVX(0x753bf8);
        /* 753bf8 pop edi */
        const uint32_t t61 = rd32(gp(g, esp));
        esp += 4;
        edi = t61;
        /* 753bf9 pop esi */
        const uint32_t t62 = rd32(gp(g, esp));
        esp += 4;
        esi = t62;
        /* 753bfa pop ebx */
        const uint32_t t63 = rd32(gp(g, esp));
        esp += 4;
        ebx = t63;
        /* 753bfb mov esp, ebp */
        esp = ebp;
        /* 753bfd pop ebp */
        const uint32_t t64 = rd32(gp(g, esp));
        esp += 4;
        ebp = t64;
        /* 753bfe ret  */
        X86C_RCSYNC();
        esp += 4;
        goto out;
        L_753bf3: COVX(0x753bf3);
        /* 753bf3 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_753bf8;
        L_753b83: COVX(0x753b83);
        /* 753b83 mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 753b85 cmp dword ptr [eax + 0x1c], 0x753980 */
        const uint32_t t65 = rd32((gp(g, eax) + 0x1c));
        const uint32_t t66 = 0x753980u;
        /* 753b8c jne 0x753baf */
        if (t65 != t66) {
        fl_z = (uint32_t)t65 == (uint32_t)t66; fl_s = ((int32_t)(uint32_t)(t65 - t66) < 0);
        goto L_753baf;
        }
        fl_z = (uint32_t)t65 == (uint32_t)t66; fl_s = ((int32_t)(uint32_t)(t65 - t66) < 0);
        goto L_753b8e;
        L_753b8e: COVX(0x753b8e);
        /* 753b8e mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 753b93 add eax, -0x30 */
        const uint32_t t67 = (uint32_t)(eax + 0xffffffd0u);
        eax = t67;
        /* 753b96 cmp eax, dword ptr [0x267053c] */
        const uint32_t t68 = eax;
        const uint32_t t69 = rd32(g + (uint32_t)(0x267053cu));
        /* 753b9c jb 0x753ba3 */
        if (t68 < t69) {
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_753ba3;
        }
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_753b9e;
        L_753ba3: COVX(0x753ba3);
        /* 753ba3 call 0x429710 */
        X86C_RCSYNC();
        CALL(sub_429710, 0x429710u, 0x753ba8u, 0, 0);
        /* 753ba8 pop edi */
        const uint32_t t70 = rd32(gp(g, esp));
        esp += 4;
        edi = t70;
        /* 753ba9 pop esi */
        const uint32_t t71 = rd32(gp(g, esp));
        esp += 4;
        esi = t71;
        /* 753baa pop ebx */
        const uint32_t t72 = rd32(gp(g, esp));
        esp += 4;
        ebx = t72;
        /* 753bab mov esp, ebp */
        esp = ebp;
        /* 753bad pop ebp */
        const uint32_t t73 = rd32(gp(g, esp));
        esp += 4;
        ebp = t73;
        /* 753bae ret  */
        esp += 4;
        goto out;
        L_753b9e: COVX(0x753b9e);
        /* 753b9e mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_753ba3;
    
out:
    X86C_EPILOGUE
}
void *sub_753980(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x753980U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_753980(s, g, SELF, 1); else body_753980(s, g, SELF, 0);
    return memory;
}

/* Wave 15 Lever 3: Native overrides for Security Hall (0x781370, 0x637210) and Sand Ocean (0x657F60, 0x658050) */
extern gfn sub_41c070;
void *__wrap_sub_781370(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x781370u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    uint32_t src = rd32(s + N_EAX);
    const int32_t cnt = (int32_t)rd32(s + N_ECX);
    uint32_t off = rd32(g + 0x01933F0Cu);
    wr32(g + 0x01933F04u, (uint32_t)(uint16_t)cnt);
    wr32(g + 0x01933EFCu, 0x98u);
    wr32(g + 0x01933F00u, 0u);
    wr32(g + 0x01933F08u, off);
    wr32(g + 0x01933F10u, 0u);
    wr32(g + 0x01933F14u, 0u);
    if (cnt > 0) {
        const uint32_t base = rd32(g + 0x01933EF8u);
        for (int32_t i = 0; i < cnt; i++, src += 0x18u, off += 0x18u) {
            u8 *d = g + base + off;
            memcpy(d, g + src, 12);
            wr32(d + 12u, rd32(g + src + 0x14u));
            memcpy(d + 16u, g + src + 0x0Cu, 8);
        }
        wr32(g + 0x01933F0Cu, off);
    }
    return sub_41c070(state, 0x0041C070u, memory);
}

static inline void w15_call0(u8 *s, u8 *g, gfn *fn, uint32_t va, uint32_t ret) {
    uint32_t e = rd32(s + N_ESP) - 4u; wr32(g + e, ret); wr32(s + N_ESP, e); fn(s, va, g);
}
static inline void w15_fog_apply(u8 *s, u8 *g) {
    if (rd32(g + 0x01A55808u) != 0u) return;
    const uint32_t f_en = g[0x025EFFCCu] ? rd32(g + 0x0193411Cu) : 0u;
    uint32_t e = rd32(s + N_ESP) - 20u;
    wr32(g + e + 16u, rd32(g + 0x019341C0u));
    wr32(g + e + 12u, rd32(g + 0x019341C8u));
    wr32(g + e + 8u,  rd32(g + 0x019341C4u));
    wr32(g + e + 4u,  f_en);
    wr32(g + e, 0x0042A8ACu);
    wr32(s + N_ESP, e);
    sub_420510(s, 0x00420510u, g);
    wr32(s + N_ESP, rd32(s + N_ESP) + 16u);
}
static inline void w15_scale_draw_716520(u8 *s, u8 *g, uint32_t mdl, float sc) {
    const uint32_t mtx = rd32(g + 0x01A557FCu);
    const float old_r = ldf(g + mdl + 0x14u);
    stf(g + mdl + 0x14u, old_r * sc);
    u8 *m = g + mtx;
    for (unsigned r = 0; r < 3u; r++) {
        stf(m + 16u * r + 0u, ldf(m + 16u * r + 0u) * sc);
        stf(m + 16u * r + 4u, ldf(m + 16u * r + 4u) * sc);
        stf(m + 16u * r + 8u, ldf(m + 16u * r + 8u) * sc);
    }
    wr32(s + N_EAX, mdl);
    w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x00716587u);
    stf(g + mdl + 0x14u, old_r);
}

extern gfn __real_sub_637210;
void *__wrap_sub_637210(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x637210u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t obj = rd32(g + esp0 + 4u);
    const uint32_t d1 = rd32(g + obj + 0x34u);
    const uint32_t ctx = rd32(g + 0x02670544u);
    wr32(g + ctx + 0x20u, 0x00E7CE54u);
    if ((((int32_t)(int8_t)g[d1] + (int32_t)rd32(g + 0x0174B03Cu)) & 1) == 0) {
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    return __real_sub_637210(state, 0x00637210u, memory);
}

/* ---- Wave 20 Batch 4: Final Rush (4ade70, 4b33a0, 4b2e70) & Aquatic Mine / Shared (77d690, 75a750, 4d54f0) ---- */
extern gfn sub_4ad960, sub_491d00, sub_493660, sub_429070, sub_42aab0, sub_42ac30, sub_795d60;
extern gfn __real_sub_4acdb0, __real_sub_4ade70, __real_sub_4b33a0, __real_sub_4b2e70, __real_sub_4b24b0, __real_sub_77d690, __real_sub_75a750, __real_sub_4d54f0;
extern uint8_t sa2v_fr_anim_cur;
extern float sa2v_fr_anim_uv[9][2];
extern float sa2v_fr_anim_pulse[4];
static uint32_t w20_gpa(u8 *s, u8 *g, uint32_t esp0, uint32_t hmod, uint32_t name_va);

/* Wave 22 Pillar 1: Final Rush HW UV-scroll & color-pulse table for objLandTable0030_uv (57 animated models -> 4 GPU uniform slots) */
static struct {
    uint32_t hmod, uvc_info, uvc_cnt_ptr, n_mdl;
    uint32_t mdl[64];
    uint8_t tag[64];
    int16_t rate_u[9], rate_v[9];
    uint8_t n_uv;
} fr_anim;

static inline uint8_t fr_anim_lookup(uint32_t mdl) {
    if (!fr_anim.n_mdl || !mdl) return 0u;
    for (uint32_t i = 0; i < fr_anim.n_mdl; i++)
        if (fr_anim.mdl[i] == mdl) return fr_anim.tag[i];
    return 0u;
}

void *__wrap_sub_4acdb0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x4ACDB0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t dll_p = rd32(g + 0x01AF0220u);
    const uint32_t hmod = dll_p ? rd32(g + rd32(g + dll_p)) : 0u;
    if (!hmod) return __real_sub_4acdb0(state, 0x004ACDB0u, memory);
    if (hmod != fr_anim.hmod) {
        memset(&fr_anim, 0, sizeof fr_anim);
        fr_anim.uvc_info = w20_gpa(s, g, esp0, hmod, 0x008BBFD4u);
        fr_anim.uvc_cnt_ptr = w20_gpa(s, g, esp0, hmod, 0x008BBFE4u);
        fr_anim.hmod = hmod;
        if (fr_anim.uvc_info && fr_anim.uvc_cnt_ptr) {
            const int32_t cnt = (int32_t)rd32(g + fr_anim.uvc_cnt_ptr);
            const uint32_t sv_eax = rd32(s + N_EAX), sv_ecx = rd32(s + N_ECX), sv_edx = rd32(s + N_EDX),
                           sv_ebx = rd32(s + N_EBX), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI), sv_ebp = rd32(s + N_EBP);
            for (int32_t i = 0; i < cnt && fr_anim.n_mdl < 64u; i++) {
                const uint32_t ent = fr_anim.uvc_info + 0x14u * (uint32_t)i;
                const uint32_t type = rd32(g + ent);
                const uint32_t obj = rd32(g + ent + 4u);
                const uint32_t mdl = obj ? rd32(g + obj + 4u) : 0u;
                if (!mdl) continue;
                if (type == 0u) {
                    const int16_t rv = (int16_t)rd16z(g + ent + 0x0Cu);
                    const int16_t ru = (int16_t)rd16z(g + ent + 0x10u);
                    uint8_t tg = 0u;
                    for (uint8_t k = 1u; k <= fr_anim.n_uv; k++)
                        if (fr_anim.rate_u[k] == ru && fr_anim.rate_v[k] == rv) { tg = k; break; }
                    if (!tg && fr_anim.n_uv < 8u) {
                        tg = ++fr_anim.n_uv;
                        fr_anim.rate_u[tg] = ru;
                        fr_anim.rate_v[tg] = rv;
                    }
                    if (!tg) continue;
                    /* Write base (du=0, dv=0) UVs once into plist so all 49 UV models stay immutable */
                    const uint32_t sp = ((esp0 - 0x40u) & ~0xFu) - 16u;
                    wr32(g + sp + 12u, 0u);
                    wr32(g + sp +  8u, 0u);
                    wr32(g + sp +  4u, mdl);
                    wr32(g + sp,       0x004ACE9Fu);
                    wr32(s + N_EAX, rd32(g + ent + 8u));
                    wr32(s + N_ESP, sp);
                    sub_795d60(s, 0x00795D60u, g);
                    wr32(s + N_ESP, esp0);
                    fr_anim.mdl[fr_anim.n_mdl] = mdl;
                    fr_anim.tag[fr_anim.n_mdl] = tg;
                    fr_anim.n_mdl++;
                } else {
                    /* Write white 0xFFFFFFFF once into type-0x23 vlist colors; GPU c66 drives uniform pulse */
                    const uint32_t vl = rd32(g + mdl);
                    if (vl) {
                        const uint32_t vc = rd16z(g + vl + 6u);
                        for (uint32_t j = 0; j < vc; j++) wr32(g + vl + 0x14u + 0x10u * j, 0xFFFFFFFFu);
                    }
                    fr_anim.mdl[fr_anim.n_mdl] = mdl;
                    fr_anim.tag[fr_anim.n_mdl] = 9u;
                    fr_anim.n_mdl++;
                }
            }
            wr32(s + N_EAX, sv_eax); wr32(s + N_ECX, sv_ecx); wr32(s + N_EDX, sv_edx);
            wr32(s + N_EBX, sv_ebx); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi); wr32(s + N_EBP, sv_ebp);
            wr32(s + N_ESP, esp0);
        }
    }
    if (!fr_anim.uvc_cnt_ptr || !fr_anim.n_mdl) return __real_sub_4acdb0(state, 0x004ACDB0u, memory);
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    const uint16_t step = (uint16_t)((fc * 0x23u) & 0xFFFFu);
    for (uint8_t k = 1u; k <= fr_anim.n_uv; k++) {
        const uint32_t du = (uint32_t)((uint16_t)((uint16_t)fr_anim.rate_u[k] * step) & 0x1FFu);
        const uint32_t dv = (uint32_t)((uint16_t)((uint16_t)fr_anim.rate_v[k] * step) & 0x1FFu);
        sa2v_fr_anim_uv[k][0] = (float)du * (1.0f / 255.0f);
        sa2v_fr_anim_uv[k][1] = (float)dv * (1.0f / 255.0f);
    }
    const float ang = (float)((fc << 9) & 0xFFFFu) * (6.283185307179586f / 65536.0f);
    const float t = (sinf(ang) + 1.0f) * 0.5f;
    const float c = (16.0f + t * 239.0f) * (1.0f / 255.0f);
    sa2v_fr_anim_pulse[0] = c; sa2v_fr_anim_pulse[1] = c; sa2v_fr_anim_pulse[2] = c; sa2v_fr_anim_pulse[3] = 1.0f;
    const uint32_t saved_cnt = rd32(g + fr_anim.uvc_cnt_ptr);
    wr32(g + fr_anim.uvc_cnt_ptr, 0u);
    void *ret = __real_sub_4acdb0(state, 0x004ACDB0u, memory);
    wr32(g + fr_anim.uvc_cnt_ptr, saved_cnt);
    return ret;
}
extern int sa2v_ow_sub_pre(const uint8_t *g, uint32_t id, uint32_t cb, uint32_t sig) __attribute__((weak));
extern void sa2v_ow_sub_post(const uint8_t *g) __attribute__((weak));
extern void sa2v_ow_anim_tex0_set(uint32_t tex_id) __attribute__((weak));
extern int  sa2v_ow_ensure_cam(const uint8_t *g) __attribute__((weak));
extern void sa2v_ow_flush_now(const uint8_t *g) __attribute__((weak));
extern int64_t sa2v_d3d9_lbk_tex_id(uint32_t com_addr) __attribute__((weak));
extern int sa2v_shpre_cu_key0(const uint8_t *g);
extern int sa2v_shpre_sphere_culled(const uint8_t *g, const float P[3], float cn, float rf, const uint8_t *basep);

static uint32_t w20_gpa(u8 *s, u8 *g, uint32_t esp0, uint32_t hmod, uint32_t name_va) {
    if (!hmod) return 0u;
    const uint32_t fn = rd32(g + 0x008730D4u);
    if (!fn) return 0u;
    const uint32_t sv[8] = {
        rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX), rd32(s + N_EBX),
        rd32(s + N_ESI), rd32(s + N_EDI), rd32(s + N_EBP), rd32(s + N_ESP)
    };
    const uint32_t sp = ((esp0 - 0x40u) & ~0xFu) - 12u;
    wr32(g + sp,      0x004ADEFDu);
    wr32(g + sp + 4u, hmod);
    wr32(g + sp + 8u, name_va);
    wr32(s + N_ESP, sp);
    __remill_function_call(s, fn, g);
    const uint32_t eax = rd32(s + N_EAX);
    wr32(s + N_EAX, sv[0]); wr32(s + N_ECX, sv[1]); wr32(s + N_EDX, sv[2]); wr32(s + N_EBX, sv[3]);
    wr32(s + N_ESI, sv[4]); wr32(s + N_EDI, sv[5]); wr32(s + N_EBP, sv[6]); wr32(s + N_ESP, sv[7]);
    return eax;
}

static inline void w20_rot1(u8 *s, u8 *g, uint32_t esp0, gfn *fn, uint32_t va, uint32_t ret, uint32_t mtx, uint32_t ang) {
    const uint32_t e = esp0 - 8u;
    wr32(g + e + 4u, ang);
    wr32(g + e, ret);
    wr32(s + N_EBX, mtx);
    wr32(s + N_ESP, e);
    fn(s, va, g);
    wr32(s + N_ESP, esp0);
}

static inline void w20_trans_inline(u8 *g, uint32_t mtx, float tx, float ty, float tz) {
    u8 *m = g + mtx;
    const float m0 = ldf(m + 0x00u), m1 = ldf(m + 0x04u), m2 = ldf(m + 0x08u), m3 = ldf(m + 0x0Cu);
    const float m4 = ldf(m + 0x10u), m5 = ldf(m + 0x14u), m6 = ldf(m + 0x18u), m7 = ldf(m + 0x1Cu);
    const float m8 = ldf(m + 0x20u), m9 = ldf(m + 0x24u), m10 = ldf(m + 0x28u), m11 = ldf(m + 0x2Cu);
    stf(m + 0x0Cu, m0 * tx + m1 * ty + m2 * tz + m3);
    stf(m + 0x1Cu, m4 * tx + m5 * ty + m6 * tz + m7);
    stf(m + 0x2Cu, m8 * tx + m9 * ty + m10 * tz + m11);
}

/* Final Rush skybox/background landtable loop (0x4ADE70): hoisted GetProcAddress, inline Z-slab + 6-plane frustum cull, per-entry ow_sub */
void *__wrap_sub_4ade70(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x4ADE70u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint8_t al = g[0x0174AFFDu];
    const uint32_t cidx = rd32(g + 0x01DD92A0u);
    if ((al == 1u && cidx == 0u) || (al == 2u && cidx == 1u) || al == 3u) {
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    if (!pc24(s)) return __real_sub_4ade70(state, 0x004ADE70u, memory);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    wr32(g + 0x025EFEE0u, 1u);
    w15_call0(s, g, sub_4ad960, 0x004AD960u, 0x004ADEA9u);
    wr32(g + 0x025EFEE0u, 3u);
    g[0x025EFFCCu] = 0u;
    w15_call0(s, g, sub_42a870, 0x0042A870u, 0x004ADEBFu);

    const uint32_t block_mask = rd32(g + (cidx ? 0x0174B06Cu : 0x0174B068u));
    const uint32_t dll_p = rd32(g + 0x01AF0220u);
    const uint32_t hmod = dll_p ? rd32(g + rd32(g + dll_p)) : 0u;
    static uint32_t c_hmod, c_lt, c_tx;
    if (hmod && hmod != c_hmod) {
        c_lt = w20_gpa(s, g, esp0, hmod, 0x008BBF24u);
        c_tx = w20_gpa(s, g, esp0, hmod, 0x008BBF5Cu);
        c_hmod = hmod;
    }
    if (!hmod || !c_lt) {
        wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }

    const int32_t cnt = (int16_t)rd16z(g + c_lt);
    uint32_t col = rd32(g + c_lt + 0x10u);
    uint32_t mtx = rd32(g + 0x01A557FCu);
    const uint32_t mhi = rd32(g + 0x02670588u);
    if (mtx + 0x30u <= mhi) { memcpy(g + mtx + 0x30u, g + mtx, 0x30); mtx += 0x30u; wr32(g + 0x01A557FCu, mtx); }
    float cam[12];
    memcpy(cam, g + mtx, 48);
    wr32(g + rd32(g + 0x02670544u) + 0x20u, c_tx);

    const float zmax = ldf(g + 0x009079BCu);
    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    int did_cull = 0;

    for (int32_t i = 0; i < cnt; i++, col += 0x20u) {
        const uint32_t bm = rd32(g + col + 0x18u);
        if (bm && !(bm & block_mask)) continue;
        const float cx = ldf(g + col), cy = ldf(g + col + 4u), cz = ldf(g + col + 8u);
        const float oz = -(cam[8] * cx + cam[9] * cy + cam[10] * cz + cam[11]);
        if (!(oz < zmax) || !(oz > -ldf(g + col + 0x0Cu))) continue;
        const uint32_t obj = rd32(g + col + 0x10u);
        const uint32_t mdl = rd32(g + obj + 4u);
        if (can_cull && mdl) {
            const float P[3] = { ldf(g + obj + 8u), ldf(g + obj + 0x0Cu), ldf(g + obj + 0x10u) };
            const float mx = ldf(g + mdl + 8u), my = ldf(g + mdl + 0x0Cu), mz = ldf(g + mdl + 0x10u);
            const float cn = __builtin_sqrtf(mx * mx + my * my + mz * mz);
            const float rf = ldf(g + mdl + 0x14u);
            if (sa2v_shpre_sphere_culled(g, P, cn, rf, (const u8 *)cam)) { did_cull = 1; continue; }
        }
        sa2v_fr_anim_cur = fr_anim_lookup(mdl);
        const int ow_sub = sa2v_ow_sub_pre ? sa2v_ow_sub_pre(g, col, 0x004ADE70u, mdl) : 0;
        if (ow_sub == 1) { sa2v_fr_anim_cur = 0u; continue; }
        memcpy(g + mtx, cam, 48);
        const float tx = ldf(g + obj + 8u), ty = ldf(g + obj + 0x0Cu), tz = ldf(g + obj + 0x10u);
        stf(g + mtx + 0x0Cu, cam[0] * tx + cam[1] * ty + cam[2] * tz + cam[3]);
        stf(g + mtx + 0x1Cu, cam[4] * tx + cam[5] * ty + cam[6] * tz + cam[7]);
        stf(g + mtx + 0x2Cu, cam[8] * tx + cam[9] * ty + cam[10] * tz + cam[11]);
        const uint32_t rz = rd32(g + obj + 0x1Cu), ry = rd32(g + obj + 0x18u), rx = rd32(g + obj + 0x14u);
        if (rz) w20_rot1(s, g, esp0, sub_427680, 0x00427680u, 0x004AE01Fu, mtx, rz);
        if (ry) w20_rot1(s, g, esp0, sub_4275b0, 0x004275B0u, 0x004AE02Fu, mtx, ry);
        if (rx) w20_rot1(s, g, esp0, sub_4274e0, 0x004274E0u, 0x004AE03Fu, mtx, rx);
        wr32(s + N_EAX, mdl);
        w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x004AE04Au);
        if (ow_sub == 2 && sa2v_ow_sub_post) sa2v_ow_sub_post(g);
        sa2v_fr_anim_cur = 0u;
        mtx = rd32(g + 0x01A557FCu);
    }
    if (did_cull) wr32(g + 0x01A55844u, 0u);
    const uint32_t cur = rd32(g + 0x01A557FCu);
    if (cur - 0x30u >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, cur - 0x30u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* Final Rush booster ring frame (0x4B24B0): bake static outer mesh [0x1699914] via ow_sub, keep UV-scrolling inner mesh live */
void *__wrap_sub_4b24b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x4B24B0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_4b24b0(state, 0x004B24B0u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t obj = rd32(g + esp0 + 4u);
    const uint32_t d1 = rd32(g + obj + 0x34u);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);

    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x01698210u);
    uint32_t mtx = rd32(g + 0x01A557FCu);
    const uint32_t mhi = rd32(g + 0x02670588u);
    if (mtx + 0x30u <= mhi) { memcpy(g + mtx + 0x30u, g + mtx, 0x30); mtx += 0x30u; wr32(g + 0x01A557FCu, mtx); }
    w20_trans_inline(g, mtx, ldf(g + d1 + 0x14u), ldf(g + d1 + 0x18u), ldf(g + d1 + 0x1Cu));
    const uint32_t rz = rd32(g + d1 + 0x10u), ry = rd32(g + d1 + 0x0Cu), rx = rd32(g + d1 + 0x08u), r6 = rd16z(g + d1 + 6u);
    if (rz) w20_rot1(s, g, esp0, sub_427680, 0x00427680u, 0x004B2523u, mtx, rz);
    if (ry) w20_rot1(s, g, esp0, sub_4275b0, 0x004275B0u, 0x004B2537u, mtx, ry);
    if (rx) w20_rot1(s, g, esp0, sub_4274e0, 0x004274E0u, 0x004B254Bu, mtx, rx);
    if (r6) w20_rot1(s, g, esp0, sub_427680, 0x00427680u, 0x004B2560u, mtx, r6);

    const uint32_t mdl = rd32(g + 0x01699914u);
    const uint32_t sig = rz ^ (ry * 3u) ^ (rx * 5u) ^ (r6 * 7u) ^ rd32(g + d1 + 0x14u) ^ rd32(g + d1 + 0x18u) ^ rd32(g + d1 + 0x1Cu) ^ mdl;
    const int ow_sub = sa2v_ow_sub_pre ? sa2v_ow_sub_pre(g, obj, 0x004B24B0u, sig) : 0;
    if (ow_sub != 1) {
        wr32(s + N_EAX, mdl);
        w15_call0(s, g, sub_4932c0, 0x004932C0u, 0x004B256Du);
        if (ow_sub == 2 && sa2v_ow_sub_post) sa2v_ow_sub_post(g);
    }

    const uint32_t fc = rd32(g + 0x0174B03Cu);
    const uint32_t mdl2 = rd32(g + rd32(g + 0x0169993Cu) + 4u);
    const uint32_t du = (fc * 6u) & 0x1FFu;
    const uint32_t dv = (fc * 7u) & 0x1FFu;
    const uint32_t e = esp0 - 12u;
    wr32(g + e + 8u, dv);
    wr32(g + e + 4u, du);
    wr32(g + e,      0x004B259Bu);
    wr32(s + N_EBX, mdl2);
    wr32(s + N_ESP, e);
    sub_493660(s, 0x00493660u, g);
    wr32(s + N_ESP, esp0);

    const uint32_t cur = rd32(g + 0x01A557FCu);
    if (cur - 0x30u >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, cur - 0x30u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* Final Rush static tower + arms (0x4B33A0): bake static parts into obj_world, keep pulsing light live */
void *__wrap_sub_4b33a0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x4B33A0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_4b33a0(state, 0x004B33A0u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t obj = rd32(g + esp0 + 4u);
    const uint32_t d1 = rd32(g + obj + 0x34u);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);

    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x0168BD48u);
    uint32_t mtx = rd32(g + 0x01A557FCu);
    const uint32_t mhi = rd32(g + 0x02670588u);
    if (mtx + 0x30u <= mhi) { memcpy(g + mtx + 0x30u, g + mtx, 0x30); mtx += 0x30u; wr32(g + 0x01A557FCu, mtx); }
    w20_trans_inline(g, mtx, ldf(g + d1 + 0x14u), ldf(g + d1 + 0x18u), ldf(g + d1 + 0x1Cu));
    const uint32_t ry = rd32(g + d1 + 0x0Cu);
    if (ry) w20_rot1(s, g, esp0, sub_4275b0, 0x004275B0u, 0x004B3415u, mtx, ry);

    const uint32_t mtx_base = mtx;
    if (mtx + 0x30u <= mhi) { memcpy(g + mtx + 0x30u, g + mtx, 0x30); mtx += 0x30u; wr32(g + 0x01A557FCu, mtx); }
    const uint32_t sig = rd32(g + d1 + 0x0Cu) ^ rd32(g + d1 + 0x14u) ^ rd32(g + d1 + 0x18u) ^ rd32(g + d1 + 0x1Cu);

    {
        const uint32_t mdl = rd32(g + 0x0168F2BCu);
        const int ow_sub = sa2v_ow_sub_pre ? sa2v_ow_sub_pre(g, obj, 0x004B33A0u, sig ^ mdl) : 0;
        if (ow_sub != 1) {
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) | 0x2400u);
            wr32(s + N_EAX, mdl);
            w15_call0(s, g, sub_4932c0, 0x004932C0u, 0x004B3445u);
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
            if (ow_sub == 2 && sa2v_ow_sub_post) sa2v_ow_sub_post(g);
        }
    }
    /* Dynamic pulsing light (stays live) */
    {
        const uint32_t fc = rd32(g + 0x0174B03Cu);
        wr32(s + N_ECX, (fc * 3u) << 8);
        w15_call0(s, g, sub_42aab0, 0x0042AAB0u, 0x004B345Fu);
        double st0; memcpy(&st0, s + N_ST0, 8);
        const float t = (float)((st0 + 1.0) * 0.5);
        uint32_t e = esp0 - 8u;
        stf(g + e + 4u, t);
        wr32(g + e, 0x004B3484u);
        wr32(s + N_EAX, 0xFFFFFFFFu);
        wr32(s + N_EBX, 0xFF101010u);
        wr32(s + N_ESP, e);
        sub_491d00(s, 0x00491D00u, g);
        const uint32_t col_v = rd32(s + N_EAX);
        wr32(s + N_ESP, esp0);
        e = esp0 - 8u;
        wr32(g + e + 4u, col_v);
        wr32(g + e, 0x004B3490u);
        wr32(s + N_EBX, rd32(g + 0x0168E924u));
        wr32(s + N_ESP, e);
        sub_493860(s, 0x00493860u, g);
        wr32(s + N_ESP, esp0);
    }
    /* Static up-to-4 arms */
    mtx = rd32(g + 0x01A557FCu);
    const int32_t mask_v = (int32_t)rd32(g + d1 + 8u);
    for (int i = 0; i < 4; i++) {
        if (((mask_v >> (4 * i)) & 0xF) == 0) continue;
        const uint32_t arm = rd32(g + 0x0168F9F0u + 4u * (uint32_t)i);
        const uint32_t mdl = rd32(g + arm + 4u);
        const int ow_sub = sa2v_ow_sub_pre ? sa2v_ow_sub_pre(g, obj + (uint32_t)(i + 1), 0x004B33A0u, sig ^ mdl) : 0;
        if (ow_sub != 1) {
            const uint32_t ary = rd32(g + arm + 0x18u);
            if (ary) w20_rot1(s, g, esp0, sub_4275b0, 0x004275B0u, 0x004B34C4u, mtx, ary);
            wr32(s + N_EAX, mdl);
            w15_call0(s, g, sub_4932c0, 0x004932C0u, 0x004B34D5u);
            if (ow_sub == 2 && sa2v_ow_sub_post) sa2v_ow_sub_post(g);
            mtx = rd32(g + 0x01A557FCu);
            if (mtx > mtx_base) memcpy(g + mtx, g + mtx_base, 0x30);
        }
    }
    const uint32_t cur = rd32(g + 0x01A557FCu);
    if (cur - 0x60u >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, cur - 0x60u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* Final Rush static housing + live pulsing/scrolling plasma (0x4B2E70) */
void *__wrap_sub_4b2e70(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x4B2E70u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_4b2e70(state, 0x004B2E70u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t obj = rd32(g + esp0 + 4u);
    const uint32_t d1 = rd32(g + obj + 0x34u);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);

    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x016913B8u);
    uint32_t mtx = rd32(g + 0x01A557FCu);
    const uint32_t mhi = rd32(g + 0x02670588u);
    if (mtx + 0x30u <= mhi) { memcpy(g + mtx + 0x30u, g + mtx, 0x30); mtx += 0x30u; wr32(g + 0x01A557FCu, mtx); }
    w20_trans_inline(g, mtx, ldf(g + d1 + 0x14u), ldf(g + d1 + 0x18u), ldf(g + d1 + 0x1Cu));
    const uint32_t rz = rd32(g + d1 + 0x10u), rx = rd32(g + d1 + 8u), ry = rd32(g + d1 + 0x0Cu);
    if (rz) w20_rot1(s, g, esp0, sub_427680, 0x00427680u, 0x004B2EE3u, mtx, rz);
    if (rx) w20_rot1(s, g, esp0, sub_4274e0, 0x004274E0u, 0x004B2EF7u, mtx, rx);
    if (ry) w20_rot1(s, g, esp0, sub_4275b0, 0x004275B0u, 0x004B2F0Bu, mtx, ry);

    const uint32_t sig = rx ^ ry ^ rz ^ rd32(g + d1 + 0x14u) ^ rd32(g + d1 + 0x18u) ^ rd32(g + d1 + 0x1Cu);
    {
        const uint32_t mdl = rd32(g + 0x01692394u);
        const int ow_sub = sa2v_ow_sub_pre ? sa2v_ow_sub_pre(g, obj, 0x004B2E70u, sig ^ mdl) : 0;
        if (ow_sub != 1) {
            wr32(s + N_EAX, mdl);
            w15_call0(s, g, sub_4932c0, 0x004932C0u, 0x004B2F18u);
            if (ow_sub == 2 && sa2v_ow_sub_post) sa2v_ow_sub_post(g);
        }
    }
    /* Dynamic pulsing + UV-scrolling parts stay live */
    {
        const uint32_t fc = rd32(g + 0x0174B03Cu);
        wr32(s + N_ECX, fc << 12);
        w15_call0(s, g, sub_42aab0, 0x0042AAB0u, 0x004B2F26u);
        double st0; memcpy(&st0, s + N_ST0, 8);
        const float t = (float)((st0 + 1.0) * 0.5);
        uint32_t e = esp0 - 8u;
        stf(g + e + 4u, t);
        wr32(g + e, 0x004B2F4Bu);
        wr32(s + N_EAX, 0xFFFFFFFFu);
        wr32(s + N_EBX, 0xFF101010u);
        wr32(s + N_ESP, e);
        sub_491d00(s, 0x00491D00u, g);
        const uint32_t col_v = rd32(s + N_EAX);
        wr32(s + N_ESP, esp0);
        e = esp0 - 8u;
        wr32(g + e + 4u, col_v);
        wr32(g + e, 0x004B2F57u);
        wr32(s + N_EBX, rd32(g + 0x0169189Cu));
        wr32(s + N_ESP, e);
        sub_493860(s, 0x00493860u, g);
        wr32(s + N_ESP, esp0);
    }
    {
        const uint32_t fc = rd32(g + 0x0174B03Cu);
        const uint32_t u_s = (fc * rd32(g + 0x01A5A498u)) & 0x1FFu;
        const uint32_t v_s = (fc * 5u) & 0x1FFu;
        const uint32_t e = esp0 - 12u;
        wr32(g + e + 8u, v_s);
        wr32(g + e + 4u, u_s);
        wr32(g + e, 0x004B2F7Eu);
        wr32(s + N_EBX, rd32(g + 0x01691550u));
        wr32(s + N_ESP, e);
        sub_493660(s, 0x00493660u, g);
        wr32(s + N_ESP, esp0);
    }
    const uint32_t cur = rd32(g + 0x01A557FCu);
    if (cur - 0x30u >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, cur - 0x30u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* Native njDrawSprite3D vertex builder (exact 0x77D690 math, 4 vertices = 96 bytes) */
static inline void w20_sprite3d_verts(const u8 *g, const u8 *m, float wx, float wy, float wz,
                                      float sx, float sy, int32_t ang, uint32_t attr,
                                      int16_t tsx, int16_t tsy, int16_t tcx, int16_t tcy,
                                      float u1, float v1, float u2, float v2, uint32_t col, u8 *out) {
    const float px = ldf(m + 0x00u) * wx + ldf(m + 0x04u) * wy + ldf(m + 0x08u) * wz + ldf(m + 0x0Cu);
    const float py = ldf(m + 0x10u) * wx + ldf(m + 0x14u) * wy + ldf(m + 0x18u) * wz + ldf(m + 0x1Cu);
    const float pz = ldf(m + 0x20u) * wx + ldf(m + 0x24u) * wy + ldf(m + 0x28u) * wz + ldf(m + 0x2Cu);
    const float z_eff = (pz < -1.0f) ? pz : -1.0f;
    const float scale_z = ldf(g + 0x02670318u) / (-z_eff);
    const float sx_scr = ldf(g + 0x0267031Cu), sy_scr = ldf(g + 0x02670320u);
    const float cx_scr = px * sx_scr * scale_z + 320.0f;
    const float cy_scr = 240.0f - py * sy_scr * scale_z;
    const float x0 = (float)(-(int32_t)tcx) * sx * scale_z;
    const float x1 = (float)((int32_t)tsx - (int32_t)tcx) * sx * scale_z;
    const float y0 = (float)(-(int32_t)tcy) * sy * scale_z;
    const float y1 = (float)((int32_t)tsy - (int32_t)tcy) * sy * scale_z;
    float vx0, vy0, vx1, vy1, vx2, vy2, vx3, vy3;
    if (attr & 1u) {
        const float rad = (float)ang * 9.587379924285257e-5f;
        const float sn = sinf(rad), cs = cosf(rad);
        const float x0c = x0 * cs, x0s = x0 * sn, x1c = x1 * cs, x1s = x1 * sn;
        const float y0c = y0 * cs, y0s = y0 * sn, y1c = y1 * cs, y1s = y1 * sn;
        vx0 = cx_scr + (x0c - y0s) * sx_scr; vy0 = cy_scr + (x0s + y0c) * sy_scr;
        vx1 = cx_scr + (x0c - y1s) * sx_scr; vy1 = cy_scr + (x0s + y1c) * sy_scr;
        vx2 = cx_scr + (x1c - y0s) * sx_scr; vy2 = cy_scr + (x1s + y0c) * sy_scr;
        vx3 = cx_scr + (x1c - y1s) * sx_scr; vy3 = cy_scr + (x1s + y1c) * sy_scr;
    } else {
        const float qx0 = cx_scr + x0 * sx_scr, qx1 = cx_scr + x1 * sx_scr;
        const float qy0 = cy_scr + y0 * sy_scr, qy1 = cy_scr + y1 * sy_scr;
        vx0 = qx0; vy0 = qy0; vx1 = qx0; vy1 = qy1; vx2 = qx1; vy2 = qy0; vx3 = qx1; vy3 = qy1;
    }
    stf(out +  0u, vx0 * z_eff); stf(out +  4u, vy0 * z_eff); stf(out +  8u, z_eff); wr32(out + 12u, col); stf(out + 16u, u1); stf(out + 20u, v1);
    stf(out + 24u, vx1 * z_eff); stf(out + 28u, vy1 * z_eff); stf(out + 32u, z_eff); wr32(out + 36u, col); stf(out + 40u, u1); stf(out + 44u, v2);
    stf(out + 48u, vx2 * z_eff); stf(out + 52u, vy2 * z_eff); stf(out + 56u, z_eff); wr32(out + 60u, col); stf(out + 64u, u2); stf(out + 68u, v1);
    stf(out + 72u, vx3 * z_eff); stf(out + 76u, vy3 * z_eff); stf(out + 80u, z_eff); wr32(out + 84u, col); stf(out + 88u, u2); stf(out + 92u, v2);
}

/* Native njDrawSprite3D (0x77D690): EAX=n, [esp+4]=sp, [esp+8]=attr, cdecl tail-calls sub_41c070 */
void *__wrap_sub_77d690(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x77D690u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_77d690(state, 0x0077D690u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t n = rd32(s + N_EAX);
    const uint32_t sp = rd32(g + esp0 + 4u);
    const uint32_t attr = rd32(g + esp0 + 8u);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);

    const uint32_t tlist = rd32(g + sp + 0x18u);
    const uint32_t ctx = rd32(g + 0x02670544u);
    wr32(g + ctx + 0x20u, tlist);
    const uint32_t tanim = rd32(g + sp + 0x1Cu) + n * 20u;
    const int32_t texid = (int16_t)rd16z(g + tanim + 0x10u);
    const uint32_t texbase = rd32(g + tlist);
    const uint32_t texobj = rd32(g + texbase + (uint32_t)(texid * 12) + 8u);
    const uint32_t surf = rd32(g + texobj + 0x0Cu);
    wr32(g + ctx + 0x08u, surf + 4u);
    wr32(g + ctx + 0x28u, (uint32_t)texid);
    wr32(g + ctx + 0x14u, rd32(g + surf));

    uint32_t col = 0xFFFFFFFFu;
    if (attr & 2u) {
        const uint32_t cR = (uint32_t)(int64_t)((double)ldf(g + 0x025EFFD4u) * 255.0);
        const uint32_t cG = (uint32_t)(int64_t)((double)ldf(g + 0x025EFFD8u) * 255.0);
        const uint32_t cB = (uint32_t)(int64_t)((double)ldf(g + 0x025EFFDCu) * 255.0);
        const uint32_t cA = (uint32_t)(int64_t)((double)ldf(g + 0x025EFFD0u) * 255.0);
        const uint32_t esi = (((((cR << 8) | cG) << 8) | cB) << 8) | cA;
        col = (esi >> 8) | (esi << 24);
    }
    w15_call0(s, g, sub_429070, 0x00429070u, 0x0077D7E0u);
    if (attr & 0x20u) {
        w15_call0(s, g, sub_4293b0, 0x004293B0u, 0x0077D7EAu);
        w15_call0(s, g, sub_4292e0, 0x004292E0u, 0x0077D7EFu);
    } else {
        w15_call0(s, g, sub_429170, 0x00429170u, 0x0077D7F6u);
    }
    float u1 = (float)((double)(int16_t)rd16z(g + tanim +  8u) * 0.00390625);
    float v1 = (float)((double)(int16_t)rd16z(g + tanim + 10u) * 0.00390625);
    float u2 = (float)((double)(int16_t)rd16z(g + tanim + 12u) * 0.00390625);
    float v2 = (float)((double)(int16_t)rd16z(g + tanim + 14u) * 0.00390625);
    if (attr & 4u) { const float tmp = u1; u1 = u2; u2 = tmp; }
    if (attr & 8u) { const float tmp = v1; v1 = v2; v2 = tmp; }

    const uint32_t off = rd32(g + 0x01933F0Cu);
    wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
    wr32(g + 0x01933EFCu, 0x98u);
    wr32(g + 0x01933F04u, 4u);
    wr32(g + 0x01933F08u, off);
    const u8 *m = g + rd32(g + 0x01A557FCu);
    u8 *dst = g + rd32(g + 0x01933EF8u) + off;
    w20_sprite3d_verts(g, m, ldf(g + sp), ldf(g + sp + 4u), ldf(g + sp + 8u),
                       ldf(g + sp + 0x0Cu), ldf(g + sp + 0x10u), (int32_t)rd32(g + sp + 0x14u), attr,
                       (int16_t)rd16z(g + tanim), (int16_t)rd16z(g + tanim + 2u),
                       (int16_t)rd16z(g + tanim + 4u), (int16_t)rd16z(g + tanim + 6u),
                       u1, v1, u2, v2, col, dst);
    wr32(g + 0x01933F0Cu, off + 96u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0);
    return sub_41c070(state, 0x0041C070u, memory);
}

/* Aquatic Mine bubbles (0x75A750): bind texture/state ONCE, degenerate-stitch into batched 0x98 strips */
void *__wrap_sub_75a750(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x75A750u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_75a750(state, 0x0075A750u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t ctx = rd32(g + 0x02670544u);
    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x84000000u);
    uint32_t node = rd32(g + task + 0x38u);
    if (!node) {
        wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    /* Bind bubble texture & blend state ONCE */
    const uint32_t tlist = 0x0171A90Cu, tanim = 0x00A089ACu;
    wr32(g + ctx + 0x20u, tlist);
    const int32_t texid = (int16_t)rd16z(g + tanim + 0x10u);
    const uint32_t texbase = rd32(g + tlist);
    const uint32_t texobj = rd32(g + texbase + (uint32_t)(texid * 12) + 8u);
    const uint32_t surf = rd32(g + texobj + 0x0Cu);
    wr32(g + ctx + 0x08u, surf + 4u);
    wr32(g + ctx + 0x28u, (uint32_t)texid);
    wr32(g + ctx + 0x14u, rd32(g + surf));
    w15_call0(s, g, sub_429070, 0x00429070u, 0x0075A7CCu);
    w15_call0(s, g, sub_4293b0, 0x004293B0u, 0x0075A7CCu);
    w15_call0(s, g, sub_4292e0, 0x004292E0u, 0x0075A7CCu);

    const int16_t tsx = (int16_t)rd16z(g + tanim),     tsy = (int16_t)rd16z(g + tanim + 2u);
    const int16_t tcx = (int16_t)rd16z(g + tanim + 4u), tcy = (int16_t)rd16z(g + tanim + 6u);
    const float u1 = (float)((double)(int16_t)rd16z(g + tanim +  8u) * 0.00390625);
    const float v1 = (float)((double)(int16_t)rd16z(g + tanim + 10u) * 0.00390625);
    const float u2 = (float)((double)(int16_t)rd16z(g + tanim + 12u) * 0.00390625);
    const float v2 = (float)((double)(int16_t)rd16z(g + tanim + 14u) * 0.00390625);
    const u8 *m = g + rd32(g + 0x01A557FCu);

    while (node) {
        const uint32_t vbase = rd32(g + 0x01933EF8u);
        const uint32_t off0 = rd32(g + 0x01933F0Cu);
        uint32_t off = off0, nverts = 0u, nquad = 0u;
        while (node && nquad < 24u) {
            u8 quad[96];
            const float bsx = ldf(g + node + 0x24u);
            const float bsy = ldf(g + node + 0x20u) * bsx;
            const int32_t bang = (int16_t)rd16z(g + node + 0x1Cu);
            w20_sprite3d_verts(g, m, ldf(g + node + 4u), ldf(g + node + 8u), ldf(g + node + 0x0Cu),
                               bsx, bsy, bang, 0x31u, tsx, tsy, tcx, tcy, u1, v1, u2, v2, 0xFFFFFFFFu, quad);
            if (nquad > 0u) {
                memcpy(g + vbase + off,       g + vbase + off - 24u, 24);
                memcpy(g + vbase + off + 24u, quad,                  24);
                off += 48u; nverts += 2u;
            }
            memcpy(g + vbase + off, quad, 96);
            off += 96u; nverts += 4u; nquad++;
            node = rd32(g + node + 0x30u);
        }
        wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
        wr32(g + 0x01933EFCu, 0x98u);
        wr32(g + 0x01933F04u, nverts);
        wr32(g + 0x01933F08u, off0);
        wr32(g + 0x01933F0Cu, off);
        w15_call0(s, g, sub_41c070, 0x0041C070u, 0x0075A7CCu);
    }
    const uint32_t c2 = rd32(g + 0x02670544u);
    wr32(g + c2 + 0x0Cu, (rd32(g + c2 + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* Aquatic Mine water surface (0x4D54F0): Wave 31 animated-tex0 OBJWORLD offload */
__attribute__((hot))
void *__wrap_sub_4d54f0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x4D54F0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint8_t al = g[0x0174AFFDu];
    const uint32_t cidx = rd32(g + 0x01DD92A0u);
    if ((al == 1u && cidx == 0u) || (al == 2u && cidx == 1u) || al == 3u) {
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x0162DE84u);
    const uint32_t mode = rd32(g + 0x01A5A698u);
    if (mode > 1u) {
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    const uint32_t obj = rd32(g + (mode ? 0x0162EA00u : 0x0162E5B0u));
    const uint32_t plist = rd32(g + obj + 4u);
    /* Wave 39: bypass OBJWORLD anim_tex0 offload on AM underwater water shells (1 model, 2-4 strips) so
     * sub_42d340 render-state cache and underwater fog/alpha stay 100% stock and never flash invisible. */
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    extern int sa2v_cpk_nocache __attribute__((weak));
    w15_call0(s, g, sub_42d340, 0x0042D340u, mode ? 0x004D5538u : 0x004D5554u);
    const uint32_t e = esp0 - 12u;
    wr32(g + e + 8u, 0x0042D650u);
    wr32(g + e + 4u, mode ? 0x0162E9FCu : 0x0162E5ACu);
    wr32(g + e,      mode ? 0x004D5547u : 0x004D5563u);
    wr32(s + N_ESP, e);
    if (&sa2v_cpk_nocache) sa2v_cpk_nocache++;
    sub_42eb30(s, 0x0042EB30u, g);
    if (&sa2v_cpk_nocache) sa2v_cpk_nocache--;
    wr32(s + N_ESP, esp0);
    const uint32_t fc = rd32(g + 0x0174B03Cu) % 15u;
    wr16(g + plist + 0x0Eu, (rd16z(g + plist + 0x0Eu) & 0xC000u) | (fc & 0xFFFFu));
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- Wave 21 Batch 2: Kart Highway (0x623E10) + Chao Garden Chaos Drives (0x545150, 0x545430) ---- */
extern gfn sub_626500, sub_6bc450;
extern gfn __real_sub_623e10, __real_sub_545150, __real_sub_545430;

/* Kart Course Highway + Roadside Posters (0x623E10): hoisted GetProcAddress, lazy matrix prep, per-segment/per-prop obj_world */
void *__wrap_sub_623e10(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x623E10u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_623e10(state, 0x00623E10u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);

    const uint32_t dll_p = rd32(g + 0x01AF0220u);
    const uint32_t hmod = dll_p ? rd32(g + rd32(g + dll_p)) : 0u;
    static uint32_t k_hmod, k_texl, k_models, k_poster, k_plist;
    if (hmod && hmod != k_hmod) {
        k_texl   = w20_gpa(s, g, esp0, hmod, 0x008C779Cu);
        k_models = w20_gpa(s, g, esp0, hmod, 0x008C8500u);
        k_poster = w20_gpa(s, g, esp0, hmod, 0x008C878Cu);
        k_plist  = w20_gpa(s, g, esp0, hmod, 0x008C8108u);
        k_hmod   = hmod;
    }
    wr32(g + rd32(g + 0x02670544u) + 0x20u, hmod ? k_texl : 0u);
    const int32_t nseg = (int32_t)rd32(g + 0x01D94450u);
    if (nseg <= 0) {
        wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }

    const uint32_t cam_p = rd32(g + 0x01DD92B0u + 4u * rd32(g + 0x01DD92A0u));
    const float px = ldf(g + cam_p), py = ldf(g + cam_p + 4u), pz = ldf(g + cam_p + 8u);
    const float d2_lim = ldf(g + 0x01A36C38u);
    const uint32_t mhi = rd32(g + 0x02670588u), mlo = rd32(g + 0x0267053Cu);
    uint32_t mtx = rd32(g + 0x01A557FCu);
    float cam[12];
    memcpy(cam, g + mtx, 48);
    if (mtx + 0x30u <= mhi) { memcpy(g + mtx + 0x30u, cam, 48); mtx += 0x30u; wr32(g + 0x01A557FCu, mtx); }

    const uint32_t sc_pos = (esp0 - 0x40u) & ~0xFu;
    const uint32_t sc_rot = sc_pos + 0x10u;

    for (int32_t i = 0; i < nseg; i++) {
        const uint32_t seg = 0x01D8E420u + (uint32_t)i * 0x30u;
        const uint32_t obj = rd32(g + seg + 0x10u);
        if (!obj) continue;
        const float sx = ldf(g + seg + 4u), sy = ldf(g + seg + 8u), sz = ldf(g + seg + 0x0Cu);
        const float dx = sx - px, dy = sy - py, dz = sz - pz;
        if (!(dx * dx + dy * dy + dz * dz < d2_lim)) continue;

        const uint32_t ry = rd32(g + seg + 0x18u);
        const uint32_t sig = obj ^ ry ^ rd32(g + seg + 4u) ^ rd32(g + seg + 8u) ^ rd32(g + seg + 0x0Cu);
        int mtx_ready = 0;

        /* Road segment body */
        const int ow_seg = sa2v_ow_sub_pre ? sa2v_ow_sub_pre(g, ((uint32_t)i << 3), 0x00623E10u, sig) : 0;
        if (ow_seg != 1) {
            memcpy(g + mtx, cam, 48);
            w20_trans_inline(g, mtx, sx, sy, sz);
            if (ry) w20_rot1(s, g, sc_pos, sub_4275b0, 0x004275B0u, 0x00623F46u, mtx, ry);
            mtx_ready = 1;
            wr32(g + rd32(g + 0x02670544u) + 0x20u, hmod ? k_texl : 0u);
            const uint32_t mdl = rd32(g + obj + 4u);
            stf(g + sc_pos + 0u, ldf(g + mdl + 0x14u) + sx);
            stf(g + sc_pos + 4u, ldf(g + mdl + 0x18u) + sy);
            stf(g + sc_pos + 8u, ldf(g + mdl + 0x1Cu) + sz);
            uint32_t e = sc_pos - 12u;
            wr32(g + e + 8u, rd32(g + 0x016B35FCu));
            wr32(g + e + 4u, sc_pos);
            wr32(g + e,      0x00623F98u);
            wr32(s + N_ESP, e);
            sub_495eb0(s, 0x00495EB0u, g);
            wr32(g + sc_rot + 0u, 0u); wr32(g + sc_rot + 4u, ry); wr32(g + sc_rot + 8u, 0u);
            e = sc_pos - 12u;
            wr32(g + e + 8u, sc_rot);
            wr32(g + e + 4u, seg + 4u);
            wr32(g + e,      0x00623FB5u);
            wr32(s + N_ESP, e);
            sub_496160(s, 0x00496160u, g);
            e = sc_pos - 8u;
            wr32(g + e + 4u, obj);
            wr32(g + e,      0x00623FC1u);
            wr32(s + N_ESP, e);
            sub_42b530(s, 0x0042B530u, g);
            wr32(s + N_ESP, sc_pos);
            w15_call0(s, g, sub_496310, 0x00496310u, 0x00623FC9u);
            if (ow_seg == 2 && sa2v_ow_sub_post) sa2v_ow_sub_post(g);
            mtx = rd32(g + 0x01A557FCu);
        }

        /* Up to 4 roadside posters per segment (inlined 0x625FB0 with hoisted GetProcAddress) */
        for (uint32_t j = 0; j < 4u; j++) {
            const uint32_t pval = rd32(g + seg + 0x20u + 4u * j);
            if (!pval) continue;
            const int ow_p = sa2v_ow_sub_pre ? sa2v_ow_sub_pre(g, ((uint32_t)i << 3) | (j + 1u), 0x00623E10u, sig ^ pval ^ (j << 24)) : 0;
            if (ow_p == 1) continue;
            if (!mtx_ready) {
                memcpy(g + mtx, cam, 48);
                w20_trans_inline(g, mtx, sx, sy, sz);
                if (ry) w20_rot1(s, g, sc_pos, sub_4275b0, 0x004275B0u, 0x00623F46u, mtx, ry);
                mtx_ready = 1;
            }
            const uint32_t seg_type = rd32(g + seg);
            const uint32_t pinfo = rd32(g + k_models + seg_type * 0x6Cu + 0x64u) + j * 0x10u;
            const uint32_t ptex = rd32(g + 0x00EF5890u + (pval - 1u) * 4u);
            uint32_t e = sc_pos - 12u;
            wr32(g + e + 8u, 0x27u);
            wr32(g + e + 4u, k_poster);
            wr32(g + e,      0x0062601Bu);
            wr32(s + N_EDI, ptex); wr32(s + N_ECX, k_plist); wr32(s + N_ESP, e);
            sub_626500(s, 0x00626500u, g);
            wr32(s + N_ESP, sc_pos);

            uint32_t mtx2 = rd32(g + 0x01A557FCu);
            if (mtx2 + 0x30u <= mhi) { memcpy(g + mtx2 + 0x30u, g + mtx2, 0x30); mtx2 += 0x30u; wr32(g + 0x01A557FCu, mtx2); }
            w20_trans_inline(g, mtx2, ldf(g + pinfo), ldf(g + pinfo + 4u), ldf(g + pinfo + 8u));
            const uint32_t pry = rd32(g + pinfo + 0x0Cu);
            if (pry) w20_rot1(s, g, sc_pos, sub_4275b0, 0x004275B0u, 0x0062606Eu, mtx2, pry);
            wr32(g + rd32(g + 0x02670544u) + 0x20u, k_texl);
            w15_call0(s, g, sub_42d340, 0x0042D340u, 0x006260C2u);
            e = sc_pos - 12u;
            wr32(g + e + 8u, 0x0042D650u);
            wr32(g + e + 4u, k_poster);
            wr32(g + e,      0x006260CDu);
            wr32(s + N_ESP, e);
            sub_42eb30(s, 0x0042EB30u, g);
            wr32(s + N_ESP, sc_pos);
            const uint32_t c2 = rd32(g + 0x01A557FCu);
            if (c2 - 0x30u >= mlo) wr32(g + 0x01A557FCu, c2 - 0x30u);
            if (ow_p == 2 && sa2v_ow_sub_post) sa2v_ow_sub_post(g);
            mtx = rd32(g + 0x01A557FCu);
        }
    }
    const uint32_t cur = rd32(g + 0x01A557FCu);
    if (cur - 0x30u >= mlo) wr32(g + 0x01A557FCu, cur - 0x30u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* Chaos Drive main display (0x545150): conservative frustum cull BEFORE fog toggle + native matrix scale */
void *__wrap_sub_545150(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x545150u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_545150(state, 0x00545150u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1 = rd32(g + task + 0x34u);
    const int is_big = (rd16z(g + d1 + 4u) & 0x8000u) != 0u;
    const float yoff = is_big ? ldf(g + 0x0109DFF0u) : ldf(g + 0x008AF004u);
    const float P[3] = { ldf(g + d1 + 0x14u), ldf(g + d1 + 0x18u) + yoff, ldf(g + d1 + 0x1Cu) };
    const uint32_t mtx0 = rd32(g + 0x01A557FCu);
    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    if (can_cull && sa2v_shpre_sphere_culled(g, P, 0.0f, 10.0f, g + mtx0)) {
        const uint32_t ctx = rd32(g + 0x02670544u);
        wr32(g + ctx + 0x20u, 0x01717DACu);
        wr32(g + 0x025EFFD0u, 0u); wr32(g + 0x025EFFD4u, 0u); wr32(g + 0x025EFFD8u, 0u); wr32(g + 0x025EFFDCu, 0u);
        wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
        g[0x025EFFCCu] = 1u;
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    g[0x025EFFCCu] = 0u;
    w15_fog_apply(s, g);
    wr32(s + N_EAX, (uint32_t)(int32_t)(int8_t)g[0x01DE4664u]);
    w15_call0(s, g, sub_487060, 0x00487060u, 0x005451BEu);

    uint32_t mtx = rd32(g + 0x01A557FCu);
    const uint32_t mhi = rd32(g + 0x02670588u), mlo = rd32(g + 0x0267053Cu);
    const uint32_t ctx = rd32(g + 0x02670544u);
    wr32(g + ctx + 0x20u, 0x01717DACu);
    if (mtx + 0x30u <= mhi) { memcpy(g + mtx + 0x30u, g + mtx, 0x30); mtx += 0x30u; wr32(g + 0x01A557FCu, mtx); }
    w20_trans_inline(g, mtx, P[0], P[1], P[2]);
    const uint32_t f0 = rd32(g + 0x008AF004u);
    wr32(g + 0x025EFFD0u, f0); wr32(g + 0x025EFFD4u, f0); wr32(g + 0x025EFFD8u, f0); wr32(g + 0x025EFFDCu, f0);
    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);

    if (!is_big) {
        const float sc = ldf(g + d1 + 0x20u);
        if ((double)sc > ldd(g + 0x009050D8u)) {
            const uint32_t ry = rd32(g + d1 + 0x0Cu);
            if (ry) w20_rot1(s, g, esp0, sub_4275b0, 0x004275B0u, 0x00545284u, mtx, ry);
            if (mtx + 0x30u <= mhi) { memcpy(g + mtx + 0x30u, g + mtx, 0x30); mtx += 0x30u; wr32(g + 0x01A557FCu, mtx); }
            w20_rot1(s, g, esp0, sub_4274e0, 0x004274E0u, 0x005452AFu, mtx, 0x1555u);
            const int32_t hry = (int32_t)rd32(g + d1 + 0x0Cu) >> 1;
            if (hry) w20_rot1(s, g, esp0, sub_4275b0, 0x004275B0u, 0x005452BFu, mtx, (uint32_t)hry);
            u8 *m = g + mtx;
            for (unsigned r = 0; r < 3u; r++) {
                stf(m + 16u * r + 0u, ldf(m + 16u * r + 0u) * sc);
                stf(m + 16u * r + 4u, ldf(m + 16u * r + 4u) * sc);
                stf(m + 16u * r + 8u, ldf(m + 16u * r + 8u) * sc);
            }
            const uint32_t mdl = rd32(g + 0x0171A294u + 4u * (uint32_t)g[d1 + 0x30u]);
            w15_call0(s, g, sub_42d340, 0x0042D340u, 0x00545319u);
            const uint32_t e = esp0 - 12u;
            wr32(g + e + 8u, 0x0042D650u); wr32(g + e + 4u, mdl); wr32(g + e, 0x00545324u);
            wr32(s + N_ESP, e); sub_42eb30(s, 0x0042EB30u, g); wr32(s + N_ESP, esp0);
            const uint32_t c2 = rd32(g + 0x01A557FCu);
            if (c2 - 0x30u >= mlo) wr32(g + 0x01A557FCu, c2 - 0x30u);
        }
    } else {
        const uint32_t ry = rd32(g + d1 + 0x0Cu);
        if (ry) w20_rot1(s, g, esp0, sub_4275b0, 0x004275B0u, 0x0054535Bu, mtx, ry);
        const float sc = ldf(g + 0x00BC4664u);
        u8 *m = g + mtx;
        for (unsigned r = 0; r < 3u; r++) {
            stf(m + 16u * r + 0u, ldf(m + 16u * r + 0u) * sc);
            stf(m + 16u * r + 4u, ldf(m + 16u * r + 4u) * sc);
            stf(m + 16u * r + 8u, ldf(m + 16u * r + 8u) * sc);
        }
        const uint32_t mdl = rd32(g + 0x0171A294u + 4u * (uint32_t)g[d1 + 0x30u]);
        w15_call0(s, g, sub_42d340, 0x0042D340u, 0x005453B1u);
        const uint32_t e = esp0 - 12u;
        wr32(g + e + 8u, 0x0042D650u); wr32(g + e + 4u, mdl); wr32(g + e, 0x005453BCu);
        wr32(s + N_ESP, e); sub_42eb30(s, 0x0042EB30u, g); wr32(s + N_ESP, esp0);
    }
    const uint32_t cur = rd32(g + 0x01A557FCu);
    if (cur - 0x30u >= mlo) wr32(g + 0x01A557FCu, cur - 0x30u);
    g[0x025EFFCCu] = 1u;
    w15_fog_apply(s, g);
    wr32(s + N_EAX, (uint32_t)(int32_t)(int8_t)g[0x01DE4400u]);
    w15_call0(s, g, sub_487060, 0x00487060u, 0x00545425u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* Chaos Drive ribbon/glow display (0x545430): Z-range + conservative 30-unit frustum cull BEFORE fog toggle */
void *__wrap_sub_545430(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x545430u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_545430(state, 0x00545430u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1 = rd32(g + task + 0x34u);
    const u8 *m = g + rd32(g + 0x01A557FCu);
    const float P[3] = { ldf(g + d1 + 0x14u), ldf(g + d1 + 0x18u), ldf(g + d1 + 0x1Cu) };
    const float pz = ldf(m + 0x20u) * P[0] + ldf(m + 0x24u) * P[1] + ldf(m + 0x28u) * P[2] + ldf(m + 0x2Cu);
    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    if (!((double)__builtin_fabsf(pz) < ldd(g + 0x00904F30u)) ||
        (can_cull && sa2v_shpre_sphere_culled(g, P, 0.0f, 30.0f, m))) {
        g[0x025EFFCCu] = 1u;
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    g[0x025EFFCCu] = 0u;
    w15_fog_apply(s, g);
    const uint32_t ctx = rd32(g + 0x02670544u);
    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x84000000u);
    switch (g[d1 + 0x30u]) {
        case 0: wr32(g + 0x01719DE0u, 0x30FFFF00u); wr32(g + 0x01719DE4u, 0x02FFFF00u); break;
        case 1: wr32(g + 0x01719DE0u, 0x3033FF33u); wr32(g + 0x01719DE4u, 0x0233FF33u); break;
        case 2: wr32(g + 0x01719DE0u, 0x30FF3333u); wr32(g + 0x01719DE4u, 0x02FF3333u); break;
        case 3: wr32(g + 0x01719DE0u, 0x30C02222u); wr32(g + 0x01719DE4u, 0x02C02222u); break;
        default: break;
    }
    const uint32_t e = esp0 - 16u;
    wr32(g + e + 12u, 0u);
    wr32(g + e + 8u,  rd32(g + d1 + 0x48u));
    wr32(g + e + 4u,  0x01719DD4u);
    wr32(g + e,       0x00545538u);
    wr32(s + N_ESP, e);
    sub_6bc450(s, 0x006BC450u, g);
    wr32(s + N_ESP, esp0);
    const uint32_t c2 = rd32(g + 0x02670544u);
    wr32(g + c2 + 0x0Cu, (rd32(g + c2 + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    g[0x025EFFCCu] = 1u;
    w15_fog_apply(s, g);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- Wave 21B Batch 4: Pumpkin Hill rising flame sprites (0x4B5450) + Death Chamber hourglasses (0x6ABF40, 0x6AC010) ---- */
extern gfn sub_491c90;
extern gfn __real_sub_4b5450, __real_sub_6abf40, __real_sub_6ac010;

/* Pumpkin Hill rising flame/sparkle sprite (0x4B5450, 39/f): frustum-cull BEFORE 0x420510 fog toggle! */
void *__wrap_sub_4b5450(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x4B5450u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_4b5450(state, 0x004B5450u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1 = rd32(g + task + 0x34u);
    const float sc = ldf(g + task + 0x38u);
    const float P[3] = { ldf(g + d1 + 0x14u), ldf(g + d1 + 0x18u), ldf(g + d1 + 0x1Cu) };
    const u8 *m = g + rd32(g + 0x01A557FCu);
    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    if (can_cull && sa2v_shpre_sphere_culled(g, P, 0.0f, __builtin_fabsf(sc) * 2.5f + 4.0f, m)) {
        const uint32_t ctx = rd32(g + 0x02670544u);
        wr32(g + ctx + 0x20u, 0x01681058u);
        wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
        g[0x025EFFCCu] = 1u;
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t ctx = rd32(g + 0x02670544u);
    wr32(g + ctx + 0x20u, 0x01681058u);
    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x84000000u);
    g[0x025EFFCCu] = 0u;
    w15_fog_apply(s, g);
    const int32_t texidx = (int32_t)ldf(g + task + 0x3Cu);
    const uint32_t e = esp0 - 32u;
    wr32(g + e + 28u, rd32(g + 0x008AF004u));
    wr32(g + e + 24u, 0u);
    wr32(g + e + 20u, rd32(g + task + 0x40u));
    stf(g + e + 16u, sc);
    stf(g + e + 12u, sc);
    wr32(g + e +  8u, rd32(g + d1 + 0x10u));
    wr32(g + e +  4u, d1 + 0x14u);
    wr32(g + e,       0x004B54E5u);
    wr32(s + N_ECX, (uint32_t)texidx);
    wr32(s + N_ESP, e);
    sub_491c90(s, 0x00491C90u, g);
    wr32(s + N_ESP, esp0);
    g[0x025EFFCCu] = 1u;
    w15_fog_apply(s, g);
    const uint32_t c2 = rd32(g + 0x02670544u);
    wr32(g + c2 + 0x0Cu, (rd32(g + c2 + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* Death Chamber Hourglass opaque + shape-morph pass (0x6ABF40, 1.67 ms/f): conservative object frustum cull */
void *__wrap_sub_6abf40(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x6ABF40u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1 = rd32(g + task + 0x34u);
    const uint32_t d2 = rd32(g + task + 0x40u);
    const uint32_t M = d2 ? rd32(g + d2 + 0x30u) : 0u;
    const int can_cull = M && (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    if (can_cull) {
        const u8 *cam = g + rd32(g + 0x01A557FCu);
        const float PM[3] = { ldf(g + M + 0x0Cu), ldf(g + M + 0x1Cu), ldf(g + M + 0x2Cu) };
        const float P2[3] = { ldf(g + d1 + 0x14u), ldf(g + d2 + 0x10u), ldf(g + d1 + 0x1Cu) };
        if (sa2v_shpre_sphere_culled(g, PM, 0.0f, 120.0f, cam) &&
            sa2v_shpre_sphere_culled(g, P2, 0.0f, 120.0f, cam)) {
            const uint8_t act = g[d1];
            const int run_fd0 = !(rd32(g + d2 + 0x3Cu) && act == 4u) && act != 1u && act != 2u;
            wr32(g + rd32(g + 0x02670544u) + 0x20u, run_fd0 ? 0x00B9EF28u : 0x00B9F128u);
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }
    return __real_sub_6abf40(state, 0x006ABF40u, memory);
}

/* Death Chamber Hourglass glass shell pass (0x6AC010, 346 us/f): conservative object frustum cull */
void *__wrap_sub_6ac010(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x6AC010u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d2 = rd32(g + task + 0x40u);
    const uint32_t M = d2 ? rd32(g + d2 + 0x30u) : 0u;
    const int can_cull = M && (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    if (can_cull) {
        const u8 *cam = g + rd32(g + 0x01A557FCu);
        const float PM[3] = { ldf(g + M + 0x0Cu), ldf(g + M + 0x1Cu), ldf(g + M + 0x2Cu) };
        if (sa2v_shpre_sphere_culled(g, PM, 0.0f, 120.0f, cam)) {
            wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B9F128u);
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }
    return __real_sub_6ac010(state, 0x006AC010u, memory);
}

/* ============================================================================
 * Wave 23 (rv1215x): Locking ALL 4 remaining bottlenecks
 *   - Shared Boss Health Bar HUD batched native (0x761D80)
 *   - Biolizard zero-alloc 44-node skeleton blend & collision update (0x5266A0, 0x526430)
 *   - Tails 1 ARGB lerp (0x491D00) & Prison Island water mesh (0x76B310)
 *   - Aquatic Mine switch/wheel static-frame sub-entity bake (0x4D9AD0)
 *   - Ring shadow inline-matrix fast loop (0x6C2C70) & spawned ring steady-state tick (0x6C1D20)
 * ============================================================================ */
extern gfn __real_sub_491d00, __real_sub_76b310, __real_sub_761d80;
extern gfn __real_sub_5266a0, __real_sub_526430, __real_sub_4d9ad0, __real_sub_6c1d20;
extern gfn sub_5260f0, sub_526130, sub_526200, sub_5263f0;

static inline void w23_sincos24(const u8 *g, uint32_t ang, float *so, float *co) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float sa, ca;
    if (fr == 0u) {
        switch (q) {
        case 0x000: sa =  ldf(g + 0x008ACF88u + 4u * idx); ca =  ldf(g + 0x008ADF88u - 4u * idx); break;
        case 0x400: sa =  ldf(g + 0x008AEF88u - 4u * idx); ca = -ldf(g + 0x008ABF88u + 4u * idx); break;
        case 0x800: sa = -ldf(g + 0x008AAF88u + 4u * idx); ca = -ldf(g + 0x008AFF88u - 4u * idx); break;
        default:    sa = -ldf(g + 0x008B0F88u - 4u * idx); ca =  ldf(g + 0x008A9F88u + 4u * idx); break;
        }
        *so = sa; *co = ca;
        return;
    }
    float sb, cb;
    switch (q) {
    case 0x000: sa =  ldf(g + 0x008ACF88u + 4u * idx); sb =  ldf(g + 0x008ACF8Cu + 4u * idx);
                ca =  ldf(g + 0x008ADF88u - 4u * idx); cb =  ldf(g + 0x008ADF84u - 4u * idx); break;
    case 0x400: sa =  ldf(g + 0x008AEF88u - 4u * idx); sb =  ldf(g + 0x008AEF84u - 4u * idx);
                ca = -ldf(g + 0x008ABF88u + 4u * idx); cb = -ldf(g + 0x008ABF8Cu + 4u * idx); break;
    case 0x800: sa = -ldf(g + 0x008AAF88u + 4u * idx); sb = -ldf(g + 0x008AAF8Cu + 4u * idx);
                ca = -ldf(g + 0x008AFF88u - 4u * idx); cb = -ldf(g + 0x008AFF84u - 4u * idx); break;
    default:    sa = -ldf(g + 0x008B0F88u - 4u * idx); sb = -ldf(g + 0x008B0F84u - 4u * idx);
                ca =  ldf(g + 0x008A9F88u + 4u * idx); cb =  ldf(g + 0x008A9F8Cu + 4u * idx); break;
    }
    const float w = (float)fr * 0.0625f;
    *so = sa + (sb - sa) * w;
    *co = ca + (cb - ca) * w;
}
static inline void w23_mtx_trans(float M[12], float x, float y, float z) {
    M[3]  += M[0] * x + M[1] * y + M[2]  * z;
    M[7]  += M[4] * x + M[5] * y + M[6]  * z;
    M[11] += M[8] * x + M[9] * y + M[10] * z;
}
static inline void w23_mtx_rotx(const u8 *g, float M[12], uint32_t ang) {
    if (!ang) return;
    float sn, cs; w23_sincos24(g, ang, &sn, &cs); const float ns = -sn;
    const float m1 = M[2]*sn + M[1]*cs, m2 = M[2]*cs + M[1]*ns;
    const float m5 = M[6]*sn + M[5]*cs, m6 = M[6]*cs + M[5]*ns;
    const float m9 = M[10]*sn + M[9]*cs, m10 = M[10]*cs + M[9]*ns;
    M[1] = m1; M[2] = m2; M[5] = m5; M[6] = m6; M[9] = m9; M[10] = m10;
}
static inline void w23_mtx_roty(const u8 *g, float M[12], uint32_t ang) {
    if (!ang) return;
    float sn, cs; w23_sincos24(g, ang, &sn, &cs); const float ns = -sn;
    const float m0 = M[0]*cs + ns*M[2],  m2  = M[2]*cs  + M[0]*sn;
    const float m4 = ns*M[6] + M[4]*cs,  m6  = M[4]*sn  + M[6]*cs;
    const float m8 = ns*M[10] + M[8]*cs, m10 = sn*M[8]  + cs*M[10];
    M[0] = m0; M[2] = m2; M[4] = m4; M[6] = m6; M[8] = m8; M[10] = m10;
}
static inline void w23_mtx_rotz(const u8 *g, float M[12], uint32_t ang) {
    if (!ang) return;
    float sn, cs; w23_sincos24(g, ang, &sn, &cs); const float ns = -sn;
    const float m0 = M[1]*sn + M[0]*cs, m1 = M[1]*cs + M[0]*ns;
    const float m4 = M[5]*sn + M[4]*cs, m5 = M[5]*cs + M[4]*ns;
    const float m8 = M[9]*sn + M[8]*cs, m9 = M[9]*cs + M[8]*ns;
    M[0] = m0; M[1] = m1; M[4] = m4; M[5] = m5; M[8] = m8; M[9] = m9;
}
static inline void w23_mtx_scale(float M[12], float sx, float sy, float sz) {
    M[0] *= sx; M[4] *= sx; M[8]  *= sx;
    M[1] *= sy; M[5] *= sy; M[9]  *= sy;
    M[2] *= sz; M[6] *= sz; M[10] *= sz;
}

/* ---- W23-1: ARGB channel lerp (0x491D00): EAX=c1, EBX=c2, [ESP+4]=float t -> EAX ---- */
static inline uint32_t w23_lerp_argb(uint32_t c1, uint32_t c2, float t) {
    const float a1 = (float)(c1 >> 24), r1 = (float)((c1 >> 16) & 0xFFu), g1 = (float)((c1 >> 8) & 0xFFu), b1 = (float)(c1 & 0xFFu);
    const float a2 = (float)(c2 >> 24), r2 = (float)((c2 >> 16) & 0xFFu), g2 = (float)((c2 >> 8) & 0xFFu), b2 = (float)(c2 & 0xFFu);
    const uint32_t ia = (uint32_t)(int32_t)(a1 + (a2 - a1) * t);
    const uint32_t ir = (uint32_t)(int32_t)(r1 + (r2 - r1) * t);
    const uint32_t ig = (uint32_t)(int32_t)(g1 + (g2 - g1) * t);
    const uint32_t ib = (uint32_t)(int32_t)(b1 + (b2 - b1) * t);
    return ((ia & ~0xFFu) ? 0xFF000000u : (ia << 24)) |
           ((ir & ~0xFFu) ? 0x00FF0000u : (ir << 16)) |
           ((ig & ~0xFFu) ? 0x0000FF00u : (ig <<  8)) |
           ((ib & ~0xFFu) ? 0x000000FFu :  ib);
}
void *__wrap_sub_491d00(void *state, uint32_t pc, void *memory) {
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t c1 = rd32(s + N_EAX), c2 = rd32(s + N_EBX);
    const float t = ldf(g + esp0 + 4u);
    wr32(s + N_EAX, w23_lerp_argb(c1, c2, t));
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- W23-2: Tails 1 Prison Island ocean water mesh (0x76B310): inline ARGB lerp + squared-dist ripple early reject ---- */
void *__wrap_sub_76b310(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x76B310u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_76b310(state, 0x0076B310u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t mdl = rd32(g + 0x009EC858u);
    const uint32_t vlist = rd32(g + mdl);
    wr32(g + 0x01DEFE20u, rd32(g + vlist));
    const uint32_t w4 = rd32(g + vlist + 4u);
    wr32(g + 0x01DEFE24u, w4);
    const int32_t nv_raw = (int32_t)(int16_t)(w4 >> 16);
    const float f_nv = nv_raw > 0 ? (float)nv_raw : 0.0f;
    const int32_t grid = (int32_t)__builtin_sqrtf(f_nv);
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    const int32_t period = grid * 50;
    const uint32_t rem = period > 0 ? (fc % (uint32_t)period) : 0u;
    int32_t row_i = (int32_t)(rem / 50u);
    const float t_row = (float)(rem % 50u) / (float)ldd(g + 0x00905048u);
    const int32_t nrip = (int32_t)rd32(g + 0x01AF01FCu);
    const float k_dist = (float)ldd(g + 0x00905BE0u);
    const float k_inv = k_dist > 0.0f ? (1.0f / k_dist) : 0.0f;
    const float k_atten = (float)ldd(g + 0x009055A8u);
    const float k_one = (float)ldd(g + 0x00904DC0u);
    const float k_ymax = (float)ldd(g + 0x009051E8u);
    const float k_yclamp = ldf(g + 0x009EBA28u);
    const float k_foam = (float)ldd(g + 0x00904E98u);
    /* Pre-pack active ripples + squared outer cutoff so >90% of vertices skip sqrtf */
    struct { float rx, rz, amp, max_d2; int32_t freq, age, dur; float inv_dur; } rip[32];
    int nact = 0;
    if (nrip > 0) {
        const int lim = nrip < 32 ? nrip : 32;
        for (int r = 0; r < lim; r++) {
            const uint32_t base = 0x01A526A0u + 0x18u * (uint32_t)r;
            const int32_t age = (int32_t)rd32(g + base);
            const int32_t dur = (int32_t)rd32(g + base + 4u);
            if (age < 0 || dur <= 0) continue;
            rip[nact].rx = ldf(g + base - 0x10u);
            rip[nact].rz = ldf(g + base - 0x0Cu);
            rip[nact].amp = ldf(g + base - 8u);
            rip[nact].freq = (int32_t)rd32(g + base - 4u);
            rip[nact].age = age;
            rip[nact].dur = dur;
            rip[nact].inv_dur = 1.0f / (float)dur;
            const float md = ((float)age + 1.5f) * k_inv;
            rip[nact].max_d2 = md * md;
            nact++;
        }
    }
    uint32_t src = vlist + 8u, dst = 0x01DEFE28u;
    const uint32_t col_base = vlist + 0x14u;
    for (int32_t iy = 0; iy < grid; iy++, row_i++) {
        const int32_t r0 = (row_i < grid) ? row_i : (row_i - grid);
        const int32_t r1 = (row_i + 1 < grid) ? (row_i + 1) : (row_i + 1 - grid);
        uint32_t cp0 = col_base + ((uint32_t)(r0 * grid) << 4);
        uint32_t cp1 = col_base + ((uint32_t)(r1 * grid) << 4);
        for (int32_t ix = 0; ix < grid; ix++) {
            const float vx = ldf(g + src);
            float vy = ldf(g + src + 4u);
            const float vz = ldf(g + src + 8u);
            *(f32a *)(g + dst) = vx;
            *(f32a *)(g + dst + 8u) = vz;
            float rsum = 0.0f;
            for (int r = 0; r < nact; r++) {
                const float dx = vx - rip[r].rx, dz = vz - rip[r].rz;
                const float d2 = dx * dx + dz * dz;
                if (d2 > rip[r].max_d2) continue;
                const float dist = d2 > 0.0f ? __builtin_sqrtf(d2) : 0.0f;
                const int32_t age_d = rip[r].age - (int32_t)(dist * k_dist);
                if (age_d < 0 || age_d >= rip[r].dur) continue;
                const float env = 1.0f - (float)age_d * rip[r].inv_dur;
                if (env == 0.0f) continue;
                float sn, cs; w23_sincos24(g, (uint32_t)(rip[r].freq * age_d), &sn, &cs);
                const float wave = (sn * env) / (dist * k_atten + k_one);
                rsum += wave;
                float wy = wave * rip[r].amp;
                if (wy > k_ymax) wy = k_yclamp;
                vy = wy;
            }
            *(f32a *)(g + dst + 4u) = vy;
            float foam = rsum * k_foam;
            if (foam > 1.0f) foam = 1.0f; else if (foam < 0.0f) foam = 0.0f;
            const uint32_t c0 = w23_lerp_argb(rd32(g + cp0), rd32(g + cp1), t_row);
            wr32(g + dst + 12u, w23_lerp_argb(c0, 0xD0FFFFFFu, foam));
            src += 16u; dst += 16u; cp0 += 16u; cp1 += 16u;
        }
    }
    wr32(g + dst, rd32(g + src));
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    wr32(g + mdl, 0x01DEFE20u);
    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x009EBB40u);
    const uint32_t pl = rd32(g + mdl + 4u);
    const uint16_t tid = (uint16_t)((fc >> 1) % 20u);
    wr16(g + pl + 0x0Eu, (rd16z(g + pl + 0x0Eu) & 0xC000u) | tid);
    wr32(s + N_EAX, mdl);
    w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x0076B696u);
    wr32(g + mdl, vlist);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- W23-3 / W36: Shared Boss Health Bar HUD (0x761D80): hoisted 2D setup + sub_4291b0 + stitched TRIANGLESTRIP ---- */
extern int sa2v_d3d9_ptcl_draw_up(uint32_t decl_addr, int set_decl, uint32_t count,
                                  uint32_t guest_ptr, uint32_t stride, const void *alias, const void *src) __attribute__((weak));
typedef struct { float x, y, z; uint32_t col; float u, v; } w23_hud_v;
typedef struct { int started, last_fmtE, decl_set; uint32_t last_surf; } w23_hud_sess;

static inline void w23_hud_push_quad(w23_hud_v *vb, uint32_t *nv, float px, float py, float pri,
                                     int sx, int sy, int cx, int cy, float scx, float scy, uint32_t col) {
    const float xL = (px + (float)(-cx) * scx) * pri;
    const float xR = (px + (float)(sx - cx) * scx) * pri;
    const float yT = (py + (float)(-cy) * scy) * pri;
    const float yB = (py + (float)(sy - cy) * scy) * pri;
    uint32_t n = *nv;
    if (n > 0u) {
        vb[n] = vb[n - 1u];
        vb[n + 1u].x = xL; vb[n + 1u].y = yT; vb[n + 1u].z = pri; vb[n + 1u].col = col; vb[n + 1u].u = 0.0f; vb[n + 1u].v = 0.0f;
        n += 2u;
    }
    w23_hud_v *q = vb + n;
    q[0].x = xL; q[0].y = yT; q[0].z = pri; q[0].col = col; q[0].u = 0.0f; q[0].v = 0.0f;
    q[1].x = xL; q[1].y = yB; q[1].z = pri; q[1].col = col; q[1].u = 0.0f; q[1].v = 1.0f;
    q[2].x = xR; q[2].y = yT; q[2].z = pri; q[2].col = col; q[2].u = 1.0f; q[2].v = 0.0f;
    q[3].x = xR; q[3].y = yB; q[3].z = pri; q[3].col = col; q[3].u = 1.0f; q[3].v = 1.0f;
    *nv = n + 4u;
}
static void w23_hud_flush(u8 *s, u8 *g, w23_hud_sess *st, int texid, const w23_hud_v *vb, uint32_t nv) {
    if (nv < 4u) return;
    const uint32_t ctx = rd32(g + 0x02670544u);
    const uint32_t tlist = 0x00A06E40u;
    wr32(g + ctx + 0x20u, tlist);
    const uint32_t tarr = rd32(g + tlist);
    const uint32_t tnode = rd32(g + tarr + (uint32_t)texid * 12u + 8u);
    const uint32_t tsurf = rd32(g + tnode + 0x0Cu);
    const uint32_t surf4 = tsurf + 4u;
    wr32(g + ctx + 8u, surf4);
    wr32(g + ctx + 0x28u, (uint32_t)texid);
    wr32(g + ctx + 0x14u, rd32(g + tsurf));
    if (!st->started) {
        w15_call0(s, g, sub_429070, 0x00429070u, 0x0077D1F2u);
        wr32(g + 0x01A557A4u, 3u);
        wr32(g + 0x01A557A8u, 0u); wr32(g + 0x01A557ACu, 0u); wr32(g + 0x01A557B0u, 0u); wr32(g + 0x01A557B4u, 0u);
        w15_call0(s, g, sub_4293b0, 0x004293B0u, 0x0077D223u);
        w15_call0(s, g, sub_4292e0, 0x004292E0u, 0x0077D228u);
        st->started = 1;
        st->last_surf = surf4;
        st->last_fmtE = (rd32(g + surf4) == 0xEu);
    } else if (surf4 != st->last_surf) {
        const int is_fmtE = (rd32(g + surf4) == 0xEu);
        if (is_fmtE != st->last_fmtE) {
            w15_call0(s, g, sub_4293b0, 0x004293B0u, 0x0077D223u);
            st->last_fmtE = is_fmtE;
        }
        w15_call0(s, g, sub_4291b0, 0x004291B0u, 0x00429479u);
        st->last_surf = surf4;
    }
    const uint32_t base = rd32(g + 0x01933EF8u), off = rd32(g + 0x01933F0Cu);
    const uint32_t bytes = nv * 24u;
    memcpy(g + base + off, vb, bytes);
    wr32(g + 0x01933F0Cu, off + bytes);
    if (w36_ptcl24_draw(g, nv, base + off, NULL)) {
        st->decl_set = 1;
    } else {
        wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u);
        wr32(g + 0x01933F04u, nv);    wr32(g + 0x01933F08u, off);
        wr32(g + 0x01933F10u, 0u);    wr32(g + 0x01933F14u, 0u);
        w15_call0(s, g, sub_41c070, 0x0041C070u, 0x0077D67Bu);
        st->decl_set = 1;
    }
}
void *__wrap_sub_761d80(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x761D80u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1 = rd32(g + task + 0x34u);
    if (!pc24(s) || g[d1] == 3u) return __real_sub_761d80(state, 0x00761D80u, memory);
    if (g[0x0174AFF9u] != 0u) { wr32(s + N_ESP, esp0 + 4u); return memory; }
    const float base_x = (float)((((double)ldf(g + 0x0174BA64u) / ldd(g + 0x009057B8u)) /
                                  ((double)ldf(g + 0x0174BA68u) / ldd(g + 0x009057B0u)) - ldd(g + 0x00904DC0u)) *
                                 ldd(g + 0x00906DC8u) + ldd(g + 0x00906DC0u) - ldd(g + 0x00905090u));
    const float base_y = ldf(g + 0x016CCB9Cu);
    const float base_z = ldf(g + 0x009055D0u);
    const float min_z  = ldf(g + 0x00B087CCu);
    const float pri0   = (base_z < min_z) ? base_z : min_z;
    const float step16 = (float)ldd(g + 0x009052D0u);
    const float scx    = ldf(g + 0x0267031Cu), scy = ldf(g + 0x02670320u);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    g[0x025EFFCCu] = 0u;
    w15_call0(s, g, sub_42a870, 0x0042A870u, 0x00761E73u);
    const uint32_t ctx = rd32(g + 0x02670544u);
    wr32(g + ctx + 0x20u, 0x00A06E40u);
    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    const uint32_t old79c = rd32(g + 0x01A5579Cu);
    wr32(s + N_EAX, 0u);
    w15_call0(s, g, sub_41b1f0, 0x0041B1F0u, 0x0077D0D0u);
    w23_hud_v vb[192];
    w23_hud_sess sess = { 0, 0, 0, 0u };
    /* Part 1: Frame background (batched per texid; texid 3 middle tiles merge into 1 draw!) */
    const double f28k = ldd(g + 0x00904F78u);
    const int8_t cnt = (int8_t)(int32_t)((double)ldf(g + d1 + 0x28u) * f28k + f28k);
    if (cnt > 0 && cnt <= 32) {
        float x = base_x;
        int cur_t = -1; uint32_t nv = 0;
        for (int i = 0; i < (int)cnt; i++) {
            const int tid = (i == 0) ? 5 : (i == 1) ? 4 : (i == (int)cnt - 2) ? 2 : (i == (int)cnt - 1) ? 1 : 3;
            if (tid != cur_t) {
                if (nv) { w23_hud_flush(s, g, &sess, cur_t, vb, nv); nv = 0; }
                cur_t = tid;
            }
            w23_hud_push_quad(vb, &nv, x, base_y, pri0, 16, 16, 8, 8, scx, scy, 0xFFFFFFFFu);
            x -= step16;
        }
        if (nv) w23_hud_flush(s, g, &sess, cur_t, vb, nv);
    }
    /* Part 2: Boss name/emblem (5 quads: texid 10..6) */
    {
        float x = base_x;
        const float y2 = base_y + step16;
        for (int tid = 10; tid >= 6; tid--) {
            uint32_t nv = 0;
            w23_hud_push_quad(vb, &nv, x, y2, pri0, 16, 16, 8, 8, scx, scy, 0xFFFFFFFFu);
            w23_hud_flush(s, g, &sess, tid, vb, nv);
            x -= step16;
        }
    }
    /* Part 3: HP fill bar (all tiles use texid 0 -> 1 single stitched draw!) */
    if (g[d1] != 0u && g[d1] != 3u) {
        float x = base_x - (float)ldd(g + 0x00905008u);
        const float hp = ldf(g + d1 + 0x14u);
        const float thr = ldf(g + 0x008AE554u);
        const int is_low = !(thr < hp) && (int8_t)g[d1] >= 2;
        const uint32_t col = is_low ? 0xFFFF0000u : 0xFF0000FFu;
        const float z1 = base_z + (float)ldd(g + 0x009054B0u);
        const float pri1 = (z1 < min_z) ? z1 : min_z;
        const float c16 = ldf(g + 0x00C71F34u);
        float rem = hp;
        uint32_t nv = 0;
        for (int guard = 0; guard < 32 && rem >= 0.0f; guard++) {
            int sx = 16;
            if (!(c16 < hp)) {
                x -= hp;
                sx = (int)(int16_t)(int32_t)hp;
                rem = min_z;
            } else {
                x -= step16;
                if (!(c16 < rem)) {
                    x += (c16 - rem);
                    rem = min_z;
                }
            }
            w23_hud_push_quad(vb, &nv, x, base_y, pri1, sx, 10, 0, 5, scx, scy, col);
            rem -= step16;
        }
        if (nv) w23_hud_flush(s, g, &sess, 0, vb, nv);
        wr32(g + 0x025EFFD0u, 0u); wr32(g + 0x025EFFD4u, 0u);
        wr32(g + 0x025EFFD8u, 0u); wr32(g + 0x025EFFDCu, 0u);
    }
    if (sess.started) {
        wr32(g + 0x01A557A4u, 0u);
        wr32(g + 0x01933EFCu, 0u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 0u);
        wr32(g + 0x01933F08u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
    }
    wr32(s + N_EAX, old79c);
    w15_call0(s, g, sub_41b1f0, 0x0041B1F0u, 0x0077D686u);
    g[0x025EFFCCu] = 1u;
    if (rd32(g + 0x01A55808u) == 0u) w15_fog_apply(s, g);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- W23-4: Biolizard zero-alloc skeleton blend (0x5266A0) + native collision sphere walk (0x526430) ---- */
static void w23_bio_lerp(u8 *g, uint32_t a, uint32_t b, uint32_t dst, float t) {
    const float u = 1.0f - t;
    while (a && b && dst) {
        for (uint32_t i = 0; i < 3u; i++) {
            const uint32_t po = 8u + 4u * i, ao = 0x14u + 4u * i, so = 0x20u + 4u * i;
            *(f32a *)(g + dst + po) = ldf(g + a + po) * u + ldf(g + b + po) * t;
            const int32_t aa = (int32_t)rd32(g + a + ao), bb = (int32_t)rd32(g + b + ao);
            wr32(g + dst + ao, (uint32_t)(int32_t)((float)aa * u + (float)bb * t));
            wr32(g + dst + so, rd32(g + a + so));
        }
        const uint32_t ca = rd32(g + a + 0x2Cu);
        if (ca) w23_bio_lerp(g, ca, rd32(g + b + 0x2Cu), rd32(g + dst + 0x2Cu), t);
        a = rd32(g + a + 0x30u); b = rd32(g + b + 0x30u); dst = rd32(g + dst + 0x30u);
    }
}
static void w23_bio_coll_rec(u8 *g, uint32_t node, const float parent_m[12], const float inv_m[12], uint32_t special_idx, const uint32_t idx_tbl[32], uint32_t *cur_idx) {
    while (node) {
        float M[12];
        memcpy(M, parent_m, 48);
        w23_mtx_trans(M, ldf(g + node + 8u), ldf(g + node + 0x0Cu), ldf(g + node + 0x10u));
        w23_mtx_rotz(g, M, rd32(g + node + 0x1Cu));
        w23_mtx_roty(g, M, rd32(g + node + 0x18u));
        w23_mtx_rotx(g, M, rd32(g + node + 0x14u));
        w23_mtx_scale(M, ldf(g + node + 0x20u), ldf(g + node + 0x24u), ldf(g + node + 0x28u));
        const uint32_t idx = *cur_idx;
        if (idx == special_idx) {
            const uint32_t mdl = rd32(g + node + 4u);
            const float lx = ldf(g + mdl + 8u), ly = ldf(g + mdl + 0x0Cu), lz = ldf(g + mdl + 0x10u);
            const float wx = M[0]*lx + M[1]*ly + M[2]*lz  + M[3];
            const float wy = M[4]*lx + M[5]*ly + M[6]*lz  + M[7];
            const float wz = M[8]*lx + M[9]*ly + M[10]*lz + M[11];
            *(f32a *)(g + 0x01DCFB98u) = inv_m[0]*wx + inv_m[1]*wy + inv_m[2]*wz  + inv_m[3];
            *(f32a *)(g + 0x01DCFB9Cu) = inv_m[4]*wx + inv_m[5]*wy + inv_m[6]*wz  + inv_m[7];
            *(f32a *)(g + 0x01DCFBA0u) = inv_m[8]*wx + inv_m[9]*wy + inv_m[10]*wz + inv_m[11];
        } else if (idx != 0u) {
            for (uint32_t k = 0; k < 32u; k++) {
                if (idx_tbl[k] != idx) continue;
                const uint32_t ob = 0x013FFAC0u + 12u * k;
                const float ox = ldf(g + ob), oy = ldf(g + ob + 4u), oz = ldf(g + ob + 8u);
                const float wx = M[0]*ox + M[1]*oy + M[2]*oz  + M[3];
                const float wy = M[4]*ox + M[5]*oy + M[6]*oz  + M[7];
                const float wz = M[8]*ox + M[9]*oy + M[10]*oz + M[11];
                const uint32_t db = 0x01DCFB80u + 12u * k;
                *(f32a *)(g + db)      = inv_m[0]*wx + inv_m[1]*wy + inv_m[2]*wz  + inv_m[3];
                *(f32a *)(g + db + 4u) = inv_m[4]*wx + inv_m[5]*wy + inv_m[6]*wz  + inv_m[7];
                *(f32a *)(g + db + 8u) = inv_m[8]*wx + inv_m[9]*wy + inv_m[10]*wz + inv_m[11];
            }
        }
        *cur_idx = idx + 1u;
        const uint32_t ch = rd32(g + node + 0x2Cu);
        if (ch) w23_bio_coll_rec(g, ch, M, inv_m, special_idx, idx_tbl, cur_idx);
        node = rd32(g + node + 0x30u);
    }
}
void *__wrap_sub_526430(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x526430u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_526430(state, 0x00526430u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t root = rd32(g + esp0 + 4u);
    float base_m[12], inv_m[12];
    memcpy(base_m, g + rd32(g + 0x01A557FCu), 48);
    memcpy(inv_m, g + 0x019F60A0u, 48);
    uint32_t idx_tbl[32];
    memcpy(idx_tbl, g + 0x019F60D8u, 128);
    uint32_t cur_idx = rd32(g + 0x019F60D0u);
    w23_bio_coll_rec(g, root, base_m, inv_m, rd32(g + 0x019F60E0u), idx_tbl, &cur_idx);
    wr32(g + 0x019F60D0u, cur_idx);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}
static inline uint32_t w23_bio_call_5260f0(u8 *s, u8 *g, uint32_t edx_arg) {
    wr32(s + N_EDX, edx_arg);
    w15_call0(s, g, sub_5260f0, 0x005260F0u, 0x005266DDu);
    return rd32(s + N_EAX);
}
static inline uint32_t w23_bio_call_526130(u8 *s, u8 *g, uint32_t arg) {
    const uint32_t esp0 = rd32(s + N_ESP), e = esp0 - 8u;
    wr32(g + e + 4u, arg); wr32(g + e, 0x005266BCu);
    wr32(s + N_ESP, e);
    sub_526130(s, 0x00526130u, g);
    wr32(s + N_ESP, esp0);
    return rd32(s + N_EAX);
}
static inline void w23_bio_call_526200(u8 *s, u8 *g, uint32_t arg) {
    const uint32_t esp0 = rd32(s + N_ESP), e = esp0 - 8u;
    wr32(g + e + 4u, arg); wr32(g + e, 0x0052673Du);
    wr32(s + N_ESP, e);
    sub_526200(s, 0x00526200u, g);
    wr32(s + N_ESP, esp0);
}
static inline void w23_bio_call_5263f0(u8 *s, u8 *g, uint32_t mot, float frame, uint32_t tree) {
    const uint32_t esp0 = rd32(s + N_ESP), e = esp0 - 12u;
    wr32(g + e + 8u, tree);
    stf(g + e + 4u, frame);
    wr32(g + e, 0x0052670Eu);
    wr32(s + N_ECX, mot);
    wr32(s + N_ESP, e);
    sub_5263f0(s, 0x005263F0u, g);
    wr32(s + N_ESP, esp0);
}
void *__wrap_sub_5266a0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x5266A0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_5266a0(state, 0x005266A0u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t esi = rd32(s + N_EAX);
    const float blend_t = ldf(g + esp0 + 4u);
    const uint32_t out_root = rd32(g + 0x019F60D4u);
    if (!out_root) return __real_sub_5266a0(state, 0x005266A0u, memory);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    /* Cache 4 reusable guest NJS_OBJECT clones ONCE per Biolizard load (ZERO per-frame malloc / 0x425B50 deferred-free!) */
    static uint32_t s_bio_root, s_bio_t[4];
    if (s_bio_root != out_root) {
        if (s_bio_root) for (int k = 0; k < 4; k++) if (s_bio_t[k]) { w23_bio_call_526200(s, g, s_bio_t[k]); s_bio_t[k] = 0u; }
        for (int k = 0; k < 4; k++) s_bio_t[k] = w23_bio_call_526130(s, g, 0x013F8320u);
        s_bio_root = out_root;
    }
    const uint32_t tA = s_bio_t[0], tB = s_bio_t[1], tC = s_bio_t[2], tD = s_bio_t[3];
    if (g[esi] & 2u) {
        const uint32_t m0 = rd32(g + esi + 0x2Cu);
        const uint32_t alt0 = w23_bio_call_5260f0(s, g, m0);
        if (alt0) {
            w23_bio_call_5263f0(s, g, m0,   ldf(g + esi + 0x1Cu), tC);
            w23_bio_call_5263f0(s, g, alt0, ldf(g + esi + 0x1Cu), tD);
            w23_bio_lerp(g, tC, tD, tA, blend_t);
        } else {
            w23_bio_call_5263f0(s, g, m0, ldf(g + esi + 0x1Cu), tA);
        }
        const uint32_t m1 = rd32(g + esi + 0x44u);
        const uint32_t alt1 = w23_bio_call_5260f0(s, g, m1);
        if (alt1) {
            w23_bio_call_5263f0(s, g, m1,   ldf(g + esi + 0x34u), tC);
            w23_bio_call_5263f0(s, g, alt1, ldf(g + esi + 0x34u), tD);
            w23_bio_lerp(g, tC, tD, tB, blend_t);
        } else {
            w23_bio_call_5263f0(s, g, m1, ldf(g + esi + 0x34u), tB);
        }
        w23_bio_lerp(g, tA, tB, out_root, ldf(g + esi + 0x14u));
    } else {
        const uint32_t m0 = rd32(g + esi + 0x2Cu);
        const uint32_t alt0 = w23_bio_call_5260f0(s, g, m0);
        if (alt0) {
            w23_bio_call_5263f0(s, g, m0,   ldf(g + esi + 0x1Cu), tC);
            w23_bio_call_5263f0(s, g, alt0, ldf(g + esi + 0x1Cu), tD);
            w23_bio_lerp(g, tC, tD, out_root, blend_t);
        } else {
            w23_bio_call_5263f0(s, g, m0, ldf(g + esi + 0x1Cu), out_root);
        }
    }
    w15_call0(s, g, sub_42d340, 0x0042D340u, 0x005268A4u);
    {
        const uint32_t e = esp0 - 12u;
        wr32(g + e + 8u, 0x0042D650u);
        wr32(g + e + 4u, out_root);
        wr32(g + e,      0x005268AFu);
        wr32(s + N_ESP, e);
        sub_42eb30(s, 0x0042EB30u, g);
        wr32(s + N_ESP, esp0);
    }
    /* Native collision sphere walk (tail call 0x526430) */
    {
        float base_m[12], inv_m[12];
        memcpy(base_m, g + rd32(g + 0x01A557FCu), 48);
        memcpy(inv_m, g + 0x019F60A0u, 48);
        uint32_t idx_tbl[32];
        memcpy(idx_tbl, g + 0x019F60D8u, 128);
        uint32_t cur_idx = 0u;
        w23_bio_coll_rec(g, out_root, base_m, inv_m, rd32(g + 0x019F60E0u), idx_tbl, &cur_idx);
        wr32(g + 0x019F60D0u, cur_idx);
    }
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- W23-5: Aquatic Mine switch/wheel (0x4D9AD0): sub-entity bake static frame [0x161867C] + inline matrix wheel ---- */
void *__wrap_sub_4d9ad0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x4D9AD0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_4d9ad0(state, 0x004D9AD0u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1 = rd32(g + task + 0x34u);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x016175F4u);
    const uint32_t mtop0 = rd32(g + 0x01A557FCu), mtop1 = mtop0 + 0x30u;
    const uint32_t mcur = (mtop1 <= rd32(g + 0x02670588u)) ? mtop1 : mtop0;
    float M[12];
    memcpy(M, g + mtop0, 48);
    w23_mtx_trans(M, ldf(g + d1 + 0x14u), ldf(g + d1 + 0x18u), ldf(g + d1 + 0x1Cu));
    w23_mtx_rotz(g, M, rd32(g + d1 + 0x10u));
    w23_mtx_roty(g, M, rd32(g + d1 + 0x0Cu));
    w23_mtx_rotx(g, M, rd32(g + d1 + 8u));
    memcpy(g + mcur, M, 48);
    wr32(g + 0x01A557FCu, mcur);
    /* Part 1: 100% static switch frame [0x161867C] -> sub-entity bake in OBJWORLD! */
    int ow_s = 0;
    if (sa2v_ow_sub_pre) {
        uint32_t sig = rd32(g + d1 + 0x14u) * 2654435761u ^ rd32(g + d1 + 0x18u) * 2246822519u ^ rd32(g + d1 + 0x1Cu) * 3266489917u;
        sig ^= rd32(g + d1 + 8u) * 668265263u ^ rd32(g + d1 + 0x0Cu) * 374761393u ^ rd32(g + d1 + 0x10u) * 2654435761u;
        ow_s = sa2v_ow_sub_pre(g, task, 0x4D9AD0u, sig);
    }
    if (ow_s != 1) {
        wr32(s + N_EAX, rd32(g + 0x0161867Cu));
        w15_call0(s, g, sub_4932c0, 0x004932C0u, 0x004D9B6Du);
        if (ow_s == 2) sa2v_ow_sub_post(g);
    }
    /* Part 2: spinning wheel [0x16186A4] (Wave 32: sub-entity bake keyed on task+1 & wheel Z-angle) */
    const uint32_t obj2 = rd32(g + 0x016186A4u);
    const uint32_t wrot = rd16z(g + d1 + 6u);
    int ow_s2 = 0;
    if (d1) {
        uint32_t sig2 = rd32(g + d1 + 0x14u) * 2654435761u ^ rd32(g + d1 + 0x18u) * 2246822519u ^ rd32(g + d1 + 0x1Cu) * 3266489917u;
        sig2 ^= rd32(g + d1 + 8u) * 668265263u ^ rd32(g + d1 + 0x0Cu) * 374761393u ^ rd32(g + d1 + 0x10u) * 2654435761u;
        sig2 ^= wrot * 2246822519u ^ 0x5A5A5A5Au;
        ow_s2 = sa2v_ow_sub_pre(g, task + 1u, 0x4D9AD0u, sig2);
    }
    if (ow_s2 != 1) {
        w23_mtx_trans(M, ldf(g + obj2 + 8u), ldf(g + obj2 + 0x0Cu), ldf(g + obj2 + 0x10u));
        w23_mtx_rotz(g, M, wrot);
        memcpy(g + mcur, M, 48);
        wr32(s + N_EAX, rd32(g + obj2 + 4u));
        w15_call0(s, g, sub_4932c0, 0x004932C0u, 0x004D9BB2u);
        if (ow_s2 == 2) sa2v_ow_sub_post(g);
    }
    wr32(g + 0x01A557FCu, mtop0);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- W23-6: Fast native Ring Shadow Display loop (0x6C2C70): inline 3x4 matrix math (eliminates 6x matrix CALLs/ring) ---- */
static void w23_6c2c70_fast(u8 *s, u8 *g) {
    const uint32_t esp0 = rd32(s + N_ESP);
    if (g[0x0174AFFDu] != 0u) { wr32(s + N_ESP, esp0 + 4u); return; }
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t fog_flag = rd32(g + 0x01AEFE64u);
    if (fog_flag) {
        g[0x025EFFCCu] = 0u;
        w15_call0(s, g, sub_42a870, 0x0042A870u, 0x006C2C95u);
    }
    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B56374u);
    const uint32_t mtop0 = rd32(g + 0x01A557FCu), mtop1 = mtop0 + 0x30u;
    const uint32_t mcur = (mtop1 <= rd32(g + 0x02670588u)) ? mtop1 : mtop0;
    float base_m[12];
    memcpy(base_m, g + mtop0, 48);
    wr32(g + 0x01A557FCu, mcur);
    const double y_min = ldd(g + 0x00906480u), y_max = ldd(g + 0x00905878u);
    const float y_off = ldf(g + 0x0165DFD4u), sx = ldf(g + 0x00DF21B4u), sz = ldf(g + 0x00DF23F4u);
    const int do_cull = (rd32(g + 0x025F02D8u) & 0x100u) != 0u;
    const float f564 = ldf(g + 0x02670564u), f560 = ldf(g + 0x02670560u);
    const float f568 = ldf(g + 0x02670568u), f56C = ldf(g + 0x0267056Cu);
    const float f570 = ldf(g + 0x02670570u), f574 = ldf(g + 0x02670574u);
    const float fk0  = ldf(g + 0x02670300u), fk4  = ldf(g + 0x02670304u);
    const int cull_ok = do_cull && f564 > 0.0f && f560 > f564;
    /* Wave 35A: 0x00B58288 (kyotu32_marukage) has n_opaque=0, n_xlu=1 -> draws nothing if bit 1 clear;
     * when unlit/non-shadow/standard material, batch ALL visible ring shadows into ONE stitched TRIANGLESTRIP DrawPrimitiveUP! */
    if (g[0x025EFEE0u] & 2u) {
        extern int sa2v_d3d9_ptcl_draw_up(uint32_t decl_addr, int set_decl, uint32_t count, uint32_t guest_ptr, uint32_t stride, const void *alias, const void *src) __attribute__((weak));
        /* Wave 73: _nj_control_3d_flag_ (0x25F02D8) has bit 0x20 (OFFSET_MATERIAL) set by default on every frame!
         * Treat 0x20 with zero acc[0..3] as standard material so the 1-draw ring shadow batcher actually runs! */
        const uint8_t c3d_m = g[0x025F02D8u] & 0x30u;
        const int mat_ok = (c3d_m == 0u) ||
            (c3d_m == 0x20u && (((rd32(g + 0x025EFFD0u) | rd32(g + 0x025EFFD4u) |
                                  rd32(g + 0x025EFFD8u) | rd32(g + 0x025EFFDCu)) & 0x7FFFFFFFu) == 0u));
        const uint32_t tarr_ = rd32(g + 0x00B56374u);
        const uint32_t t0_ = (tarr_ >= 0x10000u) ? rd32(g + tarr_ + 8u) : 0u;
        const uint32_t th_ = (t0_ >= 0x10000u) ? rd32(g + t0_ + 0x0Cu) : 0u;
        const int batch_ok = (&sa2v_d3d9_ptcl_draw_up != NULL) && (rd32(g + 0x01A55798u) == 0u) &&
                             (g[0x01A55709u] == 0u) && mat_ok && (th_ >= 0x10000u);
        if (batch_ok) {
            typedef struct { float x, y, z; uint32_t col; float u, v; } rs_qv;
            static rs_qv rs_buf[256 * 6];
            uint32_t nv = 0u;
            int setup_done = 0;
            uint32_t sv_c0c = 0u;
            const uint32_t ctx = rd32(g + 0x02670544u);
            const uint32_t col = 0x80B2B2B2u;
            const float u0 = 254.0f / 256.0f, u1 = 2.0f / 256.0f, v0 = 1.0f / 256.0f, v1 = 253.0f / 256.0f;
            for (uint32_t ent = rd32(g + 0x01AEFD80u); ent != 0u; ent = rd32(g + ent + 0x30u)) {
                const float fy = ldf(g + ent + 0x44u);
                if (!((double)fy > y_min && (double)fy < y_max)) continue;
                const float px = ldf(g + ent + 8u), pz = ldf(g + ent + 0x10u);
                if (cull_ok) {
                    const float py = fy + y_off;
                    const float vz = base_m[8]*px + base_m[9]*py + base_m[10]*pz + base_m[11];
                    const float r_sh = 16.0f, d = r_sh - vz;
                    if (d < f564 || -vz - r_sh > f560) continue;
                    const float vx = base_m[0]*px + base_m[1]*py + base_m[2]*pz + base_m[3];
                    if (fk0 * (vx - r_sh) > f568 * d || fk0 * (vx + r_sh) < f56C * d) continue;
                    const float vy = base_m[4]*px + base_m[5]*py + base_m[6]*pz + base_m[7];
                    if (fk4 * (vy + r_sh) > f570 * d || fk4 * (vy - r_sh) < f574 * d) continue;
                }
                if (nv + 6u > 256u * 6u) {
                    if (!setup_done) {
                        const uint32_t t0 = rd32(g + rd32(g + 0x00B56374u) + 8u);
                        const uint32_t th = rd32(g + t0 + 0x0Cu);
                        sv_c0c = rd32(g + ctx + 0x0Cu);
                        wr32(g + ctx + 0x08u, th + 4u); wr32(g + ctx + 0x28u, 0u); wr32(g + ctx + 0x14u, rd32(g + th));
                        wr32(g + ctx + 0x0Cu, (sv_c0c & 0x03FFFFFFu) | 0x94000000u);
                        static const float id16[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
                        memcpy(g + 0x01AF1160u, id16, 64);
                        wr32(s + N_EAX, 0x01AF1160u);
                        uint32_t e_ = rd32(s + N_ESP) - 4u; wr32(g + e_, rd32(g + 0x01A557BCu)); wr32(s + N_ESP, e_);
                        w15_call0(s, g, sub_424350, 0x00424350u, 0x006C2DD6u);
                        wr32(s + N_EAX, 1u); w15_call0(s, g, sub_41b1f0, 0x0041B1F0u, 0x006C2DD6u);
                        w15_call0(s, g, sub_4293b0, 0x004293B0u, 0x006C2DD6u);
                        w15_call0(s, g, sub_4292e0, 0x004292E0u, 0x006C2DD6u);
                        wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & ~0x100000u);
                        setup_done = 1;
                    }
                    if (!w36_ptcl24_draw(g, nv, rd32(g + 0x01933EF8u), rs_buf)) {
                        const uint32_t base_ = rd32(g + 0x01933EF8u), off_ = rd32(g + 0x01933F0Cu);
                        memcpy(g + base_ + off_, rs_buf, nv * 24u);
                        wr32(g + 0x01933F0Cu, off_ + nv * 24u);
                        wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, nv);
                        wr32(g + 0x01933F08u, off_);  wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
                        w15_call0(s, g, sub_41c070, 0x0041C070u, 0x006C2DD6u);
                    }
                    nv = 0u;
                }
                float M[12];
                memcpy(M, base_m, 48);
                w23_mtx_trans(M, px, fy, pz);
                w23_mtx_rotz(g, M, rd32(g + ent + 0x40u));
                w23_mtx_rotx(g, M, rd32(g + ent + 0x38u));
                w23_mtx_roty(g, M, rd32(g + ent + 0x3Cu));
                w23_mtx_trans(M, 0.0f, y_off, 0.0f);
                w23_mtx_scale(M, sx, 1.0f, sz);
                const float cx = M[3], cy = M[7], cz = M[11];
                const float ux = 5.0f * M[0], uy = 5.0f * M[4], uz = 5.0f * M[8];
                const float zx = 5.0f * M[2], zy = 5.0f * M[6], zz = 5.0f * M[10];
                const rs_qv q[4] = {
                    { cx - ux - zx, cy - uy - zy, cz - uz - zz, col, u0, v0 },
                    { cx + ux - zx, cy + uy - zy, cz + uz - zz, col, u1, v0 },
                    { cx - ux + zx, cy - uy + zy, cz - uz + zz, col, u0, v1 },
                    { cx + ux + zx, cy + uy + zy, cz + uz + zz, col, u1, v1 },
                };
                if (nv > 0u) { rs_buf[nv] = rs_buf[nv - 1u]; rs_buf[nv + 1u] = q[0]; nv += 2u; }
                memcpy(&rs_buf[nv], q, sizeof q); nv += 4u;
            }
            if (nv > 0u) {
                if (!setup_done) {
                    const uint32_t t0 = rd32(g + rd32(g + 0x00B56374u) + 8u);
                    const uint32_t th = rd32(g + t0 + 0x0Cu);
                    sv_c0c = rd32(g + ctx + 0x0Cu);
                    wr32(g + ctx + 0x08u, th + 4u); wr32(g + ctx + 0x28u, 0u); wr32(g + ctx + 0x14u, rd32(g + th));
                    wr32(g + ctx + 0x0Cu, (sv_c0c & 0x03FFFFFFu) | 0x94000000u);
                    static const float id16[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
                    memcpy(g + 0x01AF1160u, id16, 64);
                    wr32(s + N_EAX, 0x01AF1160u);
                    uint32_t e_ = rd32(s + N_ESP) - 4u; wr32(g + e_, rd32(g + 0x01A557BCu)); wr32(s + N_ESP, e_);
                    w15_call0(s, g, sub_424350, 0x00424350u, 0x006C2DD6u);
                    wr32(s + N_EAX, 1u); w15_call0(s, g, sub_41b1f0, 0x0041B1F0u, 0x006C2DD6u);
                    w15_call0(s, g, sub_4293b0, 0x004293B0u, 0x006C2DD6u);
                    w15_call0(s, g, sub_4292e0, 0x004292E0u, 0x006C2DD6u);
                    wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & ~0x100000u);
                    setup_done = 1;
                }
                if (!w36_ptcl24_draw(g, nv, rd32(g + 0x01933EF8u), rs_buf)) {
                    const uint32_t base_ = rd32(g + 0x01933EF8u), off_ = rd32(g + 0x01933F0Cu);
                    memcpy(g + base_ + off_, rs_buf, nv * 24u);
                    wr32(g + 0x01933F0Cu, off_ + nv * 24u);
                    wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, nv);
                    wr32(g + 0x01933F08u, off_);  wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
                    w15_call0(s, g, sub_41c070, 0x0041C070u, 0x006C2DD6u);
                }
            }
            if (setup_done) {
                wr32(g + ctx + 0x0Cu, sv_c0c);
                const uint32_t dev_ = rd32(g + 0x01A557C0u);
                if (dev_ >= 0x10000u) {
                    const uint32_t vfn_5c_ = rd32(g + rd32(g + dev_) + 0x5Cu);
                    const uint32_t esp_sv_ = rd32(s + N_ESP), ecx_sv_ = rd32(s + N_ECX);
                    uint32_t e_ = esp_sv_ - 12u;
                    wr32(g + e_, 0xFFFFFFF0u); wr32(g + e_ + 4u, 6u); wr32(g + e_ + 8u, 1u);
                    wr32(s + N_ECX, dev_); wr32(s + N_ESP, e_);
                    __remill_function_call(s, vfn_5c_, g);
                    wr32(s + N_ECX, ecx_sv_); wr32(s + N_ESP, esp_sv_);
                }
            }
        } else {
            for (uint32_t ent = rd32(g + 0x01AEFD80u); ent != 0u; ent = rd32(g + ent + 0x30u)) {
                const float fy = ldf(g + ent + 0x44u);
                if (!((double)fy > y_min && (double)fy < y_max)) continue;
                const float px = ldf(g + ent + 8u), pz = ldf(g + ent + 0x10u);
                if (cull_ok) {
                    const float py = fy + y_off;
                    const float vz = base_m[8]*px + base_m[9]*py + base_m[10]*pz + base_m[11];
                    const float r_sh = 16.0f, d = r_sh - vz;
                    if (d < f564 || -vz - r_sh > f560) continue;
                    const float vx = base_m[0]*px + base_m[1]*py + base_m[2]*pz + base_m[3];
                    if (fk0 * (vx - r_sh) > f568 * d || fk0 * (vx + r_sh) < f56C * d) continue;
                    const float vy = base_m[4]*px + base_m[5]*py + base_m[6]*pz + base_m[7];
                    if (fk4 * (vy + r_sh) > f570 * d || fk4 * (vy - r_sh) < f574 * d) continue;
                }
                float M[12];
                memcpy(M, base_m, 48);
                w23_mtx_trans(M, px, fy, pz);
                w23_mtx_rotz(g, M, rd32(g + ent + 0x40u));
                w23_mtx_rotx(g, M, rd32(g + ent + 0x38u));
                w23_mtx_roty(g, M, rd32(g + ent + 0x3Cu));
                w23_mtx_trans(M, 0.0f, y_off, 0.0f);
                w23_mtx_scale(M, sx, 1.0f, sz);
                memcpy(g + mcur, M, 48);
                wr32(s + N_EBX, 0x00B58288u);
                w15_call0(s, g, sub_42b5a0, 0x0042B5A0u, 0x006C2DD6u);
            }
        }
    }
    wr32(g + 0x01A557FCu, mtop0);
    if (fog_flag) {
        g[0x025EFFCCu] = 1u;
        w15_call0(s, g, sub_42a870, 0x0042A870u, 0x006C2E45u);
    }
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
}

/* ---- W23-7 / W80: Dropped/group ring tick fast path (0x6C1D20, mode 1 bouncing + mode 2 settled rings) ---- */
extern int sa2v_probe_floor_y(void *state, u8 *g, uint32_t esp0, float px, float py, float pz,
                              float *out_y, int32_t *out_ax, int32_t *out_az);
static inline void w80_sincos(const u8 *g, uint32_t ang, float *sn, float *cs) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu;
    const uint32_t q = idx & 0xC00u, fr = ang & 0xFu;
    float sa, sb, ca, cb;
    switch (q) {
    case 0x000u: sa =  ldf(g + 0x008ACF88u + 4u * idx); sb = fr ?  ldf(g + 0x008ACF8Cu + 4u * idx) : 0.0f;
                 ca =  ldf(g + 0x008ADF88u - 4u * idx); cb = fr ?  ldf(g + 0x008ADF84u - 4u * idx) : 0.0f; break;
    case 0x400u: sa =  ldf(g + 0x008AEF88u - 4u * idx); sb = fr ?  ldf(g + 0x008AEF84u - 4u * idx) : 0.0f;
                 ca = -ldf(g + 0x008ABF88u + 4u * idx); cb = fr ? -ldf(g + 0x008ABF8Cu + 4u * idx) : 0.0f; break;
    case 0x800u: sa = -ldf(g + 0x008AAF88u + 4u * idx); sb = fr ? -ldf(g + 0x008AAF8Cu + 4u * idx) : 0.0f;
                 ca = -ldf(g + 0x008AFF88u - 4u * idx); cb = fr ? -ldf(g + 0x008AFF84u - 4u * idx) : 0.0f; break;
    default:     sa = -ldf(g + 0x008B0F88u - 4u * idx); sb = fr ? -ldf(g + 0x008B0F84u - 4u * idx) : 0.0f;
                 ca =  ldf(g + 0x008A9F88u + 4u * idx); cb = fr ?  ldf(g + 0x008A9F8Cu + 4u * idx) : 0.0f; break;
    }
    *sn = fr ? ((sb - sa) * ((float)fr * 0.0625f) + sa) : sa;
    *cs = fr ? ((cb - ca) * ((float)fr * 0.0625f) + ca) : ca;
}
static inline float w80_clamp4(float v) {
    if (v < -4.0f) return -4.0f;
    if (v >  4.0f) return  4.0f;
    return v;
}
void *__wrap_sub_6c1d20(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x6C1D20u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1 = rd32(g + task + 0x34u);
    const uint8_t st = d1 ? g[d1] : 0u;
    if (!pc24(s) || (st != 1u && st != 2u)) return __real_sub_6c1d20(state, 0x006C1D20u, memory);
    const uint32_t coll = rd32(g + d1 + 0x2Cu);
    if (!coll || (g[coll + 4u] & 1u)) return __real_sub_6c1d20(state, 0x006C1D20u, memory);
    const uint32_t w3c = rd32(g + task + 0x3Cu);
    if (!w3c) return __real_sub_6c1d20(state, 0x006C1D20u, memory);
    const uint32_t d2 = (st == 1u) ? rd32(g + task + 0x40u) : 0u;
    if (st == 1u) {
        if (!d2) return __real_sub_6c1d20(state, 0x006C1D20u, memory);
        /* Only take native state-1 fast path for standard -Y gravity (99.9% of stages); unusual gravity falls back */
        if (!(ldf(g + 0x01DE94A4u) < -0.9f)) return __real_sub_6c1d20(state, 0x006C1D20u, memory);
    }
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    /* ClipObject(task, range) */
    {
        const uint32_t set_p = rd32(g + task + 0x30u);
        const float rng = set_p ? ldf(g + set_p + 0x0Cu) : ldf(g + 0x00905BA0u);
        const uint32_t e = esp0 - 8u;
        stf(g + e + 4u, rng);
        wr32(g + e, 0x006C1D5Du);
        wr32(s + N_EDX, task);
        wr32(s + N_ESP, e);
        sub_488c80(s, 0x00488C80u, g);
        wr32(s + N_ESP, esp0);
        if (rd32(s + N_EAX) != 0u) {
            wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }
    const uint32_t ent = rd32(g + task + 0x4Cu);
    const int tick_ok = (rd32(g + w3c + 0x0Cu) != 0u) || (g[0x0174AFF7u] == 0u);
    if (ent) {
        wr32(g + ent + 8u, rd32(g + d1 + 0x14u));
        wr32(g + ent + 0x0Cu, rd32(g + d1 + 0x18u));
        wr32(g + ent + 0x10u, rd32(g + d1 + 0x1Cu));
        const float spin = ldf(g + w3c + 4u);
        const double k_ang = ldd(g + 0x00905528u);
        const uint32_t iang = (uint32_t)(int32_t)((double)spin * k_ang);
        wr32(g + ent + 0x18u, iang);
        wr32(g + ent + 0x38u, rd32(g + d1 + 8u));
        wr32(g + ent + 0x3Cu, iang);
        wr32(g + ent + 0x40u, rd32(g + d1 + 0x10u));
        if (st == 1u) {
            *(f32a *)(g + ent + 0x44u) = ldf(g + d2) + (float)ldd(g + 0x00904EB0u);
            if (!tick_ok) {
                const uint32_t fl = rd32(g + ent);
                wr32(g + ent, ((int8_t)g[d1 + 1u] <= 0x2E) ? (fl | 8u) : (fl & ~8u));
            }
        } else {
            *(f32a *)(g + ent + 0x44u) = ldf(g + w3c + 8u) + (float)ldd(g + 0x00904EB0u);
            const uint32_t fl = rd32(g + ent);
            wr32(g + ent, (g[d1 + 6u] & 2u) ? (fl & ~8u) : (fl | 8u));
        }
    }
    if (st == 1u) {
        if (tick_ok) {
            *(f32a *)(g + w3c + 4u) = ldf(g + w3c + 4u) + (float)ldd(g + 0x00905010u);
        }
        /* Floor probe every 8 frames (single-axis -Y probe matching 0x495390 slot 2) */
        const float pt = ldf(g + d2 + 4u) - 1.0f;
        stf(g + d2 + 4u, pt);
        if (pt < 0.0f) {
            const float gx = ldf(g + 0x01DE94A0u), gy = ldf(g + 0x01DE94A4u), gz = ldf(g + 0x01DE94A8u);
            const float ppx = ldf(g + d1 + 0x14u) - 3.44f * gx;
            const float ppy = ldf(g + d1 + 0x18u) - 3.44f * gy;
            const float ppz = ldf(g + d1 + 0x1Cu) - 3.44f * gz;
            float fy = 0.0f; int32_t ax = 0, az = 0;
            if (sa2v_probe_floor_y(s, g, esp0, ppx, ppy, ppz, &fy, &ax, &az)) {
                stf(g + d2, fy);
                wr32(g + d1 + 8u, (uint32_t)ax);
                wr32(g + d1 + 0x10u, (uint32_t)az);
            } else {
                stf(g + d2, ldf(g + d1 + 0x18u) - 100.0f);
            }
            stf(g + d2 + 4u, 8.0f);
        }
        if (tick_ok) {
            const uint16_t t = (uint16_t)(rd16z(g + d1 + 6u) + 1u);
            wr16(g + d1 + 6u, t);
            if (t > 0xF0u) {
                g[d1] = 2u;
                wr32(g + w3c + 8u, rd32(g + d2));
                wr16(g + d1 + 6u, 0u);
                stf(g + d1 + 0x20u, 0.0f);
                stf(g + d1 + 0x28u, 0.0f);
                wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
                wr32(s + N_ESP, esp0 + 4u);
                return memory;
            }
            const float gx = ldf(g + 0x01DE94A0u), gy = ldf(g + 0x01DE94A4u), gz = ldf(g + 0x01DE94A8u);
            const float fpx = ldf(g + d1 + 0x14u), fpy = ldf(g + d2), fpz = ldf(g + d1 + 0x1Cu);
            float vx = w80_clamp4(ldf(g + d1 + 0x20u) + 0.08f * gx);
            float vy = w80_clamp4(ldf(g + d1 + 0x24u) + 0.08f * gy);
            float vz = w80_clamp4(ldf(g + d1 + 0x28u) + 0.08f * gz);
            float px = ldf(g + d1 + 0x14u) + vx;
            float py = ldf(g + d1 + 0x18u) + vy;
            float pz = ldf(g + d1 + 0x1Cu) + vz;
            vx *= 0.995f; vy *= 0.995f; vz *= 0.995f;
            const uint32_t rx = rd32(g + d1 + 8u), rz = rd32(g + d1 + 0x10u);
            if ((rx | rz) == 0u) {
                const float ly = py - fpy;
                if (ly < 3.44f) {
                    py = fpy + 3.44f;
                    vy = (vy < 0.0f ? -vy : vy) * 0.4f;
                    vx *= 0.95f; vz *= 0.95f;
                }
            } else {
                float sx, cx, sz, cz;
                w80_sincos(g, (uint32_t)(-(int32_t)rx), &sx, &cx);
                w80_sincos(g, (uint32_t)(-(int32_t)rz), &sz, &cz);
                /* R = Rx(-rx) * Rz(-rz) */
                const float r00 = cz,       r01 = -sz,      r02 = 0.0f;
                const float r10 = cx * sz,  r11 = cx * cz,  r12 = -sx;
                const float r20 = sx * sz,  r21 = sx * cz,  r22 = cx;
                const float dx = px - fpx, dy = py - fpy, dz = pz - fpz;
                const float lpx = r00 * dx + r01 * dy;
                float lpy       = r10 * dx + r11 * dy + r12 * dz;
                const float lpz = r20 * dx + r21 * dy + r22 * dz;
                if (lpy < 3.44f) {
                    float lvx = r00 * vx + r01 * vy;
                    float lvy = r10 * vx + r11 * vy + r12 * vz;
                    float lvz = r20 * vx + r21 * vy + r22 * vz;
                    lpy = 3.44f;
                    lvy = (lvy < 0.0f ? -lvy : lvy) * 0.4f;
                    lvx *= 0.95f; lvz *= 0.95f;
                    px = fpx + r00 * lpx + r10 * lpy + r20 * lpz;
                    py = fpy + r01 * lpx + r11 * lpy + r21 * lpz;
                    pz = fpz + r02 * lpx + r12 * lpy + r22 * lpz;
                    vx = r00 * lvx + r10 * lvy + r20 * lvz;
                    vy = r01 * lvx + r11 * lvy + r21 * lvz;
                    vz = r02 * lvx + r12 * lvy + r22 * lvz;
                }
            }
            stf(g + d1 + 0x14u, px); stf(g + d1 + 0x18u, py); stf(g + d1 + 0x1Cu, pz);
            stf(g + d1 + 0x20u, vx); stf(g + d1 + 0x24u, vy); stf(g + d1 + 0x28u, vz);
            g[d1 + 1u] = (uint8_t)(g[d1 + 1u] + 1u);
        }
        if ((int8_t)g[d1 + 1u] > 0x2E) {
            g[d1 + 1u] = 0x2Fu;
            const float sv_y = ldf(g + d1 + 0x18u);
            *(f32a *)(g + d1 + 0x18u) = sv_y + (float)ldd(g + 0x009073C8u);
            wr32(s + N_ESI, task);
            w15_call0(s, g, sub_47e750, 0x0047E750u, 0x006C25DCu);
            *(f32a *)(g + d1 + 0x18u) = sv_y;
        }
        wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    if (tick_ok) {
        *(f32a *)(g + w3c + 4u) = ldf(g + w3c + 4u) + (float)ldd(g + 0x00905010u);
    }
    const float sv_x = ldf(g + d1 + 0x14u), sv_y = ldf(g + d1 + 0x18u), sv_z = ldf(g + d1 + 0x1Cu);
    *(f32a *)(g + d1 + 0x18u) = sv_y + (float)ldd(g + 0x009073C8u);
    *(f32a *)(g + d1 + 0x14u) = sv_x + ldf(g + d1 + 0x20u);
    *(f32a *)(g + d1 + 0x1Cu) = sv_z + ldf(g + d1 + 0x28u);
    wr32(s + N_ESI, task);
    w15_call0(s, g, sub_47e750, 0x0047E750u, 0x006C26A8u);
    *(f32a *)(g + d1 + 0x18u) = sv_y;
    *(f32a *)(g + d1 + 0x14u) = sv_x;
    *(f32a *)(g + d1 + 0x1Cu) = sv_z;
    if (tick_ok) {
        const uint16_t t = (uint16_t)(rd16z(g + d1 + 6u) + 1u);
        wr16(g + d1 + 6u, t);
        if (t >= 0xB4u) g[d1] = 3u;
    }
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- W26: Aquatic Mine procedural water mesh (0x4D4F00 + 0x4D5A00 + 0x4D60F0, 0.66 ms/f) ---- */
extern int sa2v_cpk_cache __attribute__((weak));
extern int sa2v_cpk_nocache __attribute__((weak));
extern void sa2v_cpk_wr_range(uint32_t lo, uint32_t hi) __attribute__((weak));
extern uint32_t sa2v_cpk_poly_extent(const uint8_t *g, uint32_t p, uint32_t max_bytes) __attribute__((weak));

static inline float w26_clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}
static inline void w26_am_aabb(const u8 *g, uint32_t obj, float out_c[3], float *out_hx, float *out_hz) {
    static struct { uint32_t obj, mdl, pts, nv, pbits[3]; float c[3], hx, hz; } sc[16];
    const uint32_t mdl = rd32(g + obj + 4u);
    const uint32_t pts = rd32(g + mdl), nv = rd32(g + mdl + 8u);
    const uint32_t pb0 = rd32(g + obj + 8u), pb1 = rd32(g + obj + 0xCu), pb2 = rd32(g + obj + 0x10u);
    const unsigned sl = ((obj >> 4) * 2654435761u) >> 28;
    if (sc[sl].obj == obj && sc[sl].mdl == mdl && sc[sl].pts == pts && sc[sl].nv == nv &&
        sc[sl].pbits[0] == pb0 && sc[sl].pbits[1] == pb1 && sc[sl].pbits[2] == pb2 && nv > 0u) {
        out_c[0] = sc[sl].c[0]; out_c[1] = sc[sl].c[1]; out_c[2] = sc[sl].c[2];
        *out_hx = sc[sl].hx; *out_hz = sc[sl].hz;
        return;
    }
    float minx = ldf(g + pts), maxx = minx;
    float miny = ldf(g + pts + 4u), maxy = miny;
    float minz = ldf(g + pts + 8u), maxz = minz;
    for (uint32_t i = 1u; i < nv; i++) {
        const uint32_t p = pts + i * 12u;
        const float x = ldf(g + p), y = ldf(g + p + 4u), z = ldf(g + p + 8u);
        if (x < minx) minx = x; if (x > maxx) maxx = x;
        if (y < miny) miny = y; if (y > maxy) maxy = y;
        if (z < minz) minz = z; if (z > maxz) maxz = z;
    }
    out_c[0] = (minx + maxx) * 0.5f + ldf(g + obj + 8u);
    out_c[1] = (miny + maxy) * 0.5f + ldf(g + obj + 0xCu);
    out_c[2] = (minz + maxz) * 0.5f + ldf(g + obj + 0x10u);
    *out_hx = (maxx - minx) * 0.5f;
    *out_hz = (maxz - minz) * 0.5f;
    sc[sl].obj = obj; sc[sl].mdl = mdl; sc[sl].pts = pts; sc[sl].nv = nv;
    sc[sl].pbits[0] = pb0; sc[sl].pbits[1] = pb1; sc[sl].pbits[2] = pb2;
    sc[sl].c[0] = out_c[0]; sc[sl].c[1] = out_c[1]; sc[sl].c[2] = out_c[2];
    sc[sl].hx = *out_hx; sc[sl].hz = *out_hz;
}

void *__real_sub_4d4f00(void *state, uint32_t pc, void *memory);
__attribute__((hot))
void *__wrap_sub_4d4f00(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x4D4F00u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_4d4f00(state, 0x004D4F00u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t twp = rd32(g + task + 0x34u);
    const uint32_t edi = rd32(g + 0x01DD92A0u);
    const uint8_t al = g[0x0174AFFDu];
    if ((al == 1u && edi == 0u) || (al == 2u && edi == 1u) || al == 3u || rd32(g + 0x01DEA6C0u) == 0u) {
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t sv_2d8 = rd32(g + 0x025F02D8u), sv_268 = rd32(g + 0x025F0268u), sv_2d4 = rd32(g + 0x025F02D4u);
    wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
    wr32(g + 0x01DEB6A4u, sv_2d8); wr32(g + 0x01DEB6A8u, sv_268); wr32(g + 0x01DEB6A0u, sv_2d4);
    wr32(g + 0x025F02D8u, (sv_2d8 & 0xFFFFFDDFu) | 0x8810u);
    wr32(g + 0x025F0264u, 0x2500u); wr32(g + 0x025F0268u, 0xFFu); wr32(g + 0x025F02D4u, 0xB00u);
    float ctr[3], hx, hz;
    w26_am_aabb(g, rd32(g + task + 0x38u), ctr, &hx, &hz);
    const uint32_t ctx = rd32(g + 0x02670544u);
    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    const uint32_t cam = rd32(g + 0x01DD92B0u + 4u * edi);
    const float cam_y = ldf(g + cam + 4u);
    if (ctr[1] <= cam_y) {
        const int8_t typ = (int8_t)g[twp];
        if (typ == 0 || typ == 1) {
            const uint32_t mp0 = rd32(g + 0x01A557FCu);
            if ((sv_2d8 & 0x100u) != 0u && mp0 >= 0x10000u && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g)) {
                const float fr_560 = ldf(g + 0x02670560u), fr_564 = ldf(g + 0x02670564u);
                if (fr_564 > 0.0f && fr_560 > fr_564) {
                    const float *M = (const float *)(const void *)(g + mp0);
                    const float R = __builtin_sqrtf(hx * hx + hz * hz) + 50.0f;
                    const float vz = M[8] * ctr[0] + M[9] * ctr[1] + M[10] * ctr[2] + M[11];
                    const float d = R - vz;
                    int culled = (fr_564 >= d) || ((-vz - R) > fr_560);
                    if (!culled) {
                        const float vx = M[0] * ctr[0] + M[1] * ctr[1] + M[2] * ctr[2] + M[3];
                        const float k0 = ldf(g + 0x02670300u);
                        culled = ((vx - R) * k0 > ldf(g + 0x02670568u) * d) || (ldf(g + 0x0267056Cu) * d > k0 * (vx + R));
                    }
                    if (!culled) {
                        const float vy = M[4] * ctr[0] + M[5] * ctr[1] + M[6] * ctr[2] + M[7];
                        const float k4 = ldf(g + 0x02670304u);
                        culled = (ldf(g + 0x02670570u) * d < (vy + R) * k4) || ((vy - R) * k4 < d * ldf(g + 0x02670574u));
                    }
                    if (culled) goto done_4d4f00;
                }
            }
            const uint32_t mp = mp0 + 0x30u;
            if (mp <= rd32(g + 0x02670588u)) {
                memcpy(g + mp, g + mp0, 48);
                wr32(g + 0x01A557FCu, mp);
                float *m = (float *)(void *)(g + mp);
                m[3]  += m[0] * ctr[0] + m[1] * ctr[1] + m[2] * ctr[2];
                m[7]  += m[4] * ctr[0] + m[5] * ctr[1] + m[6] * ctr[2];
                m[11] += m[8] * ctr[0] + m[9] * ctr[1] + m[10] * ctr[2];
            }
            const uint32_t fc = rd32(g + 0x0174B03Cu);
            const uint16_t tid = (uint16_t)((fc % 14u) + 15u);
            const double k_off = 270.0, k_scl = 4.740740776062012, k_255 = 255.0;
            if (typ == 0) {
                const uint32_t pl_twp = rd32(g + 0x01DEA6C0u + 4u * edi);
                const float rel_x = ldf(g + pl_twp + 0x14u) - ctr[0];
                const float rel_y = ldf(g + pl_twp + 0x18u) - ctr[1];
                const float rel_z = ldf(g + pl_twp + 0x1Cu) - ctr[2];
                const uint32_t mdl = rd32(g + 0x0162E040u);
                const uint32_t pl = rd32(g + mdl + 4u);
                const uint32_t v0 = rd32(g + mdl) + 8u;
                if (&sa2v_cpk_cache && sa2v_cpk_cache && pl && &sa2v_cpk_wr_range && &sa2v_cpk_poly_extent) {
                    static uint32_t s_seen_p;
                    if (pl != s_seen_p) { s_seen_p = pl; sa2v_cpk_wr_range(pl, pl + sa2v_cpk_poly_extent(g, pl, 0x10000u)); }
                }
                wr16(g + pl + 0x0Au, (rd16z(g + pl + 0x0Au) & 0xC000u) | tid);
                float rad = 25.0f - (rel_y < 0.0f ? -rel_y : rel_y) * 0.5f;
                if (rad < 0.0f) rad = 0.0f;
                *(f32a *)(g + v0 + 0x00u) = -hx; *(f32a *)(g + v0 + 0x08u) =  hz;
                *(f32a *)(g + v0 + 0x10u) = -hx; *(f32a *)(g + v0 + 0x18u) = -hz;
                *(f32a *)(g + v0 + 0x20u) =  hx; *(f32a *)(g + v0 + 0x28u) =  hz;
                *(f32a *)(g + v0 + 0x30u) =  hx; *(f32a *)(g + v0 + 0x38u) = -hz;
                static const uint8_t ridx[6] = { 4, 6, 1, 5, 3, 2 };
                static int sc6_ok;
                static float sc6[6][2];
                if (__builtin_expect(!sc6_ok, 0)) {
                    uint32_t ang = 0x4000u;
                    for (int i = 0; i < 6; i++, ang -= 0x2AAAu) w23_sincos24(g, ang, &sc6[i][0], &sc6[i][1]);
                    sc6_ok = 1;
                }
                for (int i = 0; i < 6; i++) {
                    const float rx = w26_clampf(rel_x + sc6[i][0] * rad, -hx, hx);
                    const float rz = w26_clampf(rel_z + sc6[i][1] * rad, -hz, hz);
                    const uint32_t vp = v0 + ((uint32_t)(3 + ridx[i]) << 4);
                    *(f32a *)(g + vp) = rx; *(f32a *)(g + vp + 8u) = rz;
                }
                *(f32a *)(g + v0 + 0xA0u) = w26_clampf(rel_x, -hx, hx);
                *(f32a *)(g + v0 + 0xA8u) = w26_clampf(rel_z, -hz, hz);
                uint16_t uv[11][2];
                for (int i = 0; i < 11; i++) {
                    const float vx = ldf(g + v0 + ((uint32_t)i << 4));
                    const float vz = ldf(g + v0 + ((uint32_t)i << 4) + 8u);
                    uv[i][0] = (uint16_t)(int32_t)(((double)vx + k_off) * k_scl);
                    uv[i][1] = (uint16_t)(int32_t)(k_255 - ((double)vz + k_off) * k_scl);
                }
                static const uint8_t uoff[24] = {
                    0x14, 0x1a, 0x20, 0x26, 0x2c, 0x32, 0x38, 0x3e, 0x44, 0x4c, 0x52, 0x58,
                    0x5e, 0x64, 0x74, 0x7a, 0x80, 0x86, 0x8c, 0x94, 0x9a, 0xa0, 0xa6, 0xac
                };
                for (int i = 0; i < 24; i++) {
                    const uint32_t off = uoff[i];
                    const int16_t vi = (int16_t)rd16z(g + pl + off);
                    if ((unsigned)vi < 11u) {
                        wr16(g + pl + off + 2u, uv[vi][0]);
                        wr16(g + pl + off + 4u, uv[vi][1]);
                    }
                }
                const float r2 = hx * hx + hz * hz;
                *(f32a *)(g + mdl + 0x14u) = (r2 > 0.0f ? __builtin_sqrtf(r2) : 0.0f) + 50.0f;
                *(f32a *)(g + mdl + 8u) = 0.0f; *(f32a *)(g + mdl + 0xCu) = 0.0f; *(f32a *)(g + mdl + 0x10u) = 0.0f;
                wr32(g + ctx + 0x20u, 0x0162DE84u);
                if (&sa2v_cpk_nocache) sa2v_cpk_nocache++;
                wr32(s + N_EAX, mdl);
                w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x004D60D6u);
                if (&sa2v_cpk_nocache) sa2v_cpk_nocache--;
            } else {
                const uint32_t mdl = rd32(g + 0x0162E0E8u);
                const uint32_t pl = rd32(g + mdl + 4u);
                const uint32_t v0 = rd32(g + mdl) + 8u;
                if (&sa2v_cpk_cache && sa2v_cpk_cache && pl && &sa2v_cpk_wr_range && &sa2v_cpk_poly_extent) {
                    static uint32_t s_seen_p2;
                    if (pl != s_seen_p2) { s_seen_p2 = pl; sa2v_cpk_wr_range(pl, pl + sa2v_cpk_poly_extent(g, pl, 0x10000u)); }
                }
                wr16(g + pl + 0x0Eu, (rd16z(g + pl + 0x0Eu) & 0xC000u) | tid);
                *(f32a *)(g + v0 + 0x00u) = -hx; *(f32a *)(g + v0 + 0x08u) =  hz;
                *(f32a *)(g + v0 + 0x10u) = -hx; *(f32a *)(g + v0 + 0x18u) = -hz;
                *(f32a *)(g + v0 + 0x20u) =  hx; *(f32a *)(g + v0 + 0x28u) =  hz;
                *(f32a *)(g + v0 + 0x30u) =  hx; *(f32a *)(g + v0 + 0x38u) = -hz;
                uint16_t uv[4][2];
                for (int i = 0; i < 4; i++) {
                    const float vx = ldf(g + v0 + ((uint32_t)i << 4));
                    const float vz = ldf(g + v0 + ((uint32_t)i << 4) + 8u);
                    uv[i][0] = (uint16_t)(int32_t)(((double)vx + k_off) * k_scl);
                    uv[i][1] = (uint16_t)(int32_t)(k_255 - ((double)vz + k_off) * k_scl);
                }
                static const uint8_t uoff2[4] = { 0x18, 0x1e, 0x24, 0x2a };
                for (int i = 0; i < 4; i++) {
                    const uint32_t off = uoff2[i];
                    const int16_t vi = (int16_t)rd16z(g + pl + off);
                    if ((unsigned)vi < 4u) {
                        wr16(g + pl + off + 2u, uv[vi][0]);
                        wr16(g + pl + off + 4u, uv[vi][1]);
                    }
                }
                const float r2 = hx * hx + hz * hz;
                const float wr = (r2 > 0.0f ? __builtin_sqrtf(r2) : 0.0f) + 50.0f;
                const uint32_t m040 = rd32(g + 0x0162E040u);
                if (m040) *(f32a *)(g + m040 + 0x14u) = wr;
                *(f32a *)(g + mdl + 0x14u) = wr;
                *(f32a *)(g + mdl + 8u) = 0.0f; *(f32a *)(g + mdl + 0xCu) = 0.0f; *(f32a *)(g + mdl + 0x10u) = 0.0f;
                wr32(g + ctx + 0x20u, 0x0162DE84u);
                if (&sa2v_cpk_nocache) sa2v_cpk_nocache++;
                wr32(s + N_EAX, mdl);
                w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x004D62E9u);
                if (&sa2v_cpk_nocache) sa2v_cpk_nocache--;
            }
            wr32(g + 0x01A557FCu, mp0);
        }
    }
done_4d4f00:
    wr32(g + 0x025F0268u, sv_268); wr32(g + 0x025F02D4u, sv_2d4); wr32(g + 0x025F02D8u, sv_2d8);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- W27: Native Shadow Roots (0x495D20 register, 0x6BD450 end, 0x6C0CE0 Omochao disp_shad) ---- */
extern gfn __real_sub_495d20, __real_sub_6bd450, __real_sub_6c0ce0, __real_sub_6bd1e0;
extern gfn sub_867b70, sub_41b160;
extern int sa2v_d3d9_fog_set_direct(const uint8_t *g, uint32_t dev, const float c50_51[8]) __attribute__((weak));
extern int sa2v_d3d9_shd_rt_begin(uint8_t *g, uint32_t dev, uint32_t rt_tex_obj, uint32_t ds_obj) __attribute__((weak));
extern int sa2v_d3d9_shd_rt_end(uint8_t *g, uint32_t dev) __attribute__((weak));

static inline int w30_6bd1e0_body(u8 *s, u8 *g, uint32_t sp_base, uint32_t shd_obj,
                                  float f0, float f1, float f2, uint32_t pos_ptr) {
    if (!&sa2v_d3d9_cam_apply_vp_proj || !&sa2v_d3d9_fog_set_direct || !&sa2v_d3d9_shd_rt_begin) return 0;
    const uint32_t dev = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
    if (dev < 0x10000u || rs < 0x10000u || shd_obj < 0x10000u || pos_ptr < 0x10000u) return 0;
    if (f0 == 0.0f) return 0;
    const float dim_f = (float)rd32(g + shd_obj + 0x50u);
    const double sx = (double)ldf(g + 0x0174BA64u) / 640.0;
    const double sy = (double)ldf(g + 0x0174BA68u) / 480.0;
    const uint32_t vp_w = (uint32_t)(int32_t)((double)dim_f * sx + 0.10000000149011612);
    const uint32_t vp_h = (uint32_t)(int32_t)((double)dim_f * sy + 0.10000000149011612);
    const int32_t  sc_r = (int32_t)(float)((double)dim_f * sx);
    const int32_t  sc_b = (int32_t)(float)((double)dim_f * sy);
    const float d2 = f0 - (-f0);
    const float proj16[16] = {
        1000.0f / d2, 0.0f, 0.0f, 0.0f,
        0.0f, 1000.0f / d2, 0.0f, 0.0f,
        0.0f, 0.0f, -10001.0f / 9501.0f, (500.0f * -10001.0f) / 9501.0f,
        0.0f, 0.0f, -1.0f, 0.0f
    };
    if (!sa2v_d3d9_cam_apply_vp_proj(0u, 0u, vp_w, vp_h, 0, 0, sc_r, sc_b, proj16)) return 0;
    memcpy(g + rs + 0x368u, proj16, 64u);
    g[0x025EFFCCu] = 0u;
    if (rd32(g + 0x01A55808u) == 0u) {
        const uint32_t col = rd32(g + 0x019341C0u);
        const float near_f = ldf(g + 0x019341C4u), far_f = ldf(g + 0x019341C8u);
        const float c50_51[8] = {
            0.0f, ldf(g + 0x008AF004u), ldf(g + 0x00905060u), ldf(g + 0x008AF004u),
            (float)((double)(col & 0xFFu) / 255.0),
            (float)((double)((col >> 8) & 0xFFu) / 255.0),
            (float)((double)((col >> 16) & 0xFFu) / 255.0),
            (float)((double)((col >> 24) & 0xFFu) / 255.0)
        };
        if (sa2v_d3d9_fog_set_direct(g, dev, c50_51)) {
            wr32(g + rs + 0x1Cu, 0u);
            stf(g + rs + 0x24u, near_f);
            stf(g + rs + 0x20u, far_f);
            memcpy(g + rs + 0x28u, &c50_51[4], 16u);
            const uint32_t m0 = rd32(g + 0x01AF1960u), m1 = m0 & ~2u;
            wr32(g + 0x01AF1960u, m1);
            if (__builtin_expect(m1 != m0, 0)) {
                wr32(s + N_EAX, 1u);
                wr32(s + N_ESP, sp_base);
                w15_call0(s, g, sub_41b1f0, 0x0041B1F0u, 0x004245B1u);
                wr32(s + N_ESP, sp_base);
            }
        } else {
            wr32(s + N_ESP, sp_base);
            w15_fog_apply(s, g);
            wr32(s + N_ESP, sp_base);
        }
    }
    uint32_t mp = rd32(g + 0x01A557FCu);
    if (mp + 0x30u <= rd32(g + 0x02670588u)) {
        mp += 0x30u;
        wr32(g + 0x01A557FCu, mp);
    }
    const float px = ldf(g + pos_ptr), py = ldf(g + pos_ptr + 4u), pz = ldf(g + pos_ptr + 8u);
    const float ey = (float)((double)py + 10000.0);
    const float view[12] = {
        -1.0f, 0.0f, 0.0f,  px,
         0.0f, 0.0f, 1.0f, -pz,
         0.0f, 1.0f, 0.0f, -ey
    };
    if (mp) memcpy(g + mp, view, 48u);
    const float u_off   = (float)((double)f2 * 0.05000000074505806 + 0.5);
    const float u_scale = (float)(0.5 * (double)f1);
    const float tx = ((u_scale * 2.0f) * 500.0f) / d2;
    const float ty = (500.0f * (2.0f * u_scale)) / (-d2);
    const float shdm[12] = {
        -tx,  -u_off, 0.0f,  tx * px + u_off * ey,
        0.0f, -u_off, ty,   -ty * pz + u_off * ey,
        0.0f, -1.0f,  0.0f,  ey
    };
    memcpy(g + shd_obj, shdm, 48u);
    const uint32_t rt_tex = rd32(g + shd_obj + 0x54u);
    if (rt_tex) {
        if (!sa2v_d3d9_shd_rt_begin(g, dev, rt_tex, rd32(g + 0x01A55784u))) {
            wr32(s + N_EAX, rt_tex);
            wr32(s + N_ESP, sp_base);
            w15_call0(s, g, sub_41b160, 0x0041B160u, 0x006BD43Fu);
            wr32(s + N_ESP, sp_base);
        } else {
            wr32(g + 0x01A55798u, 1u);
        }
    }
    return 1;
}
__attribute__((hot))
void *__wrap_sub_6bd1e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x6BD1E0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_6bd1e0(state, 0x006BD1E0u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    if (!w30_6bd1e0_body(s, g, esp0, sv_ebx, ldf(g + esp0 + 4u), ldf(g + esp0 + 8u), ldf(g + esp0 + 0x0Cu), rd32(g + esp0 + 0x10u))) {
        wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
        wr32(s + N_ESP, esp0);
        return __real_sub_6bd1e0(state, 0x006BD1E0u, memory);
    }
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

static inline void w27_495d20_body(u8 *g, uint32_t pos_va, uint32_t type, uint32_t rad_bits, uint32_t arg2, uint32_t tex_rt, uint32_t mtx_va) {
    extern uint32_t sa2v_last_empty_shd_rt __attribute__((weak));
    if (tex_rt && &sa2v_last_empty_shd_rt && sa2v_last_empty_shd_rt && tex_rt == sa2v_last_empty_shd_rt) {
        sa2v_last_empty_shd_rt = 0u;
        return;
    }
    const int16_t n = (int16_t)rd16z(g + 0x01A5A3ECu);
    if (n >= 0x40) return;
    const uint32_t dst = 0x019ED3F8u + ((uint32_t)(int32_t)n << 5);
    wr16(g + 0x01A5A3ECu, (uint16_t)(n + 1));
    wr32(g + dst + 0x00u, type);
    wr32(g + dst + 0x04u, rd32(g + pos_va + 0x00u));
    wr32(g + dst + 0x08u, rd32(g + pos_va + 0x04u));
    wr32(g + dst + 0x0Cu, rd32(g + pos_va + 0x08u));
    wr32(g + dst + 0x10u, rad_bits);
    wr32(g + dst + 0x14u, arg2);
    wr32(g + dst + 0x18u, tex_rt);
    wr32(g + dst + 0x1Cu, mtx_va);
}
void *__wrap_sub_495d20(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x495D20u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    w27_495d20_body(g, rd32(s + N_ECX), rd32(g + esp0 + 4u), rd32(g + esp0 + 8u),
                    rd32(g + esp0 + 0x0Cu), rd32(g + esp0 + 0x10u), rd32(g + esp0 + 0x14u));
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}
static inline int w27_6bd450_body(u8 *s, u8 *g, uint32_t sp_base) {
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (dev < 0x10000u) return 0;
    const uint32_t vt = rd32(g + dev);
    if (vt < 0x10000u || rd32(g + vt + 0x34u) != 0x00867B70u) return 0;
    wr32(g + 0x01A55798u, 0u);
    if (!&sa2v_d3d9_shd_rt_end || !sa2v_d3d9_shd_rt_end(g, dev)) {
        const uint32_t sp = sp_base - 8u;
        wr32(g + sp + 4u, 1u);
        wr32(g + sp, 0x006BD46Au);
        wr32(s + N_ECX, dev);
        wr32(s + N_ESP, sp);
        sub_867b70(s, 0x00867B70u, g);
        wr32(s + N_ESP, sp_base);
    }
    const uint32_t m = rd32(g + 0x01A557FCu) - 0x30u;
    if (m >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, m);
    g[0x025EFFCCu] = 1u;
    w15_fog_apply(s, g);
    wr32(s + N_ESP, sp_base);
    return 1;
}
__attribute__((hot))
void *__wrap_sub_6bd450(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x6BD450u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_6bd450(state, 0x006BD450u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    if (!w27_6bd450_body(s, g, esp0)) {
        wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
        wr32(s + N_ESP, esp0);
        return __real_sub_6bd450(state, 0x006BD450u, memory);
    }
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}
__attribute__((hot))
void *__wrap_sub_6c0ce0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x6C0CE0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!pc24(s)) return __real_sub_6c0ce0(state, 0x006C0CE0u, memory);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t tp = rd32(g + esp0 + 4u);
    const uint32_t twp = rd32(g + tp + 0x34u);
    const uint32_t pos = twp + 0x14u;
    const u8 *cm = g + rd32(g + 0x01A557FCu);
    const float px = ldf(g + pos), py = ldf(g + pos + 4u), pz = ldf(g + pos + 8u);
    const float vz = ldf(cm + 32u) * px + ldf(cm + 36u) * py + ldf(cm + 40u) * pz + ldf(cm + 44u);
    if ((double)(-vz) < -100.0) { wr32(s + N_ESP, esp0 + 4u); return memory; }
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t work = rd32(g + tp + 0x40u);
    float ang_s, ang_c;
    w23_sincos24(g, rd32(g + work + 0x24u), &ang_s, &ang_c);
    uint32_t ang_sb; memcpy(&ang_sb, &ang_s, 4);
    if (!w30_6bd1e0_body(s, g, esp0, work + 0x84u, 1.0f, 1.0f, ang_s, pos)) {
        const uint32_t sp1 = esp0 - 20u;
        wr32(g + sp1 + 16u, pos);
        wr32(g + sp1 + 12u, ang_sb);
        wr32(g + sp1 + 8u,  0x3F800000u);
        wr32(g + sp1 + 4u,  0x3F800000u);
        wr32(g + sp1,       0x006C0D6Au);
        wr32(s + N_EBX, work + 0x84u);
        wr32(s + N_ESP, sp1);
        __real_sub_6bd1e0(s, 0x006BD1E0u, g);
        wr32(s + N_ESP, esp0);
    }
    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B587A4u);
    uint32_t m = rd32(g + 0x01A557FCu);
    if (m + 0x30u <= rd32(g + 0x02670588u)) {
        memcpy(g + m + 0x30u, g + m, 48);
        m += 0x30u;
        wr32(g + 0x01A557FCu, m);
    }
    float M[12]; memcpy(M, g + m, 48);
    w23_mtx_trans(M, px, py, pz);
    if (rd16z(g + twp + 4u) & 0x8000u) {
        const uint32_t p = rd32(g + 0x01DEA6C0u + rd32(g + work + 0x54u) * 4u);
        if (p) {
            w23_mtx_rotz(g, M, rd32(g + p + 0x10u));
            w23_mtx_rotx(g, M, rd32(g + p + 0x08u));
        }
    }
    const float sc = ldf(g + 0x00BC4664u);
    w23_mtx_scale(M, sc, 1.0f, sc);
    memcpy(g + m, M, 48);
    wr32(s + N_EBX, rd32(g + 0x00B5D10Cu));
    wr32(s + N_ESP, esp0);
    w15_call0(s, g, sub_42b5a0, 0x0042B5A0u, 0x006C0E48u);
    m = rd32(g + 0x01A557FCu) - 0x30u;
    if (m >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, m);
    if (!w27_6bd450_body(s, g, esp0)) {
        wr32(s + N_ESP, esp0);
        w15_call0(s, g, __real_sub_6bd450, 0x006BD450u, 0x006C0E68u);
    }
    const uint32_t work2 = rd32(g + tp + 0x40u);
    w27_495d20_body(g, pos, 2u, rd32(g + 0x00C71300u), work2 + 0xB4u, rd32(g + work2 + 0xD8u), work2 + 0x84u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- W28: Native 0x442AD0 (ADX_TaskLoop: lockless ADXT_GetStat + deduped ADXT_SetOutVol, kills 6x EnterCS/tick & 4.7ms CRI spikes) ---- */
extern gfn __real_sub_442ad0, sub_7c2f70;
__attribute__((hot))
void *__wrap_sub_442ad0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    MARK(0x442AD0u);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t esi0 = rd32(g + task + 0x40u);
    if (rd32(g + esi0 + 0x10u) != 0u) {
        if (rd32(g + esi0 + 4u) != 0u && g[esi0] != 0u && g[esi0] != 4u) {
            g[esi0] = g[esi0 + 4u];
            wr32(g + esi0 + 4u, 0u);
        }
        const int8_t st_b = (int8_t)g[esi0];
        if (st_b == 0 || st_b == 2 || st_b == 3)
            return __real_sub_442ad0(state, 0x00442AD0u, memory);
        const uint32_t mgr = rd32(g + 0x01AF19E0u);
        if (!mgr) return __real_sub_442ad0(state, 0x00442AD0u, memory);
        const uint32_t ecx = rd32(g + mgr + 4u);
        uint32_t mstat = 0xFFFFFFFFu;
        if (ecx) {
            const uint32_t vfn = rd32(g + rd32(g + ecx) + 0x58u);
            if (__builtin_expect(vfn == 0x0085FBE0u, 1)) {
                /* Wave 32: lockless inline 0x85FBE0 (eliminates per-tick ADXT_GetStat EnterCriticalSection contention) */
                const uint32_t bh = rd32(g + ecx + 0x0Cu);
                if (!bh) {
                    mstat = 0u;
                } else {
                    const uint32_t st = rd32(g + ecx + 0x08u);
                    if (st != 3u && st != 4u) {
                        mstat = st;
                    } else {
                        const int32_t as = (int32_t)__atomic_load_n((const int8_t *)(g + bh + 1u), __ATOMIC_ACQUIRE);
                        if (as == 1 || as == 2)      mstat = 3u;
                        else if (as == 3)            mstat = 4u;
                        else if (as == 6)            mstat = 0xFFFFFFFFu;
                        else if (as == 5)            goto w32_442ad0_slow_vfn;
                        else                         mstat = st;
                    }
                }
            } else {
            w32_442ad0_slow_vfn:;
                const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
                wr32(s + N_ECX, ecx);
                wr32(g + esp0 - 4u, 0x00442BBFu);
                wr32(s + N_ESP, esp0 - 4u);
                __remill_function_call(s, vfn, g);
                mstat = rd32(s + N_EAX);
                wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
                wr32(s + N_ESP, esp0);
                MARK(0x442AD0u);
            }
        }
        if (mstat != 2u || rd32(g + esi0 + 0x0Cu) != 0xFFFFFFFFu)
            wr32(g + esi0 + 0x0Cu, mstat);
    }
    /* Check if any active slot needs rare track-start seek (0x7C4F80); if so, hand off cleanly to stock */
    for (uint32_t i = 0; i < 3u; i++) {
        const uint32_t sl = esi0 + 0x28u + 0x1Cu * i;
        if (rd32(g + sl + 0x0Cu) && g[sl - 4u] == 1u && (int32_t)rd32(g + sl) >= 0) {
            wr32(s + N_ESP, esp0);
            return __real_sub_442ad0(state, 0x00442AD0u, memory);
        }
    }
    const uint32_t want_vol_u = rd32(g + 0x01A55990u);
    const int16_t want_vol = (int16_t)want_vol_u;
    for (uint32_t i = 0; i < 3u; i++) {
        const uint32_t sl = esi0 + 0x28u + 0x1Cu * i;
        const uint32_t hndl = rd32(g + sl + 0x0Cu);
        if (!hndl || g[sl - 4u] != 1u) continue;
        wr32(g + sl, 0xFFFFFFFFu);
        const int32_t adx_st = (int32_t)__atomic_load_n((const int8_t *)(g + hndl + 1u), __ATOMIC_ACQUIRE);
        if (adx_st != 0 || rd32(g + sl + 8u) != 0xFFFFFFFFu)
            wr32(g + sl + 8u, (uint32_t)adx_st);
        /* Wave 33: hndl+0xA9 is amp_flg (always 1 from ADXT_Create), NOT fading! Mirror sub_7cc120 hdr_amp + slot cache. */
        int32_t hdr_amp = 0;
        if (__atomic_load_n((const uint8_t *)(g + hndl + 0xA9u), __ATOMIC_ACQUIRE) == 1u) {
            const uint32_t dec = rd32(g + hndl + 4u);
            const uint32_t hdr = dec ? rd32(g + dec + 4u) : 0u;
            if (hdr && (int32_t)rd32(g + hdr + 0xE8u) > 0) {
                const uint8_t ds = __atomic_load_n((const uint8_t *)(g + dec + 1u), __ATOMIC_ACQUIRE);
                if (ds == 2u || ds == 3u) hdr_amp = (int16_t)rd16z(g + hdr + 0xFCu);
            }
        }
        const int32_t eff_cb = (int32_t)want_vol + hdr_amp;
        static uint32_t w33_last_hndl[3];
        static int32_t  w33_last_eff[3];
        static int32_t  w33_last_st[3];
        const int16_t cur_vol = __atomic_load_n((const int16_t *)(g + hndl + 0x40u), __ATOMIC_ACQUIRE);
        if (__builtin_expect(cur_vol != want_vol || w33_last_hndl[i] != hndl || w33_last_eff[i] != eff_cb || w33_last_st[i] != adx_st, 0)) {
            const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
            const uint32_t sp = esp0 - 12u;
            wr32(g + sp + 8u, want_vol_u);
            wr32(g + sp + 4u, hndl);
            wr32(g + sp,      0x00442C23u);
            wr32(s + N_ESP, sp);
            sub_7c2f70(s, 0x007C2F70u, g);
            wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
            wr32(s + N_ESP, esp0);
            MARK(0x442AD0u);
            w33_last_hndl[i] = hndl;
            w33_last_eff[i] = eff_cb;
            w33_last_st[i] = adx_st;
        }
    }
    if (rd32(g + 0x01752314u) != 0u) wr32(g + 0x01752314u, 0u);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- W33C: Shared Math/Player Leaf Callees (0x77fc30 njScalor, 0x77fc90 njOuterProduct, 0x460e80 vel clamp) ---- */
static inline void math_ret_st0(u8 *s, float v) {
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    const unsigned top = (((unsigned)sw >> 11) - 1u) & 7u;
    const double d = (double)v;
    memcpy(s + N_ST0 + N_STS * top, &d, 8);
    sw = (uint16_t)((sw & ~0x3800u) | (top << 11));
    memcpy(s + N_SW, &sw, 2);
}

__attribute__((used, retain, hot))
void *__wrap_sub_77fc30(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x0077FC30u);
    const uint32_t v = rd32(s + N_EAX);
    const float x = ldf(g + v), y = ldf(g + v + 4u), z = ldf(g + v + 8u);
    const float x2 = x * x, y2 = y * y, z2 = z * z;
    const float sum = (y2 + x2) + z2;
    math_ret_st0(s, (sum > 0.0f) ? __builtin_sqrtf(sum) : 0.0f);
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_77fc90(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x0077FC90u);
    const uint32_t v1 = rd32(s + N_ECX), v2 = rd32(s + N_EAX), out = rd32(s + N_EDX);
    const float x1 = ldf(g + v1), y1 = ldf(g + v1 + 4u), z1 = ldf(g + v1 + 8u);
    const float x2 = ldf(g + v2), y2 = ldf(g + v2 + 4u), z2 = ldf(g + v2 + 8u);
    const float ox = (y1 * z2) - (z1 * y2);
    const float oy = (x2 * z1) - (x1 * z2);
    const float oz = (x1 * y2) - (x2 * y1);
    stf(g + out + 0u, ox); stf(g + out + 4u, oy); stf(g + out + 8u, oz);
    const float s2 = ((oy * oy) + (ox * ox)) + (oz * oz);
    math_ret_st0(s, (s2 > 0.0f) ? __builtin_sqrtf(s2) : 0.0f);
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_460e80(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    MARK(0x00460E80u);
    const uint32_t ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX);
    const float mxz = ldf(g + edx + 0xC8u), my = ldf(g + edx + 0xCCu);
    float vx = ldf(g + ecx), vz = ldf(g + ecx + 8u), vy = ldf(g + ecx + 4u);
    if (vx > mxz) { vx = mxz; stf(g + ecx, vx); }
    if (vx < -mxz) { stf(g + ecx, -mxz); }
    if (vz > mxz) { vz = mxz; stf(g + ecx + 8u, vz); }
    if (vz < -mxz) { stf(g + ecx + 8u, -mxz); }
    if (vy > my) { vy = my; stf(g + ecx + 4u, vy); }
    if (vy < -my) { stf(g + ecx + 4u, -my); }
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
    return memory;
}

/* ---- W33C: Dry Lagoon Water — 0x63EB90 (POOL) & 0x63DD00 (Suimen + 0x646670/0x646dc0) ---- */
extern gfn sub_63e600, sub_6ada90, sub_42a830, sub_795790, sub_6bb280, sub_42e660;

static inline uint32_t dl_tex_id_from_list(const u8 *g, uint32_t texlist_va, uint32_t idx) {
    if (!sa2v_d3d9_lbk_tex_id) return 0u;
    const uint32_t lst = rd32(g + texlist_va);
    if (lst < 0x10000u) return 0u;
    const uint32_t tex = rd32(g + lst + 12u * idx + 8u);
    const uint32_t tx  = (tex >= 0x10000u) ? rd32(g + tex + 0x0Cu) : 0u;
    const uint32_t w   = (tx  >= 0x10000u) ? rd32(g + tx  + 0x20u) : 0u;
    const uint32_t com = (w   >= 0x10000u) ? rd32(g + w   + 0x0Cu) : 0u;
    const int64_t  tid = com ? sa2v_d3d9_lbk_tex_id(com) : -1;
    return (tid > 0) ? (uint32_t)tid : 0u;
}

static inline uint32_t dl_mtx_push(u8 *g) {
    uint32_t m = rd32(g + 0x01A557FCu), nm = m + 0x30u;
    if (nm <= rd32(g + 0x02670588u)) { memcpy(g + nm, g + m, 48); wr32(g + 0x01A557FCu, nm); return nm; }
    return m;
}
static inline void dl_mtx_pop(u8 *g) {
    const uint32_t pm = rd32(g + 0x01A557FCu) - 0x30u;
    if (pm >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, pm);
}

__attribute__((used, retain, hot))
void *__wrap_sub_63eb90(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x0063EB90u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);

    const uint32_t texid = (rd32(g + 0x0174B03Cu) % 14u) + 15u;
    const uint32_t plist = rd32(g + 0x00E37808u);
    wr16(g + plist + 0x0Eu, (rd16z(g + plist + 0x0Eu) & 0xC000u) | (texid & 0xFFFFu));

    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const float sc = (float)((double)ldf(g + d1 + 0x20u) + 1.0);
    const uint32_t mtx0 = rd32(g + 0x01A557FCu);

    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    if (can_cull) {
        const float P[3] = { px, py + ldf(g + 0x00E37810u), pz };
        const float as = __builtin_fabsf(sc);
        const float R = ldf(g + 0x00E37818u) * (as > 1.0f ? as : 1.0f);
        if (sa2v_shpre_sphere_culled(g, P, 0.0f, R, g + mtx0)) {
            wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00DEFC04u);
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    /* Wave 39: bypass OBJWORLD anim_tex0 on Dry Lagoon pool (1 draw) so water never flashes invisible. */
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t m = dl_mtx_push(g);
    w20_trans_inline(g, m, px, py, pz);
    const uint32_t ry = rd32(g + d1 + 0x0Cu);
    if (ry) { w20_rot1(s, g, esp0, sub_4275b0, 0x004275B0u, 0x0063EC3Fu, m, ry); MARK(SELF); }
    {
        u8 *mp = g + m;
        stf(mp + 0x00u, ldf(mp + 0x00u) * sc); stf(mp + 0x08u, ldf(mp + 0x08u) * sc);
        stf(mp + 0x10u, ldf(mp + 0x10u) * sc); stf(mp + 0x18u, ldf(mp + 0x18u) * sc);
        stf(mp + 0x20u, ldf(mp + 0x20u) * sc); stf(mp + 0x28u, ldf(mp + 0x28u) * sc);
    }
    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00DEFC04u);
    wr32(g + esp0 - 4u, 0x0063EC76u);
    wr32(s + N_EAX, 0x00E37804u); wr32(s + N_ESP, esp0 - 4u);
    sub_42e6c0(s, 0x0042E6C0u, g); MARK(SELF);
    dl_mtx_pop(g);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

static void dl_draw_static_basin(u8 *s, u8 *g, uint32_t esp0, uint32_t bid,
                                 uint32_t mdl_ptr_va, float tx, float ty, float tz,
                                 uint32_t texid, int above, int can_cull, const u8 *cam_m) {
    (void)bid;
    const uint32_t mdl = rd32(g + mdl_ptr_va);
    const uint32_t plist = rd32(g + mdl + 4u);
    wr16(g + plist + 0x0Eu, (rd16z(g + plist + 0x0Eu) & 0xC000u) | (texid & 0xFFFFu));

    if (can_cull) {
        const float P[3] = { tx + ldf(g + mdl + 8u), ty + ldf(g + mdl + 12u), tz + ldf(g + mdl + 16u) };
        if (sa2v_shpre_sphere_culled(g, P, 0.0f, ldf(g + mdl + 20u), cam_m)) {
            wr32(g + 0x01A55844u, 0u);
            return;
        }
    }

    /* Wave 39: bypass OBJWORLD anim_tex0 on Dry Lagoon basins (2-6 draws) so above/below water state stays exact. */
    uint32_t sv_d8 = 0u, sv_d4 = 0u, sv_68 = 0u;
    if (above) {
        sv_d8 = rd32(g + 0x025F02D8u); sv_d4 = rd32(g + 0x025F02D4u); sv_68 = rd32(g + 0x025F0268u);
        wr32(g + 0x01DEB6A4u, sv_d8); wr32(g + 0x01DEB6A0u, sv_d4); wr32(g + 0x01DEB6A8u, sv_68);
        wr32(g + 0x025F02D8u, (sv_d8 & ~0x220u) | 0x810u);
        wr32(g + 0x025F0268u, 0xFFu);
        wr32(g + 0x025F02D4u, 0x8000u);
    }
    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00DEFC04u);
    const uint32_t m = dl_mtx_push(g);
    if (tx != 0.0f || ty != 0.0f || tz != 0.0f) w20_trans_inline(g, m, tx, ty, tz);
    wr32(g + esp0 - 4u, 0x0064676Au);
    wr32(s + N_EAX, mdl); wr32(s + N_ESP, esp0 - 4u);
    sub_42e6c0(s, 0x0042E6C0u, g); MARK(0x0063DD00u);
    dl_mtx_pop(g);
    if (above) {
        wr32(g + 0x025F0268u, sv_68); wr32(g + 0x025F02D4u, sv_d4); wr32(g + 0x025F02D8u, sv_d8);
    }
}

static void dl_draw_anim_mesh(u8 *s, u8 *g, uint32_t esp0, uint32_t mdl_tbl, uint32_t uv_tbl) {
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    const uint32_t idx = (fc >> 1) & 0xFu;
    const uint32_t mdl = rd32(g + mdl_tbl + idx * 4u);
    const uint32_t uv  = rd32(g + uv_tbl  + idx * 4u);
    const uint32_t sp  = esp0 - 0x10u;
    wr32(g + sp + 8u, fc * 4u); wr32(g + sp + 4u, mdl); wr32(g + sp, 0x0063DF63u);
    wr32(s + N_ESI, uv); wr32(s + N_ESP, sp);
    sub_795790(s, 0x00795790u, g); MARK(0x0063DD00u);

    const uint32_t vlist = rd32(g + mdl);
    if ((rd32(g + vlist) & 0xFFFFu) == 0x23u) {
        wr32(g + sp, 0x0063DF93u);
        wr32(s + N_EAX, 0x40FFFFFFu); wr32(s + N_EDX, vlist); wr32(s + N_ESP, sp);
        sub_6bb280(s, 0x006BB280u, g); MARK(0x0063DD00u);
        wr32(g + mdl, 0x01DEFE20u);
        wr32(g + sp + 4u, mdl); wr32(g + sp, 0x0063DF9Fu);
        wr32(s + N_ESP, sp);
        sub_42e660(s, 0x0042E660u, g); MARK(0x0063DD00u);
        wr32(g + mdl, vlist);
    } else {
        wr32(g + sp, 0x0063DFCDu);
        wr32(s + N_EAX, mdl); wr32(s + N_ESP, sp);
        sub_42e6c0(s, 0x0042E6C0u, g); MARK(0x0063DD00u);
    }
}

static void dl_draw_anim_group(u8 *s, u8 *g, uint32_t esp0, float tx, float ty, float tz,
                               uint32_t mdl_tbl1, uint32_t uv_tbl1, uint32_t mdl_tbl2, uint32_t uv_tbl2,
                               int can_cull, const u8 *cam_m) {
    int draw1 = 1, draw2 = (mdl_tbl2 != 0u);
    if (can_cull) {
        const uint32_t m1 = rd32(g + mdl_tbl1);
        const float P1[3] = { tx + ldf(g + m1 + 8u), ty + ldf(g + m1 + 12u), tz + ldf(g + m1 + 16u) };
        if (sa2v_shpre_sphere_culled(g, P1, 0.0f, ldf(g + m1 + 20u), cam_m)) draw1 = 0;
        if (draw2) {
            const uint32_t m2 = rd32(g + mdl_tbl2);
            const float P2[3] = { tx + ldf(g + m2 + 8u), ty + ldf(g + m2 + 12u), tz + ldf(g + m2 + 16u) };
            if (sa2v_shpre_sphere_culled(g, P2, 0.0f, ldf(g + m2 + 20u), cam_m)) draw2 = 0;
        }
        if (!draw1 && !draw2) {
            const uint32_t ctx = rd32(g + 0x02670544u);
            wr32(g + ctx + 0x20u, 0x00E3A650u);
            wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
            wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
            wr32(g + 0x025F0264u, 0x2500u);
            if (g[0x025EFFCCu] != 1u) {
                g[0x025EFFCCu] = 1u;
                wr32(g + esp0 - 4u, 0x0063E038u); wr32(s + N_ESP, esp0 - 4u);
                sub_42a870(s, 0x0042A870u, g); MARK(0x0063DD00u);
            }
            return;
        }
    }
    const uint32_t sp = esp0 - 8u;
    g[0x025EFFCCu] = 0u;
    wr32(g + sp, 0x0063DE6Eu); wr32(s + N_ESP, sp);
    sub_42a870(s, 0x0042A870u, g); MARK(0x0063DD00u);

    const uint32_t sv_d8 = rd32(g + 0x025F02D8u), sv_d4 = rd32(g + 0x025F02D4u), sv_68 = rd32(g + 0x025F0268u);
    wr32(g + 0x01DEB6A4u, sv_d8); wr32(g + 0x01DEB6A0u, sv_d4); wr32(g + 0x01DEB6A8u, sv_68);
    wr32(g + 0x025F02D8u, (sv_d8 & ~0x220u) | 0x810u);
    wr32(g + 0x025F0268u, 0xFFu); wr32(g + 0x025F02D4u, 0x8300u);
    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00E3A650u);

    const uint32_t m = dl_mtx_push(g);
    w20_trans_inline(g, m, tx, ty, tz);
    if (draw1) dl_draw_anim_mesh(s, g, sp, mdl_tbl1, uv_tbl1);
    if (draw2) dl_draw_anim_mesh(s, g, sp, mdl_tbl2, uv_tbl2);
    dl_mtx_pop(g);

    const uint32_t ctx = rd32(g + 0x02670544u);
    wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    wr32(g + 0x025F0264u, 0x2500u);
    wr32(g + 0x025F0268u, sv_68); wr32(g + 0x025F02D4u, sv_d4); wr32(g + 0x025F02D8u, sv_d8);
    g[0x025EFFCCu] = 1u;
    wr32(g + sp, 0x0063E038u); wr32(s + N_ESP, sp);
    sub_42a870(s, 0x0042A870u, g); MARK(0x0063DD00u);
}

__attribute__((used, retain, hot))
void *__wrap_sub_63dd00(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x0063DD00u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t sp = esp0 - 0x10u;

    wr32(g + sp, 0x0063DD0Au); wr32(s + N_EAX, 0u); wr32(s + N_ESP, sp);
    sub_63e600(s, 0x0063E600u, g); MARK(SELF);
    const uint32_t z1 = rd32(s + N_EAX);
    float wy;
    if (z1 == 2u || z1 == 0x100000u) wy = 0.0f;
    else if (z1 == 0x400u || z1 == 0x2000u || z1 == 0x200000u || z1 == 0x400000u) wy = 180.0f;
    else wy = 245.0f;

    const uint32_t cam = rd32(g + 0x01DD92A0u);
    const float cam_y = ldf(g + rd32(g + cam * 4u + 0x01DD92B0u) + 4u);
    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    const u8 *cam_m = g + rd32(g + 0x01A557FCu);

    int do_above = 0;
    if (wy < cam_y) {
        stf(g + sp + 4u, wy); wr32(g + sp, 0x0063DD76u); wr32(s + N_ESP, sp);
        sub_6ada90(s, 0x006ADA90u, g); MARK(SELF);
        if (rd32(s + N_EAX) == 0u) do_above = 1;
    }

    const uint32_t vis = rd32(g + 0x0174B060u);
    const uint32_t fc  = rd32(g + 0x0174B03Cu);

    if (do_above) {
        wr32(g + sp, 0x0063DD82u); wr32(s + N_ESP, sp);
        sub_42a830(s, 0x0042A830u, g); MARK(SELF);
        const uint32_t wobj = rd32(g + 0x01AEE13Cu);
        if (wobj) g[rd32(g + wobj + 0x34u)] = 1u;
        const uint32_t tid14 = (fc % 14u) + 15u;
        if (vis & 0x000002u) dl_draw_static_basin(s, g, sp, 0u, 0x00DEFD10u,  200.0f,   0.0f,  -70.0f, tid14, 1, can_cull, cam_m);
        if (vis & 0x400000u) dl_draw_static_basin(s, g, sp, 1u, 0x00DEFDF0u,  200.0f, 180.0f, 1180.0f, tid14, 1, can_cull, cam_m);
        if (vis & 0x600000u) dl_draw_static_basin(s, g, sp, 2u, 0x00DEFF28u,   10.0f, 180.0f,  970.0f, tid14, 1, can_cull, cam_m);
        if (vis & 0x001C00u) dl_draw_static_basin(s, g, sp, 3u, 0x00DF05C0u,  200.0f, 180.0f, 1500.0f, tid14, 1, can_cull, cam_m);
        if (vis & 0x000C00u) dl_draw_static_basin(s, g, sp, 4u, 0x00DF0290u, -460.0f, 280.0f, 1450.0f, tid14, 1, can_cull, cam_m);
        if (vis & 0x001400u) dl_draw_static_basin(s, g, sp, 5u, 0x00DF07E8u, 1080.0f, 245.0f, 1480.0f, tid14, 1, can_cull, cam_m);
    } else {
        const uint32_t p0 = rd32(g + 0x01DEA6C0u);
        const float px = ldf(g + p0 + 0x14u), py = ldf(g + p0 + 0x18u), pz = ldf(g + p0 + 0x1Cu);
        wr32(g + 0x01A55808u, 0u); wr32(g + 0x01AEFEA4u, 0x01A3B940u);
        wr32(g + 0x01AEFEA8u, 0u); wr32(g + 0x01AEFEB0u, 0u);
        wr32(g + sp, 0x0063DDDCu); wr32(s + N_EAX, 0u); wr32(s + N_ESP, sp);
        sub_63e600(s, 0x0063E600u, g); MARK(SELF);
        const uint32_t z2 = rd32(s + N_EAX);
        const uint32_t wobj = rd32(g + 0x01AEE13Cu);
        if (z2 == 2u || (px > 100.0f && px < 270.0f && pz > 900.0f && pz < 1220.0f && py < 100.0f)) {
            if (wobj) g[rd32(g + wobj + 0x34u)] = 1u;
        } else if (wobj) {
            g[rd32(g + wobj + 0x34u)] = 0u;
        }
        const uint32_t tid15 = fc % 15u;
        if (vis & 0x000002u) dl_draw_static_basin(s, g, sp,  6u, 0x00DF0980u, 200.0f,   0.0f,  -70.0f, tid15, 0, can_cull, cam_m);
        if (vis & 0x400000u) dl_draw_static_basin(s, g, sp,  7u, 0x00DF1080u, 200.0f, 125.0f, 1220.0f, tid15, 0, can_cull, cam_m);
        if (vis & 0x200400u) {
            dl_draw_static_basin(s, g, sp,  8u, 0x00DF0BA0u, 200.0f, 150.0f, 1250.0f, tid15, 0, can_cull, cam_m);
            dl_draw_static_basin(s, g, sp,  9u, 0x00DF0D98u, 200.0f, 130.0f, 1450.0f, tid15, 0, can_cull, cam_m);
        }
        if (vis & 0x200000u) dl_draw_static_basin(s, g, sp, 10u, 0x00DF0F40u,  13.0f,   0.0f,  970.0f, tid15, 0, can_cull, cam_m);
        if (vis & 0x001000u) dl_draw_static_basin(s, g, sp, 11u, 0x00DF1370u,   0.0f,   0.0f,    0.0f, tid15, 0, can_cull, cam_m);
    }

    const uint32_t vis2 = rd32(g + 0x0174B060u);
    if (vis2 & 0x000002u)
        dl_draw_anim_group(s, g, sp, 200.0f, -72.5f, -70.0f, 0x00E5DAA0u, 0x00E5DAE0u, 0u, 0u, can_cull, cam_m);
    if (vis2 & 0x200400u) {
        dl_draw_anim_group(s, g, sp, 200.0f, 0.0f, 1220.0f, 0x00E5DBA0u, 0x00E5DBE0u, 0x00E5DC20u, 0x00E5DC60u, can_cull, cam_m);
        dl_draw_anim_group(s, g, sp, 200.0f, 0.0f, 1450.0f, 0x00E5DB20u, 0x00E5DB60u, 0u, 0u, can_cull, cam_m);
    }

    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- Wave 35B: Shared item_box_air (0x6C93C0, 0x6C9500 + inline 0x6DF030) & Egg Golem platforms (0x4BC210) ---- */
extern int sa2v_d3d9_ptcl_draw_up(uint32_t decl_addr, int set_decl, uint32_t count,
                                  uint32_t guest_ptr, uint32_t stride, const void *alias, const void *src) __attribute__((weak));

static inline uint32_t w35_mtx_push(u8 *g) {
    const uint32_t cur = rd32(g + 0x01A557FCu), nxt = cur + 0x30u;
    if (nxt <= rd32(g + 0x02670588u)) {
        memcpy(g + nxt, g + cur, 48);
        wr32(g + 0x01A557FCu, nxt);
        return nxt;
    }
    return cur;
}
static inline void w35_mtx_pop(u8 *g) {
    const uint32_t prev = rd32(g + 0x01A557FCu) - 0x30u;
    if (prev >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, prev);
}

__attribute__((used, retain, hot))
void *__wrap_sub_6c93c0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x006C93C0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const float sc = ldf(g + d1 + 0x28u);
    if (sc > 1.0f) {
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }

    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const uint32_t rx = rd32(g + d1 + 0x08u), ry = rd32(g + d1 + 0x0Cu), rz = rd32(g + d1 + 0x10u);
    const uint32_t mtx0 = rd32(g + 0x01A557FCu);

    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    if (can_cull) {
        const float asc = __builtin_fabsf(sc);
        const int tilt = (rx != 0u || rz != 0u);
        const float P[3] = { px, tilt ? py : py + 13.60f * sc, pz };
        const float R = (tilt ? 31.0f : 17.0f) * asc;
        if (sa2v_shpre_sphere_culled(g, P, 0.0f, R, g + mtx0)) {
            wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B48784u);
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const int fog_off = (g[d1] == 4u);
    if (fog_off) {
        g[0x025EFFCCu] = 0u;
        w15_call0(s, g, sub_42a870, 0x0042A870u, 0x006C93EDu); MARK(SELF);
    }

    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B48784u);
    const uint32_t m = w35_mtx_push(g);
    float M[12];
    memcpy(M, g + m, 48);
    w23_mtx_trans(M, px, py, pz);
    if (ry) w23_mtx_roty(g, M, ry);
    if (rz) w23_mtx_rotz(g, M, rz);
    w23_mtx_scale(M, sc, sc, sc);
    memcpy(g + m, M, 48);

    wr32(s + N_EAX, 0x00B492ECu); w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x006C94BAu); MARK(SELF);
    wr32(s + N_EAX, 0x00B48F64u); w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x006C94C4u); MARK(SELF);
    w35_mtx_pop(g);

    if (fog_off) {
        g[0x025EFFCCu] = 1u;
        w15_call0(s, g, sub_42a870, 0x0042A870u, 0x006C94F0u); MARK(SELF);
    }
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

static inline void w35_draw_item_icon_6df030(u8 *s, u8 *g, uint32_t esp0, const float base_M[12],
                                             int32_t icon, float ix, float iy, float iz,
                                             uint32_t ang_y, float isc, uint32_t self) {
    if (icon >= 11) return;
    uint32_t use_tl = 0x00B15EB4u;
    uint32_t use_idx = (uint32_t)icon;
    if (icon == 10) {
        const uint32_t cam = rd32(g + 0x01DD92A0u);
        const uint32_t p   = rd32(g + 0x01DE9600u + cam * 4u);
        if (p) {
            const int32_t ch = (int8_t)g[p + 1u];
            if (ch >= 0) { icon = ch + 10; use_idx = (uint32_t)icon; }
            const uint8_t cid2 = g[p + 3u];
            extern int sa2v_skins_ships_life(int ch) __attribute__((weak));
            if (cid2 < 17u && (cid2 >= 8u || (&sa2v_skins_ships_life && sa2v_skins_ships_life((int)cid2)))) {
                const uint32_t ltl = rd32(g + 0x0173B3D8u + (uint32_t)cid2 * 4u);
                const uint32_t larr = (ltl && ltl < 0x10000000u) ? rd32(g + ltl) : 0u;
                const uint32_t ltex = (larr && larr < 0x10000000u) ? rd32(g + larr + 8u) : 0u;
                if (ltex && ltex < 0x10000000u && rd32(g + ltex + 0x0Cu)) {
                    use_tl = ltl;
                    use_idx = 0u;
                }
            }
        }
    }
    const uint32_t ctx = rd32(g + 0x02670544u);
    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    wr32(g + ctx + 0x20u, use_tl);
    const uint32_t tl_arr = rd32(g + use_tl);
    const uint32_t texobj = rd32(g + tl_arr + use_idx * 12u + 8u);
    const uint32_t surf   = rd32(g + texobj + 0x0Cu);
    wr32(g + ctx + 0x08u, surf + 4u);
    wr32(g + ctx + 0x28u, use_idx);
    wr32(g + ctx + 0x14u, rd32(g + surf));

    const uint32_t m2 = w35_mtx_push(g);
    float M2[12];
    memcpy(M2, base_M, 48);
    w23_mtx_trans(M2, ix, iy, iz);
    if (ang_y) w23_mtx_roty(g, M2, ang_y);
    w23_mtx_scale(M2, isc, isc, isc);
    memcpy(g + m2, M2, 48);

    const uint32_t sp = esp0 - 8u;
    wr32(g + sp + 4u, 0u); wr32(g + sp, 0x006DF14Bu);
    wr32(s + N_ECX, m2); wr32(s + N_ESP, sp);
    sub_41fde0(s, 0x0041FDE0u, g); MARK(self);
    wr32(s + N_ESP, esp0);

    wr32(s + N_EAX, 1u); w15_call0(s, g, sub_41b1f0, 0x0041B1F0u, 0x006DF158u); MARK(self);
    w15_call0(s, g, sub_4293b0, 0x004293B0u, 0x006DF15Du); MARK(self);
    w15_call0(s, g, sub_4292e0, 0x004292E0u, 0x006DF162u); MARK(self);

    static const struct { float x, y, z; uint32_t col; float u, v; } icon_q[4] = {
        {  0.5f,  0.5f, 0.0f, 0xFFFFFFFFu, 0.0f, 0.0f },
        {  0.5f, -0.5f, 0.0f, 0xFFFFFFFFu, 0.0f, 1.0f },
        { -0.5f,  0.5f, 0.0f, 0xFFFFFFFFu, 1.0f, 0.0f },
        { -0.5f, -0.5f, 0.0f, 0xFFFFFFFFu, 1.0f, 1.0f },
    };
    const uint32_t base = rd32(g + 0x01933EF8u);
    uint32_t off = rd32(g + 0x01933F0Cu);
    /* Wave 39: pass icon_q directly to w36_ptcl24_draw so [0x01933F0C] never grows unboundedly; wrap on fallback. */
    if (w36_ptcl24_draw(g, 4u, base + off, icon_q)) {
        wr32(g + 0x01933EFCu, 0u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 0u);
        wr32(g + 0x01933F08u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
    } else {
        if (off + 96u >= 0x80000u) off = 0u;
        memcpy(g + base + off, icon_q, 96);
        wr32(g + 0x01933F0Cu, off + 96u);
        wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 4u);
        wr32(g + 0x01933F08u, off);   wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
        w15_call0(s, g, sub_41c070, 0x0041C070u, 0x006DF171u); MARK(self);
    }
    w35_mtx_pop(g);
}

__attribute__((used, retain, hot))
void *__wrap_sub_6c9500(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x006C9500u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);

    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const float sc = ldf(g + d1 + 0x28u);
    const uint32_t rx = rd32(g + d1 + 0x08u), ry = rd32(g + d1 + 0x0Cu), rz = rd32(g + d1 + 0x10u);
    const int popping = (sc > 1.0f);
    const int32_t icon = (int32_t)rd32(g + 0x00B493A0u + (uint32_t)g[d1 + 3u] * 8u);
    const uint32_t mtx0 = rd32(g + 0x01A557FCu);

    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    if (can_cull) {
        const float asc = __builtin_fabsf(sc);
        const int tilt = (rx != 0u || rz != 0u);
        const float cy_u = popping ? 13.60f : 14.30f;
        const float r_u  = tilt ? (popping ? 31.0f : 28.0f) : (popping ? 17.2f : 15.0f);
        const float P[3] = { px, tilt ? py : py + cy_u * sc, pz };
        if (sa2v_shpre_sphere_culled(g, P, 0.0f, r_u * asc, g + mtx0)) {
            const uint32_t ctx = rd32(g + 0x02670544u);
            if (icon != 7 && icon < 11) wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
            wr32(g + ctx + 0x20u, 0x00B48784u);
            wr32(g + 0x01A55844u, 0u);
            if (popping) {
                stf(g + 0x025EFFD0u, 0.0f); stf(g + 0x025EFFD4u, 0.0f);
                stf(g + 0x025EFFD8u, 0.0f); stf(g + 0x025EFFDCu, 0.0f);
            }
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const int fog_off = (g[d1] == 4u);
    if (fog_off) {
        g[0x025EFFCCu] = 0u;
        w15_call0(s, g, sub_42a870, 0x0042A870u, 0x006C9527u); MARK(SELF);
    }

    uint32_t sv_d8 = 0u, sv_68 = 0u, sv_d4 = 0u;
    if (popping) {
        float a = (float)(1.0 - ((double)sc - 1.0) * 0.25);
        if (a > 1.0f) a = 1.0f;
        else if (a < 0.0f) a = 0.0f;
        stf(g + 0x025EFFD0u, (float)((double)a * 0.699999988079071));
        stf(g + 0x025EFFD4u, 1.0f);
        stf(g + 0x025EFFD8u, 1.0f);
        stf(g + 0x025EFFDCu, 1.0f);
        sv_d8 = rd32(g + 0x025F02D8u);
        sv_68 = rd32(g + 0x025F0268u);
        sv_d4 = rd32(g + 0x025F02D4u);
        wr32(g + 0x01DEB6A4u, sv_d8);
        wr32(g + 0x01DEB6A8u, sv_68);
        wr32(g + 0x01DEB6A0u, sv_d4);
        wr32(g + 0x025F02D8u, (sv_d8 & 0xFFFFFDDFu) | 0x810u);
        wr32(g + 0x025F0268u, 0xFFu);
        wr32(g + 0x025F02D4u, 0x800u);
    }

    const uint32_t m = w35_mtx_push(g);
    float M[12];
    memcpy(M, g + m, 48);
    w23_mtx_trans(M, px, py, pz);
    if (ry) w23_mtx_roty(g, M, ry);
    if (rz) w23_mtx_rotz(g, M, rz);
    w23_mtx_scale(M, sc, sc, sc);
    memcpy(g + m, M, 48);

    if (icon != 7) {
        const uint32_t ang = (uint32_t)(int32_t)((double)ldf(g + d1 + 0x24u) * 182.04444885253906);
        w35_draw_item_icon_6df030(s, g, esp0, M, icon, 0.0f, 14.5f, 0.0f, ang, 9.0f, SELF);
    }

    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B48784u);
    if (popping) {
        wr32(s + N_EAX, 0x00B492ECu); w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x006C9714u); MARK(SELF);
    }
    wr32(s + N_EAX, 0x00B48B44u); w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x006C971Eu); MARK(SELF);
    if (popping) {
        wr32(s + N_EAX, 0x00B48F64u); w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x006C9734u); MARK(SELF);
    }
    w35_mtx_pop(g);

    if (popping) {
        stf(g + 0x025EFFD0u, 0.0f); stf(g + 0x025EFFD4u, 0.0f);
        stf(g + 0x025EFFD8u, 0.0f); stf(g + 0x025EFFDCu, 0.0f);
        wr32(g + 0x025F0268u, sv_68);
        wr32(g + 0x025F02D4u, sv_d4);
        wr32(g + 0x025F02D8u, sv_d8);
    }
    if (fog_off) {
        g[0x025EFFCCu] = 1u;
        w15_call0(s, g, sub_42a870, 0x0042A870u, 0x006C97A6u); MARK(SELF);
    }
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_4bc210(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x004BC210u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const uint32_t w38  = rd32(g + task + 0x38u);

    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const uint32_t ry = rd32(g + d1 + 0x0Cu);
    const float dy3  = ldf(g + w38 + 0x40u);
    const float sy2  = ldf(g + w38 + 0x44u);
    const float sh_y = (float)((double)ldf(g + w38 + 0x48u) + 0.5);

    const uint32_t mdl1 = rd32(g + 0x0166E538u);
    const uint32_t obj2 = rd32(g + 0x0166E560u);
    const uint32_t mdl2 = rd32(g + obj2 + 4u);
    const uint32_t obj3 = rd32(g + obj2 + 0x2Cu);
    const uint32_t mdl3 = rd32(g + obj3 + 4u);

    const float s4 = ldf(g + 0x0104DD30u);
    const float s6 = ldf(g + 0x0145D4D0u);
    const float sh_sc = s4 * s6;

    const u8 *cam_m = g + rd32(g + 0x01A557FCu);
    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);

    int draw1 = 1, draw2 = 1, draw3 = 1, draw_sh = 1;
    if (can_cull) {
        {
            const float cx = ldf(g + mdl1 + 8u), cy = ldf(g + mdl1 + 12u), cz = ldf(g + mdl1 + 16u), r = ldf(g + mdl1 + 20u);
            const float P[3] = { px, py + cy, pz };
            const float cn = (cx != 0.0f || cz != 0.0f) ? __builtin_sqrtf(cx * cx + cz * cz) : 0.0f;
            if (sa2v_shpre_sphere_culled(g, P, cn, r, cam_m)) draw1 = 0;
        }
        {
            const float cx = ldf(g + mdl2 + 8u), cy = ldf(g + mdl2 + 12u), cz = ldf(g + mdl2 + 16u), r = ldf(g + mdl2 + 20u);
            const float asy = __builtin_fabsf(sy2);
            const float P[3] = { px, py + cy * sy2, pz };
            const float cn = (cx != 0.0f || cz != 0.0f) ? __builtin_sqrtf(cx * cx + cz * cz) : 0.0f;
            if (sa2v_shpre_sphere_culled(g, P, cn, r * (asy > 1.0f ? asy : 1.0f), cam_m)) draw2 = 0;
        }
        {
            const float cx = ldf(g + mdl3 + 8u), cy = ldf(g + mdl3 + 12u), cz = ldf(g + mdl3 + 16u), r = ldf(g + mdl3 + 20u);
            const float P[3] = { px, py + dy3 + cy, pz };
            const float cn = (cx != 0.0f || cz != 0.0f) ? __builtin_sqrtf(cx * cx + cz * cz) : 0.0f;
            if (sa2v_shpre_sphere_culled(g, P, cn, r, cam_m)) draw3 = 0;
        }
        {
            const float P[3] = { px, sh_y, pz };
            const float r_sh = 7.2f * __builtin_fabsf(sh_sc);
            if (sa2v_shpre_sphere_culled(g, P, 0.0f, r_sh, cam_m)) draw_sh = 0;
        }
        if (!draw1 && !draw2 && !draw3 && !draw_sh) {
            wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B56374u);
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);

    if (draw1 || draw2 || draw3) {
        wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x0166CFF0u);
        const uint32_t m1 = w35_mtx_push(g);
        float M1[12];
        memcpy(M1, g + m1, 48);
        w23_mtx_trans(M1, px, py, pz);
        if (ry) w23_mtx_roty(g, M1, ry);
        memcpy(g + m1, M1, 48);

        if (draw1) {
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) | 0x2400u);
            wr32(s + N_EAX, mdl1);
            w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x004BC292u); MARK(SELF);
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
        } else {
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
        }

        if (draw2) {
            const uint32_t m2 = w35_mtx_push(g);
            float M2[12];
            memcpy(M2, M1, 48);
            w23_mtx_scale(M2, 1.0f, sy2, 1.0f);
            memcpy(g + m2, M2, 48);
            const float old_r2 = ldf(g + mdl2 + 0x14u);
            stf(g + mdl2 + 0x14u, 0.0f);
            wr32(s + N_EAX, mdl2);
            w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x004BC328u); MARK(SELF);
            stf(g + mdl2 + 0x14u, old_r2);
            w35_mtx_pop(g);
        }

        if (draw3) {
            w23_mtx_trans(M1, 0.0f, dy3, 0.0f);
            memcpy(g + m1, M1, 48);
            const int fog_tgl = (rd32(g + 0x01AEFE64u) != 0u);
            if (fog_tgl) {
                g[0x025EFFCCu] = 0u;
                w15_call0(s, g, sub_42a870, 0x0042A870u, 0x004BC383u); MARK(SELF);
            }
            wr32(s + N_EAX, mdl3);
            w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x004BC3B5u); MARK(SELF);
            if (fog_tgl) {
                g[0x025EFFCCu] = 1u;
                w15_call0(s, g, sub_42a870, 0x0042A870u, 0x004BC3CBu); MARK(SELF);
            }
        }
        w35_mtx_pop(g);
    }

    if (draw_sh) {
        wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B56374u);
        const uint32_t msh = w35_mtx_push(g);
        float Msh[12];
        memcpy(Msh, g + msh, 48);
        w23_mtx_trans(Msh, px, sh_y, pz);
        w23_mtx_scale(Msh, sh_sc, 1.0f, sh_sc);
        memcpy(g + msh, Msh, 48);
        wr32(s + N_EBX, 0x00B58288u);
        w15_call0(s, g, sub_42b5a0, 0x0042B5A0u, 0x006BD587u); MARK(SELF);
        w35_mtx_pop(g);
    } else {
        wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B56374u);
    }

    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- Wave 36: SH Safe (0x635C80) — 3-way ow_sub_pre + far quad frustum cull ---- */
static void w36_safe_glow(u8 *s, u8 *g, uint32_t esp0, uint8_t fl_cnt, uint32_t self) {
    float f_scale, f_alpha;
    if (fl_cnt < 15u) {
        f_alpha = 1.0f;
        f_scale = (float)((double)(float)((double)fl_cnt / 15.0) * 0.5);
    } else {
        const float t = (float)(1.0 - ((double)fl_cnt - 15.0) / 13.0);
        f_alpha = t;
        f_scale = (float)((1.0 - (double)t) * 0.5 + 0.5);
    }
    if (f_scale > 1.0f) f_scale = 1.0f; else if (f_scale < 0.0f) f_scale = 0.0f;
    if (f_alpha > 1.0f) f_alpha = 1.0f; else if (f_alpha < 0.0f) f_alpha = 0.0f;
    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00E7F838u);
    w15_call0(s, g, sub_429710, 0x00429710u, 0x00635E00u); MARK(self);
    const uint32_t m2 = rd32(g + 0x01A557FCu);
    float M2[12]; memcpy(M2, g + m2, 48);
    w23_mtx_scale(M2, 1.0f, 1.0f, (float)((double)f_scale * 1.5));
    memcpy(g + m2, M2, 48);
    g[0x025EFFCCu] = 0u;
    w15_call0(s, g, sub_42a870, 0x0042A870u, 0x00635E56u); MARK(self);
    const uint32_t col = (((uint32_t)(int32_t)(float)((double)f_alpha * 254.0)) << 24) | 0x00FFFFFFu;
    const uint32_t sp = esp0 - 8u;
    wr32(g + sp + 4u, col); wr32(g + sp, 0x00635E9Eu);
    wr32(s + N_EBX, rd32(g + 0x00E89BB4u)); wr32(s + N_ESP, sp);
    sub_493860(s, 0x00493860u, g); MARK(self);
    wr32(s + N_ESP, esp0);
    g[0x025EFFCCu] = 1u;
    w15_call0(s, g, sub_42a870, 0x0042A870u, 0x00635EADu); MARK(self);
    w35_mtx_pop(g);
}

__attribute__((used, retain, hot))
void *__wrap_sub_635c80(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x00635C80u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const uint32_t w38  = rd32(g + task + 0x38u);
    const int32_t  rotX = (int32_t)rd32(g + d1 + 8u);
    const uint32_t lo3  = (uint32_t)((rotX & 0xF) % 3);
    const uint32_t hi3  = (uint32_t)(((rotX >> 4) & 0xF) % 3);
    const uint32_t cidx = (lo3 + hi3) % 3u;

    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    int near3d = 0;
    if (lo3 == 0u) {
        const uint32_t cam = rd32(g + 0x01DD92A0u);
        const uint32_t cp  = rd32(g + cam * 4u + 0x01DD92B0u);
        const float dx = ldf(g + cp) - px, dy = ldf(g + cp + 4u) - py, dz = ldf(g + cp + 8u) - pz;
        const float d2 = dx * dx + dy * dy + dz * dz;
        const float dist = (d2 > (float)ldd(g + 0x00904DE0u)) ? __builtin_sqrtf(d2) : 0.0f;
        if (dist < ldf(g + 0x00E89C6Cu)) near3d = 1;
    }

    const uint32_t ctx = rd32(g + 0x02670544u);
    if (!near3d) {
        /* Far billboard quad at w38 + 0x48 */
        const uint32_t tl = rd32(g + cidx * 4u + 0x00E89C3Cu);
        const uint32_t t0 = rd32(g + rd32(g + tl) + 8u);
        const uint32_t th = rd32(g + t0 + 0x0Cu);
        wr32(g + ctx + 0x20u, tl);
        wr32(g + ctx + 0x08u, th + 4u);
        wr32(g + ctx + 0x28u, 0u);
        wr32(g + ctx + 0x14u, rd32(g + th));
        const uint32_t mptr = rd32(g + 0x01A557FCu);
        if ((rd32(g + 0x025F02D8u) & 0x100u) != 0u) {
            const float f564 = ldf(g + 0x02670564u), f560 = ldf(g + 0x02670560u);
            if (f564 > 0.0f && f560 > f564) {
                const float f568 = ldf(g + 0x02670568u), f56C = ldf(g + 0x0267056Cu);
                const float f570 = ldf(g + 0x02670570u), f574 = ldf(g + 0x02670574u);
                const float fk0  = ldf(g + 0x02670300u), fk4  = ldf(g + 0x02670304u);
                float MV[12]; memcpy(MV, g + mptr, 48);
                unsigned m_all = 0x1Fu; int any_behind = 0;
                const u8 *vp = g + w38 + 0x48u;
                for (unsigned j = 0; j < 4u; j++, vp += 0x18u) {
                    const float qx = ldf(vp), qy = ldf(vp + 4u), qz = ldf(vp + 8u);
                    const float vz = MV[8]*qx + MV[9]*qy + MV[10]*qz + MV[11];
                    if (vz >= -f564) { any_behind = 1; m_all &= 1u; }
                    if (-vz <= f560) m_all &= ~1u;
                    if (!any_behind && (m_all & 0x1Eu)) {
                        const float d = -vz, eps = 1e-3f * d + 1e-4f;
                        const float vx = MV[0]*qx + MV[1]*qy + MV[2]*qz + MV[3];
                        const float vy = MV[4]*qx + MV[5]*qy + MV[6]*qz + MV[7];
                        if (fk0 * vx <= f568 * d + eps) m_all &= ~2u;
                        if (fk0 * vx >= f56C * d - eps) m_all &= ~4u;
                        if (fk4 * vy <= f570 * d + eps) m_all &= ~8u;
                        if (fk4 * vy >= f574 * d - eps) m_all &= ~16u;
                    }
                }
                if (m_all && (!any_behind || (m_all & 1u))) {
                    wr32(s + N_ESP, esp0 + 4u);
                    return memory;
                }
            }
        }
        const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
        const uint32_t sp = esp0 - 8u;
        wr32(g + sp + 4u, 0u); wr32(g + sp, 0x00636174u);
        wr32(s + N_ECX, mptr); wr32(s + N_ESP, sp);
        sub_41fde0(s, 0x0041FDE0u, g); MARK(SELF);
        wr32(s + N_ESP, esp0);
        wr32(s + N_EAX, 1u); w15_call0(s, g, sub_41b1f0, 0x0041B1F0u, 0x0063617Fu); MARK(SELF);
        w15_call0(s, g, sub_429170, 0x00429170u, 0x00636184u); MARK(SELF);
        wr32(s + N_EAX, w38 + 0x48u); wr32(s + N_ECX, 4u);
        w15_call0(s, g, sub_781370, 0x00781370u, 0x0063618Eu); MARK(SELF);
        wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }

    const uint32_t ry = rd32(g + d1 + 0x0Cu);
    const uint8_t fl_cnt = g[d1 + 3u];
    const float split_dx = ldf(g + w38 + 0x44u);
    const int normal_safe = (split_dx == 0.0f && (int8_t)g[d1] < 2);

    if (normal_safe) {
        const uint32_t obj_root = rd32(g + hi3 * 4u + 0x00E89C60u);
        const uint32_t tl = rd32(g + cidx * 4u + 0x00E89C48u);
        const uint32_t obj_ch = rd32(g + obj_root + 0x2Cu);
        const uint32_t rz = rd32(g + d1 + 0x10u);
        const int want_led = ((rd32(g + 0x0174B03Cu) % 48u) > 20u && g[d1] == 0u && g[d1 + 1u] == 1u);
        const int ow_ok = (sa2v_ow_sub_pre && sa2v_ow_sub_post && sa2v_ow_ensure_cam) ? sa2v_ow_ensure_cam(g) : 0;
        const uint32_t sig1 = rd32(g + d1 + 0x14u) ^ rd32(g + d1 + 0x18u) ^ rd32(g + d1 + 0x1Cu) ^ ry ^ (hi3 << 8) ^ (cidx << 16);

        const int ow1 = ow_ok ? sa2v_ow_sub_pre(g, task,      SELF, sig1) : 0;
        const int ow2 = (want_led && ow_ok) ? sa2v_ow_sub_pre(g, task | 1u, SELF, sig1 ^ 0x11111111u) : 0;
        const int ow3 = ow_ok ? sa2v_ow_sub_pre(g, task | 2u, SELF, sig1 ^ rz ^ 0x22222222u) : 0;

        if (!fl_cnt && ow1 == 1 && (!want_led || ow2 == 1) && ow3 == 1) {
            wr32(g + ctx + 0x20u, tl);
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }

        const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
        const uint32_t m = w35_mtx_push(g);
        float M[12]; memcpy(M, g + m, 48);
        w23_mtx_trans(M, px, py, pz);
        if (ry) w23_mtx_roty(g, M, ry);
        memcpy(g + m, M, 48);

        if (fl_cnt) w36_safe_glow(s, g, esp0, fl_cnt, SELF);

        wr32(g + ctx + 0x20u, tl);
        if (ow1 != 1) {
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) | 0x2400u);
            wr32(s + N_EAX, rd32(g + obj_root + 4u));
            w15_call0(s, g, sub_4932c0, 0x004932C0u, 0x00635F40u); MARK(SELF);
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
            if (ow1 == 2) sa2v_ow_sub_post(g);
        } else {
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
        }

        if (want_led && ow2 != 1) {
            wr32(g + ctx + 0x20u, tl);
            wr32(s + N_EAX, rd32(g + rd32(g + obj_ch + 0x30u) + 4u));
            w15_call0(s, g, sub_4932c0, 0x004932C0u, 0x00635F80u); MARK(SELF);
            if (ow2 == 2) sa2v_ow_sub_post(g);
        }

        if (ow3 != 1) {
            const uint32_t door_mdl = rd32(g + obj_ch + 4u);
            wr32(g + ctx + 0x20u, tl);
            if (rz) {
                const float cx = ldf(g + door_mdl + 0x14u), cy = ldf(g + door_mdl + 0x18u), cz = ldf(g + door_mdl + 0x1Cu);
                w23_mtx_trans(M, cx, cy, cz);
                w23_mtx_rotz(g, M, rz);
                w23_mtx_trans(M, -cx, -cy, -cz);
                memcpy(g + m, M, 48);
            }
            wr32(s + N_EAX, door_mdl);
            w15_call0(s, g, sub_4932c0, 0x004932C0u, 0x00635FDDu); MARK(SELF);
            if (ow3 == 2) sa2v_ow_sub_post(g);
        }

        w35_mtx_pop(g);
        wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }

    /* Split/broken safe (split_dx != 0 || d1[0] >= 2) */
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t m = w35_mtx_push(g);
    float M[12]; memcpy(M, g + m, 48);
    w23_mtx_trans(M, px, py, pz);
    if (ry) w23_mtx_roty(g, M, ry);
    memcpy(g + m, M, 48);
    if (fl_cnt) w36_safe_glow(s, g, esp0, fl_cnt, SELF);
    wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) | 0x2400u);
    w23_mtx_trans(M, split_dx, 0.0f, 0.0f);
    memcpy(g + m, M, 48);
    wr32(g + ctx + 0x20u, rd32(g + cidx * 4u + 0x00E8929Cu));
    wr32(s + N_EAX, rd32(g + rd32(g + hi3 * 4u + 0x00E89C30u) + 4u));
    w15_call0(s, g, sub_4932c0, 0x004932C0u, 0x0063605Au); MARK(SELF);
    w23_mtx_trans(M, -2.0f * split_dx, 0.0f, 0.0f);
    memcpy(g + m, M, 48);
    wr32(g + ctx + 0x20u, rd32(g + cidx * 4u + 0x00E89C18u));
    wr32(s + N_EAX, rd32(g + rd32(g + hi3 * 4u + 0x00E89C24u) + 4u));
    w15_call0(s, g, sub_4932c0, 0x004932C0u, 0x006360E0u); MARK(SELF);
    wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
    w35_mtx_pop(g);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- Wave 36: Shared Laser Cage (0x6DC900) — per-model sphere cull + static ow_sub_pre ---- */
static inline void w36_draw_tinted_cnk(u8 *s, u8 *g, uint32_t esp0, uint32_t mdl, uint32_t tint, uint32_t self) {
    const uint32_t vlist = rd32(g + mdl);
    if (tint != 0xFFFFFFFFu && (rd32(g + vlist) & 0xFFFFu) == 0x23u) {
        const uint32_t sp = esp0 - 8u;
        wr32(g + sp, 0x006DCA94u);
        wr32(s + N_EAX, tint); wr32(s + N_EDX, vlist); wr32(s + N_ESP, sp);
        sub_6bb280(s, 0x006BB280u, g); MARK(self);
        wr32(g + mdl, 0x01DEFE20u);
        wr32(g + sp + 4u, mdl); wr32(g + sp, 0x006DCAA4u);
        wr32(s + N_ESP, sp);
        sub_42e660(s, 0x0042E660u, g); MARK(self);
        wr32(g + mdl, vlist);
        wr32(s + N_ESP, esp0);
    } else {
        wr32(s + N_EAX, mdl);
        w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x006DCAB9u); MARK(self);
    }
}

__attribute__((used, retain, hot))
void *__wrap_sub_6dc900(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x006DC900u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const uint32_t w38  = rd32(g + task + 0x38u);

    const float px = ldf(g + d1 + 0x14u);
    const float py = (float)((double)ldf(g + w38) + (double)ldf(g + d1 + 0x18u) + 20.0);
    const float pz = ldf(g + d1 + 0x1Cu);
    const uint32_t ry = rd32(g + d1 + 0x0Cu);
    const float sx = (float)((double)ldf(g + d1 + 0x20u) + 1.0);
    const float sz = (float)((double)ldf(g + d1 + 0x28u) + 1.0);
    const float asx = __builtin_fabsf(sx), asz = __builtin_fabsf(sz);
    float max_s = (asx > asz) ? asx : asz;
    if (max_s < 1.0f) max_s = 1.0f;

    const u8 *cam_m = g + rd32(g + 0x01A557FCu);
    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);

    int draw1 = (rd32(g + 0x01AEFE1Cu) == 0u), draw2 = 1, draw3 = 1, draw4 = 1;
    if (can_cull) {
        if (draw1) {
            const float P1[3] = { px, py + ldf(g + 0x00B18094u + 12u), pz };
            if (sa2v_shpre_sphere_culled(g, P1, 0.0f, ldf(g + 0x00B18094u + 20u), cam_m)) draw1 = 0;
        }
        {
            const float P2[3] = { px, py + ldf(g + 0x00B18ECCu + 12u), pz };
            if (sa2v_shpre_sphere_culled(g, P2, 0.0f, ldf(g + 0x00B18ECCu + 20u) * max_s, cam_m)) draw2 = 0;
        }
        {
            const float P3[3] = { px, py + ldf(g + 0x00B18E0Cu + 12u), pz };
            if (sa2v_shpre_sphere_culled(g, P3, 0.0f, ldf(g + 0x00B18E0Cu + 20u) * max_s, cam_m)) draw3 = 0;
        }
        {
            const float P4[3] = { px, py + ldf(g + 0x00B18404u + 12u), pz };
            if (sa2v_shpre_sphere_culled(g, P4, 0.0f, ldf(g + 0x00B18404u + 20u) * max_s, cam_m)) draw4 = 0;
        }
        if (!draw1 && !draw2 && !draw3 && !draw4) {
            wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B17B64u);
            wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    const uint32_t ctx = rd32(g + 0x02670544u);
    uint32_t py_bits; memcpy(&py_bits, &py, 4);
    const uint32_t sig1 = rd32(g + d1 + 0x14u) ^ py_bits ^ rd32(g + d1 + 0x1Cu) ^ ry;
    const uint32_t sig4 = sig1 ^ rd32(g + d1 + 0x20u) ^ rd32(g + d1 + 0x28u) ^ 0x44444444u;
    const int ow_ok = (sa2v_ow_sub_pre && sa2v_ow_sub_post && sa2v_ow_ensure_cam) ? sa2v_ow_ensure_cam(g) : 0;
    const int ow1 = (draw1 && ow_ok) ? sa2v_ow_sub_pre(g, task,      SELF, sig1) : 0;
    const int ow4 = (draw4 && ow_ok) ? sa2v_ow_sub_pre(g, task | 1u, SELF, sig4) : 0;

    if ((!draw1 || ow1 == 1) && !draw2 && !draw3 && (!draw4 || ow4 == 1)) {
        wr32(g + ctx + 0x20u, 0x00B17B64u);
        wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t m = w35_mtx_push(g);
    float M[12]; memcpy(M, g + m, 48);
    w23_mtx_trans(M, px, py, pz);
    if (ry) w23_mtx_roty(g, M, ry);
    memcpy(g + m, M, 48);

    if (draw1 && ow1 != 1) {
        wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) | 0x2400u);
        wr32(g + ctx + 0x20u, 0x00B17B84u);
        wr32(s + N_EAX, 0x00B18094u);
        w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x006DC9A1u); MARK(SELF);
        wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
        if (ow1 == 2) sa2v_ow_sub_post(g);
    } else {
        wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
    }

    if (draw2 || draw3 || (draw4 && ow4 != 1)) {
        w23_mtx_scale(M, sx, 1.0f, sz);
        memcpy(g + m, M, 48);
    }

    if (draw2 || draw3) {
        const uint32_t kind = rd32(g + d1 + 8u) & 3u;
        const int is_off = (kind == 2u || kind == 3u) && ((g[0x01DE9460u + (rd32(g + d1 + 0x10u) & 0xFFu)] & 1u) != 0u);
        uint32_t tint1 = 0xFF101010u, tint2 = 0xFF202020u;
        if (!is_off) {
            const uint32_t fc = rd32(g + 0x0174B03Cu);
            if (draw2) {
                float sn, cs; w23_sincos24(g, (fc * 9u) << 8, &sn, &cs);
                tint1 = w23_lerp_argb(0xFF101010u, 0xFFFFFFFFu, (float)((double)sn * 0.5 + 0.5));
            }
            if (draw3) {
                const uint32_t rem = fc % 30u;
                float t2;
                if (rem < 5u) t2 = 1.0f - (float)rem / 5.0f;
                else if (rem <= 15u) t2 = 0.0f;
                else if (rem - 15u < 5u) t2 = (float)(rem - 15u) / 5.0f;
                else t2 = 1.0f;
                if (t2 < 0.0f) t2 = 0.0f; else if (t2 > 1.0f) t2 = 1.0f;
                tint2 = w23_lerp_argb(0xFF202020u, 0xFFFFFFFFu, t2);
            }
        }
        wr32(g + ctx + 0x20u, 0x00B17B98u);
        if (draw2) w36_draw_tinted_cnk(s, g, esp0, 0x00B18ECCu, tint1, SELF);
        if (draw3) w36_draw_tinted_cnk(s, g, esp0, 0x00B18E0Cu, tint2, SELF);
    }

    if (draw4 && ow4 != 1) {
        wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) | 0x2400u);
        wr32(g + ctx + 0x20u, 0x00B17B64u);
        wr32(s + N_EAX, 0x00B18404u);
        w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x006DCB25u); MARK(SELF);
        wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
        if (ow4 == 2) sa2v_ow_sub_post(g);
    } else {
        wr32(g + ctx + 0x20u, 0x00B17B64u);
        wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
    }

    w35_mtx_pop(g);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- Wave 36: Shared 2D Subtitle/Text Glyph Line (0x762AA0) — GBIX cache + hoisted 2D + sub_4291b0 + stitched strip ---- */
static inline uint32_t w36_find_gbix_77f4d0(const u8 *g, uint32_t gbix) {
    static struct { uint32_t base, n, gbix, surf; } gc[64];
    const uint32_t base = rd32(g + 0x02670590u);
    const int32_t  n    = (int32_t)rd32(g + 0x0267058Cu);
    if (n <= 0 || base < 0x10000u) return 0u;
    const uint32_t h = (gbix * 2654435761u) >> 26;
    if (__builtin_expect(gc[h].gbix == gbix && gc[h].base == base && gc[h].n == (uint32_t)n && gc[h].surf != 0u, 1)) {
        if (__builtin_expect(rd32(g + gc[h].surf) == gbix, 1)) return gc[h].surf + 4u;
    }
    uint32_t ent = base;
    for (int32_t i = 0; i < n; i++, ent += 0x18u) {
        const uint32_t surf = rd32(g + ent + 0x0Cu);
        if (surf && rd32(g + surf) == gbix) {
            gc[h].base = base; gc[h].n = (uint32_t)n; gc[h].gbix = gbix; gc[h].surf = surf;
            return surf + 4u;
        }
    }
    return 0u;
}

static void w36_762aa0_flush(u8 *s, u8 *g, w23_hud_sess *st, uint32_t ctx, uint32_t surf4, const w23_hud_v *vb, uint32_t nv) {
    if (nv < 4u) return;
    wr32(g + ctx + 8u, surf4);
    if (!st->started) {
        w15_call0(s, g, sub_429070, 0x00429070u, 0x0077F52Du);
        wr32(g + 0x01A557A4u, 3u);
        wr32(g + 0x01A557A8u, 0u); wr32(g + 0x01A557ACu, 0u); wr32(g + 0x01A557B0u, 0u); wr32(g + 0x01A557B4u, 0u);
        w15_call0(s, g, sub_4293b0, 0x004293B0u, 0x0077F55Cu);
        w15_call0(s, g, sub_4292e0, 0x004292E0u, 0x0077F561u);
        st->started = 1;
        st->last_surf = surf4;
        st->last_fmtE = (surf4 >= 0x10000u && rd32(g + surf4) == 0xEu);
    } else if (surf4 != st->last_surf) {
        const int is_fmtE = (surf4 >= 0x10000u && rd32(g + surf4) == 0xEu);
        if (is_fmtE != st->last_fmtE) {
            w15_call0(s, g, sub_4293b0, 0x004293B0u, 0x0077F55Cu);
            st->last_fmtE = is_fmtE;
        }
        if (surf4 >= 0x10000u) w15_call0(s, g, sub_4291b0, 0x004291B0u, 0x00429479u);
        else                   w15_call0(s, g, sub_4292e0, 0x004292E0u, 0x0077F561u);
        st->last_surf = surf4;
    }
    const uint32_t base = rd32(g + 0x01933EF8u), off = rd32(g + 0x01933F0Cu);
    const uint32_t bytes = nv * 24u;
    memcpy(g + base + off, vb, bytes);
    wr32(g + 0x01933F0Cu, off + bytes);
    if (w36_ptcl24_draw(g, nv, base + off, NULL)) {
        st->decl_set = 1;
    } else {
        wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u);
        wr32(g + 0x01933F04u, nv);    wr32(g + 0x01933F08u, off);
        wr32(g + 0x01933F10u, 0u);    wr32(g + 0x01933F14u, 0u);
        w15_call0(s, g, sub_41c070, 0x0041C070u, 0x0077F649u);
        st->decl_set = 1;
    }
}

__attribute__((used, retain, hot))
void *__wrap_sub_762aa0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x00762AA0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);

    if (g[0x0174AFF9u] != 0u || g[0x0174AFCBu] == 0u) {
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }
    const uint32_t parent = rd32(g + task + 8u);
    if (parent != 0u && (rd16z(g + rd32(g + parent + 0x34u) + 4u) & 0x200u) != 0u) {
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t ctx = rd32(g + 0x02670544u);

    /* 0x7623E0 on first child */
    if (parent != 0u && rd32(g + parent + 0x0Cu) == task) {
        g[0x025EFFCCu] = 0u;
        if (rd32(g + 0x01A55808u) == 0u) w15_fog_apply(s, g);
        wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
        wr32(g + ctx + 0x20u, rd32(g + 0x01AF01ACu));
    }

    const int32_t nchars = (int32_t)(int8_t)g[d1 + 1u];
    if (nchars > 0) {
        const uint8_t alpha = (uint8_t)(int32_t)((double)ldf(g + d1 + 0x28u) * 255.0);
        const uint32_t col = ((uint32_t)alpha << 24) + rd32(g + d1 + 0x0Cu);
        const double step = (double)ldf(g + d1 + 0x20u) * 16.0;
        float x0 = ldf(g + d1 + 0x14u);
        const float y0 = ldf(g + d1 + 0x18u);
        float x1 = (float)((double)x0 + step);
        const float y1 = (float)((double)y0 + step);
        const float invz = (float)(-1.0 / (double)ldf(g + 0x008AE548u));
        const float oy0 = y0 * invz, oy1 = y1 * invz;

        w23_hud_v vb[192];
        w23_hud_sess sess = { 0, 0, 0, 0u };
        uint32_t nv = 0u, cur_surf = 0xFFFFFFFFu;
        uint32_t ptr = rd32(g + d1 + 8u);

        for (int32_t i = 0; i < nchars; i++, ptr += 0x10u) {
            const uint32_t surf4 = w36_find_gbix_77f4d0(g, rd32(g + ptr));
            if (nv > 0u && (surf4 != cur_surf || nv + 6u > 192u)) {
                w36_762aa0_flush(s, g, &sess, ctx, cur_surf, vb, nv);
                nv = 0u;
            }
            cur_surf = surf4;
            const float ox0 = x0 * invz, ox1 = x1 * invz;
            if (nv > 0u) {
                vb[nv] = vb[nv - 1u];
                vb[nv + 1u].x = ox0; vb[nv + 1u].y = oy0; vb[nv + 1u].z = invz; vb[nv + 1u].col = col; vb[nv + 1u].u = 0.0f; vb[nv + 1u].v = 0.0f;
                nv += 2u;
            }
            w23_hud_v *q = vb + nv;
            q[0].x = ox0; q[0].y = oy0; q[0].z = invz; q[0].col = col; q[0].u = 0.0f; q[0].v = 0.0f;
            q[1].x = ox0; q[1].y = oy1; q[1].z = invz; q[1].col = col; q[1].u = 0.0f; q[1].v = 1.0f;
            q[2].x = ox1; q[2].y = oy0; q[2].z = invz; q[2].col = col; q[2].u = 1.0f; q[2].v = 0.0f;
            q[3].x = ox1; q[3].y = oy1; q[3].z = invz; q[3].col = col; q[3].u = 1.0f; q[3].v = 1.0f;
            nv += 4u;
            x0 = (float)((double)x0 + step);
            x1 = (float)((double)x1 + step);
        }
        if (nv > 0u) w36_762aa0_flush(s, g, &sess, ctx, cur_surf, vb, nv);
        if (sess.started) {
            wr32(g + 0x01A557A4u, 0u);
            wr32(g + 0x01933EFCu, 0u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 0u);
            wr32(g + 0x01933F08u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
        }
    }

    /* Restore fog on last child */
    if (parent != 0u && rd32(g + rd32(g + parent + 0x0Cu) + 4u) == task) {
        g[0x025EFFCCu] = 1u;
        if (rd32(g + 0x01A55808u) == 0u) w15_fog_apply(s, g);
    }

    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ==== Wave 36: Sand Ocean Stage Hotspots + Shared Ground Item Box (0x6C83B0 / 0x6C8280) ==== */
extern gfn sub_781cb0, sub_42d6d0, sub_782000;
extern void sa2v_ow_anim_dirty(void) __attribute__((weak));

static inline void so_fog_set(u8 *s, u8 *g, uint32_t esp0, uint8_t en) {
    g[0x025EFFCCu] = en;
    if (rd32(g + 0x01A55808u) != 0u) return;
    const uint32_t f_en = en ? rd32(g + 0x0193411Cu) : 0u;
    const uint32_t dev = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
    if (&sa2v_d3d9_fog_set_direct && dev >= 0x10000u && rs >= 0x10000u) {
        const uint32_t col = rd32(g + 0x019341C0u);
        const float near_f = ldf(g + 0x019341C4u), far_f = ldf(g + 0x019341C8u);
        const float c50_51[8] = {
            (float)(int32_t)f_en,
            f_en ? near_f : ldf(g + 0x008AF004u),
            f_en ? far_f  : ldf(g + 0x00905060u),
            ldf(g + 0x008AF004u),
            (float)((double)(col & 0xFFu) / 255.0),
            (float)((double)((col >> 8) & 0xFFu) / 255.0),
            (float)((double)((col >> 16) & 0xFFu) / 255.0),
            (float)((double)((col >> 24) & 0xFFu) / 255.0)
        };
        if (sa2v_d3d9_fog_set_direct(g, dev, c50_51)) {
            wr32(g + rs + 0x1Cu, f_en);
            stf(g + rs + 0x24u, near_f);
            stf(g + rs + 0x20u, far_f);
            memcpy(g + rs + 0x28u, &c50_51[4], 16u);
            const uint32_t f0 = rd32(g + 0x01AF1960u);
            const uint32_t f1 = f_en ? (f0 | 2u) : (f0 & ~2u);
            wr32(g + 0x01AF1960u, f1);
            if (__builtin_expect(f1 != f0, 0)) {
                wr32(s + N_EAX, 1u);
                wr32(s + N_ESP, esp0);
                w15_call0(s, g, sub_41b1f0, 0x0041B1F0u, f_en ? 0x00424599u : 0x004245B1u);
                wr32(s + N_ESP, esp0);
            }
            return;
        }
    }
    wr32(s + N_ESP, esp0);
    w15_fog_apply(s, g);
    wr32(s + N_ESP, esp0);
}

static inline int so_view_culled(const u8 *g, float vx, float vy, float vz, float R) {
    if (!(R > 0.0f)) return 0;
    const float A560 = ldf(g + 0x02670560u), A564 = ldf(g + 0x02670564u);
    const float A568 = ldf(g + 0x02670568u), A56C = ldf(g + 0x0267056Cu);
    const float A570 = ldf(g + 0x02670570u), A574 = ldf(g + 0x02670574u);
    const float K0   = ldf(g + 0x02670300u), K4   = ldf(g + 0x02670304u);
    const float m = 1e-4f * (R + __builtin_fabsf(vx) + __builtin_fabsf(vy) + __builtin_fabsf(vz)) + 1e-4f;
    const float d = R - vz;
    if (A564 - (d + m) > 1e-4f * (__builtin_fabsf(A564) + __builtin_fabsf(d)) + 1e-5f) return 1;
    if ((-vz - R - m) - A560 > 1e-4f * (__builtin_fabsf(-vz - R) + __builtin_fabsf(A560)) + 1e-5f) return 1;
    const float dh = d + m, dl = d - m;
    const float xlo = vx - R - m, xhi = vx + R + m;
    const float ylo = vy - R - m, yhi = vy + R + m;
    const float pxa = K0 * xlo, pxb = K0 * (vx - R + m), pxl = pxa < pxb ? pxa : pxb;
    const float axa = A568 * dl, axb = A568 * dh, axh = axa > axb ? axa : axb;
    if (pxl - axh > 1e-4f * (__builtin_fabsf(pxl) + __builtin_fabsf(axh)) + 1e-5f) return 1;
    const float qxa = K0 * (vx + R - m), qxb = K0 * xhi, qxh = qxa > qxb ? qxa : qxb;
    const float bxa = A56C * dl, bxb = A56C * dh, bxl = bxa < bxb ? bxa : bxb;
    if (bxl - qxh > 1e-4f * (__builtin_fabsf(bxl) + __builtin_fabsf(qxh)) + 1e-5f) return 1;
    const float uya = K4 * (vy + R - m), uyb = K4 * yhi, uyl = uya < uyb ? uya : uyb;
    const float cya = A570 * dl, cyb = A570 * dh, cyh = cya > cyb ? cya : cyb;
    if (uyl - cyh > 1e-4f * (__builtin_fabsf(uyl) + __builtin_fabsf(cyh)) + 1e-5f) return 1;
    const float wya = K4 * ylo, wyb = K4 * (vy - R + m), wyh = wya > wyb ? wya : wyb;
    const float eya = A574 * dl, eyb = A574 * dh, eyl = eya < eyb ? eya : eyb;
    if (eyl - wyh > 1e-4f * (__builtin_fabsf(eyl) + __builtin_fabsf(wyh)) + 1e-5f) return 1;
    return 0;
}

static inline float so_pulse_6bb5d0(const u8 *g, uint32_t period, uint32_t ramp, uint32_t hold) {
    const uint32_t rem = rd32(g + 0x0174B03Cu) % period;
    float v;
    if ((int32_t)rem < (int32_t)ramp) v = 1.0f - (float)(int32_t)rem / (float)(int32_t)ramp;
    else if ((int32_t)rem > (int32_t)hold) {
        const int32_t d = (int32_t)(rem - hold);
        if (d < (int32_t)ramp) v = (float)d / (float)(int32_t)ramp;
        else return 1.0f;
    } else return 0.0f;
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

/* ---- 1. Sand Ocean Sky + Moon + 13 Sand-Sea Animated Meshes (0x6569D0 + tail 0x658BF0) ---- */
static uint32_t so_uv_inited_mask, so_uv_last_fc, so_uv_last_lvl;
static inline void so_uv_reset_once(u8 *s, u8 *g, uint32_t esp0, uint32_t bit, uint32_t uvs, uint32_t mdl) {
    if (__builtin_expect(so_uv_inited_mask & (1u << bit), 1)) return;
    const uint32_t sp = ((esp0 - 0x40u) & ~0xFu) - 16u;
    wr32(g + sp + 12u, 0u);
    wr32(g + sp +  8u, 0u);
    wr32(g + sp +  4u, mdl);
    wr32(g + sp,       0x00795951u);
    wr32(s + N_EAX, uvs);
    wr32(s + N_ESP, sp);
    sub_795d60(s, 0x00795D60u, g);
    wr32(s + N_ESP, esp0);
    so_uv_inited_mask |= (1u << bit);
}

__attribute__((used, retain, hot))
void *__wrap_sub_6569d0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x006569D0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t ctx = rd32(g + 0x02670544u);
    const uint32_t vis = rd32(g + 0x0174B060u);
    const uint32_t fc  = rd32(g + 0x0174B03Cu);
    const uint32_t lvl = rd16z(g + 0x01934B70u);
    if (lvl != so_uv_last_lvl || (so_uv_last_fc > 30u && fc < 15u)) { so_uv_inited_mask = 0u; so_uv_last_lvl = lvl; }
    so_uv_last_fc = fc;
    const int ow_ok = (sa2v_ow_sub_pre && sa2v_ow_ensure_cam && sa2v_ow_flush_now && sa2v_ow_ensure_cam(g));

    /* Part A: Fog OFF + Sky / BG1 / BG2 (baked static via ow_sub, flushed in-order while fog is off) */
    so_fog_set(s, g, esp0, 0u);
    int sky_hit = 0;
    {
        static const struct { uint32_t id, tex, mdl, mask; } sk[3] = {
            { 0x6569D0u, 0x00D013ECu, 0x00D01BBCu, 0x00u },
            { 0x6569D1u, 0x00D01218u, 0x00D0126Cu, 0x3Eu },
            { 0x6569D2u, 0x00D012BCu, 0x00D0139Cu, 0xC0u },
        };
        for (unsigned i = 0; i < 3u; i++) {
            if (sk[i].mask && !(vis & sk[i].mask)) continue;
            const int ow_s = ow_ok ? sa2v_ow_sub_pre(g, sk[i].id, SELF, i) : 0;
            if (ow_s == 1) { sky_hit = 1; continue; }
            wr32(g + ctx + 0x20u, sk[i].tex);
            wr32(s + N_EAX, sk[i].mdl);
            w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x00656A20u); MARK(SELF);
            if (ow_s == 2 && sa2v_ow_sub_post) sa2v_ow_sub_post(g);
        }
        if (sky_hit) sa2v_ow_flush_now(g);
    }

    /* Moon billboard at world (-3500, 4500, -20000) with Rx(0x8000) = diag(1, -1, -1) */
    {
        const uint32_t m0 = rd32(g + 0x01A557FCu);
        const u8 *cam = g + m0;
        const float tx = ldf(cam +  0) * -3500.0f + ldf(cam +  4) * 4500.0f + ldf(cam +  8) * -20000.0f + ldf(cam + 12);
        const float ty = ldf(cam + 16) * -3500.0f + ldf(cam + 20) * 4500.0f + ldf(cam + 24) * -20000.0f + ldf(cam + 28);
        const float tz = ldf(cam + 32) * -3500.0f + ldf(cam + 36) * 4500.0f + ldf(cam + 40) * -20000.0f + ldf(cam + 44);
        const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
        wr32(g + ctx + 0x20u, 0x00D01C0Cu);
        if (can_cull && so_view_culled(g, tx, ty, tz, 4313.35f)) {
            wr32(g + 0x01A55844u, 0u);
        } else {
            const uint32_t m1 = w35_mtx_push(g);
            float B[12] = { 1.0f, 0.0f, 0.0f, tx,  0.0f, -1.0f, 0.0f, ty,  0.0f, 0.0f, -1.0f, tz };
            memcpy(g + m1, B, 48u);
            wr32(s + N_EAX, 0x00D01C74u);
            w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x00656B3Fu); MARK(SELF);
            w35_mtx_pop(g);
        }
    }

    /* Restore fog ON before 0x658BF0 sand sea */
    so_fog_set(s, g, esp0, 1u);

    /* Part B: 0x658BF0 Sand Sea — HW UV scroll (tags 1 & 2) + animated tex0 (Group A) + ow_sub */
    sa2v_fr_anim_uv[1][0] = 0.0f;
    sa2v_fr_anim_uv[1][1] = (float)((fc >> 1) & 0x1FFu) * (1.0f / 255.0f);
    sa2v_fr_anim_uv[2][0] = 0.0f;
    sa2v_fr_anim_uv[2][1] = (float)(fc & 0x1FFu) * (1.0f / 255.0f);
    if (sa2v_ow_anim_dirty) sa2v_ow_anim_dirty();

    /* Group A (7 blocks): texlist 0xD008CC, tid = (fc >> 1) & 0x1F, UV rate = (fc >> 1) & 0x1FF */
    {
        static const struct { uint32_t vmask, mp, uvs; float tx, ty, tz; } ga[7] = {
            { 0x006u, 0x00CEAB80u, 0x00CDCA1Cu,    0.0f, 0.1f,     0.0f },
            { 0x008u, 0x00CEB3B8u, 0x00CDCD84u,  450.0f, 0.1f, -2200.0f },
            { 0x020u, 0x00CEB758u, 0x00CDD0ECu, 2585.0f, 0.1f, -3970.0f },
            { 0x100u, 0x00CEBAD0u, 0x00CDD454u, 2895.0f, 0.1f, -6830.0f },
            { 0x0E0u, 0x00CEC1E0u, 0x00CDD7BCu, 3450.0f, 0.1f, -4250.0f },
            { 0x018u, 0x00CED5F8u, 0x00CDDB24u, 1000.0f, 0.1f, -3500.0f },
            { 0x1C0u, 0x00CEDE78u, 0x00CDDE8Cu,    0.0f, 0.0f,     0.0f },
        };
        const uint32_t tid = (fc >> 1) & 0x1Fu;
        /* Wave 39: bypass OBJWORLD on Sand Ocean kill-sand sea (1-3 planes visible, HW UV scroll works directly on sub_42e6c0). */
        wr32(g + ctx + 0x20u, 0x00D008CCu);
        sa2v_fr_anim_cur = 1u;
        for (unsigned i = 0; i < 7u; i++) {
            if (!(vis & ga[i].vmask)) continue;
            const uint32_t mdl = rd32(g + ga[i].mp);
            so_uv_reset_once(s, g, esp0, i, ga[i].uvs, mdl);
            const uint32_t pl = rd32(g + mdl + 4u);
            wr16(g + pl + 0x0Eu, (rd16z(g + pl + 0x0Eu) & 0xC000u) | tid);
            const uint32_t m = w35_mtx_push(g);
            if (ga[i].tx != 0.0f || ga[i].ty != 0.0f || ga[i].tz != 0.0f) w20_trans_inline(g, m, ga[i].tx, ga[i].ty, ga[i].tz);
            wr32(g + ctx + 0x20u, 0x00D008CCu);
            wr32(s + N_EAX, mdl);
            w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x00658C9Fu); MARK(SELF);
            w35_mtx_pop(g);
        }
        sa2v_fr_anim_cur = 0u;
    }

    /* Group B (6 alpha-overlay blocks): fixed texlists, UV rate = fc & 0x1FF */
    {
        static const struct { uint32_t vmask, tex, mp, uvs; float ty; } gb[6] = {
            { 0x006u, 0x00CE9BA8u, 0x00CEEF20u, 0x00CDE04Cu, 0.1f },
            { 0x0E0u, 0x00CE9BB0u, 0x00CEFAF8u, 0x00CDE20Cu, 0.0f },
            { 0x018u, 0x00CE9BB8u, 0x00CF0F10u, 0x00CDDB24u, 0.0f },
            { 0x006u, 0x00CE9BC0u, 0x00CF2540u, 0x00CDE3CCu, 0.0f },
            { 0x018u, 0x00CE9BC8u, 0x00CF3C98u, 0x00CDE58Cu, 0.0f },
            { 0x0E0u, 0x00CE9BD0u, 0x00CF48F8u, 0x00CE07B4u, 0.0f },
        };
        sa2v_fr_anim_cur = 2u;
        for (unsigned i = 0; i < 6u; i++) {
            if (!(vis & gb[i].vmask)) continue;
            const uint32_t mdl = rd32(g + gb[i].mp);
            so_uv_reset_once(s, g, esp0, 7u + i, gb[i].uvs, mdl);
            wr32(g + ctx + 0x20u, gb[i].tex);
            const uint32_t m = w35_mtx_push(g);
            if (gb[i].ty != 0.0f) w20_trans_inline(g, m, 0.0f, gb[i].ty, 0.0f);
            wr32(s + N_EAX, mdl);
            w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x0065917Au); MARK(SELF);
            w35_mtx_pop(g);
        }
        sa2v_fr_anim_cur = 0u;
    }

    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- 2. Sand Ocean Animated Statue (0x65CC00): bake static base via ow_sub, inline matrix + per-part Y-only cull ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_65cc00(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x0065CC00u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const uint32_t idx  = (rd32(g + task + 0x4Cu) + rd32(g + 0x0174B03Cu)) % 90u;
    const uint32_t m1   = rd32(g + 0x00CDE5B0u + 4u * idx);
    const uint32_t m2   = 0x00CD4E8Cu;
    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const float sc = ldf(g + d1 + 0x20u) + 1.0f;
    const uint32_t ry = rd32(g + d1 + 0x0Cu);
    const uint32_t mtx0 = rd32(g + 0x01A557FCu);
    const uint32_t ctx  = rd32(g + 0x02670544u);

    int draw1 = 1, draw2 = 1;
    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    if (can_cull && sc > 0.0f) {
        const float P2[3] = { px, py + ldf(g + m2 + 0x0Cu) * sc, pz };
        if (sa2v_shpre_sphere_culled(g, P2, 0.0f, ldf(g + m2 + 0x14u) * sc, g + mtx0)) draw2 = 0;
        const float c1x = ldf(g + m1 + 8u), c1y = ldf(g + m1 + 0x0Cu), c1z = ldf(g + m1 + 0x10u);
        const float P1[3] = { px, py + c1y * sc, pz };
        if (sa2v_shpre_sphere_culled(g, P1, __builtin_sqrtf(c1x * c1x + c1z * c1z) * sc, ldf(g + m1 + 0x14u) * sc, g + mtx0)) draw1 = 0;
        if (!draw1 && !draw2) {
            wr32(g + ctx + 0x20u, 0x00CD4C08u);
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);

    int ow_base = 0;
    if (draw2 && sa2v_ow_sub_pre && sa2v_ow_ensure_cam && sa2v_ow_ensure_cam(g)) {
        const uint32_t sig = rd32(g + d1 + 0x14u) ^ rd32(g + d1 + 0x18u) ^ rd32(g + d1 + 0x1Cu) ^ ry ^ rd32(g + d1 + 0x20u);
        ow_base = sa2v_ow_sub_pre(g, task, SELF, sig);
        if (ow_base == 1) draw2 = 0;
    }

    if (draw1 || draw2) {
        const uint32_t m = w35_mtx_push(g);
        float M[12];
        memcpy(M, g + m, 48u);
        w23_mtx_trans(M, px, py, pz);
        if (ry) w23_mtx_roty(g, M, ry);
        w23_mtx_scale(M, sc, sc, sc);
        memcpy(g + m, M, 48u);

        if (draw1) {
            wr32(g + ctx + 0x20u, rd32(g + 0x00CD4C10u + 4u * idx));
            const float old_r1 = ldf(g + m1 + 0x14u);
            stf(g + m1 + 0x14u, old_r1 * sc);
            wr32(s + N_EAX, m1);
            w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x0065CCC7u); MARK(SELF);
            stf(g + m1 + 0x14u, old_r1);
        }
        if (draw2) {
            wr32(g + ctx + 0x20u, 0x00CD4C08u);
            const float old_r2 = ldf(g + m2 + 0x14u);
            stf(g + m2 + 0x14u, old_r2 * sc);
            wr32(s + N_EAX, m2);
            w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x0065CD0Eu); MARK(SELF);
            stf(g + m2 + 0x14u, old_r2);
            if (ow_base == 2 && sa2v_ow_sub_post) sa2v_ow_sub_post(g);
        }
        w35_mtx_pop(g);
    }
    wr32(g + ctx + 0x20u, 0x00CD4C08u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- 3a & 3b. Upgraded Sand Ocean Pillar (0x657F60) & Flame (0x658050) ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_657f60(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x00657F60u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t obj  = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + obj + 0x34u);
    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const float sc = ldf(g + d1 + 0x20u) + 1.0f;
    const uint32_t ctx = rd32(g + 0x02670544u);
    uint32_t mdl, tx;
    if (g[d1] == 1u) {
        const uint32_t idx = rd32(g + obj + 0x4Cu);
        tx  = rd32(g + 0x00CFAC24u + 4u * idx);
        mdl = rd32(g + 0x00CF0F48u + 4u * idx);
    } else {
        tx  = rd32(g + 0x00CFAC20u);
        mdl = rd32(g + 0x00CF0F44u);
    }
    wr32(g + ctx + 0x20u, tx);
    const uint32_t mtx0 = rd32(g + 0x01A557FCu);
    if ((rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g) && sc > 0.0f) {
        const float P[3] = { px, py + ldf(g + mdl + 0x0Cu) * sc, pz };
        if (sa2v_shpre_sphere_culled(g, P, 0.0f, ldf(g + mdl + 0x14u) * sc, g + mtx0)) {
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }
    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t m = w35_mtx_push(g);
    float M[12];
    memcpy(M, g + m, 48u);
    w23_mtx_trans(M, px, py, pz);
    const uint32_t ay = rd32(g + d1 + 0x0Cu);
    if (ay) w23_mtx_roty(g, M, ay);
    w23_mtx_scale(M, sc, sc, sc);
    memcpy(g + m, M, 48u);
    const float old_r = ldf(g + mdl + 0x14u);
    stf(g + mdl + 0x14u, old_r * sc);
    wr32(s + N_EAX, mdl);
    w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x0065802Au); MARK(SELF);
    stf(g + mdl + 0x14u, old_r);
    w35_mtx_pop(g);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_658050(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x00658050u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t obj  = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + obj + 0x34u);
    if (g[d1] != 1u) { wr32(s + N_ESP, esp0 + 4u); return memory; }

    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const float sc = ldf(g + d1 + 0x20u) + 1.0f;
    const float wy = py + sc * 300.0f;
    const u8 *cam  = g + rd32(g + 0x01A557FCu);
    const float tx = ldf(cam +  0) * px + ldf(cam +  4) * wy + ldf(cam +  8) * pz + ldf(cam + 12);
    const float ty = ldf(cam + 16) * px + ldf(cam + 20) * wy + ldf(cam + 24) * pz + ldf(cam + 28);
    const float tz = ldf(cam + 32) * px + ldf(cam + 36) * wy + ldf(cam + 40) * pz + ldf(cam + 44);
    const uint32_t idx = rd32(g + obj + 0x4Cu);
    const uint32_t ctx = rd32(g + 0x02670544u);
    const uint32_t mdl = rd32(g + 0x00CFC20Cu + 4u * idx);

    if ((rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g) && sc > 0.0f) {
        const float vx = tx + sc * ldf(g + mdl +  8u);
        const float vy = ty + sc * ldf(g + mdl + 12u);
        const float vz = tz + sc * ldf(g + mdl + 16u);
        if (so_view_culled(g, vx, vy, vz, ldf(g + mdl + 0x14u) * sc)) {
            wr32(g + ctx + 0x20u, rd32(g + 0x00CFACA0u + 4u * idx));
            wr32(g + 0x01DEB6A4u, rd32(g + 0x025F02D8u));
            wr32(g + 0x01DEB6A8u, rd32(g + 0x025F0268u));
            wr32(g + 0x01DEB6A0u, rd32(g + 0x025F02D4u));
            wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
            wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
            wr32(g + 0x025F0264u, 0x2500u);
            wr32(g + 0x01A55844u, 0u);
            if (g[0x025EFFCCu] != 1u) so_fog_set(s, g, esp0, 1u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t m = w35_mtx_push(g);
    float B[12] = { sc, 0.0f, 0.0f, tx,  0.0f, sc, 0.0f, ty,  0.0f, 0.0f, sc, tz };
    memcpy(g + m, B, 48u);

    so_fog_set(s, g, esp0, 0u);
    const uint32_t sv_2d8 = rd32(g + 0x025F02D8u), sv_268 = rd32(g + 0x025F0268u), sv_2d4 = rd32(g + 0x025F02D4u);
    wr32(g + 0x01DEB6A4u, sv_2d8); wr32(g + 0x01DEB6A8u, sv_268); wr32(g + 0x01DEB6A0u, sv_2d4);
    wr32(g + 0x025F02D8u, (sv_2d8 & 0xFFFFFDDFu) | 0x8810u);
    wr32(g + ctx + 0x20u, rd32(g + 0x00CFACA0u + 4u * idx));
    wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
    wr32(g + 0x025F0264u, 0x900u); wr32(g + 0x025F0268u, 0xFFu); wr32(g + 0x025F02D4u, 0xB00u);

    const float old_r = ldf(g + mdl + 0x14u);
    stf(g + mdl + 0x14u, old_r * sc);
    wr32(s + N_EAX, mdl);
    w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x00658204u); MARK(SELF);
    stf(g + mdl + 0x14u, old_r);

    wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    wr32(g + 0x025F0264u, 0x2500u);
    wr32(g + 0x025F0268u, sv_268); wr32(g + 0x025F02D4u, sv_2d4); wr32(g + 0x025F02D8u, sv_2d8);
    so_fog_set(s, g, esp0, 1u);
    w35_mtx_pop(g);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- 4. Shared Ground Item Box Sort (0x6C83B0) & Opaque Disp (0x6C8280) — ALL STAGES ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_6c83b0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x006C83B0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const float sc = ldf(g + d1 + 0x28u);
    const uint32_t rx = rd32(g + d1 + 0x08u), ry = rd32(g + d1 + 0x0Cu), rz = rd32(g + d1 + 0x10u);
    const int32_t icon = (int32_t)rd32(g + 0x00B4D120u + rd32(g + task + 0x3Cu) * 8u);
    const uint32_t mtx0 = rd32(g + 0x01A557FCu);

    if ((rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g)) {
        const float asc = __builtin_fabsf(sc);
        const int tilt = (rx != 0u || rz != 0u);
        const float P[3] = { px, tilt ? py : py + 7.90f * sc, pz };
        const float R = (tilt ? 18.0f : 9.0f) * asc;
        if (sa2v_shpre_sphere_culled(g, P, 0.0f, R, g + mtx0)) {
            const uint32_t ctx = rd32(g + 0x02670544u);
            if (icon != 7 && icon < 11) wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
            wr32(g + ctx + 0x20u, 0x00B493F8u);
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t m = w35_mtx_push(g);
    float M[12];
    memcpy(M, g + m, 48u);
    w23_mtx_trans(M, px, py, pz);
    if (ry) w23_mtx_roty(g, M, ry);
    if (rz) w23_mtx_rotz(g, M, rz);
    w23_mtx_scale(M, sc, sc, sc);
    memcpy(g + m, M, 48u);

    const int fog_tgl = (rd32(g + 0x01AEFE64u) != 0u);
    if (fog_tgl) so_fog_set(s, g, esp0, 0u);

    if (icon != 7) {
        const uint32_t ang = (uint32_t)(int32_t)((double)ldf(g + d1 + 0x24u) * 182.04444885253906);
        w35_draw_item_icon_6df030(s, g, esp0, M, icon, 0.0f, 7.5f, 0.0f, ang, 6.0f, SELF);
    }

    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B493F8u);
    wr32(s + N_EAX, 0x00B497C4u);
    w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x006C84ECu); MARK(SELF);

    if (fog_tgl) so_fog_set(s, g, esp0, 1u);
    w35_mtx_pop(g);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

__attribute__((used, retain, hot))
void *__wrap_sub_6c8280(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x006C8280u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const float sc = ldf(g + d1 + 0x28u);
    const uint32_t rx = rd32(g + d1 + 0x08u), ry = rd32(g + d1 + 0x0Cu), rz = rd32(g + d1 + 0x10u);
    wr32(g + rd32(g + 0x02670544u) + 0x20u, 0x00B493F8u);

    const uint32_t mtx0 = rd32(g + 0x01A557FCu);
    if ((rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g)) {
        const float asc = __builtin_fabsf(sc);
        const int tilt = (rx != 0u || rz != 0u);
        const float P[3] = { px, tilt ? py : py + 7.5f * sc, pz };
        if (sa2v_shpre_sphere_culled(g, P, 0.0f, (tilt ? 24.0f : 16.0f) * asc, g + mtx0)) {
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t m = w35_mtx_push(g);
    float M[12];
    memcpy(M, g + m, 48u);
    w23_mtx_trans(M, px, py, pz);
    if (ry) w23_mtx_roty(g, M, ry);
    if (rz) w23_mtx_rotz(g, M, rz);
    w23_mtx_scale(M, sc, sc, sc);
    memcpy(g + m, M, 48u);

    const int fog_tgl = (rd32(g + 0x01AEFE64u) != 0u);
    if (fog_tgl) so_fog_set(s, g, esp0, 0u);
    wr32(s + N_EBX, 0x00B4A5ECu); w15_call0(s, g, sub_42b5a0, 0x0042B5A0u, 0x006C836Du); MARK(SELF);
    wr32(s + N_EBX, 0x00B4A2B4u); w15_call0(s, g, sub_42b5a0, 0x0042B5A0u, 0x006C8377u); MARK(SELF);
    if (fog_tgl) so_fog_set(s, g, esp0, 1u);
    w35_mtx_pop(g);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- 5a. Sand Ocean Pillar MainSub (0x657ED0, 66.7/f): inline ClipObject + native rand() ---- */
static inline int so_within_f(const u8 *g, uint32_t p, float x, float y, float z, float range) {
    const float dx = x - ldf(g + p + 0x14u);
    const float dx2 = dx * dx;
    if (range < dx2) return 0;
    const float dy = y - ldf(g + p + 0x18u);
    const float sum = dx2 + dy * dy;
    if (sum > range) return 0;
    const float dz = z - ldf(g + p + 0x1Cu);
    return !((sum + dz * dz) > range);
}

__attribute__((used, retain, hot))
void *__wrap_sub_657ed0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x00657ED0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t ocp  = rd32(g + task + 0x30u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const float range   = ocp ? ldf(g + ocp + 0x0Cu) : ldf(g + 0x00905BA0u);

    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    if (__builtin_expect((cw & 0xF00u) == 0u, 1)) {
        if ((!ocp || !(g[ocp + 2u] & 8u)) && range != 0.0f) {
            const float x = ldf(g + d1 + 0x14u), y = ldf(g + d1 + 0x18u), z = ldf(g + d1 + 0x1Cu);
            int in = 0;
            if (g[0x0174AFC0u] == 0u) {
                const uint32_t cam = rd32(g + 0x01A5A784u);
                if (cam && so_within_f(g, cam, x, y, z, range)) in = 1;
            }
            if (!in) {
                const uint32_t p0 = rd32(g + 0x01DEA6C0u);
                if (p0 && so_within_f(g, p0, x, y, z, range)) in = 1;
            }
            if (!in) {
                const uint32_t p1 = rd32(g + 0x01DEA6C4u);
                if (p1 && so_within_f(g, p1, x, y, z, range)) in = 1;
            }
            if (!in) {
                wr32(g + task + 0x10u, 0x0046F720u);
                wr32(s + N_ESP, esp0 + 4u);
                return memory;
            }
        }
    } else {
        const uint32_t sp = esp0 - 8u;
        stf(g + sp + 4u, range); wr32(g + sp, 0x00657EF2u);
        wr32(s + N_EDX, task); wr32(s + N_ESP, sp);
        sub_488c80(s, 0x00488C80u, g); MARK(SELF);
        wr32(s + N_ESP, esp0);
        if (rd32(s + N_EAX) != 0u) { wr32(s + N_ESP, esp0 + 4u); return memory; }
    }

    if (g[d1] == 1u && (rd32(g + 0x0174B03Cu) & 1u) == 0u) {
        const uint32_t c = rd32(g + task + 0x4Cu) + 1u;
        if (c == 10u) { g[d1] = 0u; wr32(g + task + 0x4Cu, 0u); }
        else          { wr32(g + task + 0x4Cu, c); }
    }
    if (g[d1] == 0u) {
        wr32(s + N_ESP, esp0);
        w15_call0(s, g, sub_7a89d8, 0x007A89D8u, 0x00657F2Au); MARK(SELF);
        const uint32_t r = rd32(s + N_EAX);
        if (r < 110u) {
            g[d1] = 1u;
            wr32(g + task + 0x4Cu, 0u);
        }
    }
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- 5b. Sand Ocean Billboard Torch Flame (0x65C2A0) ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_65c2a0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x0065C2A0u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const uint32_t pl   = rd32(g + 0x00CE1630u);
    wr16(g + pl + 0x0Eu, (rd16z(g + pl + 0x0Eu) & 0xC000u) | (uint16_t)rd32(g + task + 0x4Cu));

    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const float sc = ldf(g + d1 + 0x20u) + 1.0f;
    const float sc2 = sc * 0.5f;
    const float wy = py + 35.0f * sc;
    const u8 *cam  = g + rd32(g + 0x01A557FCu);
    const float tx = ldf(cam +  0) * px + ldf(cam +  4) * wy + ldf(cam +  8) * pz + ldf(cam + 12);
    const float ty = ldf(cam + 16) * px + ldf(cam + 20) * wy + ldf(cam + 24) * pz + ldf(cam + 28);
    const float tz = ldf(cam + 32) * px + ldf(cam + 36) * wy + ldf(cam + 40) * pz + ldf(cam + 44);
    const uint32_t ctx = rd32(g + 0x02670544u);

    if ((rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g) && sc2 > 0.0f) {
        if (so_view_culled(g, tx, ty + 6.0f * sc2, tz, 21.63f * sc2)) {
            wr32(g + ctx + 0x20u, 0x00D009C8u);
            wr32(g + 0x01DEB6A4u, rd32(g + 0x025F02D8u));
            wr32(g + 0x01DEB6A8u, rd32(g + 0x025F0268u));
            wr32(g + 0x01DEB6A0u, rd32(g + 0x025F02D4u));
            wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
            wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
            wr32(g + 0x025F0264u, 0x2500u);
            wr32(g + 0x01A55844u, 0u);
            if (g[0x025EFFCCu] != 1u) so_fog_set(s, g, esp0, 1u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t m = w35_mtx_push(g);
    float B[12] = { sc2, 0.0f, 0.0f, tx,  0.0f, sc2, 0.0f, ty,  0.0f, 0.0f, sc2, tz };
    memcpy(g + m, B, 48u);

    so_fog_set(s, g, esp0, 0u);
    const uint32_t sv_2d8 = rd32(g + 0x025F02D8u), sv_268 = rd32(g + 0x025F0268u), sv_2d4 = rd32(g + 0x025F02D4u);
    wr32(g + 0x01DEB6A4u, sv_2d8); wr32(g + 0x01DEB6A8u, sv_268); wr32(g + 0x01DEB6A0u, sv_2d4);
    wr32(g + 0x025F02D8u, (sv_2d8 & 0xFFFFFDDFu) | 0x8810u);
    wr32(g + ctx + 0x20u, 0x00D009C8u);
    wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
    wr32(g + 0x025F0264u, 0x900u); wr32(g + 0x025F0268u, 0xFFu); wr32(g + 0x025F02D4u, 0xB00u);

    const float old_r = ldf(g + 0x00CE162Cu + 0x14u);
    stf(g + 0x00CE162Cu + 0x14u, old_r * sc2);
    wr32(s + N_EAX, 0x00CE162Cu);
    w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x0065C4CCu); MARK(SELF);
    stf(g + 0x00CE162Cu + 0x14u, old_r);

    wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    wr32(g + 0x025F0264u, 0x2500u);
    wr32(g + 0x025F0268u, sv_268); wr32(g + 0x025F02D4u, sv_2d4); wr32(g + 0x025F02D8u, sv_2d8);
    so_fog_set(s, g, esp0, 1u);
    w35_mtx_pop(g);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- 5c. Sand Ocean 2D Lamp Flare (0x65B230, 5.53/f): Z-slab early-out + inline projection ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_65b230(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x0065B230u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const uint32_t ctx  = rd32(g + 0x02670544u);
    wr32(g + ctx + 0x20u, 0x00B19A04u);

    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const u8 *cam = g + rd32(g + 0x01A557FCu);
    const float vz0 = ldf(cam + 32) * px + ldf(cam + 36) * py + ldf(cam + 40) * pz + ldf(cam + 44);
    if (vz0 > 12.0f || vz0 < -612.0f) {
        const uint32_t rs = rd32(g + 0x01A557BCu);
        if (g[0x025EFFCCu] != 1u || (rs >= 0x10000u && rd32(g + rs + 0x1Cu) != rd32(g + 0x0193411Cu)))
            so_fog_set(s, g, esp0, 1u);
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }

    float M[12];
    memcpy(M, cam, 48u);
    w23_mtx_trans(M, px, py, pz);
    const uint32_t rz = rd32(g + d1 + 0x10u), ry = rd32(g + d1 + 0x0Cu), rx = rd32(g + d1 + 8u) & 0xFF00u;
    if (rz) w23_mtx_rotz(g, M, rz);
    if (ry) w23_mtx_roty(g, M, ry);
    if (rx) w23_mtx_rotx(g, M, rx);

    const float lx = ldf(g + 0x00CD6D0Cu), ly = ldf(g + 0x00CD6D10u), lz = ldf(g + 0x00CD6D14u);
    const float vz = M[8] * lx + M[9] * ly + M[10] * lz + M[11];
    if (!(vz < 0.0f) || (-vz > 600.0f)) {
        const uint32_t rs = rd32(g + 0x01A557BCu);
        if (g[0x025EFFCCu] != 1u || (rs >= 0x10000u && rd32(g + rs + 0x1Cu) != rd32(g + 0x0193411Cu)))
            so_fog_set(s, g, esp0, 1u);
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }

    const float vx = M[0] * lx + M[1] * ly + M[2] * lz + M[3];
    const float vy = M[4] * lx + M[5] * ly + M[6] * lz + M[7];
    const float inv_z = 1.0f / (-vz);
    if (1.0f / inv_z > 600.0f) {
        so_fog_set(s, g, esp0, 1u);
        wr32(s + N_ESP, esp0 + 4u);
        return memory;
    }

    const float k  = ldf(g + 0x02670318u);
    const float sx = (vx * inv_z) * (ldf(g + 0x0267031Cu) * k) + ldf(g + 0x02670308u);
    const float sy = (vy * inv_z) * (ldf(g + 0x02670320u) * k) + ldf(g + 0x0267030Cu);
    const float t  = so_pulse_6bb5d0(g, 0x16u, 5u, 8u);
    const uint32_t col = w23_lerp_argb(0xFFFF0000u, 0xFFFFFFFFu, t);

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t sp = (esp0 - 0x40u) & ~7u;
    const uint32_t q  = sp + 0x10u;
    stf(g + q +  0u, sx - 15.0f); stf(g + q +  4u, sy - 15.0f);
    stf(g + q +  8u, sx + 15.0f); stf(g + q + 12u, sy + 15.0f);
    stf(g + q + 16u, 0.0f);       stf(g + q + 20u, 0.0f);
    stf(g + q + 24u, 1.0f);       stf(g + q + 28u, 1.0f);

    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x84000000u);
    wr32(g + ctx + 0x20u, 0x00B19A18u);

    wr32(g + sp + 4u, 1u); wr32(g + sp, 0x0065B3B7u); wr32(s + N_ESP, sp);
    sub_781cb0(s, 0x00781CB0u, g); MARK(SELF);

    wr32(g + 0x01A54FF0u, (col << 8) | (col >> 24));
    wr32(g + sp + 4u, 0u); wr32(g + sp, 0x0065B3D0u);
    wr32(s + N_EAX, 0u); wr32(s + N_EBX, 0u); wr32(s + N_ECX, 0u); wr32(s + N_ESP, sp);
    sub_42d6d0(s, 0x0042D6D0u, g); MARK(SELF);

    stf(g + sp + 4u, inv_z); wr32(g + sp, 0x0065B3E0u);
    wr32(s + N_ESI, q); wr32(s + N_ESP, sp);
    sub_782000(s, 0x00782000u, g); MARK(SELF);

    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    so_fog_set(s, g, esp0, 1u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- 5d. Sand Ocean Blinking Lamp (0x65AF90): bake static body via ow_sub, inline matrix + NEON 6bb280 ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_65af90(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x0065AF90u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const uint32_t ctx  = rd32(g + 0x02670544u);
    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const uint32_t rz = rd32(g + d1 + 0x10u), ry = rd32(g + d1 + 0x0Cu), rx = rd32(g + d1 + 8u) & 0xFF00u;
    const uint8_t flash = g[d1 + 3u];
    const uint32_t mtx0 = rd32(g + 0x01A557FCu);

    if ((rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g)) {
        const float P[3] = { px, py, pz };
        if (sa2v_shpre_sphere_culled(g, P, 0.0f, 13.2f, g + mtx0)) {
            wr32(g + ctx + 0x20u, 0x00B19A2Cu);
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    const uint32_t m = w35_mtx_push(g);
    float M[12];
    memcpy(M, g + m, 48u);
    w23_mtx_trans(M, px, py, pz);
    if (rz) w23_mtx_rotz(g, M, rz);
    if (ry) w23_mtx_roty(g, M, ry);
    if (rx) w23_mtx_rotx(g, M, rx);
    memcpy(g + m, M, 48u);

    /* Part 1: lamp body [0xB1A3F0] */
    wr32(g + ctx + 0x20u, 0x00B19A04u);
    if (flash != 0u) {
        const uint32_t sv_2d8 = rd32(g + 0x025F02D8u), sv_268 = rd32(g + 0x025F0268u), sv_2d4 = rd32(g + 0x025F02D4u);
        wr32(g + 0x01DEB6A4u, sv_2d8); wr32(g + 0x01DEB6A8u, sv_268); wr32(g + 0x01DEB6A0u, sv_2d4);
        wr32(g + 0x025F02D8u, (sv_2d8 & 0xFFFFFDDFu) | 0x810u);
        wr32(g + 0x025F0268u, 0xFFu); wr32(g + 0x025F02D4u, 0x900u);
        const float a = (float)(1.0 - (double)flash / 20.0);
        stf(g + 0x025EFFD0u, a + 0.5f); stf(g + 0x025EFFD4u, 1.0f);
        stf(g + 0x025EFFD8u, a);        stf(g + 0x025EFFDCu, a);
        wr32(s + N_EAX, rd32(g + 0x00B1A3F0u));
        w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x0065B0CEu); MARK(SELF);
        stf(g + 0x025EFFD0u, 0.0f); stf(g + 0x025EFFD4u, 0.0f);
        stf(g + 0x025EFFD8u, 0.0f); stf(g + 0x025EFFDCu, 0.0f);
        wr32(g + 0x025F0268u, sv_268); wr32(g + 0x025F02D4u, sv_2d4); wr32(g + 0x025F02D8u, sv_2d8);
    } else if (rd32(g + 0x01AEE2A0u) == 0u) {
        int ow_s = 0;
        if (sa2v_ow_sub_pre && sa2v_ow_ensure_cam && sa2v_ow_ensure_cam(g)) {
            const uint32_t sig = rd32(g + d1 + 0x14u) ^ rd32(g + d1 + 0x18u) ^ rd32(g + d1 + 0x1Cu) ^ ry ^ rz ^ rx;
            ow_s = sa2v_ow_sub_pre(g, task, SELF, sig);
        }
        if (ow_s != 1) {
            wr32(s + N_EAX, rd32(g + 0x00B1A3F0u));
            w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x0065B123u); MARK(SELF);
            if (ow_s == 2 && sa2v_ow_sub_post) sa2v_ow_sub_post(g);
        }
    }

    /* Part 2: blinking bulb 0xB1AC94 */
    so_fog_set(s, g, esp0, 0u);
    wr32(g + ctx + 0x20u, 0x00B19A2Cu);
    const float t = so_pulse_6bb5d0(g, 0x12u, 5u, 6u);
    const uint32_t col = w23_lerp_argb(0xFF202020u, 0xFFFFFFFFu, t);
    const uint32_t vl = rd32(g + 0x00B1AC94u);
    if (col != 0xFFFFFFFFu && (rd32(g + vl) & 0xFFFFu) == 0x23u) {
        wr32(s + N_EAX, col); wr32(s + N_EDX, vl);
        w15_call0(s, g, sub_6bb280, 0x006BB280u, 0x0065B1AAu); MARK(SELF);
        wr32(g + 0x00B1AC94u, 0x01DEFE20u);
        const uint32_t sp = esp0 - 8u;
        wr32(g + sp + 4u, 0x00B1AC94u); wr32(g + sp, 0x0065B1BEu); wr32(s + N_ESP, sp);
        sub_42e660(s, 0x0042E660u, g); MARK(SELF);
        wr32(s + N_ESP, esp0);
        wr32(g + 0x00B1AC94u, vl);
    } else {
        wr32(s + N_EAX, 0x00B1AC94u);
        w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x0065B1D3u); MARK(SELF);
    }

    w35_mtx_pop(g);
    so_fog_set(s, g, esp0, 1u);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}

/* ---- 5e. Sand Ocean Rotating Obelisk (0x65B770): tight Y-only sphere cull + inline matrix ---- */
__attribute__((used, retain, hot))
void *__wrap_sub_65b770(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t SELF = 0x0065B770u; MARK(SELF);
    const uint32_t esp0 = rd32(s + N_ESP);
    const uint32_t task = rd32(g + esp0 + 4u);
    const uint32_t d1   = rd32(g + task + 0x34u);
    const uint32_t ctx  = rd32(g + 0x02670544u);
    const uint32_t pl   = rd32(g + 0x00CE5070u);
    wr16(g + pl + 0x0Eu, (rd16z(g + pl + 0x0Eu) & 0xC000u) | (rd32(g + 0x0174B03Cu) & 0xFu));

    const float px = ldf(g + d1 + 0x14u), py = ldf(g + d1 + 0x18u), pz = ldf(g + d1 + 0x1Cu);
    const float sc = ldf(g + d1 + 0x20u) + 1.0f;
    const uint32_t rot_y = rd32(g + task + 0x4Cu);
    const uint32_t mtx0  = rd32(g + 0x01A557FCu);

    const int can_cull = (rd32(g + 0x025F02D8u) & 0x100u) && ldf(g + 0x008AF004u) == 0.0f && sa2v_shpre_cu_key0(g);
    if (can_cull && sc > 0.0f) {
        const float P[3] = { px, py + 70.0f * sc, pz };
        if (sa2v_shpre_sphere_culled(g, P, 0.0f, 177.15f * sc, g + mtx0)) {
            const uint32_t f = rd32(g + 0x025F02D8u);
            wr32(g + 0x01DEB6A4u, f | 0x2400u);
            wr32(g + 0x025F02D8u, f & 0xFFFFDBFFu);
            wr32(g + ctx + 0x20u, 0x00D009C8u);
            wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
            wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
            wr32(g + 0x025F0264u, 0x2500u);
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_ESP, esp0 + 4u);
            return memory;
        }
    }

    const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
    wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) | 0x2400u);
    const uint32_t m1 = w35_mtx_push(g);
    float M[12];
    memcpy(M, g + m1, 48u);
    w23_mtx_trans(M, px, py, pz);
    const float tx = M[3], ty = M[7], tz = M[11];
    if (rot_y) w23_mtx_roty(g, M, rot_y);
    w23_mtx_scale(M, sc, sc, sc);
    memcpy(g + m1, M, 48u);

    /* Part 1: GC obelisk 0xCD5FB4 with shadow-light setup */
    wr32(g + ctx + 0x20u, 0x00CE171Cu);
    const uint32_t sp = (esp0 - 0x30u) & ~7u;
    const uint32_t rot_va = sp + 0x10u;
    wr32(g + rot_va + 0u, 0u); wr32(g + rot_va + 4u, rot_y); wr32(g + rot_va + 8u, 0u);
    stf(g + sp + 8u, 150.0f); wr32(g + sp + 4u, d1 + 0x14u); wr32(g + sp, 0x0065B82Cu);
    wr32(s + N_ESP, sp);
    sub_495eb0(s, 0x00495EB0u, g); MARK(SELF);
    wr32(g + sp + 8u, rot_va); wr32(g + sp + 4u, d1 + 0x14u); wr32(g + sp, 0x0065B837u);
    wr32(s + N_ESP, sp);
    sub_496160(s, 0x00496160u, g); MARK(SELF);
    wr32(s + N_ESP, esp0);

    const float old_gr = ldf(g + 0x00CD5FB4u + 0x20u);
    stf(g + 0x00CD5FB4u + 0x20u, old_gr * sc);
    wr32(s + N_EBX, 0x00CD5FB4u);
    w15_call0(s, g, sub_42b5a0, 0x0042B5A0u, 0x0065B85Bu); MARK(SELF);
    stf(g + 0x00CD5FB4u + 0x20u, old_gr);
    w15_call0(s, g, sub_496310, 0x00496310u, 0x0065B863u); MARK(SELF);

    /* Part 2: Billboard glow 0xCE506C */
    const uint32_t sv_2d8 = rd32(g + 0x025F02D8u);
    wr32(g + 0x01DEB6A4u, sv_2d8);
    wr32(g + ctx + 0x20u, 0x00D009C8u);
    if (!(can_cull && sc > 0.0f && so_view_culled(g, tx, ty + 34.52f * sc, tz + 5.14f * sc, 33.09f * sc))) {
        const uint32_t m2 = w35_mtx_push(g);
        float B[12] = { sc, 0.0f, 0.0f, tx,  0.0f, sc, 0.0f, ty,  0.0f, 0.0f, sc, tz };
        memcpy(g + m2, B, 48u);
        wr32(g + 0x025F02D8u, sv_2d8 | 0x8000u);
        wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
        wr32(g + 0x025F0264u, 0x900u);
        const float old_cr = ldf(g + 0x00CE506Cu + 0x14u);
        stf(g + 0x00CE506Cu + 0x14u, old_cr * sc);
        wr32(s + N_EAX, 0x00CE506Cu);
        w15_call0(s, g, sub_42e6c0, 0x0042E6C0u, 0x0065B930u); MARK(SELF);
        stf(g + 0x00CE506Cu + 0x14u, old_cr);
        w35_mtx_pop(g);
    } else {
        wr32(g + 0x01A55844u, 0u);
    }
    wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
    wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    wr32(g + 0x025F0264u, 0x2500u);
    w35_mtx_pop(g);
    wr32(g + 0x025F02D8u, sv_2d8 & 0xFFFFDBFFu);
    wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
    wr32(s + N_ESP, esp0 + 4u);
    return memory;
}
