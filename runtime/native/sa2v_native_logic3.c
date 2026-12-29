/* Native replacements, batch 3 (hot spots measured 2026-10-24 on the host with per-function rdtsc counters over
 * current-pass translated objects, City Escape boot_stage; PERFORMANCE.md "logic3"). Each function defines sub_X, so
 * the link uses it instead of the translated one. Proven bit-identical to the translated code at PC24 (CW 0x007F) and
 * PC53 (CW 0x027F) by tools/x87sem/difftest/logic3_native_diff.sh (registers, guest memory incl. the frame, a log of
 * every call with registers / stack / argument memory, label coverage, mutation checks).
 *
 * 0x485850 is written by hand (tools/x87sem/x86c/x86c.py's instruction-by-instruction translation was the reference):
 * every guest memory access the original makes is made, in an order that cannot be observed (a value is reused from
 * an earlier load only while no guest store or call has happened in between). The bodies after the "generated" marker
 * come from tools/x87sem/difftest/logic3_native_gen.sh (x86c, as in sa2v_native_logic2.c: every memory access is the
 * guest's, in the guest's order, at a 32-bit wrapped guest address).
 *
 * Not reproduced (dead after the return, as in the other natives): FOP/FIP, the tag word and the status flags. */
#if !defined(__arm__)
#include <stdio.h>
#include <stdlib.h>
#endif
#include <stdint.h>
#include "sa2v_wq.h"
#include <string.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#include "sa2v_neon_cmp.h"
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
#include "sa2v_native_sqrt.h"   /* _CIsqrt's direct path (the CALL macros take it for `call 0x8290a0`) */
#define R(x) (p24 ? r24(x) : (x))

#ifndef COVX
#define COVX(a)                 /* a coverage hook for the difftest (empty in the game) */
#endif
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (sw0 >> 11) & 7u; uint32_t swbase = sw0 & ~0x7D00u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase;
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
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)

/* register-indirect calls: the runtime's dispatcher (lifted function table / COM and import thunks) on the target the
 * register holds, as the translated code's `call reg` does (the return address is already pushed by CALL) */
void *__remill_function_call(void *, uint32_t, void *);
#define ICALL_REG(n, off) \
    static void *sub_feed00##n##0(void *st, uint32_t pc, void *m) { (void)pc; return __remill_function_call(st, rd32((const u8 *)st + (off)), m); }
ICALL_REG(0, N_EAX) ICALL_REG(1, N_ECX) ICALL_REG(2, N_EDX) ICALL_REG(3, N_EBX)
ICALL_REG(5, N_EBP) ICALL_REG(6, N_ESI) ICALL_REG(7, N_EDI)

/* guest address a (32-bit, wrapped) */
#define GA(a) (g + (uint32_t)(a))

/* a direct call of a translated function (or another native): registers to the state, the return address pushed,
 * then the registers back from the state (whatever the callee left there) */
#define CALL0(fn, va, ret) do { \
        wr32(GA(esp - 4u), (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4u); \
        fn(s, (va), g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
    } while (0)

/* direct callees (translated, or natives elsewhere: 0x47EA90 sa2v_native_logic2.c, 0x77FBD0 sa2v_native_math.c) */
gfn sub_47ea90, sub_485620, sub_774340, sub_77fbd0, sub_77fc30, sub_47cd60, sub_8290a0;

uint32_t sa2v_native_logic3_calls[8];   /* per-function call counters (debugging) */
#ifdef SA2V_L3_COUNT
uint64_t sa2v_l3_count[4];   /* host measurement builds only: outer iterations, inner iterations, 0x485620 calls */
#define L3C(i) (sa2v_l3_count[i]++)
#else
#define L3C(i)
#endif

/* the collision type mask table: [0x171CA7C + 4 * type] */
#define TYPEMASK(w) rd32(GA(0x0171CA7Cu + 4u * (w)))

/* guest 0x00485850: collision pair test of two tasks (cdecl: [E+4] task A, [E+8] task B; plain `ret`).
 * A record R = [[task + 34h] + 2Ch] has a word type at +0, a word count at +6 and an item array at +0Ch (30h bytes
 * per item, dword flags at +4). 0x47EA90 (eax = A, edx = B) first tests the bounding spheres; when it returns
 * nonzero every A item (outer loop, pointer in eax and [esp+0Ch], end in [esp+10h]) is paired with every B item
 * (inner loop, esi .. ebx; the B record in edi / [esp+14h]): the pair is skipped when
 * mask[typeA] & B.flags, mask[typeB] & A.flags, A.flags & 10h or B.flags & 10h is set, otherwise 0x485620 is called
 * (ecx = B item, eax = A item, edx = task B, edi = task A).
 * The inner loop's per-iteration loads that the guest repeats (the two type chains, the mask words, the A item's
 * flags) are made once per stretch of iterations without a guest store or call: the same values as the guest's
 * repeated loads. */
void *sub_485850(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x485850U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    uint32_t eax, ecx, edx, ebx = rd32(s + N_EBX), ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI);
    uint32_t esp = rd32(s + N_ESP);
    COVX(0x485850);
    esp -= 4; wr32(GA(esp), ebp);                       /* push ebp; mov ebp, esp; and esp, -8; sub esp, 0Ch */
    ebp = esp; esp = (esp & 0xFFFFFFF8u) - 0xCu;
    eax = rd32(GA(ebp + 8u));
    ecx = rd32(GA(eax + 0x34u));
    edx = rd32(GA(ebp + 0xCu));
    esp -= 4; wr32(GA(esp), ebx);
    esp -= 4; wr32(GA(esp), esi);
    esi = rd32(GA(ecx + 0x2Cu));
    ecx = rd32(GA(edx + 0x34u));
    esp -= 4; wr32(GA(esp), edi);
    edi = rd32(GA(ecx + 0x2Cu));
    wr32(GA(esp + 0x14u), edi);
    CALL0(sub_47ea90, 0x47EA90u, 0x485877u);
    if (eax != 0) {
        COVX(0x48587F);
        ecx = rd16z(GA(esi + 6u));
        eax = rd32(GA(esi + 0xCu));
        ecx = ecx * 0x30u + eax;
        wr32(GA(esp + 0x10u), ecx);
        wr32(GA(esp + 0xCu), eax);
        while (eax < ecx) {                             /* 0x4858A0: one A item */
            COVX(0x4858A0); L3C(0);
            ebx = rd16z(GA(edi + 6u));
            esi = rd32(GA(edi + 0xCu));
            ebx = ebx * 0x30u + esi;
            if (esi < ebx) {
                /* cached loads, valid until the next call: mA = mask[typeA]; B side (mB, A item flags) on first use */
                uint32_t mA = 0, mB = 0, fA = 0;
                int haveA = 0, haveB = 0;
                do {                                    /* 0x4858B3: one B item */
                    COVX(0x4858B3); L3C(1);
                    if (!haveA) {
                        mA = TYPEMASK(rd16z(GA(rd32(GA(rd32(GA(rd32(GA(ebp + 8u)) + 0x34u)) + 0x2Cu)))));
                        haveA = 1;
                    }
                    edx = rd32(GA(esi + 4u));
                    if ((mA & edx) == 0) {
                        COVX(0x4858CB);
                        if (!haveB) {
                            mB = TYPEMASK(rd16z(GA(rd32(GA(rd32(GA(rd32(GA(ebp + 0xCu)) + 0x34u)) + 0x2Cu)))));
                            fA = rd32(GA(eax + 4u));
                            haveB = 1;
                        }
                        if ((mB & fA) == 0 && (fA & 0x10u) == 0 && (edx & 0x10u) == 0) {
                            COVX(0x4858ED); L3C(2);
                            edx = rd32(GA(ebp + 0xCu));
                            edi = rd32(GA(ebp + 8u));
                            ecx = esi;
                            CALL0(sub_485620, 0x485620u, 0x4858FAu);
                            eax = rd32(GA(esp + 0xCu));
                            haveA = haveB = 0;
                        }
                    }
                    esi += 0x30u;
                } while (esi < ebx);
                COVX(0x485905);
                ecx = rd32(GA(esp + 0x10u));
                edi = rd32(GA(esp + 0x14u));
            }
            eax += 0x30u;                               /* 0x48590D */
            wr32(GA(esp + 0xCu), eax);
        }
    }
    COVX(0x485918);
    edi = rd32(GA(esp)); esi = rd32(GA(esp + 4u)); ebx = rd32(GA(esp + 8u));
    esp = ebp; ebp = rd32(GA(esp)); esp += 8u;          /* pop edi, esi, ebx; mov esp, ebp; pop ebp; ret */
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx);
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp);
    sa2v_native_logic3_calls[0]++;
    return memory;
}

/* ==== generated by tools/x87sem/difftest/logic3_native_gen.sh (do not edit below; regenerate) ==== */
#include "sa2v_r24x.h"   /* r24x: fast exact PC24 rounding of the bodies below (tools/r24x/patch.py) */
static inline __attribute__((always_inline)) void body_5e3d90(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_5e3d90: COVX(0x5e3d90);
        /* 5e3d90 sub esp, 0x2c */
        const uint32_t t0 = (uint32_t)(esp - 0x2cu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 5e3d93 cmp word ptr [eax], 0x0 */
        const uint32_t t2 = rd16z(gp(g, eax));
        const uint32_t t3 = 0x0u;
        /* 5e3d97 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 5e3d98 push ebp */
        const uint32_t t5 = ebp;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 5e3d99 push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 5e3d9a push edi */
        const uint32_t t7 = edi;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 5e3d9b mov dword ptr [esp + 0x14], 0x0 */
        wr32((gp(g, esp) + 0x14), 0x0u);
        /* 5e3da3 jne 0x5e406d */
        if ((uint16_t)t2 != (uint16_t)t3) {
        fl_z = (uint16_t)t2 == (uint16_t)t3; fl_s = ((int16_t)(uint16_t)(t2 - t3) < 0);
        goto L_5e406d;
        }
        fl_z = (uint16_t)t2 == (uint16_t)t3; fl_s = ((int16_t)(uint16_t)(t2 - t3) < 0);
        goto L_5e3da9;
        L_5e406d: COVX(0x5e406d);
        /* 5e406d pop edi */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        edi = t8;
        /* 5e406e pop esi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        esi = t9;
        /* 5e406f pop ebp */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        ebp = t10;
        /* 5e4070 xor eax, eax */
        eax = 0u;
        /* 5e4072 pop ebx */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        ebx = t11;
        /* 5e4073 add esp, 0x2c */
        const uint32_t t12 = (uint32_t)(esp + 0x2cu);
        esp = t12;
        /* 5e4076 ret  */
        esp += 4;
        goto out;
        L_5e3da9: COVX(0x5e3da9);
        /* 5e3da9 fld dword ptr [0x8af004] */
        const double t13 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5e3daf movsx ebp, word ptr [eax + 0x2] */
        ebp = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, eax) + 0x2));
        /* 5e3db3 fcomp dword ptr [esp + 0x48] */
        const unsigned t14 = cmpcc(t13, (double)ldf((gp(g, esp) + 0x48)));
        /* 5e3db7 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 5e3dba mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 5e3dbe fnstsw ax */
        ax_sw = swbase | t14 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e3dc0 test ah, 0x5 */
        /* 5e3dc3 jp 0x5e3f11 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_5e3f11;
        }
        goto L_5e3dc9;
        L_5e3f11: COVX(0x5e3f11);
        /* 5e3f11 mov edx, dword ptr [esp + 0x40] */
        edx = rd32((gp(g, esp) + 0x40));
        /* 5e3f15 mov edi, dword ptr [edx] */
        edi = rd32(gp(g, edx));
        /* 5e3f17 mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 5e3f1b fld dword ptr [eax] */
        const double t15 = (double)ldf(gp(g, eax));
        /* 5e3f1d lea ebx, [edi + 0x1] */
        ebx = (uint32_t)(edi + 0x1u);
        { const double n0_ = t15; x[0] = n0_; }
        goto L_5e3f20;
        L_5e3dc9: COVX(0x5e3dc9);
        /* 5e3dc9 mov ecx, dword ptr [esp + 0x40] */
        ecx = rd32((gp(g, esp) + 0x40));
        /* 5e3dcd mov edi, dword ptr [ecx] */
        edi = rd32(gp(g, ecx));
        /* 5e3dcf mov edx, dword ptr [esp + 0x44] */
        edx = rd32((gp(g, esp) + 0x44));
        /* 5e3dd3 fld dword ptr [edx] */
        const double t16 = (double)ldf(gp(g, edx));
        /* 5e3dd5 lea ebx, [edi + 0x1] */
        ebx = (uint32_t)(edi + 0x1u);
        { const double n0_ = t16; x[0] = n0_; }
        goto L_5e3dd8;
        L_5e3f20: COVX(0x5e3f20);
        /* 5e3f20 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 5e3f24 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 5e3f28 lea esi, [esp + 0x30] */
        esi = (uint32_t)(esp + 0x30u);
        /* 5e3f2c mov eax, edi */
        eax = edi;
        /* 5e3f2e mov ecx, ebp */
        ecx = ebp;
        /* 5e3f30 call 0x774340 */
        CALL(sub_774340, 0x774340u, 0x5e3f35u, 0, 0);
        /* 5e3f35 test eax, eax */
        const uint32_t t17 = (eax & eax);
        /* 5e3f37 je 0x5e3f41 */
        if (t17 == 0) {
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_5e3f41;
        }
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_5e3f39;
        L_5e3dd8: COVX(0x5e3dd8);
        /* 5e3dd8 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 5e3ddc fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 5e3de0 lea esi, [esp + 0x30] */
        esi = (uint32_t)(esp + 0x30u);
        /* 5e3de4 mov eax, edi */
        eax = edi;
        /* 5e3de6 mov ecx, ebp */
        ecx = ebp;
        /* 5e3de8 call 0x774340 */
        CALL(sub_774340, 0x774340u, 0x5e3dedu, 0, 0);
        /* 5e3ded test eax, eax */
        const uint32_t t18 = (eax & eax);
        /* 5e3def je 0x5e3df9 */
        if (t18 == 0) {
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_5e3df9;
        }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_5e3df1;
        L_5e3f41: COVX(0x5e3f41);
        /* 5e3f41 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 5e3f45 lea esi, [esp + 0x24] */
        esi = (uint32_t)(esp + 0x24u);
        /* 5e3f49 mov eax, ebx */
        eax = ebx;
        /* 5e3f4b mov ecx, ebp */
        ecx = ebp;
        /* 5e3f4d call 0x774340 */
        CALL(sub_774340, 0x774340u, 0x5e3f52u, 0, 0);
        /* 5e3f52 test eax, eax */
        const uint32_t t19 = (eax & eax);
        /* 5e3f54 je 0x5e3f5e */
        if (t19 == 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_5e3f5e;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_5e3f56;
        L_5e3f39: COVX(0x5e3f39);
        /* 5e3f39 mov dword ptr [esp + 0x14], 0x1 */
        wr32((gp(g, esp) + 0x14), 0x1u);
        goto L_5e3f41;
        L_5e3df9: COVX(0x5e3df9);
        /* 5e3df9 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 5e3dfd lea esi, [esp + 0x24] */
        esi = (uint32_t)(esp + 0x24u);
        /* 5e3e01 mov eax, ebx */
        eax = ebx;
        /* 5e3e03 mov ecx, ebp */
        ecx = ebp;
        /* 5e3e05 call 0x774340 */
        CALL(sub_774340, 0x774340u, 0x5e3e0au, 0, 0);
        /* 5e3e0a test eax, eax */
        const uint32_t t20 = (eax & eax);
        /* 5e3e0c je 0x5e3e16 */
        if (t20 == 0) {
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_5e3e16;
        }
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_5e3e0e;
        L_5e3df1: COVX(0x5e3df1);
        /* 5e3df1 mov dword ptr [esp + 0x14], 0x1 */
        wr32((gp(g, esp) + 0x14), 0x1u);
        goto L_5e3df9;
        L_5e3f5e: COVX(0x5e3f5e);
        /* 5e3f5e lea eax, [esp + 0x24] */
        eax = (uint32_t)(esp + 0x24u);
        /* 5e3f62 lea ecx, [esp + 0x30] */
        ecx = (uint32_t)(esp + 0x30u);
        /* 5e3f66 call 0x77fbd0 */
        CALL(sub_77fbd0, 0x77fbd0u, 0x5e3f6bu, 0, 1);
        /* 5e3f6b fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 5e3f6f fld dword ptr [esp + 0x20] */
        const double t21 = (double)ldf((gp(g, esp) + 0x20));
        /* 5e3f73 fld st(0) */
        /* 5e3f75 fmul dword ptr [esp + 0x1c] */
        const double t22 = R(t21 * (double)ldf((gp(g, esp) + 0x1c)));
        /* 5e3f79 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t22);
        /* 5e3f7d fld st(0) */
        /* 5e3f7f fld dword ptr [esp + 0x1c] */
        const double t23 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e3f83 fld st(0) */
        /* 5e3f85 fsubp st(2), st */
        const double t24 = R(t21 - t23);
        /* 5e3f87 fxch st(1) */
        /* 5e3f89 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t24);
        /* 5e3f8d fld dword ptr [esp + 0x20] */
        const double t25 = (double)ldf((gp(g, esp) + 0x20));
        /* 5e3f91 fld dword ptr [0x8af004] */
        const double t26 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5e3f97 fcom st(1) */
        const unsigned t27 = cmpcc(t26, t25);
        /* 5e3f99 fnstsw ax */
        ax_sw = swbase | t27 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e3f9b fstp st(1) */
        /* 5e3f9d test ah, 0x41 */
        /* 5e3fa0 jne 0x5e3fb2 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t26; const double n1_ = t23; const double n2_ = t21; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_5e3fb2;
        }
        { const double n0_ = t26; const double n1_ = t23; const double n2_ = t21; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_5e3fa2;
        L_5e3f56: COVX(0x5e3f56);
        /* 5e3f56 mov dword ptr [esp + 0x14], 0x1 */
        wr32((gp(g, esp) + 0x14), 0x1u);
        goto L_5e3f5e;
        L_5e3e16: COVX(0x5e3e16);
        /* 5e3e16 lea eax, [esp + 0x24] */
        eax = (uint32_t)(esp + 0x24u);
        /* 5e3e1a lea ecx, [esp + 0x30] */
        ecx = (uint32_t)(esp + 0x30u);
        /* 5e3e1e call 0x77fbd0 */
        CALL(sub_77fbd0, 0x77fbd0u, 0x5e3e23u, 0, 1);
        /* 5e3e23 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 5e3e27 fld dword ptr [esp + 0x20] */
        const double t28 = (double)ldf((gp(g, esp) + 0x20));
        /* 5e3e2b fld st(0) */
        /* 5e3e2d fld dword ptr [esp + 0x1c] */
        const double t29 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e3e31 fmul st, st(1) */
        const double t30 = R(t29 * t28);
        /* 5e3e33 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t30);
        /* 5e3e37 fsub dword ptr [esp + 0x20] */
        const double t31 = R(t28 - (double)ldf((gp(g, esp) + 0x20)));
        /* 5e3e3b fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t31);
        /* 5e3e3f fld dword ptr [0x8af004] */
        const double t32 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 5e3e45 fld dword ptr [esp + 0x1c] */
        const double t33 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e3e49 fcom st(1) */
        const unsigned t34 = cmpcc(t33, t32);
        /* 5e3e4b fnstsw ax */
        ax_sw = swbase | t34 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e3e4d test ah, 0x5 */
        /* 5e3e50 jp 0x5e3e5c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t33; const double n1_ = t32; const double n2_ = t28; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_5e3e5c;
        }
        { const double n0_ = t33; const double n1_ = t32; const double n2_ = t28; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_5e3e52;
        L_5e3e0e: COVX(0x5e3e0e);
        /* 5e3e0e mov dword ptr [esp + 0x14], 0x1 */
        wr32((gp(g, esp) + 0x14), 0x1u);
        goto L_5e3e16;
        L_5e3fb2: COVX(0x5e3fb2);
        /* 5e3fb2 fld dword ptr [esp + 0x48] */
        const double t35 = (double)ldf((gp(g, esp) + 0x48));
        /* 5e3fb6 fld st(0) */
        /* 5e3fb8 fchs  */
        const double t36 = -t35;
        /* 5e3fba fcomp st(3) */
        const unsigned t37 = cmpcc(t36, x[1]);
        /* 5e3fbc fnstsw ax */
        ax_sw = swbase | t37 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e3fbe test ah, 0x41 */
        /* 5e3fc1 jne 0x5e3fd6 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t35; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5e3fd6;
        }
        { const double n0_ = t35; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5e3fc3;
        L_5e3fa2: COVX(0x5e3fa2);
        /* 5e3fa2 fstp st(1) */
        /* 5e3fa4 fxch st(1) */
        /* 5e3fa6 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[2]);
        /* 5e3faa fld dword ptr [esp + 0x1c] */
        const double t38 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e3fae fxch st(1) */
        /* 5e3fb0 fxch st(2) */
        { const double n1_ = t38; x[1] = n1_; }
        goto L_5e3fb2;
        L_5e3e5c: COVX(0x5e3e5c);
        /* 5e3e5c fld dword ptr [esp + 0x48] */
        const double t39 = (double)ldf((gp(g, esp) + 0x48));
        /* 5e3e60 fcom st(1) */
        const unsigned t40 = cmpcc(t39, x[0]);
        /* 5e3e62 fnstsw ax */
        ax_sw = swbase | t40 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e3e64 test ah, 0x41 */
        /* 5e3e67 jne 0x5e3e7a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t39; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5e3e7a;
        }
        { const double n0_ = t39; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5e3e69;
        L_5e3e52: COVX(0x5e3e52);
        /* 5e3e52 fstp st(0) */
        /* 5e3e54 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[1]);
        /* 5e3e58 fld dword ptr [esp + 0x1c] */
        const double t41 = (double)ldf((gp(g, esp) + 0x1c));
        { const double n0_ = t41; x[0] = n0_; }
        goto L_5e3e5c;
        L_5e3fd6: COVX(0x5e3fd6);
        /* 5e3fd6 faddp st(2), st */
        const double t42 = R(x[2] + x[0]);
        /* 5e3fd8 fxch st(1) */
        /* 5e3fda fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t42);
        /* 5e3fde fld dword ptr [esp + 0x20] */
        const double t43 = (double)ldf((gp(g, esp) + 0x20));
        /* 5e3fe2 fdivrp st(2), st */
        const double t44 = R(t43 / x[3]);
        /* 5e3fe4 fxch st(1) */
        /* 5e3fe6 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t44);
        /* 5e3fea fld dword ptr [esp + 0x1c] */
        const double t45 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e3fee fld st(0) */
        /* 5e3ff0 fld1  */
        /* 5e3ff2 fsubrp st(1), st */
        const double t46 = R(1.0 - t45);
        /* 5e3ff4 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t46);
        /* 5e3ff8 fld dword ptr [esp + 0x18] */
        const double t47 = (double)ldf((gp(g, esp) + 0x18));
        /* 5e3ffc fcom st(2) */
        const unsigned t48 = cmpcc(t47, x[1]);
        /* 5e3ffe fnstsw ax */
        ax_sw = swbase | t48 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e4000 test ah, 0x5 */
        /* 5e4003 jp 0x5e4069 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t47; const double n1_ = t45; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_5e4069;
        }
        { const double n0_ = t47; const double n1_ = t45; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_5e4005;
        L_5e3fc3: COVX(0x5e3fc3);
        /* 5e3fc3 fstp st(3) */
        /* 5e3fc5 dec edi */
        const uint32_t t49 = (uint32_t)(edi - 1u);
        edi = t49;
        /* 5e3fc6 fstp st(0) */
        /* 5e3fc8 dec ebx */
        const uint32_t t50 = (uint32_t)(ebx - 1u);
        ebx = t50;
        /* 5e3fc9 faddp st(1), st */
        const double t51 = R(x[0] + x[2]);
        /* 5e3fcb fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t51);
        /* 5e3fcf fld1  */
        /* 5e3fd1 jmp 0x5e3f20 */
        { const double n0_ = 1.0; x[0] = n0_; }
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_5e3f20;
        L_5e3e7a: COVX(0x5e3e7a);
        /* 5e3e7a fsubp st(1), st */
        const double t52 = R(x[1] - x[0]);
        /* 5e3e7c fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t52);
        /* 5e3e80 fld dword ptr [esp + 0x20] */
        const double t53 = (double)ldf((gp(g, esp) + 0x20));
        /* 5e3e84 fdivrp st(2), st */
        const double t54 = R(t53 / x[3]);
        /* 5e3e86 fxch st(1) */
        /* 5e3e88 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t54);
        /* 5e3e8c fld dword ptr [esp + 0x1c] */
        const double t55 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e3e90 fld st(0) */
        /* 5e3e92 fld1  */
        /* 5e3e94 fsubrp st(1), st */
        const double t56 = R(1.0 - t55);
        /* 5e3e96 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t56);
        /* 5e3e9a fld dword ptr [esp + 0x18] */
        const double t57 = (double)ldf((gp(g, esp) + 0x18));
        /* 5e3e9e fcom st(2) */
        const unsigned t58 = cmpcc(t57, x[2]);
        /* 5e3ea0 fnstsw ax */
        ax_sw = swbase | t58 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5e3ea2 test ah, 0x5 */
        /* 5e3ea5 jp 0x5e3f0d */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t57; const double n1_ = t55; x[0] = n0_; x[1] = n1_; }
        goto L_5e3f0d;
        }
        { const double n0_ = t57; const double n1_ = t55; x[0] = n0_; x[1] = n1_; }
        goto L_5e3ea7;
        L_5e3e69: COVX(0x5e3e69);
        /* 5e3e69 fstp st(3) */
        /* 5e3e6b inc edi */
        const uint32_t t59 = (uint32_t)(edi + 1u);
        edi = t59;
        /* 5e3e6c fsubp st(2), st */
        const double t60 = R(x[0] - x[1]);
        /* 5e3e6e inc ebx */
        const uint32_t t61 = (uint32_t)(ebx + 1u);
        ebx = t61;
        /* 5e3e6f fxch st(1) */
        /* 5e3e71 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t60);
        /* 5e3e75 jmp 0x5e3dd8 */
        { const double n0_ = x[2]; x[0] = n0_; }
        fl_z = t61 == 0; fl_s = ((int32_t)t61 < 0);
        goto L_5e3dd8;
        L_5e4069: COVX(0x5e4069);
        /* 5e4069 fstp st(2) */
        /* 5e406b jmp 0x5e401d */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_5e401d;
        L_5e4005: COVX(0x5e4005);
        /* 5e4005 fstp st(1) */
        /* 5e4007 fstp st(0) */
        /* 5e4009 fld1  */
        /* 5e400b fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)1.0);
        /* 5e400f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[2]);
        /* 5e4013 fld dword ptr [esp + 0x1c] */
        const double t62 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e4017 fld dword ptr [esp + 0x18] */
        const double t63 = (double)ldf((gp(g, esp) + 0x18));
        /* 5e401b fxch st(1) */
        { const double n0_ = t62; const double n1_ = t63; x[0] = n0_; x[1] = n1_; }
        goto L_5e401d;
        L_5e3f0d: COVX(0x5e3f0d);
        /* 5e3f0d fstp st(2) */
        /* 5e3f0f jmp 0x5e3ebf */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_5e3ebf;
        L_5e3ea7: COVX(0x5e3ea7);
        /* 5e3ea7 fstp st(0) */
        /* 5e3ea9 fstp st(0) */
        /* 5e3eab fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[2]);
        /* 5e3eaf fld1  */
        /* 5e3eb1 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)1.0);
        /* 5e3eb5 fld dword ptr [esp + 0x1c] */
        const double t64 = (double)ldf((gp(g, esp) + 0x1c));
        /* 5e3eb9 fld dword ptr [esp + 0x18] */
        const double t65 = (double)ldf((gp(g, esp) + 0x18));
        /* 5e3ebd fxch st(1) */
        { const double n0_ = t64; const double n1_ = t65; x[0] = n0_; x[1] = n1_; }
        goto L_5e3ebf;
        L_5e401d: COVX(0x5e401d);
        /* 5e401d mov ecx, dword ptr [esp + 0x40] */
        ecx = rd32((gp(g, esp) + 0x40));
        /* 5e4021 mov edx, dword ptr [esp + 0x44] */
        edx = rd32((gp(g, esp) + 0x44));
        /* 5e4025 mov eax, dword ptr [esp + 0x4c] */
        eax = rd32((gp(g, esp) + 0x4c));
        /* 5e4029 mov dword ptr [ecx], edi */
        wr32(gp(g, ecx), edi);
        /* 5e402b fst dword ptr [edx] */
        stf(gp(g, edx), (float)x[0]);
        /* 5e402d fld st(0) */
        /* 5e402f fmul dword ptr [esp + 0x24] */
        const double t66 = R(x[0] * (double)ldf((gp(g, esp) + 0x24)));
        /* 5e4033 fld st(2) */
        /* 5e4035 fmul dword ptr [esp + 0x30] */
        const double t67 = R(x[1] * (double)ldf((gp(g, esp) + 0x30)));
        /* 5e4039 faddp st(1), st */
        const double t68 = R(t66 + t67);
        /* 5e403b fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t68);
        /* 5e403d fld st(0) */
        /* 5e403f fmul dword ptr [esp + 0x28] */
        const double t69 = R(x[0] * (double)ldf((gp(g, esp) + 0x28)));
        /* 5e4043 fld st(2) */
        /* 5e4045 fmul dword ptr [esp + 0x34] */
        const double t70 = R(x[1] * (double)ldf((gp(g, esp) + 0x34)));
        /* 5e4049 faddp st(1), st */
        const double t71 = R(t69 + t70);
        /* 5e404b fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t71);
        /* 5e404e fmul dword ptr [esp + 0x2c] */
        const double t72 = R(x[0] * (double)ldf((gp(g, esp) + 0x2c)));
        /* 5e4052 fld dword ptr [esp + 0x38] */
        const double t73 = (double)ldf((gp(g, esp) + 0x38));
        /* 5e4056 fmulp st(2), st */
        const double t74 = R(x[1] * t73);
        /* 5e4058 faddp st(1), st */
        const double t75 = R(t74 + t72);
        /* 5e405a fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t75);
        /* 5e405d mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 5e4061 pop edi */
        const uint32_t t76 = rd32(gp(g, esp));
        esp += 4;
        edi = t76;
        /* 5e4062 pop esi */
        const uint32_t t77 = rd32(gp(g, esp));
        esp += 4;
        esi = t77;
        /* 5e4063 pop ebp */
        const uint32_t t78 = rd32(gp(g, esp));
        esp += 4;
        ebp = t78;
        /* 5e4064 pop ebx */
        const uint32_t t79 = rd32(gp(g, esp));
        esp += 4;
        ebx = t79;
        /* 5e4065 add esp, 0x2c */
        const uint32_t t80 = (uint32_t)(esp + 0x2cu);
        esp = t80;
        /* 5e4068 ret  */
        esp += 4;
        goto out;
        L_5e3ebf: COVX(0x5e3ebf);
        /* 5e3ebf mov eax, dword ptr [esp + 0x40] */
        eax = rd32((gp(g, esp) + 0x40));
        /* 5e3ec3 fxch st(1) */
        /* 5e3ec5 mov ecx, dword ptr [esp + 0x44] */
        ecx = rd32((gp(g, esp) + 0x44));
        /* 5e3ec9 mov dword ptr [eax], edi */
        wr32(gp(g, eax), edi);
        /* 5e3ecb fst dword ptr [ecx] */
        stf(gp(g, ecx), (float)x[1]);
        /* 5e3ecd fld dword ptr [esp + 0x24] */
        const double t81 = (double)ldf((gp(g, esp) + 0x24));
        /* 5e3ed1 mov eax, dword ptr [esp + 0x4c] */
        eax = rd32((gp(g, esp) + 0x4c));
        /* 5e3ed5 fmul st, st(1) */
        const double t82 = R(t81 * x[1]);
        /* 5e3ed7 fld dword ptr [esp + 0x30] */
        const double t83 = (double)ldf((gp(g, esp) + 0x30));
        /* 5e3edb fmul st, st(3) */
        const double t84 = R(t83 * x[0]);
        /* 5e3edd faddp st(1), st */
        const double t85 = R(t82 + t84);
        /* 5e3edf fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t85);
        /* 5e3ee1 fld dword ptr [esp + 0x28] */
        const double t86 = (double)ldf((gp(g, esp) + 0x28));
        /* 5e3ee5 fmul st, st(1) */
        const double t87 = R(t86 * x[1]);
        /* 5e3ee7 fld dword ptr [esp + 0x34] */
        const double t88 = (double)ldf((gp(g, esp) + 0x34));
        /* 5e3eeb fmul st, st(3) */
        const double t89 = R(t88 * x[0]);
        /* 5e3eed faddp st(1), st */
        const double t90 = R(t87 + t89);
        /* 5e3eef fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t90);
        /* 5e3ef2 fmul dword ptr [esp + 0x2c] */
        const double t91 = R(x[1] * (double)ldf((gp(g, esp) + 0x2c)));
        /* 5e3ef6 fld dword ptr [esp + 0x38] */
        const double t92 = (double)ldf((gp(g, esp) + 0x38));
        /* 5e3efa fmulp st(2), st */
        const double t93 = R(x[0] * t92);
        /* 5e3efc faddp st(1), st */
        const double t94 = R(t93 + t91);
        /* 5e3efe fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t94);
        /* 5e3f01 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 5e3f05 pop edi */
        const uint32_t t95 = rd32(gp(g, esp));
        esp += 4;
        edi = t95;
        /* 5e3f06 pop esi */
        const uint32_t t96 = rd32(gp(g, esp));
        esp += 4;
        esi = t96;
        /* 5e3f07 pop ebp */
        const uint32_t t97 = rd32(gp(g, esp));
        esp += 4;
        ebp = t97;
        /* 5e3f08 pop ebx */
        const uint32_t t98 = rd32(gp(g, esp));
        esp += 4;
        ebx = t98;
        /* 5e3f09 add esp, 0x2c */
        const uint32_t t99 = (uint32_t)(esp + 0x2cu);
        esp = t99;
        /* 5e3f0c ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_5e3d90_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_5e3d90(s, g, SELF, 0); }
void *sub_5e3d90(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5E3D90U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_5e3d90(s, g, SELF, 1); else body_5e3d90_pc53(s, g, SELF);
    sa2v_native_logic3_calls[1]++;
    return memory;
}
#if !defined(__arm__)
unsigned long long nt_bc[6];   /* native-tick host census of 0x48BAF0's polygon walk: forward / backward tested, dx test passed fw / bw, hits fw / bw */
#define NT_BC(k) (nt_bc[k]++)
#else
#define NT_BC(k) ((void)0)
#endif
static inline __attribute__((always_inline)) int body_48baf0(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE
    R24X_ENTER(case 1: goto R24X_L_1; case 2: goto R24X_L_2;, r24x_xd, , 0)
        L_48baf0: COVX(0x48baf0);
        /* 48baf0 sub esp, 0x10 */
        const uint32_t t0 = (uint32_t)(esp - 0x10u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 48baf3 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; XW32(gp(g, esp), t2);
        /* 48baf4 push ebp */
        const uint32_t t3 = ebp;
        esp -= 4; XW32(gp(g, esp), t3);
        /* 48baf5 push esi */
        const uint32_t t4 = esi;
        esp -= 4; XW32(gp(g, esp), t4);
        /* 48baf6 mov esi, dword ptr [esp + 0x20] */
        esi = rd32((gp(g, esp) + 0x20));
        /* 48bafa push edi */
        const uint32_t t5 = edi;
        esp -= 4; XW32(gp(g, esp), t5);
        /* 48bafb xor ebp, ebp */
        ebp = 0u;
        /* 48bafd lea eax, [esi + 0x10] */
        eax = (uint32_t)(esi + 0x10u);
        /* 48bb00 xor edi, edi */
        edi = 0u;
        /* 48bb02 mov dword ptr [0x194715c], ebp */
        XW32(g + (uint32_t)(0x194715cu), ebp);
        /* 48bb08 mov ebx, 0x194f030 */
        ebx = 0x194f030u;
        /* 48bb0d call 0x77fc30 */
        R24X_CHK(0);
        CALL(sub_77fc30, 0x77fc30u, 0x48bb12u, 0, 1);
        R24X_L_1: R24X_SEG(1, r24x_xd, 0);
        /* 48bb12 fadd dword ptr [esi] */
        const double t6 = RX(x[0] + (double)ldf(gp(g, esi)));
        /* 48bb14 sub esp, 0x10 */
        const uint32_t t7 = (uint32_t)(esp - 0x10u);
        const uint32_t t8 = esp;
        esp = t7;
        /* 48bb17 lea eax, [esi + 0x4] */
        eax = (uint32_t)(esi + 0x4u);
        /* 48bb1a fstp dword ptr [esp + 0x24] */
        XSTF((gp(g, esp) + 0x24), (float)t6);
        /* 48bb1e fld dword ptr [esp + 0x24] */
        const double t9 = (double)ldf((gp(g, esp) + 0x24));
        /* 48bb22 fmul st(0), st */
        const double t10 = RX(t9 * t9);
        /* 48bb24 fstp dword ptr [esp + 0x28] */
        XSTF((gp(g, esp) + 0x28), (float)t10);
        /* 48bb28 fld dword ptr [esi] */
        const double t11 = (double)ldf(gp(g, esi));
        /* 48bb2a fstp dword ptr [esp + 0xc] */
        XSTF((gp(g, esp) + 0xc), (float)t11);
        /* 48bb2e fld dword ptr [esi + 0xc] */
        const double t12 = (double)ldf((gp(g, esi) + 0xc));
        /* 48bb31 fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t12);
        /* 48bb35 fld dword ptr [esi + 0x8] */
        const double t13 = (double)ldf((gp(g, esi) + 0x8));
        /* 48bb38 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t13);
        /* 48bb3c fld dword ptr [eax] */
        const double t14 = (double)ldf(gp(g, eax));
        /* 48bb3e fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t14);
        /* 48bb41 call 0x47cd60 */
        R24X_CHK(0);
        CALL(sub_47cd60, 0x47cd60u, 0x48bb46u, 0, 0);
        R24X_L_2: R24X_SEG(2, r24x_xd, 0);
        /* 48bb46 mov ecx, dword ptr [0x1a5a400] */
        ecx = rd32(g + (uint32_t)(0x1a5a400u));
        /* 48bb4c add esp, 0x10 */
        const uint32_t t15 = (uint32_t)(esp + 0x10u);
        esp = t15;
        /* 48bb4f cmp ecx, edi */
        const uint32_t t16 = ecx;
        const uint32_t t17 = edi;
        /* 48bb51 je 0x48bcce */
        if (t16 == t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_48bcce;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_48bb57;
        L_48bcce: COVX(0x48bcce);
        /* 48bcce mov eax, ebp */
        eax = ebp;
        /* 48bcd0 pop edi */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        edi = t18;
        /* 48bcd1 pop esi */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        esi = t19;
        /* 48bcd2 pop ebp */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        ebp = t20;
        /* 48bcd3 pop ebx */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        ebx = t21;
        /* 48bcd4 add esp, 0x10 */
        const uint32_t t22 = (uint32_t)(esp + 0x10u);
        esp = t22;
        /* 48bcd7 ret  */
        esp += 4;
        goto out;
        L_48bb57: COVX(0x48bb57);
        /* 48bb57 fld dword ptr [esp + 0x18] */
        const double t23 = (double)ldf((gp(g, esp) + 0x18));
        /* 48bb5b fld dword ptr [esp + 0x14] */
        const double t24 = (double)ldf((gp(g, esp) + 0x14));
        { const double n0_ = t24; const double n1_ = t23; x[0] = n0_; x[1] = n1_; }
        goto L_48bb5f;
        L_48bb5f: COVX(0x48bb5f);
        /* 48bb5f movsx eax, word ptr [0x1de9484] */
        eax = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x1de9484u));
        /* 48bb66 cmp eax, edi */
        const uint32_t t25 = eax;
        const uint32_t t26 = edi;
        /* 48bb68 mov dword ptr [ecx + 0x1c], edi */
        XW32((gp(g, ecx) + 0x1c), edi);
        /* 48bb6b mov dword ptr [ecx + 0x24], edi */
        XW32((gp(g, ecx) + 0x24), edi);
        /* 48bb6e jle 0x48bdca */
        if ((int32_t)t25 <= (int32_t)t26) {
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_48bdca;
        }
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_48bb74;
        L_48bdca: COVX(0x48bdca);
        /* 48bdca mov ecx, dword ptr [ecx] */
        ecx = rd32(gp(g, ecx));
        /* 48bdcc xor edi, edi */
        edi = 0u;
        /* 48bdce cmp ecx, edi */
        const uint32_t t27 = ecx;
        const uint32_t t28 = edi;
        /* 48bdd0 jne 0x48bb5f */
        if (t27 != t28) {
        fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
        R24X_LOOPCHK();
        goto L_48bb5f;
        }
        fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
        goto L_48bdd6;
        L_48bb74: COVX(0x48bb74);
        /* 48bb74 mov edx, dword ptr [0x1a5a2dc] */
        edx = rd32(g + (uint32_t)(0x1a5a2dcu));
        /* 48bb7a mov esi, dword ptr [ecx + 0x8] */
        esi = rd32((gp(g, ecx) + 0x8));
        /* 48bb7d add edx, 0x4 */
        const uint32_t t29 = (uint32_t)(edx + 0x4u);
        edx = t29;
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_48bb80;
        L_48bdd6: COVX(0x48bdd6);
        /* 48bdd6 pop edi */
        const uint32_t t30 = rd32(gp(g, esp));
        esp += 4;
        edi = t30;
        /* 48bdd7 fstp st(1) */
        /* 48bdd9 pop esi */
        const uint32_t t31 = rd32(gp(g, esp));
        esp += 4;
        esi = t31;
        /* 48bdda fstp st(0) */
        /* 48bddc mov eax, ebp */
        eax = ebp;
        /* 48bdde pop ebp */
        const uint32_t t32 = rd32(gp(g, esp));
        esp += 4;
        ebp = t32;
        /* 48bddf pop ebx */
        const uint32_t t33 = rd32(gp(g, esp));
        esp += 4;
        ebx = t33;
        /* 48bde0 add esp, 0x10 */
        const uint32_t t34 = (uint32_t)(esp + 0x10u);
        esp = t34;
        /* 48bde3 ret  */
        esp += 4;
        goto out;
        L_48bb80: COVX(0x48bb80);
        /* 48bb80 cmp dword ptr [edx], esi */
        const uint32_t t35 = rd32(gp(g, edx));
        const uint32_t t36 = esi;
        /* 48bb82 je 0x48bb91 */
        if (t35 == t36) {
        fl_z = (uint32_t)t35 == (uint32_t)t36; fl_s = ((int32_t)(uint32_t)(t35 - t36) < 0);
        goto L_48bb91;
        }
        fl_z = (uint32_t)t35 == (uint32_t)t36; fl_s = ((int32_t)(uint32_t)(t35 - t36) < 0);
        goto L_48bb84;
        L_48bb91: COVX(0x48bb91);
        /* 48bb91 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 48bb95 fld dword ptr [eax + 0xc] */
        const double t37 = (double)ldf((gp(g, eax) + 0xc));
        /* 48bb98 mov edx, dword ptr [ecx + 0x10] */
        edx = rd32((gp(g, ecx) + 0x10));
        /* 48bb9b fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t37);
        /* 48bb9f mov edi, dword ptr [ecx + 0x14] */
        edi = rd32((gp(g, ecx) + 0x14));
        /* 48bba2 fld dword ptr [esp + 0x18] */
        const double t38 = (double)ldf((gp(g, esp) + 0x18));
        /* 48bba6 fld st(0) */
        /* 48bba8 fsub dword ptr [ecx + 0x28] */
        const double t39 = RX(t38 - (double)ldf((gp(g, ecx) + 0x28)));
        /* 48bbab fsub st, st(2) */
        const double t40 = RX(t39 - x[0]);
        /* 48bbad fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t40);
        /* 48bbb1 fadd dword ptr [ecx + 0x28] */
        const double t41 = RX(t38 + (double)ldf((gp(g, ecx) + 0x28)));
        /* 48bbb4 fadd st, st(1) */
        const double t42 = RX(t41 + x[0]);
        /* 48bbb6 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t42);
        /* 48bbba fld dword ptr [edx + 0x10] */
        const double t43 = (double)ldf((gp(g, edx) + 0x10));
        /* 48bbbd fld dword ptr [esp + 0x18] */
        const double t44 = (double)ldf((gp(g, esp) + 0x18));
        /* 48bbc1 fcom st(1) */
        const unsigned t45 = cmpcc(t44, t43);
        /* 48bbc3 fnstsw ax */
        ax_sw = swbase | t45 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bbc5 fstp st(1) */
        /* 48bbc7 fld dword ptr [esp + 0x14] */
        const double t46 = (double)ldf((gp(g, esp) + 0x14));
        /* 48bbcb test ah, 0x41 */
        /* 48bbce jne 0x48bc02 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t46; const double n1_ = t44; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48bc02;
        }
        { const double n0_ = t46; const double n1_ = t44; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48bbd0;
        L_48bb84: COVX(0x48bb84);
        /* 48bb84 dec eax */
        const uint32_t t47 = (uint32_t)(eax - 1u);
        eax = t47;
        /* 48bb85 add edx, 0xc */
        const uint32_t t48 = (uint32_t)(edx + 0xcu);
        edx = t48;
        /* 48bb88 cmp eax, edi */
        const uint32_t t49 = eax;
        const uint32_t t50 = edi;
        /* 48bb8a jg 0x48bb80 */
        if ((int32_t)t49 > (int32_t)t50) {
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        R24X_LOOPCHK();
        goto L_48bb80;
        }
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        goto L_48bb8c;
        L_48bc02: COVX(0x48bc02);
        /* 48bc02 fld dword ptr [edx + 0x10] */
        const double t51 = (double)ldf((gp(g, edx) + 0x10));
        /* 48bc05 fcomp st(2) */
        const unsigned t52 = cmpcc(t51, x[1]);
        /* 48bc07 fnstsw ax */
        ax_sw = swbase | t52 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bc09 test ah, 0x41 */
        /* 48bc0c jne 0x48bcf1 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_48bcf1;
        }
        goto L_48bc12;
        L_48bbd0: COVX(0x48bbd0);
        /* 48bbd0 fld dword ptr [edi + 0x10] */
        const double t53 = (double)ldf((gp(g, edi) + 0x10));
        /* 48bbd3 fcomp st(1) */
        const unsigned t54 = cmpcc(t53, x[0]);
        /* 48bbd5 fnstsw ax */
        ax_sw = swbase | t54 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bbd7 test ah, 0x41 */
        /* 48bbda jne 0x48bc02 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        R24X_LOOPCHK();
        goto L_48bc02;
        }
        goto L_48bbdc;
        L_48bb8c: COVX(0x48bb8c);
        /* 48bb8c jmp 0x48bdca */
        R24X_LOOPCHK();
        goto L_48bdca;
        L_48bcf1: COVX(0x48bcf1);
        /* 48bcf1 fstp st(0) */
        /* 48bcf3 fld dword ptr [edi + 0x10] */
        const double t55 = (double)ldf((gp(g, edi) + 0x10));
        /* 48bcf6 fcomp st(1) */
        const unsigned t56 = cmpcc(t55, x[1]);
        /* 48bcf8 fnstsw ax */
        ax_sw = swbase | t56 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bcfa test ah, 0x41 */
        /* 48bcfd jne 0x48bdc8 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48bdc8;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48bd03;
        L_48bc12: COVX(0x48bc12);
        /* 48bc12 fstp st(1) */
        { const double n1_ = x[2]; const double n2_ = x[3]; x[1] = n1_; x[2] = n2_; }
        goto L_48bc14;
        L_48bbdc: COVX(0x48bbdc);
        /* 48bbdc fld st(1) */
        /* 48bbde fld dword ptr [edx + 0x10] */
        const double t57 = (double)ldf((gp(g, edx) + 0x10));
        /* 48bbe1 fcomp st(1) */
        const unsigned t58 = cmpcc(t57, x[1]);
        /* 48bbe3 fnstsw ax */
        ax_sw = swbase | t58 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bbe5 test ah, 0x41 */
        /* 48bbe8 jp 0x48bc00 */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48bc00;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48bbea;
        L_48bdc8: COVX(0x48bdc8);
        /* 48bdc8 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_48bdca;
        L_48bd03: COVX(0x48bd03);
        NT_BC(1);   /* native-tick host census */
        /* 48bd03 fld dword ptr [edi + 0x14] */
        const double t59 = (double)ldf((gp(g, edi) + 0x14));
        /* 48bd06 mov esi, dword ptr [esp + 0x24] */
        esi = rd32((gp(g, esp) + 0x24));
        /* 48bd0a fadd st, st(3) */
        const double t60 = RX(t59 + x[2]);
        /* 48bd0c lea edx, [edi + 0x8] */
        edx = (uint32_t)(edi + 0x8u);
        /* 48bd0f add esi, 0x4 */
        const uint32_t t61 = (uint32_t)(esi + 0x4u);
        esi = t61;
        /* 48bd12 add esi, 0x4 */
        const uint32_t t62 = (uint32_t)(esi + 0x4u);
        esi = t62;
        /* 48bd15 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t60);
        /* 48bd19 add edx, 0x4 */
        const uint32_t t63 = (uint32_t)(edx + 0x4u);
        edx = t63;
        /* 48bd1c fld dword ptr [edx - 0x4] */
        const double t64 = (double)ldf((gp(g, edx) - 0x4));
        /* 48bd1f fsub dword ptr [esi - 0x4] */
        const double t65 = RX(t64 - (double)ldf((gp(g, esi) - 0x4)));
        /* 48bd22 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t65);
        /* 48bd26 fld dword ptr [esp + 0x1c] */
        const double t66 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48bd2a fmul st(0), st */
        const double t67 = RX(t66 * t66);
        /* 48bd2c fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t67);
        /* 48bd30 fld dword ptr [esp + 0x14] */
        const double t68 = (double)ldf((gp(g, esp) + 0x14));
        /* 48bd34 fld dword ptr [esp + 0x18] */
        const double t69 = (double)ldf((gp(g, esp) + 0x18));
        /* 48bd38 fcom st(1) */
        const unsigned t70 = cmpcc(t69, t68);
        /* 48bd3a fnstsw ax */
        ax_sw = swbase | t70 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bd3c test ah, 0x5 */
        /* 48bd3f jnp 0x48bdad */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t69; const double n1_ = t68; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48bdad;
        }
        { const double n0_ = t69; const double n1_ = t68; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48bd41;
        L_48bc14: COVX(0x48bc14);
        /* 48bc14 fld dword ptr [edx + 0x10] */
        const double t71 = (double)ldf((gp(g, edx) + 0x10));
        /* 48bc17 fcomp st(1) */
        const unsigned t72 = cmpcc(t71, x[0]);
        /* 48bc19 fnstsw ax */
        ax_sw = swbase | t72 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bc1b test ah, 0x5 */
        /* 48bc1e jp 0x48bdc8 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        R24X_LOOPCHK();
        goto L_48bdc8;
        }
        goto L_48bc24;
        L_48bc00: COVX(0x48bc00);
        /* 48bc00 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_48bc02;
        L_48bbea: COVX(0x48bbea);
        /* 48bbea mov edx, dword ptr [edx] */
        edx = rd32(gp(g, edx));
        /* 48bbec test edx, edx */
        const uint32_t t73 = (edx & edx);
        /* 48bbee je 0x48bcef */
        if (t73 == 0) {
        fl_z = t73 == 0; fl_s = ((int32_t)t73 < 0);
        goto L_48bcef;
        }
        fl_z = t73 == 0; fl_s = ((int32_t)t73 < 0);
        goto L_48bbf4;
        L_48bdad: COVX(0x48bdad);
        /* 48bdad fstp st(0) */
        /* 48bdaf jmp 0x48bdb3 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48bdb3;
        L_48bd41: COVX(0x48bd41);
        NT_BC(3);   /* native-tick host census */
        /* 48bd41 fld dword ptr [edx] */
        const double t74 = (double)ldf(gp(g, edx));
        /* 48bd43 fsub dword ptr [esi] */
        const double t75 = RX(t74 - (double)ldf(gp(g, esi)));
        /* 48bd45 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t75);
        /* 48bd49 fld dword ptr [esp + 0x1c] */
        const double t76 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48bd4d fmul st(0), st */
        const double t77 = RX(t76 * t76);
        /* 48bd4f faddp st(2), st */
        const double t78 = RX(x[1] + t77);
        /* 48bd51 fxch st(1) */
        /* 48bd53 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t78);
        /* 48bd57 fld dword ptr [esp + 0x14] */
        const double t79 = (double)ldf((gp(g, esp) + 0x14));
        /* 48bd5b fcom st(1) */
        const unsigned t80 = cmpcc(t79, x[0]);
        /* 48bd5d fnstsw ax */
        ax_sw = swbase | t80 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bd5f test ah, 0x41 */
        /* 48bd62 je 0x48bdb1 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t79; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_48bdb1;
        }
        { const double n0_ = t79; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_48bd64;
        L_48bc24: COVX(0x48bc24);
        NT_BC(0);   /* native-tick host census */
        /* 48bc24 fld dword ptr [edx + 0x14] */
        const double t81 = (double)ldf((gp(g, edx) + 0x14));
        /* 48bc27 mov edi, dword ptr [esp + 0x24] */
        edi = rd32((gp(g, esp) + 0x24));
        /* 48bc2b fadd st, st(3) */
        const double t82 = RX(t81 + x[2]);
        /* 48bc2d lea esi, [edx + 0x8] */
        esi = (uint32_t)(edx + 0x8u);
        /* 48bc30 add edi, 0x4 */
        const uint32_t t83 = (uint32_t)(edi + 0x4u);
        edi = t83;
        /* 48bc33 add edi, 0x4 */
        const uint32_t t84 = (uint32_t)(edi + 0x4u);
        edi = t84;
        /* 48bc36 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t82);
        /* 48bc3a add esi, 0x4 */
        const uint32_t t85 = (uint32_t)(esi + 0x4u);
        esi = t85;
        /* 48bc3d fld dword ptr [esi - 0x4] */
        const double t86 = (double)ldf((gp(g, esi) - 0x4));
        /* 48bc40 fsub dword ptr [edi - 0x4] */
        const double t87 = RX(t86 - (double)ldf((gp(g, edi) - 0x4)));
        /* 48bc43 fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t87);
        /* 48bc47 fld dword ptr [esp + 0x18] */
        const double t88 = (double)ldf((gp(g, esp) + 0x18));
        /* 48bc4b fmul st(0), st */
        const double t89 = RX(t88 * t88);
        /* 48bc4d fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t89);
        /* 48bc51 fld dword ptr [esp + 0x14] */
        const double t90 = (double)ldf((gp(g, esp) + 0x14));
        /* 48bc55 fld dword ptr [esp + 0x1c] */
        const double t91 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48bc59 fcom st(1) */
        const unsigned t92 = cmpcc(t91, t90);
        /* 48bc5b fnstsw ax */
        ax_sw = swbase | t92 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bc5d test ah, 0x5 */
        /* 48bc60 jnp 0x48bcd8 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t91; const double n1_ = t90; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48bcd8;
        }
        { const double n0_ = t91; const double n1_ = t90; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48bc62;
        L_48bcef: COVX(0x48bcef);
        /* 48bcef fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_48bcf1;
        L_48bbf4: COVX(0x48bbf4);
        /* 48bbf4 fld dword ptr [edx + 0x10] */
        const double t93 = (double)ldf((gp(g, edx) + 0x10));
        /* 48bbf7 fcomp st(1) */
        const unsigned t94 = cmpcc(t93, x[0]);
        /* 48bbf9 fnstsw ax */
        ax_sw = swbase | t94 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bbfb test ah, 0x41 */
        /* 48bbfe jnp 0x48bbea */
        if (par8(((ax_sw >> 8) & 0x41u))) {
        R24X_LOOPCHK();
        goto L_48bbea;
        }
        R24X_LOOPCHK();
        goto L_48bc00;
        L_48bdb3: COVX(0x48bdb3);
        /* 48bdb3 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48bdb5;
        L_48bdb1: COVX(0x48bdb1);
        /* 48bdb1 fstp st(1) */
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_48bdb3;
        L_48bd64: COVX(0x48bd64);
        /* 48bd64 fld dword ptr [edx + 0x4] */
        const double t95 = (double)ldf((gp(g, edx) + 0x4));
        /* 48bd67 fsub dword ptr [esi + 0x4] */
        const double t96 = RX(t95 - (double)ldf((gp(g, esi) + 0x4)));
        /* 48bd6a fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t96);
        /* 48bd6e fld dword ptr [esp + 0x1c] */
        const double t97 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48bd72 fmul st(0), st */
        const double t98 = RX(t97 * t97);
        /* 48bd74 faddp st(1), st */
        const double t99 = RX(x[0] + t98);
        /* 48bd76 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t99);
        /* 48bd7a fld dword ptr [esp + 0x1c] */
        const double t100 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48bd7e fcompp  */
        const unsigned t101 = cmpcc(t100, x[1]);
        /* 48bd80 fnstsw ax */
        ax_sw = swbase | t101 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bd82 test ah, 0x41 */
        /* 48bd85 je 0x48bdb5 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48bdb5;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48bd87;
        L_48bcd8: COVX(0x48bcd8);
        /* 48bcd8 fstp st(0) */
        /* 48bcda jmp 0x48bcde */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48bcde;
        L_48bc62: COVX(0x48bc62);
        NT_BC(2);   /* native-tick host census */
        /* 48bc62 fld dword ptr [esi] */
        const double t102 = (double)ldf(gp(g, esi));
        /* 48bc64 fsub dword ptr [edi] */
        const double t103 = RX(t102 - (double)ldf(gp(g, edi)));
        /* 48bc66 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t103);
        /* 48bc6a fld dword ptr [esp + 0x1c] */
        const double t104 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48bc6e fmul st(0), st */
        const double t105 = RX(t104 * t104);
        /* 48bc70 faddp st(2), st */
        const double t106 = RX(x[1] + t105);
        /* 48bc72 fxch st(1) */
        /* 48bc74 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t106);
        /* 48bc78 fld dword ptr [esp + 0x14] */
        const double t107 = (double)ldf((gp(g, esp) + 0x14));
        /* 48bc7c fcom st(1) */
        const unsigned t108 = cmpcc(t107, x[0]);
        /* 48bc7e fnstsw ax */
        ax_sw = swbase | t108 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bc80 test ah, 0x41 */
        /* 48bc83 je 0x48bcdc */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t107; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_48bcdc;
        }
        { const double n0_ = t107; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_48bc85;
        L_48bdb5: COVX(0x48bdb5);
        /* 48bdb5 mov edi, dword ptr [edi + 0x4] */
        edi = rd32((gp(g, edi) + 0x4));
        /* 48bdb8 fld dword ptr [edi + 0x10] */
        const double t109 = (double)ldf((gp(g, edi) + 0x10));
        /* 48bdbb fcomp st(1) */
        const unsigned t110 = cmpcc(t109, x[0]);
        /* 48bdbd fnstsw ax */
        ax_sw = swbase | t110 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bdbf test ah, 0x41 */
        /* 48bdc2 je 0x48bd03 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        R24X_LOOPCHK();
        goto L_48bd03;
        }
        R24X_LOOPCHK();
        goto L_48bdc8;
        L_48bd87: COVX(0x48bd87);
        NT_BC(5);   /* native-tick host census */
        /* 48bd87 cmp dword ptr [ecx + 0x1c], 0x0 */
        const uint32_t t111 = rd32((gp(g, ecx) + 0x1c));
        const uint32_t t112 = 0x0u;
        /* 48bd8b jne 0x48bd90 */
        if (t111 != t112) {
        fl_z = (uint32_t)t111 == (uint32_t)t112; fl_s = ((int32_t)(uint32_t)(t111 - t112) < 0);
        goto L_48bd90;
        }
        fl_z = (uint32_t)t111 == (uint32_t)t112; fl_s = ((int32_t)(uint32_t)(t111 - t112) < 0);
        goto L_48bd8d;
        L_48bcde: COVX(0x48bcde);
        /* 48bcde fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48bce0;
        L_48bcdc: COVX(0x48bcdc);
        /* 48bcdc fstp st(1) */
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        R24X_LOOPCHK();
        goto L_48bcde;
        L_48bc85: COVX(0x48bc85);
        /* 48bc85 fld dword ptr [esi + 0x4] */
        const double t113 = (double)ldf((gp(g, esi) + 0x4));
        /* 48bc88 fsub dword ptr [edi + 0x4] */
        const double t114 = RX(t113 - (double)ldf((gp(g, edi) + 0x4)));
        /* 48bc8b fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t114);
        /* 48bc8f fld dword ptr [esp + 0x1c] */
        const double t115 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48bc93 fmul st(0), st */
        const double t116 = RX(t115 * t115);
        /* 48bc95 faddp st(1), st */
        const double t117 = RX(x[0] + t116);
        /* 48bc97 fstp dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)t117);
        /* 48bc9b fld dword ptr [esp + 0x1c] */
        const double t118 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48bc9f fcompp  */
        const unsigned t119 = cmpcc(t118, x[1]);
        /* 48bca1 fnstsw ax */
        ax_sw = swbase | t119 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48bca3 test ah, 0x41 */
        /* 48bca6 je 0x48bce0 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48bce0;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48bca8;
        L_48bd90: COVX(0x48bd90);
        /* 48bd90 inc dword ptr [ecx + 0x24] */
        const uint32_t t120 = (uint32_t)(rd32((gp(g, ecx) + 0x24)) + 1u);
        XW32((gp(g, ecx) + 0x24), t120);
        /* 48bd93 inc ebp */
        const uint32_t t121 = (uint32_t)(ebp + 1u);
        ebp = t121;
        /* 48bd94 mov dword ptr [ebx], edi */
        XW32(gp(g, ebx), edi);
        /* 48bd96 add ebx, 0x4 */
        const uint32_t t122 = (uint32_t)(ebx + 0x4u);
        ebx = t122;
        /* 48bd99 mov dword ptr [0x194715c], ebp */
        XW32(g + (uint32_t)(0x194715cu), ebp);
        /* 48bd9f cmp ebp, 0xc0 */
        const uint32_t t123 = ebp;
        const uint32_t t124 = 0xc0u;
        /* 48bda5 je 0x48bcc8 */
        if (t123 == t124) {
        fl_z = (uint32_t)t123 == (uint32_t)t124; fl_s = ((int32_t)(uint32_t)(t123 - t124) < 0);
        goto L_48bcc8;
        }
        fl_z = (uint32_t)t123 == (uint32_t)t124; fl_s = ((int32_t)(uint32_t)(t123 - t124) < 0);
        goto L_48bdab;
        L_48bd8d: COVX(0x48bd8d);
        /* 48bd8d mov dword ptr [ecx + 0x1c], ebx */
        XW32((gp(g, ecx) + 0x1c), ebx);
        R24X_LOOPCHK();
        goto L_48bd90;
        L_48bce0: COVX(0x48bce0);
        /* 48bce0 mov edx, dword ptr [edx] */
        edx = rd32(gp(g, edx));
        /* 48bce2 test edx, edx */
        const uint32_t t125 = (edx & edx);
        /* 48bce4 jne 0x48bc14 */
        if (t125 != 0) {
        fl_z = t125 == 0; fl_s = ((int32_t)t125 < 0);
        R24X_LOOPCHK();
        goto L_48bc14;
        }
        fl_z = t125 == 0; fl_s = ((int32_t)t125 < 0);
        goto L_48bcea;
        L_48bca8: COVX(0x48bca8);
        NT_BC(4);   /* native-tick host census */
        /* 48bca8 cmp dword ptr [ecx + 0x1c], 0x0 */
        const uint32_t t126 = rd32((gp(g, ecx) + 0x1c));
        const uint32_t t127 = 0x0u;
        /* 48bcac jne 0x48bcb1 */
        if (t126 != t127) {
        fl_z = (uint32_t)t126 == (uint32_t)t127; fl_s = ((int32_t)(uint32_t)(t126 - t127) < 0);
        goto L_48bcb1;
        }
        fl_z = (uint32_t)t126 == (uint32_t)t127; fl_s = ((int32_t)(uint32_t)(t126 - t127) < 0);
        goto L_48bcae;
        L_48bcc8: COVX(0x48bcc8);
        /* 48bcc8 fstp st(0) */
        /* 48bcca fstp st(1) */
        /* 48bccc fstp st(0) */
        R24X_LOOPCHK();
        goto L_48bcce;
        L_48bdab: COVX(0x48bdab);
        /* 48bdab jmp 0x48bdb5 */
        R24X_LOOPCHK();
        goto L_48bdb5;
        L_48bcea: COVX(0x48bcea);
        /* 48bcea jmp 0x48bdc8 */
        R24X_LOOPCHK();
        goto L_48bdc8;
        L_48bcb1: COVX(0x48bcb1);
        /* 48bcb1 inc dword ptr [ecx + 0x24] */
        const uint32_t t128 = (uint32_t)(rd32((gp(g, ecx) + 0x24)) + 1u);
        XW32((gp(g, ecx) + 0x24), t128);
        /* 48bcb4 inc ebp */
        const uint32_t t129 = (uint32_t)(ebp + 1u);
        ebp = t129;
        /* 48bcb5 mov dword ptr [ebx], edx */
        XW32(gp(g, ebx), edx);
        /* 48bcb7 add ebx, 0x4 */
        const uint32_t t130 = (uint32_t)(ebx + 0x4u);
        ebx = t130;
        /* 48bcba mov dword ptr [0x194715c], ebp */
        XW32(g + (uint32_t)(0x194715cu), ebp);
        /* 48bcc0 cmp ebp, 0xc0 */
        const uint32_t t131 = ebp;
        const uint32_t t132 = 0xc0u;
        /* 48bcc6 jne 0x48bce0 */
        if (t131 != t132) {
        fl_z = (uint32_t)t131 == (uint32_t)t132; fl_s = ((int32_t)(uint32_t)(t131 - t132) < 0);
        R24X_LOOPCHK();
        goto L_48bce0;
        }
        fl_z = (uint32_t)t131 == (uint32_t)t132; fl_s = ((int32_t)(uint32_t)(t131 - t132) < 0);
        R24X_LOOPCHK();
        goto L_48bcc8;
        L_48bcae: COVX(0x48bcae);
        /* 48bcae mov dword ptr [ecx + 0x1c], ebx */
        XW32((gp(g, ecx) + 0x1c), ebx);
        R24X_LOOPCHK();
        goto L_48bcb1;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
/* Wave 8: Pure-C / VFP 0x48BAF0 (GatherLandPolys) with O(1) hit-ID hash set + direct 0x47CD60 call */
extern void sa2v_cd60_direct(u8 *g, float qx, float qy, float qz, float qr) __attribute__((weak));
extern int  sa2v_obj_nat __attribute__((weak));

typedef struct { uint32_t key, gen; } baf0_hte_t;
static baf0_hte_t baf0_ht[2048];
static uint32_t   baf0_ht_gen;

/* Wave 17: flat Z-sorted SoA cache for 0x48BAF0 polygon chains in the 0x194F330 pool.
 * Eliminates doubly-linked pointer chasing + linear z_lo walk; kept 100% coherent with sa2v_sc_gen
 * AND sa2v_baf0_on_pool_write() (called from sa2v_sensorc.c before any gen rollback). */
extern volatile uint32_t sa2v_sc_gen __attribute__((weak));
extern int sa2v_sc_depth __attribute__((weak));
#define BAF0_POOL_BASE  0x0194F330u
#define BAF0_POOL_BYTES (8192u * 64u)
#define BAF0_C_SLOTS    512u
#define BAF0_C_MASK     (BAF0_C_SLOTS - 1u)
#define BAF0_ARENA_MAX  32768u
typedef struct {
    uint32_t head, tail, gen, off, n;
    float min_x, max_x, min_y, max_y, max_r2;
    uint32_t bm[4];
} baf0_chain_t;
static baf0_chain_t baf0_ch[BAF0_C_SLOTS];
static uint32_t baf0_arena_gen, baf0_arena_used;
static float    baf0_cx[BAF0_ARENA_MAX + 4u] __attribute__((aligned(16)));
static float    baf0_cy[BAF0_ARENA_MAX + 4u] __attribute__((aligned(16)));
static float    baf0_cz[BAF0_ARENA_MAX + 4u] __attribute__((aligned(16)));
static float    baf0_r2[BAF0_ARENA_MAX + 4u] __attribute__((aligned(16)));
static uint32_t baf0_ad[BAF0_ARENA_MAX + 4u] __attribute__((aligned(16)));

void sa2v_baf0_on_pool_write(const uint32_t wbm[4], int trk) {
    if (!trk) {
        for (unsigned i = 0; i < BAF0_C_SLOTS; i++) baf0_ch[i].gen = 0u;
        baf0_arena_used = 0u;
        return;
    }
    if ((wbm[0] | wbm[1] | wbm[2] | wbm[3]) == 0u) return;
    for (unsigned i = 0; i < BAF0_C_SLOTS; i++) {
        if (!baf0_ch[i].gen) continue;
        if ((baf0_ch[i].bm[0] & wbm[0]) | (baf0_ch[i].bm[1] & wbm[1]) |
            (baf0_ch[i].bm[2] & wbm[2]) | (baf0_ch[i].bm[3] & wbm[3])) {
            baf0_ch[i].gen = 0u;
        }
    }
}

static __attribute__((noinline, cold)) const baf0_chain_t *baf0_chain_build(const u8 *g, uint32_t head, uint32_t tail, uint32_t gen, unsigned sl0) {
    unsigned dst = sl0;
    for (unsigned k = 0u; k < 4u; k++) {
        const unsigned idx = (sl0 + k) & BAF0_C_MASK;
        if (baf0_ch[idx].gen != gen) { dst = idx; break; }
    }
    baf0_chain_t *c = &baf0_ch[dst];
    const uint32_t base = (baf0_arena_used + 3u) & ~3u;
    if (base + 8u >= BAF0_ARENA_MAX) return NULL;
    uint32_t bm[4] = { 0u, 0u, 0u, 0u };
    uint32_t n = 0u, p = head, last_p = 0u, is_mono = 1u;
    float prev_z = -3.4e38f;
    float mnx = 3.4e38f, mxx = -3.4e38f, mny = 3.4e38f, mxy = -3.4e38f, mr2 = 0.0f;
    while (p != 0u) {
        if (p < BAF0_POOL_BASE || p >= BAF0_POOL_BASE + BAF0_POOL_BYTES || ((p - BAF0_POOL_BASE) & 63u)) {
            c->head = head; c->tail = tail; c->gen = gen; c->off = 0u; c->n = 0u;
            c->bm[0] = bm[0]; c->bm[1] = bm[1]; c->bm[2] = bm[2]; c->bm[3] = bm[3];
            return NULL;
        }
        if (base + n >= BAF0_ARENA_MAX) return NULL;
        const float cz = ldf(g + p + 0x10u);
        if (cz != cz) {
            c->head = head; c->tail = tail; c->gen = gen; c->off = 0u; c->n = 0u;
            c->bm[0] = bm[0]; c->bm[1] = bm[1]; c->bm[2] = bm[2]; c->bm[3] = bm[3];
            return NULL;
        }
        if (cz < prev_z) is_mono = 0u;
        prev_z = cz;
        const uint32_t ri = (p - BAF0_POOL_BASE) >> 6;
        bm[ri >> 11] |= 1u << ((ri >> 6) & 31u);
        const float vx = ldf(g + p + 0x08u), vy = ldf(g + p + 0x0Cu), vr2 = ldf(g + p + 0x14u);
        if (vx < mnx) mnx = vx; if (vx > mxx) mxx = vx;
        if (vy < mny) mny = vy; if (vy > mxy) mxy = vy;
        if (vr2 > mr2) mr2 = vr2;
        if (vx != vx || vy != vy || vr2 != vr2) mr2 = 3.4e38f;
        baf0_cx[base + n] = vx;
        baf0_cy[base + n] = vy;
        baf0_cz[base + n] = cz;
        baf0_r2[base + n] = vr2;
        baf0_ad[base + n] = p;
        last_p = p;
        n++;
        p = rd32(g + p);
    }
    if (n == 0u || last_p != tail) {
        c->head = head; c->tail = tail; c->gen = gen; c->off = 0u; c->n = 0u;
        c->bm[0] = bm[0]; c->bm[1] = bm[1]; c->bm[2] = bm[2]; c->bm[3] = bm[3];
        return NULL;
    }
    baf0_arena_used = base + n;
    /* Encode sorted flag in bit 31 of c->off (arena < 32768) */
    c->head = head; c->tail = tail; c->gen = gen; c->off = base | (is_mono ? 0x80000000u : 0u); c->n = n;
    c->min_x = mnx; c->max_x = mxx; c->min_y = mny; c->max_y = mxy; c->max_r2 = mr2;
    c->bm[0] = bm[0]; c->bm[1] = bm[1]; c->bm[2] = bm[2]; c->bm[3] = bm[3];
    return c;
}

static inline __attribute__((always_inline)) const baf0_chain_t *baf0_chain_get(const u8 *g, uint32_t head, uint32_t tail) {
    if (!&sa2v_sc_gen || (&sa2v_sc_depth && sa2v_sc_depth > 0)) return NULL;
    if (head < BAF0_POOL_BASE || head >= BAF0_POOL_BASE + BAF0_POOL_BYTES) return NULL;
    const uint32_t gen = sa2v_sc_gen;
    if (__builtin_expect(baf0_arena_gen != gen, 0)) {
        for (unsigned i = 0; i < BAF0_C_SLOTS; i++) baf0_ch[i].gen = 0u;
        baf0_arena_used = 0u;
        baf0_arena_gen = gen;
    }
    const unsigned sl0 = ((head >> 6) * 2654435761u) >> 23;
    for (unsigned k = 0u; k < 4u; k++) {
        const baf0_chain_t *c = &baf0_ch[(sl0 + k) & BAF0_C_MASK];
        if (c->gen == gen && c->head == head && c->tail == tail) return c->n ? c : NULL;
    }
    return baf0_chain_build(g, head, tail, gen, sl0);
}

static inline __attribute__((always_inline)) int baf0_poly_hit(
        const u8 *g, uint32_t p, float px, float py, float pz, float sr2) {
    const float thr = ldf(g + p + 0x14u) + sr2;
    const float dx  = ldf(g + p + 0x08u) - px;
    float d2 = dx * dx;
    if (thr < d2) return 0;
    const float dy  = ldf(g + p + 0x0Cu) - py;
    d2 = d2 + dy * dy;
    if (d2 > thr) return 0;
    const float dz  = ldf(g + p + 0x10u) - pz;
    d2 = d2 + dz * dz;
    if (d2 > thr) return 0;
    return 1;
}

/* Wave 28: baf0 -> ce40 O(1) nonzero-object snapshot (eliminates ~80% of camera 0x48CE40 calls & list walks) */
typedef struct {
    uint32_t head, sc_gen, n_obj;
    uint32_t id[64];
    uint32_t obj[64];
} sa2v_baf0_snap_t;
sa2v_baf0_snap_t sa2v_baf0_snap;

static inline void baf0_snap_add(uint32_t id, uint32_t obj) {
    const uint32_t n = sa2v_baf0_snap.n_obj;
    if (n < 64u) { sa2v_baf0_snap.id[n] = id; sa2v_baf0_snap.obj[n] = obj; sa2v_baf0_snap.n_obj = n + 1u; }
    else sa2v_baf0_snap.head = 0u;
}

static __attribute__((noinline, hot)) void baf0_direct(u8 *s, u8 *g) {
    const uint32_t esp0  = rd32(s + N_ESP);
    const uint32_t probe = rd32(g + esp0 + 4u);
    wr32(g + 0x194715Cu, 0u);
    const float vx = ldf(g + probe + 0x10u), vy = ldf(g + probe + 0x14u), vz = ldf(g + probe + 0x18u);
    const float vs2  = (vy * vy + vx * vx) + vz * vz;
    const float vlen = (vs2 > 0.0f) ? __builtin_sqrtf(vs2) : 0.0f;
    const float r   = ldf(g + probe + 0x00u);
    const float px  = ldf(g + probe + 0x04u);
    const float py  = ldf(g + probe + 0x08u);
    const float pz  = ldf(g + probe + 0x0Cu);
    const float sr  = vlen + r;
    const float sr2 = sr * sr;
    if (&sa2v_cd60_direct && (!&sa2v_obj_nat || ((sa2v_obj_nat & 4) && !(sa2v_obj_nat & 8)))) {
        sa2v_cd60_direct(g, px, py, pz, r);
    } else {
        const uint32_t esp_call = esp0 - 0x30u;
        stf(g + esp_call + 0x00u, px); stf(g + esp_call + 0x04u, py);
        stf(g + esp_call + 0x08u, pz); stf(g + esp_call + 0x0Cu, r);
        wr32(g + esp_call - 4u, 0x48BB46u);
        wr32(s + N_ESP, esp_call - 4u);
        sub_47cd60(s, 0x47CD60u, g);
        MARK(0x48BAF0U);
    }
    uint32_t obj = rd32(g + 0x1A5A400u);
    sa2v_baf0_snap.head = obj;
    sa2v_baf0_snap.sc_gen = (&sa2v_sc_gen != NULL) ? sa2v_sc_gen : 0u;
    sa2v_baf0_snap.n_obj = 0u;
    if (!obj) {
        wr32(s + N_EAX, 0u);
        wr32(s + N_ESP, esp0 + 4u);
        return;
    }
    const int32_t  hit_cnt  = (int32_t)(int16_t)rd16z(g + 0x1DE9484u);
    const uint32_t hit_list = rd32(g + 0x1A5A2DCu);
    uint32_t small_ids[8];
    uint32_t ht_mask = 0u, cur_gen = 0u;
    int lookup_mode = 0;
    if (hit_cnt > 0) {
        if (hit_cnt <= 8) {
            lookup_mode = 1;
            for (int32_t k = 0; k < hit_cnt; k++)
                small_ids[k] = rd32(g + hit_list + 4u + 12u * (uint32_t)k);
        } else if (hit_cnt <= 1024) {
            lookup_mode = 2;
            ht_mask = (hit_cnt <= 32) ? 63u : (hit_cnt <= 128) ? 255u : (hit_cnt <= 512) ? 1023u : 2047u;
            cur_gen = ++baf0_ht_gen;
            if (__builtin_expect(cur_gen == 0u, 0)) {
                memset(baf0_ht, 0, sizeof(baf0_ht));
                cur_gen = baf0_ht_gen = 1u;
            }
            uint32_t p = hit_list + 4u;
            for (int32_t k = 0; k < hit_cnt; k++, p += 12u) {
                const uint32_t id = rd32(g + p);
                uint32_t h = ((id * 0x9E3779B1u) >> 16) & ht_mask;
                while (baf0_ht[h].gen == cur_gen && baf0_ht[h].key != id)
                    h = (h + 1u) & ht_mask;
                baf0_ht[h].key = id;
                baf0_ht[h].gen = cur_gen;
            }
        } else {
            lookup_mode = 3;
        }
    }
    uint32_t poly_count = 0u;
    uint32_t out_ptr    = 0x194F030u;
    for (; obj != 0u; obj = rd32(g + obj)) {
        const uint32_t next_obj = rd32(g + obj);
        if (next_obj) __builtin_prefetch(g + next_obj, 0, 0);
        wr32(g + obj + 0x1Cu, 0u);
        wr32(g + obj + 0x24u, 0u);
        if (lookup_mode == 0) continue;
        const uint32_t id = rd32(g + obj + 0x08u);
        int found = 0;
        if (lookup_mode == 2) {
            uint32_t h = ((id * 0x9E3779B1u) >> 16) & ht_mask;
            while (baf0_ht[h].gen == cur_gen) {
                if (baf0_ht[h].key == id) { found = 1; break; }
                h = (h + 1u) & ht_mask;
            }
        } else if (lookup_mode == 1) {
            for (int32_t k = 0; k < hit_cnt; k++)
                if (small_ids[k] == id) { found = 1; break; }
        } else {
            uint32_t p = hit_list + 4u;
            for (int32_t k = 0; k < hit_cnt; k++, p += 12u)
                if (rd32(g + p) == id) { found = 1; break; }
        }
        if (!found) continue;
        uint32_t edx = rd32(g + obj + 0x10u);
        uint32_t edi = rd32(g + obj + 0x14u);
        const float z_pad = ldf(g + obj + 0x28u);
        const float z_lo  = (pz - z_pad) - sr;
        const float z_hi  = (pz + z_pad) + sr;
        uint32_t obj_cnt = 0u;
        const baf0_chain_t *ch = (edx && edi) ? baf0_chain_get(g, edx, edi) : NULL;
        if (__builtin_expect(ch != NULL, 1)) {
            const int is_mono = (ch->off & 0x80000000u) != 0u;
            const uint32_t off = ch->off & 0x7FFFFFFFu, nn = ch->n;
            const float *cx = baf0_cx + off, *cy = baf0_cy + off, *cz = baf0_cz + off, *r2 = baf0_r2 + off;
            const uint32_t *ad = baf0_ad + off;
            if (is_mono && (z_hi <= cz[0] || z_lo >= cz[nn - 1u])) continue;
            /* Wave 34A: exact chain X/Y AABB reject (zero sqrtf) */
            {
                const float max_thr = ch->max_r2 + sr2;
                if (px < ch->min_x) { const float d = ch->min_x - px; if (d * d > max_thr) continue; }
                else if (px > ch->max_x) { const float d = px - ch->max_x; if (d * d > max_thr) continue; }
                if (py < ch->min_y) { const float d = ch->min_y - py; if (d * d > max_thr) continue; }
                else if (py > ch->max_y) { const float d = py - ch->max_y; if (d * d > max_thr) continue; }
            }
            uint32_t idx = 0u;
            int do_back = 0;
            if (z_lo > cz[0] && cz[nn - 1u] > z_hi) {
                if (is_mono) {
                    uint32_t lo = 0u, hi = nn;
                    while (lo < hi) {
                        const uint32_t mid = (lo + hi) >> 1;
                        if (cz[mid] <= z_lo) lo = mid + 1u; else hi = mid;
                    }
                    if (lo >= nn) do_back = 1; else idx = lo;
                } else {
                    while (idx < nn && cz[idx] <= z_lo) idx++;
                    if (idx >= nn) do_back = 1;
                }
            }
            if (!do_back && cz[idx] > z_lo) {
                /* Forward scan while cz[idx] < z_hi (2-stage 4-wide NEON fast reject, exact scalar confirm) */
                uint32_t end = idx;
                if (is_mono) {
                    uint32_t lo = idx, hi = nn;
                    while (lo < hi) {
                        const uint32_t mid = (lo + hi) >> 1;
                        if (cz[mid] < z_hi) lo = mid + 1u; else hi = mid;
                    }
                    end = lo;
                } else {
                    while (end < nn && cz[end] < z_hi) end++;
                }
                uint32_t i = idx;
#if defined(__ARM_NEON)
                const float32x4_t vpx = vdupq_n_f32(px), vpy = vdupq_n_f32(py), vpz = vdupq_n_f32(pz), vsr2 = vdupq_n_f32(sr2);
                for (; i + 4u <= end; i += 4u) {
                    const float32x4_t vthr = vaddq_f32(vld1q_f32(r2 + i), vsr2);
                    const float32x4_t dx = vsubq_f32(vld1q_f32(cx + i), vpx);
                    const float32x4_t dx2 = vmulq_f32(dx, dx);
                    const uint32x4_t mx = sa2v_vcgt_f32(dx2, vthr);
                    const uint32x2_t mx2 = vand_u32(vget_low_u32(mx), vget_high_u32(mx));
                    if (__builtin_expect((vget_lane_u32(mx2, 0) & vget_lane_u32(mx2, 1)) == 0xFFFFFFFFu, 1)) continue;
                    const float32x4_t dy = vsubq_f32(vld1q_f32(cy + i), vpy);
                    const float32x4_t dz = vsubq_f32(vld1q_f32(cz + i), vpz);
                    const float32x4_t d2 = vmlaq_f32(vmlaq_f32(dx2, dy, dy), dz, dz);
                    const uint32x4_t miss = sa2v_vcgt_f32(d2, vthr);
                    const uint32x2_t m2 = vand_u32(vget_low_u32(miss), vget_high_u32(miss));
                    if ((vget_lane_u32(m2, 0) & vget_lane_u32(m2, 1)) == 0xFFFFFFFFu) continue;
                    for (uint32_t lane = 0; lane < 4u; lane++) {
                        const uint32_t k = i + lane;
                        const float thr = r2[k] + sr2;
                        const float ddx = cx[k] - px; float dd2 = ddx * ddx; if (thr < dd2) continue;
                        const float ddy = cy[k] - py; dd2 += ddy * ddy; if (dd2 > thr) continue;
                        const float ddz = cz[k] - pz; dd2 += ddz * ddz; if (dd2 > thr) continue;
                        if (obj_cnt == 0u) wr32(g + obj + 0x1Cu, out_ptr);
                        obj_cnt++; wr32(g + out_ptr, ad[k]); out_ptr += 4u; poly_count++;
                        if (poly_count == 0xC0u) { wr32(g + obj + 0x24u, obj_cnt); baf0_snap_add(id, obj); goto done; }
                    }
                }
#endif
                for (; i < end; i++) {
                    const float thr = r2[i] + sr2;
                    const float ddx = cx[i] - px; float dd2 = ddx * ddx; if (thr < dd2) continue;
                    const float ddy = cy[i] - py; dd2 += ddy * ddy; if (dd2 > thr) continue;
                    const float ddz = cz[i] - pz; dd2 += ddz * ddz; if (dd2 > thr) continue;
                    if (obj_cnt == 0u) wr32(g + obj + 0x1Cu, out_ptr);
                    obj_cnt++; wr32(g + out_ptr, ad[i]); out_ptr += 4u; poly_count++;
                    if (poly_count == 0xC0u) { wr32(g + obj + 0x24u, obj_cnt); baf0_snap_add(id, obj); goto done; }
                }
            } else {
                /* Wave 34A: 4-wide NEON backward scan (preserves exact reverse output order 3,2,1,0) */
                uint32_t lo_b = 0u;
                if (is_mono) {
                    uint32_t lo = 0u, hi = nn;
                    while (lo < hi) {
                        const uint32_t mid = (lo + hi) >> 1;
                        if (cz[mid] <= z_lo) lo = mid + 1u; else hi = mid;
                    }
                    lo_b = lo;
                } else {
                    int32_t j = (int32_t)nn - 1;
                    while (j >= 0 && cz[j] > z_lo) j--;
                    lo_b = (uint32_t)(j + 1);
                }
                int32_t j = (int32_t)nn;
#if defined(__ARM_NEON)
                const float32x4_t vpx = vdupq_n_f32(px), vpy = vdupq_n_f32(py), vpz = vdupq_n_f32(pz), vsr2 = vdupq_n_f32(sr2);
                while (j >= (int32_t)lo_b + 4) {
                    j -= 4;
                    const float32x4_t vthr = vaddq_f32(vld1q_f32(r2 + j), vsr2);
                    const float32x4_t dx = vsubq_f32(vld1q_f32(cx + j), vpx);
                    const float32x4_t dx2 = vmulq_f32(dx, dx);
                    const uint32x4_t mx = sa2v_vcgt_f32(dx2, vthr);
                    const uint32x2_t mx2 = vand_u32(vget_low_u32(mx), vget_high_u32(mx));
                    if (__builtin_expect((vget_lane_u32(mx2, 0) & vget_lane_u32(mx2, 1)) == 0xFFFFFFFFu, 1)) continue;
                    const float32x4_t dy = vsubq_f32(vld1q_f32(cy + j), vpy);
                    const float32x4_t dz = vsubq_f32(vld1q_f32(cz + j), vpz);
                    const float32x4_t d2 = vmlaq_f32(vmlaq_f32(dx2, dy, dy), dz, dz);
                    const uint32x4_t miss = sa2v_vcgt_f32(d2, vthr);
                    const uint32x2_t m2 = vand_u32(vget_low_u32(miss), vget_high_u32(miss));
                    if ((vget_lane_u32(m2, 0) & vget_lane_u32(m2, 1)) == 0xFFFFFFFFu) continue;
                    for (int32_t lane = 3; lane >= 0; lane--) {
                        const uint32_t k = (uint32_t)(j + lane);
                        const float thr = r2[k] + sr2;
                        const float ddx = cx[k] - px; float dd2 = ddx * ddx; if (thr < dd2) continue;
                        const float ddy = cy[k] - py; dd2 += ddy * ddy; if (dd2 > thr) continue;
                        const float ddz = cz[k] - pz; dd2 += ddz * ddz; if (dd2 > thr) continue;
                        if (obj_cnt == 0u) wr32(g + obj + 0x1Cu, out_ptr);
                        obj_cnt++; wr32(g + out_ptr, ad[k]); out_ptr += 4u; poly_count++;
                        if (poly_count == 0xC0u) { wr32(g + obj + 0x24u, obj_cnt); baf0_snap_add(id, obj); goto done; }
                    }
                }
#endif
                for (j = j - 1; j >= (int32_t)lo_b; j--) {
                    const float thr = r2[j] + sr2;
                    const float ddx = cx[j] - px; float dd2 = ddx * ddx; if (thr < dd2) continue;
                    const float ddy = cy[j] - py; dd2 += ddy * ddy; if (dd2 > thr) continue;
                    const float ddz = cz[j] - pz; dd2 += ddz * ddz; if (dd2 > thr) continue;
                    if (obj_cnt == 0u) wr32(g + obj + 0x1Cu, out_ptr);
                    obj_cnt++; wr32(g + out_ptr, ad[j]); out_ptr += 4u; poly_count++;
                    if (poly_count == 0xC0u) { wr32(g + obj + 0x24u, obj_cnt); baf0_snap_add(id, obj); goto done; }
                }
            }
            if (obj_cnt) { wr32(g + obj + 0x24u, obj_cnt); baf0_snap_add(id, obj); }
            continue;
        }
        if (z_lo > ldf(g + edx + 0x10u) && ldf(g + edi + 0x10u) > z_hi) {
            while (ldf(g + edx + 0x10u) <= z_lo) {
                edx = rd32(g + edx);
                if (edx == 0u) goto do_backward;
            }
        }
        if (ldf(g + edx + 0x10u) > z_lo) {
            while (edx != 0u && ldf(g + edx + 0x10u) < z_hi) {
                const uint32_t nx = rd32(g + edx);
                if (nx) __builtin_prefetch(g + nx, 0, 0);
                if (baf0_poly_hit(g, edx, px, py, pz, sr2)) {
                    if (obj_cnt == 0u) wr32(g + obj + 0x1Cu, out_ptr);
                    obj_cnt++;
                    wr32(g + out_ptr, edx);
                    out_ptr += 4u;
                    poly_count++;
                    if (poly_count == 0xC0u) {
                        wr32(g + obj + 0x24u, obj_cnt);
                        baf0_snap_add(id, obj);
                        goto done;
                    }
                }
                edx = nx;
            }
        } else {
        do_backward:
            while (ldf(g + edi + 0x10u) > z_lo) {
                const uint32_t pv = rd32(g + edi + 0x04u);
                if (__builtin_expect(pv != 0u, 1)) __builtin_prefetch(g + pv, 0, 0);
                if (baf0_poly_hit(g, edi, px, py, pz, sr2)) {
                    if (obj_cnt == 0u) wr32(g + obj + 0x1Cu, out_ptr);
                    obj_cnt++;
                    wr32(g + out_ptr, edi);
                    out_ptr += 4u;
                    poly_count++;
                    if (poly_count == 0xC0u) {
                        wr32(g + obj + 0x24u, obj_cnt);
                        baf0_snap_add(id, obj);
                        goto done;
                    }
                }
                edi = pv;
            }
        }
        if (obj_cnt) { wr32(g + obj + 0x24u, obj_cnt); baf0_snap_add(id, obj); }
    }
done:
    wr32(g + 0x194715Cu, poly_count);
    wr32(s + N_EAX, poly_count);
    wr32(s + N_ESP, esp0 + 4u);
}
R24X_CLONES(body_48baf0)
#ifdef SA2V_WQ_CENSUS
#define sub_48baf0 wq_real_48baf0
#endif
void *sub_48baf0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x48BAF0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s) && (sa2v_r24x & 1), 1)) baf0_direct(s, g);
    else { sa2v_baf0_snap.head = 0u; R24X_WRAP(body_48baf0); }
    sa2v_native_logic3_calls[2]++;
#if !defined(__arm__)
    {   /* native-tick census (host, env SA2V_NTICK_BAF0=1): mesh objects in [1A5A400h], hit list size, linear-search steps of the id lookup */
        static int on = -1; static unsigned long long calls, objs, hits, steps, found;
        if (on < 0) on = getenv("SA2V_NTICK_BAF0") != NULL;
        if (on) {
            calls++; const int32_t m = (int16_t)rd16z(g + 0x1de9484u); const uint32_t L = rd32(g + 0x1a5a2dcu); hits += m > 0 ? (unsigned)m : 0;
            unsigned n = 0;
            for (uint32_t c = rd32(g + 0x1a5a400u); c && n < 100000; c = rd32(g + c), n++) {
                const uint32_t id = rd32(g + c + 8); int32_t k = 0;
                for (; k < m; k++) if (rd32(g + L + 4 + 12u * (uint32_t)k) == id) break;
                if (m > 0) { steps += (unsigned)(k < m ? k + 1 : m); if (k < m) found++; }
            }
            objs += n;
            if (calls % 1024 == 0) fprintf(stderr, "NTICKBAF0 calls %llu objects/call %.1f hits/call %.1f search steps/call %.1f found/call %.2f | polygons/call fw %.1f bw %.1f dx-pass fw %.1f bw %.1f hits fw %.2f bw %.2f\n", calls, (double)objs / calls, (double)hits / calls, (double)steps / calls, (double)found / calls,
                (double)nt_bc[0] / calls, (double)nt_bc[1] / calls, (double)nt_bc[2] / calls, (double)nt_bc[3] / calls, (double)nt_bc[4] / calls, (double)nt_bc[5] / calls);
        }
    }
#endif
    return memory;
}
#ifdef SA2V_WQ_CENSUS
#undef sub_48baf0
WQ_WRAPPER(48baf0, WQC_BAF0)
#endif
