/* STATUS 2026-10-24 (helper): NOT in runtime/Makefile NATIVE or the Vita CMake RT_SRCS, on purpose. Bit-identical
 *   (snd2_native_diff.sh 600 cases/CW: 0 differ at PC24 and PC53, 4 divide-error cases with equal call logs, 72/73
 *   labels), Vita compile clean (arm-vita-eabi-gcc, CMake flags), make -C runtime test 0 failed. But a host timing of
 *   native vs translated per call (current-pass lean objects, cheap fakes) shows no gain: leaves equal (0x8552B0,
 *   0x8532CC, dispatchers 9-13 ns both), the lock/unlock chain and the SJ operations 25-35 % SLOWER natively (e.g. 0x85512C
 *   75 vs 96 ns; the C-locals model writes and reloads all eight registers around every call, and these functions are
 *   mostly calls). The real hold time of the renderer's locks is the whole render (see the analysis in the helper
 *   report), not these wrappers. Kept for a possible Vita A/B (its per-function counters sa2v_native_snd2_calls give
 *   the SJ / lock call rates on the sound thread). Regenerate: tools/x87sem/difftest/snd2_native_gen.sh; check:
 *   SA2V_LIFT_DIR=<current-pass host objects> tools/timed focused-test "snd2 difftest" -- tools/x87sem/difftest/snd2_native_diff.sh 300 */
/* Native replacements, CRI sound batch 2 (2026-10-24, helper): the CRI stream-joint (SJ) ring-buffer operations and the
 * critical-section lock/unlock chain they use, which the CRI sound thread (guest thread 8, start 0x784760, own core with
 * snd_core=1) runs many times per rendered block while it holds the sound renderer's two critical sections
 * (CriSrObjMaster +0Ch / +58h: the main thread waits for them, evidence/sa2v-vita-04/wait1/log.txt WAIT lines).
 * Functions (each defines sub_X, so the link uses it instead of the translated one):
 *   0x8550EC  SJ ring lock:   if (sj->cs = [eax+8]) 0x852361(cs)            (argument in EAX)
 *   0x853729  SJ ring unlock: if ([eax+8]) 0x85237D(cs)                     (argument in EAX)
 *   0x852361 / 0x85237D  lock / unlock a CRI critical section (0x8522E1 / 0x852321, error report 0x85214E on failure)
 *   0x8522E1 / 0x852321  EnterCriticalSection / LeaveCriticalSection (imports [0x8731EC] / [0x873120]) inside an SEH frame
 *                        (0x7ACBF4 / 0x7ACC39, the translated CRT prolog/epilog)
 *   0x8550FB  SJ reset, 0x85512C GetChunk, 0x8551EA PutChunk (memcpy 0x7AB860), 0x8552B0 UngetChunk (tail jump to 0x853729
 *             inlined), 0x8532CC SJ chunk split, 0x853275 / 0x85328F / 0x8532A5 SJ interface dispatchers (indirect calls
 *             through the SJ object's function table), 0x849910 a float ramp step of the resampler path (ST0 out)
 * Checked bit-identical to the translated code at PC24 (CW 0x007F) and PC53 (CW 0x027F) by
 * tools/x87sem/difftest/snd2_native_diff.sh (registers, guest memory, a log of every call incl. the indirect ones).
 *
 * The bodies after the "generated" marker come from tools/x87sem/difftest/snd2_native_gen.sh (x86c, as in
 * sa2v_native_logic4.c: every memory access is the guest's, in the guest's order, at a 32-bit wrapped guest address).
 * New in this batch (x86c addition): indirect calls (CALLI: __remill_function_call(state, target, memory), as the
 * translated code does).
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
static double r24_wide(double v) {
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
    return ((uint32_t)(b >> 52) & 2047u) - 898u < 251u ? (double)(float)v : r24_wide(v);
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

/* indirect call (register or memory operand): as CALL, through the runtime's dispatcher (target in the state's PC
 * argument), exactly what the translated code does for `call reg` / `call [mem]` */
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

/* Lean wrapper for this batch: none of its functions has an x87 instruction (snd2_native_gen.sh checks the generated
 * bodies), so the x87 state is never read or written here: no SW/CW/ST traffic in the prologue, the epilogue or around
 * calls (the callee's SW and CW stay in the state as it left them, as with the translated code, which does not touch
 * them either). Calls write and read back the eight registers only. Host measurement (2026-10-24, current-pass objects,
 * cheap fakes): with the generic macros above these natives were ~2x slower than the translated code per call. */
#undef X86C_PROLOGUE
#undef X86C_EPILOGUE
#undef CALL
#undef CALLI
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24;
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp);
#define X86C_CALL_(target) do { \
        wr32(g + esp - 4, (ret_)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        target; MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
    } while (0)
#define CALL(fn, va, ret, d0, d1) do { _Static_assert((d0) == 0 && (d1) == 0, "x87 call"); const uint32_t ret_ = (ret); \
        X86C_CALL_(fn(s, (va), g)); } while (0)
#define CALLI(tv, ret, d0, d1) do { _Static_assert((d0) == 0 && (d1) == 0, "x87 call"); const uint32_t tgt_ = (tv), ret_ = (ret); \
        X86C_CALL_(__remill_function_call(s, tgt_, g)); } while (0)

/* direct callees (translated, natives of this file, or natives elsewhere: 0x7AB860 memcpy) */
gfn sub_8550ec, sub_853729, sub_852361, sub_85237d, sub_8522e1, sub_852321, sub_85214e, sub_7acbf4, sub_7acc39,
    sub_7ab860, sub_8290a0;

uint32_t sa2v_native_snd2_calls[16];   /* per-function call counters (debugging) */

/* ==== generated by tools/x87sem/difftest/snd2_native_gen.sh (do not edit below; regenerate) ==== */
static inline __attribute__((always_inline)) void body_8550ec(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_8550ec: COVX(0x8550ec);
        /* 8550ec mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 8550ef test eax, eax */
        const uint32_t t0 = (eax & eax);
        /* 8550f1 je 0x8550fa */
        if (t0 == 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_8550fa;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_8550f3;
        L_8550fa: COVX(0x8550fa);
        /* 8550fa ret  */
        esp += 4;
        goto out;
        L_8550f3: COVX(0x8550f3);
        /* 8550f3 push eax */
        const uint32_t t1 = eax;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 8550f4 call 0x852361 */
        CALL(sub_852361, 0x852361u, 0x8550f9u, 0, 0);
        /* 8550f9 pop ecx */
        const uint32_t t2 = rd32(gp(g, esp));
        esp += 4;
        ecx = t2;
        goto L_8550fa;
    
out:
    X86C_EPILOGUE
}
void *sub_8550ec(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x8550ECU; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_8550ec(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[0]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_853729(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_853729: COVX(0x853729);
        /* 853729 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 85372c test eax, eax */
        const uint32_t t0 = (eax & eax);
        /* 85372e je 0x853737 */
        if (t0 == 0) {
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_853737;
        }
        fl_z = t0 == 0; fl_s = ((int32_t)t0 < 0);
        goto L_853730;
        L_853737: COVX(0x853737);
        /* 853737 ret  */
        esp += 4;
        goto out;
        L_853730: COVX(0x853730);
        /* 853730 push eax */
        const uint32_t t1 = eax;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 853731 call 0x85237d */
        CALL(sub_85237d, 0x85237du, 0x853736u, 0, 0);
        /* 853736 pop ecx */
        const uint32_t t2 = rd32(gp(g, esp));
        esp += 4;
        ecx = t2;
        goto L_853737;
    
out:
    X86C_EPILOGUE
}
void *sub_853729(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x853729U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_853729(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[1]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_852361(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_852361: COVX(0x852361);
        /* 852361 push dword ptr [esp + 0x4] */
        const uint32_t t0 = rd32((gp(g, esp) + 0x4));
        esp -= 4; wr32(gp(g, esp), t0);
        /* 852365 call 0x8522e1 */
        CALL(sub_8522e1, 0x8522e1u, 0x85236au, 0, 0);
        /* 85236a test eax, eax */
        const uint32_t t1 = (eax & eax);
        /* 85236c pop ecx */
        const uint32_t t2 = rd32(gp(g, esp));
        esp += 4;
        ecx = t2;
        /* 85236d jne 0x85237c */
        if (t1 != 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_85237c;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_85236f;
        L_85237c: COVX(0x85237c);
        /* 85237c ret  */
        esp += 4;
        goto out;
        L_85236f: COVX(0x85236f);
        /* 85236f push 0x89a418 */
        const uint32_t t3 = 0x89a418u;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 852374 push eax */
        const uint32_t t4 = eax;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 852375 call 0x85214e */
        CALL(sub_85214e, 0x85214eu, 0x85237au, 0, 0);
        /* 85237a pop ecx */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        ecx = t5;
        /* 85237b pop ecx */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        ecx = t6;
        goto L_85237c;
    
out:
    X86C_EPILOGUE
}
void *sub_852361(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x852361U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_852361(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[2]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_85237d(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_85237d: COVX(0x85237d);
        /* 85237d push dword ptr [esp + 0x4] */
        const uint32_t t0 = rd32((gp(g, esp) + 0x4));
        esp -= 4; wr32(gp(g, esp), t0);
        /* 852381 call 0x852321 */
        CALL(sub_852321, 0x852321u, 0x852386u, 0, 0);
        /* 852386 test eax, eax */
        const uint32_t t1 = (eax & eax);
        /* 852388 pop ecx */
        const uint32_t t2 = rd32(gp(g, esp));
        esp += 4;
        ecx = t2;
        /* 852389 jne 0x852398 */
        if (t1 != 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_852398;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_85238b;
        L_852398: COVX(0x852398);
        /* 852398 ret  */
        esp += 4;
        goto out;
        L_85238b: COVX(0x85238b);
        /* 85238b push 0x89a450 */
        const uint32_t t3 = 0x89a450u;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 852390 push eax */
        const uint32_t t4 = eax;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 852391 call 0x85214e */
        CALL(sub_85214e, 0x85214eu, 0x852396u, 0, 0);
        /* 852396 pop ecx */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        ecx = t5;
        /* 852397 pop ecx */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        ecx = t6;
        goto L_852398;
    
out:
    X86C_EPILOGUE
}
void *sub_85237d(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x85237DU; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_85237d(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[3]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_8522e1(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_8522e1: COVX(0x8522e1);
        /* 8522e1 push 0x8 */
        const uint32_t t0 = 0x8u;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 8522e3 push 0x910f10 */
        const uint32_t t1 = 0x910f10u;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 8522e8 call 0x7acbf4 */
        CALL(sub_7acbf4, 0x7acbf4u, 0x8522edu, 0, 0);
        /* 8522ed xor esi, esi */
        esi = 0u;
        /* 8522ef inc esi */
        const uint32_t t2 = (uint32_t)(esi + 1u);
        esi = t2;
        /* 8522f0 cmp dword ptr [ebp + 0x8], 0x0 */
        const uint32_t t3 = rd32((gp(g, ebp) + 0x8));
        const uint32_t t4 = 0x0u;
        /* 8522f4 jne 0x8522fa */
        if (t3 != t4) {
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_8522fa;
        }
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_8522f6;
        L_8522fa: COVX(0x8522fa);
        /* 8522fa and dword ptr [ebp - 0x4], 0x0 */
        const uint32_t t5 = (uint32_t)(rd32((gp(g, ebp) - 0x4)) & 0x0u);
        wr32((gp(g, ebp) - 0x4), t5);
        /* 8522fe push dword ptr [ebp + 0x8] */
        const uint32_t t6 = rd32((gp(g, ebp) + 0x8));
        esp -= 4; wr32(gp(g, esp), t6);
        /* 852301 call dword ptr [0x8731ec] */
        const uint32_t t7 = rd32(g + (uint32_t)(0x8731ecu));
        CALLI(t7, 0x852307u, 0, 0);
        /* 852307 jmp 0x852312 */
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_852312;
        L_8522f6: COVX(0x8522f6);
        /* 8522f6 xor eax, eax */
        eax = 0u;
        /* 8522f8 jmp 0x85231b */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_85231b;
        L_852312: COVX(0x852312);
        /* 852312 mov dword ptr [ebp - 0x4], 0xfffffffe */
        wr32((gp(g, ebp) - 0x4), 0xfffffffeu);
        /* 852319 mov eax, esi */
        eax = esi;
        goto L_85231b;
        L_85231b: COVX(0x85231b);
        /* 85231b call 0x7acc39 */
        CALL(sub_7acc39, 0x7acc39u, 0x852320u, 0, 0);
        /* 852320 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_8522e1(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x8522E1U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_8522e1(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[4]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_852321(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_852321: COVX(0x852321);
        /* 852321 push 0x8 */
        const uint32_t t0 = 0x8u;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 852323 push 0x910f30 */
        const uint32_t t1 = 0x910f30u;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 852328 call 0x7acbf4 */
        CALL(sub_7acbf4, 0x7acbf4u, 0x85232du, 0, 0);
        /* 85232d xor esi, esi */
        esi = 0u;
        /* 85232f inc esi */
        const uint32_t t2 = (uint32_t)(esi + 1u);
        esi = t2;
        /* 852330 cmp dword ptr [ebp + 0x8], 0x0 */
        const uint32_t t3 = rd32((gp(g, ebp) + 0x8));
        const uint32_t t4 = 0x0u;
        /* 852334 jne 0x85233a */
        if (t3 != t4) {
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_85233a;
        }
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_852336;
        L_85233a: COVX(0x85233a);
        /* 85233a and dword ptr [ebp - 0x4], 0x0 */
        const uint32_t t5 = (uint32_t)(rd32((gp(g, ebp) - 0x4)) & 0x0u);
        wr32((gp(g, ebp) - 0x4), t5);
        /* 85233e push dword ptr [ebp + 0x8] */
        const uint32_t t6 = rd32((gp(g, ebp) + 0x8));
        esp -= 4; wr32(gp(g, esp), t6);
        /* 852341 call dword ptr [0x873120] */
        const uint32_t t7 = rd32(g + (uint32_t)(0x873120u));
        CALLI(t7, 0x852347u, 0, 0);
        /* 852347 jmp 0x852352 */
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_852352;
        L_852336: COVX(0x852336);
        /* 852336 xor eax, eax */
        eax = 0u;
        /* 852338 jmp 0x85235b */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_85235b;
        L_852352: COVX(0x852352);
        /* 852352 mov dword ptr [ebp - 0x4], 0xfffffffe */
        wr32((gp(g, ebp) - 0x4), 0xfffffffeu);
        /* 852359 mov eax, esi */
        eax = esi;
        goto L_85235b;
        L_85235b: COVX(0x85235b);
        /* 85235b call 0x7acc39 */
        CALL(sub_7acc39, 0x7acc39u, 0x852360u, 0, 0);
        /* 852360 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_852321(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x852321U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_852321(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[5]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_8550fb(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_8550fb: COVX(0x8550fb);
        /* 8550fb push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 8550fc mov esi, dword ptr [esp + 0x8] */
        esi = rd32((gp(g, esp) + 0x8));
        /* 855100 mov eax, esi */
        eax = esi;
        /* 855102 call 0x8550ec */
        CALL(sub_8550ec, 0x8550ecu, 0x855107u, 0, 0);
        /* 855107 mov ecx, dword ptr [esi + 0x24] */
        ecx = rd32((gp(g, esi) + 0x24));
        /* 85510a xor eax, eax */
        eax = 0u;
        /* 85510c mov dword ptr [esi + 0x10], eax */
        wr32((gp(g, esi) + 0x10), eax);
        /* 85510f mov dword ptr [esi + 0x18], eax */
        wr32((gp(g, esi) + 0x18), eax);
        /* 855112 mov dword ptr [esi + 0x1c], eax */
        wr32((gp(g, esi) + 0x1c), eax);
        /* 855115 mov dword ptr [esi + 0x2c], eax */
        wr32((gp(g, esi) + 0x2c), eax);
        /* 855118 mov dword ptr [esi + 0x30], eax */
        wr32((gp(g, esi) + 0x30), eax);
        /* 85511b mov dword ptr [esi + 0x34], eax */
        wr32((gp(g, esi) + 0x34), eax);
        /* 85511e mov dword ptr [esi + 0x38], eax */
        wr32((gp(g, esi) + 0x38), eax);
        /* 855121 mov dword ptr [esi + 0x14], ecx */
        wr32((gp(g, esi) + 0x14), ecx);
        /* 855124 mov eax, esi */
        eax = esi;
        /* 855126 pop esi */
        const uint32_t t1 = rd32(gp(g, esp));
        esp += 4;
        esi = t1;
        /* 855127 jmp 0x853729 */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_853729;
        L_853729: COVX(0x853729);
        /* 853729 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 85372c test eax, eax */
        const uint32_t t2 = (eax & eax);
        /* 85372e je 0x853737 */
        if (t2 == 0) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_853737;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_853730;
        L_853737: COVX(0x853737);
        /* 853737 ret  */
        esp += 4;
        goto out;
        L_853730: COVX(0x853730);
        /* 853730 push eax */
        const uint32_t t3 = eax;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 853731 call 0x85237d */
        CALL(sub_85237d, 0x85237du, 0x853736u, 0, 0);
        /* 853736 pop ecx */
        const uint32_t t4 = rd32(gp(g, esp));
        esp += 4;
        ecx = t4;
        goto L_853737;
    
out:
    X86C_EPILOGUE
}
void *sub_8550fb(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x8550FBU; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_8550fb(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[6]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_85512c(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_85512c: COVX(0x85512c);
        /* 85512c push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 85512d mov ebp, esp */
        ebp = esp;
        /* 85512f push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 855130 mov esi, dword ptr [ebp + 0x8] */
        esi = rd32((gp(g, ebp) + 0x8));
        /* 855133 mov eax, esi */
        eax = esi;
        /* 855135 call 0x8550ec */
        CALL(sub_8550ec, 0x8550ecu, 0x85513au, 0, 0);
        /* 85513a xor ecx, ecx */
        ecx = 0u;
        /* 85513c cmp dword ptr [ebp + 0xc], ecx */
        const uint32_t t2 = rd32((gp(g, ebp) + 0xc));
        const uint32_t t3 = ecx;
        /* 85513f jne 0x85518a */
        if (t2 != t3) {
        fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
        goto L_85518a;
        }
        fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
        goto L_855141;
        L_85518a: COVX(0x85518a);
        /* 85518a cmp dword ptr [ebp + 0xc], 0x1 */
        const uint32_t t4 = rd32((gp(g, ebp) + 0xc));
        const uint32_t t5 = 0x1u;
        /* 85518e jne 0x8551d9 */
        if (t4 != t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_8551d9;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_855190;
        L_855141: COVX(0x855141);
        /* 855141 mov eax, dword ptr [esi + 0x28] */
        eax = rd32((gp(g, esi) + 0x28));
        /* 855144 sub eax, dword ptr [esi + 0x18] */
        const uint32_t t6 = (uint32_t)(eax - rd32((gp(g, esi) + 0x18)));
        const uint32_t t7 = eax;
        eax = t6;
        /* 855147 mov ecx, dword ptr [esi + 0x24] */
        ecx = rd32((gp(g, esi) + 0x24));
        /* 85514a add eax, ecx */
        const uint32_t t8 = (uint32_t)(eax + ecx);
        eax = t8;
        /* 85514c mov ecx, dword ptr [esi + 0x14] */
        ecx = rd32((gp(g, esi) + 0x14));
        /* 85514f cmp ecx, eax */
        const uint32_t t9 = ecx;
        const uint32_t t10 = eax;
        /* 855151 jae 0x855155 */
        if (t9 >= t10) {
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_855155;
        }
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_855153;
        L_8551d9: COVX(0x8551d9);
        /* 8551d9 mov eax, dword ptr [ebp + 0x14] */
        eax = rd32((gp(g, ebp) + 0x14));
        /* 8551dc mov dword ptr [eax + 0x4], ecx */
        wr32((gp(g, eax) + 0x4), ecx);
        /* 8551df mov dword ptr [eax], ecx */
        wr32(gp(g, eax), ecx);
        goto L_8551e1;
        L_855190: COVX(0x855190);
        /* 855190 mov eax, dword ptr [esi + 0x28] */
        eax = rd32((gp(g, esi) + 0x28));
        /* 855193 sub eax, dword ptr [esi + 0x1c] */
        const uint32_t t11 = (uint32_t)(eax - rd32((gp(g, esi) + 0x1c)));
        const uint32_t t12 = eax;
        eax = t11;
        /* 855196 mov ecx, dword ptr [esi + 0x24] */
        ecx = rd32((gp(g, esi) + 0x24));
        /* 855199 add eax, ecx */
        const uint32_t t13 = (uint32_t)(eax + ecx);
        eax = t13;
        /* 85519b mov ecx, dword ptr [esi + 0x10] */
        ecx = rd32((gp(g, esi) + 0x10));
        /* 85519e cmp ecx, eax */
        const uint32_t t14 = ecx;
        const uint32_t t15 = eax;
        /* 8551a0 jae 0x8551a4 */
        if (t14 >= t15) {
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_8551a4;
        }
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_8551a2;
        L_855155: COVX(0x855155);
        /* 855155 mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 855158 cmp eax, edx */
        const uint32_t t16 = eax;
        const uint32_t t17 = edx;
        /* 85515a mov ecx, dword ptr [ebp + 0x14] */
        ecx = rd32((gp(g, ebp) + 0x14));
        /* 85515d mov dword ptr [ecx + 0x4], eax */
        wr32((gp(g, ecx) + 0x4), eax);
        /* 855160 jae 0x855164 */
        if (t16 >= t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_855164;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_855162;
        L_855153: COVX(0x855153);
        /* 855153 mov eax, ecx */
        eax = ecx;
        goto L_855155;
        L_8551e1: COVX(0x8551e1);
        /* 8551e1 mov eax, esi */
        eax = esi;
        /* 8551e3 pop esi */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        esi = t18;
        /* 8551e4 pop ebp */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        ebp = t19;
        /* 8551e5 jmp 0x853729 */
        goto L_853729;
        L_8551a4: COVX(0x8551a4);
        /* 8551a4 mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 8551a7 cmp eax, edx */
        const uint32_t t20 = eax;
        const uint32_t t21 = edx;
        /* 8551a9 mov ecx, dword ptr [ebp + 0x14] */
        ecx = rd32((gp(g, ebp) + 0x14));
        /* 8551ac mov dword ptr [ecx + 0x4], eax */
        wr32((gp(g, ecx) + 0x4), eax);
        /* 8551af jae 0x8551b3 */
        if (t20 >= t21) {
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_8551b3;
        }
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_8551b1;
        L_8551a2: COVX(0x8551a2);
        /* 8551a2 mov eax, ecx */
        eax = ecx;
        goto L_8551a4;
        L_855164: COVX(0x855164);
        /* 855164 mov dword ptr [ecx + 0x4], edx */
        wr32((gp(g, ecx) + 0x4), edx);
        /* 855167 mov eax, dword ptr [esi + 0x20] */
        eax = rd32((gp(g, esi) + 0x20));
        /* 85516a add eax, dword ptr [esi + 0x18] */
        const uint32_t t22 = (uint32_t)(eax + rd32((gp(g, esi) + 0x18)));
        eax = t22;
        /* 85516d mov dword ptr [ecx], eax */
        wr32(gp(g, ecx), eax);
        /* 85516f mov eax, dword ptr [esi + 0x18] */
        eax = rd32((gp(g, esi) + 0x18));
        /* 855172 add eax, edx */
        const uint32_t t23 = (uint32_t)(eax + edx);
        eax = t23;
        /* 855174 xor edx, edx */
        edx = 0u;
        /* 855176 div dword ptr [esi + 0x24] */
        const uint32_t t24 = rd32((gp(g, esi) + 0x24));
        const uint64_t t25 = ((uint64_t)edx << 32) | eax;
        if (t24 == 0 || t25 / t24 > 0xFFFFFFFFull) { X86C_DIVERR(0x855179u); }
        eax = (uint32_t)(t25 / t24); edx = (uint32_t)(t25 % t24);
        /* 855179 mov dword ptr [esi + 0x18], edx */
        wr32((gp(g, esi) + 0x18), edx);
        /* 85517c mov eax, dword ptr [ecx + 0x4] */
        eax = rd32((gp(g, ecx) + 0x4));
        /* 85517f sub dword ptr [esi + 0x14], eax */
        const uint32_t t26 = (uint32_t)(rd32((gp(g, esi) + 0x14)) - eax);
        const uint32_t t27 = rd32((gp(g, esi) + 0x14));
        wr32((gp(g, esi) + 0x14), t26);
        /* 855182 mov eax, dword ptr [ecx + 0x4] */
        eax = rd32((gp(g, ecx) + 0x4));
        /* 855185 add dword ptr [esi + 0x2c], eax */
        const uint32_t t28 = (uint32_t)(rd32((gp(g, esi) + 0x2c)) + eax);
        wr32((gp(g, esi) + 0x2c), t28);
        /* 855188 jmp 0x8551e1 */
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_8551e1;
        L_855162: COVX(0x855162);
        /* 855162 mov edx, eax */
        edx = eax;
        goto L_855164;
        L_853729: COVX(0x853729);
        /* 853729 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 85372c test eax, eax */
        const uint32_t t29 = (eax & eax);
        /* 85372e je 0x853737 */
        if (t29 == 0) {
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_853737;
        }
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_853730;
        L_8551b3: COVX(0x8551b3);
        /* 8551b3 mov dword ptr [ecx + 0x4], edx */
        wr32((gp(g, ecx) + 0x4), edx);
        /* 8551b6 mov eax, dword ptr [esi + 0x20] */
        eax = rd32((gp(g, esi) + 0x20));
        /* 8551b9 add eax, dword ptr [esi + 0x1c] */
        const uint32_t t30 = (uint32_t)(eax + rd32((gp(g, esi) + 0x1c)));
        eax = t30;
        /* 8551bc mov dword ptr [ecx], eax */
        wr32(gp(g, ecx), eax);
        /* 8551be mov eax, dword ptr [esi + 0x1c] */
        eax = rd32((gp(g, esi) + 0x1c));
        /* 8551c1 add eax, edx */
        const uint32_t t31 = (uint32_t)(eax + edx);
        eax = t31;
        /* 8551c3 xor edx, edx */
        edx = 0u;
        /* 8551c5 div dword ptr [esi + 0x24] */
        const uint32_t t32 = rd32((gp(g, esi) + 0x24));
        const uint64_t t33 = ((uint64_t)edx << 32) | eax;
        if (t32 == 0 || t33 / t32 > 0xFFFFFFFFull) { X86C_DIVERR(0x8551c8u); }
        eax = (uint32_t)(t33 / t32); edx = (uint32_t)(t33 % t32);
        /* 8551c8 mov dword ptr [esi + 0x1c], edx */
        wr32((gp(g, esi) + 0x1c), edx);
        /* 8551cb mov eax, dword ptr [ecx + 0x4] */
        eax = rd32((gp(g, ecx) + 0x4));
        /* 8551ce sub dword ptr [esi + 0x10], eax */
        const uint32_t t34 = (uint32_t)(rd32((gp(g, esi) + 0x10)) - eax);
        const uint32_t t35 = rd32((gp(g, esi) + 0x10));
        wr32((gp(g, esi) + 0x10), t34);
        /* 8551d1 mov eax, dword ptr [ecx + 0x4] */
        eax = rd32((gp(g, ecx) + 0x4));
        /* 8551d4 add dword ptr [esi + 0x34], eax */
        const uint32_t t36 = (uint32_t)(rd32((gp(g, esi) + 0x34)) + eax);
        wr32((gp(g, esi) + 0x34), t36);
        /* 8551d7 jmp 0x8551e1 */
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_8551e1;
        L_8551b1: COVX(0x8551b1);
        /* 8551b1 mov edx, eax */
        edx = eax;
        goto L_8551b3;
        L_853737: COVX(0x853737);
        /* 853737 ret  */
        esp += 4;
        goto out;
        L_853730: COVX(0x853730);
        /* 853730 push eax */
        const uint32_t t37 = eax;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 853731 call 0x85237d */
        CALL(sub_85237d, 0x85237du, 0x853736u, 0, 0);
        /* 853736 pop ecx */
        const uint32_t t38 = rd32(gp(g, esp));
        esp += 4;
        ecx = t38;
        goto L_853737;
    
out:
    X86C_EPILOGUE
}
void *sub_85512c(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x85512CU; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_85512c(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[7]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_8551ea(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_8551ea: COVX(0x8551ea);
        /* 8551ea push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 8551eb mov ebp, esp */
        ebp = esp;
        /* 8551ed push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 8551ee push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 8551ef push edi */
        const uint32_t t3 = edi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 8551f0 mov edi, dword ptr [ebp + 0x10] */
        edi = rd32((gp(g, ebp) + 0x10));
        /* 8551f3 mov ebx, dword ptr [edi + 0x4] */
        ebx = rd32((gp(g, edi) + 0x4));
        /* 8551f6 xor ecx, ecx */
        ecx = 0u;
        /* 8551f8 cmp ebx, ecx */
        const uint32_t t4 = ebx;
        const uint32_t t5 = ecx;
        /* 8551fa jbe 0x8552ab */
        if (t4 <= t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_8552ab;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_855200;
        L_8552ab: COVX(0x8552ab);
        /* 8552ab pop edi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        edi = t6;
        /* 8552ac pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        /* 8552ad pop ebx */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        ebx = t8;
        /* 8552ae pop ebp */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        ebp = t9;
        /* 8552af ret  */
        esp += 4;
        goto out;
        L_855200: COVX(0x855200);
        /* 855200 mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 855202 cmp eax, ecx */
        const uint32_t t10 = eax;
        const uint32_t t11 = ecx;
        /* 855204 je 0x8552ab */
        if (t10 == t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_8552ab;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_85520a;
        L_85520a: COVX(0x85520a);
        /* 85520a cmp dword ptr [ebp + 0xc], 0x1 */
        const uint32_t t12 = rd32((gp(g, ebp) + 0xc));
        const uint32_t t13 = 0x1u;
        /* 85520e jne 0x855289 */
        if (t12 != t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_855289;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_855210;
        L_855289: COVX(0x855289);
        /* 855289 cmp dword ptr [ebp + 0xc], ecx */
        const uint32_t t14 = rd32((gp(g, ebp) + 0xc));
        const uint32_t t15 = ecx;
        /* 85528c jne 0x8552a6 */
        if (t14 != t15) {
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_8552a6;
        }
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_85528e;
        L_855210: COVX(0x855210);
        /* 855210 mov esi, dword ptr [ebp + 0x8] */
        esi = rd32((gp(g, ebp) + 0x8));
        /* 855213 mov edx, dword ptr [esi + 0x20] */
        edx = rd32((gp(g, esi) + 0x20));
        /* 855216 mov ecx, dword ptr [esi + 0x28] */
        ecx = rd32((gp(g, esi) + 0x28));
        /* 855219 sub eax, edx */
        const uint32_t t16 = (uint32_t)(eax - edx);
        const uint32_t t17 = eax;
        eax = t16;
        /* 85521b cmp eax, ecx */
        const uint32_t t18 = eax;
        const uint32_t t19 = ecx;
        /* 85521d jae 0x85523a */
        if (t18 >= t19) {
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_85523a;
        }
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_85521f;
        L_8552a6: COVX(0x8552a6);
        /* 8552a6 mov dword ptr [edi + 0x4], ecx */
        wr32((gp(g, edi) + 0x4), ecx);
        /* 8552a9 mov dword ptr [edi], ecx */
        wr32(gp(g, edi), ecx);
        goto L_8552ab;
        L_85528e: COVX(0x85528e);
        /* 85528e mov esi, dword ptr [ebp + 0x8] */
        esi = rd32((gp(g, ebp) + 0x8));
        /* 855291 mov eax, esi */
        eax = esi;
        /* 855293 call 0x8550ec */
        CALL(sub_8550ec, 0x8550ecu, 0x855298u, 0, 0);
        /* 855298 mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 85529b add dword ptr [esi + 0x14], eax */
        const uint32_t t20 = (uint32_t)(rd32((gp(g, esi) + 0x14)) + eax);
        wr32((gp(g, esi) + 0x14), t20);
        /* 85529e mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 8552a1 add dword ptr [esi + 0x30], eax */
        const uint32_t t21 = (uint32_t)(rd32((gp(g, esi) + 0x30)) + eax);
        wr32((gp(g, esi) + 0x30), t21);
        /* 8552a4 jmp 0x85527e */
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_85527e;
        L_85523a: COVX(0x85523a);
        /* 85523a mov ecx, dword ptr [edi + 0x4] */
        ecx = rd32((gp(g, edi) + 0x4));
        /* 85523d mov edx, dword ptr [esi + 0x20] */
        edx = rd32((gp(g, esi) + 0x20));
        /* 855240 mov eax, ecx */
        eax = ecx;
        /* 855242 sub eax, edx */
        const uint32_t t22 = (uint32_t)(eax - edx);
        const uint32_t t23 = eax;
        eax = t22;
        /* 855244 add eax, dword ptr [edi] */
        const uint32_t t24 = (uint32_t)(eax + rd32(gp(g, edi)));
        eax = t24;
        /* 855246 mov edx, dword ptr [esi + 0x24] */
        edx = rd32((gp(g, esi) + 0x24));
        /* 855249 cmp eax, edx */
        const uint32_t t25 = eax;
        const uint32_t t26 = edx;
        /* 85524b jbe 0x85526b */
        if (t25 <= t26) {
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_85526b;
        }
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_85524d;
        L_85521f: COVX(0x85521f);
        /* 85521f sub ecx, eax */
        const uint32_t t27 = (uint32_t)(ecx - eax);
        const uint32_t t28 = ecx;
        ecx = t27;
        /* 855221 cmp ebx, ecx */
        const uint32_t t29 = ebx;
        const uint32_t t30 = ecx;
        /* 855223 jae 0x855227 */
        if (t29 >= t30) {
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_855227;
        }
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_855225;
        L_85527e: COVX(0x85527e);
        /* 85527e pop edi */
        const uint32_t t31 = rd32(gp(g, esp));
        esp += 4;
        edi = t31;
        /* 85527f mov eax, esi */
        eax = esi;
        /* 855281 pop esi */
        const uint32_t t32 = rd32(gp(g, esp));
        esp += 4;
        esi = t32;
        /* 855282 pop ebx */
        const uint32_t t33 = rd32(gp(g, esp));
        esp += 4;
        ebx = t33;
        /* 855283 pop ebp */
        const uint32_t t34 = rd32(gp(g, esp));
        esp += 4;
        ebp = t34;
        /* 855284 jmp 0x853729 */
        goto L_853729;
        L_85526b: COVX(0x85526b);
        /* 85526b mov eax, esi */
        eax = esi;
        /* 85526d call 0x8550ec */
        CALL(sub_8550ec, 0x8550ecu, 0x855272u, 0, 0);
        /* 855272 mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 855275 add dword ptr [esi + 0x10], eax */
        const uint32_t t35 = (uint32_t)(rd32((gp(g, esi) + 0x10)) + eax);
        wr32((gp(g, esi) + 0x10), t35);
        /* 855278 mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 85527b add dword ptr [esi + 0x38], eax */
        const uint32_t t36 = (uint32_t)(rd32((gp(g, esi) + 0x38)) + eax);
        wr32((gp(g, esi) + 0x38), t36);
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_85527e;
        L_85524d: COVX(0x85524d);
        /* 85524d mov ebx, eax */
        ebx = eax;
        /* 85524f sub ebx, edx */
        const uint32_t t37 = (uint32_t)(ebx - edx);
        const uint32_t t38 = ebx;
        ebx = t37;
        /* 855251 cmp ecx, ebx */
        const uint32_t t39 = ecx;
        const uint32_t t40 = ebx;
        /* 855253 jb 0x855257 */
        if (t39 < t40) {
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_855257;
        }
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_855255;
        L_855227: COVX(0x855227);
        /* 855227 push ecx */
        const uint32_t t41 = ecx;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 855228 mov ecx, dword ptr [esi + 0x24] */
        ecx = rd32((gp(g, esi) + 0x24));
        /* 85522b push dword ptr [edi] */
        const uint32_t t42 = rd32(gp(g, edi));
        esp -= 4; wr32(gp(g, esp), t42);
        /* 85522d add ecx, edx */
        const uint32_t t43 = (uint32_t)(ecx + edx);
        ecx = t43;
        /* 85522f add ecx, eax */
        const uint32_t t44 = (uint32_t)(ecx + eax);
        ecx = t44;
        /* 855231 push ecx */
        const uint32_t t45 = ecx;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 855232 call 0x7ab860 */
        CALL(sub_7ab860, 0x7ab860u, 0x855237u, 0, 0);
        /* 855237 add esp, 0xc */
        const uint32_t t46 = (uint32_t)(esp + 0xcu);
        esp = t46;
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_85523a;
        L_855225: COVX(0x855225);
        /* 855225 mov ecx, ebx */
        ecx = ebx;
        goto L_855227;
        L_853729: COVX(0x853729);
        /* 853729 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 85372c test eax, eax */
        const uint32_t t47 = (eax & eax);
        /* 85372e je 0x853737 */
        if (t47 == 0) {
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_853737;
        }
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_853730;
        L_855257: COVX(0x855257);
        /* 855257 mov edx, dword ptr [esi + 0x20] */
        edx = rd32((gp(g, esi) + 0x20));
        /* 85525a mov ebx, edx */
        ebx = edx;
        /* 85525c sub ebx, ecx */
        const uint32_t t48 = (uint32_t)(ebx - ecx);
        const uint32_t t49 = ebx;
        ebx = t48;
        /* 85525e push ecx */
        const uint32_t t50 = ecx;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 85525f add ebx, eax */
        const uint32_t t51 = (uint32_t)(ebx + eax);
        ebx = t51;
        /* 855261 push ebx */
        const uint32_t t52 = ebx;
        esp -= 4; wr32(gp(g, esp), t52);
        /* 855262 push edx */
        const uint32_t t53 = edx;
        esp -= 4; wr32(gp(g, esp), t53);
        /* 855263 call 0x7ab860 */
        CALL(sub_7ab860, 0x7ab860u, 0x855268u, 0, 0);
        /* 855268 add esp, 0xc */
        const uint32_t t54 = (uint32_t)(esp + 0xcu);
        esp = t54;
        fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
        goto L_85526b;
        L_855255: COVX(0x855255);
        /* 855255 mov ecx, ebx */
        ecx = ebx;
        goto L_855257;
        L_853737: COVX(0x853737);
        /* 853737 ret  */
        esp += 4;
        goto out;
        L_853730: COVX(0x853730);
        /* 853730 push eax */
        const uint32_t t55 = eax;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 853731 call 0x85237d */
        CALL(sub_85237d, 0x85237du, 0x853736u, 0, 0);
        /* 853736 pop ecx */
        const uint32_t t56 = rd32(gp(g, esp));
        esp += 4;
        ecx = t56;
        goto L_853737;
    
out:
    X86C_EPILOGUE
}
void *sub_8551ea(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x8551EAU; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_8551ea(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[8]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_8552b0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_8552b0: COVX(0x8552b0);
        /* 8552b0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 8552b1 mov ebp, esp */
        ebp = esp;
        /* 8552b3 push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 8552b4 mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        /* 8552b7 xor eax, eax */
        eax = 0u;
        /* 8552b9 cmp dword ptr [esi + 0x4], eax */
        const uint32_t t2 = rd32((gp(g, esi) + 0x4));
        const uint32_t t3 = eax;
        /* 8552bc push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 8552bd jbe 0x855358 */
        if (t2 <= t3) {
        fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
        goto L_855358;
        }
        fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
        goto L_8552c3;
        L_855358: COVX(0x855358);
        /* 855358 pop edi */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        edi = t5;
        /* 855359 pop esi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        esi = t6;
        /* 85535a pop ebp */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        ebp = t7;
        /* 85535b ret  */
        esp += 4;
        goto out;
        L_8552c3: COVX(0x8552c3);
        /* 8552c3 cmp dword ptr [esi], eax */
        const uint32_t t8 = rd32(gp(g, esi));
        const uint32_t t9 = eax;
        /* 8552c5 je 0x855358 */
        if (t8 == t9) {
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_855358;
        }
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_8552cb;
        L_8552cb: COVX(0x8552cb);
        /* 8552cb cmp dword ptr [ebp + 0xc], eax */
        const uint32_t t10 = rd32((gp(g, ebp) + 0xc));
        const uint32_t t11 = eax;
        /* 8552ce push ebx */
        const uint32_t t12 = ebx;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 8552cf jne 0x855313 */
        if (t10 != t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_855313;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_8552d1;
        L_855313: COVX(0x855313);
        /* 855313 cmp dword ptr [ebp + 0xc], 0x1 */
        const uint32_t t13 = rd32((gp(g, ebp) + 0xc));
        const uint32_t t14 = 0x1u;
        /* 855317 jne 0x855352 */
        if (t13 != t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_855352;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_855319;
        L_8552d1: COVX(0x8552d1);
        /* 8552d1 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 8552d4 mov eax, edi */
        eax = edi;
        /* 8552d6 call 0x8550ec */
        CALL(sub_8550ec, 0x8550ecu, 0x8552dbu, 0, 0);
        /* 8552db mov eax, dword ptr [edi + 0x18] */
        eax = rd32((gp(g, edi) + 0x18));
        /* 8552de sub eax, dword ptr [esi + 0x4] */
        const uint32_t t15 = (uint32_t)(eax - rd32((gp(g, esi) + 0x4)));
        const uint32_t t16 = eax;
        eax = t15;
        /* 8552e1 mov ecx, dword ptr [edi + 0x24] */
        ecx = rd32((gp(g, edi) + 0x24));
        /* 8552e4 add eax, ecx */
        const uint32_t t17 = (uint32_t)(eax + ecx);
        eax = t17;
        /* 8552e6 xor edx, edx */
        edx = 0u;
        /* 8552e8 div ecx */
        const uint32_t t18 = ecx;
        const uint64_t t19 = ((uint64_t)edx << 32) | eax;
        if (t18 == 0 || t19 / t18 > 0xFFFFFFFFull) { X86C_DIVERR(0x8552eau); }
        eax = (uint32_t)(t19 / t18); edx = (uint32_t)(t19 % t18);
        /* 8552ea mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 8552ec sub eax, dword ptr [edi + 0x20] */
        const uint32_t t20 = (uint32_t)(eax - rd32((gp(g, edi) + 0x20)));
        const uint32_t t21 = eax;
        eax = t20;
        /* 8552ef mov ebx, edx */
        ebx = edx;
        /* 8552f1 xor edx, edx */
        edx = 0u;
        /* 8552f3 div ecx */
        const uint32_t t22 = ecx;
        const uint64_t t23 = ((uint64_t)edx << 32) | eax;
        if (t22 == 0 || t23 / t22 > 0xFFFFFFFFull) { X86C_DIVERR(0x8552f5u); }
        eax = (uint32_t)(t23 / t22); edx = (uint32_t)(t23 % t22);
        /* 8552f5 cmp ebx, edx */
        const uint32_t t24 = ebx;
        const uint32_t t25 = edx;
        /* 8552f7 jne 0x855308 */
        if (t24 != t25) {
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_855308;
        }
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_8552f9;
        L_855352: COVX(0x855352);
        /* 855352 mov dword ptr [esi + 0x4], eax */
        wr32((gp(g, esi) + 0x4), eax);
        /* 855355 mov dword ptr [esi], eax */
        wr32(gp(g, esi), eax);
        /* 855357 pop ebx */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        ebx = t26;
        goto L_855358;
        L_855319: COVX(0x855319);
        /* 855319 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 85531c mov eax, edi */
        eax = edi;
        /* 85531e call 0x8550ec */
        CALL(sub_8550ec, 0x8550ecu, 0x855323u, 0, 0);
        /* 855323 mov ecx, dword ptr [edi + 0x24] */
        ecx = rd32((gp(g, edi) + 0x24));
        /* 855326 mov eax, ecx */
        eax = ecx;
        /* 855328 sub eax, dword ptr [esi + 0x4] */
        const uint32_t t27 = (uint32_t)(eax - rd32((gp(g, esi) + 0x4)));
        const uint32_t t28 = eax;
        eax = t27;
        /* 85532b xor edx, edx */
        edx = 0u;
        /* 85532d add eax, dword ptr [edi + 0x1c] */
        const uint32_t t29 = (uint32_t)(eax + rd32((gp(g, edi) + 0x1c)));
        eax = t29;
        /* 855330 div ecx */
        const uint32_t t30 = ecx;
        const uint64_t t31 = ((uint64_t)edx << 32) | eax;
        if (t30 == 0 || t31 / t30 > 0xFFFFFFFFull) { X86C_DIVERR(0x855332u); }
        eax = (uint32_t)(t31 / t30); edx = (uint32_t)(t31 % t30);
        /* 855332 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 855334 sub eax, dword ptr [edi + 0x20] */
        const uint32_t t32 = (uint32_t)(eax - rd32((gp(g, edi) + 0x20)));
        const uint32_t t33 = eax;
        eax = t32;
        /* 855337 mov ebx, edx */
        ebx = edx;
        /* 855339 xor edx, edx */
        edx = 0u;
        /* 85533b div ecx */
        const uint32_t t34 = ecx;
        const uint64_t t35 = ((uint64_t)edx << 32) | eax;
        if (t34 == 0 || t35 / t34 > 0xFFFFFFFFull) { X86C_DIVERR(0x85533du); }
        eax = (uint32_t)(t35 / t34); edx = (uint32_t)(t35 % t34);
        /* 85533d cmp ebx, edx */
        const uint32_t t36 = ebx;
        const uint32_t t37 = edx;
        /* 85533f jne 0x855308 */
        if (t36 != t37) {
        fl_z = (uint32_t)t36 == (uint32_t)t37; fl_s = ((int32_t)(uint32_t)(t36 - t37) < 0);
        goto L_855308;
        }
        fl_z = (uint32_t)t36 == (uint32_t)t37; fl_s = ((int32_t)(uint32_t)(t36 - t37) < 0);
        goto L_855341;
        L_855308: COVX(0x855308);
        /* 855308 pop ebx */
        const uint32_t t38 = rd32(gp(g, esp));
        esp += 4;
        ebx = t38;
        /* 855309 mov eax, edi */
        eax = edi;
        /* 85530b pop edi */
        const uint32_t t39 = rd32(gp(g, esp));
        esp += 4;
        edi = t39;
        /* 85530c pop esi */
        const uint32_t t40 = rd32(gp(g, esp));
        esp += 4;
        esi = t40;
        /* 85530d pop ebp */
        const uint32_t t41 = rd32(gp(g, esp));
        esp += 4;
        ebp = t41;
        /* 85530e jmp 0x853729 */
        goto L_853729;
        L_8552f9: COVX(0x8552f9);
        /* 8552f9 mov dword ptr [edi + 0x18], ebx */
        wr32((gp(g, edi) + 0x18), ebx);
        /* 8552fc mov eax, dword ptr [esi + 0x4] */
        eax = rd32((gp(g, esi) + 0x4));
        /* 8552ff add dword ptr [edi + 0x14], eax */
        const uint32_t t42 = (uint32_t)(rd32((gp(g, edi) + 0x14)) + eax);
        wr32((gp(g, edi) + 0x14), t42);
        /* 855302 mov eax, dword ptr [esi + 0x4] */
        eax = rd32((gp(g, esi) + 0x4));
        /* 855305 sub dword ptr [edi + 0x2c], eax */
        const uint32_t t43 = (uint32_t)(rd32((gp(g, edi) + 0x2c)) - eax);
        const uint32_t t44 = rd32((gp(g, edi) + 0x2c));
        wr32((gp(g, edi) + 0x2c), t43);
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_855308;
        L_855341: COVX(0x855341);
        /* 855341 mov dword ptr [edi + 0x1c], ebx */
        wr32((gp(g, edi) + 0x1c), ebx);
        /* 855344 mov eax, dword ptr [esi + 0x4] */
        eax = rd32((gp(g, esi) + 0x4));
        /* 855347 add dword ptr [edi + 0x10], eax */
        const uint32_t t45 = (uint32_t)(rd32((gp(g, edi) + 0x10)) + eax);
        wr32((gp(g, edi) + 0x10), t45);
        /* 85534a mov eax, dword ptr [esi + 0x4] */
        eax = rd32((gp(g, esi) + 0x4));
        /* 85534d sub dword ptr [edi + 0x34], eax */
        const uint32_t t46 = (uint32_t)(rd32((gp(g, edi) + 0x34)) - eax);
        const uint32_t t47 = rd32((gp(g, edi) + 0x34));
        wr32((gp(g, edi) + 0x34), t46);
        /* 855350 jmp 0x855308 */
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_855308;
        L_853729: COVX(0x853729);
        /* 853729 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 85372c test eax, eax */
        const uint32_t t48 = (eax & eax);
        /* 85372e je 0x853737 */
        if (t48 == 0) {
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_853737;
        }
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_853730;
        L_853737: COVX(0x853737);
        /* 853737 ret  */
        esp += 4;
        goto out;
        L_853730: COVX(0x853730);
        /* 853730 push eax */
        const uint32_t t49 = eax;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 853731 call 0x85237d */
        CALL(sub_85237d, 0x85237du, 0x853736u, 0, 0);
        /* 853736 pop ecx */
        const uint32_t t50 = rd32(gp(g, esp));
        esp += 4;
        ecx = t50;
        goto L_853737;
    
out:
    X86C_EPILOGUE
}
void *sub_8552b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x8552B0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_8552b0(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[9]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_8532cc(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_8532cc: COVX(0x8532cc);
        /* 8532cc mov ecx, dword ptr [esp + 0x4] */
        ecx = rd32((gp(g, esp) + 0x4));
        /* 8532d0 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 8532d2 mov eax, dword ptr [esp + 0xc] */
        eax = rd32((gp(g, esp) + 0xc));
        /* 8532d6 mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 8532d8 mov ecx, dword ptr [ecx + 0x4] */
        ecx = rd32((gp(g, ecx) + 0x4));
        /* 8532db mov dword ptr [eax + 0x4], ecx */
        wr32((gp(g, eax) + 0x4), ecx);
        /* 8532de mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 8532e1 mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 8532e5 mov dword ptr [ecx + 0x4], edx */
        wr32((gp(g, ecx) + 0x4), edx);
        /* 8532e8 mov edx, dword ptr [esp + 0x8] */
        edx = rd32((gp(g, esp) + 0x8));
        /* 8532ec cmp dword ptr [eax + 0x4], edx */
        const uint32_t t0 = rd32((gp(g, eax) + 0x4));
        const uint32_t t1 = edx;
        /* 8532ef jbe 0x8532f4 */
        if (t0 <= t1) {
        fl_z = (uint32_t)t0 == (uint32_t)t1; fl_s = ((int32_t)(uint32_t)(t0 - t1) < 0);
        goto L_8532f4;
        }
        fl_z = (uint32_t)t0 == (uint32_t)t1; fl_s = ((int32_t)(uint32_t)(t0 - t1) < 0);
        goto L_8532f1;
        L_8532f4: COVX(0x8532f4);
        /* 8532f4 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 8532f7 sub dword ptr [ecx + 0x4], edx */
        const uint32_t t2 = (uint32_t)(rd32((gp(g, ecx) + 0x4)) - edx);
        const uint32_t t3 = rd32((gp(g, ecx) + 0x4));
        wr32((gp(g, ecx) + 0x4), t2);
        /* 8532fa jne 0x853300 */
        if (t2 != 0) {
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_853300;
        }
        fl_z = t2 == 0; fl_s = ((int32_t)t2 < 0);
        goto L_8532fc;
        L_8532f1: COVX(0x8532f1);
        /* 8532f1 mov dword ptr [eax + 0x4], edx */
        wr32((gp(g, eax) + 0x4), edx);
        goto L_8532f4;
        L_853300: COVX(0x853300);
        /* 853300 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 853303 add edx, dword ptr [eax] */
        const uint32_t t4 = (uint32_t)(edx + rd32(gp(g, eax)));
        edx = t4;
        /* 853305 mov dword ptr [ecx], edx */
        wr32(gp(g, ecx), edx);
        /* 853307 ret  */
        esp += 4;
        goto out;
        L_8532fc: COVX(0x8532fc);
        /* 8532fc and dword ptr [ecx], 0x0 */
        const uint32_t t5 = (uint32_t)(rd32(gp(g, ecx)) & 0x0u);
        wr32(gp(g, ecx), t5);
        /* 8532ff ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_8532cc(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x8532CCU; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_8532cc(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[10]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_853275(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_853275: COVX(0x853275);
        /* 853275 push dword ptr [esp + 0x10] */
        const uint32_t t0 = rd32((gp(g, esp) + 0x10));
        esp -= 4; wr32(gp(g, esp), t0);
        /* 853279 mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 85327d push dword ptr [esp + 0x10] */
        const uint32_t t1 = rd32((gp(g, esp) + 0x10));
        esp -= 4; wr32(gp(g, esp), t1);
        /* 853281 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 853283 push dword ptr [esp + 0x10] */
        const uint32_t t2 = rd32((gp(g, esp) + 0x10));
        esp -= 4; wr32(gp(g, esp), t2);
        /* 853287 push eax */
        const uint32_t t3 = eax;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 853288 call dword ptr [ecx + 0x8] */
        const uint32_t t4 = rd32((gp(g, ecx) + 0x8));
        CALLI(t4, 0x85328bu, 0, 0);
        /* 85328b add esp, 0x10 */
        const uint32_t t5 = (uint32_t)(esp + 0x10u);
        esp = t5;
        /* 85328e ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_853275(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x853275U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_853275(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[11]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_85328f(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_85328f: COVX(0x85328f);
        /* 85328f push dword ptr [esp + 0xc] */
        const uint32_t t0 = rd32((gp(g, esp) + 0xc));
        esp -= 4; wr32(gp(g, esp), t0);
        /* 853293 mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 853297 push dword ptr [esp + 0xc] */
        const uint32_t t1 = rd32((gp(g, esp) + 0xc));
        esp -= 4; wr32(gp(g, esp), t1);
        /* 85329b mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 85329d push eax */
        const uint32_t t2 = eax;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 85329e call dword ptr [ecx + 0xc] */
        const uint32_t t3 = rd32((gp(g, ecx) + 0xc));
        CALLI(t3, 0x8532a1u, 0, 0);
        /* 8532a1 add esp, 0xc */
        const uint32_t t4 = (uint32_t)(esp + 0xcu);
        esp = t4;
        /* 8532a4 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_85328f(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x85328FU; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_85328f(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[12]++;
    return memory;
}
static inline __attribute__((always_inline)) void body_8532a5(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_8532a5: COVX(0x8532a5);
        /* 8532a5 push dword ptr [esp + 0xc] */
        const uint32_t t0 = rd32((gp(g, esp) + 0xc));
        esp -= 4; wr32(gp(g, esp), t0);
        /* 8532a9 mov eax, dword ptr [esp + 0x8] */
        eax = rd32((gp(g, esp) + 0x8));
        /* 8532ad push dword ptr [esp + 0xc] */
        const uint32_t t1 = rd32((gp(g, esp) + 0xc));
        esp -= 4; wr32(gp(g, esp), t1);
        /* 8532b1 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 8532b3 push eax */
        const uint32_t t2 = eax;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 8532b4 call dword ptr [ecx + 0x10] */
        const uint32_t t3 = rd32((gp(g, ecx) + 0x10));
        CALLI(t3, 0x8532b7u, 0, 0);
        /* 8532b7 add esp, 0xc */
        const uint32_t t4 = (uint32_t)(esp + 0xcu);
        esp = t4;
        /* 8532ba ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
void *sub_8532a5(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x8532A5U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    body_8532a5(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    sa2v_native_snd2_calls[13]++;
    return memory;
}
