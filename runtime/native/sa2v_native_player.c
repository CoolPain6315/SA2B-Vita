/* Native replacements for the translated functions still hot under the player's display callback 0x720090
 * (Sonic_Display; on the Vita 4.06 ms/frame for 38 draws, evidence/sa2v-vita-04/cpudisp-20261027). Host sampler under
 * the display-pass profiler (tools/profile/build_dispprof.sh + a 300 us sampler, City Escape, 2026-10-27; PERFORMANCE.md
 * "Sonic display attribution"): the callback's time is the Ninja chunk-model tree walk 0x780870 -> 0x782420 (native) ->
 * 0x42D500 (native chunk draw: vertex loops 0x42ED60/0x42E440, strip expansion 0x42E1E0, all native already) plus these
 * translated callees, which together were ~26 % of the callback's host samples:
 *   0x71EAA0 Sonic's per-node callback of the tree walk (0x782420 calls it for every node; 34 matrix calls)
 *   0x42C730 / 0x42C3F0 chunk material decode (per strip group / material chunk; 0x42C3F0 tail-jumps to 0x41F4E0)
 *   0x427750 matrix multiply wrapper (per node), 0x781A20 / 0x781B10 / 0x784B50 the node matrix from the motion keys
 *   0x42D340 chunk draw set-up, 0x725C70 and the vector-length helpers 0x77F3A0 / 0x77FC30 (ST0 out; also hot in the
 *   game tick: 586 PC24 roundings per frame in the census, _CIsqrt taken on the direct path)
 * Each function defines sub_X, so the link uses it instead of the translated one (nothing else changes: no object
 * rebuild). Checked bit-identical to the translated code at PC24 (CW 0x007F) and PC53 (CW 0x027F) by
 * tools/x87sem/difftest/player_native_diff.sh (pointer-safe random inputs; see the harness).
 *
 * Everything after the "generated" marker comes from tools/x87sem/difftest/player_native_gen.sh (tools/x87sem/x86c, model
 * in its README): every memory access is the guest's, in the guest's order, at a 32-bit wrapped guest address. The
 * support code above the marker is sa2v_native_math.c's (unchanged) plus CALLI for the indirect calls (as
 * sa2v_native_snd2.c: the target goes through __remill_function_call like the translated code).
 *
 * Not reproduced (dead after the return, as in the other natives): FOP/FIP, the tag word, the x87 condition codes left
 * by the generated natives' compares, and the integer flags. */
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
/* SA2V_PLAYER_FASTR: PC24 rounding as the Vita's translated objects do it since SA2V_PC24_CHECK=fast (2026-10-27,
 * ADOPTED): the plain float conversion, no range test (a result outside float's normal range becomes inf / a
 * subnormal / 0 instead of the x87's wide-exponent value; 0 such values in the 15.3 M-rounding census). Bit-identical
 * to those objects; the checked r24() above matches the older checked objects. */
#ifdef SA2V_PLAYER_FASTR
#undef R
#define R(x) (p24 ? (double)(float)(x) : (x))
#endif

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
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase;
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top_out << 11)); memcpy(s + N_SW, &sw_, 2); }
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

uint32_t sa2v_native_player_calls[16];   /* per-function call counters (debugging; index = generator order) */

/* ==== generated by tools/x87sem/difftest/player_native_gen.sh (do not edit below; regenerate) ==== */
gfn sub_41ae60, sub_41b1f0, sub_41f620, sub_4241e0, sub_424350, sub_426ba0, sub_426bf0, sub_426cc0, sub_426e40, sub_4273b0, sub_427470, sub_4274e0, sub_4275b0, sub_427680, sub_427750, sub_427970, sub_42da00, sub_42db70, sub_45a2e0, sub_77f3a0, sub_77fc30, sub_781b10, sub_784b50, sub_8290a0;
#include "sa2v_r24x.h"   /* r24x: fast exact PC24 rounding of the bodies below (tools/r24x/patch.py) */
static inline __attribute__((always_inline)) void body_71eaa0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_71eaa0: COVX(0x71eaa0);
        /* 71eaa0 sub esp, 0x18 */
        const uint32_t t0 = (uint32_t)(esp - 0x18u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 71eaa3 fld dword ptr [0x8af004] */
        const double t2 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 71eaa9 push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 71eaaa mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 71eab0 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t2);
        /* 71eab4 push ebp */
        const uint32_t t4 = ebp;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 71eab5 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t2);
        /* 71eab9 mov ebp, dword ptr [esp + 0x24] */
        ebp = rd32((gp(g, esp) + 0x24));
        /* 71eabd fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t2);
        /* 71eac1 push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 71eac2 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 71eac3 cmp ebp, dword ptr [0x1de962c] */
        const uint32_t t7 = ebp;
        const uint32_t t8 = rd32(g + (uint32_t)(0x1de962cu));
        /* 71eac9 je 0x71eae5 */
        if (t7 == t8) {
        { const double n0_ = t2; x[0] = n0_; }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_71eae5;
        }
        { const double n0_ = t2; x[0] = n0_; }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_71eacb;
        L_71eae5: COVX(0x71eae5);
        /* 71eae5 fld1  */
        /* 71eae7 lea edx, [esp + 0x1c] */
        edx = (uint32_t)(esp + 0x1cu);
        /* 71eaeb fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)1.0);
        /* 71eaef push 0x0 */
        const uint32_t t9 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 71eaf1 mov ecx, edx */
        ecx = edx;
        /* 71eaf3 mov eax, ebx */
        eax = ebx;
        /* 71eaf5 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 71eaf9 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 71eafd call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71eb02u, 0, 0);
        /* 71eb02 mov esi, dword ptr [0x1a51a9c] */
        esi = rd32(g + (uint32_t)(0x1a51a9cu));
        /* 71eb08 push 0x0 */
        const uint32_t t10 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 71eb0a lea edx, [esi + 0x230] */
        edx = (uint32_t)(esi + 0x230u);
        /* 71eb10 mov eax, 0x1a51a00 */
        eax = 0x1a51a00u;
        /* 71eb15 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71eb1au, 0, 0);
        /* 71eb1a lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 71eb1e add esp, 0x8 */
        const uint32_t t11 = (uint32_t)(esp + 0x8u);
        esp = t11;
        /* 71eb21 mov eax, edx */
        eax = edx;
        /* 71eb23 mov ecx, ebx */
        ecx = ebx;
        /* 71eb25 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71eb2au, 0, 0);
        /* 71eb2a lea edx, [esi + 0x2cc] */
        edx = (uint32_t)(esi + 0x2ccu);
        /* 71eb30 mov ecx, 0x1a51a00 */
        ecx = 0x1a51a00u;
        /* 71eb35 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71eb3au, 0, 0);
        /* 71eb3a jmp 0x71ef9c */
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_71ef9c;
        L_71eacb: COVX(0x71eacb);
        /* 71eacb cmp ebp, dword ptr [0x1de9724] */
        const uint32_t t12 = ebp;
        const uint32_t t13 = rd32(g + (uint32_t)(0x1de9724u));
        /* 71ead1 je 0x71eae5 */
        if (t12 == t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_71eae5;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_71ead3;
        L_71ef9c: COVX(0x71ef9c);
        /* 71ef9c cmp ebp, dword ptr [0x1de96dc] */
        const uint32_t t14 = ebp;
        const uint32_t t15 = rd32(g + (uint32_t)(0x1de96dcu));
        /* 71efa2 je 0x71efd3 */
        if (t14 == t15) {
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_71efd3;
        }
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_71efa4;
        L_71ead3: COVX(0x71ead3);
        /* 71ead3 cmp ebp, dword ptr [0x1de97ac] */
        const uint32_t t16 = ebp;
        const uint32_t t17 = rd32(g + (uint32_t)(0x1de97acu));
        /* 71ead9 je 0x71eae5 */
        if (t16 == t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_71eae5;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_71eadb;
        L_71efd3: COVX(0x71efd3);
        /* 71efd3 mov edi, 0x1a51a3c */
        edi = 0x1a51a3cu;
        goto L_71efd8;
        L_71efa4: COVX(0x71efa4);
        /* 71efa4 cmp ebp, dword ptr [0x1de9794] */
        const uint32_t t18 = ebp;
        const uint32_t t19 = rd32(g + (uint32_t)(0x1de9794u));
        /* 71efaa je 0x71efd3 */
        if (t18 == t19) {
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_71efd3;
        }
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_71efac;
        L_71eadb: COVX(0x71eadb);
        /* 71eadb mov eax, dword ptr [0x1de9654] */
        eax = rd32(g + (uint32_t)(0x1de9654u));
        /* 71eae0 cmp ebp, dword ptr [eax + 0x2c] */
        const uint32_t t20 = ebp;
        const uint32_t t21 = rd32((gp(g, eax) + 0x2c));
        /* 71eae3 jne 0x71eb3f */
        if (t20 != t21) {
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_71eb3f;
        }
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_71eae5;
        L_71efd8: COVX(0x71efd8);
        /* 71efd8 mov ecx, 0xc */
        ecx = 0xcu;
        /* 71efdd mov esi, ebx */
        esi = ebx;
        /* 71efdf rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        goto L_71efe1;
        L_71efac: COVX(0x71efac);
        /* 71efac cmp ebp, dword ptr [0x1de981c] */
        const uint32_t t22 = ebp;
        const uint32_t t23 = rd32(g + (uint32_t)(0x1de981cu));
        /* 71efb2 je 0x71efd3 */
        if (t22 == t23) {
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        goto L_71efd3;
        }
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        goto L_71efb4;
        L_71eb3f: COVX(0x71eb3f);
        /* 71eb3f cmp ebp, dword ptr [0x1de9634] */
        const uint32_t t24 = ebp;
        const uint32_t t25 = rd32(g + (uint32_t)(0x1de9634u));
        /* 71eb45 je 0x71ef7f */
        if (t24 == t25) {
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_71ef7f;
        }
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_71eb4b;
        L_71efe1: COVX(0x71efe1);
        /* 71efe1 cmp ebp, dword ptr [0x1de967c] */
        const uint32_t t26 = ebp;
        const uint32_t t27 = rd32(g + (uint32_t)(0x1de967cu));
        /* 71efe7 je 0x71f027 */
        if (t26 == t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_71f027;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_71efe9;
        L_71efb4: COVX(0x71efb4);
        /* 71efb4 cmp ebp, dword ptr [0x1de96e4] */
        const uint32_t t28 = ebp;
        const uint32_t t29 = rd32(g + (uint32_t)(0x1de96e4u));
        /* 71efba je 0x71efcc */
        if (t28 == t29) {
        fl_z = (uint32_t)t28 == (uint32_t)t29; fl_s = ((int32_t)(uint32_t)(t28 - t29) < 0);
        goto L_71efcc;
        }
        fl_z = (uint32_t)t28 == (uint32_t)t29; fl_s = ((int32_t)(uint32_t)(t28 - t29) < 0);
        goto L_71efbc;
        L_71ef7f: COVX(0x71ef7f);
        /* 71ef7f mov eax, dword ptr [0x1a51a9c] */
        eax = rd32(g + (uint32_t)(0x1a51a9cu));
        /* 71ef84 fstp st(0) */
        /* 71ef86 movsx ecx, byte ptr [eax] */
        ecx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(eax)];
        /* 71ef89 mov edx, dword ptr [4*ecx + 0x1dea6c0] */
        edx = rd32(g + (uint32_t)(4*ecx + 0x1dea6c0u));
        /* 71ef90 cmp byte ptr [edx], 0x1 */
        const uint32_t t30 = (uint32_t)g[(uint32_t)(edx)];
        const uint32_t t31 = 0x1u;
        /* 71ef93 jne 0x71ef9c */
        if ((uint8_t)t30 != (uint8_t)t31) {
        fl_z = (uint8_t)t30 == (uint8_t)t31; fl_s = ((int8_t)(uint8_t)(t30 - t31) < 0);
        goto L_71ef9c;
        }
        fl_z = (uint8_t)t30 == (uint8_t)t31; fl_s = ((int8_t)(uint8_t)(t30 - t31) < 0);
        goto L_71ef95;
        L_71eb4b: COVX(0x71eb4b);
        /* 71eb4b cmp ebp, dword ptr [0x1de972c] */
        const uint32_t t32 = ebp;
        const uint32_t t33 = rd32(g + (uint32_t)(0x1de972cu));
        /* 71eb51 je 0x71ef7f */
        if (t32 == t33) {
        fl_z = (uint32_t)t32 == (uint32_t)t33; fl_s = ((int32_t)(uint32_t)(t32 - t33) < 0);
        goto L_71ef7f;
        }
        fl_z = (uint32_t)t32 == (uint32_t)t33; fl_s = ((int32_t)(uint32_t)(t32 - t33) < 0);
        goto L_71eb57;
        L_71f027: COVX(0x71f027);
        /* 71f027 mov edi, 0x1a519d0 */
        edi = 0x1a519d0u;
        /* 71f02c mov ecx, 0xc */
        ecx = 0xcu;
        /* 71f031 mov esi, ebx */
        esi = ebx;
        /* 71f033 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        goto L_71f035;
        L_71efe9: COVX(0x71efe9);
        /* 71efe9 cmp ebp, dword ptr [0x1de9764] */
        const uint32_t t34 = ebp;
        const uint32_t t35 = rd32(g + (uint32_t)(0x1de9764u));
        /* 71efef je 0x71f027 */
        if (t34 == t35) {
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_71f027;
        }
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_71eff1;
        L_71efcc: COVX(0x71efcc);
        /* 71efcc mov edi, 0x1a51aa0 */
        edi = 0x1a51aa0u;
        /* 71efd1 jmp 0x71efd8 */
        goto L_71efd8;
        L_71efbc: COVX(0x71efbc);
        /* 71efbc cmp ebp, dword ptr [0x1de979c] */
        const uint32_t t36 = ebp;
        const uint32_t t37 = rd32(g + (uint32_t)(0x1de979cu));
        /* 71efc2 je 0x71efcc */
        if (t36 == t37) {
        fl_z = (uint32_t)t36 == (uint32_t)t37; fl_s = ((int32_t)(uint32_t)(t36 - t37) < 0);
        goto L_71efcc;
        }
        fl_z = (uint32_t)t36 == (uint32_t)t37; fl_s = ((int32_t)(uint32_t)(t36 - t37) < 0);
        goto L_71efc4;
        L_71ef95: COVX(0x71ef95);
        /* 71ef95 mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 71ef98 jmp 0x71ef70 */
        goto L_71ef70;
        L_71eb57: COVX(0x71eb57);
        /* 71eb57 cmp ebp, dword ptr [0x1de97b4] */
        const uint32_t t38 = ebp;
        const uint32_t t39 = rd32(g + (uint32_t)(0x1de97b4u));
        /* 71eb5d je 0x71ef7f */
        if (t38 == t39) {
        fl_z = (uint32_t)t38 == (uint32_t)t39; fl_s = ((int32_t)(uint32_t)(t38 - t39) < 0);
        goto L_71ef7f;
        }
        fl_z = (uint32_t)t38 == (uint32_t)t39; fl_s = ((int32_t)(uint32_t)(t38 - t39) < 0);
        goto L_71eb63;
        L_71f035: COVX(0x71f035);
        /* 71f035 pop edi */
        const uint32_t t40 = rd32(gp(g, esp));
        esp += 4;
        edi = t40;
        /* 71f036 pop esi */
        const uint32_t t41 = rd32(gp(g, esp));
        esp += 4;
        esi = t41;
        /* 71f037 pop ebp */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        ebp = t42;
        /* 71f038 pop ebx */
        const uint32_t t43 = rd32(gp(g, esp));
        esp += 4;
        ebx = t43;
        /* 71f039 add esp, 0x18 */
        const uint32_t t44 = (uint32_t)(esp + 0x18u);
        esp = t44;
        /* 71f03c ret  */
        esp += 4;
        goto out;
        L_71eff1: COVX(0x71eff1);
        /* 71eff1 cmp ebp, dword ptr [0x1de97ec] */
        const uint32_t t45 = ebp;
        const uint32_t t46 = rd32(g + (uint32_t)(0x1de97ecu));
        /* 71eff7 je 0x71f027 */
        if (t45 == t46) {
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_71f027;
        }
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_71eff9;
        L_71efc4: COVX(0x71efc4);
        /* 71efc4 cmp ebp, dword ptr [0x1de9824] */
        const uint32_t t47 = ebp;
        const uint32_t t48 = rd32(g + (uint32_t)(0x1de9824u));
        /* 71efca jne 0x71efe1 */
        if (t47 != t48) {
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_71efe1;
        }
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_71efcc;
        L_71ef70: COVX(0x71ef70);
        /* 71ef70 test eax, eax */
        const uint32_t t49 = (eax & eax);
        /* 71ef72 je 0x71ef9c */
        if (t49 == 0) {
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_71ef9c;
        }
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_71ef74;
        L_71eb63: COVX(0x71eb63);
        /* 71eb63 cmp ebp, dword ptr [0x1de96ac] */
        const uint32_t t50 = ebp;
        const uint32_t t51 = rd32(g + (uint32_t)(0x1de96acu));
        /* 71eb69 je 0x71ef48 */
        if (t50 == t51) {
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_71ef48;
        }
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_71eb6f;
        L_71eff9: COVX(0x71eff9);
        /* 71eff9 cmp ebp, dword ptr [0x1de9684] */
        const uint32_t t52 = ebp;
        const uint32_t t53 = rd32(g + (uint32_t)(0x1de9684u));
        /* 71efff je 0x71f011 */
        if (t52 == t53) {
        fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
        goto L_71f011;
        }
        fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
        goto L_71f001;
        L_71ef74: COVX(0x71ef74);
        /* 71ef74 push eax */
        const uint32_t t54 = eax;
        esp -= 4; wr32(gp(g, esp), t54);
        /* 71ef75 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x71ef7au, 0, 0);
        /* 71ef7a add esp, 0x4 */
        const uint32_t t55 = (uint32_t)(esp + 0x4u);
        esp = t55;
        /* 71ef7d jmp 0x71ef9c */
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_71ef9c;
        L_71ef48: COVX(0x71ef48);
        /* 71ef48 mov eax, dword ptr [0x1a51a9c] */
        eax = rd32(g + (uint32_t)(0x1a51a9cu));
        /* 71ef4d fstp st(0) */
        /* 71ef4f movsx ecx, byte ptr [eax] */
        ecx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(eax)];
        /* 71ef52 mov edx, dword ptr [4*ecx + 0x1dea6c0] */
        edx = rd32(g + (uint32_t)(4*ecx + 0x1dea6c0u));
        /* 71ef59 mov ecx, 0x800 */
        ecx = 0x800u;
        /* 71ef5e test word ptr [edx + 0x4], cx */
        const uint32_t t56 = (rd16z((gp(g, edx) + 0x4)) & (ecx & 0xFFFFu));
        /* 71ef62 je 0x71ef9c */
        if (t56 == 0) {
        fl_z = t56 == 0; fl_s = ((int32_t)t56 < 0);
        goto L_71ef9c;
        }
        fl_z = t56 == 0; fl_s = ((int32_t)t56 < 0);
        goto L_71ef64;
        L_71eb6f: COVX(0x71eb6f);
        /* 71eb6f cmp ebp, dword ptr [0x1de9784] */
        const uint32_t t57 = ebp;
        const uint32_t t58 = rd32(g + (uint32_t)(0x1de9784u));
        /* 71eb75 je 0x71ef48 */
        if (t57 == t58) {
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_71ef48;
        }
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_71eb7b;
        L_71f011: COVX(0x71f011);
        /* 71f011 mov esi, ebx */
        esi = ebx;
        /* 71f013 mov edi, 0x1a51a6c */
        edi = 0x1a51a6cu;
        /* 71f018 mov ecx, 0xc */
        ecx = 0xcu;
        /* 71f01d rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 71f01f pop edi */
        const uint32_t t59 = rd32(gp(g, esp));
        esp += 4;
        edi = t59;
        /* 71f020 pop esi */
        const uint32_t t60 = rd32(gp(g, esp));
        esp += 4;
        esi = t60;
        /* 71f021 pop ebp */
        const uint32_t t61 = rd32(gp(g, esp));
        esp += 4;
        ebp = t61;
        /* 71f022 pop ebx */
        const uint32_t t62 = rd32(gp(g, esp));
        esp += 4;
        ebx = t62;
        /* 71f023 add esp, 0x18 */
        const uint32_t t63 = (uint32_t)(esp + 0x18u);
        esp = t63;
        /* 71f026 ret  */
        esp += 4;
        goto out;
        L_71f001: COVX(0x71f001);
        /* 71f001 cmp ebp, dword ptr [0x1de976c] */
        const uint32_t t64 = ebp;
        const uint32_t t65 = rd32(g + (uint32_t)(0x1de976cu));
        /* 71f007 je 0x71f011 */
        if (t64 == t65) {
        fl_z = (uint32_t)t64 == (uint32_t)t65; fl_s = ((int32_t)(uint32_t)(t64 - t65) < 0);
        goto L_71f011;
        }
        fl_z = (uint32_t)t64 == (uint32_t)t65; fl_s = ((int32_t)(uint32_t)(t64 - t65) < 0);
        goto L_71f009;
        L_71ef64: COVX(0x71ef64);
        /* 71ef64 mov edx, dword ptr [eax + 0x94] */
        edx = rd32((gp(g, eax) + 0x94));
        /* 71ef6a mov eax, dword ptr [edx + 0x38] */
        eax = rd32((gp(g, edx) + 0x38));
        /* 71ef6d mov eax, dword ptr [eax + 0x30] */
        eax = rd32((gp(g, eax) + 0x30));
        goto L_71ef70;
        L_71eb7b: COVX(0x71eb7b);
        /* 71eb7b cmp ebp, dword ptr [0x1de980c] */
        const uint32_t t66 = ebp;
        const uint32_t t67 = rd32(g + (uint32_t)(0x1de980cu));
        /* 71eb81 je 0x71ef48 */
        if (t66 == t67) {
        fl_z = (uint32_t)t66 == (uint32_t)t67; fl_s = ((int32_t)(uint32_t)(t66 - t67) < 0);
        goto L_71ef48;
        }
        fl_z = (uint32_t)t66 == (uint32_t)t67; fl_s = ((int32_t)(uint32_t)(t66 - t67) < 0);
        goto L_71eb87;
        L_71f009: COVX(0x71f009);
        /* 71f009 cmp ebp, dword ptr [0x1de97f4] */
        const uint32_t t68 = ebp;
        const uint32_t t69 = rd32(g + (uint32_t)(0x1de97f4u));
        /* 71f00f jne 0x71f035 */
        if (t68 != t69) {
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_71f035;
        }
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_71f011;
        L_71eb87: COVX(0x71eb87);
        /* 71eb87 cmp ebp, dword ptr [0x1de96b4] */
        const uint32_t t70 = ebp;
        const uint32_t t71 = rd32(g + (uint32_t)(0x1de96b4u));
        /* 71eb8d je 0x71ef11 */
        if (t70 == t71) {
        fl_z = (uint32_t)t70 == (uint32_t)t71; fl_s = ((int32_t)(uint32_t)(t70 - t71) < 0);
        goto L_71ef11;
        }
        fl_z = (uint32_t)t70 == (uint32_t)t71; fl_s = ((int32_t)(uint32_t)(t70 - t71) < 0);
        goto L_71eb93;
        L_71ef11: COVX(0x71ef11);
        /* 71ef11 mov eax, dword ptr [0x1a51a9c] */
        eax = rd32(g + (uint32_t)(0x1a51a9cu));
        /* 71ef16 fstp st(0) */
        /* 71ef18 movsx ecx, byte ptr [eax] */
        ecx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(eax)];
        /* 71ef1b mov edx, dword ptr [4*ecx + 0x1dea6c0] */
        edx = rd32(g + (uint32_t)(4*ecx + 0x1dea6c0u));
        /* 71ef22 mov ecx, 0x800 */
        ecx = 0x800u;
        /* 71ef27 test word ptr [edx + 0x4], cx */
        const uint32_t t72 = (rd16z((gp(g, edx) + 0x4)) & (ecx & 0xFFFFu));
        /* 71ef2b je 0x71ef9c */
        if (t72 == 0) {
        fl_z = t72 == 0; fl_s = ((int32_t)t72 < 0);
        goto L_71ef9c;
        }
        fl_z = t72 == 0; fl_s = ((int32_t)t72 < 0);
        goto L_71ef2d;
        L_71eb93: COVX(0x71eb93);
        /* 71eb93 cmp ebp, dword ptr [0x1de978c] */
        const uint32_t t73 = ebp;
        const uint32_t t74 = rd32(g + (uint32_t)(0x1de978cu));
        /* 71eb99 je 0x71ef11 */
        if (t73 == t74) {
        fl_z = (uint32_t)t73 == (uint32_t)t74; fl_s = ((int32_t)(uint32_t)(t73 - t74) < 0);
        goto L_71ef11;
        }
        fl_z = (uint32_t)t73 == (uint32_t)t74; fl_s = ((int32_t)(uint32_t)(t73 - t74) < 0);
        goto L_71eb9f;
        L_71ef2d: COVX(0x71ef2d);
        /* 71ef2d mov edx, dword ptr [eax + 0x94] */
        edx = rd32((gp(g, eax) + 0x94));
        /* 71ef33 mov eax, dword ptr [edx + 0x38] */
        eax = rd32((gp(g, edx) + 0x38));
        /* 71ef36 mov eax, dword ptr [eax + 0x30] */
        eax = rd32((gp(g, eax) + 0x30));
        /* 71ef39 neg eax */
        const uint32_t t75 = (uint32_t)(0u - eax);
        eax = t75;
        /* 71ef3b je 0x71ef9c */
        if (t75 == 0) {
        fl_z = t75 == 0; fl_s = ((int32_t)t75 < 0);
        goto L_71ef9c;
        }
        fl_z = t75 == 0; fl_s = ((int32_t)t75 < 0);
        goto L_71ef3d;
        L_71eb9f: COVX(0x71eb9f);
        /* 71eb9f cmp ebp, dword ptr [0x1de9814] */
        const uint32_t t76 = ebp;
        const uint32_t t77 = rd32(g + (uint32_t)(0x1de9814u));
        /* 71eba5 je 0x71ef11 */
        if (t76 == t77) {
        fl_z = (uint32_t)t76 == (uint32_t)t77; fl_s = ((int32_t)(uint32_t)(t76 - t77) < 0);
        goto L_71ef11;
        }
        fl_z = (uint32_t)t76 == (uint32_t)t77; fl_s = ((int32_t)(uint32_t)(t76 - t77) < 0);
        goto L_71ebab;
        L_71ef3d: COVX(0x71ef3d);
        /* 71ef3d push eax */
        const uint32_t t78 = eax;
        esp -= 4; wr32(gp(g, esp), t78);
        /* 71ef3e call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x71ef43u, 0, 0);
        /* 71ef43 add esp, 0x4 */
        const uint32_t t79 = (uint32_t)(esp + 0x4u);
        esp = t79;
        /* 71ef46 jmp 0x71ef9c */
        fl_z = t79 == 0; fl_s = ((int32_t)t79 < 0);
        goto L_71ef9c;
        L_71ebab: COVX(0x71ebab);
        /* 71ebab cmp ebp, dword ptr [0x1de963c] */
        const uint32_t t80 = ebp;
        const uint32_t t81 = rd32(g + (uint32_t)(0x1de963cu));
        /* 71ebb1 je 0x71eeb7 */
        if (t80 == t81) {
        fl_z = (uint32_t)t80 == (uint32_t)t81; fl_s = ((int32_t)(uint32_t)(t80 - t81) < 0);
        goto L_71eeb7;
        }
        fl_z = (uint32_t)t80 == (uint32_t)t81; fl_s = ((int32_t)(uint32_t)(t80 - t81) < 0);
        goto L_71ebb7;
        L_71eeb7: COVX(0x71eeb7);
        /* 71eeb7 fld1  */
        /* 71eeb9 lea edx, [esp + 0x1c] */
        edx = (uint32_t)(esp + 0x1cu);
        /* 71eebd fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)1.0);
        /* 71eec1 push 0x0 */
        const uint32_t t82 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t82);
        /* 71eec3 mov ecx, edx */
        ecx = edx;
        /* 71eec5 mov eax, ebx */
        eax = ebx;
        /* 71eec7 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 71eecb fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 71eecf call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71eed4u, 0, 0);
        /* 71eed4 mov esi, dword ptr [0x1a51a9c] */
        esi = rd32(g + (uint32_t)(0x1a51a9cu));
        /* 71eeda push 0x0 */
        const uint32_t t83 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t83);
        /* 71eedc lea edx, [esi + 0x218] */
        edx = (uint32_t)(esi + 0x218u);
        /* 71eee2 mov eax, 0x1a51a00 */
        eax = 0x1a51a00u;
        /* 71eee7 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71eeecu, 0, 0);
        /* 71eeec lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 71eef0 add esp, 0x8 */
        const uint32_t t84 = (uint32_t)(esp + 0x8u);
        esp = t84;
        /* 71eef3 mov eax, edx */
        eax = edx;
        /* 71eef5 mov ecx, ebx */
        ecx = ebx;
        /* 71eef7 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71eefcu, 0, 0);
        /* 71eefc lea edx, [esi + 0x2b4] */
        edx = (uint32_t)(esi + 0x2b4u);
        /* 71ef02 mov ecx, 0x1a51a00 */
        ecx = 0x1a51a00u;
        /* 71ef07 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71ef0cu, 0, 0);
        /* 71ef0c jmp 0x71ef9c */
        fl_z = t84 == 0; fl_s = ((int32_t)t84 < 0);
        goto L_71ef9c;
        L_71ebb7: COVX(0x71ebb7);
        /* 71ebb7 cmp ebp, dword ptr [0x1de9734] */
        const uint32_t t85 = ebp;
        const uint32_t t86 = rd32(g + (uint32_t)(0x1de9734u));
        /* 71ebbd je 0x71eeb7 */
        if (t85 == t86) {
        fl_z = (uint32_t)t85 == (uint32_t)t86; fl_s = ((int32_t)(uint32_t)(t85 - t86) < 0);
        goto L_71eeb7;
        }
        fl_z = (uint32_t)t85 == (uint32_t)t86; fl_s = ((int32_t)(uint32_t)(t85 - t86) < 0);
        goto L_71ebc3;
        L_71ebc3: COVX(0x71ebc3);
        /* 71ebc3 cmp ebp, dword ptr [0x1de97bc] */
        const uint32_t t87 = ebp;
        const uint32_t t88 = rd32(g + (uint32_t)(0x1de97bcu));
        /* 71ebc9 je 0x71eeb7 */
        if (t87 == t88) {
        fl_z = (uint32_t)t87 == (uint32_t)t88; fl_s = ((int32_t)(uint32_t)(t87 - t88) < 0);
        goto L_71eeb7;
        }
        fl_z = (uint32_t)t87 == (uint32_t)t88; fl_s = ((int32_t)(uint32_t)(t87 - t88) < 0);
        goto L_71ebcf;
        L_71ebcf: COVX(0x71ebcf);
        /* 71ebcf cmp ebp, dword ptr [0x1de9664] */
        const uint32_t t89 = ebp;
        const uint32_t t90 = rd32(g + (uint32_t)(0x1de9664u));
        /* 71ebd5 je 0x71ee5d */
        if (t89 == t90) {
        fl_z = (uint32_t)t89 == (uint32_t)t90; fl_s = ((int32_t)(uint32_t)(t89 - t90) < 0);
        goto L_71ee5d;
        }
        fl_z = (uint32_t)t89 == (uint32_t)t90; fl_s = ((int32_t)(uint32_t)(t89 - t90) < 0);
        goto L_71ebdb;
        L_71ee5d: COVX(0x71ee5d);
        /* 71ee5d fld1  */
        /* 71ee5f lea edx, [esp + 0x1c] */
        edx = (uint32_t)(esp + 0x1cu);
        /* 71ee63 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)1.0);
        /* 71ee67 push 0x0 */
        const uint32_t t91 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t91);
        /* 71ee69 mov ecx, edx */
        ecx = edx;
        /* 71ee6b mov eax, ebx */
        eax = ebx;
        /* 71ee6d fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 71ee71 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 71ee75 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71ee7au, 0, 0);
        /* 71ee7a mov esi, dword ptr [0x1a51a9c] */
        esi = rd32(g + (uint32_t)(0x1a51a9cu));
        /* 71ee80 push 0x0 */
        const uint32_t t92 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 71ee82 lea edx, [esi + 0x224] */
        edx = (uint32_t)(esi + 0x224u);
        /* 71ee88 mov eax, 0x1a51a00 */
        eax = 0x1a51a00u;
        /* 71ee8d call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71ee92u, 0, 0);
        /* 71ee92 lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 71ee96 add esp, 0x8 */
        const uint32_t t93 = (uint32_t)(esp + 0x8u);
        esp = t93;
        /* 71ee99 mov eax, edx */
        eax = edx;
        /* 71ee9b mov ecx, ebx */
        ecx = ebx;
        /* 71ee9d call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71eea2u, 0, 0);
        /* 71eea2 lea edx, [esi + 0x2c0] */
        edx = (uint32_t)(esi + 0x2c0u);
        /* 71eea8 mov ecx, 0x1a51a00 */
        ecx = 0x1a51a00u;
        /* 71eead call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71eeb2u, 0, 0);
        /* 71eeb2 jmp 0x71ef9c */
        fl_z = t93 == 0; fl_s = ((int32_t)t93 < 0);
        goto L_71ef9c;
        L_71ebdb: COVX(0x71ebdb);
        /* 71ebdb cmp ebp, dword ptr [0x1de974c] */
        const uint32_t t94 = ebp;
        const uint32_t t95 = rd32(g + (uint32_t)(0x1de974cu));
        /* 71ebe1 je 0x71ee5d */
        if (t94 == t95) {
        fl_z = (uint32_t)t94 == (uint32_t)t95; fl_s = ((int32_t)(uint32_t)(t94 - t95) < 0);
        goto L_71ee5d;
        }
        fl_z = (uint32_t)t94 == (uint32_t)t95; fl_s = ((int32_t)(uint32_t)(t94 - t95) < 0);
        goto L_71ebe7;
        L_71ebe7: COVX(0x71ebe7);
        /* 71ebe7 cmp ebp, dword ptr [0x1de97d4] */
        const uint32_t t96 = ebp;
        const uint32_t t97 = rd32(g + (uint32_t)(0x1de97d4u));
        /* 71ebed je 0x71ee5d */
        if (t96 == t97) {
        fl_z = (uint32_t)t96 == (uint32_t)t97; fl_s = ((int32_t)(uint32_t)(t96 - t97) < 0);
        goto L_71ee5d;
        }
        fl_z = (uint32_t)t96 == (uint32_t)t97; fl_s = ((int32_t)(uint32_t)(t96 - t97) < 0);
        goto L_71ebf3;
        L_71ebf3: COVX(0x71ebf3);
        /* 71ebf3 cmp ebp, dword ptr [0x1de969c] */
        const uint32_t t98 = ebp;
        const uint32_t t99 = rd32(g + (uint32_t)(0x1de969cu));
        /* 71ebf9 je 0x71edca */
        if (t98 == t99) {
        fl_z = (uint32_t)t98 == (uint32_t)t99; fl_s = ((int32_t)(uint32_t)(t98 - t99) < 0);
        goto L_71edca;
        }
        fl_z = (uint32_t)t98 == (uint32_t)t99; fl_s = ((int32_t)(uint32_t)(t98 - t99) < 0);
        goto L_71ebff;
        L_71edca: COVX(0x71edca);
        /* 71edca lea edx, [esp + 0x1c] */
        edx = (uint32_t)(esp + 0x1cu);
        /* 71edce fstp st(0) */
        /* 71edd0 push 0x0 */
        const uint32_t t100 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t100);
        /* 71edd2 mov ecx, edx */
        ecx = edx;
        /* 71edd4 mov eax, ebx */
        eax = ebx;
        /* 71edd6 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71eddbu, 0, 0);
        /* 71eddb mov esi, dword ptr [0x1a51a9c] */
        esi = rd32(g + (uint32_t)(0x1a51a9cu));
        /* 71ede1 push 0x0 */
        const uint32_t t101 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 71ede3 lea edx, [esi + 0x1e8] */
        edx = (uint32_t)(esi + 0x1e8u);
        /* 71ede9 mov eax, 0x1a51a00 */
        eax = 0x1a51a00u;
        /* 71edee call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71edf3u, 0, 0);
        /* 71edf3 fld1  */
        /* 71edf5 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)1.0);
        /* 71edf9 lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 71edfd fld dword ptr [0x8af004] */
        const double t102 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 71ee03 add esp, 0x8 */
        const uint32_t t103 = (uint32_t)(esp + 0x8u);
        esp = t103;
        /* 71ee06 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t102);
        /* 71ee0a mov eax, edx */
        eax = edx;
        /* 71ee0c mov ecx, ebx */
        ecx = ebx;
        /* 71ee0e fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t102);
        /* 71ee12 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71ee17u, 0, 0);
        /* 71ee17 lea edx, [esi + 0x26c] */
        edx = (uint32_t)(esi + 0x26cu);
        /* 71ee1d mov ecx, 0x1a51a00 */
        ecx = 0x1a51a00u;
        /* 71ee22 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71ee27u, 0, 0);
        /* 71ee27 fld dword ptr [0xb087cc] */
        const double t104 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 71ee2d fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t104);
        /* 71ee31 mov edx, eax */
        edx = eax;
        /* 71ee33 fld dword ptr [0x8af004] */
        const double t105 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 71ee39 mov ecx, ebx */
        ecx = ebx;
        /* 71ee3b fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t105);
        /* 71ee3f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t105);
        /* 71ee43 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71ee48u, 0, 0);
        /* 71ee48 lea edx, [esi + 0x284] */
        edx = (uint32_t)(esi + 0x284u);
        /* 71ee4e mov ecx, 0x1a51a00 */
        ecx = 0x1a51a00u;
        /* 71ee53 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71ee58u, 0, 0);
        /* 71ee58 jmp 0x71ef9c */
        fl_z = t103 == 0; fl_s = ((int32_t)t103 < 0);
        goto L_71ef9c;
        L_71ebff: COVX(0x71ebff);
        /* 71ebff cmp ebp, dword ptr [0x1de9774] */
        const uint32_t t106 = ebp;
        const uint32_t t107 = rd32(g + (uint32_t)(0x1de9774u));
        /* 71ec05 je 0x71edca */
        if (t106 == t107) {
        fl_z = (uint32_t)t106 == (uint32_t)t107; fl_s = ((int32_t)(uint32_t)(t106 - t107) < 0);
        goto L_71edca;
        }
        fl_z = (uint32_t)t106 == (uint32_t)t107; fl_s = ((int32_t)(uint32_t)(t106 - t107) < 0);
        goto L_71ec0b;
        L_71ec0b: COVX(0x71ec0b);
        /* 71ec0b cmp ebp, dword ptr [0x1de97fc] */
        const uint32_t t108 = ebp;
        const uint32_t t109 = rd32(g + (uint32_t)(0x1de97fcu));
        /* 71ec11 je 0x71edca */
        if (t108 == t109) {
        fl_z = (uint32_t)t108 == (uint32_t)t109; fl_s = ((int32_t)(uint32_t)(t108 - t109) < 0);
        goto L_71edca;
        }
        fl_z = (uint32_t)t108 == (uint32_t)t109; fl_s = ((int32_t)(uint32_t)(t108 - t109) < 0);
        goto L_71ec17;
        L_71ec17: COVX(0x71ec17);
        /* 71ec17 cmp ebp, dword ptr [0x1de96a4] */
        const uint32_t t110 = ebp;
        const uint32_t t111 = rd32(g + (uint32_t)(0x1de96a4u));
        /* 71ec1d je 0x71ed33 */
        if (t110 == t111) {
        fl_z = (uint32_t)t110 == (uint32_t)t111; fl_s = ((int32_t)(uint32_t)(t110 - t111) < 0);
        goto L_71ed33;
        }
        fl_z = (uint32_t)t110 == (uint32_t)t111; fl_s = ((int32_t)(uint32_t)(t110 - t111) < 0);
        goto L_71ec23;
        L_71ed33: COVX(0x71ed33);
        /* 71ed33 lea edx, [esp + 0x1c] */
        edx = (uint32_t)(esp + 0x1cu);
        /* 71ed37 fstp st(0) */
        /* 71ed39 push 0x0 */
        const uint32_t t112 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t112);
        /* 71ed3b mov ecx, edx */
        ecx = edx;
        /* 71ed3d mov eax, ebx */
        eax = ebx;
        /* 71ed3f call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71ed44u, 0, 0);
        /* 71ed44 mov esi, dword ptr [0x1a51a9c] */
        esi = rd32(g + (uint32_t)(0x1a51a9cu));
        /* 71ed4a push 0x0 */
        const uint32_t t113 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t113);
        /* 71ed4c lea edx, [esi + 0x1f4] */
        edx = (uint32_t)(esi + 0x1f4u);
        /* 71ed52 mov eax, 0x1a51a00 */
        eax = 0x1a51a00u;
        /* 71ed57 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71ed5cu, 0, 0);
        /* 71ed5c fld dword ptr [0xb087cc] */
        const double t114 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 71ed62 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t114);
        /* 71ed66 lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 71ed6a fld dword ptr [0x8af004] */
        const double t115 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 71ed70 add esp, 0x8 */
        const uint32_t t116 = (uint32_t)(esp + 0x8u);
        esp = t116;
        /* 71ed73 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t115);
        /* 71ed77 mov eax, edx */
        eax = edx;
        /* 71ed79 mov ecx, ebx */
        ecx = ebx;
        /* 71ed7b fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t115);
        /* 71ed7f call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71ed84u, 0, 0);
        /* 71ed84 lea edx, [esi + 0x278] */
        edx = (uint32_t)(esi + 0x278u);
        /* 71ed8a mov ecx, 0x1a51a00 */
        ecx = 0x1a51a00u;
        /* 71ed8f call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71ed94u, 0, 0);
        /* 71ed94 fld dword ptr [0xb087cc] */
        const double t117 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 71ed9a fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t117);
        /* 71ed9e mov edx, eax */
        edx = eax;
        /* 71eda0 fld dword ptr [0x8af004] */
        const double t118 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 71eda6 mov ecx, ebx */
        ecx = ebx;
        /* 71eda8 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t118);
        /* 71edac fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t118);
        /* 71edb0 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71edb5u, 0, 0);
        /* 71edb5 lea edx, [esi + 0x290] */
        edx = (uint32_t)(esi + 0x290u);
        /* 71edbb mov ecx, 0x1a51a00 */
        ecx = 0x1a51a00u;
        /* 71edc0 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71edc5u, 0, 0);
        /* 71edc5 jmp 0x71ef9c */
        fl_z = t116 == 0; fl_s = ((int32_t)t116 < 0);
        goto L_71ef9c;
        L_71ec23: COVX(0x71ec23);
        /* 71ec23 cmp ebp, dword ptr [0x1de977c] */
        const uint32_t t119 = ebp;
        const uint32_t t120 = rd32(g + (uint32_t)(0x1de977cu));
        /* 71ec29 je 0x71ed33 */
        if (t119 == t120) {
        fl_z = (uint32_t)t119 == (uint32_t)t120; fl_s = ((int32_t)(uint32_t)(t119 - t120) < 0);
        goto L_71ed33;
        }
        fl_z = (uint32_t)t119 == (uint32_t)t120; fl_s = ((int32_t)(uint32_t)(t119 - t120) < 0);
        goto L_71ec2f;
        L_71ec2f: COVX(0x71ec2f);
        /* 71ec2f cmp ebp, dword ptr [0x1de9804] */
        const uint32_t t121 = ebp;
        const uint32_t t122 = rd32(g + (uint32_t)(0x1de9804u));
        /* 71ec35 je 0x71ed33 */
        if (t121 == t122) {
        fl_z = (uint32_t)t121 == (uint32_t)t122; fl_s = ((int32_t)(uint32_t)(t121 - t122) < 0);
        goto L_71ed33;
        }
        fl_z = (uint32_t)t121 == (uint32_t)t122; fl_s = ((int32_t)(uint32_t)(t121 - t122) < 0);
        goto L_71ec3b;
        L_71ec3b: COVX(0x71ec3b);
        /* 71ec3b cmp ebp, dword ptr [0x1de966c] */
        const uint32_t t123 = ebp;
        const uint32_t t124 = rd32(g + (uint32_t)(0x1de966cu));
        /* 71ec41 je 0x71ecd5 */
        if (t123 == t124) {
        fl_z = (uint32_t)t123 == (uint32_t)t124; fl_s = ((int32_t)(uint32_t)(t123 - t124) < 0);
        goto L_71ecd5;
        }
        fl_z = (uint32_t)t123 == (uint32_t)t124; fl_s = ((int32_t)(uint32_t)(t123 - t124) < 0);
        goto L_71ec47;
        L_71ecd5: COVX(0x71ecd5);
        /* 71ecd5 fld dword ptr [0xb087cc] */
        const double t125 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 71ecdb lea edx, [esp + 0x1c] */
        edx = (uint32_t)(esp + 0x1cu);
        /* 71ecdf fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t125);
        /* 71ece3 push 0x0 */
        const uint32_t t126 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t126);
        /* 71ece5 mov ecx, edx */
        ecx = edx;
        /* 71ece7 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 71eceb mov eax, ebx */
        eax = ebx;
        /* 71eced fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 71ecf1 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71ecf6u, 0, 0);
        /* 71ecf6 mov esi, dword ptr [0x1a51a9c] */
        esi = rd32(g + (uint32_t)(0x1a51a9cu));
        /* 71ecfc push 0x0 */
        const uint32_t t127 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t127);
        /* 71ecfe lea edx, [esi + 0x200] */
        edx = (uint32_t)(esi + 0x200u);
        /* 71ed04 mov eax, 0x1a51a00 */
        eax = 0x1a51a00u;
        /* 71ed09 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71ed0eu, 0, 0);
        /* 71ed0e lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 71ed12 add esp, 0x8 */
        const uint32_t t128 = (uint32_t)(esp + 0x8u);
        esp = t128;
        /* 71ed15 mov eax, edx */
        eax = edx;
        /* 71ed17 mov ecx, ebx */
        ecx = ebx;
        /* 71ed19 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71ed1eu, 0, 0);
        /* 71ed1e lea edx, [esi + 0x29c] */
        edx = (uint32_t)(esi + 0x29cu);
        /* 71ed24 mov ecx, 0x1a51a00 */
        ecx = 0x1a51a00u;
        /* 71ed29 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71ed2eu, 0, 0);
        /* 71ed2e jmp 0x71ef9c */
        fl_z = t128 == 0; fl_s = ((int32_t)t128 < 0);
        goto L_71ef9c;
        L_71ec47: COVX(0x71ec47);
        /* 71ec47 cmp ebp, dword ptr [0x1de9754] */
        const uint32_t t129 = ebp;
        const uint32_t t130 = rd32(g + (uint32_t)(0x1de9754u));
        /* 71ec4d je 0x71ecd5 */
        if (t129 == t130) {
        fl_z = (uint32_t)t129 == (uint32_t)t130; fl_s = ((int32_t)(uint32_t)(t129 - t130) < 0);
        goto L_71ecd5;
        }
        fl_z = (uint32_t)t129 == (uint32_t)t130; fl_s = ((int32_t)(uint32_t)(t129 - t130) < 0);
        goto L_71ec53;
        L_71ec53: COVX(0x71ec53);
        /* 71ec53 cmp ebp, dword ptr [0x1de97dc] */
        const uint32_t t131 = ebp;
        const uint32_t t132 = rd32(g + (uint32_t)(0x1de97dcu));
        /* 71ec59 je 0x71ecd5 */
        if (t131 == t132) {
        fl_z = (uint32_t)t131 == (uint32_t)t132; fl_s = ((int32_t)(uint32_t)(t131 - t132) < 0);
        goto L_71ecd5;
        }
        fl_z = (uint32_t)t131 == (uint32_t)t132; fl_s = ((int32_t)(uint32_t)(t131 - t132) < 0);
        goto L_71ec5b;
        L_71ec5b: COVX(0x71ec5b);
        /* 71ec5b cmp ebp, dword ptr [0x1de9674] */
        const uint32_t t133 = ebp;
        const uint32_t t134 = rd32(g + (uint32_t)(0x1de9674u));
        /* 71ec61 je 0x71ec77 */
        if (t133 == t134) {
        fl_z = (uint32_t)t133 == (uint32_t)t134; fl_s = ((int32_t)(uint32_t)(t133 - t134) < 0);
        goto L_71ec77;
        }
        fl_z = (uint32_t)t133 == (uint32_t)t134; fl_s = ((int32_t)(uint32_t)(t133 - t134) < 0);
        goto L_71ec63;
        L_71ec77: COVX(0x71ec77);
        /* 71ec77 fld dword ptr [0xb087cc] */
        const double t135 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 71ec7d lea edx, [esp + 0x1c] */
        edx = (uint32_t)(esp + 0x1cu);
        /* 71ec81 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t135);
        /* 71ec85 push 0x0 */
        const uint32_t t136 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t136);
        /* 71ec87 mov ecx, edx */
        ecx = edx;
        /* 71ec89 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 71ec8d mov eax, ebx */
        eax = ebx;
        /* 71ec8f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 71ec93 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71ec98u, 0, 0);
        /* 71ec98 mov esi, dword ptr [0x1a51a9c] */
        esi = rd32(g + (uint32_t)(0x1a51a9cu));
        /* 71ec9e push 0x0 */
        const uint32_t t137 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t137);
        /* 71eca0 lea edx, [esi + 0x20c] */
        edx = (uint32_t)(esi + 0x20cu);
        /* 71eca6 mov eax, 0x1a51a00 */
        eax = 0x1a51a00u;
        /* 71ecab call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x71ecb0u, 0, 0);
        /* 71ecb0 lea edx, [esp + 0x18] */
        edx = (uint32_t)(esp + 0x18u);
        /* 71ecb4 add esp, 0x8 */
        const uint32_t t138 = (uint32_t)(esp + 0x8u);
        esp = t138;
        /* 71ecb7 mov eax, edx */
        eax = edx;
        /* 71ecb9 mov ecx, ebx */
        ecx = ebx;
        /* 71ecbb call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71ecc0u, 0, 0);
        /* 71ecc0 lea edx, [esi + 0x2a8] */
        edx = (uint32_t)(esi + 0x2a8u);
        /* 71ecc6 mov ecx, 0x1a51a00 */
        ecx = 0x1a51a00u;
        /* 71eccb call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x71ecd0u, 0, 0);
        /* 71ecd0 jmp 0x71ef9c */
        fl_z = t138 == 0; fl_s = ((int32_t)t138 < 0);
        goto L_71ef9c;
        L_71ec63: COVX(0x71ec63);
        /* 71ec63 cmp ebp, dword ptr [0x1de975c] */
        const uint32_t t139 = ebp;
        const uint32_t t140 = rd32(g + (uint32_t)(0x1de975cu));
        /* 71ec69 je 0x71ec77 */
        if (t139 == t140) {
        fl_z = (uint32_t)t139 == (uint32_t)t140; fl_s = ((int32_t)(uint32_t)(t139 - t140) < 0);
        goto L_71ec77;
        }
        fl_z = (uint32_t)t139 == (uint32_t)t140; fl_s = ((int32_t)(uint32_t)(t139 - t140) < 0);
        goto L_71ec6b;
        L_71ec6b: COVX(0x71ec6b);
        /* 71ec6b cmp ebp, dword ptr [0x1de97e4] */
        const uint32_t t141 = ebp;
        const uint32_t t142 = rd32(g + (uint32_t)(0x1de97e4u));
        /* 71ec71 jne 0x71ef9a */
        if (t141 != t142) {
        fl_z = (uint32_t)t141 == (uint32_t)t142; fl_s = ((int32_t)(uint32_t)(t141 - t142) < 0);
        goto L_71ef9a;
        }
        fl_z = (uint32_t)t141 == (uint32_t)t142; fl_s = ((int32_t)(uint32_t)(t141 - t142) < 0);
        goto L_71ec77;
        L_71ef9a: COVX(0x71ef9a);
        /* 71ef9a fstp st(0) */
        goto L_71ef9c;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_71eaa0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_71eaa0(s, g, SELF, 0); }
void *sub_71eaa0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x71EAA0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_71eaa0(s, g, SELF, 1); else body_71eaa0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_player_calls[0]);
    return memory;
}
static inline __attribute__((always_inline)) void body_42c730(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_42c730: COVX(0x42c730);
        /* 42c730 sub esp, 0x18 */
        const uint32_t t0 = (uint32_t)(esp - 0x18u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 42c733 test dword ptr [0x25f02d8], 0x80000 */
        const uint32_t t2 = (rd32(g + (uint32_t)(0x25f02d8u)) & 0x80000u);
        /* 42c73d je 0x42c753 */
        if (t2 == 0) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_42c753;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_42c73f;
        L_42c753: COVX(0x42c753);
        /* 42c753 mov cl, byte ptr [0x19346dc] */
        ecx = (ecx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x19346dcu)]) & 0xFFu) << 0);
        /* 42c759 test cl, 0x1 */
        const uint32_t t3 = (((ecx >> 0) & 0xFFu) & 0x1u);
        /* 42c75c je 0x42c762 */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int8_t)t3 < 0);
        goto L_42c762;
        }
        fl_z = t3 == 0; fl_s = ((int8_t)t3 < 0);
        goto L_42c75e;
        L_42c73f: COVX(0x42c73f);
        /* 42c73f mov eax, dword ptr [0x1a5580c] */
        eax = rd32(g + (uint32_t)(0x1a5580cu));
        /* 42c744 test eax, eax */
        const uint32_t t4 = (eax & eax);
        /* 42c746 je 0x42c753 */
        if (t4 == 0) {
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_42c753;
        }
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_42c748;
        L_42c762: COVX(0x42c762);
        /* 42c762 mov eax, ebx */
        eax = ebx;
        /* 42c764 xor eax, -0x1 */
        const uint32_t t5 = (uint32_t)(eax ^ 0xffffffffu);
        eax = t5;
        /* 42c766 and eax, 0x1 */
        const uint32_t t6 = (uint32_t)(eax & 0x1u);
        eax = t6;
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_42c769;
        L_42c75e: COVX(0x42c75e);
        /* 42c75e xor eax, eax */
        eax = 0u;
        /* 42c760 jmp 0x42c769 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_42c769;
        L_42c748: COVX(0x42c748);
        /* 42c748 push 0x0 */
        const uint32_t t7 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 42c74a call eax */
        const uint32_t t8 = eax;
        CALLI(t8, 0x42c74cu, 0, 0);
        /* 42c74c add esp, 0x4 */
        const uint32_t t9 = (uint32_t)(esp + 0x4u);
        esp = t9;
        /* 42c74f add esp, 0x18 */
        const uint32_t t10 = (uint32_t)(esp + 0x18u);
        esp = t10;
        /* 42c752 ret  */
        esp += 4;
        goto out;
        L_42c769: COVX(0x42c769);
        /* 42c769 mov edx, dword ptr [0x174b360] */
        edx = rd32(g + (uint32_t)(0x174b360u));
        /* 42c76f push esi */
        const uint32_t t11 = esi;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 42c770 movzx esi, cl */
        esi = ((ecx >> 0) & 0xFFu);
        /* 42c773 mov ecx, dword ptr [0x26702e0] */
        ecx = rd32(g + (uint32_t)(0x26702e0u));
        /* 42c779 push 0x2 */
        const uint32_t t12 = 0x2u;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 42c77b push ecx */
        const uint32_t t13 = ecx;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 42c77c shr esi */
        const uint32_t t14 = (uint32_t)(esi >> 1);
        esi = t14;
        /* 42c77e and esi, 0x1 */
        const uint32_t t15 = (uint32_t)(esi & 0x1u);
        esi = t15;
        /* 42c781 push esi */
        const uint32_t t16 = esi;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 42c782 push 0x0 */
        const uint32_t t17 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 42c784 push eax */
        const uint32_t t18 = eax;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 42c785 xor eax, eax */
        eax = 0u;
        /* 42c787 call 0x41f620 */
        CALL(sub_41f620, 0x41f620u, 0x42c78cu, 0, 0);
        /* 42c78c add esp, 0x14 */
        const uint32_t t19 = (uint32_t)(esp + 0x14u);
        esp = t19;
        /* 42c78f fld dword ptr [0x8af004] */
        const double t20 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42c795 fld1  */
        /* 42c797 test esi, esi */
        const uint32_t t21 = (esi & esi);
        /* 42c799 jne 0x42c7a1 */
        if (t21 != 0) {
        { const double n0_ = 1.0; const double n1_ = t20; x[0] = n0_; x[1] = n1_; }
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_42c7a1;
        }
        { const double n0_ = 1.0; const double n1_ = t20; x[0] = n0_; x[1] = n1_; }
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_42c79b;
        L_42c7a1: COVX(0x42c7a1);
        /* 42c7a1 fxch st(1) */
        /* 42c7a3 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)x[1]);
        /* 42c7a7 fxch st(1) */
        goto L_42c7a9;
        L_42c79b: COVX(0x42c79b);
        /* 42c79b fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)x[0]);
        /* 42c79f jmp 0x42c7a9 */
        goto L_42c7a9;
        L_42c7a9: COVX(0x42c7a9);
        /* 42c7a9 mov eax, dword ptr [0x174b360] */
        eax = rd32(g + (uint32_t)(0x174b360u));
        /* 42c7ae test eax, eax */
        const uint32_t t22 = (eax & eax);
        /* 42c7b0 jne 0x42c7ba */
        if (t22 != 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_42c7ba;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_42c7b2;
        L_42c7ba: COVX(0x42c7ba);
        /* 42c7ba cmp eax, 0x1 */
        const uint32_t t23 = eax;
        const uint32_t t24 = 0x1u;
        /* 42c7bd jne 0x42c7cb */
        if (t23 != t24) {
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_42c7cb;
        }
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_42c7bf;
        L_42c7b2: COVX(0x42c7b2);
        /* 42c7b2 fxch st(1) */
        /* 42c7b4 fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[1]);
        /* 42c7b8 jmp 0x42c7d1 */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_42c7d1;
        L_42c7cb: COVX(0x42c7cb);
        /* 42c7cb fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[0]);
        goto L_42c7cf;
        L_42c7bf: COVX(0x42c7bf);
        /* 42c7bf fld dword ptr [0x165dfd4] */
        const double t25 = (double)ldf(g + (uint32_t)(0x165dfd4u));
        /* 42c7c5 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t25);
        /* 42c7c9 jmp 0x42c7cf */
        goto L_42c7cf;
        L_42c7d1: COVX(0x42c7d1);
        /* 42c7d1 mov al, byte ptr [0x26702e0] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x26702e0u)]) & 0xFFu) << 0);
        /* 42c7d6 test al, 0x1 */
        const uint32_t t26 = (((eax >> 0) & 0xFFu) & 0x1u);
        /* 42c7d8 je 0x42c7e2 */
        if (t26 == 0) {
        fl_z = t26 == 0; fl_s = ((int8_t)t26 < 0);
        goto L_42c7e2;
        }
        fl_z = t26 == 0; fl_s = ((int8_t)t26 < 0);
        goto L_42c7da;
        L_42c7cf: COVX(0x42c7cf);
        /* 42c7cf fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_42c7d1;
        L_42c7e2: COVX(0x42c7e2);
        /* 42c7e2 fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 42c7e6 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_42c7e8;
        L_42c7da: COVX(0x42c7da);
        /* 42c7da fxch st(1) */
        /* 42c7dc fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[1]);
        /* 42c7e0 jmp 0x42c7e8 */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_42c7e8;
        L_42c7e8: COVX(0x42c7e8);
        /* 42c7e8 test al, 0x2 */
        const uint32_t t27 = (((eax >> 0) & 0xFFu) & 0x2u);
        /* 42c7ea je 0x42c7f2 */
        if (t27 == 0) {
        fl_z = t27 == 0; fl_s = ((int8_t)t27 < 0);
        goto L_42c7f2;
        }
        fl_z = t27 == 0; fl_s = ((int8_t)t27 < 0);
        goto L_42c7ec;
        L_42c7f2: COVX(0x42c7f2);
        /* 42c7f2 fxch st(1) */
        /* 42c7f4 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[1]);
        /* 42c7f8 fxch st(1) */
        goto L_42c7fa;
        L_42c7ec: COVX(0x42c7ec);
        /* 42c7ec fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 42c7f0 jmp 0x42c7fa */
        goto L_42c7fa;
        L_42c7fa: COVX(0x42c7fa);
        /* 42c7fa test al, 0x4 */
        const uint32_t t28 = (((eax >> 0) & 0xFFu) & 0x4u);
        /* 42c7fc je 0x42c804 */
        if (t28 == 0) {
        fl_z = t28 == 0; fl_s = ((int8_t)t28 < 0);
        goto L_42c804;
        }
        fl_z = t28 == 0; fl_s = ((int8_t)t28 < 0);
        goto L_42c7fe;
        L_42c804: COVX(0x42c804);
        /* 42c804 fxch st(1) */
        /* 42c806 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[1]);
        /* 42c80a fxch st(1) */
        goto L_42c80c;
        L_42c7fe: COVX(0x42c7fe);
        /* 42c7fe fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 42c802 jmp 0x42c80c */
        goto L_42c80c;
        L_42c80c: COVX(0x42c80c);
        /* 42c80c test al, 0x8 */
        const uint32_t t29 = (((eax >> 0) & 0xFFu) & 0x8u);
        /* 42c80e je 0x42c816 */
        if (t29 == 0) {
        fl_z = t29 == 0; fl_s = ((int8_t)t29 < 0);
        goto L_42c816;
        }
        fl_z = t29 == 0; fl_s = ((int8_t)t29 < 0);
        goto L_42c810;
        L_42c816: COVX(0x42c816);
        /* 42c816 fxch st(1) */
        /* 42c818 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[1]);
        /* 42c81c fxch st(1) */
        goto L_42c81e;
        L_42c810: COVX(0x42c810);
        /* 42c810 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 42c814 jmp 0x42c81e */
        goto L_42c81e;
        L_42c81e: COVX(0x42c81e);
        /* 42c81e fld dword ptr [esp + 0x4] */
        const double t30 = (double)ldf((gp(g, esp) + 0x4));
        /* 42c822 sub esp, 0x8 */
        const uint32_t t31 = (uint32_t)(esp - 0x8u);
        const uint32_t t32 = esp;
        esp = t31;
        /* 42c825 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t30);
        /* 42c829 lea edx, [esp + 0x14] */
        edx = (uint32_t)(esp + 0x14u);
        /* 42c82d mov eax, 0x2 */
        eax = 0x2u;
        /* 42c832 fst dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 42c835 push edx */
        const uint32_t t33 = edx;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 42c836 fld dword ptr [esp + 0x14] */
        const double t34 = (double)ldf((gp(g, esp) + 0x14));
        /* 42c83a sub esp, 0xc */
        const uint32_t t35 = (uint32_t)(esp - 0xcu);
        const uint32_t t36 = esp;
        esp = t35;
        /* 42c83d fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t34);
        /* 42c841 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[0]);
        /* 42c845 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[1]);
        /* 42c848 call 0x4241e0 */
        CALL(sub_4241e0, 0x4241e0u, 0x42c84du, 0, 0);
        /* 42c84d test bl, 0x2 */
        const uint32_t t37 = (((ebx >> 0) & 0xFFu) & 0x2u);
        /* 42c850 jne 0x42c991 */
        if (t37 != 0) {
        fl_z = t37 == 0; fl_s = ((int8_t)t37 < 0);
        goto L_42c991;
        }
        fl_z = t37 == 0; fl_s = ((int8_t)t37 < 0);
        goto L_42c856;
        L_42c991: COVX(0x42c991);
        /* 42c991 mov al, byte ptr [0x26702e0] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x26702e0u)]) & 0xFFu) << 0);
        /* 42c996 test al, 0x1 */
        const uint32_t t38 = (((eax >> 0) & 0xFFu) & 0x1u);
        /* 42c998 je 0x42c9a8 */
        if (t38 == 0) {
        fl_z = t38 == 0; fl_s = ((int8_t)t38 < 0);
        goto L_42c9a8;
        }
        fl_z = t38 == 0; fl_s = ((int8_t)t38 < 0);
        goto L_42c99a;
        L_42c856: COVX(0x42c856);
        /* 42c856 test esi, esi */
        const uint32_t t39 = (esi & esi);
        /* 42c858 jne 0x42c868 */
        if (t39 != 0) {
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_42c868;
        }
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_42c85a;
        L_42c9a8: COVX(0x42c9a8);
        /* 42c9a8 fld dword ptr [0x8af004] */
        const double t40 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42c9ae fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t40);
        /* 42c9b2 fld1  */
        /* 42c9b4 fxch st(1) */
        { const double n0_ = t40; const double n1_ = 1.0; x[0] = n0_; x[1] = n1_; }
        goto L_42c9b6;
        L_42c99a: COVX(0x42c99a);
        /* 42c99a fld1  */
        /* 42c99c fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)1.0);
        /* 42c9a0 fld dword ptr [0x8af004] */
        const double t41 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42c9a6 jmp 0x42c9b6 */
        { const double n0_ = t41; const double n1_ = 1.0; x[0] = n0_; x[1] = n1_; }
        goto L_42c9b6;
        L_42c868: COVX(0x42c868);
        /* 42c868 fld dword ptr [0x8af004] */
        const double t42 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42c86e fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t42);
        /* 42c872 fld1  */
        /* 42c874 fxch st(1) */
        { const double n0_ = t42; const double n1_ = 1.0; x[0] = n0_; x[1] = n1_; }
        goto L_42c876;
        L_42c85a: COVX(0x42c85a);
        /* 42c85a fld1  */
        /* 42c85c fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)1.0);
        /* 42c860 fld dword ptr [0x8af004] */
        const double t43 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42c866 jmp 0x42c876 */
        { const double n0_ = t43; const double n1_ = 1.0; x[0] = n0_; x[1] = n1_; }
        goto L_42c876;
        L_42c9b6: COVX(0x42c9b6);
        /* 42c9b6 test al, 0x2 */
        const uint32_t t44 = (((eax >> 0) & 0xFFu) & 0x2u);
        /* 42c9b8 je 0x42c9c2 */
        if (t44 == 0) {
        fl_z = t44 == 0; fl_s = ((int8_t)t44 < 0);
        goto L_42c9c2;
        }
        fl_z = t44 == 0; fl_s = ((int8_t)t44 < 0);
        goto L_42c9ba;
        L_42c876: COVX(0x42c876);
        /* 42c876 mov al, byte ptr [0x26702e0] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x26702e0u)]) & 0xFFu) << 0);
        /* 42c87b test al, 0x1 */
        const uint32_t t45 = (((eax >> 0) & 0xFFu) & 0x1u);
        /* 42c87d je 0x42c887 */
        if (t45 == 0) {
        fl_z = t45 == 0; fl_s = ((int8_t)t45 < 0);
        goto L_42c887;
        }
        fl_z = t45 == 0; fl_s = ((int8_t)t45 < 0);
        goto L_42c87f;
        L_42c9c2: COVX(0x42c9c2);
        /* 42c9c2 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 42c9c6 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_42c9c8;
        L_42c9ba: COVX(0x42c9ba);
        /* 42c9ba fxch st(1) */
        /* 42c9bc fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[1]);
        /* 42c9c0 jmp 0x42c9c8 */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_42c9c8;
        L_42c887: COVX(0x42c887);
        /* 42c887 fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 42c88b fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_42c88d;
        L_42c87f: COVX(0x42c87f);
        /* 42c87f fxch st(1) */
        /* 42c881 fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[1]);
        /* 42c885 jmp 0x42c88d */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_42c88d;
        L_42c9c8: COVX(0x42c9c8);
        /* 42c9c8 test al, 0x4 */
        const uint32_t t46 = (((eax >> 0) & 0xFFu) & 0x4u);
        /* 42c9ca je 0x42c9d2 */
        if (t46 == 0) {
        fl_z = t46 == 0; fl_s = ((int8_t)t46 < 0);
        goto L_42c9d2;
        }
        fl_z = t46 == 0; fl_s = ((int8_t)t46 < 0);
        goto L_42c9cc;
        L_42c88d: COVX(0x42c88d);
        /* 42c88d test al, 0x2 */
        const uint32_t t47 = (((eax >> 0) & 0xFFu) & 0x2u);
        /* 42c88f je 0x42c897 */
        if (t47 == 0) {
        fl_z = t47 == 0; fl_s = ((int8_t)t47 < 0);
        goto L_42c897;
        }
        fl_z = t47 == 0; fl_s = ((int8_t)t47 < 0);
        goto L_42c891;
        L_42c9d2: COVX(0x42c9d2);
        /* 42c9d2 fxch st(1) */
        /* 42c9d4 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[1]);
        /* 42c9d8 fxch st(1) */
        goto L_42c9da;
        L_42c9cc: COVX(0x42c9cc);
        /* 42c9cc fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 42c9d0 jmp 0x42c9da */
        goto L_42c9da;
        L_42c897: COVX(0x42c897);
        /* 42c897 fxch st(1) */
        /* 42c899 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[1]);
        /* 42c89d fxch st(1) */
        goto L_42c89f;
        L_42c891: COVX(0x42c891);
        /* 42c891 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 42c895 jmp 0x42c89f */
        goto L_42c89f;
        L_42c9da: COVX(0x42c9da);
        /* 42c9da test al, 0x8 */
        const uint32_t t48 = (((eax >> 0) & 0xFFu) & 0x8u);
        /* 42c9dc je 0x42c9e4 */
        if (t48 == 0) {
        fl_z = t48 == 0; fl_s = ((int8_t)t48 < 0);
        goto L_42c9e4;
        }
        fl_z = t48 == 0; fl_s = ((int8_t)t48 < 0);
        goto L_42c9de;
        L_42c89f: COVX(0x42c89f);
        /* 42c89f test al, 0x4 */
        const uint32_t t49 = (((eax >> 0) & 0xFFu) & 0x4u);
        /* 42c8a1 je 0x42c8a9 */
        if (t49 == 0) {
        fl_z = t49 == 0; fl_s = ((int8_t)t49 < 0);
        goto L_42c8a9;
        }
        fl_z = t49 == 0; fl_s = ((int8_t)t49 < 0);
        goto L_42c8a3;
        L_42c9e4: COVX(0x42c9e4);
        /* 42c9e4 fxch st(1) */
        /* 42c9e6 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[1]);
        /* 42c9ea fxch st(1) */
        goto L_42c9ec;
        L_42c9de: COVX(0x42c9de);
        /* 42c9de fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 42c9e2 jmp 0x42c9ec */
        goto L_42c9ec;
        L_42c8a9: COVX(0x42c8a9);
        /* 42c8a9 fxch st(1) */
        /* 42c8ab fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[1]);
        /* 42c8af fxch st(1) */
        goto L_42c8b1;
        L_42c8a3: COVX(0x42c8a3);
        /* 42c8a3 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 42c8a7 jmp 0x42c8b1 */
        goto L_42c8b1;
        L_42c9ec: COVX(0x42c9ec);
        /* 42c9ec sub esp, 0x8 */
        const uint32_t t50 = (uint32_t)(esp - 0x8u);
        const uint32_t t51 = esp;
        esp = t50;
        /* 42c9ef fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[0]);
        /* 42c9f3 lea edx, [esp + 0x14] */
        edx = (uint32_t)(esp + 0x14u);
        /* 42c9f7 fxch st(1) */
        /* 42c9f9 mov eax, 0x1 */
        eax = 0x1u;
        /* 42c9fe fst dword ptr [esp] */
        stf(gp(g, esp), (float)x[1]);
        /* 42ca01 push edx */
        const uint32_t t52 = edx;
        esp -= 4; wr32(gp(g, esp), t52);
        /* 42ca02 sub esp, 0xc */
        const uint32_t t53 = (uint32_t)(esp - 0xcu);
        const uint32_t t54 = esp;
        esp = t53;
        /* 42ca05 fxch st(1) */
        /* 42ca07 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)x[0]);
        /* 42ca0b fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[0]);
        /* 42ca0f fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[1]);
        /* 42ca12 call 0x4241e0 */
        CALL(sub_4241e0, 0x4241e0u, 0x42ca17u, 0, 0);
        /* 42ca17 pop esi */
        const uint32_t t55 = rd32(gp(g, esp));
        esp += 4;
        esi = t55;
        /* 42ca18 add esp, 0x18 */
        const uint32_t t56 = (uint32_t)(esp + 0x18u);
        esp = t56;
        /* 42ca1b ret  */
        esp += 4;
        goto out;
        L_42c8b1: COVX(0x42c8b1);
        /* 42c8b1 test al, 0x8 */
        const uint32_t t57 = (((eax >> 0) & 0xFFu) & 0x8u);
        /* 42c8b3 je 0x42c8bb */
        if (t57 == 0) {
        fl_z = t57 == 0; fl_s = ((int8_t)t57 < 0);
        goto L_42c8bb;
        }
        fl_z = t57 == 0; fl_s = ((int8_t)t57 < 0);
        goto L_42c8b5;
        L_42c8bb: COVX(0x42c8bb);
        /* 42c8bb fxch st(1) */
        /* 42c8bd fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[1]);
        /* 42c8c1 fxch st(1) */
        goto L_42c8c3;
        L_42c8b5: COVX(0x42c8b5);
        /* 42c8b5 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 42c8b9 jmp 0x42c8c3 */
        goto L_42c8c3;
        L_42c8c3: COVX(0x42c8c3);
        /* 42c8c3 sub esp, 0x8 */
        const uint32_t t58 = (uint32_t)(esp - 0x8u);
        const uint32_t t59 = esp;
        esp = t58;
        /* 42c8c6 fxch st(1) */
        /* 42c8c8 fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[1]);
        /* 42c8cc lea eax, [esp + 0x14] */
        eax = (uint32_t)(esp + 0x14u);
        /* 42c8d0 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[1]);
        /* 42c8d3 push eax */
        const uint32_t t60 = eax;
        esp -= 4; wr32(gp(g, esp), t60);
        /* 42c8d4 fld dword ptr [esp + 0x14] */
        const double t61 = (double)ldf((gp(g, esp) + 0x14));
        /* 42c8d8 sub esp, 0xc */
        const uint32_t t62 = (uint32_t)(esp - 0xcu);
        const uint32_t t63 = esp;
        esp = t62;
        /* 42c8db fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t61);
        /* 42c8df mov eax, 0x1 */
        eax = 0x1u;
        /* 42c8e4 fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[0]);
        /* 42c8e8 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 42c8eb call 0x4241e0 */
        CALL(sub_4241e0, 0x4241e0u, 0x42c8f0u, 0, 0);
        /* 42c8f0 test esi, esi */
        const uint32_t t64 = (esi & esi);
        /* 42c8f2 jne 0x42c902 */
        if (t64 != 0) {
        fl_z = t64 == 0; fl_s = ((int32_t)t64 < 0);
        goto L_42c902;
        }
        fl_z = t64 == 0; fl_s = ((int32_t)t64 < 0);
        goto L_42c8f4;
        L_42c902: COVX(0x42c902);
        /* 42c902 fld dword ptr [0x8af004] */
        const double t65 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42c908 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t65);
        /* 42c90c fld1  */
        /* 42c90e fxch st(1) */
        { const double n0_ = t65; const double n1_ = 1.0; x[0] = n0_; x[1] = n1_; }
        goto L_42c910;
        L_42c8f4: COVX(0x42c8f4);
        /* 42c8f4 fld1  */
        /* 42c8f6 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)1.0);
        /* 42c8fa fld dword ptr [0x8af004] */
        const double t66 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42c900 jmp 0x42c910 */
        { const double n0_ = t66; const double n1_ = 1.0; x[0] = n0_; x[1] = n1_; }
        goto L_42c910;
        L_42c910: COVX(0x42c910);
        /* 42c910 mov al, byte ptr [0x26702e0] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x26702e0u)]) & 0xFFu) << 0);
        /* 42c915 test al, 0x1 */
        const uint32_t t67 = (((eax >> 0) & 0xFFu) & 0x1u);
        /* 42c917 je 0x42c921 */
        if (t67 == 0) {
        fl_z = t67 == 0; fl_s = ((int8_t)t67 < 0);
        goto L_42c921;
        }
        fl_z = t67 == 0; fl_s = ((int8_t)t67 < 0);
        goto L_42c919;
        L_42c921: COVX(0x42c921);
        /* 42c921 fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 42c925 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_42c927;
        L_42c919: COVX(0x42c919);
        /* 42c919 fxch st(1) */
        /* 42c91b fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[1]);
        /* 42c91f jmp 0x42c927 */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_42c927;
        L_42c927: COVX(0x42c927);
        /* 42c927 test al, 0x2 */
        const uint32_t t68 = (((eax >> 0) & 0xFFu) & 0x2u);
        /* 42c929 je 0x42c931 */
        if (t68 == 0) {
        fl_z = t68 == 0; fl_s = ((int8_t)t68 < 0);
        goto L_42c931;
        }
        fl_z = t68 == 0; fl_s = ((int8_t)t68 < 0);
        goto L_42c92b;
        L_42c931: COVX(0x42c931);
        /* 42c931 fxch st(1) */
        /* 42c933 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[1]);
        /* 42c937 fxch st(1) */
        goto L_42c939;
        L_42c92b: COVX(0x42c92b);
        /* 42c92b fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 42c92f jmp 0x42c939 */
        goto L_42c939;
        L_42c939: COVX(0x42c939);
        /* 42c939 test al, 0x4 */
        const uint32_t t69 = (((eax >> 0) & 0xFFu) & 0x4u);
        /* 42c93b je 0x42c943 */
        if (t69 == 0) {
        fl_z = t69 == 0; fl_s = ((int8_t)t69 < 0);
        goto L_42c943;
        }
        fl_z = t69 == 0; fl_s = ((int8_t)t69 < 0);
        goto L_42c93d;
        L_42c943: COVX(0x42c943);
        /* 42c943 fxch st(1) */
        /* 42c945 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[1]);
        /* 42c949 fxch st(1) */
        goto L_42c94b;
        L_42c93d: COVX(0x42c93d);
        /* 42c93d fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 42c941 jmp 0x42c94b */
        goto L_42c94b;
        L_42c94b: COVX(0x42c94b);
        /* 42c94b test al, 0x8 */
        const uint32_t t70 = (((eax >> 0) & 0xFFu) & 0x8u);
        /* 42c94d je 0x42c955 */
        if (t70 == 0) {
        fl_z = t70 == 0; fl_s = ((int8_t)t70 < 0);
        goto L_42c955;
        }
        fl_z = t70 == 0; fl_s = ((int8_t)t70 < 0);
        goto L_42c94f;
        L_42c955: COVX(0x42c955);
        /* 42c955 fxch st(1) */
        /* 42c957 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[1]);
        /* 42c95b fxch st(1) */
        goto L_42c95d;
        L_42c94f: COVX(0x42c94f);
        /* 42c94f fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 42c953 jmp 0x42c95d */
        goto L_42c95d;
        L_42c95d: COVX(0x42c95d);
        /* 42c95d sub esp, 0x8 */
        const uint32_t t71 = (uint32_t)(esp - 0x8u);
        const uint32_t t72 = esp;
        esp = t71;
        /* 42c960 fxch st(1) */
        /* 42c962 fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[1]);
        /* 42c966 lea ecx, [esp + 0x14] */
        ecx = (uint32_t)(esp + 0x14u);
        /* 42c96a fst dword ptr [esp] */
        stf(gp(g, esp), (float)x[1]);
        /* 42c96d push ecx */
        const uint32_t t73 = ecx;
        esp -= 4; wr32(gp(g, esp), t73);
        /* 42c96e fld dword ptr [esp + 0x14] */
        const double t74 = (double)ldf((gp(g, esp) + 0x14));
        /* 42c972 sub esp, 0xc */
        const uint32_t t75 = (uint32_t)(esp - 0xcu);
        const uint32_t t76 = esp;
        esp = t75;
        /* 42c975 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t74);
        /* 42c979 mov eax, 0x3 */
        eax = 0x3u;
        /* 42c97e fxch st(1) */
        /* 42c980 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[0]);
        /* 42c984 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[1]);
        /* 42c987 call 0x4241e0 */
        CALL(sub_4241e0, 0x4241e0u, 0x42c98cu, 0, 0);
        /* 42c98c pop esi */
        const uint32_t t77 = rd32(gp(g, esp));
        esp += 4;
        esi = t77;
        /* 42c98d add esp, 0x18 */
        const uint32_t t78 = (uint32_t)(esp + 0x18u);
        esp = t78;
        /* 42c990 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_42c730_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_42c730(s, g, SELF, 0); }
void *sub_42c730(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42C730U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_42c730(s, g, SELF, 1); else body_42c730_pc53(s, g, SELF);
    NCOUNT(sa2v_native_player_calls[1]);
    return memory;
}
static inline __attribute__((always_inline)) void body_42c3f0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_42c3f0: COVX(0x42c3f0);
        /* 42c3f0 sub esp, 0x10 */
        const uint32_t t0 = (uint32_t)(esp - 0x10u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 42c3f3 test byte ptr [esp + 0x14], 0x1 */
        const uint32_t t2 = ((uint32_t)g[(uint32_t)(esp + 0x14u)] & 0x1u);
        /* 42c3f8 je 0x42c4c6 */
        if (t2 == 0) {
        fl_z = t2 == 0; fl_s = ((int8_t)t2 < 0);
        goto L_42c4c6;
        }
        fl_z = t2 == 0; fl_s = ((int8_t)t2 < 0);
        goto L_42c3fe;
        L_42c4c6: COVX(0x42c4c6);
        /* 42c4c6 add esp, 0x10 */
        const uint32_t t3 = (uint32_t)(esp + 0x10u);
        esp = t3;
        /* 42c4c9 ret  */
        esp += 4;
        goto out;
        L_42c3fe: COVX(0x42c3fe);
        /* 42c3fe movzx eax, word ptr [ecx] */
        eax = rd16z(gp(g, ecx));
        /* 42c401 movzx ecx, word ptr [ecx + 0x2] */
        ecx = rd16z((gp(g, ecx) + 0x2));
        /* 42c405 mov edx, ecx */
        edx = ecx;
        /* 42c407 mov byte ptr [esp + 0x14], cl */
        g[(uint32_t)(esp + 0x14u)] = (u8)(((ecx >> 0) & 0xFFu));
        /* 42c40b mov ecx, eax */
        ecx = eax;
        /* 42c40d mov byte ptr [esp + 0x16], al */
        g[(uint32_t)(esp + 0x16u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 42c411 mov al, byte ptr [0x25f02d8] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x25f02d8u)]) & 0xFFu) << 0);
        /* 42c416 sar edx, 0x8 */
        const uint32_t t4 = (uint32_t)((int32_t)edx >> 8);
        edx = t4;
        /* 42c419 sar ecx, 0x8 */
        const uint32_t t5 = (uint32_t)((int32_t)ecx >> 8);
        ecx = t5;
        /* 42c41c mov byte ptr [esp + 0x17], dl */
        g[(uint32_t)(esp + 0x17u)] = (u8)(((edx >> 0) & 0xFFu));
        /* 42c420 mov byte ptr [esp + 0x15], cl */
        g[(uint32_t)(esp + 0x15u)] = (u8)(((ecx >> 0) & 0xFFu));
        /* 42c424 test al, 0x10 */
        const uint32_t t6 = (((eax >> 0) & 0xFFu) & 0x10u);
        /* 42c426 je 0x42c44b */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int8_t)t6 < 0);
        goto L_42c44b;
        }
        fl_z = t6 == 0; fl_s = ((int8_t)t6 < 0);
        goto L_42c428;
        L_42c44b: COVX(0x42c44b);
        /* 42c44b test al, 0x20 */
        const uint32_t t7 = (((eax >> 0) & 0xFFu) & 0x20u);
        /* 42c44d je 0x42c4b1 */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int8_t)t7 < 0);
        goto L_42c4b1;
        }
        fl_z = t7 == 0; fl_s = ((int8_t)t7 < 0);
        goto L_42c44f;
        L_42c428: COVX(0x42c428);
        /* 42c428 lea edx, [esp + 0x14] */
        edx = (uint32_t)(esp + 0x14u);
        /* 42c42c mov ecx, 0x25effd0 */
        ecx = 0x25effd0u;
        /* 42c431 call 0x42da00 */
        CALL(sub_42da00, 0x42da00u, 0x42c436u, 0, 0);
        /* 42c436 mov edx, dword ptr [esp + 0x14] */
        edx = rd32((gp(g, esp) + 0x14));
        /* 42c43a add esp, 0x10 */
        const uint32_t t8 = (uint32_t)(esp + 0x10u);
        esp = t8;
        /* 42c43d mov dword ptr [esp + 0x4], edx */
        wr32((gp(g, esp) + 0x4), edx);
        /* 42c441 mov eax, 0x4 */
        eax = 0x4u;
        /* 42c446 jmp 0x41f4e0 */
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_41f4e0;
        L_42c4b1: COVX(0x42c4b1);
        /* 42c4b1 mov ecx, dword ptr [esp + 0x14] */
        ecx = rd32((gp(g, esp) + 0x14));
        /* 42c4b5 add esp, 0x10 */
        const uint32_t t9 = (uint32_t)(esp + 0x10u);
        esp = t9;
        /* 42c4b8 mov dword ptr [esp + 0x4], ecx */
        wr32((gp(g, esp) + 0x4), ecx);
        /* 42c4bc mov eax, 0x4 */
        eax = 0x4u;
        /* 42c4c1 jmp 0x41f4e0 */
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_41f4e0;
        L_42c44f: COVX(0x42c44f);
        /* 42c44f lea eax, [esp] */
        eax = (uint32_t)(esp);
        /* 42c452 lea ecx, [esp + 0x14] */
        ecx = (uint32_t)(esp + 0x14u);
        /* 42c456 call 0x42db70 */
        CALL(sub_42db70, 0x42db70u, 0x42c45bu, 0, 0);
        /* 42c45b fld dword ptr [0x25effd0] */
        const double t10 = (double)ldf(g + (uint32_t)(0x25effd0u));
        /* 42c461 fadd dword ptr [esp] */
        const double t11 = R(t10 + (double)ldf(gp(g, esp)));
        /* 42c464 lea edx, [esp + 0x14] */
        edx = (uint32_t)(esp + 0x14u);
        /* 42c468 mov ecx, eax */
        ecx = eax;
        /* 42c46a fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t11);
        /* 42c46d fld dword ptr [0x25effd4] */
        const double t12 = (double)ldf(g + (uint32_t)(0x25effd4u));
        /* 42c473 fadd dword ptr [esp + 0x4] */
        const double t13 = R(t12 + (double)ldf((gp(g, esp) + 0x4)));
        /* 42c477 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t13);
        /* 42c47b fld dword ptr [0x25effd8] */
        const double t14 = (double)ldf(g + (uint32_t)(0x25effd8u));
        /* 42c481 fadd dword ptr [esp + 0x8] */
        const double t15 = R(t14 + (double)ldf((gp(g, esp) + 0x8)));
        /* 42c485 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t15);
        /* 42c489 fld dword ptr [0x25effdc] */
        const double t16 = (double)ldf(g + (uint32_t)(0x25effdcu));
        /* 42c48f fadd dword ptr [esp + 0xc] */
        const double t17 = R(t16 + (double)ldf((gp(g, esp) + 0xc)));
        /* 42c493 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t17);
        /* 42c497 call 0x42da00 */
        CALL(sub_42da00, 0x42da00u, 0x42c49cu, 0, 0);
        /* 42c49c mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 42c4a0 add esp, 0x10 */
        const uint32_t t18 = (uint32_t)(esp + 0x10u);
        esp = t18;
        /* 42c4a3 mov dword ptr [esp + 0x4], eax */
        wr32((gp(g, esp) + 0x4), eax);
        /* 42c4a7 mov eax, 0x4 */
        eax = 0x4u;
        /* 42c4ac jmp 0x41f4e0 */
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_41f4e0;
        L_41f4e0: COVX(0x41f4e0);
        /* 41f4e0 push ebp */
        const uint32_t t19 = ebp;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 41f4e1 mov ebp, esp */
        ebp = esp;
        /* 41f4e3 and esp, -0x8 */
        const uint32_t t20 = (uint32_t)(esp & 0xfffffff8u);
        esp = t20;
        /* 41f4e6 sub esp, 0x24 */
        const uint32_t t21 = (uint32_t)(esp - 0x24u);
        const uint32_t t22 = esp;
        esp = t21;
        /* 41f4e9 mov ecx, dword ptr [0x1a557bc] */
        ecx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 41f4ef push ebx */
        const uint32_t t23 = ebx;
        esp -= 4; wr32(gp(g, esp), t23);
        /* 41f4f0 push esi */
        const uint32_t t24 = esi;
        esp -= 4; wr32(gp(g, esp), t24);
        /* 41f4f1 push edi */
        const uint32_t t25 = edi;
        esp -= 4; wr32(gp(g, esp), t25);
        /* 41f4f2 mov edi, eax */
        edi = eax;
        /* 41f4f4 shl eax, 0x4 */
        const uint32_t t26 = (uint32_t)(eax << 4);
        eax = t26;
        /* 41f4f7 mov edx, dword ptr [eax + ecx + 0x308] */
        edx = rd32(g + (uint32_t)(eax + ecx + 0x308u));
        /* 41f4fe mov esi, dword ptr [eax + ecx + 0x314] */
        esi = rd32(g + (uint32_t)(eax + ecx + 0x314u));
        /* 41f505 lea eax, [eax + ecx + 0x308] */
        eax = (uint32_t)(eax + ecx + 0x308u);
        /* 41f50c mov ecx, dword ptr [eax + 0x4] */
        ecx = rd32((gp(g, eax) + 0x4));
        /* 41f50f mov dword ptr [esp + 0x10], edx */
        wr32((gp(g, esp) + 0x10), edx);
        /* 41f513 mov edx, dword ptr [eax + 0x8] */
        edx = rd32((gp(g, eax) + 0x8));
        /* 41f516 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 41f519 push eax */
        const uint32_t t27 = eax;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 41f51a lea eax, [esp + 0x24] */
        eax = (uint32_t)(esp + 0x24u);
        /* 41f51e mov dword ptr [esp + 0x18], ecx */
        wr32((gp(g, esp) + 0x18), ecx);
        /* 41f522 mov dword ptr [esp + 0x1c], edx */
        wr32((gp(g, esp) + 0x1c), edx);
        /* 41f526 call 0x41ae60 */
        CALL(sub_41ae60, 0x41ae60u, 0x41f52bu, 0, 0);
        /* 41f52b add esp, 0x4 */
        const uint32_t t28 = (uint32_t)(esp + 0x4u);
        esp = t28;
        /* 41f52e cmp edi, 0x1 */
        const uint32_t t29 = edi;
        const uint32_t t30 = 0x1u;
        /* 41f531 je 0x41f549 */
        if (t29 == t30) {
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_41f549;
        }
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_41f533;
        L_41f549: COVX(0x41f549);
        /* 41f549 fld dword ptr [esp + 0x20] */
        const double t31 = (double)ldf((gp(g, esp) + 0x20));
        /* 41f54d fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t31);
        /* 41f551 fld dword ptr [esp + 0x24] */
        const double t32 = (double)ldf((gp(g, esp) + 0x24));
        /* 41f555 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t32);
        /* 41f559 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 41f55d fld dword ptr [esp + 0x28] */
        const double t33 = (double)ldf((gp(g, esp) + 0x28));
        /* 41f561 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t33);
        /* 41f565 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        goto L_41f569;
        L_41f533: COVX(0x41f533);
        /* 41f533 mov ecx, dword ptr [esp + 0x20] */
        ecx = rd32((gp(g, esp) + 0x20));
        /* 41f537 mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        /* 41f53b mov esi, dword ptr [esp + 0x2c] */
        esi = rd32((gp(g, esp) + 0x2c));
        /* 41f53f mov dword ptr [esp + 0x10], ecx */
        wr32((gp(g, esp) + 0x10), ecx);
        /* 41f543 mov ecx, dword ptr [esp + 0x28] */
        ecx = rd32((gp(g, esp) + 0x28));
        /* 41f547 jmp 0x41f569 */
        goto L_41f569;
        L_41f569: COVX(0x41f569);
        /* 41f569 xor edx, edx */
        edx = 0u;
        /* 41f56b cmp edi, 0x1 */
        const uint32_t t34 = edi;
        const uint32_t t35 = 0x1u;
        /* 41f56e jne 0x41f572 */
        if (t34 != t35) {
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_41f572;
        }
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_41f570;
        L_41f572: COVX(0x41f572);
        /* 41f572 mov edi, dword ptr [0x1a557bc] */
        edi = rd32(g + (uint32_t)(0x1a557bcu));
        /* 41f578 mov eax, edx */
        eax = edx;
        /* 41f57a shl eax, 0x4 */
        const uint32_t t36 = (uint32_t)(eax << 4);
        eax = t36;
        /* 41f57d lea eax, [eax + edi + 0x308] */
        eax = (uint32_t)(eax + edi + 0x308u);
        /* 41f584 mov edi, dword ptr [esp + 0x10] */
        edi = rd32((gp(g, esp) + 0x10));
        /* 41f588 mov dword ptr [eax], edi */
        wr32(gp(g, eax), edi);
        /* 41f58a mov dword ptr [eax + 0x4], ebx */
        wr32((gp(g, eax) + 0x4), ebx);
        /* 41f58d mov dword ptr [eax + 0x8], ecx */
        wr32((gp(g, eax) + 0x8), ecx);
        /* 41f590 mov ecx, dword ptr [0x1a557c0] */
        ecx = rd32(g + (uint32_t)(0x1a557c0u));
        /* 41f596 push eax */
        const uint32_t t37 = eax;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 41f597 add edx, 0x42 */
        const uint32_t t38 = (uint32_t)(edx + 0x42u);
        edx = t38;
        /* 41f59a mov dword ptr [eax + 0xc], esi */
        wr32((gp(g, eax) + 0xc), esi);
        /* 41f59d mov esi, dword ptr [ecx] */
        esi = rd32(gp(g, ecx));
        /* 41f59f push edx */
        const uint32_t t39 = edx;
        esp -= 4; wr32(gp(g, esp), t39);
        /* 41f5a0 mov edx, dword ptr [esi + 0xf4] */
        edx = rd32((gp(g, esi) + 0xf4));
        /* 41f5a6 push 0x0 */
        const uint32_t t40 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t40);
        /* 41f5a8 call edx */
        const uint32_t t41 = edx;
        CALLI(t41, 0x41f5aau, 0, 0);
        /* 41f5aa pop edi */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        edi = t42;
        /* 41f5ab pop esi */
        const uint32_t t43 = rd32(gp(g, esp));
        esp += 4;
        esi = t43;
        /* 41f5ac pop ebx */
        const uint32_t t44 = rd32(gp(g, esp));
        esp += 4;
        ebx = t44;
        /* 41f5ad mov esp, ebp */
        esp = ebp;
        /* 41f5af pop ebp */
        const uint32_t t45 = rd32(gp(g, esp));
        esp += 4;
        ebp = t45;
        /* 41f5b0 ret  */
        esp += 4;
        goto out;
        L_41f570: COVX(0x41f570);
        /* 41f570 mov edx, edi */
        edx = edi;
        goto L_41f572;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_42c3f0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_42c3f0(s, g, SELF, 0); }
void *sub_42c3f0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42C3F0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_42c3f0(s, g, SELF, 1); else body_42c3f0_pc53(s, g, SELF);
    NCOUNT(sa2v_native_player_calls[2]);
    return memory;
}
static inline __attribute__((always_inline)) void body_427750(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_427750: COVX(0x427750);
        /* 427750 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 427755 sub esp, 0x30 */
        const uint32_t t0 = (uint32_t)(esp - 0x30u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 427758 test eax, eax */
        const uint32_t t2 = (eax & eax);
        /* 42775a je 0x4277a7 */
        if (t2 == 0) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_4277a7;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_42775c;
        L_4277a7: COVX(0x4277a7);
        /* 4277a7 add esp, 0x30 */
        const uint32_t t3 = (uint32_t)(esp + 0x30u);
        esp = t3;
        /* 4277aa ret  */
        esp += 4;
        goto out;
        L_42775c: COVX(0x42775c);
        /* 42775c fld dword ptr [esp + 0x34] */
        const double t4 = (double)ldf((gp(g, esp) + 0x34));
        /* 427760 mov edx, eax */
        edx = eax;
        /* 427762 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t4);
        /* 427765 lea ecx, [esp] */
        ecx = (uint32_t)(esp);
        /* 427768 fld dword ptr [0x8af004] */
        const double t5 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42776e fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t5);
        /* 427772 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t5);
        /* 427776 fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t5);
        /* 42777a fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t5);
        /* 42777e fld dword ptr [esp + 0x38] */
        const double t6 = (double)ldf((gp(g, esp) + 0x38));
        /* 427782 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t6);
        /* 427786 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t5);
        /* 42778a fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t5);
        /* 42778e fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t5);
        /* 427792 fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t5);
        /* 427796 fld dword ptr [esp + 0x3c] */
        const double t7 = (double)ldf((gp(g, esp) + 0x3c));
        /* 42779a fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t7);
        /* 42779e fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t5);
        /* 4277a2 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x4277a7u, 0, 0);
        goto L_4277a7;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_427750_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_427750(s, g, SELF, 0); }
void *sub_427750(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x427750U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_427750(s, g, SELF, 1); else body_427750_pc53(s, g, SELF);
    NCOUNT(sa2v_native_player_calls[3]);
    return memory;
}
static inline __attribute__((always_inline)) void body_781a20(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_781a20: COVX(0x781a20);
        /* 781a20 sub esp, 0x38 */
        const uint32_t t0 = (uint32_t)(esp - 0x38u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 781a23 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 781a24 lea eax, [esp + 0x1c] */
        eax = (uint32_t)(esp + 0x1cu);
        /* 781a28 push eax */
        const uint32_t t3 = eax;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 781a29 lea ecx, [esp + 0x14] */
        ecx = (uint32_t)(esp + 0x14u);
        /* 781a2d push ecx */
        const uint32_t t4 = ecx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 781a2e lea eax, [esp + 0x30] */
        eax = (uint32_t)(esp + 0x30u);
        /* 781a32 lea ecx, [esp + 0xc] */
        ecx = (uint32_t)(esp + 0xcu);
        /* 781a36 call 0x781b10 */
        CALL(sub_781b10, 0x781b10u, 0x781a3bu, 0, 0);
        /* 781a3b fld dword ptr [esp + 0x20] */
        const double t5 = (double)ldf((gp(g, esp) + 0x20));
        /* 781a3f mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 781a45 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t5);
        /* 781a49 fld dword ptr [esp + 0x1c] */
        const double t6 = (double)ldf((gp(g, esp) + 0x1c));
        /* 781a4d mov ecx, eax */
        ecx = eax;
        /* 781a4f fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t6);
        /* 781a52 push ecx */
        const uint32_t t7 = ecx;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 781a53 fld dword ptr [esp + 0x1c] */
        const double t8 = (double)ldf((gp(g, esp) + 0x1c));
        /* 781a57 mov eax, ebx */
        eax = ebx;
        /* 781a59 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t8);
        /* 781a5c call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x781a61u, 0, 0);
        /* 781a61 mov eax, ecx */
        eax = ecx;
        /* 781a63 add esp, 0xc */
        const uint32_t t9 = (uint32_t)(esp + 0xcu);
        esp = t9;
        /* 781a66 sub eax, 0x0 */
        const uint32_t t10 = (uint32_t)(eax - 0x0u);
        const uint32_t t11 = eax;
        eax = t10;
        /* 781a69 je 0x781aad */
        if (t10 == 0) {
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_781aad;
        }
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_781a6b;
        L_781aad: COVX(0x781aad);
        /* 781aad mov eax, dword ptr [esp + 0xc] */
        eax = rd32((gp(g, esp) + 0xc));
        /* 781ab1 test eax, eax */
        const uint32_t t12 = (eax & eax);
        /* 781ab3 je 0x781abe */
        if (t12 == 0) {
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_781abe;
        }
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_781ab5;
        L_781a6b: COVX(0x781a6b);
        /* 781a6b sub eax, 0x1 */
        const uint32_t t13 = (uint32_t)(eax - 0x1u);
        const uint32_t t14 = eax;
        eax = t13;
        /* 781a6e je 0x781a7b */
        if (t13 == 0) {
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_781a7b;
        }
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_781a70;
        L_781abe: COVX(0x781abe);
        /* 781abe mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 781ac2 test eax, eax */
        const uint32_t t15 = (eax & eax);
        /* 781ac4 je 0x781acf */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_781acf;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_781ac6;
        L_781ab5: COVX(0x781ab5);
        /* 781ab5 push eax */
        const uint32_t t16 = eax;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 781ab6 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x781abbu, 0, 0);
        /* 781abb add esp, 0x4 */
        const uint32_t t17 = (uint32_t)(esp + 0x4u);
        esp = t17;
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_781abe;
        L_781a7b: COVX(0x781a7b);
        /* 781a7b mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 781a7f test eax, eax */
        const uint32_t t18 = (eax & eax);
        /* 781a81 je 0x781a8c */
        if (t18 == 0) {
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_781a8c;
        }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_781a83;
        L_781a70: COVX(0x781a70);
        /* 781a70 lea eax, [esp + 0x28] */
        eax = (uint32_t)(esp + 0x28u);
        /* 781a74 call 0x784b50 */
        CALL(sub_784b50, 0x784b50u, 0x781a79u, 0, 0);
        /* 781a79 jmp 0x781ae0 */
        goto L_781ae0;
        L_781acf: COVX(0x781acf);
        /* 781acf mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 781ad3 test eax, eax */
        const uint32_t t19 = (eax & eax);
        /* 781ad5 je 0x781ae0 */
        if (t19 == 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_781ae0;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_781ad7;
        L_781ac6: COVX(0x781ac6);
        /* 781ac6 push eax */
        const uint32_t t20 = eax;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 781ac7 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x781accu, 0, 0);
        /* 781acc add esp, 0x4 */
        const uint32_t t21 = (uint32_t)(esp + 0x4u);
        esp = t21;
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_781acf;
        L_781a8c: COVX(0x781a8c);
        /* 781a8c mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 781a90 test eax, eax */
        const uint32_t t22 = (eax & eax);
        /* 781a92 je 0x781a9d */
        if (t22 == 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_781a9d;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_781a94;
        L_781a83: COVX(0x781a83);
        /* 781a83 push eax */
        const uint32_t t23 = eax;
        esp -= 4; wr32(gp(g, esp), t23);
        /* 781a84 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x781a89u, 0, 0);
        /* 781a89 add esp, 0x4 */
        const uint32_t t24 = (uint32_t)(esp + 0x4u);
        esp = t24;
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_781a8c;
        L_781ae0: COVX(0x781ae0);
        /* 781ae0 fld dword ptr [esp + 0x24] */
        const double t25 = (double)ldf((gp(g, esp) + 0x24));
        /* 781ae4 sub esp, 0xc */
        const uint32_t t26 = (uint32_t)(esp - 0xcu);
        const uint32_t t27 = esp;
        esp = t26;
        /* 781ae7 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t25);
        /* 781aeb fld dword ptr [esp + 0x2c] */
        const double t28 = (double)ldf((gp(g, esp) + 0x2c));
        /* 781aef fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t28);
        /* 781af3 fld dword ptr [esp + 0x28] */
        const double t29 = (double)ldf((gp(g, esp) + 0x28));
        /* 781af7 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t29);
        /* 781afa call 0x427750 */
        CALL(sub_427750, 0x427750u, 0x781affu, 0, 0);
        /* 781aff add esp, 0xc */
        const uint32_t t30 = (uint32_t)(esp + 0xcu);
        esp = t30;
        /* 781b02 pop ebx */
        const uint32_t t31 = rd32(gp(g, esp));
        esp += 4;
        ebx = t31;
        /* 781b03 add esp, 0x38 */
        const uint32_t t32 = (uint32_t)(esp + 0x38u);
        esp = t32;
        /* 781b06 ret  */
        esp += 4;
        goto out;
        L_781ad7: COVX(0x781ad7);
        /* 781ad7 push eax */
        const uint32_t t33 = eax;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 781ad8 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x781addu, 0, 0);
        goto L_781add;
        L_781a9d: COVX(0x781a9d);
        /* 781a9d mov eax, dword ptr [esp + 0xc] */
        eax = rd32((gp(g, esp) + 0xc));
        /* 781aa1 test eax, eax */
        const uint32_t t34 = (eax & eax);
        /* 781aa3 je 0x781ae0 */
        if (t34 == 0) {
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_781ae0;
        }
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_781aa5;
        L_781a94: COVX(0x781a94);
        /* 781a94 push eax */
        const uint32_t t35 = eax;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 781a95 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x781a9au, 0, 0);
        /* 781a9a add esp, 0x4 */
        const uint32_t t36 = (uint32_t)(esp + 0x4u);
        esp = t36;
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_781a9d;
        L_781add: COVX(0x781add);
        /* 781add add esp, 0x4 */
        const uint32_t t37 = (uint32_t)(esp + 0x4u);
        esp = t37;
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_781ae0;
        L_781aa5: COVX(0x781aa5);
        /* 781aa5 push eax */
        const uint32_t t38 = eax;
        esp -= 4; wr32(gp(g, esp), t38);
        /* 781aa6 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x781aabu, 0, 0);
        /* 781aab jmp 0x781add */
        goto L_781add;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_781a20_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_781a20(s, g, SELF, 0); }
void *sub_781a20(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x781A20U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_781a20(s, g, SELF, 1); else body_781a20_pc53(s, g, SELF);
    NCOUNT(sa2v_native_player_calls[4]);
    return memory;
}
static inline __attribute__((always_inline)) void body_781b10(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_781b10: COVX(0x781b10);
        /* 781b10 test byte ptr [esi], 0x40 */
        const uint32_t t0 = ((uint32_t)g[(uint32_t)(esi)] & 0x40u);
        /* 781b13 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 781b14 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 781b15 mov ebp, dword ptr [esp + 0xc] */
        ebp = rd32((gp(g, esp) + 0xc));
        /* 781b19 push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 781b1a mov edi, eax */
        edi = eax;
        /* 781b1c mov ebx, ecx */
        ebx = ecx;
        /* 781b1e jne 0x781c38 */
        if (t0 != 0) {
        fl_z = t0 == 0; fl_s = ((int8_t)t0 < 0);
        goto L_781c38;
        }
        fl_z = t0 == 0; fl_s = ((int8_t)t0 < 0);
        goto L_781b24;
        L_781c38: COVX(0x781c38);
        /* 781c38 fld dword ptr [esi + 0x8] */
        const double t4 = (double)ldf((gp(g, esi) + 0x8));
        /* 781c3b mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 781c3f fstp dword ptr [ebp] */
        stf(gp(g, ebp), (float)t4);
        /* 781c42 fld dword ptr [esi + 0xc] */
        const double t5 = (double)ldf((gp(g, esi) + 0xc));
        /* 781c45 fstp dword ptr [ebp + 0x4] */
        stf((gp(g, ebp) + 0x4), (float)t5);
        /* 781c48 fld dword ptr [esi + 0x10] */
        const double t6 = (double)ldf((gp(g, esi) + 0x10));
        /* 781c4b fstp dword ptr [ebp + 0x8] */
        stf((gp(g, ebp) + 0x8), (float)t6);
        /* 781c4e fld dword ptr [esi + 0x20] */
        const double t7 = (double)ldf((gp(g, esi) + 0x20));
        /* 781c51 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t7);
        /* 781c53 fld dword ptr [esi + 0x24] */
        const double t8 = (double)ldf((gp(g, esi) + 0x24));
        /* 781c56 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t8);
        /* 781c59 fld dword ptr [esi + 0x28] */
        const double t9 = (double)ldf((gp(g, esi) + 0x28));
        /* 781c5c fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t9);
        /* 781c5f test dword ptr [esi], 0x400 */
        const uint32_t t10 = (rd32(gp(g, esi)) & 0x400u);
        /* 781c65 je 0x781c87 */
        if (t10 == 0) {
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_781c87;
        }
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_781c67;
        L_781b24: COVX(0x781b24);
        /* 781b24 mov eax, dword ptr [0x25efe54] */
        eax = rd32(g + (uint32_t)(0x25efe54u));
        /* 781b29 mov ecx, dword ptr [eax + 0x30] */
        ecx = rd32((gp(g, eax) + 0x30));
        /* 781b2c push ebp */
        const uint32_t t11 = ebp;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 781b2d call ecx */
        const uint32_t t12 = ecx;
        CALLI(t12, 0x781b2fu, 0, 0);
        /* 781b2f add esp, 0x4 */
        const uint32_t t13 = (uint32_t)(esp + 0x4u);
        esp = t13;
        /* 781b32 test eax, eax */
        const uint32_t t14 = (eax & eax);
        /* 781b34 jne 0x781b48 */
        if (t14 != 0) {
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_781b48;
        }
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_781b36;
        L_781c87: COVX(0x781c87);
        /* 781c87 mov eax, dword ptr [esi + 0x14] */
        eax = rd32((gp(g, esi) + 0x14));
        /* 781c8a mov dword ptr [ebx], eax */
        wr32(gp(g, ebx), eax);
        /* 781c8c mov ecx, dword ptr [esi + 0x18] */
        ecx = rd32((gp(g, esi) + 0x18));
        /* 781c8f mov dword ptr [ebx + 0x4], ecx */
        wr32((gp(g, ebx) + 0x4), ecx);
        /* 781c92 mov edx, dword ptr [esi + 0x1c] */
        edx = rd32((gp(g, esi) + 0x1c));
        /* 781c95 mov dword ptr [ebx + 0x8], edx */
        wr32((gp(g, ebx) + 0x8), edx);
        /* 781c98 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 781c9a pop edi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        edi = t15;
        /* 781c9b shr eax, 0x5 */
        const uint32_t t16 = (uint32_t)(eax >> 5);
        eax = t16;
        /* 781c9e pop ebp */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        ebp = t17;
        /* 781c9f and eax, 0x1 */
        const uint32_t t18 = (uint32_t)(eax & 0x1u);
        eax = t18;
        /* 781ca2 pop ebx */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        ebx = t19;
        /* 781ca3 ret  */
        esp += 4;
        goto out;
        L_781c67: COVX(0x781c67);
        /* 781c67 fld dword ptr [esi + 0x34] */
        const double t20 = (double)ldf((gp(g, esi) + 0x34));
        /* 781c6a mov eax, 0x2 */
        eax = 0x2u;
        /* 781c6f fstp dword ptr [edi] */
        stf(gp(g, edi), (float)t20);
        /* 781c71 fld dword ptr [esi + 0x14] */
        const double t21 = (double)ldf((gp(g, esi) + 0x14));
        /* 781c74 fstp dword ptr [edi + 0x4] */
        stf((gp(g, edi) + 0x4), (float)t21);
        /* 781c77 fld dword ptr [esi + 0x18] */
        const double t22 = (double)ldf((gp(g, esi) + 0x18));
        /* 781c7a fstp dword ptr [edi + 0x8] */
        stf((gp(g, edi) + 0x8), (float)t22);
        /* 781c7d fld dword ptr [esi + 0x1c] */
        const double t23 = (double)ldf((gp(g, esi) + 0x1c));
        /* 781c80 fstp dword ptr [edi + 0xc] */
        stf((gp(g, edi) + 0xc), (float)t23);
        /* 781c83 pop edi */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        edi = t24;
        /* 781c84 pop ebp */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        ebp = t25;
        /* 781c85 pop ebx */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        ebx = t26;
        /* 781c86 ret  */
        esp += 4;
        goto out;
        L_781b48: COVX(0x781b48);
        /* 781b48 mov ecx, dword ptr [0x25efe54] */
        ecx = rd32(g + (uint32_t)(0x25efe54u));
        /* 781b4e mov eax, dword ptr [ecx + 0x34] */
        eax = rd32((gp(g, ecx) + 0x34));
        /* 781b51 test eax, eax */
        const uint32_t t27 = (eax & eax);
        /* 781b53 je 0x781b9a */
        if (t27 == 0) {
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_781b9a;
        }
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_781b55;
        L_781b36: COVX(0x781b36);
        /* 781b36 fld dword ptr [esi + 0x8] */
        const double t28 = (double)ldf((gp(g, esi) + 0x8));
        /* 781b39 fstp dword ptr [ebp] */
        stf(gp(g, ebp), (float)t28);
        /* 781b3c fld dword ptr [esi + 0xc] */
        const double t29 = (double)ldf((gp(g, esi) + 0xc));
        /* 781b3f fstp dword ptr [ebp + 0x4] */
        stf((gp(g, ebp) + 0x4), (float)t29);
        /* 781b42 fld dword ptr [esi + 0x10] */
        const double t30 = (double)ldf((gp(g, esi) + 0x10));
        /* 781b45 fstp dword ptr [ebp + 0x8] */
        stf((gp(g, ebp) + 0x8), (float)t30);
        goto L_781b48;
        L_781b9a: COVX(0x781b9a);
        /* 781b9a mov edx, dword ptr [ecx + 0x3c] */
        edx = rd32((gp(g, ecx) + 0x3c));
        /* 781b9d push edi */
        const uint32_t t31 = edi;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 781b9e call edx */
        const uint32_t t32 = edx;
        CALLI(t32, 0x781ba0u, 0, 0);
        /* 781ba0 add esp, 0x4 */
        const uint32_t t33 = (uint32_t)(esp + 0x4u);
        esp = t33;
        /* 781ba3 test eax, eax */
        const uint32_t t34 = (eax & eax);
        /* 781ba5 je 0x781bae */
        if (t34 == 0) {
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_781bae;
        }
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_781ba7;
        L_781b55: COVX(0x781b55);
        /* 781b55 push ebx */
        const uint32_t t35 = ebx;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 781b56 call eax */
        const uint32_t t36 = eax;
        CALLI(t36, 0x781b58u, 0, 0);
        /* 781b58 add esp, 0x4 */
        const uint32_t t37 = (uint32_t)(esp + 0x4u);
        esp = t37;
        /* 781b5b test eax, eax */
        const uint32_t t38 = (eax & eax);
        /* 781b5d jne 0x781be5 */
        if (t38 != 0) {
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_781be5;
        }
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_781b63;
        L_781bae: COVX(0x781bae);
        /* 781bae test dword ptr [esi], 0x400 */
        const uint32_t t39 = (rd32(gp(g, esi)) & 0x400u);
        /* 781bb4 je 0x781bd4 */
        if (t39 == 0) {
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_781bd4;
        }
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_781bb6;
        L_781ba7: COVX(0x781ba7);
        /* 781ba7 mov edi, 0x2 */
        edi = 0x2u;
        /* 781bac jmp 0x781bed */
        goto L_781bed;
        L_781be5: COVX(0x781be5);
        /* 781be5 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 781be7 shr edi, 0x5 */
        const uint32_t t40 = (uint32_t)(edi >> 5);
        edi = t40;
        /* 781bea and edi, 0x1 */
        const uint32_t t41 = (uint32_t)(edi & 0x1u);
        edi = t41;
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_781bed;
        L_781b63: COVX(0x781b63);
        /* 781b63 test dword ptr [esi], 0x400 */
        const uint32_t t42 = (rd32(gp(g, esi)) & 0x400u);
        /* 781b69 je 0x781b87 */
        if (t42 == 0) {
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_781b87;
        }
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_781b6b;
        L_781bd4: COVX(0x781bd4);
        /* 781bd4 mov eax, dword ptr [esi + 0x14] */
        eax = rd32((gp(g, esi) + 0x14));
        /* 781bd7 mov dword ptr [ebx], eax */
        wr32(gp(g, ebx), eax);
        /* 781bd9 mov ecx, dword ptr [esi + 0x18] */
        ecx = rd32((gp(g, esi) + 0x18));
        /* 781bdc mov dword ptr [ebx + 0x4], ecx */
        wr32((gp(g, ebx) + 0x4), ecx);
        /* 781bdf mov edx, dword ptr [esi + 0x1c] */
        edx = rd32((gp(g, esi) + 0x1c));
        /* 781be2 mov dword ptr [ebx + 0x8], edx */
        wr32((gp(g, ebx) + 0x8), edx);
        goto L_781be5;
        L_781bb6: COVX(0x781bb6);
        /* 781bb6 fld dword ptr [esi + 0x34] */
        const double t43 = (double)ldf((gp(g, esi) + 0x34));
        /* 781bb9 fstp dword ptr [edi] */
        stf(gp(g, edi), (float)t43);
        /* 781bbb fld dword ptr [esi + 0x14] */
        const double t44 = (double)ldf((gp(g, esi) + 0x14));
        /* 781bbe fstp dword ptr [edi + 0x4] */
        stf((gp(g, edi) + 0x4), (float)t44);
        /* 781bc1 fld dword ptr [esi + 0x18] */
        const double t45 = (double)ldf((gp(g, esi) + 0x18));
        /* 781bc4 fstp dword ptr [edi + 0x8] */
        stf((gp(g, edi) + 0x8), (float)t45);
        /* 781bc7 fld dword ptr [esi + 0x1c] */
        const double t46 = (double)ldf((gp(g, esi) + 0x1c));
        /* 781bca fstp dword ptr [edi + 0xc] */
        stf((gp(g, edi) + 0xc), (float)t46);
        /* 781bcd mov edi, 0x2 */
        edi = 0x2u;
        /* 781bd2 jmp 0x781bed */
        goto L_781bed;
        L_781bed: COVX(0x781bed);
        /* 781bed mov eax, dword ptr [0x25efe54] */
        eax = rd32(g + (uint32_t)(0x25efe54u));
        /* 781bf2 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 781bf6 mov ecx, dword ptr [eax + 0x38] */
        ecx = rd32((gp(g, eax) + 0x38));
        /* 781bf9 push ebx */
        const uint32_t t47 = ebx;
        esp -= 4; wr32(gp(g, esp), t47);
        /* 781bfa call ecx */
        const uint32_t t48 = ecx;
        CALLI(t48, 0x781bfcu, 0, 0);
        /* 781bfc add esp, 0x4 */
        const uint32_t t49 = (uint32_t)(esp + 0x4u);
        esp = t49;
        /* 781bff test eax, eax */
        const uint32_t t50 = (eax & eax);
        /* 781c01 jne 0x781c14 */
        if (t50 != 0) {
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_781c14;
        }
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_781c03;
        L_781b87: COVX(0x781b87);
        /* 781b87 mov edx, dword ptr [esi + 0x14] */
        edx = rd32((gp(g, esi) + 0x14));
        /* 781b8a mov dword ptr [ebx], edx */
        wr32(gp(g, ebx), edx);
        /* 781b8c mov eax, dword ptr [esi + 0x18] */
        eax = rd32((gp(g, esi) + 0x18));
        /* 781b8f mov dword ptr [ebx + 0x4], eax */
        wr32((gp(g, ebx) + 0x4), eax);
        /* 781b92 mov ecx, dword ptr [esi + 0x1c] */
        ecx = rd32((gp(g, esi) + 0x1c));
        /* 781b95 mov dword ptr [ebx + 0x8], ecx */
        wr32((gp(g, ebx) + 0x8), ecx);
        /* 781b98 jmp 0x781be5 */
        goto L_781be5;
        L_781b6b: COVX(0x781b6b);
        /* 781b6b fld dword ptr [esi + 0x34] */
        const double t51 = (double)ldf((gp(g, esi) + 0x34));
        /* 781b6e fstp dword ptr [edi] */
        stf(gp(g, edi), (float)t51);
        /* 781b70 fld dword ptr [esi + 0x14] */
        const double t52 = (double)ldf((gp(g, esi) + 0x14));
        /* 781b73 fstp dword ptr [edi + 0x4] */
        stf((gp(g, edi) + 0x4), (float)t52);
        /* 781b76 fld dword ptr [esi + 0x18] */
        const double t53 = (double)ldf((gp(g, esi) + 0x18));
        /* 781b79 fstp dword ptr [edi + 0x8] */
        stf((gp(g, edi) + 0x8), (float)t53);
        /* 781b7c fld dword ptr [esi + 0x1c] */
        const double t54 = (double)ldf((gp(g, esi) + 0x1c));
        /* 781b7f fstp dword ptr [edi + 0xc] */
        stf((gp(g, edi) + 0xc), (float)t54);
        /* 781b82 lea edi, [eax + 0x2] */
        edi = (uint32_t)(eax + 0x2u);
        /* 781b85 jmp 0x781bed */
        goto L_781bed;
        L_781c14: COVX(0x781c14);
        /* 781c14 mov eax, dword ptr [0x25efe54] */
        eax = rd32(g + (uint32_t)(0x25efe54u));
        /* 781c19 mov ecx, dword ptr [eax + 0x8] */
        ecx = rd32((gp(g, eax) + 0x8));
        /* 781c1c add ecx, dword ptr [eax] */
        const uint32_t t55 = (uint32_t)(ecx + rd32(gp(g, eax)));
        ecx = t55;
        /* 781c1e mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 781c21 add edx, ecx */
        const uint32_t t56 = (uint32_t)(edx + ecx);
        edx = t56;
        /* 781c23 mov dword ptr [eax], ecx */
        wr32(gp(g, eax), ecx);
        /* 781c25 mov dword ptr [eax + 0xc], ecx */
        wr32((gp(g, eax) + 0xc), ecx);
        /* 781c28 mov dword ptr [eax + 0x10], edx */
        wr32((gp(g, eax) + 0x10), edx);
        /* 781c2b mov dword ptr [eax + 0x1c], 0x0 */
        wr32((gp(g, eax) + 0x1c), 0x0u);
        /* 781c32 mov eax, edi */
        eax = edi;
        /* 781c34 pop edi */
        const uint32_t t57 = rd32(gp(g, esp));
        esp += 4;
        edi = t57;
        /* 781c35 pop ebp */
        const uint32_t t58 = rd32(gp(g, esp));
        esp += 4;
        ebp = t58;
        /* 781c36 pop ebx */
        const uint32_t t59 = rd32(gp(g, esp));
        esp += 4;
        ebx = t59;
        /* 781c37 ret  */
        esp += 4;
        goto out;
        L_781c03: COVX(0x781c03);
        /* 781c03 fld dword ptr [esi + 0x20] */
        const double t60 = (double)ldf((gp(g, esi) + 0x20));
        /* 781c06 fstp dword ptr [ebx] */
        stf(gp(g, ebx), (float)t60);
        /* 781c08 fld dword ptr [esi + 0x24] */
        const double t61 = (double)ldf((gp(g, esi) + 0x24));
        /* 781c0b fstp dword ptr [ebx + 0x4] */
        stf((gp(g, ebx) + 0x4), (float)t61);
        /* 781c0e fld dword ptr [esi + 0x28] */
        const double t62 = (double)ldf((gp(g, esi) + 0x28));
        /* 781c11 fstp dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)t62);
        goto L_781c14;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_781b10_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_781b10(s, g, SELF, 0); }
void *sub_781b10(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x781B10U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_781b10(s, g, SELF, 1); else body_781b10_pc53(s, g, SELF);
    NCOUNT(sa2v_native_player_calls[5]);
    return memory;
}
static inline __attribute__((always_inline)) void body_784b50(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_784b50: COVX(0x784b50);
        /* 784b50 sub esp, 0x94 */
        const uint32_t t0 = (uint32_t)(esp - 0x94u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 784b56 fld dword ptr [eax] */
        const double t2 = (double)ldf(gp(g, eax));
        /* 784b58 lea ecx, [esp + 0x10] */
        ecx = (uint32_t)(esp + 0x10u);
        /* 784b5c fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t2);
        /* 784b60 fld dword ptr [eax + 0x4] */
        const double t3 = (double)ldf((gp(g, eax) + 0x4));
        /* 784b63 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t3);
        /* 784b66 fld dword ptr [eax + 0x8] */
        const double t4 = (double)ldf((gp(g, eax) + 0x8));
        /* 784b69 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t4);
        /* 784b6d fld dword ptr [eax + 0xc] */
        const double t5 = (double)ldf((gp(g, eax) + 0xc));
        /* 784b70 lea eax, [esp + 0x50] */
        eax = (uint32_t)(esp + 0x50u);
        /* 784b74 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t5);
        /* 784b78 fld dword ptr [esp] */
        const double t6 = (double)ldf(gp(g, esp));
        /* 784b7b fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t6);
        /* 784b7f fld dword ptr [esp + 0x4] */
        const double t7 = (double)ldf((gp(g, esp) + 0x4));
        /* 784b83 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t7);
        /* 784b87 fld dword ptr [esp + 0x8] */
        const double t8 = (double)ldf((gp(g, esp) + 0x8));
        /* 784b8b fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t8);
        /* 784b8f fld dword ptr [esp + 0xc] */
        const double t9 = (double)ldf((gp(g, esp) + 0xc));
        /* 784b93 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t9);
        /* 784b97 call 0x427970 */
        CALL(sub_427970, 0x427970u, 0x784b9cu, 0, 0);
        /* 784b9c lea eax, [esp + 0x20] */
        eax = (uint32_t)(esp + 0x20u);
        /* 784ba0 lea ecx, [esp + 0x50] */
        ecx = (uint32_t)(esp + 0x50u);
        /* 784ba4 call 0x426ba0 */
        CALL(sub_426ba0, 0x426ba0u, 0x784ba9u, 0, 0);
        /* 784ba9 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 784bae mov edx, eax */
        edx = eax;
        /* 784bb0 lea ecx, [esp + 0x20] */
        ecx = (uint32_t)(esp + 0x20u);
        /* 784bb4 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x784bb9u, 0, 0);
        /* 784bb9 add esp, 0x94 */
        const uint32_t t10 = (uint32_t)(esp + 0x94u);
        esp = t10;
        /* 784bbf ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_784b50_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_784b50(s, g, SELF, 0); }
void *sub_784b50(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x784B50U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_784b50(s, g, SELF, 1); else body_784b50_pc53(s, g, SELF);
    NCOUNT(sa2v_native_player_calls[6]);
    return memory;
}
static inline __attribute__((always_inline)) void body_42d340(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_42d340: COVX(0x42d340);
        /* 42d340 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42d341 mov ebp, esp */
        ebp = esp;
        /* 42d343 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 42d346 xor eax, eax */
        eax = 0u;
        /* 42d348 sub esp, 0xa0 */
        const uint32_t t2 = (uint32_t)(esp - 0xa0u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 42d34e mov ecx, 0x4 */
        ecx = 0x4u;
        /* 42d353 push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42d354 mov dword ptr [0x174f604], eax */
        wr32(g + (uint32_t)(0x174f604u), eax);
        /* 42d359 mov dword ptr [0x174f610], ecx */
        wr32(g + (uint32_t)(0x174f610u), ecx);
        /* 42d35f mov byte ptr [0x174f614], al */
        g[(uint32_t)(0x174f614u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 42d364 mov dword ptr [0x174f618], eax */
        wr32(g + (uint32_t)(0x174f618u), eax);
        /* 42d369 mov dword ptr [0x174f620], eax */
        wr32(g + (uint32_t)(0x174f620u), eax);
        /* 42d36e mov dword ptr [0x174f624], ecx */
        wr32(g + (uint32_t)(0x174f624u), ecx);
        /* 42d374 mov byte ptr [0x174f628], al */
        g[(uint32_t)(0x174f628u)] = (u8)(((eax >> 0) & 0xFFu));
        /* 42d379 mov dword ptr [0x174f62c], eax */
        wr32(g + (uint32_t)(0x174f62cu), eax);
        /* 42d37e mov byte ptr [0x174f63c], al */
        g[(uint32_t)(0x174f63cu)] = (u8)(((eax >> 0) & 0xFFu));
        /* 42d383 mov dword ptr [0x1a55838], eax */
        wr32(g + (uint32_t)(0x1a55838u), eax);
        /* 42d388 mov dword ptr [0x19346dc], eax */
        wr32(g + (uint32_t)(0x19346dcu), eax);
        /* 42d38d push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42d38e mov ecx, 0x25f02a0 */
        ecx = 0x25f02a0u;
        /* 42d393 lea eax, [esp + 0x68] */
        eax = (uint32_t)(esp + 0x68u);
        /* 42d397 mov dword ptr [0x174f608], 0x9 */
        wr32(g + (uint32_t)(0x174f608u), 0x9u);
        /* 42d3a1 mov dword ptr [0x174f60c], 0x1 */
        wr32(g + (uint32_t)(0x174f60cu), 0x1u);
        /* 42d3ab mov dword ptr [0x174f61c], 0xa */
        wr32(g + (uint32_t)(0x174f61cu), 0xau);
        /* 42d3b5 mov dword ptr [0x174f630], 0xb */
        wr32(g + (uint32_t)(0x174f630u), 0xbu);
        /* 42d3bf mov dword ptr [0x174f634], 0x1 */
        wr32(g + (uint32_t)(0x174f634u), 0x1u);
        /* 42d3c9 mov dword ptr [0x174f638], 0x5 */
        wr32(g + (uint32_t)(0x174f638u), 0x5u);
        /* 42d3d3 mov dword ptr [0x1a5583c], 0xffffffff */
        wr32(g + (uint32_t)(0x1a5583cu), 0xffffffffu);
        /* 42d3dd call 0x426bf0 */
        CALL(sub_426bf0, 0x426bf0u, 0x42d3e2u, 0, 0);
        /* 42d3e2 mov esi, eax */
        esi = eax;
        /* 42d3e4 mov eax, dword ptr [0x1a557bc] */
        eax = rd32(g + (uint32_t)(0x1a557bcu));
        /* 42d3e9 push eax */
        const uint32_t t6 = eax;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 42d3ea mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42d3ef mov edi, 0x1af1160 */
        edi = 0x1af1160u;
        /* 42d3f4 lea eax, [esp + 0x6c] */
        eax = (uint32_t)(esp + 0x6cu);
        /* 42d3f8 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 42d3fa call 0x424350 */
        CALL(sub_424350, 0x424350u, 0x42d3ffu, 0, 0);
        /* 42d3ff mov ecx, 0x25f02a0 */
        ecx = 0x25f02a0u;
        /* 42d404 lea eax, [esp + 0x68] */
        eax = (uint32_t)(esp + 0x68u);
        /* 42d408 call 0x426bf0 */
        CALL(sub_426bf0, 0x426bf0u, 0x42d40du, 0, 0);
        /* 42d40d test dword ptr [0x25f02d8], 0x100000 */
        const uint32_t t7 = (rd32(g + (uint32_t)(0x25f02d8u)) & 0x100000u);
        /* 42d417 mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42d41c mov esi, eax */
        esi = eax;
        /* 42d41e mov edi, 0x1af1160 */
        edi = 0x1af1160u;
        /* 42d423 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 42d425 jne 0x42d4eb */
        if (t7 != 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_42d4eb;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_42d42b;
        L_42d4eb: COVX(0x42d4eb);
        /* 42d4eb mov eax, 0x1 */
        eax = 0x1u;
        /* 42d4f0 call 0x41b1f0 */
        CALL(sub_41b1f0, 0x41b1f0u, 0x42d4f5u, 0, 0);
        /* 42d4f5 pop edi */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        edi = t8;
        /* 42d4f6 pop esi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        esi = t9;
        /* 42d4f7 mov esp, ebp */
        esp = ebp;
        /* 42d4f9 pop ebp */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        ebp = t10;
        /* 42d4fa ret  */
        esp += 4;
        goto out;
        L_42d42b: COVX(0x42d42b);
        /* 42d42b fld dword ptr [0xe9923c] */
        const double t11 = (double)ldf(g + (uint32_t)(0xe9923cu));
        /* 42d431 lea edx, [esp + 0x68] */
        edx = (uint32_t)(esp + 0x68u);
        /* 42d435 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t11);
        /* 42d439 mov ecx, 0x25f02a0 */
        ecx = 0x25f02a0u;
        /* 42d43e fld dword ptr [0x8af004] */
        const double t12 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42d444 lea eax, [esp + 0x8] */
        eax = (uint32_t)(esp + 0x8u);
        /* 42d448 fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t12);
        /* 42d44c fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t12);
        /* 42d450 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t12);
        /* 42d454 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t12);
        /* 42d458 fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t12);
        /* 42d45c fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t12);
        /* 42d460 fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t12);
        /* 42d464 fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t12);
        /* 42d468 fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t12);
        /* 42d46c fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t12);
        /* 42d470 fxch st(1) */
        /* 42d472 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t11);
        /* 42d476 fld1  */
        /* 42d478 fst dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)1.0);
        /* 42d47c fxch st(1) */
        /* 42d47e fst dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t12);
        /* 42d482 fst dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t12);
        /* 42d486 fld dword ptr [0x165dfd4] */
        const double t13 = (double)ldf(g + (uint32_t)(0x165dfd4u));
        /* 42d48c fst dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t13);
        /* 42d490 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t13);
        /* 42d494 fst dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t12);
        /* 42d498 fst dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t12);
        /* 42d49c fst dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t12);
        /* 42d4a0 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t12);
        /* 42d4a4 fst dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)1.0);
        /* 42d4a8 fst dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)1.0);
        /* 42d4ac fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)1.0);
        /* 42d4b0 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x42d4b5u, 0, 0);
        /* 42d4b5 lea edx, [esp + 0x8] */
        edx = (uint32_t)(esp + 0x8u);
        /* 42d4b9 lea ecx, [esp + 0x68] */
        ecx = (uint32_t)(esp + 0x68u);
        /* 42d4bd lea eax, [esp + 0x38] */
        eax = (uint32_t)(esp + 0x38u);
        /* 42d4c1 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x42d4c6u, 0, 0);
        /* 42d4c6 lea ecx, [esp + 0x8] */
        ecx = (uint32_t)(esp + 0x8u);
        /* 42d4ca lea eax, [esp + 0x68] */
        eax = (uint32_t)(esp + 0x68u);
        /* 42d4ce call 0x426bf0 */
        CALL(sub_426bf0, 0x426bf0u, 0x42d4d3u, 0, 0);
        /* 42d4d3 or dword ptr [0x25f02d8], 0x100000 */
        const uint32_t t14 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x100000u);
        wr32(g + (uint32_t)(0x25f02d8u), t14);
        /* 42d4dd mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42d4e2 mov esi, eax */
        esi = eax;
        /* 42d4e4 mov edi, 0x1af14e0 */
        edi = 0x1af14e0u;
        /* 42d4e9 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_42d4eb;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_42d340_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_42d340(s, g, SELF, 0); }
static inline int d340_shader1_noop(const u8 *g) {
    const uint32_t mm = rd32(g + 0x01AF1960u);
    if (mm > 7u) return 1;
    const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    if (rs < 0x10000u || dev < 0x10000u || g[rs + 0x644u]) return 0;
    const uint32_t vt = rd32(g + dev);
    if (vt < 0x10000u || rd32(g + vt + 0xCCu) != 0x00867040u) return 0;
    const uint32_t rec = rd32(g + rs + 0x648u + 4u * (1u + mm)), c = rd32(g + dev + 0x5Cu);
    if (rec < 0x10000u || c < 0x10000u) return 0;
    return rd32(g + rec + 0xECu) == rd32(g + c) && rd32(g + rec + 0xF4u) == rd32(g + c + 4u);
}
static int d340_fast(u8 *s, u8 *g) {
    extern int sa2v_dl_obj __attribute__((weak));
    extern int sa2v_dlo_set(u8 *s, u8 *g, uint32_t rs, const uint32_t m[16]) __attribute__((weak));
    if (!&sa2v_dl_obj || sa2v_dl_obj != 1 || !&sa2v_dlo_set) return 0;
    if (!(rd32(g + 0x025F02D8u) & 0x100000u)) return 0;
    const uint32_t rs = rd32(g + 0x01A557BCu);
    uint32_t m[12], T[16];
    memcpy(m, g + 0x025F02A0u, 48);
    const uint32_t c = rd32(g + 0x008AF004u);
    T[0]  = m[0]; T[4]  = m[1]; T[8]  = m[2];  T[12] = m[3];
    T[1]  = m[4]; T[5]  = m[5]; T[9]  = m[6];  T[13] = m[7];
    T[2]  = m[8]; T[6]  = m[9]; T[10] = m[10]; T[14] = m[11];
    T[3]  = c;    T[7]  = c;    T[11] = c;     T[15] = 0x3F800000u;
    if (!sa2v_dlo_set(s, g, rs, T)) return 0;
    wr32(g + 0x0174F604u, 0u);  wr32(g + 0x0174F608u, 9u);  wr32(g + 0x0174F60Cu, 1u);  wr32(g + 0x0174F610u, 4u);  g[0x0174F614u] = 0;
    wr32(g + 0x0174F618u, 0u);  wr32(g + 0x0174F61Cu, 0xAu); wr32(g + 0x0174F620u, 0u); wr32(g + 0x0174F624u, 4u);  g[0x0174F628u] = 0;
    wr32(g + 0x0174F62Cu, 0u);  wr32(g + 0x0174F630u, 0xBu); wr32(g + 0x0174F634u, 1u); wr32(g + 0x0174F638u, 5u);  g[0x0174F63Cu] = 0;
    wr32(g + 0x01A55838u, 0u);  wr32(g + 0x019346DCu, 0u);  wr32(g + 0x01A5583Cu, 0xFFFFFFFFu);
    memcpy(g + 0x01AF1160u, T, 64);
    const uint32_t esp0 = rd32(s + N_ESP);
    if (!g[0x01A55709u] && d340_shader1_noop(g)) {
        wr32(g + 0x01A5579Cu, 1u);
        wr32(s + N_EAX, 1u);
        wr32(s + N_ECX, 0u);
        wr32(s + N_ESP, esp0 + 4u);
        return 1;
    }
    wr32(s + N_EAX, 1u);
    wr32(s + N_ECX, 0u);
    wr32(g + (uint32_t)(esp0 - 4u), 0x0042D4F5u);
    wr32(s + N_ESP, esp0 - 4u);
    sub_41b1f0(s, 0x41B1F0u, g);
    wr32(s + N_ESP, esp0 + 4u);
    return 1;
}
void *sub_42d340(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42D340U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) {
        if (!d340_fast(s, g)) body_42d340(s, g, SELF, 1);
    } else body_42d340_pc53(s, g, SELF);
    NCOUNT(sa2v_native_player_calls[7]);
    return memory;
}
static inline __attribute__((always_inline)) int body_725c70(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE_N(0)
    R24X_ENTER(case 1: goto R24X_L_1; case 2: goto R24X_L_2; case 3: goto R24X_L_3;, r24x_xd, top_out = top0;, 1)
        L_725c70: COVX(0x725c70);
        /* 725c70 sub esp, 0x1c */
        const uint32_t t0 = (uint32_t)(esp - 0x1cu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 725c73 push esi */
        const uint32_t t2 = esi;
        esp -= 4; XW32(gp(g, esp), t2);
        /* 725c74 mov esi, eax */
        esi = eax;
        /* 725c76 cmp dword ptr [esi + 0x94], 0x0 */
        const uint32_t t3 = rd32((gp(g, esi) + 0x94));
        const uint32_t t4 = 0x0u;
        /* 725c7d push edi */
        const uint32_t t5 = edi;
        esp -= 4; XW32(gp(g, esp), t5);
        /* 725c7e je 0x725e34 */
        if (t3 == t4) {
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_725e34;
        }
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_725c84;
        L_725e34: COVX(0x725e34);
        /* 725e34 pop edi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        edi = t6;
        /* 725e35 pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        /* 725e36 add esp, 0x1c */
        const uint32_t t8 = (uint32_t)(esp + 0x1cu);
        esp = t8;
        /* 725e39 ret  */
        esp += 4;
        goto out;
        L_725c84: COVX(0x725c84);
        /* 725c84 mov edx, esi */
        edx = esi;
        /* 725c86 mov edi, ecx */
        edi = ecx;
        /* 725c88 call 0x45a2e0 */
        R24X_CHK(0);
        CALL(sub_45a2e0, 0x45a2e0u, 0x725c8du, 0, 0);
        R24X_L_1: R24X_SEG(1, r24x_xd, 1);
        /* 725c8d test eax, 0x200 */
        const uint32_t t9 = (eax & 0x200u);
        /* 725c92 je 0x725e34 */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        R24X_LOOPCHK();
        goto L_725e34;
        }
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_725c98;
        L_725c98: COVX(0x725c98);
        /* 725c98 mov eax, dword ptr [esi + 0x94] */
        eax = rd32((gp(g, esi) + 0x94));
        /* 725c9e mov edi, dword ptr [eax + 0x34] */
        edi = rd32((gp(g, eax) + 0x34));
        /* 725ca1 movzx eax, word ptr [esi + 0x176] */
        eax = rd16z((gp(g, esi) + 0x176));
        /* 725ca8 cmp ax, 0x31 */
        const uint32_t t10 = (eax & 0xFFFFu);
        const uint32_t t11 = 0x31u;
        /* 725cac je 0x725da9 */
        if ((uint16_t)t10 == (uint16_t)t11) {
        fl_z = (uint16_t)t10 == (uint16_t)t11; fl_s = ((int16_t)(uint16_t)(t10 - t11) < 0);
        goto L_725da9;
        }
        fl_z = (uint16_t)t10 == (uint16_t)t11; fl_s = ((int16_t)(uint16_t)(t10 - t11) < 0);
        goto L_725cb2;
        L_725da9: COVX(0x725da9);
        /* 725da9 fld dword ptr [esi + 0x26c] */
        const double t12 = (double)ldf((gp(g, esi) + 0x26c));
        /* 725daf fld qword ptr [0x905b70] */
        const double t13 = ldd(g + (uint32_t)(0x905b70u));
        /* 725db5 fmul st(1), st */
        const double t14 = RX(t12 * t13);
        /* 725db7 fld dword ptr [esi + 0x1e8] */
        const double t15 = (double)ldf((gp(g, esi) + 0x1e8));
        /* 725dbd faddp st(2), st */
        const double t16 = RX(t14 + t15);
        /* 725dbf fxch st(1) */
        /* 725dc1 fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t16);
        /* 725dc5 fld dword ptr [esi + 0x270] */
        const double t17 = (double)ldf((gp(g, esi) + 0x270));
        /* 725dcb fmul st, st(1) */
        const double t18 = RX(t17 * t13);
        /* 725dcd fadd dword ptr [esi + 0x1ec] */
        const double t19 = RX(t18 + (double)ldf((gp(g, esi) + 0x1ec)));
        /* 725dd3 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t19);
        /* 725dd7 fmul dword ptr [esi + 0x274] */
        const double t20 = RX(t13 * (double)ldf((gp(g, esi) + 0x274)));
        /* 725ddd fadd dword ptr [esi + 0x1f0] */
        const double t21 = RX(t20 + (double)ldf((gp(g, esi) + 0x1f0)));
        /* 725de3 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t21);
        /* 725de7 fld dword ptr [esi + 0x284] */
        const double t22 = (double)ldf((gp(g, esi) + 0x284));
        /* 725ded fld qword ptr [0x905b80] */
        const double t23 = ldd(g + (uint32_t)(0x905b80u));
        /* 725df3 fmul st(1), st */
        const double t24 = RX(t22 * t23);
        /* 725df5 fld dword ptr [esp + 0xc] */
        const double t25 = (double)ldf((gp(g, esp) + 0xc));
        /* 725df9 faddp st(2), st */
        const double t26 = RX(t24 + t25);
        /* 725dfb fxch st(1) */
        /* 725dfd fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t26);
        /* 725e01 fld dword ptr [esi + 0x288] */
        const double t27 = (double)ldf((gp(g, esi) + 0x288));
        /* 725e07 fmul st, st(1) */
        const double t28 = RX(t27 * t23);
        /* 725e09 fadd dword ptr [esp + 0x10] */
        const double t29 = RX(t28 + (double)ldf((gp(g, esp) + 0x10)));
        /* 725e0d fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t29);
        /* 725e11 fmul dword ptr [esi + 0x28c] */
        const double t30 = RX(t23 * (double)ldf((gp(g, esi) + 0x28c)));
        { const double n0_ = t30; x[0] = n0_; }
        goto L_725e17;
        L_725cb2: COVX(0x725cb2);
        /* 725cb2 cmp ax, 0x32 */
        const uint32_t t31 = (eax & 0xFFFFu);
        const uint32_t t32 = 0x32u;
        /* 725cb6 je 0x725da9 */
        if ((uint16_t)t31 == (uint16_t)t32) {
        fl_z = (uint16_t)t31 == (uint16_t)t32; fl_s = ((int16_t)(uint16_t)(t31 - t32) < 0);
        R24X_LOOPCHK();
        goto L_725da9;
        }
        fl_z = (uint16_t)t31 == (uint16_t)t32; fl_s = ((int16_t)(uint16_t)(t31 - t32) < 0);
        goto L_725cbc;
        L_725e17: COVX(0x725e17);
        /* 725e17 fadd dword ptr [esp + 0x14] */
        const double t33 = RX(x[0] + (double)ldf((gp(g, esp) + 0x14)));
        /* 725e1b mov ecx, dword ptr [esp + 0xc] */
        ecx = rd32((gp(g, esp) + 0xc));
        /* 725e1f mov edx, dword ptr [esp + 0x10] */
        edx = rd32((gp(g, esp) + 0x10));
        /* 725e23 mov dword ptr [edi + 0x14], ecx */
        XW32((gp(g, edi) + 0x14), ecx);
        /* 725e26 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t33);
        /* 725e2a mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 725e2e mov dword ptr [edi + 0x18], edx */
        XW32((gp(g, edi) + 0x18), edx);
        /* 725e31 mov dword ptr [edi + 0x1c], eax */
        XW32((gp(g, edi) + 0x1c), eax);
        R24X_LOOPCHK();
        goto L_725e34;
        L_725cbc: COVX(0x725cbc);
        /* 725cbc cmp ax, 0x33 */
        const uint32_t t34 = (eax & 0xFFFFu);
        const uint32_t t35 = 0x33u;
        /* 725cc0 je 0x725da9 */
        if ((uint16_t)t34 == (uint16_t)t35) {
        fl_z = (uint16_t)t34 == (uint16_t)t35; fl_s = ((int16_t)(uint16_t)(t34 - t35) < 0);
        R24X_LOOPCHK();
        goto L_725da9;
        }
        fl_z = (uint16_t)t34 == (uint16_t)t35; fl_s = ((int16_t)(uint16_t)(t34 - t35) < 0);
        goto L_725cc6;
        L_725cc6: COVX(0x725cc6);
        /* 725cc6 cmp ax, 0x34 */
        const uint32_t t36 = (eax & 0xFFFFu);
        const uint32_t t37 = 0x34u;
        /* 725cca je 0x725da9 */
        if ((uint16_t)t36 == (uint16_t)t37) {
        fl_z = (uint16_t)t36 == (uint16_t)t37; fl_s = ((int16_t)(uint16_t)(t36 - t37) < 0);
        R24X_LOOPCHK();
        goto L_725da9;
        }
        fl_z = (uint16_t)t36 == (uint16_t)t37; fl_s = ((int16_t)(uint16_t)(t36 - t37) < 0);
        goto L_725cd0;
        L_725cd0: COVX(0x725cd0);
        /* 725cd0 cmp ax, 0x49 */
        const uint32_t t38 = (eax & 0xFFFFu);
        const uint32_t t39 = 0x49u;
        /* 725cd4 je 0x725da9 */
        if ((uint16_t)t38 == (uint16_t)t39) {
        fl_z = (uint16_t)t38 == (uint16_t)t39; fl_s = ((int16_t)(uint16_t)(t38 - t39) < 0);
        R24X_LOOPCHK();
        goto L_725da9;
        }
        fl_z = (uint16_t)t38 == (uint16_t)t39; fl_s = ((int16_t)(uint16_t)(t38 - t39) < 0);
        goto L_725cda;
        L_725cda: COVX(0x725cda);
        /* 725cda fld dword ptr [esi + 0x1f4] */
        const double t40 = (double)ldf((gp(g, esi) + 0x1f4));
        /* 725ce0 lea eax, [esp + 0x18] */
        eax = (uint32_t)(esp + 0x18u);
        /* 725ce4 fadd dword ptr [esi + 0x1e8] */
        const double t41 = RX(t40 + (double)ldf((gp(g, esi) + 0x1e8)));
        /* 725cea fld qword ptr [0x904e98] */
        const double t42 = ldd(g + (uint32_t)(0x904e98u));
        /* 725cf0 fmul st(1), st */
        const double t43 = RX(t41 * t42);
        /* 725cf2 fxch st(1) */
        /* 725cf4 fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t43);
        /* 725cf8 fld dword ptr [esi + 0x1f8] */
        const double t44 = (double)ldf((gp(g, esi) + 0x1f8));
        /* 725cfe fadd dword ptr [esi + 0x1ec] */
        const double t45 = RX(t44 + (double)ldf((gp(g, esi) + 0x1ec)));
        /* 725d04 fmul st, st(1) */
        const double t46 = RX(t45 * t42);
        /* 725d06 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t46);
        /* 725d0a fld dword ptr [esi + 0x1fc] */
        const double t47 = (double)ldf((gp(g, esi) + 0x1fc));
        /* 725d10 fadd dword ptr [esi + 0x1f0] */
        const double t48 = RX(t47 + (double)ldf((gp(g, esi) + 0x1f0)));
        /* 725d16 fmulp st(1), st */
        const double t49 = RX(t42 * t48);
        /* 725d18 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t49);
        /* 725d1c fld dword ptr [esi + 0x290] */
        const double t50 = (double)ldf((gp(g, esi) + 0x290));
        /* 725d22 fadd dword ptr [esi + 0x284] */
        const double t51 = RX(t50 + (double)ldf((gp(g, esi) + 0x284)));
        /* 725d28 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t51);
        /* 725d2c fld dword ptr [esi + 0x294] */
        const double t52 = (double)ldf((gp(g, esi) + 0x294));
        /* 725d32 fadd dword ptr [esi + 0x288] */
        const double t53 = RX(t52 + (double)ldf((gp(g, esi) + 0x288)));
        /* 725d38 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t53);
        /* 725d3c fld dword ptr [esi + 0x298] */
        const double t54 = (double)ldf((gp(g, esi) + 0x298));
        /* 725d42 fadd dword ptr [esi + 0x28c] */
        const double t55 = RX(t54 + (double)ldf((gp(g, esi) + 0x28c)));
        /* 725d48 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)t55);
        /* 725d4c call 0x77fc30 */
        R24X_CHK(0);
        CALL(sub_77fc30, 0x77fc30u, 0x725d51u, 0, 1);
        R24X_L_2: R24X_SEG(2, r24x_xd, 1);
        /* 725d51 fld dword ptr [0x8af004] */
        const double t56 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 725d57 fucom st(1) */
        const unsigned t57 = cmpcc(t56, x[0]);
        /* 725d59 fnstsw ax */
        ax_sw = X86C_FNSTSW(t57, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 725d5b fstp st(1) */
        /* 725d5d test ah, 0x44 */
        /* 725d60 jp 0x725d70 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t56; x[0] = n0_; }
        goto L_725d70;
        }
        { const double n0_ = t56; x[0] = n0_; }
        goto L_725d62;
        L_725d70: COVX(0x725d70);
        /* 725d70 fstp st(0) */
        /* 725d72 lea esi, [esp + 0x18] */
        esi = (uint32_t)(esp + 0x18u);
        /* 725d76 call 0x77f3a0 */
        R24X_CHK(0);
        CALL(sub_77f3a0, 0x77f3a0u, 0x725d7bu, 0, 1);
        R24X_L_3: R24X_SEG(3, r24x_xd, 1);
        /* 725d7b fstp st(0) */
        goto L_725d7d;
        L_725d62: COVX(0x725d62);
        /* 725d62 fst dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)x[0]);
        /* 725d66 fst dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)x[0]);
        /* 725d6a fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)x[0]);
        /* 725d6e jmp 0x725d7d */
        goto L_725d7d;
        L_725d7d: COVX(0x725d7d);
        /* 725d7d fld dword ptr [esp + 0x18] */
        const double t58 = (double)ldf((gp(g, esp) + 0x18));
        /* 725d81 fld qword ptr [0x905b80] */
        const double t59 = ldd(g + (uint32_t)(0x905b80u));
        /* 725d87 fmul st(1), st */
        const double t60 = RX(t58 * t59);
        /* 725d89 fld dword ptr [esp + 0xc] */
        const double t61 = (double)ldf((gp(g, esp) + 0xc));
        /* 725d8d faddp st(2), st */
        const double t62 = RX(t60 + t61);
        /* 725d8f fxch st(1) */
        /* 725d91 fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t62);
        /* 725d95 fld dword ptr [esp + 0x1c] */
        const double t63 = (double)ldf((gp(g, esp) + 0x1c));
        /* 725d99 fmul st, st(1) */
        const double t64 = RX(t63 * t59);
        /* 725d9b fadd dword ptr [esp + 0x10] */
        const double t65 = RX(t64 + (double)ldf((gp(g, esp) + 0x10)));
        /* 725d9f fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t65);
        /* 725da3 fmul dword ptr [esp + 0x20] */
        const double t66 = RX(t59 * (double)ldf((gp(g, esp) + 0x20)));
        /* 725da7 jmp 0x725e17 */
        { const double n0_ = t66; x[0] = n0_; }
        R24X_LOOPCHK();
        goto L_725e17;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_725c70)
void *sub_725c70(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x725C70U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    R24X_WRAP(body_725c70);
    NCOUNT(sa2v_native_player_calls[8]);
    return memory;
}
static inline __attribute__((always_inline)) int body_77f3a0(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE_N(0)
    R24X_ENTER(case 1: goto R24X_L_1;, r24x_xd, top_out = top0;, 1)
        L_77f3a0: COVX(0x77f3a0);
        /* 77f3a0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; XW32(gp(g, esp), t0);
        /* 77f3a1 mov ebp, esp */
        ebp = esp;
        /* 77f3a3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 77f3a6 fld dword ptr [esi + 0x4] */
        const double t2 = (double)ldf((gp(g, esi) + 0x4));
        /* 77f3a9 sub esp, 0x8 */
        const uint32_t t3 = (uint32_t)(esp - 0x8u);
        const uint32_t t4 = esp;
        esp = t3;
        /* 77f3ac fld dword ptr [esi] */
        const double t5 = (double)ldf(gp(g, esi));
        /* 77f3ae fld dword ptr [esi + 0x8] */
        const double t6 = (double)ldf((gp(g, esi) + 0x8));
        /* 77f3b1 fld st(1) */
        /* 77f3b3 fmulp st(2), st */
        const double t7 = RX(t5 * t5);
        /* 77f3b5 fld st(2) */
        /* 77f3b7 fmulp st(3), st */
        const double t8 = RX(t2 * t2);
        /* 77f3b9 fxch st(1) */
        /* 77f3bb faddp st(2), st */
        const double t9 = RX(t8 + t7);
        /* 77f3bd fmul st(0), st */
        const double t10 = RX(t6 * t6);
        /* 77f3bf faddp st(1), st */
        const double t11 = RX(t9 + t10);
        /* 77f3c1 fldz  */
        /* 77f3c3 fcom st(1) */
        const unsigned t12 = cmpcc(0.0, t11);
        /* 77f3c5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t12, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 77f3c7 test ah, 0x5 */
        /* 77f3ca jp 0x77f3d0 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t11; x[0] = n0_; x[1] = n1_; }
        goto L_77f3d0;
        }
        { const double n0_ = 0.0; const double n1_ = t11; x[0] = n0_; x[1] = n1_; }
        goto L_77f3cc;
        L_77f3d0: COVX(0x77f3d0);
        /* 77f3d0 fstp st(1) */
        goto L_77f3d2;
        L_77f3cc: COVX(0x77f3cc);
        /* 77f3cc fstp st(0) */
        /* 77f3ce jmp 0x77f3d2 */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_77f3d2;
        L_77f3d2: COVX(0x77f3d2);
        /* 77f3d2 call 0x8290a0 */
        R24X_CHK(1);
        CALL(sub_8290a0, 0x8290a0u, 0x77f3d7u, 1, 1);
        R24X_L_1: R24X_SEG(1, r24x_xd, 1);
        /* 77f3d7 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)x[0]);
        /* 77f3db fld dword ptr [esp + 0x4] */
        const double t13 = (double)ldf((gp(g, esp) + 0x4));
        /* 77f3df fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t13);
        /* 77f3e3 fld dword ptr [esp + 0x4] */
        const double t14 = (double)ldf((gp(g, esp) + 0x4));
        /* 77f3e7 fcom qword ptr [0x904e00] */
        const unsigned t15 = cmpcc(t14, ldd(g + (uint32_t)(0x904e00u)));
        /* 77f3ed fnstsw ax */
        ax_sw = X86C_FNSTSW(t15, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 77f3ef test ah, 0x41 */
        /* 77f3f2 jne 0x77f41a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t14; x[0] = n0_; }
        goto L_77f41a;
        }
        { const double n0_ = t14; x[0] = n0_; }
        goto L_77f3f4;
        L_77f41a: COVX(0x77f41a);
        /* 77f41a mov esp, ebp */
        esp = ebp;
        /* 77f41c pop ebp */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ebp = t16;
        /* 77f41d ret  */
        R24X_CHK(1);
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_77f3f4: COVX(0x77f3f4);
        /* 77f3f4 fld st(0) */
        /* 77f3f6 fld1  */
        /* 77f3f8 fdivrp st(1), st */
        const double t17 = RX(1.0 / x[0]);
        /* 77f3fa fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t17);
        /* 77f3fe fld dword ptr [esi] */
        const double t18 = (double)ldf(gp(g, esi));
        /* 77f400 fld dword ptr [esp + 0x4] */
        const double t19 = (double)ldf((gp(g, esp) + 0x4));
        /* 77f404 fld st(0) */
        /* 77f406 fmulp st(2), st */
        const double t20 = RX(t18 * t19);
        /* 77f408 fxch st(1) */
        /* 77f40a fstp dword ptr [esi] */
        XSTF(gp(g, esi), (float)t20);
        /* 77f40c fld st(0) */
        /* 77f40e fmul dword ptr [esi + 0x4] */
        const double t21 = RX(t19 * (double)ldf((gp(g, esi) + 0x4)));
        /* 77f411 fstp dword ptr [esi + 0x4] */
        XSTF((gp(g, esi) + 0x4), (float)t21);
        /* 77f414 fmul dword ptr [esi + 0x8] */
        const double t22 = RX(t19 * (double)ldf((gp(g, esi) + 0x8)));
        /* 77f417 fstp dword ptr [esi + 0x8] */
        XSTF((gp(g, esi) + 0x8), (float)t22);
        R24X_LOOPCHK();
        goto L_77f41a;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_77f3a0)
void *sub_77f3a0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x77F3A0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    R24X_WRAP(body_77f3a0);
    NCOUNT(sa2v_native_player_calls[9]);
    return memory;
}
static inline __attribute__((always_inline)) int body_77fc30(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE_N(0)
    R24X_ENTER(case 1: goto R24X_L_1; case 2: goto R24X_L_2;, r24x_xd, top_out = top0;, 1)
        L_77fc30: COVX(0x77fc30);
        /* 77fc30 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; XW32(gp(g, esp), t0);
        /* 77fc31 mov ebp, esp */
        ebp = esp;
        /* 77fc33 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 77fc36 sub esp, 0x10 */
        const uint32_t t2 = (uint32_t)(esp - 0x10u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 77fc39 fld dword ptr [eax] */
        const double t4 = (double)ldf(gp(g, eax));
        /* 77fc3b fmul st(0), st */
        const double t5 = RX(t4 * t4);
        /* 77fc3d fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t5);
        /* 77fc41 fld dword ptr [eax + 0x4] */
        const double t6 = (double)ldf((gp(g, eax) + 0x4));
        /* 77fc44 fmul st(0), st */
        const double t7 = RX(t6 * t6);
        /* 77fc46 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t7);
        /* 77fc4a fld dword ptr [eax + 0x8] */
        const double t8 = (double)ldf((gp(g, eax) + 0x8));
        /* 77fc4d fmul st(0), st */
        const double t9 = RX(t8 * t8);
        /* 77fc4f fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t9);
        /* 77fc53 fld dword ptr [esp + 0x4] */
        const double t10 = (double)ldf((gp(g, esp) + 0x4));
        /* 77fc57 fadd dword ptr [esp + 0x8] */
        const double t11 = RX(t10 + (double)ldf((gp(g, esp) + 0x8)));
        /* 77fc5b fadd dword ptr [esp + 0xc] */
        const double t12 = RX(t11 + (double)ldf((gp(g, esp) + 0xc)));
        /* 77fc5f fldz  */
        /* 77fc61 fcom st(1) */
        const unsigned t13 = cmpcc(0.0, t12);
        /* 77fc63 fnstsw ax */
        ax_sw = X86C_FNSTSW(t13, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 77fc65 test ah, 0x5 */
        /* 77fc68 jp 0x77fc7d */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t12; x[0] = n0_; x[1] = n1_; }
        goto L_77fc7d;
        }
        { const double n0_ = 0.0; const double n1_ = t12; x[0] = n0_; x[1] = n1_; }
        goto L_77fc6a;
        L_77fc7d: COVX(0x77fc7d);
        /* 77fc7d fstp st(1) */
        /* 77fc7f call 0x8290a0 */
        R24X_CHK(1);
        CALL(sub_8290a0, 0x8290a0u, 0x77fc84u, 1, 1);
        R24X_L_1: R24X_SEG(1, r24x_xd, 1);
        /* 77fc84 fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)x[0]);
        /* 77fc88 fld dword ptr [esp + 0xc] */
        const double t14 = (double)ldf((gp(g, esp) + 0xc));
        /* 77fc8c mov esp, ebp */
        esp = ebp;
        /* 77fc8e pop ebp */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        ebp = t15;
        /* 77fc8f ret  */
        { const double n0_ = t14; x[0] = n0_; }
        R24X_CHK(1);
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_77fc6a: COVX(0x77fc6a);
        /* 77fc6a fstp st(0) */
        /* 77fc6c call 0x8290a0 */
        { const double n0_ = x[1]; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8290a0, 0x8290a0u, 0x77fc71u, 1, 1);
        R24X_L_2: R24X_SEG(2, r24x_xd, 1);
        /* 77fc71 fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)x[0]);
        /* 77fc75 fld dword ptr [esp + 0xc] */
        const double t16 = (double)ldf((gp(g, esp) + 0xc));
        /* 77fc79 mov esp, ebp */
        esp = ebp;
        /* 77fc7b pop ebp */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        ebp = t17;
        /* 77fc7c ret  */
        { const double n0_ = t16; x[0] = n0_; }
        R24X_CHK(1);
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_77fc30)
void *sub_77fc30(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x77FC30U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    R24X_WRAP(body_77fc30);
    NCOUNT(sa2v_native_player_calls[10]);
    return memory;
}
