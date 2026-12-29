/* Native replacements, batch 5 (Vita profile evidence/sa2v-vita-04/prof6, City Escape, 1 ms samples: the hottest
 * main-thread guest functions that were still translated in gameplay; PERFORMANCE.md "logic5"):
 *   0x47E6C0 0.5 % (collision record reset: per-item flag clear loop and 0x90-byte slot reset),
 *   0x47E960 0.4 % (collision pair queue push, x87 compare; called from the native 0x47EA90),
 *   0x48AF70 0.3 % (cross product of two difference vectors, pure x87),
 *   0x839FC0 0.3 % (eight-lane multiply-add filter update, pure x87),
 *   0x488C80 0.3 % (object range-out check against the camera / both players via the native sphere test 0x488340;
 *            1,104 call sites).
 * Each function defines sub_X, so the link uses it instead of the translated one. Checked bit-identical to the
 * translated code at PC24 (CW 0x007F) and PC53 (CW 0x027F) by tools/x87sem/difftest/logic5_native_diff.sh.
 * The bodies after the "generated" marker come from tools/x87sem/difftest/logic5_native_gen.sh (x86c, as in
 * sa2v_native_logic4.c: every memory access is the guest's, in the guest's order, at a 32-bit wrapped guest address).
 * Everything above the marker is sa2v_native_logic4.c's x86c support code, unchanged.
 *
 * Not reproduced (dead after the return, as in the other natives): FOP/FIP, the tag word and the status flags. */
#include <stdint.h>
#include "sa2v_wq.h"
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

/* direct callees (natives elsewhere: 0x488340 sa2v_native_ninja2.c) */
gfn sub_488340;

uint32_t sa2v_native_logic5_calls[8];   /* per-function call counters (debugging) */

/* ==== generated by tools/x87sem/difftest/logic5_native_gen.sh (do not edit below; regenerate) ==== */
#include "sa2v_r24x.h"   /* r24x: fast exact PC24 rounding of the bodies below (tools/r24x/patch.py) */
static inline __attribute__((always_inline)) void body_47e6c0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_47e6c0: COVX(0x47e6c0);
        /* 47e6c0 mov ecx, dword ptr [eax + 0x34] */
        ecx = rd32((gp(g, eax) + 0x34));
        /* 47e6c3 mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 47e6c6 movzx edx, word ptr [eax + 0x6] */
        edx = rd16z((gp(g, eax) + 0x6));
        /* 47e6ca push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 47e6cb xor ebx, ebx */
        ebx = 0u;
        /* 47e6cd mov word ptr [eax + 0x2], bx */
        wr16((gp(g, eax) + 0x2), (ebx & 0xFFFFu));
        /* 47e6d1 mov ebx, 0xffc0 */
        ebx = 0xffc0u;
        /* 47e6d6 and word ptr [eax + 0x4], bx */
        const uint32_t t1 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) & (ebx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t1);
        /* 47e6da push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 47e6db or ebx, -0x1 */
        const uint32_t t3 = (uint32_t)(ebx | 0xffffffffu);
        ebx = t3;
        /* 47e6de mov ebp, ebx */
        ebp = ebx;
        /* 47e6e0 push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 47e6e1 mov word ptr [eax + 0xa0], bp */
        wr16((gp(g, eax) + 0xa0), (ebp & 0xFFFFu));
        /* 47e6e8 mov word ptr [eax + 0xa2], bp */
        wr16((gp(g, eax) + 0xa2), (ebp & 0xFFFFu));
        /* 47e6ef xor ebp, ebp */
        ebp = 0u;
        /* 47e6f1 push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 47e6f2 mov edi, dword ptr [eax + 0xc] */
        edi = rd32((gp(g, eax) + 0xc));
        /* 47e6f5 lea ecx, [eax + 0x10] */
        ecx = (uint32_t)(eax + 0x10u);
        /* 47e6f8 lea esi, [eax + 0x90] */
        esi = (uint32_t)(eax + 0x90u);
        /* 47e6fe mov dword ptr [eax + 0xa4], ebp */
        wr32((gp(g, eax) + 0xa4), ebp);
        /* 47e704 cmp dx, bp */
        const uint32_t t6 = (edx & 0xFFFFu);
        const uint32_t t7 = (ebp & 0xFFFFu);
        /* 47e707 je 0x47e721 */
        if ((uint16_t)t6 == (uint16_t)t7) {
        fl_z = (uint16_t)t6 == (uint16_t)t7; fl_s = ((int16_t)(uint16_t)(t6 - t7) < 0);
        goto L_47e721;
        }
        fl_z = (uint16_t)t6 == (uint16_t)t7; fl_s = ((int16_t)(uint16_t)(t6 - t7) < 0);
        goto L_47e709;
        L_47e721: COVX(0x47e721);
        /* 47e721 cmp ecx, esi */
        const uint32_t t8 = ecx;
        const uint32_t t9 = esi;
        /* 47e723 je 0x47e73d */
        if (t8 == t9) {
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_47e73d;
        }
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_47e725;
        L_47e709: COVX(0x47e709);
        /* 47e709 lea eax, [edi + 0x3] */
        eax = (uint32_t)(edi + 0x3u);
        /* 47e70c lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_47e710;
        L_47e73d: COVX(0x47e73d);
        /* 47e73d pop edi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        edi = t10;
        /* 47e73e pop esi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        esi = t11;
        /* 47e73f pop ebp */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        ebp = t12;
        /* 47e740 pop ebx */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebx = t13;
        /* 47e741 ret  */
        esp += 4;
        goto out;
        L_47e725: COVX(0x47e725);
        /* 47e725 mov edx, 0xfffc */
        edx = 0xfffcu;
        /* 47e72a and word ptr [ecx + 0x2], dx */
        const uint32_t t14 = (uint32_t)(rd16z((gp(g, ecx) + 0x2)) & (edx & 0xFFFFu));
        wr16((gp(g, ecx) + 0x2), t14);
        /* 47e72e mov byte ptr [ecx], bl */
        g[(uint32_t)(ecx)] = (u8)(((ebx >> 0) & 0xFFu));
        /* 47e730 mov byte ptr [ecx + 0x1], bl */
        g[(uint32_t)(ecx + 0x1u)] = (u8)(((ebx >> 0) & 0xFFu));
        /* 47e733 mov dword ptr [ecx + 0x4], ebp */
        wr32((gp(g, ecx) + 0x4), ebp);
        /* 47e736 add ecx, 0x8 */
        const uint32_t t15 = (uint32_t)(ecx + 0x8u);
        ecx = t15;
        /* 47e739 cmp ecx, esi */
        const uint32_t t16 = ecx;
        const uint32_t t17 = esi;
        /* 47e73b jne 0x47e725 */
        if (t16 != t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_47e725;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_47e73d;
        L_47e710: COVX(0x47e710);
        /* 47e710 and byte ptr [eax], -0x11 */
        const uint32_t t18 = (uint32_t)((uint32_t)g[(uint32_t)(eax)] & 0xffffffefu);
        g[(uint32_t)(eax)] = (u8)(t18);
        /* 47e713 add edx, 0xffff */
        const uint32_t t19 = (uint32_t)(edx + 0xffffu);
        edx = t19;
        /* 47e719 add eax, 0x30 */
        const uint32_t t20 = (uint32_t)(eax + 0x30u);
        eax = t20;
        /* 47e71c cmp dx, bp */
        const uint32_t t21 = (edx & 0xFFFFu);
        const uint32_t t22 = (ebp & 0xFFFFu);
        /* 47e71f jne 0x47e710 */
        if ((uint16_t)t21 != (uint16_t)t22) {
        fl_z = (uint16_t)t21 == (uint16_t)t22; fl_s = ((int16_t)(uint16_t)(t21 - t22) < 0);
        goto L_47e710;
        }
        fl_z = (uint16_t)t21 == (uint16_t)t22; fl_s = ((int16_t)(uint16_t)(t21 - t22) < 0);
        goto L_47e721;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47e6c0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47e6c0(s, g, SELF, 0); }
void *sub_47e6c0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x47E6C0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_47e6c0(s, g, SELF, 1); else body_47e6c0_pc53(s, g, SELF);
    sa2v_native_logic5_calls[0]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_47e960(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_47e960: COVX(0x47e960);
        /* 47e960 fld dword ptr [0x905664] */
        const double t0 = (double)ldf(g + (uint32_t)(0x905664u));
        /* 47e966 fld dword ptr [esp + 0x4] */
        const double t1 = (double)ldf((gp(g, esp) + 0x4));
        /* 47e96a fcom st(1) */
        const unsigned t2 = cmpcc(t1, t0);
        /* 47e96c fnstsw ax */
        ax_sw = swbase | t2 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47e96e fstp st(1) */
        /* 47e970 test ah, 0x1 */
        /* 47e973 je 0x47ea8c */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        { const double n0_ = t1; x[0] = n0_; }
        goto L_47ea8c;
        }
        { const double n0_ = t1; x[0] = n0_; }
        goto L_47e979;
        L_47ea8c: COVX(0x47ea8c);
        /* 47ea8c fstp st(0) */
        /* 47ea8e ret  */
        esp += 4;
        goto out;
        L_47e979: COVX(0x47e979);
        /* 47e979 mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 47e97c cmp word ptr [eax], 0x0 */
        const uint32_t t3 = rd16z(gp(g, eax));
        const uint32_t t4 = 0x0u;
        /* 47e980 jne 0x47ea8c */
        if ((uint16_t)t3 != (uint16_t)t4) {
        fl_z = (uint16_t)t3 == (uint16_t)t4; fl_s = ((int16_t)(uint16_t)(t3 - t4) < 0);
        goto L_47ea8c;
        }
        fl_z = (uint16_t)t3 == (uint16_t)t4; fl_s = ((int16_t)(uint16_t)(t3 - t4) < 0);
        goto L_47e986;
        L_47e986: COVX(0x47e986);
        /* 47e986 mov eax, dword ptr [edx + 0x2c] */
        eax = rd32((gp(g, edx) + 0x2c));
        /* 47e989 test byte ptr [eax + 0x4], 0x40 */
        const uint32_t t5 = ((uint32_t)g[(uint32_t)(eax + 0x4u)] & 0x40u);
        /* 47e98d je 0x47ea8c */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int8_t)t5 < 0);
        goto L_47ea8c;
        }
        fl_z = t5 == 0; fl_s = ((int8_t)t5 < 0);
        goto L_47e993;
        L_47e993: COVX(0x47e993);
        /* 47e993 cmp ecx, dword ptr [0x1dea6c0] */
        const uint32_t t6 = ecx;
        const uint32_t t7 = rd32(g + (uint32_t)(0x1dea6c0u));
        /* 47e999 jne 0x47ea0b */
        if (t6 != t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_47ea0b;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_47e99b;
        L_47ea0b: COVX(0x47ea0b);
        /* 47ea0b cmp ecx, dword ptr [0x1dea6c4] */
        const uint32_t t8 = ecx;
        const uint32_t t9 = rd32(g + (uint32_t)(0x1dea6c4u));
        /* 47ea11 jne 0x47ea7b */
        if (t8 != t9) {
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_47ea7b;
        }
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_47ea13;
        L_47e99b: COVX(0x47e99b);
        /* 47e99b cmp byte ptr [edx + 0x2], 0x11 */
        const uint32_t t10 = (uint32_t)g[(uint32_t)(edx + 0x2u)];
        const uint32_t t11 = 0x11u;
        /* 47e99f jne 0x47e9d6 */
        if ((uint8_t)t10 != (uint8_t)t11) {
        fl_z = (uint8_t)t10 == (uint8_t)t11; fl_s = ((int8_t)(uint8_t)(t10 - t11) < 0);
        goto L_47e9d6;
        }
        fl_z = (uint8_t)t10 == (uint8_t)t11; fl_s = ((int8_t)(uint8_t)(t10 - t11) < 0);
        goto L_47e9a1;
        L_47ea7b: COVX(0x47ea7b);
        /* 47ea7b mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 47ea7f fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)x[0]);
        /* 47ea82 mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 47ea84 mov dword ptr [eax + 0x8], 0x0 */
        wr32((gp(g, eax) + 0x8), 0x0u);
        /* 47ea8b ret  */
        esp += 4;
        goto out;
        L_47ea13: COVX(0x47ea13);
        /* 47ea13 cmp byte ptr [edx + 0x2], 0x11 */
        const uint32_t t12 = (uint32_t)g[(uint32_t)(edx + 0x2u)];
        const uint32_t t13 = 0x11u;
        /* 47ea17 jne 0x47ea4a */
        if ((uint8_t)t12 != (uint8_t)t13) {
        fl_z = (uint8_t)t12 == (uint8_t)t13; fl_s = ((int8_t)(uint8_t)(t12 - t13) < 0);
        goto L_47ea4a;
        }
        fl_z = (uint8_t)t12 == (uint8_t)t13; fl_s = ((int8_t)(uint8_t)(t12 - t13) < 0);
        goto L_47ea19;
        L_47e9d6: COVX(0x47e9d6);
        /* 47e9d6 mov cx, word ptr [0x1de46b8] */
        ecx = (ecx & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de46b8u))) & 0xFFFFu);
        /* 47e9dd mov eax, 0x390 */
        eax = 0x390u;
        /* 47e9e2 cmp cx, ax */
        const uint32_t t14 = (ecx & 0xFFFFu);
        const uint32_t t15 = (eax & 0xFFFFu);
        /* 47e9e5 jae 0x47ea8c */
        if ((uint16_t)t14 >= (uint16_t)t15) {
        fl_z = (uint16_t)t14 == (uint16_t)t15; fl_s = ((int16_t)(uint16_t)(t14 - t15) < 0);
        goto L_47ea8c;
        }
        fl_z = (uint16_t)t14 == (uint16_t)t15; fl_s = ((int16_t)(uint16_t)(t14 - t15) < 0);
        goto L_47e9eb;
        L_47e9a1: COVX(0x47e9a1);
        /* 47e9a1 mov cx, word ptr [0x1de8c28] */
        ecx = (ecx & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de8c28u))) & 0xFFFFu);
        /* 47e9a8 mov eax, 0x100 */
        eax = 0x100u;
        /* 47e9ad cmp cx, ax */
        const uint32_t t16 = (ecx & 0xFFFFu);
        const uint32_t t17 = (eax & 0xFFFFu);
        /* 47e9b0 jae 0x47ea8c */
        if ((uint16_t)t16 >= (uint16_t)t17) {
        fl_z = (uint16_t)t16 == (uint16_t)t17; fl_s = ((int16_t)(uint16_t)(t16 - t17) < 0);
        goto L_47ea8c;
        }
        fl_z = (uint16_t)t16 == (uint16_t)t17; fl_s = ((int16_t)(uint16_t)(t16 - t17) < 0);
        goto L_47e9b6;
        L_47ea4a: COVX(0x47ea4a);
        /* 47ea4a mov cx, word ptr [0x1de50e0] */
        ecx = (ecx & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de50e0u))) & 0xFFFFu);
        /* 47ea51 mov eax, 0x390 */
        eax = 0x390u;
        /* 47ea56 cmp cx, ax */
        const uint32_t t18 = (ecx & 0xFFFFu);
        const uint32_t t19 = (eax & 0xFFFFu);
        /* 47ea59 jae 0x47ea8c */
        if ((uint16_t)t18 >= (uint16_t)t19) {
        fl_z = (uint16_t)t18 == (uint16_t)t19; fl_s = ((int16_t)(uint16_t)(t18 - t19) < 0);
        goto L_47ea8c;
        }
        fl_z = (uint16_t)t18 == (uint16_t)t19; fl_s = ((int16_t)(uint16_t)(t18 - t19) < 0);
        goto L_47ea5b;
        L_47ea19: COVX(0x47ea19);
        /* 47ea19 mov cx, word ptr [0x1de9448] */
        ecx = (ecx & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de9448u))) & 0xFFFFu);
        /* 47ea20 mov eax, 0x100 */
        eax = 0x100u;
        /* 47ea25 cmp cx, ax */
        const uint32_t t20 = (ecx & 0xFFFFu);
        const uint32_t t21 = (eax & 0xFFFFu);
        /* 47ea28 jae 0x47ea8c */
        if ((uint16_t)t20 >= (uint16_t)t21) {
        fl_z = (uint16_t)t20 == (uint16_t)t21; fl_s = ((int16_t)(uint16_t)(t20 - t21) < 0);
        goto L_47ea8c;
        }
        fl_z = (uint16_t)t20 == (uint16_t)t21; fl_s = ((int16_t)(uint16_t)(t20 - t21) < 0);
        goto L_47ea2a;
        L_47e9eb: COVX(0x47e9eb);
        /* 47e9eb movzx eax, cx */
        eax = (ecx & 0xFFFFu);
        /* 47e9ee lea eax, [8*eax + 0x1de6fa0] */
        eax = (uint32_t)(8*eax + 0x1de6fa0u);
        /* 47e9f5 inc cx */
        const uint32_t t22 = (uint32_t)((ecx & 0xFFFFu) + 1u);
        ecx = (ecx & 0xFFFF0000u) | ((t22) & 0xFFFFu);
        /* 47e9f7 mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 47e9f9 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)x[0]);
        /* 47e9fc mov word ptr [0x1de46b8], cx */
        wr16(g + (uint32_t)(0x1de46b8u), (ecx & 0xFFFFu));
        /* 47ea03 mov dword ptr [eax + 0x8], 0x0 */
        wr32((gp(g, eax) + 0x8), 0x0u);
        /* 47ea0a ret  */
        esp += 4;
        goto out;
        L_47e9b6: COVX(0x47e9b6);
        /* 47e9b6 movzx eax, cx */
        eax = (ecx & 0xFFFFu);
        /* 47e9b9 lea eax, [8*eax + 0x1de8c40] */
        eax = (uint32_t)(8*eax + 0x1de8c40u);
        /* 47e9c0 inc cx */
        const uint32_t t23 = (uint32_t)((ecx & 0xFFFFu) + 1u);
        ecx = (ecx & 0xFFFF0000u) | ((t23) & 0xFFFFu);
        /* 47e9c2 mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 47e9c4 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)x[0]);
        /* 47e9c7 mov word ptr [0x1de8c28], cx */
        wr16(g + (uint32_t)(0x1de8c28u), (ecx & 0xFFFFu));
        /* 47e9ce mov dword ptr [eax + 0x8], 0x0 */
        wr32((gp(g, eax) + 0x8), 0x0u);
        /* 47e9d5 ret  */
        esp += 4;
        goto out;
        L_47ea5b: COVX(0x47ea5b);
        /* 47ea5b movzx eax, cx */
        eax = (ecx & 0xFFFFu);
        /* 47ea5e lea eax, [8*eax + 0x1de5100] */
        eax = (uint32_t)(8*eax + 0x1de5100u);
        /* 47ea65 inc cx */
        const uint32_t t24 = (uint32_t)((ecx & 0xFFFFu) + 1u);
        ecx = (ecx & 0xFFFF0000u) | ((t24) & 0xFFFFu);
        /* 47ea67 mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 47ea69 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)x[0]);
        /* 47ea6c mov word ptr [0x1de50e0], cx */
        wr16(g + (uint32_t)(0x1de50e0u), (ecx & 0xFFFFu));
        /* 47ea73 mov dword ptr [eax + 0x8], 0x0 */
        wr32((gp(g, eax) + 0x8), 0x0u);
        /* 47ea7a ret  */
        esp += 4;
        goto out;
        L_47ea2a: COVX(0x47ea2a);
        /* 47ea2a movzx eax, cx */
        eax = (ecx & 0xFFFFu);
        /* 47ea2d lea eax, [8*eax + 0x1de46c0] */
        eax = (uint32_t)(8*eax + 0x1de46c0u);
        /* 47ea34 inc cx */
        const uint32_t t25 = (uint32_t)((ecx & 0xFFFFu) + 1u);
        ecx = (ecx & 0xFFFF0000u) | ((t25) & 0xFFFFu);
        /* 47ea36 mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 47ea38 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)x[0]);
        /* 47ea3b mov word ptr [0x1de9448], cx */
        wr16(g + (uint32_t)(0x1de9448u), (ecx & 0xFFFFu));
        /* 47ea42 mov dword ptr [eax + 0x8], 0x0 */
        wr32((gp(g, eax) + 0x8), 0x0u);
        /* 47ea49 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47e960_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47e960(s, g, SELF, 0); }
void *sub_47e960(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x47E960U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_47e960(s, g, SELF, 1); else body_47e960_pc53(s, g, SELF);
    sa2v_native_logic5_calls[1]++;
    return memory;
}
static inline __attribute__((always_inline)) int body_48af70(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(, r24x_xd, , 0)
        L_48af70: COVX(0x48af70);
        /* 48af70 sub esp, 0x18 */
        const uint32_t t0 = (uint32_t)(esp - 0x18u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 48af73 fld dword ptr [esi] */
        const double t2 = (double)ldf(gp(g, esi));
        /* 48af75 fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t2);
        /* 48af79 fld dword ptr [esi + 0x4] */
        const double t3 = (double)ldf((gp(g, esi) + 0x4));
        /* 48af7c fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t3);
        /* 48af7f fld dword ptr [esi + 0x8] */
        const double t4 = (double)ldf((gp(g, esi) + 0x8));
        /* 48af82 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t4);
        /* 48af86 fld dword ptr [edx] */
        const double t5 = (double)ldf(gp(g, edx));
        /* 48af88 fld dword ptr [esp + 0x8] */
        const double t6 = (double)ldf((gp(g, esp) + 0x8));
        /* 48af8c fld st(0) */
        /* 48af8e fsubp st(2), st */
        const double t7 = RX(t5 - t6);
        /* 48af90 fxch st(1) */
        /* 48af92 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t7);
        /* 48af96 fld dword ptr [edx + 0x4] */
        const double t8 = (double)ldf((gp(g, edx) + 0x4));
        /* 48af99 fld dword ptr [esp] */
        const double t9 = (double)ldf(gp(g, esp));
        /* 48af9c fld st(0) */
        /* 48af9e fsubp st(2), st */
        const double t10 = RX(t8 - t9);
        /* 48afa0 fxch st(1) */
        /* 48afa2 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t10);
        /* 48afa6 fld dword ptr [edx + 0x8] */
        const double t11 = (double)ldf((gp(g, edx) + 0x8));
        /* 48afa9 fld dword ptr [esp + 0x4] */
        const double t12 = (double)ldf((gp(g, esp) + 0x4));
        /* 48afad fld st(0) */
        /* 48afaf fsubp st(2), st */
        const double t13 = RX(t11 - t12);
        /* 48afb1 fxch st(1) */
        /* 48afb3 fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t13);
        /* 48afb7 fld dword ptr [ecx] */
        const double t14 = (double)ldf(gp(g, ecx));
        /* 48afb9 fsubp st(3), st */
        const double t15 = RX(t6 - t14);
        /* 48afbb fxch st(2) */
        /* 48afbd fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t15);
        /* 48afc1 fsub dword ptr [ecx + 0x4] */
        const double t16 = RX(t9 - (double)ldf((gp(g, ecx) + 0x4)));
        /* 48afc4 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t16);
        /* 48afc7 fsub dword ptr [ecx + 0x8] */
        const double t17 = RX(t12 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 48afca fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t17);
        /* 48afce fld dword ptr [esp + 0xc] */
        const double t18 = (double)ldf((gp(g, esp) + 0xc));
        /* 48afd2 fld st(0) */
        /* 48afd4 fld dword ptr [esp] */
        const double t19 = (double)ldf(gp(g, esp));
        /* 48afd7 fld st(0) */
        /* 48afd9 fmulp st(2), st */
        const double t20 = RX(t18 * t19);
        /* 48afdb fld dword ptr [esp + 0x10] */
        const double t21 = (double)ldf((gp(g, esp) + 0x10));
        /* 48afdf fld st(0) */
        /* 48afe1 fld dword ptr [esp + 0x4] */
        const double t22 = (double)ldf((gp(g, esp) + 0x4));
        /* 48afe5 fld st(0) */
        /* 48afe7 fmulp st(2), st */
        const double t23 = RX(t21 * t22);
        /* 48afe9 fxch st(4) */
        /* 48afeb fsubrp st(1), st */
        const double t24 = RX(t20 - t23);
        /* 48afed fstp dword ptr [eax] */
        XSTF(gp(g, eax), (float)t24);
        /* 48afef fld dword ptr [esp + 0x14] */
        const double t25 = (double)ldf((gp(g, esp) + 0x14));
        /* 48aff3 fld st(0) */
        /* 48aff5 fmulp st(4), st */
        const double t26 = RX(t22 * t25);
        /* 48aff7 fld dword ptr [esp + 0x8] */
        const double t27 = (double)ldf((gp(g, esp) + 0x8));
        /* 48affb fld st(0) */
        /* 48affd fmulp st(6), st */
        const double t28 = RX(t18 * t27);
        /* 48afff fxch st(4) */
        /* 48b001 fsubrp st(5), st */
        const double t29 = RX(t26 - t28);
        /* 48b003 fxch st(4) */
        /* 48b005 fstp dword ptr [eax + 0x4] */
        XSTF((gp(g, eax) + 0x4), (float)t29);
        /* 48b008 fmulp st(2), st */
        const double t30 = RX(t27 * t21);
        /* 48b00a fmulp st(2), st */
        const double t31 = RX(t25 * t19);
        /* 48b00c fsubrp st(1), st */
        const double t32 = RX(t30 - t31);
        /* 48b00e fstp dword ptr [eax + 0x8] */
        XSTF((gp(g, eax) + 0x8), (float)t32);
        /* 48b011 add esp, 0x18 */
        const uint32_t t33 = (uint32_t)(esp + 0x18u);
        esp = t33;
        /* 48b014 ret  */
        esp += 4;
        goto out;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_48af70)
void *sub_48af70(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x48AF70U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    R24X_WRAP(body_48af70);
    sa2v_native_logic5_calls[2]++;
    return memory;
}
static inline __attribute__((always_inline)) int body_839fc0(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(, r24x_xd, , 0)
        L_839fc0: COVX(0x839fc0);
        /* 839fc0 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 839fc4 fld dword ptr [ecx + 0xd0] */
        const double t0 = (double)ldf((gp(g, ecx) + 0xd0));
        /* 839fca fmul dword ptr [eax] */
        const double t1 = RX(t0 * (double)ldf(gp(g, eax)));
        /* 839fcc mov edx, dword ptr [esp + 0x8] */
        edx = rd32((gp(g, esp) + 0x8));
        /* 839fd0 fadd dword ptr [ecx + 0xb0] */
        const double t2 = RX(t1 + (double)ldf((gp(g, ecx) + 0xb0)));
        /* 839fd6 fstp dword ptr [ecx + 0xb0] */
        XSTF((gp(g, ecx) + 0xb0), (float)t2);
        /* 839fdc fld dword ptr [ecx + 0xd0] */
        const double t3 = (double)ldf((gp(g, ecx) + 0xd0));
        /* 839fe2 fmul dword ptr [edx] */
        const double t4 = RX(t3 * (double)ldf(gp(g, edx)));
        /* 839fe4 fstp dword ptr [ecx + 0xd0] */
        XSTF((gp(g, ecx) + 0xd0), (float)t4);
        /* 839fea fld dword ptr [eax + 0x4] */
        const double t5 = (double)ldf((gp(g, eax) + 0x4));
        /* 839fed fmul dword ptr [ecx + 0xd4] */
        const double t6 = RX(t5 * (double)ldf((gp(g, ecx) + 0xd4)));
        /* 839ff3 fadd dword ptr [ecx + 0xb4] */
        const double t7 = RX(t6 + (double)ldf((gp(g, ecx) + 0xb4)));
        /* 839ff9 fstp dword ptr [ecx + 0xb4] */
        XSTF((gp(g, ecx) + 0xb4), (float)t7);
        /* 839fff fld dword ptr [edx + 0x4] */
        const double t8 = (double)ldf((gp(g, edx) + 0x4));
        /* 83a002 fmul dword ptr [ecx + 0xd4] */
        const double t9 = RX(t8 * (double)ldf((gp(g, ecx) + 0xd4)));
        /* 83a008 fstp dword ptr [ecx + 0xd4] */
        XSTF((gp(g, ecx) + 0xd4), (float)t9);
        /* 83a00e fld dword ptr [eax + 0x8] */
        const double t10 = (double)ldf((gp(g, eax) + 0x8));
        /* 83a011 fmul dword ptr [ecx + 0xd8] */
        const double t11 = RX(t10 * (double)ldf((gp(g, ecx) + 0xd8)));
        /* 83a017 fadd dword ptr [ecx + 0xb8] */
        const double t12 = RX(t11 + (double)ldf((gp(g, ecx) + 0xb8)));
        /* 83a01d fstp dword ptr [ecx + 0xb8] */
        XSTF((gp(g, ecx) + 0xb8), (float)t12);
        /* 83a023 fld dword ptr [edx + 0x8] */
        const double t13 = (double)ldf((gp(g, edx) + 0x8));
        /* 83a026 fmul dword ptr [ecx + 0xd8] */
        const double t14 = RX(t13 * (double)ldf((gp(g, ecx) + 0xd8)));
        /* 83a02c fstp dword ptr [ecx + 0xd8] */
        XSTF((gp(g, ecx) + 0xd8), (float)t14);
        /* 83a032 fld dword ptr [eax + 0xc] */
        const double t15 = (double)ldf((gp(g, eax) + 0xc));
        /* 83a035 fmul dword ptr [ecx + 0xdc] */
        const double t16 = RX(t15 * (double)ldf((gp(g, ecx) + 0xdc)));
        /* 83a03b fadd dword ptr [ecx + 0xbc] */
        const double t17 = RX(t16 + (double)ldf((gp(g, ecx) + 0xbc)));
        /* 83a041 fstp dword ptr [ecx + 0xbc] */
        XSTF((gp(g, ecx) + 0xbc), (float)t17);
        /* 83a047 fld dword ptr [edx + 0xc] */
        const double t18 = (double)ldf((gp(g, edx) + 0xc));
        /* 83a04a fmul dword ptr [ecx + 0xdc] */
        const double t19 = RX(t18 * (double)ldf((gp(g, ecx) + 0xdc)));
        /* 83a050 fstp dword ptr [ecx + 0xdc] */
        XSTF((gp(g, ecx) + 0xdc), (float)t19);
        /* 83a056 fld dword ptr [eax + 0x10] */
        const double t20 = (double)ldf((gp(g, eax) + 0x10));
        /* 83a059 fmul dword ptr [ecx + 0xe0] */
        const double t21 = RX(t20 * (double)ldf((gp(g, ecx) + 0xe0)));
        /* 83a05f fadd dword ptr [ecx + 0xc0] */
        const double t22 = RX(t21 + (double)ldf((gp(g, ecx) + 0xc0)));
        /* 83a065 fstp dword ptr [ecx + 0xc0] */
        XSTF((gp(g, ecx) + 0xc0), (float)t22);
        /* 83a06b fld dword ptr [edx + 0x10] */
        const double t23 = (double)ldf((gp(g, edx) + 0x10));
        /* 83a06e fmul dword ptr [ecx + 0xe0] */
        const double t24 = RX(t23 * (double)ldf((gp(g, ecx) + 0xe0)));
        /* 83a074 fstp dword ptr [ecx + 0xe0] */
        XSTF((gp(g, ecx) + 0xe0), (float)t24);
        /* 83a07a fld dword ptr [eax + 0x14] */
        const double t25 = (double)ldf((gp(g, eax) + 0x14));
        /* 83a07d fmul dword ptr [ecx + 0xe4] */
        const double t26 = RX(t25 * (double)ldf((gp(g, ecx) + 0xe4)));
        /* 83a083 fadd dword ptr [ecx + 0xc4] */
        const double t27 = RX(t26 + (double)ldf((gp(g, ecx) + 0xc4)));
        /* 83a089 fstp dword ptr [ecx + 0xc4] */
        XSTF((gp(g, ecx) + 0xc4), (float)t27);
        /* 83a08f fld dword ptr [edx + 0x14] */
        const double t28 = (double)ldf((gp(g, edx) + 0x14));
        /* 83a092 fmul dword ptr [ecx + 0xe4] */
        const double t29 = RX(t28 * (double)ldf((gp(g, ecx) + 0xe4)));
        /* 83a098 fstp dword ptr [ecx + 0xe4] */
        XSTF((gp(g, ecx) + 0xe4), (float)t29);
        /* 83a09e fld dword ptr [eax + 0x18] */
        const double t30 = (double)ldf((gp(g, eax) + 0x18));
        /* 83a0a1 fmul dword ptr [ecx + 0xe8] */
        const double t31 = RX(t30 * (double)ldf((gp(g, ecx) + 0xe8)));
        /* 83a0a7 fadd dword ptr [ecx + 0xc8] */
        const double t32 = RX(t31 + (double)ldf((gp(g, ecx) + 0xc8)));
        /* 83a0ad fstp dword ptr [ecx + 0xc8] */
        XSTF((gp(g, ecx) + 0xc8), (float)t32);
        /* 83a0b3 fld dword ptr [edx + 0x18] */
        const double t33 = (double)ldf((gp(g, edx) + 0x18));
        /* 83a0b6 fmul dword ptr [ecx + 0xe8] */
        const double t34 = RX(t33 * (double)ldf((gp(g, ecx) + 0xe8)));
        /* 83a0bc fstp dword ptr [ecx + 0xe8] */
        XSTF((gp(g, ecx) + 0xe8), (float)t34);
        /* 83a0c2 fld dword ptr [eax + 0x1c] */
        const double t35 = (double)ldf((gp(g, eax) + 0x1c));
        /* 83a0c5 mov eax, 0x1 */
        eax = 0x1u;
        /* 83a0ca fmul dword ptr [ecx + 0xec] */
        const double t36 = RX(t35 * (double)ldf((gp(g, ecx) + 0xec)));
        /* 83a0d0 fadd dword ptr [ecx + 0xcc] */
        const double t37 = RX(t36 + (double)ldf((gp(g, ecx) + 0xcc)));
        /* 83a0d6 fstp dword ptr [ecx + 0xcc] */
        XSTF((gp(g, ecx) + 0xcc), (float)t37);
        /* 83a0dc fld dword ptr [edx + 0x1c] */
        const double t38 = (double)ldf((gp(g, edx) + 0x1c));
        /* 83a0df fmul dword ptr [ecx + 0xec] */
        const double t39 = RX(t38 * (double)ldf((gp(g, ecx) + 0xec)));
        /* 83a0e5 fstp dword ptr [ecx + 0xec] */
        XSTF((gp(g, ecx) + 0xec), (float)t39);
        /* 83a0eb ret 0x8 */
        esp += 4 + 0x8;
        goto out;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_839fc0)
void *sub_839fc0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x839FC0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    R24X_WRAP(body_839fc0);
    sa2v_native_logic5_calls[3]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_488c80(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_488c80: COVX(0x488c80);
        /* 488c80 mov eax, dword ptr [edx + 0x30] */
        eax = rd32((gp(g, edx) + 0x30));
        /* 488c83 sub esp, 0xc */
        const uint32_t t0 = (uint32_t)(esp - 0xcu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 488c86 test eax, eax */
        const uint32_t t2 = (eax & eax);
        /* 488c88 je 0x488c90 */
        if (t2 == 0) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_488c90;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_488c8a;
        L_488c90: COVX(0x488c90);
        /* 488c90 fld dword ptr [0x8af004] */
        const double t3 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 488c96 fld dword ptr [esp + 0x10] */
        const double t4 = (double)ldf((gp(g, esp) + 0x10));
        /* 488c9a fucom st(1) */
        const unsigned t5 = cmpcc(t4, t3);
        /* 488c9c fnstsw ax */
        ax_sw = swbase | t5 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 488c9e fstp st(1) */
        /* 488ca0 test ah, 0x44 */
        /* 488ca3 jp 0x488cad */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t4; x[0] = n0_; }
        goto L_488cad;
        }
        { const double n0_ = t4; x[0] = n0_; }
        goto L_488ca5;
        L_488c8a: COVX(0x488c8a);
        /* 488c8a test byte ptr [eax + 0x2], 0x8 */
        const uint32_t t6 = ((uint32_t)g[(uint32_t)(eax + 0x2u)] & 0x8u);
        /* 488c8e jne 0x488ca7 */
        if (t6 != 0) {
        fl_z = t6 == 0; fl_s = ((int8_t)t6 < 0);
        goto L_488ca7;
        }
        fl_z = t6 == 0; fl_s = ((int8_t)t6 < 0);
        goto L_488c90;
        L_488cad: COVX(0x488cad);
        /* 488cad cmp byte ptr [0x174afc0], 0x0 */
        const uint32_t t7 = (uint32_t)g[(uint32_t)(0x174afc0u)];
        const uint32_t t8 = 0x0u;
        /* 488cb4 mov eax, dword ptr [edx + 0x34] */
        eax = rd32((gp(g, edx) + 0x34));
        /* 488cb7 fld dword ptr [eax + 0x14] */
        const double t9 = (double)ldf((gp(g, eax) + 0x14));
        /* 488cba fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t9);
        /* 488cbe fld dword ptr [eax + 0x18] */
        const double t10 = (double)ldf((gp(g, eax) + 0x18));
        /* 488cc1 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t10);
        /* 488cc5 fld dword ptr [eax + 0x1c] */
        const double t11 = (double)ldf((gp(g, eax) + 0x1c));
        /* 488cc8 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t11);
        /* 488ccb jne 0x488d07 */
        if ((uint8_t)t7 != (uint8_t)t8) {
        fl_z = (uint8_t)t7 == (uint8_t)t8; fl_s = ((int8_t)(uint8_t)(t7 - t8) < 0);
        goto L_488d07;
        }
        fl_z = (uint8_t)t7 == (uint8_t)t8; fl_s = ((int8_t)(uint8_t)(t7 - t8) < 0);
        goto L_488ccd;
        L_488ca5: COVX(0x488ca5);
        /* 488ca5 fstp st(0) */
        goto L_488ca7;
        L_488ca7: COVX(0x488ca7);
        /* 488ca7 xor eax, eax */
        eax = 0u;
        /* 488ca9 add esp, 0xc */
        const uint32_t t12 = (uint32_t)(esp + 0xcu);
        esp = t12;
        /* 488cac ret  */
        esp += 4;
        goto out;
        L_488d07: COVX(0x488d07);
        /* 488d07 mov eax, dword ptr [0x1dea6c0] */
        eax = rd32(g + (uint32_t)(0x1dea6c0u));
        /* 488d0c test eax, eax */
        const uint32_t t13 = (eax & eax);
        /* 488d0e je 0x488d45 */
        if (t13 == 0) {
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_488d45;
        }
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_488d10;
        L_488ccd: COVX(0x488ccd);
        /* 488ccd mov eax, dword ptr [0x1a5a784] */
        eax = rd32(g + (uint32_t)(0x1a5a784u));
        /* 488cd2 test eax, eax */
        const uint32_t t14 = (eax & eax);
        /* 488cd4 je 0x488d07 */
        if (t14 == 0) {
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_488d07;
        }
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_488cd6;
        L_488d45: COVX(0x488d45);
        /* 488d45 mov eax, dword ptr [0x1dea6c4] */
        eax = rd32(g + (uint32_t)(0x1dea6c4u));
        /* 488d4a test eax, eax */
        const uint32_t t15 = (eax & eax);
        /* 488d4c je 0x488d81 */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_488d81;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_488d4e;
        L_488d10: COVX(0x488d10);
        /* 488d10 sub esp, 0x10 */
        const uint32_t t16 = (uint32_t)(esp - 0x10u);
        const uint32_t t17 = esp;
        esp = t16;
        /* 488d13 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 488d17 lea ecx, [eax + 0x14] */
        ecx = (uint32_t)(eax + 0x14u);
        /* 488d1a fld dword ptr [esp + 0x10] */
        const double t18 = (double)ldf((gp(g, esp) + 0x10));
        /* 488d1e fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t18);
        /* 488d22 fld dword ptr [esp + 0x14] */
        const double t19 = (double)ldf((gp(g, esp) + 0x14));
        /* 488d26 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t19);
        /* 488d2a fld dword ptr [esp + 0x18] */
        const double t20 = (double)ldf((gp(g, esp) + 0x18));
        /* 488d2e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t20);
        /* 488d31 call 0x488340 */
        CALL(sub_488340, 0x488340u, 0x488d36u, 0, 0);
        /* 488d36 add esp, 0x10 */
        const uint32_t t21 = (uint32_t)(esp + 0x10u);
        esp = t21;
        /* 488d39 test eax, eax */
        const uint32_t t22 = (eax & eax);
        /* 488d3b jne 0x488ca7 */
        if (t22 != 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_488ca7;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_488d41;
        L_488cd6: COVX(0x488cd6);
        /* 488cd6 sub esp, 0x10 */
        const uint32_t t23 = (uint32_t)(esp - 0x10u);
        const uint32_t t24 = esp;
        esp = t23;
        /* 488cd9 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 488cdd lea ecx, [eax + 0x14] */
        ecx = (uint32_t)(eax + 0x14u);
        /* 488ce0 fld dword ptr [esp + 0x10] */
        const double t25 = (double)ldf((gp(g, esp) + 0x10));
        /* 488ce4 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t25);
        /* 488ce8 fld dword ptr [esp + 0x14] */
        const double t26 = (double)ldf((gp(g, esp) + 0x14));
        /* 488cec fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t26);
        /* 488cf0 fld dword ptr [esp + 0x18] */
        const double t27 = (double)ldf((gp(g, esp) + 0x18));
        /* 488cf4 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t27);
        /* 488cf7 call 0x488340 */
        CALL(sub_488340, 0x488340u, 0x488cfcu, 0, 0);
        /* 488cfc add esp, 0x10 */
        const uint32_t t28 = (uint32_t)(esp + 0x10u);
        esp = t28;
        /* 488cff test eax, eax */
        const uint32_t t29 = (eax & eax);
        /* 488d01 jne 0x488ca7 */
        if (t29 != 0) {
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_488ca7;
        }
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_488d03;
        L_488d81: COVX(0x488d81);
        /* 488d81 fstp st(0) */
        goto L_488d83;
        L_488d4e: COVX(0x488d4e);
        /* 488d4e sub esp, 0x10 */
        const uint32_t t30 = (uint32_t)(esp - 0x10u);
        const uint32_t t31 = esp;
        esp = t30;
        /* 488d51 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 488d55 lea ecx, [eax + 0x14] */
        ecx = (uint32_t)(eax + 0x14u);
        /* 488d58 fld dword ptr [esp + 0x10] */
        const double t32 = (double)ldf((gp(g, esp) + 0x10));
        /* 488d5c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t32);
        /* 488d60 fld dword ptr [esp + 0x14] */
        const double t33 = (double)ldf((gp(g, esp) + 0x14));
        /* 488d64 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t33);
        /* 488d68 fld dword ptr [esp + 0x18] */
        const double t34 = (double)ldf((gp(g, esp) + 0x18));
        /* 488d6c fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t34);
        /* 488d6f call 0x488340 */
        CALL(sub_488340, 0x488340u, 0x488d74u, 0, 0);
        /* 488d74 add esp, 0x10 */
        const uint32_t t35 = (uint32_t)(esp + 0x10u);
        esp = t35;
        /* 488d77 test eax, eax */
        const uint32_t t36 = (eax & eax);
        /* 488d79 je 0x488d83 */
        if (t36 == 0) {
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_488d83;
        }
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_488d7b;
        L_488d41: COVX(0x488d41);
        /* 488d41 fld dword ptr [esp + 0x10] */
        const double t37 = (double)ldf((gp(g, esp) + 0x10));
        { const double n0_ = t37; x[0] = n0_; }
        goto L_488d45;
        L_488d03: COVX(0x488d03);
        /* 488d03 fld dword ptr [esp + 0x10] */
        const double t38 = (double)ldf((gp(g, esp) + 0x10));
        { const double n0_ = t38; x[0] = n0_; }
        goto L_488d07;
        L_488d83: COVX(0x488d83);
        /* 488d83 mov dword ptr [edx + 0x10], 0x46f720 */
        wr32((gp(g, edx) + 0x10), 0x46f720u);
        /* 488d8a mov eax, 0x1 */
        eax = 0x1u;
        /* 488d8f add esp, 0xc */
        const uint32_t t39 = (uint32_t)(esp + 0xcu);
        esp = t39;
        /* 488d92 ret  */
        esp += 4;
        goto out;
        L_488d7b: COVX(0x488d7b);
        /* 488d7b xor eax, eax */
        eax = 0u;
        /* 488d7d add esp, 0xc */
        const uint32_t t40 = (uint32_t)(esp + 0xcu);
        esp = t40;
        /* 488d80 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_488c80_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_488c80(s, g, SELF, 0); }
#define sub_488c80 wq_real_488c80   /* sa2v_wq.c defines sub_488c80: the lean path (run.cfg wq=) or this body */
void *sub_488c80(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x488C80U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_488c80(s, g, SELF, 1); else body_488c80_pc53(s, g, SELF);
    sa2v_native_logic5_calls[4]++;
    return memory;
}
#undef sub_488c80
