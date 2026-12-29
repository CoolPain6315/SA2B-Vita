/* sa2v_gffly.c: exact x86c native of 0x5EE270, the Green Forest floating-particle cloud update (its draw is 0x5EE710), the
 * sibling of White Jungle's 0x630550 (sa2v_wjfly.c, which this file is a copy of; lead, 2026-11-04 overnight push; generator
 * tools/gffly/gen.sh).
 *
 * Why (Vita 1 CPUOBJ, rc32 non-LTO, stage 3 Sonic standing, evidence/ab-objcensus-20261104-0057-*-s3, VERIFIED): 0x5EE270 =
 * 2.41 ms per object tick, 33.8 % of the object pass (~4.8 ms per drawn frame at 2 ticks), one call per tick, translated.
 * Same shape as 0x630550 (task EDI = [ESP+4], data1 = [task+34h], cloud = [task+38h] {points, count}; 0x46F720 delete path;
 * 0x5EDFA0 / 0x77FC30 the same callees) plus per layer: 0x5EE010 (a 3-term njSin sum, x87 +1), a scratch matrix above the
 * matrix-stack top (memset 0x7ACDE0, 0x4274E0, 0x427680, 0x4273B0 on [top + 30h]) and 10 layers (outer loop 0..640h step
 * 0A0h) of `count` 12-byte points, unrolled x4 + remainder, no guest call inside the point loops. [1A557FCh] is stored at the end.
 *
 * Key: run.cfg gf_fly= (host env SA2V_GF_FLY), default 0 = the translated 0x5EE270 (tsx_5ee270). 1 = the native. 2 = verify
 * (hardware and host): native, then everything restored (4 KB state block, stack window, data1+14h..1Fh, the 10 * count
 * points, the matrix stack [top - 30h, top + 90h) and its pointer), translated; compared (fields 0 state, 1 stack, 2 data1,
 * 3 points, 4 matrix window, 5 matrix pointer); the game continues with the translated result. GFFLY line. Live A/B: gf_fly 0/1.
 * Non-finite inputs (incl. the current matrix) and PC64 run the translated function (the NaN gate of sa2v_wjfly.c). */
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

/* fly_fast (ce60-objwj, run.cfg fly_fast= bit 2, sa2v_flyfast.h): at the head of the unrolled point loop (0x5EE47A, ECX = groups of 4
 * left, EBX = the point pointer; x[] = r2 (double), oz, oy, ox) all groups but the last go through the single-precision kernel, then the
 * generated loop runs its last group and the remainder exactly as before (the last point leaves the slots / temporaries / flags). */
#include "sa2v_flyfast.h"
int sa2v_gf_flyfast;
static uint32_t gf_ff_pts, gf_ff_slow;
#define COVX(a) do { if ((a) == 0x5ee47au && sa2v_gf_flyfast && p24 && ecx >= 2u) { \
        const float ox_ = (float)x[3], oy_ = (float)x[2], oz_ = (float)x[1]; \
        if (!(ff_bad(ox_) | ff_bad(oy_) | ff_bad(oz_))) { const uint32_t k_ = ecx - 1u; \
            gf_ff_slow += ff_points(gp(g, ebx), 4u * k_, ox_, oy_, oz_, x[0]); gf_ff_pts += 4u * k_; ebx += 0x30u * k_; ecx = 1u; } } } while (0)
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
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase; \
    double sl[8]; X86C_SL_LOAD();
/* the x87 register slots (tools/gffly/x86c_slots.py, X86C_SLOTS=1): sl[r] = the state slot (top0 + r) & 7. Loaded at entry,
 * stored before each call and reloaded after it, stored at the end: the eight slots are left as the translated code leaves
 * them (the last value written to each; a pop does not clear a slot). */
#define X86C_SL_LOAD() for (unsigned i_ = 0; i_ < 8; i_++) memcpy(&sl[i_], s + N_ST0 + N_STS * ((top0 + i_) & 7u), 8)
#define X86C_SL_STORE() for (unsigned i_ = 0; i_ < 8; i_++) memcpy(s + N_ST0 + N_STS * ((top0 + i_) & 7u), &sl[i_], 8)
#define X86C_SL_CALL0() X86C_SL_STORE()
#define X86C_SL_CALL1() X86C_SL_LOAD()
/* the integer flags as the translated code leaves them (full-state difftest): both rets of 0x5EE270 follow `add esp, 24h`
 * (0x630575 / 0x6308BF) and nothing after it writes flags; ESP here is after the ret: r = ESP - 4, operands r - 24h, 24h.
 * Bytes of the state's ArithFlags (CF, PF, AF, ZF, SF, OF; DF untouched), N_ZF - 6 .. N_ZF + 6. */
#define GF_FLAGS_ADD24() do { const uint32_t r_ = esp - 4u, a_ = r_ - 0x24u; u8 *f_ = s + N_ZF; \
        f_[-6] = (u8)(r_ < a_); f_[-4] = (u8)!par8(r_ & 0xFFu); f_[-2] = (u8)(((a_ ^ 0x24u ^ r_) >> 4) & 1u); \
        f_[0] = (u8)(r_ == 0); f_[2] = (u8)(r_ >> 31); f_[6] = (u8)((((a_ ^ r_) & (0x24u ^ r_)) >> 31) & 1u); } while (0)
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top_out << 11)); memcpy(s + N_SW, &sw_, 2); } \
    X86C_SL_STORE();   /* (GF: no integer-flag image: 0x5EE270 has three exits with different last flag writers; the flags are dead
                          after its `ret`, and the verify compares the state block without them, counting them apart) */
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
                if ((va) == 0x7a62f0u && (d0) == 0 && mcpy_direct(g, esp, (ret), &eax, &ecx, &edx, ebp, esi, edi)) break;   /* memcpy */ \
        if ((va) == 0x7acde0u && (d0) == 0 && mset_direct(g, esp, (ret), &eax, &ecx, &edx, edi)) break;            /* memset */ \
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

/* CRT memcpy 0x7A62F0 / memset 0x7ACDE0 without the guest call (the matrix-stack pushes: 30h bytes, dword aligned), for
 * `call` with no x87 value in or out. A = ESP at the call (the arguments: dst, src / value byte, n). Only the paths these
 * calls take; anything else returns 0 untouched and the CALL is made. Every guest write is made, in the guest's order:
 *  memcpy: n % 4 == 0, 32 <= n < 100h (no SSE path: [0x1D19BA4] is read only for n >= 100h), dst % 4 == 0, no overlap
 *   (the forward path: CMP EDI, ESI / JBE, or EDI >= src + n): PUSH EBP / EDI / ESI (with the return address: [A-4..A-16]),
 *   REP MOVSD, the jump table's n % 4 == 0 exit 0x7A6474: EAX = dst, ECX = 0 (REP count), EDX = n & 3 = 0, the rest restored;
 *  memset: n % 4 == 0, n >= 4, dst % 4 == 0, not (value 0 and n >= 100h) (the SSE path): PUSH EDI ([A-8]), REP STOSD of the
 *   byte times 01010101h, EAX = [ESP + 8] = dst, ECX = 0, EDX = n & 3 = 0.
 * The integer flags are not produced (dead: the call sites test none before writing them). */
static inline int mcpy_direct(u8 *g, uint32_t a, uint32_t ret, uint32_t *eax, uint32_t *ecx, uint32_t *edx,
                              uint32_t ebp, uint32_t esi, uint32_t edi) {
    const uint32_t d = rd32(g + a), sr = rd32(g + a + 4u), n = rd32(g + a + 8u);
    if ((n & 3u) || n < 32u || n >= 0x100u || (d & 3u)) return 0;
    if (!((uint64_t)d + n <= sr || (uint64_t)sr + n <= d)) return 0;
    wr32(g + a - 4u, ret); wr32(g + a - 8u, ebp); wr32(g + a - 12u, edi); wr32(g + a - 16u, esi);
    memmove(g + d, g + sr, n);
    *eax = d; *ecx = 0; *edx = 0;
    return 1;
}
static inline int mset_direct(u8 *g, uint32_t a, uint32_t ret, uint32_t *eax, uint32_t *ecx, uint32_t *edx, uint32_t edi) {
    const uint32_t d = rd32(g + a), c = g[a + 4u], n = rd32(g + a + 8u);
    if (n < 4u || (n & 3u) || (d & 3u) || (c == 0 && n >= 0x100u)) return 0;
    wr32(g + a - 4u, ret); wr32(g + a - 8u, edi);
    memset(g + d, (int)c, n);
    *eax = d; *ecx = 0; *edx = 0;
    return 1;
}
/* direct callees (translated, or natives elsewhere) */
gfn sub_82c288, sub_8290bd, sub_8290a0;   /* the CALL macro's _CIsqrt path (unused here) */
#include "sa2v_native_sqrt.h"
#include <stdlib.h>
#include <stdio.h>

int sa2v_gf_fly;   /* run.cfg gf_fly= (main.c) / host env SA2V_GF_FLY: 1 = native, 2 = verify */
static uint32_t gf_flagd, gf_nonfin, gf_calls, gf_ver, gf_del, gf_mism, gf_mfield, gf_first = 0xFFFFFFFFu, gf_first_off, gf_over, gf_soff = 0xFFFFFFFFu;

/* verify (gf_fly=2), per call. Everything 0x5EE270 can write (VERIFIED by disassembly of it and its callees 0x5EDFA0 (writes
 * [EAX..EAX+0Ch), a stack vector), 0x77FC30 (its own frame) and _CIsqrt (its frame; the error path's CRT globals are
 * written with the same values on both runs)): the state block; the guest stack [ESP - 400h, ESP + 8) (frame 30h, the
 * argument slot [ESP+4] is reused as a temporary); data1 + 14h .. + 20h; the points [cloud] .. + 5 * count * 12. The delete
 * path (0x46F720 frees the task) is not run twice: such a call runs the translated function only (counted as deletes).
 * Compared after both runs: the WHOLE state block byte for byte (registers, CW, status word, TOP, all eight x87 register
 * slots, the x87 status-flag bytes, the integer flags, the FXSAVE area incl. the tag word, ...), the stack window, data1
 * and the points. Field bits (GFFLY fields / first): 0 state block, 1 stack, 2 data1, 3 points. The game continues with
 * the translated result. */
enum { GF_SB = 4096, GF_GLO = 0x400, GF_GW = 0x408, GF_PMAX = 0x60000 };
static u8 *gf_pt0, *gf_ptn;   /* point saves (allocated at the first verify call: 2 * 384 KB, verify runs only) */
static void *gf_verify(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *tsx) {
    static u8 sv[GF_SB], sn[GF_SB], gw0[GF_GW], gwn[GF_GW], d0[0x20], dn[0x20], mx0[0xC0], mxn[0xC0];   /* + the matrix stack around its top (GF: the scratch matrix [top + 30h, + 30h) and the pointer) */
    const uint32_t e = rd32(s + N_ESP), task = rd32(g + e + 4u), d1 = rd32(g + task + 0x34u);
    if (!rd32(g + 4u * g[d1 + 3u] + 0x1DEA6C0u)) { gf_del++; return tsx(s, pc, g); }   /* the delete path */
    if (!gf_pt0) { gf_pt0 = malloc(GF_PMAX); gf_ptn = malloc(GF_PMAX); if (!gf_pt0 || !gf_ptn) { gf_over++; return tsx(s, pc, g); } }
    const uint32_t cl = rd32(g + task + 0x38u), pts = rd32(g + cl), cnt = rd32(g + cl + 4u);
    /* the points the loop can touch: 5 layers of cnt points when cnt >= 1 (a count < 1 runs no point; the remainder loop
     * starts only when ESI < EDI) */
    uint32_t np = (int32_t)cnt > 0 ? 120u * cnt : 0;   /* GF: 10 layers of cnt points (the outer loop steps 0A0h up to 640h) */
    int over = 0; if (np > GF_PMAX) { np = GF_PMAX; over = 1; }
    const uint32_t lo = e - GF_GLO;
    const uint32_t m0 = rd32(g + 0x1A557FCu), mlo = m0 - 0x30u; uint32_t mpn;
    memcpy(sv, s, GF_SB); memcpy(gw0, g + lo, GF_GW); memcpy(d0, g + d1, 0x20); memcpy(gf_pt0, g + pts, np); memcpy(mx0, g + mlo, 0xC0);
    nat(s, pc, g);
    memcpy(sn, s, GF_SB); memcpy(gwn, g + lo, GF_GW); memcpy(dn, g + d1, 0x20); memcpy(gf_ptn, g + pts, np); memcpy(mxn, g + mlo, 0xC0); mpn = rd32(g + 0x1A557FCu);
    /* restore the inputs (the windows cannot overlap with live data the other copies hold: equal bytes if aliased) */
    memcpy(g + mlo, mx0, 0xC0); wr32(g + 0x1A557FCu, m0);
    memcpy(g + pts, gf_pt0, np); memcpy(g + d1, d0, 0x20); memcpy(g + lo, gw0, GF_GW); memcpy(s, sv, GF_SB);
    tsx(s, pc, g);
    unsigned bad = 0;
#define GF_BAD(bit, a, b, n) do { if (memcmp((a), (b), (n))) { bad |= 1u << (bit); \
        if (gf_first == 0xFFFFFFFFu) { unsigned k_ = 0; while (k_ < (unsigned)(n) && ((const u8 *)(a))[k_] == ((const u8 *)(b))[k_]) k_++; \
            gf_first = (bit); gf_first_off = k_; } } } while (0)
    /* the integer flags (ArithFlags, [N_ZF - 7, N_ZF + 9)) are dead after the `ret` (no caller reads flags across a call):
       counted apart (GFFLY flagdiff), then taken from the native's image so the rest of the state block is compared */
    if (memcmp(s + N_ZF - 7, sn + N_ZF - 7, 16)) { gf_flagd++; memcpy(s + N_ZF - 7, sn + N_ZF - 7, 16); }
    if (memcmp(s, sn, GF_SB)) { unsigned k = 0; while (s[k] == sn[k]) k++; if (gf_soff == 0xFFFFFFFFu) gf_soff = k; }
    GF_BAD(0, s, sn, GF_SB);
    GF_BAD(1, g + lo, gwn, GF_GW);
    GF_BAD(2, g + d1, dn, 0x20);
    GF_BAD(3, g + pts, gf_ptn, np);
    GF_BAD(4, g + mlo, mxn, 0xC0);
    if (rd32(g + 0x1A557FCu) != mpn) { bad |= 1u << 5; if (gf_first == 0xFFFFFFFFu) { gf_first = 5; gf_first_off = 0; } }
#undef GF_BAD
    gf_ver++; gf_mfield |= bad; gf_mism += bad != 0; gf_over += over;
#if !defined(__arm__)
    static int shown;
    if (bad && shown++ < 5) {
        printf("WFVERIFY FAIL fields 0x%x eax %08x/%08x", bad, rd32(s + N_EAX), rd32(sn + N_EAX));
        for (unsigned k = 0, m = 0; k < GF_SB && m < 12; k++) if (s[k] != sn[k]) { printf(" s+%u %02x/%02x", k, s[k], sn[k]); m++; }
        printf("\n"); fflush(stdout);
    }
#endif
    return g;
}
void sa2v_gffly_dump(void (*out)(const char *)) {
    if (!sa2v_gf_fly && !gf_ver) return;
    char b[320];
    snprintf(b, sizeof b, "GFFLY mode %d calls %u nonfinite %u verify %u deletes %u mism %u fields 0x%x first %d+%u stateoff %d overflow %u flagdiff %u",
             sa2v_gf_fly, (unsigned)gf_calls, (unsigned)gf_nonfin, (unsigned)gf_ver, (unsigned)gf_del, (unsigned)gf_mism, (unsigned)gf_mfield,
             gf_first == 0xFFFFFFFFu ? -1 : (int)gf_first, (unsigned)gf_first_off, gf_soff == 0xFFFFFFFFu ? -1 : (int)gf_soff,
             (unsigned)gf_over, (unsigned)gf_flagd);
    if (sa2v_gf_flyfast) { const size_t l_ = strlen(b); snprintf(b + l_, sizeof b - l_, " fly_fast pts %u slow %u", (unsigned)gf_ff_pts, (unsigned)gf_ff_slow); }
    out(b);
}
#if !defined(__arm__)
static void gf_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void gffly_env(void) { const char *e = getenv("SA2V_GF_FLY"); if (e) sa2v_gf_fly = atoi(e); e = getenv("SA2V_FLY_FAST"); if (e) sa2v_gf_flyfast = (atoi(e) >> 1) & 1; }
__attribute__((destructor)) static void gffly_stats(void) { sa2v_gffly_dump(gf_out); }
/* the host harness ends with _exit (no destructors): a GFFLY line every 256 dispatcher calls there */
#define GF_COUNT() do { if (++gf_calls % 256u == 0) sa2v_gffly_dump(gf_out); } while (0)
#else
#define GF_COUNT() (gf_calls++)
#endif

/* NaN gate (difftest 2026-10-30): with two NaN operands an x87 add / subtract returns one of them, and WHICH one the
 * translated code returns depends on how its compiler ordered the commutative operands (the native's choice changed
 * with its own -O level: -O0 41 / -O1 10 / -O3 1 of 3000 PC24 cases), so no C source can match it bit for bit. A NaN
 * operand pair needs a non-finite input: with the old position data1+14h.., the player position [P+14h..], the camera
 * vector (if any) and all 5 * count points finite, every value 0x5EE270 computes is finite or an infinity of one sign
 * (sums of squares, finite +- infinite; overflow at the float stores), never NaN. So a call with any non-finite input
 * (exponent all ones: NaN or infinity) runs the translated function instead (counted: GFFLY nonfinite). Read only;
 * the delete path (P = 0) has no float work and stays native. Game positions are finite: expected 0. */
static inline uint32_t gf_nf3(const u8 *p) {
    return ((rd32(p) & 0x7F800000u) == 0x7F800000u) | ((rd32(p + 4) & 0x7F800000u) == 0x7F800000u) |
           ((rd32(p + 8) & 0x7F800000u) == 0x7F800000u);
}
static __attribute__((noinline)) int gf_nonfinite(const u8 *s, const u8 *g) {
    const uint32_t task = rd32(g + rd32(s + N_ESP) + 4u), d1 = rd32(g + task + 0x34u), idx = g[d1 + 3u];
    const uint32_t P = rd32(g + 4u * idx + 0x1DEA6C0u);
    if (!P) return 0;
    uint32_t bad = gf_nf3(g + d1 + 0x14u) | gf_nf3(g + P + 0x14u);
    const uint32_t V = rd32(g + 4u * idx + 0x1DD92B0u);
    if (V) bad |= gf_nf3(g + V);
    if (g[d1]) return (int)bad;   /* data1.byte[0] != 0: no point is read */
    { const u8 *m = g + rd32(g + 0x1A557FCu); uint32_t acc = 0; for (unsigned i = 0; i < 12; i++) acc |= (rd32(m + 4u * i) & 0x7F800000u) == 0x7F800000u; bad |= acc; }   /* GF: the current matrix feeds the layer offsets */
    const uint32_t cl = rd32(g + task + 0x38u), pts = rd32(g + cl), cnt = rd32(g + cl + 4u);
    if ((int32_t)cnt > 0) {
        const u8 *q = g + pts; uint32_t acc = 0;
        for (uint32_t i = 0, n = 30u * cnt; i < n; i++) acc |= (rd32(q + 4u * i) & 0x7F800000u) == 0x7F800000u;   /* GF: 10 layers */
        bad |= acc;
    }
    return (int)bad;
}

/* ==== generated by tools/gffly/gen.sh (do not edit below; regenerate) ==== */

/* guest callees reached by CALL (translated, or natives elsewhere) */
gfn sub_4273b0, sub_4274e0, sub_427680, sub_46f720, sub_5edfa0, sub_5ee010, sub_77fc30, sub_7acde0;

/* guest 0x5ee270 (x86c) */
static inline __attribute__((always_inline)) void body_5ee270(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_5ee270: COVX(0x5ee270);
        /* 5ee270 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 5ee271 mov ebp, esp */
        ebp = esp;
        /* 5ee273 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 5ee276 sub esp, 0x34 */
        const uint32_t t2 = (uint32_t)(esp - 0x34u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 5ee279 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 5ee27a push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 5ee27b push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 5ee27c mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 5ee27f mov esi, dword ptr [edi + 0x34] */
        esi = rd32((gp(g, edi) + 0x34));
        /* 5ee282 movzx ecx, byte ptr [esi + 0x3] */
        ecx = (uint32_t)g[(uint32_t)(esi + 0x3u)];
        /* 5ee286 cmp dword ptr [4*ecx + 0x1dea6c0], 0x0 */
        const uint32_t t7 = rd32(g + (uint32_t)(4*ecx + 0x1dea6c0u));
        const uint32_t t8 = 0x0u;
        /* 5ee28e jne 0x5ee2a0 */
        if (t7 != t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_5ee2a0;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_5ee290;
        L_5ee2a0: COVX(0x5ee2a0);
        /* 5ee2a0 lea eax, [esp + 0x34] */
        eax = (uint32_t)(esp + 0x34u);
        /* 5ee2a4 call 0x5edfa0 */
        X86C_SL_CALL0();
        CALL(sub_5edfa0, 0x5edfa0u, 0x5ee2a9u, 0, 0);
        X86C_SL_CALL1();
        /* 5ee2a9 fld dword ptr [esi + 0x14] */
        const double t9 = (double)ldf((gp(g, esi) + 0x14));
        sl[7] = t9;
        /* 5ee2ac cmp byte ptr [0x174aff7], 0x0 */
        const uint32_t t10 = (uint32_t)g[(uint32_t)(0x174aff7u)];
        const uint32_t t11 = 0x0u;
        /* 5ee2b3 fsub dword ptr [esp + 0x34] */
        const double t12 = R(t9 - (double)ldf((gp(g, esp) + 0x34)));
        sl[7] = t12;
        /* 5ee2b7 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t12);
        /* 5ee2bb fld dword ptr [esi + 0x18] */
        const double t13 = (double)ldf((gp(g, esi) + 0x18));
        sl[7] = t13;
        /* 5ee2be fsub dword ptr [esp + 0x38] */
        const double t14 = R(t13 - (double)ldf((gp(g, esp) + 0x38)));
        sl[7] = t14;
        /* 5ee2c2 jne 0x5ee2ca */
        if ((uint8_t)t10 != (uint8_t)t11) {
        { const double n0_ = t14; x[0] = n0_; }
        fl_z = (uint8_t)t10 == (uint8_t)t11; fl_s = ((int8_t)(uint8_t)(t10 - t11) < 0);
        goto L_5ee2ca;
        }
        { const double n0_ = t14; x[0] = n0_; }
        fl_z = (uint8_t)t10 == (uint8_t)t11; fl_s = ((int8_t)(uint8_t)(t10 - t11) < 0);
        goto L_5ee2c4;
        L_5ee290: COVX(0x5ee290);
        /* 5ee290 push edi */
        const uint32_t t15 = edi;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 5ee291 call 0x46f720 */
        X86C_SL_CALL0();
        CALL(sub_46f720, 0x46f720u, 0x5ee296u, 0, 0);
        X86C_SL_CALL1();
        /* 5ee296 add esp, 0x4 */
        const uint32_t t16 = (uint32_t)(esp + 0x4u);
        esp = t16;
        /* 5ee299 pop edi */
        const uint32_t t17 = rd32(gp(g, esp));
        esp += 4;
        edi = t17;
        /* 5ee29a pop esi */
        const uint32_t t18 = rd32(gp(g, esp));
        esp += 4;
        esi = t18;
        /* 5ee29b pop ebx */
        const uint32_t t19 = rd32(gp(g, esp));
        esp += 4;
        ebx = t19;
        /* 5ee29c mov esp, ebp */
        esp = ebp;
        /* 5ee29e pop ebp */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        ebp = t20;
        /* 5ee29f ret  */
        esp += 4;
        goto out;
        L_5ee2ca: COVX(0x5ee2ca);
        /* 5ee2ca mov eax, dword ptr [esp + 0x34] */
        eax = rd32((gp(g, esp) + 0x34));
        /* 5ee2ce fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)x[0]);
        /* 5ee2d2 fld dword ptr [esi + 0x1c] */
        const double t21 = (double)ldf((gp(g, esi) + 0x1c));
        sl[7] = t21;
        /* 5ee2d5 mov ecx, dword ptr [esp + 0x38] */
        ecx = rd32((gp(g, esp) + 0x38));
        /* 5ee2d9 mov edx, dword ptr [esp + 0x3c] */
        edx = rd32((gp(g, esp) + 0x3c));
        /* 5ee2dd fsub dword ptr [esp + 0x3c] */
        const double t22 = R(t21 - (double)ldf((gp(g, esp) + 0x3c)));
        sl[7] = t22;
        /* 5ee2e1 mov dword ptr [esi + 0x14], eax */
        wr32((gp(g, esi) + 0x14), eax);
        /* 5ee2e4 mov dword ptr [esi + 0x18], ecx */
        wr32((gp(g, esi) + 0x18), ecx);
        /* 5ee2e7 mov dword ptr [esi + 0x1c], edx */
        wr32((gp(g, esi) + 0x1c), edx);
        /* 5ee2ea fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t22);
        /* 5ee2ee mov eax, dword ptr [edi + 0x34] */
        eax = rd32((gp(g, edi) + 0x34));
        /* 5ee2f1 cmp byte ptr [eax], 0x0 */
        const uint32_t t23 = (uint32_t)g[(uint32_t)(eax)];
        const uint32_t t24 = 0x0u;
        /* 5ee2f4 jne 0x5ee708 */
        if ((uint8_t)t23 != (uint8_t)t24) {
        fl_z = (uint8_t)t23 == (uint8_t)t24; fl_s = ((int8_t)(uint8_t)(t23 - t24) < 0);
        goto L_5ee708;
        }
        fl_z = (uint8_t)t23 == (uint8_t)t24; fl_s = ((int8_t)(uint8_t)(t23 - t24) < 0);
        goto L_5ee2fa;
        L_5ee2c4: COVX(0x5ee2c4);
        /* 5ee2c4 fadd qword ptr [0x9050d8] */
        const double t25 = R(x[0] + ldd(g + (uint32_t)(0x9050d8u)));
        sl[7] = t25;
        { const double n0_ = t25; x[0] = n0_; }
        goto L_5ee2ca;
        L_5ee708: COVX(0x5ee708);
        /* 5ee708 pop edi */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        edi = t26;
        /* 5ee709 pop esi */
        const uint32_t t27 = rd32(gp(g, esp));
        esp += 4;
        esi = t27;
        /* 5ee70a pop ebx */
        const uint32_t t28 = rd32(gp(g, esp));
        esp += 4;
        ebx = t28;
        /* 5ee70b mov esp, ebp */
        esp = ebp;
        /* 5ee70d pop ebp */
        const uint32_t t29 = rd32(gp(g, esp));
        esp += 4;
        ebp = t29;
        /* 5ee70e ret  */
        esp += 4;
        goto out;
        L_5ee2fa: COVX(0x5ee2fa);
        /* 5ee2fa lea eax, [esp + 0x28] */
        eax = (uint32_t)(esp + 0x28u);
        /* 5ee2fe call 0x77fc30 */
        X86C_SL_CALL0();
        CALL(sub_77fc30, 0x77fc30u, 0x5ee303u, 0, 1);
        X86C_SL_CALL1();
        /* 5ee303 fcomp qword ptr [0x904e30] */
        const unsigned t30 = cmpcc(x[0], ldd(g + (uint32_t)(0x904e30u)));
        /* 5ee309 fnstsw ax */
        ax_sw = X86C_FNSTSW(t30, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5ee30b test ah, 0x41 */
        /* 5ee30e je 0x5ee708 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_5ee708;
        }
        goto L_5ee314;
        L_5ee314: COVX(0x5ee314);
        /* 5ee314 mov eax, dword ptr [edi + 0x38] */
        eax = rd32((gp(g, edi) + 0x38));
        /* 5ee317 mov ecx, dword ptr [eax + 0x4] */
        ecx = rd32((gp(g, eax) + 0x4));
        /* 5ee31a mov ebx, dword ptr [eax] */
        ebx = rd32(gp(g, eax));
        /* 5ee31c mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 5ee322 xor eax, eax */
        eax = 0u;
        /* 5ee324 mov dword ptr [esp + 0x24], ecx */
        wr32((gp(g, esp) + 0x24), ecx);
        /* 5ee328 mov dword ptr [esp + 0x14], ebx */
        wr32((gp(g, esp) + 0x14), ebx);
        /* 5ee32c mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 5ee330 mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_5ee334;
        L_5ee334: COVX(0x5ee334);
        /* 5ee334 mov edx, dword ptr [0x174b03c] */
        edx = rd32(g + (uint32_t)(0x174b03cu));
        /* 5ee33a fld dword ptr [0x8af004] */
        const double t31 = (double)ldf(g + (uint32_t)(0x8af004u));
        sl[7] = t31;
        /* 5ee340 mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 5ee344 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t31);
        /* 5ee348 add eax, edx */
        const uint32_t t32 = (uint32_t)(eax + edx);
        eax = t32;
        /* 5ee34a mov edi, eax */
        edi = eax;
        /* 5ee34c imul edi, edi, 0x70 */
        const uint32_t t33 = (uint32_t)(edi * 0x70u);
        edi = t33;
        /* 5ee34f mov dword ptr [esp + 0x10], edi */
        wr32((gp(g, esp) + 0x10), edi);
        /* 5ee353 call 0x5ee010 */
        X86C_SL_CALL0();
        CALL(sub_5ee010, 0x5ee010u, 0x5ee358u, 0, 1);
        X86C_SL_CALL1();
        /* 5ee358 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 5ee35b fabs  */
        const double t34 = __builtin_fabs(x[0]);
        sl[7] = t34;
        /* 5ee35d fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t34);
        /* 5ee361 fld dword ptr [esp + 0x20] */
        const double t35 = (double)ldf((gp(g, esp) + 0x20));
        sl[7] = t35;
        /* 5ee365 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t35);
        /* 5ee369 fld dword ptr [0x8af004] */
        const double t36 = (double)ldf(g + (uint32_t)(0x8af004u));
        sl[7] = t36;
        /* 5ee36f fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t36);
        /* 5ee373 cmp eax, dword ptr [0x2670588] */
        const uint32_t t37 = eax;
        const uint32_t t38 = rd32(g + (uint32_t)(0x2670588u));
        /* 5ee379 ja 0x5ee38a */
        if (t37 > t38) {
        fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
        goto L_5ee38a;
        }
        fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
        goto L_5ee37b;
        L_5ee38a: COVX(0x5ee38a);
        /* 5ee38a test esi, esi */
        const uint32_t t39 = (esi & esi);
        /* 5ee38c je 0x5ee3a5 */
        if (t39 == 0) {
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_5ee3a5;
        }
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_5ee38e;
        L_5ee37b: COVX(0x5ee37b);
        /* 5ee37b mov ecx, 0xc */
        ecx = 0xcu;
        /* 5ee380 mov edi, eax */
        edi = eax;
        /* 5ee382 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 5ee384 mov edi, dword ptr [esp + 0x10] */
        edi = rd32((gp(g, esp) + 0x10));
        /* 5ee388 mov esi, eax */
        esi = eax;
        goto L_5ee38a;
        L_5ee3a5: COVX(0x5ee3a5);
        /* 5ee3a5 lea eax, [edi + edi] */
        eax = (uint32_t)(edi + edi);
        /* 5ee3a8 test eax, eax */
        const uint32_t t40 = (eax & eax);
        /* 5ee3aa je 0x5ee3bf */
        if (t40 == 0) {
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_5ee3bf;
        }
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_5ee3ac;
        L_5ee38e: COVX(0x5ee38e);
        /* 5ee38e push 0x30 */
        const uint32_t t41 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 5ee390 push 0x0 */
        const uint32_t t42 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 5ee392 push esi */
        const uint32_t t43 = esi;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 5ee393 call 0x7acde0 */
        X86C_SL_CALL0();
        CALL(sub_7acde0, 0x7acde0u, 0x5ee398u, 0, 0);
        X86C_SL_CALL1();
        /* 5ee398 fld1  */
        sl[7] = 1.0;
        /* 5ee39a fst dword ptr [esi] */
        stf(gp(g, esi), (float)1.0);
        /* 5ee39c add esp, 0xc */
        const uint32_t t44 = (uint32_t)(esp + 0xcu);
        esp = t44;
        /* 5ee39f fst dword ptr [esi + 0x14] */
        stf((gp(g, esi) + 0x14), (float)1.0);
        /* 5ee3a2 fstp dword ptr [esi + 0x28] */
        stf((gp(g, esi) + 0x28), (float)1.0);
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_5ee3a5;
        L_5ee3bf: COVX(0x5ee3bf);
        /* 5ee3bf test edi, edi */
        const uint32_t t45 = (edi & edi);
        /* 5ee3c1 je 0x5ee3d2 */
        if (t45 == 0) {
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_5ee3d2;
        }
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_5ee3c3;
        L_5ee3ac: COVX(0x5ee3ac);
        /* 5ee3ac push eax */
        const uint32_t t46 = eax;
        esp -= 4; wr32(gp(g, esp), t46);
        /* 5ee3ad mov ebx, esi */
        ebx = esi;
        /* 5ee3af call 0x4274e0 */
        X86C_SL_CALL0();
        CALL(sub_4274e0, 0x4274e0u, 0x5ee3b4u, 0, 0);
        X86C_SL_CALL1();
        /* 5ee3b4 mov ebx, dword ptr [esp + 0x18] */
        ebx = rd32((gp(g, esp) + 0x18));
        /* 5ee3b8 mov edi, dword ptr [esp + 0x14] */
        edi = rd32((gp(g, esp) + 0x14));
        /* 5ee3bc add esp, 0x4 */
        const uint32_t t47 = (uint32_t)(esp + 0x4u);
        esp = t47;
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_5ee3bf;
        L_5ee3d2: COVX(0x5ee3d2);
        /* 5ee3d2 lea edx, [esp + 0x34] */
        edx = (uint32_t)(esp + 0x34u);
        /* 5ee3d6 mov eax, edx */
        eax = edx;
        /* 5ee3d8 mov ecx, esi */
        ecx = esi;
        /* 5ee3da call 0x4273b0 */
        X86C_SL_CALL0();
        CALL(sub_4273b0, 0x4273b0u, 0x5ee3dfu, 0, 0);
        X86C_SL_CALL1();
        /* 5ee3df lea eax, [esi - 0x30] */
        eax = (uint32_t)(esi + 0xffffffd0u);
        /* 5ee3e2 cmp eax, dword ptr [0x267053c] */
        const uint32_t t48 = eax;
        const uint32_t t49 = rd32(g + (uint32_t)(0x267053cu));
        /* 5ee3e8 jb 0x5ee3ec */
        if (t48 < t49) {
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_5ee3ec;
        }
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_5ee3ea;
        L_5ee3c3: COVX(0x5ee3c3);
        /* 5ee3c3 push edi */
        const uint32_t t50 = edi;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 5ee3c4 mov ebx, esi */
        ebx = esi;
        /* 5ee3c6 call 0x427680 */
        X86C_SL_CALL0();
        CALL(sub_427680, 0x427680u, 0x5ee3cbu, 0, 0);
        X86C_SL_CALL1();
        /* 5ee3cb mov ebx, dword ptr [esp + 0x18] */
        ebx = rd32((gp(g, esp) + 0x18));
        /* 5ee3cf add esp, 0x4 */
        const uint32_t t51 = (uint32_t)(esp + 0x4u);
        esp = t51;
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_5ee3d2;
        L_5ee3ec: COVX(0x5ee3ec);
        /* 5ee3ec cmp byte ptr [0x174aff7], 0x0 */
        const uint32_t t52 = (uint32_t)g[(uint32_t)(0x174aff7u)];
        const uint32_t t53 = 0x0u;
        /* 5ee3f3 je 0x5ee40b */
        if ((uint8_t)t52 == (uint8_t)t53) {
        fl_z = (uint8_t)t52 == (uint8_t)t53; fl_s = ((int8_t)(uint8_t)(t52 - t53) < 0);
        goto L_5ee40b;
        }
        fl_z = (uint8_t)t52 == (uint8_t)t53; fl_s = ((int8_t)(uint8_t)(t52 - t53) < 0);
        goto L_5ee3f5;
        L_5ee3ea: COVX(0x5ee3ea);
        /* 5ee3ea mov esi, eax */
        esi = eax;
        goto L_5ee3ec;
        L_5ee40b: COVX(0x5ee40b);
        /* 5ee40b fld dword ptr [esp + 0x34] */
        const double t54 = (double)ldf((gp(g, esp) + 0x34));
        sl[7] = t54;
        /* 5ee40f fadd dword ptr [esp + 0x28] */
        const double t55 = R(t54 + (double)ldf((gp(g, esp) + 0x28)));
        sl[7] = t55;
        /* 5ee413 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t55);
        /* 5ee417 fld dword ptr [esp + 0x38] */
        const double t56 = (double)ldf((gp(g, esp) + 0x38));
        sl[7] = t56;
        /* 5ee41b fmul qword ptr [0x9050c8] */
        const double t57 = R(t56 * ldd(g + (uint32_t)(0x9050c8u)));
        sl[7] = t57;
        /* 5ee421 fabs  */
        const double t58 = __builtin_fabs(t57);
        sl[7] = t58;
        /* 5ee423 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t58);
        /* 5ee427 fld dword ptr [esp + 0x20] */
        const double t59 = (double)ldf((gp(g, esp) + 0x20));
        sl[7] = t59;
        /* 5ee42b fadd dword ptr [esp + 0x2c] */
        const double t60 = R(t59 + (double)ldf((gp(g, esp) + 0x2c)));
        sl[7] = t60;
        /* 5ee42f fild dword ptr [esp + 0x18] */
        const double t61 = (double)(int32_t)rd32((gp(g, esp) + 0x18));
        sl[6] = t61;
        /* 5ee433 fmul qword ptr [0x905000] */
        const double t62 = R(t61 * ldd(g + (uint32_t)(0x905000u)));
        sl[6] = t62;
        /* 5ee439 faddp st(1), st */
        const double t63 = R(t60 + t62);
        sl[7] = t63;
        /* 5ee43b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t63);
        /* 5ee43f fld dword ptr [esp + 0x3c] */
        const double t64 = (double)ldf((gp(g, esp) + 0x3c));
        sl[7] = t64;
        /* 5ee443 fadd dword ptr [esp + 0x30] */
        const double t65 = R(t64 + (double)ldf((gp(g, esp) + 0x30)));
        sl[7] = t65;
        { const double n0_ = t65; x[0] = n0_; }
        goto L_5ee447;
        L_5ee3f5: COVX(0x5ee3f5);
        /* 5ee3f5 fld dword ptr [esp + 0x28] */
        const double t66 = (double)ldf((gp(g, esp) + 0x28));
        sl[7] = t66;
        /* 5ee3f9 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t66);
        /* 5ee3fd fld dword ptr [esp + 0x2c] */
        const double t67 = (double)ldf((gp(g, esp) + 0x2c));
        sl[7] = t67;
        /* 5ee401 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t67);
        /* 5ee405 fld dword ptr [esp + 0x30] */
        const double t68 = (double)ldf((gp(g, esp) + 0x30));
        sl[7] = t68;
        /* 5ee409 jmp 0x5ee447 */
        { const double n0_ = t68; x[0] = n0_; }
        goto L_5ee447;
        L_5ee447: COVX(0x5ee447);
        /* 5ee447 mov edi, dword ptr [esp + 0x24] */
        edi = rd32((gp(g, esp) + 0x24));
        /* 5ee44b fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 5ee44f fld dword ptr [esp + 0x10] */
        const double t69 = (double)ldf((gp(g, esp) + 0x10));
        sl[7] = t69;
        /* 5ee453 xor edx, edx */
        edx = 0u;
        /* 5ee455 cmp edi, 0x4 */
        const uint32_t t70 = edi;
        const uint32_t t71 = 0x4u;
        /* 5ee458 fld dword ptr [esp + 0xc] */
        const double t72 = (double)ldf((gp(g, esp) + 0xc));
        sl[6] = t72;
        /* 5ee45c fld dword ptr [esp + 0x20] */
        const double t73 = (double)ldf((gp(g, esp) + 0x20));
        sl[5] = t73;
        /* 5ee460 fld qword ptr [0x906238] */
        const double t74 = ldd(g + (uint32_t)(0x906238u));
        sl[4] = t74;
        /* 5ee466 jl 0x5ee656 */
        if ((int32_t)t70 < (int32_t)t71) {
        { const double n0_ = t74; const double n1_ = t73; const double n2_ = t72; const double n3_ = t69; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = (uint32_t)t70 == (uint32_t)t71; fl_s = ((int32_t)(uint32_t)(t70 - t71) < 0);
        goto L_5ee656;
        }
        { const double n0_ = t74; const double n1_ = t73; const double n2_ = t72; const double n3_ = t69; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = (uint32_t)t70 == (uint32_t)t71; fl_s = ((int32_t)(uint32_t)(t70 - t71) < 0);
        goto L_5ee46c;
        L_5ee656: COVX(0x5ee656);
        /* 5ee656 cmp edx, edi */
        const uint32_t t75 = edx;
        const uint32_t t76 = edi;
        /* 5ee658 jge 0x5ee6de */
        if ((int32_t)t75 >= (int32_t)t76) {
        fl_z = (uint32_t)t75 == (uint32_t)t76; fl_s = ((int32_t)(uint32_t)(t75 - t76) < 0);
        goto L_5ee6de;
        }
        fl_z = (uint32_t)t75 == (uint32_t)t76; fl_s = ((int32_t)(uint32_t)(t75 - t76) < 0);
        goto L_5ee65e;
        L_5ee46c: COVX(0x5ee46c);
        /* 5ee46c lea ecx, [edi - 0x4] */
        ecx = (uint32_t)(edi + 0xfffffffcu);
        /* 5ee46f shr ecx, 0x2 */
        const uint32_t t77 = (uint32_t)(ecx >> 2);
        ecx = t77;
        /* 5ee472 inc ecx */
        const uint32_t t78 = (uint32_t)(ecx + 1u);
        ecx = t78;
        /* 5ee473 lea edx, [4*ecx] */
        edx = (uint32_t)(4*ecx);
        fl_z = t78 == 0; fl_s = ((int32_t)t78 < 0);
        goto L_5ee47a;
        L_5ee6de: COVX(0x5ee6de);
        /* 5ee6de mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 5ee6e2 fstp st(3) */
        sl[7] = x[0];
        /* 5ee6e4 inc dword ptr [esp + 0x18] */
        const uint32_t t79 = (uint32_t)(rd32((gp(g, esp) + 0x18)) + 1u);
        wr32((gp(g, esp) + 0x18), t79);
        /* 5ee6e8 fstp st(1) */
        sl[6] = x[1];
        /* 5ee6ea add eax, 0xa0 */
        const uint32_t t80 = (uint32_t)(eax + 0xa0u);
        eax = t80;
        /* 5ee6ef fstp st(0) */
        sl[6] = x[1];
        /* 5ee6f1 cmp eax, 0x640 */
        const uint32_t t81 = eax;
        const uint32_t t82 = 0x640u;
        /* 5ee6f6 fstp st(0) */
        sl[7] = x[0];
        /* 5ee6f8 mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 5ee6fc jl 0x5ee334 */
        if ((int32_t)t81 < (int32_t)t82) {
        fl_z = (uint32_t)t81 == (uint32_t)t82; fl_s = ((int32_t)(uint32_t)(t81 - t82) < 0);
        goto L_5ee334;
        }
        fl_z = (uint32_t)t81 == (uint32_t)t82; fl_s = ((int32_t)(uint32_t)(t81 - t82) < 0);
        goto L_5ee702;
        L_5ee65e: COVX(0x5ee65e);
        /* 5ee65e mov ecx, edi */
        ecx = edi;
        /* 5ee660 sub ecx, edx */
        const uint32_t t83 = (uint32_t)(ecx - edx);
        const uint32_t t84 = ecx;
        ecx = t83;
        fl_z = t83 == 0; fl_s = ((int32_t)t83 < 0);
        goto L_5ee662;
        L_5ee47a: COVX(0x5ee47a);
        /* 5ee47a fld st(3) */
        sl[3] = x[3];
        /* 5ee47c fadd dword ptr [ebx] */
        const double t85 = R(x[3] + (double)ldf(gp(g, ebx)));
        sl[3] = t85;
        /* 5ee47e fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t85);
        /* 5ee482 fld dword ptr [ebx + 0x4] */
        const double t86 = (double)ldf((gp(g, ebx) + 0x4));
        sl[3] = t86;
        /* 5ee485 fadd st, st(3) */
        const double t87 = R(t86 + x[2]);
        sl[3] = t87;
        /* 5ee487 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t87);
        /* 5ee48b fld dword ptr [ebx + 0x8] */
        const double t88 = (double)ldf((gp(g, ebx) + 0x8));
        sl[3] = t88;
        /* 5ee48e fadd st, st(2) */
        const double t89 = R(t88 + x[1]);
        sl[3] = t89;
        /* 5ee490 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t89);
        /* 5ee494 fld dword ptr [esp + 0x10] */
        const double t90 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t90;
        /* 5ee498 fld dword ptr [esp + 0xc] */
        const double t91 = (double)ldf((gp(g, esp) + 0xc));
        sl[2] = t91;
        /* 5ee49c fld dword ptr [esp + 0x14] */
        const double t92 = (double)ldf((gp(g, esp) + 0x14));
        sl[1] = t92;
        /* 5ee4a0 fld st(1) */
        sl[0] = t91;
        /* 5ee4a2 fmulp st(2), st */
        const double t93 = R(t91 * t91);
        sl[2] = t93;
        /* 5ee4a4 fld st(2) */
        sl[0] = t90;
        /* 5ee4a6 fmulp st(3), st */
        const double t94 = R(t90 * t90);
        sl[3] = t94;
        /* 5ee4a8 fxch st(1) */
        sl[1] = t93;
        sl[2] = t92;
        /* 5ee4aa faddp st(2), st */
        const double t95 = R(t94 + t93);
        sl[3] = t95;
        /* 5ee4ac fmul st(0), st */
        const double t96 = R(t92 * t92);
        sl[2] = t96;
        /* 5ee4ae faddp st(1), st */
        const double t97 = R(t95 + t96);
        sl[3] = t97;
        /* 5ee4b0 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t97);
        /* 5ee4b4 fld dword ptr [esp + 0x20] */
        const double t98 = (double)ldf((gp(g, esp) + 0x20));
        sl[3] = t98;
        /* 5ee4b8 fcomp st(1) */
        const unsigned t99 = cmpcc(t98, x[0]);
        /* 5ee4ba fnstsw ax */
        ax_sw = X86C_FNSTSW(t99, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5ee4bc test ah, 0x41 */
        /* 5ee4bf jne 0x5ee4d6 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_5ee4d6;
        }
        goto L_5ee4c1;
        L_5ee702: COVX(0x5ee702);
        /* 5ee702 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_5ee708;
        L_5ee662: COVX(0x5ee662);
        /* 5ee662 fld st(3) */
        sl[3] = x[3];
        /* 5ee664 fadd dword ptr [ebx] */
        const double t100 = R(x[3] + (double)ldf(gp(g, ebx)));
        sl[3] = t100;
        /* 5ee666 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t100);
        /* 5ee66a fld dword ptr [ebx + 0x4] */
        const double t101 = (double)ldf((gp(g, ebx) + 0x4));
        sl[3] = t101;
        /* 5ee66d fadd st, st(3) */
        const double t102 = R(t101 + x[2]);
        sl[3] = t102;
        /* 5ee66f fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t102);
        /* 5ee673 fld dword ptr [ebx + 0x8] */
        const double t103 = (double)ldf((gp(g, ebx) + 0x8));
        sl[3] = t103;
        /* 5ee676 fadd st, st(2) */
        const double t104 = R(t103 + x[1]);
        sl[3] = t104;
        /* 5ee678 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t104);
        /* 5ee67c fld dword ptr [esp + 0x10] */
        const double t105 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t105;
        /* 5ee680 fld dword ptr [esp + 0xc] */
        const double t106 = (double)ldf((gp(g, esp) + 0xc));
        sl[2] = t106;
        /* 5ee684 fld dword ptr [esp + 0x14] */
        const double t107 = (double)ldf((gp(g, esp) + 0x14));
        sl[1] = t107;
        /* 5ee688 fld st(1) */
        sl[0] = t106;
        /* 5ee68a fmulp st(2), st */
        const double t108 = R(t106 * t106);
        sl[2] = t108;
        /* 5ee68c fld st(2) */
        sl[0] = t105;
        /* 5ee68e fmulp st(3), st */
        const double t109 = R(t105 * t105);
        sl[3] = t109;
        /* 5ee690 fxch st(1) */
        sl[1] = t108;
        sl[2] = t107;
        /* 5ee692 faddp st(2), st */
        const double t110 = R(t109 + t108);
        sl[3] = t110;
        /* 5ee694 fmul st(0), st */
        const double t111 = R(t107 * t107);
        sl[2] = t111;
        /* 5ee696 faddp st(1), st */
        const double t112 = R(t110 + t111);
        sl[3] = t112;
        /* 5ee698 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t112);
        /* 5ee69c fld dword ptr [esp + 0x20] */
        const double t113 = (double)ldf((gp(g, esp) + 0x20));
        sl[3] = t113;
        /* 5ee6a0 fcomp st(1) */
        const unsigned t114 = cmpcc(t113, x[0]);
        /* 5ee6a2 fnstsw ax */
        ax_sw = X86C_FNSTSW(t114, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5ee6a4 test ah, 0x41 */
        /* 5ee6a7 jne 0x5ee6be */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_5ee6be;
        }
        goto L_5ee6a9;
        L_5ee4d6: COVX(0x5ee4d6);
        /* 5ee4d6 fld dword ptr [esp + 0xc] */
        const double t115 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t115;
        /* 5ee4da fstp dword ptr [ebx] */
        stf(gp(g, ebx), (float)t115);
        /* 5ee4dc fld dword ptr [esp + 0x10] */
        const double t116 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t116;
        /* 5ee4e0 fstp dword ptr [ebx + 0x4] */
        stf((gp(g, ebx) + 0x4), (float)t116);
        /* 5ee4e3 fld dword ptr [esp + 0x14] */
        const double t117 = (double)ldf((gp(g, esp) + 0x14));
        sl[3] = t117;
        { const double n0_ = t117; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5ee4e7;
        L_5ee4c1: COVX(0x5ee4c1);
        /* 5ee4c1 fld st(3) */
        sl[3] = x[3];
        /* 5ee4c3 fsub dword ptr [ebx] */
        const double t118 = R(x[3] - (double)ldf(gp(g, ebx)));
        sl[3] = t118;
        /* 5ee4c5 fstp dword ptr [ebx] */
        stf(gp(g, ebx), (float)t118);
        /* 5ee4c7 fld st(2) */
        sl[3] = x[2];
        /* 5ee4c9 fsub dword ptr [ebx + 0x4] */
        const double t119 = R(x[2] - (double)ldf((gp(g, ebx) + 0x4)));
        sl[3] = t119;
        /* 5ee4cc fstp dword ptr [ebx + 0x4] */
        stf((gp(g, ebx) + 0x4), (float)t119);
        /* 5ee4cf fld st(1) */
        sl[3] = x[1];
        /* 5ee4d1 fsub dword ptr [ebx + 0x8] */
        const double t120 = R(x[1] - (double)ldf((gp(g, ebx) + 0x8)));
        sl[3] = t120;
        /* 5ee4d4 jmp 0x5ee4e7 */
        { const double n0_ = t120; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5ee4e7;
        L_5ee6be: COVX(0x5ee6be);
        /* 5ee6be fld dword ptr [esp + 0xc] */
        const double t121 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t121;
        /* 5ee6c2 fstp dword ptr [ebx] */
        stf(gp(g, ebx), (float)t121);
        /* 5ee6c4 fld dword ptr [esp + 0x10] */
        const double t122 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t122;
        /* 5ee6c8 fstp dword ptr [ebx + 0x4] */
        stf((gp(g, ebx) + 0x4), (float)t122);
        /* 5ee6cb fld dword ptr [esp + 0x14] */
        const double t123 = (double)ldf((gp(g, esp) + 0x14));
        sl[3] = t123;
        { const double n0_ = t123; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5ee6cf;
        L_5ee6a9: COVX(0x5ee6a9);
        /* 5ee6a9 fld st(3) */
        sl[3] = x[3];
        /* 5ee6ab fsub dword ptr [ebx] */
        const double t124 = R(x[3] - (double)ldf(gp(g, ebx)));
        sl[3] = t124;
        /* 5ee6ad fstp dword ptr [ebx] */
        stf(gp(g, ebx), (float)t124);
        /* 5ee6af fld st(2) */
        sl[3] = x[2];
        /* 5ee6b1 fsub dword ptr [ebx + 0x4] */
        const double t125 = R(x[2] - (double)ldf((gp(g, ebx) + 0x4)));
        sl[3] = t125;
        /* 5ee6b4 fstp dword ptr [ebx + 0x4] */
        stf((gp(g, ebx) + 0x4), (float)t125);
        /* 5ee6b7 fld st(1) */
        sl[3] = x[1];
        /* 5ee6b9 fsub dword ptr [ebx + 0x8] */
        const double t126 = R(x[1] - (double)ldf((gp(g, ebx) + 0x8)));
        sl[3] = t126;
        /* 5ee6bc jmp 0x5ee6cf */
        { const double n0_ = t126; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5ee6cf;
        L_5ee4e7: COVX(0x5ee4e7);
        /* 5ee4e7 fstp dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)x[0]);
        /* 5ee4ea fld dword ptr [ebx + 0xc] */
        const double t127 = (double)ldf((gp(g, ebx) + 0xc));
        sl[3] = t127;
        /* 5ee4ed fadd st, st(4) */
        const double t128 = R(t127 + x[4]);
        sl[3] = t128;
        /* 5ee4ef fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t128);
        /* 5ee4f3 fld dword ptr [ebx + 0x10] */
        const double t129 = (double)ldf((gp(g, ebx) + 0x10));
        sl[3] = t129;
        /* 5ee4f6 fadd st, st(3) */
        const double t130 = R(t129 + x[3]);
        sl[3] = t130;
        /* 5ee4f8 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t130);
        /* 5ee4fc fld dword ptr [ebx + 0x14] */
        const double t131 = (double)ldf((gp(g, ebx) + 0x14));
        sl[3] = t131;
        /* 5ee4ff fadd st, st(2) */
        const double t132 = R(t131 + x[2]);
        sl[3] = t132;
        /* 5ee501 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t132);
        /* 5ee505 fld dword ptr [esp + 0x10] */
        const double t133 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t133;
        /* 5ee509 fld dword ptr [esp + 0xc] */
        const double t134 = (double)ldf((gp(g, esp) + 0xc));
        sl[2] = t134;
        /* 5ee50d fld dword ptr [esp + 0x14] */
        const double t135 = (double)ldf((gp(g, esp) + 0x14));
        sl[1] = t135;
        /* 5ee511 fld st(1) */
        sl[0] = t134;
        /* 5ee513 fmulp st(2), st */
        const double t136 = R(t134 * t134);
        sl[2] = t136;
        /* 5ee515 fld st(2) */
        sl[0] = t133;
        /* 5ee517 fmulp st(3), st */
        const double t137 = R(t133 * t133);
        sl[3] = t137;
        /* 5ee519 fxch st(1) */
        sl[1] = t136;
        sl[2] = t135;
        /* 5ee51b faddp st(2), st */
        const double t138 = R(t137 + t136);
        sl[3] = t138;
        /* 5ee51d fmul st(0), st */
        const double t139 = R(t135 * t135);
        sl[2] = t139;
        /* 5ee51f faddp st(1), st */
        const double t140 = R(t138 + t139);
        sl[3] = t140;
        /* 5ee521 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t140);
        /* 5ee525 fld dword ptr [esp + 0x20] */
        const double t141 = (double)ldf((gp(g, esp) + 0x20));
        sl[3] = t141;
        /* 5ee529 fcomp st(1) */
        const unsigned t142 = cmpcc(t141, x[1]);
        /* 5ee52b fnstsw ax */
        ax_sw = X86C_FNSTSW(t142, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5ee52d test ah, 0x41 */
        /* 5ee530 jne 0x5ee549 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5ee549;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5ee532;
        L_5ee6cf: COVX(0x5ee6cf);
        /* 5ee6cf fstp dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)x[0]);
        /* 5ee6d2 add ebx, 0xc */
        const uint32_t t143 = (uint32_t)(ebx + 0xcu);
        ebx = t143;
        /* 5ee6d5 sub ecx, 0x1 */
        const uint32_t t144 = (uint32_t)(ecx - 0x1u);
        const uint32_t t145 = ecx;
        ecx = t144;
        /* 5ee6d8 jne 0x5ee662 */
        if (t144 != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t144 == 0; fl_s = ((int32_t)t144 < 0);
        goto L_5ee662;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t144 == 0; fl_s = ((int32_t)t144 < 0);
        goto L_5ee6da;
        L_5ee549: COVX(0x5ee549);
        /* 5ee549 fld dword ptr [esp + 0xc] */
        const double t146 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t146;
        /* 5ee54d fstp dword ptr [ebx + 0xc] */
        stf((gp(g, ebx) + 0xc), (float)t146);
        /* 5ee550 fld dword ptr [esp + 0x10] */
        const double t147 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t147;
        /* 5ee554 fstp dword ptr [ebx + 0x10] */
        stf((gp(g, ebx) + 0x10), (float)t147);
        /* 5ee557 fld dword ptr [esp + 0x14] */
        const double t148 = (double)ldf((gp(g, esp) + 0x14));
        sl[3] = t148;
        { const double n0_ = t148; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5ee55b;
        L_5ee532: COVX(0x5ee532);
        /* 5ee532 fld st(3) */
        sl[3] = x[3];
        /* 5ee534 fsub dword ptr [ebx + 0xc] */
        const double t149 = R(x[3] - (double)ldf((gp(g, ebx) + 0xc)));
        sl[3] = t149;
        /* 5ee537 fstp dword ptr [ebx + 0xc] */
        stf((gp(g, ebx) + 0xc), (float)t149);
        /* 5ee53a fld st(2) */
        sl[3] = x[2];
        /* 5ee53c fsub dword ptr [ebx + 0x10] */
        const double t150 = R(x[2] - (double)ldf((gp(g, ebx) + 0x10)));
        sl[3] = t150;
        /* 5ee53f fstp dword ptr [ebx + 0x10] */
        stf((gp(g, ebx) + 0x10), (float)t150);
        /* 5ee542 fld st(1) */
        sl[3] = x[1];
        /* 5ee544 fsub dword ptr [ebx + 0x14] */
        const double t151 = R(x[1] - (double)ldf((gp(g, ebx) + 0x14)));
        sl[3] = t151;
        /* 5ee547 jmp 0x5ee55b */
        { const double n0_ = t151; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5ee55b;
        L_5ee6da: COVX(0x5ee6da);
        /* 5ee6da mov dword ptr [esp + 0x14], ebx */
        wr32((gp(g, esp) + 0x14), ebx);
        goto L_5ee6de;
        L_5ee55b: COVX(0x5ee55b);
        /* 5ee55b fstp dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)x[0]);
        /* 5ee55e fld dword ptr [ebx + 0x18] */
        const double t152 = (double)ldf((gp(g, ebx) + 0x18));
        sl[3] = t152;
        /* 5ee561 fadd st, st(4) */
        const double t153 = R(t152 + x[4]);
        sl[3] = t153;
        /* 5ee563 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t153);
        /* 5ee567 fld st(2) */
        sl[3] = x[3];
        /* 5ee569 fadd dword ptr [ebx + 0x1c] */
        const double t154 = R(x[3] + (double)ldf((gp(g, ebx) + 0x1c)));
        sl[3] = t154;
        /* 5ee56c fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t154);
        /* 5ee570 fld dword ptr [ebx + 0x20] */
        const double t155 = (double)ldf((gp(g, ebx) + 0x20));
        sl[3] = t155;
        /* 5ee573 fadd st, st(2) */
        const double t156 = R(t155 + x[2]);
        sl[3] = t156;
        /* 5ee575 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t156);
        /* 5ee579 fld dword ptr [esp + 0x10] */
        const double t157 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t157;
        /* 5ee57d fld dword ptr [esp + 0xc] */
        const double t158 = (double)ldf((gp(g, esp) + 0xc));
        sl[2] = t158;
        /* 5ee581 fld dword ptr [esp + 0x14] */
        const double t159 = (double)ldf((gp(g, esp) + 0x14));
        sl[1] = t159;
        /* 5ee585 fld st(1) */
        sl[0] = t158;
        /* 5ee587 fmulp st(2), st */
        const double t160 = R(t158 * t158);
        sl[2] = t160;
        /* 5ee589 fld st(2) */
        sl[0] = t157;
        /* 5ee58b fmulp st(3), st */
        const double t161 = R(t157 * t157);
        sl[3] = t161;
        /* 5ee58d fxch st(1) */
        sl[1] = t160;
        sl[2] = t159;
        /* 5ee58f faddp st(2), st */
        const double t162 = R(t161 + t160);
        sl[3] = t162;
        /* 5ee591 fmul st(0), st */
        const double t163 = R(t159 * t159);
        sl[2] = t163;
        /* 5ee593 faddp st(1), st */
        const double t164 = R(t162 + t163);
        sl[3] = t164;
        /* 5ee595 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t164);
        /* 5ee599 fld dword ptr [esp + 0x20] */
        const double t165 = (double)ldf((gp(g, esp) + 0x20));
        sl[3] = t165;
        /* 5ee59d fcomp st(1) */
        const unsigned t166 = cmpcc(t165, x[1]);
        /* 5ee59f fnstsw ax */
        ax_sw = X86C_FNSTSW(t166, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5ee5a1 test ah, 0x41 */
        /* 5ee5a4 jne 0x5ee5bd */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5ee5bd;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5ee5a6;
        L_5ee5bd: COVX(0x5ee5bd);
        /* 5ee5bd fld dword ptr [esp + 0xc] */
        const double t167 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t167;
        /* 5ee5c1 fstp dword ptr [ebx + 0x18] */
        stf((gp(g, ebx) + 0x18), (float)t167);
        /* 5ee5c4 fld dword ptr [esp + 0x10] */
        const double t168 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t168;
        /* 5ee5c8 fstp dword ptr [ebx + 0x1c] */
        stf((gp(g, ebx) + 0x1c), (float)t168);
        /* 5ee5cb fld dword ptr [esp + 0x14] */
        const double t169 = (double)ldf((gp(g, esp) + 0x14));
        sl[3] = t169;
        { const double n0_ = t169; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5ee5cf;
        L_5ee5a6: COVX(0x5ee5a6);
        /* 5ee5a6 fld st(3) */
        sl[3] = x[3];
        /* 5ee5a8 fsub dword ptr [ebx + 0x18] */
        const double t170 = R(x[3] - (double)ldf((gp(g, ebx) + 0x18)));
        sl[3] = t170;
        /* 5ee5ab fstp dword ptr [ebx + 0x18] */
        stf((gp(g, ebx) + 0x18), (float)t170);
        /* 5ee5ae fld st(2) */
        sl[3] = x[2];
        /* 5ee5b0 fsub dword ptr [ebx + 0x1c] */
        const double t171 = R(x[2] - (double)ldf((gp(g, ebx) + 0x1c)));
        sl[3] = t171;
        /* 5ee5b3 fstp dword ptr [ebx + 0x1c] */
        stf((gp(g, ebx) + 0x1c), (float)t171);
        /* 5ee5b6 fld st(1) */
        sl[3] = x[1];
        /* 5ee5b8 fsub dword ptr [ebx + 0x20] */
        const double t172 = R(x[1] - (double)ldf((gp(g, ebx) + 0x20)));
        sl[3] = t172;
        /* 5ee5bb jmp 0x5ee5cf */
        { const double n0_ = t172; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5ee5cf;
        L_5ee5cf: COVX(0x5ee5cf);
        /* 5ee5cf fstp dword ptr [ebx + 0x20] */
        stf((gp(g, ebx) + 0x20), (float)x[0]);
        /* 5ee5d2 fld dword ptr [ebx + 0x24] */
        const double t173 = (double)ldf((gp(g, ebx) + 0x24));
        sl[3] = t173;
        /* 5ee5d5 fadd st, st(4) */
        const double t174 = R(t173 + x[4]);
        sl[3] = t174;
        /* 5ee5d7 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t174);
        /* 5ee5db fld dword ptr [ebx + 0x28] */
        const double t175 = (double)ldf((gp(g, ebx) + 0x28));
        sl[3] = t175;
        /* 5ee5de fadd st, st(3) */
        const double t176 = R(t175 + x[3]);
        sl[3] = t176;
        /* 5ee5e0 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t176);
        /* 5ee5e4 fld dword ptr [ebx + 0x2c] */
        const double t177 = (double)ldf((gp(g, ebx) + 0x2c));
        sl[3] = t177;
        /* 5ee5e7 fadd st, st(2) */
        const double t178 = R(t177 + x[2]);
        sl[3] = t178;
        /* 5ee5e9 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t178);
        /* 5ee5ed fld dword ptr [esp + 0x10] */
        const double t179 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t179;
        /* 5ee5f1 fld dword ptr [esp + 0xc] */
        const double t180 = (double)ldf((gp(g, esp) + 0xc));
        sl[2] = t180;
        /* 5ee5f5 fld dword ptr [esp + 0x14] */
        const double t181 = (double)ldf((gp(g, esp) + 0x14));
        sl[1] = t181;
        /* 5ee5f9 fld st(1) */
        sl[0] = t180;
        /* 5ee5fb fmulp st(2), st */
        const double t182 = R(t180 * t180);
        sl[2] = t182;
        /* 5ee5fd fld st(2) */
        sl[0] = t179;
        /* 5ee5ff fmulp st(3), st */
        const double t183 = R(t179 * t179);
        sl[3] = t183;
        /* 5ee601 fxch st(1) */
        sl[1] = t182;
        sl[2] = t181;
        /* 5ee603 faddp st(2), st */
        const double t184 = R(t183 + t182);
        sl[3] = t184;
        /* 5ee605 fmul st(0), st */
        const double t185 = R(t181 * t181);
        sl[2] = t185;
        /* 5ee607 faddp st(1), st */
        const double t186 = R(t184 + t185);
        sl[3] = t186;
        /* 5ee609 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t186);
        /* 5ee60d fld dword ptr [esp + 0x20] */
        const double t187 = (double)ldf((gp(g, esp) + 0x20));
        sl[3] = t187;
        /* 5ee611 fcomp st(1) */
        const unsigned t188 = cmpcc(t187, x[1]);
        /* 5ee613 fnstsw ax */
        ax_sw = X86C_FNSTSW(t188, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 5ee615 test ah, 0x41 */
        /* 5ee618 jne 0x5ee631 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5ee631;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_5ee61a;
        L_5ee631: COVX(0x5ee631);
        /* 5ee631 fld dword ptr [esp + 0xc] */
        const double t189 = (double)ldf((gp(g, esp) + 0xc));
        sl[3] = t189;
        /* 5ee635 fstp dword ptr [ebx + 0x24] */
        stf((gp(g, ebx) + 0x24), (float)t189);
        /* 5ee638 fld dword ptr [esp + 0x10] */
        const double t190 = (double)ldf((gp(g, esp) + 0x10));
        sl[3] = t190;
        /* 5ee63c fstp dword ptr [ebx + 0x28] */
        stf((gp(g, ebx) + 0x28), (float)t190);
        /* 5ee63f fld dword ptr [esp + 0x14] */
        const double t191 = (double)ldf((gp(g, esp) + 0x14));
        sl[3] = t191;
        { const double n0_ = t191; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5ee643;
        L_5ee61a: COVX(0x5ee61a);
        /* 5ee61a fld st(3) */
        sl[3] = x[3];
        /* 5ee61c fsub dword ptr [ebx + 0x24] */
        const double t192 = R(x[3] - (double)ldf((gp(g, ebx) + 0x24)));
        sl[3] = t192;
        /* 5ee61f fstp dword ptr [ebx + 0x24] */
        stf((gp(g, ebx) + 0x24), (float)t192);
        /* 5ee622 fld st(2) */
        sl[3] = x[2];
        /* 5ee624 fsub dword ptr [ebx + 0x28] */
        const double t193 = R(x[2] - (double)ldf((gp(g, ebx) + 0x28)));
        sl[3] = t193;
        /* 5ee627 fstp dword ptr [ebx + 0x28] */
        stf((gp(g, ebx) + 0x28), (float)t193);
        /* 5ee62a fld st(1) */
        sl[3] = x[1];
        /* 5ee62c fsub dword ptr [ebx + 0x2c] */
        const double t194 = R(x[1] - (double)ldf((gp(g, ebx) + 0x2c)));
        sl[3] = t194;
        /* 5ee62f jmp 0x5ee643 */
        { const double n0_ = t194; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_5ee643;
        L_5ee643: COVX(0x5ee643);
        /* 5ee643 fstp dword ptr [ebx + 0x2c] */
        stf((gp(g, ebx) + 0x2c), (float)x[0]);
        /* 5ee646 add ebx, 0x30 */
        const uint32_t t195 = (uint32_t)(ebx + 0x30u);
        ebx = t195;
        /* 5ee649 sub ecx, 0x1 */
        const uint32_t t196 = (uint32_t)(ecx - 0x1u);
        const uint32_t t197 = ecx;
        ecx = t196;
        /* 5ee64c jne 0x5ee47a */
        if (t196 != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t196 == 0; fl_s = ((int32_t)t196 < 0);
        goto L_5ee47a;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t196 == 0; fl_s = ((int32_t)t196 < 0);
        goto L_5ee652;
        L_5ee652: COVX(0x5ee652);
        /* 5ee652 mov dword ptr [esp + 0x14], ebx */
        wr32((gp(g, esp) + 0x14), ebx);
        goto L_5ee656;
    
out:
    X86C_EPILOGUE
}
gfn tsx_5ee270;   /* the translated function (renamed) */
/* precision control: PC24 and PC53 run the native (the translated code computes in host doubles there, rounded to 24 bits
 * at PC24: what R() reproduces); any other PC (PC64 0x300, reserved 0x100: never on the game thread, which runs PC24)
 * runs the translated function, as does a call with a non-finite input (gf_nonfinite); the PC64 path takes the x87 NaN-operand rules of its 80-bit helpers (difftest: 5 of
 * 2000 PC64 cases differed in a NaN payload otherwise) */
static __attribute__((noinline)) void *nh_5ee270(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x5ee270U;
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    if (gf_nonfinite(s, g)) { gf_nonfin++; return tsx_5ee270(state, pc, memory); }   /* (the NaN gate above) */
    if ((cw & 0x300u) == 0) { MARK(SELF); body_5ee270(s, g, SELF, 1); return memory; }
    if ((cw & 0x300u) == 0x200u) { MARK(SELF); body_5ee270(s, g, SELF, 0); return memory; }
    return tsx_5ee270(state, pc, memory);
}
void *sub_5ee270(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_gf_fly;
    if (!m_) return tsx_5ee270(state, pc, memory);   /* key off: one load, a test, a tail branch */
    GF_COUNT();
    if (m_ & 2) return gf_verify((u8 *)state, pc, (u8 *)memory, nh_5ee270, tsx_5ee270);
    return nh_5ee270(state, pc, memory);
}

