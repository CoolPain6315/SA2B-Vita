/* sa2v_walknat.c: Phase 2 Stage 2f part 1 (helper, 2026-10-28): native of guest 0x470010, the display-list walk, and
 * of its child walkers 0x46F920 / 0x46F970 / 0x46F9C0 / 0x46FA10 / 0x46FA60 / 0x46FAB0 (docs/PHASE2F_CULLING.md section
 * 1, work/phase2f/RESULT.md).
 *
 * What the walk is (VERIFIED, disassembly 0x470010-0x4704AA): called once per viewport by 0x470840 (and once by
 * 0x4704B0). It sets the pass flags [0x25EFEE0] (3, 1, 3, 2, ... 3 at the end), walks the task lists 0x1A5A254 /
 * 0x1A5A258 through 0x46F920 (eax = list head) and the four main lists 0x1A5A25C..0x1A5A268 calling each task's
 * DisplaySub (+14h) and its children (0x46F970 when +0Ch != 0), with [0x1A5A274] = the callback while it runs; then the
 * sorted display 0x470D20 (eax = list) or, when the draw queue has capacity ([0x1A5A3D0] != 0), 0x492F60(task, 0.0f
 * from [0xB087CC]) for every task with Delayed2 (+20h) and +34h, then the queue flush 0x493A90; then the Delayed1..6
 * slots (+1Ch..+30h) of the lists with their child walkers 0x46F9C0 / 0x46FA10 / 0x46FA60 / 0x46FAB0 and the fade quad
 * 0x4785A0 between Delayed1 and Delayed3. The 2P / split checks re-read the byte [0x174AFFD] where the guest re-reads it
 * (after each loop) and compare [0x1DD92A0]; the next pointer of a task is read BEFORE its callback (a task that
 * unlinks itself is walked past as the guest does) and the loop ends at the first task again.
 *
 * Exact by construction: the body after the marker is x86c output (tools/x87sem/difftest/walk_native_gen.sh), every
 * memory access the guest's in the guest's order, every callee called with the guest's frame, registers and x87 state:
 * the task callbacks (`call eax`) through the runtime's dispatcher exactly as the translated code calls them (CALLI),
 * 0x470D20 / 0x492F60 / 0x493A90 / 0x4785A0 as the translated (or native) symbols, the child walkers as the natives of
 * this file (the translated walkers reach their own recursion through the dispatcher; the natives call themselves:
 * the same code runs). Nothing is culled or skipped here (docs/PHASE2F_CULLING.md section 1: a display callback has
 * side effects). Not reproduced: the translated code's cooperative preemption polls at loop back-edges
 * (sa2v_preempt_flag: a scheduling point, not guest state), FOP/FIP, the tag word.
 * Difftest: tools/x87sem/difftest/walk_native_diff.sh (random task lists with children, self-unlinking callbacks,
 * callbacks that change the 2P byte / the queue capacity, every callee call logged with registers and stack; mutants
 * must fail).
 *
 * Switch: chunkdraw bit CDW_WALK (262144; run.cfg chunkdraw=N, host env SA2V_CHUNKDRAW), default off = the translated
 * 0x470010, linked renamed tsx_470010 (Vita: arm-vita-eabi-objcopy --redefine-sym sub_470010=tsx_470010 on its object;
 * host harness: the Mach-O string patch, tools/chunkdraw/build.sh). Cost when off: one load + branch per walk (two
 * walks per frame). Everything above the marker is sa2v_xlu_flush.c's x86c support code, unchanged. */
#include "sa2v_chunkdraw.h"
#ifndef WALK_DIFFTEST
#include "sa2v_relax.h"
#define WALK_RELAX_SKIP(g, esp, tgt) SA2V_RELAX_SKIP_CB((g), rd32((g) + (esp)), (tgt))
#define WALK_RELAX_SKIP_Q(g, esi) SA2V_RELAX_SKIP_Q((g), (esi))
#else
#define WALK_RELAX_SKIP(g, esp, tgt) 0
#define WALK_RELAX_SKIP_Q(g, esi) 0
#endif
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
 * argument), exactly what the translated code does for `call reg` (sa2v_native_snd2.c's generic CALLI) */
void *__remill_function_call(void *, uint32_t, void *);
#define CALLI(tv, ret, d0, d1) do { \
        const uint32_t tgt_ = (tv); \
        if (WALK_RELAX_SKIP(g, esp, tgt_)) break;   /* relax_cull (default off): every CALLI here is `push task; call callback` */ \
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

/* the direct callees (translated or native elsewhere) and the translated body (renamed) */
gfn sub_470d20, sub_492f60, sub_493a90, sub_4785a0, tsx_470010;
/* the natives of this file (generated below) */
static void *nat_470010(void *, uint32_t, void *);
static void *nat_46f920(void *, uint32_t, void *);
static void *nat_46f970(void *, uint32_t, void *);
static void *nat_46f9c0(void *, uint32_t, void *);
static void *nat_46fa10(void *, uint32_t, void *);
static void *nat_46fa60(void *, uint32_t, void *);
static void *nat_46fab0(void *, uint32_t, void *);

#define CDW_WALK 262144                 /* chunkdraw bit: native 0x470010 (sa2v_chunkdraw.h) */
uint32_t sa2v_walknat_calls[2];         /* 0 native walks, 1 translated walks (diagnostics) */
#if !defined(__arm__) && !defined(WALK_DIFFTEST)
#include <stdlib.h>
#include <stdio.h>
/* host research harness: the walk can run before chunkdraw's lazy env read (sa2v_chunkdraw.c cdw_init) */
__attribute__((constructor)) static void walk_env(void) { const char *e = getenv("SA2V_CHUNKDRAW"); if (e) sa2v_chunkdraw_mode = atoi(e); }
static int walk_stats_on = -1;
static void walk_stats(void) {   /* env SA2V_WALK_STATS=1: a line every 600 walks (the harness ends with _exit) */
    if (walk_stats_on < 0) walk_stats_on = getenv("SA2V_WALK_STATS") != NULL;
    const uint32_t n = sa2v_walknat_calls[0] + sa2v_walknat_calls[1];
    if (walk_stats_on && n % 600u == 0)
        fprintf(stderr, "CHUNKDRAW WALK chunkdraw=%d: native walks %u, translated walks %u\n", sa2v_chunkdraw_mode, sa2v_walknat_calls[0], sa2v_walknat_calls[1]);
}
#define WALK_STATS() walk_stats()
#else
#define WALK_STATS() ((void)0)
#endif
#ifndef WALK_DIFFTEST
#include "sa2v_ne.h"
#endif
void *sub_470010(void *state, uint32_t pc, void *memory) {
#ifndef WALK_DIFFTEST
    if (__builtin_expect(NE_DISP_ON(), 0)) { sa2v_walknat_calls[0]++; return sa2v_ne_display(state, pc, memory); }   /* native engine (sa2v_ne.c, run.cfg ne_tasks=1 or 4) */
#endif
    if (sa2v_chunkdraw_mode & CDW_WALK) { sa2v_walknat_calls[0]++; memory = nat_470010(state, pc, memory); }
    else { sa2v_walknat_calls[1]++; memory = tsx_470010(state, pc, memory); }
    WALK_STATS();
    return memory;
}

/* ==== generated by tools/x87sem/difftest/walk_native_gen.sh (do not edit below; regenerate) ==== */
static inline __attribute__((always_inline)) void body_470010(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_470010: COVX(0x470010);
        /* 470010 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 470011 mov eax, dword ptr [0x1a5a254] */
        eax = rd32(g + (uint32_t)(0x1a5a254u));
        /* 470016 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 470017 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 470018 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 470019 mov esi, 0x3 */
        esi = 0x3u;
        /* 47001e push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 47001f mov dword ptr [0x25efee0], esi */
        wr32(g + (uint32_t)(0x25efee0u), esi);
        /* 470025 test eax, eax */
        const uint32_t t5 = (eax & eax);
        /* 470027 je 0x47002e */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_47002e;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_470029;
        L_47002e: COVX(0x47002e);
        /* 47002e mov eax, dword ptr [0x1a5a258] */
        eax = rd32(g + (uint32_t)(0x1a5a258u));
        /* 470033 mov edi, 0x1 */
        edi = 0x1u;
        /* 470038 mov dword ptr [0x25efee0], edi */
        wr32(g + (uint32_t)(0x25efee0u), edi);
        /* 47003e test eax, eax */
        const uint32_t t6 = (eax & eax);
        /* 470040 je 0x470047 */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_470047;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_470042;
        L_470029: COVX(0x470029);
        /* 470029 call 0x46f920 */
        CALL(nat_46f920, 0x46f920u, 0x47002eu, 0, 0);
        goto L_47002e;
        L_470047: COVX(0x470047);
        /* 470047 mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        /* 47004c mov dword ptr [0x25efee0], esi */
        wr32(g + (uint32_t)(0x25efee0u), esi);
        /* 470052 cmp al, 0x1 */
        const uint32_t t7 = ((eax >> 0) & 0xFFu);
        const uint32_t t8 = 0x1u;
        /* 470054 jne 0x47005f */
        if ((uint8_t)t7 != (uint8_t)t8) {
        fl_z = (uint8_t)t7 == (uint8_t)t8; fl_s = ((int8_t)(uint8_t)(t7 - t8) < 0);
        goto L_47005f;
        }
        fl_z = (uint8_t)t7 == (uint8_t)t8; fl_s = ((int8_t)(uint8_t)(t7 - t8) < 0);
        goto L_470056;
        L_470042: COVX(0x470042);
        /* 470042 call 0x46f920 */
        CALL(nat_46f920, 0x46f920u, 0x470047u, 0, 0);
        goto L_470047;
        L_47005f: COVX(0x47005f);
        /* 47005f cmp al, 0x2 */
        const uint32_t t9 = ((eax >> 0) & 0xFFu);
        const uint32_t t10 = 0x2u;
        /* 470061 jne 0x47006b */
        if ((uint8_t)t9 != (uint8_t)t10) {
        fl_z = (uint8_t)t9 == (uint8_t)t10; fl_s = ((int8_t)(uint8_t)(t9 - t10) < 0);
        goto L_47006b;
        }
        fl_z = (uint8_t)t9 == (uint8_t)t10; fl_s = ((int8_t)(uint8_t)(t9 - t10) < 0);
        goto L_470063;
        L_470056: COVX(0x470056);
        /* 470056 cmp dword ptr [0x1dd92a0], 0x0 */
        const uint32_t t11 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t12 = 0x0u;
        /* 47005d jmp 0x47006d */
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_47006d;
        L_47006b: COVX(0x47006b);
        /* 47006b cmp al, 0x3 */
        const uint32_t t13 = ((eax >> 0) & 0xFFu);
        const uint32_t t14 = 0x3u;
        fl_z = (uint8_t)t13 == (uint8_t)t14; fl_s = ((int8_t)(uint8_t)(t13 - t14) < 0);
        goto L_47006d;
        L_470063: COVX(0x470063);
        /* 470063 cmp dword ptr [0x1dd92a0], edi */
        const uint32_t t15 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t16 = edi;
        /* 470069 jmp 0x47006d */
        fl_z = (uint32_t)t15 == (uint32_t)t16; fl_s = ((int32_t)(uint32_t)(t15 - t16) < 0);
        goto L_47006d;
        L_47006d: COVX(0x47006d);
        /* 47006d je 0x4700c3 */
        if (fl_z) {
        goto L_4700c3;
        }
        goto L_47006f;
        L_4700c3: COVX(0x4700c3);
        /* 4700c3 mov ecx, dword ptr [0x1a5a254] */
        ecx = rd32(g + (uint32_t)(0x1a5a254u));
        /* 4700c9 mov dword ptr [0x25efee0], 0x2 */
        wr32(g + (uint32_t)(0x25efee0u), 0x2u);
        /* 4700d3 test ecx, ecx */
        const uint32_t t17 = (ecx & ecx);
        /* 4700d5 je 0x4700e3 */
        if (t17 == 0) {
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_4700e3;
        }
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_4700d7;
        L_47006f: COVX(0x47006f);
        /* 47006f mov ebx, 0x1a5a25c */
        ebx = 0x1a5a25cu;
        goto L_470074;
        L_4700e3: COVX(0x4700e3);
        /* 4700e3 mov esi, dword ptr [0x1a5a258] */
        esi = rd32(g + (uint32_t)(0x1a5a258u));
        /* 4700e9 test esi, esi */
        const uint32_t t18 = (esi & esi);
        /* 4700eb je 0x470124 */
        if (t18 == 0) {
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_470124;
        }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_4700ed;
        L_4700d7: COVX(0x4700d7);
        /* 4700d7 mov eax, ecx */
        eax = ecx;
        /* 4700d9 call 0x470d20 */
        CALL(sub_470d20, 0x470d20u, 0x4700deu, 0, 0);
        /* 4700de mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        goto L_4700e3;
        L_470074: COVX(0x470074);
        /* 470074 mov esi, dword ptr [ebx] */
        esi = rd32(gp(g, ebx));
        /* 470076 test esi, esi */
        const uint32_t t19 = (esi & esi);
        /* 470078 je 0x4700b3 */
        if (t19 == 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_4700b3;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_47007a;
        L_470124: COVX(0x470124);
        /* 470124 xor ebx, ebx */
        ebx = 0u;
        /* 470126 cmp dword ptr [0x1a5a3d0], ebx */
        const uint32_t t20 = rd32(g + (uint32_t)(0x1a5a3d0u));
        const uint32_t t21 = ebx;
        /* 47012c je 0x470195 */
        if (t20 == t21) {
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_470195;
        }
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_47012e;
        L_4700ed: COVX(0x4700ed);
        /* 4700ed mov ebp, esi */
        ebp = esi;
        /* 4700ef xor ebx, ebx */
        ebx = 0u;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4700f1;
        L_4700b3: COVX(0x4700b3);
        /* 4700b3 add ebx, 0x4 */
        const uint32_t t22 = (uint32_t)(ebx + 0x4u);
        ebx = t22;
        /* 4700b6 cmp ebx, 0x1a5a26c */
        const uint32_t t23 = ebx;
        const uint32_t t24 = 0x1a5a26cu;
        /* 4700bc jl 0x470074 */
        if ((int32_t)t23 < (int32_t)t24) {
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_470074;
        }
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_4700be;
        L_47007a: COVX(0x47007a);
        /* 47007a mov ebp, esi */
        ebp = esi;
        /* 47007c lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_470080;
        L_470195: COVX(0x470195);
        /* 470195 cmp al, 0x1 */
        const uint32_t t25 = ((eax >> 0) & 0xFFu);
        const uint32_t t26 = 0x1u;
        /* 470197 jne 0x4701a1 */
        if ((uint8_t)t25 != (uint8_t)t26) {
        fl_z = (uint8_t)t25 == (uint8_t)t26; fl_s = ((int8_t)(uint8_t)(t25 - t26) < 0);
        goto L_4701a1;
        }
        fl_z = (uint8_t)t25 == (uint8_t)t26; fl_s = ((int8_t)(uint8_t)(t25 - t26) < 0);
        goto L_470199;
        L_47012e: COVX(0x47012e);
        /* 47012e cmp al, 0x1 */
        const uint32_t t27 = ((eax >> 0) & 0xFFu);
        const uint32_t t28 = 0x1u;
        /* 470130 jne 0x47013a */
        if ((uint8_t)t27 != (uint8_t)t28) {
        fl_z = (uint8_t)t27 == (uint8_t)t28; fl_s = ((int8_t)(uint8_t)(t27 - t28) < 0);
        goto L_47013a;
        }
        fl_z = (uint8_t)t27 == (uint8_t)t28; fl_s = ((int8_t)(uint8_t)(t27 - t28) < 0);
        goto L_470132;
        L_4700f1: COVX(0x4700f1);
        /* 4700f1 mov eax, dword ptr [esi + 0x20] */
        eax = rd32((gp(g, esi) + 0x20));
        /* 4700f4 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 4700f6 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 4700fb cmp eax, ebx */
        const uint32_t t29 = eax;
        const uint32_t t30 = ebx;
        /* 4700fd je 0x470105 */
        if (t29 == t30) {
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_470105;
        }
        fl_z = (uint32_t)t29 == (uint32_t)t30; fl_s = ((int32_t)(uint32_t)(t29 - t30) < 0);
        goto L_4700ff;
        L_4700be: COVX(0x4700be);
        /* 4700be mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        goto L_4700c3;
        L_470080: COVX(0x470080);
        /* 470080 mov eax, dword ptr [esi + 0x14] */
        eax = rd32((gp(g, esi) + 0x14));
        /* 470083 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 470085 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 47008a test eax, eax */
        const uint32_t t31 = (eax & eax);
        /* 47008c je 0x470094 */
        if (t31 == 0) {
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_470094;
        }
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_47008e;
        L_4701a1: COVX(0x4701a1);
        /* 4701a1 cmp al, 0x2 */
        const uint32_t t32 = ((eax >> 0) & 0xFFu);
        const uint32_t t33 = 0x2u;
        /* 4701a3 jne 0x4701ae */
        if ((uint8_t)t32 != (uint8_t)t33) {
        fl_z = (uint8_t)t32 == (uint8_t)t33; fl_s = ((int8_t)(uint8_t)(t32 - t33) < 0);
        goto L_4701ae;
        }
        fl_z = (uint8_t)t32 == (uint8_t)t33; fl_s = ((int8_t)(uint8_t)(t32 - t33) < 0);
        goto L_4701a5;
        L_470199: COVX(0x470199);
        /* 470199 cmp dword ptr [0x1dd92a0], ebx */
        const uint32_t t34 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t35 = ebx;
        /* 47019f jmp 0x4701b0 */
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_4701b0;
        L_47013a: COVX(0x47013a);
        /* 47013a cmp al, 0x2 */
        const uint32_t t36 = ((eax >> 0) & 0xFFu);
        const uint32_t t37 = 0x2u;
        /* 47013c jne 0x470147 */
        if ((uint8_t)t36 != (uint8_t)t37) {
        fl_z = (uint8_t)t36 == (uint8_t)t37; fl_s = ((int8_t)(uint8_t)(t36 - t37) < 0);
        goto L_470147;
        }
        fl_z = (uint8_t)t36 == (uint8_t)t37; fl_s = ((int8_t)(uint8_t)(t36 - t37) < 0);
        goto L_47013e;
        L_470132: COVX(0x470132);
        /* 470132 cmp dword ptr [0x1dd92a0], ebx */
        const uint32_t t38 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t39 = ebx;
        /* 470138 jmp 0x470149 */
        fl_z = (uint32_t)t38 == (uint32_t)t39; fl_s = ((int32_t)(uint32_t)(t38 - t39) < 0);
        goto L_470149;
        L_470105: COVX(0x470105);
        /* 470105 mov dword ptr [0x1a5a274], ebx */
        wr32(g + (uint32_t)(0x1a5a274u), ebx);
        /* 47010b cmp dword ptr [esi + 0xc], ebx */
        const uint32_t t40 = rd32((gp(g, esi) + 0xc));
        const uint32_t t41 = ebx;
        /* 47010e je 0x470119 */
        if (t40 == t41) {
        fl_z = (uint32_t)t40 == (uint32_t)t41; fl_s = ((int32_t)(uint32_t)(t40 - t41) < 0);
        goto L_470119;
        }
        fl_z = (uint32_t)t40 == (uint32_t)t41; fl_s = ((int32_t)(uint32_t)(t40 - t41) < 0);
        goto L_470110;
        L_4700ff: COVX(0x4700ff);
        /* 4700ff push esi */
        const uint32_t t42 = esi;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 470100 call eax */
        const uint32_t t43 = eax;
        CALLI(t43, 0x470102u, 0, 0);
        /* 470102 add esp, 0x4 */
        const uint32_t t44 = (uint32_t)(esp + 0x4u);
        esp = t44;
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_470105;
        L_470094: COVX(0x470094);
        /* 470094 cmp dword ptr [esi + 0xc], 0x0 */
        const uint32_t t45 = rd32((gp(g, esi) + 0xc));
        const uint32_t t46 = 0x0u;
        /* 470098 mov dword ptr [0x1a5a274], 0x0 */
        wr32(g + (uint32_t)(0x1a5a274u), 0x0u);
        /* 4700a2 je 0x4700ad */
        if (t45 == t46) {
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_4700ad;
        }
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_4700a4;
        L_47008e: COVX(0x47008e);
        /* 47008e push esi */
        const uint32_t t47 = esi;
        esp -= 4; wr32(gp(g, esp), t47);
        /* 47008f call eax */
        const uint32_t t48 = eax;
        CALLI(t48, 0x470091u, 0, 0);
        /* 470091 add esp, 0x4 */
        const uint32_t t49 = (uint32_t)(esp + 0x4u);
        esp = t49;
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_470094;
        L_4701ae: COVX(0x4701ae);
        /* 4701ae cmp al, 0x3 */
        const uint32_t t50 = ((eax >> 0) & 0xFFu);
        const uint32_t t51 = 0x3u;
        fl_z = (uint8_t)t50 == (uint8_t)t51; fl_s = ((int8_t)(uint8_t)(t50 - t51) < 0);
        goto L_4701b0;
        L_4701a5: COVX(0x4701a5);
        /* 4701a5 cmp dword ptr [0x1dd92a0], 0x1 */
        const uint32_t t52 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t53 = 0x1u;
        /* 4701ac jmp 0x4701b0 */
        fl_z = (uint32_t)t52 == (uint32_t)t53; fl_s = ((int32_t)(uint32_t)(t52 - t53) < 0);
        goto L_4701b0;
        L_4701b0: COVX(0x4701b0);
        /* 4701b0 je 0x4701d2 */
        if (fl_z) {
        goto L_4701d2;
        }
        goto L_4701b2;
        L_470147: COVX(0x470147);
        /* 470147 cmp al, 0x3 */
        const uint32_t t54 = ((eax >> 0) & 0xFFu);
        const uint32_t t55 = 0x3u;
        fl_z = (uint8_t)t54 == (uint8_t)t55; fl_s = ((int8_t)(uint8_t)(t54 - t55) < 0);
        goto L_470149;
        L_47013e: COVX(0x47013e);
        /* 47013e cmp dword ptr [0x1dd92a0], 0x1 */
        const uint32_t t56 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t57 = 0x1u;
        /* 470145 jmp 0x470149 */
        fl_z = (uint32_t)t56 == (uint32_t)t57; fl_s = ((int32_t)(uint32_t)(t56 - t57) < 0);
        goto L_470149;
        L_470149: COVX(0x470149);
        /* 470149 je 0x4701d2 */
        if (fl_z) {
        goto L_4701d2;
        }
        goto L_47014f;
        L_470119: COVX(0x470119);
        /* 470119 mov esi, edi */
        esi = edi;
        /* 47011b cmp edi, ebp */
        const uint32_t t58 = edi;
        const uint32_t t59 = ebp;
        /* 47011d jne 0x4700f1 */
        if (t58 != t59) {
        fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
        goto L_4700f1;
        }
        fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
        goto L_47011f;
        L_470110: COVX(0x470110);
        /* 470110 push esi */
        const uint32_t t60 = esi;
        esp -= 4; wr32(gp(g, esp), t60);
        /* 470111 call 0x46fa10 */
        CALL(nat_46fa10, 0x46fa10u, 0x470116u, 0, 0);
        /* 470116 add esp, 0x4 */
        const uint32_t t61 = (uint32_t)(esp + 0x4u);
        esp = t61;
        fl_z = t61 == 0; fl_s = ((int32_t)t61 < 0);
        goto L_470119;
        L_4700ad: COVX(0x4700ad);
        /* 4700ad mov esi, edi */
        esi = edi;
        /* 4700af cmp edi, ebp */
        const uint32_t t62 = edi;
        const uint32_t t63 = ebp;
        /* 4700b1 jne 0x470080 */
        if (t62 != t63) {
        fl_z = (uint32_t)t62 == (uint32_t)t63; fl_s = ((int32_t)(uint32_t)(t62 - t63) < 0);
        goto L_470080;
        }
        fl_z = (uint32_t)t62 == (uint32_t)t63; fl_s = ((int32_t)(uint32_t)(t62 - t63) < 0);
        goto L_4700b3;
        L_4700a4: COVX(0x4700a4);
        /* 4700a4 push esi */
        const uint32_t t64 = esi;
        esp -= 4; wr32(gp(g, esp), t64);
        /* 4700a5 call 0x46f970 */
        CALL(nat_46f970, 0x46f970u, 0x4700aau, 0, 0);
        /* 4700aa add esp, 0x4 */
        const uint32_t t65 = (uint32_t)(esp + 0x4u);
        esp = t65;
        fl_z = t65 == 0; fl_s = ((int32_t)t65 < 0);
        goto L_4700ad;
        L_4701d2: COVX(0x4701d2);
        /* 4701d2 mov esi, dword ptr [0x1a5a254] */
        esi = rd32(g + (uint32_t)(0x1a5a254u));
        /* 4701d8 cmp esi, ebx */
        const uint32_t t66 = esi;
        const uint32_t t67 = ebx;
        /* 4701da je 0x470213 */
        if (t66 == t67) {
        fl_z = (uint32_t)t66 == (uint32_t)t67; fl_s = ((int32_t)(uint32_t)(t66 - t67) < 0);
        goto L_470213;
        }
        fl_z = (uint32_t)t66 == (uint32_t)t67; fl_s = ((int32_t)(uint32_t)(t66 - t67) < 0);
        goto L_4701dc;
        L_4701b2: COVX(0x4701b2);
        /* 4701b2 mov esi, 0x1a5a25c */
        esi = 0x1a5a25cu;
        goto L_4701b7;
        L_47014f: COVX(0x47014f);
        /* 47014f mov ebp, 0x1a5a25c */
        ebp = 0x1a5a25cu;
        goto L_470154;
        L_47011f: COVX(0x47011f);
        /* 47011f mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        goto L_470124;
        L_470213: COVX(0x470213);
        /* 470213 mov esi, dword ptr [0x1a5a258] */
        esi = rd32(g + (uint32_t)(0x1a5a258u));
        /* 470219 cmp esi, ebx */
        const uint32_t t68 = esi;
        const uint32_t t69 = ebx;
        /* 47021b je 0x470253 */
        if (t68 == t69) {
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_470253;
        }
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_47021d;
        L_4701dc: COVX(0x4701dc);
        /* 4701dc mov ebp, esi */
        ebp = esi;
        /* 4701de mov edi, edi */
        goto L_4701e0;
        L_4701b7: COVX(0x4701b7);
        /* 4701b7 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 4701b9 cmp eax, ebx */
        const uint32_t t70 = eax;
        const uint32_t t71 = ebx;
        /* 4701bb je 0x4701c2 */
        if (t70 == t71) {
        fl_z = (uint32_t)t70 == (uint32_t)t71; fl_s = ((int32_t)(uint32_t)(t70 - t71) < 0);
        goto L_4701c2;
        }
        fl_z = (uint32_t)t70 == (uint32_t)t71; fl_s = ((int32_t)(uint32_t)(t70 - t71) < 0);
        goto L_4701bd;
        L_470154: COVX(0x470154);
        /* 470154 mov esi, dword ptr [ebp] */
        esi = rd32(gp(g, ebp));
        /* 470157 cmp esi, ebx */
        const uint32_t t72 = esi;
        const uint32_t t73 = ebx;
        /* 470159 je 0x470183 */
        if (t72 == t73) {
        fl_z = (uint32_t)t72 == (uint32_t)t73; fl_s = ((int32_t)(uint32_t)(t72 - t73) < 0);
        goto L_470183;
        }
        fl_z = (uint32_t)t72 == (uint32_t)t73; fl_s = ((int32_t)(uint32_t)(t72 - t73) < 0);
        goto L_47015b;
        L_470253: COVX(0x470253);
        /* 470253 cmp al, 0x1 */
        const uint32_t t74 = ((eax >> 0) & 0xFFu);
        const uint32_t t75 = 0x1u;
        /* 470255 jne 0x47025f */
        if ((uint8_t)t74 != (uint8_t)t75) {
        fl_z = (uint8_t)t74 == (uint8_t)t75; fl_s = ((int8_t)(uint8_t)(t74 - t75) < 0);
        goto L_47025f;
        }
        fl_z = (uint8_t)t74 == (uint8_t)t75; fl_s = ((int8_t)(uint8_t)(t74 - t75) < 0);
        goto L_470257;
        L_47021d: COVX(0x47021d);
        /* 47021d mov ebp, esi */
        ebp = esi;
        goto L_470220;
        L_4701e0: COVX(0x4701e0);
        /* 4701e0 mov eax, dword ptr [esi + 0x1c] */
        eax = rd32((gp(g, esi) + 0x1c));
        /* 4701e3 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 4701e5 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 4701ea cmp eax, ebx */
        const uint32_t t76 = eax;
        const uint32_t t77 = ebx;
        /* 4701ec je 0x4701f4 */
        if (t76 == t77) {
        fl_z = (uint32_t)t76 == (uint32_t)t77; fl_s = ((int32_t)(uint32_t)(t76 - t77) < 0);
        goto L_4701f4;
        }
        fl_z = (uint32_t)t76 == (uint32_t)t77; fl_s = ((int32_t)(uint32_t)(t76 - t77) < 0);
        goto L_4701ee;
        L_4701c2: COVX(0x4701c2);
        /* 4701c2 add esi, 0x4 */
        const uint32_t t78 = (uint32_t)(esi + 0x4u);
        esi = t78;
        /* 4701c5 cmp esi, 0x1a5a26c */
        const uint32_t t79 = esi;
        const uint32_t t80 = 0x1a5a26cu;
        /* 4701cb jl 0x4701b7 */
        if ((int32_t)t79 < (int32_t)t80) {
        fl_z = (uint32_t)t79 == (uint32_t)t80; fl_s = ((int32_t)(uint32_t)(t79 - t80) < 0);
        goto L_4701b7;
        }
        fl_z = (uint32_t)t79 == (uint32_t)t80; fl_s = ((int32_t)(uint32_t)(t79 - t80) < 0);
        goto L_4701cd;
        L_4701bd: COVX(0x4701bd);
        /* 4701bd call 0x470d20 */
        CALL(sub_470d20, 0x470d20u, 0x4701c2u, 0, 0);
        goto L_4701c2;
        L_470183: COVX(0x470183);
        /* 470183 add ebp, 0x4 */
        const uint32_t t81 = (uint32_t)(ebp + 0x4u);
        ebp = t81;
        /* 470186 cmp ebp, 0x1a5a26c */
        const uint32_t t82 = ebp;
        const uint32_t t83 = 0x1a5a26cu;
        /* 47018c jl 0x470154 */
        if ((int32_t)t82 < (int32_t)t83) {
        fl_z = (uint32_t)t82 == (uint32_t)t83; fl_s = ((int32_t)(uint32_t)(t82 - t83) < 0);
        goto L_470154;
        }
        fl_z = (uint32_t)t82 == (uint32_t)t83; fl_s = ((int32_t)(uint32_t)(t82 - t83) < 0);
        goto L_47018e;
        L_47015b: COVX(0x47015b);
        /* 47015b mov edi, esi */
        edi = esi;
        /* 47015d lea ecx, [ecx] */
        ecx = (uint32_t)(ecx);
        goto L_470160;
        L_47025f: COVX(0x47025f);
        /* 47025f cmp al, 0x2 */
        const uint32_t t84 = ((eax >> 0) & 0xFFu);
        const uint32_t t85 = 0x2u;
        /* 470261 jne 0x47026c */
        if ((uint8_t)t84 != (uint8_t)t85) {
        fl_z = (uint8_t)t84 == (uint8_t)t85; fl_s = ((int8_t)(uint8_t)(t84 - t85) < 0);
        goto L_47026c;
        }
        fl_z = (uint8_t)t84 == (uint8_t)t85; fl_s = ((int8_t)(uint8_t)(t84 - t85) < 0);
        goto L_470263;
        L_470257: COVX(0x470257);
        /* 470257 cmp dword ptr [0x1dd92a0], ebx */
        const uint32_t t86 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t87 = ebx;
        /* 47025d jmp 0x47026e */
        fl_z = (uint32_t)t86 == (uint32_t)t87; fl_s = ((int32_t)(uint32_t)(t86 - t87) < 0);
        goto L_47026e;
        L_470220: COVX(0x470220);
        /* 470220 mov eax, dword ptr [esi + 0x1c] */
        eax = rd32((gp(g, esi) + 0x1c));
        /* 470223 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 470225 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 47022a cmp eax, ebx */
        const uint32_t t88 = eax;
        const uint32_t t89 = ebx;
        /* 47022c je 0x470234 */
        if (t88 == t89) {
        fl_z = (uint32_t)t88 == (uint32_t)t89; fl_s = ((int32_t)(uint32_t)(t88 - t89) < 0);
        goto L_470234;
        }
        fl_z = (uint32_t)t88 == (uint32_t)t89; fl_s = ((int32_t)(uint32_t)(t88 - t89) < 0);
        goto L_47022e;
        L_4701f4: COVX(0x4701f4);
        /* 4701f4 mov dword ptr [0x1a5a274], ebx */
        wr32(g + (uint32_t)(0x1a5a274u), ebx);
        /* 4701fa cmp dword ptr [esi + 0xc], ebx */
        const uint32_t t90 = rd32((gp(g, esi) + 0xc));
        const uint32_t t91 = ebx;
        /* 4701fd je 0x470208 */
        if (t90 == t91) {
        fl_z = (uint32_t)t90 == (uint32_t)t91; fl_s = ((int32_t)(uint32_t)(t90 - t91) < 0);
        goto L_470208;
        }
        fl_z = (uint32_t)t90 == (uint32_t)t91; fl_s = ((int32_t)(uint32_t)(t90 - t91) < 0);
        goto L_4701ff;
        L_4701ee: COVX(0x4701ee);
        /* 4701ee push esi */
        const uint32_t t92 = esi;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 4701ef call eax */
        const uint32_t t93 = eax;
        CALLI(t93, 0x4701f1u, 0, 0);
        /* 4701f1 add esp, 0x4 */
        const uint32_t t94 = (uint32_t)(esp + 0x4u);
        esp = t94;
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_4701f4;
        L_4701cd: COVX(0x4701cd);
        /* 4701cd mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        goto L_4701d2;
        L_47018e: COVX(0x47018e);
        /* 47018e call 0x493a90 */
        CALL(sub_493a90, 0x493a90u, 0x470193u, 0, 0);
        /* 470193 jmp 0x4701cd */
        goto L_4701cd;
        L_470160: COVX(0x470160);
        /* 470160 cmp dword ptr [esi + 0x20], ebx */
        const uint32_t t95 = rd32((gp(g, esi) + 0x20));
        const uint32_t t96 = ebx;
        /* 470163 je 0x47017d */
        if (t95 == t96) {
        fl_z = (uint32_t)t95 == (uint32_t)t96; fl_s = ((int32_t)(uint32_t)(t95 - t96) < 0);
        goto L_47017d;
        }
        fl_z = (uint32_t)t95 == (uint32_t)t96; fl_s = ((int32_t)(uint32_t)(t95 - t96) < 0);
        goto L_470165;
        L_47026c: COVX(0x47026c);
        /* 47026c cmp al, 0x3 */
        const uint32_t t97 = ((eax >> 0) & 0xFFu);
        const uint32_t t98 = 0x3u;
        fl_z = (uint8_t)t97 == (uint8_t)t98; fl_s = ((int8_t)(uint8_t)(t97 - t98) < 0);
        goto L_47026e;
        L_470263: COVX(0x470263);
        /* 470263 cmp dword ptr [0x1dd92a0], 0x1 */
        const uint32_t t99 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t100 = 0x1u;
        /* 47026a jmp 0x47026e */
        fl_z = (uint32_t)t99 == (uint32_t)t100; fl_s = ((int32_t)(uint32_t)(t99 - t100) < 0);
        goto L_47026e;
        L_47026e: COVX(0x47026e);
        /* 47026e je 0x4702bb */
        if (fl_z) {
        goto L_4702bb;
        }
        goto L_470270;
        L_470234: COVX(0x470234);
        /* 470234 mov dword ptr [0x1a5a274], ebx */
        wr32(g + (uint32_t)(0x1a5a274u), ebx);
        /* 47023a cmp dword ptr [esi + 0xc], ebx */
        const uint32_t t101 = rd32((gp(g, esi) + 0xc));
        const uint32_t t102 = ebx;
        /* 47023d je 0x470248 */
        if (t101 == t102) {
        fl_z = (uint32_t)t101 == (uint32_t)t102; fl_s = ((int32_t)(uint32_t)(t101 - t102) < 0);
        goto L_470248;
        }
        fl_z = (uint32_t)t101 == (uint32_t)t102; fl_s = ((int32_t)(uint32_t)(t101 - t102) < 0);
        goto L_47023f;
        L_47022e: COVX(0x47022e);
        /* 47022e push esi */
        const uint32_t t103 = esi;
        esp -= 4; wr32(gp(g, esp), t103);
        /* 47022f call eax */
        const uint32_t t104 = eax;
        CALLI(t104, 0x470231u, 0, 0);
        /* 470231 add esp, 0x4 */
        const uint32_t t105 = (uint32_t)(esp + 0x4u);
        esp = t105;
        fl_z = t105 == 0; fl_s = ((int32_t)t105 < 0);
        goto L_470234;
        L_470208: COVX(0x470208);
        /* 470208 mov esi, edi */
        esi = edi;
        /* 47020a cmp edi, ebp */
        const uint32_t t106 = edi;
        const uint32_t t107 = ebp;
        /* 47020c jne 0x4701e0 */
        if (t106 != t107) {
        fl_z = (uint32_t)t106 == (uint32_t)t107; fl_s = ((int32_t)(uint32_t)(t106 - t107) < 0);
        goto L_4701e0;
        }
        fl_z = (uint32_t)t106 == (uint32_t)t107; fl_s = ((int32_t)(uint32_t)(t106 - t107) < 0);
        goto L_47020e;
        L_4701ff: COVX(0x4701ff);
        /* 4701ff push esi */
        const uint32_t t108 = esi;
        esp -= 4; wr32(gp(g, esp), t108);
        /* 470200 call 0x46f9c0 */
        CALL(nat_46f9c0, 0x46f9c0u, 0x470205u, 0, 0);
        /* 470205 add esp, 0x4 */
        const uint32_t t109 = (uint32_t)(esp + 0x4u);
        esp = t109;
        fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
        goto L_470208;
        L_47017d: COVX(0x47017d);
        /* 47017d mov esi, dword ptr [esi] */
        esi = rd32(gp(g, esi));
        /* 47017f cmp esi, edi */
        const uint32_t t110 = esi;
        const uint32_t t111 = edi;
        /* 470181 jne 0x470160 */
        if (t110 != t111) {
        fl_z = (uint32_t)t110 == (uint32_t)t111; fl_s = ((int32_t)(uint32_t)(t110 - t111) < 0);
        goto L_470160;
        }
        fl_z = (uint32_t)t110 == (uint32_t)t111; fl_s = ((int32_t)(uint32_t)(t110 - t111) < 0);
        goto L_470183;
        L_470165: COVX(0x470165);
        /* 470165 cmp dword ptr [esi + 0x34], ebx */
        const uint32_t t112 = rd32((gp(g, esi) + 0x34));
        const uint32_t t113 = ebx;
        /* 470168 je 0x47017d */
        if (t112 == t113) {
        fl_z = (uint32_t)t112 == (uint32_t)t113; fl_s = ((int32_t)(uint32_t)(t112 - t113) < 0);
        goto L_47017d;
        }
        fl_z = (uint32_t)t112 == (uint32_t)t113; fl_s = ((int32_t)(uint32_t)(t112 - t113) < 0);
        goto L_47016a;
        L_4702bb: COVX(0x4702bb);
        /* 4702bb call 0x4785a0 */
        CALL(sub_4785a0, 0x4785a0u, 0x4702c0u, 0, 0);
        /* 4702c0 mov esi, dword ptr [0x1a5a254] */
        esi = rd32(g + (uint32_t)(0x1a5a254u));
        /* 4702c6 xor ebx, ebx */
        ebx = 0u;
        /* 4702c8 cmp esi, ebx */
        const uint32_t t114 = esi;
        const uint32_t t115 = ebx;
        /* 4702ca je 0x4702fe */
        if (t114 == t115) {
        fl_z = (uint32_t)t114 == (uint32_t)t115; fl_s = ((int32_t)(uint32_t)(t114 - t115) < 0);
        goto L_4702fe;
        }
        fl_z = (uint32_t)t114 == (uint32_t)t115; fl_s = ((int32_t)(uint32_t)(t114 - t115) < 0);
        goto L_4702cc;
        L_470270: COVX(0x470270);
        /* 470270 mov ebx, 0x1a5a25c */
        ebx = 0x1a5a25cu;
        goto L_470275;
        L_470248: COVX(0x470248);
        /* 470248 mov esi, edi */
        esi = edi;
        /* 47024a cmp edi, ebp */
        const uint32_t t116 = edi;
        const uint32_t t117 = ebp;
        /* 47024c jne 0x470220 */
        if (t116 != t117) {
        fl_z = (uint32_t)t116 == (uint32_t)t117; fl_s = ((int32_t)(uint32_t)(t116 - t117) < 0);
        goto L_470220;
        }
        fl_z = (uint32_t)t116 == (uint32_t)t117; fl_s = ((int32_t)(uint32_t)(t116 - t117) < 0);
        goto L_47024e;
        L_47023f: COVX(0x47023f);
        /* 47023f push esi */
        const uint32_t t118 = esi;
        esp -= 4; wr32(gp(g, esp), t118);
        /* 470240 call 0x46f9c0 */
        CALL(nat_46f9c0, 0x46f9c0u, 0x470245u, 0, 0);
        /* 470245 add esp, 0x4 */
        const uint32_t t119 = (uint32_t)(esp + 0x4u);
        esp = t119;
        fl_z = t119 == 0; fl_s = ((int32_t)t119 < 0);
        goto L_470248;
        L_47020e: COVX(0x47020e);
        /* 47020e mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        goto L_470213;
        L_47016a: COVX(0x47016a);
        /* 47016a fld dword ptr [0xb087cc] */
        const double t120 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 470170 push ecx */
        const uint32_t t121 = ecx;
        esp -= 4; wr32(gp(g, esp), t121);
        /* 470171 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t120);
        /* 470174 push esi */
        const uint32_t t122 = esi;
        esp -= 4; wr32(gp(g, esp), t122);
        /* 470175 call 0x492f60 */
        if (!WALK_RELAX_SKIP_Q(g, esi)) CALL(sub_492f60, 0x492f60u, 0x47017au, 0, 0);   /* relax_cull_q */
        /* 47017a add esp, 0x8 */
        const uint32_t t123 = (uint32_t)(esp + 0x8u);
        esp = t123;
        fl_z = t123 == 0; fl_s = ((int32_t)t123 < 0);
        goto L_47017d;
        L_4702fe: COVX(0x4702fe);
        /* 4702fe mov esi, dword ptr [0x1a5a258] */
        esi = rd32(g + (uint32_t)(0x1a5a258u));
        /* 470304 cmp esi, ebx */
        const uint32_t t124 = esi;
        const uint32_t t125 = ebx;
        /* 470306 je 0x47033e */
        if (t124 == t125) {
        fl_z = (uint32_t)t124 == (uint32_t)t125; fl_s = ((int32_t)(uint32_t)(t124 - t125) < 0);
        goto L_47033e;
        }
        fl_z = (uint32_t)t124 == (uint32_t)t125; fl_s = ((int32_t)(uint32_t)(t124 - t125) < 0);
        goto L_470308;
        L_4702cc: COVX(0x4702cc);
        /* 4702cc mov ebp, esi */
        ebp = esi;
        /* 4702ce mov edi, edi */
        goto L_4702d0;
        L_470275: COVX(0x470275);
        /* 470275 mov esi, dword ptr [ebx] */
        esi = rd32(gp(g, ebx));
        /* 470277 test esi, esi */
        const uint32_t t126 = (esi & esi);
        /* 470279 je 0x4702b0 */
        if (t126 == 0) {
        fl_z = t126 == 0; fl_s = ((int32_t)t126 < 0);
        goto L_4702b0;
        }
        fl_z = t126 == 0; fl_s = ((int32_t)t126 < 0);
        goto L_47027b;
        L_47024e: COVX(0x47024e);
        /* 47024e mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        goto L_470253;
        L_47033e: COVX(0x47033e);
        /* 47033e mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        /* 470343 cmp al, 0x1 */
        const uint32_t t127 = ((eax >> 0) & 0xFFu);
        const uint32_t t128 = 0x1u;
        /* 470345 jne 0x47034f */
        if ((uint8_t)t127 != (uint8_t)t128) {
        fl_z = (uint8_t)t127 == (uint8_t)t128; fl_s = ((int8_t)(uint8_t)(t127 - t128) < 0);
        goto L_47034f;
        }
        fl_z = (uint8_t)t127 == (uint8_t)t128; fl_s = ((int8_t)(uint8_t)(t127 - t128) < 0);
        goto L_470347;
        L_470308: COVX(0x470308);
        /* 470308 mov ebp, esi */
        ebp = esi;
        /* 47030a lea ebx, [ebx] */
        ebx = (uint32_t)(ebx);
        goto L_470310;
        L_4702d0: COVX(0x4702d0);
        /* 4702d0 mov eax, dword ptr [esi + 0x24] */
        eax = rd32((gp(g, esi) + 0x24));
        /* 4702d3 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 4702d5 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 4702da cmp eax, ebx */
        const uint32_t t129 = eax;
        const uint32_t t130 = ebx;
        /* 4702dc je 0x4702e4 */
        if (t129 == t130) {
        fl_z = (uint32_t)t129 == (uint32_t)t130; fl_s = ((int32_t)(uint32_t)(t129 - t130) < 0);
        goto L_4702e4;
        }
        fl_z = (uint32_t)t129 == (uint32_t)t130; fl_s = ((int32_t)(uint32_t)(t129 - t130) < 0);
        goto L_4702de;
        L_4702b0: COVX(0x4702b0);
        /* 4702b0 add ebx, 0x4 */
        const uint32_t t131 = (uint32_t)(ebx + 0x4u);
        ebx = t131;
        /* 4702b3 cmp ebx, 0x1a5a26c */
        const uint32_t t132 = ebx;
        const uint32_t t133 = 0x1a5a26cu;
        /* 4702b9 jl 0x470275 */
        if ((int32_t)t132 < (int32_t)t133) {
        fl_z = (uint32_t)t132 == (uint32_t)t133; fl_s = ((int32_t)(uint32_t)(t132 - t133) < 0);
        goto L_470275;
        }
        fl_z = (uint32_t)t132 == (uint32_t)t133; fl_s = ((int32_t)(uint32_t)(t132 - t133) < 0);
        goto L_4702bb;
        L_47027b: COVX(0x47027b);
        /* 47027b mov ebp, esi */
        ebp = esi;
        goto L_47027d;
        L_47034f: COVX(0x47034f);
        /* 47034f cmp al, 0x2 */
        const uint32_t t134 = ((eax >> 0) & 0xFFu);
        const uint32_t t135 = 0x2u;
        /* 470351 jne 0x47035c */
        if ((uint8_t)t134 != (uint8_t)t135) {
        fl_z = (uint8_t)t134 == (uint8_t)t135; fl_s = ((int8_t)(uint8_t)(t134 - t135) < 0);
        goto L_47035c;
        }
        fl_z = (uint8_t)t134 == (uint8_t)t135; fl_s = ((int8_t)(uint8_t)(t134 - t135) < 0);
        goto L_470353;
        L_470347: COVX(0x470347);
        /* 470347 cmp dword ptr [0x1dd92a0], ebx */
        const uint32_t t136 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t137 = ebx;
        /* 47034d jmp 0x47035e */
        fl_z = (uint32_t)t136 == (uint32_t)t137; fl_s = ((int32_t)(uint32_t)(t136 - t137) < 0);
        goto L_47035e;
        L_470310: COVX(0x470310);
        /* 470310 mov eax, dword ptr [esi + 0x24] */
        eax = rd32((gp(g, esi) + 0x24));
        /* 470313 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 470315 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 47031a cmp eax, ebx */
        const uint32_t t138 = eax;
        const uint32_t t139 = ebx;
        /* 47031c je 0x470324 */
        if (t138 == t139) {
        fl_z = (uint32_t)t138 == (uint32_t)t139; fl_s = ((int32_t)(uint32_t)(t138 - t139) < 0);
        goto L_470324;
        }
        fl_z = (uint32_t)t138 == (uint32_t)t139; fl_s = ((int32_t)(uint32_t)(t138 - t139) < 0);
        goto L_47031e;
        L_4702e4: COVX(0x4702e4);
        /* 4702e4 mov dword ptr [0x1a5a274], ebx */
        wr32(g + (uint32_t)(0x1a5a274u), ebx);
        /* 4702ea cmp dword ptr [esi + 0xc], ebx */
        const uint32_t t140 = rd32((gp(g, esi) + 0xc));
        const uint32_t t141 = ebx;
        /* 4702ed je 0x4702f8 */
        if (t140 == t141) {
        fl_z = (uint32_t)t140 == (uint32_t)t141; fl_s = ((int32_t)(uint32_t)(t140 - t141) < 0);
        goto L_4702f8;
        }
        fl_z = (uint32_t)t140 == (uint32_t)t141; fl_s = ((int32_t)(uint32_t)(t140 - t141) < 0);
        goto L_4702ef;
        L_4702de: COVX(0x4702de);
        /* 4702de push esi */
        const uint32_t t142 = esi;
        esp -= 4; wr32(gp(g, esp), t142);
        /* 4702df call eax */
        const uint32_t t143 = eax;
        CALLI(t143, 0x4702e1u, 0, 0);
        /* 4702e1 add esp, 0x4 */
        const uint32_t t144 = (uint32_t)(esp + 0x4u);
        esp = t144;
        fl_z = t144 == 0; fl_s = ((int32_t)t144 < 0);
        goto L_4702e4;
        L_47027d: COVX(0x47027d);
        /* 47027d mov eax, dword ptr [esi + 0x1c] */
        eax = rd32((gp(g, esi) + 0x1c));
        /* 470280 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 470282 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 470287 test eax, eax */
        const uint32_t t145 = (eax & eax);
        /* 470289 je 0x470291 */
        if (t145 == 0) {
        fl_z = t145 == 0; fl_s = ((int32_t)t145 < 0);
        goto L_470291;
        }
        fl_z = t145 == 0; fl_s = ((int32_t)t145 < 0);
        goto L_47028b;
        L_47035c: COVX(0x47035c);
        /* 47035c cmp al, 0x3 */
        const uint32_t t146 = ((eax >> 0) & 0xFFu);
        const uint32_t t147 = 0x3u;
        fl_z = (uint8_t)t146 == (uint8_t)t147; fl_s = ((int8_t)(uint8_t)(t146 - t147) < 0);
        goto L_47035e;
        L_470353: COVX(0x470353);
        /* 470353 cmp dword ptr [0x1dd92a0], 0x1 */
        const uint32_t t148 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t149 = 0x1u;
        /* 47035a jmp 0x47035e */
        fl_z = (uint32_t)t148 == (uint32_t)t149; fl_s = ((int32_t)(uint32_t)(t148 - t149) < 0);
        goto L_47035e;
        L_47035e: COVX(0x47035e);
        /* 47035e je 0x4703b2 */
        if (fl_z) {
        goto L_4703b2;
        }
        goto L_470360;
        L_470324: COVX(0x470324);
        /* 470324 mov dword ptr [0x1a5a274], ebx */
        wr32(g + (uint32_t)(0x1a5a274u), ebx);
        /* 47032a cmp dword ptr [esi + 0xc], ebx */
        const uint32_t t150 = rd32((gp(g, esi) + 0xc));
        const uint32_t t151 = ebx;
        /* 47032d je 0x470338 */
        if (t150 == t151) {
        fl_z = (uint32_t)t150 == (uint32_t)t151; fl_s = ((int32_t)(uint32_t)(t150 - t151) < 0);
        goto L_470338;
        }
        fl_z = (uint32_t)t150 == (uint32_t)t151; fl_s = ((int32_t)(uint32_t)(t150 - t151) < 0);
        goto L_47032f;
        L_47031e: COVX(0x47031e);
        /* 47031e push esi */
        const uint32_t t152 = esi;
        esp -= 4; wr32(gp(g, esp), t152);
        /* 47031f call eax */
        const uint32_t t153 = eax;
        CALLI(t153, 0x470321u, 0, 0);
        /* 470321 add esp, 0x4 */
        const uint32_t t154 = (uint32_t)(esp + 0x4u);
        esp = t154;
        fl_z = t154 == 0; fl_s = ((int32_t)t154 < 0);
        goto L_470324;
        L_4702f8: COVX(0x4702f8);
        /* 4702f8 mov esi, edi */
        esi = edi;
        /* 4702fa cmp edi, ebp */
        const uint32_t t155 = edi;
        const uint32_t t156 = ebp;
        /* 4702fc jne 0x4702d0 */
        if (t155 != t156) {
        fl_z = (uint32_t)t155 == (uint32_t)t156; fl_s = ((int32_t)(uint32_t)(t155 - t156) < 0);
        goto L_4702d0;
        }
        fl_z = (uint32_t)t155 == (uint32_t)t156; fl_s = ((int32_t)(uint32_t)(t155 - t156) < 0);
        goto L_4702fe;
        L_4702ef: COVX(0x4702ef);
        /* 4702ef push esi */
        const uint32_t t157 = esi;
        esp -= 4; wr32(gp(g, esp), t157);
        /* 4702f0 call 0x46fa60 */
        CALL(nat_46fa60, 0x46fa60u, 0x4702f5u, 0, 0);
        /* 4702f5 add esp, 0x4 */
        const uint32_t t158 = (uint32_t)(esp + 0x4u);
        esp = t158;
        fl_z = t158 == 0; fl_s = ((int32_t)t158 < 0);
        goto L_4702f8;
        L_470291: COVX(0x470291);
        /* 470291 cmp dword ptr [esi + 0xc], 0x0 */
        const uint32_t t159 = rd32((gp(g, esi) + 0xc));
        const uint32_t t160 = 0x0u;
        /* 470295 mov dword ptr [0x1a5a274], 0x0 */
        wr32(g + (uint32_t)(0x1a5a274u), 0x0u);
        /* 47029f je 0x4702aa */
        if (t159 == t160) {
        fl_z = (uint32_t)t159 == (uint32_t)t160; fl_s = ((int32_t)(uint32_t)(t159 - t160) < 0);
        goto L_4702aa;
        }
        fl_z = (uint32_t)t159 == (uint32_t)t160; fl_s = ((int32_t)(uint32_t)(t159 - t160) < 0);
        goto L_4702a1;
        L_47028b: COVX(0x47028b);
        /* 47028b push esi */
        const uint32_t t161 = esi;
        esp -= 4; wr32(gp(g, esp), t161);
        /* 47028c call eax */
        const uint32_t t162 = eax;
        CALLI(t162, 0x47028eu, 0, 0);
        /* 47028e add esp, 0x4 */
        const uint32_t t163 = (uint32_t)(esp + 0x4u);
        esp = t163;
        fl_z = t163 == 0; fl_s = ((int32_t)t163 < 0);
        goto L_470291;
        L_4703b2: COVX(0x4703b2);
        /* 4703b2 mov esi, dword ptr [0x1a5a254] */
        esi = rd32(g + (uint32_t)(0x1a5a254u));
        /* 4703b8 cmp esi, ebx */
        const uint32_t t164 = esi;
        const uint32_t t165 = ebx;
        /* 4703ba je 0x4703f3 */
        if (t164 == t165) {
        fl_z = (uint32_t)t164 == (uint32_t)t165; fl_s = ((int32_t)(uint32_t)(t164 - t165) < 0);
        goto L_4703f3;
        }
        fl_z = (uint32_t)t164 == (uint32_t)t165; fl_s = ((int32_t)(uint32_t)(t164 - t165) < 0);
        goto L_4703bc;
        L_470360: COVX(0x470360);
        /* 470360 mov ebx, 0x1a5a25c */
        ebx = 0x1a5a25cu;
        goto L_470365;
        L_470338: COVX(0x470338);
        /* 470338 mov esi, edi */
        esi = edi;
        /* 47033a cmp edi, ebp */
        const uint32_t t166 = edi;
        const uint32_t t167 = ebp;
        /* 47033c jne 0x470310 */
        if (t166 != t167) {
        fl_z = (uint32_t)t166 == (uint32_t)t167; fl_s = ((int32_t)(uint32_t)(t166 - t167) < 0);
        goto L_470310;
        }
        fl_z = (uint32_t)t166 == (uint32_t)t167; fl_s = ((int32_t)(uint32_t)(t166 - t167) < 0);
        goto L_47033e;
        L_47032f: COVX(0x47032f);
        /* 47032f push esi */
        const uint32_t t168 = esi;
        esp -= 4; wr32(gp(g, esp), t168);
        /* 470330 call 0x46fa60 */
        CALL(nat_46fa60, 0x46fa60u, 0x470335u, 0, 0);
        /* 470335 add esp, 0x4 */
        const uint32_t t169 = (uint32_t)(esp + 0x4u);
        esp = t169;
        fl_z = t169 == 0; fl_s = ((int32_t)t169 < 0);
        goto L_470338;
        L_4702aa: COVX(0x4702aa);
        /* 4702aa mov esi, edi */
        esi = edi;
        /* 4702ac cmp edi, ebp */
        const uint32_t t170 = edi;
        const uint32_t t171 = ebp;
        /* 4702ae jne 0x47027d */
        if (t170 != t171) {
        fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
        goto L_47027d;
        }
        fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
        goto L_4702b0;
        L_4702a1: COVX(0x4702a1);
        /* 4702a1 push esi */
        const uint32_t t172 = esi;
        esp -= 4; wr32(gp(g, esp), t172);
        /* 4702a2 call 0x46f9c0 */
        CALL(nat_46f9c0, 0x46f9c0u, 0x4702a7u, 0, 0);
        /* 4702a7 add esp, 0x4 */
        const uint32_t t173 = (uint32_t)(esp + 0x4u);
        esp = t173;
        fl_z = t173 == 0; fl_s = ((int32_t)t173 < 0);
        goto L_4702aa;
        L_4703f3: COVX(0x4703f3);
        /* 4703f3 mov esi, dword ptr [0x1a5a258] */
        esi = rd32(g + (uint32_t)(0x1a5a258u));
        /* 4703f9 cmp esi, ebx */
        const uint32_t t174 = esi;
        const uint32_t t175 = ebx;
        /* 4703fb je 0x470433 */
        if (t174 == t175) {
        fl_z = (uint32_t)t174 == (uint32_t)t175; fl_s = ((int32_t)(uint32_t)(t174 - t175) < 0);
        goto L_470433;
        }
        fl_z = (uint32_t)t174 == (uint32_t)t175; fl_s = ((int32_t)(uint32_t)(t174 - t175) < 0);
        goto L_4703fd;
        L_4703bc: COVX(0x4703bc);
        /* 4703bc mov ebp, esi */
        ebp = esi;
        /* 4703be mov edi, edi */
        goto L_4703c0;
        L_470365: COVX(0x470365);
        /* 470365 mov esi, dword ptr [ebx] */
        esi = rd32(gp(g, ebx));
        /* 470367 test esi, esi */
        const uint32_t t176 = (esi & esi);
        /* 470369 je 0x4703a0 */
        if (t176 == 0) {
        fl_z = t176 == 0; fl_s = ((int32_t)t176 < 0);
        goto L_4703a0;
        }
        fl_z = t176 == 0; fl_s = ((int32_t)t176 < 0);
        goto L_47036b;
        L_470433: COVX(0x470433);
        /* 470433 cmp al, 0x1 */
        const uint32_t t177 = ((eax >> 0) & 0xFFu);
        const uint32_t t178 = 0x1u;
        /* 470435 jne 0x47043f */
        if ((uint8_t)t177 != (uint8_t)t178) {
        fl_z = (uint8_t)t177 == (uint8_t)t178; fl_s = ((int8_t)(uint8_t)(t177 - t178) < 0);
        goto L_47043f;
        }
        fl_z = (uint8_t)t177 == (uint8_t)t178; fl_s = ((int8_t)(uint8_t)(t177 - t178) < 0);
        goto L_470437;
        L_4703fd: COVX(0x4703fd);
        /* 4703fd mov ebp, esi */
        ebp = esi;
        goto L_470400;
        L_4703c0: COVX(0x4703c0);
        /* 4703c0 mov eax, dword ptr [esi + 0x28] */
        eax = rd32((gp(g, esi) + 0x28));
        /* 4703c3 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 4703c5 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 4703ca cmp eax, ebx */
        const uint32_t t179 = eax;
        const uint32_t t180 = ebx;
        /* 4703cc je 0x4703d4 */
        if (t179 == t180) {
        fl_z = (uint32_t)t179 == (uint32_t)t180; fl_s = ((int32_t)(uint32_t)(t179 - t180) < 0);
        goto L_4703d4;
        }
        fl_z = (uint32_t)t179 == (uint32_t)t180; fl_s = ((int32_t)(uint32_t)(t179 - t180) < 0);
        goto L_4703ce;
        L_4703a0: COVX(0x4703a0);
        /* 4703a0 add ebx, 0x4 */
        const uint32_t t181 = (uint32_t)(ebx + 0x4u);
        ebx = t181;
        /* 4703a3 cmp ebx, 0x1a5a26c */
        const uint32_t t182 = ebx;
        const uint32_t t183 = 0x1a5a26cu;
        /* 4703a9 jl 0x470365 */
        if ((int32_t)t182 < (int32_t)t183) {
        fl_z = (uint32_t)t182 == (uint32_t)t183; fl_s = ((int32_t)(uint32_t)(t182 - t183) < 0);
        goto L_470365;
        }
        fl_z = (uint32_t)t182 == (uint32_t)t183; fl_s = ((int32_t)(uint32_t)(t182 - t183) < 0);
        goto L_4703ab;
        L_47036b: COVX(0x47036b);
        /* 47036b mov ebp, esi */
        ebp = esi;
        goto L_47036d;
        L_47043f: COVX(0x47043f);
        /* 47043f cmp al, 0x2 */
        const uint32_t t184 = ((eax >> 0) & 0xFFu);
        const uint32_t t185 = 0x2u;
        /* 470441 jne 0x47044c */
        if ((uint8_t)t184 != (uint8_t)t185) {
        fl_z = (uint8_t)t184 == (uint8_t)t185; fl_s = ((int8_t)(uint8_t)(t184 - t185) < 0);
        goto L_47044c;
        }
        fl_z = (uint8_t)t184 == (uint8_t)t185; fl_s = ((int8_t)(uint8_t)(t184 - t185) < 0);
        goto L_470443;
        L_470437: COVX(0x470437);
        /* 470437 cmp dword ptr [0x1dd92a0], ebx */
        const uint32_t t186 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t187 = ebx;
        /* 47043d jmp 0x47044e */
        fl_z = (uint32_t)t186 == (uint32_t)t187; fl_s = ((int32_t)(uint32_t)(t186 - t187) < 0);
        goto L_47044e;
        L_470400: COVX(0x470400);
        /* 470400 mov eax, dword ptr [esi + 0x28] */
        eax = rd32((gp(g, esi) + 0x28));
        /* 470403 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 470405 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 47040a cmp eax, ebx */
        const uint32_t t188 = eax;
        const uint32_t t189 = ebx;
        /* 47040c je 0x470414 */
        if (t188 == t189) {
        fl_z = (uint32_t)t188 == (uint32_t)t189; fl_s = ((int32_t)(uint32_t)(t188 - t189) < 0);
        goto L_470414;
        }
        fl_z = (uint32_t)t188 == (uint32_t)t189; fl_s = ((int32_t)(uint32_t)(t188 - t189) < 0);
        goto L_47040e;
        L_4703d4: COVX(0x4703d4);
        /* 4703d4 mov dword ptr [0x1a5a274], ebx */
        wr32(g + (uint32_t)(0x1a5a274u), ebx);
        /* 4703da cmp dword ptr [esi + 0xc], ebx */
        const uint32_t t190 = rd32((gp(g, esi) + 0xc));
        const uint32_t t191 = ebx;
        /* 4703dd je 0x4703e8 */
        if (t190 == t191) {
        fl_z = (uint32_t)t190 == (uint32_t)t191; fl_s = ((int32_t)(uint32_t)(t190 - t191) < 0);
        goto L_4703e8;
        }
        fl_z = (uint32_t)t190 == (uint32_t)t191; fl_s = ((int32_t)(uint32_t)(t190 - t191) < 0);
        goto L_4703df;
        L_4703ce: COVX(0x4703ce);
        /* 4703ce push esi */
        const uint32_t t192 = esi;
        esp -= 4; wr32(gp(g, esp), t192);
        /* 4703cf call eax */
        const uint32_t t193 = eax;
        CALLI(t193, 0x4703d1u, 0, 0);
        /* 4703d1 add esp, 0x4 */
        const uint32_t t194 = (uint32_t)(esp + 0x4u);
        esp = t194;
        fl_z = t194 == 0; fl_s = ((int32_t)t194 < 0);
        goto L_4703d4;
        L_4703ab: COVX(0x4703ab);
        /* 4703ab mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        /* 4703b0 xor ebx, ebx */
        ebx = 0u;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4703b2;
        L_47036d: COVX(0x47036d);
        /* 47036d mov eax, dword ptr [esi + 0x24] */
        eax = rd32((gp(g, esi) + 0x24));
        /* 470370 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 470372 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 470377 test eax, eax */
        const uint32_t t195 = (eax & eax);
        /* 470379 je 0x470381 */
        if (t195 == 0) {
        fl_z = t195 == 0; fl_s = ((int32_t)t195 < 0);
        goto L_470381;
        }
        fl_z = t195 == 0; fl_s = ((int32_t)t195 < 0);
        goto L_47037b;
        L_47044c: COVX(0x47044c);
        /* 47044c cmp al, 0x3 */
        const uint32_t t196 = ((eax >> 0) & 0xFFu);
        const uint32_t t197 = 0x3u;
        fl_z = (uint8_t)t196 == (uint8_t)t197; fl_s = ((int8_t)(uint8_t)(t196 - t197) < 0);
        goto L_47044e;
        L_470443: COVX(0x470443);
        /* 470443 cmp dword ptr [0x1dd92a0], 0x1 */
        const uint32_t t198 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t199 = 0x1u;
        /* 47044a jmp 0x47044e */
        fl_z = (uint32_t)t198 == (uint32_t)t199; fl_s = ((int32_t)(uint32_t)(t198 - t199) < 0);
        goto L_47044e;
        L_47044e: COVX(0x47044e);
        /* 47044e je 0x47049b */
        if (fl_z) {
        goto L_47049b;
        }
        goto L_470450;
        L_470414: COVX(0x470414);
        /* 470414 mov dword ptr [0x1a5a274], ebx */
        wr32(g + (uint32_t)(0x1a5a274u), ebx);
        /* 47041a cmp dword ptr [esi + 0xc], ebx */
        const uint32_t t200 = rd32((gp(g, esi) + 0xc));
        const uint32_t t201 = ebx;
        /* 47041d je 0x470428 */
        if (t200 == t201) {
        fl_z = (uint32_t)t200 == (uint32_t)t201; fl_s = ((int32_t)(uint32_t)(t200 - t201) < 0);
        goto L_470428;
        }
        fl_z = (uint32_t)t200 == (uint32_t)t201; fl_s = ((int32_t)(uint32_t)(t200 - t201) < 0);
        goto L_47041f;
        L_47040e: COVX(0x47040e);
        /* 47040e push esi */
        const uint32_t t202 = esi;
        esp -= 4; wr32(gp(g, esp), t202);
        /* 47040f call eax */
        const uint32_t t203 = eax;
        CALLI(t203, 0x470411u, 0, 0);
        /* 470411 add esp, 0x4 */
        const uint32_t t204 = (uint32_t)(esp + 0x4u);
        esp = t204;
        fl_z = t204 == 0; fl_s = ((int32_t)t204 < 0);
        goto L_470414;
        L_4703e8: COVX(0x4703e8);
        /* 4703e8 mov esi, edi */
        esi = edi;
        /* 4703ea cmp edi, ebp */
        const uint32_t t205 = edi;
        const uint32_t t206 = ebp;
        /* 4703ec jne 0x4703c0 */
        if (t205 != t206) {
        fl_z = (uint32_t)t205 == (uint32_t)t206; fl_s = ((int32_t)(uint32_t)(t205 - t206) < 0);
        goto L_4703c0;
        }
        fl_z = (uint32_t)t205 == (uint32_t)t206; fl_s = ((int32_t)(uint32_t)(t205 - t206) < 0);
        goto L_4703ee;
        L_4703df: COVX(0x4703df);
        /* 4703df push esi */
        const uint32_t t207 = esi;
        esp -= 4; wr32(gp(g, esp), t207);
        /* 4703e0 call 0x46fab0 */
        CALL(nat_46fab0, 0x46fab0u, 0x4703e5u, 0, 0);
        /* 4703e5 add esp, 0x4 */
        const uint32_t t208 = (uint32_t)(esp + 0x4u);
        esp = t208;
        fl_z = t208 == 0; fl_s = ((int32_t)t208 < 0);
        goto L_4703e8;
        L_470381: COVX(0x470381);
        /* 470381 cmp dword ptr [esi + 0xc], 0x0 */
        const uint32_t t209 = rd32((gp(g, esi) + 0xc));
        const uint32_t t210 = 0x0u;
        /* 470385 mov dword ptr [0x1a5a274], 0x0 */
        wr32(g + (uint32_t)(0x1a5a274u), 0x0u);
        /* 47038f je 0x47039a */
        if (t209 == t210) {
        fl_z = (uint32_t)t209 == (uint32_t)t210; fl_s = ((int32_t)(uint32_t)(t209 - t210) < 0);
        goto L_47039a;
        }
        fl_z = (uint32_t)t209 == (uint32_t)t210; fl_s = ((int32_t)(uint32_t)(t209 - t210) < 0);
        goto L_470391;
        L_47037b: COVX(0x47037b);
        /* 47037b push esi */
        const uint32_t t211 = esi;
        esp -= 4; wr32(gp(g, esp), t211);
        /* 47037c call eax */
        const uint32_t t212 = eax;
        CALLI(t212, 0x47037eu, 0, 0);
        /* 47037e add esp, 0x4 */
        const uint32_t t213 = (uint32_t)(esp + 0x4u);
        esp = t213;
        fl_z = t213 == 0; fl_s = ((int32_t)t213 < 0);
        goto L_470381;
        L_47049b: COVX(0x47049b);
        /* 47049b pop edi */
        const uint32_t t214 = rd32(gp(g, esp));
        esp += 4;
        edi = t214;
        /* 47049c pop esi */
        const uint32_t t215 = rd32(gp(g, esp));
        esp += 4;
        esi = t215;
        /* 47049d pop ebp */
        const uint32_t t216 = rd32(gp(g, esp));
        esp += 4;
        ebp = t216;
        /* 47049e mov dword ptr [0x25efee0], 0x3 */
        wr32(g + (uint32_t)(0x25efee0u), 0x3u);
        /* 4704a8 pop ebx */
        const uint32_t t217 = rd32(gp(g, esp));
        esp += 4;
        ebx = t217;
        /* 4704a9 pop ecx */
        const uint32_t t218 = rd32(gp(g, esp));
        esp += 4;
        ecx = t218;
        /* 4704aa ret  */
        esp += 4;
        goto out;
        L_470450: COVX(0x470450);
        /* 470450 mov ebx, 0x1a5a25c */
        ebx = 0x1a5a25cu;
        goto L_470455;
        L_470428: COVX(0x470428);
        /* 470428 mov esi, edi */
        esi = edi;
        /* 47042a cmp edi, ebp */
        const uint32_t t219 = edi;
        const uint32_t t220 = ebp;
        /* 47042c jne 0x470400 */
        if (t219 != t220) {
        fl_z = (uint32_t)t219 == (uint32_t)t220; fl_s = ((int32_t)(uint32_t)(t219 - t220) < 0);
        goto L_470400;
        }
        fl_z = (uint32_t)t219 == (uint32_t)t220; fl_s = ((int32_t)(uint32_t)(t219 - t220) < 0);
        goto L_47042e;
        L_47041f: COVX(0x47041f);
        /* 47041f push esi */
        const uint32_t t221 = esi;
        esp -= 4; wr32(gp(g, esp), t221);
        /* 470420 call 0x46fab0 */
        CALL(nat_46fab0, 0x46fab0u, 0x470425u, 0, 0);
        /* 470425 add esp, 0x4 */
        const uint32_t t222 = (uint32_t)(esp + 0x4u);
        esp = t222;
        fl_z = t222 == 0; fl_s = ((int32_t)t222 < 0);
        goto L_470428;
        L_4703ee: COVX(0x4703ee);
        /* 4703ee mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        goto L_4703f3;
        L_47039a: COVX(0x47039a);
        /* 47039a mov esi, edi */
        esi = edi;
        /* 47039c cmp edi, ebp */
        const uint32_t t223 = edi;
        const uint32_t t224 = ebp;
        /* 47039e jne 0x47036d */
        if (t223 != t224) {
        fl_z = (uint32_t)t223 == (uint32_t)t224; fl_s = ((int32_t)(uint32_t)(t223 - t224) < 0);
        goto L_47036d;
        }
        fl_z = (uint32_t)t223 == (uint32_t)t224; fl_s = ((int32_t)(uint32_t)(t223 - t224) < 0);
        goto L_4703a0;
        L_470391: COVX(0x470391);
        /* 470391 push esi */
        const uint32_t t225 = esi;
        esp -= 4; wr32(gp(g, esp), t225);
        /* 470392 call 0x46fa60 */
        CALL(nat_46fa60, 0x46fa60u, 0x470397u, 0, 0);
        /* 470397 add esp, 0x4 */
        const uint32_t t226 = (uint32_t)(esp + 0x4u);
        esp = t226;
        fl_z = t226 == 0; fl_s = ((int32_t)t226 < 0);
        goto L_47039a;
        L_470455: COVX(0x470455);
        /* 470455 mov esi, dword ptr [ebx] */
        esi = rd32(gp(g, ebx));
        /* 470457 test esi, esi */
        const uint32_t t227 = (esi & esi);
        /* 470459 je 0x470490 */
        if (t227 == 0) {
        fl_z = t227 == 0; fl_s = ((int32_t)t227 < 0);
        goto L_470490;
        }
        fl_z = t227 == 0; fl_s = ((int32_t)t227 < 0);
        goto L_47045b;
        L_47042e: COVX(0x47042e);
        /* 47042e mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        goto L_470433;
        L_470490: COVX(0x470490);
        /* 470490 add ebx, 0x4 */
        const uint32_t t228 = (uint32_t)(ebx + 0x4u);
        ebx = t228;
        /* 470493 cmp ebx, 0x1a5a26c */
        const uint32_t t229 = ebx;
        const uint32_t t230 = 0x1a5a26cu;
        /* 470499 jl 0x470455 */
        if ((int32_t)t229 < (int32_t)t230) {
        fl_z = (uint32_t)t229 == (uint32_t)t230; fl_s = ((int32_t)(uint32_t)(t229 - t230) < 0);
        goto L_470455;
        }
        fl_z = (uint32_t)t229 == (uint32_t)t230; fl_s = ((int32_t)(uint32_t)(t229 - t230) < 0);
        goto L_47049b;
        L_47045b: COVX(0x47045b);
        /* 47045b mov ebp, esi */
        ebp = esi;
        goto L_47045d;
        L_47045d: COVX(0x47045d);
        /* 47045d mov eax, dword ptr [esi + 0x28] */
        eax = rd32((gp(g, esi) + 0x28));
        /* 470460 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 470462 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 470467 test eax, eax */
        const uint32_t t231 = (eax & eax);
        /* 470469 je 0x470471 */
        if (t231 == 0) {
        fl_z = t231 == 0; fl_s = ((int32_t)t231 < 0);
        goto L_470471;
        }
        fl_z = t231 == 0; fl_s = ((int32_t)t231 < 0);
        goto L_47046b;
        L_470471: COVX(0x470471);
        /* 470471 cmp dword ptr [esi + 0xc], 0x0 */
        const uint32_t t232 = rd32((gp(g, esi) + 0xc));
        const uint32_t t233 = 0x0u;
        /* 470475 mov dword ptr [0x1a5a274], 0x0 */
        wr32(g + (uint32_t)(0x1a5a274u), 0x0u);
        /* 47047f je 0x47048a */
        if (t232 == t233) {
        fl_z = (uint32_t)t232 == (uint32_t)t233; fl_s = ((int32_t)(uint32_t)(t232 - t233) < 0);
        goto L_47048a;
        }
        fl_z = (uint32_t)t232 == (uint32_t)t233; fl_s = ((int32_t)(uint32_t)(t232 - t233) < 0);
        goto L_470481;
        L_47046b: COVX(0x47046b);
        /* 47046b push esi */
        const uint32_t t234 = esi;
        esp -= 4; wr32(gp(g, esp), t234);
        /* 47046c call eax */
        const uint32_t t235 = eax;
        CALLI(t235, 0x47046eu, 0, 0);
        /* 47046e add esp, 0x4 */
        const uint32_t t236 = (uint32_t)(esp + 0x4u);
        esp = t236;
        fl_z = t236 == 0; fl_s = ((int32_t)t236 < 0);
        goto L_470471;
        L_47048a: COVX(0x47048a);
        /* 47048a mov esi, edi */
        esi = edi;
        /* 47048c cmp edi, ebp */
        const uint32_t t237 = edi;
        const uint32_t t238 = ebp;
        /* 47048e jne 0x47045d */
        if (t237 != t238) {
        fl_z = (uint32_t)t237 == (uint32_t)t238; fl_s = ((int32_t)(uint32_t)(t237 - t238) < 0);
        goto L_47045d;
        }
        fl_z = (uint32_t)t237 == (uint32_t)t238; fl_s = ((int32_t)(uint32_t)(t237 - t238) < 0);
        goto L_470490;
        L_470481: COVX(0x470481);
        /* 470481 push esi */
        const uint32_t t239 = esi;
        esp -= 4; wr32(gp(g, esp), t239);
        /* 470482 call 0x46fab0 */
        CALL(nat_46fab0, 0x46fab0u, 0x470487u, 0, 0);
        /* 470487 add esp, 0x4 */
        const uint32_t t240 = (uint32_t)(esp + 0x4u);
        esp = t240;
        fl_z = t240 == 0; fl_s = ((int32_t)t240 < 0);
        goto L_47048a;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_470010_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_470010(s, g, SELF, 0); }
static void *nat_470010(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x470010U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_470010(s, g, SELF, 1); else body_470010_pc53(s, g, SELF);
    return memory;
}
static inline __attribute__((always_inline)) void body_46f920(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_46f920: COVX(0x46f920);
        /* 46f920 push ebx */
        const uint32_t t0 = ebx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 46f921 push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 46f922 mov esi, eax */
        esi = eax;
        /* 46f924 push edi */
        const uint32_t t2 = edi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 46f925 mov ebx, esi */
        ebx = esi;
        /* 46f927 jmp 0x46f930 */
        goto L_46f930;
        L_46f930: COVX(0x46f930);
        /* 46f930 mov eax, dword ptr [esi + 0x14] */
        eax = rd32((gp(g, esi) + 0x14));
        /* 46f933 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 46f935 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 46f93a test eax, eax */
        const uint32_t t3 = (eax & eax);
        /* 46f93c je 0x46f944 */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_46f944;
        }
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_46f93e;
        L_46f944: COVX(0x46f944);
        /* 46f944 cmp dword ptr [esi + 0xc], 0x0 */
        const uint32_t t4 = rd32((gp(g, esi) + 0xc));
        const uint32_t t5 = 0x0u;
        /* 46f948 mov dword ptr [0x1a5a274], 0x0 */
        wr32(g + (uint32_t)(0x1a5a274u), 0x0u);
        /* 46f952 je 0x46f95d */
        if (t4 == t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_46f95d;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_46f954;
        L_46f93e: COVX(0x46f93e);
        /* 46f93e push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 46f93f call eax */
        const uint32_t t7 = eax;
        CALLI(t7, 0x46f941u, 0, 0);
        /* 46f941 add esp, 0x4 */
        const uint32_t t8 = (uint32_t)(esp + 0x4u);
        esp = t8;
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_46f944;
        L_46f95d: COVX(0x46f95d);
        /* 46f95d mov esi, edi */
        esi = edi;
        /* 46f95f cmp edi, ebx */
        const uint32_t t9 = edi;
        const uint32_t t10 = ebx;
        /* 46f961 jne 0x46f930 */
        if (t9 != t10) {
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_46f930;
        }
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_46f963;
        L_46f954: COVX(0x46f954);
        /* 46f954 push esi */
        const uint32_t t11 = esi;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 46f955 call 0x46f970 */
        CALL(nat_46f970, 0x46f970u, 0x46f95au, 0, 0);
        /* 46f95a add esp, 0x4 */
        const uint32_t t12 = (uint32_t)(esp + 0x4u);
        esp = t12;
        fl_z = t12 == 0; fl_s = ((int32_t)t12 < 0);
        goto L_46f95d;
        L_46f963: COVX(0x46f963);
        /* 46f963 pop edi */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        edi = t13;
        /* 46f964 pop esi */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        esi = t14;
        /* 46f965 pop ebx */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        ebx = t15;
        /* 46f966 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_46f920_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_46f920(s, g, SELF, 0); }
static void *nat_46f920(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x46F920U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_46f920(s, g, SELF, 1); else body_46f920_pc53(s, g, SELF);
    return memory;
}
static inline __attribute__((always_inline)) void body_46f970(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_46f970: COVX(0x46f970);
        /* 46f970 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 46f974 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 46f975 mov esi, dword ptr [eax + 0xc] */
        esi = rd32((gp(g, eax) + 0xc));
        /* 46f978 test esi, esi */
        const uint32_t t1 = (esi & esi);
        /* 46f97a je 0x46f9b5 */
        if (t1 == 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_46f9b5;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_46f97c;
        L_46f9b5: COVX(0x46f9b5);
        /* 46f9b5 pop esi */
        const uint32_t t2 = rd32(gp(g, esp));
        esp += 4;
        esi = t2;
        /* 46f9b6 ret  */
        esp += 4;
        goto out;
        L_46f97c: COVX(0x46f97c);
        /* 46f97c push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 46f97d push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 46f97e mov ebx, esi */
        ebx = esi;
        goto L_46f980;
        L_46f980: COVX(0x46f980);
        /* 46f980 mov eax, dword ptr [esi + 0x14] */
        eax = rd32((gp(g, esi) + 0x14));
        /* 46f983 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 46f985 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 46f98a test eax, eax */
        const uint32_t t5 = (eax & eax);
        /* 46f98c je 0x46f994 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46f994;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46f98e;
        L_46f994: COVX(0x46f994);
        /* 46f994 cmp dword ptr [esi + 0xc], 0x0 */
        const uint32_t t6 = rd32((gp(g, esi) + 0xc));
        const uint32_t t7 = 0x0u;
        /* 46f998 mov dword ptr [0x1a5a274], 0x0 */
        wr32(g + (uint32_t)(0x1a5a274u), 0x0u);
        /* 46f9a2 je 0x46f9ad */
        if (t6 == t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_46f9ad;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_46f9a4;
        L_46f98e: COVX(0x46f98e);
        /* 46f98e push esi */
        const uint32_t t8 = esi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 46f98f call eax */
        const uint32_t t9 = eax;
        CALLI(t9, 0x46f991u, 0, 0);
        /* 46f991 add esp, 0x4 */
        const uint32_t t10 = (uint32_t)(esp + 0x4u);
        esp = t10;
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_46f994;
        L_46f9ad: COVX(0x46f9ad);
        /* 46f9ad mov esi, edi */
        esi = edi;
        /* 46f9af cmp edi, ebx */
        const uint32_t t11 = edi;
        const uint32_t t12 = ebx;
        /* 46f9b1 jne 0x46f980 */
        if (t11 != t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46f980;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46f9b3;
        L_46f9a4: COVX(0x46f9a4);
        /* 46f9a4 push esi */
        const uint32_t t13 = esi;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 46f9a5 call 0x46f970 */
        CALL(nat_46f970, 0x46f970u, 0x46f9aau, 0, 0);
        /* 46f9aa add esp, 0x4 */
        const uint32_t t14 = (uint32_t)(esp + 0x4u);
        esp = t14;
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_46f9ad;
        L_46f9b3: COVX(0x46f9b3);
        /* 46f9b3 pop edi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        edi = t15;
        /* 46f9b4 pop ebx */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ebx = t16;
        goto L_46f9b5;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_46f970_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_46f970(s, g, SELF, 0); }
static void *nat_46f970(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x46F970U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_46f970(s, g, SELF, 1); else body_46f970_pc53(s, g, SELF);
    return memory;
}
static inline __attribute__((always_inline)) void body_46f9c0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_46f9c0: COVX(0x46f9c0);
        /* 46f9c0 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 46f9c4 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 46f9c5 mov esi, dword ptr [eax + 0xc] */
        esi = rd32((gp(g, eax) + 0xc));
        /* 46f9c8 test esi, esi */
        const uint32_t t1 = (esi & esi);
        /* 46f9ca je 0x46fa05 */
        if (t1 == 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_46fa05;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_46f9cc;
        L_46fa05: COVX(0x46fa05);
        /* 46fa05 pop esi */
        const uint32_t t2 = rd32(gp(g, esp));
        esp += 4;
        esi = t2;
        /* 46fa06 ret  */
        esp += 4;
        goto out;
        L_46f9cc: COVX(0x46f9cc);
        /* 46f9cc push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 46f9cd push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 46f9ce mov ebx, esi */
        ebx = esi;
        goto L_46f9d0;
        L_46f9d0: COVX(0x46f9d0);
        /* 46f9d0 mov eax, dword ptr [esi + 0x1c] */
        eax = rd32((gp(g, esi) + 0x1c));
        /* 46f9d3 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 46f9d5 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 46f9da test eax, eax */
        const uint32_t t5 = (eax & eax);
        /* 46f9dc je 0x46f9e4 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46f9e4;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46f9de;
        L_46f9e4: COVX(0x46f9e4);
        /* 46f9e4 cmp dword ptr [esi + 0xc], 0x0 */
        const uint32_t t6 = rd32((gp(g, esi) + 0xc));
        const uint32_t t7 = 0x0u;
        /* 46f9e8 mov dword ptr [0x1a5a274], 0x0 */
        wr32(g + (uint32_t)(0x1a5a274u), 0x0u);
        /* 46f9f2 je 0x46f9fd */
        if (t6 == t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_46f9fd;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_46f9f4;
        L_46f9de: COVX(0x46f9de);
        /* 46f9de push esi */
        const uint32_t t8 = esi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 46f9df call eax */
        const uint32_t t9 = eax;
        CALLI(t9, 0x46f9e1u, 0, 0);
        /* 46f9e1 add esp, 0x4 */
        const uint32_t t10 = (uint32_t)(esp + 0x4u);
        esp = t10;
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_46f9e4;
        L_46f9fd: COVX(0x46f9fd);
        /* 46f9fd mov esi, edi */
        esi = edi;
        /* 46f9ff cmp edi, ebx */
        const uint32_t t11 = edi;
        const uint32_t t12 = ebx;
        /* 46fa01 jne 0x46f9d0 */
        if (t11 != t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46f9d0;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46fa03;
        L_46f9f4: COVX(0x46f9f4);
        /* 46f9f4 push esi */
        const uint32_t t13 = esi;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 46f9f5 call 0x46f9c0 */
        CALL(nat_46f9c0, 0x46f9c0u, 0x46f9fau, 0, 0);
        /* 46f9fa add esp, 0x4 */
        const uint32_t t14 = (uint32_t)(esp + 0x4u);
        esp = t14;
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_46f9fd;
        L_46fa03: COVX(0x46fa03);
        /* 46fa03 pop edi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        edi = t15;
        /* 46fa04 pop ebx */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ebx = t16;
        goto L_46fa05;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_46f9c0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_46f9c0(s, g, SELF, 0); }
static void *nat_46f9c0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x46F9C0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_46f9c0(s, g, SELF, 1); else body_46f9c0_pc53(s, g, SELF);
    return memory;
}
static inline __attribute__((always_inline)) void body_46fa10(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_46fa10: COVX(0x46fa10);
        /* 46fa10 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 46fa14 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 46fa15 mov esi, dword ptr [eax + 0xc] */
        esi = rd32((gp(g, eax) + 0xc));
        /* 46fa18 test esi, esi */
        const uint32_t t1 = (esi & esi);
        /* 46fa1a je 0x46fa55 */
        if (t1 == 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_46fa55;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_46fa1c;
        L_46fa55: COVX(0x46fa55);
        /* 46fa55 pop esi */
        const uint32_t t2 = rd32(gp(g, esp));
        esp += 4;
        esi = t2;
        /* 46fa56 ret  */
        esp += 4;
        goto out;
        L_46fa1c: COVX(0x46fa1c);
        /* 46fa1c push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 46fa1d push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 46fa1e mov ebx, esi */
        ebx = esi;
        goto L_46fa20;
        L_46fa20: COVX(0x46fa20);
        /* 46fa20 mov eax, dword ptr [esi + 0x20] */
        eax = rd32((gp(g, esi) + 0x20));
        /* 46fa23 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 46fa25 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 46fa2a test eax, eax */
        const uint32_t t5 = (eax & eax);
        /* 46fa2c je 0x46fa34 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46fa34;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46fa2e;
        L_46fa34: COVX(0x46fa34);
        /* 46fa34 cmp dword ptr [esi + 0xc], 0x0 */
        const uint32_t t6 = rd32((gp(g, esi) + 0xc));
        const uint32_t t7 = 0x0u;
        /* 46fa38 mov dword ptr [0x1a5a274], 0x0 */
        wr32(g + (uint32_t)(0x1a5a274u), 0x0u);
        /* 46fa42 je 0x46fa4d */
        if (t6 == t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_46fa4d;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_46fa44;
        L_46fa2e: COVX(0x46fa2e);
        /* 46fa2e push esi */
        const uint32_t t8 = esi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 46fa2f call eax */
        const uint32_t t9 = eax;
        CALLI(t9, 0x46fa31u, 0, 0);
        /* 46fa31 add esp, 0x4 */
        const uint32_t t10 = (uint32_t)(esp + 0x4u);
        esp = t10;
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_46fa34;
        L_46fa4d: COVX(0x46fa4d);
        /* 46fa4d mov esi, edi */
        esi = edi;
        /* 46fa4f cmp edi, ebx */
        const uint32_t t11 = edi;
        const uint32_t t12 = ebx;
        /* 46fa51 jne 0x46fa20 */
        if (t11 != t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46fa20;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46fa53;
        L_46fa44: COVX(0x46fa44);
        /* 46fa44 push esi */
        const uint32_t t13 = esi;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 46fa45 call 0x46fa10 */
        CALL(nat_46fa10, 0x46fa10u, 0x46fa4au, 0, 0);
        /* 46fa4a add esp, 0x4 */
        const uint32_t t14 = (uint32_t)(esp + 0x4u);
        esp = t14;
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_46fa4d;
        L_46fa53: COVX(0x46fa53);
        /* 46fa53 pop edi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        edi = t15;
        /* 46fa54 pop ebx */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ebx = t16;
        goto L_46fa55;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_46fa10_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_46fa10(s, g, SELF, 0); }
static void *nat_46fa10(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x46FA10U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_46fa10(s, g, SELF, 1); else body_46fa10_pc53(s, g, SELF);
    return memory;
}
static inline __attribute__((always_inline)) void body_46fa60(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_46fa60: COVX(0x46fa60);
        /* 46fa60 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 46fa64 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 46fa65 mov esi, dword ptr [eax + 0xc] */
        esi = rd32((gp(g, eax) + 0xc));
        /* 46fa68 test esi, esi */
        const uint32_t t1 = (esi & esi);
        /* 46fa6a je 0x46faa5 */
        if (t1 == 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_46faa5;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_46fa6c;
        L_46faa5: COVX(0x46faa5);
        /* 46faa5 pop esi */
        const uint32_t t2 = rd32(gp(g, esp));
        esp += 4;
        esi = t2;
        /* 46faa6 ret  */
        esp += 4;
        goto out;
        L_46fa6c: COVX(0x46fa6c);
        /* 46fa6c push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 46fa6d push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 46fa6e mov ebx, esi */
        ebx = esi;
        goto L_46fa70;
        L_46fa70: COVX(0x46fa70);
        /* 46fa70 mov eax, dword ptr [esi + 0x24] */
        eax = rd32((gp(g, esi) + 0x24));
        /* 46fa73 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 46fa75 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 46fa7a test eax, eax */
        const uint32_t t5 = (eax & eax);
        /* 46fa7c je 0x46fa84 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46fa84;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46fa7e;
        L_46fa84: COVX(0x46fa84);
        /* 46fa84 cmp dword ptr [esi + 0xc], 0x0 */
        const uint32_t t6 = rd32((gp(g, esi) + 0xc));
        const uint32_t t7 = 0x0u;
        /* 46fa88 mov dword ptr [0x1a5a274], 0x0 */
        wr32(g + (uint32_t)(0x1a5a274u), 0x0u);
        /* 46fa92 je 0x46fa9d */
        if (t6 == t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_46fa9d;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_46fa94;
        L_46fa7e: COVX(0x46fa7e);
        /* 46fa7e push esi */
        const uint32_t t8 = esi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 46fa7f call eax */
        const uint32_t t9 = eax;
        CALLI(t9, 0x46fa81u, 0, 0);
        /* 46fa81 add esp, 0x4 */
        const uint32_t t10 = (uint32_t)(esp + 0x4u);
        esp = t10;
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_46fa84;
        L_46fa9d: COVX(0x46fa9d);
        /* 46fa9d mov esi, edi */
        esi = edi;
        /* 46fa9f cmp edi, ebx */
        const uint32_t t11 = edi;
        const uint32_t t12 = ebx;
        /* 46faa1 jne 0x46fa70 */
        if (t11 != t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46fa70;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46faa3;
        L_46fa94: COVX(0x46fa94);
        /* 46fa94 push esi */
        const uint32_t t13 = esi;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 46fa95 call 0x46fa60 */
        CALL(nat_46fa60, 0x46fa60u, 0x46fa9au, 0, 0);
        /* 46fa9a add esp, 0x4 */
        const uint32_t t14 = (uint32_t)(esp + 0x4u);
        esp = t14;
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_46fa9d;
        L_46faa3: COVX(0x46faa3);
        /* 46faa3 pop edi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        edi = t15;
        /* 46faa4 pop ebx */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ebx = t16;
        goto L_46faa5;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_46fa60_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_46fa60(s, g, SELF, 0); }
static void *nat_46fa60(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x46FA60U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_46fa60(s, g, SELF, 1); else body_46fa60_pc53(s, g, SELF);
    return memory;
}
static inline __attribute__((always_inline)) void body_46fab0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_46fab0: COVX(0x46fab0);
        /* 46fab0 mov eax, dword ptr [esp + 0x4] */
        eax = rd32((gp(g, esp) + 0x4));
        /* 46fab4 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 46fab5 mov esi, dword ptr [eax + 0xc] */
        esi = rd32((gp(g, eax) + 0xc));
        /* 46fab8 test esi, esi */
        const uint32_t t1 = (esi & esi);
        /* 46faba je 0x46faf5 */
        if (t1 == 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_46faf5;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_46fabc;
        L_46faf5: COVX(0x46faf5);
        /* 46faf5 pop esi */
        const uint32_t t2 = rd32(gp(g, esp));
        esp += 4;
        esi = t2;
        /* 46faf6 ret  */
        esp += 4;
        goto out;
        L_46fabc: COVX(0x46fabc);
        /* 46fabc push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 46fabd push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 46fabe mov ebx, esi */
        ebx = esi;
        goto L_46fac0;
        L_46fac0: COVX(0x46fac0);
        /* 46fac0 mov eax, dword ptr [esi + 0x28] */
        eax = rd32((gp(g, esi) + 0x28));
        /* 46fac3 mov edi, dword ptr [esi] */
        edi = rd32(gp(g, esi));
        /* 46fac5 mov dword ptr [0x1a5a274], eax */
        wr32(g + (uint32_t)(0x1a5a274u), eax);
        /* 46faca test eax, eax */
        const uint32_t t5 = (eax & eax);
        /* 46facc je 0x46fad4 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46fad4;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_46face;
        L_46fad4: COVX(0x46fad4);
        /* 46fad4 cmp dword ptr [esi + 0xc], 0x0 */
        const uint32_t t6 = rd32((gp(g, esi) + 0xc));
        const uint32_t t7 = 0x0u;
        /* 46fad8 mov dword ptr [0x1a5a274], 0x0 */
        wr32(g + (uint32_t)(0x1a5a274u), 0x0u);
        /* 46fae2 je 0x46faed */
        if (t6 == t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_46faed;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_46fae4;
        L_46face: COVX(0x46face);
        /* 46face push esi */
        const uint32_t t8 = esi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 46facf call eax */
        const uint32_t t9 = eax;
        CALLI(t9, 0x46fad1u, 0, 0);
        /* 46fad1 add esp, 0x4 */
        const uint32_t t10 = (uint32_t)(esp + 0x4u);
        esp = t10;
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_46fad4;
        L_46faed: COVX(0x46faed);
        /* 46faed mov esi, edi */
        esi = edi;
        /* 46faef cmp edi, ebx */
        const uint32_t t11 = edi;
        const uint32_t t12 = ebx;
        /* 46faf1 jne 0x46fac0 */
        if (t11 != t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46fac0;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_46faf3;
        L_46fae4: COVX(0x46fae4);
        /* 46fae4 push esi */
        const uint32_t t13 = esi;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 46fae5 call 0x46fab0 */
        CALL(nat_46fab0, 0x46fab0u, 0x46faeau, 0, 0);
        /* 46faea add esp, 0x4 */
        const uint32_t t14 = (uint32_t)(esp + 0x4u);
        esp = t14;
        fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
        goto L_46faed;
        L_46faf3: COVX(0x46faf3);
        /* 46faf3 pop edi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        edi = t15;
        /* 46faf4 pop ebx */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ebx = t16;
        goto L_46faf5;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_46fab0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_46fab0(s, g, SELF, 0); }
static void *nat_46fab0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x46FAB0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_46fab0(s, g, SELF, 1); else body_46fab0_pc53(s, g, SELF);
    return memory;
}
