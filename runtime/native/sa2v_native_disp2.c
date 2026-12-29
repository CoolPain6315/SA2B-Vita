/* sa2v_native_disp2.c: 35 bit-identical x86c natives for Neutral Chao Garden + whole-game display, Chao tick, Sonic tick, Camera (neon44-46). */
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


gfn sub_41fde0, sub_420440, sub_420510, sub_424350, sub_426bf0, sub_426cc0, sub_426e40, sub_427040, sub_427090, sub_427470, sub_4274e0, sub_4275b0, sub_427680, sub_427750, sub_4277b0, sub_42b530, sub_42b580, sub_42b5a0, sub_42bff0, sub_42d340, sub_42d790, sub_42d8e0, sub_42dbc0, sub_42dc20, sub_42e6c0, sub_42e730, sub_42ead0, sub_42eb30, sub_42f7a0, sub_4469e0, sub_45a2e0, sub_45f130, sub_45f4d0, sub_4603d0, sub_460e80, sub_461090, sub_468df0, sub_468e70, sub_46f1e0, sub_47c200, sub_47c270, sub_47c2e0, sub_47c6e0, sub_47c8d0, sub_47cae0, sub_47e6c0, sub_47e750, sub_486880, sub_487060, sub_495eb0, sub_496160, sub_496310, sub_4eb550, sub_4eb650, sub_4eb6e0, sub_4eb8e0, sub_4ec520, sub_4ec770, sub_4ec840, sub_4ec920, sub_4ec9a0, sub_4eca50, sub_4ecc30, sub_4ecdf0, sub_4ee490, sub_4f0680, sub_4f0730, sub_530690, sub_53a1e0, sub_53a3e0, sub_53a4b0, sub_53a5a0, sub_53ca40, sub_53cac0, sub_53cb70, sub_53d890, sub_53d9b0, sub_53db10, sub_53dc40, sub_53df00, sub_540fd0, sub_545860, sub_5458f0, sub_545a40, sub_545af0, sub_545c20, sub_545e40, sub_547740, sub_547840, sub_5479c0, sub_547e70, sub_5494e0, sub_549560, sub_549680, sub_549730, sub_5497d0, sub_549860, sub_54fe20, sub_55ea00, sub_562a80, sub_562c00, sub_562c50, sub_56af90, sub_56c350, sub_56ccf0, sub_56d170, sub_56df50, sub_56e0b0, sub_56e1e0, sub_56e210, sub_56fc20, sub_580940, sub_5a49c0, sub_77f3a0, sub_77fc30, sub_7802b0, sub_780870, sub_7819a0, sub_782420, sub_7847d0, sub_7938d0, sub_796780, sub_796b20, sub_796ca0, sub_797e10, sub_7983f0, sub_7a62f0, sub_7a89d8, sub_8287c0;
#if defined(__arm__)
extern void *__wrap_sub_47c2e0(void *, uint32_t, void *);
#define SA2V_CALL_47C2E0 __wrap_sub_47c2e0
#else
#define SA2V_CALL_47C2E0 sub_47c2e0
#endif

/* ==== generated by x86c ==== */
static inline __attribute__((always_inline)) void body_56af90(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_56af90: COVX(0x56af90);
        /* 56af90 mov ecx, dword ptr [esp + 0x4] */
        ecx = rd32((gp(g, esp) + 0x4));
        /* 56af94 mov eax, dword ptr [ecx + 0x38] */
        eax = rd32((gp(g, ecx) + 0x38));
        /* 56af97 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 56af9a push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 56af9b mov esi, dword ptr [0x2670544] */
        esi = rd32(g + (uint32_t)(0x2670544u));
        /* 56afa1 mov dword ptr [esi + 0x20], edx */
        wr32((gp(g, esi) + 0x20), edx);
        /* 56afa4 mov ecx, dword ptr [ecx + 0x40] */
        ecx = rd32((gp(g, ecx) + 0x40));
        /* 56afa7 mov byte ptr [0x93beb3], 0x0 */
        g[(uint32_t)(0x93beb3u)] = (u8)(0x0u);
        /* 56afae pop esi */
        const uint32_t t1 = rd32(gp(g, esp));
        esp += 4;
        esi = t1;
        /* 56afaf test ecx, ecx */
        const uint32_t t2 = (ecx & ecx);
        /* 56afb1 jne 0x56afc6 */
        if (t2 != 0) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_56afc6;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_56afb3;
        L_56afc6: COVX(0x56afc6);
        /* 56afc6 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 56afc9 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 56afcb cmp dword ptr [eax + 0x8], 0x0 */
        const uint32_t t3 = rd32((gp(g, eax) + 0x8));
        const uint32_t t4 = 0x0u;
        /* 56afcf je 0x56afe4 */
        if (t3 == t4) {
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_56afe4;
        }
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_56afd1;
        L_56afb3: COVX(0x56afb3);
        /* 56afb3 mov eax, dword ptr [eax] */
        eax = rd32(gp(g, eax));
        /* 56afb5 push eax */
        const uint32_t t5 = eax;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 56afb6 call 0x42b530 */
        CALL(sub_42b530, 0x42b530u, 0x56afbbu, 0, 0);
        /* 56afbb add esp, 0x4 */
        const uint32_t t6 = (uint32_t)(esp + 0x4u);
        esp = t6;
        /* 56afbe mov byte ptr [0x93beb3], 0x1 */
        g[(uint32_t)(0x93beb3u)] = (u8)(0x1u);
        /* 56afc5 ret  */
        esp += 4;
        goto out;
        L_56afe4: COVX(0x56afe4);
        /* 56afe4 ret  */
        esp += 4;
        goto out;
        L_56afd1: COVX(0x56afd1);
        /* 56afd1 mov ecx, dword ptr [ecx + 0x4] */
        ecx = rd32((gp(g, ecx) + 0x4));
        /* 56afd4 push ecx */
        const uint32_t t7 = ecx;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 56afd5 call 0x42b530 */
        CALL(sub_42b530, 0x42b530u, 0x56afdau, 0, 0);
        /* 56afda add esp, 0x4 */
        const uint32_t t8 = (uint32_t)(esp + 0x4u);
        esp = t8;
        /* 56afdd mov byte ptr [0x93beb3], 0x1 */
        g[(uint32_t)(0x93beb3u)] = (u8)(0x1u);
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_56afe4;
    
out:
    X86C_EPILOGUE
}
void *sub_56af90(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x56AF90U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_56af90(s, g, SELF, 1); else body_56af90(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_42b530(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_42b530: COVX(0x42b530);
        /* 42b530 call 0x42bff0 */
        CALL(sub_42bff0, 0x42bff0u, 0x42b535u, 0, 0);
        /* 42b535 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 42b539 push 0x42b580 */
        const uint32_t t0 = 0x42b580u;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42b53e push eax */
        const uint32_t t1 = eax;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 42b53f mov dword ptr [0x193475c], 0x1934a68 */
        wr32(g + (uint32_t)(0x193475cu), 0x1934a68u);
        /* 42b549 mov dword ptr [0x1934760], 0x0 */
        wr32(g + (uint32_t)(0x1934760u), 0x0u);
        /* 42b553 mov dword ptr [0x1934764], 0x42bed0 */
        wr32(g + (uint32_t)(0x1934764u), 0x42bed0u);
        /* 42b55d call 0x42dc20 */
        CALL(sub_42dc20, 0x42dc20u, 0x42b562u, 0, 0);
        /* 42b562 mov eax, dword ptr [0x1934760] */
        eax = rd32(g + (uint32_t)(0x1934760u));
        /* 42b567 add esp, 0x8 */
        const uint32_t t2 = (uint32_t)(esp + 0x8u);
        esp = t2;
        /* 42b56a test eax, eax */
        const uint32_t t3 = (eax & eax);
        /* 42b56c je 0x42b577 */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_42b577;
        }
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_42b56e;
        L_42b577: COVX(0x42b577);
        /* 42b577 ret  */
        esp += 4;
        goto out;
        L_42b56e: COVX(0x42b56e);
        /* 42b56e mov dword ptr [esp + 0x4], eax */
        wr32((gp(g, esp) + 0x4), eax);
        /* 42b572 jmp 0x42d8e0 */
        goto L_42d8e0;
        L_42d8e0: COVX(0x42d8e0);
        /* 42d8e0 push ebp */
        const uint32_t t4 = ebp;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42d8e1 mov ebp, esp */
        ebp = esp;
        /* 42d8e3 and esp, -0x8 */
        const uint32_t t5 = (uint32_t)(esp & 0xfffffff8u);
        esp = t5;
        /* 42d8e6 sub esp, 0x4c */
        const uint32_t t6 = (uint32_t)(esp - 0x4cu);
        const uint32_t t7 = esp;
        esp = t6;
        /* 42d8e9 push ebx */
        const uint32_t t8 = ebx;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 42d8ea xor eax, eax */
        eax = 0u;
        /* 42d8ec push esi */
        const uint32_t t9 = esi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 42d8ed push edi */
        const uint32_t t10 = edi;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 42d8ee mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 42d8f2 cmp dword ptr [ebp + 0x8], eax */
        const uint32_t t11 = rd32((gp(g, ebp) + 0x8));
        const uint32_t t12 = eax;
        /* 42d8f5 jbe 0x42d9d3 */
        if (t11 <= t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_42d9d3;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_42d8fb;
        L_42d9d3: COVX(0x42d9d3);
        /* 42d9d3 mov edx, dword ptr [0x1a557bc] */
        edx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 42d9d9 and dword ptr [0x25f02d8], 0xffefffff */
        const uint32_t t13 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffefffffu);
        wr32(g + (uint32_t)(0x25f02d8u), t13);
        /* 42d9e3 push edx */
        const uint32_t t14 = edx;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 42d9e4 mov eax, 0x1af1160 */
        eax = 0x1af1160u;
        /* 42d9e9 call 0x424350 */
        CALL(sub_424350, 0x424350u, 0x42d9eeu, 0, 0);
        /* 42d9ee pop edi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        edi = t15;
        /* 42d9ef pop esi */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        esi = t16;
        /* 42d9f0 pop ebx */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        ebx = t17;
        /* 42d9f1 mov esp, ebp */
        esp = ebp;
        /* 42d9f3 pop ebp */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        ebp = t18;
        /* 42d9f4 ret  */
        esp += 4;
        goto out;
        L_42d8fb: COVX(0x42d8fb);
        /* 42d8fb mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 42d8ff mov ebx, 0x1934890 */
        ebx = 0x1934890u;
        goto L_42d904;
        L_42d904: COVX(0x42d904);
        /* 42d904 mov ecx, dword ptr [0x1a557bc] */
        ecx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 42d90a mov eax, 0xaaaaaaab */
        eax = 0xaaaaaaabu;
        /* 42d90f mul dword ptr [esp + 0x10] */
        const uint64_t t19 = (uint64_t)eax * rd32((gp(g, esp) + 0x10));
        eax = (uint32_t)t19; edx = (uint32_t)((uint64_t)t19 >> 32);
        /* 42d913 mov eax, edx */
        eax = edx;
        /* 42d915 shr eax */
        const uint32_t t20 = (uint32_t)(eax >> 1);
        eax = t20;
        /* 42d917 shl eax, 0x6 */
        const uint32_t t21 = (uint32_t)(eax << 6);
        eax = t21;
        /* 42d91a add eax, 0x1af1160 */
        const uint32_t t22 = (uint32_t)(eax + 0x1af1160u);
        eax = t22;
        /* 42d91f push ecx */
        const uint32_t t23 = ecx;
        esp -= 4; wr32(gp(g, esp), t23);
        /* 42d920 call 0x424350 */
        CALL(sub_424350, 0x424350u, 0x42d925u, 0, 0);
        /* 42d925 lea edx, [ebx - 0x8] */
        edx = (uint32_t)(ebx + 0xfffffff8u);
        /* 42d928 test edx, edx */
        const uint32_t t24 = (edx & edx);
        /* 42d92a je 0x42d997 */
        if (t24 == 0) {
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_42d997;
        }
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_42d92c;
        L_42d997: COVX(0x42d997);
        /* 42d997 mov eax, dword ptr [0x193475c] */
        eax = rd32(g + (uint32_t)(0x193475cu));
        /* 42d99c mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42d9a1 lea esi, [esp + 0x18] */
        esi = (uint32_t)(esp + 0x18u);
        /* 42d9a5 mov edi, 0x1af14e0 */
        edi = 0x1af14e0u;
        /* 42d9aa rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 42d9ac mov esi, dword ptr [esp + 0x14] */
        esi = rd32((gp(g, esp) + 0x14));
        /* 42d9b0 mov ecx, dword ptr [eax + 4*esi] */
        ecx = rd32(g + (uint32_t)(eax + 4*esi));
        /* 42d9b3 push ecx */
        const uint32_t t25 = ecx;
        esp -= 4; wr32(gp(g, esp), t25);
        /* 42d9b4 call dword ptr [0x1934764] */
        const uint32_t t26 = rd32(g + (uint32_t)(0x1934764u));
        CALLI(t26, 0x42d9bau, 0, 0);
        /* 42d9ba add dword ptr [esp + 0x14], 0x3 */
        const uint32_t t27 = (uint32_t)(rd32((gp(g, esp) + 0x14)) + 0x3u);
        wr32((gp(g, esp) + 0x14), t27);
        /* 42d9bf inc esi */
        const uint32_t t28 = (uint32_t)(esi + 1u);
        esi = t28;
        /* 42d9c0 add esp, 0x4 */
        const uint32_t t29 = (uint32_t)(esp + 0x4u);
        esp = t29;
        /* 42d9c3 add ebx, 0x30 */
        const uint32_t t30 = (uint32_t)(ebx + 0x30u);
        ebx = t30;
        /* 42d9c6 mov dword ptr [esp + 0x14], esi */
        wr32((gp(g, esp) + 0x14), esi);
        /* 42d9ca cmp esi, dword ptr [ebp + 0x8] */
        const uint32_t t31 = esi;
        const uint32_t t32 = rd32((gp(g, ebp) + 0x8));
        /* 42d9cd jb 0x42d904 */
        if (t31 < t32) {
        fl_z = (uint32_t)t31 == (uint32_t)t32; fl_s = ((int32_t)(uint32_t)(t31 - t32) < 0);
        goto L_42d904;
        }
        fl_z = (uint32_t)t31 == (uint32_t)t32; fl_s = ((int32_t)(uint32_t)(t31 - t32) < 0);
        goto L_42d9d3;
        L_42d92c: COVX(0x42d92c);
        /* 42d92c fld dword ptr [ebx - 0x8] */
        const double t33 = (double)ldf((gp(g, ebx) - 0x8));
        /* 42d92f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t33);
        /* 42d933 fld dword ptr [ebx - 0x4] */
        const double t34 = (double)ldf((gp(g, ebx) - 0x4));
        /* 42d936 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t34);
        /* 42d93a fld dword ptr [ebx] */
        const double t35 = (double)ldf(gp(g, ebx));
        /* 42d93c fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t35);
        /* 42d940 fld dword ptr [ebx + 0x4] */
        const double t36 = (double)ldf((gp(g, ebx) + 0x4));
        /* 42d943 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t36);
        /* 42d947 fld dword ptr [ebx + 0x8] */
        const double t37 = (double)ldf((gp(g, ebx) + 0x8));
        /* 42d94a fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t37);
        /* 42d94e fld dword ptr [ebx + 0xc] */
        const double t38 = (double)ldf((gp(g, ebx) + 0xc));
        /* 42d951 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t38);
        /* 42d955 fld dword ptr [ebx + 0x10] */
        const double t39 = (double)ldf((gp(g, ebx) + 0x10));
        /* 42d958 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t39);
        /* 42d95c fld dword ptr [ebx + 0x14] */
        const double t40 = (double)ldf((gp(g, ebx) + 0x14));
        /* 42d95f fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t40);
        /* 42d963 fld dword ptr [ebx + 0x18] */
        const double t41 = (double)ldf((gp(g, ebx) + 0x18));
        /* 42d966 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t41);
        /* 42d96a fld dword ptr [ebx + 0x1c] */
        const double t42 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 42d96d fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t42);
        /* 42d971 fld dword ptr [ebx + 0x20] */
        const double t43 = (double)ldf((gp(g, ebx) + 0x20));
        /* 42d974 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t43);
        /* 42d978 fld dword ptr [ebx + 0x24] */
        const double t44 = (double)ldf((gp(g, ebx) + 0x24));
        /* 42d97b fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t44);
        /* 42d97f fld dword ptr [0x8af004] */
        const double t45 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42d985 fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t45);
        /* 42d989 fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t45);
        /* 42d98d fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t45);
        /* 42d991 fld1  */
        /* 42d993 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)1.0);
        goto L_42d997;
    
out:
    X86C_EPILOGUE
}
void *sub_42b530(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42B530U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_42b530(s, g, SELF, 1); else body_42b530(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_42b580(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_42b580: COVX(0x42b580);
        /* 42b580 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 42b584 push eax */
        const uint32_t t0 = eax;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42b585 call 0x42d790 */
        CALL(sub_42d790, 0x42d790u, 0x42b58au, 0, 0);
        /* 42b58a add esp, 0x4 */
        const uint32_t t1 = (uint32_t)(esp + 0x4u);
        esp = t1;
        /* 42b58d mov eax, 0x1 */
        eax = 0x1u;
        /* 42b592 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_42b580(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42B580U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_42b580(s, g, SELF, 1); else body_42b580(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_42dc20(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_42dc20: COVX(0x42dc20);
        /* 42dc20 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42dc21 mov ebp, esp */
        ebp = esp;
        /* 42dc23 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 42dc26 push ecx */
        const uint32_t t2 = ecx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 42dc27 push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 42dc28 mov ebx, dword ptr [ebp + 0x8] */
        ebx = rd32((gp(g, ebp) + 0x8));
        /* 42dc2b push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42dc2c push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42dc2d lea ecx, [ecx] */
        ecx = (uint32_t)(ecx);
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_42dc30;
        L_42dc30: COVX(0x42dc30);
        /* 42dc30 mov edx, dword ptr [ebx] */
        edx = rd32(gp(g, ebx));
        /* 42dc32 mov dword ptr [esp + 0xc], edx */
        wr32((gp(g, esp) + 0xc), edx);
        /* 42dc36 test edx, 0x800 */
        const uint32_t t6 = (edx & 0x800u);
        /* 42dc3c je 0x42dc50 */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_42dc50;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_42dc3e;
        L_42dc50: COVX(0x42dc50);
        /* 42dc50 mov eax, edx */
        eax = edx;
        /* 42dc52 and eax, 0x7 */
        const uint32_t t7 = (uint32_t)(eax & 0x7u);
        eax = t7;
        /* 42dc55 cmp al, 0x7 */
        const uint32_t t8 = ((eax >> 0) & 0xFFu);
        const uint32_t t9 = 0x7u;
        /* 42dc57 jne 0x42dc8a */
        if ((uint8_t)t8 != (uint8_t)t9) {
        fl_z = (uint8_t)t8 == (uint8_t)t9; fl_s = ((int8_t)(uint8_t)(t8 - t9) < 0);
        goto L_42dc8a;
        }
        fl_z = (uint8_t)t8 == (uint8_t)t9; fl_s = ((int8_t)(uint8_t)(t8 - t9) < 0);
        goto L_42dc59;
        L_42dc3e: COVX(0x42dc3e);
        /* 42dc3e mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42dc44 mov ecx, 0xc */
        ecx = 0xcu;
        /* 42dc49 mov edi, 0x1934a90 */
        edi = 0x1934a90u;
        /* 42dc4e rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        goto L_42dc50;
        L_42dc8a: COVX(0x42dc8a);
        /* 42dc8a mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42dc8f add eax, 0x30 */
        const uint32_t t10 = (uint32_t)(eax + 0x30u);
        eax = t10;
        /* 42dc92 cmp eax, dword ptr [0x2670588] */
        const uint32_t t11 = eax;
        const uint32_t t12 = rd32(g + (uint32_t)(0x2670588u));
        /* 42dc98 ja 0x42dcae */
        if (t11 > t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_42dcae;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_42dc9a;
        L_42dc59: COVX(0x42dc59);
        /* 42dc59 test dl, 0x8 */
        const uint32_t t13 = (((edx >> 0) & 0xFFu) & 0x8u);
        /* 42dc5c jne 0x42dc6c */
        if (t13 != 0) {
        fl_z = t13 == 0; fl_s = ((int8_t)t13 < 0);
        goto L_42dc6c;
        }
        fl_z = t13 == 0; fl_s = ((int8_t)t13 < 0);
        goto L_42dc5e;
        L_42dcae: COVX(0x42dcae);
        /* 42dcae test dl, 0x1 */
        const uint32_t t14 = (((edx >> 0) & 0xFFu) & 0x1u);
        /* 42dcb1 jne 0x42dcd7 */
        if (t14 != 0) {
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_42dcd7;
        }
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_42dcb3;
        L_42dc9a: COVX(0x42dc9a);
        /* 42dc9a mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42dca0 mov ecx, 0xc */
        ecx = 0xcu;
        /* 42dca5 mov edi, eax */
        edi = eax;
        /* 42dca7 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 42dca9 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_42dcae;
        L_42dc6c: COVX(0x42dc6c);
        /* 42dc6c test dl, 0x10 */
        const uint32_t t15 = (((edx >> 0) & 0xFFu) & 0x10u);
        /* 42dc6f jne 0x42dd79 */
        if (t15 != 0) {
        fl_z = t15 == 0; fl_s = ((int8_t)t15 < 0);
        goto L_42dd79;
        }
        fl_z = t15 == 0; fl_s = ((int8_t)t15 < 0);
        goto L_42dc75;
        L_42dc5e: COVX(0x42dc5e);
        /* 42dc5e mov ecx, dword ptr [ebx + 0x4] */
        ecx = rd32((gp(g, ebx) + 0x4));
        /* 42dc61 push ecx */
        const uint32_t t16 = ecx;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 42dc62 call dword ptr [ebp + 0xc] */
        const uint32_t t17 = rd32((gp(g, ebp) + 0xc));
        CALLI(t17, 0x42dc65u, 0, 0);
        /* 42dc65 mov edx, dword ptr [esp + 0x10] */
        edx = rd32((gp(g, esp) + 0x10));
        /* 42dc69 add esp, 0x4 */
        const uint32_t t18 = (uint32_t)(esp + 0x4u);
        esp = t18;
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_42dc6c;
        L_42dcd7: COVX(0x42dcd7);
        /* 42dcd7 test dl, 0x2 */
        const uint32_t t19 = (((edx >> 0) & 0xFFu) & 0x2u);
        /* 42dcda jne 0x42dd14 */
        if (t19 != 0) {
        fl_z = t19 == 0; fl_s = ((int8_t)t19 < 0);
        goto L_42dd14;
        }
        fl_z = t19 == 0; fl_s = ((int8_t)t19 < 0);
        goto L_42dcdc;
        L_42dcb3: COVX(0x42dcb3);
        /* 42dcb3 fld dword ptr [ebx + 0x10] */
        const double t20 = (double)ldf((gp(g, ebx) + 0x10));
        /* 42dcb6 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42dcbb sub esp, 0xc */
        const uint32_t t21 = (uint32_t)(esp - 0xcu);
        const uint32_t t22 = esp;
        esp = t21;
        /* 42dcbe fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t20);
        /* 42dcc2 fld dword ptr [ebx + 0xc] */
        const double t23 = (double)ldf((gp(g, ebx) + 0xc));
        /* 42dcc5 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t23);
        /* 42dcc9 fld dword ptr [ebx + 0x8] */
        const double t24 = (double)ldf((gp(g, ebx) + 0x8));
        /* 42dccc fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t24);
        /* 42dccf call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x42dcd4u, 0, 0);
        /* 42dcd4 add esp, 0xc */
        const uint32_t t25 = (uint32_t)(esp + 0xcu);
        esp = t25;
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_42dcd7;
        L_42dd79: COVX(0x42dd79);
        /* 42dd79 mov ebx, dword ptr [ebx + 0x30] */
        ebx = rd32((gp(g, ebx) + 0x30));
        /* 42dd7c test ebx, ebx */
        const uint32_t t26 = (ebx & ebx);
        /* 42dd7e jne 0x42dc30 */
        if (t26 != 0) {
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_42dc30;
        }
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_42dd84;
        L_42dc75: COVX(0x42dc75);
        /* 42dc75 mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 42dc78 mov eax, dword ptr [ebx + 0x2c] */
        eax = rd32((gp(g, ebx) + 0x2c));
        /* 42dc7b push edx */
        const uint32_t t27 = edx;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 42dc7c push eax */
        const uint32_t t28 = eax;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 42dc7d call 0x42dc20 */
        CALL(sub_42dc20, 0x42dc20u, 0x42dc82u, 0, 0);
        /* 42dc82 add esp, 0x8 */
        const uint32_t t29 = (uint32_t)(esp + 0x8u);
        esp = t29;
        /* 42dc85 jmp 0x42dd79 */
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_42dd79;
        L_42dd14: COVX(0x42dd14);
        /* 42dd14 test dl, 0x4 */
        const uint32_t t30 = (((edx >> 0) & 0xFFu) & 0x4u);
        /* 42dd17 jne 0x42dd3c */
        if (t30 != 0) {
        fl_z = t30 == 0; fl_s = ((int8_t)t30 < 0);
        goto L_42dd3c;
        }
        fl_z = t30 == 0; fl_s = ((int8_t)t30 < 0);
        goto L_42dd19;
        L_42dcdc: COVX(0x42dcdc);
        /* 42dcdc test edx, 0x1000 */
        const uint32_t t31 = (edx & 0x1000u);
        /* 42dce2 je 0x42dceb */
        if (t31 == 0) {
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_42dceb;
        }
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_42dce4;
        L_42dd84: COVX(0x42dd84);
        /* 42dd84 pop edi */
        const uint32_t t32 = rd32(gp(g, esp));
        esp += 4;
        edi = t32;
        /* 42dd85 pop esi */
        const uint32_t t33 = rd32(gp(g, esp));
        esp += 4;
        esi = t33;
        /* 42dd86 pop ebx */
        const uint32_t t34 = rd32(gp(g, esp));
        esp += 4;
        ebx = t34;
        /* 42dd87 mov esp, ebp */
        esp = ebp;
        /* 42dd89 pop ebp */
        const uint32_t t35 = rd32(gp(g, esp));
        esp += 4;
        ebp = t35;
        /* 42dd8a ret  */
        esp += 4;
        goto out;
        L_42dd3c: COVX(0x42dd3c);
        /* 42dd3c test dl, 0x8 */
        const uint32_t t36 = (((edx >> 0) & 0xFFu) & 0x8u);
        /* 42dd3f jne 0x42dd4f */
        if (t36 != 0) {
        fl_z = t36 == 0; fl_s = ((int8_t)t36 < 0);
        goto L_42dd4f;
        }
        fl_z = t36 == 0; fl_s = ((int8_t)t36 < 0);
        goto L_42dd41;
        L_42dd19: COVX(0x42dd19);
        /* 42dd19 fld dword ptr [ebx + 0x28] */
        const double t37 = (double)ldf((gp(g, ebx) + 0x28));
        /* 42dd1c sub esp, 0xc */
        const uint32_t t38 = (uint32_t)(esp - 0xcu);
        const uint32_t t39 = esp;
        esp = t38;
        /* 42dd1f fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t37);
        /* 42dd23 fld dword ptr [ebx + 0x24] */
        const double t40 = (double)ldf((gp(g, ebx) + 0x24));
        /* 42dd26 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t40);
        /* 42dd2a fld dword ptr [ebx + 0x20] */
        const double t41 = (double)ldf((gp(g, ebx) + 0x20));
        /* 42dd2d fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t41);
        /* 42dd30 call 0x427750 */
        CALL(sub_427750, 0x427750u, 0x42dd35u, 0, 0);
        /* 42dd35 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 42dd39 add esp, 0xc */
        const uint32_t t42 = (uint32_t)(esp + 0xcu);
        esp = t42;
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_42dd3c;
        L_42dceb: COVX(0x42dceb);
        /* 42dceb lea eax, [ebx + 0x14] */
        eax = (uint32_t)(ebx + 0x14u);
        /* 42dcee test edx, 0x400 */
        const uint32_t t43 = (edx & 0x400u);
        /* 42dcf4 je 0x42dd04 */
        if (t43 == 0) {
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_42dd04;
        }
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_42dcf6;
        L_42dce4: COVX(0x42dce4);
        /* 42dce4 call 0x42dbc0 */
        CALL(sub_42dbc0, 0x42dbc0u, 0x42dce9u, 0, 0);
        /* 42dce9 jmp 0x42dd14 */
        goto L_42dd14;
        L_42dd4f: COVX(0x42dd4f);
        /* 42dd4f test dl, 0x10 */
        const uint32_t t44 = (((edx >> 0) & 0xFFu) & 0x10u);
        /* 42dd52 jne 0x42dd64 */
        if (t44 != 0) {
        fl_z = t44 == 0; fl_s = ((int8_t)t44 < 0);
        goto L_42dd64;
        }
        fl_z = t44 == 0; fl_s = ((int8_t)t44 < 0);
        goto L_42dd54;
        L_42dd41: COVX(0x42dd41);
        /* 42dd41 mov ecx, dword ptr [ebx + 0x4] */
        ecx = rd32((gp(g, ebx) + 0x4));
        /* 42dd44 push ecx */
        const uint32_t t45 = ecx;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 42dd45 call dword ptr [ebp + 0xc] */
        const uint32_t t46 = rd32((gp(g, ebp) + 0xc));
        CALLI(t46, 0x42dd48u, 0, 0);
        /* 42dd48 mov edx, dword ptr [esp + 0x10] */
        edx = rd32((gp(g, esp) + 0x10));
        /* 42dd4c add esp, 0x4 */
        const uint32_t t47 = (uint32_t)(esp + 0x4u);
        esp = t47;
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_42dd4f;
        L_42dd04: COVX(0x42dd04);
        /* 42dd04 and edx, 0x20 */
        const uint32_t t48 = (uint32_t)(edx & 0x20u);
        edx = t48;
        /* 42dd07 push edx */
        const uint32_t t49 = edx;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 42dd08 call 0x4277b0 */
        CALL(sub_4277b0, 0x4277b0u, 0x42dd0du, 0, 0);
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_42dd0d;
        L_42dcf6: COVX(0x42dcf6);
        /* 42dcf6 fld dword ptr [ebx + 0x34] */
        const double t50 = (double)ldf((gp(g, ebx) + 0x34));
        /* 42dcf9 push ecx */
        const uint32_t t51 = ecx;
        esp -= 4; wr32(gp(g, esp), t51);
        /* 42dcfa fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t50);
        /* 42dcfd call 0x42f7a0 */
        CALL(sub_42f7a0, 0x42f7a0u, 0x42dd02u, 0, 0);
        /* 42dd02 jmp 0x42dd0d */
        goto L_42dd0d;
        L_42dd64: COVX(0x42dd64);
        /* 42dd64 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42dd69 add eax, -0x30 */
        const uint32_t t52 = (uint32_t)(eax + 0xffffffd0u);
        eax = t52;
        /* 42dd6c cmp eax, dword ptr [0x267053c] */
        const uint32_t t53 = eax;
        const uint32_t t54 = rd32(g + (uint32_t)(0x267053cu));
        /* 42dd72 jb 0x42dd79 */
        if (t53 < t54) {
        fl_z = (uint32_t)t53 == (uint32_t)t54; fl_s = ((int32_t)(uint32_t)(t53 - t54) < 0);
        goto L_42dd79;
        }
        fl_z = (uint32_t)t53 == (uint32_t)t54; fl_s = ((int32_t)(uint32_t)(t53 - t54) < 0);
        goto L_42dd74;
        L_42dd54: COVX(0x42dd54);
        /* 42dd54 mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 42dd57 mov eax, dword ptr [ebx + 0x2c] */
        eax = rd32((gp(g, ebx) + 0x2c));
        /* 42dd5a push edx */
        const uint32_t t55 = edx;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 42dd5b push eax */
        const uint32_t t56 = eax;
        esp -= 4; wr32(gp(g, esp), t56);
        /* 42dd5c call 0x42dc20 */
        CALL(sub_42dc20, 0x42dc20u, 0x42dd61u, 0, 0);
        /* 42dd61 add esp, 0x8 */
        const uint32_t t57 = (uint32_t)(esp + 0x8u);
        esp = t57;
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_42dd64;
        L_42dd0d: COVX(0x42dd0d);
        /* 42dd0d mov edx, dword ptr [esp + 0x10] */
        edx = rd32((gp(g, esp) + 0x10));
        /* 42dd11 add esp, 0x4 */
        const uint32_t t58 = (uint32_t)(esp + 0x4u);
        esp = t58;
        fl_z = t58 == 0; fl_s = ((int32_t)t58 < 0);
        goto L_42dd14;
        L_42dd74: COVX(0x42dd74);
        /* 42dd74 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_42dd79;
    
out:
    X86C_EPILOGUE
}
void *sub_42dc20(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42DC20U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_42dc20(s, g, SELF, 1); else body_42dc20(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_42d790(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_42d790: COVX(0x42d790);
        /* 42d790 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42d791 mov ebp, esp */
        ebp = esp;
        /* 42d793 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 42d796 sub esp, 0xa4 */
        const uint32_t t2 = (uint32_t)(esp - 0xa4u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 42d79c mov eax, dword ptr [0x1934760] */
        eax = rd32(g + (uint32_t)(0x1934760u));
        /* 42d7a1 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42d7a2 push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42d7a3 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42d7a9 lea eax, [eax + 2*eax] */
        eax = (uint32_t)(eax + 2*eax);
        /* 42d7ac push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 42d7ad push eax */
        const uint32_t t7 = eax;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 42d7ae mov ecx, esi */
        ecx = esi;
        /* 42d7b0 mov dword ptr [esp + 0x10], esi */
        wr32((gp(g, esp) + 0x10), esi);
        /* 42d7b4 call 0x41fde0 */
        CALL(sub_41fde0, 0x41fde0u, 0x42d7b9u, 0, 0);
        /* 42d7b9 add esp, 0x4 */
        const uint32_t t8 = (uint32_t)(esp + 0x4u);
        esp = t8;
        /* 42d7bc mov ecx, esi */
        ecx = esi;
        /* 42d7be lea eax, [esp + 0x70] */
        eax = (uint32_t)(esp + 0x70u);
        /* 42d7c2 call 0x426bf0 */
        CALL(sub_426bf0, 0x426bf0u, 0x42d7c7u, 0, 0);
        /* 42d7c7 fld dword ptr [0xe9923c] */
        const double t9 = (double)ldf(g + (uint32_t)(0xe9923cu));
        /* 42d7cd mov ebx, dword ptr [0x1934760] */
        ebx = rd32(g + (uint32_t)(0x1934760u));
        /* 42d7d3 fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t9);
        /* 42d7d7 fld dword ptr [0x8af004] */
        const double t10 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42d7dd lea ecx, [ebx + 2*ebx] */
        ecx = (uint32_t)(ebx + 2*ebx);
        /* 42d7e0 fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t10);
        /* 42d7e4 mov eax, 0xaaaaaaab */
        eax = 0xaaaaaaabu;
        /* 42d7e9 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t10);
        /* 42d7ed mul ecx */
        const uint64_t t11 = (uint64_t)eax * ecx;
        eax = (uint32_t)t11; edx = (uint32_t)((uint64_t)t11 >> 32);
        /* 42d7ef fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t10);
        /* 42d7f3 fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t10);
        /* 42d7f7 fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t10);
        /* 42d7fb fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t10);
        /* 42d7ff fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t10);
        /* 42d803 fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t10);
        /* 42d807 fst dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t10);
        /* 42d80b fst dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t10);
        /* 42d80f fxch st(1) */
        /* 42d811 mov edi, edx */
        edi = edx;
        /* 42d813 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t9);
        /* 42d817 shr edi */
        const uint32_t t12 = (uint32_t)(edi >> 1);
        edi = t12;
        /* 42d819 fld1  */
        /* 42d81b shl edi, 0x6 */
        const uint32_t t13 = (uint32_t)(edi << 6);
        edi = t13;
        /* 42d81e fst dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)1.0);
        /* 42d822 add edi, 0x1af1160 */
        const uint32_t t14 = (uint32_t)(edi + 0x1af1160u);
        edi = t14;
        /* 42d828 fxch st(1) */
        /* 42d82a mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42d82f fst dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t10);
        /* 42d833 lea esi, [esp + 0x70] */
        esi = (uint32_t)(esp + 0x70u);
        /* 42d837 fst dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t10);
        /* 42d83b lea edx, [esp + 0x70] */
        edx = (uint32_t)(esp + 0x70u);
        /* 42d83f fld dword ptr [0x165dfd4] */
        const double t15 = (double)ldf(g + (uint32_t)(0x165dfd4u));
        /* 42d845 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 42d847 fst dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t15);
        /* 42d84b fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t15);
        /* 42d84f fst dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t10);
        /* 42d853 fst dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t10);
        /* 42d857 fst dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t10);
        /* 42d85b fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t10);
        /* 42d85f fst dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)1.0);
        /* 42d863 fst dword ptr [esp + 0x68] */
        stf((gp(g, esp) + 0x68), (float)1.0);
        /* 42d867 fstp dword ptr [esp + 0x6c] */
        stf((gp(g, esp) + 0x6c), (float)1.0);
        /* 42d86b mov ecx, dword ptr [esp + 0xc] */
        ecx = rd32((gp(g, esp) + 0xc));
        /* 42d86f push edx */
        const uint32_t t16 = edx;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 42d870 call 0x427040 */
        CALL(sub_427040, 0x427040u, 0x42d875u, 0, 0);
        /* 42d875 lea eax, [esp + 0x74] */
        eax = (uint32_t)(esp + 0x74u);
        /* 42d879 add esp, 0x4 */
        const uint32_t t17 = (uint32_t)(esp + 0x4u);
        esp = t17;
        /* 42d87c mov ecx, eax */
        ecx = eax;
        /* 42d87e call 0x427090 */
        CALL(sub_427090, 0x427090u, 0x42d883u, 0, 0);
        /* 42d883 mov edx, eax */
        edx = eax;
        /* 42d885 mov ecx, eax */
        ecx = eax;
        /* 42d887 lea eax, [esp + 0x10] */
        eax = (uint32_t)(esp + 0x10u);
        /* 42d88b call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x42d890u, 0, 0);
        /* 42d890 lea edx, [ebx + 2*ebx] */
        edx = (uint32_t)(ebx + 2*ebx);
        /* 42d893 shl edx, 0x4 */
        const uint32_t t18 = (uint32_t)(edx << 4);
        edx = t18;
        /* 42d896 add edx, 0x1934888 */
        const uint32_t t19 = (uint32_t)(edx + 0x1934888u);
        edx = t19;
        /* 42d89c lea ecx, [esp + 0x70] */
        ecx = (uint32_t)(esp + 0x70u);
        /* 42d8a0 lea eax, [esp + 0x40] */
        eax = (uint32_t)(esp + 0x40u);
        /* 42d8a4 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x42d8a9u, 0, 0);
        /* 42d8a9 mov eax, dword ptr [0x193475c] */
        eax = rd32(g + (uint32_t)(0x193475cu));
        /* 42d8ae mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 42d8b1 mov dword ptr [eax + 4*ebx], ecx */
        wr32(g + (uint32_t)(eax + 4*ebx), ecx);
        /* 42d8b4 mov eax, dword ptr [0x1934760] */
        eax = rd32(g + (uint32_t)(0x1934760u));
        /* 42d8b9 inc eax */
        const uint32_t t20 = (uint32_t)(eax + 1u);
        eax = t20;
        /* 42d8ba mov dword ptr [0x1934760], eax */
        wr32(g + (uint32_t)(0x1934760u), eax);
        /* 42d8bf cmp eax, 0xa */
        const uint32_t t21 = eax;
        const uint32_t t22 = 0xau;
        /* 42d8c2 jne 0x42d8d7 */
        if (t21 != t22) {
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_42d8d7;
        }
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_42d8c4;
        L_42d8d7: COVX(0x42d8d7);
        /* 42d8d7 pop edi */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        edi = t23;
        /* 42d8d8 pop esi */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        esi = t24;
        /* 42d8d9 pop ebx */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        ebx = t25;
        /* 42d8da mov esp, ebp */
        esp = ebp;
        /* 42d8dc pop ebp */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        ebp = t26;
        /* 42d8dd ret  */
        esp += 4;
        goto out;
        L_42d8c4: COVX(0x42d8c4);
        /* 42d8c4 push eax */
        const uint32_t t27 = eax;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 42d8c5 call 0x42d8e0 */
        CALL(sub_42d8e0, 0x42d8e0u, 0x42d8cau, 0, 0);
        /* 42d8ca add esp, 0x4 */
        const uint32_t t28 = (uint32_t)(esp + 0x4u);
        esp = t28;
        /* 42d8cd mov dword ptr [0x1934760], 0x0 */
        wr32(g + (uint32_t)(0x1934760u), 0x0u);
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_42d8d7;
    
out:
    X86C_EPILOGUE
}
void *sub_42d790(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42D790U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_42d790(s, g, SELF, 1); else body_42d790(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_42d8e0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_42d8e0: COVX(0x42d8e0);
        /* 42d8e0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42d8e1 mov ebp, esp */
        ebp = esp;
        /* 42d8e3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 42d8e6 sub esp, 0x4c */
        const uint32_t t2 = (uint32_t)(esp - 0x4cu);
        const uint32_t t3 = esp;
        esp = t2;
        /* 42d8e9 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42d8ea xor eax, eax */
        eax = 0u;
        /* 42d8ec push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42d8ed push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 42d8ee mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 42d8f2 cmp dword ptr [ebp + 0x8], eax */
        const uint32_t t7 = rd32((gp(g, ebp) + 0x8));
        const uint32_t t8 = eax;
        /* 42d8f5 jbe 0x42d9d3 */
        if (t7 <= t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_42d9d3;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_42d8fb;
        L_42d9d3: COVX(0x42d9d3);
        /* 42d9d3 mov edx, dword ptr [0x1a557bc] */
        edx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 42d9d9 and dword ptr [0x25f02d8], 0xffefffff */
        const uint32_t t9 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffefffffu);
        wr32(g + (uint32_t)(0x25f02d8u), t9);
        /* 42d9e3 push edx */
        const uint32_t t10 = edx;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 42d9e4 mov eax, 0x1af1160 */
        eax = 0x1af1160u;
        /* 42d9e9 call 0x424350 */
        CALL(sub_424350, 0x424350u, 0x42d9eeu, 0, 0);
        /* 42d9ee pop edi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        edi = t11;
        /* 42d9ef pop esi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        esi = t12;
        /* 42d9f0 pop ebx */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebx = t13;
        /* 42d9f1 mov esp, ebp */
        esp = ebp;
        /* 42d9f3 pop ebp */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebp = t14;
        /* 42d9f4 ret  */
        esp += 4;
        goto out;
        L_42d8fb: COVX(0x42d8fb);
        /* 42d8fb mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 42d8ff mov ebx, 0x1934890 */
        ebx = 0x1934890u;
        goto L_42d904;
        L_42d904: COVX(0x42d904);
        /* 42d904 mov ecx, dword ptr [0x1a557bc] */
        ecx = rd32(g + (uint32_t)(0x1a557bcu));
        /* 42d90a mov eax, 0xaaaaaaab */
        eax = 0xaaaaaaabu;
        /* 42d90f mul dword ptr [esp + 0x10] */
        const uint64_t t15 = (uint64_t)eax * rd32((gp(g, esp) + 0x10));
        eax = (uint32_t)t15; edx = (uint32_t)((uint64_t)t15 >> 32);
        /* 42d913 mov eax, edx */
        eax = edx;
        /* 42d915 shr eax */
        const uint32_t t16 = (uint32_t)(eax >> 1);
        eax = t16;
        /* 42d917 shl eax, 0x6 */
        const uint32_t t17 = (uint32_t)(eax << 6);
        eax = t17;
        /* 42d91a add eax, 0x1af1160 */
        const uint32_t t18 = (uint32_t)(eax + 0x1af1160u);
        eax = t18;
        /* 42d91f push ecx */
        const uint32_t t19 = ecx;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 42d920 call 0x424350 */
        CALL(sub_424350, 0x424350u, 0x42d925u, 0, 0);
        /* 42d925 lea edx, [ebx - 0x8] */
        edx = (uint32_t)(ebx + 0xfffffff8u);
        /* 42d928 test edx, edx */
        const uint32_t t20 = (edx & edx);
        /* 42d92a je 0x42d997 */
        if (t20 == 0) {
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_42d997;
        }
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_42d92c;
        L_42d997: COVX(0x42d997);
        /* 42d997 mov eax, dword ptr [0x193475c] */
        eax = rd32(g + (uint32_t)(0x193475cu));
        /* 42d99c mov ecx, 0x10 */
        ecx = 0x10u;
        /* 42d9a1 lea esi, [esp + 0x18] */
        esi = (uint32_t)(esp + 0x18u);
        /* 42d9a5 mov edi, 0x1af14e0 */
        edi = 0x1af14e0u;
        /* 42d9aa rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 42d9ac mov esi, dword ptr [esp + 0x14] */
        esi = rd32((gp(g, esp) + 0x14));
        /* 42d9b0 mov ecx, dword ptr [eax + 4*esi] */
        ecx = rd32(g + (uint32_t)(eax + 4*esi));
        /* 42d9b3 push ecx */
        const uint32_t t21 = ecx;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 42d9b4 call dword ptr [0x1934764] */
        const uint32_t t22 = rd32(g + (uint32_t)(0x1934764u));
        CALLI(t22, 0x42d9bau, 0, 0);
        /* 42d9ba add dword ptr [esp + 0x14], 0x3 */
        const uint32_t t23 = (uint32_t)(rd32((gp(g, esp) + 0x14)) + 0x3u);
        wr32((gp(g, esp) + 0x14), t23);
        /* 42d9bf inc esi */
        const uint32_t t24 = (uint32_t)(esi + 1u);
        esi = t24;
        /* 42d9c0 add esp, 0x4 */
        const uint32_t t25 = (uint32_t)(esp + 0x4u);
        esp = t25;
        /* 42d9c3 add ebx, 0x30 */
        const uint32_t t26 = (uint32_t)(ebx + 0x30u);
        ebx = t26;
        /* 42d9c6 mov dword ptr [esp + 0x14], esi */
        wr32((gp(g, esp) + 0x14), esi);
        /* 42d9ca cmp esi, dword ptr [ebp + 0x8] */
        const uint32_t t27 = esi;
        const uint32_t t28 = rd32((gp(g, ebp) + 0x8));
        /* 42d9cd jb 0x42d904 */
        if (t27 < t28) {
        fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
        goto L_42d904;
        }
        fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
        goto L_42d9d3;
        L_42d92c: COVX(0x42d92c);
        /* 42d92c fld dword ptr [ebx - 0x8] */
        const double t29 = (double)ldf((gp(g, ebx) - 0x8));
        /* 42d92f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t29);
        /* 42d933 fld dword ptr [ebx - 0x4] */
        const double t30 = (double)ldf((gp(g, ebx) - 0x4));
        /* 42d936 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t30);
        /* 42d93a fld dword ptr [ebx] */
        const double t31 = (double)ldf(gp(g, ebx));
        /* 42d93c fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t31);
        /* 42d940 fld dword ptr [ebx + 0x4] */
        const double t32 = (double)ldf((gp(g, ebx) + 0x4));
        /* 42d943 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t32);
        /* 42d947 fld dword ptr [ebx + 0x8] */
        const double t33 = (double)ldf((gp(g, ebx) + 0x8));
        /* 42d94a fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t33);
        /* 42d94e fld dword ptr [ebx + 0xc] */
        const double t34 = (double)ldf((gp(g, ebx) + 0xc));
        /* 42d951 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t34);
        /* 42d955 fld dword ptr [ebx + 0x10] */
        const double t35 = (double)ldf((gp(g, ebx) + 0x10));
        /* 42d958 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t35);
        /* 42d95c fld dword ptr [ebx + 0x14] */
        const double t36 = (double)ldf((gp(g, ebx) + 0x14));
        /* 42d95f fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t36);
        /* 42d963 fld dword ptr [ebx + 0x18] */
        const double t37 = (double)ldf((gp(g, ebx) + 0x18));
        /* 42d966 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t37);
        /* 42d96a fld dword ptr [ebx + 0x1c] */
        const double t38 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 42d96d fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t38);
        /* 42d971 fld dword ptr [ebx + 0x20] */
        const double t39 = (double)ldf((gp(g, ebx) + 0x20));
        /* 42d974 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t39);
        /* 42d978 fld dword ptr [ebx + 0x24] */
        const double t40 = (double)ldf((gp(g, ebx) + 0x24));
        /* 42d97b fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t40);
        /* 42d97f fld dword ptr [0x8af004] */
        const double t41 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 42d985 fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t41);
        /* 42d989 fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t41);
        /* 42d98d fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t41);
        /* 42d991 fld1  */
        /* 42d993 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)1.0);
        goto L_42d997;
    
out:
    X86C_EPILOGUE
}
void *sub_42d8e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42D8E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_42d8e0(s, g, SELF, 1); else body_42d8e0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_580940(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_580940: COVX(0x580940);
        /* 580940 sub esp, 0x34 */
        const uint32_t t0 = (uint32_t)(esp - 0x34u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 580943 mov edx, dword ptr [esp + 0x38] */
        edx = rd32((gp(g, esp) + 0x38));
        /* 580947 mov eax, dword ptr [0x2670544] */
        eax = rd32(g + (uint32_t)(0x2670544u));
        /* 58094c push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 58094d mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 580953 push ebp */
        const uint32_t t3 = ebp;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 580954 mov ebp, dword ptr [edx + 0x34] */
        ebp = rd32((gp(g, edx) + 0x34));
        /* 580957 fld dword ptr [ebp + 0x20] */
        const double t4 = (double)ldf((gp(g, ebp) + 0x20));
        /* 58095a mov dword ptr [eax + 0x20], 0x1366b04 */
        wr32((gp(g, eax) + 0x20), 0x1366b04u);
        /* 580961 fadd qword ptr [0x904dc0] */
        const double t5 = R(t4 + ldd(g + (uint32_t)(0x904dc0u)));
        /* 580967 lea eax, [ebx + 0x30] */
        eax = (uint32_t)(ebx + 0x30u);
        /* 58096a push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 58096b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t5);
        /* 58096f cmp eax, dword ptr [0x2670588] */
        const uint32_t t7 = eax;
        const uint32_t t8 = rd32(g + (uint32_t)(0x2670588u));
        /* 580975 ja 0x58098c */
        if (t7 > t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_58098c;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_580977;
        L_58098c: COVX(0x58098c);
        /* 58098c fld dword ptr [ebp + 0x1c] */
        const double t9 = (double)ldf((gp(g, ebp) + 0x1c));
        /* 58098f sub esp, 0xc */
        const uint32_t t10 = (uint32_t)(esp - 0xcu);
        const uint32_t t11 = esp;
        esp = t10;
        /* 580992 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t9);
        /* 580996 mov eax, ebx */
        eax = ebx;
        /* 580998 fld dword ptr [ebp + 0x18] */
        const double t12 = (double)ldf((gp(g, ebp) + 0x18));
        /* 58099b fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t12);
        /* 58099f fld dword ptr [ebp + 0x14] */
        const double t13 = (double)ldf((gp(g, ebp) + 0x14));
        /* 5809a2 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t13);
        /* 5809a5 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5809aau, 0, 0);
        /* 5809aa mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 5809ad add esp, 0xc */
        const uint32_t t14 = (uint32_t)(esp + 0xcu);
        esp = t14;
        /* 5809b0 test eax, eax */
        const uint32_t t15 = (eax & eax);
        /* 5809b2 je 0x5809c1 */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_5809c1;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_5809b4;
        L_580977: COVX(0x580977);
        /* 580977 push edi */
        const uint32_t t16 = edi;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 580978 mov esi, ebx */
        esi = ebx;
        /* 58097a mov ecx, 0xc */
        ecx = 0xcu;
        /* 58097f mov edi, eax */
        edi = eax;
        /* 580981 mov ebx, eax */
        ebx = eax;
        /* 580983 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 580985 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        /* 58098b pop edi */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        edi = t17;
        goto L_58098c;
        L_5809c1: COVX(0x5809c1);
        /* 5809c1 cmp dword ptr [edx + 0x3c], 0x0 */
        const uint32_t t18 = rd32((gp(g, edx) + 0x3c));
        const uint32_t t19 = 0x0u;
        /* 5809c5 fld dword ptr [0x8af004] */
        const double t20 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5809cb je 0x580a0a */
        if (t18 == t19) {
        { const double n0_ = t20; x[0] = n0_; }
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_580a0a;
        }
        { const double n0_ = t20; x[0] = n0_; }
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_5809cd;
        L_5809b4: COVX(0x5809b4);
        /* 5809b4 push eax */
        const uint32_t t21 = eax;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 5809b5 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x5809bau, 0, 0);
        /* 5809ba mov edx, dword ptr [esp + 0x48] */
        edx = rd32((gp(g, esp) + 0x48));
        /* 5809be add esp, 0x4 */
        const uint32_t t22 = (uint32_t)(esp + 0x4u);
        esp = t22;
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_5809c1;
        L_580a0a: COVX(0x580a0a);
        /* 580a0a sub esp, 0xc */
        const uint32_t t23 = (uint32_t)(esp - 0xcu);
        const uint32_t t24 = esp;
        esp = t23;
        /* 580a0d fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)x[0]);
        /* 580a11 mov eax, ebx */
        eax = ebx;
        /* 580a13 fld dword ptr [0xb087cc] */
        const double t25 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 580a19 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t25);
        /* 580a1d fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 580a20 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x580a25u, 0, 0);
        /* 580a25 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 580a28 add esp, 0xc */
        const uint32_t t26 = (uint32_t)(esp + 0xcu);
        esp = t26;
        /* 580a2b test eax, eax */
        const uint32_t t27 = (eax & eax);
        /* 580a2d je 0x580a38 */
        if (t27 == 0) {
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_580a38;
        }
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_580a2f;
        L_5809cd: COVX(0x5809cd);
        /* 5809cd sub esp, 0xc */
        const uint32_t t28 = (uint32_t)(esp - 0xcu);
        const uint32_t t29 = esp;
        esp = t28;
        /* 5809d0 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)x[0]);
        /* 5809d4 mov eax, ebx */
        eax = ebx;
        /* 5809d6 fld dword ptr [0x109dff4] */
        const double t30 = (double)ldf(g + (uint32_t)(0x109dff4u));
        /* 5809dc fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t30);
        /* 5809e0 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 5809e3 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x5809e8u, 0, 0);
        /* 5809e8 mov esi, dword ptr [edx + 0x3c] */
        esi = rd32((gp(g, edx) + 0x3c));
        /* 5809eb call 0x42d340 */
        CALL(sub_42d340, 0x42d340u, 0x5809f0u, 0, 0);
        /* 5809f0 push 0x42d650 */
        const uint32_t t31 = 0x42d650u;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 5809f5 push esi */
        const uint32_t t32 = esi;
        esp -= 4; wr32(gp(g, esp), t32);
        /* 5809f6 call 0x42eb30 */
        CALL(sub_42eb30, 0x42eb30u, 0x5809fbu, 0, 0);
        /* 5809fb fld dword ptr [0x8af004] */
        const double t33 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 580a01 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 580a07 add esp, 0x14 */
        const uint32_t t34 = (uint32_t)(esp + 0x14u);
        esp = t34;
        { const double n0_ = t33; x[0] = n0_; }
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_580a0a;
        L_580a38: COVX(0x580a38);
        /* 580a38 mov ebp, dword ptr [ebp + 0x8] */
        ebp = rd32((gp(g, ebp) + 0x8));
        /* 580a3b test ebp, ebp */
        const uint32_t t35 = (ebp & ebp);
        /* 580a3d je 0x580a48 */
        if (t35 == 0) {
        fl_z = t35 == 0; fl_s = ((int32_t)t35 < 0);
        goto L_580a48;
        }
        fl_z = t35 == 0; fl_s = ((int32_t)t35 < 0);
        goto L_580a3f;
        L_580a2f: COVX(0x580a2f);
        /* 580a2f push eax */
        const uint32_t t36 = eax;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 580a30 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x580a35u, 0, 0);
        /* 580a35 add esp, 0x4 */
        const uint32_t t37 = (uint32_t)(esp + 0x4u);
        esp = t37;
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_580a38;
        L_580a48: COVX(0x580a48);
        /* 580a48 fld dword ptr [esp + 0xc] */
        const double t38 = (double)ldf((gp(g, esp) + 0xc));
        /* 580a4c mov edx, ebx */
        edx = ebx;
        /* 580a4e fst dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t38);
        /* 580a52 lea ecx, [esp + 0x10] */
        ecx = (uint32_t)(esp + 0x10u);
        /* 580a56 fld dword ptr [0x8af004] */
        const double t39 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 580a5c mov eax, ebx */
        eax = ebx;
        /* 580a5e fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t39);
        /* 580a62 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t39);
        /* 580a66 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t39);
        /* 580a6a fst dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t39);
        /* 580a6e fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t39);
        /* 580a72 fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t39);
        /* 580a76 fst dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t39);
        /* 580a7a fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t39);
        /* 580a7e fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t39);
        /* 580a82 fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t38);
        /* 580a86 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t38);
        /* 580a8a call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x580a8fu, 0, 0);
        /* 580a8f mov ecx, dword ptr [esp + 0x44] */
        ecx = rd32((gp(g, esp) + 0x44));
        /* 580a93 mov esi, dword ptr [ecx + 0x40] */
        esi = rd32((gp(g, ecx) + 0x40));
        /* 580a96 call 0x42d340 */
        CALL(sub_42d340, 0x42d340u, 0x580a9bu, 0, 0);
        /* 580a9b push 0x42d650 */
        const uint32_t t40 = 0x42d650u;
        esp -= 4; wr32(gp(g, esp), t40);
        /* 580aa0 push esi */
        const uint32_t t41 = esi;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 580aa1 call 0x42eb30 */
        CALL(sub_42eb30, 0x42eb30u, 0x580aa6u, 0, 0);
        /* 580aa6 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 580aab add esp, 0x8 */
        const uint32_t t42 = (uint32_t)(esp + 0x8u);
        esp = t42;
        /* 580aae pop esi */
        const uint32_t t43 = rd32(gp(g, esp));
        esp += 4;
        esi = t43;
        /* 580aaf add eax, -0x30 */
        const uint32_t t44 = (uint32_t)(eax + 0xffffffd0u);
        eax = t44;
        /* 580ab2 pop ebp */
        const uint32_t t45 = rd32(gp(g, esp));
        esp += 4;
        ebp = t45;
        /* 580ab3 pop ebx */
        const uint32_t t46 = rd32(gp(g, esp));
        esp += 4;
        ebx = t46;
        /* 580ab4 cmp eax, dword ptr [0x267053c] */
        const uint32_t t47 = eax;
        const uint32_t t48 = rd32(g + (uint32_t)(0x267053cu));
        /* 580aba jb 0x580ac1 */
        if (t47 < t48) {
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_580ac1;
        }
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_580abc;
        L_580a3f: COVX(0x580a3f);
        /* 580a3f push ebp */
        const uint32_t t49 = ebp;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 580a40 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x580a45u, 0, 0);
        /* 580a45 add esp, 0x4 */
        const uint32_t t50 = (uint32_t)(esp + 0x4u);
        esp = t50;
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_580a48;
        L_580ac1: COVX(0x580ac1);
        /* 580ac1 add esp, 0x34 */
        const uint32_t t51 = (uint32_t)(esp + 0x34u);
        esp = t51;
        /* 580ac4 ret  */
        esp += 4;
        goto out;
        L_580abc: COVX(0x580abc);
        /* 580abc mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_580ac1;
    
out:
    X86C_EPILOGUE
}
void *sub_580940(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x580940U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_580940(s, g, SELF, 1); else body_580940(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_42eb30(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_42eb30: COVX(0x42eb30);
        /* 42eb30 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 42eb31 mov ebp, esp */
        ebp = esp;
        /* 42eb33 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 42eb36 sub esp, 0xc */
        const uint32_t t2 = (uint32_t)(esp - 0xcu);
        const uint32_t t3 = esp;
        esp = t2;
        /* 42eb39 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42eb3a mov ebx, dword ptr [ebp + 0x8] */
        ebx = rd32((gp(g, ebp) + 0x8));
        /* 42eb3d push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 42eb3e push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_42eb40;
        L_42eb40: COVX(0x42eb40);
        /* 42eb40 mov edx, dword ptr [ebx] */
        edx = rd32(gp(g, ebx));
        /* 42eb42 mov dword ptr [esp + 0x10], edx */
        wr32((gp(g, esp) + 0x10), edx);
        /* 42eb46 mov dword ptr [esp + 0x14], 0x0 */
        wr32((gp(g, esp) + 0x14), 0x0u);
        /* 42eb4e test edx, 0x800 */
        const uint32_t t7 = (edx & 0x800u);
        /* 42eb54 je 0x42eb68 */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_42eb68;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_42eb56;
        L_42eb68: COVX(0x42eb68);
        /* 42eb68 mov eax, edx */
        eax = edx;
        /* 42eb6a and eax, 0x7 */
        const uint32_t t8 = (uint32_t)(eax & 0x7u);
        eax = t8;
        /* 42eb6d cmp al, 0x7 */
        const uint32_t t9 = ((eax >> 0) & 0xFFu);
        const uint32_t t10 = 0x7u;
        /* 42eb6f jne 0x42ebb9 */
        if ((uint8_t)t9 != (uint8_t)t10) {
        fl_z = (uint8_t)t9 == (uint8_t)t10; fl_s = ((int8_t)(uint8_t)(t9 - t10) < 0);
        goto L_42ebb9;
        }
        fl_z = (uint8_t)t9 == (uint8_t)t10; fl_s = ((int8_t)(uint8_t)(t9 - t10) < 0);
        goto L_42eb71;
        L_42eb56: COVX(0x42eb56);
        /* 42eb56 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42eb5c mov ecx, 0xc */
        ecx = 0xcu;
        /* 42eb61 mov edi, 0x1934ac0 */
        edi = 0x1934ac0u;
        /* 42eb66 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        goto L_42eb68;
        L_42ebb9: COVX(0x42ebb9);
        /* 42ebb9 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42ebbe add eax, 0x30 */
        const uint32_t t11 = (uint32_t)(eax + 0x30u);
        eax = t11;
        /* 42ebc1 cmp eax, dword ptr [0x2670588] */
        const uint32_t t12 = eax;
        const uint32_t t13 = rd32(g + (uint32_t)(0x2670588u));
        /* 42ebc7 ja 0x42ebdd */
        if (t12 > t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_42ebdd;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_42ebc9;
        L_42eb71: COVX(0x42eb71);
        /* 42eb71 test dl, 0x8 */
        const uint32_t t14 = (((edx >> 0) & 0xFFu) & 0x8u);
        /* 42eb74 jne 0x42eb88 */
        if (t14 != 0) {
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_42eb88;
        }
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_42eb76;
        L_42ebdd: COVX(0x42ebdd);
        /* 42ebdd test dl, 0x1 */
        const uint32_t t15 = (((edx >> 0) & 0xFFu) & 0x1u);
        /* 42ebe0 jne 0x42ec06 */
        if (t15 != 0) {
        fl_z = t15 == 0; fl_s = ((int8_t)t15 < 0);
        goto L_42ec06;
        }
        fl_z = t15 == 0; fl_s = ((int8_t)t15 < 0);
        goto L_42ebe2;
        L_42ebc9: COVX(0x42ebc9);
        /* 42ebc9 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42ebcf mov ecx, 0xc */
        ecx = 0xcu;
        /* 42ebd4 mov edi, eax */
        edi = eax;
        /* 42ebd6 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 42ebd8 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_42ebdd;
        L_42eb88: COVX(0x42eb88);
        /* 42eb88 test dl, 0x10 */
        const uint32_t t16 = (((edx >> 0) & 0xFFu) & 0x10u);
        /* 42eb8b jne 0x42ecbb */
        if (t16 != 0) {
        fl_z = t16 == 0; fl_s = ((int8_t)t16 < 0);
        goto L_42ecbb;
        }
        fl_z = t16 == 0; fl_s = ((int8_t)t16 < 0);
        goto L_42eb91;
        L_42eb76: COVX(0x42eb76);
        /* 42eb76 mov ecx, dword ptr [ebx + 0x4] */
        ecx = rd32((gp(g, ebx) + 0x4));
        /* 42eb79 push ecx */
        const uint32_t t17 = ecx;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 42eb7a call dword ptr [ebp + 0xc] */
        const uint32_t t18 = rd32((gp(g, ebp) + 0xc));
        CALLI(t18, 0x42eb7du, 0, 0);
        /* 42eb7d mov edx, dword ptr [esp + 0x14] */
        edx = rd32((gp(g, esp) + 0x14));
        /* 42eb81 add esp, 0x4 */
        const uint32_t t19 = (uint32_t)(esp + 0x4u);
        esp = t19;
        /* 42eb84 mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_42eb88;
        L_42ec06: COVX(0x42ec06);
        /* 42ec06 test dl, 0x2 */
        const uint32_t t20 = (((edx >> 0) & 0xFFu) & 0x2u);
        /* 42ec09 jne 0x42ec43 */
        if (t20 != 0) {
        fl_z = t20 == 0; fl_s = ((int8_t)t20 < 0);
        goto L_42ec43;
        }
        fl_z = t20 == 0; fl_s = ((int8_t)t20 < 0);
        goto L_42ec0b;
        L_42ebe2: COVX(0x42ebe2);
        /* 42ebe2 fld dword ptr [ebx + 0x10] */
        const double t21 = (double)ldf((gp(g, ebx) + 0x10));
        /* 42ebe5 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42ebea sub esp, 0xc */
        const uint32_t t22 = (uint32_t)(esp - 0xcu);
        const uint32_t t23 = esp;
        esp = t22;
        /* 42ebed fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t21);
        /* 42ebf1 fld dword ptr [ebx + 0xc] */
        const double t24 = (double)ldf((gp(g, ebx) + 0xc));
        /* 42ebf4 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t24);
        /* 42ebf8 fld dword ptr [ebx + 0x8] */
        const double t25 = (double)ldf((gp(g, ebx) + 0x8));
        /* 42ebfb fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t25);
        /* 42ebfe call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x42ec03u, 0, 0);
        /* 42ec03 add esp, 0xc */
        const uint32_t t26 = (uint32_t)(esp + 0xcu);
        esp = t26;
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_42ec06;
        L_42ecbb: COVX(0x42ecbb);
        /* 42ecbb mov ebx, dword ptr [ebx + 0x30] */
        ebx = rd32((gp(g, ebx) + 0x30));
        /* 42ecbe test ebx, ebx */
        const uint32_t t27 = (ebx & ebx);
        /* 42ecc0 jne 0x42eb40 */
        if (t27 != 0) {
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_42eb40;
        }
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_42ecc6;
        L_42eb91: COVX(0x42eb91);
        /* 42eb91 test edx, 0x100 */
        const uint32_t t28 = (edx & 0x100u);
        /* 42eb97 je 0x42eba4 */
        if (t28 == 0) {
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_42eba4;
        }
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_42eb99;
        L_42ec43: COVX(0x42ec43);
        /* 42ec43 test dl, 0x4 */
        const uint32_t t29 = (((edx >> 0) & 0xFFu) & 0x4u);
        /* 42ec46 jne 0x42ec6b */
        if (t29 != 0) {
        fl_z = t29 == 0; fl_s = ((int8_t)t29 < 0);
        goto L_42ec6b;
        }
        fl_z = t29 == 0; fl_s = ((int8_t)t29 < 0);
        goto L_42ec48;
        L_42ec0b: COVX(0x42ec0b);
        /* 42ec0b test edx, 0x1000 */
        const uint32_t t30 = (edx & 0x1000u);
        /* 42ec11 je 0x42ec1a */
        if (t30 == 0) {
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_42ec1a;
        }
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_42ec13;
        L_42ecc6: COVX(0x42ecc6);
        /* 42ecc6 pop edi */
        const uint32_t t31 = rd32(gp(g, esp));
        esp += 4;
        edi = t31;
        /* 42ecc7 pop esi */
        const uint32_t t32 = rd32(gp(g, esp));
        esp += 4;
        esi = t32;
        /* 42ecc8 pop ebx */
        const uint32_t t33 = rd32(gp(g, esp));
        esp += 4;
        ebx = t33;
        /* 42ecc9 mov esp, ebp */
        esp = ebp;
        /* 42eccb pop ebp */
        const uint32_t t34 = rd32(gp(g, esp));
        esp += 4;
        ebp = t34;
        /* 42eccc ret  */
        esp += 4;
        goto out;
        L_42eba4: COVX(0x42eba4);
        /* 42eba4 mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 42eba7 mov eax, dword ptr [ebx + 0x2c] */
        eax = rd32((gp(g, ebx) + 0x2c));
        /* 42ebaa push edx */
        const uint32_t t35 = edx;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 42ebab push eax */
        const uint32_t t36 = eax;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 42ebac call 0x42eb30 */
        CALL(sub_42eb30, 0x42eb30u, 0x42ebb1u, 0, 0);
        /* 42ebb1 add esp, 0x8 */
        const uint32_t t37 = (uint32_t)(esp + 0x8u);
        esp = t37;
        /* 42ebb4 jmp 0x42ecbb */
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_42ecbb;
        L_42eb99: COVX(0x42eb99);
        /* 42eb99 cmp dword ptr [esp + 0x14], 0x0 */
        const uint32_t t38 = rd32((gp(g, esp) + 0x14));
        const uint32_t t39 = 0x0u;
        /* 42eb9e jne 0x42ecbb */
        if (t38 != t39) {
        fl_z = (uint32_t)t38 == (uint32_t)t39; fl_s = ((int32_t)(uint32_t)(t38 - t39) < 0);
        goto L_42ecbb;
        }
        fl_z = (uint32_t)t38 == (uint32_t)t39; fl_s = ((int32_t)(uint32_t)(t38 - t39) < 0);
        goto L_42eba4;
        L_42ec6b: COVX(0x42ec6b);
        /* 42ec6b test dl, 0x8 */
        const uint32_t t40 = (((edx >> 0) & 0xFFu) & 0x8u);
        /* 42ec6e jne 0x42ec82 */
        if (t40 != 0) {
        fl_z = t40 == 0; fl_s = ((int8_t)t40 < 0);
        goto L_42ec82;
        }
        fl_z = t40 == 0; fl_s = ((int8_t)t40 < 0);
        goto L_42ec70;
        L_42ec48: COVX(0x42ec48);
        /* 42ec48 fld dword ptr [ebx + 0x28] */
        const double t41 = (double)ldf((gp(g, ebx) + 0x28));
        /* 42ec4b sub esp, 0xc */
        const uint32_t t42 = (uint32_t)(esp - 0xcu);
        const uint32_t t43 = esp;
        esp = t42;
        /* 42ec4e fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t41);
        /* 42ec52 fld dword ptr [ebx + 0x24] */
        const double t44 = (double)ldf((gp(g, ebx) + 0x24));
        /* 42ec55 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t44);
        /* 42ec59 fld dword ptr [ebx + 0x20] */
        const double t45 = (double)ldf((gp(g, ebx) + 0x20));
        /* 42ec5c fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t45);
        /* 42ec5f call 0x427750 */
        CALL(sub_427750, 0x427750u, 0x42ec64u, 0, 0);
        /* 42ec64 mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 42ec68 add esp, 0xc */
        const uint32_t t46 = (uint32_t)(esp + 0xcu);
        esp = t46;
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_42ec6b;
        L_42ec1a: COVX(0x42ec1a);
        /* 42ec1a lea eax, [ebx + 0x14] */
        eax = (uint32_t)(ebx + 0x14u);
        /* 42ec1d test edx, 0x400 */
        const uint32_t t47 = (edx & 0x400u);
        /* 42ec23 je 0x42ec33 */
        if (t47 == 0) {
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_42ec33;
        }
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_42ec25;
        L_42ec13: COVX(0x42ec13);
        /* 42ec13 call 0x42ead0 */
        CALL(sub_42ead0, 0x42ead0u, 0x42ec18u, 0, 0);
        /* 42ec18 jmp 0x42ec43 */
        goto L_42ec43;
        L_42ec82: COVX(0x42ec82);
        /* 42ec82 test dl, 0x10 */
        const uint32_t t48 = (((edx >> 0) & 0xFFu) & 0x10u);
        /* 42ec85 jne 0x42eca6 */
        if (t48 != 0) {
        fl_z = t48 == 0; fl_s = ((int8_t)t48 < 0);
        goto L_42eca6;
        }
        fl_z = t48 == 0; fl_s = ((int8_t)t48 < 0);
        goto L_42ec87;
        L_42ec70: COVX(0x42ec70);
        /* 42ec70 mov ecx, dword ptr [ebx + 0x4] */
        ecx = rd32((gp(g, ebx) + 0x4));
        /* 42ec73 push ecx */
        const uint32_t t49 = ecx;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 42ec74 call dword ptr [ebp + 0xc] */
        const uint32_t t50 = rd32((gp(g, ebp) + 0xc));
        {
            extern int sa2v_skn_try_42d650(void *state, void *memory, uint32_t esp, uint32_t mdl, uint32_t *out_eax, uint32_t *out_ecx, uint32_t *out_edx) __attribute__((weak));
            if (t50 == 0x0042D650u && &sa2v_skn_try_42d650 && sa2v_skn_try_42d650(s, g, esp, ecx, &eax, &ecx, &edx)) {
                /* Wave 64D: direct 0x42D650 fast-path (skips CALLI + translated sub_42d650 for Chaos Drives / Sonic FX / Chao) */
            } else {
                CALLI(t50, 0x42ec77u, 0, 0);
            }
        }
        /* 42ec77 mov edx, dword ptr [esp + 0x14] */
        edx = rd32((gp(g, esp) + 0x14));
        /* 42ec7b add esp, 0x4 */
        const uint32_t t51 = (uint32_t)(esp + 0x4u);
        esp = t51;
        /* 42ec7e mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_42ec82;
        L_42ec33: COVX(0x42ec33);
        /* 42ec33 and edx, 0x20 */
        const uint32_t t52 = (uint32_t)(edx & 0x20u);
        edx = t52;
        /* 42ec36 push edx */
        const uint32_t t53 = edx;
        esp -= 4; wr32(gp(g, esp), t53);
        /* 42ec37 call 0x4277b0 */
        CALL(sub_4277b0, 0x4277b0u, 0x42ec3cu, 0, 0);
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_42ec3c;
        L_42ec25: COVX(0x42ec25);
        /* 42ec25 fld dword ptr [ebx + 0x34] */
        const double t54 = (double)ldf((gp(g, ebx) + 0x34));
        /* 42ec28 push ecx */
        const uint32_t t55 = ecx;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 42ec29 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t54);
        /* 42ec2c call 0x42f7a0 */
        CALL(sub_42f7a0, 0x42f7a0u, 0x42ec31u, 0, 0);
        /* 42ec31 jmp 0x42ec3c */
        goto L_42ec3c;
        L_42eca6: COVX(0x42eca6);
        /* 42eca6 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 42ecab add eax, -0x30 */
        const uint32_t t56 = (uint32_t)(eax + 0xffffffd0u);
        eax = t56;
        /* 42ecae cmp eax, dword ptr [0x267053c] */
        const uint32_t t57 = eax;
        const uint32_t t58 = rd32(g + (uint32_t)(0x267053cu));
        /* 42ecb4 jb 0x42ecbb */
        if (t57 < t58) {
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_42ecbb;
        }
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_42ecb6;
        L_42ec87: COVX(0x42ec87);
        /* 42ec87 test edx, 0x100 */
        const uint32_t t59 = (edx & 0x100u);
        /* 42ec8d je 0x42ec96 */
        if (t59 == 0) {
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_42ec96;
        }
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_42ec8f;
        L_42ec3c: COVX(0x42ec3c);
        /* 42ec3c mov edx, dword ptr [esp + 0x14] */
        edx = rd32((gp(g, esp) + 0x14));
        /* 42ec40 add esp, 0x4 */
        const uint32_t t60 = (uint32_t)(esp + 0x4u);
        esp = t60;
        fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
        goto L_42ec43;
        L_42ecb6: COVX(0x42ecb6);
        /* 42ecb6 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_42ecbb;
        L_42ec96: COVX(0x42ec96);
        /* 42ec96 mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 42ec99 mov eax, dword ptr [ebx + 0x2c] */
        eax = rd32((gp(g, ebx) + 0x2c));
        /* 42ec9c push edx */
        const uint32_t t61 = edx;
        esp -= 4; wr32(gp(g, esp), t61);
        /* 42ec9d push eax */
        const uint32_t t62 = eax;
        esp -= 4; wr32(gp(g, esp), t62);
        /* 42ec9e call 0x42eb30 */
        CALL(sub_42eb30, 0x42eb30u, 0x42eca3u, 0, 0);
        /* 42eca3 add esp, 0x8 */
        const uint32_t t63 = (uint32_t)(esp + 0x8u);
        esp = t63;
        fl_z = t63 == 0; fl_s = ((int32_t)t63 < 0);
        goto L_42eca6;
        L_42ec8f: COVX(0x42ec8f);
        /* 42ec8f cmp dword ptr [esp + 0x14], 0x0 */
        const uint32_t t64 = rd32((gp(g, esp) + 0x14));
        const uint32_t t65 = 0x0u;
        /* 42ec94 jne 0x42eca6 */
        if (t64 != t65) {
        fl_z = (uint32_t)t64 == (uint32_t)t65; fl_s = ((int32_t)(uint32_t)(t64 - t65) < 0);
        goto L_42eca6;
        }
        fl_z = (uint32_t)t64 == (uint32_t)t65; fl_s = ((int32_t)(uint32_t)(t64 - t65) < 0);
        goto L_42ec96;
    
out:
    X86C_EPILOGUE
}
void *sub_42eb30(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42EB30U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_42eb30(s, g, SELF, 1); else body_42eb30(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_4277b0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_4277b0: COVX(0x4277b0);
        /* 4277b0 cmp dword ptr [esp + 0x4], 0x0 */
        const uint32_t t0 = rd32((gp(g, esp) + 0x4));
        const uint32_t t1 = 0x0u;
        /* 4277b5 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 4277b6 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4277bc push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 4277bd mov esi, eax */
        esi = eax;
        /* 4277bf je 0x4277f3 */
        if (t0 == t1) {
        fl_z = (uint32_t)t0 == (uint32_t)t1; fl_s = ((int32_t)(uint32_t)(t0 - t1) < 0);
        goto L_4277f3;
        }
        fl_z = (uint32_t)t0 == (uint32_t)t1; fl_s = ((int32_t)(uint32_t)(t0 - t1) < 0);
        goto L_4277c1;
        L_4277f3: COVX(0x4277f3);
        /* 4277f3 mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 4277f6 test eax, eax */
        const uint32_t t4 = (eax & eax);
        /* 4277f8 je 0x427803 */
        if (t4 == 0) {
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_427803;
        }
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_4277fa;
        L_4277c1: COVX(0x4277c1);
        /* 4277c1 mov eax, dword ptr [esi + 0x4] */
        eax = rd32((gp(g, esi) + 0x4));
        /* 4277c4 test eax, eax */
        const uint32_t t5 = (eax & eax);
        /* 4277c6 je 0x4277d1 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_4277d1;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_4277c8;
        L_427803: COVX(0x427803);
        /* 427803 mov eax, dword ptr [esi + 0x4] */
        eax = rd32((gp(g, esi) + 0x4));
        /* 427806 test eax, eax */
        const uint32_t t6 = (eax & eax);
        /* 427808 je 0x427813 */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_427813;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_42780a;
        L_4277fa: COVX(0x4277fa);
        /* 4277fa push eax */
        const uint32_t t7 = eax;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 4277fb call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x427800u, 0, 0);
        /* 427800 add esp, 0x4 */
        const uint32_t t8 = (uint32_t)(esp + 0x4u);
        esp = t8;
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_427803;
        L_4277d1: COVX(0x4277d1);
        /* 4277d1 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 4277d3 test eax, eax */
        const uint32_t t9 = (eax & eax);
        /* 4277d5 je 0x4277e0 */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_4277e0;
        }
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_4277d7;
        L_4277c8: COVX(0x4277c8);
        /* 4277c8 push eax */
        const uint32_t t10 = eax;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 4277c9 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x4277ceu, 0, 0);
        /* 4277ce add esp, 0x4 */
        const uint32_t t11 = (uint32_t)(esp + 0x4u);
        esp = t11;
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_4277d1;
        L_427813: COVX(0x427813);
        /* 427813 mov esi, dword ptr [esi] */
        esi = rd32(gp(g, esi));
        /* 427815 test esi, esi */
        const uint32_t t12 = (esi & esi);
        /* 427817 je 0x427822 */
        if (t12 == 0) {
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_427822;
        }
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_427819;
        L_42780a: COVX(0x42780a);
        /* 42780a push eax */
        const uint32_t t13 = eax;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 42780b call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x427810u, 0, 0);
        /* 427810 add esp, 0x4 */
        const uint32_t t14 = (uint32_t)(esp + 0x4u);
        esp = t14;
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_427813;
        L_4277e0: COVX(0x4277e0);
        /* 4277e0 mov esi, dword ptr [esi + 0x8] */
        esi = rd32((gp(g, esi) + 0x8));
        /* 4277e3 test esi, esi */
        const uint32_t t15 = (esi & esi);
        /* 4277e5 je 0x427822 */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_427822;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_4277e7;
        L_4277d7: COVX(0x4277d7);
        /* 4277d7 push eax */
        const uint32_t t16 = eax;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 4277d8 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x4277ddu, 0, 0);
        /* 4277dd add esp, 0x4 */
        const uint32_t t17 = (uint32_t)(esp + 0x4u);
        esp = t17;
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_4277e0;
        L_427822: COVX(0x427822);
        /* 427822 pop esi */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        esi = t18;
        /* 427823 pop ebx */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        ebx = t19;
        /* 427824 ret  */
        esp += 4;
        goto out;
        L_427819: COVX(0x427819);
        /* 427819 push esi */
        const uint32_t t20 = esi;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 42781a call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x42781fu, 0, 0);
        /* 42781f add esp, 0x4 */
        const uint32_t t21 = (uint32_t)(esp + 0x4u);
        esp = t21;
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_427822;
        L_4277e7: COVX(0x4277e7);
        /* 4277e7 push esi */
        const uint32_t t22 = esi;
        esp -= 4; wr32(gp(g, esp), t22);
        /* 4277e8 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x4277edu, 0, 0);
        /* 4277ed add esp, 0x4 */
        const uint32_t t23 = (uint32_t)(esp + 0x4u);
        esp = t23;
        /* 4277f0 pop esi */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        esi = t24;
        /* 4277f1 pop ebx */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        ebx = t25;
        /* 4277f2 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_4277b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4277B0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_4277b0(s, g, SELF, 1); else body_4277b0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_547e70(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_547e70: COVX(0x547e70);
        /* 547e70 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 547e71 mov ebp, esp */
        ebp = esp;
        /* 547e73 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 547e76 sub esp, 0xc */
        const uint32_t t2 = (uint32_t)(esp - 0xcu);
        const uint32_t t3 = esp;
        esp = t2;
        /* 547e79 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 547e7c push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 547e7d mov ebx, dword ptr [eax + 0x34] */
        ebx = rd32((gp(g, eax) + 0x34));
        /* 547e80 movsx eax, byte ptr [0x1de4664] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4664u)];
        /* 547e87 push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 547e88 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 547e89 movzx edi, byte ptr [ebx + 0x30] */
        edi = (uint32_t)g[(uint32_t)(ebx + 0x30u)];
        /* 547e8d dec edi */
        const uint32_t t7 = (uint32_t)(edi - 1u);
        edi = t7;
        /* 547e8e mov dword ptr [esp + 0x10], ebx */
        wr32((gp(g, esp) + 0x10), ebx);
        /* 547e92 mov dword ptr [esp + 0x14], edi */
        wr32((gp(g, esp) + 0x14), edi);
        /* 547e96 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x547e9bu, 0, 0);
        /* 547e9b mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 547ea1 mov ecx, dword ptr [ebx + 0xf0] */
        ecx = rd32((gp(g, ebx) + 0xf0));
        /* 547ea7 mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 547ead lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 547eb0 mov dword ptr [edx + 0x20], ecx */
        wr32((gp(g, edx) + 0x20), ecx);
        /* 547eb3 cmp eax, dword ptr [0x2670588] */
        const uint32_t t8 = eax;
        const uint32_t t9 = rd32(g + (uint32_t)(0x2670588u));
        /* 547eb9 ja 0x547ed0 */
        if (t8 > t9) {
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_547ed0;
        }
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_547ebb;
        L_547ed0: COVX(0x547ed0);
        /* 547ed0 fld dword ptr [ebx + 0x1c] */
        const double t10 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 547ed3 sub esp, 0xc */
        const uint32_t t11 = (uint32_t)(esp - 0xcu);
        const uint32_t t12 = esp;
        esp = t11;
        /* 547ed6 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t10);
        /* 547eda mov eax, esi */
        eax = esi;
        /* 547edc fld dword ptr [ebx + 0x18] */
        const double t13 = (double)ldf((gp(g, ebx) + 0x18));
        /* 547edf fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t13);
        /* 547ee3 fld dword ptr [ebx + 0x14] */
        const double t14 = (double)ldf((gp(g, ebx) + 0x14));
        /* 547ee6 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t14);
        /* 547ee9 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x547eeeu, 0, 0);
        /* 547eee movsx eax, byte ptr [ebx] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(ebx)];
        /* 547ef1 add esp, 0xc */
        const uint32_t t15 = (uint32_t)(esp + 0xcu);
        esp = t15;
        /* 547ef4 cmp eax, 0x9 */
        const uint32_t t16 = eax;
        const uint32_t t17 = 0x9u;
        /* 547ef7 ja 0x5480d5 */
        if (t16 > t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_5480d5;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_547efd;
        L_547ebb: COVX(0x547ebb);
        /* 547ebb mov ecx, 0xc */
        ecx = 0xcu;
        /* 547ec0 mov edi, eax */
        edi = eax;
        /* 547ec2 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 547ec4 mov edi, dword ptr [esp + 0x14] */
        edi = rd32((gp(g, esp) + 0x14));
        /* 547ec8 mov esi, eax */
        esi = eax;
        /* 547eca mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_547ed0;
        L_5480d5: COVX(0x5480d5);
        /* 5480d5 cmp dword ptr [ebx + 0xfc], 0x0 */
        const uint32_t t18 = rd32((gp(g, ebx) + 0xfc));
        const uint32_t t19 = 0x0u;
        /* 5480dc je 0x548159 */
        if (t18 == t19) {
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_548159;
        }
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_5480de;
        L_547efd: COVX(0x547efd);
        /* 547efd jmp dword ptr [4*eax + 0x5481b4] */
        switch (eax) {
        case 0u:
        goto L_548159;
        case 1u:
        goto L_547f04;
        case 2u:
        goto L_547f04;
        case 3u:
        goto L_547f54;
        case 4u:
        goto L_5480d5;
        case 5u:
        goto L_5480d5;
        case 6u:
        goto L_5480d5;
        case 7u:
        goto L_547fad;
        case 8u:
        goto L_5480d5;
        case 9u:
        goto L_548085;
        default: __builtin_unreachable();
        }
        L_548159: COVX(0x548159);
        /* 548159 add esi, -0x30 */
        const uint32_t t20 = (uint32_t)(esi + 0xffffffd0u);
        esi = t20;
        /* 54815c cmp esi, dword ptr [0x267053c] */
        const uint32_t t21 = esi;
        const uint32_t t22 = rd32(g + (uint32_t)(0x267053cu));
        /* 548162 jb 0x54816a */
        if (t21 < t22) {
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_54816a;
        }
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_548164;
        L_5480de: COVX(0x5480de);
        /* 5480de mov eax, dword ptr [ebx + 0xdc] */
        eax = rd32((gp(g, ebx) + 0xdc));
        /* 5480e4 test eax, eax */
        const uint32_t t23 = (eax & eax);
        /* 5480e6 je 0x5480f7 */
        if (t23 == 0) {
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_5480f7;
        }
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_5480e8;
        L_547f04: COVX(0x547f04);
        /* 547f04 mov eax, dword ptr [ebx + 0xc] */
        eax = rd32((gp(g, ebx) + 0xc));
        /* 547f07 test eax, eax */
        const uint32_t t24 = (eax & eax);
        /* 547f09 je 0x547f1e */
        if (t24 == 0) {
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_547f1e;
        }
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_547f0b;
        L_547f54: COVX(0x547f54);
        /* 547f54 cmp dword ptr [ebx + 0xfc], 0x0 */
        const uint32_t t25 = rd32((gp(g, ebx) + 0xfc));
        const uint32_t t26 = 0x0u;
        /* 547f5b je 0x548159 */
        if (t25 == t26) {
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_548159;
        }
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_547f61;
        L_547fad: COVX(0x547fad);
        /* 547fad cmp dword ptr [ebx + 0xfc], 0x0 */
        const uint32_t t27 = rd32((gp(g, ebx) + 0xfc));
        const uint32_t t28 = 0x0u;
        /* 547fb4 je 0x548017 */
        if (t27 == t28) {
        fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
        goto L_548017;
        }
        fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
        goto L_547fb6;
        L_548085: COVX(0x548085);
        /* 548085 mov ecx, dword ptr [0x25f0268] */
        ecx = rd32(g + (uint32_t)(0x25f0268u));
        /* 54808b mov eax, dword ptr [0x25f02d8] */
        eax = rd32(g + (uint32_t)(0x25f02d8u));
        /* 548090 mov dword ptr [0x1deb6a8], ecx */
        wr32(g + (uint32_t)(0x1deb6a8u), ecx);
        /* 548096 mov ecx, dword ptr [edx + 0xc] */
        ecx = rd32((gp(g, edx) + 0xc));
        /* 548099 and ecx, 0x3ffffff */
        const uint32_t t29 = (uint32_t)(ecx & 0x3ffffffu);
        ecx = t29;
        /* 54809f or ecx, 0x94000000 */
        const uint32_t t30 = (uint32_t)(ecx | 0x94000000u);
        ecx = t30;
        /* 5480a5 mov dword ptr [edx + 0xc], ecx */
        wr32((gp(g, edx) + 0xc), ecx);
        /* 5480a8 fld dword ptr [0x8af004] */
        const double t31 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5480ae fst dword ptr [0x25effd0] */
        stf(g + (uint32_t)(0x25effd0u), (float)t31);
        /* 5480b4 mov dword ptr [0x1deb6a4], eax */
        wr32(g + (uint32_t)(0x1deb6a4u), eax);
        /* 5480b9 mov eax, dword ptr [0x25f02d4] */
        eax = rd32(g + (uint32_t)(0x25f02d4u));
        /* 5480be fst dword ptr [0x25effd4] */
        stf(g + (uint32_t)(0x25effd4u), (float)t31);
        /* 5480c4 fst dword ptr [0x25effd8] */
        stf(g + (uint32_t)(0x25effd8u), (float)t31);
        /* 5480ca mov dword ptr [0x1deb6a0], eax */
        wr32(g + (uint32_t)(0x1deb6a0u), eax);
        /* 5480cf fstp dword ptr [0x25effdc] */
        stf(g + (uint32_t)(0x25effdcu), (float)t31);
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_5480d5;
        L_54816a: COVX(0x54816a);
        /* 54816a cmp byte ptr [ebx + 0x31], 0x5 */
        const uint32_t t32 = (uint32_t)g[(uint32_t)(ebx + 0x31u)];
        const uint32_t t33 = 0x5u;
        /* 54816e jne 0x548195 */
        if ((uint8_t)t32 != (uint8_t)t33) {
        fl_z = (uint8_t)t32 == (uint8_t)t33; fl_s = ((int8_t)(uint8_t)(t32 - t33) < 0);
        goto L_548195;
        }
        fl_z = (uint8_t)t32 == (uint8_t)t33; fl_s = ((int8_t)(uint8_t)(t32 - t33) < 0);
        goto L_548170;
        L_548164: COVX(0x548164);
        /* 548164 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_54816a;
        L_5480f7: COVX(0x5480f7);
        /* 5480f7 mov eax, dword ptr [ebx + 0xd8] */
        eax = rd32((gp(g, ebx) + 0xd8));
        /* 5480fd test eax, eax */
        const uint32_t t34 = (eax & eax);
        /* 5480ff je 0x548110 */
        if (t34 == 0) {
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_548110;
        }
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_548101;
        L_5480e8: COVX(0x5480e8);
        /* 5480e8 push eax */
        const uint32_t t35 = eax;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 5480e9 mov ebx, esi */
        ebx = esi;
        /* 5480eb call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x5480f0u, 0, 0);
        /* 5480f0 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 5480f4 add esp, 0x4 */
        const uint32_t t36 = (uint32_t)(esp + 0x4u);
        esp = t36;
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_5480f7;
        L_547f1e: COVX(0x547f1e);
        /* 547f1e fld dword ptr [0x1283ddc] */
        const double t37 = (double)ldf(g + (uint32_t)(0x1283ddcu));
        /* 547f24 sub esp, 0xc */
        const uint32_t t38 = (uint32_t)(esp - 0xcu);
        const uint32_t t39 = esp;
        esp = t38;
        /* 547f27 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t37);
        /* 547f2b xor eax, eax */
        eax = 0u;
        /* 547f2d fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t37);
        /* 547f31 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t37);
        /* 547f34 call 0x7802b0 */
        CALL(sub_7802b0, 0x7802b0u, 0x547f39u, 0, 0);
        /* 547f39 mov edx, dword ptr [4*edi + 0x12e537c] */
        edx = rd32(g + (uint32_t)(4*edi + 0x12e537cu));
        /* 547f40 mov eax, dword ptr [edx + 0x4] */
        eax = rd32((gp(g, edx) + 0x4));
        /* 547f43 add esp, 0xc */
        const uint32_t t40 = (uint32_t)(esp + 0xcu);
        esp = t40;
        /* 547f46 push eax */
        const uint32_t t41 = eax;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 547f47 call 0x56e1e0 */
        CALL(sub_56e1e0, 0x56e1e0u, 0x547f4cu, 0, 0);
        /* 547f4c add esp, 0x4 */
        const uint32_t t42 = (uint32_t)(esp + 0x4u);
        esp = t42;
        /* 547f4f jmp 0x548153 */
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_548153;
        L_547f0b: COVX(0x547f0b);
        /* 547f0b push eax */
        const uint32_t t43 = eax;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 547f0c mov ebx, esi */
        ebx = esi;
        /* 547f0e call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x547f13u, 0, 0);
        /* 547f13 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 547f17 mov edi, dword ptr [esp + 0x18] */
        edi = rd32((gp(g, esp) + 0x18));
        /* 547f1b add esp, 0x4 */
        const uint32_t t44 = (uint32_t)(esp + 0x4u);
        esp = t44;
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_547f1e;
        L_547f61: COVX(0x547f61);
        /* 547f61 mov eax, dword ptr [ebx + 0xc] */
        eax = rd32((gp(g, ebx) + 0xc));
        /* 547f64 fld dword ptr [ebx + 0xa4] */
        const double t45 = (double)ldf((gp(g, ebx) + 0xa4));
        /* 547f6a fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t45);
        /* 547f6e test eax, eax */
        const uint32_t t46 = (eax & eax);
        /* 547f70 je 0x547f81 */
        if (t46 == 0) {
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_547f81;
        }
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_547f72;
        L_548017: COVX(0x548017);
        /* 548017 cmp dword ptr [ebx + 0xf4], 0x0 */
        const uint32_t t47 = rd32((gp(g, ebx) + 0xf4));
        const uint32_t t48 = 0x0u;
        /* 54801e je 0x548159 */
        if (t47 == t48) {
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_548159;
        }
        fl_z = (uint32_t)t47 == (uint32_t)t48; fl_s = ((int32_t)(uint32_t)(t47 - t48) < 0);
        goto L_548024;
        L_547fb6: COVX(0x547fb6);
        /* 547fb6 mov eax, dword ptr [ebx + 0xdc] */
        eax = rd32((gp(g, ebx) + 0xdc));
        /* 547fbc test eax, eax */
        const uint32_t t49 = (eax & eax);
        /* 547fbe je 0x547fcf */
        if (t49 == 0) {
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_547fcf;
        }
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_547fc0;
        L_548195: COVX(0x548195);
        /* 548195 cmp byte ptr [ebx], 0x7 */
        const uint32_t t50 = (uint32_t)g[(uint32_t)(ebx)];
        const uint32_t t51 = 0x7u;
        /* 548198 jle 0x5481a1 */
        if ((int8_t)(uint8_t)t50 <= (int8_t)(uint8_t)t51) {
        fl_z = (uint8_t)t50 == (uint8_t)t51; fl_s = ((int8_t)(uint8_t)(t50 - t51) < 0);
        goto L_5481a1;
        }
        fl_z = (uint8_t)t50 == (uint8_t)t51; fl_s = ((int8_t)(uint8_t)(t50 - t51) < 0);
        goto L_54819a;
        L_548170: COVX(0x548170);
        /* 548170 cmp dword ptr [ebx + 0xf8], 0x0 */
        const uint32_t t52 = rd32((gp(g, ebx) + 0xf8));
        const uint32_t t53 = 0x0u;
        /* 548177 jne 0x5481a1 */
        if (t52 != t53) {
        fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
        goto L_5481a1;
        }
        fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
        goto L_548179;
        L_548110: COVX(0x548110);
        /* 548110 mov eax, dword ptr [ebx + 0xc] */
        eax = rd32((gp(g, ebx) + 0xc));
        /* 548113 sub eax, dword ptr [ebx + 0xdc] */
        const uint32_t t54 = (uint32_t)(eax - rd32((gp(g, ebx) + 0xdc)));
        const uint32_t t55 = eax;
        eax = t54;
        /* 548119 je 0x54812a */
        if (t54 == 0) {
        fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
        goto L_54812a;
        }
        fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
        goto L_54811b;
        L_548101: COVX(0x548101);
        /* 548101 push eax */
        const uint32_t t56 = eax;
        esp -= 4; wr32(gp(g, esp), t56);
        /* 548102 mov ebx, esi */
        ebx = esi;
        /* 548104 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x548109u, 0, 0);
        /* 548109 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 54810d add esp, 0x4 */
        const uint32_t t57 = (uint32_t)(esp + 0x4u);
        esp = t57;
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_548110;
        L_548153: COVX(0x548153);
        /* 548153 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_548159;
        L_547f81: COVX(0x547f81);
        /* 547f81 fld dword ptr [esp + 0x14] */
        const double t58 = (double)ldf((gp(g, esp) + 0x14));
        /* 547f85 sub esp, 0xc */
        const uint32_t t59 = (uint32_t)(esp - 0xcu);
        const uint32_t t60 = esp;
        esp = t59;
        /* 547f88 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t58);
        /* 547f8c xor eax, eax */
        eax = 0u;
        /* 547f8e fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t58);
        /* 547f92 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t58);
        /* 547f95 call 0x7802b0 */
        CALL(sub_7802b0, 0x7802b0u, 0x547f9au, 0, 0);
        /* 547f9a mov esi, dword ptr [ebx + 0xfc] */
        esi = rd32((gp(g, ebx) + 0xfc));
        /* 547fa0 add esp, 0xc */
        const uint32_t t61 = (uint32_t)(esp + 0xcu);
        esp = t61;
        /* 547fa3 call 0x56e210 */
        CALL(sub_56e210, 0x56e210u, 0x547fa8u, 0, 0);
        /* 547fa8 jmp 0x548153 */
        fl_z = t61 == 0; fl_s = ((int32_t)t61 < 0);
        goto L_548153;
        L_547f72: COVX(0x547f72);
        /* 547f72 push eax */
        const uint32_t t62 = eax;
        esp -= 4; wr32(gp(g, esp), t62);
        /* 547f73 mov ebx, esi */
        ebx = esi;
        /* 547f75 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x547f7au, 0, 0);
        /* 547f7a mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 547f7e add esp, 0x4 */
        const uint32_t t63 = (uint32_t)(esp + 0x4u);
        esp = t63;
        fl_z = t63 == 0; fl_s = ((int32_t)t63 < 0);
        goto L_547f81;
        L_548024: COVX(0x548024);
        /* 548024 mov eax, dword ptr [ebx + 0xdc] */
        eax = rd32((gp(g, ebx) + 0xdc));
        /* 54802a test eax, eax */
        const uint32_t t64 = (eax & eax);
        /* 54802c je 0x54803d */
        if (t64 == 0) {
        fl_z = t64 == 0; fl_s = ((int32_t)t64 < 0);
        goto L_54803d;
        }
        fl_z = t64 == 0; fl_s = ((int32_t)t64 < 0);
        goto L_54802e;
        L_547fcf: COVX(0x547fcf);
        /* 547fcf mov eax, dword ptr [ebx + 0xd8] */
        eax = rd32((gp(g, ebx) + 0xd8));
        /* 547fd5 test eax, eax */
        const uint32_t t65 = (eax & eax);
        /* 547fd7 je 0x547fe8 */
        if (t65 == 0) {
        fl_z = t65 == 0; fl_s = ((int32_t)t65 < 0);
        goto L_547fe8;
        }
        fl_z = t65 == 0; fl_s = ((int32_t)t65 < 0);
        goto L_547fd9;
        L_547fc0: COVX(0x547fc0);
        /* 547fc0 push eax */
        const uint32_t t66 = eax;
        esp -= 4; wr32(gp(g, esp), t66);
        /* 547fc1 mov ebx, esi */
        ebx = esi;
        /* 547fc3 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x547fc8u, 0, 0);
        /* 547fc8 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 547fcc add esp, 0x4 */
        const uint32_t t67 = (uint32_t)(esp + 0x4u);
        esp = t67;
        fl_z = t67 == 0; fl_s = ((int32_t)t67 < 0);
        goto L_547fcf;
        L_5481a1: COVX(0x5481a1);
        /* 5481a1 movsx eax, byte ptr [0x1de4400] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4400u)];
        /* 5481a8 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x5481adu, 0, 0);
        /* 5481ad pop edi */
        const uint32_t t68 = rd32(gp(g, esp));
        esp += 4;
        edi = t68;
        /* 5481ae pop esi */
        const uint32_t t69 = rd32(gp(g, esp));
        esp += 4;
        esi = t69;
        /* 5481af pop ebx */
        const uint32_t t70 = rd32(gp(g, esp));
        esp += 4;
        ebx = t70;
        /* 5481b0 mov esp, ebp */
        esp = ebp;
        /* 5481b2 pop ebp */
        const uint32_t t71 = rd32(gp(g, esp));
        esp += 4;
        ebp = t71;
        /* 5481b3 ret  */
        esp += 4;
        goto out;
        L_54819a: COVX(0x54819a);
        /* 54819a mov eax, ebx */
        eax = ebx;
        /* 54819c call 0x547840 */
        CALL(sub_547840, 0x547840u, 0x5481a1u, 0, 0);
        goto L_5481a1;
        L_548179: COVX(0x548179);
        /* 548179 push ebx */
        const uint32_t t72 = ebx;
        esp -= 4; wr32(gp(g, esp), t72);
        /* 54817a call 0x5479c0 */
        CALL(sub_5479c0, 0x5479c0u, 0x54817fu, 0, 0);
        /* 54817f movsx eax, byte ptr [0x1de4400] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4400u)];
        /* 548186 add esp, 0x4 */
        const uint32_t t73 = (uint32_t)(esp + 0x4u);
        esp = t73;
        /* 548189 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x54818eu, 0, 0);
        /* 54818e pop edi */
        const uint32_t t74 = rd32(gp(g, esp));
        esp += 4;
        edi = t74;
        /* 54818f pop esi */
        const uint32_t t75 = rd32(gp(g, esp));
        esp += 4;
        esi = t75;
        /* 548190 pop ebx */
        const uint32_t t76 = rd32(gp(g, esp));
        esp += 4;
        ebx = t76;
        /* 548191 mov esp, ebp */
        esp = ebp;
        /* 548193 pop ebp */
        const uint32_t t77 = rd32(gp(g, esp));
        esp += 4;
        ebp = t77;
        /* 548194 ret  */
        esp += 4;
        goto out;
        L_54812a: COVX(0x54812a);
        /* 54812a mov esi, dword ptr [ebx + 0xfc] */
        esi = rd32((gp(g, ebx) + 0xfc));
        /* 548130 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 548132 shr edx, 0xe */
        const uint32_t t78 = (uint32_t)(edx >> 14);
        edx = t78;
        /* 548135 and edx, 0x1 */
        const uint32_t t79 = (uint32_t)(edx & 0x1u);
        edx = t79;
        /* 548138 mov dword ptr [0x1dbe560], edx */
        wr32(g + (uint32_t)(0x1dbe560u), edx);
        /* 54813e call 0x56e0b0 */
        CALL(sub_56e0b0, 0x56e0b0u, 0x548143u, 0, 0);
        /* 548143 push esi */
        const uint32_t t80 = esi;
        esp -= 4; wr32(gp(g, esp), t80);
        /* 548144 call 0x56df50 */
        CALL(sub_56df50, 0x56df50u, 0x548149u, 0, 0);
        /* 548149 add esp, 0x4 */
        const uint32_t t81 = (uint32_t)(esp + 0x4u);
        esp = t81;
        /* 54814c xor ecx, ecx */
        ecx = 0u;
        /* 54814e call 0x420440 */
        CALL(sub_420440, 0x420440u, 0x548153u, 0, 0);
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_548153;
        L_54811b: COVX(0x54811b);
        /* 54811b push eax */
        const uint32_t t82 = eax;
        esp -= 4; wr32(gp(g, esp), t82);
        /* 54811c mov ebx, esi */
        ebx = esi;
        /* 54811e call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x548123u, 0, 0);
        /* 548123 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 548127 add esp, 0x4 */
        const uint32_t t83 = (uint32_t)(esp + 0x4u);
        esp = t83;
        fl_z = t83 == 0; fl_s = ((int32_t)t83 < 0);
        goto L_54812a;
        L_54803d: COVX(0x54803d);
        /* 54803d mov eax, dword ptr [ebx + 0xd8] */
        eax = rd32((gp(g, ebx) + 0xd8));
        /* 548043 test eax, eax */
        const uint32_t t84 = (eax & eax);
        /* 548045 je 0x548056 */
        if (t84 == 0) {
        fl_z = t84 == 0; fl_s = ((int32_t)t84 < 0);
        goto L_548056;
        }
        fl_z = t84 == 0; fl_s = ((int32_t)t84 < 0);
        goto L_548047;
        L_54802e: COVX(0x54802e);
        /* 54802e push eax */
        const uint32_t t85 = eax;
        esp -= 4; wr32(gp(g, esp), t85);
        /* 54802f mov ebx, esi */
        ebx = esi;
        /* 548031 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x548036u, 0, 0);
        /* 548036 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 54803a add esp, 0x4 */
        const uint32_t t86 = (uint32_t)(esp + 0x4u);
        esp = t86;
        fl_z = t86 == 0; fl_s = ((int32_t)t86 < 0);
        goto L_54803d;
        L_547fe8: COVX(0x547fe8);
        /* 547fe8 mov eax, dword ptr [ebx + 0xc] */
        eax = rd32((gp(g, ebx) + 0xc));
        /* 547feb sub eax, dword ptr [ebx + 0xdc] */
        const uint32_t t87 = (uint32_t)(eax - rd32((gp(g, ebx) + 0xdc)));
        const uint32_t t88 = eax;
        eax = t87;
        /* 547ff1 je 0x548002 */
        if (t87 == 0) {
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_548002;
        }
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_547ff3;
        L_547fd9: COVX(0x547fd9);
        /* 547fd9 push eax */
        const uint32_t t89 = eax;
        esp -= 4; wr32(gp(g, esp), t89);
        /* 547fda mov ebx, esi */
        ebx = esi;
        /* 547fdc call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x547fe1u, 0, 0);
        /* 547fe1 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 547fe5 add esp, 0x4 */
        const uint32_t t90 = (uint32_t)(esp + 0x4u);
        esp = t90;
        fl_z = t90 == 0; fl_s = ((int32_t)t90 < 0);
        goto L_547fe8;
        L_548056: COVX(0x548056);
        /* 548056 mov eax, dword ptr [ebx + 0xc] */
        eax = rd32((gp(g, ebx) + 0xc));
        /* 548059 sub eax, dword ptr [ebx + 0xdc] */
        const uint32_t t91 = (uint32_t)(eax - rd32((gp(g, ebx) + 0xdc)));
        const uint32_t t92 = eax;
        eax = t91;
        /* 54805f je 0x548070 */
        if (t91 == 0) {
        fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
        goto L_548070;
        }
        fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
        goto L_548061;
        L_548047: COVX(0x548047);
        /* 548047 push eax */
        const uint32_t t93 = eax;
        esp -= 4; wr32(gp(g, esp), t93);
        /* 548048 mov ebx, esi */
        ebx = esi;
        /* 54804a call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x54804fu, 0, 0);
        /* 54804f mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 548053 add esp, 0x4 */
        const uint32_t t94 = (uint32_t)(esp + 0x4u);
        esp = t94;
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_548056;
        L_548002: COVX(0x548002);
        /* 548002 mov ecx, dword ptr [ebx + 0xfc] */
        ecx = rd32((gp(g, ebx) + 0xfc));
        /* 548008 push ecx */
        const uint32_t t95 = ecx;
        esp -= 4; wr32(gp(g, esp), t95);
        /* 548009 push ebx */
        const uint32_t t96 = ebx;
        esp -= 4; wr32(gp(g, esp), t96);
        /* 54800a call 0x547740 */
        CALL(sub_547740, 0x547740u, 0x54800fu, 0, 0);
        /* 54800f add esp, 0x8 */
        const uint32_t t97 = (uint32_t)(esp + 0x8u);
        esp = t97;
        /* 548012 jmp 0x548153 */
        fl_z = t97 == 0; fl_s = ((int32_t)t97 < 0);
        goto L_548153;
        L_547ff3: COVX(0x547ff3);
        /* 547ff3 push eax */
        const uint32_t t98 = eax;
        esp -= 4; wr32(gp(g, esp), t98);
        /* 547ff4 mov ebx, esi */
        ebx = esi;
        /* 547ff6 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x547ffbu, 0, 0);
        /* 547ffb mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 547fff add esp, 0x4 */
        const uint32_t t99 = (uint32_t)(esp + 0x4u);
        esp = t99;
        fl_z = t99 == 0; fl_s = ((int32_t)t99 < 0);
        goto L_548002;
        L_548070: COVX(0x548070);
        /* 548070 mov edx, dword ptr [ebx + 0xf4] */
        edx = rd32((gp(g, ebx) + 0xf4));
        /* 548076 push edx */
        const uint32_t t100 = edx;
        esp -= 4; wr32(gp(g, esp), t100);
        /* 548077 push ebx */
        const uint32_t t101 = ebx;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 548078 call 0x547740 */
        CALL(sub_547740, 0x547740u, 0x54807du, 0, 0);
        /* 54807d add esp, 0x8 */
        const uint32_t t102 = (uint32_t)(esp + 0x8u);
        esp = t102;
        /* 548080 jmp 0x548153 */
        fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
        goto L_548153;
        L_548061: COVX(0x548061);
        /* 548061 push eax */
        const uint32_t t103 = eax;
        esp -= 4; wr32(gp(g, esp), t103);
        /* 548062 mov ebx, esi */
        ebx = esi;
        /* 548064 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x548069u, 0, 0);
        /* 548069 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 54806d add esp, 0x4 */
        const uint32_t t104 = (uint32_t)(esp + 0x4u);
        esp = t104;
        fl_z = t104 == 0; fl_s = ((int32_t)t104 < 0);
        goto L_548070;
    
out:
    X86C_EPILOGUE
}
void *sub_547e70(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x547E70U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_547e70(s, g, SELF, 1); else body_547e70(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_47c200(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47c200: COVX(0x47c200);
        /* 47c200 mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        /* 47c205 mov ecx, 0x1 */
        ecx = 0x1u;
        /* 47c20a cmp al, cl */
        const uint32_t t0 = ((eax >> 0) & 0xFFu);
        const uint32_t t1 = ((ecx >> 0) & 0xFFu);
        /* 47c20c jne 0x47c217 */
        if ((uint8_t)t0 != (uint8_t)t1) {
        fl_z = (uint8_t)t0 == (uint8_t)t1; fl_s = ((int8_t)(uint8_t)(t0 - t1) < 0);
        goto L_47c217;
        }
        fl_z = (uint8_t)t0 == (uint8_t)t1; fl_s = ((int8_t)(uint8_t)(t0 - t1) < 0);
        goto L_47c20e;
        L_47c217: COVX(0x47c217);
        /* 47c217 cmp al, 0x2 */
        const uint32_t t2 = ((eax >> 0) & 0xFFu);
        const uint32_t t3 = 0x2u;
        /* 47c219 jne 0x47c223 */
        if ((uint8_t)t2 != (uint8_t)t3) {
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_47c223;
        }
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_47c21b;
        L_47c20e: COVX(0x47c20e);
        /* 47c20e cmp dword ptr [0x1dd92a0], 0x0 */
        const uint32_t t4 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t5 = 0x0u;
        /* 47c215 jmp 0x47c225 */
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_47c225;
        L_47c223: COVX(0x47c223);
        /* 47c223 cmp al, 0x3 */
        const uint32_t t6 = ((eax >> 0) & 0xFFu);
        const uint32_t t7 = 0x3u;
        fl_z = (uint8_t)t6 == (uint8_t)t7; fl_s = ((int8_t)(uint8_t)(t6 - t7) < 0);
        goto L_47c225;
        L_47c21b: COVX(0x47c21b);
        /* 47c21b cmp dword ptr [0x1dd92a0], ecx */
        const uint32_t t8 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t9 = ecx;
        /* 47c221 jmp 0x47c225 */
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_47c225;
        L_47c225: COVX(0x47c225);
        /* 47c225 je 0x47c26a */
        if (fl_z) {
        goto L_47c26a;
        }
        goto L_47c227;
        L_47c26a: COVX(0x47c26a);
        /* 47c26a ret  */
        esp += 4;
        goto out;
        L_47c227: COVX(0x47c227);
        /* 47c227 mov eax, dword ptr [0x25f0268] */
        eax = rd32(g + (uint32_t)(0x25f0268u));
        /* 47c22c mov edx, dword ptr [0x25f02d4] */
        edx = rd32(g + (uint32_t)(0x25f02d4u));
        /* 47c232 mov dword ptr [0x1deb6a8], eax */
        wr32(g + (uint32_t)(0x1deb6a8u), eax);
        /* 47c237 mov dword ptr [0x1deb6a0], edx */
        wr32(g + (uint32_t)(0x1deb6a0u), edx);
        /* 47c23d cmp dword ptr [0x171caa8], ecx */
        const uint32_t t10 = rd32(g + (uint32_t)(0x171caa8u));
        const uint32_t t11 = ecx;
        /* 47c243 jne 0x47c254 */
        if (t10 != t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_47c254;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_47c245;
        L_47c254: COVX(0x47c254);
        /* 47c254 mov eax, dword ptr [0x1deb6a8] */
        eax = rd32(g + (uint32_t)(0x1deb6a8u));
        /* 47c259 mov ecx, dword ptr [0x1deb6a0] */
        ecx = rd32(g + (uint32_t)(0x1deb6a0u));
        /* 47c25f mov dword ptr [0x25f0268], eax */
        wr32(g + (uint32_t)(0x25f0268u), eax);
        /* 47c264 mov dword ptr [0x25f02d4], ecx */
        wr32(g + (uint32_t)(0x25f02d4u), ecx);
        goto L_47c26a;
        L_47c245: COVX(0x47c245);
        /* 47c245 call 0x47cae0 */
        CALL(sub_47cae0, 0x47cae0u, 0x47c24au, 0, 0);
        /* 47c24a call 0x47c2e0 (must go through --wrap=sub_47c2e0 / sa2v_nland.c, not intra-TU sub_47c2e0) */
        CALL(SA2V_CALL_47C2E0, 0x47c2e0u, 0x47c24fu, 0, 0);
        /* 47c24f call 0x47c6e0 */
        CALL(sub_47c6e0, 0x47c6e0u, 0x47c254u, 0, 0);
        goto L_47c254;
    
out:
    X86C_EPILOGUE
}
void *sub_47c200(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x47C200U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_47c200(s, g, SELF, 1); else body_47c200(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_47c2e0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47c2e0: COVX(0x47c2e0);
        /* 47c2e0 or dword ptr [0x25f02d8], 0x2400 */
        const uint32_t t0 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x2400u);
        wr32(g + (uint32_t)(0x25f02d8u), t0);
        /* 47c2ea sub esp, 0xc */
        const uint32_t t1 = (uint32_t)(esp - 0xcu);
        const uint32_t t2 = esp;
        esp = t1;
        /* 47c2ed push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 47c2ee push ebp */
        const uint32_t t4 = ebp;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 47c2ef push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 47c2f0 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47c2f6 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 47c2f9 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 47c2fa cmp eax, dword ptr [0x2670588] */
        const uint32_t t7 = eax;
        const uint32_t t8 = rd32(g + (uint32_t)(0x2670588u));
        /* 47c300 ja 0x47c310 */
        if (t7 > t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_47c310;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_47c302;
        L_47c310: COVX(0x47c310);
        /* 47c310 mov eax, dword ptr [0x19459dc] */
        eax = rd32(g + (uint32_t)(0x19459dcu));
        /* 47c315 mov ecx, dword ptr [eax + 0x1c] */
        ecx = rd32((gp(g, eax) + 0x1c));
        /* 47c318 mov edx, dword ptr [0x2670544] */
        edx = rd32(g + (uint32_t)(0x2670544u));
        /* 47c31e mov eax, 0x2 */
        eax = 0x2u;
        /* 47c323 mov dword ptr [edx + 0x20], ecx */
        wr32((gp(g, edx) + 0x20), ecx);
        /* 47c326 call 0x487060 */
        CALL(sub_487060, 0x487060u, 0x47c32bu, 0, 0);
        /* 47c32b mov eax, dword ptr [0x1a5a2e4] */
        eax = rd32(g + (uint32_t)(0x1a5a2e4u));
        /* 47c330 mov ecx, dword ptr [0x19459dc] */
        ecx = rd32(g + (uint32_t)(0x19459dcu));
        /* 47c336 test byte ptr [ecx + 0x8], 0x2 */
        const uint32_t t9 = ((uint32_t)g[(uint32_t)(ecx + 0x8u)] & 0x2u);
        /* 47c33a mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 47c33e movsx eax, word ptr [0x1945a00] */
        eax = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x1945a00u));
        /* 47c345 mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 47c349 je 0x47c4fe */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int8_t)t9 < 0);
        goto L_47c4fe;
        }
        fl_z = t9 == 0; fl_s = ((int8_t)t9 < 0);
        goto L_47c34f;
        L_47c302: COVX(0x47c302);
        /* 47c302 mov ecx, 0xc */
        ecx = 0xcu;
        /* 47c307 mov edi, eax */
        edi = eax;
        /* 47c309 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 47c30b mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_47c310;
        L_47c4fe: COVX(0x47c4fe);
        /* 47c4fe test eax, eax */
        const uint32_t t10 = (eax & eax);
        /* 47c500 jle 0x47c6aa */
        if ((int32_t)t10 <= 0) {
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_47c6aa;
        }
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_47c506;
        L_47c34f: COVX(0x47c34f);
        /* 47c34f test eax, eax */
        const uint32_t t11 = (eax & eax);
        /* 47c351 jle 0x47c6aa */
        if ((int32_t)t11 <= 0) {
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_47c6aa;
        }
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_47c357;
        L_47c6aa: COVX(0x47c6aa);
        /* 47c6aa mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_47c6b0;
        L_47c506: COVX(0x47c506);
        /* 47c506 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_47c50c;
        L_47c357: COVX(0x47c357);
        /* 47c357 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_47c35d;
        L_47c6b0: COVX(0x47c6b0);
        /* 47c6b0 and dword ptr [0x25f02d8], 0xffffdbff */
        const uint32_t t12 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffffdbffu);
        wr32(g + (uint32_t)(0x25f02d8u), t12);
        /* 47c6ba lea eax, [ebx - 0x30] */
        eax = (uint32_t)(ebx + 0xffffffd0u);
        /* 47c6bd cmp eax, dword ptr [0x267053c] */
        const uint32_t t13 = eax;
        const uint32_t t14 = rd32(g + (uint32_t)(0x267053cu));
        /* 47c6c3 jb 0x47c6ca */
        if (t13 < t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_47c6ca;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_47c6c5;
        L_47c50c: COVX(0x47c50c);
        /* 47c50c mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 47c510 mov edi, dword ptr [eax] */
        edi = rd32(gp(g, eax));
        /* 47c512 mov ebp, dword ptr [edi + 0x10] */
        ebp = rd32((gp(g, edi) + 0x10));
        /* 47c515 fld dword ptr [ebp + 0x10] */
        const double t15 = (double)ldf((gp(g, ebp) + 0x10));
        /* 47c518 lea esi, [ebp + 0x8] */
        esi = (uint32_t)(ebp + 0x8u);
        /* 47c51b sub esp, 0xc */
        const uint32_t t16 = (uint32_t)(esp - 0xcu);
        const uint32_t t17 = esp;
        esp = t16;
        /* 47c51e fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t15);
        /* 47c522 mov eax, ebx */
        eax = ebx;
        /* 47c524 fld dword ptr [esi + 0x4] */
        const double t18 = (double)ldf((gp(g, esi) + 0x4));
        /* 47c527 mov dword ptr [esp + 0x1c], ebp */
        wr32((gp(g, esp) + 0x1c), ebp);
        /* 47c52b fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t18);
        /* 47c52f fld dword ptr [esi] */
        const double t19 = (double)ldf(gp(g, esi));
        /* 47c531 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t19);
        /* 47c534 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x47c539u, 0, 0);
        /* 47c539 mov eax, dword ptr [ebp + 0x1c] */
        eax = rd32((gp(g, ebp) + 0x1c));
        /* 47c53c add ebp, 0x14 */
        const uint32_t t20 = (uint32_t)(ebp + 0x14u);
        ebp = t20;
        /* 47c53f add esp, 0xc */
        const uint32_t t21 = (uint32_t)(esp + 0xcu);
        esp = t21;
        /* 47c542 test eax, eax */
        const uint32_t t22 = (eax & eax);
        /* 47c544 je 0x47c54f */
        if (t22 == 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_47c54f;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_47c546;
        L_47c35d: COVX(0x47c35d);
        /* 47c35d mov edx, dword ptr [esp + 0x14] */
        edx = rd32((gp(g, esp) + 0x14));
        /* 47c361 mov edi, dword ptr [edx] */
        edi = rd32(gp(g, edx));
        /* 47c363 mov ebp, dword ptr [edi + 0x10] */
        ebp = rd32((gp(g, edi) + 0x10));
        /* 47c366 fld dword ptr [ebp + 0x10] */
        const double t23 = (double)ldf((gp(g, ebp) + 0x10));
        /* 47c369 lea esi, [ebp + 0x8] */
        esi = (uint32_t)(ebp + 0x8u);
        /* 47c36c sub esp, 0xc */
        const uint32_t t24 = (uint32_t)(esp - 0xcu);
        const uint32_t t25 = esp;
        esp = t24;
        /* 47c36f fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t23);
        /* 47c373 mov eax, ebx */
        eax = ebx;
        /* 47c375 fld dword ptr [esi + 0x4] */
        const double t26 = (double)ldf((gp(g, esi) + 0x4));
        /* 47c378 mov dword ptr [esp + 0x1c], ebp */
        wr32((gp(g, esp) + 0x1c), ebp);
        /* 47c37c fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t26);
        /* 47c380 fld dword ptr [esi] */
        const double t27 = (double)ldf(gp(g, esi));
        /* 47c382 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t27);
        /* 47c385 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x47c38au, 0, 0);
        /* 47c38a mov eax, dword ptr [ebp + 0x1c] */
        eax = rd32((gp(g, ebp) + 0x1c));
        /* 47c38d add ebp, 0x14 */
        const uint32_t t28 = (uint32_t)(ebp + 0x14u);
        ebp = t28;
        /* 47c390 add esp, 0xc */
        const uint32_t t29 = (uint32_t)(esp + 0xcu);
        esp = t29;
        /* 47c393 test eax, eax */
        const uint32_t t30 = (eax & eax);
        /* 47c395 je 0x47c3a0 */
        if (t30 == 0) {
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_47c3a0;
        }
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_47c397;
        L_47c6ca: COVX(0x47c6ca);
        /* 47c6ca pop edi */
        const uint32_t t31 = rd32(gp(g, esp));
        esp += 4;
        edi = t31;
        /* 47c6cb pop esi */
        const uint32_t t32 = rd32(gp(g, esp));
        esp += 4;
        esi = t32;
        /* 47c6cc pop ebp */
        const uint32_t t33 = rd32(gp(g, esp));
        esp += 4;
        ebp = t33;
        /* 47c6cd pop ebx */
        const uint32_t t34 = rd32(gp(g, esp));
        esp += 4;
        ebx = t34;
        /* 47c6ce add esp, 0xc */
        const uint32_t t35 = (uint32_t)(esp + 0xcu);
        esp = t35;
        /* 47c6d1 ret  */
        esp += 4;
        goto out;
        L_47c6c5: COVX(0x47c6c5);
        /* 47c6c5 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_47c6ca;
        L_47c54f: COVX(0x47c54f);
        /* 47c54f mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 47c552 test eax, eax */
        const uint32_t t36 = (eax & eax);
        /* 47c554 je 0x47c55f */
        if (t36 == 0) {
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_47c55f;
        }
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_47c556;
        L_47c546: COVX(0x47c546);
        /* 47c546 push eax */
        const uint32_t t37 = eax;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 47c547 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47c54cu, 0, 0);
        /* 47c54c add esp, 0x4 */
        const uint32_t t38 = (uint32_t)(esp + 0x4u);
        esp = t38;
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_47c54f;
        L_47c3a0: COVX(0x47c3a0);
        /* 47c3a0 mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 47c3a3 test eax, eax */
        const uint32_t t39 = (eax & eax);
        /* 47c3a5 je 0x47c3b0 */
        if (t39 == 0) {
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_47c3b0;
        }
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_47c3a7;
        L_47c397: COVX(0x47c397);
        /* 47c397 push eax */
        const uint32_t t40 = eax;
        esp -= 4; wr32(gp(g, esp), t40);
        /* 47c398 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47c39du, 0, 0);
        /* 47c39d add esp, 0x4 */
        const uint32_t t41 = (uint32_t)(esp + 0x4u);
        esp = t41;
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_47c3a0;
        L_47c55f: COVX(0x47c55f);
        /* 47c55f mov eax, dword ptr [ebp] */
        eax = rd32(gp(g, ebp));
        /* 47c562 test eax, eax */
        const uint32_t t42 = (eax & eax);
        /* 47c564 je 0x47c56f */
        if (t42 == 0) {
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_47c56f;
        }
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_47c566;
        L_47c556: COVX(0x47c556);
        /* 47c556 push eax */
        const uint32_t t43 = eax;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 47c557 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47c55cu, 0, 0);
        /* 47c55c add esp, 0x4 */
        const uint32_t t44 = (uint32_t)(esp + 0x4u);
        esp = t44;
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_47c55f;
        L_47c3b0: COVX(0x47c3b0);
        /* 47c3b0 mov eax, dword ptr [ebp] */
        eax = rd32(gp(g, ebp));
        /* 47c3b3 test eax, eax */
        const uint32_t t45 = (eax & eax);
        /* 47c3b5 je 0x47c3c0 */
        if (t45 == 0) {
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_47c3c0;
        }
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_47c3b7;
        L_47c3a7: COVX(0x47c3a7);
        /* 47c3a7 push eax */
        const uint32_t t46 = eax;
        esp -= 4; wr32(gp(g, esp), t46);
        /* 47c3a8 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47c3adu, 0, 0);
        /* 47c3ad add esp, 0x4 */
        const uint32_t t47 = (uint32_t)(esp + 0x4u);
        esp = t47;
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_47c3b0;
        L_47c56f: COVX(0x47c56f);
        /* 47c56f test dword ptr [edi + 0x1c], 0x400000 */
        const uint32_t t48 = (rd32((gp(g, edi) + 0x1c)) & 0x400000u);
        /* 47c576 je 0x47c5af */
        if (t48 == 0) {
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_47c5af;
        }
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_47c578;
        L_47c566: COVX(0x47c566);
        /* 47c566 push eax */
        const uint32_t t49 = eax;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 47c567 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47c56cu, 0, 0);
        /* 47c56c add esp, 0x4 */
        const uint32_t t50 = (uint32_t)(esp + 0x4u);
        esp = t50;
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_47c56f;
        L_47c3c0: COVX(0x47c3c0);
        /* 47c3c0 test dword ptr [edi + 0x1c], 0x400000 */
        const uint32_t t51 = (rd32((gp(g, edi) + 0x1c)) & 0x400000u);
        /* 47c3c7 je 0x47c3ff */
        if (t51 == 0) {
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_47c3ff;
        }
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_47c3c9;
        L_47c3b7: COVX(0x47c3b7);
        /* 47c3b7 push eax */
        const uint32_t t52 = eax;
        esp -= 4; wr32(gp(g, esp), t52);
        /* 47c3b8 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47c3bdu, 0, 0);
        /* 47c3bd add esp, 0x4 */
        const uint32_t t53 = (uint32_t)(esp + 0x4u);
        esp = t53;
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_47c3c0;
        L_47c5af: COVX(0x47c5af);
        /* 47c5af cmp dword ptr [0x1a5a2d8], 0x0 */
        const uint32_t t54 = rd32(g + (uint32_t)(0x1a5a2d8u));
        const uint32_t t55 = 0x0u;
        /* 47c5b6 je 0x47c5f4 */
        if (t54 == t55) {
        fl_z = (uint32_t)t54 == (uint32_t)t55; fl_s = ((int32_t)(uint32_t)(t54 - t55) < 0);
        goto L_47c5f4;
        }
        fl_z = (uint32_t)t54 == (uint32_t)t55; fl_s = ((int32_t)(uint32_t)(t54 - t55) < 0);
        goto L_47c5b8;
        L_47c578: COVX(0x47c578);
        /* 47c578 cmp dword ptr [0x1a55808], 0x0 */
        const uint32_t t56 = rd32(g + (uint32_t)(0x1a55808u));
        const uint32_t t57 = 0x0u;
        /* 47c57f mov byte ptr [0x25effcc], 0x0 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x0u);
        /* 47c586 jne 0x47c5af */
        if (t56 != t57) {
        fl_z = (uint32_t)t56 == (uint32_t)t57; fl_s = ((int32_t)(uint32_t)(t56 - t57) < 0);
        goto L_47c5af;
        }
        fl_z = (uint32_t)t56 == (uint32_t)t57; fl_s = ((int32_t)(uint32_t)(t56 - t57) < 0);
        goto L_47c588;
        L_47c3ff: COVX(0x47c3ff);
        /* 47c3ff cmp dword ptr [0x1a5a2d8], 0x0 */
        const uint32_t t58 = rd32(g + (uint32_t)(0x1a5a2d8u));
        const uint32_t t59 = 0x0u;
        /* 47c406 je 0x47c444 */
        if (t58 == t59) {
        fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
        goto L_47c444;
        }
        fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
        goto L_47c408;
        L_47c3c9: COVX(0x47c3c9);
        /* 47c3c9 cmp dword ptr [0x1a55808], 0x0 */
        const uint32_t t60 = rd32(g + (uint32_t)(0x1a55808u));
        const uint32_t t61 = 0x0u;
        /* 47c3d0 mov byte ptr [0x25effcc], 0x0 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x0u);
        /* 47c3d7 jne 0x47c3ff */
        if (t60 != t61) {
        fl_z = (uint32_t)t60 == (uint32_t)t61; fl_s = ((int32_t)(uint32_t)(t60 - t61) < 0);
        goto L_47c3ff;
        }
        fl_z = (uint32_t)t60 == (uint32_t)t61; fl_s = ((int32_t)(uint32_t)(t60 - t61) < 0);
        goto L_47c3d9;
        L_47c5f4: COVX(0x47c5f4);
        /* 47c5f4 test dword ptr [edi + 0x1c], 0x1000000 */
        const uint32_t t62 = (rd32((gp(g, edi) + 0x1c)) & 0x1000000u);
        /* 47c5fb je 0x47c60b */
        if (t62 == 0) {
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_47c60b;
        }
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_47c5fd;
        L_47c5b8: COVX(0x47c5b8);
        /* 47c5b8 test dword ptr [edi + 0x1c], 0x8000 */
        const uint32_t t63 = (rd32((gp(g, edi) + 0x1c)) & 0x8000u);
        /* 47c5bf jne 0x47c5d8 */
        if (t63 != 0) {
        fl_z = t63 == 0; fl_s = ((int32_t)t63 < 0);
        goto L_47c5d8;
        }
        fl_z = t63 == 0; fl_s = ((int32_t)t63 < 0);
        goto L_47c5c1;
        L_47c588: COVX(0x47c588);
        /* 47c588 mov ecx, dword ptr [0x19341c0] */
        ecx = rd32(g + (uint32_t)(0x19341c0u));
        /* 47c58e fld dword ptr [0x19341c8] */
        const double t64 = (double)ldf(g + (uint32_t)(0x19341c8u));
        /* 47c594 push ecx */
        const uint32_t t65 = ecx;
        esp -= 4; wr32(gp(g, esp), t65);
        /* 47c595 sub esp, 0x8 */
        const uint32_t t66 = (uint32_t)(esp - 0x8u);
        const uint32_t t67 = esp;
        esp = t66;
        /* 47c598 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t64);
        /* 47c59c fld dword ptr [0x19341c4] */
        const double t68 = (double)ldf(g + (uint32_t)(0x19341c4u));
        /* 47c5a2 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t68);
        /* 47c5a5 push 0x0 */
        const uint32_t t69 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t69);
        /* 47c5a7 call 0x420510 */
        CALL(sub_420510, 0x420510u, 0x47c5acu, 0, 0);
        /* 47c5ac add esp, 0x10 */
        const uint32_t t70 = (uint32_t)(esp + 0x10u);
        esp = t70;
        fl_z = t70 == 0; fl_s = ((int32_t)t70 < 0);
        goto L_47c5af;
        L_47c444: COVX(0x47c444);
        /* 47c444 test dword ptr [edi + 0x1c], 0x1000000 */
        const uint32_t t71 = (rd32((gp(g, edi) + 0x1c)) & 0x1000000u);
        /* 47c44b je 0x47c45b */
        if (t71 == 0) {
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_47c45b;
        }
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_47c44d;
        L_47c408: COVX(0x47c408);
        /* 47c408 test dword ptr [edi + 0x1c], 0x8000 */
        const uint32_t t72 = (rd32((gp(g, edi) + 0x1c)) & 0x8000u);
        /* 47c40f jne 0x47c428 */
        if (t72 != 0) {
        fl_z = t72 == 0; fl_s = ((int32_t)t72 < 0);
        goto L_47c428;
        }
        fl_z = t72 == 0; fl_s = ((int32_t)t72 < 0);
        goto L_47c411;
        L_47c3d9: COVX(0x47c3d9);
        /* 47c3d9 mov eax, dword ptr [0x19341c0] */
        eax = rd32(g + (uint32_t)(0x19341c0u));
        /* 47c3de fld dword ptr [0x19341c8] */
        const double t73 = (double)ldf(g + (uint32_t)(0x19341c8u));
        /* 47c3e4 push eax */
        const uint32_t t74 = eax;
        esp -= 4; wr32(gp(g, esp), t74);
        /* 47c3e5 sub esp, 0x8 */
        const uint32_t t75 = (uint32_t)(esp - 0x8u);
        const uint32_t t76 = esp;
        esp = t75;
        /* 47c3e8 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t73);
        /* 47c3ec fld dword ptr [0x19341c4] */
        const double t77 = (double)ldf(g + (uint32_t)(0x19341c4u));
        /* 47c3f2 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t77);
        /* 47c3f5 push 0x0 */
        const uint32_t t78 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t78);
        /* 47c3f7 call 0x420510 */
        CALL(sub_420510, 0x420510u, 0x47c3fcu, 0, 0);
        /* 47c3fc add esp, 0x10 */
        const uint32_t t79 = (uint32_t)(esp + 0x10u);
        esp = t79;
        fl_z = t79 == 0; fl_s = ((int32_t)t79 < 0);
        goto L_47c3ff;
        L_47c60b: COVX(0x47c60b);
        /* 47c60b mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 47c60f mov eax, dword ptr [ecx + 0x4] */
        eax = rd32((gp(g, ecx) + 0x4));
        /* 47c612 call 0x42e6c0 */
        CALL(sub_42e6c0, 0x42e6c0u, 0x47c617u, 0, 0);
        goto L_47c617;
        L_47c5fd: COVX(0x47c5fd);
        /* 47c5fd mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 47c601 mov eax, dword ptr [eax + 0x4] */
        eax = rd32((gp(g, eax) + 0x4));
        /* 47c604 call 0x42e6c0 */
        CALL(sub_42e6c0, 0x42e6c0u, 0x47c609u, 0, 0);
        /* 47c609 jmp 0x47c617 */
        goto L_47c617;
        L_47c5d8: COVX(0x47c5d8);
        /* 47c5d8 mov edx, dword ptr [esp + 0x10] */
        edx = rd32((gp(g, esp) + 0x10));
        /* 47c5dc mov ebx, dword ptr [edx + 0x4] */
        ebx = rd32((gp(g, edx) + 0x4));
        /* 47c5df call 0x42b5a0 */
        CALL(sub_42b5a0, 0x42b5a0u, 0x47c5e4u, 0, 0);
        /* 47c5e4 test dword ptr [edi + 0x1c], 0x8000 */
        const uint32_t t80 = (rd32((gp(g, edi) + 0x1c)) & 0x8000u);
        /* 47c5eb jne 0x47c617 */
        if (t80 != 0) {
        fl_z = t80 == 0; fl_s = ((int32_t)t80 < 0);
        goto L_47c617;
        }
        fl_z = t80 == 0; fl_s = ((int32_t)t80 < 0);
        goto L_47c5ed;
        L_47c5c1: COVX(0x47c5c1);
        /* 47c5c1 fld dword ptr [edi + 0xc] */
        const double t81 = (double)ldf((gp(g, edi) + 0xc));
        /* 47c5c4 push ecx */
        const uint32_t t82 = ecx;
        esp -= 4; wr32(gp(g, esp), t82);
        /* 47c5c5 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t81);
        /* 47c5c8 push edi */
        const uint32_t t83 = edi;
        esp -= 4; wr32(gp(g, esp), t83);
        /* 47c5c9 call 0x495eb0 */
        CALL(sub_495eb0, 0x495eb0u, 0x47c5ceu, 0, 0);
        /* 47c5ce push ebp */
        const uint32_t t84 = ebp;
        esp -= 4; wr32(gp(g, esp), t84);
        /* 47c5cf push esi */
        const uint32_t t85 = esi;
        esp -= 4; wr32(gp(g, esp), t85);
        /* 47c5d0 call 0x496160 */
        CALL(sub_496160, 0x496160u, 0x47c5d5u, 0, 0);
        /* 47c5d5 add esp, 0x10 */
        const uint32_t t86 = (uint32_t)(esp + 0x10u);
        esp = t86;
        fl_z = t86 == 0; fl_s = ((int32_t)t86 < 0);
        goto L_47c5d8;
        L_47c45b: COVX(0x47c45b);
        /* 47c45b mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 47c45f mov eax, dword ptr [eax + 0x4] */
        eax = rd32((gp(g, eax) + 0x4));
        /* 47c462 call 0x42e6c0 */
        CALL(sub_42e6c0, 0x42e6c0u, 0x47c467u, 0, 0);
        goto L_47c467;
        L_47c44d: COVX(0x47c44d);
        /* 47c44d mov edx, dword ptr [esp + 0x10] */
        edx = rd32((gp(g, esp) + 0x10));
        /* 47c451 mov eax, dword ptr [edx + 0x4] */
        eax = rd32((gp(g, edx) + 0x4));
        /* 47c454 call 0x42e6c0 */
        CALL(sub_42e6c0, 0x42e6c0u, 0x47c459u, 0, 0);
        /* 47c459 jmp 0x47c467 */
        goto L_47c467;
        L_47c428: COVX(0x47c428);
        /* 47c428 mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 47c42c mov ebx, dword ptr [ecx + 0x4] */
        ebx = rd32((gp(g, ecx) + 0x4));
        /* 47c42f call 0x42b5a0 */
        CALL(sub_42b5a0, 0x42b5a0u, 0x47c434u, 0, 0);
        /* 47c434 test dword ptr [edi + 0x1c], 0x8000 */
        const uint32_t t87 = (rd32((gp(g, edi) + 0x1c)) & 0x8000u);
        /* 47c43b jne 0x47c467 */
        if (t87 != 0) {
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_47c467;
        }
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_47c43d;
        L_47c411: COVX(0x47c411);
        /* 47c411 fld dword ptr [edi + 0xc] */
        const double t88 = (double)ldf((gp(g, edi) + 0xc));
        /* 47c414 push ecx */
        const uint32_t t89 = ecx;
        esp -= 4; wr32(gp(g, esp), t89);
        /* 47c415 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t88);
        /* 47c418 push edi */
        const uint32_t t90 = edi;
        esp -= 4; wr32(gp(g, esp), t90);
        /* 47c419 call 0x495eb0 */
        CALL(sub_495eb0, 0x495eb0u, 0x47c41eu, 0, 0);
        /* 47c41e push ebp */
        const uint32_t t91 = ebp;
        esp -= 4; wr32(gp(g, esp), t91);
        /* 47c41f push esi */
        const uint32_t t92 = esi;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 47c420 call 0x496160 */
        CALL(sub_496160, 0x496160u, 0x47c425u, 0, 0);
        /* 47c425 add esp, 0x10 */
        const uint32_t t93 = (uint32_t)(esp + 0x10u);
        esp = t93;
        fl_z = t93 == 0; fl_s = ((int32_t)t93 < 0);
        goto L_47c428;
        L_47c617: COVX(0x47c617);
        /* 47c617 test dword ptr [edi + 0x1c], 0x400000 */
        const uint32_t t94 = (rd32((gp(g, edi) + 0x1c)) & 0x400000u);
        /* 47c61e je 0x47c65b */
        if (t94 == 0) {
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_47c65b;
        }
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_47c620;
        L_47c5ed: COVX(0x47c5ed);
        /* 47c5ed call 0x496310 */
        CALL(sub_496310, 0x496310u, 0x47c5f2u, 0, 0);
        /* 47c5f2 jmp 0x47c617 */
        goto L_47c617;
        L_47c467: COVX(0x47c467);
        /* 47c467 test dword ptr [edi + 0x1c], 0x400000 */
        const uint32_t t95 = (rd32((gp(g, edi) + 0x1c)) & 0x400000u);
        /* 47c46e je 0x47c4ac */
        if (t95 == 0) {
        fl_z = t95 == 0; fl_s = ((int32_t)t95 < 0);
        goto L_47c4ac;
        }
        fl_z = t95 == 0; fl_s = ((int32_t)t95 < 0);
        goto L_47c470;
        L_47c43d: COVX(0x47c43d);
        /* 47c43d call 0x496310 */
        CALL(sub_496310, 0x496310u, 0x47c442u, 0, 0);
        /* 47c442 jmp 0x47c467 */
        goto L_47c467;
        L_47c65b: COVX(0x47c65b);
        /* 47c65b mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47c661 lea eax, [ebx - 0x30] */
        eax = (uint32_t)(ebx + 0xffffffd0u);
        /* 47c664 cmp eax, dword ptr [0x267053c] */
        const uint32_t t96 = eax;
        const uint32_t t97 = rd32(g + (uint32_t)(0x267053cu));
        /* 47c66a jb 0x47c674 */
        if (t96 < t97) {
        fl_z = (uint32_t)t96 == (uint32_t)t97; fl_s = ((int32_t)(uint32_t)(t96 - t97) < 0);
        goto L_47c674;
        }
        fl_z = (uint32_t)t96 == (uint32_t)t97; fl_s = ((int32_t)(uint32_t)(t96 - t97) < 0);
        goto L_47c66c;
        L_47c620: COVX(0x47c620);
        /* 47c620 cmp dword ptr [0x1a55808], 0x0 */
        const uint32_t t98 = rd32(g + (uint32_t)(0x1a55808u));
        const uint32_t t99 = 0x0u;
        /* 47c627 mov byte ptr [0x25effcc], 0x1 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
        /* 47c62e jne 0x47c65b */
        if (t98 != t99) {
        fl_z = (uint32_t)t98 == (uint32_t)t99; fl_s = ((int32_t)(uint32_t)(t98 - t99) < 0);
        goto L_47c65b;
        }
        fl_z = (uint32_t)t98 == (uint32_t)t99; fl_s = ((int32_t)(uint32_t)(t98 - t99) < 0);
        goto L_47c630;
        L_47c4ac: COVX(0x47c4ac);
        /* 47c4ac mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47c4b2 lea eax, [ebx - 0x30] */
        eax = (uint32_t)(ebx + 0xffffffd0u);
        /* 47c4b5 cmp eax, dword ptr [0x267053c] */
        const uint32_t t100 = eax;
        const uint32_t t101 = rd32(g + (uint32_t)(0x267053cu));
        /* 47c4bb jb 0x47c4c5 */
        if (t100 < t101) {
        fl_z = (uint32_t)t100 == (uint32_t)t101; fl_s = ((int32_t)(uint32_t)(t100 - t101) < 0);
        goto L_47c4c5;
        }
        fl_z = (uint32_t)t100 == (uint32_t)t101; fl_s = ((int32_t)(uint32_t)(t100 - t101) < 0);
        goto L_47c4bd;
        L_47c470: COVX(0x47c470);
        /* 47c470 cmp dword ptr [0x1a55808], 0x0 */
        const uint32_t t102 = rd32(g + (uint32_t)(0x1a55808u));
        const uint32_t t103 = 0x0u;
        /* 47c477 mov byte ptr [0x25effcc], 0x1 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
        /* 47c47e jne 0x47c4ac */
        if (t102 != t103) {
        fl_z = (uint32_t)t102 == (uint32_t)t103; fl_s = ((int32_t)(uint32_t)(t102 - t103) < 0);
        goto L_47c4ac;
        }
        fl_z = (uint32_t)t102 == (uint32_t)t103; fl_s = ((int32_t)(uint32_t)(t102 - t103) < 0);
        goto L_47c480;
        L_47c674: COVX(0x47c674);
        /* 47c674 lea eax, [ebx + 0x30] */
        eax = (uint32_t)(ebx + 0x30u);
        /* 47c677 cmp eax, dword ptr [0x2670588] */
        const uint32_t t104 = eax;
        const uint32_t t105 = rd32(g + (uint32_t)(0x2670588u));
        /* 47c67d ja 0x47c692 */
        if (t104 > t105) {
        fl_z = (uint32_t)t104 == (uint32_t)t105; fl_s = ((int32_t)(uint32_t)(t104 - t105) < 0);
        goto L_47c692;
        }
        fl_z = (uint32_t)t104 == (uint32_t)t105; fl_s = ((int32_t)(uint32_t)(t104 - t105) < 0);
        goto L_47c67f;
        L_47c66c: COVX(0x47c66c);
        /* 47c66c mov ebx, eax */
        ebx = eax;
        /* 47c66e mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_47c674;
        L_47c630: COVX(0x47c630);
        /* 47c630 mov edx, dword ptr [0x19341c0] */
        edx = rd32(g + (uint32_t)(0x19341c0u));
        /* 47c636 fld dword ptr [0x19341c8] */
        const double t106 = (double)ldf(g + (uint32_t)(0x19341c8u));
        /* 47c63c mov eax, dword ptr [0x193411c] */
        eax = rd32(g + (uint32_t)(0x193411cu));
        /* 47c641 push edx */
        const uint32_t t107 = edx;
        esp -= 4; wr32(gp(g, esp), t107);
        /* 47c642 sub esp, 0x8 */
        const uint32_t t108 = (uint32_t)(esp - 0x8u);
        const uint32_t t109 = esp;
        esp = t108;
        /* 47c645 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t106);
        /* 47c649 fld dword ptr [0x19341c4] */
        const double t110 = (double)ldf(g + (uint32_t)(0x19341c4u));
        /* 47c64f fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t110);
        /* 47c652 push eax */
        const uint32_t t111 = eax;
        esp -= 4; wr32(gp(g, esp), t111);
        /* 47c653 call 0x420510 */
        CALL(sub_420510, 0x420510u, 0x47c658u, 0, 0);
        /* 47c658 add esp, 0x10 */
        const uint32_t t112 = (uint32_t)(esp + 0x10u);
        esp = t112;
        fl_z = t112 == 0; fl_s = ((int32_t)t112 < 0);
        goto L_47c65b;
        L_47c4c5: COVX(0x47c4c5);
        /* 47c4c5 lea eax, [ebx + 0x30] */
        eax = (uint32_t)(ebx + 0x30u);
        /* 47c4c8 cmp eax, dword ptr [0x2670588] */
        const uint32_t t113 = eax;
        const uint32_t t114 = rd32(g + (uint32_t)(0x2670588u));
        /* 47c4ce ja 0x47c4e3 */
        if (t113 > t114) {
        fl_z = (uint32_t)t113 == (uint32_t)t114; fl_s = ((int32_t)(uint32_t)(t113 - t114) < 0);
        goto L_47c4e3;
        }
        fl_z = (uint32_t)t113 == (uint32_t)t114; fl_s = ((int32_t)(uint32_t)(t113 - t114) < 0);
        goto L_47c4d0;
        L_47c4bd: COVX(0x47c4bd);
        /* 47c4bd mov ebx, eax */
        ebx = eax;
        /* 47c4bf mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_47c4c5;
        L_47c480: COVX(0x47c480);
        /* 47c480 mov ecx, dword ptr [0x19341c0] */
        ecx = rd32(g + (uint32_t)(0x19341c0u));
        /* 47c486 fld dword ptr [0x19341c8] */
        const double t115 = (double)ldf(g + (uint32_t)(0x19341c8u));
        /* 47c48c mov edx, dword ptr [0x193411c] */
        edx = rd32(g + (uint32_t)(0x193411cu));
        /* 47c492 push ecx */
        const uint32_t t116 = ecx;
        esp -= 4; wr32(gp(g, esp), t116);
        /* 47c493 sub esp, 0x8 */
        const uint32_t t117 = (uint32_t)(esp - 0x8u);
        const uint32_t t118 = esp;
        esp = t117;
        /* 47c496 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t115);
        /* 47c49a fld dword ptr [0x19341c4] */
        const double t119 = (double)ldf(g + (uint32_t)(0x19341c4u));
        /* 47c4a0 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t119);
        /* 47c4a3 push edx */
        const uint32_t t120 = edx;
        esp -= 4; wr32(gp(g, esp), t120);
        /* 47c4a4 call 0x420510 */
        CALL(sub_420510, 0x420510u, 0x47c4a9u, 0, 0);
        /* 47c4a9 add esp, 0x10 */
        const uint32_t t121 = (uint32_t)(esp + 0x10u);
        esp = t121;
        fl_z = t121 == 0; fl_s = ((int32_t)t121 < 0);
        goto L_47c4ac;
        L_47c692: COVX(0x47c692);
        /* 47c692 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 47c696 add dword ptr [esp + 0x14], 0x4 */
        const uint32_t t122 = (uint32_t)(rd32((gp(g, esp) + 0x14)) + 0x4u);
        wr32((gp(g, esp) + 0x14), t122);
        /* 47c69b dec eax */
        const uint32_t t123 = (uint32_t)(eax - 1u);
        eax = t123;
        /* 47c69c mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 47c6a0 test eax, eax */
        const uint32_t t124 = (eax & eax);
        /* 47c6a2 jg 0x47c50c */
        if ((int32_t)t124 > 0) {
        fl_z = t124 == 0; fl_s = ((int32_t)t124 < 0);
        goto L_47c50c;
        }
        fl_z = t124 == 0; fl_s = ((int32_t)t124 < 0);
        goto L_47c6a8;
        L_47c67f: COVX(0x47c67f);
        /* 47c67f mov esi, ebx */
        esi = ebx;
        /* 47c681 mov ecx, 0xc */
        ecx = 0xcu;
        /* 47c686 mov edi, eax */
        edi = eax;
        /* 47c688 mov ebx, eax */
        ebx = eax;
        /* 47c68a rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 47c68c mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_47c692;
        L_47c4e3: COVX(0x47c4e3);
        /* 47c4e3 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 47c4e7 add dword ptr [esp + 0x14], 0x4 */
        const uint32_t t125 = (uint32_t)(rd32((gp(g, esp) + 0x14)) + 0x4u);
        wr32((gp(g, esp) + 0x14), t125);
        /* 47c4ec dec eax */
        const uint32_t t126 = (uint32_t)(eax - 1u);
        eax = t126;
        /* 47c4ed mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 47c4f1 test eax, eax */
        const uint32_t t127 = (eax & eax);
        /* 47c4f3 jg 0x47c35d */
        if ((int32_t)t127 > 0) {
        fl_z = t127 == 0; fl_s = ((int32_t)t127 < 0);
        goto L_47c35d;
        }
        fl_z = t127 == 0; fl_s = ((int32_t)t127 < 0);
        goto L_47c4f9;
        L_47c4d0: COVX(0x47c4d0);
        /* 47c4d0 mov esi, ebx */
        esi = ebx;
        /* 47c4d2 mov ecx, 0xc */
        ecx = 0xcu;
        /* 47c4d7 mov edi, eax */
        edi = eax;
        /* 47c4d9 mov ebx, eax */
        ebx = eax;
        /* 47c4db rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 47c4dd mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_47c4e3;
        L_47c6a8: COVX(0x47c6a8);
        /* 47c6a8 jmp 0x47c6b0 */
        goto L_47c6b0;
        L_47c4f9: COVX(0x47c4f9);
        /* 47c4f9 jmp 0x47c6b0 */
        goto L_47c6b0;
    
out:
    X86C_EPILOGUE
}
void *sub_47c2e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x47C2E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_47c2e0(s, g, SELF, 1); else body_47c2e0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_47c6e0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47c6e0: COVX(0x47c6e0);
        /* 47c6e0 mov eax, dword ptr [0x19459dc] */
        eax = rd32(g + (uint32_t)(0x19459dcu));
        /* 47c6e5 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 47c6e6 push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 47c6e7 mov esi, dword ptr [eax + 0x14] */
        esi = rd32((gp(g, eax) + 0x14));
        /* 47c6ea push edi */
        const uint32_t t2 = edi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 47c6eb test esi, esi */
        const uint32_t t3 = (esi & esi);
        /* 47c6ed je 0x47c753 */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_47c753;
        }
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_47c6ef;
        L_47c753: COVX(0x47c753);
        /* 47c753 pop edi */
        const uint32_t t4 = rd32(gp(g, esp));
        esp += 4;
        edi = t4;
        /* 47c754 pop esi */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        esi = t5;
        /* 47c755 pop ebx */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        ebx = t6;
        /* 47c756 ret  */
        esp += 4;
        goto out;
        L_47c6ef: COVX(0x47c6ef);
        /* 47c6ef movsx edi, word ptr [eax + 0x6] */
        edi = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, eax) + 0x6));
        /* 47c6f3 mov eax, dword ptr [eax + 0x1c] */
        eax = rd32((gp(g, eax) + 0x1c));
        /* 47c6f6 mov ecx, dword ptr [0x2670544] */
        ecx = rd32(g + (uint32_t)(0x2670544u));
        /* 47c6fc or dword ptr [0x25f02d8], 0x2400 */
        const uint32_t t7 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x2400u);
        wr32(g + (uint32_t)(0x25f02d8u), t7);
        /* 47c706 mov dword ptr [ecx + 0x20], eax */
        wr32((gp(g, ecx) + 0x20), eax);
        /* 47c709 test edi, edi */
        const uint32_t t8 = (edi & edi);
        /* 47c70b jle 0x47c749 */
        if ((int32_t)t8 <= 0) {
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_47c749;
        }
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_47c70d;
        L_47c749: COVX(0x47c749);
        /* 47c749 and dword ptr [0x25f02d8], 0xffffdbff */
        const uint32_t t9 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffffdbffu);
        wr32(g + (uint32_t)(0x25f02d8u), t9);
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_47c753;
        L_47c70d: COVX(0x47c70d);
        /* 47c70d lea ecx, [ecx] */
        ecx = (uint32_t)(ecx);
        goto L_47c710;
        L_47c710: COVX(0x47c710);
        /* 47c710 fld dword ptr [esi] */
        const double t10 = (double)ldf(gp(g, esi));
        /* 47c712 mov ebx, dword ptr [esi + 0xc] */
        ebx = rd32((gp(g, esi) + 0xc));
        /* 47c715 push ecx */
        const uint32_t t11 = ecx;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 47c716 mov ecx, dword ptr [esi + 0x10] */
        ecx = rd32((gp(g, esi) + 0x10));
        /* 47c719 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t10);
        /* 47c71c mov dword ptr [0x25efe54], 0x25efe60 */
        wr32(g + (uint32_t)(0x25efe54u), 0x25efe60u);
        /* 47c726 call 0x7819a0 */
        CALL(sub_7819a0, 0x7819a0u, 0x47c72bu, 0, 0);
        /* 47c72b add esp, 0x4 */
        const uint32_t t12 = (uint32_t)(esp + 0x4u);
        esp = t12;
        /* 47c72e push ebx */
        const uint32_t t13 = ebx;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 47c72f mov dword ptr [0x1d19c0c], 0x42e660 */
        wr32(g + (uint32_t)(0x1d19c0cu), 0x42e660u);
        /* 47c739 call 0x782420 */
        CALL(sub_782420, 0x782420u, 0x47c73eu, 0, 0);
        /* 47c73e dec edi */
        const uint32_t t14 = (uint32_t)(edi - 1u);
        edi = t14;
        /* 47c73f add esp, 0x4 */
        const uint32_t t15 = (uint32_t)(esp + 0x4u);
        esp = t15;
        /* 47c742 add esi, 0x14 */
        const uint32_t t16 = (uint32_t)(esi + 0x14u);
        esi = t16;
        /* 47c745 test edi, edi */
        const uint32_t t17 = (edi & edi);
        /* 47c747 jg 0x47c710 */
        if ((int32_t)t17 > 0) {
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_47c710;
        }
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_47c749;
    
out:
    X86C_EPILOGUE
}
void *sub_47c6e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x47C6E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_47c6e0(s, g, SELF, 1); else body_47c6e0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_47cae0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47cae0: COVX(0x47cae0);
        /* 47cae0 sub esp, 0x20 */
        const uint32_t t0 = (uint32_t)(esp - 0x20u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 47cae3 mov eax, dword ptr [0x19459dc] */
        eax = rd32(g + (uint32_t)(0x19459dcu));
        /* 47cae8 fld dword ptr [eax + 0xc] */
        const double t2 = (double)ldf((gp(g, eax) + 0xc));
        /* 47caeb push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 47caec push ebp */
        const uint32_t t4 = ebp;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 47caed fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t2);
        /* 47caf1 push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 47caf2 mov esi, dword ptr [eax + 0x10] */
        esi = rd32((gp(g, eax) + 0x10));
        /* 47caf5 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 47caf6 mov edi, dword ptr [0x1dd92a0] */
        edi = rd32(g + (uint32_t)(0x1dd92a0u));
        /* 47cafc test edi, edi */
        const uint32_t t7 = (edi & edi);
        /* 47cafe jne 0x47cb0b */
        if (t7 != 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_47cb0b;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_47cb00;
        L_47cb0b: COVX(0x47cb0b);
        /* 47cb0b mov ecx, dword ptr [0x174b064] */
        ecx = rd32(g + (uint32_t)(0x174b064u));
        /* 47cb11 mov dword ptr [esp + 0x10], ecx */
        wr32((gp(g, esp) + 0x10), ecx);
        goto L_47cb15;
        L_47cb00: COVX(0x47cb00);
        /* 47cb00 mov eax, dword ptr [0x174b060] */
        eax = rd32(g + (uint32_t)(0x174b060u));
        /* 47cb05 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 47cb09 jmp 0x47cb15 */
        goto L_47cb15;
        L_47cb15: COVX(0x47cb15);
        /* 47cb15 fld dword ptr [0x8af004] */
        const double t8 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 47cb1b mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47cb21 fst dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t8);
        /* 47cb25 lea ebp, [ebx + 0x30] */
        ebp = (uint32_t)(ebx + 0x30u);
        /* 47cb28 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t8);
        /* 47cb2c fld dword ptr [esp + 0x14] */
        const double t9 = (double)ldf((gp(g, esp) + 0x14));
        /* 47cb30 fld qword ptr [0x905788] */
        const double t10 = ldd(g + (uint32_t)(0x905788u));
        /* 47cb36 fmul st, st(1) */
        const double t11 = R(t10 * t9);
        /* 47cb38 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t11);
        /* 47cb3c fmul qword ptr [0x904e98] */
        const double t12 = R(t9 * ldd(g + (uint32_t)(0x904e98u)));
        /* 47cb42 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t12);
        /* 47cb46 cmp ebp, dword ptr [0x2670588] */
        const uint32_t t13 = ebp;
        const uint32_t t14 = rd32(g + (uint32_t)(0x2670588u));
        /* 47cb4c ja 0x47cb6c */
        if (t13 > t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_47cb6c;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_47cb4e;
        L_47cb6c: COVX(0x47cb6c);
        /* 47cb6c mov edx, dword ptr [4*edi + 0x1dd92b0] */
        edx = rd32(g + (uint32_t)(4*edi + 0x1dd92b0u));
        /* 47cb73 mov eax, dword ptr [edx + 0x10] */
        eax = rd32((gp(g, edx) + 0x10));
        /* 47cb76 test eax, eax */
        const uint32_t t15 = (eax & eax);
        /* 47cb78 je 0x47cb83 */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_47cb83;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_47cb7a;
        L_47cb4e: COVX(0x47cb4e);
        /* 47cb4e push 0x30 */
        const uint32_t t16 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 47cb50 push 0x25f02a0 */
        const uint32_t t17 = 0x25f02a0u;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 47cb55 push ebp */
        const uint32_t t18 = ebp;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 47cb56 call 0x7a62f0 */
        CALL(sub_7a62f0, 0x7a62f0u, 0x47cb5bu, 0, 0);
        /* 47cb5b mov edi, dword ptr [0x1dd92a0] */
        edi = rd32(g + (uint32_t)(0x1dd92a0u));
        /* 47cb61 mov ebx, ebp */
        ebx = ebp;
        /* 47cb63 add esp, 0xc */
        const uint32_t t19 = (uint32_t)(esp + 0xcu);
        esp = t19;
        /* 47cb66 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_47cb6c;
        L_47cb83: COVX(0x47cb83);
        /* 47cb83 mov eax, dword ptr [4*edi + 0x1dd92b0] */
        eax = rd32(g + (uint32_t)(4*edi + 0x1dd92b0u));
        /* 47cb8a mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 47cb8d test eax, eax */
        const uint32_t t20 = (eax & eax);
        /* 47cb8f je 0x47cb9a */
        if (t20 == 0) {
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_47cb9a;
        }
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_47cb91;
        L_47cb7a: COVX(0x47cb7a);
        /* 47cb7a push eax */
        const uint32_t t21 = eax;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 47cb7b call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47cb80u, 0, 0);
        /* 47cb80 add esp, 0x4 */
        const uint32_t t22 = (uint32_t)(esp + 0x4u);
        esp = t22;
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_47cb83;
        L_47cb9a: COVX(0x47cb9a);
        /* 47cb9a lea edx, [esp + 0x24] */
        edx = (uint32_t)(esp + 0x24u);
        /* 47cb9e push 0x0 */
        const uint32_t t23 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t23);
        /* 47cba0 mov ecx, edx */
        ecx = edx;
        /* 47cba2 mov eax, ebx */
        eax = ebx;
        /* 47cba4 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x47cba9u, 0, 0);
        /* 47cba9 add ebx, -0x30 */
        const uint32_t t24 = (uint32_t)(ebx + 0xffffffd0u);
        ebx = t24;
        /* 47cbac add esp, 0x4 */
        const uint32_t t25 = (uint32_t)(esp + 0x4u);
        esp = t25;
        /* 47cbaf cmp ebx, dword ptr [0x267053c] */
        const uint32_t t26 = ebx;
        const uint32_t t27 = rd32(g + (uint32_t)(0x267053cu));
        /* 47cbb5 jb 0x47cbbd */
        if (t26 < t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_47cbbd;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_47cbb7;
        L_47cb91: COVX(0x47cb91);
        /* 47cb91 push eax */
        const uint32_t t28 = eax;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 47cb92 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47cb97u, 0, 0);
        /* 47cb97 add esp, 0x4 */
        const uint32_t t29 = (uint32_t)(esp + 0x4u);
        esp = t29;
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_47cb9a;
        L_47cbbd: COVX(0x47cbbd);
        /* 47cbbd mov eax, dword ptr [4*edi + 0x1dd92b0] */
        eax = rd32(g + (uint32_t)(4*edi + 0x1dd92b0u));
        /* 47cbc4 fld dword ptr [eax] */
        const double t30 = (double)ldf(gp(g, eax));
        /* 47cbc6 mov ebx, dword ptr [esp + 0x10] */
        ebx = rd32((gp(g, esp) + 0x10));
        /* 47cbca fadd dword ptr [esp + 0x24] */
        const double t31 = R(t30 + (double)ldf((gp(g, esp) + 0x24)));
        /* 47cbce sub esp, 0x8 */
        const uint32_t t32 = (uint32_t)(esp - 0x8u);
        const uint32_t t33 = esp;
        esp = t32;
        /* 47cbd1 mov ecx, ebx */
        ecx = ebx;
        /* 47cbd3 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t31);
        /* 47cbd7 fld dword ptr [eax + 0x4] */
        const double t34 = (double)ldf((gp(g, eax) + 0x4));
        /* 47cbda fadd dword ptr [esp + 0x30] */
        const double t35 = R(t34 + (double)ldf((gp(g, esp) + 0x30)));
        /* 47cbde fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t35);
        /* 47cbe2 fld dword ptr [eax + 0x8] */
        const double t36 = (double)ldf((gp(g, eax) + 0x8));
        /* 47cbe5 fadd dword ptr [esp + 0x34] */
        const double t37 = R(t36 + (double)ldf((gp(g, esp) + 0x34)));
        /* 47cbe9 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t37);
        /* 47cbed fld dword ptr [eax + 0x8] */
        const double t38 = (double)ldf((gp(g, eax) + 0x8));
        /* 47cbf0 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t38);
        /* 47cbf4 fld dword ptr [eax] */
        const double t39 = (double)ldf(gp(g, eax));
        /* 47cbf6 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t39);
        /* 47cbf9 call 0x47c8d0 */
        CALL(sub_47c8d0, 0x47c8d0u, 0x47cbfeu, 0, 0);
        /* 47cbfe add esp, 0x8 */
        const uint32_t t40 = (uint32_t)(esp + 0x8u);
        esp = t40;
        /* 47cc01 and ebx, eax */
        const uint32_t t41 = (uint32_t)(ebx & eax);
        ebx = t41;
        /* 47cc03 test edi, edi */
        const uint32_t t42 = (edi & edi);
        /* 47cc05 jne 0x47cc0f */
        if (t42 != 0) {
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_47cc0f;
        }
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_47cc07;
        L_47cbb7: COVX(0x47cbb7);
        /* 47cbb7 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_47cbbd;
        L_47cc0f: COVX(0x47cc0f);
        /* 47cc0f mov dword ptr [0x174b06c], ebx */
        wr32(g + (uint32_t)(0x174b06cu), ebx);
        goto L_47cc15;
        L_47cc07: COVX(0x47cc07);
        /* 47cc07 mov dword ptr [0x174b068], ebx */
        wr32(g + (uint32_t)(0x174b068u), ebx);
        /* 47cc0d jmp 0x47cc15 */
        goto L_47cc15;
        L_47cc15: COVX(0x47cc15);
        /* Wave 15 Lever 2: pure C inner sphere-cull loop (replaces 500-1500x raw x86c R()/cmpcc()/par8() iterations) */
        {
            const uint32_t lt_ = rd32(g + 0x019459DCu);
            const int16_t cnt16_ = (int16_t)rd16z(g + lt_ + 2u);
            const int32_t cnt_ = (cnt16_ < 0) ? (int32_t)(int16_t)rd16z(g + lt_) : (int32_t)cnt16_;
            uint32_t out_n_ = 0u;
            if (cnt_ > 0) {
                const float hc_ = ldf(gp(g, esp) + 0x14u);
                const float cx_ = ldf(gp(g, esp) + 0x18u);
                const float cy_ = ldf(gp(g, esp) + 0x1Cu);
                const float cz_ = ldf(gp(g, esp) + 0x20u);
                const float big_ = ldf(g + 0x02670560u);
                const uint32_t dst_ = rd32(g + 0x01A5A2E4u);
                const uint32_t vmask_ = ebx;
                uint32_t p_ = esi;
                if (p24) {
                    for (int32_t i_ = 0; i_ < cnt_; i_++, p_ += 0x20u) {
                        if (i_ + 4 < cnt_) __builtin_prefetch(g + p_ + 0x80u, 0, 1);
                        const uint32_t bb_ = rd32(g + p_ + 0x18u);
                        if (bb_ && !(vmask_ & bb_)) continue;
                        const uint32_t fl_ = rd32(g + p_ + 0x1Cu);
                        if ((int32_t)fl_ >= 0) continue;
                        const float rr_ = ldf(g + p_ + 0x0Cu) + ((fl_ & 0x800000u) ? big_ : hc_);
                        const float dx_ = cx_ - ldf(g + p_);
                        if (rr_ < dx_) continue;
                        const float dy_ = cy_ - ldf(g + p_ + 4u);
                        if (!(dy_ <= rr_)) continue;
                        const float dz_ = cz_ - ldf(g + p_ + 8u);
                        if (!(dz_ <= rr_)) continue;
                        const float d2_ = (dx_ * dx_ + dy_ * dy_) + dz_ * dz_;
                        if (rr_ * rr_ < d2_) continue;
                        wr32(g + dst_ + 4u * out_n_, p_);
                        if (++out_n_ >= 0x400u) break;
                    }
                } else {
                    for (int32_t i_ = 0; i_ < cnt_; i_++, p_ += 0x20u) {
                        const uint32_t bb_ = rd32(g + p_ + 0x18u);
                        if (bb_ && !(vmask_ & bb_)) continue;
                        const uint32_t fl_ = rd32(g + p_ + 0x1Cu);
                        if ((int32_t)fl_ >= 0) continue;
                        const double rr_ = (double)(float)((double)ldf(g + p_ + 0x0Cu) + (double)((fl_ & 0x800000u) ? big_ : hc_));
                        const double dx_ = (double)(float)((double)cx_ - (double)ldf(g + p_));
                        if (rr_ < dx_) continue;
                        const double dy_ = (double)(float)((double)cy_ - (double)ldf(g + p_ + 4u));
                        if (!(dy_ <= rr_)) continue;
                        const double dz_ = (double)(float)((double)cz_ - (double)ldf(g + p_ + 8u));
                        if (!(dz_ <= rr_)) continue;
                        const double d2_ = (double)(float)((double)(float)(dx_ * dx_ + dy_ * dy_) + dz_ * dz_);
                        if ((double)(float)(rr_ * rr_) < d2_) continue;
                        wr32(g + dst_ + 4u * out_n_, p_);
                        if (++out_n_ >= 0x400u) break;
                    }
                }
            }
            ecx = out_n_;
            goto L_47cd32;
        }
        /* 47cc15 mov edx, dword ptr [0x19459dc] */
        edx = rd32(g + (uint32_t)(0x19459dcu));
        /* 47cc1b movzx eax, word ptr [edx + 0x2] */
        eax = rd16z((gp(g, edx) + 0x2));
        /* 47cc1f xor ecx, ecx */
        ecx = 0u;
        /* 47cc21 test ax, ax */
        const uint32_t t43 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 47cc24 jl 0x47cc2b */
        if (((int16_t)t43 < 0)) {
        fl_z = t43 == 0; fl_s = ((int16_t)t43 < 0);
        goto L_47cc2b;
        }
        fl_z = t43 == 0; fl_s = ((int16_t)t43 < 0);
        goto L_47cc26;
        L_47cc2b: COVX(0x47cc2b);
        /* 47cc2b movsx edx, word ptr [edx] */
        edx = (uint32_t)(int32_t)(int16_t)rd16z(gp(g, edx));
        goto L_47cc2e;
        L_47cc26: COVX(0x47cc26);
        /* 47cc26 movsx edx, ax */
        edx = (uint32_t)(int32_t)(int16_t)(eax & 0xFFFFu);
        /* 47cc29 jmp 0x47cc2e */
        goto L_47cc2e;
        L_47cc2e: COVX(0x47cc2e);
        /* 47cc2e test edx, edx */
        const uint32_t t44 = (edx & edx);
        /* 47cc30 je 0x47cd32 */
        if (t44 == 0) {
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_47cd32;
        }
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_47cc36;
        L_47cd32: COVX(0x47cd32);
        /* 47cd32 pop edi */
        const uint32_t t45 = rd32(gp(g, esp));
        esp += 4;
        edi = t45;
        /* 47cd33 pop esi */
        const uint32_t t46 = rd32(gp(g, esp));
        esp += 4;
        esi = t46;
        /* 47cd34 pop ebp */
        const uint32_t t47 = rd32(gp(g, esp));
        esp += 4;
        ebp = t47;
        /* 47cd35 mov word ptr [0x1945a00], cx */
        wr16(g + (uint32_t)(0x1945a00u), (ecx & 0xFFFFu));
        /* 47cd3c pop ebx */
        const uint32_t t48 = rd32(gp(g, esp));
        esp += 4;
        ebx = t48;
        /* 47cd3d add esp, 0x20 */
        const uint32_t t49 = (uint32_t)(esp + 0x20u);
        esp = t49;
        /* 47cd40 ret  */
        esp += 4;
        goto out;
        L_47cc36: COVX(0x47cc36);
        /* 47cc36 fld dword ptr [esp + 0x14] */
        const double t50 = (double)ldf((gp(g, esp) + 0x14));
        /* 47cc3a mov edi, dword ptr [0x1a5a2e4] */
        edi = rd32(g + (uint32_t)(0x1a5a2e4u));
        /* 47cc40 fld dword ptr [esp + 0x18] */
        const double t51 = (double)ldf((gp(g, esp) + 0x18));
        /* 47cc44 fld dword ptr [esp + 0x1c] */
        const double t52 = (double)ldf((gp(g, esp) + 0x1c));
        /* 47cc48 fld dword ptr [esp + 0x20] */
        const double t53 = (double)ldf((gp(g, esp) + 0x20));
        { const double n0_ = t53; const double n1_ = t52; const double n2_ = t51; const double n3_ = t50; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_47cc4c;
        L_47cc4c: COVX(0x47cc4c);
        /* 47cc4c mov eax, dword ptr [esi + 0x18] */
        eax = rd32((gp(g, esi) + 0x18));
        /* 47cc4f dec edx */
        const uint32_t t54 = (uint32_t)(edx - 1u);
        edx = t54;
        /* 47cc50 test eax, eax */
        const uint32_t t55 = (eax & eax);
        /* 47cc52 je 0x47cc5c */
        if (t55 == 0) {
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_47cc5c;
        }
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_47cc54;
        L_47cc5c: COVX(0x47cc5c);
        /* 47cc5c mov eax, dword ptr [esi + 0x1c] */
        eax = rd32((gp(g, esi) + 0x1c));
        /* 47cc5f test eax, eax */
        const uint32_t t56 = (eax & eax);
        /* 47cc61 jns 0x47cd1f */
        if (!((int32_t)t56 < 0)) {
        fl_z = t56 == 0; fl_s = ((int32_t)t56 < 0);
        goto L_47cd1f;
        }
        fl_z = t56 == 0; fl_s = ((int32_t)t56 < 0);
        goto L_47cc67;
        L_47cc54: COVX(0x47cc54);
        /* 47cc54 test ebx, eax */
        const uint32_t t57 = (ebx & eax);
        /* 47cc56 je 0x47cd1f */
        if (t57 == 0) {
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_47cd1f;
        }
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_47cc5c;
        L_47cd1f: COVX(0x47cd1f);
        /* 47cd1f add esi, 0x20 */
        const uint32_t t58 = (uint32_t)(esi + 0x20u);
        esi = t58;
        /* 47cd22 test edx, edx */
        const uint32_t t59 = (edx & edx);
        /* 47cd24 jne 0x47cc4c */
        if (t59 != 0) {
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_47cc4c;
        }
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_47cd2a;
        L_47cc67: COVX(0x47cc67);
        /* 47cc67 fld dword ptr [esi + 0xc] */
        const double t60 = (double)ldf((gp(g, esi) + 0xc));
        /* 47cc6a fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t60);
        /* 47cc6e test eax, 0x800000 */
        const uint32_t t61 = (eax & 0x800000u);
        /* 47cc73 jne 0x47cc7d */
        if (t61 != 0) {
        fl_z = t61 == 0; fl_s = ((int32_t)t61 < 0);
        goto L_47cc7d;
        }
        fl_z = t61 == 0; fl_s = ((int32_t)t61 < 0);
        goto L_47cc75;
        L_47cd2a: COVX(0x47cd2a);
        /* 47cd2a fstp st(1) */
        /* 47cd2c fstp st(0) */
        /* 47cd2e fstp st(0) */
        /* 47cd30 fstp st(0) */
        goto L_47cd32;
        L_47cc7d: COVX(0x47cc7d);
        /* 47cc7d fld dword ptr [0x2670560] */
        const double t62 = (double)ldf(g + (uint32_t)(0x2670560u));
        /* 47cc83 fadd dword ptr [esp + 0x10] */
        const double t63 = R(t62 + (double)ldf((gp(g, esp) + 0x10)));
        { const double n0_ = t63; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_47cc87;
        L_47cc75: COVX(0x47cc75);
        /* 47cc75 fld dword ptr [esp + 0x10] */
        const double t64 = (double)ldf((gp(g, esp) + 0x10));
        /* 47cc79 fadd st, st(4) */
        const double t65 = R(t64 + x[3]);
        /* 47cc7b jmp 0x47cc87 */
        { const double n0_ = t65; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_47cc87;
        L_47cc87: COVX(0x47cc87);
        /* 47cc87 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 47cc8b fld st(2) */
        /* 47cc8d fsub dword ptr [esi] */
        const double t66 = R(x[3] - (double)ldf(gp(g, esi)));
        /* 47cc8f fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t66);
        /* 47cc93 fld dword ptr [esp + 0x14] */
        const double t67 = (double)ldf((gp(g, esp) + 0x14));
        /* 47cc97 fld dword ptr [esp + 0x10] */
        const double t68 = (double)ldf((gp(g, esp) + 0x10));
        /* 47cc9b fcom st(1) */
        const unsigned t69 = cmpcc(t68, t67);
        /* 47cc9d fnstsw ax */
        ax_sw = X86C_FNSTSW(t69, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47cc9f test ah, 0x5 */
        /* 47cca2 jnp 0x47cd17 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t68; const double n1_ = t67; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_47cd17;
        }
        { const double n0_ = t68; const double n1_ = t67; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_47cca4;
        L_47cd17: COVX(0x47cd17);
        /* 47cd17 fstp st(0) */
        /* 47cd19 jmp 0x47cd1d */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_47cd1d;
        L_47cca4: COVX(0x47cca4);
        /* 47cca4 fld st(1) */
        /* 47cca6 fmulp st(2), st */
        const double t70 = R(x[1] * x[1]);
        /* 47cca8 fxch st(1) */
        /* 47ccaa fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t70);
        /* 47ccae fld st(2) */
        /* 47ccb0 fsub dword ptr [esi + 0x4] */
        const double t71 = R(x[3] - (double)ldf((gp(g, esi) + 0x4)));
        /* 47ccb3 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t71);
        /* 47ccb7 fld dword ptr [esp + 0x14] */
        const double t72 = (double)ldf((gp(g, esp) + 0x14));
        /* 47ccbb fcom st(1) */
        const unsigned t73 = cmpcc(t72, x[0]);
        /* 47ccbd fnstsw ax */
        ax_sw = X86C_FNSTSW(t73, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47ccbf test ah, 0x41 */
        /* 47ccc2 je 0x47cd1b */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t72; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_47cd1b;
        }
        { const double n0_ = t72; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_47ccc4;
        L_47cd1d: COVX(0x47cd1d);
        /* 47cd1d fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_47cd1f;
        L_47cd1b: COVX(0x47cd1b);
        /* 47cd1b fstp st(1) */
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_47cd1d;
        L_47ccc4: COVX(0x47ccc4);
        /* 47ccc4 fmul st(0), st */
        const double t74 = R(x[0] * x[0]);
        /* 47ccc6 fadd dword ptr [esp + 0x10] */
        const double t75 = R(t74 + (double)ldf((gp(g, esp) + 0x10)));
        /* 47ccca fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t75);
        /* 47ccce fld st(1) */
        /* 47ccd0 fsub dword ptr [esi + 0x8] */
        const double t76 = R(x[2] - (double)ldf((gp(g, esi) + 0x8)));
        /* 47ccd3 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t76);
        /* 47ccd7 fld dword ptr [esp + 0x14] */
        const double t77 = (double)ldf((gp(g, esp) + 0x14));
        /* 47ccdb fcom st(1) */
        const unsigned t78 = cmpcc(t77, x[1]);
        /* 47ccdd fnstsw ax */
        ax_sw = X86C_FNSTSW(t78, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47ccdf test ah, 0x41 */
        /* 47cce2 je 0x47cd1b */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t77; x[0] = n0_; }
        goto L_47cd1b;
        }
        { const double n0_ = t77; x[0] = n0_; }
        goto L_47cce4;
        L_47cce4: COVX(0x47cce4);
        /* 47cce4 fmul st(0), st */
        const double t79 = R(x[0] * x[0]);
        /* 47cce6 fadd dword ptr [esp + 0x10] */
        const double t80 = R(t79 + (double)ldf((gp(g, esp) + 0x10)));
        /* 47ccea fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t80);
        /* 47ccee fld dword ptr [esp + 0x20] */
        const double t81 = (double)ldf((gp(g, esp) + 0x20));
        /* 47ccf2 fld st(1) */
        /* 47ccf4 fmulp st(2), st */
        const double t82 = R(x[1] * x[1]);
        /* 47ccf6 fxch st(1) */
        /* 47ccf8 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t82);
        /* 47ccfc fld dword ptr [esp + 0x20] */
        const double t83 = (double)ldf((gp(g, esp) + 0x20));
        /* 47cd00 fcompp  */
        const unsigned t84 = cmpcc(t83, t81);
        /* 47cd02 fnstsw ax */
        ax_sw = X86C_FNSTSW(t84, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47cd04 test ah, 0x5 */
        /* 47cd07 jnp 0x47cd1f */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_47cd1f;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_47cd09;
        L_47cd09: COVX(0x47cd09);
        /* 47cd09 mov dword ptr [edi + 4*ecx], esi */
        wr32(g + (uint32_t)(edi + 4*ecx), esi);
        /* 47cd0c inc ecx */
        const uint32_t t85 = (uint32_t)(ecx + 1u);
        ecx = t85;
        /* 47cd0d cmp ecx, 0x400 */
        const uint32_t t86 = ecx;
        const uint32_t t87 = 0x400u;
        /* 47cd13 jge 0x47cd2a */
        if ((int32_t)t86 >= (int32_t)t87) {
        fl_z = (uint32_t)t86 == (uint32_t)t87; fl_s = ((int32_t)(uint32_t)(t86 - t87) < 0);
        goto L_47cd2a;
        }
        fl_z = (uint32_t)t86 == (uint32_t)t87; fl_s = ((int32_t)(uint32_t)(t86 - t87) < 0);
        goto L_47cd15;
        L_47cd15: COVX(0x47cd15);
        /* 47cd15 jmp 0x47cd1f */
        goto L_47cd1f;
    
out:
    X86C_EPILOGUE
}
void *sub_47cae0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x47CAE0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_47cae0(s, g, SELF, 1); else body_47cae0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_54fe20(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_54fe20: COVX(0x54fe20);
        /* 54fe20 sub esp, 0xc */
        const uint32_t t0 = (uint32_t)(esp - 0xcu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 54fe23 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 54fe24 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 54fe28 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 54fe29 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 54fe2a mov edi, dword ptr [ebx + 0x34] */
        edi = rd32((gp(g, ebx) + 0x34));
        /* 54fe2d cmp dword ptr [edi + 0x30], 0x2 */
        const uint32_t t5 = rd32((gp(g, edi) + 0x30));
        const uint32_t t6 = 0x2u;
        /* 54fe31 ja 0x54fe3a */
        if (t5 > t6) {
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_54fe3a;
        }
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_54fe33;
        L_54fe3a: COVX(0x54fe3a);
        /* 54fe3a cmp dword ptr [0x1dbe634], 0x0 */
        const uint32_t t7 = rd32(g + (uint32_t)(0x1dbe634u));
        const uint32_t t8 = 0x0u;
        /* 54fe41 je 0x54ff1d */
        if (t7 == t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_54ff1d;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_54fe47;
        L_54fe33: COVX(0x54fe33);
        /* 54fe33 mov eax, ebx */
        eax = ebx;
        /* 54fe35 call 0x53cac0 */
        CALL(sub_53cac0, 0x53cac0u, 0x54fe3au, 0, 0);
        goto L_54fe3a;
        L_54ff1d: COVX(0x54ff1d);
        /* 54ff1d pop edi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        edi = t9;
        /* 54ff1e pop esi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        esi = t10;
        /* 54ff1f pop ebx */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        ebx = t11;
        /* 54ff20 add esp, 0xc */
        const uint32_t t12 = (uint32_t)(esp + 0xcu);
        esp = t12;
        /* 54ff23 ret  */
        esp += 4;
        goto out;
        L_54fe47: COVX(0x54fe47);
        /* 54fe47 mov eax, ebx */
        eax = ebx;
        /* 54fe49 call 0x53dc40 */
        CALL(sub_53dc40, 0x53dc40u, 0x54fe4eu, 0, 0);
        /* 54fe4e mov eax, dword ptr [ebx + 0x34] */
        eax = rd32((gp(g, ebx) + 0x34));
        /* 54fe51 test byte ptr [eax + 0xa0], 0x4 */
        const uint32_t t13 = ((uint32_t)g[(uint32_t)(eax + 0xa0u)] & 0x4u);
        /* 54fe58 je 0x54fe65 */
        if (t13 == 0) {
        fl_z = t13 == 0; fl_s = ((int8_t)t13 < 0);
        goto L_54fe65;
        }
        fl_z = t13 == 0; fl_s = ((int8_t)t13 < 0);
        goto L_54fe5a;
        L_54fe65: COVX(0x54fe65);
        /* 54fe65 mov eax, ebx */
        eax = ebx;
        /* 54fe67 call 0x53cb70 */
        CALL(sub_53cb70, 0x53cb70u, 0x54fe6cu, 0, 0);
        /* 54fe6c mov eax, ebx */
        eax = ebx;
        /* 54fe6e call 0x53a3e0 */
        CALL(sub_53a3e0, 0x53a3e0u, 0x54fe73u, 0, 0);
        /* 54fe73 call 0x56ccf0 */
        CALL(sub_56ccf0, 0x56ccf0u, 0x54fe78u, 0, 0);
        /* 54fe78 test byte ptr [edi + 0xa0], 0x2 */
        const uint32_t t14 = ((uint32_t)g[(uint32_t)(edi + 0xa0u)] & 0x2u);
        /* 54fe7f je 0x54fe88 */
        if (t14 == 0) {
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_54fe88;
        }
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_54fe81;
        L_54fe5a: COVX(0x54fe5a);
        /* 54fe5a lea esi, [eax + 0xac] */
        esi = (uint32_t)(eax + 0xacu);
        /* 54fe60 call 0x7938d0 */
        CALL(sub_7938d0, 0x7938d0u, 0x54fe65u, 0, 0);
        goto L_54fe65;
        L_54fe88: COVX(0x54fe88);
        /* 54fe88 mov eax, ebx */
        eax = ebx;
        /* 54fe8a call 0x53df00 */
        CALL(sub_53df00, 0x53df00u, 0x54fe8fu, 0, 0);
        /* 54fe8f inc dword ptr [edi + 0x30] */
        const uint32_t t15 = (uint32_t)(rd32((gp(g, edi) + 0x30)) + 1u);
        wr32((gp(g, edi) + 0x30), t15);
        /* 54fe92 test byte ptr [edi + 0xa0], 0x8 */
        const uint32_t t16 = ((uint32_t)g[(uint32_t)(edi + 0xa0u)] & 0x8u);
        /* 54fe99 je 0x54fea4 */
        if (t16 == 0) {
        fl_z = t16 == 0; fl_s = ((int8_t)t16 < 0);
        goto L_54fea4;
        }
        fl_z = t16 == 0; fl_s = ((int8_t)t16 < 0);
        goto L_54fe9b;
        L_54fe81: COVX(0x54fe81);
        /* 54fe81 mov eax, ebx */
        eax = ebx;
        /* 54fe83 call 0x796780 */
        CALL(sub_796780, 0x796780u, 0x54fe88u, 0, 0);
        goto L_54fe88;
        L_54fea4: COVX(0x54fea4);
        /* 54fea4 mov eax, ebx */
        eax = ebx;
        /* 54fea6 call 0x47e6c0 */
        CALL(sub_47e6c0, 0x47e6c0u, 0x54feabu, 0, 0);
        goto L_54feab;
        L_54fe9b: COVX(0x54fe9b);
        /* 54fe9b mov esi, ebx */
        esi = ebx;
        /* 54fe9d call 0x47e750 */
        CALL(sub_47e750, 0x47e750u, 0x54fea2u, 0, 0);
        /* 54fea2 jmp 0x54feab */
        goto L_54feab;
        L_54feab: COVX(0x54feab);
        /* 54feab mov eax, dword ptr [edi + 0x5c] */
        eax = rd32((gp(g, edi) + 0x5c));
        /* 54feae cmp byte ptr [eax + 0xdd], 0x3 */
        const uint32_t t17 = (uint32_t)g[(uint32_t)(eax + 0xddu)];
        const uint32_t t18 = 0x3u;
        /* 54feb5 jne 0x54fec2 */
        if ((uint8_t)t17 != (uint8_t)t18) {
        fl_z = (uint8_t)t17 == (uint8_t)t18; fl_s = ((int8_t)(uint8_t)(t17 - t18) < 0);
        goto L_54fec2;
        }
        fl_z = (uint8_t)t17 == (uint8_t)t18; fl_s = ((int8_t)(uint8_t)(t17 - t18) < 0);
        goto L_54feb7;
        L_54fec2: COVX(0x54fec2);
        /* 54fec2 mov ebx, dword ptr [ebx + 0x34] */
        ebx = rd32((gp(g, ebx) + 0x34));
        /* 54fec5 test dword ptr [ebx + 0xa0], 0x80000 */
        const uint32_t t19 = (rd32((gp(g, ebx) + 0xa0)) & 0x80000u);
        /* 54fecf je 0x54ff1d */
        if (t19 == 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_54ff1d;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_54fed1;
        L_54feb7: COVX(0x54feb7);
        /* 54feb7 lea esi, [edi + 0xf8] */
        esi = (uint32_t)(edi + 0xf8u);
        /* 54febd call 0x7938d0 */
        CALL(sub_7938d0, 0x7938d0u, 0x54fec2u, 0, 0);
        goto L_54fec2;
        L_54fed1: COVX(0x54fed1);
        /* 54fed1 fld dword ptr [ebx + 0x5cc] */
        const double t20 = (double)ldf((gp(g, ebx) + 0x5cc));
        /* 54fed7 push ecx */
        const uint32_t t21 = ecx;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 54fed8 fadd dword ptr [ebx + 0x5c0] */
        const double t22 = R(t20 + (double)ldf((gp(g, ebx) + 0x5c0)));
        /* 54fede lea eax, [esp + 0x10] */
        eax = (uint32_t)(esp + 0x10u);
        /* 54fee2 fld qword ptr [0x904e98] */
        const double t23 = ldd(g + (uint32_t)(0x904e98u));
        /* 54fee8 fmul st(1), st */
        const double t24 = R(t22 * t23);
        /* 54feea fxch st(1) */
        /* 54feec fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t24);
        /* 54fef0 fld dword ptr [ebx + 0x5c4] */
        const double t25 = (double)ldf((gp(g, ebx) + 0x5c4));
        /* 54fef6 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t25);
        /* 54fefa fld dword ptr [ebx + 0x5d4] */
        const double t26 = (double)ldf((gp(g, ebx) + 0x5d4));
        /* 54ff00 fadd dword ptr [ebx + 0x5c8] */
        const double t27 = R(t26 + (double)ldf((gp(g, ebx) + 0x5c8)));
        /* 54ff06 fmulp st(1), st */
        const double t28 = R(t23 * t27);
        /* 54ff08 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t28);
        /* 54ff0c fld dword ptr [0x145d484] */
        const double t29 = (double)ldf(g + (uint32_t)(0x145d484u));
        /* 54ff12 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t29);
        /* 54ff15 call 0x540fd0 */
        CALL(sub_540fd0, 0x540fd0u, 0x54ff1au, 0, 0);
        /* 54ff1a add esp, 0x4 */
        const uint32_t t30 = (uint32_t)(esp + 0x4u);
        esp = t30;
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_54ff1d;
    
out:
    X86C_EPILOGUE
}
void *sub_54fe20(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x54FE20U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_54fe20(s, g, SELF, 1); else body_54fe20(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_53a3e0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_53a3e0: COVX(0x53a3e0);
        /* 53a3e0 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 53a3e1 push edi */
        const uint32_t t1 = edi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 53a3e2 mov edi, eax */
        edi = eax;
        /* 53a3e4 mov ecx, dword ptr [edi + 0x34] */
        ecx = rd32((gp(g, edi) + 0x34));
        /* 53a3e7 mov eax, dword ptr [ecx + 0x68c] */
        eax = rd32((gp(g, ecx) + 0x68c));
        /* 53a3ed lea esi, [ecx + 0x68c] */
        esi = (uint32_t)(ecx + 0x68cu);
        /* 53a3f3 test eax, eax */
        const uint32_t t2 = (eax & eax);
        /* 53a3f5 jle 0x53a3fc */
        if ((int32_t)t2 <= 0) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_53a3fc;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_53a3f7;
        L_53a3fc: COVX(0x53a3fc);
        /* 53a3fc cmp eax, -0x1 */
        const uint32_t t3 = eax;
        const uint32_t t4 = 0xffffffffu;
        /* 53a3ff je 0x53a416 */
        if (t3 == t4) {
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_53a416;
        }
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_53a401;
        L_53a3f7: COVX(0x53a3f7);
        /* 53a3f7 dec eax */
        const uint32_t t5 = (uint32_t)(eax - 1u);
        eax = t5;
        /* 53a3f8 mov dword ptr [esi], eax */
        wr32(gp(g, esi), eax);
        /* 53a3fa jmp 0x53a416 */
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_53a416;
        L_53a416: COVX(0x53a416);
        /* 53a416 mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 53a419 test eax, eax */
        const uint32_t t6 = (eax & eax);
        /* 53a41b jle 0x53a423 */
        if ((int32_t)t6 <= 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_53a423;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_53a41d;
        L_53a401: COVX(0x53a401);
        /* 53a401 test eax, eax */
        const uint32_t t7 = (eax & eax);
        /* 53a403 jne 0x53a416 */
        if (t7 != 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_53a416;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_53a405;
        L_53a423: COVX(0x53a423);
        /* 53a423 cmp eax, -0x1 */
        const uint32_t t8 = eax;
        const uint32_t t9 = 0xffffffffu;
        /* 53a426 je 0x53a444 */
        if (t8 == t9) {
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_53a444;
        }
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_53a428;
        L_53a41d: COVX(0x53a41d);
        /* 53a41d dec eax */
        const uint32_t t10 = (uint32_t)(eax - 1u);
        eax = t10;
        /* 53a41e mov dword ptr [esi + 0xc], eax */
        wr32((gp(g, esi) + 0xc), eax);
        /* 53a421 jmp 0x53a444 */
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_53a444;
        L_53a405: COVX(0x53a405);
        /* 53a405 movsx edx, word ptr [ecx + 0x694] */
        edx = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, ecx) + 0x694));
        /* 53a40c or eax, -0x1 */
        const uint32_t t11 = (uint32_t)(eax | 0xffffffffu);
        eax = t11;
        /* 53a40f mov ecx, edi */
        ecx = edi;
        /* 53a411 call 0x53a4b0 */
        CALL(sub_53a4b0, 0x53a4b0u, 0x53a416u, 0, 0);
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_53a416;
        L_53a444: COVX(0x53a444);
        /* 53a444 mov eax, edi */
        eax = edi;
        /* 53a446 call 0x53a1e0 */
        CALL(sub_53a1e0, 0x53a1e0u, 0x53a44bu, 0, 0);
        /* 53a44b mov edi, dword ptr [edi + 0x34] */
        edi = rd32((gp(g, edi) + 0x34));
        /* 53a44e mov edx, dword ptr [edi + 0x5c] */
        edx = rd32((gp(g, edi) + 0x5c));
        /* 53a451 mov al, byte ptr [edx + 0x80] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(edx + 0x80u)]) & 0xFFu) << 0);
        /* 53a457 cmp al, 0x14 */
        const uint32_t t12 = ((eax >> 0) & 0xFFu);
        const uint32_t t13 = 0x14u;
        /* 53a459 jb 0x53a45f */
        if ((uint8_t)t12 < (uint8_t)t13) {
        fl_z = (uint8_t)t12 == (uint8_t)t13; fl_s = ((int8_t)(uint8_t)(t12 - t13) < 0);
        goto L_53a45f;
        }
        fl_z = (uint8_t)t12 == (uint8_t)t13; fl_s = ((int8_t)(uint8_t)(t12 - t13) < 0);
        goto L_53a45b;
        L_53a428: COVX(0x53a428);
        /* 53a428 test eax, eax */
        const uint32_t t14 = (eax & eax);
        /* 53a42a jne 0x53a444 */
        if (t14 != 0) {
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_53a444;
        }
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_53a42c;
        L_53a45f: COVX(0x53a45f);
        /* 53a45f cmp word ptr [edi + 0x692], 0x9 */
        const uint32_t t15 = rd16z((gp(g, edi) + 0x692));
        const uint32_t t16 = 0x9u;
        /* 53a467 jne 0x53a4a4 */
        if ((uint16_t)t15 != (uint16_t)t16) {
        fl_z = (uint16_t)t15 == (uint16_t)t16; fl_s = ((int16_t)(uint16_t)(t15 - t16) < 0);
        goto L_53a4a4;
        }
        fl_z = (uint16_t)t15 == (uint16_t)t16; fl_s = ((int16_t)(uint16_t)(t15 - t16) < 0);
        goto L_53a469;
        L_53a45b: COVX(0x53a45b);
        /* 53a45b cmp al, 0x16 */
        const uint32_t t17 = ((eax >> 0) & 0xFFu);
        const uint32_t t18 = 0x16u;
        /* 53a45d jbe 0x53a4a4 */
        if ((uint8_t)t17 <= (uint8_t)t18) {
        fl_z = (uint8_t)t17 == (uint8_t)t18; fl_s = ((int8_t)(uint8_t)(t17 - t18) < 0);
        goto L_53a4a4;
        }
        fl_z = (uint8_t)t17 == (uint8_t)t18; fl_s = ((int8_t)(uint8_t)(t17 - t18) < 0);
        goto L_53a45f;
        L_53a42c: COVX(0x53a42c);
        /* 53a42c mov eax, dword ptr [edi + 0x34] */
        eax = rd32((gp(g, edi) + 0x34));
        /* 53a42f movsx ecx, word ptr [eax + 0x69e] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, eax) + 0x69e));
        /* 53a436 push ecx */
        const uint32_t t19 = ecx;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 53a437 or edx, -0x1 */
        const uint32_t t20 = (uint32_t)(edx | 0xffffffffu);
        edx = t20;
        /* 53a43a mov ecx, edi */
        ecx = edi;
        /* 53a43c call 0x53a5a0 */
        CALL(sub_53a5a0, 0x53a5a0u, 0x53a441u, 0, 0);
        /* 53a441 add esp, 0x4 */
        const uint32_t t21 = (uint32_t)(esp + 0x4u);
        esp = t21;
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_53a444;
        L_53a4a4: COVX(0x53a4a4);
        /* 53a4a4 pop edi */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        edi = t22;
        /* 53a4a5 pop esi */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        esi = t23;
        /* 53a4a6 ret  */
        esp += 4;
        goto out;
        L_53a469: COVX(0x53a469);
        /* 53a469 cmp dword ptr [esi + 0x4c], 0x3c00 */
        const uint32_t t24 = rd32((gp(g, esi) + 0x4c));
        const uint32_t t25 = 0x3c00u;
        /* 53a470 jle 0x53a4a4 */
        if ((int32_t)t24 <= (int32_t)t25) {
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_53a4a4;
        }
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_53a472;
        L_53a472: COVX(0x53a472);
        /* 53a472 mov eax, dword ptr [esi + 0x28] */
        eax = rd32((gp(g, esi) + 0x28));
        /* 53a475 test eax, eax */
        const uint32_t t26 = (eax & eax);
        /* 53a477 je 0x53a48c */
        if (t26 == 0) {
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_53a48c;
        }
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_53a479;
        L_53a48c: COVX(0x53a48c);
        /* 53a48c mov esi, dword ptr [esi + 0x2c] */
        esi = rd32((gp(g, esi) + 0x2c));
        /* 53a48f test esi, esi */
        const uint32_t t27 = (esi & esi);
        /* 53a491 je 0x53a4a4 */
        if (t27 == 0) {
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_53a4a4;
        }
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_53a493;
        L_53a479: COVX(0x53a479);
        /* 53a479 mov eax, dword ptr [eax + 0x4] */
        eax = rd32((gp(g, eax) + 0x4));
        /* 53a47c test eax, eax */
        const uint32_t t28 = (eax & eax);
        /* 53a47e je 0x53a48c */
        if (t28 == 0) {
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_53a48c;
        }
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_53a480;
        L_53a493: COVX(0x53a493);
        /* 53a493 mov ecx, dword ptr [esi + 0x4] */
        ecx = rd32((gp(g, esi) + 0x4));
        /* 53a496 test ecx, ecx */
        const uint32_t t29 = (ecx & ecx);
        /* 53a498 je 0x53a4a4 */
        if (t29 == 0) {
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_53a4a4;
        }
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_53a49a;
        L_53a480: COVX(0x53a480);
        /* 53a480 mov edi, 0x5 */
        edi = 0x5u;
        /* 53a485 mov ecx, eax */
        ecx = eax;
        /* 53a487 call 0x55ea00 */
        CALL(sub_55ea00, 0x55ea00u, 0x53a48cu, 0, 0);
        goto L_53a48c;
        L_53a49a: COVX(0x53a49a);
        /* 53a49a mov edi, 0x5 */
        edi = 0x5u;
        /* 53a49f call 0x55ea00 */
        CALL(sub_55ea00, 0x55ea00u, 0x53a4a4u, 0, 0);
        goto L_53a4a4;
    
out:
    X86C_EPILOGUE
}
void *sub_53a3e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x53A3E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_53a3e0(s, g, SELF, 1); else body_53a3e0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_53cac0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_53cac0: COVX(0x53cac0);
        /* 53cac0 sub esp, 0xc */
        const uint32_t t0 = (uint32_t)(esp - 0xcu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 53cac3 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 53cac4 mov esi, dword ptr [eax + 0x34] */
        esi = rd32((gp(g, eax) + 0x34));
        /* 53cac7 add esi, 0x6ec */
        const uint32_t t3 = (uint32_t)(esi + 0x6ecu);
        esi = t3;
        /* 53cacd call 0x53ca40 */
        CALL(sub_53ca40, 0x53ca40u, 0x53cad2u, 0, 0);
        /* 53cad2 fld dword ptr [esi + 0x2c] */
        const double t4 = (double)ldf((gp(g, esi) + 0x2c));
        /* 53cad5 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t4);
        /* 53cad9 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 53cadd fld dword ptr [esi + 0x30] */
        const double t5 = (double)ldf((gp(g, esi) + 0x30));
        /* 53cae0 fadd dword ptr [esi + 0x88] */
        const double t6 = R(t5 + (double)ldf((gp(g, esi) + 0x88)));
        /* 53cae6 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t6);
        /* 53caea mov ecx, dword ptr [esp + 0x8] */
        ecx = rd32((gp(g, esp) + 0x8));
        /* 53caee fld dword ptr [esi + 0x34] */
        const double t7 = (double)ldf((gp(g, esi) + 0x34));
        /* 53caf1 mov dword ptr [esi + 0x90], eax */
        wr32((gp(g, esi) + 0x90), eax);
        /* 53caf7 mov dword ptr [esi + 0x94], ecx */
        wr32((gp(g, esi) + 0x94), ecx);
        /* 53cafd fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t7);
        /* 53cb01 mov edx, dword ptr [esp + 0xc] */
        edx = rd32((gp(g, esp) + 0xc));
        /* 53cb05 mov dword ptr [esi + 0x98], edx */
        wr32((gp(g, esi) + 0x98), edx);
        /* 53cb0b fld dword ptr [0x8af004] */
        const double t8 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 53cb11 fst dword ptr [esi + 0x9c] */
        stf((gp(g, esi) + 0x9c), (float)t8);
        /* 53cb17 fst dword ptr [esi + 0xa0] */
        stf((gp(g, esi) + 0xa0), (float)t8);
        /* 53cb1d fst dword ptr [esi + 0xa4] */
        stf((gp(g, esi) + 0xa4), (float)t8);
        /* 53cb23 fld dword ptr [esi + 0x90] */
        const double t9 = (double)ldf((gp(g, esi) + 0x90));
        /* 53cb29 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t9);
        /* 53cb2d mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 53cb31 fld dword ptr [esi + 0x94] */
        const double t10 = (double)ldf((gp(g, esi) + 0x94));
        /* 53cb37 fadd dword ptr [esi + 0x44] */
        const double t11 = R(t10 + (double)ldf((gp(g, esi) + 0x44)));
        /* 53cb3a fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t11);
        /* 53cb3e mov ecx, dword ptr [esp + 0x8] */
        ecx = rd32((gp(g, esp) + 0x8));
        /* 53cb42 fld dword ptr [esi + 0x98] */
        const double t12 = (double)ldf((gp(g, esi) + 0x98));
        /* 53cb48 mov dword ptr [esi + 0x4c], eax */
        wr32((gp(g, esi) + 0x4c), eax);
        /* 53cb4b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t12);
        /* 53cb4f mov edx, dword ptr [esp + 0xc] */
        edx = rd32((gp(g, esp) + 0xc));
        /* 53cb53 mov dword ptr [esi + 0x50], ecx */
        wr32((gp(g, esi) + 0x50), ecx);
        /* 53cb56 mov dword ptr [esi + 0x54], edx */
        wr32((gp(g, esi) + 0x54), edx);
        /* 53cb59 fst dword ptr [esi + 0x58] */
        stf((gp(g, esi) + 0x58), (float)t8);
        /* 53cb5c fst dword ptr [esi + 0x5c] */
        stf((gp(g, esi) + 0x5c), (float)t8);
        /* 53cb5f fstp dword ptr [esi + 0x60] */
        stf((gp(g, esi) + 0x60), (float)t8);
        /* 53cb62 pop esi */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        esi = t13;
        /* 53cb63 add esp, 0xc */
        const uint32_t t14 = (uint32_t)(esp + 0xcu);
        esp = t14;
        /* 53cb66 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_53cac0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x53CAC0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_53cac0(s, g, SELF, 1); else body_53cac0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_53cb70(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_53cb70: COVX(0x53cb70);
        /* 53cb70 sub esp, 0x18 */
        const uint32_t t0 = (uint32_t)(esp - 0x18u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 53cb73 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 53cb74 mov esi, dword ptr [eax + 0x34] */
        esi = rd32((gp(g, eax) + 0x34));
        /* 53cb77 add esi, 0x6ec */
        const uint32_t t3 = (uint32_t)(esi + 0x6ecu);
        esi = t3;
        /* 53cb7d call 0x53ca40 */
        CALL(sub_53ca40, 0x53ca40u, 0x53cb82u, 0, 0);
        /* 53cb82 fld dword ptr [esi + 0x2c] */
        const double t4 = (double)ldf((gp(g, esi) + 0x2c));
        /* 53cb85 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t4);
        /* 53cb89 fld dword ptr [esi + 0x30] */
        const double t5 = (double)ldf((gp(g, esi) + 0x30));
        /* 53cb8c fadd dword ptr [esi + 0x88] */
        const double t6 = R(t5 + (double)ldf((gp(g, esi) + 0x88)));
        /* 53cb92 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t6);
        /* 53cb96 fld dword ptr [esi + 0x34] */
        const double t7 = (double)ldf((gp(g, esi) + 0x34));
        /* 53cb99 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t7);
        /* 53cb9d fld dword ptr [esp + 0x10] */
        const double t8 = (double)ldf((gp(g, esp) + 0x10));
        /* 53cba1 fsub dword ptr [esi + 0x90] */
        const double t9 = R(t8 - (double)ldf((gp(g, esi) + 0x90)));
        /* 53cba7 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t9);
        /* 53cbab fld dword ptr [esp + 0x14] */
        const double t10 = (double)ldf((gp(g, esp) + 0x14));
        /* 53cbaf fld st(0) */
        /* 53cbb1 fsub dword ptr [esi + 0x94] */
        const double t11 = R(t10 - (double)ldf((gp(g, esi) + 0x94)));
        /* 53cbb7 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t11);
        /* 53cbbb fld dword ptr [esp + 0x18] */
        const double t12 = (double)ldf((gp(g, esp) + 0x18));
        /* 53cbbf fsub dword ptr [esi + 0x98] */
        const double t13 = R(t12 - (double)ldf((gp(g, esi) + 0x98)));
        /* 53cbc5 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t13);
        /* 53cbc9 fld dword ptr [esp + 0x4] */
        const double t14 = (double)ldf((gp(g, esp) + 0x4));
        /* 53cbcd fld qword ptr [0x905230] */
        const double t15 = ldd(g + (uint32_t)(0x905230u));
        /* 53cbd3 fcom st(1) */
        const unsigned t16 = cmpcc(t15, t14);
        /* 53cbd5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t16, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 53cbd7 test ah, 0x5 */
        /* 53cbda jp 0x53cbf2 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t15; const double n1_ = t14; const double n2_ = t10; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_53cbf2;
        }
        { const double n0_ = t15; const double n1_ = t14; const double n2_ = t10; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_53cbdc;
        L_53cbf2: COVX(0x53cbf2);
        /* 53cbf2 fstp st(0) */
        /* 53cbf4 fld dword ptr [0xb087cc] */
        const double t17 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 53cbfa fcom st(1) */
        const unsigned t18 = cmpcc(t17, x[1]);
        /* 53cbfc fnstsw ax */
        ax_sw = X86C_FNSTSW(t18, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 53cbfe fstp st(1) */
        /* 53cc00 test ah, 0x41 */
        /* 53cc03 jne 0x53cc19 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t17; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_53cc19;
        }
        { const double n0_ = t17; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_53cc05;
        L_53cbdc: COVX(0x53cbdc);
        /* 53cbdc fstp st(1) */
        /* 53cbde fsubp st(1), st */
        const double t19 = R(x[2] - x[0]);
        /* 53cbe0 fstp dword ptr [esi + 0x94] */
        stf((gp(g, esi) + 0x94), (float)t19);
        /* 53cbe6 fld dword ptr [0xdf21b4] */
        const double t20 = (double)ldf(g + (uint32_t)(0xdf21b4u));
        /* 53cbec fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t20);
        /* 53cbf0 jmp 0x53cc1d */
        goto L_53cc1d;
        L_53cc19: COVX(0x53cc19);
        /* 53cc19 fstp st(1) */
        /* 53cc1b fstp st(0) */
        goto L_53cc1d;
        L_53cc05: COVX(0x53cc05);
        /* 53cc05 fxch st(1) */
        /* 53cc07 fadd qword ptr [0x904dc0] */
        const double t21 = R(x[1] + ldd(g + (uint32_t)(0x904dc0u)));
        /* 53cc0d fstp dword ptr [esi + 0x94] */
        stf((gp(g, esi) + 0x94), (float)t21);
        /* 53cc13 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[0]);
        /* 53cc17 jmp 0x53cc1d */
        goto L_53cc1d;
        L_53cc1d: COVX(0x53cc1d);
        /* 53cc1d fld dword ptr [esp + 0x8] */
        const double t22 = (double)ldf((gp(g, esp) + 0x8));
        /* 53cc21 fld qword ptr [0x905018] */
        const double t23 = ldd(g + (uint32_t)(0x905018u));
        /* 53cc27 fmul st(1), st */
        const double t24 = R(t22 * t23);
        /* 53cc29 fld dword ptr [esi + 0x9c] */
        const double t25 = (double)ldf((gp(g, esi) + 0x9c));
        /* 53cc2f faddp st(2), st */
        const double t26 = R(t24 + t25);
        /* 53cc31 fxch st(1) */
        /* 53cc33 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t26);
        /* 53cc37 fld dword ptr [esp + 0x8] */
        const double t27 = (double)ldf((gp(g, esp) + 0x8));
        /* 53cc3b fld qword ptr [0x904e28] */
        const double t28 = ldd(g + (uint32_t)(0x904e28u));
        /* 53cc41 fmul st(1), st */
        const double t29 = R(t27 * t28);
        /* 53cc43 fxch st(1) */
        /* 53cc45 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t29);
        /* 53cc49 fld dword ptr [esp + 0x8] */
        const double t30 = (double)ldf((gp(g, esp) + 0x8));
        /* 53cc4d fst dword ptr [esi + 0x9c] */
        stf((gp(g, esi) + 0x9c), (float)t30);
        /* 53cc53 fld dword ptr [esp + 0x4] */
        const double t31 = (double)ldf((gp(g, esp) + 0x4));
        /* 53cc57 fmul qword ptr [0x905030] */
        const double t32 = R(t31 * ldd(g + (uint32_t)(0x905030u)));
        /* 53cc5d fadd dword ptr [esi + 0xa0] */
        const double t33 = R(t32 + (double)ldf((gp(g, esi) + 0xa0)));
        /* 53cc63 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t33);
        /* 53cc67 fld dword ptr [esp + 0x8] */
        const double t34 = (double)ldf((gp(g, esp) + 0x8));
        /* 53cc6b fmul qword ptr [0x905810] */
        const double t35 = R(t34 * ldd(g + (uint32_t)(0x905810u)));
        /* 53cc71 fstp dword ptr [esi + 0xa0] */
        stf((gp(g, esi) + 0xa0), (float)t35);
        /* 53cc77 fld dword ptr [esp + 0xc] */
        const double t36 = (double)ldf((gp(g, esp) + 0xc));
        /* 53cc7b fmulp st(3), st */
        const double t37 = R(t23 * t36);
        /* 53cc7d fld dword ptr [esi + 0xa4] */
        const double t38 = (double)ldf((gp(g, esi) + 0xa4));
        /* 53cc83 faddp st(3), st */
        const double t39 = R(t37 + t38);
        /* 53cc85 fxch st(2) */
        /* 53cc87 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t39);
        /* 53cc8b fmul dword ptr [esp + 0xc] */
        const double t40 = R(t28 * (double)ldf((gp(g, esp) + 0xc)));
        /* 53cc8f fstp dword ptr [esi + 0xa4] */
        stf((gp(g, esi) + 0xa4), (float)t40);
        /* 53cc95 fadd dword ptr [esi + 0x90] */
        const double t41 = R(t30 + (double)ldf((gp(g, esi) + 0x90)));
        /* 53cc9b fstp dword ptr [esi + 0x90] */
        stf((gp(g, esi) + 0x90), (float)t41);
        /* 53cca1 fld dword ptr [esi + 0xa0] */
        const double t42 = (double)ldf((gp(g, esi) + 0xa0));
        /* 53cca7 fadd dword ptr [esi + 0x94] */
        const double t43 = R(t42 + (double)ldf((gp(g, esi) + 0x94)));
        /* 53ccad fstp dword ptr [esi + 0x94] */
        stf((gp(g, esi) + 0x94), (float)t43);
        /* 53ccb3 fld dword ptr [esi + 0xa4] */
        const double t44 = (double)ldf((gp(g, esi) + 0xa4));
        /* 53ccb9 fadd dword ptr [esi + 0x98] */
        const double t45 = R(t44 + (double)ldf((gp(g, esi) + 0x98)));
        /* 53ccbf fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t45);
        /* 53ccc3 fld dword ptr [esp + 0xc] */
        const double t46 = (double)ldf((gp(g, esp) + 0xc));
        /* 53ccc7 fst dword ptr [esi + 0x98] */
        stf((gp(g, esi) + 0x98), (float)t46);
        /* 53cccd fld dword ptr [esi + 0x90] */
        const double t47 = (double)ldf((gp(g, esi) + 0x90));
        /* 53ccd3 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t47);
        /* 53ccd7 fld dword ptr [esi + 0x44] */
        const double t48 = (double)ldf((gp(g, esi) + 0x44));
        /* 53ccda fadd dword ptr [esi + 0x94] */
        const double t49 = R(t48 + (double)ldf((gp(g, esi) + 0x94)));
        /* 53cce0 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t49);
        /* 53cce4 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t46);
        /* 53cce8 fld dword ptr [esp + 0x10] */
        const double t50 = (double)ldf((gp(g, esp) + 0x10));
        /* 53ccec fld st(0) */
        /* 53ccee fsub dword ptr [esi + 0x4c] */
        const double t51 = R(t50 - (double)ldf((gp(g, esi) + 0x4c)));
        /* 53ccf1 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t51);
        /* 53ccf5 fld dword ptr [esp + 0x14] */
        const double t52 = (double)ldf((gp(g, esp) + 0x14));
        /* 53ccf9 fld st(0) */
        /* 53ccfb fsub dword ptr [esi + 0x50] */
        const double t53 = R(t52 - (double)ldf((gp(g, esi) + 0x50)));
        /* 53ccfe fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t53);
        /* 53cd02 fld dword ptr [esp + 0x18] */
        const double t54 = (double)ldf((gp(g, esp) + 0x18));
        /* 53cd06 fld st(0) */
        /* 53cd08 fsub dword ptr [esi + 0x54] */
        const double t55 = R(t54 - (double)ldf((gp(g, esi) + 0x54)));
        /* 53cd0b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t55);
        /* 53cd0f fld dword ptr [0x109dff0] */
        const double t56 = (double)ldf(g + (uint32_t)(0x109dff0u));
        /* 53cd15 fld dword ptr [esp + 0x8] */
        const double t57 = (double)ldf((gp(g, esp) + 0x8));
        /* 53cd19 fcom st(1) */
        const unsigned t58 = cmpcc(t57, t56);
        /* 53cd1b fnstsw ax */
        ax_sw = X86C_FNSTSW(t58, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 53cd1d fld qword ptr [0x9050c0] */
        const double t59 = ldd(g + (uint32_t)(0x9050c0u));
        /* 53cd23 fld dword ptr [0xc41714] */
        const double t60 = (double)ldf(g + (uint32_t)(0xc41714u));
        /* 53cd29 test ah, 0x41 */
        /* 53cd2c jne 0x53cd3f */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t60; const double n1_ = t59; const double n2_ = t57; const double n3_ = t56; const double n4_ = t54; const double n5_ = t52; const double n6_ = t50; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_53cd3f;
        }
        { const double n0_ = t60; const double n1_ = t59; const double n2_ = t57; const double n3_ = t56; const double n4_ = t54; const double n5_ = t52; const double n6_ = t50; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_53cd2e;
        L_53cd3f: COVX(0x53cd3f);
        /* 53cd3f fcom st(2) */
        const unsigned t61 = cmpcc(x[0], x[2]);
        /* 53cd41 fnstsw ax */
        ax_sw = X86C_FNSTSW(t61, 7u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 53cd43 fstp st(2) */
        /* 53cd45 test ah, 0x41 */
        /* 53cd48 jne 0x53cd57 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_53cd57;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_53cd4a;
        L_53cd2e: COVX(0x53cd2e);
        /* 53cd2e fstp st(2) */
        /* 53cd30 fsub st(5), st */
        const double t62 = R(x[6] - x[1]);
        /* 53cd32 fxch st(5) */
        /* 53cd34 fstp dword ptr [esi + 0x4c] */
        stf((gp(g, esi) + 0x4c), (float)t62);
        /* 53cd37 fxch st(1) */
        /* 53cd39 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)x[3]);
        /* 53cd3d jmp 0x53cd5b */
        { const double n0_ = x[3]; const double n1_ = x[0]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_53cd5b;
        L_53cd57: COVX(0x53cd57);
        /* 53cd57 fstp st(5) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_53cd59;
        L_53cd4a: COVX(0x53cd4a);
        /* 53cd4a fadd st(5), st */
        const double t63 = R(x[5] + x[0]);
        /* 53cd4c fxch st(5) */
        /* 53cd4e fstp dword ptr [esi + 0x4c] */
        stf((gp(g, esi) + 0x4c), (float)t63);
        /* 53cd51 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)x[1]);
        /* 53cd55 jmp 0x53cd59 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_53cd59;
        L_53cd5b: COVX(0x53cd5b);
        /* 53cd5b fld dword ptr [esp + 0x4] */
        const double t64 = (double)ldf((gp(g, esp) + 0x4));
        /* 53cd5f fcom st(1) */
        const unsigned t65 = cmpcc(t64, x[0]);
        /* 53cd61 fnstsw ax */
        ax_sw = X86C_FNSTSW(t65, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 53cd63 test ah, 0x41 */
        /* 53cd66 jne 0x53cd79 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t64; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_53cd79;
        }
        { const double n0_ = t64; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_53cd68;
        L_53cd59: COVX(0x53cd59);
        /* 53cd59 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_53cd5b;
        L_53cd79: COVX(0x53cd79);
        /* 53cd79 fcomp st(2) */
        const unsigned t66 = cmpcc(x[0], x[2]);
        /* 53cd7b fnstsw ax */
        ax_sw = X86C_FNSTSW(t66, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 53cd7d test ah, 0x5 */
        /* 53cd80 jp 0x53cd8f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_53cd8f;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_53cd82;
        L_53cd68: COVX(0x53cd68);
        /* 53cd68 fstp st(0) */
        /* 53cd6a fxch st(3) */
        /* 53cd6c fsub st, st(4) */
        const double t67 = R(x[4] - x[5]);
        /* 53cd6e fstp dword ptr [esi + 0x50] */
        stf((gp(g, esi) + 0x50), (float)t67);
        /* 53cd71 fxch st(2) */
        /* 53cd73 fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[1]);
        /* 53cd77 jmp 0x53cd93 */
        { const double n0_ = x[1]; const double n1_ = x[3]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[3] = n3_; }
        goto L_53cd93;
        L_53cd8f: COVX(0x53cd8f);
        /* 53cd8f fstp st(3) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_53cd91;
        L_53cd82: COVX(0x53cd82);
        /* 53cd82 fxch st(3) */
        /* 53cd84 fadd st, st(4) */
        const double t68 = R(x[3] + x[4]);
        /* 53cd86 fstp dword ptr [esi + 0x50] */
        stf((gp(g, esi) + 0x50), (float)t68);
        /* 53cd89 fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[1]);
        /* 53cd8d jmp 0x53cd91 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_53cd91;
        L_53cd93: COVX(0x53cd93);
        /* 53cd93 fld dword ptr [esp + 0xc] */
        const double t69 = (double)ldf((gp(g, esp) + 0xc));
        /* 53cd97 fcom st(1) */
        const unsigned t70 = cmpcc(t69, x[0]);
        /* 53cd99 fnstsw ax */
        ax_sw = X86C_FNSTSW(t70, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 53cd9b test ah, 0x41 */
        /* 53cd9e jne 0x53cdb1 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t69; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_53cdb1;
        }
        { const double n0_ = t69; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_53cda0;
        L_53cd91: COVX(0x53cd91);
        /* 53cd91 fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_53cd93;
        L_53cdb1: COVX(0x53cdb1);
        /* 53cdb1 fstp st(1) */
        /* 53cdb3 fcomp st(2) */
        const unsigned t71 = cmpcc(x[0], x[3]);
        /* 53cdb5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t71, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 53cdb7 test ah, 0x5 */
        /* 53cdba jp 0x53cdc9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_53cdc9;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_53cdbc;
        L_53cda0: COVX(0x53cda0);
        /* 53cda0 fstp st(0) */
        /* 53cda2 fstp st(2) */
        /* 53cda4 fsubrp st(2), st */
        const double t72 = R(x[2] - x[4]);
        /* 53cda6 fxch st(1) */
        /* 53cda8 fstp dword ptr [esi + 0x54] */
        stf((gp(g, esi) + 0x54), (float)t72);
        /* 53cdab fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[1]);
        /* 53cdaf jmp 0x53cdcf */
        goto L_53cdcf;
        L_53cdc9: COVX(0x53cdc9);
        /* 53cdc9 fstp st(2) */
        /* 53cdcb fstp st(0) */
        /* 53cdcd fstp st(0) */
        goto L_53cdcf;
        L_53cdbc: COVX(0x53cdbc);
        /* 53cdbc faddp st(2), st */
        const double t73 = R(x[2] + x[0]);
        /* 53cdbe fxch st(1) */
        /* 53cdc0 fstp dword ptr [esi + 0x54] */
        stf((gp(g, esi) + 0x54), (float)t73);
        /* 53cdc3 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[1]);
        /* 53cdc7 jmp 0x53cdcf */
        goto L_53cdcf;
        L_53cdcf: COVX(0x53cdcf);
        /* 53cdcf fld dword ptr [esp + 0x8] */
        const double t74 = (double)ldf((gp(g, esp) + 0x8));
        /* 53cdd3 mov ecx, 0x1 */
        ecx = 0x1u;
        /* 53cdd8 fld qword ptr [0x904e98] */
        const double t75 = ldd(g + (uint32_t)(0x904e98u));
        /* 53cdde fmul st(1), st */
        const double t76 = R(t74 * t75);
        /* 53cde0 fld dword ptr [esi + 0x58] */
        const double t77 = (double)ldf((gp(g, esi) + 0x58));
        /* 53cde3 faddp st(2), st */
        const double t78 = R(t76 + t77);
        /* 53cde5 fxch st(1) */
        /* 53cde7 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t78);
        /* 53cdeb fld dword ptr [esp + 0x8] */
        const double t79 = (double)ldf((gp(g, esp) + 0x8));
        /* 53cdef fld qword ptr [0x905398] */
        const double t80 = ldd(g + (uint32_t)(0x905398u));
        /* 53cdf5 fmul st(1), st */
        const double t81 = R(t79 * t80);
        /* 53cdf7 fxch st(1) */
        /* 53cdf9 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t81);
        /* 53cdfd fld dword ptr [esp + 0x8] */
        const double t82 = (double)ldf((gp(g, esp) + 0x8));
        /* 53ce01 fst dword ptr [esi + 0x58] */
        stf((gp(g, esi) + 0x58), (float)t82);
        /* 53ce04 fld dword ptr [esp + 0x4] */
        const double t83 = (double)ldf((gp(g, esp) + 0x4));
        /* 53ce08 fmul qword ptr [0x905030] */
        const double t84 = R(t83 * ldd(g + (uint32_t)(0x905030u)));
        /* 53ce0e fadd dword ptr [esi + 0x5c] */
        const double t85 = R(t84 + (double)ldf((gp(g, esi) + 0x5c)));
        /* 53ce11 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t85);
        /* 53ce15 fld dword ptr [esp + 0x8] */
        const double t86 = (double)ldf((gp(g, esp) + 0x8));
        /* 53ce19 fmul qword ptr [0x905230] */
        const double t87 = R(t86 * ldd(g + (uint32_t)(0x905230u)));
        /* 53ce1f fstp dword ptr [esi + 0x5c] */
        stf((gp(g, esi) + 0x5c), (float)t87);
        /* 53ce22 fld dword ptr [esp + 0xc] */
        const double t88 = (double)ldf((gp(g, esp) + 0xc));
        /* 53ce26 fmulp st(3), st */
        const double t89 = R(t75 * t88);
        /* 53ce28 fld dword ptr [esi + 0x60] */
        const double t90 = (double)ldf((gp(g, esi) + 0x60));
        /* 53ce2b faddp st(3), st */
        const double t91 = R(t89 + t90);
        /* 53ce2d fxch st(2) */
        /* 53ce2f fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t91);
        /* 53ce33 fmul dword ptr [esp + 0xc] */
        const double t92 = R(t80 * (double)ldf((gp(g, esp) + 0xc)));
        /* 53ce37 fstp dword ptr [esi + 0x60] */
        stf((gp(g, esi) + 0x60), (float)t92);
        /* 53ce3a fadd dword ptr [esi + 0x4c] */
        const double t93 = R(t82 + (double)ldf((gp(g, esi) + 0x4c)));
        /* 53ce3d fstp dword ptr [esi + 0x4c] */
        stf((gp(g, esi) + 0x4c), (float)t93);
        /* 53ce40 fld dword ptr [esi + 0x5c] */
        const double t94 = (double)ldf((gp(g, esi) + 0x5c));
        /* 53ce43 fadd dword ptr [esi + 0x50] */
        const double t95 = R(t94 + (double)ldf((gp(g, esi) + 0x50)));
        /* 53ce46 fstp dword ptr [esi + 0x50] */
        stf((gp(g, esi) + 0x50), (float)t95);
        /* 53ce49 fld dword ptr [esi + 0x60] */
        const double t96 = (double)ldf((gp(g, esi) + 0x60));
        /* 53ce4c fadd dword ptr [esi + 0x54] */
        const double t97 = R(t96 + (double)ldf((gp(g, esi) + 0x54)));
        /* 53ce4f fstp dword ptr [esi + 0x54] */
        stf((gp(g, esi) + 0x54), (float)t97);
        /* 53ce52 add word ptr [esi + 0x1a], cx */
        const uint32_t t98 = (uint32_t)(rd16z((gp(g, esi) + 0x1a)) + (ecx & 0xFFFFu));
        wr16((gp(g, esi) + 0x1a), t98);
        /* 53ce56 movzx eax, word ptr [esi + 0x1a] */
        eax = rd16z((gp(g, esi) + 0x1a));
        /* 53ce5a add dword ptr [esi + 0xc], 0x780 */
        const uint32_t t99 = (uint32_t)(rd32((gp(g, esi) + 0xc)) + 0x780u);
        wr32((gp(g, esi) + 0xc), t99);
        /* 53ce61 cmp ax, 0x2 */
        const uint32_t t100 = (eax & 0xFFFFu);
        const uint32_t t101 = 0x2u;
        /* 53ce65 jbe 0x53ce81 */
        if ((uint16_t)t100 <= (uint16_t)t101) {
        fl_z = (uint16_t)t100 == (uint16_t)t101; fl_s = ((int16_t)(uint16_t)(t100 - t101) < 0);
        goto L_53ce81;
        }
        fl_z = (uint16_t)t100 == (uint16_t)t101; fl_s = ((int16_t)(uint16_t)(t100 - t101) < 0);
        goto L_53ce67;
        L_53ce81: COVX(0x53ce81);
        /* 53ce81 call 0x7a89d8 */
        CALL(sub_7a89d8, 0x7a89d8u, 0x53ce86u, 0, 0);
        /* 53ce86 mov dword ptr [esp + 0xc], eax */
        wr32((gp(g, esp) + 0xc), eax);
        /* 53ce8a fild dword ptr [esp + 0xc] */
        const double t102 = (double)(int32_t)rd32((gp(g, esp) + 0xc));
        /* 53ce8e fmul qword ptr [0x904e90] */
        const double t103 = R(t102 * ldd(g + (uint32_t)(0x904e90u)));
        /* 53ce94 fmul qword ptr [0x905538] */
        const double t104 = R(t103 * ldd(g + (uint32_t)(0x905538u)));
        /* 53ce9a fmul qword ptr [0x905528] */
        const double t105 = R(t104 * ldd(g + (uint32_t)(0x905528u)));
        /* 53cea0 call 0x8287c0 */
        { const double n0_ = t105; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x53cea5u, 1, 0);
        /* 53cea5 mov dword ptr [esi + 0x1c], eax */
        wr32((gp(g, esi) + 0x1c), eax);
        /* 53cea8 pop esi */
        const uint32_t t106 = rd32(gp(g, esp));
        esp += 4;
        esi = t106;
        /* 53cea9 add esp, 0x18 */
        const uint32_t t107 = (uint32_t)(esp + 0x18u);
        esp = t107;
        /* 53ceac ret  */
        esp += 4;
        goto out;
        L_53ce67: COVX(0x53ce67);
        /* 53ce67 add word ptr [esi + 0x18], cx */
        const uint32_t t108 = (uint32_t)(rd16z((gp(g, esi) + 0x18)) + (ecx & 0xFFFFu));
        wr16((gp(g, esi) + 0x18), t108);
        /* 53ce6b xor eax, eax */
        eax = 0u;
        /* 53ce6d mov word ptr [esi + 0x1a], ax */
        wr16((gp(g, esi) + 0x1a), (eax & 0xFFFFu));
        /* 53ce71 movzx eax, word ptr [esi + 0x18] */
        eax = rd16z((gp(g, esi) + 0x18));
        /* 53ce75 cmp ax, 0xf */
        const uint32_t t109 = (eax & 0xFFFFu);
        const uint32_t t110 = 0xfu;
        /* 53ce79 jbe 0x53ce81 */
        if ((uint16_t)t109 <= (uint16_t)t110) {
        fl_z = (uint16_t)t109 == (uint16_t)t110; fl_s = ((int16_t)(uint16_t)(t109 - t110) < 0);
        goto L_53ce81;
        }
        fl_z = (uint16_t)t109 == (uint16_t)t110; fl_s = ((int16_t)(uint16_t)(t109 - t110) < 0);
        goto L_53ce7b;
        L_53ce7b: COVX(0x53ce7b);
        /* 53ce7b xor ecx, ecx */
        ecx = 0u;
        /* 53ce7d mov word ptr [esi + 0x18], cx */
        wr16((gp(g, esi) + 0x18), (ecx & 0xFFFFu));
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_53ce81;
    
out:
    X86C_EPILOGUE
}
void *sub_53cb70(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x53CB70U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_53cb70(s, g, SELF, 1); else body_53cb70(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_53dc40(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_53dc40: COVX(0x53dc40);
        /* 53dc40 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 53dc41 push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 53dc42 mov esi, eax */
        esi = eax;
        /* 53dc44 push edi */
        const uint32_t t2 = edi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 53dc45 mov edi, dword ptr [esi + 0x34] */
        edi = rd32((gp(g, esi) + 0x34));
        /* 53dc48 mov eax, dword ptr [edi + 0xa0] */
        eax = rd32((gp(g, edi) + 0xa0));
        /* 53dc4e test al, 0x10 */
        const uint32_t t3 = (((eax >> 0) & 0xFFu) & 0x10u);
        /* 53dc50 je 0x53dd3e */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int8_t)t3 < 0);
        goto L_53dd3e;
        }
        fl_z = t3 == 0; fl_s = ((int8_t)t3 < 0);
        goto L_53dc56;
        L_53dd3e: COVX(0x53dd3e);
        /* 53dd3e pop edi */
        const uint32_t t4 = rd32(gp(g, esp));
        esp += 4;
        edi = t4;
        /* 53dd3f pop esi */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        esi = t5;
        /* 53dd40 pop ecx */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        ecx = t6;
        /* 53dd41 ret  */
        esp += 4;
        goto out;
        L_53dc56: COVX(0x53dc56);
        /* 53dc56 test eax, 0x2000 */
        const uint32_t t7 = (eax & 0x2000u);
        /* 53dc5b mov eax, esi */
        eax = esi;
        /* 53dc5d je 0x53dc9a */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_53dc9a;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_53dc5f;
        L_53dc9a: COVX(0x53dc9a);
        /* 53dc9a call 0x562c00 */
        CALL(sub_562c00, 0x562c00u, 0x53dc9fu, 0, 0);
        /* 53dc9f mov eax, esi */
        eax = esi;
        /* 53dca1 call 0x53db10 */
        CALL(sub_53db10, 0x53db10u, 0x53dca6u, 0, 0);
        /* 53dca6 mov edx, dword ptr [edi + 0x438] */
        edx = rd32((gp(g, edi) + 0x438));
        /* 53dcac cmp dword ptr [edi + 4*edx + 0x43c], 0x0 */
        const uint32_t t8 = rd32(g + (uint32_t)(edi + 4*edx + 0x43cu));
        const uint32_t t9 = 0x0u;
        /* 53dcb4 lea eax, [edi + 4*edx + 0x43c] */
        eax = (uint32_t)(edi + 4*edx + 0x43cu);
        /* 53dcbb je 0x53dcc7 */
        if (t8 == t9) {
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_53dcc7;
        }
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_53dcbd;
        L_53dc5f: COVX(0x53dc5f);
        /* 53dc5f call 0x53db10 */
        CALL(sub_53db10, 0x53db10u, 0x53dc64u, 0, 0);
        /* 53dc64 mov eax, dword ptr [edi + 0x438] */
        eax = rd32((gp(g, edi) + 0x438));
        /* 53dc6a cmp dword ptr [edi + 4*eax + 0x43c], 0x0 */
        const uint32_t t10 = rd32(g + (uint32_t)(edi + 4*eax + 0x43cu));
        const uint32_t t11 = 0x0u;
        /* 53dc72 lea eax, [edi + 4*eax + 0x43c] */
        eax = (uint32_t)(edi + 4*eax + 0x43cu);
        /* 53dc79 je 0x53dc8c */
        if (t10 == t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_53dc8c;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_53dc7b;
        L_53dcc7: COVX(0x53dcc7);
        /* 53dcc7 mov eax, 0x1 */
        eax = 0x1u;
        goto L_53dccc;
        L_53dcbd: COVX(0x53dcbd);
        /* 53dcbd mov eax, dword ptr [eax] */
        eax = rd32(gp(g, eax));
        /* 53dcbf push esi */
        const uint32_t t12 = esi;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 53dcc0 call eax */
        const uint32_t t13 = eax;
        CALLI(t13, 0x53dcc2u, 0, 0);
        /* 53dcc2 add esp, 0x4 */
        const uint32_t t14 = (uint32_t)(esp + 0x4u);
        esp = t14;
        /* 53dcc5 jmp 0x53dccc */
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_53dccc;
        L_53dc8c: COVX(0x53dc8c);
        /* 53dc8c mov eax, esi */
        eax = esi;
        /* 53dc8e call 0x53d9b0 */
        CALL(sub_53d9b0, 0x53d9b0u, 0x53dc93u, 0, 0);
        /* 53dc93 test eax, eax */
        const uint32_t t15 = (eax & eax);
        /* 53dc95 jmp 0x53dd2b */
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_53dd2b;
        L_53dc7b: COVX(0x53dc7b);
        /* 53dc7b mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 53dc7d push esi */
        const uint32_t t16 = esi;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 53dc7e call ecx */
        const uint32_t t17 = ecx;
        CALLI(t17, 0x53dc80u, 0, 0);
        /* 53dc80 add esp, 0x4 */
        const uint32_t t18 = (uint32_t)(esp + 0x4u);
        esp = t18;
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_53dc83;
        L_53dccc: COVX(0x53dccc);
        /* 53dccc mov ecx, dword ptr [edi + 0x438] */
        ecx = rd32((gp(g, edi) + 0x438));
        /* 53dcd2 cmp dword ptr [edi + 4*ecx + 0x47c], 0x0 */
        const uint32_t t19 = rd32(g + (uint32_t)(edi + 4*ecx + 0x47cu));
        const uint32_t t20 = 0x0u;
        /* 53dcda jle 0x53dcfc */
        if ((int32_t)t19 <= (int32_t)t20) {
        fl_z = (uint32_t)t19 == (uint32_t)t20; fl_s = ((int32_t)(uint32_t)(t19 - t20) < 0);
        goto L_53dcfc;
        }
        fl_z = (uint32_t)t19 == (uint32_t)t20; fl_s = ((int32_t)(uint32_t)(t19 - t20) < 0);
        goto L_53dcdc;
        L_53dd2b: COVX(0x53dd2b);
        /* 53dd2b jne 0x53dd3e */
        if (!fl_z) {
        goto L_53dd3e;
        }
        goto L_53dd2d;
        L_53dc83: COVX(0x53dc83);
        /* 53dc83 cmp eax, 0x1 */
        const uint32_t t21 = eax;
        const uint32_t t22 = 0x1u;
        /* 53dc86 jne 0x53dd28 */
        if (t21 != t22) {
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_53dd28;
        }
        fl_z = (uint32_t)t21 == (uint32_t)t22; fl_s = ((int32_t)(uint32_t)(t21 - t22) < 0);
        goto L_53dc8c;
        L_53dcfc: COVX(0x53dcfc);
        /* 53dcfc cmp eax, 0x2 */
        const uint32_t t23 = eax;
        const uint32_t t24 = 0x2u;
        /* 53dcff jne 0x53dc83 */
        if (t23 != t24) {
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_53dc83;
        }
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_53dd01;
        L_53dcdc: COVX(0x53dcdc);
        /* 53dcdc mov edx, ecx */
        edx = ecx;
        /* 53dcde dec dword ptr [edi + 4*edx + 0x47c] */
        const uint32_t t25 = (uint32_t)(rd32(g + (uint32_t)(edi + 4*edx + 0x47cu)) - 1u);
        wr32(g + (uint32_t)(edi + 4*edx + 0x47cu), t25);
        /* 53dce5 lea ecx, [edi + 4*edx + 0x47c] */
        ecx = (uint32_t)(edi + 4*edx + 0x47cu);
        /* 53dcec mov ecx, dword ptr [edi + 0x438] */
        ecx = rd32((gp(g, edi) + 0x438));
        /* 53dcf2 cmp dword ptr [edi + 4*ecx + 0x47c], 0x0 */
        const uint32_t t26 = rd32(g + (uint32_t)(edi + 4*ecx + 0x47cu));
        const uint32_t t27 = 0x0u;
        /* 53dcfa je 0x53dc8c */
        if (t26 == t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_53dc8c;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_53dcfc;
        L_53dd2d: COVX(0x53dd2d);
        /* 53dd2d push -0x1 */
        const uint32_t t28 = 0xffffffffu;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 53dd2f push 0x565be0 */
        const uint32_t t29 = 0x565be0u;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 53dd34 mov eax, esi */
        eax = esi;
        /* 53dd36 call 0x53d890 */
        CALL(sub_53d890, 0x53d890u, 0x53dd3bu, 0, 0);
        /* 53dd3b add esp, 0x8 */
        const uint32_t t30 = (uint32_t)(esp + 0x8u);
        esp = t30;
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_53dd3e;
        L_53dd28: COVX(0x53dd28);
        /* 53dd28 cmp eax, 0x3 */
        const uint32_t t31 = eax;
        const uint32_t t32 = 0x3u;
        fl_z = (uint32_t)t31 == (uint32_t)t32; fl_s = ((int32_t)(uint32_t)(t31 - t32) < 0);
        goto L_53dd2b;
        L_53dd01: COVX(0x53dd01);
        /* 53dd01 mov edx, dword ptr [esi + 0x34] */
        edx = rd32((gp(g, esi) + 0x34));
        /* 53dd04 cmp word ptr [edx + 0x1cc], 0x0 */
        const uint32_t t33 = rd16z((gp(g, edx) + 0x1cc));
        const uint32_t t34 = 0x0u;
        /* 53dd0c jne 0x53dd15 */
        if ((uint16_t)t33 != (uint16_t)t34) {
        fl_z = (uint16_t)t33 == (uint16_t)t34; fl_s = ((int16_t)(uint16_t)(t33 - t34) < 0);
        goto L_53dd15;
        }
        fl_z = (uint16_t)t33 == (uint16_t)t34; fl_s = ((int16_t)(uint16_t)(t33 - t34) < 0);
        goto L_53dd0e;
        L_53dd15: COVX(0x53dd15);
        /* 53dd15 mov eax, dword ptr [esi + 0x34] */
        eax = rd32((gp(g, esi) + 0x34));
        /* 53dd18 movzx eax, word ptr [eax + 0x1cc] */
        eax = rd16z((gp(g, eax) + 0x1cc));
        /* 53dd1f call 0x562c50 */
        CALL(sub_562c50, 0x562c50u, 0x53dd24u, 0, 0);
        /* 53dd24 pop edi */
        const uint32_t t35 = rd32(gp(g, esp));
        esp += 4;
        edi = t35;
        /* 53dd25 pop esi */
        const uint32_t t36 = rd32(gp(g, esp));
        esp += 4;
        esi = t36;
        /* 53dd26 pop ecx */
        const uint32_t t37 = rd32(gp(g, esp));
        esp += 4;
        ecx = t37;
        /* 53dd27 ret  */
        esp += 4;
        goto out;
        L_53dd0e: COVX(0x53dd0e);
        /* 53dd0e mov eax, esi */
        eax = esi;
        /* 53dd10 call 0x562a80 */
        CALL(sub_562a80, 0x562a80u, 0x53dd15u, 0, 0);
        goto L_53dd15;
    
out:
    X86C_EPILOGUE
}
void *sub_53dc40(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x53DC40U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_53dc40(s, g, SELF, 1); else body_53dc40(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_540fd0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_540fd0: COVX(0x540fd0);
        /* 540fd0 mov edx, dword ptr [0x1a5d144] */
        edx = rd32(g + (uint32_t)(0x1a5d144u));
        /* 540fd6 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 540fd7 mov esi, eax */
        esi = eax;
        /* 540fd9 test edx, edx */
        const uint32_t t1 = (edx & edx);
        /* 540fdb je 0x541019 */
        if (t1 == 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_541019;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_540fdd;
        L_541019: COVX(0x541019);
        /* 541019 pop esi */
        const uint32_t t2 = rd32(gp(g, esp));
        esp += 4;
        esi = t2;
        /* 54101a ret  */
        esp += 4;
        goto out;
        L_540fdd: COVX(0x540fdd);
        /* 540fdd mov eax, dword ptr [edx + 0x38] */
        eax = rd32((gp(g, edx) + 0x38));
        /* 540fe0 mov eax, dword ptr [eax + 0x14] */
        eax = rd32((gp(g, eax) + 0x14));
        /* 540fe3 cmp eax, 0x40 */
        const uint32_t t3 = eax;
        const uint32_t t4 = 0x40u;
        /* 540fe6 jge 0x541019 */
        if ((int32_t)t3 >= (int32_t)t4) {
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_541019;
        }
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_540fe8;
        L_540fe8: COVX(0x540fe8);
        /* 540fe8 fld dword ptr [esi] */
        const double t5 = (double)ldf(gp(g, esi));
        /* 540fea push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 540feb mov edi, dword ptr [edx + 0x38] */
        edi = rd32((gp(g, edx) + 0x38));
        /* 540fee lea ecx, [eax + 2*eax + 0x6] */
        ecx = (uint32_t)(eax + 2*eax + 0x6u);
        /* 540ff2 fstp dword ptr [edi + 4*ecx] */
        stf(g + (uint32_t)(edi + 4*ecx), (float)t5);
        /* 540ff5 mov edi, dword ptr [edx + 0x38] */
        edi = rd32((gp(g, edx) + 0x38));
        /* 540ff8 fld dword ptr [esi + 0x8] */
        const double t7 = (double)ldf((gp(g, esi) + 0x8));
        /* 540ffb lea ecx, [eax + 2*eax] */
        ecx = (uint32_t)(eax + 2*eax);
        /* 540ffe add ecx, ecx */
        const uint32_t t8 = (uint32_t)(ecx + ecx);
        ecx = t8;
        /* 541000 add ecx, ecx */
        const uint32_t t9 = (uint32_t)(ecx + ecx);
        ecx = t9;
        /* 541002 fstp dword ptr [edi + ecx + 0x1c] */
        stf(g + (uint32_t)(edi + ecx + 0x1cu), (float)t7);
        /* 541006 mov esi, dword ptr [edx + 0x38] */
        esi = rd32((gp(g, edx) + 0x38));
        /* 541009 fld dword ptr [esp + 0xc] */
        const double t10 = (double)ldf((gp(g, esp) + 0xc));
        /* 54100d inc eax */
        const uint32_t t11 = (uint32_t)(eax + 1u);
        eax = t11;
        /* 54100e fstp dword ptr [esi + ecx + 0x20] */
        stf(g + (uint32_t)(esi + ecx + 0x20u), (float)t10);
        /* 541012 mov edx, dword ptr [edx + 0x38] */
        edx = rd32((gp(g, edx) + 0x38));
        /* 541015 mov dword ptr [edx + 0x14], eax */
        wr32((gp(g, edx) + 0x14), eax);
        /* 541018 pop edi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        edi = t12;
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_541019;
    
out:
    X86C_EPILOGUE
}
void *sub_540fd0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x540FD0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_540fd0(s, g, SELF, 1); else body_540fd0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_56ccf0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_56ccf0: COVX(0x56ccf0);
        /* 56ccf0 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 56ccf1 push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 56ccf2 mov esi, dword ptr [ebx + 0x34] */
        esi = rd32((gp(g, ebx) + 0x34));
        /* 56ccf5 add esi, 0x510 */
        const uint32_t t2 = (uint32_t)(esi + 0x510u);
        esi = t2;
        /* 56ccfb test byte ptr [esi + 0x164], 0x2 */
        const uint32_t t3 = ((uint32_t)g[(uint32_t)(esi + 0x164u)] & 0x2u);
        /* 56cd02 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 56cd03 je 0x56cd15 */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int8_t)t3 < 0);
        goto L_56cd15;
        }
        fl_z = t3 == 0; fl_s = ((int8_t)t3 < 0);
        goto L_56cd05;
        L_56cd15: COVX(0x56cd15);
        /* 56cd15 push 0x96 */
        const uint32_t t5 = 0x96u;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 56cd1a or eax, -0x1 */
        const uint32_t t6 = (uint32_t)(eax | 0xffffffffu);
        eax = t6;
        /* 56cd1d xor edi, edi */
        edi = 0u;
        /* 56cd1f push 0x1 */
        const uint32_t t7 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 56cd21 push ebx */
        const uint32_t t8 = ebx;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 56cd22 mov dword ptr [0x19468a0], edi */
        wr32(g + (uint32_t)(0x19468a0u), edi);
        /* 56cd28 mov dword ptr [0x19468a4], edi */
        wr32(g + (uint32_t)(0x19468a4u), edi);
        /* 56cd2e mov dword ptr [0x19468a8], eax */
        wr32(g + (uint32_t)(0x19468a8u), eax);
        /* 56cd33 mov dword ptr [0x19468ac], eax */
        wr32(g + (uint32_t)(0x19468acu), eax);
        /* 56cd38 call 0x486880 */
        CALL(sub_486880, 0x486880u, 0x56cd3du, 0, 0);
        /* 56cd3d add esp, 0xc */
        const uint32_t t9 = (uint32_t)(esp + 0xcu);
        esp = t9;
        /* 56cd40 cmp eax, edi */
        const uint32_t t10 = eax;
        const uint32_t t11 = edi;
        /* 56cd42 je 0x56cd53 */
        if (t10 == t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_56cd53;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_56cd44;
        L_56cd05: COVX(0x56cd05);
        /* 56cd05 push ebx */
        const uint32_t t12 = ebx;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 56cd06 call 0x5a49c0 */
        CALL(sub_5a49c0, 0x5a49c0u, 0x56cd0bu, 0, 0);
        /* 56cd0b add esp, 0x4 */
        const uint32_t t13 = (uint32_t)(esp + 0x4u);
        esp = t13;
        /* 56cd0e mov eax, ebx */
        eax = ebx;
        /* 56cd10 call 0x56c350 */
        CALL(sub_56c350, 0x56c350u, 0x56cd15u, 0, 0);
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_56cd15;
        L_56cd53: COVX(0x56cd53);
        /* 56cd53 mov eax, 0xfff7 */
        eax = 0xfff7u;
        /* 56cd58 and word ptr [esi + 0x164], ax */
        const uint32_t t14 = (uint32_t)(rd16z((gp(g, esi) + 0x164)) & (eax & 0xFFFFu));
        wr16((gp(g, esi) + 0x164), t14);
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_56cd5f;
        L_56cd44: COVX(0x56cd44);
        /* 56cd44 cmp dword ptr [eax + 0x4], edi */
        const uint32_t t15 = rd32((gp(g, eax) + 0x4));
        const uint32_t t16 = edi;
        /* 56cd47 je 0x56cd53 */
        if (t15 == t16) {
        fl_z = (uint32_t)t15 == (uint32_t)t16; fl_s = ((int32_t)(uint32_t)(t15 - t16) < 0);
        goto L_56cd53;
        }
        fl_z = (uint32_t)t15 == (uint32_t)t16; fl_s = ((int32_t)(uint32_t)(t15 - t16) < 0);
        goto L_56cd49;
        L_56cd5f: COVX(0x56cd5f);
        /* 56cd5f fld1  */
        /* 56cd61 fld dword ptr [0x8af004] */
        const double t17 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 56cd67 fld qword ptr [0x905030] */
        const double t18 = ldd(g + (uint32_t)(0x905030u));
        /* 56cd6d cmp dword ptr [esi + 0x140], edi */
        const uint32_t t19 = rd32((gp(g, esi) + 0x140));
        const uint32_t t20 = edi;
        /* 56cd73 je 0x56cdd8 */
        if (t19 == t20) {
        { const double n0_ = t18; const double n1_ = t17; const double n2_ = 1.0; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = (uint32_t)t19 == (uint32_t)t20; fl_s = ((int32_t)(uint32_t)(t19 - t20) < 0);
        goto L_56cdd8;
        }
        { const double n0_ = t18; const double n1_ = t17; const double n2_ = 1.0; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = (uint32_t)t19 == (uint32_t)t20; fl_s = ((int32_t)(uint32_t)(t19 - t20) < 0);
        goto L_56cd75;
        L_56cd49: COVX(0x56cd49);
        /* 56cd49 or word ptr [esi + 0x164], 0x8 */
        const uint32_t t21 = (uint32_t)(rd16z((gp(g, esi) + 0x164)) | 0x8u);
        wr16((gp(g, esi) + 0x164), t21);
        /* 56cd51 jmp 0x56cd5f */
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_56cd5f;
        L_56cdd8: COVX(0x56cdd8);
        /* 56cdd8 cmp dword ptr [esi + 0x150], edi */
        const uint32_t t22 = rd32((gp(g, esi) + 0x150));
        const uint32_t t23 = edi;
        /* 56cdde je 0x56ce5d */
        if (t22 == t23) {
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        goto L_56ce5d;
        }
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        goto L_56cde0;
        L_56cd75: COVX(0x56cd75);
        /* 56cd75 fld st(1) */
        /* 56cd77 fcomp dword ptr [esi + 0x14c] */
        const unsigned t24 = cmpcc(x[1], (double)ldf((gp(g, esi) + 0x14c)));
        /* 56cd7d fnstsw ax */
        ax_sw = X86C_FNSTSW(t24, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56cd7f fld dword ptr [esi + 0x148] */
        const double t25 = (double)ldf((gp(g, esi) + 0x148));
        /* 56cd85 test ah, 0x44 */
        /* 56cd88 jnp 0x56cdaf */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t25; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_56cdaf;
        }
        { const double n0_ = t25; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_56cd8a;
        L_56ce5d: COVX(0x56ce5d);
        /* 56ce5d fstp st(0) */
        /* 56ce5f fstp st(0) */
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_56ce61;
        L_56cde0: COVX(0x56cde0);
        /* 56cde0 fld st(1) */
        /* 56cde2 fcomp dword ptr [esi + 0x15c] */
        const unsigned t26 = cmpcc(x[1], (double)ldf((gp(g, esi) + 0x15c)));
        /* 56cde8 fnstsw ax */
        ax_sw = X86C_FNSTSW(t26, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56cdea test ah, 0x44 */
        /* 56cded jnp 0x56ce21 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_56ce21;
        }
        goto L_56cdef;
        L_56cdaf: COVX(0x56cdaf);
        /* 56cdaf fsub st, st(1) */
        const double t27 = R(x[0] - x[1]);
        /* 56cdb1 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t27);
        /* 56cdb5 fld dword ptr [esp + 0x8] */
        const double t28 = (double)ldf((gp(g, esp) + 0x8));
        /* 56cdb9 fst dword ptr [esi + 0x148] */
        stf((gp(g, esi) + 0x148), (float)t28);
        /* 56cdbf fcomp st(2) */
        const unsigned t29 = cmpcc(t28, x[2]);
        /* 56cdc1 fnstsw ax */
        ax_sw = X86C_FNSTSW(t29, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56cdc3 test ah, 0x5 */
        /* 56cdc6 jp 0x56cdd8 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_56cdd8;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_56cdc8;
        L_56cd8a: COVX(0x56cd8a);
        /* 56cd8a fadd st, st(1) */
        const double t30 = R(x[0] + x[1]);
        /* 56cd8c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t30);
        /* 56cd90 fld dword ptr [esp + 0x8] */
        const double t31 = (double)ldf((gp(g, esp) + 0x8));
        /* 56cd94 fst dword ptr [esi + 0x148] */
        stf((gp(g, esi) + 0x148), (float)t31);
        /* 56cd9a fcomp st(3) */
        const unsigned t32 = cmpcc(t31, x[3]);
        /* 56cd9c fnstsw ax */
        ax_sw = X86C_FNSTSW(t32, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56cd9e test ah, 0x41 */
        /* 56cda1 jne 0x56cdd8 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_56cdd8;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_56cda3;
        L_56ce61: COVX(0x56ce61);
        /* 56ce61 push ebx */
        const uint32_t t33 = ebx;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 56ce62 fstp st(0) */
        /* 56ce64 call 0x56fc20 */
        CALL(sub_56fc20, 0x56fc20u, 0x56ce69u, 0, 0);
        /* 56ce69 add esp, 0x4 */
        const uint32_t t34 = (uint32_t)(esp + 0x4u);
        esp = t34;
        /* 56ce6c pop edi */
        const uint32_t t35 = rd32(gp(g, esp));
        esp += 4;
        edi = t35;
        /* 56ce6d pop esi */
        const uint32_t t36 = rd32(gp(g, esp));
        esp += 4;
        esi = t36;
        /* 56ce6e pop ecx */
        const uint32_t t37 = rd32(gp(g, esp));
        esp += 4;
        ecx = t37;
        /* 56ce6f ret  */
        esp += 4;
        goto out;
        L_56ce21: COVX(0x56ce21);
        /* 56ce21 fstp st(2) */
        /* 56ce23 fld dword ptr [esi + 0x158] */
        const double t38 = (double)ldf((gp(g, esi) + 0x158));
        /* 56ce29 fsubrp st(2), st */
        const double t39 = R(t38 - x[0]);
        /* 56ce2b fxch st(1) */
        /* 56ce2d fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t39);
        /* 56ce31 fld dword ptr [esp + 0x8] */
        const double t40 = (double)ldf((gp(g, esp) + 0x8));
        /* 56ce35 fst dword ptr [esi + 0x158] */
        stf((gp(g, esi) + 0x158), (float)t40);
        /* 56ce3b fcomp st(1) */
        const unsigned t41 = cmpcc(t40, x[1]);
        /* 56ce3d fnstsw ax */
        ax_sw = X86C_FNSTSW(t41, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56ce3f test ah, 0x5 */
        /* 56ce42 jp 0x56ce61 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_56ce61;
        }
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_56ce44;
        L_56cdef: COVX(0x56cdef);
        /* 56cdef fstp st(1) */
        /* 56cdf1 fadd dword ptr [esi + 0x158] */
        const double t42 = R(x[0] + (double)ldf((gp(g, esi) + 0x158)));
        /* 56cdf7 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t42);
        /* 56cdfb fld dword ptr [esp + 0x8] */
        const double t43 = (double)ldf((gp(g, esp) + 0x8));
        /* 56cdff fst dword ptr [esi + 0x158] */
        stf((gp(g, esi) + 0x158), (float)t43);
        /* 56ce05 fcomp st(1) */
        const unsigned t44 = cmpcc(t43, x[2]);
        /* 56ce07 fnstsw ax */
        ax_sw = X86C_FNSTSW(t44, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 56ce09 test ah, 0x41 */
        /* 56ce0c jne 0x56ce61 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_56ce61;
        }
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_56ce0e;
        L_56cdc8: COVX(0x56cdc8);
        /* 56cdc8 fxch st(1) */
        /* 56cdca mov dword ptr [esi + 0x140], edi */
        wr32((gp(g, esi) + 0x140), edi);
        /* 56cdd0 fst dword ptr [esi + 0x148] */
        stf((gp(g, esi) + 0x148), (float)x[1]);
        /* 56cdd6 fxch st(1) */
        goto L_56cdd8;
        L_56cda3: COVX(0x56cda3);
        /* 56cda3 fxch st(2) */
        /* 56cda5 fst dword ptr [esi + 0x148] */
        stf((gp(g, esi) + 0x148), (float)x[2]);
        /* 56cdab fxch st(2) */
        /* 56cdad jmp 0x56cdd8 */
        goto L_56cdd8;
        L_56ce44: COVX(0x56ce44);
        /* 56ce44 push ebx */
        const uint32_t t45 = ebx;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 56ce45 fstp dword ptr [esi + 0x158] */
        stf((gp(g, esi) + 0x158), (float)x[0]);
        /* 56ce4b mov dword ptr [esi + 0x150], edi */
        wr32((gp(g, esi) + 0x150), edi);
        /* 56ce51 call 0x56fc20 */
        CALL(sub_56fc20, 0x56fc20u, 0x56ce56u, 0, 0);
        /* 56ce56 add esp, 0x4 */
        const uint32_t t46 = (uint32_t)(esp + 0x4u);
        esp = t46;
        /* 56ce59 pop edi */
        const uint32_t t47 = rd32(gp(g, esp));
        esp += 4;
        edi = t47;
        /* 56ce5a pop esi */
        const uint32_t t48 = rd32(gp(g, esp));
        esp += 4;
        esi = t48;
        /* 56ce5b pop ecx */
        const uint32_t t49 = rd32(gp(g, esp));
        esp += 4;
        ecx = t49;
        /* 56ce5c ret  */
        esp += 4;
        goto out;
        L_56ce0e: COVX(0x56ce0e);
        /* 56ce0e push ebx */
        const uint32_t t50 = ebx;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 56ce0f fstp dword ptr [esi + 0x158] */
        stf((gp(g, esi) + 0x158), (float)x[0]);
        /* 56ce15 call 0x56fc20 */
        CALL(sub_56fc20, 0x56fc20u, 0x56ce1au, 0, 0);
        /* 56ce1a add esp, 0x4 */
        const uint32_t t51 = (uint32_t)(esp + 0x4u);
        esp = t51;
        /* 56ce1d pop edi */
        const uint32_t t52 = rd32(gp(g, esp));
        esp += 4;
        edi = t52;
        /* 56ce1e pop esi */
        const uint32_t t53 = rd32(gp(g, esp));
        esp += 4;
        esi = t53;
        /* 56ce1f pop ecx */
        const uint32_t t54 = rd32(gp(g, esp));
        esp += 4;
        ecx = t54;
        /* 56ce20 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_56ccf0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x56CCF0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_56ccf0(s, g, SELF, 1); else body_56ccf0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_549860(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_549860: COVX(0x549860);
        /* 549860 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 549861 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 549862 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 549863 mov esi, dword ptr [esp + 0x10] */
        esi = rd32((gp(g, esp) + 0x10));
        /* 549867 mov ebx, dword ptr [esi + 0x34] */
        ebx = rd32((gp(g, esi) + 0x34));
        /* 54986a movsx eax, byte ptr [ebx] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(ebx)];
        /* 54986d push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 54986e cmp eax, 0x4 */
        const uint32_t t4 = eax;
        const uint32_t t5 = 0x4u;
        /* 549871 ja 0x5498a1 */
        if (t4 > t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_5498a1;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_549873;
        L_5498a1: COVX(0x5498a1);
        /* 5498a1 call 0x47e750 */
        CALL(sub_47e750, 0x47e750u, 0x5498a6u, 0, 0);
        /* 5498a6 fld dword ptr [0x16776a4] */
        const double t6 = (double)ldf(g + (uint32_t)(0x16776a4u));
        /* 5498ac push ecx */
        const uint32_t t7 = ecx;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 5498ad lea eax, [ebx + 0x14] */
        eax = (uint32_t)(ebx + 0x14u);
        /* 5498b0 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t6);
        /* 5498b3 call 0x540fd0 */
        CALL(sub_540fd0, 0x540fd0u, 0x5498b8u, 0, 0);
        /* 5498b8 add esp, 0x4 */
        const uint32_t t8 = (uint32_t)(esp + 0x4u);
        esp = t8;
        /* 5498bb pop edi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        edi = t9;
        /* 5498bc pop esi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        esi = t10;
        /* 5498bd pop ebx */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        ebx = t11;
        /* 5498be pop ecx */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        ecx = t12;
        /* 5498bf ret  */
        esp += 4;
        goto out;
        L_549873: COVX(0x549873);
        /* 549873 jmp dword ptr [4*eax + 0x5498c0] */
        switch (eax) {
        case 0u:
        goto L_549883;
        case 1u:
        goto L_54987a;
        case 2u:
        goto L_54988a;
        case 3u:
        goto L_549893;
        case 4u:
        goto L_54989c;
        default: __builtin_unreachable();
        }
        L_549883: COVX(0x549883);
        /* 549883 call 0x549680 */
        CALL(sub_549680, 0x549680u, 0x549888u, 0, 0);
        /* 549888 jmp 0x5498a1 */
        goto L_5498a1;
        L_54987a: COVX(0x54987a);
        /* 54987a mov edx, esi */
        edx = esi;
        /* 54987c call 0x5494e0 */
        CALL(sub_5494e0, 0x5494e0u, 0x549881u, 0, 0);
        /* 549881 jmp 0x5498a1 */
        goto L_5498a1;
        L_54988a: COVX(0x54988a);
        /* 54988a mov edi, esi */
        edi = esi;
        /* 54988c call 0x549560 */
        CALL(sub_549560, 0x549560u, 0x549891u, 0, 0);
        /* 549891 jmp 0x5498a1 */
        goto L_5498a1;
        L_549893: COVX(0x549893);
        /* 549893 mov edi, esi */
        edi = esi;
        /* 549895 call 0x549730 */
        CALL(sub_549730, 0x549730u, 0x54989au, 0, 0);
        /* 54989a jmp 0x5498a1 */
        goto L_5498a1;
        L_54989c: COVX(0x54989c);
        /* 54989c call 0x5497d0 */
        CALL(sub_5497d0, 0x5497d0u, 0x5498a1u, 0, 0);
        goto L_5498a1;
    
out:
    X86C_EPILOGUE
}
void *sub_549860(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x549860U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_549860(s, g, SELF, 1); else body_549860(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_5494e0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_5494e0: COVX(0x5494e0);
        /* 5494e0 mov eax, dword ptr [edx + 0x34] */
        eax = rd32((gp(g, edx) + 0x34));
        /* 5494e3 cmp byte ptr [eax + 0x1], 0x0 */
        const uint32_t t0 = (uint32_t)g[(uint32_t)(eax + 0x1u)];
        const uint32_t t1 = 0x0u;
        /* 5494e7 jne 0x549528 */
        if ((uint8_t)t0 != (uint8_t)t1) {
        fl_z = (uint8_t)t0 == (uint8_t)t1; fl_s = ((int8_t)(uint8_t)(t0 - t1) < 0);
        goto L_549528;
        }
        fl_z = (uint8_t)t0 == (uint8_t)t1; fl_s = ((int8_t)(uint8_t)(t0 - t1) < 0);
        goto L_5494e9;
        L_549528: COVX(0x549528);
        /* 549528 mov ecx, 0x8000 */
        ecx = 0x8000u;
        /* 54952d test word ptr [eax + 0x4], cx */
        const uint32_t t2 = (rd16z((gp(g, eax) + 0x4)) & (ecx & 0xFFFFu));
        /* 549531 je 0x54953b */
        if (t2 == 0) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_54953b;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_549533;
        L_5494e9: COVX(0x5494e9);
        /* 5494e9 test eax, eax */
        const uint32_t t3 = (eax & eax);
        /* 5494eb je 0x5494fb */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_5494fb;
        }
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_5494ed;
        L_54953b: COVX(0x54953b);
        /* 54953b mov ecx, dword ptr [edx + 0x34] */
        ecx = rd32((gp(g, edx) + 0x34));
        /* 54953e test ecx, ecx */
        const uint32_t t4 = (ecx & ecx);
        /* 549540 je 0x549556 */
        if (t4 == 0) {
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_549556;
        }
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_549542;
        L_549533: COVX(0x549533);
        /* 549533 mov byte ptr [eax], 0x3 */
        g[(uint32_t)(eax)] = (u8)(0x3u);
        /* 549536 mov byte ptr [eax + 0x1], 0x0 */
        g[(uint32_t)(eax + 0x1u)] = (u8)(0x0u);
        /* 54953a ret  */
        esp += 4;
        goto out;
        L_5494fb: COVX(0x5494fb);
        /* 5494fb mov ecx, dword ptr [edx + 0x34] */
        ecx = rd32((gp(g, edx) + 0x34));
        /* 5494fe test ecx, ecx */
        const uint32_t t5 = (ecx & ecx);
        /* 549500 je 0x549510 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_549510;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_549502;
        L_5494ed: COVX(0x5494ed);
        /* 5494ed mov ecx, dword ptr [eax + 0x2c] */
        ecx = rd32((gp(g, eax) + 0x2c));
        /* 5494f0 test ecx, ecx */
        const uint32_t t6 = (ecx & ecx);
        /* 5494f2 je 0x5494fb */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_5494fb;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_5494f4;
        L_549556: COVX(0x549556);
        /* 549556 ret  */
        esp += 4;
        goto out;
        L_549542: COVX(0x549542);
        /* 549542 mov ecx, dword ptr [ecx + 0x2c] */
        ecx = rd32((gp(g, ecx) + 0x2c));
        /* 549545 test ecx, ecx */
        const uint32_t t7 = (ecx & ecx);
        /* 549547 je 0x549556 */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_549556;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_549549;
        L_549510: COVX(0x549510);
        /* 549510 mov ecx, dword ptr [edx + 0x34] */
        ecx = rd32((gp(g, edx) + 0x34));
        /* 549513 test ecx, ecx */
        const uint32_t t8 = (ecx & ecx);
        /* 549515 je 0x549525 */
        if (t8 == 0) {
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_549525;
        }
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_549517;
        L_549502: COVX(0x549502);
        /* 549502 mov ecx, dword ptr [ecx + 0x2c] */
        ecx = rd32((gp(g, ecx) + 0x2c));
        /* 549505 test ecx, ecx */
        const uint32_t t9 = (ecx & ecx);
        /* 549507 je 0x549510 */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_549510;
        }
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_549509;
        L_5494f4: COVX(0x5494f4);
        /* 5494f4 mov ecx, dword ptr [ecx + 0xc] */
        ecx = rd32((gp(g, ecx) + 0xc));
        /* 5494f7 and dword ptr [ecx + 0x4], -0x11 */
        const uint32_t t10 = (uint32_t)(rd32((gp(g, ecx) + 0x4)) & 0xffffffefu);
        wr32((gp(g, ecx) + 0x4), t10);
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_5494fb;
        L_549549: COVX(0x549549);
        /* 549549 test byte ptr [ecx + 0x4], 0x10 */
        const uint32_t t11 = ((uint32_t)g[(uint32_t)(ecx + 0x4u)] & 0x10u);
        /* 54954d je 0x549556 */
        if (t11 == 0) {
        fl_z = t11 == 0; fl_s = ((int8_t)t11 < 0);
        goto L_549556;
        }
        fl_z = t11 == 0; fl_s = ((int8_t)t11 < 0);
        goto L_54954f;
        L_549525: COVX(0x549525);
        /* 549525 inc byte ptr [eax + 0x1] */
        const uint32_t t12 = (uint32_t)((uint32_t)g[(uint32_t)(eax + 0x1u)] + 1u);
        g[(uint32_t)(eax + 0x1u)] = (u8)(t12);
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_549528;
        L_549517: COVX(0x549517);
        /* 549517 mov ecx, dword ptr [ecx + 0x2c] */
        ecx = rd32((gp(g, ecx) + 0x2c));
        /* 54951a test ecx, ecx */
        const uint32_t t13 = (ecx & ecx);
        /* 54951c je 0x549525 */
        if (t13 == 0) {
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_549525;
        }
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_54951e;
        L_549509: COVX(0x549509);
        /* 549509 mov ecx, dword ptr [ecx + 0xc] */
        ecx = rd32((gp(g, ecx) + 0xc));
        /* 54950c and dword ptr [ecx + 0x34], -0x11 */
        const uint32_t t14 = (uint32_t)(rd32((gp(g, ecx) + 0x34)) & 0xffffffefu);
        wr32((gp(g, ecx) + 0x34), t14);
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_549510;
        L_54954f: COVX(0x54954f);
        /* 54954f mov byte ptr [eax], 0x2 */
        g[(uint32_t)(eax)] = (u8)(0x2u);
        /* 549552 mov byte ptr [eax + 0x1], 0x0 */
        g[(uint32_t)(eax + 0x1u)] = (u8)(0x0u);
        goto L_549556;
        L_54951e: COVX(0x54951e);
        /* 54951e mov ecx, dword ptr [ecx + 0xc] */
        ecx = rd32((gp(g, ecx) + 0xc));
        /* 549521 or dword ptr [ecx + 0x64], 0x10 */
        const uint32_t t15 = (uint32_t)(rd32((gp(g, ecx) + 0x64)) | 0x10u);
        wr32((gp(g, ecx) + 0x64), t15);
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_549525;
    
out:
    X86C_EPILOGUE
}
void *sub_5494e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5494E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_5494e0(s, g, SELF, 1); else body_5494e0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_549560(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_549560: COVX(0x549560);
        /* 549560 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 549561 mov ebp, esp */
        ebp = esp;
        /* 549563 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 549566 sub esp, 0x14 */
        const uint32_t t2 = (uint32_t)(esp - 0x14u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 549569 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 54956c push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 54956d mov esi, dword ptr [edi + 0x34] */
        esi = rd32((gp(g, edi) + 0x34));
        /* 549570 cmp byte ptr [esi + 0x1], 0x0 */
        const uint32_t t5 = (uint32_t)g[(uint32_t)(esi + 0x1u)];
        const uint32_t t6 = 0x0u;
        /* 549574 mov dword ptr [esp + 0x8], eax */
        wr32((gp(g, esp) + 0x8), eax);
        /* 549578 jne 0x5495c2 */
        if ((uint8_t)t5 != (uint8_t)t6) {
        fl_z = (uint8_t)t5 == (uint8_t)t6; fl_s = ((int8_t)(uint8_t)(t5 - t6) < 0);
        goto L_5495c2;
        }
        fl_z = (uint8_t)t5 == (uint8_t)t6; fl_s = ((int8_t)(uint8_t)(t5 - t6) < 0);
        goto L_54957a;
        L_5495c2: COVX(0x5495c2);
        /* 5495c2 mov eax, edi */
        eax = edi;
        /* 5495c4 call 0x796780 */
        CALL(sub_796780, 0x796780u, 0x5495c9u, 0, 0);
        /* 5495c9 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5495cc test byte ptr [eax + 0x40], 0x10 */
        const uint32_t t7 = ((uint32_t)g[(uint32_t)(eax + 0x40u)] & 0x10u);
        /* 5495d0 mov ecx, dword ptr [edi + 0x34] */
        ecx = rd32((gp(g, edi) + 0x34));
        /* 5495d3 jne 0x5495f5 */
        if (t7 != 0) {
        fl_z = t7 == 0; fl_s = ((int8_t)t7 < 0);
        goto L_5495f5;
        }
        fl_z = t7 == 0; fl_s = ((int8_t)t7 < 0);
        goto L_5495d5;
        L_54957a: COVX(0x54957a);
        /* 54957a mov ecx, 0xffffffef */
        ecx = 0xffffffefu;
        /* 54957f test esi, esi */
        const uint32_t t8 = (esi & esi);
        /* 549581 je 0x549590 */
        if (t8 == 0) {
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_549590;
        }
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_549583;
        L_5495f5: COVX(0x5495f5);
        /* 5495f5 test byte ptr [esi + 0x4], 0x1 */
        const uint32_t t9 = ((uint32_t)g[(uint32_t)(esi + 0x4u)] & 0x1u);
        /* 5495f9 je 0x549666 */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int8_t)t9 < 0);
        goto L_549666;
        }
        fl_z = t9 == 0; fl_s = ((int8_t)t9 < 0);
        goto L_5495fb;
        L_5495d5: COVX(0x5495d5);
        /* 5495d5 and word ptr [ecx + 0x4], -0x2 */
        const uint32_t t10 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) & 0xfffffffeu);
        wr16((gp(g, ecx) + 0x4), t10);
        /* 5495da xor edx, edx */
        edx = 0u;
        /* 5495dc mov word ptr [eax + 0x42], dx */
        wr16((gp(g, eax) + 0x42), (edx & 0xFFFFu));
        /* 5495e0 mov eax, edi */
        eax = edi;
        /* 5495e2 call 0x797e10 */
        CALL(sub_797e10, 0x797e10u, 0x5495e7u, 0, 0);
        /* 5495e7 mov eax, edi */
        eax = edi;
        /* 5495e9 call 0x796b20 */
        CALL(sub_796b20, 0x796b20u, 0x5495eeu, 0, 0);
        /* 5495ee mov eax, edi */
        eax = edi;
        /* 5495f0 call 0x796ca0 */
        CALL(sub_796ca0, 0x796ca0u, 0x5495f5u, 0, 0);
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_5495f5;
        L_549590: COVX(0x549590);
        /* 549590 mov eax, dword ptr [edi + 0x34] */
        eax = rd32((gp(g, edi) + 0x34));
        /* 549593 test eax, eax */
        const uint32_t t11 = (eax & eax);
        /* 549595 je 0x5495a4 */
        if (t11 == 0) {
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_5495a4;
        }
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_549597;
        L_549583: COVX(0x549583);
        /* 549583 mov eax, dword ptr [esi + 0x2c] */
        eax = rd32((gp(g, esi) + 0x2c));
        /* 549586 test eax, eax */
        const uint32_t t12 = (eax & eax);
        /* 549588 je 0x549590 */
        if (t12 == 0) {
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_549590;
        }
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_54958a;
        L_549666: COVX(0x549666);
        /* 549666 mov eax, 0x8000 */
        eax = 0x8000u;
        /* 54966b test word ptr [esi + 0x4], ax */
        const uint32_t t13 = (rd16z((gp(g, esi) + 0x4)) & (eax & 0xFFFFu));
        /* 54966f je 0x549678 */
        if (t13 == 0) {
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_549678;
        }
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_549671;
        L_5495fb: COVX(0x5495fb);
        /* 5495fb mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 5495ff fld dword ptr [eax] */
        const double t14 = (double)ldf(gp(g, eax));
        /* 549601 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t14);
        /* 549605 fld dword ptr [0x8af004] */
        const double t15 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 54960b fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t15);
        /* 54960f fld dword ptr [eax + 0x8] */
        const double t16 = (double)ldf((gp(g, eax) + 0x8));
        /* 549612 lea eax, [esp + 0xc] */
        eax = (uint32_t)(esp + 0xcu);
        /* 549616 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t16);
        /* 54961a call 0x77fc30 */
        CALL(sub_77fc30, 0x77fc30u, 0x54961fu, 0, 1);
        /* 54961f fcomp dword ptr [0x109e000] */
        const unsigned t17 = cmpcc(x[0], (double)ldf(g + (uint32_t)(0x109e000u)));
        /* 549625 fnstsw ax */
        ax_sw = X86C_FNSTSW(t17, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 549627 test ah, 0x5 */
        /* 54962a jp 0x549666 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_549666;
        }
        goto L_54962c;
        L_5495a4: COVX(0x5495a4);
        /* 5495a4 mov eax, dword ptr [edi + 0x34] */
        eax = rd32((gp(g, edi) + 0x34));
        /* 5495a7 test eax, eax */
        const uint32_t t18 = (eax & eax);
        /* 5495a9 je 0x5495b9 */
        if (t18 == 0) {
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_5495b9;
        }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_5495ab;
        L_549597: COVX(0x549597);
        /* 549597 mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 54959a test eax, eax */
        const uint32_t t19 = (eax & eax);
        /* 54959c je 0x5495a4 */
        if (t19 == 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_5495a4;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_54959e;
        L_54958a: COVX(0x54958a);
        /* 54958a mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 54958d and dword ptr [eax + 0x4], ecx */
        const uint32_t t20 = (uint32_t)(rd32((gp(g, eax) + 0x4)) & ecx);
        wr32((gp(g, eax) + 0x4), t20);
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_549590;
        L_549678: COVX(0x549678);
        /* 549678 pop esi */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        esi = t21;
        /* 549679 mov esp, ebp */
        esp = ebp;
        /* 54967b pop ebp */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        ebp = t22;
        /* 54967c ret  */
        esp += 4;
        goto out;
        L_549671: COVX(0x549671);
        /* 549671 mov byte ptr [esi], 0x3 */
        g[(uint32_t)(esi)] = (u8)(0x3u);
        /* 549674 mov byte ptr [esi + 0x1], 0x0 */
        g[(uint32_t)(esi + 0x1u)] = (u8)(0x0u);
        goto L_549678;
        L_54962c: COVX(0x54962c);
        /* 54962c movzx eax, word ptr [esi + 0x6] */
        eax = rd16z((gp(g, esi) + 0x6));
        /* 549630 lea ecx, [eax + 0x1] */
        ecx = (uint32_t)(eax + 0x1u);
        /* 549633 mov word ptr [esi + 0x6], cx */
        wr16((gp(g, esi) + 0x6), (ecx & 0xFFFFu));
        /* 549637 cmp ax, 0x1e */
        const uint32_t t23 = (eax & 0xFFFFu);
        const uint32_t t24 = 0x1eu;
        /* 54963b jbe 0x549660 */
        if ((uint16_t)t23 <= (uint16_t)t24) {
        fl_z = (uint16_t)t23 == (uint16_t)t24; fl_s = ((int16_t)(uint16_t)(t23 - t24) < 0);
        goto L_549660;
        }
        fl_z = (uint16_t)t23 == (uint16_t)t24; fl_s = ((int16_t)(uint16_t)(t23 - t24) < 0);
        goto L_54963d;
        L_5495b9: COVX(0x5495b9);
        /* 5495b9 inc byte ptr [esi + 0x1] */
        const uint32_t t25 = (uint32_t)((uint32_t)g[(uint32_t)(esi + 0x1u)] + 1u);
        g[(uint32_t)(esi + 0x1u)] = (u8)(t25);
        /* 5495bc xor ecx, ecx */
        ecx = 0u;
        /* 5495be mov word ptr [esi + 0x6], cx */
        wr16((gp(g, esi) + 0x6), (ecx & 0xFFFFu));
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_5495c2;
        L_5495ab: COVX(0x5495ab);
        /* 5495ab mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 5495ae test eax, eax */
        const uint32_t t26 = (eax & eax);
        /* 5495b0 je 0x5495b9 */
        if (t26 == 0) {
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_5495b9;
        }
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_5495b2;
        L_54959e: COVX(0x54959e);
        /* 54959e mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 5495a1 and dword ptr [eax + 0x34], ecx */
        const uint32_t t27 = (uint32_t)(rd32((gp(g, eax) + 0x34)) & ecx);
        wr32((gp(g, eax) + 0x34), t27);
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_5495a4;
        L_549660: COVX(0x549660);
        /* 549660 xor edx, edx */
        edx = 0u;
        /* 549662 mov word ptr [esi + 0x6], dx */
        wr16((gp(g, esi) + 0x6), (edx & 0xFFFFu));
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_549666;
        L_54963d: COVX(0x54963d);
        /* 54963d mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 549640 fld dword ptr [0x8af004] */
        const double t28 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 549646 fst dword ptr [eax] */
        stf(gp(g, eax), (float)t28);
        /* 549648 fst dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t28);
        /* 54964b fst dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t28);
        /* 54964e fst dword ptr [eax + 0xc] */
        stf((gp(g, eax) + 0xc), (float)t28);
        /* 549651 fst dword ptr [eax + 0x10] */
        stf((gp(g, eax) + 0x10), (float)t28);
        /* 549654 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t28);
        /* 549657 mov byte ptr [esi], 0x1 */
        g[(uint32_t)(esi)] = (u8)(0x1u);
        /* 54965a mov byte ptr [esi + 0x1], 0x0 */
        g[(uint32_t)(esi + 0x1u)] = (u8)(0x0u);
        /* 54965e jmp 0x549666 */
        goto L_549666;
        L_5495b2: COVX(0x5495b2);
        /* 5495b2 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 5495b5 or dword ptr [eax + 0x64], 0x10 */
        const uint32_t t29 = (uint32_t)(rd32((gp(g, eax) + 0x64)) | 0x10u);
        wr32((gp(g, eax) + 0x64), t29);
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_5495b9;
    
out:
    X86C_EPILOGUE
}
void *sub_549560(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x549560U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_549560(s, g, SELF, 1); else body_549560(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_549680(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_549680: COVX(0x549680);
        /* 549680 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 549681 mov ebp, esp */
        ebp = esp;
        /* 549683 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 549686 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 549687 push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 549688 mov edi, dword ptr [esi + 0x34] */
        edi = rd32((gp(g, esi) + 0x34));
        /* 54968b cmp byte ptr [edi + 0x1], 0x0 */
        const uint32_t t4 = (uint32_t)g[(uint32_t)(edi + 0x1u)];
        const uint32_t t5 = 0x0u;
        /* 54968f mov ebx, 0x10 */
        ebx = 0x10u;
        /* 549694 jne 0x5496d2 */
        if ((uint8_t)t4 != (uint8_t)t5) {
        fl_z = (uint8_t)t4 == (uint8_t)t5; fl_s = ((int8_t)(uint8_t)(t4 - t5) < 0);
        goto L_5496d2;
        }
        fl_z = (uint8_t)t4 == (uint8_t)t5; fl_s = ((int8_t)(uint8_t)(t4 - t5) < 0);
        goto L_549696;
        L_5496d2: COVX(0x5496d2);
        /* 5496d2 mov eax, esi */
        eax = esi;
        /* 5496d4 call 0x796780 */
        CALL(sub_796780, 0x796780u, 0x5496d9u, 0, 0);
        /* 5496d9 mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 5496dc mov ecx, dword ptr [esi + 0x34] */
        ecx = rd32((gp(g, esi) + 0x34));
        /* 5496df test byte ptr [eax + 0x40], bl */
        const uint32_t t6 = ((uint32_t)g[(uint32_t)(eax + 0x40u)] & ((ebx >> 0) & 0xFFu));
        /* 5496e2 jne 0x549704 */
        if (t6 != 0) {
        fl_z = t6 == 0; fl_s = ((int8_t)t6 < 0);
        goto L_549704;
        }
        fl_z = t6 == 0; fl_s = ((int8_t)t6 < 0);
        goto L_5496e4;
        L_549696: COVX(0x549696);
        /* 549696 test edi, edi */
        const uint32_t t7 = (edi & edi);
        /* 549698 je 0x5496a7 */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_5496a7;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_54969a;
        L_549704: COVX(0x549704);
        /* 549704 movzx eax, word ptr [edi + 0x6] */
        eax = rd16z((gp(g, edi) + 0x6));
        /* 549708 lea edx, [eax + 0x1] */
        edx = (uint32_t)(eax + 0x1u);
        /* 54970b mov word ptr [edi + 0x6], dx */
        wr16((gp(g, edi) + 0x6), (edx & 0xFFFFu));
        /* 54970f cmp ax, 0x1e */
        const uint32_t t8 = (eax & 0xFFFFu);
        const uint32_t t9 = 0x1eu;
        /* 549713 jbe 0x54971c */
        if ((uint16_t)t8 <= (uint16_t)t9) {
        fl_z = (uint16_t)t8 == (uint16_t)t9; fl_s = ((int16_t)(uint16_t)(t8 - t9) < 0);
        goto L_54971c;
        }
        fl_z = (uint16_t)t8 == (uint16_t)t9; fl_s = ((int16_t)(uint16_t)(t8 - t9) < 0);
        goto L_549715;
        L_5496e4: COVX(0x5496e4);
        /* 5496e4 and word ptr [ecx + 0x4], -0x2 */
        const uint32_t t10 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) & 0xfffffffeu);
        wr16((gp(g, ecx) + 0x4), t10);
        /* 5496e9 xor ecx, ecx */
        ecx = 0u;
        /* 5496eb mov word ptr [eax + 0x42], cx */
        wr16((gp(g, eax) + 0x42), (ecx & 0xFFFFu));
        /* 5496ef mov eax, esi */
        eax = esi;
        /* 5496f1 call 0x797e10 */
        CALL(sub_797e10, 0x797e10u, 0x5496f6u, 0, 0);
        /* 5496f6 mov eax, esi */
        eax = esi;
        /* 5496f8 call 0x796b20 */
        CALL(sub_796b20, 0x796b20u, 0x5496fdu, 0, 0);
        /* 5496fd mov eax, esi */
        eax = esi;
        /* 5496ff call 0x796ca0 */
        CALL(sub_796ca0, 0x796ca0u, 0x549704u, 0, 0);
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_549704;
        L_5496a7: COVX(0x5496a7);
        /* 5496a7 mov eax, dword ptr [esi + 0x34] */
        eax = rd32((gp(g, esi) + 0x34));
        /* 5496aa test eax, eax */
        const uint32_t t11 = (eax & eax);
        /* 5496ac je 0x5496bb */
        if (t11 == 0) {
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_5496bb;
        }
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_5496ae;
        L_54969a: COVX(0x54969a);
        /* 54969a mov eax, dword ptr [edi + 0x2c] */
        eax = rd32((gp(g, edi) + 0x2c));
        /* 54969d test eax, eax */
        const uint32_t t12 = (eax & eax);
        /* 54969f je 0x5496a7 */
        if (t12 == 0) {
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_5496a7;
        }
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_5496a1;
        L_54971c: COVX(0x54971c);
        /* 54971c pop edi */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        edi = t13;
        /* 54971d pop ebx */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebx = t14;
        /* 54971e mov esp, ebp */
        esp = ebp;
        /* 549720 pop ebp */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        ebp = t15;
        /* 549721 ret  */
        esp += 4;
        goto out;
        L_549715: COVX(0x549715);
        /* 549715 mov byte ptr [edi], 0x2 */
        g[(uint32_t)(edi)] = (u8)(0x2u);
        /* 549718 mov byte ptr [edi + 0x1], 0x0 */
        g[(uint32_t)(edi + 0x1u)] = (u8)(0x0u);
        goto L_54971c;
        L_5496bb: COVX(0x5496bb);
        /* 5496bb mov eax, dword ptr [esi + 0x34] */
        eax = rd32((gp(g, esi) + 0x34));
        /* 5496be test eax, eax */
        const uint32_t t16 = (eax & eax);
        /* 5496c0 je 0x5496cf */
        if (t16 == 0) {
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_5496cf;
        }
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_5496c2;
        L_5496ae: COVX(0x5496ae);
        /* 5496ae mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 5496b1 test eax, eax */
        const uint32_t t17 = (eax & eax);
        /* 5496b3 je 0x5496bb */
        if (t17 == 0) {
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_5496bb;
        }
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_5496b5;
        L_5496a1: COVX(0x5496a1);
        /* 5496a1 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 5496a4 or dword ptr [eax + 0x4], ebx */
        const uint32_t t18 = (uint32_t)(rd32((gp(g, eax) + 0x4)) | ebx);
        wr32((gp(g, eax) + 0x4), t18);
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_5496a7;
        L_5496cf: COVX(0x5496cf);
        /* 5496cf inc byte ptr [edi + 0x1] */
        const uint32_t t19 = (uint32_t)((uint32_t)g[(uint32_t)(edi + 0x1u)] + 1u);
        g[(uint32_t)(edi + 0x1u)] = (u8)(t19);
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_5496d2;
        L_5496c2: COVX(0x5496c2);
        /* 5496c2 mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 5496c5 test eax, eax */
        const uint32_t t20 = (eax & eax);
        /* 5496c7 je 0x5496cf */
        if (t20 == 0) {
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_5496cf;
        }
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_5496c9;
        L_5496b5: COVX(0x5496b5);
        /* 5496b5 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 5496b8 or dword ptr [eax + 0x34], ebx */
        const uint32_t t21 = (uint32_t)(rd32((gp(g, eax) + 0x34)) | ebx);
        wr32((gp(g, eax) + 0x34), t21);
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_5496bb;
        L_5496c9: COVX(0x5496c9);
        /* 5496c9 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 5496cc or dword ptr [eax + 0x64], ebx */
        const uint32_t t22 = (uint32_t)(rd32((gp(g, eax) + 0x64)) | ebx);
        wr32((gp(g, eax) + 0x64), t22);
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_5496cf;
    
out:
    X86C_EPILOGUE
}
void *sub_549680(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x549680U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_549680(s, g, SELF, 1); else body_549680(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_549730(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_549730: COVX(0x549730);
        /* 549730 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 549731 mov ebp, dword ptr [edi + 0x38] */
        ebp = rd32((gp(g, edi) + 0x38));
        /* 549734 push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 549735 mov esi, dword ptr [edi + 0x34] */
        esi = rd32((gp(g, edi) + 0x34));
        /* 549738 cmp byte ptr [esi + 0x1], 0x0 */
        const uint32_t t2 = (uint32_t)g[(uint32_t)(esi + 0x1u)];
        const uint32_t t3 = 0x0u;
        /* 54973c jne 0x549795 */
        if ((uint8_t)t2 != (uint8_t)t3) {
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_549795;
        }
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_54973e;
        L_549795: COVX(0x549795);
        /* 549795 mov edx, dword ptr [ebp + 0x1c] */
        edx = rd32((gp(g, ebp) + 0x1c));
        /* 549798 mov eax, dword ptr [0x1dea6c0] */
        eax = rd32(g + (uint32_t)(0x1dea6c0u));
        /* 54979d sub edx, dword ptr [eax + 0xc] */
        const uint32_t t4 = (uint32_t)(edx - rd32((gp(g, eax) + 0xc)));
        const uint32_t t5 = edx;
        edx = t4;
        /* 5497a0 mov ecx, 0x8000 */
        ecx = 0x8000u;
        /* 5497a5 mov dword ptr [esi + 0xc], edx */
        wr32((gp(g, esi) + 0xc), edx);
        /* 5497a8 test word ptr [esi + 0x4], cx */
        const uint32_t t6 = (rd16z((gp(g, esi) + 0x4)) & (ecx & 0xFFFFu));
        /* 5497ac jne 0x5497cc */
        if (t6 != 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_5497cc;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_5497ae;
        L_54973e: COVX(0x54973e);
        /* 54973e mov ecx, 0x10 */
        ecx = 0x10u;
        /* 549743 test esi, esi */
        const uint32_t t7 = (esi & esi);
        /* 549745 je 0x549754 */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_549754;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_549747;
        L_5497cc: COVX(0x5497cc);
        /* 5497cc pop esi */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        esi = t8;
        /* 5497cd pop ebp */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        ebp = t9;
        /* 5497ce ret  */
        esp += 4;
        goto out;
        L_5497ae: COVX(0x5497ae);
        /* 5497ae mov eax, dword ptr [edi + 0x3c] */
        eax = rd32((gp(g, edi) + 0x3c));
        /* 5497b1 test eax, eax */
        const uint32_t t10 = (eax & eax);
        /* 5497b3 je 0x5497c5 */
        if (t10 == 0) {
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_5497c5;
        }
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_5497b5;
        L_549754: COVX(0x549754);
        /* 549754 mov eax, dword ptr [edi + 0x34] */
        eax = rd32((gp(g, edi) + 0x34));
        /* 549757 test eax, eax */
        const uint32_t t11 = (eax & eax);
        /* 549759 je 0x549768 */
        if (t11 == 0) {
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_549768;
        }
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_54975b;
        L_549747: COVX(0x549747);
        /* 549747 mov eax, dword ptr [esi + 0x2c] */
        eax = rd32((gp(g, esi) + 0x2c));
        /* 54974a test eax, eax */
        const uint32_t t12 = (eax & eax);
        /* 54974c je 0x549754 */
        if (t12 == 0) {
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_549754;
        }
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_54974e;
        L_5497c5: COVX(0x5497c5);
        /* 5497c5 mov byte ptr [esi], 0x2 */
        g[(uint32_t)(esi)] = (u8)(0x2u);
        /* 5497c8 mov byte ptr [esi + 0x1], 0x0 */
        g[(uint32_t)(esi + 0x1u)] = (u8)(0x0u);
        goto L_5497cc;
        L_5497b5: COVX(0x5497b5);
        /* 5497b5 test byte ptr [eax + 0x6], 0x2 */
        const uint32_t t13 = ((uint32_t)g[(uint32_t)(eax + 0x6u)] & 0x2u);
        /* 5497b9 je 0x5497c5 */
        if (t13 == 0) {
        fl_z = t13 == 0; fl_s = ((int8_t)t13 < 0);
        goto L_5497c5;
        }
        fl_z = t13 == 0; fl_s = ((int8_t)t13 < 0);
        goto L_5497bb;
        L_549768: COVX(0x549768);
        /* 549768 mov eax, dword ptr [edi + 0x34] */
        eax = rd32((gp(g, edi) + 0x34));
        /* 54976b test eax, eax */
        const uint32_t t14 = (eax & eax);
        /* 54976d je 0x54977d */
        if (t14 == 0) {
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_54977d;
        }
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_54976f;
        L_54975b: COVX(0x54975b);
        /* 54975b mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 54975e test eax, eax */
        const uint32_t t15 = (eax & eax);
        /* 549760 je 0x549768 */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_549768;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_549762;
        L_54974e: COVX(0x54974e);
        /* 54974e mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 549751 or dword ptr [eax + 0x4], ecx */
        const uint32_t t16 = (uint32_t)(rd32((gp(g, eax) + 0x4)) | ecx);
        wr32((gp(g, eax) + 0x4), t16);
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_549754;
        L_5497bb: COVX(0x5497bb);
        /* 5497bb mov byte ptr [esi], 0x4 */
        g[(uint32_t)(esi)] = (u8)(0x4u);
        /* 5497be mov byte ptr [esi + 0x1], 0x0 */
        g[(uint32_t)(esi + 0x1u)] = (u8)(0x0u);
        /* 5497c2 pop esi */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        esi = t17;
        /* 5497c3 pop ebp */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        ebp = t18;
        /* 5497c4 ret  */
        esp += 4;
        goto out;
        L_54977d: COVX(0x54977d);
        /* 54977d mov eax, dword ptr [0x1dea6c0] */
        eax = rd32(g + (uint32_t)(0x1dea6c0u));
        /* 549782 mov ecx, dword ptr [eax + 0xc] */
        ecx = rd32((gp(g, eax) + 0xc));
        /* 549785 add ecx, dword ptr [esi + 0xc] */
        const uint32_t t19 = (uint32_t)(ecx + rd32((gp(g, esi) + 0xc)));
        ecx = t19;
        /* 549788 mov eax, edi */
        eax = edi;
        /* 54978a mov dword ptr [ebp + 0x1c], ecx */
        wr32((gp(g, ebp) + 0x1c), ecx);
        /* 54978d call 0x530690 */
        CALL(sub_530690, 0x530690u, 0x549792u, 0, 0);
        /* 549792 inc byte ptr [esi + 0x1] */
        const uint32_t t20 = (uint32_t)((uint32_t)g[(uint32_t)(esi + 0x1u)] + 1u);
        g[(uint32_t)(esi + 0x1u)] = (u8)(t20);
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_549795;
        L_54976f: COVX(0x54976f);
        /* 54976f mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 549772 test eax, eax */
        const uint32_t t21 = (eax & eax);
        /* 549774 je 0x54977d */
        if (t21 == 0) {
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_54977d;
        }
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_549776;
        L_549762: COVX(0x549762);
        /* 549762 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 549765 or dword ptr [eax + 0x34], ecx */
        const uint32_t t22 = (uint32_t)(rd32((gp(g, eax) + 0x34)) | ecx);
        wr32((gp(g, eax) + 0x34), t22);
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_549768;
        L_549776: COVX(0x549776);
        /* 549776 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 549779 and dword ptr [eax + 0x64], -0x11 */
        const uint32_t t23 = (uint32_t)(rd32((gp(g, eax) + 0x64)) & 0xffffffefu);
        wr32((gp(g, eax) + 0x64), t23);
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_54977d;
    
out:
    X86C_EPILOGUE
}
void *sub_549730(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x549730U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_549730(s, g, SELF, 1); else body_549730(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_5497d0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_5497d0: COVX(0x5497d0);
        /* 5497d0 mov eax, dword ptr [esi + 0x3c] */
        eax = rd32((gp(g, esi) + 0x3c));
        /* 5497d3 push edi */
        const uint32_t t0 = edi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 5497d4 mov edi, dword ptr [esi + 0x34] */
        edi = rd32((gp(g, esi) + 0x34));
        /* 5497d7 test eax, eax */
        const uint32_t t1 = (eax & eax);
        /* 5497d9 je 0x5497e1 */
        if (t1 == 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_5497e1;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_5497db;
        L_5497e1: COVX(0x5497e1);
        /* 5497e1 cmp byte ptr [edi + 0x1], 0x0 */
        const uint32_t t2 = (uint32_t)g[(uint32_t)(edi + 0x1u)];
        const uint32_t t3 = 0x0u;
        /* 5497e5 jne 0x549832 */
        if ((uint8_t)t2 != (uint8_t)t3) {
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_549832;
        }
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_5497e7;
        L_5497db: COVX(0x5497db);
        /* 5497db xor ecx, ecx */
        ecx = 0u;
        /* 5497dd mov word ptr [eax + 0x34], cx */
        wr16((gp(g, eax) + 0x34), (ecx & 0xFFFFu));
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_5497e1;
        L_549832: COVX(0x549832);
        /* 549832 mov eax, 0x8000 */
        eax = 0x8000u;
        /* 549837 test word ptr [edi + 0x4], ax */
        const uint32_t t4 = (rd16z((gp(g, edi) + 0x4)) & (eax & 0xFFFFu));
        /* 54983b je 0x54984b */
        if (t4 == 0) {
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_54984b;
        }
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_54983d;
        L_5497e7: COVX(0x5497e7);
        /* 5497e7 mov eax, dword ptr [esi + 0x34] */
        eax = rd32((gp(g, esi) + 0x34));
        /* 5497ea test eax, eax */
        const uint32_t t5 = (eax & eax);
        /* 5497ec je 0x5497fc */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_5497fc;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_5497ee;
        L_54984b: COVX(0x54984b);
        /* 54984b mov edx, esi */
        edx = esi;
        /* 54984d call 0x56d170 */
        CALL(sub_56d170, 0x56d170u, 0x549852u, 0, 0);
        /* 549852 test eax, eax */
        const uint32_t t6 = (eax & eax);
        /* 549854 jne 0x54985c */
        if (t6 != 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_54985c;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_549856;
        L_54983d: COVX(0x54983d);
        /* 54983d mov eax, esi */
        eax = esi;
        /* 54983f call 0x530690 */
        CALL(sub_530690, 0x530690u, 0x549844u, 0, 0);
        /* 549844 mov byte ptr [edi], 0x3 */
        g[(uint32_t)(edi)] = (u8)(0x3u);
        /* 549847 mov byte ptr [edi + 0x1], 0x0 */
        g[(uint32_t)(edi + 0x1u)] = (u8)(0x0u);
        goto L_54984b;
        L_5497fc: COVX(0x5497fc);
        /* 5497fc mov eax, dword ptr [esi + 0x34] */
        eax = rd32((gp(g, esi) + 0x34));
        /* 5497ff mov ecx, 0x10 */
        ecx = 0x10u;
        /* 549804 test eax, eax */
        const uint32_t t7 = (eax & eax);
        /* 549806 je 0x549815 */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_549815;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_549808;
        L_5497ee: COVX(0x5497ee);
        /* 5497ee mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 5497f1 test eax, eax */
        const uint32_t t8 = (eax & eax);
        /* 5497f3 je 0x5497fc */
        if (t8 == 0) {
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_5497fc;
        }
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_5497f5;
        L_54985c: COVX(0x54985c);
        /* 54985c pop edi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        edi = t9;
        /* 54985d ret  */
        esp += 4;
        goto out;
        L_549856: COVX(0x549856);
        /* 549856 mov byte ptr [edi], 0x2 */
        g[(uint32_t)(edi)] = (u8)(0x2u);
        /* 549859 mov byte ptr [edi + 0x1], al */
        g[(uint32_t)(edi + 0x1u)] = (u8)(((eax >> 0) & 0xFFu));
        goto L_54985c;
        L_549815: COVX(0x549815);
        /* 549815 mov eax, dword ptr [esi + 0x34] */
        eax = rd32((gp(g, esi) + 0x34));
        /* 549818 test eax, eax */
        const uint32_t t10 = (eax & eax);
        /* 54981a je 0x549829 */
        if (t10 == 0) {
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_549829;
        }
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_54981c;
        L_549808: COVX(0x549808);
        /* 549808 mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 54980b test eax, eax */
        const uint32_t t11 = (eax & eax);
        /* 54980d je 0x549815 */
        if (t11 == 0) {
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_549815;
        }
        fl_z = t11 == 0; fl_s = ((int32_t)t11 < 0);
        goto L_54980f;
        L_5497f5: COVX(0x5497f5);
        /* 5497f5 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 5497f8 and dword ptr [eax + 0x4], -0x11 */
        const uint32_t t12 = (uint32_t)(rd32((gp(g, eax) + 0x4)) & 0xffffffefu);
        wr32((gp(g, eax) + 0x4), t12);
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_5497fc;
        L_549829: COVX(0x549829);
        /* 549829 inc byte ptr [edi + 0x1] */
        const uint32_t t13 = (uint32_t)((uint32_t)g[(uint32_t)(edi + 0x1u)] + 1u);
        g[(uint32_t)(edi + 0x1u)] = (u8)(t13);
        /* 54982c xor edx, edx */
        edx = 0u;
        /* 54982e mov word ptr [edi + 0x6], dx */
        wr16((gp(g, edi) + 0x6), (edx & 0xFFFFu));
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_549832;
        L_54981c: COVX(0x54981c);
        /* 54981c mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 54981f test eax, eax */
        const uint32_t t14 = (eax & eax);
        /* 549821 je 0x549829 */
        if (t14 == 0) {
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_549829;
        }
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_549823;
        L_54980f: COVX(0x54980f);
        /* 54980f mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 549812 or dword ptr [eax + 0x34], ecx */
        const uint32_t t15 = (uint32_t)(rd32((gp(g, eax) + 0x34)) | ecx);
        wr32((gp(g, eax) + 0x34), t15);
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_549815;
        L_549823: COVX(0x549823);
        /* 549823 mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 549826 or dword ptr [eax + 0x64], ecx */
        const uint32_t t16 = (uint32_t)(rd32((gp(g, eax) + 0x64)) | ecx);
        wr32((gp(g, eax) + 0x64), t16);
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_549829;
    
out:
    X86C_EPILOGUE
}
void *sub_5497d0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5497D0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_5497d0(s, g, SELF, 1); else body_5497d0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_47c270(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47c270: COVX(0x47c270);
        /* 47c270 mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        /* 47c275 mov ecx, 0x1 */
        ecx = 0x1u;
        /* 47c27a cmp al, cl */
        const uint32_t t0 = ((eax >> 0) & 0xFFu);
        const uint32_t t1 = ((ecx >> 0) & 0xFFu);
        /* 47c27c jne 0x47c287 */
        if ((uint8_t)t0 != (uint8_t)t1) {
        fl_z = (uint8_t)t0 == (uint8_t)t1; fl_s = ((int8_t)(uint8_t)(t0 - t1) < 0);
        goto L_47c287;
        }
        fl_z = (uint8_t)t0 == (uint8_t)t1; fl_s = ((int8_t)(uint8_t)(t0 - t1) < 0);
        goto L_47c27e;
        L_47c287: COVX(0x47c287);
        /* 47c287 cmp al, 0x2 */
        const uint32_t t2 = ((eax >> 0) & 0xFFu);
        const uint32_t t3 = 0x2u;
        /* 47c289 jne 0x47c293 */
        if ((uint8_t)t2 != (uint8_t)t3) {
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_47c293;
        }
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_47c28b;
        L_47c27e: COVX(0x47c27e);
        /* 47c27e cmp dword ptr [0x1dd92a0], 0x0 */
        const uint32_t t4 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t5 = 0x0u;
        /* 47c285 jmp 0x47c295 */
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_47c295;
        L_47c293: COVX(0x47c293);
        /* 47c293 cmp al, 0x3 */
        const uint32_t t6 = ((eax >> 0) & 0xFFu);
        const uint32_t t7 = 0x3u;
        fl_z = (uint8_t)t6 == (uint8_t)t7; fl_s = ((int8_t)(uint8_t)(t6 - t7) < 0);
        goto L_47c295;
        L_47c28b: COVX(0x47c28b);
        /* 47c28b cmp dword ptr [0x1dd92a0], ecx */
        const uint32_t t8 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t9 = ecx;
        /* 47c291 jmp 0x47c295 */
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_47c295;
        L_47c295: COVX(0x47c295);
        /* 47c295 je 0x47c2d9 */
        if (fl_z) {
        goto L_47c2d9;
        }
        goto L_47c297;
        L_47c2d9: COVX(0x47c2d9);
        /* 47c2d9 ret  */
        esp += 4;
        goto out;
        L_47c297: COVX(0x47c297);
        /* 47c297 mov eax, dword ptr [0x25f0268] */
        eax = rd32(g + (uint32_t)(0x25f0268u));
        /* 47c29c mov edx, dword ptr [0x25f02d4] */
        edx = rd32(g + (uint32_t)(0x25f02d4u));
        /* 47c2a2 mov dword ptr [0x1deb6a8], eax */
        wr32(g + (uint32_t)(0x1deb6a8u), eax);
        /* 47c2a7 mov dword ptr [0x1deb6a0], edx */
        wr32(g + (uint32_t)(0x1deb6a0u), edx);
        /* 47c2ad cmp dword ptr [0x171caa8], ecx */
        const uint32_t t10 = rd32(g + (uint32_t)(0x171caa8u));
        const uint32_t t11 = ecx;
        /* 47c2b3 jne 0x47c2c3 */
        if (t10 != t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_47c2c3;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_47c2b5;
        L_47c2c3: COVX(0x47c2c3);
        /* 47c2c3 mov eax, dword ptr [0x1deb6a8] */
        eax = rd32(g + (uint32_t)(0x1deb6a8u));
        /* 47c2c8 mov ecx, dword ptr [0x1deb6a0] */
        ecx = rd32(g + (uint32_t)(0x1deb6a0u));
        /* 47c2ce mov dword ptr [0x25f0268], eax */
        wr32(g + (uint32_t)(0x25f0268u), eax);
        /* 47c2d3 mov dword ptr [0x25f02d4], ecx */
        wr32(g + (uint32_t)(0x25f02d4u), ecx);
        goto L_47c2d9;
        L_47c2b5: COVX(0x47c2b5);
        /* 47c2b5 cmp dword ptr [0x1a5a2d8], 0x0 */
        const uint32_t t12 = rd32(g + (uint32_t)(0x1a5a2d8u));
        const uint32_t t13 = 0x0u;
        /* 47c2bc je 0x47c2c3 */
        if (t12 == t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_47c2c3;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_47c2be;
        L_47c2be: COVX(0x47c2be);
        /* 47c2be call 0x47c2e0 (must go through --wrap=sub_47c2e0 / sa2v_nland.c) */
        CALL(SA2V_CALL_47C2E0, 0x47c2e0u, 0x47c2c3u, 0, 0);
        goto L_47c2c3;
    
out:
    X86C_EPILOGUE
}
void *sub_47c270(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x47C270U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_47c270(s, g, SELF, 1); else body_47c270(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_545e40(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_545e40: COVX(0x545e40);
        /* 545e40 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 545e41 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 545e42 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 545e43 mov esi, dword ptr [esp + 0x10] */
        esi = rd32((gp(g, esp) + 0x10));
        /* 545e47 mov ebx, dword ptr [esi + 0x34] */
        ebx = rd32((gp(g, esi) + 0x34));
        /* 545e4a movsx eax, byte ptr [ebx] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(ebx)];
        /* 545e4d push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 545e4e cmp eax, 0x4 */
        const uint32_t t4 = eax;
        const uint32_t t5 = 0x4u;
        /* 545e51 ja 0x545e85 */
        if (t4 > t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_545e85;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_545e53;
        L_545e85: COVX(0x545e85);
        /* 545e85 mov eax, dword ptr [esi + 0x34] */
        eax = rd32((gp(g, esi) + 0x34));
        /* 545e88 mov ecx, dword ptr [esi + 0x38] */
        ecx = rd32((gp(g, esi) + 0x38));
        /* 545e8b mov edx, dword ptr [eax + 0x14] */
        edx = rd32((gp(g, eax) + 0x14));
        /* 545e8e add eax, 0x14 */
        const uint32_t t6 = (uint32_t)(eax + 0x14u);
        eax = t6;
        /* 545e91 add ecx, 0x60 */
        const uint32_t t7 = (uint32_t)(ecx + 0x60u);
        ecx = t7;
        /* 545e94 mov dword ptr [ecx], edx */
        wr32(gp(g, ecx), edx);
        /* 545e96 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 545e99 mov dword ptr [ecx + 0x4], edx */
        wr32((gp(g, ecx) + 0x4), edx);
        /* 545e9c mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 545e9f mov dword ptr [ecx + 0x8], eax */
        wr32((gp(g, ecx) + 0x8), eax);
        /* 545ea2 call 0x47e750 */
        CALL(sub_47e750, 0x47e750u, 0x545ea7u, 0, 0);
        /* 545ea7 fld dword ptr [0xa67f3c] */
        const double t8 = (double)ldf(g + (uint32_t)(0xa67f3cu));
        /* 545ead push ecx */
        const uint32_t t9 = ecx;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 545eae lea eax, [ebx + 0x14] */
        eax = (uint32_t)(ebx + 0x14u);
        /* 545eb1 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t8);
        /* 545eb4 call 0x540fd0 */
        CALL(sub_540fd0, 0x540fd0u, 0x545eb9u, 0, 0);
        /* 545eb9 add esp, 0x4 */
        const uint32_t t10 = (uint32_t)(esp + 0x4u);
        esp = t10;
        /* 545ebc pop edi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        edi = t11;
        /* 545ebd pop esi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        esi = t12;
        /* 545ebe pop ebx */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebx = t13;
        /* 545ebf pop ecx */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ecx = t14;
        /* 545ec0 ret  */
        esp += 4;
        goto out;
        L_545e53: COVX(0x545e53);
        /* 545e53 jmp dword ptr [4*eax + 0x545ec4] */
        switch (eax) {
        case 0u:
        goto L_545e63;
        case 1u:
        goto L_545e5a;
        case 2u:
        goto L_545e6a;
        case 3u:
        goto L_545e73;
        case 4u:
        goto L_545e7c;
        default: __builtin_unreachable();
        }
        L_545e63: COVX(0x545e63);
        /* 545e63 call 0x545a40 */
        CALL(sub_545a40, 0x545a40u, 0x545e68u, 0, 0);
        /* 545e68 jmp 0x545e85 */
        goto L_545e85;
        L_545e5a: COVX(0x545e5a);
        /* 545e5a mov edx, esi */
        edx = esi;
        /* 545e5c call 0x545860 */
        CALL(sub_545860, 0x545860u, 0x545e61u, 0, 0);
        /* 545e61 jmp 0x545e85 */
        goto L_545e85;
        L_545e6a: COVX(0x545e6a);
        /* 545e6a mov edi, esi */
        edi = esi;
        /* 545e6c call 0x5458f0 */
        CALL(sub_5458f0, 0x5458f0u, 0x545e71u, 0, 0);
        /* 545e71 jmp 0x545e85 */
        goto L_545e85;
        L_545e73: COVX(0x545e73);
        /* 545e73 mov eax, esi */
        eax = esi;
        /* 545e75 call 0x545af0 */
        CALL(sub_545af0, 0x545af0u, 0x545e7au, 0, 0);
        /* 545e7a jmp 0x545e85 */
        goto L_545e85;
        L_545e7c: COVX(0x545e7c);
        /* 545e7c push esi */
        const uint32_t t15 = esi;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 545e7d call 0x545c20 */
        CALL(sub_545c20, 0x545c20u, 0x545e82u, 0, 0);
        /* 545e82 add esp, 0x4 */
        const uint32_t t16 = (uint32_t)(esp + 0x4u);
        esp = t16;
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_545e85;
    
out:
    X86C_EPILOGUE
}
void *sub_545e40(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x545E40U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_545e40(s, g, SELF, 1); else body_545e40(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_46f1e0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_46f1e0: COVX(0x46f1e0);
        /* 46f1e0 sub esp, 0x8 */
        const uint32_t t0 = (uint32_t)(esp - 0x8u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 46f1e3 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 46f1e4 mov ebp, dword ptr [4*eax + 0x1de9600] */
        ebp = rd32(g + (uint32_t)(4*eax + 0x1de9600u));
        /* 46f1eb mov eax, dword ptr [ebp + 0xbc] */
        eax = rd32((gp(g, ebp) + 0xbc));
        /* 46f1f1 movsx ecx, byte ptr [ebp + 0x1] */
        ecx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(ebp + 0x1u)];
        /* 46f1f5 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 46f1f6 mov esi, dword ptr [eax + 0x4] */
        esi = rd32((gp(g, eax) + 0x4));
        /* 46f1f9 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 46f1fa mov dword ptr [esp + 0x10], ecx */
        wr32((gp(g, esp) + 0x10), ecx);
        /* 46f1fe test esi, esi */
        const uint32_t t5 = (esi & esi);
        /* 46f200 je 0x46f25d */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46f25d;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46f202;
        L_46f25d: COVX(0x46f25d);
        /* 46f25d mov eax, dword ptr [ebp + 0xbc] */
        eax = rd32((gp(g, ebp) + 0xbc));
        /* 46f263 mov esi, dword ptr [eax + 0x10] */
        esi = rd32((gp(g, eax) + 0x10));
        /* 46f266 test esi, esi */
        const uint32_t t6 = (esi & esi);
        /* 46f268 je 0x46f2c5 */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_46f2c5;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_46f26a;
        L_46f202: COVX(0x46f202);
        /* 46f202 cmp dword ptr [eax + 0xc], 0x0 */
        const uint32_t t7 = rd32((gp(g, eax) + 0xc));
        const uint32_t t8 = 0x0u;
        /* 46f206 je 0x46f22c */
        if (t7 == t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_46f22c;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_46f208;
        L_46f2c5: COVX(0x46f2c5);
        /* 46f2c5 cmp byte ptr [ebp + 0x1], 0x5 */
        const uint32_t t9 = (uint32_t)g[(uint32_t)(ebp + 0x1u)];
        const uint32_t t10 = 0x5u;
        /* 46f2c9 je 0x46f399 */
        if ((uint8_t)t9 == (uint8_t)t10) {
        fl_z = (uint8_t)t9 == (uint8_t)t10; fl_s = ((int8_t)(uint8_t)(t9 - t10) < 0);
        goto L_46f399;
        }
        fl_z = (uint8_t)t9 == (uint8_t)t10; fl_s = ((int8_t)(uint8_t)(t9 - t10) < 0);
        goto L_46f2cf;
        L_46f26a: COVX(0x46f26a);
        /* 46f26a cmp dword ptr [eax + 0x18], 0x0 */
        const uint32_t t11 = rd32((gp(g, eax) + 0x18));
        const uint32_t t12 = 0x0u;
        /* 46f26e je 0x46f294 */
        if (t11 == t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46f294;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46f270;
        L_46f22c: COVX(0x46f22c);
        /* 46f22c cmp dword ptr [eax + 0x8], 0x0 */
        const uint32_t t13 = rd32((gp(g, eax) + 0x8));
        const uint32_t t14 = 0x0u;
        /* 46f230 je 0x46f24a */
        if (t13 == t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_46f24a;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_46f232;
        L_46f208: COVX(0x46f208);
        /* 46f208 fld dword ptr [0x1deb070] */
        const double t15 = (double)ldf(g + (uint32_t)(0x1deb070u));
        /* 46f20e mov esi, dword ptr [eax + 0xc] */
        esi = rd32((gp(g, eax) + 0xc));
        /* 46f211 mov edi, dword ptr [eax + 0x4] */
        edi = rd32((gp(g, eax) + 0x4));
        /* 46f214 push 0x1 */
        const uint32_t t16 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 46f216 push 0x42e660 */
        const uint32_t t17 = 0x42e660u;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 46f21b push ecx */
        const uint32_t t18 = ecx;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 46f21c mov ecx, dword ptr [eax + 0x8] */
        ecx = rd32((gp(g, eax) + 0x8));
        /* 46f21f fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t15);
        /* 46f222 call 0x7847d0 */
        CALL(sub_7847d0, 0x7847d0u, 0x46f227u, 0, 0);
        /* 46f227 add esp, 0xc */
        const uint32_t t19 = (uint32_t)(esp + 0xcu);
        esp = t19;
        /* 46f22a jmp 0x46f25d */
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_46f25d;
        L_46f399: COVX(0x46f399);
        /* 46f399 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 46f39d cmp eax, 0x5 */
        const uint32_t t20 = eax;
        const uint32_t t21 = 0x5u;
        /* 46f3a0 ja 0x46f49b */
        if (t20 > t21) {
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_46f49b;
        }
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_46f3a6;
        L_46f2cf: COVX(0x46f2cf);
        /* 46f2cf mov eax, dword ptr [ebp + 0xbc] */
        eax = rd32((gp(g, ebp) + 0xbc));
        /* 46f2d5 mov ecx, dword ptr [eax + 0x1c] */
        ecx = rd32((gp(g, eax) + 0x1c));
        /* 46f2d8 test ecx, ecx */
        const uint32_t t22 = (ecx & ecx);
        /* 46f2da je 0x46f32f */
        if (t22 == 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_46f32f;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_46f2dc;
        L_46f294: COVX(0x46f294);
        /* 46f294 cmp dword ptr [eax + 0x14], 0x0 */
        const uint32_t t23 = rd32((gp(g, eax) + 0x14));
        const uint32_t t24 = 0x0u;
        /* 46f298 je 0x46f2b2 */
        if (t23 == t24) {
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_46f2b2;
        }
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_46f29a;
        L_46f270: COVX(0x46f270);
        /* 46f270 fld dword ptr [0x1deb070] */
        const double t25 = (double)ldf(g + (uint32_t)(0x1deb070u));
        /* 46f276 mov esi, dword ptr [eax + 0x18] */
        esi = rd32((gp(g, eax) + 0x18));
        /* 46f279 mov edi, dword ptr [eax + 0x10] */
        edi = rd32((gp(g, eax) + 0x10));
        /* 46f27c push 0x1 */
        const uint32_t t26 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t26);
        /* 46f27e push 0x42e660 */
        const uint32_t t27 = 0x42e660u;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 46f283 push ecx */
        const uint32_t t28 = ecx;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 46f284 mov ecx, dword ptr [eax + 0x14] */
        ecx = rd32((gp(g, eax) + 0x14));
        /* 46f287 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t25);
        /* 46f28a call 0x7847d0 */
        CALL(sub_7847d0, 0x7847d0u, 0x46f28fu, 0, 0);
        /* 46f28f add esp, 0xc */
        const uint32_t t29 = (uint32_t)(esp + 0xcu);
        esp = t29;
        /* 46f292 jmp 0x46f2c5 */
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_46f2c5;
        L_46f24a: COVX(0x46f24a);
        /* 46f24a call 0x42d340 */
        CALL(sub_42d340, 0x42d340u, 0x46f24fu, 0, 0);
        /* 46f24f push 0x42d650 */
        const uint32_t t30 = 0x42d650u;
        esp -= 4; wr32(gp(g, esp), t30);
        /* 46f254 push esi */
        const uint32_t t31 = esi;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 46f255 call 0x42eb30 */
        CALL(sub_42eb30, 0x42eb30u, 0x46f25au, 0, 0);
        goto L_46f25a;
        L_46f232: COVX(0x46f232);
        /* 46f232 fld dword ptr [0x1deb070] */
        const double t32 = (double)ldf(g + (uint32_t)(0x1deb070u));
        /* 46f238 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 46f23b push ecx */
        const uint32_t t33 = ecx;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 46f23c mov ecx, dword ptr [eax + 0x8] */
        ecx = rd32((gp(g, eax) + 0x8));
        /* 46f23f fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t32);
        /* 46f242 push edx */
        const uint32_t t34 = edx;
        esp -= 4; wr32(gp(g, esp), t34);
        /* 46f243 call 0x780870 */
        CALL(sub_780870, 0x780870u, 0x46f248u, 0, 0);
        /* 46f248 jmp 0x46f25a */
        goto L_46f25a;
        L_46f49b: COVX(0x46f49b);
        /* 46f49b pop edi */
        const uint32_t t35 = rd32(gp(g, esp));
        esp += 4;
        edi = t35;
        /* 46f49c pop esi */
        const uint32_t t36 = rd32(gp(g, esp));
        esp += 4;
        esi = t36;
        /* 46f49d pop ebp */
        const uint32_t t37 = rd32(gp(g, esp));
        esp += 4;
        ebp = t37;
        /* 46f49e add esp, 0x8 */
        const uint32_t t38 = (uint32_t)(esp + 0x8u);
        esp = t38;
        /* 46f4a1 ret  */
        esp += 4;
        goto out;
        L_46f3a6: COVX(0x46f3a6);
        /* 46f3a6 jmp dword ptr [4*eax + 0x46f4a4] */
        switch (eax) {
        case 0u:
        goto L_46f3ad;
        case 1u:
        goto L_46f3e3;
        case 2u:
        goto L_46f46d;
        case 3u:
        goto L_46f49b;
        case 4u:
        goto L_46f419;
        case 5u:
        goto L_46f44e;
        default: __builtin_unreachable();
        }
        L_46f32f: COVX(0x46f32f);
        /* 46f32f cmp byte ptr [ebp + 0x1], 0x5 */
        const uint32_t t39 = (uint32_t)g[(uint32_t)(ebp + 0x1u)];
        const uint32_t t40 = 0x5u;
        /* 46f333 je 0x46f399 */
        if ((uint8_t)t39 == (uint8_t)t40) {
        fl_z = (uint8_t)t39 == (uint8_t)t40; fl_s = ((int8_t)(uint8_t)(t39 - t40) < 0);
        goto L_46f399;
        }
        fl_z = (uint8_t)t39 == (uint8_t)t40; fl_s = ((int8_t)(uint8_t)(t39 - t40) < 0);
        goto L_46f335;
        L_46f2dc: COVX(0x46f2dc);
        /* 46f2dc cmp dword ptr [eax + 0x24], 0x0 */
        const uint32_t t41 = rd32((gp(g, eax) + 0x24));
        const uint32_t t42 = 0x0u;
        /* 46f2e0 je 0x46f306 */
        if (t41 == t42) {
        fl_z = (uint32_t)t41 == (uint32_t)t42; fl_s = ((int32_t)(uint32_t)(t41 - t42) < 0);
        goto L_46f306;
        }
        fl_z = (uint32_t)t41 == (uint32_t)t42; fl_s = ((int32_t)(uint32_t)(t41 - t42) < 0);
        goto L_46f2e2;
        L_46f2b2: COVX(0x46f2b2);
        /* 46f2b2 call 0x42d340 */
        CALL(sub_42d340, 0x42d340u, 0x46f2b7u, 0, 0);
        /* 46f2b7 push 0x42d650 */
        const uint32_t t43 = 0x42d650u;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 46f2bc push esi */
        const uint32_t t44 = esi;
        esp -= 4; wr32(gp(g, esp), t44);
        /* 46f2bd call 0x42eb30 */
        CALL(sub_42eb30, 0x42eb30u, 0x46f2c2u, 0, 0);
        goto L_46f2c2;
        L_46f29a: COVX(0x46f29a);
        /* 46f29a fld dword ptr [0x1deb070] */
        const double t45 = (double)ldf(g + (uint32_t)(0x1deb070u));
        /* 46f2a0 push ecx */
        const uint32_t t46 = ecx;
        esp -= 4; wr32(gp(g, esp), t46);
        /* 46f2a1 mov ecx, dword ptr [eax + 0x10] */
        ecx = rd32((gp(g, eax) + 0x10));
        /* 46f2a4 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t45);
        /* 46f2a7 push ecx */
        const uint32_t t47 = ecx;
        esp -= 4; wr32(gp(g, esp), t47);
        /* 46f2a8 mov ecx, dword ptr [eax + 0x14] */
        ecx = rd32((gp(g, eax) + 0x14));
        /* 46f2ab call 0x780870 */
        CALL(sub_780870, 0x780870u, 0x46f2b0u, 0, 0);
        /* 46f2b0 jmp 0x46f2c2 */
        goto L_46f2c2;
        L_46f25a: COVX(0x46f25a);
        /* 46f25a add esp, 0x8 */
        const uint32_t t48 = (uint32_t)(esp + 0x8u);
        esp = t48;
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_46f25d;
        L_46f3ad: COVX(0x46f3ad);
        /* 46f3ad mov ecx, dword ptr [0x1de96cc] */
        ecx = rd32(g + (uint32_t)(0x1de96ccu));
        /* 46f3b3 mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 46f3b6 and dword ptr [eax], -0x9 */
        const uint32_t t49 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t49);
        /* 46f3b9 mov edx, dword ptr [0x1de96d4] */
        edx = rd32(g + (uint32_t)(0x1de96d4u));
        /* 46f3bf mov eax, dword ptr [edx + 0x2c] */
        eax = rd32((gp(g, edx) + 0x2c));
        /* 46f3c2 and dword ptr [eax], -0x9 */
        const uint32_t t50 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t50);
        /* 46f3c5 mov eax, dword ptr [0x1de96dc] */
        eax = rd32(g + (uint32_t)(0x1de96dcu));
        /* 46f3ca mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 46f3cd and dword ptr [eax], -0x9 */
        const uint32_t t51 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t51);
        /* 46f3d0 mov ecx, dword ptr [0x1de96e4] */
        ecx = rd32(g + (uint32_t)(0x1de96e4u));
        /* 46f3d6 mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 46f3d9 and dword ptr [eax], -0x9 */
        const uint32_t t52 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t52);
        /* 46f3dc pop edi */
        const uint32_t t53 = rd32(gp(g, esp));
        esp += 4;
        edi = t53;
        /* 46f3dd pop esi */
        const uint32_t t54 = rd32(gp(g, esp));
        esp += 4;
        esi = t54;
        /* 46f3de pop ebp */
        const uint32_t t55 = rd32(gp(g, esp));
        esp += 4;
        ebp = t55;
        /* 46f3df add esp, 0x8 */
        const uint32_t t56 = (uint32_t)(esp + 0x8u);
        esp = t56;
        /* 46f3e2 ret  */
        esp += 4;
        goto out;
        L_46f3e3: COVX(0x46f3e3);
        /* 46f3e3 mov edx, dword ptr [0x1de98d4] */
        edx = rd32(g + (uint32_t)(0x1de98d4u));
        /* 46f3e9 mov eax, dword ptr [edx + 0x2c] */
        eax = rd32((gp(g, edx) + 0x2c));
        /* 46f3ec and dword ptr [eax], -0x9 */
        const uint32_t t57 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t57);
        /* 46f3ef mov eax, dword ptr [0x1de98dc] */
        eax = rd32(g + (uint32_t)(0x1de98dcu));
        /* 46f3f4 mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 46f3f7 and dword ptr [eax], -0x9 */
        const uint32_t t58 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t58);
        /* 46f3fa mov ecx, dword ptr [0x1de98e4] */
        ecx = rd32(g + (uint32_t)(0x1de98e4u));
        /* 46f400 mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 46f403 and dword ptr [eax], -0x9 */
        const uint32_t t59 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t59);
        /* 46f406 mov edx, dword ptr [0x1de98ec] */
        edx = rd32(g + (uint32_t)(0x1de98ecu));
        /* 46f40c mov eax, dword ptr [edx + 0x2c] */
        eax = rd32((gp(g, edx) + 0x2c));
        /* 46f40f and dword ptr [eax], -0x9 */
        const uint32_t t60 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t60);
        /* 46f412 pop edi */
        const uint32_t t61 = rd32(gp(g, esp));
        esp += 4;
        edi = t61;
        /* 46f413 pop esi */
        const uint32_t t62 = rd32(gp(g, esp));
        esp += 4;
        esi = t62;
        /* 46f414 pop ebp */
        const uint32_t t63 = rd32(gp(g, esp));
        esp += 4;
        ebp = t63;
        /* 46f415 add esp, 0x8 */
        const uint32_t t64 = (uint32_t)(esp + 0x8u);
        esp = t64;
        /* 46f418 ret  */
        esp += 4;
        goto out;
        L_46f46d: COVX(0x46f46d);
        /* 46f46d mov eax, dword ptr [0x1de9d24] */
        eax = rd32(g + (uint32_t)(0x1de9d24u));
        /* 46f472 mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 46f475 and dword ptr [eax], -0x9 */
        const uint32_t t65 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t65);
        /* 46f478 mov ecx, dword ptr [0x1de9d2c] */
        ecx = rd32(g + (uint32_t)(0x1de9d2cu));
        /* 46f47e mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 46f481 and dword ptr [eax], -0x9 */
        const uint32_t t66 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t66);
        /* 46f484 mov edx, dword ptr [0x1de9d34] */
        edx = rd32(g + (uint32_t)(0x1de9d34u));
        /* 46f48a mov eax, dword ptr [edx + 0x2c] */
        eax = rd32((gp(g, edx) + 0x2c));
        /* 46f48d and dword ptr [eax], -0x9 */
        const uint32_t t67 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t67);
        /* 46f490 mov eax, dword ptr [0x1de9d3c] */
        eax = rd32(g + (uint32_t)(0x1de9d3cu));
        /* 46f495 mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 46f498 and dword ptr [eax], -0x9 */
        const uint32_t t68 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t68);
        fl_z = t68 == 0; fl_s = ((int32_t)t68 < 0);
        goto L_46f49b;
        L_46f419: COVX(0x46f419);
        /* 46f419 mov eax, dword ptr [0x1de9b04] */
        eax = rd32(g + (uint32_t)(0x1de9b04u));
        /* 46f41e mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 46f421 and dword ptr [eax], -0x9 */
        const uint32_t t69 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t69);
        /* 46f424 mov ecx, dword ptr [0x1de9b0c] */
        ecx = rd32(g + (uint32_t)(0x1de9b0cu));
        /* 46f42a mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 46f42d and dword ptr [eax], -0x9 */
        const uint32_t t70 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t70);
        /* 46f430 mov edx, dword ptr [0x1de9b14] */
        edx = rd32(g + (uint32_t)(0x1de9b14u));
        /* 46f436 mov eax, dword ptr [edx + 0x2c] */
        eax = rd32((gp(g, edx) + 0x2c));
        /* 46f439 and dword ptr [eax], -0x9 */
        const uint32_t t71 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t71);
        /* 46f43c mov eax, dword ptr [0x1de9b1c] */
        eax = rd32(g + (uint32_t)(0x1de9b1cu));
        /* 46f441 mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 46f444 and dword ptr [eax], -0x9 */
        const uint32_t t72 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t72);
        /* 46f447 pop edi */
        const uint32_t t73 = rd32(gp(g, esp));
        esp += 4;
        edi = t73;
        /* 46f448 pop esi */
        const uint32_t t74 = rd32(gp(g, esp));
        esp += 4;
        esi = t74;
        /* 46f449 pop ebp */
        const uint32_t t75 = rd32(gp(g, esp));
        esp += 4;
        ebp = t75;
        /* 46f44a add esp, 0x8 */
        const uint32_t t76 = (uint32_t)(esp + 0x8u);
        esp = t76;
        /* 46f44d ret  */
        esp += 4;
        goto out;
        L_46f44e: COVX(0x46f44e);
        /* 46f44e mov ecx, dword ptr [0x1de9bf4] */
        ecx = rd32(g + (uint32_t)(0x1de9bf4u));
        /* 46f454 mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 46f457 and dword ptr [eax], -0x9 */
        const uint32_t t77 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t77);
        /* 46f45a mov edx, dword ptr [0x1de9bfc] */
        edx = rd32(g + (uint32_t)(0x1de9bfcu));
        /* 46f460 mov eax, dword ptr [edx + 0x2c] */
        eax = rd32((gp(g, edx) + 0x2c));
        /* 46f463 and dword ptr [eax], -0x9 */
        const uint32_t t78 = (uint32_t)(rd32(gp(g, eax)) & 0xfffffff7u);
        wr32(gp(g, eax), t78);
        /* 46f466 pop edi */
        const uint32_t t79 = rd32(gp(g, esp));
        esp += 4;
        edi = t79;
        /* 46f467 pop esi */
        const uint32_t t80 = rd32(gp(g, esp));
        esp += 4;
        esi = t80;
        /* 46f468 pop ebp */
        const uint32_t t81 = rd32(gp(g, esp));
        esp += 4;
        ebp = t81;
        /* 46f469 add esp, 0x8 */
        const uint32_t t82 = (uint32_t)(esp + 0x8u);
        esp = t82;
        /* 46f46c ret  */
        esp += 4;
        goto out;
        L_46f335: COVX(0x46f335);
        /* 46f335 mov eax, dword ptr [ebp + 0xbc] */
        eax = rd32((gp(g, ebp) + 0xbc));
        /* 46f33b mov ecx, dword ptr [eax + 0x28] */
        ecx = rd32((gp(g, eax) + 0x28));
        /* 46f33e test ecx, ecx */
        const uint32_t t83 = (ecx & ecx);
        /* 46f340 je 0x46f399 */
        if (t83 == 0) {
        fl_z = t83 == 0; fl_s = ((int32_t)t83 < 0);
        goto L_46f399;
        }
        fl_z = t83 == 0; fl_s = ((int32_t)t83 < 0);
        goto L_46f342;
        L_46f306: COVX(0x46f306);
        /* 46f306 cmp dword ptr [eax + 0x20], 0x0 */
        const uint32_t t84 = rd32((gp(g, eax) + 0x20));
        const uint32_t t85 = 0x0u;
        /* 46f30a push ecx */
        const uint32_t t86 = ecx;
        esp -= 4; wr32(gp(g, esp), t86);
        /* 46f30b je 0x46f327 */
        if (t84 == t85) {
        fl_z = (uint32_t)t84 == (uint32_t)t85; fl_s = ((int32_t)(uint32_t)(t84 - t85) < 0);
        goto L_46f327;
        }
        fl_z = (uint32_t)t84 == (uint32_t)t85; fl_s = ((int32_t)(uint32_t)(t84 - t85) < 0);
        goto L_46f30d;
        L_46f2e2: COVX(0x46f2e2);
        /* 46f2e2 fld dword ptr [0x1deb070] */
        const double t87 = (double)ldf(g + (uint32_t)(0x1deb070u));
        /* 46f2e8 mov esi, dword ptr [eax + 0x24] */
        esi = rd32((gp(g, eax) + 0x24));
        /* 46f2eb mov edi, dword ptr [eax + 0x1c] */
        edi = rd32((gp(g, eax) + 0x1c));
        /* 46f2ee push 0x1 */
        const uint32_t t88 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t88);
        /* 46f2f0 push 0x42e660 */
        const uint32_t t89 = 0x42e660u;
        esp -= 4; wr32(gp(g, esp), t89);
        /* 46f2f5 push ecx */
        const uint32_t t90 = ecx;
        esp -= 4; wr32(gp(g, esp), t90);
        /* 46f2f6 mov ecx, dword ptr [eax + 0x20] */
        ecx = rd32((gp(g, eax) + 0x20));
        /* 46f2f9 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t87);
        /* 46f2fc call 0x7847d0 */
        CALL(sub_7847d0, 0x7847d0u, 0x46f301u, 0, 0);
        /* 46f301 add esp, 0xc */
        const uint32_t t91 = (uint32_t)(esp + 0xcu);
        esp = t91;
        /* 46f304 jmp 0x46f32f */
        fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
        goto L_46f32f;
        L_46f2c2: COVX(0x46f2c2);
        /* 46f2c2 add esp, 0x8 */
        const uint32_t t92 = (uint32_t)(esp + 0x8u);
        esp = t92;
        fl_z = t92 == 0; fl_s = ((int32_t)t92 < 0);
        goto L_46f2c5;
        L_46f342: COVX(0x46f342);
        /* 46f342 cmp dword ptr [eax + 0x30], 0x0 */
        const uint32_t t93 = rd32((gp(g, eax) + 0x30));
        const uint32_t t94 = 0x0u;
        /* 46f346 je 0x46f36e */
        if (t93 == t94) {
        fl_z = (uint32_t)t93 == (uint32_t)t94; fl_s = ((int32_t)(uint32_t)(t93 - t94) < 0);
        goto L_46f36e;
        }
        fl_z = (uint32_t)t93 == (uint32_t)t94; fl_s = ((int32_t)(uint32_t)(t93 - t94) < 0);
        goto L_46f348;
        L_46f327: COVX(0x46f327);
        /* 46f327 call 0x42e730 */
        CALL(sub_42e730, 0x42e730u, 0x46f32cu, 0, 0);
        /* 46f32c add esp, 0x4 */
        const uint32_t t95 = (uint32_t)(esp + 0x4u);
        esp = t95;
        fl_z = t95 == 0; fl_s = ((int32_t)t95 < 0);
        goto L_46f32f;
        L_46f30d: COVX(0x46f30d);
        /* 46f30d fld dword ptr [0x1deb070] */
        const double t96 = (double)ldf(g + (uint32_t)(0x1deb070u));
        /* 46f313 mov edx, dword ptr [eax + 0x1c] */
        edx = rd32((gp(g, eax) + 0x1c));
        /* 46f316 mov ecx, dword ptr [eax + 0x20] */
        ecx = rd32((gp(g, eax) + 0x20));
        /* 46f319 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t96);
        /* 46f31c push edx */
        const uint32_t t97 = edx;
        esp -= 4; wr32(gp(g, esp), t97);
        /* 46f31d call 0x780870 */
        CALL(sub_780870, 0x780870u, 0x46f322u, 0, 0);
        /* 46f322 add esp, 0x8 */
        const uint32_t t98 = (uint32_t)(esp + 0x8u);
        esp = t98;
        /* 46f325 jmp 0x46f32f */
        fl_z = t98 == 0; fl_s = ((int32_t)t98 < 0);
        goto L_46f32f;
        L_46f36e: COVX(0x46f36e);
        /* 46f36e cmp dword ptr [eax + 0x2c], 0x0 */
        const uint32_t t99 = rd32((gp(g, eax) + 0x2c));
        const uint32_t t100 = 0x0u;
        /* 46f372 push ecx */
        const uint32_t t101 = ecx;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 46f373 je 0x46f391 */
        if (t99 == t100) {
        fl_z = (uint32_t)t99 == (uint32_t)t100; fl_s = ((int32_t)(uint32_t)(t99 - t100) < 0);
        goto L_46f391;
        }
        fl_z = (uint32_t)t99 == (uint32_t)t100; fl_s = ((int32_t)(uint32_t)(t99 - t100) < 0);
        goto L_46f375;
        L_46f348: COVX(0x46f348);
        /* 46f348 fld dword ptr [0x1deb070] */
        const double t102 = (double)ldf(g + (uint32_t)(0x1deb070u));
        /* 46f34e push 0x1 */
        const uint32_t t103 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t103);
        /* 46f350 mov ebp, eax */
        ebp = eax;
        /* 46f352 mov esi, dword ptr [ebp + 0x30] */
        esi = rd32((gp(g, ebp) + 0x30));
        /* 46f355 mov edi, dword ptr [ebp + 0x28] */
        edi = rd32((gp(g, ebp) + 0x28));
        /* 46f358 push 0x42e660 */
        const uint32_t t104 = 0x42e660u;
        esp -= 4; wr32(gp(g, esp), t104);
        /* 46f35d push ecx */
        const uint32_t t105 = ecx;
        esp -= 4; wr32(gp(g, esp), t105);
        /* 46f35e mov ecx, dword ptr [ebp + 0x2c] */
        ecx = rd32((gp(g, ebp) + 0x2c));
        /* 46f361 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t102);
        /* 46f364 call 0x7847d0 */
        CALL(sub_7847d0, 0x7847d0u, 0x46f369u, 0, 0);
        /* 46f369 add esp, 0xc */
        const uint32_t t106 = (uint32_t)(esp + 0xcu);
        esp = t106;
        /* 46f36c jmp 0x46f399 */
        fl_z = t106 == 0; fl_s = ((int32_t)t106 < 0);
        goto L_46f399;
        L_46f391: COVX(0x46f391);
        /* 46f391 call 0x42e730 */
        CALL(sub_42e730, 0x42e730u, 0x46f396u, 0, 0);
        /* 46f396 add esp, 0x4 */
        const uint32_t t107 = (uint32_t)(esp + 0x4u);
        esp = t107;
        fl_z = t107 == 0; fl_s = ((int32_t)t107 < 0);
        goto L_46f399;
        L_46f375: COVX(0x46f375);
        /* 46f375 fld dword ptr [0x1deb070] */
        const double t108 = (double)ldf(g + (uint32_t)(0x1deb070u));
        /* 46f37b mov ebp, eax */
        ebp = eax;
        /* 46f37d mov eax, dword ptr [ebp + 0x28] */
        eax = rd32((gp(g, ebp) + 0x28));
        /* 46f380 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t108);
        /* 46f383 mov ecx, dword ptr [ebp + 0x2c] */
        ecx = rd32((gp(g, ebp) + 0x2c));
        /* 46f386 push eax */
        const uint32_t t109 = eax;
        esp -= 4; wr32(gp(g, esp), t109);
        /* 46f387 call 0x780870 */
        CALL(sub_780870, 0x780870u, 0x46f38cu, 0, 0);
        /* 46f38c add esp, 0x8 */
        const uint32_t t110 = (uint32_t)(esp + 0x8u);
        esp = t110;
        /* 46f38f jmp 0x46f399 */
        fl_z = t110 == 0; fl_s = ((int32_t)t110 < 0);
        goto L_46f399;
    
out:
    X86C_EPILOGUE
}
void *sub_46f1e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x46F1E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_46f1e0(s, g, SELF, 1); else body_46f1e0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_7983f0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_7983f0: COVX(0x7983f0);
        /* 7983f0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 7983f1 mov ebp, esp */
        ebp = esp;
        /* 7983f3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 7983f6 sub esp, 0x1c */
        const uint32_t t2 = (uint32_t)(esp - 0x1cu);
        const uint32_t t3 = esp;
        esp = t2;
        /* 7983f9 mov eax, dword ptr [0x1dd92a0] */
        eax = rd32(g + (uint32_t)(0x1dd92a0u));
        /* 7983fe push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 7983ff push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 798400 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 798401 mov edi, dword ptr [4*eax + 0x1dd92b0] */
        edi = rd32(g + (uint32_t)(4*eax + 0x1dd92b0u));
        /* 798408 mov ecx, dword ptr [edi + 0x18] */
        ecx = rd32((gp(g, edi) + 0x18));
        /* 79840b mov edx, dword ptr [edi + 0x1c] */
        edx = rd32((gp(g, edi) + 0x1c));
        /* 79840e mov eax, dword ptr [edi + 0x20] */
        eax = rd32((gp(g, edi) + 0x20));
        /* 798411 lea esi, [esp + 0x1c] */
        esi = (uint32_t)(esp + 0x1cu);
        /* 798415 mov dword ptr [esp + 0xc], edi */
        wr32((gp(g, esp) + 0xc), edi);
        /* 798419 mov dword ptr [esp + 0x1c], ecx */
        wr32((gp(g, esp) + 0x1c), ecx);
        /* 79841d mov dword ptr [esp + 0x20], edx */
        wr32((gp(g, esp) + 0x20), edx);
        /* 798421 mov dword ptr [esp + 0x24], eax */
        wr32((gp(g, esp) + 0x24), eax);
        /* 798425 call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x79842au, 0, 1);
        /* 79842a fstp st(0) */
        /* 79842c mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 79842f fld dword ptr [eax] */
        const double t7 = (double)ldf(gp(g, eax));
        /* 798431 lea esi, [esp + 0x10] */
        esi = (uint32_t)(esp + 0x10u);
        /* 798435 fsub dword ptr [edi] */
        const double t8 = R(t7 - (double)ldf(gp(g, edi)));
        /* 798437 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t8);
        /* 79843b fld dword ptr [eax + 0x4] */
        const double t9 = (double)ldf((gp(g, eax) + 0x4));
        /* 79843e fsub dword ptr [edi + 0x4] */
        const double t10 = R(t9 - (double)ldf((gp(g, edi) + 0x4)));
        /* 798441 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t10);
        /* 798445 fld dword ptr [eax + 0x8] */
        const double t11 = (double)ldf((gp(g, eax) + 0x8));
        /* 798448 fsub dword ptr [edi + 0x8] */
        const double t12 = R(t11 - (double)ldf((gp(g, edi) + 0x8)));
        /* 79844b fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t12);
        /* 79844f call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x798454u, 0, 1);
        /* 798454 xor ebx, ebx */
        ebx = 0u;
        /* 798456 fstp st(0) */
        /* 798458 lea esi, [esp + 0x1c] */
        esi = (uint32_t)(esp + 0x1cu);
        /* 79845c lea edi, [esp + 0x10] */
        edi = (uint32_t)(esp + 0x10u);
        /* 798460 call 0x4469e0 */
        CALL(sub_4469e0, 0x4469e0u, 0x798465u, 0, 0);
        /* 798465 cmp eax, 0x238e */
        const uint32_t t13 = eax;
        const uint32_t t14 = 0x238eu;
        /* 79846a jge 0x798475 */
        if ((int32_t)t13 >= (int32_t)t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_798475;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_79846c;
        L_798475: COVX(0x798475);
        /* 798475 mov ecx, dword ptr [esp + 0xc] */
        ecx = rd32((gp(g, esp) + 0xc));
        /* 798479 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 79847c fld dword ptr [eax] */
        const double t15 = (double)ldf(gp(g, eax));
        /* 79847e fsub dword ptr [ecx] */
        const double t16 = R(t15 - (double)ldf(gp(g, ecx)));
        /* 798480 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t16);
        /* 798484 fld dword ptr [eax + 0x4] */
        const double t17 = (double)ldf((gp(g, eax) + 0x4));
        /* 798487 fsub dword ptr [ecx + 0x4] */
        const double t18 = R(t17 - (double)ldf((gp(g, ecx) + 0x4)));
        /* 79848a fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t18);
        /* 79848e fld dword ptr [eax + 0x8] */
        const double t19 = (double)ldf((gp(g, eax) + 0x8));
        /* 798491 fsub dword ptr [ecx + 0x8] */
        const double t20 = R(t19 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 798494 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t20);
        /* 798498 fld dword ptr [esp + 0x10] */
        const double t21 = (double)ldf((gp(g, esp) + 0x10));
        /* 79849c fld dword ptr [esp + 0x14] */
        const double t22 = (double)ldf((gp(g, esp) + 0x14));
        /* 7984a0 fld dword ptr [esp + 0x18] */
        const double t23 = (double)ldf((gp(g, esp) + 0x18));
        /* 7984a4 fld dword ptr [ebp + 0xc] */
        const double t24 = (double)ldf((gp(g, ebp) + 0xc));
        /* 7984a7 fld st(2) */
        /* 7984a9 fmulp st(3), st */
        const double t25 = R(t22 * t22);
        /* 7984ab fxch st(2) */
        /* 7984ad fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t25);
        /* 7984b1 fld dword ptr [esp + 0xc] */
        const double t26 = (double)ldf((gp(g, esp) + 0xc));
        /* 7984b5 fld st(3) */
        /* 7984b7 fmulp st(4), st */
        const double t27 = R(t21 * t21);
        /* 7984b9 fxch st(3) */
        /* 7984bb fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t27);
        /* 7984bf fld dword ptr [esp + 0xc] */
        const double t28 = (double)ldf((gp(g, esp) + 0xc));
        /* 7984c3 faddp st(3), st */
        const double t29 = R(t26 + t28);
        /* 7984c5 fmul st(0), st */
        const double t30 = R(t23 * t23);
        /* 7984c7 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t30);
        /* 7984cb fld dword ptr [esp + 0xc] */
        const double t31 = (double)ldf((gp(g, esp) + 0xc));
        /* 7984cf faddp st(2), st */
        const double t32 = R(t29 + t31);
        /* 7984d1 fxch st(1) */
        /* 7984d3 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t32);
        /* 7984d7 fld st(0) */
        /* 7984d9 fmulp st(1), st */
        const double t33 = R(t24 * t24);
        /* 7984db fadd dword ptr [esp + 0xc] */
        const double t34 = R(t33 + (double)ldf((gp(g, esp) + 0xc)));
        /* 7984df fcomp qword ptr [0x904ff0] */
        const unsigned t35 = cmpcc(t34, ldd(g + (uint32_t)(0x904ff0u)));
        /* 7984e5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t35, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 7984e7 test ah, 0x5 */
        /* 7984ea jnp 0x79846c */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_79846c;
        }
        goto L_7984ec;
        L_79846c: COVX(0x79846c);
        /* 79846c xor eax, eax */
        eax = 0u;
        /* 79846e pop edi */
        const uint32_t t36 = rd32(gp(g, esp));
        esp += 4;
        edi = t36;
        /* 79846f pop esi */
        const uint32_t t37 = rd32(gp(g, esp));
        esp += 4;
        esi = t37;
        /* 798470 pop ebx */
        const uint32_t t38 = rd32(gp(g, esp));
        esp += 4;
        ebx = t38;
        /* 798471 mov esp, ebp */
        esp = ebp;
        /* 798473 pop ebp */
        const uint32_t t39 = rd32(gp(g, esp));
        esp += 4;
        ebp = t39;
        /* 798474 ret  */
        esp += 4;
        goto out;
        L_7984ec: COVX(0x7984ec);
        /* 7984ec pop edi */
        const uint32_t t40 = rd32(gp(g, esp));
        esp += 4;
        edi = t40;
        /* 7984ed pop esi */
        const uint32_t t41 = rd32(gp(g, esp));
        esp += 4;
        esi = t41;
        /* 7984ee mov eax, 0x1 */
        eax = 0x1u;
        /* 7984f3 pop ebx */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        ebx = t42;
        /* 7984f4 mov esp, ebp */
        esp = ebp;
        /* 7984f6 pop ebp */
        const uint32_t t43 = rd32(gp(g, esp));
        esp += 4;
        ebp = t43;
        /* 7984f7 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_7983f0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x7983F0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_7983f0(s, g, SELF, 1); else body_7983f0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_45f130(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_45f130: COVX(0x45f130);
        /* 45f130 sub esp, 0x20 */
        const uint32_t t0 = (uint32_t)(esp - 0x20u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 45f133 fld dword ptr [0x8af004] */
        const double t2 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 45f139 push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 45f13a push ebp */
        const uint32_t t4 = ebp;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 45f13b fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t2);
        /* 45f13f mov ebp, dword ptr [esp + 0x2c] */
        ebp = rd32((gp(g, esp) + 0x2c));
        /* 45f143 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t2);
        /* 45f147 mov edx, dword ptr [ebp + 0x14] */
        edx = rd32((gp(g, ebp) + 0x14));
        /* 45f14a mov ebx, eax */
        ebx = eax;
        /* 45f14c mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 45f14f push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 45f150 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 45f151 mov edi, ecx */
        edi = ecx;
        /* 45f153 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 45f156 mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 45f15a mov eax, 0x4000 */
        eax = 0x4000u;
        /* 45f15f mov dword ptr [esp + 0x1c], ecx */
        wr32((gp(g, esp) + 0x1c), ecx);
        /* 45f163 mov dword ptr [esp + 0x20], edx */
        wr32((gp(g, esp) + 0x20), edx);
        /* 45f167 test word ptr [edi + 0x4], ax */
        const uint32_t t7 = (rd16z((gp(g, edi) + 0x4)) & (eax & 0xFFFFu));
        /* 45f16b jne 0x45f4bc */
        if (t7 != 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_45f4bc;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_45f171;
        L_45f4bc: COVX(0x45f4bc);
        /* 45f4bc pop edi */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        edi = t8;
        /* 45f4bd pop esi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        esi = t9;
        /* 45f4be pop ebp */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        ebp = t10;
        /* 45f4bf pop ebx */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        ebx = t11;
        /* 45f4c0 add esp, 0x20 */
        const uint32_t t12 = (uint32_t)(esp + 0x20u);
        esp = t12;
        /* 45f4c3 ret  */
        esp += 4;
        goto out;
        L_45f171: COVX(0x45f171);
        /* 45f171 fld dword ptr [ebx + 0x138] */
        const double t13 = (double)ldf((gp(g, ebx) + 0x138));
        /* 45f177 lea esi, [esp + 0x18] */
        esi = (uint32_t)(esp + 0x18u);
        /* 45f17b fmul dword ptr [0x1de94a0] */
        const double t14 = R(t13 * (double)ldf(g + (uint32_t)(0x1de94a0u)));
        /* 45f181 fadd dword ptr [esp + 0x18] */
        const double t15 = R(t14 + (double)ldf((gp(g, esp) + 0x18)));
        /* 45f185 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t15);
        /* 45f189 fld dword ptr [ebx + 0x138] */
        const double t16 = (double)ldf((gp(g, ebx) + 0x138));
        /* 45f18f fmul dword ptr [0x1de94a4] */
        const double t17 = R(t16 * (double)ldf(g + (uint32_t)(0x1de94a4u)));
        /* 45f195 fadd dword ptr [esp + 0x1c] */
        const double t18 = R(t17 + (double)ldf((gp(g, esp) + 0x1c)));
        /* 45f199 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t18);
        /* 45f19d fld dword ptr [ebx + 0x138] */
        const double t19 = (double)ldf((gp(g, ebx) + 0x138));
        /* 45f1a3 fmul dword ptr [0x1de94a8] */
        const double t20 = R(t19 * (double)ldf(g + (uint32_t)(0x1de94a8u)));
        /* 45f1a9 fadd dword ptr [esp + 0x20] */
        const double t21 = R(t20 + (double)ldf((gp(g, esp) + 0x20)));
        /* 45f1ad fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t21);
        /* 45f1b1 call 0x468df0 */
        CALL(sub_468df0, 0x468df0u, 0x45f1b6u, 0, 0);
        /* 45f1b6 fld dword ptr [ebx + 0x114] */
        const double t22 = (double)ldf((gp(g, ebx) + 0x114));
        /* 45f1bc fmul dword ptr [ebx + 0x64] */
        const double t23 = R(t22 * (double)ldf((gp(g, ebx) + 0x64)));
        /* 45f1bf fadd dword ptr [esp + 0x18] */
        const double t24 = R(t23 + (double)ldf((gp(g, esp) + 0x18)));
        /* 45f1c3 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t24);
        /* 45f1c7 fld dword ptr [ebx + 0x118] */
        const double t25 = (double)ldf((gp(g, ebx) + 0x118));
        /* 45f1cd fmul dword ptr [ebx + 0x68] */
        const double t26 = R(t25 * (double)ldf((gp(g, ebx) + 0x68)));
        /* 45f1d0 fadd dword ptr [esp + 0x1c] */
        const double t27 = R(t26 + (double)ldf((gp(g, esp) + 0x1c)));
        /* 45f1d4 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t27);
        /* 45f1d8 fld dword ptr [ebx + 0x11c] */
        const double t28 = (double)ldf((gp(g, ebx) + 0x11c));
        /* 45f1de fmul dword ptr [ebx + 0x6c] */
        const double t29 = R(t28 * (double)ldf((gp(g, ebx) + 0x6c)));
        /* 45f1e1 fadd dword ptr [esp + 0x20] */
        const double t30 = R(t29 + (double)ldf((gp(g, esp) + 0x20)));
        /* 45f1e5 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t30);
        /* 45f1e9 fld dword ptr [0x8af004] */
        const double t31 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 45f1ef fcom dword ptr [ebx + 0x64] */
        const unsigned t32 = cmpcc(t31, (double)ldf((gp(g, ebx) + 0x64)));
        /* 45f1f2 fnstsw ax */
        ax_sw = X86C_FNSTSW(t32, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f1f4 fldz  */
        /* 45f1f6 test ah, 0x5 */
        /* 45f1f9 jp 0x45f20c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t31; x[0] = n0_; x[1] = n1_; }
        goto L_45f20c;
        }
        { const double n0_ = 0.0; const double n1_ = t31; x[0] = n0_; x[1] = n1_; }
        goto L_45f1fb;
        L_45f20c: COVX(0x45f20c);
        /* 45f20c fxch st(1) */
        /* 45f20e fcom dword ptr [ebx + 0x64] */
        const unsigned t33 = cmpcc(x[1], (double)ldf((gp(g, ebx) + 0x64)));
        /* 45f211 fnstsw ax */
        ax_sw = X86C_FNSTSW(t33, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f213 test ah, 0x41 */
        /* 45f216 jne 0x45f227 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f227;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f218;
        L_45f1fb: COVX(0x45f1fb);
        /* 45f1fb fld dword ptr [ebx + 0x108] */
        const double t34 = (double)ldf((gp(g, ebx) + 0x108));
        /* 45f201 fmul dword ptr [ebx + 0x40] */
        const double t35 = R(t34 * (double)ldf((gp(g, ebx) + 0x40)));
        /* 45f204 fadd st, st(1) */
        const double t36 = R(t35 + x[0]);
        /* 45f206 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t36);
        /* 45f20a jmp 0x45f229 */
        goto L_45f229;
        L_45f227: COVX(0x45f227);
        /* 45f227 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f229;
        L_45f218: COVX(0x45f218);
        /* 45f218 fld dword ptr [ebx + 0x108] */
        const double t37 = (double)ldf((gp(g, ebx) + 0x108));
        /* 45f21e fmul dword ptr [ebx + 0x40] */
        const double t38 = R(t37 * (double)ldf((gp(g, ebx) + 0x40)));
        /* 45f221 fsubr st, st(2) */
        const double t39 = R(x[1] - t38);
        /* 45f223 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t39);
        goto L_45f227;
        L_45f229: COVX(0x45f229);
        /* 45f229 fxch st(1) */
        /* 45f22b fcom dword ptr [ebx + 0x6c] */
        const unsigned t40 = cmpcc(x[1], (double)ldf((gp(g, ebx) + 0x6c)));
        /* 45f22e fnstsw ax */
        ax_sw = X86C_FNSTSW(t40, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f230 test ah, 0x5 */
        /* 45f233 jp 0x45f248 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f248;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f235;
        L_45f248: COVX(0x45f248);
        /* 45f248 fcom dword ptr [ebx + 0x6c] */
        const unsigned t41 = cmpcc(x[0], (double)ldf((gp(g, ebx) + 0x6c)));
        /* 45f24b fnstsw ax */
        ax_sw = X86C_FNSTSW(t41, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f24d test ah, 0x41 */
        /* 45f250 jne 0x45f265 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_45f265;
        }
        goto L_45f252;
        L_45f235: COVX(0x45f235);
        /* 45f235 fld dword ptr [ebx + 0x108] */
        const double t42 = (double)ldf((gp(g, ebx) + 0x108));
        /* 45f23b fmul dword ptr [ebx + 0x40] */
        const double t43 = R(t42 * (double)ldf((gp(g, ebx) + 0x40)));
        /* 45f23e faddp st(2), st */
        const double t44 = R(x[1] + t43);
        /* 45f240 fxch st(1) */
        /* 45f242 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t44);
        /* 45f246 jmp 0x45f267 */
        goto L_45f267;
        L_45f265: COVX(0x45f265);
        /* 45f265 fstp st(1) */
        goto L_45f267;
        L_45f252: COVX(0x45f252);
        /* 45f252 fld dword ptr [ebx + 0x108] */
        const double t45 = (double)ldf((gp(g, ebx) + 0x108));
        /* 45f258 fmul dword ptr [ebx + 0x40] */
        const double t46 = R(t45 * (double)ldf((gp(g, ebx) + 0x40)));
        /* 45f25b fsubp st(2), st */
        const double t47 = R(x[1] - t46);
        /* 45f25d fxch st(1) */
        /* 45f25f fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t47);
        /* 45f263 jmp 0x45f267 */
        goto L_45f267;
        L_45f267: COVX(0x45f267);
        /* 45f267 test byte ptr [edi + 0x4], 0x3 */
        const uint32_t t48 = ((uint32_t)g[(uint32_t)(edi + 0x4u)] & 0x3u);
        /* 45f26b je 0x45f497 */
        if (t48 == 0) {
        fl_z = t48 == 0; fl_s = ((int8_t)t48 < 0);
        goto L_45f497;
        }
        fl_z = t48 == 0; fl_s = ((int8_t)t48 < 0);
        goto L_45f271;
        L_45f497: COVX(0x45f497);
        /* 45f497 fstp st(0) */
        goto L_45f499;
        L_45f271: COVX(0x45f271);
        /* 45f271 fcom dword ptr [ebx + 0x64] */
        const unsigned t49 = cmpcc(x[0], (double)ldf((gp(g, ebx) + 0x64)));
        /* 45f274 fnstsw ax */
        ax_sw = X86C_FNSTSW(t49, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f276 test ah, 0x44 */
        /* 45f279 jp 0x45f2c5 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        goto L_45f2c5;
        }
        goto L_45f27b;
        L_45f499: COVX(0x45f499);
        /* 45f499 mov ecx, dword ptr [ebp + 0x1c] */
        ecx = rd32((gp(g, ebp) + 0x1c));
        /* 45f49c push ecx */
        const uint32_t t50 = ecx;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 45f49d mov eax, edi */
        eax = edi;
        /* 45f49f call 0x4603d0 */
        CALL(sub_4603d0, 0x4603d0u, 0x45f4a4u, 0, 0);
        /* 45f4a4 mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 45f4a8 mov eax, dword ptr [esp + 0x20] */
        eax = rd32((gp(g, esp) + 0x20));
        /* 45f4ac mov ecx, dword ptr [esp + 0x24] */
        ecx = rd32((gp(g, esp) + 0x24));
        /* 45f4b0 mov dword ptr [ebx + 0x58], edx */
        wr32((gp(g, ebx) + 0x58), edx);
        /* 45f4b3 mov dword ptr [ebx + 0x5c], eax */
        wr32((gp(g, ebx) + 0x5c), eax);
        /* 45f4b6 add esp, 0x4 */
        const uint32_t t51 = (uint32_t)(esp + 0x4u);
        esp = t51;
        /* 45f4b9 mov dword ptr [ebx + 0x60], ecx */
        wr32((gp(g, ebx) + 0x60), ecx);
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_45f4bc;
        L_45f2c5: COVX(0x45f2c5);
        /* 45f2c5 fld dword ptr [esp + 0x1c] */
        const double t52 = (double)ldf((gp(g, esp) + 0x1c));
        /* 45f2c9 fcom st(1) */
        const unsigned t53 = cmpcc(t52, x[0]);
        /* 45f2cb fnstsw ax */
        ax_sw = X86C_FNSTSW(t53, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f2cd test ah, 0x5 */
        /* 45f2d0 jp 0x45f2e3 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t52; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f2e3;
        }
        { const double n0_ = t52; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f2d2;
        L_45f27b: COVX(0x45f27b);
        /* 45f27b fld dword ptr [ebx + 0x128] */
        const double t54 = (double)ldf((gp(g, ebx) + 0x128));
        /* 45f281 fld dword ptr [esp + 0x1c] */
        const double t55 = (double)ldf((gp(g, esp) + 0x1c));
        /* 45f285 fld st(0) */
        /* 45f287 fmulp st(2), st */
        const double t56 = R(t54 * t55);
        /* 45f289 fld dword ptr [ebx + 0x40] */
        const double t57 = (double)ldf((gp(g, ebx) + 0x40));
        /* 45f28c fmulp st(2), st */
        const double t58 = R(t56 * t57);
        /* 45f28e fxch st(1) */
        /* 45f290 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t58);
        /* 45f294 fld dword ptr [esp + 0x18] */
        const double t59 = (double)ldf((gp(g, esp) + 0x18));
        /* 45f298 fld dword ptr [esp + 0x34] */
        const double t60 = (double)ldf((gp(g, esp) + 0x34));
        /* 45f29c fcom st(1) */
        const unsigned t61 = cmpcc(t60, t59);
        /* 45f29e fnstsw ax */
        ax_sw = X86C_FNSTSW(t61, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f2a0 test ah, 0x41 */
        /* 45f2a3 jne 0x45f39f */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t60; const double n1_ = t59; const double n2_ = t55; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_45f39f;
        }
        { const double n0_ = t60; const double n1_ = t59; const double n2_ = t55; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_45f2a9;
        L_45f2e3: COVX(0x45f2e3);
        /* 45f2e3 fxch st(1) */
        /* 45f2e5 fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)x[1]);
        /* 45f2e9 fxch st(1) */
        goto L_45f2eb;
        L_45f2d2: COVX(0x45f2d2);
        /* 45f2d2 fld dword ptr [ebx + 0x120] */
        const double t62 = (double)ldf((gp(g, ebx) + 0x120));
        /* 45f2d8 fmul st, st(1) */
        const double t63 = R(t62 * x[0]);
        /* 45f2da fmul dword ptr [ebx + 0x40] */
        const double t64 = R(t63 * (double)ldf((gp(g, ebx) + 0x40)));
        /* 45f2dd fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t64);
        /* 45f2e1 jmp 0x45f2eb */
        goto L_45f2eb;
        L_45f39f: COVX(0x45f39f);
        /* 45f39f fstp st(1) */
        /* 45f3a1 fstp st(0) */
        /* 45f3a3 jmp 0x45f3a7 */
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_45f3a7;
        L_45f2a9: COVX(0x45f2a9);
        /* 45f2a9 fchs  */
        const double t65 = -x[0];
        /* 45f2ab fcompp  */
        const unsigned t66 = cmpcc(t65, x[1]);
        /* 45f2ad fnstsw ax */
        ax_sw = X86C_FNSTSW(t66, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f2af test ah, 0x5 */
        /* 45f2b2 jp 0x45f3a7 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_45f3a7;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_45f2b8;
        L_45f2eb: COVX(0x45f2eb);
        /* 45f2eb fld dword ptr [esp + 0x18] */
        const double t67 = (double)ldf((gp(g, esp) + 0x18));
        /* 45f2ef fadd dword ptr [esp + 0x24] */
        const double t68 = R(t67 + (double)ldf((gp(g, esp) + 0x24)));
        /* 45f2f3 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t68);
        /* 45f2f7 fld dword ptr [esp + 0x14] */
        const double t69 = (double)ldf((gp(g, esp) + 0x14));
        /* 45f2fb fcom st(2) */
        const unsigned t70 = cmpcc(t69, x[1]);
        /* 45f2fd fnstsw ax */
        ax_sw = X86C_FNSTSW(t70, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f2ff test ah, 0x41 */
        /* 45f302 jne 0x45f31b */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t69; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f31b;
        }
        { const double n0_ = t69; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f304;
        L_45f3a7: COVX(0x45f3a7);
        /* 45f3a7 fld st(1) */
        /* 45f3a9 fcomp dword ptr [ebx + 0x6c] */
        const unsigned t71 = cmpcc(x[1], (double)ldf((gp(g, ebx) + 0x6c)));
        /* 45f3ac fnstsw ax */
        ax_sw = X86C_FNSTSW(t71, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f3ae test ah, 0x44 */
        /* 45f3b1 jp 0x45f3ed */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        goto L_45f3ed;
        }
        goto L_45f3b3;
        L_45f2b8: COVX(0x45f2b8);
        /* 45f2b8 fxch st(1) */
        /* 45f2ba fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[1]);
        /* 45f2be fxch st(1) */
        /* 45f2c0 jmp 0x45f3a7 */
        goto L_45f3a7;
        L_45f31b: COVX(0x45f31b);
        /* 45f31b fcom st(2) */
        const unsigned t72 = cmpcc(x[0], x[2]);
        /* 45f31d fnstsw ax */
        ax_sw = X86C_FNSTSW(t72, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f31f test ah, 0x5 */
        /* 45f322 jp 0x45f34b */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_45f34b;
        }
        goto L_45f324;
        L_45f304: COVX(0x45f304);
        /* 45f304 fsub dword ptr [esp + 0x34] */
        const double t73 = R(x[0] - (double)ldf((gp(g, esp) + 0x34)));
        /* 45f308 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t73);
        /* 45f30c fld dword ptr [esp + 0x14] */
        const double t74 = (double)ldf((gp(g, esp) + 0x14));
        /* 45f310 fcom st(2) */
        const unsigned t75 = cmpcc(t74, x[2]);
        /* 45f312 fnstsw ax */
        ax_sw = X86C_FNSTSW(t75, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f314 test ah, 0x5 */
        /* 45f317 jp 0x45f34b */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t74; x[0] = n0_; }
        goto L_45f34b;
        }
        { const double n0_ = t74; x[0] = n0_; }
        goto L_45f319;
        L_45f3ed: COVX(0x45f3ed);
        /* 45f3ed fcom st(1) */
        const unsigned t76 = cmpcc(x[0], x[1]);
        /* 45f3ef fnstsw ax */
        ax_sw = X86C_FNSTSW(t76, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f3f1 test ah, 0x5 */
        /* 45f3f4 jp 0x45f405 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_45f405;
        }
        goto L_45f3f6;
        L_45f3b3: COVX(0x45f3b3);
        /* 45f3b3 fmul dword ptr [ebx + 0x128] */
        const double t77 = R(x[0] * (double)ldf((gp(g, ebx) + 0x128)));
        /* 45f3b9 fmul dword ptr [ebx + 0x40] */
        const double t78 = R(t77 * (double)ldf((gp(g, ebx) + 0x40)));
        /* 45f3bc fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t78);
        /* 45f3c0 fld dword ptr [esp + 0x20] */
        const double t79 = (double)ldf((gp(g, esp) + 0x20));
        /* 45f3c4 fld dword ptr [esp + 0x34] */
        const double t80 = (double)ldf((gp(g, esp) + 0x34));
        /* 45f3c8 fcom st(1) */
        const unsigned t81 = cmpcc(t80, t79);
        /* 45f3ca fnstsw ax */
        ax_sw = X86C_FNSTSW(t81, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f3cc test ah, 0x41 */
        /* 45f3cf jne 0x45f493 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t80; const double n1_ = t79; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f493;
        }
        { const double n0_ = t80; const double n1_ = t79; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f3d5;
        L_45f34b: COVX(0x45f34b);
        /* 45f34b fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 45f34f fxch st(2) */
        /* 45f351 fcom dword ptr [ebx + 0x64] */
        const unsigned t82 = cmpcc(x[2], (double)ldf((gp(g, ebx) + 0x64)));
        /* 45f354 fnstsw ax */
        ax_sw = X86C_FNSTSW(t82, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f356 test ah, 0x5 */
        /* 45f359 jp 0x45f378 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_45f378;
        }
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_45f35b;
        L_45f324: COVX(0x45f324);
        /* 45f324 fadd dword ptr [esp + 0x34] */
        const double t83 = R(x[0] + (double)ldf((gp(g, esp) + 0x34)));
        /* 45f328 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t83);
        /* 45f32c fld dword ptr [esp + 0x14] */
        const double t84 = (double)ldf((gp(g, esp) + 0x14));
        /* 45f330 fcom st(2) */
        const unsigned t85 = cmpcc(t84, x[2]);
        /* 45f332 fnstsw ax */
        ax_sw = X86C_FNSTSW(t85, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f334 test ah, 0x41 */
        /* 45f337 jne 0x45f34b */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t84; x[0] = n0_; }
        goto L_45f34b;
        }
        { const double n0_ = t84; x[0] = n0_; }
        goto L_45f339;
        L_45f319: COVX(0x45f319);
        /* 45f319 jmp 0x45f339 */
        goto L_45f339;
        L_45f405: COVX(0x45f405);
        /* 45f405 fstp st(0) */
        /* 45f407 fst dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)x[1]);
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_45f40b;
        L_45f3f6: COVX(0x45f3f6);
        /* 45f3f6 fmul dword ptr [ebx + 0x124] */
        const double t86 = R(x[0] * (double)ldf((gp(g, ebx) + 0x124)));
        /* 45f3fc fmul dword ptr [ebx + 0x40] */
        const double t87 = R(t86 * (double)ldf((gp(g, ebx) + 0x40)));
        /* 45f3ff fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t87);
        /* 45f403 jmp 0x45f40b */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_45f40b;
        L_45f493: COVX(0x45f493);
        /* 45f493 fstp st(2) */
        /* 45f495 fstp st(0) */
        goto L_45f497;
        L_45f3d5: COVX(0x45f3d5);
        /* 45f3d5 fchs  */
        const double t88 = -x[0];
        /* 45f3d7 fcompp  */
        const unsigned t89 = cmpcc(t88, x[1]);
        /* 45f3d9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t89, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f3db test ah, 0x5 */
        /* 45f3de jp 0x45f497 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_45f497;
        }
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_45f3e4;
        L_45f378: COVX(0x45f378);
        /* 45f378 fcom dword ptr [ebx + 0x64] */
        const unsigned t90 = cmpcc(x[0], (double)ldf((gp(g, ebx) + 0x64)));
        /* 45f37b fnstsw ax */
        ax_sw = X86C_FNSTSW(t90, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f37d test ah, 0x41 */
        /* 45f380 jne 0x45f3a5 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_45f3a5;
        }
        goto L_45f382;
        L_45f35b: COVX(0x45f35b);
        /* 45f35b fld dword ptr [ebx + 0x64] */
        const double t91 = (double)ldf((gp(g, ebx) + 0x64));
        /* 45f35e fld st(3) */
        /* 45f360 fchs  */
        const double t92 = -x[2];
        /* 45f362 fcompp  */
        const unsigned t93 = cmpcc(t92, t91);
        /* 45f364 fnstsw ax */
        ax_sw = X86C_FNSTSW(t93, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f366 test ah, 0x41 */
        /* 45f369 jne 0x45f378 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_45f378;
        }
        goto L_45f36b;
        L_45f339: COVX(0x45f339);
        /* 45f339 fstp st(0) */
        /* 45f33b fxch st(1) */
        /* 45f33d fst dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[2]);
        /* 45f341 fld dword ptr [esp + 0x14] */
        const double t94 = (double)ldf((gp(g, esp) + 0x14));
        /* 45f345 fxch st(1) */
        /* 45f347 fxch st(2) */
        /* 45f349 fxch st(1) */
        { const double n0_ = t94; x[0] = n0_; }
        goto L_45f34b;
        L_45f40b: COVX(0x45f40b);
        /* 45f40b fld dword ptr [esp + 0x20] */
        const double t95 = (double)ldf((gp(g, esp) + 0x20));
        /* 45f40f fcom st(1) */
        const unsigned t96 = cmpcc(t95, x[0]);
        /* 45f411 fnstsw ax */
        ax_sw = X86C_FNSTSW(t96, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f413 test ah, 0x41 */
        /* 45f416 jne 0x45f422 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t95; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f422;
        }
        { const double n0_ = t95; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f418;
        L_45f3e4: COVX(0x45f3e4);
        /* 45f3e4 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 45f3e8 jmp 0x45f499 */
        goto L_45f499;
        L_45f3a5: COVX(0x45f3a5);
        /* 45f3a5 fstp st(2) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f3a7;
        L_45f382: COVX(0x45f382);
        /* 45f382 fld dword ptr [ebx + 0x64] */
        const double t97 = (double)ldf((gp(g, ebx) + 0x64));
        /* 45f385 fxch st(3) */
        /* 45f387 fchs  */
        const double t98 = -x[2];
        /* 45f389 fcomp st(3) */
        const unsigned t99 = cmpcc(t98, t97);
        /* 45f38b fnstsw ax */
        ax_sw = X86C_FNSTSW(t99, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f38d fstp st(2) */
        /* 45f38f test ah, 0x5 */
        /* 45f392 jp 0x45f3a7 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f3a7;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f394;
        L_45f36b: COVX(0x45f36b);
        /* 45f36b fstp st(2) */
        /* 45f36d fld dword ptr [ebx + 0x64] */
        const double t100 = (double)ldf((gp(g, ebx) + 0x64));
        /* 45f370 fchs  */
        const double t101 = -t100;
        /* 45f372 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t101);
        /* 45f376 jmp 0x45f3a7 */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f3a7;
        L_45f422: COVX(0x45f422);
        /* 45f422 fcom st(1) */
        const unsigned t102 = cmpcc(x[0], x[1]);
        /* 45f424 fnstsw ax */
        ax_sw = X86C_FNSTSW(t102, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f426 test ah, 0x5 */
        /* 45f429 jp 0x45f437 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_45f437;
        }
        goto L_45f42b;
        L_45f418: COVX(0x45f418);
        /* 45f418 fld dword ptr [esp + 0x2c] */
        const double t103 = (double)ldf((gp(g, esp) + 0x2c));
        /* 45f41c fsub dword ptr [esp + 0x34] */
        const double t104 = R(t103 - (double)ldf((gp(g, esp) + 0x34)));
        /* 45f420 jmp 0x45f433 */
        { const double n0_ = t104; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f433;
        L_45f394: COVX(0x45f394);
        /* 45f394 fld dword ptr [ebx + 0x64] */
        const double t105 = (double)ldf((gp(g, ebx) + 0x64));
        /* 45f397 fchs  */
        const double t106 = -t105;
        /* 45f399 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t106);
        /* 45f39d jmp 0x45f3a7 */
        goto L_45f3a7;
        L_45f437: COVX(0x45f437);
        /* 45f437 fadd dword ptr [esp + 0x2c] */
        const double t107 = R(x[0] + (double)ldf((gp(g, esp) + 0x2c)));
        /* 45f43b fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t107);
        /* 45f43f fcom dword ptr [ebx + 0x6c] */
        const unsigned t108 = cmpcc(x[1], (double)ldf((gp(g, ebx) + 0x6c)));
        /* 45f442 fnstsw ax */
        ax_sw = X86C_FNSTSW(t108, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f444 fld dword ptr [esp + 0x20] */
        const double t109 = (double)ldf((gp(g, esp) + 0x20));
        /* 45f448 test ah, 0x5 */
        /* 45f44b jp 0x45f46c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t109; x[0] = n0_; }
        goto L_45f46c;
        }
        { const double n0_ = t109; x[0] = n0_; }
        goto L_45f44d;
        L_45f42b: COVX(0x45f42b);
        /* 45f42b fld dword ptr [esp + 0x34] */
        const double t110 = (double)ldf((gp(g, esp) + 0x34));
        /* 45f42f fadd dword ptr [esp + 0x2c] */
        const double t111 = R(t110 + (double)ldf((gp(g, esp) + 0x2c)));
        { const double n0_ = t111; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f433;
        L_45f433: COVX(0x45f433);
        /* 45f433 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)x[0]);
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_45f437;
        L_45f46c: COVX(0x45f46c);
        /* 45f46c fxch st(1) */
        /* 45f46e fcomp dword ptr [ebx + 0x6c] */
        const unsigned t112 = cmpcc(x[1], (double)ldf((gp(g, ebx) + 0x6c)));
        /* 45f471 fnstsw ax */
        ax_sw = X86C_FNSTSW(t112, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f473 test ah, 0x41 */
        /* 45f476 jne 0x45f497 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_45f497;
        }
        goto L_45f478;
        L_45f44d: COVX(0x45f44d);
        /* 45f44d fld dword ptr [ebx + 0x6c] */
        const double t113 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 45f450 fld st(1) */
        /* 45f452 fchs  */
        const double t114 = -x[0];
        /* 45f454 fcompp  */
        const unsigned t115 = cmpcc(t114, t113);
        /* 45f456 fnstsw ax */
        ax_sw = X86C_FNSTSW(t115, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f458 test ah, 0x41 */
        /* 45f45b jne 0x45f46c */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_45f46c;
        }
        goto L_45f45d;
        L_45f478: COVX(0x45f478);
        /* 45f478 fld dword ptr [ebx + 0x6c] */
        const double t116 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 45f47b fxch st(1) */
        /* 45f47d fchs  */
        const double t117 = -x[0];
        /* 45f47f fcompp  */
        const unsigned t118 = cmpcc(t117, t116);
        /* 45f481 fnstsw ax */
        ax_sw = X86C_FNSTSW(t118, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f483 test ah, 0x5 */
        /* 45f486 jp 0x45f499 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_45f499;
        }
        goto L_45f488;
        L_45f45d: COVX(0x45f45d);
        /* 45f45d fstp st(1) */
        /* 45f45f fstp st(0) */
        /* 45f461 fld dword ptr [ebx + 0x6c] */
        const double t119 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 45f464 fchs  */
        const double t120 = -t119;
        /* 45f466 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t120);
        /* 45f46a jmp 0x45f499 */
        goto L_45f499;
        L_45f488: COVX(0x45f488);
        /* 45f488 fld dword ptr [ebx + 0x6c] */
        const double t121 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 45f48b fchs  */
        const double t122 = -t121;
        /* 45f48d fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t122);
        /* 45f491 jmp 0x45f499 */
        goto L_45f499;
    
out:
    X86C_EPILOGUE
}
void *sub_45f130(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x45F130U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_45f130(s, g, SELF, 1); else body_45f130(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_45f4d0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_45f4d0: COVX(0x45f4d0);
        /* 45f4d0 sub esp, 0x28 */
        const uint32_t t0 = (uint32_t)(esp - 0x28u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 45f4d3 mov edx, dword ptr [eax + 0x10] */
        edx = rd32((gp(g, eax) + 0x10));
        /* 45f4d6 fld dword ptr [0x8af004] */
        const double t2 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 45f4dc push ebp */
        const uint32_t t3 = ebp;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 45f4dd fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t2);
        /* 45f4e1 mov ebp, dword ptr [esp + 0x30] */
        ebp = rd32((gp(g, esp) + 0x30));
        /* 45f4e5 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t2);
        /* 45f4e9 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 45f4ea mov edi, ecx */
        edi = ecx;
        /* 45f4ec mov ecx, dword ptr [eax + 0xc] */
        ecx = rd32((gp(g, eax) + 0xc));
        /* 45f4ef mov eax, dword ptr [eax + 0x14] */
        eax = rd32((gp(g, eax) + 0x14));
        /* 45f4f2 mov dword ptr [esp + 0xc], ecx */
        wr32((gp(g, esp) + 0xc), ecx);
        /* 45f4f6 mov ecx, 0x4000 */
        ecx = 0x4000u;
        /* 45f4fb mov dword ptr [esp + 0x10], edx */
        wr32((gp(g, esp) + 0x10), edx);
        /* 45f4ff mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 45f503 test word ptr [edi + 0x4], cx */
        const uint32_t t5 = (rd16z((gp(g, edi) + 0x4)) & (ecx & 0xFFFFu));
        /* 45f507 jne 0x45f831 */
        if (t5 != 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_45f831;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_45f50d;
        L_45f831: COVX(0x45f831);
        /* 45f831 pop edi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        edi = t6;
        /* 45f832 pop ebp */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        ebp = t7;
        /* 45f833 add esp, 0x28 */
        const uint32_t t8 = (uint32_t)(esp + 0x28u);
        esp = t8;
        /* 45f836 ret  */
        esp += 4;
        goto out;
        L_45f50d: COVX(0x45f50d);
        /* 45f50d fld dword ptr [ebp + 0x138] */
        const double t9 = (double)ldf((gp(g, ebp) + 0x138));
        /* 45f513 push esi */
        const uint32_t t10 = esi;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 45f514 fmul dword ptr [0x1de94a0] */
        const double t11 = R(t9 * (double)ldf(g + (uint32_t)(0x1de94a0u)));
        /* 45f51a lea esi, [esp + 0x10] */
        esi = (uint32_t)(esp + 0x10u);
        /* 45f51e fadd dword ptr [esp + 0x10] */
        const double t12 = R(t11 + (double)ldf((gp(g, esp) + 0x10)));
        /* 45f522 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t12);
        /* 45f526 fld dword ptr [ebp + 0x138] */
        const double t13 = (double)ldf((gp(g, ebp) + 0x138));
        /* 45f52c fmul dword ptr [0x1de94a4] */
        const double t14 = R(t13 * (double)ldf(g + (uint32_t)(0x1de94a4u)));
        /* 45f532 fadd dword ptr [esp + 0x14] */
        const double t15 = R(t14 + (double)ldf((gp(g, esp) + 0x14)));
        /* 45f536 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t15);
        /* 45f53a fld dword ptr [ebp + 0x138] */
        const double t16 = (double)ldf((gp(g, ebp) + 0x138));
        /* 45f540 fmul dword ptr [0x1de94a8] */
        const double t17 = R(t16 * (double)ldf(g + (uint32_t)(0x1de94a8u)));
        /* 45f546 fadd dword ptr [esp + 0x18] */
        const double t18 = R(t17 + (double)ldf((gp(g, esp) + 0x18)));
        /* 45f54a fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t18);
        /* 45f54e call 0x468df0 */
        CALL(sub_468df0, 0x468df0u, 0x45f553u, 0, 0);
        /* 45f553 test byte ptr [edi + 0x4], 0x3 */
        const uint32_t t19 = ((uint32_t)g[(uint32_t)(edi + 0x4u)] & 0x3u);
        /* 45f557 je 0x45f5ce */
        if (t19 == 0) {
        fl_z = t19 == 0; fl_s = ((int8_t)t19 < 0);
        goto L_45f5ce;
        }
        fl_z = t19 == 0; fl_s = ((int8_t)t19 < 0);
        goto L_45f559;
        L_45f5ce: COVX(0x45f5ce);
        /* 45f5ce test byte ptr [edi + 0x4], 0x3 */
        const uint32_t t20 = ((uint32_t)g[(uint32_t)(edi + 0x4u)] & 0x3u);
        /* 45f5d2 fld dword ptr [ebp + 0x114] */
        const double t21 = (double)ldf((gp(g, ebp) + 0x114));
        /* 45f5d8 fmul dword ptr [ebp + 0x64] */
        const double t22 = R(t21 * (double)ldf((gp(g, ebp) + 0x64)));
        /* 45f5db pop esi */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        esi = t23;
        /* 45f5dc fadd dword ptr [esp + 0xc] */
        const double t24 = R(t22 + (double)ldf((gp(g, esp) + 0xc)));
        /* 45f5e0 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t24);
        /* 45f5e4 fld dword ptr [ebp + 0x118] */
        const double t25 = (double)ldf((gp(g, ebp) + 0x118));
        /* 45f5ea fmul dword ptr [ebp + 0x68] */
        const double t26 = R(t25 * (double)ldf((gp(g, ebp) + 0x68)));
        /* 45f5ed fadd dword ptr [esp + 0x10] */
        const double t27 = R(t26 + (double)ldf((gp(g, esp) + 0x10)));
        /* 45f5f1 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t27);
        /* 45f5f5 fld dword ptr [ebp + 0x11c] */
        const double t28 = (double)ldf((gp(g, ebp) + 0x11c));
        /* 45f5fb fmul dword ptr [ebp + 0x6c] */
        const double t29 = R(t28 * (double)ldf((gp(g, ebp) + 0x6c)));
        /* 45f5fe fadd dword ptr [esp + 0x14] */
        const double t30 = R(t29 + (double)ldf((gp(g, esp) + 0x14)));
        /* 45f602 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t30);
        /* 45f606 je 0x45f81c */
        if (t20 == 0) {
        fl_z = t20 == 0; fl_s = ((int8_t)t20 < 0);
        goto L_45f81c;
        }
        fl_z = t20 == 0; fl_s = ((int8_t)t20 < 0);
        goto L_45f60c;
        L_45f559: COVX(0x45f559);
        /* 45f559 fld dword ptr [ebp + 0xd0] */
        const double t31 = (double)ldf((gp(g, ebp) + 0xd0));
        /* 45f55f mov eax, dword ptr [ebp + 0x90] */
        eax = rd32((gp(g, ebp) + 0x90));
        /* 45f565 fld dword ptr [ebp + 0x138] */
        const double t32 = (double)ldf((gp(g, ebp) + 0x138));
        /* 45f56b lea esi, [esp + 0x28] */
        esi = (uint32_t)(esp + 0x28u);
        /* 45f56f fdiv qword ptr [0x905738] */
        const double t33 = R(t32 / ldd(g + (uint32_t)(0x905738u)));
        /* 45f575 fdivp st(1), st */
        const double t34 = R(t31 / t33);
        /* 45f577 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t34);
        /* 45f57b fld dword ptr [eax + 0x78] */
        const double t35 = (double)ldf((gp(g, eax) + 0x78));
        /* 45f57e fld dword ptr [esp + 0xc] */
        const double t36 = (double)ldf((gp(g, esp) + 0xc));
        /* 45f582 fld st(0) */
        /* 45f584 fdivp st(2), st */
        const double t37 = R(t35 / t36);
        /* 45f586 fxch st(1) */
        /* 45f588 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t37);
        /* 45f58c fld dword ptr [eax + 0x7c] */
        const double t38 = (double)ldf((gp(g, eax) + 0x7c));
        /* 45f58f fdiv st, st(1) */
        const double t39 = R(t38 / t36);
        /* 45f591 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t39);
        /* 45f595 fdivr dword ptr [eax + 0x80] */
        const double t40 = R((double)ldf((gp(g, eax) + 0x80)) / t36);
        /* 45f59b fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t40);
        /* 45f59f fld dword ptr [0x8af004] */
        const double t41 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 45f5a5 fst dword ptr [eax + 0x7c] */
        stf((gp(g, eax) + 0x7c), (float)t41);
        /* 45f5a8 fst dword ptr [eax + 0x78] */
        stf((gp(g, eax) + 0x78), (float)t41);
        /* 45f5ab fstp dword ptr [eax + 0x80] */
        stf((gp(g, eax) + 0x80), (float)t41);
        /* 45f5b1 call 0x468df0 */
        CALL(sub_468df0, 0x468df0u, 0x45f5b6u, 0, 0);
        /* 45f5b6 fld dword ptr [esp + 0x2c] */
        const double t42 = (double)ldf((gp(g, esp) + 0x2c));
        /* 45f5ba fadd dword ptr [esp + 0x14] */
        const double t43 = R(t42 + (double)ldf((gp(g, esp) + 0x14)));
        /* 45f5be fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t43);
        /* 45f5c2 fld dword ptr [esp + 0x30] */
        const double t44 = (double)ldf((gp(g, esp) + 0x30));
        /* 45f5c6 fadd dword ptr [esp + 0x18] */
        const double t45 = R(t44 + (double)ldf((gp(g, esp) + 0x18)));
        /* 45f5ca fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t45);
        goto L_45f5ce;
        L_45f81c: COVX(0x45f81c);
        /* 45f81c mov edx, dword ptr [esp + 0xc] */
        edx = rd32((gp(g, esp) + 0xc));
        /* 45f820 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 45f824 mov ecx, dword ptr [esp + 0x14] */
        ecx = rd32((gp(g, esp) + 0x14));
        /* 45f828 mov dword ptr [ebp + 0x58], edx */
        wr32((gp(g, ebp) + 0x58), edx);
        /* 45f82b mov dword ptr [ebp + 0x5c], eax */
        wr32((gp(g, ebp) + 0x5c), eax);
        /* 45f82e mov dword ptr [ebp + 0x60], ecx */
        wr32((gp(g, ebp) + 0x60), ecx);
        goto L_45f831;
        L_45f60c: COVX(0x45f60c);
        /* 45f60c fld dword ptr [0x8af004] */
        const double t46 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 45f612 fcom dword ptr [ebp + 0x64] */
        const unsigned t47 = cmpcc(t46, (double)ldf((gp(g, ebp) + 0x64)));
        /* 45f615 fnstsw ax */
        ax_sw = X86C_FNSTSW(t47, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f617 fldz  */
        /* 45f619 test ah, 0x44 */
        /* 45f61c jp 0x45f666 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = 0.0; const double n1_ = t46; x[0] = n0_; x[1] = n1_; }
        goto L_45f666;
        }
        { const double n0_ = 0.0; const double n1_ = t46; x[0] = n0_; x[1] = n1_; }
        goto L_45f61e;
        L_45f666: COVX(0x45f666);
        /* 45f666 fld dword ptr [esp + 0x10] */
        const double t48 = (double)ldf((gp(g, esp) + 0x10));
        /* 45f66a fcom st(2) */
        const unsigned t49 = cmpcc(t48, x[1]);
        /* 45f66c fnstsw ax */
        ax_sw = X86C_FNSTSW(t49, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f66e test ah, 0x5 */
        /* 45f671 jp 0x45f684 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t48; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f684;
        }
        { const double n0_ = t48; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f673;
        L_45f61e: COVX(0x45f61e);
        /* 45f61e fld dword ptr [ebp + 0x128] */
        const double t50 = (double)ldf((gp(g, ebp) + 0x128));
        /* 45f624 fld dword ptr [esp + 0x10] */
        const double t51 = (double)ldf((gp(g, esp) + 0x10));
        /* 45f628 fld st(0) */
        /* 45f62a fmulp st(2), st */
        const double t52 = R(t50 * t51);
        /* 45f62c fld dword ptr [ebp + 0x40] */
        const double t53 = (double)ldf((gp(g, ebp) + 0x40));
        /* 45f62f fmulp st(2), st */
        const double t54 = R(t52 * t53);
        /* 45f631 fxch st(1) */
        /* 45f633 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t54);
        /* 45f637 fld dword ptr [esp + 0xc] */
        const double t55 = (double)ldf((gp(g, esp) + 0xc));
        /* 45f63b fld dword ptr [esp + 0x8] */
        const double t56 = (double)ldf((gp(g, esp) + 0x8));
        /* 45f63f fcom st(1) */
        const unsigned t57 = cmpcc(t56, t55);
        /* 45f641 fnstsw ax */
        ax_sw = X86C_FNSTSW(t57, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f643 test ah, 0x41 */
        /* 45f646 jne 0x45f712 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t56; const double n1_ = t55; const double n2_ = t51; const double n3_ = x[0]; const double n4_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_45f712;
        }
        { const double n0_ = t56; const double n1_ = t55; const double n2_ = t51; const double n3_ = x[0]; const double n4_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_45f64c;
        L_45f684: COVX(0x45f684);
        /* 45f684 fxch st(2) */
        /* 45f686 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)x[2]);
        /* 45f68a fxch st(2) */
        goto L_45f68c;
        L_45f673: COVX(0x45f673);
        /* 45f673 fld dword ptr [ebp + 0x120] */
        const double t58 = (double)ldf((gp(g, ebp) + 0x120));
        /* 45f679 fmul st, st(1) */
        const double t59 = R(t58 * x[0]);
        /* 45f67b fmul dword ptr [ebp + 0x40] */
        const double t60 = R(t59 * (double)ldf((gp(g, ebp) + 0x40)));
        /* 45f67e fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t60);
        /* 45f682 jmp 0x45f68c */
        goto L_45f68c;
        L_45f712: COVX(0x45f712);
        /* 45f712 fstp st(1) */
        /* 45f714 fstp st(0) */
        /* 45f716 jmp 0x45f71c */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f71c;
        L_45f64c: COVX(0x45f64c);
        /* 45f64c fchs  */
        const double t61 = -x[0];
        /* 45f64e fcompp  */
        const unsigned t62 = cmpcc(t61, x[1]);
        /* 45f650 fnstsw ax */
        ax_sw = X86C_FNSTSW(t62, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f652 test ah, 0x5 */
        /* 45f655 jp 0x45f71c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f71c;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f65b;
        L_45f68c: COVX(0x45f68c);
        /* 45f68c fld dword ptr [esp + 0xc] */
        const double t63 = (double)ldf((gp(g, esp) + 0xc));
        /* 45f690 fcom st(3) */
        const unsigned t64 = cmpcc(t63, x[2]);
        /* 45f692 fnstsw ax */
        ax_sw = X86C_FNSTSW(t64, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f694 test ah, 0x41 */
        /* 45f697 jne 0x45f6a1 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t63; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_45f6a1;
        }
        { const double n0_ = t63; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_45f699;
        L_45f71c: COVX(0x45f71c);
        /* 45f71c fld st(2) */
        /* 45f71e fcomp dword ptr [ebp + 0x6c] */
        const unsigned t65 = cmpcc(x[2], (double)ldf((gp(g, ebp) + 0x6c)));
        /* 45f721 fnstsw ax */
        ax_sw = X86C_FNSTSW(t65, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f723 test ah, 0x44 */
        /* 45f726 jp 0x45f764 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        goto L_45f764;
        }
        goto L_45f728;
        L_45f65b: COVX(0x45f65b);
        /* 45f65b fxch st(2) */
        /* 45f65d fst dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[2]);
        /* 45f661 jmp 0x45f71a */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_45f71a;
        L_45f6a1: COVX(0x45f6a1);
        /* 45f6a1 fcom st(3) */
        const unsigned t66 = cmpcc(x[0], x[3]);
        /* 45f6a3 fnstsw ax */
        ax_sw = X86C_FNSTSW(t66, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f6a5 test ah, 0x5 */
        /* 45f6a8 jp 0x45f6b4 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_45f6b4;
        }
        goto L_45f6aa;
        L_45f699: COVX(0x45f699);
        /* 45f699 fld dword ptr [esp + 0x8] */
        const double t67 = (double)ldf((gp(g, esp) + 0x8));
        /* 45f69d fsubr st, st(3) */
        const double t68 = R(x[2] - t67);
        /* 45f69f jmp 0x45f6b0 */
        { const double n0_ = t68; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_45f6b0;
        L_45f764: COVX(0x45f764);
        /* 45f764 fcom st(2) */
        const unsigned t69 = cmpcc(x[0], x[2]);
        /* 45f766 fnstsw ax */
        ax_sw = X86C_FNSTSW(t69, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f768 test ah, 0x5 */
        /* 45f76b jp 0x45f77c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_45f77c;
        }
        goto L_45f76d;
        L_45f728: COVX(0x45f728);
        /* 45f728 fstp st(1) */
        /* 45f72a fmul dword ptr [ebp + 0x128] */
        const double t70 = R(x[0] * (double)ldf((gp(g, ebp) + 0x128)));
        /* 45f730 fmul dword ptr [ebp + 0x40] */
        const double t71 = R(t70 * (double)ldf((gp(g, ebp) + 0x40)));
        /* 45f733 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t71);
        /* 45f737 fld dword ptr [esp + 0x14] */
        const double t72 = (double)ldf((gp(g, esp) + 0x14));
        /* 45f73b fld dword ptr [esp + 0x8] */
        const double t73 = (double)ldf((gp(g, esp) + 0x8));
        /* 45f73f fcom st(1) */
        const unsigned t74 = cmpcc(t73, t72);
        /* 45f741 fnstsw ax */
        ax_sw = X86C_FNSTSW(t74, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f743 test ah, 0x41 */
        /* 45f746 jne 0x45f816 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t73; const double n1_ = t72; x[0] = n0_; x[1] = n1_; }
        goto L_45f816;
        }
        { const double n0_ = t73; const double n1_ = t72; x[0] = n0_; x[1] = n1_; }
        goto L_45f74c;
        L_45f71a: COVX(0x45f71a);
        /* 45f71a fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_45f71c;
        L_45f6b4: COVX(0x45f6b4);
        /* 45f6b4 fadd dword ptr [esp + 0x18] */
        const double t75 = R(x[0] + (double)ldf((gp(g, esp) + 0x18)));
        /* 45f6b8 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t75);
        /* 45f6bc fxch st(2) */
        /* 45f6be fcom dword ptr [ebp + 0x64] */
        const unsigned t76 = cmpcc(x[3], (double)ldf((gp(g, ebp) + 0x64)));
        /* 45f6c1 fnstsw ax */
        ax_sw = X86C_FNSTSW(t76, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f6c3 fld dword ptr [esp + 0xc] */
        const double t77 = (double)ldf((gp(g, esp) + 0xc));
        /* 45f6c7 test ah, 0x5 */
        /* 45f6ca jp 0x45f6e9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t77; const double n1_ = x[3]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[3] = n3_; }
        goto L_45f6e9;
        }
        { const double n0_ = t77; const double n1_ = x[3]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[3] = n3_; }
        goto L_45f6cc;
        L_45f6aa: COVX(0x45f6aa);
        /* 45f6aa fld dword ptr [esp + 0x8] */
        const double t78 = (double)ldf((gp(g, esp) + 0x8));
        /* 45f6ae fadd st, st(3) */
        const double t79 = R(t78 + x[2]);
        { const double n0_ = t79; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_45f6b0;
        L_45f6b0: COVX(0x45f6b0);
        /* 45f6b0 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_45f6b4;
        L_45f77c: COVX(0x45f77c);
        /* 45f77c fstp st(0) */
        /* 45f77e fxch st(1) */
        /* 45f780 fst dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)x[2]);
        /* 45f784 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_45f786;
        L_45f76d: COVX(0x45f76d);
        /* 45f76d fmul dword ptr [ebp + 0x124] */
        const double t80 = R(x[0] * (double)ldf((gp(g, ebp) + 0x124)));
        /* 45f773 fmul dword ptr [ebp + 0x40] */
        const double t81 = R(t80 * (double)ldf((gp(g, ebp) + 0x40)));
        /* 45f776 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t81);
        /* 45f77a jmp 0x45f786 */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_45f786;
        L_45f816: COVX(0x45f816);
        /* 45f816 fstp st(2) */
        /* 45f818 fstp st(0) */
        goto L_45f81a;
        L_45f74c: COVX(0x45f74c);
        /* 45f74c fchs  */
        const double t82 = -x[0];
        /* 45f74e fcompp  */
        const unsigned t83 = cmpcc(t82, x[1]);
        /* 45f750 fnstsw ax */
        ax_sw = X86C_FNSTSW(t83, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f752 test ah, 0x5 */
        /* 45f755 jp 0x45f81a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_45f81a;
        }
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_45f75b;
        L_45f6e9: COVX(0x45f6e9);
        /* 45f6e9 fxch st(1) */
        /* 45f6eb fcom dword ptr [ebp + 0x64] */
        const unsigned t84 = cmpcc(x[1], (double)ldf((gp(g, ebp) + 0x64)));
        /* 45f6ee fnstsw ax */
        ax_sw = X86C_FNSTSW(t84, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f6f0 test ah, 0x41 */
        /* 45f6f3 jne 0x45f718 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f718;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_45f6f5;
        L_45f6cc: COVX(0x45f6cc);
        /* 45f6cc fld dword ptr [ebp + 0x64] */
        const double t85 = (double)ldf((gp(g, ebp) + 0x64));
        /* 45f6cf fld st(1) */
        /* 45f6d1 fchs  */
        const double t86 = -x[0];
        /* 45f6d3 fcompp  */
        const unsigned t87 = cmpcc(t86, t85);
        /* 45f6d5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t87, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f6d7 test ah, 0x41 */
        /* 45f6da jne 0x45f6e9 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_45f6e9;
        }
        goto L_45f6dc;
        L_45f786: COVX(0x45f786);
        /* 45f786 fld dword ptr [esp + 0x14] */
        const double t88 = (double)ldf((gp(g, esp) + 0x14));
        /* 45f78a fcom st(2) */
        const unsigned t89 = cmpcc(t88, x[1]);
        /* 45f78c fnstsw ax */
        ax_sw = X86C_FNSTSW(t89, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f78e test ah, 0x41 */
        /* 45f791 jne 0x45f7a1 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t88; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f7a1;
        }
        { const double n0_ = t88; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f793;
        L_45f81a: COVX(0x45f81a);
        /* 45f81a fstp st(0) */
        goto L_45f81c;
        L_45f75b: COVX(0x45f75b);
        /* 45f75b fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 45f75f jmp 0x45f81c */
        goto L_45f81c;
        L_45f718: COVX(0x45f718);
        /* 45f718 fstp st(1) */
        { const double n1_ = x[2]; const double n2_ = x[3]; x[1] = n1_; x[2] = n2_; }
        goto L_45f71a;
        L_45f6f5: COVX(0x45f6f5);
        /* 45f6f5 fld dword ptr [ebp + 0x64] */
        const double t90 = (double)ldf((gp(g, ebp) + 0x64));
        /* 45f6f8 fxch st(2) */
        /* 45f6fa fchs  */
        const double t91 = -x[1];
        /* 45f6fc fcomp st(2) */
        const unsigned t92 = cmpcc(t91, t90);
        /* 45f6fe fnstsw ax */
        ax_sw = X86C_FNSTSW(t92, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f700 fstp st(1) */
        /* 45f702 test ah, 0x5 */
        /* 45f705 jp 0x45f71a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n1_ = x[2]; const double n2_ = x[3]; x[1] = n1_; x[2] = n2_; }
        goto L_45f71a;
        }
        { const double n1_ = x[2]; const double n2_ = x[3]; x[1] = n1_; x[2] = n2_; }
        goto L_45f707;
        L_45f6dc: COVX(0x45f6dc);
        /* 45f6dc fstp st(0) */
        /* 45f6de fld dword ptr [ebp + 0x64] */
        const double t93 = (double)ldf((gp(g, ebp) + 0x64));
        /* 45f6e1 fchs  */
        const double t94 = -t93;
        /* 45f6e3 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t94);
        /* 45f6e7 jmp 0x45f71a */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_45f71a;
        L_45f7a1: COVX(0x45f7a1);
        /* 45f7a1 fcom st(2) */
        const unsigned t95 = cmpcc(x[0], x[2]);
        /* 45f7a3 fnstsw ax */
        ax_sw = X86C_FNSTSW(t95, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f7a5 test ah, 0x5 */
        /* 45f7a8 jp 0x45f7b8 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_45f7b8;
        }
        goto L_45f7aa;
        L_45f793: COVX(0x45f793);
        /* 45f793 fld dword ptr [esp + 0x8] */
        const double t96 = (double)ldf((gp(g, esp) + 0x8));
        /* 45f797 fsubp st(2), st */
        const double t97 = R(x[1] - t96);
        /* 45f799 fxch st(1) */
        /* 45f79b fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t97);
        /* 45f79f jmp 0x45f7ba */
        { const double n1_ = x[2]; x[1] = n1_; }
        goto L_45f7ba;
        L_45f707: COVX(0x45f707);
        /* 45f707 fld dword ptr [ebp + 0x64] */
        const double t98 = (double)ldf((gp(g, ebp) + 0x64));
        /* 45f70a fchs  */
        const double t99 = -t98;
        /* 45f70c fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t99);
        /* 45f710 jmp 0x45f71a */
        goto L_45f71a;
        L_45f7b8: COVX(0x45f7b8);
        /* 45f7b8 fstp st(1) */
        { const double n1_ = x[2]; x[1] = n1_; }
        goto L_45f7ba;
        L_45f7aa: COVX(0x45f7aa);
        /* 45f7aa fld dword ptr [esp + 0x8] */
        const double t100 = (double)ldf((gp(g, esp) + 0x8));
        /* 45f7ae faddp st(2), st */
        const double t101 = R(x[1] + t100);
        /* 45f7b0 fxch st(1) */
        /* 45f7b2 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t101);
        /* 45f7b6 jmp 0x45f7ba */
        { const double n1_ = x[2]; x[1] = n1_; }
        goto L_45f7ba;
        L_45f7ba: COVX(0x45f7ba);
        /* 45f7ba fadd dword ptr [esp + 0x20] */
        const double t102 = R(x[0] + (double)ldf((gp(g, esp) + 0x20)));
        /* 45f7be fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t102);
        /* 45f7c2 fcom dword ptr [ebp + 0x6c] */
        const unsigned t103 = cmpcc(x[1], (double)ldf((gp(g, ebp) + 0x6c)));
        /* 45f7c5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t103, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f7c7 fld dword ptr [esp + 0x14] */
        const double t104 = (double)ldf((gp(g, esp) + 0x14));
        /* 45f7cb test ah, 0x5 */
        /* 45f7ce jp 0x45f7ef */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t104; x[0] = n0_; }
        goto L_45f7ef;
        }
        { const double n0_ = t104; x[0] = n0_; }
        goto L_45f7d0;
        L_45f7ef: COVX(0x45f7ef);
        /* 45f7ef fxch st(1) */
        /* 45f7f1 fcomp dword ptr [ebp + 0x6c] */
        const unsigned t105 = cmpcc(x[1], (double)ldf((gp(g, ebp) + 0x6c)));
        /* 45f7f4 fnstsw ax */
        ax_sw = X86C_FNSTSW(t105, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f7f6 test ah, 0x41 */
        /* 45f7f9 jne 0x45f81a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_45f81a;
        }
        goto L_45f7fb;
        L_45f7d0: COVX(0x45f7d0);
        /* 45f7d0 fld dword ptr [ebp + 0x6c] */
        const double t106 = (double)ldf((gp(g, ebp) + 0x6c));
        /* 45f7d3 fld st(1) */
        /* 45f7d5 fchs  */
        const double t107 = -x[0];
        /* 45f7d7 fcompp  */
        const unsigned t108 = cmpcc(t107, t106);
        /* 45f7d9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t108, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f7db test ah, 0x41 */
        /* 45f7de jne 0x45f7ef */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_45f7ef;
        }
        goto L_45f7e0;
        L_45f7fb: COVX(0x45f7fb);
        /* 45f7fb fld dword ptr [ebp + 0x6c] */
        const double t109 = (double)ldf((gp(g, ebp) + 0x6c));
        /* 45f7fe fxch st(1) */
        /* 45f800 fchs  */
        const double t110 = -x[0];
        /* 45f802 fcompp  */
        const unsigned t111 = cmpcc(t110, t109);
        /* 45f804 fnstsw ax */
        ax_sw = X86C_FNSTSW(t111, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 45f806 test ah, 0x5 */
        /* 45f809 jp 0x45f81c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_45f81c;
        }
        goto L_45f80b;
        L_45f7e0: COVX(0x45f7e0);
        /* 45f7e0 fstp st(1) */
        /* 45f7e2 fstp st(0) */
        /* 45f7e4 fld dword ptr [ebp + 0x6c] */
        const double t112 = (double)ldf((gp(g, ebp) + 0x6c));
        /* 45f7e7 fchs  */
        const double t113 = -t112;
        /* 45f7e9 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t113);
        /* 45f7ed jmp 0x45f81c */
        goto L_45f81c;
        L_45f80b: COVX(0x45f80b);
        /* 45f80b fld dword ptr [ebp + 0x6c] */
        const double t114 = (double)ldf((gp(g, ebp) + 0x6c));
        /* 45f80e fchs  */
        const double t115 = -t114;
        /* 45f810 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t115);
        /* 45f814 jmp 0x45f81c */
        goto L_45f81c;
    
out:
    X86C_EPILOGUE
}
void *sub_45f4d0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x45F4D0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_45f4d0(s, g, SELF, 1); else body_45f4d0(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_461090(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_461090: COVX(0x461090);
        /* 461090 sub esp, 0x1c */
        const uint32_t t0 = (uint32_t)(esp - 0x1cu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 461093 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 461094 mov ebp, dword ptr [esp + 0x24] */
        ebp = rd32((gp(g, esp) + 0x24));
        /* 461098 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 461099 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 46109a mov edi, eax */
        edi = eax;
        /* 46109c mov eax, dword ptr [ebx + 0x94] */
        eax = rd32((gp(g, ebx) + 0x94));
        /* 4610a2 test eax, eax */
        const uint32_t t5 = (eax & eax);
        /* 4610a4 jne 0x4610b5 */
        if (t5 != 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_4610b5;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_4610a6;
        L_4610b5: COVX(0x4610b5);
        /* 4610b5 mov edx, dword ptr [eax + 0x38] */
        edx = rd32((gp(g, eax) + 0x38));
        /* 4610b8 mov dword ptr [esp + 0x18], edx */
        wr32((gp(g, esp) + 0x18), edx);
        /* 4610bc mov edx, ebx */
        edx = ebx;
        /* 4610be call 0x45a2e0 */
        CALL(sub_45a2e0, 0x45a2e0u, 0x4610c3u, 0, 0);
        /* 4610c3 test eax, 0x400 */
        const uint32_t t6 = (eax & 0x400u);
        /* 4610c8 jne 0x4610f1 */
        if (t6 != 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_4610f1;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_4610ca;
        L_4610a6: COVX(0x4610a6);
        /* 4610a6 mov eax, dword ptr [edi + 0x2c] */
        eax = rd32((gp(g, edi) + 0x2c));
        /* 4610a9 mov ecx, dword ptr [eax + 0xa4] */
        ecx = rd32((gp(g, eax) + 0xa4));
        /* 4610af mov eax, dword ptr [ecx + 0x9c] */
        eax = rd32((gp(g, ecx) + 0x9c));
        goto L_4610b5;
        L_4610f1: COVX(0x4610f1);
        /* 4610f1 fld dword ptr [ebx + 0x64] */
        const double t7 = (double)ldf((gp(g, ebx) + 0x64));
        /* 4610f4 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t7);
        /* 4610f8 fld dword ptr [ebx + 0x58] */
        const double t8 = (double)ldf((gp(g, ebx) + 0x58));
        /* 4610fb fadd dword ptr [ebx + 0x64] */
        const double t9 = R(t8 + (double)ldf((gp(g, ebx) + 0x64)));
        /* 4610fe fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t9);
        /* 461102 fld dword ptr [esp + 0x14] */
        const double t10 = (double)ldf((gp(g, esp) + 0x14));
        /* 461106 fst dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)t10);
        /* 461109 fld dword ptr [0x8af004] */
        const double t11 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 46110f fld dword ptr [esp + 0x10] */
        const double t12 = (double)ldf((gp(g, esp) + 0x10));
        /* 461113 fcom st(1) */
        const unsigned t13 = cmpcc(t12, t11);
        /* 461115 fnstsw ax */
        ax_sw = X86C_FNSTSW(t13, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 461117 fld qword ptr [0x905030] */
        const double t14 = ldd(g + (uint32_t)(0x905030u));
        /* 46111d fld qword ptr [0x904f80] */
        const double t15 = ldd(g + (uint32_t)(0x904f80u));
        /* 461123 fld dword ptr [0x116c6ec] */
        const double t16 = (double)ldf(g + (uint32_t)(0x116c6ecu));
        /* 461129 test ah, 0x41 */
        /* 46112c jne 0x461165 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t16; const double n1_ = t15; const double n2_ = t14; const double n3_ = t12; const double n4_ = t11; const double n5_ = t10; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_461165;
        }
        { const double n0_ = t16; const double n1_ = t15; const double n2_ = t14; const double n3_ = t12; const double n4_ = t11; const double n5_ = t10; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_46112e;
        L_4610ca: COVX(0x4610ca);
        /* 4610ca fld dword ptr [0x8af004] */
        const double t17 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4610d0 fst dword ptr [ebx + 0x6c] */
        stf((gp(g, ebx) + 0x6c), (float)t17);
        /* 4610d3 fst dword ptr [ebx + 0x68] */
        stf((gp(g, ebx) + 0x68), (float)t17);
        /* 4610d6 fst dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)t17);
        /* 4610d9 test ebp, ebp */
        const uint32_t t18 = (ebp & ebp);
        /* 4610db je 0x46134b */
        if (t18 == 0) {
        { const double n0_ = t17; x[0] = n0_; }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_46134b;
        }
        { const double n0_ = t17; x[0] = n0_; }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_4610e1;
        L_461165: COVX(0x461165);
        /* 461165 fxch st(3) */
        /* 461167 fcom st(4) */
        const unsigned t19 = cmpcc(x[3], x[4]);
        /* 461169 fnstsw ax */
        ax_sw = X86C_FNSTSW(t19, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46116b test ah, 0x5 */
        /* 46116e jp 0x4611fa */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_4611fa;
        }
        { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_461174;
        L_46112e: COVX(0x46112e);
        /* 46112e fxch st(5) */
        /* 461130 fcom st(4) */
        const unsigned t20 = cmpcc(x[5], x[4]);
        /* 461132 fnstsw ax */
        ax_sw = X86C_FNSTSW(t20, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 461134 test ah, 0x5 */
        /* 461137 jp 0x461144 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[5]; const double n5_ = x[0]; x[0] = n0_; x[5] = n5_; }
        goto L_461144;
        }
        { const double n0_ = x[5]; const double n5_ = x[0]; x[0] = n0_; x[5] = n5_; }
        goto L_461139;
        L_46134b: COVX(0x46134b);
        /* 46134b pop edi */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        edi = t21;
        /* 46134c fstp st(0) */
        /* 46134e pop esi */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        esi = t22;
        /* 46134f pop ebp */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        ebp = t23;
        /* 461350 add esp, 0x1c */
        const uint32_t t24 = (uint32_t)(esp + 0x1cu);
        esp = t24;
        /* 461353 ret  */
        esp += 4;
        goto out;
        L_4610e1: COVX(0x4610e1);
        /* 4610e1 fst dword ptr [ebp + 0x8] */
        stf((gp(g, ebp) + 0x8), (float)x[0]);
        /* 4610e4 fst dword ptr [ebp + 0x4] */
        stf((gp(g, ebp) + 0x4), (float)x[0]);
        /* 4610e7 fstp dword ptr [ebp] */
        stf(gp(g, ebp), (float)x[0]);
        /* 4610ea pop edi */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        edi = t25;
        /* 4610eb pop esi */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        esi = t26;
        /* 4610ec pop ebp */
        const uint32_t t27 = rd32(gp(g, esp));
        esp += 4;
        ebp = t27;
        /* 4610ed add esp, 0x1c */
        const uint32_t t28 = (uint32_t)(esp + 0x1cu);
        esp = t28;
        /* 4610f0 ret  */
        esp += 4;
        goto out;
        L_4611fa: COVX(0x4611fa);
        /* 4611fa fstp st(5) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4611fc;
        L_461174: COVX(0x461174);
        /* 461174 fxch st(5) */
        /* 461176 fcom st(3) */
        const unsigned t29 = cmpcc(x[5], x[3]);
        /* 461178 fnstsw ax */
        ax_sw = X86C_FNSTSW(t29, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46117a test ah, 0x41 */
        /* 46117d jne 0x4611dc */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[5]; const double n5_ = x[0]; x[0] = n0_; x[5] = n5_; }
        goto L_4611dc;
        }
        { const double n0_ = x[5]; const double n5_ = x[0]; x[0] = n0_; x[5] = n5_; }
        goto L_46117f;
        L_461144: COVX(0x461144);
        /* 461144 fxch st(3) */
        /* 461146 fcomp st(2) */
        const unsigned t30 = cmpcc(x[3], x[2]);
        /* 461148 fnstsw ax */
        ax_sw = X86C_FNSTSW(t30, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46114a test ah, 0x1 */
        /* 46114d jne 0x4611f4 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4611f4;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_461153;
        L_461139: COVX(0x461139);
        /* 461139 fstp st(0) */
        /* 46113b fstp st(2) */
        /* 46113d fxch st(2) */
        /* 46113f fst dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)x[4]);
        /* 461142 jmp 0x46118e */
        { const double n0_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[3] = n3_; }
        goto L_46118e;
        L_4611fc: COVX(0x4611fc);
        /* 4611fc fstp st(4) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_4611fe;
        L_4611dc: COVX(0x4611dc);
        /* 4611dc fxch st(5) */
        /* 4611de fcomp st(1) */
        const unsigned t31 = cmpcc(x[5], x[1]);
        /* 4611e0 fnstsw ax */
        ax_sw = X86C_FNSTSW(t31, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4611e2 test ah, 0x41 */
        /* 4611e5 jp 0x4611fc */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4611fc;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4611e7;
        L_46117f: COVX(0x46117f);
        /* 46117f fstp st(0) */
        /* 461181 fstp st(4) */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_461183;
        L_4611f4: COVX(0x4611f4);
        /* 4611f4 fstp st(2) */
        /* 4611f6 fxch st(2) */
        /* 4611f8 jmp 0x46118e */
        { const double n0_ = x[3]; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_46118e;
        L_461153: COVX(0x461153);
        /* 461153 fxch st(2) */
        /* 461155 fcomp st(1) */
        const unsigned t32 = cmpcc(x[2], x[1]);
        /* 461157 fnstsw ax */
        ax_sw = X86C_FNSTSW(t32, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 461159 fxch st(2) */
        /* 46115b test ah, 0x5 */
        /* 46115e jp 0x46118e */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[3]; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_46118e;
        }
        { const double n0_ = x[3]; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_461160;
        L_46118e: COVX(0x46118e);
        /* 46118e mov ax, word ptr [0x1934b70] */
        eax = (eax & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1934b70u))) & 0xFFFFu);
        /* 461194 cmp ax, 0x10 */
        const uint32_t t33 = (eax & 0xFFFFu);
        const uint32_t t34 = 0x10u;
        /* 461198 je 0x461208 */
        if ((uint16_t)t33 == (uint16_t)t34) {
        fl_z = (uint16_t)t33 == (uint16_t)t34; fl_s = ((int16_t)(uint16_t)(t33 - t34) < 0);
        goto L_461208;
        }
        fl_z = (uint16_t)t33 == (uint16_t)t34; fl_s = ((int16_t)(uint16_t)(t33 - t34) < 0);
        goto L_46119a;
        L_4611fe: COVX(0x4611fe);
        /* 4611fe fxch st(1) */
        /* 461200 fxch st(3) */
        /* 461202 fxch st(1) */
        /* 461204 fxch st(2) */
        /* 461206 jmp 0x46118e */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_46118e;
        L_4611e7: COVX(0x4611e7);
        /* 4611e7 fcom st(4) */
        const unsigned t35 = cmpcc(x[0], x[4]);
        /* 4611e9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t35, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4611eb fstp st(4) */
        /* 4611ed test ah, 0x5 */
        /* 4611f0 jp 0x4611fe */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_4611fe;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_4611f2;
        L_461183: COVX(0x461183);
        /* 461183 fxch st(2) */
        /* 461185 fst dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)x[2]);
        /* 461188 fxch st(1) */
        /* 46118a fxch st(3) */
        /* 46118c fxch st(1) */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_46118e;
        L_461160: COVX(0x461160);
        /* 461160 fst dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)x[0]);
        /* 461163 jmp 0x46118e */
        goto L_46118e;
        L_461208: COVX(0x461208);
        /* 461208 fld dword ptr [ebx + 0x64] */
        const double t36 = (double)ldf((gp(g, ebx) + 0x64));
        /* 46120b fcomp st(3) */
        const unsigned t37 = cmpcc(t36, x[2]);
        /* 46120d fnstsw ax */
        ax_sw = X86C_FNSTSW(t37, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46120f test ah, 0x41 */
        /* 461212 jne 0x46121d */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_46121d;
        }
        goto L_461214;
        L_46119a: COVX(0x46119a);
        /* 46119a cmp ax, 0x29 */
        const uint32_t t38 = (eax & 0xFFFFu);
        const uint32_t t39 = 0x29u;
        /* 46119e je 0x461208 */
        if ((uint16_t)t38 == (uint16_t)t39) {
        fl_z = (uint16_t)t38 == (uint16_t)t39; fl_s = ((int16_t)(uint16_t)(t38 - t39) < 0);
        goto L_461208;
        }
        fl_z = (uint16_t)t38 == (uint16_t)t39; fl_s = ((int16_t)(uint16_t)(t38 - t39) < 0);
        goto L_4611a0;
        L_4611f2: COVX(0x4611f2);
        /* 4611f2 jmp 0x461183 */
        goto L_461183;
        L_46121d: COVX(0x46121d);
        /* 46121d fld dword ptr [ebx + 0x64] */
        const double t40 = (double)ldf((gp(g, ebx) + 0x64));
        /* 461220 fcomp st(2) */
        const unsigned t41 = cmpcc(t40, x[1]);
        /* 461222 fnstsw ax */
        ax_sw = X86C_FNSTSW(t41, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 461224 test ah, 0x5 */
        /* 461227 jp 0x461236 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_461236;
        }
        goto L_461229;
        L_461214: COVX(0x461214);
        /* 461214 fld dword ptr [0xb5d144] */
        const double t42 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 46121a fstp dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)t42);
        goto L_46121d;
        L_4611a0: COVX(0x4611a0);
        /* 4611a0 fld dword ptr [ebx + 0xd4] */
        const double t43 = (double)ldf((gp(g, ebx) + 0xd4));
        /* 4611a6 fld dword ptr [ebx + 0x64] */
        const double t44 = (double)ldf((gp(g, ebx) + 0x64));
        /* 4611a9 fcompp  */
        const unsigned t45 = cmpcc(t44, t43);
        /* 4611ab fnstsw ax */
        ax_sw = X86C_FNSTSW(t45, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4611ad test ah, 0x41 */
        /* 4611b0 jne 0x4611bb */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_4611bb;
        }
        goto L_4611b2;
        L_461236: COVX(0x461236);
        /* 461236 fld dword ptr [ebx + 0x5c] */
        const double t46 = (double)ldf((gp(g, ebx) + 0x5c));
        /* 461239 fadd dword ptr [ebx + 0x68] */
        const double t47 = R(t46 + (double)ldf((gp(g, ebx) + 0x68)));
        /* 46123c fstp dword ptr [ebx + 0x68] */
        stf((gp(g, ebx) + 0x68), (float)t47);
        /* 46123f fld dword ptr [ebx + 0x6c] */
        const double t48 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 461242 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t48);
        /* 461246 fld dword ptr [ebx + 0x60] */
        const double t49 = (double)ldf((gp(g, ebx) + 0x60));
        /* 461249 fadd dword ptr [ebx + 0x6c] */
        const double t50 = R(t49 + (double)ldf((gp(g, ebx) + 0x6c)));
        /* 46124c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t50);
        /* 461250 fld dword ptr [esp + 0x14] */
        const double t51 = (double)ldf((gp(g, esp) + 0x14));
        /* 461254 fst dword ptr [ebx + 0x6c] */
        stf((gp(g, ebx) + 0x6c), (float)t51);
        /* 461257 fld dword ptr [esp + 0x10] */
        const double t52 = (double)ldf((gp(g, esp) + 0x10));
        /* 46125b fcom st(2) */
        const unsigned t53 = cmpcc(t52, x[0]);
        /* 46125d fnstsw ax */
        ax_sw = X86C_FNSTSW(t53, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46125f test ah, 0x41 */
        /* 461262 jne 0x461297 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t52; const double n1_ = t51; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_461297;
        }
        { const double n0_ = t52; const double n1_ = t51; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_461264;
        L_461229: COVX(0x461229);
        /* 461229 fld dword ptr [0x109dff4] */
        const double t54 = (double)ldf(g + (uint32_t)(0x109dff4u));
        /* 46122f fstp dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)t54);
        /* 461232 jmp 0x461236 */
        goto L_461236;
        L_4611bb: COVX(0x4611bb);
        /* 4611bb fld dword ptr [ebx + 0xd4] */
        const double t55 = (double)ldf((gp(g, ebx) + 0xd4));
        /* 4611c1 fchs  */
        const double t56 = -t55;
        /* 4611c3 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t56);
        /* 4611c7 fld dword ptr [esp + 0x14] */
        const double t57 = (double)ldf((gp(g, esp) + 0x14));
        /* 4611cb fld dword ptr [ebx + 0x64] */
        const double t58 = (double)ldf((gp(g, ebx) + 0x64));
        /* 4611ce fcomp st(1) */
        const unsigned t59 = cmpcc(t58, t57);
        /* 4611d0 fnstsw ax */
        ax_sw = X86C_FNSTSW(t59, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4611d2 test ah, 0x5 */
        /* 4611d5 jp 0x461234 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t57; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_461234;
        }
        { const double n0_ = t57; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4611d7;
        L_4611b2: COVX(0x4611b2);
        /* 4611b2 fld dword ptr [ebx + 0xd4] */
        const double t60 = (double)ldf((gp(g, ebx) + 0xd4));
        /* 4611b8 fstp dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)t60);
        goto L_4611bb;
        L_461297: COVX(0x461297);
        /* 461297 fstp st(4) */
        /* 461299 fxch st(3) */
        /* 46129b fcom st(1) */
        const unsigned t61 = cmpcc(x[0], x[2]);
        /* 46129d fnstsw ax */
        ax_sw = X86C_FNSTSW(t61, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46129f test ah, 0x5 */
        /* 4612a2 jp 0x4612d9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[1]; const double n4_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4612d9;
        }
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[1]; const double n4_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4612a4;
        L_461264: COVX(0x461264);
        /* 461264 fstp st(3) */
        /* 461266 fstp st(4) */
        /* 461268 fcom st(3) */
        const unsigned t62 = cmpcc(x[2], x[1]);
        /* 46126a fnstsw ax */
        ax_sw = X86C_FNSTSW(t62, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46126c test ah, 0x41 */
        /* 46126f jne 0x46127c */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[2]; const double n1_ = x[0]; const double n2_ = x[4]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_46127c;
        }
        { const double n0_ = x[2]; const double n1_ = x[0]; const double n2_ = x[4]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_461271;
        L_461234: COVX(0x461234);
        /* 461234 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_461236;
        L_4611d7: COVX(0x4611d7);
        /* 4611d7 fstp dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)x[0]);
        /* 4611da jmp 0x461236 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_461236;
        L_4612d9: COVX(0x4612d9);
        /* 4612d9 fstp st(1) */
        /* 4612db fstp st(2) */
        /* 4612dd fstp st(1) */
        /* 4612df jmp 0x4612e3 */
        { const double n0_ = x[2]; const double n1_ = x[4]; x[0] = n0_; x[1] = n1_; }
        goto L_4612e3;
        L_4612a4: COVX(0x4612a4);
        /* 4612a4 fxch st(4) */
        /* 4612a6 fcomp st(3) */
        const unsigned t63 = cmpcc(x[4], x[3]);
        /* 4612a8 fnstsw ax */
        ax_sw = X86C_FNSTSW(t63, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4612aa test ah, 0x5 */
        /* 4612ad jp 0x4612ba */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_4612ba;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_4612af;
        L_46127c: COVX(0x46127c);
        /* 46127c fxch st(1) */
        /* 46127e fcomp st(2) */
        const unsigned t64 = cmpcc(x[1], x[2]);
        /* 461280 fnstsw ax */
        ax_sw = X86C_FNSTSW(t64, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 461282 test ah, 0x1 */
        /* 461285 jne 0x4612d3 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n1_ = x[2]; const double n2_ = x[3]; x[1] = n1_; x[2] = n2_; }
        goto L_4612d3;
        }
        { const double n1_ = x[2]; const double n2_ = x[3]; x[1] = n1_; x[2] = n2_; }
        goto L_461287;
        L_461271: COVX(0x461271);
        /* 461271 fstp st(3) */
        /* 461273 fstp st(0) */
        /* 461275 fstp st(0) */
        /* 461277 fstp dword ptr [ebx + 0x6c] */
        stf((gp(g, ebx) + 0x6c), (float)x[0]);
        /* 46127a jmp 0x4612e7 */
        goto L_4612e7;
        L_4612e3: COVX(0x4612e3);
        /* 4612e3 fstp st(0) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4612e5;
        L_4612ba: COVX(0x4612ba);
        /* 4612ba fxch st(3) */
        /* 4612bc fcomp st(1) */
        const unsigned t65 = cmpcc(x[3], x[1]);
        /* 4612be fnstsw ax */
        ax_sw = X86C_FNSTSW(t65, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4612c0 test ah, 0x41 */
        /* 4612c3 jp 0x4612e1 */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_4612e1;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_4612c5;
        L_4612af: COVX(0x4612af);
        /* 4612af fstp st(2) */
        /* 4612b1 fstp st(2) */
        /* 4612b3 fstp st(1) */
        /* 4612b5 fstp dword ptr [ebx + 0x6c] */
        stf((gp(g, ebx) + 0x6c), (float)x[0]);
        /* 4612b8 jmp 0x4612e7 */
        goto L_4612e7;
        L_4612d3: COVX(0x4612d3);
        /* 4612d3 fstp st(0) */
        /* 4612d5 fstp st(1) */
        /* 4612d7 jmp 0x4612e5 */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4612e5;
        L_461287: COVX(0x461287);
        /* 461287 fxch st(2) */
        /* 461289 fcompp  */
        const unsigned t66 = cmpcc(x[2], x[1]);
        /* 46128b fnstsw ax */
        ax_sw = X86C_FNSTSW(t66, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46128d test ah, 0x5 */
        /* 461290 jp 0x4612e5 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4612e5;
        }
        goto L_461292;
        L_4612e7: COVX(0x4612e7);
        /* 4612e7 mov eax, dword ptr [ebx + 0x64] */
        eax = rd32((gp(g, ebx) + 0x64));
        /* 4612ea mov ecx, dword ptr [ebx + 0x68] */
        ecx = rd32((gp(g, ebx) + 0x68));
        /* 4612ed mov edx, dword ptr [ebx + 0x6c] */
        edx = rd32((gp(g, ebx) + 0x6c));
        /* 4612f0 lea esi, [esp + 0x1c] */
        esi = (uint32_t)(esp + 0x1cu);
        /* 4612f4 mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 4612f8 mov dword ptr [esp + 0x20], ecx */
        wr32((gp(g, esp) + 0x20), ecx);
        /* 4612fc mov dword ptr [esp + 0x24], edx */
        wr32((gp(g, esp) + 0x24), edx);
        /* 461300 call 0x468e70 */
        CALL(sub_468e70, 0x468e70u, 0x461305u, 0, 0);
        /* 461305 mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 461309 mov ecx, dword ptr [esp + 0x20] */
        ecx = rd32((gp(g, esp) + 0x20));
        /* 46130d mov edx, dword ptr [esp + 0x24] */
        edx = rd32((gp(g, esp) + 0x24));
        /* 461311 mov dword ptr [ebp], eax */
        wr32(gp(g, ebp), eax);
        /* 461314 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 461318 mov dword ptr [ebp + 0x4], ecx */
        wr32((gp(g, ebp) + 0x4), ecx);
        /* 46131b mov dword ptr [ebp + 0x8], edx */
        wr32((gp(g, ebp) + 0x8), edx);
        /* 46131e test eax, eax */
        const uint32_t t67 = (eax & eax);
        /* 461320 je 0x461339 */
        if (t67 == 0) {
        fl_z = t67 == 0; fl_s = ((int32_t)t67 < 0);
        goto L_461339;
        }
        fl_z = t67 == 0; fl_s = ((int32_t)t67 < 0);
        goto L_461322;
        L_4612e5: COVX(0x4612e5);
        /* 4612e5 fstp st(0) */
        goto L_4612e7;
        L_4612e1: COVX(0x4612e1);
        /* 4612e1 fstp st(2) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_4612e3;
        L_4612c5: COVX(0x4612c5);
        /* 4612c5 fcompp  */
        const unsigned t68 = cmpcc(x[0], x[1]);
        /* 4612c7 fnstsw ax */
        ax_sw = X86C_FNSTSW(t68, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4612c9 test ah, 0x5 */
        /* 4612cc jp 0x4612e5 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_4612e5;
        }
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_4612ce;
        L_461292: COVX(0x461292);
        /* 461292 fstp dword ptr [ebx + 0x6c] */
        stf((gp(g, ebx) + 0x6c), (float)x[0]);
        /* 461295 jmp 0x4612e7 */
        goto L_4612e7;
        L_461339: COVX(0x461339);
        /* 461339 mov edx, ebx */
        edx = ebx;
        /* 46133b mov ecx, ebp */
        ecx = ebp;
        /* 46133d mov esi, edi */
        esi = edi;
        /* 46133f call 0x460e80 */
        CALL(sub_460e80, 0x460e80u, 0x461344u, 0, 0);
        /* 461344 pop edi */
        const uint32_t t69 = rd32(gp(g, esp));
        esp += 4;
        edi = t69;
        /* 461345 pop esi */
        const uint32_t t70 = rd32(gp(g, esp));
        esp += 4;
        esi = t70;
        /* 461346 pop ebp */
        const uint32_t t71 = rd32(gp(g, esp));
        esp += 4;
        ebp = t71;
        /* 461347 add esp, 0x1c */
        const uint32_t t72 = (uint32_t)(esp + 0x1cu);
        esp = t72;
        /* 46134a ret  */
        esp += 4;
        goto out;
        L_461322: COVX(0x461322);
        /* 461322 fld dword ptr [esp + 0x1c] */
        const double t73 = (double)ldf((gp(g, esp) + 0x1c));
        /* 461326 fstp dword ptr [eax + 0xc] */
        stf((gp(g, eax) + 0xc), (float)t73);
        /* 461329 fld dword ptr [0x8af004] */
        const double t74 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 46132f fstp dword ptr [eax + 0x10] */
        stf((gp(g, eax) + 0x10), (float)t74);
        /* 461332 fld dword ptr [esp + 0x24] */
        const double t75 = (double)ldf((gp(g, esp) + 0x24));
        /* 461336 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t75);
        goto L_461339;
        L_4612ce: COVX(0x4612ce);
        /* 4612ce fstp dword ptr [ebx + 0x6c] */
        stf((gp(g, ebx) + 0x6c), (float)x[0]);
        /* 4612d1 jmp 0x4612e7 */
        goto L_4612e7;
    
out:
    X86C_EPILOGUE
}
void *sub_461090(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x461090U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_461090(s, g, SELF, 1); else body_461090(s, g, SELF, 0);
    return memory;
}
static inline __attribute__((always_inline)) void body_4eb8e0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_4eb8e0: COVX(0x4eb8e0);
        /* 4eb8e0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 4eb8e1 mov ebp, esp */
        ebp = esp;
        /* 4eb8e3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 4eb8e6 cmp dword ptr [0x19ef36c], 0x0 */
        const uint32_t t2 = rd32(g + (uint32_t)(0x19ef36cu));
        const uint32_t t3 = 0x0u;
        /* 4eb8ed push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 4eb8ee push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 4eb8ef jne 0x4eba2d */
        if (t2 != t3) {
        fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
        goto L_4eba2d;
        }
        fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
        goto L_4eb8f5;
        L_4eba2d: COVX(0x4eba2d);
        /* 4eba2d pop edi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        edi = t6;
        /* 4eba2e pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        /* 4eba2f mov esp, ebp */
        esp = ebp;
        /* 4eba31 pop ebp */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        ebp = t8;
        /* 4eba32 ret  */
        esp += 4;
        goto out;
        L_4eb8f5: COVX(0x4eb8f5);
        /* 4eb8f5 call 0x4ecdf0 */
        CALL(sub_4ecdf0, 0x4ecdf0u, 0x4eb8fau, 0, 0);
        /* 4eb8fa xor edi, edi */
        edi = 0u;
        /* 4eb8fc cmp dword ptr [0x1dd946c], edi */
        const uint32_t t9 = rd32(g + (uint32_t)(0x1dd946cu));
        const uint32_t t10 = edi;
        /* 4eb902 mov dword ptr [0x1dd92a0], edi */
        wr32(g + (uint32_t)(0x1dd92a0u), edi);
        /* 4eb908 jle 0x4eb9ca */
        if ((int32_t)t9 <= (int32_t)t10) {
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_4eb9ca;
        }
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_4eb90e;
        L_4eb9ca: COVX(0x4eb9ca);
        /* 4eb9ca mov ecx, dword ptr [0x1dd00d4] */
        ecx = rd32(g + (uint32_t)(0x1dd00d4u));
        /* 4eb9d0 fld1  */
        /* 4eb9d2 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 4eb9d5 mov eax, dword ptr [eax + 0x34] */
        eax = rd32((gp(g, eax) + 0x34));
        /* 4eb9d8 inc dword ptr [0x1dd94ac] */
        const uint32_t t11 = (uint32_t)(rd32(g + (uint32_t)(0x1dd94acu)) + 1u);
        wr32(g + (uint32_t)(0x1dd94acu), t11);
        /* 4eb9de mov dword ptr [eax + 0x14], ecx */
        wr32((gp(g, eax) + 0x14), ecx);
        /* 4eb9e1 mov edx, dword ptr [0x1dd00d8] */
        edx = rd32(g + (uint32_t)(0x1dd00d8u));
        /* 4eb9e7 mov dword ptr [eax + 0x18], edx */
        wr32((gp(g, eax) + 0x18), edx);
        /* 4eb9ea mov ecx, dword ptr [0x1dd00dc] */
        ecx = rd32(g + (uint32_t)(0x1dd00dcu));
        /* 4eb9f0 mov dword ptr [eax + 0x1c], ecx */
        wr32((gp(g, eax) + 0x1c), ecx);
        /* 4eb9f3 mov edx, dword ptr [0x1dd00e0] */
        edx = rd32(g + (uint32_t)(0x1dd00e0u));
        /* 4eb9f9 mov dword ptr [eax + 0x8], edx */
        wr32((gp(g, eax) + 0x8), edx);
        /* 4eb9fc mov ecx, dword ptr [0x1dd00e4] */
        ecx = rd32(g + (uint32_t)(0x1dd00e4u));
        /* 4eba02 mov dword ptr [eax + 0xc], ecx */
        wr32((gp(g, eax) + 0xc), ecx);
        /* 4eba05 mov edx, dword ptr [0x1dd00e8] */
        edx = rd32(g + (uint32_t)(0x1dd00e8u));
        /* 4eba0b fst dword ptr [eax + 0x20] */
        stf((gp(g, eax) + 0x20), (float)1.0);
        /* 4eba0e fst dword ptr [eax + 0x24] */
        stf((gp(g, eax) + 0x24), (float)1.0);
        /* 4eba11 xor esi, esi */
        esi = 0u;
        /* 4eba13 fstp dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)1.0);
        /* 4eba16 mov dword ptr [0x1a5a784], eax */
        wr32(g + (uint32_t)(0x1a5a784u), eax);
        /* 4eba1b mov dword ptr [eax + 0x10], edx */
        wr32((gp(g, eax) + 0x10), edx);
        /* 4eba1e mov dword ptr [0x1dd92a0], 0x0 */
        wr32(g + (uint32_t)(0x1dd92a0u), 0x0u);
        /* 4eba28 call 0x4eb550 */
        CALL(sub_4eb550, 0x4eb550u, 0x4eba2du, 0, 0);
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4eba2d;
        L_4eb90e: COVX(0x4eb90e);
        /* 4eb90e mov eax, edi */
        eax = edi;
        /* 4eb910 call 0x4eca50 */
        CALL(sub_4eca50, 0x4eca50u, 0x4eb915u, 0, 0);
        /* 4eb915 call 0x4eb650 */
        CALL(sub_4eb650, 0x4eb650u, 0x4eb91au, 0, 0);
        /* 4eb91a cmp edi, 0x2 */
        const uint32_t t12 = edi;
        const uint32_t t13 = 0x2u;
        /* 4eb91d jge 0x4eb929 */
        if ((int32_t)t12 >= (int32_t)t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_4eb929;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_4eb91f;
        L_4eb929: COVX(0x4eb929);
        /* 4eb929 call 0x4ee490 */
        CALL(sub_4ee490, 0x4ee490u, 0x4eb92eu, 0, 0);
        /* 4eb92e call 0x4ec520 */
        CALL(sub_4ec520, 0x4ec520u, 0x4eb933u, 0, 0);
        /* 4eb933 cmp dword ptr [0x1dd94ac], 0x0 */
        const uint32_t t14 = rd32(g + (uint32_t)(0x1dd94acu));
        const uint32_t t15 = 0x0u;
        /* 4eb93a je 0x4eb997 */
        if (t14 == t15) {
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_4eb997;
        }
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_4eb93c;
        L_4eb91f: COVX(0x4eb91f);
        /* 4eb91f call 0x4f0680 */
        CALL(sub_4f0680, 0x4f0680u, 0x4eb924u, 0, 0);
        /* 4eb924 call 0x4f0730 */
        CALL(sub_4f0730, 0x4f0730u, 0x4eb929u, 0, 0);
        goto L_4eb929;
        L_4eb997: COVX(0x4eb997);
        /* 4eb997 mov ecx, dword ptr [0x1dd92a0] */
        ecx = rd32(g + (uint32_t)(0x1dd92a0u));
        /* 4eb99d call 0x4ec770 */
        CALL(sub_4ec770, 0x4ec770u, 0x4eb9a2u, 0, 0);
        /* 4eb9a2 call 0x4ecc30 */
        CALL(sub_4ecc30, 0x4ecc30u, 0x4eb9a7u, 0, 0);
        /* 4eb9a7 call 0x4ec920 */
        CALL(sub_4ec920, 0x4ec920u, 0x4eb9acu, 0, 0);
        /* 4eb9ac call 0x4eb6e0 */
        CALL(sub_4eb6e0, 0x4eb6e0u, 0x4eb9b1u, 0, 0);
        /* 4eb9b1 mov edi, dword ptr [0x1dd92a0] */
        edi = rd32(g + (uint32_t)(0x1dd92a0u));
        /* 4eb9b7 inc edi */
        const uint32_t t16 = (uint32_t)(edi + 1u);
        edi = t16;
        /* 4eb9b8 cmp edi, dword ptr [0x1dd946c] */
        const uint32_t t17 = edi;
        const uint32_t t18 = rd32(g + (uint32_t)(0x1dd946cu));
        /* 4eb9be mov dword ptr [0x1dd92a0], edi */
        wr32(g + (uint32_t)(0x1dd92a0u), edi);
        /* 4eb9c4 jl 0x4eb90e */
        if ((int32_t)t17 < (int32_t)t18) {
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_4eb90e;
        }
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_4eb9ca;
        L_4eb93c: COVX(0x4eb93c);
        /* 4eb93c mov eax, dword ptr [0x1dd92a0] */
        eax = rd32(g + (uint32_t)(0x1dd92a0u));
        /* 4eb941 imul eax, eax, 0x24d8 */
        const uint32_t t19 = (uint32_t)(eax * 0x24d8u);
        eax = t19;
        /* 4eb947 mov ecx, dword ptr [eax + 0x1dd0194] */
        ecx = rd32((gp(g, eax) + 0x1dd0194));
        /* 4eb94d imul ecx, ecx, 0x114 */
        const uint32_t t20 = (uint32_t)(ecx * 0x114u);
        ecx = t20;
        /* 4eb953 lea esi, [ecx + eax + 0x1dd12d8] */
        esi = (uint32_t)(ecx + eax + 0x1dd12d8u);
        /* 4eb95a mov ecx, dword ptr [esi + 0xc] */
        ecx = rd32((gp(g, esi) + 0xc));
        /* 4eb95d test ecx, ecx */
        const uint32_t t21 = (ecx & ecx);
        /* 4eb95f je 0x4eb971 */
        if (t21 == 0) {
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_4eb971;
        }
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_4eb961;
        L_4eb971: COVX(0x4eb971);
        /* 4eb971 call 0x4ec520 */
        CALL(sub_4ec520, 0x4ec520u, 0x4eb976u, 0, 0);
        /* 4eb976 call 0x4ec840 */
        CALL(sub_4ec840, 0x4ec840u, 0x4eb97bu, 0, 0);
        /* 4eb97b cmp byte ptr [0x174afeb], 0x0 */
        const uint32_t t22 = (uint32_t)g[(uint32_t)(0x174afebu)];
        const uint32_t t23 = 0x0u;
        /* 4eb982 jne 0x4eb997 */
        if ((uint8_t)t22 != (uint8_t)t23) {
        fl_z = (uint8_t)t22 == (uint8_t)t23; fl_s = ((int8_t)(uint8_t)(t22 - t23) < 0);
        goto L_4eb997;
        }
        fl_z = (uint8_t)t22 == (uint8_t)t23; fl_s = ((int8_t)(uint8_t)(t22 - t23) < 0);
        goto L_4eb984;
        L_4eb961: COVX(0x4eb961);
        /* 4eb961 lea edx, [eax + 0x1dcff40] */
        edx = (uint32_t)(eax + 0x1dcff40u);
        /* 4eb967 push esi */
        const uint32_t t24 = esi;
        esp -= 4; wr32(gp(g, esp), t24);
        /* 4eb968 push edx */
        const uint32_t t25 = edx;
        esp -= 4; wr32(gp(g, esp), t25);
        /* 4eb969 call ecx */
        const uint32_t t26 = ecx;
        CALLI(t26, 0x4eb96bu, 0, 0);
        /* 4eb96b add esp, 0x8 */
        const uint32_t t27 = (uint32_t)(esp + 0x8u);
        esp = t27;
        /* 4eb96e inc dword ptr [esi + 0x8] */
        const uint32_t t28 = (uint32_t)(rd32((gp(g, esi) + 0x8)) + 1u);
        wr32((gp(g, esi) + 0x8), t28);
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_4eb971;
        L_4eb984: COVX(0x4eb984);
        /* 4eb984 cmp dword ptr [0x1dcff04], 0x0 */
        const uint32_t t29 = rd32(g + (uint32_t)(0x1dcff04u));
        const uint32_t t30 = 0x0u;
        /* 4eb98b je 0x4eb997 */
        if (t29 == t30) {
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_4eb997;
        }
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_4eb98d;
        L_4eb98d: COVX(0x4eb98d);
        /* 4eb98d call 0x4ec9a0 */
        CALL(sub_4ec9a0, 0x4ec9a0u, 0x4eb992u, 0, 0);
        /* 4eb992 call 0x4ec520 */
        CALL(sub_4ec520, 0x4ec520u, 0x4eb997u, 0, 0);
        goto L_4eb997;
    
out:
    X86C_EPILOGUE
}
void *sub_4eb8e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4EB8E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (pc24(s)) body_4eb8e0(s, g, SELF, 1); else body_4eb8e0(s, g, SELF, 0);
    return memory;
}
